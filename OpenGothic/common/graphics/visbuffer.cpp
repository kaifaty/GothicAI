#include "visbuffer.h"

#include <Tempest/Device>

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "clusterpagepool.h"
#include "drawbuckets.h"
#include "resources.h"
#include "sceneglobals.h"
#include "settings.h"
#include "shaders.h"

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

bool VisBuffer::swRasterEnabled() {
  return uses64BitAtomics() && swThresholdPx() > 0.f;
  }

bool VisBuffer::enabled() {
  if(!Shaders::options().doBindless || !ClusterPagePool::enabled())
    return false;
  if(gEnabledOverride.has_value())
    return *gEnabledOverride;
  static const bool on = envOrIniEnabled("OPENGOTHIC_VISBUFFER", "visBuffer", false);
  return on;
  }

void VisBuffer::resize(uint32_t w, uint32_t h) {
  if(w==0u || h==0u)
    return;
  if(width_==w && height_==h) {
    if(uses64BitAtomics() ? !visBuf64_.isEmpty() : !visIdTex_.isEmpty())
      return;
    }
  width_  = w;
  height_ = h;
  auto& device = Resources::device();
  if(uses64BitAtomics()) {
    const size_t rawBytes = size_t(w) * size_t(h) * sizeof(uint64_t);
    const size_t alignedBytes = ((rawBytes + 15u) / 16u) * 16u;
    Resources::recycle(std::move(visBuf64_));
    visBuf64_ = device.ssbo(Tempest::Uninitialized, std::max<size_t>(alignedBytes, 16u));
    } else {
    Resources::recycle(std::move(visIdTex_));
    visIdTex_ = device.attachment(TextureFormat::R32U, w, h);
    }
  }

void VisBuffer::reset() {
  width_ = 0;
  height_ = 0;
  activeThisFrame_ = false;
  Resources::recycle(std::move(visBuf64_));
  Resources::recycle(std::move(visIdTex_));
  }

void VisBuffer::rasterizeHw(Encoder<CommandBuffer>& cmd,
                            const SceneGlobals& scene,
                            ZBuffer& zbuffer,
                            const StorageBuffer& instanceSsbo,
                            const StorageBuffer& bucketSsbo,
                            const ClusterPagePool& pool) {
  if(!activeThisFrame_ || !pool.visQueueReady() || zbuffer.w()<=0 || zbuffer.h()<=0)
    return;

  const uint32_t w = uint32_t(zbuffer.w());
  const uint32_t h = uint32_t(zbuffer.h());
  resize(w, h);

  auto& shaders = Shaders::inst();
  const bool use64 = uses64BitAtomics();
  const bool useMesh = Shaders::options().doMeshShading && !shaders.visHwRasterMesh.isEmpty();

  cmd.setDebugMarker("VisBuffer-HW");
  if(use64) {
    // Clear 64-bit visibility SSBO at full VRAM bandwidth via coalesced 128-bit stores.
    const uint32_t vec4Count = uint32_t(visBuf64_.byteSize() / 16u);
    const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
    const uint32_t groups = std::min((vec4Count + 63u) / 64u, maxGroupsX);
    struct ClearPush { uint32_t vec4Count; } clearPush = { vec4Count };
    cmd.setFramebuffer({});
    cmd.setBinding(0, visBuf64_);
    cmd.setPushData(clearPush);
    cmd.setPipeline(shaders.visClear);
    cmd.dispatch(groups);

    // Step 2.2: Compute Software Rasterizer for small/subpixel clusters (shares visBuf64_ via atomicMax).
    if(swRasterEnabled() && !shaders.visSwRaster.isEmpty()) {
      struct SwPush {
        uint32_t screenW;
        uint32_t screenH;
        uint32_t visCap;
        uint32_t pad0;
        } swPush = { w, h, pool.visPayloadCapacity(), 0u };
      cmd.setDebugMarker("VisBuffer-SW");
      cmd.setFramebuffer({});
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1, pool.visPayloadSsbo());
      cmd.setBinding(2, instanceSsbo);
      cmd.setBinding(3, pool.poolSsbo());
      cmd.setBinding(4, pool.visDrawIndirectSsbo());
      cmd.setBinding(5, pool.visIndexListsSsbo());
      cmd.setBinding(6, visBuf64_);
      cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSwRaster);
      cmd.dispatchIndirect(pool.visDrawIndirectSsbo(), 32u);
      cmd.setDebugMarker("VisBuffer-HW");
      }

    // Depth-only framebuffer (early-Z against zbuffer, ZWrite=false; vis_resolve writes gl_FragDepth).
    cmd.setFramebuffer({}, {zbuffer, Preserve, Preserve});
    } else {
    // Portable Metal / non-int64 path: native R32U attachment + hardware ZBuffer (ZWrite=true).
    cmd.setFramebuffer({{visIdTex_, Vec4(), Preserve}}, {zbuffer, Preserve, Preserve});
    }

  struct RasterPush {
    uint32_t clusterOffset;
    uint32_t screenW;
    uint32_t screenH;
    uint32_t clusterCount;
    } push = { 0u, w, h, 0u };

  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, pool.visPayloadSsbo());
  cmd.setBinding(2, instanceSsbo);
  cmd.setBinding(3, bucketSsbo);
  cmd.setBinding(4, pool.poolSsbo());
  if(use64)
    cmd.setBinding(5, visBuf64_);
  cmd.setBinding(6, pool.visIndexListsSsbo());
  cmd.setPushData(push);
  cmd.setPipeline(useMesh ? shaders.visHwRasterMesh : shaders.visHwRaster);
  if(useMesh)
    cmd.dispatchMeshIndirect(pool.visDrawIndirectSsbo(), 16u);
  else
    cmd.drawIndirect(pool.visDrawIndirectSsbo(), 0u);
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

  struct ResolvePush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t pad0;
    uint32_t pad1;
    } push = { width_, height_, 0u, 0u };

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
  if(uses64BitAtomics())
    cmd.setBinding(10, visBuf64_);
  else
    cmd.setBinding(10, visIdTex_, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.setPipeline(pso);
  cmd.draw(nullptr, 0, 3);
  }
