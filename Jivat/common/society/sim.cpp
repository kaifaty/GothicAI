#include "core.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Society {

namespace {

// The length of each step as length() sums it: the edge's integer length on the waynet, the straight segment
// between a freepoint and its near_waypoint.
void populateRouteLengths(const World& w, Paths::CachedRoute& out) {
  out.stepCm.clear();
  out.totalCm = 0;
  if(out.points.size()<2)
    return;
  const auto step = [&](uint32_t u, uint32_t v) -> int32_t {
    if(w.points.free[u] || w.points.free[v])
      return w.points.free[u] ? w.points.graphCm[u] : w.points.graphCm[v];
    for(uint32_t k=w.edgeBegin[u]; k<w.edgeBegin[u+1]; ++k)
      if(w.edgeTo[k]==v)
        return w.edgeCm[k];
    return 0;
    };
  out.stepCm.reserve(out.points.size()-1);
  for(size_t i=1; i<out.points.size(); ++i) {
    const int32_t cm = step(out.points[i-1],out.points[i]);
    out.stepCm.push_back(cm);
    out.totalCm += int64_t(cm);
    }
  }

Paths::Sample sampleCachedRoute(const World& w, const Paths::CachedRoute& r,
                                uint32_t from, uint32_t to, double fraction) {
  if(r.points.size()<2)
    return {w.points.pos[from],from,from};
  double left = std::clamp(fraction,0.0,1.0)*double(r.totalCm);
  for(size_t i=1; i<r.points.size(); ++i) {
    const double l = double(r.stepCm[i-1]);
    if(left<=l || i+1==r.points.size()) {
      const double f = l>0 ? std::clamp(left/l,0.0,1.0) : 1.0;
      const auto& a = w.points.pos[r.points[i-1]];
      const auto& b = w.points.pos[r.points[i]];
      return {{float(a[0]+(b[0]-a[0])*f),float(a[1]+(b[1]-a[1])*f),float(a[2]+(b[2]-a[2])*f)},
              r.points[i-1],r.points[i]};
      }
    left -= l;
    }
  return {w.points.pos[to],to,to};
  }

}

// --- Paths -------------------------------------------------------------------------------------------------

Paths::Paths(const World& w)
  : world(&w), previous(w.points.size(),NoPoint), dist(w.points.size(),0), stamp(w.points.size(),0) {
  }

int64_t Paths::length(uint32_t from, uint32_t to) {
  if(from==to)
    return 0;
  const auto& p = world->points;
  const uint32_t a = p.graph[from], b = p.graph[to];
  if(p.component[from]!=p.component[to])
    return -1;
  const int64_t ends = int64_t(p.graphCm[from])+p.graphCm[to];
  if(a==b)
    return ends;
  // The waynet is symmetric (the export's contract checks it): one entry per unordered pair.
  const uint64_t key = a<b ? ((uint64_t(a)<<32) | b) : ((uint64_t(b)<<32) | a);
  auto it = cache.find(key);
  if(it==cache.end())
    it = cache.emplace(key,search(a,b)).first;
  return it->second<0 ? -1 : ends+it->second;
  }

const Paths::CachedRoute& Paths::routeEntry(uint32_t from, uint32_t to) {
  const uint64_t key = (uint64_t(from)<<32) | to;
  if(auto it = routes.find(key); it!=routes.end())
    return it->second;
  auto& entry = routes[key];
  auto& ret   = entry.points;
  const auto& p = world->points;
  if(from==to) {
    ret.push_back(from);
    return entry;
    }
  if(p.component[from]!=p.component[to])
    return entry;
  ret.push_back(from);
  const uint32_t a = p.graph[from], b = p.graph[to];
  if(a!=b) {
    walk.clear();
    search(a,b,&walk);
    for(auto q:walk)
      if(q!=ret.back())
        ret.push_back(q);
    } else if(a!=from) {
    ret.push_back(a);
    }
  if(ret.back()!=to)
    ret.push_back(to);
  populateRouteLengths(*world,entry);
  return entry;
  }

const std::vector<uint32_t>& Paths::route(uint32_t from, uint32_t to) {
  return routeEntry(from,to).points;
  }

Paths::Sample Paths::sample(uint32_t from, uint32_t to, double fraction) {
  return sampleCachedRoute(*world,routeEntry(from,to),from,to,fraction);
  }

int64_t Paths::search(uint32_t from, uint32_t to, std::vector<uint32_t>* points) {
  ++searchCount;
  if(++round==0) {
    std::fill(stamp.begin(),stamp.end(),0u);
    round = 1;
    }
  const auto later = [](const std::pair<int64_t,uint32_t>& x, const std::pair<int64_t,uint32_t>& y) { return x>y; };
  heap.clear();
  dist[from]     = 0;
  stamp[from]    = round;
  previous[from] = NoPoint;
  heap.emplace_back(0,from);
  const auto& w = *world;
  while(!heap.empty()) {
    std::pop_heap(heap.begin(),heap.end(),later);
    const auto [d,u] = heap.back();
    heap.pop_back();
    if(d!=dist[u])
      continue;
    if(u==to) {
      if(points!=nullptr) {
        points->clear();
        for(uint32_t q=to; q!=NoPoint; q=previous[q])
          points->push_back(q);
        std::reverse(points->begin(),points->end());
        }
      return d;
      }
    for(uint32_t k=w.edgeBegin[u]; k<w.edgeBegin[u+1]; ++k) {
      const uint32_t v  = w.edgeTo[k];
      const int64_t  nd = d+w.edgeCm[k];
      if(stamp[v]!=round || nd<dist[v]) {
        stamp[v]    = round;
        dist[v]     = nd;
        previous[v] = u;
        heap.emplace_back(nd,v);
        std::push_heap(heap.begin(),heap.end(),later);
        }
      }
    }
  return -1;
  }

// --- SharedCaches: thread-safe waynet & nearby caches shared across regions ---------------------------------

SharedCaches::SharedCaches(const World& w) : world(&w) {
  static std::atomic<uint64_t> nextCacheId{1};
  cacheId = nextCacheId.fetch_add(1,std::memory_order_relaxed);
  if(w.config.decisions.loaded && w.clockRate>0) {
    nearbyLists.resize(w.points.size());
    nearbyDone = std::make_unique<std::atomic<uint8_t>[]>(w.points.size());
    for(size_t i=0; i<w.points.size(); ++i)
      nearbyDone[i].store(0,std::memory_order_relaxed);
    const auto& d = w.config.decisions;
    const double cm = double(std::max(d.travelLimit,d.horizon)+1)*w.deciderWalk/w.clockRate;
    reach = int64_t(std::ceil(cm))+100;
    }
  }

int64_t SharedCaches::search(uint32_t from, uint32_t to, std::vector<uint32_t>* points) const {
  struct Scratch {
    std::vector<uint32_t> previous, stamp;
    std::vector<int64_t>  dist;
    std::vector<std::pair<int64_t,uint32_t>> heap;
    uint32_t round = 0;
    };
  thread_local Scratch sc;
  const auto& w = *world;
  const size_t n = w.points.size();
  if(sc.stamp.size()!=n) {
    sc.previous.assign(n,NoPoint);
    sc.dist.assign(n,0);
    sc.stamp.assign(n,0);
    sc.round = 0;
    }
  if(++sc.round==0) {
    std::fill(sc.stamp.begin(),sc.stamp.end(),0u);
    sc.round = 1;
    }
  const auto later = [](const std::pair<int64_t,uint32_t>& x, const std::pair<int64_t,uint32_t>& y) { return x>y; };
  sc.heap.clear();
  sc.dist[from]     = 0;
  sc.stamp[from]    = sc.round;
  sc.previous[from] = NoPoint;
  sc.heap.emplace_back(0,from);
  while(!sc.heap.empty()) {
    std::pop_heap(sc.heap.begin(),sc.heap.end(),later);
    const auto [d,u] = sc.heap.back();
    sc.heap.pop_back();
    if(d!=sc.dist[u])
      continue;
    if(u==to) {
      if(points!=nullptr) {
        points->clear();
        for(uint32_t q=to; q!=NoPoint; q=sc.previous[q])
          points->push_back(q);
        std::reverse(points->begin(),points->end());
        }
      return d;
      }
    for(uint32_t k=w.edgeBegin[u]; k<w.edgeBegin[u+1]; ++k) {
      const uint32_t v  = w.edgeTo[k];
      const int64_t  nd = d+w.edgeCm[k];
      if(sc.stamp[v]!=sc.round || nd<sc.dist[v]) {
        sc.stamp[v]    = sc.round;
        sc.dist[v]     = nd;
        sc.previous[v] = u;
        sc.heap.emplace_back(nd,v);
        std::push_heap(sc.heap.begin(),sc.heap.end(),later);
        }
      }
    }
  return -1;
  }

int64_t SharedCaches::length(uint32_t from, uint32_t to) {
  if(from==to)
    return 0;
  const auto& p = world->points;
  const uint32_t a = p.graph[from], b = p.graph[to];
  if(p.component[from]!=p.component[to])
    return -1;
  const int64_t ends = int64_t(p.graphCm[from])+p.graphCm[to];
  if(a==b)
    return ends;
  const uint64_t key = a<b ? ((uint64_t(a)<<32) | b) : ((uint64_t(b)<<32) | a);
  struct LenSlot { uint64_t owner = 0, key = 0; int64_t dist = 0; };
  constexpr size_t L1Size = 8192;
  thread_local std::vector<LenSlot> l1;
  if(l1.empty())
    l1.resize(L1Size);
  const size_t slot = size_t((key*0x9e3779b97f4a7c15ull)>>51) & (L1Size-1);
  if(l1[slot].owner==cacheId && l1[slot].key==key)
    return l1[slot].dist<0 ? -1 : ends+l1[slot].dist;
  {
    std::shared_lock lock(lengthMu);
    if(auto it = lengthCache.find(key); it!=lengthCache.end()) {
      l1[slot] = {cacheId,key,it->second};
      return it->second<0 ? -1 : ends+it->second;
      }
  }
  const int64_t d = search(a,b);
  {
    std::unique_lock lock(lengthMu);
    lengthCache.emplace(key,d);
  }
  l1[slot] = {cacheId,key,d};
  return d<0 ? -1 : ends+d;
  }

const Paths::CachedRoute& SharedCaches::routeEntry(uint32_t from, uint32_t to) {
  const uint64_t key = (uint64_t(from)<<32) | to;
  struct RouteSlot { uint64_t owner = 0, key = 0; const Paths::CachedRoute* entry = nullptr; };
  constexpr size_t L1Size = 2048;
  thread_local std::vector<RouteSlot> l1;
  if(l1.empty())
    l1.resize(L1Size);
  const size_t slot = size_t((key*0x9e3779b97f4a7c15ull)>>53) & (L1Size-1);
  if(l1[slot].owner==cacheId && l1[slot].key==key)
    return *l1[slot].entry;
  {
    std::shared_lock lock(routeMu);
    if(auto it = routeCache.find(key); it!=routeCache.end()) {
      l1[slot] = {cacheId,key,it->second.get()};
      return *it->second;
      }
  }
  auto entry = std::make_unique<Paths::CachedRoute>();
  auto& vec  = entry->points;
  const auto& p = world->points;
  if(from==to) {
    vec.push_back(from);
    } else if(p.component[from]==p.component[to]) {
    vec.push_back(from);
    const uint32_t a = p.graph[from], b = p.graph[to];
    if(a!=b) {
      thread_local std::vector<uint32_t> walk;
      walk.clear();
      search(a,b,&walk);
      for(auto q:walk)
        if(q!=vec.back())
          vec.push_back(q);
      } else if(a!=from) {
      vec.push_back(a);
      }
    if(vec.back()!=to)
      vec.push_back(to);
    populateRouteLengths(*world,*entry);
    }
  std::unique_lock lock(routeMu);
  auto [it,inserted] = routeCache.emplace(key,std::move(entry));
  l1[slot] = {cacheId,key,it->second.get()};
  return *it->second;
  }

const std::vector<uint32_t>& SharedCaches::route(uint32_t from, uint32_t to) {
  return routeEntry(from,to).points;
  }

Paths::Sample SharedCaches::sample(uint32_t from, uint32_t to, double fraction) {
  return sampleCachedRoute(*world,routeEntry(from,to),from,to,fraction);
  }

// --- Generator ---------------------------------------------------------------------------------------------

void Rng::seed(uint64_t x) {
  // splitmix64 spreads the seed over the four words.
  for(auto& w:s) {
    x += 0x9e3779b97f4a7c15ull;
    uint64_t z = x;
    z = (z^(z>>30))*0xbf58476d1ce4e5b9ull;
    z = (z^(z>>27))*0x94d049bb133111ebull;
    w = z^(z>>31);
    }
  }

uint64_t Rng::next() {
  const auto rotl = [](uint64_t v, int k) { return (v<<k) | (v>>(64-k)); };
  const uint64_t ret = rotl(s[1]*5,7)*9;
  const uint64_t t   = s[1]<<17;
  s[2] ^= s[0];
  s[3] ^= s[1];
  s[1] ^= s[2];
  s[0] ^= s[3];
  s[2] ^= t;
  s[3]  = rotl(s[3],45);
  return ret;
  }

double Rng::unit() {
  return double(next()>>11)*0x1.0p-53;
  }

const char* eventName(EventKind kind) {
  switch(kind) {
    case EventKind::RoutineEntry:      return "routine_entry";
    case EventKind::TravelStarted:     return "travel_started";
    case EventKind::Arrived:           return "arrived";
    case EventKind::ActivityStarted:   return "activity_started";
    case EventKind::Teleported:        return "teleported";
    case EventKind::NeedThreshold:     return "need_threshold";
    case EventKind::DecisionRequested: return "decision_requested";
    case EventKind::ActionChosen:      return "action_chosen";
    case EventKind::ActionFailed:      return "action_failed";
    case EventKind::ActivityFinished:  return "activity_finished";
    case EventKind::PlaceHeld:         return "place_held";
    case EventKind::PlaceReleased:     return "place_released";
    case EventKind::SocialProposed:    return "social_proposed";
    case EventKind::SocialResponded:   return "social_responded";
    case EventKind::SocialPaired:      return "social_paired";
    case EventKind::GossipPassed:      return "gossip_passed";
    case EventKind::TradeDone:         return "trade_done";
    case EventKind::HelpGiven:         return "help_given";
    case EventKind::TaskChanged:       return "task_changed";
    case EventKind::ConflictHappened:  return "conflict";
    case EventKind::ShiftHandoff:      return "shift_handoff";
    case EventKind::StealHappened:     return "steal";
    case EventKind::PatchApplied:      return "patch_applied";
    case EventKind::PatchRejected:     return "patch_rejected";
    }
  return "?";
  }

// --- Needs -------------------------------------------------------------------------------------------------

double needRate(const World& w, size_t k, double decay, uint16_t state, bool moving) {
  const auto& c   = w.config;
  const auto  row = state==NoState ? NoState : w.stateRow[state];
  const bool  doing = !moving && row!=NoState;
  double ret = doing && c.states.asleep[row] && c.needs.awakeOnly[k] ? 0.0 : -decay;
  // Strict meals settle once on purchase, ration consumption or completed gathering.
  if(doing && c.social.strictEconomy && c.needs.id[k]=="food")
    return ret;
  if(doing)
    ret += c.states.fill[size_t(row)*c.needs.size()+k];
  return ret;
  }

double needLevelAt(double level, double rate, Time since, Time t) {
  const double change = rate*double(t-since);
  const double v      = level+change;
  return std::clamp(v,0.0,1.0);
  }

uint8_t needZone(const World& w, size_t k, double level) {
  if(level<=w.config.needs.critical[k])
    return 2;
  return level<=w.config.needs.low[k] ? 1 : 0;
  }

Time needCrossing(const World& w, size_t k, double level, double rate, Time since, uint8_t zone, Time now) {
  constexpr Time Never = std::numeric_limits<Time>::max();
  const auto& n = w.config.needs;
  double target = 0;
  if(rate<0 && zone<2)
    target = zone==0 ? n.low[k] : n.critical[k];
  else if(rate>0 && zone>0)
    target = zone==2 ? n.critical[k] : n.low[k];
  else
    return Never;
  // Seconds from `since` to the threshold, then the exact whole second by the level itself (rounding moves it by one
  // at most): the first second after `now` whose zone is not `zone`.
  const double dt = (target-level)/rate;
  if(!(dt<1e12))
    return Never;
  Time t = since+Time(std::ceil(std::max(dt,0.0)));
  if(t<=now)
    t = now+1;
  const auto zoneAt = [&](Time x) { return needZone(w,k,needLevelAt(level,rate,since,x)); };
  for(int i=0; zoneAt(t)==zone; ++i) {
    if(i>1000)
      throw std::logic_error("society core: a need's crossing is not where its rate puts it");
    ++t;
    }
  while(t-1>now && zoneAt(t-1)!=zone)
    --t;
  return t;
  }

// A uniform number in [0, 1) of the seed and a slot (splitmix64): a person's noise does not depend on the order of
// anything else and draws nothing from the world's generator.
namespace {
double seedUnit(uint64_t seed, uint64_t slot) {
  uint64_t z = seed+0x9e3779b97f4a7c15ull*(slot+1);
  z = (z^(z>>30))*0xbf58476d1ce4e5b9ull;
  z = (z^(z>>27))*0x94d049bb133111ebull;
  z = z^(z>>31);
  return double(z>>11)*0x1.0p-53;
  }
}

double needDecay(const Sim& sim, uint32_t npc, size_t k) {
  const auto& w = *sim.world;
  if(npc>=w.npcs.size()) {
    const auto& g = sim.s.guests[npc-w.npcs.size()];
    if(k>=8 || (g.needMask & (1u<<k))==0)
      return 0.0;
    const double base = double(g.baseDecay[k]);
    if(base==0.0 || w.config.noise==0.0)
      return base;
    const double u      = seedUnit(g.noiseSeed,k);
    const double spread = 2.0*u-1.0;
    return base*(1.0+w.config.noise*spread);
    }
  const size_t i = size_t(npc)*needCount(w)+k;
  const double base = w.npcDecay[i];
  if(base==0.0 || w.config.noise==0.0)
    return base;
  const double u      = seedUnit(sim.seed,i);
  const double spread = 2.0*u-1.0;
  const double noise  = w.config.noise*spread;
  return base*(1.0+noise);
  }

double needRate(const Sim& sim, uint32_t npc, size_t k) {
  const auto& s = sim.s;
  if((s.flags[npc] & NeedInactive)!=0)
    return 0.0;
  return needRate(*sim.world,k,needDecay(sim,npc,k),s.needState[npc],(s.flags[npc] & NeedMoving)!=0);
  }

double needLevel(const Sim& sim, uint32_t npc, size_t k) {
  const auto& s = sim.s;
  const size_t i = size_t(npc)*needCount(*sim.world)+k;
  return needLevelAt(s.needLevel[i],needRate(sim,npc,k),s.needSince[npc],s.now);
  }

// --- Rules: routine only -----------------------------------------------------------------------------------

namespace detail {

namespace {

void record(Sim& sim, EventKind kind, uint32_t npc, uint8_t reason, uint32_t a, uint32_t b, Time c = 0) {
  auto& s = sim.s;
  if(!sim.config.movementEventsOnly ||
     kind==EventKind::TravelStarted || kind==EventKind::Arrived || kind==EventKind::Teleported)
    s.events.push_back({s.now,npc,kind,reason,s.entry[npc],a,b,c});
  ++s.emitted;
  }

bool hasNeeds(const Sim& sim, uint32_t npc) {
  if(sim.s.needSince.empty())
    return false;
  if(npc<sim.world->npcs.size())
    return sim.world->npcNeeds[npc]!=0;
  const uint8_t f = sim.s.guests[npc-sim.world->npcs.size()].flags;
  return (f & (Guest::Active | Guest::HasNeeds))==(Guest::Active | Guest::HasNeeds);
  }

// The zone of each need at `now` on the current segment; every threshold passed since the journal last said is
// written now, in order (low before critical going down, critical before low going up), need by need. A decider's
// need that falls may ask for a decision (decide.cpp).
void crossingsWith(Sim& sim, uint32_t npc, std::span<const double> decay, double* outLevels) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  const bool asks = deciding(sim) && decides(sim,npc);
  const bool inactive = (s.flags[npc] & NeedInactive)!=0;
  const bool nMoving  = (s.flags[npc] & NeedMoving)!=0;
  const uint16_t nState = s.needState[npc];
  const Time nSince = s.needSince[npc];
  const uint32_t state = s.state[npc]==NoState ? 0xFFFFu : s.state[npc];
  const size_t base = size_t(npc)*n;
  for(size_t k=0; k<n; ++k) {
    const double rate = inactive ? 0.0 : needRate(w,k,decay[k],nState,nMoving);
    const double lv   = needLevelAt(s.needLevel[base+k],rate,nSince,s.now);
    if(outLevels)
      outLevels[k] = lv;
    const auto zone = needZone(w,k,lv);
    uint8_t cur = getNeedZone(s,n,npc,k);
    while(cur<zone) {
      ++cur;
      setNeedZone(s,n,npc,k,cur);
      record(sim,EventKind::NeedThreshold,npc,uint8_t(NeedDirection::Down),uint32_t(k),cur,state);
      if(asks)
        onDown(sim,npc,cur);
      }
    while(cur>zone) {
      record(sim,EventKind::NeedThreshold,npc,uint8_t(NeedDirection::Up),uint32_t(k),cur,state);
      --cur;
      setNeedZone(s,n,npc,k,cur);
      }
    }
  }

void crossings(Sim& sim, uint32_t npc) {
  const size_t n = needCount(*sim.world);
  double decayBuf[8];
  thread_local std::vector<double> decayVec;
  std::span<double> decay = n<=8 ? std::span<double>(decayBuf,n) : (decayVec.resize(n), std::span<double>(decayVec));
  for(size_t k=0; k<n; ++k)
    decay[k] = needDecay(sim,npc,k);
  crossingsWith(sim,npc,decay,nullptr);
  }

// The NPC's need event: at the first crossing of any need, or earlier when one is queued already (it then finds
// nothing, and the next one is queued). An earlier event is never replaced by a later one.
void scheduleNeedWith(Sim& sim, uint32_t npc, std::span<const double> decay) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  const bool inactive = (s.flags[npc] & NeedInactive)!=0;
  const bool nMoving  = (s.flags[npc] & NeedMoving)!=0;
  const uint16_t nState = s.needState[npc];
  const Time nSince = s.needSince[npc];
  const size_t base = size_t(npc)*n;
  Time next = std::numeric_limits<Time>::max();
  for(size_t k=0; k<n; ++k) {
    const double rate = inactive ? 0.0 : needRate(w,k,decay[k],nState,nMoving);
    next = std::min(next,needCrossing(w,k,s.needLevel[base+k],rate,nSince,getNeedZone(s,n,npc,k),s.now));
    }
  if(next>=NeverSimTime || (s.needSeq[npc]!=0 && s.needAt[npc]<=next))
    return;
  s.needSeq[npc] = push(s,next,npc,Pending::Need)+1;
  s.needAt[npc]  = toSimTime(next);
  }

// A new segment from now: the levels so far, the rates of what the NPC does now.
void segmentWith(Sim& sim, uint32_t npc, std::span<const double> decay, const double* preLevels) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  const bool walking = moving(s,npc);
  const size_t base = size_t(npc)*n;
  if(preLevels) {
    for(size_t k=0; k<n; ++k)
      s.needLevel[base+k] = preLevels[k];
    } else {
    const bool inactive = (s.flags[npc] & NeedInactive)!=0;
    const bool nMoving  = (s.flags[npc] & NeedMoving)!=0;
    const uint16_t nState = s.needState[npc];
    const Time nSince = s.needSince[npc];
    for(size_t k=0; k<n; ++k) {
      const double rate = inactive ? 0.0 : needRate(w,k,decay[k],nState,nMoving);
      s.needLevel[base+k] = needLevelAt(s.needLevel[base+k],rate,nSince,s.now);
      }
    }
  s.needState[npc] = s.state[npc];
  s.flags[npc]     = uint8_t((s.flags[npc] & ~(NeedMoving | NeedInactive)) | (walking ? NeedMoving : 0));
  s.needSince[npc] = toSimTime(s.now);
  if(sim.sameSecCache.at==s.now)
    sim.sameSecCache.invalidate(npc);
  scheduleNeedWith(sim,npc,decay);
  if(deciding(sim) && decides(sim,npc))
    onSegment(sim,npc);
  }

void segment(Sim& sim, uint32_t npc) {
  const size_t n = needCount(*sim.world);
  double decayBuf[8];
  thread_local std::vector<double> decayVec;
  std::span<double> decay = n<=8 ? std::span<double>(decayBuf,n) : (decayVec.resize(n), std::span<double>(decayVec));
  for(size_t k=0; k<n; ++k)
    decay[k] = needDecay(sim,npc,k);
  segmentWith(sim,npc,decay,nullptr);
  }

// The events that can change what a person does (its state, standing or on the way): the ends of its needs' segments.
bool changesRate(EventKind kind) {
  return kind==EventKind::ActivityStarted || kind==EventKind::TravelStarted || kind==EventKind::Arrived ||
         kind==EventKind::Teleported;
  }

void onNeed(Sim& sim, uint32_t npc) {
  sim.s.needSeq[npc] = 0;
  const size_t n = needCount(*sim.world);
  double decayBuf[8];
  thread_local std::vector<double> decayVec;
  std::span<double> decay = n<=8 ? std::span<double>(decayBuf,n) : (decayVec.resize(n), std::span<double>(decayVec));
  for(size_t k=0; k<n; ++k)
    decay[k] = needDecay(sim,npc,k);
  crossingsWith(sim,npc,decay,nullptr);
  scheduleNeedWith(sim,npc,decay);
  }

// The NPC stands where its entry wants it: a state with a follow-on passes to it after SettleDelay.
void settle(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(s.state[npc]!=NoState && sim.world->followState[s.state[npc]]!=NoState)
    pushBody(s,s.now+SettleDelay,npc,Pending::Settle); else
    s.bodySeq[npc] = 0;
  if(deciding(sim))
    routinePlace(sim,npc);
  }

// The state of the entry in force begins and runs until its end; the next state begins StartDelay after that.
void startEntry(Sim& sim, uint32_t npc, uint32_t at) {
  auto& s = sim.s;
  const auto e = entryAt(*sim.world,npc,s.now);
  s.stateEntry[npc] = e;
  s.stateEnd[npc]   = toSimTime(stateEndAt(*sim.world,npc,e,s.now));
  setState(sim,npc,entryState(sim,npc,e),ActivityReason::Entry,at);
  push(s,Time(s.stateEnd[npc])+StartDelay,npc,Pending::Begin);
  }

// The state's end has passed: the entry in force starts its state and the NPC sets off to its point; on the way the
// walk goes on and the arrival looks at the new point. Without a routine start_aistate starts again. A decider's
// entry begins under the rules of decisions.
void onBegin(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(s.stateEnd[npc]==NeverSimTime || npc>=sim.world->npcs.size())
    return;
  const auto& w = *sim.world;
  if(w.entryCount(npc)==0) {
    // Do not clobber an active chosen activity with a 4-hour start_aistate restart.
    if(!deciding(sim) || s.mode[npc]!=uint8_t(Mode::Chosen)) {
      // The engine restarts it even when the dispatcher picks the same state (zs_end, zs_start in its journal).
      setState(sim,npc,startStateAt(w,npc,s.now),ActivityReason::StartState,s.place[npc]);
      }
    s.stateEnd[npc] = toSimTime(s.now+StartStateSeconds);
    push(s,Time(s.stateEnd[npc])+StartDelay,npc,Pending::Begin);
    return;
    }
  if(deciding(sim) && decides(sim,npc)) {
    beginEntry(sim,npc);
    return;
    }
  const bool walking = moving(s,npc);
  startEntry(sim,npc,walking ? NoPoint : s.place[npc]);
  if(!walking)
    follow(sim,npc);
  }

void onSettle(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  s.bodySeq[npc] = 0;
  const auto next = s.state[npc]==NoState ? NoState : sim.world->followState[s.state[npc]];
  if(next!=NoState && !moving(s,npc))
    setState(sim,npc,next,ActivityReason::FollowOn,s.place[npc]);
  }

// The entry in force changes (as the engine's currentRoutine does at the entry's start); the state goes on until its
// own end, which for a routine without gaps is this same moment.
void onRoutineChange(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  if(s.stateEnd[npc]==NeverSimTime || npc>=sim.world->npcs.size())
    return;
  const auto& w = *sim.world;
  Time next = 0;
  const auto e = entryAt(w,npc,s.now,&next);
  if(next!=std::numeric_limits<Time>::max())
    push(s,next,npc,Pending::RoutineChange);
  if(e==s.entry[npc] || e==NoEntry)
    return;
  s.entry[npc] = e;
  emit(sim,EventKind::RoutineEntry,npc,0,entryState(sim,npc,e),entryPoint(sim,npc,e));
  }

void onArrival(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const uint32_t from = s.place[npc];
  s.place[npc]   = s.dest[npc];
  s.dest[npc]    = NoPoint;
  s.depart[npc]  = 0;
  s.arrive[npc]  = 0;
  s.flags[npc]   = uint8_t(s.flags[npc] & ~Moving);
  s.bodySeq[npc] = 0;
  if(socialEnabled(sim) && npc<s.social.workLastTick.size())
    s.social.workLastTick[npc] = toSimTime(s.now);
  socialOnPlaceChange(sim,npc,from,s.place[npc]);
  emit(sim,EventKind::Arrived,npc,0,s.place[npc],from);
  follow(sim,npc);
  }

// Every person at the start level of each need, in zone 0 (a start below a threshold crosses it at the start).
void resetNeeds(Sim& sim, uint64_t /*seed*/) {
  auto& s = sim.s;
  if(s.needSince.empty())
    return;
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  std::fill(s.needZones.begin(),s.needZones.end(),0);
  for(uint32_t npc=0; npc<w.npcs.size(); ++npc) {
    s.needState[npc] = NoState;
    s.needSince[npc] = toSimTime(s.now);
    s.needSeq[npc]   = 0;
    s.needAt[npc]    = 0;
    for(size_t k=0; k<n; ++k) {
      const size_t i = size_t(npc)*n+k;
      // A need not in use stays at 1 (it never falls), whatever the start.
      s.needLevel[i] = w.needActive.empty() || w.needActive[i] ? w.config.needs.start[k] : 1.0;
      }
    }
  }

// Drops the journal already handed out by drainEvents.
void compact(Sim& sim) {
  auto& ev = sim.s.events;
  if(sim.drained==ev.size()) {
    ev.clear();
    if(sim.config.movementEventsOnly && ev.capacity()>512)
      std::vector<Event>().swap(ev);
    } else {
    ev.erase(ev.begin(),ev.begin()+std::ptrdiff_t(sim.drained));
    }
  sim.drained = 0;
  }

size_t queueCapacity(const Sim& sim) {
  const size_t n = sim.world->npcs.size();
  return (sim.s.needSince.empty() ? 3 : deciding(sim) ? 6 : 4)*n;
  }

void rebaseQueue(State& s) {
  std::sort(s.queue.begin(),s.queue.end(),[](const Pending& a, const Pending& b) {
    return a.seq<b.seq;
    });
  Seq next = 0;
  for(auto& p:s.queue) {
    const Seq oldKey = p.seq+1;
    const Seq newSeq = next++;
    const Seq newKey = newSeq+1;
    const uint32_t i = p.npc();
    const auto kind  = p.kind();
    if((kind==Pending::Arrival || kind==Pending::Settle) && s.bodySeq[i]==oldKey)
      s.bodySeq[i] = newKey;
    else if(kind==Pending::Need && !s.needSeq.empty() && s.needSeq[i]==oldKey)
      s.needSeq[i] = newKey;
    else if(kind==Pending::Activity && !s.actSeq.empty() && s.actSeq[i]==oldKey)
      s.actSeq[i] = newKey;
    else if(kind==Pending::Recheck && !s.recheckSeq.empty() && s.recheckSeq[i]==oldKey)
      s.recheckSeq[i] = newKey;
    else if(kind==Pending::Social && i<s.social.socialSeq.size() && s.social.socialSeq[i]==oldKey)
      s.social.socialSeq[i] = newKey;
    p.seq = newSeq;
    }
  s.queueSeq = next;
  std::make_heap(s.queue.begin(),s.queue.end(),later);
  }

void compactQueue(State& s) {
  size_t w = 0;
  const size_t n = s.queue.size();
  const bool hasNeed = !s.needSeq.empty();
  const bool hasDec  = !s.mode.empty();
  for(size_t i=0; i<n; ++i) {
    const Pending& p = s.queue[i];
    bool live = true;
    const Seq key = p.seq+1;
    const uint32_t npc = p.npc();
    switch(p.kind()) {
      case Pending::RoutineChange:
      case Pending::Begin:
        live = true;
        break;
      case Pending::Arrival:
      case Pending::Settle:
        live = s.bodySeq[npc]==key;
        break;
      case Pending::Need:
        live = hasNeed && s.needSeq[npc]==key;
        break;
      case Pending::Activity:
        live = hasDec && s.actSeq[npc]==key;
        break;
      case Pending::Recheck:
        live = hasDec && s.recheckSeq[npc]==key;
        break;
      case Pending::Social:
        live = true;
        break;
      }
    if(live) {
      if(w!=i)
        s.queue[w] = p;
      ++w;
      }
    }
  if(w<n) {
    s.processed += uint64_t(n-w);
    s.queue.resize(w);
    std::make_heap(s.queue.begin(),s.queue.end(),later);
    }
  }

}

SimTime toSimTime(Time t) {
  if(t<0)
    return NoSimTime;
  if(t>=NeverSimTime)
    return NeverSimTime;
  return SimTime(t);
  }

Seq push(State& s, Time t, uint32_t npc, Pending::Kind kind) {
  if(s.queueSeq>=0xF0000000u)
    rebaseQueue(s);
  const size_t limit = std::max<size_t>(64,(s.needSince.empty() ? 3 : !s.mode.empty() ? 6 : 4)*s.place.size());
  if(s.queue.size()==limit || s.queue.size()==limit*2)
    compactQueue(s);
  const Seq id = s.queueSeq++;
  ++s.seq;
  s.queue.push_back(Pending::make(toSimTime(t),id,npc,kind));
  std::push_heap(s.queue.begin(),s.queue.end(),later);
  return id;
  }

// The one body event of an NPC in force: an earlier one left in the queue is skipped when it comes up.
void pushBody(State& s, Time t, uint32_t npc, Pending::Kind kind) {
  s.bodySeq[npc] = push(s,t,npc,kind)+1;
  }

// An event of the journal. One that can change what a person does ends its needs' segment: thresholds passed until
// now come first, a new segment starts after the event.
void emit(Sim& sim, EventKind kind, uint32_t npc, uint8_t reason, uint32_t a, uint32_t b, Time c) {
  const bool needs = changesRate(kind) && hasNeeds(sim,npc);
  if(!needs) {
    record(sim,kind,npc,reason,a,b,c);
    return;
    }
  const size_t n = needCount(*sim.world);
  double decayBuf[8], levelBuf[8];
  thread_local std::vector<double> decayVec, levelVec;
  std::span<double> decay  = n<=8 ? std::span<double>(decayBuf,n) : (decayVec.resize(n), std::span<double>(decayVec));
  double*           levels = n<=8 ? levelBuf : (levelVec.resize(n), levelVec.data());
  for(size_t k=0; k<n; ++k)
    decay[k] = needDecay(sim,npc,k);
  crossingsWith(sim,npc,decay,levels);
  record(sim,kind,npc,reason,a,b,c);
  segmentWith(sim,npc,decay,levels);
  }

uint32_t entryPoint(const Sim& sim, uint32_t npc, uint16_t e) {
  if(npc>=sim.world->npcs.size())
    return sim.s.guests[npc-sim.world->npcs.size()].goalPoint;
  if(!sim.s.travelGoals.empty())
    if(auto it = sim.s.travelGoals.find(npc); it!=sim.s.travelGoals.end())
      return it->second;
  // Between shifts, staying with the routine means waiting where the last
  // activity ended, not commuting back to an unattended post.
  if(socialEnabled(sim) && e!=NoEntry &&
     ((sim.world->offDutyState!=NoState && sim.s.social.dutyGroupOf[npc]!=NoDutyGroup) ||
      (sim.s.social.dutyFlags[npc] & DutyResigned)) && entryState(sim,npc,e)==sim.world->offDutyState &&
     sim.world->routines.state[sim.world->entryIndex(npc,e)]!=sim.world->offDutyState)
    return sim.s.place[npc];
  return e==NoEntry ? NoPoint : sim.world->routines.point[sim.world->entryIndex(npc,e)];
  }

uint16_t entryState(const Sim& sim, uint32_t npc, uint16_t e) {
  if(npc>=sim.world->npcs.size())
    return sim.s.guests[npc-sim.world->npcs.size()].goalState;
  if(e==NoEntry)
    return NoState;
  const auto& w = *sim.world;
  const auto state = w.routines.state[w.entryIndex(npc,e)];
  if(socialEnabled(sim)) {
    const bool resigned = (sim.s.social.dutyFlags[npc] & DutyResigned)!=0;
    if(resigned && state<w.statePost.size() && w.statePost[state])
      return w.offDutyState;
    if(resigned || (w.offDutyState!=NoState && sim.s.social.dutyGroupOf[npc]!=NoDutyGroup &&
                    !isOnDutyShift(sim,npc,sim.s.now))) {
      const auto work = cachedNeedIndex(w,w.socialIdx.needWork,"work");
      if(work<needCount(w) && fills(w,state,work))
        return w.offDutyState;
      }
    }
  return state;
  }

void adjustNeedLevel(Sim& sim, uint32_t npc, size_t need, double delta) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  if(s.needSince.empty() || !hasNeeds(sim,npc) || need>=needCount(w))
    return;
  const size_t n = needCount(w);
  double decayBuf[8], levelBuf[8];
  thread_local std::vector<double> decayVec, levelVec;
  std::span<double> decay  = n<=8 ? std::span<double>(decayBuf,n) : (decayVec.resize(n), std::span<double>(decayVec));
  double*           levels = n<=8 ? levelBuf : (levelVec.resize(n), levelVec.data());
  for(size_t k=0; k<n; ++k)
    decay[k] = needDecay(sim,npc,k);
  crossingsWith(sim,npc,decay,levels);
  levels[need] = std::clamp(levels[need]+delta,0.0,1.0);
  const uint8_t newZone = needZone(w,need,levels[need]);
  uint8_t cur = getNeedZone(s,n,npc,need);
  const uint32_t st = s.state[npc]==NoState ? NoObject : s.state[npc];
  const bool asks = deciding(sim) && decides(sim,npc);
  while(cur<newZone) {
    ++cur;
    setNeedZone(s,n,npc,need,cur);
    record(sim,EventKind::NeedThreshold,npc,uint8_t(NeedDirection::Down),uint32_t(need),cur,st);
    if(asks)
      onDown(sim,npc,cur);
    }
  while(cur>newZone) {
    record(sim,EventKind::NeedThreshold,npc,uint8_t(NeedDirection::Up),uint32_t(need),cur,st);
    --cur;
    setNeedZone(s,n,npc,need,cur);
    }
  segmentWith(sim,npc,decay,levels);
  }

size_t findNeedIndex(const World& w, std::string_view id) {
  for(size_t k=0; k<w.config.needs.id.size(); ++k)
    if(w.config.needs.id[k]==id)
      return k;
  return w.config.needs.id.size();
  }

int traitScale(const World& w, uint32_t npc, std::string_view scaleName) {
  if(npc>=w.npcs.size() || w.config.scales.empty())
    return w.config.middle;
  for(size_t k=0; k<w.config.scales.size(); ++k)
    if(w.config.scales[k]==scaleName)
      return int(w.npcScale[size_t(npc)*w.config.scales.size()+k]);
  return w.config.middle;
  }

// A nearby field can be worked from a different waypoint. By settlement time
// the chosen activity may have been released or the routine entry replaced.
void rememberFieldTarget(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto& fields = sim.world->socialIdx.stateIsFoodProd;
  if(s.state[npc]>=fields.size() || !fields[s.state[npc]])
    return;
  const auto* act = chosenActivity(s,npc);
  const auto point = act ? act->point : entryPoint(sim,npc,s.stateEntry[npc]);
  if(point!=NoPoint)
    s.social.fieldTargets[npc] = point;
  }

void setState(Sim& sim, uint32_t npc, uint16_t state, ActivityReason reason, uint32_t at) {
  auto& s = sim.s;
  const uint16_t prevState = s.state[npc];
  const Time prevStart     = (socialEnabled(sim) && npc<s.social.workLastTick.size())
                             ? std::max<Time>(Time(s.stateStart[npc]),Time(s.social.workLastTick[npc]))
                             : Time(s.stateStart[npc]);
  if(socialEnabled(sim) && prevState!=NoState && !moving(s,npc) && s.now>prevStart)
    socialOnNeedFilled(sim,npc,prevState,s.now-prevStart);
  if(socialEnabled(sim))
    s.social.dutyFlags[npc] &= uint8_t(~DutyPaidMeal);
  s.state[npc]      = state;
  if(socialEnabled(sim) && sim.world->config.social.strictEconomy) {
    const auto& fields = sim.world->socialIdx.stateIsFoodProd;
    if(prevState<fields.size() && fields[prevState])
      s.social.fieldTargets.erase(npc);
    rememberFieldTarget(sim,npc);
    }
  s.stateStart[npc] = toSimTime(s.now);
  if(socialEnabled(sim) && npc<s.social.workLastTick.size())
    s.social.workLastTick[npc] = toSimTime(s.now);
  if(state!=NoState)
    emit(sim,EventKind::ActivityStarted,npc,uint8_t(reason),state,at);
  else if(hasNeeds(sim,npc)) {
    // No state and so no event: only a person without a routine and without a start_aistate (none in Khorinis).
    crossings(sim,npc);
    segment(sim,npc);
    }
  if(deciding(sim))
    routinePlace(sim,npc);
  }

bool near(const World& w, uint32_t a, uint32_t b) {
  const auto& p = w.points.pos[a];
  const auto& q = w.points.pos[b];
  const double dx = double(p[0])-q[0], dy = double(p[1])-q[1], dz = double(p[2])-q[2];
  const double xx = dx*dx, yy = dy*dy, zz = dz*dz;
  const double sum = xx+yy;
  return sum+zz<=double(NearPointCm)*double(NearPointCm);
  }

// A standing NPC goes to the point of the entry whose state it does, or of its chosen activity; an entry without a
// point (`waypoint: null`, the engine's AI_GotoWP finds none) or a point within NearPointCm is done where it stands.
void follow(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const bool chosen = deciding(sim) && s.mode[npc]==uint8_t(Mode::Chosen);
  const uint32_t target = chosen ? chosenActivity(s,npc)->point : entryPoint(sim,npc,s.stateEntry[npc]);
  const auto there = [&]() {
    if(chosen)
      arrivedChosen(sim,npc); else
      settle(sim,npc);
    };
  if(target==NoPoint || target==s.place[npc] || near(w,target,s.place[npc])) {
    there();
    return;
    }
  s.flags[npc] = uint8_t(s.flags[npc] & ~AtStart);
  const int64_t cm = sim.pathLength(s.place[npc],target);
  if(cm<0) {
    const uint32_t oldPt = s.place[npc];
    emit(sim,EventKind::Teleported,npc,uint8_t(TeleportReason::OtherComponent),oldPt,target);
    s.place[npc] = target;
    socialOnPlaceChange(sim,npc,oldPt,target);
    there();
    return;
    }
  s.dest[npc]   = target;
  s.depart[npc] = toSimTime(s.now);
  s.arrive[npc] = toSimTime(s.now+travelSeconds(cm,npcWalkSpeed(sim,npc),w.clockRate));
  s.flags[npc]  = uint8_t(s.flags[npc] | Moving);
  emit(sim,EventKind::TravelStarted,npc,0,s.place[npc],target,s.arrive[npc]);
  pushBody(s,s.arrive[npc],npc,Pending::Arrival);
  if(deciding(sim))
    routinePlace(sim,npc);
  }

}

using namespace detail;

Sim makeSim(const World& world, const SimConfig& config, SharedCaches* shared) {
  Sim sim(world,shared);
  sim.config = config;
  const size_t n = world.npcs.size();
  auto& s = sim.s;
  s.place.resize(n);
  s.stateEntry.resize(n);
  s.stateEnd.resize(n);
  s.dest.resize(n);
  s.depart.resize(n);
  s.arrive.resize(n);
  s.bodySeq.resize(n);
  s.entry.resize(n);
  s.state.resize(n);
  s.stateStart.resize(n);
  s.flags.resize(n);
  if(needCount(world)>0) {
    const size_t m = n*needCount(world);
    s.needLevel.resize(m);
    s.needZones.resize(n*needZoneStride(needCount(world)));
    s.needState.resize(n);
    s.needSince.resize(n);
    s.needSeq.resize(n);
    s.needAt.resize(n);
    }
  if(config.decisions) {
    if(!world.config.decisions.loaded || needCount(world)==0)
      throw std::invalid_argument("society core: decisions need a config with needs and its decisions section");
    sizeDecisions(sim);
    }
  s.queue.reserve(queueCapacity(sim));
  s.events.reserve(config.movementEventsOnly ? std::min<size_t>(n,256) : std::min<size_t>(8*n,4096));
  reset(sim,config.seed);
  return sim;
  }

void reset(Sim& sim, uint64_t seed) {
  const auto& w = *sim.world;
  auto& s = sim.s;
  sim.sameSecCache.clear();
  sim.seed    = seed;
  sim.drained = 0;
  s.now       = w.startTime();
  s.seq       = 0;
  s.queueSeq  = 0;
  s.processed = 0;
  s.emitted   = 0;
  s.rng.seed(seed);
  s.queue.clear();
  s.events.clear();
  s.guests.clear();
  s.freeGuests.clear();
  s.guestSlotByResId.clear();
  s.travelGoals.clear();
  const size_t n = w.npcs.size();
  if(s.place.size()!=n) {
    s.place.resize(n); s.dest.resize(n); s.depart.resize(n); s.arrive.resize(n);
    s.bodySeq.resize(n); s.entry.resize(n); s.stateEntry.resize(n); s.stateEnd.resize(n);
    s.state.resize(n); s.stateStart.resize(n); s.flags.resize(n);
    if(!s.needSince.empty()) {
      const size_t nn = needCount(w);
      s.needLevel.resize(n*nn); s.needZones.resize(n*needZoneStride(nn));
      s.needState.resize(n); s.needSince.resize(n); s.needSeq.resize(n); s.needAt.resize(n);
      }
    if(deciding(sim))
      sizeDecisions(sim);
    }
  resetNeeds(sim,seed);
  if(deciding(sim)) {
    resetDecisions(sim);
    resetSocial(sim,seed);
    }
  const uint8_t initFlags = uint8_t(AtStart | (s.needSince.empty() ? 0 : NeedInactive));
  for(uint32_t i=0; i<w.npcs.size(); ++i) {
    s.place[i]      = w.npcs.startPoint[i];
    s.dest[i]       = NoPoint;
    s.depart[i]     = 0;
    s.arrive[i]     = 0;
    s.bodySeq[i]    = 0;
    s.entry[i]      = NoEntry;
    s.stateEntry[i] = NoEntry;
    s.stateEnd[i]   = 0;
    s.state[i]      = NoState;
    s.stateStart[i] = toSimTime(s.now);
    s.flags[i]      = initFlags;
    emit(sim,EventKind::Teleported,i,uint8_t(TeleportReason::StartPlacement),NoPoint,s.place[i]);
    if(w.entryCount(i)==0) {
      // Without a routine: start_aistate (the monster dispatcher's pick), started again every four hours.
      setState(sim,i,startStateAt(w,i,s.now),ActivityReason::StartState,s.place[i]);
      if(s.state[i]!=NoState) {
        s.stateEnd[i] = toSimTime(s.now+StartStateSeconds);
        push(s,Time(s.stateEnd[i])+StartDelay,i,Pending::Begin);
        }
      if(deciding(sim) && decides(w,i))
        startDecisions(sim,i);
      continue;
      }
    Time next = 0;
    const auto e = entryAt(w,i,s.now,&next);
    s.entry[i] = e;
    emit(sim,EventKind::RoutineEntry,i,0,entryState(sim,i,e),entryPoint(sim,i,e));
    // The start does the entry in force where the engine's placement put the NPC: its point, or a free one
    // nearby when that freepoint is taken, or the point of the last entry with a point. It does not walk.
    startEntry(sim,i,s.place[i]);
    settle(sim,i);
    if(next!=std::numeric_limits<Time>::max())
      push(s,next,i,Pending::RoutineChange);
    if(deciding(sim) && decides(w,i))
      startDecisions(sim,i);
    }
  }

size_t advance(Sim& sim, DecisionBatch& out, Time horizon) {
  const auto rows=advanceToMenu(sim,out,horizon);
  if(rows!=0)
    encode(sim,out);
  return rows;
  }

size_t advanceToMenuInPlace(Sim& sim, Time horizon) {
  if(!sim.s.batch.npc.empty())
    throw std::logic_error("society core: advance before act answered the last batch");
  compact(sim);
  auto& s = sim.s;
  const bool decide = deciding(sim);
  Time   builtAt = -1;
  size_t builds  = 0;
  for(;;) {
    const bool more = !s.queue.empty() && s.queue.front().time<=horizon;
    // Decisions asked at this second are handed out once every event of the second is played.
    if(decide && !s.asked.empty() && (!more || s.queue.front().time>s.now)) {
      builds = builtAt==s.now ? builds+1 : 1;
      builtAt = s.now;
      if(builds>1000)
        throw std::logic_error("society core: decisions keep asking for more at one second");
      if(buildBatchInPlace(sim)>0)
        return s.batch.size();
      continue;
      }
    if(!s.social.foodExpiry.empty()) {
      const auto expiry = std::get<0>(*s.social.foodExpiry.begin());
      if(expiry<=(more ? s.queue.front().time : horizon)) {
        s.now = expiry;
        sim.sameSecCache.clear();
        expireFood(sim);
        continue;
        }
      }
    if(!more)
      break;
    std::pop_heap(s.queue.begin(),s.queue.end(),later);
    const Pending p = s.queue.back();
    s.queue.pop_back();
    if(sim.sameSecCache.at!=-1 && sim.sameSecCache.at!=p.time)
      sim.sameSecCache.clear();
    s.now = p.time;
    ++s.processed;
    const uint32_t npc = p.npc();
    const auto kind    = p.kind();
    if(sim.sameSecCache.at==s.now)
      sim.sameSecCache.invalidate(npc);
    if(kind==Pending::RoutineChange) {
      onRoutineChange(sim,npc);
      continue;
      }
    if(kind==Pending::Begin) {
      onBegin(sim,npc);
      continue;
      }
    if(kind==Pending::Need) {
      if(s.needSeq[npc]==p.seq+1)
        onNeed(sim,npc);
      continue;
      }
    if(kind==Pending::Activity) {
      if(s.actSeq[npc]==p.seq+1)
        onActivity(sim,npc);
      continue;
      }
    if(kind==Pending::Recheck) {
      if(s.recheckSeq[npc]==p.seq+1)
        onRecheck(sim,npc);
      continue;
      }
    if(kind==Pending::Social) {
      onSocialEvent(sim,npc);
      continue;
      }
    // A body event replaced by a later one is skipped.
    if(s.bodySeq[npc]!=p.seq+1)
      continue;
    if(kind==Pending::Arrival)
      onArrival(sim,npc); else
      onSettle(sim,npc);
    }
  s.now = std::max(s.now,horizon);
  if(sim.sameSecCache.at!=-1 && sim.sameSecCache.at!=s.now)
    sim.sameSecCache.clear();
  return 0;
  }

size_t advanceToMenu(Sim& sim, DecisionBatch& out, Time horizon) {
  out.clear();
  out.stride = sim.world->config.decisions.menu;
  const size_t rows = advanceToMenuInPlace(sim,horizon);
  if(rows>0)
    out = sim.s.batch;
  return rows;
  }

void reserveQueue(Sim& sim) {
  const size_t n = sim.s.place.size();
  const size_t cap = std::max<size_t>(64,(sim.s.needSince.empty() ? 3 : deciding(sim) ? 6 : 4)*n);
  if(sim.s.queue.capacity()<cap)
    sim.s.queue.reserve(cap);
  }

void act(Sim& sim, std::span<const Choice> choices) {
  if(!deciding(sim)) {
    if(!choices.empty())
      throw std::logic_error("society core: this run asks for no decisions: the routine decides");
    return;
    }
  applyChoices(sim,choices);
  }

Snapshot save(const Sim& sim) {
  Snapshot ret{sim.s,1,sim.world->exportHash,sim.world->config.resolvedHash,sim.seed,
               sim.world->exportHash==0 ? sim.world : nullptr};
  auto& ev = ret.state.events;
  ev.erase(ev.begin(),ev.begin()+std::ptrdiff_t(sim.drained));
  return ret;
  }

void restore(Sim& sim, const Snapshot& snapshot) {
  const size_t n = sim.world->npcs.size();
  const size_t total = n+snapshot.state.guests.size();
  if(snapshot.version!=1 || snapshot.worldHash!=sim.world->exportHash ||
     (snapshot.worldHash==0 && snapshot.syntheticWorld!=sim.world) || snapshot.state.place.size()!=total)
    throw std::invalid_argument("society core: the snapshot is of another world");
  if(snapshot.configHash!=sim.world->config.resolvedHash ||
     snapshot.state.needSince.empty()!=sim.s.needSince.empty() ||
     snapshot.state.mode.empty()!=sim.s.mode.empty())
    throw std::invalid_argument("society core: the snapshot is of a run with other needs or decisions");
  sim.s       = snapshot.state;
  rebuildGuestSlotIndex(sim.s,sim.world->npcs.size());
  rebuildPlaces(sim);
  if(socialEnabled(sim) && (sim.s.social.atPointHead.size()!=sim.world->points.size() ||
                            sim.s.social.atPointTail.size()!=sim.world->points.size() ||
                            sim.s.social.atPointCount.size()!=sim.world->points.size() ||
                            sim.s.social.atPointPrev.size()!=sim.s.place.size() ||
                            sim.s.social.atPointNext.size()!=sim.s.place.size() ||
                            sim.s.social.atPointBucket.size()!=sim.s.place.size()))
    rebuildSocialIndex(sim);
  sim.sameSecCache.clear();
  sim.seed    = snapshot.seed;
  sim.drained = 0;
  sim.s.queue.reserve(queueCapacity(sim));
  }

Paths::Sample location(Sim& sim, uint32_t npc, uint16_t subsecondMs) {
  const auto& s=sim.s;
  const auto from=s.place.at(npc);
  if(!(s.flags[npc]&Moving))
    return {sim.world->points.pos[from],from,from};
  const Time span=s.arrive[npc]-s.depart[npc];
  const double elapsed=double(s.now-s.depart[npc])+double(subsecondMs)/1000.;
  return sim.pathSample(from,s.dest[npc],span>0 ? elapsed/double(span) : 1.0);
  }

void syncActor(Sim& sim, uint32_t npc, const ActorSync& sync) {
  const auto& w = *sim.world;
  auto& s = sim.s;
  if(npc>=s.place.size() || sync.point>=w.points.size())
    throw std::out_of_range("society core: syncActor npc or point out of range");
  sim.sameSecCache.clear();
  if(deciding(sim))
    clearDecisionsForSync(sim,npc);
  socialClearForSync(sim,npc,sync.dead);
  const uint32_t prevPlace = s.place[npc];
  const bool     wasOff    = (s.flags[npc] & (Dead | Absent))!=0;
  const SimTime  prevEnd   = s.stateEnd[npc];
  if(w.config.social.strictEconomy && moving(s,npc) && npc<s.social.workLastTick.size())
    s.social.workLastTick[npc] = toSimTime(s.now);
  s.place[npc]   = sync.point;
  s.flags[npc]   = sync.dead ? uint8_t((s.flags[npc] | Dead) & ~Absent) : uint8_t(s.flags[npc] & ~(Dead | Absent));
  socialOnPlaceChange(sim,npc,wasOff ? NoPoint : prevPlace,sync.dead ? NoPoint : sync.point);
  s.dest[npc]    = NoPoint;
  s.depart[npc]  = 0;
  s.arrive[npc]  = 0;
  s.bodySeq[npc] = 0;
  s.flags[npc]   = uint8_t(s.flags[npc] & ~(Moving | AtStart | PendingStart));

  if(sync.dead) {
    s.travelGoals.erase(npc);
    s.state[npc]      = NoState;
    s.stateEntry[npc] = NoEntry;
    s.stateEnd[npc]   = NeverSimTime;
    s.stateStart[npc] = toSimTime(s.now);
    s.events.push_back({s.now,npc,EventKind::Teleported,uint8_t(TeleportReason::None),s.entry[npc],prevPlace,sync.point,0});
    ++s.emitted;
    if(!s.needSince.empty()) {
      s.needSeq[npc] = 0;
      s.needAt[npc]  = 0;
      s.flags[npc]   = uint8_t(s.flags[npc] | NeedInactive);
      }
    if(npc>=w.npcs.size()) {
      auto& g = s.guests[npc-w.npcs.size()];
      if((g.flags & Guest::Active)!=0) {
        if(auto it = s.guestSlotByResId.find(g.residentId); it!=s.guestSlotByResId.end() && it->second==npc)
          s.guestSlotByResId.erase(it);
        g.flags = uint8_t(g.flags & ~Guest::Active);
        s.freeGuests.push_back(npc);
        }
      }
    return;
    }

  emit(sim,EventKind::Teleported,npc,uint8_t(TeleportReason::None),prevPlace,sync.point);
  if(npc>=w.npcs.size()) {
    const auto& g = s.guests[npc-w.npcs.size()];
    s.entry[npc]      = NoEntry;
    s.stateEntry[npc] = NoEntry;
    s.stateEnd[npc]   = NeverSimTime;
    setState(sim,npc,g.goalState,ActivityReason::Return,sync.point);
    follow(sim,npc);
    if(deciding(sim) && decides(sim,npc))
      startDecisions(sim,npc);
    return;
    }
  if(w.entryCount(npc)==0) {
    const auto st = startStateAt(w,npc,s.now);
    s.stateEnd[npc] = 0;
    setState(sim,npc,st,ActivityReason::StartState,sync.point);
    if(st!=NoState) {
      s.stateEnd[npc] = toSimTime(s.now+StartStateSeconds);
      if(prevEnd!=s.stateEnd[npc])
        push(s,Time(s.stateEnd[npc])+StartDelay,npc,Pending::Begin);
      }
    if(deciding(sim) && decides(sim,npc))
      startDecisions(sim,npc);
    return;
    }
  const auto e = entryAt(w,npc,s.now);
  s.entry[npc]      = e;
  s.stateEntry[npc] = e;
  s.stateEnd[npc]   = toSimTime(stateEndAt(w,npc,e,s.now));
  setState(sim,npc,entryState(sim,npc,e),ActivityReason::Return,sync.point);
  if(prevEnd!=s.stateEnd[npc])
    push(s,Time(s.stateEnd[npc])+StartDelay,npc,Pending::Begin);
  follow(sim,npc);
  if(deciding(sim) && decides(sim,npc))
    startDecisions(sim,npc);
  }

void setTravelGoal(Sim& sim, uint32_t npc, uint32_t goalPoint) {
  const auto& w = *sim.world;
  auto& s = sim.s;
  if(npc>=s.place.size() || goalPoint>=w.points.size())
    throw std::out_of_range("society core: setTravelGoal npc or point out of range");
  sim.sameSecCache.clear();
  const uint32_t oldPlace = s.place[npc];
  const uint32_t curPoint = moving(s,npc) ? location(sim,npc).from : oldPlace;
  if(npc>=w.npcs.size())
    s.guests[npc-w.npcs.size()].goalPoint = goalPoint; else
    s.travelGoals[npc] = goalPoint;
  if(deciding(sim))
    clearDecisionsForSync(sim,npc);
  s.place[npc]   = curPoint;
  s.dest[npc]    = NoPoint;
  s.depart[npc]  = 0;
  s.arrive[npc]  = 0;
  s.bodySeq[npc] = 0;
  s.flags[npc]   = uint8_t(s.flags[npc] & ~(Moving | AtStart | PendingStart));
  if(socialEnabled(sim)) {
    socialOnPlaceChange(sim,npc,oldPlace,curPoint);
    if(npc<s.social.workLastTick.size())
      s.social.workLastTick[npc] = toSimTime(s.now);
    }
  if(s.state[npc]==NoState && !w.stateNames.empty())
    s.state[npc] = 0;
  if(socialEnabled(sim) && w.config.social.strictEconomy)
    rememberFieldTarget(sim,npc);
  emit(sim,EventKind::Teleported,npc,uint8_t(TeleportReason::None),curPoint,curPoint);
  follow(sim,npc);
  }

Traveler exportTraveler(Sim& sim, uint32_t npc, uint32_t residentId) {
  const auto& w = *sim.world;
  auto& s = sim.s;
  if(npc>=s.place.size())
    throw std::out_of_range("society core: exportTraveler npc out of range");
  sim.sameSecCache.clear();
  const size_t nNeeds = needCount(w);
  Traveler t;
  t.residentId = residentId;
  t.guild      = npcGuild(sim,npc);
  t.walkCmPerS = float(npcWalkSpeed(sim,npc));
  t.needCount  = uint8_t(std::min<size_t>(nNeeds,8));
  t.goalState  = s.state[npc];
  if(npc<w.npcs.size()) {
    uint8_t f = 0;
    if(w.npcs.person[npc]!=0) f = uint8_t(f | Guest::Person);
    if(!s.needSince.empty() && w.npcNeeds[npc]!=0) f = uint8_t(f | Guest::HasNeeds);
    if(decides(w,npc)) f = uint8_t(f | Guest::Decider);
    t.flags = f;
    t.noiseSeed = sim.seed+0x9e3779b97f4a7c15ull*uint64_t(npc+1);
    for(size_t k=0; k<t.needCount; ++k) {
      const size_t idx = size_t(npc)*nNeeds+k;
      const bool active = w.needActive.empty() || w.needActive[idx]!=0;
      if(active)
        t.needMask = uint8_t(t.needMask | (1u<<k));
      t.baseDecay[k] = float(w.npcDecay[idx]);
      }
    } else {
    const auto& g = s.guests[npc-w.npcs.size()];
    t.flags     = uint8_t(g.flags & ~Guest::Active);
    t.needMask  = g.needMask;
    t.noiseSeed = g.noiseSeed;
    t.baseDecay = g.baseDecay;
    if(t.goalState==NoState)
      t.goalState = g.goalState;
    }

  s.travelGoals.erase(npc);
  socialExportTraveler(sim,npc,t);
  socialClearForSync(sim,npc,false);
  if(deciding(sim))
    clearDecisionsForSync(sim,npc);
  // Releasing a harvest can credit the fraction already gathered.
  if(!s.needSince.empty())
    for(size_t k=0; k<t.needCount; ++k)
      t.needLevel[k] = needLevel(sim,npc,k);
  const uint32_t prevPlace = s.place[npc];
  s.dest[npc]       = NoPoint;
  s.depart[npc]     = 0;
  s.arrive[npc]     = 0;
  s.bodySeq[npc]    = 0;
  s.state[npc]      = NoState;
  s.stateEntry[npc] = NoEntry;
  s.stateEnd[npc]   = NeverSimTime;
  s.stateStart[npc] = toSimTime(s.now);
  s.flags[npc]      = uint8_t((s.needSince.empty() ? 0 : NeedInactive) | (npc<w.npcs.size() ? Absent : 0));
  socialOnPlaceChange(sim,npc,prevPlace,NoPoint);
  if(!s.needSince.empty()) {
    s.needSeq[npc]   = 0;
    s.needAt[npc]    = 0;
    s.needState[npc] = NoState;
    s.needSince[npc] = toSimTime(s.now);
    for(size_t k=0; k<t.needCount; ++k)
      s.needLevel[size_t(npc)*nNeeds+k] = t.needLevel[k];
    }
  s.events.push_back({s.now,npc,EventKind::Teleported,uint8_t(TeleportReason::None),s.entry[npc],prevPlace,prevPlace,0});
  ++s.emitted;
  if(npc>=w.npcs.size()) {
    auto& g = s.guests[npc-w.npcs.size()];
    if((g.flags & Guest::Active)!=0) {
      if(auto it = s.guestSlotByResId.find(g.residentId); it!=s.guestSlotByResId.end() && it->second==npc)
        s.guestSlotByResId.erase(it);
      g.flags = uint8_t(g.flags & ~Guest::Active);
      s.freeGuests.push_back(npc);
      }
    }
  return t;
  }

uint32_t importTraveler(Sim& sim, const Traveler& traveler, uint32_t entryPoint, uint32_t goalPoint) {
  const auto& w = *sim.world;
  auto& s = sim.s;
  if(entryPoint>=w.points.size() || goalPoint>=w.points.size())
    throw std::out_of_range("society core: importTraveler point out of range");
  checkTravelerFood(sim,traveler);
  sim.sameSecCache.clear();
  const size_t nNeeds = needCount(w);
  uint32_t slot = NoNpc;
  if(!s.freeGuests.empty()) {
    slot = s.freeGuests.back();
    s.freeGuests.pop_back();
    } else {
    slot = uint32_t(s.place.size());
    s.guests.emplace_back();
    s.place.push_back(entryPoint);
    s.dest.push_back(NoPoint);
    s.depart.push_back(0);
    s.arrive.push_back(0);
    s.bodySeq.push_back(0);
    s.entry.push_back(NoEntry);
    s.stateEntry.push_back(NoEntry);
    s.stateEnd.push_back(NeverSimTime);
    s.state.push_back(NoState);
    s.stateStart.push_back(toSimTime(s.now));
    s.flags.push_back(0);
    if(!s.needSince.empty()) {
      s.needLevel.resize(size_t(slot+1)*nNeeds,1.0);
      s.needZones.resize(size_t(slot+1)*needZoneStride(nNeeds),0);
      s.needState.push_back(NoState);
      s.needSince.push_back(toSimTime(s.now));
      s.needSeq.push_back(0);
      s.needAt.push_back(0);
      }
    if(deciding(sim)) {
      s.mode.push_back(uint8_t(Mode::Routine));
      s.want.push_back(0);
      s.deferred.push_back(0);
      s.actSlot.push_back(NoActSlot);
      s.actSeq.push_back(0);
      s.recheckSeq.push_back(0);
      s.routineTarget.push_back(NoObject);
      s.routineKind.push_back(NoKind);
      s.routineWait.push_back(0);
      s.forecastFor.push_back(NoSimTime);
      }
    }

  uint16_t st = traveler.goalState;
  if(st==NoState || st>=w.stateNames.size())
    st = w.stateNames.empty() ? NoState : uint16_t(0);
  auto& g = s.guests[slot-w.npcs.size()];
  g.residentId = traveler.residentId;
  g.guild      = traveler.guild;
  g.walkCmPerS = traveler.walkCmPerS>0.f ? traveler.walkCmPerS : 113.1f;
  g.goalPoint  = goalPoint;
  g.goalState  = st;
  g.flags      = uint8_t((traveler.flags & (Guest::Person | Guest::HasNeeds | Guest::Decider)) | Guest::Active);
  g.needMask   = traveler.needMask;
  g.noiseSeed  = traveler.noiseSeed;
  g.baseDecay  = traveler.baseDecay;
  if(traveler.residentId!=NoNpc && traveler.residentId!=PlayerId)
    s.guestSlotByResId[traveler.residentId] = slot;

  s.place[slot]      = entryPoint;
  s.dest[slot]       = NoPoint;
  s.depart[slot]     = 0;
  s.arrive[slot]     = 0;
  s.bodySeq[slot]    = 0;
  s.entry[slot]      = NoEntry;
  s.stateEntry[slot] = NoEntry;
  s.stateEnd[slot]   = NeverSimTime;
  s.state[slot]      = NoState;
  s.stateStart[slot] = toSimTime(s.now);
  s.flags[slot]      = uint8_t(s.needSince.empty() ? 0 : NeedInactive);
  if(deciding(sim))
    clearDecisionsForSync(sim,slot);
  if(!s.needSince.empty()) {
    s.needState[slot] = NoState;
    s.needSince[slot] = toSimTime(s.now);
    s.needSeq[slot]   = 0;
    s.needAt[slot]    = 0;
    for(size_t k=0; k<nNeeds; ++k) {
      const double lv = k<traveler.needCount ? std::clamp(traveler.needLevel[k],0.0,1.0) : 1.0;
      s.needLevel[size_t(slot)*nNeeds+k] = lv;
      setNeedZone(s,nNeeds,slot,k,needZone(w,k,lv));
      }
    }

  emit(sim,EventKind::Teleported,slot,uint8_t(TeleportReason::None),NoPoint,entryPoint);
  socialImportTraveler(sim,slot,traveler);
  socialOnPlaceChange(sim,slot,NoPoint,entryPoint);
  setState(sim,slot,st,ActivityReason::Return,entryPoint);
  follow(sim,slot);
  if(deciding(sim) && decides(sim,slot))
    startDecisions(sim,slot);
  return slot;
  }

void returnHome(Sim& sim, uint32_t nativeSlot, const Traveler& traveler, uint32_t entryPoint) {
  const auto& w = *sim.world;
  auto& s = sim.s;
  if(nativeSlot>=w.npcs.size() || entryPoint>=w.points.size())
    throw std::out_of_range("society core: returnHome npc or point out of range");
  checkTravelerFood(sim,traveler);
  sim.sameSecCache.clear();
  s.travelGoals.erase(nativeSlot);
  if(!s.needSince.empty()) {
    const size_t nNeeds = needCount(w);
    s.needSince[nativeSlot] = toSimTime(s.now);
    s.needSeq[nativeSlot]   = 0;
    s.needAt[nativeSlot]    = 0;
    s.needState[nativeSlot] = NoState;
    s.flags[nativeSlot]     = uint8_t(s.flags[nativeSlot] | NeedInactive);
    for(size_t k=0; k<nNeeds; ++k) {
      const double lv = k<traveler.needCount ? std::clamp(traveler.needLevel[k],0.0,1.0) : 1.0;
      s.needLevel[size_t(nativeSlot)*nNeeds+k] = lv;
      setNeedZone(s,nNeeds,nativeSlot,k,needZone(w,k,lv));
      }
    }
  syncActor(sim,nativeSlot,{entryPoint,false});
  socialReturnHome(sim,nativeSlot,traveler);
  if(w.entryCount(nativeSlot)>0) {
    Time next = 0;
    entryAt(w,nativeSlot,s.now,&next);
    if(next!=std::numeric_limits<Time>::max())
      push(s,next,nativeSlot,Pending::RoutineChange);
    }
  }

std::span<const Event> drainEvents(Sim& sim) {
  const auto& ev = sim.s.events;
  std::span<const Event> ret(ev.data()+sim.drained,ev.size()-sim.drained);
  sim.drained = ev.size();
  return ret;
  }

}
