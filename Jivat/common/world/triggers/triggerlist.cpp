#include "triggerlist.h"
#include "game/gamerules.h"

#include <Tempest/Log>

#include "world/world.h"
#include "game/serialize.h"

using namespace Tempest;

TriggerList::TriggerList(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& list, Flags flags)
  :AbstractTrigger(parent,world,list,flags) {
  targets = list.action->targets;
  listProcess = list.action->mode;
  }

void TriggerList::onTrigger(const TriggerEvent&) {
  if(targets.empty())
    return;

  switch(listProcess) {
    case asset::TriggerBatchMode::ALL: {
      uint64_t offset = 0;
      for(auto& i:targets) {
        offset += uint64_t(i.delay*1000);
        uint64_t time = world.tickCount()+offset;
        TriggerEvent ex(i.name,vobName,time,TriggerEvent::T_Trigger);
        world.execTriggerEvent(ex);
        }
      break;
      }
    case asset::TriggerBatchMode::NEXT: {
      auto& i = targets[logic->receiver.next];
      logic->receiver.next = (logic->receiver.next+1)%uint32_t(targets.size());

      uint64_t time = world.tickCount()+uint64_t(i.delay*1000);
      TriggerEvent ex(i.name,vobName,time,TriggerEvent::T_Trigger);
      world.execTriggerEvent(ex);
      break;
      }
    case asset::TriggerBatchMode::RANDOM: {
      auto& i = targets[world.rules().rand(uint32_t(targets.size()))];

      uint64_t time = world.tickCount()+uint64_t(i.delay*1000);
      TriggerEvent ex(i.name,vobName,time,TriggerEvent::T_Trigger);
      world.execTriggerEvent(ex);
      break;
      }
    }
  }

void TriggerList::load(Serialize& fin) {
  AbstractTrigger::load(fin);
  if(logic->receiver.next>=std::max<size_t>(1,targets.size())) throw std::runtime_error("invalid trigger list cursor");
  }
