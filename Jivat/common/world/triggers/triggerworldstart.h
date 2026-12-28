#pragma once

#include "sceneinstance.h"

#include "abstracttrigger.h"

class World;

class TriggerWorldStart : public AbstractTrigger {
  public:
    TriggerWorldStart(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags);

    void onTrigger(const TriggerEvent& evt) override;

  private:
    bool fireOnlyFirstTime;
  };
