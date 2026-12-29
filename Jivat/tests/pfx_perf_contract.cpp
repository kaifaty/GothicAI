// Headless CPU-only contract test for #2709 & #2955 (`PfxBucket` compact ParState, on-demand
// `PfxTrailPool`, intrusive `liveEmitters`, swap-tail dense particles, per-bucket PCG32 `PfxRng`,
// and 4-wide SIMD `PfxPointLightsSoA`):
//   - Compile-time sizeof(PfxBucket::ParState) <= 32 B and trivial destructibility (no embedded std::vector)
//   - Ring buffer wrap-around growth (8 -> 16 -> 32 -> 64 while head != 0), landed/stationary draw-in,
//     maxTrlTime == 0, dt > maxTrlTime, resize() shrink/regrow cleanup, and moveSlot() swap-tail hooks
//   - Randomized birth/move/land/death/build cycles under ScopedAllocCounter:
//     0 steady-state heap allocations and bit-exact PfxBucket::PfxState trail segment parity vs std::vector<Trail>
//   - Sparse 10,000-slot bucket verification: forEachActive visits only live (>= 2-point) trail slots
//     in exact ascending particle-index order, skipping dead slots and 1-point trails
//   - Live emitter state machine (common + decal) & swap-tail dense particle compaction with stable ParState::seed
//   - Per-bucket PfxRng determinism, strict [0, 1) range, and 4-thread parallel safety
//   - PfxPointLightsSoA 4-wide SIMD vs scalar parity (< 1e-5) + 0 steady-state allocations
//   - Paired A/B/B/A microbenchmarks for live emitter scan, dense particle tick/build, and SIMD pointLightAt.
// CPU only: no GPU device, no Gothic II assets.

#include "graphics/pfx/pfxbucket.h"
#include "graphics/pfx/pfxtrails.h"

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
#include <limits>
#include <new>
#include <random>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

struct PfxPerfContractAccess final {
  using AllocState        = PfxBucket::AllocState;
  using ImplEmitter       = PfxBucket::ImplEmitter;
  using ParState          = PfxBucket::ParState;
  using Trail             = PfxBucket::Trail;
  using PfxState          = PfxBucket::PfxState;
  using PfxRng            = PfxBucket::PfxRng;
  using PfxPointLightsSoA = PfxBucket::PfxPointLightsSoA;

  static constexpr uint32_t kInvalidLivePos = PfxBucket::kInvalidLivePos;

  static bool emitterNeedsTick(const ImplEmitter& e, bool isDecal, size_t blockCount) noexcept {
    return PfxBucket::emitterNeedsTick(e, isDecal, blockCount);
    }

  static void syncLiveList(std::vector<uint32_t>& liveList, uint32_t id, uint32_t& posSlot, bool needLive,
                           std::vector<ImplEmitter>& allEmitters) {
    PfxBucket::syncLiveList(liveList, id, posSlot, needLive, allEmitters);
    }

  static void swapTailKillParticle(std::vector<ParState>& particles, PfxTrailPool* trails,
                                   size_t offset, size_t& count, size_t& liveTotal, size_t localIdx) noexcept {
    PfxBucket::swapTailKillParticle(particles, trails, offset, count, liveTotal, localIdx);
    }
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

void testTrailPoolMoveSlotAndSwapTailFuzz() {
  constexpr uint64_t kMaxTrl   = 300;
  constexpr float    kTrlWidth = 10.f;

  // 1. Deterministic edge cases for PfxTrailPool::moveSlot(dst, src).
  {
    PfxTrailPool pool;
    pool.resize(8);

    // Populate slots 1, 3, 5 with active (>= 2-pt) trails and slot 6 with a 1-pt trail.
    for(size_t s : {size_t(1), size_t(3), size_t(5)}) {
      pool.tick(s, Vec3(float(s), 0.f, 0.f), 16, kMaxTrl);
      pool.tick(s, Vec3(float(s), 4.f, 0.f), 16, kMaxTrl);
      pool.tick(s, Vec3(float(s), 9.f, 0.f), 16, kMaxTrl);
      }
    pool.tick(6, Vec3(60.f, 0.f, 0.f), 16, kMaxTrl);
    CHECK(pool.activeCount() == 3u);

    // Case A: dst active, src active AND src == activeSlots.back() (5 is last added).
    pool.moveSlot(1, 5);
    CHECK(pool.activeCount() == 2u);
    CHECK(pool.view(5).size() == 0u);
    CHECK(pool.view(1).size() == 3u);
    CHECK(pool.view(1)[0].pos == Vec3(5.f, 0.f, 0.f));
    CHECK(pool.view(1)[2].pos == Vec3(5.f, 9.f, 0.f));
    {
      std::vector<size_t> order;
      pool.forEachActive([&](size_t idx, const PfxTrailPool::RingView&) { order.push_back(idx); });
      CHECK(order.size() == 2u && order[0] == 1u && order[1] == 3u);
    }

    // Case B: dst active (3), src is a 1-point non-active ring (6).
    pool.moveSlot(3, 6);
    CHECK(pool.activeCount() == 1u);
    CHECK(pool.view(6).size() == 0u);
    CHECK(pool.view(3).size() == 1u);
    CHECK(pool.view(3)[0].pos == Vec3(60.f, 0.f, 0.f));
    // Advancing slot 3 promotes its moved 1-pt ring to active cleanly.
    pool.tick(3, Vec3(61.f, 1.f, 0.f), 16, kMaxTrl);
    CHECK(pool.activeCount() == 2u);
    CHECK(pool.view(3).size() == 2u);

    // Case C: dst empty (2), src active (3) -> check ascending order [1, 2] after moveSlot invalidates activeSorted.
    pool.moveSlot(2, 3);
    CHECK(pool.activeCount() == 2u);
    CHECK(pool.view(3).size() == 0u);
    CHECK(pool.view(2).size() == 2u);
    CHECK(pool.view(2)[1].pos == Vec3(61.f, 1.f, 0.f));
    {
      std::vector<size_t> order;
      pool.forEachActive([&](size_t idx, const PfxTrailPool::RingView&) { order.push_back(idx); });
      CHECK(order.size() == 2u && order[0] == 1u && order[1] == 2u);
    }

    // Case D: dst active (2), src empty (7) -> clears dst.
    pool.moveSlot(2, 7);
    CHECK(pool.activeCount() == 1u);
    CHECK(pool.view(2).size() == 0u);

    // Case E: dst == src (1, 1) -> clears slot 1.
    pool.moveSlot(1, 1);
    CHECK(pool.activeCount() == 0u);
    CHECK(pool.view(1).size() == 0u);

    // Case F: out-of-range dst with valid active src clears src cleanly; out-of-range src is a safe no-op.
    pool.tick(4, Vec3(1.f, 0.f, 0.f), 16, kMaxTrl);
    pool.tick(4, Vec3(2.f, 0.f, 0.f), 16, kMaxTrl);
    CHECK(pool.activeCount() == 1u);
    pool.moveSlot(99, 4);
    CHECK(pool.activeCount() == 0u);
    CHECK(pool.view(4).size() == 0u);
    pool.moveSlot(99, 100);
    pool.moveSlot(0, 100);
    CHECK(pool.activeCount() == 0u);
  }

  // 2. Randomized swap-tail particle + trail compaction fuzz with 0 steady-state allocations.
  constexpr size_t kBlockSize = 32;
  constexpr size_t kNumBlocks = 4;
  constexpr size_t kTotal     = kBlockSize * kNumBlocks;

  struct BlockSim final {
    size_t offset = 0;
    size_t count  = 0;
    };

  std::vector<PfxPerfContractAccess::ParState> particles(kTotal);
  std::vector<std::vector<PfxTrailPoint>>      refTrails(kTotal);
  std::vector<BlockSim>                        blocks(kNumBlocks);
  for(size_t b = 0; b < kNumBlocks; ++b)
    blocks[b].offset = b * kBlockSize;

  PfxTrailPool pool;
  pool.resize(kTotal);

  size_t                liveTotal = 0;
  std::vector<PfxState> actualSsbo;
  std::vector<PfxState> refSsbo;
  actualSsbo.reserve(kTotal * 24u);
  refSsbo.reserve(kTotal * 24u);

  PfxPerfContractAccess::PfxRng rng;
  rng.seed(0x2955BEEFULL, 7u);

  auto stepFuzz = [&](bool checkRef) {
    const uint64_t dt = 16u + uint64_t(rng.nextU32() % 17u);

    for(size_t b = 0; b < kNumBlocks; ++b) {
      auto& blk = blocks[b];

      // Tick existing dense [0, blk.count) particles with swap-tail death.
      for(size_t i = 0; i < blk.count; ) {
        const size_t idx = blk.offset + i;
        auto&        ps  = particles[idx];
        CHECK(ps.life != 0);
        if(ps.life <= dt) {
          const size_t lastIdx = blk.offset + blk.count - 1u;
          PfxPerfContractAccess::swapTailKillParticle(particles, &pool, blk.offset, blk.count, liveTotal, i);
          if(checkRef) {
            if(idx != lastIdx)
              refTrails[idx] = std::move(refTrails[lastIdx]);
            refTrails[lastIdx].clear();
            }
          continue;
          }
        ps.life = uint16_t(ps.life - dt);
        ps.pos += ps.dir * float(dt);
        pool.tick(idx, ps.pos, dt, kMaxTrl);
        if(checkRef)
          refTickTrail(refTrails[idx], ps.pos, dt, kMaxTrl);
        ++i;
        }

      // Emit 0..4 new particles at dense tail [offset + count).
      const size_t want = size_t(rng.nextU32() % 5u);
      for(size_t n = 0; n < want && blk.count < kBlockSize; ++n) {
        const size_t dst = blk.offset + blk.count;
        auto&        ps  = particles[dst];
        // Inject occasional stillborn (life == 0) to verify dense tail remains clean.
        const bool stillborn = (rng.nextU32() % 19u) == 0u;
        ps.life    = stillborn ? uint16_t(0) : uint16_t(80u + (rng.nextU32() % 240u));
        ps.maxLife = ps.life;
        ps.pos     = Vec3(float(b) * 100.f + rng.nextFloat() * 10.f, 5.f, rng.nextFloat() * 10.f);
        ps.dir     = Vec3((rng.nextFloat() - 0.5f) * 0.2f, 0.05f, (rng.nextFloat() - 0.5f) * 0.2f);
        ps.seed    = uint16_t(rng.nextU32() >> 16u);
        ps.landed  = false;
        pool.clear(dst);
        if(checkRef)
          refTrails[dst].clear();
        if(ps.life != 0) {
          ++blk.count;
          ++liveTotal;
          } else {
          ps = {};
          }
        }

      // Verify strict dense invariant on every block.
      for(size_t i = 0; i < blk.count; ++i)
        CHECK(particles[blk.offset + i].life != 0);
      for(size_t i = blk.count; i < kBlockSize; ++i) {
        CHECK(particles[blk.offset + i].life == 0);
        CHECK(pool.view(blk.offset + i).size() == 0u);
        }
      }

    // Verify liveTotal matches sum of block counts.
    size_t sumCounts = 0;
    for(const auto& blk : blocks)
      sumCounts += blk.count;
    CHECK(liveTotal == sumCounts);

    // Build trail SSBO via active-only iteration and check ordering + parity.
    actualSsbo.clear();
    size_t prevIdx = 0;
    bool   hasPrev = false;
    size_t visited = 0;
    pool.forEachActive([&](size_t particleIdx, const PfxTrailPool::RingView& ring) {
      ++visited;
      if(hasPrev)
        CHECK(prevIdx < particleIdx);
      prevIdx = particleIdx;
      hasPrev = true;
      CHECK(particles[particleIdx].life != 0);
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
      for(size_t idx = 0; idx < kTotal; ++idx) {
        if(particles[idx].life == 0)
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

  // Phase 1: 300 frames with full reference parity.
  for(int f = 0; f < 300; ++f)
    stepFuzz(true);

  // Warm pool rings to max depth and activeSlots capacity to kTotal so steady state does 0 allocs.
  for(size_t i = 0; i < kTotal; ++i) {
    particles[i] = {};
    pool.clear(i);
    refTrails[i].clear();
    }
  for(auto& blk : blocks)
    blk.count = 0;
  liveTotal = 0;
  for(size_t i = 0; i < kTotal; ++i) {
    for(int p = 0; p < 24; ++p)
      pool.tick(i, Vec3(float(p), float(i), 0.f), 10, kMaxTrl);
    }
  for(size_t i = 0; i < kTotal; ++i)
    pool.clear(i);
  for(int f = 0; f < 40; ++f)
    stepFuzz(false);

  // Phase 2: 1,000 steady-state swap-tail frames under ScopedAllocCounter -> 0 heap allocations.
  size_t steadyAllocs = 0;
  {
    ScopedAllocCounter counter;
    for(int f = 0; f < 1000; ++f)
      stepFuzz(false);
    steadyAllocs = counter.count();
  }
  if(kAllocCountingEnabled)
    CHECK(steadyAllocs == 0u);
  }

void testLiveEmitterStateMachineAndZeroDeadVisits() {
  using AllocState  = PfxPerfContractAccess::AllocState;
  using ImplEmitter = PfxPerfContractAccess::ImplEmitter;

  // 1. Common bucket state machine: 1,000 emitters, only active / fading / block-holding stay live.
  {
    constexpr size_t kEmitters = 1000;
    std::vector<ImplEmitter> impl(kEmitters);
    std::vector<uint32_t>    liveEmitters;
    liveEmitters.reserve(kEmitters);

    auto sync = [&](size_t id, size_t blockCount) {
      auto&      e        = impl[id];
      const bool needLive = PfxPerfContractAccess::emitterNeedsTick(e, false, blockCount);
      if(!needLive)
        e.carried = false;
      PfxPerfContractAccess::syncLiveList(liveEmitters, uint32_t(id), e.livePos, needLive, impl);
      };

    // All start S_Inactive with no block -> 0 live emitters.
    for(size_t i = 0; i < kEmitters; ++i) {
      impl[i].st      = AllocState::S_Inactive;
      impl[i].block   = size_t(-1);
      impl[i].livePos = PfxPerfContractAccess::kInvalidLivePos;
      sync(i, 0u);
      }
    CHECK(liveEmitters.empty());

    // Activate 24 emitters.
    for(size_t k = 0; k < 24; ++k) {
      const size_t id = k * 40u + 7u;
      impl[id].st      = AllocState::S_Active;
      impl[id].carried = true;
      sync(id, 0u);
      }
    CHECK(liveEmitters.size() == 24u);

    // Attach blocks to first 12 and deactivate -> must STAY live while block != -1.
    for(size_t k = 0; k < 12; ++k) {
      const size_t id = k * 40u + 7u;
      impl[id].block = k;
      impl[id].st    = AllocState::S_Inactive;
      sync(id, 5u);
      CHECK(impl[id].livePos != PfxPerfContractAccess::kInvalidLivePos);
      }
    CHECK(liveEmitters.size() == 24u);

    // Deactivate next 4 WITHOUT block -> must leave liveEmitters & reset carried.
    for(size_t k = 12; k < 16; ++k) {
      const size_t id = k * 40u + 7u;
      impl[id].st = AllocState::S_Inactive;
      sync(id, 0u);
      CHECK(impl[id].livePos == PfxPerfContractAccess::kInvalidLivePos);
      CHECK(!impl[id].carried);
      }
    CHECK(liveEmitters.size() == 20u);

    // Reverse swap-tail iteration over liveEmitters while releasing S_Fade, freeing blocks on S_Inactive,
    // keeping S_Active emitters in place, and self-spawning a new S_Active child (slot 999) into liveEmitters
    // -> every pre-existing live emitter visited exactly once, newly spawned child waits until next tick,
    // and 0 dead emitters visited.
    for(size_t k = 0; k < 6; ++k) {
      const size_t id = k * 40u + 7u;
      impl[id].st = AllocState::S_Fade;
      sync(id, 5u);
      }
    std::vector<uint32_t> visitCount(kEmitters, 0u);
    size_t                totalVisited = 0;
    bool                  spawnedChild = false;
    for(size_t li = liveEmitters.size(); li-- > 0; ) {
      if(li >= liveEmitters.size())
        continue;
      const uint32_t id = liveEmitters[li];
      ++totalVisited;
      ++visitCount[id];
      auto& e = impl[id];
      CHECK(e.st != AllocState::S_Free);
      if(e.st == AllocState::S_Active && !spawnedChild) {
        spawnedChild     = true;
        impl[999u].st    = AllocState::S_Active;
        impl[999u].block = size_t(-1);
        sync(999u, 0u);
        }
      if(e.st == AllocState::S_Fade) {
        e.block = size_t(-1);
        e.st    = AllocState::S_Free;
        sync(id, 0u);
        } else if(e.st == AllocState::S_Inactive) {
        e.block = size_t(-1);
        sync(id, 0u);
        }
      }
    CHECK(spawnedChild);
    CHECK(visitCount[999u] == 0u); // Newly self-spawned child must NOT be double-ticked in the same tick.
    CHECK(totalVisited == 20u);
    CHECK(liveEmitters.size() == 9u); // 8 remaining S_Active emitters + 1 newly spawned child.
    for(size_t i = 0; i < kEmitters; ++i) {
      CHECK(visitCount[i] <= 1u);
      if(impl[i].livePos != PfxPerfContractAccess::kInvalidLivePos) {
        CHECK(impl[i].livePos < liveEmitters.size());
        CHECK(liveEmitters[impl[i].livePos] == uint32_t(i));
        }
      }

    // 1,000 steady-state activate/deactivate/fade transitions under ScopedAllocCounter -> 0 allocs.
    size_t steadyAllocs = 0;
    {
      ScopedAllocCounter counter;
      for(uint32_t step = 0; step < 1000u; ++step) {
        const size_t id = size_t((step * 37u) % kEmitters);
        impl[id].st = AllocState::S_Active;
        sync(id, 0u);
        impl[id].block = 1u;
        impl[id].st    = AllocState::S_Fade;
        sync(id, 1u);
        impl[id].block = size_t(-1);
        impl[id].st    = AllocState::S_Free;
        sync(id, 0u);
        }
      steadyAllocs = counter.count();
    }
    if(kAllocCountingEnabled)
      CHECK(steadyAllocs == 0u);
  }

  // 2. Decal bucket state machine: settles to 0 live emitters after spawning 1 particle, re-enters on S_Fade.
  {
    constexpr size_t kDecals = 500;
    std::vector<ImplEmitter> impl(kDecals);
    std::vector<size_t>      blockCount(kDecals, 0u);
    std::vector<uint32_t>    liveEmitters;
    liveEmitters.reserve(kDecals);

    auto sync = [&](size_t id) {
      auto&      e        = impl[id];
      const bool needLive = PfxPerfContractAccess::emitterNeedsTick(e, true, blockCount[id]);
      PfxPerfContractAccess::syncLiveList(liveEmitters, uint32_t(id), e.livePos, needLive, impl);
      };

    for(size_t i = 0; i < kDecals; ++i) {
      impl[i].st      = AllocState::S_Inactive;
      impl[i].block   = size_t(-1);
      impl[i].livePos = PfxPerfContractAccess::kInvalidLivePos;
      sync(i);
      }
    CHECK(liveEmitters.size() == kDecals);

    // Tick 1: every decal allocates block & emits 1 particle -> settles out of liveEmitters.
    size_t spawned = 0;
    for(size_t li = liveEmitters.size(); li-- > 0; ) {
      const uint32_t id = liveEmitters[li];
      impl[id].block = id;
      blockCount[id] = 1u;
      sync(id);
      ++spawned;
      }
    CHECK(spawned == kDecals);
    CHECK(liveEmitters.empty()); // Steady-state decal ticks visit 0 emitters!

    // Destroy 50 decals -> S_Fade re-enters liveEmitters and cleans up.
    for(size_t k = 0; k < 50; ++k) {
      const size_t id = k * 9u + 3u;
      impl[id].st = AllocState::S_Fade;
      sync(id);
      }
    CHECK(liveEmitters.size() == 50u);
    size_t faded = 0;
    for(size_t li = liveEmitters.size(); li-- > 0; ) {
      const uint32_t id = liveEmitters[li];
      CHECK(impl[id].st == AllocState::S_Fade);
      blockCount[id] = 0u;
      impl[id].block = size_t(-1);
      impl[id].st    = AllocState::S_Free;
      sync(id);
      ++faded;
      }
    CHECK(faded == 50u);
    CHECK(liveEmitters.empty());
  }
  }

void testDenseSwapTailCompactionAndFlipSeedStability() {
  constexpr size_t kOffset    = 16;
  constexpr size_t kBlockSize = 16;
  std::vector<PfxPerfContractAccess::ParState> particles(kOffset + kBlockSize);
  size_t count     = 0;
  size_t liveTotal = 0;

  // Populate 6 distinct particles with unique flipbook seeds and positions.
  for(size_t i = 0; i < 6; ++i) {
    auto& ps   = particles[kOffset + i];
    ps.life    = uint16_t(100u + i * 10u);
    ps.maxLife = uint16_t(200u + i * 10u);
    ps.pos     = Vec3(float(i) * 5.f, float(i), 0.f);
    ps.dir     = Vec3(0.f, 1.f, 0.f);
    ps.seed    = uint16_t(0x1000u + i * 0x111u);
    ++count;
    ++liveTotal;
    }

  auto flipSeedOf = [](const PfxPerfContractAccess::ParState& ps) noexcept -> uint32_t {
    return uint32_t(ps.seed) * 2654435761u ^ uint32_t(ps.maxLife) * 40503u;
    };

  const uint32_t origSeed5 = flipSeedOf(particles[kOffset + 5]);
  const uint32_t origSeed4 = flipSeedOf(particles[kOffset + 4]);
  const uint32_t origSeed3 = flipSeedOf(particles[kOffset + 3]);

  // Kill first (0): tail (5) moves to slot 0, preserving its flipbook seed!
  PfxPerfContractAccess::swapTailKillParticle(particles, nullptr, kOffset, count, liveTotal, 0u);
  CHECK(count == 5u);
  CHECK(liveTotal == 5u);
  CHECK(flipSeedOf(particles[kOffset + 0]) == origSeed5);
  CHECK(particles[kOffset + 0].pos == Vec3(25.f, 5.f, 0.f));
  CHECK(particles[kOffset + 5].life == 0u);

  // Kill middle (2): tail (4) moves to slot 2, preserving its flipbook seed!
  PfxPerfContractAccess::swapTailKillParticle(particles, nullptr, kOffset, count, liveTotal, 2u);
  CHECK(count == 4u);
  CHECK(liveTotal == 4u);
  CHECK(flipSeedOf(particles[kOffset + 2]) == origSeed4);
  CHECK(particles[kOffset + 4].life == 0u);

  // Kill last (3): slot 3 cleared directly; slot 0..2 untouched.
  CHECK(flipSeedOf(particles[kOffset + 3]) == origSeed3);
  PfxPerfContractAccess::swapTailKillParticle(particles, nullptr, kOffset, count, liveTotal, 3u);
  CHECK(count == 3u);
  CHECK(liveTotal == 3u);
  CHECK(particles[kOffset + 3].life == 0u);
  CHECK(flipSeedOf(particles[kOffset + 0]) == origSeed5);
  CHECK(flipSeedOf(particles[kOffset + 2]) == origSeed4);

  // Drain all remaining.
  while(count > 0)
    PfxPerfContractAccess::swapTailKillParticle(particles, nullptr, kOffset, count, liveTotal, 0u);
  CHECK(count == 0u);
  CHECK(liveTotal == 0u);
  for(size_t i = 0; i < kBlockSize; ++i)
    CHECK(particles[kOffset + i].life == 0u);
  }

void testPfxRngDeterminismRangeAndThreads() {
  using PfxRng = PfxPerfContractAccess::PfxRng;

  // 1. Determinism and stream independence.
  PfxRng a, b, c;
  a.seed(0x123456789ABCDEF0ULL, 1u);
  b.seed(0x123456789ABCDEF0ULL, 1u);
  c.seed(0x123456789ABCDEF0ULL, 2u);
  size_t diffCount = 0;
  for(int i = 0; i < 4096; ++i) {
    const uint32_t va = a.nextU32();
    const uint32_t vb = b.nextU32();
    const uint32_t vc = c.nextU32();
    CHECK(va == vb);
    if(va != vc)
      ++diffCount;
    }
  CHECK(diffCount > 4000u);

  // 1b. Zero-seed sanity: seed(0, 0) must still yield varied values in strict [0, 1).
  {
    PfxRng z;
    z.seed(0u, 0u);
    uint32_t first = z.nextU32();
    bool     anyDiff = false;
    for(int i = 0; i < 64; ++i) {
      const float f = z.nextFloat();
      CHECK(f >= 0.f && f < 1.f);
      if(z.nextU32() != first)
        anyDiff = true;
      }
    CHECK(anyDiff);
  }

  // 2. Strict [0.f, 1.f) range and non-degenerate distribution.
  double sum  = 0.0;
  float  minV = 1.f;
  float  maxV = 0.f;
  for(int i = 0; i < 100000; ++i) {
    const float f = a.nextFloat();
    CHECK(f >= 0.f && f < 1.f);
    sum += double(f);
    if(f < minV)
      minV = f;
    if(f > maxV)
      maxV = f;
    }
  const double mean = sum / 100000.0;
  CHECK(mean > 0.48 && mean < 0.52);
  CHECK(minV < 0.01f && maxV > 0.99f);

  // 3. 4-thread parallel safety: independent per-bucket RNGs match serial golden checksums bit-for-bit.
  constexpr size_t kThreads = 4;
  constexpr int    kDraws   = 50000;
  std::array<uint64_t, kThreads> expected{};
  std::array<uint64_t, kThreads> observed{};
  for(size_t t = 0; t < kThreads; ++t) {
    PfxRng r;
    r.seed(0x9e3779b97f4a7c15ULL * (t + 1u), t + 10u);
    uint64_t acc = 0;
    for(int i = 0; i < kDraws; ++i)
      acc = (acc * 1315423911ULL) ^ uint64_t(r.nextU32());
    expected[t] = acc;
    }
  std::vector<std::thread> workers;
  workers.reserve(kThreads);
  for(size_t t = 0; t < kThreads; ++t) {
    workers.emplace_back([&, t]() {
      PfxRng r;
      r.seed(0x9e3779b97f4a7c15ULL * (t + 1u), t + 10u);
      uint64_t acc = 0;
      for(int i = 0; i < kDraws; ++i)
        acc = (acc * 1315423911ULL) ^ uint64_t(r.nextU32());
      observed[t] = acc;
      });
    }
  for(auto& w : workers)
    w.join();
  for(size_t t = 0; t < kThreads; ++t)
    CHECK(observed[t] == expected[t]);
  }

Vec3 refPointLightAt(const std::vector<LightGroup::Near>& lights, const Vec3& at) {
  Vec3 sum;
  for(const auto& l : lights) {
    if(l.range <= 0.f)
      continue;
    const float factor = (l.pos - at).quadLength() / (l.range * l.range);
    if(factor >= 1.f)
      continue;
    const float smooth = 1.f - factor * factor;
    sum += l.color * (0.25f / std::max(factor, 0.02f) * smooth * smooth);
    }
  return sum;
  }

void testPointLightsSoASimdParityAndZeroAllocs() {
  PfxPerfContractAccess::PfxPointLightsSoA soa;
  PfxPerfContractAccess::PfxRng            rng;
  rng.seed(0x51A0D00DULL, 3u);

  auto checkVecClose = [](const Vec3& a, const Vec3& b, float eps) {
    CHECK(std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z));
    CHECK(std::fabs(a.x - b.x) <= eps);
    CHECK(std::fabs(a.y - b.y) <= eps);
    CHECK(std::fabs(a.z - b.z) <= eps);
    };

  // 1. Explicit edge cases: 0 lights, range == 0 & subnormal range at exact pos & away,
  //    factor clamp (0, 0.01, 0.02, 0.25, 0.999, 1.0, >1.0), and NaN query parity.
  {
    std::vector<LightGroup::Near> lights;
    soa.pack(lights);
    checkVecClose(soa.evalSimd(Vec3(0.f, 0.f, 0.f)), Vec3(), 1e-6f);

    lights.push_back({Vec3(0.f, 0.f, 0.f), 0.f, Vec3(10.f, 20.f, 30.f)});     // degenerate range == 0 at query
    lights.push_back({Vec3(50.f, 0.f, 0.f), 0.f, Vec3(5.f, 5.f, 5.f)});       // degenerate range == 0 away
    lights.push_back({Vec3(0.f, 0.f, 0.f), 1e-19f, Vec3(4.f, 4.f, 4.f)});     // subnormal r^2 -> invR2 overflows to +Inf
    lights.push_back({Vec3(0.f, 0.f, 0.f), 100.f, Vec3(1.f, 0.5f, 0.25f)});   // factor = 0 (clamped to 0.02)
    lights.push_back({Vec3(10.f, 0.f, 0.f), 100.f, Vec3(0.8f, 0.4f, 0.2f)});  // factor = 0.01 (clamped to 0.02)
    lights.push_back({Vec3(std::sqrt(200.f), 0.f, 0.f), 100.f, Vec3(0.6f, 0.3f, 0.1f)}); // factor = 0.02 boundary
    lights.push_back({Vec3(std::sqrt(9990.f), 0.f, 0.f), 100.f, Vec3(1.f, 1.f, 1.f)});   // factor = 0.999 near edge
    lights.push_back({Vec3(100.f, 0.f, 0.f), 100.f, Vec3(2.f, 2.f, 2.f)});    // factor = 1.0 (excluded)
    lights.push_back({Vec3(200.f, 0.f, 0.f), 100.f, Vec3(2.f, 2.f, 2.f)});    // factor = 4.0 (excluded)
    lights.push_back({Vec3(50.f, 0.f, 0.f), 100.f, Vec3(0.3f, 0.6f, 0.9f)});  // factor = 0.25 (active)
    soa.pack(lights);

    const Vec3 q(0.f, 0.f, 0.f);
    // Reference excludes non-finite invRangeSq (subnormal range 1e-19f at exact pos).
    std::vector<LightGroup::Near> finiteLights;
    for(const auto& l : lights) {
      const float r2 = l.range * l.range;
      if(r2 > 0.f && std::isfinite(1.f / r2))
        finiteLights.push_back(l);
      }
    const Vec3 ref  = refPointLightAt(finiteLights, q);
    const Vec3 scal = soa.evalScalar(q);
    const Vec3 simd = soa.evalSimd(q);
    checkVecClose(scal, ref, 1e-5f);
    checkVecClose(simd, ref, 1e-5f);
    checkVecClose(simd, scal, 1e-5f);

    // NaN query point must produce finite {0, 0, 0} in both evalScalar and evalSimd.
    const float qNan = std::numeric_limits<float>::quiet_NaN();
    const Vec3  nanQ(qNan, 0.f, 0.f);
    checkVecClose(soa.evalScalar(nanQ), Vec3(), 1e-6f);
    checkVecClose(soa.evalSimd(nanQ), Vec3(), 1e-6f);

    // All-lanes-out-of-range early-skip check.
    const Vec3 farQ(10000.f, 10000.f, 10000.f);
    checkVecClose(soa.evalSimd(farQ), Vec3(), 1e-6f);
  }

  // 2. Sweep light counts 0, 1, 2, 3, 4, 5, 7, 8, 13, 32 over 64 query positions each.
  float maxErr = 0.f;
  for(size_t nLights : {size_t(0), size_t(1), size_t(2), size_t(3), size_t(4), size_t(5),
                        size_t(7), size_t(8), size_t(13), size_t(32)}) {
    std::vector<LightGroup::Near> lights(nLights);
    for(size_t i = 0; i < nLights; ++i) {
      lights[i].pos   = Vec3((rng.nextFloat() - 0.5f) * 500.f,
                             (rng.nextFloat() - 0.5f) * 200.f,
                             (rng.nextFloat() - 0.5f) * 500.f);
      lights[i].range = (i % 11u == 10u) ? 0.f : (80.f + rng.nextFloat() * 320.f);
      lights[i].color = Vec3(rng.nextFloat() * 2.f, rng.nextFloat() * 2.f, rng.nextFloat() * 2.f);
      }
    soa.pack(lights);
    for(int qIdx = 0; qIdx < 64; ++qIdx) {
      const Vec3 at((rng.nextFloat() - 0.5f) * 400.f,
                    (rng.nextFloat() - 0.5f) * 160.f,
                    (rng.nextFloat() - 0.5f) * 400.f);
      const Vec3 ref  = refPointLightAt(lights, at);
      const Vec3 scal = soa.evalScalar(at);
      const Vec3 simd = soa.evalSimd(at);
      maxErr = std::max(maxErr, std::fabs(simd.x - ref.x));
      maxErr = std::max(maxErr, std::fabs(simd.y - ref.y));
      maxErr = std::max(maxErr, std::fabs(simd.z - ref.z));
      checkVecClose(scal, ref, 1e-5f);
      checkVecClose(simd, ref, 1e-5f);
      }
    }
  CHECK(maxErr < 1e-5f);

  // 3. Steady-state pack + evalSimd does 0 heap allocations once SoA capacity is warmed.
  std::vector<LightGroup::Near> steadyLights(16);
  for(size_t i = 0; i < steadyLights.size(); ++i) {
    steadyLights[i].pos   = Vec3(float(i) * 20.f, 10.f, -float(i) * 15.f);
    steadyLights[i].range = 250.f;
    steadyLights[i].color = Vec3(1.f, 0.7f, 0.3f);
    }
  soa.pack(steadyLights); // warm to 16 (already warmed to 32 above)

  size_t steadyAllocs = 0;
  float  sink         = 0.f;
  {
    ScopedAllocCounter counter;
    for(int iter = 0; iter < 500; ++iter) {
      soa.pack(steadyLights);
      const Vec3 v = soa.evalSimd(Vec3(float(iter % 200), 12.f, -50.f));
      sink += v.x + v.y + v.z;
      }
    steadyAllocs = counter.count();
  }
  CHECK(std::isfinite(sink) && sink > 0.f);
  if(kAllocCountingEnabled)
    CHECK(steadyAllocs == 0u);
  }

void runPairedBenchmarks() {
  using Clock = std::chrono::steady_clock;

  volatile double benchSink = 0.0;

  // Sink return value into volatile benchSink inside [t0, t1] so -O2/-O3 cannot dead-store-eliminate
  // warmup/first passes or hoist pure loops outside the timing window.
  auto measureUs = [&](auto&& fn, double& lastOut) -> double {
    const auto   t0  = Clock::now();
    const double val = fn();
    benchSink        = double(benchSink) + val;
    const auto   t1  = Clock::now();
    lastOut          = val;
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
    };

  // Paired A/B/B/A helper returning (avgA_us, avgB_us).
  auto benchABBA = [&](auto&& fnA, auto&& fnB, double& outA, double& outB) -> std::pair<double, double> {
    benchSink = double(benchSink) + fnA();
    benchSink = double(benchSink) + fnB();
    const double a1 = measureUs(fnA, outA);
    const double b1 = measureUs(fnB, outB);
    const double b2 = measureUs(fnB, outB);
    const double a2 = measureUs(fnA, outA);
    return {0.5 * (a1 + a2), 0.5 * (b1 + b2)};
    };

  // 1. Live emitter scan: 1,000 emitters (30 active, 970 S_Free/S_Inactive), 400 ticks.
  {
    using AllocState  = PfxPerfContractAccess::AllocState;
    using ImplEmitter = PfxPerfContractAccess::ImplEmitter;

    constexpr size_t kTotalEmitters = 1000;
    constexpr size_t kLiveCount     = 30;
    constexpr int    kTicks         = 400;

    std::vector<ImplEmitter> impl(kTotalEmitters);
    std::vector<uint32_t>    live;
    live.reserve(kLiveCount);
    for(size_t i = 0; i < kTotalEmitters; ++i) {
      impl[i].pos     = Vec3(float(i % 100) * 15.f, 0.f, float(i / 100) * 15.f);
      impl[i].st      = (i % 33u == 0u && live.size() < kLiveCount) ? AllocState::S_Active : AllocState::S_Inactive;
      impl[i].livePos = PfxPerfContractAccess::kInvalidLivePos;
      const bool need = PfxPerfContractAccess::emitterNeedsTick(impl[i], false, 0u);
      PfxPerfContractAccess::syncLiveList(live, uint32_t(i), impl[i].livePos, need, impl);
      }

    const Vec3 viewPos(500.f, 0.f, 75.f);
    double     sumA = 0.0, sumB = 0.0;

    auto runA = [&]() -> double {
      double acc = 0.0;
      for(int t = 0; t < kTicks; ++t) {
        const Vec3 vp = viewPos + Vec3(float(t) * 0.1f, 0.f, 0.f);
        for(const auto& e : impl) {
          if(e.st == AllocState::S_Free)
            continue;
          const float d2 = (e.pos - vp).quadLength();
          if(e.st == AllocState::S_Active && d2 < 4000.f * 4000.f)
            acc += double(d2) * 1e-6;
          }
        }
      return acc;
      };

    auto runB = [&]() -> double {
      double acc = 0.0;
      for(int t = 0; t < kTicks; ++t) {
        const Vec3 vp = viewPos + Vec3(float(t) * 0.1f, 0.f, 0.f);
        for(const uint32_t id : live) {
          const auto& e  = impl[id];
          const float d2 = (e.pos - vp).quadLength();
          if(e.st == AllocState::S_Active && d2 < 4000.f * 4000.f)
            acc += double(d2) * 1e-6;
          }
        }
      return acc;
      };

    const auto [usA, usB] = benchABBA(runA, runB, sumA, sumB);
    CHECK(std::fabs(sumA - sumB) < 1e-3);
    std::printf("BENCH pfx_live_emitter_scan (1000 emitters, 30 live, 400 ticks): %.1f -> %.1f us (%.2fx)\n",
                usA, usB, usB > 0.0 ? (usA / usB) : 0.0);
  }

  // 2. Sparse vs dense particle tick + SSBO gather (64 blocks x 128 slots, 19 live/block, 200 frames).
  {
    constexpr size_t kBlocks    = 64;
    constexpr size_t kBlockSize = 128;
    constexpr size_t kLivePerB  = 19;
    constexpr int    kFrames    = 200;

    std::vector<PfxPerfContractAccess::ParState> sparse(kBlocks * kBlockSize);
    std::vector<PfxPerfContractAccess::ParState> dense(kBlocks * kBlockSize);
    std::vector<size_t>                          counts(kBlocks, kLivePerB);

    PfxPerfContractAccess::PfxRng rng;
    rng.seed(0xB30C42ULL, 11u);
    for(size_t b = 0; b < kBlocks; ++b) {
      const size_t off = b * kBlockSize;
      for(size_t k = 0; k < kLivePerB; ++k) {
        PfxPerfContractAccess::ParState ps;
        ps.life    = 5000;
        ps.maxLife = 5000;
        ps.pos     = Vec3(rng.nextFloat() * 50.f, rng.nextFloat() * 50.f, rng.nextFloat() * 50.f);
        ps.dir     = Vec3(0.01f, 0.02f, -0.01f);
        ps.seed    = uint16_t(rng.nextU32() >> 16u);
        // Scatter live particles across the sparse block (simulating mid-life fragmentation).
        sparse[off + ((k * 7u + 3u) % kBlockSize)] = ps;
        dense[off + k]                             = ps;
        }
      }

    double sumA = 0.0, sumB = 0.0;
    auto   runA = [&]() -> double {
      double acc = 0.0;
      for(int f = 0; f < kFrames; ++f) {
        for(size_t b = 0; b < kBlocks; ++b) {
          const size_t off = b * kBlockSize;
          size_t       rem = counts[b];
          for(size_t i = 0; i < kBlockSize && rem > 0; ++i) {
            auto& ps = sparse[off + i];
            if(ps.life == 0)
              continue;
            --rem;
            ps.pos += ps.dir * 16.f;
            acc += double(ps.pos.x + ps.pos.y);
            }
          }
        }
      return acc;
      };

    auto runB = [&]() -> double {
      double acc = 0.0;
      for(int f = 0; f < kFrames; ++f) {
        for(size_t b = 0; b < kBlocks; ++b) {
          const size_t off = b * kBlockSize;
          const size_t cnt = counts[b];
          for(size_t i = 0; i < cnt; ++i) {
            auto& ps = dense[off + i];
            ps.pos += ps.dir * 16.f;
            acc += double(ps.pos.x + ps.pos.y);
            }
          }
        }
      return acc;
      };

    const auto [usA, usB] = benchABBA(runA, runB, sumA, sumB);
    CHECK(std::fabs(sumA - sumB) <= std::max(1.0, std::fabs(sumA)) * 1e-5);
    std::printf("BENCH pfx_live_particle_tick_build (64x128, 15%% live, 200 frames): %.1f -> %.1f us (%.2fx)\n",
                usA, usB, usB > 0.0 ? (usA / usB) : 0.0);
  }

  // 3. Point light evaluation in buildSsbo: 512 particles x 16 nearby lights, 200 passes.
  {
    constexpr size_t kParticles = 512;
    constexpr size_t kLights    = 16;
    constexpr int    kPasses    = 200;

    PfxPerfContractAccess::PfxRng rng;
    rng.seed(0x116475ULL, 19u);

    std::vector<LightGroup::Near> lights(kLights);
    for(size_t i = 0; i < kLights; ++i) {
      lights[i].pos   = Vec3((rng.nextFloat() - 0.5f) * 350.f,
                             (rng.nextFloat() - 0.5f) * 120.f,
                             (rng.nextFloat() - 0.5f) * 350.f);
      lights[i].range = 140.f + rng.nextFloat() * 180.f;
      lights[i].color = Vec3(0.9f, 0.6f, 0.3f);
      }
    std::vector<Vec3> positions(kParticles);
    for(size_t i = 0; i < kParticles; ++i) {
      positions[i] = Vec3((rng.nextFloat() - 0.5f) * 300.f,
                          (rng.nextFloat() - 0.5f) * 100.f,
                          (rng.nextFloat() - 0.5f) * 300.f);
      }

    PfxPerfContractAccess::PfxPointLightsSoA soa;
    soa.pack(lights);

    double sumA = 0.0, sumB = 0.0;
    auto   runA = [&]() -> double {
      double acc = 0.0;
      for(int p = 0; p < kPasses; ++p) {
        const Vec3 shift(float(p) * 0.01f, 0.f, 0.f);
        for(const auto& pos : positions) {
          const Vec3 c = refPointLightAt(lights, pos + shift);
          acc += double(c.x + c.y + c.z);
          }
        }
      return acc;
      };

    auto runB = [&]() -> double {
      double acc = 0.0;
      for(int p = 0; p < kPasses; ++p) {
        const Vec3 shift(float(p) * 0.01f, 0.f, 0.f);
        soa.pack(lights);
        for(const auto& pos : positions) {
          const Vec3 c = soa.evalSimd(pos + shift);
          acc += double(c.x + c.y + c.z);
          }
        }
      return acc;
      };

    const auto [usA, usB] = benchABBA(runA, runB, sumA, sumB);
    CHECK(std::fabs(sumA - sumB) <= std::max(1.0, std::fabs(sumA)) * 1e-4);
    std::printf("BENCH pfx_point_light_at (512 particles x 16 lights, 200 passes): %.1f -> %.1f us (%.2fx)\n",
                usA, usB, usB > 0.0 ? (usA / usB) : 0.0);
  }

  CHECK(std::isfinite(double(benchSink)));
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
  testTrailPoolMoveSlotAndSwapTailFuzz();
  testLiveEmitterStateMachineAndZeroDeadVisits();
  testDenseSwapTailCompactionAndFlipSeedStability();
  testPfxRngDeterminismRangeAndThreads();
  testPointLightsSoASimdParityAndZeroAllocs();
  runPairedBenchmarks();

  if(g_failCount != 0) {
    std::fprintf(stderr, "FAIL: %d pfx-perf contract check(s) failed\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::printf("PASS: gothic-pfx-perf-contract (sizeof(PfxBucket::ParState)=%zu <= 32)\n",
              sizeof(PfxPerfContractAccess::ParState));
  return EXIT_SUCCESS;
  }
