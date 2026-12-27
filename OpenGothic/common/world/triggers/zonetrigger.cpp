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
  if(!isEnabled() || !n.isPlayer() || n.inTransit() || fromNeighbour()!=world.inNeighbour())
    return;
  if(world.hasJoinedPass()) {
    const auto* from=WorldRegions::find(world.name());
    const auto* to=WorldRegions::find(levelName);
    if(from && to && from!=to) {
      const bool valley=to->world=="OLDWORLD.ZEN";
      if(name()==(valley ? "NW_2_OW_ORETRAIL" : "OW_2_NW_ORETRAIL") &&
         startVobName==(valley ? "START_OW_ORETRAIL" : "START_NW_ORETRAIL_OW"))
        return;
      if(world.hasJoinedMine() &&
         name()==(valley ? "NW_2_OW_ABANDONEDMINE" : "OW_2_NW_ABANDONEDMINE") &&
         startVobName==(valley ? "START_OW_ABANDONEDMINE" : "START_NW_ABANDONEDMINE_OW"))
        return;
      }
    }
  world.triggerChangeWorld(levelName, startVobName);
  }
