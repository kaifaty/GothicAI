#pragma once

#include "residentdistrict.h"

#include "resources.h"
#include "game/gamerules.h"
#include "society/encounters.h"
#include "world.h"
#include "worldchunkmanifest.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace residentdistrict_detail {

constexpr size_t        MassClocks            = 128;
constexpr Society::Time PrepareLead           = 360; // game seconds (~24.8 real seconds) for multi-region pre-prepare
constexpr uint32_t      NoGroup               = 0xFFFFFFFFu;
constexpr float         MeetDistance          = 1500.f; // cm, as FarWorld.meeting on the server
constexpr Society::Time SkipMin               = 30;  // game seconds between two ticks: more is a jump (a sleep, `set time`)
constexpr uint32_t      CheckpointVersion     = 12;
constexpr uint32_t      PlainItemsVersion     = 10; // read only: item corrections without atLeast, no social state
constexpr uint32_t      SocialTransitVersion  = 11; // read only: the same with the social state of the travellers
constexpr size_t        BatchKeepLimit        = 64;
constexpr float         MaterializeRadius     = 6000.f;
constexpr float         DematerializeRadius   = 7500.f;
constexpr uint64_t      MinBodyLifetimeMs        = 1000;
constexpr size_t        MaxMaterializePerTick    = 1;
constexpr size_t        MaxSpatialBuildsPerTick  = 2;
constexpr size_t        MaxOverlapRegionsPerTick = 64;

using Clock = std::chrono::steady_clock;

inline uint64_t nsSince(Clock::time_point start) {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
  }

inline uint64_t packCell(int32_t x, int32_t z) {
  return (uint64_t(uint32_t(x))<<32) | uint32_t(z);
  }

// Exact 64x64 occupancy bitmap of 32 m cells for x,z in [-32..31] (covers [-1024m..+1024m), 1 uint64_t per Z row).
constexpr int32_t OccupancyCellSize = 3200;
constexpr int32_t CellGridMin       = -32;
constexpr int32_t CellGridMax       = 31;
constexpr int32_t CellGridSpan      = 64;

struct OccupancyCell {
  int32_t x = 0;
  int32_t z = 0;

  static OccupancyCell fromPosition(float px, float pz) noexcept {
    return {int32_t(std::floor(double(px)/OccupancyCellSize)),
            int32_t(std::floor(double(pz)/OccupancyCellSize))};
    }
  };

inline uint64_t rowBitMask(int32_t loX, int32_t hiX) noexcept {
  const uint32_t lo    = uint32_t(loX-CellGridMin);
  const uint32_t count = uint32_t(hiX-loX+1);
  if(count>=64u)
    return ~uint64_t(0);
  return ((uint64_t(1u)<<count)-1u)<<lo;
  }

inline void markCellMask(std::array<uint64_t,64>& mask, bool& full, int32_t x, int32_t z) noexcept {
  if(x<CellGridMin || x>CellGridMax || z<CellGridMin || z>CellGridMax) {
    full = true;
    return;
    }
  mask[size_t(z-CellGridMin)] |= uint64_t(1u)<<uint32_t(x-CellGridMin);
  }

inline void markCellMaskRect(std::array<uint64_t,64>& mask, bool& full,
                             int32_t loX, int32_t hiX, int32_t loZ, int32_t hiZ) noexcept {
  if(loX<CellGridMin || hiX>CellGridMax || loZ<CellGridMin || hiZ>CellGridMax) {
    full = true;
    return;
    }
  const uint64_t xBits = rowBitMask(loX,hiX);
  for(int32_t z=loZ; z<=hiZ; ++z)
    mask[size_t(z-CellGridMin)] |= xBits;
  }

inline bool testCellMaskRect(const std::array<uint64_t,64>& mask, bool full,
                             int32_t loX, int32_t hiX, int32_t loZ, int32_t hiZ) noexcept {
  if(full)
    return true;
  const int32_t clLoX = std::max(loX,CellGridMin);
  const int32_t clHiX = std::min(hiX,CellGridMax);
  const int32_t clLoZ = std::max(loZ,CellGridMin);
  const int32_t clHiZ = std::min(hiZ,CellGridMax);
  if(clLoX>clHiX || clLoZ>clHiZ)
    return false;
  const uint64_t xBits = rowBitMask(clLoX,clHiX);
  for(int32_t z=clLoZ; z<=clHiZ; ++z)
    if((mask[size_t(z-CellGridMin)] & xBits)!=0)
      return true;
  return false;
  }

std::string compressBytes(std::string_view raw);
std::string decompressBytes(std::string_view compressed, uint32_t rawSize);
std::vector<Society::Time> computeShifts(const Society::World& data);

struct Journey {
  uint32_t         place  = 0;
  uint32_t         dest   = 0;
  uint32_t         guild  = 0;
  Society::SimTime depart = 0;
  Society::SimTime arrive = 0;
  bool operator==(const Journey&) const = default;
  };

struct JourneyHash {
  size_t operator()(const Journey& j) const noexcept {
    uint64_t h = uint64_t(j.place)*0x9e3779b97f4a7c15ull;
    h ^= uint64_t(j.dest)*0xbf58476d1ce4e5b9ull + 0x9e3779b97f4a7c15ull + (h<<6) + (h>>2);
    h ^= uint64_t(uint32_t(j.depart))*0x94d049bb133111ebull + (h<<6) + (h>>2);
    h ^= uint64_t(uint32_t(j.arrive))*0x517cc1b727220a95ull + (h<<6) + (h>>2);
    h ^= uint64_t(j.guild) + (h<<6) + (h>>2);
    return size_t(h);
    }
  };

inline void trimBatch(Society::DecisionBatch& b, std::vector<Society::Choice>& choices) {
  b.clear();
  choices.clear();
  if(b.menu.capacity()>BatchKeepLimit*Society::MenuSize) {
    const size_t stride = b.stride;
    b = Society::DecisionBatch{};
    b.stride = stride;
    }
  if(choices.capacity()>BatchKeepLimit)
    choices.shrink_to_fit();
  }

}

struct ResidentDistrict::WorldTemplate {
  std::string                                     compressedSource;
  uint32_t                                        rawSourceBytes = 0;
  Society::DistrictResidents                      rows; // empty when routineShared == false
  Society::World                                  data;
  mutable std::unique_ptr<Society::SharedCaches>  caches;
  std::vector<Society::Time>                      shifts;
  std::unordered_map<std::string_view,uint32_t>   pointByName;
  std::vector<const WayPoint*>                    wayPoints;
  std::vector<residentdistrict_detail::OccupancyCell> pointOccCells;
  std::vector<size_t>                             clockInstanceSymbols;
  std::vector<ScriptFn>                           stateFns;
  std::vector<uint32_t>                           clockRowsOffset;
  std::vector<uint32_t>                           clockRowsIds;
  bool                                            routineShared = false;

  size_t   residentCount() const { return routineShared ? rows.key.size() : data.npcs.size(); }
  size_t   clockCount()    const { return data.npcs.size(); }
  uint32_t clockOf(uint32_t localId) const { return routineShared ? rows.clock.at(localId) : localId; }
  uint32_t firstOf(uint32_t clockId) const { return routineShared ? rows.first[clockId] : clockId; }
  uint32_t countOf(uint32_t clockId) const { return routineShared ? rows.count[clockId] : 1u; }
  std::string_view baseKey(uint32_t localId) const { return routineShared ? rows.key.at(localId) : data.npcs.key.at(localId); }

  uint32_t findPointId(std::string_view name) const {
    if(auto it = pointByName.find(name); it!=pointByName.end())
      return it->second;
    return Society::NoPoint;
    }

  // Everything the clocks need; what belongs to the loaded world (way points, symbols, functions) is left unknown.
  static std::shared_ptr<WorldTemplate> parse(std::string_view rawJson, const std::filesystem::path& configPath,
                                              std::string_view configBytes) {
    auto tpl = std::make_shared<WorldTemplate>();
    tpl->rawSourceBytes   = uint32_t(rawJson.size());
    tpl->compressedSource = residentdistrict_detail::compressBytes(rawJson);
    if(configPath.empty()) {
      tpl->routineShared = true;
      tpl->data = Society::parseRoutineDistrict(rawJson,tpl->rows);
      } else {
      tpl->routineShared = false;
      tpl->data = Society::parseWorld(rawJson,configBytes,configPath.parent_path());
      if(!tpl->data.config.decisions.loaded)
        throw std::runtime_error("resident district needs a decisions config");
      const auto& keys = tpl->data.npcs.key;
      if(std::unordered_set<std::string_view>(keys.begin(),keys.end()).size()!=keys.size())
        throw std::runtime_error("duplicate resident keys");
      }
    tpl->shifts = residentdistrict_detail::computeShifts(tpl->data);
    tpl->caches = std::make_unique<Society::SharedCaches>(tpl->data);
    tpl->pointByName.reserve(tpl->data.points.size());
    tpl->wayPoints.resize(tpl->data.points.size(),nullptr);
    tpl->pointOccCells.resize(tpl->data.points.size());
    for(uint32_t i=0; i<tpl->data.points.size(); ++i) {
      tpl->pointByName.emplace(tpl->data.points.name[i],i);
      const auto& pos = tpl->data.points.pos[i];
      tpl->pointOccCells[i] = residentdistrict_detail::OccupancyCell::fromPosition(pos[0],pos[2]);
      }
    tpl->clockInstanceSymbols.resize(tpl->data.npcs.size(),size_t(-1));
    tpl->stateFns.resize(tpl->data.stateNames.size());
    if(tpl->routineShared) {
      const size_t clocks = tpl->data.npcs.size();
      tpl->clockRowsOffset.assign(clocks+1,0u);
      for(uint32_t c:tpl->rows.clock)
        ++tpl->clockRowsOffset[size_t(c)+1];
      for(size_t c=1; c<=clocks; ++c)
        tpl->clockRowsOffset[c] += tpl->clockRowsOffset[c-1];
      tpl->clockRowsIds.resize(tpl->rows.clock.size());
      std::vector<uint32_t> writePos(tpl->clockRowsOffset.begin(),tpl->clockRowsOffset.begin()+ptrdiff_t(clocks));
      for(uint32_t loc=0; loc<tpl->rows.clock.size(); ++loc) {
        const uint32_t c = tpl->rows.clock[loc];
        tpl->clockRowsIds[writePos[c]++] = loc;
        }
      }
    return tpl;
    }

  static std::shared_ptr<const WorldTemplate> build(const World& owner, std::string_view rawJson,
                                                    const std::filesystem::path& configPath,
                                                    std::string_view configBytes) {
    auto tpl = parse(rawJson,configPath,configBytes);
    if(tpl->data.version!=3 || tpl->data.dataFingerprint.empty() ||
       tpl->data.dataFingerprint!=Resources::selectedBaseFingerprint() ||
       !std::ranges::equal(tpl->data.worldName,owner.name(),
                           [](unsigned char a,unsigned char b) { return std::toupper(a)==std::toupper(b); }))
      throw std::runtime_error("resident district belongs to a different world or base");
    for(size_t i=0; i<tpl->data.points.size(); ++i)
      tpl->wayPoints[i] = owner.findPoint(tpl->data.points.name[i],false);
    for(size_t c=0; c<tpl->data.npcs.size(); ++c)
      tpl->clockInstanceSymbols[c] = owner.rules().findSymbolIndex(tpl->data.npcs.id[c]);
    for(size_t s=0; s<tpl->data.stateNames.size(); ++s)
      tpl->stateFns[s] = owner.rules().findFunction(tpl->data.stateNames[s]);
    return tpl;
    }
  };

class ResidentDistrict::PrepPool final {
  public:
    explicit PrepPool(size_t threadCount) {
      const size_t n = std::max<size_t>(1,threadCount);
      workers.reserve(n);
      for(size_t i=0; i<n; ++i)
        workers.emplace_back([this]() { run(); });
      }

    ~PrepPool() {
      {
        std::lock_guard lock(mutex);
        shutdown = true;
      }
      cv.notify_all();
      for(auto& t:workers)
        if(t.joinable())
          t.join();
      }

    template<class Fn>
    auto submitHigh(Fn&& fn) -> std::future<std::invoke_result_t<Fn>> {
      return enqueue(true,std::forward<Fn>(fn));
      }

    template<class Fn>
    auto submitLow(Fn&& fn) -> std::future<std::invoke_result_t<Fn>> {
      return enqueue(false,std::forward<Fn>(fn));
      }

    template<class Fn>
    auto submit(Fn&& fn) -> std::future<std::invoke_result_t<Fn>> {
      return submitHigh(std::forward<Fn>(fn));
      }

  private:
    template<class Fn>
    auto enqueue(bool high, Fn&& fn) -> std::future<std::invoke_result_t<Fn>> {
      using R = std::invoke_result_t<Fn>;
      auto task = std::make_shared<std::packaged_task<R()>>(std::forward<Fn>(fn));
      auto fut  = task->get_future();
      {
        std::lock_guard lock(mutex);
        auto& q = high ? highQueue : lowQueue;
        q.emplace_back([task]() { (*task)(); });
      }
      cv.notify_one();
      return fut;
      }

    void run() {
      for(;;) {
        std::function<void()> job;
        {
          std::unique_lock lock(mutex);
          cv.wait(lock,[&]() { return shutdown || !highQueue.empty() || !lowQueue.empty(); });
          if(shutdown && highQueue.empty() && lowQueue.empty())
            return;
          auto& q = !highQueue.empty() ? highQueue : lowQueue;
          job = std::move(q.front());
          q.pop_front();
        }
        job();
        }
      }

    std::mutex                        mutex;
    std::condition_variable           cv;
    std::deque<std::function<void()>> highQueue;
    std::deque<std::function<void()>> lowQueue;
    std::vector<std::thread>          workers;
    bool                              shutdown = false;
  };

struct ResidentDistrict::Timeline {
  using Journey     = residentdistrict_detail::Journey;
  using JourneyHash = residentdistrict_detail::JourneyHash;

  struct Group {
    Journey               key;
    uint32_t              head       = Society::NoNpc;
    uint32_t              clockCount = 0;
    uint32_t              residents  = 0;
    std::vector<uint64_t> footprint;
    bool                  alive      = false;
    };

  const WorldTemplate*                               tpl = nullptr;
  Society::Sim                                       sim;
  std::vector<Society::Choice>                       choices;
  std::vector<Group>                                 groups;
  std::vector<uint32_t>                              freeGroups;
  std::unordered_map<Journey,uint32_t,JourneyHash>   groupByKey;
  std::unordered_map<uint64_t,std::vector<uint32_t>> cells;
  std::vector<uint32_t>                              groupOf;
  std::vector<uint32_t>                              prevInGroup;
  std::vector<uint32_t>                              nextInGroup;
  std::vector<uint32_t>                              groupStamp;
  uint32_t                                           queryStamp = 0;
  std::vector<Society::Time>                         massArrivals;
  int32_t                                            minCellX = std::numeric_limits<int32_t>::max();
  int32_t                                            maxCellX = std::numeric_limits<int32_t>::min();
  int32_t                                            minCellZ = std::numeric_limits<int32_t>::max();
  int32_t                                            maxCellZ = std::numeric_limits<int32_t>::min();
  std::array<uint64_t,64>                            cellMask{};
  bool                                               cellMaskFull = false;
  bool                                               spatialBuilt = false;
  bool                                               boundsDeferred = false;
  uint64_t                                           prepareNs = 0, batchNs = 0;

  Timeline(const WorldTemplate& t, Society::Sim state, bool deferBounds = false)
    : tpl(&t), sim(std::move(state)), boundsDeferred(deferBounds) {
    Society::reserveQueue(sim);
    if(!boundsDeferred)
      recomputeBounds();
    }

  Timeline(const Timeline&) = delete;

  bool isSlotInactive(uint32_t id) const {
    const auto& s = sim.s;
    return (s.state[id]==Society::NoState && s.stateEnd[id]==Society::NeverSimTime &&
            !(s.flags[id]&Society::Moving)) ||
           (id>=tpl->clockCount() && !Society::isGuestActive(sim,id));
    }

  void markOccupancySpan(int32_t loX, int32_t hiX, int32_t loZ, int32_t hiZ) noexcept {
    minCellX = std::min(minCellX,loX);
    maxCellX = std::max(maxCellX,hiX);
    minCellZ = std::min(minCellZ,loZ);
    maxCellZ = std::max(maxCellZ,hiZ);
    if(!cellMaskFull)
      residentdistrict_detail::markCellMaskRect(cellMask,cellMaskFull,loX,hiX,loZ,hiZ);
    }

  void noteBoundsForSlot(uint32_t id) {
    if(id>=sim.s.place.size() || isSlotInactive(id))
      return;
    const uint32_t from = sim.s.place[id];
    const auto c0 = tpl->pointOccCells[from];
    const bool moving = (sim.s.flags[id]&Society::Moving)!=0;
    if(!moving) {
      minCellX = std::min(minCellX,c0.x);
      maxCellX = std::max(maxCellX,c0.x);
      minCellZ = std::min(minCellZ,c0.z);
      maxCellZ = std::max(maxCellZ,c0.z);
      if(!cellMaskFull)
        residentdistrict_detail::markCellMask(cellMask,cellMaskFull,c0.x,c0.z);
      return;
      }
    auto prev = c0;
    markOccupancySpan(prev.x,prev.x,prev.z,prev.z);
    for(const uint32_t point:sim.pathRoute(from,sim.s.dest[id])) {
      const auto next = tpl->pointOccCells[point];
      markOccupancySpan(std::min(prev.x,next.x),std::max(prev.x,next.x),
                        std::min(prev.z,next.z),std::max(prev.z,next.z));
      prev = next;
      }
    }

  void recomputeBounds() {
    boundsDeferred = false;
    minCellX = std::numeric_limits<int32_t>::max();
    maxCellX = std::numeric_limits<int32_t>::min();
    minCellZ = std::numeric_limits<int32_t>::max();
    maxCellZ = std::numeric_limits<int32_t>::min();
    cellMask = {};
    cellMaskFull = false;
    const size_t n = sim.s.place.size();
    for(uint32_t i=0; i<n; ++i)
      noteBoundsForSlot(i);
    }

  bool mayOverlap(int32_t loX, int32_t hiX, int32_t loZ, int32_t hiZ) const noexcept {
    if(maxCellX<loX || minCellX>hiX || maxCellZ<loZ || minCellZ>hiZ)
      return false;
    return residentdistrict_detail::testCellMaskRect(cellMask,cellMaskFull,loX,hiX,loZ,hiZ);
    }

  void clearSpatialIndex() {
    if(!spatialBuilt)
      return;
    spatialBuilt = false;
    groups.clear();
    groups.shrink_to_fit();
    freeGroups.clear();
    freeGroups.shrink_to_fit();
    groupByKey.clear();
    cells.clear();
    groupOf.clear();
    groupOf.shrink_to_fit();
    prevInGroup.clear();
    prevInGroup.shrink_to_fit();
    nextInGroup.clear();
    nextInGroup.shrink_to_fit();
    groupStamp.clear();
    groupStamp.shrink_to_fit();
    queryStamp = 0;
    }

  void ensureSpatialIndex() {
    if(spatialBuilt)
      return;
    spatialBuilt = true;
    boundsDeferred = false;
    minCellX = std::numeric_limits<int32_t>::max();
    maxCellX = std::numeric_limits<int32_t>::min();
    minCellZ = std::numeric_limits<int32_t>::max();
    maxCellZ = std::numeric_limits<int32_t>::min();
    cellMask = {};
    cellMaskFull = false;
    const size_t n = sim.s.place.size();
    groupOf.assign(n,residentdistrict_detail::NoGroup);
    prevInGroup.assign(n,Society::NoNpc);
    nextInGroup.assign(n,Society::NoNpc);
    for(uint32_t i=0; i<n; ++i)
      updateLocation(i);
    }

  void trimTemporaryBuffers() {
    choices.clear();
    if(choices.capacity()>residentdistrict_detail::BatchKeepLimit)
      choices.shrink_to_fit();
    if(sim.s.batch.size()==0 && sim.s.batch.menu.capacity()>residentdistrict_detail::BatchKeepLimit*Society::MenuSize) {
      const size_t stride = sim.s.batch.stride;
      sim.s.batch = Society::DecisionBatch{};
      sim.s.batch.stride = stride;
      }
    if(sim.s.batch.size()==0 && (!sim.sameSecCache.slotOf.empty() || !sim.sameSecCache.entries.empty() ||
                                 !sim.sameSecCache.scoreChunks.empty()))
      sim.sameSecCache.release();
    sim.places.trim();
    if(sim.s.events.empty() && sim.s.events.capacity()>64)
      sim.s.events.shrink_to_fit();
    }

  void ensureSlot(uint32_t slot) {
    if(slot<groupOf.size())
      return;
    groupOf.resize(size_t(slot)+1,residentdistrict_detail::NoGroup);
    prevInGroup.resize(size_t(slot)+1,Society::NoNpc);
    nextInGroup.resize(size_t(slot)+1,Society::NoNpc);
    }

  uint32_t clockResidents(uint32_t id) const {
    return id<tpl->clockCount() ? tpl->countOf(id) : 1u;
    }

  Society::Time nextEventTime() const {
    if(!sim.s.asked.empty())
      return sim.s.now;
    const Society::Time next = sim.s.queue.minTime();
    const auto& dates = sim.s.social.foodExpiry;
    return dates.empty() ? next : std::min(next,std::get<0>(*dates.begin()));
    }

  void advance(Society::Time now, bool trim = true) {
    if(now<sim.s.now)
      throw std::runtime_error("resident district cannot rewind without its checkpoint");
    if(nextEventTime()>now) {
      sim.s.now = now;
      return;
      }
    size_t rows = 0;
    do {
      rows = Society::advanceToMenuInPlace(sim,now);
      if(rows) {
        Society::teacher(sim,sim.s.batch,choices);
        Society::act(sim,choices);
        }
      const auto events = Society::drainEvents(sim);
      if(spatialBuilt || !boundsDeferred) {
        for(const auto& e:events)
          if(e.kind==Society::EventKind::TravelStarted || e.kind==Society::EventKind::Arrived || e.kind==Society::EventKind::Teleported) {
            if(spatialBuilt)
              updateLocation(e.npc);
            else
              noteBoundsForSlot(e.npc);
            }
        }
      } while(rows);
    if(trim)
      trimTemporaryBuffers();
    }

  void collectMassArrivals() {
    massArrivals.clear();
    const auto& s = sim.s;
    const size_t n = s.place.size();
    std::vector<Society::Time> times;
    times.reserve(n);
    for(uint32_t i=0; i<n; ++i) {
      if(isSlotInactive(i))
        continue;
      const Society::Time arr = Society::Time(s.arrive[i]);
      if(arr>s.now)
        times.push_back(arr);
      }
    if(times.size()<residentdistrict_detail::MassClocks)
      return;
    std::sort(times.begin(),times.end());
    size_t i = 0;
    while(i<times.size()) {
      size_t j = i+1;
      while(j<times.size() && times[j]==times[i])
        ++j;
      if(j-i>=residentdistrict_detail::MassClocks)
        massArrivals.push_back(times[i]);
      i = j;
      }
    }

  void eraseFromCell(uint64_t cellKey, uint32_t gid) {
    auto it = cells.find(cellKey);
    if(it==cells.end())
      return;
    auto& list = it->second;
    for(size_t i=0; i<list.size(); ++i) {
      if(list[i]==gid) {
        list[i] = list.back();
        list.pop_back();
        break;
        }
      }
    if(list.empty())
      cells.erase(it);
    }

  void updateLocation(uint32_t id) {
    if(!spatialBuilt) {
      if(!boundsDeferred)
        noteBoundsForSlot(id);
      return;
      }
    ensureSlot(id);
    const auto& data = *sim.world;
    const auto& s    = sim.s;
    const bool inactive = (s.state[id]==Society::NoState && s.stateEnd[id]==Society::NeverSimTime &&
                           !(s.flags[id]&Society::Moving)) ||
                          (id>=tpl->clockCount() && !Society::isGuestActive(sim,id));
    const Journey key{s.place[id],s.dest[id],Society::npcGuild(sim,id),s.depart[id],s.arrive[id]};
    const uint32_t oldGid = groupOf[id];
    if(oldGid!=residentdistrict_detail::NoGroup) {
      auto& oldGroup = groups[oldGid];
      if(!inactive && oldGroup.key==key)
        return;
      const uint32_t prev = prevInGroup[id];
      const uint32_t next = nextInGroup[id];
      if(prev!=Society::NoNpc)
        nextInGroup[prev] = next; else
        oldGroup.head = next;
      if(next!=Society::NoNpc)
        prevInGroup[next] = prev;
      prevInGroup[id] = Society::NoNpc;
      nextInGroup[id] = Society::NoNpc;
      groupOf[id]     = residentdistrict_detail::NoGroup;
      --oldGroup.clockCount;
      oldGroup.residents -= clockResidents(id);
      if(oldGroup.clockCount==0) {
        for(uint64_t cellKey:oldGroup.footprint)
          eraseFromCell(cellKey,oldGid);
        groupByKey.erase(oldGroup.key);
        oldGroup.footprint.clear();
        oldGroup.alive = false;
        freeGroups.push_back(oldGid);
        }
      }
    if(inactive)
      return;

    auto [it,inserted] = groupByKey.try_emplace(key,residentdistrict_detail::NoGroup);
    uint32_t gid = it->second;
    if(inserted) {
      if(!freeGroups.empty()) {
        gid = freeGroups.back();
        freeGroups.pop_back();
        } else {
        gid = uint32_t(groups.size());
        groups.emplace_back();
        }
      it->second = gid;
      auto& group = groups[gid];
      group.key        = key;
      group.head       = Society::NoNpc;
      group.clockCount = 0;
      group.residents  = 0;
      group.alive      = true;
      group.footprint.clear();

      const uint32_t fromPt = s.place[id];
      const auto& p = data.points.pos[fromPt];
      auto prev = ChunkId::fromPosition(p[0],p[2]);
      auto prevOcc = tpl->pointOccCells[fromPt];
      const auto addCell = [&](int32_t x, int32_t z) {
        const uint64_t ck = residentdistrict_detail::packCell(x,z);
        if(std::find(group.footprint.begin(),group.footprint.end(),ck)==group.footprint.end())
          group.footprint.push_back(ck);
        };
      addCell(prev.x,prev.z);
      markOccupancySpan(prevOcc.x,prevOcc.x,prevOcc.z,prevOcc.z);
      if(s.flags[id]&Society::Moving) {
        for(const auto point:sim.pathRoute(fromPt,s.dest[id])) {
          const auto& q = data.points.pos[point];
          const auto next = ChunkId::fromPosition(q[0],q[2]);
          for(int x=std::min(prev.x,next.x); x<=std::max(prev.x,next.x); ++x)
            for(int z=std::min(prev.z,next.z); z<=std::max(prev.z,next.z); ++z)
              addCell(x,z);
          prev = next;
          const auto nextOcc = tpl->pointOccCells[point];
          markOccupancySpan(std::min(prevOcc.x,nextOcc.x),std::max(prevOcc.x,nextOcc.x),
                            std::min(prevOcc.z,nextOcc.z),std::max(prevOcc.z,nextOcc.z));
          prevOcc = nextOcc;
          }
        }
      for(uint64_t ck:group.footprint)
        cells[ck].push_back(gid);
      }

    auto& group = groups[gid];
    const uint32_t oldHead = group.head;
    prevInGroup[id] = Society::NoNpc;
    nextInGroup[id] = oldHead;
    if(oldHead!=Society::NoNpc)
      prevInGroup[oldHead] = id;
    group.head  = id;
    groupOf[id] = gid;
    ++group.clockCount;
    group.residents += clockResidents(id);
    }

  size_t indexBytes() const {
    size_t bytes = groupOf.capacity()*sizeof(uint32_t)+prevInGroup.capacity()*sizeof(uint32_t)+
                   nextInGroup.capacity()*sizeof(uint32_t)+groupStamp.capacity()*sizeof(uint32_t)+
                   groups.capacity()*sizeof(Group)+freeGroups.capacity()*sizeof(uint32_t);
    for(const auto& g:groups)
      bytes += g.footprint.capacity()*sizeof(uint64_t);
    for(const auto& [k,v]:cells)
      bytes += sizeof(uint64_t)+v.capacity()*sizeof(uint32_t)+sizeof(void*)*2;
    bytes += groupByKey.size()*(sizeof(Journey)+sizeof(uint32_t)+sizeof(void*)*2);
    return bytes;
    }
  };

// The lists of one ResidentDistrict::tick, kept for their memory.
struct ResidentDistrict::TickScratch {
  struct Candidate { double dist2; uint32_t globalId; };
  struct HorizGroup {
    double                 horiz = 0;
    uint32_t               gid   = 0;
    Society::Paths::Sample point{};
    };
  // the groups of a region left for the fallback: [begin,end) of horizGroups
  struct DeferredRegion {
    size_t regionIdx = 0, begin = 0, end = 0;
    };

  std::vector<uint32_t>                      toReturn;
  std::vector<std::pair<uint32_t,uint32_t>>  fightPairs;
  std::vector<Candidate>                     cands, fallbackCands;
  std::vector<DeferredRegion>                deferredRegions;
  std::vector<uint32_t>                      groupList;
  std::vector<HorizGroup>                    horizGroups; // the deferred ones, then those of the region at hand
  };

struct ResidentDistrict::Region {
  struct PreparedBatch {
    std::shared_ptr<Timeline> first;
    Society::Time             secondDue = std::numeric_limits<Society::Time>::max();
    std::shared_ptr<Timeline> second;
    };

  size_t                                 templateIndex = 0;
  uint32_t                               regionIndex = 0;
  std::shared_ptr<const WorldTemplate>   tpl;
  std::string                            name;
  std::string                            prefix;
  uint64_t                               seed = 0;
  uint32_t                               idOffset = 0;
  std::shared_ptr<Timeline>              front;
  Society::Time                          due = std::numeric_limits<Society::Time>::max();
  std::future<PreparedBatch>             prepared;
  std::shared_ptr<Timeline>              readyNext;
  Society::Time                          readyNextDue = std::numeric_limits<Society::Time>::max();
  bool                                   inBgStep = false;
  bool                                   hasActiveBody = false;
  mutable bool                           inPrepCopy = false;
  mutable std::shared_future<void>       prepCopyReady;
  mutable uint32_t                       eventHeapHandle   = DueHeap::InvalidHandle;
  uint32_t                               publishHeapHandle = DueHeap::InvalidHandle;
  mutable uint32_t                       triggerHeapHandle = DueHeap::InvalidHandle;
  Society::Time                          cachedNextEvent = std::numeric_limits<Society::Time>::max();
  int32_t                                cachedMinX = 0, cachedMaxX = -1, cachedMinZ = 0, cachedMaxZ = -1;
  std::array<uint64_t,64>                cachedCellMask{};
  bool                                   cachedCellMaskFull = false;
  NearRegions*                           nearRegions = nullptr;

  bool isBusy() const { return inBgStep || inPrepCopy; }

  bool cachedMayOverlap(int32_t loX, int32_t hiX, int32_t loZ, int32_t hiZ) const noexcept {
    if(cachedMaxX<loX || cachedMinX>hiX || cachedMaxZ<loZ || cachedMinZ>hiZ)
      return false;
    return residentdistrict_detail::testCellMaskRect(cachedCellMask,cachedCellMaskFull,loX,hiX,loZ,hiZ);
    }

  // Main thread only. A worker calls cacheFront(), then the main thread nearRegions.noteAllMoved().
  void refreshCache() {
    if(cacheFront() && nearRegions!=nullptr)
      nearRegions->noteMoved(regionIndex);
    }

  // true: the occupancy is not what it was
  bool cacheFront() {
    const bool moved = cachedMinX!=front->minCellX || cachedMaxX!=front->maxCellX || cachedMinZ!=front->minCellZ ||
                       cachedMaxZ!=front->maxCellZ || cachedCellMaskFull!=front->cellMaskFull ||
                       cachedCellMask!=front->cellMask;
    cachedNextEvent    = front->nextEventTime();
    if(!moved)
      return false;
    cachedMinX         = front->minCellX;
    cachedMaxX         = front->maxCellX;
    cachedMinZ         = front->minCellZ;
    cachedMaxZ         = front->maxCellZ;
    cachedCellMask     = front->cellMask;
    cachedCellMaskFull = front->cellMaskFull;
    return true;
    }

  Society::Time publishWakeTime() const {
    Society::Time w = std::numeric_limits<Society::Time>::max();
    if(readyNext)
      w = std::min(w,readyNextDue);
    if(prepared.valid() && due!=std::numeric_limits<Society::Time>::max())
      w = std::min(w,due);
    return w;
    }

  Society::Time triggerWakeTime(size_t regionCount) const {
    if(isBusy() || regionCount<=1 || prepared.valid() || readyNext || due==std::numeric_limits<Society::Time>::max())
      return std::numeric_limits<Society::Time>::max();
    return due>residentdistrict_detail::PrepareLead ? due-residentdistrict_detail::PrepareLead : Society::Time(0);
    }

  size_t size()   const { return tpl->residentCount(); }
  size_t clocks() const { return tpl->clockCount(); }

  std::string fullKey(uint32_t localId) const {
    const auto base = tpl->baseKey(localId);
    if(prefix.empty())
      return std::string(base);
    std::string out;
    out.reserve(prefix.size()+base.size());
    out.append(prefix);
    out.append(base);
    return out;
    }

  static Society::Time nextMassDeadlineFor(const WorldTemplate& t,
                                           const std::vector<Society::Time>& arrivals,
                                           Society::Time now) {
    Society::Time d = std::numeric_limits<Society::Time>::max();
    if(!t.shifts.empty()) {
      const auto day = now%Society::DaySeconds;
      const auto next = std::upper_bound(t.shifts.begin(),t.shifts.end(),day);
      d = now-day+(next!=t.shifts.end() ? *next : Society::DaySeconds+t.shifts.front());
      }
    if(auto it = std::upper_bound(arrivals.begin(),arrivals.end(),now); it!=arrivals.end())
      d = std::min(d,*it);
    return d;
    }

  Society::Time nextMassDeadline(Society::Time now) const {
    return nextMassDeadlineFor(*tpl,front->massArrivals,now);
    }

  bool inMassPrepWindow(Society::Time now, size_t regionCount) const {
    return regionCount>1 && due!=std::numeric_limits<Society::Time>::max() &&
           due>now && due-now<=residentdistrict_detail::PrepareLead;
    }

  void discardPrepared() {
    if(inPrepCopy) {
      if(prepCopyReady.valid())
        prepCopyReady.wait();
      prepCopyReady = {};
      inPrepCopy = false;
      }
    if(prepared.valid()) {
      prepared.wait();
      prepared = {};
      }
    readyNext.reset();
    readyNextDue = std::numeric_limits<Society::Time>::max();
    }
  };

struct ResidentDistrict::BgWave {
  struct BgItem {
    Region*                   region = nullptr;
    std::shared_ptr<Timeline> tl;
    bool                      collectArrivals = false;
    };
  std::vector<std::future<void>>                  jobs;
  std::vector<BgItem>                             active;
  Society::Time                                   waveNow = 0;
  std::vector<Region*>                            copying;
  std::vector<std::future<Region::PreparedBatch>> retiredPreps;
  };

struct ResidentDistrict::CombatState {
  Society::Combat::Encounters        encounters;
  Society::Combat::Millis            clockMs = 0;
  uint32_t                           nextEncounterId = 1;
  std::set<uint32_t>                 activeIds;
  std::unordered_map<uint32_t,bool>  lethalByEnc;
  size_t                             totalResolved = 0;
  size_t                             totalEvents = 0;
  size_t                             totalLiveToFar = 0;
  size_t                             totalFarToLive = 0;
  uint64_t                           lastCombatNs = 0;
  uint64_t                           maxCombatNs = 0;

  explicit CombatState(Society::Combat::Millis nowMs) : encounters(nowMs), clockMs(nowMs) {}
  };

// Main-thread directed-pair memoization and reusable stamped Dijkstra scratch for shortestLinkPath().
struct ResidentDistrict::LinkPathCache {
  using HeapNode = std::pair<uint64_t,uint32_t>;

  static constexpr uint64_t EmptyKey                 = std::numeric_limits<uint64_t>::max();
  static constexpr size_t   InitialCapacity          = 64;
  static constexpr size_t   DefaultMaxCachedPairs    = 65536;
  static constexpr size_t   DefaultMaxStorageEntries = 262144;

  struct Slot {
    uint64_t key    = EmptyKey;
    uint32_t offset = 0;
    uint32_t len    = 0;
    };

  static uint64_t packPair(uint32_t fromRegion, uint32_t toRegion) noexcept {
    return (uint64_t(fromRegion) << 32) | uint64_t(toRegion);
    }

  static size_t hashPair(uint64_t key) noexcept {
    uint64_t z = key + 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return size_t(z ^ (z >> 31));
    }

  void clear() noexcept {
    if(entryCount>0u && !table.empty())
      std::fill(table.begin(),table.end(),Slot{});
    storage.clear();
    entryCount        = 0;
    cachedRegionCount = 0;
    cachedLinkCount   = 0;
    }

  void rehash(size_t newCapacity) {
    std::vector<Slot> next(newCapacity);
    const size_t mask = newCapacity - 1u;
    for(const auto& slot:table) {
      if(slot.key==EmptyKey)
        continue;
      size_t idx = hashPair(slot.key) & mask;
      while(next[idx].key!=EmptyKey)
        idx = (idx + 1u) & mask;
      next[idx] = slot;
      }
    table = std::move(next);
    }

  std::vector<Slot>     table;
  std::vector<uint32_t> storage;
  size_t                entryCount        = 0;
  size_t                cachedRegionCount = 0;
  size_t                cachedLinkCount   = 0;
  size_t                maxCachedPairs    = DefaultMaxCachedPairs;
  size_t                maxStorageEntries = DefaultMaxStorageEntries;
  uint64_t              hits              = 0;
  uint64_t              misses            = 0;

  // Reusable stamped Dijkstra scratch (exact std::greater heap tie-breaking parity).
  std::vector<uint64_t> dist;
  std::vector<uint32_t> distStamp;
  std::vector<uint32_t> prevNode;
  std::vector<uint32_t> prevLink;
  std::vector<HeapNode> heap;
  std::vector<uint32_t> tmpPath;
  uint32_t              stamp = 0;
  };
