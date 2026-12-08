#include "residentdistrict_internal.h"

#include "frameprofile.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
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

std::vector<uint32_t> ResidentDistrict::shortestLinkPath(uint32_t fromRegion, uint32_t toRegion) const {
  if(fromRegion==toRegion)
    return {};
  const size_t n = regions.size();
  if(fromRegion>=n || toRegion>=n || links.empty() || linksFrom.size()!=n)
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
    const auto [d,u] = pq.top();
    pq.pop();
    if(d>dist[u])
      continue;
    if(u==toRegion)
      break;
    for(uint32_t li:linksFrom[u]) {
      const auto& lk = links[li];
      const uint64_t cost = uint64_t(lk.transitSec)+1;
      if(d+cost<dist[lk.toRegion]) {
        dist[lk.toRegion]     = d+cost;
        prevNode[lk.toRegion] = u;
        prevLink[lk.toRegion] = li;
        pq.push({d+cost,lk.toRegion});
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

  // Clear any pending autonomous return if a new journey is starting.
  if(auto itRet = pendingReturns.find(id); itRet!=pendingReturns.end()) {
    if(itRet->second.returnDueHandle!=DueHeap::InvalidHandle)
      returnDue.erase(itRet->second.returnDueHandle);
    if(streamIdx==Society::NoNpc && itRet->second.streamIndex<streams.size() &&
       streams[itRet->second.streamIndex].awayCount>0)
      --streams[itRet->second.streamIndex].awayCount;
    pendingReturns.erase(itRet);
    }

  // Clear any previous borderDue entry before replacing the journey plan.
  if(auto itOld = activeJourneys.find(id); itOld!=activeJourneys.end()) {
    if(itOld->second.borderDueHandle!=DueHeap::InvalidHandle) {
      borderDue.erase(itOld->second.borderDueHandle);
      itOld->second.borderDueHandle = DueHeap::InvalidHandle;
      }
    itOld->second.borderDueAt = std::numeric_limits<Society::Time>::max();
    }

  auto loc = currentLocate(id);
  if(loc.inTransit) {
    auto itTr = inTransitById.find(id);
    if(itTr==inTransitById.end())
      return false;
    const uint32_t landingReg = links[itTr->second.linkIndex].toRegion;
    std::vector<uint32_t> path;
    if(landingReg!=targetRegIdx) {
      path = shortestLinkPath(landingReg,targetRegIdx);
      if(path.empty())
        return false;
      }
    activeJourneys[id] = {targetRegIdx,targetPt,std::move(path),0,dwellSec,streamIdx,
                          std::numeric_limits<Society::Time>::max()};
    return true;
    }

  std::vector<uint32_t> path;
  if(loc.regionIndex!=targetRegIdx) {
    path = shortestLinkPath(loc.regionIndex,targetRegIdx);
    if(path.empty())
      return false;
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
    } else {
    activeJourneys.erase(id);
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
        if(shortestLinkPath(fromIdx,fixedTarget).empty())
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

void ResidentDistrict::tickMigrations(Society::Time now) {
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

void ResidentDistrict::flushBorders(Society::Time now) {
  if(!hasDueBorderWork(now))
    return;

  const auto start = Clock::now();
  tickMigrations(now);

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
