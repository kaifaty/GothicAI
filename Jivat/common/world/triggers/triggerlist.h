#pragma once

#include "sceneinstance.h"

#include "asset/worldtypes.h"

#include "abstracttrigger.h"

class World;

class TriggerList : public AbstractTrigger {
  public:
    TriggerList(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& data, Flags flags);

    void onTrigger(const TriggerEvent& evt) override;

  private:
    void load(Serialize &fin) override;

    enum ProcessMode : uint8_t {
      LP_ALL  = 0,
      LP_NEXT = 1,
      LP_RAND = 2
      };
    std::vector<WorldEntities::SignalTarget> targets;
    asset::TriggerBatchMode                  listProcess;
  };
