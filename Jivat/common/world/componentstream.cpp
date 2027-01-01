#include "componentstream.h"
#include "resources.h"

#include "chunkresidency.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "loadprobe.h"
#include "physics/terrainwindow.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace WorldEntities {
namespace {
using Stream=ComponentStream;
using Reason=Stream::Reason;
using Target=std::pair<EntityId,Kind>;

unsigned tier(Reason reason) {
  switch(reason) {
    case Reason::Support:   return 0;
    case Reason::Collision: return 1;
    case Reason::NearView:  return 2;
    case Reason::Prefetch:  return 4;
    default:                return 3;
    }
  }

uint64_t meshBytes(const ComponentStream::PreparedMesh& data) {
  const auto& mesh=data.source.mesh;
  auto storage=[](const auto& items) { return items.capacity()*sizeof(items.front()); };
  auto strings=[](const asset::Material& m) {
    return m.name.capacity()+m.texture.capacity()+m.detail_object.capacity()+3;
    };
  auto boxes=[&](const auto& self,const asset::Obb& box)->uint64_t {
    uint64_t size=storage(box.children);
    for(const auto& child:box.children) size+=self(self,child);
    return size;
    };
  uint64_t size=sizeof(data)+storage(mesh.positions)+storage(mesh.normals)+
                storage(mesh.materials)+storage(mesh.sub_meshes)+boxes(boxes,mesh.obbox);
  for(const auto& mat:mesh.materials) size+=strings(mat);
  for(const auto& sub:mesh.sub_meshes)
    size+=storage(sub.triangles)+storage(sub.wedges)+strings(sub.mat);
  if(data.packed) {
    // Include optional levels of predicted visual replacements.
    const auto& p=*data.packed;
    size+=sizeof(p)+storage(p.vertices)+storage(p.indices)+storage(p.indices8)+storage(p.subMeshes)+storage(p.meshletBounds);
    size+=storage(p.verticesA)+storage(p.verticesId)+storage(p.clusterLevels)+storage(p.levels);
    for(const auto& level:p.levels) size+=storage(level.sub);
    for(const auto& sub:p.subMeshes) size+=strings(sub.material);
    }
  return size;
  }

struct Position {
  ChunkId cell;
  asset::Vec3 point;
  std::vector<EntityId> chain;
  };

Position position(const Simulation& game, EntityId id) {
  Position result;
  asset::Vec3 p{};
  while(id) {
    const auto* obj=game.find(id);
    if(!obj) throw std::invalid_argument("streamed entity does not exist");
    result.chain.push_back(id);
    const auto& pose=obj->transform.local;
    const auto& m=pose.rotation;
    auto next=pose.position;
    for(unsigned i=0;i<3;++i)
      next[i]+=m[0][i]*p.x+m[1][i]*p.y+m[2][i]*p.z;
    p=next;
    id=obj->transform.parent;
    }
  if(!(std::abs(p.x)<1.e13f && std::abs(p.z)<1.e13f)) throw std::invalid_argument("invalid streamed position");
  result.cell=ChunkId::fromPosition(p.x,p.z);
  result.point=p;
  return result;
  }
}

// A read holds the encoded bytes and decoded entries simultaneously. Variable
// strings and animation arrays fit in another copy of the encoded payload.
uint64_t ComponentStream::reservation(const Block& block) {
  return uint64_t(block.size)*2+block.owners.size()*sizeof(Entry);
  }

struct ComponentStream::Impl {
  using Order=std::tuple<unsigned,int64_t,Time,Ticket>;
  struct Job {
    std::shared_ptr<const Catalogue> catalogue;
    const Block* block;
    std::shared_ptr<std::atomic_uint64_t> bytes;
    uint64_t charge;
    std::atomic_bool cancelled{false};
    bool ready=false;
    uint64_t epoch=0;
    std::vector<Entry> entries;
    std::string error;

    // Only the owner touches the subscription list, even during a read.
    std::map<Target,uint64_t> users;

    Job(std::shared_ptr<const Catalogue> c,const Block* b,std::shared_ptr<std::atomic_uint64_t> ledger)
      :catalogue(std::move(c)),block(b),bytes(std::move(ledger)),charge(reservation(*b)) { *bytes+=charge; }
    ~Job() { *bytes-=charge; }
    };

  struct Slot {
    Position where;
    // Blocks and row numbers are local to the source catalogue, even when
    // both regions share a cell in the player's coordinate frame.
    std::shared_ptr<const Catalogue> catalogue;
    const Block* block=nullptr;
    uint32_t row=0;
    uint64_t generation=0;
    Time queued{};
    std::map<Ticket,Demand> needs;
    std::shared_ptr<Job> job;
    std::string error;
    bool resident=false, missed=false;

    Order order() const {
      Order best{5,0,Time::max(),0};
      for(const auto& [ticket,d]:needs)
        best=std::min(best,Order{tier(d.reason),-int64_t(d.priority),d.deadline,ticket});
      return best;
      }
    };

  Simulation& game;
  Limits limits;
  Owner owner;
  Read read;
  std::thread::id thread=std::this_thread::get_id();
  std::shared_ptr<Simulation::Changes> feed;
  std::shared_ptr<std::atomic_uint64_t> bytes=std::make_shared<std::atomic_uint64_t>(0);
  struct RetainedMesh {
    std::unique_ptr<PreparedMesh> mesh;
    uint64_t charge;
    bool predicted=false;
    };
  std::map<std::string,RetainedMesh,std::less<>> meshes;
  struct ModelJob {
    Ticket ticket=0;
    bool predicted=false;
    std::string name;
    std::unique_ptr<PreparedMesh> mesh;
    std::exception_ptr error;
    std::atomic_bool cancelled=false;
    bool done=false; // protected by mutex
    };
  struct Visual {
    std::shared_ptr<ProtoMesh> model;
    size_t users=0, bytes=0, hidden=0;
    };
  uint64_t peakRetainedBytes=0, retentionMisses=0;
  std::map<std::string,Visual,std::less<>> visuals;
  // Model preparation cannot hold up an already promoted catalogue read.
  // Never send a view, a placement pointer or a graphics device to the worker.
  std::shared_ptr<ModelJob> modelJob,submittedModel;
  Ticket dispatching=0;
  std::map<Target,Slot> slots;
  std::map<EntityId,std::vector<EntityId>> soundChains;
  std::map<Ticket,Target> clients;
  // One priority order. A null entity denotes work on an already prepared
  // prototype (a cell, an attachment, or a terrain transaction).
  std::map<Order,Target> pending;
  struct Prepared {
    Order order;
    Work work;
    Time queued;
    };
  std::map<Ticket,Prepared> prepared;
  std::map<const Block*,std::set<Target>> waiting;
  std::map<const Block*,std::shared_ptr<Job>> jobs;
  Ticket serial=0;
  Ticket farCursor=0,farThrough=0;
  unsigned viewFrames=0;
  Stats counters;

  std::mutex mutex;
  std::condition_variable changed;
  bool stopping=false;
  // The owner builds one contiguous batch per lane. A support read never
  // queues behind speculative I/O or mesh preparation. A lane owns its
  // scratch until decode ends. Device fences retain only the decoded jobs.
  struct Lane {
    std::vector<std::shared_ptr<Job>> batch;
    std::vector<Catalogue::ReadPart> parts;
    std::unique_ptr<uint8_t[]> buffer;
    size_t capacity=0, size=0;
    size_t reserved=0; // Owner-side capacity, including a pending allocation.
    uint64_t reads=0, transferred=0;
    Clock::duration elapsed{};
    std::thread reader;
    bool submitted=false;
    std::atomic_bool done=false;
    };
  Lane background, support;
  uint64_t epoch=0;
  std::thread worker;

  bool reading() const { return !background.batch.empty() || !support.batch.empty(); }

  // Job reservations already cover the bytes being decoded. Keep the spare
  // capacity reclaimable for later admissions, including collision support.
  uint64_t activeSlack() const {
    return (background.size ? background.reserved-background.size : 0)+
           (support.size ? support.reserved-support.size : 0);
    }

  void trimPool(uint64_t cap) {
    auto used=bytes->load()+counters.meshBytes+background.reserved+support.reserved-counters.bufferBytes;
    for(auto* lane:{&background,&support}) {
      if(used<=cap) break;
      if(!lane->batch.empty()) continue;
      used-=lane->reserved;
      lane->buffer.reset();
      lane->reserved=lane->capacity=0;
      }
    }

  Impl(Simulation& game, Limits limits, Owner owner, Read read)
    :game(game),limits(limits),owner(std::move(owner)),read(std::move(read)) {
    if(!limits.consumers || !limits.bytes || limits.requiredReserve>limits.bytes ||
       bool(this->owner.publish)!=bool(this->owner.release))
      throw std::invalid_argument("missing component owner or invalid budget");
    sync();
    }

  ~Impl() {
    {
    std::lock_guard lock(mutex);
    stopping=true;
    for(auto* lane:{&background,&support})
      for(auto& job:lane->batch) job->cancelled=true;
    }
    changed.notify_all();
    clear(game.changes.lock()==feed);
    if(worker.joinable()) worker.join();
    for(auto* lane:{&background,&support})
      if(lane->reader.joinable()) lane->reader.join();
    finish(support);
    finish(background);
    if(LoadProbe::enabled() && counters.ioRequests)
      Tempest::Log::i("[component-io] requests=",counters.ioRequests," blocks=",counters.ioBlocks," reads=",counters.ioReads,
                      " bytes=",counters.ioBytes," cancelled_bytes=",counters.ioExtraBytes," buffer_peak=",counters.bufferPeak,
                      " pool_peak=",counters.poolPeak);
    }

  void work() {
    for(;;) {
      std::unique_lock lock(mutex);
      changed.wait(lock,[&]{ return stopping || submittedModel; });
      if(stopping) return;
      auto job=std::move(submittedModel);
      lock.unlock();
      try {
        if(!job->cancelled) {
          if(!job->mesh) job->mesh=std::make_unique<PreparedMesh>();
          job->mesh->packed=Resources::prepareStaticMesh(job->name,job->mesh->source,"visual",&job->cancelled);
          }
        }
      catch(...) { job->error=std::current_exception(); }
      lock.lock();
      job->done=true;
      changed.notify_all();
      }
    }

  void readWork(Lane& lane) {
    for(;;) {
      std::unique_lock lock(mutex);
      changed.wait(lock,[&]{ return stopping || lane.submitted; });
      if(stopping) return;
      lane.submitted=false;
      lock.unlock();
      const auto begin=Clock::now();
      try {
        auto& first=*lane.batch.front();
        if(read) {
          if(!first.cancelled) first.entries=read(*first.catalogue,*first.block,first.cancelled);
          }
        else {
          if(lane.capacity<lane.size) {
            lane.buffer.reset();
            lane.capacity=0;
            lane.buffer=std::make_unique_for_overwrite<uint8_t[]>(lane.size);
            lane.capacity=lane.size;
            }
          first.catalogue->readBatch(lane.parts,{lane.buffer.get(),lane.size},lane.reads,lane.transferred);
          }
        }
      catch(const std::exception& e) {
        for(auto& job:lane.batch) job->error=e.what();
        }
      lane.elapsed=Clock::now()-begin;
      lane.done.store(true,std::memory_order_release);
      }
    }

  Metrics& metrics(Kind kind) { return counters.kinds.at(size_t(kind)); }

  void unwatch(Target target, const Position& where) {
    for(auto id:where.chain) {
      auto it=feed->watched.find(id);
      it->second.erase(target);
      if(it->second.empty()) feed->watched.erase(it);
      }
    }

  void watch(Target target, Slot& slot, Position where) {
    for(auto id:where.chain) feed->watched[id].insert(target);
    slot.where=std::move(where);
    }

  void detach(Target target, Slot& slot) {
    auto job=std::move(slot.job);
    if(!job) return;
    job->users.erase(target);
    if(!job->users.empty()) return;
    if(!job->ready) job->cancelled=true;
    jobs.erase(job->block);
    }

  Resource resource(Target target,const Slot& slot) const {
    const auto& entries=slot.job->entries;
    auto it=std::lower_bound(entries.begin(),entries.end(),slot.row,[](const Entry& e,uint32_t row){return e.entity<row;});
    if(it==entries.end() || it->entity!=slot.row || it->value.index()!=size_t(target.second))
      throw std::runtime_error("component block has no matching entry");
    return {target.first,target.second,slot.generation,{slot.job,&it->value}};
    }

  void withdraw(Target target,Slot& slot,bool live) {
    if(!slot.resident) return;
    auto& m=metrics(target.second);
    const auto begin=Clock::now();
    owner.release(resource(target,slot),live ? &game : nullptr);
    m.releaseTime+=Clock::now()-begin;
    ++m.released;
    slot.resident=false;
    }

  void drop(Target target,bool live) {
    auto it=slots.find(target);
    auto& slot=it->second;
    if(!slot.resident && slot.error.empty()) ++metrics(target.second).cancelled;
    withdraw(target,slot,live);
    unwatch(target,slot.where);
    for(const auto& [ticket,d]:slot.needs) clients.erase(ticket);
    pending.erase(slot.order());
    unqueue(target,slot);
    detach(target,slot);
    slots.erase(it);
    }

  // Ticket zero belongs to speculative CPU work. A real request can take
  // over the same job, or cancel it without waiting for the worker.
  void submitModel(std::string_view name,std::unique_ptr<PreparedMesh> mesh) {
    if(!worker.joinable()) worker=std::thread([this]{ work(); });
    modelJob=std::make_shared<ModelJob>();
    modelJob->name=name;
    modelJob->ticket=dispatching;
    modelJob->predicted=!dispatching;
    modelJob->mesh=std::move(mesh);
    {
    std::lock_guard lock(mutex);
    submittedModel=modelJob;
    }
    changed.notify_all();
    }

  std::set<std::string,std::less<>> attempted;
  void cancelModel(Ticket ticket) {
    if(!modelJob || modelJob->ticket!=ticket) return;
    modelJob->cancelled=true;
    modelJob.reset();
    ++counters.modelsCancelled;
    }

  void clear(bool sameWorld) {
    ++epoch;
    farCursor=farThrough=0;
    viewFrames=0;
    for(auto* lane:{&background,&support})
      if(lane->batch.empty()) {
        lane->buffer.reset();
        lane->reserved=lane->capacity=0;
        }
    if(modelJob) cancelModel(modelJob->ticket);
    attempted.clear();
    meshes.clear();
    counters.meshBytes=0;
    while(!prepared.empty()) cancelWork(prepared.begin());
    while(!slots.empty()) {
      const auto target=slots.begin()->first;
      drop(target,sameWorld && game.find(target.first));
      }
    }

  void checkThread() const {
    if(std::this_thread::get_id()!=thread) throw std::logic_error("wrong component owner thread");
    }

  void sync() {
    checkThread();
    if(!feed || game.changes.lock()!=feed) {
      if(!game.changes.expired()) throw std::logic_error("world already has a component stream");
      clear(false);
      soundChains.clear();
      feed=std::make_shared<Simulation::Changes>();
      feed->leave=[this]{ clear(true); };
      game.changes=feed;
      }
    std::set<Target> dirty;
    dirty.swap(feed->dirty);
    for(auto target:dirty) {
      const auto it=slots.find(target);
      if(it==slots.end()) continue;
      if(!game.find(target.first)) { drop(target,false); continue; }
      auto where=position(game,target.first);
      auto& slot=it->second;
      if(where.cell!=slot.where.cell) {
        // A moving platform keeps the already installed support until handoff.
        if(!slot.resident || std::get<0>(slot.order())>=2) { drop(target,true); continue; }
        slot.where.cell=where.cell;
        }
      if(where.chain!=slot.where.chain) {
        unwatch(target,slot.where);
        watch(target,slot,std::move(where));
        }
      }
    }

  void unqueue(Target target,const Slot& slot) {
    auto it=waiting.find(slot.block);
    if(it==waiting.end()) return;
    it->second.erase(target);
    if(it->second.empty()) waiting.erase(it);
    }

  void enqueue(Target target,Slot& slot) {
    if(slot.resident || !slot.error.empty()) return;
    pending.emplace(slot.order(),target);
    if(slot.job) return;
    auto it=jobs.find(slot.block);
    if(it==jobs.end()) {
      waiting[slot.block].insert(target);
      return;
      }
    slot.job=it->second;
    slot.job->users.emplace(target,slot.generation);
    }

  size_t consumers() const { return clients.size()+prepared.size(); }

  bool admit(Reason reason,bool fileRequest=false) {
    const size_t limit=limits.consumers-size_t(tier(reason)>(fileRequest ? 1u : 2u) && limits.consumers>1 && limits.requiredReserve>0);
    if(consumers()>=limit && reason!=Reason::Prefetch && !pending.empty() && std::get<0>(pending.rbegin()->first)==4)
      drop(pending.rbegin()->second,true);
    if(consumers()<limit) return true;
    ++counters.deferred;
    return false;
    }

  Ticket schedule(Kind kind,Reason reason,int priority,Work work) {
    // Draining dirty entities can release unrelated audio under the terrain lock.
    if(reason==Reason::Support) checkThread();
    else sync();
    if(!work || size_t(kind)>=counters.kinds.size() || reason==Reason::Prefetch ||
       (tier(reason)<2 && kind!=Kind::Collision))
      throw std::invalid_argument("invalid prepared component work");
    if(reason!=Reason::Support && !admit(reason)) return 0;
    const auto ticket=++serial;
    const Order order{tier(reason),-int64_t(priority),Time::max(),ticket};
    prepared.emplace(ticket,Prepared{order,std::move(work),Clock::now()});
    pending.emplace(order,Target{EntityId{},kind});
    counters.peakConsumers=std::max(counters.peakConsumers,consumers());
    return ticket;
    }

  void cancelWork(std::map<Ticket,Prepared>::iterator it) {
    auto entry=pending.find(it->second.order);
    ++metrics(entry->second.second).cancelled;
    cancelModel(it->first);
    pending.erase(entry);
    prepared.erase(it);
    }

  void dispatch(Ticket ticket,Time until) {
    auto it=prepared.find(ticket);
    auto& task=it->second;
    auto entry=pending.find(task.order);
    auto& m=metrics(entry->second.second);
    const auto begin=Clock::now();
    m.queueTime+=begin-task.queued;
    const auto previous=std::exchange(dispatching,ticket);
    try {
      const bool done=task.work(until);
      dispatching=previous;
      task.queued=Clock::now();
      m.publishTime+=task.queued-begin;
      if(!done) return;
      cancelModel(ticket);
      ++m.published;
      }
    catch(...) {
      dispatching=previous;
      cancelModel(ticket);
      ++m.failed;
      pending.erase(entry);
      prepared.erase(it);
      throw;
      }
    pending.erase(entry);
    prepared.erase(it);
    }

  Ticket request(Target target,Demand d) {
    sync();
    const auto [id,kind]=target;
    const auto* instance=game.find(id);
    if(!instance) throw std::invalid_argument("invalid component demand");
    const auto& catalogue=game.current().catalogueFor(instance->prototype);
    const auto* row=catalogue ? catalogue->find(instance->prototype) : nullptr;
    if(!owner.publish || !row || !row->has(kind) || (tier(d.reason)<2 && kind!=Kind::Collision))
      throw std::invalid_argument("invalid component demand");
    ++counters.ioRequests;
    if(LoadProbe::enabled()) Tempest::Log::i("[io-request] kind=",int(kind));
    auto it=slots.find(target);
    if(it!=slots.end()) {
      auto& slot=it->second;
      for(auto& [ticket,need]:slot.needs) {
        if(need.consumer!=d.consumer || need.reason!=d.reason) continue;
        pending.erase(slot.order());
        need=d;
        enqueue(target,slot);
        return ticket;
        }
      }
    // Predictions can share a read, but must never pin an actual subscription.
    const bool prediction=it!=slots.end() && std::get<0>(it->second.order())==tier(Reason::Prefetch);
    if(d.reason==Reason::Prefetch && it!=slots.end() && !prediction) return 0;
    const bool promote=prediction && d.reason!=Reason::Prefetch;
    if(!promote && !admit(d.reason,true)) return 0;
    const Ticket ticket=++serial;
    auto& slot=slots[target];
    if(!slot.block) {
      slot.catalogue=catalogue;
      slot.block=catalogue->block(kind,row->cell);
      slot.row=uint32_t(row-catalogue->identities().data());
      slot.generation=ticket;
      slot.queued=Clock::now();
      watch(target,slot,position(game,id));
      }
    pending.erase(slot.order());
    if(promote) {
      for(const auto& entry:slot.needs) clients.erase(entry.first);
      slot.needs.clear();
      }
    slot.needs.emplace(ticket,d);
    clients.emplace(ticket,target);
    counters.peakConsumers=std::max(counters.peakConsumers,consumers());
    enqueue(target,slot);
    return ticket;
    }

  void cancel(Ticket ticket) {
    sync();
    if(auto work=prepared.find(ticket);work!=prepared.end()) {
      cancelWork(work);
      return;
      }
    auto it=clients.find(ticket);
    if(it==clients.end()) return;
    auto target=it->second;
    auto& slot=slots.at(target);
    if(slot.needs.size()==1) { drop(target,true); return; }
    pending.erase(slot.order());
    slot.needs.erase(ticket);
    clients.erase(it);
    enqueue(target,slot);
    }

  void finish(Lane& lane) {
    if(!lane.done.load(std::memory_order_acquire)) return;
    lane.done=false;
    counters.ioReads+=lane.reads;
    counters.ioBytes+=lane.transferred;
    counters.bufferBytes-=lane.size;
    if(LoadProbe::enabled() && !read)
      Tempest::Log::i("[io-range] blocks=",lane.batch.size()," reads=",lane.reads,
                      " bytes=",lane.transferred," peak=",counters.bufferPeak);
    for(const auto& part:lane.parts)
      if(part.cancelled->load()) counters.ioExtraBytes+=part.transferred;
    for(auto& job:lane.batch) {
      auto& m=metrics(job->block->kind);
      m.readTime+=lane.elapsed;
      if(job->cancelled || job->users.empty() || job->epoch!=epoch) ++m.discarded;
      else if(job->error.empty())
        m.latency=m.latency.count()==0 ? lane.elapsed : (3*m.latency+lane.elapsed)/4;
      job->ready=true;
      job->catalogue.reset();
      }
    if(lane.batch.front()->epoch!=epoch) {
      lane.buffer.reset();
      lane.capacity=0;
      }
    lane.reserved=lane.capacity;
    lane.batch.clear();
    lane.parts.clear();
    lane.size=0;
    lane.reads=lane.transferred=0;
    trimPool(limits.bytes);
    }

  void fail(Target target,Slot& slot,std::string error) {
    slot.error=error.empty() ? "component preparation failed" : std::move(error);
    ++metrics(target.second).failed;
    pending.erase(slot.order());
    unqueue(target,slot);
    detach(target,slot);
    }

  void start(Target target,Slot& slot,unsigned rank,Frame& budget) {
    const auto charge=reservation(*slot.block);
    if(charge>limits.bytes) { fail(target,slot,"component block exceeds memory limit"); return; }
    auto& lane=rank<2 ? support : background;
    if(!lane.batch.empty() || budget.readBytes<slot.block->size) return;
    const auto cap=rank<2 ? limits.bytes : limits.bytes-limits.requiredReserve;
    // Optional collision data may fit only in the support reserve. Drop the
    // speculative demand without poisoning a future mandatory subscription.
    if(charge>cap && target.second==Kind::Collision) {
      ++counters.deferred;
      drop(target,true);
      return;
      }
    if(charge>cap) { fail(target,slot,"component block exceeds background budget"); return; }
    const auto slack=activeSlack();
    // A cached source is reproducible. Make room for a file request first.
    while(!meshes.empty() && charge+bytes->load()+slack+counters.meshBytes>cap) {
      if(Clock::now()>=budget.until) return;
      auto largest=std::max_element(meshes.begin(),meshes.end(),[](const auto& a,const auto& b) {
        return a.second.charge<b.second.charge;
        });
      counters.meshBytes-=largest->second.charge;
      meshes.erase(largest);
      ++counters.meshDiscarded;
      }
    // Evict unused look-ahead data before rejecting real demand.
    while(rank<4 && charge+bytes->load()+slack>cap && !pending.empty() && std::get<0>(pending.rbegin()->first)==4) {
      if(Clock::now()>=budget.until) return;
      drop(pending.rbegin()->second,true);
      }
    if(charge+bytes->load()+slack>cap) { ++counters.deferred; return; }
    if(!lane.reader.joinable()) lane.reader=std::thread([this,&lane]{ readWork(lane); });
    const auto& catalogue=*slot.catalogue;
    const auto directory=catalogue.blocks();
    auto first=slot.block;
    auto last=first;
    uint64_t total=slot.block->size, reserved=charge;
    const auto extend=[&](const Block* block) {
      if(total+block->size>budget.readBytes || reserved+reservation(*block)+bytes->load()+slack+counters.meshBytes>cap)
        return false;
      const auto it=waiting.find(block);
      if(it==waiting.end()) return false;
      // Do not admit speculative blocks using a mandatory reservation.
      const auto now=Clock::now();
      if(now>=budget.until || !std::any_of(it->second.begin(),it->second.end(),[&](const Target& key) {
          const auto order=slots.at(key).order();
          return std::get<0>(order)==rank && (rank!=4 || std::get<2>(order)>now);
          })) return false;
      total+=block->size;
      reserved+=reservation(*block);
      return true;
      };
    if(!read) {
      while(last!=&directory.back() && catalogue.adjacent(*last,last[1]) && extend(last+1)) ++last;
      while(first!=directory.data() && catalogue.adjacent(first[-1],*first) && extend(first-1)) --first;
      }
    budget.readBytes-=total;
    for(auto* block=first;block<=last;++block) {
      auto job=std::make_shared<Job>(slot.catalogue,block,bytes);
      job->epoch=epoch;
      jobs.emplace(block,job);
      for(const auto& key:waiting.at(block)) {
        auto& other=slots.at(key);
        job->users.emplace(key,other.generation);
        other.job=job;
        }
      waiting.erase(block);
      auto& m=metrics(block->kind);
      ++m.reads;
      m.queueTime+=Clock::now()-slots.at(job->users.begin()->first).queued;
      lane.parts.push_back({block,&job->cancelled,&job->entries,&job->error});
      lane.batch.push_back(std::move(job));
      }
    // reservation() charges at least twice the encoded length. Thus each
    // retained scratch allocation is bounded by half the stream byte limit.
    lane.size=read ? 0 : size_t(total);
    if(lane.capacity>lane.size && bytes->load()+counters.meshBytes+slack+(lane.capacity-lane.size)>cap) {
      lane.buffer.reset();
      lane.capacity=0;
      }
    if(lane.size && lane.size<=lane.capacity) ++counters.bufferReuses;
    lane.reserved=std::max(lane.size,lane.capacity);
    counters.ioBlocks+=lane.batch.size();
    counters.bufferBytes+=lane.size;
    trimPool(cap);
    counters.poolPeak=std::max<uint64_t>(counters.poolPeak,background.reserved+support.reserved);
    counters.bufferPeak=std::max(counters.bufferPeak,counters.bufferBytes);
    counters.peakBytes=std::max(counters.peakBytes,bytes->load()+counters.meshBytes);
    {
    std::lock_guard lock(mutex);
    lane.submitted=true;
    }
    changed.notify_all();
    }

  // Rotate through a snapshot of the admitted far tickets. A continuous
  // stream of new requests cannot keep a resumable cell from its next turn.
  auto farTurn() {
    const auto rank=tier(Reason::View);
    auto oldest=pending.end(),next=pending.end();
    auto it=pending.lower_bound(Order{rank,INT64_MIN,Time::min(),0});
    for(;it!=pending.end() && std::get<0>(it->first)==rank;++it) {
      const auto ticket=std::get<3>(it->first);
      if(oldest==pending.end() || ticket<std::get<3>(oldest->first))
        oldest=it;
      if(ticket>farCursor && ticket<=farThrough && (next==pending.end() || ticket<std::get<3>(next->first)))
        next=it;
      }
    if(next==pending.end()) {
      farThrough=serial;
      next=oldest;
      }
    if(next!=pending.end()) farCursor=std::get<3>(next->first);
    return next;
    }

  void pump(Frame budget) {
    sync();
    finish(support);
    finish(background);
    bool viewStarted=false;
    Ticket served=0;
    for(auto it=pending.begin();it!=pending.end();) {
      const auto resume=it->first;
      const auto level=std::get<0>(resume);
      const bool required=budget.completeNear && level<=tier(Reason::NearView);
      if(!required && Clock::now()>=budget.until) break;
      // Safety and forced near publication always go first. Every eighth
      // ordinary view pass offers one slice within the original deadline.
      if(!viewStarted && !budget.completeNear && level>=tier(Reason::NearView)) {
        viewStarted=true;
        if(++viewFrames==8) {
          viewFrames=0;
          if(auto far=farTurn();far!=pending.end()) {
            it=far;
            served=std::get<3>(it->first);
            }
          }
        }
      else if(served && std::get<3>(resume)==served) {
        ++it;
        continue;
        }
      const auto [order,target]=*it;
      const auto advance=[&] {
        return order==resume ? pending.upper_bound(order) : pending.lower_bound(resume);
        };
      if(!target.first) {
        dispatch(std::get<3>(order),required ? Time::max() : budget.until);
        it=advance();
        continue;
        }
      // start() can evict lower-ranked prefetches, invalidating a saved successor.
      auto& slot=slots.at(target);
      const auto rank=std::get<0>(order);
      auto& m=metrics(target.second);
      const auto now=Clock::now();
      if(rank==tier(Reason::Prefetch)) {
        // A lower-priority prediction can expire before the queue head.
        if(std::erase_if(slot.needs,[&](const auto& entry) {
          if(entry.second.deadline>now) return false;
          clients.erase(entry.first);
          return true;
          })) {
          pending.erase(it);
          if(slot.needs.empty()) drop(target,true);
          else enqueue(target,slot);
          it=pending.lower_bound(order);
          continue;
          }
        }
      else if(rank<=2 && now>=std::get<2>(order) && !slot.missed) {
        ++m.missed;
        slot.missed=true;
        }
      if(!slot.job) {
        start(target,slot,rank,budget);
        }
      else if(slot.job->ready) {
        const auto* obj=game.find(target.first);
        auto& job=*slot.job;
        if(!obj || obj->prototype!=slot.catalogue->identities()[slot.row].key ||
           job.epoch!=epoch || job.cancelled || job.users.at(target)!=slot.generation) {
          ++m.discarded;
          drop(target,false);
          }
        else if(!job.error.empty()) fail(target,slot,job.error);
        else if(rank<4 && slot.block->size<=budget.publishBytes) {
          const auto begin=Clock::now();
          budget.publishBytes-=slot.block->size;
          try {
            owner.publish(resource(target,slot),*obj);
            slot.resident=true;
            ++m.published;
            pending.erase(order);
            }
          catch(const std::exception& e) { fail(target,slot,e.what()); }
          const auto elapsed=Clock::now()-begin;
          m.publishTime+=elapsed;
          if(slot.resident && LoadProbe::enabled())
            Tempest::Log::i("[io-publish] wait_ns=",std::chrono::duration_cast<std::chrono::nanoseconds>(begin-slot.queued).count(),
                            " publish_ns=",std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
          }
        }
      it=advance();
      }
    }

  bool ready(Ticket ticket) {
    sync();
    if(auto it=clients.find(ticket);it!=clients.end()) {
      auto& slot=slots.at(it->second);
      if(tier(slot.needs.at(ticket).reason)>=2) throw std::invalid_argument("expected required collision");
      if(slot.resident) return true;
      }
    ++counters.stalls;
    return false;
    }
  };

ComponentStream::ComponentStream(Simulation& game,Limits limits,Owner owner,Read read)
  :impl(std::make_unique<Impl>(game,limits,std::move(owner),std::move(read))) {}
ComponentStream::~ComponentStream() {
  const auto& stats=impl->counters;
  if(LoadProbe::enabled() && (stats.meshReused || stats.meshDiscarded || stats.meshBytes))
    Tempest::Log::i("[component-stream] peak_bytes=",stats.peakBytes," mesh_bytes=",stats.meshBytes,
                    " mesh_reused=",stats.meshReused," mesh_discarded=",stats.meshDiscarded,
                    " packs_reused=",stats.packsReused);
  if(LoadProbe::enabled() && stats.predicted)
    Tempest::Log::i("[component-stream] predicted=",stats.predicted," hits=",stats.predictionHits," drops=",stats.predictionDrops);
  if(LoadProbe::enabled() && (impl->peakRetainedBytes || impl->retentionMisses))
    Tempest::Log::i("[static-geometry] peak_bytes=",impl->peakRetainedBytes," refused=",impl->retentionMisses,
                    " retained_bytes=",impl->counters.retainedGeometryBytes);
  if(LoadProbe::enabled() && stats.modelsPrepared)
    Tempest::Log::i("[component-stream] models_prepared=",stats.modelsPrepared," models_released=",stats.modelsReleased,
                    " models_cancelled=",stats.modelsCancelled," models_live=",impl->visuals.size());
  }

void ComponentStream::retainMesh(std::string_view name,asset::StaticMeshSource&& source,std::unique_ptr<PackedMesh> packed) {
  impl->sync();
  auto& stats=impl->counters;
  auto mesh=std::make_unique<PreparedMesh>();
  // Only replacements need source triangles for optional levels and cluster sidecars.
  if(!packed || source.replaced) mesh->source=std::move(source);
  mesh->packed=std::move(packed);
  const auto used=impl->bytes->load()+impl->activeSlack()+stats.meshBytes;
  const auto cap=impl->limits.bytes-impl->limits.requiredReserve;
  auto charge=meshBytes(*mesh)+name.size()+1;
  if(used+charge>cap && mesh->packed) {
    // A heavily padded pack may not fit. Try just the decoded source and let
    // the worker rebuild it on demand, still leaving the required reserve.
    mesh->packed.reset();
    if(!mesh->source.replaced) mesh->source=std::move(source);
    charge=meshBytes(*mesh)+name.size()+1;
    }
  if(used+charge>cap) {
    ++stats.meshDiscarded;
    return;
    }
  if(!impl->meshes.try_emplace(std::string(name),std::move(mesh),charge).second)
    throw std::logic_error("duplicate pending collision mesh");
  stats.meshBytes+=charge;
  impl->trimPool(cap);
  stats.peakBytes=std::max(stats.peakBytes,used+charge);
  }

std::unique_ptr<ComponentStream::PreparedMesh> ComponentStream::takeMesh(std::string_view name) {
  impl->checkThread();
  auto it=impl->meshes.find(name);
  if(it==impl->meshes.end()) return {};
  auto entry=impl->meshes.extract(it);
  impl->counters.meshBytes-=entry.mapped().charge;
  if(entry.mapped().predicted) ++impl->counters.predictionHits;
  ++impl->counters.meshReused;
  return std::move(entry.mapped().mesh);
  }

ComponentStream::Ticket ComponentStream::request(EntityId id,Kind kind,Demand d) {
  return impl->request({id,kind},d);
  }

void ComponentStream::predictModels(std::span<const std::string_view> names) {
  impl->checkThread();
  auto& stats=impl->counters;
  auto& job=impl->modelJob;
  auto wanted=[&](const std::string& name) {
    return std::find(names.begin(),names.end(),name)!=names.end();
    };
  for(auto it=impl->attempted.begin();it!=impl->attempted.end();) {
    if(wanted(*it)) { ++it; continue; }
    if(auto found=impl->meshes.find(*it);found!=impl->meshes.end() && found->second.predicted) {
      stats.meshBytes-=found->second.charge;
      impl->meshes.erase(found);
      ++stats.predictionDrops;
      }
    it=impl->attempted.erase(it);
    }
  if(job && !job->ticket) {
    if(!wanted(job->name)) {
      impl->cancelModel(0);
      } else {
      {
      std::lock_guard lock(impl->mutex);
      if(!job->done) return;
      }
      auto done=std::move(job);
      // A speculative failure is retried by normal demand. Keep only
      // complete packs that fit without borrowing the mandatory reserve.
      if(!done->error && done->mesh->packed && !impl->meshes.contains(done->name)) {
        auto& mesh=*done->mesh;
        if(!mesh.source.replaced) mesh.source={};
        const auto charge=meshBytes(mesh)+done->name.size()+1;
        const auto total=impl->bytes->load()+impl->activeSlack()+stats.meshBytes+charge;
        if(total<=impl->limits.bytes-impl->limits.requiredReserve) {
          impl->meshes.try_emplace(done->name,std::move(done->mesh),charge,true);
          stats.meshBytes+=charge;
          impl->trimPool(impl->limits.bytes-impl->limits.requiredReserve);
          stats.peakBytes=std::max(stats.peakBytes,total);
          } else ++stats.predictionDrops;
        } else ++stats.predictionDrops;
      }
    }
  if(job || impl->reading() || impl->bytes->load()+impl->activeSlack()+stats.meshBytes>=impl->limits.bytes-impl->limits.requiredReserve)
    return;
  for(auto name:names) {
    if(impl->visuals.contains(name) || impl->meshes.contains(name) || impl->attempted.contains(name)) continue;
    impl->attempted.emplace(name);
    ++stats.predicted;
    if(LoadProbe::enabled()) Tempest::Log::i("[component-stream] predict=",name);
    impl->submitModel(name,{});
    break;
    }
  }

const ProtoMesh* ComponentStream::acquireModel(std::string_view name,bool required) {
  impl->checkThread();
  if(!impl->dispatching) throw std::logic_error("model requested outside component publication");
  if(auto found=impl->visuals.find(name);found!=impl->visuals.end()) {
    ++found->second.users;
    return found->second.model.get();
    }
  auto& job=impl->modelJob;
  if(job && job->name!=name) {
    // Urgent arrivals can replace a far request. Its cell keeps its cursor.
    if(!required && job->ticket && job->ticket!=impl->dispatching) return nullptr;
    impl->cancelModel(job->ticket);
    }
  if(job && !job->ticket)
    job->ticket=impl->dispatching;
  auto ready=job ? nullptr : takeMesh(name);
  if(ready && ready->packed) {
    ++impl->counters.packsReused;
    } else {
    if(!job) {
      impl->submitModel(name,std::move(ready));
      if(!required) return nullptr;
      }
    for(;;) {
      std::unique_lock lock(impl->mutex);
      if(!required && !job->done) return nullptr;
      LoadProbe::Publication::Scope wait(&LoadProbe::Publication::wait);
      impl->changed.wait(lock,[&]{ return job->done; });
      auto finished=std::move(job);
      lock.unlock();
      if(!finished->error) {
        if(finished->predicted) ++impl->counters.predictionHits;
        ready=std::move(finished->mesh);
        break;
        }
      if(!finished->predicted) std::rethrow_exception(finished->error);
      // Real demand can take over before predictModels discards a failure.
      ++impl->counters.predictionDrops;
      impl->submitModel(name,{});
      if(!required) return nullptr;
      }
    }
  Resources::TextureLoadScope tail(true);
  LoadProbe::Publication::Scope publish(&LoadProbe::Publication::model);
  // Publishing can substitute a proxy and discard packed levels. Only
  // headless scenes need an estimate from the pack before it is consumed.
  const bool gpu=Resources::hasGraphicsDevice();
  size_t bytes=0;
  if(!gpu) {
    const auto& p=*ready->packed;
    bytes=p.vertices.size()*sizeof(PackedMesh::Vertex)+p.indices.size()*sizeof(uint32_t)+p.indices8.size();
    }
  auto model=Resources::publishStaticVisual(name,ready->source,*ready->packed);
  if(!model) throw std::runtime_error("cannot publish static model "+std::string(name));
  if(gpu)
    for(const auto& part:model->attach)
      bytes+=part.vbo.byteSize()+part.ibo.byteSize()+part.ibo8.byteSize();
  ++impl->counters.modelsPrepared;
  auto it=impl->visuals.emplace(std::string(name),Impl::Visual{std::move(model),1,bytes}).first;
  return it->second.model.get();
  }

bool ComponentStream::retainModel(std::string_view name) {
  impl->checkThread();
  auto it=impl->visuals.find(name);
  if(it==impl->visuals.end() || it->second.hidden==it->second.users)
    throw std::logic_error("no active placement for "+std::string(name));
  auto& v=it->second;
  if(!v.hidden) {
    // Charge a shared asset once, even if some placements are still visible.
    constexpr size_t limit=16*1024*1024;
    if(v.bytes>limit-impl->counters.retainedGeometryBytes) {
      ++impl->retentionMisses;
      return false;
      }
    impl->counters.retainedGeometryBytes+=v.bytes;
    impl->peakRetainedBytes=std::max(impl->peakRetainedBytes,impl->counters.retainedGeometryBytes);
    }
  ++v.hidden;
  return true;
  }

void ComponentStream::resumeModel(std::string_view name) {
  impl->checkThread();
  auto it=impl->visuals.find(name);
  if(it==impl->visuals.end() || !it->second.hidden)
    throw std::logic_error("no hidden placement for "+std::string(name));
  auto& v=it->second;
  if(--v.hidden==0) impl->counters.retainedGeometryBytes-=v.bytes;
  }

std::shared_ptr<ProtoMesh> ComponentStream::releaseModel(std::string_view name) {
  impl->checkThread();
  auto it=impl->visuals.find(name);
  if(it==impl->visuals.end()) throw std::logic_error("unknown static model "+std::string(name));
  if(it->second.users==it->second.hidden) throw std::logic_error("still retained: "+std::string(name));
  if(--it->second.users) return {};
  ++impl->counters.modelsReleased;
  return std::move(impl->visuals.extract(it).mapped().model);
  }

void ComponentStream::adoptOwnerThread() { impl->thread=std::this_thread::get_id(); }

ComponentStream::Ticket ComponentStream::schedule(Kind kind,Reason reason,int priority,Work work) {
  if(reason==Reason::Support) throw std::invalid_argument("use commitCollision for required support");
  return impl->schedule(kind,reason,priority,std::move(work));
  }

void ComponentStream::commitCollision(std::function<void()> commit) {
  // A single reserved, synchronous slot. Never run unrelated callbacks under
  // the terrain lock or leave a borrowed terrain transaction in the queue.
  const auto ticket=impl->schedule(Kind::Collision,Reason::Support,0,[&](Time){ commit(); return true; });
  impl->dispatch(ticket,Time::max());
  }

void ComponentStream::cancel(Ticket ticket) { impl->cancel(ticket); }

ComponentStream::Status ComponentStream::status(Ticket ticket) const {
  impl->sync();
  auto it=impl->clients.find(ticket);
  if(it==impl->clients.end()) return impl->prepared.count(ticket) ? Status::Pending : Status::Missing;
  auto& slot=impl->slots.at(it->second);
  if(!slot.error.empty()) return Status::Failed;
  return slot.resident ? Status::Resident : Status::Pending;
  }

std::string ComponentStream::error(Ticket ticket) const {
  impl->sync();
  auto it=impl->clients.find(ticket);
  return it==impl->clients.end() ? std::string{} : impl->slots.at(it->second).error;
  }

void ComponentStream::pump(Frame budget) { impl->pump(budget); }

ComponentStream::Stats ComponentStream::stats() const {
  impl->sync();
  auto result=impl->counters;
  result.bytes=impl->bytes->load()+result.meshBytes;
  result.consumers=impl->consumers();
  result.pending=impl->pending.size();
  result.reading=impl->reading();
  result.openHandles=Catalogue::openHandles();
  result.poolBytes=impl->background.reserved+impl->support.reserved;
  return result;
  }

bool ComponentStream::soundChanges(std::vector<SoundLocation>& changes) {
  impl->sync();
  auto& feed=*impl->feed;
  const bool reset=!feed.listening;
  if(reset) {
    feed.listening=true;
    for(const auto& [id,obj]:impl->game.current().objects)
      if(!obj.removed && obj.sound) feed.movedSounds.insert(id);
    }
  changes.clear();
  for(auto id:feed.movedSounds) {
    auto& chain=impl->soundChains[id];
    for(auto key:chain) {
      auto it=feed.soundParents.find(key);
      it->second.erase(id);
      if(it->second.empty()) feed.soundParents.erase(it);
      }
    const auto* obj=impl->game.find(id);
    if(!obj) {
      impl->soundChains.erase(id);
      changes.push_back({id,{},-1,0});
      continue;
      }
    auto where=position(impl->game,id);
    chain=std::move(where.chain);
    for(auto key:chain) feed.soundParents[key].insert(id);
    const auto* row=impl->game.catalogueFor(obj->prototype)->find(obj->prototype);
    changes.push_back({id,where.point,row->sound->radius,row->sound->order});
    }
  feed.movedSounds.clear();
  return reset;
  }

void ComponentStream::updateView(Ticket& ticket,EntityId id,Kind kind,const ChunkResidency& view) {
  impl->sync();
  using State=ChunkResidency::State;
  auto old=State::Outside;
  if(auto it=impl->clients.find(ticket);it!=impl->clients.end()) {
    if(it->second!=Target{id,kind}) throw std::invalid_argument("wrong view component");
    auto& slot=impl->slots.at(it->second);
    auto& need=slot.needs.at(ticket);
    old=need.reason==Reason::NearView ? State::Near : State::Far;
    }
  const auto cell=position(impl->game,id).cell;
  const auto next=kind==Kind::Model ? view.cameraDesired(cell,old) : view.desired(cell,old);
  if(next==State::Outside) { cancel(ticket); ticket=0; return; }
  const auto reason=next==State::Near ? Reason::NearView : Reason::View;
  if(old==State::Outside) ticket=request(id,kind,{reason});
  else if(old!=next) {
    const Target target{id,kind};
    auto& slot=impl->slots.at(target);
    impl->pending.erase(slot.order());
    slot.needs.at(ticket).reason=reason;
    impl->enqueue(target,slot);
    }
  }

ComponentStream::Ticket ComponentStream::prefetch(EntityId id,Kind kind,double distance,double speed,uint64_t consumer) {
  impl->sync();
  if(!(distance>=0 && speed>0) || !std::isfinite(speed)) return 0;
  auto latency=impl->metrics(kind).latency;
  const auto horizon=latency+std::chrono::microseconds(8334);
  if(distance/speed>std::chrono::duration<double>(horizon).count()) return 0;
  return request(id,kind,{Reason::Prefetch,consumer,0,Clock::now()+2*horizon});
  }

bool ComponentStream::advance(Ticket& held,Ticket next) {
  if(!impl->ready(next)) return false;
  if(held!=next) cancel(held);
  held=next;
  return true;
  }

bool ComponentStream::advance(Ticket& held,Ticket next,TerrainWindow& terrain,const TerrainDemand& demand) {
  if(!impl->ready(next)) { terrain.prepare(demand); return false; }
  if(!terrain.canAdvance(demand)) { ++impl->counters.stalls; return false; }
  return advance(held,next);
  }

}
