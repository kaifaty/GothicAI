#pragma once

#include "world/objects/placedobject.h"
#include "worldentities.h"
#include "graphics/lightgroup.h"
#include "world/objects/pfxemitter.h"

#include <map>
#include <deque>
#include <unordered_map>

class SignalReceiver;

// Registration follows source order. Only live visuals and signal handlers
// need a transform binding after the authored hierarchy has been consumed.
class SceneComponents final {
  public:
    explicit SceneComponents(World& world);
    ~SceneComponents();
    void addPackagePlacements();
    bool contains(const WorldEntities::Key& key) const { return objects.contains(key); }
    void add(const WorldEntities::Placement& placement);
    void install(std::span<const std::shared_ptr<WorldEntities::SceneEntry>> rows, PlacedObject::Flags flags,
                 std::vector<std::unique_ptr<PlacedObject>>& objects);
    void move(const PlacedObject& parent, bool physics=false);
    void snapshot(const PlacedObject& parent,std::vector<PlacedObject::AttachmentSnapshot>& out) const;
    void save(Serialize& fout) const;
    void load(Serialize& fin);

  private:
    friend struct WorldDataContract;
    struct Effect {
      WorldEntities::Key key;
      uint32_t id=UINT32_MAX, parent=UINT32_MAX;
      Tempest::Matrix4x4 local, transform;
      Tempest::Vec3 offset={};
      std::string visual;
      bool hidden=false;
      std::variant<std::monostate,LightGroup::Light,std::unique_ptr<PfxEmitter>,SignalReceiver*> handle;

      void update(const Tempest::Matrix4x4& transform);
      };
    struct Handler {
      WorldEntities::Key key;
      std::unique_ptr<SignalReceiver> receiver;
      };
    World& world;
    struct Object;
    std::map<WorldEntities::Key,std::unique_ptr<Object>> objects;
    std::vector<Handler> handlers;
    std::deque<Effect> effects;
    std::unordered_map<uint32_t,std::vector<Effect*>> bindings;
    std::unordered_map<const PlacedObject*,std::vector<PlacedObject*>> followers;
    void updateEffects(const PlacedObject& owner);
    void snapshotEffects(const PlacedObject& owner,std::vector<PlacedObject::AttachmentSnapshot>& out) const;
    void place(const WorldEntities::Component& component,const Tempest::Matrix4x4& transform,
               const asset::Aabb& bounds,const WorldEntities::Key& key,const WorldEntities::SceneEntry* parent,PlacedObject::Flags flags,
               const WorldEntities::SceneEntry* source,const WorldEntities::SceneEntry* sourceParent,bool fire=false);
  };
