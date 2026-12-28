#pragma once

#include "sceneinstance.h"

#include "world/objects/pfxemitter.h"
#include "physics/physicmesh.h"
#include "graphics/mdlvisual.h"
#include "graphics/streamedvisual.h"

class Npc;
class AttachmentGroup;
namespace WorldEntities { class ComponentStream; struct Model; struct Key; }
class World;
class ClothVisual;
class WorldView;
struct ItemRecord;

class ObjVisual : public StreamedVisual {
  public:
    size_t probePhysicsBytes() const override;

    ObjVisual();
    ObjVisual(ObjVisual&& other);
    ObjVisual& operator = (ObjVisual&& other);
    ~ObjVisual() override;

    void save(Serialize& fout, const Interactive& mob) const;
    void load(Serialize& fin,  Interactive &mob);

    // an item held (the burning torch in a hand): a bundle, else its view (graphics/itemview), its mesh with its effect
    void setVisual(const ItemRecord& item, World& world, bool staticDraw);
    // an item lying in the world: its view (graphics/itemview), its mesh with its effect, streamed with its chunk
    void setWorldItem(const ItemRecord& item, World& world, const Tempest::Matrix4x4& matrix);
    void setVisual(const WorldEntities::SceneEntry& visual, World& world, bool staticDraw, bool enablePhysics = true,
                   std::string_view placement = {});
    void setComponent(WorldView& view, const WorldEntities::Key& key, const WorldEntities::Model& model,
                      const Tempest::Matrix4x4& transform, WorldEntities::ComponentStream* stream=nullptr);
    void setRootSlope(Tempest::Vec2 slope);
    void setObjMatrix(const Tempest::Matrix4x4& obj);
    void setRenderMatrix(const Tempest::Matrix4x4& obj);
    void setCollisionMatrix(const Tempest::Matrix4x4& obj);
    // MeshObjects::Mesh::setTextureOwner of its view: how far it may move before a call can change its demand
    float setTextureOwner(const Tempest::Vec3& position, bool spatial);
    // Preload the cached cut surfaces and their draw instances before impacts.
    void setupFracture(World& world, DynamicWorldTypes::Item& body);
    bool renderPosition(Tempest::Vec3& out) const;

    void setSlotItem(ItemView&& itm, std::string_view slot);

    void setInteractive(Interactive* it);

    const Animation::Sequence* startAnimAndGet(std::string_view name, uint64_t tickCount, bool force = false);
    bool hasAnim(std::string_view name) const;

    bool updateAnimation(Npc* npc, Interactive* mobsi, World& world, uint64_t dt, bool force);
    void stopLoopedEffects(); // MdlVisual::stopLoopedEffects
    void processLayers(World& world);
    // No skeletal animation but idle ones: the interactive state machine may park such an object.
    bool isAnimIdle() const;
    bool needsPoseUpdate() const;
    // Settled static idle visual (non-skeletal or 1-frame skeletal with no active effects/events).
    bool isStaticIdle() const;
    void syncPhysics();

    const ProtoMesh* protoMesh() const;
    bool             hasModel() const noexcept { return type==M_Mdl; }
    const Tempest::Matrix4x4& bone(size_t i) const;
    std::string animNames() const;

  private:
    enum Type : uint8_t {
      M_None = 0,
      M_Mdl,
      M_Mesh,
      M_Pfx,
      M_Group,
      };

    struct Mdl {
      PhysicMesh                 physic;
      std::unique_ptr<MdlVisual> view;
      const ProtoMesh*           proto = nullptr;
      bool staticBody = false;
      };

    struct Mesh {
      PhysicMesh                physic;
      MeshObjects::Mesh         view;
      const ProtoMesh*          proto = nullptr;
      std::unique_ptr<ItemView> item;  // worldItem: the item's view in place of view
      WorldEntities::ComponentStream* stream = nullptr;
      const WorldEntities::Model* component = nullptr; // stable StaticObjects registration
      };

    union {
      Mdl                         mdl;
      Mesh                        mesh;
      std::unique_ptr<PfxEmitter> pfx;
      std::unique_ptr<AttachmentGroup> group;
      };
    // Pack view state alongside the tag so streamed models don't grow every Item.
    Type type : 3 = M_None;
    asset::AnimationType windMode : 2 = asset::AnimationType::NONE;
    bool worldItem : 1 = false;
    bool published : 1 = false;
    bool retained  : 1 = false;
    // Two biased 12-bit gradients, zero when disabled. Keep the 336-byte LP64 layout.
    uint32_t rootSlope : 24 = 0;
    float windStrength = 0;

    struct FractureView;
    std::shared_ptr<FractureView> fracture;
    std::unique_ptr<ClothVisual> cloth;
    Tempest::Matrix4x4 renderMatrix = Tempest::Matrix4x4::mkIdentity();

    void cleanup();
    void setType(Type t);
    std::string_view coldModel() const override;
    bool createView(bool required) override;
    void releaseView(bool keepModel) override;
    bool isViewPublished() const override;
    bool isViewMissing() const override;
    size_t viewNodesCount() const override;
    friend struct MeshGltfTest;
    friend struct NpcDefinitionContract;
  };

