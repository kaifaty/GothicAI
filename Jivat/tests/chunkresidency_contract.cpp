// Headless CPU-only contract test, white-box invariant audit, 1-to-1 parity vs
// verbatim BaselineChunkResidency (std::map + TextureLookAhead::Velocity + full scan),
// re-entrant listener & exception-safety contract, global operator new zero-alloc
// invariants, and paired A/B/B/A microbenchmarks for ChunkResidency:
//   - Flat open-addressed SplitMix64 ChunkIndex (16 B/slot, <0.50 load, first-wins duplicates)
//   - Compact 32 B ChunkGeom + hasGeometry cache & 1-Lipschitz O(1) update() fast path
//   - Zero-alloc re-entrant ListenerList<Fn> replacing per-frame std::map deep copies
//   - Power-of-2 RingBuffer<T> eliminating std::deque churn in velocity & transition windows
// (zero Gothic II assets, zero GPU/window, platform-layer only).

#include "world/chunkresidency.h"

#include <Tempest/Vec>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_CR_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_CR_HAS_ASAN 1
#  else
#    define GOTHIC_CR_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_CR_HAS_ASAN 0
#endif

namespace {

constexpr bool kAllocCountingEnabled = (GOTHIC_CR_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_CR_HAS_ASAN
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
  void* p = nullptr;
#if defined(_WIN32)
  p = _aligned_malloc(size, align);
#else
  const std::size_t rounded = ((size + align - 1u) / align) * align;
  p = std::aligned_alloc(align, rounded);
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

void trackedFree(void* p) noexcept { std::free(p); }

void trackedAlignedFree(void* p) noexcept {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
  }
#endif

struct ScopedAllocCounter final {
  bool     prevActive = false;
  uint64_t prevCount  = 0;
  uint64_t prevBytes  = 0;

  ScopedAllocCounter() noexcept {
    prevActive = g_allocTracker.active;
    prevCount  = g_allocTracker.count;
    prevBytes  = g_allocTracker.bytes;
    g_allocTracker.active = true;
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = prevActive;
    g_allocTracker.count  = prevCount;
    g_allocTracker.bytes  = prevBytes;
    }

  uint64_t count() const noexcept { return g_allocTracker.count; }
  uint64_t bytes() const noexcept { return g_allocTracker.bytes; }
  };

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

using Clock = ChunkResidency::Clock;

bool floatBitsEqual(float a, float b) noexcept {
  if(std::isnan(a) && std::isnan(b))
    return true;
  uint32_t ua = 0, ub = 0;
  std::memcpy(&ua, &a, sizeof(ua));
  std::memcpy(&ub, &b, sizeof(ub));
  return ua == ub;
  }

bool vec3Equal(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) && floatBitsEqual(a.z, b.z);
  }

bool doubleNearOrNan(double a, double b, double tol = 1.e-9) noexcept {
  if(std::isnan(a) && std::isnan(b))
    return true;
  if(std::isinf(a) && std::isinf(b) && ((a > 0) == (b > 0)))
    return true;
  return std::abs(a - b) <= tol * std::max(1.0, std::max(std::abs(a), std::abs(b)));
  }

} // namespace

#if !GOTHIC_CR_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }

void operator delete(void* p) noexcept { trackedFree(p); }
void operator delete[](void* p) noexcept { trackedFree(p); }
void operator delete(void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete[](void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
#endif

// White-box invariant access via `friend struct ChunkResidencyContractAccess;`.
struct ChunkResidencyContractAccess final {
  static_assert(sizeof(ChunkResidency::IndexSlot) == 16, "IndexSlot must be 16 bytes");
  static_assert(sizeof(ChunkResidency::ChunkGeom) == 32, "ChunkGeom must be 32 bytes");

  static void verifyInvariants(const ChunkResidency& r, const char* ctx) {
    const size_t n = r.chunks.entries.size();
    CHECK(r.states.size() == n);
    CHECK(r.geoms.size() == n);
    CHECK(r.hasGeometry.size() == n);
    if(n == 0u) {
      CHECK(r.indexSlots.empty());
      } else {
      const size_t cap = r.indexSlots.size();
      CHECK(cap >= 16u && (cap & (cap - 1u)) == 0u);
      size_t occupied = 0u;
      for(const auto& slot : r.indexSlots) {
        if(slot.value != size_t(-1)) {
          CHECK(slot.value < n);
          ++occupied;
          }
        }
      CHECK(occupied * 2u < cap);
      }

    // Listener lists must be compacted when not dispatching.
    CHECK(r.listeners.dispatchDepth == 0u && !r.listeners.needsCompact);
    CHECK(r.listeners.entries.size() == r.listeners.activeCount);
    CHECK(r.focusListeners.dispatchDepth == 0u && !r.focusListeners.needsCompact);
    CHECK(r.focusListeners.entries.size() == r.focusListeners.activeCount);
    CHECK(r.viewListeners.dispatchDepth == 0u && !r.viewListeners.needsCompact);
    CHECK(r.viewListeners.entries.size() == r.viewListeners.activeCount);

    // State counts sum to n.
    const auto& st = r.stats();
    if(st.near + st.far + st.outside != n) {
      std::fprintf(stderr, "INVARIANT FAIL [%s]: near+far+outside=%zu != %zu\n",
                   ctx, st.near + st.far + st.outside, n);
      ++g_failCount;
      }
    }

  static bool     safeValid(const ChunkResidency& r) noexcept { return r.safeValid; }
  static bool     lastScanComplete(const ChunkResidency& r) noexcept { return r.lastScanComplete; }
  static uint32_t chunkScanDepth(const ChunkResidency& r) noexcept { return r.chunkScanDepth; }
  static double   safeFarMargin(const ChunkResidency& r) noexcept { return r.safeFarMargin; }
  };

namespace {

// Exact pre-optimization BaselineChunkResidency oracle (verbatim original implementation).
class BaselineChunkResidency final {
  public:
    using State         = ChunkResidency::State;
    using Stats         = ChunkResidency::Stats;
    using Clock         = ChunkResidency::Clock;
    using Listener      = ChunkResidency::Listener;
    using FocusListener = ChunkResidency::FocusListener;

    explicit BaselineChunkResidency(const ChunkTable& table)
      : chunks(table), states(table.entries.size(), State::Outside) {
      for(size_t i = 0; i < table.entries.size(); ++i) {
        const auto id = table.entries[i].id;
        indices.emplace(std::pair{id.x, id.z}, i);
        }
      counters.outside = states.size();
      }

    void update(const Tempest::Vec3& hero, const Tempest::Vec3& camera, float zFar, Clock::time_point now) {
      const auto started = Clock::now();
      counters.publicationTimesMs.clear();
      counters.farPublicationTimesMs.clear();
      const auto nextHeroCell = ChunkId::fromPosition(hero.x, hero.z);
      const auto nextCameraCell = ChunkId::fromPosition(camera.x, camera.z);
      const bool focusChanged = !focused || heroCell != nextHeroCell || cameraCell != nextCameraCell;
      if(focused) {
        const auto moved = [](const Tempest::Vec3& a, const Tempest::Vec3& b) {
          const double x = double(a.x) - b.x, y = double(a.y) - b.y, z = double(a.z) - b.z;
          return std::sqrt(x * x + y * y + z * z);
          };
        lastMove = std::max(moved(hero, heroPosition), moved(camera, cameraPosition)) * 0.01;
        if(lastMove > ChunkResidency::JumpDistance) {
          heroVelocity.reset();
          cameraVelocity.reset();
          }
        const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
        heroVelocity.add(hero, seconds);
        cameraVelocity.add(camera, seconds);
        const auto nextHero = lookAhead > 0 ? heroVelocity.velocity() * float(lookAhead) : Tempest::Vec3();
        const auto nextCamera = lookAhead > 0 ? cameraVelocity.velocity() * float(lookAhead) : Tempest::Vec3();
        odometer += std::max(moved(hero, heroPosition) + moved(nextHero, heroAhead),
                             moved(camera, cameraPosition) + moved(nextCamera, cameraAhead)) * 0.01;
        heroAhead = nextHero;
        cameraAhead = nextCamera;
        } else {
        const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
        heroVelocity.reset();
        cameraVelocity.reset();
        heroVelocity.add(hero, seconds);
        cameraVelocity.add(camera, seconds);
        }
      heroCell = nextHeroCell;
      cameraCell = nextCameraCell;
      heroPosition = hero;
      cameraPosition = camera;
      farDistance = zFar;
      focused = true;
      counters.near = 0;
      counters.far = 0;
      counters.outside = 0;
      size_t transitions = 0;
      std::vector<std::pair<uint64_t, std::shared_ptr<Listener>>> listenerSnapshot;
      bool listenerSnapshotBuilt = false;
      for(size_t i = 0; i < states.size(); ++i) {
        const auto& chunk = chunks.entries[i];
        const auto previous = states[i];
        const auto radius = previous == State::Near ? ChunkResidency::NearExitRadius : ChunkResidency::NearRadius;
        State next = State::Outside;
        if(cellDistance(chunk.id, heroCell) <= radius || cellDistance(chunk.id, cameraCell) <= radius) {
          next = State::Near;
          } else {
          const float far = zFar + (previous == State::Far ? ChunkResidency::FarExitMargin : 0.f);
          if(chunk.triangleCount != 0 && distanceSquared(chunk, camera) <= far * far)
            next = State::Far;
          }
        switch(next) {
          case State::Near:    ++counters.near; break;
          case State::Far:     ++counters.far; break;
          case State::Outside: ++counters.outside; break;
          }
        if(next == previous)
          continue;
        states[i] = next;
        ++transitions;
        ++counters.totalTransitions;
        if(next == State::Near || previous == State::Near)
          ++counters.transitionsNear;
        if(next == State::Far || previous == State::Far)
          ++counters.transitionsFar;
        if(!listeners.empty()) {
          if(!listenerSnapshotBuilt) {
            listenerSnapshot.reserve(listeners.size());
            for(const auto& l : listeners)
              listenerSnapshot.emplace_back(l.first, l.second);
            listenerSnapshotBuilt = true;
            }
          for(const auto& listener : listenerSnapshot)
            if(listeners.find(listener.first) != listeners.end())
              (*listener.second)(chunk.id, previous, next);
          }
        }
      if(focusChanged && !focusListeners.empty()) {
        const auto callbacks = focusListeners;
        for(const auto& listener : callbacks)
          if(focusListeners.find(listener.first) != focusListeners.end())
            (*listener.second)();
        }
      if(!viewListeners.empty()) {
        const auto callbacks = viewListeners;
        for(const auto& listener : callbacks)
          if(viewListeners.find(listener.first) != viewListeners.end())
            (*listener.second)();
        }
      counters.peakNear = std::max(counters.peakNear, uint64_t(counters.near));
      if(transitions != 0) {
        recentTransitions.emplace_back(started, transitions);
        counters.transitionsLastSecond += transitions;
        }
      while(!recentTransitions.empty() && started - recentTransitions.front().first >= std::chrono::seconds(1)) {
        counters.transitionsLastSecond -= recentTransitions.front().second;
        recentTransitions.pop_front();
        }
      const auto workStarted = Clock::now();
      const auto finished = Clock::now();
      counters.workMs = std::chrono::duration<double, std::milli>(finished - workStarted).count();
      counters.updateMs = std::chrono::duration<double, std::milli>(finished - started).count();
      }

    State desired(size_t index) const { return states.at(index); }

    State desired(ChunkId id) const {
      const auto index = indexOf(id);
      if(index != size_t(-1))
        return states[index];
      throw std::out_of_range("chunk is not in the world table");
      }

    State desired(ChunkId id, State previous) const {
      const auto index = indexOf(id);
      if(index != size_t(-1) && chunks.entries[index].triangleCount != 0)
        return desired(index);
      if(!focused)
        return State::Outside;
      const auto radius = previous == State::Near ? ChunkResidency::NearExitRadius : ChunkResidency::NearRadius;
      if(cellDistance(id, heroCell) <= radius)
        return State::Near;
      return cameraDesired(id, previous);
      }

    State cameraDesired(ChunkId id, State previous) const {
      if(!focused)
        return State::Outside;
      const auto radius = previous == State::Near ? ChunkResidency::NearExitRadius : ChunkResidency::NearRadius;
      if(cellDistance(id, cameraCell) <= radius)
        return State::Near;
      const float far = farDistance + (previous == State::Far ? ChunkResidency::FarExitMargin : 0.f);
      const auto index = indexOf(id);
      if(index != size_t(-1) && chunks.entries[index].triangleCount != 0)
        return distanceSquared(chunks.entries[index], cameraPosition) <= far * far ? State::Far : State::Outside;
      const float minX = float(id.x) * ChunkId::Size, minZ = float(id.z) * ChunkId::Size;
      const float dx = std::max({minX - cameraPosition.x, 0.f, cameraPosition.x - minX - ChunkId::Size});
      const float dz = std::max({minZ - cameraPosition.z, 0.f, cameraPosition.z - minZ - ChunkId::Size});
      return dx * dx + dz * dz <= far * far ? State::Far : State::Outside;
      }

    size_t indexOf(ChunkId id) const {
      const auto found = indices.find({id.x, id.z});
      return found == indices.end() ? size_t(-1) : found->second;
      }

    uint32_t textureDistance(ChunkId id) const {
      if(!focused)
        return std::numeric_limits<uint32_t>::max();
      const auto distance = std::min(cellDistance(id, heroCell), cellDistance(id, cameraCell));
      return uint32_t(std::min<int64_t>(distance, std::numeric_limits<uint32_t>::max()));
      }

    void setLookAhead(double seconds) { lookAhead = seconds > 0 ? seconds : 0; }
    double viewOdometer() const { return odometer; }
    double viewMove() const { return lastMove; }
    bool   viewJumped() const { return lastMove > ChunkResidency::JumpDistance; }
    const Tempest::Vec3& viewHeroAhead() const { return heroAhead; }
    const Tempest::Vec3& viewCameraAhead() const { return cameraAhead; }
    const Stats& stats() const { return counters; }

    uint64_t subscribe(Listener listener) {
      const auto subscription = ++nextSubscription;
      listeners.emplace(subscription, std::make_shared<Listener>(std::move(listener)));
      return subscription;
      }

    uint64_t subscribeFocus(FocusListener listener) {
      const auto subscription = ++nextSubscription;
      focusListeners.emplace(subscription, std::make_shared<FocusListener>(std::move(listener)));
      return subscription;
      }

    uint64_t subscribeView(FocusListener listener) {
      const auto subscription = ++nextSubscription;
      viewListeners.emplace(subscription, std::make_shared<FocusListener>(std::move(listener)));
      return subscription;
      }

    void unsubscribe(uint64_t subscription) {
      listeners.erase(subscription);
      focusListeners.erase(subscription);
      viewListeners.erase(subscription);
      }

  private:
    static int64_t cellDistance(ChunkId a, ChunkId b) {
      return std::max(std::abs(int64_t(a.x) - b.x), std::abs(int64_t(a.z) - b.z));
      }

    static float distanceSquared(const ChunkTable::Entry& chunk, const Tempest::Vec3& point) {
      const float x = std::max({chunk.min.x - point.x, 0.f, point.x - chunk.max.x});
      const float y = std::max({chunk.min.y - point.y, 0.f, point.y - chunk.max.y});
      const float z = std::max({chunk.min.z - point.z, 0.f, point.z - chunk.max.z});
      return x * x + y * y + z * z;
      }

    const ChunkTable& chunks;
    std::map<std::pair<int32_t, int32_t>, size_t> indices;
    std::vector<State> states;
    Stats counters;
    uint64_t nextSubscription = 0;
    std::map<uint64_t, std::shared_ptr<Listener>> listeners;
    std::map<uint64_t, std::shared_ptr<FocusListener>> focusListeners;
    std::map<uint64_t, std::shared_ptr<FocusListener>> viewListeners;
    ChunkId heroCell{}, cameraCell{};
    bool focused = false;
    Tempest::Vec3 heroPosition;
    Tempest::Vec3 cameraPosition;
    double odometer = 0;
    double lastMove = 0;
    double lookAhead = 0;
    TextureLookAhead::Velocity heroVelocity, cameraVelocity;
    Tempest::Vec3 heroAhead, cameraAhead;
    float farDistance = 0;
    std::deque<std::pair<Clock::time_point, size_t>> recentTransitions;
  };

ChunkTable makeGridTable(int32_t loX, int32_t hiX, int32_t loZ, int32_t hiZ, bool withEmptyOverrides = true) {
  ChunkTable table;
  for(int32_t gz = loZ; gz <= hiZ; ++gz) {
    for(int32_t gx = loX; gx <= hiX; ++gx) {
      ChunkTable::Entry e;
      e.id = ChunkId{gx, gz};
      const float x0 = float(gx) * ChunkId::Size;
      const float z0 = float(gz) * ChunkId::Size;
      const float y0 = float((gx * 17 + gz * 31) % 5) * 400.f;
      e.min = asset::Vec3(x0, y0 - 200.f, z0);
      e.max = asset::Vec3(x0 + ChunkId::Size, y0 + 1200.f, z0 + ChunkId::Size);
      // Leave ~1/13th of cells as empty triangle overrides to exercise triangleCount == 0 path.
      e.triangleCount = (withEmptyOverrides && ((gx * 7 + gz * 13) & 15) == 0) ? 0u : 256u;
      table.entries.push_back(std::move(e));
      }
    }
  return table;
  }

using TransitionEvent = std::tuple<int32_t, int32_t, ChunkResidency::State, ChunkResidency::State>;

void verifyFullParity(const ChunkTable& table,
                      const ChunkResidency& opt,
                      const BaselineChunkResidency& base,
                      const std::vector<TransitionEvent>& optEvents,
                      const std::vector<TransitionEvent>& baseEvents,
                      const std::vector<ChunkId>& probeIds,
                      const char* ctx) {
  CHECK(optEvents == baseEvents);
  const auto& os = opt.stats();
  const auto& bs = base.stats();
  CHECK(os.near == bs.near);
  CHECK(os.far == bs.far);
  CHECK(os.outside == bs.outside);
  CHECK(os.peakNear == bs.peakNear);
  CHECK(os.totalTransitions == bs.totalTransitions);
  CHECK(os.transitionsNear == bs.transitionsNear);
  CHECK(os.transitionsFar == bs.transitionsFar);
  CHECK(doubleNearOrNan(opt.viewOdometer(), base.viewOdometer()));
  CHECK(doubleNearOrNan(opt.viewMove(), base.viewMove()));
  CHECK(opt.viewJumped() == base.viewJumped());
  CHECK(vec3Equal(opt.viewHeroAhead(), base.viewHeroAhead()));
  CHECK(vec3Equal(opt.viewCameraAhead(), base.viewCameraAhead()));

  for(size_t i = 0; i < table.entries.size(); ++i)
    CHECK(opt.desired(i) == base.desired(i));

  using State = ChunkResidency::State;
  for(const ChunkId id : probeIds) {
    CHECK(opt.indexOf(id) == base.indexOf(id));
    CHECK(opt.textureDistance(id) == base.textureDistance(id));
    for(const State prev : {State::Outside, State::Far, State::Near}) {
      CHECK(opt.desired(id, prev) == base.desired(id, prev));
      CHECK(opt.cameraDesired(id, prev) == base.cameraDesired(id, prev));
      }
    }
  ChunkResidencyContractAccess::verifyInvariants(opt, ctx);
  }

void testEmptyDuplicatesAndEdgeTables() {
  // 1. Empty table.
  {
    ChunkTable empty;
    ChunkResidency opt(empty);
    BaselineChunkResidency base(empty);
    ChunkResidencyContractAccess::verifyInvariants(opt, "empty-init");
    CHECK(opt.indexOf(ChunkId{0, 0}) == size_t(-1));
    bool threw = false;
    try { (void)opt.desired(ChunkId{0, 0}); } catch(const std::out_of_range&) { threw = true; }
    CHECK(threw);

    const auto t0 = Clock::time_point{};
    opt.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 20000.f, t0);
    base.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 20000.f, t0);
    std::vector<TransitionEvent> evO, evB;
    verifyFullParity(empty, opt, base, evO, evB, {ChunkId{0, 0}, ChunkId{5, -3}}, "empty-update");
  }

  // 2. Duplicate ChunkId (must preserve std::map::emplace first-wins) + extreme negative/positive coords
  //    + inverted AABB + NaN geometry entry.
  {
    ChunkTable tricky;
    auto push = [&](int32_t x, int32_t z, float minX, float maxX, uint32_t tris) {
      ChunkTable::Entry e;
      e.id = ChunkId{x, z};
      e.min = asset::Vec3(minX, -100.f, float(z) * ChunkId::Size);
      e.max = asset::Vec3(maxX,  500.f, float(z + 1) * ChunkId::Size);
      e.triangleCount = tris;
      tricky.entries.push_back(std::move(e));
      };
    push(0, 0, 0.f, 6400.f, 100u);
    push(0, 0, 0.f, 6400.f, 200u); // duplicate -> indexOf must return 0!
    push(-1, -1, -6400.f, 0.f, 100u);
    push(100000, -100000, 640000000.f, 640006400.f, 50u);
    push(2, 0, 19200.f, 12800.f, 80u); // inverted minX > maxX
    push(3, 0, std::numeric_limits<float>::quiet_NaN(), 25600.f, 80u); // NaN bounds -> safeValid must be false

    ChunkResidency opt(tricky);
    BaselineChunkResidency base(tricky);
    CHECK(opt.indexOf(ChunkId{0, 0}) == 0u);
    CHECK(opt.indexOf(ChunkId{0, 0}) == base.indexOf(ChunkId{0, 0}));
    CHECK(opt.indexOf(ChunkId{100000, -100000}) == 3u);
    CHECK(opt.indexOf(ChunkId{999, 999}) == size_t(-1));

    const auto t0 = Clock::time_point{};
    opt.update({100.f, 0.f, 100.f}, {100.f, 0.f, 100.f}, 15000.f, t0);
    base.update({100.f, 0.f, 100.f}, {100.f, 0.f, 100.f}, 15000.f, t0);
    CHECK(!ChunkResidencyContractAccess::safeValid(opt)); // NaN geometry disables margin shortcut
    std::vector<TransitionEvent> evO, evB;
    verifyFullParity(tricky, opt, base, evO, evB,
                     {ChunkId{0, 0}, ChunkId{-1, -1}, ChunkId{2, 0}, ChunkId{3, 0}, ChunkId{100000, -100000}},
                     "tricky-table");
  }
  }

void testExhaustiveParityAndAdversarialFrames() {
  // 20x20 world (400 chunks, NEWWORLD scale) spanning [-10..9] x [-10..9].
  const ChunkTable table = makeGridTable(-10, 9, -10, 9, true);
  ChunkResidency opt(table);
  BaselineChunkResidency base(table);
  opt.setLookAhead(0.25);
  base.setLookAhead(0.25);

  std::vector<TransitionEvent> evO, evB;
  int focusO = 0, focusB = 0;
  int viewO  = 0, viewB  = 0;

  opt.subscribe([&](ChunkId id, ChunkResidency::State p, ChunkResidency::State n) {
    evO.emplace_back(id.x, id.z, p, n);
    });
  base.subscribe([&](ChunkId id, ChunkResidency::State p, ChunkResidency::State n) {
    evB.emplace_back(id.x, id.z, p, n);
    });
  opt.subscribeFocus([&]() { ++focusO; });
  base.subscribeFocus([&]() { ++focusB; });
  opt.subscribeView([&]() { ++viewO; });
  base.subscribeView([&]() { ++viewB; });

  const std::vector<ChunkId> probes = {
    ChunkId{0, 0}, ChunkId{-10, -10}, ChunkId{9, 9}, ChunkId{0, 5},
    ChunkId{-3, 4}, ChunkId{4, -6}, ChunkId{15, 15}, ChunkId{-20, 3}
    };

  auto now = Clock::time_point{};
  auto stepBoth = [&](const Tempest::Vec3& hero, const Tempest::Vec3& cam, float zFar, int dtMs, const char* tag) {
    evO.clear();
    evB.clear();
    now += std::chrono::milliseconds(dtMs);
    opt.update(hero, cam, zFar, now);
    base.update(hero, cam, zFar, now);
    CHECK(focusO == focusB);
    CHECK(viewO == viewB);
    verifyFullParity(table, opt, base, evO, evB, probes, tag);
    };

  // Phase 1: Initial focus + stationary exact-same frames + sub-cm creep within margin.
  stepBoth({1000.f, 100.f, 1000.f}, {1000.f, 200.f, 1000.f}, 22000.f, 16, "init");
  CHECK(ChunkResidencyContractAccess::safeValid(opt));
  for(int i = 0; i < 10; ++i)
    stepBoth({1000.f, 100.f, 1000.f}, {1000.f, 200.f, 1000.f}, 22000.f, 16, "stationary");
  for(int i = 0; i < 40; ++i)
    stepBoth({1000.f + float(i) * 3.f, 100.f, 1000.f}, {1000.f + float(i) * 2.f, 200.f, 1000.f}, 22000.f, 16, "creep");

  // Phase 2: Exact boundary grazing around zFar and zFar + FarExitMargin.
  const float cellEdge = 4.f * ChunkId::Size; // x = 25600
  for(int i = -10; i <= 10; ++i) {
    const float camX = cellEdge - 22000.f + float(i) * 0.5f;
    stepBoth({1000.f, 100.f, 1000.f}, {camX, 100.f, 1000.f}, 22000.f, 16, "graze-enter");
    }
  for(int i = -10; i <= 10; ++i) {
    const float camX = cellEdge - (22000.f + ChunkResidency::FarExitMargin) + float(i) * 0.5f;
    stepBoth({1000.f, 100.f, 1000.f}, {camX, 100.f, 1000.f}, 22000.f, 16, "graze-exit");
    }

  // Phase 3: Teleports (> JumpDistance = 50m = 5000cm), zFar zoom, negative zFar, clock stepback, NaN/Inf.
  stepBoth({35000.f, 0.f, -28000.f}, {36000.f, 300.f, -27000.f}, 18000.f, 16, "teleport");
  stepBoth({35000.f, 0.f, -28000.f}, {36000.f, 300.f, -27000.f}, 30000.f, 16, "zfar-grow");
  stepBoth({35000.f, 0.f, -28000.f}, {36000.f, 300.f, -27000.f}, 12000.f, 16, "zfar-shrink");
  stepBoth({35000.f, 0.f, -28000.f}, {36000.f, 300.f, -27000.f}, -5000.f, 16, "zfar-negative");
  stepBoth({35000.f, 0.f, -28000.f}, {36000.f, 300.f, -27000.f}, -5000.f, 16, "zfar-negative-repeat");
  stepBoth({35000.f, 0.f, -28000.f}, {36000.f, 300.f, -27000.f}, 20000.f, -50, "clock-stepback");
  stepBoth({35000.f, 0.f, -28000.f}, {35000.f, std::numeric_limits<float>::quiet_NaN(), -28000.f}, 20000.f, 16, "nan-cam");
  stepBoth({1000.f, 0.f, 1000.f}, {1000.f, 0.f, 1000.f}, std::numeric_limits<float>::infinity(), 16, "inf-zfar");
  stepBoth({1000.f, 0.f, 1000.f}, {1000.f, 0.f, 1000.f}, 22000.f, 16, "recover-finite");

  // Phase 4: 500 randomized frames mixing smooth walks, camera orbits, zFar variations & jumps.
  std::mt19937 rng(0x51A7F00Du);
  std::uniform_real_distribution<float> stepDist(-1500.f, 1500.f);
  std::uniform_real_distribution<float> worldDist(-55000.f, 55000.f);
  std::uniform_real_distribution<float> zFarDist(8000.f, 40000.f);
  Tempest::Vec3 hero{1000.f, 100.f, 1000.f}, cam{1000.f, 200.f, 1000.f};
  float zFar = 22000.f;

  for(int f = 0; f < 500; ++f) {
    const uint32_t mode = static_cast<uint32_t>(rng() % 10u);
    if(mode < 3u) {
      // Tiny move inside cell
      hero.x += stepDist(rng) * 0.05f;
      cam.x  += stepDist(rng) * 0.05f;
      cam.z  += stepDist(rng) * 0.05f;
      } else if(mode < 7u) {
      // Smooth walk across boundaries
      hero.x = std::clamp(hero.x + stepDist(rng), -60000.f, 60000.f);
      hero.z = std::clamp(hero.z + stepDist(rng), -60000.f, 60000.f);
      cam.x  = hero.x + stepDist(rng) * 0.5f;
      cam.z  = hero.z + stepDist(rng) * 0.5f;
      } else if(mode == 7u) {
      zFar = zFarDist(rng);
      } else if(mode == 8u) {
      // Teleport
      hero = {worldDist(rng), 100.f, worldDist(rng)};
      cam  = {worldDist(rng), 250.f, worldDist(rng)};
      }
    // mode == 9: exact stationary
    stepBoth(hero, cam, zFar, 8 + int(rng() % 20u), "fuzz");
    }
  }

void testReentrantListenersAndExceptions() {
  const ChunkTable table = makeGridTable(-2, 2, -2, 2, false);
  ChunkResidency r(table);
  auto now = Clock::time_point{};

  // 1. Ascending subscription-ID order + self-unsubscribe + unsubscribing later listener
  //    + subscribing new listener during dispatch (must not run until next pass) + vector growth.
  std::vector<int> log;
  uint64_t id1 = 0, id2 = 0, id3 = 0, id4 = 0;
  std::vector<uint64_t> extraIds;

  id1 = r.subscribeView([&]() {
    log.push_back(1);
    r.unsubscribe(id1); // self-unsubscribe
    r.unsubscribe(id2); // cancel later listener before it runs
    // Subscribe 20 new listeners to force entries vector reallocation mid-dispatch!
    for(int k = 0; k < 20; ++k) {
      extraIds.push_back(r.subscribeView([&, k]() {
        if(k == 0)
          log.push_back(100);
        }));
      }
    });
  id2 = r.subscribeView([&]() {
    log.push_back(2); // must NOT run because id1 unsubscribed id2!
    });
  id3 = r.subscribeView([&]() {
    log.push_back(3); // MUST still run despite reallocation!
    });
  id4 = r.subscribeFocus([&]() {
    log.push_back(40);
    });
  (void)id3;
  (void)id4;

  now += std::chrono::milliseconds(16);
  r.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 10000.f, now);
  CHECK((log == std::vector<int>{40, 1, 3}));
  ChunkResidencyContractAccess::verifyInvariants(r, "post-reentrant-view-1");

  // Second update: id1 and id2 gone, id3 and new extraIds[0] run, focus didn't change.
  log.clear();
  now += std::chrono::milliseconds(16);
  r.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 10000.f, now);
  CHECK((log == std::vector<int>{3, 100}));
  ChunkResidencyContractAccess::verifyInvariants(r, "post-reentrant-view-2");

  // Clean up view listeners.
  r.unsubscribe(id3);
  for(uint64_t eid : extraIds)
    r.unsubscribe(eid);

  // 2. Chunk transition listener snapshot parity: subscribing inside chunk 0 callback must not fire for chunk 1.
  int lateChunkCalls = 0;
  int firstChunkCalls = 0;
  uint64_t lateChunkId = 0;
  uint64_t firstChunkId = r.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) {
    ++firstChunkCalls;
    if(lateChunkId == 0) {
      lateChunkId = r.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) {
        ++lateChunkCalls;
        });
      }
    });
  now += std::chrono::milliseconds(16);
  r.update({100000.f, 0.f, 100000.f}, {100000.f, 0.f, 100000.f}, 10000.f, now);
  CHECK(firstChunkCalls >= 2);
  CHECK(lateChunkCalls == 0);
  ChunkResidencyContractAccess::verifyInvariants(r, "chunk-snapshot");

  // Next update with transitions: lateChunkId now fires.
  now += std::chrono::milliseconds(16);
  r.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 10000.f, now);
  CHECK(lateChunkCalls >= 2);
  r.unsubscribe(firstChunkId);
  r.unsubscribe(lateChunkId);

  // 3. Nested re-entrant update() + exception safety.
  int nestedCalls = 0;
  uint64_t nestedId = 0;
  nestedId = r.subscribeView([&]() {
    ++nestedCalls;
    if(nestedCalls == 1) {
      r.unsubscribe(nestedId);
      now += std::chrono::milliseconds(16);
      r.update({100.f, 0.f, 100.f}, {100.f, 0.f, 100.f}, 10000.f, now);
      }
    });
  now += std::chrono::milliseconds(16);
  r.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 10000.f, now);
  CHECK(nestedCalls == 1);
  ChunkResidencyContractAccess::verifyInvariants(r, "nested-update");

  uint64_t throwId = 0;
  throwId = r.subscribeView([&]() {
    r.unsubscribe(throwId);
    throw std::runtime_error("intentional-callback-error");
    });
  bool caught = false;
  try {
    now += std::chrono::milliseconds(16);
    r.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 10000.f, now);
    } catch(const std::runtime_error&) {
    caught = true;
    }
  CHECK(caught);
  // RAII DispatchScope must have restored dispatchDepth == 0 and compacted throwId!
  ChunkResidencyContractAccess::verifyInvariants(r, "post-exception");

  // 4. Mid-scan transition callback exception: exactSameView & margin fast path must NOT
  //    skip the unscanned remainder when update() is retried with the exact same position.
  {
    const ChunkTable grid = makeGridTable(-6, 5, -6, 5, true); // 12x12 = 144 chunks
    ChunkResidency opt(grid);
    BaselineChunkResidency ref(grid);
    const Tempest::Vec3 pos{1000.f, 100.f, 1000.f};
    const float zFar = 22000.f;
    auto t = Clock::time_point{};

    int seenTransitions = 0;
    uint64_t throwingId = 0;
    throwingId = opt.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) {
      ++seenTransitions;
      if(seenTransitions == 2) {
        opt.unsubscribe(throwingId);
        throw std::runtime_error("mid-scan-transition-throw");
        }
      });

    bool threwMidScan = false;
    try {
      t += std::chrono::milliseconds(16);
      opt.update(pos, pos, zFar, t);
      } catch(const std::runtime_error&) {
      threwMidScan = true;
      }
    CHECK(threwMidScan);
    CHECK(seenTransitions == 2);
    CHECK(!ChunkResidencyContractAccess::lastScanComplete(opt));
    CHECK(!ChunkResidencyContractAccess::safeValid(opt));
    CHECK(ChunkResidencyContractAccess::chunkScanDepth(opt) == 0u);

    // Retry with the EXACT same (hero, camera, zFar): must NOT take exactSameView fast path,
    // must complete every unscanned chunk and match a clean BaselineChunkResidency bit-for-bit.
    int remainingTransitions = 0;
    const uint64_t obsId = opt.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) {
      ++remainingTransitions;
      });
    t += std::chrono::milliseconds(16);
    opt.update(pos, pos, zFar, t);
    ref.update(pos, pos, zFar, t);

    CHECK(remainingTransitions > 10);
    CHECK(ChunkResidencyContractAccess::lastScanComplete(opt));
    CHECK(ChunkResidencyContractAccess::safeValid(opt));
    CHECK(opt.stats().near == ref.stats().near);
    CHECK(opt.stats().far == ref.stats().far);
    CHECK(opt.stats().outside == ref.stats().outside);
    for(size_t i = 0; i < grid.entries.size(); ++i)
      CHECK(opt.desired(i) == ref.desired(i));
    ChunkResidencyContractAccess::verifyInvariants(opt, "post-mid-scan-exception-retry");

    // Subsequent identical update now cleanly skips with 0 transitions.
    remainingTransitions = 0;
    t += std::chrono::milliseconds(16);
    opt.update(pos, pos, zFar, t);
    CHECK(remainingTransitions == 0);
    opt.unsubscribe(obsId);
  }

  // 5. Nested re-entrant update() from inside a chunk transition callback must invalidate
  //    fast-path caching until a clean outermost full scan runs (even when the next call
  //    repeats the inner call's exact position).
  {
    const ChunkTable grid = makeGridTable(-4, 3, -4, 3, false); // 8x8 = 64 chunks
    ChunkResidency opt(grid);
    const Tempest::Vec3 posA{1000.f, 100.f, 1000.f};
    const Tempest::Vec3 posFar{200000.f, 100.f, 200000.f}; // far outside grid -> all 64 must be Outside
    const float zFar = 20000.f;
    auto t = Clock::time_point{};

    bool reentered = false;
    uint64_t reentId = 0;
    reentId = opt.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) {
      if(!reentered) {
        reentered = true;
        opt.unsubscribe(reentId);
        t += std::chrono::milliseconds(16);
        opt.update(posFar, posFar, zFar, t);
        }
      });

    // Outer update(posA) triggers inner update(posFar), then outer resumes remaining chunks
    // with stale camera=posA (leaving Far chunks while cameraPosition==posFar).
    t += std::chrono::milliseconds(16);
    opt.update(posA, posA, zFar, t);
    CHECK(reentered);
    CHECK(!ChunkResidencyContractAccess::lastScanComplete(opt));
    CHECK(!ChunkResidencyContractAccess::safeValid(opt));
    CHECK(ChunkResidencyContractAccess::chunkScanDepth(opt) == 0u);
    CHECK(opt.stats().far > 0u); // outer loop left stale Far chunks behind!

    // Next update repeats posFar (exact same cameraPosition & zFar as inner call):
    // must NOT take exactSameView fast path, must rescan all 64 chunks to Outside.
    t += std::chrono::milliseconds(16);
    opt.update(posFar, posFar, zFar, t);
    CHECK(ChunkResidencyContractAccess::lastScanComplete(opt));
    CHECK(ChunkResidencyContractAccess::safeValid(opt));
    CHECK(opt.stats().near == 0u);
    CHECK(opt.stats().far == 0u);
    CHECK(opt.stats().outside == grid.entries.size());
    for(size_t i = 0; i < grid.entries.size(); ++i)
      CHECK(opt.desired(i) == ChunkResidency::State::Outside);
    ChunkResidencyContractAccess::verifyInvariants(opt, "post-nested-transition-scan");
  }

  // 6. Cooperative work queue with re-entrant enqueue().
  int workSteps = 0;
  r.enqueue([&](Clock::time_point) {
    ++workSteps;
    if(workSteps == 1) {
      r.enqueue([&](Clock::time_point) {
        ++workSteps;
        return true;
        });
      return false; // yield, run again next tick or loop
      }
    return true;
    });
  now += std::chrono::milliseconds(16);
  r.update({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, 10000.f, now);
  CHECK(workSteps == 3 && r.idle());
  }

void testZeroSteadyStateAllocations() {
  if(!kAllocCountingEnabled)
    return;

  const ChunkTable table = makeGridTable(-10, 9, -10, 9, true);
  ChunkResidency r(table);
  r.setLookAhead(0.25);

  uint64_t sink = 0;
  r.subscribe([&](ChunkId id, ChunkResidency::State, ChunkResidency::State n) {
    sink += uint64_t(id.x ^ id.z) + uint64_t(n);
    });
  r.subscribeFocus([&]() { ++sink; });
  for(int i = 0; i < 4; ++i)
    r.subscribeView([&]() { ++sink; });

  auto now = Clock::time_point{};
  // Warm up (initial focus & ring buffers already pre-reserved to 64).
  for(int i = 0; i < 10; ++i) {
    now += std::chrono::milliseconds(16);
    r.update({float(i) * 10.f, 0.f, 0.f}, {float(i) * 10.f, 200.f, 0.f}, 22000.f, now);
    }

  // 1. 1,000 stationary/small-move steady-state frames: MUST do 0 heap allocations.
  {
    ScopedAllocCounter ac;
    for(int i = 0; i < 1000; ++i) {
      now += std::chrono::milliseconds(8); // 125 Hz
      const float dx = float(i & 15) * 1.5f;
      r.update({100.f + dx, 0.f, 100.f}, {100.f + dx, 200.f, 100.f}, 22000.f, now);
      }
    CHECK(ac.count() == 0u);
    if(ac.count() != 0u) {
      std::fprintf(stderr, "Expected 0 allocs in stationary/small-move ChunkResidency::update, got %llu (%llu B)\n",
                   static_cast<unsigned long long>(ac.count()),
                   static_cast<unsigned long long>(ac.bytes()));
      }
  }

  // 2. 200 continuous cell-crossing frames (triggering transitions + focus + view + sliding velocity windows):
  //    pre-reserved 256-slot recentTransitions ring (covers 120-240 FPS) and 64-slot velocity rings -> 0 heap allocs.
  {
    ScopedAllocCounter ac;
    for(int i = 0; i < 200; ++i) {
      now += std::chrono::milliseconds(30);
      const float x = std::sin(float(i) * 0.25f) * 28000.f;
      const float z = std::cos(float(i) * 0.25f) * 28000.f;
      r.update({x, 0.f, z}, {x, 200.f, z}, 22000.f, now);
      }
    CHECK(ac.count() == 0u);
    if(ac.count() != 0u) {
      std::fprintf(stderr, "Expected 0 allocs in moving ChunkResidency::update, got %llu (%llu B)\n",
                   static_cast<unsigned long long>(ac.count()),
                   static_cast<unsigned long long>(ac.bytes()));
      }
  }

  // 3. 10,000 spatial lookups: MUST do 0 heap allocations.
  {
    ScopedAllocCounter ac;
    for(int i = 0; i < 10000; ++i) {
      const ChunkId id{(i % 25) - 12, ((i / 25) % 25) - 12};
      sink += r.indexOf(id);
      sink += uint64_t(r.desired(id, ChunkResidency::State::Outside));
      sink += uint64_t(r.cameraDesired(id, ChunkResidency::State::Far));
      }
    CHECK(ac.count() == 0u);
  }
  CHECK(sink > 0u);
  }

struct BenchStats final {
  double p50 = 0.0;
  double p95 = 0.0;
  };

BenchStats summarize(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  return {samples[n / 2u], samples[(n * 95u) / 100u]};
  }

volatile uint64_t g_sink = 0;

inline void mixSink(uint64_t v) noexcept {
  g_sink = g_sink ^ v;
  }

template <class FnA, class FnB>
void runPairedABBA(const char* label, int rounds, FnA&& runBase, FnB&& runFast) {
  mixSink(runBase());
  mixSink(runFast());

  std::vector<double> baseUs, fastUs;
  baseUs.reserve(static_cast<size_t>(rounds) * 2u);
  fastUs.reserve(static_cast<size_t>(rounds) * 2u);

  for(int r = 0; r < rounds; ++r) {
    auto measure = [](auto&& fn) {
      const auto t0 = Clock::now();
      const uint64_t acc = fn();
      const auto t1 = Clock::now();
      mixSink(acc);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    baseUs.push_back(measure(runBase));
    fastUs.push_back(measure(runFast));
    fastUs.push_back(measure(runFast));
    baseUs.push_back(measure(runBase));
    }

  const auto bs = summarize(std::move(baseUs));
  const auto fs = summarize(std::move(fastUs));
  const double ratio = (fs.p50 > 0.0) ? (bs.p50 / fs.p50) : 0.0;
  std::printf("BENCH %-34s base p50=%8.1f us (p95=%8.1f) | opt p50=%8.1f us (p95=%8.1f) | speedup=%5.2fx\n",
              label, bs.p50, bs.p95, fs.p50, fs.p95, ratio);
  }

void runBenchmarks() {
  std::puts("=== Synthetic paired A/B/B/A microbenchmarks (isolated ChunkResidency, not full-frame) ===");

  struct GridCfg { const char* name; int32_t half; };
  const GridCfg cfgs[] = {
    {"N400",   10}, // 20x20 = 400 (NEWWORLD scale)
    {"N4096",  32}, // 64x64 = 4,096
    {"N16384", 64}, // 128x128 = 16,384
    };

  for(const auto& cfg : cfgs) {
    const ChunkTable table = makeGridTable(-cfg.half, cfg.half - 1, -cfg.half, cfg.half - 1, true);
    ChunkResidency opt(table);
    BaselineChunkResidency base(table);
    opt.setLookAhead(0.25);
    base.setLookAhead(0.25);

    uint64_t cbAcc = 0;
    for(int i = 0; i < 4; ++i) {
      opt.subscribeView([&]() { ++cbAcc; });
      base.subscribeView([&]() { ++cbAcc; });
      }
    opt.subscribeFocus([&]() { ++cbAcc; });
    base.subscribeFocus([&]() { ++cbAcc; });
    opt.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) { ++cbAcc; });
    base.subscribe([&](ChunkId, ChunkResidency::State, ChunkResidency::State) { ++cbAcc; });

    auto nowB = Clock::time_point{};
    auto nowO = Clock::time_point{};
    opt.update({1000.f, 0.f, 1000.f}, {1000.f, 200.f, 1000.f}, 22000.f, nowO);
    base.update({1000.f, 0.f, 1000.f}, {1000.f, 200.f, 1000.f}, 22000.f, nowB);

    // 1. 4,000 spatial lookups (indexOf + desired(id, prev) + cameraDesired) — NpcSimTiers / vob streaming path.
    std::mt19937 rng(0x1234u + uint32_t(cfg.half));
    const int32_t span = cfg.half + 4;
    std::vector<ChunkId> queries(4000u);
    for(auto& q : queries) {
      const int32_t x = int32_t(rng() % uint32_t(span * 2)) - span;
      const int32_t z = int32_t(rng() % uint32_t(span * 2)) - span;
      q = ChunkId{x, z};
      }

    char label[64];
    std::snprintf(label, sizeof(label), "lookup_4k_%s", cfg.name);
    runPairedABBA(label, 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const ChunkId q : queries) {
          acc += base.indexOf(q);
          acc += uint64_t(base.desired(q, ChunkResidency::State::Outside));
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const ChunkId q : queries) {
          acc += opt.indexOf(q);
          acc += uint64_t(opt.desired(q, ChunkResidency::State::Outside));
          }
        return acc;
        });

    // 2. 200 stationary/small-move steady-state frames with 4 active viewListeners.
    std::snprintf(label, sizeof(label), "update_steady_200f_%s", cfg.name);
    runPairedABBA(label, 8,
      [&]() -> uint64_t {
        for(int f = 0; f < 200; ++f) {
          nowB += std::chrono::milliseconds(8);
          const float dx = float(f & 7) * 1.5f;
          base.update({1000.f + dx, 0.f, 1000.f}, {1000.f + dx, 200.f, 1000.f}, 22000.f, nowB);
          }
        return cbAcc + base.stats().far;
        },
      [&]() -> uint64_t {
        for(int f = 0; f < 200; ++f) {
          nowO += std::chrono::milliseconds(8);
          const float dx = float(f & 7) * 1.5f;
          opt.update({1000.f + dx, 0.f, 1000.f}, {1000.f + dx, 200.f, 1000.f}, 22000.f, nowO);
          }
        return cbAcc + opt.stats().far;
        });

    // 3. 100 continuous cell-crossing full-scan frames (at N400 & N4096).
    if(cfg.half <= 32) {
      std::snprintf(label, sizeof(label), "update_fullscan_100f_%s", cfg.name);
      runPairedABBA(label, 8,
        [&]() -> uint64_t {
          for(int f = 0; f < 100; ++f) {
            nowB += std::chrono::milliseconds(16);
            const float x = float((f % 12) - 6) * ChunkId::Size + 100.f;
            base.update({x, 0.f, 1000.f}, {x, 200.f, 1000.f}, 22000.f, nowB);
            }
          return base.stats().totalTransitions + cbAcc;
          },
        [&]() -> uint64_t {
          for(int f = 0; f < 100; ++f) {
            nowO += std::chrono::milliseconds(16);
            const float x = float((f % 12) - 6) * ChunkId::Size + 100.f;
            opt.update({x, 0.f, 1000.f}, {x, 200.f, 1000.f}, 22000.f, nowO);
            }
          return opt.stats().totalTransitions + cbAcc;
          });
      }
    }
  }

} // namespace

static void testPrediction() {
  ChunkTable empty;
  ChunkResidency r(empty);
  using Vec=Tempest::Vec3;
  const auto now=ChunkResidency::Clock::now();
  auto sample=[&](float x,int ms) {
    const Vec eye(x,0,0);
    r.update(eye,eye,0,now+std::chrono::milliseconds(ms));
    };
  sample(5800,0);
  r.update(Vec(6100,0,0),Vec(5800,0,0),0,now+std::chrono::milliseconds(100));
  CHECK(r.predicts({3,0},false));
  CHECK(!r.predicts({-3,0},false));
  CHECK(r.cameraDesired({3,0},ChunkResidency::State::Outside)==ChunkResidency::State::Outside);
  r.update(Vec(6090,0,0),Vec(5800,0,0),0,now+std::chrono::milliseconds(110));
  CHECK(!r.predicts({3,0},false));
  r.update(Vec(6090,0,0),Vec(5800,0,0),0,now+std::chrono::milliseconds(120));
  CHECK(!r.predicts({3,0},false));
  r.update(Vec(64000,0,0),Vec(6090,0,0),3*ChunkId::Size,now+std::chrono::milliseconds(130));
  CHECK(r.predicts({13,0},true));
  CHECK(!r.predicts({13,0},false));
  CHECK(!r.predicts({14,0},true));
  r.predictArrival(Vec(-76800,0,0));
  CHECK(r.predicts({-12,0},false) && !r.predicts({-12,0},true));
  CHECK(r.desired(ChunkId{-12,0},ChunkResidency::State::Outside)==ChunkResidency::State::Outside);
  r.predictArrival({});
  CHECK(!r.predicts({-12,0},false));
  sample(-64000,150);
  CHECK(!r.predicts({-13,0},false));
  r.update(Vec(),Vec(-63900,0,0),0,now+std::chrono::milliseconds(250));
  r.update(Vec(),Vec(-58000,0,0),0,now+std::chrono::milliseconds(350));
  CHECK(!r.predicts({-7,0},false)); // camera jump resets history
  r.update(Vec(),Vec(-57900,0,0),0,now+std::chrono::milliseconds(450));
  CHECK(r.predicts({-7,0},false));
  CHECK(!r.predicts({-6,0},false));
  }

int main() {
  testPrediction();
  testEmptyDuplicatesAndEdgeTables();
  testExhaustiveParityAndAdversarialFrames();
  testReentrantListenersAndExceptions();
  testZeroSteadyStateAllocations();
  runBenchmarks();

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-chunkresidency-contract: %d failure(s)\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("PASS gothic-chunkresidency-contract");
  return EXIT_SUCCESS;
  }
