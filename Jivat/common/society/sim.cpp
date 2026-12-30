#include "core.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace Society {

namespace {

// The length of each step as length() sums it: the edge's integer length on the waynet, the straight segment
// between a freepoint and its near_waypoint.
void populateRouteLengths(const World& w, Paths::CachedRoute& out) {
  out.prefixCm.clear();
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
  out.prefixCm.reserve(out.points.size()-1);
  for(size_t i=1; i<out.points.size(); ++i) {
    out.totalCm += int64_t(step(out.points[i-1],out.points[i]));
    out.prefixCm.push_back(out.totalCm);
    }
  }

Paths::Sample sampleCachedRoute(const World& w, const Paths::CachedRoute& r,
                                uint32_t from, uint32_t /*to*/, double fraction) {
  if(r.points.size()<2 || r.prefixCm.empty()) {
    const std::array<float,3> p = from<w.points.pos.size() ? w.points.pos[from] : std::array<float,3>{};
    return {p,from,from};
    }
  size_t seg = 0;
  double f   = 1.0;
  if(std::isnan(fraction)) {
    seg = r.prefixCm.size()-1;
    } else {
    const double target = std::clamp(fraction,0.0,1.0)*double(r.totalCm);
    const auto it = std::lower_bound(
      r.prefixCm.begin(),r.prefixCm.end(),target,
      [](int64_t cumCm, double t) { return double(cumCm)<t; });
    seg = it==r.prefixCm.end()
      ? r.prefixCm.size()-1
      : size_t(it-r.prefixCm.begin());
    const int64_t prev = seg>0 ? r.prefixCm[seg-1] : 0;
    const double  l    = double(r.prefixCm[seg]-prev);
    const double  left = target-double(prev);
    f = l>0.0 ? std::clamp(left/l,0.0,1.0) : 1.0;
    }
  const auto& a = w.points.pos[r.points[seg]];
  const auto& b = w.points.pos[r.points[seg+1]];
  return {{float(a[0]+(b[0]-a[0])*f),float(a[1]+(b[1]-a[1])*f),float(a[2]+(b[2]-a[2])*f)},
          r.points[seg],r.points[seg+1]};
  }

inline bool heapLess(const detail::PathHeapNode& a, const detail::PathHeapNode& b) noexcept {
  if(a.f!=b.f)
    return a.f<b.f;
  if(a.g!=b.g)
    return a.g>b.g; // prefer higher g (smaller h) on equal f
  return a.idx<b.idx; // deterministic lowest point id tie-break
  }

inline void pushHeap4(std::vector<detail::PathHeapNode>& heap, const detail::PathHeapNode& node) {
  size_t i = heap.size();
  heap.push_back(node);
  while(i>0) {
    const size_t p = (i-1)>>2;
    if(!heapLess(node,heap[p]))
      break;
    heap[i] = heap[p];
    i = p;
    }
  heap[i] = node;
  }

inline detail::PathHeapNode popHeap4(std::vector<detail::PathHeapNode>& heap) noexcept {
  const detail::PathHeapNode top  = heap[0];
  const detail::PathHeapNode last = heap.back();
  heap.pop_back();
  if(!heap.empty()) {
    const size_t n = heap.size();
    size_t i = 0;
    for(;;) {
      const size_t c0 = (i<<2)+1;
      if(c0>=n)
        break;
      const size_t cEnd = std::min(n,c0+4);
      size_t best = c0;
      for(size_t c=c0+1; c<cEnd; ++c) {
        if(heapLess(heap[c],heap[best]))
          best = c;
        }
      if(!heapLess(heap[best],last))
        break;
      heap[i] = heap[best];
      i = best;
      }
    heap[i] = last;
    }
  return top;
  }

template<bool WithStats>
int64_t searchAStar4(const World& w, double hScale, detail::SearchScratch& sc,
                     uint32_t from, uint32_t to, std::vector<uint32_t>* points,
                     uint64_t& popped, uint64_t& relaxed) {
  const size_t n = w.points.size();
  if(from>=n || to>=n || w.edgeBegin.size()<n+1 || w.edgeTo.size()!=w.edgeCm.size())
    return -1;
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
  const bool hasPos = w.points.pos.size()==n;
  const std::array<float,3> tpos = hasPos ? w.points.pos[to] : std::array<float,3>{};
  const bool useH = hasPos && hScale>0.0 && std::isfinite(tpos[0]) && std::isfinite(tpos[1]) && std::isfinite(tpos[2]);
  const auto heuristic = [&](uint32_t v) noexcept -> double {
    if(!useH || v==to)
      return 0.0;
    const auto& p = w.points.pos[v];
    // One operation per statement: no fused multiply-add.
    const double dx  = double(p[0])-double(tpos[0]);
    const double dy  = double(p[1])-double(tpos[1]);
    const double dz  = double(p[2])-double(tpos[2]);
    const double xx  = dx*dx;
    const double yy  = dy*dy;
    const double zz  = dz*dz;
    const double sum = xx+yy;
    const double d   = std::sqrt(sum+zz);
    if(!std::isfinite(d))
      return 0.0;
    const double h = hScale*d;
    return std::isfinite(h) ? h : 0.0;
    };

  sc.heap.clear();
  sc.dist[from]     = 0;
  sc.stamp[from]    = sc.round;
  sc.previous[from] = NoPoint;
  pushHeap4(sc.heap,{heuristic(from),0,from});

  const size_t m = w.edgeTo.size();
  while(!sc.heap.empty()) {
    const auto cur = popHeap4(sc.heap);
    const uint32_t u = cur.idx;
    if(cur.g!=sc.dist[u])
      continue;
    if constexpr(WithStats)
      ++popped;
    if(u==to) {
      if(points!=nullptr) {
        points->clear();
        for(uint32_t q=to; q!=NoPoint; q=sc.previous[q])
          points->push_back(q);
        std::reverse(points->begin(),points->end());
        }
      return cur.g;
      }
    const uint32_t begin = w.edgeBegin[u];
    const uint32_t end   = w.edgeBegin[u+1];
    if(begin>end || size_t(end)>m)
      return -1;
    for(uint32_t k=begin; k<end; ++k) {
      const uint32_t v    = w.edgeTo[k];
      const int32_t  cost = w.edgeCm[k];
      if(size_t(v)>=n || cost<0 || cur.g>std::numeric_limits<int64_t>::max()-int64_t(cost))
        continue;
      const int64_t nd = cur.g+int64_t(cost);
      if(sc.stamp[v]!=sc.round || nd<sc.dist[v]) {
        sc.stamp[v]    = sc.round;
        sc.dist[v]     = nd;
        sc.previous[v] = u;
        if constexpr(WithStats)
          ++relaxed;
        pushHeap4(sc.heap,{double(nd)+heuristic(v),nd,v});
        }
      }
    }
  return -1;
  }

detail::SearchScratch& sharedSearchScratch() {
  thread_local detail::SearchScratch sc;
  return sc;
  }

inline double resolveHeuristicScale(const World& w) noexcept {
  if(!std::isfinite(w.heuristicScale))
    return 0.0;
  return w.heuristicScale>=0.0 ? w.heuristicScale : detail::computeWorldHeuristicScale(w);
  }

}

// --- Paths -------------------------------------------------------------------------------------------------

Paths::Paths(const World& w)
  : world(&w),
    heuristicScale(resolveHeuristicScale(w)) {
  const size_t n = w.points.size();
  scratch.previous.assign(n,NoPoint);
  scratch.dist.assign(n,0);
  scratch.stamp.assign(n,0);
  }

int64_t Paths::length(uint32_t from, uint32_t to) {
  const size_t n = world ? world->points.size() : 0;
  if(from>=n || to>=n || from==NoPoint || to==NoPoint)
    return -1;
  if(from==to)
    return 0;
  const auto& p = world->points;
  const uint32_t a = p.graph[from], b = p.graph[to];
  if(a>=n || b>=n || a==NoPoint || b==NoPoint)
    return -1;
  if(p.component[from]!=p.component[to])
    return -1;
  const int64_t ends = int64_t(p.graphCm[from])+p.graphCm[to];
  if(a==b)
    return ends;
  // The waynet is symmetric (the export's contract checks it): one entry per unordered pair.
  const uint64_t key = a<b ? ((uint64_t(a)<<32) | b) : ((uint64_t(b)<<32) | a);
  if(const int64_t* found = cache.find(key))
    return *found<0 ? -1 : ends+*found;
  const int64_t d = search(a,b);
  cache.tryInsert(key,d);
  return d<0 ? -1 : ends+d;
  }

const Paths::CachedRoute& Paths::routeEntry(uint32_t from, uint32_t to) {
  static const CachedRoute emptyRoute{};
  const size_t n = world ? world->points.size() : 0;
  if(from>=n || to>=n || from==NoPoint || to==NoPoint)
    return emptyRoute;
  const uint64_t key = (uint64_t(from)<<32) | to;
  if(const uint32_t* found = routeMap.find(key)) {
    if(const CachedRoute* ptr = routeSlab.get(*found))
      return *ptr;
    }
  CachedRoute built;
  auto& ret = built.points;
  const auto& p = world->points;
  if(from==to) {
    ret.push_back(from);
    } else if(p.component[from]==p.component[to]) {
    ret.push_back(from);
    const uint32_t a = p.graph[from], b = p.graph[to];
    if(a!=b) {
      walk.clear();
      if(search(a,b,&walk)>=0) {
        for(auto q:walk)
          if(q!=ret.back())
            ret.push_back(q);
        } else {
        ret.clear();
        }
      } else if(a!=from) {
      ret.push_back(a);
      }
    if(!ret.empty() && ret.back()!=to)
      ret.push_back(to);
    populateRouteLengths(*world,built);
    }
  const auto emplaced = routeSlab.emplace(std::move(built));
  routeMap.tryInsert(key,emplaced.first);
  return *emplaced.second;
  }

const std::vector<uint32_t>& Paths::route(uint32_t from, uint32_t to) {
  return routeEntry(from,to).points;
  }

Paths::Sample Paths::sample(uint32_t from, uint32_t to, double fraction) {
  if(!world)
    return {{},from,from};
  return sampleCachedRoute(*world,routeEntry(from,to),from,to,fraction);
  }

int64_t Paths::search(uint32_t from, uint32_t to, std::vector<uint32_t>* points) {
  if(!world)
    return -1;
  ++searchCount;
  uint64_t popped = 0, relaxed = 0;
  return searchAStar4<false>(*world,heuristicScale,scratch,from,to,points,popped,relaxed);
  }

// --- SharedCaches: thread-safe waynet & nearby caches shared across regions ---------------------------------

SharedCaches::SharedCaches(const World& w)
  : world(&w),
    heuristicScale(resolveHeuristicScale(w)) {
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
  if(!world)
    return -1;
  uint64_t popped = 0, relaxed = 0;
  return searchAStar4<false>(*world,heuristicScale,sharedSearchScratch(),from,to,points,popped,relaxed);
  }

int64_t SharedCaches::length(uint32_t from, uint32_t to) {
  const size_t n = world ? world->points.size() : 0;
  if(from>=n || to>=n || from==NoPoint || to==NoPoint)
    return -1;
  if(from==to)
    return 0;
  const auto& p = world->points;
  const uint32_t a = p.graph[from], b = p.graph[to];
  if(a>=n || b>=n || a==NoPoint || b==NoPoint)
    return -1;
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
  const uint64_t h = detail::mixKey64(key);
  const size_t slot = size_t(h>>51) & (L1Size-1);
  if(l1[slot].owner==cacheId && l1[slot].key==key)
    return l1[slot].dist<0 ? -1 : ends+l1[slot].dist;
  auto& shard = lengthShards[size_t(h) & (ShardCount-1)];
  const uint64_t probeHash = h>>6;
  {
    std::shared_lock lock(shard.mu);
    if(const int64_t* found = shard.table.findWithHash(key,probeHash)) {
      l1[slot] = {cacheId,key,*found};
      return *found<0 ? -1 : ends+*found;
      }
  }
  const int64_t d = search(a,b);
  int64_t stored = d;
  {
    std::unique_lock lock(shard.mu);
    const auto [ptr,inserted] = shard.table.tryInsertWithHash(key,d,probeHash);
    (void)inserted;
    stored = *ptr;
  }
  l1[slot] = {cacheId,key,stored};
  return stored<0 ? -1 : ends+stored;
  }

const Paths::CachedRoute& SharedCaches::routeEntry(uint32_t from, uint32_t to) {
  static const Paths::CachedRoute emptyRoute{};
  const size_t n = world ? world->points.size() : 0;
  if(from>=n || to>=n || from==NoPoint || to==NoPoint)
    return emptyRoute;
  const uint64_t key = (uint64_t(from)<<32) | to;
  struct RouteSlot { uint64_t owner = 0, key = 0; const Paths::CachedRoute* entry = nullptr; };
  constexpr size_t L1Size = 2048;
  thread_local std::vector<RouteSlot> l1;
  if(l1.empty())
    l1.resize(L1Size);
  const uint64_t h = detail::mixKey64(key);
  const size_t slot = size_t(h>>53) & (L1Size-1);
  if(l1[slot].owner==cacheId && l1[slot].key==key)
    return *l1[slot].entry;
  auto& shard = routeShards[size_t(h) & (ShardCount-1)];
  const uint64_t probeHash = h>>6;
  {
    std::shared_lock lock(shard.mu);
    if(const uint32_t* idx = shard.table.findWithHash(key,probeHash)) {
      const Paths::CachedRoute* ptr = shard.slab.get(*idx);
      l1[slot] = {cacheId,key,ptr};
      return *ptr;
      }
  }
  Paths::CachedRoute built;
  auto& vec = built.points;
  const auto& p = world->points;
  if(from==to) {
    vec.push_back(from);
    } else if(p.component[from]==p.component[to]) {
    vec.push_back(from);
    const uint32_t a = p.graph[from], b = p.graph[to];
    if(a!=b) {
      thread_local std::vector<uint32_t> walk;
      walk.clear();
      if(search(a,b,&walk)>=0) {
        for(auto q:walk)
          if(q!=vec.back())
            vec.push_back(q);
        } else {
        vec.clear();
        }
      } else if(a!=from) {
      vec.push_back(a);
      }
    if(!vec.empty() && vec.back()!=to)
      vec.push_back(to);
    populateRouteLengths(*world,built);
    }
  const Paths::CachedRoute* ptr = nullptr;
  {
    std::unique_lock lock(shard.mu);
    if(const uint32_t* existingIdx = shard.table.findWithHash(key,probeHash)) {
      ptr = shard.slab.get(*existingIdx);
      } else {
      const auto emplaced = shard.slab.emplace(std::move(built));
      shard.table.tryInsertWithHash(key,emplaced.first,probeHash);
      ptr = emplaced.second;
      }
  }
  l1[slot] = {cacheId,key,ptr};
  return *ptr;
  }

const std::vector<uint32_t>& SharedCaches::route(uint32_t from, uint32_t to) {
  return routeEntry(from,to).points;
  }

Paths::Sample SharedCaches::sample(uint32_t from, uint32_t to, double fraction) {
  if(!world)
    return {{},from,from};
  return sampleCachedRoute(*world,routeEntry(from,to),from,to,fraction);
  }

// --- SocietyPathsContractAccess (white-box test seam) ------------------------------------------------------

struct SocietyPathsContractAccess {
  static int64_t searchWithStats(Paths& p, uint32_t from, uint32_t to, std::vector<uint32_t>* points,
                                 uint64_t& popped, uint64_t& relaxed);
  static int64_t searchWithStats(const SharedCaches& c, uint32_t from, uint32_t to, std::vector<uint32_t>* points,
                                 uint64_t& popped, uint64_t& relaxed);
  static double  heuristicScale(const Paths& p);
  static double  heuristicScale(const SharedCaches& c);
  static size_t  lengthShardCount();
  static size_t  routeShardCount();
  static size_t  lengthShardIndex(uint32_t a, uint32_t b);
  static size_t  routeShardIndex(uint32_t from, uint32_t to);
  static size_t  lengthShardSize(const SharedCaches& c, size_t shard);
  static size_t  routeShardSize(const SharedCaches& c, size_t shard);
  static size_t  routeSlabBlocks(const SharedCaches& c, size_t shard);
  static const std::vector<int64_t>& cachedRoutePrefixCm(const Paths& p, uint32_t from, uint32_t to);
  };

int64_t SocietyPathsContractAccess::searchWithStats(Paths& p, uint32_t from, uint32_t to,
                                                    std::vector<uint32_t>* points,
                                                    uint64_t& popped, uint64_t& relaxed) {
  popped  = 0;
  relaxed = 0;
  if(!p.world)
    return -1;
  ++p.searchCount;
  return searchAStar4<true>(*p.world,p.heuristicScale,p.scratch,from,to,points,popped,relaxed);
  }

int64_t SocietyPathsContractAccess::searchWithStats(const SharedCaches& c, uint32_t from, uint32_t to,
                                                    std::vector<uint32_t>* points,
                                                    uint64_t& popped, uint64_t& relaxed) {
  popped  = 0;
  relaxed = 0;
  if(!c.world)
    return -1;
  return searchAStar4<true>(*c.world,c.heuristicScale,sharedSearchScratch(),from,to,points,popped,relaxed);
  }

double SocietyPathsContractAccess::heuristicScale(const Paths& p) {
  return p.heuristicScale;
  }

double SocietyPathsContractAccess::heuristicScale(const SharedCaches& c) {
  return c.heuristicScale;
  }

size_t SocietyPathsContractAccess::lengthShardCount() {
  return SharedCaches::ShardCount;
  }

size_t SocietyPathsContractAccess::routeShardCount() {
  return SharedCaches::ShardCount;
  }

size_t SocietyPathsContractAccess::lengthShardIndex(uint32_t a, uint32_t b) {
  const uint64_t key = a<b ? ((uint64_t(a)<<32) | b) : ((uint64_t(b)<<32) | a);
  return size_t(detail::mixKey64(key)) & (SharedCaches::ShardCount-1);
  }

size_t SocietyPathsContractAccess::routeShardIndex(uint32_t from, uint32_t to) {
  const uint64_t key = (uint64_t(from)<<32) | to;
  return size_t(detail::mixKey64(key)) & (SharedCaches::ShardCount-1);
  }

size_t SocietyPathsContractAccess::lengthShardSize(const SharedCaches& c, size_t shard) {
  if(shard>=SharedCaches::ShardCount)
    return 0;
  std::shared_lock lock(c.lengthShards[shard].mu);
  return c.lengthShards[shard].table.size();
  }

size_t SocietyPathsContractAccess::routeShardSize(const SharedCaches& c, size_t shard) {
  if(shard>=SharedCaches::ShardCount)
    return 0;
  std::shared_lock lock(c.routeShards[shard].mu);
  return c.routeShards[shard].table.size();
  }

size_t SocietyPathsContractAccess::routeSlabBlocks(const SharedCaches& c, size_t shard) {
  if(shard>=SharedCaches::ShardCount)
    return 0;
  std::shared_lock lock(c.routeShards[shard].mu);
  return c.routeShards[shard].slab.blockCount();
  }

const std::vector<int64_t>& SocietyPathsContractAccess::cachedRoutePrefixCm(const Paths& p, uint32_t from, uint32_t to) {
  static const std::vector<int64_t> empty;
  if(!p.world || from>=p.world->points.size() || to>=p.world->points.size() || from==NoPoint || to==NoPoint)
    return empty;
  const uint64_t key = (uint64_t(from)<<32) | to;
  if(const uint32_t* found = p.routeMap.find(key)) {
    if(const Paths::CachedRoute* ptr = p.routeSlab.get(*found))
      return ptr->prefixCm;
    }
  return empty;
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
  double base = w.npcDecay[i];
  if(sim.satietyPercent>100 && k==w.socialIdx.needFood && npc<sim.s.energy.size() &&
     sim.s.energy[npc].intake>=sim.portionKcal*Energy::Scale)
    base *= 100.0/sim.satietyPercent;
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

void startEnergy(Sim& sim) {
  if(!sim.s.energy.empty())
    return; // resume a checkpoint
  Energy initial;
  initial.last = sim.s.now;
  sim.s.energy.assign(sim.world->npcs.size(),initial);
  }

// Use the open needs segment, not the destination or the state that just replaced it.
// At 1500 kcal/day one tenth of the basal rate is 5 units per second.
void updateEnergy(Sim& sim, uint32_t npc) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  if(npc>=s.energy.size() || !w.npcNeeds[npc] || !w.npcs.person[npc])
    return;
  auto& e = s.energy[npc];
  const Time dt = s.now-e.last;
  e.last = s.now;
  if(dt==0 || (s.flags[npc]&NeedInactive))
    return;
  const auto state = s.needState[npc];
  const auto row = state==NoState ? NoState : w.stateRow[state];
  const auto& idx = w.socialIdx;
  const auto* act = sim.hearthKind==NoKind ? nullptr : chosenActivity(s,npc);
  int ratio = 12; // quiet rest
  if(s.flags[npc]&NeedMoving)
    ratio = 32;
  else if(row!=NoState && w.config.states.asleep[row])
    ratio = 10;
  else if(state<w.statePost.size() && w.statePost[state])
    ratio = 14;
  else if(act && act->kind==sim.hearthKind && act->begin>=0)
    ratio = 21;
  else if(state==w.forageState && state!=NoState)
    ratio = 41;
  else if(row!=NoState && idx.needWork<needCount(w) &&
          w.config.states.fill[size_t(row)*needCount(w)+idx.needWork]>0)
    ratio = state<idx.stateIsFoodProd.size() && idx.stateIsFoodProd[state] ? 41 : 22;

  const Time rate = ratio*5;
  const auto cost = dt*rate;
  // Charge whole seconds in chronological order. Ignore the second straddling a
  // boundary so extra observations cannot change the result.
  const Time recovery = std::min(dt,std::max<Time>(0,e.reserve-2400*Energy::Scale)/rate);
  const Time empty = std::max<Time>(0,dt-(e.reserve+rate-1)/rate);
  e.depletionTicks = std::min(Energy::MaxTicks,std::max<Time>(0,e.depletionTicks-recovery)+4*empty);
  e.spent += cost;
  e.unmet += std::max<int64_t>(0,cost-e.reserve);
  e.reserve = std::max<int64_t>(0,e.reserve-cost);
  e.minimum = std::min(e.minimum,e.reserve);
  e.maxGap = std::max(e.maxGap,s.now-(e.lastMeal<0 ? w.startTime() : e.lastMeal));
  if(idx.needFood<needCount(w) && getNeedZone(s,needCount(w),npc,idx.needFood)>0)
    e.lowSeconds += dt;
  }

// Village pack weights and sources are documented in docs/society-food-variety.md.
int detail::productKcal(const Sim& sim,int index) {
  if(!sim.productMeals)
    return 0;
  constexpr auto rye = [](int grams) { return grams*91/35; };
  constexpr auto salami = [](int grams) { return grams*185/50; };
  switch(index) {
    case 0: return rye(500);
    case 1: return salami(400);
    case 2: return rye(250)+salami(150)+202+155; // 50 g cheddar and 250 ml milk
    default: throw std::invalid_argument("unknown village food product");
    }
  }

void consumeEnergy(Sim& sim, uint32_t npc, Time worked, Time span, int kcal) {
  if(npc>=sim.s.energy.size())
    return;
  updateEnergy(sim,npc);
  auto& e = sim.s.energy[npc];
  const auto portion = sim.portionKcal*Energy::Scale;
  const auto amount = kcal ? kcal*Energy::Scale : portion*worked/span;
  if(kcal && !sim.consumedProducts.empty()) {
    auto& products = sim.consumedProducts.at(npc);
    ++products.count;
    products.kcal += kcal;
    }
  // Close the old needs segment before the first full ration equivalent changes
  // the decay rate. The meal's usual appetite adjustment opens the slower segment.
  if(sim.satietyPercent>100 && e.intake<portion && e.intake+amount>=portion)
    detail::adjustNeedLevel(sim,npc,sim.world->socialIdx.needFood,0.0);
  e.intake += amount;
  e.lastMeal = sim.s.now;
  e.overflow += std::max<int64_t>(0,e.reserve+amount-Energy::Capacity);
  e.reserve = std::min(Energy::Capacity,e.reserve+amount);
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
  if(!s.energy.empty())
    updateEnergy(sim,npc);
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
  if(next>=NeverSimTime || (s.needHandle[npc]!=0 && s.needAt[npc]<=next))
    return;
  pushNeed(s,next,npc);
  s.needAt[npc] = toSimTime(next);
  }

// A new segment from now: the levels so far, the rates of what the NPC does now.
void segmentWith(Sim& sim, uint32_t npc, std::span<const double> decay, const double* preLevels) {
  auto& s = sim.s;
  const auto& w = *sim.world;
  const size_t n = needCount(w);
  if(!s.energy.empty())
    updateEnergy(sim,npc);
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
    cancelBody(s,npc);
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
  s.depart[npc] = 0;
  s.arrive[npc] = 0;
  s.flags[npc]  = uint8_t(s.flags[npc] & ~Moving);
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
    s.needState[npc]  = NoState;
    s.needSince[npc]  = toSimTime(s.now);
    s.needHandle[npc] = 0;
    s.needAt[npc]     = 0;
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
  return std::max<size_t>(64,(sim.s.needSince.empty() ? 3 : deciding(sim) ? 6 : 4)*n);
  }

void rebaseQueue(State& s) {
  thread_local std::vector<uint32_t> order;
  s.queue.collectLiveIndices(order);
  std::sort(order.begin(),order.end(),[&](uint32_t a, uint32_t b) {
    return s.queue.node(a).p.seq<s.queue.node(b).p.seq;
    });
  Seq next = 0;
  for(uint32_t idx:order) {
    const Seq oldKey = s.queue.node(idx).p.seq+1u;
    const Seq newSeq = next++;
    s.queue.setNodeSeq(idx,newSeq);
    const auto& p = s.queue.node(idx).p;
    if(p.kind()==Pending::Social) {
      const uint32_t i = p.npc();
      if(i<s.social.socialSeq.size() && s.social.socialSeq[i]==oldKey)
        s.social.socialSeq[i] = newSeq+1u;
      }
    }
  s.queueSeq = next;
  order.clear();
  }

Pending popQueue(State& s) {
  const Pending p = s.queue.popMin();
  ++s.processed;
  const uint32_t npc = p.npc();
  switch(p.kind()) {
    case Pending::Arrival:
    case Pending::Settle:
      s.bodyHandle[npc] = 0;
      break;
    case Pending::Need:
      s.needHandle[npc] = 0;
      break;
    case Pending::Activity:
      s.actHandle[npc] = 0;
      break;
    case Pending::Recheck:
      s.recheckHandle[npc] = 0;
      break;
    case Pending::RoutineChange:
    case Pending::Begin:
    case Pending::Social:
      break;
    }
  return p;
  }

void pushSingle(State& s, uint32_t& handle, Time t, uint32_t npc, Pending::Kind kind) {
  if(s.queueSeq>=0xF0000000u)
    rebaseQueue(s);
  const Seq id = s.queueSeq++;
  ++s.seq;
  const Pending p = Pending::make(toSimTime(t),id,npc,kind);
  if(handle!=0) {
    ++s.processed;
    s.queue.replace(handle-1u,p);
    } else {
    handle = s.queue.push(p)+1u;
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
  const Seq id = s.queueSeq++;
  ++s.seq;
  s.queue.push(Pending::make(toSimTime(t),id,npc,kind));
  return id;
  }

void pushBody(State& s, Time t, uint32_t npc, Pending::Kind kind) {
  pushSingle(s,s.bodyHandle[npc],t,npc,kind);
  }

void pushNeed(State& s, Time t, uint32_t npc) {
  pushSingle(s,s.needHandle[npc],t,npc,Pending::Need);
  }

void pushActivity(State& s, Time t, uint32_t npc) {
  pushSingle(s,s.actHandle[npc],t,npc,Pending::Activity);
  }

void pushRecheck(State& s, Time t, uint32_t npc) {
  pushSingle(s,s.recheckHandle[npc],t,npc,Pending::Recheck);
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
  if(npc<s.energy.size()) {
    updateEnergy(sim,npc);
    s.energy[npc].workLevel = s.energy[npc].depletion();
    }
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
  s.bodyHandle.resize(n);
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
    s.needHandle.resize(n);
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
  s.energy.clear();
  s.seq       = 0;
  s.queueSeq  = 0;
  s.processed = 0;
  s.emitted   = 0;
  s.rng.seed(seed);
  s.queue.clear();
  s.queue.initAt(toSimTime(s.now));
  s.events.clear();
  s.guests.clear();
  s.freeGuests.clear();
  s.guestSlotByResId.clear();
  s.travelGoals.clear();
  const size_t n = w.npcs.size();
  if(s.place.size()!=n) {
    s.place.resize(n); s.dest.resize(n); s.depart.resize(n); s.arrive.resize(n);
    s.bodyHandle.resize(n); s.entry.resize(n); s.stateEntry.resize(n); s.stateEnd.resize(n);
    s.state.resize(n); s.stateStart.resize(n); s.flags.resize(n);
    if(!s.needSince.empty()) {
      const size_t nn = needCount(w);
      s.needLevel.resize(n*nn); s.needZones.resize(n*needZoneStride(nn));
      s.needState.resize(n); s.needSince.resize(n); s.needHandle.resize(n); s.needAt.resize(n);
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
    s.bodyHandle[i] = 0;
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
    const Time nextQ = s.queue.minTime();
    const bool more = !s.queue.empty() && nextQ<=horizon;
    // Decisions asked at this second are handed out once every event of the second is played.
    if(decide && !s.asked.empty() && (!more || nextQ>s.now)) {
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
      if(expiry<=(more ? nextQ : horizon)) {
        if(sim.counter.relief!=NoNpc)
          creditCounter(sim,expiry);
        s.now = expiry;
        sim.sameSecCache.clear();
        expireFood(sim);
        continue;
        }
      }
    if(!more)
      break;
    const Pending p = popQueue(s);
    if(sim.sameSecCache.at!=-1 && sim.sameSecCache.at!=p.time)
      sim.sameSecCache.clear();
    if(sim.counter.relief!=NoNpc)
      creditCounter(sim,p.time);
    s.now = p.time;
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
      onNeed(sim,npc);
      continue;
      }
    if(kind==Pending::Activity) {
      onActivity(sim,npc);
      continue;
      }
    if(kind==Pending::Recheck) {
      onRecheck(sim,npc);
      continue;
      }
    if(kind==Pending::Social) {
      onSocialEvent(sim,npc);
      continue;
      }
    if(kind==Pending::Arrival)
      onArrival(sim,npc); else
      onSettle(sim,npc);
    }
  if(sim.counter.relief!=NoNpc)
    creditCounter(sim,std::max(s.now,horizon));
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
     snapshot.state.mode.empty()!=sim.s.mode.empty() ||
     (!sim.s.mode.empty() && snapshot.state.lastDecisionAt.size()!=total))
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
  updateEnergy(sim,npc);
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
  cancelBody(s,npc);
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
      cancelNeed(s,npc);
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
  cancelBody(s,npc);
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
  cancelBody(s,npc);
  s.state[npc]      = NoState;
  s.stateEntry[npc] = NoEntry;
  s.stateEnd[npc]   = NeverSimTime;
  s.stateStart[npc] = toSimTime(s.now);
  updateEnergy(sim,npc);
  s.flags[npc]      = uint8_t((s.needSince.empty() ? 0 : NeedInactive) | (npc<w.npcs.size() ? Absent : 0));
  socialOnPlaceChange(sim,npc,prevPlace,NoPoint);
  if(!s.needSince.empty()) {
    cancelNeed(s,npc);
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
    s.bodyHandle.push_back(0);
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
      s.needHandle.push_back(0);
      s.needAt.push_back(0);
      }
    if(deciding(sim)) {
      s.mode.push_back(uint8_t(Mode::Routine));
      s.want.push_back(0);
      s.deferred.push_back(0);
      s.actSlot.push_back(NoActSlot);
      s.actHandle.push_back(0);
      s.recheckHandle.push_back(0);
      s.routineTarget.push_back(NoObject);
      s.routineKind.push_back(NoKind);
      s.routineWait.push_back(0);
      s.forecastFor.push_back(NoSimTime);
      s.lastDecisionAt.push_back(NoSimTime);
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
  cancelBody(s,slot);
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
    cancelNeed(s,slot);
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
    cancelNeed(s,nativeSlot);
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
