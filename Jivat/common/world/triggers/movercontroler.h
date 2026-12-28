#pragma once

#include "sceneinstance.h"

#include "abstracttrigger.h"

class MoverControler : public AbstractTrigger {
  public:
    MoverControler(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags);

  private:
    void onTrigger(const TriggerEvent& evt) override;
    void onUntrigger(const TriggerEvent& evt) override;

  public:
    asset::MoverMessageType message;
    uint32_t                 key;
  };


