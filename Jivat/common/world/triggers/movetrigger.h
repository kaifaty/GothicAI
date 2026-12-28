#pragma once

#include "sceneinstance.h"

#include "asset/worldtypes.h"

#include "graphics/meshobjects.h"
#include "physics/physicmesh.h"
#include "abstracttrigger.h"

class MoveTrigger : public AbstractTrigger {
  public:
    MoveTrigger(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& data, Flags flags);

    void load(Serialize &fin) override;

    void onTrigger(const TriggerEvent& evt) override;
    void onUntrigger(const TriggerEvent& evt) override;
    void onGotoMsg(const TriggerEvent& evt) override;

    void tick(uint64_t dt) override;

    std::string_view visualNameView() const { return visualName; }
    size_t keyFrameCount() const { return logic->motion->frames.size(); }
    Tempest::Vec3 keyFramePosition(size_t index) const {
      const auto& p = logic->motion->frames.at(index).position;
      return {p.x,p.y,p.z};
      }

    void updateView();

  private:
    void moveEvent() override;
    void command(const TriggerEvent& event);
    void emitSound(std::string_view snd,bool freeSlot=true) const;
    void invalidateView();

    MeshObjects::Mesh view;
    PhysicMesh physic;
    std::string sfxOpenStart, sfxOpenEnd, sfxCloseStart, sfxCloseEnd, sfxMoving;
    std::string visualName;
    bool visible=false;
  };
