#include "worldobjects.h"

#include "world/objects/npc.h"
#include "world/societyprojection.h"
#include "world/world.h"
#include "worldchunkmanifest.h"
#include "physics/npccontactgrid.h"
#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/gamerules.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>

namespace {
int mode() {
  static const int value = [] {
    const auto* value = std::getenv("OPENGOTHIC_SOCIETY_WALK");
    if(value==nullptr || value[0]=='\0')
      return 3;
    if(std::string_view(value)=="0")
      return 0;
    if(std::string_view(value)=="1")
      return 1;
    if(std::string_view(value)=="2")
      return 2;
    return std::string_view(value)=="3" ? 3 : 0;
    }();
  return value;
  }

bool outsideHeroRange(const Tempest::Vec3& pos,const Tempest::Vec3& lo,const Tempest::Vec3& hi) {
  const Tempest::Vec3 closest(std::clamp(pos.x,lo.x,hi.x),std::clamp(pos.y,lo.y,hi.y),std::clamp(pos.z,lo.z,hi.z));
  constexpr auto far = SocietyProjection::FarDistance;
  return (closest-pos).quadLength()>=far*far;
  }
}

void WorldObjects::prepareSocietyWalk(bool frozen, uint64_t dt) {
  if(mode()==0 || NpcSimTiers::mode()==NpcSimTiers::Mode::Full || !Npc::simplifiedMovementEnabled())
    return;
  if(mode()==3) {
    if(dt<std::max<uint64_t>(1,NpcSimTick::config().periodMs) || walkTick+dt!=owner.tickCount() ||
       frozen || BodyController::hasOwners() || BodyObservations::watchedCount()!=0)
      clearWalkIntervals();
    while(!walkEnds.empty() && walkEnds.topTime()<simTickClock)
      finishWalkInterval(*walkEnds.top().payload);
    const auto gameNow = owner.time();
    while(!walkWorldEnds.empty() && walkWorldEnds.topTime()<=gameNow)
      finishWalkInterval(*walkWorldEnds.top().payload);
    walkTick = owner.tickCount();
    walkEpoch.passed = 0;
    ++walkEpoch.frame;
    walkEpoch.steps[walkEpoch.frame%NpcWalkCursor::Capacity] = {dt,walkTick};
    }
  if(frozen) {
    releaseSocietyWalks();
    societyWalkView.reset();
    return;
    }
  AnimationLod::View view;
  if(makeAnimationLodView(view)) {
    const bool changed = !societyWalkView || !societyWalkView->sameView(view);
    societyWalkView = view;
    if(changed && !walkEnds.empty()) {
      const auto* hero = owner.player();
      const auto  heroPos = hero!=nullptr ? hero->position() : Tempest::Vec3{};
      struct Release { uint64_t due; Npc* npc; };
      std::vector<Release> toRelease;
      for(const auto& entry:walkEnds.entries()) {
        auto& npc = *entry.payload;
        Tempest::Vec3 lo,hi;
        AnimationLod::View::bodyBounds(npc,lo,hi);
        const auto pos = npc.position();
        bool outside = false;
        if(hero!=nullptr && !mustUpdateAnimation(npc,view)) {
          const auto delta = npc.go2.wp->groundPos-pos;
          const Tempest::Vec3 segLo = lo+Tempest::Vec3(std::min(delta.x,0.f),std::min(delta.y,0.f),std::min(delta.z,0.f));
          const Tempest::Vec3 segHi = hi+Tempest::Vec3(std::max(delta.x,0.f),std::max(delta.y,0.f),std::max(delta.z,0.f));
          outside = outsideHeroRange(heroPos,segLo,segHi) && !view.couldSee(segLo,segHi);
          }
        if(!outside || owner.isInSfxRange(npc.walkInterval->anchor.position,250.f) ||
           view.couldSee(lo+(npc.walkInterval->lo-pos),hi+(npc.walkInterval->hi-pos)))
          toRelease.push_back({entry.due,&npc});
        }
      if(toRelease.size()>1) {
        std::sort(toRelease.begin(),toRelease.end(),[](const Release& a,const Release& b){
          return a.due!=b.due ? a.due<b.due : uintptr_t(a.npc)<uintptr_t(b.npc);
          });
        }
      for(const auto& item:toRelease)
        if(item.npc->walkInterval)
          item.npc->releaseSocietyWalk();
      }
    }
  else {
    releaseSocietyWalks();
    societyWalkView.reset();
    }
  }

bool WorldObjects::societyWalkOutsideInterest(const Npc& npc) const {
  const auto* hero = owner.player();
  if(hero==nullptr || mustUpdateAnimation(npc,*societyWalkView))
    return false;
  Tempest::Vec3 lo,hi;
  AnimationLod::View::bodyBounds(npc,lo,hi);
  const auto next = npc.go2.wp->groundPos;
  const auto delta = next-npc.position();
  lo += Tempest::Vec3(std::min(delta.x,0.f),std::min(delta.y,0.f),std::min(delta.z,0.f));
  hi += Tempest::Vec3(std::max(delta.x,0.f),std::max(delta.y,0.f),std::max(delta.z,0.f));
  return outsideHeroRange(hero->position(),lo,hi) && !societyWalkView->couldSee(lo,hi);
  }

void WorldObjects::stepNpc(Npc& npc, uint64_t dt, bool simplified) {
  auto& dispatch = npc.simTick();
  const bool owned = npc.societyWalkOwned();
  if(simplified && societyWalkView && (dispatch.walkScheduled || owned)) {
    ++simTiers.societyWalkDue;
    // The native cadence already made this slot due. Never cross a vertex, run
    // a script, or commit the step out of NPC order.
    const bool poseReady = !owned || !npc.societyPoseSuspended || npc.canPauseDistantPose(0);
    if(poseReady && npc.societyWalkReady() && societyWalkOutsideInterest(npc)) {
      if(mode()>=2)
        npc.holdSocietyWalk();
      npc.stepSocietyWalk(dt);
      ++simTiers.societyWalkSteps;
      if(!dispatch.walkSeen) {
        ++simTiers.societyWalkActors;
        dispatch.walkSeen = true;
        }
      dispatch.walkScheduled = true;
      if(mode()==3)
        planWalkInterval(npc);
      if(npc.ragdollPrepareIdx==uint32_t(-1) && !npc.canParkRagdollPrepare())
        noteNpcRagdollPrepare(npc);
      return;
      }
    ++simTiers.societyWalkReturns;
    if(npc.societyWalkOwned())
      npc.releaseSocietyWalk();
    }
  dispatch.walkScheduled = false;
  if(simplified && NpcSimTiers::farClassProfile())
    NpcSimTiers::profileFarTick(npc,dt,simTiers);
  else
    npc.tick(dt);
  if(simplified && societyWalkView && npc.societyWalkReady() && societyWalkOutsideInterest(npc)) {
    if(mode()>=2)
      npc.holdSocietyWalk();
    dispatch.walkScheduled = true;
    }
  if(npc.ragdollPrepareIdx==uint32_t(-1) && !npc.canParkRagdollPrepare())
    noteNpcRagdollPrepare(npc);
  }

void WorldObjects::releaseSocietyWalks() {
  if(societyWalkOwnedCount!=0)
    for(auto& npc:npcArr)
      npc->releaseSocietyWalk();
  }

void WorldObjects::clearWalkIntervals() {
  while(!walkEnds.empty())
    finishWalkInterval(*walkEnds.top().payload);
  }

void WorldObjects::finishWalkInterval(Npc& npc) {
  auto cursor = std::move(npc.walkInterval);
  const auto sample = cursor->read();
  if(npc.walkEndHandle!=IndexedDeadlineHeap<uint64_t,Npc*,uintptr_t>::InvalidHandle) {
    walkEnds.erase(npc.walkEndHandle);
    npc.walkEndHandle = IndexedDeadlineHeap<uint64_t,Npc*,uintptr_t>::InvalidHandle;
    }
  if(npc.walkWorldEndHandle!=IndexedDeadlineHeap<gtime,Npc*,uintptr_t>::InvalidHandle) {
    walkWorldEnds.erase(npc.walkWorldEndHandle);
    npc.walkWorldEndHandle = IndexedDeadlineHeap<gtime,Npc*,uintptr_t>::InvalidHandle;
    }
  if(sample.dt!=0) {
    npc.societyWalkApplying = true;
    npc.setDirection(sample.degrees);
    npc.implSetPosition(sample.position,true);
    npc.lastEventTime = sample.tick;
    npc.syncFoodPoolTick(sample.tick);
    npc.logicalBody.worldStep = sample.dt;
    if(npc.meleeStamina.initialized)
      npc.meleeStamina.lastUpdate = sample.tick;
    npc.societyWalkApplying = false;
    }
  npc.physic.setWalkCursor(nullptr);
  npc.simTick().walkScheduled = true;
  updateSocietyDispatch(npc);
  }

void WorldObjects::planWalkInterval(Npc& npc) {
  // Admit only after a short step has established a steady moving loop. A
  // turn, vertex, attention check, cell crossing or cadence hole stays native.
  if(npcDispatchDirty || !npc.physic.hasBody() || npc.living!=nullptr ||
     walkEpoch.steps[walkEpoch.frame%NpcWalkCursor::Capacity].dt<NpcSimTick::config().periodMs ||
     !npc.simpleMovement.body || *npc.simpleMovement.body==BS_STAND || !npc.isRotationAllowed() ||
     !npc.archerAiIdle() || npc.speechLeft()!=0 || npc.visual.needsFarFaceTick(npc,walkTick) ||
     npc.currentTarget || npc.logicalBody.actionWait ||
     npc.visual.headRotation()!=Tempest::Vec2() || (npc.hasStamina() && npc.stamina()!=npc.staminaMax()) ||
     BodyController::hasOwners() || BodyObservations::watchedCount()!=0)
    return;
  const auto speed = npc.simplifiedMoveSpeed();
  const auto target = npc.go2.wp->groundPos;
  const auto anchor = npc.position();
  const auto minimum = std::max<uint64_t>(1,NpcSimTick::config().periodMs);
  const auto turn = float(owner.rules().guildVal().turn_speed[npc.guild()])*float(minimum)/1000.f;
  const auto dir = target-anchor;
  const auto distance = std::hypot(dir.x,dir.z);
  if(!(distance>1.f && speed>0 && turn>0) || npc.simpleMovement.ground->length<=0 ||
     std::abs(std::remainder(Npc::angleDir(dir.x,dir.z)-npc.rotation(),360.f))>turn)
    return;
  // A native step limits horizontal displacement to travel. Allow for its
  // float additions, including at large world coordinates. Stay far enough
  // from the vertex that every possible bearing fits the native turn gate.
  const auto from = npc.simpleMovement.edgeFrom;
  const float round = 16*std::numeric_limits<float>::epsilon()*
                      std::max({1.f,std::abs(anchor.x),std::abs(anchor.z),std::abs(target.x),
                                std::abs(target.z),std::abs(from.x),std::abs(from.z)});
  if(speed*float(minimum)<=2*round)
    return;
  const auto clearance=[](float x,float size) {
    const auto low = std::floor(x/size)*size;
    return std::min(x-low,low+size-x);
    };
  const auto radius = std::min({clearance(anchor.x,NpcContactGrid::CellSize),clearance(anchor.z,NpcContactGrid::CellSize),
                                clearance(anchor.x,ChunkId::Size),clearance(anchor.z,ChunkId::Size),
                                distance*std::sin(std::min(turn,90.f)*float(M_PI)/360.f),240.f});
  const auto rate = speed+round/float(minimum);
  auto duration = uint64_t(std::clamp((radius-round-1.f)/rate,0.f,float(minimum*NpcWalkCursor::Capacity)));
  if(npc.processPolicy()!=NpcProcessPolicy::AiFar2 && npc.visual.hasGaze()) {
    if(npc.attentionState) {
      const auto check = npc.attentionState->nextCheckTime();
      if(check<=walkTick)
        return;
      duration=std::min(duration,check-walkTick-1);
      } else if(Attention::canLook(npc)) {
      const auto* hero = owner.player();
      if(hero!=nullptr && hero!=&npc && npc.qDistTo(*hero)<=Attention::NearHero*Attention::NearHero)
        return;
      }
    }
  if(duration<minimum || npc.societyGestureNeedsPose(duration))
    return;
  float reach=rate*float(duration)+round;
  auto [bottom,top]=npc.simpleMovement.ground->heightBounds(anchor,reach);
  if(!(std::hypot(reach,std::max(top-anchor.y,anchor.y-bottom))<250.f) && reach>150.f) {
    duration=std::min(duration,uint64_t(std::max(0.f,(150.f-round-1.f)/rate)));
    if(duration<minimum || npc.societyGestureNeedsPose(duration))
      return;
    reach=rate*float(duration)+round;
    std::tie(bottom,top)=npc.simpleMovement.ground->heightBounds(anchor,reach);
    }
  if(!(std::hypot(reach,std::max(top-anchor.y,anchor.y-bottom))<250.f))
    return;
  NpcWalkCursor cursor;
  cursor.epoch = &walkEpoch;
  cursor.start = walkEpoch.frame;
  cursor.slot = npc.societyDispatchIndex;
  cursor.until = simTickClock+duration;
  cursor.anchor = {anchor,npc.rotation(),0,walkTick};
  cursor.target = target;
  cursor.speed = speed;
  cursor.from = from;
  cursor.support = npc.simpleMovement.ground;
  cursor.lo = {anchor.x-reach,bottom,anchor.z-reach};
  cursor.hi = {anchor.x+reach,top,anchor.z+reach};
  cursor.advance = [](const NpcWalkCursor& c,const NpcWalkCursor::Pose& prev,NpcWalkCursor::Step step) {
    const auto dir = c.target-prev.position;
    const auto* ground = static_cast<const WayHeights::Profile*>(c.support);
    return NpcWalkCursor::Pose{WayHeights::advanceEdge(prev.position,c.from,c.target,c.speed*float(step.dt),ground,false),
                               Npc::angleDir(dir.x,dir.z),step.dt,step.tick};
    };
  Tempest::Vec3 lo,hi;
  AnimationLod::View::bodyBounds(npc,lo,hi);
  lo+=cursor.lo-anchor;
  hi+=cursor.hi-anchor;
  if(!outsideHeroRange(owner.player()->position(),lo,hi) || societyWalkView->couldSee(lo,hi) || owner.isInSfxRange(anchor,250.f))
    return;
  gtime worldDeadline = npc.aiState.eTime;
  if(npc.activityEvents.activity)
    worldDeadline = std::min(worldDeadline,npc.activityEvents.deadline);
  npc.walkWorldEndHandle = IndexedDeadlineHeap<gtime,Npc*,uintptr_t>::InvalidHandle;
  if(worldDeadline!=gtime::endOfTime())
    npc.walkWorldEndHandle = walkWorldEnds.push(worldDeadline,&npc,uintptr_t(&npc));
  npc.walkInterval = std::make_unique<NpcWalkCursor>(cursor);
  npc.physic.setWalkCursor(npc.walkInterval.get());
  npc.walkEndHandle = walkEnds.push(cursor.until,&npc,uintptr_t(&npc));
  if(!npc.simTick().walkIntervalSeen) {
    npc.simTick().walkIntervalSeen = true;
    ++simTiers.societyWalkIntervalActors;
    }
  updateSocietyDispatch(npc);
  owner.noteNpcCellChange(npc);
  }
