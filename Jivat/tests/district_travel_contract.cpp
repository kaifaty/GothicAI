// The journeys of a resident district between its regions: an order that cannot be followed changes nothing, an
// order that can replaces the previous journey with its events, and both hold over a save. No world, no game files.

#include "game/serialize.h"
#include "world/residentdistrict_internal.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#  include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_DISTRICT_TRAVEL_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_DISTRICT_TRAVEL_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_DISTRICT_TRAVEL_HAS_ASAN 1
#endif
#if !defined(GOTHIC_DISTRICT_TRAVEL_HAS_ASAN)
#  define GOTHIC_DISTRICT_TRAVEL_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_DISTRICT_TRAVEL_HAS_ASAN == 0);

#if !GOTHIC_DISTRICT_TRAVEL_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

size_t checks = 0;

void require(bool cond, std::string_view msg) {
  ++checks;
  if(!cond)
    throw std::runtime_error("district travel contract: "+std::string(msg));
  }

double percentileUs(std::vector<double> samples, double p) {
  if(samples.empty())
    return 0.0;
  std::sort(samples.begin(),samples.end());
  const double pos = p * double(samples.size() - 1u);
  const size_t idx = std::min(samples.size() - 1u, size_t(pos + 0.5));
  return samples[idx];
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

#if !GOTHIC_DISTRICT_TRAVEL_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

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

  // Verbatim pre-optimization Dijkstra oracle used for exact tie-breaking parity and paired A/B/B/A baselines.
  static std::vector<uint32_t> legacyShortestLinkPath(const ResidentDistrict& d, uint32_t fromRegion, uint32_t toRegion) {
    if(fromRegion==toRegion)
      return {};
    const size_t n = d.regions.size();
    if(fromRegion>=n || toRegion>=n || d.links.empty() || d.linksFrom.size()!=n)
      return {};
    constexpr uint64_t Inf = std::numeric_limits<uint64_t>::max();
    std::vector<uint64_t> dist(n,Inf);
    std::vector<uint32_t> prevNode(n,Society::NoNpc);
    std::vector<uint32_t> prevLink(n,Society::NoNpc);
    using Node = std::pair<uint64_t,uint32_t>;
    std::priority_queue<Node,std::vector<Node>,std::greater<Node>> pq;
    dist[fromRegion] = 0;
    pq.push({0,fromRegion});
    while(!pq.empty()) {
      const auto [dCur,u] = pq.top();
      pq.pop();
      if(dCur>dist[u])
        continue;
      if(u==toRegion)
        break;
      for(uint32_t li:d.linksFrom[u]) {
        const auto& lk = d.links[li];
        const uint64_t cost = uint64_t(lk.transitSec)+1;
        if(dCur+cost<dist[lk.toRegion]) {
          dist[lk.toRegion]     = dCur+cost;
          prevNode[lk.toRegion] = u;
          prevLink[lk.toRegion] = li;
          pq.push({dCur+cost,lk.toRegion});
          }
        }
      }
    if(dist[toRegion]==Inf)
      return {};
    std::vector<uint32_t> path;
    for(uint32_t cur=toRegion; cur!=fromRegion; cur=prevNode[cur])
      path.push_back(prevLink[cur]);
    std::reverse(path.begin(),path.end());
    return path;
    }

  static std::unique_ptr<ResidentDistrict> buildSyntheticDistrict(uint32_t regionCount, uint32_t peoplePerRegion) {
    std::string crowd(Town);
    crowd.resize(crowd.rfind(" {\"id\":\"T\",\"key\":\"T1\"",crowd.find("\"T2\"")));
    for(uint32_t i=0; i<peoplePerRegion; ++i)
      crowd += (i>0 ? std::string(",") : std::string())+R"({"id":"T","key":"T)"+std::to_string(i)+R"(","name":"t","guild":1,"person":true,
        "start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,
        "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
                   {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]})";
    crowd += "]}";
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{ResidentDistrict::WorldTemplate::parse(crowd,{},{})};
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    specs.reserve(regionCount);
    for(uint32_t r=0; r<regionCount; ++r)
      specs.push_back({0,"R"+std::to_string(r),"r"+std::to_string(r)+":",r+1u,{}});
    return std::unique_ptr<ResidentDistrict>(new ResidentDistrict(std::move(tpl),std::move(specs),false));
    }

  static void shortestLinkPathParityAndCache() {
    constexpr uint32_t N = 12;
    auto dist = buildSyntheticDistrict(N,2);
    const uint32_t border = dist->regions[0]->tpl->findPointId("BORDER");
    auto addLink = [&](uint32_t from, uint32_t to, Time transit) {
      dist->links.push_back({from,border,to,border,transit});
      };

    // Parallel edges (equal and unequal cost) -> exact link-index tie-breaking.
    addLink(0,1,40);
    addLink(0,1,40);
    addLink(0,1,55);
    addLink(1,0,30);
    // Self-loop should never disturb shortest paths or from==to.
    addLink(0,0,5);
    // Equal-cost diamond: 0->2->5 (20+1 + 30+1 = 52) vs 0->3->5 (30+1 + 20+1 = 52), plus asymmetric return.
    addLink(0,2,20);
    addLink(2,5,30);
    addLink(0,3,30);
    addLink(3,5,20);
    addLink(5,3,15);
    addLink(3,0,15);
    // Multi-hop strictly cheaper than direct 1-hop: 0->4 (500+1=501) vs 0->8->9->4 (3*11=33).
    const size_t direct04Idx = dist->links.size();
    addLink(0,4,500);
    addLink(0,8,10);
    addLink(8,9,10);
    addLink(9,4,10);
    addLink(4,0,25);
    // Asymmetric directed links: (0,6) direct, (6,7->0) two-hop, (7,6) unreachable.
    addLink(0,6,10);
    addLink(6,7,12);
    addLink(7,0,14);
    addLink(5,6,5);
    addLink(1,2,18);
    addLink(2,4,22);
    // Isolated component 10 <-> 11 (unreachable from 0..9 and vice versa).
    addLink(10,11,15);
    addLink(11,10,25);
    dist->rebuildLinkIndex();

    // Precompute legacy oracle paths for all N*N directed pairs.
    std::vector<std::vector<uint32_t>> expected(size_t(N)*N);
    for(uint32_t u=0; u<N; ++u)
      for(uint32_t v=0; v<N; ++v)
        expected[size_t(u)*N+v] = legacyShortestLinkPath(*dist,u,v);

    // Verify asymmetric directed pair property and multi-hop optimality in fixture itself.
    require(expected[size_t(0)*N+6]!=expected[size_t(6)*N+0],"fixture: directed pair asymmetry");
    require(expected[size_t(0)*N+4].size()==3u,"fixture: 3-hop path cheaper than direct 1-hop");
    require(expected[size_t(0)*N+10].empty() && expected[size_t(10)*N+0].empty(),"fixture: unreachable island");

    // Pass 1 (cold): populate cache and verify exact parity.
    for(uint32_t u=0; u<N; ++u) {
      for(uint32_t v=0; v<N; ++v) {
        const auto got = dist->shortestLinkPath(u,v);
        require(got==expected[size_t(u)*N+v],"cold shortestLinkPath parity");
        }
      }
    require(dist->linkPathCache!=nullptr,"cache allocated on demand");
    const uint64_t expectedPairs = uint64_t(N)*(N-1u);
    require(dist->linkPathCache->misses==expectedPairs,"exact cold misses across all u!=v pairs");
    require(dist->linkPathCache->hits==0u,"no hits on first pass");
    require(dist->linkPathCache->entryCount==size_t(expectedPairs),"both reachable and negative pairs cached");

    // Pass 2 (warm): 0 heap allocations on repeated shortestLinkPathView across ALL pairs (reachable, negative, u==v, OOB).
    uint64_t warmAllocs = 0, warmBytes = 0;
    bool allMatched = true;
    {
      ScopedAllocCounter counter(warmAllocs,warmBytes);
      for(uint32_t u=0; u<N; ++u) {
        for(uint32_t v=0; v<N; ++v) {
          const auto view = dist->shortestLinkPathView(u,v);
          const auto& exp = expected[size_t(u)*N+v];
          if(view.size()!=exp.size() || !std::equal(view.begin(),view.end(),exp.begin()))
            allMatched = false;
          }
        }
      if(!dist->shortestLinkPathView(N,0).empty() || !dist->shortestLinkPathView(0,N).empty())
        allMatched = false;
    }
    require(allMatched,"warm shortestLinkPathView parity");
    require(dist->linkPathCache->hits==expectedPairs,"all u!=v pairs hit cache on second pass");
    require(dist->linkPathCache->misses==expectedPairs,"no extra misses on second pass");
    if(kCanCountAllocs)
      require(warmAllocs==0u,"warm shortestLinkPathView must perform 0 heap allocations");

    // Stamp wraparound boundary (UINT32_MAX -> 0 -> 1) parity.
    dist->invalidateLinkPathCache();
    dist->linkPathCache->stamp = std::numeric_limits<uint32_t>::max() - 1u;
    for(uint32_t v=0; v<N; ++v) {
      const auto got = dist->shortestLinkPath(0,v);
      require(got==expected[v],"stamp wraparound parity");
      }

    // In-place link edit (unchanged links.size()) + rebuildLinkIndex invalidates cache.
    // Lowering direct 0->4 transitSec from 500 to 1 makes direct 1-hop beat the 3-hop route.
    require(dist->links[direct04Idx].fromRegion==0u && dist->links[direct04Idx].toRegion==4u,"fixture direct04Idx is 0->4");
    dist->links[direct04Idx].transitSec = 1;
    dist->rebuildLinkIndex();
    require(dist->linkPathCache->entryCount==0u,"rebuildLinkIndex clears cached entries");
    const auto updatedExp = legacyShortestLinkPath(*dist,0,4);
    const auto updatedGot = dist->shortestLinkPath(0,4);
    require(updatedExp.size()==1u && updatedGot==updatedExp,"in-place link weight edit invalidated cache");

    // Exercise initMigrationStreams fixed-target reachability check via shortestLinkPathView (reachable + unreachable).
    ResidentDistrict::RawMigrationRule fixedReachable;
    fixedReachable.from        = "R0";
    fixedReachable.to          = "R4";
    fixedReachable.ratePerHour = 10.0;
    fixedReachable.dwellMin    = 5;
    fixedReachable.dwellMax    = 5;
    ResidentDistrict::RawMigrationRule fixedUnreachable = fixedReachable;
    fixedUnreachable.to = "R10";
    dist->initMigrationStreams({fixedReachable,fixedUnreachable},dist->lastAdvanceNow);
    require(dist->streams.size()==1u && dist->streams[0].targetRegion==4u,
            "initMigrationStreams keeps reachable fixed target and skips unreachable");

    // Direct loadTravel() warm-cache invalidation (before rebuildLinkIndex() is called).
    require(dist->linkPathCache->entryCount>0u,"cache is warm before loadTravel");
    std::vector<uint8_t> travelBytes;
    {
      Tempest::MemWriter writer(travelBytes);
      Serialize          out(writer);
      out.setEntry("travel");
      dist->saveTravel(out,false);
    }
    {
      Tempest::MemReader reader(travelBytes);
      Serialize          in(reader);
      require(in.setEntry("travel"),"saved travel entry present for loadTravel invalidation check");
      dist->loadTravel(in,false);
    }
    require(dist->linkPathCache->entryCount==0u,"loadTravel invalidates warm linkPathCache immediately");
    dist->rebuildLinkIndex();

    // Cache cap enforcement: bounded table/storage with exact fallback via reusable scratch (0 allocs once warmed).
    dist->invalidateLinkPathCache();
    dist->linkPathCache->maxCachedPairs    = 4;
    dist->linkPathCache->maxStorageEntries = 6;
    for(uint32_t u=0; u<N; ++u)
      for(uint32_t v=0; v<N; ++v)
        expected[size_t(u)*N+v] = legacyShortestLinkPath(*dist,u,v);
    for(uint32_t u=0; u<N; ++u)
      for(uint32_t v=0; v<N; ++v)
        require(dist->shortestLinkPath(u,v)==expected[size_t(u)*N+v],"capped cache pass 1 parity");
    require(dist->linkPathCache->entryCount<=4u,"cache respects maxCachedPairs cap");
    require(dist->linkPathCache->storage.size()<=6u,"cache respects maxStorageEntries cap");
    uint64_t cappedAllocs = 0, cappedBytes = 0;
    bool cappedOk = true;
    {
      ScopedAllocCounter counter(cappedAllocs,cappedBytes);
      for(uint32_t u=0; u<N; ++u) {
        for(uint32_t v=0; v<N; ++v) {
          const auto view = dist->shortestLinkPathView(u,v);
          const auto& exp = expected[size_t(u)*N+v];
          if(view.size()!=exp.size() || !std::equal(view.begin(),view.end(),exp.begin()))
            cappedOk = false;
          }
        }
    }
    require(cappedOk,"capped cache pass 2 parity");
    if(kCanCountAllocs)
      require(cappedAllocs==0u,"capped cache reuses Dijkstra scratch with 0 heap allocations once warm");

    // Zero-alloc cached refusal in startTravelInternal with zero mutation to an active journey.
    for(uint32_t id:{Shared,Single}) {
      DistrictTravelContract d;
      d.sendByStream(id,0);
      for(Time t=1; t<=OnFoot; ++t)
        d.to(t);
      const std::string beforeState = d.state();
      require(!d.it->startTravelInternal(id,C,Society::NoPoint,d.zero+OnFoot,0,Society::NoNpc,true),
              "initial refusal to unreachable C");
      require(d.state()==beforeState,"initial refusal leaves district state unchanged");
      require(d.it->linkPathCache!=nullptr,"refusal populated negative link cache");
      const uint64_t hitsBefore   = d.it->linkPathCache->hits;
      const uint64_t missesBefore = d.it->linkPathCache->misses;
      uint64_t refuseAllocs = 0, refuseBytes = 0;
      bool anyAccepted = false;
      {
        ScopedAllocCounter counter(refuseAllocs,refuseBytes);
        for(int rep=0; rep<64; ++rep) {
          if(d.it->startTravelInternal(id,C,Society::NoPoint,d.zero+OnFoot,0,Society::NoNpc,true))
            anyAccepted = true;
          }
      }
      require(!anyAccepted,"repeated refusals remain false");
      require(d.it->linkPathCache->hits==hitsBefore+64u && d.it->linkPathCache->misses==missesBefore,
              "repeated refusals hit negative cache without running Dijkstra");
      if(kCanCountAllocs)
        require(refuseAllocs==0u,"cached refused startTravelInternal must perform 0 heap allocations");
      require(d.state()==beforeState,"repeated cached refusals leave district state unchanged");
      }
    }

  // Separate baselines: (1) shortestLinkPath directed-pair reuse vs legacy Dijkstra (allocations, p50/p95/p99),
  // and (2) Timeline snapshot (Society::Sim copy + Timeline construction) measured independently without modification.
  static void migrationAndTimelineBaselines() {
    constexpr uint32_t Regions = 100, ReachableRegions = 90, People = 200;
    auto dist = buildSyntheticDistrict(Regions,People);
    const uint32_t border = dist->regions[0]->tpl->findPointId("BORDER");
    // Ring + chordal express links on regions [0..89]; [90..99] remain unreachable islands for refused-order queries.
    for(uint32_t r=0; r<ReachableRegions; ++r) {
      const uint32_t next = (r+1u)%ReachableRegions;
      dist->links.push_back({r,border,next,border,Transit});
      dist->links.push_back({next,border,r,border,Transit});
      if(r%5u==0u) {
        const uint32_t jump = (r+11u)%ReachableRegions;
        dist->links.push_back({r,border,jump,border,Transit+30});
        }
      }
    dist->rebuildLinkIndex();

    // 80 hot directed pairs (mix of neighbor, multi-hop, and unreachable refused pairs), queried 2,000 times.
    std::vector<std::pair<uint32_t,uint32_t>> hotPairs;
    hotPairs.reserve(80);
    for(uint32_t i=0; i<64; ++i) {
      const uint32_t from = (i*7u)%ReachableRegions;
      const uint32_t to   = (from + 1u + (i*13u)%29u)%ReachableRegions;
      hotPairs.push_back({from,to});
      }
    for(uint32_t i=0; i<16; ++i) {
      const uint32_t from = (i*5u)%ReachableRegions;
      const uint32_t to   = ReachableRegions + (i%(Regions-ReachableRegions));
      hotPairs.push_back({from,to});
      }
    constexpr size_t QueryCount = 2000;
    std::vector<std::pair<uint32_t,uint32_t>> workload;
    workload.reserve(QueryCount);
    for(size_t q=0; q<QueryCount; ++q)
      workload.push_back(hotPairs[(q*37u + q/80u)%hotPairs.size()]);

    // Verify 100% parity on all 80 hot pairs and measure cold miss allocations vs legacy.
    uint64_t legacyColdAllocs = 0, legacyColdBytes = 0;
    std::vector<std::vector<uint32_t>> expected(hotPairs.size());
    {
      ScopedAllocCounter counter(legacyColdAllocs,legacyColdBytes);
      for(size_t i=0; i<hotPairs.size(); ++i)
        expected[i] = legacyShortestLinkPath(*dist,hotPairs[i].first,hotPairs[i].second);
    }
    dist->invalidateLinkPathCache();
    // Count all 80 cold misses (including lazy cache creation, reusable stamped scratch, and table growth).
    uint64_t coldScratchAllocs = 0, coldScratchBytes = 0;
    bool coldParityOk = true;
    {
      ScopedAllocCounter counter(coldScratchAllocs,coldScratchBytes);
      for(size_t i=0; i<hotPairs.size(); ++i) {
        const auto view = dist->shortestLinkPathView(hotPairs[i].first,hotPairs[i].second);
        const auto& exp = expected[i];
        if(view.size()!=exp.size() || !std::equal(view.begin(),view.end(),exp.begin()))
          coldParityOk = false;
        }
    }
    require(coldParityOk,"100-region baseline cold parity");
    if(kCanCountAllocs)
      require(coldScratchAllocs<legacyColdAllocs,"reusable stamped scratch cuts cold-miss allocations vs legacy");

    // Paired A/B/B/A steady-state benchmark (batch of 10 queries per timing sample -> 200 samples/run, 400 per arm).
    constexpr size_t Batch = 10;
    std::vector<double> legacySamplesUs;
    std::vector<double> cachedSamplesUs;
    legacySamplesUs.reserve((QueryCount/Batch)*2u);
    cachedSamplesUs.reserve((QueryCount/Batch)*2u);
    uint64_t legacyWarmAllocs = 0, legacyWarmBytes = 0;
    uint64_t cachedWarmAllocs = 0, cachedWarmBytes = 0;
    size_t legacySink = 0, cachedSink = 0;

    auto runLegacy = [&]() {
      for(size_t i=0; i<QueryCount; i+=Batch) {
        const auto t0 = std::chrono::steady_clock::now();
        size_t acc = 0;
        for(size_t k=0; k<Batch; ++k) {
          const auto [u,v] = workload[i+k];
          acc += legacyShortestLinkPath(*dist,u,v).size();
          }
        const double us = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count()/double(Batch);
        legacySink += acc;
        legacySamplesUs.push_back(us);
        }
      };

    auto runCached = [&]() {
      for(size_t i=0; i<QueryCount; i+=Batch) {
        const auto t0 = std::chrono::steady_clock::now();
        size_t acc = 0;
        for(size_t k=0; k<Batch; ++k) {
          const auto [u,v] = workload[i+k];
          acc += dist->shortestLinkPathView(u,v).size();
          }
        const double us = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count()/double(Batch);
        cachedSink += acc;
        cachedSamplesUs.push_back(us);
        }
      };

    // Measure allocations cleanly outside timing vector push_back.
    {
      ScopedAllocCounter counter(legacyWarmAllocs,legacyWarmBytes);
      size_t acc = 0;
      for(const auto& [u,v]:workload)
        acc += legacyShortestLinkPath(*dist,u,v).size();
      legacySink += acc;
    }
    {
      ScopedAllocCounter counter(cachedWarmAllocs,cachedWarmBytes);
      size_t acc = 0;
      for(const auto& [u,v]:workload)
        acc += dist->shortestLinkPathView(u,v).size();
      cachedSink += acc;
    }
    runLegacy();
    runCached();
    runCached();
    runLegacy();
    require(legacySink>0u && legacySink==cachedSink,"A/B/B/A legacy and cached total hop counts must match");

    if(kCanCountAllocs) {
      require(cachedWarmAllocs==0u,"warm 2,000-query shortestLinkPathView workload must perform 0 heap allocations");
      require(legacyWarmAllocs>0u,"legacy Dijkstra performs heap allocations on the same workload");
      }

    std::printf("baseline[shortestLinkPath] regions=%u queries=%zu hot_pairs=%zu "
                "legacy_cold_allocs=%llu scratch_cold_allocs=%llu legacy_warm_allocs=%llu warm_allocs=%llu "
                "legacy_p50_us=%.3f legacy_p95_us=%.3f legacy_p99_us=%.3f "
                "cached_p50_us=%.3f cached_p95_us=%.3f cached_p99_us=%.3f hits=%llu misses=%llu\n",
                Regions,QueryCount,hotPairs.size(),
                static_cast<unsigned long long>(legacyColdAllocs),
                static_cast<unsigned long long>(coldScratchAllocs),
                static_cast<unsigned long long>(legacyWarmAllocs),
                static_cast<unsigned long long>(cachedWarmAllocs),
                percentileUs(legacySamplesUs,0.50),percentileUs(legacySamplesUs,0.95),percentileUs(legacySamplesUs,0.99),
                percentileUs(cachedSamplesUs,0.50),percentileUs(cachedSamplesUs,0.95),percentileUs(cachedSamplesUs,0.99),
                static_cast<unsigned long long>(dist->linkPathCache->hits),
                static_cast<unsigned long long>(dist->linkPathCache->misses));

    // Separate Baseline 2: Timeline snapshot (Society::Sim copy + deferred-bounds Timeline construction, untouched),
    // measured on a multi-clock district (bigTown, 142 independent clocks) so snapshot cost is realistic.
    constexpr size_t SnapSamples = 64;
    DistrictTravelContract multiClock(true);
    const auto& r0 = *multiClock.it->regions[0];
    std::vector<double> snapSamplesUs;
    snapSamplesUs.reserve(SnapSamples);
    uint64_t snapTotalAllocs = 0, snapTotalBytes = 0;
    {
      ScopedAllocCounter counter(snapTotalAllocs,snapTotalBytes);
      for(size_t s=0; s<SnapSamples; ++s) {
        const auto t0 = std::chrono::steady_clock::now();
        Society::Sim simCopy = r0.front->sim;
        auto tl = std::make_shared<ResidentDistrict::Timeline>(*r0.tpl,std::move(simCopy),true);
        const double us = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count();
        require(tl->boundsDeferred && !tl->spatialBuilt,"Timeline snapshot preserves deferred bounds and lazy spatial index");
        snapSamplesUs.push_back(us);
        }
    }
    std::printf("baseline[timeline_snapshot] clocks=%zu residents=%zu samples=%zu "
                "allocs_per_snap=%.1f bytes_per_snap=%.1f p50_us=%.3f p95_us=%.3f p99_us=%.3f\n",
                r0.clocks(),r0.size(),SnapSamples,
                double(snapTotalAllocs)/double(SnapSamples),
                double(snapTotalBytes)/double(SnapSamples),
                percentileUs(snapSamplesUs,0.50),percentileUs(snapSamplesUs,0.95),percentileUs(snapSamplesUs,0.99));
    }

  static void run() {
    shortestLinkPathParityAndCache();
    migrationAndTimelineBaselines();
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
