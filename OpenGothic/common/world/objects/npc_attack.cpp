#include "npc.h"
#include "npc_melee.h"
#include "npc_melee_shadow.h"

#include "game/archerai.h"
#include "game/bodyobservations.h"
#include "game/bodycontroller.h"
#include "world/simhooks.h"
#include "game/meleeparry.h"
#include "game/gamerules.h"
#include "physics/dynamicworld.h"
#include "world/objects/item.h"
#include "world/world.h"
#include "world/benchhooks.h"
#include "settings.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

using namespace Tempest;

// Attack choice and launch of Npc: the native attack tick, melee strikes, blocks and finishing moves.

namespace {

float meleeParryLeadMs() {
  static const float lead = [] {
    const char* text = std::getenv("OPENGOTHIC_MELEE_PARRY_LEAD_MS");
    const float value = text==nullptr ? 0.f : std::strtof(text,nullptr);
    return std::isfinite(value) ? value : 0.f;
    }();
  return lead;
  }

}

bool Npc::isMeleeStrikeClear() const {
  const auto from = collosionCenter(), to = currentTarget->collosionCenter();
  const auto* world = owner.physic();
  return world->terrainReady(from,to) && !world->ray(from,to).hasCol;
  }

void Npc::consumeAttackAction(bool bodyOverride) {
  if(meleeCombat) {
    meleeCombat->paradeTiming.reset();
    meleeCombat->aiDodgeTiming.reset();
    }
  if(bodyOverride) { BodyController::consumed(*this); return; }
  auto& fa = ensureFightAlgo();
  const auto before = fa.queuedAction();
  SimHooks::trajectoryNativeConsumed(*this);
  fa.consumeAction();
  if(Bench::bodyTracing())
    Bench::bodyEvent(*this,currentTarget,"native_consume",owner.tickCount(),
                        "\"choice_id\":" + std::to_string(fa.traceChoiceId()) +
                        ",\"primitive\":" + std::to_string(int(before)) +
                        ",\"next_primitive\":" + std::to_string(int(fa.queuedAction())));
  }

std::optional<bool> Npc::implAttackPreGates(uint64_t dt, bool bodyOverride, WeaponState& ws, BodyState& bs,
                                              bool& dodgeAi, bool& parryAi, bool& downTactics,
                                              bool& targetKnockdown, bool& targetStunned) {
  if(currentTarget==nullptr || isPlayer() || isTalk()) {
    if(meleeCombat) {
      meleeCombat->paradeTiming.reset();
      meleeCombat->aiDodgeTiming.reset();
      }
    return false;
    }

  if(currentTarget->isDown()) {
    traceCombatGate("target_down");
    // NOTE: don't clear internal target, to make scripts happy
    // currentTarget=nullptr;
    clearFightAlgoTarget();
    return false;
    }

  if(aiQueue.size()>0 && !(aiQueue.size()==1 && pendingSimpleGoTo()!=nullptr)) {
    traceCombatGate("script_queue");
    // do not messup weapon change animations by MOVE intruction
    return false;
    }

  ws = weaponState();
  bs = bodyStateMasked();
  const auto& flags = Settings::physicsFlags();
  const bool reactions = isHuman() && ws==WeaponState::W1H;
  dodgeAi = reactions && flags.meleeAiDodge && flags.meleeDodge;
  if(meleeCombat && (bodyOverride || !dodgeAi || (meleeCombat->aiDodgeTiming && meleeCombat->aiDodgeTiming->target!=currentTarget)))
    meleeCombat->aiDodgeTiming.reset();
  parryAi = !bodyOverride && flags.meleeParryAi && flags.meleeParry && isHuman() &&
            (ws==WeaponState::Fist || ws==WeaponState::W1H || ws==WeaponState::W2H);
  if(meleeCombat && (!parryAi || (meleeCombat->paradeTiming && meleeCombat->paradeTiming->target!=currentTarget)))
    meleeCombat->paradeTiming.reset();
  downTactics = !bodyOverride && flags.meleeDownTactics && flags.meleePosture && flags.meleePhysicsHits &&
                (ws==WeaponState::W1H || ws==WeaponState::W2H);
  targetKnockdown = downTactics && currentTarget->isMeleeKnockedDown();
  targetStunned = parryAi && currentTarget->isMeleeStunned();
  // Discard the remaining native combo, but let the attack already in flight finish below.
  if(targetKnockdown || targetStunned) {
    if(meleeCombat) {
      meleeCombat->fghAlgo.onTargetKnockdown();
      meleeCombat->paradeTiming.reset();
      meleeCombat->aiDodgeTiming.reset();
      }
    }
  const bool magnetHeading = visual.pose().isAttackAnim() && meleeShadow && meleeShadow->window && meleeShadow->physicsHits &&
                             meleeShadow->magnet.eligible;

  if((bs==BS_HIT || ((targetKnockdown || targetStunned) && visual.pose().isAttackAnim())) &&
     (ws==WeaponState::Fist || ws==WeaponState::W1H || ws==WeaponState::W2H)) {
    traceCombatGate("melee_hit_lock");
    //NOTE: 'storm' attack has BS_RUN state and not meant to be auto-rotated
    if(!magnetHeading)
      implTurnToFai(*currentTarget,dt);
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    return true;
    }

  if(!bodyOverride && !targetKnockdown && !targetStunned && !fightAlgo().hasInstructions()) {
    if(meleeCombat) {
      meleeCombat->paradeTiming.reset();
      meleeCombat->aiDodgeTiming.reset();
      }
    traceCombatGate("no_instructions");
    return false;
    }

  if(bs==BS_LIE) {
    traceCombatGate("lie");
    setAnim(Npc::Anim::Idle);
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    return true;
    }
  if(bs==BS_STUMBLE || bs==BS_FALL || isInAir()) {
    traceCombatGate("stumble_fall_air");
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    return true;
    }

  if(faiWaitTime>=owner.tickCount() || waitTime>=owner.tickCount()) {
    traceCombatGate("fai_or_script_wait");
    if(!magnetHeading)
      implTurnToFai(*currentTarget,dt);
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    return true;
    }

  return std::nullopt;
  }

void Npc::implAttackDownOrStunned(uint64_t dt, WeaponState ws, bool downTactics, bool parryAi, bool targetStunned) {
  const bool rising = currentTarget->meleeCombat && currentTarget->meleeCombat->riseTick!=0;
  // Use the same root-transformed distance as isInFinishRange, bounded by its script limit.
  const auto& fa = fightAlgo();
  const float finishRange = std::min(fa.attackFinishDistance(owner.rules()),ws==WeaponState::W1H ? 165.f : 170.f);
  const bool inRange = targetStunned || rising ? fa.isInWRange(*this,*currentTarget,owner.rules()) :
                               fa.qDistTo(*this,*currentTarget)<=finishRange*finishRange;
  const bool focus = fa.isInFocusAngle(*this,*currentTarget,5.f);
  auto action = FightAlgo::resolveDownTactics(downTactics,currentTarget->isMeleeKnockedDown(),rising,inRange,focus);
  if(targetStunned) {
    switch(MeleeParry::resolveStunnedTactics(parryAi,true,inRange,focus)) {
      case MeleeParry::StunnedAction::Move:   action = FightAlgo::MV_MOVE; break;
      case MeleeParry::StunnedAction::Turn:   action = FightAlgo::MV_TURN2HIT; break;
      case MeleeParry::StunnedAction::Attack: action = FightAlgo::MV_ATTACK; break;
      case MeleeParry::StunnedAction::None:   break;
      }
    if(Bench::bodyTracing() && action!=FightAlgo::MV_ATTACK)
      Bench::bodyEvent(*this,currentTarget,"stunned_target",owner.tickCount(),
                          "\"action\":"+Bench::bodyJson(action==FightAlgo::MV_MOVE ? "move" : "turn"));
    }
  if(action==FightAlgo::MV_MOVE) {
    implTurnToFai(*currentTarget,dt);
    setAnim(AnimationSolver::Move);
    go2.set(currentTarget,GT_Enemy);
    go2.nativeCombatTarget = currentTarget;
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    go2.clear();
    wayPath.clear();
    }
  else {
    visual.stopWalkAnim(*this);
    if(!visual.pose().isStanding())
      setAnim(Anim::Idle);
    implTurnToFai(*currentTarget,dt);
    if(action==FightAlgo::MV_ATTACK && visual.pose().isStanding()) {
      if(!allowStaminaAction("attack",meleeAttackCost(),true)) {
        waitForMeleeStamina(dt);
        return;
        }
      // A queued attack can outlive the terrain under either combatant.
      if(isMeleeStrikeClear() && doAttack(Anim::Attack,BS_HIT)) {
        if(targetStunned && Bench::bodyTracing())
          Bench::bodyEvent(*this,currentTarget,"stunned_target",owner.tickCount(),"\"action\":\"attack\"");
        implFaiWait(visual.pose().atkTotalTime()+1);
        }
      }
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    }
  }

bool Npc::implAttackBlock(uint64_t dt, WeaponState ws, bool parryAi, bool bodyOverride) {
  if(parryAi) {
    const auto now = owner.tickCount();
    const auto skip = [&](std::string_view reason) {
      if(Bench::bodyTracing())
        Bench::bodyEvent(*this,currentTarget,"parade_skipped",now,"\"reason\":"+Bench::bodyJson(reason));
      consumeAttackAction(bodyOverride);
      };
    const auto hold = [&] {
      visual.stopWalkAnim(*this);
      if(!visual.pose().isStanding())
        setAnim(Anim::Idle);
      implTurnToFai(*currentTarget,dt);
      mvAlgo.tick(dt,MoveAlgo::FaiMove);
      };
    auto& paradeTiming = ensureMeleeCombat().paradeTiming;
    if(!paradeTiming)
      paradeTiming = std::make_unique<MeleeParadeTiming>(MeleeParadeTiming{currentTarget,nullptr,0,now});
    const auto held = now-paradeTiming->began;
    if(held>=1000) {
      skip("timeout");
      return true;
      }
    const auto swing = currentTarget->visual.pose().nextMeleeContact(now);
    if(paradeTiming->sequence==nullptr) {
      switch(MeleeParry::awaitSwing(held,bool(swing))) {
        case MeleeParry::SwingAction::Wait:
          hold();
          return true;
        case MeleeParry::SwingAction::GiveUp:
          skip("no_swing");
          return true;
        case MeleeParry::SwingAction::TimeParade:
          break;
        }
      }
    if(!swing) {
      // A late timing error may put the start after the optimal frame. Keep that
      // deadline while the same swing still exists; an interrupted swing is gone.
      bool same = false;
      for(const auto& layer:currentTarget->visual.pose().combatLayers(now))
        same |= layer.sequence==paradeTiming->sequence && layer.origin==paradeTiming->origin;
      if(!same) {
        skip("swing_gone");
        return true;
        }
      }
    const int talent = std::clamp(hitChance(ws==WeaponState::W2H ? TALENT_2H : TALENT_1H),0,100);
    if(swing && (paradeTiming->sequence!=swing->sequence || paradeTiming->origin!=swing->origin)) {
      const auto began = paradeTiming->began;
      const double u = (double(owner.rules().rand(1u<<24,this))+.5)/double(1u<<24);
      const double v = (double(owner.rules().rand(1u<<24,this))+.5)/double(1u<<24);
      const float error = MeleeParry::timingSigmaMs(talent)*float(std::sqrt(-2.*std::log(u))*std::cos(2.*M_PI*v));
      *paradeTiming = MeleeParadeTiming{currentTarget,swing->sequence,swing->origin,began,swing->contact,error};
      if(Bench::bodyTracing()) {
        const auto start = MeleeParry::paradeStartMs(now,swing->contact,talent,error,meleeParryLeadMs());
        Bench::bodyEvent(*this,currentTarget,"parade_timed",now,
                            "\"predicted_contact_ms\":"+std::to_string(swing->contact-now)+
                            ",\"held_ms\":"+std::to_string(held)+
                            ",\"wait_ms\":"+std::to_string(start-now)+",\"error_ms\":"+std::to_string(error)+
                            ",\"aim_ms\":"+std::to_string(MeleeParry::windowMs(talent)*.5f+meleeParryLeadMs())+
                            ",\"talent\":"+std::to_string(talent));
        }
      }
    if(swing)
      paradeTiming->contact = swing->contact;
    const auto start = MeleeParry::paradeStartMs(now,paradeTiming->contact,talent,paradeTiming->errorMs,meleeParryLeadMs());
    if(now<start) {
      hold();
      return true;
      }
    }
  if(!fightAlgo().isInFocusAngle(*this, *currentTarget)) {
    consumeAttackAction(bodyOverride);
    return true;
    }

  switch(ws) {
    case WeaponState::Fist: {
      if(blockFist())
        consumeAttackAction(bodyOverride);
      break;
      }
    case WeaponState::W1H:
    case WeaponState::W2H: {
      if(blockSword())
        consumeAttackAction(bodyOverride);
      break;
      }
    default:
      consumeAttackAction(bodyOverride);
      break;
    }
  return true;
  }

std::optional<bool> Npc::implAttackAvoidRangedObstacle(bool bodyOverride) {
  bool obsticle = false;
  const auto* weapon = activeWeapon();
  const bool needsRay = !weapon || !weapon->isSpell() || weapon->isSpellShoot();
  if(currentTarget!=nullptr && needsRay) {
    const auto from = mapWeaponBone();
    const auto to = currentTarget->centerPosition();
    // Keep the queued shot until the solver can check its line of fire.
    if(!owner.physic()->terrainReady(from,to))
      return false;
    const auto hit = owner.physic()->rayNpc(from,to,this);
    if(hit.hasCol && hit.npcHit!=currentTarget) {
      obsticle = true;
      // if(hit.npcHit!=nullptr && owner.rules().personAttitude(*this,*hit.npcHit)==ATT_HOSTILE)
      //   obsticle = false;
      if(hit.npcHit!=nullptr && hit.npcHit!=currentTarget && owner.rules().isFriendlyFire(*this,*hit.npcHit))
        obsticle = false;
      }
    }
  if(obsticle) {
    auto anim = (owner.rules().rand(2,this)==0 ? Npc::Anim::MoveL : Npc::Anim::MoveR);
    if(setAnim(anim)) {
      visual.setAnimRotate(*this,0);
      implFaiWait(visual.pose().animationTotalTime());
      consumeAttackAction(bodyOverride);
      return true;
      }
    }
  return std::nullopt;
  }

bool Npc::implAttackStrike(uint64_t dt, FightAlgo::Action act, WeaponState ws, BodyState bs,
                           bool bodyOverride, FightAlgo::ResolverState nativeResolution) {
  if(!bodyOverride && (ws==WeaponState::Fist || ws==WeaponState::W1H || ws==WeaponState::W2H) &&
     !allowStaminaAction("attack",meleeAttackCost(),true)) {
    waitForMeleeStamina(dt);
    return true;
    }
  //NOTE: FIGHT_DIST_CANCEL in scipts is often longer, than senses_range of npc
  const auto sense = fightAlgo().isInFocusAngle(*this,*currentTarget,5.f);
  nativeResolution.focus5 = sense;
  if(FightAlgo::resolveNative(act,nativeResolution)==FightAlgo::MV_TURN2HIT) {
    traceCombatGate("attack_turn_to_focus");
    implTurnToFai(*currentTarget,dt);
    mvAlgo.tick(dt,MoveAlgo::FaiMove);
    return true;
    }
#if 0
  consumeAttackAction(bodyOverride); //debug
  return true;
#endif

  static const Anim ani[4] = {Anim::Attack, Anim::AttackL, Anim::AttackR};
  if((act!=FightAlgo::MV_ATTACK && bodyState()!=BS_RUN) &&
     !fightAlgo().isInWRange(*this,*currentTarget,owner.rules())) {
    consumeAttackAction(bodyOverride);
    return true;
    }

  if(ws==WeaponState::Bow || ws==WeaponState::CBow || ws==WeaponState::Mage) {
    if(const auto r = implAttackAvoidRangedObstacle(bodyOverride))
      return *r;
    }

  if(ws==WeaponState::Mage) {
    const auto cast = beginCastSpell();
    if(cast==BeginCastResult::BC_No)
      return false;
    consumeAttackAction(bodyOverride);
    }
  else if(ws==WeaponState::Bow || ws==WeaponState::CBow) {
    auto& ai = archerAi();
    if(ai.isDriving(*this)) {
      // aimed by hand (game/archerai): drawn and let go frame by frame, the attack is over with the arrow;
      // a run (a walk) stops first, as shootBow does: the bow is raised standing
      if(bs==BS_RUN || bs==BS_WALK || bs==BS_SNEAK)
        setAnim(Anim::Idle);
      if(ai.attack(*this))
        consumeAttackAction(bodyOverride);
      }
    else if(shootBow()) {
      consumeAttackAction(bodyOverride);
      }
    else if(!implTurnToFai(*currentTarget,dt)) {
      aimBow();
      }
    }
  else if(ws==WeaponState::Fist || ws==WeaponState::W1H || ws==WeaponState::W2H) {
    if(!isMeleeStrikeClear()) {
      consumeAttackAction(bodyOverride);
      return true;
      }
    if(!bodyOverride && act==FightAlgo::MV_ATTACK && tryMeleeAiCharge()) {
      consumeAttackAction(bodyOverride);
      return true;
      }
    const auto atkType = (ws==WeaponState::Fist) ? Anim::Attack : ani[act-FightAlgo::MV_ATTACK];
    const bool atk     = doAttack(atkType, BS_HIT);

    if(atk || mvAlgo.isSwim() || mvAlgo.isDive()) {
      uint64_t aniTime = visual.pose().atkTotalTime()+1;
      implFaiWait(aniTime);
      if(bs==BS_RUN)
        implAniWait(aniTime);
      consumeAttackAction(bodyOverride);
      } else {
      implTurnToFai(*currentTarget,dt);
      }
    }
  else {
    // Attack action without any weapon. Can happend at weapon transition(orc shaman) - skip it.
    consumeAttackAction(bodyOverride);
    }
  return true;
  }

bool Npc::implAttackStrafeOrTurn(FightAlgo::Action act, uint64_t dt, bool bodyOverride) {
  if(act==FightAlgo::MV_TURN2HIT) {
    if(!implTurnTo(*currentTarget,dt))
      consumeAttackAction(bodyOverride);
    return true;
    }

  if(act==FightAlgo::MV_STRAFEL) {
    if(setAnim(Npc::Anim::MoveL)) {
      visual.setAnimRotate(*this,0);
      implFaiWait(visual.pose().animationTotalTime());
      consumeAttackAction(bodyOverride);
      }
    else if(!hasAnim(Npc::Anim::MoveL)) {
      // avoid soft-locks
      visual.setAnimRotate(*this,0);
      consumeAttackAction(bodyOverride);
      }
    return true;
    }

  if(act==FightAlgo::MV_STRAFER) {
    if(setAnim(Npc::Anim::MoveR)) {
      visual.setAnimRotate(*this,0);
      implFaiWait(visual.pose().animationTotalTime());
      consumeAttackAction(bodyOverride);
      }
    else if(!hasAnim(Npc::Anim::MoveR)) {
      // avoid soft-locks
      visual.setAnimRotate(*this,0);
      consumeAttackAction(bodyOverride);
      }
    return true;
    }

  if(act==FightAlgo::MV_STRAFE_E) {
    // finalize strafe
    if(!setAnim(Npc::Anim::Idle))
      return false;
    consumeAttackAction(bodyOverride);
    return true;
    }

  return true;
  }

std::optional<bool> Npc::implAttackAiDodge(uint64_t dt, FightAlgo::Action act, WeaponState ws, bool bodyOverride) {
  (void)act;
  const auto now = owner.tickCount();
  const auto skip = [&](std::string_view reason) {
    if(Bench::isActive())
      Bench::note(("melee ai dodge "+std::string(Bench::who(this))+": skipped "+std::string(reason)).c_str());
    if(Bench::bodyTracing())
      Bench::bodyEvent(*this,currentTarget,"ai_dodge_skipped",now,"\"reason\":"+Bench::bodyJson(reason));
    consumeAttackAction(bodyOverride);
    };
  const auto hold = [&] {
    visual.stopWalkAnim(*this);
    if(!visual.pose().isStanding())
      setAnim(Anim::Idle);
    implTurnToFai(*currentTarget,dt);
    mvAlgo.tick(dt,MoveAlgo::WaitMove);
    };
  if(!meleeCombat || !meleeCombat->aiDodgeTiming) {
    const auto* armor = invent.currentArmor();
    const auto kind = MeleeDodge::kind(armor ? std::optional<MeleeImpact::ArmorClass>(MeleeImpact::armorClass(armor->handle().protection[PROT_EDGE])) :
                                             std::optional<MeleeImpact::ArmorClass>());
    const auto choose = [&](MeleeDodge::Direction dir) -> std::optional<MeleeDodge::Move> {
      for(const auto& candidate:MeleeDodge::plan(kind,MeleeDodge::Stance::OneHand,dir).candidates)
        if(visual.hasAnim(candidate.name))
          return MeleeDodge::Move{candidate.kind,MeleeDodge::Stance::OneHand,dir};
      return {};
      };
    const auto back = choose(MeleeDodge::Direction::Back);
    if(back || (!bodyOverride && (choose(MeleeDodge::Direction::Left) || choose(MeleeDodge::Direction::Right)))) {
      const auto direction = bodyOverride ? MeleeDodge::Direction::Back :
                             MeleeAi::dodgeDirection(float(owner.rules().rand(1u<<24,this))/float(1u<<24));
      auto move = choose(direction);
      if(!move)
        move = back;
      if(move)
        ensureMeleeCombat().aiDodgeTiming = std::make_unique<MeleeAiDodgeTiming>(MeleeAiDodgeTiming{currentTarget,nullptr,0,now,0,0,*move});
      }
    }
  // With no usable clip execute the original jump back in caller, including its price.
  if(!meleeCombat || !meleeCombat->aiDodgeTiming)
    return std::nullopt;
  if(!bodyOverride && !meleeCombat->aiDodgeStreak.allows(now)) {
    skip("streak");
    return true;
    }
  auto& timing = *meleeCombat->aiDodgeTiming;
  if(!allowStaminaAction("dodge",MeleeDodge::cost(timing.move.kind),true)) {
    if(bodyOverride) {
      // P30 falls back immediately; only native AI waits for dodge stamina.
      if(visual.startAnimAndGet(*this,Anim::MoveBack,calcAniComb(),ws,walkMode())) {
        spendStamina("jumpback",MeleeStamina::JumpBackCost);
        implFaiWait(visual.pose().animationTotalTime());
        consumeAttackAction(bodyOverride);
        }
      return true;
      }
    timing.began = 0; // Stamina recovery is not time spent waiting for a swing.
    waitForMeleeStamina(dt);
    return true;
    }
  if(timing.began==0)
    timing.began = now;
  if(!bodyOverride) {
    if(timing.sequence!=nullptr && now-timing.began>=1000) {
      skip("timeout");
      return true;
      }
    const auto swing = currentTarget->visual.pose().nextMeleeContact(now);
    if(!swing && timing.sequence!=nullptr) {
      bool same = false;
      for(const auto& layer:currentTarget->visual.pose().combatLayers(now))
        same |= layer.sequence==timing.sequence && layer.origin==timing.origin;
      if(!same) {
        skip("swing_gone");
        return true;
        }
      }
    if((swing || timing.sequence!=nullptr) && !fightAlgo().isInWRange(*currentTarget,*this,owner.rules())) {
      skip("out_of_reach");
      return true;
      }
    const int talent = hitChance(TALENT_1H);
    if(swing && (timing.sequence!=swing->sequence || timing.origin!=swing->origin)) {
      const double u = (double(owner.rules().rand(1u<<24,this))+.5)/double(1u<<24);
      const double v = (double(owner.rules().rand(1u<<24,this))+.5)/double(1u<<24);
      timing.sequence = swing->sequence;
      timing.origin = swing->origin;
      timing.errorMs = MeleeParry::timingSigmaMs(talent)*float(std::sqrt(-2.*std::log(u))*std::cos(2.*M_PI*v));
      }
    if(swing)
      timing.contact = swing->contact;
    const auto window = MeleeDodge::invulnerability(timing.move.kind);
    const auto start = MeleeAi::dodgeStartMs(timing.origin,timing.contact,float(window.beginMs+window.endMs)*.5f,talent,timing.errorMs);
    if(timing.sequence!=nullptr && now<start) {
      hold();
      return true;
      }
    }
  if(meleeDodge(timing.move.direction)) {
    const auto kind = timing.move.kind==MeleeDodge::Kind::HeavyRoll ? "heavy roll" : MeleeDodge::name(timing.move.kind);
    const std::string description = std::string(MeleeDodge::name(timing.move.direction))+" "+std::string(kind);
    const auto swingMs = now-timing.origin;
    const auto contactMs = timing.contact-timing.origin;
    if(Bench::isActive())
      Bench::note(("melee ai dodge "+std::string(Bench::who(this))+": "+description+
                      (timing.sequence ? " at "+std::to_string(swingMs)+" ms of "+std::string(Bench::who(currentTarget))+"'s swing, contact "+std::to_string(contactMs)+" ms" :
                                         " now, no swing")).c_str());
    if(Bench::bodyTracing())
      Bench::bodyEvent(*this,currentTarget,"ai_dodge",now,
                          "\"direction\":"+Bench::bodyJson(MeleeDodge::name(timing.move.direction))+
                          ",\"dodge_kind\":"+Bench::bodyJson(MeleeDodge::name(timing.move.kind))+
                          ",\"swing\":"+(timing.sequence ? "true" : "false")+
                          ",\"swing_ms\":"+std::to_string(timing.sequence ? swingMs : 0)+
                          ",\"contact_ms\":"+std::to_string(timing.sequence ? contactMs : 0));
    if(!bodyOverride)
      ensureMeleeCombat().aiDodgeStreak.dodged(now);
    implFaiWait(visual.pose().animationTotalTime());
    consumeAttackAction(bodyOverride);
    }
  return true;
  }

bool Npc::implAttackJumpBack(uint64_t dt, FightAlgo::Action act, WeaponState ws,
                             bool bodyOverride, bool dodgeAi, bool jmp) {
  if(isSwim()) {
    consumeAttackAction(bodyOverride);
    return true;
    }
  if(bodyStateMasked()==BS_PARADE) {
    consumeAttackAction(bodyOverride);
    return true;
    }
  if(!fightAlgo().isInFocusAngle(*this, *currentTarget) && !jmp) {
    //NOTE: jump-back is ultimate defence, so better to use it only if npc face player directly
    consumeAttackAction(bodyOverride);
    aiState.loopNextTime = owner.tickCount(); // force ZS_MM_Attack_Loop call
    return true;
    }
  if(dodgeAi && (!bodyOverride || act==FightAlgo::MV_JUMPBACK)) {
    if(const auto r = implAttackAiDodge(dt,act,ws,bodyOverride))
      return *r;
    }
  if(!bodyOverride && (ws==WeaponState::Fist || ws==WeaponState::W1H || ws==WeaponState::W2H) &&
     !isDive() && !allowStaminaAction("jumpback",MeleeStamina::JumpBackCost,true)) {
    waitForMeleeStamina(dt);
    return true;
    }
  if(setAnim(Npc::Anim::MoveBack)) {
    implFaiWait(visual.pose().animationTotalTime());
    consumeAttackAction(bodyOverride);
    }
  return true;
  }

bool Npc::implAttackMove(uint64_t dt, BodyState bs, bool bodyOverride) {
  if(currentTarget->isDown()) {
    if(setAnim(Anim::Idle))
      consumeAttackAction(bodyOverride);
    return true;
    }

  const auto& fa = fightAlgo();
  const bool prGRange = fa.isInGRange(*this, *currentTarget, owner.rules());
  const bool prWRange = fa.isInWRange(*this, *currentTarget, owner.rules());
  const auto prBs     = bs;

  const float distance = qDistTo(*currentTarget);
  const float range    = float(sensesRange());

  if(!prGRange && distance<range*range) {
    // if npc is reasonably far, we can switch to propper pathfinding
    const auto from = collosionCenter(), to = currentTarget->collosionCenter();
    if(owner.physic()->terrainReady(from,to) && owner.physic()->ray(from,to).hasCol) {
      auto near = owner.findWayPoint(currentTarget->position(), [this](const WayPoint &wp) {
        if(!currentTarget->canRayHitPoint(wp.pos))
          return false;
        return true;
        });
      if(near!=nullptr) {
        if(near!=wayPath.last()) {
          wayPath = owner.wayTo(*this,*near);
          go2.set(wayPath.first(), GT_Way);
          go2.nativeCombatTarget = currentTarget;
          }
        return false;
        }
      }
    }

  if(prWRange) {
    //NOTE: bloodfly and other monsters may run to close to player otherwise
    //NOTE2: also for bloodfly we have to use 'hard-stop', to avoid trailing flight
    visual.stopWalkAnim(*this);
    //setAnim(Anim::Idle);
    implTurnToFai(*currentTarget,dt);
    } else {
    if(mvAlgo.checkLastBounce()) {
      if(implTurnToFai(*currentTarget,dt))
        return true;
      }
    setAnim(AnimationSolver::Move);
    go2.set(currentTarget, GT_Enemy);
    go2.nativeCombatTarget = currentTarget;
    mvAlgo.tick(dt, MoveAlgo::FaiMove);
    go2.clear();
    wayPath.clear();
    }

  const bool isGRange = fa.isInGRange(*this, *currentTarget, owner.rules());
  const bool isWRange = fa.isInWRange(*this, *currentTarget, owner.rules());
  const bool isFocus  = fa.isInFocusAngle(*this, *currentTarget, 5.f);

  if((isWRange || (isGRange!=prGRange) || prBs!=bodyStateMasked()) && isFocus) {
    visual.setAnimRotate(*this, 0);
    consumeAttackAction(bodyOverride);
    aiState.loopNextTime = owner.tickCount(); // force ZS_MM_Attack_Loop call
    implAiTick(dt);
    return true;
    }

  implAiTick(dt);
  return true;
  }

bool Npc::implAttack(uint64_t dt, bool bodyOverride, FightAlgo::Action bodyAction) {
  WeaponState ws = WeaponState::NoWeapon;
  BodyState   bs = BS_NONE;
  bool dodgeAi = false, parryAi = false, downTactics = false, targetKnockdown = false, targetStunned = false;
  if(const auto gate = implAttackPreGates(dt,bodyOverride,ws,bs,dodgeAi,parryAi,downTactics,targetKnockdown,targetStunned))
    return *gate;

  if(targetKnockdown || targetStunned) {
    implAttackDownOrStunned(dt,ws,downTactics,parryAi,targetStunned);
    return true;
    }

  const auto act = bodyOverride ? bodyAction : ensureFightAlgo().nextFromQueue(*this,*currentTarget,owner.rules());
  if(act!=FightAlgo::MV_BLOCK && meleeCombat)
    meleeCombat->paradeTiming.reset();

  // NOTE: in original-game, this behaviour seem to be hardcoded
  // test case: wolf jump-back quite often when close, but programmed to jump only if attacked
  // so far promoting wait to jump seem to work best
  const auto& fa = fightAlgo();
  FightAlgo::ResolverState nativeResolution;
  nativeResolution.inCloseup = fa.isInCloseupRange(*this,*currentTarget,owner.rules());
  nativeResolution.focus30 = nativeResolution.inCloseup && fa.isInFocusAngle(*this,*currentTarget);
  const bool jmp = FightAlgo::resolveNative(FightAlgo::MV_WAIT,nativeResolution)==FightAlgo::MV_JUMPBACK;
  const bool jumpBack = act==FightAlgo::MV_JUMPBACK || ((act==FightAlgo::MV_WAIT || act==FightAlgo::MV_TURN) && jmp);
  if(!jumpBack && meleeCombat)
    meleeCombat->aiDodgeTiming.reset();

  // vanilla behavior, required for orcs in G1 orcgraveyard
  if(ws==WeaponState::NoWeapon && isAiQueueEmpty() && canSwitchWeapon()) {
    drawWeaponMelee();
    return true;
    }

  // Recorder labels describe the physical opportunity after all native gates. The pure
  // normalization mirrors the executor below without changing its queue, RNG or decisions.
  auto trajectoryEffective = act;
  if(SimHooks::trajectoryEnabled() && !bodyOverride) {
    // Diagnostic effective primitives follow the native executor even when LOS makes the
    // separate shared policy mask invalid. Hidden geometry never enters capture features.
    auto resolver = nativeResolution;
    resolver.focus5 = fa.isInFocusAngle(*this,*currentTarget,5.f);
    resolver.inWRange = fa.isInWRange(*this,*currentTarget,owner.rules());
    trajectoryEffective = FightAlgo::resolveNative(act,resolver);
    // Native TURN uses the same approach executor as MOVE outside weapon range. Inside
    // range that branch only rotates. Policy TurnToTarget uses TURN2HIT, so labels must
    // describe those physical semantics rather than the native instruction's name.
    if(trajectoryEffective==FightAlgo::MV_MOVE || trajectoryEffective==FightAlgo::MV_TURN) {
      if(!resolver.inWRange) trajectoryEffective = FightAlgo::MV_MOVE;
      else if(!resolver.focus5) trajectoryEffective = FightAlgo::MV_TURN2HIT;
      }
    }
  SimHooks::TrajectoryAttempt trajectory(*this,!bodyOverride,int(act),int(trajectoryEffective),
                                         fa.traceChoiceId(),fa.traceParentInstruction(),fa.traceEntrySerial());

  if(act==FightAlgo::MV_BLOCK)
    return implAttackBlock(dt,ws,parryAi,bodyOverride);
  if(act==FightAlgo::MV_ATTACK || act==FightAlgo::MV_ATTACKL || act==FightAlgo::MV_ATTACKR)
    return implAttackStrike(dt,act,ws,bs,bodyOverride,nativeResolution);
  if(act==FightAlgo::MV_TURN2HIT || act==FightAlgo::MV_STRAFEL || act==FightAlgo::MV_STRAFER || act==FightAlgo::MV_STRAFE_E)
    return implAttackStrafeOrTurn(act,dt,bodyOverride);
  if(jumpBack)
    return implAttackJumpBack(dt,act,ws,bodyOverride,dodgeAi,jmp);
  if(act==FightAlgo::MV_MOVE || act==FightAlgo::MV_TURN)
    return implAttackMove(dt,bs,bodyOverride);
  if(act==FightAlgo::MV_WAIT) {
    implFaiWait(200);
    consumeAttackAction(bodyOverride);
    stopWalkAnimation();
    return true;
    }
  if(act==FightAlgo::MV_WAITLONG) {
    implFaiWait(300);
    consumeAttackAction(bodyOverride);
    stopWalkAnimation();
    return true;
    }
  if(act==FightAlgo::MV_NULL) {
    consumeAttackAction(bodyOverride);
    stopWalkAnimation();
    return true;
    }

  return true;
  }

bool Npc::canFinish(Npc& oth) {
  if(isNonlethalFight(oth))
    return false;
  auto ws = weaponState();
  if(ws!=WeaponState::W1H && ws!=WeaponState::W2H)
    return false;

  if(!oth.isUnconscious())
    return false;

  if(!fightAlgo().isInFinishRange(*this,oth,owner.rules()))
    return false;
  return true;
  }

bool Npc::doAttack(Anim anim, BodyState bs) {
  if(isMeleeCharging())
    return false;
  if(isLiveRagdollFall())
    return false;
  if(!allowMeleeStunAction(bs==BS_PARADE ? "parade" : "attack"))
    return false;
  if(bs==BS_PARADE && Settings::physicsFlags().meleeParry && !allowStaminaAction("parade",0.f))
    return false;
  const auto weaponSt = weaponState();
  const bool costsStamina = hasStamina() && bs==BS_HIT &&
                           (weaponSt==WeaponState::Fist || weaponSt==WeaponState::W1H || weaponSt==WeaponState::W2H) &&
                           !(anim==Anim::AttackFinish && currentTarget!=nullptr && canFinish(*currentTarget));
  if(costsStamina && !allowStaminaAction("attack",meleeAttackCost()))
    return false;
  // Pose accepts a repeated request for an already playing layer too. Only a new
  // layer or combo segment pays, never a repeated input within the same swing.
  const auto staminaBefore = costsStamina ? meleeStaminaIdentity(visual.pose(),owner.tickCount()) : std::string();
  const bool trace = Bench::bodyTracing() && currentTarget!=nullptr;
  const auto before = trace ? combatPoseIdentity() : std::string();
  const auto result = [&](bool accepted) {
    if(accepted && isUsingItemInHand())
      interruptItemUse(bs==BS_PARADE ? "parade" : "attack");
    if(accepted && (bs==BS_HIT || bs==BS_PARADE) && meleeCombat)
      meleeCombat->aiDodgeStreak.reset();
    if(accepted && costsStamina && staminaBefore!=meleeStaminaIdentity(visual.pose(),owner.tickCount()))
      spendStamina("attack",meleeAttackCost());
    if(accepted && bs==BS_PARADE)
      tickMeleeParry();
    BodyObservations::noteEvent(*this,currentTarget,accepted ? "animation_accepted" : "animation_rejected",owner.tickCount());
    if(trace)
      traceCombatAttempt(anim,accepted,before,"do_attack");
    return accepted;
    };
  if(weaponSt==WeaponState::NoWeapon || weaponSt==WeaponState::Mage)
    return result(false);

  if(mvAlgo.isSwim())
    return result(false);

  if(bs==BS_PARADE && hasState(BS_PARADE))
    return result(false);

  const auto wlk = walkMode();
  visual.setAnimRotate(*this,0);
  // A blow at one lying in a knockdown is the original's chop from above (T_1HSFINISH,
  // T_2HSFINISH): the swings at standing height pass over a body on the ground. The blade
  // decides the hit and the damage as for any blow; only the unconscious are finished off.
  if(isMeleeDownStrike(anim,weaponSt))
    if(visual.continueCombo(*this,Anim::AttackFinish,bs,weaponSt,wlk)!=nullptr) {
      ensureMeleeCombat().downStrike = true;
      return result(true);
      }
  if(auto sq = visual.continueCombo(*this,anim,bs,weaponSt,wlk)) {
    (void)sq;
    // implAniWait(uint64_t(sq->atkTotalTime(visual.comboLength())+1));
    return result(true);
    }
  return result(false);
  }

void Npc::fistShoot() {
  doAttack(Anim::Attack,BS_HIT);
  }

bool Npc::blockFist() {
  if(isLiveRagdollFall())
    return false;
  auto weaponSt=weaponState();
  if(weaponSt!=WeaponState::Fist)
    return false;
  visual.setAnimRotate(*this,0);
  return setAnim(Anim::AttackBlock);
  }

bool Npc::isFinishSequence(const Animation::Sequence& seq) {
  return seq.name=="T_1HSFINISH" || seq.name=="T_2HSFINISH";
  }

bool Npc::isMeleeDownStrike(Anim anim, WeaponState ws) const {
  // lying, not yet rising: one who gets up is met by the ordinary blows at his height
  if(!Settings::physicsFlags().meleePhysicsHits || currentTarget==nullptr || !currentTarget->isMeleeKnockedDown() ||
     (currentTarget->meleeCombat && currentTarget->meleeCombat->riseTick!=0))
    return false;
  if(ws!=WeaponState::W1H && ws!=WeaponState::W2H)
    return false;
  if(anim!=Anim::Attack && anim!=Anim::AttackL && anim!=Anim::AttackR)
    return false;
  return fightAlgo().isInFinishRange(*this,*currentTarget,owner.rules());
  }

bool Npc::finishingMove() {
  if(currentTarget==nullptr || !canFinish(*currentTarget))
    return false;

  if(doAttack(Anim::AttackFinish,BS_HIT)) {
    currentTarget->mutableHandle().attribute[ATR_HITPOINTS] = 0;
    currentTarget->checkHealth(true,false);
    owner.sendPassivePerc(*this,*this,*currentTarget,PERC_ASSESSMURDER);
    return true;
    }
  return false;
  }

void Npc::swingSword() {
  auto active=invent.activeWeapon();
  if(active==nullptr)
    return;
  doAttack(Anim::Attack,BS_HIT);
  }

bool Npc::swingSwordL() {
  auto active=invent.activeWeapon();
  if(active==nullptr)
    return false;
  return doAttack(Anim::AttackL,BS_HIT);
  }

bool Npc::swingSwordR() {
  auto active=invent.activeWeapon();
  if(active==nullptr)
    return false;
  return doAttack(Anim::AttackR,BS_HIT);
  }

bool Npc::blockSword() {
  auto active=invent.activeWeapon();
  if(active==nullptr)
    return false;
  return doAttack(Anim::AttackBlock,BS_PARADE);
  // return setAnimAngGet(Anim::AttackBlock,calcAniComb())!=nullptr;
  }
