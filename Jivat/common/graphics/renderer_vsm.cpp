#include "renderer.h"
#include "resources.h"

#include <Tempest/Application>
#include <Tempest/Log>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "camera.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/drawcommands.h"
#include "graphics/encodebatch.h"
#include "frameprofile.h"

using namespace Tempest;

namespace {
// VsmHeader of vsm_common.glsl: the bins of pairs are the lamps by distance, then the sun's mips by ring
constexpr uint32_t VsmMips = 16, VsmLampBins = 16, VsmRingBins = 16, VsmPairBins = VsmLampBins+VsmMips*VsmRingBins;
constexpr uint32_t VsmBinWords = (VsmPairBins+31)/32;
constexpr uint32_t VsmPageWords = (VsmCache::MaxPhysicalPages+31)/32;
struct VsmHeaderCpu {
  uint32_t pageCount, meshletCount, counterM, counterV;
  uint32_t pagePerMip[VsmMips];
  int32_t  pageBbox[VsmMips][4];
  uint32_t pageOmniCount, pageListCount, pagePlaced, omniTileOverflow, omniTileLightsMax;
  uint32_t pairSpill, candidateCount, clusterPairs;
  uint32_t admitBits[VsmBinWords], admitPrevBits[VsmBinWords];
  uint32_t pairDemand[VsmPairBins];
  uint32_t uncachedOmniCount, uncachedSunCount;
  uint32_t cachedBits[VsmPageWords];
  uint32_t dynEntryBits[VsmPageWords];
  };

// vsm_pack_draws.comp: each row counts the geometry of one selected class on one light source/mip.
struct VsmGeometryRow {
  uint32_t pairs, triangles, affectedPairs, affectedTriangles;
  };
using VsmGeometryCpu = VsmGeometryRow[VsmMips+1][3];

// vsm_page_prepare.comp, VSM_PAGE_STATS: deduplicated 128x128 sun tiles per pass.
struct VsmSunPages {
  uint32_t tiles, backed, submitted, changed;
  };
using VsmSunPageCounts = VsmSunPages[VsmMips];

void logVsmGeometry(uint64_t frame, uint32_t drawn, const VsmGeometryCpu& geometry) {
  uint32_t pairs = 0, triangles = 0, affectedPairs = 0, affectedTriangles = 0;
  for(uint32_t i=0; i<=VsmMips; ++i) {
    const auto& [other, visual, coarse] = geometry[i];
    const uint32_t current = other.pairs + visual.pairs + coarse.pairs;
    if(current==0)
      continue;
    const uint32_t changedPairs = other.affectedPairs + visual.affectedPairs + coarse.affectedPairs;
    const uint32_t changedTriangles = other.affectedTriangles + visual.affectedTriangles + coarse.affectedTriangles;
    pairs += current;
    triangles += other.triangles + visual.triangles + coarse.triangles;
    affectedPairs += changedPairs;
    affectedTriangles += changedTriangles;
    Log::i("vsm geometry ", frame, " source=", (i==VsmMips ? "lamp" : "m" + std::to_string(i)),
           " other=", other.pairs, "/", other.triangles, " visual=", visual.pairs, "/", visual.triangles,
           " coarse=", coarse.pairs, "/", coarse.triangles, " affected=", changedPairs, "/", changedTriangles);
    }
  Log::i("vsm geometry ", frame, " source=total pairs=", pairs, " triangles=", triangles,
         " affected=", affectedPairs, "/", affectedTriangles, " drawn=", drawn);
  }

bool vsmBinSet(const uint32_t* bits, uint32_t bin) {
  return (bits[bin/32] & (1u << (bin%32)))!=0;
  }

std::string vsmBinName(uint32_t bin) {
  if(bin<VsmLampBins)
    return "L" + std::to_string(bin);
  if(bin>=VsmPairBins)
    return "none";
  return "m" + std::to_string((bin-VsmLampBins)/VsmRingBins) + "r" + std::to_string((bin-VsmLampBins)%VsmRingBins);
  }

std::string vsmBitsHex(const uint32_t* bits) {
  std::string ret;
  char buf[16] = {};
  for(uint32_t i=0; i<VsmBinWords; ++i) {
    std::snprintf(buf, sizeof(buf), i==0 ? "%08x" : ".%08x", bits[i]);
    ret += buf;
    }
  return ret;
  }
}

void Renderer::drawVsmDbg(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview) {
  static bool enable = false;
  if(!enable || !settings.vsmEnabled)
    return;

  cmd.setFramebuffer({{sceneLinear, Tempest::Preserve, Tempest::Preserve}});
  cmd.setDebugMarker("VSM-dbg");
  cmd.setBinding(0, wview.sceneGlobals().uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, gbufDiffuse, Sampler::nearest());
  cmd.setBinding(2, gbufNormal,  Sampler::nearest());
  cmd.setBinding(3, zbuffer,     Sampler::nearest());
  cmd.setBinding(4, vsm.pageTbl);
  cmd.setBinding(5, vsm.pageList);
  cmd.setBinding(6, vsm.pageData);
  cmd.setBinding(8, wview.sceneGlobals().vsmDbg);
  cmd.setPushData(&settings.vsmMipBias, sizeof(settings.vsmMipBias));
  cmd.setPipeline(shaders.vsmDbg);
  cmd.draw(nullptr, 0, 3);
  }

void Renderer::drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& wview) {
  if(!settings.vsmEnabled) {
    vsm.cacheCtrl.invalidate();
    return;
    }
  FrameProfile::Scope timing(FrameProfile::Zone::EncodeShadows);
  FrameProfile::Scope vsmTiming(FrameProfile::Zone::EncodeVsm,
                                EncodeBatchOpt::isProfileMarkersEnabled(settings.encodeProfileMarkers));
  logVsmFrame(fId);
  ++vsm.frameNo;
  // After a cut, newly visible pages can still contain the proxy while
  // individual crowns arrive on the next frame. Refresh both frames.
  // Use explicit cuts. Fast continuous flight can exceed the TAA jump
  // threshold on every frame without changing the shot.
  const bool viewCut = camHistory.cuts!=vsm.crownViewCuts;
  const bool stableView = !viewCut && !vsm.previousViewCut;
  vsm.crownViewCuts = camHistory.cuts;
  vsm.previousViewCut = viewCut;

  static bool omniLights = true;
  const bool sunActive    = wview.mainLight().dir().y > Camera::minShadowY;
  const bool doVirtualFog = sunActive && sky.quality!=VolumetricLQ;

  auto& scene      = wview.sceneGlobals();
  auto& sceneUbo   = scene.uboGlobal[SceneGlobals::V_Main];
  auto& lightsSsbo = wview.lights().lightsSsbo();

  logVsmStats(wview);

  auto& vsmDbg   = usesImage2d(vsm.vsmDbg,   TextureFormat::R32U, 1, 1); // vsm_mark_omni_pages: debug writes are off
  auto& pageTbl  = usesImage3d(vsm.pageTbl,  TextureFormat::R32U, 32, 32, 16);
  auto& pageHiZ  = usesImage3d(vsm.pageHiZ,  TextureFormat::R32U, 32, 32, 16);
  if(vsm.pageData.isEmpty())
    vsm.pageDataInit = false;
  auto& pageData = usesZBuffer(vsm.pageData, shadowFormat,        8192, 8192);

  auto  pageCount   = uint32_t(vsm.pageData.w()/VSM_PAGE_SIZE) * uint32_t(vsm.pageData.h()/VSM_PAGE_SIZE);
  // zeroed when made: vsm_clear.comp takes the bins drawn the frame before from it (admitBits), none on the first
  auto& pageList    = usesSsboInit(vsm.pageList, shaders.vsmClear.sizeofBuffer(0, pageCount));
  auto& pageListTmp = usesSsbo(vsm.pageListTmp, shaders.vsmAllocPages.sizeofBuffer(3, pageCount));

  const uint32_t lightsTotal  = omniLights ? uint32_t(wview.lights().publishedCount()) : 0;
  const size_t   numOmniPages = lightsTotal*6;
  auto& pageTblOmni   = usesSsbo(vsm.pageTblOmni,   shaders.vsmClearOmni.sizeofBuffer(0, numOmniPages));
  auto& visibleLights = usesSsbo(vsm.visibleLights, shaders.vsmClearOmni.sizeofBuffer(1, lightsTotal ));

  wview.setVirtualShadowMap(true, pageData, pageTbl, pageHiZ, pageList);

  cmd.setFramebuffer({});
  cmd.setDebugMarker("VSM-pages");
  cmd.setBinding(0, pageList);
  cmd.setBinding(1, pageTbl);
  cmd.setBinding(2, pageHiZ);
  cmd.setPipeline(shaders.vsmClear);
  cmd.dispatchThreads(size_t(pageTbl.w()), size_t(pageTbl.h()), size_t(pageTbl.d()));

  if(omniLights) {
    cmd.setBinding(0, pageTblOmni);
    cmd.setBinding(1, visibleLights);
    cmd.setPipeline(shaders.vsmClearOmni);
    cmd.dispatchThreads(numOmniPages);

    struct Push { float znear; uint32_t lightsTotal; } push = {};
    push.znear       = scene.znear;
    push.lightsTotal = lightsTotal;
    cmd.setBinding(0, sceneUbo);
    cmd.setBinding(1, lightsSsbo);
    cmd.setBinding(2, visibleLights);
    cmd.setBinding(3, *scene.hiZ);
    cmd.setPushData(push);
    cmd.setPipeline(shaders.vsmCullLights);
    cmd.dispatchThreads(wview.lights().publishedCount());
    }

  if(sunActive) {
    cmd.setBinding(0, sceneUbo);
    cmd.setBinding(1, gbufDiffuse, Sampler::nearest());
    cmd.setBinding(2, gbufNormal,  Sampler::nearest());
    cmd.setBinding(3, zbuffer,     Sampler::nearest());
    cmd.setBinding(4, pageTbl);
    cmd.setBinding(5, pageHiZ);
    cmd.setPushData(settings.vsmMipBias);
    cmd.setPipeline(shaders.vsmMarkPages);
    cmd.dispatchThreads(zbuffer.size());
    }

  if(omniLights) {
    struct Push { Vec3 originLwc; float znear; float vsmMipBias; } push = {};
    push.originLwc  = scene.originLwc;
    push.znear      = scene.znear;
    push.vsmMipBias = settings.vsmMipBias;
    cmd.setBinding(0, sceneUbo);
    cmd.setBinding(1, gbufDiffuse, Sampler::nearest());
    cmd.setBinding(2, gbufNormal,  Sampler::nearest());
    cmd.setBinding(3, zbuffer,     Sampler::nearest());
    cmd.setBinding(4, lightsSsbo);
    cmd.setBinding(5, visibleLights);
    cmd.setBinding(6, pageTblOmni);
    cmd.setBinding(7, vsmDbg);
    cmd.setBinding(8, pageList);
    cmd.setPushData(&push, sizeof(push));
    cmd.setPipeline(shaders.vsmMarkOmniPages);
    cmd.dispatchThreads(zbuffer.size());

    const bool omniHystOn = VsmCache::enabled() && VsmCache::omniCacheEnabled() &&
                            vsm.omniCtrl.valid() && !vsm.omniFaceSlot.isEmpty() && !vsm.omniCacheMeta.isEmpty() &&
                            vsm.omniFaceSlot.byteSize() >= numOmniPages * sizeof(uint32_t);
    struct OmniPostPush { uint32_t lightsTotal, hysteresisOn, omniWorldEpoch, pad0; } postPush = {
      lightsTotal,
      omniHystOn ? 1u : 0u,
      vsm.omniCtrl.epoch(),
      0u,
      };
    cmd.setBinding(0, pageTblOmni);
    cmd.setBinding(1, omniHystOn ? vsm.omniFaceSlot  : pageTblOmni);
    cmd.setBinding(2, omniHystOn ? vsm.omniCacheMeta : pageTblOmni);
    cmd.setPushData(&postPush, sizeof(postPush));
    cmd.setPipeline(shaders.vsmPostprocessOmni);
    cmd.dispatchThreads(wview.lights().publishedCount());
    }

  // sky&fog
  if(doVirtualFog) {
    cmd.setDebugMarker("VSM-pages-epipolar");
    cmd.setBinding(0, epipolar.epTrace);
    cmd.setBinding(1, sceneUbo);
    cmd.setBinding(2, epipolar.epipoles);
    cmd.setBinding(3, pageTbl);
    cmd.setBinding(4, pageHiZ);
    cmd.setPipeline(shaders.vsmFogPages);
    cmd.dispatchThreads(epipolar.epTrace.size());
    }

  cmd.setDebugMarker("VSM-pages-alloc");
  if(sunActive) {
    // clump
    cmd.setBinding(0, pageList);
    cmd.setBinding(1, pageTbl);
    cmd.setPipeline(shaders.vsmClumpPages);
    cmd.dispatchThreads(size_t(pageTbl.w()), size_t(pageTbl.h()), size_t(pageTbl.d()));
    }

  cmd.setBinding(0, pageList);
  cmd.setBinding(1, pageTbl);
  cmd.setBinding(2, pageTblOmni);
  cmd.setBinding(3, pageListTmp);
  cmd.setBinding(4, scene.vsmDbg);
  // list
  cmd.setPipeline(shaders.vsmListPages);
  if(omniLights)
    cmd.dispatch(size_t(pageTbl.d() + 1)); else
    cmd.dispatch(size_t(pageTbl.d()));

  cmd.setPipeline(shaders.vsmAllocPages);
  cmd.dispatch(1);

  // hor-merge (sun pages only)
  if(sunActive) {
    cmd.setPipeline(shaders.vsmMergePages);
    cmd.dispatch(1);
    }

  auto* geometryStats = settings.vsmStatsFrames ? &usesSsbo(vsm.geometryStats, sizeof(VsmGeometryCpu)) : nullptr;
  // Static and dynamic visibility share the queue. Snapshot it before the next reset.
  vsm.voxelPasses[fId] = 0;
  auto copyPassStats = [&](const StorageBuffer& pages, DrawCommands::VsmPassMode mode) {
    if(!settings.vsmStatsFrames)
      return;
    const auto pool = ClusterPagePool::inst().cullBindingsSnapshot(&wview.visualObjects());
    const bool vox = pool.hasActiveInstances && pool.hasVsmVoxelQueue &&
                     VisBuffer::naniteVoxelsEnabled() && !shaders.vsmVoxelRaster.isEmpty();
    const bool disp = pool.hasActiveInstances && pool.hasVsmDispQueue &&
                      Displacement::enabled() && Shaders::options().doMaterialMaps && !shaders.vsmDispSplit.isEmpty();
    const uint32_t push[8] = {uint32_t(mode),uint32_t(disp),pool.vsmDispCapacity,uint32_t(vox),pool.vsmVoxelCapacity};
    vsm.sunCached[fId] = mode!=DrawCommands::VsmPassMode::All;
    auto& counts = vsm.sunPagesRead[fId][mode==DrawCommands::VsmPassMode::StaticDirty ? 0 : 1];
    if(counts.isEmpty())
      counts = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, sizeof(VsmSunPageCounts));
    cmd.setFramebuffer({});
    cmd.setBinding(0, pages);
    cmd.setBinding(1, vsm.sunCached[fId] ? vsm.frameTileStatic : pages);
    cmd.setBinding(2, counts);
    cmd.setBinding(7, *pool.vsmDispClusters);
    cmd.setBinding(8, *pool.vsmDispInd);
    cmd.setBinding(9, *pool.vsmVoxelClusters);
    cmd.setBinding(10, *pool.vsmVoxelInd);
    cmd.setPushData(push, sizeof(push));
    cmd.setPipeline(shaders.vsmPageStats);
    cmd.dispatch(1u);
    if(!vox)
      return;
    auto& dst = vsm.voxelRead[fId][vsm.voxelPasses[fId]++];
    if(dst.isEmpty())
      dst = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, ClusterPagePool::VsmVoxelWords * sizeof(uint32_t));
    cmd.setBinding(0, dst);
    cmd.setBinding(1, *pool.vsmVoxelInd);
    cmd.setPipeline(shaders.copyBuf);
    cmd.dispatchThreads(ClusterPagePool::VsmVoxelWords);
    };
  const bool omniCacheOn = omniLights && VsmCache::omniCacheEnabled();
  const bool useStaticCache = (sunActive || omniCacheOn) && VsmCache::enabled() &&
                              !shaders.vsmCacheSync.isEmpty() && !shaders.vsmOmniCacheSync.isEmpty() &&
                              !shaders.vsmPagePrepare.isEmpty() && !shaders.vsmCacheClear.isEmpty() &&
                              !shaders.vsmCacheCopy.isEmpty();
  if(!useStaticCache || !sunActive)
    vsm.cacheCtrl.invalidate();
  if(useStaticCache) {
    auto& ctrl = vsm.cacheCtrl;
    VsmCache::SyncPush syncPush;
    // Late pages wait for their turns, and the copy to the frame's atlas moves a page to the current depth range.
    const bool gradual = ClusterPagePool::bvhEnabled() && ClusterPagePool::nearCrownsCached() && VsmCache::lateTurns()!=0u;
    // Taken in prepareFrame: the next tick may already be moving objects whose instances this frame has not seen.
    const auto&    changes   = vsm.changes;
    const uint64_t staticRev = changes.rev;
    if(sunActive && (!ctrl.valid() || staticRev!=ctrl.revision())) {
      if(!changes.full && (!changes.hasBounds || syncPush.project(scene.vsmView(), scene.vsmPageOrigin(), changes.lo, changes.hi)))
        ctrl.advance(changes.from, staticRev);
      if(gradual)
        syncPush.phase = syncPush.phase==VsmCache::SyncPush::Probe ? VsmCache::SyncPush::Mark : VsmCache::SyncPush::Sync;
      }
    const int32_t depthStep = gradual ? VsmSunGrid::View::depthStep(scene.vsmDepthAnchor()) : 0;
    const bool sunInvalidated = sunActive && ctrl.update(wview.mainLight().dir(), gradual ? 0.5f : scene.vsmDepthAnchor(),
                                                         staticRev, Displacement::enabled(), false, gradual);
    const bool sunHardReset   = sunInvalidated && ctrl.hardReset();
    if(settings.vsmStatsFrames && sunInvalidated)
      Log::i("vsm sun epoch ", vsm.frameNo, sunHardReset ? " reset by " : " mips ", sunHardReset ? ctrl.resetCause() : "", ctrl.dirtyMipMask());
    // A gradual sun rotation renews single mips. The others keep their pages, so added casters still need the probe.
    if(sunHardReset)
      syncPush.phase = VsmCache::SyncPush::Sync;
    std::copy(ctrl.mipEpochs().begin(), ctrl.mipEpochs().end(), syncPush.mipEpoch);
    syncPush.resetEpoch = ctrl.resetEpoch();
    auto& device = Resources::device();
    if(vsm.staticPageData.isEmpty())
      vsm.staticPageInit = false;
    auto& staticPageData = usesZBuffer(vsm.staticPageData, shadowFormat, 8192, 8192);
    const size_t dirtyBytes = (shaders.vsmClear.sizeofBuffer(0, pageCount) + 15u) & ~size_t(15u);
    auto& dirtyPageList   = usesSsbo(vsm.dirtyPageList, dirtyBytes);
    auto& cacheTags       = usesSsboInit(vsm.cacheTags, VsmCache::ToroidalCells * sizeof(int32_t) * 4u);
    auto& cacheAlloc      = usesSsboInit(vsm.cacheAlloc, 2u * sizeof(uint32_t));
    auto& cacheDraw       = usesSsbo(vsm.cacheDraw, VsmCache::CacheDrawWords * sizeof(uint32_t));
    auto& dirtySlots      = usesSsbo(vsm.dirtySlots, size_t(pageCount) * sizeof(uint32_t));
    auto& copyPairs       = usesSsbo(vsm.copyPairs,  size_t(pageCount) * sizeof(uint32_t) * 2u);
    auto& frameTileStatic = usesSsbo(vsm.frameTileStatic, size_t(pageCount) * sizeof(uint32_t));
    auto& staticTileGen   = usesSsboInit(vsm.staticTileGen, size_t(pageCount) * sizeof(uint32_t));
    auto& pageDataOwner   = usesSsboInit(vsm.pageDataOwner, size_t(pageCount) * sizeof(uint32_t) * 4u);
    auto& pagePrepDraw    = usesSsbo(vsm.pagePrepDraw, 12u * sizeof(uint32_t));
    auto& pageClearSlots  = usesSsbo(vsm.pageClearSlots, size_t(pageCount) * sizeof(uint32_t));

    const size_t faceSlotBytes = std::max<size_t>(1u, numOmniPages) * sizeof(uint32_t);
    const bool   faceSlotGrow  = vsm.omniFaceSlot.byteSize() < faceSlotBytes;
    auto& omniFaceSlot  = usesSsboInit(vsm.omniFaceSlot, faceSlotBytes);
    auto& omniCacheMeta = usesSsboInit(vsm.omniCacheMeta, VsmCache::OmniTotalSlots * sizeof(uint32_t) * 4u);
    const bool omniInvalidated = vsm.omniCtrl.update(staticRev, faceSlotGrow);

    const bool useFusedReset = EncodeBatchOpt::isBatchEnabled() && !shaders.vsmCacheReset.isEmpty() &&
                               (pageCount % 4u) == 0u;
    if(vsm.cacheAllocZero.isEmpty()) {
      const uint32_t z[2] = {0u, 0u};
      vsm.cacheAllocZero = device.ssbo(z, sizeof(z));
      }
    if(!useFusedReset && vsm.cacheDrawZero.isEmpty()) {
      const uint32_t d[VsmCache::CacheDrawWords] = {
        6u, 0u, 0u, 0u, // [0..3]   staticPageData clear indirect (6 verts/quad, instanceCount=0)
        0u, 1u, 1u, 0u, // [4..7]   vsmVisibilityPass dispatchIndirect
        0u, 0u, 0u, 0u, // [8]=dirty, [9]=hasDirty, [10]=sunHits, [11]=sunMisses
        0u, 0u, 0u, 0u, // [12]=omniHits, [13]=omniMisses, [14..15]=pad
        0u, 1u, 1u, 0u, // [16..19] vsmCullMeshlets dispatchIndirect
        0u, 1u, 1u, 0u, // [20..23] ClusterPagePool::cullVsm dispatchIndirect
        0u, 1u, 1u, 0u, // [24..27] reserved (vsmPackDraw0 gate)
        };
      vsm.cacheDrawZero = device.ssbo(d, sizeof(d));
      }
    if(vsm.pagePrepDrawZero.isEmpty()) {
      const uint32_t p[12] = {
        6u, 0u, 0u, 0u, // [0..3] pageData clear indirect (uncached tiles)
        6u, 0u, 0u, 0u, // [4..7] pageData copy indirect  (stale/dynamic-restored tiles)
        0u, 0u, 0u, 0u, // [8]=clearCnt, [9]=copyCnt, [10]=skipCnt, [11]=dynTileCnt
        };
      vsm.pagePrepDrawZero = device.ssbo(p, sizeof(p));
      }
    if(!useFusedReset && vsm.frameTileUnused.byteSize() < size_t(pageCount) * sizeof(uint32_t)) {
      std::vector<uint32_t> unused(pageCount, 0xFFFFFFFFu);
      vsm.frameTileUnused = device.ssbo(unused.data(), unused.size() * sizeof(uint32_t));
      }

    ++vsm.omniCacheFrame;
    if(vsm.omniCacheFrame == 0u)
      vsm.omniCacheFrame = 1u;

    cmd.setDebugMarker("VSM-cache-sync");
    cmd.setFramebuffer({});
    const uint32_t dirtyVec4 = uint32_t(dirtyBytes / 16u);
    if(useFusedReset) {
      const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(device.properties().compute.maxGroups.x));
      const uint32_t pageVec4   = pageCount / 4u;
      const uint32_t maxVec4    = std::max({dirtyVec4, pageVec4, faceSlotGrow ? VsmCache::OmniTotalSlots : 0u, 1u});
      const uint32_t groups     = std::min((maxVec4 + 63u) / 64u, maxGroupsX);
      struct CacheResetPush {
        uint32_t dirtyVec4;
        uint32_t pageVec4;
        uint32_t omniMetaVec4;
        uint32_t clearOmniMeta;
        uint32_t clearCacheAlloc;
        uint32_t pad0;
        uint32_t pad1;
        uint32_t pad2;
        } resetPush = {
        dirtyVec4,
        pageVec4,
        VsmCache::OmniTotalSlots,
        faceSlotGrow ? 1u : 0u,
        sunHardReset ? 1u : 0u,
        0u, 0u, 0u,
        };
      static_assert(sizeof(CacheResetPush) == 32);
      cmd.setBinding(0, dirtyPageList);
      cmd.setBinding(1, omniCacheMeta);
      cmd.setBinding(2, cacheDraw);
      cmd.setBinding(3, frameTileStatic);
      cmd.setBinding(4, cacheAlloc);
      cmd.setPushData(resetPush);
      cmd.setPipeline(shaders.vsmCacheReset);
      cmd.dispatch(groups);
      } else {
      cmd.setBinding(0, dirtyPageList);
      cmd.setPushData(&dirtyVec4, sizeof(dirtyVec4));
      cmd.setPipeline(shaders.visClear);
      cmd.dispatchThreads(dirtyVec4);

      if(faceSlotGrow) {
        const uint32_t metaVec4 = VsmCache::OmniTotalSlots;
        cmd.setBinding(0, omniCacheMeta);
        cmd.setPushData(&metaVec4, sizeof(metaVec4));
        cmd.setPipeline(shaders.visClear);
        cmd.dispatchThreads(metaVec4);
        }

      cmd.setBinding(0, cacheDraw);
      cmd.setBinding(1, vsm.cacheDrawZero);
      cmd.setPipeline(shaders.copyBuf);
      cmd.dispatchThreads(VsmCache::CacheDrawWords);

      cmd.setBinding(0, frameTileStatic);
      cmd.setBinding(1, vsm.frameTileUnused);
      cmd.setPipeline(shaders.copyBuf);
      cmd.dispatchThreads(pageCount);

      if(sunHardReset) {
        cmd.setBinding(0, cacheAlloc);
        cmd.setBinding(1, vsm.cacheAllocZero);
        cmd.setPipeline(shaders.copyBuf);
        cmd.dispatchThreads(2u);
        }
      }

    const bool nearCrowns = sunActive && ClusterPagePool::bvhEnabled() && ClusterPagePool::nearCrownsCached();
    if(sunActive) {
      const bool handoff = changes.sectorSwitch && !changes.crownEdit &&
                           syncPush.phase==VsmCache::SyncPush::Mark;
      if(ClusterPagePool::bvhEnabled() && !shaders.vsmCacheCrowns.isEmpty()) {
        if(sunHardReset)
          vsm.crownCount = 0;
        cmd.setDebugMarker("VSM-cache-crowns");
        ClusterPagePool::inst().syncCrownShadows(cmd,scene,wview.visualObjects(),cacheTags,
                                                 vsm.crownHistory,vsm.crownCount,uint32_t(vsm.frameNo),
                                                 stableView && handoff);
        cmd.setDebugMarker("VSM-cache-sync");
        }
      cmd.setBinding(0, nearCrowns ? scene.uboGlobal[SceneGlobals::V_Vsm] : sceneUbo);
      cmd.setBinding(1, pageTbl);
      cmd.setBinding(2, cacheTags);
      cmd.setBinding(3, cacheAlloc);
      cmd.setBinding(4, cacheDraw);
      cmd.setBinding(5, dirtyPageList);
      cmd.setBinding(6, dirtySlots);
      cmd.setBinding(7, frameTileStatic);
      cmd.setBinding(8, staticTileGen);
      if(nearCrowns)
        cmd.setBinding(10, usesSsboInit(vsm.staticDepthStep, VsmCache::MaxSunPhysicalPages*sizeof(int32_t)));
      if(nearCrowns)
        cmd.setBinding(9, usesSsboInit(vsm.nearBudget, VsmCache::NearBudgetWords*sizeof(uint32_t)));
      cmd.setPipeline(nearCrowns ? shaders.vsmCacheSyncNear : shaders.vsmCacheSync);
      VsmCache::NearSyncPush nearPush;
      nearPush.frame = uint32_t(vsm.frameNo);
      // At grazing angles a page covers a long strip of forest. Keep
      // the normal budget once the ground footprint exceeds twice its area.
      nearPush.sectorCut = uint32_t(!stableView && handoff && wview.mainLight().dir().y>=0.5f);
      nearPush.lateTurns = VsmCache::lateTurns();
      nearPush.depthStep = depthStep;
      nearPush.reset     = sunHardReset ? 1u : 0u;
      ctrl.lateLags(nearPush.lateLag);
      if(nearCrowns && ClusterPagePool::inst().hasShoots()) {
        const Vec3 eye = scene.camPos();
        if((eye-vsm.nearEye).quadLength()>0.01f)
          vsm.nearTurns = VsmCache::NearTurns;
        vsm.nearEye = eye;
        if(vsm.nearTurns>0) {
          // outerRadius() of shoot_select.glsl for the shadow pass
          const float height = float(scene.screenRes().y);
          nearPush.nearReach = 3.f*std::max(std::clamp(height*(100.f/1440.f), 0.f, 100.f),
                                            0.05f*std::abs(scene.verticalProjection())*height);
          nearPush.nearTurn  = vsm.nearTurn++ % VsmCache::NearTurns;
          vsm.nearTurns--;
          }
        }
      const auto pushSync = [&] {
        nearPush.sync = syncPush;
        if(nearCrowns)
          cmd.setPushData(nearPush); else
          cmd.setPushData(syncPush);
        };
      if(syncPush.phase==VsmCache::SyncPush::Probe) {
        pushSync();
        cmd.dispatchThreads(size_t(pageTbl.w()), size_t(pageTbl.h()), size_t(pageTbl.d()));
        syncPush.phase = VsmCache::SyncPush::Apply;
        }
      pushSync();
      cmd.dispatchThreads(size_t(pageTbl.w()), size_t(pageTbl.h()), size_t(pageTbl.d()));
      }

    const bool batchOpt = EncodeBatchOpt::isBatchEnabled();
    ClusterPagePool::CullBindingsSnapshot poolSnap;
    if(batchOpt)
      poolSnap = ClusterPagePool::inst().cullBindingsSnapshot(&wview.visualObjects());

    {
      const auto& lightEpochs = wview.lights().lightSpatialEpochs();
      const uint32_t visGroupsX   = (wview.vsmClusterCount() + 1023u) / 1024u;
      const uint32_t visGroupsY   = uint32_t(pageTbl.d() + 1);
      const uint32_t cullGroupsX  = DrawCommands::VsmCullGroups;
      const uint32_t pagedGroupsX = batchOpt
                                      ? poolSnap.vsmInstGroupCount
                                      : ClusterPagePool::inst().vsmInstGroupCount(&wview.visualObjects());
      struct OmniSyncPush {
        uint32_t omniWorldEpoch, frameNo, omniCacheOn, lightsTotal;
        uint32_t visGroupsX, visGroupsY, cullGroupsX, pagedGroupsX;
        } op = {
        vsm.omniCtrl.epoch(),
        vsm.omniCacheFrame,
        (omniCacheOn && !lightEpochs.isEmpty()) ? 1u : 0u,
        !lightEpochs.isEmpty() ? lightsTotal : 0u,
        visGroupsX,
        visGroupsY,
        cullGroupsX,
        pagedGroupsX,
        };
      static_assert(sizeof(OmniSyncPush) == 32);
      cmd.setBinding(0, pageList);
      cmd.setBinding(1, dirtyPageList);
      cmd.setBinding(2, !lightEpochs.isEmpty() ? lightEpochs : vsm.cacheAllocZero);
      cmd.setBinding(3, omniFaceSlot);
      cmd.setBinding(4, omniCacheMeta);
      cmd.setBinding(5, frameTileStatic);
      cmd.setBinding(6, staticTileGen);
      cmd.setBinding(7, cacheDraw);
      cmd.setBinding(8, dirtySlots);
      cmd.setPushData(op);
      cmd.setPipeline(shaders.vsmOmniCacheSync);
      cmd.dispatch(1u);
    }
    (void)omniInvalidated;

    cmd.setDebugMarker("VSM-static-dirty");
    ClusterPagePool::inst().dropShootBudget();
    const auto* dirtyInd = VsmCache::isEmptySkipEnabled(settings.vsmEmptySkip) ? &cacheDraw : nullptr;
    wview.visibilityVsm(cmd, nullptr, &dirtyPageList, DrawCommands::VsmPassMode::StaticDirty, dirtyInd);
    if(nearCrowns) {
      // Without a decision about contours in this very pass there were none to fall back to.
      const auto* budget = ClusterPagePool::inst().shootBudgetSsbo();
      cmd.setFramebuffer({});
      cmd.setBinding(0, sceneUbo);
      cmd.setBinding(1, cacheTags);
      cmd.setBinding(2, dirtyPageList);
      cmd.setBinding(3, vsm.nearBudget);
      cmd.setBinding(4, budget!=nullptr ? *budget : vsm.cacheAllocZero);
      cmd.setPipeline(shaders.vsmCacheRetry);
      for(uint32_t finish=0; finish<2; ++finish) {
        const struct { uint32_t finish, pairCap, reset; } retry = {finish, DrawCommands::vsmPairCap(), sunHardReset ? 1u : 0u};
        cmd.setPushData(retry);
        if(finish==0)
          cmd.dispatchThreads(VsmCache::MaxSunPhysicalPages); else
          cmd.dispatch(1u);
        }
      }
    if(!vsm.staticPageInit) {
      cmd.setFramebuffer({}, {staticPageData, 0.f, Tempest::Preserve});
      vsm.staticPageInit = true;
      } else {
      cmd.setFramebuffer({}, {staticPageData, Tempest::Preserve, Tempest::Preserve});
      cmd.setBinding(0, dirtySlots);
      cmd.setPipeline(shaders.vsmCacheClear);
      cmd.drawIndirect(cacheDraw, 0u);
      }
    cmd.setDebugMarker("VSM-static-draw");
    wview.drawVsm(cmd, &dirtyPageList);
    copyPassStats(dirtyPageList, DrawCommands::VsmPassMode::StaticDirty);

    cmd.setDebugMarker("VSM-dynamic-overlay");
    cmd.setFramebuffer({});
    wview.visibilityVsm(cmd, geometryStats, &pageList, DrawCommands::VsmPassMode::DynamicOverlay);
    if(settings.vsmStatsFrames)
      copyVsmFrame(cmd, fId);
    if(settings.vsmStatsFrames)
      wview.logVsmShadowProbe(vsm.frameNo);

    cmd.setDebugMarker("VSM-page-prepare");
    cmd.setFramebuffer({});
    cmd.setBinding(0, pagePrepDraw);
    cmd.setBinding(1, vsm.pagePrepDrawZero);
    cmd.setPipeline(shaders.copyBuf);
    cmd.dispatchThreads(12u);

    const bool fullResetPageData = !vsm.pageDataInit;
    bool hasVsmDisp = false;
    uint32_t vsmDispCap = 0u;
    const StorageBuffer* vsmDispCl  = &vsm.pagePrepDrawZero;
    const StorageBuffer* vsmDispInd = &vsm.pagePrepDrawZero;
    bool hasVsmVoxel = false;
    uint32_t vsmVoxCap = 0u;
    const StorageBuffer* vsmVoxCl  = &vsm.pagePrepDrawZero;
    const StorageBuffer* vsmVoxInd = &vsm.pagePrepDrawZero;
    if(batchOpt) {
      if((!poolSnap.hasVsmDispQueue && Displacement::enabled()) ||
         (!poolSnap.hasVsmVoxelQueue && VisBuffer::naniteVoxelsEnabled()))
        poolSnap = ClusterPagePool::inst().cullBindingsSnapshot(&wview.visualObjects());
      hasVsmDisp = poolSnap.hasVsmDispQueue && Displacement::enabled();
      if(hasVsmDisp) {
        vsmDispCap = poolSnap.vsmDispCapacity;
        vsmDispCl  = poolSnap.vsmDispClusters;
        vsmDispInd = poolSnap.vsmDispInd;
        }
      hasVsmVoxel = poolSnap.hasVsmVoxelQueue && VisBuffer::naniteVoxelsEnabled();
      if(hasVsmVoxel) {
        vsmVoxCap = poolSnap.vsmVoxelCapacity;
        vsmVoxCl  = poolSnap.vsmVoxelClusters;
        vsmVoxInd = poolSnap.vsmVoxelInd;
        }
      } else {
      auto& pool = ClusterPagePool::inst();
      hasVsmDisp = pool.hasVsmDispQueue() && Displacement::enabled();
      if(hasVsmDisp) {
        vsmDispCap = pool.vsmDispCapacity();
        vsmDispCl  = &pool.vsmDispClustersSsbo();
        vsmDispInd = &pool.vsmDispIndSsbo();
        }
      hasVsmVoxel = pool.hasVsmVoxelQueue() && VisBuffer::naniteVoxelsEnabled();
      if(hasVsmVoxel) {
        vsmVoxCap = pool.vsmVoxelCapacity();
        vsmVoxCl  = &pool.vsmVoxelClustersSsbo();
        vsmVoxInd = &pool.vsmVoxelIndSsbo();
        }
      }
    struct PrepPush { uint32_t fullReset, hasVsmDisp, dispCap, hasVsmVoxel, voxCap; int32_t depthStep; uint32_t shifted, pad; } pp = {
      fullResetPageData ? 1u : 0u,
      hasVsmDisp ? 1u : 0u,
      vsmDispCap,
      hasVsmVoxel ? 1u : 0u,
      vsmVoxCap,
      depthStep, gradual && sunActive ? 1u : 0u, 0u,
      };
    cmd.setBinding(0, pageList);
    cmd.setBinding(1, frameTileStatic);
    cmd.setBinding(2, staticTileGen);
    cmd.setBinding(3, pageDataOwner);
    cmd.setBinding(4, pagePrepDraw);
    cmd.setBinding(5, pageClearSlots);
    cmd.setBinding(6, copyPairs);
    cmd.setBinding(7, *vsmDispCl);
    cmd.setBinding(8, *vsmDispInd);
    cmd.setBinding(9, *vsmVoxCl);
    cmd.setBinding(10, *vsmVoxInd);
    cmd.setBinding(11, usesSsboInit(vsm.staticDepthStep, VsmCache::MaxSunPhysicalPages*sizeof(int32_t)));
    cmd.setPushData(pp);
    cmd.setPipeline(shaders.vsmPagePrepare);
    cmd.dispatch(1u);

    cmd.setDebugMarker("VSM-rendering");
    if(fullResetPageData) {
      cmd.setFramebuffer({}, {pageData, 0.f, Tempest::Preserve});
      vsm.pageDataInit = true;
      } else {
      cmd.setFramebuffer({}, {pageData, Tempest::Preserve, Tempest::Preserve});
      cmd.setBinding(0, pageClearSlots);
      cmd.setPipeline(shaders.vsmCacheClear);
      cmd.drawIndirect(pagePrepDraw, 0u);
      }
    cmd.setBinding(0, copyPairs);
    cmd.setBinding(1, staticPageData);
    cmd.setPipeline(shaders.vsmCacheCopy);
    cmd.drawIndirect(pagePrepDraw, 16u);
    wview.drawVsm(cmd, &pageList);
    copyPassStats(pageList, DrawCommands::VsmPassMode::DynamicOverlay);
    } else {
    vsm.pageDataInit = false;
    cmd.setDebugMarker("VSM-visibility");
    wview.visibilityVsm(cmd, geometryStats);
    if(settings.vsmStatsFrames)
      copyVsmFrame(cmd, fId);
    if(settings.vsmStatsFrames)
      wview.logVsmShadowProbe(vsm.frameNo);

    cmd.setDebugMarker("VSM-rendering");
    cmd.setFramebuffer({}, {pageData, 0.f, Tempest::Preserve});
    wview.drawVsm(cmd);
    copyPassStats(pageList, DrawCommands::VsmPassMode::All);
    }
  }

void Renderer::logVsmStats(const WorldView& wview) {
  // JIVAT_VSM_STATS=1: the previous frames' counters (VsmHeader, vsm_common.glsl) once in 5 s; a read waits
  // for the GPU, so without the variable nothing is read back
  if(!settings.vsmStats || vsm.pageList.isEmpty() || vsm.visibleLights.isEmpty())
    return;
  const uint64_t now = Application::tickCount();
  if(vsm.statsTime!=0 && now<vsm.statsTime+5000)
    return;
  vsm.statsTime = now;

  VsmHeaderCpu h = {};
  uint32_t visibleLights = 0;
  auto& device = Resources::device();
  device.waitIdle();
  device.readBytes(vsm.pageList,      &h,             sizeof(h));
  device.readBytes(vsm.visibleLights, &visibleLights, sizeof(visibleLights));
  uint32_t cd[16] = {}, pd[12] = {};
  const bool hasCacheStats = !vsm.cacheDraw.isEmpty() && !vsm.pagePrepDraw.isEmpty();
  if(hasCacheStats) {
    device.readBytes(vsm.cacheDraw,    cd, sizeof(cd));
    device.readBytes(vsm.pagePrepDraw, pd, sizeof(pd));
    }

  const uint32_t poolPages = uint32_t(vsm.pageData.w()/VSM_PAGE_SIZE) * uint32_t(vsm.pageData.h()/VSM_PAGE_SIZE);
  const uint32_t dropped   = h.pageListCount>h.pagePlaced ? h.pageListCount-h.pagePlaced : 0;
  const uint32_t cap       = DrawCommands::vsmPairCap();
  uint64_t demand = 0;
  for(auto d:h.pairDemand)
    demand += d;
  // meshletCount: the pairs drawn; demand: the pairs the meshlets' test keeps, whole clusters: before it (a cluster's
  // all meshlets in every entry its sphere touches); OVERFLOW: the demand is past the cap and classes are dropped
  Log::i("vsm stats: pageCount = ", h.pageCount, "/", poolPages,
         ", entries = ", h.pageListCount, " (sun ", h.pageListCount-h.pageOmniCount, ", pageOmniCount ", h.pageOmniCount, ")",
         ", placed = ", h.pagePlaced, ", dropped = ", dropped,
         ", meshletCount = ", h.meshletCount, "/", cap,
         ", demand = ", demand, (demand>cap ? " OVERFLOW" : ""), " (whole clusters ", h.clusterPairs, ")",
         ", candidates = ", h.candidateCount, (h.candidateCount>cap ? " LOST" : ""),
         ", spilled = ", h.pairSpill,
         ", lights = ", visibleLights, "/", uint32_t(wview.lights().publishedCount()),
         ", tile lights max = ", h.omniTileLightsMax, ", tiles over limit = ", h.omniTileOverflow,
         ", uncached omni/sun = ", h.uncachedOmniCount, "/", h.uncachedSunCount);
  if(hasCacheStats) {
    Log::i("vsm cache: sun hit/miss = ", cd[10], "/", cd[11],
           ", omni hit/miss = ", cd[12], "/", cd[13],
           " (marked ", cd[14], ", epoch ", cd[15], ")",
           ", dirtyTiles = ", cd[8],
           ", pageData copy/skip/clear/dyn = ", pd[9], "/", pd[10], "/", pd[8], "/", pd[11]);
    }
  // the pairs of the lamps and of each sun's mip with any, and how many of them the bins left out this frame
  // (vsm_cull_meshlets.comp) did not draw
  const auto drawn = [&](uint32_t bin) { return vsmBinSet(h.admitBits, bin); };
  std::string classes;
  for(uint32_t c=0; c<17; ++c) {
    const uint32_t first = c==0 ? 0 : 16+(c-1)*16;
    uint32_t sum = 0, left = 0;
    for(uint32_t bin=first; bin<first+16; ++bin) {
      sum += h.pairDemand[bin];
      if(!drawn(bin))
        left += h.pairDemand[bin];
      }
    if(sum==0)
      continue;
    classes += (c==0 ? std::string(" lamps ") : " mip" + std::to_string(c-1) + " ") + std::to_string(sum);
    if(left>0)
      classes += " (left out " + std::to_string(left) + ")";
    }
  Log::i("vsm pairs by class:", classes);

  // the lamp filter's counters of one frame (light_vsm_probe), then the next frame is counted
  if(lights.directLightPso!=&Shaders::inst().lightsVsmProbe || vsm.lampProbe.isEmpty())
    return;
  uint32_t p[16] = {};
  if(vsm.lampCounted) {
    device.readBytes(vsm.lampProbe, p, sizeof(p));
    const auto share = [](uint32_t a, uint32_t b) { return b==0 ? 0.0 : double(a)/double(b); };
    const uint32_t filtered = p[8]+p[9]+p[10]+p[11]+p[12]+p[13];
    Log::i("vsm lamp stats: pairs = ", p[0], ", pixels = ", p[1], ", lamps per pixel = ", share(p[0], p[1]),
           ", past faint = ", p[2], ", out after 4 taps = ", share(p[3]+p[4], p[2]),
           " (lit ", share(p[3], p[2]), ", blocked ", share(p[4], p[2]), ")",
           ", taps per pixel = ", share(p[5], p[2]),
           ", neighbour checks = ", share(p[6], p[5]), ", neighbour taps = ", share(p[7], p[5]));
    Log::i("vsm lamp filter: filtered = ", filtered, ", penumbra texels <=1 ", share(p[8], filtered),
           " <=1.5 ", share(p[9], filtered), " <=2 ", share(p[10], filtered), " <=3 ", share(p[11], filtered),
           " <=6 ", share(p[12], filtered), " >6 ", share(p[13], filtered),
           ", search at floor = ", share(p[14], p[3]+p[4]+filtered), ", four-tap filter = ", share(p[15], filtered));
    }
  std::memset(p, 0, sizeof(p));
  vsm.lampProbe.update(p, 0, sizeof(p));
  vsm.lampArmed = true;
  }

void Renderer::copyVsmFrame(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  // JIVAT_VSM_STATS=frames: VsmHeader after the meshlets' pass, into this frame slot's buffer the CPU can read
  if(!settings.vsmStatsFrames)
    return;
  auto& dst = vsm.frameStats[fId];
  if(dst.isEmpty())
    dst = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, sizeof(VsmHeaderCpu));
  cmd.setFramebuffer({});
  cmd.setDebugMarker("VSM-frame-stats");
  cmd.setBinding(0, dst);
  cmd.setBinding(1, vsm.pageList);
  cmd.setPipeline(shaders.copyBuf);
  cmd.dispatchThreads(sizeof(VsmHeaderCpu)/sizeof(uint32_t));
  auto& geometry = vsm.geometryRead[fId];
  if(geometry.isEmpty())
    geometry = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, sizeof(VsmGeometryCpu));
  cmd.setBinding(0, geometry);
  cmd.setBinding(1, vsm.geometryStats);
  cmd.dispatchThreads(sizeof(VsmGeometryCpu)/sizeof(uint32_t));
  vsm.frameStatsNo     [fId] = vsm.frameNo;
  vsm.frameStatsWritten[fId] = true;
  }

void Renderer::logVsmFrame(uint8_t fId) {
  // JIVAT_VSM_STATS=frames: a line for the frame this slot drew last time - its fence has been waited for, so
  // nothing waits for the GPU. The bins of pairs (vsm_cull_meshlets.comp, admit()): the demand of each, drawn (+) or
  // left out (-); the selection admit() makes of this demand and of the bins of the frame before, made again here
  // (gpu==cpu), and whether the bins it took for the frame before's are the ones that frame drew (prev==last)
  if(!settings.vsmStatsFrames || !vsm.frameStatsWritten[fId] || vsm.frameStats[fId].isEmpty())
    return;
  vsm.frameStatsWritten[fId] = false;
  VsmHeaderCpu h = {};
  Resources::device().readBytes(vsm.frameStats[fId], &h, sizeof(h));
  const uint64_t no  = vsm.frameStatsNo[fId];
  const uint32_t cap = DrawCommands::vsmPairCap();

  uint32_t cpu[VsmBinWords] = {};
  uint32_t sum = 0;
  for(uint32_t bin=0; bin<VsmPairBins; ++bin) {
    const uint32_t d     = h.pairDemand[bin];
    const uint32_t limit = vsmBinSet(h.admitPrevBits, bin) ? cap : cap - cap/8u;
    if(d>limit || sum>limit-d)
      break;
    sum += d;
    cpu[bin/32] |= 1u << (bin%32);
    }

  uint64_t demand = 0, admitted = 0;
  uint32_t cut    = VsmPairBins;
  std::string bins;
  for(uint32_t bin=0; bin<VsmPairBins; ++bin) {
    const uint32_t d  = h.pairDemand[bin];
    const bool     in = vsmBinSet(h.admitBits, bin);
    demand += d;
    if(in)
      admitted += d;
    if(!in && cut==VsmPairBins)
      cut = bin;
    if(d>0)
      bins += " " + vsmBinName(bin) + (in ? "+" : "-") + std::to_string(d);
    }
  // a bench's shot draws a second frame through the same slot, so a frame may come before the one ahead of it: the
  // pair is checked by whichever of the two comes second
  const size_t   last     = size_t(no-1)%4;
  const size_t   next     = size_t(no+1)%4;
  const bool     sameCpu  = std::equal(std::begin(cpu), std::end(cpu), std::begin(h.admitBits));
  const bool     hasLast  = no>1 && vsm.frameLoggedNo[last]==no-1;
  const bool     sameLast = std::equal(std::begin(vsm.frameLoggedAdmit[last]), std::end(vsm.frameLoggedAdmit[last]),
                                       std::begin(h.admitPrevBits));
  const bool     hasNext  = vsm.frameLoggedNo[next]==no+1;
  const bool     sameNext = std::equal(std::begin(vsm.frameLoggedPrev[next]), std::end(vsm.frameLoggedPrev[next]),
                                       std::begin(h.admitBits));
  std::string cutText = vsmBinName(cut);
  if(cut<VsmPairBins)
    cutText += " " + std::to_string(h.pairDemand[cut]) + (vsmBinSet(h.admitPrevBits, cut) ? " drawn before" : " left out before");
  Log::i("vsm frame ", no, ": candidates ", h.candidateCount, (h.candidateCount>cap ? " LOST" : ""),
         ", entries ", h.pageListCount, " (omni ", h.pageOmniCount, "), drawn ", h.meshletCount, ", demand ", demand,
         ", admitted ", admitted, ", cut ", cutText, ", ", (sameCpu ? "gpu==cpu" : "GPU!=CPU"),
         ", ", (!hasLast ? "prev ?" : (sameLast ? "prev==last" : "PREV!=LAST")),
         (!hasNext ? "" : (sameNext ? ", next's prev==this" : ", NEXT'S PREV!=THIS")), ", spilled ", h.pairSpill,
         ", admit ", vsmBitsHex(h.admitBits), ", prev ", vsmBitsHex(h.admitPrevBits), ", bins", bins);
  VsmGeometryCpu geometry = {};
  Resources::device().readBytes(vsm.geometryRead[fId], &geometry, sizeof(geometry));
  logVsmGeometry(no, h.meshletCount, geometry);
  VsmSunPageCounts dirty = {}, active = {};
  if(vsm.sunCached[fId])
    Resources::device().readBytes(vsm.sunPagesRead[fId][0], &dirty, sizeof(dirty));
  Resources::device().readBytes(vsm.sunPagesRead[fId][1], &active, sizeof(active));
  for(uint32_t mip=0; mip<VsmMips; ++mip) {
    const auto& s = dirty[mip];
    const auto& a = active[mip];
    if(a.tiles==0 && s.tiles==0)
      continue;
    // A static miss clears a tile even if there is no replacement caster.
    // An overlay can submit work on top of either a cache hit or a miss.
    Log::i("vsm sun pages ", no, " mip=", mip, " active=", a.tiles, " cached=", int(a.backed)-int(s.tiles),
           " dirty=", s.tiles, " changed=", s.changed, " uncached=", int(a.tiles)-int(a.backed),
           " staticDraw=", s.submitted, " dynamicDraw=", vsm.sunCached[fId] ? a.submitted : 0u,
           " uncachedDraw=", vsm.sunCached[fId] ? 0u : a.submitted);
    }
  for(uint8_t i=0; i<vsm.voxelPasses[fId]; ++i) {
    uint32_t ind[ClusterPagePool::VsmVoxelWords] = {};
    Resources::device().readBytes(vsm.voxelRead[fId][i], ind, sizeof(ind));
    const char* pass = vsm.voxelPasses[fId]==1 ? "uncached" : (i==0 ? "static" : "dynamic");
    auto bands = [&](size_t first) {
      std::string counts = std::to_string(ind[first]);
      for(size_t j=1; j<7; ++j)
        counts += "," + std::to_string(ind[first+j]);
      return counts;
      };
    Log::i("vsm voxels ", no, " pass=", pass, " pairs=", ind[8], " dropped=", ind[9],
           " vox=", bands(10), " tri=", bands(17), " dual=", ind[27]);
    }
  vsm.frameLoggedNo[no%4] = no;
  std::copy(std::begin(h.admitBits),     std::end(h.admitBits),     std::begin(vsm.frameLoggedAdmit[no%4]));
  std::copy(std::begin(h.admitPrevBits), std::end(h.admitPrevBits), std::begin(vsm.frameLoggedPrev[no%4]));
  }
