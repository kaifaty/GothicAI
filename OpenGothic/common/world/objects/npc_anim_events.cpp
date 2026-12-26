#include "npc.h"
#include "npc_melee_shadow.h"

#include "game/archery.h"
#include "settings.h"
#include "world/benchhooks.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/world.h"

#include <algorithm>
#include <cstdio>

void Npc::tickTimedEvt(Animation::EvCount& ev) {
  if(ev.timed.empty())
    return;

  std::sort(ev.timed.begin(),ev.timed.end(),[](const Animation::EvTimed& a,const Animation::EvTimed& b){
    return a.time<b.time;
    });

  // https://auronen.cokoliv.eu/gmc/zengin/anims/events/
  for(auto& i:ev.timed) {
    switch(i.def) {
      case asset::MdsEventType::ITEM_CREATE: {
        if(auto it = invent.addItem(i.item,1,world())) {
          invent.putToSlot(*this,it->clsId(),i.slot[0]);
          }
        break;
        }
      case asset::MdsEventType::ITEM_INSERT: {
        invent.putCurrentToSlot(*this,i.slot[0]);
        break;
        }
      case asset::MdsEventType::ITEM_REMOVE:
      case asset::MdsEventType::ITEM_DESTROY: {
        if(i.def==asset::MdsEventType::ITEM_DESTROY && hasPendingItemUse()) {
          finishItemUseEffect("destroy");
          break;
          }
        invent.clearSlot(*this, "", i.def != asset::MdsEventType::ITEM_REMOVE);
        break;
        }
      case asset::MdsEventType::ITEM_PLACE: {
        if(currentInteract!=nullptr)
          Inventory::moveItem(*this, invent, *currentInteract);
        break;
        }
      case asset::MdsEventType::ITEM_EXCHANGE: {
        if(!invent.clearSlot(*this,i.slot[0],true)) {
          // fallback for cooking animations
          invent.putCurrentToSlot(*this,i.slot[0]);
          invent.clearSlot(*this,"",true);
          }
        if(auto it = invent.addItem(i.item,1,world())) {
          invent.putToSlot(*this,it->clsId(),i.slot[0]);
          }
        break;
        }
      case asset::MdsEventType::SET_FIGHT_MODE:
        break;
      case asset::MdsEventType::MUNITION_PLACE: {
        auto active=invent.activeWeapon();
        if(active!=nullptr) {
          const int32_t munition = active->handle().munition;
          invent.putAmmunition(*this,uint32_t(munition),i.slot[0]);
          // the reload from the quiver took it out of there: one less shows till the shot takes it from the
          // inventory
          if(visual.pose().isOwnReload() && visual.hasAmmoShown())
            setQuiverTaken(1);
          }
        break;
        }
      case asset::MdsEventType::MUNITION_REMOVE: {
        invent.putAmmunition(*this,0,"");
        break;
        }
      case asset::MdsEventType::TORCH_DRAW:
        setTorch(true);
        break;
      case asset::MdsEventType::TORCH_INVENTORY:
        processDefInvTorch();
        break;
      case asset::MdsEventType::TORCH_DROP:
        dropTorch();
        break;
      case asset::MdsEventType::SOUND_DRAW:
        break;
      case asset::MdsEventType::SOUND_UNDRAW:
        break;
      case asset::MdsEventType::MESH_SWAP:
        break;
      case asset::MdsEventType::HIT_LIMB:
        break;
      case asset::MdsEventType::HIT_DIRECTION:
        break;
      case asset::MdsEventType::DAMAGE_MULTIPLIER:
        break;
      case asset::MdsEventType::PARRY_FRAME:
        break;
      case asset::MdsEventType::OPTIMAL_FRAME:
        break;
      case asset::MdsEventType::HIT_END:
        break;
      case asset::MdsEventType::COMBO_WINDOW:
        break;
      case asset::MdsEventType::UNKNOWN:
        break;
      }
    }
  }

void Npc::tickAnimationTags() {
  const auto ws = weaponState();
  if((meleeShadow && (meleeShadow->window || meleeShadow->detached)) || isMeleeDownStrikeActive() ||
     (!meleeShadowSuspended && isHuman() && !isDown() && !isLiveRagdollFall() &&
      (ws==WeaponState::Fist || ws==WeaponState::W1H || ws==WeaponState::W2H) &&
      visual.pose().isAttackAnim() &&
      (Settings::physicsFlags().meleeBladeShadow || Settings::physicsFlags().meleePhysicsHits)))
    syncMeleeShadowSwing();
  if(hasPendingItemUse() && !hasItemUseAnimation())
    interruptItemUse("animation interrupted");
  const bool poseHasEvents = (isPlayer() || NpcLogicAudit::enabled())
      ? visual.pose().hasAnimEvents()
      : visual.pose().hasNonGroundAnimEvents();
  if(!poseHasEvents) {
    lastEventTime = owner.tickCount();
    if(visual.pose().hasAnimTransitions())
      visual.processLayers(owner);
    if(!visual.npcEffectUnchanged(hnpc->effect,bool(hnpc->flags & NpcFlag::GHOST)))
      visual.setNpcEffect(owner,*this,hnpc->effect,hnpc->flags);
    if(hasPendingItemUse() && !hasItemUseAnimation())
      finishItemUseEffect("animation end");
    return;
    }
  Animation::EvCount ev;
  const bool hasEvents = visual.processEvents(owner,lastEventTime,ev,&logicalBody);
  if(visual.pose().hasAnimTransitions())
    visual.processLayers(owner);
  if(!visual.npcEffectUnchanged(hnpc->effect,bool(hnpc->flags & NpcFlag::GHOST)))
    visual.setNpcEffect(owner,*this,hnpc->effect,hnpc->flags);
  if(hasPendingItemUse() && !hasItemUseAnimation()) {
    tickTimedEvt(ev);
    ev.timed.clear();
    if(hasPendingItemUse())
      finishItemUseEffect("animation end");
    }
  if(!hasEvents)
    return;

  if(isPlayer() && Bench::isActive()) {
    // what the hero's animations do, for the test bench (the reload at another tempo: each event once)
    const char* reloadAnim = weaponState()==WeaponState::CBow ? Archery::CBowReload : Archery::BowReload;
    char        buf[256];
    for(auto& i:ev.timed) {
      std::snprintf(buf,sizeof(buf),"anim event %d %.*s %.*s %.*s (reload %.2f)",int(i.def),int(i.item.size()),i.item.data(),
                    int(i.slot[0].size()),i.slot[0].data(),int(i.slot[1].size()),i.slot[1].data(),double(animProgress(reloadAnim)));
      Bench::note(buf);
      }
    for(auto& i:ev.morph) {
      std::snprintf(buf,sizeof(buf),"anim morph %.*s %.*s (reload %.2f)",int(i.anim.size()),i.anim.data(),int(i.node.size()),i.node.data(),
                    double(animProgress(reloadAnim)));
      Bench::note(buf);
      }
    }
  for(auto& i:ev.morph)
    visual.startMMAnim(*this,i.anim,i.node);
  if(ev.groundSounds>0 && isPlayer() && bodyStateMasked()!=BodyState::BS_SNEAK)
    world().sendImmediatePerc(*this,*this,*this,PERC_ASSESSQUIETSOUND);
  if(ev.def_opt_frame>0)
    commitDamage();
  implSetFightMode(ev);
  tickTimedEvt(ev);
  }
