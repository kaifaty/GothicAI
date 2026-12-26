// The society stand's core (docs/society-sim.md, «Интерфейсы → 2. Ядро на C++») on the game's data: gets the
// `society-world` v2 export from `gothic-body-runner --society-export` (GOTHIC_DIR, as the export's contract),
// loads it and checks:
// - the engine's rules the core repeats (stateEndAt, startStateAt, the routine timeline) on a small world of its own;
// - the load: the counts the runner printed for the file (and the 1053 NPCs of Khorinis);
// - a day by the routine only: every person at every 5-minute mark does the state of the entry the engine's rule
//   gives (the entry in force when the previous state ended), on the way to its point or at it; a person without a
//   routine stays at start_waypoint doing its start_aistate;
// - repeat: two runs with one seed give the same journal bytes;
// - a snapshot in the middle of the day and a restore give the same tail of the journal;
// - speed: a day of the whole world on one thread, fails above 1 s (the document's target is 0.1 s);
// - gothic-society-day plays 7 days and writes the journal and the marks;
// - needs (data/society/config.json): the rules on the small world (decay, fill only standing, sleep only awake,
//   traits, guild weights, noise from the seed, moments of crossings); on the game's data an empty config gives the
//   routine-only journal and marks byte for byte, with needs the routine is the same event for event, every
//   threshold in the journal is at the moment a recomputation from the journal gives and none is missing, the
//   marks' levels are the recomputed ones and in 0..1, repeat and snapshot hold, a day takes under 0.5 s;
// - decisions (the config's `decisions` section): a day with the teacher repeats byte for byte and a snapshot gives
//   the same tail; a choice out of its mask throws; a policy that always takes the routine gives the routine-only
//   run (events by NPC and marks); with the teacher the NPCs that never decide (the protected, those without a
//   routine, monsters) do their routine-only day event for event and mark for mark; a day with the teacher takes
//   under 0.5 s; gothic-society-day --policy teacher plays 7 days;
// - places on a small world of its own with decisions: a routine's user holds its place (closed to a decider), lets it
//   go when it leaves (it opens, or a routine's user waiting there takes it at once) and holds none while its next entry
//   waits for a decision; a chosen activity there gives way to it, on the way and at the place, and its NPC is asked
//   again at that second and does what it chooses then; holders within capacity; closed places do not hide an allowed one farther away; the travel
//   limit holds for the whole walk (an option's travel is the rest of a walk under way and the walk from its end); an activity that broke into an anchor entry ends as its need rises above low
//   (AboveLow), not at the setpoint; the routine-only run writes no place events.
// - the recheck on a small world of its own: a decider whose routine, taken for a critical need, does not fill another
//   is asked again recheck_min after each decision; in an anchor entry only a critical need asks, a guard on its post
//   never; the teacher's walk back on another: an option's walk back to the routine's point from the menu's waynet
//   search, and with it in the window going back wins where a short activity nearby wins without it.
#include "society/journal.h"
#include "society/society.h"
#include "society/encounters.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using Society::Time;
using Clock = std::chrono::steady_clock;

constexpr size_t WorldNpcs   = 1053; // the startup scripts insert every NPC of Khorinis (docs/world-streaming.md)
constexpr double DayLimit    = 1.0;  // seconds; the document's target is 0.1 s
constexpr int    WarmDays    = 20;
constexpr int    PrintLimit  = 20;
constexpr uint64_t Seed      = 1;
constexpr unsigned long ToolDays = 7;
constexpr double NeedsDayLimit = 0.5; // seconds: a day of the whole world with needs (the document's target)
// People without a single routine entry, as in day_people.json; another number fails. Their own criterion is
// checked: they stay at start_waypoint all day, not on the way, doing their start_aistate as the core resolves it
// (22 bandits ZS_BANDIT, 23 orcs ZS_MM_ALLSCHEDULER with their mm_schedule); each must have one.
constexpr size_t PeopleWithoutRoutine = 45;

int failures = 0;

void fail(const std::string& what) {
  std::printf("FAIL: %s\n",what.c_str());
  ++failures;
  }

void need(bool condition, const std::string& what) {
  if(!condition)
    throw std::runtime_error(what);
  }

double since(Clock::time_point from) {
  return std::chrono::duration<double>(Clock::now()-from).count();
  }

std::string read(const fs::path& path) {
  std::ifstream in(path,std::ios::binary);
  need(bool(in),"cannot read "+path.string());
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
  }

std::string shellQuote(const std::string& s) {
  std::string ret = "'";
  for(char c:s)
    ret += c=='\'' ? std::string("'\\''") : std::string(1,c);
  return ret+"'";
  }

std::vector<std::string> lines(const std::string& text) {
  std::vector<std::string> ret;
  std::istringstream in(text);
  for(std::string line; std::getline(in,line);)
    ret.push_back(line);
  return ret;
  }

// "+HH:MM" since the start.
std::string clock(const Society::World& w, Time t) {
  const Time d = t-w.startTime();
  char buf[32];
  std::snprintf(buf,sizeof(buf),"+%02lld:%02lld:%02lld",(long long)(d/3600),(long long)(d/60%60),(long long)(d%60));
  return buf;
  }

std::string pointName(const Society::World& w, uint32_t p) {
  return p==Society::NoPoint ? std::string("-") : w.points.name[p];
  }

// --- The export ------------------------------------------------------------------------------------------

struct Counts {
  size_t waypoints = 0, freepoints = 0, edges = 0, objects = 0, containers = 0, owned = 0;
  size_t npcs = 0, people = 0, entries = 0, unresolved = 0;
  };

// Runs the runner once and reads its "society export:" line: the counts it wrote into the file.
Counts exportWorld(const std::string& gothic, const fs::path& out, const fs::path& log) {
  const auto cmd = shellQuote(SOCIETY_RUNNER)+" -g "+shellQuote(gothic)+" --world NEWWORLD.ZEN --society-export "+
                   shellQuote(out.string())+" >"+shellQuote(log.string())+" 2>&1";
  const auto from = Clock::now();
  const int  rc   = std::system(cmd.c_str());
  const auto sec  = since(from);
  std::string text;
  try { text = read(log); } catch(const std::exception&) {}
  const auto all = lines(text);
  if(rc!=0) {
    for(size_t i=all.size()>40 ? all.size()-40 : 0; i<all.size(); ++i)
      std::printf("  | %s\n",all[i].c_str());
    throw std::runtime_error("gothic-body-runner --society-export exited with "+std::to_string(rc));
    }
  Counts c;
  bool found = false;
  for(const auto& line:all) {
    if(line.rfind("society export:",0)!=0)
      continue;
    std::printf("%s\n",line.c_str());
    const auto at = line.find("waypoints=");
    need(at!=std::string::npos,"the runner's society export line has no counts");
    found = std::sscanf(line.c_str()+at,"waypoints=%zu (freepoints %zu) edges=%zu objects=%zu (containers %zu, owned %zu) "
                        "npcs=%zu (people %zu, routine entries %zu, unresolved points %zu",&c.waypoints,&c.freepoints,
                        &c.edges,&c.objects,&c.containers,&c.owned,&c.npcs,&c.people,&c.entries,&c.unresolved)==10;
    }
  need(found,"the runner printed no society export line with counts");
  std::printf("runner wall time: %.1f s\n",sec);
  return c;
  }

void same(const char* what, size_t core, size_t runner) {
  if(core!=runner)
    fail(std::string(what)+": the core loaded "+std::to_string(core)+", the runner wrote "+std::to_string(runner));
  }

void checkLoad(const Society::World& w, const Counts& c, double seconds) {
  std::printf("loaded %zu bytes (hash %016" PRIx64 ") in %.1f ms; world %s, base %s, engine %s, start day %lld %02d:%02d, "
              "clock %.1f, walk %.1f cm/s\n",w.exportBytes,w.exportHash,seconds*1000.0,w.worldName.c_str(),
              w.dataFingerprint.c_str(),w.engineCommit.c_str(),(long long)w.startDay,w.startMinute/60,w.startMinute%60,
              w.clockRate,w.walkCmPerS);
  std::printf("waypoints: %zu (waynet %zu, freepoints %zu)\n",w.points.size(),w.points.size()-w.freepoints,w.freepoints);
  std::printf("edges: %zu directed (%zu pairs); waynet components: %zu\n",w.edgeTo.size(),w.edgeTo.size()/2,w.components);
  std::printf("objects: %zu, containers %zu, with an owner %zu\n",w.objects.size(),w.containers,w.ownedObjects);
  std::printf("npcs: %zu\n",w.npcs.size());
  std::printf("people: %zu; routine entries of all NPCs: %zu; with waypoint null: %zu; people's entries: %zu; states: %zu\n",
              w.people,w.routines.size(),w.unresolvedEntries,w.peopleEntries,w.stateNames.size());
  same("waypoints",w.points.size(),c.waypoints);
  same("freepoints",w.freepoints,c.freepoints);
  same("edges",w.edgeTo.size(),c.edges);
  same("objects",w.objects.size(),c.objects);
  same("containers",w.containers,c.containers);
  same("objects with an owner",w.ownedObjects,c.owned);
  same("npcs",w.npcs.size(),c.npcs);
  same("people",w.people,c.people);
  same("routine entries",w.routines.size(),c.entries);
  same("entries with waypoint null",w.unresolvedEntries,c.unresolved);
  if(w.npcs.size()!=WorldNpcs)
    fail("the world must have all "+std::to_string(WorldNpcs)+" NPCs, the export has "+std::to_string(w.npcs.size()));
  if(w.startMinute!=480 || w.startDay!=0)
    fail("the export must start at day 0, 08:00");
  size_t aistates = 0, schedules = 0;
  double slow = 1e9, fast = 0;
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    aistates  += w.npcs.startState[i]!=Society::NoState ? 1 : 0;
    schedules += w.npcs.scheduleBegin[i+1]>w.npcs.scheduleBegin[i] ? 1 : 0;
    if(w.npcs.person[i]) {
      slow = std::min(slow,w.npcs.walkCmPerS[i]);
      fast = std::max(fast,w.npcs.walkCmPerS[i]);
      }
    }
  std::printf("export v%d: %zu NPCs with start_aistate, %zu with mm_schedule (%zu windows); people walk %.1f..%.1f cm/s\n",
              w.version,aistates,schedules,w.schedules.size(),slow,fast);
  if(w.version!=3 || aistates==0 || schedules==0 || !(slow<fast))
    fail("the export must be v3 with start_aistate, mm_schedule and the people's own walk speeds");
  }

// --- Travel time -----------------------------------------------------------------------------------------

void checkTravelTime() {
  struct Case { int64_t cm; double walk, clock; Time seconds; };
  // 100 m at 1 m/s is 100 s of the world's tick, 1450 game seconds at 14.5; 11.31 m at 113.1 cm/s is 10 s, 145.
  const Case cases[] = {{10000,100.0,14.5,1450},{1131,113.1,14.5,145},{0,113.1,14.5,0},{-5,113.1,14.5,0},
                        {4,113.1,14.5,1},{3,113.1,14.5,0},{5000,113.1,1.0,44}};
  for(const auto& c:cases) {
    const auto got = Society::travelSeconds(c.cm,c.walk,c.clock);
    if(got!=c.seconds)
      fail("travelSeconds("+std::to_string(c.cm)+" cm, "+std::to_string(c.walk)+" cm/s, clock "+std::to_string(c.clock)+
           ") = "+std::to_string(got)+", expected "+std::to_string(c.seconds));
    }
  std::printf("travel time: length / walk x clock in whole game seconds: 100 m at 100 cm/s = 1450 s; checked %zu cases\n",
              sizeof(cases)/sizeof(cases[0]));
  }

// --- The engine's rules on a small world ------------------------------------------------------------------

// Two points and four NPCs: a routine without gaps, one with a gap (the entry that ended last is in force, and its
// state runs until the same time tomorrow), one over midnight, and a monster schedule.
constexpr const char* RulesWorld = R"({"format":"society-world","version":2,"world":"RULES.ZEN","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":14.5},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},
"waypoints":[{"id":0,"name":"A","pos":[0,0,0],"freepoint":false,"near_waypoint":null},
{"id":1,"name":"B","pos":[10000,0,0],"freepoint":false,"near_waypoint":null}],
"edges":[[0,1,10000],[1,0,10000]],"objects":[],
"npcs":[
{"id":"DAY","key":"DAY#0","name":"d","guild":1,"person":true,"start_waypoint":1,"start_aistate":null,"walk_cm_per_s":50.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_WORK","waypoint":1,"waypoint_name":"B"},{"start":1200,"end":480,"state":"ZS_GOTOBED","waypoint":0,"waypoint_name":"A"}]},
{"id":"GAP","key":"GAP#0","name":"g","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":420,"end":960,"state":"ZS_WORK","waypoint":0,"waypoint_name":"A"},{"start":967,"end":420,"state":"ZS_TALK","waypoint":1,"waypoint_name":"B"}]},
{"id":"ORC","key":"ORC#0","name":"o","guild":60,"person":true,"start_waypoint":1,"start_aistate":"ZS_MM_ALLSCHEDULER","walk_cm_per_s":0.0,
 "mm_schedule":[["ZS_MM_RTN_SLEEP",22,6],["ZS_MM_RTN_REST",0,0],["ZS_MM_RTN_ROAM",0,0],["ZS_MM_RTN_EATGROUND",6,22]],"routine":[]},
{"id":"BDT","key":"BDT#0","name":"b","guild":1,"person":true,"start_waypoint":1,"start_aistate":"ZS_BANDIT","walk_cm_per_s":0.0,"mm_schedule":null,"routine":[]}
]})";

void checkRules() {
  const auto w = Society::parseWorld(RulesWorld);
  const auto hm = [](int day, int h, int m) { return Time(day)*Society::DaySeconds+Time(h)*3600+Time(m)*60; };
  const auto name = [&](uint16_t s) { return s==Society::NoState ? std::string("-") : w.stateNames[s]; };
  const auto expect = [&](const std::string& what, const std::string& got, const std::string& want) {
    if(got!=want)
      fail("rules: "+what+" is "+got+", expected "+want);
    };
  const auto clock = [](Time t) {
    char buf[32];
    std::snprintf(buf,sizeof(buf),"day %lld %02lld:%02lld",(long long)(t/Society::DaySeconds),
                  (long long)(t%Society::DaySeconds/3600),(long long)(t%3600/60));
    return std::string(buf);
    };
  // Npc::endTime: a routine without gaps ends its state at the entry's end, over midnight too.
  expect("DAY's work started at 08:00 ends",clock(Society::stateEndAt(w,0,0,hm(0,8,0))),clock(hm(0,20,0)));
  expect("DAY's bed started at 20:00 ends",clock(Society::stateEndAt(w,0,1,hm(0,20,0))),clock(hm(1,8,0)));
  expect("DAY's bed started at 02:00 ends",clock(Society::stateEndAt(w,0,1,hm(1,2,0))),clock(hm(1,8,0)));
  // A gap (16:00-16:07): the entry that ended last is in force and its state runs until 16:00 tomorrow.
  const auto gapEntry = Society::routineAt(w,1,hm(0,16,3));
  expect("GAP's entry in the gap",std::to_string(gapEntry),"0");
  expect("GAP's work restarted at 16:00:20 ends",clock(Society::stateEndAt(w,1,0,hm(0,16,0)+20)),clock(hm(1,16,0)));
  expect("GAP's entry at 16:07",std::to_string(Society::routineAt(w,1,hm(0,16,7))),"1");
  // The NPC's own walk speed, the world's median for 0.
  expect("DAY's walk",std::to_string(int(w.npcs.walkCmPerS[0])),"50");
  expect("GAP's walk (none of its own)",std::to_string(int(w.npcs.walkCmPerS[1])),"100");
  // start_aistate: the monster dispatcher picks by its hours (Wld_IsTime), a plain state stays.
  expect("ORC at 08:00",name(Society::startStateAt(w,2,hm(0,8,0))),"ZS_MM_RTN_EATGROUND");
  expect("ORC at 23:00",name(Society::startStateAt(w,2,hm(0,23,0))),"ZS_MM_RTN_SLEEP");
  expect("ORC at 06:00",name(Society::startStateAt(w,2,hm(1,6,0))),"ZS_MM_RTN_EATGROUND");
  expect("BDT",name(Society::startStateAt(w,3,hm(0,8,0))),"ZS_BANDIT");
  const auto gotobed = std::lower_bound(w.stateNames.begin(),w.stateNames.end(),std::string("ZS_GOTOBED"));
  expect("ZS_GOTOBED's follow-on",name(w.followState[size_t(gotobed-w.stateNames.begin())]),"ZS_SLEEP");

  // A day of that world: DAY works at B from the start; at 20:00 its state ends, after StartDelay it goes to bed at
  // A, 100 m at its own 50 cm/s (2900 game s), and once there it sleeps.
  Society::SimConfig config;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  const auto at = [&](uint32_t i) {
    return name(sim.s.state[i])+((sim.s.flags[i] & Society::Moving)!=0 ? " moving" : " at "+w.points.name[sim.s.place[i]]);
    };
  Society::advance(sim,batch,hm(0,8,1));
  expect("DAY at 08:01",at(0),"ZS_WORK at B");
  Society::advance(sim,batch,hm(0,20,0)+Society::StartDelay-1);
  expect("DAY just before its state's end and the delay",at(0),"ZS_WORK at B");
  Society::advance(sim,batch,hm(0,20,1));
  expect("DAY at 20:01",at(0),"ZS_GOTOBED moving");
  // Same routine and speed share a clock; changing just the speed needs another clock.
  std::string exportRows=RulesWorld;
  const auto begin=exportRows.find("{\"id\":\"DAY\"");
  const auto end=exportRows.find("}]}",begin)+3;
  auto clone=exportRows.substr(begin,end-begin);
  clone.replace(clone.find("DAY#0"),5,"DAY#1");
  auto faster=clone;
  faster.replace(faster.find("DAY#1"),5,"DAY#2");
  faster.replace(faster.find("50.0"),4,"99.0");
  exportRows.insert(end,","+clone+","+faster);
  Society::DistrictResidents residents;
  const auto shared=Society::parseRoutineDistrict(exportRows,residents);
  const auto separate=Society::parseWorld(exportRows);
  auto clocks=Society::makeSim(shared,config), individuals=Society::makeSim(separate,config);
  need(residents.key==separate.npcs.key && residents.clock[0]==residents.clock[1] &&
       residents.clock[0]!=residents.clock[2] && shared.npcs.size()+1==separate.npcs.size(),
       "district lost a resident identity or merged different walk speeds");
  for(const auto when:{hm(0,20,0)+19,hm(0,20,0)+20,hm(0,20,4),hm(0,21,0)}) {
    Society::advance(clocks,batch,when);
    Society::advance(individuals,batch,when);
    for(uint32_t i=0;i<separate.npcs.size();++i) {
      const auto k=residents.clock[i];
      need(Society::position(clocks,k)==Society::position(individuals,i) &&
           clocks.s.state[k]==individuals.s.state[i] && clocks.s.arrive[k]==individuals.s.arrive[i],
           "district state differs from individual simulation across a routine change");
      }
    if(when==hm(0,20,4)) {
      const auto whole=Society::location(clocks,residents.clock[0]);
      const auto half=Society::location(clocks,residents.clock[0],500);
      need(whole.from==half.from && whole.to==half.to && whole.at!=half.at &&
           half.at==Society::location(individuals,1,500).at,"subsecond moving resident query");
      }
    }
  expect("DAY's walk to bed, game s after 20:00",std::to_string(sim.s.arrive[0]-hm(0,20,0)),
         std::to_string(Society::StartDelay+2900));
  Society::advance(sim,batch,hm(0,21,0));
  expect("DAY at 21:00",at(0),"ZS_SLEEP at A");
  // GAP: its work restarted in the gap at 16:00; on the next day at 16:30 the entry in force is the talk at B, but it
  // keeps working at A, as the engine's VLK_430 keeps cooking.
  Society::advance(sim,batch,hm(1,16,30));
  expect("GAP on day 1 at 16:30",at(1)+" entry "+std::to_string(sim.s.entry[1]),"ZS_WORK at A entry 1");
  expect("ORC on day 1 at 16:30",at(2),"ZS_MM_RTN_EATGROUND at B");
  expect("BDT on day 1 at 16:30",at(3),"ZS_BANDIT at B");
  // The same start_aistate starts anew every StartStateSeconds+StartDelay from 08:00: last at 16:02:40.
  expect("BDT's state began",clock(sim.s.stateStart[3])+std::to_string(sim.s.stateStart[3]%60),
         clock(hm(1,16,2))+"40");
  Society::advance(sim,batch,hm(2,0,30));
  expect("ORC on day 2 at 00:30 (picked anew every four hours from 08:00)",at(2),"ZS_MM_RTN_SLEEP at B");
  std::printf("rules: Npc::endTime with a gap and over midnight, own walk speed, start_aistate and the monster schedule, "
              "ZS_GOTOBED -> ZS_SLEEP, the start delay %lld s: checked on a world of 4 NPCs\n",(long long)Society::StartDelay);
  }

// --- A day with marks ------------------------------------------------------------------------------------

struct MarkStats {
  size_t marks = 0, rows = 0, moving = 0, atPoint = 0, nearPoint = 0, substitute = 0, nullPoint = 0, followOn = 0;
  size_t otherEntry = 0, stayRows = 0, violations = 0;
  std::set<uint32_t> substitutePeople, noRoutinePeople, otherEntryPeople;
  std::map<std::string,size_t> startStates;
  };

void violation(const Society::World& w, MarkStats& st, Time t, uint32_t npc, const std::string& what) {
  if(++st.violations<=size_t(PrintLimit))
    std::printf("  %s %s: %s\n",clock(w,t).c_str(),w.npcs.key[npc].c_str(),what.c_str());
  }

// The engine's rule replayed on its own: a state runs until stateEndAt of its entry, then after StartDelay the entry
// in force (routineAt) starts its state; without a routine start_aistate starts again every StartStateSeconds.
// Returns the entry whose state is done at `t` and when that state began.
std::pair<uint16_t,Time> stateEntryAt(const Society::World& w, uint32_t npc, Time t) {
  Time     begin = w.startTime();
  uint16_t entry = Society::routineAt(w,npc,begin);
  for(;;) {
    const Time next = Society::stateEndAt(w,npc,entry,begin)+Society::StartDelay;
    if(next>t)
      return {entry,begin};
    begin = next;
    entry = Society::routineAt(w,npc,begin);
    }
  }

Time startStateBegin(const Society::World& w, Time t) {
  const Time period = Society::StartStateSeconds+Society::StartDelay;
  return w.startTime()+(t-w.startTime())/period*period;
  }

// Every person with a routine: the entry in force is the timeline's (Npc::currentRoutine); the state is that of the
// entry the engine's rule gives (stateEntryAt) or its follow-on (ZS_GOTOBED -> ZS_SLEEP) standing; it is on the way,
// or at that entry's point (within NearPointCm counts: no walk), or does an entry with `waypoint: null` where it
// stands; until its first walk it may stand at start_waypoint instead (the engine's placement, Npc::resetPositionToTA,
// takes the next point when that one is taken).
// Every person without a routine: at start_waypoint, not on the way, doing startStateAt of its last start.
void checkMark(const Society::World& w, const Society::Sim& sim, MarkStats& st) {
  const auto& s = sim.s;
  const Time  t = s.now;
  ++st.marks;
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    if(!w.npcs.person[i])
      continue;
    if(w.entryCount(i)==0) {
      ++st.stayRows;
      st.noRoutinePeople.insert(i);
      const auto want = Society::startStateAt(w,i,startStateBegin(w,t));
      if(want==Society::NoState)
        violation(w,st,t,i,"has neither a routine nor a start_aistate");
      else if(t==w.startTime())
        ++st.startStates[w.stateNames[want]];
      if(s.entry[i]!=Society::NoEntry || (s.flags[i] & Society::Moving)!=0 || s.place[i]!=w.npcs.startPoint[i] ||
         s.state[i]!=want)
        violation(w,st,t,i,"has no routine but left start_waypoint "+pointName(w,w.npcs.startPoint[i])+" or does "+
                  (s.state[i]==Society::NoState ? std::string("nothing") : w.stateNames[s.state[i]])+" instead of "+
                  (want==Society::NoState ? std::string("nothing") : w.stateNames[want]));
      continue;
      }
    ++st.rows;
    const auto e      = Society::entryAt(w,i,t);
    const auto direct = Society::routineAt(w,i,t);
    if(e!=direct) {
      violation(w,st,t,i,"the timeline's entry "+std::to_string(e)+" is not Npc::currentRoutine's "+std::to_string(direct));
      continue;
      }
    if(s.entry[i]!=e) {
      violation(w,st,t,i,"has entry "+std::to_string(s.entry[i])+" in force, the timeline's is "+std::to_string(e));
      continue;
      }
    const auto [k,began] = stateEntryAt(w,i,t);
    if(s.stateEntry[i]!=k) {
      violation(w,st,t,i,"does the state of entry "+std::to_string(s.stateEntry[i])+", the engine's rule gives "+
                std::to_string(k)+" (begun "+clock(w,began)+")");
      continue;
      }
    // Past the entry's start delay the state is another entry's only in a gap of the routine: its state runs on.
    if(k!=e && Society::stateEndAt(w,i,k,began)>t) {
      ++st.otherEntry;
      st.otherEntryPeople.insert(i);
      }
    const auto idx    = w.entryIndex(i,k);
    const auto state  = w.routines.state[idx];
    const auto follow = w.followState[state];
    const bool moving = (s.flags[i] & Society::Moving)!=0;
    if(s.state[i]!=state && !(s.state[i]==follow && follow!=Society::NoState && !moving)) {
      violation(w,st,t,i,std::string(moving ? "on the way" : "at "+pointName(w,s.place[i]))+" does "+
                (s.state[i]==Society::NoState ? std::string("nothing") : w.stateNames[s.state[i]])+
                ", the entry's state is "+w.stateNames[state]);
      continue;
      }
    st.followOn += s.state[i]==follow ? 1 : 0;
    if(moving) {
      ++st.moving;
      continue;
      }
    const auto point = w.routines.point[idx];
    if(point==Society::NoPoint)
      ++st.nullPoint;
    else if(s.place[i]==point)
      ++st.atPoint;
    else if(std::hypot(double(w.points.pos[point][0])-w.points.pos[s.place[i]][0],
                       double(w.points.pos[point][1])-w.points.pos[s.place[i]][1],
                       double(w.points.pos[point][2])-w.points.pos[s.place[i]][2])<=double(Society::NearPointCm))
      ++st.nearPoint;
    else if((s.flags[i] & Society::AtStart)!=0 && s.place[i]==w.npcs.startPoint[i]) {
      ++st.substitute;
      st.substitutePeople.insert(i);
      }
    else
      violation(w,st,t,i,"stands at "+pointName(w,s.place[i])+", the entry's point is "+pointName(w,point));
    }
  }

struct Day {
  std::string         journal;
  std::string         marks;          // society-marks.csv of the day
  std::vector<size_t> movingAtMark;   // all NPCs on the way at each mark
  std::vector<size_t> eventsAtMark;   // events up to and including each mark
  std::vector<Society::Event> events;
  std::vector<double> decay;          // the sim's State::needDecay after reset
  };

Day dayWithMarks(const Society::World& w) {
  Society::SimConfig config;
  config.seed = Seed;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  Day day;
  day.journal = Society::Journal::header(w,Seed);
  day.marks   = Society::Marks::header(w);
  need(day.marks.find("t_min,key,routine,")==0 && day.marks.find(",z,display_name")!=std::string::npos,
       "marks must keep the stable key separate from the display name");
  const size_t nNeeds = Society::needCount(w);
  day.decay.resize(w.npcs.size()*nNeeds);
  for(uint32_t i=0; i<w.npcs.size(); ++i)
    for(size_t k=0; k<nNeeds; ++k)
      day.decay[size_t(i)*nNeeds+k] = Society::needDecay(sim,i,k);
  MarkStats st;
  const auto take = [&]() {
    const auto ev = Society::drainEvents(sim);
    Society::Journal::append(day.journal,ev);
    day.events.insert(day.events.end(),ev.begin(),ev.end());
    day.eventsAtMark.push_back(day.events.size());
    Society::Marks::append(day.marks,sim);
    checkMark(w,sim,st);
    size_t moving = 0;
    for(auto f:sim.s.flags)
      moving += (f & Society::Moving)!=0 ? 1 : 0;
    day.movingAtMark.push_back(moving);
    };
  take();
  const Time start = w.startTime();
  for(Time t=start+Society::Marks::Period; t<=start+Society::DaySeconds; t+=Society::Marks::Period) {
    Society::advance(sim,batch,t);
    take();
    }
  std::printf("day by the routine, %zu marks: %zu people checked: %zu by routine, %zu stay at start; by routine %zu rows "
              "(on the way %zu, at the entry's point %zu, within %lld cm of it %zu, at the start placement instead of it "
              "%zu (%zu people), entry with waypoint null %zu; doing the follow-on state %zu; doing the state of an entry "
              "that is no longer in force and has not ended %zu (%zu people: a gap in the routine)), stay at start %zu rows; "
              "violations %zu\n",st.marks,w.people,w.people-st.noRoutinePeople.size(),st.noRoutinePeople.size(),st.rows,
              st.moving,st.atPoint,(long long)Society::NearPointCm,st.nearPoint,st.substitute,st.substitutePeople.size(),
              st.nullPoint,st.followOn,st.otherEntry,st.otherEntryPeople.size(),st.stayRows,st.violations);
  std::string kept;
  for(auto i:st.otherEntryPeople)
    kept += (kept.empty() ? "" : ", ")+w.npcs.key[i];
  std::printf("  kept by a gap in the routine: %s\n",kept.c_str());
  std::string starts;
  for(const auto& [name,n]:st.startStates)
    starts += (starts.empty() ? "" : ", ")+name+" "+std::to_string(n);
  std::printf("  people without a routine at the start: %s\n",starts.c_str());
  if(st.noRoutinePeople.size()!=PeopleWithoutRoutine)
    fail(std::to_string(st.noRoutinePeople.size())+" people have no routine, expected "+std::to_string(PeopleWithoutRoutine));
  if(st.followOn==0 || st.otherEntry==0)
    fail("a day by the routine must have people asleep (ZS_GOTOBED -> ZS_SLEEP) and people kept by a gap in their routine");
  if(!st.substitutePeople.empty()) {
    std::string list;
    size_t n = 0;
    for(auto i:st.substitutePeople)
      if(n++<8)
        list += (list.empty() ? "" : ", ")+w.npcs.key[i]+" at "+pointName(w,w.npcs.startPoint[i])+" for "+
                pointName(w,w.routines.point[w.entryIndex(i,Society::entryAt(w,i,start))]);
    std::printf("  start placement instead of the entry's point, e.g. %s\n",list.c_str());
    }
  if(st.violations>0)
    fail(std::to_string(st.violations)+" person-marks break their criterion (by routine or stay at start)");
  if(st.moving==0 || st.atPoint==0)
    fail("a day by the routine must have people on the way and at their points");

  // What the day was made of.
  std::map<Society::EventKind,size_t> kinds;
  std::vector<Time> trips;
  Time longest = -1;
  const Society::Event* longestTrip = nullptr;
  std::vector<const Society::Event*> jumps;
  for(const auto& e:day.events) {
    ++kinds[e.kind];
    if(e.kind==Society::EventKind::TravelStarted) {
      trips.push_back(e.c-e.time);
      if(e.c-e.time>longest) {
        longest     = e.c-e.time;
        longestTrip = &e;
        }
      }
    if(e.kind==Society::EventKind::Teleported && e.reason==uint8_t(Society::TeleportReason::OtherComponent))
      jumps.push_back(&e);
    }
  std::string text;
  for(const auto& [k,n]:kinds)
    text += (text.empty() ? "" : ", ")+std::string(Society::eventName(k))+" "+std::to_string(n);
  std::printf("events of the day: %zu (%s)\n",day.events.size(),text.c_str());
  if(!trips.empty()) {
    std::sort(trips.begin(),trips.end());
    std::printf("walks: %zu, game minutes median %.1f, p90 %.1f, max %.1f (%s %s -> %s)\n",trips.size(),
                double(trips[trips.size()/2])/60.0,double(trips[trips.size()*9/10])/60.0,double(longest)/60.0,
                w.npcs.key[longestTrip->npc].c_str(),pointName(w,longestTrip->a).c_str(),pointName(w,longestTrip->b).c_str());
    }
  std::printf("teleports to another waynet component: %zu\n",jumps.size());
  for(size_t i=0; i<jumps.size() && i<size_t(PrintLimit); ++i)
    std::printf("  %s %s: %s -> %s\n",clock(w,jumps[i]->time).c_str(),w.npcs.key[jumps[i]->npc].c_str(),
                pointName(w,jumps[i]->a).c_str(),pointName(w,jumps[i]->b).c_str());
  return day;
  }

// --- Repeat and snapshot ---------------------------------------------------------------------------------

std::string wholeDay(const Society::World& w) {
  Society::SimConfig config;
  config.seed = Seed;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  std::string ret = Society::Journal::header(w,Seed);
  Society::advance(sim,batch,w.startTime()+Society::DaySeconds);
  Society::Journal::append(ret,Society::drainEvents(sim));
  return ret;
  }

void sameBytes(const char* what, const std::string& a, const std::string& b) {
  if(a==b)
    return;
  size_t at = 0;
  while(at<a.size() && at<b.size() && a[at]==b[at])
    ++at;
  fail(std::string(what)+": "+std::to_string(a.size())+" and "+std::to_string(b.size())+" bytes, first difference at byte "+
       std::to_string(at));
  }

void checkRepeat(const Society::World& w, const Day& day) {
  const auto again = wholeDay(w);
  sameBytes("two runs with one seed (marks every 5 minutes, then one advance over the day) give different journals",
            day.journal,again);
  if(day.journal==again)
    std::printf("repeat: two runs with seed %" PRIu64 " give the same journal, %zu bytes (%zu events)\n",Seed,again.size(),
                day.events.size());
  }

void checkSnapshot(const Society::World& w, const Day& day) {
  // In the middle of the busiest walking of the day, so that walks are cut by the snapshot.
  const auto marks = day.movingAtMark.size();
  size_t best = marks/4;
  for(size_t i=marks/4; i<marks*3/4; ++i)
    if(day.movingAtMark[i]>day.movingAtMark[best])
      best = i;
  const Time at = w.startTime()+Time(best)*Society::Marks::Period+150;

  Society::SimConfig config;
  config.seed = Seed;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  const Time end = w.startTime()+Society::DaySeconds;
  std::string head = Society::Journal::header(w,Seed);
  Society::advance(sim,batch,at);
  Society::Journal::append(head,Society::drainEvents(sim));
  size_t moving = 0;
  for(auto f:sim.s.flags)
    moving += (f & Society::Moving)!=0 ? 1 : 0;
  const auto snap = Society::save(sim);
  std::string tail1, tail2;
  Society::advance(sim,batch,end);
  Society::Journal::append(tail1,Society::drainEvents(sim));
  Society::restore(sim,snap);
  if(sim.s.now!=at)
    fail("restore did not return the time of the snapshot");
  Society::advance(sim,batch,end);
  Society::Journal::append(tail2,Society::drainEvents(sim));
  sameBytes("the tail after a restore differs from the tail before it",tail1,tail2);
  sameBytes("the journal cut by a snapshot differs from the whole day's",day.journal,head+tail1);
  Society::restore(sim,snap);
  const auto persisted = Society::serialize(sim);
  Society::reset(sim,Seed+1);
  Society::deserialize(sim,persisted);
  std::string diskTail;
  Society::advance(sim,batch,end);
  Society::Journal::append(diskTail,Society::drainEvents(sim));
  sameBytes("the tail after a durable restore differs from the original",tail1,diskTail);
  if(tail1==tail2 && day.journal==head+tail1)
    std::printf("snapshot at %s (%zu NPCs on the way, %zu queued): the tail after a restore is the same %zu bytes "
                "(%zu events), head and tail give the whole day's journal\n",clock(w,at).c_str(),moving,
                snap.state.queue.size(),tail2.size(),tail2.size()/Society::Journal::RecordBytes);
  if(moving==0)
    fail("the snapshot must cut walks: nobody is on the way at "+clock(w,at));
  }

// --- Speed -----------------------------------------------------------------------------------------------

void checkSpeed(const Society::World& w, double limit) {
  Society::SimConfig config;
  config.seed = Seed;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  const Time end = w.startTime()+Society::DaySeconds;
  const auto oneDay = [&]() {
    const auto from = Clock::now();
    Society::reset(sim,Seed);
    Society::advance(sim,batch,end);
    const auto ev = Society::drainEvents(sim);
    const double sec = since(from);
    return std::make_pair(sec,ev.size());
    };
  const auto [cold,events] = oneDay();
  const size_t searches = sim.paths.searches();
  std::vector<double> warm;
  for(int i=0; i<WarmDays; ++i)
    warm.push_back(oneDay().first);
  std::sort(warm.begin(),warm.end());
  const double median = warm[warm.size()/2];
  const bool needs = Society::needCount(w)>0;
  const double target = needs ? NeedsDayLimit : 0.1;
  std::printf("speed%s: a day of the whole world (%zu NPCs) on one thread: %.2f ms with an empty path cache (%zu Dijkstra "
              "searches), %.2f ms median and %.2f ms min over %d more days; %zu events and %" PRIu64 " queue pops a day; "
              "%.2f M events/s (median); limit %.1f s, target %.1f s: %s\n",needs ? " with needs" : "",w.npcs.size(),
              cold*1000.0,searches,median*1000.0,warm.front()*1000.0,WarmDays,events,sim.s.processed,
              median>0 ? double(events)/median/1e6 : 0.0,limit,target,std::max(cold,median)<=target ? "met" : "not met");
  if(cold>limit || median>limit)
    fail(std::string("a day of the whole world")+(needs ? " with needs" : "")+" must take under "+std::to_string(limit)+" s");
  }

// --- Needs on the small world ------------------------------------------------------------------------------

// The rules world with five needs: food and work fall from 1 at 08:00; DAY (guild 1, a card with talk 5) works at
// B 08:00-20:00, walks 2900 s to bed at A and sleeps; its faith has guild weight 0. CARDS and NOISE are filled in.
constexpr const char* RulesConfig = R"({"format":"society-config","version":1,
"needs":[
 {"id":"food","name":"f","empty_hours":16,"low":0.4,"critical":0.15,"start":1.0,"awake_only":false},
 {"id":"sleep","name":"s","empty_hours":18,"low":0.35,"critical":0.1,"start":1.0,"awake_only":true},
 {"id":"social","name":"c","empty_hours":24,"low":0.3,"critical":0.1,"start":1.0,"awake_only":false},
 {"id":"work","name":"w","empty_hours":12,"low":0.3,"critical":0.1,"start":1.0,"awake_only":false},
 {"id":"faith","name":"v","empty_hours":48,"low":0.3,"critical":0.1,"start":1.0,"awake_only":false,
  "guild_weight":{"default":1.0,"guilds":[{"guild":1,"name":"p","weight":0.0}]}}],
"states":[
 {"state":"ZS_WORK","kind":"anchor","asleep":false,"fill_hours":{"work":2}},
 {"state":"ZS_GOTOBED","kind":"anchor","asleep":false,"fill_hours":{"social":1}},
 {"state":"ZS_SLEEP","kind":"anchor","asleep":true,"fill_hours":{"sleep":8}},
 {"state":"ZS_TALK","kind":"free","asleep":false,"fill_hours":{"social":1}}],
"object_kinds":[{"kind":"bench","schemes":["BENCH"],"freepoints":["FP_SIT"],"state":"ZS_TALK","fill_hours":{"social":2},
 "capacity":2,"minutes":30}],
"traits":{"cards":CARDS,"scales":["talk"],"middle":3,"noise":NOISE,"decay":[{"scale":"talk","need":"social","per_point":0.15}]}})";

constexpr const char* EmptyConfig = R"({"format":"society-config","version":1,"needs":[],"states":[],"object_kinds":[],
"traits":{"cards":null,"scales":[],"middle":3,"noise":0,"decay":[]}})";

std::string replaced(std::string s, const std::string& what, const std::string& with) {
  const auto at = s.find(what);
  need(at!=std::string::npos,"no "+what+" to replace");
  return s.replace(at,what.size(),with);
  }

// A whole run's journal: events up to `end`.
std::string runJournal(const Society::World& w, uint64_t seed, Time end, std::vector<Society::Event>* events = nullptr) {
  Society::SimConfig config;
  config.seed = seed;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  std::string ret = Society::Journal::header(w,seed);
  Society::advance(sim,batch,end);
  const auto ev = Society::drainEvents(sim);
  Society::Journal::append(ret,ev);
  if(events!=nullptr)
    events->assign(ev.begin(),ev.end());
  return ret;
  }

void checkNeedRules(const fs::path& root) {
  const auto cards = root/"cards.json";
  {
    std::ofstream out(cards,std::ios::binary);
    out << R"({"version":1,"cards":{"DAY":{"talk":5},"NOBODY":{"talk":1}}})";
  }
  const auto config = [&](const char* noise) {
    return replaced(replaced(RulesConfig,"CARDS","\""+cards.string()+"\""),"NOISE",noise);
    };
  const auto w = Society::parseWorld(RulesWorld,config("0"));
  const auto hm = [](int day, int h, int m, int sec = 0) { return Time(day)*Society::DaySeconds+Time(h)*3600+Time(m)*60+sec; };
  const auto clock = [](Time t) {
    char buf[64];
    std::snprintf(buf,sizeof(buf),"day %lld %02lld:%02lld:%02lld",(long long)(t/Society::DaySeconds),
                  (long long)(t%Society::DaySeconds/3600),(long long)(t%3600/60),(long long)(t%60));
    return std::string(buf);
    };
  const auto perHour = [](double perSecond) { return perSecond*3600.0; };
  const auto close = [](double a, double b) { return std::abs(a-b)<=1e-12*std::max(1.0,std::abs(b)); };
  const auto& c = w.config;
  if(Society::needCount(w)!=5 || c.states.size()!=4 || c.objectKinds.size()!=1 || c.cards!=2 || !w.npcCard[0] || w.npcCard[1])
    fail("needs rules: the config loads 5 needs, 4 states, 1 object kind, 2 cards (DAY's, not GAP's)");
  // Traits and guilds: DAY talks 5, social falls 1 + 0.15 x 2 = 1.3 times faster; GAP has no card (3); faith of guild 1
  // weighs 0, of the orc's guild 60 the default 1.
  const size_t n = Society::needCount(w);
  if(!close(perHour(w.npcDecay[0*n+2]),1.3/24) || !close(perHour(w.npcDecay[1*n+2]),1.0/24) ||
     w.npcDecay[0*n+4]!=0 || !close(perHour(w.npcDecay[2*n+4]),1.0/48))
    fail("needs rules: social decay by talk (DAY 1.3/24, GAP 1/24 an hour) or faith by guild (0 for guild 1, 1/48 for 60)");

  Society::SimConfig sc;
  auto sim = Society::makeSim(w,sc);
  Society::DecisionBatch batch;
  std::vector<Society::Event> events;
  std::vector<std::pair<Time,std::string>> rates;
  const auto advanceTo = [&](Time t) {
    Society::advance(sim,batch,t);
    const auto ev = Society::drainEvents(sim);
    events.insert(events.end(),ev.begin(),ev.end());
    };
  // Moving: no fill (ZS_GOTOBED fills social here, standing only); standing at the bed it fills; asleep the awake-only
  // sleep does not fall and its fill is all of the rate, food falls on.
  advanceTo(hm(0,20,1));
  if(!close(Society::needRate(sim,0,2),-w.npcDecay[0*n+2]))
    fail("needs rules: on the way to bed DAY's social must only fall");
  advanceTo(hm(0,20,48,45));
  if(!close(Society::needRate(sim,0,2),1.0/3600-w.npcDecay[0*n+2]))
    fail("needs rules: standing at the bed in ZS_GOTOBED DAY's social must rise by its fill minus its decay");
  advanceTo(hm(0,21,0));
  if(!close(Society::needRate(sim,0,1),1.0/8/3600) || !close(Society::needRate(sim,0,0),-w.npcDecay[0*n+0]))
    fail("needs rules: asleep DAY's sleep must rise by its fill only and its food fall on");
  advanceTo(hm(2,8,0));
  bool inRange = true;
  for(uint32_t i=0; i<w.npcs.size(); ++i)
    for(size_t k=0; k<n; ++k) {
      const double l = Society::needLevel(sim,i,k);
      inRange = inRange && l>=0 && l<=1;
      }
  if(!inRange)
    fail("needs rules: a level is out of 0..1");
  if(Society::needLevel(sim,0,4)!=1.0)
    fail("needs rules: DAY's faith (guild weight 0) must stay 1");

  // The moments, known in advance (±1 s for rounding): food low 08:00 + 9.6 h; sleep low 08:00 + 11.7 h awake; work
  // falls from 20:00:20 (the bed's state begins) to low in 8.4 h and critical in 10.8 h, is 0 on the walk back to B
  // until 08:48:40 and rises by 1/2 - 1/12 an hour there: above critical in 0.24 h, above low in 0.72 h.
  struct Want { const char* what; size_t need; uint32_t threshold; Society::NeedDirection dir; Time at; };
  const Want wants[] = {
    {"food low",          0,1,Society::NeedDirection::Down,hm(0,17,36)},
    {"food critical",     0,2,Society::NeedDirection::Down,hm(0,21,36)},
    {"sleep low",         1,1,Society::NeedDirection::Down,hm(0,19,42)},
    {"work low",          3,1,Society::NeedDirection::Down,hm(1,4,24,20)},
    {"work critical",     3,2,Society::NeedDirection::Down,hm(1,6,48,20)},
    {"work above critical",3,2,Society::NeedDirection::Up, hm(1,9,3,4)},
    {"work above low",    3,1,Society::NeedDirection::Up,  hm(1,9,31,52)},
    };
  for(const auto& want:wants) {
    const Society::Event* got = nullptr;
    for(const auto& e:events)
      if(e.npc==0 && e.kind==Society::EventKind::NeedThreshold && e.a==want.need && e.b==want.threshold &&
         e.reason==uint8_t(want.dir) && std::abs(e.time-want.at)<=3600) {
        got = &e;
        break;
        }
    if(got==nullptr || std::abs(got->time-want.at)>1)
      fail(std::string("needs rules: DAY's ")+want.what+" at "+(got ? clock(got->time) : std::string("none"))+", expected "+
           clock(want.at)+" (±1 s)");
    }
  // DAY's sleep rises above low again within its first half hour asleep (from 0.288 at 20:48:55 by 1/8 an hour).
  bool slept = false;
  for(const auto& e:events)
    slept = slept || (e.npc==0 && e.kind==Society::EventKind::NeedThreshold && e.a==1 && e.b==1 &&
                      e.reason==uint8_t(Society::NeedDirection::Up) && e.time>hm(0,20,48,55) && e.time<hm(0,21,20));
  if(!slept)
    fail("needs rules: asleep, DAY's sleep must rise above low before 21:20");

  // Without needs: an empty config gives the routine-only journal byte for byte.
  const auto plain = Society::parseWorld(RulesWorld);
  const auto empty = Society::parseWorld(RulesWorld,EmptyConfig);
  sameBytes("needs rules: the journal with \"needs\": [] differs from the one without a config",
            runJournal(plain,Seed,hm(2,8,0)),runJournal(empty,Seed,hm(2,8,0)));

  // Noise: each person's decay within ±15% of its traits' and guild's, drawn from the seed.
  const auto noisy = Society::parseWorld(RulesWorld,config("0.15"));
  auto a = Society::makeSim(noisy,Society::SimConfig{1});
  auto b = Society::makeSim(noisy,Society::SimConfig{2});
  bool within = true, differs = false;
  for(uint32_t i=0; i<noisy.npcs.size(); ++i)
    for(size_t k=0; k<n; ++k) {
      const double base = noisy.npcDecay[size_t(i)*n+k];
      const double da = Society::needDecay(a,i,k), db = Society::needDecay(b,i,k);
      within = within && da>=base*0.85 && da<=base*1.15;
      differs = differs || da!=db;
      }
  if(!within || !differs)
    fail("needs rules: the noise must stay within ±15% and differ between seeds 1 and 2");

  // Bad configs are refused with the reason.
  const std::pair<std::string,std::string> broken[] = {
    {replaced(config("0"),"\"low\":0.4","\"low\":0.1"),"thresholds"},
    {replaced(config("0"),"\"fill_hours\":{\"work\":2}","\"fill_hours\":{\"wrk\":2}"),"no need wrk"},
    {replaced(config("0"),"\"capacity\":2","\"capacity\":2,\"capasity\":2"),"unknown field capasity"},
    {replaced(config("0"),"\"state\":\"ZS_TALK\",\"fill_hours\":{\"social\":2}","\"state\":\"ZS_EAT\",\"fill_hours\":{\"social\":2}"),
     "not in the states table"},
    };
  for(const auto& [text,reason]:broken) {
    std::string got = "accepted";
    try { Society::parseWorld(RulesWorld,text); } catch(const std::exception& e) { got = e.what(); }
    if(got.find(reason)==std::string::npos || got.rfind("society-config: ",0)!=0)
      fail("needs rules: a bad config must fail with \""+reason+"\", got: "+got);
    }
  std::printf("needs rules: decay by talk and guild weight, fill only standing, awake-only sleep, %zu crossings at their "
              "moments, \"needs\": [] the routine's journal byte for byte, noise within ±15%% by seed, %zu bad configs "
              "refused: checked on a world of 4 NPCs\n",sizeof(wants)/sizeof(wants[0]),sizeof(broken)/sizeof(broken[0]));
  }

// --- Places on a small world with decisions ------------------------------------------------------------------

// Six waynet components, one rule each; clock 1 and walk 1 m per game second, travel limit 10 min (600 m). Everyone's
// sleep starts critical (0.05), so each decider is asked at 08:00. Guild 59 has no needs: R1-R3 only do their routine.
// 1. R1 sleeps at H1 (bed B1, capacity 1) until 10:00, S1 sits at S1 on FP_SIT_1 3 m off until 10:00: D1 at A1 sees both
//    closed at 08:00, their routine users hold them (a freepoint within FreePointCm of the entry's point, as the engine's
//    AI takes it). W1 goes to bed at H1 all day and waits for B1: R1's leaving at 10:00:20 gives it to W1 at once, S1's
//    frees FP_SIT_1. D1 sits on its chair C1 by its routine; its next entry at 10:30:20 waits for its decision without
//    holding C1, and D1 sees B1 closed (W1) and FP_SIT_1 open.
// 2. D2 takes bed B2 at 08:00 and sleeps; R2 goes to bed there at 09:00:20: D2's activity gives way (Evicted).
// 3. D3 walks 8 min to bed B3; R3 reaches it at 08:02:40: D3 fails on the way (Evicted).
// 4. D4 walks P1 -> P2 (8 min) from 08:30:20; at 08:33:20 its next free entry asks while 5 min of the walk are left:
//    chair CQ 6 min past P2 is 11 min away in all, over the limit; chair CP2 at P2 is 5 min, chair CR 100 m off P2
//    6 min 40 s.
// 5. D5 works (an anchor entry) with sleep critical, takes bed B5 and sleeps until sleep is above low: AboveLow.
// 6. D6 has four chairs of a stranger within 40 m and five public ones at 300 m: the closed ones do not hide them, and
//    the menu offers four of them.
constexpr const char* PlacesWorld = R"({"format":"society-world","version":2,"world":"PLACES.ZEN","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},
"waypoints":[
{"id":0,"name":"H1","pos":[0,0,0],"freepoint":false,"near_waypoint":null},
{"id":1,"name":"A1","pos":[2000,0,0],"freepoint":false,"near_waypoint":null},
{"id":2,"name":"H2","pos":[100000,0,0],"freepoint":false,"near_waypoint":null},
{"id":3,"name":"A2","pos":[102000,0,0],"freepoint":false,"near_waypoint":null},
{"id":4,"name":"X2","pos":[98000,0,0],"freepoint":false,"near_waypoint":null},
{"id":5,"name":"H3","pos":[200000,0,0],"freepoint":false,"near_waypoint":null},
{"id":6,"name":"A3","pos":[248000,0,0],"freepoint":false,"near_waypoint":null},
{"id":7,"name":"X3","pos":[198000,0,0],"freepoint":false,"near_waypoint":null},
{"id":8,"name":"P1","pos":[300000,0,0],"freepoint":false,"near_waypoint":null},
{"id":9,"name":"P2","pos":[348000,0,0],"freepoint":false,"near_waypoint":null},
{"id":10,"name":"Q","pos":[384000,0,0],"freepoint":false,"near_waypoint":null},
{"id":11,"name":"P5","pos":[500000,0,0],"freepoint":false,"near_waypoint":null},
{"id":12,"name":"H5","pos":[502000,0,0],"freepoint":false,"near_waypoint":null},
{"id":13,"name":"P6","pos":[700000,0,0],"freepoint":false,"near_waypoint":null},
{"id":14,"name":"K1","pos":[701000,0,0],"freepoint":false,"near_waypoint":null},
{"id":15,"name":"K2","pos":[702000,0,0],"freepoint":false,"near_waypoint":null},
{"id":16,"name":"K3","pos":[703000,0,0],"freepoint":false,"near_waypoint":null},
{"id":17,"name":"K4","pos":[704000,0,0],"freepoint":false,"near_waypoint":null},
{"id":18,"name":"F6","pos":[730000,0,0],"freepoint":false,"near_waypoint":null},
{"id":19,"name":"S1","pos":[2000,3000,0],"freepoint":false,"near_waypoint":null},
{"id":20,"name":"FP_SIT_1","pos":[2300,3000,0],"freepoint":true,"near_waypoint":19},
{"id":21,"name":"R","pos":[348000,10000,0],"freepoint":false,"near_waypoint":null}],
"edges":[[0,1,2000],[1,0,2000],[1,19,3000],[2,3,2000],[2,4,2000],[3,2,2000],[4,2,2000],[5,6,48000],[5,7,2000],[6,5,48000],[7,5,2000],
[8,9,48000],[9,8,48000],[9,10,36000],[9,21,10000],[10,9,36000],[11,12,2000],[12,11,2000],[13,14,1000],[14,13,1000],[14,15,1000],
[15,14,1000],[15,16,1000],[16,15,1000],[16,17,1000],[17,16,1000],[17,18,26000],[18,17,26000],[19,1,3000],[21,9,10000]],
"objects":[
{"id":0,"vob":"B1","scheme":"BEDHIGH","focus":"","pos":[0,0,0],"waypoint":0,"owner_npc":null,"owner_guild":null,"container":false},
{"id":1,"vob":"C1","scheme":"CHAIR","focus":"","pos":[2000,0,0],"waypoint":1,"owner_npc":null,"owner_guild":null,"container":false},
{"id":2,"vob":"B2","scheme":"BEDHIGH","focus":"","pos":[100000,0,0],"waypoint":2,"owner_npc":null,"owner_guild":null,"container":false},
{"id":3,"vob":"B3","scheme":"BEDHIGH","focus":"","pos":[200000,0,0],"waypoint":5,"owner_npc":null,"owner_guild":null,"container":false},
{"id":4,"vob":"CP2","scheme":"CHAIR","focus":"","pos":[348000,0,0],"waypoint":9,"owner_npc":null,"owner_guild":null,"container":false},
{"id":5,"vob":"CQ","scheme":"CHAIR","focus":"","pos":[384000,0,0],"waypoint":10,"owner_npc":null,"owner_guild":null,"container":false},
{"id":6,"vob":"B5","scheme":"BEDHIGH","focus":"","pos":[502000,0,0],"waypoint":12,"owner_npc":null,"owner_guild":null,"container":false},
{"id":7,"vob":"CK1","scheme":"CHAIR","focus":"","pos":[701000,0,0],"waypoint":14,"owner_npc":"STRANGER","owner_guild":null,"container":false},
{"id":8,"vob":"CK2","scheme":"CHAIR","focus":"","pos":[702000,0,0],"waypoint":15,"owner_npc":"STRANGER","owner_guild":null,"container":false},
{"id":9,"vob":"CK3","scheme":"CHAIR","focus":"","pos":[703000,0,0],"waypoint":16,"owner_npc":"STRANGER","owner_guild":null,"container":false},
{"id":10,"vob":"CK4","scheme":"CHAIR","focus":"","pos":[704000,0,0],"waypoint":17,"owner_npc":"STRANGER","owner_guild":null,"container":false},
{"id":11,"vob":"CF6","scheme":"CHAIR","focus":"","pos":[730000,0,0],"waypoint":18,"owner_npc":null,"owner_guild":null,"container":false},
{"id":12,"vob":"CR","scheme":"CHAIR","focus":"","pos":[348000,10000,0],"waypoint":21,"owner_npc":null,"owner_guild":null,"container":false},
{"id":13,"vob":"CF6B","scheme":"CHAIR","focus":"","pos":[730000,100,0],"waypoint":18,"owner_npc":null,"owner_guild":null,"container":false},
{"id":14,"vob":"CF6C","scheme":"CHAIR","focus":"","pos":[730000,200,0],"waypoint":18,"owner_npc":null,"owner_guild":null,"container":false},
{"id":15,"vob":"CF6D","scheme":"CHAIR","focus":"","pos":[730000,300,0],"waypoint":18,"owner_npc":null,"owner_guild":null,"container":false},
{"id":16,"vob":"CF6E","scheme":"CHAIR","focus":"","pos":[730000,400,0],"waypoint":18,"owner_npc":null,"owner_guild":null,"container":false}],
"npcs":[
{"id":"R1","key":"R1#0","name":"r","guild":59,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":600,"state":"ZS_GOTOBED","waypoint":0,"waypoint_name":"H1"},{"start":600,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"H1"}]},
{"id":"W1","key":"W1#0","name":"r","guild":59,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_GOTOBED","waypoint":0,"waypoint_name":"H1"},{"start":1200,"end":480,"state":"ZS_GOTOBED","waypoint":0,"waypoint_name":"H1"}]},
{"id":"S1","key":"S1#0","name":"s","guild":59,"person":true,"start_waypoint":19,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":600,"state":"ZS_SIT_GROUND","waypoint":19,"waypoint_name":"S1"},{"start":600,"end":480,"state":"ZS_STAND","waypoint":19,"waypoint_name":"S1"}]},
{"id":"D1","key":"D1#0","name":"d","guild":1,"person":true,"start_waypoint":1,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":630,"state":"ZS_SIT_CHAIR","waypoint":1,"waypoint_name":"A1"},{"start":630,"end":1200,"state":"ZS_STAND","waypoint":1,"waypoint_name":"A1"},
  {"start":1200,"end":480,"state":"ZS_STAND","waypoint":1,"waypoint_name":"A1"}]},
{"id":"R2","key":"R2#0","name":"r","guild":59,"person":true,"start_waypoint":4,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":540,"state":"ZS_STAND","waypoint":4,"waypoint_name":"X2"},{"start":540,"end":480,"state":"ZS_GOTOBED","waypoint":2,"waypoint_name":"H2"}]},
{"id":"D2","key":"D2#0","name":"d","guild":1,"person":true,"start_waypoint":3,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":3,"waypoint_name":"A2"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":3,"waypoint_name":"A2"}]},
{"id":"R3","key":"R3#0","name":"r","guild":59,"person":true,"start_waypoint":7,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":482,"state":"ZS_STAND","waypoint":7,"waypoint_name":"X3"},{"start":482,"end":480,"state":"ZS_GOTOBED","waypoint":5,"waypoint_name":"H3"}]},
{"id":"D3","key":"D3#0","name":"d","guild":1,"person":true,"start_waypoint":6,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":6,"waypoint_name":"A3"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":6,"waypoint_name":"A3"}]},
{"id":"D4","key":"D4#0","name":"d","guild":1,"person":true,"start_waypoint":8,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":510,"state":"ZS_STAND","waypoint":8,"waypoint_name":"P1"},{"start":510,"end":513,"state":"ZS_STAND","waypoint":9,"waypoint_name":"P2"},
  {"start":513,"end":480,"state":"ZS_STAND","waypoint":9,"waypoint_name":"P2"}]},
{"id":"D5","key":"D5#0","name":"d","guild":1,"person":true,"start_waypoint":11,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_WORK","waypoint":11,"waypoint_name":"P5"},{"start":1200,"end":480,"state":"ZS_WORK","waypoint":11,"waypoint_name":"P5"}]},
{"id":"D6","key":"D6#0","name":"d","guild":1,"person":true,"start_waypoint":13,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":13,"waypoint_name":"P6"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":13,"waypoint_name":"P6"}]}
]})";

constexpr const char* PlacesConfig = R"({"format":"society-config","version":1,
"needs":[{"id":"sleep","name":"s","empty_hours":20,"low":0.35,"critical":0.1,"start":0.05,"awake_only":true}],
"states":[
 {"state":"ZS_GOTOBED","kind":"anchor","asleep":false,"fill_hours":{}},
 {"state":"ZS_SIT_CHAIR","kind":"free","asleep":false,"fill_hours":{}},
 {"state":"ZS_SIT_GROUND","kind":"free","asleep":false,"fill_hours":{}},
 {"state":"ZS_SLEEP","kind":"anchor","asleep":true,"fill_hours":{"sleep":8}},
 {"state":"ZS_STAND","kind":"free","asleep":false,"fill_hours":{}},
 {"state":"ZS_WORK","kind":"anchor","asleep":false,"fill_hours":{}}],
"object_kinds":[
 {"kind":"bed","schemes":["BEDHIGH"],"freepoints":[],"state":"ZS_SLEEP","fill_hours":{"sleep":8},"capacity":1,"minutes":480},
 {"kind":"chair","schemes":["CHAIR"],"freepoints":[],"state":"ZS_SIT_CHAIR","fill_hours":{},"capacity":1,"minutes":60},
 {"kind":"seat","schemes":[],"freepoints":["FP_SIT"],"state":"ZS_SIT_GROUND","fill_hours":{},"capacity":1,"minutes":60}],
"traits":{"cards":null,"scales":[],"middle":3,"noise":0,"decay":[]},
"decisions":{"menu":32,"travel_limit_min":10,"min_dwell_min":10,"posts_release_for_needs":false,"post_states":[],
 "no_needs_guilds":[59],"protected":null,"guild_names":{},
 "teacher":{"n":4,"m":2,"weights":{},"horizon_min":60,"travel_cost_per_min":0.005,"inertia":0.05,"temperature":0,"top":1}}})";

void checkPlaces() {
  const auto w = Society::parseWorld(PlacesWorld,PlacesConfig);
  const auto npc = [&](const char* id) {
    return uint32_t(std::find(w.npcs.id.begin(),w.npcs.id.end(),std::string(id))-w.npcs.id.begin());
    };
  const auto object = [&](const char* vob) {
    return uint32_t(std::find(w.objects.vob.begin(),w.objects.vob.end(),std::string(vob))-w.objects.vob.begin());
    };
  const auto hm = [](int h, int m, int sec = 0) { return Time(h)*3600+Time(m)*60+sec; };
  const Time limit = w.config.decisions.travelLimit;
  const uint32_t d1 = npc("D1"), d2 = npc("D2"), d3 = npc("D3"), d4 = npc("D4"), d5 = npc("D5"), d6 = npc("D6");
  const uint32_t b1 = object("B1"), b2 = object("B2"), b3 = object("B3"), b5 = object("B5"), cq = object("CQ"),
                 cp2 = object("CP2"), cf6 = object("CF6"), cr = object("CR");

  Society::SimConfig config;
  config.seed      = Seed;
  config.decisions = true;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  std::vector<Society::Event> events;
  // The place of the routine's user by NPC (place_held, place_released: the mobsi, or the point | TargetPoint): with the
  // chosen activities they are all the holders.
  std::vector<uint32_t> held(w.npcs.size(),Society::NoObject);
  size_t checks = 0, wrongCount = 0, overLimit = 0;
  const auto drain = [&]() {
    for(const auto& e:Society::drainEvents(sim)) {
      events.push_back(e);
      if(e.kind==Society::EventKind::PlaceHeld)
        held[e.npc] = e.c!=Society::NoObject ? uint32_t(e.c) : (e.b | Society::TargetPoint);
      if(e.kind==Society::EventKind::PlaceReleased)
        held[e.npc] = Society::NoObject;
      }
    };
  // Every place's holders (the mobsi and the freepoint of this world have one kind each): never more than its capacity
  // (nor under zero, a wrapped count), always the routine's users plus the chosen activities at it.
  const auto holders = [&]() {
    ++checks;
    const auto count = [&](uint32_t target, Society::OptionType type, uint32_t id) {
      size_t n = 0;
      for(uint32_t i=0; i<w.npcs.size(); ++i) {
        n += held[i]==target ? 1 : 0;
        const auto* act = sim.s.mode[i]==uint8_t(Society::Mode::Chosen) ? Society::chosenActivity(sim.s,i) : nullptr;
        n += act!=nullptr && Society::OptionType(act->type)==type &&
             (type==Society::OptionType::Object ? act->object : act->point)==id ? 1 : 0;
        }
      return n;
      };
    for(uint32_t o=0; o<w.objects.size(); ++o)
      if(sim.s.objectUse[o]>w.config.objectKinds.capacity[w.objectKind[o]] ||
         sim.s.objectUse[o]!=count(o,Society::OptionType::Object,o))
        ++wrongCount;
    for(uint32_t p=0; p<w.points.size(); ++p)
      if((w.pointKind[p]==Society::NoKind ? sim.s.pointUse[p]>0 : sim.s.pointUse[p]>w.config.objectKinds.capacity[w.pointKind[p]]) ||
         sim.s.pointUse[p]!=count(p | Society::TargetPoint,Society::OptionType::Point,p))
        ++wrongCount;
    };
  struct Seen { bool row = false; int mask = -1; uint32_t use = 0; };
  Seen b1Row, fpRow, b1Late, fpLate, cqRow, cfRow;
  const uint32_t c1 = object("C1");
  int c1Pending = -1; // C1's holders while D1's entry waits for its decision at 10:30:20
  const uint32_t fp = uint32_t(std::find(w.points.name.begin(),w.points.name.end(),std::string("FP_SIT_1"))-w.points.name.begin());
  bool cp2Allowed = false;
  Time cp2Travel = -1, crTravel = -1, d4RowAt = -1; // CP2's and CR's travel in D4's row on the way, and its time
  size_t closedChairs = 0, openChairs = 0;
  std::vector<uint8_t> asked(w.npcs.size(),0);
  const auto option = [&](size_t r, uint32_t obj) -> int {
    for(size_t j=0; j<batch.count[r]; ++j)
      if(batch.menu[r*batch.stride+j].object==obj)
        return int(j);
    return -1;
    };
  while(Society::advance(sim,batch,hm(14,0))>0) {
    drain();
    holders();
    choices.clear();
    for(size_t r=0; r<batch.size(); ++r) {
      const uint32_t i = batch.npc[r];
      const size_t K = batch.stride;
      for(size_t j=0; j<batch.count[r]; ++j)
        overLimit += batch.mask[r*K+j] && batch.menu[r*K+j].kind!=Society::NoKind && batch.menu[r*K+j].travel>limit ? 1 : 0;
      uint16_t pick = 0;
      const bool first = !asked[i];
      asked[i] = 1;
      if(i==d1 && first) {
        const int j = option(r,b1);
        b1Row = {true,j<0 ? -1 : batch.mask[r*K+size_t(j)],j<0 ? 0 : batch.menu[r*K+size_t(j)].use};
        for(size_t k=0; k<batch.count[r]; ++k)
          if(batch.menu[r*K+k].type==Society::OptionType::Point && batch.menu[r*K+k].point==fp)
            fpRow = {true,batch.mask[r*K+k],batch.menu[r*K+k].use};
        }
      if(i==d1 && sim.s.now==hm(10,30,20)) {
        const int j = option(r,b1);
        b1Late = {true,j<0 ? -1 : batch.mask[r*K+size_t(j)],j<0 ? 0 : batch.menu[r*K+size_t(j)].use};
        for(size_t k=0; k<batch.count[r]; ++k)
          if(batch.menu[r*K+k].type==Society::OptionType::Point && batch.menu[r*K+k].point==fp)
            fpLate = {true,batch.mask[r*K+k],batch.menu[r*K+k].use};
        c1Pending = (sim.s.flags[i] & Society::PendingStart)!=0 ? int(sim.s.objectUse[c1]) : -1;
        }
      if(i==d4 && (sim.s.flags[i] & Society::Moving)!=0) {
        const int j = option(r,cq), k = option(r,cp2);
        cqRow = {true,j<0 ? -1 : batch.mask[r*K+size_t(j)],0};
        cp2Allowed = k>=0 && batch.mask[r*K+size_t(k)];
        cp2Travel  = k>=0 ? batch.menu[r*K+size_t(k)].travel : -1;
        const int m = option(r,cr);
        crTravel   = m>=0 && batch.mask[r*K+size_t(m)] ? batch.menu[r*K+size_t(m)].travel : -1;
        d4RowAt    = sim.s.now;
        }
      if(i==d6 && first) {
        const int j = option(r,cf6);
        cfRow = {true,j<0 ? -1 : batch.mask[r*K+size_t(j)],0};
        for(size_t k=0; k<batch.count[r]; ++k)
          closedChairs += !batch.mask[r*K+k] && batch.menu[r*K+k].kind!=Society::NoKind ? 1 : 0;
        for(size_t k=0; k<batch.count[r]; ++k)
          openChairs += batch.mask[r*K+k] && batch.menu[r*K+k].kind!=Society::NoKind ? 1 : 0;
        }
      const uint32_t bed = i==d2 ? b2 : i==d3 ? b3 : i==d5 ? b5 : Society::NoObject;
      if(bed!=Society::NoObject && first) {
        const int j = option(r,bed);
        if(j>=0 && batch.mask[r*K+size_t(j)])
          pick = uint16_t(j);
        }
      choices.push_back({i,pick,Society::Chooser::External});
      }
    Society::act(sim,choices);
    drain();
    holders();
    }
  drain();
  holders();
  const auto ended = [&](uint32_t i, Society::EventKind kind, uint32_t obj, uint8_t reason) {
    for(const auto& e:events)
      if(e.npc==i && e.kind==kind && e.c==obj && e.reason==reason)
        return e.time;
    return Time(-1);
    };
  using FR = Society::FinishReason;
  const Time evictedAt   = ended(d2,Society::EventKind::ActivityFinished,b2,uint8_t(FR::Evicted));
  const Time failedAt    = ended(d3,Society::EventKind::ActionFailed,b3,uint8_t(Society::FailReason::Evicted));
  const Time aboveLowAt  = ended(d5,Society::EventKind::ActivityFinished,b5,uint8_t(FR::AboveLow));
  const Time setpointAt  = ended(d5,Society::EventKind::ActivityFinished,b5,uint8_t(FR::Setpoint));
  // An evicted NPC is asked again at that second and its decision is taken (here the core's: only the routine is open).
  const auto askedAgain = [&](uint32_t i, Time t) {
    bool asked = false;
    for(const auto& e:events)
      if(e.npc==i && e.time==t) {
        asked = asked || (e.kind==Society::EventKind::DecisionRequested && (e.reason & Society::CauseFinished)!=0);
        if(asked && e.kind==Society::EventKind::ActionChosen)
          return true;
        }
    return false;
    };
  // The anchor's sleep ends in the second its sleep rises above low (need_threshold up), not later.
  Time aboveLowCrossing = -1;
  for(const auto& e:events)
    if(e.npc==d5 && e.kind==Society::EventKind::NeedThreshold && e.a==0 && e.b==1 &&
       e.reason==uint8_t(Society::NeedDirection::Up) && aboveLowCrossing<0)
      aboveLowCrossing = e.time;
  std::printf("places: B1 and FP_SIT_1 held by their routine users: D1's options %s (use %u) and %s (use %u); at 10:30:20 "
              "B1 %s (use %u, W1 took it), FP_SIT_1 %s (use %u), D1's own chair %d holders while its entry waits; D2 evicted at its bed %s, D3 on the way %s; "
              "D4 on the way: CQ (11 min in all) %s, CP2 %s; D6: the public chair behind four closed %s (%zu closed in the "
              "menu, %zu allowed of 5); D5's anchor sleep ends %s; holders checked %zu times, %zu wrong, %zu allowed options over the "
              "limit\n",b1Row.mask<0 ? "absent" : b1Row.mask ? "open" : "closed",b1Row.use,
              fpRow.mask<0 ? "absent" : fpRow.mask ? "open" : "closed",fpRow.use,
              b1Late.mask<0 ? "absent" : b1Late.mask ? "open" : "closed",b1Late.use,
              fpLate.mask<0 ? "absent" : fpLate.mask ? "open" : "closed",fpLate.use,c1Pending,
              evictedAt<0 ? "never" : clock(w,evictedAt).c_str(),failedAt<0 ? "never" : clock(w,failedAt).c_str(),
              cqRow.mask<0 ? "absent" : cqRow.mask ? "open" : "closed",cp2Allowed ? "open" : "not open",
              cfRow.mask<0 ? "absent" : cfRow.mask ? "open" : "closed",closedChairs,openChairs,
              aboveLowAt>=0 ? "above low" : setpointAt>=0 ? "at the setpoint" : "never",checks,wrongCount,overLimit);
  if(!b1Row.row || b1Row.mask!=0 || b1Row.use!=1 || fpRow.mask!=0 || fpRow.use!=1)
    fail("places: a bed or a freepoint its routine user is at must be closed to a decider, held once");
  if(!b1Late.row || b1Late.mask!=0 || b1Late.use!=1)
    fail("places: a routine's user waiting at a full place must take it as its holder leaves (W1 after R1)");
  if(!fpLate.row || fpLate.mask!=1 || fpLate.use!=0)
    fail("places: a place its routine user left must go free and open");
  if(c1Pending!=0)
    fail("places: a routine's user waiting for the decision of its next entry must not hold its old place");
  if(evictedAt!=hm(9,0,40) || failedAt!=hm(8,2,40) || !askedAgain(d2,evictedAt) || !askedAgain(d3,failedAt))
    fail("places: a chosen activity must give way to the place's routine user, its NPC asked again at once: at the "
         "place activity_finished Evicted (09:00:40), on the way action_failed Evicted (08:02:40)");
  if(wrongCount>0)
    fail("places: a place's holders must be its routine users and chosen activities, within its capacity");
  // D4 sets off from P1 at 08:30:20 (its entry's end and the start delay) and walks 480 m at 1 m a second: it is at P2,
  // where CP2 is, at 08:38:20. Asked at 08:33:20, CP2 is the rest of that walk away (300 s), CR 100 m more (400 s).
  const Time d4Arrive = hm(8,30)+Society::StartDelay+480;
  if(!cqRow.row || cqRow.mask==1 || !cp2Allowed || overLimit>0 || d4RowAt!=hm(8,33,20) || cp2Travel!=d4Arrive-d4RowAt ||
     crTravel!=d4Arrive-d4RowAt+100)
    fail("places: the travel limit holds for the whole walk, the rest of a walk under way included (CP2 "+
         std::to_string(cp2Travel)+" s and CR "+std::to_string(crTravel)+" s at "+clock(w,d4RowAt)+
         ", expected 300 and 400 s at +00:33:20)");
  if(!cfRow.row || cfRow.mask!=1 || closedChairs>2 || openChairs!=4)
    fail("places: closed places of a kind must not hide an allowed one farther away; the menu offers four allowed and at "
         "most two closed places of a kind ("+std::to_string(openChairs)+" allowed, "+std::to_string(closedChairs)+" closed)");
  // The evicted gave their activities up and do what they chose next, the routine: at 14:00 both stand at their own
  // points (A2, A3) in its ZS_STAND, not in the bed's sleep.
  const auto doesRoutine = [&](uint32_t i, const char* point) {
    const auto& st = sim.s;
    return st.mode[i]==uint8_t(Society::Mode::Routine) && (st.flags[i] & Society::Moving)==0 && st.state[i]!=Society::NoState &&
           w.stateNames[st.state[i]]=="ZS_STAND" && w.points.name[st.place[i]]==point;
    };
  if(!doesRoutine(d2,"A2") || !doesRoutine(d3,"A3"))
    fail("places: an evicted NPC must give its activity up and do its next choice (D2 and D3 at 14:00: ZS_STAND at A2 "
         "and A3)");
  if(aboveLowAt<0 || setpointAt>=0 || aboveLowCrossing<0 || std::abs(aboveLowAt-aboveLowCrossing)>1)
    fail("places: an activity in an anchor entry ends as its needs rise above low (AboveLow, ±1 s of the crossing), "
         "not at the setpoint");

  // The routine-only run of the same world writes no place events.
  std::vector<Society::Event> plain;
  runJournal(w,Seed,hm(14,0),&plain);
  for(const auto& e:plain)
    if(e.kind==Society::EventKind::PlaceHeld || e.kind==Society::EventKind::PlaceReleased) {
      fail("places: the routine-only run must write no place_held or place_released");
      break;
      }
  }

// --- The recheck on a small world ------------------------------------------------------------------------------

// Four components, one decider each; clock 1, walk 1 m per game second, recheck after 30 min (not the default 60, so
// the config's value is the one read). Toilet and work start critical (0.05), faith low (0.25: critical 1.8 h later).
// A need without a way in the travel limit is not in use, so each NPC has only the needs named here.
// - F does its free entry ZS_PEE at PF all day, which fills its toilet in 2 min, not its work (a workbench WB 10 m off
//   is open to it): it takes the routine at 08:00, as RUPERT did, and is asked again every 30 min (CauseRecheck).
// - A works (ZS_SMITH, an anchor entry that fills nothing) with faith low: masked, no decision while it is only low; it
//   is critical at 09:48, takes the routine and is asked again 30 min later.
// - G guards (a post) with faith low, then critical: never asked.
// - L stands (ZS_STAND, a free entry that fills nothing) with faith low and no other need: asked again at 08:30, while
//   faith is only low (critical at 09:48).
constexpr const char* RecheckWorld = R"({"format":"society-world","version":2,"world":"RECHECK.ZEN","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},
"waypoints":[
{"id":0,"name":"PF","pos":[0,0,0],"freepoint":false,"near_waypoint":null},
{"id":1,"name":"PF2","pos":[1000,0,0],"freepoint":false,"near_waypoint":null},
{"id":2,"name":"PA","pos":[100000,0,0],"freepoint":false,"near_waypoint":null},
{"id":3,"name":"PA2","pos":[101000,0,0],"freepoint":false,"near_waypoint":null},
{"id":4,"name":"PG","pos":[200000,0,0],"freepoint":false,"near_waypoint":null},
{"id":5,"name":"PG2","pos":[201000,0,0],"freepoint":false,"near_waypoint":null},
{"id":6,"name":"PL","pos":[300000,0,0],"freepoint":false,"near_waypoint":null},
{"id":7,"name":"PL2","pos":[301000,0,0],"freepoint":false,"near_waypoint":null}],
"edges":[[0,1,1000],[1,0,1000],[2,3,1000],[3,2,1000],[4,5,1000],[5,4,1000],[6,7,1000],[7,6,1000]],
"objects":[
{"id":0,"vob":"WB","scheme":"WORKBENCH","focus":"","pos":[1000,0,0],"waypoint":1,"owner_npc":null,"owner_guild":null,"container":false},
{"id":1,"vob":"ALA","scheme":"ALTAR","focus":"","pos":[101000,0,0],"waypoint":3,"owner_npc":null,"owner_guild":null,"container":false},
{"id":2,"vob":"ALG","scheme":"ALTAR","focus":"","pos":[201000,0,0],"waypoint":5,"owner_npc":null,"owner_guild":null,"container":false},
{"id":3,"vob":"ALL","scheme":"ALTAR","focus":"","pos":[301000,0,0],"waypoint":7,"owner_npc":null,"owner_guild":null,"container":false}],
"npcs":[
{"id":"F","key":"F#0","name":"f","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_PEE","waypoint":0,"waypoint_name":"PF"},{"start":1200,"end":480,"state":"ZS_PEE","waypoint":0,"waypoint_name":"PF"}]},
{"id":"A","key":"A#0","name":"a","guild":1,"person":true,"start_waypoint":2,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_SMITH","waypoint":2,"waypoint_name":"PA"},{"start":1200,"end":480,"state":"ZS_SMITH","waypoint":2,"waypoint_name":"PA"}]},
{"id":"G","key":"G#0","name":"g","guild":1,"person":true,"start_waypoint":4,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_STAND_GUARDING","waypoint":4,"waypoint_name":"PG"},{"start":1200,"end":480,"state":"ZS_STAND_GUARDING","waypoint":4,"waypoint_name":"PG"}]},
{"id":"L","key":"L#0","name":"l","guild":1,"person":true,"start_waypoint":6,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":6,"waypoint_name":"PL"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":6,"waypoint_name":"PL"}]}
]})";

constexpr const char* RecheckConfig = R"({"format":"society-config","version":1,
"needs":[
 {"id":"toilet","name":"t","empty_hours":8,"low":0.3,"critical":0.1,"start":0.05,"awake_only":false},
 {"id":"work","name":"w","empty_hours":12,"low":0.3,"critical":0.1,"start":0.05,"awake_only":true},
 {"id":"faith","name":"v","empty_hours":12,"low":0.3,"critical":0.1,"start":0.25,"awake_only":true}],
"states":[
 {"state":"ZS_PEE","kind":"free","asleep":false,"fill_hours":{"toilet":0.0333}},
 {"state":"ZS_PRAY","kind":"free","asleep":false,"fill_hours":{"faith":1}},
 {"state":"ZS_SMITH","kind":"anchor","asleep":false,"fill_hours":{}},
 {"state":"ZS_STAND","kind":"free","asleep":false,"fill_hours":{}},
 {"state":"ZS_STAND_GUARDING","kind":"anchor","asleep":false,"fill_hours":{}},
 {"state":"ZS_WORKBENCH","kind":"free","asleep":false,"fill_hours":{"work":2}}],
"object_kinds":[
 {"kind":"bench","schemes":["WORKBENCH"],"freepoints":[],"state":"ZS_WORKBENCH","fill_hours":{"work":2},"capacity":1,"minutes":120},
 {"kind":"altar","schemes":["ALTAR"],"freepoints":[],"state":"ZS_PRAY","fill_hours":{"faith":1},"capacity":4,"minutes":60}],
"traits":{"cards":null,"scales":[],"middle":3,"noise":0,"decay":[]},
"decisions":{"menu":32,"travel_limit_min":10,"min_dwell_min":10,"recheck_min":30,"posts_release_for_needs":false,
 "post_states":["ZS_STAND_GUARDING"],"no_needs_guilds":[59],"protected":null,"guild_names":{},
 "teacher":{"n":4,"m":2,"weights":{},"horizon_min":60,"travel_cost_per_min":0.005,"inertia":0.05,"temperature":0,"top":1}}})";

void checkRecheck() {
  const auto w = Society::parseWorld(RecheckWorld,RecheckConfig);
  const auto hm = [](int h, int m, int sec = 0) { return Time(h)*3600+Time(m)*60+sec; };
  Society::SimConfig config;
  config.seed      = Seed;
  config.decisions = true;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  std::vector<Society::Event> events;
  // Every decider takes the routine, as the teacher did for RUPERT.
  while(Society::advance(sim,batch,hm(12,0))>0) {
    const auto ev = Society::drainEvents(sim);
    events.insert(events.end(),ev.begin(),ev.end());
    choices.clear();
    for(size_t r=0; r<batch.size(); ++r)
      choices.push_back({batch.npc[r],0,Society::Chooser::External});
    Society::act(sim,choices);
    }
  const auto ev = Society::drainEvents(sim);
  events.insert(events.end(),ev.begin(),ev.end());
  // The decisions of each NPC after the start: their times and causes.
  std::vector<std::vector<std::pair<Time,uint8_t>>> asked(w.npcs.size());
  for(const auto& e:events)
    if(e.kind==Society::EventKind::DecisionRequested && e.time>hm(8,0))
      asked[e.npc].push_back({e.time,e.reason});
  Time faithCritical = -1;
  for(const auto& e:events)
    if(e.npc==1 && e.kind==Society::EventKind::NeedThreshold && e.a==2 && e.b==2 &&
       e.reason==uint8_t(Society::NeedDirection::Down) && faithCritical<0)
      faithCritical = e.time;
  const auto list = [&](uint32_t i) {
    std::string s;
    for(const auto& [t,c]:asked[i])
      s += (s.empty() ? "" : ", ")+clock(w,t)+" cause "+std::to_string(c);
    return s.empty() ? std::string("none") : s;
    };
  std::printf("recheck: F (routine ZS_PEE fills toilet, work critical) asked %s; A (anchor) faith critical at %s, asked %s; "
              "G (post) asked %s; L (free, faith low) asked %s\n",list(0).c_str(),
              faithCritical<0 ? "never" : clock(w,faithCritical).c_str(),list(1).c_str(),list(2).c_str(),list(3).c_str());
  const uint8_t recheck = Society::CauseRecheck;
  // F: every 30 min from its decision at 08:00, the recheck alone, 8 by noon.
  bool everyHalfHour = asked[0].size()==8;
  for(size_t k=0; k<asked[0].size() && everyHalfHour; ++k)
    everyHalfHour = asked[0][k].first==hm(8,0)+Time(k+1)*1800 && asked[0][k].second==recheck;
  if(!everyHalfHour)
    fail("recheck: a decider whose routine, taken for a critical need, does not fill another one (F: work) must be "
         "asked again recheck_min (30) after each decision, cause recheck");
  // A: nothing while faith is only low in its anchor entry; at the critical crossing (09:48 ±1 s) its anchor rule asks,
  // then the recheck 30 min after that decision.
  const bool anchored = faithCritical>=0 && std::abs(faithCritical-hm(9,48))<=1 && asked[1].size()>=2 &&
                        asked[1][0].first==faithCritical && (asked[1][0].second & Society::CauseAnchorCritical)!=0 &&
                        (asked[1][0].second & recheck)==0 && asked[1][1].first==faithCritical+1800 &&
                        asked[1][1].second==recheck;
  if(!anchored)
    fail("recheck: in an anchor entry only a critical need not filled asks again (A: none while faith is low, the "
         "recheck 30 min after its decision at the critical crossing)");
  if(!asked[2].empty())
    fail("recheck: a guard on its post is never asked (G)");
  // L: in a free entry a need that is only low asks again too, 30 min after its decision at 08:00.
  if(asked[3].empty() || asked[3][0].first!=hm(8,30) || asked[3][0].second!=recheck)
    fail("recheck: in a free entry a low need not filled asks again (L at 08:30, cause recheck, faith still low)");
  }

// --- The teacher's walk back on a small world ------------------------------------------------------------------

// P eats by its routine at R (free entry ZS_EAT, fills food) and starts starving (food 0). Clock 1, walk 1 m per game
// second, travel limit and window 60 min. At 08:00 it is sent to a chair CH at T, 40 min away (2400 m), and stands
// there. Its next decision at T offers the routine (40 min back to R, 20 min of eating in the window), the toilet PEE
// at S, 1 min off T (2460 m from R), 2 min long, and a second toilet V 1300 m past T (3700 m from R, beyond the menu's
// waynet search from R: its walk back is longer than the 36 min the window has left after it, so all of them are walk).
// Without the walk back, the 57 min the window has after the toilet at S would be eating where it stands, and the toilet
// would win; with it they are 41 min of walking back and 16 of eating, and the routine wins. Both toilets' scores are
// checked against the rule computed segment by segment: the walk back only lets the needs fall.
constexpr const char* BackWorld = R"({"format":"society-world","version":2,"world":"BACK.ZEN","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},
"waypoints":[
{"id":0,"name":"R","pos":[0,0,0],"freepoint":false,"near_waypoint":null},
{"id":1,"name":"T","pos":[240000,0,0],"freepoint":false,"near_waypoint":null},
{"id":2,"name":"S","pos":[246000,0,0],"freepoint":false,"near_waypoint":null},
{"id":3,"name":"V","pos":[370000,0,0],"freepoint":false,"near_waypoint":null}],
"edges":[[0,1,240000],[1,0,240000],[1,2,6000],[1,3,130000],[2,1,6000],[3,1,130000]],
"objects":[
{"id":0,"vob":"CH","scheme":"CHAIR","focus":"","pos":[240000,0,0],"waypoint":1,"owner_npc":null,"owner_guild":null,"container":false},
{"id":1,"vob":"PEE","scheme":"PEEHOLE","focus":"","pos":[246000,0,0],"waypoint":2,"owner_npc":null,"owner_guild":null,"container":false},
{"id":2,"vob":"V","scheme":"PEEHOLE","focus":"","pos":[370000,0,0],"waypoint":3,"owner_npc":null,"owner_guild":null,"container":false}],
"npcs":[
{"id":"P","key":"P#0","name":"p","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":0.0,"mm_schedule":null,
 "routine":[{"start":480,"end":1200,"state":"ZS_EAT","waypoint":0,"waypoint_name":"R"},{"start":1200,"end":480,"state":"ZS_EAT","waypoint":0,"waypoint_name":"R"}]}
]})";

constexpr const char* BackConfig = R"({"format":"society-config","version":1,
"needs":[
 {"id":"food","name":"f","empty_hours":16,"low":0.4,"critical":0.15,"start":0.0,"awake_only":false},
 {"id":"toilet","name":"t","empty_hours":8,"low":0.3,"critical":0.1,"start":1.0,"awake_only":false}],
"states":[
 {"state":"ZS_EAT","kind":"free","asleep":false,"fill_hours":{"food":1}},
 {"state":"ZS_PEE","kind":"free","asleep":false,"fill_hours":{"toilet":0.0333}},
 {"state":"ZS_SIT","kind":"free","asleep":false,"fill_hours":{}}],
"object_kinds":[
 {"kind":"chair","schemes":["CHAIR"],"freepoints":[],"state":"ZS_SIT","fill_hours":{},"capacity":1,"minutes":60},
 {"kind":"pee","schemes":["PEEHOLE"],"freepoints":[],"state":"ZS_PEE","fill_hours":{"toilet":0.0333},"capacity":1,"minutes":2}],
"traits":{"cards":null,"scales":[],"middle":3,"noise":0,"decay":[]},
"decisions":{"menu":32,"travel_limit_min":60,"min_dwell_min":10,"posts_release_for_needs":false,"post_states":[],
 "no_needs_guilds":[59],"protected":null,"guild_names":{},
 "teacher":{"n":4,"m":2,"weights":{},"horizon_min":60,"travel_cost_per_min":0.005,"inertia":0.05,"temperature":0,"top":1}}})";

void checkCheckpoint(const fs::path& root) {
  std::string config = BackConfig;
  config.replace(config.find("\"protected\":null"),sizeof("\"protected\":null")-1,
                 "\"protected\":\"checkpoint-protected.json\"");
  const auto auxiliary = root/"checkpoint-protected.json";
  std::ofstream(auxiliary) << "[]";
  const auto w = Society::parseWorld(BackWorld,config,root);
  // Resolve the same top-level bytes against a changed auxiliary file while keeping the fixture's behavior.
  std::ofstream(auxiliary) << "[]\n";
  const auto changed = Society::parseWorld(BackWorld,config,root);
  need(w.config.hash==changed.config.hash && w.config.resolvedHash!=changed.config.resolvedHash,
       "checkpoint: auxiliary config bytes must contribute to its resolved identity");

  auto sim = Society::makeSim(w,{Seed,true});
  auto restored = Society::makeSim(w,{Seed+1,true});
  auto other = Society::makeSim(changed,{Seed+1,true});
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  const Time at = w.startTime()+123, end = w.startTime()+8*3600;
  need(Society::advance(sim,batch,at)==1 && batch.mask[1] && batch.menu[1].object==0,
       "checkpoint: chair must be available before the walk");
  Society::randomPolicy(sim,batch,choices); // draw from this world's generator before the checkpoint
  choices[0].option = 1;
  Society::act(sim,choices);
  need(Society::advance(sim,batch,at)==0 && sim.s.objectUse[0]==1 && (sim.s.flags[0] & Society::Moving),
       "checkpoint: snapshot must cut a walk with an active reservation");
  Society::drainEvents(sim);
  const auto bytes = Society::serialize(sim);

  auto corrupt = bytes;
  corrupt[corrupt.size()/2] ^= 1;
  const auto rejects = [](Society::Sim& target, std::string_view data) {
    try {
      Society::deserialize(target,data);
      return false;
      }
    catch(const std::invalid_argument&) {
      return true;
      }
    };
  need(rejects(restored,corrupt) && restored.s.now==w.startTime() && restored.seed==Seed+1,
       "checkpoint: rejected content must leave the target simulation untouched");
  need(rejects(other,bytes),"checkpoint: a different resolved config must be rejected");
  Society::deserialize(restored,bytes);
  need(Society::serialize(restored)==bytes,"checkpoint: encoded state must survive the round trip byte for byte");
  const auto continueRun = [&](Society::Sim& state) {
    while(Society::advance(state,batch,end)!=0) {
      Society::randomPolicy(state,batch,choices);
      Society::act(state,choices);
      }
    std::string tail;
    Society::Journal::append(tail,Society::drainEvents(state));
    return tail;
    };
  const auto expected = continueRun(sim);
  sameBytes("checkpoint: a resumed world divergent from the uninterrupted run",expected,continueRun(restored));

  // SharedCaches must match per-Sim Paths/Nearby byte for byte, and hot Pending stays compact.
  static_assert(sizeof(Society::Pending)<=12,"Pending queue entry must stay <= 12 bytes");
  Society::SharedCaches shared(w);
  auto simLocal  = Society::makeSim(w,{Seed,true});
  auto simShared = Society::makeSim(w,{Seed,true},&shared);
  auto runFull = [&](Society::Sim& st) {
    Society::DecisionBatch b;
    std::vector<Society::Choice> ch;
    std::string out;
    while(Society::advanceToMenu(st,b,end)!=0) {
      Society::teacher(st,b,ch);
      Society::act(st,ch);
      Society::Journal::append(out,Society::drainEvents(st));
      }
    Society::Journal::append(out,Society::drainEvents(st));
    return std::pair{out,Society::serialize(st)};
    };
  const auto [jLocal,ckLocal]   = runFull(simLocal);
  const auto [jShared,ckShared] = runFull(simShared);
  sameBytes("shared caches: journal diverges from local caches",jLocal,jShared);
  sameBytes("shared caches: checkpoint diverges from local caches",ckLocal,ckShared);

  // Precomputed route step lengths in Paths::sample / SharedCaches::sample must match reference graph traversal bit-for-bit.
  {
    Society::Paths localPaths(w);
    const auto refSample = [&](uint32_t from, uint32_t to, double fraction) -> Society::Paths::Sample {
      const auto& r = localPaths.route(from,to);
      if(r.size()<2)
        return {w.points.pos[from],from,from};
      const auto step = [&](uint32_t u, uint32_t v) -> int64_t {
        if(w.points.free[u] || w.points.free[v])
          return w.points.free[u] ? w.points.graphCm[u] : w.points.graphCm[v];
        for(uint32_t k=w.edgeBegin[u]; k<w.edgeBegin[u+1]; ++k)
          if(w.edgeTo[k]==v)
            return w.edgeCm[k];
        return 0;
        };
      int64_t total = 0;
      for(size_t i=1; i<r.size(); ++i)
        total += step(r[i-1],r[i]);
      double left = std::clamp(fraction,0.0,1.0)*double(total);
      for(size_t i=1; i<r.size(); ++i) {
        const double l = double(step(r[i-1],r[i]));
        if(left<=l || i+1==r.size()) {
          const double f = l>0 ? std::clamp(left/l,0.0,1.0) : 1.0;
          const auto& a = w.points.pos[r[i-1]];
          const auto& b = w.points.pos[r[i]];
          return {{float(a[0]+(b[0]-a[0])*f),float(a[1]+(b[1]-a[1])*f),float(a[2]+(b[2]-a[2])*f)},r[i-1],r[i]};
          }
        left -= l;
        }
      return {w.points.pos[to],to,to};
      };
    const auto sameSample = [](const Society::Paths::Sample& a, const Society::Paths::Sample& b) {
      return a.from==b.from && a.to==b.to && a.at[0]==b.at[0] && a.at[1]==b.at[1] && a.at[2]==b.at[2];
      };
    constexpr double fractions[] = {-0.5, 0.0, 0.1, 0.25, 0.5, 0.75, 0.999999, 1.0, 1.5};
    const size_t nPts = std::min<size_t>(w.points.size(),32u);
    for(uint32_t u=0; u<nPts; ++u)
      for(uint32_t v=0; v<nPts; ++v) {
        need(localPaths.route(u,v)==shared.route(u,v),"route cache: shared route differs from local Paths::route");
        for(double frac:fractions) {
          const auto ref = refSample(u,v,frac);
          const auto loc = localPaths.sample(u,v,frac);
          const auto sh1 = shared.sample(u,v,frac); // cold or warm
          const auto sh2 = shared.sample(u,v,frac); // warm thread-local L1 hit
          need(sameSample(loc,ref),"Paths::sample diverged from reference graph calculation");
          need(sameSample(sh1,ref),"SharedCaches::sample diverged from reference graph calculation");
          need(sameSample(sh2,ref),"SharedCaches::sample L1 hit diverged from reference graph calculation");
          }
        }
  }

  // syncActor: return a live actor to another point (releasing its reservation) and mark dead; both survive serialize.
  auto synced = Society::makeSim(w,{Seed,true});
  Society::DecisionBatch sb;
  std::vector<Society::Choice> sc;
  need(Society::advanceToMenu(synced,sb,at)==1,"syncActor: expected initial decision");
  sc = {{sb.npc[0],1,Society::Chooser::External}};
  Society::act(synced,sc);
  Society::advanceToMenu(synced,sb,at);
  Society::drainEvents(synced);
  need(synced.s.objectUse[0]==1,"syncActor: chair must be held before sync");
  Society::syncActor(synced,0,{0,false});
  need(synced.s.objectUse[0]==0 && synced.s.place[0]==0,"syncActor: live sync must release reservation and place actor");
  while(Society::advanceToMenu(synced,sb,at)!=0) {
    Society::teacher(synced,sb,sc);
    Society::act(synced,sc);
    }
  Society::drainEvents(synced);
  const auto liveCk = Society::serialize(synced);
  auto liveCopy = Society::makeSim(w,{Seed,true});
  Society::deserialize(liveCopy,liveCk);
  need(Society::serialize(liveCopy)==liveCk,"syncActor: live checkpoint round-trip mismatch");

  Society::syncActor(synced,0,{0,true});
  Society::drainEvents(synced);
  need(synced.s.state[0]==Society::NoState && synced.s.stateEnd[0]==Society::NeverSimTime,
       "syncActor: dead actor must be inactive");
  const auto deadCk = Society::serialize(synced);
  auto deadCopy = Society::makeSim(w,{Seed,true});
  Society::deserialize(deadCopy,deadCk);
  need(Society::serialize(deadCopy)==deadCk,"syncActor: dead checkpoint round-trip mismatch");
  need(Society::advanceToMenu(deadCopy,sb,end)==0,"syncActor: dead actor must ask for no decisions");
  }

void checkFeatureEncoding() {
  const auto w = Society::parseWorld(BackWorld,BackConfig);
  auto sim = Society::makeSim(w,{Seed,true});
  auto routine = Society::makeSim(w,{Seed,false});
  const auto layout = Society::featureLayout(w);
  const size_t F = layout.own.size(), C = layout.options.size();
  const Time end = w.startTime()+4*3600;
  Society::DecisionBatch first;
  first.stride = 0;
  need(Society::advance(routine,first,end)==0 && first.stride==layout.stride && first.own.empty() &&
       first.options.empty(),"features: routine-only advance must have an empty batch with the configured stride");
  need(Society::advance(sim,first,end)==1 && first.stride==layout.stride && first.own.size()==F &&
       first.options.size()==first.stride*C,"features: the first decision's shape must match its layout");
  const auto index = [](const std::vector<std::string>& names, const char* name) {
    const auto at = std::find(names.begin(),names.end(),name);
    need(at!=names.end(),std::string("features: missing column ")+name);
    return size_t(at-names.begin());
    };
  const auto own = [&](const char* name) { return first.own[index(layout.own,name)]; };
  const auto option = [&](size_t slot, const char* name) {
    return first.options[slot*C+index(layout.options,name)];
    };
  need(first.count[0]>=2 && first.mask[1] && first.menu[1].object==0,
       "features: the chair must be the first non-routine option");
  if(std::abs(own("time.sin")-std::sqrt(0.75f))>1e-6f || std::abs(own("time.cos")+0.5f)>1e-6f ||
     own("need.food.level")!=0 || own("need.food.active")!=1 || own("need.food.decay_per_hour")!=0.0625f ||
     own("routine.anchor")!=0 || own("routine.remaining_minutes")!=720 ||
     option(0,"type.routine")!=1 || option(0,"fill.food.per_hour")!=1 || option(0,"current")!=1 ||
     option(1,"type.object")!=1 || option(1,"kind.chair")!=1 || option(1,"travel_minutes")!=40 ||
     option(1,"duration_minutes")!=60 || option(1,"access.public")!=1 ||
     option(1,"capacity")!=1 || option(1,"holders")!=0 || option(1,"free_slots")!=1)
    fail("features: the own and option columns must describe the current state and the chair");
  if(!std::all_of(first.options.begin()+std::ptrdiff_t(first.count[0]*C),first.options.end(),
                  [](float v) { return v==0; }))
    fail("features: unused option slots must be zero");

  const auto pending = Society::save(sim);
  const std::array choices{Society::Choice{first.npc[0],1,Society::Chooser::External}};
  Society::DecisionBatch next, replayed;
  Society::act(sim,choices);
  need(Society::advance(sim,next,end)==1,"features: the next decision must occur after choosing the chair");
  Society::restore(sim,pending);
  auto restored = sim.s.batch;
  Society::encode(sim,restored);
  const auto bytesEqual = [](const std::vector<float>& a, const std::vector<float>& b) {
    return a.size()==b.size() && (a.empty() || std::memcmp(a.data(),b.data(),a.size()*sizeof(float))==0);
    };
  if(!bytesEqual(restored.own,first.own) || !bytesEqual(restored.options,first.options) ||
     restored.mask!=first.mask || sim.s.rng.s!=pending.state.rng.s)
    fail("features: encoding a restored pending batch must reproduce its bytes without drawing RNG");
  Society::act(sim,choices);
  need(Society::advanceToMenu(sim,replayed,end)==1 && replayed.own.capacity()==0 && replayed.options.capacity()==0,
       "features: replaying a menu alone must reach the decision without allocating observations");
  Society::encode(sim,replayed);
  if(!bytesEqual(replayed.own,next.own) || !bytesEqual(replayed.options,next.options) ||
     replayed.npc!=next.npc || replayed.mask!=next.mask)
    fail("features: the next decision after restoring a pending batch must reproduce its bytes");
  if(bytesEqual(first.own,next.own))
    fail("features: advancing the chosen activity must change the own columns");
  }

void checkWayBack() {
  const auto w = Society::parseWorld(BackWorld,BackConfig);
  const auto object = [&](const char* vob) {
    return uint32_t(std::find(w.objects.vob.begin(),w.objects.vob.end(),std::string(vob))-w.objects.vob.begin());
    };
  const uint32_t ch = object("CH"), pee = object("PEE"), v = object("V"), t = 1;
  Society::SimConfig config;
  config.seed      = Seed;
  config.decisions = true;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  const auto option = [&](uint32_t obj) -> int {
    for(size_t j=0; j<batch.count[0]; ++j)
      if(batch.menu[j].object==obj)
        return int(j);
    return -1;
    };
  // A toilet's score by the rule from the levels now: its walk, 2 min of ZS_PEE (the kind's longest), the walk back (the
  // rest of the 60 min window when longer: only decay), eating at R — against the routine's 40 min walk and 20 min of
  // eating — minus 0.005 a minute of its walk.
  const auto stateOf = [&](const char* name) {
    return uint16_t(std::find(w.stateNames.begin(),w.stateNames.end(),std::string(name))-w.stateNames.begin());
    };
  const uint16_t eat = stateOf("ZS_EAT"), peeState = stateOf("ZS_PEE");
  const auto rule = [&](Time travel, Time back) {
    const size_t n = Society::needCount(w);
    std::vector<double> now(n), h(n);
    for(size_t k=0; k<n; ++k)
      now[k] = Society::needLevel(sim,0,k);
    const auto go = [&](std::vector<double>& x, uint16_t state, bool walking, Time dt) {
      for(size_t k=0; k<n; ++k)
        x[k] = Society::needLevelAt(x[k],Society::needRate(w,k,Society::needDecay(sim,0,k),state,walking),0,dt);
      };
    h = now;
    go(h,Society::NoState,true,2400);
    go(h,eat,false,1200);
    const double base = Society::drive(w,h);
    h = now;
    go(h,Society::NoState,true,travel);
    go(h,peeState,false,120);
    const Time rest = 3600-travel-120, walkBack = std::min(back,rest);
    go(h,Society::NoState,true,walkBack);
    go(h,eat,false,rest-walkBack);
    return base-Society::drive(w,h)-0.005/60.0*double(travel);
    };
  bool sent = false, seen = false;
  Time at = -1, back[3] = {-1,-1,-1};
  float routine = 0, toilet = 0, flatRoutine = 0, flatToilet = 0, far = 0;
  double toiletRule = 0, farRule = 0;
  int best = -1, flatBest = -1;
  while(!seen && Society::advance(sim,batch,Time(12)*3600)>0) {
    Society::drainEvents(sim);
    const auto& s = sim.s;
    const bool standingAtT = (s.flags[0] & Society::Moving)==0 && s.place[0]==t;
    uint16_t pick = 0;
    if(!sent) {
      const int j = option(ch);
      if(j>=0 && batch.mask[size_t(j)])
        pick = uint16_t(j);
      sent = pick!=0;
      } else if(standingAtT) {
      seen = true;
      at   = s.now;
      const int jc = option(ch), jp = option(pee), jv = option(v);
      back[0] = jc<0 ? -1 : batch.menu[size_t(jc)].back;
      back[1] = jp<0 ? -1 : batch.menu[size_t(jp)].back;
      back[2] = jv<0 ? -1 : batch.menu[size_t(jv)].back;
      // The teacher's scores, and the same row with no walk back (as the window was counted before).
      std::vector<float> sc(batch.stride), flat(batch.stride);
      Society::teacherScores(sim,batch,sc);
      auto plain = batch;
      for(auto& o:plain.menu)
        o.back = 0;
      Society::teacherScores(sim,plain,flat);
      const auto top = [&](const std::vector<float>& x) {
        int b = -1;
        for(size_t j=0; j<batch.count[0]; ++j)
          if(batch.mask[j] && (b<0 || x[j]>x[size_t(b)]))
            b = int(j);
        return b;
        };
      best = top(sc);
      flatBest = top(flat);
      routine = sc[0];
      flatRoutine = flat[0];
      toilet = jp<0 ? NAN : sc[size_t(jp)];
      flatToilet = jp<0 ? NAN : flat[size_t(jp)];
      far = jv<0 ? NAN : sc[size_t(jv)];
      toiletRule = rule(jp<0 ? 0 : batch.menu[size_t(jp)].travel,2460);
      farRule = rule(jv<0 ? 0 : batch.menu[size_t(jv)].travel,Society::FarBack);
      }
    choices.assign(1,{batch.npc[0],pick,Society::Chooser::External});
    Society::act(sim,choices);
    }
  std::printf("walk back: P at T (%s): back from CH %lld s, PEE %lld s, V %s; teacher: routine %.3f, toilet %.5f (by the "
              "rule %.5f), far toilet %.5f (%.5f) (best option %d); without the walk back: routine %.3f, toilet %.3f (best "
              "%d)\n",at<0 ? "never" : clock(w,at).c_str(),(long long)back[0],(long long)back[1],
              back[2]==Society::FarBack ? "far" : std::to_string(back[2]).c_str(),double(routine),double(toilet),toiletRule,
              double(far),farRule,best,double(flatRoutine),double(flatToilet),flatBest);
  if(at<0 || back[0]!=2400 || back[1]!=2460 || back[2]!=Society::FarBack)
    fail("walk back: an option's walk back to the routine's point comes from the menu's waynet search (CH 2400 s, PEE "
         "2460 s), farther than its reach FarBack (V)");
  if(flatBest<0 || batch.menu.empty() || !(flatToilet>flatRoutine))
    fail("walk back: the case must be one where the toilet nearby wins without the walk back");
  if(best!=0 || !(routine>toilet))
    fail("walk back: with the walk back in the window, going back to the routine must win over the toilet nearby");
  if(!(std::abs(double(toilet)-toiletRule)<=1e-5) || !(std::abs(double(far)-farRule)<=1e-5))
    fail("walk back: the toilets' scores must be the rule's: the walk back only lets the needs fall, and when longer than "
         "the rest of the window (V) it is all of it");
  }

// --- Needs on the game's data ------------------------------------------------------------------------------

// What the config gives Khorinis; every state a person does must be in its table.
void checkConfig(const Society::World& w) {
  const auto& c = w.config;
  size_t carded = 0;
  for(uint32_t i=0; i<w.npcs.size(); ++i)
    carded += w.npcs.person[i] && w.npcCard[i] ? 1 : 0;
  std::set<std::string> missing;
  const auto use = [&](uint16_t state) {
    if(state!=Society::NoState && w.stateRow[state]==Society::NoState)
      missing.insert(w.stateNames[state]);
    };
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    if(!w.npcs.person[i])
      continue;
    for(uint32_t k=w.npcs.routineBegin[i]; k<w.npcs.routineBegin[i+1]; ++k) {
      use(w.routines.state[k]);
      use(w.followState[w.routines.state[k]]);
      }
    use(w.npcs.startState[i]);
    for(uint32_t k=w.npcs.scheduleBegin[i]; k<w.npcs.scheduleBegin[i+1]; ++k)
      use(w.schedules.state[k]);
    }
  // Places of each kind: mobsi and points (the targets of the menu with decisions, else the kinds of mobsi and
  // freepoints).
  std::map<std::string,size_t> objects, points;
  if(!w.targets.empty()) {
    for(size_t t=0; t<w.targets.size(); ++t)
      ++(Society::targetIsPoint(w.targets[t]) ? points : objects)[c.objectKinds.id[w.targetKind[t]]];
    } else {
    for(auto k:w.objectKind)
      if(k!=Society::NoKind)
        ++objects[c.objectKinds.id[k]];
    for(auto k:w.pointKind)
      if(k!=Society::NoKind)
        ++points[c.objectKinds.id[k]];
    }
  std::string kinds;
  for(size_t k=0; k<c.objectKinds.size(); ++k) {
    const auto& id = c.objectKinds.id[k];
    kinds += (kinds.empty() ? "" : ", ")+id+" "+std::to_string(objects[id])+"+"+std::to_string(points[id]);
    }
  if(c.decisions.loaded) {
    // Orcs (no_needs_guilds) have no needs; the needs not in use are listed with their nearest way. The monastery —
    // the fire mages (4) and the novices (5) — eats in its own rooms.
    size_t needers = 0, noNeeds = 0, monastery = 0, monasteryHungry = 0;
    const size_t n = Society::needCount(w);
    const auto food = size_t(std::find(c.needs.id.begin(),c.needs.id.end(),"food")-c.needs.id.begin());
    for(uint32_t i=0; i<w.npcs.size(); ++i) {
      needers += w.npcNeeds[i];
      noNeeds += w.npcs.person[i] && !w.npcNeeds[i] ? 1 : 0;
      if(w.npcNeeds[i] && (w.npcs.guild[i]==4 || w.npcs.guild[i]==5)) {
        ++monastery;
        monasteryHungry += food<n && !w.needActive[size_t(i)*n+food] ? 1 : 0;
        }
      }
    std::map<std::string,size_t> unmet;
    for(const auto& u:w.unmet)
      ++unmet[c.needs.id[u.need]];
    std::string list;
    for(const auto& [need,count]:unmet)
      list += (list.empty() ? "" : ", ")+need+" "+std::to_string(count);
    std::printf("people with needs %zu, people without them (no_needs_guilds) %zu; needs not in use: %zu (%s); the "
                "monastery's %zu people without food in reach: %zu\n",needers,noNeeds,w.unmet.size(),list.c_str(),
                monastery,monasteryHungry);
    if(noNeeds==0 || monastery==0 || monasteryHungry>0)
      fail("the config must leave orcs without needs and give the monastery food in its own rooms");
    }
  std::printf("config %s: %zu needs, %zu states, %zu object kinds (objects+freepoints: %s); cards %zu, people with one %zu "
              "of %zu\n",SOCIETY_CONFIG,c.needs.size(),c.states.size(),c.objectKinds.size(),kinds.c_str(),c.cards,carded,
              w.people);
  if(c.needs.size()!=7)
    fail("the config must have the 7 needs of v1, it has "+std::to_string(c.needs.size()));
  if(!missing.empty()) {
    std::string list;
    for(const auto& m:missing)
      list += (list.empty() ? "" : ", ")+m;
    fail("states people do that the config's table lacks: "+list);
    }
  }

// The marks without the need columns and the journal without need_threshold: with needs the routine is the same.
void checkSameRoutine(const Society::World& w, const Day& plain, const Day& needs) {
  std::vector<Society::Event> routine;
  for(const auto& e:needs.events)
    if(e.kind!=Society::EventKind::NeedThreshold)
      routine.push_back(e);
  bool same = routine.size()==plain.events.size();
  for(size_t i=0; same && i<routine.size(); ++i) {
    const auto& a = routine[i];
    const auto& b = plain.events[i];
    same = a.time==b.time && a.npc==b.npc && a.kind==b.kind && a.reason==b.reason && a.entry==b.entry && a.a==b.a &&
           a.b==b.b && a.c==b.c;
    }
  if(!same)
    fail("with needs the routine's events differ from the run without them");
  // Drop the last `needs` columns of every row.
  const size_t n = Society::needCount(w);
  std::string cut;
  cut.reserve(plain.marks.size());
  for(size_t at=0; at<needs.marks.size();) {
    const size_t end = needs.marks.find('\n',at);
    size_t stop = end;
    for(size_t k=0; k<n; ++k)
      stop = needs.marks.rfind(',',stop-1);
    cut.append(needs.marks,at,stop-at);
    cut += '\n';
    at = end+1;
    }
  sameBytes("with needs the marks without their need columns differ from the run without them",plain.marks,cut);
  if(same && cut==plain.marks)
    std::printf("needs change nothing in the routine: %zu events of %zu are need_threshold, the rest and the marks without "
                "the %zu need columns are the routine-only run's\n",needs.events.size()-routine.size(),needs.events.size(),n);
  }

// The journal is the trajectory: every person's levels are recomputed from its own events, as the document defines
// them. A segment runs from one rate event (activity_started, travel_started, arrived, teleported) to the next, at
// needRate of what the person then does; each need_threshold must be at the first whole second its segment leaves the
// zone, and at every rate event and mark the recomputed zone must be the journal's (none missing). The marks' levels
// must be the recomputed ones (four decimals) and in 0..1.
void checkNeeds(const Society::World& w, const Day& day) {
  const size_t n = Society::needCount(w), npcs = w.npcs.size();
  struct Seg { double level = 1, rate = 0; Time since = 0; };
  std::vector<Seg>      seg(npcs*n);
  std::vector<uint8_t>  zone(npcs*n,0);
  std::vector<uint16_t> state(npcs,Society::NoState);
  std::vector<uint8_t>  moving(npcs,0);
  // Needs are people's, but not of no_needs_guilds (orcs); a need not in use (needActive) stays at 1 and is "-".
  const auto has   = [&](uint32_t i) { return w.npcNeeds[i]!=0; };
  const auto inUse = [&](uint32_t i, size_t k) { return w.needActive.empty() || w.needActive[size_t(i)*n+k]!=0; };
  for(uint32_t i=0; i<npcs; ++i)
    for(size_t k=0; k<n; ++k)
      seg[i*n+k] = {inUse(i,k) ? w.config.needs.start[k] : 1.0,0,w.startTime()};
  size_t wrong = 0, missing = 0, outside = 0, levels = 0, rateEvents = 0, thresholds = 0, stray = 0, unused = 0;
  const auto report = [&](size_t& counter, const std::string& what) {
    if(++counter<=size_t(PrintLimit))
      std::printf("  %s\n",what.c_str());
    };
  const auto zoneAt = [&](size_t i, size_t k, Time t) {
    const auto& g = seg[i];
    return Society::needZone(w,k,Society::needLevelAt(g.level,g.rate,g.since,t));
    };
  // Per need: who went low and critical, and the events by threshold and direction.
  std::vector<std::set<uint32_t>> wentLow(n), wentCritical(n);
  std::map<std::string,size_t> byKind;
  // Mark rows: the need columns of person rows, in the marks' order.
  std::istringstream marks(day.marks);
  std::string row;
  std::getline(marks,row);
  size_t from = 0;
  for(size_t m=0; m<day.eventsAtMark.size(); ++m) {
    for(size_t e=from; e<day.eventsAtMark[m]; ++e) {
      const auto& ev = day.events[e];
      const uint32_t i = ev.npc;
      if(!has(i) || (ev.kind==Society::EventKind::NeedThreshold && !inUse(i,ev.a))) {
        if(ev.kind==Society::EventKind::NeedThreshold)
          report(stray,clock(w,ev.time)+" "+w.npcs.key[i]+": need_threshold of a need it has not");
        continue;
        }
      if(ev.kind==Society::EventKind::NeedThreshold) {
        ++thresholds;
        const size_t k = ev.a, x = i*n+k;
        const bool down = ev.reason==uint8_t(Society::NeedDirection::Down);
        const uint8_t before = zone[x], after = uint8_t(down ? before+1 : before-1);
        ++byKind[w.config.needs.id[k]+(ev.b==1 ? " low" : " critical")+(down ? " down" : " up")];
        if(down)
          (ev.b==1 ? wentLow : wentCritical)[k].insert(i);
        // Passed at this second, not before it (two thresholds can go in one second: the zone is then beyond `after`).
        const auto now  = zoneAt(x,k,ev.time);
        const bool order = down ? (before<2 && ev.b==after) : (before>0 && ev.b==before);
        const bool at    = down ? now>=after : now<=after;
        const bool first = ev.time==seg[x].since || (down ? zoneAt(x,k,ev.time-1)<=before : zoneAt(x,k,ev.time-1)>=before);
        if(!order || !at || !first)
          report(wrong,clock(w,ev.time)+" "+w.npcs.key[i]+" "+w.config.needs.id[k]+": the crossing is not where its "+
                 "segment puts it (zone "+std::to_string(before)+" -> "+std::to_string(after)+")");
        zone[x] = after;
        continue;
        }
      if(ev.kind!=Society::EventKind::ActivityStarted && ev.kind!=Society::EventKind::TravelStarted &&
         ev.kind!=Society::EventKind::Arrived && ev.kind!=Society::EventKind::Teleported)
        continue;
      ++rateEvents;
      if(ev.kind==Society::EventKind::ActivityStarted)
        state[i] = uint16_t(ev.a);
      if(ev.kind==Society::EventKind::TravelStarted)
        moving[i] = 1;
      if(ev.kind==Society::EventKind::Arrived)
        moving[i] = 0;
      for(size_t k=0; k<n; ++k) {
        const size_t x = i*n+k;
        auto& g = seg[x];
        if(zoneAt(x,k,ev.time)!=zone[x])
          report(missing,clock(w,ev.time)+" "+w.npcs.key[i]+" "+w.config.needs.id[k]+": a crossing before this event is "+
                 "not in the journal");
        const double l = Society::needLevelAt(g.level,g.rate,g.since,ev.time);
        if(!(l>=0 && l<=1))
          report(outside,w.npcs.key[i]+" level "+std::to_string(l));
        g = {l,Society::needRate(w,k,day.decay[x],state[i],moving[i]!=0),ev.time};
        }
      }
    from = day.eventsAtMark[m];
    // The mark: every NPC's row, people's need columns against the recomputation.
    const Time t = w.startTime()+Time(m)*Society::Marks::Period;
    for(uint32_t i=0; i<npcs; ++i) {
      std::getline(marks,row);
      size_t at = row.size();
      std::vector<double> got(n);
      std::vector<uint8_t> dash(n);
      for(size_t k=n; k-- > 0;) {
        const size_t comma = row.rfind(',',at-1);
        dash[k] = row.compare(comma+1,at-comma-1,"-")==0 ? 1 : 0;
        got[k]  = std::strtod(row.c_str()+comma+1,nullptr);
        at = comma;
        }
      for(size_t k=0; k<n; ++k) {
        const size_t x = i*n+k;
        if(!has(i) || !inUse(i,k)) {
          unused += has(i) ? 1 : 0;
          if(!dash[k])
            report(stray,clock(w,t)+" "+w.npcs.key[i]+" "+w.config.needs.id[k]+": a level in the marks of a need it has not");
          continue;
          }
        const auto& g = seg[x];
        const double l = Society::needLevelAt(g.level,g.rate,g.since,t);
        ++levels;
        if(!(got[k]>=0 && got[k]<=1) || !(l>=0 && l<=1))
          report(outside,clock(w,t)+" "+w.npcs.key[i]+" "+w.config.needs.id[k]+" level "+std::to_string(got[k]));
        if(std::abs(got[k]-l)>0.00005+1e-9)
          report(wrong,clock(w,t)+" "+w.npcs.key[i]+" "+w.config.needs.id[k]+": the mark says "+std::to_string(got[k])+
                 ", the journal gives "+std::to_string(l));
        if(zoneAt(x,k,t)!=zone[x])
          report(missing,clock(w,t)+" "+w.npcs.key[i]+" "+w.config.needs.id[k]+": a crossing before this mark is not in "+
                 "the journal");
        }
      }
    }
  std::string kinds;
  for(const auto& [k,c]:byKind)
    kinds += (kinds.empty() ? "" : ", ")+k+" "+std::to_string(c);
  std::string people;
  for(size_t k=0; k<n; ++k)
    people += (people.empty() ? "" : "; ")+w.config.needs.id[k]+" "+std::to_string(wentLow[k].size())+"/"+
              std::to_string(wentCritical[k].size());
  size_t needers = 0;
  for(uint32_t i=0; i<npcs; ++i)
    needers += has(i) ? 1 : 0;
  std::printf("needs recomputed from the journal: %zu need_threshold events (%s), %zu rate events, %zu mark levels; "
              "people low/critical in the day of %zu with needs (%zu people): %s; misplaced %zu, missing %zu, out of 0..1 %zu; "
              "needs not in use %zu (%zu mark cells \"-\"), stray levels or crossings of needs not had %zu\n",thresholds,
              kinds.c_str(),rateEvents,levels,needers,w.people,people.c_str(),wrong,missing,outside,w.unmet.size(),unused,stray);
  if(stray>0)
    fail("needs: "+std::to_string(stray)+" crossings or mark levels of needs an NPC does not have (no_needs_guilds, not in use)");
  if(wrong>0 || missing>0 || outside>0)
    fail("needs: "+std::to_string(wrong)+" misplaced crossings or levels, "+std::to_string(missing)+" missing crossings, "+
         std::to_string(outside)+" levels out of 0..1");
  if(thresholds==0)
    fail("needs: a day by the routine must cross thresholds");
  }

// The config file with only its needs emptied ("needs": []) on the game's data: the journal and the marks of the
// routine-only run byte for byte, though its states, object kinds and traits still name the needs.
void checkEmptyNeeds(const fs::path& exportPath, const fs::path& root, const Day& plain) {
  const auto config = root/"empty-config.json";
  {
    std::string text = read(SOCIETY_CONFIG);
    const auto from = text.find("\"needs\":"), to = text.find("\"states\":");
    need(from!=std::string::npos && to!=std::string::npos && from<to,"the config must list needs before states");
    text.replace(from,to-from,"\"needs\": [],\n  ");
    std::ofstream out(config,std::ios::binary);
    out << text;
  }
  const auto w = Society::loadWorld(exportPath,config);
  Society::SimConfig sc;
  sc.seed = Seed;
  auto sim = Society::makeSim(w,sc);
  Society::DecisionBatch batch;
  std::string journal = Society::Journal::header(w,Seed), marks = Society::Marks::header(w);
  const Time start = w.startTime();
  Society::Journal::append(journal,Society::drainEvents(sim));
  Society::Marks::append(marks,sim);
  for(Time t=start+Society::Marks::Period; t<=start+Society::DaySeconds; t+=Society::Marks::Period) {
    Society::advance(sim,batch,t);
    Society::Journal::append(journal,Society::drainEvents(sim));
    Society::Marks::append(marks,sim);
    }
  sameBytes("an empty config: the journal differs from the run without a config",plain.journal,journal);
  sameBytes("an empty config: the marks differ from the run without a config",plain.marks,marks);
  if(journal==plain.journal && marks==plain.marks)
    std::printf("\"needs\": [] on the game's data: the journal (%zu bytes) and the marks (%zu bytes) are the routine-only "
                "run's byte for byte\n",journal.size(),marks.size());
  }

// --- Decisions on the game's data ---------------------------------------------------------------------------

void checkTool(const Society::World& w, const fs::path& exportPath, const fs::path& dir, const fs::path& config = {},
               const std::string& policy = {});

enum class Policy { Teacher, Random, Routine };

// Plays to `t`, answering every batch with the policy (Routine: option 0, the routine, for every row).
size_t playTo(Society::Sim& sim, Society::DecisionBatch& batch, std::vector<Society::Choice>& choices, Time t, Policy p) {
  size_t rows = 0;
  while(Society::advance(sim,batch,t)>0) {
    rows += batch.size();
    if(p==Policy::Teacher)
      Society::teacher(sim,batch,choices);
    else if(p==Policy::Random)
      Society::randomPolicy(sim,batch,choices);
    else {
      choices.clear();
      for(auto npc:batch.npc)
        choices.push_back({npc,0,Society::Chooser::External});
      }
    Society::act(sim,choices);
    }
  return rows;
  }

struct DecidedDay {
  std::string journal, marks;
  std::vector<Society::Event> events;
  std::vector<size_t> movingAtMark;
  size_t rows = 0;
  uint64_t decisions = 0;
  };

const char* policyName(Policy p) {
  return p==Policy::Teacher ? "teacher" : p==Policy::Random ? "random" : "routine";
  }

// A day with a policy that decides, marks every 5 minutes; `until` cuts it (the whole day by default).
DecidedDay decidedDay(const Society::World& w, Policy p, Time until = -1) {
  Society::SimConfig config;
  config.seed      = Seed;
  config.decisions = true;
  auto sim = Society::makeSim(w,config);
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  DecidedDay day;
  day.journal = Society::Journal::header(w,Seed,policyName(p));
  day.marks   = Society::Marks::header(w,true);
  const Time start = w.startTime(), end = until<0 ? start+Society::DaySeconds : until;
  for(Time t=start; t<=end; t+=Society::Marks::Period) {
    day.rows += playTo(sim,batch,choices,t,p);
    const auto ev = Society::drainEvents(sim);
    Society::Journal::append(day.journal,ev);
    day.events.insert(day.events.end(),ev.begin(),ev.end());
    Society::Marks::append(day.marks,sim);
    size_t moving = 0;
    for(auto f:sim.s.flags)
      moving += (f & Society::Moving)!=0 ? 1 : 0;
    day.movingAtMark.push_back(moving);
    }
  day.decisions = sim.s.decisions;
  return day;
  }

bool decisionEvent(Society::EventKind k) {
  return k==Society::EventKind::DecisionRequested || k==Society::EventKind::ActionChosen ||
         k==Society::EventKind::ActionFailed || k==Society::EventKind::ActivityFinished ||
         k==Society::EventKind::PlaceHeld || k==Society::EventKind::PlaceReleased;
  }

// Each NPC's events without the decisions' own, in order (sorted within a second when `loose`: a routine taken
// through a decision may put an NPC's events of one second in another order).
std::vector<std::vector<Society::Event>> perNpc(const Society::World& w, const std::vector<Society::Event>& events, bool loose) {
  std::vector<std::vector<Society::Event>> ret(w.npcs.size());
  for(const auto& e:events)
    if(!decisionEvent(e.kind))
      ret[e.npc].push_back(e);
  if(loose)
    for(auto& list:ret)
      std::stable_sort(list.begin(),list.end(),[](const Society::Event& x, const Society::Event& y) {
        return std::make_tuple(x.time,uint8_t(x.kind),x.reason,x.entry,x.a,x.b,x.c) <
               std::make_tuple(y.time,uint8_t(y.kind),y.reason,y.entry,y.a,y.b,y.c);
        });
  return ret;
  }

bool sameEvent(const Society::Event& a, const Society::Event& b) {
  return a.time==b.time && a.npc==b.npc && a.kind==b.kind && a.reason==b.reason && a.entry==b.entry && a.a==b.a &&
         a.b==b.b && a.c==b.c;
  }

// The marks of NPC rows, the decisions' two columns dropped.
std::vector<std::string> markRows(const std::string& marks, bool decisions) {
  std::vector<std::string> ret;
  std::istringstream in(marks);
  std::string line;
  std::getline(in,line);
  while(std::getline(in,line)) {
    if(decisions)
      line.resize(line.rfind(',',line.rfind(',')-1));
    ret.push_back(line);
    }
  return ret;
  }

void checkDecisions(const Society::World& w, const Day& routine, const fs::path& exportPath, const fs::path& root) {
  const auto& d = w.config.decisions;
  size_t deciders = 0, protectedPeople = 0;
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    deciders        += Society::decides(w,i) ? 1 : 0;
    protectedPeople += w.npcs.person[i] && w.npcProtected[i] ? 1 : 0;
    }
  std::printf("decisions: K %u, travel limit %lld min, least time %lld min, posts release %s, protected %zu of %zu listed "
              "(people %zu), deciders %zu\n",d.menu,(long long)(d.travelLimit/60),(long long)(d.minDwell/60),
              d.postsRelease ? "yes" : "no",w.protectedFound,w.protectedListed,protectedPeople,deciders);
  if(!d.loaded || deciders==0 || w.protectedFound==0)
    fail("decisions: the config must have its decisions section, deciders and protected NPCs of this world");

  // A policy that always takes the routine: the routine-only run (events by NPC, marks without the two columns).
  const auto always = decidedDay(w,Policy::Routine);
  {
    const auto a = perNpc(w,always.events,true), b = perNpc(w,routine.events,true);
    size_t differ = 0;
    for(size_t i=0; i<a.size(); ++i) {
      bool same = a[i].size()==b[i].size();
      for(size_t k=0; same && k<a[i].size(); ++k)
        same = sameEvent(a[i][k],b[i][k]);
      if(!same && ++differ<=size_t(PrintLimit))
        std::printf("  %s: %zu events taking the routine through decisions, %zu by the routine alone\n",
                    w.npcs.key[i].c_str(),a[i].size(),b[i].size());
      }
    const bool marks = markRows(always.marks,true)==markRows(routine.marks,false);
    std::printf("the routine taken through %zu decisions (%zu rows answered): %zu NPCs whose events differ from the "
                "routine-only run, marks %s\n",size_t(always.decisions),always.rows,differ,marks ? "the same" : "differ");
    if(differ>0 || !marks)
      fail("decisions: always taking the routine must give the routine-only run");
    if(always.rows==0)
      fail("decisions: a day must ask decisions that only a policy answers");
  }

  // The teacher's day; who never decides does its routine-only day event for event.
  const auto day = decidedDay(w,Policy::Teacher);
  {
    std::map<Society::EventKind,size_t> kinds;
    for(const auto& e:day.events)
      ++kinds[e.kind];
    std::string text;
    for(const auto& [k,n]:kinds)
      if(decisionEvent(k))
        text += (text.empty() ? "" : ", ")+std::string(Society::eventName(k))+" "+std::to_string(n);
    const auto a = perNpc(w,day.events,false), b = perNpc(w,routine.events,false);
    size_t never = 0, differ = 0, protectedSame = 0;
    std::vector<uint8_t> decided(w.npcs.size(),0);
    for(const auto& e:day.events)
      if(e.kind==Society::EventKind::DecisionRequested)
        decided[e.npc] = 1;
    for(size_t i=0; i<a.size(); ++i) {
      if(Society::decides(w,uint32_t(i)) && decided[i])
        continue;
      ++never;
      bool same = a[i].size()==b[i].size();
      for(size_t k=0; same && k<a[i].size(); ++k)
        same = sameEvent(a[i][k],b[i][k]);
      differ += same ? 0 : 1;
      protectedSame += same && w.npcProtected[i] ? 1 : 0;
      }
    // Mark rows of the protected NPCs.
    const auto ma = markRows(day.marks,true), mb = markRows(routine.marks,false);
    size_t rows = 0, same = 0;
    for(size_t r=0; r<ma.size() && r<mb.size(); ++r) {
      if(!w.npcProtected[r%w.npcs.size()])
        continue;
      ++rows;
      same += ma[r]==mb[r] ? 1 : 0;
      }
    std::printf("a day with the teacher: %" PRIu64 " decisions, %zu rows answered by it (%s); %zu NPCs that never decide, "
                "%zu of them with other events than the routine-only run; protected: %zu with the same events, %zu of %zu "
                "mark rows the same\n",day.decisions,day.rows,text.c_str(),never,differ,protectedSame,same,rows);
    if(differ>0 || same!=rows || rows==0)
      fail("decisions: with the teacher the NPCs that never decide must do their routine-only day");
    if(day.rows==0 || kinds[Society::EventKind::ActivityFinished]==0)
      fail("decisions: the teacher must choose activities and finish them in a day");
  }

  // Repeat: the same seed gives the same journal, whatever the horizons of advance.
  {
    Society::SimConfig config;
    config.seed      = Seed;
    config.decisions = true;
    auto sim = Society::makeSim(w,config);
    Society::DecisionBatch batch;
    std::vector<Society::Choice> choices;
    std::string again = Society::Journal::header(w,Seed,"teacher");
    playTo(sim,batch,choices,w.startTime()+Society::DaySeconds,Policy::Teacher);
    Society::Journal::append(again,Society::drainEvents(sim));
    sameBytes("decisions: two teacher days with one seed (marks every 5 minutes, then one advance) give different journals",
              day.journal,again);
    if(day.journal==again)
      std::printf("repeat with the teacher: the same journal, %zu bytes (%zu events)\n",again.size(),day.events.size());
  }

  // Snapshot: in the middle of the busiest walking, restored, the same tail; head and tail are the whole day.
  {
    const auto marks = day.movingAtMark.size();
    size_t best = marks/4;
    for(size_t i=marks/4; i<marks*3/4; ++i)
      if(day.movingAtMark[i]>day.movingAtMark[best])
        best = i;
    const Time at = w.startTime()+Time(best)*Society::Marks::Period+150;
    Society::SimConfig config;
    config.seed      = Seed;
    config.decisions = true;
    auto sim = Society::makeSim(w,config);
    Society::DecisionBatch batch;
    std::vector<Society::Choice> choices;
    std::string head = Society::Journal::header(w,Seed,"teacher"), tail1, tail2;
    playTo(sim,batch,choices,at,Policy::Teacher);
    Society::Journal::append(head,Society::drainEvents(sim));
    size_t chosen = 0, held = 0;
    for(uint32_t i=0; i<w.npcs.size(); ++i)
      chosen += sim.s.mode[i]==uint8_t(Society::Mode::Chosen) ? 1 : 0;
    for(auto u:sim.s.objectUse)
      held += u;
    for(auto u:sim.s.pointUse)
      held += u;
    const auto snap = Society::save(sim);
    const Time end = w.startTime()+Society::DaySeconds;
    playTo(sim,batch,choices,end,Policy::Teacher);
    Society::Journal::append(tail1,Society::drainEvents(sim));
    Society::restore(sim,snap);
    playTo(sim,batch,choices,end,Policy::Teacher);
    Society::Journal::append(tail2,Society::drainEvents(sim));
    sameBytes("decisions: the tail after a restore differs from the tail before it",tail1,tail2);
    sameBytes("decisions: the journal cut by a snapshot differs from the whole teacher day's",day.journal,head+tail1);
    if(tail1==tail2 && day.journal==head+tail1)
      std::printf("snapshot with the teacher at %s (%zu NPCs in a chosen activity, %zu places held): the same tail of %zu "
                  "events, head and tail give the whole day\n",clock(w,at).c_str(),chosen,held,
                  tail1.size()/Society::Journal::RecordBytes);
    if(chosen==0 || held==0)
      fail("decisions: the snapshot must hold chosen activities and reservations");
  }

  // A choice out of its mask is a logic error, and nothing of the batch is applied.
  {
    Society::SimConfig config;
    config.seed      = Seed;
    config.decisions = true;
    auto sim = Society::makeSim(w,config);
    Society::DecisionBatch batch;
    std::vector<Society::Choice> choices;
    bool tried = false, thrown = false, kept = false;
    while(!tried && Society::advance(sim,batch,w.startTime()+Society::DaySeconds)>0) {
      Society::teacher(sim,batch,choices);
      for(size_t r=0; r<batch.size() && !tried; ++r)
        for(size_t j=0; j<batch.count[r]; ++j)
          if(!batch.mask[r*batch.stride+j]) {
            auto bad = choices;
            bad[r].option = uint16_t(j);
            const auto before = sim.s.emitted;
            try { Society::act(sim,bad); } catch(const std::logic_error&) { thrown = true; }
            kept = sim.s.emitted==before;
            tried = true;
            break;
            }
      Society::act(sim,choices);
      }
    std::printf("a choice out of its mask: %s, the batch %s\n",thrown ? "logic error" : "accepted",
                kept ? "not applied" : "applied");
    if(!tried || !thrown || !kept)
      fail("decisions: a choice out of its mask must throw before anything of the batch is applied");
  }

  // Speed: a day of the whole world with the teacher on one thread.
  {
    Society::SimConfig config;
    config.seed      = Seed;
    config.decisions = true;
    auto sim = Society::makeSim(w,config);
    Society::DecisionBatch batch;
    std::vector<Society::Choice> choices;
    const Time end = w.startTime()+Society::DaySeconds;
    const auto oneDay = [&]() {
      const auto from = Clock::now();
      Society::reset(sim,Seed);
      playTo(sim,batch,choices,end,Policy::Teacher);
      const auto ev = Society::drainEvents(sim);
      return std::make_pair(since(from),ev.size());
      };
    const auto [cold,events] = oneDay();
    std::vector<double> warm;
    for(int i=0; i<WarmDays; ++i)
      warm.push_back(oneDay().first);
    std::sort(warm.begin(),warm.end());
    const double median = warm[warm.size()/2];
    std::printf("speed with the teacher: a day of the whole world on one thread: %.2f ms with empty caches, %.2f ms median "
                "over %d more days; %zu events, %" PRIu64 " decisions; limit %.1f s\n",cold*1000.0,median*1000.0,WarmDays,
                events,sim.s.decisions,NeedsDayLimit);
    if(cold>NeedsDayLimit || median>NeedsDayLimit)
      fail("decisions: a day of the whole world with the teacher must take under "+std::to_string(NeedsDayLimit)+" s");
  }

  checkTool(w,exportPath,root/"teacher",SOCIETY_CONFIG,"teacher");
  }

// --- The tool --------------------------------------------------------------------------------------------

void checkTool(const Society::World& w, const fs::path& exportPath, const fs::path& dir, const fs::path& config,
               const std::string& policy) {
  const auto log = dir/"day.log";
  const auto cmd = shellQuote(SOCIETY_DAY)+" --world "+shellQuote(exportPath.string())+" --out "+shellQuote(dir.string())+
                   " --days "+std::to_string(ToolDays)+" --seed "+std::to_string(Seed)+
                   (config.empty() ? std::string() : " --config "+shellQuote(config.string()))+
                   (policy.empty() ? std::string() : " --policy "+policy)+" >"+shellQuote(log.string())+" 2>&1";
  fs::create_directories(dir);
  const int rc = std::system(cmd.c_str());
  std::string text;
  try { text = read(log); } catch(const std::exception&) {}
  for(const auto& line:lines(text))
    std::printf("  | %s\n",line.c_str());
  if(rc!=0) {
    fail("gothic-society-day exited with "+std::to_string(rc));
    return;
    }
  const auto journal = read(dir/"society-day.journal");
  const auto header  = Society::Journal::header(w,Seed,policy);
  if(journal.compare(0,header.size(),header)!=0 || (journal.size()-header.size())%Society::Journal::RecordBytes!=0)
    fail("gothic-society-day's journal has a wrong header or a cut record");
  size_t rows = 0;
  {
    std::ifstream in(dir/"society-marks.csv",std::ios::binary);
    std::string line;
    std::getline(in,line);
    if(line+"\n"!=Society::Marks::header(w,!policy.empty()))
      fail("gothic-society-day's marks have a wrong header: "+line);
    while(std::getline(in,line))
      ++rows;
  }
  const size_t expected = (ToolDays*size_t(Society::DaySeconds/Society::Marks::Period)+1)*w.npcs.size();
  if(rows!=expected)
    fail("gothic-society-day wrote "+std::to_string(rows)+" mark rows, expected "+std::to_string(expected));
  else
    std::printf("gothic-society-day%s%s: %lu days, journal %zu bytes (%zu events), marks %zu rows (%zu NPCs x %zu marks)\n",
                config.empty() ? "" : " --config",policy.empty() ? "" : (" --policy "+policy).c_str(),ToolDays,journal.size(),
                (journal.size()-header.size())/Society::Journal::RecordBytes,rows,w.npcs.size(),rows/w.npcs.size());
  }

}

void checkCombatCheckpoint() {
  using namespace Society::Combat;
  std::array<AttackProfile,4> profiles;
  for(auto& profile:profiles) {
    profile.rangeCm = 150;
    profile.recovery = 500;
    profile.hitPermille = 1000;
    profile.damageMask = 1;
    profile.damage[0] = 4;
    }
  profiles[0].damage[0] = 12;
  profiles[1].kind = AttackKind::Ranged;
  profiles[1].damage[0] = 12;
  profiles[1].flight = 200;
  profiles[1].recovery = 50;
  profiles[1].resourceCost = 1;
  profiles[2].kind = AttackKind::BeastMelee;
  profiles[3].kind = AttackKind::Magic;
  profiles[3].resourceCost = 2;
  profiles[3].stunDuration = 250;
  profiles[3].tickDamage = 2;
  profiles[3].tickPeriod = 80;
  profiles[3].effectDuration = 160;

  std::array<Combatant,4> actors;
  for(uint32_t i=0;i<actors.size();++i) {
    actors[i].id = actors[i].profile = i;
    actors[i].side = i/2;
    actors[i].hp = 12;
    }
  actors[0].hp = 30;
  actors[1].ammunition = 2;
  actors[1].target = 3;
  actors[3].mana = 2;
  auto fight = start(1000,3500,true,1,actors,profiles);
  while(nextEventAt(fight)==1000)
    step(fight);
  const auto checkpoint = save(fight);
  auto resumed = restore(checkpoint);
  need(checkpoint==save(resumed) && resumed.actors()[0].stunnedUntil==1250,"combat checkpoint lost active state");

  size_t arrows = 0, ticks = 0;
  while(nextEventAt(fight)) {
    const auto& event = step(fight);
    need(nextEventAt(resumed) && event==step(resumed),"resumed combat events diverged");
    arrows += event.kind==EventKind::Impact && event.actor==1;
    ticks += event.kind==EventKind::EffectTick;
    }
  need(!nextEventAt(resumed) && arrows==1 && ticks==2 && fight.winner()==0 && resumed.actors()[0].hp==18 &&
       resumed.actors()[1].ammunition==0 && resumed.actors()[3].mana==0,"combat checkpoint replay duplicated a strike or resource cost");

  auto sealed = restore(checkpoint);
  sealAttacks(sealed);
  sealed = restore(save(sealed));
  need(hasCommitted(sealed) && nextEventAt(sealed)==1080,"combat handoff lost effects or retained an unreleased attack");
  size_t committed = 0;
  while(hasCommitted(sealed)) {
    const auto& event = step(sealed);
    need(event.kind==EventKind::Impact || event.kind==EventKind::EffectTick,"combat handoff started another attack");
    ++committed;
    }
  need(committed==3 && sealed.actors()[0].hp==18 && sealed.actors()[1].ammunition==1 && sealed.winner()==0,
       "combat handoff changed a committed hit or charged an unreleased shot");

  for(const auto kind:{AttackKind::Ranged,AttackKind::Magic}) {
    for(const Millis flight:{199,200,201}) {
      AttackProfile profile;
      profile.kind = kind;
      profile.rangeCm = 150;
      profile.windup = 50;
      profile.recovery = 500;
      profile.flight = flight;
      profile.hitPermille = 1000;
      profile.resourceCost = 1;
      profile.damageMask = 1;
      profile.damage[0] = 4;
      Combatant attacker, target;
      attacker.id = 0;
      attacker.hp = target.hp = 20;
      attacker.ammunition = attacker.mana = 1;
      target.id = target.side = 1;
      target.readyAt = 250;
      const std::array pair{attacker,target};
      auto boundary = start(0,250,true,1,pair,std::span(&profile,1));
      size_t impacts = 0;
      while(nextEventAt(boundary))
        impacts += step(boundary).kind==EventKind::Impact;
      const bool lands = flight==199;
      const auto& after = boundary.actors()[0];
      need(impacts==size_t(lands) && boundary.actors()[1].hp==(lands ? 16 : 20) &&
           after.ammunition==1-int(lands && kind==AttackKind::Ranged) &&
           after.mana==1-int(lands && kind==AttackKind::Magic),
           "an attack must land before the deadline to spend ammunition or mana");
      }
    }

  const auto rejects = [](std::span<const uint8_t> data, bool gameplay) {
    try { restore(data,gameplay); } catch(const std::invalid_argument&) { return true; }
    return false;
    };
  need(rejects(std::span(checkpoint).first(checkpoint.size()-1),false) && rejects(checkpoint,true),
       "combat checkpoint accepted a truncated or uncalibrated runtime state");
  }

void checkEncounterSchedule() {
  using namespace Society::Combat;
  AttackProfile profile;
  profile.rangeCm = 150;
  profile.windup = 50;
  profile.recovery = 300;
  profile.hitPermille = 750;
  profile.damageMask = 1;
  profile.damage[0] = 10;
  constexpr Millis horizon = 20000;

  for(const uint32_t count : {0u,100u,1000u}) {
    Encounters encounters(0);
    const auto from = Clock::now();
    for(uint32_t i=0;i<count;++i) {
      Combatant a, b;
      a.id = 2*i;
      b.id = 2*i+1;
      a.hp = b.hp = 30;
      b.side = 1;
      b.position.x = 75;
      const std::array actors{a,b};
      auto encounter = start(0,horizon,false,i,actors,std::span(&profile,1));
      if(i==0) {
        encounters.insert(i,encounter);
        bool rejected = false;
        try {
          encounters.insert(count,encounter);
          }
        catch(const std::invalid_argument&) {
          rejected = true;
          }
        need(rejected && encounters.owner(0)==i,"combatant has overlapping encounters");
        }
      else {
        encounters.insert(i,std::move(encounter));
        }
      }

    const auto dispatchUntil = [](Encounters& scheduler, Millis end) {
      size_t steps = 0;
      while(scheduler.runNext(end))
        ++steps;
      return steps;
      };
    const auto prefix = dispatchUntil(encounters,450);
    auto snapshot = encounters;
    if(count!=0) {
      auto transferred = encounters.take(0);
      need(!encounters.owner(0) && !encounters.owner(1),"combatant ownership retained after transfer");
      need(transferred.outcome()==Outcome::Active && nextEventAt(transferred).has_value(),
           "active combat transfer lost progress");
      }
    else {
      need(!encounters.nextAt(),"empty schedule has a due event");
      }
    encounters = snapshot;

    size_t events = prefix;
    for(auto left = encounters.runNext(horizon), right = snapshot.runNext(horizon); left;
        left = encounters.runNext(horizon), right = snapshot.runNext(horizon)) {
      need(right && left->first==right->first && *left->second==*right->second,"combat replay diverged");
      ++events;
      }
    need(!snapshot.nextAt() && !encounters.nextAt(),"combat did not settle before the horizon");
    for(uint32_t i=0;i<count;++i) {
      const auto& encounter = encounters.at(i);
      const auto outcome = encounter.outcome();
      need((outcome==Outcome::Won || outcome==Outcome::Draw) && encounters.owner(2*i)==i,
           "combat outcome or ownership lost");
      const auto fighters = encounter.actors();
      need(std::ranges::count_if(fighters,[](const Combatant& actor) {
        return actor.state==ActorState::KnockedOut && actor.hp==1;
        })==(outcome==Outcome::Won ? 1 : 2),"nonlethal combat did not leave the knocked-out actors alive");
      }
    std::printf("combat schedule: %u encounters, %zu events, %.2f ms including replay\n",count,events,since(from)*1000);
    }
  }

void checkInterRegionTravel();
int main() {
  try {
    const auto* gothic = std::getenv("GOTHIC_DIR");
    need(gothic!=nullptr && *gothic!='\0',"GOTHIC_DIR must point to prepared Gothic II settings");
    const fs::path root = fs::current_path()/("society-core-contract-"+std::to_string(getpid()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code e; fs::remove_all(path,e); } } cleanup{root};
    fs::create_directories(root);
    checkTravelTime(); checkInterRegionTravel();
    checkRules();
    checkNeedRules(root);
    checkPlaces();
    checkRecheck();
    checkCheckpoint(root);
    checkFeatureEncoding();
    checkWayBack();
    checkCombatCheckpoint();
    checkEncounterSchedule();
    const auto exportPath = root/"world.json";
    const auto counts = exportWorld(gothic,exportPath,root/"export.log");
    const auto from = Clock::now();
    const auto world = Society::loadWorld(exportPath);
    checkLoad(world,counts,since(from));

    const auto day = dayWithMarks(world);
    checkRepeat(world,day);
    checkSnapshot(world,day);
    checkSpeed(world,DayLimit);
    checkTool(world,exportPath,root/"day");

    // Needs: the same day with the config file.
    checkEmptyNeeds(exportPath,root,day);
    const auto needsWorld = Society::loadWorld(exportPath,SOCIETY_CONFIG);
    checkConfig(needsWorld);
    std::printf("with needs:\n");
    const auto needsDay = dayWithMarks(needsWorld);
    checkSameRoutine(needsWorld,day,needsDay);
    checkNeeds(needsWorld,needsDay);
    checkRepeat(needsWorld,needsDay);
    checkSnapshot(needsWorld,needsDay);
    checkSpeed(needsWorld,NeedsDayLimit);
    checkTool(needsWorld,exportPath,root/"needs",SOCIETY_CONFIG);
    std::printf("with decisions:\n");
    checkDecisions(needsWorld,needsDay,exportPath,root);
    if(failures>0) {
      std::fprintf(stderr,"FAIL: society core contract: %d checks failed\n",failures);
      return EXIT_FAILURE;
      }
    std::puts("Society core contracts passed");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"FAIL: society core contract: %s\n",e.what());
    return EXIT_FAILURE;
    }
  }
