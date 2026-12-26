// The journeys of a resident district between its regions: an order that cannot be followed changes nothing, an
// order that can replaces the previous journey with its events, and both hold over a save. No world, no game files.

#include "game/serialize.h"
#include "world/residentdistrict_internal.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

size_t checks = 0;

void require(bool cond, const std::string& msg) {
  ++checks;
  if(!cond)
    throw std::runtime_error("district travel contract: "+msg);
  }

// 100 m from the home to the border, 100 s on foot. T1 and T2 share one clock, S1 has its own.
constexpr const char* Town = R"({"format":"society-world","version":3,"world":"TEST","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},"rooms":[],
"waypoints":[
 {"id":0,"name":"HOME","pos":[0,0,0],"freepoint":false,"near_waypoint":null,"room":null},
 {"id":1,"name":"BORDER","pos":[10000,0,0],"freepoint":false,"near_waypoint":null,"room":null}],
"edges":[[0,1,10000],[1,0,10000]],
"objects":[],
"npcs":[
 {"id":"T","key":"T1","name":"t","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]},
 {"id":"T","key":"T2","name":"t","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]},
 {"id":"S","key":"S1","name":"s","guild":2,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]}
]})";

}

struct DistrictTravelContract final {
  using Time = Society::Time;
  enum Reg : uint32_t { A, B, C, D, RegCount }; // A - B, A - D; nothing leads to C
  static constexpr Time     Never    = std::numeric_limits<Time>::max();
  static constexpr Time     Transit  = 60, Dwell = 240, Walk = 100;
  static constexpr uint32_t Shared   = 0, Single = 2; // residents of A
  // with a start at 0: over the border at 100, in B at 160, back over the border at 400, in A at 460
  static constexpr Time     OnFoot = 60, Between = 130, Waiting = 300, End = 900;

  std::unique_ptr<ResidentDistrict> it;
  Time                              zero = 0;

  static std::unique_ptr<ResidentDistrict> build(const std::vector<std::string>& checkpoints) {
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{ResidentDistrict::WorldTemplate::parse(Town,{},{})};
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    for(uint32_t r=0; r<RegCount; ++r)
      specs.push_back({0,std::string(1,char('A'+r)),std::string(1,char('a'+r))+":",r+1u,checkpoints.empty() ? std::string() : checkpoints[r]});
    return std::unique_ptr<ResidentDistrict>(new ResidentDistrict(std::move(tpl),std::move(specs),false));
    }

  DistrictTravelContract() : it(build({})) {
    const uint32_t border = it->regions[A]->tpl->findPointId("BORDER");
    for(auto [from,to] : {std::pair<uint32_t,uint32_t>{A,B},{B,A},{A,D},{D,A}})
      it->links.push_back({from,border,to,border,Transit});
    it->rebuildLinkIndex();
    // a migration stream that sends nobody by itself: the tests send and count for it
    ResidentDistrict::MigrationStream st;
    st.maxAway = 5;
    it->streams.push_back(std::move(st));
    zero = it->lastAdvanceNow;
    }

  void to(Time t) { it->advance(zero+t); }
  uint32_t away() const { return it->streams[0].awayCount; }

  bool order(uint32_t id, uint32_t reg, Time t) { // as startTravel does
    to(t);
    return it->startTravelInternal(id,reg,Society::NoPoint,zero+t,0,Society::NoNpc,true);
    }
  void sendByStream(uint32_t id, Time t) { // as tickMigrations does
    to(t);
    require(it->startTravelInternal(id,B,Society::NoPoint,zero+t,Dwell,0,false),"the stream could not send a resident to B");
    ++it->streams[0].awayCount;
    }

  void saveAndLoad(Time t) { // as save and load do
    to(t);
    std::vector<std::string> sims;
    for(auto& r:it->regions) {
      it->waitRegionFront(*r);
      r->front->sim.s.now = std::max(r->front->sim.s.now,zero+t);
      Society::drainEvents(r->front->sim);
      sims.push_back(Society::serialize(r->front->sim));
      }
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          out(writer);
      out.setEntry("travel");
      it->saveTravel(out,false);
    }
    auto next = build(sims);
    {
      Tempest::MemReader reader(bytes);
      Serialize          in(reader);
      require(in.setEntry("travel"),"the saved journeys are missing");
      next->loadTravel(in,false);
    }
    next->rebuildLinkIndex();
    next->rebuildBorderIndices();
    next->recomputeNextWake();
    it = std::move(next);
    }

  // Everything an order may touch, with the events and the clocks of all the regions.
  std::string state() const {
    std::ostringstream s;
    const auto event = [&](const ResidentDistrict::DueHeap& heap, uint32_t handle) {
      s << (handle==ResidentDistrict::DueHeap::InvalidHandle ? "-" : "+") << heap.size() << ' ';
      };
    for(uint32_t id=0; id<it->totalResidents; ++id) {
      if(auto j = it->activeJourneys.find(id); j!=it->activeJourneys.end()) {
        const auto& p = j->second;
        s << "journey " << id << ' ' << p.targetRegion << ' ' << p.targetPoint << ' ' << p.nextHop << ' '
          << p.returnDwellSec << ' ' << p.streamIndex << ' ' << p.borderDueAt << ' ';
        event(it->borderDue,p.borderDueHandle);
        for(uint32_t l:p.linkPath)
          s << l << ',';
        }
      if(auto r = it->pendingReturns.find(id); r!=it->pendingReturns.end()) {
        s << "return " << id << ' ' << r->second.returnAt << ' ' << r->second.streamIndex << ' ';
        event(it->returnDue,r->second.returnDueHandle);
        }
      if(auto t = it->inTransitById.find(id); t!=it->inTransitById.end()) {
        s << "transit " << id << ' ' << t->second.arriveAt << ' ' << t->second.linkIndex << ' ';
        event(it->transitDue,t->second.transitDueHandle);
        }
      if(auto m = it->migrated.find(id); m!=it->migrated.end())
        s << "at " << id << ' ' << m->second.region << ' ' << m->second.slot << ' ' << m->second.inTransit << ' ';
      }
    s << "away " << away() << " wake " << it->nextWake;
    for(const auto& r:it->regions) {
      Society::drainEvents(r->front->sim); // a checkpoint wants no unread events
      s << Society::serialize(r->front->sim);
      }
    return s.str();
    }

  // What a watcher sees of a resident: a line for every second something changed.
  std::string watch(uint32_t id, Time from, Time until) {
    std::ostringstream s;
    std::string last;
    for(Time t=from; t<=until; ++t) {
      to(t);
      const auto loc = it->currentLocate(id);
      std::ostringstream now;
      now << char('A'+loc.regionIndex) << (loc.inTransit ? " between" : "") << " crossings " << it->totalMigrations
          << " returns " << it->totalAutoReturns << " away " << away();
      if(now.str()!=last)
        s << t << ": " << now.str() << '\n';
      last = now.str();
      }
    return s.str();
    }

  static void refusal(uint32_t id, Time at, const char* name) {
    const std::string what = std::string(name)+(id==Shared ? ", shared clock" : ", own clock");
    DistrictTravelContract plain, asked, saved, control;
    for(auto* d:{&plain,&asked,&saved,&control})
      d->sendByStream(id,0);
    for(Time t=1; t<=at; ++t)
      for(auto* d:{&plain,&asked,&saved,&control})
        d->to(t);
    require(plain.state()==asked.state(),what+": two districts must agree before the order");
    require(plain.away()==1,what+": the resident is away");
    require(!asked.order(id,C,at) && !saved.order(id,C,at),what+": nothing leads to C");
    require(plain.state()==asked.state(),what+": a refused order must change nothing");
    saved.saveAndLoad(at);
    control.saveAndLoad(at);
    require(saved.state()==control.state(),what+": the save after a refusal");

    const auto way = plain.watch(id,at,End);
    require(asked.watch(id,at,End)==way,what+": the journey after a refusal");
    require(saved.watch(id,at,End)==way,what+": the journey after a refusal and a load");
    for(auto* d:{&plain,&asked,&saved}) {
      require(d->it->currentLocate(id).regionIndex==A && !d->it->currentLocate(id).inTransit,what+": home in the end");
      require(d->it->totalMigrations==2 && d->it->totalAutoReturns==1,what+": one way out and one back");
      require(d->away()==0,what+": nobody is away in the end");
      require(d->it->activeJourneys.empty() && d->it->pendingReturns.empty() && d->it->borderDue.empty() &&
              d->it->returnDue.empty() && d->it->transitDue.empty(),what+": nothing is left over");
      }
    }

  static void change(uint32_t id, Time at, size_t crossings, const char* name) {
    const std::string what = std::string(name)+(id==Shared ? ", shared clock" : ", own clock");
    DistrictTravelContract d, loaded;
    for(auto* x:{&d,&loaded}) {
      x->sendByStream(id,0);
      for(Time t=1; t<=at; ++t)
        x->to(t);
      require(x->order(id,D,at),what+": the way to D is open");
      const bool between = x->it->currentLocate(id).inTransit;
      require(x->it->activeJourneys.size()==1 && x->it->activeJourneys.at(id).targetRegion==D,what+": one journey, to D");
      require(x->it->pendingReturns.empty() && x->it->returnDue.empty(),what+": the old return is off");
      require(x->it->borderDue.size()==(between || x->it->inTransitById.contains(id) ? 0u : 1u),what+": one border event at most");
      require(x->it->transitDue.size()==x->it->inTransitById.size(),what+": one arrival");
      require(x->away()==0,what+": the stream no longer waits for the resident");
      }
    loaded.saveAndLoad(at);
    const auto way = d.watch(id,at,End);
    require(loaded.watch(id,at,End)==way,what+": the same after a load");
    require(d.it->currentLocate(id).regionIndex==D && !d.it->currentLocate(id).inTransit,what+": in D in the end\n"+way);
    require(d.it->totalMigrations==crossings && d.it->totalAutoReturns==0,what+": every border once\n"+way);
    require(d.it->activeJourneys.empty() && d.it->borderDue.empty() && d.it->transitDue.empty(),what+": nothing is left over");
    }

  static void run() {
    for(uint32_t id:{Shared,Single}) {
      refusal(id,OnFoot,"on foot to the border");
      refusal(id,Between,"between the regions");
      refusal(id,Waiting,"waiting for the return");
      change (id,OnFoot, 1,"redirected on foot");
      change (id,Between,3,"redirected between the regions"); // lands in B, back through A
      change (id,Waiting,3,"redirected while waiting");
      }
    }
  };

int main() {
  try {
    DistrictTravelContract::run();
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
    }
  std::printf("district travel contract: %zu checks passed\n",checks);
  return 0;
  }
