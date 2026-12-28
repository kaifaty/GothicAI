#pragma once

#include "componentqueue.h"
#include "graphics/lightgroup.h"
#include "pfxemitter.h"
#include "physics/physicmesh.h"
#include "sound.h"

#include <Tempest/Matrix4x4>
#include <optional>
#include <memory>
#include <string_view>
#include <vector>

class World;
namespace WorldData { struct AttachmentGroup; }

// The owning item or hearth keeps this instance at a stable address. Only
// immutable attachment definitions are shared between instances.
class AttachmentGroup final {
  public:
    AttachmentGroup(World& world, std::string_view name, bool staticDraw);
    ~AttachmentGroup();
    AttachmentGroup(const AttachmentGroup&)=delete;
    AttachmentGroup& operator=(const AttachmentGroup&)=delete;

    void setObjMatrix(const Tempest::Matrix4x4& socket);
    void tick();

  private:
    friend struct WorldDataContract;
    enum Part { Model, Light, Particles, Voice, Count };
    struct Request {
      WorldEntities::ComponentQueue::Ticket ticket=0;
      WorldEntities::ComponentQueue::Reason reason=WorldEntities::ComponentQueue::Reason::View;
      bool wanted=false;
      };
    void apply(size_t index,Part part,bool wanted);
    struct Node {
      Request requests[Count]{};
      Tempest::Matrix4x4 local, transform;
      std::optional<MeshObjects::Mesh> model;
      std::optional<PhysicMesh> collision;
      std::optional<LightGroup::Light> light;
      std::optional<PfxEmitter> particles;
      Sound voice;
      bool hasFire=false;
      Tempest::Vec3 position() const { return {transform[3][0],transform[3][1],transform[3][2]}; }
      void move();
      };
    World& world;
    std::shared_ptr<const WorldData::AttachmentGroup> definition;
    std::vector<Node> nodes;
    bool staticDraw;
    bool placed=false;
  };
