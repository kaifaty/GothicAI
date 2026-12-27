#include "touchdamage.h"

#include "world/objects/npc.h"
#include "world/world.h"
#include "game/rpgvocabulary.h"
#include "game/serialize.h"

TouchDamage::TouchDamage(const Placement& placement, const WorldEntities::Damage& dmg)
  :SignalReceiver(placement) {
  barrier        = dmg.barrier;
  blunt          = dmg.blunt;
  edge           = dmg.edge;
  fire           = dmg.fire;
  fly            = dmg.fly;
  magic          = dmg.magic;
  point          = dmg.point;
  fall           = dmg.fall;
  damage         = dmg.amount;
  repeatDelaySec = dmg.repeat;
  }

void TouchDamage::onTrigger(const TriggerEvent&/*evt*/) {
  }

void TouchDamage::onIntersect(Npc& n) {
  if(n.inTransit())
    return;
  SignalReceiver::onIntersect(n);
  enableTicks();
  }

void TouchDamage::tick(uint64_t dt) {
  SignalReceiver::tick(dt);

  if(owner.tickCount()<=logic->receiver.repeatTimeout)
    return;

  for(auto npc:intersections()) {
    bool mask[PROT_MAX] = {};
    mask[PROT_BARRIER] = barrier;
    mask[PROT_BLUNT]   = blunt;
    mask[PROT_EDGE]    = edge;
    mask[PROT_FIRE]    = fire;
    mask[PROT_FLY]     = fly;
    mask[PROT_MAGIC]   = magic;
    mask[PROT_POINT]   = point;
    mask[PROT_FALL]    = fall;

    for(size_t i=0; i<PROT_MAX; ++i) {
      if(!mask[i])
        continue;
      takeDamage(*npc,int32_t(damage),npc->protection(Protection(i)));
      }
    }

  logic->receiver.repeatTimeout = owner.tickCount() + uint64_t(repeatDelaySec*1000);

  if(intersections().empty())
    disableTicks();
  }

void TouchDamage::takeDamage(Npc& npc, int32_t val, int32_t prot) {
  if(prot<0) // Filter immune
    return;
  npc.changeAttribute(ATR_HITPOINTS,-std::max(val-prot,0),false);
  }
