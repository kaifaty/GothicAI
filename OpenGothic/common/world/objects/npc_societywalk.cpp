#include "npc.h"

#include "game/bodycontroller.h"
#include "game/npckeys.h"
#include "world/world.h"

bool Npc::societyWalkReady() const {
  if(societySleeping || go2.flag!=GT_Way || go2.npc!=nullptr || go2.wp==nullptr || wayPath.first()==nullptr ||
     simpleMovement.edgeTo!=go2.wp || simpleMovement.ground==nullptr ||
     !simpleMovement.active || !usesSimplifiedMovement() || !isHuman() ||
     aiPolicy!=NpcProcessPolicy::AiFar2 || isDown() || isInAir() || isExternalControl() ||
     currentInteract!=nullptr || mvAlgo.state()!=MoveAlgo::Run || !simpleMovement.body)
    return false;
  if(*simpleMovement.body!=BS_RUN && *simpleMovement.body!=BS_WALK)
    return false;
  const auto* point = go2.wp;
  if(!point->isConnected() || point->isGuarded() || point->isFreePoint() || point->ladder!=nullptr ||
     aiQueue.size()!=0 || aiQueueOverlay.size()!=0)
    return false;
  const auto to = point->groundPos-position();
  // Return to the full tick even if X/Z reached the vertex before its height.
  if(to.x*to.x+to.z*to.z<=.01f*.01f)
    return false;
  const auto gameNow = owner.time();
  if(!aiState.started || aiState.eTime<=gameNow ||
     (activityEvents.activity!=nullptr && (activityEvents.deadline<=gameNow ||
       activityEvents.retry || activityEvents.restart)))
    return false;

  const auto now = owner.tickCount();
  // Exclude work that can interrupt the step or call into game scripts.
  if(waitTime>=now || nativeBodyAction() ||
     currentLookAt!=nullptr || currentLookAtNpc!=nullptr || itemUse.item!=0 || foodPool.remaining!=0 ||
     castLevel!=CS_NoCast || peeStream || spellFrozen() || spellWhirling() ||
     physicsNoiseUntil!=0 || physicsInvestigationUntil!=0 || nonlethalTarget!=size_t(-1) ||
     bodyImpactWindow.speed!=0.f || bodyImpactSpellFlight || isLiveRagdollFall() ||
     meleePosture.value!=0.f || meleeStunUntil!=0 || meleeParadeOrigin ||
     meleeChargePhase!=ChargePhase::None || meleeAiSpecial!=MeleeAi::Special::None ||
     BodyController::owns(*this) || NpcKeys::enabled(*this) || bodySuspended())
    return false;

  // Ground sound tags are handled unchanged below. Other events or transitions
  // can change the route before the native movement section is reached.
  const auto& pose = visual.pose();
  if(!pose.hasAnim())
    return false;
  for(size_t i=0; i<pose.logicalLayerCount(); ++i) {
    const auto layer = pose.logicalLayer(i);
    const auto& data = pose.seqData(layer.sequence);
    if(layer.sequence->animCls!=Animation::Loop ||
       !data.events.empty() || !data.mmStartAni.empty())
      return false;
    }

  const auto& attr = hnpc->attribute;
  return (attr[ATR_REGENERATEHP]==0 || (attr[ATR_REGENERATEHP]>0 && attr[ATR_HITPOINTS]==attr[ATR_HITPOINTSMAX])) &&
         (attr[ATR_REGENERATEMANA]==0 || (attr[ATR_REGENERATEMANA]>0 && attr[ATR_MANA]==attr[ATR_MANAMAX]));
  }

void Npc::holdSocietyWalk() {
  if(societyWalkOwnedValue)
    return;
  societyWalkOwnedValue = true;
  societyWalkPoseClock = owner.npcAnimationClock();
  // The query capsule and logical animation clocks stay live. Only the solved
  // native pose is dormant while the confirmed edge needs no full Npc::tick.
  societyPoseSuspended = canPauseDistantPose(0);
  owner.noteNpcCellChange(*this);
  owner.noteSocietyWalkDispatch(*this,true);
  }

void Npc::releaseSocietyWalk() {
  if(!societyWalkOwnedValue)
    return;
  if(walkInterval)
    owner.finishWalkInterval(*this);
  societyWalkOwnedValue = false;
  simTickState.walkScheduled = false;
  if(societyPoseSuspended) {
    societyPoseSuspended = false;
    const auto elapsed = owner.npcAnimationClock()-societyWalkPoseClock;
    if(elapsed>0)
      deferSocietyAnimation(elapsed);
    }
  owner.noteNpcCellChange(*this);
  owner.noteSocietyWalkDispatch(*this,false);
  }

void Npc::stepSocietyWalk(uint64_t dt) {
  if(tickBenchOverride(dt))
    return;
  struct ApplyGuard final {
    Npc& npc;
    explicit ApplyGuard(Npc& npc):npc(npc) { npc.societyWalkApplying = true; }
    ~ApplyGuard() { npc.societyWalkApplying = false; }
    } apply(*this);
  // Use the same clock and local presentation work as the native tick. No
  // state Loop, overlay command, point reservation or arrival runs in this step.
  updateQuiver();
  updateSimpleMovement();
  NpcLogicalState::Tick logicalTick(*this,dt);
  foodPoolTick = owner.tickCount();
  if(meleeStunUntil!=0 || meleeParadeTiming || meleeParadeOrigin || weaponState()!=WeaponState::NoWeapon)
    tickMeleeParry();
  tickMeleeStamina();
  meleeShadowSuspended = false;
  headInput.reset();
  if(meleeKnockdown || meleePosture.value!=0.f || meleePosture.lastHitMs!=0)
    tickMeleePosture(dt);
  tickAnimationTags();
  if(peeStream)
    tickPeeStream();
  if(aiPolicy<=NpcProcessPolicy::AiNormal || speechLeft()!=0 || visual.needsFarFaceTick(*this,owner.tickCount())) {
    visual.updateMouth(*this,dt);
    visual.updateGestures(*this,dt);
    if(aiPolicy<=NpcProcessPolicy::AiNormal || this==EyeBlink::probeNpc)
      visual.updateBlink(*this,dt);
    }
  if(aiPolicy==NpcProcessPolicy::AiFar2) {
    if(attention.target()!=nullptr)
      attention.clear();
    } else if(owner.tickCount()>=attention.nextCheckTime() && visual.hasGaze()) {
    attention.tick(*this,owner);
    }
  if(ranged && !ranged->archAi.idle())
    ranged->archAi.tick(*this,dt);
  if(aniWaitTime==logicalBody.nativeWaitEnd)
    logicalBody.waitReleased(owner.tickCount());
  if(visual.hasGaze())
    implHeadBack(dt);
  meleeAiDodgeTiming.reset();
  advanceSimpleEdge(dt,go2.wp->groundPos);
  }
