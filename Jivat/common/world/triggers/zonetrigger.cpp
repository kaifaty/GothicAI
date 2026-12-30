#include "zonetrigger.h"

#include "asset/worldtypes.h"

#include "world/objects/npc.h"
#include "world/world.h"
#include "worldbase.h"

ZoneTrigger::ZoneTrigger(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& trig, Flags flags)
  :AbstractTrigger(parent,world,trig,flags){
  const auto& spec=*logic->signal;
  levelName=spec.destination;
  startVobName=spec.entrance;
  }

void ZoneTrigger::onIntersect(Npc &n) {
  if(!isEnabled() || !n.isPlayer() || n.inTransit() || fromNeighbour()!=world.inNeighbour() || fromAddon()!=world.inAddon())
    return;
  if(world.hasJoinedPass() && !fromNeighbour() &&
     world.regionLayout()->replacesPortal(levelName,name(),startVobName,world.hasJoinedMine()))
    return;
  world.triggerChangeWorld(levelName, startVobName);
  }
