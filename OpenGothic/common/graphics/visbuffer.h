#pragma once

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/StorageBuffer>
#include <Tempest/ZBuffer>

#include <cstdint>
#include <optional>

class ClusterPagePool;
class DrawBuckets;
class SceneGlobals;

// Visibility Buffer (Nanite Phase 2.1):
//   - On Vulkan GPUs with VK_KHR_shader_atomic_int64 (bufferInt64Atomics):
//     64-bit SSBO (depthKey:hi32 | visId:lo32) written via atomicMax in vis_hw_raster64*,
//     resolved into the active G-Buffer + gl_FragDepth in vis_resolve*.
//   - On Apple Silicon Metal / GPUs without 64-bit buffer atomics:
//     R32U Attachment (visId) + hardware ZBuffer written by vis_hw_raster_att*,
//     resolved into the active G-Buffer in vis_resolve_att*.
// Default OFF in Step 2.1-2.2 (OPENGOTHIC_VISBUFFER=1 or [INTERNAL] visBuffer=1); promoted in Step 2.3.
class VisBuffer final {
  public:
    static bool  enabled();
    static bool  uses64BitAtomics();
    static bool  swRasterEnabled();
    static float swThresholdPx();
    static void  setEnabledOverride(std::optional<bool> overrideValue);
    static void  setSwThresholdOverride(std::optional<float> overridePx);

    bool activeThisFrame() const { return activeThisFrame_; }
    void setActiveThisFrame(bool active) { activeThisFrame_ = active; }

    void resize(uint32_t w, uint32_t h);
    void reset();

    void rasterizeHw(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                     const SceneGlobals& scene,
                     Tempest::ZBuffer& zbuffer,
                     const Tempest::StorageBuffer& instanceSsbo,
                     const Tempest::StorageBuffer& bucketSsbo,
                     const ClusterPagePool& pool);

    void resolve(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                 const SceneGlobals& scene,
                 const DrawBuckets& buckets,
                 const Tempest::StorageBuffer& instanceSsbo,
                 const Tempest::StorageBuffer& instancePrevSsbo,
                 const ClusterPagePool& pool,
                 bool withHistoryOwner);

  private:
    uint32_t               width_           = 0;
    uint32_t               height_          = 0;
    bool                   activeThisFrame_ = false;
    Tempest::StorageBuffer visBuf64_;
    Tempest::Attachment    visIdTex_;
  };
