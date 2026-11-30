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
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <random>
#include <stdexcept>

namespace {
constexpr float MaxEngageDistance = 1800.f;
constexpr float MaxApproachHeight = 300.f;

bool enabled() {
  static const bool on=[] {
    const char* v=std::getenv("OPENGOTHIC_FAR_FIGHT");
    return v!=nullptr && std::string_view(v)=="1";
    }();
  return on;
  }

bool bow(WeaponState w) { return w==WeaponState::Bow || w==WeaponState::CBow; }

// Pure single-projectile direct damage runes. Summons, freezes, AoE storms,
// scrolls, charge-step spells and scripted effects still use the native executor.
int runeCost(Npc& npc) {
  auto* rune=npc.activeWeapon();
  if(!rune || !rune->isRune() || !rune->isSpellShoot())
    return 0;
  const auto id=rune->spellId();
  if(id<0)
    return 0;
  auto& rules=npc.world().rules();
  struct DirectRune { const char* spell; const char* cost; };
  static constexpr std::array<DirectRune,15> DirectRunes{{
    {"SPL_FIREBOLT",        "SPL_COST_FIREBOLT"},
    {"SPL_INSTANTFIREBALL", "SPL_COST_INSTANTFIREBALL"},
    {"SPL_ICEBOLT",         "SPL_COST_ICEBOLT"},
    {"SPL_ICELANCE",        "SPL_COST_ICELANCE"},
    {"SPL_LIGHTNINGFLASH",  "SPL_COST_LIGHTNINGFLASH"},
    {"SPL_ZAP",             "SPL_COST_ZAP"},
    {"SPL_DEATHBOLT",       "SPL_COST_DEATHBOLT"},
    {"SPL_DEATHBALL",       "SPL_COST_DEATHBALL"},
    {"SPL_CONCUSSIONBOLT",  "SPL_COST_CONCUSSIONBOLT"},
    {"SPL_PALHOLYBOLT",     "SPL_COST_PALHOLYBOLT"},
    {"SPL_PALDESTROYEVIL",  "SPL_COST_PALDESTROYEVIL"},
    {"SPL_DESTROYUNDEAD",   "SPL_COST_DESTROYUNDEAD"},
    {"SPL_WATERFIST",       "SPL_COST_WATERFIST"},
    {"SPL_ENERGYBALL",      "SPL_COST_ENERGYBALL"},
    {"SPL_MASTEROFDISASTER","SPL_COST_MASTEROFDISASTER"},
    }};
  for(const auto& r:DirectRunes)
    if(id==rules.intSymbol(r.spell,-1))
      return rules.intSymbol(r.cost,0);
  return 0;
  }

int meleeTier(const Npc& npc) {
  const auto w=npc.weaponState();
  if(w==WeaponState::W1H)
    return std::clamp(npc.talentSkill(TALENT_1H),0,2);
  if(w==WeaponState::W2H)
    return std::clamp(npc.talentSkill(TALENT_2H),0,2);
  return 0;
  }

// Calibrated from hits_v3 (220 native npcduel fights, user-approved 2026-11-02):
// swing_rate[weapon][own_tier] inverted to ms; beasts & ranged use authored clips.
uint64_t interval(Npc& npc) {
  const auto w=npc.weaponState();
  if(w==WeaponState::W1H) {
    static constexpr uint64_t W1hMs[3]={2466,2917,2585};
    return W1hMs[meleeTier(npc)];
    }
  if(w==WeaponState::W2H)
    return 2982;
  if(w==WeaponState::Fist && !npc.isMonster())
    return 2173;
  if(w==WeaponState::Mage)
    return 2000;
  const auto name=bow(w) ? Archery::reloadAnim(w==WeaponState::CBow) : "S_FISTATTACK";
  return uint64_t(std::max(500.f,npc.animTime(name)));
  }

// Calibrated from hits_v3: p_hit[weapon][own_tier][target_tier] in permille.
int meleeHitPermille(const Npc& attacker, const Npc& target) {
  if(attacker.isMonster())
    return 500;
  const auto w=attacker.weaponState();
  const int own=meleeTier(attacker);
  const int opp=meleeTier(target);
  if(w==WeaponState::Fist)
    return opp==0 ? 260 : 270;
  if(w==WeaponState::W1H) {
    static constexpr int W1h[3][3]={
      {546,570,548},
      {495,429,442},
      {520,520,520},
      };
    return W1h[own][opp];
    }
  if(w==WeaponState::W2H) {
    static constexpr int W2h[3][3]={
      {503,503,503},
      {538,492,503},
      {503,503,503},
      };
    return W2h[own][opp];
    }
  return 500;
  }
}

bool WorldObjects::farFightOutside(const Npc& npc) const {
  constexpr auto radius=SocietyProjection::FarDistance;
  return (npc.position()-farFightHero).quadLength()>radius*radius &&
         !farFightView->nearCamera(npc) && !farFightView->visible(npc);
  }

bool WorldObjects::canTargetFar(const Npc& target) const {
  return farFightOutside(target) && !target.isPlayer() && !target.externalCtrl &&
         !target.isDown() && !target.isImmortal() && !BodyController::owns(target) &&
         !BodyObservations::watched(target) && !NpcKeys::enabled(target) && !keepsFullSimulation(target);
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
  if(delta.quadLength()>MaxEngageDistance*MaxEngageDistance || !npc.canSeeNpc(other,true))
    return false;
  if(bow(w) || w==WeaponState::Mage) {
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
  return delta.quadLength()<=reach*reach || std::abs(delta.y)<=MaxApproachHeight;
  }

void WorldObjects::holdFarFighter(Npc& npc, Npc& target, uint64_t due) {
  npc.wakeSociety();
  npc.syncDeferredAnimation();
  npc.suspendRagdoll();
  npc.physic.suspendBody();
  npc.farOpponent=&target;
  ++target.farAttackers;
  npc.farStrikeSlot=farStrikes.emplace(due,&npc);
  simTiers.farFighters=farStrikes.size();
  noteNpcCellChange(npc);
  updateSocietyDispatch(npc);
  }

bool WorldObjects::tryFarFight(Npc& npc) {
  auto* target=npc.target();
  if(!target || target==&npc || npc.farOpponent || !canTargetFar(*target) || !canFightFar(npc,*target))
    return false;
  const auto now=owner.tickCount();
  npc.farFightRandom=1+owner.rules().rand(uint32_t(std::minstd_rand::max()-1),&npc);
  holdFarFighter(npc,*target,now+interval(npc)/2);
  // If the target is also actively fighting (1-vs-1 or N-vs-M), admit it immediately too.
  if(!target->farOpponent && target->target()!=nullptr && target->target()!=target &&
     canTargetFar(*target->target()) && canFightFar(*target,*target->target())) {
    target->farFightRandom=1+owner.rules().rand(uint32_t(std::minstd_rand::max()-1),target);
    holdFarFighter(*target,*target->target(),now+interval(*target)/2);
    }
  return true;
  }

void WorldObjects::stopFarFight(Npc& root, std::vector<Npc*>* woken) {
  if(!root.farOpponent && root.farAttackers==0)
    return;
  std::vector<Npc*> queue;
  queue.push_back(&root);
  for(size_t head=0; head<queue.size(); ++head) {
    Npc* cur=queue[head];
    if(cur->farOpponent) {
      Npc* target=cur->farOpponent;
      farStrikes.erase(cur->farStrikeSlot);
      cur->farOpponent=nullptr;
      if(target->farAttackers>0)
        --target->farAttackers;
      cur->meleeShadowSuspended=false;
      cur->lastEventTime=owner.tickCount();
      cur->resumeBody();
      noteNpcCellChange(*cur);
      updateSocietyDispatch(*cur);
      if(woken)
        woken->push_back(cur);
      if(target->farOpponent || target->farAttackers>0)
        queue.push_back(target);
      }
    if(cur->farAttackers>0) {
      std::vector<Npc*> attackers;
      for(const auto& [due,f]:farStrikes)
        if(f->farOpponent==cur)
          attackers.push_back(f);
      for(Npc* att:attackers)
        queue.push_back(att);
      }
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
  std::vector<Npc*> wake;
  for(const auto& [due,npc]:farStrikes)
    if(!farFightOutside(*npc) || (npc->farOpponent && !farFightOutside(*npc->farOpponent)))
      wake.push_back(npc);
  std::vector<Npc*> woken;
  for(auto* npc:wake)
    if(npc->farOpponent)
      stopFarFight(*npc,&woken);
  for(auto* npc:woken)
    npc->updateAnimation(0,true);
  }

void WorldObjects::strikeFar(Npc& npc, uint64_t due) {
  auto* target=npc.target();
  if(!target || target!=npc.farOpponent || npc.isDown() || !canTargetFar(*target)) {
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
  const auto delta=target->position()-npc.position();
  const float dist2=delta.quadLength();
  if(dist2>MaxEngageDistance*MaxEngageDistance || !npc.canSeeNpc(*target,true)) {
    stopFarFight(npc);
    return;
    }
  // Melee fighters out of strike reach perform a floor-checked approach step;
  // obstacles or cliffs hand control back to native pathfinding.
  if(!missile) {
    const float reach=npc.fghAlgo.prefferedAttackDistance(npc,*target,rules);
    if(dist2>reach*reach) {
      const float horiz=std::hypot(delta.x,delta.z);
      if(horiz<1.f || std::abs(delta.y)>MaxApproachHeight) {
        stopFarFight(npc);
        return;
        }
      const float speed=std::max(0.10f,npc.simplifiedMoveSpeed(WalkBit::WM_Run));
      const float stepNeed=std::max(0.f,horiz-reach*0.85f);
      const float stepDist=std::min({stepNeed,speed*500.f,250.f});
      const uint64_t stepMs=uint64_t(std::clamp(std::ceil(stepDist/speed),100.f,500.f));
      const Tempest::Vec3 dir(delta.x/horiz,0.f,delta.z/horiz);
      const auto pos=npc.position();
      const auto next=pos+dir*stepDist;
      const auto& gv=rules.guildVal();
      const float stepH=float(gv.step_height[npc.guild()]>0 ? gv.step_height[npc.guild()] : 50);
      const float minSlope=std::cos(float(gv.slide_angle[npc.guild()])*std::numbers::pi_v<float>/180.f);
      const Tempest::Vec3 up(0.f,stepH,0.f);
      if(owner.physic()->rayStatic(pos+up,next+up).hasCol) {
        stopFarFight(npc);
        return;
        }
      const auto floor=owner.physic()->landRay(next+up,2.f*stepH);
      if(!floor.hasCol || floor.n.y<=0.f || floor.n.y<minSlope ||
         (floor.v-farFightHero).quadLength()<=SocietyProjection::FarDistance*SocietyProjection::FarDistance) {
        stopFarFight(npc);
        return;
        }
      npc.farFightApplying=true;
      npc.setDirection(dir);
      npc.implSetPosition(floor.v,true);
      npc.farFightApplying=false;
      noteNpcCellChange(npc);
      auto node=farStrikes.extract(npc.farStrikeSlot);
      node.key()=due+stepMs;
      npc.farStrikeSlot=farStrikes.insert(std::move(node));
      return;
      }
    }

  const char* kind=bow(w) ? "ranged" : missile ? "spell" : "melee";
  const auto roll=[&npc](int mod) {
    npc.farFightRandom=uint32_t(std::minstd_rand(npc.farFightRandom)());
    return int(npc.farFightRandom%uint32_t(mod));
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
                                          std::sqrt(dist2));
    npc.delItem(size_t(weapon->handle().munition),1);
    hit=roll(100)<chance;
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
    hit=roll(1000)<meleeHitPermille(npc,*target);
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
  const auto result=rules.damageValue(npc,*target,nullptr,missile,damage,mask,missile ? -1 : roll(100));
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
  out.write(uint16_t(3),uint32_t(farStrikes.size()));
  for(auto [due,npc]:farStrikes)
    out.write(npc,npc->farOpponent,due>owner.tickCount() ? due-owner.tickCount() : uint64_t(0),npc->farFightRandom);
  }

void WorldObjects::loadFarFights(Serialize& in) {
  if(!enabled() || !in.setEntry("worlds/",in.worldName(),"/far-strikes"))
    return;
  uint16_t version=0;
  uint32_t count=0;
  in.read(version,count);
  if((version!=2 && version!=3) || count>npcArr.size())
    throw std::runtime_error("Invalid far fight header");
  for(uint32_t i=0;i<count;++i) {
    Npc* npc=nullptr;
    Npc* target=nullptr;
    uint64_t due=0;
    uint32_t random=0;
    if(version==3)
      in.read(npc,target,due,random);
    else {
      in.read(npc,due,random);
      target=npc ? npc->target() : nullptr;
      }
    if(!npc || !target || target==npc || due>3600000 || random==0 || random>std::minstd_rand::max() ||
       npc->farOpponent || npc->target()!=target)
      throw std::runtime_error("Invalid far fighter");
    if(version==2 && target->target()!=npc)
      throw std::runtime_error("Invalid v2 far fighter pair");
    npc->farFightRandom=random;
    holdFarFighter(*npc,*target,std::max<uint64_t>(1,owner.tickCount()+due));
    }
  if(version==2) {
    for(const auto& [due,npc]:farStrikes)
      if(!npc->farOpponent || npc->farOpponent->farOpponent!=npc)
        throw std::runtime_error("Missing far fight opponent");
    }
  }
