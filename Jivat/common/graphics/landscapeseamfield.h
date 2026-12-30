#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>

#include <cstdint>
#include <future>
#include <span>
#include <unordered_map>
#include <vector>

#include "graphics/gputable.h"
#include "graphics/landscapeblend.h"
#include "graphics/displacementparams.h"
#include "worldchunkmanifest.h"

class Material;
class PackedMesh;
class SceneGlobals;
namespace Tempest { class Texture2d; }

// Per-world 3D landscape material seam index (reports/render-features/2026-12-02-landscape-blend/README.md).
// Tracks active landscape chunks (streamed or whole-world), extracts 3D edges between distinct natural terrain
// materials, matches cross-chunk seams along 64 m chunk borders, and uploads a compact 256x256 wrapped spatial
// hash SSBO bound at L_LandscapeSeam (binding 27) in the opaque landscape G-buffer pass.
class LandscapeSeamField final {
  public:
    struct SubInfo final {
      uint32_t               bucketId = UINT32_MAX;
      uint16_t               matKey   = 0u;
      LandscapeBlend::Class  cls      = LandscapeBlend::Class::None;
      };

    // Thread-safe precomputed chunk seams extracted on the landscape packing worker
    // before DrawBuckets IDs are assigned on the main thread.
    struct RawSeg final {
      float    ax = 0.f, ay = 0.f, az = 0.f;
      float    bx = 0.f, by = 0.f, bz = 0.f;
      uint32_t subA = UINT32_MAX, subB = UINT32_MAX;
      };

    struct RawChunk final {
      std::vector<RawSeg> seams;
      std::vector<RawSeg> borderEdges;
      };

    LandscapeSeamField() = default;
    ~LandscapeSeamField();

    LandscapeSeamField(const LandscapeSeamField&) = delete;
    LandscapeSeamField& operator=(const LandscapeSeamField&) = delete;

    // Pure CPU worker-safe extraction: runs on packing threads with zero GPU/Resources access.
    static RawChunk extractRaw(const PackedMesh& packed, bool withRelief);

    // Assigns a canonical 13-bit material key per unique texture pointer (shared across all chunks).
    uint16_t internMaterial(const Tempest::Texture2d* tex);

    // Separate from albedo keys. Equal height fields can displace a shared edge together.
    uint16_t internRelief(const Material& material);

    // Register a chunk or whole-world PackedMesh together with its live DrawBuckets IDs per submesh.
    void addChunk(ChunkId id, const PackedMesh& packed, std::span<const SubInfo> subs, bool immediateCommit = true);
    void addPrecomputedChunk(ChunkId id, const RawChunk& raw, std::span<const SubInfo> subs, bool immediateCommit = true);
    void addWholeWorld(const PackedMesh& packed, std::span<const SubInfo> subs);
    void dropChunk(ChunkId id, bool immediateCommit = true);
    void clear(SceneGlobals* scene = nullptr);

    // Pack the spatial hash grid only when chunks were added/dropped; upload() of the same frame puts it on the GPU.
    // When forceFlush is false, Far-only bulk streaming updates are coalesced to avoid
    // rebuilding the whole grid every frame while Near changes always publish immediately.
    void commit(SceneGlobals& scene, bool forceFlush = true);
    void upload(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, SceneGlobals& scene);

    // Pure CPU extraction helper (also unit-tested directly without a GPU device).
    static void extractFromMesh(const PackedMesh& packed, std::span<const SubInfo> subs,
                                std::vector<LandscapeBlend::SeamSeg>& outSeams,
                                std::vector<LandscapeBlend::SeamSeg>* outBorderEdges = nullptr);

  private:
    static uint64_t chunkKey(ChunkId id);

    struct QuantPt final {
      int32_t x = 0, y = 0, z = 0;
      bool operator==(const QuantPt&) const = default;
      bool operator<(const QuantPt& o) const {
        if(x!=o.x) return x<o.x;
        if(y!=o.y) return y<o.y;
        return z<o.z;
        }
      };

    struct EdgeKey final {
      QuantPt a, b;
      bool operator==(const EdgeKey&) const = default;
      };

    struct EdgeKeyHash final {
      size_t operator()(const EdgeKey& k) const noexcept {
        auto mix = [](uint64_t h, int32_t v) {
          h ^= uint64_t(uint32_t(v)) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
          return h;
          };
        uint64_t h = 0;
        h = mix(h, k.a.x); h = mix(h, k.a.y); h = mix(h, k.a.z);
        h = mix(h, k.b.x); h = mix(h, k.b.y); h = mix(h, k.b.z);
        return size_t(h);
        }
      };

    struct BorderHalf final {
      uint64_t               chunk  = 0u;
      float                  ax = 0.f, ay = 0.f, az = 0.f;
      float                  bx = 0.f, by = 0.f, bz = 0.f;
      uint32_t               bucket = UINT32_MAX;
      uint16_t               matKey = 0u;
      LandscapeBlend::Class  cls    = LandscapeBlend::Class::None;
      };

    struct BorderSlot final {
      std::vector<BorderHalf> entries;
      size_t                  seamIndex = size_t(-1); // index into crossSeams if matched
      };

    struct ChunkData final {
      std::vector<LandscapeBlend::SeamSeg> seams;
      std::vector<EdgeKey>                 borderKeys;
      };

    void attachBorderEdges(uint64_t key, const std::vector<LandscapeBlend::SeamSeg>& borderEdges, ChunkData& data);
    void detachBorderEdges(uint64_t key, const ChunkData& data);
    void refreshBorderSlot(BorderSlot& slot);
    void commitChunkData(uint64_t key, std::vector<LandscapeBlend::SeamSeg>&& seams,
                         const std::vector<LandscapeBlend::SeamSeg>& borderEdges, bool immediateCommit);

    struct Relief final {
      const Tempest::Texture2d* map;
      Displacement::Params      params;
      float                     scale;
      bool operator==(const Relief&) const = default;
      };
    std::vector<Relief>                                     reliefs;
    std::unordered_map<const Tempest::Texture2d*, uint16_t> matKeys;
    uint16_t                                                nextMatKey = 1u;
    std::unordered_map<uint64_t, ChunkData>                 chunks;
    std::unordered_map<EdgeKey, BorderSlot, EdgeKeyHash>    borderIndex;
    std::vector<LandscapeBlend::SeamSeg>                    crossSeams;
    std::vector<EdgeKey>                                    crossSeamKeys;
    bool                                                    dirty = false;
    bool                                                    dirtyImmediate = false;
    size_t                                                  pendingCoalesced = 0u;
    bool                                                    hasGpu = false;
    std::future<std::vector<uint32_t>>                      packing; // of this frame's commit
    GpuTable                                                seamGpu;
  };
