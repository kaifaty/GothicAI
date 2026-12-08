#pragma once

#include <filesystem>
#include <optional>

#include "gltfmeshcolor.h"
#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"

namespace MeshClusterLod {

using Graph = ClusterLod::Graph;

constexpr uint32_t LegacyVersion  = 2;
constexpr uint32_t CurrentVersion = 3;
constexpr uint32_t SkinnedVersion = 4; // v3 + optional tree wind bone rig & offline wind bounds
constexpr uint32_t VoxelVersion   = 5; // v4 + ClusterFlagVoxel 4x4x4 Nanite Voxel brick clusters

constexpr uint32_t PagedFlagOfflineWindBounds = 1u;
constexpr uint32_t PagedFlagVoxels            = 2u;

bool alphaTest(const asset::Material& material);
bool locked(const asset::Material& material, bool twoSided);
Graph build(const asset::StaticMesh& mesh, const GltfMeshColors& colors, std::span<const uint8_t> twoSided);

// The file is next to the source GLB. Only the offline content converter writes it.
// Defaults to CurrentVersion (v3: compressed 64 KiB pages + 4-way BVH); LegacyVersion (v2)
// is kept selectable for backward-compatibility tests; SkinnedVersion (v4) writes an asset
// built with a tree wind rig and/or offline wind bounds.
void write(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32, const Graph& graph,
           uint32_t version = CurrentVersion);

// Writes a pre-built ClusterPages::Asset (v3 when no rig & no flags, v4 when rigged or flagged).
void writePagedAsset(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32,
                     const ClusterPages::Asset& asset, uint32_t headerFlags = 0u);

// Metadata + page layout view for streaming readers (Step 1.3+); pageBlobFileOffset is the
// byte offset of pageBlob inside the .clod file (0 if synthesized from a v2 file).
struct PagedFile {
  uint32_t            version            = 0;
  uint64_t            pageBlobFileOffset = 0;
  ClusterPages::Asset asset;
  };

// Lightweight v3 metadata + Root Pages only (leaves Streaming Pages on disk for async LRU streaming).
struct PagedMetadata {
  std::filesystem::path                 filePath;
  uint64_t                              pageBlobFileOffset = 0;
  float                                 positionStep       = ClusterPages::MinObjectPositionStep;
  uint32_t                              rootPageCount      = 0;
  uint32_t                              clusterCount       = 0;
  uint32_t                              headerFlags        = 0; // PagedFlag*
  float                                 rigHeightCm        = 0.f;
  float                                 rigMaxWindTravelCm = 0.f;
  std::vector<ClusterLod::Group>        groups;
  std::vector<uint32_t>                 groupChildPage;
  std::vector<ClusterPages::BvhNode>    bvhNodes;
  std::vector<ClusterPages::PageHeader> pages;
  std::vector<uint32_t>                 pageDeps;
  std::vector<ClusterPages::TreeBone>   rigBones;
  std::vector<uint8_t>                  rootPagesBlob; // contiguous bytes of pages[0 .. rootPageCount-1]

  bool hasTreeRig() const { return !rigBones.empty(); }
  bool hasOfflineWindBounds() const { return (headerFlags & PagedFlagOfflineWindBounds) != 0u || !rigBones.empty(); }
  bool hasVoxels() const { return (headerFlags & PagedFlagVoxels) != 0u; }
  };

// Reads a v3 .clod directly into ClusterPages::Asset (or upgrades a v2 .clod in memory).
std::optional<PagedFile> readPaged(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32);

// Reads ONLY v3 header, BVH/page metadata and Root Pages from disk (0 streaming pages read into RAM).
// Returns std::nullopt for missing, stale, v2 or invalid files.
std::optional<PagedMetadata> readPagedMetadata(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32);

// A missing, stale or invalid file leaves the mesh on the ordinary draw path.
// Reads both v3 (decoding compressed pages) and legacy v2 files.
std::optional<Graph> read(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32,
                          const asset::StaticMesh& mesh, std::span<const uint8_t> twoSided);

}
