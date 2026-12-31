#pragma once

#include "asset/worldtypes.h"
#include <string>

#include "world/objects/placedobject.h"
#include "world/mechanism.h"
#include "world/collisionzone.h"
#include "physics/dynamicworldtypes.h"

class Npc;
class World;

class SignalReceiver {
  public:
    struct Placement {
      World& world;
      WorldEntities::Mechanism* logic;
      const asset::Aabb& bounds;
      Tempest::Vec3 position;
      std::string_view name;
      bool neighbour=false;
      bool addon=false;
      };
    explicit SignalReceiver(const Placement& placement,bool camera=false);
    virtual ~SignalReceiver() = default;
    virtual void move(const Tempest::Matrix4x4& transform);

    std::string_view             name() const;
    bool                         isEnabled() const;
    bool                         hasDelayedEvents() const;

    void                         processDelayedEvents();
    void                         processEvent(const TriggerEvent& evt);
    virtual void                 onIntersect(Npc& n);
    virtual void                 tick(uint64_t dt);

    virtual void                 save(Serialize& fout) const;
    virtual void                 load(Serialize &fin);

  protected:
    SignalReceiver(World& world,WorldEntities::Mechanism* state,bool mover,bool camera);
    void bind(const Placement& placement);

    struct Cb : DynamicWorldTypes::BBoxCallback {
      Cb(SignalReceiver* tg):tg(tg) {}
      void onCollide(DynamicWorldTypes::BulletBody &other) override;
      SignalReceiver* tg;
      };

    virtual void                 onTrigger(const TriggerEvent& evt);
    virtual void                 onUntrigger(const TriggerEvent& evt);
    virtual void                 onGotoMsg(const TriggerEvent& evt);

    bool                         hasTicksEnabled() const;
    void                         enableTicks();
    void                         disableTicks();
    const std::vector<Npc*>&     intersections() const;

    void                         implProcessEvent(const TriggerEvent& evt);

  private:
    friend class WorldObjects;
    bool isMover() const { return mover; }
    bool                         mover, ignoreActors;
    bool                         neighbour=false, addon=false;
    uint32_t                     registration=UINT32_MAX;
    Cb                           callback;
    DynamicWorldTypes::BBoxBody       box;
    CollisionZone                boxNpc;
    Tempest::Vec3                bboxSize, bboxOrigin;

    std::unique_ptr<WorldEntities::Mechanism> localLogic;

  protected:
    bool                         script=false;
    World&                      owner;
    WorldEntities::Mechanism*    logic = nullptr;
    std::string                  vobName;
    std::string                  target;
  };

class AbstractTrigger : public PlacedObject, public SignalReceiver {
  public:
    AbstractTrigger(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags);
    void save(Serialize& fout) const override;
    void load(Serialize& fin) override;

  protected:
    void moveEvent() override;
  };
