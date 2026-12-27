#pragma once

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/ZBuffer>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

class ClusterPagePool;
class DrawBuckets;
class SceneGlobals;
class WorldView;

// Visibility Buffer (Nanite Phase 2.1-2.3):
//   - On Vulkan GPUs with VK_KHR_shader_atomic_int64 (bufferInt64Atomics):
//     64-bit SSBO (depthKey:hi32 | visId:lo32) written via atomicMax in vis_sw_raster64 + vis_hw_raster64*,
//     2-pass Hi-Z occlusion directly from upper 32 bits of visBuf64, resolved into G-Buffer + gl_FragDepth.
//   - On Apple Silicon Metal / GPUs without 64-bit buffer atomics:
//     R32U Attachment + ZBuffer HW path + portable 2-pass 32-bit Compute SW rasterizer (visDepth32 + visSwId32),
//     enriched Hi-Z from min(zbuffer, visDepth32), resolved into G-Buffer + gl_FragDepth.
// Default ON since Step 2.3 (disable via OPENGOTHIC_VISBUFFER=0 or [INTERNAL] visBuffer=0).
class VisBuffer final {
  public:
    static bool  enabled();
    static bool  landscapeVisBufferEnabled();
    static bool  movableVisBufferEnabled();
    static bool  skinVisBufferEnabled();
    static bool  treeVisBufferEnabled();
    static bool  naniteVoxelsEnabled();
    static bool  alphaTestVisBufferEnabled();
    static bool  alphaTestEarlyRejectEnabled();
    static bool  alphaTestSwEnabled();
    static float alphaTestSwThresholdPx();
    static float effectiveAlphaTestSwThresholdPx();
    static bool  tileBinningEnabled();
    static bool  foliageBinEnabled();
    static bool  surfaceBinEnabled();
    static bool  uses64BitAtomics();
    static bool  swRasterEnabled();
    static float swThresholdPx();
    static float effectiveSwThresholdPx();
    static bool  twoPassHiZEnabled();
    static bool  fineHiZEnabled();
    static void  setEnabledOverride(std::optional<bool> overrideValue);
    static void  setLandscapeVisBufferOverride(std::optional<bool> overrideValue);
    static void  setMovableVisBufferOverride(std::optional<bool> overrideValue);
    static void  setSkinVisBufferOverride(std::optional<bool> overrideValue);
    static void  setTreeVisBufferOverride(std::optional<bool> overrideValue);
    static void  setNaniteVoxelsOverride(std::optional<bool> overrideValue);
    static void  setAlphaTestVisBufferOverride(std::optional<bool> overrideValue);
    static void  setAlphaTestEarlyRejectOverride(std::optional<bool> overrideValue);
    static void  setAlphaTestSwOverride(std::optional<bool> overrideValue);
    static void  setAlphaTestSwThresholdOverride(std::optional<float> overridePx);
    static void  setTileBinningOverride(std::optional<bool> overrideValue);
    static void  setFoliageBinOverride(std::optional<bool> overrideValue);
    static void  setSurfaceBinOverride(std::optional<bool> overrideValue);
    static void  setSwThresholdOverride(std::optional<float> overridePx);

    struct SkinnedVisCmd {
      uint32_t cmdId        = 0u;
      uint32_t firstPayload = 0u;
      uint32_t maxPayload   = 0u;
      uint32_t pad          = 0u;
      bool operator==(const SkinnedVisCmd&) const = default;
      };
    static constexpr uint32_t MaxSkinnedClusters = 16384u;

    bool activeThisFrame() const { return activeThisFrame_; }
    void setActiveThisFrame(bool active) {
      activeThisFrame_            = active;
      rasterizedEarlyThisFrame_   = false;
      rasterizedSkinnedThisFrame_ = false;
      tilesClassifiedThisFrame_   = false;
      poolSnap_                   = {};
      }

    class PoolSnapshotScope final {
      public:
        PoolSnapshotScope(VisBuffer& owner, const ClusterPagePool& pool, bool enabled)
          : owner_(owner), active_(enabled) {
          if(active_)
            owner_.beginPoolSnapshot(pool);
          }
        ~PoolSnapshotScope() {
          if(active_)
            owner_.endPoolSnapshot();
          }
        PoolSnapshotScope(const PoolSnapshotScope&)            = delete;
        PoolSnapshotScope& operator=(const PoolSnapshotScope&) = delete;
      private:
        VisBuffer& owner_;
        bool       active_ = false;
      };
    void beginPoolSnapshot(const ClusterPagePool& pool);
    void endPoolSnapshot();

    bool rasterizedEarlyThisFrame() const { return rasterizedEarlyThisFrame_; }
    void setRasterizedEarlyThisFrame(bool done) { rasterizedEarlyThisFrame_ = done; }
    bool rasterizedSkinnedThisFrame() const { return rasterizedSkinnedThisFrame_; }
    const Tempest::StorageBuffer& skinnedDrawIndSsbo() const { return !skinDrawInd_.isEmpty() ? skinDrawInd_ : dummySsbo_; }
    bool prevHiZValid() const { return prevHiZValid_ && !prevHiZ_.isEmpty(); }
    void setPrevHiZValid(bool valid) { prevHiZValid_ = valid; finePrevValid_ = finePrevValid_ && valid; }
    bool hasDepthForHiZ() const;

    const Tempest::StorageBuffer& depthSsbo() const;
    // Separate owner keys after the second raster pass on 32-bit backends.
    const Tempest::StorageBuffer& idSsbo32() const { return visSwId32_; }
    Tempest::StorageImage&        ensurePrevHiZ(uint32_t hw, uint32_t hh);

    void resize(uint32_t w, uint32_t h);
    void reset();

    void rasterizeHw(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                     const SceneGlobals& scene,
                     Tempest::ZBuffer& zbuffer,
                     const Tempest::StorageBuffer& instanceSsbo,
                     const DrawBuckets& buckets,
                     const ClusterPagePool& pool,
                     bool isPass2 = false);

    void rasterizeAlphaTest(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                            const SceneGlobals& scene,
                            Tempest::ZBuffer& zbuffer,
                            const Tempest::StorageBuffer& instanceSsbo,
                            const DrawBuckets& buckets,
                            const ClusterPagePool& pool);

    bool rasterizeSkinned(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                          const SceneGlobals& scene,
                          Tempest::ZBuffer& zbuffer,
                          const Tempest::StorageBuffer& instanceSsbo,
                          const Tempest::StorageBuffer& instancePrevSsbo,
                          const DrawBuckets& buckets,
                          const Tempest::StorageBuffer& mainIndirect,
                          const Tempest::StorageBuffer& mainPayload,
                          const std::vector<SkinnedVisCmd>& skinCmds,
                          uint32_t totalMaxClusters);

    void runEarlyTwoPass(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                         WorldView& view,
                         Tempest::ZBuffer& zbuffer,
                         uint32_t hiZW,
                         uint32_t hiZH,
                         bool continuousCamera,
                         const std::function<void(Tempest::StorageImage*)>& buildHiZFn);

    void classifyTiles(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                       const SceneGlobals& scene,
                       const DrawBuckets& buckets,
                       const ClusterPagePool& pool);

    void resolve(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                 const SceneGlobals& scene,
                 const DrawBuckets& buckets,
                 const Tempest::StorageBuffer& instanceSsbo,
                 const Tempest::StorageBuffer& instancePrevSsbo,
                 const ClusterPagePool& pool,
                 bool withHistoryOwner);

  private:
    struct PoolBindings {
      const ClusterPagePool*        ownerPool            = nullptr;
      const Tempest::StorageBuffer* pool                 = nullptr;
      const Tempest::StorageBuffer* visDrawIndirect      = nullptr;
      const Tempest::StorageBuffer* visDrawIndirectPass2 = nullptr;
      const Tempest::StorageBuffer* visPayload           = nullptr;
      const Tempest::StorageBuffer* visIndexLists        = nullptr;
      const Tempest::StorageBuffer* treePoseMeta         = nullptr;
      const Tempest::StorageBuffer* treePoses            = nullptr;
      const Tempest::StorageBuffer* shootData            = nullptr;
      uint32_t                      visPayloadCapacity   = 0u;
      bool                          visQueueReady        = false;
      bool                          valid                = false;
      };

    PoolBindings resolvePoolBindings(const ClusterPagePool& pool) const;
    void buildFineHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::ZBuffer& zbuffer, uint32_t slice = VoxelSlices);
    void rasterizeVoxels(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene, Tempest::ZBuffer& zbuffer,
                         const Tempest::StorageBuffer& instanceSsbo, const DrawBuckets& buckets, const ClusterPagePool& pool,
                         const PoolBindings& pb, const Tempest::StorageBuffer& indBuf, bool isPass2);
    void clearBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer& buf);
    void ensureDispQueues();
    void ensureTileBinningBuffers();
    void ensureSkinnedBuffers(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                              const std::vector<SkinnedVisCmd>& skinCmds,
                              uint32_t totalMaxClusters);
    void resolveSkinned(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                        const SceneGlobals& scene,
                        const DrawBuckets& buckets,
                        bool withHistoryOwner,
                        bool useBinned);
    void resetSkinned();

    static constexpr uint32_t MaxTileBins = 6u;

    uint32_t               width_                      = 0;
    uint32_t               height_                     = 0;
    uint32_t               tileMaxCount_               = 0;
    uint32_t               dispPatchCap_               = 0;
    uint32_t               skinClusterCap_             = 0;
    uint32_t               skinCmdCap_                 = 0;
    bool                   activeThisFrame_            = false;
    bool                   rasterizedEarlyThisFrame_   = false;
    bool                   rasterizedSkinnedThisFrame_ = false;
    bool                   tilesClassifiedThisFrame_   = false;
    bool                   prevHiZValid_               = false;
    PoolBindings           poolSnap_;
    Tempest::StorageBuffer visBuf64_;
    Tempest::Attachment    visIdTex_;
    Tempest::StorageBuffer visDepth32_;
    Tempest::StorageBuffer visSwId32_;
    Tempest::StorageBuffer visDispPatches_;
    Tempest::StorageBuffer visDispIndexLists_;
    Tempest::StorageBuffer visDispIndirect_;
    Tempest::StorageBuffer visDispIndirectZero_;
    Tempest::StorageBuffer visDispAlloc_;
    Tempest::StorageBuffer visDispAllocZero_;
    Tempest::StorageBuffer tileCoords_;
    Tempest::StorageBuffer tileIndirect_;
    Tempest::StorageBuffer tileIndirectZero_;
    Tempest::StorageBuffer dummySsbo_;
    Tempest::StorageImage  prevHiZ_;
    // Stage A2 (Nanite Skinned Meshes) transient GPU buffers (allocated lazily when Animated NPCs are visible)
    Tempest::StorageBuffer skinnedClusters_;
    Tempest::StorageBuffer skinnedVerts_;
    Tempest::StorageBuffer skinHwList_;
    Tempest::StorageBuffer skinSwList_;
    Tempest::StorageBuffer skinCmdsGpu_;
    Tempest::StorageBuffer skinCmdRanges_;
    Tempest::StorageBuffer skinDrawInd_;
    std::vector<SkinnedVisCmd> lastSkinCmds_;
    // Pyramids of 4x4 pixel tiles: this frame's, rebuilt between the slices, and the last frame's. See vis_pyramid.glsl.
    static constexpr uint32_t VoxelSlices = 32u;
    Tempest::StorageImage  fineHiZ_[2];
    uint32_t               fineCur_                  = 0u;
    bool                   finePrevValid_            = false;
    bool                   fineActive_               = false;
    Tempest::StorageBuffer voxelSlices_;
    Tempest::StorageBuffer largeBrickArgs_, largeBrickJobs_;
    Tempest::StorageBuffer tileCounts_, tileRefs_, tileJobs_;
  };
