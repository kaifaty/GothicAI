#include "visbuffer.h"

#include <Tempest/Device>

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "clusterpagepool.h"
#include "displacement.h"
#include "drawbuckets.h"
#include "drawcommands.h"
#include "encodebatch.h"
#include "resources.h"
#include "sceneglobals.h"
#include "settings.h"
#include "shaders.h"
#include "visualobjects.h"
#include "worldview.h"

using namespace Tempest;

namespace {

std::optional<bool>  gEnabledOverride;
std::optional<bool>  gLandscapeVisBufferOverride;
std::optional<bool>  gMovableVisBufferOverride;
std::optional<bool>  gTreeVisBufferOverride;
std::optional<bool>  gNaniteVoxelsOverride;
std::optional<bool>  gAlphaTestVisBufferOverride;
std::optional<bool>  gAlphaTestEarlyRejectOverride;
std::optional<bool>  gAlphaTestSwOverride;
std::optional<float> gAlphaTestSwThresholdOverride;
std::optional<bool>  gTileBinningOverride;
std::optional<bool>  gFoliageBinOverride;
std::optional<bool>  gSurfaceBinOverride;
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

void VisBuffer::setLandscapeVisBufferOverride(std::optional<bool> overrideValue) {
  gLandscapeVisBufferOverride = overrideValue;
  }

void VisBuffer::setMovableVisBufferOverride(std::optional<bool> overrideValue) {
  gMovableVisBufferOverride = overrideValue;
  }

void VisBuffer::setTreeVisBufferOverride(std::optional<bool> overrideValue) {
  gTreeVisBufferOverride = overrideValue;
  }

void VisBuffer::setNaniteVoxelsOverride(std::optional<bool> overrideValue) {
  gNaniteVoxelsOverride = overrideValue;
  }

void VisBuffer::setAlphaTestVisBufferOverride(std::optional<bool> overrideValue) {
  gAlphaTestVisBufferOverride = overrideValue;
  }

void VisBuffer::setAlphaTestEarlyRejectOverride(std::optional<bool> overrideValue) {
  gAlphaTestEarlyRejectOverride = overrideValue;
  }

void VisBuffer::setAlphaTestSwOverride(std::optional<bool> overrideValue) {
  gAlphaTestSwOverride = overrideValue;
  }

void VisBuffer::setAlphaTestSwThresholdOverride(std::optional<float> overridePx) {
  gAlphaTestSwThresholdOverride = overridePx;
  }

void VisBuffer::setTileBinningOverride(std::optional<bool> overrideValue) {
  gTileBinningOverride = overrideValue;
  }

void VisBuffer::setFoliageBinOverride(std::optional<bool> overrideValue) {
  gFoliageBinOverride = overrideValue;
  }

void VisBuffer::setSurfaceBinOverride(std::optional<bool> overrideValue) {
  gSurfaceBinOverride = overrideValue;
  }

void VisBuffer::setSwThresholdOverride(std::optional<float> overridePx) {
  gSwThresholdOverride = overridePx;
  }

// The fine pyramid needs one 64-bit key for the triangles and the voxels.
bool VisBuffer::fineHiZEnabled() {
  static const bool on = envOrIniEnabled("JIVAT_VIS_FINE_HIZ", "visFineHiZ", ClusterPagePool::ForestPathOn);
  return on && uses64BitAtomics() && !Shaders::inst().visVoxelFine.isEmpty();
  }

bool VisBuffer::uses64BitAtomics() {
  return Resources::device().properties().bufferInt64Atomics;
  }

float VisBuffer::swThresholdPx() {
  if(gSwThresholdOverride.has_value())
    return std::max(0.f, *gSwThresholdOverride);
  static const float px = envOrIniFloat("JIVAT_VISBUFFER_SW_PX", "visBufferSwPx", 32.f);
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
  static const bool on = envOrIniEnabled("JIVAT_VISBUFFER_HIZ", "visBufferHiZ", true);
  return on;
  }

bool VisBuffer::enabled() {
  if(!Shaders::options().doBindless || !ClusterPagePool::enabled())
    return false;
  if(gEnabledOverride.has_value())
    return *gEnabledOverride;
  static const bool on = envOrIniEnabled("JIVAT_VISBUFFER", "visBuffer", true);
  return on;
  }

bool VisBuffer::landscapeVisBufferEnabled() {
  if(!enabled())
    return false;
  if(gLandscapeVisBufferOverride.has_value())
    return *gLandscapeVisBufferOverride;
  // Default off until remaster terrain density exceeds ~15M tris: on RTX 3080 1440p,
  // base-x1 (473K tris) is +0.16..+0.50 ms and base-g16 (7.58M tris) is +0.17..+0.39 ms
  // (GBuffer -1.25 ms, VSM-dynamic-overlay -0.10 ms vs VisBuffer-Resolve +0.88 ms).
  // Enable via JIVAT_LANDSCAPE_VISBUFFER=1 or [INTERNAL] landscapeVisBuffer=1.
  static const bool on = envOrIniEnabled("JIVAT_LANDSCAPE_VISBUFFER", "landscapeVisBuffer", false);
  return on;
  }

bool VisBuffer::movableVisBufferEnabled() {
  if(!enabled())
    return false;
  if(gMovableVisBufferOverride.has_value())
    return *gMovableVisBufferOverride;
  // Route dynamic/movable paged (.clod) instances through VisBuffer with exact prev-matrix motion vectors.
  // Disable via JIVAT_MOVABLE_VISBUFFER=0 or [INTERNAL] movableVisBuffer=0.
  static const bool on = envOrIniEnabled("JIVAT_MOVABLE_VISBUFFER", "movableVisBuffer", true);
  return on;
  }

bool VisBuffer::treeVisBufferEnabled() {
  if(!enabled())
    return false;
  if(gTreeVisBufferOverride.has_value())
    return *gTreeVisBufferOverride;
  static const bool on = envOrIniEnabled("JIVAT_TREE_VISBUFFER", "treeVisBuffer", true);
  return on;
  }

bool VisBuffer::naniteVoxelsEnabled() {
  if(!enabled())
    return false;
  if(gNaniteVoxelsOverride.has_value())
    return *gNaniteVoxelsOverride;
  static const bool on = envOrIniEnabled("JIVAT_NANITE_VOXELS", "naniteVoxels", true);
  return on;
  }

bool VisBuffer::alphaTestVisBufferEnabled() {
  if(!enabled())
    return false;
  if(gAlphaTestVisBufferOverride.has_value())
    return *gAlphaTestVisBufferOverride;
  static const bool on = envOrIniEnabled("JIVAT_VISBUFFER_ATEST", "visBufferAlphaTest", true);
  return on;
  }

bool VisBuffer::alphaTestEarlyRejectEnabled() {
  if(!enabled() || !alphaTestVisBufferEnabled())
    return false;
  if(gAlphaTestEarlyRejectOverride.has_value())
    return *gAlphaTestEarlyRejectOverride;
  static const bool on = envOrIniEnabled("JIVAT_VISBUFFER_ATEST_EARLY_REJECT", "visBufferAlphaTestEarlyReject", true);
  return on;
  }

bool VisBuffer::alphaTestSwEnabled() {
  if(!enabled() || !alphaTestVisBufferEnabled())
    return false;
  if(gAlphaTestSwOverride.has_value())
    return *gAlphaTestSwOverride;
  // Opt-in by default: HW AlphaTest with 6.1a pre-texture reject outperforms compute SW AlphaTest
  // on RTX 3080; enable via JIVAT_VISBUFFER_ATEST_SW=1 or [INTERNAL] visBufferAlphaTestSw=1.
  static const bool on = envOrIniEnabled("JIVAT_VISBUFFER_ATEST_SW", "visBufferAlphaTestSw", false);
  return on;
  }

float VisBuffer::alphaTestSwThresholdPx() {
  if(gAlphaTestSwThresholdOverride.has_value())
    return std::max(0.f, *gAlphaTestSwThresholdOverride);
  static const float px = envOrIniFloat("JIVAT_VISBUFFER_ATEST_SW_PX", "visBufferAlphaTestSwPx", 16.f);
  return px;
  }

float VisBuffer::effectiveAlphaTestSwThresholdPx() {
  if(!enabled() || !alphaTestVisBufferEnabled() || !alphaTestSwEnabled() || !swRasterEnabled())
    return 0.f;
  const float px = alphaTestSwThresholdPx();
  if(px <= 0.f)
    return 0.f;
  return std::min(px, uses64BitAtomics() ? 3072.f : 64.f);
  }

bool VisBuffer::tileBinningEnabled() {
  if(!enabled())
    return false;
  if(gTileBinningOverride.has_value())
    return *gTileBinningOverride;
  static const bool on = envOrIniEnabled("JIVAT_VIS_TILE_BINNING", "visTileBinning", true);
  return on;
  }

bool VisBuffer::foliageBinEnabled() {
  if(!enabled() || !tileBinningEnabled())
    return false;
  if(gFoliageBinOverride.has_value())
    return *gFoliageBinOverride;
  static const bool on = envOrIniEnabled("JIVAT_VIS_FOLIAGE_BIN", "visFoliageBin", true);
  return on;
  }

bool VisBuffer::surfaceBinEnabled() {
  if(!enabled() || !tileBinningEnabled())
    return false;
  if(gSurfaceBinOverride.has_value())
    return *gSurfaceBinOverride;
  static const bool on = envOrIniEnabled("JIVAT_VIS_SURFACE_BIN", "visSurfaceBin", true);
  return on;
  }

bool VisBuffer::hasDepthForHiZ() const {
  const bool ready = poolSnap_.valid ? poolSnap_.visQueueReady : ClusterPagePool::inst().visQueueReady();
  if(!activeThisFrame_ || !rasterizedEarlyThisFrame_ || !ready)
    return false;
  if(uses64BitAtomics())
    return !visBuf64_.isEmpty();
  return (swRasterEnabled() || naniteVoxelsEnabled()) && !visDepth32_.isEmpty();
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
  const bool needSw32 = !uses64BitAtomics() && (swRasterEnabled() || naniteVoxelsEnabled());
  if(width_==w && height_==h) {
    if(uses64BitAtomics() ? !visBuf64_.isEmpty()
                          : (!visIdTex_.isEmpty() && (!needSw32 || (!visDepth32_.isEmpty() && !visSwId32_.isEmpty()))))
      return;
    }
  Resources::recycle(std::move(tileCounts_));
  Resources::recycle(std::move(tileRefs_));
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
  tileMaxCount_             = 0;
  dispPatchCap_             = 0;
  activeThisFrame_          = false;
  rasterizedEarlyThisFrame_ = false;
  tilesClassifiedThisFrame_ = false;
  prevHiZValid_             = false;
  poolSnap_                 = {};
  resetSkinned();
  Resources::recycle(std::move(visBuf64_));
  Resources::recycle(std::move(visIdTex_));
  Resources::recycle(std::move(visDepth32_));
  Resources::recycle(std::move(visSwId32_));
  Resources::recycle(std::move(visDispPatches_));
  Resources::recycle(std::move(visDispIndexLists_));
  Resources::recycle(std::move(visDispIndirect_));
  Resources::recycle(std::move(visDispIndirectZero_));
  Resources::recycle(std::move(visDispAlloc_));
  Resources::recycle(std::move(visDispAllocZero_));
  Resources::recycle(std::move(tileCoords_));
  Resources::recycle(std::move(tileIndirect_));
  Resources::recycle(std::move(tileIndirectZero_));
  Resources::recycle(std::move(dummySsbo_));
  Resources::recycle(std::move(prevHiZ_));
  for(auto& i:fineHiZ_)
    Resources::recycle(std::move(i));
  Resources::recycle(std::move(voxelSlices_));
  Resources::recycle(std::move(largeBrickArgs_));
  Resources::recycle(std::move(largeBrickJobs_));
  Resources::recycle(std::move(tileCounts_));
  Resources::recycle(std::move(tileRefs_));
  Resources::recycle(std::move(tileJobs_));
  finePrevValid_ = false;
  }

VisBuffer::PoolBindings VisBuffer::resolvePoolBindings(const ClusterPagePool& pool) const {
  if(poolSnap_.valid && poolSnap_.ownerPool == &pool)
    return poolSnap_;
  PoolBindings pb;
  pb.ownerPool = &pool;
  if(EncodeBatchOpt::isBatchEnabled()) {
    const auto snap = pool.cullBindingsSnapshot();
    pb.pool                 = snap.pool;
    pb.visDrawIndirect      = snap.visDrawIndirect;
    pb.visDrawIndirectPass2 = snap.visDrawIndirectPass2;
    pb.visPayload           = snap.visPayload;
    pb.visIndexLists        = snap.visIndexLists;
    pb.treePoseMeta         = snap.treePoseMeta;
    pb.treePoses            = snap.treePoses;
    pb.shootData            = snap.shootData;
    pb.visPayloadCapacity   = snap.visPayloadCapacity;
    pb.visQueueReady        = snap.visQueueReady;
    } else {
    pb.pool                 = &pool.poolSsbo();
    pb.visDrawIndirect      = &pool.visDrawIndirectSsbo();
    pb.visDrawIndirectPass2 = &pool.visDrawIndirectPass2Ssbo();
    pb.visPayload           = &pool.visPayloadSsbo();
    pb.visIndexLists        = &pool.visIndexListsSsbo();
    pb.treePoseMeta         = &pool.treePoseMetaSsbo();
    pb.treePoses            = &pool.treePosesSsbo();
    pb.shootData            = &pool.shootDataSsbo();
    pb.visPayloadCapacity   = pool.visPayloadCapacity();
    pb.visQueueReady        = pool.visQueueReady();
    }
  pb.valid = true;
  return pb;
  }

void VisBuffer::beginPoolSnapshot(const ClusterPagePool& pool) {
  poolSnap_ = {};
  poolSnap_.ownerPool = &pool;
  const auto snap = pool.cullBindingsSnapshot();
  poolSnap_.pool                 = snap.pool;
  poolSnap_.visDrawIndirect      = snap.visDrawIndirect;
  poolSnap_.visDrawIndirectPass2 = snap.visDrawIndirectPass2;
  poolSnap_.visPayload           = snap.visPayload;
  poolSnap_.visIndexLists        = snap.visIndexLists;
  poolSnap_.treePoseMeta         = snap.treePoseMeta;
  poolSnap_.treePoses            = snap.treePoses;
  poolSnap_.shootData            = snap.shootData;
  poolSnap_.visPayloadCapacity   = snap.visPayloadCapacity;
  poolSnap_.visQueueReady        = snap.visQueueReady;
  poolSnap_.valid                = true;
  }

void VisBuffer::endPoolSnapshot() {
  poolSnap_ = {};
  }

void VisBuffer::ensureTileBinningBuffers() {
  const uint32_t tilesX   = (width_  + 15u) / 16u;
  const uint32_t tilesY   = (height_ + 15u) / 16u;
  const uint32_t maxTiles = std::max(1u, tilesX * tilesY);
  auto& device = Resources::device();
  if(tileIndirectZero_.isEmpty()) {
    uint32_t initInd[MaxTileBins * 4u] = {};
    for(uint32_t b = 0u; b < MaxTileBins; ++b)
      initInd[b * 4u + 0u] = 6u; // vertexCount = 6 (2 triangles per 16/32/64 tile quad), instanceCount = 0
    tileIndirectZero_ = device.ssbo(initInd, sizeof(initInd));
    tileIndirect_     = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initInd));
    }
  if(tileCoords_.isEmpty() || tileMaxCount_ < maxTiles) {
    tileMaxCount_ = maxTiles;
    Resources::recycle(std::move(tileCoords_));
    tileCoords_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(MaxTileBins) * size_t(maxTiles) * sizeof(uint32_t));
    }
  }

void VisBuffer::ensureDispQueues() {
  if(!visDispPatches_.isEmpty())
    return;
  auto& device = Resources::device();
  constexpr uint32_t DefaultPatchCap = 524288u; // 4 MiB patches + 4 MiB HW/SW lists (allocated lazily when displacement=1)
  dispPatchCap_ = DefaultPatchCap;
  // [0..3]   VkDrawIndirectCommand {192, dispHwPatchCount, 0, 0}
  // [4..7]   VkDrawMeshTasksIndirectCommandEXT {dispHwGx, dispHwGy, 1, overflowCount}
  // [8..10]  VkDispatchIndirectCommand {dispSwPatchGroupsX, 1, 1}
  // [11]     dispSwPatchCount
  // [12..15] VkDrawMeshTasksIndirectCommandEXT {dispMp4Gx, dispMp4Gy, 1, dispMp4PatchCount}
  const uint32_t initInd[16] = {
    192u, 0u, 0u, 0u,
    0u,   1u, 1u, 0u,
    0u,   1u, 1u, 0u,
    0u,   1u, 1u, 0u,
    };
  const uint32_t initAlloc[4] = { 0u, 0u, 0u, 0u };
  visDispIndirectZero_ = device.ssbo(initInd, sizeof(initInd));
  visDispIndirect_     = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initInd));
  visDispAllocZero_    = device.ssbo(initAlloc, sizeof(initAlloc));
  visDispAlloc_        = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initAlloc));
  visDispPatches_      = device.ssbo(BufferHeap::Device, Uninitialized, size_t(dispPatchCap_) * 8u);
  visDispIndexLists_   = device.ssbo(BufferHeap::Device, Uninitialized, size_t(dispPatchCap_) * 3u * sizeof(uint32_t));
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

void VisBuffer::buildFineHiZ(Encoder<CommandBuffer>& cmd, ZBuffer& zbuffer, uint32_t slice) {
  auto& shaders = Shaders::inst();
  auto& image   = fineHiZ_[fineCur_];
  // A group covers 32x32 pixels and writes one texel of mip 3.
  const uint32_t groupsX = (width_+31u)/32u, groupsY = (height_+31u)/32u;
  struct Push { uint32_t screenW, screenH, groupsX, groupsY; } push = {width_, height_, groupsX, groupsY};
  cmd.setDebugMarker("VisBuffer-FineHiZ");
  cmd.setFramebuffer({});
  cmd.setBinding(0, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, visBuf64_);
  for(uint32_t i=0; i<4u; ++i)
    cmd.setBinding(2u+i, image, Sampler::nearest(), i);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.visPyramid);
  if(slice<VoxelSlices)
    cmd.dispatchIndirect(voxelSlices_, size_t(VoxelSlices+slice)*16u); else
    cmd.dispatch(groupsX, groupsY);
  cmd.setBinding(0, image, Sampler::nearest(), 3u);
  for(uint32_t i=0; i<3u; ++i)
    cmd.setBinding(1u+i, image, Sampler::nearest(), 4u+i);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.visPyramidUpper);
  if(slice<VoxelSlices)
    cmd.dispatchIndirect(voxelSlices_, size_t(2u*VoxelSlices+slice)*16u); else
    cmd.dispatch((groupsX+15u)/16u, (groupsY+15u)/16u);
  }

void VisBuffer::rasterizeVoxels(Encoder<CommandBuffer>& cmd, const SceneGlobals& scene, ZBuffer& zbuffer,
                                const StorageBuffer& instanceSsbo, const DrawBuckets& buckets, const ClusterPagePool& pool,
                                const PoolBindings& pb, const StorageBuffer& indBuf, bool isPass2) {
  auto& shaders = Shaders::inst();
  if(!naniteVoxelsEnabled() || shaders.visVoxelRaster.isEmpty())
    return;
  static const uint32_t wanted = uint32_t(std::clamp(envOrIniFloat("JIVAT_VIS_SLICES","visSlices",4.f),1.f,float(VoxelSlices)));
  const uint32_t slices = !fineActive_ || isPass2 ? 1u : wanted;
  const bool splitLarge = fineActive_ && !pool.hasShootFields();
  if(slices>1u || splitLarge) {
    auto& device = Resources::device();
    if(voxelSlices_.isEmpty()) {
      voxelSlices_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(VoxelSlices)*3u*16u);
      largeBrickArgs_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(VoxelSlices)*32u);
      }
    // One scratch queue shared by successive slices. Overflow stays in the normal rasterizer.
    if(splitLarge && largeBrickJobs_.isEmpty()) {
      largeBrickJobs_ = device.ssbo(BufferHeap::Device, Uninitialized, 1024u*64u);
      tileJobs_ = device.ssbo(BufferHeap::Device, Uninitialized, 65536u*64u);
      }
    if(splitLarge && tileCounts_.isEmpty()) {
      // One active list and up to 32 references per 8x8 tile. Larger views
      // keep the same storage ceiling and rasterize excess references directly.
      const size_t tiles = size_t((width_+7)/8)*((height_+7)/8);
      tileCounts_ = device.ssbo(BufferHeap::Device, Uninitialized, ((tiles+2*VoxelSlices+3)/4)*16);
      tileRefs_   = device.ssbo(BufferHeap::Device, Uninitialized, (tiles+std::min<size_t>(tiles,262144)*32)*4);
      }
    struct Push { uint32_t slices, maxGroupsX, pyramidX, pyramidY; } push = {
      slices, std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x)),
      (width_+31u)/32u, (height_+31u)/32u
      };
    cmd.setDebugMarker("VisBuffer-Voxel");
    cmd.setFramebuffer({});
    cmd.setBinding(0, indBuf);
    cmd.setBinding(1, voxelSlices_);
    cmd.setBinding(2, largeBrickArgs_);
    cmd.setPushData(push);
    cmd.setPipeline(shaders.visVoxelSlices);
    cmd.dispatch(1u);
    }
  for(uint32_t slice=0; slice<slices; ++slice) {
    // The second pass finds the pyramid that culled its queue still in place.
    // A slice without voxels builds none: nothing reads it before the next build.
    if(fineActive_ && !isPass2)
      buildFineHiZ(cmd, zbuffer, slices>1u ? slice : VoxelSlices);
    cmd.setDebugMarker(isPass2 ? "VisBuffer-Voxel-P2" : "VisBuffer-Voxel");
    if(splitLarge && slice==0u)
      clearBuffer(cmd, tileCounts_);
    cmd.setFramebuffer({});
    cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1,  *pb.visPayload);
    cmd.setBinding(2,  instanceSsbo);
    cmd.setBinding(3,  *pb.pool);
    cmd.setBinding(4,  indBuf);
    cmd.setBinding(5,  *pb.visIndexLists);
    cmd.setBinding(6,  visBuf64_);
    cmd.setBinding(7,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(9,  buckets.ssbo());
    cmd.setBinding(10, *pb.treePoseMeta);
    cmd.setBinding(11, *pb.treePoses);
    cmd.setBinding(12, *pb.shootData);
    if(Shaders::options().voxelStats)
      cmd.setBinding(13, pool.voxelStatsSsbo());
    if(fineActive_)
      cmd.setBinding(14, fineHiZ_[fineCur_], Sampler::nearest(ClampMode::ClampToEdge));
    if(splitLarge) {
      cmd.setBinding(15, largeBrickArgs_);
      cmd.setBinding(16, largeBrickJobs_);
      cmd.setBinding(17, tileCounts_);
      cmd.setBinding(18, tileRefs_);
      cmd.setBinding(19, tileJobs_);
      }
    struct Push { uint32_t screenW, screenH, visCap, flags; } push = {
      width_, height_, pb.visPayloadCapacity, slice | (slices<<8u)
      };
    cmd.setPushData(push);
    cmd.setPipeline(!fineActive_ ? shaders.visVoxelRaster : pool.hasShootFields() ? shaders.visVoxelFine : shaders.visVoxelFineBricks);
    if(slices>1u)
      cmd.dispatchIndirect(voxelSlices_, size_t(slice)*16u); else
      cmd.dispatchIndirect(indBuf, 208u);
    if(splitLarge) {
      cmd.setDebugMarker("VisBuffer-Voxel-Large");
      cmd.setPipeline(shaders.visVoxelLarge);
      cmd.dispatchIndirect(largeBrickArgs_, size_t(slice)*16u);
      cmd.setDebugMarker("VisBuffer-Voxel-Tiles");
      cmd.setPipeline(shaders.visVoxelTiles);
      cmd.dispatchIndirect(largeBrickArgs_, size_t(slices+slice)*16u);
      }
    }
  }

void VisBuffer::rasterizeHw(Encoder<CommandBuffer>& cmd,
                            const SceneGlobals& scene,
                            ZBuffer& zbuffer,
                            const StorageBuffer& instanceSsbo,
                            const DrawBuckets& buckets,
                            const ClusterPagePool& pool,
                            bool isPass2) {
  const PoolBindings pb = resolvePoolBindings(pool);
  if(!activeThisFrame_ || !pb.visQueueReady || zbuffer.w()<=0 || zbuffer.h()<=0)
    return;
  rasterizedEarlyThisFrame_ = true;

  const uint32_t w = uint32_t(zbuffer.w());
  const uint32_t h = uint32_t(zbuffer.h());
  resize(w, h);

  auto& shaders      = Shaders::inst();
  const auto& bucketSsbo = buckets.ssbo();
  const bool batchOpt = EncodeBatchOpt::isBatchEnabled();
  const bool use64    = uses64BitAtomics();
  const bool useMesh  = Shaders::options().doMeshShading && !shaders.visHwRasterMesh.isEmpty();
  const auto& indBuf  = isPass2 ? *pb.visDrawIndirectPass2 : *pb.visDrawIndirect;
  const bool dispActive = Displacement::enabled() && Shaders::options().doMaterialMaps && !shaders.visDispSplit.isEmpty();
  const float swPx      = effectiveSwThresholdPx();
  // On Mesh-Shader GPUs (Vulkan), HW Mesh + hardware rasterizer/Early-Z runs displaced micro-patches
  // ~6-10x faster than 1-patch-per-WG compute SW; keep SW active when explicitly forced (> 48 px,
  // e.g. GPU HW-vs-SW parity tests) or on non-mesh backends (Metal) for tiny micro-triangles.
  const float dispSwPx  = !dispActive ? 0.f
                        : (swPx <= 0.f) ? 0.f
                        : (swPx > 48.f) ? swPx
                        : (Shaders::options().doMeshShading ? 0.f : std::min(swPx * 0.125f, 1.5f));
  const bool runDispSw  = dispActive && (!batchOpt || dispSwPx > 0.f);

  struct SwPush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t visCap;
    uint32_t pad0;
    } swPush = { w, h, pb.visPayloadCapacity, 0u };

  struct RasterPush {
    uint32_t clusterOffset;
    uint32_t screenW;
    uint32_t screenH;
    uint32_t clusterCount;
    } push = { 0u, w, h, 1u };

  // Phase 3.2: split close displaced clusters into watertight tessellated patches (SW + HW lists).
  if(dispActive) {
    ensureDispQueues();
    cmd.setDebugMarker(isPass2 ? "VisBuffer-Disp-Split-P2" : "VisBuffer-Disp-Split");
    cmd.setFramebuffer({});
    cmd.setBinding(0, visDispIndirect_);
    cmd.setBinding(1, visDispIndirectZero_);
    cmd.setPipeline(shaders.copyBuf);
    cmd.dispatchThreads(16u);
    if(!isPass2) {
      cmd.setBinding(0, visDispAlloc_);
      cmd.setBinding(1, visDispAllocZero_);
      cmd.setPipeline(shaders.copyBuf);
      cmd.dispatchThreads(4u);
      }

    const auto& devProps        = Resources::device().properties();
    const uint32_t maxGroupsX   = std::max<uint32_t>(1u, uint32_t(devProps.compute.maxGroups.x));
    const uint32_t maxMeshX     = Shaders::options().doMeshShading
                                    ? std::min<uint32_t>(std::max<uint32_t>(1u, uint32_t(devProps.meshlets.maxGroups.x)), 32768u)
                                    : dispPatchCap_;
    const bool useDispMp4 = useMesh && Displacement::multiPatchEnabled() && !shaders.visDispHwRasterMeshMp4.isEmpty();
    struct DispSplitPush {
      uint32_t screenW;
      uint32_t screenH;
      uint32_t visCap;
      uint32_t patchCap;
      float    swThresholdPx;
      float    targetPx;
      float    znear;
      uint32_t flags;
      uint32_t maxGroupsX;
      uint32_t maxMeshGroupsX;
      } splitPush = {
        w, h, pb.visPayloadCapacity, dispPatchCap_,
        dispSwPx, Displacement::targetPx(), scene.znear,
        (swRasterEnabled() ? 1u : 0u) | (useDispMp4 ? 2u : 0u), maxGroupsX, maxMeshX,
        };
    cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1,  *pb.visPayload);
    cmd.setBinding(2,  instanceSsbo);
    cmd.setBinding(3,  bucketSsbo);
    cmd.setBinding(4,  *pb.pool);
    cmd.setBinding(5,  indBuf);
    cmd.setBinding(6,  *pb.visIndexLists);
    cmd.setBinding(7,  visDispIndirect_);
    cmd.setBinding(8,  visDispAlloc_);
    cmd.setBinding(9,  visDispPatches_);
    cmd.setBinding(10, visDispIndexLists_);
    cmd.setPushData(splitPush);
    cmd.setPipeline(shaders.visDispSplit);
    cmd.dispatchIndirect(indBuf, 80u);
    }

  const SwPush dispSwPush = { w, h, dispPatchCap_, 0u };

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
      cmd.setBinding(1, *pb.visPayload);
      cmd.setBinding(2, instanceSsbo);
      cmd.setBinding(3, *pb.pool);
      cmd.setBinding(4, indBuf);
      cmd.setBinding(5, *pb.visIndexLists);
      cmd.setBinding(6, visBuf64_);
      cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(9, bucketSsbo);
      cmd.setBinding(10, *pb.treePoseMeta);
      cmd.setBinding(11, *pb.treePoses);
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSwRaster);
      cmd.dispatchIndirect(indBuf, 32u);

      if(runDispSw && !shaders.visDispSwRaster.isEmpty()) {
        cmd.setDebugMarker(isPass2 ? "VisBuffer-Disp-SW-P2" : "VisBuffer-Disp-SW");
        cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
        cmd.setBinding(1,  *pb.visPayload);
        cmd.setBinding(2,  instanceSsbo);
        cmd.setBinding(3,  bucketSsbo);
        cmd.setBinding(4,  *pb.pool);
        cmd.setBinding(5,  visDispIndirect_);
        cmd.setBinding(6,  visDispPatches_);
        cmd.setBinding(7,  visDispIndexLists_);
        cmd.setBinding(8,  visBuf64_);
        cmd.setBinding(9,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(10, buckets.orm());
        cmd.setBinding(11, Sampler::trillinear());
        cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
        cmd.setPushData(dispSwPush);
        cmd.setPipeline(shaders.visDispSwRaster);
        cmd.dispatchIndirect(visDispIndirect_, 32u);
        }
      }

    // Nanite Voxels 4x4x4 Compute Rasterizer (shares visBuf64_ via 64-bit atomicMax). With the fine pyramid
    // the triangles go first: near needles hide a good part of the crowns behind them.
    if(!fineActive_)
      rasterizeVoxels(cmd, scene, zbuffer, instanceSsbo, buckets, pool, pb, indBuf, isPass2);

    // Depth-only framebuffer (early-Z against zbuffer, ZWrite=false; vis_resolve writes gl_FragDepth).
    cmd.setDebugMarker(isPass2 ? "VisBuffer-HW-P2" : "VisBuffer-HW");
    cmd.setFramebuffer({}, {zbuffer, Preserve, Preserve});
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, *pb.visPayload);
    cmd.setBinding(2, instanceSsbo);
    cmd.setBinding(3, bucketSsbo);
    cmd.setBinding(4, *pb.pool);
    cmd.setBinding(5, visBuf64_);
    cmd.setBinding(6, *pb.visIndexLists);
    cmd.setBinding(7, *pb.treePoseMeta);
    cmd.setBinding(8, *pb.treePoses);
    cmd.setBinding(13, *pb.shootData);
    if(useMesh)
      cmd.setBinding(9, indBuf);
    cmd.setPushData(push);
    cmd.setPipeline(useMesh ? shaders.visHwRasterMesh : shaders.visHwRaster);
    if(useMesh)
      cmd.dispatchMeshIndirect(indBuf, 16u);
    else
      cmd.drawIndirect(indBuf, 0u);

    const auto& pso2 = useMesh ? shaders.visHwRasterMeshTwoSided : shaders.visHwRasterTwoSided;
    if(!pso2.isEmpty()) {
      RasterPush push2 = push;
      push2.clusterOffset = pb.visPayloadCapacity * 3u;
      push2.clusterCount  = 25u;
      cmd.setPushData(push2);
      cmd.setPipeline(pso2);
      if(useMesh)
        cmd.dispatchMeshIndirect(indBuf, 112u);
      else
        cmd.drawIndirect(indBuf, 96u);
      }

    if(dispActive && !(useMesh ? shaders.visDispHwRasterMesh : shaders.visDispHwRaster).isEmpty()) {
      cmd.setDebugMarker(isPass2 ? "VisBuffer-Disp-HW-P2" : "VisBuffer-Disp-HW");
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1, *pb.visPayload);
      cmd.setBinding(2, instanceSsbo);
      cmd.setBinding(3, bucketSsbo);
      cmd.setBinding(4, *pb.pool);
      cmd.setBinding(5, visBuf64_);
      cmd.setBinding(6, visDispIndexLists_);
      cmd.setBinding(7, visDispPatches_);
      cmd.setBinding(8, buckets.orm());
      cmd.setBinding(9, Sampler::trillinear());
      cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
      if(useMesh)
        cmd.setBinding(10, visDispIndirect_);
      cmd.setPushData(push);
      cmd.setPipeline(useMesh ? shaders.visDispHwRasterMesh : shaders.visDispHwRaster);
      if(useMesh)
        cmd.dispatchMeshIndirect(visDispIndirect_, 16u);
      else
        cmd.drawIndirect(visDispIndirect_, 0u);
      if(useMesh && Displacement::multiPatchEnabled() && !shaders.visDispHwRasterMeshMp4.isEmpty()) {
        RasterPush pushMp4 = push;
        pushMp4.clusterOffset = dispPatchCap_ * 2u;
        cmd.setPushData(pushMp4);
        cmd.setPipeline(shaders.visDispHwRasterMeshMp4);
        cmd.dispatchMeshIndirect(visDispIndirect_, 48u);
        }
      }
    if(fineActive_)
      rasterizeVoxels(cmd, scene, zbuffer, instanceSsbo, buckets, pool, pb, indBuf, isPass2);
    return;
    }

  // Portable Apple Silicon Metal / non-int64 path:
  //   1) HW writes R32U visIdTex_ + Depth32F zbuffer (ZWrite=true, LEqual) for regular + displaced HW patches.
  //   2) Portable 2-pass 32-bit Compute SW tests early-Z against zbuffer (which already includes HiZ + HW)
  //      for regular SW clusters AND displaced SW patches in unified Depth -> ID order.
  cmd.setDebugMarker("VisBuffer-HW");
  cmd.setFramebuffer({{visIdTex_, Vec4(), Preserve}}, {zbuffer, Preserve, Preserve});
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, *pb.visPayload);
  cmd.setBinding(2, instanceSsbo);
  cmd.setBinding(3, bucketSsbo);
  cmd.setBinding(4, *pb.pool);
  cmd.setBinding(6, *pb.visIndexLists);
  cmd.setBinding(7, *pb.treePoseMeta);
  cmd.setBinding(8, *pb.treePoses);
  cmd.setBinding(13, *pb.shootData);
  if(useMesh)
    cmd.setBinding(9, indBuf);
  cmd.setPushData(push);
  cmd.setPipeline(useMesh ? shaders.visHwRasterMesh : shaders.visHwRaster);
  if(useMesh)
    cmd.dispatchMeshIndirect(indBuf, 16u);
  else
    cmd.drawIndirect(indBuf, 0u);

  const auto& pso2 = useMesh ? shaders.visHwRasterMeshTwoSided : shaders.visHwRasterTwoSided;
  if(!pso2.isEmpty()) {
    RasterPush push2 = push;
    push2.clusterOffset = pb.visPayloadCapacity * 3u;
    push2.clusterCount  = 25u;
    cmd.setPushData(push2);
    cmd.setPipeline(pso2);
    if(useMesh)
      cmd.dispatchMeshIndirect(indBuf, 112u);
    else
      cmd.drawIndirect(indBuf, 96u);
    }

  if(dispActive && !(useMesh ? shaders.visDispHwRasterMesh : shaders.visDispHwRaster).isEmpty()) {
    cmd.setDebugMarker("VisBuffer-Disp-HW");
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, *pb.visPayload);
    cmd.setBinding(2, instanceSsbo);
    cmd.setBinding(3, bucketSsbo);
    cmd.setBinding(4, *pb.pool);
    cmd.setBinding(6, visDispIndexLists_);
    cmd.setBinding(7, visDispPatches_);
    cmd.setBinding(8, buckets.orm());
    cmd.setBinding(9, Sampler::trillinear());
    cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
    if(useMesh)
      cmd.setBinding(10, visDispIndirect_);
    cmd.setPushData(push);
    cmd.setPipeline(useMesh ? shaders.visDispHwRasterMesh : shaders.visDispHwRaster);
    if(useMesh)
      cmd.dispatchMeshIndirect(visDispIndirect_, 16u);
    else
      cmd.drawIndirect(visDispIndirect_, 0u);
    if(useMesh && Displacement::multiPatchEnabled() && !shaders.visDispHwRasterMeshMp4.isEmpty()) {
      RasterPush pushMp4 = push;
      pushMp4.clusterOffset = dispPatchCap_ * 2u;
      cmd.setPushData(pushMp4);
      cmd.setPipeline(shaders.visDispHwRasterMeshMp4);
      cmd.dispatchMeshIndirect(visDispIndirect_, 48u);
      }
    }

  const bool runSw32    = swRasterEnabled() && !shaders.visSwRaster32Depth.isEmpty() && !shaders.visSwRaster32Id.isEmpty();
  const bool runVoxel32 = naniteVoxelsEnabled() && !shaders.visVoxelRaster32Depth.isEmpty() && !shaders.visVoxelRaster32Id.isEmpty();
  if(runSw32 || runVoxel32) {
    cmd.setDebugMarker("VisBuffer-SW");
    clearBuffer(cmd, visDepth32_);
    clearBuffer(cmd, visSwId32_);

    // Pass 1: 32-bit atomicMax depth into visDepth32_ (regular + displaced SW patches + Nanite Voxels)
    cmd.setFramebuffer({});
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, *pb.visPayload);
    cmd.setBinding(2, instanceSsbo);
    cmd.setBinding(3, *pb.pool);
    cmd.setBinding(4, indBuf);
    cmd.setBinding(5, *pb.visIndexLists);
    cmd.setBinding(6, visDepth32_);
    cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(9, bucketSsbo);
    cmd.setBinding(10, *pb.treePoseMeta);
    cmd.setBinding(11, *pb.treePoses);
    cmd.setPushData(swPush);
    if(runSw32) {
      cmd.setPipeline(shaders.visSwRaster32Depth);
      cmd.dispatchIndirect(indBuf, 32u);
      }
    if(runVoxel32) {
      cmd.setBinding(12, *pb.shootData);
      cmd.setPipeline(shaders.visVoxelRaster32Depth);
      cmd.dispatchIndirect(indBuf, 208u);
      }

    const bool dispSw32 = runSw32 && runDispSw && !shaders.visDispSwRaster32Depth.isEmpty() && !shaders.visDispSwRaster32Id.isEmpty();
    if(dispSw32) {
      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1,  *pb.visPayload);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  bucketSsbo);
      cmd.setBinding(4,  *pb.pool);
      cmd.setBinding(5,  visDispIndirect_);
      cmd.setBinding(6,  visDispPatches_);
      cmd.setBinding(7,  visDispIndexLists_);
      cmd.setBinding(8,  visDepth32_);
      cmd.setBinding(9,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(10, buckets.orm());
      cmd.setBinding(11, Sampler::trillinear());
      cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
      cmd.setPushData(dispSwPush);
      cmd.setPipeline(shaders.visDispSwRaster32Depth);
      cmd.dispatchIndirect(visDispIndirect_, 32u);
      }

    // Pass 2: deterministic 32-bit atomicMax payload for pixels matching visDepth32_
    if(!batchOpt || dispSw32) {
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1, *pb.visPayload);
      cmd.setBinding(2, instanceSsbo);
      cmd.setBinding(3, *pb.pool);
      cmd.setBinding(4, indBuf);
      cmd.setBinding(5, *pb.visIndexLists);
      cmd.setBinding(6, visDepth32_);
      cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(9, bucketSsbo);
      cmd.setBinding(10, *pb.treePoseMeta);
      cmd.setBinding(11, *pb.treePoses);
      }
    cmd.setBinding(8, visSwId32_);
    cmd.setPushData(swPush);
    if(runSw32) {
      cmd.setPipeline(shaders.visSwRaster32Id);
      cmd.dispatchIndirect(indBuf, 32u);
      }
    if(runVoxel32) {
      cmd.setBinding(12, *pb.shootData);
      cmd.setPipeline(shaders.visVoxelRaster32Id);
      cmd.dispatchIndirect(indBuf, 208u);
      }

    if(dispSw32) {
      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1,  *pb.visPayload);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  bucketSsbo);
      cmd.setBinding(4,  *pb.pool);
      cmd.setBinding(5,  visDispIndirect_);
      cmd.setBinding(6,  visDispPatches_);
      cmd.setBinding(7,  visDispIndexLists_);
      cmd.setBinding(8,  visDepth32_);
      cmd.setBinding(9,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(10, buckets.orm());
      cmd.setBinding(11, Sampler::trillinear());
      cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
      cmd.setBinding(12, visSwId32_);
      cmd.setPushData(dispSwPush);
      cmd.setPipeline(shaders.visDispSwRaster32Id);
      cmd.dispatchIndirect(visDispIndirect_, 32u);
      }
    }
  }

void VisBuffer::rasterizeAlphaTest(Encoder<CommandBuffer>& cmd,
                                   const SceneGlobals& scene,
                                   ZBuffer& zbuffer,
                                   const StorageBuffer& instanceSsbo,
                                   const DrawBuckets& buckets,
                                   const ClusterPagePool& pool) {
  const PoolBindings pb = resolvePoolBindings(pool);
  if(!activeThisFrame_ || !pb.visQueueReady || width_==0u || height_==0u)
    return;

  auto& shaders = Shaders::inst();
  const bool batchOpt = EncodeBatchOpt::isBatchEnabled();
  const bool use64    = uses64BitAtomics();
  const bool useMesh  = Shaders::options().doMeshShading && !shaders.visHwRasterAtMesh.isEmpty();
  const auto& pso1    = useMesh ? shaders.visHwRasterAtMesh : shaders.visHwRasterAt;
  const auto& pso2    = useMesh ? shaders.visHwRasterAtMeshTwoSided : shaders.visHwRasterAtTwoSided;
  if(pso1.isEmpty())
    return;

  const auto& indBuf = *pb.visDrawIndirect;
  const bool swActive32 = !use64 && (swRasterEnabled() || naniteVoxelsEnabled()) && !visDepth32_.isEmpty() && !visSwId32_.isEmpty();
  const uint32_t flagBits = (swActive32 ? 256u : 0u) |
                            (Shaders::options().doMaterialMaps ? 512u : 0u) |
                            (alphaTestEarlyRejectEnabled() ? 1024u : 0u);
  struct RasterPush {
    uint32_t clusterOffset;
    uint32_t screenW;
    uint32_t screenH;
    uint32_t clusterCount;
    } push1 = { pb.visPayloadCapacity * 4u, width_, height_, 33u | flagBits };

  cmd.setDebugMarker("VisBuffer-HW-AlphaTest");
  if(use64) {
    cmd.setFramebuffer({}, {zbuffer, Tempest::Readonly});
    } else {
    cmd.setFramebuffer({{visIdTex_, Tempest::Preserve, Tempest::Preserve}},
                       {zbuffer, Tempest::Preserve, Tempest::Preserve});
    }
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, *pb.visPayload);
  cmd.setBinding(2, instanceSsbo);
  cmd.setBinding(3, buckets.ssbo());
  cmd.setBinding(4, *pb.pool);
  cmd.setBinding(5, use64 ? visBuf64_ : (swActive32 ? visDepth32_ : dummySsbo_));
  cmd.setBinding(6, *pb.visIndexLists);
  cmd.setBinding(7, *pb.treePoseMeta);
  cmd.setBinding(8, *pb.treePoses);
  cmd.setBinding(13, *pb.shootData);
  if(useMesh)
    cmd.setBinding(9, indBuf);
  cmd.setBinding(10, buckets.textures());
  cmd.setBinding(11, Sampler::anisotrophy());
  if(use64)
    cmd.setBinding(12, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
  else
    cmd.setBinding(12, swActive32 ? visSwId32_ : dummySsbo_);

  cmd.setPushData(push1);
  cmd.setPipeline(pso1);
  if(useMesh)
    cmd.dispatchMeshIndirect(indBuf, 144u);
  else
    cmd.drawIndirect(indBuf, 128u);

  if(!pso2.isEmpty()) {
    RasterPush push2 = push1;
    push2.clusterOffset = pb.visPayloadCapacity * 5u;
    push2.clusterCount  = 41u | flagBits;
    cmd.setPushData(push2);
    cmd.setPipeline(pso2);
    if(useMesh)
      cmd.dispatchMeshIndirect(indBuf, 176u);
    else
      cmd.drawIndirect(indBuf, 160u);
    }

  cmd.setFramebuffer({});

  const bool swAtReady = use64
                           ? !shaders.visSwRasterAt.isEmpty()
                           : (swActive32 && !shaders.visSwRasterAt32Depth.isEmpty() && !shaders.visSwRasterAt32Id.isEmpty());
  if(effectiveAlphaTestSwThresholdPx() > 0.f && swAtReady) {
    struct SwPush {
      uint32_t screenW;
      uint32_t screenH;
      uint32_t visCap;
      uint32_t flags;
      } swPush = { width_, height_, pb.visPayloadCapacity, Shaders::options().doMaterialMaps ? 1u : 0u };

    cmd.setDebugMarker("VisBuffer-SW-AlphaTest");
    if(use64) {
      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1,  *pb.visPayload);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  *pb.pool);
      cmd.setBinding(4,  indBuf);
      cmd.setBinding(5,  *pb.visIndexLists);
      cmd.setBinding(6,  visBuf64_);
      cmd.setBinding(7,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(9,  buckets.ssbo());
      cmd.setBinding(10, *pb.treePoseMeta);
      cmd.setBinding(11, *pb.treePoses);
      cmd.setBinding(12, buckets.textures());
      cmd.setBinding(13, Sampler::anisotrophy());
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSwRasterAt);
      cmd.dispatchIndirect(indBuf, 192u);
      } else {
      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1,  *pb.visPayload);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  *pb.pool);
      cmd.setBinding(4,  indBuf);
      cmd.setBinding(5,  *pb.visIndexLists);
      cmd.setBinding(6,  visDepth32_);
      cmd.setBinding(7,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(8,  visSwId32_);
      cmd.setBinding(9,  buckets.ssbo());
      cmd.setBinding(10, *pb.treePoseMeta);
      cmd.setBinding(11, *pb.treePoses);
      cmd.setBinding(12, buckets.textures());
      cmd.setBinding(13, Sampler::anisotrophy());
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSwRasterAt32Depth);
      cmd.dispatchIndirect(indBuf, 192u);

      if(!batchOpt) {
        cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
        cmd.setBinding(1,  *pb.visPayload);
        cmd.setBinding(2,  instanceSsbo);
        cmd.setBinding(3,  *pb.pool);
        cmd.setBinding(4,  indBuf);
        cmd.setBinding(5,  *pb.visIndexLists);
        cmd.setBinding(6,  visDepth32_);
        cmd.setBinding(7,  zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(8,  visSwId32_);
        cmd.setBinding(9,  buckets.ssbo());
        cmd.setBinding(10, *pb.treePoseMeta);
        cmd.setBinding(11, *pb.treePoses);
        cmd.setBinding(12, buckets.textures());
        cmd.setBinding(13, Sampler::anisotrophy());
        }
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSwRasterAt32Id);
      cmd.dispatchIndirect(indBuf, 192u);
      }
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
  const auto& instSsbo = view.visualObjects().instanceSsbo();
  const auto& buckets  = view.drawBuckets();

  // Only 64-bit Vulkan runs prevHiZ 2-pass reprojection (single atomicMax resolves HW+SW across Pass 1 & 2);
  // Metal 32-bit runs 1-pass HW -> SW -> enriched Hi-Z (zero HW-vs-SW ordering ambiguity).
  resize(uint32_t(zbuffer.w()), uint32_t(zbuffer.h()));
  // Its builds, up to six a frame, pay off only where voxels are drawn.
  fineActive_ = fineHiZEnabled() && pool.hasVoxels();
  if(fineActive_) {
    uint32_t w = 1u, h = 1u;
    while(w<width_)  w *= 2u;
    while(h<height_) h *= 2u;
    // Mips 0..6 are used, so the smaller side keeps at least 64 texels.
    w = std::max(w/4u, 256u);
    h = std::max(h/4u, 256u);
    for(auto& i:fineHiZ_)
      if(i.isEmpty() || uint32_t(i.w())!=w || uint32_t(i.h())!=h) {
        Resources::recycle(std::move(i));
        i = Resources::device().image2d(TextureFormat::R32F, w, h, true);
        finePrevValid_ = false;
        }
    }
  const bool finePrev = fineActive_ && continuousCamera && finePrevValid_;
  const bool usePrev = fineActive_ ? finePrev :
                       (uses64BitAtomics() && continuousCamera && prevHiZValid() &&
                        uint32_t(prevHiZ_.w())==hiZW && uint32_t(prevHiZ_.h())==hiZH);
  const Texture2d* prevTex = usePrev ? &textureCast<const Texture2d&>(prevHiZ_) : nullptr;
  if(fineActive_)
    prevTex = finePrev ? &textureCast<const Texture2d&>(fineHiZ_[fineCur_^1u]) : nullptr;

  cmd.setDebugMarker("VisBuffer-Cull-P1");
  cmds.cullVisBufferPass1(cmd, prevTex);
  PoolSnapshotScope snapScope(*this, pool, EncodeBatchOpt::isBatchEnabled());
  if(!(poolSnap_.valid ? poolSnap_.visQueueReady : pool.visQueueReady())) {
    prevHiZValid_  = false;
    finePrevValid_ = false;
    return;
    }
  rasterizeHw(cmd, view.sceneGlobals(), zbuffer, instSsbo, buckets, pool, false);
  rasterizedEarlyThisFrame_ = true;

  // Rebuild current-frame hiz.hiZ directly from min(zbuffer, visBuf64/visDepth32).
  buildHiZFn(nullptr);

  if(usePrev) {
    // Pass 2: re-test prevHiZ-occluded candidates against enriched current-frame hiz.hiZ and rasterize disoccluded clusters.
    if(fineActive_)
      buildFineHiZ(cmd, zbuffer);
    cmds.cullVisBufferPass2(cmd, fineActive_ ? &textureCast<const Texture2d&>(fineHiZ_[fineCur_]) : nullptr);
    rasterizeHw(cmd, view.sceneGlobals(), zbuffer, instSsbo, buckets, pool, true);
    }

  if(fineActive_) {
    buildFineHiZ(cmd, zbuffer);
    fineCur_      ^= 1u;
    finePrevValid_ = true;
    prevHiZValid_  = false;
    } else
  if(uses64BitAtomics()) {
    finePrevValid_ = false;
    // Capture final Pass 1 + Pass 2 + Landscape opaque Hi-Z for next frame's Pass-1 reprojection.
    auto& prevImg = ensurePrevHiZ(hiZW, hiZH);
    buildHiZFn(&prevImg);
    prevHiZValid_ = true;
    }

  // Late AlphaTest (including BK_HASHED_ALPHA) raster runs strictly AFTER both current-frame hiz.hiZ
  // and next-frame prevHiZ_ are built so stochastic TAA-dithered cards can never falsely occlude
  // geometry behind them. Both Pass-1 and Pass-2 AlphaTest clusters coalesce into visDrawIndirect[32..47].
  rasterizeAlphaTest(cmd, view.sceneGlobals(), zbuffer, instSsbo, buckets, pool);
  }

void VisBuffer::classifyTiles(Encoder<CommandBuffer>& cmd,
                              const SceneGlobals& scene,
                              const DrawBuckets& buckets,
                              const ClusterPagePool& pool) {
  tilesClassifiedThisFrame_ = false;
  const PoolBindings pb = resolvePoolBindings(pool);
  const bool hasStatic  = rasterizedEarlyThisFrame_ && pb.visQueueReady;
  if(!activeThisFrame_ || !tileBinningEnabled() || (!hasStatic && !rasterizedSkinnedThisFrame_) || width_==0u || height_==0u)
    return;
  auto& shaders = Shaders::inst();
  if(shaders.visTileClassify.isEmpty() || shaders.visResolveTileLight.isEmpty() ||
     shaders.visResolveTileHeavy.isEmpty() || shaders.visResolveTileLandscape.isEmpty())
    return;

  ensureTileBinningBuffers();
  const bool     use64            = uses64BitAtomics();
  const bool     swActive32       = !use64 && (swRasterEnabled() || naniteVoxelsEnabled()) && !visDepth32_.isEmpty() && !visSwId32_.isEmpty();
  const bool     foliageBinActive = foliageBinEnabled() && !shaders.visResolveTileFoliage.isEmpty();
  const bool     surfaceBinActive = surfaceBinEnabled() && !shaders.visResolveTileSurface.isEmpty();
  const uint32_t flags            = (swActive32 ? 1u : 0u) |
                                    (Displacement::enabled() ? 2u : 0u) |
                                    (foliageBinActive ? 4u : 0u) |
                                    (surfaceBinActive ? 8u : 0u) |
                                    (!shaders.visResolveTileRelief.isEmpty() ? 16u : 0u);
  const uint32_t groupsX    = (width_  + 63u) / 64u;
  const uint32_t groupsY    = (height_ + 63u) / 64u;

  cmd.setDebugMarker("VisBuffer-TileClassify");
  cmd.setFramebuffer({});
  cmd.setBinding(0, tileIndirect_);
  cmd.setBinding(1, tileIndirectZero_);
  cmd.setPipeline(shaders.copyBuf);
  cmd.dispatchThreads(MaxTileBins * 4u);

  struct ClassifyPush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t flags;
    uint32_t maxTiles;
    } push = { width_, height_, flags, tileMaxCount_ };

  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, hasStatic ? *pb.visPayload : dummySsbo_);
  cmd.setBinding(2, buckets.ssbo());
  if(use64) {
    cmd.setBinding(3, visBuf64_);
    } else {
    cmd.setBinding(3, visIdTex_, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(4, swActive32 ? visDepth32_ : dummySsbo_);
    cmd.setBinding(5, swActive32 ? visSwId32_  : dummySsbo_);
    }
  cmd.setBinding(6, tileCoords_);
  cmd.setBinding(7, tileIndirect_);
  cmd.setBinding(8, !visDispPatches_.isEmpty() ? visDispPatches_ : dummySsbo_);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.visTileClassify);
  cmd.dispatch(size_t(groupsX), size_t(groupsY), 1u);
  tilesClassifiedThisFrame_ = true;
  }

void VisBuffer::resolve(Encoder<CommandBuffer>& cmd,
                        const SceneGlobals& scene,
                        const DrawBuckets& buckets,
                        const StorageBuffer& instanceSsbo,
                        const StorageBuffer& instancePrevSsbo,
                        const ClusterPagePool& pool,
                        bool withHistoryOwner) {
  const PoolBindings pb = resolvePoolBindings(pool);
  const bool hasStatic  = rasterizedEarlyThisFrame_ && pb.visQueueReady;
  if(!activeThisFrame_ || (!hasStatic && !rasterizedSkinnedThisFrame_) || width_==0u || height_==0u)
    return;

  auto& shaders = Shaders::inst();
  const bool useBinned = tilesClassifiedThisFrame_ && tileBinningEnabled() &&
                         !shaders.visResolveTileLight.isEmpty() && !shaders.visResolveTileHeavy.isEmpty() &&
                         !shaders.visResolveTileLandscape.isEmpty();

  if(!hasStatic) {
    if(rasterizedSkinnedThisFrame_)
      resolveSkinned(cmd, scene, buckets, withHistoryOwner, useBinned);
    return;
    }

  const bool use64      = uses64BitAtomics();
  const bool swActive32 = !use64 && (swRasterEnabled() || naniteVoxelsEnabled()) && !visDepth32_.isEmpty() && !visSwId32_.isEmpty();
  const uint32_t resolveFlags = (swActive32 ? 1u : 0u) | (Displacement::enabled() ? 2u : 0u);
  struct ResolvePush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t flags;
    uint32_t tileOffset;
    } push = { width_, height_, resolveFlags, 0u };

  cmd.setDebugMarker("VisBuffer-Resolve");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, *pb.visPayload);
  cmd.setBinding(2, instanceSsbo);
  cmd.setBinding(3, buckets.ssbo());
  cmd.setBinding(4, instancePrevSsbo);
  cmd.setBinding(5, *pb.pool);
  cmd.setBinding(19, *pb.shootData);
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

  if(useBinned) {
    const auto& psoLight = (withHistoryOwner && !shaders.visResolveTileLightHist.isEmpty())
                               ? shaders.visResolveTileLightHist
                               : shaders.visResolveTileLight;
    const auto& psoHeavy = (withHistoryOwner && !shaders.visResolveTileHeavyHist.isEmpty())
                               ? shaders.visResolveTileHeavyHist
                               : shaders.visResolveTileHeavy;
    const auto& psoFol   = (withHistoryOwner && !shaders.visResolveTileFoliageHist.isEmpty())
                               ? shaders.visResolveTileFoliageHist
                               : shaders.visResolveTileFoliage;
    const auto& psoLnd   = (withHistoryOwner && !shaders.visResolveTileLandscapeHist.isEmpty())
                               ? shaders.visResolveTileLandscapeHist
                               : shaders.visResolveTileLandscape;
    const auto& psoSurf  = (withHistoryOwner && !shaders.visResolveTileSurfaceHist.isEmpty())
                               ? shaders.visResolveTileSurfaceHist
                               : shaders.visResolveTileSurface;
    const auto& psoRel   = (withHistoryOwner && !shaders.visResolveTileReliefHist.isEmpty())
                               ? shaders.visResolveTileReliefHist
                               : shaders.visResolveTileRelief;
    const bool foliageBinActive = foliageBinEnabled() && !shaders.visResolveTileFoliage.isEmpty() && !psoFol.isEmpty();
    const bool surfaceBinActive = surfaceBinEnabled() && !shaders.visResolveTileSurface.isEmpty() && !psoSurf.isEmpty();
    cmd.setBinding(18, tileCoords_);

    // Bin 0: TILE_LIGHT (low-VGPR rigid/static objects & plain architectural landscape + SpecularAA + motion).
    push.tileOffset = 0u;
    cmd.setPushData(push);
    cmd.setPipeline(psoLight);
    cmd.drawIndirect(tileIndirect_, 0u);

    // Bin 4: TILE_SURFACE (buildings/walls/cobblestones: antitile, triplanar proj, POM, window/hearth emissive;
    // zero tree/voxel/displacement VGPRs and no bindings 13..15 required).
    if(surfaceBinActive) {
      push.tileOffset = tileMaxCount_ * 4u;
      cmd.setPushData(push);
      cmd.setPipeline(psoSurf);
      cmd.drawIndirect(tileIndirect_, 64u);
      }

    cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
    if(Shaders::options().doMaterialMaps)
      cmd.setBinding(13, !visDispPatches_.isEmpty() ? visDispPatches_ : dummySsbo_);
    // Bin 6: TILE_RELIEF (displacement & projected relief: SURFACE plus displacement, zero tree/voxel VGPRs).
    if(!psoRel.isEmpty()) {
      push.tileOffset = tileMaxCount_ * 6u;
      cmd.setPushData(push);
      cmd.setPipeline(psoRel);
      cmd.drawIndirect(tileIndirect_, 96u);
      }

    // Bin 1: TILE_HEAVY (rare materials that need the tree and the surface or displacement code / fallback tiles).
    cmd.setBinding(14, *pb.treePoseMeta);
    cmd.setBinding(15, *pb.treePoses);
    push.tileOffset = tileMaxCount_;
    cmd.setPushData(push);
    cmd.setPipeline(psoHeavy);
    cmd.drawIndirect(tileIndirect_, 16u);

    // Bin 3: TILE_FOLIAGE (rigged tree wind, foliage translucency, crown, SSS, AlphaTest; reuses bindings 14 & 15).
    if(foliageBinActive) {
      push.tileOffset = tileMaxCount_ * 3u;
      cmd.setPushData(push);
      cmd.setPipeline(psoFol);
      cmd.drawIndirect(tileIndirect_, 48u);
      }

    // Bin 2: TILE_LANDSCAPE (natural terrain height-blend & grass/track; zero object/disp/tree/pom/antitile/proj VGPRs).
    if(Shaders::options().doMaterialMaps)
      cmd.setBinding(17, scene.grassBorder != nullptr ? *scene.grassBorder : scene.grassBorderNone);
    push.tileOffset = tileMaxCount_ * 2u;
    cmd.setPushData(push);
    cmd.setPipeline(psoLnd);
    cmd.drawIndirect(tileIndirect_, 32u);
    if(rasterizedSkinnedThisFrame_)
      resolveSkinned(cmd, scene, buckets, withHistoryOwner, true);
    return;
    }

  const auto& pso = (withHistoryOwner && !shaders.visResolveHist.isEmpty())
                        ? shaders.visResolveHist
                        : shaders.visResolve;
  if(pso.isEmpty()) {
    if(rasterizedSkinnedThisFrame_)
      resolveSkinned(cmd, scene, buckets, withHistoryOwner, false);
    return;
    }
  if(Shaders::options().doMaterialMaps)
    cmd.setBinding(13, !visDispPatches_.isEmpty() ? visDispPatches_ : dummySsbo_);
  cmd.setBinding(14, *pb.treePoseMeta);
  cmd.setBinding(15, *pb.treePoses);
  cmd.setBinding(16, scene.landscapeSeams != nullptr ? *scene.landscapeSeams : scene.landscapeSeamsNone);
  if(Shaders::options().doMaterialMaps)
    cmd.setBinding(17, scene.grassBorder != nullptr ? *scene.grassBorder : scene.grassBorderNone);
  cmd.setPushData(push);
  cmd.setPipeline(pso);
  cmd.draw(nullptr, 0, 3);
  if(rasterizedSkinnedThisFrame_)
    resolveSkinned(cmd, scene, buckets, withHistoryOwner, false);
  }
