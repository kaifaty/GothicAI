#include "worldview.h"

#include "componentqueue.h"
#include "worldentities.h"

#include <Tempest/Application>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <deque>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <utility>

#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/clusterpagepool.h"
#include "graphics/landscapefartiles.h"
#include "graphics/landscapestart.h"
#include "graphics/streamedvisual.h"
#include "graphics/aquaticflora.h"
#include "graphics/foliageauto.h"
#include "graphics/grass/grassfield.h"
#include "graphics/encodebatch.h"
#include "camera.h"
#include "shaders.h"
#include "world/chunkresidency.h"
#include "worldchunkcookedsource.h"
#include "loadprobe.h"
#include "frameprofile.h"
#include "utils/workers.h"
#include "gameservices.h"
#include "physics/dynamicworld.h"
#include "physics/worldwind.h"

using namespace Tempest;

struct WorldView::VobStreaming : std::enable_shared_from_this<VobStreaming> {
  using Queue=WorldEntities::ComponentQueue;
  Queue* runtime=nullptr;
  LoadProbe::Publication publication;
  struct Chunk {
    Queue::Ticket ticket=0;
    // A component cell queues immutable keys. Resolve the current instance
    // only when the camera actually publishes or releases it.
    std::vector<std::string_view> components;
    std::vector<StreamedVisual*> visuals;
    size_t size() const { return components.size()+visuals.size(); }
    ChunkResidency::State state = ChunkResidency::State::Outside;
    size_t cursor = 0;
    size_t unpublished = 0, missing = 0;
    bool queued = false, keepModels = false, predicted = false;
    };
  struct Key {
    int32_t first, second;
    bool component=false;
    auto operator<=>(const Key&) const = default;
    };
  static Key key(ChunkId id,const StreamedVisual& visual) {
    return {id.x,id.z,!visual.entityKey.empty()};
    }
  ChunkResidency& residency;
  VisualObjects& visuals;
  std::map<Key,Chunk> chunks;
  std::unordered_map<std::string_view,StreamedVisual*> entities;
  StreamedVisual& resolve(const Chunk& chunk,size_t i) const {
    return chunk.components.empty() ? *chunk.visuals[i] : *entities.at(chunk.components[i]);
    }
  std::vector<Key> pending;
  std::vector<std::string_view> forecast;
  uint64_t subscription = 0, cameraSubscription = 0;
  bool enabled = true, workQueued = false, started = false, firstUpdate = true;
  bool preparingArrival=false;
  ChunkResidency::Clock::time_point firstUpdateTime, previousUpdate;

  VobStreaming(ChunkResidency& residency,VisualObjects& visuals):residency(residency),visuals(visuals) {
    const auto* flag=std::getenv("OPENGOTHIC_VOB_STREAMING");
    enabled=flag==nullptr || std::strcmp(flag,"0")!=0;
    subscription=residency.subscribe([this](ChunkId id, ChunkResidency::State, ChunkResidency::State) {
      auto found=chunks.find({id.x,id.z});
      if(found!=chunks.end())
        transition(found->first,found->second,this->residency.desired(id,found->second.state));
      });
    }

  ~VobStreaming() {
    residency.unsubscribe(subscription);
    if(cameraSubscription) residency.unsubscribe(cameraSubscription);
    for(auto& [id,chunk]:chunks)
      for(size_t i=0;i<chunk.size();++i)
        resolve(chunk,i).streamView=nullptr;
    }

  ChunkResidency::State desired(Key id,ChunkResidency::State previous) const {
    // Arrival is an explicit demand for the destination even while the
    // camera is still displaying the departure effect.
    const ChunkId cell{id.first,id.second};
    return id.component && !preparingArrival ? residency.cameraDesired(cell,previous) : residency.desired(cell,previous);
    }

  void watchCamera() {
    if(cameraSubscription) return;
    cameraSubscription=residency.subscribeView([this] {
      for(auto& [id,chunk]:chunks) {
        if(!id.component) continue;
        const auto next=desired(id,chunk.state);
        // Camera demand can stay Outside while the hero walks away.
        if(next!=chunk.state || (chunk.keepModels && !keepModels(id,next)))
          transition(id,chunk,next);
        }
      });
    }

  bool keepModels(Key id,ChunkResidency::State next) const {
    // Use the existing Near window, including its exit margin. Never load a
    // model for the hero alone. Hidden instances have separate limits.
    using State=ChunkResidency::State;
    return runtime && id.component && next==State::Outside &&
           residency.desired({id.first,id.second},State::Outside)==State::Near;
    }

  bool publish(Chunk& chunk, StreamedVisual& visual,bool required=true) {
    if(visual.isViewPublished())
      return true;
    LoadProbe::Publication::Bind bind(publication);
    const bool wasMissing=visual.isViewMissing();
    const auto before=ChunkResidency::Clock::now();
    if(!visual.createView(required)) return false;
    chunk.unpublished-=visual.isViewPublished();
    chunk.missing-=wasMissing && !visual.isViewMissing();
    auto& stats=residency.vobStats();
    const double ms=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-before).count();
    ++stats.vobCreated;
    stats.vobDrawInstances+=visual.viewNodesCount();
    stats.vobPublicationMs+=ms;
    stats.vobCreateMs+=ms;
    return true;
    }

  void release(Chunk& chunk, StreamedVisual& visual,bool keepModel=false) {
    if(!visual.isViewPublished()) {
      if(!keepModel && !visual.entityKey.empty()) visual.releaseView(false);
      return;
      }
    const bool wasMissing=visual.isViewMissing();
    visual.releaseView(keepModel);
    chunk.missing+=!wasMissing && visual.isViewMissing();
    ++chunk.unpublished;
    ++residency.vobStats().vobReleased;
    }

  bool publishCell(Chunk& chunk,Queue::Time deadline) {
    // Ordinary slices keep their per-object deadline. Group required
    // placements only, and include activation in the publication timer.
    const bool hiding=chunk.state==ChunkResidency::State::Outside;
    if((hiding ? chunk.keepModels : deadline==Queue::Time::max()) &&
       !chunk.components.empty() && chunk.size()-chunk.cursor>=2) {
      VisualObjects::StaticBatch batch(visuals,chunk.size()-chunk.cursor);
      const bool done=advanceCell(chunk,deadline);
      const auto before=ChunkResidency::Clock::now();
      LoadProbe::Publication::Bind bind(publication);
      batch.activate();
      const double ms=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-before).count();
      if(!hiding) {
        residency.vobStats().vobPublicationMs+=ms;
        residency.vobStats().vobCreateMs+=ms;
        }
      return done;
      }
    return advanceCell(chunk,deadline);
    }

  bool advanceCell(Chunk& chunk,Queue::Time deadline) {
    while(chunk.cursor<chunk.size() && Queue::Clock::now()<deadline) {
      auto& visual=resolve(chunk,chunk.cursor);
      if(chunk.state==ChunkResidency::State::Outside)
        release(chunk,visual,chunk.keepModels);
      else if(!publish(chunk,visual,deadline==Queue::Time::max()))
        return false;
      ++chunk.cursor;
      }
    if(chunk.cursor<chunk.size()) return false;
    chunk.ticket=0;
    chunk.queued=false;
    return true;
    }

  void submit(Key id,Chunk& chunk) {
    using State=ChunkResidency::State;
    const auto reason=chunk.state==State::Near ? Queue::Reason::NearView : Queue::Reason::View;
    const int priority=chunk.state==State::Outside ? INT32_MIN : -int(std::min<uint32_t>(
                         residency.textureDistance({id.first,id.second}),INT32_MAX));
    chunk.ticket=runtime->schedule(WorldEntities::Kind::Model,reason,priority,
      [weak=weak_from_this(),id](Queue::Time deadline) {
        auto self=weak.lock();
        return !self || self->publishCell(self->chunks.at(id),deadline);
        });
    }

  void queue(Key id, Chunk& chunk) {
    chunk.cursor=0;
    if(chunk.queued)
      return;
    chunk.queued=true;
    if(runtime) submit(id,chunk);
    else pending.push_back(id);
    }

  void transition(Key id, Chunk& chunk, ChunkResidency::State next) {
    chunk.state=next;
    if(!enabled)
      return;
    if(runtime) {
      chunk.keepModels=keepModels(id,next);
      if(chunk.ticket) runtime->cancel(chunk.ticket);
      chunk.ticket=0;
      chunk.queued=false;
      if(chunk.size()) queue(id,chunk);
      return;
      }
    const bool immediate = !preparingArrival && (firstUpdate || residency.viewJumped());
    if(next==ChunkResidency::State::Near) {
      if(immediate) {
        for(size_t i=0;i<chunk.size();++i)
          publish(chunk,resolve(chunk,i));
        } else {
        queue(id,chunk);
        }
      }
    else if(next==ChunkResidency::State::Outside) {
      if(immediate) {
        for(size_t i=0;i<chunk.size();++i)
          release(chunk,resolve(chunk,i));
        } else {
        queue(id,chunk);
        }
      }
    else {
      queue(id,chunk);
      }
    }

  size_t pickNextPending() const {
    size_t bestIdx = 0;
    uint8_t bestTier = 3;
    uint32_t bestDist = UINT32_MAX;
    for(size_t i=0; i<pending.size(); ++i) {
      const auto key = pending[i];
      const auto found = chunks.find(key);
      if(found==chunks.end())
        return i;
      const auto st = found->second.state;
      // Priority: Near publish (0) -> Far publish (1) -> Outside release (2)
      const uint8_t tier = st==ChunkResidency::State::Near ? 0u : (st==ChunkResidency::State::Far ? 1u : 2u);
      const uint32_t dist = residency.textureDistance({key.first, key.second});
      if(tier < bestTier || (tier == bestTier && dist < bestDist)) {
        bestIdx  = i;
        bestTier = tier;
        bestDist = dist;
        if(bestTier==0 && bestDist==0)
          break;
        }
      }
    return bestIdx;
    }

  void prepare() {
    if(!started) {
      firstUpdateTime=previousUpdate=ChunkResidency::Clock::now();
      started=true;
      }
    residency.vobStats().vobPublicationMs=0;
    if(workQueued || pending.empty())
      return;
    workQueued=true;
    // A frame owns one cooperative slice prioritized by Near -> Far -> Outside and distance.
    // Retain only the small cell cursor between slices so a dense city cell never stalls a frame.
    residency.enqueue([weak=weak_from_this()](ChunkResidency::Clock::time_point deadline) {
      auto self=weak.lock();
      if(!self)
        return true;
      while(!self->pending.empty() && ChunkResidency::Clock::now()<deadline) {
        const size_t idx = self->pickNextPending();
        const auto key = self->pending[idx];
        auto found = self->chunks.find(key);
        if(found==self->chunks.end()) {
          self->pending[idx] = self->pending.back();
          self->pending.pop_back();
          continue;
          }
        auto& chunk = found->second;
        if(!self->publishCell(chunk,deadline))
          break;
        self->pending[idx] = self->pending.back();
        self->pending.pop_back();
        }
      self->workQueued=false;
      return true;
      });
    }

  void finish() {
    const auto now=ChunkResidency::Clock::now();
    if(!started) {
      firstUpdateTime=previousUpdate=now;
      started=true;
      }
    auto& stats=residency.vobStats();
    forecast.clear();
    stats.vobNear=stats.vobFar=stats.vobOutside=stats.vobPending=stats.vobNearMissing=0;
    for(auto& [key,chunk]:chunks) {
      const auto next=desired(key,chunk.state);
      if(next!=chunk.state)
        transition(key,chunk,next);
      if(runtime && chunk.queued && !chunk.ticket) submit(key,chunk);
      if(runtime && enabled && key.component) {
        // Keep the forecast through the handoff until real publication
        // reaches the placement. Never activate draws on prediction alone.
        if(next==ChunkResidency::State::Outside)
          chunk.predicted=residency.predicts({key.first,key.second},preparingArrival);
        else if(!chunk.queued)
          chunk.predicted=false;
        if(chunk.predicted) {
          for(size_t i=next==ChunkResidency::State::Outside ? 0 : chunk.cursor;
              i<chunk.size() && forecast.size()<32;++i) {
            const auto name=resolve(chunk,i).coldModel();
            if(!name.empty() && std::find(forecast.begin(),forecast.end(),name)==forecast.end())
              forecast.push_back(name);
            }
          }
        }
      switch(chunk.state) {
        case ChunkResidency::State::Near: stats.vobNear+=chunk.size(); break;
        case ChunkResidency::State::Far: stats.vobFar+=chunk.size(); break;
        case ChunkResidency::State::Outside: stats.vobOutside+=chunk.size(); break;
        }
      if(chunk.state==ChunkResidency::State::Outside)
        continue;
      stats.vobPending+=chunk.unpublished;
      if(chunk.state==ChunkResidency::State::Near)
        stats.vobNearMissing+=chunk.missing;
      }
    if(LoadProbe::enabled()) publication.flush(stats.vobPublicationMs);
    stats.vobNearMissingSeconds+=double(stats.vobNearMissing)*std::chrono::duration<double>(now-previousUpdate).count();
    previousUpdate=now;
    if(stats.vobPending==0 && stats.vobReadyMs<0)
      stats.vobReadyMs=std::chrono::duration<double,std::milli>(now-firstUpdateTime).count();
    firstUpdate=false;
    }

  size_t waiting() const {
    if(!runtime) return pending.size();
    return size_t(std::count_if(chunks.begin(),chunks.end(),[](const auto& entry){ return entry.second.queued; }));
    }
  bool ready() const { return residency.stats().vobPending==0 && !workQueued && waiting()==0; }
  std::string waitState() const {
    return "pending="+std::to_string(residency.stats().vobPending)+" queued="+std::to_string(int(workQueued))+
           " cells="+std::to_string(waiting());
    }
  };

struct WorldView::LandscapeStreaming {
  static constexpr size_t MaxReadyPacks = 8;
  struct PackedChunk {
    std::unique_ptr<PackedMesh>  mesh;
    LandscapeSeamField::RawChunk seams;
    };
  struct Job {
    size_t   index            = 0;
    uint64_t generation       = 0;
    bool     nearPriority     = false;
    bool     retryCurrentFile = false;
    bool     isFarTile        = false;
    // A Far cell of a live far tile in Detail mode: its tile waits for it, so it is packed with Near
    // priority, but a failure does not mark it nearFailed.
    bool     swapPriority     = false;
    };
  struct Chunk {
    std::unique_ptr<Landscape>   gpu;
    std::unique_ptr<PackedChunk> ready;
    size_t meshlets=0, legacyMeshlets=0;
    std::exception_ptr error;
    bool failed=false;
    bool nearFailed=false;
    bool failureReported=false;
    bool queued=false;
    bool queuedRelease=false;
    bool hiddenForSwap=false;
    uint64_t generation=0;
    };
  WorldView& view;
  ChunkResidency& residency;
  std::shared_ptr<const ChunkMeshSource> source;
  std::vector<std::vector<uint32_t>> triangles;
  std::vector<uint32_t> materials;
  LandscapePages pages;
  std::vector<Chunk> chunks;
  std::unique_ptr<LandscapeFarTiles> farTiles;
  std::mutex mutex;
  std::condition_variable wake;
  std::vector<Job> jobs;
  std::vector<size_t> syncNearBatch;
  std::deque<size_t> pendingReleases;
  std::deque<size_t> pendingTileReleases;
  size_t readyCount=0;
  size_t activePackers=0;
  size_t releasedSourceBytes=0;
  bool stopping=false;
  bool firstUpdate=true, preparingArrival=false;
  bool wasPending=true;
  double preloadMs=0;
  double initialPackMs=0;
  double initialReadMs=0; // the Near cells' reads within initialPackMs
  double initialUploadMs=0;
  uint64_t subscription=0;
  uint64_t viewSubscription=0;
  std::atomic<int32_t> focusHeroX{0}, focusHeroZ{0}, focusCamX{0}, focusCamZ{0};
  std::vector<std::thread> workers;

  LandscapeStreaming(WorldView& view, asset::WorldMesh&& mesh, ChunkResidency& residency, double preloadMs)
    :view(view),residency(residency),source(residency.table().source),
     triangles(chunkSourceLists(residency.table())),materials(PackedMesh::landscapeMaterialMap(mesh)),
     chunks(residency.table().entries.size()),preloadMs(preloadMs) {
    if(!source)
      throw std::runtime_error("Landscape streaming requires a file-backed chunk source");
    // Physics and cloth have consumed the stitched mesh (a catalogue start has none). Repacking reads only
    // the selected chunk; no dense world geometry survives on the CPU.
    releasedSourceBytes=mesh.vertices.capacity()*sizeof(mesh.vertices[0])+
                        mesh.features.capacity()*sizeof(mesh.features[0])+
                        mesh.polygons.vertex_indices.capacity()*sizeof(mesh.polygons.vertex_indices[0])+
                        mesh.polygons.feature_indices.capacity()*sizeof(mesh.polygons.feature_indices[0])+
                        mesh.polygons.material_indices.capacity()*sizeof(mesh.polygons.material_indices[0])+
                        mesh.polygons.lightmap_indices.capacity()*sizeof(mesh.polygons.lightmap_indices[0])+
                        mesh.polygons.flags.capacity()*sizeof(mesh.polygons.flags[0]);
    mesh={};
    farTiles=LandscapeFarTiles::tryCreate(*source,chunks.size());
    subscription=residency.subscribe([this](ChunkId id, ChunkResidency::State, ChunkResidency::State next) {
      const size_t i=this->residency.indexOf(id);
      if(i==size_t(-1) || cellManagedByFarTile(i))
        return;
      auto& chunk=chunks[i];
      const bool immediate=!preparingArrival && (firstUpdate || this->residency.viewJumped());
      if(next==ChunkResidency::State::Outside) {
        {
        std::lock_guard guard(mutex);
        ++chunk.generation;
        chunk.queued=false;
        takeReady(chunk);
        }
        if(chunk.gpu) {
          if(immediate) {
            releaseChunk(i,true);
            } else if(!chunk.queuedRelease) {
            chunk.queuedRelease=true;
            pendingReleases.push_back(i);
            }
          }
        }
      else if(next==ChunkResidency::State::Near && !chunk.gpu) {
        chunk.queuedRelease=false;
        if(immediate) {
          syncNearBatch.push_back(i);
          } else {
          std::lock_guard guard(mutex);
          if(chunk.nearFailed || chunk.ready)
            return;
          const bool retry=chunk.failed;
          chunk.failed=false;
          chunk.error=nullptr;
          enqueueCellJobLocked(i,true,retry);
          }
        }
      else if(next==ChunkResidency::State::Far && !chunk.gpu) {
        chunk.queuedRelease=false;
        std::lock_guard guard(mutex);
        if(chunk.failed || chunk.ready)
          return;
        enqueueCellJobLocked(i,false,false);
        }
      });
    viewSubscription=residency.subscribeView([this]() {
      updateFocusCells();
      if(farTiles)
        reconcileFarTiles();
      if(!syncNearBatch.empty())
        flushSyncNearBatch();
      });
    const size_t workerCount = Workers::serialExecution() ? 1u :
      std::clamp<size_t>(size_t(Workers::maxThreads())/2u, 1u, 4u);
    workers.reserve(workerCount);
    for(size_t w=0; w<workerCount; ++w)
      workers.emplace_back([this] { run(); });
    }

  ~LandscapeStreaming() {
    residency.unsubscribe(viewSubscription);
    residency.unsubscribe(subscription);
    {
    std::lock_guard guard(mutex);
    stopping=true;
    }
    wake.notify_all();
    for(auto& w:workers)
      w.join();
    }

  void updateFocusCells() {
    if(!residency.viewKnown())
      return;
    const auto h = ChunkId::fromPosition(residency.viewHero().x, residency.viewHero().z);
    const auto c = ChunkId::fromPosition(residency.viewCamera().x, residency.viewCamera().z);
    focusHeroX.store(h.x, std::memory_order_relaxed);
    focusHeroZ.store(h.z, std::memory_order_relaxed);
    focusCamX.store(c.x, std::memory_order_relaxed);
    focusCamZ.store(c.z, std::memory_order_relaxed);
    }

  uint32_t cellDistAtomic(ChunkId id) const {
    const int64_t hx = focusHeroX.load(std::memory_order_relaxed);
    const int64_t hz = focusHeroZ.load(std::memory_order_relaxed);
    const int64_t cx = focusCamX.load(std::memory_order_relaxed);
    const int64_t cz = focusCamZ.load(std::memory_order_relaxed);
    const int64_t dh = std::max(std::abs(int64_t(id.x)-hx), std::abs(int64_t(id.z)-hz));
    const int64_t dc = std::max(std::abs(int64_t(id.x)-cx), std::abs(int64_t(id.z)-cz));
    return uint32_t(std::min(dh, dc));
    }

  bool cellManagedByFarTile(size_t i) const {
    return farTiles!=nullptr && farTiles->tileOfCell(i)!=LandscapeFarTiles::NoTile;
    }

  bool cellWantedAsDetail(size_t i) const {
    if(residency.desired(i)==ChunkResidency::State::Outside)
      return false;
    if(!cellManagedByFarTile(i))
      return true;
    const auto& tile = farTiles->tile(farTiles->tileOfCell(i));
    return tile.mode==FarTileMode::Detail || tile.failed;
    }

  // A Far cell its live far tile is waiting for before it can give way (see farTileSwapReady).
  bool swapCritical(size_t i) const {
    if(!cellManagedByFarTile(i) || residency.desired(i)==ChunkResidency::State::Outside)
      return false;
    const auto& tile = farTiles->tile(farTiles->tileOfCell(i));
    return tile.gpu!=nullptr && (tile.mode==FarTileMode::Detail || tile.failed);
    }

  void releaseTile(size_t ti, bool immediateSeamCommit) {
    auto& tile = farTiles->tile(ti);
    tile.queuedRelease = false;
    if(!tile.gpu)
      return;
    const auto& m = farTiles->meta(ti);
    tile.gpu.reset();
    residency.recordRelease();
    view.landscapeSeams.dropChunk(LandscapeFarTiles::seamChunkId(m.tileX,m.tileZ), immediateSeamCommit);
    }

  std::unique_ptr<LandscapeFarTiles::PackedTile> takeReadyTile(LandscapeFarTiles::Tile& tile) {
    auto packed = std::move(tile.ready);
    if(packed) {
      --readyCount;
      wake.notify_one();
      }
    return packed;
    }

  void enqueueCellJobLocked(size_t i, bool nearPriority, bool retry, bool swapPriority = false) {
    if(chunks[i].queued) {
      if(nearPriority || swapPriority) {
        for(auto& j : jobs)
          if(!j.isFarTile && j.index==i) {
            j.nearPriority = j.nearPriority || nearPriority;
            j.swapPriority = j.swapPriority || swapPriority;
            wake.notify_all();
            break;
            }
        }
      return;
      }
    chunks[i].queued = true;
    jobs.push_back({i,++chunks[i].generation,nearPriority,retry,false,swapPriority});
    if(nearPriority || swapPriority)
      wake.notify_all();
    else
      wake.notify_one();
    }

  void enqueueTileJobLocked(size_t ti) {
    auto& tile = farTiles->tile(ti);
    if(tile.queued || tile.ready || tile.gpu || tile.failed)
      return;
    tile.queued = true;
    jobs.push_back({ti,++tile.generation,false,false,true});
    wake.notify_one();
    }

  void revealTileCells(size_t ti) {
    for(const uint32_t c : farTiles->cellsOf(ti)) {
      if(chunks[c].gpu && chunks[c].hiddenForSwap) {
        chunks[c].gpu->setVisible(true);
        chunks[c].hiddenForSwap = false;
        }
      }
    }

  void tryCompleteDetailSwap(size_t ti) {
    if(!farTiles)
      return;
    auto& tile = farTiles->tile(ti);
    if(!tile.gpu || (tile.mode!=FarTileMode::Detail && !tile.failed))
      return;
    std::vector<FarTileChildState> children;
    children.reserve(farTiles->cellsOf(ti).size());
    for(const uint32_t c : farTiles->cellsOf(ti)) {
      FarTileChildState s;
      s.outside = residency.desired(c)==ChunkResidency::State::Outside;
      s.ready   = chunks[c].gpu!=nullptr || chunks[c].failed;
      children.push_back(s);
      }
    if(farTileSwapReady(children)) {
      releaseTile(ti,true);
      revealTileCells(ti);
      }
    }

  void reconcileFarTiles() {
    const bool immediate = !preparingArrival && (firstUpdate || residency.viewJumped());
    for(size_t ti=0; ti<farTiles->tileCount(); ++ti) {
      auto& tile = farTiles->tile(ti);
      const auto nextMode = farTiles->evaluate(ti,residency);
      tile.mode = nextMode;
      if(nextMode==FarTileMode::Outside) {
        {
        std::lock_guard guard(mutex);
        ++tile.generation;
        tile.queued = false;
        takeReadyTile(tile);
        for(const uint32_t c : farTiles->cellsOf(ti)) {
          ++chunks[c].generation;
          chunks[c].queued = false;
          takeReady(chunks[c]);
          }
        }
        if(tile.gpu) {
          if(immediate)
            releaseTile(ti,true);
          else if(!tile.queuedRelease) {
            tile.queuedRelease = true;
            pendingTileReleases.push_back(ti);
            }
          }
        for(const uint32_t c : farTiles->cellsOf(ti)) {
          chunks[c].hiddenForSwap = false;
          if(chunks[c].gpu) {
            if(immediate)
              releaseChunk(c,true);
            else if(!chunks[c].queuedRelease) {
              chunks[c].queuedRelease = true;
              pendingReleases.push_back(c);
              }
            }
          }
        }
      else if(nextMode==FarTileMode::FarTile && !tile.failed) {
        tile.queuedRelease = false;
        {
        std::lock_guard guard(mutex);
        for(const uint32_t c : farTiles->cellsOf(ti)) {
          ++chunks[c].generation;
          chunks[c].queued = false;
          takeReady(chunks[c]);
          }
        if(!tile.gpu)
          enqueueTileJobLocked(ti);
        }
        if(tile.gpu) {
          for(const uint32_t c : farTiles->cellsOf(ti)) {
            chunks[c].hiddenForSwap = false;
            if(chunks[c].gpu) {
              releaseChunk(c,immediate);
              source->cooked().evictHierarchy(c);
              }
            }
          }
        }
      else {
        {
        std::lock_guard guard(mutex);
        ++tile.generation;
        tile.queued = false;
        takeReadyTile(tile);
        }
        // A live tile stays until every non-Outside cell is published, also after a teleport:
        // its Far cells were never resident, so dropping it early would show holes.
        const bool swapPending = tile.gpu!=nullptr;
        for(const uint32_t c : farTiles->cellsOf(ti)) {
          const auto st = residency.desired(c);
          if(st==ChunkResidency::State::Outside) {
            {
            std::lock_guard guard(mutex);
            ++chunks[c].generation;
            chunks[c].queued = false;
            takeReady(chunks[c]);
            }
            chunks[c].hiddenForSwap = false;
            if(chunks[c].gpu) {
              if(immediate)
                releaseChunk(c,true);
              else if(!chunks[c].queuedRelease) {
                chunks[c].queuedRelease = true;
                pendingReleases.push_back(c);
                }
              }
            }
          else if(!chunks[c].gpu) {
            chunks[c].queuedRelease = false;
            if(st==ChunkResidency::State::Near && immediate) {
              syncNearBatch.push_back(c);
              } else {
              std::lock_guard guard(mutex);
              if(st==ChunkResidency::State::Near) {
                if(!chunks[c].nearFailed && !chunks[c].ready) {
                  const bool retry = chunks[c].failed;
                  chunks[c].failed = false;
                  chunks[c].error  = nullptr;
                  enqueueCellJobLocked(c,true,retry);
                  }
                }
              else if(!chunks[c].failed && !chunks[c].ready) {
                enqueueCellJobLocked(c,false,false,swapPending);
                }
              }
            }
          }
        tryCompleteDetailSwap(ti);
        }
      }
    }

  void releaseChunk(size_t i, bool immediateSeamCommit) {
    auto& chunk = chunks[i];
    chunk.queuedRelease = false;
    if(!chunk.gpu)
      return;
    const auto id = residency.table().entries[i].id;
    chunk.gpu.reset();
    residency.recordRelease();
    if(view.grass)
      view.grass->dropChunk(id);
    view.shore.dropChunk(id);
    view.landscapeSeams.dropChunk(id, immediateSeamCommit);
    view.waterfallSys.dropChunk(id);
    view.riverSys.dropChunk(id);
    }

  void flushSyncNearBatch() {
    std::vector<size_t> batch;
    batch.swap(syncNearBatch);
    struct Item {
      size_t index = 0;
      bool retry = false;
      std::unique_ptr<PackedChunk> packed;
      std::exception_ptr error;
      double readMs = 0;
      };
    std::vector<Item> items;
    items.reserve(batch.size());
    std::vector<size_t> toPack;
    {
    std::lock_guard guard(mutex);
    for(const size_t i : batch) {
      auto& chunk = chunks[i];
      if(chunk.gpu || chunk.nearFailed || residency.desired(i)!=ChunkResidency::State::Near)
        continue;
      Item it;
      it.index = i;
      it.retry = chunk.failed;
      ++chunk.generation;
      chunk.queued = false;
      it.packed = takeReady(chunk);
      chunk.error = nullptr;
      if(!it.packed)
        toPack.push_back(items.size());
      items.push_back(std::move(it));
      }
    }
    if(!toPack.empty()) {
      const auto t = ChunkResidency::Clock::now();
      auto packOne = [&](size_t slotIdx) {
        auto& it = items[toPack[slotIdx]];
        try {
          if(it.retry) {
            it.packed = pack(it.index, true);
            } else {
            try {
              it.packed = pack(it.index, false, firstUpdate ? &it.readMs : nullptr);
              }
            catch(...) {
              it.packed = pack(it.index, true);
              }
            }
          }
        catch(...) {
          it.error = std::current_exception();
          }
        };
      if(toPack.size() > 1u && !Workers::serialExecution())
        Workers::parallelTasks(toPack.size(), packOne);
      else
        for(size_t k=0; k<toPack.size(); ++k)
          packOne(k);
      if(firstUpdate) {
        initialPackMs += std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-t).count();
        for(const size_t idx : toPack)
          initialReadMs += items[idx].readMs;
        }
      }
    for(auto& it : items) {
      if(it.error) {
        {
        std::lock_guard guard(mutex);
        chunks[it.index].failed = true;
        chunks[it.index].nearFailed = true;
        }
        reportFailure(it.index, it.error);
        continue;
        }
      if(!it.packed)
        continue;
      {
      std::lock_guard guard(mutex);
      chunks[it.index].failed = false;
      }
      publish(it.index, *it.packed, true);
      }
    }

  bool hasNearJobLocked() const {
    for(const auto& j : jobs)
      if(j.nearPriority || j.swapPriority)
        return true;
    return false;
    }

  Job popBestJobLocked() {
    size_t best = 0;
    uint32_t bestDist = UINT32_MAX;
    bool bestNear = false;
    const auto& entries = residency.table().entries;
    const int32_t stride = farTiles ? int32_t(farTiles->farBundle().header().tileCells) : 4;
    for(size_t k=0; k<jobs.size(); ++k) {
      const auto& j = jobs[k];
      uint32_t d = UINT32_MAX;
      if(j.isFarTile) {
        const auto& m = farTiles->meta(j.index);
        d = cellDistAtomic({m.tileX*stride + stride/2, m.tileZ*stride + stride/2});
        } else {
        d = cellDistAtomic(entries[j.index].id);
        }
      const bool urgent = j.nearPriority || j.swapPriority;
      if(k==0 || (urgent && !bestNear) || (urgent==bestNear && d < bestDist)) {
        best = k;
        bestNear = urgent;
        bestDist = d;
        }
      }
    Job ret = jobs[best];
    jobs[best] = jobs.back();
    jobs.pop_back();
    return ret;
    }

  void run() {
    Workers::setThreadName("Landscape packing");
    for(;;) {
      Job job;
      {
      std::unique_lock guard(mutex);
      // Bound ready CPU packages to MaxReadyPacks so we stay ahead of Near/Far
      // transitions without holding an unbounded second copy of the world.
      wake.wait(guard,[&] {
        return stopping || (!jobs.empty() && (readyCount < MaxReadyPacks || hasNearJobLocked()));
        });
      if(stopping)
        return;
      job = popBestJobLocked();
      if(job.isFarTile) {
        auto& tile = farTiles->tile(job.index);
        if(tile.generation!=job.generation || tile.failed) {
          tile.queued = false;
          continue;
          }
        } else {
        auto& chunk = chunks[job.index];
        if(chunk.generation!=job.generation || chunk.failed || chunk.nearFailed) {
          chunk.queued = false;
          continue;
          }
        }
      ++activePackers;
      }
      if(job.isFarTile) {
        std::unique_ptr<LandscapeFarTiles::PackedTile> packedTile;
        std::exception_ptr error;
        try {
          packedTile = farTiles->packTile(job.index);
          }
        catch(...) {
          error = std::current_exception();
          }
        std::lock_guard guard(mutex);
        auto& tile = farTiles->tile(job.index);
        if(tile.generation==job.generation) {
          tile.queued = false;
          tile.ready  = std::move(packedTile);
          tile.error  = error;
          tile.failed = bool(error);
          readyCount += tile.ready!=nullptr;
          } else {
          packedTile.reset();
          }
        --activePackers;
        continue;
        }
      std::unique_ptr<PackedChunk> packed;
      std::exception_ptr error;
      try {
        if(job.nearPriority && !job.retryCurrentFile) {
          try {
            packed = pack(job.index, false);
            }
          catch(...) {
            packed = pack(job.index, true);
            }
          } else {
          packed = pack(job.index, job.retryCurrentFile);
          }
        }
      catch(...) {
        error=std::current_exception();
        }
      std::lock_guard guard(mutex);
      if(chunks[job.index].generation==job.generation) {
        chunks[job.index].queued=false;
        chunks[job.index].ready=std::move(packed);
        chunks[job.index].error=error;
        chunks[job.index].failed=bool(error);
        if(error && job.nearPriority)
          chunks[job.index].nearFailed=true;
        readyCount+=chunks[job.index].ready!=nullptr;
        }
      else
        packed.reset();
      --activePackers;
      }
    }

  // Called with mutex held. Waking workers keeps up to MaxReadyPacks ready off-thread.
  std::unique_ptr<PackedChunk> takeReady(Chunk& chunk) {
    auto packed=std::move(chunk.ready);
    if(packed) {
      --readyCount;
      wake.notify_one();
      }
    return packed;
    }

  size_t countPendingLocked() const {
    size_t missing = 0;
    for(size_t i=0;i<chunks.size();++i)
      if(cellWantedAsDetail(i) && !chunks[i].gpu && !chunks[i].failed)
        ++missing;
    if(farTiles) {
      for(size_t ti=0; ti<farTiles->tileCount(); ++ti) {
        const auto& tile = farTiles->tile(ti);
        if(tile.mode==FarTileMode::FarTile && !tile.failed)
          missing += (tile.gpu==nullptr);
        else if((tile.mode==FarTileMode::Detail || tile.failed) && tile.gpu!=nullptr)
          ++missing;
        }
      }
    return missing;
    }

  std::string waitState() {
    std::lock_guard guard(mutex);
    const size_t missing = countPendingLocked();
    return "packing="+std::to_string(activePackers)+" ready_packs="+std::to_string(readyCount)+
           " jobs="+std::to_string(jobs.size())+" releases="+std::to_string(pendingReleases.size()+pendingTileReleases.size())+
           " residency_idle="+std::to_string(int(residency.idle()))+
           " missing_chunks="+std::to_string(missing);
    }

  bool ready() {
    std::lock_guard guard(mutex);
    if(activePackers!=0 || readyCount!=0 || !jobs.empty() || !pendingReleases.empty() ||
       !pendingTileReleases.empty() || !residency.idle())
      return false;
    return countPendingLocked()==0;
    }

  void reportTileFailure(size_t ti, std::exception_ptr error) {
    auto& tile = farTiles->tile(ti);
    if(tile.failureReported)
      return;
    tile.failureReported = true;
    const auto& m = farTiles->meta(ti);
    try {
      std::rethrow_exception(error);
      }
    catch(const std::exception& e) {
      Log::e("[world-far-tiles] tile ",m.tileX,",",m.tileZ," packing failed: ",e.what()," — falling back to per-cell Far");
      }
    catch(...) {
      Log::e("[world-far-tiles] tile ",m.tileX,",",m.tileZ," packing failed: unknown exception");
      }
    }

  void reportFailure(size_t i, std::exception_ptr error) {
    if(chunks[i].failureReported)
      return;
    chunks[i].failureReported=true;
    const auto& chunk=residency.table().entries[i];
    try {
      std::rethrow_exception(error);
      }
    catch(const std::exception& e) {
      Log::e("Landscape chunk ",chunk.id.x,",",chunk.id.z," (",chunk.file,") packing failed: ",e.what());
      }
    catch(...) {
      Log::e("Landscape chunk ",chunk.id.x,",",chunk.id.z," (",chunk.file,") packing failed: unknown exception");
      }
    }

  std::unique_ptr<PackedChunk> pack(size_t i, bool currentFile=false, double* readMs=nullptr) const {
    const auto t=ChunkResidency::Clock::now();
    auto chunk=source->catalogue() ? source->readLandscape(i,currentFile) : source->read(i,triangles[i],currentFile);
    if(readMs!=nullptr)
      *readMs+=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-t).count();
    if(view.grass)
      view.grass->addChunk(residency.table().entries[i].id,chunk.mesh);
    view.shore.addChunk(residency.table().entries[i].id,chunk.mesh);
    view.waterfallSys.addChunk(residency.table().entries[i].id,chunk.mesh);
    view.riverSys.addChunk(residency.table().entries[i].id,chunk.mesh);
    auto out = std::make_unique<PackedChunk>();
    out->mesh = packLandscapeChunkMesh(chunk,materials,residency.table().entries[i].file);
    out->seams = LandscapeSeamField::extractRaw(*out->mesh);
    return out;
    }

  void publish(size_t i, const PackedChunk& packed, bool immediateSeamCommit) {
    const auto t=ChunkResidency::Clock::now();
    const auto id=residency.table().entries[i].id;
    const Vec3 texturePosition((float(id.x)+0.5f)*ChunkId::Size,0,(float(id.z)+0.5f)*ChunkId::Size);
    Resources::TextureLoadScope textureLoadScope(true);
    const auto& mesh = *packed.mesh;
    chunks[i].gpu=std::make_unique<Landscape>(view.visuals,mesh,pages,texturePosition,&view.landscapeSeams,&id,
                                              &packed.seams,immediateSeamCommit);
    // The GPU mesh and page pool now own their data. Drop the source's full
    // WCB file while keeping the cell resident and any in-flight readers alive.
    source->cooked().evictHierarchy(i);
    chunks[i].meshlets=mesh.meshletBounds.size();
    chunks[i].legacyMeshlets=mesh.clusterLevels.empty() ? mesh.meshletBounds.size() : mesh.legacyLandscapeMeshlets;
    if(farTiles) {
      const uint32_t ti = farTiles->tileOfCell(i);
      if(ti!=LandscapeFarTiles::NoTile && farTiles->tile(ti).gpu) {
        chunks[i].gpu->setVisible(false);
        chunks[i].hiddenForSwap = true;
        tryCompleteDetailSwap(ti);
        }
      }
    const auto ms=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-t).count();
    residency.recordPublication(ms,residency.desired(i)==ChunkResidency::State::Far);
    if(firstUpdate)
      initialUploadMs+=ms;
    }

  void publishTile(size_t ti, const LandscapeFarTiles::PackedTile& packed) {
    const auto t = ChunkResidency::Clock::now();
    const auto& m = farTiles->meta(ti);
    const auto seamId = LandscapeFarTiles::seamChunkId(m.tileX,m.tileZ);
    const Vec3 texPos = farTiles->texturePosition(ti);
    Resources::TextureLoadScope textureLoadScope(true);
    auto& tile = farTiles->tile(ti);
    tile.gpu = std::make_unique<Landscape>(view.visuals,*packed.mesh,pages,texPos,&view.landscapeSeams,&seamId,
                                           &packed.seams,false);
    tile.meshlets = packed.mesh->meshletBounds.size();
    for(const uint32_t c : farTiles->cellsOf(ti)) {
      {
      std::lock_guard guard(mutex);
      ++chunks[c].generation;
      chunks[c].queued = false;
      takeReady(chunks[c]);
      }
      chunks[c].hiddenForSwap = false;
      releaseChunk(c,false);
      source->cooked().evictHierarchy(c);
      }
    const auto ms = std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-t).count();
    residency.recordPublication(ms,true);
    }

  void prepare() {
    std::vector<std::pair<size_t,std::exception_ptr>> errors;
    std::vector<std::pair<size_t,std::exception_ptr>> tileErrors;
    {
    std::lock_guard guard(mutex);
    for(size_t i=0;i<chunks.size();++i)
      if(chunks[i].error) {
        errors.emplace_back(i,std::move(chunks[i].error));
        chunks[i].error=nullptr;
        }
    if(farTiles) {
      for(size_t ti=0;ti<farTiles->tileCount();++ti) {
        auto& tile = farTiles->tile(ti);
        if(tile.error) {
          tileErrors.emplace_back(ti,std::move(tile.error));
          tile.error = nullptr;
          }
        }
      }
    }
    for(auto& error:errors)
      reportFailure(error.first,error.second);
    if(!tileErrors.empty()) {
      for(auto& error:tileErrors)
        reportTileFailure(error.first,error.second);
      reconcileFarTiles();
      }
    // Cooperative frame-budgeted publication & release:
    //   1. Drain pending Outside releases (cells and far tiles) within budget.
    //   2. Publish ready Near-ring chunks (always at least one if ready, then within budget).
    //   3. Publish at most one closest ready Far chunk or Far tile per frame within budget.
    residency.enqueue([this](ChunkResidency::Clock::time_point deadline) {
      while(!pendingReleases.empty() && ChunkResidency::Clock::now()<deadline) {
        const size_t i = pendingReleases.front();
        pendingReleases.pop_front();
        if(chunks[i].queuedRelease && !cellWantedAsDetail(i))
          releaseChunk(i,false);
        else
          chunks[i].queuedRelease=false;
        }
      while(!pendingTileReleases.empty() && ChunkResidency::Clock::now()<deadline) {
        const size_t ti = pendingTileReleases.front();
        pendingTileReleases.pop_front();
        if(farTiles && farTiles->tile(ti).queuedRelease && farTiles->tile(ti).mode==FarTileMode::Outside)
          releaseTile(ti,false);
        else if(farTiles)
          farTiles->tile(ti).queuedRelease = false;
        }
      size_t publishedNear = 0;
      for(;;) {
        size_t bestIdx = size_t(-1);
        uint32_t bestDist = UINT32_MAX;
        {
        std::lock_guard guard(mutex);
        for(size_t i=0;i<chunks.size();++i) {
          if(chunks[i].gpu || !chunks[i].ready || chunks[i].failed)
            continue;
          // Far cells a live tile waits for publish with the Near ring, so the swap completes
          // within a few frames instead of one Far cell per frame.
          if(residency.desired(i)!=ChunkResidency::State::Near && !swapCritical(i))
            continue;
          const uint32_t d = residency.textureDistance(residency.table().entries[i].id);
          if(d < bestDist) {
            bestDist = d;
            bestIdx  = i;
            }
          }
        }
        if(bestIdx==size_t(-1))
          break;
        if(publishedNear>0 && ChunkResidency::Clock::now()>=deadline)
          break;
        std::unique_ptr<PackedChunk> packed;
        {
        std::lock_guard guard(mutex);
        packed = takeReady(chunks[bestIdx]);
        }
        if(packed) {
          publish(bestIdx,*packed,residency.desired(bestIdx)==ChunkResidency::State::Near);
          ++publishedNear;
          }
        }
      if(publishedNear>0 || residency.stats().published!=publishedBefore || ChunkResidency::Clock::now()>=deadline)
        return true;
      size_t bestFar = size_t(-1);
      uint32_t bestFarDist = UINT32_MAX;
      size_t bestTile = size_t(-1);
      float  bestTileDistCm = std::numeric_limits<float>::infinity();
      {
      std::lock_guard guard(mutex);
      for(size_t i=0;i<chunks.size();++i) {
        if(chunks[i].gpu || !chunks[i].ready || chunks[i].failed ||
           !cellWantedAsDetail(i) || residency.desired(i)!=ChunkResidency::State::Far)
          continue;
        const uint32_t d = residency.textureDistance(residency.table().entries[i].id);
        if(d < bestFarDist) {
          bestFarDist = d;
          bestFar     = i;
          }
        }
      if(farTiles) {
        for(size_t ti=0;ti<farTiles->tileCount();++ti) {
          const auto& tile = farTiles->tile(ti);
          if(tile.gpu || !tile.ready || tile.failed || tile.mode!=FarTileMode::FarTile)
            continue;
          const float d = farTiles->focusDistanceCm(ti,residency.viewHero(),residency.viewCamera());
          if(d < bestTileDistCm) {
            bestTileDistCm = d;
            bestTile       = ti;
            }
          }
        }
      }
      const bool pickCell = bestFar!=size_t(-1) &&
                            (bestTile==size_t(-1) || float(bestFarDist)*float(ChunkId::Size) <= bestTileDistCm);
      if(pickCell) {
        std::unique_ptr<PackedChunk> packed;
        {
        std::lock_guard guard(mutex);
        packed = takeReady(chunks[bestFar]);
        }
        if(packed)
          publish(bestFar,*packed,false);
        }
      else if(bestTile!=size_t(-1)) {
        std::unique_ptr<LandscapeFarTiles::PackedTile> packedTile;
        {
        std::lock_guard guard(mutex);
        packedTile = takeReadyTile(farTiles->tile(bestTile));
        }
        if(packedTile && farTiles->tile(bestTile).mode==FarTileMode::FarTile)
          publishTile(bestTile,*packedTile);
        }
      return true;
      });
    publishedBefore=residency.stats().published;
    }
  uint64_t publishedBefore=0;

  void finish() {
    size_t pending=0;
    size_t readyBytes=0;
    {
    std::lock_guard guard(mutex);
    pending = countPendingLocked();
    if(firstUpdate) {
      for(size_t i=0;i<chunks.size();++i) {
        if(chunks[i].ready && chunks[i].ready->mesh) {
          const auto& packed=*chunks[i].ready->mesh;
          readyBytes+=packed.vertices.capacity()*sizeof(packed.vertices[0])+
                      packed.indices.capacity()*sizeof(packed.indices[0])+
                      packed.indices8.capacity()*sizeof(packed.indices8[0])+
                      packed.meshletBounds.capacity()*sizeof(packed.meshletBounds[0])+
                      packed.clusterLevels.capacity()*sizeof(packed.clusterLevels[0]);
          }
        }
      }
    }
    residency.setPending(pending);
    const auto pageStats=pages.stats();
    residency.setLandscapePages(pageStats.occupiedBytes,pageStats.freeBytes,pageStats.retiredBytes,pageStats.pageCount);
    if((firstUpdate || (wasPending && pending==0)) && LoadProbe::enabled()) {
      size_t nearMeshlets=0, nearLevels=0, nearLegacy=0, meshlets=0, levels=0, legacy=0;
      size_t detailCells=0, detailMeshlets=0, liveTiles=0, coveredCells=0, tileMeshlets=0;
      for(size_t i=0; i<chunks.size(); ++i) {
        const auto& cell = chunks[i];
        if(!cell.gpu)
          continue;
        ++detailCells;
        detailMeshlets += cell.meshlets;
        meshlets += cell.meshlets;
        levels += cell.gpu->levelRecordCount();
        legacy += cell.legacyMeshlets;
        if(residency.desired(i)==ChunkResidency::State::Near) {
          nearMeshlets += cell.meshlets;
          nearLevels += cell.gpu->levelRecordCount();
          nearLegacy += cell.legacyMeshlets;
          }
        }
      if(farTiles) {
        for(size_t ti=0; ti<farTiles->tileCount(); ++ti) {
          const auto& tile = farTiles->tile(ti);
          if(!tile.gpu)
            continue;
          ++liveTiles;
          coveredCells += farTiles->cellsOf(ti).size();
          tileMeshlets += tile.meshlets;
          meshlets += tile.meshlets;
          legacy += tile.meshlets;
          }
        }
      const size_t geometryStride = PackedMesh::MaxVert*sizeof(PackedMesh::Vertex)+PackedMesh::MaxPrim*4+
                                    (Shaders::options().doRtScene ? PackedMesh::MaxInd*sizeof(uint32_t) : 0);
      Log::i("[cluster-lod] near pending=",pending," near_geom_bytes=",nearMeshlets*geometryStride,
             " near_meshlets=",nearMeshlets," near_level_records=",nearLevels,
             " near_legacy_geom_bytes=",nearLegacy*geometryStride," near_legacy_meshlets=",nearLegacy);
      Log::i("[cluster-lod] live_geom_bytes=",pageStats.occupiedBytes," live_meshlets=",meshlets,
             " live_level_records=",levels," live_legacy_geom_bytes=",legacy*geometryStride,
             " live_legacy_meshlets=",legacy," level_record_bytes=",sizeof(PackedMesh::ClusterLevel));
      Log::i("[cluster-lod] level_buffer_bytes_prior_frame=",view.visuals.clusters().levelBufferBytes(),
             " reserved_geom_bytes=",pageStats.occupiedBytes+pageStats.freeBytes+pageStats.retiredBytes);
      if(farTiles) {
        Log::i("[world-far-tiles] live_tiles=",liveTiles," covered_cells=",coveredCells,
               " tile_meshlets=",tileMeshlets," detail_cells=",detailCells," detail_meshlets=",detailMeshlets);
        }
      }
    wasPending = pending!=0;
    if(firstUpdate) {
      if(LoadProbe::enabled()) {
        size_t sourceBytes=source->memoryBytes()+materials.capacity()*sizeof(materials[0])+
                           (farTiles ? farTiles->memoryBytes() : 0);
        for(const auto& list:triangles)
          sourceBytes+=list.capacity()*sizeof(list[0]);
        LoadProbe::mark("landscape_pack",initialPackMs,"near_chunks="+std::to_string(residency.stats().near)+" read_ms="+std::to_string(initialReadMs));
        LoadProbe::mark("landscape_view",preloadMs+initialPackMs+initialUploadMs,
                        "streaming=1 published="+std::to_string(residency.stats().published)+
                        " source_geometry_bytes="+std::to_string(sourceBytes)+
                        " ready_geometry_bytes="+std::to_string(readyBytes)+
                        " released_source_bytes="+std::to_string(releasedSourceBytes));
        }
      firstUpdate=false;
      }
    }
  };

WorldView::WorldView(const PackedMesh& wmesh, std::string_view skyPreset)
    : WorldView(wmesh.bbox(),skyPreset) {
  land=std::make_unique<Landscape>(visuals,wmesh,&landscapeSeams);
  shore.addPackedMesh(wmesh);
  waterfallSys.addPackedMesh(wmesh);
  riverSys.addPackedMesh(wmesh);
  }

WorldView::WorldView(std::pair<Vec3,Vec3> bounds, std::string_view skyPreset)
    : aabb(bounds), gSky(skyPreset), gLights(sGlobal), houses(Resources::worldOverrideDir(skyPreset)),
    decals(WorldDecalData::loadWorldDecals(Resources::worldOverrideDirs(skyPreset))),
    visuals(sGlobal,bounds), objGroup(visuals), pfxGroup(*this,sGlobal,visuals),
    worldContent(Resources::worldOverrideDir(skyPreset)),
    hair(std::make_unique<HairRenderer>(sGlobal,visuals,&gLights)),
    clothGpu(std::make_unique<ClothGpu>(sGlobal)),
    gpuPfx(std::make_unique<GpuParticles>(sGlobal)) {
  pfxGroup.resetTicks();
  // how open a fire's place is to the wind (particles.d "wind"): none under a roof within 30 m, a third behind a
  // wall within 6 m upwind. Static geometry only; without a physics world every place is open
  pfxGroup.setShelter([](const Vec3& at, const Vec3& wind) -> std::optional<float> {
    const auto* physics = GameServices::inst().physicsWorld();
    if(physics==nullptr)
      return 1.f;
    const Vec3 from = at+Vec3(0,30,0);
    // A detached camera can see fires outside the player's physics window.
    const Vec3 above = from+Vec3(0,3000,0);
    if(!physics->terrainReady(from,above))
      return std::nullopt;
    if(physics->rayStatic(from,above).hasCol)
      return 0.f;
    const Vec3  flat = Vec3(wind.x,0,wind.z);
    const float len  = flat.length();
    if(len>0) {
      const auto upwind = from-flat*(600.f/len);
      if(!physics->terrainReady(from,upwind))
        return std::nullopt;
      if(physics->rayStatic(from,upwind).hasCol)
        return 0.35f;
      }
    return 1.f;
    });
  // particles.d "land": a falling drop meets the ground, a wall or a roof, not a man (static geometry only)
  pfxGroup.setGround([](const Vec3& from, const Vec3& to, Vec3& hit) {
    const auto* physics = GameServices::inst().physicsWorld();
    if(physics==nullptr || from==to || !physics->terrainReady(from,to))
      return false;
    const auto r = physics->rayStatic(from, to);
    if(!r.hasCol)
      return false;
    // a hair off the surface, so the landing effect is not born inside it
    hit = r.v + r.n*2.f;
    return true;
    });
  // Overhead roof/eave shelter check for per-NPC hair wetness (Phase H3): 3 static upward rays
  // (straight up + 2 slight offsets for smooth transitions under porch eaves), 0 rays in dry weather.
  hair->setShelter([](const Vec3& headPos) {
    const auto* physics = GameServices::inst().physicsWorld();
    if(physics==nullptr)
      return 1.f;
    const Vec3 from = headPos + Vec3(0.f, 15.f, 0.f);
    int open = 0;
    if(!physics->rayStatic(from, from + Vec3(0.f,  3000.f, 0.f)).hasCol)
      ++open;
    if(!physics->rayStatic(from, from + Vec3(35.f, 3000.f, 0.f)).hasCol)
      ++open;
    if(!physics->rayStatic(from, from + Vec3(0.f,  3000.f, 35.f)).hasCol)
      ++open;
    return float(open) / 3.f;
    });
  sGlobal.setHouses(houses.houses());
  wetZones=WetZones::load(worldContent);
  sGlobal.setWetZones(wetZones);
  if(!decals.empty())
    Log::i("decals: ", decals.size(), " entries");
  // A scene without a single lamp still binds the (empty) light buffer: VSM visibility reads it unconditionally
  sGlobal.lights = &gLights.lightsSsbo();
  }

void WorldView::setWorldDecals(std::vector<WorldDecalData::Decal> list) {
  WorldDecalData::sortDecals(list);
  decals = std::move(list);
  }

WorldView::~WorldView() {
  // cmd buffers must not be in use
  Resources::waitIdle();
  aquatic.clear();
  forest.clear();
  streaming.reset();
  staticLandChunks.clear();
  staticPages.reset();
  landscapeSeams.clear(&sGlobal);
  hair.reset();
  clothGpu.reset();
  grass.reset();
  vobStreaming.reset();
  }

void WorldView::loadCompleteLandscape(const asset::WorldMesh& landscape, const ChunkTable& chunks) {
  const auto started = LoadProbe::now();
  const auto& source = chunks.source;
  if(!source || !source->catalogue())
    throw std::runtime_error("WorldView::loadCompleteLandscape requires a catalogue chunk source");
  const auto materials = PackedMesh::landscapeMaterialMap(landscape);
  std::vector<size_t> nonEmpty;
  nonEmpty.reserve(chunks.entries.size());
  for(size_t i=0; i<chunks.entries.size(); ++i)
    if(chunks.entries[i].triangleCount!=0)
      nonEmpty.push_back(i);

  staticLandChunks.clear();
  staticPages = std::make_unique<LandscapePages>();
  staticLandChunks.reserve(nonEmpty.size());

  // Process in bounded parallel waves so peak CPU memory stays small even on x16 worlds.
  constexpr size_t Batch = 16;
  struct PackedItem {
    std::unique_ptr<PackedMesh>  mesh;
    LandscapeSeamField::RawChunk seams;
    double                       readMs = 0;
    std::exception_ptr           error;
    };
  double totalReadMs = 0;
  size_t totalVerts = 0, totalIndices = 0, totalMeshletBytes = 0;
  std::mutex auxMutex;
  for(size_t base=0; base<nonEmpty.size(); base+=Batch) {
    const size_t count = std::min(Batch, nonEmpty.size()-base);
    std::vector<PackedItem> items(count);
    auto packOne = [&](size_t k) {
      const size_t idx = nonEmpty[base+k];
      auto& it = items[k];
      try {
        const auto tRead = LoadProbe::now();
        WorldChunkMesh chunk;
        try {
          chunk = source->readLandscape(idx, false);
          }
        catch(...) {
          chunk = source->readLandscape(idx, true);
          }
        it.readMs = LoadProbe::msSince(tRead);
        if(chunk.mesh.polygons.material_indices.empty())
          return;
        const auto cellId = chunks.entries[idx].id;
        {
        std::lock_guard guard(auxMutex);
        shore.addChunk(cellId, chunk.mesh);
        waterfallSys.addChunk(cellId, chunk.mesh);
        riverSys.addChunk(cellId, chunk.mesh);
        }
        it.mesh  = packLandscapeChunkMesh(chunk, materials, chunks.entries[idx].file);
        it.seams = LandscapeSeamField::extractRaw(*it.mesh);
        }
      catch(...) {
        it.error = std::current_exception();
        }
      };
    if(count>1u && !Workers::serialExecution())
      Workers::parallelTasks(count, packOne);
    else
      for(size_t k=0; k<count; ++k)
        packOne(k);

    Resources::TextureLoadScope textureLoadScope(true);
    for(size_t k=0; k<count; ++k) {
      auto& it = items[k];
      totalReadMs += it.readMs;
      if(it.error)
        std::rethrow_exception(it.error);
      if(!it.mesh || it.mesh->indices.empty())
        continue;
      const auto& entry = chunks.entries[nonEmpty[base+k]];
      const Vec3 texturePosition((float(entry.id.x)+0.5f)*ChunkId::Size, 0, (float(entry.id.z)+0.5f)*ChunkId::Size);
      totalVerts        += it.mesh->vertices.size();
      totalIndices      += it.mesh->indices.size();
      totalMeshletBytes += it.mesh->vertices.size()*sizeof(it.mesh->vertices[0]) +
                           it.mesh->indices.size()*sizeof(it.mesh->indices[0]);
      staticLandChunks.push_back(std::make_unique<Landscape>(
        visuals, *it.mesh, *staticPages, texturePosition, &landscapeSeams, &entry.id, &it.seams, false));
      }
    }
  if(LoadProbe::enabled())
    LoadProbe::mark("landscape_pack", LoadProbe::msSince(started),
                    "chunks="+std::to_string(staticLandChunks.size())+" read_ms="+std::to_string(totalReadMs)+
                    " vertices="+std::to_string(totalVerts)+" indices="+std::to_string(totalIndices)+
                    " meshlet_bytes="+std::to_string(totalMeshletBytes));
  }

void WorldView::startLandscapeStreaming(asset::WorldMesh&& mesh, ChunkResidency& residency, double preloadMs) {
  Grass::setForestFernsSuppressed(FoliageAuto::enabled() && ForestField::envFieldEnabled() && ForestField::hasSingleSpeciesPack());
  if(Grass::enabled().mode!=Grass::Off && Resources::materialMapsEnabled()) {
    std::vector<ChunkId> ids;
    for(auto& e:residency.table().entries)
      if(e.triangleCount!=0)
        ids.push_back(e.id);
    grass=std::make_unique<GrassField>(sGlobal,std::move(ids),worldContent);
    }
  streaming=std::make_unique<LandscapeStreaming>(*this,std::move(mesh),residency,preloadMs);
  }

void WorldView::startVobStreaming(ChunkResidency& residency) {
  vobStreaming=std::make_shared<VobStreaming>(residency,visuals);
  }

void WorldView::retireStatic(std::shared_ptr<ProtoMesh> model) {
  for(const auto& mesh:model->attach) {
    visuals.invalidate(mesh);
    if(Shaders::options().doRtScene) sGlobal.rtScene.forget(mesh);
    }
  // Recording has joined. GPU work from previous frames may still own the
  // vertex buffers, BLAS, impostor textures and tree pages.
  Resources::recycle(std::move(model));
  }

void WorldView::setComponentQueue(WorldEntities::ComponentQueue* queue) {
  if(vobStreaming) vobStreaming->runtime=queue;
  }

void WorldView::addVob(StreamedVisual& visual, ChunkId id) {
  if(!vobStreaming)
    return;
  if(!visual.entityKey.empty() && !vobStreaming->entities.emplace(visual.entityKey,&visual).second)
    throw std::runtime_error("duplicate static visual: "+std::string(visual.entityKey));
  visual.streamView=this;
  visual.streamCell=id;
  auto& streaming=*vobStreaming;
  const auto key=VobStreaming::key(id,visual);
  if(key.component) streaming.watchCamera();
  auto& chunk=streaming.chunks[key];
  if(key.component) chunk.components.push_back(visual.entityKey);
  else chunk.visuals.push_back(&visual);
  chunk.unpublished+=!visual.isViewPublished();
  chunk.missing+=visual.isViewMissing();
  chunk.cursor=0;
  const auto next=streaming.desired(key,chunk.state);
  if(streaming.runtime && streaming.enabled) {
    if(chunk.state!=next)
      streaming.transition(key,chunk,next);
    else if((next!=ChunkResidency::State::Outside)!=visual.isViewPublished())
      streaming.queue(key,chunk);
    else if(key.component && next==ChunkResidency::State::Outside && !chunk.keepModels)
      visual.releaseView(false);
    return;
    }
  chunk.state=next;
  if(!streaming.enabled || chunk.state==ChunkResidency::State::Near)
    streaming.publish(chunk,visual);
  else if(chunk.state==ChunkResidency::State::Far)
    streaming.queue(key,chunk);
  }

void WorldView::removeVob(StreamedVisual& visual, bool release) {
  auto& streaming=*vobStreaming;
  auto& chunk=streaming.chunks.at(VobStreaming::key(visual.streamCell,visual));
  if(release)
    streaming.release(chunk,visual);
  chunk.unpublished-=!visual.isViewPublished();
  chunk.missing-=visual.isViewMissing();
  auto erase=[](auto& entries,auto value) {
    auto it=std::find(entries.begin(),entries.end(),value);
    *it=entries.back();
    entries.pop_back();
    };
  if(visual.entityKey.empty()) erase(chunk.visuals,&visual);
  else {
    erase(chunk.components,visual.entityKey);
    streaming.entities.erase(visual.entityKey);
    }
  chunk.cursor=0;
  if(streaming.runtime && !chunk.size()) {
    if(chunk.ticket) streaming.runtime->cancel(chunk.ticket);
    chunk.ticket=0;
    chunk.queued=false;
    }
  visual.streamView=nullptr;
  }

void WorldView::moveVob(StreamedVisual& visual, ChunkId id) {
  removeVob(visual,false);
  addVob(visual,id);
  auto& chunk=vobStreaming->chunks.at(VobStreaming::key(id,visual));
  if(!vobStreaming->runtime && vobStreaming->enabled && chunk.state==ChunkResidency::State::Outside)
    vobStreaming->release(chunk,visual);
  }

void WorldView::replaceVob(StreamedVisual& previous, StreamedVisual& next) {
  auto& chunk=vobStreaming->chunks.at(VobStreaming::key(previous.streamCell,previous));
  if(previous.entityKey.empty())
    *std::find(chunk.visuals.begin(),chunk.visuals.end(),&previous)=&next;
  next.streamView=this;
  next.streamCell=previous.streamCell;
  next.entityKey=std::exchange(previous.entityKey,{});
  if(!next.entityKey.empty())
    vobStreaming->entities.at(next.entityKey)=&next;
  previous.streamView=nullptr;
  }

void WorldView::prepareLandscapeWork(bool preparingArrival) {
  if(streaming) {
    streaming->preparingArrival=preparingArrival;
    streaming->prepare();
    }
  if(vobStreaming) {
    vobStreaming->preparingArrival=preparingArrival;
    vobStreaming->prepare();
    }
  }

std::span<const std::string_view> WorldView::predictedModels() const {
  if(!vobStreaming) return {};
  return vobStreaming->forecast;
  }

void WorldView::finishLandscapeUpdate() {
  if(streaming)
    streaming->finish();
  if(vobStreaming)
    vobStreaming->finish();
  }

WorldView::Arrival WorldView::arrivalView(const Tempest::Vec3& at) const {
  if(!streaming && !vobStreaming)
    return Arrival::Ready;
  auto& cells=streaming ? streaming->residency : vobStreaming->residency;
  const auto center=ChunkId::fromPosition(at.x,at.z);
  const auto nearby=[&](ChunkId id) {
    return std::abs(int64_t(id.x)-center.x)<=ChunkResidency::NearRadius &&
           std::abs(int64_t(id.z)-center.z)<=ChunkResidency::NearRadius;
    };
  if(!cells.viewKnown() || ChunkId::fromPosition(cells.viewHero().x,cells.viewHero().z)!=center)
    return Arrival::Pending;
  if(streaming) {
    std::lock_guard guard(streaming->mutex);
    for(size_t i=0;i<streaming->chunks.size();++i) {
      const auto& cell=cells.table().entries[i];
      if(cell.triangleCount==0 || !nearby(cell.id))
        continue;
      const auto& chunk=streaming->chunks[i];
      if(chunk.nearFailed)
        return Arrival::Failed;
      if(!chunk.gpu || chunk.hiddenForSwap)
        return Arrival::Pending;
      }
    }
  if(vobStreaming && vobStreaming->enabled) {
    for(auto& [key,chunk]:vobStreaming->chunks) {
      if(!nearby({key.first,key.second}))
        continue;
      if(chunk.queued)
        return Arrival::Pending;
      if(chunk.unpublished || chunk.missing)
        return Arrival::Failed;
      }
    }
  // Near geometry is published with usable base mips. The global texture
  // queue also includes distant decorations and optional quality upgrades.
  return Arrival::Ready;
  }

bool WorldView::landscapeReady() const {
  return (!streaming || streaming->ready()) && (!vobStreaming || vobStreaming->ready()) && Resources::texturesReady();
  }

std::string WorldView::landscapeWaitState() const {
  std::string ret="landscape: "+(streaming ? streaming->waitState() : std::string("whole"));
  if(vobStreaming)
    ret+="; vobs: "+vobStreaming->waitState();
  return ret+"; textures: "+Resources::texturesWaitState();
  }

const LightSource& WorldView::mainLight() const {
  return gSky.sunLight();
  }

const Tempest::Vec3& WorldView::ambientLight() const {
  return gSky.ambientLight();
  }

std::pair<Vec3, Vec3> WorldView::bbox() const {
  return aabb;
  }

bool WorldView::isInPfxRange(const Vec3& pos) const {
  return pfxGroup.isInPfxRange(pos);
  }

void WorldView::preFrameUpdate(const Camera& camera, uint64_t tickCount, uint8_t fId) {
  FrameProfile::Scope all(FrameProfile::Zone::WorldPreFrame);
  const auto ldir = gSky.sunLight().dir();
  Tempest::Matrix4x4 shadow   [Resources::ShadowLayers];
  Tempest::Matrix4x4 shadowLwc[Resources::ShadowLayers];
  for(size_t i=0; i<Resources::ShadowLayers; ++i) {
    shadow   [i] = camera.viewShadow(ldir,i);
    shadowLwc[i] = camera.viewShadowLwc(ldir,i);
    }

  sGlobal.setViewProject(camera.view(),camera.projective(),camera.zNear(),camera.zFar(),shadow);
  sGlobal.setViewLwc(camera.viewLwc(),camera.projective(),shadowLwc);
  // OPENGOTHIC_VSM_SUN_ANCHOR=0: the light's space turns about the world's origin
  static const bool sunAnchor = [] {
    const char* v = std::getenv("OPENGOTHIC_VSM_SUN_ANCHOR");
    return v==nullptr || std::string_view(v)!="0";
    }();
  const auto vsmSun = camera.vsmSunView(ldir, sunAnchor ? vsmSunAnchor.follow(camera.originLwc(), ldir) : VsmSunGrid::Vec3d());
  sGlobal.setViewVsm(vsmSun.view, vsmSun.viewLwc, vsmSun.pageOrigin, vsmSun.depthAnchor);
  sGlobal.originLwc = camera.originLwc();
  sGlobal.setUnderWater(camera.isInWater());
  sGlobal.setSky(gSky);
  sGlobal.setWorld(*this);
  { FrameProfile::Scope z(FrameProfile::Zone::HousesTick); houses.tick(gSky.dayHour()); }
  {
    const auto* physics = GameServices::inst().physicsWorld();
    AquaticField::BedQueryFn bedQuery;
    if(physics != nullptr) {
      bedQuery = [physics](float x, float z, float refY, float& outBedY) {
        const auto r = physics->rayStatic(Vec3(x, refY + 260.f, z), Vec3(x, refY - 420.f, z));
        if(!r.hasCol)
          return false;
        outBedY = r.v.y;
        return true;
        };
      }
    aquatic.update(shore, waterfallSys, objGroup, bedQuery, AquaticFlora::enabled());
    ForestField::GroundQueryFn groundQuery;
    if(physics != nullptr) {
      groundQuery = [physics](float x, float z, float refY, float& outGroundY, Vec3& outNormal) {
        // Query ONLY the terrain mesh (C_Landscape), never fallen logs, boulders, fences or props.
        const auto land = physics->floorRay(Vec3(x, refY + 140.f, z), 420.f);
        if(!land.hasCol)
          return false;
        // Reject solid rock ledges, stone paving, wooden planks/bridges and water faces.
        if(land.mat == asset::MaterialGroup::STONE ||
           land.mat == asset::MaterialGroup::WOOD  ||
           land.mat == asset::MaterialGroup::METAL ||
           land.mat == asset::MaterialGroup::WATER)
          return false;
        // Reject spots covered by a boulder, fallen log or static prop resting on the terrain.
        const auto cover = physics->rayStatic(Vec3(x, land.v.y + 95.f, z), Vec3(x, land.v.y + 8.f, z));
        if(cover.hasCol && cover.v.y > land.v.y + 8.f && cover.v.y < land.v.y + 92.f)
          return false;
        outGroundY = land.v.y;
        outNormal  = land.n;
        return true;
        };
      }
    forest.update(shore, objGroup, groundQuery, FoliageAuto::enabled());
  }

  pfxGroup.setViewerPos(camera.originLwc());
  // the same wind as the cloth's and the vegetation's, m/s -> cm/ms
  const auto windMs = WorldWind::sample(tickCount, sGlobal.windPeriod, sGlobal.zWindEnabled, sGlobal.windScale);
  pfxGroup.setWind(windMs*0.1f);
  // Stage 3 ElementalField CPU step + GPU EnvField clipmap + GpuParticles VFX feed (0 ms when empty)
  {
    const float elemDt = (elemLastTick > 0u && tickCount >= elemLastTick)
                           ? std::clamp(float(tickCount - elemLastTick) * 0.001f, 0.f, 0.05f) : 0.f;
    elemLastTick = tickCount;
    if(!elemField.empty()) {
      std::vector<ElementalField::VfxEvent> vfx;
      elemField.tick(elemDt, windMs, gpuPfx ? &vfx : nullptr);
      if(gpuPfx) {
        for(const auto& ev : vfx) {
          if(ev.kind == ElementalField::VfxEvent::Kind::FireSparks) {
            auto sp = GpuPfx::preset(GpuPfx::Kind::Sparks, ev.pos + Vec3(0.f, 18.f, 0.f), 6u);
            sp.radius = 42.f; sp.speedMin = 90.f; sp.speedMax = 240.f;
            gpuPfx->emit(sp);
            auto em = GpuPfx::preset(GpuPfx::Kind::Embers, ev.pos + Vec3(0.f, 12.f, 0.f), 3u);
            em.radius = 45.f;
            gpuPfx->emit(em);
            } else if(ev.kind == ElementalField::VfxEvent::Kind::Steam) {
            auto st = GpuPfx::preset(GpuPfx::Kind::Steam, ev.pos + Vec3(0.f, 16.f, 0.f), 5u);
            st.radius = 48.f; st.sizeMin = 18.f; st.sizeMax = 34.f;
            gpuPfx->emit(st);
            } else {
            auto sn = GpuPfx::preset(GpuPfx::Kind::Snow, ev.pos + Vec3(0.f, 55.f, 0.f), 4u);
            sn.radius = 55.f; sn.speedMin = 15.f; sn.speedMax = 45.f;
            gpuPfx->emit(sn);
            }
          }
        }
      }
    envMap.update(elemField, camera.originLwc());
    const auto& ep = envMap.params();
    sGlobal.setEnvField(envMap.active() ? Vec4(ep.originX, ep.originZ, ep.invExtent, 1.f) : Vec4(),
                        envMap.active() ? &envMap.texture() : nullptr);

    // Pooled dynamic flickering fire lights for active ElementalField clusters (0 lights & 0 ms when idle).
    if(!ElementalCfg::enabled() || elemField.empty()) {
      if(!elemLights.empty())
        elemLights.clear();
      } else {
      std::vector<ElementalField::FireLight> fireLights;
      elemField.collectFireLights(fireLights, float(tickCount) * 0.001f, 8u);
      if(elemLights.size() > fireLights.size())
        elemLights.resize(fireLights.size());
      while(elemLights.size() < fireLights.size()) {
        asset::LightPreset preset;
        preset.preset = "ELEMENTAL_FIRE";
        preset.range  = 420.f;
        auto l = gLights.add(preset);
        l.setVolScale(1.35f);
        elemLights.push_back(std::move(l));
        }
      for(size_t i = 0; i < fireLights.size(); ++i) {
        elemLights[i].setPosition(fireLights[i].pos);
        elemLights[i].setRange(fireLights[i].rangeCm);
        elemLights[i].setColor(fireLights[i].color);
        elemLights[i].setEnabled(true);
        }
      }
  }
  if(clothGpu)
    clothGpu->tick(tickCount);

  static const bool parallelPrep = [] {
    const char* e = std::getenv("OPENGOTHIC_PARALLEL_PREP");
    return e==nullptr || e[0]!='0';
    }();
  if(parallelPrep && !Workers::serialExecution() && pfxGroup.worthParallelTick()) {
    bool pfxTicked = false;
    {
    FrameProfile::Scope z(FrameProfile::Zone::PfxTick);
    Workers::parallelTasks(2,[&](size_t taskIdx) {
      if(taskIdx==0) {
        pfxTicked = pfxGroup.tickEmitters(tickCount);
        } else {
        gLights.tick(tickCount);
        gLights.ensureSpatialGrid();
        }
      });
    if(pfxTicked)
      pfxGroup.buildAllSsbo(true);
    }
    if(gpuPfx)
      gpuPfx->tick(tickCount);
    } else {
    { FrameProfile::Scope z(FrameProfile::Zone::PfxTick);    pfxGroup.tick(tickCount); }
    if(gpuPfx)
      gpuPfx->tick(tickCount);
    { FrameProfile::Scope z(FrameProfile::Zone::LightsTick); gLights.tick(tickCount);  }
    }
  // The fixed shader budget applies to visible zones, not to the world.
  if(wetZones.size()>WetZones::MaxZones) {
    const auto eye=camera.originLwc();
    std::partial_sort(wetZones.begin(),wetZones.begin()+WetZones::MaxZones,wetZones.end(),
                      [&](const auto& a,const auto& b) {
      return (eye-a.center).quadLength()<(eye-b.center).quadLength();
      });
    sGlobal.setWetZones(wetZones);
    }
  const bool gpuStreams=!streamSys->empty() && !Shaders::inst().waterfallExpand.isEmpty();
  streamSys->prepare(camera.originLwc(),fId,gpuStreams,sGlobal.viewProject());
  sGlobal.plungeWaves = streamSys->waves();
  sGlobal.setTime(tickCount);
  if(grass) {
    FrameProfile::Scope z(FrameProfile::Zone::GrassUpdate);
    grass->update();
    grassBend.prepare(sGlobal, camera.originLwc(), tickCount, Grass::bendEnabled() && grass->hasLiveCells());
    } else {
    grassBend.prepare(sGlobal, camera.originLwc(), tickCount, false);
    }
  landscapeSeams.commit(sGlobal, !streaming || streaming->ready());
  { FrameProfile::Scope z(FrameProfile::Zone::CommitUbo); sGlobal.commitUbo(fId); }

  {
  FrameProfile::Scope pfx(FrameProfile::Zone::PfxPrepare);
  pfxGroup.preFrameUpdate(fId);
  }
  visuals .preFrameUpdate(fId);
  }

void WorldView::setMotionVectors(bool enabled, const Tempest::Matrix4x4& reprojectClip,
                                 const Tempest::Matrix4x4& viewProjectPrev) {
  sGlobal.setMotion(enabled, reprojectClip, viewProjectPrev);
  visuals.setInstanceHistory(enabled);
  }

void WorldView::setTaaReactiveLref(float lref) {
  sGlobal.setTaaReactiveLref(lref);
  }

void WorldView::prepareGlobals(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  sGlobal.prepareGlobals(cmd, fId);
  gLights.prepareGlobals(cmd, fId);
  visuals.prepareGlobals(cmd, fId);
  }

void WorldView::setGbuffer(const Texture2d& diffuse, const Texture2d& norm) {
  sGlobal.gbufDiffuse = &diffuse;
  sGlobal.gbufNormals = &norm;
  sGlobal.setResolution(uint32_t(diffuse.w()),uint32_t(diffuse.h()));
  }

void WorldView::setShadowMaps(const Tempest::Texture2d* sh[]) {
  const Texture2d* shadow[Resources::ShadowLayers] = {};
  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    if(sh[i]==nullptr || sh[i]->isEmpty())
      shadow[i] = &Resources::fallbackBlack(); else
      shadow[i] = sh[i];
  sGlobal.setShadowMap(shadow);
  }

void WorldView::setVirtualShadowMap(bool enabled,
                                    const Tempest::ZBuffer&       pageData,
                                    const Tempest::StorageImage&  pageTbl,
                                    const Tempest::StorageImage&  pageHiZ,
                                    const Tempest::StorageBuffer& pageList)  {
  sGlobal.setVirtualShadowMap(enabled, pageData, pageTbl, pageHiZ, pageList);
  }

void WorldView::setHiZ(const Tempest::Texture2d& hiZ) {
  sGlobal.setHiZ(hiZ);
  }

void WorldView::setSceneImages(const Tempest::Texture2d& clr, const Tempest::Texture2d& depthAux, const Tempest::ZBuffer& depthNative) {
  sGlobal.sceneColor = &clr;
  sGlobal.sceneDepth = &depthAux;
  sGlobal.zbuffer    = &textureCast<const Texture2d&>(depthNative);
  }

void WorldView::setFog(const Tempest::StorageImage& lut, const Tempest::StorageImage& lutMs) {
  sGlobal.setFog(&lut, &lutMs);
  }

void WorldView::setIrradianceLut(const Tempest::StorageImage& lut) {
  sGlobal.setIrradianceLut(&lut);
  }

void WorldView::setWindEnabled(bool enabled, uint64_t period) {
  sGlobal.zWindEnabled = enabled && period>0;
  sGlobal.windPeriod   = period;
  }

void WorldView::setClothWind(bool enabled, float scale) {
  sGlobal.legacyWind = !enabled;
  sGlobal.windScale = scale;
  }

void WorldView::setOriginalClothMesh(const PackedMesh& mesh) {
  originalCloth=std::make_unique<Landscape>(visuals,mesh);
  }

void WorldView::setOriginalClothVisible(bool visible) {
  if(originalCloth)
    originalCloth->setVisible(visible);
  }

void WorldView::dbgLights(DbgPainter& p) const {
  gLights.dbgLights(p);
  }

void WorldView::updateFrustrum(const Frustrum fr[]) {
  for(uint8_t i=0; i<SceneGlobals::V_Count; ++i)
    sGlobal.frustrum[i] = fr[i];
  }

void WorldView::visibilityPass(Tempest::Encoder<Tempest::CommandBuffer>& cmd, int pass, bool history,
                               bool visBufferActive, bool skipVisEligible) {
  cmd.setDebugMarker("Visibility");
  visuals.visibilityPass(cmd, pass, history, visBufferActive, skipVisEligible);
  }

bool WorldView::hasPagedVisBufferInstances(uint32_t hiddenTypes) const {
  return ClusterPagePool::inst().hasVisBufferInstances(&visuals, hiddenTypes);
  }

bool WorldView::hasSkinnedVisBufferCmds(uint32_t hiddenTypes) const {
  return visuals.treeHistoryCommands().hasSkinnedVisCmds(hiddenTypes);
  }

void WorldView::visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  visuals.visibilityStats(cmd, fId);
  }

void WorldView::visibilityVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                              const Tempest::StorageBuffer* vsmPageListOverride, DrawCommands::VsmPassMode mode,
                              const Tempest::StorageBuffer* vsmStaticDirtyInd) {
  visuals.visibilityVsm(cmd, geometryStats, vsmPageListOverride, mode, vsmStaticDirtyInd);
  }

uint32_t WorldView::vsmClusterCount() const {
  return visuals.vsmClusterCount();
  }

void WorldView::drawHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  visuals.drawHiZ(cmd);
  }

void WorldView::drawShadow(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, uint8_t layer) {
  visuals.drawShadow(cmd,layer);
  if(hair)
    hair->drawShadow(cmd,fId,layer);
  if(clothGpu)
    clothGpu->drawShadow(cmd,fId,layer);
  pfxGroup.drawShadow(cmd,fId,layer);
  }

void WorldView::drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                        const Tempest::StorageBuffer* vsmPageListOverride) {
  visuals.drawVsm(cmd, vsmPageListOverride);
  }

void WorldView::prepareGrassCpu(uint8_t fId) {
  if(grass)
    grass->prepare(fId);
  }

void WorldView::prepareHair(uint8_t fId) {
  if(hair)
    hair->prepare(fId);
  }

void WorldView::prepareClothGpu(uint8_t fId) {
  if(clothGpu)
    clothGpu->prepare(fId);
  }

void WorldView::prepareGpuParticles(uint8_t fId) {
  if(gpuPfx)
    gpuPfx->prepare(fId);
  }

void WorldView::simulateHair(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(hair)
    hair->simulate(cmd, fId);
  }

void WorldView::simulateClothGpu(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(clothGpu)
    clothGpu->simulate(cmd, fId);
  }

void WorldView::simulateGpuParticles(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(gpuPfx)
    gpuPfx->simulate(cmd, fId);
  }

void WorldView::emitGpuParticles(const GpuPfx::SpawnParams& params) {
  if(gpuPfx)
    gpuPfx->emit(params);
  }

void WorldView::emitBreakDebris(const Tempest::Vec3& pos, asset::MaterialGroup surface, float impulse) {
  if(gpuPfx)
    gpuPfx->emitBreakDebris(pos, surface, impulse);
  }

void WorldView::emitFireGpuSparks(const Tempest::Vec3& pos, float rateScale, float dtSec, uint32_t emitterId, float sizeScale) {
  if(gpuPfx)
    gpuPfx->emitFireSparks(pos, rateScale, dtSec, emitterId, sizeScale);
  }

bool WorldView::hasOitHair() const {
  return hair && hair->hasOitDraws();
  }

void WorldView::drawHairOitDepth(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) const {
  if(hair)
    hair->drawOitDepth(cmd, fId);
  }

void WorldView::drawHairOit(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId,
                            const Tempest::StorageImage& skyIrradiance,
                            const Tempest::Attachment& skyViewLut,
                            const Tempest::Sampler& skySampler,
                            const Tempest::ZBuffer& hairDepth) const {
  if(hair)
    hair->drawOitAccum(cmd, fId, skyIrradiance, skyViewLut, skySampler, hairDepth);
  }

void WorldView::setHairWeatherWetness(const Wetness::State& state, bool instantOverride, float sunY) {
  if(hair)
    hair->setWeatherWetness(state, instantOverride, sunY);
  }

HairRenderer::Item WorldView::addHair(const HairAsset* asset, const Tempest::Texture2d* rampOverride) {
  return hair ? hair->add(asset, rampOverride) : HairRenderer::Item();
  }

void WorldView::prepareGrass(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, const Texture2d& hiZ, float depthRoundoff) {
  grassBend.dispatch(cmd);
  if(grass) {
    grass->cull(cmd, fId, hiZ, depthRoundoff);
    }
  }

void WorldView::drawGBuffer(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, bool landscapeOnly,
                            DrawCommands::HistoryDraw history, uint32_t skipSkinnedVisBeforeCmdId) {
  // The blades go first: the ground under them then fails the depth test before its layers are shaded
  // (reports/engine/2026-11-17-grass-cost). Their own marker gives them a row of their own in the pass timings
  if(grass && !landscapeOnly && (!EncodeBatchOpt::isBatchEnabled() || grass->hasDraws())) {
    cmd.setDebugMarker("Grass");
    { FrameProfile::Scope z(FrameProfile::Zone::EncodeGrassDraw, EncodeBatchOpt::isProfileMarkersEnabled());
      grass->draw(cmd,fId,history!=DrawCommands::HistoryDraw::Off); }
    }
  // Without grass the previous marker can still be VisBuffer-Resolve.
  cmd.setDebugMarker("GBuffer");
  visuals.drawGBuffer(cmd, fId, history, skipSkinnedVisBeforeCmdId);
  if(hair && !landscapeOnly && !hair->empty()) {
    cmd.setDebugMarker("Hair");
    hair->drawGBuffer(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
    cmd.setDebugMarker("GBuffer");
    }
  if(clothGpu && !landscapeOnly && clothGpu->hasDraws()) {
    cmd.setDebugMarker("ClothGpu");
    clothGpu->drawGBuffer(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
    cmd.setDebugMarker("GBuffer");
    }
  if(!landscapeOnly)
    pfxGroup.drawGBuffer(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
  }

bool WorldView::hasVisibleWater(const Frustrum& fr) {
  return visuals.hasVisibleWater(fr);
  }

void WorldView::drawWater(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  visuals.drawWater(cmd);
  }

void WorldView::drawMultiply(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  visuals.drawMultiply(cmd);
  pfxGroup.drawMultiply(cmd, fId);
  }

bool WorldView::hasHaze(uint8_t fId) const {
  return pfxGroup.hasHaze(fId);
  }

void WorldView::setHazeImage(const Tempest::Texture2d& frame) {
  sGlobal.sceneHaze = &frame;
  }

void WorldView::drawHaze(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  pfxGroup.drawHaze(cmd, fId);
  }

FireHaze::Stats WorldView::fireHazeStats(uint8_t fId) const {
  return pfxGroup.fireHazeStats(fId);
  }

void WorldView::drawTranslucent(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId) {
  visuals.drawTranslucent(cmd);
  pfxGroup.drawTranslucent(cmd, fId);
  if(gpuPfx)
    gpuPfx->drawTranslucent(cmd, fId);
  }

MeshObjects::Mesh WorldView::addView(std::string_view visual, int32_t headTex, int32_t teethTex, int32_t bodyColor) {
  if(auto mesh=Resources::loadMesh(visual))
    return MeshObjects::Mesh(objGroup,*mesh,headTex,teethTex,bodyColor,false);
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addView(const ProtoMesh* mesh, int32_t material) {
  if(mesh!=nullptr) {
    bool staticDraw = false;
    return MeshObjects::Mesh(objGroup,*mesh,material,0,material,staticDraw);
    }
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addItmView(std::string_view visual, int32_t material) {
  if(auto mesh=Resources::loadMesh(visual)) {
    auto view=MeshObjects::Mesh(objGroup,*mesh,material,0,0,true);
    view.setTextureCategory(Resources::TextureCategory::Dynamic);
    return view;
    }
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addAtachView(const ProtoMesh::Attach& visual, const int32_t version) {
  return MeshObjects::Mesh(objGroup,visual,version,false);
  }

MeshObjects::Mesh WorldView::addStaticView(const ProtoMesh* mesh, bool staticDraw, const Matrix4x4* placement) {
  if(mesh!=nullptr)
    return MeshObjects::Mesh(objGroup,*mesh,0,0,0,staticDraw,placement);
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addStaticView(std::string_view visual) {
  if(auto mesh=Resources::loadMesh(visual))
    return MeshObjects::Mesh(objGroup,*mesh,0,0,0,true);
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addDecalView(const asset::VisualDecal& vob) {
  if(auto mesh=Resources::decalMesh(vob))
    return MeshObjects::Mesh(objGroup,*mesh,0,0,0,true);
  return MeshObjects::Mesh();
  }

LightGroup::Light WorldView::addLight(const asset::LightPreset& preset, const uint64_t timeOffset) {
  auto l = gLights.add(preset);
  l.setTimeOffset(timeOffset);
  return l;
  }

LightGroup::Light WorldView::addLight(std::string_view preset, const uint64_t timeOffset) {
  auto l = gLights.add(preset);
  l.setTimeOffset(timeOffset);
  return l;
  }

void WorldView::dbgClusters(Tempest::Painter& p, Vec2 wsz) {
  visuals.dbgClusters(p, wsz);
  }

const DrawClusters& WorldView::clusters() const {
  return visuals.clusters();
  }

const DrawBuckets& WorldView::drawBuckets() const {
  return visuals.drawBuckets();
  }

bool WorldView::updateLights(int64_t gameTime) {
  gSky.updateLight(gameTime);
  if(!gLights.updateLights())
    return false;
  sGlobal.lights = &gLights.lightsSsbo();
  return true;
  }

void WorldView::updateRtScene(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  if(!Shaders::options().doRtScene)
    return;
  FrameProfile::Scope profile(FrameProfile::Zone::RtScene);
  visuals.updateRtScene(sGlobal.rtScene, cmd, fId);
  sGlobal.rtScene.refreshTextures(fId);
  }

void WorldView::postFrameupdate() {
  visuals.postFrameupdate();
  }


void WorldView::probeMemory(std::string_view stage) const {
  if(!LoadProbe::enabled()) return;
  size_t source=0,physics=0;
  if(streaming) {
    source=streaming->source->memoryBytes()+streaming->materials.capacity()*sizeof(streaming->materials[0])+
           streaming->triangles.capacity()*sizeof(streaming->triangles[0]);
    for(const auto& list:streaming->triangles) source+=list.capacity()*sizeof(list[0]);
    }
  if(vobStreaming)
    for(const auto& [key,chunk]:vobStreaming->chunks)
      for(size_t i=0;i<chunk.size();++i) physics+=vobStreaming->resolve(chunk,i).probePhysicsBytes();
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=world_source_cpu bytes=",source);
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=physicmesh_items_cpu bytes=",physics);
  }
