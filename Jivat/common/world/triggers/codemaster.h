#pragma once

#include "sceneinstance.h"

#include "abstracttrigger.h"

class World;

class CodeMaster : public AbstractTrigger {
  public:
    CodeMaster(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& data, Flags flags);

    void onTrigger(const TriggerEvent& evt) override;

  private:
    void load(Serialize &fin) override;

    void onFailure();
    void onSuccess();
    void zeroState();

    std::vector<std::string> slaves;
    bool                     ordered             = false;
    bool                     firstFalseIsFailure = false;
    std::string              failureTarget;
    bool                     untriggeredCancels  = false;
  };

