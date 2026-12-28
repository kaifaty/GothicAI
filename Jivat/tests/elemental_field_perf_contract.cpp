// Headless contract test, 1-to-1 parity vs BaselineElementalField (std::unordered_map),
// global operator new zero-alloc invariants, and paired A/B/B/A microbenchmarks for
// ElementalField flat open-addressed storage, persistent scratch buffers, and fast radius reject.

#include "physics/elementalfield.h"
#include "savearchive.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Vec>

#include <algorithm>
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
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(sizeof(ElementalField) <= 512,
              "ElementalField footprint must stay compact");

// Test seam declared as `friend struct ElementalFieldPerfContract;` in ElementalField.
struct ElementalFieldPerfContract final {
  static size_t entryCount(const ElementalField& f) noexcept {
    return f.entries.size();
    }
  static size_t entryCapacity(const ElementalField& f) noexcept {
    return f.entries.capacity();
    }
  static size_t bucketCount(const ElementalField& f) noexcept {
    return f.buckets.size();
    }
  static size_t bucketCapacity(const ElementalField& f) noexcept {
    return f.buckets.capacity();
    }
  static uint32_t emptySlotValue() noexcept {
    return ElementalField::EmptySlot;
    }
  static void verifyInvariants(const ElementalField& f, const char* context) {
    std::lock_guard<std::mutex> guard(f.sync);
    auto fail = [&](const char* detail) {
      std::fprintf(stderr, "FAIL [%s]: %s (entries=%zu, buckets=%zu)\n",
                   context, detail, f.entries.size(), f.buckets.size());
      std::exit(EXIT_FAILURE);
      };

    if(f.entries.size() > size_t(ElementalCfg::MaxCells))
      fail("entries.size() exceeds ElementalCfg::MaxCells");

    if(f.entries.empty()) {
      if(!f.buckets.empty())
        fail("idle field must keep buckets.size() == 0");
      return;
      }

    const size_t bCount = f.buckets.size();
    if(bCount < 64u || bCount > 4096u || (bCount & (bCount - 1u)) != 0u)
      fail("active buckets.size() must be power of 2 in [64, 4096]");
    if(f.entries.size() * 2u > bCount)
      fail("load factor exceeded 0.50");

    std::vector<uint8_t> seen(f.entries.size(), 0u);
    std::unordered_set<uint64_t> keys;
    keys.reserve(f.entries.size());

    for(size_t i = 0; i < f.entries.size(); ++i) {
      if(!keys.insert(f.entries[i].key).second)
        fail("duplicate key in entries");
      }

    size_t occupiedSlots = 0u;
    for(size_t s = 0; s < bCount; ++s) {
      const uint32_t idx = f.buckets[s];
      if(idx == ElementalField::EmptySlot)
        continue;
      if(size_t(idx) >= f.entries.size())
        fail("bucket contains out-of-range index or tombstone");
      if(seen[idx] != 0u)
        fail("entry index referenced multiple times in buckets");
      seen[idx] = 1u;
      ++occupiedSlots;
      }

    if(occupiedSlots != f.entries.size())
      fail("bijection mismatch between occupied buckets and entries");
    for(size_t i = 0; i < seen.size(); ++i) {
      if(seen[i] == 0u)
        fail("entry missing from buckets");
      }
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_ELEMENTAL_PERF_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_ELEMENTAL_PERF_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_ELEMENTAL_PERF_HAS_ASAN 1
#endif
#if !defined(GOTHIC_ELEMENTAL_PERF_HAS_ASAN)
#  define GOTHIC_ELEMENTAL_PERF_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_ELEMENTAL_PERF_HAS_ASAN == 0);

#if !GOTHIC_ELEMENTAL_PERF_HAS_ASAN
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
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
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

} // namespace

#if !GOTHIC_ELEMENTAL_PERF_HAS_ASAN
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

namespace {

std::atomic<int> g_passed{0};
std::atomic<int> g_failed{0};

void require(bool condition, const char* message) {
  if(condition) {
    g_passed.fetch_add(1, std::memory_order_relaxed);
    return;
    }
  g_failed.fetch_add(1, std::memory_order_relaxed);
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

bool nearF(float a, float b, float eps = 1e-5f) {
  return std::fabs(a - b) <= eps;
  }

bool nearVec3(const Tempest::Vec3& a, const Tempest::Vec3& b, float eps = 1e-4f) {
  return nearF(a.x, b.x, eps) && nearF(a.y, b.y, eps) && nearF(a.z, b.z, eps);
  }

struct SwitchGuard final {
  SwitchGuard()  { ElementalCfg::setBenchSwitch(1); }
  ~SwitchGuard() { ElementalCfg::setBenchSwitch(-1); ElementalCfg::setSwitch(true); }
  };

// ============================================================================
// Faithful pre-optimization BaselineElementalField oracle (std::unordered_map)
// ============================================================================

uint32_t baselineHashCellStep(int32_t ix, int32_t iz, uint32_t step) {
  uint32_t h = uint32_t(ix) * 73856093u ^ uint32_t(iz) * 19349663u ^ (step * 83492791u);
  h ^= h >> 16u;
  h *= 0x7FEB352Du;
  h ^= h >> 15u;
  return h;
  }

class BaselineElementalField final {
  public:
    using Cell         = ElementalField::Cell;
    using Sample       = ElementalField::Sample;
    using CellSnapshot = ElementalField::CellSnapshot;
    using FrozenCell   = ElementalField::FrozenCell;
    using FireLight    = ElementalField::FireLight;
    using VfxEvent     = ElementalField::VfxEvent;
    using Stats        = ElementalField::Stats;

    static int32_t worldToCell(float cm) {
      return int32_t(std::floor(cm / ElementalCfg::CellSizeCm));
      }

    static uint64_t packKey(int32_t ix, int32_t iz) {
      return (uint64_t(uint32_t(ix)) << 32u) | uint64_t(uint32_t(iz));
      }

    static void unpackKey(uint64_t key, int32_t& outIx, int32_t& outIz) {
      outIx = int32_t(uint32_t(key >> 32u));
      outIz = int32_t(uint32_t(key & 0xFFFFFFFFu));
      }

    void addFire(const Tempest::Vec3& pos, float radiusCm, float intensity = 1.f, float fuel = 1.f) {
      if(!ElementalCfg::enabled())
        return;
      std::lock_guard<std::mutex> guard(sync);
      const float rad = std::clamp(radiusCm, 50.f, 2000.f);
      const float str = std::clamp(intensity, 0.05f, 1.f);
      const float fl  = std::clamp(fuel, 0.f, 1.f);

      const int32_t ix0 = worldToCell(pos.x - rad);
      const int32_t ix1 = worldToCell(pos.x + rad);
      const int32_t iz0 = worldToCell(pos.z - rad);
      const int32_t iz1 = worldToCell(pos.z + rad);

      for(int32_t iz = iz0; iz <= iz1; ++iz) {
        const float cz = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
        for(int32_t ix = ix0; ix <= ix1; ++ix) {
          const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
          const float d  = std::hypot(cx - pos.x, cz - pos.z);
          if(d > rad)
            continue;
          const float w    = 1.f - (d / rad) * (d / rad);
          const uint64_t k = packKey(ix, iz);
          auto it = cells.find(k);
          if(it == cells.end()) {
            if(cells.size() >= ElementalCfg::MaxCells)
              continue;
            it = cells.emplace(k, Cell{}).first;
            it->second.groundY = pos.y;
            }
          Cell& c   = it->second;
          c.temp    = std::max(c.temp, str * (0.45f + 0.55f * w));
          c.fuel    = std::max(c.fuel, fl * (0.40f + 0.60f * w));
          c.burn    = std::max(c.burn, str * w * 0.65f);
          c.updraft = std::max(c.updraft, str * w);
          c.frost   = std::max(0.f, c.frost - str * w * 0.65f);
          c.wet     = std::max(0.f, c.wet - str * w * 0.5f);
          c.groundY = pos.y;
          }
        }
      ++stateEpoch;
      }

    void addFrost(const Tempest::Vec3& pos, float radiusCm, float intensity = 1.f) {
      if(!ElementalCfg::enabled())
        return;
      std::lock_guard<std::mutex> guard(sync);
      const float rad = std::clamp(radiusCm, 50.f, 2000.f);
      const float str = std::clamp(intensity, 0.05f, 1.f);

      const int32_t ix0 = worldToCell(pos.x - rad);
      const int32_t ix1 = worldToCell(pos.x + rad);
      const int32_t iz0 = worldToCell(pos.z - rad);
      const int32_t iz1 = worldToCell(pos.z + rad);

      for(int32_t iz = iz0; iz <= iz1; ++iz) {
        const float cz = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
        for(int32_t ix = ix0; ix <= ix1; ++ix) {
          const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
          const float d  = std::hypot(cx - pos.x, cz - pos.z);
          if(d > rad)
            continue;
          const float w    = 1.f - (d / rad) * (d / rad);
          const uint64_t k = packKey(ix, iz);
          auto it = cells.find(k);
          if(it == cells.end()) {
            if(cells.size() >= ElementalCfg::MaxCells)
              continue;
            it = cells.emplace(k, Cell{}).first;
            it->second.groundY = pos.y;
            }
          Cell& c    = it->second;
          const float wetBoost = 1.f + 1.4f * c.wet;
          c.temp     = std::clamp(c.temp - str * (0.65f + 0.60f * w), -1.f, 1.f);
          c.frost    = std::min(1.f, c.frost + str * (0.45f + 0.55f * w) * wetBoost);
          c.updraft  = std::max(0.f, c.updraft - str * w * 0.5f);
          c.groundY  = pos.y;
          }
        }
      ++stateEpoch;
      }

    void addWater(const Tempest::Vec3& pos, float radiusCm, float wetness = 1.f) {
      if(!ElementalCfg::enabled())
        return;
      std::lock_guard<std::mutex> guard(sync);
      const float rad = std::clamp(radiusCm, 50.f, 2000.f);
      const float str = std::clamp(wetness, 0.05f, 1.f);

      const int32_t ix0 = worldToCell(pos.x - rad);
      const int32_t ix1 = worldToCell(pos.x + rad);
      const int32_t iz0 = worldToCell(pos.z - rad);
      const int32_t iz1 = worldToCell(pos.z + rad);

      for(int32_t iz = iz0; iz <= iz1; ++iz) {
        const float cz = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
        for(int32_t ix = ix0; ix <= ix1; ++ix) {
          const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
          const float d  = std::hypot(cx - pos.x, cz - pos.z);
          if(d > rad)
            continue;
          const float w    = 1.f - (d / rad) * (d / rad);
          const uint64_t k = packKey(ix, iz);
          auto it = cells.find(k);
          if(it == cells.end()) {
            if(cells.size() >= ElementalCfg::MaxCells)
              continue;
            it = cells.emplace(k, Cell{}).first;
            it->second.groundY = pos.y;
            }
          Cell& c   = it->second;
          c.wet     = std::min(1.f, c.wet + str * (0.50f + 0.50f * w));
          c.groundY = pos.y;
          }
        }
      ++stateEpoch;
      }

    void setGlobalRain(float rainIntensity01) {
      std::lock_guard<std::mutex> guard(sync);
      globalRain = std::clamp(rainIntensity01, 0.f, 1.f);
      }

    void clear() {
      std::lock_guard<std::mutex> guard(sync);
      if(!cells.empty()) {
        cells.clear();
        ++stateEpoch;
        }
      lastStats.activeCells  = 0u;
      lastStats.burningCells = 0u;
      lastStats.frozenCells  = 0u;
      lastStats.burnedCells  = 0u;
      lastStats.tickUs       = 0u;
      }

    void tick(float dtSec, const Tempest::Vec3& windMs, std::vector<VfxEvent>* outVfx = nullptr) {
      std::lock_guard<std::mutex> guard(sync);
      lastStats.enabled = ElementalCfg::enabled();
      if(!lastStats.enabled || cells.empty() || dtSec <= 0.f) {
        lastStats.activeCells  = uint32_t(cells.size());
        lastStats.burningCells = 0u;
        lastStats.frozenCells  = 0u;
        lastStats.burnedCells  = 0u;
        lastStats.tickUs       = 0u;
        return;
        }

      const auto  t0 = std::chrono::steady_clock::now();
      const float dt = std::clamp(dtSec, 0.f, 0.05f);
      ++stepCounter;

      const float windSpeed = std::hypot(windMs.x, windMs.z);
      const float windDx    = (windSpeed > 0.05f) ? (windMs.x / windSpeed) : 0.f;
      const float windDz    = (windSpeed > 0.05f) ? (windMs.z / windSpeed) : 0.f;
      const float windGain  = std::clamp(0.45f + windSpeed * 0.28f, 0.45f, 2.4f);

      struct HeatTransfer final {
        uint64_t key     = 0u;
        float    deltaT  = 0.f;
        float    groundY = 0.f;
        };
      std::vector<HeatTransfer> transfers;
      transfers.reserve(cells.size() * 2u);

      std::vector<uint64_t> toErase;
      uint32_t burningCnt = 0u;
      uint32_t frozenCnt  = 0u;
      uint32_t burnedCnt  = 0u;
      uint32_t vfxBudget  = 16u;

      static constexpr int32_t kOffX[8] = { 1, -1,  0,  0,  1,  1, -1, -1 };
      static constexpr int32_t kOffZ[8] = { 0,  0,  1, -1,  1, -1,  1, -1 };
      static constexpr float   kInvL[8] = { 1.f, 1.f, 1.f, 1.f, 0.7071f, 0.7071f, 0.7071f, 0.7071f };

      for(auto& [key, c] : cells) {
        int32_t ix = 0, iz = 0;
        unpackKey(key, ix, iz);
        const Tempest::Vec3 cellPos((float(ix) + 0.5f) * ElementalCfg::CellSizeCm,
                                    c.groundY,
                                    (float(iz) + 0.5f) * ElementalCfg::CellSizeCm);

        if(globalRain > 0.01f)
          c.wet = std::min(1.f, c.wet + globalRain * 0.25f * dt);

        bool spawnedSteam = false;

        if(c.temp > 0.15f && c.frost > 0.01f) {
          const float dMelt = std::min(c.frost, c.temp * 0.85f * dt);
          c.frost -= dMelt;
          c.wet    = std::min(1.f, c.wet + dMelt * 0.85f);
          c.temp  -= dMelt * 0.65f;
          spawnedSteam = true;
          }

        if(c.temp > 0.12f && c.wet > 0.05f) {
          const float dEvap = std::min(c.wet, c.temp * 0.55f * dt);
          c.wet  -= dEvap;
          c.temp  = std::max(0.f, c.temp - (0.35f + c.wet * 1.45f) * dt);
          spawnedSteam = true;
          }

        if(c.temp > 0.25f && c.fuel > 0.01f && c.wet < 0.55f) {
          c.fuel    = std::max(0.f, c.fuel - 0.055f * c.temp * dt);
          c.temp    = std::min(1.f, c.temp + 0.22f * c.fuel * dt);
          c.burn    = std::min(1.f, c.burn + 0.42f * c.temp * dt);
          c.updraft = std::max(c.updraft, c.temp);

          if(c.temp > 0.42f && c.fuel > 0.10f && c.wet < 0.35f) {
            for(int n = 0; n < 8; ++n) {
              const float dx    = float(kOffX[n]) * kInvL[n];
              const float dz    = float(kOffZ[n]) * kInvL[n];
              const float align = dx * windDx + dz * windDz;
              const float dirBias = (windSpeed > 0.05f)
                ? std::clamp(0.42f + (align >= 0.f ? align * 1.23f : align * 0.30f), 0.12f, 1.65f)
                : 0.48f;
              const float dT = c.temp * 0.38f * dirBias * windGain * kInvL[n] * dt;
              if(dT > 0.0005f)
                transfers.push_back({packKey(ix + kOffX[n], iz + kOffZ[n]), dT, c.groundY});
              }
            }

          if(outVfx != nullptr && vfxBudget > 0u && (baselineHashCellStep(ix, iz, stepCounter) & 7u) == 0u) {
            outVfx->push_back({VfxEvent::Kind::FireSparks, cellPos, c.temp});
            --vfxBudget;
            }
          } else if(c.temp > 0.f) {
          c.temp = std::max(0.f, c.temp - 0.35f * dt);
          }

        if(c.temp < -0.18f) {
          const float cold     = -c.temp;
          const float wetBoost = 1.f + 1.4f * c.wet;
          c.frost = std::min(1.f, c.frost + cold * 0.48f * wetBoost * dt);
          c.wet   = std::max(0.f, c.wet - cold * 0.25f * dt);
          c.temp  = std::min(0.f, c.temp + 0.08f * dt);

          if(outVfx != nullptr && vfxBudget > 0u && (baselineHashCellStep(ix, iz, stepCounter) & 15u) == 0u) {
            outVfx->push_back({VfxEvent::Kind::FrostMist, cellPos, c.frost});
            --vfxBudget;
            }
          } else {
          if(c.temp < 0.f)
            c.temp = std::min(0.f, c.temp + 0.18f * dt);
          if(c.frost > 0.f)
            c.frost = std::max(0.f, c.frost - (0.025f + std::max(0.f, c.temp) * 0.35f) * dt);
          }

        if(spawnedSteam && outVfx != nullptr && vfxBudget > 0u && (baselineHashCellStep(ix, iz, stepCounter) & 3u) == 0u) {
          outVfx->push_back({VfxEvent::Kind::Steam, cellPos, 0.85f});
          --vfxBudget;
          }

        c.updraft = std::max(0.f, c.updraft - 1.8f * dt);
        if(c.temp <= 0.15f && c.burn > 0.f)
          c.burn = std::max(0.f, c.burn - 0.004f * dt);
        if(globalRain <= 0.01f && c.wet > 0.f)
          c.wet = std::max(0.f, c.wet - 0.035f * dt);

        if(c.temp > 0.20f)
          ++burningCnt;
        if(c.frost > 0.15f)
          ++frozenCnt;
        if(c.burn > 0.15f)
          ++burnedCnt;

        if(std::fabs(c.temp) < 0.004f && c.burn < 0.004f && c.frost < 0.004f &&
           c.wet < 0.004f && c.updraft < 0.004f)
          toErase.push_back(key);
        }

      for(const auto& tr : transfers) {
        auto it = cells.find(tr.key);
        if(it == cells.end()) {
          if(cells.size() >= ElementalCfg::MaxCells)
            continue;
          Cell nc;
          nc.fuel    = 0.85f;
          nc.temp    = tr.deltaT;
          nc.groundY = tr.groundY;
          cells.emplace(tr.key, nc);
          } else {
          Cell& nc = it->second;
          if(nc.wet < 0.65f)
            nc.temp = std::min(1.f, nc.temp + tr.deltaT);
          }
        }

      for(uint64_t k : toErase)
        cells.erase(k);

      ++stateEpoch;
      lastStats.activeCells  = uint32_t(cells.size());
      lastStats.burningCells = burningCnt;
      lastStats.frozenCells  = frozenCnt;
      lastStats.burnedCells  = burnedCnt;
      lastStats.tickUs       = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - t0).count());
      }

    Sample sample(const Tempest::Vec3& worldPos) const {
      std::lock_guard<std::mutex> guard(sync);
      Sample out;
      if(cells.empty())
        return out;

      const float fx = worldPos.x / ElementalCfg::CellSizeCm - 0.5f;
      const float fz = worldPos.z / ElementalCfg::CellSizeCm - 0.5f;
      const int32_t x0 = int32_t(std::floor(fx));
      const int32_t z0 = int32_t(std::floor(fz));
      const float tx = fx - float(x0);
      const float tz = fz - float(z0);

      const int32_t xs[2] = {x0, x0 + 1};
      const int32_t zs[2] = {z0, z0 + 1};
      const float   wx[2] = {1.f - tx, tx};
      const float   wz[2] = {1.f - tz, tz};

      for(int j = 0; j < 2; ++j) {
        for(int i = 0; i < 2; ++i) {
          const auto it = cells.find(packKey(xs[i], zs[j]));
          if(it == cells.end())
            continue;
          const float w = wx[i] * wz[j];
          const Cell& c = it->second;
          out.temp    += c.temp    * w;
          out.burn    += c.burn    * w;
          out.frost   += c.frost   * w;
          out.wet     += c.wet     * w;
          out.updraft += c.updraft * w;
          }
        }
      return out;
      }

    bool isSlippery(const Tempest::Vec3& worldPos) const {
      return sample(worldPos).frost >= 0.45f;
      }

    bool empty() const {
      std::lock_guard<std::mutex> guard(sync);
      return cells.empty();
      }

    uint64_t epoch() const {
      std::lock_guard<std::mutex> guard(sync);
      return stateEpoch;
      }

    void collectSnapshot(std::vector<CellSnapshot>& out) const {
      std::lock_guard<std::mutex> guard(sync);
      out.clear();
      out.reserve(cells.size());
      for(const auto& [key, c] : cells) {
        int32_t ix = 0, iz = 0;
        unpackKey(key, ix, iz);
        out.push_back({ix, iz, std::max(0.f, c.temp), c.burn, c.frost, c.updraft});
        }
      }

    void collectFrozenCells(std::vector<FrozenCell>& out, float minFrost = 0.30f) const {
      std::lock_guard<std::mutex> guard(sync);
      out.clear();
      if(cells.empty())
        return;
      out.reserve(cells.size());
      for(const auto& [key, c] : cells) {
        if(c.frost < minFrost)
          continue;
        int32_t ix = 0, iz = 0;
        unpackKey(key, ix, iz);
        out.push_back({ix, iz, c.frost, c.groundY});
        }
      }

    void collectFireLights(std::vector<FireLight>& out, float timeSec, uint32_t maxLights = 8u) const {
      std::lock_guard<std::mutex> guard(sync);
      out.clear();
      if(cells.empty() || maxLights == 0u)
        return;

      struct HotCell final {
        Tempest::Vec3 pos  = {};
        float         heat = 0.f;
        };
      std::vector<HotCell> hot;
      hot.reserve(cells.size());
      for(const auto& [key, c] : cells) {
        if(c.temp < 0.35f)
          continue;
        int32_t ix = 0, iz = 0;
        unpackKey(key, ix, iz);
        hot.push_back({Tempest::Vec3((float(ix) + 0.5f) * ElementalCfg::CellSizeCm,
                                     c.groundY,
                                     (float(iz) + 0.5f) * ElementalCfg::CellSizeCm),
                       std::clamp(c.temp, 0.f, 1.f)});
        }
      if(hot.empty())
        return;

      std::sort(hot.begin(), hot.end(), [](const HotCell& a, const HotCell& b) {
        return a.heat > b.heat;
        });

      struct Cluster final {
        Tempest::Vec3 seedPos = {};
        Tempest::Vec3 sumPos  = {};
        float         sumW    = 0.f;
        float         maxHeat = 0.f;
        uint32_t      count   = 0u;
        };
      constexpr float kClusterRadCm = 450.f;
      constexpr float kClusterRadSq = kClusterRadCm * kClusterRadCm;
      std::vector<Cluster> clusters;
      clusters.reserve(std::min<size_t>(maxLights, hot.size()));

      for(const auto& hc : hot) {
        Cluster* best = nullptr;
        float    bestD2 = kClusterRadSq;
        for(auto& cl : clusters) {
          const float dx = hc.pos.x - cl.seedPos.x;
          const float dz = hc.pos.z - cl.seedPos.z;
          const float d2 = dx * dx + dz * dz;
          if(d2 < bestD2) {
            bestD2 = d2;
            best   = &cl;
            }
          }
        if(best == nullptr) {
          if(clusters.size() >= maxLights)
            continue;
          clusters.push_back({hc.pos, hc.pos * hc.heat, hc.heat, hc.heat, 1u});
          } else {
          best->sumPos += hc.pos * hc.heat;
          best->sumW   += hc.heat;
          best->maxHeat = std::max(best->maxHeat, hc.heat);
          ++best->count;
          }
        }

      out.reserve(clusters.size());
      for(const auto& cl : clusters) {
        const Tempest::Vec3 centroid = cl.sumPos / std::max(cl.sumW, 1e-4f);
        const float phase   = std::fmod(std::fabs(centroid.x * 0.017f + centroid.z * 0.031f), 6.283185f);
        const float flicker = 0.84f
                            + 0.10f * std::sin(timeSec * 7.3f  + phase)
                            + 0.06f * std::sin(timeSec * 13.1f + phase * 2.1f);
        const float intensity = std::clamp(cl.maxHeat, 0.35f, 1.f) * flicker;
        const float spread    = std::sqrt(float(std::min<uint32_t>(cl.count, 24u)));
        const float rangeCm   = std::clamp(380.f + 105.f * spread * std::clamp(cl.maxHeat, 0.4f, 1.f), 380.f, 860.f);
        const Tempest::Vec3 color(1.00f * intensity, 0.46f * intensity, 0.12f * intensity);
        out.push_back({centroid + Tempest::Vec3(0.f, 68.f, 0.f), rangeCm, color, intensity});
        }
      }

    Stats stats() const {
      std::lock_guard<std::mutex> guard(sync);
      Stats s   = lastStats;
      s.enabled = ElementalCfg::enabled();
      return s;
      }

    void save(SaveArchive& fout) const {
      std::lock_guard<std::mutex> guard(sync);
      if(cells.empty())
        return;
      fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
      fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(cells.size()));
      for(const auto& [key, c] : cells) {
        int32_t ix = 0, iz = 0;
        unpackKey(key, ix, iz);
        fout.write(ix, iz, c.temp, c.fuel, c.burn, c.frost, c.wet, c.updraft, c.groundY);
        }
      }

    void load(SaveArchive& fin) {
      clear();
      if(!fin.setEntry("worlds/", fin.worldName(), "/elemental-field"))
        return;
      try {
        uint32_t magic = 0u, count = 0u;
        uint16_t schema = 0u;
        std::string worldName;
        fin.read(magic, schema, worldName, count);
        if(magic != 0x31464C45u || schema != 1u || worldName != fin.worldName() || count > ElementalCfg::MaxCells)
          return;

        std::unordered_map<uint64_t, Cell> loaded;
        loaded.reserve(count);
        uint32_t burningCnt = 0u;
        uint32_t frozenCnt  = 0u;
        uint32_t burnedCnt  = 0u;
        for(uint32_t i = 0; i < count; ++i) {
          int32_t ix = 0, iz = 0;
          Cell c;
          fin.read(ix, iz, c.temp, c.fuel, c.burn, c.frost, c.wet, c.updraft, c.groundY);
          if(!std::isfinite(c.temp) || !std::isfinite(c.fuel) || !std::isfinite(c.burn) ||
             !std::isfinite(c.frost) || !std::isfinite(c.wet) || !std::isfinite(c.updraft) ||
             !std::isfinite(c.groundY))
            continue;
          c.temp    = std::clamp(c.temp,    -1.f, 1.f);
          c.fuel    = std::clamp(c.fuel,     0.f, 1.f);
          c.burn    = std::clamp(c.burn,     0.f, 1.f);
          c.frost   = std::clamp(c.frost,    0.f, 1.f);
          c.wet     = std::clamp(c.wet,      0.f, 1.f);
          c.updraft = std::clamp(c.updraft,  0.f, 1.f);
          if(c.temp > 0.25f)  ++burningCnt;
          if(c.frost > 0.15f) ++frozenCnt;
          if(c.burn > 0.20f)  ++burnedCnt;
          loaded[packKey(ix, iz)] = c;
          }

        std::lock_guard<std::mutex> guard(sync);
        cells                  = std::move(loaded);
        lastStats.activeCells  = uint32_t(cells.size());
        lastStats.burningCells = burningCnt;
        lastStats.frozenCells  = frozenCnt;
        lastStats.burnedCells  = burnedCnt;
        lastStats.tickUs       = 0u;
        ++stateEpoch;
        }
      catch(const std::exception&) {
        clear();
        }
      }

  private:
    mutable std::mutex                 sync;
    std::unordered_map<uint64_t, Cell> cells;
    uint64_t                           stateEpoch  = 0u;
    float                              globalRain  = 0.f;
    uint32_t                           stepCounter = 0u;
    Stats                              lastStats;
  };

// ============================================================================
// Helper comparators for parity
// ============================================================================

void sortSnapshot(std::vector<ElementalField::CellSnapshot>& s) {
  std::sort(s.begin(), s.end(), [](const auto& a, const auto& b) {
    return (a.ix != b.ix) ? (a.ix < b.ix) : (a.iz < b.iz);
    });
  }

void sortFrozen(std::vector<ElementalField::FrozenCell>& s) {
  std::sort(s.begin(), s.end(), [](const auto& a, const auto& b) {
    return (a.ix != b.ix) ? (a.ix < b.ix) : (a.iz < b.iz);
    });
  }

void assertFieldParity(const ElementalField& opt, const BaselineElementalField& base,
                       const char* label, bool compareLights = false) {
  require(opt.empty() == base.empty(), label);
  require(opt.epoch() == base.epoch(), label);

  const auto so = opt.stats();
  const auto sb = base.stats();
  require(so.enabled == sb.enabled &&
          so.activeCells == sb.activeCells &&
          so.burningCells == sb.burningCells &&
          so.frozenCells == sb.frozenCells &&
          so.burnedCells == sb.burnedCells,
          label);

  std::vector<ElementalField::CellSnapshot> snapO, snapB;
  opt.collectSnapshot(snapO);
  base.collectSnapshot(snapB);
  sortSnapshot(snapO);
  sortSnapshot(snapB);
  require(snapO.size() == snapB.size(), label);
  for(size_t i = 0; i < snapO.size(); ++i) {
    require(snapO[i].ix == snapB[i].ix && snapO[i].iz == snapB[i].iz, label);
    require(nearF(snapO[i].heat,    snapB[i].heat,    1e-5f) &&
            nearF(snapO[i].burn,    snapB[i].burn,    1e-5f) &&
            nearF(snapO[i].frost,   snapB[i].frost,   1e-5f) &&
            nearF(snapO[i].updraft, snapB[i].updraft, 1e-5f),
            label);
    const Tempest::Vec3 center((float(snapO[i].ix) + 0.5f) * ElementalCfg::CellSizeCm,
                               0.f,
                               (float(snapO[i].iz) + 0.5f) * ElementalCfg::CellSizeCm);
    const auto smpO = opt.sample(center);
    const auto smpB = base.sample(center);
    require(nearF(smpO.temp,    smpB.temp,    1e-5f) &&
            nearF(smpO.burn,    smpB.burn,    1e-5f) &&
            nearF(smpO.frost,   smpB.frost,   1e-5f) &&
            nearF(smpO.wet,     smpB.wet,     1e-5f) &&
            nearF(smpO.updraft, smpB.updraft, 1e-5f),
            label);
    require(opt.isSlippery(center) == base.isSlippery(center), label);
    }

  std::vector<ElementalField::FrozenCell> frzO, frzB;
  opt.collectFrozenCells(frzO, 0.25f);
  base.collectFrozenCells(frzB, 0.25f);
  sortFrozen(frzO);
  sortFrozen(frzB);
  require(frzO.size() == frzB.size(), label);
  for(size_t i = 0; i < frzO.size(); ++i) {
    require(frzO[i].ix == frzB[i].ix && frzO[i].iz == frzB[i].iz &&
            nearF(frzO[i].frost,   frzB[i].frost,   1e-5f) &&
            nearF(frzO[i].groundY, frzB[i].groundY, 1e-4f),
            label);
    }

  if(compareLights) {
    std::vector<ElementalField::FireLight> lO, lB;
    opt.collectFireLights(lO, 1.25f, 8u);
    base.collectFireLights(lB, 1.25f, 8u);
    require(lO.size() == lB.size(), label);
    for(size_t i = 0; i < lO.size(); ++i) {
      require(nearVec3(lO[i].pos, lB[i].pos, 1e-2f) &&
              nearF(lO[i].rangeCm, lB[i].rangeCm, 1e-2f) &&
              nearVec3(lO[i].color, lB[i].color, 1e-4f) &&
              nearF(lO[i].intensity, lB[i].intensity, 1e-4f),
              label);
      }
    }
  }

// ============================================================================
// 1. Zero-Alloc Invariants & Lifecycle
// ============================================================================

void testZeroAllocInvariants() {
  std::vector<ElementalField::CellSnapshot> snap;
  std::vector<ElementalField::FrozenCell>   frozen;
  std::vector<ElementalField::FireLight>    lights;
  std::vector<ElementalField::VfxEvent>     vfx;
  snap.reserve(2048u);
  frozen.reserve(2048u);
  lights.reserve(16u);
  vfx.reserve(32u);

  std::vector<uint8_t> emptySaveBytes;
  {
    Tempest::MemWriter wr(emptySaveBytes);
    SaveArchive fout(wr);
    ElementalField f;
    f.save(fout);
  }

  std::vector<uint8_t> zeroEntryBytes;
  {
    Tempest::MemWriter wr(zeroEntryBytes);
    SaveArchive fout(wr);
    fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
    fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(0u));
  }

  // A) Fresh / idle ElementalField: 0 allocs across all idle paths.
  {
    std::vector<uint8_t> scratchEmptyWriteBytes;
    Tempest::MemWriter emptyWr(scratchEmptyWriteBytes);
    SaveArchive foutEmpty(emptyWr);
    Tempest::MemReader emptyRd(emptySaveBytes);
    SaveArchive finMissing(emptyRd);
    Tempest::MemReader zeroRd(zeroEntryBytes);
    SaveArchive finZero(zeroRd);

    uint64_t cnt = 0, bytes = 0;
    {
      ScopedAllocCounter c(cnt, bytes);
      ElementalField f;
      require(f.empty(), "fresh field empty");
      require(f.epoch() == 0u, "fresh field epoch == 0");
      f.tick(0.016f, {5.f, 0.f, 0.f}, &vfx);
      const auto smp = f.sample({123.f, 0.f, -456.f});
      require(smp.temp == 0.f && smp.frost == 0.f, "idle sample is zero");
      require(!f.isSlippery({123.f, 0.f, -456.f}), "idle not slippery");
      f.collectSnapshot(snap);
      f.collectFrozenCells(frozen);
      f.collectFireLights(lights, 1.0f, 8u);
      const auto st = f.stats();
      require(st.activeCells == 0u && st.tickUs == 0u, "idle stats zero");
      f.save(foutEmpty);
      f.load(finMissing);
      f.load(finZero);
      f.clear();
      doNotOptimize(smp);
      doNotOptimize(st);
    }
    if(kCanCountAllocs)
      require(cnt == 0u && bytes == 0u, "idle ElementalField must perform 0 heap allocations");
  }

  // B) Warm steady-state zero allocations vs BaselineElementalField allocations.
  ElementalField f;
  BaselineElementalField b;

  // Warm up >1024 active cells and a short-lived decay so buckets, entries, and all scratch buffers reach full steady capacity.
  for(int i = 0; i < 60; ++i) {
    const Tempest::Vec3 pFire(float(i % 15) * 600.f, 0.f, float(i / 15) * 600.f);
    const Tempest::Vec3 pFrost(float(i % 15) * 600.f + 100.f, 0.f, float(i / 15) * 600.f + 2500.f);
    const Tempest::Vec3 pWater(float(i % 15) * 600.f + 200.f, 0.f, float(i / 15) * 600.f + 2500.f);
    f.addFire(pFire, 220.f, 0.95f, 1.0f);
    f.addFrost(pFrost, 220.f, 0.9f);
    f.addWater(pWater, 180.f, 0.8f);
    b.addFire(pFire, 220.f, 0.95f, 1.0f);
    b.addFrost(pFrost, 220.f, 0.9f);
    b.addWater(pWater, 180.f, 0.8f);
    }
  f.addFire({-4550.f, 0.f, -4550.f}, 50.f, 0.05f, 0.f);
  b.addFire({-4550.f, 0.f, -4550.f}, 50.f, 0.05f, 0.f);
  ElementalFieldPerfContract::verifyInvariants(f, "after_warmup_add");

  // Run several ticks so scratch buffers reach steady capacity and neighbor spread happens.
  for(int t = 0; t < 10; ++t) {
    vfx.clear();
    f.tick(0.05f, {4.f, 0.f, 1.f}, &vfx);
    vfx.clear();
    b.tick(0.05f, {4.f, 0.f, 1.f}, &vfx);
    }
  f.collectFireLights(lights, 0.5f, 8u);
  f.collectSnapshot(snap);
  f.collectFrozenCells(frozen);

  // Also ensure a full bucket capacity headroom of at least 1024 so next tick's neighbor spread won't grow buckets.
  // Clear and re-seed a smaller patch (49 cells) into the warmed capacity, run a warm tick, then measure 0 allocs!
  const size_t warmedBucketCap = ElementalFieldPerfContract::bucketCapacity(f);
  require(warmedBucketCap >= 256u, "warmed bucket capacity >= 256");

  // Check clear() keeps field idle (buckets.size() == 0) while retaining capacity for zero-alloc reuse.
  f.clear();
  b.clear();
  ElementalFieldPerfContract::verifyInvariants(f, "after_clear");
  require(ElementalFieldPerfContract::bucketCapacity(f) == warmedBucketCap,
          "clear() must retain buckets.capacity() for zero-alloc reuse");

  {
    uint64_t optCnt = 0, optBytes = 0;
    uint64_t baseCnt = 0, baseBytes = 0;
    {
      ScopedAllocCounter c(optCnt, optBytes);
      f.addFire({50.f, 0.f, 50.f}, 220.f, 0.95f, 1.0f);
      f.addFrost({1550.f, 0.f, 50.f}, 180.f, 0.85f);
      f.addWater({1650.f, 0.f, 50.f}, 150.f, 0.8f);
    }
    {
      ScopedAllocCounter c(baseCnt, baseBytes);
      b.addFire({50.f, 0.f, 50.f}, 220.f, 0.95f, 1.0f);
      b.addFrost({1550.f, 0.f, 50.f}, 180.f, 0.85f);
      b.addWater({1650.f, 0.f, 50.f}, 150.f, 0.8f);
    }
    if(kCanCountAllocs) {
      require(optCnt == 0u && optBytes == 0u,
              "re-adding cells within warmed capacity after clear() must do 0 allocs");
      require(baseCnt > 0u, "baseline std::unordered_map must allocate per inserted node");
      }
  }
  ElementalFieldPerfContract::verifyInvariants(f, "after_reseed_within_capacity");

  // Warm steady-state tick() (with wind spread + erasures), sample(), collectFireLights(), collectSnapshot(), collectFrozenCells()
  {
    uint64_t optTickCnt = 0, optTickBytes = 0;
    uint64_t baseTickCnt = 0, baseTickBytes = 0;
    vfx.clear();
    {
      ScopedAllocCounter c(optTickCnt, optTickBytes);
      f.tick(0.05f, {5.f, 0.f, 0.f}, &vfx);
    }
    vfx.clear();
    {
      ScopedAllocCounter c(baseTickCnt, baseTickBytes);
      b.tick(0.05f, {5.f, 0.f, 0.f}, &vfx);
    }
    if(kCanCountAllocs) {
      require(optTickCnt == 0u && optTickBytes == 0u,
              "warm steady-state tick() within capacity must do 0 heap allocations");
      require(baseTickCnt > 0u, "baseline tick() allocates temporary vectors/nodes");
      }
  }

  {
    uint64_t optReadCnt = 0, optReadBytes = 0;
    uint64_t baseLightCnt = 0, baseLightBytes = 0;
    {
      ScopedAllocCounter c(optReadCnt, optReadBytes);
      for(int q = 0; q < 64; ++q) {
        const auto s = f.sample({float(q) * 25.f, 0.f, 50.f});
        doNotOptimize(s);
        }
      f.collectSnapshot(snap);
      f.collectFrozenCells(frozen);
      f.collectFireLights(lights, 2.0f, 8u);
    }
    {
      ScopedAllocCounter c(baseLightCnt, baseLightBytes);
      b.collectFireLights(lights, 2.0f, 8u);
    }
    if(kCanCountAllocs) {
      require(optReadCnt == 0u && optReadBytes == 0u,
              "warm sample/collectSnapshot/collectFrozenCells/collectFireLights must do 0 allocs");
      require(baseLightCnt > 0u, "baseline collectFireLights allocates hot/clusters vectors");
      }
  }

  // Test load(zero valid cells) retains buckets.empty() == true
  {
    Tempest::MemReader rd(zeroEntryBytes);
    SaveArchive fin(rd);
    f.load(fin);
    require(f.empty(), "load(0 count) produces empty field");
    ElementalFieldPerfContract::verifyInvariants(f, "after_load_zero_count");
  }

  // Test decay to completely empty leaves buckets.empty() == true and allows clean re-insertion with 0 allocs
  f.addFire({50.f, 0.f, 50.f}, 60.f, 0.05f, 0.f); // low temp, 0 fuel -> decays quickly
  for(int i = 0; i < 400 && !f.empty(); ++i)
    f.tick(0.05f, {0.f, 0.f, 0.f});
  require(f.empty(), "short-lived low-fuel fire decays to empty");
  ElementalFieldPerfContract::verifyInvariants(f, "after_full_decay");

  {
    uint64_t cnt = 0, bytes = 0;
    {
      ScopedAllocCounter c(cnt, bytes);
      f.addFire({50.f, 0.f, 50.f}, 80.f, 0.8f, 0.8f);
    }
    if(kCanCountAllocs)
      require(cnt == 0u && bytes == 0u, "re-insert after full decay reuses retained capacity with 0 allocs");
  }
  ElementalFieldPerfContract::verifyInvariants(f, "after_reinsert_post_decay");
  }

// ============================================================================
// 2. Negative Coords, MaxCells=2048 Boundary, toErase-after-transfers & Save/Load
// ============================================================================

void testBoundarySaveLoadAndEdgeCases() {
  // Negative & large coordinate pack/unpack/worldToCell roundtrip
  const int32_t coords[] = {0, 1, -1, 100, -100, -1024, 65535, -65536, 1000000, -1000000};
  for(int32_t ix : coords) {
    for(int32_t iz : coords) {
      const uint64_t k = ElementalField::packKey(ix, iz);
      int32_t rx = 0, rz = 0;
      ElementalField::unpackKey(k, rx, rz);
      require(rx == ix && rz == iz, "packKey/unpackKey negative & large coordinate roundtrip");
      }
    }
  require(ElementalField::worldToCell(-1.f) == -1, "worldToCell(-1) == -1");
  require(ElementalField::worldToCell(-100.f) == -1, "worldToCell(-100) == -1");
  require(ElementalField::worldToCell(-100.1f) == -2, "worldToCell(-100.1) == -2");
  require(ElementalField::worldToCell(0.f) == 0, "worldToCell(0) == 0");

  // Negative coordinate fire/frost/sample parity
  {
    ElementalField f;
    BaselineElementalField b;
    f.addFire({-350.f, -25.f, -450.f}, 180.f, 0.9f, 0.8f);
    b.addFire({-350.f, -25.f, -450.f}, 180.f, 0.9f, 0.8f);
    f.addFrost({-150.f, 12.f, -250.f}, 160.f, 0.85f);
    b.addFrost({-150.f, 12.f, -250.f}, 160.f, 0.85f);
    for(int step = 0; step < 30; ++step) {
      f.tick(0.05f, {-3.5f, 0.f, -2.0f});
      b.tick(0.05f, {-3.5f, 0.f, -2.0f});
      }
    ElementalFieldPerfContract::verifyInvariants(f, "negative_coords");
    assertFieldParity(f, b, "negative_coords_parity");
  }

  // MaxCells = 2048u boundary:
  // Fill exactly 2048 disjoint single-cell patches (radius 50 cm centered at cell center (x+0.5)*100).
  {
    ElementalField f;
    BaselineElementalField b;
    for(uint32_t i = 0; i < ElementalCfg::MaxCells; ++i) {
      const float cx = (float(i * 4u) + 0.5f) * ElementalCfg::CellSizeCm;
      const float cz = 50.f;
      f.addFire({cx, 10.f, cz}, 50.f, 0.5f, 0.5f);
      b.addFire({cx, 10.f, cz}, 50.f, 0.5f, 0.5f);
      }
    ElementalFieldPerfContract::verifyInvariants(f, "at_2048_cells");
    require(ElementalFieldPerfContract::entryCount(f) == ElementalCfg::MaxCells,
            "exactly 2048 cells inserted");

    // Attempt to insert a NEW cell at x = 900000 cm -> must be rejected at 2048
    f.addFire({900050.f, 0.f, 50.f}, 50.f, 1.0f, 1.0f);
    b.addFire({900050.f, 0.f, 50.f}, 50.f, 1.0f, 1.0f);
    require(ElementalFieldPerfContract::entryCount(f) == ElementalCfg::MaxCells,
            "new cell rejected at MaxCells=2048");
    require(f.sample({900050.f, 0.f, 50.f}).temp == 0.f, "rejected cell absent");

    // Updating an EXISTING cell (cell 0 at x=50, z=50) MUST succeed even at 2048 cells!
    f.addFire({50.f, 33.f, 50.f}, 50.f, 1.0f, 1.0f);
    b.addFire({50.f, 33.f, 50.f}, 50.f, 1.0f, 1.0f);
    f.addFrost({450.f, 0.f, 50.f}, 50.f, 1.0f);
    b.addFrost({450.f, 0.f, 50.f}, 50.f, 1.0f);
    f.addWater({850.f, 0.f, 50.f}, 50.f, 1.0f);
    b.addWater({850.f, 0.f, 50.f}, 50.f, 1.0f);
    require(ElementalFieldPerfContract::entryCount(f) == ElementalCfg::MaxCells,
            "updating existing cell at 2048 keeps size == 2048");
    require(f.sample({50.f, 33.f, 50.f}).temp > 0.95f,
            "existing cell temperature updated at MaxCells=2048");
    require(f.sample({450.f, 0.f, 50.f}).frost > 0.95f,
            "existing cell frost updated at MaxCells=2048");
    require(f.sample({850.f, 0.f, 50.f}).wet > 0.95f,
            "existing cell wet updated at MaxCells=2048");
    assertFieldParity(f, b, "max_cells_2048_update_parity");

    // Tick at 2048 cells: neighbor transfers cannot allocate new cells beyond 2048
    f.tick(0.05f, {5.f, 0.f, 0.f});
    ElementalFieldPerfContract::verifyInvariants(f, "after_tick_at_2048");
    require(ElementalFieldPerfContract::entryCount(f) <= ElementalCfg::MaxCells,
            "tick at MaxCells never exceeds 2048");

    // Explicit toErase-after-transfers edge case:
    // Cell (0,0) decays below 0.004 in Phase 1 (scheduled in toErase), receives Phase 2 heat transfer
    // from neighbor (1,0), and MUST still be erased in Phase 3 (matching BaselineElementalField).
    {
      std::vector<uint8_t> edgeArchive;
      {
        Tempest::MemWriter wr(edgeArchive);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(2u));
        fout.write(int32_t(0), int32_t(0), 0.005f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f);
        fout.write(int32_t(1), int32_t(0), 0.95f,  1.f, 0.f, 0.f, 0.f, 0.f, 0.f);
      }
      ElementalField edgeOpt;
      BaselineElementalField edgeBase;
      {
        Tempest::MemReader rd(edgeArchive);
        SaveArchive fin(rd);
        edgeOpt.load(fin);
      }
      {
        Tempest::MemReader rd(edgeArchive);
        SaveArchive fin(rd);
        edgeBase.load(fin);
      }
      edgeOpt.tick(0.05f, {-5.f, 0.f, 0.f});
      edgeBase.tick(0.05f, {-5.f, 0.f, 0.f});
      ElementalFieldPerfContract::verifyInvariants(edgeOpt, "toErase_after_transfers");
      assertFieldParity(edgeOpt, edgeBase, "toErase_after_transfers_parity");
    }

    // Verify thousands of erase/reinsert cycles via decay + clear leave zero tombstones
    f.clear();
    for(int cycle = 0; cycle < 20; ++cycle) {
      for(int j = 0; j < 200; ++j)
        f.addFire({float(cycle * 500 + j * 100) + 50.f, 0.f, 50.f}, 50.f, 0.05f, 0.f);
      for(int s = 0; s < 30; ++s)
        f.tick(0.05f, {0.f, 0.f, 0.f});
      ElementalFieldPerfContract::verifyInvariants(f, "erase_reinsert_cycle");
      }
  }

  // Cross-save/load & corrupt/truncated/NaN archive recovery
  {
    ElementalField src;
    BaselineElementalField base;
    src.addFire({150.f, 10.f, 250.f}, 180.f, 0.9f, 0.8f);
    base.addFire({150.f, 10.f, 250.f}, 180.f, 0.9f, 0.8f);
    src.addFrost({750.f, -5.f, 250.f}, 160.f, 0.85f);
    base.addFrost({750.f, -5.f, 250.f}, 160.f, 0.85f);
    src.addWater({750.f, -5.f, 350.f}, 120.f, 0.7f);
    base.addWater({750.f, -5.f, 350.f}, 120.f, 0.7f);
    src.tick(0.05f, {3.f, 0.f, 0.f});
    base.tick(0.05f, {3.f, 0.f, 0.f});

    // Save from ElementalField -> Load into BaselineElementalField and ElementalField
    std::vector<uint8_t> bytesOpt;
    {
      Tempest::MemWriter wr(bytesOpt);
      SaveArchive fout(wr);
      src.save(fout);
    }
    ElementalField dstOpt;
    BaselineElementalField dstBase;
    {
      Tempest::MemReader rd(bytesOpt);
      SaveArchive fin(rd);
      dstOpt.load(fin);
    }
    {
      Tempest::MemReader rd(bytesOpt);
      SaveArchive fin(rd);
      dstBase.load(fin);
    }
    ElementalFieldPerfContract::verifyInvariants(dstOpt, "after_load");
    // Note: epoch after load is 1 (clear + load) while src had higher epoch; compare snapshots & stats counts
    require(dstOpt.stats().activeCells == dstBase.stats().activeCells, "load activeCells parity");
    assertFieldParity(dstOpt, dstBase, "save_load_cross_parity", true);

    // Bad magic
    {
      std::vector<uint8_t> badMagic;
      {
        Tempest::MemWriter wr(badMagic);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0xDEADBEEFu), uint16_t(1u), fout.worldName(), uint32_t(1u));
      }
      Tempest::MemReader rd(badMagic);
      SaveArchive fin(rd);
      dstOpt.load(fin);
      require(dstOpt.empty(), "bad magic leaves field empty");
      ElementalFieldPerfContract::verifyInvariants(dstOpt, "bad_magic");
    }

    // Bad schema
    {
      std::vector<uint8_t> badSchema;
      {
        Tempest::MemWriter wr(badSchema);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0x31464C45u), uint16_t(99u), fout.worldName(), uint32_t(1u));
      }
      Tempest::MemReader rd(badSchema);
      SaveArchive fin(rd);
      dstOpt.load(fin);
      require(dstOpt.empty(), "bad schema leaves field empty");
      ElementalFieldPerfContract::verifyInvariants(dstOpt, "bad_schema");
    }

    // Count > MaxCells
    {
      std::vector<uint8_t> badCount;
      {
        Tempest::MemWriter wr(badCount);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(ElementalCfg::MaxCells + 1u));
      }
      Tempest::MemReader rd(badCount);
      SaveArchive fin(rd);
      dstOpt.load(fin);
      require(dstOpt.empty(), "count > MaxCells rejected cleanly");
      ElementalFieldPerfContract::verifyInvariants(dstOpt, "bad_count");
    }

    // Truncated stream -> catch std::exception -> clear()
    {
      std::vector<uint8_t> truncated;
      {
        Tempest::MemWriter wr(truncated);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(5u));
        fout.write(int32_t(1), int32_t(2), 0.5f); // missing remaining fields
      }
      Tempest::MemReader rd(truncated);
      SaveArchive fin(rd);
      dstOpt.load(fin);
      require(dstOpt.empty(), "truncated archive recovers to empty field");
      ElementalFieldPerfContract::verifyInvariants(dstOpt, "truncated_archive");
    }

    // All-NaN records -> 0 valid cells -> empty & buckets.empty()
    {
      std::vector<uint8_t> nanArchive;
      {
        Tempest::MemWriter wr(nanArchive);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(2u));
        const float qnan = std::numeric_limits<float>::quiet_NaN();
        fout.write(int32_t(1), int32_t(1), qnan, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f);
        fout.write(int32_t(2), int32_t(2), 0.5f, qnan, 0.f, 0.f, 0.f, 0.f, 0.f);
      }
      Tempest::MemReader rd(nanArchive);
      SaveArchive fin(rd);
      dstOpt.load(fin);
      require(dstOpt.empty(), "all-NaN records produce empty field");
      ElementalFieldPerfContract::verifyInvariants(dstOpt, "all_nan_archive");
    }

    // Duplicate keys in archive -> overwrite semantics matching std::unordered_map
    {
      std::vector<uint8_t> dupArchive;
      {
        Tempest::MemWriter wr(dupArchive);
        SaveArchive fout(wr);
        fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
        fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(2u));
        fout.write(int32_t(3), int32_t(4), 0.2f, 0.3f, 0.1f, 0.0f, 0.0f, 0.0f, 10.f);
        fout.write(int32_t(3), int32_t(4), 0.9f, 0.7f, 0.5f, 0.0f, 0.0f, 0.0f, 20.f);
      }
      ElementalField dupOpt;
      BaselineElementalField dupBase;
      {
        Tempest::MemReader rd(dupArchive);
        SaveArchive fin(rd);
        dupOpt.load(fin);
      }
      {
        Tempest::MemReader rd(dupArchive);
        SaveArchive fin(rd);
        dupBase.load(fin);
      }
      ElementalFieldPerfContract::verifyInvariants(dupOpt, "dup_keys_archive");
      assertFieldParity(dupOpt, dupBase, "dup_keys_parity");
    }
  }

  // dtSec <= 0, clear() idempotency, and ElementalCfg switches
  {
    ElementalField f;
    f.clear();
    require(f.epoch() == 0u, "clear() on empty field must not increment epoch");
    f.addFire({50.f, 0.f, 50.f}, 80.f, 0.8f, 0.8f);
    const uint64_t ep1 = f.epoch();
    f.tick(0.f, {10.f, 0.f, 0.f});
    f.tick(-0.1f, {10.f, 0.f, 0.f});
    require(f.epoch() == ep1, "dtSec <= 0 tick must not modify stateEpoch");
    require(f.stats().tickUs == 0u, "dtSec <= 0 tick reports tickUs == 0");

    ElementalCfg::setBenchSwitch(0);
    f.addFire({500.f, 0.f, 500.f}, 120.f, 1.f, 1.f);
    require(f.sample({500.f, 0.f, 500.f}).temp == 0.f, "disabled field ignores addFire");
    f.tick(0.05f, {5.f, 0.f, 0.f});
    require(!f.stats().enabled, "disabled field stats.enabled == false");
    ElementalCfg::setBenchSwitch(1);
  }
  }

// ============================================================================
// 3. 1-to-1 Parity vs BaselineElementalField (Scripted + Randomized)
// ============================================================================

void testOneToOneParity() {
  ElementalField f;
  BaselineElementalField b;

  // A) Scripted multi-element interaction (fire, frost, water, rain, wind, decay to empty)
  f.setGlobalRain(0.35f);
  b.setGlobalRain(0.35f);

  f.addFire({150.f, 10.f, 150.f}, 240.f, 0.95f, 1.0f);
  b.addFire({150.f, 10.f, 150.f}, 240.f, 0.95f, 1.0f);
  assertFieldParity(f, b, "scripted_add_fire");

  f.addFrost({450.f, 10.f, 150.f}, 210.f, 0.85f);
  b.addFrost({450.f, 10.f, 150.f}, 210.f, 0.85f);
  assertFieldParity(f, b, "scripted_add_frost");

  f.addWater({300.f, 10.f, 250.f}, 200.f, 0.75f);
  b.addWater({300.f, 10.f, 250.f}, 200.f, 0.75f);
  assertFieldParity(f, b, "scripted_add_water");

  for(int step = 0; step < 60; ++step) {
    const Tempest::Vec3 wind(4.5f * std::cos(float(step) * 0.1f), 0.f, 2.5f * std::sin(float(step) * 0.1f));
    f.tick(0.05f, wind);
    b.tick(0.05f, wind);
    if(step % 10 == 0) {
      ElementalFieldPerfContract::verifyInvariants(f, "scripted_tick");
      assertFieldParity(f, b, "scripted_tick_parity");
      }
    }

  // Heavy rain extinguishes active wildfire fronts so no new dry cells ignite, then clear rain and decay to empty
  f.setGlobalRain(1.0f);
  b.setGlobalRain(1.0f);
  for(int step = 0; step < 120; ++step) {
    f.tick(0.05f, {1.f, 0.f, 0.f});
    b.tick(0.05f, {1.f, 0.f, 0.f});
    }
  assertFieldParity(f, b, "scripted_rain_extinguish_parity");

  f.setGlobalRain(0.f);
  b.setGlobalRain(0.f);
  for(int step = 0; step < 8000 && (!f.empty() || !b.empty()); ++step) {
    f.tick(0.05f, {1.f, 0.f, 0.f});
    b.tick(0.05f, {1.f, 0.f, 0.f});
    }
  require(f.empty() && b.empty(), "both fields decay to empty");
  ElementalFieldPerfContract::verifyInvariants(f, "scripted_full_decay");
  assertFieldParity(f, b, "scripted_full_decay_parity");

  // B) Distinct-heat FireLight exact parity + general tied-heat structural bounds
  {
    ElementalField lf;
    BaselineElementalField lb;
    // Place 6 separated fire patches with distinct intensities -> unique sorted heats & unambiguous clusters
    const float intensities[6] = {0.98f, 0.90f, 0.82f, 0.74f, 0.66f, 0.58f};
    for(int i = 0; i < 6; ++i) {
      const Tempest::Vec3 p(float(i) * 900.f + 50.f, float(i) * 15.f, 50.f);
      lf.addFire(p, 50.f, intensities[i], 0.9f);
      lb.addFire(p, 50.f, intensities[i], 0.9f);
      }
    assertFieldParity(lf, lb, "distinct_heat_firelights_parity", true);

    // Tied-heat structural bounds
    ElementalField tied;
    for(int i = 0; i < 12; ++i)
      tied.addFire({float(i) * 500.f, 0.f, 3000.f}, 180.f, 1.0f, 1.0f);
    std::vector<ElementalField::FireLight> lights;
    tied.collectFireLights(lights, 3.0f, 5u);
    require(lights.size() <= 5u && !lights.empty(), "tied-heat fireLights respects maxLights");
    for(const auto& l : lights) {
      require(std::isfinite(l.pos.x) && std::isfinite(l.pos.y) && std::isfinite(l.pos.z), "light pos finite");
      require(l.rangeCm >= 380.f && l.rangeCm <= 860.f, "light range in [380, 860]");
      require(l.intensity > 0.f && l.color.x > l.color.y && l.color.y > l.color.z, "light warm color");
      }
  }

  // C) Randomized fuzz parity (non-saturated cell count < MaxCells)
  {
    ElementalField rf;
    BaselineElementalField rb;
    std::mt19937 rng(20261222u);
    std::uniform_real_distribution<float> posDist(-1200.f, 1200.f);
    std::uniform_real_distribution<float> radDist(60.f, 220.f);
    std::uniform_real_distribution<float> valDist(0.2f, 1.0f);
    std::uniform_real_distribution<float> windDist(-6.f, 6.f);

    std::vector<ElementalField::VfxEvent> vfxO, vfxB;
    for(int step = 0; step < 80; ++step) {
      const uint32_t op = uint32_t(rng() % 10u);
      if(op < 3u) {
        const Tempest::Vec3 p(posDist(rng), float(int32_t(rng() % 50)), posDist(rng));
        const float r = radDist(rng);
        const float s = valDist(rng);
        const float fl = valDist(rng);
        rf.addFire(p, r, s, fl);
        rb.addFire(p, r, s, fl);
        } else if(op < 5u) {
        const Tempest::Vec3 p(posDist(rng), float(int32_t(rng() % 50)), posDist(rng));
        const float r = radDist(rng);
        const float s = valDist(rng);
        rf.addFrost(p, r, s);
        rb.addFrost(p, r, s);
        } else if(op < 7u) {
        const Tempest::Vec3 p(posDist(rng), float(int32_t(rng() % 50)), posDist(rng));
        const float r = radDist(rng);
        const float w = valDist(rng);
        rf.addWater(p, r, w);
        rb.addWater(p, r, w);
        } else if(op == 7u) {
        const float rain = (rng() % 2u == 0u) ? valDist(rng) : 0.f;
        rf.setGlobalRain(rain);
        rb.setGlobalRain(rain);
        }
      const Tempest::Vec3 wind(windDist(rng), 0.f, windDist(rng));
      vfxO.clear();
      vfxB.clear();
      rf.tick(0.05f, wind, &vfxO);
      rb.tick(0.05f, wind, &vfxB);
      require(vfxO.size() <= 16u && vfxB.size() <= 16u, "vfxBudget <= 16");
      ElementalFieldPerfContract::verifyInvariants(rf, "fuzz_step");
      assertFieldParity(rf, rb, "fuzz_step_parity");
      }
  }
  }

// ============================================================================
// 4. Multi-Threaded Reader/Writer Stress Test under `sync`
// ============================================================================

void testConcurrentStress() {
  ElementalField f;
  std::atomic<bool> stop{false};

  std::vector<std::thread> readers;
  for(int t = 0; t < 4; ++t) {
    readers.emplace_back([&, t]() {
      std::vector<ElementalField::CellSnapshot> snap;
      std::vector<ElementalField::FrozenCell>   frozen;
      std::vector<ElementalField::FireLight>    lights;
      uint32_t iter = 0;
      while(!stop.load(std::memory_order_acquire)) {
        const float x = float((iter + uint32_t(t * 7)) % 15u) * 120.f;
        const auto s = f.sample({x, 0.f, 100.f});
        require(std::isfinite(s.temp) && std::isfinite(s.frost) && std::isfinite(s.wet),
                "concurrent sample must stay finite");
        (void)f.isSlippery({x, 0.f, 100.f});
        (void)f.empty();
        (void)f.epoch();
        const auto st = f.stats();
        require(st.activeCells <= ElementalCfg::MaxCells, "concurrent stats <= MaxCells");
        if((iter & 7u) == 0u) {
          f.collectSnapshot(snap);
          f.collectFrozenCells(frozen);
          f.collectFireLights(lights, float(iter) * 0.05f, 8u);
          require(lights.size() <= 8u, "concurrent fireLights <= 8");
          }
        ++iter;
        }
      });
    }

  for(int step = 0; step < 300; ++step) {
    if((step % 50) == 0)
      f.clear();
    f.addFire({float((step % 10) * 150), 0.f, 100.f}, 180.f, 0.9f, 0.9f);
    f.addFrost({float(((step + 3) % 10) * 150), 0.f, 200.f}, 150.f, 0.8f);
    f.addWater({float(((step + 5) % 10) * 150), 0.f, 150.f}, 140.f, 0.7f);
    f.tick(0.033f, {3.f, 0.f, 1.f});
    }

  stop.store(true, std::memory_order_release);
  for(auto& th : readers)
    th.join();

  ElementalFieldPerfContract::verifyInvariants(f, "post_concurrent_stress");
  }

// ============================================================================
// 5. Paired A/B/B/A Microbenchmarks & Allocation Comparison
// ============================================================================

struct BenchStats final {
  double p50Us = 0.0;
  double p95Us = 0.0;
  };

BenchStats computeBenchStats(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  BenchStats s{};
  const size_t n = samples.size();
  if(n == 0u)
    return s;
  s.p50Us = (n % 2u == 1u) ? samples[n / 2u] : 0.5 * (samples[n / 2u - 1u] + samples[n / 2u]);
  const size_t idx95 = std::min(n - 1u, size_t(double(n - 1u) * 0.95));
  s.p95Us = samples[idx95];
  return s;
  }

template <class Fn>
double measureBatchUs(size_t iters, Fn&& fn) {
  using Clock = std::chrono::steady_clock;
  const auto t0 = Clock::now();
  for(size_t i = 0; i < iters; ++i)
    fn(i);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  const auto t1 = Clock::now();
  return std::chrono::duration<double, std::micro>(t1 - t0).count() / double(iters);
  }

template <class FieldT>
void seedWildfireScene(FieldT& field, uint32_t targetCells) {
  field.clear();
  std::vector<ElementalField::CellSnapshot> snap;
  snap.reserve(ElementalCfg::MaxCells);
  uint32_t idx = 0u;
  while(idx < 4096u) {
    const float x = float(idx % 32u) * 350.f + 50.f;
    const float z = float(idx / 32u) * 350.f + 50.f;
    if((idx % 5u) == 0u)
      field.addFrost({x, 0.f, z}, 120.f, 0.85f);
    else if((idx % 7u) == 0u)
      field.addWater({x, 0.f, z}, 120.f, 0.75f);
    else
      field.addFire({x, 0.f, z}, 120.f, 0.90f, 0.95f);
    ++idx;
    if((idx & 3u) == 0u) {
      field.collectSnapshot(snap);
      if(snap.size() >= targetCells)
        break;
      }
    }
  // Ensure stats() reflects activeCells before benchmarking
  field.tick(0.016f, {3.5f, 0.f, 1.5f});
  }

void runPairedBenchmarks() {
  constexpr size_t Rounds = 25;

  auto printBench = [](const char* name,
                       const std::vector<double>& bUs, const std::vector<double>& aUs,
                       uint64_t bAllocs, uint64_t bBytes,
                       uint64_t aAllocs, uint64_t aBytes) {
    const BenchStats sb = computeBenchStats(bUs);
    const BenchStats sa = computeBenchStats(aUs);
    const double speedup = (sa.p50Us > 0.0) ? (sb.p50Us / sa.p50Us) : 0.0;
    std::printf("  %-22s base p50=%8.2f us (p95=%8.2f us, allocs=%5llu / %7llu B) | "
                "opt p50=%8.2f us (p95=%8.2f us, allocs=%3llu / %5llu B) | speedup=%.2fx\n",
                name,
                sb.p50Us, sb.p95Us,
                static_cast<unsigned long long>(bAllocs), static_cast<unsigned long long>(bBytes),
                sa.p50Us, sa.p95Us,
                static_cast<unsigned long long>(aAllocs), static_cast<unsigned long long>(aBytes),
                speedup);
    };

  std::printf("[ElementalField paired A/B/B/A microbenchmarks] (rounds=%zu)\n", Rounds);

  // 1. tick_wildfire (~768 active burning/frost/wet cells)
  {
    BaselineElementalField b;
    ElementalField         o;
    // Pre-warm `o` to max capacity (2048 entries / 4096 buckets) + full scratchTransfers & scratchToErase capacity
    seedWildfireScene(o, ElementalCfg::MaxCells);
    for(int w = 0; w < 2; ++w)
      o.tick(0.016f, {3.5f, 0.f, 1.5f});
    seedWildfireScene(o, 1024u);
    for(int j = 0; j < 256; ++j)
      o.addFire({-8000.f - float(j) * 100.f, 0.f, -8000.f}, 50.f, 0.05f, 0.f);
    for(int w = 0; w < 10; ++w)
      o.tick(0.05f, {3.5f, 0.f, 1.5f});

    auto resetBoth = [&]() {
      seedWildfireScene(b, 768u);
      seedWildfireScene(o, 768u);
      };
    resetBoth();

    uint64_t bAlloc = 0, bBytes = 0, oAlloc = 0, oBytes = 0;
    {
      ScopedAllocCounter c(bAlloc, bBytes);
      for(int i = 0; i < 16; ++i)
        b.tick(0.016f, {3.5f, 0.f, 1.5f});
    }
    {
      ScopedAllocCounter c(oAlloc, oBytes);
      for(int i = 0; i < 16; ++i)
        o.tick(0.016f, {3.5f, 0.f, 1.5f});
    }
    if(kCanCountAllocs) {
      require(oAlloc == 0u && oBytes == 0u, "bench tick_wildfire opt must have 0 steady allocs");
      require(bAlloc > 0u, "bench tick_wildfire baseline allocates");
      }

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      resetBoth();
      auto runB = [&]() {
        return measureBatchUs(24u, [&](size_t) {
          b.tick(0.016f, {3.5f, 0.f, 1.5f});
          });
        };
      auto runO = [&]() {
        return measureBatchUs(24u, [&](size_t) {
          o.tick(0.016f, {3.5f, 0.f, 1.5f});
          });
        };
      if((r % 2u) == 0u) {
        bSamples[r] = runB();
        oSamples[r] = runO();
        } else {
        oSamples[r] = runO();
        bSamples[r] = runB();
        }
      }
    printBench("tick_wildfire_768", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
  }

  // 2. sample_hot (1024 active cells, 2048 sample() queries per batch)
  {
    BaselineElementalField b;
    ElementalField         o;
    seedWildfireScene(b, 1024u);
    seedWildfireScene(o, 1024u);

    uint64_t bAlloc = 0, bBytes = 0, oAlloc = 0, oBytes = 0;
    {
      ScopedAllocCounter c(bAlloc, bBytes);
      for(int i = 0; i < 256; ++i) {
        const auto s = b.sample({float(i * 41 % 4000), 0.f, float(i * 29 % 4000)});
        doNotOptimize(s);
        }
    }
    {
      ScopedAllocCounter c(oAlloc, oBytes);
      for(int i = 0; i < 256; ++i) {
        const auto s = o.sample({float(i * 41 % 4000), 0.f, float(i * 29 % 4000)});
        doNotOptimize(s);
        }
    }
    if(kCanCountAllocs)
      require(oAlloc == 0u && oBytes == 0u, "bench sample_hot opt 0 allocs");

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      auto runB = [&]() {
        return measureBatchUs(2048u, [&](size_t i) {
          const auto s = b.sample({float((i * 41u) % 4000u), 0.f, float((i * 29u) % 4000u)});
          doNotOptimize(s);
          });
        };
      auto runO = [&]() {
        return measureBatchUs(2048u, [&](size_t i) {
          const auto s = o.sample({float((i * 41u) % 4000u), 0.f, float((i * 29u) % 4000u)});
          doNotOptimize(s);
          });
        };
      if((r % 2u) == 0u) {
        oSamples[r] = runO();
        bSamples[r] = runB();
        } else {
        bSamples[r] = runB();
        oSamples[r] = runO();
        }
      }
    printBench("sample_hot_1024", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
  }

  // 3. collect_fire_lights (1024 active cells, pre-reserved `out`)
  {
    BaselineElementalField b;
    ElementalField         o;
    seedWildfireScene(b, 1024u);
    seedWildfireScene(o, 1024u);
    std::vector<ElementalField::FireLight> outB, outO;
    outB.reserve(16u);
    outO.reserve(16u);
    b.collectFireLights(outB, 0.f, 8u);
    o.collectFireLights(outO, 0.f, 8u);

    uint64_t bAlloc = 0, bBytes = 0, oAlloc = 0, oBytes = 0;
    {
      ScopedAllocCounter c(bAlloc, bBytes);
      for(int i = 0; i < 16; ++i) {
        b.collectFireLights(outB, float(i) * 0.05f, 8u);
        doNotOptimize(outB);
        }
    }
    {
      ScopedAllocCounter c(oAlloc, oBytes);
      for(int i = 0; i < 16; ++i) {
        o.collectFireLights(outO, float(i) * 0.05f, 8u);
        doNotOptimize(outO);
        }
    }
    if(kCanCountAllocs) {
      require(oAlloc == 0u && oBytes == 0u, "bench collect_fire_lights opt 0 allocs");
      require(bAlloc > 0u, "bench collect_fire_lights baseline allocates");
      }

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      auto runB = [&]() {
        return measureBatchUs(128u, [&](size_t i) {
          b.collectFireLights(outB, float(i) * 0.05f, 8u);
          doNotOptimize(outB);
          });
        };
      auto runO = [&]() {
        return measureBatchUs(128u, [&](size_t i) {
          o.collectFireLights(outO, float(i) * 0.05f, 8u);
          doNotOptimize(outO);
          });
        };
      if((r % 2u) == 0u) {
        bSamples[r] = runB();
        oSamples[r] = runO();
        } else {
        oSamples[r] = runO();
        bSamples[r] = runB();
        }
      }
    printBench("collect_fire_lights", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
  }

  // 4. collect_snapshot (1024 active cells, pre-reserved `out`)
  {
    BaselineElementalField b;
    ElementalField         o;
    seedWildfireScene(b, 1024u);
    seedWildfireScene(o, 1024u);
    std::vector<ElementalField::CellSnapshot> outB, outO;
    outB.reserve(2048u);
    outO.reserve(2048u);
    b.collectSnapshot(outB);
    o.collectSnapshot(outO);

    uint64_t bAlloc = 0, bBytes = 0, oAlloc = 0, oBytes = 0;
    {
      ScopedAllocCounter c(bAlloc, bBytes);
      for(int i = 0; i < 16; ++i) {
        b.collectSnapshot(outB);
        doNotOptimize(outB);
        }
    }
    {
      ScopedAllocCounter c(oAlloc, oBytes);
      for(int i = 0; i < 16; ++i) {
        o.collectSnapshot(outO);
        doNotOptimize(outO);
        }
    }
    if(kCanCountAllocs)
      require(oAlloc == 0u && oBytes == 0u, "bench collect_snapshot opt 0 allocs");

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      auto runB = [&]() {
        return measureBatchUs(256u, [&](size_t) {
          b.collectSnapshot(outB);
          doNotOptimize(outB);
          });
        };
      auto runO = [&]() {
        return measureBatchUs(256u, [&](size_t) {
          o.collectSnapshot(outO);
          doNotOptimize(outO);
          });
        };
      if((r % 2u) == 0u) {
        oSamples[r] = runO();
        bSamples[r] = runB();
        } else {
        bSamples[r] = runB();
        oSamples[r] = runO();
        }
      }
    printBench("collect_snapshot_1024", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
  }

  // 5. add_fire_patch (warm clear + repeated addFire/addFrost/addWater, exercising fast radius reject & flat insert)
  {
    BaselineElementalField b;
    ElementalField         o;
    // Warm o to 4096-bucket capacity first
    seedWildfireScene(o, 1200u);
    o.clear();

    uint64_t bAlloc = 0, bBytes = 0, oAlloc = 0, oBytes = 0;
    {
      b.clear();
      ScopedAllocCounter c(bAlloc, bBytes);
      for(int i = 0; i < 8; ++i)
        b.addFire({float(i) * 900.f, 0.f, 0.f}, 500.f, 0.9f, 0.9f);
    }
    {
      o.clear();
      ScopedAllocCounter c(oAlloc, oBytes);
      for(int i = 0; i < 8; ++i)
        o.addFire({float(i) * 900.f, 0.f, 0.f}, 500.f, 0.9f, 0.9f);
    }
    if(kCanCountAllocs) {
      require(oAlloc == 0u && oBytes == 0u, "bench add_fire_patch warm opt 0 allocs");
      require(bAlloc > 0u, "bench add_fire_patch baseline allocates");
      }

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      auto runB = [&]() {
        return measureBatchUs(16u, [&](size_t) {
          b.clear();
          for(int i = 0; i < 8; ++i) {
            b.addFire({float(i) * 900.f, 0.f, 0.f}, 500.f, 0.9f, 0.9f);
            b.addFrost({float(i) * 900.f, 0.f, 1200.f}, 400.f, 0.8f);
            }
          });
        };
      auto runO = [&]() {
        return measureBatchUs(16u, [&](size_t) {
          o.clear();
          for(int i = 0; i < 8; ++i) {
            o.addFire({float(i) * 900.f, 0.f, 0.f}, 500.f, 0.9f, 0.9f);
            o.addFrost({float(i) * 900.f, 0.f, 1200.f}, 400.f, 0.8f);
            }
          });
        };
      if((r % 2u) == 0u) {
        bSamples[r] = runB();
        oSamples[r] = runO();
        } else {
        oSamples[r] = runO();
        bSamples[r] = runB();
        }
      }
    printBench("add_fire_frost_patch", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
  }
  }

} // namespace

int main() {
  const SwitchGuard switchGuard;

  testZeroAllocInvariants();
  testBoundarySaveLoadAndEdgeCases();
  testOneToOneParity();
  testConcurrentStress();
  runPairedBenchmarks();

  std::printf("gothic-elemental-perf-contract: %d checks passed, %d failed\n",
              g_passed.load(std::memory_order_relaxed),
              g_failed.load(std::memory_order_relaxed));
  return g_failed.load(std::memory_order_relaxed) == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
  }
