#pragma once

// Internal records shared by source verification and the runtime chunk reader.
#include "gothicglb.h"
#include "worldchunksruntime.h"

#include <array>
#include <map>
#include <tuple>

namespace WorldGlb {

[[noreturn]] void fail(const std::string& reason);
std::filesystem::path chunkPath(const std::filesystem::path& dir, const std::filesystem::path& overrideDir,
                                const std::string& chunk);

// Vertex and feature identity across chunks: the source index carried in
// _VERTEX/_FEATURE plus the exact values, so an edit that moves one copy of
// a shared vertex splits it instead of moving the other chunk's copy.
struct VertexKey {
  int64_t  id;
  uint32_t x,y,z;
  bool operator<(const VertexKey& o) const { return std::tie(id,x,y,z)<std::tie(o.id,o.x,o.y,o.z); }
  };

struct FeatureKey {
  int64_t  id;
  uint32_t u,v,light,nx,ny,nz;
  bool operator<(const FeatureKey& o) const {
    return std::tie(id,u,v,light,nx,ny,nz)<std::tie(o.id,o.u,o.v,o.light,o.nx,o.ny,o.nz);
    }
  };

struct Corner {
  VertexKey         vertex;
  asset::Vec3      position;
  FeatureKey        feature;
  asset::VertexFeature value;
  };

struct Triangle {
  int64_t                 order;     // source triangle index, or -1 for edited geometry
  size_t                  material;  // index into the reader's material list
  std::array<Corner,3>    corners;
  int32_t                 lightmap;
  asset::PolygonFlagSet  flags;
  uint32_t                chunk;     // manifest index, retained through source-order stitching
  uint32_t                source;    // triangle ordinal in this chunk's GLB traversal
  };

struct ReadMaterial {
  int64_t          index; // source material index, or -1
  asset::Material material;
  };

struct SourceIds {
  std::vector<asset::Material> materials;
  std::map<int64_t,uint32_t> materialIds;
  std::map<std::string,uint32_t> addedMaterials;
  // Only added/split keys need storage; unchanged source keys keep their ID.
  // Keep immutable keys contiguous instead of retaining reader tree nodes.
  std::vector<std::pair<VertexKey,uint32_t>> vertices;
  std::vector<std::pair<FeatureKey,uint32_t>> features;
  size_t vertexCount = 0;
  size_t featureCount = 0;
  };

class ChunkReader {
  public:
    std::vector<ReadMaterial> materials;
    std::vector<Triangle>     triangles;

    void read(const std::filesystem::path& path) { read(gothicglb::parseGlb(path)); }
    void read(const gothicglb::ParsedGlb& glb);
    asset::WorldMesh stitch(const std::filesystem::path& dir, const WorldCellManifest& manifest,
                            ChunkTable& table, SourceIds* source, WorldChunkTrace* trace) const;

  private:
    size_t  chunk = 0;
    size_t  triangleStart = 0;
    std::map<int64_t,size_t>     byIndex;
    std::map<std::string,size_t> byRecord;

    size_t material(const cgltf_data& d, const cgltf_material* m);
    void readNode(const cgltf_data& d, const cgltf_node& node);
  };

} // namespace WorldGlb
