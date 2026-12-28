#include "movercontroler.h"

#include "world/world.h"

MoverControler::MoverControler(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& ctrl, Flags flags)
  :AbstractTrigger(parent,world,ctrl,flags) {
  const auto& spec=*logic->signal;
  message=asset::MoverMessageType(spec.message);
  key=uint32_t(spec.key);
  }

void MoverControler::onUntrigger(const TriggerEvent&) {
  }

void MoverControler::onTrigger(const TriggerEvent&) {
  TriggerEvent ex(target,vobName,0,TriggerEvent::T_Move);
  ex.move.msg = message;
  ex.move.key = int(key);
  world.execTriggerEvent(ex);
  }
