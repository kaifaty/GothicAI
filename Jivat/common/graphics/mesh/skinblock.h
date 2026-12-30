#pragma once

#include "submesh/packedmesh.h"

#include <string>
#include <vector>

namespace SkinBlock {
using Bytes = std::vector<uint8_t>;

struct Mesh {
  std::vector<PackedMesh>                        skins;
  std::vector<std::pair<std::string,PackedMesh>> attachments;
  std::string                                    rig;
  };

// An empty rig denotes a separately distributed skin. Use MaxSkeletalNodes until
// binding, then decode with the actual palette size. The archive owns integrity.
Bytes encode(const asset::ModelMesh& mesh, std::string_view rig, size_t palette, bool explicitAlphaTest = false);
Mesh  decode(std::span<const uint8_t> bytes, std::string_view expectedRig, size_t palette);

// JMP1 geometry uses the rigid vertex stream with one source ID per packed
// vertex. Validate wedges and triangles before the packer follows their indices.
PackedMesh packMorph(const asset::StaticMesh& source);
Bytes      encodeMorph(size_t sourceVertices, const PackedMesh& packed);
PackedMesh decodeMorph(std::span<const uint8_t> bytes);
}
