#include "worldobjects.h"

#include "asset/activitydefinitions.h"
#include "game/bodyobservations.h"
#include "world/animationlod.h"
#include "world/objects/npc.h"
#include "world/societyprojection.h"
#include "world/world.h"
#include "worldchunkmanifest.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {
bool farIdleFlagEnabled(bool simpleMove) {
  static const int overrideMode = [] {
    const char* v = std::getenv("OPENGOTHIC_FAR_IDLE");
    if(v==nullptr || v[0]=='\0')
      return -1;
    return std::string_view(v)!="0" ? 1 : 0;
    }();
  if(overrideMode>=0)
    return overrideMode!=0;
  return NpcSimTiers::mode()!=NpcSimTiers::Mode::Full && simpleMove;
  }

bool farMonsterFlagEnabled() {
  static const bool on = [] {
    const char* v = std::getenv("OPENGOTHIC_FAR_MONSTER");
    if(v==nullptr || v[0]=='\0')
      return true;
    return std::string_view(v)!="0";
    }();
  return on;
  }
}

struct WorldObjects::FarIdleState final {
  static constexpr uint32_t InvalidHandle = IndexedDeadlineHeap<uint64_t,uint32_t,uint32_t>::InvalidHandle;

  // Sleeping monsters with the same perception deadline share one timer.
  // Advancing it on world steps preserves the phase even with variable dt.
  struct PerceptionClock {
    uint64_t period;
    uint64_t next;
    };

  struct SleepingActor {
    Npc*                      npc       = nullptr;
    uint64_t                  entered   = 0;
    uint64_t                  poseClock = 0;
    uint64_t                  stepAt            = 0;
    uint64_t                  nativeThresholdMs = 0;
    int64_t                   routineAt         = 0;
    uint32_t                  stepHandle        = InvalidHandle;
    uint32_t                  routineHandle     = InvalidHandle;
    std::pair<int32_t,int32_t> cell{};
    std::shared_ptr<PerceptionClock> monsterClock;
    };

  struct Cell {
    Tempest::Vec3         lo, hi;
    std::vector<uint32_t> actors;
    };

  std::unordered_map<uint32_t, SleepingActor>         sleeping;
  std::map<std::pair<int32_t,int32_t>, Cell>          cells;
  std::vector<uint32_t>                               interestWakes;
  IndexedDeadlineHeap<uint64_t, uint32_t, uint32_t>   deadlines;
  IndexedDeadlineHeap<int64_t,  uint32_t, uint32_t>   routineDeadlines;
  std::optional<AnimationLod::View>                   view;
  Tempest::Vec3                                       viewHero{};
  uint64_t                                            viewGeneration = 1;
  uint64_t                                            poseLead = 0;
  std::vector<std::shared_ptr<PerceptionClock>>        monsterClocks;
  size_t                                              monsterSleeping = 0;
  };

void WorldObjects::FarIdleDeleter::operator()(FarIdleState* state) const {
  delete state;
  }

void WorldObjects::destroyFarIdle() {
  if(farIdle) {
    for(auto& [seq, record] : farIdle->sleeping) {
      if(record.npc!=nullptr) {
        record.npc->societySleeping = false;
        record.npc->societyPoseSuspended = false;
        }
      }
    farIdle.reset();
    poseDispatchDirty = true;
    nativePoseOrderDirty = false;
    }
  }

bool WorldObjects::farIdleEnabled() const {
  return farIdleFlagEnabled(Npc::simplifiedMovementEnabled()) && !owner.persistentSocietyEnabled();
  }

const AnimationLod::View* WorldObjects::farIdleInterestView() const {
  return farIdle && farIdle->view ? &*farIdle->view : nullptr;
  }

uint64_t WorldObjects::farIdleViewGeneration() const {
  return farIdle && farIdle->view ? farIdle->viewGeneration : 0;
  }

void WorldObjects::scheduleFarIdle(uint32_t seq, uint64_t now) {
  auto& record   = farIdle->sleeping.at(seq);
  const auto& npc = *record.npc;
  const auto commitStep = [&](uint64_t due) {
    record.stepAt = due;
    if(record.stepHandle!=FarIdleState::InvalidHandle)
      farIdle->deadlines.update(record.stepHandle,due);
    else
      record.stepHandle = farIdle->deadlines.push(due,seq,seq);
    };
  if(record.nativeThresholdMs!=0) {
    auto next = npc.aiState.loopNextTime;
    if(record.nativeThresholdMs<std::numeric_limits<uint64_t>::max() && npc.societyPoseSuspended) {
      const auto action = std::max(npc.aiState.sTime + record.nativeThresholdMs, npc.aiState.loopNextTime);
      const auto prepare = action>farIdle->poseLead ? action-farIdle->poseLead : 0;
      next = std::min(next,prepare);
      }
    commitStep(std::max(next,now+1));
    return;
    }
  const auto* activity = npc.activityEvents.activity;
  if(activity==nullptr) {
    commitStep(now+1);
    return;
    }
  const auto* point = activity->point;
  auto next = npc.aiState.loopNextTime;
  if(point!=nullptr && point->timed() && npc.handlePtr()->aivar[19]==point->poseStage) {
    auto gesture = npc.aiState.sTime + uint64_t(point->timerSeconds+1)*1000;
    if(point->form!=ActivityDefinitions::PointActivity::Form::Guard)
      gesture = std::max(gesture,npc.aiState.loopNextTime);
    if(npc.societyPoseSuspended)
      gesture = gesture>farIdle->poseLead ? gesture-farIdle->poseLead : 0;
    next = std::min(next,gesture);
    } else if(activity->mob!=nullptr && activity->mob->timer && npc.societyPoseSuspended) {
    const auto threshold = npc.aiState.sTime + uint64_t(activity->mob->timer->timerSeconds+1)*1000;
    const auto gesture = std::max(threshold,npc.aiState.loopNextTime);
    const auto prepare = gesture>farIdle->poseLead ? gesture-farIdle->poseLead : 0;
    next = std::min(next,prepare);
    }
  commitStep(std::max(next,now+1));
  }

void WorldObjects::resumeFarIdlePose(Npc& npc, uint64_t poseClock) {
  if(!npc.societyPoseSuspended)
    return;
  npc.societyPoseSuspended = false;
  if(npcAnimationClock>poseClock) {
    npc.deferSocietyAnimation(npcAnimationClock-poseClock);
    societyPoseWakePending = true;
    }
  updateSocietyDispatch(npc);
  }

void WorldObjects::sleepFarIdle(Npc& npc, std::optional<gtime> monsterWindowEnd, uint64_t nativeThresholdMs) {
  if(!farIdle)
    farIdle.reset(new FarIdleState());
  if(npc.societyWalkOwned())
    npc.releaseSocietyWalk();
  if(npc.restingBodySuspended())
    npc.resumeBody();

  const auto seq = npc.creationSeq();
  auto& record = farIdle->sleeping[seq];
  record.npc               = &npc;
  record.entered           = simTickClock;
  record.poseClock         = npcAnimationClock;
  if(monsterWindowEnd) {
    const auto now=owner.tickCount();
    const auto period=npc.perceptionTimeClampt();
    const auto next=npc.aiState.loopNextTime<=now ? now+period : npc.aiState.loopNextTime;
    auto& clocks=farIdle->monsterClocks;
    auto it=std::find_if(clocks.begin(),clocks.end(),[&](const auto& clock) {
      return clock->period==period && clock->next==next;
      });
    record.monsterClock=it==clocks.end() ?
      clocks.emplace_back(std::make_shared<FarIdleState::PerceptionClock>(period,next)) : *it;
    }
  record.nativeThresholdMs = nativeThresholdMs;
  record.stepAt            = 0;
  record.stepHandle        = FarIdleState::InvalidHandle;
  record.routineAt         = record.monsterClock ? monsterWindowEnd->toInt() :
                             nativeThresholdMs!=0 ? npc.aiState.eTime.toInt() :
                             std::min(npc.aiState.eTime.toInt(),npc.activityEvents.deadline.toInt());
  record.routineHandle     = farIdle->routineDeadlines.push(record.routineAt,seq,seq);

  npc.societySleeping      = true;
  npc.societyPoseSuspended = (record.monsterClock || nativeThresholdMs!=0) ? npc.canPauseDistantPose(0) :
                             !npc.societyGestureNeedsPose(farIdle->poseLead);
  updateSocietyDispatch(npc);

  const auto position = npc.position();
  const auto chunk    = ChunkId::fromPosition(position.x,position.z);
  record.cell         = {chunk.x,chunk.z};
  auto& cell          = farIdle->cells[record.cell];
  Tempest::Vec3 lo, hi;
  AnimationLod::View::bodyBounds(npc,lo,hi);
  lo = Tempest::Vec3(std::min(lo.x,position.x),std::min(lo.y,position.y),std::min(lo.z,position.z));
  hi = Tempest::Vec3(std::max(hi.x,position.x),std::max(hi.y,position.y),std::max(hi.z,position.z));
  if(cell.actors.empty()) {
    cell.lo = lo;
    cell.hi = hi;
    } else {
    cell.lo = Tempest::Vec3(std::min(cell.lo.x,lo.x),std::min(cell.lo.y,lo.y),std::min(cell.lo.z,lo.z));
    cell.hi = Tempest::Vec3(std::max(cell.hi.x,hi.x),std::max(cell.hi.y,hi.y),std::max(cell.hi.z,hi.z));
    }
  cell.actors.push_back(seq);

  if(!record.monsterClock)
    scheduleFarIdle(seq,owner.tickCount());
  else
    ++farIdle->monsterSleeping;
  simTiers.farIdleSleeping    = farIdle->sleeping.size();
  simTiers.farMonsterSleeping = farIdle->monsterSleeping;
  ++simTiers.farIdleSleeps;
  }

void WorldObjects::wakeFarIdle(Npc& npc) {
  if(!farIdle || !npc.societySleeping)
    return;
  const auto seq = npc.creationSeq();
  const auto found = farIdle->sleeping.find(seq);
  if(found==farIdle->sleeping.end())
    return;

  const auto record = found->second;
  resumeFarIdlePose(npc,record.poseClock);
  const auto now = owner.tickCount();
  if(record.monsterClock)
    npc.aiState.loopNextTime=record.monsterClock->next;
  npc.societySleeping   = false;
  npc.simTick().pending = 0;
  // Dormant actors have no live tags or nutrition. Skip the idle interval on return.
  npc.lastEventTime     = now;
  npc.foodPoolTick      = now;
  updateSocietyDispatch(npc);

  if(record.stepHandle!=FarIdleState::InvalidHandle)
    farIdle->deadlines.erase(record.stepHandle);
  if(record.routineHandle!=FarIdleState::InvalidHandle)
    farIdle->routineDeadlines.erase(record.routineHandle);
  auto cell = farIdle->cells.find(record.cell);
  if(cell!=farIdle->cells.end()) {
    std::erase(cell->second.actors,seq);
    if(cell->second.actors.empty())
      farIdle->cells.erase(cell);
    }
  farIdle->sleeping.erase(found);
  if(record.monsterClock && farIdle->monsterSleeping>0)
    --farIdle->monsterSleeping;
  simTiers.farIdleSleeping    = farIdle->sleeping.size();
  simTiers.farMonsterSleeping = farIdle->monsterSleeping;
  ++simTiers.farIdleWakes;
  }

void WorldObjects::wakeAllFarIdle() {
  if(!farIdle || farIdle->sleeping.empty())
    return;
  std::vector<uint32_t> seqs;
  seqs.reserve(farIdle->sleeping.size());
  for(const auto& [seq, record] : farIdle->sleeping)
    seqs.push_back(seq);
  std::sort(seqs.begin(),seqs.end());
  for(const auto seq : seqs) {
    const auto found = farIdle->sleeping.find(seq);
    if(found!=farIdle->sleeping.end() && found->second.npc!=nullptr)
      wakeFarIdle(*found->second.npc);
    }
  }

void WorldObjects::updateFarIdleInterest() {
  if(!farIdleEnabled() || isFrozenWorld()) {
    if(farIdle)
      farIdle->view.reset();
    wakeAllFarIdle();
    return;
    }
  if(!farIdle)
    farIdle.reset(new FarIdleState());
  const auto* hero = owner.player();
  AnimationLod::View next;
  if(hero==nullptr || !makeAnimationLodView(next)) {
    farIdle->view.reset();
    wakeAllFarIdle();
    return;
    }
  const auto at = hero->position();
  const bool unchanged = farIdle->view && farIdle->view->sameView(next) && at==farIdle->viewHero;
  if(unchanged)
    return;
  ++farIdle->viewGeneration;
  farIdle->view     = next;
  farIdle->viewHero = at;
  if(farIdle->sleeping.empty())
    return;
  constexpr float FarDistance = SocietyProjection::FarDistance;
  farIdle->interestWakes.clear();
  for(const auto& [key, cell] : farIdle->cells) {
    const Tempest::Vec3 closest(std::clamp(at.x,cell.lo.x,cell.hi.x),
                                std::clamp(at.y,cell.lo.y,cell.hi.y),
                                std::clamp(at.z,cell.lo.z,cell.hi.z));
    if((closest-at).quadLength()>=FarDistance*FarDistance && !next.couldSee(cell.lo,cell.hi))
      continue;
    for(const auto seq : cell.actors) {
      const auto found = farIdle->sleeping.find(seq);
      if(found!=farIdle->sleeping.end() && !owner.societyVisibilityBlocker(*found->second.npc,next).empty())
        farIdle->interestWakes.push_back(seq);
      }
    }
  std::sort(farIdle->interestWakes.begin(),farIdle->interestWakes.end());
  for(const auto seq : farIdle->interestWakes) {
    const auto found = farIdle->sleeping.find(seq);
    if(found!=farIdle->sleeping.end() && found->second.npc!=nullptr)
      wakeFarIdle(*found->second.npc);
    }
  }

void WorldObjects::prepareFarIdle(uint64_t dt) {
  if(dt==0)
    return;
  if(!farIdleEnabled() || isFrozenWorld()) {
    wakeAllFarIdle();
    return;
    }
  noteNpcCadence(dt);
  updateFarIdleInterest();
  if(!farIdle)
    return;

  const auto now     = owner.tickCount();
  const auto gameNow = owner.time().toInt();
  const auto lead    = 4*AnimationLod::config().rate*dt;
  if(lead>farIdle->poseLead) {
    farIdle->poseLead = lead;
    for(auto& [seq, record] : farIdle->sleeping) {
      if(record.stepHandle!=FarIdleState::InvalidHandle) {
        record.stepAt = now;
        farIdle->deadlines.update(record.stepHandle,now);
        }
      }
    }
  if(farIdle->sleeping.empty())
    return;

  while(!farIdle->routineDeadlines.empty() && farIdle->routineDeadlines.topTime()<=gameNow) {
    const auto seq = farIdle->routineDeadlines.top().payload;
    const auto found = farIdle->sleeping.find(seq);
    if(found!=farIdle->sleeping.end() && found->second.npc!=nullptr)
      wakeFarIdle(*found->second.npc);
    else
      farIdle->routineDeadlines.pop();
    }

  // A routine ending on this step must see its due beat before we advance
  // the clocks of the actors that remained asleep.
  std::erase_if(farIdle->monsterClocks,[](const auto& clock) { return clock.use_count()==1; });
  for(auto& clock:farIdle->monsterClocks)
    if(clock->next<=now)
      clock->next=now+clock->period;

  while(!farIdle->deadlines.empty() && farIdle->deadlines.topTime()<=now) {
    const auto seq = farIdle->deadlines.pop().payload;
    const auto found = farIdle->sleeping.find(seq);
    if(found==farIdle->sleeping.end() || found->second.npc==nullptr)
      continue;
    auto& record = found->second;
    record.stepAt     = 0;
    record.stepHandle = FarIdleState::InvalidHandle;
    auto& npc = *record.npc;
    if(record.nativeThresholdMs!=0) {
      if(npc.societyPoseSuspended && record.nativeThresholdMs<std::numeric_limits<uint64_t>::max()) {
        const auto action = std::max(npc.aiState.sTime + record.nativeThresholdMs, npc.aiState.loopNextTime);
        if(now + farIdle->poseLead >= action)
          resumeFarIdlePose(npc,record.poseClock);
        }
      const bool loopDue = npc.aiState.loopNextTime<=now;
      const bool actionDue = loopDue && record.nativeThresholdMs<std::numeric_limits<uint64_t>::max() &&
                             now>=npc.aiState.sTime && (now-npc.aiState.sTime)>=record.nativeThresholdMs;
      if(loopDue) {
        const auto elapsed = societyDueStep(npc,record.entered);
        if(elapsed>0) {
          if(actionDue) {
            wakeFarIdle(npc);
            npc.simTick().pending = elapsed-dt;
            continue;
            }
          npc.aiState.loopNextTime = now + npc.perceptionTimeClampt();
          }
        }
      scheduleFarIdle(seq,now);
      continue;
      }
    if(npc.societyPoseSuspended && npc.societyGestureNeedsPose(farIdle->poseLead))
      resumeFarIdlePose(npc,record.poseClock);
    const auto* activity = npc.activityEvents.activity;
    if(activity==nullptr) {
      wakeFarIdle(npc);
      continue;
      }
    const bool loopDue = npc.aiState.loopNextTime<=now;
    const auto* point  = activity->point;
    const bool gestureDue = point!=nullptr ?
                            point->timed() && (loopDue || point->form==ActivityDefinitions::PointActivity::Form::Guard) &&
                            npc.pointGestureDue() :
                            activity->mob!=nullptr && activity->mob->timer && loopDue && npc.mobGestureDue();
    if(loopDue || gestureDue) {
      const auto elapsed = societyDueStep(npc,record.entered);
      if(elapsed>0) {
        if(gestureDue) {
          wakeFarIdle(npc);
          // Only the ordinary cadence interval belongs to the native step.
          npc.simTick().pending = elapsed-dt;
          continue;
          }
        npc.aiState.loopNextTime = now + npc.perceptionTimeClampt();
        }
      }
    scheduleFarIdle(seq,now);
    }

  simTiers.farIdleSleeping = farIdle->sleeping.size();
  simTiers.farIdleSkipped += farIdle->sleeping.size();
  }

bool WorldObjects::tryFarIdle(Npc& npc, bool enabledChecked) {
  if((!enabledChecked && !farIdleEnabled()) || !farIdle || !farIdle->view || npc.societySleeping || npc.walkInterval ||
     npc.farOpponent || npc.currentTarget!=nullptr || !npc.go2.empty() ||
     !npc.aiState.started || npc.aiQueue.size()!=0 || npc.aiQueueOverlay.size()!=0 ||
     npc.externalCtrl || npc.isDead())
    return false;
  const auto now = owner.tickCount();
  if(npc.waitTime>=now || npc.aniWaitTime>=now || npc.outWaitTime>now)
    return false;
  const auto* hero = owner.player();
  if(hero==nullptr)
    return false;
  const auto pos = npc.position();
  constexpr float FarDistance = SocietyProjection::FarDistance;
  if((hero->position()-pos).quadLength()<FarDistance*FarDistance)
    return false;
  if(npc.farIdleVisibleGen==farIdle->viewGeneration &&
     npc.farIdleVisiblePos==pos &&
     npc.farIdleVisibleBounds==npc.visual.boundsVersion())
    return false;
  if(BodyObservations::watchedCount()!=0 && BodyObservations::watched(npc))
    return false;
  // Each candidate path runs its own cheap readiness gates before checking
  // societyVisibilityBlocker (which tests farIdle->view->visible(npc) unless
  // persistent society is active). Check view visibility eagerly only in the
  // persistent-society case so >99% ineligible calls never touch the frustum.
  if(owner.persistentSocietyEnabled() && farIdle->view->visible(npc))
    return false;
  if(npc.isMonster()) {
    gtime windowEnd;
    if(!farMonsterFlagEnabled() || !npc.tryFarMonsterSleep(windowEnd))
      return false;
    sleepFarIdle(npc,windowEnd);
    ++simTiers.farIdleSkipped;
    return true;
    }
  if(npc.trySocietyEarlyTick(true)) {
    sleepFarIdle(npc);
    ++simTiers.farIdleSkipped;
    return true;
    }
  uint64_t nativeThresholdMs = 0;
  if(npc.tryFarNativeIdle(nativeThresholdMs)) {
    sleepFarIdle(npc,{},nativeThresholdMs);
    ++simTiers.farIdleSkipped;
    return true;
    }
  return false;
  }
