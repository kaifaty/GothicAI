#pragma once

// Offline & runtime collision mesh builder and role="collision" GLB I/O (docs/landscape-plan.md Д4).
//
// Two modes:
//   - simplify=false ("same mesh first"): preserves exact post-cloth collidable geometry, materials
//     and triangle order so PackedMesh PK_Physic, rays, CharacterVirtual and navmesh match bit-for-bit.
//   - simplify=true ("coarse mesh"): simplifies static collision with meshoptimizer using absolute
//     world-centimetre error tolerance (default 5 cm), preserving material-group/sector seams via
//     meshoptimizer Kind_Seam lockstep collapses, keeping solid landscape and water separate, and
//     locking non-manifold contacts (and optionally chunk borders).

#include "asset/worldmesh.h"
#include "worldchunkmanifest.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct ChunkTable;

struct CollisionBuildOptions {
  bool  simplify         = true;
  float targetErrorCm    = 5.0f;
  bool  lockChunkBorders = false;
  bool  lockOpenBorders  = false;
  };

struct CollisionBuildResult {
  asset::WorldMesh mesh;
  uint64_t         inputTriangles  = 0;
  uint64_t         outputTriangles = 0;
  uint64_t         inputVertices   = 0;
  uint64_t         outputVertices  = 0;
  float            maxErrorCm      = 0.0f;
  double           ms              = 0.0;
  };

// Builds a static collision mesh from post-cloth landscape geometry.
// When chunks != nullptr and opts.lockChunkBorders is true, vertices shared across cells are locked.
CollisionBuildResult buildWorldCollisionMesh(const asset::WorldMesh& postClothMesh,
                                             const CollisionBuildOptions& opts = {},
                                             const ChunkTable* chunks = nullptr);

// Writes a compact collision GLB (POSITION + indices + extras.gothic materials, 0.01 node scale).
void writeCollisionGlb(const asset::WorldMesh& mesh, const std::filesystem::path& path);

// Reads a single collision GLB (positions + triangles + materials) into a slim asset::WorldMesh.
asset::WorldMesh readCollisionGlb(const std::filesystem::path& path);

// Checks if any cell of manifest has an existing role="collision" GLB file on disk (in overrideDir or dir).
// If at least one exists, assembles the combined collision mesh from those GLBs (and fallbackPerCell for any
// cell lacking a collision GLB on disk) and returns it. Returns std::nullopt when no collision GLB exists on disk.
struct RoleCollisionGlbResult {
  std::optional<asset::WorldMesh> mesh;
  size_t                          collisionCells = 0;
  size_t                          fallbackCells  = 0;
  double                          ms             = 0.0;
  };

RoleCollisionGlbResult readRoleCollisionMeshes(const std::filesystem::path& dir,
                                               const std::filesystem::path& overrideDir,
                                               const WorldCellManifest& manifest,
                                               const std::function<asset::WorldMesh(size_t cell)>& fallbackCell);

struct CookedCollisionStats {
  bool     written         = false;
  uint64_t bytes           = 0;
  uint64_t inputTriangles  = 0;
  uint64_t outputTriangles = 0;
  uint64_t inputVertices   = 0;
  uint64_t outputVertices  = 0;
  float    maxErrorCm      = 0.0f;
  double   ms              = 0.0;
  bool     pagesWritten    = false;
  uint64_t pagesBytes      = 0;
  std::array<uint8_t,32> sourceSha256 {};
  };

// Cooks collision.wcol and its independently readable collision.wcp beside chunks.wci.
CookedCollisionStats cookCollisionBundle(const std::filesystem::path& dir,
                                         const std::filesystem::path& overrideDir = {},
                                         const std::filesystem::path& outDir = {},
                                         const CollisionBuildOptions& opts = {});
