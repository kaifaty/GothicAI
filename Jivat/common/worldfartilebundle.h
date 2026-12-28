#pragma once

// Cooked distant landscape tile bundle (fartiles.wft, docs/landscape-plan.md Д6, task 4):
// a compact, little-endian binary bundle lying beside chunks.wci, cloth.wcl and collision.wcol.
// Each tile merges an N x N block of 64 m landscape chunks (default 4 x 4 = 256 m) with internal
// chunk borders unlocked for simplification while keeping the outer tile perimeter locked bit-for-bit
// to level 0 so tile-to-tile and tile-to-detail transitions stay watertight with zero cracks.
//
// Little-endian, matching .wcb / chunks.wci / cloth.wcl / collision.wcol (worldchunkbinary.h):
// a 144-byte header, a directory of 32-byte entries, 16-byte aligned sections:
//
//   offset size  header field
//        0    4  magic "GWFT"
//        4    4  version (1)
//        8    4  0x01020304 (byte order check)
//       12    4  header size (144)
//       16    8  file size
//       24    8  size of the source .ZEN (world.json "source")
//       32    4  its CRC32
//       36    4  cell count, as world.json lists them
//       40    4  tileCells (chunks per tile side, default 4)
//       44    4  flags (wft::Flag bits)
//       48    4  WorldCloth::Algorithm
//       52    4  targetErrorCm (f32)
//       56    4  maxErrorCm (f32)
//       60    4  section count (6)
//       64   32  SHA-256 of the index file's bytes (chunks.wci) it was cooked with
//       96   32  SHA-256 of the cloth rules text (data/cloth-world.csv)
//      128    8  directory offset
//      136    8  zero
//
//   type stride section
//      1     64 tiles      tileX, tileZ i32; min[3], max[3] f32; cellFirst, cellCount, vertexFirst, vertexCount,
//                          triangleFirst, triangleCount u32; maxErrorCm f32; reserved u32
//      2      4 tileCells  cell indices (u32, world.json order) owned by each tile
//      3     36 vertices   x, y, z, nx, ny, nz, u, v f32; light u32 (ARGB8, matching wcb::Feature::light)
//      4     16 triangles  v0, v1, v2 u32 (local to tile's vertex slice), material u32 (into section 5)
//      5     88 materials  wcb::Material records
//      6      1 strings    UTF-8 bytes of material names/textures/detailObjects

#include "asset/worldmesh.h"
#include "worldchunkbinary.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct CookedSet;

namespace wft {

constexpr uint32_t    Version    = 1;
constexpr uint32_t    HeaderSize = 144;
constexpr const char* FileName   = "fartiles.wft";

enum Flag : uint32_t {
  OuterBorderLocked = 1u << 0, // outer tile perimeter edges match level 0 bit-for-bit
  };

struct Tile {
  int32_t  tileX = 0, tileZ = 0;
  float    min[3] = {};
  float    max[3] = {};
  uint32_t cellFirst = 0, cellCount = 0;
  uint32_t vertexFirst = 0, vertexCount = 0;
  uint32_t triangleFirst = 0, triangleCount = 0;
  float    maxErrorCm = 0.f;
  uint32_t reserved = 0;
  };

struct Vertex {
  float    x = 0.f, y = 0.f, z = 0.f;
  float    nx = 0.f, ny = 0.f, nz = 0.f;
  float    u = 0.f, v = 0.f;
  uint32_t light = 0xFFFFFFFFu;
  };

struct Triangle {
  uint32_t v[3] = {};
  uint32_t material = 0;
  };

struct Header {
  uint64_t               worldSize      = 0;
  uint32_t               worldCrc32     = 0;
  uint32_t               cells          = 0;
  uint32_t               tileCells      = 4;
  uint32_t               flags          = OuterBorderLocked;
  uint32_t               clothAlgorithm = 0;
  float                  targetErrorCm  = 0.f;
  float                  maxErrorCm     = 0.f;
  std::array<uint8_t,32> indexSha256 {};
  std::array<uint8_t,32> rulesSha256 {};
  };

}

struct FarTileBundleData {
  wft::Header                                      header;
  std::vector<wft::Tile>                           tiles;
  std::vector<uint32_t>                            tileCells;
  std::vector<wft::Vertex>                         vertices;
  std::vector<wft::Triangle>                       triangles;
  std::vector<std::pair<uint32_t,asset::Material>> materials; // source index or wcb::None, and material
  };

std::filesystem::path cookedFarTilesPath(const std::filesystem::path& dir,
                                         const std::filesystem::path& overrideDir = {},
                                         const std::filesystem::path& outDir = {});

std::vector<uint8_t> encodeFarTileBundle(const FarTileBundleData& data);

// Validated reader of fartiles.wft. Supports full-memory open()/read() (for tests and verify-cooked-world)
// as well as lightweight openHeader() + thread-safe on-demand readTileMesh() (for game streaming without
// keeping the entire tile geometry pinned in CPU RAM).
class FarTileBundle {
  public:
    static FarTileBundle open(std::span<const uint8_t> bytes, const std::string& name,
                              std::shared_ptr<const void> owner = {});
    static FarTileBundle read(const std::filesystem::path& path);
    static FarTileBundle openHeader(const std::filesystem::path& path);

    const std::string&               name()      const { return source; }
    const wft::Header&               header()    const { return head; }
    std::span<const wft::Tile>       tiles()     const { return tileSpan; }
    std::span<const uint32_t>        tileCells() const { return tileCellSpan; }
    std::span<const wcb::Material>   materials() const { return materialSpan; }
    std::span<const wft::Vertex>     vertices()  const { return vertexSpan; }   // empty when opened with openHeader
    std::span<const wft::Triangle>   triangles() const { return triangleSpan; } // empty when opened with openHeader
    asset::Material                  material(size_t i) const;
    std::vector<asset::Material>     allMaterials() const;

    std::span<const uint32_t>        cellsOf(size_t tileIndex) const;
    // Builds a self-contained asset::WorldMesh for one tile (works in both in-memory and on-demand header mode).
    // Safe to call concurrently from multiple worker threads.
    asset::WorldMesh                 readTileMesh(size_t tileIndex) const;
    size_t                           memoryBytes() const;

  private:
    std::shared_ptr<const void>    owner; // keeps full bytes or on-demand metadata alive across copies/moves
    std::filesystem::path          filePath;
    std::string                    source;
    wft::Header                    head {};
    std::span<const wft::Tile>     tileSpan;
    std::span<const uint32_t>      tileCellSpan;
    std::span<const wft::Vertex>   vertexSpan;
    std::span<const wft::Triangle> triangleSpan;
    std::span<const wcb::Material> materialSpan;
    std::span<const uint8_t>       stringSpan;
    uint64_t                       vertexSectionOffset   = 0;
    uint32_t                       vertexSectionCount    = 0;
    uint64_t                       triangleSectionOffset = 0;
    uint32_t                       triangleSectionCount  = 0;
    bool                           onDemand              = false;
  };

// Throws std::runtime_error when the bundle does not match the loaded cooked set.
void checkFarTileBundle(const FarTileBundle& bundle, const CookedSet& set);
