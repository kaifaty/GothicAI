#pragma once

#include "asset/modeltypes.h"
#include "submesh/staticmesh.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace MorphBlock {
// All indices and deltas are in shader order. The model keeps its channel
// metadata after upload. Per-instance playback and speech stay in the visual.
struct Data {
  PackedMesh                     mesh;
  std::vector<StaticMesh::Morph> channels;
  std::vector<int32_t>           indices;
  std::vector<Tempest::Vec4>     samples;
  };

Data                 prepare(asset::MorphMesh source);
std::vector<uint8_t> encode(asset::MorphMesh source,std::string_view id);
Data                 decode(std::span<const uint8_t> bytes,std::string_view id);
}
