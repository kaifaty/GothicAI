#pragma once

#include "clusterlod.h"
#include "clusterpages.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace ClusterVoxels {

constexpr uint32_t BrickDim            = 4u;      // 4x4x4 = 64 voxels per brick
constexpr uint32_t VoxelsPerBrick      = 64u;
constexpr uint32_t MaxBricksPerCluster = 64u;     // maps 1:1 to 6-bit primId (0..63) in VisBuffer
constexpr uint32_t BrickHeaderWords    = 6u;      // 24 bytes per brick header (8-byte aligned)
constexpr uint32_t MaxGridCoord        = 63u;     // 6-bit local brick origin (0..63 voxel steps)
constexpr uint32_t NoBone              = 0xFFFu;  // 12-bit sentinel (matches MaxTreeBones = 4096)
constexpr uint32_t MaxVoxelLevels      = 4u;      // V0..V3 (1x, 2x, 4x, 8x baseVoxelSizeCm)
constexpr uint32_t VoxelFormatCompact  = 0u;      // 4x4x4 uint64 mask + 16-bit per occupied voxel

struct Brick {
  uint64_t              occMask          = 0u;          // bit (x | (y<<2) | (z<<4))
  uint8_t               bx               = 0u;          // 0..63 in voxelSizeCm steps from cluster origin
  uint8_t               by               = 0u;
  uint8_t               bz               = 0u;
  uint16_t              boneId           = NoBone;      // 0..4094 or NoBone (0xFFF)
  uint8_t               flags            = 0u;          // 2-bit flags
  uint8_t               baseAlbedo[3]    = {255, 255, 255}; // sRGB8 average albedo
  uint8_t               baseOpenness     = 255u;        // UNORM8 Crown Openness / AO
  uint16_t              baseNormalOct    = 0u;          // Oct 8x2 average shading normal
  uint8_t               roughnessToksvig = 184u;        // UNORM8 base roughness + Toksvig variance
  uint8_t               albedoSpread     = 0u;          // UNORM8 max luma delta scale
  uint8_t               meanCoverage     = 255u;        // UNORM8 optical coverage
  std::vector<uint16_t> voxelAttrs;                     // size == popcount(occMask)
  };

struct VoxelCluster {
  ClusterLod::Sphere bounds       {};
  uint32_t           level        = 0u;
  uint32_t           material     = 0u;
  uint32_t           refinedGroup = ClusterLod::NoGroup;
  uint32_t           parentGroup  = 0u;
  ClusterLod::Point  originCm     = {0.f, 0.f, 0.f};
  float              voxelSizeCm  = 4.f;
  uint32_t           baseColor    = 0xFFFFFFFFu;
  std::vector<Brick> bricks; // 1..MaxBricksPerCluster
  };

// Optional sRGB RGBA8 albedo texture for accurate offline color baking during voxelization.
struct TextureSample {
  uint32_t             width  = 0u;
  uint32_t             height = 0u;
  std::vector<uint8_t> rgba8; // width * height * 4 bytes (sRGB RGBA8)
  };

struct BuildOptions {
  float                                   baseVoxelSizeCm     = 4.0f;
  uint32_t                                levelCount          = 4u;
  float                                   transitionErrorMult = 1.0f;
  float                                   baseRoughness       = 0.72f;
  float                                   positionStep        = ClusterPages::MinObjectPositionStep;
  uint32_t                                maxTriClustersPerGroup = 20u; // keeps each transition group < 64 KiB page
  std::span<const uint8_t>                materialIsFoliage   = {};
  std::span<const TextureSample>          materialTextures    = {};
  std::span<const ClusterPages::TreeBone> rigBones            = {};
  };

struct LevelMetrics {
  float    voxelSizeCm       = 0.f;
  uint32_t clusterCount      = 0u;
  uint32_t brickCount        = 0u;
  uint32_t occupiedVoxels    = 0u;
  float    porosityDiffPp    = 0.f; // max 3-axis projected porosity deviation vs L0 foliage (p.p.)
  float    linearToneDiffPct = 0.f; // relative linear luminance shift vs L0 foliage (%)
  };

struct BuildResult {
  ClusterLod::Graph         graph;         // bark intact + foliage triangles pruned at V0 error + extended groups
  std::vector<VoxelCluster> voxelClusters; // V0..V_{L-1} voxel clusters
  std::vector<LevelMetrics> levelMetrics;  // per-level offline quality telemetry
  };

// 4x2-bit octahedral normal encoding/decoding (8 bits: low 4 = x, high 4 = y).
uint8_t           encodeOctNormal4x2(const ClusterLod::Point& n);
ClusterLod::Point decodeOctNormal4x2(uint8_t packed);

// 16-bit per-occupied-voxel attribute packing:
//   bits  0..7:  normalOct4x2 (8 bits)
//   bits  8..11: lumaDelta4 (4 bits, bias 8 => signed -8..+7)
//   bits 12..15: openness4 (4 bits, 0..15)
uint16_t packVoxelAttr(uint8_t oct4x2, int lumaDeltaSigned, uint8_t openness4);
void     unpackVoxelAttr(uint16_t packed, uint8_t& oct4x2Out, int& lumaDeltaOut, uint8_t& openness4Out);

// Compact rank of an occupied voxel bit inside a 64-bit 4x4x4 brick mask.
uint32_t voxelRank(uint64_t occMask, uint32_t voxelIdx);

// Build a hierarchical 4x4x4 Nanite Voxel DAG (V0..V3) continuing from terminal foliage clusters
// of an existing ClusterLod::Graph while keeping bark/trunk clusters as pure triangles.
BuildResult buildFoliageVoxels(const ClusterLod::Graph& graph, const BuildOptions& options);

// Encode one VoxelCluster into a 64-byte InPageCluster header + brick header words + packed voxel attr words.
void encodeVoxelClusterToWords(const VoxelCluster& vc,
                               float posStep,
                               std::span<const ClusterPages::TreeBone> rigBones,
                               float matWindPadCm,
                               ClusterPages::InPageCluster& headerOut,
                               std::vector<uint32_t>& brickWordsOut,
                               std::vector<uint32_t>& attrWordsOut);

// Strictly validate one ClusterFlagVoxel InPageCluster inside a compressed page buffer.
bool validInPageVoxelCluster(const ClusterPages::InPageCluster& cl,
                             uint32_t groupCount,
                             uint32_t totalWords,
                             std::span<const uint32_t> pageWords);

// Decode one ClusterFlagVoxel cluster from raw page bytes.
bool decodeVoxelCluster(std::span<const uint8_t> pageBytes,
                        uint32_t localClusterIndex,
                        VoxelCluster& out,
                        uint32_t& globalClusterIndexOut);

// Greedy-mesh exposed exterior faces of a Root Page voxel cluster into opaque RT Proxy-BLAS triangles
// (chunked into <= 64-vert / <= 64-tri ClusterLod::Clusters) and append to `graph`.
size_t appendVoxelProxyToGraph(const VoxelCluster& vc,
                               ClusterLod::Graph& graph,
                               uint32_t parentGroup = 0u,
                               uint32_t coarsenThresholdVoxels = 768u);

} // namespace ClusterVoxels
