#include "drawcommands.h"
#include "resources.h"

#include <Tempest/Log>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <ostream>
#include <unordered_map>

#include "graphics/clusterlodrender.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/encodebatch.h"
#include "graphics/globalsopt.h"
#include "graphics/visbuffer.h"
#include "graphics/mesh/submesh/animmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/treeboughrender.h"
#include "graphics/visualobjects.h"
#include "graphics/vsmcache.h"
#include "shaders.h"

#include "benchprobe.h"
#include "frameprofile.h"

using namespace Tempest;

static_assert(uint8_t(Material::Solid)         == EncodeBatchOpt::AlphaSolid);
static_assert(uint8_t(Material::AlphaTest)     == EncodeBatchOpt::AlphaAlphaTest);
static_assert(uint8_t(Material::Water)         == EncodeBatchOpt::AlphaWater);
static_assert(uint8_t(Material::Ghost)         == EncodeBatchOpt::AlphaGhost);
static_assert(uint8_t(Material::Multiply)      == EncodeBatchOpt::AlphaMultiply);
static_assert(uint8_t(Material::Multiply2)     == EncodeBatchOpt::AlphaMultiply2);
static_assert(uint8_t(Material::Transparent)   == EncodeBatchOpt::AlphaTransparent);
static_assert(uint8_t(Material::AdditiveLight) == EncodeBatchOpt::AlphaAdditiveLight);
static_assert(uint8_t(Material::Waterfall)     == EncodeBatchOpt::AlphaWaterfall);

static_assert(uint8_t(DrawCommands::Landscape) == EncodeBatchOpt::DrawTypeLandscape);
static_assert(uint8_t(DrawCommands::Static)    == EncodeBatchOpt::DrawTypeStatic);
static_assert(uint8_t(DrawCommands::Movable)   == EncodeBatchOpt::DrawTypeMovable);
static_assert(uint8_t(DrawCommands::Animated)  == EncodeBatchOpt::DrawTypeAnimated);
static_assert(uint8_t(DrawCommands::Pfx)       == EncodeBatchOpt::DrawTypePfx);
static_assert(uint8_t(DrawCommands::Morph)     == EncodeBatchOpt::DrawTypeMorph);

static_assert(uint8_t(Shaders::Bough::None)    == EncodeBatchOpt::BoughNone);
static_assert(uint8_t(Shaders::Bough::Cards)   == EncodeBatchOpt::BoughCards);
static_assert(uint8_t(Shaders::Bough::Joint)   == EncodeBatchOpt::BoughJoint);

struct DrawCommands::BindTarget {
  uint32_t            bucketId     = 0xFFFFFFFFu;
  DrawCommands::Type  type         = DrawCommands::Landscape;
  Material::AlphaFunc alpha        = Material::Solid;
  bool                bindless     = false;
  bool                texInShadow  = false;
  bool                shadowmapReq = false;
  bool                sceneInfoReq = false;
  bool                fogReq       = false;
  };

namespace {

enum class LodView { Default, Base, Normal, Levels };
LodView benchLodView = LodView::Default;
bool ownMeshMask = false;

struct LodPush {
  float    thresholdPx = 0;
  float    projection  = 0;
  float    height      = 0;
  Vec4     camera;
  Vec4     forwardAndGuard;
  };

uint32_t clusterLodDebug(bool hasLevels) {
  if(!hasLevels)
    return 0;
  static const auto envLevels = [] {
    const char* mode = std::getenv("JIVAT_CLUSTER_LOD");
    return mode!=nullptr && std::string_view(mode)=="levels";
    }();
  return uint32_t(benchLodView==LodView::Levels || (benchLodView==LodView::Default && envLevels));
  }

LodPush clusterLodView(bool hasLevels, const SceneGlobals& scene) {
  if(!hasLevels)
    return {};

  static const auto thresholdPx = [] {
    const char* value = std::getenv("JIVAT_CLUSTER_LOD_PX");
    if(value==nullptr || *value=='\0')
      return 1.f;
    char* end = nullptr;
    const float px = std::strtof(value, &end);
    if(end!=value && *end=='\0' && std::isfinite(px) && px>=0.f)
      return px;
    Log::e("Invalid JIVAT_CLUSTER_LOD_PX; using 1 pixel");
    return 1.f;
    }();
  const auto eye = scene.camPos();
  const float farDepth = scene.clipInfo().z;
  const auto& view = scene.view;
  // Convert four float epsilon of projected depth to a conservative view-space band at the far plane.
  const float guard = 4.f * std::numeric_limits<float>::epsilon() * farDepth * farDepth / std::max(scene.znear, 1.f);
  return {benchLodView==LodView::Base ? 0.f : thresholdPx, std::abs(scene.verticalProjection()),
          float(scene.screenRes().y), Vec4(eye.x, eye.y, eye.z, farDepth),
          Vec4(view[0][2], view[1][2], view[2][2], guard)};
  }

}

void ClusterLodRender::setBenchView(std::string_view mode) {
  if(mode=="base")
    benchLodView = LodView::Base;
  else if(mode=="normal")
    benchLodView = LodView::Normal;
  else if(mode=="levels")
    benchLodView = LodView::Levels;
  else
    benchLodView = LodView::Default;
  }

void ClusterLodRender::setBenchOwnMeshMask(bool enabled) {
  ownMeshMask = enabled;
  }

bool ClusterLodRender::benchOwnMeshMask() {
  return ownMeshMask;
  }

// JIVAT_VSM_PAIRS=<n>: another cap of the VSM meshlet-page pairs, for a study (the demand of a scene without the
// cap, an overflow without a forest); the buffers follow it
uint32_t DrawCommands::vsmPairCap() {
  static const uint32_t cap = [] {
    const char* e = std::getenv("JIVAT_VSM_PAIRS");
    const unsigned long v = (e!=nullptr && *e!='\0') ? std::strtoul(e, nullptr, 0) : 0;
    return v==0 ? VsmMaxMeshlets : uint32_t(std::clamp<unsigned long>(v, 1024u, 16u*1024u*1024u));
    }();
  return cap;
  }

static void usesSsbo(StorageBuffer& b, const size_t desiredSz) {
  if(b.byteSize()<desiredSz || b.byteSize()>=2*desiredSz) {
    Resources::recycle(std::move(b));
    b = Resources::device().ssbo(Tempest::Uninitialized, desiredSz);
    }
  }

bool DrawCommands::DrawCmd::isForwardShading() const {
  return Material::isForwardShading(alpha);
  }

bool DrawCommands::DrawCmd::isShadowmapRequired() const {
  return Material::isShadowmapRequired(alpha);
  }

bool DrawCommands::DrawCmd::isSceneInfoRequired() const {
  return Material::isSceneInfoRequired(alpha);
  }

bool DrawCommands::DrawCmd::isTextureInShadowPass() const {
  return Material::isTextureInShadowPass(alpha);
  }

bool DrawCommands::DrawCmd::isBindless() const {
  return bucketId==uint32_t(-1);
  }

bool DrawCommands::DrawCmd::isMeshShader() const {
  if(!Shaders::options().doMeshShading)
    return false;
  if(Material::isTesselated(alpha) && type==DrawCommands::Landscape && Resources::device().properties().tesselationShader)
    return false;
  return true;
  }


DrawCommands::DrawCommands(VisualObjects& owner, DrawBuckets& buckets, DrawClusters& clusters, const SceneGlobals& scene)
    : owner(owner), buckets(buckets), clusters(clusters), scene(scene), vsmSupported(Shaders::isVsmSupported()) {
  for(uint8_t v=0; v<SceneGlobals::V_Count; ++v) {
    views[v].viewport = SceneGlobals::VisCamera(v);
    }

  const uint32_t allVisible = 1u;
  noClusterCut = Resources::device().ssbo(&allVisible, sizeof(allVisible));

  if(vsmSupported) {
    Tempest::DispatchIndirectCommand cmd = {2000,1,1};
    vsmIndirectCmd = Resources::device().ssbo(&cmd, sizeof(cmd));
    }
  // vsmSwrImage = Resources::device().image2d(TextureFormat::R16,  4096, 4096);
  // vsmSwrImage = Resources::device().image2d(TextureFormat::R32U, 4096, 4096);
  }

DrawCommands::~DrawCommands() {
  }

void DrawCommands::bindSunVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene,
                              uint32_t tblSlot, uint32_t atlasSlot) {
  // the forward pass's sun shadow (materials/main.frag sunShadow): VSM when its pages are there, else the cascades
  if(scene.vsmEnabled && scene.vsmPageTbl!=nullptr && !scene.vsmPageTbl->isEmpty() && scene.vsmPageData!=nullptr) {
    cmd.setBinding(tblSlot,   *scene.vsmPageTbl);
    cmd.setBinding(atlasSlot, *scene.vsmPageData);
    } else {
    cmd.setBinding(tblSlot,   Resources::fallbackPageTable());
    cmd.setBinding(atlasSlot, Resources::fallbackBlack());
    }
  }

bool DrawCommands::isViewEnabled(SceneGlobals::VisCamera viewport) const {
  if(viewport==SceneGlobals::V_Vsm && !(vsmSupported && scene.vsmEnabled))
    return false;
  if(viewport==SceneGlobals::V_Shadow0 && scene.shadowMap[0]->size()==Size(1,1))
    return false;
  if(viewport==SceneGlobals::V_Shadow1 && scene.shadowMap[1]->size()==Size(1,1))
    return false;
  return true;
  }

void DrawCommands::setBindings(Tempest::Encoder<CommandBuffer>& cmd, const DrawCmd& cx,
                               SceneGlobals::VisCamera v, const Tempest::StorageBuffer& payload,
                               PassBindState& st, const Tempest::StorageBuffer* vsmPageListOverride) {
  BindTarget target;
  target.bucketId     = cx.bucketId;
  target.type         = cx.type;
  target.alpha        = cx.alpha;
  target.bindless     = cx.isBindless();
  target.texInShadow  = cx.isTextureInShadowPass();
  target.shadowmapReq = cx.isShadowmapRequired();
  target.sceneInfoReq = cx.isSceneInfoRequired();
  target.fogReq       = Material::isFogRequired(cx.alpha);
  setBindingsImpl(cmd, target, v, payload, st, vsmPageListOverride);
  }

void DrawCommands::setBindings(Tempest::Encoder<CommandBuffer>& cmd, const EncodeBatchOpt::BakedDrawEntry& cx,
                               SceneGlobals::VisCamera v, const Tempest::StorageBuffer& payload,
                               PassBindState& st, const Tempest::StorageBuffer* vsmPageListOverride) {
  BindTarget target;
  target.bucketId     = cx.bucketId;
  target.type         = Type(cx.type);
  target.alpha        = Material::AlphaFunc(cx.alpha);
  target.bindless     = cx.isBindless();
  target.texInShadow  = (cx.flags & EncodeBatchOpt::FlagTexInShadow) != 0u;
  target.shadowmapReq = (cx.flags & EncodeBatchOpt::FlagShadowmapReq) != 0u;
  target.sceneInfoReq = (cx.flags & EncodeBatchOpt::FlagSceneInfoReq) != 0u;
  target.fogReq       = EncodeBatchOpt::isFogRequiredAlpha(cx.alpha);
  setBindingsImpl(cmd, target, v, payload, st, vsmPageListOverride);
  }

void DrawCommands::bindWaterfallMaps(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene) {
  if(scene.waterfallFluid!=nullptr && !scene.waterfallFluid->isEmpty())
    cmd.setBinding(L_WaterfallFluid, *scene.waterfallFluid, Sampler::bilinear());
  else
    cmd.setBinding(L_WaterfallFluid, Resources::fallbackTexture(), Sampler::bilinear());
  if(scene.waterfallFoam!=nullptr && !scene.waterfallFoam->isEmpty())
    cmd.setBinding(L_WaterfallFoam, *scene.waterfallFoam, Sampler::bilinear());
  else
    cmd.setBinding(L_WaterfallFoam, Resources::fallbackTexture(), Sampler::bilinear());
  if(scene.envFieldTex!=nullptr && !scene.envFieldTex->isEmpty())
    cmd.setBinding(L_EnvField, *scene.envFieldTex, Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(L_EnvField, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
  }

void DrawCommands::bindRiverMaps(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene) {
  if(scene.riverFlowTex!=nullptr && !scene.riverFlowTex->isEmpty())
    cmd.setBinding(L_RiverFlow, *scene.riverFlowTex, Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(L_RiverFlow, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
  if(scene.riverSimTex!=nullptr && !scene.riverSimTex->isEmpty())
    cmd.setBinding(L_RiverSim, *scene.riverSimTex, Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(L_RiverSim, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
  }

void DrawCommands::bindWaterSurface(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene) {
  cmd.setBinding(L_Scene,      scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(L_Irradiance, *scene.irradianceLut);
  cmd.setBinding(L_Shadow0,    *scene.shadowMap[0], Resources::shadowSampler());
  cmd.setBinding(L_Shadow1,    *scene.shadowMap[1], Resources::shadowSampler());
  bindSunVsm(cmd, scene, L_VsmPageTbl, L_VsmPageAtlas);
  cmd.setBinding(L_SceneClr,   *scene.sceneColor, Sampler::bilinear(ClampMode::MirroredRepeat));
  cmd.setBinding(L_GDepth,     *scene.sceneDepth, Sampler::nearest (ClampMode::MirroredRepeat));
  bindWaterfallMaps(cmd, scene);
  bindRiverMaps(cmd, scene);
  cmd.setBinding(L_FarRiver,   *scene.farRiver);
  cmd.setBinding(L_WaterOptics, scene.waterOptics);
  if(scene.waterSurfaceTex==nullptr)
    return;
  cmd.setBinding(L_WaterSurface,     *scene.waterSurfaceTex, Sampler::nearest());
  cmd.setBinding(L_WaterSurfaceFlow, *scene.waterFlowTex,    Sampler::bilinear(ClampMode::Repeat));
  cmd.setBinding(L_WaterSurfaceFoam, *scene.waterFoamTex,    Sampler::bilinear(ClampMode::Repeat));
  }

void DrawCommands::setBindingsImpl(Tempest::Encoder<CommandBuffer>& cmd, const BindTarget& cx,
                                   SceneGlobals::VisCamera v, const Tempest::StorageBuffer& payload,
                                   PassBindState& st, const Tempest::StorageBuffer* vsmPageListOverride) {
  static const DrawBuckets::BucketPub nullBk;

  const auto  bId        = cx.bucketId;
  const bool  bindless   = cx.bindless;
  const bool  batch      = EncodeBatchOpt::isBatchEnabled();
  const bool  sameBucket = batch && !bindless && (st.boundBucketId == bId);
  const auto& bx         = bindless ? nullBk : buckets.published()[bId];

  if(batch) {
    if(bindless) {
      // Clear !bindless dedup state on bindless transition so returning to !bindless rebinds all bucket slots.
      st.boundBucketId        = uint32_t(-1);
      st.boundDiffuse         = {};
      st.boundSamplerIsShadow = -1;
      } else {
      // Clear bindless flags on !bindless transition (e.g. shadow/VSM Solid skips L_Diffuse/L_Sampler).
      st.bindlessGeoBound  = false;
      st.bindlessTexBound  = false;
      st.bindlessMapsBound = false;
      }
    }

  if(!st.commonBound) {
    cmd.setBinding(L_Scene,    scene.uboGlobal[v]);
    cmd.setBinding(L_Payload,  payload);
    cmd.setBinding(L_Instance, owner.instanceSsbo());
    cmd.setBinding(L_Bucket,   buckets.ssbo());
    cmd.setBinding(L_ClusterPagePool, ClusterPagePool::inst().poolSsbo());
    if(v==SceneGlobals::V_Main)
      cmd.setBinding(L_InstancePrev, owner.instanceSsboPrev()); // read by the G-buffer variants of objects only
    if(v==SceneGlobals::V_Vsm) {
      cmd.setBinding(L_CmdOffsets, views[v].indirectCmd);
      cmd.setBinding(L_VsmPages,   vsmPageListOverride ? *vsmPageListOverride : *scene.vsmPageList);
      cmd.setBinding(L_Lights,     *scene.lights);
      cmd.setBinding(L_GDepth,     ClusterPagePool::inst().shootDataSsbo()); // Main depth slot is free in VSM.
      }
    st.commonBound = true;
    }

  if(bindless) {
    if(!st.bindlessGeoBound) {
      cmd.setBinding(L_Ibo, buckets.ibo());
      cmd.setBinding(L_Vbo, buckets.vbo());
      st.bindlessGeoBound = true;
      }
    }
  else {
    // the published handles cover the static mesh, its bough page and the anim mesh alike
    if(!sameBucket) {
      cmd.setBinding(L_Ibo, bx.iboBuffer());
      cmd.setBinding(L_Vbo, bx.vboBuffer());
      }
    st.bindlessGeoBound = false;
    }

  if(v==SceneGlobals::V_Main || cx.texInShadow) {
    if(bindless) {
      if(!st.bindlessTexBound) {
        cmd.setBinding(L_Diffuse, buckets.textures());
        cmd.setBinding(L_Sampler, SceneGlobals::isShadowView(v) ? Sampler::trillinear() : Sampler::anisotrophy());
        st.bindlessTexBound = true;
        }
      }
    else {
      const Tempest::Texture2d* resolvedTexPtr = &bx.tex;
      if(bx.frameAni) {
        uint64_t timeShift = 0;
        auto     frame     = size_t((timeShift+scene.tickCount)/bx.texAniFPSInv);
        resolvedTexPtr     = &bx.frames[frame%bx.frames.size()];
        }
      const Tempest::Texture2d& resolvedTex = *resolvedTexPtr;
      if(!batch || resolvedTex.isEmpty() || !st.boundDiffuse.sharesImpl(resolvedTex)) {
        cmd.setBinding(L_Diffuse, resolvedTex);
        if(batch)
          st.boundDiffuse = resolvedTex.isEmpty() ? Tempest::Texture2d{} : resolvedTex.shared();
        }
      const int8_t samplerIsShadow = SceneGlobals::isShadowView(v) ? int8_t(1) : int8_t(0);
      if(!batch || st.boundSamplerIsShadow != samplerIsShadow) {
        cmd.setBinding(L_Sampler, samplerIsShadow ? Sampler::trillinear() : Sampler::anisotrophy());
        if(batch)
          st.boundSamplerIsShadow = samplerIsShadow;
        }
      st.bindlessTexBound = false;
      }
    }

  const bool waterPass = (cx.alpha==Material::Water || cx.alpha==Material::Waterfall);
  if(Shaders::options().doMaterialMaps && v==SceneGlobals::V_Main &&
     (cx.alpha==Material::Solid || cx.alpha==Material::AlphaTest || waterPass)) {
    if(bindless) {
      if(!st.bindlessMapsBound) {
        cmd.setBinding(L_Normal, buckets.normals());
        cmd.setBinding(L_Orm, buckets.orm());
        st.bindlessMapsBound = true;
        }
      if(cx.alpha==Material::Waterfall) {
        cmd.setBinding(L_WaterVat, buckets.waterVats());
        st.riverBound = false; // shares slot 23 (L_RiverFlow)
        }
      if(cx.type==Landscape && !waterPass && !st.landscapeBound) {
        cmd.setBinding(L_GrassBorder, scene.grassBorder!=nullptr ? *scene.grassBorder : scene.grassBorderNone);
        cmd.setBinding(L_LandscapeSeam, scene.landscapeSeams!=nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
        st.landscapeBound = true;
        st.waterfallBound = false; // shares slot 26 (L_EnvField)
        st.treePoseBound  = false; // shares slot 27 (L_TreePoses)
        }
      } else {
      if(!sameBucket) {
        cmd.setBinding(L_Normal, !bx.normal.isEmpty() ? bx.normal : Resources::fallbackTexture());
        cmd.setBinding(L_Orm, !bx.orm.isEmpty() ? bx.orm : Resources::fallbackTexture());
        if(cx.alpha==Material::Waterfall) {
          cmd.setBinding(L_WaterVat, !bx.waterVat.isEmpty() ? bx.waterVat : Resources::fallbackTexture());
          st.riverBound = false; // shares slot 23 (L_RiverFlow)
          }
        if(!waterPass) {
          const bool  on = bx.fringeOn;
          cmd.setBinding(L_FringeMain,   on ? bx.frAlbedo : Resources::fallbackTexture());
          cmd.setBinding(L_FringeNormal, on ? bx.frNormal : Resources::fallbackTexture());
          cmd.setBinding(L_FringeOrm,    on ? bx.frOrm    : Resources::fallbackTexture());
          st.riverBound        = false; // shares slots 23/24
          }
        }
      st.bindlessMapsBound = false;
      }
    }
  else if(v==SceneGlobals::V_Main && bindless && cx.type==Landscape &&
          (cx.alpha==Material::Solid || cx.alpha==Material::AlphaTest) && !st.landscapeBound) {
    cmd.setBinding(L_LandscapeSeam, scene.landscapeSeams!=nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
    st.landscapeBound = true;
    st.treePoseBound  = false; // shares slot 27 (L_TreePoses)
    }

  if(v==SceneGlobals::V_Main && waterPass)
    cmd.setBinding(L_WaterParams, buckets.waterParams());
  if(v==SceneGlobals::V_Main && cx.alpha==Material::Water && cx.type==Landscape) {
    cmd.setBinding(L_LandscapeSeam,scene.plungeWaves ? *scene.plungeWaves : scene.landscapeSeamsNone);
    st.landscapeBound=false;
    st.treePoseBound=false;
    }

  if(v==SceneGlobals::V_Main &&
     (cx.alpha==Material::Transparent || cx.alpha==Material::Water || cx.alpha==Material::Waterfall))
    cmd.setBinding(L_Irradiance, *scene.irradianceLut);

  if(v==SceneGlobals::V_Main && cx.shadowmapReq && !st.shadowBound) {
    cmd.setBinding(L_Shadow0, *scene.shadowMap[0], Resources::shadowSampler());
    cmd.setBinding(L_Shadow1, *scene.shadowMap[1], Resources::shadowSampler());
    bindSunVsm(cmd, scene, L_VsmPageTbl, L_VsmPageAtlas);
    st.shadowBound = true;
    }

  if(cx.type==Morph && bindless) {
    if(!st.bindlessMorphBound) {
      cmd.setBinding(L_MorphId,  buckets.morphId());
      cmd.setBinding(L_Morph,    buckets.morph());
      st.bindlessMorphBound = true;
      st.treePoseBound      = false; // shares slots 10/11
      }
    }
  else if(cx.type==Morph && !bx.morphId.isEmpty()) {
    if(!sameBucket) {
      cmd.setBinding(L_MorphId,  bx.morphId);
      cmd.setBinding(L_Morph,    bx.morph);
      }
    st.bindlessMorphBound = false;
    st.treePoseBound      = false; // shares slots 10/11
    }
  else if((cx.type==Static || cx.type==Movable) && !st.treePoseBound) {
    auto& pool = ClusterPagePool::inst();
    cmd.setBinding(L_TreePoseInstMap, pool.treePoseInstMapSsbo());
    cmd.setBinding(L_TreePoseMeta,    pool.treePoseMetaSsbo());
    cmd.setBinding(L_TreePoses,       pool.treePosesSsbo());
    st.treePoseBound      = true;
    st.bindlessMorphBound = false; // shares slots 10/11
    st.landscapeBound     = false; // shares slot 27
    }

  if(v==SceneGlobals::V_Main && (cx.sceneInfoReq || cx.alpha==Material::Transparent) && !st.sceneInfoBound) {
    cmd.setBinding(L_SceneClr, *scene.sceneColor, Sampler::bilinear(ClampMode::MirroredRepeat));
    cmd.setBinding(L_GDepth,   *scene.sceneDepth, Sampler::nearest (ClampMode::MirroredRepeat));
    st.sceneInfoBound = true;
    }

  if(v==SceneGlobals::V_Main &&
     (cx.alpha==Material::Water || (cx.alpha==Material::Transparent && cx.type!=DrawCommands::Pfx)) && !st.waterfallBound) {
    bindWaterfallMaps(cmd, scene);
    st.waterfallBound = true;
    st.plantBound     = false; // shares slots 28 and 29
    st.landscapeBound = false; // shares slot 26 (L_GrassBorder)
    }

  if((cx.alpha==Material::Solid || cx.alpha==Material::AlphaTest) &&
     (cx.type==Landscape || cx.type==Static || cx.type==Movable) && !st.plantBound) {
    const bool on = scene.waterSurfaceTex!=nullptr && scene.waterFlowTex!=nullptr;
    if(on) {
      cmd.setBinding(L_PlantSurface, *scene.waterSurfaceTex, Sampler::nearest());
      cmd.setBinding(L_PlantFlow,    *scene.waterFlowTex,    Sampler::nearest());
      } else {
      cmd.setBinding(L_PlantSurface, Resources::fallbackBlack(), Sampler::nearest());
      cmd.setBinding(L_PlantFlow,    Resources::fallbackBlack(), Sampler::nearest());
      }
    st.plantBound     = true;
    st.waterfallBound = false; // shares slots 28 and 29
    }

  if(v==SceneGlobals::V_Main && cx.alpha==Material::Water && !st.riverBound) {
    bindRiverMaps(cmd, scene);
    st.riverBound = true;
    }

  if(v==SceneGlobals::V_Main && cx.type==Landscape && cx.alpha==Material::Water && !st.surfaceBound) {
    if(scene.waterSurfaceTex!=nullptr)
      cmd.setBinding(L_WaterSurface, *scene.waterSurfaceTex, Sampler::nearest());
    else
      cmd.setBinding(L_WaterSurface, Resources::fallbackBlack(), Sampler::nearest());
    cmd.setBinding(L_FarRiver, *scene.farRiver);
    cmd.setBinding(L_WaterOptics, scene.waterOptics);
    st.surfaceBound = true;
    st.fogBound     = false; // shares slots 17 and 22
    }

  if(v==SceneGlobals::V_Main && cx.fogReq && !st.fogBound) {
    cmd.setBinding(L_FogLut,   *scene.fogLut,   Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(L_FogLutMs, *scene.fogLutMs, Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(L_FogOcc,   *scene.fogOcclusion);
    st.fogBound     = true;
    st.surfaceBound = false;
    }

  if(batch && !bindless)
    st.boundBucketId = bId;
  }

namespace {

bool isSkinnedVisMaterial(const Material& m) {
  return m.alpha == Material::Solid && !m.isGhost && !m.hasFrameAnimation() &&
         !m.hair && !m.strand && !m.eye &&
         !m.hasWrinkle() && !m.hasDetailNormal() &&
         m.antitile == Material::Antitile::Off && !m.hasProjection() &&
         !m.parallax.enabled() && !m.displacement.enabled() &&
         !m.foliage.on && m.twoSided == Material::TwoSided::Off &&
         m.emissive <= 0.f && m.emberAuto == 0u && !m.window.on &&
         m.aquaticFlora == 0u &&
         m.waterfallKind == Waterfalls::Kind::None;
  }

} // namespace

uint16_t DrawCommands::commandId(const Material& m, Type type, uint32_t bucketId, bool shadowOnly) {
  const bool bindlessSys = Shaders::options().doBindless;
  const bool bindless    = bindlessSys && (!m.hasFrameAnimation() || type==Landscape);
  const bool skinVis     = bindless && !shadowOnly && type==Animated && isSkinnedVisMaterial(m);

  auto bough = Shaders::Bough::None;
  if(!shadowOnly && type==Static && !m.isGhost && (m.alpha==Material::Solid || m.alpha==Material::AlphaTest)) {
    const auto* mesh = buckets[bucketId].staticMesh;
    if(mesh!=nullptr && mesh->treeBough && mesh->impostor.px>0.f)
      bough = Shaders::Bough::Joint;
    }
  auto pMain    = shadowOnly ? nullptr : Shaders::inst().materialPipeline(m, type, Shaders::T_Main, bindless, bough);
  // the hierarchy mesh's shadows mask the sides of its level bands (graphics/treelevelband.h)
  auto pShadow  = Shaders::inst().materialPipeline(m, type, Shaders::T_Shadow, bindless, bough);
  auto pVsm     = Shaders::inst().materialPipeline(m, type, Shaders::T_Vsm,    bindless, bough);
  auto pHiZ     = shadowOnly ? nullptr : Shaders::inst().materialPipeline(m, type, Shaders::T_Depth, bindless);
  if(pMain==nullptr && pShadow==nullptr && pVsm==nullptr && pHiZ==nullptr)
    return uint16_t(-1);

  for(size_t i=0; i<cmd.size(); ++i) {
    if(cmd[i].pMain!=pMain || cmd[i].pShadow!=pShadow || cmd[i].pVsm!=pVsm || cmd[i].pHiZ!=pHiZ)
      continue;
    if(cmd[i].skinVisEligible!=skinVis)
      continue;
    if(!bindless && cmd[i].bucketId!=bucketId)
      continue;
    return uint16_t(i);
    }

  auto ret = uint16_t(cmd.size());

  DrawCmd cx;
  cx.pMain       = pMain;
  cx.pShadow     = pShadow;
  cx.pVsm        = pVsm;
  cx.pHiZ        = pHiZ;
  if(pMain!=nullptr && (m.alpha==Material::Solid || m.alpha==Material::AlphaTest) && treeHistoryEnabled()) {
    cx.pHistoryGBuffer = Shaders::inst().materialPipeline(m, type, Shaders::T_HistoryGBuffer, bindless, bough);
    cx.pHistoryDepth   = Shaders::inst().materialPipeline(m, type, Shaders::T_HistoryDepth, bindless, bough);
    cx.pHistoryVerify  = Shaders::inst().materialPipeline(m, type, Shaders::T_HistoryDepthVerify, bindless, bough);
    }
  const uint8_t effAlpha = EncodeBatchOpt::effAlpha(uint8_t(m.alpha), m.isGhost);
  const uint8_t normType = EncodeBatchOpt::normalizeDrawType(uint8_t(type));
  const bool    trivial  = (!m.hasUvAnimation() && effAlpha == EncodeBatchOpt::AlphaSolid &&
                            normType == EncodeBatchOpt::DrawTypeLandscape);
  const bool    twoSided = (m.twoSided != Material::TwoSided::Off &&
                            (normType == EncodeBatchOpt::DrawTypeMovable ||
                             normType == EncodeBatchOpt::DrawTypeAnimated));
  const bool    waterfallDepth = (!shadowOnly && effAlpha == EncodeBatchOpt::AlphaTransparent &&
                                  m.isWaterfallBody());
  const bool    ownWater = (effAlpha == EncodeBatchOpt::AlphaWater && m.water.on &&
                            normType == EncodeBatchOpt::DrawTypeLandscape);

  cx.bucketId        = bindless ? 0xFFFFFFFF : bucketId;
  cx.pipeSortKey     = EncodeBatchOpt::pipeSortKey(effAlpha, bindless, normType, uint8_t(bough),
                                                   twoSided, trivial, waterfallDepth || ownWater);
  cx.skinVisEligible = skinVis;
  cx.type            = type;
  cx.alpha           = m.alpha;
  cmd.push_back(std::move(cx));
  cmdDurtyBit = true;
  return ret;
  }

// Re-creating a sector adds thousands of entries. Reuse headroom across
// adjacent swaps rather than retiring a full GPU buffer every frame.
size_t DrawCommands::visibilityBytes() const {
  // Size the backing store for queued restores too. Command capacities
  // and dispatch counts still describe only the published instances.
  const size_t bytes = (cur->maxPayload + cur->pendingPayload) * sizeof(uint32_t)*4;
  if(!streamingPayload || bytes < (4u<<20u))
    return bytes;
  // A small streaming set still needs headroom across sector swaps.
  // Keep the larger step for workloads that already exceed 16 MiB.
  if(bytes <= (16u<<20u))
    return 16u<<20u;
  constexpr size_t step = 32u<<20u;
  return (bytes+step-1u) & ~(step-1u);
  }

void DrawCommands::addClusters(uint16_t cmdId, uint32_t meshletCount) {
  cmdDurtyBit = true;
  cmd[cmdId].maxPayload += meshletCount;
  }

void DrawCommands::commit(Encoder<CommandBuffer>& enc) {
  boughs = liveBoughs.get();
  if(boughs)
    boughs->commit();
  const auto* probe = BenchProbe::get();
  pubOrdered = probe!=nullptr && probe->orderedVisibility();
  if(pubOrdered)
    prepareOrderedClusters();
  bool cmdChg = false;
  for(auto& v:views) {
    if(isViewEnabled(v.viewport)) {
      cmdChg |= (v.indirectCmd.byteSize() != sizeof(IndirectCmd)*cmd.size());
      } else {
      Resources::recycle(std::move(v.indirectCmd));
      Resources::recycle(std::move(v.visClusters));
      Resources::recycle(std::move(v.vsmClusters));
      }
    }

  if(!cmdDurtyBit && !cmdChg) {
    publish();
    return;
    }
  pubDirty |= cmdDurtyBit || cmdChg;
  cmdDurtyBit = false;
  history.dirty = true;

  ord.resize(cmd.size());
  for(size_t i=0; i<cmd.size(); ++i)
    ord[i] = &cmd[i];
  std::sort(ord.begin(), ord.end(), [](const DrawCmd* l, const DrawCmd* r){
    return l->alpha < r->alpha;
    });

  size_t totalPayload = 0;
  bool   layChg       = false;
  for(auto& i:cmd) {
    layChg |= (i.firstPayload != uint32_t(totalPayload));
    i.firstPayload = uint32_t(totalPayload);
    totalPayload  += i.maxPayload;
    }

  totalPayload = (totalPayload + 0xFF) & ~size_t(0xFF);
  this->maxPayload = totalPayload;
  pubDirty |= layChg;

  auto& device = Resources::device();
  if(!cmd.empty()) {
    std::vector<uint32_t> caps(cmd.size());
    for(size_t i=0; i<cmd.size(); ++i)
      caps[i] = cmd[i].maxPayload;
    Resources::recycle(std::move(cmdCapsGpu));
    cmdCapsGpu = device.ssbo(caps.data(), caps.size()*sizeof(uint32_t));
    }

  if(!cmdChg && !layChg) {
    publish();
    return;
    }

  std::vector<IndirectCmd> cx(cmd.size());
  for(size_t i=0; i<cmd.size(); ++i) {
    auto mesh = cmd[i].isMeshShader();

    cx[i].vertexCount   = PackedMesh::MaxInd;
    cx[i].writeOffset   = cmd[i].firstPayload;
    cx[i].firstVertex   = mesh ? 1 : 0;
    cx[i].firstInstance = mesh ? 1 : 0;
    }

  Tempest::StorageBuffer staging;
  const bool batchStaging = GlobalsOpt::isBatchEnabled();
  for(auto& v:views) {
    if(!isViewEnabled(v.viewport))
      continue;
    if(v.indirectCmd.byteSize() != sizeof(IndirectCmd)*cmd.size()) {
      Resources::recycle(std::move(v.indirectCmd));
      v.indirectCmd = device.ssbo(Uninitialized,sizeof(IndirectCmd)*cx.size());
      v.indirectCmd.updateAsync(cx.data(),0,sizeof(IndirectCmd)*cx.size());
      }
    else if(layChg) {
      if(batchStaging) {
        if(staging.isEmpty())
          staging = device.ssbo(BufferHeap::Upload, cx.data(), sizeof(IndirectCmd)*cx.size());

        enc.setBinding(0, v.indirectCmd);
        enc.setBinding(1, staging);
        enc.setPipeline(Shaders::inst().copyBuf);
        enc.dispatchThreads(staging.byteSize()/sizeof(uint32_t));
        } else {
        auto viewStaging = device.ssbo(BufferHeap::Upload, cx.data(), sizeof(IndirectCmd)*cx.size());

        enc.setBinding(0, v.indirectCmd);
        enc.setBinding(1, viewStaging);
        enc.setPipeline(Shaders::inst().copyBuf);
        enc.dispatchThreads(viewStaging.byteSize()/sizeof(uint32_t));

        Resources::recycle(std::move(viewStaging));
        }
      }
    }
  if(!staging.isEmpty())
    Resources::recycle(std::move(staging));
  publish();
  }

void DrawCommands::publish() {
  const size_t cc           = clusters.size();
  const bool   batchEnabled = EncodeBatchOpt::isBatchEnabled();
  const bool   histEnabled  = treeHistoryEnabled();
  if(pub!=nullptr && !pubDirty && pub->clusterCount==cc && pub->hasLevels==clusters.hasLevels() &&
     pub->pendingPayload==pendingPayload &&
     (!batchEnabled || (pub->batchBuilt && pub->treeHistory==histEnabled))) {
    cur = pub.get();
    return;
    }
  auto p = std::make_shared<Pub>();
  p->cmd = cmd;
  p->ord.resize(ord.size());
  if(cmd.empty())
    p->ord.clear();
  for(size_t i=0; i<p->ord.size(); ++i)
    p->ord[i] = &p->cmd[size_t(ord[i]-cmd.data())];
  p->maxPayload   = maxPayload;
  p->pendingPayload = pendingPayload;
  p->clusterCount = cc;
  p->hasLevels    = clusters.hasLevels();

  if(batchEnabled) {
    std::vector<EncodeBatchOpt::BakedDrawInput> inputs;
    inputs.reserve(cmd.size());
    for(size_t i=0; i<cmd.size(); ++i) {
      const auto& cx = cmd[i];
      if(cx.maxPayload==0)
        continue;
      EncodeBatchOpt::BakedDrawInput in;
      in.pMain           = reinterpret_cast<uintptr_t>(cx.pMain);
      in.pShadow         = reinterpret_cast<uintptr_t>(cx.pShadow);
      in.pVsm            = reinterpret_cast<uintptr_t>(cx.pVsm);
      in.pHiZ            = reinterpret_cast<uintptr_t>(cx.pHiZ);
      in.pHistoryGBuffer = reinterpret_cast<uintptr_t>(cx.pHistoryGBuffer);
      in.pHistoryDepth   = reinterpret_cast<uintptr_t>(cx.pHistoryDepth);
      in.pHistoryVerify  = reinterpret_cast<uintptr_t>(cx.pHistoryVerify);
      in.cmdId           = uint32_t(i);
      in.firstPayload    = cx.firstPayload;
      in.maxPayload      = cx.maxPayload;
      in.bucketId        = cx.bucketId;
      in.pipeSortKey     = cx.pipeSortKey;
      in.type            = uint8_t(cx.type);
      in.alpha           = uint8_t(cx.alpha);
      uint8_t flags      = 0u;
      if(cx.isBindless())
        flags |= EncodeBatchOpt::FlagBindless;
      if(cx.isMeshShader())
        flags |= EncodeBatchOpt::FlagMeshShader;
      if(cx.isForwardShading())
        flags |= EncodeBatchOpt::FlagForwardShading;
      if(cx.isShadowmapRequired())
        flags |= EncodeBatchOpt::FlagShadowmapReq;
      if(cx.isSceneInfoRequired())
        flags |= EncodeBatchOpt::FlagSceneInfoReq;
      if(cx.isTextureInShadowPass())
        flags |= EncodeBatchOpt::FlagTexInShadow;
      if(cx.skinVisEligible)
        flags |= EncodeBatchOpt::FlagSkinVisEligible;
      in.flags = flags;
      inputs.push_back(in);
      }
    p->baked = EncodeBatchOpt::buildBakedDrawTable(inputs, histEnabled);
    uint32_t solidCount = 0u;
    while(solidCount < uint32_t(p->baked.shadowDraws.size()) &&
          p->baked.shadowDraws[solidCount].alpha == EncodeBatchOpt::AlphaSolid) {
      ++solidCount;
      }
    p->shadowSlices[0] = {0u, solidCount};
    p->shadowSlices[1] = {solidCount, uint32_t(p->baked.shadowDraws.size()) - solidCount};
    p->batchBuilt      = true;
    p->treeHistory     = histEnabled;
    }

  pub      = std::move(p);
  cur      = pub.get();
  pubDirty = false;
  }

void DrawCommands::selectClusterLodCut(Encoder<CommandBuffer>& cmd) {
  if(!cur->hasLevels || cur->clusterCount==0)
    return;
  usesSsbo(clusterCut, cur->clusterCount*sizeof(uint32_t));
  const LodPush lod = clusterLodView(true, scene);
  struct CutPush {
    uint32_t clusterCount;
    float    lodPx, lodProjection, lodHeight;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    } cut = {uint32_t(cur->clusterCount), lod.thresholdPx, lod.projection, lod.height,
             lod.camera, lod.forwardAndGuard};
  static_assert(sizeof(CutPush)==48);
  cmd.setBinding(0, clusters.ssbo());
  cmd.setBinding(1, owner.instanceSsbo());
  cmd.setBinding(2, clusters.levelIndicesSsbo());
  cmd.setBinding(3, clusters.levelsSsbo());
  cmd.setBinding(4, clusterCut);
  cmd.setPushData(cut);
  cmd.setPipeline(Shaders::inst().clusterLodCut);
  cmd.dispatchThreads(cur->clusterCount);
  }

const StorageBuffer& DrawCommands::activeClusterCut() const {
  return (cur->hasLevels && cur->clusterCount>0 && !clusterCut.isEmpty()) ? clusterCut : noClusterCut;
  }

void DrawCommands::visibilityPass(Encoder<CommandBuffer>& cmd, int pass, bool useHistory, bool visBufferActive,
                                  bool skipVisEligible) {
  static bool freeze = false;
  if(freeze)
    return;

  cmd.setFramebuffer({});
  if(pass==0) {
    for(auto& v:views) {
      if(cur->cmd.empty())
        continue;
      if(!isViewEnabled(v.viewport))
        continue;
      const uint32_t isMeshShader = (Shaders::options().doMeshShading ? 1 : 0);
      cmd.setBinding(T_Indirect, v.indirectCmd);
      cmd.setPushData(&isMeshShader, sizeof(isMeshShader));
      cmd.setPipeline(Shaders::inst().clusterInit);
      cmd.dispatchThreads(cur->cmd.size());
      }
    selectClusterLodCut(cmd);
    }

  for(uint8_t v=0; v<SceneGlobals::V_Count; ++v) {
    const auto viewport = SceneGlobals::VisCamera(v);
    if(viewport==SceneGlobals::V_HiZ && pass!=0)
      continue;
    if(viewport!=SceneGlobals::V_HiZ && pass==0)
      continue;
    if(viewport==SceneGlobals::V_Vsm)
      continue;
    if(!isViewEnabled(viewport))
      continue;

    auto& view = views[viewport];

    const size_t visClustersSz = visibilityBytes();
    usesSsbo(view.visClusters, visClustersSz);

    struct Push {
      uint32_t firstMeshlet, meshletCount;
      float znear;
      uint32_t ownMeshMask;
      uint32_t lodDebug;
      } push = {};
    static_assert(sizeof(Push)==20);
    push.firstMeshlet = 0;
    push.meshletCount = uint32_t(cur->clusterCount);
    push.znear        = scene.znear;
    push.ownMeshMask  = uint32_t(scene.isLandscapeMask() && ownMeshMask);
    push.lodDebug     = clusterLodDebug(cur->hasLevels);

    // bench `deterministic on`: one invocation appends the visible clusters in their published canonical order,
    // so the instance order of a draw (who wins equal depth, the order of blending) depends neither on how GPU threads
    // race for atomicAdd nor on the order the streaming threads published chunks and vobs in
    const bool ordered = pubOrdered;
    if(ordered)
      push.meshletCount = uint32_t(orderIds.size());
    const auto* pso = ordered ? &Shaders::inst().visibilityPassShOrd : &Shaders::inst().visibilityPassSh;
    if(viewport==SceneGlobals::V_Main) {
      pso = ordered ? &Shaders::inst().visibilityPassHiZOrd : &Shaders::inst().visibilityPassHiZ;
      cmd.setBinding(10, buckets.treeHiZBounds());
      if(scene.isTreeOcclusionProbe()) {
        pso = ordered ? &Shaders::inst().visibilityPassHiZProbeOrd : &Shaders::inst().visibilityPassHiZProbe;
        const std::vector<uint32_t> empty(cur->clusterCount);
        treeOcclusionDecisions = Resources::device().ssbo(Tempest::BufferHeap::Readback, empty);
        cmd.setBinding(11, treeOcclusionDecisions);
        } else if(useHistory) {
        pso = ordered ? &Shaders::inst().visibilityPassHistoryOrd : &Shaders::inst().visibilityPassHistory;
        cmd.setBinding(11, history.status);
        cmd.setBinding(12, history.commands);
        cmd.setBinding(15, clusters.historySsbo());
        }
      } else if(viewport==SceneGlobals::V_HiZ) {
      pso = ordered ? &Shaders::inst().visibilityPassHiZCrOrd : &Shaders::inst().visibilityPassHiZCr;
      } else {
      cmd.setBinding(10, clusters.shadowIndicesSsbo());
      cmd.setBinding(11, clusters.shadowsSsbo());
      }

    cmd.setBinding(T_Scene,    scene.uboGlobal[viewport]);
    cmd.setBinding(T_Payload,  view.visClusters);
    cmd.setBinding(T_Instance, owner.instanceSsbo());
    cmd.setBinding(T_Bucket,   buckets.ssbo());
    cmd.setBinding(T_Indirect, view.indirectCmd);
    cmd.setBinding(T_Clusters, clusters.ssbo());
    cmd.setBinding(T_HiZ,      *scene.hiZ);
    cmd.setBinding(8,          activeClusterCut());
    if(ordered)
      cmd.setBinding(T_Order,  orderSsbo);
    if(boughs && viewport==SceneGlobals::V_Main) {
      boughExpanded = false;
      boughHistoryToken = 0;
      }
    const bool boughCull = boughs && boughs->ready() && ((hiddenTypes >> Static) & 1u)==0u &&
                          (viewport==SceneGlobals::V_Main || viewport==SceneGlobals::V_HiZ);
    if(!boughCull) {
      cmd.setPushData(push);
      cmd.setPipeline(*pso);
      cmd.dispatchThreads(ordered ? 1 : push.meshletCount);
      } else {
      struct BoughPush {
        Push     lod;
        uint32_t token;
        } boughPush = {push, 0u};
      static_assert(offsetof(BoughPush,token)==20 && sizeof(BoughPush)==24);
      pso = &boughs->cull(cmd, viewport==SceneGlobals::V_HiZ, scene.isTreeOcclusionProbe(), useHistory, ordered, boughPush.token);
      cmd.setPushData(&boughPush, offsetof(BoughPush,token)+sizeof(boughPush.token));
      cmd.setPipeline(*pso);
      cmd.dispatchThreads(ordered ? 1 : push.meshletCount);
      if(boughPush.token!=0u) {
        if(useHistory) {
          boughHistoryToken = boughPush.token;
          } else {
          boughs->expand(cmd,boughPush.token,false);
          boughExpanded = true;
          }
        }
      }

    if((viewport==SceneGlobals::V_HiZ || viewport==SceneGlobals::V_Main ||
        viewport==SceneGlobals::V_Shadow0 || viewport==SceneGlobals::V_Shadow1) &&
       !cmdCapsGpu.isEmpty() && ClusterPagePool::inst().hasActiveInstances(&owner)) {
      const LodPush lod = clusterLodView(true, scene);
      const uint32_t pagedDebug = viewport==SceneGlobals::V_Main
                                      ? (clusterLodDebug(true) | (useHistory ? 2u : 0u))
                                      : 0u;
      const bool routeVis = visBufferActive && viewport==SceneGlobals::V_Main && !skipVisEligible;
      const bool skipVis  = skipVisEligible && (viewport==SceneGlobals::V_HiZ || viewport==SceneGlobals::V_Main);
      ClusterPagePool::inst().cullView(&owner, cmd, scene, viewport, view.visClusters, view.indirectCmd,
                                       cmdCapsGpu, owner.instanceSsbo(), buckets.ssbo(),
                                       viewport==SceneGlobals::V_Main ? scene.hiZ : nullptr,
                                       viewport==SceneGlobals::V_Main,
                                       viewport==SceneGlobals::V_Main,
                                       lod.thresholdPx, lod.projection, lod.height,
                                       lod.camera, lod.forwardAndGuard, pagedDebug, ordered,
                                       routeVis,
                                       (routeVis && VisBuffer::swRasterEnabled())
                                           ? VisBuffer::effectiveSwThresholdPx() : 0.f,
                                       skipVis, false, nullptr, hiddenTypes);
      }
    }
  }

void DrawCommands::cullVisBufferPass1(Encoder<CommandBuffer>& cmd, const Texture2d* prevHiZ) {
  if(!isViewEnabled(SceneGlobals::V_Main) || cmdCapsGpu.isEmpty() ||
     !ClusterPagePool::inst().hasVisBufferInstances(&owner, hiddenTypes))
    return;
  auto& view = views[SceneGlobals::V_Main];
  usesSsbo(view.visClusters, visibilityBytes());
  const LodPush lod = clusterLodView(true, scene);
  const bool ordered = pubOrdered;
  ClusterPagePool::inst().cullView(&owner, cmd, scene, SceneGlobals::V_Main, view.visClusters, view.indirectCmd,
                                   cmdCapsGpu, owner.instanceSsbo(), buckets.ssbo(),
                                   scene.hiZ, true, true,
                                   lod.thresholdPx, lod.projection, lod.height,
                                   lod.camera, lod.forwardAndGuard, clusterLodDebug(true), ordered,
                                   true, VisBuffer::effectiveSwThresholdPx(),
                                   false, true, prevHiZ, hiddenTypes);
  }

void DrawCommands::cullVisBufferPass2(Encoder<CommandBuffer>& cmd, const Texture2d* hiZ) {
  if(!isViewEnabled(SceneGlobals::V_Main) || cmdCapsGpu.isEmpty() || scene.hiZ==nullptr)
    return;
  auto& view = views[SceneGlobals::V_Main];
  usesSsbo(view.visClusters, visibilityBytes());
  ClusterPagePool::inst().retestVisDisoccluded(cmd, scene, view.visClusters, view.indirectCmd, cmdCapsGpu,
                                               owner.instanceSsbo(), buckets.ssbo(),
                                               hiZ!=nullptr ? *hiZ : *scene.hiZ, VisBuffer::effectiveSwThresholdPx());
  }

void DrawCommands::writeTreeOcclusionDecisions(std::ostream& out) {
  auto& device = Resources::device();
  std::vector<uint32_t> flags(cur->clusterCount);
  device.readBytes(treeOcclusionDecisions, flags.data(), flags.size()*sizeof(uint32_t));
  treeOcclusionDecisions = {};

  // Count real primitives of the rejected meshlets from the same packed indices as main.vert.
  std::unordered_map<const StorageBuffer*, std::vector<uint32_t>> indices;
  for(size_t i=0; i<flags.size(); ++i) {
    const auto& cluster = clusters[i];
    uint32_t triangles = 0;
    if((flags[i] & 3u)==1u) { // legacy passes and precise rejects
      const auto& bucket = buckets[cluster.bucketId];
      const auto& ibo = bucket.staticMesh!=nullptr ? bucket.staticMesh->ibo8Buffer() : bucket.animMesh->ibo8;
      auto [at, firstUse] = indices.try_emplace(&ibo);
      auto& words = at->second;
      if(firstUse) {
        words.resize(ibo.byteSize()/sizeof(uint32_t));
        device.readBytes(ibo, words.data(), ibo.byteSize());
        }
      for(size_t m=0; m<cluster.meshletCount; ++m) {
        const uint32_t bits = words.at((cluster.firstMeshlet+m+1)*PackedMesh::MaxPrim-1);
        triangles += (bits & 0xffu)==((bits>>8u) & 0xffu) ? (bits>>16u) & 0xffu : PackedMesh::MaxPrim;
        }
      }
    const uint32_t row[] = {flags[i], cluster.meshletCount, triangles};
    out.write(reinterpret_cast<const char*>(row), sizeof(row));
    }
  }

void DrawCommands::visibilityStats(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  // the counters of the main view's culling for the frame profile (visibility_stats.comp): what this frame slot wrote
  // last time - its fence has been waited for, the buffer is host-visible - then this frame's. Without the profile
  // nothing runs
  if(!FrameProfile::enabled())
    return;
  if(boughs && boughHistoryToken==0)
    boughs->readStats(cmd, fId, boughExpanded);
  if(statsWritten[fId]) {
    uint32_t v[4] = {};
    Resources::device().readBytes(statsRead[fId], v, sizeof(v));
    FrameProfile::add(FrameProfile::Amount::MainClusters,       v[0]);
    FrameProfile::add(FrameProfile::Amount::MainMeshlets,       v[1]);
    FrameProfile::add(FrameProfile::Amount::MainCanopyClusters, v[2]);
    FrameProfile::add(FrameProfile::Amount::MainCanopyMeshlets, v[3]);
    statsWritten[fId] = false;
    }

  auto& view = views[SceneGlobals::V_Main];
  if(this->cmd.empty() || maxPayload==0 || view.visClusters.isEmpty() || view.indirectCmd.isEmpty())
    return;
  auto& device = Resources::device();
  if(statsSum.isEmpty())
    statsSum = device.ssbo(Tempest::Uninitialized, 4*sizeof(uint32_t));
  if(statsRead[fId].isEmpty())
    statsRead[fId] = device.ssbo(Tempest::BufferHeap::Readback, Tempest::Uninitialized, 4*sizeof(uint32_t));

  struct Push { uint32_t phase; uint32_t count; } push = {};
  push.count = uint32_t(cur->maxPayload);
  cmd.setDebugMarker("Visibility-stats");
  cmd.setFramebuffer({});
  cmd.setBinding(0, view.visClusters);
  cmd.setBinding(1, view.indirectCmd);
  cmd.setBinding(2, buckets.ssbo());
  cmd.setBinding(3, statsSum);
  cmd.setBinding(4, statsRead[fId]);
  cmd.setPipeline(Shaders::inst().visibilityStats);
  for(uint32_t phase=0; phase<3; ++phase) {
    push.phase = phase;
    cmd.setPushData(push);
    if(phase==1)
      cmd.dispatchThreads(cur->maxPayload); else
      cmd.dispatch(1);
    }
  statsWritten[fId] = true;
  }

void DrawCommands::prepareOrderedClusters() {
  orderNext.clear();
  for(size_t i=0; i<clusters.size(); ++i)
    if(clusters[i].r>0)
      orderNext.push_back(uint32_t(i));
  // a cluster is named by what it draws: its sphere, then the meshlets of its mesh; ids, buckets and commands are
  // handed out in the order of publication and differ between runs
  std::stable_sort(orderNext.begin(), orderNext.end(), [this](uint32_t a, uint32_t b) {
    const auto& l = clusters[a];
    const auto& r = clusters[b];
    if(l.pos.x!=r.pos.x) return l.pos.x<r.pos.x;
    if(l.pos.y!=r.pos.y) return l.pos.y<r.pos.y;
    if(l.pos.z!=r.pos.z) return l.pos.z<r.pos.z;
    if(l.r!=r.r)         return l.r<r.r;
    if(l.meshletCount!=r.meshletCount) return l.meshletCount<r.meshletCount;
    return l.firstMeshlet<r.firstMeshlet;
    });
  if(orderNext!=orderIds || orderSsbo.isEmpty()) {
    std::swap(orderIds, orderNext);
    Resources::recycle(std::move(orderSsbo));
    if(orderIds.empty())
      orderSsbo = Resources::device().ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, sizeof(uint32_t)); else
      orderSsbo = Resources::device().ssbo(Tempest::BufferHeap::Upload, orderIds);
    }
  }

uint32_t DrawCommands::clusterCount() const {
  return cur ? uint32_t(cur->clusterCount) : 0u;
  }

void DrawCommands::visibilityVsm(Encoder<CommandBuffer>& cmd, const StorageBuffer* geometryStats,
                                 const StorageBuffer* vsmPageListOverride, VsmPassMode mode,
                                 const StorageBuffer* vsmStaticDirtyInd) {
  auto& shaders = Shaders::inst();

  auto& view = views[SceneGlobals::V_Vsm];
  const StorageBuffer& activePageList = vsmPageListOverride ? *vsmPageListOverride : *scene.vsmPageList;
  const StorageBuffer* staticDirtyInd = (mode == VsmPassMode::StaticDirty) ? vsmStaticDirtyInd : nullptr;
  const uint32_t cap = vsmPairCap();
  const size_t pairsSz = size_t(cap)*sizeof(uint32_t)*4;

  usesSsbo(vsmCandidates,    pairsSz); // a cluster and a page entry its sphere touches, the visibility pass's
  usesSsbo(view.vsmClusters, pairsSz); // the pairs of meshlet and entry, as the meshlets' pass writes them...
  usesSsbo(view.visClusters, pairsSz); // ...and by draw

  cmd.setFramebuffer({});
  if(!cur->cmd.empty() && !view.indirectCmd.isEmpty()) {
    const uint32_t isMeshShader = (Shaders::options().doMeshShading ? 1u : 0u);
    cmd.setBinding(T_Indirect, view.indirectCmd);
    cmd.setPushData(&isMeshShader, sizeof(isMeshShader));
    cmd.setPipeline(shaders.clusterInit);
    cmd.dispatchThreads(cur->cmd.size());
    }

  const bool batchOpt = EncodeBatchOpt::isBatchEnabled();
  ClusterPagePool::CullBindingsSnapshot poolSnap;
  if(batchOpt)
    poolSnap = ClusterPagePool::inst().cullBindingsSnapshot(&owner, hiddenTypes);

  const bool hasPagedVsm = batchOpt ? poolSnap.hasActiveInstances
                                    : ClusterPagePool::inst().hasActiveInstances(&owner);
  const bool doVsmDisp   = hasPagedVsm && Displacement::enabled() && Shaders::options().doMaterialMaps &&
                           !shaders.vsmDispSplit.isEmpty();
  const bool doVsmVoxel  = hasPagedVsm && VisBuffer::naniteVoxelsEnabled() &&
                           !shaders.vsmVoxelRaster.isEmpty();
  if(doVsmDisp)
    ClusterPagePool::inst().resetVsmDispQueue(cmd);
  if(doVsmVoxel)
    ClusterPagePool::inst().resetVsmVoxelQueue(cmd);
  if(batchOpt && ((doVsmDisp && !poolSnap.hasVsmDispQueue) || (doVsmVoxel && !poolSnap.hasVsmVoxelQueue)))
    poolSnap = ClusterPagePool::inst().cullBindingsSnapshot(&owner, hiddenTypes);

  struct Push {
    uint32_t meshletCount, candidateCap, casterMask, pad0;
    } push = {};
  static_assert(sizeof(Push)==16);
  push.meshletCount = uint32_t(cur->clusterCount);
  push.candidateCap = cap;
  push.casterMask   = uint32_t(mode);

  cmd.setBinding(T_Scene,    scene.uboGlobal[SceneGlobals::V_Vsm]);
  cmd.setBinding(T_Payload,  vsmCandidates);
  cmd.setBinding(T_Instance, owner.instanceSsbo());
  cmd.setBinding(T_Bucket,   buckets.ssbo());
  cmd.setBinding(T_Indirect, view.indirectCmd);
  cmd.setBinding(T_Clusters, clusters.ssbo());
  cmd.setBinding(T_Lights,   *scene.lights);
  cmd.setBinding(T_HiZ,      *scene.vsmPageHiZ);
  cmd.setBinding(T_VsmPages, activePageList);
  cmd.setBinding(9,          scene.vsmDbg);
  cmd.setBinding(10,         activeClusterCut());
  cmd.setBinding(12,         clusters.shadowIndicesSsbo());
  cmd.setBinding(13,         clusters.shadowsSsbo());
  cmd.setPushData(&push, sizeof(push));
  cmd.setPipeline(shaders.vsmVisibilityPass);
  if(staticDirtyInd != nullptr)
    cmd.dispatchIndirect(*staticDirtyInd, VsmCache::CacheDrawVisIndOffset); else
    cmd.dispatchThreads(push.meshletCount, size_t(scene.vsmPageTbl->d() + 1));

  // the candidates' meshlets (vsm_cull_meshlets.comp): an object's by their spheres; the first pass counts them by
  // classes, the second writes the classes that fit under the cap. Scene, candidates, instances, buckets, draws,
  // clusters, lights and shadow side tables (12, 13) keep their slots
  struct CullPush { uint32_t pairCap; uint32_t emit; } cull = {cap, 0};
  cmd.setBinding(7, buckets.meshletSpheres());
  cmd.setBinding(8, activePageList);
  cmd.setBinding(9, view.vsmClusters);
  cmd.setPipeline(geometryStats!=nullptr ? shaders.vsmCullMeshletsStats : shaders.vsmCullMeshlets);
  const LodPush pagedVsmLod = hasPagedVsm ? clusterLodView(true, scene) : LodPush{};
  for(cull.emit=0; cull.emit<2; ++cull.emit) {
    if(cull.emit==1 && hasPagedVsm) {
      // Restore vsmCullMeshlets bindings after paged pass 0 before running admission + pass 1.
      cmd.setBinding(T_Scene,    scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(T_Payload,  vsmCandidates);
      cmd.setBinding(T_Instance, owner.instanceSsbo());
      cmd.setBinding(T_Bucket,   buckets.ssbo());
      cmd.setBinding(T_Indirect, view.indirectCmd);
      cmd.setBinding(T_Clusters, clusters.ssbo());
      cmd.setBinding(T_Lights,   *scene.lights);
      cmd.setBinding(7, buckets.meshletSpheres());
      cmd.setBinding(8, activePageList);
      cmd.setBinding(9, view.vsmClusters);
      cmd.setBinding(12, clusters.shadowIndicesSsbo());
      cmd.setBinding(13, clusters.shadowsSsbo());
      cmd.setPipeline(geometryStats!=nullptr ? shaders.vsmCullMeshletsStats : shaders.vsmCullMeshlets);
      }
    cmd.setPushData(cull);
    if(staticDirtyInd != nullptr)
      cmd.dispatchIndirect(*staticDirtyInd, VsmCache::CacheDrawCullIndOffset); else
      cmd.dispatch(VsmCullGroups);
    if(hasPagedVsm) {
      ClusterPagePool::inst().cullVsm(&owner, cmd, scene, view.vsmClusters, view.indirectCmd,
                                      owner.instanceSsbo(), buckets.ssbo(),
                                      activePageList, *scene.lights, cap, cull.emit!=0u,
                                      pagedVsmLod.thresholdPx, pagedVsmLod.projection, pagedVsmLod.height,
                                      pagedVsmLod.camera, pagedVsmLod.forwardAndGuard, uint32_t(mode), hiddenTypes,
                                      staticDirtyInd);
      }
    }

  cmd.setBinding(1, view.vsmClusters);
  cmd.setBinding(2, view.visClusters);
  cmd.setBinding(3, view.indirectCmd);
  cmd.setBinding(4, activePageList);
  cmd.setBinding(5, vsmIndirectCmd);
  if(geometryStats!=nullptr)
    cmd.setBinding(6, *geometryStats);
  cmd.setPipeline(geometryStats!=nullptr ? shaders.vsmPackDraw0Stats : shaders.vsmPackDraw0);
  cmd.dispatch(1);

  cmd.setBinding(1, view.vsmClusters);
  cmd.setBinding(2, view.visClusters);
  cmd.setBinding(3, view.indirectCmd);
  cmd.setBinding(4, activePageList);
  cmd.setPushData(&cap, sizeof(cap));
  if(geometryStats!=nullptr) {
    cmd.setBinding(6, *geometryStats);
    cmd.setBinding(7, buckets.primitiveOffsetTable());
    cmd.setBinding(8, buckets.primitiveCountTable());
    cmd.setBinding(9, batchOpt ? *poolSnap.pool : ClusterPagePool::inst().poolSsbo());
    cmd.setBinding(10, batchOpt ? *poolSnap.shootData : ClusterPagePool::inst().shootDataSsbo());
    }
  cmd.setPipeline(geometryStats!=nullptr ? shaders.vsmPackDraw1Stats : shaders.vsmPackDraw1);
  cmd.dispatchIndirect(vsmIndirectCmd, 0u);

  const bool hasVsmDispQueue = batchOpt ? poolSnap.hasVsmDispQueue : ClusterPagePool::inst().hasVsmDispQueue();
  if(doVsmDisp && hasVsmDispQueue) {
    auto& device = Resources::device();
    if(vsmDispPatches.isEmpty()) {
      constexpr uint32_t PatchCap = 524288u;
      const uint32_t initPatchInd[12] = {
        192u, 0u, 0u, 0u, // [0..3]  VkDrawIndirectCommand (64 micro-tris * 3 verts)
        0u,   1u, 1u, 0u, // [4..6]  VkDrawMeshTasksIndirectCommandEXT (single/whole), [7] singleCount
        0u,   1u, 1u, 0u, // [8..10] VkDrawMeshTasksIndirectCommandEXT (mp4), [11] mp4Count
        };
      vsmDispPatchCap     = PatchCap;
      vsmDispPatches      = device.ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, size_t(PatchCap) * 8u);
      vsmDispPatchInd     = device.ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, sizeof(initPatchInd));
      vsmDispPatchIndZero = device.ssbo(initPatchInd, sizeof(initPatchInd));
      }
    cmd.setBinding(0, vsmDispPatchInd);
    cmd.setBinding(1, vsmDispPatchIndZero);
    cmd.setPipeline(shaders.copyBuf);
    cmd.dispatchThreads(12u);

    const bool useVsmMp4 = Shaders::options().doMeshShading && Displacement::multiPatchEnabled() &&
                           !shaders.vsmDispRasterMeshMp4.isEmpty();
    const uint32_t maxMeshX = Shaders::options().doMeshShading
                                ? std::min<uint32_t>(std::max<uint32_t>(1u, uint32_t(device.properties().meshlets.maxGroups.x)), 32768u)
                                : vsmDispPatchCap;
    struct SplitPush { uint32_t patchCap; float targetPx; uint32_t maxGroupsX; uint32_t flags; } sp = {
      vsmDispPatchCap, Displacement::targetPx(), maxMeshX, useVsmMp4 ? 1u : 0u
      };
    const auto& dispClusters = batchOpt ? *poolSnap.vsmDispClusters : ClusterPagePool::inst().vsmDispClustersSsbo();
    const auto& dispInd      = batchOpt ? *poolSnap.vsmDispInd      : ClusterPagePool::inst().vsmDispIndSsbo();
    const auto& poolBuf      = batchOpt ? *poolSnap.pool            : ClusterPagePool::inst().poolSsbo();
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Vsm]);
    cmd.setBinding(1, dispClusters);
    cmd.setBinding(2, dispInd);
    cmd.setBinding(3, owner.instanceSsbo());
    cmd.setBinding(4, buckets.ssbo());
    cmd.setBinding(5, poolBuf);
    cmd.setBinding(6, activePageList);
    cmd.setBinding(7, vsmDispPatchInd);
    cmd.setBinding(8, vsmDispPatches);
    cmd.setPushData(sp);
    cmd.setPipeline(shaders.vsmDispSplit);
    cmd.dispatchIndirect(dispInd, 0u);
    }
  }

uint32_t DrawCommands::hiddenTypes = 0;
bool     DrawCommands::hidePfxObjects = false;

void DrawCommands::drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                           const Tempest::StorageBuffer* vsmPageListOverride) {
  // return;
  struct Push { uint32_t commandId; } push = {};

  auto  viewId = SceneGlobals::V_Vsm;
  auto& view   = views[viewId];
  const StorageBuffer& activePageList = vsmPageListOverride ? *vsmPageListOverride : *scene.vsmPageList;

  if(EncodeBatchOpt::isBatchEnabled()) {
    PassBindState bindState;
    const auto& draws = cur->baked.vsmDraws;
    for(size_t i=0; i<draws.size(); ++i) {
      const auto& d = draws[i];
      if((hiddenTypes>>d.type) & 1u)
        continue;

      const auto* pso = reinterpret_cast<const RenderPipeline*>(d.psoId);
      push.commandId = d.cmdId;

      setBindings(cmd, d, viewId, view.visClusters, bindState, &activePageList);
      cmd.setPushData(push);
      if(bindState.boundPipeline != pso) {
        cmd.setPipeline(*pso);
        bindState.boundPipeline = pso;
        }
      const size_t offset = sizeof(IndirectCmd)*size_t(d.cmdId);
      if(d.isMeshShader())
        cmd.dispatchMeshIndirect(view.indirectCmd, offset + sizeof(uint32_t)); else
        cmd.drawIndirect(view.indirectCmd, offset);
      }
    } else {
    PassBindState bindState;
    for(size_t i=0; i<cur->ord.size(); ++i) {
      auto& cx = *cur->ord[i];
      if(cx.maxPayload==0)
        continue;
      if(cx.alpha!=Material::Solid && cx.alpha!=Material::AlphaTest)
        continue;
      if(cx.pVsm==nullptr)
        continue;
      if((hiddenTypes>>cx.type) & 1u)
        continue;

      auto id  = size_t(std::distance(cur->cmd.data(), &cx));
      push.commandId = uint32_t(id);

      // cmd.setUniforms(*cx.pVsm, desc[viewId], &push, sizeof(push));
      setBindings(cmd, cx, viewId, view.visClusters, bindState, &activePageList);
      cmd.setPushData(push);
      cmd.setPipeline(*cx.pVsm);
      if(cx.isMeshShader())
        cmd.dispatchMeshIndirect(view.indirectCmd, sizeof(IndirectCmd)*id + sizeof(uint32_t)); else
        cmd.drawIndirect(view.indirectCmd, sizeof(IndirectCmd)*id);
      }
    }

  auto& shaders = Shaders::inst();
  if(Displacement::enabled() && Shaders::options().doMaterialMaps &&
     !vsmDispPatches.isEmpty() && !vsmDispPatchInd.isEmpty() && !shaders.vsmDispRaster.isEmpty()) {
    const bool batchOpt = EncodeBatchOpt::isBatchEnabled();
    bool hasDispQueue = false;
    const StorageBuffer* dispClusters = nullptr;
    const StorageBuffer* poolBuf      = nullptr;
    if(batchOpt) {
      const auto poolSnap = ClusterPagePool::inst().cullBindingsSnapshot();
      hasDispQueue = poolSnap.hasVsmDispQueue;
      dispClusters = poolSnap.vsmDispClusters;
      poolBuf      = poolSnap.pool;
      } else {
      auto& pool   = ClusterPagePool::inst();
      hasDispQueue = pool.hasVsmDispQueue();
      if(hasDispQueue) {
        dispClusters = &pool.vsmDispClustersSsbo();
        poolBuf      = &pool.poolSsbo();
        }
      }
    if(hasDispQueue) {
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(1, *dispClusters);
      cmd.setBinding(2, owner.instanceSsbo());
      cmd.setBinding(3, buckets.ssbo());
      cmd.setBinding(4, *poolBuf);
      cmd.setBinding(5, activePageList);
      cmd.setBinding(6, vsmDispPatches);
      cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
      cmd.setBinding(7, buckets.orm());
      cmd.setBinding(8, Sampler::trillinear());
      if(Shaders::options().doMeshShading && !shaders.vsmDispRasterMesh.isEmpty()) {
        cmd.setBinding(9, vsmDispPatchInd);
        cmd.setPipeline(shaders.vsmDispRasterMesh);
        cmd.dispatchMeshIndirect(vsmDispPatchInd, 16u);
        if(Displacement::multiPatchEnabled() && !shaders.vsmDispRasterMeshMp4.isEmpty()) {
          cmd.setPipeline(shaders.vsmDispRasterMeshMp4);
          cmd.dispatchMeshIndirect(vsmDispPatchInd, 32u);
          }
        } else {
        cmd.setPipeline(shaders.vsmDispRaster);
        cmd.drawIndirect(vsmDispPatchInd, 0u);
        }
      }
    }

  if(VisBuffer::naniteVoxelsEnabled() && !shaders.vsmVoxelRaster.isEmpty() && scene.lights != nullptr) {
    const bool batchOpt = EncodeBatchOpt::isBatchEnabled();
    bool hasVoxQueue = false;
    const StorageBuffer* voxClusters  = nullptr;
    const StorageBuffer* voxInd       = nullptr;
    const StorageBuffer* poolBuf      = nullptr;
    const StorageBuffer* treePoseMeta = nullptr;
    const StorageBuffer* treePoses    = nullptr;
    if(batchOpt) {
      const auto poolSnap = ClusterPagePool::inst().cullBindingsSnapshot();
      hasVoxQueue  = poolSnap.hasVsmVoxelQueue;
      voxClusters  = poolSnap.vsmVoxelClusters;
      voxInd       = poolSnap.vsmVoxelInd;
      poolBuf      = poolSnap.pool;
      treePoseMeta = poolSnap.treePoseMeta;
      treePoses    = poolSnap.treePoses;
      } else {
      auto& pool   = ClusterPagePool::inst();
      hasVoxQueue  = pool.hasVsmVoxelQueue();
      if(hasVoxQueue) {
        voxClusters  = &pool.vsmVoxelClustersSsbo();
        voxInd       = &pool.vsmVoxelIndSsbo();
        poolBuf      = &pool.poolSsbo();
        treePoseMeta = &pool.treePoseMetaSsbo();
        treePoses    = &pool.treePosesSsbo();
        }
      }
    if(hasVoxQueue) {
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(1, *voxClusters);
      cmd.setBinding(2, owner.instanceSsbo());
      cmd.setBinding(3, buckets.ssbo());
      cmd.setBinding(4, *poolBuf);
      cmd.setBinding(5, activePageList);
      cmd.setBinding(6, *scene.lights);
      cmd.setBinding(7, *treePoseMeta);
      cmd.setBinding(8, *treePoses);
      cmd.setBinding(10, ClusterPagePool::inst().shootDataSsbo());
      if(Shaders::options().voxelStats)
        cmd.setBinding(11, ClusterPagePool::inst().voxelStatsSsbo());
      if(Shaders::options().doMeshShading && !shaders.vsmVoxelRasterMesh.isEmpty()) {
        cmd.setBinding(9, *voxInd);
        cmd.setDebugMarker("VSM-draw-voxels");
        cmd.setPipeline(shaders.vsmVoxelRasterMesh);
        cmd.dispatchMeshIndirect(*voxInd, 16u);
        auto& pool = ClusterPagePool::inst();
        if(!shaders.shootSunDual.isEmpty() && pool.hasShoots()) {
          cmd.setBinding(L_VsmPages, activePageList);
          cmd.setBinding(L_TreePoseInstMap, pool.treePoseInstMapSsbo());
          cmd.setBinding(L_TreePoseMeta, *treePoseMeta);
          cmd.setBinding(L_TreePoses, *treePoses);
          cmd.setBinding(L_GDepth, pool.shootDataSsbo());
          cmd.setBinding(L_Orm, *voxInd);
          cmd.setDebugMarker("VSM-draw-dual");
          cmd.setPipeline(shaders.shootSunDual);
          cmd.dispatchMeshIndirect(*voxInd, 24u*sizeof(uint32_t));
          }
        } else {
        cmd.setPipeline(shaders.vsmVoxelRaster);
        cmd.drawIndirect(*voxInd, 0u);
        }
      }
    }

  if(false) {
    struct Push { uint32_t meshletCount; } push = {};
    push.meshletCount = uint32_t(cur->clusterCount);

    cmd.setFramebuffer({});
    cmd.setBinding(0, *scene.vsmPageData);
    cmd.setBinding(1, scene.uboGlobal[SceneGlobals::V_Vsm]);
    cmd.setBinding(2, *scene.vsmPageList);
    cmd.setBinding(3, clusters.ssbo());
    cmd.setBinding(4, owner.instanceSsbo());
    cmd.setBinding(5, buckets.ibo());
    cmd.setBinding(6, buckets.vbo());
    cmd.setBinding(7, buckets.textures());
    cmd.setBinding(8, Sampler::bilinear());
    cmd.setPushData(&push, sizeof(push));
    cmd.setPipeline(Shaders::inst().vsmRendering);
    // const auto sz = Shaders::inst().vsmRendering.workGroupSize();
    cmd.dispatch(1024u);
    }
  }

void DrawCommands::drawHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd) {
  // return;
  struct Push { uint32_t firstMeshlet; uint32_t meshletCount; } push = {};

  auto  viewId = SceneGlobals::V_HiZ;
  auto& view   = views[viewId];
  const auto hidden = scene.isLandscapeMask() && ownMeshMask ? ~(1u << Static) : hiddenTypes;
  PassBindState bindState;

  if(EncodeBatchOpt::isBatchEnabled()) {
    const auto& draws = cur->baked.hiZDraws;
    for(size_t i=0; i<draws.size(); ++i) {
      const auto& d = draws[i];
      if((hidden>>d.type) & 1u)
        continue;

      const auto* pso = reinterpret_cast<const RenderPipeline*>(d.psoId);
      push.firstMeshlet = d.firstPayload;
      push.meshletCount = d.maxPayload;

      setBindings(cmd, d, viewId, view.visClusters, bindState);
      cmd.setPushData(push);
      if(bindState.boundPipeline != pso) {
        cmd.setPipeline(*pso);
        bindState.boundPipeline = pso;
        }
      const size_t offset = sizeof(IndirectCmd)*size_t(d.cmdId);
      if(d.isMeshShader())
        cmd.dispatchMeshIndirect(view.indirectCmd, offset + sizeof(uint32_t)); else
        cmd.drawIndirect(view.indirectCmd, offset);
      }
    return;
    }

  for(size_t i=0; i<cur->ord.size(); ++i) {
    auto& cx = *cur->ord[i];
    if(cx.maxPayload==0)
      continue;
    if(cx.alpha!=Material::Solid && cx.alpha!=Material::AlphaTest)
      continue;
    if(cx.type!=Landscape && cx.type!=Static)
      continue;
    if(cx.pHiZ==nullptr)
      continue;
    if((hidden>>cx.type) & 1u)
      continue;

    auto id  = size_t(std::distance(cur->cmd.data(), &cx));
    push.firstMeshlet = cx.firstPayload;
    push.meshletCount = cx.maxPayload;

    setBindings(cmd, cx, viewId, view.visClusters, bindState);
    cmd.setPushData(push);
    cmd.setPipeline(*cx.pHiZ);
    if(cx.isMeshShader())
      cmd.dispatchMeshIndirect(view.indirectCmd, sizeof(IndirectCmd)*id + sizeof(uint32_t)); else
      cmd.drawIndirect(view.indirectCmd, sizeof(IndirectCmd)*id);
    }
  }

bool DrawCommands::hasSkinnedVisCmds(uint32_t hidden) const {
  if((hidden >> Animated) & 1u)
    return false;
  const auto& list = (cur != nullptr) ? cur->cmd : cmd;
  for(const auto& c : list) {
    if(c.skinVisEligible && c.maxPayload > 0u && c.pMain != nullptr)
      return true;
    }
  return false;
  }

uint32_t DrawCommands::collectSkinnedVisCmds(std::vector<VisBuffer::SkinnedVisCmd>& out, uint32_t maxClusters,
                                             uint32_t hidden, uint32_t& outTotalMaxClusters) const {
  out.clear();
  outTotalMaxClusters = 0u;
  if(cur == nullptr || ((hidden >> Animated) & 1u) || maxClusters == 0u)
    return 0u;
  uint32_t skipBefore = 0u;
  bool     capped     = false;
  for(size_t i = 0; i < cur->cmd.size(); ++i) {
    const auto& c = cur->cmd[i];
    if(!c.skinVisEligible || c.maxPayload == 0u || c.pMain == nullptr)
      continue;
    if(capped || c.maxPayload > (maxClusters - outTotalMaxClusters)) {
      capped = true;
      continue;
      }
    VisBuffer::SkinnedVisCmd entry;
    entry.cmdId        = uint32_t(i);
    entry.firstPayload = c.firstPayload;
    entry.maxPayload   = c.maxPayload;
    out.push_back(entry);
    outTotalMaxClusters += c.maxPayload;
    skipBefore = uint32_t(i) + 1u;
    }
  return out.empty() ? 0u : (capped ? skipBefore : uint32_t(-1));
  }

void DrawCommands::drawCommon(Tempest::Encoder<Tempest::CommandBuffer>& cmd, SceneGlobals::VisCamera viewId,
                              Material::AlphaFunc func, HistoryDraw historyDraw, uint32_t skipSkinnedVisBeforeCmdId) {
  struct Push { uint32_t firstMeshlet; uint32_t meshletCount; } push = {};

  const auto hidden = scene.isLandscapeMask() && ownMeshMask ? ~((1u << Static) | (1u << Movable)) : hiddenTypes;
  const bool skipSkinVis = (skipSkinnedVisBeforeCmdId != 0u) && (viewId == SceneGlobals::V_Main) &&
                           (func == Material::Solid) && (historyDraw != HistoryDraw::EarlyVerify);
  const bool compacted = historyDraw==HistoryDraw::Filtered || historyDraw==HistoryDraw::Early ||
                         historyDraw==HistoryDraw::EarlyVerify;
  const auto& view = compacted ? history.view : views[viewId];
  const auto& payload = compacted ? historyPayload() : view.visClusters;
  PassBindState bindState;

  if(EncodeBatchOpt::isBatchEnabled()) {
    const EncodeBatchOpt::BakedDrawEntry* ptr = nullptr;
    uint32_t count = 0;

    switch(viewId) {
      case SceneGlobals::V_Shadow0:
      case SceneGlobals::V_Shadow1:
      case SceneGlobals::V_Vsm: {
        if(func==Material::Solid || func==Material::AlphaTest) {
          const auto slice = cur->shadowSlices[func==Material::Solid ? 0u : 1u];
          ptr   = cur->baked.shadowDraws.data() + slice.begin;
          count = slice.count;
          }
        break;
        }
      case SceneGlobals::V_Main: {
        if(historyDraw==HistoryDraw::Off) {
          if(size_t(func) < EncodeBatchOpt::AlphaFuncCount) {
            const auto slice = cur->baked.mainSlices[size_t(func)];
            ptr   = cur->baked.mainDraws.data() + slice.begin;
            count = slice.count;
            }
          } else if(func==Material::Solid || func==Material::AlphaTest) {
          size_t fam = 0;
          switch(historyDraw) {
            case HistoryDraw::Early:       fam = 1; break;
            case HistoryDraw::EarlyVerify: fam = 2; break;
            case HistoryDraw::Unfiltered:
            case HistoryDraw::Filtered:    fam = 0; break;
            case HistoryDraw::Off:         break;
            }
          const auto slice = cur->baked.historySlices[fam][func==Material::Solid ? 0u : 1u];
          ptr   = cur->baked.historyDraws.data() + slice.begin;
          count = slice.count;
          }
        break;
        }
      case SceneGlobals::V_HiZ:
      case SceneGlobals::V_Count:
        break;
      }

    for(uint32_t i=0; i<count; ++i) {
      const auto& d = ptr[i];
      if((hidden>>d.type) & 1u)
        continue;
      if(skipSkinVis && d.isSkinVisEligible() && d.cmdId < skipSkinnedVisBeforeCmdId)
        continue;

      const auto* pso = reinterpret_cast<const RenderPipeline*>(d.psoId);
      push.firstMeshlet = d.firstPayload;
      push.meshletCount = d.maxPayload;

      setBindings(cmd, d, viewId, payload, bindState);
      cmd.setPushData(push);
      if(bindState.boundPipeline != pso) {
        cmd.setPipeline(*pso);
        bindState.boundPipeline = pso;
        }
      const size_t offset = sizeof(IndirectCmd)*size_t(d.cmdId);
      if(d.isMeshShader())
        cmd.dispatchMeshIndirect(view.indirectCmd, offset + sizeof(uint32_t)); else
        cmd.drawIndirect(view.indirectCmd, offset);
      }
    } else {
    auto b = std::lower_bound(cur->ord.begin(), cur->ord.end(), func, [](const DrawCmd* l, Material::AlphaFunc f){
      return l->alpha < f;
      });
    auto e = std::upper_bound(cur->ord.begin(), cur->ord.end(), func, [](Material::AlphaFunc f, const DrawCmd* r){
      return f < r->alpha;
      });

    for(auto i=b; i!=e; ++i) {
      auto& cx = **i;
      if(cx.alpha!=func)
        continue;

      if(cx.maxPayload==0)
        continue;
      if((hidden>>cx.type) & 1u)
        continue;
      auto id = size_t(std::distance(cur->cmd.data(), &cx));
      if(skipSkinVis && cx.skinVisEligible && uint32_t(id) < skipSkinnedVisBeforeCmdId)
        continue;

      const RenderPipeline* pso = nullptr;
      switch(viewId) {
        case SceneGlobals::V_Shadow0:
        case SceneGlobals::V_Shadow1:
        case SceneGlobals::V_Vsm:
          pso = cx.pShadow;
          break;
        case SceneGlobals::V_Main:
          switch(historyDraw) {
            case HistoryDraw::Off:         pso = cx.pMain; break;
            case HistoryDraw::Early:       pso = cx.pHistoryDepth; break;
            case HistoryDraw::EarlyVerify: pso = cx.pHistoryVerify; break;
            case HistoryDraw::Unfiltered:
            case HistoryDraw::Filtered:    pso = cx.pHistoryGBuffer; break;
            }
          break;
        case SceneGlobals::V_HiZ:
        case SceneGlobals::V_Count:
          break;
        }
      if(pso==nullptr)
        continue;

      push.firstMeshlet = cx.firstPayload;
      push.meshletCount = cx.maxPayload;

      setBindings(cmd, cx, viewId, payload, bindState);
      cmd.setPushData(push);
      cmd.setPipeline(*pso);
      if(cx.isMeshShader())
        cmd.dispatchMeshIndirect(view.indirectCmd, sizeof(IndirectCmd)*id + sizeof(uint32_t)); else
        cmd.drawIndirect(view.indirectCmd, sizeof(IndirectCmd)*id);
      }
    }
  if(boughExpanded && viewId==SceneGlobals::V_Main && func==Material::AlphaTest &&
     historyDraw!=HistoryDraw::Early && historyDraw!=HistoryDraw::EarlyVerify && ((hidden>>Static) & 1u)==0u)
    boughs->draw(cmd,historyDraw);
  }
