#include "triggerworldstart.h"

#include "asset/worldtypes.h"

#include "world/world.h"

TriggerWorldStart::TriggerWorldStart(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& trg, Flags flags)
  :AbstractTrigger(parent,world,trg,flags){
  fireOnlyFirstTime = trg.action->once;
  target = trg.action->target;
  }

void TriggerWorldStart::onTrigger(const TriggerEvent &ev) {
  if(fireOnlyFirstTime && ev.type!=TriggerEvent::T_StartupFirstTime)
    return;

  TriggerEvent e(target,vobName,TriggerEvent::T_Trigger);
  world.execTriggerEvent(e);
  }
