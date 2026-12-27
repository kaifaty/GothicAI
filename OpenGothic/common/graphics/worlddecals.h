#pragma once

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>

#include <Tempest/ZBuffer>
#include <array>
#include <cstdint>
#include <vector>

#include "graphics/rendergraph.h"
#include "graphics/worlddecaldata.h"
#include "resourcetypes.h"

class SceneGlobals;

// Deferred PBR World Decals renderer (Step D5, UE5-style DBuffer + single G-buffer composite).
// Allocates zero DBuffer/output attachments and records zero GPU passes when no decals are visible.
class WorldDecals final {
  public:
    static constexpr uint32_t DrawLimit = 512;

    WorldDecals() = default;

    // Runtime switch: programmatic override -> OPENGOTHIC_WORLD_DECALS=0|1 -> [INTERNAL] worldDecals (default 1).
    static bool enabled();
    static void setEnabled(bool on);
    static void clearEnabledOverride();

    // Prepares visible sorted decals for this frame. Returns true if at least one decal will draw.
    bool prepare(uint8_t fId,
                 const std::vector<WorldDecalData::Decal>& decals,
                 const Tempest::Vec3& camPos);

    // Executes Pass 1 (DBuffer box projection) + Pass 2 (G-buffer composite into outDiffuse/Normal/Orm).
    // When `pool` is non-null, all 7 full-screen attachments are acquired from the RDG TransientPool so
    // the 4 DBuffer targets alias immediately on return and the 3 outputs alias once `releaseOutputs()` runs.
    void draw(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
              uint8_t fId,
              const SceneGlobals& scene,
              const Tempest::Attachment& gbufDiffuse,
              const Tempest::Attachment& gbufNormal,
              const Tempest::Attachment* gbufOrm,
              const Tempest::ZBuffer& zbuffer,
              RenderGraph::TransientPool* pool = nullptr);

    void releaseOutputs();
    void resetAttachments();
    void setInactive() { active = false; }

    bool activeThisFrame() const { return active; }
    bool hasOutputs()      const { return pooledOutDiff.valid() || !outDiff.isEmpty(); }
    size_t visibleCount()  const { return gpuData.size(); }

    const Tempest::Attachment& outDiffuse() const { return pooledOutDiff.valid() ? pooledOutDiff.attachment() : outDiff; }
    const Tempest::Attachment& outNormal()  const { return pooledOutNorm.valid() ? pooledOutNorm.attachment() : outNorm; }
    const Tempest::Attachment& outOrm()     const { return pooledOutOrm.valid()  ? pooledOutOrm.attachment()  : outOrmImg; }

  private:
    struct alignas(16) GpuDecal {
      Tempest::Vec4 centerFade;
      Tempest::Vec4 axisU;
      Tempest::Vec4 axisV;
      Tempest::Vec4 axisW;
      Tempest::Vec4 tintSeed;
      Tempest::Vec4 pbrParams;
      Tempest::Vec4 normalParams;
      };
    static_assert(sizeof(GpuDecal)==112, "GpuDecal must match WorldDecalGpu in world_decal.glsl");

    struct Batch {
      uint32_t                  first  = 0;
      uint32_t                  count  = 0;
      const Tempest::Texture2d* albedo = nullptr;
      const Tempest::Texture2d* normal = nullptr;
      const Tempest::Texture2d* orm    = nullptr;
      };

    void ensureAtlas();
    void ensureTargets(Tempest::Size sz);

    Tempest::Texture2d    atlasAlbedo;
    Tempest::Texture2d    atlasNormal;
    Tempest::Texture2d    atlasOrm;
    bool                  atlasReady = false;

    std::array<Tempest::StorageBuffer, ResourceTypes::MaxFramesInFlight> ssbo;
    std::vector<GpuDecal> gpuData;
    std::vector<Batch>    batches;
    bool                  active = false;

    Tempest::Attachment   dbufColor;
    Tempest::Attachment   dbufStain;
    Tempest::Attachment   dbufOrm;
    Tempest::Attachment   dbufNormal;

    Tempest::Attachment   outDiff;
    Tempest::Attachment   outNorm;
    Tempest::Attachment   outOrmImg;

    RenderGraph::TransientPool::ScopedAttachment pooledOutDiff;
    RenderGraph::TransientPool::ScopedAttachment pooledOutNorm;
    RenderGraph::TransientPool::ScopedAttachment pooledOutOrm;
  };
