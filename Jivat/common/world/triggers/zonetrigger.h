#pragma once

#include "sceneinstance.h"

#include "abstracttrigger.h"

class ZoneTrigger : public AbstractTrigger {
  public:
    ZoneTrigger(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags);

    void onIntersect(Npc& n) override;

  private:
    std::string levelName;
    std::string startVobName;
  };
