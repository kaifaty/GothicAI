#include "waymatrix.h"
#include "loadprobe.h"
#include "wayheights.h"
#include "physics/dynamicworld.h"
#include "physics/worldcollisionmesh.h"
#include "physics/terrainqueries.h"
#include "sha256.h"
#include "basestore.h"

#include <Tempest/Log>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <limits>
#include <string_view>

#include "utils/dbgpainter.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world.h"
#include "settings.h"
#include "resources.h"

using namespace Tempest;

WayMatrix::WayMatrix(World &world, const asset::WayNet& dat)
  :world(world) {

  wayPoints.resize(dat.points.size());
  for(size_t i=0; i<wayPoints.size(); ++i){
    wayPoints[i] = WayPoint(*dat.points[i]);
    }

  edges.resize(dat.edges.size());
  if(!edges.empty() && !dat.points.empty()) {
    struct PointLookup final {
      const asset::WayPoint* ptr = nullptr;
      size_t                 idx = 0;
      };
    std::vector<PointLookup> pointPtrs;
    pointPtrs.reserve(dat.points.size());
    for(size_t i=0; i<dat.points.size(); ++i)
      pointPtrs.push_back({dat.points[i].get(), i});

    std::sort(pointPtrs.begin(), pointPtrs.end(), [](const PointLookup& a, const PointLookup& b) {
      if(a.ptr!=b.ptr)
        return std::less<const asset::WayPoint*>{}(a.ptr, b.ptr);
      return a.idx < b.idx;
      });

    const auto findPointIndex = [&](const asset::WayPoint* rawPtr) -> size_t {
      auto it = std::lower_bound(pointPtrs.begin(), pointPtrs.end(), rawPtr,
        [](const PointLookup& entry, const asset::WayPoint* ptr) {
          return std::less<const asset::WayPoint*>{}(entry.ptr, ptr);
          });
      if(it!=pointPtrs.end() && it->ptr==rawPtr)
        return it->idx;
      return dat.points.size();
      };

    for(size_t i=0; i<edges.size(); ++i){
      WayEdge e = {};
      e.a = findPointIndex(dat.edges[i].first.get());
      e.b = findPointIndex(dat.edges[i].second.get());
      edges[i] = e;
      }
    }

  pathHeap.reserve(256);
  beginScratch.reserve(32);
  pathScratch.reserve(256);
  }

const WayHeights::Profile* WayMatrix::tryGroundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                       float stepHeight,float slopeCos,std::string* error,bool cachedOnly) {
  if(heightCache==nullptr) {
    std::filesystem::path cacheRoot;
    if(!Resources::isStandaloneMode()) {
      try { cacheRoot=BaseStore::cacheRoot(); }
      catch(const std::exception&) { }
      }
    const auto inputs=Resources::wayHeightInputs(world.name(),world.hasJoinedPass());
    const auto& flags=Settings::physicsFlags();
    heightCache=std::make_unique<WayHeights>(cacheRoot,WayHeights::Key{inputs.baseFingerprint,
       std::filesystem::path(world.name()).stem().string(),inputs.contentFingerprint,
       uint32_t(flags.cloth)|(uint32_t(flags.movableVobs)<<1)|(uint32_t(!collisionMeshEnabled())<<3)});
    }
  return heightCache->tryProfile(from,to,stepHeight,slopeCos,*world.physic(),error,cachedOnly);
  }

const WayHeights::Profile& WayMatrix::groundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                   float stepHeight,float slopeCos) {
  std::string error;
  if(const auto* found=tryGroundProfile(from,to,stepHeight,slopeCos,&error))
    return *found;
  throw std::runtime_error(error);
  }

void WayMatrix::buildIndex(const CookedSet* neighbour,Vec3 shift,const CookedSet* addon,Vec3 addonShift) {
  const auto started = std::chrono::steady_clock::now();
  stats = {};
  std::filesystem::path cacheRoot;
  Resources::WayHeightInputs inputs;
  const auto* cacheEnabled = std::getenv("JIVAT_WAYHEIGHT_CACHE");
  if(!Resources::isStandaloneMode() && (cacheEnabled==nullptr || std::string_view(cacheEnabled)!="0")) {
    try {
      cacheRoot = BaseStore::cacheRoot();
      }
    catch(const std::exception&) {
      // An unavailable derived cache must not prevent the original ray queries.
      }
    inputs = Resources::wayHeightInputs(world.name(),world.hasJoinedPass());
    }
  auto* terrain=world.physic()->collision().terrainQueries();
  if(terrain && !inputs.contentFingerprint.empty()) {
    // Both height caches follow the catalogue generation, never the active cell.
    const auto& id=terrain->identity();
    Sha256 digest;
    digest.update(inputs.contentFingerprint.data(),inputs.contentFingerprint.size());
    digest.update(id.data(),id.size());
    inputs.contentFingerprint=digest.finish();
    }
  const auto& flags = Settings::physicsFlags();
  auto initial=std::make_unique<WayHeights>(cacheRoot,WayHeights::Key{inputs.baseFingerprint,
      std::filesystem::path(world.name()).stem().string(),inputs.contentFingerprint,
      uint32_t(flags.cloth) | (uint32_t(flags.movableVobs)<<1) | (uint32_t(!collisionMeshEnabled())<<3) |
      (uint32_t(neighbour!=nullptr)<<4) | (uint32_t(addon!=nullptr)<<5)});
  auto& heights=*initial;
  const auto keyed = std::chrono::steady_clock::now();
  std::vector<ChunkId> adjacent,island;
  if(terrain) {
    const auto request=[&](const auto& points) {
      for(const auto& point:points)
        if(!heights.cached(point)) {
          terrain->ready(point.position(),point.position());
          if(addon && world.inAddon(point.position())) {
            const auto local=point.position()-addonShift;
            island.push_back(ChunkId::fromPosition(local.x,local.z));
            }
          else if(neighbour) {
            const auto local=point.position()-shift;
            adjacent.push_back(ChunkId::fromPosition(local.x,local.z));
            }
          }
      };
    request(wayPoints);
    request(freePoints);
    request(startPoints);
    terrain->preparePending();
    heights.readProfiles();
    heightCache=std::move(initial);
    }
  indexPoints.clear();
  indexPoints.reserve(wayPoints.size() + freePoints.size() + startPoints.size());
  fpInd.clear();
  fpInd.reserve(freePoints.size());
  fpIndex.clear();
  const auto adjust=[&] {
    adjustWaypoints(wayPoints,heights);
    adjustWaypoints(freePoints,heights);
    adjustWaypoints(startPoints,heights);
    };
  auto withFloor=[&](const CookedSet* region,const std::vector<ChunkId>& cells,Vec3 offset,auto&& next) {
    if(cells.empty()) {
      next();
      return;
      }
    // The startup landscape covers only the starting map. Supply the other
    // floor for uncached casts and release it before the first solver step.
    auto& physics=*world.physic();
    auto pages=CollisionPages::open(*region);
    auto surface=StaticCollision::fromPages(pages,cells,{},physics.staticCollisionSplit());
    Matrix4x4 transform;
    transform.identity();
    transform.translate(offset);
    std::unique_ptr<CollisionWorld::CollisionBody> body;
    if(surface.landShape)
      body=physics.collision().addCollisionBody(surface.landShape,transform,0,DynamicWorld::C_Landscape,
                                               false,false,surface.land.get());
    next();
    };
  withFloor(neighbour,adjacent,shift,[&]{ withFloor(addon,island,addonShift,adjust); });
  const auto adjusted = std::chrono::steady_clock::now();
  std::sort(indexPoints.begin(),indexPoints.end(),[](const WayPoint* a,const WayPoint* b){
    return a->name<b->name;
    });

  for(auto& i:freePoints)
    fpInd.push_back(&i);

  std::sort(fpInd.begin(),fpInd.end(),[](const WayPoint* a,const WayPoint* b){
    return a->pos.x < b->pos.x;
    });

  rebuildFreePointIndex();

  for(auto& i:edges) {
    if(i.a<wayPoints.size() && i.b<wayPoints.size()) {
      auto& a = wayPoints[i.a];
      auto& b = wayPoints[i.b];

      a.connect(b);
      b.connect(a);
      }
    }

  const size_t wpCount = wayPoints.size();
  wpComponent.clear();
  wayHeuristicScale = 0.0;
  pathGen32 = 0;
  pathDist.assign(wpCount, 0);
  pathNodeGen.assign(wpCount, 0);
  pathParent.assign(wpCount, InvalidIdx);
  if(pathHeap.capacity() < 256)
    pathHeap.reserve(256);
  if(beginScratch.capacity() < 32)
    beginScratch.reserve(32);
  if(pathScratch.capacity() < 256)
    pathScratch.reserve(256);

  if(wpCount > 0 && wpCount < size_t(InvalidIdx)) {
    std::vector<uint32_t> parent(wpCount);
    std::vector<uint8_t>  rank(wpCount, 0);
    for(size_t i = 0; i < wpCount; ++i)
      parent[i] = uint32_t(i);

    const auto findRoot = [&](uint32_t x) -> uint32_t {
      uint32_t root = x;
      while(parent[root] != root)
        root = parent[root];
      while(parent[x] != root) {
        const uint32_t next = parent[x];
        parent[x] = root;
        x = next;
        }
      return root;
      };
    const auto unite = [&](uint32_t a, uint32_t b) {
      uint32_t ra = findRoot(a);
      uint32_t rb = findRoot(b);
      if(ra == rb)
        return;
      if(rank[ra] < rank[rb])
        std::swap(ra, rb);
      parent[rb] = ra;
      if(rank[ra] == rank[rb])
        ++rank[ra];
      };

    bool   scaleOk  = true;
    bool   hasEdges = false;
    double minRatio = 1.0;

    for(size_t u = 0; u < wpCount; ++u) {
      const Vec3& pu = wayPoints[u].pos;
      if(!std::isfinite(pu.x) || !std::isfinite(pu.y) || !std::isfinite(pu.z))
        scaleOk = false;
      for(const auto& c : wayPoints[u].connections()) {
        if(c.point == nullptr)
          continue;
        const std::ptrdiff_t vPtr = std::distance<const WayPoint*>(wayPoints.data(), c.point);
        if(vPtr < 0 || size_t(vPtr) >= wpCount)
          continue;
        const uint32_t v = uint32_t(vPtr);
        if(c.len < 0) {
          scaleOk = false;
          continue;
          }
        unite(uint32_t(u), v);
        hasEdges = true;
        if(scaleOk) {
          const Vec3& pv = wayPoints[v].pos;
          if(!std::isfinite(pv.x) || !std::isfinite(pv.y) || !std::isfinite(pv.z)) {
            scaleOk = false;
            } else {
            const double dx = double(pu.x) - double(pv.x);
            const double dy = double(pu.y) - double(pv.y);
            const double dz = double(pu.z) - double(pv.z);
            const double d  = std::sqrt(dx * dx + dy * dy + dz * dz);
            if(!std::isfinite(d) || d <= 0.0) {
              scaleOk = false;
              } else {
              const double ratio = double(c.len) / d;
              if(ratio < minRatio)
                minRatio = ratio;
              }
            }
          }
        }
      }

    wpComponent.resize(wpCount);
    for(size_t i = 0; i < wpCount; ++i)
      wpComponent[i] = findRoot(uint32_t(i));

    if(scaleOk && hasEdges && minRatio > 0.0)
      wayHeuristicScale = std::min(1.0, minRatio) * (1.0 - 1e-6);
    else
      wayHeuristicScale = 0.0;
    }

  wpKdTree.clear();
  if(!wayPoints.empty() && wayPoints.size()<size_t(InvalidIdx)) {
    wpKdTree.reserve(wayPoints.size());
    bool finiteOk = true;
    for(size_t i=0; i<wayPoints.size(); ++i) {
      const Vec3& p = wayPoints[i].pos;
      if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
        finiteOk = false;
        break;
        }
      wpKdTree.push_back(WpKdNode{p.x, p.y, p.z, uint32_t(i)});
      }
    if(!finiteOk)
      wpKdTree.clear();
    else
      buildKdTree(wpKdTree.data(), wpKdTree.size(), 0);
    }

  nextPointByX.clear();
  if(!indexPoints.empty() && indexPoints.size()<size_t(InvalidIdx)) {
    nextPointByX.reserve(indexPoints.size());
    bool finiteOk = true;
    for(size_t i=0; i<indexPoints.size(); ++i) {
      const Vec3 p = indexPoints[i]->position();
      if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
        finiteOk = false;
        break;
        }
      nextPointByX.push_back(NextPointEntry{p.x, p.y, p.z, uint32_t(i)});
      }
    if(!finiteOk) {
      nextPointByX.clear();
      } else {
      std::sort(nextPointByX.begin(), nextPointByX.end(),
        [](const NextPointEntry& a, const NextPointEntry& b) {
          if(a.x!=b.x)
            return a.x < b.x;
          return a.idx < b.idx;
          });
      }
    }

  const auto indexed = std::chrono::steady_clock::now();
  calculateLadderPoints();
  const auto ladders = std::chrono::steady_clock::now();
  heights.save();
  const auto finished = std::chrono::steady_clock::now();
  const auto ms = [](auto a, auto b) { return std::chrono::duration<double,std::milli>(b-a).count(); };
  stats = {indexPoints.size(),heights.hits(),heights.misses(),ms(started,keyed),ms(keyed,adjusted),
           ms(adjusted,indexed),ms(indexed,ladders),ms(started,finished),ms(ladders,finished)};
  Log::i("waypoints: ",world.name()," points=",stats.points," hits=",stats.hits," rays=",stats.misses,
         " key_ms=",stats.keyMs," adjust_ms=",stats.adjustMs," index_ms=",stats.indexMs,
         " ladders_ms=",stats.laddersMs," write_ms=",stats.writeMs," total_ms=",stats.totalMs);
  }

void WayMatrix::prepareFreePointVisibility() {
  // Placement resolves collisions and may offset an actor from its waypoint.
  // Capture sight across room boundaries at the actual starting position.
  const auto count=world.npcCount();
  for(uint32_t i=0;i<count;++i) {
    auto& npc=*world.npcById(i);
    if(!npc.logicalPhysics() || npc.isDead() || npc.inTransit())
      continue;
    const auto at=npc.centerPosition();
    auto it=std::lower_bound(fpInd.begin(),fpInd.end(),at.x-distanceThreshold,
                             [](const WayPoint* p,float x) { return p->pos.x<x; });
    const auto lift=Vec3(0,npc.navigationClearance()*.5f,0);
    const auto room=world.roomAt(npc.position()+lift);
    for(;it!=fpInd.end() && (*it)->pos.x<=at.x+distanceThreshold;++it) {
      auto& fp=**it;
      if(fp.qDistTo(at)>=distanceThreshold*distanceThreshold || world.roomAt(fp.groundPos+lift)==room)
        continue;
      if(npc.canRayHitPoint(fp.pos+Vec3(0,10,0)))
        fp.visibleFrom.push_back(npc.position());
      }
    }
  }

template<class KdNode>
void WayMatrix::buildKdTree(KdNode* nodes, size_t cnt, uint8_t depth) {
  if(cnt<=1)
    return;
  const uint8_t axis = uint8_t(depth % 3u);
  const size_t  mid  = cnt / 2;
  switch(axis) {
    case 0:
      std::nth_element(nodes, nodes + mid, nodes + cnt,
        [](const KdNode& a, const KdNode& b) { return a.x < b.x; });
      break;
    case 1:
      std::nth_element(nodes, nodes + mid, nodes + cnt,
        [](const KdNode& a, const KdNode& b) { return a.y < b.y; });
      break;
    default:
      std::nth_element(nodes, nodes + mid, nodes + cnt,
        [](const KdNode& a, const KdNode& b) { return a.z < b.z; });
      break;
    }
  if(mid>0)
    buildKdTree(nodes, mid, uint8_t(depth + 1u));
  if(mid+1<cnt)
    buildKdTree(nodes + mid + 1, cnt - mid - 1, uint8_t(depth + 1u));
  }

const WayPoint *WayMatrix::findWayPoint(const Vec3& at, const std::function<bool(const WayPoint&)>& filter) const {
  if(wayPoints.empty() || wpKdTree.size()!=wayPoints.size() ||
     !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) {
    const WayPoint* ret =nullptr;
    float           dist=std::numeric_limits<float>::max();
    for(auto& w:wayPoints) {
      const float l = (w.pos - at).quadLength();
      if(l>=dist)
        continue;
      if(!filter(w))
        continue;

      ret  = &w;
      dist = l;
      }
    return ret;
    }

  struct KdStackEntry final {
    size_t  lo       = 0;
    size_t  cnt      = 0;
    uint8_t depth    = 0;
    float   minDist2 = 0.f;
    };

  KdStackEntry stkBuf[64];
  int sp = 0;
  stkBuf[sp++] = KdStackEntry{0, wpKdTree.size(), 0, 0.f};

  float    bestDist = std::numeric_limits<float>::max();
  uint32_t bestIdx  = InvalidIdx;

  while(sp>0) {
    const KdStackEntry entry = stkBuf[--sp];
    if(entry.cnt==0 || entry.minDist2>bestDist)
      continue;

    const size_t    mid  = entry.cnt / 2;
    const WpKdNode& node = wpKdTree[entry.lo + mid];

    const Vec3  dp = Vec3(node.x, node.y, node.z) - at;
    const float l  = dp.quadLength();
    if(l<bestDist || (bestIdx!=InvalidIdx && l==bestDist && node.wpIdx<bestIdx)) {
      if(filter(wayPoints[node.wpIdx])) {
        bestDist = l;
        bestIdx  = node.wpIdx;
        }
      }

    const uint8_t axis = uint8_t(entry.depth % 3u);
    float diff = 0.f;
    switch(axis) {
      case 0:  diff = at.x - node.x; break;
      case 1:  diff = at.y - node.y; break;
      default: diff = at.z - node.z; break;
      }
    const float planeDist2 = diff * diff;

    const size_t leftLo   = entry.lo;
    const size_t leftCnt  = mid;
    const size_t rightLo  = entry.lo + mid + 1;
    const size_t rightCnt = entry.cnt - mid - 1;

    const bool   leftIsNear = (diff < 0.f);
    const size_t nearLo     = leftIsNear ? leftLo   : rightLo;
    const size_t nearCnt    = leftIsNear ? leftCnt  : rightCnt;
    const size_t farLo      = leftIsNear ? rightLo  : leftLo;
    const size_t farCnt     = leftIsNear ? rightCnt : leftCnt;

    const uint8_t nextDepth = uint8_t(entry.depth + 1u);
    if(farCnt>0 && planeDist2<=bestDist && sp<64)
      stkBuf[sp++] = KdStackEntry{farLo, farCnt, nextDepth, planeDist2};
    if(nearCnt>0 && entry.minDist2<=bestDist && sp<64)
      stkBuf[sp++] = KdStackEntry{nearLo, nearCnt, nextDepth, entry.minDist2};
    }

  return bestIdx!=InvalidIdx ? &wayPoints[bestIdx] : nullptr;
  }

size_t WayMatrix::findNearestWayPoints(const Vec3& at, float maxRadius,
                                       NearestWayPoint* out, size_t maxCount) const {
  if(out==nullptr || maxCount==0 || wayPoints.empty() || !(maxRadius>0.f) ||
     !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
    return 0;

  const float maxQDist = maxRadius * maxRadius;
  if(!(maxQDist>0.f))
    return 0;

  const size_t          limit = std::min(maxCount, wayPoints.size());
  uint32_t              idxStack[32];
  std::vector<uint32_t> idxHeap;
  uint32_t*             outIdx = idxStack;
  if(limit > 32) {
    idxHeap.resize(limit, 0);
    outIdx = idxHeap.data();
    }

  size_t count = 0;
  auto insertCandidate = [&](uint32_t idx, const WayPoint* wp, float qd) noexcept {
    if(wp->isFreePoint() || !(qd < maxQDist))
      return;
    size_t pos = 0;
    while(pos < count) {
      if(qd < out[pos].qDist || (qd == out[pos].qDist && idx > outIdx[pos]))
        break;
      ++pos;
      }
    if(pos >= limit)
      return;
    const size_t newCount = count < limit ? (count + 1) : limit;
    for(size_t k = newCount - 1; k > pos; --k) {
      out[k]    = out[k - 1];
      outIdx[k] = outIdx[k - 1];
      }
    out[pos]    = NearestWayPoint{wp, qd};
    outIdx[pos] = idx;
    count       = newCount;
    };

  if(wpKdTree.size()!=wayPoints.size()) {
    for(size_t i = 0; i < wayPoints.size(); ++i) {
      if(queryProbes!=nullptr) [[unlikely]]
        ++queryProbes->wpNearestNodesVisited;
      const auto& w  = wayPoints[i];
      const float qd = (w.position() - at).quadLength();
      if(qd < maxQDist && !w.isFreePoint()) {
        if(queryProbes!=nullptr) [[unlikely]]
          ++queryProbes->wpNearestCandidates;
        insertCandidate(uint32_t(i), &w, qd);
        }
      }
    return count;
    }

  struct KdStackEntry final {
    size_t  lo       = 0;
    size_t  cnt      = 0;
    uint8_t depth    = 0;
    float   minDist2 = 0.f;
    };

  auto isPruned = [&](float minDist2) noexcept -> bool {
    if(count < limit)
      return minDist2 >= maxQDist;
    return minDist2 > out[limit - 1].qDist;
    };

  KdStackEntry stkBuf[64];
  int sp = 0;
  stkBuf[sp++] = KdStackEntry{0, wpKdTree.size(), 0, 0.f};

  while(sp > 0) {
    const KdStackEntry entry = stkBuf[--sp];
    if(entry.cnt==0 || isPruned(entry.minDist2))
      continue;

    if(queryProbes!=nullptr) [[unlikely]]
      ++queryProbes->wpNearestNodesVisited;

    const size_t    mid  = entry.cnt / 2;
    const WpKdNode& node = wpKdTree[entry.lo + mid];

    const Vec3  dp = Vec3(node.x, node.y, node.z) - at;
    const float l  = dp.quadLength();
    if(l < maxQDist &&
       (count < limit || l < out[limit - 1].qDist ||
        (l == out[limit - 1].qDist && node.wpIdx > outIdx[limit - 1]))) {
      const auto& wp = wayPoints[node.wpIdx];
      if(!wp.isFreePoint()) {
        if(queryProbes!=nullptr) [[unlikely]]
          ++queryProbes->wpNearestCandidates;
        insertCandidate(node.wpIdx, &wp, l);
        }
      }

    const uint8_t axis = uint8_t(entry.depth % 3u);
    float diff = 0.f;
    switch(axis) {
      case 0:  diff = at.x - node.x; break;
      case 1:  diff = at.y - node.y; break;
      default: diff = at.z - node.z; break;
      }
    const float planeDist2  = diff * diff;
    const float farMinDist2 = std::max(entry.minDist2, planeDist2);

    const size_t leftLo   = entry.lo;
    const size_t leftCnt  = mid;
    const size_t rightLo  = entry.lo + mid + 1;
    const size_t rightCnt = entry.cnt - mid - 1;

    const bool   leftIsNear = (diff < 0.f);
    const size_t nearLo     = leftIsNear ? leftLo   : rightLo;
    const size_t nearCnt    = leftIsNear ? leftCnt  : rightCnt;
    const size_t farLo      = leftIsNear ? rightLo  : leftLo;
    const size_t farCnt     = leftIsNear ? rightCnt : leftCnt;

    const uint8_t nextDepth = uint8_t(entry.depth + 1u);
    if(farCnt>0 && !isPruned(farMinDist2) && sp<64)
      stkBuf[sp++] = KdStackEntry{farLo, farCnt, nextDepth, farMinDist2};
    if(nearCnt>0 && !isPruned(entry.minDist2) && sp<64)
      stkBuf[sp++] = KdStackEntry{nearLo, nearCnt, nextDepth, entry.minDist2};
    }

  return count;
  }

const WayPoint *WayMatrix::findFreePoint(const Vec3& at, std::string_view name, const std::function<bool(const WayPoint&)>& filter) const {
  auto&  index = findFpIndex(name);
  return findFreePoint(at,index,filter);
  }

const WayPoint *WayMatrix::findNextPoint(const Vec3& at) const {
  if(indexPoints.empty() || nextPointByX.size()!=indexPoints.size() ||
     !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) {
    const WayPoint* ret   = nullptr;
    float           dist  = distanceThreshold;

    dist*=dist;
    for(auto pw:indexPoints){
      auto& w  = *pw;
      auto  dp = w.position()-at;
      float l  = dp.quadLength();

      if(l<dist && !w.isLocked()) {
        ret  = &w;
        dist = l;
        }
      }
    return ret;
    }

  float       dist    = distanceThreshold * distanceThreshold;
  uint32_t    bestIdx = InvalidIdx;
  const float loX     = at.x - distanceThreshold - 1.f;
  const float hiX     = at.x + distanceThreshold + 1.f;

  auto it = std::lower_bound(nextPointByX.begin(), nextPointByX.end(), loX,
    [](const NextPointEntry& e, float v) { return e.x < v; });
  auto end = std::upper_bound(it, nextPointByX.end(), hiX,
    [](float v, const NextPointEntry& e) { return v < e.x; });

  for(; it!=end; ++it) {
    const Vec3  dp = Vec3(it->x, it->y, it->z) - at;
    const float l  = dp.quadLength();
    if(l<dist || (bestIdx!=InvalidIdx && l==dist && it->idx<bestIdx)) {
      if(!indexPoints[it->idx]->isLocked()) {
        dist    = l;
        bestIdx = it->idx;
        }
      }
    }
  return bestIdx!=InvalidIdx ? indexPoints[bestIdx] : nullptr;
  }

void WayMatrix::addFreePoint(const Vec3& pos, const Vec3& dir, std::string_view name) {
  freePoints.emplace_back(pos,dir,name,true);
  freePointsByName.clear();
  fpIndex.clear();
  }

void WayMatrix::rebuildFreePointIndex() {
  freePointsByName.clear();
  freePointsByName.reserve(freePoints.size());
  for(const auto& i:freePoints)
    freePointsByName.push_back(&i);
  std::sort(freePointsByName.begin(),freePointsByName.end(),[](const WayPoint* a,const WayPoint* b){
    if(a->name!=b->name)
      return a->name<b->name;
    return std::less<const WayPoint*>{}(a,b);
    });
  }

template<bool CountSteps>
int WayMatrix::freePointOrdinalImpl(const WayPoint& point, size_t* steps) const {
  if(!point.isFreePoint() || freePoints.empty())
    return 0;
  if(freePointsByName.size()!=freePoints.size()) {
    int ordinal = 0;
    for(const auto& p:freePoints) {
      if constexpr(CountSteps)
        ++(*steps);
      if(!p.isFreePoint() || p.name!=point.name)
        continue;
      ++ordinal;
      if(&p==&point)
        return ordinal;
      }
    return 0;
    }
  auto first = std::lower_bound(freePointsByName.begin(),freePointsByName.end(),point.name,
    [&](const WayPoint* a, std::string_view b) {
      if constexpr(CountSteps)
        ++(*steps);
      return a->name<b;
      });
  if(first==freePointsByName.end() || (*first)->name!=point.name)
    return 0;
  if constexpr(CountSteps)
    ++(*steps);
  if(*first==&point)
    return 1;
  auto pos = std::lower_bound(first+1,freePointsByName.end(),&point,
    [&](const WayPoint* a, const WayPoint* b) {
      if constexpr(CountSteps)
        ++(*steps);
      if(a->name!=b->name)
        return a->name<b->name;
      return std::less<const WayPoint*>{}(a,b);
      });
  if(pos!=freePointsByName.end() && *pos==&point) {
    const auto diff = pos - first;
    if(diff<std::numeric_limits<int>::max())
      return int(diff) + 1;
    }
  return 0;
  }

template<bool CountSteps>
const WayPoint* WayMatrix::findFreePointByOrdinalImpl(std::string_view name, int ordinal, size_t* steps) const {
  if(ordinal<=0 || freePoints.empty())
    return nullptr;
  if(freePointsByName.size()!=freePoints.size()) {
    int cur = 0;
    for(const auto& p:freePoints) {
      if constexpr(CountSteps)
        ++(*steps);
      if(p.isFreePoint() && p.name==name && ++cur==ordinal)
        return &p;
      }
    return nullptr;
    }
  auto it = std::lower_bound(freePointsByName.begin(),freePointsByName.end(),name,
    [&](const WayPoint* a, std::string_view b) {
      if constexpr(CountSteps)
        ++(*steps);
      return a->name<b;
      });
  const size_t offset = size_t(ordinal - 1);
  if(size_t(freePointsByName.end() - it)<=offset)
    return nullptr;
  if constexpr(CountSteps)
    ++(*steps);
  const WayPoint* cand = *(it + std::ptrdiff_t(offset));
  return (cand->name==name && cand->isFreePoint()) ? cand : nullptr;
  }

int WayMatrix::freePointOrdinal(const WayPoint& point) const {
  if(lookupStepsProbe!=nullptr) [[unlikely]]
    return freePointOrdinalImpl<true>(point,lookupStepsProbe);
  return freePointOrdinalImpl<false>(point,nullptr);
  }

const WayPoint* WayMatrix::findFreePointByOrdinal(std::string_view name, int ordinal) const {
  if(lookupStepsProbe!=nullptr) [[unlikely]]
    return findFreePointByOrdinalImpl<true>(name,ordinal,lookupStepsProbe);
  return findFreePointByOrdinalImpl<false>(name,ordinal,nullptr);
  }

void WayMatrix::addStartPoint(const Vec3& pos, const Vec3& dir, std::string_view name) {
  startPoints.emplace_back(pos,dir,name,true);
  }

const WayPoint &WayMatrix::startPoint() const {
  if(startPoints.size()>0)
    return startPoints[0];

  for(auto& i:freePoints)
    if(i.name=="START_GOTHIC2")
      return i;

  for(auto& i:freePoints)
    if(i.name=="START")
      return i;

  static WayPoint p(Vec3(),"START");
  return p;
  }

const WayPoint& WayMatrix::deadPoint() const {
  auto it = std::lower_bound(indexPoints.begin(), indexPoints.end(), std::string_view("TOT"),
    [](const WayPoint* a, std::string_view b) {
      return a->name < b;
      });
  if(it!=indexPoints.end() && (*it)->name=="TOT")
    return **it;
  static WayPoint p(Vec3(-1000,-1000,-1000),"TOT");
  return p;
  }

const WayPoint* WayMatrix::findWayPoint(std::string_view name) const {
  auto it = std::lower_bound(indexPoints.begin(),indexPoints.end(),name,[](const WayPoint* a, std::string_view b){
    return a->name<b;
    });
  if(it!=indexPoints.end() && !(*it)->isFreePoint() && name==(*it)->name)
    return *it;
  return nullptr;
  }

const WayPoint* WayMatrix::findPoint(std::string_view name, bool inexact) const {
  LoadProbe::Startup::Detail::Scope detail("find_point",[&]{return std::string(name);});
  if(name.empty())
    return nullptr;
  for(size_t i=0; i<startPoints.size(); ++i) {
    auto& sp = startPoints[startPoints.size()-1-i];
    if(name==sp.name)
      return &sp;
    }
  auto it = std::lower_bound(indexPoints.begin(),indexPoints.end(),name,[](const WayPoint* a, std::string_view b){
    return a->name<b;
    });
  if(it!=indexPoints.end() && name==(*it)->name)
    return *it;
  if(!inexact)
    return nullptr;
  for(auto i:indexPoints)
    if(i->checkName(name))
      return i;
  return nullptr;
  }

void WayMatrix::marchPoints(DbgPainter &p) const {
  static bool ddraw=false;
  if(!ddraw)
    return;
  static bool fp = true;
  static bool sp = false;
  auto *ppoints = &wayPoints;
  if (fp)
    ppoints = &freePoints;
  if (sp)
    ppoints = &startPoints;

  auto &points = *ppoints;
  int id = 0;
  for(auto& i:points) {
    float x = i.pos.x, y = i.pos.y, z = i.pos.z;
    p.mvp.project(x,y,z);
    if(z<0.f || z>1.f)
      continue;

    x = (0.5f*x+0.5f)*float(p.w);
    y = (0.5f*y+0.5f)*float(p.h);

    p.setBrush(Tempest::Color(1,0,0,1));
    p.painter.drawRect(int(x),int(y),4,4);

    p.drawText(int(x),int(y),(i.name+" #"+std::to_string(id)).c_str());
    ++id;
    }
  }

void WayMatrix::adjustWaypoints(std::vector<WayPoint>& wp, WayHeights& heights) {
  for(auto& w:wp) {
    heights.adjust(w,*world.physic());
    indexPoints.push_back(&w);
    }
  }

void WayMatrix::calculateLadderPoints() {
  static constexpr float dist = 100.f;

  struct LadderEdgeItem final {
    float    minX = 0.f, minY = 0.f, minZ = 0.f;
    float    maxX = 0.f, maxY = 0.f, maxZ = 0.f;
    float    midX = 0.f, midY = 0.f, midZ = 0.f;
    uint32_t edgeIdx = 0;
    };
  struct LadderBvhNode final {
    float    minX = 0.f, minY = 0.f, minZ = 0.f;
    float    maxX = 0.f, maxY = 0.f, maxZ = 0.f;
    uint32_t minEdgeIdx  = 0;
    uint32_t leftOrStart = 0;
    uint32_t right       = 0;
    uint32_t count       = 0;
    };

  const size_t wpCount = wayPoints.size();
  bool         bvhAttempted = false;
  bool         bvhActive    = false;
  std::vector<LadderEdgeItem> bvhItems;
  std::vector<LadderBvhNode>  bvhNodes;
  std::vector<uint32_t>       nonFiniteEdges;

  const auto initBvh = [&]() {
    bvhAttempted = true;
    if(edges.size() <= 64 || edges.size() >= size_t(InvalidIdx) || wpCount == 0)
      return;

    bvhItems.reserve(edges.size());
    for(size_t i = 0; i < edges.size(); ++i) {
      const auto& e = edges[i];
      if(e.a >= wpCount || e.b >= wpCount || e.a == e.b)
        continue;
      const Vec3 posA = wayPoints[e.a].position();
      const Vec3 posB = wayPoints[e.b].position();
      const uint32_t edgeIdx = uint32_t(i);
      if(!std::isfinite(posA.x) || !std::isfinite(posA.y) || !std::isfinite(posA.z) ||
         !std::isfinite(posB.x) || !std::isfinite(posB.y) || !std::isfinite(posB.z)) {
        nonFiniteEdges.push_back(edgeIdx);
        continue;
        }
      const float maxCoord = std::max({std::abs(posA.x), std::abs(posA.y), std::abs(posA.z),
                                       std::abs(posB.x), std::abs(posB.y), std::abs(posB.z),
                                       1000.f});
      const float pad = 1e-5f * maxCoord;
      LadderEdgeItem item;
      item.minX    = std::min(posA.x, posB.x) - pad;
      item.minY    = std::min(posA.y, posB.y) - pad;
      item.minZ    = std::min(posA.z, posB.z) - pad;
      item.maxX    = std::max(posA.x, posB.x) + pad;
      item.maxY    = std::max(posA.y, posB.y) + pad;
      item.maxZ    = std::max(posA.z, posB.z) + pad;
      item.midX    = 0.5f * (posA.x + posB.x);
      item.midY    = 0.5f * (posA.y + posB.y);
      item.midZ    = 0.5f * (posA.z + posB.z);
      item.edgeIdx = edgeIdx;
      bvhItems.push_back(item);
      }

    if(bvhItems.empty())
      return;

    bvhNodes.reserve(bvhItems.size());
    const auto buildBvh = [&](auto& self, uint32_t lo, uint32_t cnt) -> uint32_t {
      float minX = bvhItems[lo].minX, minY = bvhItems[lo].minY, minZ = bvhItems[lo].minZ;
      float maxX = bvhItems[lo].maxX, maxY = bvhItems[lo].maxY, maxZ = bvhItems[lo].maxZ;
      float cMinX = bvhItems[lo].midX, cMinY = bvhItems[lo].midY, cMinZ = bvhItems[lo].midZ;
      float cMaxX = cMinX, cMaxY = cMinY, cMaxZ = cMinZ;
      uint32_t minEdge = bvhItems[lo].edgeIdx;

      for(uint32_t k = 1; k < cnt; ++k) {
        const auto& it = bvhItems[lo + k];
        minX = std::min(minX, it.minX);
        minY = std::min(minY, it.minY);
        minZ = std::min(minZ, it.minZ);
        maxX = std::max(maxX, it.maxX);
        maxY = std::max(maxY, it.maxY);
        maxZ = std::max(maxZ, it.maxZ);
        cMinX = std::min(cMinX, it.midX);
        cMinY = std::min(cMinY, it.midY);
        cMinZ = std::min(cMinZ, it.midZ);
        cMaxX = std::max(cMaxX, it.midX);
        cMaxY = std::max(cMaxY, it.midY);
        cMaxZ = std::max(cMaxZ, it.midZ);
        minEdge = std::min(minEdge, it.edgeIdx);
        }

      if(cnt <= 8u) {
        const auto firstIt = bvhItems.begin() + std::ptrdiff_t(lo);
        const auto lastIt  = firstIt + std::ptrdiff_t(cnt);
        std::sort(firstIt, lastIt, [](const LadderEdgeItem& a, const LadderEdgeItem& b) {
          return a.edgeIdx < b.edgeIdx;
          });
        const uint32_t nodeIdx = uint32_t(bvhNodes.size());
        bvhNodes.push_back(LadderBvhNode{minX, minY, minZ, maxX, maxY, maxZ, minEdge, lo, 0u, cnt});
        return nodeIdx;
        }

      const float extX = cMaxX - cMinX;
      const float extY = cMaxY - cMinY;
      const float extZ = cMaxZ - cMinZ;
      const uint8_t axis = (extX >= extY && extX >= extZ) ? 0u : (extY >= extZ ? 1u : 2u);

      const uint32_t mid     = cnt / 2u;
      const auto     firstIt = bvhItems.begin() + std::ptrdiff_t(lo);
      const auto     midIt   = firstIt + std::ptrdiff_t(mid);
      const auto     lastIt  = firstIt + std::ptrdiff_t(cnt);
      std::nth_element(firstIt, midIt, lastIt, [axis](const LadderEdgeItem& a, const LadderEdgeItem& b) {
        const float ca = (axis == 0u) ? a.midX : (axis == 1u ? a.midY : a.midZ);
        const float cb = (axis == 0u) ? b.midX : (axis == 1u ? b.midY : b.midZ);
        if(ca != cb)
          return ca < cb;
        return a.edgeIdx < b.edgeIdx;
        });

      const uint32_t nodeIdx = uint32_t(bvhNodes.size());
      bvhNodes.emplace_back();
      const uint32_t leftIdx  = self(self, lo, mid);
      const uint32_t rightIdx = self(self, lo + mid, cnt - mid);
      bvhNodes[nodeIdx] = LadderBvhNode{
        minX, minY, minZ, maxX, maxY, maxZ,
        std::min(bvhNodes[leftIdx].minEdgeIdx, bvhNodes[rightIdx].minEdgeIdx),
        leftIdx, rightIdx, 0u
        };
      return nodeIdx;
      };

    (void)buildBvh(buildBvh, 0u, uint32_t(bvhItems.size()));
    bvhActive = !bvhNodes.empty();
    };

  for(uint32_t i=0;;++i) {
    auto inter = world.mobsiById(i);
    if(inter==nullptr)
      break;
    if(!inter->isLadder())
      continue;
    if(!bvhAttempted)
      initBvh();

    const auto box = inter->bBox();
    const auto matchEdge = [&](size_t edgeIdx) -> bool {
      const auto& e    = edges[edgeIdx];
      const auto& a    = wayPoints[e.a];
      const auto& b    = wayPoints[e.b];
      const Vec3  posA = a.position();
      const Vec3  posB = b.position();
      Vec3        dTopA = box[1] - posA;
      Vec3        dBotA = box[0] - posA;
      const Vec3  dBA   = posB - posA;
      if(dBA.x<0)
        std::swap(dTopA.x,dBotA.x);
      if(dBA.y<0)
        std::swap(dTopA.y,dBotA.y);
      if(dBA.z<0)
        std::swap(dTopA.z,dBotA.z);
      const float max = std::min({dTopA.x/dBA.x,dTopA.y/dBA.y,dTopA.z/dBA.z});
      const float min = std::max({dBotA.x/dBA.x,dBotA.y/dBA.y,dBotA.z/dBA.z});
      if(max<min || max<0.f || min>1.f)
        return false;
      const float dy = 0.5f * std::abs(box[0].y+box[1].y-posA.y-posB.y);
      return dy<dist;
      };

    if(!bvhActive) {
      for(size_t edgeIdx = 0; edgeIdx < edges.size(); ++edgeIdx) {
        const auto& e = edges[edgeIdx];
        if(e.a>=wpCount || e.b>=wpCount || e.a==e.b)
          continue;
        if(queryProbes != nullptr) [[unlikely]]
          ++queryProbes->ladderEdgeChecks;
        if(matchEdge(edgeIdx)) {
          wayPoints[e.a].ladder = inter;
          wayPoints[e.b].ladder = inter;
          break;
          }
        }
      continue;
      }

    const bool boxFinite =
      std::isfinite(box[0].x) && std::isfinite(box[0].y) && std::isfinite(box[0].z) &&
      std::isfinite(box[1].x) && std::isfinite(box[1].y) && std::isfinite(box[1].z);

    uint32_t bestEdgeIdx = InvalidIdx;
    uint32_t stkBuf[64];
    int      sp = 0;
    stkBuf[sp++] = 0u;

    while(sp > 0) {
      const uint32_t nodeIdx = stkBuf[--sp];
      const auto&    node    = bvhNodes[nodeIdx];
      if(node.minEdgeIdx >= bestEdgeIdx)
        continue;
      if(boxFinite && (node.maxX < box[0].x || node.minX > box[1].x ||
                       node.maxY < box[0].y || node.minY > box[1].y ||
                       node.maxZ < box[0].z || node.minZ > box[1].z))
        continue;
      if(queryProbes != nullptr) [[unlikely]]
        ++queryProbes->ladderTreeVisits;

      if(node.count > 0u) {
        const uint32_t endIt = node.leftOrStart + node.count;
        for(uint32_t k = node.leftOrStart; k < endIt; ++k) {
          const auto& item = bvhItems[k];
          if(item.edgeIdx >= bestEdgeIdx)
            break;
          if(boxFinite && (item.maxX < box[0].x || item.minX > box[1].x ||
                           item.maxY < box[0].y || item.minY > box[1].y ||
                           item.maxZ < box[0].z || item.minZ > box[1].z))
            continue;
          if(queryProbes != nullptr) [[unlikely]]
            ++queryProbes->ladderEdgeChecks;
          if(matchEdge(item.edgeIdx)) {
            bestEdgeIdx = item.edgeIdx;
            break;
            }
          }
        } else {
        const uint32_t leftIdx  = node.leftOrStart;
        const uint32_t rightIdx = node.right;
        const uint32_t leftMin  = bvhNodes[leftIdx].minEdgeIdx;
        const uint32_t rightMin = bvhNodes[rightIdx].minEdgeIdx;
        if(leftMin <= rightMin) {
          if(rightMin < bestEdgeIdx && sp < 64)
            stkBuf[sp++] = rightIdx;
          if(leftMin < bestEdgeIdx && sp < 64)
            stkBuf[sp++] = leftIdx;
          } else {
          if(leftMin < bestEdgeIdx && sp < 64)
            stkBuf[sp++] = leftIdx;
          if(rightMin < bestEdgeIdx && sp < 64)
            stkBuf[sp++] = rightIdx;
          }
        }
      }

    for(uint32_t edgeIdx : nonFiniteEdges) {
      if(edgeIdx >= bestEdgeIdx)
        break;
      if(queryProbes != nullptr) [[unlikely]]
        ++queryProbes->ladderEdgeChecks;
      if(matchEdge(edgeIdx)) {
        bestEdgeIdx = edgeIdx;
        break;
        }
      }

    if(bestEdgeIdx != InvalidIdx) {
      const auto& e = edges[bestEdgeIdx];
      wayPoints[e.a].ladder = inter;
      wayPoints[e.b].ladder = inter;
      }
    }
  }

const WayMatrix::FpIndex &WayMatrix::findFpIndex(std::string_view name) const {
  auto it = std::lower_bound(fpIndex.begin(),fpIndex.end(),name,[](const FpIndex& l, std::string_view r){
    return l.key<r;
    });
  if(it!=fpIndex.end() && it->key==name){
    return *it;
    }

  FpIndex id;
  id.key = name;
  if(!name.empty()) {
    bool useKd = (freePoints.size() < size_t(InvalidIdx));
    for(size_t i = 0; i < freePoints.size(); ++i) {
      const auto& w = freePoints[i];
      if(!w.checkName(name))
        continue;
      if(useKd) {
        const Vec3& p = w.pos;
        if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
          useKd = false;
          id.kdTree.clear();
          } else {
          id.kdTree.push_back(FpKdNode{p.x, p.y, p.z, uint32_t(i)});
          }
        }
      }
    if(useKd) {
      if(!id.kdTree.empty())
        buildKdTree(id.kdTree.data(), id.kdTree.size(), 0);
      } else {
      for(const auto& w : freePoints) {
        if(w.checkName(name))
          id.index.push_back(&w);
        }
      }
    }

  it = fpIndex.insert(it,std::move(id));
  return *it;
  }

const WayPoint *WayMatrix::findFreePoint(const Vec3& at, const FpIndex& ind,
                                         const std::function<bool(const WayPoint&)>& filter) const {
  if(ind.kdTree.empty() && ind.index.empty())
    return nullptr;
  if(!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
    return nullptr;

  if(ind.kdTree.empty()) {
    const WayPoint* ret  = nullptr;
    float           dist = distanceThreshold * distanceThreshold;
    for(const WayPoint* pw : ind.index) {
      const auto& w = *pw;
      if(!w.isFreePoint())
        continue;
      if(!std::isfinite(w.pos.x) || !std::isfinite(w.pos.y) || !std::isfinite(w.pos.z))
        continue;
      const float l = (w.pos - at).quadLength();
      if(!(l < dist))
        continue;
      if(queryProbes != nullptr) [[unlikely]]
        ++queryProbes->fpCandidates;
      if(!filter(w))
        continue;
      ret  = &w;
      dist = l;
      }
    return ret;
    }

  struct KdStackEntry final {
    size_t  lo       = 0;
    size_t  cnt      = 0;
    uint8_t depth    = 0;
    float   minDist2 = 0.f;
    };

  KdStackEntry stkBuf[64];
  int sp = 0;
  stkBuf[sp++] = KdStackEntry{0, ind.kdTree.size(), 0, 0.f};

  float    bestDist = distanceThreshold * distanceThreshold;
  uint32_t bestIdx  = InvalidIdx;

  while(sp > 0) {
    const KdStackEntry entry = stkBuf[--sp];
    if(entry.cnt == 0 || entry.minDist2 > bestDist || (bestIdx == InvalidIdx && entry.minDist2 >= bestDist))
      continue;

    if(queryProbes != nullptr) [[unlikely]]
      ++queryProbes->fpNodesVisited;

    const size_t    mid  = entry.cnt / 2;
    const FpKdNode& node = ind.kdTree[entry.lo + mid];

    const Vec3  dp     = Vec3(node.x, node.y, node.z) - at;
    const float l      = dp.quadLength();
    const bool  distOk = (l < bestDist) || (bestIdx != InvalidIdx && l == bestDist && node.fpIdx < bestIdx);
    if(distOk) {
      if(queryProbes != nullptr) [[unlikely]]
        ++queryProbes->fpCandidates;
      const WayPoint& w = freePoints[node.fpIdx];
      if(w.isFreePoint() && filter(w)) {
        bestDist = l;
        bestIdx  = node.fpIdx;
        }
      }

    const uint8_t axis = uint8_t(entry.depth % 3u);
    float diff = 0.f;
    switch(axis) {
      case 0:  diff = at.x - node.x; break;
      case 1:  diff = at.y - node.y; break;
      default: diff = at.z - node.z; break;
      }
    const float planeDist2  = diff * diff;
    const float farMinDist2 = std::max(entry.minDist2, planeDist2);

    const size_t leftLo   = entry.lo;
    const size_t leftCnt  = mid;
    const size_t rightLo  = entry.lo + mid + 1;
    const size_t rightCnt = entry.cnt - mid - 1;

    const bool   leftIsNear = (diff < 0.f);
    const size_t nearLo     = leftIsNear ? leftLo   : rightLo;
    const size_t nearCnt    = leftIsNear ? leftCnt  : rightCnt;
    const size_t farLo      = leftIsNear ? rightLo  : leftLo;
    const size_t farCnt     = leftIsNear ? rightCnt : leftCnt;

    const uint8_t nextDepth = uint8_t(entry.depth + 1u);
    if(farCnt > 0 && sp < 64 && (farMinDist2 < bestDist || (bestIdx != InvalidIdx && farMinDist2 <= bestDist)))
      stkBuf[sp++] = KdStackEntry{farLo, farCnt, nextDepth, farMinDist2};
    if(nearCnt > 0 && sp < 64 && (entry.minDist2 < bestDist || (bestIdx != InvalidIdx && entry.minDist2 <= bestDist)))
      stkBuf[sp++] = KdStackEntry{nearLo, nearCnt, nextDepth, entry.minDist2};
    }

  return bestIdx != InvalidIdx ? &freePoints[bestIdx] : nullptr;
  }

WayPath WayMatrix::wayTo(const WayPoint** begin, size_t beginSz, const Tempest::Vec3 exactBegin, const WayPoint& end) const {
  if(beginSz==0)
    return WayPath();

  const size_t         wpCount = wayPoints.size();
  const std::ptrdiff_t endId   = wpCount==0 || end.isFreePoint() ? std::ptrdiff_t(-1) : std::distance<const WayPoint*>(wayPoints.data(), &end);
  if(endId<0 || size_t(endId)>=wpCount) {
    if(!end.isConnected()) {
      // free-point
      WayPath ret;
      ret.add(end);
      return ret;
      }
    return WayPath();
    }

  if(begin==nullptr || wpCount>=size_t(InvalidIdx))
    return WayPath();

  const uint32_t endIdx        = uint32_t(endId);
  const bool     hasComponents = (wpComponent.size() == wpCount);
  const uint32_t endComp       = hasComponents ? wpComponent[endIdx] : 0u;

  uint32_t targetIdx = InvalidIdx;
  if(beginSz == 1) {
    if(begin[0] == nullptr)
      return WayPath();
    const std::ptrdiff_t bId = std::distance<const WayPoint*>(wayPoints.data(), begin[0]);
    if(bId < 0 || size_t(bId) >= wpCount)
      return WayPath();
    targetIdx = uint32_t(bId);
    if(hasComponents && wpComponent[targetIdx] != endComp)
      return WayPath();
    if(targetIdx == endIdx) {
      WayPath ret;
      ret.add(end);
      return ret;
      }
    } else {
    beginScratch.clear();
    for(size_t i = 0; i < beginSz; ++i) {
      if(begin[i] == nullptr)
        continue;
      const std::ptrdiff_t bId = std::distance<const WayPoint*>(wayPoints.data(), begin[i]);
      if(bId < 0 || size_t(bId) >= wpCount)
        continue;
      const uint32_t wpIdx = uint32_t(bId);
      if(hasComponents && wpComponent[wpIdx] != endComp)
        continue;
      bool dup = false;
      for(const auto& entry : beginScratch) {
        if(entry.wpIdx == wpIdx) {
          dup = true;
          break;
          }
        }
      if(dup)
        continue;
      const float            rawLen    = (exactBegin - wayPoints[wpIdx].position()).length();
      static constexpr float kTwoPow31 = 2147483648.0f;
      static constexpr float kTwoPow63 = 9223372036854775808.0f;
      int64_t                offset    = 0;
      if(std::isfinite(rawLen)) {
        if(rawLen >= -kTwoPow31 && rawLen < kTwoPow31)
          offset = int64_t(int(rawLen));
        else if(rawLen >= kTwoPow63)
          offset = std::numeric_limits<int64_t>::max();
        else if(rawLen < -kTwoPow63)
          offset = std::numeric_limits<int64_t>::min();
        else
          offset = int64_t(rawLen);
        }
      beginScratch.push_back(WayBeginEntry{wpIdx, offset, i, false});
      }
    if(beginScratch.empty())
      return WayPath();
    }

  if(pathDist.size() != wpCount || pathNodeGen.size() != wpCount || pathParent.size() != wpCount) {
    pathDist.assign(wpCount, 0);
    pathNodeGen.assign(wpCount, 0);
    pathParent.assign(wpCount, InvalidIdx);
    pathGen32 = 0;
    }

  if(++pathGen32 == 0) {
    pathGen32 = 1;
    std::fill(pathNodeGen.begin(), pathNodeGen.end(), 0u);
    }

  const double hScale = (beginSz == 1) ? wayHeuristicScale : 0.0;
  Vec3 targetPos{};
  bool useHeuristic = false;
  if(hScale > 0.0) {
    targetPos    = wayPoints[targetIdx].pos;
    useHeuristic = std::isfinite(targetPos.x) && std::isfinite(targetPos.y) && std::isfinite(targetPos.z);
    }
  const auto heuristic = [&](uint32_t idx) -> double {
    if(!useHeuristic || idx == targetIdx)
      return 0.0;
    const Vec3& p = wayPoints[idx].pos;
    if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
      return 0.0;
    const double dx = double(p.x) - double(targetPos.x);
    const double dy = double(p.y) - double(targetPos.y);
    const double dz = double(p.z) - double(targetPos.z);
    const double d  = std::sqrt(dx * dx + dy * dy + dz * dz);
    return std::isfinite(d) ? (hScale * d) : 0.0;
    };

  const auto heapGreater = [](const PathHeapNode& a, const PathHeapNode& b) noexcept {
    if(a.f != b.f)
      return a.f > b.f;
    if(a.g != b.g)
      return a.g < b.g;
    return a.idx > b.idx;
    };

  pathHeap.clear();
  pathDist[endIdx]    = 0;
  pathNodeGen[endIdx] = pathGen32;
  pathParent[endIdx]  = InvalidIdx;
  pathHeap.push_back(PathHeapNode{beginSz == 1 ? heuristic(endIdx) : 0.0, 0, endIdx});

  uint32_t firstIdx = InvalidIdx;

  if(beginSz == 1) {
    while(!pathHeap.empty()) {
      std::pop_heap(pathHeap.begin(), pathHeap.end(), heapGreater);
      const PathHeapNode cur = pathHeap.back();
      pathHeap.pop_back();

      if(cur.g > pathDist[cur.idx])
        continue;

      if(queryProbes != nullptr) [[unlikely]]
        ++queryProbes->wayToExpanded;

      if(cur.idx == targetIdx) {
        firstIdx = targetIdx;
        break;
        }

      for(const auto& edge : wayPoints[cur.idx].connections()) {
        if(edge.point == nullptr || edge.len < 0)
          continue;
        const std::ptrdiff_t nId = std::distance<const WayPoint*>(wayPoints.data(), edge.point);
        if(nId < 0 || size_t(nId) >= wpCount)
          continue;
        const uint32_t nextIdx = uint32_t(nId);
        const int64_t  edgeLen = int64_t(edge.len);
        if(cur.g > std::numeric_limits<int64_t>::max() - edgeLen)
          continue;
        const int64_t newG = cur.g + edgeLen;
        if(pathNodeGen[nextIdx] != pathGen32 || newG < pathDist[nextIdx]) {
          pathNodeGen[nextIdx] = pathGen32;
          pathDist[nextIdx]    = newG;
          pathParent[nextIdx]  = cur.idx;
          pathHeap.push_back(PathHeapNode{double(newG) + heuristic(nextIdx), newG, nextIdx});
          std::push_heap(pathHeap.begin(), pathHeap.end(), heapGreater);
          if(queryProbes != nullptr) [[unlikely]]
            ++queryProbes->wayToRelaxed;
          }
        }
      }
    } else {
    int64_t bestTotal         = std::numeric_limits<int64_t>::max();
    size_t  bestOrderIdx      = std::numeric_limits<size_t>::max();
    size_t  unsettledCount    = beginScratch.size();
    int64_t minUnsettledOffset = beginScratch[0].offset;
    for(const auto& entry : beginScratch)
      minUnsettledOffset = std::min(minUnsettledOffset, entry.offset);

    while(!pathHeap.empty()) {
      std::pop_heap(pathHeap.begin(), pathHeap.end(), heapGreater);
      const PathHeapNode cur = pathHeap.back();
      pathHeap.pop_back();

      if(cur.g > pathDist[cur.idx])
        continue;

      if(unsettledCount == 0 ||
         (firstIdx != InvalidIdx &&
          (cur.g > std::numeric_limits<int64_t>::max() - std::max<int64_t>(0, minUnsettledOffset) ||
           cur.g + minUnsettledOffset > bestTotal)))
        break;

      if(queryProbes != nullptr) [[unlikely]]
        ++queryProbes->wayToExpanded;

      for(auto& entry : beginScratch) {
        if(!entry.settled && entry.wpIdx == cur.idx) {
          entry.settled = true;
          --unsettledCount;
          if(cur.g <= std::numeric_limits<int64_t>::max() - std::max<int64_t>(0, entry.offset)) {
            const int64_t candTotal = cur.g + entry.offset;
            if(candTotal < bestTotal || (candTotal == bestTotal && entry.orderIdx < bestOrderIdx)) {
              bestTotal    = candTotal;
              firstIdx     = cur.idx;
              bestOrderIdx = entry.orderIdx;
              }
            }
          break;
          }
        }

      if(unsettledCount == 0)
        break;

      minUnsettledOffset = std::numeric_limits<int64_t>::max();
      for(const auto& entry : beginScratch) {
        if(!entry.settled)
          minUnsettledOffset = std::min(minUnsettledOffset, entry.offset);
        }

      if(firstIdx != InvalidIdx &&
         (cur.g > std::numeric_limits<int64_t>::max() - std::max<int64_t>(0, minUnsettledOffset) ||
          cur.g + minUnsettledOffset > bestTotal))
        break;

      for(const auto& edge : wayPoints[cur.idx].connections()) {
        if(edge.point == nullptr || edge.len < 0)
          continue;
        const std::ptrdiff_t nId = std::distance<const WayPoint*>(wayPoints.data(), edge.point);
        if(nId < 0 || size_t(nId) >= wpCount)
          continue;
        const uint32_t nextIdx = uint32_t(nId);
        const int64_t  edgeLen = int64_t(edge.len);
        if(cur.g > std::numeric_limits<int64_t>::max() - edgeLen)
          continue;
        const int64_t newG = cur.g + edgeLen;
        if(pathNodeGen[nextIdx] != pathGen32 || newG < pathDist[nextIdx]) {
          pathNodeGen[nextIdx] = pathGen32;
          pathDist[nextIdx]    = newG;
          pathParent[nextIdx]  = cur.idx;
          pathHeap.push_back(PathHeapNode{double(newG), newG, nextIdx});
          std::push_heap(pathHeap.begin(), pathHeap.end(), heapGreater);
          if(queryProbes != nullptr) [[unlikely]]
            ++queryProbes->wayToRelaxed;
          }
        }
      }
    }

  if(firstIdx == InvalidIdx)
    return WayPath();

  pathScratch.clear();
  uint32_t curIdx = firstIdx;
  while(curIdx != endIdx) {
    if(pathScratch.size() >= wpCount)
      return WayPath();
    pathScratch.push_back(&wayPoints[curIdx]);
    const uint32_t nextIdx = pathParent[curIdx];
    if(nextIdx == InvalidIdx || nextIdx >= wpCount)
      return WayPath();
    curIdx = nextIdx;
    }
  pathScratch.push_back(&end);

  WayPath ret;
  ret.reserve(pathScratch.size());
  for(size_t i=pathScratch.size(); i>0; --i)
    ret.add(*pathScratch[i-1]);
  return ret;
  }

void WayMatrix::forEachPoint(const std::function<void(const WayPoint&)>& f) const {
  for(auto& w:wayPoints)
    f(w);
  for(auto& w:freePoints)
    f(w);
  }


size_t WayMatrix::probeCpuBytes() const {
  size_t bytes=sizeof(*this)+edges.capacity()*sizeof(edges[0])+indexPoints.capacity()*sizeof(indexPoints[0])+
               fpInd.capacity()*sizeof(fpInd[0])+freePointsByName.capacity()*sizeof(freePointsByName[0])+
               fpIndex.capacity()*sizeof(fpIndex[0])+
               wpKdTree.capacity()*sizeof(wpKdTree[0])+nextPointByX.capacity()*sizeof(nextPointByX[0])+
               wpComponent.capacity()*sizeof(wpComponent[0])+
               pathDist.capacity()*sizeof(pathDist[0])+pathNodeGen.capacity()*sizeof(pathNodeGen[0])+
               pathParent.capacity()*sizeof(pathParent[0])+pathHeap.capacity()*sizeof(pathHeap[0])+
               beginScratch.capacity()*sizeof(beginScratch[0])+pathScratch.capacity()*sizeof(pathScratch[0]);
  for(const auto* list:{&wayPoints,&freePoints,&startPoints}) {
    bytes+=list->capacity()*sizeof((*list)[0]);
    for(const auto& point:*list)
      bytes+=point.connections().capacity()*sizeof(point.connections()[0])+point.visibleFrom.capacity()*sizeof(Vec3);
    }
  for(const auto& index:fpIndex) {
    bytes+=index.kdTree.capacity()*sizeof(index.kdTree[0]);
    bytes+=index.index.capacity()*sizeof(index.index[0]);
    }
  if(heightCache) bytes+=heightCache->probeCpuBytes();
  return bytes;
  }
