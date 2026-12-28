#include "trigger.h"

#include <Tempest/Log>

#include "world/world.h"

using namespace Tempest;

Trigger::Trigger(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& d, Flags flags)
  :AbstractTrigger(parent,world,d,flags) {
  }

void Trigger::onTrigger(const TriggerEvent&) {
  TriggerEvent e(target,vobName,TriggerEvent::T_Trigger);
  world.triggerEvent(e);
  }
