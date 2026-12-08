#pragma once

#include "world/objects/pfxemitter.h"
#include "world/objects/vobbundle.h"
#include "physics/physicmesh.h"
#include "graphics/mdlvisual.h"
#include "graphics/streamedvisual.h"

class Npc;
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
    void setVisual(const asset::VirtualObject& visual, World& world, bool staticDraw, bool enablePhysics = true);
    void setObjMatrix(const Tempest::Matrix4x4& obj);
    // MeshObjects::Mesh::setTextureOwner of its view: how far it may move before a call can change its demand
    float setTextureOwner(const Tempest::Vec3& position, bool spatial);
    // Preload the cached cut surfaces and their draw instances before impacts.
    void setupFracture(World& world, DynamicWorld::Item& body);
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
    const Tempest::Matrix4x4& bone(size_t i) const;
    std::string animNames() const;

  private:
    enum Type : uint8_t {
      M_None = 0,
      M_Mdl,
      M_Mesh,
      M_Pfx,
      M_Bundle,
      };

    struct Mdl {
      PhysicMesh                 physic;
      std::unique_ptr<MdlVisual> view;
      const ProtoMesh*           proto = nullptr;
      bool staticBody = false;
      bool published = false;
      };

    struct Mesh {
      PhysicMesh                physic;
      MeshObjects::Mesh         view;
      const ProtoMesh*          proto = nullptr;
      std::unique_ptr<ItemView> item;  // worldItem: the item's view in place of view
      asset::AnimationType      windMode = asset::AnimationType::NONE;
      float windStrength = 0;
      bool published = false;
      bool worldItem = false;
      };

    union {
      Mdl                         mdl;
      Mesh                        mesh;
      std::unique_ptr<PfxEmitter> pfx;
      VobBundle                   bundle;
      };
    Type type = M_None;

    struct FractureView;
    std::shared_ptr<FractureView> fracture;
    std::unique_ptr<ClothVisual> cloth;
    Tempest::Matrix4x4 renderMatrix = Tempest::Matrix4x4::mkIdentity();

    void cleanup();
    void setType(Type t);
    void createView() override;
    void releaseView() override;
    bool isViewPublished() const override;
    bool isViewMissing() const override;
    size_t viewNodesCount() const override;
    friend struct MeshGltfTest;
    friend struct NpcDefinitionContract;
  };

