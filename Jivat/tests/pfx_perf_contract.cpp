// Headless CPU-only contract test for #2709 (`PfxBucket::ParState` <= 32 B and on-demand `PfxTrailPool`):
//   - Compile-time sizeof(PfxBucket::ParState) <= 32 B and trivial destructibility (no embedded std::vector)
//   - Ring buffer wrap-around growth (8 -> 16 -> 32 -> 64 while head != 0), landed/stationary draw-in,
//     maxTrlTime == 0, dt > maxTrlTime, and resize() shrink/regrow cleanup
//   - Thousands of randomized particle birth/move/land/death/build cycles under ScopedAllocCounter:
//     0 steady-state heap allocations and bit-exact PfxBucket::PfxState trail segment parity vs std::vector<Trail>
//   - Sparse 10,000-slot bucket verification: forEachActive visits only live (>= 2-point) trail slots
//     in exact ascending particle-index order, skipping dead slots and 1-point trails.
// CPU only: no GPU device, no Gothic II assets.

#include "graphics/pfx/pfxbucket.h"
#include "graphics/pfx/pfxtrails.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <random>
#include <type_traits>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

struct PfxPerfContractAccess final {
  using ParState = PfxBucket::ParState;
  using Trail    = PfxBucket::Trail;
  using PfxState = PfxBucket::PfxState;
  };

static_assert(sizeof(PfxPerfContractAccess::ParState) <= 32,
              "PfxBucket::ParState must stay <= 32 bytes");
static_assert(std::is_trivially_destructible_v<PfxPerfContractAccess::ParState>,
              "PfxBucket::ParState must not own heap memory");
static_assert(sizeof(PfxPerfContractAccess::Trail) == sizeof(PfxTrailPoint),
              "PfxBucket::Trail must alias PfxTrailPoint");
static_assert(sizeof(PfxPerfContractAccess::PfxState) == 48,
              "PfxBucket::PfxState must stay 48 bytes with zero padding for memcmp parity");

namespace {

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_PFX_PERF_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_PFX_PERF_HAS_ASAN 1
#  else
#    define GOTHIC_PFX_PERF_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_PFX_PERF_HAS_ASAN 0
#endif

constexpr bool kAllocCountingEnabled = (GOTHIC_PFX_PERF_HAS_ASAN == 0);

std::atomic<bool>   g_countAllocs{false};
std::atomic<size_t> g_allocs{0};

#if !GOTHIC_PFX_PERF_HAS_ASAN
void* countedAlloc(size_t size, size_t align) {
  if(g_countAllocs.load(std::memory_order_relaxed))
    g_allocs.fetch_add(1, std::memory_order_relaxed);
  size = std::max<size_t>(size, 1);
#if defined(_WIN32)
  void* p = align > alignof(std::max_align_t) ? _aligned_malloc(size, align) : std::malloc(size);
#else
  void* p = nullptr;
  if(align <= alignof(std::max_align_t))
    p = std::malloc(size);
  else if(posix_memalign(&p, align, size) != 0)
    p = nullptr;
#endif
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void releaseAligned(void* p, size_t align) noexcept {
#if defined(_WIN32)
  if(align > alignof(std::max_align_t))
    _aligned_free(p);
  else
    std::free(p);
#else
  (void)align;
  std::free(p);
#endif
  }
#endif

struct ScopedAllocCounter final {
  ScopedAllocCounter() noexcept {
    g_allocs.store(0, std::memory_order_relaxed);
    g_countAllocs.store(true, std::memory_order_release);
    }
  ~ScopedAllocCounter() noexcept {
    g_countAllocs.store(false, std::memory_order_release);
    }
  size_t count() const noexcept { return g_allocs.load(std::memory_order_acquire); }
  };

int g_failCount = 0;

void expect(bool ok, const char* expr, int line) {
  if(!ok) {
    g_countAllocs.store(false, std::memory_order_relaxed);
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

using Tempest::Vec3;
using PfxState = PfxPerfContractAccess::PfxState;

// Exact pre-optimization reference implementation of PfxBucket::tickTrail & buildTrailSegment.
void refTickTrail(std::vector<PfxTrailPoint>& trail, const Vec3& pos, uint64_t dt, uint64_t maxTrlTime) {
  for(auto& i : trail)
    i.time += dt;

  PfxTrailPoint tx{pos, 0};
  if(trail.empty()) {
    trail.push_back(tx);
    }
  else if(trail.back().pos != tx.pos) {
    trail.push_back(tx);
    }
  else {
    trail.back().time = 0;
    }

  for(size_t rm = 0; rm <= trail.size(); ++rm) {
    if(rm == trail.size() || trail[rm].time < maxTrlTime) {
      trail.erase(trail.begin(), trail.begin() + std::ptrdiff_t(rm));
      break;
      }
    }
  }

uint32_t mkTrailColor(float clA, Material::AlphaFunc alpha) {
  struct Color {
    uint8_t r = 255, g = 255, b = 255, a = 255;
    } color;
  clA = std::max(0.f, std::min(clA, 1.f));
  if(alpha == Material::AlphaFunc::AdditiveLight) {
    color.r = uint8_t(255.f * clA);
    color.g = uint8_t(255.f * clA);
    color.b = uint8_t(255.f * clA);
    color.a = uint8_t(255);
    }
  else if(alpha == Material::AlphaFunc::Transparent) {
    color.r = 255;
    color.g = 255;
    color.b = 255;
    color.a = uint8_t(clA * 255.f);
    }
  uint32_t cl = 0;
  std::memcpy(&cl, &color, sizeof(cl));
  return cl;
  }

void buildTrailSegment(PfxState& v, const PfxTrailPoint& a, const PfxTrailPoint& b,
                       float maxT, float trlWidth, Material::AlphaFunc alpha) {
  const float    tA  = 1.f - float(a.time) / maxT;
  const float    tB  = 1.f - float(b.time) / maxT;
  const uint32_t clA = mkTrailColor(tA, alpha);
  const uint32_t clB = mkTrailColor(tB, alpha);
  v.pos    = a.pos;
  v.color  = clA;
  v.size   = Vec3(trlWidth, tA, tB);
  v.bits0  = uint32_t(1) << 3;
  v.dir    = b.pos - a.pos;
  v.colorB = clB;
  }

void checkPointParity(const PfxTrailPool::RingView& actual, const std::vector<PfxTrailPoint>& ref) {
  CHECK(actual.size() == ref.size());
  const size_t n = std::min(actual.size(), ref.size());
  for(size_t i = 0; i < n; ++i) {
    CHECK(actual[i].pos == ref[i].pos);
    CHECK(actual[i].time == ref[i].time);
    }
  }

void checkSegmentParity(const std::vector<PfxState>& actual, const std::vector<PfxState>& ref) {
  CHECK(actual.size() == ref.size());
  if(actual.size() == ref.size() && !actual.empty())
    CHECK(std::memcmp(actual.data(), ref.data(), actual.size() * sizeof(PfxState)) == 0);
  }

void testRingWrapGrowAndEdgeCases() {
  PfxTrailPool               pool;
  std::vector<PfxTrailPoint> ref;
  pool.resize(16);

  // 1. Force head wrap-around before growing 8 -> 16 -> 32 -> 64.
  constexpr uint64_t kMaxTrl = 1000;
  for(int i = 0; i < 6; ++i) {
    const Vec3 pos(float(i) * 10.f, float(i) * 2.f, 0.f);
    pool.tick(3, pos, 200, kMaxTrl);
    refTickTrail(ref, pos, 200, kMaxTrl);
    checkPointParity(pool.view(3), ref);
    }
  // Advance 4 steps so older entries expire (head wraps past 0 inside cap=8).
  for(int i = 6; i < 10; ++i) {
    const Vec3 pos(float(i) * 10.f, float(i) * 2.f, 0.f);
    pool.tick(3, pos, 200, kMaxTrl);
    refTickTrail(ref, pos, 200, kMaxTrl);
    checkPointParity(pool.view(3), ref);
    }
  // Rapid small dt=10 steps push 40 points while wrapped -> grows 8 -> 16 -> 32 -> 64.
  for(int i = 10; i < 50; ++i) {
    const Vec3 pos(float(i) * 5.f, float(i) * -1.f, float(i % 7));
    pool.tick(3, pos, 10, kMaxTrl);
    refTickTrail(ref, pos, 10, kMaxTrl);
    checkPointParity(pool.view(3), ref);
    }
  CHECK(pool.activeCount() == 1u);

  // 2. Stationary / landed particle: same pos keeps head at time=0 while tail draws in and exits active list.
  const Vec3 landedPos = ref.back().pos;
  for(int step = 0; step < 12; ++step) {
    pool.tick(3, landedPos, 150, kMaxTrl);
    refTickTrail(ref, landedPos, 150, kMaxTrl);
    checkPointParity(pool.view(3), ref);
    }
  CHECK(ref.size() == 1u);
  CHECK(pool.activeCount() == 0u); // 1-point trail must not be active

  // Moving again re-activates cleanly.
  const Vec3 resumedPos = landedPos + Vec3(1.f, 0.f, 0.f);
  pool.tick(3, resumedPos, 16, kMaxTrl);
  refTickTrail(ref, resumedPos, 16, kMaxTrl);
  checkPointParity(pool.view(3), ref);
  CHECK(pool.activeCount() == 1u);

  // 3. Large dt >= maxTrlTime expires tail leaving only the latest point.
  const Vec3 jumpPos = resumedPos + Vec3(50.f, 0.f, 0.f);
  pool.tick(3, jumpPos, kMaxTrl + 50, kMaxTrl);
  refTickTrail(ref, jumpPos, kMaxTrl + 50, kMaxTrl);
  checkPointParity(pool.view(3), ref);
  CHECK(ref.size() == 1u);
  CHECK(pool.activeCount() == 0u);

  // 4. maxTrlTime == 0 clears immediately and leaves no active slots.
  pool.tick(3, jumpPos + Vec3(1.f, 0.f, 0.f), 16, 0);
  refTickTrail(ref, jumpPos + Vec3(1.f, 0.f, 0.f), 16, 0);
  checkPointParity(pool.view(3), ref);
  CHECK(ref.empty());
  CHECK(pool.activeCount() == 0u);

  // 5. resize() shrink clears active trails in dropped tail slots and returns rings to freelist.
  for(size_t p = 8; p < 16; ++p) {
    pool.tick(p, Vec3(float(p), 0.f, 0.f), 16, kMaxTrl);
    pool.tick(p, Vec3(float(p), 5.f, 0.f), 16, kMaxTrl);
    }
  CHECK(pool.activeCount() == 8u);
  const size_t poolBeforeShrink = pool.poolSize();
  pool.resize(8);
  CHECK(pool.activeCount() == 0u);
  CHECK(pool.slotCount() == 8u);
  // Out-of-range clear is a safe no-op.
  pool.clear(999);
  // Regrowing and spawning reuses existing rings without growing pool.
  pool.resize(16);
  for(size_t p = 8; p < 16; ++p) {
    pool.tick(p, Vec3(float(p), 1.f, 0.f), 16, kMaxTrl);
    pool.tick(p, Vec3(float(p), 2.f, 0.f), 16, kMaxTrl);
    }
  CHECK(pool.activeCount() == 8u);
  CHECK(pool.poolSize() == poolBeforeShrink);
  }

void testFuzzParityAndZeroSteadyStateAllocs() {
  constexpr size_t   kBlockSize = 64;
  constexpr size_t   kNumBlocks = 8;
  constexpr size_t   kMaxSlots  = kBlockSize * kNumBlocks;
  constexpr uint64_t kMaxTrl    = 240;
  constexpr float    kTrlWidth  = 12.5f;

  struct SimParticle final {
    PfxPerfContractAccess::ParState state;
    Vec3                            emitterPos;
    };

  std::vector<SimParticle>               particles(kMaxSlots);
  std::vector<std::vector<PfxTrailPoint>> refTrails(kMaxSlots);
  PfxTrailPool                           pool;
  pool.resize(kMaxSlots);

  std::vector<PfxState> actualSsbo;
  std::vector<PfxState> refSsbo;
  actualSsbo.reserve(kMaxSlots * 32u);
  refSsbo.reserve(kMaxSlots * 32u);

  std::mt19937 rng(0x2709CAFEu);

  auto stepOnce = [&](bool checkRef, bool doShrinkCycle) {
    const uint64_t dt = 16u + uint64_t(rng() % 17u); // 16..32 ms -> <= 16 trail points per particle

    // Spawn & kill particles across all blocks.
    for(size_t b = 0; b < kNumBlocks; ++b) {
      const size_t base = b * kBlockSize;
      for(size_t k = 0; k < 4; ++k) {
        const size_t idx = base + (rng() % kBlockSize);
        auto&        sp  = particles[idx];
        if(sp.state.life == 0) {
          sp.state.life    = uint16_t(120u + (rng() % 320u));
          sp.state.maxLife = sp.state.life;
          sp.state.pos     = Vec3(float(idx) * 3.f, 10.f, float(b) * 20.f);
          sp.state.dir     = Vec3(float(int(rng() % 9) - 4) * 0.1f, 0.05f, float(int(rng() % 9) - 4) * 0.1f);
          sp.state.landed  = false;
          sp.emitterPos    = Vec3(float(b) * 100.f, 0.f, 0.f);
          pool.clear(idx);
          if(checkRef)
            refTrails[idx].clear();
          }
        }
      }

    // Tick every live particle.
    for(size_t idx = 0; idx < kMaxSlots; ++idx) {
      auto& sp = particles[idx];
      if(sp.state.life == 0)
        continue;
      if(sp.state.life <= dt) {
        sp.state = {};
        pool.clear(idx);
        if(checkRef)
          refTrails[idx].clear();
        continue;
        }
      sp.state.life = uint16_t(sp.state.life - dt);
      if(!sp.state.landed) {
        sp.state.pos += sp.state.dir * float(dt);
        if((rng() % 40u) == 0u)
          sp.state.landed = true;
        }
      const Vec3 worldPos = sp.state.pos + sp.emitterPos;
      pool.tick(idx, worldPos, dt, kMaxTrl);
      if(checkRef)
        refTickTrail(refTrails[idx], worldPos, dt, kMaxTrl);
      }

    if(doShrinkCycle) {
      // Simulate tail block teardown + shrink + immediate realloc in steady state.
      const size_t tailStart = (kNumBlocks - 1u) * kBlockSize;
      for(size_t idx = tailStart; idx < kMaxSlots; ++idx) {
        particles[idx] = {};
        if(checkRef)
          refTrails[idx].clear();
        }
      pool.resize(tailStart);
      pool.resize(kMaxSlots);
      }

    // Build trail SSBO segments via active-only pool iteration.
    actualSsbo.clear();
    size_t visited = 0;
    size_t prevIdx = 0;
    bool   hasPrev = false;
    pool.forEachActive([&](size_t particleIdx, const PfxTrailPool::RingView& ring) {
      ++visited;
      if(hasPrev)
        CHECK(prevIdx < particleIdx);
      prevIdx = particleIdx;
      hasPrev = true;
      CHECK(particles[particleIdx].state.life != 0);
      CHECK(ring.size() >= 2u);
      const float maxT = float(std::min(kMaxTrl, ring[0].time));
      for(size_t r = 1; r < ring.size(); ++r) {
        PfxState st;
        buildTrailSegment(st, ring[r - 1], ring[r], maxT, kTrlWidth, Material::AlphaFunc::AdditiveLight);
        actualSsbo.push_back(st);
        }
      });
    CHECK(visited == pool.activeCount());

    if(checkRef) {
      refSsbo.clear();
      for(size_t idx = 0; idx < kMaxSlots; ++idx) {
        if(particles[idx].state.life == 0)
          continue;
        const auto& tr = refTrails[idx];
        if(tr.size() < 2u)
          continue;
        const float maxT = float(std::min(kMaxTrl, tr[0].time));
        for(size_t r = 1; r < tr.size(); ++r) {
          PfxState st;
          buildTrailSegment(st, tr[r - 1], tr[r], maxT, kTrlWidth, Material::AlphaFunc::AdditiveLight);
          refSsbo.push_back(st);
          }
        }
      checkSegmentParity(actualSsbo, refSsbo);
      }
    };

  // Phase 1: 400 warm-up frames with full reference parity.
  for(int frame = 0; frame < 400; ++frame)
    stepOnce(true, (frame % 80) == 79);

  // Saturate ALL kMaxSlots rings simultaneously to steady-state ring depth (>= 32 points) and
  // saturate activeSlots capacity to kMaxSlots, then return all rings to the freelist and run 50
  // frames so steady-state ScopedAllocCounter verifies 0 heap allocations across births, ticks,
  // deaths, shrink/regrow, and SSBO builds.
  for(size_t i = 0; i < kMaxSlots; ++i) {
    particles[i] = {};
    pool.clear(i);
    refTrails[i].clear();
    }
  for(size_t i = 0; i < kMaxSlots; ++i) {
    for(int p = 0; p < 20; ++p)
      pool.tick(i, Vec3(float(p), float(i), 0.f), 10, kMaxTrl);
    }
  CHECK(pool.activeCount() == kMaxSlots);
  for(size_t i = 0; i < kMaxSlots; ++i)
    pool.clear(i);
  CHECK(pool.activeCount() == 0u);
  const size_t warmedPoolSize = pool.poolSize();
  CHECK(warmedPoolSize == kMaxSlots);
  for(int frame = 0; frame < 50; ++frame)
    stepOnce(false, false);

  // Phase 2: 2,000 steady-state frames under ScopedAllocCounter -> 0 heap allocations!
  size_t steadyAllocs = 0;
  {
    ScopedAllocCounter counter;
    for(int frame = 0; frame < 2000; ++frame)
      stepOnce(false, (frame % 200) == 199);
    steadyAllocs = counter.count();
  }
  if(kAllocCountingEnabled)
    CHECK(steadyAllocs == 0u);
  CHECK(pool.poolSize() == warmedPoolSize);

  // Phase 3: Re-sync reference and verify 200 more frames of bit-exact segment parity after steady-state churn.
  for(size_t i = 0; i < kMaxSlots; ++i) {
    particles[i] = {};
    pool.clear(i);
    refTrails[i].clear();
    }
  CHECK(pool.activeCount() == 0u);
  for(int frame = 0; frame < 200; ++frame)
    stepOnce(true, (frame % 50) == 49);
  }

void testSparseLiveIterationSkipsDeadSlots() {
  constexpr size_t   kTotalSlots = 10000;
  constexpr uint64_t kMaxTrl     = 500;
  constexpr float    kTrlWidth   = 8.f;

  PfxTrailPool                            pool;
  std::vector<std::vector<PfxTrailPoint>> refTrails(kTotalSlots);
  pool.resize(kTotalSlots);

  // Spawn 400 particles across the 10,000-slot bucket (every 25th slot).
  for(size_t k = 0; k < 400; ++k) {
    const size_t idx = k * 25u;
    for(int step = 0; step < 4; ++step) {
      const Vec3 pos(float(idx), float(step) * 3.f, 0.f);
      pool.tick(idx, pos, 16, kMaxTrl);
      refTickTrail(refTrails[idx], pos, 16, kMaxTrl);
      }
    }
  CHECK(pool.activeCount() == 400u);

  // Kill 380 of them, leaving exactly 20 live trails scattered across [0..9999].
  for(size_t k = 0; k < 400; ++k) {
    if((k % 20u) == 0u)
      continue;
    const size_t idx = k * 25u;
    pool.clear(idx);
    refTrails[idx].clear();
    }

  // Also add 10 brand-new 1-point trails (must NOT be visited by forEachActive).
  for(size_t k = 0; k < 10; ++k) {
    const size_t idx = 7u + k * 900u;
    pool.tick(idx, Vec3(float(idx), 1.f, 0.f), 16, kMaxTrl);
    refTickTrail(refTrails[idx], Vec3(float(idx), 1.f, 0.f), 16, kMaxTrl);
    }

  CHECK(pool.activeCount() == 20u);

  std::vector<PfxState> actualSsbo;
  std::vector<PfxState> refSsbo;
  size_t                visited = 0;
  size_t                prevIdx = 0;
  bool                  hasPrev = false;

  pool.forEachActive([&](size_t particleIdx, const PfxTrailPool::RingView& ring) {
    ++visited;
    if(hasPrev)
      CHECK(prevIdx < particleIdx);
    prevIdx = particleIdx;
    hasPrev = true;
    CHECK(ring.size() == 4u);
    const float maxT = float(std::min(kMaxTrl, ring[0].time));
    for(size_t r = 1; r < ring.size(); ++r) {
      PfxState st;
      buildTrailSegment(st, ring[r - 1], ring[r], maxT, kTrlWidth, Material::AlphaFunc::Transparent);
      actualSsbo.push_back(st);
      }
    });

  CHECK(visited == 20u); // Strictly 20 live trails, NOT 10,000 dead slots or 10 1-point trails.

  for(size_t idx = 0; idx < kTotalSlots; ++idx) {
    const auto& tr = refTrails[idx];
    if(tr.size() < 2u)
      continue;
    const float maxT = float(std::min(kMaxTrl, tr[0].time));
    for(size_t r = 1; r < tr.size(); ++r) {
      PfxState st;
      buildTrailSegment(st, tr[r - 1], tr[r], maxT, kTrlWidth, Material::AlphaFunc::Transparent);
      refSsbo.push_back(st);
      }
    }
  checkSegmentParity(actualSsbo, refSsbo);
  CHECK(actualSsbo.size() == 20u * 3u);
  }

} // namespace

#if !GOTHIC_PFX_PERF_HAS_ASAN
void* operator new(std::size_t n) { return countedAlloc(n, alignof(std::max_align_t)); }
void* operator new[](std::size_t n) { return countedAlloc(n, alignof(std::max_align_t)); }
void* operator new(std::size_t n, std::align_val_t al) { return countedAlloc(n, size_t(al)); }
void* operator new[](std::size_t n, std::align_val_t al) { return countedAlloc(n, size_t(al)); }
void  operator delete(void* p) noexcept { std::free(p); }
void  operator delete[](void* p) noexcept { std::free(p); }
void  operator delete(void* p, std::size_t) noexcept { std::free(p); }
void  operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void  operator delete(void* p, std::align_val_t al) noexcept { releaseAligned(p, size_t(al)); }
void  operator delete[](void* p, std::align_val_t al) noexcept { releaseAligned(p, size_t(al)); }
void  operator delete(void* p, std::size_t, std::align_val_t al) noexcept { releaseAligned(p, size_t(al)); }
void  operator delete[](void* p, std::size_t, std::align_val_t al) noexcept { releaseAligned(p, size_t(al)); }
#endif

int main() {
  testRingWrapGrowAndEdgeCases();
  testFuzzParityAndZeroSteadyStateAllocs();
  testSparseLiveIterationSkipsDeadSlots();

  if(g_failCount != 0) {
    std::fprintf(stderr, "FAIL: %d pfx-perf contract check(s) failed\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::printf("PASS: gothic-pfx-perf-contract (sizeof(PfxBucket::ParState)=%zu <= 32)\n",
              sizeof(PfxPerfContractAccess::ParState));
  return EXIT_SUCCESS;
  }
