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
#include "graphics/meshlevelinterval.h"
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

// f(begin,end) over [0,count): on the worker pool when there is enough of it (OPENGOTHIC_PARALLEL_PREP=0: never)
template<class F>
void prepTasks(size_t count, bool allowed, const F& f) {
  static const bool par = []{
    const char* e = std::getenv("OPENGOTHIC_PARALLEL_PREP");
    return e==nullptr || e[0]!='0';
    }();
  constexpr size_t Chunk = 64;
  if(!par || !allowed || count<4*Chunk || Workers::serialExecution()) {
    f(size_t(0),count);
    return;
    }
  Workers::parallelTasks((count+Chunk-1)/Chunk, [&](size_t c) {
    f(c*Chunk, std::min((c+1)*Chunk,count));
    });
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
  if(coldPools.deformCount(obj)!=0 || coldPools.bandCluster(obj)!=uint32_t(-1) || obj.clusterLod)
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

// The wind of a tree fades with the distance (FoliageTree::fade; tree-wind.md, section 4), and a tree with less
// wind needs less room for it. The sphere of a cluster is the instance's own, so it is set by the fade the tree
// has in this frame: the frustum test of every view and the pages of the virtual shadow map go by it. The camera
// and the scale are those the shaders of this frame get (SceneGlobals::commitUbo is ahead of this), the fade is
// taken with a margin and in steps (fadeBound), so the sphere is never less than the motion. The box of the
// bucket is one for all the instances of a mesh and keeps the whole of the travel
// Each tree holds the distance interval where its quantized fade code stands (foliagefadeinterval.h) and fadeBound is
// re-evaluated only when the distance leaves the interval, the tree changes its size or px changes. The places and the
// intervals lie side by side (objectentries.h), so a tree whose fade holds is passed over without reading its object,
// and a still camera evaluates nothing.
// OPENGOTHIC_LOD_CACHE_VERIFY=1 re-evaluates the fade on every skip and counts the mismatches (0 is parity).
void VisualObjects::preFrameUpdateTrees() {
  if(objectsTree.empty())
    return;
  const bool verify = lodCacheVerifyEnabled();
  FrameProfile::add(FrameProfile::Amount::ObjectsTreeN, objectsTree.size());

  const Vec3  camera = scene.camPos();
  const float px     = scene.foliageFade();
  const auto  wind   = FoliageWind::enabled();
  const bool  profiled = FrameProfile::enabled();

  if(treeIdsDirty || treeEntriesPx!=px) {
    VisualObjectsInternal::refreshIds(objectsTree,treeIds,treeIdsDirty);
    treeEntries.assign(treeIds.size(), ObjectEntries::Tree()); // the first pass takes back what the objects hold
    for(size_t i=0; i<treeIds.size(); ++i)
      objects[treeIds[i]].treeEntry = uint32_t(i);
    treeEntriesPx = px;
    }

  const auto fadeOf = [&](const Object& obj, float distance, float& reach, float& scale, uint32_t& bits) {
    const auto& mesh = *obj.bucketId->staticMesh;
    const auto& mat  = obj.bucketId->mat;
    assert(FoliageTree::isFading(mat.foliage));
    reach = FoliageTree::reach(mat.foliage, mesh.bbox.bbox[0], mesh.bbox.bbox[1]);
    scale = ObjectEntries::upScale(obj.pos);
    bits  = uint32_t(mat.foliage.anchor) << 24;
    return FoliageTree::fadeBound(bits, reach, scale, distance, px);
    };

  uint64_t totalMismatch = 0;
  treeMisses.clear();
  for(size_t i=0; i<treeEntries.size(); ++i) {
    if(!treeEntries[i].holds(camera)) {
      treeMisses.push_back(uint32_t(i));
      continue;
      }
    if(verify) {
      const auto& obj = objects[treeIds[i]];
      float    reach = 0, scale = 0;
      uint32_t bits  = 0;
      if(obj.bucketId->staticMesh!=nullptr && coldPools.deformCount(obj)==0 &&
         FoliageTree::fadeCode(fadeOf(obj, (treeEntries[i].at-camera).length(), reach, scale, bits))!=obj.treeFade)
        ++totalMismatch;
      }
    }

  auto processMiss = [&](uint32_t i) -> bool {
    auto&       obj  = objects[treeIds[i]];
    const auto* mesh = obj.bucketId->staticMesh;
    if(mesh==nullptr || coldPools.deformCount(obj)>0)
      return false; // a deformed mesh sets its sphere by its points
    const auto& mat = obj.bucketId->mat;
    const Vec3  at(obj.pos.at(3,0), obj.pos.at(3,1), obj.pos.at(3,2));
    const float distance = (at-camera).length();
    if(obj.fadePx==px && distance>=obj.fadeLo && distance<obj.fadeHi) {
      treeEntries[i].set(at, obj.fadeLo, obj.fadeHi);
      return false;
      }
    float    reach = 0, scale = 0;
    uint32_t anchorBits = 0;
    const auto fade = fadeOf(obj, distance, reach, scale, anchorBits);
    const auto code = FoliageTree::fadeCode(fade);
    const auto iv   = FoliageFadeInterval::of(anchorBits, reach, scale, px, distance);
    obj.fadePx = px;
    obj.fadeLo = iv.lo;
    obj.fadeHi = iv.hi;
    treeEntries[i].set(at, iv.lo, iv.hi);
    if(code==obj.treeFade)
      return true;
    // Keep the material's own bend, flutter and radius growth for its cluster.
    const auto bits = FoliageWind::pack(mat.foliage, wind);
    obj.treeFade = code;
    const float dispGrow = std::max(Displacement::enabled() ? mat.displacement.maxAbsCm() : 0.f,
                                    mat.maxWaterDisplacementCm());
    clustersMem[obj.clusterId].r = mesh->drawn.rConservative + mat.waveMaxAmplitude + dispGrow +
                                   FoliageTree::travel(bits, reach, fade) + (obj.rootSlope ? 250.f : 0.f);
    clustersMem.markClusters(obj.clusterId);
    return true;
    };

  std::atomic<uint64_t> computed{0};
  prepTasks(treeMisses.size(), !verify, [&](size_t begin, size_t end) {
    uint64_t local = 0;
    for(size_t k=begin; k<end; ++k)
      local += processMiss(treeMisses[k]);
    if(profiled)
      computed.fetch_add(local, std::memory_order_relaxed);
    });
  if(profiled) {
    const uint64_t done = computed.load(std::memory_order_relaxed);
    if(treeIds.size()!=done)
      FrameProfile::add(FrameProfile::Amount::TreeFadeSkipped, treeIds.size()-done);
    if(done!=0)
      FrameProfile::add(FrameProfile::Amount::TreeFadeComputed, done);
    if(totalMismatch!=0)
      FrameProfile::add(FrameProfile::Amount::LodCacheMismatch, totalMismatch);
    }
  }

// The fade depends on the size of the tree, not on where it stands.
void VisualObjects::treeMoved(Object& obj, const Matrix4x4& to) {
  if(ObjectEntries::upScale(to)!=ObjectEntries::upScale(obj.pos))
    treeFadeLost(obj);
  if(!treeIdsDirty && obj.fadePx==treeEntriesPx)
    treeEntries[obj.treeEntry].set(Vec3(to.at(3,0), to.at(3,1), to.at(3,2)), obj.fadeLo, obj.fadeHi);
  }

void VisualObjects::treeFadeLost(Object& obj) {
  obj.fadePx = -1;
  if(!treeIdsDirty)
    treeEntries[obj.treeEntry] = ObjectEntries::Tree();
  }

void VisualObjects::writeTreeOcclusionProbe(std::ostream& out, std::ostream& decisions) {
  drawCmd.writeTreeOcclusionDecisions(decisions);
  writeTreeLevels(out);
  }

void VisualObjects::refreshLevelIds() {
  if(!levelsIdsDirty)
    return;
  VisualObjectsInternal::refreshIds(objectsLevels,levelsIds,levelsIdsDirty);
  levelEntries.assign(levelsIds.size(), ObjectEntries::Level());
  for(size_t i=0; i<levelsIds.size(); ++i)
    objects[levelsIds[i]].levelEntry = uint32_t(i);
  }

void VisualObjects::writeTreeLevels(std::ostream& out) {
  refreshLevelIds();
  for(auto id : levelsIds) {
    auto& obj = objects[id];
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

// Where the camera has moved every object is measured again: the pick by the height reads the object only and is
// made on the worker pool, then the loop below writes one object after another.
VisualObjects::LevelPick VisualObjects::pickObjectLevel(const Object& obj, const StaticMesh& mesh,
                                                        const ObjectEntries::Level& at, const Vec3& cam,
                                                        bool canImpostor) const {
  const auto& in           = lodScenePrev;
  const bool  shadowLevels = (in.flags & LodShadowLevels)!=0;
  const bool  fullShadows  = (in.flags & LodFullShadows)!=0;
  LevelPick   ret;
  const float distance = (at.middle-cam).length();
  ret.height = MeshLevels::screenHeight(at.height, distance, in.py, in.resY);
  const bool forceImpostor = canImpostor && benchImpostors==BenchImpostors::Force && obj.visible;
  if(canImpostor && mesh.treeBough && benchImpostors==BenchImpostors::Auto) {
    const float weight = TreeBough::impostorJointWeight(mesh.impostor.px*in.cardScale,ret.height);
    ret.joint = TreeBough::impostorJointFade(weight);
    ret.level = mesh.pickLevel(obj.level.stage, weight==1.f ? 0.f : ret.height, weight==1.f, in.cardScale);
    } else {
    // The forced bench view selects below every threshold.
    ret.level = mesh.pickLevel(obj.level.stage, forceImpostor ? 0.f : ret.height, canImpostor, in.cardScale);
    }
  ret.shadowLevel = ret.level.glb;
  if(!obj.isGhost && FoliageTree::isTree(obj.bucketId->mat.foliage)) {
    ret.tree         = true;
    ret.shadowHeight = MeshLevels::screenHeight(at.height, distance, in.py, 1080);
    const bool boughCrown = obj.type==DrawCommands::Static && mesh.treeBough && obj.levelSub==mesh.treeBough->sourceSub;
    ret.shadowNear   = boughCrown && shadowLevels ? 0 : ret.level.glb;
    ret.previousNear = boughCrown && shadowLevels ? 0 : obj.level.glb;
    const bool wasSeparate = obj.shadowLevel!=ret.previousNear;
    ret.shadowLevel = fullShadows ? 0 : MeshLevels::pickShadow(mesh.levels.size(), obj.shadowLevel, wasSeparate,
                                                               ret.shadowHeight, ret.shadowNear, shadowLevels, in.nearPx);
    if((in.flags & LodVsmStats)!=0)
      ret.shadowCoarse = shadowLevels && !MeshLevels::shadowUsesVisual(ret.shadowHeight, wasSeparate, in.nearPx);
    }
  return ret;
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
  // An object whose non-camera scene key (projection scale, resolutions, shadow/impostor/material flags),
  // transform stamp, deform count, and analytical squared-distance interval [loSq, hiSq) hold keeps its last
  // selection without sqrt or StaticMesh reads: the pick is a piecewise-constant function of screen height with
  // hysteresis (meshlevelinterval.h). The band replay (when bandCluster is active) and visibility-driven outputs
  // (impostor list, cluster counters) still run every frame. Continuous fade bands keep a singleton [d0Sq, nextafter)
  // interval. Forced bench impostors and the shadow probe take the full path. OPENGOTHIC_LOD_CACHE_VERIFY=1 predicts
  // from the cache, selects fully and counts the mismatches (0 is parity).
  const bool levelsVerify = lodCacheVerifyEnabled();
  const Vec3 cam = scene.originLwc; // camera.view() uses this origin; inverting the view adds rotation-dependent roundoff
  LodSceneInputs in;
  in.py        = py;
  in.resY      = resY;
  in.cardScale = cardScale;
  in.nearPx    = nearPx;
  in.probePx   = probePx ? *probePx : 0.f;
  in.flags     = (shadowLevels ? LodShadowLevels : 0u) | (fullShadows ? LodFullShadows : 0u) | (drawStatic ? 4u : 0u) |
                 (materialMaps ? 8u : 0u) | (vsmStats ? LodVsmStats : 0u) | (probePx ? 32u : 0u) |
                 (uint32_t(benchImpostors) << 6) | (uint32_t(benchShadowLevels) << 8);
  const bool sceneChanged = !(in==lodScenePrev);
  if(sceneChanged) {
    ++lodSceneKey;
    lodScenePrev = in;
    }
  FrameProfile::add(FrameProfile::Amount::ObjectsLevelsN, objectsLevels.size());
  refreshLevelIds();
  const auto impostorAllowed = [](const Object& obj, const StaticMesh& mesh) {
    const bool pagedImpostor = obj.pagedInstanceId!=uint32_t(-1) && obj.type==DrawCommands::Static &&
                               !obj.isGhost && mesh.impostor.px>0.f;
    return (obj.impostorShadowCmd!=uint16_t(-1) || pagedImpostor) && benchImpostors!=BenchImpostors::Off;
    };
  const bool measurable     = py!=0.f && resY>0;
  const bool cacheableScene = measurable && benchImpostors!=BenchImpostors::Force && !probePx;
  bool aheadAll    = false;
  bool aheadMisses = false;
  if(!sceneChanged && cacheableScene && !levelsVerify) {
    levelMisses.clear();
    for(size_t i=0; i<levelEntries.size(); ++i) {
      if(!levelEntries[i].holds(cam))
        levelMisses.push_back(uint32_t(i));
      }
    if(!levelMisses.empty()) {
      aheadMisses = true;
      levelPicks.resize(levelsIds.size());
      prepTasks(levelMisses.size(), true, [&](size_t begin, size_t end) {
        for(size_t k=begin; k<end; ++k) {
          const uint32_t i = levelMisses[k];
          const auto& obj  = objects[levelsIds[i]];
          const auto* mesh = obj.bucketId->staticMesh;
          const uint32_t deformCount = coldPools.deformCount(obj);
          if(mesh==nullptr || deformCount!=0)
            continue;
          auto& at = levelEntries[i];
          at.refresh(obj.pos, mesh->bbox.bbox, obj.posStamp);
          const bool staticInstance = obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable;
          const uint64_t key = (uint64_t(lodSceneKey)<<32) | obj.posStamp;
          if(staticInstance && obj.lodKey==key && obj.lodDeform==deformCount) {
            const float sq = (at.middle-cam).quadLength();
            if(sq>=obj.lodLoSq && sq<obj.lodHiSq) {
              at.setInterval(obj.lodLoSq, obj.lodHiSq);
              continue;
              }
            }
          levelPicks[i] = pickObjectLevel(obj, *mesh, at, cam, impostorAllowed(obj,*mesh));
          }
        });
      }
    }
  else {
    if(sceneChanged || !cacheableScene) {
      for(auto& e : levelEntries)
        e.invalidateInterval();
      }
    if(measurable && !levelsVerify) {
      aheadAll = true;
      levelPicks.resize(levelsIds.size());
      prepTasks(levelsIds.size(), true, [&](size_t begin, size_t end) {
        for(size_t i=begin; i<end; ++i) {
          const auto& obj  = objects[levelsIds[i]];
          const auto* mesh = obj.bucketId->staticMesh;
          if(mesh==nullptr || coldPools.deformCount(obj)!=0)
            continue;
          levelEntries[i].refresh(obj.pos, mesh->bbox.bbox, obj.posStamp);
          levelPicks[i] = pickObjectLevel(obj, *mesh, levelEntries[i], cam, impostorAllowed(obj,*mesh));
          }
        });
      }
    }
  for(size_t entry=0; entry<levelsIds.size(); ++entry) {
    const size_t id  = levelsIds[entry];
    auto&       obj  = objects[id];
    auto&       at   = levelEntries[entry];
    const uint32_t deformCount = coldPools.deformCount(obj);
    const uint32_t bandCluster = coldPools.bandCluster(obj);
    const bool staticInstance = obj.type==DrawCommands::Static || obj.type==DrawCommands::Movable;
    const uint64_t key = (uint64_t(lodSceneKey)<<32) | obj.posStamp;
    const bool cacheable = staticInstance && deformCount==0 && measurable &&
                           benchImpostors!=BenchImpostors::Force && !probePx;
    const bool hit = cacheable && obj.lodKey==key && obj.lodDeform==deformCount && at.holds(cam);
    if(hit && !levelsVerify && bandCluster==uint32_t(-1)) {
      if((obj.level.impostor() || (obj.animPtr & ~MeshLevels::CanopyVertexNormal)!=0) &&
         obj.levelSub==0 && obj.visible && drawStatic &&
         scene.frustrum[SceneGlobals::V_Main].testPoint(at.middle,at.radius))
        impostorDraws.push_back(id);
      if(obj.levelSub==0 && !obj.level.impostor() && !obj.clusterLod)
        ++count[obj.level.glb];
      FrameProfile::add(FrameProfile::Amount::LevelsSkipped,1);
      continue;
      }
    const auto* mesh = obj.bucketId->staticMesh;
    if(mesh==nullptr)
      continue;
    MeshLevels::Selection level;
    uint8_t shadowLevel = 0;
    bool shadowCoarse = false;
    uint32_t sunFlags = 0;
    bool probeChanged = false;
    uint32_t joint = 0;
    // Selection depends on distance, but an impostor can enter or leave the view on a turn in place.
    auto drawImpostor = [&](MeshLevels::Selection lv, uint32_t j, const StaticMesh* m) {
      if((!lv.impostor() && (j & ~MeshLevels::CanopyVertexNormal)==0) || obj.levelSub!=0 || !obj.visible || !drawStatic)
        return false;
      if(m!=nullptr && (!at.known || at.stamp!=obj.posStamp))
        at.refresh(obj.pos, m->bbox.bbox, obj.posStamp);
      return scene.frustrum[SceneGlobals::V_Main].testPoint(at.middle,at.radius);
      };
    // the cached selection: the band replay takes the stored heights and the fresh visibility
    auto cached = [&](MeshLevels::Selection& lv, uint8_t& sh, uint32_t& j, uint32_t& sun, bool& coarse) {
      lv = obj.level;
      sh = obj.shadowLevel;
      j  = obj.animPtr;
      if(bandCluster!=uint32_t(-1)) {
        coarse = vsmStats && (clustersMem.shadow(obj.clusterId).commandId & DrawClusters::ShadowCoarse)!=0;
        sun = updateLevelBand(obj, obj.lodHeight, obj.lodShadowHeight, shadowLevels, fullShadows, lv, sh, coarse);
        }
      return drawImpostor(lv,j,nullptr);
      };
    if(hit && !levelsVerify) {
      if(cached(level, shadowLevel, joint, sunFlags, shadowCoarse))
        impostorDraws.push_back(id);
      if(obj.levelSub==0 && !level.impostor() && !obj.clusterLod)
        ++count[level.glb];
      FrameProfile::add(FrameProfile::Amount::LevelsSkipped,1);
      }
    else {
      MeshLevels::Selection pLevel;
      uint8_t pShadow = 0;
      uint32_t pJoint = 0, pSun = 0;
      bool pCoarse = false;
      const bool pushCache = hit && cached(pLevel, pShadow, pJoint, pSun, pCoarse);
      const bool canImpostor = impostorAllowed(obj,*mesh);
      const bool cut = obj.type==DrawCommands::Static && mesh->treeBough && obj.levelSub==mesh->treeBough->sourceSub;
      const float cutL2Px = cut && mesh->levels.size()>1 ? mesh->levels[1].px : 0.f;
      const bool checkCanopy = staticInstance && materialMaps &&
                               HiZOccluders::canopy(obj.bucketId->mat.foliage, obj.alpha==Material::AlphaTest) &&
                               (cut || obj.bucketId->mat.normal!=nullptr);
      float height = 0, bandShadowHeight = 0;
      if(deformCount==0 && measurable) {
        at.refresh(obj.pos, mesh->bbox.bbox, obj.posStamp);
        const LevelPick pick = (aheadAll || aheadMisses)
                                 ? levelPicks[entry]
                                 : pickObjectLevel(obj, *mesh, at, cam, canImpostor);
        height       = pick.height;
        level        = pick.level;
        joint        = pick.joint;
        shadowLevel  = pick.shadowLevel;
        shadowCoarse = pick.shadowCoarse;
        if(pick.tree) {
          const float   shadowHeight = pick.shadowHeight;
          const uint8_t shadowNear   = pick.shadowNear, previousNear = pick.previousNear;
          if(probePx && bandCluster==uint32_t(-1)) {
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
                shadowProbe.coarseTrees += obj.levelSub==0;
                shadowProbe.coarseMeshlets += meshlets;
                shadowProbe.coarseTriangles += triangles;
                }
              if(probeChanged) {
                const auto [oldFirst, oldMeshlets] = mesh->levelMeshlets(obj.iboOff, obj.iboLen, shadowLevel);
                shadowProbe.changedTrees += obj.levelSub==0;
                shadowProbe.oldMeshlets += oldMeshlets;
                shadowProbe.oldTriangles += mesh->shadowProbeTriangles(oldFirst, oldMeshlets);
                shadowProbe.newMeshlets += meshlets;
                shadowProbe.newTriangles += triangles;
                }
              }
            }
          }
        if(bandCluster!=uint32_t(-1)) {
          bandShadowHeight = height*1080.f/float(resY);
          sunFlags = updateLevelBand(obj, height, bandShadowHeight, shadowLevels, fullShadows, level, shadowLevel, shadowCoarse);
          }
        if(checkCanopy && !level.impostor() && MeshLevels::canopyUsesVertexNormal(level.glb, height, cutL2Px))
          joint |= MeshLevels::CanopyVertexNormal;
        }
      if(staticInstance && obj.animPtr!=joint) {
        // The otherwise idle animation slot holds the impostor joint and the crown's normal-map choice.
        obj.animPtr = joint;
        const uint32_t packed = joint | obj.rootSlope;
        obj.objInstance.set(&packed, offsetof(InstanceDesc,animPtr), sizeof(packed));
        if(auto* band = tryBandState(obj); band!=nullptr && !band->bandInstance.isEmpty())
          band->bandInstance.set(&packed, offsetof(InstanceDesc,animPtr), sizeof(packed));
        }
      if(obj.levelSub==0 && !level.impostor() && !obj.clusterLod)
        ++count[level.glb];
      const bool pushFull = drawImpostor(level,joint,mesh);
      if(pushFull)
        impostorDraws.push_back(id);
      if(cacheable) {
        MeshLevelInterval::Params mp;
        mp.atHeight     = at.height;
        mp.py           = py;
        mp.resY         = resY;
        mp.cardScale    = cardScale;
        mp.nearPx       = nearPx;
        mp.impostorPx   = mesh->impostor.px;
        mp.cutL2Px      = cutL2Px;
        mp.levelCount   = mesh->levels.size();
        for(size_t i=0; i<std::min(mesh->levels.size(), MeshLevels::MaxLevels); ++i)
          mp.levelPx[i] = mesh->levels[i].px;
        mp.canImpostor  = canImpostor;
        mp.treeBough    = bool(mesh->treeBough);
        mp.bandCluster  = bandCluster!=uint32_t(-1);
        mp.boughCrown   = cut;
        mp.isTree       = !obj.isGhost && FoliageTree::isTree(obj.bucketId->mat.foliage);
        mp.isGhost      = obj.isGhost;
        mp.shadowLevels = shadowLevels;
        mp.fullShadows  = fullShadows;
        mp.vsmStats     = vsmStats;
        mp.checkCanopy  = checkCanopy;

        MeshLevelInterval::State ms;
        ms.level        = level;
        ms.shadowLevel  = shadowLevel;
        ms.shadowCoarse = shadowCoarse;
        ms.joint        = joint;
        ms.bandWord     = coldPools.bandWord(obj);

        const float d0Sq = (at.middle-cam).quadLength();
        const auto  iv   = MeshLevelInterval::of(mp, ms, d0Sq);
        obj.lodLoSq         = iv.loSq;
        obj.lodHiSq         = iv.hiSq;
        obj.lodKey          = key;
        obj.lodDeform       = deformCount;
        obj.lodHeight       = height;
        obj.lodShadowHeight = bandShadowHeight;
        at.setInterval(iv.loSq, iv.hiSq);
        }
      else {
        at.invalidateInterval();
        obj.lodLoSq = 1.f;
        obj.lodHiSq = 0.f;
        if(deformCount>0)
          obj.lodKey = 0; // a deformed object selects nothing; its return must select anew
        }
      if(hit) {
        FrameProfile::add(FrameProfile::Amount::LevelsVerified,1);
        if(!(level==pLevel && shadowLevel==pShadow && joint==pJoint && sunFlags==pSun && pushFull==pushCache))
          FrameProfile::add(FrameProfile::Amount::LodCacheMismatch,1);
        }
      FrameProfile::add(FrameProfile::Amount::LevelsComputed,1);
    }
    if(obj.pagedInstanceId!=uint32_t(-1)) {
      if(level==obj.level && shadowLevel==obj.shadowLevel)
        continue;
      if(level.impostor()!=obj.level.impostor())
        ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, level.impostor());
      obj.level = level;
      obj.shadowLevel = shadowLevel;
      continue;
      }
    auto& c = clustersMem[obj.clusterId];
    const auto command = level.impostor() ? obj.impostorShadowCmd : obj.cmdId;
    if(obj.clusterLod) {
      if(level==obj.level && c.commandId==command)
        continue;
      obj.level = level;
      obj.shadowLevel = shadowLevel;
      if(c.commandId!=command) {
        for(uint32_t k=0; k<obj.clusterCount; ++k) {
          clustersMem.bumpHistory(obj.clusterId+k);
          clustersMem[obj.clusterId+k].commandId = command;
          }
        clustersMem.markClusters(obj.clusterId, obj.clusterCount);
        }
      continue;
      }
    auto  sc = clustersMem.shadow(obj.clusterId);
    const bool separateShadow = shadowLevel!=level.glb;
    uint32_t shadowCommand = separateShadow ? obj.cmdId : (sc.commandId & 0xFFFFu);
    shadowCommand |= sunFlags;
    if(vsmStats && (sc.commandId & (DrawClusters::ShadowVisual | DrawClusters::ShadowCoarse))!=0) {
      shadowCommand |= shadowCoarse ? DrawClusters::ShadowCoarse : DrawClusters::ShadowVisual;
      if(probeChanged)
        shadowCommand |= DrawClusters::ShadowProbeChanged;
      }
    if(level==obj.level && c.commandId==command && shadowLevel==obj.shadowLevel &&
       sc.commandId==shadowCommand)
      continue;
    obj.level = level;
    obj.shadowLevel = shadowLevel;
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
      const auto shadow = mesh->levelMeshlets(obj.iboOff, obj.iboLen, shadowLevel);
      sc.firstMeshlet = shadow.first;
      sc.meshletCount = shadow.second;
      // The regular command has room for the full GLB, even when the impostor command only reserves the last one.
      } else {
      sc.firstMeshlet = 0;
      sc.meshletCount = 0;
      }
    clustersMem.setShadow(obj.clusterId, sc);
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
    auto* ms  = !obj.isEmpty() ? tryMorphState(obj) : nullptr;
    if(ms==nullptr) {
      it = objectsMorph.erase(it);
      continue;
      }

    bool reschedule = false;
    MorphData data = {};
    for(size_t i=0; i<MaxMorphLayers; ++i) {
      auto&    ani  = ms->morphAnim[i];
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

    ms->objMorphAnim.set(&data, 0, sizeof(data));
    if(!reschedule)
      it = objectsMorph.erase(it); else
      it++;
    }
  }
