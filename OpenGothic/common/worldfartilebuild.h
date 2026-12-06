#pragma once

// Offline builder for distant landscape tiles (fartiles.wft, docs/landscape-plan.md Д6, task 4).
// Merges N x N blocks of 64 m chunks (default 4 x 4 = 256 m), unlocks internal 64 m chunk borders
// for simplification while locking outer tile perimeters bit-for-bit to level 0, and preserves
// materials, normals, UVs, vertex lighting, water surfaces and alpha-test card silhouettes.

#include "asset/worldmesh.h"
#include "worldchunksruntime.h"
#include "worldfartilebundle.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

struct FarTileBuildOptions {
  uint32_t tileCells      = 4;     // 4 x 4 chunks = 256 m x 256 m
  float    targetErrorCm  = 15.0f; // solid opaque terrain error limit (~0.6-0.8 px at >= 192 m, 1440p)
  float    lockedErrorCm  = 1.0f;  // water / alpha-test / two-sided / dont_collapse (collapses coplanar g16)
  };

struct FarTileBuildResult {
  FarTileBundleData data;
  uint64_t          inputTriangles  = 0;
  uint64_t          outputTriangles = 0;
  uint64_t          inputVertices   = 0;
  uint64_t          outputVertices  = 0;
  float             maxErrorCm      = 0.f;
  double            ms              = 0.0;
  };

// Pure in-memory builder over a post-cloth world mesh and its chunk table (for unit tests and tools).
// lockedMaterials is optional (empty = treat all materials as unlocked, or parallel to postClothMesh.materials).
FarTileBuildResult buildFarTileBundle(const asset::WorldMesh& postClothMesh,
                                      const ChunkTable& table,
                                      std::span<const uint8_t> lockedMaterials = {},
                                      const FarTileBuildOptions& opts = {});

struct CookedFarTilesStats {
  bool     written         = false;
  uint32_t tileCount       = 0;
  uint32_t cellCount       = 0;
  uint64_t bytes           = 0;
  uint64_t inputTriangles  = 0;
  uint64_t outputTriangles = 0;
  uint64_t inputVertices   = 0;
  uint64_t outputVertices  = 0;
  float    maxErrorCm      = 0.f;
  double   ms              = 0.0;
  };

// Cooks fartiles.wft beside chunks.wci and cloth.wcl for an already-cooked world.
CookedFarTilesStats cookFarTileBundle(const std::filesystem::path& dir,
                                      const std::filesystem::path& overrideDir = {},
                                      const std::filesystem::path& outDir = {},
                                      const FarTileBuildOptions& opts = {});
