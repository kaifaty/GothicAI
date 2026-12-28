// Headless contract test, bit-exact parity audit, and paired 1k/5k/10k CI
// before/after benchmark for WayMatrix & WayPath (O((V+E) log V) edge
// resolution, WpKdNode KD-tree for findWayPoint, NextPointEntry X-slab binary
// search for findNextPoint, lower_bound deadPoint, pathScratch + reserve()
// single-alloc wayTo, and probeCpuBytes; zero Gothic II files, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "sceneinstance.h"
#include "world/aiqueue.h"
#include "world/fplock.h"
#include "world/objects/interactive.h"
#include "world/waymatrix.h"
#include "world/waypath.h"
#include "world/waypoint.h"
#include "world/world.h"
#include "worldchunks.h"
#include "world_placement_fixture.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };

} // namespace

void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }

struct WayMatrixContract final {
  using WpKdNode       = WayMatrix::WpKdNode;
  using FpKdNode       = WayMatrix::FpKdNode;
  using NextPointEntry = WayMatrix::NextPointEntry;
  using WayEdge        = WayMatrix::WayEdge;
  using FpIndex        = WayMatrix::FpIndex;
  using PathHeapNode   = WayMatrix::PathHeapNode;
  using WayBeginEntry  = WayMatrix::WayBeginEntry;
  using QueryProbes    = WayMatrix::QueryProbes;

  static constexpr uint32_t InvalidIdx = WayMatrix::InvalidIdx;

  static World& world(WayMatrix& m) noexcept { return m.world; }
  static const std::vector<WayEdge>& edges(const WayMatrix& m) noexcept { return m.edges; }
  static const std::vector<WayPoint>& wayPoints(const WayMatrix& m) noexcept { return m.wayPoints; }
  static std::vector<WayPoint>& wayPoints(WayMatrix& m) noexcept { return m.wayPoints; }
  static const std::vector<WayPoint>& freePoints(const WayMatrix& m) noexcept { return m.freePoints; }
  static const std::vector<WayPoint>& startPoints(const WayMatrix& m) noexcept { return m.startPoints; }
  static const std::vector<WayPoint*>& indexPoints(const WayMatrix& m) noexcept { return m.indexPoints; }
  static const std::vector<WayPoint*>& fpInd(const WayMatrix& m) noexcept { return m.fpInd; }
  static const std::vector<const WayPoint*>& freePointsByName(const WayMatrix& m) noexcept { return m.freePointsByName; }
  static const std::vector<FpIndex>& fpIndex(const WayMatrix& m) noexcept { return m.fpIndex; }
  static const std::vector<WpKdNode>& wpKdTree(const WayMatrix& m) noexcept { return m.wpKdTree; }
  static const std::vector<NextPointEntry>& nextPointByX(const WayMatrix& m) noexcept { return m.nextPointByX; }
  static const std::vector<uint32_t>& wpComponent(const WayMatrix& m) noexcept { return m.wpComponent; }
  static double wayHeuristicScale(const WayMatrix& m) noexcept { return m.wayHeuristicScale; }
  static const std::vector<int64_t>& pathDist(const WayMatrix& m) noexcept { return m.pathDist; }
  static const std::vector<uint32_t>& pathNodeGen(const WayMatrix& m) noexcept { return m.pathNodeGen; }
  static const std::vector<uint32_t>& pathParent(const WayMatrix& m) noexcept { return m.pathParent; }
  static const std::vector<PathHeapNode>& pathHeap(const WayMatrix& m) noexcept { return m.pathHeap; }
  static const std::vector<WayBeginEntry>& beginScratch(const WayMatrix& m) noexcept { return m.beginScratch; }
  static const std::vector<const WayPoint*>& pathScratch(const WayMatrix& m) noexcept { return m.pathScratch; }

  static void calculateLadderPoints(WayMatrix& m) { m.calculateLadderPoints(); }

  struct ScopedLookupStepsProbe final {
    const WayMatrix& wm;
    size_t*          prev = nullptr;
    ScopedLookupStepsProbe(const WayMatrix& m, size_t& counter) noexcept
      : wm(m), prev(m.lookupStepsProbe) {
      wm.lookupStepsProbe = &counter;
      }
    ~ScopedLookupStepsProbe() noexcept {
      wm.lookupStepsProbe = prev;
      }
    ScopedLookupStepsProbe(const ScopedLookupStepsProbe&)            = delete;
    ScopedLookupStepsProbe& operator=(const ScopedLookupStepsProbe&) = delete;
    };

  struct ScopedQueryProbes final {
    const WayMatrix& wm;
    QueryProbes*     prev = nullptr;
    ScopedQueryProbes(const WayMatrix& m, QueryProbes& probes) noexcept
      : wm(m), prev(m.queryProbes) {
      probes         = QueryProbes{};
      wm.queryProbes = &probes;
      }
    ~ScopedQueryProbes() noexcept {
      wm.queryProbes = prev;
      }
    ScopedQueryProbes(const ScopedQueryProbes&)            = delete;
    ScopedQueryProbes& operator=(const ScopedQueryProbes&) = delete;
    };

  struct ScopedWorldWayMatrixSwap final {
    World&                     world;
    std::unique_ptr<WayMatrix> saved;
    ScopedWorldWayMatrixSwap(World& w, std::unique_ptr<WayMatrix> replacement) noexcept
      : world(w), saved(std::move(w.wmatrix)) {
      world.wmatrix = std::move(replacement);
      }
    ~ScopedWorldWayMatrixSwap() noexcept {
      world.wmatrix = std::move(saved);
      }
    WayMatrix& active() noexcept { return *world.wmatrix; }
    ScopedWorldWayMatrixSwap(const ScopedWorldWayMatrixSwap&)            = delete;
    ScopedWorldWayMatrixSwap& operator=(const ScopedWorldWayMatrixSwap&) = delete;
    };

  static const std::vector<const WayPoint*>& pathDat(const WayPath& p) noexcept { return p.dat; }
  static size_t pathCapBytes(const WayPath& p) noexcept { return p.dat.capacity() * sizeof(p.dat[0]); }

  static size_t manualProbeCpuBytes(const WayMatrix& m) {
    size_t bytes = sizeof(m)
      + m.edges.capacity() * sizeof(m.edges[0])
      + m.indexPoints.capacity() * sizeof(m.indexPoints[0])
      + m.fpInd.capacity() * sizeof(m.fpInd[0])
      + m.freePointsByName.capacity() * sizeof(m.freePointsByName[0])
      + m.fpIndex.capacity() * sizeof(m.fpIndex[0])
      + m.wpKdTree.capacity() * sizeof(m.wpKdTree[0])
      + m.nextPointByX.capacity() * sizeof(m.nextPointByX[0])
      + m.wpComponent.capacity() * sizeof(m.wpComponent[0])
      + m.pathDist.capacity() * sizeof(m.pathDist[0])
      + m.pathNodeGen.capacity() * sizeof(m.pathNodeGen[0])
      + m.pathParent.capacity() * sizeof(m.pathParent[0])
      + m.pathHeap.capacity() * sizeof(m.pathHeap[0])
      + m.beginScratch.capacity() * sizeof(m.beginScratch[0])
      + m.pathScratch.capacity() * sizeof(m.pathScratch[0]);
    for(const auto* list : {&m.wayPoints, &m.freePoints, &m.startPoints}) {
      bytes += list->capacity() * sizeof((*list)[0]);
      for(const auto& point : *list) {
        bytes += point.connections().capacity() * sizeof(point.connections()[0])
              +  point.visibleFrom.capacity() * sizeof(point.visibleFrom[0]);
        }
      }
    for(const auto& index : m.fpIndex) {
      bytes += index.kdTree.capacity() * sizeof(index.kdTree[0])
            +  index.index.capacity() * sizeof(index.index[0]);
      }
    if(m.heightCache)
      bytes += m.heightCache->probeCpuBytes();
    return bytes;
    }

  // Exact pre-optimization WayMatrix constructor edge resolution (`O(E * V)` std::find).
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineResolveEdges(const asset::WayNet& dat, std::vector<WayEdge>& outEdges) {
    outEdges.resize(dat.edges.size());
    for(size_t i = 0; i < outEdges.size(); ++i) {
      WayEdge e = {};
      e.a = size_t(std::distance(dat.points.begin(), std::find(dat.points.begin(), dat.points.end(), dat.edges[i].first)));
      e.b = size_t(std::distance(dat.points.begin(), std::find(dat.points.begin(), dat.points.end(), dat.edges[i].second)));
      outEdges[i] = e;
      }
    }

  // Exact pre-optimization WayMatrix::WayMatrix(World&, const asset::WayNet&) workload for ctor benchmarks.
  struct BaselineCtorResult final {
    std::vector<WayPoint>        wayPoints;
    std::vector<WayEdge>         edges;
    std::vector<const WayPoint*> stk[2];
    };

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static BaselineCtorResult baselineConstruct(const asset::WayNet& dat) {
    BaselineCtorResult out;
    out.wayPoints.resize(dat.points.size());
    for(size_t i = 0; i < out.wayPoints.size(); ++i)
      out.wayPoints[i] = WayPoint(*dat.points[i]);
    baselineResolveEdges(dat, out.edges);
    out.stk[0].reserve(256);
    out.stk[1].reserve(256);
    return out;
    }

  // Exact pre-optimization linear scan WayMatrix::findWayPoint.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static const WayPoint* baselineFindWayPoint(const WayMatrix& m,
                                              const Tempest::Vec3& at,
                                              const std::function<bool(const WayPoint&)>& filter) {
    const WayPoint* ret  = nullptr;
    float           dist = std::numeric_limits<float>::max();
    for(const auto& w : m.wayPoints) {
      const float l = (w.pos - at).quadLength();
      if(l >= dist)
        continue;
      if(!filter(w))
        continue;
      ret  = &w;
      dist = l;
      }
    return ret;
    }

  // Exact pre-optimization NpcController::buildSnapshot nearby_waypoints linear scan over forEachPoint.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static std::vector<NearestWayPoint> baselineFindNearestWayPoints(const WayMatrix& m,
                                                                   const Tempest::Vec3& at,
                                                                   float maxRadius,
                                                                   size_t maxCount) {
    std::vector<NearestWayPoint> nearby;
    if(maxCount == 0 || !(maxRadius > 0.f) ||
       !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
      return nearby;
    nearby.reserve(maxCount + 1);
    const float maxQDist = maxRadius * maxRadius;
    m.forEachPoint([&](const WayPoint& w) {
      if(w.isFreePoint())
        return;
      const float qd = (w.position() - at).quadLength();
      if(qd >= maxQDist)
        return;
      auto it = std::lower_bound(nearby.begin(), nearby.end(), qd,
                                 [](const NearestWayPoint& a, float d) { return a.qDist < d; });
      if(nearby.size() < maxCount || it != nearby.end()) {
        nearby.insert(it, NearestWayPoint{&w, qd});
        if(nearby.size() > maxCount)
          nearby.pop_back();
        }
      });
    return nearby;
    }

  // Exact pre-optimization linear scan WayMatrix::findNextPoint.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static const WayPoint* baselineFindNextPoint(const WayMatrix& m, const Tempest::Vec3& at) {
    const WayPoint* ret  = nullptr;
    float           dist = WayMatrix::distanceThreshold;
    dist *= dist;
    for(const auto* pw : m.indexPoints) {
      const auto& w  = *pw;
      const auto  dp = w.position() - at;
      const float l  = dp.quadLength();
      if(l < dist && !w.isLocked()) {
        ret  = &w;
        dist = l;
        }
      }
    return ret;
    }

  // Exact pre-optimization linear scan WayMatrix::deadPoint.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static const WayPoint& baselineDeadPoint(const WayMatrix& m) {
    for(const auto* i : m.indexPoints)
      if(i->name == "TOT")
        return *i;
    static WayPoint p(Tempest::Vec3(-1000, -1000, -1000), "TOT");
    return p;
    }

  // Exact pre-optimization WayMatrix::wayTo (ret.add + ret.reverse without reserve or pathScratch).
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static WayPath baselineWayTo(const WayMatrix& m,
                               const WayPoint** begin,
                               size_t beginSz,
                               const Tempest::Vec3 exactBegin,
                               const WayPoint& end) {
    if(beginSz == 0)
      return WayPath();

    const intptr_t endId = m.wayPoints.empty()
                             ? intptr_t(-1)
                             : std::distance<const WayPoint*>(m.wayPoints.data(), &end);
    if(endId < 0 || size_t(endId) >= m.wayPoints.size()) {
      if(!end.isConnected()) {
        WayPath ret;
        ret.add(end);
        return ret;
        }
      return WayPath();
      }

    static uint16_t basePathGen = 0;
    if(++basePathGen == 0)
      basePathGen = 1;
    if(basePathGen == 1) {
      for(const auto& i : m.wayPoints)
        i.pathGen = 0;
      }

    static std::vector<const WayPoint*> stk[2];
    if(stk[0].capacity() < 256)
      stk[0].reserve(256);
    if(stk[1].capacity() < 256)
      stk[1].reserve(256);
    std::vector<const WayPoint*>* front = &stk[0];
    std::vector<const WayPoint*>* back  = &stk[1];
    stk[0].clear();
    stk[1].clear();

    end.pathLen = 0;
    end.pathGen = basePathGen;
    front->push_back(&end);

    while(!front->empty()) {
      bool done = true;
      for(size_t i = 0; i < beginSz; ++i) {
        if(begin[i]->pathGen != basePathGen) {
          done = false;
          break;
          }
        }
      if(done)
        break;

      for(auto& wp : *front) {
        const int32_t l0 = wp->pathLen;
        for(auto i : wp->connections()) {
          auto&         w  = *i.point;
          const int32_t l1 = l0 + i.len;
          if(w.pathGen != basePathGen || w.pathLen > l1) {
            w.pathLen = l1;
            w.pathGen = basePathGen;
            back->push_back(&w);
            }
          }
        }
      std::swap(front, back);
      back->clear();
      }

    const WayPoint* first = begin[0];
    for(size_t i = 0; i < beginSz; ++i) {
      const int32_t iLen = begin[i]->pathLen + int((exactBegin - begin[i]->position()).length());
      const int32_t fLen = first   ->pathLen + int((exactBegin - first   ->position()).length());
      if(iLen < fLen)
        first = begin[i];
      }

    WayPath ret;
    ret.add(*first);
    const WayPoint* current = first;
    while(current != &end) {
      const int32_t   l0   = current->pathLen;
      int32_t         l1   = l0;
      const WayPoint* next = nullptr;
      for(auto i : current->connections()) {
        if(i.point->pathGen == basePathGen && i.point->pathLen + i.len <= l0 && i.point->pathLen < l1) {
          next = i.point;
          l1   = i.point->pathLen;
          }
        }
      if(next == nullptr)
        return WayPath();
      ret.add(*next);
      current = next;
      }

    ret.reverse();
    return ret;
    }

  // Exact pre-optimization brute-force WayMatrix::findFreePoint.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static const WayPoint* baselineFindFreePoint(const WayMatrix& m,
                                               const Tempest::Vec3& at,
                                               std::string_view name,
                                               const std::function<bool(const WayPoint&)>& filter) {
    if(!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
      return nullptr;
    const WayPoint* ret  = nullptr;
    float           dist = WayMatrix::distanceThreshold * WayMatrix::distanceThreshold;
    for(const auto& w : m.freePoints) {
      if(!w.checkName(name))
        continue;
      if(!w.isFreePoint())
        continue;
      if(!std::isfinite(w.pos.x) || !std::isfinite(w.pos.y) || !std::isfinite(w.pos.z))
        continue;
      const float l = (w.pos - at).quadLength();
      if(!(l < dist))
        continue;
      if(!filter(w))
        continue;
      ret  = &w;
      dist = l;
      }
    return ret;
    }

  // Exact pre-optimization 1D X-slab scan for findFreePoint benchmarks.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static const WayPoint* baselineFindFreePointXSlab(const std::vector<const WayPoint*>& sortedByX,
                                                    const Tempest::Vec3& at,
                                                    const std::function<bool(const WayPoint&)>& filter) {
    const WayPoint* ret  = nullptr;
    float           dist = WayMatrix::distanceThreshold * WayMatrix::distanceThreshold;
    auto it = std::lower_bound(sortedByX.begin(), sortedByX.end(), at.x - WayMatrix::distanceThreshold,
                               [](const WayPoint* p, float x) { return p->pos.x < x; });
    for(; it != sortedByX.end() && (*it)->pos.x <= at.x + WayMatrix::distanceThreshold; ++it) {
      const auto& w = **it;
      if(!w.isFreePoint())
        continue;
      const float l = (w.pos - at).quadLength();
      if(!(l < dist))
        continue;
      if(!filter(w))
        continue;
      ret  = &w;
      dist = l;
      }
    return ret;
    }

  // Exact pre-optimization O(L * E) WayMatrix::calculateLadderPoints.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineCalculateLadderPoints(WayMatrix& m) {
    static constexpr float dist = 100.f;
    for(uint32_t i = 0;; ++i) {
      auto inter = m.world.mobsiById(i);
      if(inter == nullptr)
        break;
      if(!inter->isLadder())
        continue;
      const auto box = inter->bBox();
      for(const auto& e : m.edges) {
        if(e.a >= m.wayPoints.size() || e.b >= m.wayPoints.size() || e.a == e.b)
          continue;
        const auto&         a     = m.wayPoints[e.a];
        const auto&         b     = m.wayPoints[e.b];
        const Tempest::Vec3 posA  = a.position();
        const Tempest::Vec3 posB  = b.position();
        Tempest::Vec3       dTopA = box[1] - posA;
        Tempest::Vec3       dBotA = box[0] - posA;
        const Tempest::Vec3 dBA   = posB - posA;
        if(dBA.x < 0)
          std::swap(dTopA.x, dBotA.x);
        if(dBA.y < 0)
          std::swap(dTopA.y, dBotA.y);
        if(dBA.z < 0)
          std::swap(dTopA.z, dBotA.z);
        const float maxT = std::min({dTopA.x / dBA.x, dTopA.y / dBA.y, dTopA.z / dBA.z});
        const float minT = std::max({dBotA.x / dBA.x, dBotA.y / dBA.y, dBotA.z / dBA.z});
        if(maxT < minT || maxT < 0.f || minT > 1.f)
          continue;
        const float dy = 0.5f * std::abs(box[0].y + box[1].y - posA.y - posB.y);
        if(dy < dist) {
          m.wayPoints[e.a].ladder = inter;
          m.wayPoints[e.b].ladder = inter;
          break;
          }
        }
      }
    }
  };

namespace {

using Clock = std::chrono::steady_clock;

static_assert(sizeof(WayMatrixContract::WpKdNode) == 16,
              "WayMatrix::WpKdNode must remain 16 bytes");
static_assert(std::is_trivially_copyable_v<WayMatrixContract::WpKdNode>,
              "WayMatrix::WpKdNode must be trivially copyable");
static_assert(sizeof(WayMatrixContract::FpKdNode) == 16,
              "WayMatrix::FpKdNode must remain 16 bytes");
static_assert(std::is_trivially_copyable_v<WayMatrixContract::FpKdNode>,
              "WayMatrix::FpKdNode must be trivially copyable");
static_assert(sizeof(WayMatrixContract::NextPointEntry) == 16,
              "WayMatrix::NextPointEntry must remain 16 bytes");
static_assert(std::is_trivially_copyable_v<WayMatrixContract::NextPointEntry>,
              "WayMatrix::NextPointEntry must be trivially copyable");

volatile uint64_t benchSink = 0;
int               failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

struct TempDirGuard final {
  fs::path path;
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  };

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }

  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);

      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }

  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");

  // Augment world.json with standalone waypoints so live World/GameSession tests exercise
  // authored waypoints, free points, and TOT deadPoint().
  const fs::path worldJsonPath = worldDir / "world.json";
  std::string    worldJsonText;
  {
    std::ifstream in(worldJsonPath, std::ios::binary);
    if(!in)
      throw std::runtime_error("Failed to read generated world.json");
    worldJsonText.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  const size_t closeBrace = worldJsonText.rfind('}');
  if(closeBrace == std::string::npos)
    throw std::runtime_error("Malformed generated world.json");
  const std::string waypointsBlock =
    ",\n  \"start_point\": [250, 120, 250],\n"
    "  \"waypoints\": [\n"
    "    {\"name\": \"WP_NORTH\", \"pos\": [0, 120, 500], \"dir\": [0, 0, 1], \"free_point\": false},\n"
    "    {\"name\": \"WP_EAST\", \"pos\": [500, 120, 0], \"dir\": [1, 0, 0], \"free_point\": false},\n"
    "    {\"name\": \"WP_SOUTH\", \"pos\": [0, 120, -1200], \"dir\": [0, 0, -1], \"free_point\": false},\n"
    "    {\"name\": \"TOT\", \"pos\": [-1500, 120, -1500], \"dir\": [0, 0, 1], \"free_point\": false}\n"
    "  ]\n}\n";
  worldJsonText.replace(closeBrace, worldJsonText.size() - closeBrace, waypointsBlock);
  {
    std::ofstream out(worldJsonPath, std::ios::binary | std::ios::trunc);
    out.write(worldJsonText.data(), std::streamsize(worldJsonText.size()));
    if(!out.good())
      throw std::runtime_error("Failed to update generated world.json with waypoints");
  }
  }

std::shared_ptr<asset::WayPoint> makeAssetWp(std::string name, float x, float y, float z, bool fp = false) {
  auto wp        = std::make_shared<asset::WayPoint>();
  wp->name       = std::move(name);
  wp->position   = asset::Vec3{x, y, z};
  wp->direction  = asset::Vec3{0.f, 0.f, 1.f};
  wp->free_point = fp;
  return wp;
  }

std::string shortWpName(size_t idx, const char* prefix = "WP_") {
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%zu", idx);
  return std::string(prefix) + buf;
  }

asset::WayNet makeRandomWayNet(size_t numPoints, size_t numEdges, uint32_t seed, bool clustered) {
  asset::WayNet net;
  net.points.reserve(numPoints);
  net.edges.reserve(numEdges);

  std::mt19937                          rng(seed);
  std::uniform_real_distribution<float> xz(-5000.f, 5000.f);
  std::uniform_real_distribution<float> yDist(-100.f, 150.f);
  std::uniform_real_distribution<float> jitter(-60.f, 60.f);

  const float clusterCenters[4][3] = {
    {-2000.f, 0.f, -2000.f},
    { 2000.f, 0.f, -2000.f},
    {-2000.f, 0.f,  2000.f},
    { 2000.f, 0.f,  2000.f},
    };

  for(size_t i = 0; i < numPoints; ++i) {
    float x = xz(rng);
    float y = yDist(rng);
    float z = xz(rng);
    if(clustered && (i % 3u != 0u)) {
      const size_t c = i % 4u;
      x              = clusterCenters[c][0] + jitter(rng);
      y              = clusterCenters[c][1] + (i % 2u == 0u ? 0.f : jitter(rng));
      z              = clusterCenters[c][2] + jitter(rng);
      }
    net.points.push_back(makeAssetWp(shortWpName(i), x, y, z, false));
    }

  if(numPoints > 0 && numEdges > 0) {
    std::uniform_int_distribution<size_t> pick(0, numPoints - 1);
    for(size_t i = 0; i < numEdges; ++i) {
      const size_t a = pick(rng);
      const size_t b = pick(rng);
      net.edges.emplace_back(net.points[a], net.points[b]);
      }
    }
  return net;
  }

asset::WayNet makeGridWayNet(size_t rows, size_t cols, float spacing = 250.f) {
  asset::WayNet net;
  net.points.reserve(rows * cols);
  for(size_t r = 0; r < rows; ++r) {
    for(size_t c = 0; c < cols; ++c) {
      const size_t idx = r * cols + c;
      net.points.push_back(makeAssetWp(shortWpName(idx, "G_"),
                                       float(c) * spacing,
                                       0.f,
                                       float(r) * spacing));
      }
    }
  for(size_t r = 0; r < rows; ++r) {
    for(size_t c = 0; c < cols; ++c) {
      const size_t idx = r * cols + c;
      if(c + 1 < cols)
        net.edges.emplace_back(net.points[idx], net.points[idx + 1]);
      if(r + 1 < rows)
        net.edges.emplace_back(net.points[idx], net.points[idx + cols]);
      }
    }
  return net;
  }

std::vector<const WayPoint*> extractWayPathSeq(WayPath path) {
  std::vector<const WayPoint*> out;
  while(const WayPoint* wp = path.pop())
    out.push_back(wp);
  return out;
  }

std::vector<uint8_t> serializeWayPath(World& world, WayPath path) {
  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter writer(bytes);
    Serialize          fout(writer);
    fout.setContext(&world);
    fout.setEntry("waypath");
    path.save(fout);
  }
  return bytes;
  }

int64_t safeExactBeginOffset(float rawLen) noexcept {
  static constexpr float kTwoPow31 = 2147483648.0f;
  static constexpr float kTwoPow63 = 9223372036854775808.0f;
  if(!std::isfinite(rawLen))
    return 0;
  if(rawLen >= -kTwoPow31 && rawLen < kTwoPow31)
    return int64_t(int(rawLen));
  if(rawLen >= kTwoPow63)
    return std::numeric_limits<int64_t>::max();
  if(rawLen < -kTwoPow63)
    return std::numeric_limits<int64_t>::min();
  return int64_t(rawLen);
  }

struct RefWayToResult final {
  bool                         found              = false;
  const WayPoint*              firstWp            = nullptr;
  int64_t                      pathEdgeCost       = 0;
  int64_t                      totalCost          = 0;
  size_t                       unguidedExpansions = 0;
  std::vector<const WayPoint*> path;
  };

RefWayToResult referenceWayToOracle(const WayMatrix& m,
                                    const WayPoint** begin,
                                    size_t beginSz,
                                    const Tempest::Vec3& exactBegin,
                                    const WayPoint& end) {
  RefWayToResult res;
  if(beginSz == 0)
    return res;

  const auto&          wps     = WayMatrixContract::wayPoints(m);
  const size_t         wpCount = wps.size();
  const std::ptrdiff_t endId   = (wpCount == 0)
                                   ? std::ptrdiff_t(-1)
                                   : std::distance<const WayPoint*>(wps.data(), &end);
  if(endId < 0 || size_t(endId) >= wpCount) {
    if(!end.isConnected()) {
      res.found   = true;
      res.firstWp = &end;
      res.path    = {&end};
      }
    return res;
    }

  if(begin == nullptr || wpCount >= size_t(WayMatrixContract::InvalidIdx))
    return res;

  struct Cand final {
    uint32_t wpIdx    = 0;
    int64_t  offset   = 0;
    size_t   orderIdx = 0;
    };
  std::vector<Cand> cands;
  if(beginSz == 1) {
    if(begin[0] == nullptr)
      return res;
    const std::ptrdiff_t bId = std::distance<const WayPoint*>(wps.data(), begin[0]);
    if(bId < 0 || size_t(bId) >= wpCount)
      return res;
    const uint32_t bIdx = uint32_t(bId);
    if(bIdx == uint32_t(endId)) {
      res.found   = true;
      res.firstWp = &end;
      res.path    = {&end};
      return res;
      }
    cands.push_back(Cand{bIdx, 0, 0});
    } else {
    for(size_t i = 0; i < beginSz; ++i) {
      if(begin[i] == nullptr)
        continue;
      const std::ptrdiff_t bId = std::distance<const WayPoint*>(wps.data(), begin[i]);
      if(bId < 0 || size_t(bId) >= wpCount)
        continue;
      const uint32_t wpIdx = uint32_t(bId);
      bool           dup   = false;
      for(const auto& c : cands) {
        if(c.wpIdx == wpIdx) {
          dup = true;
          break;
          }
        }
      if(dup)
        continue;
      const float   rawLen = (exactBegin - wps[wpIdx].position()).length();
      const int64_t offset = safeExactBeginOffset(rawLen);
      cands.push_back(Cand{wpIdx, offset, i});
      }
    if(cands.empty())
      return res;
    }

  constexpr int64_t kInf = std::numeric_limits<int64_t>::max();
  std::vector<int64_t>  dist(wpCount, kInf);
  std::vector<uint32_t> parent(wpCount, WayMatrixContract::InvalidIdx);

  struct RefHeapNode final {
    int64_t  g   = 0;
    uint32_t idx = 0;
    };
  const auto heapGreater = [](const RefHeapNode& a, const RefHeapNode& b) noexcept {
    if(a.g != b.g)
      return a.g > b.g;
    return a.idx > b.idx;
    };

  const uint32_t endIdx = uint32_t(endId);
  std::vector<RefHeapNode> heap;
  dist[endIdx] = 0;
  heap.push_back(RefHeapNode{0, endIdx});

  while(!heap.empty()) {
    std::pop_heap(heap.begin(), heap.end(), heapGreater);
    const RefHeapNode cur = heap.back();
    heap.pop_back();

    if(cur.g > dist[cur.idx])
      continue;
    ++res.unguidedExpansions;

    if(beginSz == 1 && cur.idx == cands[0].wpIdx)
      break;

    for(const auto& edge : wps[cur.idx].connections()) {
      if(edge.point == nullptr || edge.len < 0)
        continue;
      const std::ptrdiff_t nId = std::distance<const WayPoint*>(wps.data(), edge.point);
      if(nId < 0 || size_t(nId) >= wpCount)
        continue;
      const uint32_t nextIdx = uint32_t(nId);
      const int64_t  edgeLen = int64_t(edge.len);
      if(cur.g > kInf - edgeLen)
        continue;
      const int64_t newG = cur.g + edgeLen;
      if(newG < dist[nextIdx]) {
        dist[nextIdx]   = newG;
        parent[nextIdx] = cur.idx;
        heap.push_back(RefHeapNode{newG, nextIdx});
        std::push_heap(heap.begin(), heap.end(), heapGreater);
        }
      }
    }

  int64_t bestTotal    = kInf;
  size_t  bestOrderIdx = std::numeric_limits<size_t>::max();
  size_t  bestCandIdx  = std::numeric_limits<size_t>::max();
  for(size_t i = 0; i < cands.size(); ++i) {
    const auto& c = cands[i];
    if(dist[c.wpIdx] == kInf)
      continue;
    if(dist[c.wpIdx] > kInf - std::max<int64_t>(0, c.offset))
      continue;
    const int64_t candTotal = dist[c.wpIdx] + c.offset;
    if(candTotal < bestTotal || (candTotal == bestTotal && c.orderIdx < bestOrderIdx)) {
      bestTotal    = candTotal;
      bestOrderIdx = c.orderIdx;
      bestCandIdx  = i;
      }
    }

  if(bestCandIdx == std::numeric_limits<size_t>::max())
    return res;

  const uint32_t firstIdx = cands[bestCandIdx].wpIdx;
  uint32_t       curIdx   = firstIdx;
  while(curIdx != endIdx) {
    if(res.path.size() >= wpCount) {
      res.path.clear();
      return res;
      }
    res.path.push_back(&wps[curIdx]);
    curIdx = parent[curIdx];
    if(curIdx == WayMatrixContract::InvalidIdx || curIdx >= wpCount) {
      res.path.clear();
      return res;
      }
    }
  res.path.push_back(&end);

  res.found        = true;
  res.firstWp      = &wps[firstIdx];
  res.pathEdgeCost = dist[firstIdx];
  res.totalCost    = bestTotal;
  return res;
  }

void verifyWayPathOptimal(World& world,
                          const WayMatrix& m,
                          const WayPoint** begin,
                          size_t beginSz,
                          const Tempest::Vec3& exactBegin,
                          const WayPoint& end,
                          const RefWayToResult& ref,
                          const WayPath& optPath,
                          const char* label,
                          bool checkRoundTrip = false) {
  const auto& dat = WayMatrixContract::pathDat(optPath);
  if(!ref.found) {
    if(!dat.empty() || optPath.first() != nullptr || optPath.last() != nullptr) {
      std::fprintf(stderr, "Expected empty WayPath in %s, got size=%zu\n", label, dat.size());
      CHECK(false);
      }
    return;
    }

  if(dat.empty() || optPath.first() == nullptr || optPath.last() != &end) {
    std::fprintf(stderr, "Invalid non-empty WayPath endpoints in %s (size=%zu)\n", label, dat.size());
    CHECK(false);
    return;
    }

  std::vector<const WayPoint*> seq;
  seq.reserve(dat.size());
  for(size_t i = dat.size(); i > 0; --i)
    seq.push_back(dat[i - 1]);

  if(seq.front() != ref.firstWp || seq.back() != &end) {
    std::fprintf(stderr, "WayPath endpoint mismatch in %s: actual_first=%p ref_first=%p\n",
                 label, static_cast<const void*>(seq.front()), static_cast<const void*>(ref.firstWp));
    CHECK(false);
    }

  int64_t actualEdgeCost = 0;
  for(size_t i = 0; i + 1 < seq.size(); ++i) {
    const WayPoint* u = seq[i];
    const WayPoint* v = seq[i + 1];
    CHECK(u != nullptr && v != nullptr);
    if(u == nullptr || v == nullptr)
      return;
    int64_t minEdge = std::numeric_limits<int64_t>::max();
    for(const auto& c : u->connections()) {
      if(c.point == v && c.len >= 0)
        minEdge = std::min(minEdge, int64_t(c.len));
      }
    if(minEdge == std::numeric_limits<int64_t>::max()) {
      std::fprintf(stderr, "Missing edge at step %zu in %s\n", i, label);
      CHECK(false);
      return;
      }
    actualEdgeCost += minEdge;
    }

  if(actualEdgeCost != ref.pathEdgeCost) {
    std::fprintf(stderr, "Suboptimal path cost in %s: actual=%lld ref=%lld\n",
                 label, static_cast<long long>(actualEdgeCost), static_cast<long long>(ref.pathEdgeCost));
    CHECK(false);
    }

  if(beginSz > 1) {
    bool foundInBegin = false;
    for(size_t i = 0; i < beginSz; ++i) {
      if(begin[i] == seq.front()) {
        foundInBegin = true;
        break;
        }
      }
    CHECK(foundInBegin);
    const float   rawLen = (exactBegin - seq.front()->position()).length();
    const int64_t offset = safeExactBeginOffset(rawLen);
    CHECK(actualEdgeCost + offset == ref.totalCost);
    }

  if(checkRoundTrip) {
    const auto& wps = WayMatrixContract::wayPoints(m);
    CHECK(world.findPoint(seq.front()->name, false) == &wps[size_t(seq.front() - wps.data())]);
    const std::vector<uint8_t> bytes = serializeWayPath(world, optPath);
    Tempest::MemReader         reader(bytes);
    Serialize                  fin(reader);
    fin.setContext(&world);
    CHECK(fin.setEntry("waypath"));
    WayPath loaded;
    loaded.load(fin);
    CHECK(WayMatrixContract::pathDat(loaded) == dat);
    }
  }

void checkWayPathEqual(World& world,
                       const WayMatrix& m,
                       const WayPoint** begin,
                       size_t beginSz,
                       const Tempest::Vec3& exactBegin,
                       const WayPoint& end,
                       const char* label) {
  WayPath basePath = WayMatrixContract::baselineWayTo(m, begin, beginSz, exactBegin, end);
  WayPath optPath  = m.wayTo(begin, beginSz, exactBegin, end);

  const auto& baseDat = WayMatrixContract::pathDat(basePath);
  const auto& optDat  = WayMatrixContract::pathDat(optPath);
  if(baseDat != optDat) {
    std::fprintf(stderr, "WayPath dat mismatch in %s: base=%zu opt=%zu\n",
                 label, baseDat.size(), optDat.size());
    CHECK(false);
    }

  CHECK(basePath.first() == optPath.first());
  CHECK(basePath.last() == optPath.last());

  const std::vector<uint8_t> baseBytes = serializeWayPath(world, basePath);
  const std::vector<uint8_t> optBytes  = serializeWayPath(world, optPath);
  CHECK(baseBytes == optBytes);

  const auto baseSeq = extractWayPathSeq(std::move(basePath));
  const auto optSeq  = extractWayPathSeq(std::move(optPath));
  CHECK(baseSeq == optSeq);
  }

// 1. Layout, Type Traits, probeCpuBytes(), and buildIndex() idempotency.
void testLayoutAndProbeCpuBytes(World& world) {
  asset::WayNet net = makeGridWayNet(4, 4, 200.f);
  WayMatrix     m(world, net);

  m.addFreePoint({100.f, 0.f, 100.f}, {0.f, 0.f, 1.f}, "FP_BENCH_A");
  m.addFreePoint({300.f, 0.f, 300.f}, {0.f, 0.f, 1.f}, "FP_BENCH_B");
  m.addStartPoint({0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, "SP_START");

  // Pre-buildIndex() probeCpuBytes parity.
  CHECK(WayMatrixContract::wpKdTree(m).empty());
  CHECK(WayMatrixContract::nextPointByX(m).empty());
  CHECK(WayMatrixContract::freePointsByName(m).empty());
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));

  // Post-buildIndex() probeCpuBytes parity.
  m.buildIndex();
  CHECK(WayMatrixContract::wpKdTree(m).size() == WayMatrixContract::wayPoints(m).size());
  CHECK(WayMatrixContract::nextPointByX(m).size() == WayMatrixContract::indexPoints(m).size());
  CHECK(WayMatrixContract::freePointsByName(m).size() == WayMatrixContract::freePoints(m).size());
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));

  // Populate fpIndex and pathScratch, then re-verify probeCpuBytes().
  const std::function<bool(const WayPoint&)> acceptAll = [](const WayPoint&) { return true; };
  const WayPoint* fp = m.findFreePoint({100.f, 0.f, 100.f}, "FP_BENCH", acceptAll);
  CHECK(fp != nullptr);
  CHECK(!WayMatrixContract::fpIndex(m).empty());
  CHECK(!WayMatrixContract::fpIndex(m).back().kdTree.empty());
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));

  const auto&     wps    = WayMatrixContract::wayPoints(m);
  CHECK(WayMatrixContract::wpComponent(m).size() == wps.size());
  CHECK(WayMatrixContract::wayHeuristicScale(m) > 0.0);
  const WayPoint* begPtr = &wps[0];
  WayPath         path   = m.wayTo(&begPtr, 1, wps[0].position(), wps[wps.size() - 1]);
  CHECK(path.first() == &wps[0]);
  CHECK(path.last() == &wps[wps.size() - 1]);
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));

  // buildIndex() idempotency: repeated buildIndex() must not duplicate indexPoints/fpInd/wpKdTree/nextPointByX
  // or retain stale fpIndex entries.
  const size_t expectedIndexCount = wps.size() + WayMatrixContract::freePoints(m).size() + WayMatrixContract::startPoints(m).size();
  const size_t expectedFpCount    = WayMatrixContract::freePoints(m).size();
  CHECK(WayMatrixContract::indexPoints(m).size() == expectedIndexCount);
  CHECK(WayMatrixContract::fpInd(m).size() == expectedFpCount);

  m.buildIndex();
  CHECK(WayMatrixContract::indexPoints(m).size() == expectedIndexCount);
  CHECK(WayMatrixContract::fpInd(m).size() == expectedFpCount);
  CHECK(WayMatrixContract::freePointsByName(m).size() == expectedFpCount);
  CHECK(WayMatrixContract::fpIndex(m).empty());
  CHECK(WayMatrixContract::wpKdTree(m).size() == wps.size());
  CHECK(WayMatrixContract::nextPointByX(m).size() == expectedIndexCount);
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));

  // Adding a freepoint after buildIndex() clears freePointsByName and fpIndex so pointers can never dangle.
  m.addFreePoint({500.f, 0.f, 500.f}, {0.f, 0.f, 1.f}, "FP_BENCH_C");
  CHECK(WayMatrixContract::freePointsByName(m).empty());
  CHECK(WayMatrixContract::fpIndex(m).empty());
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));
  m.buildIndex();
  CHECK(WayMatrixContract::freePointsByName(m).size() == expectedFpCount + 1);
  CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));
  }

void baselineSaveAiQueueActions(const std::vector<AiQueue::AiAction>& actions,
                                Serialize& fout,
                                const World& world,
                                size_t& visitCount) {
  const uint32_t count = uint32_t(actions.size());
  fout.write(count);
  for(uint32_t idx = 0; idx < count; ++idx) {
    const auto& i = actions[idx];
    fout.write(uint32_t(i.act));
    fout.write(i.target, i.victim);
    int i1 = i.i1;
    if(i.act == AI_GoToPoint && i.point && (!i.s0.empty() || i.i1 == AiQueue::AiAction::ExternalPointWalk)) {
      int ordinal = 0;
      world.forEachWayPoint([&](const WayPoint& p) {
        ++visitCount;
        if(!p.isFreePoint() || p.name != i.point->name)
          return;
        ++ordinal;
        if(&p == i.point)
          i1 = ordinal;
        });
      }
    fout.write(i.point, i.func, i.i0, i1, i.s0);
    if(i.act == AI_PrintScreen)
      fout.write(i.i2, i.s1);
    }
  }

int baselineFreePointOrdinal(const WayMatrix& m, const WayPoint& target, size_t& visits) {
  int ordinal = 0;
  int found   = 0;
  m.forEachPoint([&](const WayPoint& p) {
    ++visits;
    if(!p.isFreePoint() || p.name != target.name)
      return;
    ++ordinal;
    if(&p == &target)
      found = ordinal;
    });
  return found;
  }

const WayPoint* baselineFindFreePointByOrdinal(const WayMatrix& m, std::string_view name, int targetOrd, size_t& visits) {
  int             ordinal = 0;
  const WayPoint* found   = nullptr;
  m.forEachPoint([&](const WayPoint& p) {
    ++visits;
    if(p.isFreePoint() && p.name == name && ++ordinal == targetOrd)
      found = &p;
    });
  return found;
  }

// 7. Indexed freePointOrdinal / findFreePointByOrdinal + AiQueue::save/loadElements parity & O(log F) complexity.
void testFreePointOrdinalAndAiQueueSaveLoad(World& world) {
  // 7a. Unit edge-case parity: pre-buildIndex fallback, post-buildIndex indexed zero-alloc,
  //     duplicate names, colliding waypoint/startPoint names, empty name, foreign WayPoint,
  //     out-of-range / non-positive ordinals, and post-buildIndex addFreePoint invalidation.
  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("WP_PLAIN", 0.f, 0.f, 0.f));
    net.points.push_back(makeAssetWp("FP_COLLIDE_WP", 10.f, 0.f, 0.f));
    WayMatrix m(world, net);
    m.addStartPoint({0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, "FP_COLLIDE_SP");
    m.addFreePoint({10.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_GUARD");
    m.addFreePoint({20.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_UNIQUE");
    m.addFreePoint({30.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_GUARD");
    m.addFreePoint({40.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_COLLIDE_WP");
    m.addFreePoint({50.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_COLLIDE_SP");
    m.addFreePoint({60.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_GUARD");
    m.addFreePoint({70.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "");

    WayPoint foreignFp({99.f, 0.f, 99.f}, {0.f, 0.f, 1.f}, "FP_GUARD", true);
    WayPoint foreignWp({99.f, 0.f, 99.f}, {0.f, 0.f, 1.f}, "FP_GUARD", false);

    auto verifyAll = [&](bool expectZeroAlloc) {
      const auto& wps = WayMatrixContract::wayPoints(m);
      const auto& fps = WayMatrixContract::freePoints(m);
      const auto& sps = WayMatrixContract::startPoints(m);
      size_t      baseVisits = 0;

      for(const auto& fp : fps) {
        const int baseOrd = baselineFreePointOrdinal(m, fp, baseVisits);
        uint64_t  allocCnt = 0, allocBytes = 0;
        int       optOrd = 0;
        {
          ScopedAllocCounter ac(allocCnt, allocBytes);
          optOrd = m.freePointOrdinal(fp);
        }
        CHECK(optOrd == baseOrd && optOrd > 0);
        if(expectZeroAlloc)
          CHECK(allocCnt == 0);

        const WayPoint* basePtr = baselineFindFreePointByOrdinal(m, fp.name, baseOrd, baseVisits);
        const WayPoint* optPtr  = nullptr;
        {
          ScopedAllocCounter ac(allocCnt, allocBytes);
          optPtr = m.findFreePointByOrdinal(fp.name, optOrd);
        }
        CHECK(optPtr == basePtr && optPtr == &fp);
        if(expectZeroAlloc)
          CHECK(allocCnt == 0);
        }

      // Non-freepoints, startPoints, and foreign pointers must return 0.
      for(const auto& wp : wps)
        CHECK(m.freePointOrdinal(wp) == 0);
      for(const auto& sp : sps)
        CHECK(m.freePointOrdinal(sp) == 0);
      CHECK(m.freePointOrdinal(foreignFp) == 0);
      CHECK(m.freePointOrdinal(foreignWp) == 0);

      // Non-positive, missing, and out-of-range ordinals must return nullptr.
      CHECK(m.findFreePointByOrdinal("FP_GUARD", 0) == nullptr);
      CHECK(m.findFreePointByOrdinal("FP_GUARD", -1) == nullptr);
      CHECK(m.findFreePointByOrdinal("FP_GUARD", 99) == nullptr);
      CHECK(m.findFreePointByOrdinal("FP_MISSING", 1) == nullptr);
      CHECK(m.findFreePointByOrdinal("WP_PLAIN", 1) == nullptr);
      };

    // Pre-buildIndex() fallback.
    CHECK(WayMatrixContract::freePointsByName(m).empty());
    verifyAll(false);

    // Post-buildIndex() indexed zero-alloc path.
    m.buildIndex();
    CHECK(WayMatrixContract::freePointsByName(m).size() == WayMatrixContract::freePoints(m).size());
    verifyAll(true);

    // Post-buildIndex() addFreePoint invalidation & fallback, then re-buildIndex().
    m.addFreePoint({80.f, 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_GUARD");
    CHECK(WayMatrixContract::freePointsByName(m).empty());
    verifyAll(false);
    const auto& fpsAfter = WayMatrixContract::freePoints(m);
    CHECK(m.freePointOrdinal(fpsAfter.back()) == 4);
    CHECK(m.findFreePointByOrdinal("FP_GUARD", 4) == &fpsAfter.back());

    m.buildIndex();
    CHECK(WayMatrixContract::freePointsByName(m).size() == WayMatrixContract::freePoints(m).size());
    verifyAll(true);
    CHECK(m.freePointOrdinal(fpsAfter.back()) == 4);
    CHECK(m.findFreePointByOrdinal("FP_GUARD", 4) == &fpsAfter.back());
  }

  // 7b. Acceptance criterion: 10,000 waypoints/freepoints (including duplicate names and collisions)
  //     + 1,000 AI_GoToPoint queues -> bit-identical save stream, exact WayPoint* restoration on load,
  //     and verified O(log F) step-count drop vs O(W) baseline scan.
  {
    constexpr size_t kNumWayPoints  = 6000;
    constexpr size_t kNumFreePoints = 4000;
    constexpr size_t kTotalPoints   = kNumWayPoints + kNumFreePoints;
    constexpr size_t kNumQueues     = 1000;

    asset::WayNet net;
    net.points.reserve(kNumWayPoints);
    for(size_t i = 0; i < kNumWayPoints; ++i) {
      std::string nm = (i < 16) ? ("FP_DUP_COLLIDE_" + std::to_string(i))
                                : ("WP_NODE_" + std::to_string(i));
      net.points.push_back(makeAssetWp(nm, float(i % 100) * 100.f, 0.f, float(i / 100) * 100.f));
      }

    auto synth = std::make_unique<WayMatrix>(world, net);
    for(size_t i = 0; i < 8; ++i)
      synth->addStartPoint({float(i) * 50.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, "FP_SP_COLLIDE_" + std::to_string(i));

    // Populate 4,000 freepoints: duplicate groups of 50 (500), 25 (1000), 10 (2000),
    // colliding names with waypoints/startPoints (120), and unique names (380).
    for(size_t g = 0; g < 10; ++g)
      for(size_t d = 0; d < 50; ++d)
        synth->addFreePoint({float(g * 50 + d), 0.f, 10.f}, {0.f, 0.f, 1.f}, "FP_G50_" + std::to_string(g));
    for(size_t g = 0; g < 40; ++g)
      for(size_t d = 0; d < 25; ++d)
        synth->addFreePoint({float(g * 25 + d), 0.f, 20.f}, {0.f, 0.f, 1.f}, "FP_G25_" + std::to_string(g));
    for(size_t g = 0; g < 200; ++g)
      for(size_t d = 0; d < 10; ++d)
        synth->addFreePoint({float(g * 10 + d), 0.f, 30.f}, {0.f, 0.f, 1.f}, "FP_G10_" + std::to_string(g));
    for(size_t i = 0; i < 16; ++i)
      for(size_t d = 0; d < 5; ++d)
        synth->addFreePoint({float(i * 5 + d), 0.f, 40.f}, {0.f, 0.f, 1.f}, "FP_DUP_COLLIDE_" + std::to_string(i));
    for(size_t i = 0; i < 8; ++i)
      for(size_t d = 0; d < 5; ++d)
        synth->addFreePoint({float(i * 5 + d), 0.f, 50.f}, {0.f, 0.f, 1.f}, "FP_SP_COLLIDE_" + std::to_string(i));
    for(size_t i = 0; i < 380; ++i)
      synth->addFreePoint({float(i), 0.f, 60.f}, {0.f, 0.f, 1.f}, "FP_UNIQ_" + std::to_string(i));

    CHECK(WayMatrixContract::wayPoints(*synth).size() == kNumWayPoints);
    CHECK(WayMatrixContract::freePoints(*synth).size() == kNumFreePoints);

    WayMatrixContract::ScopedWorldWayMatrixSwap swapGuard(world, std::move(synth));
    WayMatrix& wm = swapGuard.active();
    wm.buildIndex();
    CHECK(WayMatrixContract::freePointsByName(wm).size() == kNumFreePoints);

    const auto& wps = WayMatrixContract::wayPoints(wm);
    const auto& fps = WayMatrixContract::freePoints(wm);
    const auto& sps = WayMatrixContract::startPoints(wm);
    WayPoint    foreignFp({5.f, 0.f, 5.f}, {0.f, 0.f, 1.f}, "FP_G50_0", true);

    std::vector<std::vector<AiQueue::AiAction>> recipes(kNumQueues);
    std::vector<AiQueue>                        queues(kNumQueues);
    size_t                                      expectedExactFpActions = 0;

    for(size_t qIdx = 0; qIdx < kNumQueues; ++qIdx) {
      auto& rec = recipes[qIdx];
      // Primary exact freepoint AI_GoToPoint (alternating SavedGuardCommand with s0 and ExternalPointWalk with empty s0).
      const WayPoint& fp = fps[(qIdx * 37u + 13u) % kNumFreePoints];
      AiQueue::AiAction a = AiQueue::aiGoToPoint(fp);
      if((qIdx % 2u) == 0u) {
        a.i1       = AiQueue::AiAction::SavedGuardCommand;
        a.s0       = "GUARD_POST";
        a.activity = true;
        } else {
        a.i1       = AiQueue::AiAction::ExternalPointWalk;
        a.s0.clear();
        a.activity = false;
        }
      rec.push_back(a);
      ++expectedExactFpActions;

      // Mix in non-FP waypoint, startPoint, foreign WayPoint, and plain non-exact AI_GoToPoint edge cases.
      if(qIdx < 16) {
        AiQueue::AiAction wpAct = AiQueue::aiGoToPoint(wps[16 + qIdx]);
        wpAct.i1       = AiQueue::AiAction::SavedGuardCommand;
        wpAct.s0       = "WP_GUARD";
        wpAct.activity = true;
        rec.push_back(wpAct);
        } else if(qIdx < 24) {
        AiQueue::AiAction spAct = AiQueue::aiGoToPoint(sps[qIdx - 16]);
        spAct.i1       = AiQueue::AiAction::SavedGuardCommand;
        spAct.s0       = "SP_GUARD";
        spAct.activity = true;
        rec.push_back(spAct);
        } else if(qIdx < 32) {
        AiQueue::AiAction fAct = AiQueue::aiGoToPoint(foreignFp);
        fAct.i1 = AiQueue::AiAction::ExternalPointWalk;
        rec.push_back(fAct);
        } else if(qIdx < 64) {
        AiQueue::AiAction plainAct = AiQueue::aiGoToPoint(wps[100 + qIdx]);
        rec.push_back(plainAct);
        }

      for(const auto& act : rec)
        queues[qIdx].pushBack(AiQueue::AiAction(act), nullptr);
      }

    // Serialize all 1,000 queues with baseline linear scan vs indexed AiQueue::save.
    std::vector<uint8_t> baseBytes;
    size_t               baseSaveVisits = 0;
    {
      Tempest::MemWriter writer(baseBytes);
      Serialize          fout(writer);
      fout.setContext(&world);
      fout.setEntry("aiqueues");
      for(size_t qIdx = 0; qIdx < kNumQueues; ++qIdx)
        baselineSaveAiQueueActions(recipes[qIdx], fout, world, baseSaveVisits);
    }

    std::vector<uint8_t> optBytes;
    size_t               optSaveSteps = 0;
    {
      WayMatrixContract::ScopedLookupStepsProbe probe(wm, optSaveSteps);
      Tempest::MemWriter                        writer(optBytes);
      Serialize                                 fout(writer);
      fout.setContext(&world);
      fout.setEntry("aiqueues");
      for(size_t qIdx = 0; qIdx < kNumQueues; ++qIdx)
        queues[qIdx].save(fout, world);
    }

    CHECK(baseBytes == optBytes);
    CHECK(baseSaveVisits >= expectedExactFpActions * kTotalPoints);
    // Indexed freePointOrdinal is O(log F): <= 2 * ceil(log2(4000)) + 4 = 28 steps per lookup.
    CHECK(optSaveSteps > 0);
    CHECK(optSaveSteps <= (expectedExactFpActions + 32) * 32);

    // Deserialize all 1,000 queues via AiQueue::load and verify exact WayPoint* + metadata restoration + O(log F) steps.
    size_t optLoadSteps = 0;
    {
      WayMatrixContract::ScopedLookupStepsProbe probe(wm, optLoadSteps);
      Tempest::MemReader                        reader(optBytes);
      Serialize                                 fin(reader);
      fin.setContext(&world);
      CHECK(fin.setEntry("aiqueues"));
      for(size_t qIdx = 0; qIdx < kNumQueues; ++qIdx) {
        AiQueue loaded;
        loaded.load(fin, world);
        const auto& rec = recipes[qIdx];
        CHECK(loaded.size() == rec.size());
        for(size_t aIdx = 0; aIdx < rec.size(); ++aIdx) {
          const auto got = loaded.pop();
          const auto& exp = rec[aIdx];
          CHECK(got.act == exp.act);
          CHECK(got.s0 == exp.s0);
          CHECK(got.i1 == exp.i1);
          CHECK(got.activity == exp.activity);
          if(exp.point == &foreignFp) {
            // Foreign pointer was never in freePoints, so i1 stayed ExternalPointWalk (-2) and
            // Serialize::implRead resolved the name via findPoint("FP_G50_0", false).
            CHECK(got.point != nullptr && got.point->name == foreignFp.name);
            } else {
            CHECK(got.point == exp.point);
            }
          }
        }
    }
    // Indexed findFreePointByOrdinal is O(log F): <= ceil(log2(4000)) + 2 = 14 steps per lookup.
    CHECK(optLoadSteps > 0);
    CHECK(optLoadSteps <= expectedExactFpActions * 20);

    // Out-of-range ordinals (both past end of freePointsByName and in-bounds name mismatch)
    // must resolve to nullptr (matching pre-optimization forEachWayPoint).
    {
      std::vector<uint8_t> badOrdBytes;
      {
        Tempest::MemWriter writer(badOrdBytes);
        Serialize          fout(writer);
        fout.setContext(&world);
        fout.setEntry("bad_ord");
        fout.write(uint32_t(3));
        // Entry 0: SavedGuardCommand with out-of-range ordinal 9999 (hits end - it <= offset)
        fout.write(uint32_t(AI_GoToPoint));
        fout.write(static_cast<Npc*>(nullptr), static_cast<Npc*>(nullptr));
        fout.write(&fps[0], ScriptFn(0), int(0), int(9999), std::string("GUARD_POST"));
        // Entry 1: ExternalPointWalk with out-of-range ordinal 9999 (hits end - it <= offset)
        fout.write(uint32_t(AI_GoToPoint));
        fout.write(static_cast<Npc*>(nullptr), static_cast<Npc*>(nullptr));
        fout.write(&fps[0], ScriptFn(0), int(0), int(9999), std::string(""));
        // Entry 2: ExternalPointWalk with ordinal 51 on FP_G50_0 (50 duplicates; hits in-bounds cand->name != name)
        fout.write(uint32_t(AI_GoToPoint));
        fout.write(static_cast<Npc*>(nullptr), static_cast<Npc*>(nullptr));
        fout.write(&fps[0], ScriptFn(0), int(0), int(51), std::string(""));
      }
      AiQueue loaded;
      size_t  badSteps = 0;
      {
        WayMatrixContract::ScopedLookupStepsProbe probe(wm, badSteps);
        Tempest::MemReader                        reader(badOrdBytes);
        Serialize                                 fin(reader);
        fin.setContext(&world);
        CHECK(fin.setEntry("bad_ord"));
        loaded.load(fin, world);
      }
      CHECK(loaded.size() == 3);
      const auto a0 = loaded.pop();
      const auto a1 = loaded.pop();
      const auto a2 = loaded.pop();
      CHECK(a0.point == nullptr && a0.i1 == AiQueue::AiAction::SavedGuardCommand && a0.activity);
      CHECK(a1.point == nullptr && a1.i1 == AiQueue::AiAction::ExternalPointWalk && !a1.activity);
      CHECK(a2.point == nullptr && a2.i1 == AiQueue::AiAction::ExternalPointWalk && !a2.activity);
      CHECK(badSteps > 0 && badSteps <= 60);
    }

    std::printf("[aiqueue-fp-index] W=%zu F=%zu queues=%zu base_save_visits=%zu opt_save_steps=%zu opt_load_steps=%zu (%.1fx fewer save steps)\n",
                kTotalPoints, kNumFreePoints, kNumQueues, baseSaveVisits, optSaveSteps, optLoadSteps,
                optSaveSteps > 0 ? double(baseSaveVisits) / double(optSaveSteps) : 0.0);
  }
  }

// 2. Constructor Edge Resolution Parity (O(V + E) vs O(V * E) reference).
void testConstructorEdgeResolution(World& world) {
  auto verifyNet = [&](const asset::WayNet& net, const char* label, bool checkBuildConnections) {
    WayMatrix m(world, net);
    std::vector<WayMatrixContract::WayEdge> expectedEdges;
    WayMatrixContract::baselineResolveEdges(net, expectedEdges);

    const auto& actualEdges = WayMatrixContract::edges(m);
    if(actualEdges.size() != expectedEdges.size()) {
      std::fprintf(stderr, "Edge count mismatch in %s: %zu vs %zu\n",
                   label, actualEdges.size(), expectedEdges.size());
      CHECK(false);
      return;
      }
    for(size_t i = 0; i < actualEdges.size(); ++i) {
      if(actualEdges[i].a != expectedEdges[i].a || actualEdges[i].b != expectedEdges[i].b) {
        std::fprintf(stderr, "Edge[%zu] mismatch in %s: (%zu,%zu) vs (%zu,%zu)\n",
                     i, label, actualEdges[i].a, actualEdges[i].b,
                     expectedEdges[i].a, expectedEdges[i].b);
        CHECK(false);
        break;
        }
      }

    if(checkBuildConnections) {
      m.buildIndex();
      const auto& wps = WayMatrixContract::wayPoints(m);
      std::vector<std::vector<std::pair<const WayPoint*, int32_t>>> expectedConns(wps.size());
      for(const auto& e : expectedEdges) {
        if(e.a < wps.size() && e.b < wps.size()) {
          const int32_t len = int32_t(std::sqrt(wps[e.a].qDistTo(wps[e.b].pos)));
          if(len > 0) {
            expectedConns[e.a].emplace_back(&wps[e.b], len);
            expectedConns[e.b].emplace_back(&wps[e.a], len);
            }
          }
        }
      for(size_t i = 0; i < wps.size(); ++i) {
        const auto& actualConns = wps[i].connections();
        CHECK(actualConns.size() == expectedConns[i].size());
        if(actualConns.size() == expectedConns[i].size()) {
          for(size_t j = 0; j < actualConns.size(); ++j) {
            CHECK(actualConns[j].point == expectedConns[i][j].first);
            CHECK(actualConns[j].len == expectedConns[i][j].second);
            }
          }
        }
      }
    };

  // Empty graph.
  {
    asset::WayNet net;
    verifyNet(net, "empty_graph", true);
  }

  // Empty points + dangling/null edges -> e.a = 0, e.b = 0.
  {
    asset::WayNet net;
    auto orphan = makeAssetWp("ORPHAN", 10.f, 0.f, 10.f);
    net.edges.emplace_back(orphan, nullptr);
    net.edges.emplace_back(nullptr, orphan);
    verifyNet(net, "empty_points_with_edges", true);
  }

  // Single point: no edges, self-edge, missing & nullptr edges.
  {
    asset::WayNet net;
    auto p0     = makeAssetWp("SINGLE", 0.f, 0.f, 0.f);
    auto orphan = makeAssetWp("ORPHAN", 100.f, 0.f, 0.f);
    net.points.push_back(p0);
    net.edges.emplace_back(p0, p0);
    net.edges.emplace_back(p0, orphan);
    net.edges.emplace_back(nullptr, p0);
    net.edges.emplace_back(nullptr, nullptr);
    verifyNet(net, "single_point_edges", true);
  }

  // Duplicate shared_ptr<asset::WayPoint> entries in dat.points (must resolve to first occurrence).
  {
    asset::WayNet net;
    auto p0   = makeAssetWp("P0", 0.f, 0.f, 0.f);
    auto p1   = makeAssetWp("P1", 200.f, 0.f, 0.f);
    auto pDup = makeAssetWp("PDUP", 400.f, 0.f, 0.f);
    auto p3   = makeAssetWp("P3", 600.f, 0.f, 0.f);
    auto miss = makeAssetWp("MISS", 800.f, 0.f, 0.f);
    net.points = {p0, p1, pDup, p3, pDup, p1};
    net.edges.emplace_back(p0, pDup);   // must resolve pDup -> index 2 (not 4)
    net.edges.emplace_back(pDup, p1);   // must resolve (2, 1), not (4, 5)
    net.edges.emplace_back(pDup, pDup); // self-edge at (2, 2)
    net.edges.emplace_back(p3, miss);   // (3, 6)
    net.edges.emplace_back(miss, nullptr); // (6, 6)
    verifyNet(net, "duplicate_ptrs_and_missing", true);
  }

  // Random 1k and 5k graphs with self-edges, duplicates, missing, and nullptr endpoints.
  for(const size_t n : {size_t(1000), size_t(5000)}) {
    asset::WayNet net = makeRandomWayNet(n, n * 2, uint32_t(0xED6E0000u + n), false);
    auto          miss = makeAssetWp("MISSING", 123.f, 0.f, 456.f);
    net.points.push_back(net.points[n / 3]);
    net.points.push_back(net.points[n / 7]);
    net.edges.emplace_back(net.points[n / 3], net.points[n / 7]);
    net.edges.emplace_back(net.points[n / 5], net.points[n / 5]);
    net.edges.emplace_back(net.points[0], miss);
    net.edges.emplace_back(nullptr, net.points[1]);
    net.edges.emplace_back(miss, nullptr);
    verifyNet(net, n == 1000 ? "random_1k_edges" : "random_5k_edges", true);
    }
  }

// 3. findWayPoint Bit-for-Bit Pointer Parity vs Reference Linear Scan + 0-alloc.
void testFindWayPointParity(World& world) {
  const std::function<bool(const WayPoint&)> acceptAll = [](const WayPoint&) { return true; };
  const std::function<bool(const WayPoint&)> rejectAll = [](const WayPoint&) { return false; };

  auto checkParity = [&](const WayMatrix& m,
                         const Tempest::Vec3& at,
                         const std::function<bool(const WayPoint&)>& filter,
                         const char* label,
                         bool checkZeroAlloc = true) {
    const WayPoint* expected = WayMatrixContract::baselineFindWayPoint(m, at, filter);
    uint64_t        allocCnt = 0;
    uint64_t        allocByt = 0;
    const WayPoint* actual   = nullptr;
    if(checkZeroAlloc) {
      ScopedAllocCounter ac(allocCnt, allocByt);
      actual = m.findWayPoint(at, filter);
      } else {
      actual = m.findWayPoint(at, filter);
      }
    if(actual != expected) {
      std::fprintf(stderr, "findWayPoint mismatch in %s at (%.3f, %.3f, %.3f): actual=%p expected=%p\n",
                   label, double(at.x), double(at.y), double(at.z),
                   static_cast<const void*>(actual), static_cast<const void*>(expected));
      CHECK(false);
      }
    if(checkZeroAlloc)
      CHECK(allocCnt == 0 && allocByt == 0);
    };

  // Empty wayPoints (pre and post buildIndex).
  {
    asset::WayNet net;
    WayMatrix     m(world, net);
    checkParity(m, {0.f, 0.f, 0.f}, acceptAll, "wp_empty_pre");
    m.buildIndex();
    checkParity(m, {0.f, 0.f, 0.f}, acceptAll, "wp_empty_post");
  }

  // Single node (accepted, rejected, zero distance).
  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("ONLY", 10.f, 20.f, 30.f));
    WayMatrix m(world, net);
    checkParity(m, {10.f, 20.f, 30.f}, acceptAll, "wp_single_pre");
    m.buildIndex();
    checkParity(m, {10.f, 20.f, 30.f}, acceptAll, "wp_single_exact");
    checkParity(m, {50.f, 20.f, 30.f}, acceptAll, "wp_single_near");
    checkParity(m, {10.f, 20.f, 30.f}, rejectAll, "wp_single_reject");
  }

  // Ties, coincident coordinates, closer-rejected filter, huge/overflow distances, non-finite queries.
  {
    asset::WayNet net;
    // Indices 0..3: coincident at (100, 0, 100)
    net.points.push_back(makeAssetWp("CO_0", 100.f, 0.f, 100.f));
    net.points.push_back(makeAssetWp("CO_1", 100.f, 0.f, 100.f));
    net.points.push_back(makeAssetWp("CO_2", 100.f, 0.f, 100.f));
    net.points.push_back(makeAssetWp("CO_3", 100.f, 0.f, 100.f));
    // Indices 4..9: equidistant circle of radius 500 around (0, 0, 0)
    net.points.push_back(makeAssetWp("TIE_A",  500.f, 0.f,    0.f));
    net.points.push_back(makeAssetWp("TIE_B", -500.f, 0.f,    0.f));
    net.points.push_back(makeAssetWp("TIE_C",    0.f, 0.f,  500.f));
    net.points.push_back(makeAssetWp("TIE_D",    0.f, 0.f, -500.f));
    net.points.push_back(makeAssetWp("TIE_E",  300.f, 0.f,  400.f));
    net.points.push_back(makeAssetWp("TIE_F", -300.f, 0.f, -400.f));
    // Indices 10..12: origin and farther nodes
    net.points.push_back(makeAssetWp("ORIGIN", 0.f, 0.f, 0.f));
    net.points.push_back(makeAssetWp("FAR_1", 1000.f, 200.f, -700.f));
    net.points.push_back(makeAssetWp("FAR_2", -1200.f, -150.f, 900.f));

    WayMatrix m(world, net);
    // Pre-buildIndex fallback checks.
    checkParity(m, {100.f, 0.f, 100.f}, acceptAll, "wp_pre_build_coincident");
    checkParity(m, {0.f, 0.f, 0.f}, acceptAll, "wp_pre_build_origin");

    m.buildIndex();
    checkParity(m, {100.f, 0.f, 100.f}, acceptAll, "wp_coincident_first");
    checkParity(m, {0.f, 0.f, 0.f}, acceptAll, "wp_origin_zero_dist");

    // Reject CO_0 and CO_1 -> must pick CO_2 (index 2).
    const std::function<bool(const WayPoint&)> skipCo01 = [](const WayPoint& w) {
      return w.name != "CO_0" && w.name != "CO_1";
      };
    checkParity(m, {100.f, 0.f, 100.f}, skipCo01, "wp_coincident_skip01");

    // Reject ORIGIN -> equidistant TIE_A..TIE_F at distance 500 -> must pick TIE_A (lowest wpIdx).
    const std::function<bool(const WayPoint&)> skipOrigin = [](const WayPoint& w) {
      return w.name != "ORIGIN";
      };
    checkParity(m, {0.f, 0.f, 0.f}, skipOrigin, "wp_tie_lowest_idx");

    // Reject ORIGIN, TIE_A, TIE_B -> must pick TIE_C.
    const std::function<bool(const WayPoint&)> skipOriginAB = [](const WayPoint& w) {
      return w.name != "ORIGIN" && w.name != "TIE_A" && w.name != "TIE_B";
      };
    checkParity(m, {0.f, 0.f, 0.f}, skipOriginAB, "wp_tie_skip_ab");

    // Reject everything closer than FAR_2.
    const std::function<bool(const WayPoint&)> onlyFar2 = [](const WayPoint& w) {
      return w.name == "FAR_2";
      };
    checkParity(m, {0.f, 0.f, 0.f}, onlyFar2, "wp_only_far2");
    checkParity(m, {0.f, 0.f, 0.f}, rejectAll, "wp_reject_all");

    // Huge/overflow coordinates: l == +inf -> must return nullptr; huge finite -> parity with linear scan.
    const float halfMaxRoot = std::sqrt(std::numeric_limits<float>::max() * 0.5f);
    float       exactMaxX   = std::sqrt(std::numeric_limits<float>::max());
    for(int step = 0; step < 8 && exactMaxX * exactMaxX > std::numeric_limits<float>::max(); ++step)
      exactMaxX = std::nextafter(exactMaxX, 0.f);
    const Tempest::Vec3 overflowQueries[] = {
      {1e20f, 0.f, 0.f},
      {std::numeric_limits<float>::max(), 0.f, 0.f},
      {-std::numeric_limits<float>::max(), 0.f, 0.f},
      };
    for(const auto& oq : overflowQueries) {
      CHECK(m.findWayPoint(oq, acceptAll) == nullptr);
      checkParity(m, oq, acceptAll, "wp_huge_overflow");
      }
    const Tempest::Vec3 hugeFiniteQueries[] = {
      {exactMaxX, 0.f, 0.f},
      {halfMaxRoot, halfMaxRoot, 0.f},
      };
    for(const auto& hq : hugeFiniteQueries)
      checkParity(m, hq, acceptAll, "wp_huge_finite");

    // Non-finite query coordinates (NaN, +inf, -inf).
    const float qNaN = std::numeric_limits<float>::quiet_NaN();
    const float pInf = std::numeric_limits<float>::infinity();
    const float nInf = -std::numeric_limits<float>::infinity();
    const Tempest::Vec3 nonFiniteQueries[] = {
      {qNaN, 0.f, 0.f},
      {0.f, qNaN, 0.f},
      {0.f, 0.f, qNaN},
      {pInf, 0.f, 0.f},
      {0.f, nInf, 0.f},
      {0.f, 0.f, pInf},
      };
    for(const auto& nfq : nonFiniteQueries)
      checkParity(m, nfq, acceptAll, "wp_nonfinite_query");
  }

  // Randomized & clustered 1k, 5k, 10k parity tests (unfiltered + selective filters).
  for(const bool clustered : {false, true}) {
    for(const size_t n : {size_t(1000), size_t(5000), size_t(10000)}) {
      asset::WayNet net = makeRandomWayNet(n, 0, uint32_t(0xF1AD0000u + n + (clustered ? 7u : 0u)), clustered);
      // Inject a few shared coordinates and exact ties in the graph.
      net.points[10]->position = net.points[5]->position;
      net.points[20]->position = net.points[5]->position;
      WayMatrix m(world, net);
      m.buildIndex();

      const auto& wps = WayMatrixContract::wayPoints(m);
      const std::function<bool(const WayPoint&)> selectiveFilter = [](const WayPoint& w) {
        return w.pos.y > 0.f && !w.name.empty() &&
               (w.name.back() == '0' || w.name.back() == '3' || w.name.back() == '7');
        };

      std::mt19937                          qRng(uint32_t(0xCAFE0000u + n));
      std::uniform_real_distribution<float> qDist(-5500.f, 5500.f);
      const size_t                          numQueries = (n <= 1000) ? 120u : 60u;

      // Exact waypoint coordinates + coincident + random queries.
      checkParity(m, wps[5].pos, acceptAll, "wp_scale_coincident");
      checkParity(m, wps[5].pos, selectiveFilter, "wp_scale_coincident_filtered");
      for(size_t q = 0; q < numQueries; ++q) {
        const Tempest::Vec3 at = (q % 5u == 0u)
                                   ? wps[(q * 73u) % n].pos
                                   : Tempest::Vec3{qDist(qRng), qDist(qRng) * 0.05f, qDist(qRng)};
        checkParity(m, at, acceptAll, "wp_scale_unfiltered");
        checkParity(m, at, selectiveFilter, "wp_scale_filtered");
        }
      }
    }
  }

// 4. findNextPoint Bit-for-Bit Pointer Parity vs Reference Linear Scan + 0-alloc.
void testFindNextPointParity(World& world) {
  auto checkParity = [&](const WayMatrix& m, const Tempest::Vec3& at, const char* label) {
    const WayPoint* expected = WayMatrixContract::baselineFindNextPoint(m, at);
    uint64_t        allocCnt = 0;
    uint64_t        allocByt = 0;
    const WayPoint* actual   = nullptr;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      actual = m.findNextPoint(at);
    }
    if(actual != expected) {
      std::fprintf(stderr, "findNextPoint mismatch in %s at (%.3f, %.3f, %.3f): actual=%p expected=%p\n",
                   label, double(at.x), double(at.y), double(at.z),
                   static_cast<const void*>(actual), static_cast<const void*>(expected));
      CHECK(false);
      }
    CHECK(allocCnt == 0 && allocByt == 0);
    };

  // Empty indexPoints & pre-buildIndex fallback.
  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("WP_PRE", 0.f, 0.f, 0.f));
    WayMatrix m(world, net);
    checkParity(m, {0.f, 0.f, 0.f}, "np_pre_build");
    m.buildIndex();
    checkParity(m, {0.f, 0.f, 0.f}, "np_post_build_origin");
  }

  // Exact 800.f boundary, 799.f / 600^2+529^2 vs 600^2+530^2, locks, ties, all-locked, non-finite.
  {
    asset::WayNet net;
    // Notice names are chosen so sorted indexPoints order differs from creation order.
    net.points.push_back(makeAssetWp("P_EXACT_800", 800.f, 0.f, 0.f));       // l == 640000.f -> MUST NOT match
    net.points.push_back(makeAssetWp("P_TIE_Z_600",   0.f, 0.f, 600.f));     // l == 360000.f
    net.points.push_back(makeAssetWp("P_TIE_A_600", 600.f, 0.f,   0.f));     // l == 360000.f (sorts before P_TIE_Z_600)
    net.points.push_back(makeAssetWp("P_CLOSER_200", 200.f, 0.f, 0.f));      // l == 40000.f
    net.points.push_back(makeAssetWp("P_DIAG_IN",   600.f, 0.f, 529.f));     // 360000 + 279841 = 639841 < 640000
    net.points.push_back(makeAssetWp("P_DIAG_OUT",  600.f, 0.f, 530.f));     // 360000 + 280900 = 640900 > 640000
    net.points.push_back(makeAssetWp("P_BOUND_799", 799.f, 0.f,   0.f));     // 638401 < 640000
    net.points.push_back(makeAssetWp("P_EXACT_800_NEG", -800.f, 0.f, 0.f));  // l == 640000.f

    WayMatrix m(world, net);
    m.addFreePoint({0.f, 0.f, -600.f}, {0.f, 0.f, 1.f}, "FP_TIE_M_600");    // sorts before P_TIE_*
    m.addStartPoint({0.f, 0.f, 600.f}, {0.f, 0.f, 1.f}, "SP_TIE_Z_600");
    m.buildIndex();

    const WayPoint* exact800 = m.findPoint("P_EXACT_800", false);
    const WayPoint* tieFP    = m.findPoint("FP_TIE_M_600", false);
    const WayPoint* tieA     = m.findPoint("P_TIE_A_600", false);
    const WayPoint* tieZ     = m.findPoint("P_TIE_Z_600", false);
    const WayPoint* closer   = m.findPoint("P_CLOSER_200", false);
    const WayPoint* diagIn   = m.findPoint("P_DIAG_IN", false);
    const WayPoint* bound799 = m.findPoint("P_BOUND_799", false);
    CHECK(exact800 && tieFP && tieA && tieZ && closer && diagIn && bound799);

    // Exact 800.f from origin: lock everything strictly closer (< 800.f).
    {
      FpLock l0(tieFP), l1(tieA), l2(tieZ), l3(closer), l4(diagIn), l5(bound799), l6(m.findPoint("SP_TIE_Z_600", false));
      CHECK(m.findNextPoint({0.f, 0.f, 0.f}) == nullptr);
      checkParity(m, {0.f, 0.f, 0.f}, "np_exact_800_excluded");
    }

    // With P_BOUND_799 unlocked and all closer locked -> returns P_BOUND_799.
    {
      FpLock l0(tieFP), l1(tieA), l2(tieZ), l3(closer), l4(diagIn), l6(m.findPoint("SP_TIE_Z_600", false));
      CHECK(m.findNextPoint({0.f, 0.f, 0.f}) == bound799);
      checkParity(m, {0.f, 0.f, 0.f}, "np_799_accepted");
    }

    // With P_DIAG_IN unlocked and all other <800 points locked -> returns P_DIAG_IN.
    {
      FpLock l0(tieFP), l1(tieA), l2(tieZ), l3(closer), l5(bound799), l6(m.findPoint("SP_TIE_Z_600", false));
      CHECK(m.findNextPoint({0.f, 0.f, 0.f}) == diagIn);
      checkParity(m, {0.f, 0.f, 0.f}, "np_diag_in_accepted");
    }

    // With P_CLOSER_200 locked -> equidistant ties at 600.f -> lowest sorted indexPoints wins (FP_TIE_M_600).
    {
      FpLock l3(closer);
      CHECK(m.findNextPoint({0.f, 0.f, 0.f}) == tieFP);
      checkParity(m, {0.f, 0.f, 0.f}, "np_tie_fp_first");
    }

    // Lock FP_TIE_M_600 as well -> P_TIE_A_600 wins.
    {
      FpLock l0(tieFP), l3(closer);
      CHECK(m.findNextPoint({0.f, 0.f, 0.f}) == tieA);
      checkParity(m, {0.f, 0.f, 0.f}, "np_tie_a_second");
    }

    // Non-finite query coordinates.
    const float qNaN = std::numeric_limits<float>::quiet_NaN();
    const float pInf = std::numeric_limits<float>::infinity();
    const float nInf = -std::numeric_limits<float>::infinity();
    for(const Tempest::Vec3 nfq : {Tempest::Vec3{qNaN, 0.f, 0.f},
                                  Tempest::Vec3{0.f, qNaN, 0.f},
                                  Tempest::Vec3{pInf, 0.f, 0.f},
                                  Tempest::Vec3{0.f, 0.f, nInf}}) {
      checkParity(m, nfq, "np_nonfinite");
      }
  }

  // Randomized & clustered 1k, 5k, 10k parity tests with locks.
  for(const bool clustered : {false, true}) {
    for(const size_t n : {size_t(1000), size_t(5000), size_t(10000)}) {
      asset::WayNet net = makeRandomWayNet(n, 0, uint32_t(0x9E370000u + n + (clustered ? 3u : 0u)), clustered);
      // Add shared-X entries across wayPoints and freePoints.
      net.points[1]->position.x = 500.f;
      net.points[2]->position.x = 500.f;
      WayMatrix m(world, net);
      for(size_t f = 0; f < 50; ++f)
        m.addFreePoint({500.f, 0.f, float(int(f) * 30 - 750)}, {0.f, 0.f, 1.f}, shortWpName(f, "FP_"));
      m.buildIndex();

      const auto&         idxPts = WayMatrixContract::indexPoints(m);
      std::vector<FpLock> locks;
      for(size_t i = 0; i < idxPts.size(); i += 3)
        locks.emplace_back(idxPts[i]);

      std::mt19937                          qRng(uint32_t(0xA11CE000u + n));
      std::uniform_real_distribution<float> qDist(-5500.f, 5500.f);
      const size_t                          numQueries = (n <= 1000) ? 120u : 60u;

      checkParity(m, {500.f, 0.f, 0.f}, "np_scale_shared_x");
      for(size_t q = 0; q < numQueries; ++q) {
        const Tempest::Vec3 at = (q % 4u == 0u)
                                   ? idxPts[(q * 97u) % idxPts.size()]->position()
                                   : Tempest::Vec3{qDist(qRng), qDist(qRng) * 0.05f, qDist(qRng)};
        checkParity(m, at, "np_scale_random");
        }
      }
    }
  }

// 5. deadPoint() Parity + 0-alloc.
void testDeadPointParity(World& world) {
  auto checkDead = [&](const WayMatrix& m, bool expectPresent, const char* label) {
    const WayPoint& expected = WayMatrixContract::baselineDeadPoint(m);
    uint64_t        allocCnt = 0;
    uint64_t        allocByt = 0;
    const WayPoint* actual   = nullptr;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      actual = &m.deadPoint();
    }
    if(expectPresent) {
      if(actual != &expected) {
        std::fprintf(stderr, "deadPoint mismatch in %s: actual=%p expected=%p\n",
                     label, static_cast<const void*>(actual), static_cast<const void*>(&expected));
        CHECK(false);
        }
      } else {
      CHECK(actual != nullptr);
      if(actual != nullptr) {
        CHECK(actual->name == expected.name);
        CHECK(actual->pos == expected.pos);
        CHECK(actual->dir == expected.dir);
        CHECK(actual->isFreePoint() == expected.isFreePoint());
        }
      }
    CHECK(allocCnt == 0 && allocByt == 0);
    };

  // Pre-buildIndex() & absent "TOT" with lexicographic neighbors.
  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("TO", 1.f, 0.f, 0.f));
    net.points.push_back(makeAssetWp("TOR", 2.f, 0.f, 0.f));
    net.points.push_back(makeAssetWp("TOTEM", 3.f, 0.f, 0.f));
    net.points.push_back(makeAssetWp("TOU", 4.f, 0.f, 0.f));
    WayMatrix m(world, net);
    checkDead(m, false, "dead_pre_build");
    CHECK(m.deadPoint().pos == Tempest::Vec3(-1000.f, -1000.f, -1000.f));
    m.buildIndex();
    checkDead(m, false, "dead_absent");
    CHECK(m.deadPoint().pos == Tempest::Vec3(-1000.f, -1000.f, -1000.f));
  }

  // Single "TOT" in wayPoints.
  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("AAA", 10.f, 0.f, 0.f));
    net.points.push_back(makeAssetWp("TOT", 20.f, 30.f, 40.f));
    net.points.push_back(makeAssetWp("ZZZ", 50.f, 0.f, 0.f));
    WayMatrix m(world, net);
    m.buildIndex();
    checkDead(m, true, "dead_single_wp");
    CHECK(m.deadPoint().pos == Tempest::Vec3(20.f, 30.f, 40.f));
  }

  // Single "TOT" in freePoints, and multiple "TOT" across wayPoints/freePoints/startPoints.
  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("AAA", 10.f, 0.f, 0.f));
    WayMatrix m(world, net);
    m.addFreePoint({77.f, 88.f, 99.f}, {0.f, 0.f, 1.f}, "TOT");
    m.buildIndex();
    checkDead(m, true, "dead_single_fp");
    CHECK(m.deadPoint().pos == Tempest::Vec3(77.f, 88.f, 99.f));
  }

  {
    asset::WayNet net;
    net.points.push_back(makeAssetWp("TOT", 11.f, 22.f, 33.f));
    net.points.push_back(makeAssetWp("MID", 44.f, 55.f, 66.f));
    WayMatrix m(world, net);
    m.addFreePoint({77.f, 88.f, 99.f}, {0.f, 0.f, 1.f}, "TOT");
    m.addStartPoint({111.f, 222.f, 333.f}, {0.f, 0.f, 1.f}, "TOT");
    m.buildIndex();
    checkDead(m, true, "dead_multiple_tot");
  }
  }

// 6. wayTo() & WayPath::reserve() Parity + Allocation Check.
void testWayToAndWayPathParity(World& world) {
  // WayPath::reserve() contract.
  {
    WayPath p;
    WayPoint dummy({1.f, 2.f, 3.f}, "DUMMY");
    p.reserve(64);
    CHECK(WayMatrixContract::pathCapBytes(p) >= 64u * sizeof(const WayPoint*));
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      for(size_t i = 0; i < 64; ++i)
        p.add(dummy);
    }
    CHECK(allocCnt == 0 && allocByt == 0);
    CHECK(WayMatrixContract::pathDat(p).size() == 64);
  }

  // Empty wayPoints, beginSz == 0, disconnected free-point, connected non-wayPoint.
  {
    asset::WayNet emptyNet;
    WayMatrix     emptyM(world, emptyNet);
    emptyM.buildIndex();
    WayPoint freeEnd({10.f, 0.f, 10.f}, "FP_ALONE");
    {
      uint64_t allocCnt = 0;
      uint64_t allocByt = 0;
      WayPath  p;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        p = emptyM.wayTo(nullptr, 0, {0.f, 0.f, 0.f}, freeEnd);
      }
      CHECK(p.first() == nullptr);
      CHECK(allocCnt == 0 && allocByt == 0);
    }
    {
      const WayPoint* b = &freeEnd;
      checkWayPathEqual(world, emptyM, &b, 1, {0.f, 0.f, 0.f}, freeEnd, "empty_net_free_end");
    }
  }

  // Small graph: disconnected components, self, single-hop, multi-begin, unconnected & connected non-wayPoint.
  {
    asset::WayNet net;
    auto          a = makeAssetWp("A",   0.f, 0.f,   0.f);
    auto          b = makeAssetWp("B", 200.f, 0.f,   0.f);
    auto          c = makeAssetWp("C", 400.f, 0.f,   0.f);
    auto          d = makeAssetWp("D", 400.f, 0.f, 200.f);
    auto          iso = makeAssetWp("ISO", 2000.f, 0.f, 2000.f);
    net.points = {a, b, c, d, iso};
    net.edges.emplace_back(a, b);
    net.edges.emplace_back(b, c);
    net.edges.emplace_back(c, d);
    net.edges.emplace_back(a, d); // shortcut 0 -> 3 length ~447 vs 200+200+200 = 600

    WayMatrix m(world, net);
    m.addFreePoint({50.f, 0.f, 50.f}, {0.f, 0.f, 1.f}, "FP_FREE");
    m.buildIndex();

    const auto& wps = WayMatrixContract::wayPoints(m);
    const WayPoint* wpA   = &wps[0];
    const WayPoint* wpB   = &wps[1];
    const WayPoint* wpC   = &wps[2];
    const WayPoint* wpD   = &wps[3];
    const WayPoint* wpIso = &wps[4];

    // begin == &end
    checkWayPathEqual(world, m, &wpA, 1, wpA->position(), *wpA, "wayto_self");
    // single hop
    checkWayPathEqual(world, m, &wpA, 1, wpA->position(), *wpB, "wayto_single_hop");
    // multi-hop with shortcut
    checkWayPathEqual(world, m, &wpA, 1, wpA->position(), *wpD, "wayto_shortcut");
    checkWayPathEqual(world, m, &wpA, 1, wpA->position(), *wpC, "wayto_via_ab_c");
    // multi-begin selection
    const WayPoint* multiBeg[] = {wpA, wpB, wpD};
    checkWayPathEqual(world, m, multiBeg, 3, {390.f, 0.f, 190.f}, *wpC, "wayto_multi_begin_near_d");
    checkWayPathEqual(world, m, multiBeg, 3, {210.f, 0.f, 10.f}, *wpC, "wayto_multi_begin_near_b");
    // unreachable component (0 allocs)
    checkWayPathEqual(world, m, &wpA, 1, wpA->position(), *wpIso, "wayto_unreachable");
    {
      uint64_t allocCnt = 0;
      uint64_t allocByt = 0;
      WayPath  unreach;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        unreach = m.wayTo(&wpA, 1, wpA->position(), *wpIso);
      }
      CHECK(unreach.first() == nullptr);
      CHECK(allocCnt == 0 && allocByt == 0);
    }
    // unconnected free-point target
    const WayPoint* fpFree = m.findPoint("FP_FREE", false);
    CHECK(fpFree != nullptr);
    if(fpFree != nullptr)
      checkWayPathEqual(world, m, &wpA, 1, wpA->position(), *fpFree, "wayto_unconnected_fp");
    // connected non-wayPoint target (not in wayPoints, isConnected() == true -> empty)
    WayPoint foreignA({0.f, 0.f, 0.f}, "FOREIGN_A");
    WayPoint foreignB({100.f, 0.f, 0.f}, "FOREIGN_B");
    foreignA.connect(foreignB);
    checkWayPathEqual(world, m, &wpA, 1, wpA->position(), foreignA, "wayto_connected_foreign");
  }

  // Long 500-hop chain (forces pathScratch growth beyond initial 256, then checks steady-state <= 1 alloc).
  {
    constexpr size_t kChainLen = 505;
    asset::WayNet    net;
    net.points.reserve(kChainLen);
    for(size_t i = 0; i < kChainLen; ++i)
      net.points.push_back(makeAssetWp(shortWpName(i, "CH_"), float(i) * 150.f, 0.f, 0.f));
    for(size_t i = 0; i + 1 < kChainLen; ++i)
      net.edges.emplace_back(net.points[i], net.points[i + 1]);

    WayMatrix m(world, net);
    m.buildIndex();
    const auto&     wps    = WayMatrixContract::wayPoints(m);
    const WayPoint* begPtr = &wps[0];

    // Warm pathScratch to >= kChainLen.
    checkWayPathEqual(world, m, &begPtr, 1, wps[0].position(), wps[kChainLen - 1], "wayto_chain_505");
    CHECK(WayMatrixContract::pathScratch(m).capacity() >= kChainLen);

    // Steady-state 505-hop call: exactly 1 allocation for WayPath::dat, 0 in pathScratch.
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    WayPath  warmPath;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      warmPath = m.wayTo(&begPtr, 1, wps[0].position(), wps[kChainLen - 1]);
    }
    CHECK(WayMatrixContract::pathDat(warmPath).size() == kChainLen);
    CHECK(allocCnt <= 1);
    CHECK(allocByt == kChainLen * sizeof(const WayPoint*));
  }

  // Cycle & tie grid graph (10x10 = 100 nodes, many equal-length shortest paths).
  // A* + pathParent may pick a different equal-length shortest path than baselineWayTo's
  // connections()-order BFS, so verify endpoints, consecutive edges, exact shortest-path
  // distance vs baselineWayTo & reference Dijkstra, and WayPath save/load round-trip.
  {
    asset::WayNet net = makeGridWayNet(10, 10, 200.f);
    auto          mPtr = std::make_unique<WayMatrix>(world, net);
    WayMatrixContract::ScopedWorldWayMatrixSwap swapGuard(world, std::move(mPtr));
    WayMatrix&                                  m = swapGuard.active();
    m.buildIndex();
    const auto& wps = WayMatrixContract::wayPoints(m);
    for(size_t s : {size_t(0), size_t(13), size_t(45), size_t(82)}) {
      for(size_t e : {size_t(99), size_t(55), size_t(7), size_t(70)}) {
        const WayPoint*      begPtr   = &wps[s];
        const WayPath        basePath = WayMatrixContract::baselineWayTo(m, &begPtr, 1, wps[s].position(), wps[e]);
        const WayPath        optPath  = m.wayTo(&begPtr, 1, wps[s].position(), wps[e]);
        const RefWayToResult ref      = referenceWayToOracle(m, &begPtr, 1, wps[s].position(), wps[e]);
        CHECK(optPath.first() == basePath.first());
        CHECK(optPath.last() == basePath.last());
        verifyWayPathOptimal(world, m, &begPtr, 1, wps[s].position(), wps[e], ref, optPath, "wayto_grid_ties", true);
        }
      }
  }
  }

// 8. #2704 Weighted / Non-Uniform wayTo Optimality, A* Admissibility & Scaling Suite.
void testWayToWeightedAndAStar(World& world) {
  // 8a. Graph where unweighted hop-count BFS (baselineWayTo) returns a suboptimal path (2 hops, len 2004),
  //     while Dijkstra/A* (wayTo) finds the true shortest weighted path (4 hops, len 100).
  {
    asset::WayNet net;
    auto a = makeAssetWp("A",   0.f, 0.f,    0.f);
    auto x = makeAssetWp("X",   0.f, 0.f, 1000.f);
    auto b = makeAssetWp("B",  25.f, 0.f,    0.f);
    auto c = makeAssetWp("C",  50.f, 0.f,    0.f);
    auto d = makeAssetWp("D",  75.f, 0.f,    0.f);
    auto e = makeAssetWp("E", 100.f, 0.f,    0.f);
    net.points = {a, x, b, c, d, e};
    net.edges.emplace_back(a, x); // 1000
    net.edges.emplace_back(x, e); // 1004 -> 2 hops, total 2004
    net.edges.emplace_back(e, d); // 25
    net.edges.emplace_back(d, c); // 25
    net.edges.emplace_back(c, b); // 25
    net.edges.emplace_back(b, a); // 25   -> 4 hops, total 100

    WayMatrix m(world, net);
    m.buildIndex();
    const auto&     wps    = WayMatrixContract::wayPoints(m);
    const WayPoint* begPtr = &wps[0];

    const WayPath basePath = WayMatrixContract::baselineWayTo(m, &begPtr, 1, wps[0].position(), wps[5]);
    const auto    baseSeq  = extractWayPathSeq(basePath);
    CHECK(baseSeq.size() == 3); // [A, X, E] (BFS early-stopped on hop 2 before reaching B!)

    const WayPath        optPath = m.wayTo(&begPtr, 1, wps[0].position(), wps[5]);
    const RefWayToResult ref     = referenceWayToOracle(m, &begPtr, 1, wps[0].position(), wps[5]);
    CHECK(ref.found && ref.pathEdgeCost == 100);
    verifyWayPathOptimal(world, m, &begPtr, 1, wps[0].position(), wps[5], ref, optPath, "wayto_weighted_beats_bfs");
    const auto optSeq = extractWayPathSeq(optPath);
    CHECK(optSeq.size() == 5);
    if(optSeq.size() == 5) {
      CHECK(optSeq[0] == &wps[0] && optSeq[1] == &wps[2] && optSeq[2] == &wps[3] &&
            optSeq[3] == &wps[4] && optSeq[4] == &wps[5]);
      }
  }

  // 8b. Fractional-length collinear edges proving wayHeuristicScale preserves A* admissibility.
  //     Naive Euclidean A* (scale=1.0) would pop Shortcut (g=533) before P49 (f=10+533.29=543.29),
  //     missing the true shortest path of length 504 (10 + 48*10 + 14) caused by int32 floor truncation.
  {
    asset::WayNet net;
    constexpr size_t kChainN = 50;
    auto start = makeAssetWp("START", 0.f, 0.f, 0.f);
    net.points.push_back(start);
    for(size_t i = 1; i < kChainN; ++i)
      net.points.push_back(makeAssetWp(shortWpName(i, "FR_"), 10.f + float(i - 1) * 10.9f, 0.f, 10.f));
    auto end      = makeAssetWp("END",      10.f + float(kChainN - 2) * 10.9f, 0.f, 0.f);
    auto shortcut = makeAssetWp("SHORTCUT", 20.f, 0.f, 0.f);
    net.points.push_back(end);
    net.points.push_back(shortcut);

    for(size_t i = 0; i + 1 < kChainN; ++i)
      net.edges.emplace_back(net.points[i], net.points[i + 1]);
    net.edges.emplace_back(net.points[kChainN - 1], end);
    net.edges.emplace_back(end, shortcut);
    net.edges.emplace_back(shortcut, start);

    WayMatrix m(world, net);
    m.buildIndex();
    CHECK(WayMatrixContract::wayHeuristicScale(m) > 0.0);
    CHECK(WayMatrixContract::wayHeuristicScale(m) < 0.92);

    const auto&     wps    = WayMatrixContract::wayPoints(m);
    const WayPoint* begPtr = &wps[0];
    const WayPoint& endWp  = wps[kChainN];

    const WayPath        optPath = m.wayTo(&begPtr, 1, wps[0].position(), endWp);
    const RefWayToResult ref     = referenceWayToOracle(m, &begPtr, 1, wps[0].position(), endWp);
    CHECK(ref.found && ref.pathEdgeCost == 504);
    verifyWayPathOptimal(world, m, &begPtr, 1, wps[0].position(), endWp, ref, optPath, "wayto_fractional_admissible");
  }

  // 8c. Validation, component fast-reject, multi-begin edge cases, ties & 0-alloc invariants.
  {
    asset::WayNet net;
    auto a0 = makeAssetWp("A0",   0.f, 0.f,   0.f);
    auto a1 = makeAssetWp("A1", 200.f, 0.f,   0.f);
    auto a2 = makeAssetWp("A2", 400.f, 0.f,   0.f);
    auto b0 = makeAssetWp("B0", 800.f, 0.f,   0.f);
    auto b1 = makeAssetWp("B1", 800.f, 0.f, 200.f);
    net.points = {a0, a1, a2, b0, b1};
    net.edges.emplace_back(a0, a1);
    net.edges.emplace_back(a1, a2);
    net.edges.emplace_back(b0, b1);

    WayMatrix m(world, net);
    m.buildIndex();
    const auto& wps = WayMatrixContract::wayPoints(m);
    WayPoint    foreignWp({10.f, 0.f, 10.f}, "FOREIGN_WP");
    WayPoint    foreignConnA({0.f, 0.f, 0.f}, "FC_A");
    WayPoint    foreignConnB({100.f, 0.f, 0.f}, "FC_B");
    foreignConnA.connect(foreignConnB);

    // begin == nullptr with valid end & beginSz > 0 -> empty, 0 allocs.
    {
      uint64_t allocCnt = 0, allocByt = 0;
      WayPath  p;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        p = m.wayTo(nullptr, 2, {0.f, 0.f, 0.f}, wps[0]);
      }
      CHECK(p.first() == nullptr && allocCnt == 0 && allocByt == 0);
    }

    // begin[0] == nullptr / foreign / disconnected component -> 0 allocs, 0 expansions.
    for(const WayPoint* badBeg : std::array<const WayPoint*, 3>{nullptr, &foreignWp, &wps[3]}) {
      WayMatrixContract::QueryProbes probes{};
      uint64_t                       allocCnt = 0, allocByt = 0;
      WayPath                        p;
      {
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        ScopedAllocCounter                   ac(allocCnt, allocByt);
        p = m.wayTo(&badBeg, 1, {0.f, 0.f, 0.f}, wps[0]);
      }
      CHECK(p.first() == nullptr);
      CHECK(allocCnt == 0 && allocByt == 0);
      CHECK(probes.wayToExpanded == 0);
      }

    // begin[0] == &end -> 1-element WayPath, 0 expansions.
    {
      WayMatrixContract::QueryProbes probes{};
      const WayPoint*                selfPtr = &wps[2];
      WayPath                        p;
      {
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        p = m.wayTo(&selfPtr, 1, wps[2].position(), wps[2]);
      }
      CHECK(p.first() == &wps[2] && p.last() == &wps[2]);
      CHECK(probes.wayToExpanded == 0);
    }

    // beginSz > 1: mixed nullptr, foreign, unreachable component, duplicate, and reachable.
    {
      const WayPoint* mixed[] = {nullptr, &foreignWp, &wps[3], &wps[0], &wps[2], &wps[0]};
      const Tempest::Vec3 exactBeg(190.f, 0.f, 0.f);
      // Warm once so beginScratch / pathHeap capacity is established.
      (void)m.wayTo(mixed, 6, exactBeg, wps[2]);

      uint64_t allocCnt = 0, allocByt = 0;
      WayPath  p;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        p = m.wayTo(mixed, 6, exactBeg, wps[2]);
      }
      const RefWayToResult ref = referenceWayToOracle(m, mixed, 6, exactBeg, wps[2]);
      verifyWayPathOptimal(world, m, mixed, 6, exactBeg, wps[2], ref, p, "wayto_multi_mixed");
      CHECK(allocCnt <= 1 && allocByt == WayMatrixContract::pathDat(p).size() * sizeof(const WayPoint*));
    }

    // beginSz > 1: exact iLen tie preserves smallest orderIdx.
    {
      // exactBeg = (200, 0, 0) is distance 200 from a0 and 200 from a2; end = a1 (200 from both).
      // Both have iLen = 200 + 200 = 400. Order {a2, a0} must pick a2; order {a0, a2} must pick a0.
      const WayPoint* ordA[] = {&wps[2], &wps[0]};
      const WayPoint* ordB[] = {&wps[0], &wps[2]};
      const Tempest::Vec3 midPos(200.f, 0.f, 0.f);
      const WayPath       pA = m.wayTo(ordA, 2, midPos, wps[1]);
      const WayPath       pB = m.wayTo(ordB, 2, midPos, wps[1]);
      CHECK(pA.first() == &wps[2]);
      CHECK(pB.first() == &wps[0]);
      verifyWayPathOptimal(world, m, ordA, 2, midPos, wps[1],
                           referenceWayToOracle(m, ordA, 2, midPos, wps[1]), pA, "wayto_multi_tie_a");
      verifyWayPathOptimal(world, m, ordB, 2, midPos, wps[1],
                           referenceWayToOracle(m, ordB, 2, midPos, wps[1]), pB, "wayto_multi_tie_b");
    }

    // beginSz > 1: all unreachable / foreign / nullptr -> empty, 0 allocs, 0 expansions.
    {
      const WayPoint* allBad[] = {nullptr, &foreignWp, &wps[3], &wps[4]};
      WayMatrixContract::QueryProbes probes{};
      uint64_t                       allocCnt = 0, allocByt = 0;
      WayPath                        p;
      {
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        ScopedAllocCounter                   ac(allocCnt, allocByt);
        p = m.wayTo(allBad, 4, {0.f, 0.f, 0.f}, wps[0]);
      }
      CHECK(p.first() == nullptr && allocCnt == 0 && allocByt == 0 && probes.wayToExpanded == 0);
    }

    // connected non-wayPoint end -> empty, 0 allocs.
    {
      const WayPoint* b        = &wps[0];
      uint64_t        allocCnt = 0, allocByt = 0;
      WayPath         p;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        p = m.wayTo(&b, 1, {0.f, 0.f, 0.f}, foreignConnA);
      }
      CHECK(p.first() == nullptr && allocCnt == 0 && allocByt == 0);
    }
  }

  // 8d. Synthetic 1k / 5k / 10k grids & clustered weighted graphs:
  //     shortest-path optimality vs reference Dijkstra, <= 1 alloc (0 scratch allocs),
  //     and strict A* expansion reduction vs unguided Dijkstra.
  for(const size_t n : {size_t(1000), size_t(5000), size_t(10000)}) {
    const size_t  side = (n == 1000) ? 25u : ((n == 5000) ? 50u : 100u);
    const size_t  cols = n / side;
    asset::WayNet net  = makeGridWayNet(side, cols, 200.f);
    // Add an isolated disconnected 2-node component at the end.
    auto isoA = makeAssetWp("ISO_A", -9000.f, 0.f, -9000.f);
    auto isoB = makeAssetWp("ISO_B", -8800.f, 0.f, -9000.f);
    net.points.push_back(isoA);
    net.points.push_back(isoB);
    net.edges.emplace_back(isoA, isoB);

    // Add local cluster shortcuts inside quadrants (preserving strong spatial geometry).
    std::mt19937 rng(uint32_t(0x27040000u + n));
    for(size_t k = 0; k < n / 20u; ++k) {
      const size_t r  = size_t(rng()) % (side > 2 ? side - 2 : 1);
      const size_t c  = size_t(rng()) % (cols > 2 ? cols - 2 : 1);
      const size_t u  = r * cols + c;
      const size_t v  = (r + 1) * cols + (c + 1);
      net.edges.emplace_back(net.points[u], net.points[v]);
      }

    WayMatrix m(world, net);
    m.buildIndex();
    const auto& wps = WayMatrixContract::wayPoints(m);

    const WayPoint* begSingle = &wps[0];
    const WayPoint& endCorner = wps[side * cols - 1];
    // Warm scratch once.
    (void)m.wayTo(&begSingle, 1, wps[0].position(), endCorner);

    // Single-begin A* check.
    {
      WayMatrixContract::QueryProbes probes{};
      uint64_t                       allocCnt = 0, allocByt = 0;
      WayPath                        optPath;
      {
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        ScopedAllocCounter                   ac(allocCnt, allocByt);
        optPath = m.wayTo(&begSingle, 1, wps[0].position(), endCorner);
      }
      const RefWayToResult ref = referenceWayToOracle(m, &begSingle, 1, wps[0].position(), endCorner);
      verifyWayPathOptimal(world, m, &begSingle, 1, wps[0].position(), endCorner, ref, optPath, "wayto_scale_single");
      CHECK(allocCnt <= 1);
      CHECK(allocByt == WayMatrixContract::pathDat(optPath).size() * sizeof(const WayPoint*));
      CHECK(probes.wayToExpanded > 0 && probes.wayToExpanded < ref.unguidedExpansions);
    }

    // Multi-begin Dijkstra check (mixed reachable + unreachable isoA).
    {
      const WayPoint* multiBeg[] = {&wps[n], &wps[1], &wps[cols], &wps[(side / 2) * cols + (cols / 2)]};
      const Tempest::Vec3 exactBeg(200.f, 0.f, 200.f);
      // Warm beginScratch.
      (void)m.wayTo(multiBeg, 4, exactBeg, endCorner);

      uint64_t allocCnt = 0, allocByt = 0;
      WayPath  optPath;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        optPath = m.wayTo(multiBeg, 4, exactBeg, endCorner);
      }
      const RefWayToResult ref = referenceWayToOracle(m, multiBeg, 4, exactBeg, endCorner);
      verifyWayPathOptimal(world, m, multiBeg, 4, exactBeg, endCorner, ref, optPath, "wayto_scale_multi");
      CHECK(allocCnt <= 1);
      CHECK(allocByt == WayMatrixContract::pathDat(optPath).size() * sizeof(const WayPoint*));
    }

    // Disconnected component fast-reject check (0 allocs, 0 expansions).
    {
      const WayPoint*                isoBeg = &wps[n];
      WayMatrixContract::QueryProbes probes{};
      uint64_t                       allocCnt = 0, allocByt = 0;
      WayPath                        unreach;
      {
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        ScopedAllocCounter                   ac(allocCnt, allocByt);
        unreach = m.wayTo(&isoBeg, 1, isoBeg->position(), endCorner);
      }
      CHECK(unreach.first() == nullptr && allocCnt == 0 && allocByt == 0 && probes.wayToExpanded == 0);
    }
    }
  }

// 9. #2704 findFreePoint 3D Index Parity, Boundary & Z-Stacked Scaling Suite.
void testFindFreePointParity(World& world) {
  const std::function<bool(const WayPoint&)> acceptAll = [](const WayPoint&) { return true; };
  const std::function<bool(const WayPoint&)> unlocked  = [](const WayPoint& w) { return !w.isLocked(); };

  auto checkFpParity = [&](const WayMatrix& m,
                           const Tempest::Vec3& at,
                           std::string_view name,
                           const std::function<bool(const WayPoint&)>& filter,
                           const char* label,
                           bool expectZeroAlloc) {
    const WayPoint* expected = WayMatrixContract::baselineFindFreePoint(m, at, name, filter);
    uint64_t        allocCnt = 0, allocByt = 0;
    const WayPoint* actual   = nullptr;
    if(expectZeroAlloc) {
      ScopedAllocCounter ac(allocCnt, allocByt);
      actual = m.findFreePoint(at, name, filter);
      } else {
      actual = m.findFreePoint(at, name, filter);
      }
    if(actual != expected) {
      std::fprintf(stderr, "findFreePoint mismatch in %s at (%.2f, %.2f, %.2f) name=%.*s: actual=%p expected=%p\n",
                   label, double(at.x), double(at.y), double(at.z),
                   int(name.size()), name.data(),
                   static_cast<const void*>(actual), static_cast<const void*>(expected));
      CHECK(false);
      }
    if(expectZeroAlloc)
      CHECK(allocCnt == 0 && allocByt == 0);
    };

  // 9a. Empty, "" name, substring, 800.f strict < boundary, FpLock, ties/coincident, non-finite queries,
  //     and post-buildIndex() addFreePoint() invalidation.
  {
    asset::WayNet emptyNet;
    WayMatrix     emptyM(world, emptyNet);
    emptyM.buildIndex();
    checkFpParity(emptyM, {0.f, 0.f, 0.f}, "FP_ANY", acceptAll, "fp_empty_cold", false);
    checkFpParity(emptyM, {0.f, 0.f, 0.f}, "FP_ANY", acceptAll, "fp_empty_warm", true);

    WayMatrix m(world, emptyNet);
    m.addFreePoint({800.f, 0.f, 0.f},  {0.f, 0.f, 1.f}, "FP_GUARD");     // idx 0: dist == 800.f (excluded!)
    m.addFreePoint({799.9f, 0.f, 0.f}, {0.f, 0.f, 1.f}, "FP_GUARD");     // idx 1: dist < 800.f (included)
    m.addFreePoint({600.f, 529.f, 0.f},{0.f, 0.f, 1.f}, "FP_GUARD");     // idx 2: 639841 < 640000
    m.addFreePoint({600.f, 530.f, 0.f},{0.f, 0.f, 1.f}, "FP_GUARD");     // idx 3: 640900 > 640000 (excluded)
    m.addFreePoint({0.f, 400.f, 0.f},  {0.f, 0.f, 1.f}, "FP_GUARD_TIE0");// idx 4: dist == 400 (lowest idx tie winner)
    m.addFreePoint({0.f, -400.f, 0.f}, {0.f, 0.f, 1.f}, "FP_GUARD_TIE1");// idx 5: dist == 400
    m.addFreePoint({100.f, 0.f, 0.f},  {0.f, 0.f, 1.f}, "NORTH_FP_GUARD_SUB"); // idx 6: substring match
    m.addFreePoint({100.f, 0.f, 0.f},  {0.f, 0.f, 1.f}, "FP_COINCIDENT_A");    // idx 7: coincident lowest idx
    m.addFreePoint({100.f, 0.f, 0.f},  {0.f, 0.f, 1.f}, "FP_COINCIDENT_B");    // idx 8: coincident second
    m.buildIndex();

    const auto& fps = WayMatrixContract::freePoints(m);

    // "" name returns nullptr; warm call is 0 allocs.
    checkFpParity(m, {100.f, 0.f, 0.f}, "", acceptAll, "fp_empty_name_cold", false);
    checkFpParity(m, {100.f, 0.f, 0.f}, "", acceptAll, "fp_empty_name_warm", true);

    // Warm up "FP_GUARD" index, then verify 0-alloc warm queries.
    checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", acceptAll, "fp_guard_cold", false);
    checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", acceptAll, "fp_guard_warm_hit", true);
    CHECK(m.findFreePoint({0.f, 0.f, 0.f}, "FP_GUARD", acceptAll) == &fps[6]); // substring NORTH_FP_GUARD_SUB at dist 100

    // Lock idx 6, idx 4 -> idx 5 (dist 400) wins.
    {
      FpLock l6(&fps[6]), l4(&fps[4]);
      checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", unlocked, "fp_lock_tie_skip", true);
      CHECK(m.findFreePoint({0.f, 0.f, 0.f}, "FP_GUARD", unlocked) == &fps[5]);
    }
    // Lock idx 6, 4, 5 -> idx 1 (799.9f) wins over idx 0 (800.f) and idx 2 (diag ~799.9).
    {
      FpLock l6(&fps[6]), l4(&fps[4]), l5(&fps[5]), l2(&fps[2]);
      checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", unlocked, "fp_799_9_accepted", true);
      CHECK(m.findFreePoint({0.f, 0.f, 0.f}, "FP_GUARD", unlocked) == &fps[1]);
    }
    // Lock idx 6, 4, 5, 1 -> idx 2 (diag 600, 529 -> 639841 < 640000) wins.
    {
      FpLock l6(&fps[6]), l4(&fps[4]), l5(&fps[5]), l1(&fps[1]);
      checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", unlocked, "fp_diag_in_accepted", true);
      CHECK(m.findFreePoint({0.f, 0.f, 0.f}, "FP_GUARD", unlocked) == &fps[2]);
    }
    // Lock idx 6, 4, 5, 1, 2 -> idx 0 (800.0f) and idx 3 (diag out) are excluded -> nullptr!
    {
      FpLock l6(&fps[6]), l4(&fps[4]), l5(&fps[5]), l1(&fps[1]), l2(&fps[2]);
      checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", unlocked, "fp_800_excluded", true);
      CHECK(m.findFreePoint({0.f, 0.f, 0.f}, "FP_GUARD", unlocked) == nullptr);
    }

    // Coincident points: lowest fpIdx wins.
    checkFpParity(m, {100.f, 0.f, 0.f}, "FP_COINCIDENT", acceptAll, "fp_coincident_cold", false);
    checkFpParity(m, {100.f, 0.f, 0.f}, "FP_COINCIDENT", acceptAll, "fp_coincident_warm", true);
    CHECK(m.findFreePoint({100.f, 0.f, 0.f}, "FP_COINCIDENT", acceptAll) == &fps[7]);

    // Non-finite query coordinates (0 allocs, 0 filter invocations).
    const float qNaN = std::numeric_limits<float>::quiet_NaN();
    const float pInf = std::numeric_limits<float>::infinity();
    const float nInf = -std::numeric_limits<float>::infinity();
    for(const Tempest::Vec3 nfq : {Tempest::Vec3{qNaN, 0.f, 0.f},
                                  Tempest::Vec3{0.f, qNaN, 0.f},
                                  Tempest::Vec3{0.f, 0.f, qNaN},
                                  Tempest::Vec3{pInf, 0.f, 0.f},
                                  Tempest::Vec3{0.f, nInf, 0.f}}) {
      size_t filterCalls = 0;
      const std::function<bool(const WayPoint&)> countFilter = [&](const WayPoint&) {
        ++filterCalls;
        return true;
        };
      uint64_t        allocCnt = 0, allocByt = 0;
      const WayPoint* res      = nullptr;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        res = m.findFreePoint(nfq, "FP_GUARD", countFilter);
      }
      CHECK(res == nullptr && allocCnt == 0 && allocByt == 0 && filterCalls == 0);
      }

    // Post-buildIndex() addFreePoint() invalidates fpIndex safely (no dangling pointers).
    CHECK(!WayMatrixContract::fpIndex(m).empty());
    m.addFreePoint({0.f, 0.f, 50.f}, {0.f, 0.f, 1.f}, "FP_GUARD_NEW");
    CHECK(WayMatrixContract::fpIndex(m).empty());
    CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));
    checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", acceptAll, "fp_after_add_cold", false);
    checkFpParity(m, {0.f, 0.f, 0.f}, "FP_GUARD", acceptAll, "fp_after_add_warm", true);
    CHECK(m.probeCpuBytes() == WayMatrixContract::manualProbeCpuBytes(m));

    // Non-finite freepoint in freePoints triggers linear fallback without NaN sort UB.
    m.addFreePoint({qNaN, 0.f, 0.f}, {0.f, 0.f, 1.f}, "FP_NONFINITE");
    m.addFreePoint({10.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, "FP_NONFINITE");
    checkFpParity(m, {10.f, 0.f, 0.f}, "FP_NONFINITE", acceptAll, "fp_nonfinite_entry_cold", false);
    checkFpParity(m, {10.f, 0.f, 0.f}, "FP_NONFINITE", acceptAll, "fp_nonfinite_entry_warm", true);
  }

  // 9b. Dense Z-stacked freepoints (1,200 freepoints sharing X in [-100, 100], stacked in Y & Z):
  //     exact pointer parity, 0 warm allocations (hit & miss), and dramatic fpCandidates reduction vs 1D X-slab.
  {
    asset::WayNet emptyNet;
    WayMatrix     m(world, emptyNet);
    for(size_t i = 0; i < 1200; ++i) {
      const float x = float(int(i % 21u) - 10) * 10.f; // all in [-100, 100]
      const float y = float(int(i / 40u) - 15) * 1000.f;
      const float z = float(int(i) - 600) * 900.f;
      m.addFreePoint({x, y, z}, {0.f, 0.f, 1.f}, "FP_STACK");
      }
    // Add 3 local targets near (0, 0, 0) and (50, 10000, 50000).
    m.addFreePoint({40.f, 20.f, -30.f}, {0.f, 0.f, 1.f}, "FP_STACK");
    m.addFreePoint({50.f, 10050.f, 50020.f}, {0.f, 0.f, 1.f}, "FP_STACK");
    m.buildIndex();

    // Cold build.
    checkFpParity(m, {0.f, 0.f, 0.f}, "FP_STACK", acceptAll, "fp_zstack_cold", false);

    // Warm hit & miss with ScopedQueryProbes and ScopedAllocCounter.
    const Tempest::Vec3 queries[] = {
      {0.f, 0.f, 0.f},               // hit
      {50.f, 10000.f, 50000.f},      // hit
      {0.f, 250000.f, 250000.f},     // miss (still inside X-slab [-800, 800]!)
      };
    for(const auto& q : queries) {
      // Count 1D X-slab candidates for comparison.
      size_t xSlabCount = 0;
      for(const auto& fp : WayMatrixContract::freePoints(m)) {
        if(fp.pos.x >= q.x - WayMatrix::distanceThreshold && fp.pos.x <= q.x + WayMatrix::distanceThreshold)
          ++xSlabCount;
        }
      CHECK(xSlabCount >= 1200u);

      WayMatrixContract::QueryProbes probes{};
      const WayPoint*                actual   = nullptr;
      uint64_t                       allocCnt = 0, allocByt = 0;
      {
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        ScopedAllocCounter                   ac(allocCnt, allocByt);
        actual = m.findFreePoint(q, "FP_STACK", acceptAll);
      }
      const WayPoint* expected = WayMatrixContract::baselineFindFreePoint(m, q, "FP_STACK", acceptAll);
      CHECK(actual == expected);
      CHECK(allocCnt == 0 && allocByt == 0);
      CHECK(probes.fpCandidates <= 64u);
      CHECK(probes.fpCandidates * 15u < xSlabCount);
      }
  }

  // 9c. 1k / 5k / 10k clustered freepoints: exact pointer parity & 0 warm allocations.
  for(const size_t n : {size_t(1000), size_t(5000), size_t(10000)}) {
    asset::WayNet emptyNet;
    WayMatrix     m(world, emptyNet);
    std::mt19937  rng(uint32_t(0xF93D0000u + n));
    std::uniform_real_distribution<float> jitter(-600.f, 600.f);
    const float centers[4][3] = {
      {-2000.f,    0.f, -2000.f},
      { 2000.f,  500.f, -2000.f},
      {-2000.f, -500.f,  2000.f},
      { 2000.f, 1500.f,  2000.f},
      };
    for(size_t i = 0; i < n; ++i) {
      const size_t c = i % 4u;
      m.addFreePoint({centers[c][0] + jitter(rng), centers[c][1] + jitter(rng), centers[c][2] + jitter(rng)},
                     {0.f, 0.f, 1.f}, (i % 2u == 0u) ? "FP_CLUST_A" : "FP_CLUST_B");
      }
    m.buildIndex();

    const std::function<bool(const WayPoint&)> selective = [](const WayPoint& w) {
      return w.pos.y >= 0.f;
      };
    // Warm "FP_CLUST_A".
    checkFpParity(m, {centers[1][0], centers[1][1], centers[1][2]}, "FP_CLUST_A", acceptAll, "fp_cluster_cold", false);
    for(size_t c = 0; c < 4u; ++c) {
      const Tempest::Vec3 q{centers[c][0] + 120.f, centers[c][1] - 80.f, centers[c][2] + 50.f};
      checkFpParity(m, q, "FP_CLUST_A", acceptAll, "fp_cluster_warm_all", true);
      checkFpParity(m, q, "FP_CLUST_A", selective, "fp_cluster_warm_sel", true);
      }
    // Miss query far away.
    checkFpParity(m, {9500.f, 9500.f, 9500.f}, "FP_CLUST_A", acceptAll, "fp_cluster_miss", true);
    }
  }

// 10. #2704 calculateLadderPoints Parity & O(log E) Spatial BVH Checks.
void testCalculateLadderPointsParity(Gothic& gothic) {
  const auto addLadderMob = [](World& w, uint32_t handle, const asset::Aabb& box) {
    const float cx  = 0.5f * (box.min.x + box.max.x);
    const float cy  = box.min.y;
    const float cz  = 0.5f * (box.min.z + box.max.z);
    auto        row = WorldFixture::makeMob(w, handle, "", cx, cy, cz, false, 10.f);
    row->role       = WorldEntities::Role::Ladder;
    w.mechanism(*row)->interaction->type = WorldEntities::Interaction::Ladder;
    row->bounds                          = box;
    w.addPlacement(row, true);
    };

  const auto verifyLadderParity = [&](WayMatrix& m, size_t ladderCount, bool checkComplexity, const char* label) {
    auto& wps = WayMatrixContract::wayPoints(m);
    for(auto& wp : wps)
      wp.ladder = nullptr;

    WayMatrixContract::QueryProbes probes{};
    {
      WayMatrixContract::ScopedQueryProbes qp(m, probes);
      WayMatrixContract::calculateLadderPoints(m);
    }

    std::vector<Interactive*> optLadders(wps.size(), nullptr);
    for(size_t i = 0; i < wps.size(); ++i)
      optLadders[i] = wps[i].ladder;

    for(auto& wp : wps)
      wp.ladder = nullptr;
    WayMatrixContract::baselineCalculateLadderPoints(m);

    for(size_t i = 0; i < wps.size(); ++i) {
      if(wps[i].ladder != optLadders[i]) {
        std::fprintf(stderr, "calculateLadderPoints mismatch in %s at wp[%zu]: opt=%p base=%p\n",
                     label, i, static_cast<const void*>(optLadders[i]), static_cast<const void*>(wps[i].ladder));
        CHECK(false);
        break;
        }
      }

    if(checkComplexity && ladderCount > 0) {
      const size_t bruteForceChecks = ladderCount * WayMatrixContract::edges(m).size();
      CHECK(probes.ladderEdgeChecks > 0);
      CHECK(probes.ladderEdgeChecks * 20u < bruteForceChecks);
      CHECK(probes.ladderEdgeChecks <= ladderCount * 64u);
      }
    };

  // 10a. Unit edge cases on an isolated GameSession (never leaks into shared world):
  //      0 ladders, non-ladder mobs ignored, axis-aligned (dBA == 0), boundary 0/0,
  //      dy < 100.f boundary, multi-edge single-ladder lowest edgeIdx wins,
  //      multi-ladder overlapping waypoint (later mobsiById wins).
  {
    auto  session  = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* isoWorld = session->world();
    CHECK(isoWorld != nullptr);
    if(isoWorld != nullptr) {
      asset::WayNet net;
      // Edge 0: vertical axis-aligned inside ladder A box [90..110, 0..200, 90..110], dy = 0 < 100.
      net.points.push_back(makeAssetWp("L_A0", 100.f,   0.f, 100.f));
      net.points.push_back(makeAssetWp("L_A1", 100.f, 200.f, 100.f));
      // Edge 1: vertical axis-aligned on exact box[1].x boundary (110.f -> 0/0 NaN), dy = 0 < 100.
      net.points.push_back(makeAssetWp("L_B0", 110.f,   0.f, 100.f));
      net.points.push_back(makeAssetWp("L_B1", 110.f, 200.f, 100.f));
      // Edge 2: vertical axis-aligned outside box (125.f).
      net.points.push_back(makeAssetWp("L_OUT0", 125.f,   0.f, 100.f));
      net.points.push_back(makeAssetWp("L_OUT1", 125.f, 200.f, 100.f));
      // Edge 3 & 4: dy < 100.f boundary on box [490..510, 0..200, 490..510] (box midY = 100):
      //   Edge 3: posA.y = 199.9, posB.y = 199.9 -> 0.5*|200 - 399.8| = 99.9 < 100 -> MATCH!
      //   Edge 4: posA.y = 200.0, posB.y = 200.0 -> 0.5*|200 - 400.0| = 100.0 (not < 100) -> NO MATCH!
      net.points.push_back(makeAssetWp("DY_OUT0", 495.f, 200.0f, 500.f));
      net.points.push_back(makeAssetWp("DY_OUT1", 505.f, 200.0f, 500.f));
      net.points.push_back(makeAssetWp("DY_IN0",  495.f, 199.9f, 500.f));
      net.points.push_back(makeAssetWp("DY_IN1",  505.f, 199.9f, 500.f));
      // Edge 5 & 6: overlapping waypoint at idx 10 (shared by edge 5 (10,11) and edge 6 (10,12)).
      net.points.push_back(makeAssetWp("OV_SHARED", 900.f,  50.f, 900.f)); // idx 10
      net.points.push_back(makeAssetWp("OV_L1",     900.f, 150.f, 900.f)); // idx 11
      net.points.push_back(makeAssetWp("OV_L2",     920.f, 150.f, 900.f)); // idx 12

      // Pad with 200 filler edges (> 64 threshold so BVH path is exercised!).
      for(size_t i = 0; i < 190; ++i) {
        auto u = makeAssetWp(shortWpName(i * 2u, "PAD_"),     2000.f + float(i) * 50.f, 0.f, 2000.f);
        auto v = makeAssetWp(shortWpName(i * 2u + 1u, "PAD_"), 2000.f + float(i) * 50.f, 100.f, 2000.f);
        net.points.push_back(u);
        net.points.push_back(v);
        }

      net.edges.emplace_back(net.points[0], net.points[1]);   // 0
      net.edges.emplace_back(net.points[2], net.points[3]);   // 1
      net.edges.emplace_back(net.points[4], net.points[5]);   // 2
      net.edges.emplace_back(net.points[6], net.points[7]);   // 3 (dy = 100.0)
      net.edges.emplace_back(net.points[8], net.points[9]);   // 4 (dy = 99.9)
      net.edges.emplace_back(net.points[10], net.points[11]); // 5
      net.edges.emplace_back(net.points[10], net.points[12]); // 6
      for(size_t i = 0; i < 190; ++i)
        net.edges.emplace_back(net.points[13 + i * 2u], net.points[13 + i * 2u + 1u]);
      // Duplicate match for ladder A at high edge index 197 (lowest edgeIdx 0 must win!).
      net.edges.emplace_back(net.points[0], net.points[2]);   // 197 (between (100,0,100) and (110,0,100))

      // 0 ladders -> 0 BVH work, 0 edge checks.
      WayMatrix m( *isoWorld, net);
      m.buildIndex();
      {
        WayMatrixContract::QueryProbes probes{};
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        WayMatrixContract::calculateLadderPoints(m);
        CHECK(probes.ladderTreeVisits == 0 && probes.ladderEdgeChecks == 0);
        for(const auto& wp : WayMatrixContract::wayPoints(m))
          CHECK(wp.ladder == nullptr);
      }

      // Add a non-ladder mob overlapping edge 0 -> still 0 ladder edge checks.
      isoWorld->addPlacement(WorldFixture::makeMob(*isoWorld, 70001u, "", 100.f, 0.f, 100.f, true, 50.f), true);
      {
        WayMatrixContract::QueryProbes probes{};
        WayMatrixContract::ScopedQueryProbes qp(m, probes);
        WayMatrixContract::calculateLadderPoints(m);
        CHECK(probes.ladderTreeVisits == 0 && probes.ladderEdgeChecks == 0);
      }

      // Add ladders exercising all unit edge cases.
      addLadderMob(*isoWorld, 70010u, asset::Aabb{{ 90.f, 0.f,  90.f}, {110.f, 200.f, 110.f}}); // matches edge 0 (not 1 or 197!)
      addLadderMob(*isoWorld, 70011u, asset::Aabb{{109.f, 0.f,  90.f}, {110.f, 200.f, 110.f}}); // matches edge 1 (0/0 boundary!)
      addLadderMob(*isoWorld, 70012u, asset::Aabb{{490.f, 0.f, 490.f}, {510.f, 200.f, 510.f}}); // excludes edge 3 (dy=100), matches edge 4 (dy=99.9)
      addLadderMob(*isoWorld, 70013u, asset::Aabb{{895.f, 0.f, 895.f}, {905.f, 200.f, 905.f}}); // matches edge 5 (10,11)
      addLadderMob(*isoWorld, 70014u, asset::Aabb{{915.f, 0.f, 895.f}, {925.f, 200.f, 905.f}}); // matches edge 6 (10,12) -> overwrites wp[10]!

      verifyLadderParity(m, 5u, false, "ladder_unit_edges");
      const auto& wps = WayMatrixContract::wayPoints(m);
      CHECK(wps[0].ladder != nullptr && wps[1].ladder == wps[0].ladder);
      CHECK(wps[2].ladder != nullptr && wps[3].ladder == wps[2].ladder && wps[2].ladder != wps[0].ladder);
      CHECK(wps[4].ladder == nullptr && wps[5].ladder == nullptr);
      CHECK(wps[6].ladder == nullptr && wps[7].ladder == nullptr);
      CHECK(wps[8].ladder != nullptr && wps[9].ladder == wps[8].ladder);
      CHECK(wps[11].ladder != nullptr && wps[12].ladder != nullptr && wps[11].ladder != wps[12].ladder);
      CHECK(wps[10].ladder == wps[12].ladder); // later mobsiById overwrites shared waypoint
      }
  }

  // 10b. Scale tests: 5k edges x 50 ladders and 10k edges x 100 ladders on an isolated GameSession.
  {
    auto  session  = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* isoWorld = session->world();
    CHECK(isoWorld != nullptr);
    if(isoWorld != nullptr) {
      uint32_t nextHandle = 80000u;
      for(const auto& cfg : {std::pair<size_t, size_t>{5000u, 50u},
                             std::pair<size_t, size_t>{10000u, 100u}}) {
        const size_t numEdges   = cfg.first;
        const size_t numLadders = cfg.second;
        while(nextHandle < 80000u + uint32_t(numLadders)) {
          const size_t idx = size_t(nextHandle - 80000u);
          const float  gx  = float(idx % 10u) * 1000.f;
          const float  gz  = float(idx / 10u) * 1000.f;
          addLadderMob(*isoWorld, nextHandle, asset::Aabb{{gx - 20.f, 0.f, gz - 20.f}, {gx + 20.f, 200.f, gz + 20.f}});
          ++nextHandle;
          }

        asset::WayNet net;
        net.points.reserve(numEdges * 2u);
        net.edges.reserve(numEdges);
        for(size_t e = 0; e < numEdges; ++e) {
          const float bx = float(e % 100u) * 100.f;
          const float bz = float(e / 100u) * 100.f;
          auto        u  = makeAssetWp(shortWpName(e * 2u, "LE_"), bx, 0.f, bz);
          auto        v  = makeAssetWp(shortWpName(e * 2u + 1u, "LE_"), bx, 200.f, bz);
          net.points.push_back(u);
          net.points.push_back(v);
          net.edges.emplace_back(u, v);
          }

        WayMatrix m(*isoWorld, net);
        m.buildIndex();
        verifyLadderParity(m, numLadders, true, numEdges == 5000u ? "ladder_5k_50" : "ladder_10k_100");
        }
      }
  }
  }

// 7. Live World + empty_game + MEADOW.ZEN + GameSession save/load Integration Checks.
void testLiveWorldAndSaveLoad(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  const WayPoint& start = world->startPoint();
  CHECK(start.name == "START");
  CHECK(start.isFreePoint());
  CHECK(start.pos == Tempest::Vec3(250.f, 120.f, 250.f));

  const WayPoint& dead = world->deadPoint();
  CHECK(dead.name == "TOT");
  CHECK(dead.pos == Tempest::Vec3(-1500.f, 120.f, -1500.f));

  const WayPoint* wpNorth = world->findWayPoint("WP_NORTH");
  const WayPoint* wpEast  = world->findWayPoint("WP_EAST");
  const WayPoint* wpSouth = world->findWayPoint("WP_SOUTH");
  const WayPoint* spStart = world->findPoint("START", false);
  CHECK(wpNorth != nullptr && wpEast != nullptr && wpSouth != nullptr);
  CHECK(spStart == &start);

  const WayPoint* nearNorth = world->findWayPoint({10.f, 120.f, 490.f});
  CHECK(nearNorth == wpNorth);

  if(wpNorth != nullptr) {
    // START is at (250, 120, 250), distance from WP_NORTH (0, 120, 500) = sqrt(250^2 + 250^2) ~ 353.55 < 800
    // (closer than WP_EAST at sqrt(500^2 + 500^2) ~ 707.1). WP_NORTH itself is at distance 0.
    const WayPoint* nextFromNorth = world->findNextPoint(*wpNorth);
    CHECK(nextFromNorth == wpNorth);
    {
      FpLock lockNorth(*wpNorth);
      const WayPoint* nextUnlocked = world->findNextPoint(*wpNorth);
      CHECK(nextUnlocked != nullptr && nextUnlocked->name == "START");
    }

    WayPath selfWay = world->wayTo(*wpNorth, *wpNorth);
    CHECK(selfWay.first() == wpNorth && selfWay.last() == wpNorth);
    WayPath startWay = world->wayTo(*wpNorth, start);
    CHECK(startWay.first() == &start);
    }

  size_t visitedPoints = 0;
  world->forEachWayPoint([&](const WayPoint&) { ++visitedPoints; });
  CHECK(visitedPoints >= 5);

  // GameSession save/load round-trip.
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "WayMatrix Live RoundTrip", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  Tempest::MemReader reader(saveBytes);
  Serialize          fin(reader);
  auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
  auto*              rWorld   = reloaded->world();
  CHECK(rWorld != nullptr);
  if(rWorld != nullptr) {
    CHECK(rWorld->startPoint().name == "START");
    CHECK(rWorld->startPoint().isFreePoint());
    CHECK(rWorld->deadPoint().name == "TOT");
    CHECK(rWorld->findWayPoint({10.f, 120.f, 490.f}) == rWorld->findWayPoint("WP_NORTH"));
    const WayPoint* rNorth = rWorld->findWayPoint("WP_NORTH");
    CHECK(rNorth != nullptr);
    if(rNorth != nullptr) {
      FpLock lockNorth(*rNorth);
      const WayPoint* rNext = rWorld->findNextPoint(*rNorth);
      CHECK(rNext != nullptr && rNext->name == "START");
      WayPath rStartWay = rWorld->wayTo(*rNorth, rWorld->startPoint());
      CHECK(rStartWay.first() == &rWorld->startPoint());
      }
    }
  }

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  };

TimingStats summarizeTimingsUs(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

template<class BeforeFn, class AfterFn>
void runPairedBench(const char* opName,
                    size_t n,
                    size_t warmup,
                    size_t rounds,
                    BeforeFn&& beforeFn,
                    AfterFn&& afterFn,
                    uint64_t beforeAllocCnt,
                    uint64_t beforeAllocByt,
                    uint64_t afterAllocCnt,
                    uint64_t afterAllocByt) {
  for(size_t w = 0; w < warmup; ++w) {
    (void)beforeFn();
    (void)afterFn();
    }

  std::vector<double> beforeUs, afterUs;
  beforeUs.reserve(rounds);
  afterUs.reserve(rounds);
  for(size_t r = 0; r < rounds; ++r) {
    if((r & 1u) == 0u) {
      beforeUs.push_back(beforeFn());
      afterUs.push_back(afterFn());
      } else {
      afterUs.push_back(afterFn());
      beforeUs.push_back(beforeFn());
      }
    }

  const TimingStats beforeT = summarizeTimingsUs(beforeUs);
  const TimingStats afterT  = summarizeTimingsUs(afterUs);
  const double      speedup = (afterT.medianUs > 0.0) ? (beforeT.medianUs / afterT.medianUs) : 0.0;

  std::printf("BENCH %s N=%zu rounds=%zu "
              "before_median_us=%.3f before_p95_us=%.3f "
              "after_median_us=%.3f after_p95_us=%.3f "
              "speedup=%.2fx "
              "before_alloc_count=%llu before_alloc_bytes=%llu "
              "after_alloc_count=%llu after_alloc_bytes=%llu\n",
              opName, n, rounds,
              beforeT.medianUs, beforeT.p95Us,
              afterT.medianUs, afterT.p95Us,
              speedup,
              static_cast<unsigned long long>(beforeAllocCnt),
              static_cast<unsigned long long>(beforeAllocByt),
              static_cast<unsigned long long>(afterAllocCnt),
              static_cast<unsigned long long>(afterAllocByt));
  std::fflush(stdout);
  }

// 8. Paired Before/After CI Microbenchmarks on 1k, 5k, and 10k synthetic graphs.
void runPairedBenchmarks(World& world, Gothic& gothic) {
  auto  ladderSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* ladderWorld   = ladderSession->world();
  uint32_t nextLadderHandle = 90000u;

  for(const size_t n : {size_t(1000), size_t(5000), size_t(10000)}) {
    const size_t warmup = (n <= 1000) ? 3u : 2u;
    const size_t rounds = (n <= 1000) ? 15u : ((n <= 5000) ? 9u : 7u);

    // Build grid-like connected graph + extra random edges so ctor, queries, and wayTo all run on realistic N.
    const size_t  side   = (n == 1000) ? 25u : ((n == 5000) ? 50u : 100u);
    const size_t  cols   = n / side;
    asset::WayNet gridNet = makeGridWayNet(side, cols, 220.f);
    asset::WayNet net     = gridNet;
    std::mt19937  rng(uint32_t(0xBEEF0000u + n));
    if(net.points.size() > 1) {
      std::uniform_int_distribution<size_t> pick(0, net.points.size() - 1);
      for(size_t i = 0; i < n / 2; ++i)
        net.edges.emplace_back(net.points[pick(rng)], net.points[pick(rng)]);
      }

    // 1) Constructor (O(V*E) baseline vs O((V+E) log V) optimized).
    {
      const size_t ctorWarmup = 1u;
      const size_t ctorRounds = (n <= 1000) ? 9u : ((n <= 5000) ? 5u : 3u);
      uint64_t     bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        auto               res = WayMatrixContract::baselineConstruct(net);
        benchSink              = res.edges.size();
      }
      {
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        WayMatrix          opt(world, net);
        benchSink          = WayMatrixContract::edges(opt).size();
      }
      runPairedBench(
        "ctor_edges", n, ctorWarmup, ctorRounds,
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          auto res = WayMatrixContract::baselineConstruct(net);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = res.edges.size();
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayMatrix opt(world, net);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = WayMatrixContract::edges(opt).size();
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    WayMatrix matrix(world, net);
    matrix.buildIndex();

    // Prepare batch query points.
    std::vector<Tempest::Vec3> queryPts;
    queryPts.reserve(64);
    std::uniform_real_distribution<float> qx(0.f, float(cols) * 220.f);
    std::uniform_real_distribution<float> qz(0.f, float(side) * 220.f);
    for(size_t i = 0; i < 64; ++i)
      queryPts.push_back({qx(rng), 0.f, qz(rng)});

    // Pre-construct filters outside ScopedAllocCounter.
    const std::function<bool(const WayPoint&)> acceptAll = [](const WayPoint&) { return true; };
    const std::function<bool(const WayPoint&)> selective = [](const WayPoint& w) {
      return !w.name.empty() && (w.name.back() == '0' || w.name.back() == '5');
      };

    // 2) findWayPoint batch (64 queries), unfiltered.
    {
      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        for(const auto& q : queryPts)
          acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindWayPoint(matrix, q, acceptAll));
        benchSink = acc;
      }
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        for(const auto& q : queryPts)
          acc += reinterpret_cast<uintptr_t>(matrix.findWayPoint(q, acceptAll));
        benchSink = acc;
      }
      CHECK(aAllocCnt == 0 && aAllocByt == 0);
      runPairedBench(
        "findWayPoint_unfiltered_64", n, warmup, rounds,
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts)
            acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindWayPoint(matrix, q, acceptAll));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts)
            acc += reinterpret_cast<uintptr_t>(matrix.findWayPoint(q, acceptAll));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 3) findWayPoint batch (64 queries), selective filter.
    {
      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        for(const auto& q : queryPts)
          acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindWayPoint(matrix, q, selective));
        benchSink = acc;
      }
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        for(const auto& q : queryPts)
          acc += reinterpret_cast<uintptr_t>(matrix.findWayPoint(q, selective));
        benchSink = acc;
      }
      CHECK(aAllocCnt == 0 && aAllocByt == 0);
      runPairedBench(
        "findWayPoint_filtered_64", n, warmup, rounds,
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts)
            acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindWayPoint(matrix, q, selective));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts)
            acc += reinterpret_cast<uintptr_t>(matrix.findWayPoint(q, selective));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 4) findNextPoint batch (64 queries).
    {
      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        for(const auto& q : queryPts)
          acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindNextPoint(matrix, q));
        benchSink = acc;
      }
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        for(const auto& q : queryPts)
          acc += reinterpret_cast<uintptr_t>(matrix.findNextPoint(q));
        benchSink = acc;
      }
      CHECK(aAllocCnt == 0 && aAllocByt == 0);
      runPairedBench(
        "findNextPoint_64", n, warmup, rounds,
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts)
            acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindNextPoint(matrix, q));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts)
            acc += reinterpret_cast<uintptr_t>(matrix.findNextPoint(q));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 5) deadPoint batch (64 queries).
    {
      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        for(size_t i = 0; i < 64; ++i)
          acc += reinterpret_cast<uintptr_t>(&WayMatrixContract::baselineDeadPoint(matrix));
        benchSink = acc;
      }
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        for(size_t i = 0; i < 64; ++i)
          acc += reinterpret_cast<uintptr_t>(&matrix.deadPoint());
        benchSink = acc;
      }
      CHECK(aAllocCnt == 0 && aAllocByt == 0);
      runPairedBench(
        "deadPoint_64", n, warmup, rounds,
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(size_t i = 0; i < 64; ++i)
            acc += reinterpret_cast<uintptr_t>(&WayMatrixContract::baselineDeadPoint(matrix));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(size_t i = 0; i < 64; ++i)
            acc += reinterpret_cast<uintptr_t>(&matrix.deadPoint());
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 6) wayTo path reconstruction on a long chain (measures steady-state allocation reduction).
    {
      constexpr size_t kBenchChainLen = 250;
      asset::WayNet    chainNet;
      chainNet.points.reserve(kBenchChainLen);
      for(size_t i = 0; i < kBenchChainLen; ++i)
        chainNet.points.push_back(makeAssetWp(shortWpName(i, "BC_"), float(i) * 150.f, 0.f, 0.f));
      for(size_t i = 0; i + 1 < kBenchChainLen; ++i)
        chainNet.edges.emplace_back(chainNet.points[i], chainNet.points[i + 1]);

      WayMatrix chainM(world, chainNet);
      chainM.buildIndex();
      const auto&     cWps = WayMatrixContract::wayPoints(chainM);
      const WayPoint* beg  = &cWps[0];
      const WayPoint& end  = cWps[kBenchChainLen - 1];

      // Warm scratch once.
      (void)chainM.wayTo(&beg, 1, cWps[0].position(), end);

      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        WayPath            bp = WayMatrixContract::baselineWayTo(chainM, &beg, 1, cWps[0].position(), end);
        benchSink             = reinterpret_cast<uintptr_t>(bp.first());
      }
      {
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        WayPath            ap = chainM.wayTo(&beg, 1, cWps[0].position(), end);
        benchSink             = reinterpret_cast<uintptr_t>(ap.first());
      }
      CHECK(aAllocCnt <= 1);
      CHECK(aAllocCnt < bAllocCnt);

      runPairedBench(
        "wayTo_chain250", n, warmup, rounds,
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayPath bp = WayMatrixContract::baselineWayTo(chainM, &beg, 1, cWps[0].position(), end);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = reinterpret_cast<uintptr_t>(bp.first());
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayPath ap = chainM.wayTo(&beg, 1, cWps[0].position(), end);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = reinterpret_cast<uintptr_t>(ap.first());
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 7) #2704 wayTo_grid (corner-to-corner A* vs BFS on 1k/5k/10k 2D grids).
    {
      WayMatrix gridM(world, gridNet);
      gridM.buildIndex();
      const auto&     gWps = WayMatrixContract::wayPoints(gridM);
      const WayPoint* beg  = &gWps[0];
      const WayPoint& end  = gWps[gWps.size() - 1];
      const size_t    gWarmup = 1u;
      const size_t    gRounds = (n <= 1000) ? 11u : ((n <= 5000) ? 7u : 5u);

      // Warm scratch once.
      (void)gridM.wayTo(&beg, 1, gWps[0].position(), end);

      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        WayPath            bp = WayMatrixContract::baselineWayTo(gridM, &beg, 1, gWps[0].position(), end);
        benchSink             = reinterpret_cast<uintptr_t>(bp.first());
      }
      {
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        WayPath            ap = gridM.wayTo(&beg, 1, gWps[0].position(), end);
        benchSink             = reinterpret_cast<uintptr_t>(ap.first());
      }
      CHECK(aAllocCnt <= 1);

      runPairedBench(
        "wayTo_grid", n, gWarmup, gRounds,
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayPath bp = WayMatrixContract::baselineWayTo(gridM, &beg, 1, gWps[0].position(), end);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = reinterpret_cast<uintptr_t>(bp.first());
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayPath ap = gridM.wayTo(&beg, 1, gWps[0].position(), end);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = reinterpret_cast<uintptr_t>(ap.first());
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 8) #2704 findFreePoint_zstack (64 queries across Z-stacked freepoints sharing X in [-400, 400]).
    {
      asset::WayNet emptyNet;
      WayMatrix     fpM(world, emptyNet);
      for(size_t i = 0; i < n; ++i) {
        const float x = float(int(i % 41u) - 20) * 20.f;
        const float y = float(int((i / 41u) % 25u) - 12) * 2000.f;
        const float z = float(int(i) - int(n / 2u)) * 100.f;
        fpM.addFreePoint({x, y, z}, {0.f, 0.f, 1.f}, "FP_BENCH_Z");
        }
      fpM.buildIndex();

      const auto& fps = WayMatrixContract::freePoints(fpM);
      std::vector<const WayPoint*> sortedByX;
      sortedByX.reserve(fps.size());
      for(const auto& fp : fps)
        sortedByX.push_back(&fp);
      std::sort(sortedByX.begin(), sortedByX.end(), [](const WayPoint* a, const WayPoint* b) {
        return a->pos.x < b->pos.x;
        });

      std::vector<Tempest::Vec3> fpQueries;
      fpQueries.reserve(64);
      for(size_t i = 0; i < 64; ++i) {
        const auto& sample = fps[(i * 97u) % fps.size()];
        fpQueries.push_back({sample.pos.x + 25.f, sample.pos.y - 10.f, sample.pos.z + 15.f});
        }

      // Warm fpIndex once.
      (void)fpM.findFreePoint(fpQueries[0], "FP_BENCH_Z", acceptAll);

      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        for(const auto& q : fpQueries)
          acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindFreePointXSlab(sortedByX, q, acceptAll));
        benchSink = acc;
      }
      {
        uint64_t           acc = 0;
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        for(const auto& q : fpQueries)
          acc += reinterpret_cast<uintptr_t>(fpM.findFreePoint(q, "FP_BENCH_Z", acceptAll));
        benchSink = acc;
      }
      CHECK(aAllocCnt == 0 && aAllocByt == 0);

      runPairedBench(
        "findFreePoint_zstack_64", n, warmup, rounds,
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : fpQueries)
            acc += reinterpret_cast<uintptr_t>(WayMatrixContract::baselineFindFreePointXSlab(sortedByX, q, acceptAll));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          uintptr_t  acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : fpQueries)
            acc += reinterpret_cast<uintptr_t>(fpM.findFreePoint(q, "FP_BENCH_Z", acceptAll));
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }

    // 9) #2704 calculateLadderPoints (O(L * E) baseline vs lazy edge BVH O(E log E + L log E)).
    if(ladderWorld != nullptr) {
      const size_t numLadders = (n <= 1000) ? 20u : ((n <= 5000) ? 50u : 100u);
      while(nextLadderHandle < 90000u + uint32_t(numLadders)) {
        const size_t idx = size_t(nextLadderHandle - 90000u);
        const float  gx  = float((idx * 7u) % cols) * 220.f;
        const float  gz  = float((idx * 3u) % side) * 220.f;
        auto         row = WorldFixture::makeMob(*ladderWorld, nextLadderHandle, "", gx, 0.f, gz, false, 15.f);
        row->role        = WorldEntities::Role::Ladder;
        ladderWorld->mechanism(*row)->interaction->type = WorldEntities::Interaction::Ladder;
        row->bounds = asset::Aabb{{gx - 15.f, -20.f, gz - 15.f}, {gx + 15.f, 20.f, gz + 15.f}};
        ladderWorld->addPlacement(row, true);
        ++nextLadderHandle;
        }

      WayMatrix ladderM(*ladderWorld, gridNet);
      ladderM.buildIndex();
      const size_t lWarmup = 1u;
      const size_t lRounds = (n <= 1000) ? 9u : ((n <= 5000) ? 5u : 3u);

      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        WayMatrixContract::baselineCalculateLadderPoints(ladderM);
      }
      {
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        WayMatrixContract::calculateLadderPoints(ladderM);
      }

      runPairedBench(
        "calculateLadderPoints", n, lWarmup, lRounds,
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayMatrixContract::baselineCalculateLadderPoints(ladderM);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = reinterpret_cast<uintptr_t>(WayMatrixContract::wayPoints(ladderM)[0].ladder);
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          const auto t0 = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          WayMatrixContract::calculateLadderPoints(ladderM);
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = reinterpret_cast<uintptr_t>(WayMatrixContract::wayPoints(ladderM)[0].ladder);
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
      }

    // 10) #2714 findNearestWayPoints (O(W) forEachPoint scan vs O(log W) wpKdTree k-NN, 64 queries).
    {
      constexpr float  kNearbyRadius = 2000.f;
      constexpr size_t kNearbyCount  = 6;
      uint64_t bAllocCnt = 0, bAllocByt = 0, aAllocCnt = 0, aAllocByt = 0;
      {
        size_t             acc = 0;
        ScopedAllocCounter ac(bAllocCnt, bAllocByt);
        for(const auto& q : queryPts)
          acc += WayMatrixContract::baselineFindNearestWayPoints(matrix, q, kNearbyRadius, kNearbyCount).size();
        benchSink = acc;
      }
      {
        size_t acc = 0;
        std::array<NearestWayPoint, kNearbyCount> buf{};
        ScopedAllocCounter ac(aAllocCnt, aAllocByt);
        for(const auto& q : queryPts)
          acc += matrix.findNearestWayPoints(q, kNearbyRadius, buf.data(), buf.size());
        benchSink = acc;
      }
      CHECK(aAllocCnt == 0 && aAllocByt == 0);
      runPairedBench(
        "findNearestWayPoints_64", n, warmup, rounds,
        [&]() -> double {
          size_t     acc = 0;
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts) {
            const auto res = WayMatrixContract::baselineFindNearestWayPoints(matrix, q, kNearbyRadius, kNearbyCount);
            acc += res.size();
            if(!res.empty())
              acc += reinterpret_cast<uintptr_t>(res[0].wp);
            }
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        [&]() -> double {
          size_t     acc = 0;
          std::array<NearestWayPoint, kNearbyCount> buf{};
          const auto t0  = Clock::now();
          std::atomic_signal_fence(std::memory_order_acq_rel);
          for(const auto& q : queryPts) {
            const size_t cnt = matrix.findNearestWayPoints(q, kNearbyRadius, buf.data(), buf.size());
            acc += cnt;
            if(cnt > 0)
              acc += reinterpret_cast<uintptr_t>(buf[0].wp);
            }
          std::atomic_signal_fence(std::memory_order_acq_rel);
          const auto t1 = Clock::now();
          benchSink     = acc;
          return std::chrono::duration<double, std::micro>(t1 - t0).count();
          },
        bAllocCnt, bAllocByt, aAllocCnt, aAllocByt);
    }
    }
  }

void testFindNearestWayPointsParity(World& world) {
  constexpr float  kRadius = 2000.f;
  constexpr size_t kMaxK   = 6;

  // 1) Empty waynet & invalid parameters.
  {
    asset::WayNet emptyNet;
    WayMatrix m(world, emptyNet);
    std::array<NearestWayPoint, kMaxK> out{};
    CHECK(m.findNearestWayPoints({0.f, 0.f, 0.f}, kRadius, nullptr, kMaxK) == 0u);
    CHECK(m.findNearestWayPoints({0.f, 0.f, 0.f}, std::numeric_limits<float>::quiet_NaN(), out.data(), out.size()) == 0u);
    CHECK(m.findNearestWayPoints({0.f, 0.f, 0.f}, kRadius, out.data(), out.size()) == 0u);
    CHECK(m.findNearestWayPoints({0.f, 0.f, 0.f}, 0.f, out.data(), out.size()) == 0u);
    CHECK(m.findNearestWayPoints({0.f, 0.f, 0.f}, -100.f, out.data(), out.size()) == 0u);
    CHECK(m.findNearestWayPoints({0.f, 0.f, 0.f}, kRadius, out.data(), 0u) == 0u);
    CHECK(m.findNearestWayPoints({std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f}, kRadius, out.data(), out.size()) == 0u);
    CHECK(m.findNearestWayPoints({std::numeric_limits<float>::infinity(), 0.f, 0.f}, kRadius, out.data(), out.size()) == 0u);
  }

  // 2) Exact boundary exclusion (qd == maxRadius^2), coincident/equidistant ties (descending wpIdx),
  //    freepoint & startpoint exclusion, and pre-buildIndex() fallback vs post-buildIndex() KD tree.
  {
    asset::WayNet net;
    auto pushWp = [&](const std::string& name, float x, float y, float z) {
      auto wp = std::make_shared<asset::WayPoint>();
      wp->name     = name;
      wp->position = {x, y, z};
      net.points.push_back(std::move(wp));
      };
    // 8 equidistant points at distance 500 cm (exact tie: higher wpIdx must win & evict earlier ties).
    pushWp("TIE_0",  500.f, 0.f,    0.f);
    pushWp("TIE_1", -500.f, 0.f,    0.f);
    pushWp("TIE_2",    0.f, 0.f,  500.f);
    pushWp("TIE_3",    0.f, 0.f, -500.f);
    pushWp("TIE_4",    0.f, 500.f,  0.f);
    pushWp("TIE_5",    0.f,-500.f,  0.f);
    pushWp("TIE_6",  500.f, 0.f,    0.f); // coincident with TIE_0
    pushWp("TIE_7", -500.f, 0.f,    0.f); // coincident with TIE_1
    // Exact boundary point at 2000 cm -> MUST be excluded (qd >= maxQDist).
    pushWp("EXACT_BOUNDARY", 2000.f, 0.f, 0.f);
    // Just inside boundary at 1999 cm -> included when querying near it.
    pushWp("INSIDE_BOUNDARY", 1999.f, 0.f, 0.f);
    // Closer point at 100 cm.
    pushWp("CLOSEST", 100.f, 0.f, 0.f);

    WayMatrix m(world, net);
    // Add freepoints & startpoints directly at origin (0 cm) — MUST be excluded!
    m.addFreePoint({0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, "FP_ORIGIN_0");
    m.addFreePoint({10.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, "FP_ORIGIN_1");
    m.addStartPoint({0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, "START_ORIGIN");

    auto checkQuery = [&](const Tempest::Vec3& q, float radius, size_t k) {
      const auto expected = WayMatrixContract::baselineFindNearestWayPoints(m, q, radius, k);
      std::vector<NearestWayPoint> actual(k);
      const size_t cnt = m.findNearestWayPoints(q, radius, actual.data(), k);
      CHECK(cnt == expected.size());
      for(size_t i = 0; i < std::min(cnt, expected.size()); ++i) {
        CHECK(actual[i].wp == expected[i].wp);
        CHECK(actual[i].qDist == expected[i].qDist);
        CHECK(!actual[i].wp->isFreePoint());
        }
      };

    // Pre-buildIndex() linear fallback parity.
    checkQuery({0.f, 0.f, 0.f}, kRadius, kMaxK);
    checkQuery({0.f, 0.f, 0.f}, 2000.f, 16u); // verifies EXACT_BOUNDARY excluded, INSIDE_BOUNDARY included

    // Post-buildIndex() wpKdTree parity (including maxCount > 32 to exercise heap fallback).
    m.buildIndex();
    checkQuery({0.f, 0.f, 0.f}, kRadius, kMaxK);
    checkQuery({0.f, 0.f, 0.f}, 2000.f, 16u);
    checkQuery({0.f, 0.f, 0.f}, 2000.f, 40u);
    checkQuery({100.f, 0.f, 0.f}, 50.f, kMaxK);
    checkQuery({5000.f, 0.f, 5000.f}, kRadius, kMaxK);
  }

  // 3) Dense 4,096-waypoint + 500-freepoint scenario: bit-exact parity, 0 heap allocs, O(log W) visits.
  {
    constexpr size_t kWayCount = 4096;
    constexpr size_t kFpCount  = 500;
    const auto       net       = makeRandomWayNet(kWayCount, kWayCount * 2, 0x2714CAFEu, false);
    WayMatrix        m(world, net);
    std::mt19937     rng(0x2714F00Du);
    std::uniform_real_distribution<float> coord(-5000.f, 5000.f);
    for(size_t i = 0; i < kFpCount; ++i)
      m.addFreePoint({coord(rng), 0.f, coord(rng)}, {1.f, 0.f, 0.f}, "FP_DENSE_" + std::to_string(i % 16));
    m.buildIndex();

    std::vector<Tempest::Vec3> queries;
    queries.reserve(64);
    for(size_t i = 0; i < 48; ++i)
      queries.push_back({coord(rng), 0.f, coord(rng)});
    for(size_t i = 0; i < 16; ++i)
      queries.push_back(WayMatrixContract::wayPoints(m)[(i * 257u) % kWayCount].position() + Tempest::Vec3(120.f, 0.f, -80.f));

    WayMatrixContract::QueryProbes probes{};
    size_t totalMatched = 0;
    {
      WayMatrixContract::ScopedQueryProbes scope(m, probes);
      for(const auto& q : queries) {
        const auto expected = WayMatrixContract::baselineFindNearestWayPoints(m, q, kRadius, kMaxK);
        std::array<NearestWayPoint, kMaxK> actual{};
        uint64_t allocCnt = 0, allocByt = 0;
        size_t   cnt      = 0;
        {
          ScopedAllocCounter ac(allocCnt, allocByt);
          cnt = m.findNearestWayPoints(q, kRadius, actual.data(), actual.size());
        }
        CHECK(allocCnt == 0 && allocByt == 0);
        CHECK(cnt == expected.size());
        totalMatched += cnt;
        for(size_t i = 0; i < std::min(cnt, expected.size()); ++i) {
          CHECK(actual[i].wp == expected[i].wp);
          CHECK(actual[i].qDist == expected[i].qDist);
          }
        }
    }
    CHECK(totalMatched > 0);
    // Linear forEachPoint would visit (4096 + 500) * 64 = 294,144 nodes; wpKdTree must visit << 25%.
    CHECK(probes.wpNearestNodesVisited > 0);
    CHECK(probes.wpNearestNodesVisited < kWayCount * queries.size() / 4u);
    // Exercise heap-backed idxHeap path (maxCount = 40 > 32) on the dense 4,096-WP tree.
    {
      constexpr size_t kLargeK = 40;
      const auto expected = WayMatrixContract::baselineFindNearestWayPoints(m, queries.front(), 6000.f, kLargeK);
      std::vector<NearestWayPoint> actual(kLargeK);
      const size_t cnt = m.findNearestWayPoints(queries.front(), 6000.f, actual.data(), actual.size());
      CHECK(cnt == expected.size());
      CHECK(cnt > 32u);
      for(size_t i = 0; i < std::min(cnt, expected.size()); ++i) {
        CHECK(actual[i].wp == expected[i].wp);
        CHECK(actual[i].qDist == expected[i].qDist);
        }
    }
    std::printf("PASS: findNearestWayPoints_4096 (queries=%zu, matched=%zu, kd_visits=%zu vs linear=%zu)\n",
                queries.size(), totalMatched, probes.wpNearestNodesVisited, (kWayCount + kFpCount) * queries.size());
  }
  }

} // namespace

int main() {
  g_allocTracker.active = false;

  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_waymatrix_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-waymatrix-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());
    CHECK(cmd.rootPath().empty());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    {
      auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
      auto* world  = session->world();
      CHECK(world != nullptr);
      if(world != nullptr) {
        testLayoutAndProbeCpuBytes(*world);
        testConstructorEdgeResolution(*world);
        testFindWayPointParity(*world);
        testFindNextPointParity(*world);
        testDeadPointParity(*world);
        testWayToAndWayPathParity(*world);
        testFreePointOrdinalAndAiQueueSaveLoad(*world);
        testWayToWeightedAndAStar(*world);
        testFindFreePointParity(*world);
        testFindNearestWayPointsParity(*world);
        testCalculateLadderPointsParity(gothic);
        runPairedBenchmarks(*world, gothic);
        }
    }

    testLiveWorldAndSaveLoad(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-waymatrix-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-waymatrix-contract: ALL PASSED\n");
  return 0;
  }
