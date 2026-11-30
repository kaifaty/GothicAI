#include "residentdistrict.h"

#include "game/serialize.h"
#include "game/gamerules.h"
#include "frameprofile.h"
#include "resources.h"
#include "world.h"
#include "worldchunkmanifest.h"
#include "objects/npc.h"

#include <miniz.h>
#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace {

constexpr size_t        MassClocks            = 128;
constexpr Society::Time PrepareLead           = 300; // game seconds (~20 real seconds) for multi-region pre-prepare
constexpr uint32_t      NoGroup               = 0xFFFFFFFFu;
constexpr uint32_t      CheckpointV4          = 4;
constexpr uint32_t      CheckpointV5          = 5;
constexpr size_t        BatchKeepLimit        = 64;
constexpr float         MaterializeRadius     = 6000.f;
constexpr float         DematerializeRadius   = 7500.f;
constexpr uint64_t      MinBodyLifetimeMs     = 1000;
constexpr size_t        MaxMaterializePerTick = 4;

using Clock = std::chrono::steady_clock;

uint64_t nsSince(Clock::time_point start) {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
  }

uint64_t packCell(int32_t x, int32_t z) {
  return (uint64_t(uint32_t(x))<<32) | uint32_t(z);
  }

std::string readDistrictFile(const std::filesystem::path& path) {
  std::ifstream file(path,std::ios::binary);
  if(!file)
    throw std::runtime_error("cannot open resident district input: "+path.string());
  return {std::istreambuf_iterator<char>(file),{}};
  }

std::filesystem::path decisionConfig() {
  const auto* path=std::getenv("OPENGOTHIC_SOCIETY_CONFIG");
  return path ? path : "";
  }

size_t envAutoBodyLimit() {
  const auto* val = std::getenv("OPENGOTHIC_SOCIETY_DISTRICT_BODIES");
  if(!val || !*val)
    return 0;
  char* end = nullptr;
  const unsigned long n = std::strtoul(val,&end,10);
  return (end!=val && *end=='\0') ? size_t(n) : 0;
  }

std::string compressBytes(std::string_view raw) {
  if(raw.empty())
    return {};
  mz_ulong bound = mz_compressBound(mz_ulong(raw.size()));
  std::string out(bound,'\0');
  mz_ulong actual = bound;
  const int rc = mz_compress2(reinterpret_cast<unsigned char*>(out.data()),&actual,
                              reinterpret_cast<const unsigned char*>(raw.data()),mz_ulong(raw.size()),
                              MZ_DEFAULT_LEVEL);
  if(rc!=MZ_OK)
    throw std::runtime_error("resident district deflate failed");
  out.resize(actual);
  out.shrink_to_fit();
  return out;
  }

std::string decompressBytes(std::string_view compressed, uint32_t rawSize) {
  if(rawSize==0)
    return {};
  std::string out(rawSize,'\0');
  mz_ulong actual = rawSize;
  const int rc = mz_uncompress(reinterpret_cast<unsigned char*>(out.data()),&actual,
                               reinterpret_cast<const unsigned char*>(compressed.data()),mz_ulong(compressed.size()));
  if(rc!=MZ_OK || actual!=rawSize)
    throw std::runtime_error("resident district inflate failed");
  return out;
  }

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

std::vector<Society::Time> computeShifts(const Society::World& data) {
  std::map<Society::Time,size_t> frequency;
  for(uint32_t i=0; i<data.npcs.size(); ++i) {
    std::set<Society::Time> times;
    if(data.npcs.timelineBegin[i+1]-data.npcs.timelineBegin[i]>1)
      for(auto k=data.npcs.timelineBegin[i]; k<data.npcs.timelineBegin[i+1]; ++k)
        times.insert(Society::Time(data.npcs.timelineMinute[k])*60);
    for(auto k=data.npcs.routineBegin[i]; k<data.npcs.routineBegin[i+1]; ++k)
      times.insert((Society::Time(data.routines.end[k])*60+Society::StartDelay)%Society::DaySeconds);
    for(auto t:times)
      ++frequency[t];
    }
  std::vector<Society::Time> shifts;
  for(const auto& [time,count]:frequency)
    if(count>=MassClocks)
      shifts.push_back(time);
  return shifts;
  }

size_t stateArrayBytes(const Society::State& s) {
  const auto bytes = [](const auto& v) { return v.capacity()*sizeof(typename std::decay_t<decltype(v)>::value_type); };
  return bytes(s.place)+bytes(s.dest)+bytes(s.depart)+bytes(s.arrive)+bytes(s.bodySeq)+
         bytes(s.entry)+bytes(s.stateEntry)+bytes(s.stateEnd)+bytes(s.state)+bytes(s.stateStart)+bytes(s.flags)+
         bytes(s.needLevel)+bytes(s.needZones)+bytes(s.needState)+bytes(s.needSince)+bytes(s.needSeq)+bytes(s.needAt)+
         bytes(s.mode)+bytes(s.want)+bytes(s.deferred)+bytes(s.actType)+bytes(s.actKind)+
         bytes(s.actPoint)+bytes(s.actObject)+bytes(s.actBegin)+bytes(s.actMin)+bytes(s.actEnd)+bytes(s.actFinish)+
         bytes(s.actSeq)+bytes(s.recheckSeq)+bytes(s.objectUse)+bytes(s.pointUse)+
         bytes(s.routineTarget)+bytes(s.routineKind)+bytes(s.routineWait)+bytes(s.forecastFor)+bytes(s.asked);
  }

size_t batchBufferBytes(const Society::DecisionBatch& b) {
  return b.npc.capacity()*sizeof(uint32_t)+b.cause.capacity()+b.count.capacity()+
         b.menu.capacity()*sizeof(Society::Option)+b.mask.capacity()+
         b.own.capacity()*sizeof(float)+b.options.capacity()*sizeof(float);
  }

void trimBatch(Society::DecisionBatch& b, std::vector<Society::Choice>& choices) {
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

// --- Immutable world template shared across regions using the same export ------------------------------------

struct ResidentDistrict::WorldTemplate {
  std::string                                     compressedSource;
  uint32_t                                        rawSourceBytes = 0;
  Society::DistrictResidents                      rows; // empty when routineShared == false
  Society::World                                  data;
  mutable std::unique_ptr<Society::SharedCaches>  caches;
  std::vector<Society::Time>                      shifts;
  std::unordered_map<std::string_view,uint32_t>   pointByName;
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

  static std::shared_ptr<const WorldTemplate> build(const World& owner, std::string_view rawJson,
                                                    const std::filesystem::path& configPath,
                                                    std::string_view configBytes) {
    auto tpl = std::make_shared<WorldTemplate>();
    tpl->rawSourceBytes   = uint32_t(rawJson.size());
    tpl->compressedSource = compressBytes(rawJson);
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
    if(tpl->data.version!=3 || tpl->data.dataFingerprint.empty() ||
       tpl->data.dataFingerprint!=Resources::selectedBaseFingerprint() ||
       !std::ranges::equal(tpl->data.worldName,owner.name(),
                           [](unsigned char a,unsigned char b) { return std::toupper(a)==std::toupper(b); }))
      throw std::runtime_error("resident district belongs to a different world or base");
    tpl->shifts = computeShifts(tpl->data);
    tpl->caches = std::make_unique<Society::SharedCaches>(tpl->data);
    tpl->pointByName.reserve(tpl->data.points.size());
    for(uint32_t i=0; i<tpl->data.points.size(); ++i)
      tpl->pointByName.emplace(tpl->data.points.name[i],i);
    return tpl;
    }
  };

// --- Bounded worker pool for asynchronous region preparation -------------------------------------------------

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
    auto submit(Fn&& fn) -> std::future<std::invoke_result_t<Fn>> {
      using R = std::invoke_result_t<Fn>;
      auto task = std::make_shared<std::packaged_task<R()>>(std::forward<Fn>(fn));
      auto fut  = task->get_future();
      {
        std::lock_guard lock(mutex);
        queue.emplace_back([task]() { (*task)(); });
      }
      cv.notify_one();
      return fut;
      }

  private:
    void run() {
      for(;;) {
        std::function<void()> job;
        {
          std::unique_lock lock(mutex);
          cv.wait(lock,[&]() { return shutdown || !queue.empty(); });
          if(shutdown && queue.empty())
            return;
          job = std::move(queue.front());
          queue.pop_front();
        }
        job();
        }
      }

    std::mutex                        mutex;
    std::condition_variable           cv;
    std::deque<std::function<void()>> queue;
    std::vector<std::thread>          workers;
    bool                              shutdown = false;
  };

// --- Flat spatial index + simulation timeline for one region -------------------------------------------------

struct ResidentDistrict::Timeline {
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
  Society::DecisionBatch                             batch;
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
  uint64_t                                           prepareNs = 0, batchNs = 0;

  Timeline(const WorldTemplate& t, Society::Sim state)
    : tpl(&t), sim(std::move(state)),
      groupOf(sim.world->npcs.size(),NoGroup),
      prevInGroup(sim.world->npcs.size(),Society::NoNpc),
      nextInGroup(sim.world->npcs.size(),Society::NoNpc) {
    for(uint32_t i=0; i<groupOf.size(); ++i)
      updateLocation(i);
    }

  Timeline(const Timeline&) = delete;

  Society::Time nextEventTime() const {
    if(!sim.s.asked.empty())
      return sim.s.now;
    if(sim.s.queue.empty())
      return std::numeric_limits<Society::Time>::max();
    return sim.s.queue.front().time;
    }

  void advance(Society::Time now) {
    if(now<sim.s.now)
      throw std::runtime_error("resident district cannot rewind without its checkpoint");
    if(sim.s.asked.empty() && (sim.s.queue.empty() || sim.s.queue.front().time>now)) {
      sim.s.now = now;
      return;
      }
    do {
      Society::advanceToMenu(sim,batch,now);
      if(batch.size()) {
        Society::teacher(sim,batch,choices);
        Society::act(sim,choices);
        }
      for(const auto& e:Society::drainEvents(sim))
        if(e.kind==Society::EventKind::TravelStarted || e.kind==Society::EventKind::Arrived || e.kind==Society::EventKind::Teleported)
          updateLocation(e.npc);
      } while(batch.size());
    trimBatch(batch,choices);
    if(sim.s.batch.size()==0 && sim.s.batch.menu.capacity()>BatchKeepLimit*Society::MenuSize) {
      const size_t stride = sim.s.batch.stride;
      sim.s.batch = Society::DecisionBatch{};
      sim.s.batch.stride = stride;
      }
    }

  void collectMassArrivals() {
    std::map<Society::Time,size_t> counts;
    for(const auto& group:groups) {
      if(!group.alive)
        continue;
      if(group.key.arrive>sim.s.now)
        counts[group.key.arrive] += group.clockCount;
      }
    massArrivals.clear();
    for(const auto& [time,count]:counts)
      if(count>=MassClocks)
        massArrivals.push_back(time);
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
    const auto& data = *sim.world;
    const auto& s    = sim.s;
    const Journey key{s.place[id],s.dest[id],data.npcs.guild[id],s.depart[id],s.arrive[id]};
    const uint32_t oldGid = groupOf[id];
    if(oldGid!=NoGroup) {
      auto& oldGroup = groups[oldGid];
      if(oldGroup.key==key)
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
      groupOf[id]     = NoGroup;
      --oldGroup.clockCount;
      oldGroup.residents -= tpl->countOf(id);
      if(oldGroup.clockCount==0) {
        for(uint64_t cellKey:oldGroup.footprint)
          eraseFromCell(cellKey,oldGid);
        groupByKey.erase(oldGroup.key);
        oldGroup.footprint.clear();
        oldGroup.alive = false;
        freeGroups.push_back(oldGid);
        }
      }

    auto [it,inserted] = groupByKey.try_emplace(key,NoGroup);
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

      const auto& p = data.points.pos[s.place[id]];
      auto prev = ChunkId::fromPosition(p[0],p[2]);
      const auto addCell = [&](int32_t x, int32_t z) {
        const uint64_t ck = packCell(x,z);
        if(std::find(group.footprint.begin(),group.footprint.end(),ck)==group.footprint.end()) {
          group.footprint.push_back(ck);
          minCellX = std::min(minCellX,x);
          maxCellX = std::max(maxCellX,x);
          minCellZ = std::min(minCellZ,z);
          maxCellZ = std::max(maxCellZ,z);
          }
        };
      addCell(prev.x,prev.z);
      if(s.flags[id]&Society::Moving) {
        for(const auto point:sim.pathRoute(s.place[id],s.dest[id])) {
          const auto& q = data.points.pos[point];
          const auto next = ChunkId::fromPosition(q[0],q[2]);
          for(int x=std::min(prev.x,next.x); x<=std::max(prev.x,next.x); ++x)
            for(int z=std::min(prev.z,next.z); z<=std::max(prev.z,next.z); ++z)
              addCell(x,z);
          prev = next;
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
    group.residents += tpl->countOf(id);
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

// --- One independent region inside ResidentDistrict ----------------------------------------------------------

struct ResidentDistrict::Region {
  struct PreparedBatch {
    std::unique_ptr<Timeline> first;
    Society::Time             secondDue = std::numeric_limits<Society::Time>::max();
    std::unique_ptr<Timeline> second;
    };

  size_t                                 templateIndex = 0;
  std::shared_ptr<const WorldTemplate>   tpl;
  std::string                            prefix;
  uint64_t                               seed = 0;
  uint32_t                               idOffset = 0;
  std::unique_ptr<Timeline>              front;
  Society::Time                          due = std::numeric_limits<Society::Time>::max();
  std::future<PreparedBatch>             prepared;
  std::unique_ptr<Timeline>              readyNext;
  Society::Time                          readyNextDue = std::numeric_limits<Society::Time>::max();
  bool                                   inBgStep = false;
  Society::Time                          cachedNextEvent = std::numeric_limits<Society::Time>::max();
  int32_t                                cachedMinX = 0, cachedMaxX = -1, cachedMinZ = 0, cachedMaxZ = -1;

  void refreshCache() {
    cachedNextEvent = front->nextEventTime();
    cachedMinX      = front->minCellX;
    cachedMaxX      = front->maxCellX;
    cachedMinZ      = front->minCellZ;
    cachedMaxZ      = front->maxCellZ;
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

  void discardPrepared() {
    if(prepared.valid()) {
      prepared.wait();
      prepared = {};
      }
    readyNext.reset();
    readyNextDue = std::numeric_limits<Society::Time>::max();
    }
  };

struct ResidentDistrict::BgWave {
  std::vector<std::future<void>> jobs;
  std::vector<Region*>           active;
  };

// --- Multi-region manifest or single-world parser ------------------------------------------------------------

namespace {

bool isRegionManifest(std::string_view json) {
  rapidjson::Document doc;
  doc.Parse(json.data(),json.size());
  if(doc.HasParseError() || !doc.IsObject())
    return false;
  auto it = doc.FindMember("format");
  return it!=doc.MemberEnd() && it->value.IsString() &&
         std::string_view(it->value.GetString(),it->value.GetStringLength())=="society-regions";
  }

}

ResidentDistrict::ResidentDistrict(const World& owner, std::string bytes, const std::filesystem::path& config,
                                   std::string_view checkpoint, const std::filesystem::path& sourceDir) {
  const std::string configBytes = config.empty() ? std::string{} : readDistrictFile(config);
  decisions     = !config.empty();
  autoMaxBodies = envAutoBodyLimit();

  std::vector<LoadedRegionSpec> specs;
  if(checkpoint.empty() && isRegionManifest(bytes)) {
    rapidjson::Document doc;
    doc.Parse(bytes.data(),bytes.size());
    if(!doc.HasMember("version") || !doc["version"].IsUint() || doc["version"].GetUint()!=1)
      throw std::runtime_error("society-regions: unsupported version");
    if(!doc.HasMember("regions") || !doc["regions"].IsArray() || doc["regions"].Empty())
      throw std::runtime_error("society-regions: regions array is required");
    std::unordered_map<std::string,size_t> templateByPath;
    for(const auto& item:doc["regions"].GetArray()) {
      if(!item.IsObject() || !item.HasMember("file") || !item["file"].IsString())
        throw std::runtime_error("society-regions: region entry needs a file path");
      std::filesystem::path filePath(item["file"].GetString(),item["file"].GetString()+item["file"].GetStringLength());
      if(filePath.is_relative() && !sourceDir.empty())
        filePath = (sourceDir/filePath).lexically_normal();
      const std::string canonical = filePath.string();
      auto [it,inserted] = templateByPath.try_emplace(canonical,templates.size());
      if(inserted) {
        const std::string raw = readDistrictFile(filePath);
        templates.push_back(WorldTemplate::build(owner,raw,config,configBytes));
        }
      const size_t tplIdx = it->second;
      const std::string basePrefix = item.HasMember("prefix") && item["prefix"].IsString()
        ? std::string(item["prefix"].GetString(),item["prefix"].GetStringLength()) : std::string{};
      const uint64_t baseSeed = item.HasMember("seed") && item["seed"].IsUint64() ? item["seed"].GetUint64() : 0;
      const uint32_t repeat = item.HasMember("repeat") && item["repeat"].IsUint() ? item["repeat"].GetUint() : 1u;
      if(repeat==0)
        throw std::runtime_error("society-regions: repeat must be >= 1");
      for(uint32_t k=0; k<repeat; ++k) {
        std::string pfx = basePrefix;
        if(repeat>1) {
          char buf[32];
          std::snprintf(buf,sizeof(buf),"%s%03u:",basePrefix.c_str(),k);
          pfx = buf;
          }
        specs.push_back({tplIdx,std::move(pfx),baseSeed+k,{}});
        }
      }
    } else {
    templates.push_back(WorldTemplate::build(owner,bytes,config,configBytes));
    specs.push_back({0,{},0,std::string(checkpoint)});
    }
  initRegions(std::move(specs),decisions);
  }

ResidentDistrict::ResidentDistrict(const World& /*owner*/,
                                   std::vector<std::shared_ptr<const WorldTemplate>> tpls,
                                   std::vector<LoadedRegionSpec> specs,
                                   bool decisionsEnabled)
  : templates(std::move(tpls)), decisions(decisionsEnabled), autoMaxBodies(envAutoBodyLimit()) {
  initRegions(std::move(specs),decisionsEnabled);
  }

void ResidentDistrict::initRegions(std::vector<LoadedRegionSpec> specs, bool decisionsEnabled) {
  if(templates.empty() || specs.empty())
    throw std::runtime_error("resident district needs at least one region");
  rate = templates.front()->data.clockRate;
  for(const auto& tpl:templates)
    if(tpl->data.clockRate!=rate)
      throw std::runtime_error("resident district templates have different clock rates");

  const size_t hw = std::max<size_t>(1,std::thread::hardware_concurrency()/2);
  const size_t poolThreads = std::min<size_t>(specs.size(),std::min<size_t>(hw,8));
  pool   = std::make_unique<PrepPool>(poolThreads);
  bgWave = std::make_unique<BgWave>();

  regions.reserve(specs.size());
  uint32_t offset = 0;
  for(auto& spec:specs) {
    auto r = std::make_unique<Region>();
    r->templateIndex = spec.templateIndex;
    r->tpl           = templates.at(spec.templateIndex);
    r->prefix        = std::move(spec.prefix);
    r->seed          = spec.seed;
    r->idOffset      = offset;
    if(size_t(offset)+r->size()>=Society::NoNpc)
      throw std::runtime_error("resident district exceeds 32-bit resident id space");
    offset += uint32_t(r->size());
    totalClocks += r->clocks();

    Society::SimConfig cfg;
    cfg.seed               = r->seed;
    cfg.decisions          = decisionsEnabled;
    cfg.movementEventsOnly = true;
    auto sim = Society::makeSim(r->tpl->data,cfg,r->tpl->caches.get());
    if(spec.checkpoint.empty())
      Society::drainEvents(sim); else
      Society::deserialize(sim,spec.checkpoint);
    r->front = std::make_unique<Timeline>(*r->tpl,std::move(sim));
    r->front->collectMassArrivals();
    r->due = r->nextMassDeadline(r->front->sim.s.now);
    r->refreshCache();
    regions.push_back(std::move(r));
    }
  totalResidents = offset;
  if(!regions.empty())
    lastAdvanceNow = regions.front()->front->sim.s.now;

  for(auto& r:regions) {
    const auto now = r->front->sim.s.now;
    const bool eager = regions.size()==1 || (r->due!=std::numeric_limits<Society::Time>::max() && r->due-now<=PrepareLead);
    if(eager && r->due!=std::numeric_limits<Society::Time>::max())
      scheduleRegion(*r,nullptr,now);
    }
  recomputeNextWake();
  }

ResidentDistrict::~ResidentDistrict() {
  stopping.store(true);
  syncBgWave();
  for(auto& r:regions)
    if(r && r->prepared.valid())
      r->prepared.wait();
  pool.reset();
  }

void ResidentDistrict::pollBgWave() {
  if(!bgWave || bgWave->jobs.empty())
    return;
  for(const auto& f:bgWave->jobs)
    if(f.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
      return;
  for(auto& f:bgWave->jobs)
    f.get();
  for(Region* rp:bgWave->active)
    rp->inBgStep = false;
  bgWave->jobs.clear();
  bgWave->active.clear();
  recomputeNextWake();
  }

void ResidentDistrict::syncBgWave() const {
  if(!bgWave || bgWave->jobs.empty())
    return;
  for(auto& f:bgWave->jobs)
    f.get();
  for(Region* rp:bgWave->active)
    rp->inBgStep = false;
  bgWave->jobs.clear();
  bgWave->active.clear();
  }

bool ResidentDistrict::regionHasBody(const Region& r) const {
  if(bodies.empty())
    return false;
  const uint32_t begin = r.idOffset, end = r.idOffset+uint32_t(r.size());
  for(const auto& [bid,_]:bodies)
    if(bid>=begin && bid<end)
      return true;
  return false;
  }

void ResidentDistrict::scheduleRegion(Region& r, std::unique_ptr<Timeline> spare, Society::Time now) {
  r.due = r.nextMassDeadline(now);
  if(r.due==std::numeric_limits<Society::Time>::max())
    return;
  const Society::Time target = r.due;
  auto tpl = r.tpl;
  const auto runPrep = [this,target,tpl](std::unique_ptr<Timeline> bank) -> Region::PreparedBatch {
    Region::PreparedBatch out;
    const auto start = Clock::now();
    while(bank->sim.s.now<target-1 && !stopping.load())
      bank->advance(std::min(target-1,bank->sim.s.now+600));
    if(!stopping.load()) {
      const auto started = Clock::now();
      bank->advance(target);
      bank->batchNs = nsSince(started);
      bank->collectMassArrivals();
      bank->prepareNs = nsSince(start);
      }
    out.first = std::move(bank);
    // Chain a close follow-up deadline (e.g. StartDelay 20s after routine boundary) in the same
    // PrepareLead window so publishing the first deadline does not leave only 1.4s for the second.
    constexpr Society::Time ChainWindow = 120;
    const Society::Time follow = Region::nextMassDeadlineFor(*tpl,out.first->massArrivals,target);
    if(!stopping.load() && follow!=std::numeric_limits<Society::Time>::max() && follow-target<=ChainWindow) {
      const auto start2 = Clock::now();
      auto bank2 = std::make_unique<Timeline>(*tpl,out.first->sim);
      while(bank2->sim.s.now<follow-1 && !stopping.load())
        bank2->advance(std::min(follow-1,bank2->sim.s.now+600));
      if(!stopping.load()) {
        const auto started2 = Clock::now();
        bank2->advance(follow);
        bank2->batchNs = nsSince(started2);
        bank2->collectMassArrivals();
        bank2->prepareNs = nsSince(start2);
        out.secondDue = follow;
        out.second = std::move(bank2);
        }
      }
    return out;
    };
  if(spare) {
    r.prepared = pool->submit([runPrep,bank=std::move(spare)]() mutable {
      return runPrep(std::move(bank));
      });
    return;
    }
  Society::Sim simCopy = r.front->sim;
  r.prepared = pool->submit([runPrep,tpl=std::move(tpl),simCopy=std::move(simCopy)]() mutable {
    return runPrep(std::make_unique<Timeline>(*tpl,std::move(simCopy)));
    });
  }

void ResidentDistrict::recomputeNextWake() {
  Society::Time wake = std::numeric_limits<Society::Time>::max();
  for(const auto& r:regions) {
    if(!r->inBgStep)
      wake = std::min(wake,r->cachedNextEvent);
    if(r->readyNext)
      wake = std::min(wake,r->readyNextDue);
    if(r->due!=std::numeric_limits<Society::Time>::max()) {
      wake = std::min(wake,r->due);
      if(regions.size()>1 && !r->prepared.valid() && !r->readyNext && r->due>PrepareLead)
        wake = std::min(wake,r->due-PrepareLead);
      }
    }
  nextWake = wake;
  }

std::pair<ResidentDistrict::Region*, uint32_t> ResidentDistrict::locate(uint32_t globalId) const {
  if(globalId>=totalResidents)
    throw std::out_of_range("resident id out of range");
  if(regions.size()==1)
    return {regions[0].get(),globalId};
  auto it = std::upper_bound(regions.begin(),regions.end(),globalId,
                             [](uint32_t id, const std::unique_ptr<Region>& r) { return id<r->idOffset; });
  --it;
  return {it->get(),globalId-(*it)->idOffset};
  }

bool ResidentDistrict::isDeadResident(uint32_t globalId) const {
  if(auto it = overrides.find(globalId); it!=overrides.end())
    return it->second.dead;
  return false;
  }

Npc* ResidentDistrict::body(uint32_t id) const {
  if(auto it = bodies.find(id); it!=bodies.end())
    return it->second.npc;
  return nullptr;
  }

void ResidentDistrict::forget(const Npc& npc) {
  auto it = bodyByNpc.find(&npc);
  if(it==bodyByNpc.end())
    return;
  const uint32_t id = it->second;
  bodyByNpc.erase(it);
  bodies.erase(id);
  }

void ResidentDistrict::registerBody(uint32_t globalId, Npc* npc, uint64_t tickMs, bool pinned) {
  if(npc!=nullptr) {
    bodies[globalId] = {globalId,npc,tickMs,pinned};
    bodyByNpc[npc]   = globalId;
    }
  if(globalId==selected)
    selectedTransferred = true;
  }

void ResidentDistrict::advance(Society::Time now) {
  pollBgWave();
  if(now<nextWake)
    return;
  const bool profile = FrameProfile::enabled();
  const auto start   = profile ? Clock::now() : Clock::time_point{};

  // Parallel fast-forward on large clock jumps (e.g. sleeping in bed or `set time`).
  if(regions.size()>1 && lastAdvanceNow>0 && now>lastAdvanceNow+600) {
    syncBgWave();
    std::vector<std::future<void>> jobs;
    jobs.reserve(regions.size());
    for(auto& r:regions) {
      if(now<=r->front->sim.s.now)
        continue;
      r->discardPrepared();
      Region* rp = r.get();
      jobs.push_back(pool->submit([rp,now]() {
        rp->front->advance(now);
        rp->front->collectMassArrivals();
        rp->due = rp->nextMassDeadline(now);
        rp->refreshCache();
        }));
      }
    for(auto& f:jobs)
      f.get();
    lastAdvanceNow = now;
    recomputeNextWake();
    return;
    }

  Publication stats;
  stats.at = now;
  bool anyWork = false;
  bool anyPrepared = false;
  bool allReady = true;
  bool pendingPrep = false;
  size_t prepStarts = 0;
  constexpr size_t MaxPrepStartsPerTick = 4;
  std::vector<std::unique_ptr<Timeline>> retired;
  std::vector<Region*> bgBatch;

  for(auto& r:regions) {
    const bool publishReady = r->readyNext && now>=r->readyNextDue;
    const bool publishFuture = !publishReady && r->prepared.valid() && now>=r->due;
    const bool publish = publishReady || publishFuture;
    const bool dueEvent = !r->inBgStep && now>=r->cachedNextEvent;
    const bool needTriggerPrep = regions.size()>1 && !r->prepared.valid() && !r->readyNext &&
                                 r->due!=std::numeric_limits<Society::Time>::max() &&
                                 now+PrepareLead>=r->due && now<r->due;
    if(!publish && !dueEvent && !needTriggerPrep)
      continue;

    if(publish && r->inBgStep)
      syncBgWave();

    const uint64_t before = r->inBgStep ? 0 : r->front->sim.s.processed;
    if(publishReady) {
      anyWork = true;
      anyPrepared = true;
      auto next = std::move(r->readyNext);
      r->readyNextDue = std::numeric_limits<Society::Time>::max();
      r->front.swap(next);
      r->refreshCache();
      stats.prepareNs = std::max(stats.prepareNs,r->front->prepareNs);
      stats.batchNs   = std::max(stats.batchNs,r->front->batchNs);
      const auto nextDue = r->nextMassDeadline(now);
      if(regions.size()==1 && nextDue!=std::numeric_limits<Society::Time>::max()) {
        scheduleRegion(*r,std::move(next),now);
        } else {
        r->due = nextDue;
        if(next)
          retired.push_back(std::move(next));
        if(r->due!=std::numeric_limits<Society::Time>::max() && r->due-now<=PrepareLead) {
          if(prepStarts<MaxPrepStartsPerTick) {
            scheduleRegion(*r,nullptr,now);
            ++prepStarts;
            } else {
            pendingPrep = true;
            }
          }
        }
      } else if(publishFuture) {
      anyWork = true;
      anyPrepared = true;
      const bool ready = r->prepared.wait_for(std::chrono::seconds(0))==std::future_status::ready;
      allReady = allReady && ready;
      const auto waitStart = (profile && !ready) ? Clock::now() : Clock::time_point{};
      auto batch = r->prepared.get();
      if(profile && !ready)
        stats.waitNs += nsSince(waitStart);
      auto next = std::move(batch.first);
      r->front.swap(next);
      r->refreshCache();
      stats.prepareNs = std::max(stats.prepareNs,r->front->prepareNs);
      stats.batchNs   = std::max(stats.batchNs,r->front->batchNs);
      if(batch.second) {
        if(now>=batch.secondDue) {
          if(next)
            retired.push_back(std::move(next));
          next = std::move(batch.second);
          r->front.swap(next);
          r->refreshCache();
          stats.prepareNs = std::max(stats.prepareNs,r->front->prepareNs);
          stats.batchNs   = std::max(stats.batchNs,r->front->batchNs);
          r->due = r->nextMassDeadline(now);
          if(next)
            retired.push_back(std::move(next));
          } else {
          r->readyNext    = std::move(batch.second);
          r->readyNextDue = batch.secondDue;
          r->due          = batch.secondDue;
          if(next)
            retired.push_back(std::move(next));
          }
        } else {
        const auto nextDue = r->nextMassDeadline(now);
        if(regions.size()==1 && nextDue!=std::numeric_limits<Society::Time>::max()) {
          scheduleRegion(*r,std::move(next),now);
          } else {
          r->due = nextDue;
          if(next)
            retired.push_back(std::move(next));
          if(r->due!=std::numeric_limits<Society::Time>::max() && r->due-now<=PrepareLead) {
            if(prepStarts<MaxPrepStartsPerTick) {
              scheduleRegion(*r,nullptr,now);
              ++prepStarts;
              } else {
              pendingPrep = true;
              }
            }
          }
        }
      }
    bool queuedBg = false;
    if(publish) {
      anyWork = true;
      r->front->advance(now);
      stats.events += r->front->sim.s.processed-before;
      if(r->due<=now && !r->prepared.valid() && !r->readyNext) {
        r->front->collectMassArrivals();
        r->due = r->nextMassDeadline(now);
        }
      r->refreshCache();
      } else if(dueEvent) {
      if(regions.size()>1 && !regionHasBody(*r)) {
        bgBatch.push_back(r.get());
        queuedBg = true;
        } else {
        anyWork = true;
        r->front->advance(now);
        stats.events += r->front->sim.s.processed-before;
        if(r->due<=now && !r->prepared.valid() && !r->readyNext) {
          r->front->collectMassArrivals();
          r->due = r->nextMassDeadline(now);
          }
        r->refreshCache();
        }
      }
    if(regions.size()>1 && !r->prepared.valid() && !r->readyNext &&
       r->due!=std::numeric_limits<Society::Time>::max() &&
       now+PrepareLead>=r->due && now<r->due) {
      if(r->inBgStep || queuedBg) {
        pendingPrep = true;
        } else if(prepStarts<MaxPrepStartsPerTick) {
        r->front->advance(now);
        r->refreshCache();
        scheduleRegion(*r,nullptr,now);
        ++prepStarts;
        } else {
        pendingPrep = true;
        }
      }
    }

  if(!bgBatch.empty()) {
    if(bgWave->jobs.empty()) {
      const size_t chunks = std::min<size_t>(bgBatch.size(),8);
      const size_t perChunk = (bgBatch.size()+chunks-1)/chunks;
      bgWave->active.clear();
      bgWave->active.reserve(bgBatch.size());
      for(Region* rp:bgBatch) {
        rp->inBgStep = true;
        bgWave->active.push_back(rp);
        }
      for(size_t c=0; c<bgBatch.size(); c+=perChunk) {
        const size_t end = std::min(bgBatch.size(),c+perChunk);
        std::vector<Region*> slice(bgBatch.begin()+ptrdiff_t(c),bgBatch.begin()+ptrdiff_t(end));
        bgWave->jobs.push_back(pool->submit([slice=std::move(slice),now]() {
          for(Region* rp:slice) {
            rp->front->advance(now);
            if(rp->due<=now && !rp->prepared.valid() && !rp->readyNext) {
              rp->front->collectMassArrivals();
              rp->due = rp->nextMassDeadline(now);
              }
            rp->refreshCache();
            }
          }));
        }
      } else {
      pendingPrep = true;
      }
    }

  if(!retired.empty())
    pool->submit([old=std::move(retired)]() {});

  lastAdvanceNow = now;
  recomputeNextWake();
  if(pendingPrep)
    nextWake = std::min(nextWake,now);
  if(profile && (anyWork || prepStarts>0)) {
    const uint64_t elapsed = nsSince(start);
    last.maxAdvanceNs = std::max(last.maxAdvanceNs,elapsed);
    last.totalWaitNs += stats.waitNs;
    if(anyPrepared && !allReady)
      ++last.missedDeadlines;
    if(anyPrepared || (anyWork && !last.prepared)) {
      stats.prepared        = anyPrepared;
      stats.ready           = anyPrepared && allReady;
      stats.elapsedNs       = elapsed;
      stats.maxAdvanceNs    = last.maxAdvanceNs;
      stats.totalWaitNs     = last.totalWaitNs;
      stats.missedDeadlines = last.missedDeadlines;
      last = stats;
      }
    }
  }

ResidentDistrict::Interest ResidentDistrict::nearby(const World& owner, const std::array<float,3>& center, float radius) {
  const auto nowMs = owner.time().toInt();
  const Society::Time nowSec = nowMs/1000;
  advance(nowSec);
  syncBgWave();
  const auto lo = ChunkId::fromPosition(center[0]-radius,center[2]-radius);
  const auto hi = ChunkId::fromPosition(center[0]+radius,center[2]+radius);

  Interest result;
  double best = double(radius)*radius;
  for(const auto& [id,b]:bodies) {
    if(!b.npc || b.npc->isDead())
      continue;
    const auto delta = b.npc->position()-Tempest::Vec3(center[0],center[1],center[2]);
    if(const auto d = delta.quadLength(); d<=best) {
      ++result.residents;
      if(d<best || (d==best && id<result.nearest)) {
        result.nearest = id;
        best = d;
        }
      }
    }

  std::vector<uint32_t> candidates;
  for(auto& r:regions) {
    auto& tl = *r->front;
    if(tl.maxCellX<lo.x || tl.minCellX>hi.x || tl.maxCellZ<lo.z || tl.minCellZ>hi.z)
      continue;
    if(tl.sim.s.now<nowSec)
      tl.sim.s.now = nowSec;
    if(tl.groupStamp.size()<tl.groups.size())
      tl.groupStamp.resize(tl.groups.size(),0);
    if(++tl.queryStamp==0) {
      std::fill(tl.groupStamp.begin(),tl.groupStamp.end(),0u);
      tl.queryStamp = 1;
      }
    const uint32_t stamp = tl.queryStamp;
    candidates.clear();
    for(int x=lo.x; x<=hi.x; ++x)
      for(int z=lo.z; z<=hi.z; ++z)
        if(auto it = tl.cells.find(packCell(x,z)); it!=tl.cells.end())
          for(uint32_t gid:it->second)
            if(tl.groupStamp[gid]!=stamp) {
              tl.groupStamp[gid] = stamp;
              candidates.push_back(gid);
              }
    result.testedGroups += candidates.size();
    const auto& data = r->tpl->data;

    for(uint32_t gid:candidates) {
      const auto& group = tl.groups[gid];
      // Count residents of this group currently represented by live bodies or dead overrides.
      size_t excluded = 0;
      if(!bodies.empty() || !overrides.empty()) {
        for(const auto& [bid,_]:bodies)
          if(bid>=r->idOffset && bid<r->idOffset+r->size() &&
             tl.groupOf[r->tpl->clockOf(bid-r->idOffset)]==gid)
            ++excluded;
        for(const auto& [oid,ov]:overrides)
          if(ov.dead && !bodies.contains(oid) &&
             oid>=r->idOffset && oid<r->idOffset+r->size() &&
             tl.groupOf[r->tpl->clockOf(oid-r->idOffset)]==gid)
            ++excluded;
        }
      if(group.residents<=excluded)
        continue;
      const uint32_t sampleClock = group.head;
      const auto point = Society::location(tl.sim,sampleClock,uint16_t(nowMs%1000));
      const double x = double(point.at[0])-center[0], z = double(point.at[2])-center[2];
      const double horizontal = x*x+z*z;
      if(horizontal>double(radius)*radius)
        continue;
      const double y = double(support(owner,data,point,data.npcs.guild[sampleClock]))-center[1];
      const double d = horizontal+y*y;
      if(d>double(radius)*radius)
        continue;
      result.residents += group.residents-excluded;

      uint32_t nearestLocal = Society::NoNpc;
      for(uint32_t c=group.head; c!=Society::NoNpc; c=tl.nextInGroup[c]) {
        const uint32_t firstLocal = r->tpl->firstOf(c);
        const uint32_t firstGlobal = r->idOffset+firstLocal;
        if(!bodies.contains(firstGlobal) && !isDeadResident(firstGlobal)) {
          nearestLocal = std::min(nearestLocal,firstLocal);
          } else if(r->tpl->countOf(c)>1) {
          const auto& rc = r->tpl->rows.clock;
          for(uint32_t loc=firstLocal+1; loc<rc.size(); ++loc) {
            if(rc[loc]!=c)
              continue;
            const uint32_t g = r->idOffset+loc;
            if(!bodies.contains(g) && !isDeadResident(g)) {
              nearestLocal = std::min(nearestLocal,loc);
              break;
              }
            }
          }
        }
      if(nearestLocal!=Society::NoNpc) {
        const uint32_t nearestGlobal = r->idOffset+nearestLocal;
        if(d<best || (d==best && nearestGlobal<result.nearest)) {
          result.nearest = nearestGlobal;
          best = d;
          }
        }
      }
    }
  return result;
  }

void ResidentDistrict::selectWalker(uint32_t id) {
  syncBgWave();
  auto [r,localId] = locate(id);
  if(r->front->sim.config.decisions || !r->tpl->data.npcs.person[r->tpl->clockOf(localId)])
    throw std::invalid_argument("encounter needs a human resident on a plain routine");
  if(selected!=Society::NoNpc && selected!=id)
    throw std::logic_error("district already has a selected walker");
  selected = id;
  }

void ResidentDistrict::setAutoBodyLimit(size_t maxBodies) {
  autoMaxBodies = maxBodies;
  }

bool ResidentDistrict::materializeResident(World& owner, uint32_t globalId, bool pinned) {
  using Tempest::Vec3;
  if(bodies.contains(globalId) || isDeadResident(globalId))
    return false;
  auto [r,localId] = locate(globalId);
  if(r->inBgStep)
    syncBgWave();
  auto& tl = *r->front;
  const auto ms = owner.time().toInt();
  const Society::Time nowSec = ms/1000;
  if(tl.sim.s.now<nowSec)
    tl.sim.s.now = nowSec;
  auto& sim = tl.sim;
  const auto& data = r->tpl->data;
  const auto i = r->tpl->clockOf(localId);
  if(!data.npcs.person[i])
    return false;

  const bool moving = (sim.s.flags[i]&Society::Moving)!=0;
  if(pinned && !moving)
    return false;

  const auto hero = owner.player()->position();
  const auto sample = Society::location(sim,i,uint16_t(ms%1000));
  if(std::hypot(sample.at[0]-hero.x,sample.at[2]-hero.z)>MaterializeRadius)
    return false;
  const auto guild = data.npcs.guild[i];
  const Vec3 at(sample.at[0],support(owner,data,sample,guild),sample.at[2]);
  if((at-hero).quadLength()>MaterializeRadius*MaterializeRadius)
    return false;

  const WayPoint* from = owner.findPoint(data.points.name[sample.from],false);
  const WayPoint* to   = owner.findPoint(data.points.name[sample.to],false);
  if(!from || !to)
    return false;

  Vec3 dir(1.f,0.f,0.f);
  float edgeLen = 0.f;
  if(moving) {
    const auto delta = to->groundPos-from->groundPos;
    edgeLen = std::hypot(delta.x,delta.z);
    if(edgeLen<1.f)
      return false;
    dir = Vec3(delta.x/edgeLen,0.f,delta.z/edgeLen);
    } else {
    const auto d = from->direction();
    const float dl = std::hypot(d.x,d.z);
    if(dl>1e-3f)
      dir = Vec3(d.x/dl,0.f,d.z/dl);
    }
  const Vec3 side(-dir.z,0.f,dir.x);

  const auto instance = owner.rules().findSymbolIndex(data.npcs.id[i]);
  const auto* model   = owner.findNpcByInstance(instance);
  if(!model || !model->visualSkeleton()) {
    if(pinned)
      throw std::runtime_error("walking resident needs its native template skeleton");
    return false;
    }

  struct Occupant { Vec3 at; float radius, height; };
  std::vector<Occupant> occupied;
  owner.detectNpc(at,600.f,[&](Npc& other) {
    if(const auto* box = other.bBoxCol()) {
      float rad = std::max({std::abs(box[0].x),std::abs(box[1].x),std::abs(box[0].z),std::abs(box[1].z)});
      occupied.push_back({other.position(),rad,box[1].y-box[0].y});
      }
    });

  const auto spot = [&]() -> std::optional<Vec3> {
    auto capsule = owner.physic()->addGhostObj(model->visualSkeleton());
    capsule.setRotation(std::atan2(dir.z,dir.x)*180.f/std::numbers::pi_v<float>);
    const float radius = capsule.radiusXZ();
    const float width  = 2.f*radius+15.f;
    const auto& values = owner.rules().guildVal();
    const float step   = float(values.step_height[guild]>0 ? values.step_height[guild] : 50);
    const float slope  = std::cos(float(values.slide_angle[guild])*std::numbers::pi_v<float>/180.f);

    std::vector<Vec3> offsets;
    if(moving) {
      offsets = {Vec3(),dir*(-width),side*width,side*(-width),dir*width};
      } else {
      offsets = {Vec3(),dir*width,dir*(-width),side*width,side*(-width),(dir+side)*width,(dir-side)*width};
      }

    for(const auto& offset:offsets) {
      auto p = at+offset;
      if(moving) {
        const float along = Vec3::dotProduct(p-from->groundPos,dir);
        if(along<0 || along>edgeLen)
          continue;
        p.y = owner.groundProfile(from->groundPos,to->groundPos,guild).heightAt(p);
        }
      const Vec3 up(0,step,0);
      if(offset!=Vec3() && owner.physic()->rayStatic(at+up,p+up).hasCol)
        continue;
      const auto floor = owner.physic()->landRay(p+up,2.f*step);
      if(!floor.hasCol || floor.n.y<=0 || floor.n.y<slope)
        continue;
      if(std::ranges::any_of(occupied,[&](const Occupant& other) {
        const auto d = floor.v-other.at;
        return d.y<other.height && -d.y<model->bBoxCol()[1].y-model->bBoxCol()[0].y &&
               std::hypot(d.x,d.z)<radius+other.radius+5.f;
        }))
        continue;
      capsule.setPosition(floor.v);
      if(!capsule.hasCollision())
        return floor.v;
      }
    return {};
    }();
  if(!spot)
    return false;

  auto* npc = owner.addNpc(instance,*spot);
  npc->setDirection(dir);
  if(npc->navigationCapsule().x<=0 || npc->hasCollision()) {
    if(pinned)
      throw std::runtime_error("resident body differs from its placement capsule");
    owner.removeNpc(*npc);
    return false;
    }

  if(auto ov = overrides.find(globalId); ov!=overrides.end() && ov->second.hp>=0) {
    const int32_t delta = ov->second.hp-npc->attribute(ATR_HITPOINTS);
    if(delta!=0)
      npc->changeAttribute(ATR_HITPOINTS,delta,false);
    }

  if(sim.s.state[i]!=Society::NoState) {
    Society::SimTime endSec = sim.s.stateEnd[i];
    if(sim.config.decisions && Society::Mode(sim.s.mode[i])==Society::Mode::Chosen && sim.s.actEnd[i]!=Society::NeverSimTime)
      endSec = sim.s.actEnd[i];
    auto end = gtime();
    end.addMilis(uint64_t(std::max<Society::SimTime>(0,endSec))*1000);
    const auto stateFn = owner.rules().findFunction(data.stateNames.at(sim.s.state[i]));
    const auto& targetWp = moving ? data.points.name[sim.s.dest[i]] : data.points.name[sim.s.place[i]];
    if(!npc->startState(stateFn,targetWp,end,false)) {
      if(pinned)
        throw std::runtime_error("cannot start resident routine at handoff");
      }
    }
  if(moving) {
    npc->setWalkMode(WalkBit::WM_Walk);
    npc->aiPush(AiQueue::aiGoToPoint(*to));
    }
  npc->updateTransform();
  registerBody(globalId,npc,owner.tickCount(),pinned);
  ++totalMaterialized;
  return true;
  }

void ResidentDistrict::dematerializeResident(World& owner, uint32_t globalId) {
  auto it = bodies.find(globalId);
  if(it==bodies.end())
    return;
  Npc* npc = it->second.npc;
  bodies.erase(it);
  if(npc)
    bodyByNpc.erase(npc);
  if(!npc)
    return;

  auto [r,localId] = locate(globalId);
  const bool dead = npc->isDead();
  const int32_t hp = npc->attribute(ATR_HITPOINTS);
  const int32_t maxHp = npc->attribute(ATR_HITPOINTSMAX);
  if(dead || hp<maxHp)
    overrides[globalId] = {hp,dead};

  const uint32_t clock = r->tpl->clockOf(localId);
  const Society::Time nowSec = owner.time().toInt()/1000;
  if(r->tpl->countOf(clock)==1) {
    if(r->inBgStep)
      syncBgWave();
    r->discardPrepared();
    auto& tl = *r->front;
    if(tl.sim.s.now<nowSec)
      tl.advance(nowSec);
    uint32_t pointId = tl.sim.s.place[clock];
    if(const auto* wp = owner.findWayPoint(npc->position())) {
      if(const uint32_t found = r->tpl->findPointId(wp->name); found!=Society::NoPoint)
        pointId = found;
      }
    Society::syncActor(tl.sim,clock,{pointId,dead});
    tl.advance(nowSec);
    tl.updateLocation(clock);
    tl.collectMassArrivals();
    r->due = r->nextMassDeadline(nowSec);
    r->refreshCache();
    if(regions.size()==1 || (r->due!=std::numeric_limits<Society::Time>::max() && r->due-nowSec<=PrepareLead))
      scheduleRegion(*r,nullptr,nowSec);
    recomputeNextWake();
    }

  ++totalDematerialized;
  owner.removeNpc(*npc);
  }

void ResidentDistrict::tick(World& owner) {
  const auto ms = owner.time().toInt();
  const Society::Time nowSec = ms/1000;
  advance(nowSec);
  if(!owner.player())
    return;

  // 1. Explicit single-walker pilot (`society meet <id>`).
  if(selected!=Society::NoNpc && !selectedTransferred && !bodies.contains(selected)) {
    auto [r,localId] = locate(selected);
    if(r->inBgStep)
      syncBgWave();
    auto& tl = *r->front;
    const auto i = r->tpl->clockOf(localId);
    if(tl.sim.s.flags[i]&Society::Moving) {
      const auto hero = owner.player()->position();
      const auto lo = ChunkId::fromPosition(hero.x-MaterializeRadius,hero.z-MaterializeRadius);
      const auto hi = ChunkId::fromPosition(hero.x+MaterializeRadius,hero.z+MaterializeRadius);
      const auto& footprint = tl.groups[tl.groupOf[i]].footprint;
      bool close = false;
      for(uint64_t ck:footprint) {
        const int32_t cx = int32_t(ck>>32), cz = int32_t(uint32_t(ck));
        if(cx>=lo.x && cx<=hi.x && cz>=lo.z && cz<=hi.z) {
          close = true;
          break;
          }
        }
      if(close)
        materializeResident(owner,selected,true);
      }
    }

  // 2. Dematerialize automatic bodies that moved beyond DematerializeRadius and out of camera/shadow view.
  if(!bodies.empty()) {
    const auto hero = owner.player()->position();
    const uint64_t tickNow = owner.tickCount();
    std::vector<uint32_t> toReturn;
    for(const auto& [id,b]:bodies) {
      if(b.pinned)
        continue;
      if(!b.npc) {
        toReturn.push_back(id);
        continue;
        }
      if(tickNow<b.spawnedAtTick+MinBodyLifetimeMs)
        continue;
      const auto dist2 = (b.npc->position()-hero).quadLength();
      if(dist2<=DematerializeRadius*DematerializeRadius)
        continue;
      if(!b.npc->isDead() && (b.npc->isDown() || b.npc->target()!=nullptr || b.npc->isTalk()))
        continue;
      const auto blocker = owner.societyVisibilityBlocker(*b.npc);
      if(!blocker.empty() && blocker!="no_camera")
        continue;
      toReturn.push_back(id);
      }
    for(uint32_t id:toReturn)
      dematerializeResident(owner,id);
    }

  // 3. Automatic materialization of nearby logical residents within MaterializeRadius up to autoMaxBodies.
  if(autoMaxBodies>0 && bodies.size()<autoMaxBodies) {
    const auto hero = owner.player()->position();
    const auto lo = ChunkId::fromPosition(hero.x-MaterializeRadius,hero.z-MaterializeRadius);
    const auto hi = ChunkId::fromPosition(hero.x+MaterializeRadius,hero.z+MaterializeRadius);
    struct Candidate { double dist2; uint32_t globalId; };
    std::vector<Candidate> cands;
    std::vector<uint32_t> groupList;
    for(auto& r:regions) {
      if(r->cachedMaxX<lo.x || r->cachedMinX>hi.x || r->cachedMaxZ<lo.z || r->cachedMinZ>hi.z)
        continue;
      if(r->inBgStep)
        syncBgWave();
      auto& tl = *r->front;
      if(tl.maxCellX<lo.x || tl.minCellX>hi.x || tl.maxCellZ<lo.z || tl.minCellZ>hi.z)
        continue;
      if(tl.sim.s.now<nowSec)
        tl.sim.s.now = nowSec;
      if(tl.groupStamp.size()<tl.groups.size())
        tl.groupStamp.resize(tl.groups.size(),0);
      if(++tl.queryStamp==0) {
        std::fill(tl.groupStamp.begin(),tl.groupStamp.end(),0u);
        tl.queryStamp = 1;
        }
      const uint32_t stamp = tl.queryStamp;
      groupList.clear();
      for(int x=lo.x; x<=hi.x; ++x)
        for(int z=lo.z; z<=hi.z; ++z)
          if(auto it = tl.cells.find(packCell(x,z)); it!=tl.cells.end())
            for(uint32_t gid:it->second)
              if(tl.groupStamp[gid]!=stamp) {
                tl.groupStamp[gid] = stamp;
                groupList.push_back(gid);
                }
      const auto& data = r->tpl->data;
      for(uint32_t gid:groupList) {
        const auto& group = tl.groups[gid];
        const uint32_t sampleClock = group.head;
        if(!data.npcs.person[sampleClock])
          continue;
        const auto point = Society::location(tl.sim,sampleClock,uint16_t(ms%1000));
        const double dx = double(point.at[0])-hero.x, dz = double(point.at[2])-hero.z;
        const double horiz = dx*dx+dz*dz;
        if(horiz>double(MaterializeRadius)*MaterializeRadius)
          continue;
        const double dy = double(support(owner,data,point,data.npcs.guild[sampleClock]))-hero.y;
        const double d2 = horiz+dy*dy;
        if(d2>double(MaterializeRadius)*MaterializeRadius)
          continue;
        for(uint32_t c=group.head; c!=Society::NoNpc; c=tl.nextInGroup[c]) {
          if(!data.npcs.person[c])
            continue;
          const uint32_t firstLocal = r->tpl->firstOf(c);
          const uint32_t firstGlobal = r->idOffset+firstLocal;
          if(!bodies.contains(firstGlobal) && !isDeadResident(firstGlobal))
            cands.push_back({d2,firstGlobal});
          if(r->tpl->countOf(c)>1 && cands.size()<autoMaxBodies*2) {
            const auto& rc = r->tpl->rows.clock;
            for(uint32_t loc=firstLocal+1; loc<rc.size() && cands.size()<autoMaxBodies*2; ++loc) {
              if(rc[loc]!=c)
                continue;
              const uint32_t g = r->idOffset+loc;
              if(!bodies.contains(g) && !isDeadResident(g))
                cands.push_back({d2,g});
              }
            }
          }
        }
      if(cands.size()>=autoMaxBodies*8)
        break;
      }
    std::sort(cands.begin(),cands.end(),[](const Candidate& a, const Candidate& b) {
      return a.dist2!=b.dist2 ? a.dist2<b.dist2 : a.globalId<b.globalId;
      });
    size_t spawned = 0;
    for(const auto& c:cands) {
      if(bodies.size()>=autoMaxBodies || spawned>=MaxMaterializePerTick)
        break;
      if(materializeResident(owner,c.globalId,false))
        ++spawned;
      }
    }
  }

float ResidentDistrict::support(const World& owner, const Society::World& data,
                                const Society::Paths::Sample& point, uint32_t guild) const {
  const auto* a = owner.findPoint(data.points.name[point.from],false);
  const auto* b = owner.findPoint(data.points.name[point.to],false);
  if(!a || !b)
    throw std::runtime_error("resident edge missing in active world");
  return a==b ? a->groundPos.y : owner.groundProfile(a->groundPos,b->groundPos,guild)
                                    .heightAt({point.at[0],point.at[1],point.at[2]});
  }

ResidentDistrict::Resident ResidentDistrict::resident(const World& owner, uint32_t id) {
  auto [r,localId] = locate(id);
  if(auto it = bodies.find(id); it!=bodies.end()) {
    Npc* actor = it->second.npc;
    if(!actor)
      throw std::out_of_range("district resident has left the world");
    const auto p     = actor->position();
    const auto goal  = actor->navigationGoal();
    const auto* wp   = actor->currentWayPoint();
    const auto state = actor->currentState();
    return {r->fullKey(localId),state.isValid() ? owner.rules().symbolName(state.ptr) : std::string_view{},
            wp ? std::string_view(wp->name) : std::string_view{},goal.name,{},{},0,0,0,0,
            Society::NoObject,false,{p.x,p.y,p.z},{p.x,p.y,p.z}};
    }
  if(id==selected && selectedTransferred)
    throw std::out_of_range("district resident has left the world");

  const auto nowMs = owner.time().toInt();
  const Society::Time nowSec = nowMs/1000;
  advance(nowSec);
  if(r->inBgStep)
    syncBgWave();
  auto& tl = *r->front;
  if(tl.sim.s.now<nowSec)
    tl.sim.s.now = nowSec;
  auto& sim = tl.sim;
  const auto& s    = sim.s;
  const auto& data = r->tpl->data;
  const auto i     = r->tpl->clockOf(localId);
  const auto from  = s.place[i];
  const bool moving = (s.flags[i]&Society::Moving)!=0;
  const auto point = Society::location(sim,i,uint16_t(nowMs%1000));
  auto feet = point.at;
  feet[1] = support(owner,data,point,data.npcs.guild[i]);
  const std::string_view stName = isDeadResident(id)
    ? std::string_view("DEAD")
    : (s.state[i]==Society::NoState ? std::string_view{} : std::string_view(data.stateNames[s.state[i]]));
  return {r->fullKey(localId),stName,
          data.points.name[from],moving ? std::string_view(data.points.name[s.dest[i]]) : std::string_view{},
          data.points.name[point.from],data.points.name[point.to],s.stateStart[i],s.stateEnd[i],s.depart[i],s.arrive[i],
          sim.config.decisions ? s.routineTarget[i] : Society::NoObject, sim.config.decisions && s.routineWait[i],
          point.at,feet};
  }

ResidentDistrict::MemoryStats ResidentDistrict::memoryStats() const {
  syncBgWave();
  MemoryStats m;
  m.regions   = regions.size();
  m.templates = templates.size();
  m.residents = totalResidents;
  m.clocks    = totalClocks;
  for(const auto& tpl:templates)
    m.compressedSourceBytes += tpl->compressedSource.capacity();
  for(const auto& r:regions) {
    const auto& tl = *r->front;
    ++m.liveTimelines;
    m.stateBytes += stateArrayBytes(tl.sim.s);
    m.queueBytes += tl.sim.s.queue.capacity()*sizeof(Society::Pending)+tl.sim.s.events.capacity()*sizeof(Society::Event);
    m.indexBytes += tl.indexBytes();
    m.batchBytes += batchBufferBytes(tl.batch)+batchBufferBytes(tl.sim.s.batch)+tl.choices.capacity()*sizeof(Society::Choice);
    }
  return m;
  }

void ResidentDistrict::save(Serialize& out, const World& owner) {
  const Society::Time nowSec = owner.time().toInt()/1000;
  advance(nowSec);
  syncBgWave();
  for(auto& r:regions)
    if(r->front->sim.s.now<nowSec)
      r->front->sim.s.now = nowSec;
  out.setEntry("worlds/",owner.name(),"/resident-district");
  out.write(CheckpointV5,decisions,uint32_t(templates.size()));
  for(const auto& tpl:templates)
    out.write(tpl->rawSourceBytes,tpl->compressedSource);
  out.write(uint32_t(regions.size()));
  for(const auto& r:regions)
    out.write(uint32_t(r->templateIndex),r->prefix,r->seed,Society::serialize(r->front->sim));
  out.write(uint32_t(autoMaxBodies),selected,selectedTransferred,uint32_t(bodies.size()));
  for(const auto& [id,b]:bodies)
    out.write(id,b.pinned,owner.npcId(b.npc));
  out.write(uint32_t(overrides.size()));
  for(const auto& [id,ov]:overrides)
    out.write(id,ov.hp,ov.dead);
  }

std::unique_ptr<ResidentDistrict> ResidentDistrict::load(Serialize& in, World& owner) {
  if(!in.setEntry("worlds/",owner.name(),"/resident-district"))
    return {};
  uint32_t version = 0;
  in.read(version);
  if(version<1 || version>CheckpointV5)
    throw std::runtime_error("unsupported resident district checkpoint");

  if(version<CheckpointV4) {
    std::string source, checkpoint;
    bool decides = false;
    if(version>=2)
      in.read(decides);
    in.read(source,checkpoint);
    if(checkpoint.empty())
      throw std::runtime_error("missing resident district checkpoint");
    const auto config = decides ? decisionConfig() : std::filesystem::path{};
    if(decides && config.empty())
      throw std::runtime_error("resident district checkpoint requires its Society config");
    auto district = std::make_unique<ResidentDistrict>(owner,std::move(source),config,checkpoint);
    if(version==3) {
      uint32_t id = 0, slot = 0;
      bool claimed = false;
      in.read(id,claimed,slot);
      if(id!=Society::NoNpc)
        district->selectWalker(id);
      if(claimed) {
        auto* npc = owner.npcById(slot);
        auto [r,localId] = district->locate(id);
        if(id==Society::NoNpc || (slot!=Society::NoNpc && (!npc ||
           owner.rules().symbolName(npc->instanceSymbol())!=r->tpl->data.npcs.id[r->tpl->clockOf(localId)])))
          throw std::runtime_error("invalid resident body in checkpoint");
        district->registerBody(id,npc,owner.tickCount(),true);
        }
      }
    return district;
    }

  bool decides = false;
  uint32_t tplCount = 0;
  in.read(decides,tplCount);
  if(tplCount==0)
    throw std::runtime_error("empty resident district checkpoint");
  const auto config = decides ? decisionConfig() : std::filesystem::path{};
  if(decides && config.empty())
    throw std::runtime_error("resident district checkpoint requires its Society config");
  const std::string configBytes = config.empty() ? std::string{} : readDistrictFile(config);

  std::vector<std::shared_ptr<const WorldTemplate>> tpls;
  tpls.reserve(tplCount);
  for(uint32_t t=0; t<tplCount; ++t) {
    uint32_t rawBytes = 0;
    std::string compressed;
    in.read(rawBytes,compressed);
    const std::string raw = decompressBytes(compressed,rawBytes);
    tpls.push_back(WorldTemplate::build(owner,raw,config,configBytes));
    }

  uint32_t regCount = 0;
  in.read(regCount);
  if(regCount==0)
    throw std::runtime_error("resident district checkpoint has no regions");
  std::vector<LoadedRegionSpec> specs;
  specs.reserve(regCount);
  for(uint32_t r=0; r<regCount; ++r) {
    uint32_t tplIdx = 0;
    std::string prefix, ckpt;
    uint64_t seed = 0;
    in.read(tplIdx,prefix,seed,ckpt);
    if(tplIdx>=tpls.size() || ckpt.empty())
      throw std::runtime_error("invalid region in resident district checkpoint");
    specs.push_back({tplIdx,std::move(prefix),seed,std::move(ckpt)});
    }

  std::unique_ptr<ResidentDistrict> district(new ResidentDistrict(owner,std::move(tpls),std::move(specs),decides));
  if(version==CheckpointV4) {
    uint32_t id = 0, slot = 0;
    bool claimed = false;
    in.read(id,claimed,slot);
    if(id!=Society::NoNpc)
      district->selectWalker(id);
    if(claimed) {
      auto* npc = owner.npcById(slot);
      auto [r,localId] = district->locate(id);
      if(id==Society::NoNpc || (slot!=Society::NoNpc && (!npc ||
         owner.rules().symbolName(npc->instanceSymbol())!=r->tpl->data.npcs.id[r->tpl->clockOf(localId)])))
        throw std::runtime_error("invalid resident body in checkpoint");
      district->registerBody(id,npc,owner.tickCount(),true);
      }
    return district;
    }

  uint32_t maxBodies = 0, sel = Society::NoNpc, bodyCount = 0;
  bool selTransferred = false;
  in.read(maxBodies,sel,selTransferred,bodyCount);
  if(maxBodies>0 && district->autoMaxBodies==0)
    district->autoMaxBodies = maxBodies;
  if(sel!=Society::NoNpc)
    district->selectWalker(sel);
  district->selectedTransferred = selTransferred;
  for(uint32_t k=0; k<bodyCount; ++k) {
    uint32_t id = 0, slot = 0;
    bool pinned = false;
    in.read(id,pinned,slot);
    auto* npc = owner.npcById(slot);
    auto [r,localId] = district->locate(id);
    if(slot!=Society::NoNpc && (!npc ||
       owner.rules().symbolName(npc->instanceSymbol())!=r->tpl->data.npcs.id[r->tpl->clockOf(localId)]))
      throw std::runtime_error("invalid resident body in v5 checkpoint");
    district->registerBody(id,npc,owner.tickCount(),pinned);
    }
  uint32_t ovCount = 0;
  in.read(ovCount);
  for(uint32_t k=0; k<ovCount; ++k) {
    uint32_t id = 0;
    int32_t hp = -1;
    bool dead = false;
    in.read(id,hp,dead);
    district->overrides[id] = {hp,dead};
    }
  return district;
  }

void World::addResidentDistrict(const std::filesystem::path& path, double clockRate) {
  if(residents)
    throw std::logic_error("resident district already installed");
  auto next = std::make_unique<ResidentDistrict>(*this,readDistrictFile(path),decisionConfig(),std::string_view{},path.parent_path());
  if(next->clockRate()!=clockRate)
    throw std::runtime_error("resident district clock rate mismatch");
  next->advance(time().toInt()/1000);
  residents = std::move(next);
  }
