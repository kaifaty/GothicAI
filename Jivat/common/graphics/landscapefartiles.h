#pragma once

// Runtime distant-tile residency & packing controller (docs/landscape-plan.md Д6, task 4).
// Manages 4x4 chunk (256 m) distant landscape tiles loaded on demand from fartiles.wft,
// replacing per-cell Far .wcb streaming beyond the detail halo with hysteresis and atomic
// zero-hole / zero-Z-fighting swaps between a far tile and its constituent detail cells.

#include "graphics/landscapeseamfield.h"
#include "graphics/mesh/landscape.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "world/chunkresidency.h"
#include "worldfartilebundle.h"

#include <Tempest/Vec>

#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <vector>

class ChunkMeshSource;

// Pure CPU tile mode & hysteresis evaluator (also unit-tested without GPU/WorldView).
enum class FarTileMode : uint8_t {
  Outside = 0, // every cell of the tile is Outside
  FarTile = 1, // at least one cell is Far, none is Near, and tile AABB is outside detail halo
  Detail  = 2, // any cell is Near, or tile AABB is inside detail halo (with hysteresis)
  };

struct FarTileHysteresis {
  // Centimetres from the tile's 3D AABB to the closer of hero / camera.
  // Enter at 192 m (3 chunks, right outside NearExitRadius = 3) so detail cells have a full 64 m
  // approach buffer to pack off-thread before any cell enters Near. Exit at 256 m (4 chunks).
  float enterDetailCm = 3.0f * float(ChunkId::Size); // 192 m
  float exitDetailCm  = 4.0f * float(ChunkId::Size); // 256 m
  };

float farTileDistanceCm(const float min[3], const float max[3], const Tempest::Vec3& point);
FarTileMode evaluateFarTileMode(FarTileMode previous,
                                const float min[3], const float max[3],
                                bool anyNear, bool anyFar,
                                const Tempest::Vec3& hero, const Tempest::Vec3& camera,
                                const FarTileHysteresis& cfg = {});

// One detail cell of a far tile as the swap sees it: Outside cells do not count, the others must be
// published (or have failed and so fall back) before the tile may go.
struct FarTileChildState {
  bool outside = false;
  bool ready   = false;
  };

// A live far tile gives way to its detail cells only when every cell that is not Outside is ready,
// Far ones included: Near cells publish first, so releasing on them alone would show holes where
// the remaining Far cells are still packing (Codex review of #2055).
bool farTileSwapReady(std::span<const FarTileChildState> children);

class LandscapeFarTiles final {
  public:
    static constexpr uint32_t NoTile = 0xFFFFFFFFu;

    struct PackedTile {
      std::unique_ptr<PackedMesh>  mesh;
      LandscapeSeamField::RawChunk seams;
      std::vector<Material>        materials;
      };

    struct Tile {
      FarTileMode                  mode = FarTileMode::Outside;
      std::unique_ptr<Landscape>   gpu;
      std::unique_ptr<PackedTile>  ready;
      size_t                       meshlets = 0;
      std::exception_ptr           error;
      bool                         failed = false;
      bool                         failureReported = false;
      bool                         queued = false;
      bool                         queuedRelease = false;
      uint64_t                     generation = 0;
      };

    // Checks JIVAT_FAR_TILES, [INTERNAL] farTiles, JIVAT_CLUSTER_LOD and JIVAT_CLUSTER_LOD_PX.
    static bool enabled();

    // Tries to open & validate fartiles.wft for source. Silent nullptr when absent or disabled;
    // logs one [world-far-tiles] line and returns nullptr when corrupt/stale.
    static std::unique_ptr<LandscapeFarTiles> tryCreate(const ChunkMeshSource& source, size_t cellCount);

    // Synthetic ChunkId in a disjoint coordinate space so LandscapeSeamField stores far-tile seams
    // without colliding with any real world chunk coordinate.
    static ChunkId seamChunkId(int32_t tileX, int32_t tileZ);

    size_t tileCount() const { return state.size(); }
    uint32_t tileOfCell(size_t cell) const { return cell<cellToTile.size() ? cellToTile[cell] : NoTile; }
    const wft::Tile& meta(size_t tileIdx) const { return bundle.tiles()[tileIdx]; }
    std::span<const uint32_t> cellsOf(size_t tileIdx) const { return bundle.cellsOf(tileIdx); }
    const Tile& tile(size_t tileIdx) const { return state[tileIdx]; }
    Tile& tile(size_t tileIdx) { return state[tileIdx]; }
    const FarTileBundle& farBundle() const { return bundle; }
    size_t memoryBytes() const;

    // Evaluates desired mode for tileIdx from current ChunkResidency state and hero/camera focus.
    FarTileMode evaluate(size_t tileIdx, const ChunkResidency& residency) const;
    // Distance from tile AABB to closer of hero/camera, in centimetres (for job/publication ordering).
    float focusDistanceCm(size_t tileIdx, const Tempest::Vec3& hero, const Tempest::Vec3& camera) const;

    // Thread-safe off-thread read + PackedMesh + LandscapeSeamField raw seam extraction for one tile.
    std::unique_ptr<PackedTile> packTile(size_t tileIdx) const;

    // Texture position (AABB center) used when publishing a far tile's Landscape object.
    Tempest::Vec3 texturePosition(size_t tileIdx) const;

  private:
    explicit LandscapeFarTiles(FarTileBundle&& loaded, size_t cellCount);

    FarTileBundle         bundle;
    std::vector<uint32_t> cellToTile;
    std::vector<Tile>     state;
    FarTileHysteresis     hysteresis;
  };
