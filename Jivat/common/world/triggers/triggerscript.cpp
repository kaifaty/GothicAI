#include "triggerscript.h"
#include "game/gamerules.h"

#include "asset/worldtypes.h"
#include <Tempest/Log>

#include "world/world.h"

TriggerScript::TriggerScript(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& data, Flags flags)
  :AbstractTrigger(parent,world,data,flags) {
  function = data.action->function;
  }

void TriggerScript::onTrigger(const TriggerEvent &) {
  try {
    world.rules().invokeWorldTrigger(function);
    }
  catch(const std::exception& e){
    Tempest::Log::e("exception in trigger-script: ",e.what());
    }
  }
