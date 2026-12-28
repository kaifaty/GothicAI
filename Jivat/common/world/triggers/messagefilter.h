#pragma once

#include "sceneinstance.h"

#include "abstracttrigger.h"

class MessageFilter : public AbstractTrigger {
  public:
    MessageFilter(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags);

  private:
    void onTrigger(const TriggerEvent& evt) override;
    void onUntrigger(const TriggerEvent& evt) override;

    void exec(asset::MessageFilterAction type);

    asset::MessageFilterAction onUntriggerA;
    asset::MessageFilterAction onTriggerA;
  };
