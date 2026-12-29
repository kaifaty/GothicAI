#include "npc.h"

#include <algorithm>
#include <limits>

#include "asset/activitydefinitions.h"
#include "game/gamerules.h"
#include "game/bodycontroller.h"
#include "game/gamehost.h"
#include "game/npckeys.h"
#include "world/objects/interactive.h"
#include "world/waymatrix.h"
#include "world/world.h"

bool Npc::startQueuedState(const AiQueue::AiAction& act) {
  // Preserve the routine end time for transitions such as ZS_GotoBed -> ZS_Sleep.
  if(!startState(act.func,act.s0,aiState.eTime,act.i0==0))
    return false;
  setOther(act.target);
  setVictim(act.victim);
  return true;
  }

bool Npc::startState(ScriptFn id, std::string_view wp) {
  return startState(id,wp,gtime::endOfTime(),false);
  }

bool Npc::startState(ScriptFn id, std::string_view wp, gtime endTime, bool noFinalize) {
  if(!id.isValid())
    return false;
  if(BodyController::owns(*this)) {
    const std::string bodyDeferredWp(wp);
    BodyController::deferNative(*this,[this,id,bodyDeferredWp,endTime,noFinalize] {
      startState(id,bodyDeferredWp,endTime,noFinalize);
      });
    return true;
    }

  const std::string ownedWp(wp);
  wakeSociety();
  if(aiState.funcIni==id) {
    if(!noFinalize) {
      // NOTE: B_AssessQuietSound can cause soft-lock on npc without this
      aiState.started = false;
      }
    if(!ownedWp.empty())
      setWaypointName(ownedWp);
    return true;
    }

  const bool wasDead = isDead();
  clearAiQueue();
  // The last point commands have drained. A new row at the same post inherits its lock.
  if(aiState.funcIni.isValid() || !activityEvents.activity || aiPrevState!=id || ownedWp!=waypointName())
    clearState(noFinalize);
  if(!ownedWp.empty())
    setWaypointName(ownedWp);

  // ZS_GotoBed -> ZS_Sleep relie on clean state
  clearPerceptions();

  if(ownedWp=="TOT" && aiPolicy!=NpcProcessPolicy::Player && aiPolicy!=NpcProcessPolicy::AiNormal) {
    // workaround for Pedro removal script
    auto& point = owner.deadPoint();
    attachToPoint(nullptr);
    setPosition(point.position());
    }

  auto& st = owner.rules().aiState(id);
  if(isPlayer() && !isPlayerEnabledState(st)) {
    // disable for now, as it causes infinite lock in freeze state
    // https://github.com/Try/OpenGothic/issues/906
    // extra 'aiStandup' to avoid issue with B_StopMagicFreeze
    aiPush(AiQueue::aiStandup());
    return false;
    }

  aiState.started      = false;
  aiState.funcIni      = st.funcIni;
  aiState.funcLoop     = st.funcLoop;
  aiState.funcEnd      = st.funcEnd;
  aiState.sTime        = owner.tickCount();
  aiState.eTime        = endTime;
  aiState.loopNextTime = owner.tickCount();
  aiState.hint         = st.name();
  refreshAiStateStatus();
  if(hasRestingBodyActivity())
    owner.noteNpcCellChange(*this);
  if(bodyBlood && bodyBlood->trace.id!=0 && !bodyBlood->traceEntered && isDead())
    bodyBlood->traceEntered = true; // a deferred ZS_Dead has started: a later death is a new one
  if(!wasDead && isDead() && GameHost::inst().loadState()==GameHost::LoadState::Idle)
    GameHost::inst().emitNpcDied(*this,lastHit);
  return true;
  }

void Npc::setBodyTrace(BodyTrace trace) {
  if(trace.id==0 && !bodyBlood)
    return;
  auto& bb = ensureBodyBlood();
  bb.trace        = std::move(trace);
  bb.traceEntered = bb.trace.id!=0 && isDead();
  }

void Npc::clearState(bool noFinalize) {
  finishState(noFinalize,ActivityEvents::Interrupted);
  }

void Npc::finishState(bool noFinalize, uint16_t reason) {
  if(BodyController::deferNative(*this,[this,noFinalize,reason] { finishState(noFinalize,reason); })) return;
  if(walkInterval)
    wakeSociety();
  monsterRestSleeping = false;
  resumeBody();
  stopActivityEvents(reason);
  if(aiState.funcIni.isValid() && aiState.started) {
    if(!noFinalize)
      owner.rules().invokeState(this,currentOther,currentVictim,aiState.funcEnd);  // cleanup
    aiPrevState = aiState.funcIni;
    invent.putState(*this,0,0);
    visual.stopItemStateAnim(*this);
    }
  const bool mightStopResting = hasRestingBodyActivity();
  aiState = AiState();
  refreshAiStateStatus();
  if(mightStopResting)
    owner.noteNpcCellChange(*this);
  }

bool Npc::isPlayerEnabledState(const ::AiState& st) const {
  // allowed player states are hard-coded
  // https://forum.worldofplayers.de/forum/threads/1533803-G1-AI_StartState-hardcoded-ZS-states-for-Player?p=26034737&viewfull=1#post26034737

  return owner.rules().aiStateTraits(st.funcIni).has(AiStateTraits::PlayerAllowed);
  }

int Npc::invokeRoutine(ScriptFn function) {
  // A state alone is not provenance: a perception or a bridge command can append
  // story actions while ZS_ATTACK is active. Mark only this state's own callbacks.
  struct Restore final {
    Npc*& slot;
    Npc* previous;
    ~Restore() { slot=previous; }
    } restore{nativeCombatQueueTarget,nativeCombatQueueTarget};
  nativeCombatQueueTarget=aiState.traits.kind==AiStateTraits::Kind::Attack &&
                          (function==aiState.funcIni || function==aiState.funcLoop) ? currentTarget : nullptr;
  return owner.rules().invokeState(this,currentOther,currentVictim,function);
  }

void Npc::runStateInit() {
  aiState.started      = true;
  aiState.loopNextTime = owner.tickCount();
  // WA: for gothic1 dialogs
  perceptionNextTime   = owner.tickCount();
  // The commands of an activity by events' Init are its own: it can take them back (world/activityevents.h).
  const auto* activity = owner.rules().eventActivity(aiState.funcIni);
  stopActivityEvents(0);
  activityCommands = activity!=nullptr;
  const ScriptFn startedInit = aiState.funcIni;
  const int initResult = invokeRoutine(aiState.funcIni);
  activityCommands = false;
  if(initResult >= 0 && aiState.funcIni == startedInit)
    startActivityEvents(activity);
  }

bool Npc::supportsSocietyActivity(const ActivityEvents::Record& activity) {
  using Form = ActivityDefinitions::PointActivity::Form;
  if(const auto* point = activity.point)
    return point->timed() || point->form==Form::Campfire;
  return activity.mob!=nullptr;
  }

bool Npc::societyFurnitureHold() const {
  const auto* record = activityEvents.activity;
  const auto* mob = record!=nullptr ? record->mob : nullptr;
  if(mob==nullptr || activityEvents.stage!=ActivityEvents::Stage::Hold ||
     mob->loopResult!=LOOP_CONTINUE || currentInteract==nullptr ||
     !currentInteract->checkMobName(mob->scheme) || currentInteract->stateId()!=mob->useState)
    return false;
  if(ActivityDefinitions::mobInitChecksBody(aiState.hint))
    return settledFurniturePose();
  return currentInteract->hasSettledUser(*this);
  }

bool Npc::isSettledSleep() const {
  const std::string_view state = aiState.hint;
  return (state=="ZS_SLEEP" || state=="ZS_SLEEP_DEEP") &&
         bodyStateMasked()==BS_LIE && settledFurniturePose();
  }

const WayPoint* Npc::societyWaitingPoint() const {
  return currentRoutine().point;
  }

std::string_view Npc::societyRoutineBlocker(std::string_view state, bool groupPilot, bool wide) const {
  return societyRoutineBlocker(state,groupPilot,wide,nullptr,std::nullopt);
  }

std::string_view Npc::societyRoutineBlocker(std::string_view state, bool groupPilot, bool wide,
                                            const WayPoint* routinePoint, std::optional<bool> furnitureHold) const {
  using Stage = ActivityEvents::Stage;
  using Form = ActivityDefinitions::PointActivity::Form;
  const auto now = owner.time();
  if(state.empty() || std::string_view(aiState.hint)!=state)
    return "native_state_name";
  const auto* record = activityEvents.activity;
  const auto* point = record!=nullptr ? record->point : nullptr;
  const bool guardedPost = state=="ZS_STAND_GUARDING";
  const bool waiting = activityEvents.stage==Stage::Wait && (wide || (groupPilot && guardedPost));
  if(activityEvents.stage!=Stage::Hold && !waiting)
    return "native_activity_stage";
  if(!aiState.started || activityEvents.init!=aiState.funcIni.ptr ||
     activityEvents.pending!=0 || activityEvents.awaitQueue || activityEvents.retry || activityEvents.restart)
    return "native_activity_pending";
  if(!(now<activityEvents.deadline) || !(now<aiState.eTime))
    return "native_deadline";
  if((hnpc->type!=NpcType::AMBIENT && !((wide || (groupPilot && guardedPost)) && hnpc->type==NpcType::MAIN)) ||
     !isHuman() || isDead())
    return "native_actor_type";
  if(isExternalControl())
    return "native_external_control";
  if(weaponState()!=WeaponState::NoWeapon)
    return "native_weapon";
  if(currentTarget!=nullptr)
    return "native_target";
  if(!go2.empty())
    return "native_navigation";
  if(isAiBusy() || hasAiQueueOverlay())
    return "native_ai_busy";
  if(!outputPipe->isFinished())
    return "native_output";
  const bool furniture = furnitureHold ? *furnitureHold : (wide && owner.persistentIdleEnabled() && societyFurnitureHold());
  const bool campfireHold = wide && !waiting && point!=nullptr && point->form==Form::Campfire;
  if(wide && (record==nullptr || !supportsSocietyActivity(*record) || (bodySuspended() && !restingBodySuspended())))
    return "native_activity_type";
  if(wide && !furniture && (waiting ? record->mob!=nullptr && record->mob->timer :
                            point==nullptr || (!point->timed() && !campfireHold)))
    return "native_activity_type";
  if(isInAir())
    return "native_body_state";
  if(!furniture) {
    const auto body = bodyStateMasked();
    // The stock standing poses can carry no body-state tag.
    const bool idle = body==BS_NONE && !isFalling() && visual.pose().isInAnim(guardedPost ? "S_HGUARD" : "S_LGUARD");
    const bool seatedCampfire = campfireHold && body==BS_SIT && animProgress("S_SIT")>=0;
    if(!seatedCampfire && body!=BS_STAND && !idle)
      return "native_body_state";
    }
  if(animationLodPinned(furniture) || (furniture && !canPauseDistantPose(0)))
    return "native_pose_pinned";
  if(furniture) {
    const auto* anchor = routinePoint!=nullptr ? routinePoint : societyWaitingPoint();
    if(!usesGraphMovement() || anchor==nullptr ||
       qDistTo(*currentInteract)>MAX_AI_USE_DISTANCE*MAX_AI_USE_DISTANCE)
      return "native_furniture_anchor";
    } else if(wide && waiting) {
    // Place-release events still arrive through the native wait registration.
    const auto* anchor = routinePoint!=nullptr ? routinePoint : societyWaitingPoint();
    constexpr auto reach = WayMatrix::distanceThreshold;
    if(anchor==nullptr || qDistTo(anchor)>reach*reach)
      return "native_wait_anchor";
    } else {
    const bool needsFreePoint = !waiting && (guardedPost || (wide && point!=nullptr &&
                                (point->form==Form::ArmsCrossed || point->form==Form::Campfire)));
    if(currentFp==nullptr || currentFpLock.point()!=currentFp || currentFp->isFreePoint()!=needsFreePoint)
      return "native_waypoint_lock";
    if(needsFreePoint && (!currentFp->isGuarded() || currentFp->useCounter()!=1 ||
                         (wide && (point==nullptr || !isOnFreePoint(point->point)))))
      return "native_guard_lock";
    }
  return {};
  }

bool Npc::trySocietyEarlyTick(bool standalone) {
  const auto* activity = activityEvents.activity;
  if(activity==nullptr)
    return false;
  const auto& rows = routineRows();
  if(standalone &&
     ((activityEvents.stage!=ActivityEvents::Stage::Hold && activityEvents.stage!=ActivityEvents::Stage::Wait) ||
      currentTarget!=nullptr || !go2.empty() || !aiState.started ||
      activityEvents.pending!=0 || activityEvents.awaitQueue || activityEvents.retry || activityEvents.restart ||
      rows.empty() || !aiState.funcLoop.isValid()))
    return false;
  const auto now = owner.tickCount();
  const bool loopDue = aiState.loopNextTime<=now;
  const auto* point = activity->point;
  if(point!=nullptr && point->timed() &&
     (loopDue || point->form==ActivityDefinitions::PointActivity::Form::Guard) && pointGestureDue())
    return false;
  if(activity->mob!=nullptr && activity->mob->timer && loopDue && mobGestureDue())
    return false;

  // Let the native tick finish any work that precedes an otherwise idle routine.
  if(waitTime>=now || BodyController::owns(*this) || NpcKeys::enabled(*this) ||
     simpleMovement.active!=usesGraphMovement() || mvAlgo.state()!=MoveAlgo::Run ||
     needsLayerPoseUpdate() || visual.pose().hasLayerTickWork() ||
     currentLookAt!=nullptr || currentLookAtNpc!=nullptr ||
     hasPendingItemUse() || hasActiveFoodPool() || castLevel!=CS_NoCast || peeStream ||
     physicsNoiseUntilTime()!=0 || isPhysicsInvestigating() ||
     hasBodyImpactPending() || isLiveRagdollFall() ||
     hasMeleePostureValue() || isMeleeStunned() || hasMeleeChargeActive() ||
     hasMeleeAiSpecial())
    return false;

  const auto& attributes = hnpc->attribute;
  if(attributes[ATR_REGENERATEHP]<0 || attributes[ATR_REGENERATEMANA]<0 ||
     (attributes[ATR_REGENERATEHP]>0 && attributes[ATR_HITPOINTS]<attributes[ATR_HITPOINTSMAX]) ||
     (attributes[ATR_REGENERATEMANA]>0 && attributes[ATR_MANA]<attributes[ATR_MANAMAX]) ||
     hasActiveStaminaDrain())
    return false;

  if(currentInteract!=nullptr && owner.isInSfxRange(position())) {
    const auto& pose = visual.pose();
    for(size_t i=0; i<pose.logicalLayerCount(); ++i)
      if(!pose.seqData(pose.logicalLayer(i).sequence).sfx.empty())
        return false;
    }

  if(standalone) {
    if(nonlethalTarget!=size_t(-1) || aniWaitTime>=now || outWaitTime>now || !visual.pose().hasAnim() ||
       weaponState()!=WeaponState::NoWeapon || !isHuman() || isDead() ||
       (hnpc->type!=NpcType::AMBIENT && hnpc->type!=NpcType::MAIN) || isExternalControl() ||
       isAiBusy() || hasAiQueueOverlay() || !outputPipe->isFinished())
      return false;
    const bool furnHold = currentInteract!=nullptr && societyFurnitureHold();
    if(currentInteract!=nullptr && !furnHold)
      return false;
    const auto& r = currentRoutine();
    if(!r.callback.isValid() || r.callback.ptr!=aiState.funcIni.ptr || r.point==nullptr ||
       r.wayPointName()!=waypointName())
      return false;
    const bool wideFurniture = furnHold && owner.persistentIdleEnabled();
    if(!societyRoutineBlocker(aiState.hint,true,true,r.point,wideFurniture).empty())
      return false;
    const auto vis = owner.societyVisibilityBlocker(*this);
    if(!vis.empty()) {
      if(vis=="camera_visible")
        noteFarIdleVisible();
      return false;
      }
    } else if(!owner.societyHoldsRoutine(*this,{})) {
    return false;
    }
  if(loopDue)
    aiState.loopNextTime = now + perceptionTimeClampt();
  // These cursors normally advance even when there are no events or healing.
  lastEventTime = now;
  syncFoodPoolTick(now);
  headInput.reset();
  if(!standalone)
    owner.recordSocietyEarlyTick(*this);
  return true;
  }

bool Npc::tryFarNativeIdle(uint64_t& nextActionMs) {
  if(isMonster() || isPlayer() || aiPolicy!=NpcProcessPolicy::AiFar2 ||
     activityEvents.activity!=nullptr || !aiState.started ||
     !aiState.funcIni.isValid() || !aiState.funcLoop.isValid() ||
     currentTarget!=nullptr || !go2.empty() ||
     aiQueue.size()!=0 || hasAiQueueOverlay() || externalCtrl ||
     isDead() || isDown() || isInAir() || hasNativeCombatActivity() ||
     weaponState()!=WeaponState::NoWeapon || !outputPipe->isFinished())
    return false;

  using Kind = AiStateTraits::Kind;
  if(aiState.traits.kind!=Kind::Sleep && aiState.traits.kind!=Kind::Bandit &&
     aiState.traits.kind!=Kind::GuardPassage && aiState.traits.kind!=Kind::Smalltalk)
    return false;

  const auto body = bodyStateMasked();
  bool settled = false;
  bool sleepBed = false;
  nextActionMs = std::numeric_limits<uint64_t>::max();
  switch(aiState.traits.kind) {
    case Kind::Sleep:
      sleepBed = isSettledSleep();
      settled  = sleepBed;
      break;
    case Kind::Bandit:
      if(currentInteract==nullptr && aivar(19)==0) {
        if(body==BS_SIT) {
          settled = true;
          }
        else if(body==BS_STAND || isStanding() || (body==BS_NONE && !isFalling() && visual.pose().isInAnim("S_HGUARD"))) {
          settled = true;
          nextActionMs = 6000;
          }
        }
      break;
    case Kind::GuardPassage:
      if(currentInteract==nullptr && (body==BS_STAND || isStanding())) {
        settled = true;
        nextActionMs = 3000;
        }
      break;
    case Kind::Smalltalk:
      if(currentInteract==nullptr && isOnFreePoint("SMALLTALK") && (body==BS_STAND || isStanding())) {
        settled = true;
        nextActionMs = 8000;
        }
      break;
    default:
      break;
    }
  if(!settled)
    return false;

  const auto now = owner.tickCount();
  const bool loopDue = aiState.loopNextTime<=now;
  if(loopDue && nextActionMs<std::numeric_limits<uint64_t>::max() &&
     now>=aiState.sTime && (now-aiState.sTime)>=nextActionMs)
    return false;

  if(waitTime>=now || aniWaitTime>=now || outWaitTime>now || nonlethalTarget!=size_t(-1) ||
     BodyController::owns(*this) || NpcKeys::enabled(*this) ||
     simpleMovement.active!=usesGraphMovement() || mvAlgo.state()!=MoveAlgo::Run ||
     !visual.pose().hasAnim() || needsLayerPoseUpdate() || visual.pose().hasLayerTickWork() ||
     currentLookAt!=nullptr || currentLookAtNpc!=nullptr ||
     hasPendingItemUse() || hasActiveFoodPool() || castLevel!=CS_NoCast || peeStream ||
     physicsNoiseUntilTime()!=0 || isPhysicsInvestigating() ||
     hasBodyImpactPending() || isLiveRagdollFall() ||
     hasMeleePostureValue() || isMeleeStunned() || hasMeleeChargeActive() ||
     hasMeleeAiSpecial())
    return false;

  if(meleeCombat && !meleeCombat->recentHits.empty() && now-meleeCombat->recentHits.back().second<=NpcSimTick::MaxPeriodMs)
    return false;

  if(animationLodPinned(sleepBed) || (sleepBed && !canPauseDistantPose(0)))
    return false;

  const auto& attributes = hnpc->attribute;
  if(attributes[ATR_REGENERATEHP]<0 || attributes[ATR_REGENERATEMANA]<0 ||
     (attributes[ATR_REGENERATEHP]>0 && attributes[ATR_HITPOINTS]<attributes[ATR_HITPOINTSMAX]) ||
     (attributes[ATR_REGENERATEMANA]>0 && attributes[ATR_MANA]<attributes[ATR_MANAMAX]) ||
     hasActiveStaminaDrain())
    return false;

  const auto gameNow = owner.time();
  if(!(gameNow<aiState.eTime))
    return false;

  const auto vis = owner.societyVisibilityBlocker(*this);
  if(!vis.empty()) {
    if(vis=="camera_visible")
      noteFarIdleVisible();
    return false;
    }

  if(loopDue)
    aiState.loopNextTime = now + perceptionTimeClampt();
  lastEventTime = now;
  syncFoodPoolTick(now);
  headInput.reset();
  return true;
  }

bool Npc::tryFarMonsterSleep(gtime& windowEnd) {
  if(!isMonster() || aiPolicy!=NpcProcessPolicy::AiFar2 || !routineRows().empty() ||
     activityEvents.activity!=nullptr || !aiState.started || !aiState.funcIni.isValid() || !aiState.funcLoop.isValid() ||
     currentTarget!=nullptr || currentInteract!=nullptr || !go2.empty() ||
     aiQueue.size()!=0 || hasAiQueueOverlay() || externalCtrl ||
     isDead() || isDown() || isInAir() || hasNativeCombatActivity() || !outputPipe->isFinished())
    return false;

  using Kind = AiStateTraits::Kind;
  if(aiState.traits.kind!=Kind::MmRoam && aiState.traits.kind!=Kind::MmWusel &&
     aiState.traits.kind!=Kind::MmRest && aiState.traits.kind!=Kind::MmEatGround &&
     aiState.traits.kind!=Kind::MmSleep && aiState.traits.kind!=Kind::MmOrcSit &&
     aiState.traits.kind!=Kind::GolemDown)
    return false;

  const auto body = bodyStateMasked();
  bool settled = false;
  const bool dormantGolem = aiState.traits.kind==Kind::GolemDown;
  switch(aiState.traits.kind) {
    case Kind::MmRoam:
    case Kind::MmWusel:
      settled = isStanding();
      break;
    case Kind::MmRest:
      settled = aivar(19)==0 && isStanding();
      break;
    case Kind::MmEatGround:
      settled = isStanding() || visual.pose().isInAnim("S_EAT");
      break;
    case Kind::MmSleep:
      settled = body==BS_LIE && visual.pose().isInAnim("S_SLEEP");
      break;
    case Kind::MmOrcSit:
      settled = aivar(19)==0 && body==BS_SIT;
      break;
    case Kind::GolemDown:
      settled = aivar(19)==0;
      break;
    default:
      break;
    }
  if(!settled)
    return false;

  const auto now = owner.tickCount();
  if(waitTime>=now || aniWaitTime>=now || outWaitTime>now || nonlethalTarget!=size_t(-1) ||
     BodyController::owns(*this) || NpcKeys::enabled(*this) || mvAlgo.state()!=MoveAlgo::Run ||
     !visual.pose().hasAnim() || needsLayerPoseUpdate() || visual.pose().hasLayerTickWork() ||
     currentLookAt!=nullptr || currentLookAtNpc!=nullptr ||
     hasPendingItemUse() || hasActiveFoodPool() || castLevel!=CS_NoCast || peeStream ||
     physicsNoiseUntilTime()!=0 || isPhysicsInvestigating() ||
     hasBodyImpactPending() || isLiveRagdollFall() ||
     hasMeleePostureValue() || isMeleeStunned() || hasMeleeChargeActive() ||
     hasMeleeAiSpecial())
    return false;

  if(meleeCombat && !meleeCombat->recentHits.empty() && now-meleeCombat->recentHits.back().second<=NpcSimTick::MaxPeriodMs)
    return false;

  const auto& attributes = hnpc->attribute;
  if(attributes[ATR_REGENERATEHP]<0 || attributes[ATR_REGENERATEMANA]<0 ||
     (attributes[ATR_REGENERATEHP]>0 && attributes[ATR_HITPOINTS]<attributes[ATR_HITPOINTSMAX]) ||
     (attributes[ATR_REGENERATEMANA]>0 && attributes[ATR_MANA]<attributes[ATR_MANAMAX]) ||
     hasActiveStaminaDrain())
    return false;

  const auto gameNow = owner.time();
  const auto end = dormantGolem ? std::optional<gtime>(aiState.eTime)
                                : owner.rules().monsterRoutineWindowEnd(*this,aiState.funcLoop,gameNow);
  if(!end || !(gameNow<*end) || !(gameNow<aiState.eTime))
    return false;

  const auto vis = owner.societyVisibilityBlocker(*this);
  if(!vis.empty()) {
    if(vis=="camera_visible")
      noteFarIdleVisible();
    return false;
    }

  lastEventTime = now;
  syncFoodPoolTick(now);
  headInput.reset();
  windowEnd = std::min(aiState.eTime,*end);
  return true;
  }

bool Npc::canSleepMonsterRest() const {
  // The stock Loop and row end share the perception deadline. Keep the
  // original callback, including its random draws, on that native beat.
  constexpr float maxPointDistance = 300.f;
  return aiState.started && aiState.traits.kind==AiStateTraits::Kind::MmRest &&
         activityEvents.init==aiState.funcIni.ptr && activityEvents.activity==nullptr &&
         aiState.loopNextTime>owner.tickCount() && currentFp!=nullptr && currentFpLock.point()==currentFp &&
         qDistTo(currentFp)<maxPointDistance*maxPointDistance && outputPipe->isFinished() &&
         canDeferIdleMonsterBody() && !animationLodPinned();
  }

bool Npc::routineEndDue(bool loopDue) const {
  // Walking to a post can shift Loop's phase. End a scheduled row on the
  // first free tick without polling early or interrupting combat or dialogue.
  // Unscheduled states (including roaming monsters) keep their native cadence.
  return (loopDue || !routineRows().empty()) && aiState.eTime<=owner.time() &&
         currentTarget==nullptr && outputPipe->isFinished();
  }

void Npc::tickRoutine() {
  if(!aiState.funcIni.isValid() && !isPlayer()) {
    auto r = currentRoutine();
    if(r.callback.isValid()) {
      auto t = endTime(r);
      startState(r.callback, r.wayPointName(), t, false);
      }
    else if(hnpc->start_aistate!=0) {
      auto endTime = owner.time();
      endTime.addMilis(uint64_t(gtime(4, 0).toInt()));
      startState(uint32_t(hnpc->start_aistate), "", endTime, false);
      }
    }

  if(!aiState.funcIni.isValid()) {
    if(owner.hasSocietyProjection())
      owner.societyHoldsRoutine(*this,"no_state");
    return;
    }

  if(!aiState.started) {
    if(owner.hasSocietyProjection())
      owner.societyHoldsRoutine(*this,"state_init");
    runStateInit();
    return;
    }

  // Event-driven activities keep Init and End. Their automaton replaces Loop.
  if(activityEvents.init!=aiState.funcIni.ptr)
    restoreActivityEvents(owner.rules().eventActivity(aiState.funcIni));
  const bool events = activityEvents.activity!=nullptr;
  const auto* pointActivity = events ? activityEvents.activity->point : nullptr;
  const bool atPoint = pointActivity!=nullptr;
  const bool loopDue = aiState.loopNextTime<=owner.tickCount();
  // Native perception, physics, pose and the waypoint lock stay live. A guard
  // can draw a gesture on a tick outside its perception cadence.
  if(owner.hasSocietyProjection() && owner.societyHoldsRoutine(*this,events ? std::string_view{} : "no_event_activity")) {
    const bool guard = pointActivity!=nullptr && pointActivity->form==ActivityDefinitions::PointActivity::Form::Guard;
    const bool skip = pointActivity==nullptr || !pointActivity->timed() ||
                      (!loopDue && !guard) || !pointGestureDue();
    owner.recordSocietyRoutineExecution(skip);
    if(skip) {
      if(loopDue)
        aiState.loopNextTime = owner.tickCount() + perceptionTimeClampt();
      return;
      }
    }
  bool runLoop = false;
  int loop = LOOP_CONTINUE;
  if(loopDue) {
    aiState.loopNextTime = owner.tickCount() + perceptionTimeClampt();
    if(aiState.funcLoop.isValid()) {
      static const float MAX_DIST = 300;
      const bool fastPath = aiPolicy==NpcProcessPolicy::AiFar2 && routineRows().empty();
      runLoop = !(fastPath && currentFp!=nullptr && qDistTo(currentFp)<MAX_DIST*MAX_DIST);
      if(runLoop) {
        if(!events && owner.rules().routineTimerDue(*this,aiState.funcLoop))
          loop = invokeRoutine(aiState.funcLoop);
        else if(events && !atPoint)
          tickMobTimer(); // The timer also fires on the final perception beat before End.
        }
      }
    else if(!events) {
      // ZS_DEATH   have no loop-function, in G1, G2-classic
      // ZS_GETMEAT have no loop-function, in G2-notr
      loop = LOOP_END;
      }
    }

  if(loop!=LOOP_CONTINUE || routineEndDue(loopDue)) {
    if(atPoint) {
      wakeActivity(ActivityEvents::RowEnd);
      tickActivityEvents(runLoop);
      }
    finishState(false,ActivityEvents::RowEnd);
    currentOther  = nullptr;
    currentVictim = nullptr;
    return;
    }
  if(events)
    tickActivityEvents(runLoop);
  }

void Npc::forEachRoutine(const std::function<void(const RoutineInfo&)>& f) const {
  for(const auto& r : routineRows())
    f(RoutineInfo{r.start,r.end,r.callback,r.wayPointName(),r.point});
  }

int Npc::currentRoutineIndex() const {
  const auto& rows = routineRows();
  if(rows.empty())
    return -1;
  const auto& r = currentRoutine();
  for(size_t i=0; i<rows.size(); ++i)
    if(&rows[i]==&r)
      return int(i);
  return -1;
  }

const Npc::Routine& Npc::currentRoutine(bool assertWp) const {
  // find routine for current time
  // if there is no such routine search counter clock-wise until one is found
  const auto& rows = routineRows();
  auto time = owner.time().timeInDay();
  for(const auto& i : rows) {
    if(assertWp && i.point==nullptr)
      continue;
    if(i.end<i.start && (time<i.end || i.start<=time))
      return i;
    if(i.start<=time && time<i.end)
      return i;
    }

  const auto     day   = gtime(24,0).toInt();
  const Routine* rtn   = nullptr;
  int64_t        delta = std::numeric_limits<int64_t>::max();
  for(const auto& i : rows) {
    if(assertWp && i.point==nullptr)
      continue;
    int64_t d = time.toInt() - i.end.toInt();
    if(d<0)
      d += day;
    // take the last one if multiple with same end time exist
    if(d<=delta) {
      rtn   = &i;
      delta = d;
      }
    }

  if(rtn!=nullptr)
    return *rtn;
  static Routine r;
  return r;
  }

const WayPoint* Npc::currentTaPoint() const {
  if(routineRows().empty())
    return owner.findPoint(waypointName(),false);
  return currentRoutine(true).point;
  }

gtime Npc::endTime(const Npc::Routine &r) const {
  auto wtime = owner.time();
  auto time  = wtime.timeInDay();

  //NOTE: should we consider time extension for invalid routine sequences?
  if(r.end<r.start) {
    if(time<r.end)
      return gtime(wtime.day(),r.end.hour(),r.end.minute());
    return gtime(wtime.day()+1,r.end.hour(),r.end.minute());
    }
  if(r.start<r.end) {
    if(r.end.hour()==0 || r.end<time)
      return gtime(wtime.day()+1,r.end.hour(),r.end.minute()); else
      return gtime(wtime.day(),r.end.hour(),r.end.minute());
    }
  if(r.start==r.end && r.end.toInt()==0) {
    // for example Rtn_Start_1081 in NTR is filled with zeros
    return gtime(wtime.day()+1,r.end.hour(),r.end.minute());
    }
  // error - routine is not active now
  return wtime;
  }

void Npc::resumeAiRoutine() {
  clearState(false);
  auto& r = currentRoutine();
  if(r.callback.isValid()) {
    auto t = endTime(r);
    startState(r.callback,r.wayPointName(),t,false);
    }
  }

bool Npc::isInState(ScriptFn stateFn) const {
  return aiState.funcIni==stateFn;
  }

bool Npc::isInRoutine(ScriptFn stateFn) const {
  auto& rout = currentRoutine();
  return rout.callback==stateFn && aiState.funcIni==stateFn;
  }

bool Npc::wasInState(ScriptFn stateFn) const {
  return aiPrevState==stateFn;
  }

uint64_t Npc::stateTime() const {
  return owner.tickCount()-aiState.sTime;
  }

void Npc::setStateTime(int64_t time) {
  wakeSociety();
  aiState.sTime = owner.tickCount()-uint64_t(time);
  }

const std::vector<NpcRoutineTable::Row>& Npc::routineRows() const noexcept {
  static const std::vector<NpcRoutineTable::Row> empty;
  return routines ? routines->rows : empty;
  }

void Npc::setRoutines(std::shared_ptr<NpcRoutineTable::SharedTable> shared) {
  wakeSociety();
  routines = std::move(shared);
  }

void Npc::ensureUniqueRoutines() {
  if(!routines) {
    routines = std::make_shared<NpcRoutineTable::SharedTable>();
    routines->immutable = false;
    return;
    }
  if(routines->immutable || routines.use_count() > 1) {
    auto copy = std::make_shared<NpcRoutineTable::SharedTable>();
    copy->immutable = false;
    copy->rows = routines->rows;
    routines = std::move(copy);
    }
  }

void Npc::addRoutine(gtime s, gtime e, uint32_t callback, std::string_view point) {
  wakeSociety();
  ensureUniqueRoutines();
  auto wp = world().findPoint(point,false);
  NpcRoutineTable::add(routines->rows,s,e,callback,wp,point);
  }

void Npc::clearRoutine() {
  wakeSociety();
  if(!routines)
    return;
  if(isSharedRoutines() || routines.use_count() > 1)
    routines.reset();
  else
    routines->rows.clear();
  }
