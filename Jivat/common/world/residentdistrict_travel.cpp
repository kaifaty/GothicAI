#include "residentdistrict_internal.h"

#include "frameprofile.h"
#include "game/serialize.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

using namespace residentdistrict_detail;

namespace {

uint64_t nextRng(uint64_t& state) {
  uint64_t z = (state += 0x9e3779b97f4a7c15ull);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
  return z ^ (z >> 31);
  }

Society::Time jitterInterval(Society::Time base, uint64_t& rng) {
  if(base<=2)
    return std::max<Society::Time>(1,base);
  const Society::Time quarter = std::max<Society::Time>(1,base/4);
  const Society::Time span = quarter*2+1;
  return base-quarter+Society::Time(nextRng(rng)%uint64_t(span));
  }

Society::Time nextWindowStart(Society::Time now, uint8_t minHour, uint8_t maxHour) {
  if(minHour==0 && maxHour>=24)
    return now;
  const Society::Time day = now%Society::DaySeconds;
  const Society::Time start = Society::Time(minHour)*3600;
  const Society::Time end   = Society::Time(std::min<uint8_t>(maxHour,24))*3600;
  if(minHour<maxHour) {
    if(day>=start && day<end)
      return now;
    if(day<start)
      return now-day+start;
    return now-day+Society::DaySeconds+start;
    }
  // Wrap-around window (e.g. 20..6)
  if(day>=start || day<end)
    return now;
  return now-day+start;
  }

}

void ResidentDistrict::rebuildLinkIndex() {
  linksFrom.assign(regions.size(),{});
  for(uint32_t li=0; li<links.size(); ++li) {
    const auto& lk = links[li];
    if(lk.fromRegion<linksFrom.size())
      linksFrom[lk.fromRegion].push_back(li);
    }
  invalidateLinkPathCache();
  }

void ResidentDistrict::invalidateLinkPathCache() const noexcept {
  if(linkPathCache)
    linkPathCache->clear();
  }

void ResidentDistrict::updateBorderDue(uint32_t residentId, Society::Time dueAt) {
  auto it = activeJourneys.find(residentId);
  if(it==activeJourneys.end())
    return;
  auto& plan = it->second;
  plan.borderDueAt = dueAt;
  if(dueAt==std::numeric_limits<Society::Time>::max()) {
    if(plan.borderDueHandle!=DueHeap::InvalidHandle) {
      borderDue.erase(plan.borderDueHandle);
      plan.borderDueHandle = DueHeap::InvalidHandle;
      }
    return;
    }
  if(plan.borderDueHandle!=DueHeap::InvalidHandle)
    borderDue.update(plan.borderDueHandle,dueAt,residentId);
  else
    plan.borderDueHandle = borderDue.push(dueAt,residentId,residentId);
  }

// Takes the journey and the awaited return of a resident out with their events; it no longer counts as away for the
// migration stream that sent it.
void ResidentDistrict::cancelJourney(uint32_t residentId) {
  uint32_t streamIdx = Society::NoNpc;
  if(auto it = activeJourneys.find(residentId); it!=activeJourneys.end()) {
    if(it->second.borderDueHandle!=DueHeap::InvalidHandle)
      borderDue.erase(it->second.borderDueHandle);
    streamIdx = it->second.streamIndex;
    activeJourneys.erase(it);
    }
  if(auto it = pendingReturns.find(residentId); it!=pendingReturns.end()) {
    if(it->second.returnDueHandle!=DueHeap::InvalidHandle)
      returnDue.erase(it->second.returnDueHandle);
    if(streamIdx==Society::NoNpc)
      streamIdx = it->second.streamIndex;
    pendingReturns.erase(it);
    }
  if(streamIdx<streams.size() && streams[streamIdx].awayCount>0)
    --streams[streamIdx].awayCount;
  }

void ResidentDistrict::rebuildBorderIndices() {
  borderDue.clear();
  transitDue.clear();
  returnDue.clear();
  migrationDue.clear();
  for(auto& [id,tr]:inTransitById)
    tr.transitDueHandle = transitDue.push(tr.arriveAt,id,id);
  for(auto& [id,plan]:activeJourneys) {
    plan.borderDueAt     = std::numeric_limits<Society::Time>::max();
    plan.borderDueHandle = DueHeap::InvalidHandle;
    if(bodies.contains(id))
      continue;
    const auto loc = currentLocate(id);
    if(loc.inTransit || !loc.region)
      continue;
    const auto& sim = loc.region->front->sim;
    const Society::Time due = (sim.s.flags[loc.slot]&Society::Moving)!=0
      ? Society::Time(sim.s.arrive[loc.slot])
      : sim.s.now;
    plan.borderDueAt     = due;
    plan.borderDueHandle = borderDue.push(due,id,id);
    }
  for(auto& [id,ret]:pendingReturns)
    ret.returnDueHandle = returnDue.push(ret.returnAt,id,id);
  for(uint32_t si=0; si<streams.size(); ++si) {
    streams[si].migrationDueHandle = DueHeap::InvalidHandle;
    if(streams[si].nextAt!=std::numeric_limits<Society::Time>::max())
      streams[si].migrationDueHandle = migrationDue.push(streams[si].nextAt,si,si);
    }
  }

bool ResidentDistrict::hasDueBorderWork(Society::Time now) const {
  if(!migrationDue.empty() && migrationDue.topTime()<=now)
    return true;
  if(!returnDue.empty() && returnDue.topTime()<=now)
    return true;
  if(!borderDue.empty() && borderDue.topTime()<=now)
    return true;
  if(!transitDue.empty() && transitDue.topTime()<=now)
    return true;
  return false;
  }

void ResidentDistrict::resyncMigrationStreams(Society::Time now) {
  if(streams.empty())
    return;
  migrationDue.clear();
  for(uint32_t si=0; si<streams.size(); ++si) {
    auto& st = streams[si];
    st.migrationDueHandle = DueHeap::InvalidHandle;
    if(st.nextAt<now) {
      const Society::Time offset = 1+Society::Time(nextRng(st.rngState)%uint64_t(std::max<Society::Time>(1,st.intervalSec)));
      st.nextAt = nextWindowStart(now+offset,st.minHour,st.maxHour);
      }
    if(st.nextAt!=std::numeric_limits<Society::Time>::max())
      st.migrationDueHandle = migrationDue.push(st.nextAt,si,si);
    }
  }

void ResidentDistrict::collectBorderDueRegions(Society::Time now, std::vector<uint8_t>& outFlags) const {
  if(!hasDueBorderWork(now))
    return;
  if(outFlags.size()<regions.size())
    outFlags.assign(regions.size(),0);
  const auto mark = [&](uint32_t regIdx) {
    if(regIdx<outFlags.size())
      outFlags[regIdx] = 1;
    };
  borderDue.forEachDue(now,16,[&](const DueHeap::Entry& e) {
    const auto loc = currentLocate(e.payload);
    if(!loc.inTransit)
      mark(loc.regionIndex);
    });
  transitDue.forEachDue(now,16,[&](const DueHeap::Entry& e) {
    if(auto it = inTransitById.find(e.payload); it!=inTransitById.end())
      mark(links[it->second.linkIndex].toRegion);
    });
  returnDue.forEachDue(now,16,[&](const DueHeap::Entry& e) {
    const auto loc = currentLocate(e.payload);
    if(!loc.inTransit)
      mark(loc.regionIndex);
    });
  migrationDue.forEachDue(now,8,[&](const DueHeap::Entry& e) {
    if(e.payload<streams.size())
      mark(streams[e.payload].fromRegion);
    });
  }

std::span<const uint32_t> ResidentDistrict::shortestLinkPathView(uint32_t fromRegion, uint32_t toRegion) const {
  if(fromRegion==toRegion)
    return {};
  const size_t n = regions.size();
  if(fromRegion>=n || toRegion>=n || links.empty() || linksFrom.size()!=n)
    return {};

  if(!linkPathCache)
    linkPathCache = std::make_unique<LinkPathCache>();
  auto& cache = *linkPathCache;
  if(cache.cachedRegionCount!=n || cache.cachedLinkCount!=links.size()) {
    cache.clear();
    cache.cachedRegionCount = n;
    cache.cachedLinkCount   = links.size();
    }

  const uint64_t key = LinkPathCache::packPair(fromRegion,toRegion);
  if(!cache.table.empty()) {
    const size_t mask = cache.table.size() - 1u;
    size_t idx = LinkPathCache::hashPair(key) & mask;
    for(;;) {
      const auto& slot = cache.table[idx];
      if(slot.key==LinkPathCache::EmptyKey)
        break;
      if(slot.key==key) {
        ++cache.hits;
        if(slot.len==0u)
          return {};
        return std::span<const uint32_t>(cache.storage.data() + slot.offset,slot.len);
        }
      idx = (idx + 1u) & mask;
      }
    }

  ++cache.misses;
  if(cache.dist.size()<n) {
    cache.dist.resize(n);
    cache.distStamp.resize(n,0u);
    cache.prevNode.resize(n,Society::NoNpc);
    cache.prevLink.resize(n,Society::NoNpc);
    }
  ++cache.stamp;
  if(cache.stamp==0u) {
    std::fill(cache.distStamp.begin(),cache.distStamp.end(),0u);
    cache.stamp = 1u;
    }
  const uint32_t curStamp = cache.stamp;

  constexpr uint64_t Inf = std::numeric_limits<uint64_t>::max();
  constexpr std::greater<LinkPathCache::HeapNode> heapCmp{};
  cache.distStamp[fromRegion] = curStamp;
  cache.dist[fromRegion]      = 0u;
  cache.heap.clear();
  cache.heap.push_back({0u,fromRegion});
  while(!cache.heap.empty()) {
    std::pop_heap(cache.heap.begin(),cache.heap.end(),heapCmp);
    const auto [d,u] = cache.heap.back();
    cache.heap.pop_back();
    if(d>cache.dist[u])
      continue;
    if(u==toRegion)
      break;
    for(uint32_t li:linksFrom[u]) {
      const auto& lk = links[li];
      const uint32_t v = lk.toRegion;
      if(v>=n)
        continue;
      const uint64_t cost = uint64_t(lk.transitSec)<Inf ? (uint64_t(lk.transitSec)+1u) : Inf;
      if(cost>=Inf-d)
        continue;
      const uint64_t nd = d+cost;
      const uint64_t curDist = (cache.distStamp[v]==curStamp) ? cache.dist[v] : Inf;
      if(nd<curDist) {
        cache.distStamp[v] = curStamp;
        cache.dist[v]      = nd;
        cache.prevNode[v]  = u;
        cache.prevLink[v]  = li;
        cache.heap.push_back({nd,v});
        std::push_heap(cache.heap.begin(),cache.heap.end(),heapCmp);
        }
      }
    }

  cache.tmpPath.clear();
  if(cache.distStamp[toRegion]==curStamp) {
    for(uint32_t cur=toRegion; cur!=fromRegion; cur=cache.prevNode[cur])
      cache.tmpPath.push_back(cache.prevLink[cur]);
    std::reverse(cache.tmpPath.begin(),cache.tmpPath.end());
    }

  const size_t pathLen = cache.tmpPath.size();
  if(cache.entryCount<cache.maxCachedPairs &&
     pathLen<=cache.maxStorageEntries &&
     cache.storage.size()<=cache.maxStorageEntries-pathLen) {
    if(cache.table.empty()) {
      cache.rehash(LinkPathCache::InitialCapacity);
      } else if((cache.entryCount+1u)*10u>cache.table.size()*7u) {
      cache.rehash(cache.table.size()*2u);
      }
    const uint32_t offset = uint32_t(cache.storage.size());
    if(pathLen>0u)
      cache.storage.insert(cache.storage.end(),cache.tmpPath.begin(),cache.tmpPath.end());
    const size_t mask = cache.table.size() - 1u;
    size_t idx = LinkPathCache::hashPair(key) & mask;
    while(cache.table[idx].key!=LinkPathCache::EmptyKey)
      idx = (idx + 1u) & mask;
    cache.table[idx] = {key,offset,uint32_t(pathLen)};
    ++cache.entryCount;
    if(pathLen==0u)
      return {};
    return std::span<const uint32_t>(cache.storage.data()+offset,pathLen);
    }

  if(pathLen==0u)
    return {};
  return std::span<const uint32_t>(cache.tmpPath.data(),pathLen);
  }

std::vector<uint32_t> ResidentDistrict::shortestLinkPath(uint32_t fromRegion, uint32_t toRegion) const {
  const auto view = shortestLinkPathView(fromRegion,toRegion);
  return std::vector<uint32_t>(view.begin(),view.end());
  }

bool ResidentDistrict::startTravel(const World& owner, uint32_t id,
                                   std::string_view targetRegionName, std::string_view targetPointName) {
  if(id>=totalResidents || isDeadResident(id))
    return false;
  auto itReg = regionByName.find(std::string(targetRegionName));
  if(itReg==regionByName.end())
    return false;
  const uint32_t targetRegIdx = itReg->second;
  uint32_t targetPt = Society::NoPoint;
  if(!targetPointName.empty()) {
    targetPt = regions[targetRegIdx]->tpl->findPointId(targetPointName);
    if(targetPt==Society::NoPoint)
      return false;
    }

  syncBgWave();
  waitAllPrepCopies();
  const Society::Time nowSec = owner.time().toInt()/1000;
  advance(nowSec);
  const bool ok = startTravelInternal(id,targetRegIdx,targetPt,nowSec,0,Society::NoNpc,true);
  if(ok)
    recomputeNextWake();
  return ok;
  }

bool ResidentDistrict::startTravelInternal(uint32_t id, uint32_t targetRegIdx, uint32_t targetPt,
                                           Society::Time nowSec, Society::Time dwellSec,
                                           uint32_t streamIdx, bool flushNow) {
  if(id>=totalResidents || targetRegIdx>=regions.size() || isDeadResident(id))
    return false;

  // The route is found before anything of the previous journey is touched: a refused order changes nothing.
  // A resident between two regions goes on from the one it arrives in.
  const auto loc = currentLocate(id);
  uint32_t fromReg = loc.regionIndex;
  if(loc.inTransit) {
    const auto itTr = inTransitById.find(id);
    if(itTr==inTransitById.end())
      return false;
    fromReg = links[itTr->second.linkIndex].toRegion;
    }
  std::vector<uint32_t> path;
  if(fromReg!=targetRegIdx) {
    const auto cachedPath = shortestLinkPathView(fromReg,targetRegIdx);
    if(cachedPath.empty())
      return false;
    path.assign(cachedPath.begin(),cachedPath.end());
    }
  cancelJourney(id);

  if(loc.inTransit) {
    activeJourneys[id] = {targetRegIdx,targetPt,std::move(path),0,dwellSec,streamIdx,
                          std::numeric_limits<Society::Time>::max()};
    return true;
    }

  Region& curR = *loc.region;
  waitRegionFront(curR);
  discardRegionPrepared(curR);
  auto& curTl = *curR.front;
  if(curTl.sim.s.now<nowSec)
    curTl.advance(nowSec);

  const uint32_t firstGoal = !path.empty()
    ? links[path[0]].fromPoint
    : (targetPt!=Society::NoPoint ? targetPt : curTl.sim.s.place[loc.slot]);

  uint32_t slot = loc.slot;
  if(!loc.guest && curR.tpl->countOf(slot)>1) {
    Society::Traveler tv;
    tv.residentId = id;
    tv.guild      = Society::npcGuild(curTl.sim,slot);
    tv.walkCmPerS = float(Society::npcWalkSpeed(curTl.sim,slot));
    tv.goalState  = curTl.sim.s.state[slot];
    tv.flags      = Society::npcPerson(curTl.sim,slot) ? Society::Guest::Person : 0;
    const uint32_t curPt = (curTl.sim.s.flags[slot]&Society::Moving)
      ? Society::location(curTl.sim,slot).from : curTl.sim.s.place[slot];
    slot = Society::importTraveler(curTl.sim,tv,curPt,firstGoal);
    curTl.updateLocation(slot);
    migrated[id] = {loc.regionIndex,slot,false};
    } else if(!path.empty() || targetPt!=Society::NoPoint) {
    Society::setTravelGoal(curTl.sim,slot,firstGoal);
    curTl.updateLocation(slot);
    }

  if(!path.empty() || targetPt!=Society::NoPoint) {
    const Society::Time due = bodies.contains(id)
      ? std::numeric_limits<Society::Time>::max()
      : ((curTl.sim.s.flags[slot]&Society::Moving)!=0 ? Society::Time(curTl.sim.s.arrive[slot]) : nowSec);
    activeJourneys[id] = {targetRegIdx,targetPt,std::move(path),0,dwellSec,streamIdx,
                          std::numeric_limits<Society::Time>::max()};
    updateBorderDue(id,due);
    }

  curR.due = curR.nextMassDeadline(nowSec);
  curR.refreshCache();
  syncRegionHeaps(curR);
  recomputeNextWake();
  if(flushNow)
    flushBorders(nowSec);
  return true;
  }

void ResidentDistrict::initMigrationStreams(const std::vector<RawMigrationRule>& rules, Society::Time now) {
  streams.clear();
  migrationDue.clear();
  if(rules.empty() || links.empty())
    return;

  for(size_t ri=0; ri<rules.size(); ++ri) {
    const auto& rule = rules[ri];
    if(rule.ratePerHour<=0.0)
      continue;
    std::vector<uint32_t> fromRegions;
    if(rule.from.empty() || rule.from=="*") {
      fromRegions.reserve(regions.size());
      for(uint32_t idx=0; idx<regions.size(); ++idx)
        if(!linksFrom[idx].empty())
          fromRegions.push_back(idx);
      } else {
      auto it = regionByName.find(rule.from);
      if(it==regionByName.end())
        throw std::runtime_error("society-regions: migration rule references unknown from region");
      fromRegions.push_back(it->second);
      }

    uint32_t fixedTarget = Society::NoNpc;
    uint32_t fixedPoint  = Society::NoPoint;
    if(!rule.to.empty() && rule.to!="*") {
      auto it = regionByName.find(rule.to);
      if(it==regionByName.end())
        throw std::runtime_error("society-regions: migration rule references unknown to region");
      fixedTarget = it->second;
      if(!rule.toPoint.empty()) {
        fixedPoint = regions[fixedTarget]->tpl->findPointId(rule.toPoint);
        if(fixedPoint==Society::NoPoint)
          throw std::runtime_error("society-regions: migration rule references unknown to_point");
        }
      }

    const Society::Time dwellMinSec = Society::Time(rule.dwellMin)*60;
    const Society::Time dwellMaxSec = Society::Time(std::max(rule.dwellMin,rule.dwellMax))*60;
    const uint8_t minHour = std::min<uint8_t>(rule.minHour,23);
    const uint8_t maxHour = std::min<uint8_t>(std::max<uint8_t>(rule.maxHour,1),24);
    const double maxAwayPct = std::clamp(rule.maxAwayPct,0.001,1.0);

    for(uint32_t fromIdx:fromRegions) {
      if(fixedTarget!=Society::NoNpc) {
        if(fixedTarget==fromIdx)
          continue;
        if(shortestLinkPathView(fromIdx,fixedTarget).empty())
          continue;
        } else if(linksFrom[fromIdx].empty()) {
        continue;
        }
      const size_t pop = regions[fromIdx]->size();
      if(pop==0)
        continue;
      const double perHour = double(pop)*rule.ratePerHour;
      if(perHour<=0.0)
        continue;
      const Society::Time interval = std::max<Society::Time>(1,Society::Time(std::llround(3600.0/perHour)));
      const uint32_t maxAway = std::max<uint32_t>(1,uint32_t(std::ceil(double(pop)*maxAwayPct)));

      MigrationStream st;
      st.fromRegion   = fromIdx;
      st.targetRegion = fixedTarget;
      st.targetPoint  = fixedPoint;
      st.prefix       = rule.prefix;
      st.intervalSec  = interval;
      st.dwellMinSec  = dwellMinSec;
      st.dwellMaxSec  = dwellMaxSec;
      st.minHour      = minHour;
      st.maxHour      = maxHour;
      st.maxAway      = maxAway;
      st.awayCount    = 0;
      st.rngState     = (uint64_t(regions[fromIdx]->seed)^0x517cc1b727220a95ull) ^
                        (uint64_t(ri+1)*0x9e3779b97f4a7c15ull) ^
                        (uint64_t(fromIdx+1)*0xbf58476d1ce4e5b9ull);
      // Stagger initial firing across [1, interval] so hundreds of regions never fire simultaneously.
      const Society::Time firstOffset = 1+Society::Time(nextRng(st.rngState)%uint64_t(std::max<Society::Time>(1,interval)));
      st.nextAt = nextWindowStart(now+firstOffset,st.minHour,st.maxHour);

      const uint32_t streamIdx = uint32_t(streams.size());
      streams.push_back(std::move(st));
      streams.back().migrationDueHandle = migrationDue.push(streams.back().nextAt,streamIdx,streamIdx);
      }
    }
  }

void ResidentDistrict::configureMigration(const World& owner, double ratePerHour, uint32_t dwellMin,
                                          uint32_t dwellMax, std::string_view prefix) {
  syncBgWave();
  waitAllPrepCopies();
  const Society::Time nowSec = owner.time().toInt()/1000;
  advance(nowSec);
  if(ratePerHour<=0.0) {
    streams.clear();
    migrationDue.clear();
    recomputeNextWake();
    return;
    }
  RawMigrationRule rule;
  rule.from        = "*";
  rule.to          = "*";
  rule.prefix      = std::string(prefix);
  rule.ratePerHour = ratePerHour;
  rule.dwellMin    = dwellMin;
  rule.dwellMax    = dwellMax>=dwellMin ? dwellMax : dwellMin;
  initMigrationStreams({rule},nowSec);
  recomputeNextWake();
  }

void ResidentDistrict::tickMigrations(Society::Time now, bool depart) {
  // Phase 1: Automatic returns home for visitors whose dwell time expired.
  std::vector<uint32_t> dueReturns;
  std::vector<std::pair<Society::Time,uint32_t>> deferredReturns;
  constexpr size_t MaxReturnsPerTick = 8;
  while(!returnDue.empty() && returnDue.topTime()<=now && dueReturns.size()<MaxReturnsPerTick) {
    const auto popped     = returnDue.pop();
    const auto retAt      = popped.due;
    const auto residentId = popped.payload;
    auto it = pendingReturns.find(residentId);
    if(it==pendingReturns.end())
      continue;
    it->second.returnDueHandle = DueHeap::InvalidHandle;
    if(it->second.returnAt!=retAt)
      continue;
    const auto loc = currentLocate(residentId);
    if(!loc.inTransit && loc.region && loc.region->isBusy()) {
      deferredReturns.push_back({retAt,residentId});
      continue;
      }
    dueReturns.push_back(residentId);
    }
  for(const auto& item:deferredReturns) {
    if(auto it = pendingReturns.find(item.second); it!=pendingReturns.end())
      it->second.returnDueHandle = returnDue.push(item.first,item.second,item.second);
    }

  for(uint32_t residentId:dueReturns) {
    auto it = pendingReturns.find(residentId);
    if(it==pendingReturns.end())
      continue;
    const ReturnEntry entry = it->second;
    if(isDeadResident(residentId)) {
      pendingReturns.erase(it);
      if(entry.streamIndex<streams.size() && streams[entry.streamIndex].awayCount>0)
        --streams[entry.streamIndex].awayCount;
      continue;
      }
    if(bodies.contains(residentId)) {
      // Keep live body near player undisturbed; retry after 60 game seconds.
      it->second.returnAt        = now+60;
      it->second.returnDueHandle = returnDue.push(it->second.returnAt,residentId,residentId);
      continue;
      }
    const auto loc = currentLocate(residentId);
    if(loc.inTransit) {
      pendingReturns.erase(it);
      continue;
      }
    if(loc.region && loc.region->inMassPrepWindow(now,regions.size())) {
      it->second.returnAt        = loc.region->due+1+Society::Time(residentId%60u);
      it->second.returnDueHandle = returnDue.push(it->second.returnAt,residentId,residentId);
      continue;
      }
    auto [homeR,homeLocal] = homeLocate(residentId);
    (void)homeLocal;
    if(loc.regionIndex==homeR->regionIndex) {
      pendingReturns.erase(it);
      if(entry.streamIndex<streams.size() && streams[entry.streamIndex].awayCount>0)
        --streams[entry.streamIndex].awayCount;
      continue;
      }
    pendingReturns.erase(it);
    if(startTravelInternal(residentId,homeR->regionIndex,Society::NoPoint,now,0,entry.streamIndex,false))
      ++totalAutoReturns;
    else if(entry.streamIndex<streams.size() && streams[entry.streamIndex].awayCount>0)
      --streams[entry.streamIndex].awayCount;
    }

  if(!depart)
    return;

  // Phase 2: Scheduled autonomous departures from migration streams (bounded per tick).
  constexpr size_t MaxStreamFiresPerTick = 4;
  size_t fired = 0;
  std::vector<std::pair<Society::Time,uint32_t>> deferredStreams;
  while(!migrationDue.empty() && migrationDue.topTime()<=now && fired<MaxStreamFiresPerTick) {
    const auto popped = migrationDue.pop();
    const auto dueAt  = popped.due;
    const auto sIdx   = popped.payload;
    if(sIdx>=streams.size())
      continue;
    auto& st = streams[sIdx];
    st.migrationDueHandle = DueHeap::InvalidHandle;
    if(st.nextAt!=dueAt)
      continue;

    const Society::Time activeAt = nextWindowStart(now,st.minHour,st.maxHour);
    if(activeAt>now) {
      st.nextAt             = activeAt+Society::Time(nextRng(st.rngState)%uint64_t(std::max<Society::Time>(1,st.intervalSec)));
      st.migrationDueHandle = migrationDue.push(st.nextAt,sIdx,sIdx);
      continue;
      }

    Region& fromR = *regions[st.fromRegion];
    if(fromR.isBusy()) {
      deferredStreams.push_back({dueAt,sIdx});
      if(deferredStreams.size()>=16)
        break;
      continue;
      }
    if(fromR.inMassPrepWindow(now,regions.size())) {
      st.nextAt             = fromR.due+1+Society::Time(nextRng(st.rngState)%uint64_t(std::max<Society::Time>(60,st.intervalSec)));
      st.migrationDueHandle = migrationDue.push(st.nextAt,sIdx,sIdx);
      continue;
      }

    ++fired;
    if(st.awayCount<st.maxAway) {
      uint32_t targetReg = st.targetRegion;
      if(targetReg==Society::NoNpc) {
        const auto& outLinks = linksFrom[st.fromRegion];
        if(!outLinks.empty()) {
          const size_t startOff = size_t(nextRng(st.rngState)%uint64_t(outLinks.size()));
          for(size_t k=0; k<outLinks.size(); ++k) {
            const uint32_t cand = links[outLinks[(startOff+k)%outLinks.size()]].toRegion;
            if(cand!=st.fromRegion) {
              targetReg = cand;
              if(!regions[cand]->inMassPrepWindow(now,regions.size()))
                break;
              }
            }
          }
        }

      if(targetReg!=Society::NoNpc && targetReg!=st.fromRegion) {
        const size_t pop = fromR.size();
        uint32_t chosenId = Society::NoNpc;
        constexpr size_t MaxPickAttempts = 8;
        for(size_t attempt=0; attempt<MaxPickAttempts && pop>0; ++attempt) {
          const uint32_t localId = uint32_t(nextRng(st.rngState)%uint64_t(pop));
          const uint32_t globalId = fromR.idOffset+localId;
          if(isDeadResident(globalId) || bodies.contains(globalId) ||
             migrated.contains(globalId) || activeJourneys.contains(globalId) ||
             pendingReturns.contains(globalId))
            continue;
          const uint32_t clock = fromR.tpl->clockOf(localId);
          if(fromR.tpl->data.npcs.person[clock]==0)
            continue;
          if(!st.prefix.empty()) {
            const auto key = fromR.tpl->baseKey(localId);
            if(key.find(st.prefix)==std::string_view::npos)
              continue;
            }
          chosenId = globalId;
          break;
          }
        if(chosenId!=Society::NoNpc) {
          Society::Time dwellSec = st.dwellMinSec;
          if(st.dwellMaxSec>st.dwellMinSec)
            dwellSec += Society::Time(nextRng(st.rngState)%uint64_t(st.dwellMaxSec-st.dwellMinSec+1));
          if(startTravelInternal(chosenId,targetReg,st.targetPoint,now,dwellSec,sIdx,false)) {
            ++st.awayCount;
            ++totalAutoDepartures;
            }
          }
        }
      }

    const Society::Time nextStep = jitterInterval(st.intervalSec,st.rngState);
    st.nextAt             = nextWindowStart(now+nextStep,st.minHour,st.maxHour);
    st.migrationDueHandle = migrationDue.push(st.nextAt,sIdx,sIdx);
    }
  for(const auto& item:deferredStreams) {
    if(item.second<streams.size())
      streams[item.second].migrationDueHandle = migrationDue.push(item.first,item.second,item.second);
    }
  }

// The clock went from `from` to `now` at once. Who is on a journey, awaited home or between two regions goes on in the
// meantime: every border, arrival and return happens at its own time and in order, as with a ticking clock. New
// departures of the streams are not made up for (resyncMigrationStreams).
void ResidentDistrict::replayTravel(Society::Time from, Society::Time now) {
  const auto nextEvent = [&] {
    Society::Time t = std::numeric_limits<Society::Time>::max();
    for(const auto* heap:{&borderDue,&transitDue,&returnDue})
      if(!heap->empty())
        t = std::min(t,heap->topTime());
    return t;
    };
  if(nextEvent()>=now)
    return;
  syncBgWave();
  waitAllPrepCopies();

  std::vector<uint8_t> involved;
  for(Society::Time next=nextEvent(); next<now; next=nextEvent()) {
    const Society::Time t = std::max(next,from);
    std::fill(involved.begin(),involved.end(),uint8_t(0));
    collectBorderDueRegions(t,involved);
    for(uint32_t ri=0; ri<involved.size(); ++ri) {
      if(involved[ri]==0)
        continue;
      Region& r = *regions[ri];
      discardRegionPrepared(r);
      while(r.due<=t) { // the mass shifts on the way, as the ticks publish them: a stream's resident waits them out
        if(r.front->sim.s.now<r.due)
          r.front->advance(r.due);
        r.front->collectMassArrivals();
        r.due = r.nextMassDeadline(r.due);
        }
      r.refreshCache();
      syncRegionHeaps(r);
      }
    flushBorders(t,false);
    }
  }

void ResidentDistrict::flushBorders(Society::Time now, bool depart) {
  if(!hasDueBorderWork(now))
    return;

  const auto start = Clock::now();
  tickMigrations(now,depart);

  struct ReadyDeparture {
    Society::Time tCross;
    uint32_t      residentId;
    uint32_t      linkIndex;
    };

  std::vector<uint32_t> dirtyRegions;
  std::vector<uint8_t>  dirtyMark(regions.size(),0);
  const auto markDirty = [&](uint32_t regIdx) {
    if(regIdx<dirtyMark.size() && !dirtyMark[regIdx]) {
      dirtyMark[regIdx] = 1;
      dirtyRegions.push_back(regIdx);
      }
    };
  const auto flushDirty = [&]() {
    for(uint32_t regIdx:dirtyRegions) {
      dirtyMark[regIdx] = 0;
      Region& r = *regions[regIdx];
      r.due = r.nextMassDeadline(now);
      r.refreshCache();
      syncRegionHeaps(r);
      }
    dirtyRegions.clear();
    };

  constexpr size_t MaxAutoOpsPerTick = 8;
  size_t autoOps = 0;

  const size_t maxRounds = std::min<size_t>(regions.size()+2,16);
  for(size_t round=0; round<maxRounds; ++round) {
    bool progressed = false;

    // Phase A: Pop ONLY active journeys whose expected border arrival is <= now.
    std::vector<ReadyDeparture> departures;
    std::vector<uint32_t> finished;
    std::vector<std::pair<uint32_t,Society::Time>> reschedules;
    std::vector<std::pair<Society::Time,uint32_t>> deferredBorders;
    while(!borderDue.empty() && borderDue.topTime()<=now) {
      const auto& frontEntry = borderDue.top();
      const auto dueAt      = frontEntry.due;
      const auto residentId = frontEntry.payload;
      auto itPlan = activeJourneys.find(residentId);
      const bool isAuto = (itPlan!=activeJourneys.end() && itPlan->second.streamIndex!=Society::NoNpc);
      if(isAuto && autoOps>=MaxAutoOpsPerTick)
        break;
      borderDue.pop();
      if(itPlan==activeJourneys.end())
        continue;
      itPlan->second.borderDueHandle = DueHeap::InvalidHandle;
      if(itPlan->second.borderDueAt!=dueAt)
        continue;
      const auto loc = currentLocate(residentId);
      if(isAuto && !loc.inTransit && loc.region && loc.region->isBusy()) {
        deferredBorders.push_back({dueAt,residentId});
        if(deferredBorders.size()>=16)
          break;
        continue;
        }
      itPlan->second.borderDueAt = std::numeric_limits<Society::Time>::max();
      if(bodies.contains(residentId))
        continue; // Seamless near-player crossing: resumed on dematerializeResident.
      if(loc.inTransit || !loc.region)
        continue;
      waitRegionFront(*loc.region);
      auto& tl = *loc.region->front;
      if(tl.sim.s.now<now) {
        tl.advance(now);
        markDirty(loc.regionIndex);
        }
      const auto& sim = tl.sim;
      const auto& plan = itPlan->second;
      if(plan.nextHop>=plan.linkPath.size()) {
        if((sim.s.flags[loc.slot]&Society::Moving)==0)
          finished.push_back(residentId);
        else
          reschedules.push_back({residentId,std::max<Society::Time>(now+1,Society::Time(sim.s.arrive[loc.slot]))});
        continue;
        }
      const uint32_t linkIdx = plan.linkPath[plan.nextHop];
      const auto& lk = links[linkIdx];
      if(loc.regionIndex!=lk.fromRegion)
        continue;
      if(sim.s.place[loc.slot]==lk.fromPoint && (sim.s.flags[loc.slot]&Society::Moving)==0) {
        // Pure game-time PrepPool protection for autonomous border exports.
        if(plan.streamIndex!=Society::NoNpc && loc.region->inMassPrepWindow(now,regions.size()))
          reschedules.push_back({residentId,loc.region->due+1+Society::Time(residentId%60u)});
        else {
          departures.push_back({now,residentId,linkIdx});
          if(plan.streamIndex!=Society::NoNpc)
            ++autoOps;
          }
        } else {
        const Society::Time nextCheck = (sim.s.flags[loc.slot]&Society::Moving)!=0
          ? std::max<Society::Time>(now+1,Society::Time(sim.s.arrive[loc.slot]))
          : now+1;
        reschedules.push_back({residentId,nextCheck});
        }
      }

    for(const auto& item:deferredBorders) {
      if(auto itPlan = activeJourneys.find(item.second); itPlan!=activeJourneys.end())
        itPlan->second.borderDueHandle = borderDue.push(item.first,item.second,item.second);
      }

    for(const auto& [id,nextDue]:reschedules)
      updateBorderDue(id,nextDue);

    for(uint32_t id:finished) {
      auto itPlan = activeJourneys.find(id);
      if(itPlan==activeJourneys.end())
        continue;
      const auto dwellSec  = itPlan->second.returnDwellSec;
      const auto streamIdx = itPlan->second.streamIndex;
      activeJourneys.erase(itPlan);
      auto [homeR,homeLocal] = homeLocate(id);
      (void)homeLocal;
      const auto loc = currentLocate(id);
      if(loc.regionIndex!=homeR->regionIndex && dwellSec>0) {
        const Society::Time retAt = now+dwellSec;
        if(auto itOld = pendingReturns.find(id); itOld!=pendingReturns.end() && itOld->second.returnDueHandle!=DueHeap::InvalidHandle)
          returnDue.erase(itOld->second.returnDueHandle);
        const uint32_t rh = returnDue.push(retAt,id,id);
        pendingReturns[id] = {retAt,streamIdx,rh};
        } else if(loc.regionIndex==homeR->regionIndex && streamIdx<streams.size() && streams[streamIdx].awayCount>0) {
        --streams[streamIdx].awayCount;
        }
      }

    std::sort(departures.begin(),departures.end(),[](const ReadyDeparture& a, const ReadyDeparture& b) {
      return a.tCross!=b.tCross ? a.tCross<b.tCross : a.residentId<b.residentId;
      });
    for(const auto& dep:departures) {
      const auto loc = currentLocate(dep.residentId);
      if(loc.inTransit || bodies.contains(dep.residentId) || !loc.region)
        continue;
      Region& fromR = *loc.region;
      waitRegionFront(fromR);
      discardRegionPrepared(fromR);
      auto& fromTl = *fromR.front;
      if(fromTl.sim.s.now<now)
        fromTl.advance(now);
      Society::Traveler tv = Society::exportTraveler(fromTl.sim,loc.slot,dep.residentId);
      fromTl.updateLocation(loc.slot);
      markDirty(loc.regionIndex);
      const auto& lk = links[dep.linkIndex];
      const Society::Time arriveAt = dep.tCross+lk.transitSec;
      migrated[dep.residentId] = {lk.toRegion,Society::NoNpc,true};
      if(auto itOld = inTransitById.find(dep.residentId); itOld!=inTransitById.end() && itOld->second.transitDueHandle!=DueHeap::InvalidHandle)
        transitDue.erase(itOld->second.transitDueHandle);
      const uint32_t th = transitDue.push(arriveAt,dep.residentId,dep.residentId);
      inTransitById[dep.residentId] = {arriveAt,dep.residentId,dep.linkIndex,std::move(tv),th};
      if(auto it = activeJourneys.find(dep.residentId); it!=activeJourneys.end())
        ++it->second.nextHop;
      progressed = true;
      }

    // Phase B: Pop ONLY in-transit travelers whose arriveAt <= now.
    std::vector<uint32_t> arrivingIds;
    std::vector<std::pair<Society::Time,uint32_t>> deferredTransits;
    while(!transitDue.empty() && transitDue.topTime()<=now) {
      const auto& frontEntry = transitDue.top();
      const auto arrAt      = frontEntry.due;
      const auto residentId = frontEntry.payload;
      const auto itPlanCheck = activeJourneys.find(residentId);
      const bool autonomous = (itPlanCheck!=activeJourneys.end() && itPlanCheck->second.streamIndex!=Society::NoNpc);
      if(autonomous && autoOps>=MaxAutoOpsPerTick)
        break;
      transitDue.pop();
      auto itTr = inTransitById.find(residentId);
      if(itTr==inTransitById.end())
        continue;
      itTr->second.transitDueHandle = DueHeap::InvalidHandle;
      if(itTr->second.arriveAt!=arrAt)
        continue;
      const auto& lk = links[itTr->second.linkIndex];
      if(autonomous && regions[lk.toRegion]->isBusy()) {
        deferredTransits.push_back({arrAt,residentId});
        if(deferredTransits.size()>=16)
          break;
        continue;
        }
      if(autonomous && regions[lk.toRegion]->inMassPrepWindow(now,regions.size())) {
        itTr->second.arriveAt         = regions[lk.toRegion]->due+1+Society::Time(residentId%60u);
        itTr->second.transitDueHandle = transitDue.push(itTr->second.arriveAt,residentId,residentId);
        continue;
        }
      arrivingIds.push_back(residentId);
      if(autonomous)
        ++autoOps;
      }
    for(const auto& item:deferredTransits) {
      if(auto itTr = inTransitById.find(item.second); itTr!=inTransitById.end())
        itTr->second.transitDueHandle = transitDue.push(item.first,item.second,item.second);
      }

    if(!arrivingIds.empty()) {
      for(uint32_t residentId:arrivingIds) {
        auto itTr = inTransitById.find(residentId);
        if(itTr==inTransitById.end())
          continue;
        TransitEntry entry = std::move(itTr->second);
        inTransitById.erase(itTr);

        const auto& lk = links[entry.linkIndex];
        Region& toR = *regions[lk.toRegion];
        waitRegionFront(toR);
        discardRegionPrepared(toR);
        auto& toTl = *toR.front;
        if(toTl.sim.s.now<now)
          toTl.advance(now);

        uint32_t nextGoal = Society::NoPoint;
        auto itPlan = activeJourneys.find(entry.residentId);
        if(itPlan!=activeJourneys.end()) {
          if(itPlan->second.nextHop<itPlan->second.linkPath.size())
            nextGoal = links[itPlan->second.linkPath[itPlan->second.nextHop]].fromPoint; else
            nextGoal = itPlan->second.targetPoint;
          }

        auto [homeR,homeLocal] = homeLocate(entry.residentId);
        const bool isHome = (homeR==&toR);
        const uint32_t homeClock = homeR->tpl->clockOf(homeLocal);
        uint32_t landedSlot = Society::NoNpc;
        if(isHome && homeR->tpl->countOf(homeClock)==1) {
          Society::returnHome(toTl.sim,homeClock,entry.traveler,lk.toPoint);
          if(nextGoal!=Society::NoPoint)
            Society::setTravelGoal(toTl.sim,homeClock,nextGoal);
          toTl.updateLocation(homeClock);
          migrated.erase(entry.residentId);
          landedSlot = homeClock;
          } else if(isHome && homeR->tpl->countOf(homeClock)>1 && nextGoal==Society::NoPoint) {
          migrated.erase(entry.residentId);
          landedSlot = homeClock;
          } else {
          const uint32_t goalPt = nextGoal!=Society::NoPoint ? nextGoal : lk.toPoint;
          const uint32_t guestSlot = Society::importTraveler(toTl.sim,entry.traveler,lk.toPoint,goalPt);
          toTl.updateLocation(guestSlot);
          migrated[entry.residentId] = {lk.toRegion,guestSlot,false};
          landedSlot = guestSlot;
          }

        ++totalMigrations;
        markDirty(lk.toRegion);

        if(itPlan!=activeJourneys.end()) {
          const bool hasMoreHops = itPlan->second.nextHop<itPlan->second.linkPath.size();
          if(!hasMoreHops && nextGoal==Society::NoPoint) {
            const auto dwellSec  = itPlan->second.returnDwellSec;
            const auto streamIdx = itPlan->second.streamIndex;
            activeJourneys.erase(itPlan);
            if(!isHome && dwellSec>0) {
              const Society::Time retAt = now+dwellSec;
              if(auto itOld = pendingReturns.find(entry.residentId); itOld!=pendingReturns.end() && itOld->second.returnDueHandle!=DueHeap::InvalidHandle)
                returnDue.erase(itOld->second.returnDueHandle);
              const uint32_t rh = returnDue.push(retAt,entry.residentId,entry.residentId);
              pendingReturns[entry.residentId] = {retAt,streamIdx,rh};
              } else if(isHome && streamIdx<streams.size() && streams[streamIdx].awayCount>0) {
              --streams[streamIdx].awayCount;
              }
            } else if(landedSlot!=Society::NoNpc) {
            const Society::Time nextDue = (toTl.sim.s.flags[landedSlot]&Society::Moving)!=0
              ? Society::Time(toTl.sim.s.arrive[landedSlot])
              : now;
            updateBorderDue(entry.residentId,nextDue);
            }
          }
        progressed = true;
        }
      }

    flushDirty();
    if(!progressed)
      break;
    }

  const uint64_t elapsed = nsSince(start);
  last.borderNs      = elapsed;
  last.maxBorderNs   = std::max(last.maxBorderNs,elapsed);
  last.totalBorderNs += elapsed;
  }

void ResidentDistrict::saveTravel(Serialize& out, bool socialTransit) const {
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
    if(socialTransit)
      out.write(Society::serializeTravelerSocial(tv));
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
  }

void ResidentDistrict::loadTravel(Serialize& in, bool socialTransit) {
  invalidateLinkPathCache();
  uint32_t linkCount = 0;
  in.read(linkCount);
  links.resize(linkCount);
  for(uint32_t k=0; k<linkCount; ++k) {
    uint64_t transitSec = 0;
    auto& lk = links[k];
    in.read(lk.fromRegion,lk.fromPoint,lk.toRegion,lk.toPoint,transitSec);
    lk.transitSec = Society::Time(transitSec);
    if(lk.fromRegion>=regions.size() || lk.toRegion>=regions.size())
      throw std::runtime_error("invalid border link in checkpoint");
    }
  uint64_t migTotal = 0;
  uint32_t migCount = 0;
  in.read(migTotal,migCount);
  totalMigrations = size_t(migTotal);
  for(uint32_t k=0; k<migCount; ++k) {
    uint32_t id = 0;
    MigratedLoc loc;
    in.read(id,loc.region,loc.slot,loc.inTransit);
    if(id>=totalResidents || loc.region>=regions.size())
      throw std::runtime_error("invalid migrated resident in checkpoint");
    migrated[id] = loc;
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
    uint64_t dwell = 0;
    in.read(dwell,plan.streamIndex);
    plan.returnDwellSec = Society::Time(dwell);
    activeJourneys[id] = std::move(plan);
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
    if(socialTransit) {
      std::string payload;
      in.read(payload);
      Society::deserializeTravelerSocial(tv,payload);
      }
    if(tr.linkIndex>=links.size())
      throw std::runtime_error("invalid transit link in checkpoint");
    inTransitById[tr.residentId] = std::move(tr);
    }
  uint64_t autoDep = 0, autoRet = 0;
  uint32_t retCount = 0;
  in.read(autoDep,autoRet,retCount);
  totalAutoDepartures = size_t(autoDep);
  totalAutoReturns    = size_t(autoRet);
  for(uint32_t k=0; k<retCount; ++k) {
    uint32_t id = 0, streamIdx = Society::NoNpc;
    uint64_t retAt = 0;
    in.read(id,retAt,streamIdx);
    pendingReturns[id] = {Society::Time(retAt),streamIdx};
    }
  uint32_t streamCount = 0;
  in.read(streamCount);
  streams.resize(streamCount);
  for(uint32_t k=0; k<streamCount; ++k) {
    auto& st = streams[k];
    uint64_t intSec = 0, dMin = 0, dMax = 0, nextAt = 0;
    in.read(st.fromRegion,st.targetRegion,st.targetPoint,st.prefix,
            intSec,dMin,dMax,st.minHour,st.maxHour,st.maxAway,st.awayCount,nextAt,st.rngState);
    st.intervalSec = Society::Time(intSec);
    st.dwellMinSec = Society::Time(dMin);
    st.dwellMaxSec = Society::Time(dMax);
    st.nextAt      = Society::Time(nextAt);
    if(st.fromRegion>=regions.size())
      throw std::runtime_error("invalid migration stream in checkpoint");
    }
  }
