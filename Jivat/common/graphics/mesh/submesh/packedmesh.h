#pragma once

#include "asset/worldmesh.h"
#include "asset/staticmesh.h"
#include "asset/material.h"

#include <Tempest/Pixmap>
#include <Tempest/Vec>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>
#include <utility>

#include "resourcetypes.h"
#include "graphics/mesh/texeldensity.h"

class Bounds;
class PackedMeshCache;
class CookedChunk;
struct WorldChunkMesh;
namespace ClusterLod { struct Graph; }
namespace SkinBlock { struct Reader; }

class PackedMesh {
  public:
    using Vertex        = ResourceTypes::Vertex;
    using VertexA       = ResourceTypes::VertexA;

    enum {
      MaxVert     = 64,
      MaxPrim     = 64,
      MaxInd      = MaxPrim * 3,
      MaxMeshlets = 16,
      };

    enum PkgType {
      PK_Visual,
      PK_VisualLnd,
      PK_VisualMorph,
      PK_Physic,
      };

    struct SubMesh final {
      asset::Material material;
      size_t           iboOffset = 0;
      size_t           iboLength = 0;
      bool             alphaTest = true;
      bool             alphaTestRequired = false;
      TexelDensity     texel;  // its triangles' lowest UV density and bounds, for the texture's mip level
      size_t           clusterL0Length = 0; // prefix of a cluster hierarchy's index slice used by L0 rays/seams
      size_t           rtProxyOffset   = 0; // contiguous proxy cut slice within [iboOffset, iboOffset+iboLength)
      size_t           rtProxyLength   = 0; // 0 when no cluster hierarchy is present
      uint32_t         pagedMaterial   = 0xFFFFFFFFu; // local .wcb v7 material index when paged ClusterPages eligible
      };

    struct Cluster final {
      Tempest::Vec3 pos;
      float         r = 0;
      };

    // std430. Errors and both transition spheres share the coordinate space of the mesh.
    struct ClusterLevel final {
      Tempest::Vec4 bounds {}, parentBounds {};
      float         errorCm = 0.f, parentErrorCm = 0.f;
      uint32_t      level = 0, flags = 0; // bit 0 marks a record with a hierarchy
      };
    static_assert(sizeof(ClusterLevel)==48);

    std::vector<Vertex>   vertices;
    std::vector<VertexA>  verticesA;
    std::vector<uint32_t> indices;
    std::vector<uint8_t>  indices8;

    std::vector<SubMesh>  subMeshes;
    std::vector<Cluster>  meshletBounds;
    std::vector<ClusterLevel> clusterLevels; // empty without a hierarchy, else one per meshlet
    std::shared_ptr<const CookedChunk> cookedChunk; // non-null when .wcb v7 ClusterPages are eligible for ClusterPagePool
    size_t legacyLandscapeMeshlets = 0; // counted while profiling the cooked landscape

    // Levels of detail of an own static mesh (graphics/meshlevels.h), coarser one after another: packed after the
    // mesh into the same buffers, so subMeshes, bbox() and everything before mainEnd are the mesh's own
    struct Level final {
      float                                px = 0;   // drawn while the object is under this many pixels high
      std::vector<std::pair<size_t,size_t>> sub;     // a slice of indices (offset, length) for each of subMeshes
      Tempest::Vec3                        bbox[2];  // of the level's own vertices
      };
    std::vector<Level>    levels;

    std::vector<uint32_t> verticesId; // morphs and cooked skins: source position per packed vertex, UINT32_MAX for padding
    bool                  isUsingAlphaTest = true;
    float                 strandWidth      = 0;    // strands (groommesh.cpp): the mean width of a hair, cm; 0: not strands

    PackedMesh(const asset::StaticMesh& mesh, PkgType type, bool explicitAlphaTest = false);
    PackedMesh(const asset::StaticMesh& mesh, const ClusterLod::Graph& graph);
    PackedMesh(const asset::WorldMesh& mesh, PkgType type);
    // Triangle IDs address the unchanged source polygon arrays. Materials and
    // vertex/feature IDs remain global to mesh, including unused materials.
    // Compact chunk sources may supply local-to-source vertex/feature IDs to
    // keep the heap's packing order identical to the unchanged source arrays.
    PackedMesh(const asset::WorldMesh& mesh, std::span<const uint32_t> triangles,
               std::span<const uint32_t> materialMap = {},
               std::span<const uint32_t> vertexIds = {}, std::span<const uint32_t> featureIds = {});
    // A cooked landscape visual, with the source triangles extracted into cloth left out.
    PackedMesh(const WorldChunkMesh& chunk, std::span<const uint32_t> materialMap);
    PackedMesh(const asset::SoftSkinMesh& mesh, bool keepVertexIds = false);
    // Strands of a head as ribbons (graphics/mesh/groommesh.cpp): the file of groom_export.py; share<1 keeps that
    // share of the strands, wider. Throws std::runtime_error on a broken file.
    PackedMesh(const std::filesystem::path& groom, float share);

    static std::vector<uint32_t> landscapeMaterialMap(const asset::WorldMesh& mesh);
    // Bounds of the vertices the landscape polygons use, as bbox() of PK_VisualLnd
    // gives without packing; compiled world meshes store a zero bbox.
    static std::pair<Tempest::Vec3,Tempest::Vec3> landscapeBbox(const asset::WorldMesh& mesh);

    // Native static PK_Visual only. Overrides, skinning and authored LODs keep their own preparation.
    struct CacheTiming {
      int64_t openNs=0, readNs=0, decodeNs=0;
      };
    static std::shared_ptr<PackedMeshCache> openCache(const std::filesystem::path& path);
    static std::unique_ptr<PackedMesh> readCache(PackedMeshCache& cache,const std::filesystem::path& file,
                                                 std::string_view digest,CacheTiming* timing);
    struct TextureTail {
      Tempest::Pixmap pixels;
      uint32_t width=0, height=0, levels=0;
      };
    static TextureTail readTextureTail(PackedMeshCache& cache,std::string_view digest,uint32_t skip);
    // Offline GPA validation scans every record. Runtime openCache reads only the index.
    static void verifyCache(const std::filesystem::path& path);
    static void cookCache(const std::filesystem::path& meshes,const std::filesystem::path& output,bool compress,
                          const std::filesystem::path& cookRoot={},bool author=false);

    void debug(std::ostream &out) const;

    std::pair<Tempest::Vec3,Tempest::Vec3> bbox() const;
    void translateLandscape(const Tempest::Vec3& shift);

    // Packs `level` (a mesh with the materials of this one, its submeshes in the order of subMeshes) after the mesh
    // and the levels before it
    void addLevel(const asset::StaticMesh& level, float px);
    // The mesh alone again: what collision and the hit zones are built from
    void dropLevels();

  private:
    friend struct SkinBlock::Reader;
    static std::unique_ptr<PackedMesh> decodeCache(std::span<const uint8_t> bytes,std::string_view digest);
    PackedMesh() = default;
    Tempest::Vec3 mBbox[2];
    // where the mesh's own vertices, indices, 8-bit indices and meshlet bounds end once levels follow them
    size_t        mainEnd[4] = {};

    struct Prim {
      uint32_t primId = 0;
      uint32_t mat    = 0;
      };

    struct SkeletalData {
      Tempest::Vec3 localPositions[4] = {};
      uint8_t       boneIndices[4]    = {};
      float         weights[4]        = {};
      };

    // The rest rotation of a node a soft skin is bound to (node frame -> model), found from the skin itself
    struct SkinRest {
      float rot[3][3] = {};
      bool  valid     = false;
      };
    static std::vector<SkinRest> fitSkinRest(const asset::SoftSkinMesh& skinned);

    using  Vert = std::pair<uint32_t,uint32_t>;
    struct PrimitiveHeap;
    struct Meshlet {
      Vert          vert   [MaxVert] = {};
      uint8_t       indexes[MaxInd ] = {};
      uint8_t       vertSz           = 0;
      uint8_t       indSz            = 0;
      Cluster       bounds;

      void    flush(std::vector<Vertex>& vertices,
                    std::vector<uint32_t>& indices, std::vector<uint8_t>& indices8,
                    std::vector<Cluster>& instances, const asset::WorldMesh& mesh);

      void    flush(std::vector<Vertex>& vertices, std::vector<VertexA>& verticesA,
                    std::vector<uint32_t>& indices, std::vector<uint8_t>& indices8,
                    std::vector<uint32_t>* verticesId, const std::vector<asset::Vec3>& vbo,
                    const std::vector<asset::MeshWedge>& wedgeList,
                    const std::vector<SkeletalData>* skeletal,
                    const std::vector<SkinRest>* rest, float soleY);
      bool    validate() const;

      bool    insert(const Vert& a, const Vert& b, const Vert& c);
      void    clear();
      void    updateBounds(const asset::WorldMesh& mesh);
      void    updateBounds(const asset::StaticMesh& mesh);
      void    updateBounds(const std::vector<asset::Vec3>& vbo);
      bool    canMerge(const Meshlet& other) const;
      bool    hasIntersection(const Meshlet& other) const;
      float   qDistance(const Meshlet& other) const;
      void    merge(const Meshlet& other);
      };

    bool   addTriangle(Meshlet& dest, const asset::WorldMesh* mesh, const asset::SubMesh* proto_mesh, size_t id);

    void   packPhysics(const asset::WorldMesh& mesh, PkgType type);

    //
    void   packMeshletsLnd(const asset::WorldMesh& mesh);
    void   packMeshletsLnd(const asset::WorldMesh& mesh, std::span<const uint32_t> triangles,
                          std::span<const uint32_t> materialMap,
                          std::span<const uint32_t> vertexIds = {}, std::span<const uint32_t> featureIds = {});
    void   packMeshletsObj(const asset::StaticMesh& mesh, bool keepVertexIds,
                           const std::vector<SkeletalData>* skeletal,
                           const std::vector<SkinRest>* rest = nullptr);

    std::vector<Meshlet> buildMeshlets(const asset::WorldMesh* mesh, const asset::SubMesh* proto_mesh,
                                       PrimitiveHeap& heap, std::vector<bool>& used,
                                       std::span<const uint32_t> vertexIds = {}, std::span<const uint32_t> featureIds = {});

    void   computeBbox();
    void   measureTexels();
    void   measureBindTexels(const asset::StaticMesh& mesh);

    void   dbgUtilization(const std::vector<Meshlet>& meshlets);
    void   dbgMeshlets(const asset::WorldMesh& mesh, const std::vector<Meshlet*>& meshlets);
  };

