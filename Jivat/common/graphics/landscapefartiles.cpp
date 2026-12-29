#include "landscapefartiles.h"

#include <Tempest/Log>

#include "resources.h"
#include "settings.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string_view>

namespace fs = std::filesystem;

namespace {

bool envFlag(const char* name, bool& out) {
  const char* v = std::getenv(name);
  if(v==nullptr || *v=='\0')
    return false;
  const std::string_view sv(v);
  if(sv=="0" || sv=="false" || sv=="off") {
    out = false;
    return true;
    }
  if(sv=="1" || sv=="true" || sv=="on") {
    out = true;
    return true;
    }
  return false;
  }

}

float farTileDistanceCm(const float min[3], const float max[3], const Tempest::Vec3& point) {
  const float dx = std::max({min[0]-point.x, 0.f, point.x-max[0]});
  const float dy = std::max({min[1]-point.y, 0.f, point.y-max[1]});
  const float dz = std::max({min[2]-point.z, 0.f, point.z-max[2]});
  return std::sqrt(dx*dx + dy*dy + dz*dz);
  }

FarTileMode evaluateFarTileMode(FarTileMode previous,
                                const float min[3], const float max[3],
                                bool anyNear, bool anyFar,
                                const Tempest::Vec3& hero, const Tempest::Vec3& camera,
                                const FarTileHysteresis& cfg) {
  if(!anyNear && !anyFar)
    return FarTileMode::Outside;
  if(anyNear)
    return FarTileMode::Detail;
  const float d = std::min(farTileDistanceCm(min,max,hero), farTileDistanceCm(min,max,camera));
  const float limit = (previous==FarTileMode::Detail) ? cfg.exitDetailCm : cfg.enterDetailCm;
  return d<=limit ? FarTileMode::Detail : FarTileMode::FarTile;
  }

bool farTileSwapReady(std::span<const FarTileChildState> children) {
  for(const auto& c : children)
    if(!c.outside && !c.ready)
      return false;
  return true;
  }

bool LandscapeFarTiles::enabled() {
  // L0-only reference captures (JIVAT_CLUSTER_LOD_PX=0) win over everything, an explicit
  // JIVAT_FAR_TILES=1 included: simplified tiles must never reach an L0 reference image.
  const char* px = std::getenv("JIVAT_CLUSTER_LOD_PX");
  if(px!=nullptr && *px!='\0') {
    char* end = nullptr;
    const float v = std::strtof(px,&end);
    if(end!=px && (*end=='\0') && v<=0.f)
      return false;
    }

  bool explicitFlag = false;
  if(envFlag("JIVAT_FAR_TILES",explicitFlag))
    return explicitFlag;

  if(Settings::has("INTERNAL","farTiles") && Settings::getI("INTERNAL","farTiles")==0)
    return false;

  // Respect JIVAT_CLUSTER_LOD=0 / [INTERNAL] clusterLod=0 when farTiles wasn't explicitly forced on.
  const char* clod = std::getenv("JIVAT_CLUSTER_LOD");
  if(clod!=nullptr && std::strcmp(clod,"0")==0)
    return false;
  if((clod==nullptr || *clod=='\0') && Settings::has("INTERNAL","clusterLod") &&
     Settings::getI("INTERNAL","clusterLod")==0)
    return false;

  return true;
  }

ChunkId LandscapeFarTiles::seamChunkId(int32_t tileX, int32_t tileZ) {
  constexpr int32_t Bias = 1 << 20;
  return {tileX + Bias, tileZ + Bias};
  }

LandscapeFarTiles::LandscapeFarTiles(FarTileBundle&& loaded, size_t cellCount)
  : bundle(std::move(loaded)), cellToTile(cellCount,NoTile), state(bundle.tiles().size()) {
  for(size_t ti=0; ti<state.size(); ++ti) {
    for(const uint32_t cell : bundle.cellsOf(ti)) {
      if(cell<cellToTile.size())
        cellToTile[cell] = uint32_t(ti);
      }
    }
  }

std::unique_ptr<LandscapeFarTiles> LandscapeFarTiles::tryCreate(const ChunkMeshSource& source, size_t cellCount) {
  if(!enabled())
    return nullptr;
  const CookedSet* set = source.cooked().cookedSet();
  if(set==nullptr)
    return nullptr;

  const fs::path path = set->index.parent_path()/wft::FileName;
  std::error_code ec;
  if(!fs::is_regular_file(path,ec))
    return nullptr;

  try {
    auto bundle = FarTileBundle::openHeader(path);
    checkFarTileBundle(bundle,*set);
    if(bundle.tiles().empty())
      return nullptr;
    const size_t nTiles = bundle.tiles().size();
    const size_t nCells = bundle.tileCells().size();
    const float targetErr = bundle.header().targetErrorCm;
    const float maxErr    = bundle.header().maxErrorCm;
    auto out = std::unique_ptr<LandscapeFarTiles>(new LandscapeFarTiles(std::move(bundle),cellCount));
    Tempest::Log::i("[world-far-tiles] loaded ",path.string(),": ",nTiles," tiles covering ",
                    nCells,"/",cellCount," cells (targetError=",targetErr," cm, maxError=",maxErr," cm)");
    return out;
    }
  catch(const std::exception& e) {
    Tempest::Log::i("[world-far-tiles] rejected ",path.string(),": ",e.what(),
                    " — falling back to per-cell Far streaming");
    return nullptr;
    }
  }

size_t LandscapeFarTiles::memoryBytes() const {
  return bundle.memoryBytes() + cellToTile.capacity()*sizeof(uint32_t) + state.capacity()*sizeof(Tile);
  }

FarTileMode LandscapeFarTiles::evaluate(size_t tileIdx, const ChunkResidency& residency) const {
  bool anyNear = false;
  bool anyFar  = false;
  for(const uint32_t cell : bundle.cellsOf(tileIdx)) {
    const auto st = residency.desired(cell);
    if(st==ChunkResidency::State::Near) {
      anyNear = true;
      break;
      }
    if(st==ChunkResidency::State::Far)
      anyFar = true;
    }
  const auto& m = bundle.tiles()[tileIdx];
  return evaluateFarTileMode(state[tileIdx].mode, m.min, m.max, anyNear, anyFar,
                             residency.viewHero(), residency.viewCamera(), hysteresis);
  }

float LandscapeFarTiles::focusDistanceCm(size_t tileIdx, const Tempest::Vec3& hero, const Tempest::Vec3& camera) const {
  const auto& m = bundle.tiles()[tileIdx];
  return std::min(farTileDistanceCm(m.min,m.max,hero), farTileDistanceCm(m.min,m.max,camera));
  }

std::unique_ptr<LandscapeFarTiles::PackedTile> LandscapeFarTiles::packTile(size_t tileIdx) const {
  asset::WorldMesh mesh = bundle.readTileMesh(tileIdx);
  const size_t triCount = mesh.polygons.material_indices.size();
  std::vector<uint32_t> triIds(triCount);
  for(size_t i=0;i<triCount;++i)
    triIds[i] = uint32_t(i);
  auto out = std::make_unique<PackedTile>();
  out->mesh  = std::make_unique<PackedMesh>(mesh,triIds);
  out->seams = LandscapeSeamField::extractRaw(*out->mesh,Resources::projectedReliefPresent());
  return out;
  }

Tempest::Vec3 LandscapeFarTiles::texturePosition(size_t tileIdx) const {
  const auto& m = bundle.tiles()[tileIdx];
  return {0.5f*(m.min[0]+m.max[0]), 0.5f*(m.min[1]+m.max[1]), 0.5f*(m.min[2]+m.max[2])};
  }
