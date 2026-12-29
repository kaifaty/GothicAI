// Standalone contract test & paired A/B/B/A microbenchmark for Society::Paths and Society::SharedCaches
// (admissible Euclidean A* + 4-ary heap, 64-shard open-addressed flat caches, RouteSlab, and prefixCm binary search).
// Links only society-core — zero game assets, zero GPU/window.

#include "society/core.h"
#include "society/society.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <queue>
#include <random>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_SOCIETY_PATHS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_SOCIETY_PATHS_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_SOCIETY_PATHS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_SOCIETY_PATHS_HAS_ASAN)
#  define GOTHIC_SOCIETY_PATHS_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_SOCIETY_PATHS_HAS_ASAN == 0);

#if !GOTHIC_SOCIETY_PATHS_HAS_ASAN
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
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

void require(bool ok, std::string_view msg) {
  if(!ok)
    throw std::runtime_error("society_paths_contract: " + std::string(msg));
  }

} // namespace

#if !GOTHIC_SOCIETY_PATHS_HAS_ASAN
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
#endif

namespace Society {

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

} // namespace Society

namespace {

// --- Synthetic World & Graph Builders ------------------------------------------------------------------------

struct EdgeSpec final {
  uint32_t u    = 0;
  uint32_t v    = 0;
  int32_t  cost = 0;
  };

double euclidDist(const std::array<float, 3>& a, const std::array<float, 3>& b) noexcept {
  const double dx = double(a[0]) - double(b[0]);
  const double dy = double(a[1]) - double(b[1]);
  const double dz = double(a[2]) - double(b[2]);
  return std::sqrt(dx * dx + dy * dy + dz * dz);
  }

void rebuildWorldCsrAndComponents(Society::World& w, const std::vector<EdgeSpec>& directedEdges) {
  const size_t n = w.points.size();
  std::vector<EdgeSpec> sorted = directedEdges;
  std::sort(sorted.begin(), sorted.end(), [](const EdgeSpec& a, const EdgeSpec& b) {
    if(a.u != b.u)
      return a.u < b.u;
    return a.v < b.v;
    });

  w.edgeBegin.assign(n + 1u, 0u);
  for(const auto& e : sorted) {
    if(e.u < n)
      ++w.edgeBegin[e.u + 1u];
    }
  for(size_t i = 1; i <= n; ++i)
    w.edgeBegin[i] += w.edgeBegin[i - 1u];

  w.edgeTo.resize(sorted.size());
  w.edgeCm.resize(sorted.size());
  for(size_t i = 0; i < sorted.size(); ++i) {
    w.edgeTo[i] = sorted[i].v;
    w.edgeCm[i] = sorted[i].cost;
    }

  // Union-find components on waynet nodes, then assign freepoints to their near_waypoint component.
  std::vector<uint32_t> parent(n);
  for(uint32_t i = 0; i < uint32_t(n); ++i)
    parent[i] = i;
  const auto findRoot = [&](uint32_t x) {
    while(parent[x] != x) {
      parent[x] = parent[parent[x]];
      x         = parent[x];
      }
    return x;
    };
  for(const auto& e : sorted) {
    if(e.u < n && e.v < n) {
      const uint32_t ra = findRoot(e.u);
      const uint32_t rb = findRoot(e.v);
      if(ra != rb)
        parent[std::max(ra, rb)] = std::min(ra, rb);
      }
    }
  std::vector<uint32_t> compOfRoot(n, Society::NoPoint);
  w.components = 0;
  for(uint32_t i = 0; i < uint32_t(n); ++i) {
    if(w.points.free[i] != 0u)
      continue;
    const uint32_t r = findRoot(i);
    if(compOfRoot[r] == Society::NoPoint)
      compOfRoot[r] = uint32_t(w.components++);
    }
  w.points.component.resize(n);
  for(uint32_t i = 0; i < uint32_t(n); ++i) {
    const uint32_t g = w.points.graph[i];
    w.points.component[i] = compOfRoot[findRoot(g)];
    }
  }

void addUndirectedEdge(std::vector<EdgeSpec>& edges, uint32_t a, uint32_t b, int32_t cost) {
  edges.push_back({a, b, cost});
  edges.push_back({b, a, cost});
  }

Society::World makeSimpleWorld(const std::vector<std::array<float, 3>>& positions,
                               const std::vector<EdgeSpec>& directedEdges,
                               const std::vector<uint32_t>& freepointNear = {}) {
  Society::World w;
  const size_t n = positions.size();
  w.points.name.resize(n);
  w.points.room.assign(n, "");
  w.points.pos = positions;
  w.points.free.assign(n, 0u);
  w.points.graph.resize(n);
  w.points.graphCm.assign(n, 0);
  w.freepoints = 0;
  for(size_t i = 0; i < n; ++i) {
    if(i < freepointNear.size() && freepointNear[i] != Society::NoPoint) {
      const uint32_t g = freepointNear[i];
      w.points.name[i]    = "FP_" + std::to_string(i);
      w.points.free[i]    = 1u;
      w.points.graph[i]   = g;
      w.points.graphCm[i] = int32_t(std::llround(euclidDist(positions[i], positions[g])));
      ++w.freepoints;
      } else {
      w.points.name[i]  = "WP_" + std::to_string(i);
      w.points.graph[i] = uint32_t(i);
      }
    }
  rebuildWorldCsrAndComponents(w, directedEdges);
  return w;
  }

Society::World makeSpatialGridWorld(uint32_t side, float stepCm, bool varyCosts, bool addFreepoints,
                                    uint32_t seed = 2954u, bool eightConnected = false) {
  const uint32_t gridN = side * side;
  const uint32_t fpN   = addFreepoints ? 8u : 0u;
  const uint32_t total = gridN + fpN;

  std::vector<std::array<float, 3>> pos(total);
  std::vector<uint32_t> fpNear(total, Society::NoPoint);
  std::mt19937 rng(seed);

  for(uint32_t y = 0; y < side; ++y) {
    for(uint32_t x = 0; x < side; ++x) {
      const uint32_t id = y * side + x;
      const float jx    = varyCosts ? float(int32_t(rng() % 81u) - 40) : 0.f;
      const float jy    = varyCosts ? float(int32_t(rng() % 61u) - 30) : 0.f;
      const float jz    = varyCosts ? float(int32_t(rng() % 81u) - 40) : 0.f;
      pos[id]           = {float(x) * stepCm + jx, jy, float(y) * stepCm + jz};
      }
    }
  for(uint32_t f = 0; f < fpN; ++f) {
    const uint32_t id = gridN + f;
    const uint32_t g  = ((f * 131u + 17u) % gridN);
    pos[id]           = {pos[g][0] + 140.f, pos[g][1] + 25.f, pos[g][2] - 90.f};
    fpNear[id]        = g;
    }

  std::vector<EdgeSpec> edges;
  edges.reserve(size_t(gridN) * (eightConnected ? 8u : 4u));
  for(uint32_t y = 0; y < side; ++y) {
    for(uint32_t x = 0; x < side; ++x) {
      const uint32_t u = y * side + x;
      const auto addGridEdge = [&](uint32_t v) {
        const double d   = euclidDist(pos[u], pos[v]);
        const double mul = varyCosts ? (1.0 + 0.35 * double(rng() % 100u) / 100.0) : 1.0;
        const int32_t c  = std::max(1, int32_t(std::ceil(d * mul)));
        addUndirectedEdge(edges, u, v, c);
        };
      if(x + 1u < side)
        addGridEdge(u + 1u);
      if(y + 1u < side)
        addGridEdge(u + side);
      if(eightConnected && x + 1u < side && y + 1u < side) {
        addGridEdge(u + side + 1u);
        const uint32_t a = u + 1u;
        const uint32_t b = u + side;
        const double d   = euclidDist(pos[a], pos[b]);
        const double mul = varyCosts ? (1.0 + 0.35 * double(rng() % 100u) / 100.0) : 1.0;
        addUndirectedEdge(edges, a, b, std::max(1, int32_t(std::ceil(d * mul))));
        }
      }
    }
  return makeSimpleWorld(pos, edges, fpNear);
  }

Society::World makeGrid3DWorld(uint32_t sx, uint32_t sy, uint32_t sz, float stepCm, uint32_t seed = 9182u) {
  const uint32_t total = sx * sy * sz;
  std::vector<std::array<float, 3>> pos(total);
  std::mt19937 rng(seed);
  const auto idxOf = [&](uint32_t x, uint32_t y, uint32_t z) { return (z * sy + y) * sx + x; };
  for(uint32_t z = 0; z < sz; ++z)
    for(uint32_t y = 0; y < sy; ++y)
      for(uint32_t x = 0; x < sx; ++x)
        pos[idxOf(x, y, z)] = {float(x) * stepCm, float(y) * stepCm * 0.6f, float(z) * stepCm};

  std::vector<EdgeSpec> edges;
  for(uint32_t z = 0; z < sz; ++z) {
    for(uint32_t y = 0; y < sy; ++y) {
      for(uint32_t x = 0; x < sx; ++x) {
        const uint32_t u = idxOf(x, y, z);
        const auto addNeighbor = [&](uint32_t v) {
          const double d   = euclidDist(pos[u], pos[v]);
          const double mul = 1.0 + 0.5 * double(rng() % 100u) / 100.0;
          addUndirectedEdge(edges, u, v, std::max(1, int32_t(std::ceil(d * mul))));
          };
        if(x + 1u < sx) addNeighbor(idxOf(x + 1u, y, z));
        if(y + 1u < sy) addNeighbor(idxOf(x, y + 1u, z));
        if(z + 1u < sz) addNeighbor(idxOf(x, y, z + 1u));
        }
      }
    }
  return makeSimpleWorld(pos, edges);
  }

// Builds a realistic sparse 2D multi-town waynet mesh (cols x rows) parsed via Society::parseWorld().
std::string buildRealisticWaynetJson(uint32_t cols, uint32_t rows, uint32_t nodesPerTown, uint32_t fpPerTown,
                                     uint32_t seed) {
  std::mt19937 rng(seed);
  const uint32_t towns   = cols * rows;
  const uint32_t waynetN = towns * nodesPerTown;
  const uint32_t fpN     = towns * fpPerTown;
  const uint32_t totalN  = waynetN + fpN;

  std::vector<std::array<float, 3>> pos(totalN);
  std::vector<uint32_t> fpNear(fpN, 0u);
  std::vector<EdgeSpec> edges;

  for(uint32_t row = 0; row < rows; ++row) {
    for(uint32_t col = 0; col < cols; ++col) {
      const uint32_t t    = row * cols + col;
      const float    cx   = float(col) * 18000.f;
      const float    cz   = float(row) * 18000.f;
      const uint32_t base = t * nodesPerTown;
      for(uint32_t i = 0; i < nodesPerTown; ++i) {
        const float angle = 6.2831853f * float(i) / float(nodesPerTown);
        const float rad   = 800.f + float((i % 5u) * 450u) + float(rng() % 300u);
        pos[base + i]     = {cx + std::cos(angle) * rad, float(int32_t(rng() % 200u) - 100), cz + std::sin(angle) * rad};
        }
      // Local ring + sparse chords inside town
      for(uint32_t i = 0; i < nodesPerTown; ++i) {
        const uint32_t u = base + i;
        const uint32_t v = base + ((i + 1u) % nodesPerTown);
        const int32_t c  = std::max(1, int32_t(std::ceil(euclidDist(pos[u], pos[v]) * 1.15)));
        addUndirectedEdge(edges, u, v, c);
        if((i % 7u) == 0u && i + 5u < nodesPerTown) {
          const uint32_t v2 = base + i + 5u;
          const int32_t c2  = std::max(1, int32_t(std::ceil(euclidDist(pos[u], pos[v2]) * 1.25)));
          addUndirectedEdge(edges, u, v2, c2);
          }
        }
      if(nodesPerTown >= 20u) {
        // Orthogonal avenue chords (east-west & north-south) inside each town
        const uint32_t ewA = base;
        const uint32_t ewB = base + nodesPerTown / 2u;
        addUndirectedEdge(edges, ewA, ewB, std::max(1, int32_t(std::ceil(euclidDist(pos[ewA], pos[ewB]) * 1.12))));
        const uint32_t nsA = base + nodesPerTown / 4u;
        const uint32_t nsB = base + (3u * nodesPerTown) / 4u;
        addUndirectedEdge(edges, nsA, nsB, std::max(1, int32_t(std::ceil(euclidDist(pos[nsA], pos[nsB]) * 1.12))));
        }
      for(uint32_t f = 0; f < fpPerTown; ++f) {
        const uint32_t idx = waynetN + t * fpPerTown + f;
        const uint32_t g   = base + ((f * 3u) % nodesPerTown);
        pos[idx]           = {pos[g][0] + 150.f, pos[g][1], pos[g][2] + 120.f};
        fpNear[t * fpPerTown + f] = g;
        }
      }
    }

  // Inter-town horizontal & vertical highways (never snaking backward)
  std::vector<std::array<float, 3>> roadPos;
  const uint32_t roadBase = totalN;
  uint32_t nextRoadId = roadBase;
  const auto addHighway = [&](uint32_t a, uint32_t b, float wx, float wz) {
    uint32_t prev = a;
    constexpr uint32_t RoadHops = 6;
    for(uint32_t h = 1; h < RoadHops; ++h) {
      const float alpha = float(h) / float(RoadHops);
      const float sign  = (h % 2u == 0u) ? 1.f : -1.f;
      const std::array<float, 3> p{
        pos[a][0] + (pos[b][0] - pos[a][0]) * alpha + wx * sign,
        pos[a][1] + (pos[b][1] - pos[a][1]) * alpha,
        pos[a][2] + (pos[b][2] - pos[a][2]) * alpha + wz * sign};
      roadPos.push_back(p);
      const uint32_t cur = nextRoadId++;
      const auto& pPrev  = prev < totalN ? pos[prev] : roadPos[prev - roadBase];
      const int32_t c    = std::max(1, int32_t(std::ceil(euclidDist(pPrev, p) * 1.1)));
      addUndirectedEdge(edges, prev, cur, c);
      prev = cur;
      }
    const int32_t cLast = std::max(1, int32_t(std::ceil(euclidDist(roadPos[prev - roadBase], pos[b]) * 1.1)));
    addUndirectedEdge(edges, prev, b, cLast);
    };

  for(uint32_t row = 0; row < rows; ++row) {
    for(uint32_t col = 0; col < cols; ++col) {
      const uint32_t t = row * cols + col;
      if(col + 1u < cols) {
        const uint32_t a = t * nodesPerTown;
        const uint32_t b = (t + 1u) * nodesPerTown + nodesPerTown / 2u;
        addHighway(a, b, 0.f, 200.f);
        }
      if(row + 1u < rows) {
        const uint32_t a = t * nodesPerTown + nodesPerTown / 4u;
        const uint32_t b = (t + cols) * nodesPerTown + (3u * nodesPerTown) / 4u;
        addHighway(a, b, 200.f, 0.f);
        }
      }
    }

  std::sort(edges.begin(), edges.end(), [](const EdgeSpec& a, const EdgeSpec& b) {
    if(a.u != b.u)
      return a.u < b.u;
    return a.v < b.v;
    });

  // Note: world.cpp requires all waynet points before or interleaved cleanly, with freepoints having valid near_waypoint.
  // Re-index so road waynet points precede freepoints (all IDs < roadBase + roadPos.size()).
  const uint32_t allN = totalN + uint32_t(roadPos.size());
  std::string json;
  json.reserve(allN * 140u + edges.size() * 24u);
  json += R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "WAYNET_TEST.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000002954",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
)JSON";
  for(uint32_t i = 0; i < allN; ++i) {
    const std::array<float, 3> p = i < totalN ? pos[i] : roadPos[i - roadBase];
    const bool isFp = (i >= waynetN && i < totalN);
    json += "    {\"id\": " + std::to_string(i) + ", \"name\": \"" + (isFp ? "FP_" : "WP_") + std::to_string(i) +
            "\", \"pos\": [" + std::to_string(double(p[0])) + ", " + std::to_string(double(p[1])) + ", " +
            std::to_string(double(p[2])) + "], \"freepoint\": " + (isFp ? "true" : "false") +
            ", \"near_waypoint\": " + (isFp ? std::to_string(fpNear[i - waynetN]) : "null") + ", \"room\": null}";
    json += (i + 1u < allN) ? ",\n" : "\n";
    }
  json += "  ],\n  \"rooms\": [],\n  \"edges\": [\n";
  for(size_t i = 0; i < edges.size(); ++i) {
    json += "    [" + std::to_string(edges[i].u) + ", " + std::to_string(edges[i].v) + ", " +
            std::to_string(edges[i].cost) + "]";
    json += (i + 1u < edges.size()) ? ",\n" : "\n";
    }
  json += "  ],\n  \"objects\": [],\n  \"npcs\": [\n"
          "    {\"id\": \"N0\", \"key\": \"N0#0\", \"name\": \"N0\", \"guild\": 1, \"person\": true, "
          "\"start_waypoint\": 0, \"start_aistate\": null, \"walk_cm_per_s\": 115.0, \"mm_schedule\": null, "
          "\"routine\": [{\"start\": 480, \"end\": 1200, \"state\": \"ZS_STAND_WP\", \"waypoint\": 0, \"waypoint_name\": \"WP_0\"}]}\n"
          "  ]\n}\n";
  return json;
  }

// --- Baseline Oracles (Pre-#2954 Uninformed Binary-Heap Dijkstra + Linear Scan) -----------------------------

struct BaselineDijkstraNode final {
  int64_t  dist = 0;
  uint32_t idx  = 0;
  };

struct BaselineDijkstraCmp final {
  bool operator()(const BaselineDijkstraNode& a, const BaselineDijkstraNode& b) const noexcept {
    if(a.dist != b.dist)
      return a.dist > b.dist;
    return a.idx > b.idx;
    }
  };

struct BaselineDijkstraStats final {
  uint64_t popped  = 0;
  uint64_t relaxed = 0;
  };

int64_t baselineDijkstraGraph(const Society::World& w, uint32_t from, uint32_t to,
                              std::vector<uint32_t>* outPath = nullptr,
                              BaselineDijkstraStats* stats = nullptr) {
  const size_t n = w.points.size();
  if(from >= n || to >= n || w.edgeBegin.size() < n + 1u)
    return -1;
  std::vector<int64_t>  dist(n, std::numeric_limits<int64_t>::max());
  std::vector<uint32_t> prev(n, Society::NoPoint);
  std::priority_queue<BaselineDijkstraNode, std::vector<BaselineDijkstraNode>, BaselineDijkstraCmp> pq;
  dist[from] = 0;
  pq.push({0, from});
  while(!pq.empty()) {
    const auto cur = pq.top();
    pq.pop();
    if(cur.dist != dist[cur.idx])
      continue;
    if(stats != nullptr)
      ++stats->popped;
    if(cur.idx == to) {
      if(outPath != nullptr) {
        outPath->clear();
        for(uint32_t q = to; q != Society::NoPoint; q = prev[q])
          outPath->push_back(q);
        std::reverse(outPath->begin(), outPath->end());
        }
      return cur.dist;
      }
    const uint32_t begin = w.edgeBegin[cur.idx];
    const uint32_t end   = w.edgeBegin[cur.idx + 1u];
    for(uint32_t k = begin; k < end; ++k) {
      const uint32_t v    = w.edgeTo[k];
      const int32_t  cost = w.edgeCm[k];
      if(size_t(v) >= n || cost < 0)
        continue;
      const int64_t nd = cur.dist + int64_t(cost);
      if(nd < dist[v]) {
        dist[v] = nd;
        prev[v] = cur.idx;
        if(stats != nullptr)
          ++stats->relaxed;
        pq.push({nd, v});
        }
      }
    }
  return -1;
  }

int64_t baselineLength(const Society::World& w, uint32_t from, uint32_t to) {
  const size_t n = w.points.size();
  if(from >= n || to >= n || from == Society::NoPoint || to == Society::NoPoint)
    return -1;
  if(from == to)
    return 0;
  const auto& p = w.points;
  const uint32_t a = p.graph[from], b = p.graph[to];
  if(a >= n || b >= n || a == Society::NoPoint || b == Society::NoPoint)
    return -1;
  if(p.component[from] != p.component[to])
    return -1;
  const int64_t ends = int64_t(p.graphCm[from]) + p.graphCm[to];
  if(a == b)
    return ends;
  const int64_t d = baselineDijkstraGraph(w, a, b);
  return d < 0 ? -1 : ends + d;
  }

int32_t routeStepCm(const Society::World& w, uint32_t u, uint32_t v) {
  if(w.points.free[u] != 0u || w.points.free[v] != 0u)
    return w.points.free[u] != 0u ? w.points.graphCm[u] : w.points.graphCm[v];
  for(uint32_t k = w.edgeBegin[u]; k < w.edgeBegin[u + 1u]; ++k)
    if(w.edgeTo[k] == v)
      return w.edgeCm[k];
  return -1;
  }

Society::Paths::Sample baselineLinearSample(const Society::World& w, const std::vector<uint32_t>& r,
                                            uint32_t from, double fraction) {
  if(r.size() < 2u) {
    const std::array<float, 3> p = from < w.points.pos.size() ? w.points.pos[from] : std::array<float, 3>{};
    return {p, from, from};
    }
  if(std::isnan(fraction)) {
    const uint32_t lastA = r[r.size() - 2u];
    const uint32_t lastB = r[r.size() - 1u];
    return {w.points.pos[lastB], lastA, lastB};
    }
  int64_t total = 0;
  for(size_t i = 1; i < r.size(); ++i)
    total += int64_t(std::max<int32_t>(0, routeStepCm(w, r[i - 1u], r[i])));
  double left = std::clamp(fraction, 0.0, 1.0) * double(total);
  for(size_t i = 1; i < r.size(); ++i) {
    const double l = double(std::max<int32_t>(0, routeStepCm(w, r[i - 1u], r[i])));
    if(left <= l || i + 1u == r.size()) {
      const double f = l > 0.0 ? std::clamp(left / l, 0.0, 1.0) : 1.0;
      const auto& a  = w.points.pos[r[i - 1u]];
      const auto& b  = w.points.pos[r[i]];
      return {{float(a[0] + (b[0] - a[0]) * f),
               float(a[1] + (b[1] - a[1]) * f),
               float(a[2] + (b[2] - a[2]) * f)},
              r[i - 1u], r[i]};
      }
    left -= l;
    }
  const uint32_t lastA = r[r.size() - 2u];
  const uint32_t lastB = r[r.size() - 1u];
  return {w.points.pos[lastB], lastA, lastB};
  }

bool sameSample(const Society::Paths::Sample& a, const Society::Paths::Sample& b) noexcept {
  return a.from == b.from && a.to == b.to &&
         a.at[0] == b.at[0] && a.at[1] == b.at[1] && a.at[2] == b.at[2];
  }

// --- Suite 1: Heuristic Scale & Admissibility Audit -----------------------------------------------------------

void auditAdmissibilityAllPairs(const Society::World& w, const char* label) {
  Society::Paths        paths(w);
  Society::SharedCaches shared(w);
  const double scaleP = Society::SocietyPathsContractAccess::heuristicScale(paths);
  const double scaleS = Society::SocietyPathsContractAccess::heuristicScale(shared);
  require(scaleP == scaleS, std::string(label) + ": Paths and SharedCaches heuristicScale differ");
  const size_t n = w.points.size();
  for(uint32_t to = 0; to < uint32_t(n); ++to) {
    for(uint32_t v = 0; v < uint32_t(n); ++v) {
      if(w.points.free[v] != 0u || w.points.free[to] != 0u)
        continue;
      const int64_t trueDist = baselineDijkstraGraph(w, v, to);
      if(trueDist < 0)
        continue;
      const double d = euclidDist(w.points.pos[v], w.points.pos[to]);
      const double h = scaleP * d;
      require(std::isfinite(h) && h <= double(trueDist),
              std::string(label) + ": heuristic inadmissible for (" + std::to_string(v) + "," +
              std::to_string(to) + ")");
      }
    }
  }

void testHeuristicScaleAndAdmissibility() {
  using CA = Society::SocietyPathsContractAccess;

  // 1. Empty world
  {
    Society::World w;
    w.computeHeuristicScale();
    require(w.heuristicScale == 0.0, "empty world heuristicScale must be 0.0");
    Society::Paths        p(w);
    Society::SharedCaches c(w);
    require(CA::heuristicScale(p) == 0.0 && CA::heuristicScale(c) == 0.0, "empty world cache heuristicScale != 0");
  }

  // 2. Edgeless world
  {
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {100.f, 0.f, 0.f}, {200.f, 0.f, 0.f}}, {});
    w.computeHeuristicScale();
    require(w.heuristicScale == 0.0, "edgeless world heuristicScale must be 0.0");
  }

  // 3. Single-point world (and self-loop edge with d == 0)
  {
    auto w1 = makeSimpleWorld({{10.f, 20.f, 30.f}}, {});
    w1.computeHeuristicScale();
    require(w1.heuristicScale == 0.0, "single-point world heuristicScale must be 0.0");

    auto wSelf = makeSimpleWorld({{10.f, 20.f, 30.f}}, {{0u, 0u, 50}});
    wSelf.computeHeuristicScale();
    require(wSelf.heuristicScale == 0.0, "self-loop only world heuristicScale must be 0.0");
  }

  // 4. Non-finite coordinates (NaN, +Inf, -Inf)
  {
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    const float infVal = std::numeric_limits<float>::infinity();
    for(float bad : {nanVal, infVal, -infVal}) {
      auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {500.f, 0.f, 0.f}, {bad, 0.f, 0.f}},
                               {{0u, 1u, 500}, {1u, 0u, 500}});
      w.computeHeuristicScale();
      require(w.heuristicScale == 0.0, "non-finite coord must force heuristicScale == 0.0");
      }
  }

  // 5. Negative edge cost
  {
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {500.f, 0.f, 0.f}}, {{0u, 1u, -10}, {1u, 0u, 500}});
    w.computeHeuristicScale();
    require(w.heuristicScale == 0.0, "negative edge cost must force heuristicScale == 0.0");
  }

  // 6. Non-coincident zero-cost edge (d > 0, cost == 0) -> forces scale == 0.0
  {
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {500.f, 0.f, 0.f}, {1000.f, 0.f, 0.f}},
                             {{0u, 1u, 500}, {1u, 0u, 500}, {1u, 2u, 0}, {2u, 1u, 0}});
    w.computeHeuristicScale();
    require(w.heuristicScale == 0.0, "non-coincident zero-cost edge must force heuristicScale == 0.0");
  }

  // 7. Coincident zero-cost edge (d == 0, cost == 0) alongside normal edges -> preserves A* scale > 0.0
  {
    std::vector<EdgeSpec> edges;
    addUndirectedEdge(edges, 0u, 1u, 300);
    addUndirectedEdge(edges, 1u, 2u, 0);   // coincident points 1 and 2
    addUndirectedEdge(edges, 2u, 3u, 500);
    addUndirectedEdge(edges, 0u, 3u, 1200);
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {300.f, 10.f, 0.f}, {300.f, 10.f, 0.f}, {800.f, 20.f, 100.f}},
                             edges);
    w.computeHeuristicScale();
    require(w.heuristicScale > 0.9 && w.heuristicScale <= 1.0,
            "coincident zero-cost edge must preserve A* heuristicScale > 0");
    auditAdmissibilityAllPairs(w, "coincident-zero-cost");
  }

  // 8. Shortcut / teleport edge (cost << dist) -> admissible small positive scale
  {
    std::vector<EdgeSpec> edges;
    addUndirectedEdge(edges, 0u, 1u, 1000);
    addUndirectedEdge(edges, 1u, 2u, 1000);
    addUndirectedEdge(edges, 2u, 3u, 1000);
    addUndirectedEdge(edges, 0u, 3u, 5); // 3000 cm apart, cost 5 cm
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {1000.f, 0.f, 0.f}, {2000.f, 0.f, 0.f}, {3000.f, 0.f, 0.f}},
                             edges);
    w.computeHeuristicScale();
    require(w.heuristicScale > 0.0 && w.heuristicScale <= (5.0 / 3000.0) * (1.0 - 1e-6) + 1e-12,
            "shortcut edge heuristicScale not tight/admissible");
    auditAdmissibilityAllPairs(w, "shortcut");
  }

  // 9. Uniform scaled weights (cost = 3 * dist) -> NOT clamped to 1.0, scale ~ 3.0 * (1 - 1e-6)
  {
    std::vector<EdgeSpec> edges;
    addUndirectedEdge(edges, 0u, 1u, 1500);
    addUndirectedEdge(edges, 1u, 2u, 1500);
    addUndirectedEdge(edges, 2u, 3u, 1500);
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {500.f, 0.f, 0.f}, {1000.f, 0.f, 0.f}, {1500.f, 0.f, 0.f}},
                             edges);
    w.computeHeuristicScale();
    require(w.heuristicScale > 2.999 && w.heuristicScale < 3.0,
            "uniform 3x scaled world must keep ~3.0 heuristicScale");
    auditAdmissibilityAllPairs(w, "uniform-3x");
  }

  // 10. parseWorld() auto-computation + w.heuristicScale = 0.0 / NaN overrides + lazy synthetic init
  {
    const std::string json = buildRealisticWaynetJson(3u, 1u, 12u, 2u, 777u);
    auto w = Society::parseWorld(json);
    require(w.heuristicScale > 0.0, "parseWorld must auto-compute heuristicScale > 0");
    Society::Paths        pAuto(w);
    Society::SharedCaches cAuto(w);
    require(CA::heuristicScale(pAuto) == w.heuristicScale && CA::heuristicScale(cAuto) == w.heuristicScale,
            "Paths/SharedCaches did not inherit parseWorld heuristicScale");
    auditAdmissibilityAllPairs(w, "parsed-waynet");

    auto wZero = w;
    wZero.heuristicScale = 0.0;
    require(CA::heuristicScale(Society::Paths(wZero)) == 0.0 &&
            CA::heuristicScale(Society::SharedCaches(wZero)) == 0.0,
            "w.heuristicScale = 0.0 override failed");

    auto wNan = w;
    wNan.heuristicScale = std::numeric_limits<double>::quiet_NaN();
    require(CA::heuristicScale(Society::Paths(wNan)) == 0.0 &&
            CA::heuristicScale(Society::SharedCaches(wNan)) == 0.0,
            "non-finite w.heuristicScale override did not fallback to 0.0");

    // Synthetic untouched world (heuristicScale == -1.0) lazily computes on Paths/SharedCaches construction
    auto wLazy = makeSpatialGridWorld(6u, 500.f, true, true, 123u);
    require(wLazy.heuristicScale == -1.0, "synthetic world default heuristicScale must be -1.0");
    Society::Paths        pLazy(wLazy);
    Society::SharedCaches cLazy(wLazy);
    require(CA::heuristicScale(pLazy) > 0.0 && CA::heuristicScale(pLazy) == CA::heuristicScale(cLazy),
            "lazy synthetic heuristicScale mismatch");
    auditAdmissibilityAllPairs(wLazy, "lazy-grid");
  }
  }

// --- Suite 2: Shortest-Path Distance & sampleCachedRoute Bit-Exact Parity ------------------------------------

void verifyWorldPairwiseParity(const Society::World& w, const std::vector<std::pair<uint32_t, uint32_t>>& pairs,
                               const char* label) {
  Society::Paths        paths(w);
  Society::SharedCaches shared(w);

  constexpr double kFractions[] = {
    -0.5, 0.0, 1e-9, 0.1, 0.25, 0.375, 0.5, 0.75, 0.999999, 1.0, 1.5,
    std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
    std::numeric_limits<double>::quiet_NaN()
    };

  for(const auto& [u, v] : pairs) {
    const int64_t refD = baselineLength(w, u, v);
    const int64_t locD = paths.length(u, v);
    const int64_t loc2 = paths.length(u, v); // cache hit
    const int64_t shD  = shared.length(u, v);
    const int64_t sh2  = shared.length(u, v); // L1 hit
    require(locD == refD && loc2 == refD && shD == refD && sh2 == refD,
            std::string(label) + ": length mismatch for (" + std::to_string(u) + "," + std::to_string(v) + ")");

    const auto& rLoc = paths.route(u, v);
    const auto& rSh  = shared.route(u, v);
    require(rLoc == rSh,
            std::string(label) + ": Paths::route != SharedCaches::route for (" +
            std::to_string(u) + "," + std::to_string(v) + ")");

    if(refD < 0) {
      require(rLoc.empty(), std::string(label) + ": disconnected route must be empty");
      } else if(u == v) {
      require(rLoc.size() == 1u && rLoc[0] == u, std::string(label) + ": same-point route mismatch");
      } else {
      require(rLoc.size() >= 2u && rLoc.front() == u && rLoc.back() == v,
              std::string(label) + ": route endpoints mismatch");
      int64_t sum = 0;
      for(size_t i = 1; i < rLoc.size(); ++i) {
        const int32_t sc = routeStepCm(w, rLoc[i - 1u], rLoc[i]);
        require(sc >= 0, std::string(label) + ": invalid step in reconstructed route");
        sum += int64_t(sc);
        }
      require(sum == refD, std::string(label) + ": summed route length != refD");

      const auto& pfx = Society::SocietyPathsContractAccess::cachedRoutePrefixCm(paths, u, v);
      require(pfx.size() + 1u == rLoc.size() && pfx.back() == refD,
              std::string(label) + ": cachedRoutePrefixCm invariant failed");
      for(size_t i = 1; i < pfx.size(); ++i)
        require(pfx[i] >= pfx[i - 1u], std::string(label) + ": prefixCm not non-decreasing");
      }

    for(double frac : kFractions) {
      const auto ref = baselineLinearSample(w, rLoc, u, frac);
      const auto loc = paths.sample(u, v, frac);
      const auto sh1 = shared.sample(u, v, frac);
      const auto sh2 = shared.sample(u, v, frac);
      require(std::isfinite(loc.at[0]) && std::isfinite(loc.at[1]) && std::isfinite(loc.at[2]),
              std::string(label) + ": non-finite sample coordinates");
      require(sameSample(loc, ref), std::string(label) + ": Paths::sample != linear oracle");
      require(sameSample(sh1, ref), std::string(label) + ": SharedCaches::sample != linear oracle");
      require(sameSample(sh2, ref), std::string(label) + ": SharedCaches::sample L1 != linear oracle");
      }
    }
  }

void testDistanceAndSamplingParity() {
  // 1. Multi-component waynet with freepoints, coincident/zero-length edges, trailing 0-edge, and all-zero route
  {
    std::vector<EdgeSpec> edges;
    addUndirectedEdge(edges, 0u, 1u, 300);
    addUndirectedEdge(edges, 1u, 2u, 0);    // zero-length coincident edge
    addUndirectedEdge(edges, 2u, 3u, 500);
    addUndirectedEdge(edges, 0u, 3u, 1200); // slower shortcut
    addUndirectedEdge(edges, 3u, 4u, 0);    // trailing zero-length coincident edge
    // Component 1: all-zero 3-hop chain (6 - 7 - 8 - 9)
    addUndirectedEdge(edges, 6u, 7u, 0);
    addUndirectedEdge(edges, 7u, 8u, 0);
    addUndirectedEdge(edges, 8u, 9u, 0);
    // Component 2: isolated node 10 + freepoint 11
    auto w = makeSimpleWorld(
      {{0.f, 0.f, 0.f}, {300.f, 10.f, 0.f}, {300.f, 10.f, 0.f}, {800.f, 20.f, 100.f}, {800.f, 20.f, 100.f},
       {310.f, 15.f, 140.f},
       {2000.f, 0.f, 0.f}, {2000.f, 0.f, 0.f}, {2000.f, 0.f, 0.f}, {2000.f, 0.f, 0.f},
       {5000.f, 0.f, 5000.f}, {5100.f, 0.f, 5000.f}},
      edges,
      {Society::NoPoint, Society::NoPoint, Society::NoPoint, Society::NoPoint, Society::NoPoint, 1u,
       Society::NoPoint, Society::NoPoint, Society::NoPoint, Society::NoPoint, Society::NoPoint, 10u});

    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    for(uint32_t u = 0; u < uint32_t(w.points.size()); ++u)
      for(uint32_t v = 0; v < uint32_t(w.points.size()); ++v)
        pairs.emplace_back(u, v);
    verifyWorldPairwiseParity(w, pairs, "coincident-allzero-components");
  }

  // 2. Equal-cost diamonds + shortcut graph
  {
    std::vector<EdgeSpec> edges;
    addUndirectedEdge(edges, 0u, 1u, 500);
    addUndirectedEdge(edges, 0u, 2u, 500);
    addUndirectedEdge(edges, 1u, 3u, 500);
    addUndirectedEdge(edges, 2u, 3u, 500);
    addUndirectedEdge(edges, 3u, 4u, 250);
    addUndirectedEdge(edges, 4u, 5u, 400);
    addUndirectedEdge(edges, 0u, 5u, 150); // shortcut across the whole diamond chain
    auto w = makeSimpleWorld(
      {{0.f, 0.f, 0.f}, {400.f, 300.f, 0.f}, {400.f, -300.f, 0.f},
       {800.f, 0.f, 0.f}, {1050.f, 0.f, 0.f}, {1450.f, 0.f, 0.f}},
      edges);
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    for(uint32_t u = 0; u < uint32_t(w.points.size()); ++u)
      for(uint32_t v = 0; v < uint32_t(w.points.size()); ++v)
        pairs.emplace_back(u, v);
    verifyWorldPairwiseParity(w, pairs, "diamonds-shortcut");
  }

  // 3. 24x24 (576+8 freepoints) 2D spatial grid parity
  {
    auto w = makeSpatialGridWorld(24u, 500.f, true, true, 4411u);
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    std::mt19937 rng(4411u);
    const uint32_t n = uint32_t(w.points.size());
    for(int i = 0; i < 400; ++i)
      pairs.emplace_back(uint32_t(rng() % n), uint32_t(rng() % n));
    // Always include freepoint-to-freepoint & corner-to-corner
    pairs.emplace_back(0u, 24u * 24u - 1u);
    pairs.emplace_back(n - 1u, n - 2u);
    pairs.emplace_back(n - 3u, 0u);
    verifyWorldPairwiseParity(w, pairs, "grid-24x24");
  }

  // 4. 6x6x6 (216-node) 3D spatial grid parity
  {
    auto w = makeGrid3DWorld(6u, 6u, 6u, 450.f, 9912u);
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    std::mt19937 rng(9912u);
    const uint32_t n = uint32_t(w.points.size());
    for(int i = 0; i < 300; ++i)
      pairs.emplace_back(uint32_t(rng() % n), uint32_t(rng() % n));
    pairs.emplace_back(0u, n - 1u);
    pairs.emplace_back(n - 1u, 0u);
    verifyWorldPairwiseParity(w, pairs, "grid-6x6x6");
  }

  // 5. Long > 100-segment route (128 segments + 2 freepoints + embedded 0-length segment)
  {
    constexpr uint32_t Segs = 128;
    const uint32_t wayN = Segs + 1u;
    std::vector<std::array<float, 3>> pos(wayN + 2u);
    std::vector<uint32_t> fpNear(wayN + 2u, Society::NoPoint);
    std::vector<EdgeSpec> edges;
    for(uint32_t i = 0; i < wayN; ++i) {
      if(i == 65u) {
        pos[i] = pos[i - 1u]; // coincident zero-length segment in middle
        } else {
        pos[i] = {float(i) * 200.f, float((i % 7u) * 35u), float((i % 5u) * 60u)};
        }
      if(i > 0u) {
        const int32_t c = (i == 65u) ? 0 : (150 + int32_t((i * 37u) % 250u));
        addUndirectedEdge(edges, i - 1u, i, c);
        }
      }
    pos[wayN]      = {pos[0][0] - 120.f, pos[0][1], pos[0][2]};
    fpNear[wayN]   = 0u;
    pos[wayN + 1u] = {pos[wayN - 1u][0] + 180.f, pos[wayN - 1u][1], pos[wayN - 1u][2]};
    fpNear[wayN + 1u] = wayN - 1u;
    auto w = makeSimpleWorld(pos, edges, fpNear);
    verifyWorldPairwiseParity(w,
      {{0u, wayN - 1u}, {wayN - 1u, 0u}, {wayN, wayN + 1u}, {wayN + 1u, wayN}, {64u, 66u}},
      "long-130seg");
  }

  // 6. OOB / NoPoint / default-constructed Paths{} guards
  {
    auto w = makeSimpleWorld({{0.f, 0.f, 0.f}, {100.f, 0.f, 0.f}}, {{0u, 1u, 100}, {1u, 0u, 100}});
    Society::Paths        p(w);
    Society::SharedCaches c(w);
    Society::Paths        pEmpty;

    require(pEmpty.length(0u, 0u) == -1 && pEmpty.route(0u, 0u).empty(), "empty Paths must fail safely");
    const auto sEmpty = pEmpty.sample(0u, 0u, 0.5);
    require(sEmpty.from == 0u && sEmpty.to == 0u, "empty Paths::sample mismatch");

    for(uint32_t bad : {uint32_t(2), uint32_t(999), Society::NoPoint}) {
      require(p.length(bad, 0u) == -1 && p.length(0u, bad) == -1 && p.length(bad, bad) == -1,
              "Paths::length OOB guard failed");
      require(c.length(bad, 0u) == -1 && c.length(0u, bad) == -1 && c.length(bad, bad) == -1,
              "SharedCaches::length OOB guard failed");
      require(p.route(bad, 0u).empty() && p.route(0u, bad).empty(), "Paths::route OOB guard failed");
      require(c.route(bad, 0u).empty() && c.route(0u, bad).empty(), "SharedCaches::route OOB guard failed");
      const auto sp = p.sample(bad, 0u, 0.5);
      const auto sc = c.sample(bad, 0u, 0.5);
      require(sp.from == bad && sp.to == bad && sc.from == bad && sc.to == bad, "sample OOB guard failed");
      }
  }
  }

// --- Suite 3: A* Pruning Efficiency vs Uninformed Dijkstra ----------------------------------------------------

void testAStarPruningEfficiency() {
  using CA = Society::SocietyPathsContractAccess;

  // 1. 32x32 (1024-node) 8-connected spatial grid
  {
    auto wAStar = makeSpatialGridWorld(32u, 1000.f, false, false, 3232u, true);
    wAStar.computeHeuristicScale();
    require(wAStar.heuristicScale > 0.99, "32x32 grid heuristicScale unexpectedly low");

    auto wDijk = wAStar;
    wDijk.heuristicScale = 0.0;

    Society::Paths        pAStar(wAStar);
    Society::Paths        pDijk(wDijk);
    Society::SharedCaches cAStar(wAStar);

    const std::pair<uint32_t, uint32_t> longQueries[] = {
      {0u, 32u * 32u - 1u},
      {31u, 31u * 32u},
      {32u * 2u + 2u, 32u * 29u + 28u},
      {32u * 16u + 1u, 32u * 16u + 30u},
      {32u * 1u + 15u, 32u * 30u + 16u},
      };

    for(const auto& [u, v] : longQueries) {
      uint64_t aPop = 0, aRel = 0, dPop = 0, dRel = 0, sPop = 0, sRel = 0;
      std::vector<uint32_t> aPath, dPath, sPath;
      const int64_t aDist = CA::searchWithStats(pAStar, u, v, &aPath, aPop, aRel);
      const int64_t dDist = CA::searchWithStats(pDijk, u, v, &dPath, dPop, dRel);
      const int64_t sDist = CA::searchWithStats(cAStar, u, v, &sPath, sPop, sRel);
      require(aDist >= 0 && aDist == dDist && sDist == dDist, "32x32 pruning distance mismatch");
      require(aPath == sPath, "Paths vs SharedCaches searchWithStats path mismatch");
      require(aPop == sPop && aRel == sRel, "Paths vs SharedCaches searchWithStats count mismatch");
      require(aPop * 2u < dPop, "A* must pop < 50% nodes vs uninformed Dijkstra on long 32x32 queries");
      require(aRel * 2u < dRel, "A* must relax < 50% edges vs uninformed Dijkstra on long 32x32 queries");
      }
  }

  // 2. Sparse realistic 4x4 town-mesh waynet parsed via Society::parseWorld()
  {
    constexpr uint32_t Cols         = 4u;
    constexpr uint32_t Rows         = 4u;
    constexpr uint32_t NodesPerTown = 24u;
    const std::string json = buildRealisticWaynetJson(Cols, Rows, NodesPerTown, 2u, 6040u);
    auto wAStar = Society::parseWorld(json);
    require(wAStar.heuristicScale > 0.0, "realistic parsed waynet heuristicScale must be > 0");
    auto wDijk = wAStar;
    wDijk.heuristicScale = 0.0;

    Society::Paths pAStar(wAStar);
    Society::Paths pDijk(wDijk);

    std::vector<std::pair<uint32_t, uint32_t>> queries;
    queries.reserve(16u);
    for(uint32_t k = 0; k < 4u; ++k) {
      const uint32_t offU = (k * 6u) % NodesPerTown;
      const uint32_t offV = (k * 6u + 3u) % NodesPerTown;
      // Middle-row cross-map east-west queries: (0,1)->(3,1) and (0,2)->(3,2)
      queries.emplace_back((1u * Cols + 0u) * NodesPerTown + offU, (1u * Cols + 3u) * NodesPerTown + offV);
      queries.emplace_back((2u * Cols + 0u) * NodesPerTown + offU, (2u * Cols + 3u) * NodesPerTown + offV);
      // Middle-column cross-map north-south queries: (1,0)->(1,3) and (2,0)->(2,3)
      queries.emplace_back((0u * Cols + 1u) * NodesPerTown + offU, (3u * Cols + 1u) * NodesPerTown + offV);
      queries.emplace_back((0u * Cols + 2u) * NodesPerTown + offU, (3u * Cols + 2u) * NodesPerTown + offV);
      }

    uint64_t sumAPop = 0, sumARel = 0, sumDPop = 0, sumDRel = 0;
    for(const auto& [u, v] : queries) {
      uint64_t aPop = 0, aRel = 0, dPop = 0, dRel = 0;
      const int64_t aDist = CA::searchWithStats(pAStar, u, v, nullptr, aPop, aRel);
      const int64_t dDist = CA::searchWithStats(pDijk, u, v, nullptr, dPop, dRel);
      require(aDist >= 0 && aDist == dDist, "parsed waynet A* distance mismatch");
      require(aPop * 2u < dPop && aRel * 2u < dRel,
              "parsed waynet A* per-query pruning < 50% requirement failed");
      sumAPop += aPop;
      sumARel += aRel;
      sumDPop += dPop;
      sumDRel += dRel;
      }
    require(sumAPop * 2u < sumDPop && sumARel * 2u < sumDRel,
            "parsed waynet A* aggregate pruning < 50% requirement failed");
  }
  }

// --- Suite 4: Zero-Alloc Paths{} / Sim Copy & Reference Stability --------------------------------------------

void testZeroAllocAndReferenceStability() {
  auto w = makeSpatialGridWorld(18u, 500.f, true, true, 5150u);
  w.computeHeuristicScale();
  Society::SharedCaches shared(w);

  // 1. Zero-alloc Paths{} and Sim(w, &shared) construction / copy / move
  {
    uint64_t allocCount = 0, allocBytes = 0;
    bool copyEmpty = false;
    {
      ScopedAllocCounter counter(allocCount, allocBytes);
      Society::Paths pEmpty;
      Society::Paths pCopy(pEmpty);
      Society::Paths pAssign;
      pAssign = pCopy;
      Society::Paths pMove(std::move(pAssign));
      Society::Sim   simShared(w, &shared);
      Society::Sim   simCopy(simShared);
      copyEmpty = (simCopy.paths.cached() == 0 && simCopy.paths.searches() == 0);
      (void)pMove;
    }
    require(copyEmpty, "shared-cache Sim copy must keep empty Paths{}");
    if(kCanCountAllocs)
      require(allocCount == 0, "Paths{} / Sim(w, &shared) performed heap allocations: " + std::to_string(allocCount));
  }

  // 2. Steady-state Paths cache hits perform 0 heap allocations
  {
    Society::Paths paths(w);
    std::vector<std::pair<uint32_t, uint32_t>> warmPairs;
    for(uint32_t i = 0; i < 64u; ++i) {
      const uint32_t u = i;
      const uint32_t v = 18u * 18u - 1u - i;
      warmPairs.emplace_back(u, v);
      (void)paths.length(u, v);
      (void)paths.route(u, v);
      (void)paths.sample(u, v, 0.35);
      }

    uint64_t allocCount = 0, allocBytes = 0;
    int64_t  lenAcc     = 0;
    {
      ScopedAllocCounter counter(allocCount, allocBytes);
      for(int round = 0; round < 10; ++round) {
        for(const auto& [u, v] : warmPairs) {
          lenAcc += paths.length(u, v);
          lenAcc += int64_t(paths.route(u, v).size());
          lenAcc += int64_t(paths.sample(u, v, 0.65).from);
          }
        }
    }
    require(lenAcc > 0, "warm steady-state accumulator unexpected");
    if(kCanCountAllocs)
      require(allocCount == 0, "Warmed Paths cache hits allocated on heap: " + std::to_string(allocCount));
  }

  // 3. Paths::route() reference stability across > 64 insertions (RouteSlab block boundaries & FlatU64Map rehashes)
  //    plus Paths copy/move isolation.
  {
    Society::Paths paths(w);
    constexpr size_t RouteCount = 220; // crosses 64, 128, 192 RouteSlab blocks & multiple FlatU64Map rehashes
    struct SavedRef final {
      uint32_t                     u = 0;
      uint32_t                     v = 0;
      const std::vector<uint32_t>* vecPtr  = nullptr;
      const uint32_t*              dataPtr = nullptr;
      std::vector<uint32_t>        expected;
      };
    std::vector<SavedRef> saved;
    saved.reserve(RouteCount);

    for(size_t i = 0; i < RouteCount; ++i) {
      const uint32_t u = uint32_t(i);
      const uint32_t v = uint32_t((i + 100u) % 324u);
      const auto& r    = paths.route(u, v);
      require(r.size() >= 2u, "unexpected empty route in stability test");
      saved.push_back({u, v, &r, r.data(), r});
      }

    for(const auto& s : saved) {
      const auto& rNow = paths.route(s.u, s.v);
      require(&rNow == s.vecPtr, "Paths::route() vector reference invalidated across slab/rehash growth");
      require(rNow.data() == s.dataPtr, "Paths::route() internal buffer moved across slab/rehash growth");
      require(rNow == s.expected, "Paths::route() content mutated across slab/rehash growth");
      }

    // Copy & move isolation
    Society::Paths copyP(paths);
    const size_t origCached   = paths.cached();
    const size_t origSearches = paths.searches();
    for(uint32_t i = 0; i < 80u; ++i) {
      const uint32_t u = uint32_t(i);
      const uint32_t v = uint32_t((i + 200u) % 324u);
      (void)copyP.length(u, v);
      (void)copyP.route(u, v);
      }
    require(paths.cached() == origCached && paths.searches() == origSearches,
            "mutating copied Paths affected source");
    for(const auto& s : saved) {
      const auto& rOrig = paths.route(s.u, s.v);
      const auto& rCopy = copyP.route(s.u, s.v);
      require(&rOrig == s.vecPtr && rOrig == s.expected, "copy mutation corrupted source route");
      require(&rCopy != s.vecPtr && rCopy == s.expected, "copied Paths aliased source RouteSlab");
      }

    Society::Paths movedP(std::move(copyP));
    for(const auto& s : saved)
      require(movedP.route(s.u, s.v) == s.expected, "moved Paths lost routes");
    copyP = paths; // assign into moved-from Paths
    require(copyP.route(saved[0].u, saved[0].v) == saved[0].expected, "copy-assign to moved-from Paths failed");
  }
  }

// --- Suite 5: Multi-Threaded SharedCaches Concurrency & 64-Shard Distribution --------------------------------

void testSharedCachesConcurrencyAndSharding() {
  using CA = Society::SocietyPathsContractAccess;
  require(CA::lengthShardCount() == 64u && CA::routeShardCount() == 64u, "SharedCaches must have 64 shards");

  auto w = makeSpatialGridWorld(32u, 500.f, true, true, 7331u);
  w.computeHeuristicScale();
  const uint32_t n = uint32_t(w.points.size());

  // Collect ~700 spread pairs plus >= 150 pairs all targeting one single route shard (shard 7)
  // to force concurrent rehashes and >2 RouteSlab blocks in the same shard under 8 threads.
  std::vector<std::pair<uint32_t, uint32_t>> pairs;
  pairs.reserve(900u);
  for(uint32_t i = 0; i < 700u; ++i) {
    const uint32_t u = (i * 17u) % n;
    const uint32_t v = (i * 97u + 31u) % n;
    if(u != v)
      pairs.emplace_back(u, v);
    }

  constexpr size_t TargetShard = 7u;
  size_t sameShardAdded = 0;
  for(uint32_t u = 0; u < n && sameShardAdded < 200u; ++u) {
    for(uint32_t v = u + 1u; v < n && sameShardAdded < 200u; v += 13u) {
      if(CA::routeShardIndex(u, v) == TargetShard) {
        const std::pair<uint32_t, uint32_t> cand{u, v};
        if(std::find(pairs.begin(), pairs.end(), cand) == pairs.end()) {
          pairs.push_back(cand);
          ++sameShardAdded;
          }
        }
      }
    }
  require(sameShardAdded >= 140u, "failed to gather enough same-shard pairs");

  // Single-threaded oracle results
  Society::Paths oraclePaths(w);
  struct OracleEntry final {
    int64_t               dist = -1;
    std::vector<uint32_t> route;
    Society::Paths::Sample sampleMid{};
    };
  std::vector<OracleEntry> oracle(pairs.size());
  for(size_t i = 0; i < pairs.size(); ++i) {
    const auto [u, v] = pairs[i];
    oracle[i].dist      = oraclePaths.length(u, v);
    oracle[i].route     = oraclePaths.route(u, v);
    oracle[i].sampleMid = oraclePaths.sample(u, v, 0.42);
    }

  Society::SharedCaches shared(w);
  constexpr uint32_t ThreadCount = 8u;
  std::atomic<uint32_t> ready{0u};
  std::atomic<bool>     go{false};
  std::atomic<uint32_t> failures{0u};
  std::mutex            errMu;
  std::string           firstErr;

  const auto recordErr = [&](const std::string& msg) {
    failures.fetch_add(1u, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(errMu);
    if(firstErr.empty())
      firstErr = msg;
    };

  std::vector<std::thread> workers;
  workers.reserve(ThreadCount);
  for(uint32_t tid = 0; tid < ThreadCount; ++tid) {
    workers.emplace_back([&, tid]() {
      std::vector<size_t> order(pairs.size());
      for(size_t i = 0; i < pairs.size(); ++i)
        order[i] = i;
      std::mt19937 rng(9001u + tid * 131u);
      std::shuffle(order.begin(), order.end(), rng);

      ready.fetch_add(1u, std::memory_order_release);
      while(!go.load(std::memory_order_acquire))
        std::this_thread::yield();

      // Hold references to routes returned earlier while triggering concurrent same-shard inserts/rehashes
      std::vector<std::pair<size_t, const std::vector<uint32_t>*>> heldRefs;
      heldRefs.reserve(64u);

      for(int pass = 0; pass < 2; ++pass) {
        for(size_t step = 0; step < order.size(); ++step) {
          const size_t idx  = order[step];
          const auto [u, v] = pairs[idx];
          const int64_t d   = shared.length(u, v);
          if(d != oracle[idx].dist) {
            recordErr("thread length mismatch at idx=" + std::to_string(idx));
            return;
            }
          const auto& r = shared.route(u, v);
          if(r != oracle[idx].route) {
            recordErr("thread route mismatch at idx=" + std::to_string(idx));
            return;
            }
          if(heldRefs.size() < 64u && (step % 11u) == 0u)
            heldRefs.emplace_back(idx, &r);
          const auto s = shared.sample(u, v, 0.42);
          if(!sameSample(s, oracle[idx].sampleMid)) {
            recordErr("thread sample mismatch at idx=" + std::to_string(idx));
            return;
            }
          }
        for(const auto& [idx, rPtr] : heldRefs) {
          if(*rPtr != oracle[idx].route) {
            recordErr("held SharedCaches::route reference invalidated under concurrency");
            return;
            }
          }
        }
      });
    }

  while(ready.load(std::memory_order_acquire) < ThreadCount)
    std::this_thread::yield();
  go.store(true, std::memory_order_release);
  for(auto& th : workers)
    th.join();

  require(failures.load() == 0u, "SharedCaches concurrency failure: " + firstErr);
  require(CA::routeSlabBlocks(shared, TargetShard) >= 3u,
          "TargetShard did not grow >= 3 RouteSlab blocks under concurrency");

  size_t nonEmptyLenShards   = 0;
  size_t nonEmptyRouteShards = 0;
  for(size_t s = 0; s < 64u; ++s) {
    if(CA::lengthShardSize(shared, s) > 0u)
      ++nonEmptyLenShards;
    if(CA::routeShardSize(shared, s) > 0u)
      ++nonEmptyRouteShards;
    }
  require(nonEmptyLenShards >= 48u && nonEmptyRouteShards >= 48u,
          "64-shard spread too narrow: len=" + std::to_string(nonEmptyLenShards) +
          " route=" + std::to_string(nonEmptyRouteShards));
  std::printf("SharedCaches 8-thread concurrency: %zu pairs, lenShards=%zu/64, routeShards=%zu/64, shard7Blocks=%zu\n",
              pairs.size(), nonEmptyLenShards, nonEmptyRouteShards, CA::routeSlabBlocks(shared, TargetShard));
  }

// --- Suite 6: Paired Release A/B/B/A Microbenchmarks ----------------------------------------------------------

// Exact pre-#2954 reusable stamped Dijkstra scratch (mirrors HEAD Paths::search / SharedCaches::search).
struct BaselineDijkstraScratch final {
  std::vector<uint32_t>                     previous, stamp;
  std::vector<int64_t>                      dist;
  std::vector<std::pair<int64_t, uint32_t>> heap;
  uint32_t                                  round = 0;

  void prepare(size_t n) {
    if(stamp.size() != n) {
      previous.assign(n, Society::NoPoint);
      dist.assign(n, 0);
      stamp.assign(n, 0u);
      round = 0;
      }
    }
  };

int64_t runBaselineStampedDijkstra(const Society::World& w, BaselineDijkstraScratch& sc,
                                   uint32_t from, uint32_t to, std::vector<uint32_t>* points = nullptr) {
  const size_t n = w.points.size();
  if(from >= n || to >= n)
    return -1;
  sc.prepare(n);
  if(++sc.round == 0u) {
    std::fill(sc.stamp.begin(), sc.stamp.end(), 0u);
    sc.round = 1u;
    }
  const auto later = [](const std::pair<int64_t, uint32_t>& x, const std::pair<int64_t, uint32_t>& y) {
    return x > y;
    };
  sc.heap.clear();
  sc.dist[from]     = 0;
  sc.stamp[from]    = sc.round;
  sc.previous[from] = Society::NoPoint;
  sc.heap.emplace_back(0, from);
  while(!sc.heap.empty()) {
    std::pop_heap(sc.heap.begin(), sc.heap.end(), later);
    const auto [d, u] = sc.heap.back();
    sc.heap.pop_back();
    if(d != sc.dist[u])
      continue;
    if(u == to) {
      if(points != nullptr) {
        points->clear();
        for(uint32_t q = to; q != Society::NoPoint; q = sc.previous[q])
          points->push_back(q);
        std::reverse(points->begin(), points->end());
        }
      return d;
      }
    for(uint32_t k = w.edgeBegin[u]; k < w.edgeBegin[u + 1u]; ++k) {
      const uint32_t v  = w.edgeTo[k];
      const int64_t  nd = d + int64_t(w.edgeCm[k]);
      if(sc.stamp[v] != sc.round || nd < sc.dist[v]) {
        sc.stamp[v]    = sc.round;
        sc.dist[v]     = nd;
        sc.previous[v] = u;
        sc.heap.emplace_back(nd, v);
        std::push_heap(sc.heap.begin(), sc.heap.end(), later);
        }
      }
    }
  return -1;
  }

// Baseline pre-#2954 SharedCaches: exact mirror of HEAD's single shared_mutex + node-allocated std::unordered_map
// + unique_ptr<CachedRoute> + thread_local L1 slots (LenSlot 8192 / RouteSlot 2048) + uninformed Dijkstra.
class BaselineSharedCaches final {
  public:
    explicit BaselineSharedCaches(const Society::World& w) : world(&w) {
      static std::atomic<uint64_t> nextCacheId{1};
      cacheId = nextCacheId.fetch_add(1u, std::memory_order_relaxed);
      }

    struct CachedRoute final {
      std::vector<uint32_t> points;
      std::vector<int32_t>  stepCm;
      };

    int64_t search(uint32_t from, uint32_t to, std::vector<uint32_t>* points = nullptr) const {
      thread_local BaselineDijkstraScratch sc;
      return runBaselineStampedDijkstra(*world, sc, from, to, points);
      }

    int64_t length(uint32_t from, uint32_t to) {
      const size_t n = world->points.size();
      if(from >= n || to >= n)
        return -1;
      if(from == to)
        return 0;
      const auto& p    = world->points;
      const uint32_t a = p.graph[from], b = p.graph[to];
      if(p.component[from] != p.component[to])
        return -1;
      const int64_t ends = int64_t(p.graphCm[from]) + p.graphCm[to];
      if(a == b)
        return ends;
      const uint64_t key = a < b ? ((uint64_t(a) << 32) | b) : ((uint64_t(b) << 32) | a);
      struct LenSlot final { uint64_t owner = 0, key = 0; int64_t dist = 0; };
      constexpr size_t L1Size = 8192u;
      thread_local std::vector<LenSlot> l1;
      if(l1.empty())
        l1.resize(L1Size);
      const size_t slot = size_t((key * 0x9e3779b97f4a7c15ull) >> 51) & (L1Size - 1u);
      if(l1[slot].owner == cacheId && l1[slot].key == key)
        return l1[slot].dist < 0 ? -1 : ends + l1[slot].dist;
      {
        std::shared_lock lk(lengthMu);
        if(auto it = lengthCache.find(key); it != lengthCache.end()) {
          l1[slot] = {cacheId, key, it->second};
          return it->second < 0 ? -1 : ends + it->second;
          }
      }
      const int64_t d = search(a, b);
      {
        std::unique_lock lk(lengthMu);
        lengthCache.emplace(key, d);
      }
      l1[slot] = {cacheId, key, d};
      return d < 0 ? -1 : ends + d;
      }

    const CachedRoute& routeEntry(uint32_t from, uint32_t to) {
      static const CachedRoute emptyRoute{};
      const size_t n = world->points.size();
      if(from >= n || to >= n)
        return emptyRoute;
      const uint64_t key = (uint64_t(from) << 32) | to;
      struct RouteSlot final { uint64_t owner = 0, key = 0; const CachedRoute* entry = nullptr; };
      constexpr size_t L1Size = 2048u;
      thread_local std::vector<RouteSlot> l1;
      if(l1.empty())
        l1.resize(L1Size);
      const size_t slot = size_t((key * 0x9e3779b97f4a7c15ull) >> 53) & (L1Size - 1u);
      if(l1[slot].owner == cacheId && l1[slot].key == key)
        return *l1[slot].entry;
      {
        std::shared_lock lk(routeMu);
        if(auto it = routeCache.find(key); it != routeCache.end()) {
          l1[slot] = {cacheId, key, it->second.get()};
          return *it->second;
          }
      }
      auto built = std::make_unique<CachedRoute>();
      auto& vec  = built->points;
      const auto& p = world->points;
      if(from == to) {
        vec.push_back(from);
        } else if(p.component[from] == p.component[to]) {
        vec.push_back(from);
        const uint32_t a = p.graph[from], b = p.graph[to];
        if(a != b) {
          thread_local std::vector<uint32_t> walk;
          walk.clear();
          if(search(a, b, &walk) >= 0) {
            for(auto q : walk)
              if(q != vec.back())
                vec.push_back(q);
            } else {
            vec.clear();
            }
          } else if(a != from) {
          vec.push_back(a);
          }
        if(!vec.empty() && vec.back() != to)
          vec.push_back(to);
        if(vec.size() >= 2u) {
          built->stepCm.reserve(vec.size() - 1u);
          for(size_t i = 1; i < vec.size(); ++i)
            built->stepCm.push_back(routeStepCm(*world, vec[i - 1u], vec[i]));
          }
        }
      std::unique_lock lk(routeMu);
      auto [it, ins] = routeCache.emplace(key, std::move(built));
      (void)ins;
      l1[slot] = {cacheId, key, it->second.get()};
      return *it->second;
      }

    const std::vector<uint32_t>& route(uint32_t from, uint32_t to) {
      return routeEntry(from, to).points;
      }

  private:
    const Society::World*                                        world = nullptr;
    uint64_t                                                     cacheId = 0;
    std::shared_mutex                                            lengthMu;
    std::unordered_map<uint64_t, int64_t>                        lengthCache;
    std::shared_mutex                                            routeMu;
    std::unordered_map<uint64_t, std::unique_ptr<CachedRoute>>   routeCache;
  };

void benchmarkSearchAStar4VsBaseline() {
  using Clock = std::chrono::steady_clock;
  using CA    = Society::SocietyPathsContractAccess;
  const auto ms = [](Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
    };

  auto w = makeSpatialGridWorld(32u, 1000.f, false, false, 8801u, true);
  w.computeHeuristicScale();

  std::vector<std::pair<uint32_t, uint32_t>> queries;
  queries.reserve(256u);
  std::mt19937 rng(8801u);
  for(int i = 0; i < 256; ++i) {
    const uint32_t x0 = uint32_t(rng() % 8u);
    const uint32_t y0 = uint32_t(rng() % 8u);
    const uint32_t x1 = 24u + uint32_t(rng() % 8u);
    const uint32_t y1 = 24u + uint32_t(rng() % 8u);
    queries.emplace_back(y0 * 32u + x0, y1 * 32u + x1);
    }

  Society::Paths paths(w);
  BaselineDijkstraScratch baseSc;
  baseSc.prepare(w.points.size());
  baseSc.heap.reserve(w.points.size());

  const auto runAStar = [&](int64_t& sum) {
    sum = 0;
    uint64_t pop = 0, rel = 0;
    const auto t0 = Clock::now();
    for(const auto& [u, v] : queries)
      sum += CA::searchWithStats(paths, u, v, nullptr, pop, rel);
    const auto t1 = Clock::now();
    return ms(t0, t1);
    };

  const auto runBase = [&](int64_t& sum) {
    sum = 0;
    const auto t0 = Clock::now();
    for(const auto& [u, v] : queries)
      sum += runBaselineStampedDijkstra(w, baseSc, u, v, nullptr);
    const auto t1 = Clock::now();
    return ms(t0, t1);
    };

  int64_t sumA = 0, sumB = 0;
  (void)runAStar(sumA);
  (void)runBase(sumB);
  require(sumA == sumB, "search benchmark warmup checksum mismatch");

#if defined(NDEBUG) && !GOTHIC_SOCIETY_PATHS_HAS_ASAN
  constexpr int Pairs = 3;
#else
  constexpr int Pairs = 1;
#endif
  std::vector<double> aMs, bMs;
  for(int p = 0; p < Pairs; ++p) {
    aMs.push_back(runAStar(sumA));
    bMs.push_back(runBase(sumB));
    require(sumA == sumB, "search benchmark A/B checksum mismatch");
    bMs.push_back(runBase(sumB));
    aMs.push_back(runAStar(sumA));
    require(sumA == sumB, "search benchmark B/A checksum mismatch");
    }
  std::sort(aMs.begin(), aMs.end());
  std::sort(bMs.begin(), bMs.end());
  const double aMed    = aMs[aMs.size() / 2u];
  const double bMed    = bMs[bMs.size() / 2u];
  const double speedup = bMed / std::max(0.001, aMed);

  std::printf("A*+4-ary heap vs Binary-heap Dijkstra (1024-node grid, %zu queries):\n"
              "  A* + 4-ary heap: median %.2f ms\n"
              "  Baseline Dijk:   median %.2f ms\n"
              "  Speedup:         %.2fx\n",
              queries.size(), aMed, bMed, speedup);

#if defined(NDEBUG) && !GOTHIC_SOCIETY_PATHS_HAS_ASAN
  require(speedup > 1.0, "A* + 4-ary heap must be faster than baseline Dijkstra in Release");
#endif
  }

void benchmarkSharedCaches8Threads() {
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
    };

  auto w = makeSpatialGridWorld(24u, 500.f, true, false, 7744u);
  w.computeHeuristicScale();
  const uint32_t n = uint32_t(w.points.size());

  // 2000 distinct pairs (cold misses + repeated hot shard/L1 reads across 8 threads)
  std::vector<std::pair<uint32_t, uint32_t>> pairs;
  pairs.reserve(2000u);
  for(uint32_t i = 0; i < 2000u; ++i) {
    const uint32_t u = (i * 19u) % n;
    const uint32_t v = (i * 101u + 17u + (i / n) * 37u) % n;
    pairs.emplace_back(u, v);
    }

  constexpr uint32_t Threads = 8u;
  const auto runSharded = [&](int64_t& checksum) {
    Society::SharedCaches shared(w);
    std::atomic<int64_t> total{0};
    std::vector<std::thread> workers;
    workers.reserve(Threads);
    const auto t0 = Clock::now();
    for(uint32_t tid = 0; tid < Threads; ++tid) {
      workers.emplace_back([&, tid]() {
        int64_t local = 0;
        for(int rep = 0; rep < 3; ++rep) {
          for(size_t i = 0; i < pairs.size(); ++i) {
            const size_t idx = (i + size_t(tid) * 193u) % pairs.size();
            const auto [u, v] = pairs[idx];
            local += shared.length(u, v);
            local += int64_t(shared.route(u, v).size());
            }
          }
        total.fetch_add(local, std::memory_order_relaxed);
        });
      }
    for(auto& th : workers)
      th.join();
    const auto t1 = Clock::now();
    checksum = total.load();
    return ms(t0, t1);
    };

  const auto runBaseline = [&](int64_t& checksum) {
    BaselineSharedCaches base(w);
    std::atomic<int64_t> total{0};
    std::vector<std::thread> workers;
    workers.reserve(Threads);
    const auto t0 = Clock::now();
    for(uint32_t tid = 0; tid < Threads; ++tid) {
      workers.emplace_back([&, tid]() {
        int64_t local = 0;
        for(int rep = 0; rep < 3; ++rep) {
          for(size_t i = 0; i < pairs.size(); ++i) {
            const size_t idx = (i + size_t(tid) * 193u) % pairs.size();
            const auto [u, v] = pairs[idx];
            local += base.length(u, v);
            local += int64_t(base.route(u, v).size());
            }
          }
        total.fetch_add(local, std::memory_order_relaxed);
        });
      }
    for(auto& th : workers)
      th.join();
    const auto t1 = Clock::now();
    checksum = total.load();
    return ms(t0, t1);
    };

  int64_t sumA = 0, sumB = 0;
  (void)runSharded(sumA);
  (void)runBaseline(sumB);
  require(sumA == sumB, "8-thread SharedCaches benchmark warmup checksum mismatch");

#if defined(NDEBUG) && !GOTHIC_SOCIETY_PATHS_HAS_ASAN
  constexpr int Pairs = 3;
#else
  constexpr int Pairs = 1;
#endif
  std::vector<double> aMs, bMs;
  for(int p = 0; p < Pairs; ++p) {
    aMs.push_back(runSharded(sumA));
    bMs.push_back(runBaseline(sumB));
    require(sumA == sumB, "8-thread SharedCaches benchmark A/B checksum mismatch");
    bMs.push_back(runBaseline(sumB));
    aMs.push_back(runSharded(sumA));
    require(sumA == sumB, "8-thread SharedCaches benchmark B/A checksum mismatch");
    }
  std::sort(aMs.begin(), aMs.end());
  std::sort(bMs.begin(), bMs.end());
  const double aMed    = aMs[aMs.size() / 2u];
  const double bMed    = bMs[bMs.size() / 2u];
  const double speedup = bMed / std::max(0.001, aMed);

  std::printf("SharedCaches 64-shard flat vs single-mutex unordered_map (8 threads, %zu pairs x4):\n"
              "  64-shard flat:   median %.2f ms\n"
              "  Single-mutex:    median %.2f ms\n"
              "  Speedup:         %.2fx\n",
              pairs.size(), aMed, bMed, speedup);

#if defined(NDEBUG) && !GOTHIC_SOCIETY_PATHS_HAS_ASAN
  require(speedup > 1.0, "64-shard SharedCaches must be faster than single-mutex baseline in Release");
#endif
  }

void benchmarkSamplePrefixSumVsLinearScan() {
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
    };

  constexpr uint32_t Segs = 128u;
  const uint32_t n        = Segs + 1u;
  std::vector<std::array<float, 3>> pos(n);
  std::vector<EdgeSpec> edges;
  for(uint32_t i = 0; i < n; ++i) {
    pos[i] = {float(i) * 200.f, float((i % 5u) * 20u), float((i % 3u) * 40u)};
    if(i > 0u)
      addUndirectedEdge(edges, i - 1u, i, 200 + int32_t((i * 17u) % 100u));
    }
  auto w = makeSimpleWorld(pos, edges);
  w.computeHeuristicScale();

  Society::Paths paths(w);
  const auto& rVec = paths.route(0u, Segs);
  require(rVec.size() == size_t(Segs) + 1u, "128-segment route size unexpected");

  // Precompute linear-scan baseline stepCm table + totalCm (matching pre-#2954 sampleCachedRoute)
  std::vector<int32_t> stepCm(Segs);
  int64_t totalCm = 0;
  for(uint32_t i = 0; i < Segs; ++i) {
    stepCm[i] = routeStepCm(w, rVec[i], rVec[i + 1u]);
    totalCm += int64_t(stepCm[i]);
    }
  std::unordered_map<uint64_t, std::vector<int32_t>> baseMap;
  baseMap[(uint64_t(0u) << 32) | Segs] = stepCm;

  const auto baselineSampleLookup = [&](uint32_t from, uint32_t to, double fraction) -> Society::Paths::Sample {
    const auto it = baseMap.find((uint64_t(from) << 32) | to);
    const auto& steps = it->second;
    double left = std::clamp(fraction, 0.0, 1.0) * double(totalCm);
    for(size_t i = 0; i < steps.size(); ++i) {
      const double l = double(steps[i]);
      if(left <= l || i + 1u == steps.size()) {
        const double f = l > 0.0 ? std::clamp(left / l, 0.0, 1.0) : 1.0;
        const auto& a  = w.points.pos[rVec[i]];
        const auto& b  = w.points.pos[rVec[i + 1u]];
        return {{float(a[0] + (b[0] - a[0]) * f),
                 float(a[1] + (b[1] - a[1]) * f),
                 float(a[2] + (b[2] - a[2]) * f)},
                rVec[i], rVec[i + 1u]};
        }
      left -= l;
      }
    return {w.points.pos[to], to, to};
    };

  // Sweep fractions strictly in (0, 1]
  constexpr size_t Samples = 200000u;
  std::vector<double> fracs(Samples);
  for(size_t i = 0; i < Samples; ++i)
    fracs[i] = double((i % 1024u) + 1u) / 1024.0;

  const auto runPrefix = [&](uint64_t& checksum) {
    uint64_t acc = 0;
    const auto t0 = Clock::now();
    for(double f : fracs) {
      const auto s = paths.sample(0u, Segs, f);
      acc = (acc * 131u) ^ uint64_t(s.from) ^ (uint64_t(s.to) << 16) ^ uint64_t(std::llround(double(s.at[0])));
      }
    const auto t1 = Clock::now();
    checksum = acc;
    return ms(t0, t1);
    };

  const auto runLinear = [&](uint64_t& checksum) {
    uint64_t acc = 0;
    const auto t0 = Clock::now();
    for(double f : fracs) {
      const auto s = baselineSampleLookup(0u, Segs, f);
      acc = (acc * 131u) ^ uint64_t(s.from) ^ (uint64_t(s.to) << 16) ^ uint64_t(std::llround(double(s.at[0])));
      }
    const auto t1 = Clock::now();
    checksum = acc;
    return ms(t0, t1);
    };

  uint64_t sumA = 0, sumB = 0;
  (void)runPrefix(sumA);
  (void)runLinear(sumB);
  require(sumA == sumB, "sampleCachedRoute benchmark warmup checksum mismatch");

#if defined(NDEBUG) && !GOTHIC_SOCIETY_PATHS_HAS_ASAN
  constexpr int Pairs = 3;
#else
  constexpr int Pairs = 1;
#endif
  std::vector<double> aMs, bMs;
  for(int p = 0; p < Pairs; ++p) {
    aMs.push_back(runPrefix(sumA));
    bMs.push_back(runLinear(sumB));
    require(sumA == sumB, "sampleCachedRoute benchmark A/B checksum mismatch");
    bMs.push_back(runLinear(sumB));
    aMs.push_back(runPrefix(sumA));
    require(sumA == sumB, "sampleCachedRoute benchmark B/A checksum mismatch");
    }
  std::sort(aMs.begin(), aMs.end());
  std::sort(bMs.begin(), bMs.end());
  const double aMed    = aMs[aMs.size() / 2u];
  const double bMed    = bMs[bMs.size() / 2u];
  const double speedup = bMed / std::max(0.001, aMed);

  std::printf("sampleCachedRoute prefixCm+lower_bound vs linear scan (128 segs, %zu calls in (0, 1]):\n"
              "  prefixCm+lower_bound: median %.2f ms\n"
              "  Linear scan:          median %.2f ms\n"
              "  Speedup:              %.2fx\n",
              Samples, aMed, bMed, speedup);

#if defined(NDEBUG) && !GOTHIC_SOCIETY_PATHS_HAS_ASAN
  require(speedup > 1.0, "prefixCm+lower_bound must be faster than linear scan in Release");
#endif
  }

} // namespace

int main() {
  try {
    testHeuristicScaleAndAdmissibility();
    testDistanceAndSamplingParity();
    testAStarPruningEfficiency();
    testZeroAllocAndReferenceStability();
    testSharedCachesConcurrencyAndSharding();
    benchmarkSearchAStar4VsBaseline();
    benchmarkSharedCaches8Threads();
    benchmarkSamplePrefixSumVsLinearScan();
    std::printf("Society Paths contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "EXCEPTION: %s\n", e.what());
    return 1;
    }
  }
