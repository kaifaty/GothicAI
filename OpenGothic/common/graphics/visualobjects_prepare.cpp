#include "visualobjects.h"
#include "visualobjects_internal.h"

#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <ostream>

#include "asset/worldtypes.h"
#include "frameprofile.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/drawclusters.h"
#include "graphics/drawcommands.h"
#include "graphics/foliagefadeinterval.h"
#include "graphics/foliagetree.h"
#include "graphics/foliagewind.h"
#include "graphics/hizoccluders.h"
#include "graphics/material.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevels.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/treeboughasset.h"
#include "physics/worldwind.h"
#include "resources.h"
#include "utils/workers.h"

using namespace Tempest;

namespace {
bool lodCacheVerifyEnabled() {
  static const bool enabled = []{
    const char* e = std::getenv("OPENGOTHIC_LOD_CACHE_VERIFY");
    return e!=nullptr && e[0]=='1';
    }();
  return enabled;
  }

bool parallelPrepEnabled() {
  static const bool enabled = []{
    const char* e = std::getenv("OPENGOTHIC_PARALLEL_PREP");
    return e==nullptr || e[0]!='0';
    }();
  return enabled;
  }
}

bool VisualObjects::gpuWindEnabled() {
  static const bool enabled = []{
    const char* e = std::getenv("OPENGOTHIC_WIND_GPU");
    return e==nullptr || e[0]!='0';
    }();
  return enabled;
  }

uint32_t VisualObjects::packGpuWind(asset::AnimationType mode, float intensity) {
  constexpr uint32_t GpuWindTag   = 0x40000000u;
  constexpr uint32_t GpuWindValue = 0x00FFFFFFu;
  float magnitude = 0.f;
  if(mode==asset::AnimationType::WIND && intensity>0.f)
    magnitude = .03f;
  else if(mode==asset::AnimationType::WIND_ALT && intensity>0.f && intensity<=1.f)
    magnitude = intensity*.1f;
  if(magnitude<=0.f)
    return 0u;
  const uint32_t q = uint32_t(std::lround(std::clamp(magnitude/0.1f, 0.f, 1.f)*float(GpuWindValue)));
  return GpuWindTag | (q & GpuWindValue);
  }

bool VisualObjects::canUseGpuWind(Object& obj) const {
  if(!gpuWindEnabled() || obj.isEmpty())
    return false;
  if(obj.wind==asset::AnimationType::NONE)
    return false;
  if(obj.type!=DrawCommands::Static && obj.type!=DrawCommands::Movable)
    return false;
  if(obj.deformCount!=0 || obj.bandCluster!=uint32_t(-1) || obj.clusterLod)
    return false;
  if(obj.type==DrawCommands::Static && obj.bucketId->staticMesh!=nullptr &&
     obj.bucketId->staticMesh->treeBough && TreeBough::cpuEnabled())
    return false;
  return true;
  }

void VisualObjects::syncWindState(size_t id) {
  auto& obj = objects[id];
  const bool wantCpu = obj.wind!=asset::AnimationType::NONE && !canUseGpuWind(obj);
  if(wantCpu) {
    if(objectsWind.insert(id).second)
      windEntriesDirty = true;
    } else {
    if(objectsWind.erase(id) > 0)
      windEntriesDirty = true;
    }
  }

void VisualObjects::preFrameUpdate(uint8_t fId) {
  FrameProfile::Scope all(FrameProfile::Zone::VisualsPrepare);
  { FrameProfile::Scope z(FrameProfile::Zone::WindPrepare);    preFrameUpdateWind();    }
  { FrameProfile::Scope z(FrameProfile::Zone::MorphPrepare);   preFrameUpdateMorph();   }
  { FrameProfile::Scope z(FrameProfile::Zone::StrandsPrepare); preFrameUpdateStrands(); }
  { FrameProfile::Scope z(FrameProfile::Zone::TreesPrepare);   preFrameUpdateTrees();   }
  { FrameProfile::Scope z(FrameProfile::Zone::LevelsPrepare);  preFrameUpdateLevels();  }
  prepareImpostors(fId);
  }

void VisualObjects::refreshTreeEntries() {
  auto fillTreeEntry = [](VisualObjectsCache::TreeCacheEntry& e, const Object& obj) {
    e.posStamp = obj.posStamp;
    e.treeFade = obj.treeFade;
    const auto* mesh = obj.bucketId->staticMesh;
    if(mesh==nullptr || obj.deformCount>0) {
      e.active   = false;
      e.fadePx   = -1.f;
      e.fadeLoSq = 0.f;
      e.fadeHiSq = 0.f;
      return;
      }
    const auto& mat = obj.bucketId->mat;
    assert(FoliageTree::isFading(mat.foliage));
    VisualObjectsCache::computeTreeCacheGeometry(obj.pos, mat.foliage, mesh->bbox.bbox[0], mesh->bbox.bbox[1], e);
    e.active = true;
    if(obj.fadeReach==e.fadeReach && obj.fadeScale==e.worldScale && obj.fadePx>=0.f) {
      VisualObjectsCache::updateTreeFadeCache(e, obj.fadePx, {obj.fadeLo, obj.fadeHi});
      } else {
      e.fadePx   = -1.f;
      e.fadeLoSq = 0.f;
      e.fadeHiSq = 0.f;
      }
    };

  if(treeIdsDirty) {
    treeEntries.clear();
    treeEntries.resize(objectsTree.size());
    size_t outIdx = 0;
    for(size_t id : objectsTree)
      treeEntries[outIdx++].id = uint32_t(id);
    std::sort(treeEntries.begin(), treeEntries.end(),
              [](const auto& a, const auto& b) { return a.id < b.id; });
    for(auto& e : treeEntries)
      fillTreeEntry(e, objects[e.id]);
    treeIdsDirty = false;
    treeEntriesDirty.store(false, std::memory_order_relaxed);
    return;
    }

  if(treeEntriesDirty.exchange(false, std::memory_order_acquire)) {
    for(auto& e : treeEntries) {
      const auto& obj = objects[e.id];
      const bool nowActive = obj.bucketId->staticMesh!=nullptr && obj.deformCount==0;
      if(e.posStamp!=obj.posStamp || e.active!=nowActive || e.treeFade!=obj.treeFade ||
         (nowActive && obj.fadePx<0.f && e.fadePx>=0.f))
        fillTreeEntry(e, obj);
      }
    }
  }

void VisualObjects::refreshLevelEntries() {
  auto fillLevelEntry = [](VisualObjectsCache::LevelCacheEntry& e, const Object& obj) {
    e.posStamp = obj.posStamp;
    const auto* mesh = obj.bucketId->staticMesh;
    if(mesh==nullptr) {
      e.hasMesh     = false;
      e.worldCenter = {};
      e.worldRadius = 0.f;
      e.worldScale  = 0.f;
      e.worldHeight = 0.f;
      return;
      }
    const auto& box = mesh->bbox.bbox;
    const auto bounds = VisualObjectsCache::computeLevelWorldBounds(obj.pos, box[0], box[1]);
    e.worldCenter = bounds.center;
    e.worldRadius = bounds.radius;
    e.worldScale  = bounds.scale;
    e.worldHeight = bounds.height;
    e.hasMesh     = true;
    };

  if(levelsIdsDirty) {
    levelEntries.clear();
    levelEntries.resize(objectsLevels.size());
    size_t outIdx = 0;
    for(size_t id : objectsLevels)
      levelEntries[outIdx++].id = uint32_t(id);
    std::sort(levelEntries.begin(), levelEntries.end(),
              [](const auto& a, const auto& b) { return a.id < b.id; });
    for(auto& e : levelEntries)
      fillLevelEntry(e, objects[e.id]);
    levelsIdsDirty = false;
    levelsEntriesDirty.store(false, std::memory_order_relaxed);
    return;
    }

  if(levelsEntriesDirty.exchange(false, std::memory_order_acquire)) {
    for(auto& e : levelEntries) {
      const auto& obj = objects[e.id];
      const bool nowHasMesh = obj.bucketId->staticMesh!=nullptr;
      if(e.posStamp!=obj.posStamp || e.hasMesh!=nowHasMesh)
        fillLevelEntry(e, obj);
      }
    }
  }

void VisualObjects::applyLevelMutation(const LevelMutation& m, bool vsmStats) {
  auto& obj = objects[m.id];
  if(m.updateBand)
    applyLevelBand(obj, m.band);
  if(m.updateAnimPtr) {
    // The otherwise idle animation slot holds the impostor joint and the crown's normal-map choice.
    obj.animPtr = m.joint;
    obj.objInstance.set(&m.joint, offsetof(InstanceDesc,animPtr), sizeof(m.joint));
    if(!obj.bandInstance.isEmpty())
      obj.bandInstance.set(&m.joint, offsetof(InstanceDesc,animPtr), sizeof(m.joint));
    }
  if(!m.updateCluster)
    return;
  if(obj.pagedInstanceId!=uint32_t(-1)) {
    if(m.level.impostor()!=obj.level.impostor())
      ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, m.level.impostor());
    obj.level = m.level;
    obj.shadowLevel = m.shadowLevel;
    return;
    }
  auto& c = clustersMem[obj.clusterId];
  const auto command = m.level.impostor() ? obj.impostorShadowCmd : obj.cmdId;
  if(obj.clusterLod) {
    obj.level = m.level;
    obj.shadowLevel = m.shadowLevel;
    if(c.commandId!=command) {
      for(uint32_t k=0; k<obj.clusterCount; ++k) {
        clustersMem.bumpHistory(obj.clusterId+k);
        clustersMem[obj.clusterId+k].commandId = command;
        }
      clustersMem.markClusters(obj.clusterId, obj.clusterCount);
      }
    return;
    }
  const auto* mesh = obj.bucketId->staticMesh;
  auto sc = clustersMem.shadow(obj.clusterId);
  const bool separateShadow = m.shadowLevel!=m.level.glb;
  uint32_t shadowCommand = separateShadow ? obj.cmdId : (sc.commandId & 0xFFFFu);
  shadowCommand |= m.sunFlags;
  if(vsmStats && (sc.commandId & (DrawClusters::ShadowVisual | DrawClusters::ShadowCoarse))!=0) {
    shadowCommand |= m.shadowCoarse ? DrawClusters::ShadowCoarse : DrawClusters::ShadowVisual;
    if(m.probeChanged)
      shadowCommand |= DrawClusters::ShadowProbeChanged;
    }
  obj.level = m.level;
  obj.shadowLevel = m.shadowLevel;
  const auto range = drawnMeshlets(obj);
  if(c.commandId!=command || c.firstMeshlet!=range.first || c.meshletCount!=(obj.visible ? range.second : 0u)) {
    clustersMem.bumpHistory(obj.clusterId);
    c.commandId    = command;
    c.firstMeshlet = range.first;
    c.meshletCount = obj.visible ? range.second : 0u;
    clustersMem.markClusters(obj.clusterId);
    }
  sc.commandId = shadowCommand;
  if(separateShadow) {
    const auto shadow = mesh->levelMeshlets(obj.iboOff, obj.iboLen, m.shadowLevel);
    sc.firstMeshlet = shadow.first;
    sc.meshletCount = shadow.second;
    // The regular command has room for the full GLB, even when the impostor command only reserves the last one.
    } else {
    sc.firstMeshlet = 0;
    sc.meshletCount = 0;
    }
  clustersMem.setShadow(obj.clusterId, sc);
  }

// The wind of a tree fades with the distance (FoliageTree::fade; tree-wind.md, section 4), and a tree with less
// wind needs less room for it. The sphere of a cluster is the instance's own, so it is set by the fade the tree
// has in this frame: the frustum test of every view and the pages of the virtual shadow map go by it. The camera
// and the scale are those the shaders of this frame get (SceneGlobals::commitUbo is ahead of this), the fade is
// taken with a margin and in steps (fadeBound), so the sphere is never less than the motion. The box of the
// bucket is one for all the instances of a mesh and keeps the whole of the travel
// Each tree holds the squared distance interval where its quantized fade code stands (foliagefadeinterval.h) inside
// the contiguous treeEntries cache and fadeBound is re-evaluated only when distSq leaves [fadeLoSq, fadeHiSq) or
// reach/scale/px change. A still camera evaluates nothing with zero sqrt() and zero Object/Bucket/StaticMesh chasing.
// OPENGOTHIC_LOD_CACHE_VERIFY=1 re-evaluates the fade on every skip and counts the mismatches (0 is parity).
void VisualObjects::preFrameUpdateTrees() {
  if(objectsTree.empty())
    return;
  const bool verify = lodCacheVerifyEnabled();
  FrameProfile::add(FrameProfile::Amount::ObjectsTreeN, objectsTree.size());
  refreshTreeEntries();

  const Vec3  camera = scene.camPos();
  const float px     = scene.foliageFade();
  const auto  wind   = FoliageWind::enabled();
  const bool  profiled = FrameProfile::enabled();

  auto processRange = [&](size_t begin, size_t end, uint64_t& outSkipped, uint64_t& outComputed, uint64_t& outMismatch) {
    uint64_t skipped = 0, computed = 0, mismatch = 0;
    for(size_t idx = begin; idx < end; ++idx) {
      auto& e = treeEntries[idx];
      if(!e.active) {
        if(verify) {
          const auto& obj = objects[e.id];
          if(obj.bucketId->staticMesh!=nullptr && obj.deformCount==0)
            ++mismatch;
          }
        continue;
        }
      const Vec3  diff   = e.worldCenter - camera;
      const float distSq = diff.quadLength();
      if(e.fadePx==px && distSq>=e.fadeLoSq && distSq<e.fadeHiSq) {
        if(verify) {
          const auto& obj  = objects[e.id];
          const auto* mesh = obj.bucketId->staticMesh;
          const auto& mat  = obj.bucketId->mat;
          const Vec3  at(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
          const Vec3  up(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2));
          const float    scale      = up.length();
          const float    distance   = (at-camera).length();
          const float    reach      = FoliageTree::reach(mat.foliage, mesh->bbox.bbox[0], mesh->bbox.bbox[1]);
          const uint32_t anchorBits = uint32_t(mat.foliage.anchor) << 24;
          const auto fade = FoliageTree::fadeBound(anchorBits, reach, scale, distance, px);
          if(FoliageTree::fadeCode(fade)!=e.treeFade || e.treeFade!=obj.treeFade)
            ++mismatch;
          }
        ++skipped;
        continue;
        }
      auto& obj = objects[e.id];
      if(verify) {
        const auto* mesh = obj.bucketId->staticMesh;
        const auto& mat  = obj.bucketId->mat;
        const Vec3  at(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
        const Vec3  up(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2));
        const float    scale      = up.length();
        const float    reach      = FoliageTree::reach(mat.foliage, mesh->bbox.bbox[0], mesh->bbox.bbox[1]);
        const uint32_t anchorBits = uint32_t(mat.foliage.anchor) << 24;
        if(at!=e.worldCenter || scale!=e.worldScale || reach!=e.fadeReach || anchorBits!=e.anchorBits)
          ++mismatch;
        }
      const float distance = std::sqrt(distSq);
      const auto  fade = FoliageTree::fadeBound(e.anchorBits, e.fadeReach, e.worldScale, distance, px);
      const auto  code = FoliageTree::fadeCode(fade);
      const auto  iv   = FoliageFadeInterval::of(e.anchorBits, e.fadeReach, e.worldScale, px, distance);
      VisualObjectsCache::updateTreeFadeCache(e, px, iv);
      obj.fadeReach = e.fadeReach;
      obj.fadeScale = e.worldScale;
      obj.fadePx    = px;
      obj.fadeLo    = iv.lo;
      obj.fadeHi    = iv.hi;
      ++computed;
      if(code==e.treeFade)
        continue;
      // Keep the material's own bend, flutter and radius growth for its cluster.
      const auto* mesh = obj.bucketId->staticMesh;
      const auto& mat  = obj.bucketId->mat;
      const auto  bits = FoliageWind::pack(mat.foliage, wind);
      e.treeFade   = code;
      obj.treeFade = code;
      const float dispGrow = std::max(Displacement::enabled() ? mat.displacement.maxAbsCm() : 0.f,
                                      mat.maxWaterDisplacementCm());
      clustersMem[obj.clusterId].r = mesh->drawn.rConservative + mat.waveMaxAmplitude + dispGrow +
                                     FoliageTree::travel(bits, e.fadeReach, fade);
      clustersMem.markClusters(obj.clusterId);
      }
    outSkipped  = skipped;
    outComputed = computed;
    outMismatch = mismatch;
    };

  uint64_t totalSkipped = 0, totalComputed = 0, totalMismatch = 0;
  if(parallelPrepEnabled() && !verify && treeEntries.size()>=256 && !Workers::serialExecution()) {
    constexpr size_t Chunk = 64;
    const size_t nChunks = (treeEntries.size() + Chunk - 1) / Chunk;
    std::atomic<uint64_t> skipAcc{0}, compAcc{0};
    Workers::parallelTasks(nChunks, [&](size_t c) {
      const size_t b = c * Chunk;
      const size_t e = std::min(b + Chunk, treeEntries.size());
      uint64_t ls = 0, lc = 0, lm = 0;
      processRange(b, e, ls, lc, lm);
      if(profiled) {
        skipAcc.fetch_add(ls, std::memory_order_relaxed);
        compAcc.fetch_add(lc, std::memory_order_relaxed);
        }
      });
    totalSkipped  = skipAcc.load(std::memory_order_relaxed);
    totalComputed = compAcc.load(std::memory_order_relaxed);
    } else {
    processRange(0, treeEntries.size(), totalSkipped, totalComputed, totalMismatch);
    }
  if(profiled) {
    if(totalSkipped!=0)
      FrameProfile::add(FrameProfile::Amount::TreeFadeSkipped, totalSkipped);
    if(totalComputed!=0)
      FrameProfile::add(FrameProfile::Amount::TreeFadeComputed, totalComputed);
    if(totalMismatch!=0)
      FrameProfile::add(FrameProfile::Amount::LodCacheMismatch, totalMismatch);
    }
  }

void VisualObjects::writeTreeOcclusionProbe(std::ostream& out, std::ostream& decisions) {
  drawCmd.writeTreeOcclusionDecisions(decisions);
  refreshLevelEntries();
  for(const auto& entry : levelEntries) {
    auto& obj = objects[entry.id];
    const auto& bucket = *obj.bucketId;
    const auto& mat = bucket.mat;
    if(!FoliageTree::isTree(mat.foliage))
      continue;
    const auto& mesh = *bucket.staticMesh;
    const auto& cluster = clustersMem[obj.clusterId];
    const bool canopy = HiZOccluders::canopy(mat.foliage, mat.alpha==Material::AlphaTest);
    const float grow = mat.hasMaterialMaps() ? FoliageTree::travel(mat.foliage, mesh.bbox.bbox[0], mesh.bbox.bbox[1]) : 0.f;
    const float currentGrow = cluster.r - mesh.drawn.rConservative - mat.waveMaxAmplitude;
    out << cluster.instanceId << ' ' << unsigned(obj.level.stage) << ' ' << cluster.meshletCount << ' ' << canopy
        << ' ' << cluster.pos.x << ' ' << cluster.pos.y << ' ' << cluster.pos.z << ' ' << cluster.r;
    for(size_t i=0; i<16; ++i)
      out << ' ' << obj.pos.data()[i];
    for(const auto& v : mesh.drawn.bbox)
      out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
    auto lo = mesh.drawn.bbox[0] - Vec3(grow);
    auto hi = mesh.drawn.bbox[1] + Vec3(grow);
    if(const auto* box = mesh.treeHiZBox(cluster.firstMeshlet, cluster.meshletCount)) {
      const auto bits = mat.hasMaterialMaps() ? FoliageWind::pack(mat.foliage, FoliageWind::enabled()) : 0u;
      const float reach = FoliageTree::reach(mat.foliage, mesh.bbox.bbox[0], mesh.bbox.bbox[1]);
      const Vec3 up(obj.pos.at(1,0), obj.pos.at(1,1), obj.pos.at(1,2));
      const Vec3 root(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
      const auto fade = FoliageTree::fade(bits, reach, up.length(), (root-scene.camPos()).length(), scene.foliageFade());
      const float margin = FoliageTree::travel(bits, reach, fade);
      lo = Vec3(std::max(lo.x, box->min.x-margin), std::max(lo.y, box->min.y-margin), std::max(lo.z, box->min.z-margin));
      hi = Vec3(std::min(hi.x, box->max.x+margin), std::min(hi.y, box->max.y+margin), std::min(hi.z, box->max.z+margin));
      }
    out << ' ' << grow << ' ' << currentGrow << ' ' << obj.clusterId
        << ' ' << lo.x << ' ' << lo.y << ' ' << lo.z << ' ' << hi.x << ' ' << hi.y << ' ' << hi.z << '\n';
    }
  }

// Levels of detail of own meshes (meshlevels.h): once a frame each object of a mesh with levels is measured on the
// main view — the height of its mesh's box times its scale, at the distance of the box's middle, by the projection
// the shaders of this frame get. An impostor keeps the last 3D level as its fallback caster. Trees can send a
// different 3D slice to both types of shadow views. A deformed object keeps the mesh itself.
void VisualObjects::preFrameUpdateLevels() {
  uint64_t count[1+MeshLevels::MaxLevels] = {};
  impostorDraws.clear();
  const float py   = scene.proj.at(1,1);
  const int   resY = scene.screenRes().y;
  const float cardScale = MeshLevels::impostorScale(resY, scene.outputHeight());
  const bool  shadowLevels = benchShadowLevels==BenchShadowLevels::On ||
                            (benchShadowLevels==BenchShadowLevels::Auto && MeshLevels::shadowLevelsEnabled());
  const bool  fullShadows = benchShadowLevels==BenchShadowLevels::Full;
  const float nearPx = benchShadowNearPx.value_or(MeshLevels::shadowNearPx());
  const bool vsmStats = MeshLevels::vsmFrameStatsEnabled();
  const auto probePx = vsmStats ? MeshLevels::shadowProbePx() : std::nullopt;
  if(probePx)
    shadowProbe = {};
  const bool drawStatic = (DrawCommands::hiddenTypes & (1u << DrawCommands::Static))==0;
  const bool materialMaps = Shaders::options().doMaterialMaps;
  // An object whose scene key (camera position, projection scale, resolutions, shadow/impostor/material flags)
  // and transform stamp are unchanged keeps its last selection: the pick is a piecewise constant function of the
  // screen height with hysteresis, so the same inputs give the same result. World spheres and vertical heights are
  // cached in levelEntries until membership or posStamp changes. Evaluation runs in parallel across chunks via
  // Workers::parallelTasks, and impostor lists plus cluster/instance mutations are merged in original order on the
  // main thread. OPENGOTHIC_LOD_CACHE_VERIFY=1 predicts from the cache, selects fully from uncached geometry and
  // counts the mismatches (0 is parity).
  const bool levelsVerify = lodCacheVerifyEnabled();
  LodSceneInputs in;
  in.cam     = scene.originLwc; // camera.view() uses this origin; inverting the view adds rotation-dependent roundoff
  in.py      = py;
  in.resY    = resY;
  in.cardScale = cardScale;
  in.nearPx  = nearPx;
  in.probePx = probePx ? *probePx : 0.f;
  in.flags   = (shadowLevels ? 1u : 0u) | (fullShadows ? 2u : 0u) | (drawStatic ? 4u : 0u) |
               (materialMaps ? 8u : 0u) | (vsmStats ? 16u : 0u) | (probePx ? 32u : 0u) |
               (uint32_t(benchImpostors) << 6) | (uint32_t(benchShadowLevels) << 8);
  if(!(in==lodScenePrev)) {
    ++lodSceneKey;
    lodScenePrev = in;
    }
  FrameProfile::add(FrameProfile::Amount::ObjectsLevelsN, objectsLevels.size());
  refreshLevelEntries();

  auto evalRange = [&](size_t begin, size_t end, LevelChunkOut& out) {
    out.impostorDraws.clear();
    out.mutations.clear();
    uint64_t localCount[1+MeshLevels::MaxLevels] = {};
    uint64_t localSkipped = 0, localComputed = 0, localVerified = 0, localMismatch = 0;
    uint64_t localLevelBands = 0, localShadowBands = 0;
    ShadowProbe localProbe = {};

    for(size_t idx = begin; idx < end; ++idx) {
      const auto& entry = levelEntries[idx];
      if(!entry.hasMesh)
        continue;
      const size_t id  = entry.id;
      auto&       obj  = objects[id];
      const auto* mesh = obj.bucketId->staticMesh;
      if(mesh==nullptr)
        continue;
      const bool staticInstance = obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable;
      const bool pagedImpostor = obj.pagedInstanceId!=uint32_t(-1) && obj.type==DrawCommands::Static &&
                                 !obj.isGhost && mesh->impostor.px>0.f;
      const bool canImpostor = (obj.impostorShadowCmd!=uint16_t(-1) || pagedImpostor) &&
                               benchImpostors!=BenchImpostors::Off;
      const uint64_t key = (uint64_t(lodSceneKey)<<32) | obj.posStamp;
      const bool cacheable = staticInstance && obj.deformCount==0 && py!=0.f && resY>0 &&
                             benchImpostors!=BenchImpostors::Force && !probePx;
      const bool hit = cacheable && obj.lodKey==key && obj.lodDeform==obj.deformCount;
      MeshLevels::Selection level;
      uint8_t shadowLevel = 0;
      bool shadowCoarse = false;
      uint32_t sunFlags = 0;
      bool probeChanged = false;
      uint32_t joint = 0;
      LevelBandEval bandEval;
      bool hasBandEval = false;
      bool updateAnimPtr = false;

      // Selection depends on distance, but an impostor can enter or leave the view on a turn in place.
      auto drawImpostorSphere = [&](MeshLevels::Selection lv, uint32_t j, const Vec3& center, float radius) {
        if((!lv.impostor() && (j & ~MeshLevels::CanopyVertexNormal)==0) || obj.levelSub!=0 || !obj.visible || !drawStatic)
          return false;
        return scene.frustrum[SceneGlobals::V_Main].testPoint(center, radius);
        };
      auto drawImpostorCached = [&](MeshLevels::Selection lv, uint32_t j) {
        return drawImpostorSphere(lv, j, entry.worldCenter, entry.worldRadius);
        };
      // the cached selection: the band replay takes the stored heights and the fresh visibility
      auto cached = [&](MeshLevels::Selection& lv, uint8_t& sh, uint32_t& j, uint32_t& sun, bool& coarse,
                        LevelBandEval* outBand) {
        lv = obj.level;
        sh = obj.shadowLevel;
        j  = obj.animPtr;
        if(obj.bandCluster!=uint32_t(-1)) {
          const auto ev = evalLevelBand(obj, obj.lodHeight, obj.lodShadowHeight, shadowLevels, fullShadows, lv, sh, coarse);
          sun = ev.sunFlags;
          if(outBand!=nullptr)
            *outBand = ev;
          }
        return drawImpostorCached(lv, j);
        };

      if(hit && !levelsVerify) {
        if(cached(level, shadowLevel, joint, sunFlags, shadowCoarse,
                  obj.bandCluster!=uint32_t(-1) ? &bandEval : nullptr))
          out.impostorDraws.push_back(id);
        if(obj.bandCluster!=uint32_t(-1)) {
          hasBandEval = true;
          if(bandEval.mainActive)
            ++localLevelBands;
          if(bandEval.shadowActive)
            ++localShadowBands;
          }
        if(obj.levelSub==0 && !level.impostor() && !obj.clusterLod)
          ++localCount[level.glb];
        ++localSkipped;
        }
      else {
        MeshLevels::Selection pLevel;
        uint8_t pShadow = 0;
        uint32_t pJoint = 0, pSun = 0;
        bool pCoarse = false;
        const bool pushCache = hit && cached(pLevel, pShadow, pJoint, pSun, pCoarse, nullptr);
        VisualObjectsCache::LevelWorldBounds evalBounds{
            entry.worldCenter, entry.worldRadius, entry.worldScale, entry.worldHeight};
        if(levelsVerify) {
          const auto& box = mesh->bbox.bbox;
          evalBounds = VisualObjectsCache::computeLevelWorldBounds(obj.pos, box[0], box[1]);
          const VisualObjectsCache::LevelWorldBounds cachedBounds{
              entry.worldCenter, entry.worldRadius, entry.worldScale, entry.worldHeight};
          const bool finite = std::isfinite(evalBounds.center.x) && std::isfinite(evalBounds.center.y) &&
                              std::isfinite(evalBounds.center.z) && std::isfinite(evalBounds.radius) &&
                              std::isfinite(evalBounds.scale);
          if(finite && !(evalBounds==cachedBounds))
            ++localMismatch;
          }
        float height = 0, bandShadowHeight = 0;
        if(obj.deformCount==0 && py!=0.f && resY>0) {
          const float distance = (evalBounds.center - in.cam).length();
          height = MeshLevels::screenHeight(evalBounds.height, distance, py, resY);
          const bool forceImpostor = canImpostor && benchImpostors==BenchImpostors::Force && obj.visible;
          if(canImpostor && mesh->treeBough && benchImpostors==BenchImpostors::Auto) {
            const float weight = TreeBough::impostorJointWeight(mesh->impostor.px*cardScale, height);
            joint = TreeBough::impostorJointFade(weight);
            level = mesh->pickLevel(obj.level.stage, weight==1.f ? 0.f : height, weight==1.f, cardScale);
            } else {
            // The forced bench view selects below every threshold.
            level = mesh->pickLevel(obj.level.stage, forceImpostor ? 0.f : height, canImpostor, cardScale);
            }
          shadowLevel = level.glb;
          if(!obj.isGhost && FoliageTree::isTree(obj.bucketId->mat.foliage)) {
            const float shadowHeight = MeshLevels::screenHeight(evalBounds.height, distance, py, 1080);
            const bool boughCrown = obj.type==DrawCommands::Static && mesh->treeBough && obj.levelSub==mesh->treeBough->sourceSub;
            const uint8_t shadowNear = boughCrown && shadowLevels ? 0 : level.glb;
            const uint8_t previousNear = boughCrown && shadowLevels ? 0 : obj.level.glb;
            const bool wasSeparate = obj.shadowLevel!=previousNear;
            shadowLevel = fullShadows ? 0 : MeshLevels::pickShadow(mesh->levels.size(), obj.shadowLevel, wasSeparate,
                                                                 shadowHeight, shadowNear, shadowLevels, nearPx);
            if(vsmStats)
              shadowCoarse = shadowLevels && !MeshLevels::shadowUsesVisual(shadowHeight, wasSeparate, nearPx);
            if(probePx && obj.bandCluster==uint32_t(-1)) {
              const bool probeWasSeparate = obj.shadowProbeLevel!=previousNear;
              const uint8_t probeLevel = fullShadows ? 0 : MeshLevels::pickShadow(mesh->levels.size(), obj.shadowProbeLevel,
                                                                                probeWasSeparate, shadowHeight, shadowNear,
                                                                                shadowLevels, *probePx);
              obj.shadowProbeLevel = probeLevel;
              probeChanged = probeLevel!=shadowLevel;
              if(obj.visible && drawStatic) {
                const auto [first, meshlets] = mesh->levelMeshlets(obj.iboOff, obj.iboLen, probeLevel);
                const auto triangles = mesh->shadowProbeTriangles(first, meshlets);
                if(shadowLevels && !MeshLevels::shadowUsesVisual(shadowHeight, probeWasSeparate, *probePx)) {
                  localProbe.coarseTrees += obj.levelSub==0;
                  localProbe.coarseMeshlets += meshlets;
                  localProbe.coarseTriangles += triangles;
                  }
                if(probeChanged) {
                  const auto [oldFirst, oldMeshlets] = mesh->levelMeshlets(obj.iboOff, obj.iboLen, shadowLevel);
                  localProbe.changedTrees += obj.levelSub==0;
                  localProbe.oldMeshlets += oldMeshlets;
                  localProbe.oldTriangles += mesh->shadowProbeTriangles(oldFirst, oldMeshlets);
                  localProbe.newMeshlets += meshlets;
                  localProbe.newTriangles += triangles;
                  }
                }
              }
            }
          if(obj.bandCluster!=uint32_t(-1)) {
            bandShadowHeight = height*1080.f/float(resY);
            bandEval = evalLevelBand(obj, height, bandShadowHeight, shadowLevels, fullShadows, level, shadowLevel, shadowCoarse);
            sunFlags = bandEval.sunFlags;
            hasBandEval = true;
            if(bandEval.mainActive)
              ++localLevelBands;
            if(bandEval.shadowActive)
              ++localShadowBands;
            }
          if(staticInstance && materialMaps && !level.impostor() &&
             HiZOccluders::canopy(obj.bucketId->mat.foliage, obj.alpha==Material::AlphaTest)) {
            const bool cut = obj.type==DrawCommands::Static && mesh->treeBough && obj.levelSub==mesh->treeBough->sourceSub;
            const float cutL2Px = cut && mesh->levels.size()>1 ? mesh->levels[1].px : 0.f;
            if((cut || obj.bucketId->mat.normal!=nullptr) && MeshLevels::canopyUsesVertexNormal(level.glb, height, cutL2Px))
              joint |= MeshLevels::CanopyVertexNormal;
            }
          }
        if(staticInstance && obj.animPtr!=joint)
          updateAnimPtr = true;
        if(obj.levelSub==0 && !level.impostor() && !obj.clusterLod)
          ++localCount[level.glb];
        const bool pushFull = drawImpostorSphere(level, joint, evalBounds.center, evalBounds.radius);
        if(pushFull)
          out.impostorDraws.push_back(id);
        if(cacheable) {
          obj.lodKey          = key;
          obj.lodDeform       = obj.deformCount;
          obj.lodHeight       = height;
          obj.lodShadowHeight = bandShadowHeight;
          }
        if(obj.deformCount>0)
          obj.lodKey = 0; // a deformed object selects nothing; its return must select anew
        if(hit) {
          ++localVerified;
          if(!(level==pLevel && shadowLevel==pShadow && joint==pJoint && sunFlags==pSun && pushFull==pushCache))
            ++localMismatch;
          }
        ++localComputed;
        }

      const bool needBand = hasBandEval && bandEval.needsApply();
      bool needCluster = false;
      if(obj.pagedInstanceId!=uint32_t(-1)) {
        needCluster = !(level==obj.level && shadowLevel==obj.shadowLevel);
        }
      else if(obj.clusterLod) {
        const auto command = level.impostor() ? obj.impostorShadowCmd : obj.cmdId;
        needCluster = !(level==obj.level && clustersMem[obj.clusterId].commandId==command);
        }
      else {
        const auto& c = clustersMem[obj.clusterId];
        const auto command = level.impostor() ? obj.impostorShadowCmd : obj.cmdId;
        const auto sc = clustersMem.shadow(obj.clusterId);
        const bool separateShadow = shadowLevel!=level.glb;
        uint32_t shadowCommand = separateShadow ? obj.cmdId : (sc.commandId & 0xFFFFu);
        shadowCommand |= sunFlags;
        if(vsmStats && (sc.commandId & (DrawClusters::ShadowVisual | DrawClusters::ShadowCoarse))!=0) {
          shadowCommand |= shadowCoarse ? DrawClusters::ShadowCoarse : DrawClusters::ShadowVisual;
          if(probeChanged)
            shadowCommand |= DrawClusters::ShadowProbeChanged;
          }
        needCluster = !(level==obj.level && c.commandId==command && shadowLevel==obj.shadowLevel &&
                        sc.commandId==shadowCommand);
        }

      if(needBand || updateAnimPtr || needCluster) {
        LevelMutation mut;
        mut.id            = id;
        mut.level         = level;
        mut.shadowLevel   = shadowLevel;
        mut.joint         = joint;
        mut.sunFlags      = sunFlags;
        mut.shadowCoarse  = shadowCoarse;
        mut.probeChanged  = probeChanged;
        mut.updateAnimPtr = updateAnimPtr;
        mut.updateBand    = needBand;
        mut.updateCluster = needCluster;
        if(needBand)
          mut.band = bandEval;
        out.mutations.push_back(mut);
        }
      }

    for(size_t i=0; i<1+MeshLevels::MaxLevels; ++i)
      out.count[i] = localCount[i];
    out.skipped         = localSkipped;
    out.computed        = localComputed;
    out.verified        = localVerified;
    out.mismatch        = localMismatch;
    out.treeLevelBands  = localLevelBands;
    out.treeShadowBands = localShadowBands;
    out.shadowProbe     = localProbe;
    };

  const size_t nChunks = VisualObjectsCache::dispatchChunks(
      levelEntries.size(), 128, parallelPrepEnabled() && !levelsVerify, levelChunks, evalRange);

  size_t totalImpostors = 0;
  for(size_t c=0; c<nChunks; ++c)
    totalImpostors += levelChunks[c].impostorDraws.size();
  impostorDraws.reserve(totalImpostors);

  uint64_t totalSkipped = 0, totalComputed = 0, totalVerified = 0, totalMismatch = 0;
  uint64_t totalLevelBands = 0, totalShadowBands = 0;
  for(size_t c=0; c<nChunks; ++c) {
    const auto& ch = levelChunks[c];
    impostorDraws.insert(impostorDraws.end(), ch.impostorDraws.begin(), ch.impostorDraws.end());
    for(const auto& mut : ch.mutations)
      applyLevelMutation(mut, vsmStats);
    for(size_t i=0; i<1+MeshLevels::MaxLevels; ++i)
      count[i] += ch.count[i];
    totalSkipped     += ch.skipped;
    totalComputed    += ch.computed;
    totalVerified    += ch.verified;
    totalMismatch    += ch.mismatch;
    totalLevelBands  += ch.treeLevelBands;
    totalShadowBands += ch.treeShadowBands;
    if(probePx) {
      shadowProbe.coarseTrees     += ch.shadowProbe.coarseTrees;
      shadowProbe.changedTrees    += ch.shadowProbe.changedTrees;
      shadowProbe.coarseMeshlets  += ch.shadowProbe.coarseMeshlets;
      shadowProbe.coarseTriangles += ch.shadowProbe.coarseTriangles;
      shadowProbe.oldMeshlets     += ch.shadowProbe.oldMeshlets;
      shadowProbe.oldTriangles    += ch.shadowProbe.oldTriangles;
      shadowProbe.newMeshlets     += ch.shadowProbe.newMeshlets;
      shadowProbe.newTriangles    += ch.shadowProbe.newTriangles;
      }
    }
  if(FrameProfile::enabled()) {
    if(totalSkipped!=0)
      FrameProfile::add(FrameProfile::Amount::LevelsSkipped, totalSkipped);
    if(totalComputed!=0)
      FrameProfile::add(FrameProfile::Amount::LevelsComputed, totalComputed);
    if(totalVerified!=0)
      FrameProfile::add(FrameProfile::Amount::LevelsVerified, totalVerified);
    if(totalMismatch!=0)
      FrameProfile::add(FrameProfile::Amount::LodCacheMismatch, totalMismatch);
    if(totalLevelBands!=0)
      FrameProfile::add(FrameProfile::Amount::TreeLevelBands, totalLevelBands);
    if(totalShadowBands!=0)
      FrameProfile::add(FrameProfile::Amount::TreeShadowBands, totalShadowBands);
    }
  // the objects of the first submesh of their meshes: one an object with levels, a spruce of bark and boughs once
  FrameProfile::add(FrameProfile::Amount::MeshLevel0, count[0]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel1, count[1]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel2, count[2]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel3, count[3]);
  FrameProfile::add(FrameProfile::Amount::MeshLevel4, count[4]);
  FrameProfile::add(FrameProfile::Amount::MeshImpostors, impostorDraws.size());
  }

void VisualObjects::logVsmShadowProbe(uint64_t frameNo) const {
  if(const auto px = MeshLevels::shadowProbePx()) {
    const auto& p = shadowProbe;
    Log::i("vsm shadow probe ", frameNo, " px=", *px, " coarse=", p.coarseTrees, "/", p.coarseMeshlets, "/", p.coarseTriangles,
           " changed=", p.changedTrees, " old=", p.oldMeshlets, "/", p.oldTriangles, " new=", p.newMeshlets, "/", p.newTriangles);
    }
  }

// Legacy wind (the original's WIND/WIND_ALT vegetation): the matrix is a pure function of the world clock and the
// placement, so an object outside every view keeps its last matrix until a view reaches it again — there is no debt
// to catch up. The test is the animation LOD's conservative one (world/animationlod.h): the main frustum, both
// shadow cascades and a camera radius, the sphere grown by the wave amplitude and a margin. A cleared shadow
// frustum rejects everything. OPENGOTHIC_WIND_LOD=0 computes every object every frame, as before.
// OPENGOTHIC_WIND_PARALLEL=0 keeps the loop on the caller; by default the objects are dealt to the worker pool:
// the matrix is pure, and the writes of updateInstance are disjoint per object (instance slots, cluster spheres)
// or atomic (the dirty bits, the bough transforms), so the result does not depend on the order; the join orders
// the writes before the storage commit.
void VisualObjects::preFrameUpdateWind() {
  if(objectsWind.empty())
    return;
  static const bool lod = []{
    const char* e = std::getenv("OPENGOTHIC_WIND_LOD");
    return e==nullptr || e[0]!='0';
    }();
  static const bool par = []{
    const char* e = std::getenv("OPENGOTHIC_WIND_PARALLEL");
    return e==nullptr || e[0]!='0';
    }();
  constexpr float Margin       = 100.f;   // cm, on top of the wave amplitude
  constexpr float CameraRadius = 3000.f;  // cm, the animation LOD's shadow reach
  constexpr float CameraRadiusSq = CameraRadius*CameraRadius;

  if(windEntriesDirty) {
    windEntries.clear();
    windEntries.reserve(objectsWind.size());
    for(size_t id : objectsWind)
      windEntries.push_back(WindEntry{uint32_t(id), {}, 0.f, false});
    std::sort(windEntries.begin(), windEntries.end(), [](const WindEntry& a, const WindEntry& b){
      return a.id < b.id;
      });
    for(auto& e : windEntries) {
      auto& object = objects[e.id];
      const auto* mesh   = object.bucketId->staticMesh;
      if(mesh!=nullptr) {
        const auto& box = mesh->bbox.bbox;
        Vec3 middle = (box[0]+box[1])*0.5f;
        object.pos.project(middle);
        const Vec3 x(object.pos.at(0,0),object.pos.at(0,1),object.pos.at(0,2));
        const Vec3 y(object.pos.at(1,0),object.pos.at(1,1),object.pos.at(1,2));
        const Vec3 z(object.pos.at(2,0),object.pos.at(2,1),object.pos.at(2,2));
        const float scale = std::sqrt(Vec3::dotProduct(x,x)+Vec3::dotProduct(y,y)+Vec3::dotProduct(z,z));
        e.center    = middle;
        const float dispGrow = std::max(Displacement::enabled() ? object.bucketId->mat.displacement.maxAbsCm() : 0.f,
                                        object.bucketId->mat.maxWaterDisplacementCm());
        e.radius    = mesh->bbox.rConservative*scale + object.bucketId->mat.waveMaxAmplitude + dispGrow + Margin;
        e.hasBounds = true;
        }
      }
    windEntriesDirty = false;
    }

  const auto& main = scene.frustrum[SceneGlobals::V_Main];
  const auto& sh0  = scene.frustrum[SceneGlobals::V_Shadow0];
  const auto& sh1  = scene.frustrum[SceneGlobals::V_Shadow1];
  const Vec3  cam  = scene.camPos();
  const auto  windFrame = WorldWind::frameParams(scene.tickCount, scene.windPeriod,
                                                 scene.zWindEnabled, scene.windScale, scene.legacyWind);
  const bool  profiled  = FrameProfile::enabled();

  auto processRange = [&](size_t begin, size_t end, uint64_t& outComp, uint64_t& outSkip) {
    uint64_t comp = 0, skip = 0;
    for(size_t i = begin; i < end; ++i) {
      const auto& e = windEntries[i];
      if(lod && e.hasBounds) {
        const bool near = (e.center-cam).quadLength() < CameraRadiusSq;
        if(!near && !main.testPoint(e.center,e.radius) &&
           !sh0.testPoint(e.center,e.radius) && !sh1.testPoint(e.center,e.radius)) {
          ++skip;
          continue;
          }
        }
      const auto& object = objects[e.id];
      auto position = WorldWind::shaderMatrix(object.pos, windFrame, object.wind, object.windIntensity);
      updateInstance(e.id, &position, true);
      ++comp;
      }
    outComp = comp;
    outSkip = skip;
    };

  uint64_t totalComputed = 0, totalSkipped = 0;
  if(par && windEntries.size() > 4096) {
    constexpr size_t Chunk = 512;
    const size_t nChunks = (windEntries.size() + Chunk - 1) / Chunk;
    std::atomic<uint64_t> compAcc{0}, skipAcc{0};
    Workers::parallelTasks(nChunks, [&](size_t c) {
      const size_t b = c * Chunk;
      const size_t e = std::min(b + Chunk, windEntries.size());
      uint64_t lc = 0, ls = 0;
      processRange(b, e, lc, ls);
      if(profiled) {
        compAcc.fetch_add(lc, std::memory_order_relaxed);
        skipAcc.fetch_add(ls, std::memory_order_relaxed);
        }
      });
    totalComputed = compAcc.load(std::memory_order_relaxed);
    totalSkipped  = skipAcc.load(std::memory_order_relaxed);
    } else {
    processRange(0, windEntries.size(), totalComputed, totalSkipped);
    }
  if(profiled) {
    FrameProfile::add(FrameProfile::Amount::WindComputed, totalComputed);
    FrameProfile::add(FrameProfile::Amount::WindSkipped,  totalSkipped);
    }
  }

// Levels of detail of strands (reports/content/2026-11-npc-hair/lod.md). A hair is thinner than a pixel, so the
// ribbon is drawn a pixel wide with the hair's share of it as its cover (strandRibbon, vertex_process.glsl). As
// long as it stays under a pixel, a few hairs can be drawn as one that is as wide as all of them: the cover of the
// hair on screen is the same, and the work of culling, vertices and pixels falls with the count. The meshlets of
// strands are dealt out evenly (groommesh.cpp), so a level is the start of the list: the cluster draws that many
// meshlets and the instance tells the vertex shader how much wider a strand is.
//   OPENGOTHIC_GROOM_LOD=<pixels>  hairs are merged until one is this wide on screen (0.5 by default); 0: no levels
void VisualObjects::preFrameUpdateStrands() {
  if(objectsStrand.empty())
    return;
  static const float merged = []{
    const char* e = std::getenv("OPENGOTHIC_GROOM_LOD");
    return e!=nullptr ? std::max(0.f,float(std::atof(e))) : 0.5f;
    }();
  static const int   Steps    = 8;                 // levels per halving of the count
  static const float ShareMin = 0.02f;             // a far head keeps this much: a few hundred hairs
  const float py   = std::abs(scene.proj.at(1,1));
  const float resY = float(scene.screenRes().y);
  if(py<=0 || resY<=0)
    return;

  for(auto id:objectsStrand) {
    auto&          obj      = objects[id];
    const uint32_t meshlets = obj.iboLen/PackedMesh::MaxInd;
    const auto*    mesh     = obj.bucketId->staticMesh;
    float          share    = 1;
    if(merged>0 && mesh!=nullptr && mesh->strandWidth>0) {
      const Vec3  at    = Vec3(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
      const float scale = Vec3(obj.pos.at(0,0), obj.pos.at(0,1), obj.pos.at(0,2)).length();
      const float depth = std::max((at-scene.camPos()).length(), 1.f);
      const float pixel = 2.f*depth/(py*resY);     // a pixel at the head, in the world's units
      share = std::clamp(mesh->strandWidth*scale/(merged*pixel), ShareMin, 1.f);
      }
    // the level moves only when the wanted one is a whole step away: no flicker between two counts
    const float want  = -float(Steps)*std::log2(share);
    int         level = obj.strandLevel;
    if(std::abs(want-float(level))>=1.f)
      level = int(std::lround(want));
    level = std::clamp(level, 0, 255);
    const uint32_t count = std::clamp(uint32_t(std::ceil(float(meshlets)*std::exp2(-float(level)/float(Steps)))), 1u, meshlets);
    obj.strandLevel = uint8_t(level);
    if(count==obj.strandMeshlets)
      continue;
    obj.strandMeshlets = count;
    obj.strandWider    = float(meshlets)/float(count);
    if(obj.visible) {
      clustersMem[obj.clusterId].meshletCount = count;
      clustersMem.markClusters(obj.clusterId);
      }
    updateInstance(id);
    }
  }

void VisualObjects::preFrameUpdateMorph() {
  for(auto it=objectsMorph.begin(); it!=objectsMorph.end(); ) {
    auto& obj = objects[*it];

    bool reschedule = false;
    MorphData data = {};
    for(size_t i=0; i<Resources::MAX_MORPH_LAYERS; ++i) {
      auto&    ani  = obj.morphAnim[i];
      auto&    bk   = *obj.bucketId;
      auto&    anim = (*bk.staticMesh->morph.anim)[ani.id];
      uint64_t time = (scene.tickCount-ani.timeStart);

      float    alpha     = float(time%anim.tickPerFrame)/float(anim.tickPerFrame);
      float    intensity = ani.intensity*morphWeight(obj,ani);

      if(scene.tickCount>ani.timeUntil) {
        data.morph[i].intensity = 0;
        continue;
        }

      // a still face (S_ANGRY) is watched too while it fades in, or has an end time to go at
      const bool fadingIn = !ani.manual && anim.blendIn>0 && float(time)*anim.blendIn<1;
      if(anim.numFrames>1 || ani.manual || ani.timeUntil!=uint64_t(-1) || fadingIn)
        reschedule = true;

      const uint32_t samplesPerFrame = uint32_t(anim.samplesPerFrame);
      if(ani.manual) {
        data.morph[i].indexOffset = uint32_t(anim.index);
        data.morph[i].sample0     = ani.frame0*samplesPerFrame;
        data.morph[i].sample1     = ani.frame1*samplesPerFrame;
        data.morph[i].alpha       = uint16_t(ani.alpha*uint16_t(-1));
        data.morph[i].intensity   = uint16_t(intensity*uint16_t(-1));
        continue;
        }
      data.morph[i].indexOffset = uint32_t(anim.index);
      data.morph[i].sample0     = uint32_t((time/anim.tickPerFrame+0)%anim.numFrames)*samplesPerFrame;
      data.morph[i].sample1     = uint32_t((time/anim.tickPerFrame+1)%anim.numFrames)*samplesPerFrame;
      data.morph[i].alpha       = uint16_t(alpha*uint16_t(-1));
      data.morph[i].intensity   = uint16_t(intensity*uint16_t(-1));
      }

    obj.objMorphAnim.set(&data, 0, sizeof(data));
    if(!reschedule)
      it = objectsMorph.erase(it); else
      it++;
    }
  }
