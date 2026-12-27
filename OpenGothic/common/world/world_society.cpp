#include "world.h"
#include "worldobjects.h"

#include "world/animationlod.h"
#include "world/objects/npc.h"
#include "world/societyprojection.h"

#include <cstdint>
#include <optional>
#include <string_view>

void World::startSocietyProjection(double clockRate) {
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj().wakeAllFarIdle();
  societyProjection = SocietyProjection::start(*this,clockRate);
  }

void World::restoreSocietyProjection(double clockRate, Serialize& archive) {
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj().wakeAllFarIdle();
  societyProjection = SocietyProjection::restore(*this,clockRate,archive);
  }

void World::saveSocietyProjection(Serialize& archive) {
  if(societyProjection)
    societyProjection->save(*this,archive);
  }

bool World::societyHoldsRoutine(const Npc& npc, std::string_view blocker) {
  if(!societyProjection || !societyProjection->isPilot(npc))
    return false;
  const auto start = societyProjection->beginEligibility();
  if(blocker.empty())
    blocker = npc.societyRoutineBlocker(societyProjection->routineState(npc),societyProjection->isGroupPilot(),
                                      societyProjection->wideGroupEnabled());
  if(blocker.empty())
    blocker = societyVisibilityBlocker(npc);
  const bool hold = societyProjection->holdRoutine(npc,blocker);
  societyProjection->endEligibility(start);
  return hold;
  }

void World::retainDeferredSocietyRoutine(const Npc& npc) {
  if(societyHoldsRoutineAfterTick(npc) && societyHoldsRoutine(npc,{}))
    societyProjection->recordDeferred();
  }

bool World::societyHoldsRoutineAfterTick(const Npc& npc) const {
  return societyProjection && societyProjection->holdsRoutineAfterTick(npc);
  }

bool World::societyEarlyTickEnabled() const {
  return societyProjection && societyProjection->earlyTickEnabled();
  }

bool World::persistentSocietyEnabled() const {
  return societyProjection && societyProjection->persistentEnabled();
  }

bool World::persistentIdleEnabled() const {
  return persistentSocietyEnabled() || wobj().farIdleEnabled();
  }

void World::sleepSocietyNpc(Npc& npc) {
  if(npc.societyWalkOwned())
    npc.releaseSocietyWalk();
  if(npc.restingBodySuspended())
    npc.resumeBody();
  societyProjection->sleep(*this,npc);
  }

void World::wakeSocietyNpc(Npc& npc) {
  if(societyProjection)
    societyProjection->wake(*this,npc);
  wobj().wakeFarIdle(npc);
  }

void World::prepareSocietyTick(uint64_t dt) {
  if(dt==0)
    return;
  if(persistentSocietyEnabled()) {
    wobj().noteNpcCadence(dt);
    societyProjection->updateInterest(*this);
    societyProjection->runDeadlines(*this,dt);
    return;
    }
  wobj().prepareFarIdle(dt);
  }

void World::updateSocietyInterest() {
  if(persistentSocietyEnabled())
    societyProjection->updateInterest(*this);
  else
    wobj().updateFarIdleInterest();
  }

bool World::societyAnimationEnabled() const {
  return societyProjection && societyProjection->animationEnabled();
  }

bool World::societyHoldsAnimation(const Npc& npc, uint64_t leadMs) const {
  if(npc.societyWalkOwned()) {
    const auto* hero = player();
    return npc.societyPoseSuspended && npc.canPauseDistantPose(leadMs) && hero!=nullptr &&
           (hero->position()-npc.position()).quadLength()>=SocietyProjection::FarDistance*SocietyProjection::FarDistance;
    }
  if(npc.societySleeping || !societyAnimationEnabled() || !societyProjection->holdsRoutineAfterTick(npc))
    return false;
  if(societyProjection->wideGroupEnabled() && npc.societyGestureNeedsPose(leadMs))
    return false;
  // Bench and player movement can move the hero after the world tick admitted the routine.
  const auto* hero = player();
  return hero!=nullptr &&
         (hero->position()-npc.position()).quadLength()>=SocietyProjection::FarDistance*SocietyProjection::FarDistance;
  }

std::string_view World::societyVisibilityBlocker(const Npc& npc) const {
  const auto* hero = player();
  AnimationLod::View camera;
  if(hero==nullptr)
    return "no_hero";
  if(!((hero->position()-npc.position()).quadLength()>=SocietyProjection::FarDistance*SocietyProjection::FarDistance))
    return "hero_near";
  if(persistentSocietyEnabled()) {
    const auto* view = societyProjection->interestView();
    return view!=nullptr ? societyVisibilityBlocker(npc,*view) : "no_camera";
    }
  if(const auto* view = wobj().farIdleInterestView())
    return societyVisibilityBlocker(npc,*view);
  if(!wobj().makeAnimationLodView(camera))
    return "no_camera";
  return societyVisibilityBlocker(npc,camera);
  }

std::string_view World::societyVisibilityBlocker(const Npc& npc, const AnimationLod::View& view) const {
  const auto* hero = player();
  if(hero==nullptr)
    return "no_hero";
  if((hero->position()-npc.position()).quadLength()<SocietyProjection::FarDistance*SocietyProjection::FarDistance)
    return "hero_near";
  if(view.visible(npc))
    return "camera_visible";
  const bool furniture = persistentIdleEnabled() && (npc.societyFurnitureHold() || npc.isSettledSleep());
  if(wobj().mustUpdateAnimation(npc,view,furniture))
    return "native_pose_needed";
  return {};
  }

std::optional<bool> World::stepSocietyRoute(Npc& npc, const WayPoint* destination, uint64_t dt, float destDist) {
  if(!societyProjection || !societyProjection->isRoutePilot(npc))
    return {};
  if(destination==nullptr && !societyProjection->holdingRoute())
    return {};
  return societyProjection->stepRoute(npc,destination,dt,destDist,societyVisibilityBlocker(npc));
  }

void World::recordSocietyRoutineExecution(bool skipped) {
  societyProjection->recordExecution(skipped);
  }

void World::recordSocietyEarlyTick(const Npc& npc) {
  societyProjection->recordEarlyTick(npc);
  }
