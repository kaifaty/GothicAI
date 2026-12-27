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

  stk[0].reserve(256);
  stk[1].reserve(256);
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
    const auto inputs=Resources::wayHeightInputs(world.name());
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

void WayMatrix::buildIndex() {
  const auto started = std::chrono::steady_clock::now();
  stats = {};
  std::filesystem::path cacheRoot;
  Resources::WayHeightInputs inputs;
  const auto* cacheEnabled = std::getenv("OPENGOTHIC_WAYHEIGHT_CACHE");
  if(!Resources::isStandaloneMode() && (cacheEnabled==nullptr || std::string_view(cacheEnabled)!="0")) {
    try {
      cacheRoot = BaseStore::cacheRoot();
      }
    catch(const std::exception&) {
      // An unavailable derived cache must not prevent the original ray queries.
      }
    inputs = Resources::wayHeightInputs(world.name());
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
      uint32_t(flags.cloth) | (uint32_t(flags.movableVobs)<<1) | (uint32_t(!collisionMeshEnabled())<<3)});
  auto& heights=*initial;
  const auto keyed = std::chrono::steady_clock::now();
  if(terrain) {
    const auto request=[&](const auto& points) {
      for(const auto& point:points)
        if(!heights.cached(point))
          terrain->ready(point.position(),point.position());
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
  adjustWaypoints(wayPoints,heights);
  adjustWaypoints(freePoints,heights);
  adjustWaypoints(startPoints,heights);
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
      buildWpKdTree(wpKdTree.data(), wpKdTree.size(), 0);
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

void WayMatrix::buildWpKdTree(WpKdNode* nodes, size_t cnt, uint8_t depth) {
  if(cnt<=1)
    return;
  const uint8_t axis = uint8_t(depth % 3u);
  const size_t  mid  = cnt / 2;
  switch(axis) {
    case 0:
      std::nth_element(nodes, nodes + mid, nodes + cnt,
        [](const WpKdNode& a, const WpKdNode& b) { return a.x < b.x; });
      break;
    case 1:
      std::nth_element(nodes, nodes + mid, nodes + cnt,
        [](const WpKdNode& a, const WpKdNode& b) { return a.y < b.y; });
      break;
    default:
      std::nth_element(nodes, nodes + mid, nodes + cnt,
        [](const WpKdNode& a, const WpKdNode& b) { return a.z < b.z; });
      break;
    }
  if(mid>0)
    buildWpKdTree(nodes, mid, uint8_t(depth + 1u));
  if(mid+1<cnt)
    buildWpKdTree(nodes + mid + 1, cnt - mid - 1, uint8_t(depth + 1u));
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
  static const float dist = 100.f;
  for(uint32_t i=0;;++i) {
    auto inter = world.mobsiById(i);
    if(inter==nullptr)
      break;
    if(!inter->isLadder())
      continue;
    auto box = inter->bBox();
    for(auto& e:edges) {
      if(e.a>=wayPoints.size() || e.b>=wayPoints.size() || e.a==e.b)
        continue;
      auto& a     = wayPoints[e.a], b    = wayPoints[e.b];
      Vec3  posA  = a.position(),   posB = b.position();
      Vec3  dTopA = box[1] - posA;
      Vec3  dBotA = box[0] - posA;
      Vec3  dBA   = posB - posA;
      if(dBA.x<0)
        std::swap(dTopA.x,dBotA.x);
      if(dBA.y<0)
        std::swap(dTopA.y,dBotA.y);
      if(dBA.z<0)
        std::swap(dTopA.z,dBotA.z);
      float max = std::min({dTopA.x/dBA.x,dTopA.y/dBA.y,dTopA.z/dBA.z});
      float min = std::max({dBotA.x/dBA.x,dBotA.y/dBA.y,dBotA.z/dBA.z});
      if(max<min || max<0.f || min>1.f)
        continue;
      float dy = 0.5f * std::abs(box[0].y+box[1].y-posA.y-posB.y);
      if(dy<dist) {
        wayPoints[e.a].ladder = inter;
        wayPoints[e.b].ladder = inter;
        break;
        }
      }
    }
  }

const WayMatrix::FpIndex &WayMatrix::findFpIndex(std::string_view name) const {
  auto it = std::lower_bound(fpIndex.begin(),fpIndex.end(),name,[](FpIndex& l, std::string_view r){
    return l.key<r;
    });
  if(it!=fpIndex.end() && it->key==name){
    return *it;
    }

  FpIndex id;
  id.key = name;
  for(auto& w:freePoints){
    if(!w.checkName(name))
      continue;
    id.index.push_back(&w);
    }
  // TODO: good index, not sort by 'x' :)
  std::sort(id.index.begin(),id.index.end(),[](const WayPoint* a,const WayPoint* b){
    return a->pos.x < b->pos.x;
    });

  it = fpIndex.insert(it,std::move(id));
  return *it;
  }

const WayPoint *WayMatrix::findFreePoint(const Vec3& at, const FpIndex& ind,
                                         const std::function<bool(const WayPoint&)>& filter) const {
  float R = distanceThreshold;
  auto b = std::lower_bound(ind.index.begin(),ind.index.end(), at.x-R ,[](const WayPoint *a, float b){
    return a->pos.x < b;
    });
  auto e = std::upper_bound(ind.index.begin(),ind.index.end(), at.x+R ,[](float a,const WayPoint *b){
    return a < b->pos.x;
    });

  const WayPoint* ret=nullptr;
  auto  count = std::distance(b,e);(void) count;
  float dist  = R*R;
  for(auto i=b;i!=e;++i){
    auto& w  = **i;
    if(!w.isFreePoint())
      continue;
    float l = (w.pos - at).quadLength();
    if(l>=dist)
      continue;
    if(!filter(w))
      continue;
    ret  = &w;
    dist = l;
    }
  return ret;
  }

WayPath WayMatrix::wayTo(const WayPoint** begin, size_t beginSz, const Tempest::Vec3 exactBegin, const WayPoint& end) const {
  if(beginSz==0)
    return WayPath();

  const intptr_t endId = wayPoints.empty() ? intptr_t(-1) : std::distance<const WayPoint*>(wayPoints.data(),&end);
  if(endId<0 || size_t(endId)>=wayPoints.size()){
    if(!end.isConnected()) {
      // free-point
      WayPath ret;
      ret.add(end);
      return ret;
      }
    return WayPath();
    }

  pathGen++;
  if(pathGen==1){
    // new cycle
    for(auto& i:wayPoints)
      i.pathGen=0;
    }

  std::vector<const WayPoint*> *front=&stk[0], *back=&stk[1];
  stk[0].clear();
  stk[1].clear();

  end.pathLen = 0;
  end.pathGen = pathGen;
  front->push_back(&end);

  while(front->size()>0) {
    bool done = true;
    for(size_t i=0; i<beginSz; ++i)
      if(begin[i]->pathGen!=pathGen) {
        done = false;
        break;
        }
    if(done)
      break;

    for(auto& wp:*front) {
      int32_t l0 = wp->pathLen;

      for(auto i:wp->connections()){
        auto& w  = *i.point;
        int32_t l1 = l0+i.len;
        if(w.pathGen!=pathGen || w.pathLen>l1){
          w.pathLen = l1;
          w.pathGen = pathGen;
          back->push_back(&w);
          }
        }
      }
    std::swap(front,back);
    back->clear();
    }

  const WayPoint* first = begin[0];
  for(size_t i=0; i<beginSz; ++i) {
    int32_t iLen = begin[i]->pathLen + int((exactBegin - begin[i]->position()).length());
    int32_t fLen = first   ->pathLen + int((exactBegin - first   ->position()).length());
    if(iLen<fLen)
      first = begin[i];
    }

  pathScratch.clear();
  pathScratch.push_back(first);
  const WayPoint* current = first;
  while(current!=&end) {
    int32_t l0 = current->pathLen, l1=l0;

    const WayPoint* next=nullptr;
    for(auto i:current->connections()){
      if(i.point->pathGen==pathGen && i.point->pathLen+i.len<=l0 && i.point->pathLen<l1){
        next = i.point;
        l1   = i.point->pathLen;
        }
      }
    if(next==nullptr)
      return WayPath();
    pathScratch.push_back(next);
    current=next;
    }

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
               pathScratch.capacity()*sizeof(pathScratch[0]);
  for(const auto* list:{&wayPoints,&freePoints,&startPoints}) {
    bytes+=list->capacity()*sizeof((*list)[0]);
    for(const auto& point:*list)
      bytes+=point.connections().capacity()*sizeof(point.connections()[0])+point.visibleFrom.capacity()*sizeof(Vec3);
    }
  for(const auto& index:fpIndex) bytes+=index.index.capacity()*sizeof(index.index[0]);
  for(const auto& list:stk) bytes+=list.capacity()*sizeof(list[0]);
  if(heightCache) bytes+=heightCache->probeCpuBytes();
  return bytes;
  }
