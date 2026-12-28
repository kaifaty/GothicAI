#pragma once

#include "sceneinstance.h"

#include "abstracttrigger.h"

class World;

class TriggerScript : public AbstractTrigger {
  public:
    TriggerScript(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags);

    void onTrigger(const TriggerEvent& evt) override;

  private:
    std::string function;
  };
