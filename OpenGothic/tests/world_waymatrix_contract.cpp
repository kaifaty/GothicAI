// Headless contract test, bit-exact parity audit, and paired 1k/5k/10k CI
// before/after benchmark for WayMatrix & WayPath (O((V+E) log V) edge
// resolution, WpKdNode KD-tree for findWayPoint, NextPointEntry X-slab binary
// search for findNextPoint, lower_bound deadPoint, pathScratch + reserve()
// single-alloc wayTo, and probeCpuBytes; zero Gothic II files, zero GPU/window).

#include "commandline.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/aiqueue.h"
#include "world/fplock.h"
#include "world/waymatrix.h"
#include "world/waypath.h"
#include "world/waypoint.h"
#include "world/world.h"
#include "worldchunks.h"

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
  using NextPointEntry = WayMatrix::NextPointEntry;
  using WayEdge        = WayMatrix::WayEdge;
  using FpIndex        = WayMatrix::FpIndex;

  static constexpr uint32_t InvalidIdx = WayMatrix::InvalidIdx;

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
  static const std::vector<const WayPoint*>& pathScratch(const WayMatrix& m) noexcept { return m.pathScratch; }
  static const std::vector<const WayPoint*>& stk(const WayMatrix& m, size_t idx) noexcept { return m.stk[idx]; }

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
      + m.pathScratch.capacity() * sizeof(m.pathScratch[0]);
    for(const auto* list : {&m.wayPoints, &m.freePoints, &m.startPoints}) {
      bytes += list->capacity() * sizeof((*list)[0]);
      for(const auto& point : *list)
        bytes += point.connections().capacity() * sizeof(point.connections()[0]);
      }
    for(const auto& index : m.fpIndex)
      bytes += index.index.capacity() * sizeof(index.index[0]);
    for(const auto& list : m.stk)
      bytes += list.capacity() * sizeof(list[0]);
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

    m.pathGen++;
    if(m.pathGen == 1) {
      for(const auto& i : m.wayPoints)
        i.pathGen = 0;
      }

    std::vector<const WayPoint*>* front = &m.stk[0];
    std::vector<const WayPoint*>* back  = &m.stk[1];
    m.stk[0].clear();
    m.stk[1].clear();

    end.pathLen = 0;
    end.pathGen = m.pathGen;
    front->push_back(&end);

    while(!front->empty()) {
      bool done = true;
      for(size_t i = 0; i < beginSz; ++i) {
        if(begin[i]->pathGen != m.pathGen) {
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
          if(w.pathGen != m.pathGen || w.pathLen > l1) {
            w.pathLen = l1;
            w.pathGen = m.pathGen;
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
        if(i.point->pathGen == m.pathGen && i.point->pathLen + i.len <= l0 && i.point->pathLen < l1) {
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
  };

namespace {

using Clock = std::chrono::steady_clock;

static_assert(sizeof(WayMatrixContract::WpKdNode) == 16,
              "WayMatrix::WpKdNode must remain 16 bytes");
static_assert(std::is_trivially_copyable_v<WayMatrixContract::WpKdNode>,
              "WayMatrix::WpKdNode must be trivially copyable");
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

  const auto&     wps    = WayMatrixContract::wayPoints(m);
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

  // Adding a freepoint after buildIndex() clears freePointsByName so pointers can never dangle.
  m.addFreePoint({500.f, 0.f, 500.f}, {0.f, 0.f, 1.f}, "FP_BENCH_C");
  CHECK(WayMatrixContract::freePointsByName(m).empty());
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
  {
    asset::WayNet net = makeGridWayNet(10, 10, 200.f);
    WayMatrix     m(world, net);
    m.buildIndex();
    const auto& wps = WayMatrixContract::wayPoints(m);
    for(size_t s : {size_t(0), size_t(13), size_t(45), size_t(82)}) {
      for(size_t e : {size_t(99), size_t(55), size_t(7), size_t(70)}) {
        const WayPoint* begPtr = &wps[s];
        checkWayPathEqual(world, m, &begPtr, 1, wps[s].position(), wps[e], "wayto_grid_ties");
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
void runPairedBenchmarks(World& world) {
  for(const size_t n : {size_t(1000), size_t(5000), size_t(10000)}) {
    const size_t warmup = (n <= 1000) ? 3u : 2u;
    const size_t rounds = (n <= 1000) ? 15u : ((n <= 5000) ? 9u : 7u);

    // Build grid-like connected graph + extra random edges so ctor, queries, and wayTo all run on realistic N.
    const size_t  side   = (n == 1000) ? 25u : ((n == 5000) ? 50u : 100u);
    const size_t  cols   = n / side;
    asset::WayNet net    = makeGridWayNet(side, cols, 220.f);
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
        runPairedBenchmarks(*world);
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
