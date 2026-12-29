#pragma once

#include <Tempest/Texture2d>
#include <Tempest/Matrix4x4>
#include <Tempest/UniformBuffer>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "resourcetypes.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "visualobjects.h"

class AttachBinder;
class PfxEmitterMesh;
class Pose;
class ProtoMesh;
class LightSource;
class Npc;
struct PoseMeshSboContract;
namespace TestBench { bool ragdollBodyDrawable(const Npc& npc); }

class MeshObjects final {
  private:
    using Item = VisualObjects::Item;
    struct CpuNode {
      Bounds                  bounds;
      Material                material;
      Tempest::Matrix4x4      position;
      const StaticMesh*       mesh = nullptr;
      uint32_t                offset = 0, length = 0;
      };

  public:
    // A CPU owner stores attachment geometry without creating VisualObjects or GPU storage.
    MeshObjects()=default;
    MeshObjects(VisualObjects& parent);
    ~MeshObjects();

    class Mesh;
    class Node;

    class Node final {
      public:
        Node(Node&&)=default;

        const Bounds&      bounds() const;
        const Material&    material() const;
        Tempest::Matrix4x4 position() const;
        const StaticMesh*  mesh() const;

        std::pair<uint32_t,uint32_t> meshSlice() const;

      private:
        Node(const Item* it):it(it){}
        Node(const CpuNode* cpu):cpu(cpu){}
        const Item* it=nullptr;
        const CpuNode* cpu=nullptr;

      friend class Mesh;
      };

    class Mesh final {
      public:
        Mesh()=default;
        Mesh(MeshObjects& owner, const StaticMesh& mesh, int32_t version, bool staticDraw);
        Mesh(MeshObjects& owner, const StaticMesh& mesh, int32_t texVar, int32_t teethTex, int32_t bodyColor);
        Mesh(MeshObjects& owner, const ProtoMesh&  mesh, int32_t texVar, int32_t teethTex, int32_t bodyColor, bool staticDraw,
             const Tempest::Matrix4x4* placement = nullptr);
        Mesh(Mesh&& other);
        ~Mesh();
        Mesh& operator = (Mesh&& other);

        void   setObjMatrix(const Tempest::Matrix4x4& mt);
        void   setTexturePosition(const Tempest::Vec3& position);
        void   setTextureCategory(ResourceTypes::TextureCategory category);
        // As VisualObjects::Item::setTextureOwner for every part: returns how far the mesh may move from `position`
        // before a call can change any part's demand. Within that, a call is one comparison without a lock.
        float  setTextureOwner(const Tempest::Vec3& position, bool spatial);
        void   setSkeleton (const Skeleton* sk);
        void   setPose     (const Tempest::Matrix4x4& obj, const Pose& p);
        void   setPose     (const Tempest::Matrix4x4& obj, const Tempest::Matrix4x4* bones,
                            const Tempest::Matrix4x4* animBones = nullptr);
        void   setAsGhost  (bool g);
        void   setFatness  (float f);
        void   setWind     (asset::AnimationType m, float intensity);
        void   setRootSlope(uint32_t packedSlope);
        void   setVisible  (bool visible);
        bool   setStaticActive(bool active) {
          return VisualObjects::setStaticActive({subData(),subCount},active);
          }
        void   setHeadPartVisible(const GltfHeadMesh& head, std::string_view partName, bool visible);
        void   setDeformation(const std::vector<Tempest::Vec4>& vertices);
        // as setDeformation, each part takes only the packed vertices it draws (a head of several materials);
        // only the vertices [changedFirst, changedEnd) differ from the deformation set last
        void   setPartDeformation(const std::vector<Tempest::Vec4>& vertices, uint32_t changedFirst = 0,
                                  uint32_t changedEnd = uint32_t(-1));
        void   setWrinkles(const Tempest::Vec4& weights);
        void   setBodyWet (uint16_t wet);
        // freeOnly: not in place of another anim of the head (a blink gives way to the faces)
        void   startMMAnim (std::string_view anim, float intensity, uint64_t timeUntil, bool freeOnly = false);
        void   setMMShape  (std::string_view anim, uint32_t frame0, uint32_t frame1, float alpha, float intensity);
        float  morphWeight (std::string_view anim) const;
        VisualObjects::MorphSample morphSample(std::string_view anim, uint64_t tick) const;

        bool   isEmpty()    const { return nodesCount()==0; }
        size_t nodesCount() const { return subCount+(cpuSub ? cpuSub->size() : 0); }
        Node   node(size_t i) const { return cpuOnly ? Node(&(*cpuSub)[i]) : Node(&subData()[i]); }

        const Bounds& bounds() const { return cachedBounds; }
        const ProtoMesh* protoMesh() const { return proto; }

        const PfxEmitterMesh* toMeshEmitter() const;

      private:
        void implSetObjMatrix(const Tempest::Matrix4x4& mt, const Tempest::Matrix4x4* tr);
        void updateBounds();
        Item*       subData() noexcept { return sub ? sub.get() : &inlineSub; }
        const Item* subData() const noexcept { return sub ? sub.get() : &inlineSub; }
        void        appendSub(Item&& it, size_t maxReserve);
        std::vector<CpuNode>& ensureCpuSub();

        Item                    inlineSub;
        std::unique_ptr<Item[]> sub;
        size_t                  subCount=0;

        std::unique_ptr<InstanceStorage::Id> anim;

        const ProtoMesh*        proto   =nullptr;
        const Skeleton*         skeleton=nullptr;
        const AttachBinder*     binder  =nullptr;

        bool                    cpuOnly = false;
        bool                    textureOwnerKnown = false, textureOwnerSpatial = false;
        Tempest::Vec3           textureOwnerAnchor;
        float                   textureOwnerReach = 0;
        Bounds                  cachedBounds;
        std::unique_ptr<std::vector<CpuNode>> cpuSub;
        friend bool TestBench::ragdollBodyDrawable(const Npc& npc);
        friend struct PoseMeshSboContract;
      };

  private:
    VisualObjects*                  parent = nullptr;

    Item                            implGet(const StaticMesh& mesh, const StaticMesh::SubMesh& smesh,
                                            int32_t texVar, int32_t teethTex, int32_t bodyColor,
                                            bool staticDraw);

    const Tempest::Texture2d*       solveTex(const Tempest::Texture2d* def, std::string_view format,
                                             int32_t v,int32_t c);
  };
