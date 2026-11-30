#include "worldobjects.h"

#include "game/archery.h"
#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "game/gamerules.h"
#include "game/npckeys.h"
#include "game/serialize.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/societyprojection.h"
#include "world/world.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <random>
#include <stdexcept>

namespace {
bool enabled() {
  static const bool on=[] {
    const char* v=std::getenv("OPENGOTHIC_FAR_FIGHT");
    return v!=nullptr && std::string_view(v)=="1";
    }();
  return on;
  }

bool bow(WeaponState w) { return w==WeaponState::Bow || w==WeaponState::CBow; }

// Only single-projectile damage runes. Summons, fields, scrolls, investment and
// scripted effects still require the spell executor.
int runeCost(Npc& npc) {
  auto* rune=npc.activeWeapon();
  if(!rune || !rune->isRune() || !rune->isSpellShoot())
    return 0;
  auto& rules=npc.world().rules();
  const auto id=rune->spellId();
  if(id>=0 && id==rules.intSymbol("SPL_INSTANTFIREBALL",-1))
    return rules.intSymbol("SPL_COST_INSTANTFIREBALL",0);
  if(id>=0 && id==rules.intSymbol("SPL_ICEBOLT",-1))
    return rules.intSymbol("SPL_COST_ICEBOLT",0);
  return 0;
  }

uint64_t interval(Npc& npc) {
  const auto w=npc.weaponState();
  // One exchange includes the attack and recovery. Human melee uses the
  // measured starts per second (npcduel); beasts use their authored attack clip.
  if(w==WeaponState::W1H) return 2500;
  if(w==WeaponState::W2H) return 3000;
  if(w==WeaponState::Fist && !npc.isMonster()) return 2200;
  if(w==WeaponState::Mage) return 2000;
  const auto name=bow(w) ? Archery::reloadAnim(w==WeaponState::CBow) : "S_FISTATTACK";
  return uint64_t(std::max(500.f,npc.animTime(name)));
  }
}

bool WorldObjects::farFightOutside(const Npc& npc) const {
  constexpr auto radius=SocietyProjection::FarDistance;
  return (npc.position()-farFightHero).quadLength()>radius*radius &&
         !farFightView->nearCamera(npc) && !farFightView->visible(npc);
  }

bool WorldObjects::canFightFar(Npc& npc, Npc& other) const {
  if(!farFightOutside(npc) || npc.isPlayer() || npc.externalCtrl || npc.isDown() || npc.isImmortal() || !npc.isAttack() ||
     npc.currentInteract || npc.mvAlgo.state()!=MoveAlgo::Run || npc.spellFrozen() || npc.spellWhirling() ||
     npc.meleeKnockdown || npc.isMeleeStunned() || npc.hasMeleeWindow() || npc.isAttackAnim() ||
     npc.castLevel!=Npc::CS_NoCast || BodyController::owns(npc) || BodyObservations::watched(npc) ||
     NpcKeys::enabled(npc) || keepsFullSimulation(npc) || hasActiveProjectileFrom(npc))
    return false;
  auto w=npc.weaponState();
  const auto delta=npc.position()-other.position();
  if(bow(w) || w==WeaponState::Mage) {
    if(delta.quadLength()>1800.f*1800.f || !npc.canSeeNpc(other,true))
      return false;
    if(w==WeaponState::Mage) {
      const auto cost=runeCost(npc);
      return cost>0 && npc.attribute(ATR_MANA)>=cost;
      }
    const auto* item=npc.activeWeapon();
    return item && item->handle().munition>0 && npc.itemCount(size_t(item->handle().munition))>0;
    }
  if(w!=WeaponState::Fist && w!=WeaponState::W1H && w!=WeaponState::W2H)
    return false;
  const auto reach=npc.fghAlgo.prefferedAttackDistance(npc,other,owner.rules());
  return delta.quadLength()<=reach*reach && npc.canSeeNpc(other,true);
  }

void WorldObjects::holdFarFighter(Npc& npc,uint64_t due) {
  npc.wakeSociety();
  npc.syncDeferredAnimation();
  npc.suspendRagdoll();
  npc.physic.suspendBody();
  npc.farOpponent=npc.target();
  npc.farStrikeSlot=farStrikes.emplace(due,&npc);
  simTiers.farFighters=farStrikes.size();
  noteNpcCellChange(npc);
  updateSocietyDispatch(npc);
  }

bool WorldObjects::tryFarFight(Npc& npc) {
  auto* target=npc.target();
  if(target==&npc || target->target()!=&npc || target->farOpponent ||
     !canFightFar(npc,*target) || !canFightFar(*target,npc))
    return false;
  for(auto* third:npcCombat)
    if(third!=&npc && third!=target && !third->isDown() && (third->target()==&npc || third->target()==target))
      return false;
  const auto now=owner.tickCount();
  for(auto* actor:{&npc,target})
    actor->farFightRandom=1+owner.rules().rand(uint32_t(std::minstd_rand::max()-1),actor);
  holdFarFighter(npc,now+interval(npc)/2);
  holdFarFighter(*target,now+interval(*target)/2);
  return true;
  }

void WorldObjects::stopFarFight(Npc& npc) {
  for(auto* actor:{&npc,npc.farOpponent}) {
    if(actor==nullptr || !actor->farOpponent)
      continue;
    farStrikes.erase(actor->farStrikeSlot);
    actor->farOpponent=nullptr;
    actor->meleeShadowSuspended=false;
    actor->lastEventTime=owner.tickCount();
    actor->resumeBody();
    noteNpcCellChange(*actor);
    updateSocietyDispatch(*actor);
    }
  simTiers.farFighters=farStrikes.size();
  }

void WorldObjects::updateFarFightInterest() {
  AnimationLod::View view;
  const auto* hero=owner.player();
  if(!hero || !makeAnimationLodView(view)) {
    while(!farStrikes.empty())
      stopFarFight(*farStrikes.begin()->second);
    farFightView.reset();
    return;
    }
  if(farFightView && farFightView->sameView(view) && farFightHero==hero->position())
    return;
  farFightView=view;
  farFightHero=hero->position();
  // Removing a pair invalidates both queue entries.
  std::vector<Npc*> wake;
  for(const auto& [due,npc]:farStrikes)
    if(!farFightOutside(*npc))
      wake.push_back(npc);
  for(auto* npc:wake)
    if(npc->farOpponent) {
      auto* opponent=npc->farOpponent;
      stopFarFight(*npc);
      npc->updateAnimation(0,true);
      opponent->updateAnimation(0,true);
      }
  }

void WorldObjects::strikeFar(Npc& npc,uint64_t due) {
  auto* target=npc.target();
  if(target!=npc.farOpponent || target->target()!=&npc || target->farOpponent!=&npc || target->isDown() || npc.isDown()) {
    stopFarFight(npc);
    return;
    }
  const auto w=npc.weaponState();
  if(w!=WeaponState::Mage && !bow(w) && w!=WeaponState::Fist && w!=WeaponState::W1H && w!=WeaponState::W2H) {
    stopFarFight(npc);
    return;
    }
  auto& rules=owner.rules();
  const bool missile=bow(w) || w==WeaponState::Mage;
  const char* kind=bow(w) ? "ranged" : missile ? "spell" : "melee";
  const auto roll=[&npc] {
    npc.farFightRandom=uint32_t(std::minstd_rand(npc.farFightRandom)());
    return int(npc.farFightRandom%100);
    };
  Damage damage{};
  auto mask=COLL_DOEVERYTHING;
  int spell=-1;
  bool hit=true;
  if(bow(w)) {
    auto* weapon=npc.activeWeapon();
    if(!weapon || weapon->handle().munition<=0 || !npc.itemCount(size_t(weapon->handle().munition))) {
      stopFarFight(npc);
      return;
      }
    damage=rules.rangeDamageValue(npc);
    const auto chance=rules.vanillaChance(npc.hitChance(w==WeaponState::Bow ? TALENT_BOW : TALENT_CROSSBOW),
                                          (npc.position()-target->position()).length());
    npc.delItem(size_t(weapon->handle().munition),1);
    hit=roll()<chance;
    }
  else if(w==WeaponState::Mage) {
    const auto cost=runeCost(npc);
    if(cost<=0 || npc.attribute(ATR_MANA)<cost) {
      stopFarFight(npc);
      return;
      }
    spell=npc.activeWeapon()->spellId();
    npc.changeAttribute(ATR_MANA,-cost,false,true);
    const auto& data=rules.spellDesc(spell);
    mask=rules.canNpcCollideWithSpell(*target,&npc,spell);
    for(size_t i=0;i<DamageType::NUM;++i)
      if(data.damage_type&(1<<i))
        damage[i]=data.damage_per_level;
    hit=(mask&(COLL_APPLYDAMAGE|COLL_APPLYDOUBLEDAMAGE|COLL_APPLYHALVEDAMAGE|COLL_DOEVERYTHING))!=0;
    }
  else {
    const int chance=w==WeaponState::Fist && !npc.isMonster() ? 27 : 50;
    hit=roll()<chance;
    }
  // Publish the next deadline before damage callbacks: a script may take a
  // fighter back or remove it. No projectile exists between abstract strikes.
  if(!npc.farOpponent)
    return;
  ++simTiers.farStrikes;
  auto node=farStrikes.extract(npc.farStrikeSlot);
  node.key()=due+interval(npc);
  npc.farStrikeSlot=farStrikes.insert(std::move(node));
  if(!hit)
    return;
  const auto result=rules.damageValue(npc,*target,nullptr,missile,damage,mask,missile ? -1 : roll());
  if(!result.hasHit || result.invincible || result.value<=0)
    return;
  const auto hp=target->attribute(ATR_HITPOINTS);
  if(result.value>=hp-1)
    stopFarFight(npc);
  target->lastHit=&npc;
  target->setOther(&npc);
  if(spell>=0)
    target->lastHitSpell=spell;
  target->changeAttribute(ATR_HITPOINTS,-result.value,!missile || (mask&COLL_DONTKILL) || target->isNonlethalFight(npc),true);
  if(mask&(COLL_APPLYVICTIMSTATE|COLL_DOEVERYTHING)) {
    owner.sendPassivePerc(*target,npc,*target,PERC_ASSESSOTHERSDAMAGE);
    if(target->isDown())
      owner.sendPassivePerc(*target,npc,*target,target->isDead() ? PERC_ASSESSMURDER : PERC_ASSESSDEFEAT);
    }
  GameHost::inst().emitCombatHit(*target,npc,hp-target->attribute(ATR_HITPOINTS),kind);
  }

void WorldObjects::tickFarFights(bool frozen) {
  if(!enabled())
    return;
  if(frozen || (npcCombat.empty() && farStrikes.empty())) {
    while(!farStrikes.empty())
      stopFarFight(*farStrikes.begin()->second);
    farFightView.reset();
    return;
    }
  using Clock=std::chrono::steady_clock;
  const bool profile=NpcSimTiers::farClassProfile();
  const auto begin=profile ? Clock::now() : Clock::time_point{};
  updateFarFightInterest();
  const auto now=owner.tickCount();
  while(!farStrikes.empty() && farStrikes.begin()->first<=now) {
    auto [due,npc]=*farStrikes.begin();
    strikeFar(*npc,due);
    }
  if(profile)
    simTiers.farFightMs+=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
  }

void WorldObjects::saveFarFights(Serialize& out) {
  if(farStrikes.empty())
    return;
  out.setEntry("worlds/",out.worldName(),"/far-strikes");
  out.write(uint16_t(2),uint32_t(farStrikes.size()));
  for(auto [due,npc]:farStrikes)
    out.write(npc,due>owner.tickCount() ? due-owner.tickCount() : uint64_t(0),npc->farFightRandom);
  }

void WorldObjects::loadFarFights(Serialize& in) {
  if(!enabled() || !in.setEntry("worlds/",in.worldName(),"/far-strikes"))
    return;
  uint16_t version=0;
  uint32_t count=0;
  in.read(version,count);
  if(version!=2 || count>npcArr.size())
    throw std::runtime_error("Invalid far fight header");
  for(uint32_t i=0;i<count;++i) {
    Npc* npc=nullptr;
    uint64_t due=0;
    uint32_t random=0;
    in.read(npc,due,random);
    if(!npc || due>3600000 || random==0 || random>std::minstd_rand::max() ||
       npc->farOpponent || !npc->target() || npc->target()->target()!=npc || npc->target()==npc)
      throw std::runtime_error("Invalid far fighter");
    npc->farFightRandom=random;
    holdFarFighter(*npc,std::max<uint64_t>(1,owner.tickCount()+due));
    }
  for(const auto& [due,npc]:farStrikes)
    if(npc->farOpponent->farOpponent!=npc)
      throw std::runtime_error("Missing far fight opponent");
  }
