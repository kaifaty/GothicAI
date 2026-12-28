#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "grassplace.h"
#include "grasspack.h"

namespace Grass {

// 3D volumetric botanical mesh library for true volumetric wildflowers, broadleaf rosettes,
// grass panicles, woodland ferns and marsh cattails (reports/render-features/2026-12-07-volumetric-plants).
// Supports loading an external 2-LOD TRELLIS.2 PBR mesh pack (`materials/grass_flora_mesh/meshes.bin` +
// 4K albedo/normal/orm atlas) with automatic fallback to the built-in procedural 3D library (<200 KB).
constexpr uint32_t FloraMeshSpeciesCount = 10;
constexpr uint32_t FloraMeshHeaderUints  = 4; // {lod0Stride, lod1Stride, lod1BaseOffset, speciesCount}
constexpr uint32_t FloraMeshFileMagic    = 0x4D4C4647u; // "GFLM"
constexpr uint32_t FloraMeshFileVersion  = 1u;

// Species IDs matching grass_mesh.vert:
//   0..7: KindFlower species (same order as grassFlora3dCell: daisy, buttercup, clover, cornflower,
//         poppy, broadleaf plantain/clover rosette, yarrow umbel, wild grass panicle)
//   8:    KindFern    (3D shuttlecock woodland/swamp fern bush)
//   9:    KindCattail (3D stalk + cylindrical velvety seedhead + V-folded sword leaves)
constexpr uint32_t FloraMeshFernId    = 8;
constexpr uint32_t FloraMeshCattailId = 9;

// 64-byte dual-mode vertex layout shared by textured TRELLIS.2 PBR pack & built-in procedural fallback:
//   - Textured PBR pack (`textured == true`):
//       (px, py, pz, windFlex) : local plant coords (root at 0, y in ~0..1) + wind bend weight
//       (nx, ny, nz, sss)      : smooth 3D botanical normal + translucency
//       (r,  g,  b,  ao)       : tangent xyz + bitangent sign (+1/-1)
//       (rough, harmony, partVar, heightFrac) : atlas u, atlas v, foliage harmony [0..1], heightFrac [0..1]
//   - Procedural fallback (`textured == false`):
//       (r,  g,  b,  ao)       : linear botanical color + baked cavity/base AO
//       (rough, harmony, partVar, heightFrac) : roughness, ground tint harmony, partVar, heightFrac
struct alignas(16) FloraMeshVertex final {
  float px = 0.f, py = 0.f, pz = 0.f, windFlex = 0.f;
  float nx = 0.f, ny = 1.f, nz = 0.f, sss      = 0.5f;
  float r  = 0.5f, g = 0.5f, b = 0.5f, ao      = 1.f;
  float rough = 0.6f, harmony = 0.f, partVar = 0.f, heightFrac = 0.f;
  };
static_assert(sizeof(FloraMeshVertex) == 64);

struct FloraMeshLibrary final {
  std::vector<FloraMeshVertex> vertices;
  // First 4 uints: {lod0Stride, lod1Stride, lod1BaseOffset, speciesCount}.
  // Followed by LOD0 index tables [speciesCount * lod0Stride] and (if distinct) LOD1 tables [speciesCount * lod1Stride].
  // Unused tail slots carry 0xFFFFFFFFu.
  std::vector<uint32_t>        indices;
  uint32_t                     lod0Stride = 0; // index count per species for LOD0 (verts = tris * 3)
  uint32_t                     lod1Stride = 0; // index count per species for LOD1 (verts = tris * 3)
  bool                         textured   = false;
  std::vector<uint32_t>        triCount;     // actual non-degenerate LOD0 triangle count per species
  std::vector<uint32_t>        lod1TriCount; // actual non-degenerate LOD1 triangle count per species
  };

// The low 21 bits address up to two million vertices. Higher bits select the plant in a pack.
constexpr uint32_t FloraVertexBits = 21;
struct FloraMeshIndices final {
  struct Range { uint32_t first, count; };
  void build(const FloraMeshLibrary& lib);
  Range range(uint8_t mesh, uint8_t links, uint32_t pack) const;
  std::vector<uint32_t> packed(uint32_t pack) const;

  private:
    std::array<std::array<Range,FloraMeshSpeciesCount>,2> ranges = {};
    std::vector<uint32_t> vertices;
  };

FloraMeshLibrary buildFloraMeshLibrary();
bool             loadFloraMeshPack(const std::filesystem::path& path, FloraMeshLibrary& out);

}
