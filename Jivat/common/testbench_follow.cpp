#include "testbench_internal.h"

#include <algorithm>
#include <cmath>

#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace testbench_detail {

namespace {

constexpr float    Near    = 500.f; // cm from the hero: with him
constexpr float    Step    = 50.f;  // cm: less is no way made
constexpr uint64_t Stand   = 1000;  // ms without a step: stands
constexpr uint64_t TraceMs = 250;

std::string bridgeStatus() {
  std::string reply;
  aiCommand("ai status",reply);
  return reply;
  }

void trace(const FollowCheck& state,World& world,const Npc& hero,float dist) {
  const auto& npc=*state.npc;
  event("follow_trace","\"ms\":"+std::to_string(world.tickCount()-state.begun)+",\"at_cm\":"+ragdollVector(npc.position())+
    ",\"hero_cm\":"+ragdollVector(hero.position())+",\"dist_cm\":"+ragdollNumber(dist)+
    ",\"stands\":"+(state.standing?"true":"false")+",\"busy\":"+(npc.isAiBusy()?"true":"false")+
    ",\"goal\":"+jsonStr(npc.navigationGoal().kind)+
    ",\"bridge\":"+jsonStr(bridgeStatus())+
    ",\"to\":"+jsonStr(npc.currentWayPoint()!=nullptr ? npc.currentWayPoint()->name : ""));
  }

// Behind a wall he is not with him. One ray would take a doorpost or a beam for a wall.
bool isApart(const World& world,const Vec3& at,const Vec3& hero) {
  const Vec3 eyes(0,150,0);
  const auto way =hero-at;
  const auto side=Vec3(-way.z,0,way.x)*(30.f/std::max(1.f,std::hypot(way.x,way.z)));
  for(const auto& to:{eyes,Vec3(0,170,0),Vec3(0,100,0),eyes+side,eyes-side})
    if(!world.physic()->ray(at+eyes,hero+to).hasCol)
      return false;
  return true;
  }

} // namespace

// Every frame between `begin` and `end`.
void followCheckFields(FollowCheck& state,World& world,Npc& hero) {
  if(state.npc==nullptr)
    return;
  const auto  now =world.tickCount();
  const auto  at  =state.npc->position();
  const float dist=(hero.position()-at).length();
  const float step=(at-state.last).length();
  state.way+=step;state.last=at;
  if(step>state.jump) {state.jump=step;state.jumpAt=at;}
  for(const float y:{40.f,100.f,160.f})
    state.inside=std::max(state.inside,benchBoxDepth(state.doors,at+Vec3(0,y,0)));
  for(const Npc* man:state.block) {
    const auto d=man->position()-at;
    if(std::abs(d.y)<150.f)
      state.nearest=std::min(state.nearest,std::hypot(d.x,d.z));
    }
  if((at-state.from).length()>=Step || dist<=Near) {
    state.from=at;state.movedAt=now;state.standing=false;
    }
  else if(now-state.movedAt>=Stand) {
    if(!state.standing) {
      state.standing=true;++state.stops;state.stood+=now-state.movedAt;
      }
    else
      state.stood+=now-state.seen;
    state.longest=std::max(state.longest,now-state.movedAt);
    }
  state.seen=now;
  if(state.arrivedAt==0 && hero.isAiQueueEmpty() && now>state.begun+500)
    state.arrivedAt=now;
  if(dist>Near || isApart(world,at,hero.position()))
    state.caughtAt=0;
  else if(state.caughtAt==0)
    state.caughtAt=now;
  if(now>=state.traced+TraceMs) {
    state.traced=now;trace(state,world,hero,dist);
    }
  }

// Going with the hero through a door (#2419), with `ai attach`, `ai follow` and `walkto` of the scene:
// follow-check begin <npc> | block <npc> <x> <y> <z> | shut <x> <y> <z> <way x> <way z> | open |
//              end <case> <caught|apart> | verdict
bool followCheckCommand(FollowCheck& state,const std::vector<std::string>& a,World& w,Npc& pl) {
  if(a.size()<2 || a[0]!="follow-check")
    return false;
  const auto& c=a[1];
  if((c=="begin" && a.size()==3) || (c=="block" && a.size()==6)) {
    Npc* npc=findNpc(w,pl,a[2]);
    if(npc==nullptr || npc==&pl) {arenaAbort("follow-check: no such npc");return true;}
    if(c=="block") {
      // `put-at` looks for the ground from above and finds the roof here
      Vec3 floor;
      if(!characterFloor(w,Vec3(num(a,3,0),num(a,4,0),num(a,5,0)),floor)) {arenaAbort("follow-check: no floor in the door");return true;}
      npc->setInteraction(nullptr,true);
      npc->clearAiQueue();
      npc->clearState(false);
      npc->clearSpeed();
      npc->setExternalControl(true);
      npc->setPosition(floor);
      npc->setDirection(Vec3(pl.position().x-floor.x,0,pl.position().z-floor.z));
      npc->updateTransform();
      state.block.push_back(npc);
      return true;
      }
    state.npc=npc;state.last=state.from=npc->position();
    state.begun=state.movedAt=state.seen=w.tickCount();
    }
  else if(c=="shut" && a.size()==7) {
    const auto way=Vec3::normalize(Vec3(num(a,5,1),0,num(a,6,0)));
    addBenchBox(state.doors,w,Vec3(num(a,2,0),num(a,3,0)-20.f,num(a,4,0)),Vec3(-way.z,0,way.x),{260,270,40});
    }
  else if(c=="open" && a.size()==2)
    state.doors.clear();
  else if(c=="end" && a.size()==4 && (a[3]=="caught" || a[3]=="apart") && state.npc!=nullptr) {
    const auto  now   =w.tickCount();
    const float dist  =(pl.position()-state.npc->position()).length();
    const auto  status=bridgeStatus();
    const bool  follows=status.find("[follow")!=std::string::npos;
    const bool  caught=state.caughtAt!=0;
    const bool  pass  =follows && state.inside<=2.f && caught==(a[3]=="caught");
    state.failed|=!pass;
    event("follow_check","\"case\":"+jsonStr(a[2])+",\"expect\":"+jsonStr(a[3])+",\"caught\":"+(caught?"true":"false")+
      ",\"follows\":"+(follows?"true":"false")+",\"dist_cm\":"+ragdollNumber(dist)+",\"ms\":"+std::to_string(now-state.begun)+
      ",\"hero_arrived_ms\":"+std::to_string(state.arrivedAt!=0 ? state.arrivedAt-state.begun : 0)+
      ",\"caught_ms\":"+std::to_string(caught ? state.caughtAt-state.begun : 0)+
      ",\"stops\":"+std::to_string(state.stops)+",\"stood_ms\":"+std::to_string(state.stood)+
      ",\"longest_ms\":"+std::to_string(state.longest)+",\"way_cm\":"+ragdollNumber(state.way)+
      ",\"jump_cm\":"+ragdollNumber(state.jump)+",\"jump_at_cm\":"+ragdollVector(state.jumpAt)+",\"inside_cm\":"+ragdollNumber(state.inside)+
      ",\"nearest_block_cm\":"+ragdollNumber(state.block.empty() ? -1.f : state.nearest)+
      ",\"at_cm\":"+ragdollVector(state.npc->position())+",\"bridge\":"+jsonStr(status)+",\"pass\":"+(pass?"true":"false"));
    const bool failed=state.failed;
    state=FollowCheck();
    state.failed=failed;
    }
  else if(c=="verdict" && a.size()==2) {
    if(state.failed)arenaAbort("follow-check: somebody did not go with the hero as they should");
    state=FollowCheck();
    }
  else
    arenaAbort("follow-check expects begin, block, shut, open, end or verdict");
  return true;
  }

} // namespace testbench_detail
