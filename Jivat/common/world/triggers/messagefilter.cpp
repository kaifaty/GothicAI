#include "messagefilter.h"

#include "world/world.h"

MessageFilter::MessageFilter(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& filt, Flags flags)
  :AbstractTrigger(parent,world,filt,flags) {
  target = filt.action->target;
  onUntriggerA = filt.action->deactivate;
  onTriggerA = filt.action->activate;
  }

void MessageFilter::onTrigger(const TriggerEvent&) {
  exec(onTriggerA);
  }

void MessageFilter::onUntrigger(const TriggerEvent&) {
  exec(onUntriggerA);
  }

void MessageFilter::exec(asset::MessageFilterAction eval) {
  switch(eval) {
    case asset::MessageFilterAction::NONE:
      break;
    case asset::MessageFilterAction::TRIGGER: {
      TriggerEvent e(target,vobName,TriggerEvent::T_Trigger);
      world.execTriggerEvent(e);
      break;
      }
    case asset::MessageFilterAction::UNTRIGGER: {
      TriggerEvent e(target,vobName,TriggerEvent::T_Untrigger);
      world.execTriggerEvent(e);
      break;
      }
    case asset::MessageFilterAction::ENABLE: {
      TriggerEvent e(target,vobName,TriggerEvent::T_Enable);
      world.execTriggerEvent(e);
      break;
      }
    case asset::MessageFilterAction::DISABLE:{
      TriggerEvent e(target,vobName,TriggerEvent::T_Disable);
      world.execTriggerEvent(e);
      break;
      }
    case asset::MessageFilterAction::TOGGLE:{
      TriggerEvent e(target,vobName,TriggerEvent::T_ToggleEnable);
      world.execTriggerEvent(e);
      break;
      }
    }
  }
