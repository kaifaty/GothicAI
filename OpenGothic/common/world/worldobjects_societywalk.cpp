#include "worldobjects.h"

#include "world/objects/npc.h"
#include "world/societyprojection.h"
#include "world/world.h"

#include <algorithm>
#include <cstdlib>

namespace {
int mode() {
  static const int value = [] {
    const auto* value = std::getenv("OPENGOTHIC_SOCIETY_WALK");
    if(value==nullptr)
      return 0;
    if(std::string_view(value)=="2")
      return 2;
    return std::string_view(value)=="1" ? 1 : 0;
    }();
  return value;
  }
}

void WorldObjects::prepareSocietyWalk(bool frozen) {
  if(mode()==0)
    return;
  if(frozen || owner.persistentSocietyEnabled()) {
    for(auto& npc:npcArr)
      if(npc->societyWalkOwned())
        npc->releaseSocietyWalk();
    societyWalkView.reset();
    return;
    }
  AnimationLod::View view;
  if(makeAnimationLodView(view))
    societyWalkView = view;
  else {
    for(auto& npc:npcArr)
      if(npc->societyWalkOwned())
        npc->releaseSocietyWalk();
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
  const auto pos = hero->position();
  const Tempest::Vec3 closest(std::clamp(pos.x,lo.x,hi.x),std::clamp(pos.y,lo.y,hi.y),std::clamp(pos.z,lo.z,hi.z));
  constexpr auto far = SocietyProjection::FarDistance;
  return (closest-pos).quadLength()>=far*far && !societyWalkView->couldSee(lo,hi);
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
      if(mode()==2)
        npc.holdSocietyWalk();
      npc.stepSocietyWalk(dt);
      ++simTiers.societyWalkSteps;
      if(!dispatch.walkSeen) {
        ++simTiers.societyWalkActors;
        dispatch.walkSeen = true;
        }
      dispatch.walkScheduled = true;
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
    if(mode()==2)
      npc.holdSocietyWalk();
    dispatch.walkScheduled = true;
    }
  }
