#include "worldobjects.h"

#include "game/archery.h"
#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/gamerules.h"
#include "game/npckeys.h"
#include "game/serialize.h"
#include "graphics/mesh/skeleton.h"
#include "physics/dynamicworld.h"
#include "physics/terrainqueries.h"
#include "world/benchhooks.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/societyprojection.h"
#include "world/world.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <random>
#include <stdexcept>

namespace {
constexpr float MaxEngageDistance = 1800.f;
constexpr float MaxApproachHeight = 300.f;

bool enabled(bool simpleMove) {
  static const int overrideMode=[] {
    const char* v=std::getenv("JIVAT_FAR_FIGHT");
    if(v==nullptr || v[0]=='\0')
      return -1;
    return std::string_view(v)!="0" ? 1 : 0;
    }();
  if(overrideMode>=0)
    return overrideMode!=0;
  return NpcSimTiers::mode()!=NpcSimTiers::Mode::Full && simpleMove;
  }

bool bow(WeaponState w) { return w==WeaponState::Bow || w==WeaponState::CBow; }

// Declarative spell admission via GameRules: pure single-target instant direct-damage runes only.
// Summons, freezes, AoE storms, scrolls, charge-step spells and scripted states return 0 and stay native.
int runeCost(Npc& npc) {
  auto* rune=npc.activeWeapon();
  if(!rune || !rune->isRune() || !rune->isSpellShoot())
    return 0;
  return npc.world().rules().directRuneManaCost(rune->spellId());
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
  if(!npcPhysicsCenters.empty())
    return npc.logicalPhysics();
  constexpr auto radius=SocietyProjection::FarDistance;
  const auto pos=npc.position();
  return (pos-farFightHero).quadLength()>radius*radius &&
         (owner.otherPlayers.empty() || !owner.withinPlayerRange(pos,pos,radius)) &&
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
     npc.isLiveRagdollFall() || npc.isMeleeStunned() || npc.hasMeleeWindow() || npc.isAttackAnim() ||
     npc.castLevel!=Npc::CS_NoCast || BodyController::owns(npc) || BodyObservations::watched(npc) ||
     NpcKeys::enabled(npc) || keepsFullSimulation(npc) || hasActiveProjectileFrom(npc))
    return false;
  // Admission precedes the NPC tick, even on the first frame of a handoff.
  // Do not schedule a second exchange for a duel owned by the bench.
  if(auto* hooks=BenchHooks::get(); hooks && (hooks->ownsCombat(npc) || hooks->ownsCombat(other)))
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
  const auto reach=npc.fightAlgo().prefferedAttackDistance(npc,other,owner.rules());
  return delta.quadLength()<=reach*reach || std::abs(delta.y)<=MaxApproachHeight;
  }

void WorldObjects::holdFarFighter(Npc& npc, Npc& target, uint64_t due) {
  npc.wakeSociety();
  npc.syncDeferredAnimation();
  npc.suspendRagdoll();
  npc.physic.suspendBody();
  npc.farOpponent=&target;
  ++target.farAttackers;
  npc.farStrikeHandle=farStrikes.push(due,&npc,farStrikeSeq++);
  simTiers.farFighters=farStrikes.size();
  noteNpcCellChange(npc);
  noteNpcCombat(npc);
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
      farStrikes.erase(cur->farStrikeHandle);
      cur->farStrikeHandle=IndexedDeadlineHeap<uint64_t,Npc*,uint64_t>::InvalidHandle;
      cur->farOpponent=nullptr;
      if(target->farAttackers>0)
        --target->farAttackers;
      cur->meleeShadowSuspended=cur->logicalPhysics();
      cur->lastEventTime=owner.tickCount();
      cur->resumeBody();
      noteNpcCellChange(*cur);
      noteNpcCombat(*cur);
      updateSocietyDispatch(*cur);
      if(woken)
        woken->push_back(cur);
      if(target->farOpponent || target->farAttackers>0)
        queue.push_back(target);
      }
    if(cur->farAttackers>0) {
      struct Att { uint64_t due, tie; Npc* npc; };
      std::vector<Att> attackers;
      for(const auto& e:farStrikes.entries())
        if(e.payload->farOpponent==cur)
          attackers.push_back({e.due,e.tie,e.payload});
      if(attackers.size()>1) {
        std::sort(attackers.begin(),attackers.end(),[](const Att& a,const Att& b){
          return a.due!=b.due ? a.due<b.due : a.tie<b.tie;
          });
        }
      for(const auto& att:attackers)
        queue.push_back(att.npc);
      }
    }
  simTiers.farFighters=farStrikes.size();
  }

void WorldObjects::updateFarFightInterest() {
  AnimationLod::View view;
  const auto* hero=owner.player();
  if(!owner.hasPlayers() || (npcPhysicsCenters.empty() && (!hero || !makeAnimationLodView(view)))) {
    while(!farStrikes.empty())
      stopFarFight(*farStrikes.top().payload);
    farFightView.reset();
    return;
    }
  if(!npcPhysicsCenters.empty()) {
    // The local interest pass already stopped both sides of each returning
    // fight. A camera move must not walk the entire distant deadline heap.
    if(!farFightView)
      farFightView.emplace();
    return;
    }
  if(owner.otherPlayers.empty() && farFightView && farFightView->sameView(view) && farFightHero==hero->position())
    return;
  farFightView=view;
  farFightHero=hero->position();
  auto& wake = interestEnds;
  wake.clear();
  for(const auto& e:farStrikes.entries()) {
    Npc* npc = e.payload;
    if(!farFightOutside(*npc) || (npc->farOpponent && !farFightOutside(*npc->farOpponent)))
      wake.push_back({e.due,e.tie,npc});
    }
  if(wake.size()>1) {
    std::sort(wake.begin(),wake.end(),[](const InterestEnd& a,const InterestEnd& b){
      return a.due!=b.due ? a.due<b.due : a.tie<b.tie;
      });
    }
  std::vector<Npc*> woken;
  for(const auto& item:wake)
    if(item.npc->farOpponent)
      stopFarFight(*item.npc,&woken);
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
  const auto* terrain=owner.physic()->collision().terrainQueries();
  if(terrain && !terrain->complete() && dist2<=MaxEngageDistance*MaxEngageDistance) {
    const auto eye=npc.mapHeadBone();
    const auto* skeleton=target->visual.visualSkeleton();
    auto mid=target->physic.center();
    if(!skeleton && mid==Tempest::Vec3())
      mid=target->position()+Tempest::Vec3(0,100,0);
    if(!terrain->ready(eye,mid) ||
       (skeleton && skeleton->BIP01_HEAD!=size_t(-1) && !terrain->ready(eye,target->mapHeadBone())) ||
       (!missile && !terrain->ready(npc.position(),target->position()))) {
      // Keep this strike pending. Do not spend ammo, roll damage or wake either actor.
      farStrikes.update(npc.farStrikeHandle,owner.tickCount()+(!npcPhysicsCenters.empty() ? 250 : 1),farStrikeSeq++);
      return;
      }
    }
  if(dist2>MaxEngageDistance*MaxEngageDistance || !npc.canSeeNpc(*target,true)) {
    stopFarFight(npc);
    return;
    }
  // Melee fighters out of strike reach perform a floor-checked approach step;
  // obstacles or cliffs hand control back to native pathfinding.
  if(!missile) {
    const float reach=npc.fightAlgo().prefferedAttackDistance(npc,*target,rules);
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
         (!npcPhysicsCenters.empty() ? inNpcPhysicsRange(floor.v) :
          (floor.v-farFightHero).quadLength()<=SocietyProjection::FarDistance*SocietyProjection::FarDistance ||
          (!owner.otherPlayers.empty() && owner.withinPlayerRange(floor.v,floor.v,SocietyProjection::FarDistance)))) {
        stopFarFight(npc);
        return;
        }
      npc.farFightApplying=true;
      npc.setDirection(dir);
      npc.implSetPosition(floor.v,true);
      npc.farFightApplying=false;
      noteNpcCellChange(npc);
      farStrikes.update(npc.farStrikeHandle,due+stepMs,farStrikeSeq++);
      return;
      }
    }

  const auto roll=[&npc](int mod) {
    npc.farFightRandom=uint32_t(std::minstd_rand(npc.farFightRandom)());
    return int(npc.farFightRandom%uint32_t(mod));
    };
  const bool isRanged=bow(w);
  const bool isSpell=(w==WeaponState::Mage);
  Damage damage{};
  auto mask=COLL_DOEVERYTHING;
  int spell=-1;
  bool hit=true;
  if(isRanged) {
    auto* weapon=npc.activeWeapon();
    if(!weapon || weapon->handle().munition<=0 || !npc.itemCount(size_t(weapon->handle().munition))) {
      stopFarFight(npc);
      return;
      }
    damage=rules.rangeDamageValue(npc);
    const auto chance=rules.vanillaChance(npc.hitChance(w==WeaponState::Bow ? TALENT_BOW : TALENT_CROSSBOW),
                                          std::sqrt(dist2));
    npc.delItem(size_t(weapon->handle().munition),1);
    hit=roll(100)<chance && !rules.isFriendlyFire(npc,*target);
    }
  else if(isSpell) {
    const auto cost=runeCost(npc);
    auto* rune=npc.activeWeapon();
    if(!rune || cost<=0 || npc.attribute(ATR_MANA)<cost) {
      stopFarFight(npc);
      return;
      }
    spell=rune->spellId();
    if(const auto castDmg=npc.commitFarSpellCast(target,*rune,cost)) {
      damage=*castDmg;
      mask=rules.canNpcCollideWithSpell(*target,&npc,spell);
      hit=!rules.isFriendlyFire(npc,*target) &&
          (mask&(COLL_APPLYDAMAGE|COLL_APPLYDOUBLEDAMAGE|COLL_APPLYHALVEDAMAGE|COLL_DOEVERYTHING))!=0;
      }
    else {
      hit=false;
      }
    }
  else {
    hit=roll(1000)<meleeHitPermille(npc,*target);
    }
  // Publish the next deadline before damage callbacks: a script or mod hook may
  // take a fighter back or remove it. No projectile exists between abstract strikes.
  if(!npc.farOpponent)
    return;
  ++simTiers.farStrikes;
  farStrikes.update(npc.farStrikeHandle,due+interval(npc),farStrikeSeq++);
  if(!hit)
    return;
  target->applyFarCombatHit(npc,damage,mask,spell,isSpell,isRanged,missile ? -1 : roll(100),
                            [this,&npc] { stopFarFight(npc); });
  }

void WorldObjects::tickFarFights(bool frozen) {
  if(!enabled(Npc::simplifiedMovementEnabled()))
    return;
  if(frozen || (npcCombat.empty() && farStrikes.empty())) {
    while(!farStrikes.empty())
      stopFarFight(*farStrikes.top().payload);
    farFightView.reset();
    return;
    }
  using Clock=std::chrono::steady_clock;
  const bool profile=NpcSimTiers::farClassProfile();
  const auto begin=profile ? Clock::now() : Clock::time_point{};
  updateFarFightInterest();
  const auto now=owner.tickCount();
  while(!farStrikes.empty() && farStrikes.topTime()<=now) {
    const auto top=farStrikes.top();
    strikeFar(*top.payload,top.due);
    }
  if(profile)
    simTiers.farFightMs+=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
  }

void WorldObjects::saveFarFights(Serialize& out) {
  if(farStrikes.empty())
    return;
  out.setEntry("worlds/",out.worldName(),"/far-strikes");
  auto ordered=farStrikes.entries();
  std::sort(ordered.begin(),ordered.end(),[](const auto& a,const auto& b){
    return a.due!=b.due ? a.due<b.due : a.tie<b.tie;
    });
  out.write(uint16_t(4),uint32_t(ordered.size()));
  for(const auto& e:ordered) {
    Npc* npc=e.payload;
    out.write(npc->entityId().raw,npc->farOpponent->entityId().raw,
              e.due>owner.tickCount() ? e.due-owner.tickCount() : uint64_t(0),npc->farFightRandom);
    }
  }

void WorldObjects::loadFarFights(Serialize& in) {
  if(!enabled(Npc::simplifiedMovementEnabled()) || !in.setEntry("worlds/",in.worldName(),"/far-strikes"))
    return;
  uint16_t version=0;
  uint32_t count=0;
  in.read(version,count);
  if(version!=4 || count>npcArr.size())
    throw std::runtime_error("Invalid far fight header");
  struct Strike { Npc* actor; Npc* target; uint64_t due; uint32_t random; };
  std::vector<Strike> pending;
  pending.reserve(count);
  std::unordered_set<uint64_t> seen;
  for(uint32_t i=0;i<count;++i) {
    modkit::EntityId actor,opponent;
    uint64_t delay=0;
    uint32_t random=0;
    in.read(actor.raw,opponent.raw,delay,random);
    auto* npc=owner.activeActor(actor);
    auto* target=owner.activeActor(opponent);
    if(!npc || !target || target==npc || delay>3600000 || delay>UINT64_MAX-owner.tickCount() ||
       random==0 || random>std::minstd_rand::max() || npc->farOpponent || npc->target()!=target ||
       !seen.insert(actor.raw).second)
      throw std::runtime_error("Invalid far fighter");
    pending.push_back({npc,target,std::max<uint64_t>(1,owner.tickCount()+delay),random});
    }
  for(const auto& strike:pending) {
    strike.actor->farFightRandom=strike.random;
    holdFarFighter(*strike.actor,*strike.target,strike.due);
    }
  }
