#include "clusterpagepool.h"
#include "displacement.h"

#include <Tempest/Device>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "graphics/drawcommands.h"
#include "graphics/encodebatch.h"
#include "graphics/meshlevels.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/vsmcache.h"
#include "resources.h"

using namespace Tempest;

void ClusterPagePool::cullView(const void* ownerTag,
                               Encoder<CommandBuffer>& cmd,
                               const SceneGlobals& scene,
                               SceneGlobals::VisCamera viewId,
                               const StorageBuffer& visClusters,
                               const StorageBuffer& indirectCmd,
                               const StorageBuffer& cmdCaps,
                               const StorageBuffer& instanceSsbo,
                               const StorageBuffer& bucketSsbo,
                               const Texture2d* hiZ,
                               bool withHiZ,
                               bool emitFeedback,
                               float lodPx,
                               float lodProjection,
                               float lodHeight,
                               const Vec4& lodCamera,
                               const Vec4& lodForwardAndGuard,
                               uint32_t lodDebug,
                               bool ordered,
                               bool visBufferActive,
                               float visSwThresholdPx,
                               bool skipVisEligible,
                               bool visOnly,
                               const Texture2d* prevHiZ,
                               uint32_t hiddenTypes) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(poolGpu_.isEmpty() || instancesGpu_.isEmpty())
    return;

  const bool useBvh = bvhEnabled() && !bvhNodesGpu_.isEmpty() && !ownerInstIdsGpu_.isEmpty();
  OwnerTaskRange range {};
  if(useBvh) {
    const auto it = ownerInstRanges_.find(ownerTag);
    if(it == ownerInstRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    } else {
    if(pageTasksGpu_.isEmpty())
      return;
    const auto it = ownerTaskRanges_.find(ownerTag);
    if(it == ownerTaskRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    }

  const bool routeVis    = visBufferActive && (viewId == SceneGlobals::V_Main) && !skipVisEligible;
  const bool routeSw     = routeVis && (visSwThresholdPx > 0.f);
  const bool routeDisp   = routeVis && Displacement::enabled() && Shaders::options().doMaterialMaps;
  const bool routeVoxels = routeVis && VisBuffer::naniteVoxelsEnabled();
  const bool usePrevHiZ  = routeVis && withHiZ && (hiZ != nullptr) && (prevHiZ != nullptr);
  ensureDummyBuffers();
  if(routeVis) {
    ensureVisBufferQueues();
    cmd.setFramebuffer({});
    cmd.setBinding(0, visDrawIndirectGpu_);
    cmd.setBinding(1, visDrawIndirectZeroGpu_);
    cmd.setPipeline(Shaders::inst().copyBuf);
    cmd.dispatchThreads(56u);
    visQueueReady_ = true;
    }
  const auto& visIndBuf   = routeVis ? visDrawIndirectGpu_ : dummySsbo_;
  const auto& visPayBuf   = routeVis ? visPayloadGpu_      : dummySsbo_;
  const auto& visIdxBuf   = routeVis ? visIndexListsGpu_   : dummySsbo_;
  const auto& visDisocBuf = routeVis ? visDisoccludedGpu_  : dummySsbo_;

  const bool mainOrHiZ     = (viewId == SceneGlobals::V_Main || viewId == SceneGlobals::V_HiZ);
  const bool hideStatic    = ((hiddenTypes >> DrawCommands::Static) & 1u) != 0u;
  const bool hideLandscape = ((hiddenTypes >> DrawCommands::Landscape) & 1u) != 0u;
  const uint32_t flags = (emitFeedback ? 1u : 0u) |
                         ((lodDebug & 1u) << 1u) |
                         ((lodDebug & 2u) << 1u) |
                         (mainOrHiZ ? 8u : 0u) |
                         (ordered ? 16u : 0u) |
                         (routeVis ? 64u : 0u) |
                         (routeSw ? 128u : 0u) |
                         (skipVisEligible ? 256u : 0u) |
                         (visOnly ? 512u : 0u) |
                         (usePrevHiZ ? 1024u : 0u) |
                         (routeDisp ? 2048u : 0u) |
                         (routeVoxels ? 65536u : 0u) |
                         (hideStatic ? 16384u : 0u) |
                         (hideLandscape ? 32768u : 0u);
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const auto&    shaders    = Shaders::inst();
  const bool     swAtShadersReady = VisBuffer::uses64BitAtomics()
                                      ? !shaders.visSwRasterAt.isEmpty()
                                      : (!shaders.visSwRasterAt32Depth.isEmpty() && !shaders.visSwRasterAt32Id.isEmpty());
  const float    atSwPx     = (routeSw && swAtShadersReady)
                                ? std::min(visSwThresholdPx, VisBuffer::effectiveAlphaTestSwThresholdPx())
                                : 0.f;

  if(useBvh) {
    const uint32_t targetLeaves = uint32_t(std::min<uint64_t>(std::max<uint64_t>(range.maxLeaves, range.maxInstLeaves), LeafBudget / CameraLeafBytes));
    ensureBvhScratchBuffers(false, targetLeaves);
    const uint64_t leafCap = bvhLeavesGpu_.byteSize() / CameraLeafBytes;
    struct BvhPush {
      uint32_t instCount;
      float    znear;
      float    lodPx;
      float    lodProjection;
      float    lodHeight;
      uint32_t flags;
      uint32_t instOffset;
      uint32_t pairCap;
      Vec4     lodCamera;
      Vec4     lodForwardAndGuard;
      uint32_t maxGroupsX;
      float    swThresholdPx;
      float    atSwThresholdPx;
      uint32_t pad2;
      } push = {
        range.count,
        scene.znear,
        lodPx,
        lodProjection,
        lodHeight,
        flags,
        range.first,
        0u,
        lodCamera,
        lodForwardAndGuard,
        maxGroupsX,
        routeSw ? visSwThresholdPx : 0.f,
        atSwPx,
        0u,
        };
    static_assert(sizeof(BvhPush) == 80);

    // Jobs contain absolute instance and page IDs. Retain all batches until
    // the end of the pass so expansion and its counters cover the entire view.
    const bool selectShoots = routeVoxels && shoots_.active();
    auto runBatch = [&](uint32_t batchFirst, uint32_t batchCount) {
      // Reset indirect dispatch counters in 1 workgroup (<1 us).
      cmd.setFramebuffer({});
      cmd.setBinding(0, bvhIndirectGpu_);
      cmd.setBinding(1, bvhIndirectZeroGpu_);
      cmd.setPipeline(Shaders::inst().copyBuf);
      cmd.dispatchThreads(16u);

      // Pass 1: workgroup-parallel 4-way BVH traversal -> visibleLeaves[] + bvhIndirect[0..3].
      cmd.setBinding(0, scene.uboGlobal[viewId]);
      cmd.setBinding(1, instanceSsbo);
      cmd.setBinding(2, bucketSsbo);
      cmd.setBinding(3, instancesGpu_);
      cmd.setBinding(4, ownerInstIdsGpu_);
      cmd.setBinding(5, pageTableGpu_);
      cmd.setBinding(6, bvhNodesGpu_);
      cmd.setBinding(7, bvhIndirectGpu_);
      cmd.setBinding(8, bvhLeavesGpu_);
      if(withHiZ && hiZ != nullptr) {
        cmd.setBinding(9, *hiZ, Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(10, treeCellsGpu_.isEmpty() ? dummySsbo_ : treeCellsGpu_);
        }
      cmd.setPipeline((withHiZ && hiZ != nullptr) ? Shaders::inst().clusterBvhTraverseHiZ
                                                  : Shaders::inst().clusterBvhTraverse);
      if(routeVis && visOnly && withHiZ && hiZ!=nullptr && !ordered && treeCellCount_>0 && treeCellCount_<=maxGroupsX) {
        push.pairCap = treeCellCount_;
        if(batchFirst==range.first) {
          push.pad2 = 1u;
          cmd.setDebugMarker("VisBuffer-TreeCells");
          cmd.setPushData(push);
          cmd.dispatchThreads(treeCellCount_);
          cmd.setDebugMarker("VisBuffer-Cull-P1");
          }
        push.pad2 = 2u;
        }
      if(ordered) {
        push.instCount  = batchCount;
        push.instOffset = batchFirst;
        cmd.setPushData(push);
        cmd.dispatch(1u, 1u, 1u);
        } else {
        for(uint32_t off = 0u; off < batchCount; off += maxGroupsX) {
          const uint32_t chunk = std::min(maxGroupsX, batchCount - off);
          push.instCount  = chunk;
          push.instOffset = batchFirst + off;
          cmd.setPushData(push);
          cmd.dispatch(chunk, 1u, 1u);
          }
        }

      // Pass 2: load-balanced leaf cluster evaluation across all GPU SMs via dispatchIndirect.
      if(selectShoots && batchFirst==range.first)
        shoots_.begin(cmd, visPayloadCap_, false);
      push.instCount  = batchCount;
      push.instOffset = batchFirst;
      cmd.setBinding(0,  scene.uboGlobal[viewId]);
      cmd.setBinding(1,  visClusters);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  bucketSsbo);
      cmd.setBinding(4,  indirectCmd);
      cmd.setBinding(5,  instancesGpu_);
      cmd.setBinding(6,  poolGpu_);
      cmd.setBinding(7,  pageTableGpu_);
      cmd.setBinding(8,  groupChildPageGpu_);
      cmd.setBinding(9,  bvhIndirectGpu_);
      cmd.setBinding(10, bvhLeavesGpu_);
      cmd.setBinding(11, pagePriorityGpu_);
      if(withHiZ && hiZ != nullptr)
        cmd.setBinding(12, *hiZ, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(13, cmdCaps);
      cmd.setBinding(14, visIndBuf);
      cmd.setBinding(15, visPayBuf);
      cmd.setBinding(16, visIdxBuf);
      if(usePrevHiZ) {
        cmd.setBinding(17, *prevHiZ, Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(18, visDisocBuf);
        }
      ensureDummyBuffers();
      cmd.setBinding(19, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
      cmd.setPushData(push);
      if(selectShoots)
        shoots_.bind(cmd, treePoseMetaSsbo(), treePosesSsbo());
      const auto& eval = selectShoots ? shaders.shootEval : shaders.clusterBvhEval;
      const auto& hiz  = selectShoots ? shaders.shootEvalHiZ : shaders.clusterBvhEvalHiZ;
      const auto& hiz2 = selectShoots ? shaders.shootEvalHiZ2 : shaders.clusterBvhEvalHiZ2;
      cmd.setPipeline(usePrevHiZ ? hiz2 : (withHiZ && hiZ!=nullptr ? hiz : eval));
      if(ordered)
        cmd.dispatch(1u, 1u, 1u);
      else
        cmd.dispatchIndirect(bvhIndirectGpu_, 0u);
      };

    if(range.maxLeaves <= leafCap) {
      runBatch(range.first, range.count);
      } else {
      // Partition instances into overflow-free batches so visibleLeaves[] can never truncate.
      uint32_t batchStart = range.first;
      uint64_t batchLeaves = 0u;
      const uint32_t rangeEnd = range.first + range.count;
      for(uint32_t i = range.first; i < rangeEnd; ++i) {
        const uint32_t instIdx = ownerInstIdsCpu_[i];
        const uint32_t assetId = instancesCpu_[instIdx].assetId;
        const uint32_t lc = (assetId < assets_.size()) ? assets_[assetId].bvhLeafCount : 0u;
        if(i > batchStart && batchLeaves + lc > leafCap) {
          runBatch(batchStart, i - batchStart);
          batchStart = i;
          batchLeaves = 0u;
          }
        batchLeaves += lc;
        }
      if(batchStart < rangeEnd)
        runBatch(batchStart, rangeEnd - batchStart);
      }
    if(selectShoots) {
      shoots_.expand(cmd, false, false);
      shoots_.order(cmd, false, visIndBuf, visIdxBuf);
      }
    return;
    }

  struct Push {
    uint32_t taskCount;
    float    znear;
    float    lodPx;
    float    lodProjection;
    float    lodHeight;
    uint32_t flags;
    uint32_t taskOffset;
    uint32_t pairCap;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    uint32_t maxGroupsX;
    float    swThresholdPx;
    float    atSwThresholdPx;
    uint32_t pad1;
    } push = {
      range.count,
      scene.znear,
      lodPx,
      lodProjection,
      lodHeight,
      flags,
      range.first,
      0u,
      lodCamera,
      lodForwardAndGuard,
      maxGroupsX,
      routeSw ? visSwThresholdPx : 0.f,
      atSwPx,
      0u,
      };
  static_assert(sizeof(Push) == 80);

  cmd.setFramebuffer({});
  cmd.setBinding(0,  scene.uboGlobal[viewId]);
  cmd.setBinding(1,  visClusters);
  cmd.setBinding(2,  instanceSsbo);
  cmd.setBinding(3,  bucketSsbo);
  cmd.setBinding(4,  indirectCmd);
  cmd.setBinding(5,  instancesGpu_);
  cmd.setBinding(6,  pageTasksGpu_);
  cmd.setBinding(7,  poolGpu_);
  cmd.setBinding(8,  pageTableGpu_);
  cmd.setBinding(9,  groupChildPageGpu_);
  cmd.setBinding(10, pagePriorityGpu_);
  if(withHiZ && hiZ != nullptr)
    cmd.setBinding(11, *hiZ, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(12, cmdCaps);
  cmd.setBinding(13, visIndBuf);
  cmd.setBinding(14, visPayBuf);
  cmd.setBinding(15, visIdxBuf);
  if(usePrevHiZ) {
    cmd.setBinding(16, *prevHiZ, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(17, visDisocBuf);
    }
  ensureDummyBuffers();
  cmd.setBinding(18, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
  cmd.setPipeline(usePrevHiZ ? Shaders::inst().clusterPageCullHiZ2
                             : ((withHiZ && hiZ != nullptr) ? Shaders::inst().clusterPageCullHiZ
                                                            : Shaders::inst().clusterPageCull));
  if(ordered) {
    cmd.setPushData(push);
    cmd.dispatch(1u, 1u, 1u);
    } else {
    for(uint32_t off = 0u; off < range.count; off += maxGroupsX) {
      const uint32_t chunk = std::min(maxGroupsX, range.count - off);
      push.taskCount  = chunk;
      push.taskOffset = range.first + off;
      cmd.setPushData(push);
      cmd.dispatch(chunk, 1u, 1u);
      }
    }
  }

void ClusterPagePool::retestVisDisoccluded(Encoder<CommandBuffer>& cmd,
                                           const SceneGlobals& scene,
                                           const StorageBuffer& visClusters,
                                           const StorageBuffer& indirectCmd,
                                           const StorageBuffer& cmdCaps,
                                           const StorageBuffer& instanceSsbo,
                                           const StorageBuffer& bucketSsbo,
                                           const Texture2d& hiZ,
                                           float visSwThresholdPx) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(!visQueueReady_ || poolGpu_.isEmpty() || instancesGpu_.isEmpty() ||
     visDrawIndirectGpu_.isEmpty() || visDisoccludedGpu_.isEmpty() ||
     Shaders::inst().visHiZRetest.isEmpty())
    return;

  cmd.setDebugMarker("VisBuffer-HiZ-Retest");
  cmd.setFramebuffer({});
  cmd.setBinding(0, visDrawIndirectPass2Gpu_);
  cmd.setBinding(1, visDrawIndirectZeroGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(56u);

  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const bool routeSw     = (visSwThresholdPx > 0.f);
  const bool routeDisp   = Displacement::enabled() && Shaders::options().doMaterialMaps;
  const bool routeVoxels = VisBuffer::naniteVoxelsEnabled();
  const auto& shaders  = Shaders::inst();
  const bool swAtShadersReady = VisBuffer::uses64BitAtomics()
                                  ? !shaders.visSwRasterAt.isEmpty()
                                  : (!shaders.visSwRasterAt32Depth.isEmpty() && !shaders.visSwRasterAt32Id.isEmpty());
  const float atSwPx = (routeSw && swAtShadersReady)
                         ? std::min(visSwThresholdPx, VisBuffer::effectiveAlphaTestSwThresholdPx())
                         : 0.f;
  struct RetestPush {
    uint32_t instCount;
    float    znear;
    float    lodPx;
    float    lodProjection;
    float    lodHeight;
    uint32_t flags;
    uint32_t instOffset;
    uint32_t pairCap;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    uint32_t maxGroupsX;
    float    swThresholdPx;
    float    atSwThresholdPx;
    uint32_t pad2;
    } push = {
      0u,
      scene.znear,
      0.f,
      0.f,
      0.f,
      (routeSw ? 128u : 0u) | (routeDisp ? 2048u : 0u) | (routeVoxels ? 65536u : 0u),
      0u,
      0u,
      Vec4(),
      Vec4(),
      maxGroupsX,
      routeSw ? visSwThresholdPx : 0.f,
      atSwPx,
      0u,
      };
  static_assert(sizeof(RetestPush) == 80);

  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1,  instanceSsbo);
  cmd.setBinding(2,  bucketSsbo);
  cmd.setBinding(3,  instancesGpu_);
  cmd.setBinding(4,  poolGpu_);
  cmd.setBinding(5,  visDrawIndirectGpu_);
  cmd.setBinding(6,  visDrawIndirectPass2Gpu_);
  cmd.setBinding(7,  visPayloadGpu_);
  cmd.setBinding(8,  visIndexListsGpu_);
  cmd.setBinding(9,  visDisoccludedGpu_);
  cmd.setBinding(10, hiZ, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(11, visClusters);
  cmd.setBinding(12, indirectCmd);
  cmd.setBinding(13, cmdCaps);
  ensureDummyBuffers();
  cmd.setBinding(14, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
  cmd.setPushData(push);
  cmd.setPipeline(Shaders::inst().visHiZRetest);
  cmd.dispatchIndirect(visDrawIndirectGpu_, 64u);
  }

uint32_t ClusterPagePool::vsmInstGroupCountLocked(const void* ownerTag) const {
  if(poolGpu_.isEmpty() || instancesGpu_.isEmpty())
    return 0u;
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const bool useBvh = bvhEnabled() && !bvhNodesGpu_.isEmpty() && !ownerInstIdsGpu_.isEmpty();
  if(useBvh) {
    const auto it = ownerInstRanges_.find(ownerTag);
    if(it == ownerInstRanges_.end() || it->second.count == 0u)
      return 0u;
    const auto& range = it->second;
    const uint64_t leafCap = std::max<uint64_t>(bvhLeavesGpu_.byteSize(), LeafBudget) / VsmLeafBytes;
    if(range.count > maxGroupsX || range.maxLeaves > leafCap)
      return 0u;
    return range.count;
    }
  if(pageTasksGpu_.isEmpty())
    return 0u;
  const auto it = ownerTaskRanges_.find(ownerTag);
  if(it == ownerTaskRanges_.end() || it->second.count == 0u)
    return 0u;
  const auto& range = it->second;
  if(range.count > maxGroupsX)
    return 0u;
  return range.count;
  }

uint32_t ClusterPagePool::vsmInstGroupCount(const void* ownerTag) const {
  std::lock_guard<std::mutex> lk(mutex_);
  return vsmInstGroupCountLocked(ownerTag);
  }

void ClusterPagePool::cullVsm(const void* ownerTag,
                              Encoder<CommandBuffer>& cmd,
                              const SceneGlobals& scene,
                              const StorageBuffer& vsmClusters,
                              const StorageBuffer& indirectCmd,
                              const StorageBuffer& instanceSsbo,
                              const StorageBuffer& bucketSsbo,
                              const StorageBuffer& vsmPageList,
                              const StorageBuffer& lights,
                              uint32_t pairCap,
                              bool emit,
                              float lodPx,
                              float lodProjection,
                              float lodHeight,
                              const Vec4& lodCamera,
                              const Vec4& lodForwardAndGuard,
                              uint32_t casterMask,
                              uint32_t hiddenTypes,
                              const StorageBuffer* vsmStaticDirtyInd) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(poolGpu_.isEmpty() || instancesGpu_.isEmpty())
    return;

  ensureDummyBuffers();
  const bool vsmDispOn     = Displacement::enabled() && Shaders::options().doMaterialMaps &&
                             !vsmDispClustersGpu_.isEmpty() && !vsmDispIndGpu_.isEmpty();
  const bool vsmVoxelOn    = VisBuffer::naniteVoxelsEnabled() &&
                             !vsmVoxelClustersGpu_.isEmpty() && !vsmVoxelIndGpu_.isEmpty();
  const bool hideStatic    = ((hiddenTypes >> DrawCommands::Static) & 1u) != 0u;
  const bool hideLandscape = ((hiddenTypes >> DrawCommands::Landscape) & 1u) != 0u;
  const bool voxelLod = vsmVoxelLodForced();
  const uint32_t baseFlags = (emit ? 1u : 0u) | (vsmDispOn ? 2048u : 0u) | (vsmVoxelOn ? 65536u : 0u) |
                             (vsmVoxelOn && voxelLod ? 131072u : 0u) |
                             (vsmVoxelOn && !Shaders::inst().shootSunDual.isEmpty() ? 524288u : 0u) |
                             (vsmVoxelOn && MeshLevels::vsmFrameStatsEnabled() ? 262144u : 0u) |
                             ((casterMask & 3u) << 12u) | (nearCrownsCached() ? 1048576u : 0u) | (crownTexelsLog2() << 21u) |
                             (hideStatic ? 16384u : 0u) | (hideLandscape ? 32768u : 0u);
  const StorageBuffer& dispClBuf  = vsmDispOn  ? vsmDispClustersGpu_  : dummySsbo_;
  const StorageBuffer& dispIndBuf = vsmDispOn  ? vsmDispIndGpu_       : dummySsbo_;
  const StorageBuffer& voxClBuf   = vsmVoxelOn ? vsmVoxelClustersGpu_ : dummySsbo_;
  const StorageBuffer& voxIndBuf  = vsmVoxelOn ? vsmVoxelIndGpu_      : dummySsbo_;

  const bool useBvh = bvhEnabled() && !bvhNodesGpu_.isEmpty() && !ownerInstIdsGpu_.isEmpty();
  OwnerTaskRange range {};
  if(useBvh) {
    const auto it = ownerInstRanges_.find(ownerTag);
    if(it == ownerInstRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    } else {
    if(pageTasksGpu_.isEmpty())
      return;
    const auto it = ownerTaskRanges_.find(ownerTag);
    if(it == ownerTaskRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    }

  const auto& devProps      = Resources::device().properties();
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(devProps.compute.maxGroups.x));
  const uint32_t maxMeshX   = Shaders::options().doMeshShading
                                ? std::min<uint32_t>(std::max<uint32_t>(1u, uint32_t(devProps.meshlets.maxGroups.x)), 32768u)
                                : 32768u;

  if(useBvh) {
    const uint32_t targetLeaves = uint32_t(std::min<uint64_t>(std::max<uint64_t>(range.maxLeaves, range.maxInstLeaves), LeafBudget / VsmLeafBytes));
    ensureBvhScratchBuffers(true, targetLeaves, pairCap);
    const uint64_t leafCap = bvhLeavesGpu_.byteSize() / VsmLeafBytes;
    struct BvhPush {
      uint32_t instCount;
      float    znear;
      float    lodPx;
      float    lodProjection;
      float    lodHeight;
      uint32_t flags;
      uint32_t instOffset;
      uint32_t pairCap;
      Vec4     lodCamera;
      Vec4     lodForwardAndGuard;
      uint32_t maxGroupsX;
      uint32_t pad0;
      uint32_t pad1;
      uint32_t pad2;
      } push = {
        range.count,
        scene.znear,
        lodPx,
        lodProjection,
        lodHeight,
        baseFlags,
        range.first,
        pairCap,
        lodCamera,
        lodForwardAndGuard,
        maxGroupsX,
        0u,
        0u,
        maxMeshX,
        };
    static_assert(sizeof(BvhPush) == 80);
    constexpr uint32_t VsmBatchedCut = 1u << 24u; // vsm_cull.glsl

    // keepCut: a later batch of the same owner. Only the leaf list starts over, the cut found so far stays.
    auto runVsmTraverse = [&](uint32_t batchFirst, uint32_t batchCount, bool useIndirect, bool keepCut) {
      cmd.setFramebuffer({});
      cmd.setBinding(0, bvhIndirectGpu_);
      cmd.setBinding(1, keepCut ? bvhLeavesZeroGpu_ : bvhIndirectZeroGpu_);
      cmd.setPipeline(Shaders::inst().copyBuf);
      cmd.dispatchThreads(16u);

      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(1,  instanceSsbo);
      cmd.setBinding(2,  bucketSsbo);
      cmd.setBinding(3,  instancesGpu_);
      cmd.setBinding(4,  ownerInstIdsGpu_);
      cmd.setBinding(5,  pageTableGpu_);
      cmd.setBinding(6,  bvhNodesGpu_);
      cmd.setBinding(7,  bvhIndirectGpu_);
      cmd.setBinding(8,  bvhLeavesGpu_);
      cmd.setBinding(9,  vsmPageList);
      cmd.setBinding(10, lights);
      cmd.setBinding(11, vsmInstSliceGpu_);
      cmd.setBinding(12, vsmInstPagesGpu_);
      cmd.setPipeline(Shaders::inst().clusterBvhTraverseVsm);
      if(useIndirect) {
        push.instCount  = batchCount;
        push.instOffset = batchFirst;
        cmd.setPushData(push);
        cmd.dispatchIndirect(*vsmStaticDirtyInd, VsmCache::CacheDrawPagedIndOffset);
        } else {
        for(uint32_t off = 0u; off < batchCount; off += maxGroupsX) {
          const uint32_t chunk = std::min(maxGroupsX, batchCount - off);
          push.instCount  = chunk;
          push.instOffset = batchFirst + off;
          cmd.setPushData(push);
          cmd.dispatch(chunk, 1u, 1u);
          }
        }
      };

    // A scaled crown can still select a density field at mip >= 2.
    // Preserve that field on dirty pages without running the near budget.
    const bool cacheFields = casterMask==1u && vsmVoxelOn && crownJobsOwner_==ownerTag && crownJobCount_!=0u;
    // The two finest sun levels belong to the dynamic overlay, unless crowns at rest are cached
    // there. A cached page keeps the shoot levels of the moment it was drawn.
    const bool selectShoots = vsmVoxelOn && shoots_.active() && (casterMask!=1u || (cacheFields && nearCrownsCached()));
    if((selectShoots || cacheFields) && !emit) {
      cmd.setFramebuffer({});
      shoots_.begin(cmd, vsmVoxelCap_, true);
      }
    auto runVsmEval = [&](size_t offset) {
      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(1,  vsmClusters);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  bucketSsbo);
      cmd.setBinding(4,  indirectCmd);
      cmd.setBinding(5,  instancesGpu_);
      cmd.setBinding(6,  poolGpu_);
      cmd.setBinding(7,  pageTableGpu_);
      cmd.setBinding(8,  groupChildPageGpu_);
      cmd.setBinding(9,  bvhIndirectGpu_);
      cmd.setBinding(10, bvhLeavesGpu_);
      cmd.setBinding(11, vsmPageList);
      cmd.setBinding(12, lights);
      cmd.setBinding(13, vsmInstSliceGpu_);
      cmd.setBinding(14, vsmInstPagesGpu_);
      cmd.setBinding(15, vsmCutClustersGpu_);
      if(emit) {
        cmd.setBinding(16, dispClBuf);
        cmd.setBinding(17, dispIndBuf);
        cmd.setBinding(19, voxClBuf);
        cmd.setBinding(20, voxIndBuf);
        }
      ensureDummyBuffers();
      cmd.setBinding(18, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
      cmd.setPushData(push);
      auto& sh = Shaders::inst();
      if(selectShoots || cacheFields) {
        shoots_.bind(cmd, treePoseMetaSsbo(), treePosesSsbo());
        cmd.setPipeline(emit ? sh.shootEvalVsmEmit : sh.shootEvalVsm);
        } else {
        cmd.setPipeline(emit ? sh.clusterBvhEvalVsmEmit : sh.clusterBvhEvalVsm);
        }
      cmd.dispatchIndirect(bvhIndirectGpu_, offset);
      };

    if(range.maxLeaves <= leafCap) {
      cmd.setFramebuffer({});
      if(!emit) {
        runVsmTraverse(range.first, range.count, vsmStaticDirtyInd != nullptr && range.count <= maxGroupsX, false);
        push.instCount  = range.count;
        push.instOffset = range.first;
        runVsmEval(0u);
        } else {
        // Direct indirect dispatch over compact hitting cut clusters (with automatic overflow fallback to visibleLeaves[]).
        runVsmEval(16u);
        }
      } else {
      // Multi-batch overflow-free path when an owner's possible leaf count exceeds leafCap.
      if(emit) {
        // The count pass left one cut of all batches. Only if it overflowed do the batches below search again.
        cmd.setFramebuffer({});
        push.flags |= VsmBatchedCut;
        runVsmEval(16u);
        push.flags |= 32u; // force direct emission from each batch's visibleLeaves[]
        }
      uint32_t batchStart = range.first;
      uint64_t batchLeaves = 0u;
      const uint32_t rangeEnd = range.first + range.count;
      auto flushVsmBatch = [&](uint32_t bf, uint32_t bc) {
        runVsmTraverse(bf, bc, false, emit || bf!=range.first);
        push.instCount  = bc;
        push.instOffset = bf;
        runVsmEval(0u);
        };
      for(uint32_t i = range.first; i < rangeEnd; ++i) {
        const uint32_t instIdx = ownerInstIdsCpu_[i];
        const uint32_t assetId = instancesCpu_[instIdx].assetId;
        const uint32_t lc = (assetId < assets_.size()) ? assets_[assetId].bvhLeafCount : 0u;
        if(i > batchStart && batchLeaves + lc > leafCap) {
          flushVsmBatch(batchStart, i - batchStart);
          batchStart = i;
          batchLeaves = 0u;
          }
        batchLeaves += lc;
        }
      if(batchStart < rangeEnd)
        flushVsmBatch(batchStart, rangeEnd - batchStart);
      }
    if(selectShoots) {
      shoots_.expand(cmd, true, emit);
      if(emit)
        shoots_.order(cmd, true, voxIndBuf, voxClBuf);
      }
    return;
    }

  struct Push {
    uint32_t taskCount;
    float    znear;
    float    lodPx;
    float    lodProjection;
    float    lodHeight;
    uint32_t flags;
    uint32_t taskOffset;
    uint32_t pairCap;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    uint32_t maxGroupsX;
    float    swThresholdPx;
    uint32_t pad0;
    uint32_t pad1;
    } push = {
      range.count,
      scene.znear,
      lodPx,
      lodProjection,
      lodHeight,
      baseFlags,
      range.first,
      pairCap,
      lodCamera,
      lodForwardAndGuard,
      maxGroupsX,
      0.f,
      0u,
      maxMeshX,
      };
  static_assert(sizeof(Push) == 80);

  cmd.setFramebuffer({});
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Vsm]);
  cmd.setBinding(1,  vsmClusters);
  cmd.setBinding(2,  instanceSsbo);
  cmd.setBinding(3,  bucketSsbo);
  cmd.setBinding(4,  indirectCmd);
  cmd.setBinding(5,  instancesGpu_);
  cmd.setBinding(6,  pageTasksGpu_);
  cmd.setBinding(7,  poolGpu_);
  cmd.setBinding(8,  pageTableGpu_);
  cmd.setBinding(9,  groupChildPageGpu_);
  cmd.setBinding(10, vsmPageList);
  cmd.setBinding(11, lights);
  cmd.setBinding(12, dispClBuf);
  cmd.setBinding(13, dispIndBuf);
  ensureDummyBuffers();
  cmd.setBinding(14, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
  cmd.setBinding(15, voxClBuf);
  cmd.setBinding(16, voxIndBuf);
  cmd.setPipeline(Shaders::inst().clusterPageCullVsm);
  if(vsmStaticDirtyInd != nullptr && range.count <= maxGroupsX) {
    push.taskCount  = range.count;
    push.taskOffset = range.first;
    cmd.setPushData(push);
    cmd.dispatchIndirect(*vsmStaticDirtyInd, VsmCache::CacheDrawPagedIndOffset);
    } else {
    for(uint32_t off = 0u; off < range.count; off += maxGroupsX) {
      const uint32_t chunk = std::min(maxGroupsX, range.count - off);
      push.taskCount  = chunk;
      push.taskOffset = range.first + off;
      cmd.setPushData(push);
      cmd.dispatch(chunk, 1u, 1u);
      }
    }
  }

void ClusterPagePool::recordFeedbackReadback(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(pageTableCpu_.empty() || pagePriorityGpu_.isEmpty())
    return;
  const uint32_t fi = fId % FramesInFlight;
  const uint32_t words = uint32_t(pageTableCpu_.size());
  const size_t bytes = size_t(words) * sizeof(uint32_t);
  if(feedbackRead_[fi].byteSize() < bytes) {
    Resources::recycle(std::move(feedbackRead_[fi]));
    feedbackRead_[fi] = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, bytes);
    }
  cmd.setFramebuffer({});
  cmd.setBinding(0, feedbackRead_[fi]);
  cmd.setBinding(1, pagePriorityGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(words);
  feedbackReadWords_[fi] = words;
  feedbackWritten_[fi]   = true;
  }
