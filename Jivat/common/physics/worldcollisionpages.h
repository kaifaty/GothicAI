#pragma once

#include "asset/worldmesh.h"
#include "worldchunkmanifest.h"

#include <array>
#include <filesystem>
#include <map>
#include <span>
#include <utility>
#include <vector>

struct CookedSet;

// Derived from the final D4 mesh, after cloth exclusion and optional simplification.
// One immutable file: independent blocks, shared catalogue, fixed-size footer.
// A selection names block ordinals in this catalogue only. Border faces
// have a shared block, separate from either cell's interior.
class CollisionPages final {
  public:
    using Digest = std::array<uint8_t,32>;
    static constexpr const char* FileName = "collision.wcp";
    struct Block {
      asset::Aabb bounds; // actual coverage, world cm
      uint64_t    offset = 0, bytes = 0;
      Digest      sha256 {};
      };
    struct Region {
      asset::WorldMesh mesh;
      // Local -> original WCOL ids. Keep distinct coincident faces and their winding.
      std::vector<uint32_t> vertices, triangles;
      uint64_t bytesRead = 0;
      };

    // The set carries the index hash already checked at world load. A caller
    // pinned to a particular D4 build can also require the exact WCOL hash.
    static CollisionPages open(const CookedSet& set, const Digest* expectedSource = nullptr);
    // Both files stay independently seekable. IDs of the active file keep their values.
    void attach(CollisionPages neighbour, asset::Vec3 translation);
    bool fromNeighbour(uint32_t face) const {
      return face>=secondary.firstFace && face<triangleCount;
      }
    bool neighbourCovers(float x,float z) const {
      if(secondary.firstBlock==UINT32_MAX)
        return false;
      const auto cell=ChunkId::fromPosition(x,z);
      const auto it=coverage.find({cell.x,cell.z});
      // attach() appends translated blocks after all primary blocks in each cell.
      return it!=coverage.end() && it->second.back()>=secondary.firstBlock;
      }
    std::span<const Block> blocks() const { return entries; }
    const asset::Aabb& bounds() const { return worldBounds; }
    uint64_t catalogueBytes() const { return metadataBytes; }
    const Digest& identity() const { return catalogueHash; }
    std::span<const asset::Material> sectorMaterials() const { return materials; }
    std::vector<uint32_t> select(ChunkId lo,ChunkId hi) const;
    std::vector<uint32_t> select(std::span<const ChunkId> cells) const;
    Region read(std::span<const uint32_t> selection) const;
    // Streaming keeps a single catalogue. Material indices refer to sectorMaterials().
    Region readBlock(uint32_t id) const;
    Region readAll() const;

    // Publish only after reading back the complete staging file.
    static bool cook(const CookedSet& set, const asset::WorldMesh& mesh, const Digest& source);

  private:
    Region decode(std::span<const uint32_t> selection) const;
    static CollisionPages openFile(const std::filesystem::path& path, const CookedSet& set, const Digest* expectedSource);
    std::filesystem::path file;
    struct {
      std::filesystem::path file;
      asset::Vec3 shift {};
      uint32_t firstBlock=UINT32_MAX, firstVertex=UINT32_MAX, firstFace=UINT32_MAX, firstMaterial=UINT32_MAX;
      } secondary;
    std::vector<Block> entries;
    std::map<std::pair<int32_t,int32_t>,std::vector<uint32_t>> coverage;
    std::vector<asset::Material> materials;
    asset::Aabb worldBounds {};
    uint32_t vertexCount = 0, triangleCount = 0;
    uint64_t metadataBytes = 0;
    Digest catalogueHash {};
  };
