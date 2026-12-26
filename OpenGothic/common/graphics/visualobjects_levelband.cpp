#include "visualobjects.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "graphics/foliagetree.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/treelevelband.h"

// The level bands of a tree with a bough hierarchy (treelevelband.h). The object's own cluster keeps the finer side of
// the main view's band and of the shadow's, a second cluster with an instance of its own draws the coarser side through
// the same command: the hierarchy mesh's command has the masked shadow pipelines (DrawCommands::commandId). Its room in
// the command is reserved once, for the largest level below the mesh itself; a view takes either its main range or its
// shadow range.

void VisualObjects::allocLevelBand(Object& obj) {
  const auto& mesh = *obj.bucketId->staticMesh;
  uint32_t reserve = 0;
  for(size_t i=1; i<=std::min(mesh.levels.size(), MeshLevels::MaxLevels); ++i)
    reserve = std::max(reserve, mesh.levelMeshlets(obj.iboOff, obj.iboLen, i).second);
  // the masked pipelines come with the impostor joint's (DrawCommands::commandId)
  if(reserve==0 || mesh.impostor.px<=0.f)
    return;
  obj.bandCmd      = obj.cmdId;
  obj.bandReserve  = reserve;
  // The VSM visibility and meshlet passes read this optional record after the ordinary instance.
  struct SunCaster {
    uint32_t firstMeshlet, meshletCount, commandId;
    float    cmPerTexel;
    uint32_t fullFirstMeshlet, lod1FirstMeshlet, lod1MeshletCount;
    float    lod1CmPerTexel;
    };
  static_assert(sizeof(InstanceDesc)==64 && sizeof(SunCaster)==32);
  const bool hasL4 = mesh.levels.size()==MeshLevels::MaxLevels && mesh.levels.back().px>0.f &&
                     mesh.levels.back().sub.size()==mesh.sub.size() && obj.impostorShadowCmd!=uint16_t(-1) &&
                     std::ranges::all_of(mesh.levels.back().sub, [](auto range) { return range.second!=0; }) &&
                     std::ranges::any_of(mesh.sub, [](const auto& sub) { return FoliageTree::isTree(sub.material.foliage); });
  const size_t bytes = sizeof(InstanceDesc) + (hasL4 ? sizeof(SunCaster) : 0);
  obj.bandInstance = instanceMem.alloc(bytes);
  if(hasL4) {
    instanceMem.realloc(obj.objInstance, bytes);
    clustersMem[obj.clusterId].instanceId = obj.objInstance.offsetId<InstanceDesc>();
    const auto [first, count] = mesh.levelMeshlets(obj.iboOff, obj.iboLen, MeshLevels::MaxLevels);
    // Every material uses the same diameter, including the largest authored displacement of any part of the tree.
    float grow = 0;
    for(const auto& sub : mesh.sub) {
      const auto& p = sub.material.foliage;
      const auto  bits = FoliageWind::pack(p, FoliageWind::Wind);
      grow = std::max(grow, FoliageTree::travel(bits, FoliageTree::reach(p, mesh.bbox.bbox[0], mesh.bbox.bbox[1])));
      }
    const Tempest::Vec3 margin(2*grow, 2*grow, 2*grow);
    const float diameter = (mesh.drawn.bbox[1] - mesh.drawn.bbox[0] + margin).length();
    SunCaster caster {first, count, obj.impostorShadowCmd | DrawClusters::ShadowCoarse, diameter / mesh.levels.back().px,
                      0, 0, 0, 0.f};
    if(mesh.treeBough && obj.levelSub==mesh.treeBough->sourceSub &&
       mesh.levels.front().sub.size()==mesh.sub.size()) {
      const auto [full, fullCount] = mesh.levelMeshlets(obj.iboOff, obj.iboLen, 0);
      const auto [lod1, lod1Count]  = mesh.levelMeshlets(obj.iboOff, obj.iboLen, 1);
      const float height = mesh.bbox.bbox[1].y - mesh.bbox.bbox[0].y + margin.y;
      if(fullCount>0 && lod1Count>0 && height>0.f) {
        caster.fullFirstMeshlet = full;
        caster.lod1FirstMeshlet = lod1;
        caster.lod1MeshletCount = lod1Count;
        caster.lod1CmPerTexel   = height / TreeLevelBand::ShadowPx[0];
        }
      }
    obj.objInstance.set(&caster, sizeof(InstanceDesc), sizeof(caster));
    caster.meshletCount |= 1u << 31; // VSM_SUN_COARSE_SIDE: only the owner may submit an unmasked L4
    caster.lod1MeshletCount = 0; // the coarse side never owns the full crown
    obj.bandInstance.set(&caster, sizeof(InstanceDesc), sizeof(caster));
    }
  obj.bandCluster  = clustersMem.alloc(*obj.bucketId, obj.iboOff/PackedMesh::MaxInd, 0, obj.bucketId.toInt(), obj.bandCmd);
  auto& band = clustersMem[obj.bandCluster];
  band.instanceId = obj.bandInstance.offsetId<InstanceDesc>();
  if(const uint32_t flags = clustersMem.shadow(obj.clusterId).commandId & 0xFFFF0000u)
    clustersMem.setShadow(obj.bandCluster, {0, 0, flags});
  if((clustersMem.history(obj.clusterId) & DrawClusters::HistoryStatic)!=0)
    clustersMem.setHistoryStatic(obj.bandCluster);
  drawCmd.addClusters(obj.bandCmd, reserve);
  }

void VisualObjects::freeLevelBand(Object& obj) {
  if(obj.bandCluster==uint32_t(-1))
    return;
  drawCmd.addClusters(obj.bandCmd, -obj.bandReserve);
  clustersMem.free(obj.bandCluster, 1);
  obj.bandCluster  = uint32_t(-1);
  obj.bandInstance = InstanceStorage::Id();
  obj.bandCmd      = uint16_t(-1);
  obj.bandReserve  = 0;
  obj.bandWord     = 0;
  }

// Evaluates the level bands of a tree with a bough hierarchy without mutating shared scene state, so
// preFrameUpdateLevels can run across worker threads and apply changes deterministically on the main thread.
VisualObjects::LevelBandEval VisualObjects::evalLevelBand(const Object& obj, float height, float shadowHeight,
                                                          bool shadowLevels, bool fullShadows,
                                                          MeshLevels::Selection& level, uint8_t& shadowLevel,
                                                          bool& shadowCoarse) const {
  LevelBandEval out;
  const auto&  mesh  = *obj.bucketId->staticMesh;
  const size_t count = std::min(mesh.levels.size(), MeshLevels::MaxLevels);
  const bool scale = FoliageTree::isTree(obj.bucketId->mat.foliage);
  const auto& own = clustersMem[obj.clusterId];
  const bool treeStats = (clustersMem.shadow(obj.clusterId).commandId &
                          (DrawClusters::ShadowVisual | DrawClusters::ShadowCoarse))!=0;
  uint32_t sunFlags = 0, coarseSunFlags = 0;
  TreeLevelBand::Pick main, shadow;
  if(!obj.isGhost && !level.impostor()) {
    float px[MeshLevels::MaxLevels] = {};
    for(size_t i=0; i<count; ++i)
      px[i] = mesh.levels[i].px;
    main  = TreeLevelBand::main(px, count, height);
    level = {main.fine, main.fine};
    const bool crown = obj.levelSub==mesh.treeBough->sourceSub;
    if(scale && fullShadows)
      shadow = {};
    else if(scale && shadowLevels)
      shadow = TreeLevelBand::shadow(count, shadowHeight, crown ? 0 : main.fine);
    else
      shadow = main; // the shadow takes the visual GLB
    if(shadowLevels && !fullShadows && obj.bandInstance.size()>sizeof(InstanceDesc)) {
      sunFlags = coarseSunFlags = DrawClusters::ShadowSunLod;
      if(crown && scale) {
        sunFlags |= uint32_t(TreeLevelBand::midSun(shadow, false)) << DrawClusters::ShadowMidSunShift;
        coarseSunFlags |= uint32_t(TreeLevelBand::midSun(shadow, true)) << DrawClusters::ShadowMidSunShift;
        }
      }
    shadowLevel = shadow.fine;
    if(treeStats)
      shadowCoarse = scale && shadowLevels && shadow.fine!=(crown ? 0 : main.fine);
    if(crown)
      main = {main.fine, main.fine, 0.f}; // its main view is the bough cut
    }

  out.mainActive   = main.active();
  out.shadowActive = shadow.active();
  out.sunFlags     = sunFlags;

  const uint32_t word = TreeLevelBand::word(main, shadow, false);
  out.word        = word;
  out.wordChanged = word!=obj.bandWord;

  // The coarser side: in the main view the band's GLB, in the shadows the shadow band's. A side whose share is zero
  // is never drawn there: the main view skips the cluster (visibility_pass.comp), the shadows mask the last GLB away
  const auto& band = clustersMem[obj.bandCluster];
  auto        next = band;
  next.pos = own.pos;
  next.r   = own.r;
  next.meshletCount = 0;
  const auto curShadow  = clustersMem.shadow(obj.bandCluster);
  auto       nextShadow = curShadow;
  nextShadow.firstMeshlet = 0;
  nextShadow.meshletCount = 0;
  if(word!=0 && obj.visible) {
    const auto coarseShadow = mesh.levelMeshlets(obj.iboOff, obj.iboLen, shadow.active() ? shadow.coarse : count);
    const auto coarseMain   = main.active() ? mesh.levelMeshlets(obj.iboOff, obj.iboLen, main.coarse) : coarseShadow;
    next.firstMeshlet       = coarseMain.first;
    next.meshletCount       = coarseMain.second;
    nextShadow.firstMeshlet = coarseShadow.first;
    nextShadow.meshletCount = coarseShadow.second;
    const uint32_t treeClass = !treeStats ? 0 :
                               (scale && shadowLevels ? DrawClusters::ShadowCoarse : DrawClusters::ShadowVisual);
    nextShadow.commandId    = obj.bandCmd | treeClass | coarseSunFlags;
    }
  out.nextBand       = next;
  out.clusterChanged = std::memcmp(&band, &next, sizeof(next))!=0;
  out.historyChanged = band.firstMeshlet!=next.firstMeshlet || band.meshletCount!=next.meshletCount;
  out.nextBandShadow = nextShadow;
  out.shadowChanged  = !(curShadow==nextShadow);
  return out;
  }

void VisualObjects::applyLevelBand(Object& obj, const LevelBandEval& ev) {
  if(ev.wordChanged) {
    obj.bandWord = ev.word;
    const uint32_t coarse = ev.word==0 ? 0 : ev.word | TreeLevelBand::Coarse;
    obj.objInstance.set(&ev.word, offsetof(InstanceDesc,deformPtr), sizeof(ev.word));
    obj.bandInstance.set(&coarse, offsetof(InstanceDesc,deformPtr), sizeof(coarse));
    }
  if(ev.clusterChanged) {
    if(ev.historyChanged)
      clustersMem.bumpHistory(obj.bandCluster);
    clustersMem[obj.bandCluster] = ev.nextBand;
    clustersMem.markClusters(obj.bandCluster);
    }
  if(ev.shadowChanged)
    clustersMem.setShadow(obj.bandCluster, ev.nextBandShadow);
  }
