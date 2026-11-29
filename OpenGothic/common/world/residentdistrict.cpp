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

constexpr size_t        MassClocks      = 128;
constexpr Society::Time PrepareLead     = 300; // game seconds (~20 real seconds) for multi-region pre-prepare
constexpr uint32_t      NoGroup         = 0xFFFFFFFFu;
constexpr uint32_t      CheckpointV4    = 4;
constexpr size_t        BatchKeepLimit  = 64;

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
  // Eligible seconds come from the authored schedules, never from bench coordinates or IDs.
  // Small unaligned events still run synchronously. Count clocks (not identical residents).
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
  std::string                compressedSource;
  uint32_t                   rawSourceBytes = 0;
  Society::DistrictResidents rows; // empty when routineShared == false (clock == resident == id, count == 1)
  Society::World             data;
  mutable std::unique_ptr<Society::SharedCaches> caches;
  std::vector<Society::Time> shifts;
  bool                       routineShared = false;

  size_t residentCount() const { return routineShared ? rows.key.size() : data.npcs.size(); }
  size_t clockCount()    const { return data.npcs.size(); }
  uint32_t clockOf(uint32_t localId) const { return routineShared ? rows.clock.at(localId) : localId; }
  uint32_t firstOf(uint32_t clockId) const { return routineShared ? rows.first[clockId] : clockId; }
  uint32_t countOf(uint32_t clockId) const { return routineShared ? rows.count[clockId] : 1u; }
  std::string_view baseKey(uint32_t localId) const { return routineShared ? rows.key.at(localId) : data.npcs.key.at(localId); }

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

  const WorldTemplate*                         tpl = nullptr;
  Society::Sim                                 sim;
  Society::DecisionBatch                       batch;
  std::vector<Society::Choice>                 choices;
  std::vector<Group>                           groups;
  std::vector<uint32_t>                        freeGroups;
  std::unordered_map<Journey,uint32_t,JourneyHash> groupByKey;
  std::unordered_map<uint64_t,std::vector<uint32_t>> cells;
  std::vector<uint32_t>                        groupOf;
  std::vector<uint32_t>                        prevInGroup;
  std::vector<uint32_t>                        nextInGroup;
  std::vector<uint32_t>                        groupStamp;
  uint32_t                                     queryStamp = 0;
  std::vector<Society::Time>                   massArrivals;
  int32_t                                      minCellX = std::numeric_limits<int32_t>::max();
  int32_t                                      maxCellX = std::numeric_limits<int32_t>::min();
  int32_t                                      minCellZ = std::numeric_limits<int32_t>::max();
  int32_t                                      maxCellZ = std::numeric_limits<int32_t>::min();
  uint64_t                                     prepareNs = 0, batchNs = 0;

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

      // Cover every intermediate segment conservatively, including cell crossings.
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
    group.head = id;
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
  size_t                               templateIndex = 0;
  std::shared_ptr<const WorldTemplate> tpl;
  std::string                          prefix;
  uint64_t                             seed = 0;
  uint32_t                             idOffset = 0;
  std::unique_ptr<Timeline>            front;
  Society::Time                        due = std::numeric_limits<Society::Time>::max();
  std::future<std::unique_ptr<Timeline>> prepared;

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

  Society::Time nextMassDeadline(Society::Time now) const {
    Society::Time d = std::numeric_limits<Society::Time>::max();
    if(!tpl->shifts.empty()) {
      const auto day = now%Society::DaySeconds;
      const auto next = std::upper_bound(tpl->shifts.begin(),tpl->shifts.end(),day);
      d = now-day+(next!=tpl->shifts.end() ? *next : Society::DaySeconds+tpl->shifts.front());
      }
    const auto& arrivals = front->massArrivals;
    if(auto it = std::upper_bound(arrivals.begin(),arrivals.end(),now); it!=arrivals.end())
      d = std::min(d,*it);
    return d;
    }
  };

// --- Multi-region manifest or single-world parser ------------------------------------------------------------

namespace {

bool isRegionManifest(std::string_view json) {
  rapidjson::Document doc;
  doc.Parse(json.data(),json.size());
  if(doc.HasParseError() || !doc.IsObject())
    return false;
  auto it = doc.FindMember("format");
  return it!=doc.MemberEnd() && it->value.IsString() && std::string_view(it->value.GetString(),it->value.GetStringLength())=="society-regions";
  }

}

ResidentDistrict::ResidentDistrict(const World& owner, std::string bytes, const std::filesystem::path& config,
                                   std::string_view checkpoint, const std::filesystem::path& sourceDir) {
  const std::string configBytes = config.empty() ? std::string{} : readDistrictFile(config);
  decisions = !config.empty();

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
  : templates(std::move(tpls)), decisions(decisionsEnabled) {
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
  pool = std::make_unique<PrepPool>(poolThreads);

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
    regions.push_back(std::move(r));
    }
  totalResidents = offset;

  // Single-region mode prepares the next shift immediately (matching the farm benchmark behavior).
  // Multi-region mode only allocates a spare timeline when a region enters its PrepareLead window.
  for(auto& r:regions) {
    const auto now = r->front->sim.s.now;
    const bool eager = regions.size()==1 || (r->due!=std::numeric_limits<Society::Time>::max() && r->due-now<=PrepareLead);
    if(eager && r->due!=std::numeric_limits<Society::Time>::max())
      scheduleRegion(*r,std::make_unique<Timeline>(*r->tpl,r->front->sim),now);
    }
  recomputeNextWake();
  }

ResidentDistrict::~ResidentDistrict() {
  stopping.store(true);
  for(auto& r:regions)
    if(r && r->prepared.valid())
      r->prepared.wait();
  pool.reset();
  }

void ResidentDistrict::scheduleRegion(Region& r, std::unique_ptr<Timeline> spare, Society::Time now) {
  r.due = r.nextMassDeadline(now);
  if(r.due==std::numeric_limits<Society::Time>::max())
    return;
  if(!spare)
    spare = std::make_unique<Timeline>(*r.tpl,r.front->sim);
  const Society::Time target = r.due;
  r.prepared = pool->submit([this,target,bank=std::move(spare)]() mutable {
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
    return std::move(bank);
    });
  }

void ResidentDistrict::recomputeNextWake() {
  Society::Time wake = std::numeric_limits<Society::Time>::max();
  for(const auto& r:regions) {
    wake = std::min(wake,r->front->nextEventTime());
    if(r->due!=std::numeric_limits<Society::Time>::max()) {
      wake = std::min(wake,r->due);
      if(regions.size()>1 && !r->prepared.valid() && r->due>PrepareLead)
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

void ResidentDistrict::advance(Society::Time now) {
  if(now<nextWake)
    return;
  const bool profile = FrameProfile::enabled();
  const auto start   = profile ? Clock::now() : Clock::time_point{};
  Publication stats;
  stats.at = now;
  bool anyWork = false;
  bool anyPrepared = false;
  bool allReady = true;

  for(auto& r:regions) {
    const bool publish = r->prepared.valid() && now>=r->due;
    const bool dueEvent = now>=r->front->nextEventTime();
    const bool needTriggerPrep = regions.size()>1 && !r->prepared.valid() &&
                                 r->due!=std::numeric_limits<Society::Time>::max() &&
                                 now+PrepareLead>=r->due && now<r->due;
    if(!publish && !dueEvent && !needTriggerPrep)
      continue;

    const auto before = r->front->sim.s.processed;
    if(publish) {
      anyWork = true;
      anyPrepared = true;
      const bool ready = r->prepared.wait_for(std::chrono::seconds(0))==std::future_status::ready;
      allReady = allReady && ready;
      const auto waitStart = (profile && !ready) ? Clock::now() : Clock::time_point{};
      auto next = r->prepared.get();
      if(profile && !ready)
        stats.waitNs += nsSince(waitStart);
      r->front.swap(next);
      stats.prepareNs = std::max(stats.prepareNs,r->front->prepareNs);
      stats.batchNs   = std::max(stats.batchNs,r->front->batchNs);

      // Single-region reuses `next` immediately; multi-region releases spare unless the next peak is within PrepareLead.
      const auto nextDue = r->nextMassDeadline(now);
      if(regions.size()==1 && nextDue!=std::numeric_limits<Society::Time>::max()) {
        scheduleRegion(*r,std::move(next),now);
        } else {
        r->due = nextDue;
        next.reset();
        if(r->due!=std::numeric_limits<Society::Time>::max() && r->due-now<=PrepareLead)
          scheduleRegion(*r,nullptr,now);
        }
      }
    if(dueEvent || publish) {
      anyWork = true;
      r->front->advance(now);
      stats.events += r->front->sim.s.processed-before;
      if(r->due<=now && !r->prepared.valid()) {
        r->front->collectMassArrivals();
        r->due = r->nextMassDeadline(now);
        }
      }
    if(regions.size()>1 && !r->prepared.valid() &&
       r->due!=std::numeric_limits<Society::Time>::max() &&
       now+PrepareLead>=r->due && now<r->due) {
      r->front->advance(now);
      scheduleRegion(*r,nullptr,now);
      }
    }

  recomputeNextWake();
  if(profile && anyWork) {
    stats.prepared  = anyPrepared;
    stats.ready     = anyPrepared && allReady;
    stats.elapsedNs = nsSince(start);
    last = stats;
    }
  }

ResidentDistrict::Interest ResidentDistrict::nearby(const World& owner, const std::array<float,3>& center, float radius) {
  const auto nowMs = owner.time().toInt();
  const Society::Time nowSec = nowMs/1000;
  advance(nowSec);
  const auto lo = ChunkId::fromPosition(center[0]-radius,center[2]-radius);
  const auto hi = ChunkId::fromPosition(center[0]+radius,center[2]+radius);

  Interest result;
  double best = double(radius)*radius;
  if(actor) {
    const auto delta = actor->position()-Tempest::Vec3(center[0],center[1],center[2]);
    if(const auto d = delta.quadLength(); d<=best) {
      result.residents = 1;
      result.nearest   = selected;
      best = d;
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

    const bool regionHasBody = transferred && selected>=r->idOffset && selected<r->idOffset+r->size();
    const uint32_t bodyLocalId = regionHasBody ? selected-r->idOffset : Society::NoNpc;
    const uint32_t bodyGroup = regionHasBody ? tl.groupOf[r->tpl->clockOf(bodyLocalId)] : NoGroup;
    const auto& data = r->tpl->data;

    for(uint32_t gid:candidates) {
      const auto& group = tl.groups[gid];
      const bool ownsBody = regionHasBody && gid==bodyGroup;
      if(group.residents==size_t(ownsBody))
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
      result.residents += group.residents-size_t(ownsBody);
      uint32_t nearestLocal = Society::NoNpc;
      for(uint32_t c=group.head; c!=Society::NoNpc; c=tl.nextInGroup[c]) {
        uint32_t firstRes = r->tpl->firstOf(c);
        if(ownsBody && firstRes==bodyLocalId) {
          if(r->tpl->countOf(c)>1)
            firstRes = nextInClock-r->idOffset; else
            continue;
          }
        nearestLocal = std::min(nearestLocal,firstRes);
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
  auto [r,localId] = locate(id);
  if(r->front->sim.config.decisions || !r->tpl->data.npcs.person[r->tpl->clockOf(localId)])
    throw std::invalid_argument("encounter needs a human resident on a plain routine");
  if(selected!=Society::NoNpc && selected!=id)
    throw std::logic_error("district already has a selected walker");
  selected = id;
  }

void ResidentDistrict::transfer(Npc* npc) {
  auto [r,localId] = locate(selected);
  const auto clock = r->tpl->clockOf(localId);
  if(r->tpl->countOf(clock)>1 && r->tpl->firstOf(clock)==localId) {
    const auto& rc = r->tpl->rows.clock;
    const auto nextLocal = uint32_t(std::find(rc.begin()+localId+1,rc.end(),clock)-rc.begin());
    nextInClock = r->idOffset+nextLocal;
    }
  actor = npc;
  transferred = true;
  }

void ResidentDistrict::tick(World& owner) {
  using Tempest::Vec3;
  const auto ms = owner.time().toInt();
  const Society::Time nowSec = ms/1000;
  advance(nowSec);
  if(selected==Society::NoNpc || transferred || !owner.player())
    return;
  auto [r,localId] = locate(selected);
  auto& tl = *r->front;
  if(tl.sim.s.now<nowSec)
    tl.sim.s.now = nowSec;
  auto& sim = tl.sim;
  const auto& data = r->tpl->data;
  const auto i = r->tpl->clockOf(localId);
  if(!(sim.s.flags[i]&Society::Moving))
    return;
  const auto hero = owner.player()->position();
  constexpr float range = 6000.f;
  const auto lo = ChunkId::fromPosition(hero.x-range,hero.z-range);
  const auto hi = ChunkId::fromPosition(hero.x+range,hero.z+range);
  const auto& footprint = tl.groups[tl.groupOf[i]].footprint;
  bool close = false;
  for(uint64_t ck:footprint) {
    const int32_t cx = int32_t(ck>>32), cz = int32_t(uint32_t(ck));
    if(cx>=lo.x && cx<=hi.x && cz>=lo.z && cz<=hi.z) {
      close = true;
      break;
      }
    }
  if(!close)
    return;
  const auto sample = Society::location(sim,i,uint16_t(ms%1000));
  if(std::hypot(sample.at[0]-hero.x,sample.at[2]-hero.z)>range)
    return;
  const auto guild = data.npcs.guild[i];
  const Vec3 at(sample.at[0],support(owner,data,sample,guild),sample.at[2]);
  if((at-hero).quadLength()>range*range)
    return;
  const auto* from = owner.findPoint(data.points.name[sample.from],false);
  const auto* to   = owner.findPoint(data.points.name[sample.to],false);
  const auto delta = to->groundPos-from->groundPos;
  const float len  = std::hypot(delta.x,delta.z);
  if(len<1.f)
    return;
  const Vec3 dir(delta.x/len,0,delta.z/len), side(-dir.z,0,dir.x);
  const auto instance = owner.rules().findSymbolIndex(data.npcs.id[i]);
  const auto* model   = owner.findNpcByInstance(instance);
  if(!model || !model->visualSkeleton())
    throw std::runtime_error("walking resident needs its native template skeleton");
  struct Occupant { Vec3 at; float radius,height; };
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
    for(const auto offset:{Vec3(),dir*(-width),side*width,side*(-width),dir*width}) {
      auto p = at+offset;
      const float along = Vec3::dotProduct(p-from->groundPos,dir);
      if(along<0 || along>len)
        continue;
      p.y = owner.groundProfile(from->groundPos,to->groundPos,guild).heightAt(p);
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
    return;
  auto* npc = owner.addNpc(instance,*spot);
  npc->setDirection(dir);
  if(npc->navigationCapsule().x<=0 || npc->hasCollision())
    throw std::runtime_error("resident body differs from its placement capsule");
  auto end = gtime();
  end.addMilis(uint64_t(sim.s.stateEnd[i])*1000);
  const auto state = owner.rules().findFunction(data.stateNames.at(sim.s.state[i]));
  if(!npc->startState(state,data.points.name[sim.s.dest[i]],end,false))
    throw std::runtime_error("cannot start resident routine at handoff");
  npc->setWalkMode(WalkBit::WM_Walk);
  npc->aiPush(AiQueue::aiGoToPoint(*to));
  npc->updateTransform();
  transfer(npc);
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
  if(id==selected && transferred) {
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
  const auto nowMs = owner.time().toInt();
  const Society::Time nowSec = nowMs/1000;
  advance(nowSec);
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
  return {r->fullKey(localId),s.state[i]==Society::NoState ? std::string_view{} : data.stateNames[s.state[i]],
          data.points.name[from],moving ? std::string_view(data.points.name[s.dest[i]]) : std::string_view{},
          data.points.name[point.from],data.points.name[point.to],s.stateStart[i],s.stateEnd[i],s.depart[i],s.arrive[i],
          sim.config.decisions ? s.routineTarget[i] : Society::NoObject, sim.config.decisions && s.routineWait[i],
          point.at,feet};
  }

ResidentDistrict::MemoryStats ResidentDistrict::memoryStats() const {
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
  for(auto& r:regions)
    if(r->front->sim.s.now<nowSec)
      r->front->sim.s.now = nowSec;
  out.setEntry("worlds/",owner.name(),"/resident-district");
  out.write(CheckpointV4,decisions,uint32_t(templates.size()));
  for(const auto& tpl:templates)
    out.write(tpl->rawSourceBytes,tpl->compressedSource);
  out.write(uint32_t(regions.size()));
  for(const auto& r:regions)
    out.write(uint32_t(r->templateIndex),r->prefix,r->seed,Society::serialize(r->front->sim));
  out.write(selected,transferred,owner.npcId(actor));
  }

std::unique_ptr<ResidentDistrict> ResidentDistrict::load(Serialize& in, World& owner) {
  if(!in.setEntry("worlds/",owner.name(),"/resident-district"))
    return {};
  uint32_t version = 0;
  in.read(version);
  if(version<1 || version>CheckpointV4)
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
        district->transfer(npc);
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
    district->transfer(npc);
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
