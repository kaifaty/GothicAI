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

bool alphaTest(const asset::Material& material);
bool locked(const asset::Material& material, bool twoSided);
Graph build(const asset::StaticMesh& mesh, const GltfMeshColors& colors, std::span<const uint8_t> twoSided);

// The file is next to the source GLB. Only the offline content converter writes it.
// Defaults to CurrentVersion (v3: compressed 64 KiB pages + 4-way BVH); LegacyVersion (v2)
// is kept selectable for backward-compatibility tests.
void write(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32, const Graph& graph,
           uint32_t version = CurrentVersion);

// Metadata + page layout view for streaming readers (Step 1.3+); pageBlobFileOffset is the
// byte offset of pageBlob inside the .clod file (0 if synthesized from a v2 file).
struct PagedFile {
  uint32_t            version            = 0;
  uint64_t            pageBlobFileOffset = 0;
  ClusterPages::Asset asset;
  };

// Reads a v3 .clod directly into ClusterPages::Asset (or upgrades a v2 .clod in memory).
std::optional<PagedFile> readPaged(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32);

// A missing, stale or invalid file leaves the mesh on the ordinary draw path.
// Reads both v3 (decoding compressed pages) and legacy v2 files.
std::optional<Graph> read(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32,
                          const asset::StaticMesh& mesh, std::span<const uint8_t> twoSided);

}
