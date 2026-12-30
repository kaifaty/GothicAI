#pragma once

#include <Tempest/VertexBuffer>
#include <Tempest/IndexBuffer>
#include <Tempest/Device>
#include <Tempest/Matrix4x4>

#include <cstdint>
#include <utility>
#include <vector>

#include "asset/staticmesh.h"
#include "asset/modeltypes.h"

#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/mesh/submesh/animmesh.h"

#include "resourcetypes.h"

class Skeleton;
class PackedMesh;
class PhysicMeshShape;
struct GltfHeadMesh;
struct FaceProfile;
namespace SkinBlock { struct Mesh; }
namespace MorphBlock { struct Data; Data prepare(asset::MorphMesh source); }

class ProtoMesh {
  public:
    size_t probeCpuBytes() const;

    using Vertex = ResourceTypes::VertexA;

    // collision=false: a mesh that is only drawn (strands of a head): no hull, no physic shape, no hit points
    ProtoMesh(PackedMesh&&  pm, std::string_view fname, bool collision = true, const PackedMesh* visual = nullptr);
    ProtoMesh(PackedMesh&&  pm, const std::vector<asset::MorphAnimation>& aniList, std::string_view fname);
    ProtoMesh(MorphBlock::Data&& data, std::string_view fname);
    ProtoMesh(const asset::ModelHierarchy& hierarchy, const asset::ModelMesh& lib, std::unique_ptr<Skeleton>&& sk, std::string_view fname, bool explicitAlphaTest = false);
    ProtoMesh(const asset::ModelHierarchy& lib, std::unique_ptr<Skeleton>&& sk, std::string_view fname);
    ProtoMesh(const asset::ModelMesh& lib, std::unique_ptr<Skeleton>&& sk, std::string_view fname, bool explicitAlphaTest = false);
    ProtoMesh(SkinBlock::Mesh&& lib, std::unique_ptr<Skeleton>&& sk, std::string_view fname);
    ProtoMesh(const Material& mat, std::vector<ResourceTypes::Vertex> vbo, std::vector<uint32_t> ibo); //decals
    ProtoMesh(ProtoMesh&&)=delete;
    ProtoMesh& operator=(ProtoMesh&&)=delete;
    ~ProtoMesh();

    struct SubMesh final {
      Material                         material;
      Tempest::IndexBuffer<uint32_t>   ibo;
      std::unique_ptr<PhysicMeshShape> shape;
      };

    struct SubMeshId final {
      size_t                id    = 0;
      size_t                subId = 0;
      };

    struct Node {
      size_t                attachId  = size_t(-1);
      size_t                parentId  = size_t(-1);
      bool                  hasChild  = false;
      Tempest::Matrix4x4    transform;

      size_t                submeshIdB = 0;
      size_t                submeshIdE = 0;
      };

    struct Attach : StaticMesh {
      using StaticMesh::StaticMesh;
      Attach(Attach&&)=default;
      Attach& operator=(Attach&&)=default;
      ~Attach();

      std::string                      name;
      bool                             hasNode=false;
      std::unique_ptr<PhysicMeshShape> shape;
      std::vector<Tempest::Vec3>       hullVertices; // exact indexed visual vertices, centimetres
      };

    struct Pos {
      std::string        name;
      Tempest::Matrix4x4 transform;
      size_t             node=0;
      };

    using Morph = StaticMesh::Morph;

    // animation
    std::unique_ptr<Skeleton>      skeleton;
    std::vector<AnimMesh>          skined;
    std::vector<Morph>             morph;
    Tempest::StorageBuffer         morphIndex;
    Tempest::StorageBuffer         morphSamples;

    std::vector<Attach>            attach;
    std::vector<Node>              nodes;
    std::vector<SubMeshId>         submeshId;

    std::vector<Pos>               pos;
    Tempest::Vec3                  bboxMesh[2];

    // the shape of the mesh, the hit zones are fitted to it (graphics/mesh/hitzones): its points, thinned; a
    // skinned mesh by the bone each follows the most, in the bone's frame (rigid parts at their bones too)
    std::vector<Tempest::Vec3>              points;
    std::vector<std::vector<Tempest::Vec3>> nodePoints;
    std::vector<std::vector<Tempest::Vec3>> attachPoints; // by attachment: those without a node go on the
                                                          // bone of their name (a golem's stones)

    std::string                    scheme, fname;
    // Independent of the original MMB animations. Logical vertices plus the
    // meshlet map are retained for CPU face deformation and eye rotation.
    std::unique_ptr<GltfHeadMesh>   head;
    // characters.json "face": the old face anim names as weights of the head's shapes (graphics/mesh/facerig)
    std::unique_ptr<FaceProfile>    face;

    bool                           fitsSkin(const Skeleton& target) const;
    size_t                         skinedNodesCount() const;
    size_t                         findNode(std::string_view name,size_t def=size_t(-1)) const;
    const Tempest::Vec3*           bbox() const;
    void                           appendItemVertices(std::vector<Tempest::Vec3>& vertices) const;
    // Lowest point of the exact indexed body skin, using the renderer's four
    // bone weights and fatness displacement. No GPU access or pose changes.
    bool                           minSkinnedVertex(const Tempest::Matrix4x4* worldBones, size_t count,
                                                     const Tempest::Matrix4x4& object, float fatness,
                                                     Tempest::Vec3& point) const;
    // the exact indexed body skin (each vertex by up to four bones, in their frames): the quiver fits to it
    const std::vector<ResourceTypes::VertexA>& skinVertexData() const { return skinVertices; }
    uint64_t                       cacheId() const noexcept { return cacheUid; }

  private:
    friend struct ProtoMeshContractAccess;
    friend MorphBlock::Data MorphBlock::prepare(asset::MorphMesh source);
    void bindMorph();

    struct VertIdIndex {
      explicit VertIdIndex(const std::vector<uint32_t>& vertId);
      bool isDense() const noexcept { return dense; }
      bool hasPadding() const noexcept { return padding; }

      static constexpr uint32_t DenseMaxHardLimit = 1u << 20;
      std::vector<uint32_t>                     offsets;
      std::vector<uint32_t>                     positions;
      std::vector<std::pair<uint32_t,uint32_t>> sparse;
      uint32_t                                  maxId   = 0;
      bool                                      dense   = false;
      bool                                      padding = false;
      };

    static uint64_t                nextCacheId() noexcept;
    uint64_t                       cacheUid = nextCacheId();
    std::vector<Vertex>            skinVertices;
    void                           setupScheme(std::string_view s);
    template<class Attachments, class Skins>
    void                           initModel(Attachments& attachments, const Skins& skins, bool explicitAlphaTest);
    void                           initNodesAndSubmeshes();
    void                           shapeOfAttach(std::vector<std::vector<Tempest::Vec3>>&& attachPoints);
    void                           shapeOfSkin(const PackedMesh& pkg);
    static void                    bindAttachIds(std::vector<Node>& nodes, const std::vector<Attach>& attach, const Skeleton* skeleton);
    static void                    remap(const asset::MorphAnimation& a,
                                         const std::vector<uint32_t>& vertId,
                                         std::vector<int32_t>& remapId,
                                         std::vector<Tempest::Vec4>& samples,
                                         size_t idOffset);
    static void                    remap(const asset::MorphAnimation& a,
                                         const std::vector<uint32_t>& vertId,
                                         const VertIdIndex& vertIndex,
                                         std::vector<int32_t>& remapId,
                                         std::vector<Tempest::Vec4>& samples,
                                         size_t idOffset);

    static Morph                   mkAnimation(const asset::MorphAnimation& a);
  };
