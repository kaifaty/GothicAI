#include "world.h"
#include "worldobjects.h"

#include "world/animationlod.h"
#include "world/objects/npc.h"
#include "world/societyprojection.h"

#include <algorithm>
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

bool World::withinPlayerRange(const Tempest::Vec3& lo, const Tempest::Vec3& hi, float range) const {
  const auto near = [&](const Npc& actor) {
    const auto at = actor.position();
    const Tempest::Vec3 closest(std::clamp(at.x,lo.x,hi.x),std::clamp(at.y,lo.y,hi.y),std::clamp(at.z,lo.z,hi.z));
    return (closest-at).quadLength()<range*range;
    };
  if(npcPlayer && near(*npcPlayer))
    return true;
  for(const auto& entry:otherPlayers)
    if(near(*entry.second))
      return true;
  return false;
  }

bool World::societyHoldsAnimation(const Npc& npc, uint64_t leadMs) const {
  if(npc.societyWalkOwned()) {
    if(!npc.societyPoseSuspended || !npc.canPauseDistantPose(leadMs))
      return false;
    } else {
    if(npc.societySleeping || !societyAnimationEnabled() || !societyProjection->holdsRoutineAfterTick(npc))
      return false;
    if(societyProjection->wideGroupEnabled() && npc.societyGestureNeedsPose(leadMs))
      return false;
    }
  // Players can move after the world tick admitted the routine.
  const auto pos = npc.position();
  return hasPlayers() && !withinPlayerRange(pos,pos,SocietyProjection::FarDistance);
  }

std::string_view World::societyVisibilityBlocker(const Npc& npc) const {
  if(persistentSocietyEnabled())
    return societyVisibilityBlocker(npc,societyProjection->interestView());
  if(const auto* view = wobj().farIdleInterestView())
    return societyVisibilityBlocker(npc,view);
  AnimationLod::View camera;
  return societyVisibilityBlocker(npc,wobj().makeAnimationLodView(camera) ? &camera : nullptr);
  }

std::string_view World::societyVisibilityBlocker(const Npc& npc, const AnimationLod::View* view) const {
  if(!hasPlayers())
    return "no_hero";
  const auto pos = npc.position();
  if(withinPlayerRange(pos,pos,SocietyProjection::FarDistance))
    return "hero_near";
  if(!view && player())
    return "no_camera";
  if(view && view->visible(npc))
    return "camera_visible";
  const bool furniture = persistentIdleEnabled() && (npc.societyFurnitureHold() || npc.isSettledSleep());
  if(view ? wobj().mustUpdateAnimation(npc,*view,furniture) : wobj().mustUpdateAnimation(npc,furniture))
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
