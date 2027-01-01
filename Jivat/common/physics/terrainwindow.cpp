#include "terrainwindow.h"
#include "resources.h"

#include "physicvbo.h"
#include "loadprobe.h"
#include "terrainqueries.h"

#include <Jolt/Core/UnorderedSet.h>
#include <Tempest/Log>
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <ios>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace {
bool contains(ChunkId lo,ChunkId hi,ChunkId a,ChunkId b) {
  return lo.x<=a.x && lo.z<=a.z && hi.x>=b.x && hi.z>=b.z;
  }

// A query may straddle adjoining windows. Walk rectangle edges rather than
// scanning every cell or admitting a query across an unloaded gap.
template<class RangeAt>
bool coversUnion(ChunkId lo,ChunkId hi,size_t count,RangeAt at) {
  for(size_t i=0;i<count;++i) {
    const auto [a,b]=at(i);
    if(contains(a,b,lo,hi)) return true;
    }
  if(count<2) return false;
  for(int64_t x=lo.x;x<=hi.x;) {
    int64_t endX=hi.x;
    for(int64_t z=lo.z;z<=hi.z;) {
      int64_t endZ=z-1;
      for(size_t i=0;i<count;++i) {
        const auto [a,b]=at(i);
        if(a.x<=x && x<=b.x && a.z<=z && b.z>endZ) {
          endZ=b.z;
          endX=std::min<int64_t>(endX,b.x);
          }
        }
      if(endZ<z) return false;
      z=endZ+1;
      }
    x=endX+1;
    }
  return true;
  }

using Demands=std::span<const TerrainDemand>;

void validate(Demands targets) {
  if(targets.empty())
    throw std::invalid_argument("missing terrain demand");
  for(const auto& target:targets)
    if(!contains(target.lo,target.hi,target.requiredLo,target.requiredHi) ||
       target.requiredLo.x>target.requiredHi.x || target.requiredLo.z>target.requiredHi.z ||
       target.objectReserve<0 ||
       int64_t(target.objectsHi.x)-target.objectsLo.x<2*int64_t(target.objectReserve) ||
       int64_t(target.objectsHi.z)-target.objectsLo.z<2*int64_t(target.objectReserve))
      throw std::invalid_argument("invalid terrain window");
  }

// A slot can survive a turn, but never a session change. Its last reference
// releases the reservation, including reads and builds still being discarded.
struct Block {
  explicit Block(uint32_t id):id(id) {}
  ~Block() {
    if(account) {
      --account->reserved;
      account->reservedBytes-=bytes;
      account->decodedBytes-=decoded;
      }
    }
  uint32_t id;
  // Keep the original request time when a turn retains a pending block.
  std::chrono::steady_clock::time_point requested=LoadProbe::now();
  TerrainWindow::Stats* account=nullptr;
  uint64_t bytes=0,decoded=0;
  std::unique_ptr<CollisionPages::Region> data;
  };

struct Surface {
  std::vector<JPH::Vec3> vertices;
  PhysicVbo mesh{&vertices},water{&vertices},cloth{&vertices};
  std::vector<uint32_t> faces,waterFaces;
  JPH::ShapeRefC shape,waterShape;
  uint64_t bytes=0,reused=0;

  size_t storageBytes() const {
    return vertices.capacity()*sizeof(JPH::Vec3)
           +(faces.capacity()+waterFaces.capacity())*sizeof(uint32_t)
           +TerrainQueries::rayBytes(mesh)+TerrainQueries::rayBytes(water)+TerrainQueries::rayBytes(cloth);
    }

  void recycle() {
    shape=nullptr;
    waterShape=nullptr;
    mesh.clearTriangles();
    water.clearTriangles();
    cloth.clearTriangles();
    vertices.clear();
    faces.clear();
    waterFaces.clear();
    bytes=0;
    reused=storageBytes();
    }
  };

bool samePages(Demands a,Demands b) {
  return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const auto& x,const auto& y) { return x.samePages(y); });
  }

struct Batch {
  std::vector<TerrainDemand> demands;
  bool requiredOnly=false;
  std::vector<std::shared_ptr<Block>> blocks;
  std::vector<size_t> order;
  std::unique_ptr<Surface> surface;
  uint64_t bytes=0;

  TerrainRange range(size_t index) const {
    const auto& d=demands[index];
    return requiredOnly ? TerrainRange{d.requiredLo,d.requiredHi} : TerrainRange{d.lo,d.hi};
    }

  TerrainRange objectRange(size_t index,const TerrainDemand& target) const {
    const auto [lo,hi]=range(index);
    const auto lower=[](int32_t cell,int32_t limit) {
      return std::max<int64_t>(int64_t(cell)*TerrainObjects::Subdivisions,limit);
      };
    const auto upper=[](int32_t cell,int32_t limit) {
      return std::min<int64_t>((int64_t(cell)+1)*TerrainObjects::Subdivisions-1,limit);
      };
    const auto x0=lower(lo.x,target.objectsLo.x),z0=lower(lo.z,target.objectsLo.z);
    const auto x1=upper(hi.x,target.objectsHi.x),z1=upper(hi.z,target.objectsHi.z);
    if(x0>x1 || z0>z1)
      throw std::invalid_argument("placements outside terrain window");
    return {{int32_t(x0),int32_t(z0)},{int32_t(x1),int32_t(z1)}};
    }

  bool matches(Demands targets) const {
    if(!samePages(demands,targets)) return false;
    for(size_t i=0;i<targets.size();++i) {
      const auto [lo,hi]=range(i);
      if(!contains(lo,hi,targets[i].requiredLo,targets[i].requiredHi)) return false;
      }
    return true;
    }

  std::shared_ptr<Block> find(uint32_t id) const {
    auto it=std::lower_bound(blocks.begin(),blocks.end(),id,[](const auto& b,uint32_t key) {return b->id<key;});
    return it!=blocks.end() && (*it)->id==id ? *it : nullptr;
    }
  };

struct BuildBuffers {
  PhysicVbo::SplitBuffers split;
  std::vector<uint32_t> indices;
  };

void gather(Surface& result,const CollisionPages& pages,const Batch& batch,BuildBuffers& buffers) {
  const auto materials=pages.sectorMaterials();
  size_t vertices=0,land=0,water=0,landRuns=0,waterRuns=0;
  for(const auto& block:batch.blocks) {
    vertices+=block->data->vertices.size();
    const auto& ids=block->data->mesh.polygons.material_indices;
    for(size_t t=0;t<ids.size();) {
      const auto mid=ids[t];
      const auto start=t;
      while(t<ids.size() && ids[t]==mid)
        ++t;
      const auto& material=materials[mid];
      if(material.disable_collision)
        continue;
      if(material.group==asset::MaterialGroup::WATER) {
        water+=t-start;
        ++waterRuns;
        } else {
        land+=t-start;
        ++landRuns;
        }
      }
    }
  result.vertices.reserve(vertices);
  result.faces.reserve(land);
  result.waterFaces.reserve(water);
  result.mesh.reserveTriangles(land,landRuns);
  result.water.reserveTriangles(water,waterRuns);
  // Welding and splitting are sequential. Each phase clears the other
  // phase's keys before mapping source vertices or edge midpoints.
  auto& welded=buffers.split.vertexMap;
  auto& indices=buffers.indices;
  welded.ClearAndKeepMemory();
  welded.reserve(uint32_t(vertices));
  for(const auto& block:batch.blocks) {
    const auto& region=*block->data;
    const auto& p=region.mesh.polygons;
    for(size_t t=0;t<region.triangles.size();) {
      const auto mid=p.material_indices[t];
      const auto& material=materials[mid];
      const size_t start=t;
      while(t<region.triangles.size() && p.material_indices[t]==mid)
        ++t;
      const bool wet=material.group==asset::MaterialGroup::WATER;
      if(material.disable_collision || (wet && (Resources::isWaterfallMaterial(material.texture) ||
                                               material.name=="OWODWFALL_WATERFALL_01")))
        continue;
      indices.clear();
      for(size_t i=start*3;i<t*3;++i) {
        const auto v=p.vertex_indices[i];
        const auto [it,inserted]=welded.try_emplace(region.vertices[v],uint32_t(result.vertices.size()));
        const auto& point=region.mesh.vertices[v];
        const auto position=CollisionWorld::toMeters({point.x,point.y,point.z});
        if(inserted)
          result.vertices.push_back(position);
        else if(result.vertices[it->second]!=position)
          throw std::runtime_error("inconsistent shared terrain vertex");
        indices.push_back(it->second);
        }
      auto& mesh=wet ? result.water : result.mesh;
      auto& faces=wet ? result.waterFaces : result.faces;
      mesh.addIndex(indices,0,indices.size(),material.group,wet ? nullptr : material.name.c_str());
      faces.insert(faces.end(),region.triangles.data()+start,region.triangles.data()+t);
      }
    }
  if(welded.bucket_count()>131072)
    welded.clear();
  if(indices.capacity()>65536)
    std::vector<uint32_t>().swap(indices);
  }

std::unique_ptr<Surface> assemble(const CollisionPages& pages,const Batch& batch,const PhysicVbo* originalCloth,
                                  BuildBuffers& buffers,std::unique_ptr<Surface> result) {
  if(!result)
    result=std::make_unique<Surface>();
  gather(*result,pages,batch,buffers);
  // Cloth faces are absent from WCP. Build their rigid fallback from the
  // original extraction, even if cloth is enabled while the job runs.
  if(originalCloth) {
    const float cell=ChunkId::Size*.01f;
    for(uint32_t t=0;t<originalCloth->triangleCount();++t) {
      JPH::Vec3 v[3];
      if(!originalCloth->triangleVertices(t,v))
        throw std::runtime_error("invalid original cloth triangle");
      const auto lo=JPH::Vec3::sMin(v[0],JPH::Vec3::sMin(v[1],v[2]));
      const auto hi=JPH::Vec3::sMax(v[0],JPH::Vec3::sMax(v[1],v[2]));
      bool selected=false;
      for(size_t i=0;i<batch.demands.size();++i) {
        const auto [a,b]=batch.range(i);
        if(hi.GetX()>=float(a.x)*cell && hi.GetZ()>=float(a.z)*cell &&
           lo.GetX()<(float(b.x)+1)*cell && lo.GetZ()<(float(b.z)+1)*cell) {
          selected=true;
          break;
          }
        }
      if(!selected) continue;
      const auto first=uint32_t(result->vertices.size());
      result->vertices.insert(result->vertices.end(),v,v+3);
      result->cloth.addIndex({first,first+2,first+1},0,3,originalCloth->materialId(t));
      }
    if(!result->cloth.isEmpty() && !result->cloth.shape())
      throw std::runtime_error("failed to build cloth fallback");
    }
  result->shape=result->mesh.shape(buffers.split);
  result->waterShape=result->water.shape();
  if((!result->shape && !result->faces.empty()) || (!result->waterShape && !result->waterFaces.empty()))
    throw std::runtime_error("failed to build streamed collision surface");
  if(LoadProbe::enabled()) {
    JPH::Shape::VisitedShapes visited;
    result->bytes=result->storageBytes();
    if(result->shape) result->bytes+=result->shape->GetStatsRecursive(visited).mSizeBytes;
    if(result->waterShape) result->bytes+=result->waterShape->GetStatsRecursive(visited).mSizeBytes;
    if(!result->cloth.isEmpty()) result->bytes+=result->cloth.shape()->GetStatsRecursive(visited).mSizeBytes;
    }
  return result;
  }
}

struct TerrainWindow::Impl {
  TerrainQueries& owner;
  std::shared_ptr<const CollisionPages> pages;
  Limits limits;
  Read read;
  const PhysicVbo* originalCloth;
  std::mutex mutex;
  std::condition_variable changed;
  bool stopping=false,building=false;
  // Only the worker holding the building slot may use these buffers. All
  // mesh jobs join before publication and no surface borrows their storage.
  BuildBuffers buffers;
  std::unique_ptr<Surface> spare;
  Stats counters;
  std::string failure;
  std::vector<TerrainDemand> failedWalk;
  std::chrono::steady_clock::time_point retryAt;
  std::shared_ptr<Batch> active,pending;
  std::vector<TerrainDemand> forecasts;
  std::map<uint32_t,std::shared_ptr<Block>> predicted;
  std::deque<uint32_t> readAhead;
  bool predicting=false;
  std::vector<TerrainRange> objects,requested;
  struct Shapes {
    std::vector<TerrainRange> ranges;
    std::vector<TerrainObjects::Preparation> jobs;
    size_t next=0,finished=0;
    };
  std::shared_ptr<Shapes> shapes;
  bool shapesReady() const { return !shapes || shapes->finished==shapes->jobs.size(); }

  void prepareShapes(const Batch& batch,Demands targets) {
    requested.clear();
    for(size_t i=0;i<targets.size();++i)
      requested.push_back(batch.objectRange(i,targets[i]));
    if(shapes && shapes->ranges==requested) return;
    shapes.reset();
    if(active && objects==requested) return;
    auto jobs=owner.objects()->prepare(requested);
    shapes=std::make_shared<Shapes>();
    shapes->ranges=requested;
    shapes->jobs=std::move(jobs);
    // Keep already loaded geometry pinned during preparation without
    // stalling an ordinary walking step to dispatch an empty job.
    auto& entries=shapes->jobs;
    const auto first=std::partition(entries.begin(),entries.end(),[](const auto& job){return bool(job.ready);});
    shapes->finished=shapes->next=size_t(first-entries.begin());
    if(!shapesReady()) changed.notify_all();
    }

  std::vector<std::unique_ptr<Surface>> retired;
  std::thread workers[2];

  Impl(TerrainQueries& owner,std::shared_ptr<const CollisionPages> pages,Limits limits,Read read,const PhysicVbo* originalCloth)
    :owner(owner),pages(std::move(pages)),limits(limits),read(std::move(read)),originalCloth(originalCloth) {
    if(!this->pages || !limits.blocks || !limits.pageBytes)
      throw std::invalid_argument("missing terrain catalogue or budget");
    try {
      for(auto& thread:workers)
        thread=std::thread([this] { work(); });
      }
    catch(...) {
      stop();
      throw;
      }
    }

  ~Impl() { stop(); }

  void stop() {
    {
    std::lock_guard lock(mutex);
    if(stopping)
      return;
    stopping=true;
    clearForecast();
    shapes.reset();
    if(pending)
      ++counters.cancelled;
    pending.reset();
    }
    changed.notify_all();
    for(auto& thread:workers)
      if(thread.joinable())
        thread.join();
    }

  void cancel() {
    clearForecast();
    failedWalk.clear();
    failure.clear();
    discardPending();
    }

  void clearForecast() {
    forecasts.clear();
    predicted.clear();
    readAhead.clear();
    }

  void prefetch(Demands targets) {
    if(targets.empty()) {
      clearForecast();
      return;
      }
    if(stopping || !failure.empty() || samePages(forecasts,targets))
      return;
    if(pending) {
      // A covered walk may turn while the replacement surface is building.
      // Drop obsolete reads now, but admit new ones only after publication.
      if(!predicted.empty()) {
        const auto ids=select(targets,false);
        std::erase_if(predicted,[&](const auto& entry) {
          return !std::binary_search(ids.begin(),ids.end(),entry.first);
          });
        forecasts.assign(targets.begin(),targets.end());
        }
      return;
      }
    // Admission follows forecast priority, while actual reservations also
    // account for workers still finishing obsolete reads.
    size_t count=counters.active;
    uint64_t bytes=counters.pageBytes;
    decltype(predicted) next;
    readAhead.clear();
    for(const auto& target:targets) {
      if(count>=limits.blocks || bytes>=limits.pageBytes)
        break;
      for(auto id:pages->select(target.lo,target.hi)) {
        if(count>=limits.blocks)
          break;
        const auto size=pages->blocks()[id].bytes;
        if(size>limits.pageBytes-bytes || (active && active->find(id)) || next.contains(id))
          continue;
        auto it=predicted.find(id);
        auto& slot=next[id];
        slot=it==predicted.end() ? std::make_shared<Block>(id) : it->second;
        if(!slot->account)
          readAhead.push_back(id);
        ++count;
        bytes+=size;
        }
      }
    forecasts.assign(targets.begin(),targets.end());
    predicted.swap(next);
    if(!readAhead.empty())
      changed.notify_one();
    }

  void discardPending() {
    shapes.reset();
    if(!pending)
      return;
    if(pending->surface)
      retired.push_back(std::move(pending->surface));
    pending.reset();
    ++counters.cancelled;
    changed.notify_all();
    }

  bool fits(const std::vector<uint32_t>& ids,Limits& remaining) const {
    remaining={limits.blocks-counters.active,limits.pageBytes-counters.pageBytes};
    for(auto id:ids) {
      if(active && active->find(id))
        continue;
      const auto size=pages->blocks()[id].bytes;
      if(!remaining.blocks || size>remaining.pageBytes)
        return false;
      --remaining.blocks;
      remaining.pageBytes-=size;
      }
    return true;
    }

  // One catalogue block can span a seam or intersect several players.
  // Stable block order also keeps the source triangle mapping deterministic.
  std::vector<uint32_t> select(Demands targets,bool required) const {
    std::vector<uint32_t> ids;
    for(const auto& target:targets) {
      auto part=required ? pages->select(target.requiredLo,target.requiredHi) : pages->select(target.lo,target.hi);
      if(targets.size()==1) return part;
      ids.insert(ids.end(),part.begin(),part.end());
      }
    std::sort(ids.begin(),ids.end());
    ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    return ids;
    }

  void request(Demands targets,bool walking) {
    if(active && active->matches(targets)) {
      cancel();
      return;
      }
    const auto required=select(targets,true);
    auto ids=select(targets,false);
    auto next=std::make_shared<Batch>();
    next->demands.assign(targets.begin(),targets.end());
    Limits remaining;
    if(!fits(ids,remaining)) {
      ids=required;
      next->requiredOnly=true;
      }
    // A verified cell may contain only a bridge, a mover or water.
    if(next->requiredOnly && !fits(ids,remaining)) {
      cancel();
      pending=std::move(next);
      failure="mandatory terrain exceeds transition budget";
      return;
      }
    for(auto id:ids) {
      auto slot=active ? active->find(id) : nullptr;
      if(!slot && pending && failure.empty())
        slot=pending->find(id);
      if(!slot) {
        if(auto it=predicted.find(id);it!=predicted.end()) {
          slot=it->second;
          if(slot->account) ++counters.prefetchHits;
          }
        }
      next->blocks.push_back(slot ? slot : std::make_shared<Block>(id));
      next->bytes+=pages->blocks()[id].bytes;
      }
    counters.pendingMax=std::max(counters.pendingMax,next->blocks.size());
    for(bool mandatory:{true,false})
      for(size_t i=0;i<ids.size();++i)
        if(std::binary_search(required.begin(),required.end(),ids[i])==mandatory)
          next->order.push_back(i);
    if(walking && !predicted.empty()) {
      // The old and new windows have first claim. Transfer ownership of
      // promoted slots and keep only reads already started in spare space.
      discardPending();
      readAhead.clear();
      forecasts.clear();
      std::erase_if(predicted,[&](const auto& entry) {
        const auto& slot=entry.second;
        if(!slot->account || next->find(entry.first) || !remaining.blocks || slot->bytes>remaining.pageBytes)
          return true;
        --remaining.blocks;
        remaining.pageBytes-=slot->bytes;
        return false;
        });
      }
    else
      cancel();
    pending=std::move(next);
    changed.notify_all();
    }

  // All slot ownership transitions happen under mutex. Jobs borrow only a
  // single slot (read) or one complete immutable batch (shape build).
  void work() {
    // Defer logging until idle, with a fixed bound for continuous streams.
    struct ReadSample {
      uint32_t block;
      double readMs,readyMs;
      unsigned attempts;
      uint64_t installs;
      };
    std::array<ReadSample,256> samples;
    size_t count=0;
    auto flush=[&] {
      for(size_t i=0;i<count;++i) {
        const auto& s=samples[i];
        Tempest::Log::i("[physics-read] block=",s.block," read_ms=",s.readMs," ready_ms=",s.readyMs,
                        " attempts=",s.attempts," installs=",s.installs);
        }
      count=0;
      };
    std::unique_lock lock(mutex);
    while(!stopping) {
      if(count==samples.size()) {
        lock.unlock();
        flush();
        lock.lock();
        continue;
        }
      if(!retired.empty()) {
        auto old=std::move(retired.back());
        retired.pop_back();
        lock.unlock();
        old->recycle();
        lock.lock();
        // Never keep a third set while preparing or publishing a replacement.
        if(active && !spare && !building && !(pending && pending->surface) && old->reused<=6*1024*1024)
          spare=std::move(old);
        else {
          lock.unlock();
          old.reset();
          lock.lock();
          }
        continue;
        }
      if(shapes && failure.empty() && shapes->next<shapes->jobs.size()) {
        auto batch=shapes;
        auto& job=batch->jobs[batch->next++];
        std::string error;
        lock.unlock();
        try { job.build(); }
        catch(const std::exception& e) { error=e.what(); }
        lock.lock();
        if(batch==shapes) {
          if(!error.empty()) failure=error;
          ++batch->finished;
          }
        changed.notify_all();
        continue;
        }
      // At most one speculative read. Leave the other worker available
      // for an urgent request even while speculative I/O is blocked.
      const bool speculative=!pending && !predicting && !readAhead.empty();
      if(failure.empty() && (speculative || (pending && !pending->surface))) {
        bool ready=true;
        std::shared_ptr<Block> job;
        if(speculative) {
          ready=false;
          job=predicted.at(readAhead.front());
          }
        else {
          for(auto index:pending->order) {
            const auto& slot=pending->blocks[index];
            if(slot->data)
              continue;
            ready=false;
            if(slot->account)
              continue;
            job=slot;
            break;
            }
          }
        if(job && counters.reserved<limits.blocks && pages->blocks()[job->id].bytes<=limits.pageBytes-counters.reservedBytes) {
          if(speculative) {
            predicting=true;
            readAhead.pop_front();
            ++counters.prefetchReads;
            }
          job->account=&counters;
          job->bytes=pages->blocks()[job->id].bytes;
          ++counters.reserved;
          counters.reservedBytes+=job->bytes;
          counters.peakBytes=std::max(counters.peakBytes,counters.reservedBytes);
          ++counters.reads;
          std::unique_ptr<CollisionPages::Region> data;
          std::string error;
          double readMs=0;
          unsigned attempts=0;
          // Keep the reservation across one retry, but never retry stale or invalid data.
          while(attempts<2) {
            ++attempts;
            bool ioFailure=false;
            lock.unlock();
            const auto start=LoadProbe::now();
            try {
              data=std::make_unique<CollisionPages::Region>(read ? read(*pages,job->id) : pages->readBlock(job->id));
              }
            catch(const std::ios_base::failure& e) { ioFailure=true; error=e.what(); }
            catch(const std::exception& e) { error=e.what(); }
            readMs+=LoadProbe::msSince(start);
            lock.lock();
            if(!ioFailure || attempts!=1 || !failure.empty() || !pending || pending->find(job->id)!=job)
              break;
            ++counters.reads;
            }
          if(speculative)
            predicting=false;
          const auto it=predicted.find(job->id);
          const bool wanted=it!=predicted.end() && it->second==job;
          if(wanted && !data)
            predicted.erase(it);
          else if(!wanted && (!pending || pending->find(job->id)!=job))
            ++counters.discarded;
          else if(!data)
            failure=error.empty() ? "terrain read failed" : error;
          else {
            const auto& mesh=data->mesh;
            const auto& faces=mesh.polygons;
            job->decoded=mesh.vertices.capacity()*sizeof(mesh.vertices[0])
                         +faces.vertex_indices.capacity()*sizeof(faces.vertex_indices[0])
                         +faces.material_indices.capacity()*sizeof(faces.material_indices[0])
                         +(data->vertices.capacity()+data->triangles.capacity())*sizeof(uint32_t);
            counters.decodedBytes+=job->decoded;
            counters.bytesRead+=data->bytesRead;
            job->data=std::move(data);
            if(LoadProbe::enabled())
              samples[count++]={job->id,readMs,LoadProbe::msSince(job->requested),attempts,counters.installs};
            }
          job.reset();
          changed.notify_all();
          continue;
          }
        if(ready && !building) {
          building=true;
          auto batch=pending;
          auto storage=std::move(spare);
          lock.unlock();
          std::unique_ptr<Surface> surface;
          std::string error;
          try { surface=assemble(*pages,*batch,originalCloth,buffers,std::move(storage)); }
          catch(const std::exception& e) { error=e.what(); }
          lock.lock();
          building=false;
          if(batch!=pending) {
            ++counters.discarded;
            if(surface)
              retired.push_back(std::move(surface));
            }
          else if(!surface)
            failure=error.empty() ? "terrain preparation failed" : error;
          else
            pending->surface=std::move(surface);
          batch.reset();
          changed.notify_all();
          continue;
          }
        }
      if(count==0)
        changed.wait(lock);
      else {
        lock.unlock();
        flush();
        lock.lock();
        }
      }
    lock.unlock();
    flush();
    }
  };

TerrainWindow::TerrainWindow(TerrainQueries& owner,std::shared_ptr<const CollisionPages> pages,Limits limits,Read read,
                             const PhysicVbo* originalCloth)
  :impl(std::make_unique<Impl>(owner,std::move(pages),limits,std::move(read),originalCloth)) {
  }

TerrainWindow::~TerrainWindow() = default;

void TerrainWindow::stop() {
  impl->stop();
  }

void TerrainWindow::prefetch(Demands forecasts) {
  if(!forecasts.empty())
    validate(forecasts);
  std::lock_guard lock(impl->mutex);
  impl->prefetch(forecasts);
  }

void TerrainWindow::prepare(Demands targets) {
  validate(targets);
  auto& s=*impl;
  std::lock_guard lock(s.mutex);
  if(s.stopping)
    return;
  if(!s.failure.empty() || (s.pending ? !s.pending->matches(targets) : !s.active || !s.active->matches(targets)))
    s.request(targets,false);
  if(s.failure.empty())
    s.prepareShapes(*(s.pending ? s.pending : s.active),targets);
  }

void TerrainWindow::cancelPreparation() {
  auto& s=*impl;
  std::lock_guard lock(s.mutex);
  s.cancel();
  }

TerrainWindow::State TerrainWindow::update(Demands targets) {
  return update(targets,false);
  }

TerrainWindow::State TerrainWindow::update(Demands targets,bool walking) {
  validate(targets);
  auto& s=*impl;
  std::lock_guard lock(s.mutex);
  if(s.stopping)
    return State::Failed;
  if(!s.failedWalk.empty()) {
    if(walking && samePages(s.failedWalk,targets) && std::chrono::steady_clock::now()<s.retryAt)
      return State::Failed;
    s.cancel();
    }
  if(s.pending ? !s.pending->matches(targets) : !s.active || !s.active->matches(targets))
    s.request(targets,walking);
  if(!s.failure.empty())
    return State::Failed;
  // A walk can advance its placements on the old surface while the next
  // one loads. Teleports must keep the departure untouched until commit.
  const bool replace=s.pending && s.pending->surface;
  const auto covered=[&] {
    return walking && std::all_of(targets.begin(),targets.end(),[&](const auto& d) {return coversStep(d);});
    };
  if(s.pending && !replace && (!walking || targets.size()!=1 || !s.active || s.active->demands.size()!=1 ||
                               !covers(targets.front().requiredLo,targets.front().requiredHi))) {
    s.prepareShapes(*s.pending,targets);
    return covered() ? State::Ready : State::Loading;
    }
  const auto& batch=replace ? *s.pending : *s.active;
  s.prepareShapes(batch,targets);
  // A missing shape in the prefetch band must not hold a covered step.
  if(!s.shapesReady())
    return covered() ? State::Ready : State::Loading;
  const bool moveObjects=!s.active || s.requested!=s.objects;
  if(!replace && !moveObjects)
    return State::Ready;
  if(!s.owner.publishingAllowed())
    return State::Loading;
  const auto started=LoadProbe::now();
  auto& next=*batch.surface;
  double meshMs=0;
  try {
    const auto swapSurface=[&] {
      if(!replace)
        return;
      const auto meshStart=LoadProbe::now();
      s.owner.replaceSurfaces(next.shape,&next.mesh,next.waterShape,&next.water,&next.cloth);
      meshMs=LoadProbe::msSince(meshStart);
      };
    if(s.shapes) {
      for(auto& job:s.shapes->jobs) job.install();
      s.shapes.reset();
      }
    if(moveObjects)
      s.owner.publishObjects(s.requested,swapSurface);
    else
      swapSurface();
    }
  catch(const std::exception& e) {
    s.failure=e.what();
    return State::Failed;
    }
  const auto publishMs=LoadProbe::msSince(started);
  s.objects.swap(s.requested);
  if(replace) {
    if(s.active) {
      for(const auto& block:s.active->blocks)
        if(!s.pending->find(block->id))
          ++s.counters.evictions;
      s.retired.push_back(std::move(s.active->surface));
      }
    s.active=std::move(s.pending);
    s.forecasts.clear(); // Recheck the forecast against the newly available capacity.
    s.counters.peakSurfaceBytes=std::max(s.counters.peakSurfaceBytes,s.counters.surfaceBytes+next.bytes);
    s.counters.surfaceBytes=next.bytes;
    s.counters.active=s.active->blocks.size();
    s.counters.triangles=next.faces.size();
    s.counters.waterTriangles=next.waterFaces.size();
    s.counters.pageBytes=s.active->bytes;
    }
  const auto retiredMs=LoadProbe::msSince(started);
  s.owner.refreshObstacles();
  ++s.counters.installs;
  if(LoadProbe::enabled()) {
    const auto totalMs=LoadProbe::msSince(started);
    const auto objects=moveObjects ? s.owner.objects()->lastPublish() : TerrainObjects::PublishStats{};
    Tempest::Log::i("[physics-install] id=",s.counters.installs," ms=",totalMs,
                    " objects_ms=",publishMs-meshMs," mesh_ms=",meshMs,
                    " retire_ms=",retiredMs-publishMs," obstacles_ms=",totalMs-retiredMs,
                    " active=",s.counters.active," read=",s.counters.bytesRead," evicted=",s.counters.evictions,
                    " decoded=",s.counters.decodedBytes," surface=",s.counters.surfaceBytes);
    if(replace)
      Tempest::Log::i("[physics-reuse] id=",s.counters.installs," bytes=",next.reused,
                      " split_capacity=",s.buffers.split.triangles.capacity());
    // Keep each record below the logger's 255-byte limit.
    Tempest::Log::i("[physics-placements] id=",s.counters.installs," enter=",objects.entering,
                    " leave=",objects.leaving," select_ms=",objects.selectMs,
                    " create_ms=",objects.createMs," add_ms=",objects.addMs," remove_ms=",objects.removeMs,
                    " dynamic_ms=",std::max(0.,objects.commitMs-meshMs));
    }
  s.changed.notify_all();
  return State::Ready;
  }

void TerrainWindow::prime(const TerrainDemand& target) {
  if(!tryPrime(target))
    throw std::runtime_error("cannot install initial physics window: "+error());
  }

bool TerrainWindow::tryPrime(Demands targets) {
  auto& s=*impl;
  prepare(targets);
  {
    std::unique_lock lock(s.mutex);
    s.changed.wait(lock,[&] { return s.stopping || !s.failure.empty() ||
                                     ((!s.pending || s.pending->surface) && s.shapesReady()); });
  }
  return update(targets)==State::Ready;
  }

TerrainWindow::State TerrainWindow::walk(Demands targets) {
  const auto state=update(targets,true);
  if(state==State::Ready)
    return state;
  auto& s=*impl;
  std::lock_guard lock(s.mutex);
  if(state==State::Failed && !s.stopping && s.failedWalk.empty()) {
    // Free incomplete pages immediately. The simulation clock may be paused here.
    s.clearForecast();
    s.discardPending();
    s.failedWalk.assign(targets.begin(),targets.end());
    s.retryAt=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    Tempest::Log::e("[physics-window] walking request failed: ",s.failure);
    }
  if(state==State::Loading)
    ++s.counters.stalls;
  return state;
  }

uint64_t TerrainWindow::installs() const {
  return impl->counters.installs;
  }

bool TerrainWindow::covers(ChunkId lo,ChunkId hi) const {
  const auto& active=impl->active;
  return active && coversUnion(lo,hi,active->demands.size(),[&](size_t i) {return active->range(i);});
  }

bool TerrainWindow::coversObjects(ChunkId lo,ChunkId hi) const {
  return impl->active && coversUnion(lo,hi,impl->objects.size(),[&](size_t i) {return impl->objects[i];});
  }

uint32_t TerrainWindow::sourceTriangle(uint32_t local,bool water) const {
  const auto& active=impl->active;
  if(!active)
    return uint32_t(-1);
  const auto& ids=water ? active->surface->waterFaces : active->surface->faces;
  return local<ids.size() ? ids[local] : uint32_t(-1);
  }

void TerrainWindow::reset() {
  auto& s=*impl;
  std::lock_guard lock(s.mutex);
  if(!s.owner.publishingAllowed())
    throw std::logic_error("terrain reset during read-only queries");
  s.cancel();
  if(s.spare)
    s.retired.push_back(std::move(s.spare));
  if(s.active) {
    s.owner.objects()->reset();
    s.owner.replaceSurfaces({},nullptr,{},nullptr,nullptr);
    s.retired.push_back(std::move(s.active->surface));
    s.active.reset();
    s.counters.evictions+=s.counters.active;
    s.counters.active=0;
    s.counters.triangles=0;
    s.counters.waterTriangles=0;
    s.counters.surfaceBytes=0;
    s.counters.pageBytes=0;
    s.owner.refreshObstacles(true);
    s.changed.notify_all();
    }
  }

TerrainWindow::Stats TerrainWindow::stats() const {
  std::lock_guard lock(impl->mutex);
  auto result=impl->counters;
  result.prefetched=impl->predicted.size();
  result.prepared=impl->pending && impl->pending->surface && impl->shapesReady();
  return result;
  }

std::string TerrainWindow::error() const {
  std::lock_guard lock(impl->mutex);
  return impl->failure;
  }
