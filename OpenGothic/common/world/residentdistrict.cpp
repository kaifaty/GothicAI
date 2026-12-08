#include "residentdistrict_internal.h"

#include "game/serialize.h"
#include "game/gamerules.h"
#include "frameprofile.h"
#include "objects/npc.h"

#include <miniz.h>
#include <rapidjson/document.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#ifdef __linux__
#include <sched.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#endif

namespace residentdistrict_detail {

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

std::vector<Society::Time> computeShifts(const Society::World& data) {
  std::map<Society::Time,size_t> frequency;
  for(uint32_t i=0; i<data.npcs.size(); ++i) {
    std::set<Society::Time> times;
    // Only heavy state-begin shifts (StartDelay after routine end) require background PrepareLead cloning.
    // Trivial RoutineChange boundaries (timelineMinute*60, ~0.12 ms/region) run non-blockingly in bgWave
    // without allocating an extra 1M-resident chained copy.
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

}

using namespace residentdistrict_detail;

namespace {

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

size_t computePrepPoolThreads(size_t regionCount) {
  if(const auto* env = std::getenv("OPENGOTHIC_SOCIETY_THREADS"); env && *env) {
    char* end = nullptr;
    const unsigned long n = std::strtoul(env,&end,10);
    if(end!=env && *end=='\0' && n>=1)
      return std::min<size_t>(regionCount,std::clamp<size_t>(size_t(n),1,16));
    }
  size_t avail = std::max<size_t>(1,std::thread::hardware_concurrency());
#ifdef __linux__
  cpu_set_t mask;
  CPU_ZERO(&mask);
  if(sched_getaffinity(0,sizeof(mask),&mask)==0) {
    const int n = CPU_COUNT(&mask);
    if(n>0)
      avail = size_t(n);
    }
#endif
  // Leave headroom for the main + render threads on constrained cpusets/laptops
  // while keeping up to 8 background workers on high-core hosts.
  size_t target = 1;
  if(avail<=2)
    target = 1;
  else if(avail<=6)
    target = std::max<size_t>(1,avail-2);
  else
    target = std::min<size_t>(avail/2,8);
  return std::min<size_t>(regionCount,target);
  }

size_t stateArrayBytes(const Society::State& s) {
  const auto bytes = [](const auto& v) { return v.capacity()*sizeof(typename std::decay_t<decltype(v)>::value_type); };
  return bytes(s.place)+bytes(s.dest)+bytes(s.depart)+bytes(s.arrive)+bytes(s.bodySeq)+
         bytes(s.entry)+bytes(s.stateEntry)+bytes(s.stateEnd)+bytes(s.state)+bytes(s.stateStart)+bytes(s.flags)+
         bytes(s.needLevel)+bytes(s.needZones)+bytes(s.needState)+bytes(s.needSince)+bytes(s.needSeq)+bytes(s.needAt)+
         bytes(s.mode)+bytes(s.want)+bytes(s.deferred)+bytes(s.actSlot)+bytes(s.chosenActs)+bytes(s.freeActSlots)+
         bytes(s.actSeq)+bytes(s.recheckSeq)+bytes(s.objectUse)+bytes(s.pointUse)+
         bytes(s.routineTarget)+bytes(s.routineKind)+bytes(s.routineWait)+bytes(s.forecastFor)+bytes(s.asked)+
         bytes(s.guests)+bytes(s.freeGuests);
  }

size_t batchBufferBytes(const Society::DecisionBatch& b) {
  return b.npc.capacity()*sizeof(uint32_t)+b.cause.capacity()+b.count.capacity()+
         b.menu.capacity()*sizeof(Society::Option)+b.mask.capacity()+
         b.own.capacity()*sizeof(float)+b.options.capacity()*sizeof(float);
  }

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

  struct RawLink {
    std::string   from, fromPoint, to, toPoint;
    Society::Time transitSec = 0;
    bool          bidirectional = false;
    };
  struct RawTopology {
    std::string   kind;
    std::string   point;
    Society::Time transitSec = 120;
    };
  std::vector<RawLink> rawLinks;
  RawTopology rawTopo;
  std::vector<RawMigrationRule> rawMigrations;
  std::vector<LoadedRegionSpec> specs;
  if(checkpoint.empty() && isRegionManifest(bytes)) {
    rapidjson::Document doc;
    doc.Parse(bytes.data(),bytes.size());
    if(!doc.HasMember("version") || !doc["version"].IsUint() ||
       (doc["version"].GetUint()!=1 && doc["version"].GetUint()!=2))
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
      const std::string baseName = item.HasMember("name") && item["name"].IsString()
        ? std::string(item["name"].GetString(),item["name"].GetStringLength()) : std::string{};
      const std::string basePrefix = item.HasMember("prefix") && item["prefix"].IsString()
        ? std::string(item["prefix"].GetString(),item["prefix"].GetStringLength()) : std::string{};
      const uint64_t baseSeed = item.HasMember("seed") && item["seed"].IsUint64() ? item["seed"].GetUint64() : 0;
      const uint32_t repeat = item.HasMember("repeat") && item["repeat"].IsUint() ? item["repeat"].GetUint() : 1u;
      if(repeat==0)
        throw std::runtime_error("society-regions: repeat must be >= 1");
      for(uint32_t k=0; k<repeat; ++k) {
        std::string rname = baseName;
        std::string pfx   = basePrefix;
        if(repeat>1) {
          char buf[64];
          std::snprintf(buf,sizeof(buf),"%s%03u:",basePrefix.c_str(),k);
          pfx = buf;
          if(!baseName.empty()) {
            std::snprintf(buf,sizeof(buf),"%s_%03u",baseName.c_str(),k);
            rname = buf;
            }
          }
        specs.push_back({tplIdx,std::move(rname),std::move(pfx),baseSeed+k,{}});
        }
      }
    if(doc.HasMember("links")) {
      if(!doc["links"].IsArray())
        throw std::runtime_error("society-regions: links must be an array");
      for(const auto& item:doc["links"].GetArray()) {
        if(!item.IsObject() ||
           !item.HasMember("from") || !item["from"].IsString() ||
           !item.HasMember("from_point") || !item["from_point"].IsString() ||
           !item.HasMember("to") || !item["to"].IsString() ||
           !item.HasMember("to_point") || !item["to_point"].IsString())
          throw std::runtime_error("society-regions: link requires from, from_point, to, to_point");
        RawLink rl;
        rl.from          = std::string(item["from"].GetString(),item["from"].GetStringLength());
        rl.fromPoint     = std::string(item["from_point"].GetString(),item["from_point"].GetStringLength());
        rl.to            = std::string(item["to"].GetString(),item["to"].GetStringLength());
        rl.toPoint       = std::string(item["to_point"].GetString(),item["to_point"].GetStringLength());
        rl.transitSec    = item.HasMember("transit_sec") && item["transit_sec"].IsUint64()
          ? Society::Time(item["transit_sec"].GetUint64()) : 0;
        rl.bidirectional = item.HasMember("bidirectional") && item["bidirectional"].IsBool()
          ? item["bidirectional"].GetBool() : false;
        rawLinks.push_back(std::move(rl));
        }
      }
    if(doc.HasMember("link_topology")) {
      const auto& topo = doc["link_topology"];
      if(!topo.IsObject() || !topo.HasMember("kind") || !topo["kind"].IsString() ||
         !topo.HasMember("point") || !topo["point"].IsString())
        throw std::runtime_error("society-regions: link_topology requires kind and point");
      rawTopo.kind  = std::string(topo["kind"].GetString(),topo["kind"].GetStringLength());
      rawTopo.point = std::string(topo["point"].GetString(),topo["point"].GetStringLength());
      if(topo.HasMember("transit_sec") && topo["transit_sec"].IsUint64())
        rawTopo.transitSec = Society::Time(topo["transit_sec"].GetUint64());
      if(rawTopo.kind!="ring" && rawTopo.kind!="grid")
        throw std::runtime_error("society-regions: link_topology kind must be ring or grid");
      }
    if(doc.HasMember("migrations")) {
      if(!doc["migrations"].IsArray())
        throw std::runtime_error("society-regions: migrations must be an array");
      for(const auto& item:doc["migrations"].GetArray()) {
        if(!item.IsObject() || !item.HasMember("rate_per_hour") || !item["rate_per_hour"].IsNumber())
          throw std::runtime_error("society-regions: migration rule requires numeric rate_per_hour");
        RawMigrationRule mr;
        if(item.HasMember("from") && item["from"].IsString())
          mr.from = std::string(item["from"].GetString(),item["from"].GetStringLength());
        if(item.HasMember("to") && item["to"].IsString())
          mr.to = std::string(item["to"].GetString(),item["to"].GetStringLength());
        if(item.HasMember("to_point") && item["to_point"].IsString())
          mr.toPoint = std::string(item["to_point"].GetString(),item["to_point"].GetStringLength());
        if(item.HasMember("prefix") && item["prefix"].IsString())
          mr.prefix = std::string(item["prefix"].GetString(),item["prefix"].GetStringLength());
        mr.ratePerHour = item["rate_per_hour"].GetDouble();
        if(item.HasMember("dwell_min") && item["dwell_min"].IsUint())
          mr.dwellMin = item["dwell_min"].GetUint();
        mr.dwellMax = item.HasMember("dwell_max") && item["dwell_max"].IsUint()
          ? item["dwell_max"].GetUint() : mr.dwellMin;
        if(item.HasMember("min_hour") && item["min_hour"].IsUint())
          mr.minHour = uint8_t(std::min<uint32_t>(item["min_hour"].GetUint(),23u));
        if(item.HasMember("max_hour") && item["max_hour"].IsUint())
          mr.maxHour = uint8_t(std::min<uint32_t>(item["max_hour"].GetUint(),24u));
        if(item.HasMember("max_away_pct") && item["max_away_pct"].IsNumber())
          mr.maxAwayPct = item["max_away_pct"].GetDouble();
        rawMigrations.push_back(std::move(mr));
        }
      }
    } else {
    templates.push_back(WorldTemplate::build(owner,bytes,config,configBytes));
    specs.push_back({0,{},{},0,std::string(checkpoint)});
    }
  initRegions(std::move(specs),decisions);

  for(const auto& rl:rawLinks) {
    auto itFrom = regionByName.find(rl.from);
    auto itTo   = regionByName.find(rl.to);
    if(itFrom==regionByName.end() || itTo==regionByName.end())
      throw std::runtime_error("society-regions: link references unknown region");
    const uint32_t fromReg = itFrom->second;
    const uint32_t toReg   = itTo->second;
    const uint32_t fromPt  = regions[fromReg]->tpl->findPointId(rl.fromPoint);
    const uint32_t toPt    = regions[toReg]->tpl->findPointId(rl.toPoint);
    if(fromPt==Society::NoPoint || toPt==Society::NoPoint)
      throw std::runtime_error("society-regions: link references unknown waypoint");
    links.push_back({fromReg,fromPt,toReg,toPt,rl.transitSec});
    if(rl.bidirectional)
      links.push_back({toReg,toPt,fromReg,fromPt,rl.transitSec});
    }

  if(!rawTopo.kind.empty() && regions.size()>=2) {
    const auto addPair = [&](uint32_t a, uint32_t b) {
      const uint32_t ptA = regions[a]->tpl->findPointId(rawTopo.point);
      const uint32_t ptB = regions[b]->tpl->findPointId(rawTopo.point);
      if(ptA==Society::NoPoint || ptB==Society::NoPoint)
        throw std::runtime_error("society-regions: link_topology references unknown waypoint");
      links.push_back({a,ptA,b,ptB,rawTopo.transitSec});
      links.push_back({b,ptB,a,ptA,rawTopo.transitSec});
      };
    const uint32_t n = uint32_t(regions.size());
    if(rawTopo.kind=="ring") {
      for(uint32_t i=0; i<n; ++i)
        addPair(i,(i+1)%n);
      } else {
      const uint32_t cols = std::max<uint32_t>(1u,uint32_t(std::ceil(std::sqrt(double(n)))));
      for(uint32_t i=0; i<n; ++i) {
        if((i%cols)+1<cols && i+1<n)
          addPair(i,i+1);
        if(i+cols<n)
          addPair(i,i+cols);
        }
      }
    }

  rebuildLinkIndex();
  if(!rawMigrations.empty()) {
    initMigrationStreams(rawMigrations,lastAdvanceNow);
    recomputeNextWake();
    }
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

  const size_t poolThreads = computePrepPoolThreads(specs.size());
  pool   = std::make_unique<PrepPool>(poolThreads);
  bgWave = std::make_unique<BgWave>();

  regions.reserve(specs.size());
  regionEventHeap.reserve(specs.size());
  regionPublishHeap.reserve(specs.size());
  regionTriggerHeap.reserve(specs.size());
  dueRegionMarks.assign(specs.size(),0u);
  dueRegionScratch.reserve(std::min<size_t>(specs.size(),64));
  uint32_t offset = 0;
  for(auto& spec:specs) {
    auto r = std::make_unique<Region>();
    r->templateIndex = spec.templateIndex;
    r->regionIndex   = uint32_t(regions.size());
    r->tpl           = templates.at(spec.templateIndex);
    r->prefix        = std::move(spec.prefix);
    r->name          = std::move(spec.name);
    if(r->name.empty()) {
      if(!r->prefix.empty()) {
        r->name = r->prefix;
        while(!r->name.empty() && r->name.back()==':')
          r->name.pop_back();
        }
      if(r->name.empty())
        r->name = "region_"+std::to_string(r->regionIndex);
      }
    r->seed     = spec.seed;
    r->idOffset = offset;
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
    r->front = std::make_shared<Timeline>(*r->tpl,std::move(sim));
    r->front->collectMassArrivals();
    r->due = r->nextMassDeadline(r->front->sim.s.now);
    r->refreshCache();
    regionByName[r->name] = r->regionIndex;
    regions.push_back(std::move(r));
    }
  totalResidents = offset;
  if(!regions.empty()) {
    lastAdvanceNow = regions.front()->front->sim.s.now;
    initCombat(int64_t(lastAdvanceNow)*1000);
    }

  for(auto& r:regions) {
    syncRegionHeaps(*r);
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
  waitAllPrepCopies();
  if(bgWave) {
    for(auto& f:bgWave->retiredPreps)
      if(f.valid())
        f.wait();
    bgWave->retiredPreps.clear();
    }
  for(auto& r:regions)
    if(r && r->prepared.valid())
      r->prepared.wait();
  pool.reset();
  }

void ResidentDistrict::waitRegionFront(Region& r) const {
  if(r.inBgStep)
    syncBgWave();
  if(r.inPrepCopy) {
    if(r.prepCopyReady.valid())
      r.prepCopyReady.wait();
    r.prepCopyReady = {};
    r.inPrepCopy = false;
    syncRegionEventHeap(r);
    recomputeNextWake();
    }
  }

void ResidentDistrict::waitAllPrepCopies() const {
  if(!bgWave || bgWave->copying.empty())
    return;
  bool anyCleared = false;
  for(Region* rp:bgWave->copying) {
    if(rp->inPrepCopy) {
      if(rp->prepCopyReady.valid())
        rp->prepCopyReady.wait();
      rp->prepCopyReady = {};
      rp->inPrepCopy = false;
      syncRegionEventHeap(*rp);
      anyCleared = true;
      }
    }
  bgWave->copying.clear();
  if(anyCleared)
    recomputeNextWake();
  }

void ResidentDistrict::syncRegionEventHeap(Region& r) const {
  const Society::Time evWake = r.isBusy() ? std::numeric_limits<Society::Time>::max() : r.cachedNextEvent;
  if(r.eventHeapHandle==DueHeap::InvalidHandle) {
    if(evWake!=std::numeric_limits<Society::Time>::max())
      r.eventHeapHandle = regionEventHeap.push(evWake,r.regionIndex,r.regionIndex);
    } else {
    regionEventHeap.update(r.eventHeapHandle,evWake);
    }
  const Society::Time trigWake = r.triggerWakeTime(regions.size());
  if(trigWake==std::numeric_limits<Society::Time>::max()) {
    if(r.triggerHeapHandle!=DueHeap::InvalidHandle) {
      regionTriggerHeap.erase(r.triggerHeapHandle);
      r.triggerHeapHandle = DueHeap::InvalidHandle;
      }
    } else if(r.triggerHeapHandle==DueHeap::InvalidHandle) {
    r.triggerHeapHandle = regionTriggerHeap.push(trigWake,r.regionIndex,r.regionIndex);
    } else {
    regionTriggerHeap.update(r.triggerHeapHandle,trigWake);
    }
  }

void ResidentDistrict::syncRegionHeaps(Region& r) {
  syncRegionEventHeap(r);
  const Society::Time pubWake = r.publishWakeTime();
  if(pubWake==std::numeric_limits<Society::Time>::max()) {
    if(r.publishHeapHandle!=DueHeap::InvalidHandle) {
      regionPublishHeap.erase(r.publishHeapHandle);
      r.publishHeapHandle = DueHeap::InvalidHandle;
      }
    } else if(r.publishHeapHandle==DueHeap::InvalidHandle) {
    r.publishHeapHandle = regionPublishHeap.push(pubWake,r.regionIndex,r.regionIndex);
    } else {
    regionPublishHeap.update(r.publishHeapHandle,pubWake);
    }
  }

void ResidentDistrict::discardRegionPrepared(Region& r) {
  if(r.inPrepCopy) {
    if(r.prepCopyReady.valid())
      r.prepCopyReady.wait();
    r.prepCopyReady = {};
    r.inPrepCopy = false;
    }
  if(r.prepared.valid()) {
    if(bgWave && r.prepared.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
      bgWave->retiredPreps.push_back(std::move(r.prepared));
    else
      r.prepared.wait();
    r.prepared = {};
    }
  r.readyNext.reset();
  r.readyNextDue = std::numeric_limits<Society::Time>::max();
  syncRegionHeaps(r);
  }

void ResidentDistrict::reapRetiredPreps() {
  if(!bgWave || bgWave->retiredPreps.empty())
    return;
  size_t w = 0;
  for(size_t i=0; i<bgWave->retiredPreps.size(); ++i) {
    auto& f = bgWave->retiredPreps[i];
    if(!f.valid() || f.wait_for(std::chrono::seconds(0))==std::future_status::ready)
      continue;
    if(w!=i)
      bgWave->retiredPreps[w] = std::move(f);
    ++w;
    }
  bgWave->retiredPreps.resize(w);
  }

void ResidentDistrict::pollBgWave() {
  reapRetiredPreps();
  bool anyCleared = false;
  if(bgWave && !bgWave->copying.empty()) {
    size_t w = 0;
    for(size_t i=0; i<bgWave->copying.size(); ++i) {
      Region* rp = bgWave->copying[i];
      if(!rp->inPrepCopy || !rp->prepCopyReady.valid() ||
         rp->prepCopyReady.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        if(rp->inPrepCopy) {
          rp->prepCopyReady = {};
          rp->inPrepCopy = false;
          syncRegionEventHeap(*rp);
          anyCleared = true;
          }
        continue;
        }
      if(w!=i)
        bgWave->copying[w] = rp;
      ++w;
      }
    bgWave->copying.resize(w);
    }
  if(!bgWave || bgWave->jobs.empty()) {
    if(anyCleared)
      recomputeNextWake();
    return;
    }
  for(const auto& f:bgWave->jobs)
    if(f.wait_for(std::chrono::seconds(0))!=std::future_status::ready) {
      if(anyCleared)
        recomputeNextWake();
      return;
      }
  for(auto& f:bgWave->jobs)
    f.get();
  std::vector<std::shared_ptr<Timeline>> stale;
  for(auto& item:bgWave->active) {
    Region* rp = item.region;
    if(rp->front==item.tl) {
      if(item.collectArrivals && rp->due<=bgWave->waveNow && !rp->prepared.valid() && !rp->readyNext)
        rp->due = rp->nextMassDeadline(bgWave->waveNow);
      rp->refreshCache();
      rp->inBgStep = false;
      syncRegionHeaps(*rp);
      } else if(item.tl) {
      stale.push_back(std::move(item.tl));
      }
    }
  bgWave->jobs.clear();
  bgWave->active.clear();
  if(!stale.empty() && !stopping.load()) {
    const bool trimArenas = stale.size()>=32;
    pool->submitLow([old=std::move(stale),trimArenas]() mutable {
      old.clear();
      old.shrink_to_fit();
#if defined(__linux__) && defined(__GLIBC__)
      if(trimArenas)
        malloc_trim(0);
#else
      (void)trimArenas;
#endif
      });
    }
  recomputeNextWake();
  }

void ResidentDistrict::syncBgWave() const {
  if(!bgWave || bgWave->jobs.empty())
    return;
  for(auto& f:bgWave->jobs)
    f.get();
  std::vector<std::shared_ptr<Timeline>> stale;
  for(auto& item:bgWave->active) {
    Region* rp = item.region;
    if(rp->front==item.tl) {
      if(item.collectArrivals && rp->due<=bgWave->waveNow && !rp->prepared.valid() && !rp->readyNext)
        rp->due = rp->nextMassDeadline(bgWave->waveNow);
      rp->refreshCache();
      rp->inBgStep = false;
      syncRegionEventHeap(*rp);
      } else if(item.tl) {
      stale.push_back(std::move(item.tl));
      }
    }
  bgWave->jobs.clear();
  bgWave->active.clear();
  if(!stale.empty() && !stopping.load())
    pool->submitLow([old=std::move(stale)]() mutable { old.clear(); });
  recomputeNextWake();
  }

bool ResidentDistrict::regionHasBody(const Region& r) const {
  if(bodies.empty())
    return false;
  for(const auto& [bid,_]:bodies) {
    const auto loc = currentLocate(bid);
    if(!loc.inTransit && loc.region==&r)
      return true;
    }
  return false;
  }

void ResidentDistrict::scheduleRegion(Region& r, std::shared_ptr<Timeline> spare, Society::Time now) {
  r.due = r.nextMassDeadline(now);
  if(r.due==std::numeric_limits<Society::Time>::max()) {
    syncRegionHeaps(r);
    return;
    }
  const Society::Time target = r.due;
  auto tpl = r.tpl;
  const auto runPrep = [this,target,tpl](std::shared_ptr<Timeline> bank) -> Region::PreparedBatch {
    Region::PreparedBatch out;
    const auto start = Clock::now();
    bank->boundsDeferred = !bank->spatialBuilt;
    while(bank->sim.s.now<target-1 && !stopping.load())
      bank->advance(std::min(target-1,bank->sim.s.now+600),false);
    if(!stopping.load()) {
      const auto started = Clock::now();
      bank->advance(target,false);
      bank->batchNs = nsSince(started);
      if(!bank->spatialBuilt)
        bank->recomputeBounds();
      bank->collectMassArrivals();
      bank->trimTemporaryBuffers();
      bank->prepareNs = nsSince(start);
      }
    out.first = std::move(bank);
    // Chain a close follow-up deadline (e.g. StartDelay 20s after routine boundary) in the same
    // PrepareLead window so publishing the first deadline does not leave only 1.4s for the second.
    constexpr Society::Time ChainWindow = 120;
    const Society::Time follow = Region::nextMassDeadlineFor(*tpl,out.first->massArrivals,target);
    if(!stopping.load() && follow!=std::numeric_limits<Society::Time>::max() && follow-target<=ChainWindow) {
      const auto start2 = Clock::now();
      auto bank2 = std::make_shared<Timeline>(*tpl,out.first->sim,true);
      while(bank2->sim.s.now<follow-1 && !stopping.load())
        bank2->advance(std::min(follow-1,bank2->sim.s.now+600),false);
      if(!stopping.load()) {
        const auto started2 = Clock::now();
        bank2->advance(follow,false);
        bank2->batchNs = nsSince(started2);
        bank2->recomputeBounds();
        bank2->collectMassArrivals();
        bank2->trimTemporaryBuffers();
        bank2->prepareNs = nsSince(start2);
        out.secondDue = follow;
        out.second = std::move(bank2);
        }
      }
    return out;
    };
  const bool urgent = regions.size()==1 || target<=now+60;
  if(spare) {
    auto fn = [runPrep,bank=std::move(spare)]() mutable {
      return runPrep(std::move(bank));
      };
    r.prepared = urgent ? pool->submitHigh(std::move(fn)) : pool->submitLow(std::move(fn));
    syncRegionHeaps(r);
    return;
    }
  if(regions.size()>1 && !regionHasBody(r)) {
    struct CopySignal final {
      std::shared_ptr<std::promise<void>> p;
      void release() {
        if(p) {
          p->set_value();
          p.reset();
          }
        }
      ~CopySignal() { release(); }
      };
    auto prom = std::make_shared<std::promise<void>>();
    r.prepCopyReady = prom->get_future().share();
    r.inPrepCopy = true;
    bgWave->copying.push_back(&r);
    std::shared_ptr<Timeline> srcFront = r.front;
    auto fn = [runPrep,tpl=std::move(tpl),srcFront=std::move(srcFront),prom=std::move(prom)]() mutable {
      CopySignal signal{std::move(prom)};
      Society::Sim simCopy = srcFront->sim;
      srcFront.reset();
      signal.release();
      return runPrep(std::make_shared<Timeline>(*tpl,std::move(simCopy),true));
      };
    r.prepared = urgent ? pool->submitHigh(std::move(fn)) : pool->submitLow(std::move(fn));
    syncRegionHeaps(r);
    return;
    }
  Society::Sim simCopy = r.front->sim;
  auto fn = [runPrep,tpl=std::move(tpl),simCopy=std::move(simCopy)]() mutable {
    return runPrep(std::make_shared<Timeline>(*tpl,std::move(simCopy),true));
    };
  r.prepared = urgent ? pool->submitHigh(std::move(fn)) : pool->submitLow(std::move(fn));
  syncRegionHeaps(r);
  }

void ResidentDistrict::recomputeNextWake() const {
  Society::Time wake = std::numeric_limits<Society::Time>::max();
  if(!regionEventHeap.empty())
    wake = std::min(wake,regionEventHeap.topTime());
  if(!regionPublishHeap.empty())
    wake = std::min(wake,regionPublishHeap.topTime());
  if(!regionTriggerHeap.empty())
    wake = std::min(wake,regionTriggerHeap.topTime());
  if(!transitDue.empty())
    wake = std::min(wake,transitDue.topTime());
  if(!borderDue.empty())
    wake = std::min(wake,borderDue.topTime());
  if(!returnDue.empty())
    wake = std::min(wake,returnDue.topTime());
  if(!migrationDue.empty())
    wake = std::min(wake,migrationDue.topTime());
  if(const auto cWake = nextCombatWakeSec())
    wake = std::min(wake,*cWake);
  nextWake = wake;
  }

std::pair<ResidentDistrict::Region*, uint32_t> ResidentDistrict::homeLocate(uint32_t globalId) const {
  if(globalId>=totalResidents)
    throw std::out_of_range("resident id out of range");
  if(regions.size()==1)
    return {regions[0].get(),globalId};
  auto it = std::upper_bound(regions.begin(),regions.end(),globalId,
                             [](uint32_t id, const std::unique_ptr<Region>& r) { return id<r->idOffset; });
  --it;
  return {it->get(),globalId-(*it)->idOffset};
  }

ResidentDistrict::CurrentLoc ResidentDistrict::currentLocate(uint32_t globalId) const {
  if(auto it = migrated.find(globalId); it!=migrated.end()) {
    Region* r = regions.at(it->second.region).get();
    return {r,it->second.region,it->second.slot,!it->second.inTransit,it->second.inTransit};
    }
  auto [r,localId] = homeLocate(globalId);
  return {r,r->regionIndex,r->tpl->clockOf(localId),false,false};
  }

std::string ResidentDistrict::residentKey(uint32_t globalId) const {
  auto [r,localId] = homeLocate(globalId);
  return r->fullKey(localId);
  }

std::string_view ResidentDistrict::residentInstanceId(uint32_t globalId) const {
  auto [r,localId] = homeLocate(globalId);
  return r->tpl->data.npcs.id[r->tpl->clockOf(localId)];
  }

bool ResidentDistrict::isDeadResident(uint32_t globalId) const {
  if(auto it = overrides.find(globalId); it!=overrides.end())
    return it->second.dead;
  return false;
  }

void ResidentDistrict::forget(const Npc& npc) {
  auto it = bodyByNpc.find(&npc);
  if(it==bodyByNpc.end())
    return;
  const uint32_t id = it->second;
  bodyByNpc.erase(it);
  bodies.erase(id);
  }

void ResidentDistrict::registerBody(uint32_t globalId, Npc* npc, uint64_t tickMs, bool pinned,
                                    std::vector<std::pair<std::string,uint32_t>> baseItems) {
  if(npc!=nullptr) {
    bodies[globalId] = {globalId,npc,tickMs,pinned,std::move(baseItems)};
    bodyByNpc[npc]   = globalId;
    }
  if(globalId==selected)
    selectedTransferred = true;
  }

void ResidentDistrict::advance(Society::Time now) {
  lastAdvancePublished = false;
  pollBgWave();
  if(now<nextWake)
    return;
  const bool profile = FrameProfile::enabled();
  const auto start   = profile ? Clock::now() : Clock::time_point{};

  // Parallel fast-forward on large clock jumps (e.g. sleeping in bed or `set time`).
  if(regions.size()>1 && lastAdvanceNow>0 && now>lastAdvanceNow+600) {
    syncBgWave();
    waitAllPrepCopies();
    std::vector<std::future<void>> jobs;
    jobs.reserve(regions.size());
    for(auto& r:regions) {
      if(now<=r->front->sim.s.now)
        continue;
      discardRegionPrepared(*r);
      Region* rp = r.get();
      jobs.push_back(pool->submit([rp,now]() {
        rp->front->clearSpatialIndex();
        rp->front->boundsDeferred = true;
        rp->front->advance(now);
        rp->front->recomputeBounds();
        rp->front->collectMassArrivals();
        rp->due = rp->nextMassDeadline(now);
        rp->refreshCache();
        }));
      }
    for(auto& f:jobs)
      f.get();
    for(auto& r:regions)
      syncRegionHeaps(*r);
    resyncMigrationStreams(now);
    if(hasDueBorderWork(now))
      flushBorders(now);
    tickCombat(int64_t(now)*1000);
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
  size_t syncPrepStarts = 0;
  size_t asyncPrepStarts = 0;
  constexpr size_t MaxSyncPrepStartsPerTick  = 8;
  constexpr size_t MaxAsyncPrepStartsPerTick = 64;
  std::vector<std::shared_ptr<Timeline>> retired;
  bgBatchScratch.clear();
  activeBodyRegionsScratch.clear();
  for(const auto& [bid,_]:bodies) {
    const auto loc = currentLocate(bid);
    if(!loc.inTransit && loc.region && !loc.region->hasActiveBody) {
      loc.region->hasActiveBody = true;
      activeBodyRegionsScratch.push_back(loc.region);
      }
    }
  std::vector<uint8_t> borderDueRegion;
  collectBorderDueRegions(now,borderDueRegion);

  dueRegionScratch.clear();
  auto addDueRegion = [&](uint32_t ridx) {
    if(dueRegionMarks[ridx]==0u) {
      dueRegionMarks[ridx] = 1u;
      dueRegionScratch.push_back(ridx);
      }
    };
  regionPublishHeap.forEachDue(now,regions.size(),[&](const DueHeap::Entry& e) {
    addDueRegion(e.payload);
    });
  regionEventHeap.forEachDue(now,regions.size(),[&](const DueHeap::Entry& e) {
    addDueRegion(e.payload);
    });
  regionTriggerHeap.forEachDue(now,MaxAsyncPrepStartsPerTick,[&](const DueHeap::Entry& e) {
    addDueRegion(e.payload);
    });
  if(dueRegionScratch.size()>1)
    std::sort(dueRegionScratch.begin(),dueRegionScratch.end());
  for(uint32_t ridx:dueRegionScratch)
    dueRegionMarks[ridx] = 0u;

  for(uint32_t ridx:dueRegionScratch) {
    auto& r = regions[ridx];
    const bool publishReady = r->readyNext && now>=r->readyNextDue;
    const bool publishFuture = !publishReady && r->prepared.valid() && now>=r->due;
    const bool publish = publishReady || publishFuture;
    const bool dueEvent = !r->isBusy() && now>=r->cachedNextEvent;
    const bool needTriggerPrep = regions.size()>1 && !r->prepared.valid() && !r->readyNext &&
                                 r->due!=std::numeric_limits<Society::Time>::max() &&
                                 now+PrepareLead>=r->due && now<r->due;
    if(!publish && !dueEvent && !needTriggerPrep)
      continue;

    if(publish && r->inPrepCopy) {
      if(r->prepCopyReady.valid())
        r->prepCopyReady.wait();
      r->prepCopyReady = {};
      r->inPrepCopy = false;
      }

    const uint64_t before = r->isBusy() ? 0 : r->front->sim.s.processed;
    if(publishReady) {
      anyWork = true;
      anyPrepared = true;
      auto next = std::move(r->readyNext);
      r->readyNextDue = std::numeric_limits<Society::Time>::max();
      r->front.swap(next);
      r->inBgStep = false;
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
          const bool syncPrep = r->hasActiveBody;
          if(syncPrep ? (syncPrepStarts<MaxSyncPrepStartsPerTick) : (asyncPrepStarts<MaxAsyncPrepStartsPerTick)) {
            scheduleRegion(*r,nullptr,now);
            if(syncPrep) ++syncPrepStarts; else ++asyncPrepStarts;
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
      r->prepCopyReady = {};
      r->inPrepCopy = false;
      if(profile && !ready)
        stats.waitNs += nsSince(waitStart);
      auto next = std::move(batch.first);
      r->front.swap(next);
      r->inBgStep = false;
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
            const bool syncPrep = r->hasActiveBody;
            if(syncPrep ? (syncPrepStarts<MaxSyncPrepStartsPerTick) : (asyncPrepStarts<MaxAsyncPrepStartsPerTick)) {
              scheduleRegion(*r,nullptr,now);
              if(syncPrep) ++syncPrepStarts; else ++asyncPrepStarts;
              } else {
              pendingPrep = true;
              }
            }
          }
        }
      }
    bool queuedBg = false;
    const bool needPrepNow = regions.size()>1 && !r->prepared.valid() && !r->readyNext &&
                             r->due!=std::numeric_limits<Society::Time>::max() &&
                             now+PrepareLead>=r->due && now<r->due;
    const bool syncPrepWork = dueEvent || r->hasActiveBody;
    const bool canStartPrep = needPrepNow && !r->isBusy() &&
                              (syncPrepWork ? (syncPrepStarts<MaxSyncPrepStartsPerTick)
                                            : (asyncPrepStarts<MaxAsyncPrepStartsPerTick));
    if(publish) {
      anyWork = true;
      r->front->advance(now);
      stats.events += r->front->sim.s.processed-before;
      if(r->due<=now && !r->prepared.valid() && !r->readyNext) {
        r->front->collectMassArrivals();
        r->due = r->nextMassDeadline(now);
        }
      r->refreshCache();
      } else if(canStartPrep) {
      if(dueEvent) {
        anyWork = true;
        r->front->advance(now);
        stats.events += r->front->sim.s.processed-before;
        r->refreshCache();
        }
      scheduleRegion(*r,nullptr,now);
      if(syncPrepWork) ++syncPrepStarts; else ++asyncPrepStarts;
      } else if(dueEvent) {
      const bool hasBorderDue = !borderDueRegion.empty() && borderDueRegion[r->regionIndex]!=0;
      if(needPrepNow && !hasBorderDue && !r->hasActiveBody) {
        pendingPrep = true;
        } else if(regions.size()>1 && !r->hasActiveBody && !hasBorderDue) {
        bgBatchScratch.push_back(r.get());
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
    if(!canStartPrep && regions.size()>1 && !r->prepared.valid() && !r->readyNext &&
       r->due!=std::numeric_limits<Society::Time>::max() &&
       now+PrepareLead>=r->due && now<r->due) {
      const bool syncTail = r->hasActiveBody;
      if(r->isBusy() || queuedBg) {
        pendingPrep = true;
        } else if(syncTail ? (syncPrepStarts<MaxSyncPrepStartsPerTick) : (asyncPrepStarts<MaxAsyncPrepStartsPerTick)) {
        r->front->advance(now);
        r->refreshCache();
        scheduleRegion(*r,nullptr,now);
        if(syncTail) ++syncPrepStarts; else ++asyncPrepStarts;
        } else {
        pendingPrep = true;
        }
      }
    if(!queuedBg)
      syncRegionHeaps(*r);
    }

  for(Region* rp:activeBodyRegionsScratch)
    rp->hasActiveBody = false;
  activeBodyRegionsScratch.clear();

  if(!bgBatchScratch.empty()) {
    if(bgWave->jobs.empty()) {
      const size_t totalBg  = bgBatchScratch.size();
      const size_t chunks   = std::min<size_t>(totalBg,8);
      const size_t perChunk = (totalBg+chunks-1)/chunks;
      bgWave->active.clear();
      bgWave->active.reserve(totalBg);
      bgWave->waveNow = now;
      for(Region* rp:bgBatchScratch) {
        rp->inBgStep = true;
        syncRegionEventHeap(*rp);
        const bool collectArr = rp->due<=now && !rp->prepared.valid() && !rp->readyNext;
        bgWave->active.push_back({rp,rp->front,collectArr});
        }
      BgWave::BgItem* activePtr = bgWave->active.data();
      for(size_t c=0; c<totalBg; c+=perChunk) {
        const size_t len = std::min(perChunk,totalBg-c);
        bgWave->jobs.push_back(pool->submit([slicePtr=activePtr+c,len,now]() {
          for(size_t i=0; i<len; ++i) {
            auto& item = slicePtr[i];
            item.tl->advance(now);
            if(item.collectArrivals)
              item.tl->collectMassArrivals();
            }
          }));
        }
      } else {
      pendingPrep = true;
      }
    }

  lastAdvancePublished = anyPrepared;

  if(!retired.empty()) {
    const bool trimArenas = retired.size()>=32;
    pool->submitLow([old=std::move(retired),trimArenas]() mutable {
      old.clear();
      old.shrink_to_fit();
#if defined(__linux__) && defined(__GLIBC__)
      if(trimArenas)
        malloc_trim(0);
#else
      (void)trimArenas;
#endif
      });
    }

  if(hasDueBorderWork(now))
    flushBorders(now);
  tickCombat(int64_t(now)*1000);

  lastAdvanceNow = now;
  recomputeNextWake();
  if(pendingPrep)
    nextWake = std::min(nextWake,now);
  if(profile && (anyWork || syncPrepStarts>0 || asyncPrepStarts>0)) {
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
      stats.borderNs        = last.borderNs;
      stats.maxBorderNs     = last.maxBorderNs;
      stats.totalBorderNs   = last.totalBorderNs;
      last = stats;
      }
    }
  }

ResidentDistrict::Interest ResidentDistrict::nearby(const World& owner, const std::array<float,3>& center, float radius) {
  const auto nowMs = owner.time().toInt();
  const Society::Time nowSec = nowMs/1000;
  advance(nowSec);
  const auto loOcc = OccupancyCell::fromPosition(center[0]-radius,center[2]-radius);
  const auto hiOcc = OccupancyCell::fromPosition(center[0]+radius,center[2]+radius);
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
    if(!r->cachedMayOverlap(loOcc.x,hiOcc.x,loOcc.z,hiOcc.z))
      continue;
    waitRegionFront(*r);
    auto& tl = *r->front;
    if(!tl.mayOverlap(loOcc.x,hiOcc.x,loOcc.z,hiOcc.z))
      continue;
    tl.ensureSpatialIndex();
    r->refreshCache();
    if(!tl.mayOverlap(loOcc.x,hiOcc.x,loOcc.z,hiOcc.z))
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
      // Count residents of this group currently represented by live bodies, dead overrides, or migrated shared-clock residents.
      size_t excluded = 0;
      if(!bodies.empty() || !overrides.empty() || !migrated.empty()) {
        for(const auto& [bid,_]:bodies) {
          const auto loc = currentLocate(bid);
          if(!loc.inTransit && loc.region==r.get() && loc.slot<tl.groupOf.size() && tl.groupOf[loc.slot]==gid)
            ++excluded;
          }
        for(const auto& [oid,ov]:overrides)
          if(ov.dead && !bodies.contains(oid)) {
            const auto loc = currentLocate(oid);
            if(!loc.inTransit && loc.region==r.get() && loc.slot<tl.groupOf.size() && tl.groupOf[loc.slot]==gid)
              ++excluded;
            }
        if(r->tpl->routineShared)
          for(const auto& [mid,_]:migrated)
            if(!bodies.contains(mid) && !isDeadResident(mid) &&
               mid>=r->idOffset && mid<r->idOffset+r->size()) {
              const uint32_t hc = r->tpl->clockOf(mid-r->idOffset);
              if(r->tpl->countOf(hc)>1 && tl.groupOf[hc]==gid)
                ++excluded;
              }
        }
      if(group.residents<=excluded)
        continue;
      const uint32_t sampleClock = group.head;
      const auto point = Society::location(tl.sim,sampleClock,uint16_t(nowMs%1000));
      const double x = double(point.at[0])-center[0], z = double(point.at[2])-center[2];
      const double horizontal = x*x+z*z;
      if(horizontal>double(radius)*radius)
        continue;
      const double y = double(support(owner,*r->tpl,point,Society::npcGuild(tl.sim,sampleClock)))-center[1];
      const double d = horizontal+y*y;
      if(d>double(radius)*radius)
        continue;
      result.residents += group.residents-excluded;

      uint32_t nearestGlobal = Society::NoNpc;
      for(uint32_t c=group.head; c!=Society::NoNpc; c=tl.nextInGroup[c]) {
        if(Society::isGuest(tl.sim,c)) {
          const uint32_t g = tl.sim.s.guests[c-data.npcs.size()].residentId;
          if(!bodies.contains(g) && !isDeadResident(g))
            nearestGlobal = std::min(nearestGlobal,g);
          continue;
          }
        const uint32_t firstLocal = r->tpl->firstOf(c);
        const uint32_t firstGlobal = r->idOffset+firstLocal;
        if(!bodies.contains(firstGlobal) && !isDeadResident(firstGlobal) && !migrated.contains(firstGlobal)) {
          nearestGlobal = std::min(nearestGlobal,firstGlobal);
          } else if(r->tpl->countOf(c)>1) {
          const uint32_t rb = r->tpl->clockRowsOffset[c];
          const uint32_t re = r->tpl->clockRowsOffset[size_t(c)+1];
          for(uint32_t ri=rb; ri<re; ++ri) {
            const uint32_t loc = r->tpl->clockRowsIds[ri];
            if(loc<=firstLocal)
              continue;
            const uint32_t g = r->idOffset+loc;
            if(!bodies.contains(g) && !isDeadResident(g) && !migrated.contains(g)) {
              nearestGlobal = std::min(nearestGlobal,g);
              break;
              }
            }
          }
        }
      if(nearestGlobal!=Society::NoNpc) {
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
  auto [r,localId] = homeLocate(id);
  waitRegionFront(*r);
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
  if(combat) {
    if(const auto encId = combat->encounters.owner(globalId))
      return handoffEncounterToLive(owner,*encId,globalId,pinned);
    }
  return materializeResidentCore(owner,globalId,pinned,false,nullptr);
  }

bool ResidentDistrict::materializeResidentCore(World& owner, uint32_t globalId, bool pinned, bool ignoreRadius,
                                               const std::array<float,2>* overrideXZ) {
  using Tempest::Vec3;
  if(bodies.contains(globalId) || isDeadResident(globalId))
    return false;
  const auto loc = currentLocate(globalId);
  if(loc.inTransit || !loc.region)
    return false;
  Region* r = loc.region;
  waitRegionFront(*r);
  auto& tl = *r->front;
  const auto ms = owner.time().toInt();
  const Society::Time nowSec = ms/1000;
  if(tl.sim.s.now<nowSec)
    tl.sim.s.now = nowSec;
  auto& sim = tl.sim;
  const auto& data = r->tpl->data;
  const uint32_t i = loc.slot;
  if(!Society::npcPerson(sim,i))
    return false;

  const bool moving = (overrideXZ==nullptr) && (sim.s.flags[i]&Society::Moving)!=0;
  if(pinned && !moving)
    return false;

  const auto hero = owner.player()->position();
  const auto sample = Society::location(sim,i,uint16_t(ms%1000));
  const auto guild = Society::npcGuild(sim,i);
  Vec3 at(sample.at[0],support(owner,*r->tpl,sample,guild),sample.at[2]);
  if(overrideXZ!=nullptr) {
    const float ox = (*overrideXZ)[0], oz = (*overrideXZ)[1];
    const auto ray = owner.physic()->landRay(Vec3(ox,at.y+150.f,oz),500.f);
    at = Vec3(ox,ray.hasCol ? ray.v.y : at.y,oz);
    } else if(!ignoreRadius) {
    if(std::hypot(sample.at[0]-hero.x,sample.at[2]-hero.z)>MaterializeRadius)
      return false;
    if((at-hero).quadLength()>MaterializeRadius*MaterializeRadius)
      return false;
    }

  const WayPoint* from = sample.from<r->tpl->wayPoints.size() ? r->tpl->wayPoints[sample.from] : nullptr;
  const WayPoint* to   = sample.to<r->tpl->wayPoints.size() ? r->tpl->wayPoints[sample.to] : nullptr;
  if(!from)
    from = owner.findPoint(data.points.name[sample.from],false);
  if(!to)
    to = owner.findPoint(data.points.name[sample.to],false);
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

  const auto [homeR,homeLocal] = homeLocate(globalId);
  const uint32_t homeClock = homeR->tpl->clockOf(homeLocal);
  const auto instance = homeClock<homeR->tpl->clockInstanceSymbols.size()
    ? homeR->tpl->clockInstanceSymbols[homeClock]
    : owner.rules().findSymbolIndex(residentInstanceId(globalId));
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

  std::vector<std::pair<std::string,uint32_t>> baseItems;
  applyMaterializedOverrides(owner,globalId,*npc,baseItems);

  if(sim.s.state[i]!=Society::NoState) {
    Society::SimTime endSec = sim.s.stateEnd[i];
    if(sim.config.decisions && Society::Mode(sim.s.mode[i])==Society::Mode::Chosen)
      if(const auto* act = Society::chosenActivity(sim.s,i); act && act->end!=Society::NeverSimTime)
        endSec = act->end;
    auto end = gtime();
    end.addMilis(uint64_t(std::max<Society::SimTime>(0,endSec))*1000);
    const auto stateFn = sim.s.state[i]<r->tpl->stateFns.size()
      ? r->tpl->stateFns[sim.s.state[i]]
      : owner.rules().findFunction(data.stateNames.at(sim.s.state[i]));
    const auto& targetWp = moving ? data.points.name[sim.s.dest[i]] : data.points.name[sim.s.place[i]];
    if(!npc->startState(stateFn,targetWp,end,false)) {
      if(pinned)
        throw std::runtime_error("cannot start resident routine at handoff");
      }
    }
  if(moving) {
    npc->setWalkMode(WalkBit::WM_Walk);
    npc->aiPush(AiQueue::aiGoToPoint(*to));
    } else if(overrideXZ==nullptr) {
    bindPlaceReservation(owner,sim,data,i,*npc,false);
    }
  npc->updateTransform();
  registerBody(globalId,npc,owner.tickCount(),pinned,std::move(baseItems));
  ++totalMaterialized;
  return true;
  }

void ResidentDistrict::dematerializeResident(World& owner, uint32_t globalId) {
  auto it = bodies.find(globalId);
  if(it==bodies.end())
    return;
  ActiveBody body = std::move(it->second);
  Npc* npc = body.npc;
  bodies.erase(it);
  if(npc)
    bodyByNpc.erase(npc);
  if(!npc)
    return;

  const auto loc = currentLocate(globalId);
  const bool dead = npc->isDead();
  recordDematerializedOverride(owner,globalId,body,*npc);
  if(dead)
    cancelJourney(globalId);

  const WayPoint* activePt = npc->lockedWayPoint();
  if(!activePt)
    activePt = npc->currentWayPoint();
  if(!activePt)
    activePt = owner.findWayPoint(npc->position());
  releasePlaceReservation(*npc);

  const Society::Time nowSec = owner.time().toInt()/1000;
  if(!loc.inTransit && loc.region && (loc.guest || loc.region->tpl->countOf(loc.slot)==1)) {
    Region* r = loc.region;
    const uint32_t clock = loc.slot;
    waitRegionFront(*r);
    r->discardPrepared();
    auto& tl = *r->front;
    if(tl.sim.s.now<nowSec)
      tl.advance(nowSec);
    uint32_t pointId = tl.sim.s.place[clock];
    if(activePt) {
      if(const uint32_t found = r->tpl->findPointId(activePt->name); found!=Society::NoPoint)
        pointId = found;
      }
    Society::syncActor(tl.sim,clock,{pointId,dead});
    tl.advance(nowSec);
    tl.updateLocation(clock);
    tl.collectMassArrivals();
    r->due = r->nextMassDeadline(nowSec);
    r->refreshCache();
    syncRegionHeaps(*r);
    if(regions.size()==1 || (r->due!=std::numeric_limits<Society::Time>::max() && r->due-nowSec<=PrepareLead))
      scheduleRegion(*r,nullptr,nowSec);
    if(activeJourneys.contains(globalId)) {
      const Society::Time due = (tl.sim.s.flags[clock]&Society::Moving)!=0
        ? Society::Time(tl.sim.s.arrive[clock]) : nowSec;
      updateBorderDue(globalId,due);
      flushBorders(nowSec);
      }
    recomputeNextWake();
    }

  ++totalDematerialized;
  owner.removeNpc(*npc);
  }

void ResidentDistrict::tick(World& owner) {
  const auto ms = owner.time().toInt();
  const Society::Time nowSec = ms/1000;
  advance(nowSec);
  tickCombat(int64_t(ms));
  if(!owner.player())
    return;

  // 1. Explicit single-walker pilot (`society meet <id>`).
  if(selected!=Society::NoNpc && !selectedTransferred && !bodies.contains(selected)) {
    const auto loc = currentLocate(selected);
    if(!loc.inTransit && loc.region) {
      Region* r = loc.region;
      waitRegionFront(*r);
      auto& tl = *r->front;
      const auto i = loc.slot;
      if(tl.sim.s.flags[i]&Society::Moving) {
        tl.ensureSpatialIndex();
        r->refreshCache();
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
    }

  // 2. Dematerialize automatic bodies that moved beyond DematerializeRadius and out of camera/shadow view.
  if(!bodies.empty()) {
    const auto hero = owner.player()->position();
    const uint64_t tickNow = owner.tickCount();
    std::vector<uint32_t> toReturn;
    tryHandoffDistantFights(owner,toReturn);
    for(const auto& [id,b]:bodies) {
      if(b.pinned)
        continue;
      if(!b.npc) {
        toReturn.push_back(id);
        continue;
        }
      if(inCombat(id))
        continue;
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
  if(autoMaxBodies>0 && bodies.size()<autoMaxBodies && !lastAdvancePublished && !regions.empty()) {
    const auto hero = owner.player()->position();
    const auto loOcc = OccupancyCell::fromPosition(hero.x-MaterializeRadius,hero.z-MaterializeRadius);
    const auto hiOcc = OccupancyCell::fromPosition(hero.x+MaterializeRadius,hero.z+MaterializeRadius);
    const auto lo = ChunkId::fromPosition(hero.x-MaterializeRadius,hero.z-MaterializeRadius);
    const auto hi = ChunkId::fromPosition(hero.x+MaterializeRadius,hero.z+MaterializeRadius);
    if(loOcc.x!=lastMatLoX || hiOcc.x!=lastMatHiX || loOcc.z!=lastMatLoZ || hiOcc.z!=lastMatHiZ) {
      materializeScanCursor = 0;
      lastMatLoX = loOcc.x;
      lastMatHiX = hiOcc.x;
      lastMatLoZ = loOcc.z;
      lastMatHiZ = hiOcc.z;
      }
    struct Candidate { double dist2; uint32_t globalId; };
    struct HorizGroup {
      double                 horiz = 0;
      uint32_t               gid   = 0;
      Society::Paths::Sample point{};
      };
    struct DeferredRegion {
      size_t                  regionIdx = 0;
      std::vector<HorizGroup> groups;
      size_t                  beginIdx  = 0;
      };
    std::vector<Candidate> cands;
    std::vector<Candidate> fallbackCands;
    std::vector<DeferredRegion> deferredRegions;
    std::vector<uint32_t> groupList;
    const size_t nRegions = regions.size();
    const size_t startIdx = materializeScanCursor % nRegions;
    size_t spatialBuilds = 0;
    size_t overlapScanned = 0;
    bool budgetHit = false;
    size_t nextCursor = 0;
    const double maxR2 = double(MaterializeRadius)*MaterializeRadius;
    const auto appendGroupCandidates = [&](const Region& r, const Timeline& tl, uint32_t gid, double d2,
                                           std::vector<Candidate>& dst) {
      const auto& data = r.tpl->data;
      const auto& group = tl.groups[gid];
      for(uint32_t c=group.head; c!=Society::NoNpc; c=tl.nextInGroup[c]) {
        if(!Society::npcPerson(tl.sim,c))
          continue;
        if(Society::isGuest(tl.sim,c)) {
          const uint32_t g = tl.sim.s.guests[c-data.npcs.size()].residentId;
          if(!bodies.contains(g) && !isDeadResident(g))
            dst.push_back({d2,g});
          continue;
          }
        const uint32_t firstLocal = r.tpl->firstOf(c);
        const uint32_t firstGlobal = r.idOffset+firstLocal;
        if(!bodies.contains(firstGlobal) && !isDeadResident(firstGlobal) && !migrated.contains(firstGlobal))
          dst.push_back({d2,firstGlobal});
        if(r.tpl->countOf(c)>1 && dst.size()<autoMaxBodies*2) {
          const uint32_t rb = r.tpl->clockRowsOffset[c];
          const uint32_t re = r.tpl->clockRowsOffset[size_t(c)+1];
          for(uint32_t ri=rb; ri<re && dst.size()<autoMaxBodies*2; ++ri) {
            const uint32_t loc = r.tpl->clockRowsIds[ri];
            if(loc<=firstLocal)
              continue;
            const uint32_t g = r.idOffset+loc;
            if(!bodies.contains(g) && !isDeadResident(g) && !migrated.contains(g))
              dst.push_back({d2,g});
            }
          }
        }
      };
    for(size_t step=0; step<nRegions; ++step) {
      const size_t idx = (startIdx+step) % nRegions;
      auto& r = regions[idx];
      if(r->isBusy())
        continue;
      if(!r->cachedMayOverlap(loOcc.x,hiOcc.x,loOcc.z,hiOcc.z))
        continue;
      auto& tl = *r->front;
      if(!tl.mayOverlap(loOcc.x,hiOcc.x,loOcc.z,hiOcc.z))
        continue;
      if(!tl.spatialBuilt) {
        if(spatialBuilds>=MaxSpatialBuildsPerTick) {
          budgetHit = true;
          nextCursor = idx;
          break;
          }
        tl.ensureSpatialIndex();
        ++spatialBuilds;
        r->refreshCache();
        if(!tl.mayOverlap(loOcc.x,hiOcc.x,loOcc.z,hiOcc.z))
          continue;
        }
      if(overlapScanned>=MaxOverlapRegionsPerTick) {
        budgetHit = true;
        nextCursor = idx;
        break;
        }
      ++overlapScanned;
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
      std::vector<HorizGroup> horizGroups;
      horizGroups.reserve(groupList.size());
      for(uint32_t gid:groupList) {
        const auto& group = tl.groups[gid];
        const uint32_t sampleClock = group.head;
        if(!Society::npcPerson(tl.sim,sampleClock))
          continue;
        const auto point = Society::location(tl.sim,sampleClock,uint16_t(ms%1000));
        const double dx = double(point.at[0])-hero.x, dz = double(point.at[2])-hero.z;
        const double horiz = dx*dx+dz*dz;
        if(horiz>maxR2)
          continue;
        horizGroups.push_back({horiz,gid,point});
        }
      std::sort(horizGroups.begin(),horizGroups.end(),[](const HorizGroup& a, const HorizGroup& b) {
        return a.horiz!=b.horiz ? a.horiz<b.horiz : a.gid<b.gid;
        });
      const size_t targetCands = std::max<size_t>(autoMaxBodies*2,16);
      double worstCandDist2 = maxR2;
      bool   haveTargetCands = false;
      if(cands.size()>=targetCands) {
        std::nth_element(cands.begin(),cands.begin()+std::ptrdiff_t(targetCands-1),cands.end(),
                         [](const Candidate& a, const Candidate& b) { return a.dist2<b.dist2; });
        worstCandDist2 = cands[targetCands-1].dist2;
        haveTargetCands = true;
        }
      for(size_t hi=0; hi<horizGroups.size(); ++hi) {
        const auto& hg = horizGroups[hi];
        // Every remaining group has d2 = horiz + dy^2 >= horiz > worstCandDist2; defer them for fallback only.
        if(haveTargetCands && hg.horiz>worstCandDist2) {
          deferredRegions.push_back({idx,std::move(horizGroups),hi});
          break;
          }
        const auto& group = tl.groups[hg.gid];
        const uint32_t sampleClock = group.head;
        const double dy = double(support(owner,*r->tpl,hg.point,Society::npcGuild(tl.sim,sampleClock)))-hero.y;
        const double d2 = hg.horiz+dy*dy;
        if(d2>maxR2)
          continue;
        if(haveTargetCands && d2>worstCandDist2) {
          appendGroupCandidates(*r,tl,hg.gid,d2,fallbackCands);
          continue;
          }
        const size_t before = cands.size();
        appendGroupCandidates(*r,tl,hg.gid,d2,cands);
        if(cands.size()>before && cands.size()>=targetCands && (!haveTargetCands || d2<worstCandDist2)) {
          std::nth_element(cands.begin(),cands.begin()+std::ptrdiff_t(targetCands-1),cands.end(),
                           [](const Candidate& a, const Candidate& b) { return a.dist2<b.dist2; });
          worstCandDist2 = cands[targetCands-1].dist2;
          haveTargetCands = true;
          }
        }
      if(cands.size()>=autoMaxBodies*8)
        break;
      }
    materializeScanCursor = budgetHit ? nextCursor : 0;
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
    // Fallback: if nearby candidates failed placement validation, evaluate deferred farther groups within MaterializeRadius.
    if(bodies.size()<autoMaxBodies && spawned<MaxMaterializePerTick &&
       (!fallbackCands.empty() || !deferredRegions.empty())) {
      for(const auto& dr:deferredRegions) {
        auto& r = regions[dr.regionIdx];
        auto& tl = *r->front;
        for(size_t hi=dr.beginIdx; hi<dr.groups.size(); ++hi) {
          const auto& hg = dr.groups[hi];
          const auto& group = tl.groups[hg.gid];
          const uint32_t sampleClock = group.head;
          const double dy = double(support(owner,*r->tpl,hg.point,Society::npcGuild(tl.sim,sampleClock)))-hero.y;
          const double d2 = hg.horiz+dy*dy;
          if(d2<=maxR2)
            appendGroupCandidates(*r,tl,hg.gid,d2,fallbackCands);
          }
        }
      std::sort(fallbackCands.begin(),fallbackCands.end(),[](const Candidate& a, const Candidate& b) {
        return a.dist2!=b.dist2 ? a.dist2<b.dist2 : a.globalId<b.globalId;
        });
      for(const auto& c:fallbackCands) {
        if(bodies.size()>=autoMaxBodies || spawned>=MaxMaterializePerTick)
          break;
        if(materializeResident(owner,c.globalId,false))
          ++spawned;
        }
      }
    }
  }

float ResidentDistrict::support(const World& owner, const WorldTemplate& tpl,
                                const Society::Paths::Sample& point, uint32_t guild) const {
  const auto* a = point.from<tpl.wayPoints.size() ? tpl.wayPoints[point.from] : nullptr;
  const auto* b = point.to<tpl.wayPoints.size() ? tpl.wayPoints[point.to] : nullptr;
  if(!a)
    a = owner.findPoint(tpl.data.points.name[point.from],false);
  if(!b)
    b = owner.findPoint(tpl.data.points.name[point.to],false);
  if(!a || !b)
    throw std::runtime_error("resident edge missing in active world");
  return a==b ? a->groundPos.y : owner.groundProfile(a->groundPos,b->groundPos,guild)
                                    .heightAt({point.at[0],point.at[1],point.at[2]});
  }

ResidentDistrict::Resident ResidentDistrict::resident(const World& owner, uint32_t id) {
  auto key = residentKey(id); // validates id < totalResidents
  const auto nowMs = owner.time().toInt();
  const Society::Time nowSec = nowMs/1000;
  advance(nowSec);
  tickCombat(int64_t(nowMs));
  const auto loc = currentLocate(id);
  const std::string_view regName = loc.region ? std::string_view(loc.region->name) : std::string_view{};

  if(auto it = bodies.find(id); it!=bodies.end()) {
    Npc* actor = it->second.npc;
    if(!actor)
      throw std::out_of_range("district resident has left the world");
    const auto p     = actor->position();
    const auto goal  = actor->navigationGoal();
    const auto* wp   = actor->currentWayPoint();
    const auto state = actor->currentState();
    return {std::move(key),regName,state.isValid() ? owner.rules().symbolName(state.ptr) : std::string_view{},
            wp ? std::string_view(wp->name) : std::string_view{},goal.name,{},{},0,0,0,0,
            Society::NoObject,false,false,{p.x,p.y,p.z},{p.x,p.y,p.z},actor->attribute(ATR_HITPOINTS),actor->isAttack()};
    }
  if(id==selected && selectedTransferred)
    throw std::out_of_range("district resident has left the world");

  if(loc.inTransit) {
    if(auto itTr = inTransitById.find(id); itTr!=inTransitById.end()) {
      const auto& lk = links[itTr->second.linkIndex];
      const auto& fromData = regions[lk.fromRegion]->tpl->data;
      const auto& toData   = regions[lk.toRegion]->tpl->data;
      const auto pos = fromData.points.pos[lk.fromPoint];
      const Society::Time dep = itTr->second.arriveAt>lk.transitSec ? itTr->second.arriveAt-lk.transitSec : 0;
      return {std::move(key),regions[lk.toRegion]->name,"IN_TRANSIT",
              fromData.points.name[lk.fromPoint],toData.points.name[lk.toPoint],
              fromData.points.name[lk.fromPoint],toData.points.name[lk.toPoint],
              dep,itTr->second.arriveAt,dep,itTr->second.arriveAt,
              Society::NoObject,false,true,pos,pos,residentOverrideHp(id),false};
      }
    }

  Region* r = loc.region;
  waitRegionFront(*r);
  auto& tl = *r->front;
  if(tl.sim.s.now<nowSec)
    tl.sim.s.now = nowSec;
  auto& sim = tl.sim;
  const auto& s    = sim.s;
  const auto& data = r->tpl->data;
  const uint32_t i = loc.slot;
  const auto from  = s.place[i];
  const bool moving = (s.flags[i]&Society::Moving)!=0;
  const auto point = Society::location(sim,i,uint16_t(nowMs%1000));
  auto feet = point.at;
  feet[1] = support(owner,*r->tpl,point,Society::npcGuild(sim,i));
  const bool fighting = inCombat(id);
  const std::string_view stName = isDeadResident(id)
    ? std::string_view("DEAD")
    : (fighting ? std::string_view("COMBAT")
                : (s.state[i]==Society::NoState ? std::string_view{} : std::string_view(data.stateNames[s.state[i]])));
  return {std::move(key),regName,stName,
          data.points.name[from],moving ? std::string_view(data.points.name[s.dest[i]]) : std::string_view{},
          data.points.name[point.from],data.points.name[point.to],s.stateStart[i],s.stateEnd[i],s.depart[i],s.arrive[i],
          sim.config.decisions ? s.routineTarget[i] : Society::NoObject, sim.config.decisions && s.routineWait[i],
          false,point.at,feet,residentOverrideHp(id),fighting};
  }

ResidentDistrict::MemoryStats ResidentDistrict::memoryStats() const {
  syncBgWave();
  waitAllPrepCopies();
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
    m.batchBytes += batchBufferBytes(tl.sim.s.batch)+tl.choices.capacity()*sizeof(Society::Choice);
    }
  return m;
  }

void ResidentDistrict::save(Serialize& out, const World& owner) {
  const int64_t nowMs = int64_t(owner.time().toInt());
  const Society::Time nowSec = Society::Time(nowMs/1000);
  syncBgWave();
  waitAllPrepCopies();
  advance(nowSec);
  tickCombat(nowMs);
  syncBgWave();
  waitAllPrepCopies();
  for(auto& r:regions) {
    if(r->front->sim.s.now<nowSec)
      r->front->sim.s.now = nowSec;
    Society::drainEvents(r->front->sim);
    }
  out.setEntry("worlds/",owner.name(),"/resident-district");
  bool hasStatusOverrides = false;
  for(const auto& [_,ov]:overrides) {
    if(!ov.statuses.empty()) {
      hasStatusOverrides = true;
      break;
      }
    }
  const uint32_t checkpointVer = hasStatusOverrides ? CheckpointV9 : CheckpointV8;
  out.write(checkpointVer,decisions,uint32_t(templates.size()));
  for(const auto& tpl:templates)
    out.write(tpl->rawSourceBytes,tpl->compressedSource);
  out.write(uint32_t(regions.size()));
  for(const auto& r:regions)
    out.write(uint32_t(r->templateIndex),r->name,r->prefix,r->seed,Society::serialize(r->front->sim));
  saveBodiesAndOverrides(out,owner,checkpointVer);

  out.write(uint32_t(links.size()));
  for(const auto& lk:links)
    out.write(lk.fromRegion,lk.fromPoint,lk.toRegion,lk.toPoint,uint64_t(lk.transitSec));
  out.write(uint64_t(totalMigrations),uint32_t(migrated.size()));
  std::vector<uint32_t> sortedIds;
  sortedIds.reserve(migrated.size());
  for(const auto& [id,_]:migrated)
    sortedIds.push_back(id);
  std::sort(sortedIds.begin(),sortedIds.end());
  for(uint32_t id:sortedIds) {
    const auto& loc = migrated.at(id);
    out.write(id,loc.region,loc.slot,loc.inTransit);
    }

  sortedIds.clear();
  sortedIds.reserve(activeJourneys.size());
  for(const auto& [id,_]:activeJourneys)
    sortedIds.push_back(id);
  std::sort(sortedIds.begin(),sortedIds.end());
  out.write(uint32_t(sortedIds.size()));
  for(uint32_t id:sortedIds) {
    const auto& plan = activeJourneys.at(id);
    out.write(id,plan.targetRegion,plan.targetPoint,plan.nextHop,uint32_t(plan.linkPath.size()));
    for(uint32_t li:plan.linkPath)
      out.write(li);
    out.write(uint64_t(plan.returnDwellSec),plan.streamIndex);
    }

  sortedIds.clear();
  sortedIds.reserve(inTransitById.size());
  for(const auto& [id,_]:inTransitById)
    sortedIds.push_back(id);
  std::sort(sortedIds.begin(),sortedIds.end());
  out.write(uint32_t(sortedIds.size()));
  for(uint32_t id:sortedIds) {
    const auto& tr = inTransitById.at(id);
    const auto& tv = tr.traveler;
    out.write(uint64_t(tr.arriveAt),tr.residentId,tr.linkIndex,
              tv.residentId,tv.guild,std::bit_cast<uint32_t>(tv.walkCmPerS),
              tv.goalState,tv.flags,tv.needMask,tv.needCount,tv.noiseSeed);
    for(size_t k=0; k<tv.baseDecay.size(); ++k)
      out.write(std::bit_cast<uint32_t>(tv.baseDecay[k]));
    for(size_t k=0; k<tv.needLevel.size(); ++k)
      out.write(std::bit_cast<uint64_t>(tv.needLevel[k]));
    }

  out.write(uint64_t(totalAutoDepartures),uint64_t(totalAutoReturns));
  sortedIds.clear();
  sortedIds.reserve(pendingReturns.size());
  for(const auto& [id,_]:pendingReturns)
    sortedIds.push_back(id);
  std::sort(sortedIds.begin(),sortedIds.end());
  out.write(uint32_t(sortedIds.size()));
  for(uint32_t id:sortedIds) {
    const auto& ret = pendingReturns.at(id);
    out.write(id,uint64_t(ret.returnAt),ret.streamIndex);
    }
  out.write(uint32_t(streams.size()));
  for(const auto& st:streams) {
    out.write(st.fromRegion,st.targetRegion,st.targetPoint,st.prefix,
              uint64_t(st.intervalSec),uint64_t(st.dwellMinSec),uint64_t(st.dwellMaxSec),
              st.minHour,st.maxHour,st.maxAway,st.awayCount,uint64_t(st.nextAt),st.rngState);
    }
  saveCombatState(out,nowMs);
  }

std::unique_ptr<ResidentDistrict> ResidentDistrict::load(Serialize& in, World& owner) {
  if(!in.setEntry("worlds/",owner.name(),"/resident-district"))
    return {};
  uint32_t version = 0;
  in.read(version);
  if(version<1 || version>CheckpointV9)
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
    if(version==3)
      district->loadLegacyBody(in,owner);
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
    std::string name, prefix, ckpt;
    uint64_t seed = 0;
    if(version>=CheckpointV6)
      in.read(tplIdx,name,prefix,seed,ckpt); else
      in.read(tplIdx,prefix,seed,ckpt);
    if(tplIdx>=tpls.size() || ckpt.empty())
      throw std::runtime_error("invalid region in resident district checkpoint");
    specs.push_back({tplIdx,std::move(name),std::move(prefix),seed,std::move(ckpt)});
    }

  std::unique_ptr<ResidentDistrict> district(new ResidentDistrict(owner,std::move(tpls),std::move(specs),decides));
  if(version==CheckpointV4) {
    district->loadLegacyBody(in,owner);
    return district;
    }

  district->loadBodiesAndOverrides(in,owner,version);

  if(version>=CheckpointV6) {
    uint32_t linkCount = 0;
    in.read(linkCount);
    district->links.resize(linkCount);
    for(uint32_t k=0; k<linkCount; ++k) {
      uint64_t transitSec = 0;
      auto& lk = district->links[k];
      in.read(lk.fromRegion,lk.fromPoint,lk.toRegion,lk.toPoint,transitSec);
      lk.transitSec = Society::Time(transitSec);
      if(lk.fromRegion>=district->regions.size() || lk.toRegion>=district->regions.size())
        throw std::runtime_error("invalid border link in checkpoint");
      }
    uint64_t migTotal = 0;
    uint32_t migCount = 0;
    in.read(migTotal,migCount);
    district->totalMigrations = size_t(migTotal);
    for(uint32_t k=0; k<migCount; ++k) {
      uint32_t id = 0;
      MigratedLoc loc;
      in.read(id,loc.region,loc.slot,loc.inTransit);
      if(id>=district->totalResidents || loc.region>=district->regions.size())
        throw std::runtime_error("invalid migrated resident in checkpoint");
      district->migrated[id] = loc;
      }
    uint32_t journeyCount = 0;
    in.read(journeyCount);
    for(uint32_t k=0; k<journeyCount; ++k) {
      uint32_t id = 0, hopCount = 0;
      JourneyPlan plan;
      in.read(id,plan.targetRegion,plan.targetPoint,plan.nextHop,hopCount);
      plan.linkPath.resize(hopCount);
      for(uint32_t h=0; h<hopCount; ++h)
        in.read(plan.linkPath[h]);
      if(version>=CheckpointV7) {
        uint64_t dwell = 0;
        in.read(dwell,plan.streamIndex);
        plan.returnDwellSec = Society::Time(dwell);
        }
      district->activeJourneys[id] = std::move(plan);
      }
    uint32_t trCount = 0;
    in.read(trCount);
    for(uint32_t k=0; k<trCount; ++k) {
      TransitEntry tr;
      auto& tv = tr.traveler;
      uint64_t arriveAt = 0;
      uint32_t walkBits = 0;
      in.read(arriveAt,tr.residentId,tr.linkIndex,
              tv.residentId,tv.guild,walkBits,
              tv.goalState,tv.flags,tv.needMask,tv.needCount,tv.noiseSeed);
      tr.arriveAt   = Society::Time(arriveAt);
      tv.walkCmPerS = std::bit_cast<float>(walkBits);
      for(size_t j=0; j<tv.baseDecay.size(); ++j) {
        uint32_t bits = 0;
        in.read(bits);
        tv.baseDecay[j] = std::bit_cast<float>(bits);
        }
      for(size_t j=0; j<tv.needLevel.size(); ++j) {
        uint64_t bits = 0;
        in.read(bits);
        tv.needLevel[j] = std::bit_cast<double>(bits);
        }
      if(tr.linkIndex>=district->links.size())
        throw std::runtime_error("invalid transit link in checkpoint");
      district->inTransitById[tr.residentId] = std::move(tr);
      }
    if(version>=CheckpointV7) {
      uint64_t autoDep = 0, autoRet = 0;
      uint32_t retCount = 0;
      in.read(autoDep,autoRet,retCount);
      district->totalAutoDepartures = size_t(autoDep);
      district->totalAutoReturns    = size_t(autoRet);
      for(uint32_t k=0; k<retCount; ++k) {
        uint32_t id = 0, streamIdx = Society::NoNpc;
        uint64_t retAt = 0;
        in.read(id,retAt,streamIdx);
        district->pendingReturns[id] = {Society::Time(retAt),streamIdx};
        }
      uint32_t streamCount = 0;
      in.read(streamCount);
      district->streams.resize(streamCount);
      for(uint32_t k=0; k<streamCount; ++k) {
        auto& st = district->streams[k];
        uint64_t intSec = 0, dMin = 0, dMax = 0, nextAt = 0;
        in.read(st.fromRegion,st.targetRegion,st.targetPoint,st.prefix,
                intSec,dMin,dMax,st.minHour,st.maxHour,st.maxAway,st.awayCount,nextAt,st.rngState);
        st.intervalSec = Society::Time(intSec);
        st.dwellMinSec = Society::Time(dMin);
        st.dwellMaxSec = Society::Time(dMax);
        st.nextAt      = Society::Time(nextAt);
        if(st.fromRegion>=district->regions.size())
          throw std::runtime_error("invalid migration stream in v7 checkpoint");
        }
      }
    if(version>=CheckpointV8)
      district->loadCombatState(in);
    district->rebuildLinkIndex();
    district->rebuildBorderIndices();
    district->recomputeNextWake();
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
