#include "visualobjects.h"
#include "visualobjects_internal.h"

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/AccelerationStructure>
#include <Tempest/Color>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Encoder>
#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <Tempest/Painter>
#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

#include "camera.h"
#include "gameservices.h"
#include "graphics/bounds.h"
#include "graphics/clusterpagepool.h"
#include "graphics/crownlight.h"
#include "graphics/drawbuckets.h"
#include "graphics/drawclusters.h"
#include "graphics/drawcommands.h"
#include "graphics/dynamic/frustrum.h"
#include "graphics/foliagebush.h"
#include "graphics/foliagewind.h"
#include "graphics/globalsopt.h"
#include "graphics/instancestorage.h"
#include "graphics/material.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevels.h"
#include "graphics/rtscene.h"
#include "graphics/sceneglobals.h"
#include "resources.h"
#include "shaders.h"

using namespace Tempest;

static RtScene::Category toRtCategory(DrawCommands::Type t) {
  switch (t) {
    case DrawCommands::Landscape: return RtScene::Landscape;
    case DrawCommands::Static:    return RtScene::Static;
    case DrawCommands::Movable:   return RtScene::Movable;
    case DrawCommands::Animated:  return RtScene::None;
    case DrawCommands::Pfx:       return RtScene::None;
    case DrawCommands::Morph:     return RtScene::None;
    }
  return RtScene::None;
  }

void VisualObjects::updateRtAs(size_t id) {
  auto& obj = objects[id];
  const auto cat = toRtCategory(obj.type);
  if(cat!=RtScene::Landscape && cat!=RtScene::Static)
    return; // never in the scene: NPC, movable vob, pfx, morph
  if(!Shaders::options().doRtScene)
    return;
  std::lock_guard<std::mutex> guard(rtSync);
  if(obj.rtDirty)
    return;
  obj.rtDirty = true;
  rtDirty.push_back(id);
  }

void VisualObjects::updateRtSlot(RtScene& out, Object& obj) {
  // What the frame-time walk of the old scene took: visible objects with a BLAS of a supported category and material.
  // The solid and alpha-tested landscape is in the BLAS of its Landscape (addRtLandscape) instead.
  const AccelerationStructure* blas = nullptr;
  const StaticMesh*            mesh = nullptr;
  const auto                   cat  = toRtCategory(obj.type);
  bool inScene = !obj.isEmpty();
  if(inScene) {
    mesh    = obj.bucketId->staticMesh;
    blas    = mesh!=nullptr ? mesh->blas(obj.iboOff, obj.iboLen) : nullptr;
    inScene = blas!=nullptr && RtScene::isSupported(obj.bucketId->mat, cat) &&
              !RtScene::isMergedLandscape(obj.bucketId->mat, cat);
    }
  if(!inScene) {
    if(obj.rtSlot!=RtScene::NoSlot)
      out.freeSlot(obj.rtSlot);
    obj.rtSlot = RtScene::NoSlot;
    return;
    }
  if(obj.rtSlot==RtScene::NoSlot)
    obj.rtSlot = out.allocSlot();
  // the triangles of the BLAS: of the coarsest level of detail when the mesh has levels (meshlevels.h)
  const auto slice = mesh->rtSlice(obj.iboOff, obj.iboLen);
  out.setSlot(obj.rtSlot, obj.pos, *blas, obj.bucketId->mat, *mesh, slice.first, slice.second, obj.visible);
  }

void VisualObjects::prepareGlobals(Encoder<CommandBuffer>& enc, uint8_t fId) {
  const bool markers = GlobalsOpt::isProfileMarkersEnabled();
  // Commit small synchronous cluster patches before waking InstanceStorage's async
  // direct-mapped upload thread, avoiding concurrent PCIe WC write contention.
  if(markers) enc.setDebugMarker("Globals-clusters");
  clustersMem.commit(enc, fId);
  if(markers) enc.setDebugMarker("Globals-instances");
  instanceMem.commit(enc, fId);
  if(markers) enc.setDebugMarker("Globals-drawcmd");
  drawCmd.commit(enc);
  if(markers) enc.setDebugMarker("Globals-buckets");
  bucketsMem.commit(enc, fId);
  }

void VisualObjects::visibilityPass(Tempest::Encoder<Tempest::CommandBuffer> &cmd, int pass, bool history,
                                   bool visBufferActive, bool skipVisEligible) {
  drawCmd.visibilityPass(cmd, pass, history, visBufferActive, skipVisEligible);
  }

void VisualObjects::visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  drawCmd.visibilityStats(cmd, fId);
  }

void VisualObjects::visibilityVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                                  const Tempest::StorageBuffer* vsmPageListOverride, DrawCommands::VsmPassMode mode,
                                  const Tempest::StorageBuffer* vsmStaticDirtyInd) {
  drawCmd.visibilityVsm(cmd, geometryStats, vsmPageListOverride, mode, vsmStaticDirtyInd);
  }

void VisualObjects::drawMultiply(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Multiply);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Multiply2);
  }

void VisualObjects::drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // return;
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Ghost);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::AdditiveLight);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Waterfall);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Transparent);
  }

bool VisualObjects::hasVisibleWater(const Frustrum& fr) {
  VisualObjectsInternal::refreshIds(objectsWater, waterIds, waterIdsDirty);
  for(auto id : waterIds) {
    const auto& obj = objects[id];
    if(!obj.visible || obj.isEmpty())
      continue;
    for(uint32_t i=0; i<obj.clusterCount; ++i) {
      const auto& c = clustersMem[obj.clusterId + i];
      if(c.r<=0.f || c.meshletCount==0)
        continue;
      if(fr.testPoint(c.pos, c.r + 200.f))
        return true;
      }
    }
  return false;
  }

void VisualObjects::drawWater(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // return;
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Water);
  }

void VisualObjects::drawGBuffer(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, DrawCommands::HistoryDraw history,
                                uint32_t skipSkinnedVisBeforeCmdId) {
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::Solid, history, skipSkinnedVisBeforeCmdId);
  drawCmd.drawCommon(cmd, SceneGlobals::V_Main, Material::AlphaTest, history);
  drawImpostors(cmd, fId, history!=DrawCommands::HistoryDraw::Off);
  }

void VisualObjects::prepareImpostors(uint8_t fId) {
  auto& pub = impostorPub[fId];
  pub.clear();
  if(impostorDraws.empty())
    return;

  const auto meshOf = [this](size_t id) { return objects[id].bucketId->staticMesh; };
  // Near cards first within a mesh: the depth test then rejects the ones behind them.
  const Vec3 eye = scene.camPos();
  const auto distance = [&](size_t id) {
    const auto& m = objects[id].pos;
    return (Vec3(m.at(3,0), m.at(3,1), m.at(3,2)) - eye).quadLength();
    };
  std::sort(impostorDraws.begin(), impostorDraws.end(), [&](size_t a, size_t b) {
    const auto *ma = meshOf(a), *mb = meshOf(b);
    if(ma!=mb)
      return std::less<const StaticMesh*>()(ma, mb);
    return distance(a)<distance(b);
    });
  impostorInstances.resize(impostorDraws.size());
  const uint32_t lightFlags = (CrownLight::enabled() ? 0u : 1u) |
                              ((FoliageWind::enabled() & FoliageWind::Light)!=0 ? 0u : 2u);
  const StaticMesh* last = nullptr; // the draws lie by mesh: what is the mesh's own is found once
  uint32_t          meshLight = 0, meshOpt = 0;
  for(size_t i=0; i<impostorDraws.size(); ++i) {
    const auto& obj = objects[impostorDraws[i]];
    auto& instance  = impostorInstances[i];
    std::copy_n(obj.pos.data(), 16, instance.transform);
    instance.info[0] = clustersMem[obj.clusterId].instanceId;
    instance.info[2] = obj.animPtr & ~MeshLevels::CanopyVertexNormal;
    if(const auto* mesh = meshOf(impostorDraws[i]); mesh!=last) {
      last      = mesh;
      meshLight = lightFlags | (mesh->crownRays() ? 4u : 0u);
      meshOpt   = 0u;
      if(mesh->pagedAsset && mesh->pagedAsset->hasVoxels) {
        // The impostor draws the whole tree, even when the submitting submesh is bark.
        for(const auto& sub : mesh->sub)
          if(sub.material.foliage.translucency>0.f)
            meshOpt = FoliageBush::packOpt(sub.material.foliage);
        }
      }
    instance.info[1] = meshLight;
    instance.info[3] = meshOpt;
    }

  auto& buffer = impostorBuffer[fId];
  const size_t bytes = impostorInstances.size()*sizeof(ImpostorInstance);
  if(buffer.byteSize()<bytes) {
    Resources::recycle(std::move(buffer));
    buffer = Resources::device().ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, std::max<size_t>(4096,bytes+bytes/2));
    }
  buffer.update(impostorInstances.data(), 0, bytes);

  for(size_t first=0; first<impostorDraws.size();) {
    const auto* mesh = meshOf(impostorDraws[first]);
    size_t end = first+1;
    while(end<impostorDraws.size() && meshOf(impostorDraws[end])==mesh)
      ++end;
    ImpostorPub run;
    run.joint = mesh->treeBough!=nullptr;
    const Vec3 lo = mesh->bbox.bbox[0], hi = mesh->bbox.bbox[1];
    const Vec3 center = (lo+hi)*0.5f;
    const float radius = (hi-lo).length()*0.5f;
    const Vec3  half   = radius>0.f ? (hi-lo)*(0.5f/radius) : Vec3();
    run.push.centerRadius = Vec4(center.x, center.y, center.z, radius);
    run.push.halfExtent   = Vec4(half.x, half.y, half.z, 0.f);
    for(size_t t=0; t<3; ++t)
      run.tex[t] = mesh->impostor.textures[t].shared();
    run.first = first;
    run.count = end-first;
    pub.push_back(std::move(run));
    first = end;
    }
  }

void VisualObjects::drawImpostors(Tempest::Encoder<CommandBuffer>& cmd, uint8_t fId, bool history) {
  const auto& pub = impostorPub[fId];
  if(pub.empty() || (DrawCommands::hiddenTypes & (1u << DrawCommands::Static))!=0)
    return;

  const auto sampler = Sampler::trillinear(ClampMode::ClampToEdge);
  const auto& shaders = Shaders::inst();
  bool joint = pub.front().joint;
  cmd.setDebugMarker("GBuffer-impostors"); // a row of their own in the pass timings
  cmd.setPipeline(shaders.impostorPipeline(history, joint));
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, impostorBuffer[fId]);
  for(const auto& run:pub) {
    if(joint!=run.joint) {
      joint = run.joint;
      cmd.setPipeline(shaders.impostorPipeline(history, joint));
      }
    cmd.setPushData(run.push);
    cmd.setBinding(2, run.tex[0], sampler);
    cmd.setBinding(3, run.tex[1], sampler);
    if(Shaders::options().doMaterialMaps)
      cmd.setBinding(4, run.tex[2], sampler);
    cmd.draw(nullptr, 0, 6, run.first, run.count);
    }
  cmd.setDebugMarker("GBuffer");
  }

void VisualObjects::drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& cmd, int layer) {
  // return;
  auto view = SceneGlobals::VisCamera(SceneGlobals::V_Shadow0 + layer);
  drawCmd.drawCommon(cmd, view, Material::Solid);
  drawCmd.drawCommon(cmd, view, Material::AlphaTest);
  }

void VisualObjects::drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                            const Tempest::StorageBuffer* vsmPageListOverride) {
  drawCmd.drawVsm(cmd, vsmPageListOverride);
  }

void VisualObjects::drawHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  drawCmd.drawHiZ(cmd);
  }

void VisualObjects::postFrameupdate() {
  instanceMem.join();
  }

void VisualObjects::updateRtScene(RtScene& out, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  {
    std::lock_guard<std::mutex> guard(rtSync);
    std::swap(rtDirty, rtDirtyFrame);
    std::swap(rtFreed, rtFreedFrame);
    for(auto id:rtDirtyFrame)
      if(id<objects.size())
        objects[id].rtDirty = false;
  }
  for(auto slot:rtFreedFrame)
    out.freeSlot(slot);
  for(auto id:rtDirtyFrame)
    if(id<objects.size())
      updateRtSlot(out, objects[id]);
  rtFreedFrame.clear();
  rtDirtyFrame.clear();

  {
    // the BLAS of Landscapes: a chunk comes with its publication and goes when it is released
    std::lock_guard<std::mutex> guard(rtSync);
    std::swap(rtLandscapeDirty, rtLandscapeDirtyFrame);
    for(auto id:rtLandscapeDirtyFrame) {
      auto& l = rtLandscapes[id];
      l.dirty = false;
      if(!l.used)
        continue;
      if(l.slot==RtScene::NoSlot)
        l.slot = out.allocSlot();
      out.setLandscapeSlot(l.slot, *l.blas, l.alpha, l.geom.data(), l.geom.size(), l.visible);
      }
    rtLandscapeDirtyFrame.clear();
  }
  out.commit(cmd, fId);
  }

size_t VisualObjects::addRtLandscape(const AccelerationStructure& blas, Material::AlphaFunc alpha,
                                     std::vector<RtScene::Geometry> geom) {
  std::lock_guard<std::mutex> guard(rtSync);
  size_t id = rtLandscapes.size();
  if(!rtLandscapesFree.empty()) {
    id = rtLandscapesFree.back();
    rtLandscapesFree.pop_back();
    } else {
    rtLandscapes.emplace_back();
    }
  auto& l = rtLandscapes[id];
  l.blas    = &blas;
  l.geom    = std::move(geom);
  l.alpha   = alpha;
  l.slot    = RtScene::NoSlot;
  l.used    = true;
  l.visible = true;
  if(!l.dirty) {
    l.dirty = true;
    rtLandscapeDirty.push_back(id);
    }
  return id;
  }

void VisualObjects::setRtLandscapeVisible(size_t id, bool visible) {
  std::lock_guard<std::mutex> guard(rtSync);
  auto& l = rtLandscapes[id];
  if(l.visible==visible)
    return;
  l.visible = visible;
  if(!l.dirty) {
    l.dirty = true;
    rtLandscapeDirty.push_back(id);
    }
  }

void VisualObjects::freeRtLandscape(size_t id) {
  std::lock_guard<std::mutex> guard(rtSync);
  auto& l = rtLandscapes[id];
  // the slot goes at the next frame, as an object's; a dirty mark left behind finds the record unused or reused
  if(l.slot!=RtScene::NoSlot)
    rtFreed.push_back(l.slot);
  l.blas = nullptr;
  l.geom.clear();
  l.slot = RtScene::NoSlot;
  l.used = false;
  rtLandscapesFree.push_back(id);
  }

void VisualObjects::dbgClusters(Tempest::Painter& p, Vec2 wsz) {
  auto cam = GameServices::inst().camera();
  if(cam==nullptr)
    return;
  /*
  for(auto& c:clusters) {
    dbgDraw(p, wsz, *cam, c);
    }
  */

  /*
  if(auto pl = GameServices::inst().player()) {
    Cluster cx;
    cx.pos = pl->position();
    cx.r   = 100;
    dbgDraw(p, wsz, *cam, cx);
    }
  */
  }

void VisualObjects::dbgDraw(Tempest::Painter& p, Vec2 wsz, const Camera& cam, const DrawClusters::Cluster& cx) {
  auto  c       = cx.pos;
  auto  project = cam.projective();

  cam.view().project(c);
  //const vec3  c     = (scene.view * vec4(sphere.xyz, 1)).xyz;
  const float R     = cx.r;
  const float znear = cam.zNear();
  if(c.z - R < znear)
    ;//return;

  // depthMin = znear / (c.z + r);
  // float z = c.z + R;
  // depthMin  = scene.project[3][2]/z + scene.project[2][2];

  float P00 = project[0][0];
  float P11 = project[1][1];

  Vec3  cr   = c * R;
  float czr2 = c.z * c.z - R * R;

  float vx   = std::sqrt(c.x * c.x + czr2);
  float minx = (vx * c.x - cr.z) / (vx * c.z + cr.x);
  float maxx = (vx * c.x + cr.z) / (vx * c.z - cr.x);

  float vy   = std::sqrt(c.y * c.y + czr2);
  float miny = (vy * c.y - cr.z) / (vy * c.z + cr.y);
  float maxy = (vy * c.y + cr.z) / (vy * c.z - cr.y);

  Vec4 aabb;
  aabb = Vec4(minx * P00, miny * P11, maxx * P00, maxy * P11);
  aabb = aabb*0.5 + Vec4(0.5);

  aabb.x = aabb.x * wsz.x;
  aabb.z = aabb.z * wsz.x;

  aabb.y = aabb.y * wsz.y;
  aabb.w = aabb.w * wsz.y;

  if(aabb.x>=aabb.z)
    Log::d("");
  if(aabb.y>=aabb.w)
    Log::d("");

  p.setBrush(Color(0,0,1,0.1f));
  p.drawRect(int(aabb.x), int(aabb.y), int(aabb.z-aabb.x), int(aabb.w-aabb.y));
  }

void VisualObjects::dbgDrawBBox(Tempest::Painter& p, Tempest::Vec2 wsz, const Camera& cam, const DrawClusters::Cluster& c) {
  /*
  auto& b       = buckets[c.bucketId];
  auto  project = cam.viewProj();

  Vec4  aabb     = Vec4(1, 1, -1, -1);
  float depthMin = 1;
  for(uint32_t i=0; i<8; ++i) {
    float x = b[i&0x1 ? 1 : 0].x;
    float y = b[i&0x2 ? 1 : 0].y;
    float z = b[i&0x4 ? 1 : 0].z;

    const Vec3 pos = Vec3(x, y, z);
    Vec4 trPos = Vec4(pos,1.0);
    trPos = Vec4(obj.mat*trPos, 1.0);
    trPos = scene.viewProject*trPos;
    if(trPos.w<znear || false) {
      depthMin = 0;
      aabb     = vec4(0,0,1,1);
      return true;
      }

    vec3 bp = trPos.xyz/trPos.w;

    aabb.xy  = min(aabb.xy,  bp.xy);
    aabb.zw  = max(aabb.zw,  bp.xy);
    depthMin = min(depthMin, bp.z);
    }
  aabb = aabb*0.5 + Vec4(0.5);

  aabb.x = aabb.x * wsz.x;
  aabb.z = aabb.z * wsz.x;

  aabb.y = aabb.y * wsz.y;
  aabb.w = aabb.w * wsz.y;

  if(aabb.x>=aabb.z)
    Log::d("");
  if(aabb.y>=aabb.w)
    Log::d("");

  p.setBrush(Color(0,0,1,0.1f));
  p.drawRect(int(aabb.x), int(aabb.y), int(aabb.z-aabb.x), int(aabb.w-aabb.y));
  */
  }
