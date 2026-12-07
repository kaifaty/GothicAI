#include "visbuffer.h"

#include <Tempest/Device>

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "clusterpagepool.h"
#include "drawbuckets.h"
#include "drawcommands.h"
#include "resources.h"
#include "sceneglobals.h"
#include "settings.h"
#include "shaders.h"
#include "visualobjects.h"
#include "worldview.h"

using namespace Tempest;

namespace {

std::optional<bool>  gEnabledOverride;
std::optional<float> gSwThresholdOverride;

float envOrIniFloat(const char* env, const char* setting, float defVal) {
  if(const char* v = std::getenv(env); v!=nullptr && *v!='\0') {
    char* end = nullptr;
    const float parsed = std::strtof(v, &end);
    if(end!=v && *end=='\0' && parsed>=0.f)
      return parsed;
    }
  if(Settings::exists() && Settings::has("INTERNAL", setting))
    return std::max(0.f, Settings::getF("INTERNAL", setting));
  return defVal;
  }

bool parseBoolFlag(const char* value, bool& out) {
  if(value==nullptr || *value=='\0')
    return false;
  const std::string_view v(value);
  if(v=="1" || v=="true" || v=="on" || v=="yes") {
    out = true;
    return true;
    }
  if(v=="0" || v=="false" || v=="off" || v=="no") {
    out = false;
    return true;
    }
  return false;
  }

bool envOrIniEnabled(const char* env, const char* setting, bool defVal) {
  bool parsed = defVal;
  if(parseBoolFlag(std::getenv(env), parsed))
    return parsed;
  if(Settings::exists() && Settings::has("INTERNAL", setting))
    return Settings::getI("INTERNAL", setting)!=0;
  return defVal;
  }

}

void VisBuffer::setEnabledOverride(std::optional<bool> overrideValue) {
  gEnabledOverride = overrideValue;
  }

void VisBuffer::setSwThresholdOverride(std::optional<float> overridePx) {
  gSwThresholdOverride = overridePx;
  }

bool VisBuffer::uses64BitAtomics() {
  return Resources::device().properties().bufferInt64Atomics;
  }

float VisBuffer::swThresholdPx() {
  if(gSwThresholdOverride.has_value())
    return std::max(0.f, *gSwThresholdOverride);
  static const float px = envOrIniFloat("OPENGOTHIC_VISBUFFER_SW_PX", "visBufferSwPx", 32.f);
  return px;
  }

float VisBuffer::effectiveSwThresholdPx() {
  const float px = swThresholdPx();
  if(px <= 0.f)
    return 0.f;
  // Vulkan 64-bit path supports int64 edge eval up to 3072 px; Metal 32-bit path stays <= 64 px (exact 8-bit grid).
  return std::min(px, uses64BitAtomics() ? 3072.f : 64.f);
  }

bool VisBuffer::swRasterEnabled() {
  return effectiveSwThresholdPx() > 0.f;
  }

bool VisBuffer::twoPassHiZEnabled() {
  static const bool on = envOrIniEnabled("OPENGOTHIC_VISBUFFER_HIZ", "visBufferHiZ", true);
  return on;
  }

bool VisBuffer::enabled() {
  if(!Shaders::options().doBindless || !ClusterPagePool::enabled())
    return false;
  if(gEnabledOverride.has_value())
    return *gEnabledOverride;
  static const bool on = envOrIniEnabled("OPENGOTHIC_VISBUFFER", "visBuffer", true);
  return on;
  }

bool VisBuffer::hasDepthForHiZ() const {
  if(!activeThisFrame_ || !rasterizedEarlyThisFrame_ || !ClusterPagePool::inst().visQueueReady())
    return false;
  if(uses64BitAtomics())
    return !visBuf64_.isEmpty();
  return swRasterEnabled() && !visDepth32_.isEmpty();
  }

const StorageBuffer& VisBuffer::depthSsbo() const {
  if(uses64BitAtomics())
    return !visBuf64_.isEmpty() ? visBuf64_ : dummySsbo_;
  return !visDepth32_.isEmpty() ? visDepth32_ : dummySsbo_;
  }

StorageImage& VisBuffer::ensurePrevHiZ(uint32_t hw, uint32_t hh) {
  if(prevHiZ_.isEmpty() || uint32_t(prevHiZ_.w())!=hw || uint32_t(prevHiZ_.h())!=hh) {
    Resources::recycle(std::move(prevHiZ_));
    prevHiZ_      = Resources::device().image2d(TextureFormat::R16, hw, hh, true);
    prevHiZValid_ = false;
    }
  return prevHiZ_;
  }

void VisBuffer::resize(uint32_t w, uint32_t h) {
  if(w==0u || h==0u)
    return;
  const bool needSw32 = !uses64BitAtomics() && swRasterEnabled();
  if(width_==w && height_==h) {
    if(uses64BitAtomics() ? !visBuf64_.isEmpty()
                          : (!visIdTex_.isEmpty() && (!needSw32 || (!visDepth32_.isEmpty() && !visSwId32_.isEmpty()))))
      return;
    }
  width_        = w;
  height_       = h;
  prevHiZValid_ = false;
  auto& device  = Resources::device();
  if(dummySsbo_.isEmpty()) {
    const uint32_t zero[4] = {};
    dummySsbo_ = device.ssbo(zero, sizeof(zero));
    }
  if(uses64BitAtomics()) {
    const size_t rawBytes     = size_t(w) * size_t(h) * sizeof(uint64_t);
    const size_t alignedBytes = ((rawBytes + 15u) / 16u) * 16u;
    Resources::recycle(std::move(visBuf64_));
    visBuf64_ = device.ssbo(Tempest::Uninitialized, std::max<size_t>(alignedBytes, 16u));
    } else {
    Resources::recycle(std::move(visIdTex_));
    visIdTex_ = device.attachment(TextureFormat::R32U, w, h);
    if(needSw32) {
      const size_t rawBytes     = size_t(w) * size_t(h) * sizeof(uint32_t);
      const size_t alignedBytes = ((rawBytes + 15u) / 16u) * 16u;
      Resources::recycle(std::move(visDepth32_));
      Resources::recycle(std::move(visSwId32_));
      visDepth32_ = device.ssbo(Tempest::Uninitialized, std::max<size_t>(alignedBytes, 16u));
      visSwId32_  = device.ssbo(Tempest::Uninitialized, std::max<size_t>(alignedBytes, 16u));
      }
    }
  }

void VisBuffer::reset() {
  width_                    = 0;
  height_                   = 0;
  activeThisFrame_          = false;
  rasterizedEarlyThisFrame_ = false;
  prevHiZValid_             = false;
  Resources::recycle(std::move(visBuf64_));
  Resources::recycle(std::move(visIdTex_));
  Resources::recycle(std::move(visDepth32_));
  Resources::recycle(std::move(visSwId32_));
  Resources::recycle(std::move(dummySsbo_));
  Resources::recycle(std::move(prevHiZ_));
  }

void VisBuffer::clearBuffer(Encoder<CommandBuffer>& cmd, const StorageBuffer& buf) {
  auto& shaders = Shaders::inst();
  if(buf.isEmpty() || shaders.visClear.isEmpty())
    return;
  const uint32_t vec4Count  = uint32_t(buf.byteSize() / 16u);
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const uint32_t groups     = std::min((vec4Count + 63u) / 64u, maxGroupsX);
  struct ClearPush { uint32_t vec4Count; } clearPush = { vec4Count };
  cmd.setFramebuffer({});
  cmd.setBinding(0, buf);
  cmd.setPushData(clearPush);
  cmd.setPipeline(shaders.visClear);
  cmd.dispatch(groups);
  }

void VisBuffer::rasterizeHw(Encoder<CommandBuffer>& cmd,
                            const SceneGlobals& scene,
                            ZBuffer& zbuffer,
                            const StorageBuffer& instanceSsbo,
                            const StorageBuffer& bucketSsbo,
                            const ClusterPagePool& pool,
                            bool isPass2) {
  if(!activeThisFrame_ || !pool.visQueueReady() || zbuffer.w()<=0 || zbuffer.h()<=0)
    return;

  const uint32_t w = uint32_t(zbuffer.w());
  const uint32_t h = uint32_t(zbuffer.h());
  resize(w, h);

  auto& shaders  = Shaders::inst();
  const bool use64   = uses64BitAtomics();
  const bool useMesh = Shaders::options().doMeshShading && !shaders.visHwRasterMesh.isEmpty();
  const auto& indBuf = isPass2 ? pool.visDrawIndirectPass2Ssbo() : pool.visDrawIndirectSsbo();

  struct SwPush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t visCap;
    uint32_t pad0;
    } swPush = { w, h, pool.visPayloadCapacity(), 0u };

  struct RasterPush {
    uint32_t clusterOffset;
    uint32_t screenW;
    uint32_t screenH;
    uint32_t clusterCount;
    } push = { 0u, w, h, 0u };

  if(use64) {
    if(!isPass2) {
      cmd.setDebugMarker("VisBuffer-Clear");
      clearBuffer(cmd, visBuf64_);
      }

    // Compute Software Rasterizer for small/subpixel clusters (shares visBuf64_ via 64-bit atomicMax).
    if(swRasterEnabled() && !shaders.visSwRaster.isEmpty()) {
      cmd.setDebugMarker(isPass2 ? "VisBuffer-SW-P2" : "VisBuffer-SW");
      cmd.setFramebuffer({});
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1, pool.visPayloadSsbo());
      cmd.setBinding(2, instanceSsbo);
      cmd.setBinding(3, pool.poolSsbo());
      cmd.setBinding(4, indBuf);
      cmd.setBinding(5, pool.visIndexListsSsbo());
      cmd.setBinding(6, visBuf64_);
      cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSwRaster);
      cmd.dispatchIndirect(indBuf, 32u);
      }

    // Depth-only framebuffer (early-Z against zbuffer, ZWrite=false; vis_resolve writes gl_FragDepth).
    cmd.setDebugMarker(isPass2 ? "VisBuffer-HW-P2" : "VisBuffer-HW");
    cmd.setFramebuffer({}, {zbuffer, Preserve, Preserve});
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, pool.visPayloadSsbo());
    cmd.setBinding(2, instanceSsbo);
    cmd.setBinding(3, bucketSsbo);
    cmd.setBinding(4, pool.poolSsbo());
    cmd.setBinding(5, visBuf64_);
    cmd.setBinding(6, pool.visIndexListsSsbo());
    cmd.setPushData(push);
    cmd.setPipeline(useMesh ? shaders.visHwRasterMesh : shaders.visHwRaster);
    if(useMesh)
      cmd.dispatchMeshIndirect(indBuf, 16u);
    else
      cmd.drawIndirect(indBuf, 0u);
    return;
    }

  // Portable Apple Silicon Metal / non-int64 path:
  //   1) HW writes R32U visIdTex_ + Depth32F zbuffer (ZWrite=true, LEqual).
  //   2) Portable 2-pass 32-bit Compute SW tests early-Z against zbuffer (which already includes HiZ + HW)
  //      so any pixel written to visDepth32_ is strictly closer than or equal to HW and HiZ.
  cmd.setDebugMarker("VisBuffer-HW");
  cmd.setFramebuffer({{visIdTex_, Vec4(), Preserve}}, {zbuffer, Preserve, Preserve});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, pool.visPayloadSsbo());
  cmd.setBinding(2, instanceSsbo);
  cmd.setBinding(3, bucketSsbo);
  cmd.setBinding(4, pool.poolSsbo());
  cmd.setBinding(6, pool.visIndexListsSsbo());
  cmd.setPushData(push);
  cmd.setPipeline(useMesh ? shaders.visHwRasterMesh : shaders.visHwRaster);
  if(useMesh)
    cmd.dispatchMeshIndirect(indBuf, 16u);
  else
    cmd.drawIndirect(indBuf, 0u);

  if(swRasterEnabled() && !shaders.visSwRaster32Depth.isEmpty() && !shaders.visSwRaster32Id.isEmpty()) {
    cmd.setDebugMarker("VisBuffer-SW");
    clearBuffer(cmd, visDepth32_);
    clearBuffer(cmd, visSwId32_);

    // Pass 1: 32-bit atomicMax depth into visDepth32_
    cmd.setFramebuffer({});
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, pool.visPayloadSsbo());
    cmd.setBinding(2, instanceSsbo);
    cmd.setBinding(3, pool.poolSsbo());
    cmd.setBinding(4, indBuf);
    cmd.setBinding(5, pool.visIndexListsSsbo());
    cmd.setBinding(6, visDepth32_);
    cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPushData(swPush);
    cmd.setPipeline(shaders.visSwRaster32Depth);
    cmd.dispatchIndirect(indBuf, 32u);

    // Pass 2: deterministic 32-bit atomicMax payload for pixels matching visDepth32_
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, pool.visPayloadSsbo());
    cmd.setBinding(2, instanceSsbo);
    cmd.setBinding(3, pool.poolSsbo());
    cmd.setBinding(4, indBuf);
    cmd.setBinding(5, pool.visIndexListsSsbo());
    cmd.setBinding(6, visDepth32_);
    cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(8, visSwId32_);
    cmd.setPushData(swPush);
    cmd.setPipeline(shaders.visSwRaster32Id);
    cmd.dispatchIndirect(indBuf, 32u);
    }
  }

void VisBuffer::runEarlyTwoPass(Encoder<CommandBuffer>& cmd,
                                WorldView& view,
                                ZBuffer& zbuffer,
                                uint32_t hiZW,
                                uint32_t hiZH,
                                bool continuousCamera,
                                const std::function<void(StorageImage*)>& buildHiZFn) {
  if(!activeThisFrame_)
    return;
  auto& cmds = view.treeHistoryCommands();
  auto& pool = ClusterPagePool::inst();
  const auto& instSsbo   = view.visualObjects().instanceSsbo();
  const auto& bucketSsbo = view.drawBuckets().ssbo();

  // Only 64-bit Vulkan runs prevHiZ 2-pass reprojection (single atomicMax resolves HW+SW across Pass 1 & 2);
  // Metal 32-bit runs 1-pass HW -> SW -> enriched Hi-Z (zero HW-vs-SW ordering ambiguity).
  const bool usePrev = uses64BitAtomics() && continuousCamera && prevHiZValid() &&
                       uint32_t(prevHiZ_.w())==hiZW && uint32_t(prevHiZ_.h())==hiZH;
  const Texture2d* prevTex = usePrev ? &textureCast<const Texture2d&>(prevHiZ_) : nullptr;

  cmds.cullVisBufferPass1(cmd, prevTex);
  if(!pool.visQueueReady()) {
    prevHiZValid_ = false;
    return;
    }
  rasterizeHw(cmd, view.sceneGlobals(), zbuffer, instSsbo, bucketSsbo, pool, false);
  rasterizedEarlyThisFrame_ = true;

  // Rebuild current-frame hiz.hiZ directly from min(zbuffer, visBuf64/visDepth32).
  buildHiZFn(nullptr);

  if(usePrev) {
    // Pass 2: re-test prevHiZ-occluded candidates against enriched current-frame hiz.hiZ and rasterize disoccluded clusters.
    cmds.cullVisBufferPass2(cmd);
    rasterizeHw(cmd, view.sceneGlobals(), zbuffer, instSsbo, bucketSsbo, pool, true);
    }

  if(uses64BitAtomics()) {
    // Capture final Pass 1 + Pass 2 + Landscape Hi-Z for next frame's Pass-1 reprojection.
    auto& prevImg = ensurePrevHiZ(hiZW, hiZH);
    buildHiZFn(&prevImg);
    prevHiZValid_ = true;
    }
  }

void VisBuffer::resolve(Encoder<CommandBuffer>& cmd,
                        const SceneGlobals& scene,
                        const DrawBuckets& buckets,
                        const StorageBuffer& instanceSsbo,
                        const StorageBuffer& instancePrevSsbo,
                        const ClusterPagePool& pool,
                        bool withHistoryOwner) {
  if(!activeThisFrame_ || !pool.visQueueReady() || width_==0u || height_==0u)
    return;

  auto& shaders = Shaders::inst();
  const auto& pso = (withHistoryOwner && !shaders.visResolveHist.isEmpty())
                        ? shaders.visResolveHist
                        : shaders.visResolve;
  if(pso.isEmpty())
    return;

  const bool use64     = uses64BitAtomics();
  const bool swActive32 = !use64 && swRasterEnabled() && !visDepth32_.isEmpty() && !visSwId32_.isEmpty();
  struct ResolvePush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t swEnabled;
    uint32_t pad1;
    } push = { width_, height_, swActive32 ? 1u : 0u, 0u };

  cmd.setDebugMarker("VisBuffer-Resolve");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, pool.visPayloadSsbo());
  cmd.setBinding(2, instanceSsbo);
  cmd.setBinding(3, buckets.ssbo());
  cmd.setBinding(4, instancePrevSsbo);
  cmd.setBinding(5, pool.poolSsbo());
  cmd.setBinding(6, buckets.textures());
  cmd.setBinding(7, Sampler::anisotrophy());
  if(Shaders::options().doMaterialMaps) {
    cmd.setBinding(8, buckets.normals());
    cmd.setBinding(9, buckets.orm());
    }
  if(use64) {
    cmd.setBinding(10, visBuf64_);
    } else {
    cmd.setBinding(10, visIdTex_, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(11, swActive32 ? visDepth32_ : dummySsbo_);
    cmd.setBinding(12, swActive32 ? visSwId32_  : dummySsbo_);
    }
  cmd.setPushData(push);
  cmd.setPipeline(pso);
  cmd.draw(nullptr, 0, 3);
  }
