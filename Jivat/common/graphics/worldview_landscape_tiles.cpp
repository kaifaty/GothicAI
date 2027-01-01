#include "worldview.h"
#include "worldview_internal.h"

#include "frameprofile.h"

#include "graphics/drawclusters.h"
#include "graphics/landscapefartiles.h"
#include "graphics/landscapeseamfield.h"
#include "graphics/mesh/landscape.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/visualobjects.h"
#include "loadprobe.h"
#include "resources.h"
#include "shaders.h"
#include "world/chunkresidency.h"
#include "worldchunkcookedsource.h"

#include <Tempest/Log>
#include <Tempest/Vec>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using namespace Tempest;

bool WorldView::LandscapeStreaming::cellManagedByFarTile(size_t i) const {
  return farTiles!=nullptr && farTiles->tileOfCell(i)!=LandscapeFarTiles::NoTile;
  }

bool WorldView::LandscapeStreaming::cellWantedAsDetail(size_t i) const {
  if(residency.desired(i)==ChunkResidency::State::Outside)
    return false;
  if(!cellManagedByFarTile(i))
    return true;
  const auto& tile = farTiles->tile(farTiles->tileOfCell(i));
  return tile.mode==FarTileMode::Detail || tile.failed;
  }

// A Far cell its live far tile is waiting for before it can give way (see farTileSwapReady).
bool WorldView::LandscapeStreaming::swapCritical(size_t i) const {
  if(!cellManagedByFarTile(i) || residency.desired(i)==ChunkResidency::State::Outside)
    return false;
  const auto& tile = farTiles->tile(farTiles->tileOfCell(i));
  return tile.gpu!=nullptr && (tile.mode==FarTileMode::Detail || tile.failed);
  }

void WorldView::LandscapeStreaming::releaseTile(size_t ti, bool immediateSeamCommit) {
  auto& tile = farTiles->tile(ti);
  tile.queuedRelease = false;
  if(!tile.gpu)
    return;
  FrameProfile::Scope timing(FrameProfile::Zone::LandRelease);
  const auto& m = farTiles->meta(ti);
  tile.gpu.reset();
  residency.recordRelease();
  if(!translated)
    view.landscapeSeams.dropChunk(LandscapeFarTiles::seamChunkId(m.tileX,m.tileZ), immediateSeamCommit);
  }

std::unique_ptr<LandscapeFarTiles::PackedTile> WorldView::LandscapeStreaming::takeReadyTile(LandscapeFarTiles::Tile& tile) {
  auto packed = std::move(tile.ready);
  if(packed) {
    --readyCount;
    wake.notify_one();
    }
  return packed;
  }

void WorldView::LandscapeStreaming::enqueueCellJobLocked(size_t i, bool nearPriority, bool retry, bool swapPriority) {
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

void WorldView::LandscapeStreaming::enqueueTileJobLocked(size_t ti) {
  auto& tile = farTiles->tile(ti);
  if(tile.queued || tile.ready || tile.gpu || tile.failed)
    return;
  tile.queued = true;
  jobs.push_back({ti,++tile.generation,false,false,true});
  wake.notify_one();
  }

void WorldView::LandscapeStreaming::revealTileCells(size_t ti) {
  for(const uint32_t c : farTiles->cellsOf(ti)) {
    if(chunks[c].gpu && chunks[c].hiddenForSwap) {
      chunks[c].gpu->setVisible(true);
      chunks[c].hiddenForSwap = false;
      }
    }
  }

void WorldView::LandscapeStreaming::tryCompleteDetailSwap(size_t ti) {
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

void WorldView::LandscapeStreaming::reconcileFarTiles() {
  const bool immediate = !preparingArrival && (firstUpdate || residency.viewJumped());
  for(size_t ti=0; ti<farTiles->tileCount(); ++ti) {
    auto& tile = farTiles->tile(ti);
    const auto nextMode = farTiles->evaluate(ti,residency);
    // Entering Outside already cancelled the tile and its cells. Queued
    // releases drain independently, except when a jump needs them now.
    if(!immediate && nextMode==FarTileMode::Outside && tile.mode==FarTileMode::Outside)
      continue;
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

size_t WorldView::LandscapeStreaming::countPendingLocked() const {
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

std::string WorldView::LandscapeStreaming::waitState() {
  std::lock_guard guard(mutex);
  const size_t missing = countPendingLocked();
  return "packing="+std::to_string(activePackers)+" ready_packs="+std::to_string(readyCount)+
         " jobs="+std::to_string(jobs.size())+" releases="+std::to_string(pendingReleases.size()+pendingTileReleases.size())+
         " residency_idle="+std::to_string(int(residency.idle()))+
         " missing_chunks="+std::to_string(missing);
  }

bool WorldView::LandscapeStreaming::ready() {
  std::lock_guard guard(mutex);
  if(workQueued || activePackers!=0 || readyCount!=0 || !jobs.empty() || !pendingReleases.empty() ||
     !pendingTileReleases.empty() || !residency.idle())
    return false;
  return countPendingLocked()==0;
  }

void WorldView::LandscapeStreaming::prepare(ChunkResidency& budget) {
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
  if(workQueued)
    return;
  workQueued=true;
  budget.enqueue([this](ChunkResidency::Clock::time_point deadline) {
    workQueued=false;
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
      // The count covers both detail cells and far tiles. Check it after
      // draining releases, even when the entire region is out of view.
      if(readyCount==0)
        return true;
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

void WorldView::LandscapeStreaming::finish() {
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

void WorldView::prepareLandscapeWork(bool preparingArrival) {
  if(streaming) {
    streaming->preparingArrival=preparingArrival;
    streaming->prepare(streaming->residency);
    for(const auto& neighbour:neighbours) {
      neighbour->stream.preparingArrival=preparingArrival;
      neighbour->stream.prepare(streaming->residency);
      }
    }
  if(visualStreaming) {
    visualStreaming->preparingArrival=preparingArrival;
    visualStreaming->prepare();
    }
  }

void WorldView::finishLandscapeUpdate() {
  if(streaming)
    streaming->finish();
  for(const auto& neighbour:neighbours)
    neighbour->stream.finish();
  if(visualStreaming)
    visualStreaming->finish();
  }

WorldView::Arrival WorldView::arrivalView(const Tempest::Vec3& at) const {
  if(!streaming && !visualStreaming)
    return Arrival::Ready;
  auto& cells=streaming ? streaming->residency : visualStreaming->residency;
  const auto center=ChunkId::fromPosition(at.x,at.z);
  const auto nearby=[&](ChunkId id) {
    return std::abs(int64_t(id.x)-center.x)<=ChunkResidency::NearRadius &&
           std::abs(int64_t(id.z)-center.z)<=ChunkResidency::NearRadius;
    };
  if(!cells.viewKnown() || ChunkId::fromPosition(cells.viewHero().x,cells.viewHero().z)!=center)
    return Arrival::Pending;
  const auto check=[&](LandscapeStreaming& stream) {
    const auto local=at-stream.shift;
    const auto target=ChunkId::fromPosition(local.x,local.z);
    const auto& hero=stream.residency.viewHero();
    if(!stream.residency.viewKnown() || ChunkId::fromPosition(hero.x,hero.z)!=target)
      return Arrival::Pending;
    std::lock_guard guard(stream.mutex);
    for(size_t i=0;i<stream.chunks.size();++i) {
      const auto& cell=stream.residency.table().entries[i];
      if(cell.triangleCount==0 || std::abs(int64_t(cell.id.x)-target.x)>ChunkResidency::NearRadius ||
         std::abs(int64_t(cell.id.z)-target.z)>ChunkResidency::NearRadius)
        continue;
      const auto& chunk=stream.chunks[i];
      if(chunk.nearFailed)
        return Arrival::Failed;
      if(!chunk.gpu || chunk.hiddenForSwap)
        return Arrival::Pending;
      }
    return Arrival::Ready;
    };
  if(streaming) {
    auto terrain=check(*streaming);
    for(const auto& neighbour:neighbours) {
      const auto there=check(neighbour->stream);
      if(there==Arrival::Failed)
        return Arrival::Failed;
      if(terrain==Arrival::Ready)
        terrain=there;
      }
    if(terrain!=Arrival::Ready)
      return terrain;
    }
  if(visualStreaming) {
    for(auto& [key,chunk]:visualStreaming->chunks) {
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
  return (!streaming || streaming->ready()) &&
         std::all_of(neighbours.begin(),neighbours.end(),[](const auto& n){ return n->stream.ready(); }) &&
         (!visualStreaming || visualStreaming->ready()) && Resources::texturesReady();
  }

std::string WorldView::landscapeWaitState() const {
  std::string ret="landscape: "+(streaming ? streaming->waitState() : std::string("whole"));
  for(size_t i=0;i<neighbours.size();++i)
    ret+="; neighbour "+std::to_string(i)+": "+neighbours[i]->stream.waitState();
  if(visualStreaming)
    ret+="; visuals: "+visualStreaming->waitState();
  return ret+"; textures: "+Resources::texturesWaitState();
  }
