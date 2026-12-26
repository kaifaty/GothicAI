// The journeys of a resident district between its regions: an order that cannot be followed changes nothing, an
// order that can replaces the previous journey with its events, and both hold over a save. No world, no game files.

#include "game/serialize.h"
#include "world/residentdistrict_internal.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <chrono>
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
  bool                              big  = false; // so many people with a clock of their own that their shifts are mass ones

  static std::string bigTown() {
    std::string s(Town);
    s.resize(s.rfind(']'));
    for(uint32_t i=0; i<140; ++i)
      s += R"(,{"id":"M)"+std::to_string(i)+R"(","key":"M)"+std::to_string(i)+R"(","name":"m","guild":1,"person":true,
        "start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
        "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
                   {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]})";
    return s+"]}";
    }

  std::unique_ptr<ResidentDistrict> build(const std::vector<std::string>& checkpoints) const {
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{ResidentDistrict::WorldTemplate::parse(big ? bigTown() : Town,{},{})};
    require(tpl[0]->shifts.empty()!=big,"the mass shifts of the town");
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    for(uint32_t r=0; r<RegCount; ++r)
      specs.push_back({0,std::string(1,char('A'+r)),std::string(1,char('a'+r))+":",r+1u,checkpoints.empty() ? std::string() : checkpoints[r]});
    return std::unique_ptr<ResidentDistrict>(new ResidentDistrict(std::move(tpl),std::move(specs),false));
    }

  explicit DistrictTravelContract(bool big = false) : big(big) {
    it = build({});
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

  // One game second has several frames: what waits for the threads of the first one is done by the next ones.
  void to(Time t) {
    for(int frame=0; frame<16; ++frame) {
      it->advance(zero+t);
      it->syncBgWave();
      it->waitAllPrepCopies();
      it->recomputeNextWake();
      if(it->nextWake>zero+t)
        break;
      }
    }
  uint32_t away() const { return it->streams[0].awayCount; }

  bool order(uint32_t id, uint32_t reg, Time t) { // as startTravel does
    to(t);
    return it->startTravelInternal(id,reg,Society::NoPoint,zero+t,0,Society::NoNpc,true);
    }
  void sendByStream(uint32_t id, Time t, Time dwell = Dwell) { // as tickMigrations does
    to(t);
    require(it->startTravelInternal(id,B,Society::NoPoint,zero+t,dwell,0,false),"the stream could not send a resident to B");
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

  // Everything as of t, whichever regions had something to do last: a region with nothing to do keeps an older clock.
  std::string stateAt(Time t) {
    to(t);
    it->syncBgWave();
    for(auto& r:it->regions) {
      it->waitRegionFront(*r);
      if(r->front->sim.s.now<zero+t)
        r->front->advance(zero+t);
      }
    return state();
    }

  // The clock jumps over a part of the journey, as in a sleep of the hero (issue #2416): the resident has to be where
  // it would be had the clock ticked, and go on in the same way.
  static void skip(uint32_t id, Time begin, Time from, Time length, bool byStream, const char* name,
                   Time dwell = Dwell, bool big = false) {
    const std::string what = std::string(name)+(id==Shared ? ", shared clock, " : ", own clock, ")+std::to_string(length)+" s from "+
                             std::to_string(from)+", begun at "+std::to_string(begin);
    from += begin;
    // A load forgets how long a visitor is held back before a mass shift, so a loaded jump is held against loaded ticks.
    DistrictTravelContract ticks(big), jump(big), loadedTicks(big), loaded(big);
    for(auto* d:{&ticks,&jump,&loadedTicks,&loaded}) {
      if(byStream)
        d->sendByStream(id,begin,dwell); else
        require(d->order(id,B,begin),what+": the way to B is open");
      for(Time t=begin+1; t<=from; ++t)
        d->to(t);
      }
    loadedTicks.saveAndLoad(from);
    loaded.saveAndLoad(from);
    const Time till = from+length;
    for(Time t=from+1; t<=till; ++t)
      for(auto* d:{&ticks,&loadedTicks})
        d->to(t);
    require(jump.stateAt(till)==ticks.stateAt(till),what+": the state after the jump");
    require(loaded.stateAt(till)==loadedTicks.stateAt(till),what+": the state after a load and the jump");
    for(auto* d:{&loadedTicks,&loaded})
      d->saveAndLoad(till);
    require(jump.watch(id,till,till+End)==ticks.watch(id,till,till+End),what+": the journey after the jump");
    require(loaded.watch(id,till,till+End)==loadedTicks.watch(id,till,till+End),what+": the journey after a jump and a load");
    require(ticks.it->totalMigrations==(byStream ? 2u : 1u) && ticks.it->totalAutoReturns==(byStream ? 1u : 0u),what+": every border once");
    }

  static void skips() {
    constexpr Time Night = 9*3600, Evening = 14*3600, Shift = 12*3600; // 22:00 to 07:00, 08:00 to 22:00, 08:00 to 20:00
    for(uint32_t id:{Shared,Single})
      for(bool byStream:{true,false}) {
        const char* name = byStream ? "a visit" : "an order";
        for(Time from:{Time(0),Time(1),OnFoot,Between,Waiting,Time(420)})
          for(Time length:{40,100,160,300,420,599,600,601,3600})
            skip(id,0,from,length,byStream,name);
        skip(id,0,OnFoot, Evening,byStream,name);
        skip(id,0,Waiting,Evening+Night,byStream,name);
        if(byStream) // back in the minutes before the next turn, at 08:00
          for(Time end:{2*Shift+10,2*Shift+100,2*Shift+3600})
            skip(id,Shift-1000,OnFoot,end-(Shift-1000+OnFoot),byStream,"a visit overnight",Shift+640,true);
        // everybody's routine turns at 20:00: a visitor is held back in the minutes before it
        for(Time begin:{Shift-700,Shift-500,Shift-420,Shift-200,Shift-50})
          for(Time length:{Time(160),Time(300),Time(599),Time(601),Night})
            skip(id,begin,OnFoot,length,byStream,name,Dwell,true);
        }
    }

  // The streams that send visitors by themselves: from every region to a neighbour, about once a minute, for 5 to 10
  // minutes, from 7 to 22 o'clock.
  static ResidentDistrict::RawMigrationRule visitors() {
    ResidentDistrict::RawMigrationRule rule;
    rule.from       = "*";
    rule.to         = "*";
    rule.ratePerHour = 20;
    rule.dwellMin   = 5;
    rule.dwellMax   = 10;
    rule.minHour    = 7;
    rule.maxHour    = 22;
    rule.maxAwayPct = 1;
    return rule;
    }

  // A visitor counts for its stream as long as it is away, and nobody is away for nobody.
  void requireAwayCounts(const std::string& what) const {
    std::vector<uint32_t> away(it->streams.size());
    for(const auto& [id,j]:it->activeJourneys)
      if(j.streamIndex<away.size())
        ++away[j.streamIndex];
    for(const auto& [id,ret]:it->pendingReturns)
      if(ret.streamIndex<away.size())
        ++away[ret.streamIndex];
    for(size_t i=0; i<away.size(); ++i)
      require(it->streams[i].awayCount==away[i],what+": who is away for a stream");
    for(const auto& [id,at]:it->migrated)
      require(it->activeJourneys.contains(id) || it->pendingReturns.contains(id),what+": everybody away is on the way or awaited");
    }
  std::string streamState(Time t) {
    std::ostringstream s;
    s << stateAt(t) << " departures " << it->totalAutoDepartures << " returns " << it->totalAutoReturns;
    for(const auto& st:it->streams)
      s << ' ' << st.nextAt << ' ' << st.rngState << ' ' << st.awayCount;
    return s.str();
    }

  static void streams(Time from, Time length) {
    const std::string what = "visitors, "+std::to_string(length)+" s from "+std::to_string(from);
    DistrictTravelContract ticks, jump, again, loaded;
    for(auto* d:{&ticks,&jump,&again,&loaded}) {
      d->it->initMigrationStreams({visitors()},d->zero);
      d->it->recomputeNextWake();
      for(Time t=1; t<=from; ++t)
        d->to(t);
      }
    loaded.saveAndLoad(from);
    const size_t sent = jump.it->totalAutoDepartures, count = jump.it->streams.size();
    for(Time t=from+1; t<=from+length; ++t)
      ticks.to(t);
    const auto state = jump.streamState(from+length);
    require(again.streamState(from+length)==state,what+": the same jump twice");
    require(loaded.streamState(from+length)==state,what+": a load and the jump");
    ticks.requireAwayCounts(what+", ticks");
    jump.requireAwayCounts(what);

    const size_t made = ticks.it->totalAutoDepartures-sent, late = jump.it->totalAutoDepartures-sent;
    require(late<=(length>600 ? 0 : count),what+": a stream sends one visitor at the most when the clock stops, after ten minutes none");
    for(const auto& st:jump.it->streams)
      if(length>600) {
        const Time day = (jump.zero+from+length)%Society::DaySeconds;
        if(day>=7*3600 && day<22*3600-st.intervalSec)
          require(st.nextAt>jump.zero+from+length && st.nextAt<=jump.zero+from+length+st.intervalSec,what+": the next visitor within an interval");
        }
    for(const auto& [id,ret]:jump.it->pendingReturns)
      require(ret.returnAt>=jump.zero+from+length,what+": an overdue return");
    for(Time t=from+length+1; t<=from+length+3600; ++t)
      jump.to(t);
    jump.requireAwayCounts(what+", an hour later");
    const Time day = (jump.zero+from+length)%Society::DaySeconds;
    if(day>=7*3600 && day<20*3600)
      require(jump.it->totalAutoDepartures>sent+late,what+": the visitors go again");
    std::printf("visitors of %zu streams, %5llu s from %5llu: %3zu sent by the ticks, %zu by the jump\n",count,
                static_cast<unsigned long long>(length),static_cast<unsigned long long>(from),made,late);
    }

  // What a night costs a crowd with many people away: they all come home in their order. The time is printed only.
  static void night() {
    constexpr uint32_t Regions = 100, People = 200;
    std::string crowd(Town);
    crowd.resize(crowd.rfind(" {\"id\":\"T\",\"key\":\"T1\"",crowd.find("\"T2\"")));
    for(uint32_t i=0; i<People; ++i)
      crowd += (i>0 ? std::string(",") : std::string())+R"({"id":"T","key":"T)"+std::to_string(i)+R"(","name":"t","guild":1,"person":true,
        "start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
        "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
                   {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]})";
    crowd += "]}";
    DistrictTravelContract d;
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{ResidentDistrict::WorldTemplate::parse(crowd,{},{})};
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    for(uint32_t r=0; r<Regions; ++r)
      specs.push_back({0,"R"+std::to_string(r),"r"+std::to_string(r)+":",r+1u,{}});
    d.it.reset(new ResidentDistrict(std::move(tpl),std::move(specs),false));
    const uint32_t border = d.it->regions[0]->tpl->findPointId("BORDER");
    for(uint32_t r=0; r<Regions; ++r) {
      d.it->links.push_back({r,border,(r+1)%Regions,border,Transit});
      d.it->links.push_back({(r+1)%Regions,border,r,border,Transit});
      }
    d.it->rebuildLinkIndex();
    d.zero = d.it->lastAdvanceNow;
    auto rule = visitors();
    rule.ratePerHour = 0.2; rule.dwellMin = 30; rule.dwellMax = 60; rule.maxAwayPct = 0.05;
    d.it->initMigrationStreams({rule},d.zero);
    d.it->recomputeNextWake();
    constexpr Time Asleep = 11*3600; // from 19:00 to 6:00
    for(Time t=1; t<=Asleep; ++t)
      d.to(t);
    const size_t away = d.it->migrated.size();
    const auto   from = std::chrono::steady_clock::now();
    d.to(2*Asleep);
    const std::chrono::duration<double,std::milli> ms = std::chrono::steady_clock::now()-from;
    require(away>200,"many people away in the evening");
    require(d.it->migrated.empty() && d.it->pendingReturns.empty() && d.it->activeJourneys.empty(),"everybody at home in the morning");
    d.requireAwayCounts("the morning");
    std::printf("a night of %u people in %u regions, %zu of them away: %.1f ms\n",Regions*People,Regions,away,ms.count());
    }

  static void run() {
    skips();
    night();
    for(Time length:{599,600,601,3600})
      streams(1800,length);
    streams(13*3600,10*3600); // from 21:00 to 07:00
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
