#include "visbuffer.h"

#include <Tempest/Device>

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "drawbuckets.h"
#include "resources.h"
#include "sceneglobals.h"
#include "settings.h"
#include "shaders.h"

using namespace Tempest;

namespace {

std::optional<bool> gSkinVisBufferOverride;

bool parseSkinBoolFlag(const char* value, bool& out) {
  if(value == nullptr || *value == '\0')
    return false;
  const std::string_view v(value);
  if(v == "1" || v == "true" || v == "on" || v == "yes") {
    out = true;
    return true;
    }
  if(v == "0" || v == "false" || v == "off" || v == "no") {
    out = false;
    return true;
    }
  return false;
  }

bool envOrIniSkinEnabled(const char* env, const char* setting, bool defVal) {
  bool parsed = defVal;
  if(parseSkinBoolFlag(std::getenv(env), parsed))
    return parsed;
  if(Settings::exists() && Settings::has("INTERNAL", setting))
    return Settings::getI("INTERNAL", setting) != 0;
  return defVal;
  }

uint32_t nextPow2Clamped(uint32_t v, uint32_t lo, uint32_t hi) {
  uint32_t cap = std::max(lo, 1u);
  while(cap < v && cap < hi)
    cap <<= 1u;
  return std::min(cap, hi);
  }

} // namespace

void VisBuffer::setSkinVisBufferOverride(std::optional<bool> overrideValue) {
  gSkinVisBufferOverride = overrideValue;
  }

bool VisBuffer::skinVisBufferEnabled() {
  if(!enabled())
    return false;
  if(gSkinVisBufferOverride.has_value())
    return *gSkinVisBufferOverride;
  // Route bindless opaque DrawCommands::Animated (NPCs & monsters) through transient GPU-skinned
  // VisBuffer (vis_skin_prepare -> vis_skin_deform -> hybrid HW/SW raster -> Bin 5 vis_resolve_skinned).
  // Disable via OPENGOTHIC_SKIN_VISBUFFER=0 or [INTERNAL] skinVisBuffer=0.
  static const bool on = envOrIniSkinEnabled("OPENGOTHIC_SKIN_VISBUFFER", "skinVisBuffer", true);
  return on;
  }

void VisBuffer::resetSkinned() {
  skinClusterCap_             = 0u;
  skinCmdCap_                 = 0u;
  rasterizedSkinnedThisFrame_ = false;
  lastSkinCmds_.clear();
  Resources::recycle(std::move(skinnedClusters_));
  Resources::recycle(std::move(skinnedVerts_));
  Resources::recycle(std::move(skinHwList_));
  Resources::recycle(std::move(skinSwList_));
  Resources::recycle(std::move(skinCmdsGpu_));
  Resources::recycle(std::move(skinCmdRanges_));
  Resources::recycle(std::move(skinDrawInd_));
  }

void VisBuffer::ensureSkinnedBuffers(Encoder<CommandBuffer>& cmd,
                                     const std::vector<SkinnedVisCmd>& skinCmds,
                                     uint32_t totalMaxClusters) {
  auto& device = Resources::device();

  const uint32_t desiredClusters = nextPow2Clamped(totalMaxClusters, 256u, MaxSkinnedClusters);
  if(skinnedClusters_.isEmpty() || skinClusterCap_ < desiredClusters) {
    skinClusterCap_ = desiredClusters;
    Resources::recycle(std::move(skinnedClusters_));
    Resources::recycle(std::move(skinnedVerts_));
    Resources::recycle(std::move(skinHwList_));
    Resources::recycle(std::move(skinSwList_));
    skinnedClusters_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(skinClusterCap_) * 16u);
    skinnedVerts_    = device.ssbo(BufferHeap::Device, Uninitialized, size_t(skinClusterCap_) * 64u * 32u);
    skinHwList_      = device.ssbo(BufferHeap::Device, Uninitialized, size_t(skinClusterCap_) * sizeof(uint32_t));
    skinSwList_      = device.ssbo(BufferHeap::Device, Uninitialized, size_t(skinClusterCap_) * sizeof(uint32_t));
    }

  if(skinDrawInd_.isEmpty()) {
    const uint32_t zeroInd[16] = {};
    skinDrawInd_ = device.ssbo(zeroInd, sizeof(zeroInd));
    }

  const uint32_t cmdCount = uint32_t(skinCmds.size());
  const bool needResizeCmd = skinCmdsGpu_.isEmpty() || skinCmdCap_ < cmdCount;
  if(needResizeCmd) {
    skinCmdCap_ = nextPow2Clamped(cmdCount, 16u, 4096u);
    Resources::recycle(std::move(skinCmdsGpu_));
    Resources::recycle(std::move(skinCmdRanges_));
    skinCmdsGpu_   = device.ssbo(BufferHeap::Device, Uninitialized, size_t(skinCmdCap_) * sizeof(SkinnedVisCmd));
    skinCmdRanges_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(skinCmdCap_) * 16u);
    lastSkinCmds_.clear();
    }

  if(needResizeCmd || lastSkinCmds_ != skinCmds) {
    lastSkinCmds_ = skinCmds;
    auto staging  = device.ssbo(BufferHeap::Upload, skinCmds.data(), skinCmds.size() * sizeof(SkinnedVisCmd));
    cmd.setFramebuffer({});
    cmd.setBinding(0, skinCmdsGpu_);
    cmd.setBinding(1, staging);
    cmd.setPipeline(Shaders::inst().copyBuf);
    cmd.dispatchThreads(skinCmds.size() * (sizeof(SkinnedVisCmd) / sizeof(uint32_t)));
    Resources::recycle(std::move(staging));
    }
  }

bool VisBuffer::rasterizeSkinned(Encoder<CommandBuffer>& cmd,
                                 const SceneGlobals& scene,
                                 ZBuffer& zbuffer,
                                 const StorageBuffer& instanceSsbo,
                                 const StorageBuffer& instancePrevSsbo,
                                 const DrawBuckets& buckets,
                                 const StorageBuffer& mainIndirect,
                                 const StorageBuffer& mainPayload,
                                 const std::vector<SkinnedVisCmd>& skinCmds,
                                 uint32_t totalMaxClusters) {
  rasterizedSkinnedThisFrame_ = false;
  if(!activeThisFrame_ || !skinVisBufferEnabled() || skinCmds.empty() || totalMaxClusters == 0u ||
     mainIndirect.isEmpty() || mainPayload.isEmpty() || zbuffer.w() <= 0 || zbuffer.h() <= 0)
    return false;

  auto& shaders = Shaders::inst();
  const bool use64   = uses64BitAtomics();
  const bool useMesh = Shaders::options().doMeshShading && !shaders.visSkinHwMesh.isEmpty();
  const auto& hwPso  = useMesh ? shaders.visSkinHwMesh : shaders.visSkinHw;
  if(shaders.visSkinPrepare.isEmpty() || shaders.visSkinDeform.isEmpty() || hwPso.isEmpty())
    return false;

  const uint32_t w = uint32_t(zbuffer.w());
  const uint32_t h = uint32_t(zbuffer.h());
  resize(w, h);
  ensureSkinnedBuffers(cmd, skinCmds, totalMaxClusters);

  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const bool     swEnabled  = swRasterEnabled();
  const float    swPx       = effectiveSwThresholdPx();
  const bool     swActive32 = !use64 && (swEnabled || naniteVoxelsEnabled()) && !visDepth32_.isEmpty() && !visSwId32_.isEmpty();

  // If no static/movable paged VisBuffer ran earlier this frame (e.g. NPC-only scene/test), clear the VisBuffer now.
  if(!rasterizedEarlyThisFrame_) {
    if(use64) {
      cmd.setDebugMarker("VisBuffer-Clear");
      clearBuffer(cmd, visBuf64_);
      } else if(swActive32) {
      clearBuffer(cmd, visDepth32_);
      clearBuffer(cmd, visSwId32_);
      }
    }

  // Pass 1: Prefix-sum over visible Hi-Z-culled Animated DrawCmds (zero CPU readback).
  cmd.setDebugMarker("VisBuffer-Skin-Deform");
  cmd.setFramebuffer({});
  struct PreparePush {
    uint32_t cmdCount;
    uint32_t maxSkinClusters;
    uint32_t maxGroupsX;
    uint32_t pad0;
    } prepPush = { uint32_t(skinCmds.size()), skinClusterCap_, maxGroupsX, 0u };
  cmd.setBinding(0, mainIndirect);
  cmd.setBinding(1, skinCmdsGpu_);
  cmd.setBinding(2, skinCmdRanges_);
  cmd.setBinding(3, skinDrawInd_);
  cmd.setPushData(prepPush);
  cmd.setPipeline(shaders.visSkinPrepare);
  cmd.dispatch(1u);

  // Pass 2: 64-lane compute DQS/LBS skinning + compact 32-byte vertex cache + HW/SW screen-AABB routing.
  struct DeformPush {
    uint32_t cmdCount;
    uint32_t screenW;
    uint32_t screenH;
    float    swThresholdPx;
    uint32_t maxGroupsX;
    uint32_t pad0;
    uint32_t pad1;
    uint32_t pad2;
    } deformPush = { uint32_t(skinCmds.size()), w, h, swPx, maxGroupsX, 0u, 0u, 0u };
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1,  mainPayload);
  cmd.setBinding(2,  skinCmdRanges_);
  cmd.setBinding(3,  instanceSsbo);
  cmd.setBinding(4,  instancePrevSsbo);
  cmd.setBinding(5,  buckets.ibo());
  cmd.setBinding(6,  buckets.vbo());
  cmd.setBinding(7,  skinnedClusters_);
  cmd.setBinding(8,  skinnedVerts_);
  cmd.setBinding(9,  skinDrawInd_);
  cmd.setBinding(10, skinHwList_);
  cmd.setBinding(11, skinSwList_);
  cmd.setPushData(deformPush);
  cmd.setPipeline(shaders.visSkinDeform);
  cmd.dispatchIndirect(skinDrawInd_, 0u);

  // Pass 3: HW Mesh/Vertex rasterization of pre-skinned near/large NPC clusters.
  cmd.setDebugMarker("VisBuffer-Skin-HW");
  if(use64) {
    cmd.setFramebuffer({}, {zbuffer, Preserve, Preserve});
    } else if(rasterizedEarlyThisFrame_) {
    cmd.setFramebuffer({{visIdTex_, Preserve, Preserve}}, {zbuffer, Preserve, Preserve});
    } else {
    cmd.setFramebuffer({{visIdTex_, Vec4(), Preserve}}, {zbuffer, Preserve, Preserve});
    }

  struct RasterPush {
    uint32_t clusterOffset;
    uint32_t screenW;
    uint32_t screenH;
    uint32_t clusterCount; // low 8 bits: skinDrawInd word 11 (hwCount); bit 8: swActive32 (Metal)
    } hwPush = { 0u, w, h, 11u | (swActive32 ? 256u : 0u) };
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, skinnedClusters_);
  cmd.setBinding(2, skinnedVerts_);
  cmd.setBinding(3, skinHwList_);
  cmd.setBinding(4, buckets.ibo());
  cmd.setBinding(5, use64 ? visBuf64_ : (swActive32 ? visDepth32_ : dummySsbo_));
  if(useMesh)
    cmd.setBinding(9, skinDrawInd_);
  if(!use64)
    cmd.setBinding(12, swActive32 ? visSwId32_ : dummySsbo_);
  cmd.setPushData(hwPush);
  cmd.setPipeline(hwPso);
  if(useMesh)
    cmd.dispatchMeshIndirect(skinDrawInd_, 32u);
  else
    cmd.drawIndirect(skinDrawInd_, 16u);

  cmd.setFramebuffer({});

  // Pass 4: Compute SW rasterization of small/distant NPC clusters (<= swThresholdPx).
  const bool runSw = swEnabled &&
                     (use64 ? !shaders.visSkinSw.isEmpty()
                            : (swActive32 && !shaders.visSkinSw32Depth.isEmpty() && !shaders.visSkinSw32Id.isEmpty()));
  if(runSw) {
    cmd.setDebugMarker("VisBuffer-Skin-SW");
    struct SwPush {
      uint32_t screenW;
      uint32_t screenH;
      uint32_t pad0;
      uint32_t pad1;
      } swPush = { w, h, 0u, 0u };
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, skinnedClusters_);
    cmd.setBinding(2, skinnedVerts_);
    cmd.setBinding(3, skinDrawInd_);
    cmd.setBinding(4, skinSwList_);
    cmd.setBinding(5, buckets.ibo());
    cmd.setBinding(6, use64 ? visBuf64_ : visDepth32_);
    cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setPushData(swPush);
    if(use64) {
      cmd.setPipeline(shaders.visSkinSw);
      cmd.dispatchIndirect(skinDrawInd_, 48u);
      } else {
      cmd.setPipeline(shaders.visSkinSw32Depth);
      cmd.dispatchIndirect(skinDrawInd_, 48u);

      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(1, skinnedClusters_);
      cmd.setBinding(2, skinnedVerts_);
      cmd.setBinding(3, skinDrawInd_);
      cmd.setBinding(4, skinSwList_);
      cmd.setBinding(5, buckets.ibo());
      cmd.setBinding(6, visDepth32_);
      cmd.setBinding(7, zbuffer, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(8, visSwId32_);
      cmd.setPushData(swPush);
      cmd.setPipeline(shaders.visSkinSw32Id);
      cmd.dispatchIndirect(skinDrawInd_, 48u);
      }
    }

  rasterizedSkinnedThisFrame_ = true;
  return true;
  }

void VisBuffer::resolveSkinned(Encoder<CommandBuffer>& cmd,
                               const SceneGlobals& scene,
                               const DrawBuckets& buckets,
                               bool withHistoryOwner,
                               bool useBinned) {
  auto& shaders = Shaders::inst();
  const auto& pso = useBinned
                      ? ((withHistoryOwner && !shaders.visResolveTileSkinnedHist.isEmpty())
                             ? shaders.visResolveTileSkinnedHist
                             : shaders.visResolveTileSkinned)
                      : ((withHistoryOwner && !shaders.visResolveSkinnedHist.isEmpty())
                             ? shaders.visResolveSkinnedHist
                             : shaders.visResolveSkinned);
  if(pso.isEmpty())
    return;

  const bool use64      = uses64BitAtomics();
  const bool swActive32 = !use64 && (swRasterEnabled() || naniteVoxelsEnabled()) && !visDepth32_.isEmpty() && !visSwId32_.isEmpty();
  struct ResolvePush {
    uint32_t screenW;
    uint32_t screenH;
    uint32_t flags;
    uint32_t tileOffset;
    } push = { width_, height_, swActive32 ? 1u : 0u, useBinned ? (tileMaxCount_ * 5u) : 0u };

  cmd.setDebugMarker("VisBuffer-Resolve-Skinned");
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, skinnedClusters_);
  cmd.setBinding(2, skinnedVerts_);
  cmd.setBinding(3, buckets.ssbo());
  cmd.setBinding(4, buckets.ibo());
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
    cmd.setBinding(18, tileCoords_);
    cmd.setPushData(push);
    cmd.setPipeline(pso);
    cmd.drawIndirect(tileIndirect_, 80u);
    } else {
    cmd.setPushData(push);
    cmd.setPipeline(pso);
    cmd.draw(nullptr, 0, 3);
    }
  }
