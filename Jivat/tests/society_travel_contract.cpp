#include "society/society.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Society::Time;

void require(bool cond, const char* msg) {
  if(!cond)
    throw std::runtime_error(std::string("inter-region travel contract: ")+msg);
  }

constexpr const char* TravelWorldA = R"({"format":"society-world","version":2,"world":"TEST_A","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},
"waypoints":[
 {"id":0,"name":"HOME_A","pos":[0,0,0],"freepoint":false,"near_waypoint":null},
 {"id":1,"name":"BORDER_A","pos":[10000,0,0],"freepoint":false,"near_waypoint":null}],
"edges":[[0,1,10000],[1,0,10000]],
"objects":[
 {"id":0,"vob":"BED_A","scheme":"BEDHIGH","focus":"","pos":[0,0,0],"waypoint":0,"owner_npc":null,"owner_guild":null,"container":false}],
"npcs":[
 {"id":"T1","key":"T1#0","name":"t1","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME_A"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME_A"}]},
 {"id":"T2","key":"T2#0","name":"t2","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME_A"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME_A"}]}
]})";

constexpr const char* TravelWorldB = R"({"format":"society-world","version":2,"world":"TEST_B","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},
"waypoints":[
 {"id":0,"name":"BORDER_B","pos":[0,0,0],"freepoint":false,"near_waypoint":null},
 {"id":1,"name":"INN_B","pos":[5000,0,0],"freepoint":false,"near_waypoint":null}],
"edges":[[0,1,5000],[1,0,5000]],
"objects":[
 {"id":0,"vob":"BED_B","scheme":"BEDHIGH","focus":"","pos":[5000,0,0],"waypoint":1,"owner_npc":null,"owner_guild":null,"container":false}],
"npcs":[
 {"id":"N1","key":"N1#0","name":"n1","guild":59,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"BORDER_B"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"BORDER_B"}]}
]})";

constexpr const char* TravelConfig = R"({"format":"society-config","version":1,
"needs":[{"id":"sleep","name":"s","empty_hours":10,"low":0.35,"critical":0.15,"start":0.20,"awake_only":true}],
"states":[
 {"state":"ZS_SLEEP","kind":"anchor","asleep":true,"fill_hours":{"sleep":4}},
 {"state":"ZS_STAND","kind":"free","asleep":false,"fill_hours":{}}],
"object_kinds":[
 {"kind":"bed","schemes":["BEDHIGH"],"freepoints":[],"state":"ZS_SLEEP","fill_hours":{"sleep":4},"capacity":1,"minutes":240}],
"traits":{"cards":null,"scales":[],"middle":3,"noise":0,"decay":[]},
"decisions":{"menu":32,"travel_limit_min":10,"min_dwell_min":5,"posts_release_for_needs":false,"post_states":[],
 "no_needs_guilds":[59],"protected":null,"guild_names":{},
 "teacher":{"n":4,"m":2,"weights":{},"horizon_min":60,"travel_cost_per_min":0.005,"inertia":0.05,"temperature":0,"top":1}}})";

void stepWithTeacher(Society::Sim& sim, Time until, std::vector<Society::Event>* log = nullptr) {
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  do {
    Society::advanceToMenu(sim,batch,until);
    if(batch.size()) {
      Society::teacher(sim,batch,choices);
      Society::act(sim,choices);
      }
    const auto ev = Society::drainEvents(sim);
    if(log)
      log->insert(log->end(),ev.begin(),ev.end());
    } while(batch.size());
  }

} // namespace

void checkInterRegionTravel() {
  const auto worldA = Society::parseWorld(TravelWorldA,TravelConfig);
  const auto worldB = Society::parseWorld(TravelWorldB,TravelConfig);

  Society::SimConfig cfg;
  cfg.seed      = 12345;
  cfg.decisions = true;
  auto simA = Society::makeSim(worldA,cfg);
  auto simB = Society::makeSim(worldB,cfg);
  Society::drainEvents(simA);
  Society::drainEvents(simB);

  const uint32_t t1 = 0, t2 = 1;
  const uint32_t homeA = 0, borderA = 1;
  const uint32_t borderB = 0, innB = 1;

  // 1. Direct T1 toward BORDER_A and advance until arrival (100 m at 1 m/s = 100 s).
  Society::setTravelGoal(simA,t1,borderA);
  stepWithTeacher(simA,28800+120);
  require(simA.s.place[t1]==borderA && (simA.s.flags[t1]&Society::Moving)==0,
          "T1 did not arrive at BORDER_A after setTravelGoal");

  // 2. Export T1 from Region A and verify dormant native slot & captured need level.
  const double sleepBeforeExport = Society::needLevel(simA,t1,0);
  const auto tv = Society::exportTraveler(simA,t1,42);
  require(tv.residentId==42 && tv.needCount==1,"exported traveler metadata mismatch");
  require(std::abs(tv.needLevel[0]-sleepBeforeExport)<1e-9,"exported need level mismatch");
  require(simA.s.state[t1]==Society::NoState && simA.s.stateEnd[t1]==Society::NeverSimTime &&
          (simA.s.flags[t1]&Society::NeedInactive)!=0,"exported native slot not deactivated");

  // 3. Import into Region B and verify guest slot, preserved needs, walking, teacher & PlaceIndex.
  stepWithTeacher(simB,simA.s.now);
  const uint32_t guestSlot = Society::importTraveler(simB,tv,borderB,innB);
  require(guestSlot==worldB.npcs.size(),"first guest slot must follow native npcs");
  require(Society::isGuest(simB,guestSlot) && Society::isGuestActive(simB,guestSlot),"guest slot not active");
  require(std::abs(Society::needLevel(simB,guestSlot,0)-tv.needLevel[0])<1e-9,"guest need level not preserved");

  // Advance 10 minutes: guest walks to INN_B and teacher picks BED_B to restore low sleep.
  std::vector<Society::Event> logB;
  stepWithTeacher(simB,simB.s.now+600,&logB);
  bool guestSlept = false;
  for(const auto& e:logB)
    if(e.npc==guestSlot && e.kind==Society::EventKind::ActionChosen && e.c==0)
      guestSlept = true;
  require(guestSlept,"guest did not choose BED_B in destination region");
  require(simB.s.objectUse[0]==1,"BED_B reservation not held by sleeping guest");

  // 4. Checkpoint v3 round-trip with active guest in B and exported native + travelGoal in A.
  Society::setTravelGoal(simA,t2,borderA);
  Society::drainEvents(simA);
  Society::drainEvents(simB);
  const std::string snapA = Society::serialize(simA);
  const std::string snapB = Society::serialize(simB);
  auto simA2 = Society::makeSim(worldA,cfg);
  auto simB2 = Society::makeSim(worldB,cfg);
  Society::deserialize(simA2,snapA);
  Society::deserialize(simB2,snapB);
  require(simB2.s.guests.size()==1 && simB2.s.guests[0].residentId==42,"v3 checkpoint lost active guest");
  require(simA2.s.travelGoals.contains(t2) && simA2.s.travelGoals[t2]==borderA,"v3 checkpoint lost travelGoals");

  const Time tCheck = simB.s.now+7200;
  stepWithTeacher(simA,tCheck);
  stepWithTeacher(simA2,tCheck);
  stepWithTeacher(simB,tCheck);
  stepWithTeacher(simB2,tCheck);
  require(simA.s.place[t2]==simA2.s.place[t2] && simA.s.state[t1]==simA2.s.state[t1],
          "simA diverged after v3 checkpoint");
  require(simB.s.place[guestSlot]==simB2.s.place[guestSlot] &&
          simB.s.mode[guestSlot]==simB2.s.mode[guestSlot] &&
          std::abs(Society::needLevel(simB,guestSlot,0)-Society::needLevel(simB2,guestSlot,0))<1e-9,
          "simB guest diverged after v3 checkpoint");

  const double sleepAfterB = Society::needLevel(simB,guestSlot,0);
  require(sleepAfterB>sleepBeforeExport+0.2,"guest sleep did not recover in Region B");

  // 5. Export guest from B -> verify reservation release & freeGuests recycling.
  const auto tvBack = Society::exportTraveler(simB,guestSlot,42);
  require(!Society::isGuestActive(simB,guestSlot),"exported guest slot still active");
  require(simB.s.freeGuests.size()==1 && simB.s.freeGuests[0]==guestSlot,"guest slot not pushed to freeGuests");
  require(simB.s.objectUse[0]==0,"BED_B reservation leaked after guest export");

  Society::Traveler tv2 = tvBack;
  tv2.residentId = 99;
  const uint32_t reusedSlot = Society::importTraveler(simB,tv2,borderB,innB);
  require(reusedSlot==guestSlot && simB.s.guests.size()==1 && simB.s.freeGuests.empty(),
          "freeGuests slot was not recycled");

  // 6. Return T1 home to Region A -> verify native slot reused, no guest duplicate, recovered sleep carried home.
  Society::returnHome(simA,t1,tvBack,borderA);
  require(simA.s.guests.empty(),"returnHome must not create a duplicate guest slot");
  require(simA.s.place[t1]==borderA,"returnHome did not place resident at entryPoint");
  require(std::abs(Society::needLevel(simA,t1,0)-tvBack.needLevel[0])<1e-9,
          "returnHome did not carry recovered sleep back home");
  stepWithTeacher(simA,simA.s.now+300);
  require(simA.s.place[t1]==homeA,"returned resident did not resume home routine to HOME_A");

  std::printf("inter-region travel: A->B (sleep %.3f -> %.3f), v3 checkpoint parity ok, freeGuests recycled, returnHome ok\n",
              sleepBeforeExport,sleepAfterB);
  }
