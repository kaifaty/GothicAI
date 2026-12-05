#pragma once

// Cooked static collision bundle (collision.wcol, docs/landscape-plan.md Д4):
// a compact, little-endian binary collision mesh lying beside chunks.wci and cloth.wcl.
// It carries only what PackedMesh PK_Physic / StaticCollision::pack reads — world positions
// in centimetres, triangle indices, and material group / sector names — with world cloth
// triangles already excluded. It can hold either an exact copy of the post-cloth landscape
// (SameAsDraw, for bit-exact verification) or a simplified coarse collision mesh (Coarse,
// <= 5 cm error on walkable surfaces, matching x1 build/cache cost on x16 worlds).
//
// Little-endian, in the style of .wcb / chunks.wci / cloth.wcl (worldchunkbinary.h):
// a 144-byte header, a directory of 32-byte entries, 16-byte aligned sections:
//
//   offset size  header field
//        0    4  magic "GWCO"
//        4    4  version (1)
//        8    4  0x01020304 (byte order check)
//       12    4  header size (144)
//       16    8  file size
//       24    8  size of the source .ZEN (world.json "source")
//       32    4  its CRC32
//       36    4  cell count, as world.json lists them
//       40    4  flags (wcol::Flag bits)
//       44    4  WorldCloth::Algorithm
//       48    4  targetErrorCm (f32)
//       52    4  maxErrorCm (f32)
//       56   32  SHA-256 of the index file's bytes (chunks.wci) it was cooked with
//       88   32  SHA-256 of the cloth rules text (data/cloth-world.csv)
//      120    4  section count
//      124    4  zero
//      128    8  directory offset
//      136    8  zero
//
//   type stride section
//      1     12 vertices   x, y, z f32 (world centimetres)
//      2     16 triangles  v0, v1, v2, material u32
//      3     16 materials  group u32, disableCollision u32, name (offset, size u32)
//      4      1 strings    UTF-8 bytes of material/sector names
//      5     56 cells      x, z i32; triFirst, triCount u32; glbSize u64; glbSha256 u8[32] (optional: 0 or cellCount)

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

namespace wcol {

constexpr uint32_t    Version    = 1;
constexpr uint32_t    HeaderSize = 144;
constexpr const char* FileName   = "collision.wcol";

enum Flag : uint32_t {
  Coarse           = 1u << 0, // simplified coarse collision mesh
  SameAsDraw       = 1u << 1, // exact unsimplified post-cloth collision mesh
  FromCollisionGlb = 1u << 2, // authored from explicit role="collision" GLBs
  };

struct Vertex {
  float x, y, z;
  };

struct Triangle {
  uint32_t v[3];
  uint32_t material;
  };

struct Material {
  uint32_t       group;
  uint32_t       disableCollision;
  wcb::StringRef name;
  };

struct Cell {
  int32_t  x, z;
  uint32_t triFirst, triCount;
  uint64_t glbSize;
  uint8_t  glbSha256[32];
  };

struct Header {
  uint64_t               worldSize      = 0;
  uint32_t               worldCrc32     = 0;
  uint32_t               cells          = 0;
  uint32_t               flags          = 0;
  uint32_t               clothAlgorithm = 0;
  float                  targetErrorCm  = 0.f;
  float                  maxErrorCm     = 0.f;
  std::array<uint8_t,32> indexSha256 {};
  std::array<uint8_t,32> rulesSha256 {};
  };

}

struct CollisionBundleData {
  wcol::Header            header;
  asset::WorldMesh        mesh;  // vertices, materials (group/name/disable_collision), vertex_indices, material_indices
  std::vector<wcol::Cell> cells; // optional: empty or header.cells entries
  };

std::filesystem::path cookedCollisionPath(const std::filesystem::path& dir,
                                          const std::filesystem::path& overrideDir = {},
                                          const std::filesystem::path& outDir = {});

std::vector<uint8_t> encodeCollisionBundle(const CollisionBundleData& data);

class CollisionBundle {
  public:
    static CollisionBundle open(std::span<const uint8_t> bytes, const std::string& name,
                                std::shared_ptr<const void> owner = {});
    static CollisionBundle read(const std::filesystem::path& path);

    const std::string&            name()      const { return source; }
    const wcol::Header&           header()    const { return head; }
    std::span<const wcol::Vertex> vertices()  const { return vertexSpan; }
    std::span<const wcol::Triangle> triangles() const { return triangleSpan; }
    std::span<const wcol::Material> materials() const { return materialSpan; }
    std::span<const wcol::Cell>   cells()     const { return cellSpan; }
    std::string_view              string(const wcb::StringRef& ref) const;

    // Builds the slim asset::WorldMesh ready for PackedMesh PK_Physic / StaticCollision::pack.
    asset::WorldMesh toWorldMesh() const;

  private:
    std::shared_ptr<const void>     owner;
    std::string                     source;
    wcol::Header                    head {};
    std::span<const wcol::Vertex>   vertexSpan;
    std::span<const wcol::Triangle> triangleSpan;
    std::span<const wcol::Material> materialSpan;
    std::span<const uint8_t>        stringSpan;
    std::span<const wcol::Cell>     cellSpan;
  };

// Validates that bundle matches the loaded cooked set, world cloth rules and algorithm.
// Throws std::runtime_error with a concise reason on mismatch.
void checkCollisionBundle(const CollisionBundle& bundle, const CookedSet& set);
