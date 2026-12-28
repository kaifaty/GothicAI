#include "codemaster.h"

#include <Tempest/Log>

#include "world/world.h"
#include "game/serialize.h"

CodeMaster::CodeMaster(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& cm, Flags flags)
  :AbstractTrigger(parent,world,cm,flags) {
  logic->receiver.keys.resize(cm.action->inputs.size());
  target              = cm.action->target;
  slaves              = cm.action->inputs;
  ordered             = cm.action->ordered;
  firstFalseIsFailure = cm.action->failFirst;
  failureTarget       = cm.action->failure;
  untriggeredCancels  = cm.action->cancel;
  if(untriggeredCancels)
    Tempest::Log::d("zCCodeMaster::untriggeredCancels is not implemented. PlacedObject: \"", vobName, "\"");
  }

void CodeMaster::onTrigger(const TriggerEvent &evt) {
  size_t i = 0;
  for(i=0;i<logic->receiver.keys.size();++i)
    if(slaves[i]==evt.emitter)
      break;
  if(i==logic->receiver.keys.size())
    return;

  if(!ordered || logic->receiver.count==i)
    logic->receiver.keys[i] = true;
  else if(firstFalseIsFailure) {
    onFailure();
    return;
    }
  ++logic->receiver.count;
  if(logic->receiver.count<logic->receiver.keys.size())
    return;

  if(std::find(logic->receiver.keys.begin(),logic->receiver.keys.end(),false)==logic->receiver.keys.end())
    onSuccess();
  else if(ordered)
    onFailure();
  }

void CodeMaster::load(Serialize& fin) {
  AbstractTrigger::load(fin);
  if(logic->receiver.keys.size()!=slaves.size()) throw std::runtime_error("invalid code master keys");
  }

void CodeMaster::onFailure() {
  zeroState();
  if(!failureTarget.empty()) {
    TriggerEvent e(failureTarget,vobName,TriggerEvent::T_Trigger);
    world.triggerEvent(e);
    }
  }

void CodeMaster::onSuccess() {
  zeroState();
  if(!target.empty()) {
    TriggerEvent e(target,vobName,TriggerEvent::T_Trigger);
    world.triggerEvent(e);
    }
  }

void CodeMaster::zeroState() {
  for(size_t i=0;i<logic->receiver.keys.size();++i)
    logic->receiver.keys[i] = false;
  logic->receiver.count = 0;
  }
