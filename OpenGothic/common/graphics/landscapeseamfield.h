#pragma once

#include <Tempest/StorageBuffer>

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include "graphics/landscapeblend.h"
#include "worldchunkmanifest.h"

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
      uint16_t               bucketId = 0xFFFFu;
      uint16_t               matKey   = 0u;
      LandscapeBlend::Class  cls      = LandscapeBlend::Class::None;
      };

    LandscapeSeamField() = default;
    ~LandscapeSeamField();

    LandscapeSeamField(const LandscapeSeamField&) = delete;
    LandscapeSeamField& operator=(const LandscapeSeamField&) = delete;

    // Assigns a canonical 13-bit material key per unique texture pointer (shared across all chunks).
    uint16_t internMaterial(const Tempest::Texture2d* tex);

    // Register a chunk or whole-world PackedMesh together with its live DrawBuckets IDs per submesh.
    void addChunk(ChunkId id, const PackedMesh& packed, std::span<const SubInfo> subs);
    void addWholeWorld(const PackedMesh& packed, std::span<const SubInfo> subs);
    void dropChunk(ChunkId id);
    void clear(SceneGlobals* scene = nullptr);

    // Upload the packed spatial hash grid to GPU only when chunks were added/dropped.
    void commit(SceneGlobals& scene);

    // Pure CPU extraction helper (also unit-tested directly without a GPU device).
    static void extractFromMesh(const PackedMesh& packed, std::span<const SubInfo> subs,
                                std::vector<LandscapeBlend::SeamSeg>& outSeams,
                                std::vector<LandscapeBlend::SeamSeg>* outBorderEdges = nullptr);

  private:
    static uint64_t chunkKey(ChunkId id);

    struct ChunkData final {
      std::vector<LandscapeBlend::SeamSeg> seams;
      std::vector<LandscapeBlend::SeamSeg> borderEdges;
      };

    std::unordered_map<const Tempest::Texture2d*, uint16_t> matKeys;
    uint16_t                                                nextMatKey = 1u;
    std::unordered_map<uint64_t, ChunkData>                 chunks;
    bool                                                    dirty = false;
    bool                                                    hasGpu = false;
    Tempest::StorageBuffer                                  seamGpu;
  };
