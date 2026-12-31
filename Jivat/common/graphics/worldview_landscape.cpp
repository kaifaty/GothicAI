#include "worldview.h"
#include "worldview_internal.h"

#include "frameprofile.h"

#include "asset/worldmesh.h"
#include "graphics/foliageauto.h"
#include "graphics/forestfield.h"
#include "graphics/grass/grassfield.h"
#include "graphics/grass/grassflora.h"
#include "graphics/grass/grassparams.h"
#include "graphics/landscapefartiles.h"
#include "graphics/landscapeseamfield.h"
#include "graphics/landscapestart.h"
#include "graphics/mesh/landscape.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/riverflow.h"
#include "graphics/waterfallstream.h"
#include "loadprobe.h"
#include "ocean.h"
#include "resources.h"
#include "utils/workers.h"
#include "world/chunkresidency.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"

#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Tempest;

WorldView::LandscapeStreaming::LandscapeStreaming(WorldView& view, asset::WorldMesh&& mesh, ChunkResidency& residency, double preloadMs, Vec3 shift)
  :view(view),shift(shift),translated(shift!=Vec3()),residency(residency),source(residency.table().source),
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
  const size_t workerCount = Workers::serialExecution() || translated ? 1u :
    std::clamp<size_t>(size_t(Workers::maxThreads())/2u, 1u, 4u);
  workers.reserve(workerCount);
  for(size_t w=0; w<workerCount; ++w)
    workers.emplace_back([this] { run(); });
  }

WorldView::LandscapeStreaming::~LandscapeStreaming() {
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

void WorldView::LandscapeStreaming::updateFocusCells() {
  if(!residency.viewKnown())
    return;
  const auto h = ChunkId::fromPosition(residency.viewHero().x, residency.viewHero().z);
  const auto c = ChunkId::fromPosition(residency.viewCamera().x, residency.viewCamera().z);
  focusHeroX.store(h.x, std::memory_order_relaxed);
  focusHeroZ.store(h.z, std::memory_order_relaxed);
  focusCamX.store(c.x, std::memory_order_relaxed);
  focusCamZ.store(c.z, std::memory_order_relaxed);
  }

uint32_t WorldView::LandscapeStreaming::cellDistAtomic(ChunkId id) const {
  const int64_t hx = focusHeroX.load(std::memory_order_relaxed);
  const int64_t hz = focusHeroZ.load(std::memory_order_relaxed);
  const int64_t cx = focusCamX.load(std::memory_order_relaxed);
  const int64_t cz = focusCamZ.load(std::memory_order_relaxed);
  const int64_t dh = std::max(std::abs(int64_t(id.x)-hx), std::abs(int64_t(id.z)-hz));
  const int64_t dc = std::max(std::abs(int64_t(id.x)-cx), std::abs(int64_t(id.z)-cz));
  return uint32_t(std::min(dh, dc));
  }

void WorldView::LandscapeStreaming::releaseChunk(size_t i, bool immediateSeamCommit) {
  auto& chunk = chunks[i];
  chunk.queuedRelease = false;
  if(!chunk.gpu)
    return;
  FrameProfile::Scope timing(FrameProfile::Zone::LandRelease);
  const auto id = residency.table().entries[i].id;
  chunk.gpu.reset();
  residency.recordRelease();
  if(translated)
    return;
  if(view.grass)
    view.grass->dropChunk(id);
  view.landscapeSeams.dropChunk(id, immediateSeamCommit);
  view.waterfallSys.dropChunk(id);
  }

void WorldView::LandscapeStreaming::flushSyncNearBatch() {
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

bool WorldView::LandscapeStreaming::hasNearJobLocked() const {
  for(const auto& j : jobs)
    if(j.nearPriority || j.swapPriority)
      return true;
  return false;
  }

WorldView::LandscapeStreaming::Job WorldView::LandscapeStreaming::popBestJobLocked() {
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

// Resolve texture references and classify surfaces on the packing worker.
// Only publication owns draw buckets, seam keys and texture demand.
static std::vector<Material> prepareLandscapeMaterials(const PackedMesh& mesh) {
  Resources::TextureLoadScope textureLoadScope(true);
  std::vector<Material> result;
  result.reserve(mesh.subMeshes.size());
  for(const auto& sub:mesh.subMeshes)
    result.push_back(Resources::loadMaterial(sub.material,true));
  return result;
  }

void WorldView::LandscapeStreaming::run() {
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
        if(translated)
          packedTile->mesh->translateLandscape(shift);
        packedTile->materials = prepareLandscapeMaterials(*packedTile->mesh);
        }
      catch(...) {
        packedTile.reset();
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
      packed->materials = prepareLandscapeMaterials(*packed->mesh);
      }
    catch(...) {
      packed.reset();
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
std::unique_ptr<WorldView::LandscapeStreaming::PackedChunk> WorldView::LandscapeStreaming::takeReady(Chunk& chunk) {
  auto packed=std::move(chunk.ready);
  if(packed) {
    --readyCount;
    wake.notify_one();
    }
  return packed;
  }

void WorldView::LandscapeStreaming::reportTileFailure(size_t ti, std::exception_ptr error) {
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

void WorldView::LandscapeStreaming::reportFailure(size_t i, std::exception_ptr error) {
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

std::unique_ptr<WorldView::LandscapeStreaming::PackedChunk> WorldView::LandscapeStreaming::pack(size_t i, bool currentFile, double* readMs) const {
  const auto t=ChunkResidency::Clock::now();
  auto chunk=source->catalogue() ? source->readLandscape(i,currentFile) : source->read(i,triangles[i],currentFile);
  if(readMs!=nullptr)
    *readMs+=std::chrono::duration<double,std::milli>(ChunkResidency::Clock::now()-t).count();
  // These active-world systems key their data by local ChunkId.
  if(!translated) {
    if(view.grass)
      view.grass->addChunk(residency.table().entries[i].id,chunk.mesh);
    view.waterfallSys.addChunk(residency.table().entries[i].id,chunk.mesh);
    }
  auto out = std::make_unique<PackedChunk>();
  out->mesh = packLandscapeChunkMesh(chunk,materials,residency.table().entries[i].file);
  if(translated)
    out->mesh->translateLandscape(shift);
  else
    out->seams = LandscapeSeamField::extractRaw(*out->mesh,Resources::projectedReliefPresent());
  return out;
  }

void WorldView::LandscapeStreaming::publish(size_t i, const PackedChunk& packed, bool immediateSeamCommit) {
  FrameProfile::Scope timing(FrameProfile::Zone::LandPublish);
  const auto t=ChunkResidency::Clock::now();
  const auto id=residency.table().entries[i].id;
  const Vec3 texturePosition((float(id.x)+0.5f)*ChunkId::Size,0,(float(id.z)+0.5f)*ChunkId::Size);
  Resources::TextureLoadScope textureLoadScope(true);
  const auto& mesh = *packed.mesh;
  chunks[i].gpu=std::make_unique<Landscape>(view.visuals,mesh,pages,texturePosition+shift,
                                            translated ? nullptr : &view.landscapeSeams,&id,
                                            &packed.seams,immediateSeamCommit,packed.materials);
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

void WorldView::LandscapeStreaming::publishTile(size_t ti, const LandscapeFarTiles::PackedTile& packed) {
  FrameProfile::Scope timing(FrameProfile::Zone::LandPublish);
  const auto t = ChunkResidency::Clock::now();
  const auto& m = farTiles->meta(ti);
  const auto seamId = LandscapeFarTiles::seamChunkId(m.tileX,m.tileZ);
  const Vec3 texPos = farTiles->texturePosition(ti);
  Resources::TextureLoadScope textureLoadScope(true);
  auto& tile = farTiles->tile(ti);
  tile.gpu = std::make_unique<Landscape>(view.visuals,*packed.mesh,pages,texPos+shift,
                                         translated ? nullptr : &view.landscapeSeams,&seamId,
                                         &packed.seams,false,packed.materials);
  tile.meshlets = packed.mesh->meshletBounds.size();
  timing.finish(); // Replaced chunks have their own release scope.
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
        waterfallSys.addChunk(cellId, chunk.mesh);
        }
        it.mesh  = packLandscapeChunkMesh(chunk, materials, chunks.entries[idx].file);
        it.seams = LandscapeSeamField::extractRaw(*it.mesh,Resources::projectedReliefPresent());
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

WorldView::Neighbour::Neighbour(WorldView& view,asset::WorldMesh&& mesh,ChunkTable&& chunks,Vec3 shift)
  :table(std::move(chunks)),cells(table),stream(view,std::move(mesh),cells,0,shift),
   primary(view.streaming->residency) {
  subscription=primary.subscribeView([this] {
    cells.update(primary.viewHero()-stream.shift,primary.viewCamera()-stream.shift,primary.viewDistance());
    });
  }
WorldView::Neighbour::~Neighbour() { primary.unsubscribe(subscription); }

void WorldView::startNeighbour(asset::WorldMesh&& mesh,ChunkTable&& chunks,Vec3 shift) {
  neighbours.push_back(std::make_unique<Neighbour>(*this,std::move(mesh),std::move(chunks),shift));
  }

void WorldView::startOcean(std::span<const OceanPatch> sheets) {
  if(sheets.empty())
    return;

  // Keep the connection independent of either coast's residency. Small cells
  // give the normal landscape culler local bounds even over the open sea.
  asset::WorldMesh mesh;
  mesh.materials.resize(2);
  // The water shader still generates wave normals. Keep vertex displacement
  // off so differently subdivided edges meet at the same height.
  mesh.materials[0].group=asset::MaterialGroup::WATER;
  mesh.materials[0].color={255,255,255,255};
  mesh.materials[1].group=asset::MaterialGroup::EARTH;
  mesh.materials[1].color={69,75,68,255};

  auto& polygons=mesh.polygons;
  for(const auto& patch:sheets) {
    const auto nx=uint32_t(std::ceil((patch.x1-patch.x0)/ChunkId::Size));
    const auto nz=uint32_t(std::ceil((patch.z1-patch.z0)/ChunkId::Size));
    for(uint32_t layer=0;layer<2;++layer) {
      const auto begin=uint32_t(mesh.vertices.size());
      const float y=layer==0 ? patch.y : patch.y-OceanPatch::Depth;
      for(uint32_t z=0;z<=nz;++z)
        for(uint32_t x=0;x<=nx;++x) {
          const float px=std::lerp(patch.x0,patch.x1,float(x)/float(nx));
          const float pz=std::lerp(patch.z0,patch.z1,float(z)/float(nz));
          mesh.vertices.emplace_back(px,y,pz);
          mesh.features.push_back({{px/256.f,pz/256.f},0xffffffffu,{0,1,0}});
          }
      for(uint32_t z=0;z<nz;++z)
        for(uint32_t x=0;x<nx;++x) {
          const uint32_t a=begin+z*(nx+1)+x, b=a+1, c=a+nx+1, d=c+1;
          polygons.vertex_indices.insert(polygons.vertex_indices.end(),{a,b,c,c,b,d});
          // A diver sees the underside of the same sheet.
          if(layer==0)
            polygons.vertex_indices.insert(polygons.vertex_indices.end(),{a,c,b,c,d,b});
          }
      polygons.material_indices.resize(polygons.vertex_indices.size()/3,layer);
      }
    }
  polygons.feature_indices=polygons.vertex_indices;
  ocean=std::make_unique<Landscape>(visuals,PackedMesh(mesh,PackedMesh::PK_VisualLnd));
  }

const ChunkResidency* WorldView::neighbourResidency(size_t index) const {
  return index<neighbours.size() ? &neighbours[index]->cells : nullptr;
  }

size_t WorldView::residentLandscapeCells(size_t region) const {
  if(region>neighbours.size())
    return 0;
  const auto* stream=region==0 ? streaming.get() : &neighbours[region-1]->stream;
  if(!stream)
    return 0;
  size_t count=0;
  for(size_t i=0;i<stream->chunks.size();++i)
    if(stream->residency.desired(i)==ChunkResidency::State::Near && stream->chunks[i].gpu && !stream->chunks[i].hiddenForSwap)
      ++count;
  return count;
  }
