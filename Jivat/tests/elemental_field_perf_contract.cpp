// Headless contract test, 1-to-1 parity vs BaselineElementalField (std::unordered_map) &
// pre-optimization DynamicWorld::tickElemental / MovableVobs scans, global operator new
// zero-alloc invariants, callback-safe intrusive slot-list checks, and paired A/B/B/A
// microbenchmarks for ElementalField, Stream::cells spatial queries, and MovableVobs.

#include "physics/elementalfield.h"
#include "physics/dynamicworld_internal.h"
#include "physics/cloth.h"
#include "physics/fracture.h"
#include "physics/terrainqueries.h"
#include "physics/worldcollisionpages.h"
#include "worldchunkcookedsource.h"
#include "graphics/bounds.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "asset/staticmesh.h"
#include "asset/worldmesh.h"
#include "resources.h"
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
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <new>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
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

// White-box test seam declared as `friend struct DynamicWorldElementalContract;` in DynamicWorld.
struct DynamicWorldElementalContract final {
  using Body           = DynamicWorld::BodyData;
  using MovableVobs    = DynamicWorld::MovableVobs;
  using Stream         = DynamicWorld::Stream;
  using ElementalState = DynamicWorld::ElementalState;

  static bool streamInstalled(const DynamicWorld& w) noexcept {
    return w.stream != nullptr && w.stream->installed;
    }

  static uint32_t lastInspectedProps(const DynamicWorld& w) noexcept {
    return w.elemental != nullptr ? w.elemental->lastInspectedProps : 0u;
    }

  static size_t activePropsCount(const DynamicWorld& w) noexcept {
    return w.elemental != nullptr ? w.elemental->activeProps.size() : 0u;
    }

  static size_t bodiesCount(const DynamicWorld& w) noexcept {
    return w.movableVobs != nullptr ? w.movableVobs->bodies.size() : 0u;
    }

  static size_t trackedCount(const DynamicWorld& w) noexcept {
    return w.movableVobs != nullptr ? w.movableVobs->tracked.size() : 0u;
    }

  static size_t ridersCount(const DynamicWorld& w) noexcept {
    return w.movableVobs != nullptr ? w.movableVobs->riders.size() : 0u;
    }

  static size_t looseCount(const DynamicWorld& w) noexcept {
    return w.movableVobs != nullptr ? w.movableVobs->loose.size() : 0u;
    }

  static Body* findEntity(DynamicWorld& w, const std::string& key) {
    if(w.movableVobs == nullptr)
      return nullptr;
    const auto it = w.movableVobs->entities.find(key);
    return it != w.movableVobs->entities.end() ? it->second : nullptr;
    }

  static Body* findByZenId(DynamicWorld& w, uint32_t zenId) noexcept {
    if(w.movableVobs == nullptr)
      return nullptr;
    for(auto* b : w.movableVobs->bodies)
      if(b != nullptr && b->pose->zenId == zenId)
        return b;
    return nullptr;
    }

  static void track(DynamicWorld& w, Body& obj) {
    if(w.movableVobs != nullptr)
      w.movableVobs->track(obj);
    }

  static void untrack(DynamicWorld& w, Body& obj) noexcept {
    if(w.movableVobs != nullptr)
      w.movableVobs->untrack(obj);
    }

  static void insertRider(DynamicWorld& w, Body& obj) {
    if(w.movableVobs != nullptr)
      w.movableVobs->insertRider(obj);
    }

  static void eraseRider(DynamicWorld& w, Body& obj) noexcept {
    if(w.movableVobs != nullptr)
      w.movableVobs->eraseRider(obj);
    }

  static void insertLoose(DynamicWorld& w, Body& obj) {
    if(w.movableVobs != nullptr)
      w.movableVobs->insertLoose(obj);
    }

  static void eraseLoose(DynamicWorld& w, Body& obj) noexcept {
    if(w.movableVobs != nullptr)
      w.movableVobs->eraseLoose(obj);
    }

  static void updateSupport(DynamicWorld& w, Body& obj) {
    w.updateSupport(obj);
    }

  static void movePlatform(DynamicWorld& w, Body& platform, const Tempest::Matrix4x4& pose) {
    w.movePlatform(platform, pose);
    }

  static void resumeEntry(Body& obj) {
    if(obj.streamed != nullptr)
      obj.streamed->resume();
    }

  static bool isTracked(const Body* b) noexcept {
    return b != nullptr && b->isTracked();
    }

  static float frostBrittle(const Body* b) noexcept {
    return b != nullptr ? b->frostBrittle : 0.f;
    }

  static float health(const Body* b) noexcept {
    return b != nullptr ? b->health : 0.f;
    }

  static void setHealth(Body* b, float h) noexcept {
    if(b != nullptr)
      b->health = h;
    }

  static bool pendingBreak(const Body* b) noexcept {
    return b != nullptr && b->pendingBreak;
    }

  static bool burnBreak(const Body* b) noexcept {
    return b != nullptr && b->burnBreak;
    }

  static bool isBroken(const Body* b) noexcept {
    return b != nullptr && b->pose->broken;
    }

  static bool isResident(const Body* b) noexcept {
    return b != nullptr && b->body != nullptr && b->body->resident();
    }

  static bool inActiveProps(const DynamicWorld& w, const Body* b) noexcept {
    return b != nullptr && w.elemental != nullptr &&
           b->elementalOwner == w.elemental.get() &&
           b->elementalSlot != Body::InvalidSlot;
    }

  static void reserveSlotCapacities(DynamicWorld& w, size_t n) {
    if(w.movableVobs != nullptr) {
      w.movableVobs->tracked.reserve(n);
      w.movableVobs->riders.reserve(n);
      w.movableVobs->loose.reserve(n);
      }
    if(w.elemental != nullptr)
      w.elemental->activeProps.reserve(n);
    }

  static void verifyInvariants(const DynamicWorld& w, const char* context) {
    auto fail = [&](const char* detail) {
      std::fprintf(stderr, "FAIL [%s]: %s\n", context, detail);
      std::exit(EXIT_FAILURE);
      };

    if(w.movableVobs == nullptr)
      return;

    const auto& mv = *w.movableVobs;
    if(mv.bodiesIterDepth != 0u || mv.trackedIterDepth != 0u ||
       mv.ridersIterDepth != 0u || mv.looseIterDepth != 0u)
      fail("iterDepth must be 0 outside iteration");
    if(mv.bodiesDirty || mv.trackedDirty || mv.ridersDirty || mv.looseDirty)
      fail("dirty flag must be false when iterDepth == 0");

    auto checkList = [&](const std::vector<Body*>& vec,
                         uint32_t Body::* slotMember,
                         const char* name,
                         std::unordered_set<const Body*>& outMembers) {
      outMembers.clear();
      outMembers.reserve(vec.size());
      for(size_t i = 0; i < vec.size(); ++i) {
        const Body* b = vec[i];
        if(b == nullptr) {
          std::fprintf(stderr, "FAIL [%s]: %s contains nullptr outside iteration\n", context, name);
          std::exit(EXIT_FAILURE);
          }
        if(b->*slotMember != uint32_t(i)) {
          std::fprintf(stderr, "FAIL [%s]: %s slot index mismatch at %zu (slot=%u)\n",
                       context, name, i, b->*slotMember);
          std::exit(EXIT_FAILURE);
          }
        if(!outMembers.insert(b).second) {
          std::fprintf(stderr, "FAIL [%s]: %s contains duplicate BodyData*\n", context, name);
          std::exit(EXIT_FAILURE);
          }
        }
      };

    std::unordered_set<const Body*> bodySet, trackedSet, riderSet, looseSet, activeSet;
    checkList(mv.bodies,  &Body::bodySlot,    "bodies",  bodySet);
    checkList(mv.tracked, &Body::trackedSlot, "tracked", trackedSet);
    checkList(mv.riders,  &Body::riderSlot,   "riders",  riderSet);
    checkList(mv.loose,   &Body::looseSlot,   "loose",   looseSet);

    for(const Body* b : bodySet) {
      if(b->movableOwner != &mv)
        fail("body in bodies has wrong movableOwner");
      if(!trackedSet.count(b) && b->trackedSlot != Body::InvalidSlot)
        fail("untracked body has non-InvalidSlot trackedSlot");
      if(!riderSet.count(b) && b->riderSlot != Body::InvalidSlot)
        fail("non-rider body has non-InvalidSlot riderSlot");
      if(!looseSet.count(b) && b->looseSlot != Body::InvalidSlot)
        fail("movable body has non-InvalidSlot looseSlot");
      }
    for(const Body* b : trackedSet) {
      if(!bodySet.count(b))
        fail("tracked body missing from bodies");
      }
    for(const Body* b : riderSet) {
      if(b->registry != &mv)
        fail("rider missing registry");
      }
    for(const Body* b : looseSet) {
      if(b->registry != &mv || b->platform || b->movableOwner != nullptr)
        fail("loose body invalid registry/platform/movableOwner");
      }

    if(w.elemental != nullptr) {
      const auto& el = *w.elemental;
      if(el.activeIterDepth != 0u || el.activeDirty)
        fail("elemental activeProps iterDepth/dirty non-zero outside iteration");
      checkList(el.activeProps, &Body::elementalSlot, "activeProps", activeSet);
      for(const Body* b : activeSet) {
        if(b->elementalOwner != &el)
          fail("activeProp has wrong elementalOwner");
        if(!bodySet.count(b))
          fail("activeProp missing from bodies");
        }
      for(const Body* b : bodySet) {
        if(!activeSet.count(b) &&
           (b->elementalSlot != Body::InvalidSlot || b->elementalOwner != nullptr))
          fail("inactive body has dangling elementalSlot/elementalOwner");
        }
      }
    }

  static bool baselineOutsideField(const Tempest::Matrix4x4& m, const Tempest::Vec3 (&bounds)[2],
                                   const Tempest::Vec2& lo, const Tempest::Vec2& hi) {
    constexpr float slack = ElementalCfg::CellSizeCm + 300.f;
    const auto  half  = (bounds[1] - bounds[0]) * 0.5f;
    auto        c     = bounds[0] + half;
    float       scale = 0.f;
    for(int i = 0; i < 3; ++i)
      scale = std::max(scale, Tempest::Vec3(m.at(i, 0), m.at(i, 1), m.at(i, 2)).quadLength());
    m.project(c);
    const float r = half.length() * std::sqrt(scale) + slack;
    return c.x < lo.x - r || c.x > hi.x + r || c.z < lo.y - r || c.z > hi.y + r;
    }

  // Verbatim pre-optimization DynamicWorld::tickElemental oracle (full movableVobs->bodies scan).
  static uint32_t baselineTickElemental(DynamicWorld& w, const ElementalField& field, float dtSec,
                                        const Tempest::Vec3& observerPos, bool hasObserver) {
    constexpr float kObsRadiusCm = 4800.f;
    constexpr float kIceKeep     = 0.35f;
    constexpr float kFireBurnThr = 0.30f;
    constexpr float kFireDps     = 22.0f;
    constexpr float kFrostThr    = 0.35f;

    const bool fieldEmpty = field.empty();
    if(w.elemental != nullptr) {
      w.elemental->observer    = observerPos;
      w.elemental->hasObserver = hasObserver;
      if(fieldEmpty)
        w.elemental->frozen.clear();
      }
    if(!ElementalCfg::enabled()) {
      if(w.elemental != nullptr &&
         (!w.elemental->iceSlabs.empty() || w.elemental->burningProps != 0u ||
          w.elemental->frozenProps != 0u || !w.elemental->activeProps.empty()))
        w.clearElemental();
      if(w.elemental != nullptr)
        w.elemental->lastInspectedProps = 0u;
      w.releaseIceLoads();
      return 0u;
      }
    if(fieldEmpty) {
      if(w.elemental == nullptr)
        return 0u;
      if(w.elemental->iceSlabs.empty() && w.elemental->burningProps == 0u && w.elemental->frozenProps == 0u) {
        w.elemental->lastTickUs = 0u;
        w.elemental->lastInspectedProps = 0u;
        w.releaseIceLoads();
        return 0u;
        }
      }

    const auto t0 = std::chrono::steady_clock::now();
    if(w.elemental == nullptr)
      w.elemental = std::make_unique<ElementalState>();

    const float dt        = std::clamp(dtSec, 0.f, 0.1f);
    const float maxDistSq = kObsRadiusCm * kObsRadiusCm;
    w.elemental->observer    = observerPos;
    w.elemental->hasObserver = hasObserver;
    w.elemental->frozen.clear();
    if(!fieldEmpty)
      field.collectFrozenCells(w.elemental->frozen, kIceKeep);
    w.updateIceSlabs();

    uint32_t burningProps   = 0u;
    uint32_t frozenProps    = 0u;
    uint32_t inspectedProps = 0u;
    if(w.movableVobs != nullptr && w.movableVobs->destructionEnabled) {
      Tempest::Vec2 lo, hi;
      field.boundsXZ(lo, hi);
      for(auto* obj : w.movableVobs->bodies) {
        if(obj == nullptr || obj->body == nullptr || !obj->body->resident() || obj->fractureRule == nullptr ||
           obj->movableShape == nullptr || obj->movableShape->fracture == nullptr ||
           obj->pose->broken || obj->pendingBreak)
          continue;

        ++inspectedProps;

        if(fieldEmpty) {
          obj->frostBrittle = 0.f;
          continue;
          }

        if(baselineOutsideField(obj->current, obj->localBounds, lo, hi)) {
          obj->frostBrittle = 0.f;
          continue;
          }

        const Tempest::Vec3 pos = obj->body->centerOfMass();
        if(hasObserver) {
          const float dx = pos.x - observerPos.x;
          const float dz = pos.z - observerPos.z;
          if(dx * dx + dz * dz > maxDistSq) {
            obj->frostBrittle = 0.f;
            continue;
            }
          }

        const auto s = field.sample(pos);
        if(s.frost >= kFrostThr) {
          obj->frostBrittle = std::clamp(s.frost, 0.f, 1.f);
          ++frozenProps;
          } else {
          obj->frostBrittle = 0.f;
          }

        if(s.temp > kFireBurnThr &&
           fracturePropFlammable(obj->fractureRule->className, obj->movableShape->material)) {
          ++burningProps;
          if(dt > 0.f) {
            const float heat01 = std::clamp((s.temp - kFireBurnThr) / (1.f - kFireBurnThr), 0.f, 1.f);
            const float burnDmg = kFireDps * heat01 * dt;
            obj->health = std::max(0.f, obj->health - burnDmg);
            if(obj->health <= 0.001f) {
              obj->pendingBreak   = true;
              obj->burnBreak      = true;
              w.movableVobs->track(*obj);
              obj->traceTime      = w.traceTime;
              obj->traceCulprit   = "fire";
              obj->breakHit       = FractureHit::Spell;
              obj->breakPoint     = pos;
              obj->breakDirection = Tempest::Vec3(0.f, 1.f, 0.f);
              obj->breakImpulse   = 65.f;
              ++w.elemental->burnedBreaks;
              }
            }
          }
        }
      }

    if(w.clothWorld != nullptr) {
      if(!fieldEmpty)
        w.clothWorld->applyElementalField(field);
      else
        w.clothWorld->clearElementalField();
      }

    w.elemental->burningProps       = burningProps;
    w.elemental->frozenProps        = frozenProps;
    w.elemental->lastInspectedProps = inspectedProps;
    w.elemental->lastTickUs         = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count());
    return inspectedProps;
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

// ============================================================================
// 6. DynamicWorld::tickElemental Spatial Query & MovableVobs Contract Tests
// ============================================================================

struct TempDirGuard final {
  std::filesystem::path path;

  explicit TempDirGuard(const char* prefix) {
    static std::atomic<uint64_t> seq{0};
    const uint64_t id = seq.fetch_add(1u, std::memory_order_relaxed);
    const auto stamp = uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
    path = std::filesystem::temp_directory_path() /
           (std::string(prefix) + "-" + std::to_string(stamp) + "-" + std::to_string(id));
    std::filesystem::create_directories(path);
    }

  ~TempDirGuard() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    }

  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  };

struct FractureEnvGuard final {
  TempDirGuard dir{"gothic-elem-fracture"};
  std::string  oldEnv;
  bool         hadOld = false;

  static void writeSubBoxFracture(const std::filesystem::path& filePath, const Tempest::Vec3& dimCm) {
    std::ofstream out(filePath);
    out << "GOTHIC_FRACTURE 1\npieces 8\n";
    const float sx = dimCm.x * 0.5f;
    const float sy = dimCm.y * 0.5f;
    const float sz = dimCm.z * 0.5f;
    const double vol = double(sx) * double(sy) * double(sz);
    static constexpr int kFaces[12][3] = {
      {0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6},
      {0, 7, 4}, {0, 3, 7}, {1, 6, 2}, {1, 5, 6},
      {0, 5, 1}, {0, 4, 5}, {3, 6, 7}, {3, 2, 6}
      };
    for(int ox : {-1, 1}) {
      for(int oy : {-1, 1}) {
        for(int oz : {-1, 1}) {
          const float cx = float(ox) * (sx * 0.5f);
          const float cy = float(oy) * (sy * 0.5f);
          const float cz = float(oz) * (sz * 0.5f);
          const float hx = sx * 0.5f;
          const float hy = sy * 0.5f;
          const float hz = sz * 0.5f;
          const Tempest::Vec3 pts[8] = {
            {cx - hx, cy - hy, cz - hz}, {cx + hx, cy - hy, cz - hz},
            {cx + hx, cy + hy, cz - hz}, {cx - hx, cy + hy, cz - hz},
            {cx - hx, cy - hy, cz + hz}, {cx + hx, cy - hy, cz + hz},
            {cx + hx, cy + hy, cz + hz}, {cx - hx, cy + hy, cz + hz}
            };
          out << "piece " << vol << ' ' << cx << ' ' << cy << ' ' << cz << " 12\n";
          for(int f = 0; f < 12; ++f) {
            out << "tri WOOD.TGA\n";
            for(int c = 0; c < 3; ++c) {
              const auto& p = pts[kFaces[f][c]];
              out << p.x << ' ' << p.y << ' ' << p.z << " 0 1 0 0 0\n";
              }
            }
          }
        }
      }
    out.close();
    require(bool(out), "failed to write synthetic v1 fracture cache");
    }

  explicit FractureEnvGuard(const Tempest::Vec3& dimCm = {40.f, 40.f, 40.f}) {
    if(const char* v = std::getenv("JIVAT_FRACTURE")) {
      oldEnv = v;
      hadOld = true;
      }
    const auto cratePath = dir.path / "NW_HARBOUR_CRATE_01.fracture";
    writeSubBoxFracture(cratePath, dimCm);
    std::filesystem::copy_file(cratePath, dir.path / "NW_HARBOUR_BARREL_01.fracture");
    std::filesystem::copy_file(cratePath, dir.path / "NW_NATURE_FENCE_01.fracture");
    std::filesystem::copy_file(cratePath, dir.path / "CONTRACT_STONE_POT.fracture");
    const std::string dirStr = dir.path.string();
#if defined(_WIN32)
    _putenv_s("JIVAT_FRACTURE", dirStr.c_str());
#else
    setenv("JIVAT_FRACTURE", dirStr.c_str(), 1);
#endif
    FractureRule potRule;
    potRule.visualPattern = "CONTRACT_STONE_POT*";
    potRule.className     = "pot";
    potRule.health        = 100.f;
    potRule.threshold     = 5.f;
    potRule.impactDamage  = 250.f;
    potRule.arrowDamage   = 8.333334f;
    potRule.meleeWeapon   = 0.5f;
    potRule.meleeStrength = 0.5f;
    potRule.fist          = 0.35f;
    potRule.oneHand       = 1.0f;
    potRule.twoHand       = 1.3f;
    FractureRule::setRuntimeRules({potRule}, true);
    }

  ~FractureEnvGuard() {
    FractureRule::clearRuntimeRules();
#if defined(_WIN32)
    _putenv_s("JIVAT_FRACTURE", hadOld ? oldEnv.c_str() : "");
#else
    if(hadOld)
      setenv("JIVAT_FRACTURE", oldEnv.c_str(), 1);
    else
      unsetenv("JIVAT_FRACTURE");
#endif
    }

  FractureEnvGuard(const FractureEnvGuard&)            = delete;
  FractureEnvGuard& operator=(const FractureEnvGuard&) = delete;
  };

Tempest::Matrix4x4 makeTransform(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

asset::StaticMesh makeBoxStaticMesh(const Tempest::Vec3& dimCm, asset::MaterialGroup mat) {
  asset::StaticMesh mesh;
  const float hx = dimCm.x * 0.5f;
  const float hy = dimCm.y * 0.5f;
  const float hz = dimCm.z * 0.5f;
  mesh.positions = {
    {-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, hy, -hz}, {-hx, hy, -hz},
    {-hx, -hy,  hz}, {hx, -hy,  hz}, {hx, hy,  hz}, {-hx, hy,  hz}
    };
  mesh.bbox = {{-hx, -hy, -hz}, {hx, hy, hz}};
  mesh.sub_meshes.resize(1);
  auto& part = mesh.sub_meshes[0];
  part.mat.group = mat;
  for(size_t i = 0; i < mesh.positions.size(); ++i)
    part.wedges.push_back({{0.f, 1.f, 0.f}, {0.f, 0.f}, uint16_t(i)});
  part.triangles = {
    {{0, 1, 2}}, {{0, 2, 3}}, {{4, 6, 5}}, {{4, 7, 6}},
    {{0, 7, 4}}, {{0, 3, 7}}, {{1, 6, 2}}, {{1, 5, 6}},
    {{0, 5, 1}}, {{0, 4, 5}}, {{3, 6, 7}}, {{3, 2, 6}}
    };
  return mesh;
  }

asset::WorldMesh makeFloorWorldMesh(float halfSpanCm, bool withRemoteIsland = false) {
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  mesh.vertices = {
    {-halfSpanCm, 0.f, -halfSpanCm},
    {-halfSpanCm, 0.f,  halfSpanCm},
    { halfSpanCm, 0.f,  halfSpanCm},
    { halfSpanCm, 0.f, -halfSpanCm}
    };
  mesh.polygons.vertex_indices   = {0u, 2u, 1u, 0u, 3u, 2u};
  mesh.polygons.material_indices = {0u, 0u};
  if(withRemoteIsland) {
    // Chunk (3, 0) spans [19200, 25600) x [0, 6400)
    const uint32_t v0 = uint32_t(mesh.vertices.size());
    mesh.vertices.push_back({19300.f, 0.f,  100.f});
    mesh.vertices.push_back({19300.f, 0.f, 1100.f});
    mesh.vertices.push_back({20300.f, 0.f, 1100.f});
    mesh.vertices.push_back({20300.f, 0.f,  100.f});
    mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(),
                                        {v0, v0 + 2u, v0 + 1u, v0, v0 + 3u, v0 + 2u});
    mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), {0u, 0u});
    }
  return mesh;
  }

Bounds makeBoxBounds(const Tempest::Vec3& halfCm) {
  Bounds b;
  b.assign(std::pair{Tempest::Vec3(-halfCm.x, -halfCm.y, -halfCm.z), halfCm});
  return b;
  }

std::unique_ptr<DynamicWorld> createStreamedWorld(const std::filesystem::path& pageDir,
                                                  const asset::WorldMesh& mesh) {
  CookedSet set{};
  set.index = pageDir / "chunks.wci";
  require(CollisionPages::cook(set, mesh, {}), "CollisionPages::cook failed");
  auto pages = std::make_shared<CollisionPages>(CollisionPages::open(set));
  return TerrainQueries::createMoving(pages, {128u, 1024u * 1024u});
  }

void publishWindow(DynamicWorld& w, ChunkId lo, ChunkId hi) {
  auto& win = w.terrainWindow();
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while(win.update({lo, hi, lo, hi}) == TerrainWindow::State::Loading) {
    require(std::chrono::steady_clock::now() < deadline, "TerrainWindow::update timed out");
    std::this_thread::yield();
    }
  require(win.error().empty(), "TerrainWindow::update failed");
  }

void assertWorldElementalParity(DynamicWorld& optW, DynamicWorld& baseW,
                                const std::vector<uint32_t>& zenIds,
                                const char* label) {
  using C = DynamicWorldElementalContract;
  C::verifyInvariants(optW, label);

  const auto os = optW.elementalStats();
  const auto bs = baseW.elementalStats();
  require(os.iceSlabs == bs.iceSlabs &&
          os.burningProps == bs.burningProps &&
          os.frozenProps == bs.frozenProps &&
          os.burnedBreaks == bs.burnedBreaks &&
          os.frostBreaks == bs.frostBreaks,
          label);

  for(const uint32_t id : zenIds) {
    const auto* o = C::findByZenId(optW, id);
    const auto* b = C::findByZenId(baseW, id);
    require(o != nullptr && b != nullptr, label);
    require(nearF(C::frostBrittle(o), C::frostBrittle(b), 1e-5f), label);
    require(nearF(C::health(o), C::health(b), 1e-4f), label);
    require(C::pendingBreak(o) == C::pendingBreak(b), label);
    require(C::burnBreak(o) == C::burnBreak(b), label);
    require(C::isBroken(o) == C::isBroken(b), label);
    require(C::isTracked(o) == C::isTracked(b), label);
    }
  }

void testDynamicWorldElementalParity() {
  using C = DynamicWorldElementalContract;

  Resources resources;
  FractureEnvGuard fractureEnv({40.f, 40.f, 40.f});
  TempDirGuard dirOpt("gothic-elem-pages-opt");
  TempDirGuard dirBase("gothic-elem-pages-base");

  ProtoMesh crateProto (PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD),  PackedMesh::PK_Visual), "NW_HARBOUR_CRATE_01.MRM");
  ProtoMesh barrelProto(PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD),  PackedMesh::PK_Visual), "NW_HARBOUR_BARREL_01.MRM");
  ProtoMesh fenceProto (PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD),  PackedMesh::PK_Visual), "NW_NATURE_FENCE_01.MRM");
  ProtoMesh potProto   (PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::STONE), PackedMesh::PK_Visual), "CONTRACT_STONE_POT.MRM");
  ProtoMesh platProto  (PackedMesh(makeBoxStaticMesh({400.f, 20.f, 400.f}, asset::MaterialGroup::STONE), PackedMesh::PK_Visual), "CONTRACT_PLAT.MRM");

  const auto floorMesh = makeFloorWorldMesh(5000.f, true);
  const auto itemBounds = makeBoxBounds({15.f, 15.f, 15.f});

  // -------------------------------------------------------------------------
  // A) Streamed DynamicWorld 1-to-1 parity vs baselineTickElemental
  // -------------------------------------------------------------------------
  {
    auto optW  = createStreamedWorld(dirOpt.path, floorMesh);
    auto baseW = createStreamedWorld(dirBase.path, floorMesh);
    publishWindow(*optW,  ChunkId{-1, -1}, ChunkId{0, 0});
    publishWindow(*baseW, ChunkId{-1, -1}, ChunkId{0, 0});
    require(C::streamInstalled(*optW) && C::streamInstalled(*baseW), "streamed worlds must be installed");

    struct SceneItems final {
      DynamicWorld::Item crateBurn, barrelFrost, stonePot, crateImpulse, crateTransform, fenceAttach, crateRider, crateFar;
      DynamicWorld::Item platform, looseItem;
      };
    auto populate = [&](DynamicWorld& w) -> SceneItems {
      SceneItems s;
      s.crateBurn      = w.addMovableVob(crateProto,  "NW_HARBOUR_CRATE_01.MRM",  makeTransform(  250.f, 20.f,  250.f), 0.04f, true,  "crate", true, 1001u);
      s.barrelFrost    = w.addMovableVob(barrelProto, "NW_HARBOUR_BARREL_01.MRM", makeTransform(  600.f, 20.f,  200.f), 0.04f, true,  "barrel",true, 1002u);
      s.stonePot       = w.addMovableVob(potProto,    "CONTRACT_STONE_POT.MRM",   makeTransform(  650.f, 20.f,  200.f), 0.04f, true,  "pot",   true, 1003u);
      s.crateImpulse   = w.addMovableVob(crateProto,  "NW_HARBOUR_CRATE_01.MRM",  makeTransform(  100.f, 20.f, 1050.f), 0.04f, true,  "crate", true, 1004u);
      s.crateTransform = w.addMovableVob(crateProto,  "NW_HARBOUR_CRATE_01.MRM",  makeTransform( 1400.f, 20.f,  200.f), 0.04f, true,  "crate", true, 1005u);
      s.fenceAttach    = w.addMovableVob(fenceProto,  "NW_NATURE_FENCE_01.MRM",   makeTransform( 1800.f, 20.f,  200.f), 0.04f, true,  "fence", true, 1006u);
      s.platform       = w.addMovableObj(platProto.attach.at(0).shape.get(),      makeTransform( 2400.f, 10.f,  200.f), "platform");
      s.platform.bindPlatform("TEST/plat/0", makeTransform(2400.f, 10.f, 200.f));
      s.crateRider     = w.addMovableVob(crateProto,  "NW_HARBOUR_CRATE_01.MRM",  makeTransform( 2400.f, 40.f,  200.f), 0.04f, true,  "crate", true, 1007u);
      s.crateFar       = w.addMovableVob(crateProto,  "NW_HARBOUR_CRATE_01.MRM",  makeTransform(-3200.f, 20.f,-3200.f), 0.04f, true,  "crate", true, 1008u);
      s.looseItem      = w.addDynamicObj(makeTransform(200.f, 20.f, 200.f), itemBounds, asset::MaterialGroup::WOOD);
      s.looseItem.bindEntity("TEST/loose/0");
      return s;
      };

    auto oItems = populate(*optW);
    auto bItems = populate(*baseW);
    const std::vector<uint32_t> allIds = {1001u, 1002u, 1003u, 1004u, 1005u, 1006u, 1007u, 1008u};

    for(int t = 0; t < 30; ++t) {
      optW->tick(17);
      baseW->tick(17);
      }
    require(C::ridersCount(*optW) == 1u && C::looseCount(*optW) == 1u,
            "rider crate and loose item must register in riders and loose");
    C::verifyInvariants(*optW, "streamed_after_settle");

    ElementalField field;
    const Tempest::Vec3 obs{400.f, 0.f, 200.f};
    auto stepBoth = [&](float dtSec, const Tempest::Vec3& oPos, bool hasObs, uint64_t physDt = 17u) {
      optW->tickElemental(field, dtSec, oPos, hasObs);
      C::baselineTickElemental(*baseW, field, dtSec, oPos, hasObs);
      if(physDt > 0u) {
        optW->tick(physDt);
        baseW->tick(physDt);
        }
      };

    // 1. Fire burn -> burnBreak + burnedBreaks, frost buildup on barrel + non-flammable stone pot.
    field.addFire({250.f, 0.f, 250.f}, 120.f, 1.0f, 1.0f);
    field.addFrost({625.f, 0.f, 200.f}, 140.f, 0.95f);
    stepBoth(0.05f, obs, true, 17u);
    require(optW->elementalStats().burningProps == 1u && optW->elementalStats().frozenProps == 2u,
            "fire + frost counts must match expected burning & frozen props");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_fire_frost_initial");

    // Non-flammable stone pot inside fire ignores fire burn while staying frosted.
    field.addFire({650.f, 0.f, 200.f}, 60.f, 0.9f, 1.0f);
    stepBoth(0.05f, obs, true, 17u);
    require(nearF(C::health(C::findByZenId(*optW, 1003u)), 100.f, 1e-4f),
            "non-flammable stone pot must take 0 fire burn damage");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_stone_pot_nonflammable");

    // Burn crate 1001 to collapse.
    field.clear();
    field.addFire({250.f, 0.f, 250.f}, 120.f, 1.0f, 1.0f);
    field.addFrost({625.f, 0.f, 200.f}, 140.f, 0.95f);
    for(int step = 0; step < 150; ++step) {
      stepBoth(0.05f, obs, true, 17u);
      if((step % 15) == 0 || optW->elementalStats().burnedBreaks > 0u)
        assertWorldElementalParity(*optW, *baseW, allIds, "streamed_burn_to_break");
      if(oItems.crateBurn.isBroken())
        break;
      }
    require(oItems.crateBurn.isBroken() && bItems.crateBurn.isBroken(),
            "flammable crate must burn to spontaneous collapse");
    require(optW->elementalStats().burnedBreaks == 1u && baseW->elementalStats().burnedBreaks == 1u,
            "burnedBreaks must increment to 1");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_after_burn_break");

    // 2. Moving props entering/leaving frost field:
    // 2a) Impulse across cell boundary (z=1050 -> z=1350..1450)
    field.clear();
    field.addFrost({100.f, 0.f, 1400.f}, 180.f, 0.95f);
    stepBoth(0.016f, {100.f, 0.f, 1100.f}, true, 0u);
    require(nearF(C::frostBrittle(C::findByZenId(*optW, 1004u)), 0.f, 1e-5f),
            "crate outside frost patch starts with 0 frostBrittle");
    const float impMag = 4.5f * oItems.crateImpulse.mass(); // below threshold (5*mass), no impact fracture
    require(oItems.crateImpulse.addImpulse({0.f, 0.f, impMag}) &&
            bItems.crateImpulse.addImpulse({0.f, 0.f, impMag}),
            "impulse must wake and push crate");
    for(int f = 0; f < 90; ++f) {
      stepBoth(0.016f, {100.f, 0.f, 1100.f}, true, 17u);
      assertWorldElementalParity(*optW, *baseW, allIds, "streamed_impulse_move_in");
      if(oItems.crateImpulse.isSleeping() && bItems.crateImpulse.isSleeping())
        break;
      }
    require(C::frostBrittle(C::findByZenId(*optW, 1004u)) >= 0.35f,
            "moving prop crossing cell boundary into frost field must acquire frostBrittle");

    // Push back out of field -> frostBrittle resets to 0
    require(oItems.crateImpulse.addImpulse({0.f, 0.f, -impMag}) &&
            bItems.crateImpulse.addImpulse({0.f, 0.f, -impMag}),
            "reverse impulse must push crate out of frost field");
    for(int f = 0; f < 90; ++f) {
      stepBoth(0.016f, {100.f, 0.f, 1100.f}, true, 17u);
      assertWorldElementalParity(*optW, *baseW, allIds, "streamed_impulse_move_out");
      if(C::frostBrittle(C::findByZenId(*optW, 1004u)) == 0.f &&
         oItems.crateImpulse.isSleeping() && bItems.crateImpulse.isSleeping())
        break;
      }
    require(C::frostBrittle(C::findByZenId(*optW, 1004u)) == 0.f,
            "moving prop leaving frost field must reset frostBrittle to 0");

    // 2b) setMovableVobTransform in & out of frost field
    field.clear();
    field.addFrost({625.f, 0.f, 200.f}, 220.f, 0.95f);
    require(optW->setMovableVobTransform(1005u, makeTransform(625.f, 20.f, 200.f)) &&
            baseW->setMovableVobTransform(1005u, makeTransform(625.f, 20.f, 200.f)),
            "setMovableVobTransform into field");
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1005u)) >= 0.35f,
            "setMovableVobTransform into frost field must acquire frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_transform_in");

    require(optW->setMovableVobTransform(1005u, makeTransform(1400.f, 20.f, 200.f)) &&
            baseW->setMovableVobTransform(1005u, makeTransform(1400.f, 20.f, 200.f)),
            "setMovableVobTransform out of field");
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1005u)) == 0.f,
            "setMovableVobTransform out of field must reset frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_transform_out");

    // 2c) setAttachmentMatrix on static fence (mass == 0) in & out of frost field
    oItems.fenceAttach.setAttachmentMatrix(makeTransform(625.f, 20.f, 200.f));
    bItems.fenceAttach.setAttachmentMatrix(makeTransform(625.f, 20.f, 200.f));
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1006u)) >= 0.35f,
            "setAttachmentMatrix into frost field must acquire frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_attachment_in");

    oItems.fenceAttach.setAttachmentMatrix(makeTransform(1800.f, 20.f, 200.f));
    bItems.fenceAttach.setAttachmentMatrix(makeTransform(1800.f, 20.f, 200.f));
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1006u)) == 0.f,
            "setAttachmentMatrix out of frost field must reset frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_attachment_out");

    // 2d) Platform-carried prop (riders + movePlatform) in & out of frost field
    oItems.platform.setObjMatrix(makeTransform(625.f, 10.f, 320.f));
    bItems.platform.setObjMatrix(makeTransform(625.f, 10.f, 320.f));
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1007u)) >= 0.35f,
            "platform-carried rider moved into frost field must acquire frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_rider_in");

    oItems.platform.setObjMatrix(makeTransform(2400.f, 10.f, 200.f));
    bItems.platform.setObjMatrix(makeTransform(2400.f, 10.f, 200.f));
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1007u)) == 0.f,
            "platform-carried rider moved out of frost field must reset frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_rider_out");

    // 3. All 4 frostBrittle reset paths:
    // 3a) Observer moves beyond kObserverRadiusCm (4800 cm), then hasObserver=false restores
    stepBoth(0.016f, {6000.f, 0.f, 200.f}, true, 0u);
    require(optW->elementalStats().frozenProps == 0u &&
            C::frostBrittle(C::findByZenId(*optW, 1002u)) == 0.f &&
            C::frostBrittle(C::findByZenId(*optW, 1003u)) == 0.f,
            "observer > 4800 cm must reset frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_observer_far");

    stepBoth(0.016f, {6000.f, 0.f, 200.f}, false, 0u);
    require(optW->elementalStats().frozenProps == 2u &&
            C::frostBrittle(C::findByZenId(*optW, 1002u)) >= 0.35f,
            "hasObserver=false must ignore observer distance");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_no_observer");

    // 3b) Field shrinks / relocates away from props
    field.clear();
    field.addFrost({-2500.f, 0.f, -2500.f}, 120.f, 0.95f);
    stepBoth(0.016f, {-2500.f, 0.f, -2500.f}, true, 0u);
    require(optW->elementalStats().frozenProps == 0u &&
            C::frostBrittle(C::findByZenId(*optW, 1002u)) == 0.f &&
            C::frostBrittle(C::findByZenId(*optW, 1003u)) == 0.f,
            "relocated/shrunk field must reset previous frosted props to 0");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_field_shrink");

    // 3c) Field empties (fieldEmpty)
    field.clear();
    field.addFrost({625.f, 0.f, 200.f}, 180.f, 0.95f);
    stepBoth(0.016f, obs, true, 0u);
    require(optW->elementalStats().frozenProps == 2u, "re-frosted barrel & pot");
    field.clear();
    stepBoth(0.016f, obs, true, 0u);
    require(optW->elementalStats().frozenProps == 0u &&
            C::activePropsCount(*optW) == 0u &&
            C::frostBrittle(C::findByZenId(*optW, 1002u)) == 0.f,
            "empty field must reset activeProps and frostBrittle");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_field_empty");

    // 3d) clearElemental() resets even already-broken frosted prop
    field.addFrost({625.f, 0.f, 200.f}, 180.f, 0.95f);
    stepBoth(0.016f, obs, true, 0u);
    require(C::frostBrittle(C::findByZenId(*optW, 1002u)) >= 0.35f, "barrel frosted before shatter");
    const float breakImp = 50.f * oItems.barrelFrost.mass();
    require(oItems.barrelFrost.addImpulse({0.f, 0.f, -breakImp}) &&
            bItems.barrelFrost.addImpulse({0.f, 0.f, -breakImp}),
            "shatter impulse on frosted barrel");
    optW->tick(17);
    baseW->tick(17);
    require(oItems.barrelFrost.isBroken() && bItems.barrelFrost.isBroken(), "frosted barrel must break");
    require(optW->elementalStats().frostBreaks == 1u && baseW->elementalStats().frostBreaks == 1u,
            "frostBreaks must increment for frosted break");
    require(!oItems.stonePot.isBroken() && !bItems.stonePot.isBroken(),
            "stonePot must stay unbroken for suspend/resume check");
    require(C::frostBrittle(C::findByZenId(*optW, 1002u)) >= 0.35f,
            "broken prop retains frostBrittle until clearElemental");
    optW->clearElemental();
    baseW->clearElemental();
    require(C::frostBrittle(C::findByZenId(*optW, 1002u)) == 0.f &&
            C::frostBrittle(C::findByZenId(*optW, 1003u)) == 0.f &&
            C::activePropsCount(*optW) == 0u,
            "clearElemental() must reset frostBrittle even on already-broken props");
    assertWorldElementalParity(*optW, *baseW, allIds, "streamed_clear_elemental");

    // 4. Suspended vs resident prop (Entry::suspend removes from activeProps without zeroing frostBrittle,
    //    and Entry::resume re-activates into activeProps).
    auto* potBody = C::findByZenId(*optW, 1003u);
    field.clear();
    field.addFrost({650.f, 0.f, 200.f}, 120.f, 0.95f);
    optW->tickElemental(field, 0.016f, obs, true);
    require(C::inActiveProps(*optW, potBody) && C::frostBrittle(potBody) >= 0.35f,
            "resident frosted pot must be in activeProps");

    publishWindow(*optW, ChunkId{3, 0}, ChunkId{3, 0});
    require(!C::isResident(potBody) && C::frostBrittle(potBody) >= 0.35f,
            "suspend must preserve frostBrittle while dropping residency");
    optW->tickElemental(field, 0.016f, obs, true);
    require(!C::inActiveProps(*optW, potBody) && C::frostBrittle(potBody) >= 0.35f,
            "tickElemental must drop suspended prop from activeProps without zeroing frostBrittle");

    publishWindow(*optW, ChunkId{-1, -1}, ChunkId{0, 0});
    require(C::isResident(potBody) && C::inActiveProps(*optW, potBody),
            "Entry::resume must re-activate frosted prop into activeProps");
    optW->tickElemental(field, 0.016f, obs, true);
    require(optW->elementalStats().frozenProps >= 1u && C::frostBrittle(potBody) >= 0.35f,
            "resumed frosted prop remains active when field still covers it");

    // Suspend again, clear field while away, then resume and verify reset on next tickElemental.
    publishWindow(*optW, ChunkId{3, 0}, ChunkId{3, 0});
    optW->tickElemental(field, 0.016f, obs, true);
    require(!C::inActiveProps(*optW, potBody), "suspended pot dropped from activeProps");
    field.clear();
    publishWindow(*optW, ChunkId{-1, -1}, ChunkId{0, 0});
    require(C::inActiveProps(*optW, potBody),
            "Entry::resume re-inserts frosted pot into activeProps even when field cleared while away");
    optW->tickElemental(field, 0.016f, obs, true);
    require(!C::inActiveProps(*optW, potBody) && C::frostBrittle(potBody) == 0.f,
            "tickElemental after resume with empty field resets frostBrittle to 0");
    C::verifyInvariants(*optW, "streamed_suspend_resume_final");
  }

  // -------------------------------------------------------------------------
  // B) Unstreamed (stream == nullptr) parity vs baselineTickElemental
  // -------------------------------------------------------------------------
  {
    DynamicWorld optUn(nullptr, floorMesh);
    DynamicWorld baseUn(nullptr, floorMesh);

    auto oCrate = optUn.addMovableVob(crateProto,  "NW_HARBOUR_CRATE_01.MRM",  makeTransform(250.f, 20.f, 250.f), 0.04f, true, "crate",  true, 2001u);
    auto bCrate = baseUn.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",  makeTransform(250.f, 20.f, 250.f), 0.04f, true, "crate",  true, 2001u);
    auto oBar   = optUn.addMovableVob(barrelProto, "NW_HARBOUR_BARREL_01.MRM", makeTransform(600.f, 20.f, 200.f), 0.04f, true, "barrel", true, 2002u);
    auto bBar   = baseUn.addMovableVob(barrelProto,"NW_HARBOUR_BARREL_01.MRM", makeTransform(600.f, 20.f, 200.f), 0.04f, true, "barrel", true, 2002u);
    const std::vector<uint32_t> unIds = {2001u, 2002u};

    ElementalField field;
    field.addFire({250.f, 0.f, 250.f}, 120.f, 1.0f, 1.0f);
    field.addFrost({600.f, 0.f, 200.f}, 120.f, 0.9f);
    for(int s = 0; s < 150 && !oCrate.isBroken(); ++s) {
      optUn.tickElemental(field, 0.05f, {300.f, 0.f, 200.f}, true);
      C::baselineTickElemental(baseUn, field, 0.05f, {300.f, 0.f, 200.f}, true);
      optUn.tick(17);
      baseUn.tick(17);
      }
    require(oCrate.isBroken() && bCrate.isBroken(), "unstreamed crate burns to break");
    require(C::frostBrittle(C::findByZenId(optUn, 2002u)) >= 0.35f, "unstreamed barrel frosted");
    assertWorldElementalParity(optUn, baseUn, unIds, "unstreamed_burn_frost");

    field.clear();
    optUn.tickElemental(field, 0.016f, {300.f, 0.f, 200.f}, true);
    C::baselineTickElemental(baseUn, field, 0.016f, {300.f, 0.f, 200.f}, true);
    require(C::frostBrittle(C::findByZenId(optUn, 2002u)) == 0.f && C::activePropsCount(optUn) == 0u,
            "unstreamed empty field resets activeProps");
    assertWorldElementalParity(optUn, baseUn, unIds, "unstreamed_empty_reset");
    (void)oBar;
    (void)bBar;
  }

  // -------------------------------------------------------------------------
  // C) Bootstrap (!stream->installed) parity vs baselineTickElemental
  // -------------------------------------------------------------------------
  {
    TempDirGuard bootDirOpt("gothic-elem-boot-opt");
    TempDirGuard bootDirBase("gothic-elem-boot-base");
    auto optBoot  = createStreamedWorld(bootDirOpt.path, floorMesh);
    auto baseBoot = createStreamedWorld(bootDirBase.path, floorMesh);
    require(!C::streamInstalled(*optBoot) && !C::streamInstalled(*baseBoot),
            "bootstrap world starts with !stream->installed");

    auto oCrate = optBoot->addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(200.f, 20.f, 200.f), 0.04f, true, "crate", true, 3001u);
    auto bCrate = baseBoot->addMovableVob(crateProto,"NW_HARBOUR_CRATE_01.MRM", makeTransform(200.f, 20.f, 200.f), 0.04f, true, "crate", true, 3001u);
    auto* oBody = C::findByZenId(*optBoot, 3001u);
    auto* bBody = C::findByZenId(*baseBoot, 3001u);
    require(oBody != nullptr && bBody != nullptr, "bootstrap body lookup");

    // Pre-publish suspended state: safe 0-inspected no-op
    ElementalField field;
    field.addFrost({200.f, 0.f, 200.f}, 120.f, 0.9f);
    optBoot->tickElemental(field, 0.016f, {200.f, 0.f, 200.f}, true);
    C::baselineTickElemental(*baseBoot, field, 0.016f, {200.f, 0.f, 200.f}, true);
    require(C::lastInspectedProps(*optBoot) == 0u, "suspended pre-publish crate not inspected");
    assertWorldElementalParity(*optBoot, *baseBoot, {3001u}, "bootstrap_suspended");

    // Simulate startup census resident body while !stream->installed -> falls back to bodies scan
    C::resumeEntry(*oBody);
    C::resumeEntry(*bBody);
    require(C::isResident(oBody) && !C::streamInstalled(*optBoot),
            "resumed bootstrap body is resident while !installed");
    optBoot->tickElemental(field, 0.016f, {200.f, 0.f, 200.f}, true);
    C::baselineTickElemental(*baseBoot, field, 0.016f, {200.f, 0.f, 200.f}, true);
    require(C::frostBrittle(oBody) >= 0.35f && C::inActiveProps(*optBoot, oBody),
            "bootstrap resident body acquires frostBrittle via bodies fallback");
    assertWorldElementalParity(*optBoot, *baseBoot, {3001u}, "bootstrap_resident_frost");

    field.clear();
    optBoot->tickElemental(field, 0.016f, {200.f, 0.f, 200.f}, true);
    C::baselineTickElemental(*baseBoot, field, 0.016f, {200.f, 0.f, 200.f}, true);
    require(C::frostBrittle(oBody) == 0.f && C::activePropsCount(*optBoot) == 0u,
            "bootstrap empty field resets frostBrittle via activeProps");
    assertWorldElementalParity(*optBoot, *baseBoot, {3001u}, "bootstrap_empty_reset");
    (void)oCrate;
    (void)bCrate;
  }
  }

// ============================================================================
// 7. 4096-Prop Inspection Count & 0-Alloc Steady-State Assertions
// ============================================================================

void testInspectionCountAndZeroAllocInvariants() {
  using C = DynamicWorldElementalContract;

  Resources resources;
  FractureEnvGuard fractureEnv({40.f, 40.f, 40.f});
  TempDirGuard pageDir("gothic-elem-4096");

  ProtoMesh crateProto(PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD), PackedMesh::PK_Visual), "NW_HARBOUR_CRATE_01.MRM");
  ProtoMesh platProto (PackedMesh(makeBoxStaticMesh({400.f, 20.f, 400.f}, asset::MaterialGroup::STONE), PackedMesh::PK_Visual), "CONTRACT_PLAT.MRM");

  const auto floorMesh = makeFloorWorldMesh(5000.f, false);
  auto world = createStreamedWorld(pageDir.path, floorMesh);

  std::vector<DynamicWorld::Item> props;
  props.reserve(4106u);

  // Place 4096 resident movable props outside [-800, 800]^2 and inside [-3800, 3800]^2.
  uint32_t bgPlaced = 0u;
  for(int gx = -35; gx <= 35 && bgPlaced < 4096u; ++gx) {
    for(int gz = -35; gz <= 35 && bgPlaced < 4096u; ++gz) {
      const float x = float(gx) * 105.f;
      const float z = float(gz) * 105.f;
      if(std::fabs(x) < 820.f && std::fabs(z) < 820.f)
        continue;
      auto item = world->addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                       makeTransform(x, 20.f, z), 0.04f, false, "crate", false, uint32_t(-1));
      require(!item.isEmpty(), "4096 background crate creation");
      props.push_back(std::move(item));
      ++bgPlaced;
      }
    }
  require(bgPlaced == 4096u, "exactly 4096 background props placed");

  // Place L = 8 local props inside [-100, 500] x [-100, 400].
  for(int i = 0; i < 4; ++i) {
    props.push_back(world->addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                         makeTransform(150.f + float(i % 2) * 45.f, 20.f, 150.f + float(i / 2) * 45.f),
                                         0.04f, true, "crate", true, uint32_t(5000 + i)));
    }
  for(int i = 0; i < 4; ++i) {
    props.push_back(world->addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                         makeTransform(350.f + float(i % 2) * 45.f, 20.f, 150.f + float(i / 2) * 45.f),
                                         0.04f, true, "crate", true, uint32_t(5010 + i)));
    }

  // Platform + rider + loose item for riders/loose/track steady-state 0-alloc verification.
  auto plat = world->addMovableObj(platProto.attach.at(0).shape.get(), makeTransform(-500.f, 10.f, -500.f), "plat");
  plat.bindPlatform("ALLOC/plat/0", makeTransform(-500.f, 10.f, -500.f));
  auto riderItem = world->addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                        makeTransform(-500.f, 40.f, -500.f), 0.04f, true, "crate", true, 5020u);
  auto looseItem = world->addDynamicObj(makeTransform(-500.f, 20.f, -600.f), makeBoxBounds({15.f, 15.f, 15.f}), asset::MaterialGroup::WOOD);
  looseItem.bindEntity("ALLOC/loose/0");

  publishWindow(*world, ChunkId{-1, -1}, ChunkId{0, 0});
  for(int t = 0; t < 30; ++t)
    world->tick(17);

  require(C::bodiesCount(*world) == 4105u, "bodiesCount == 4096 + 8 + 1");
  require(C::ridersCount(*world) == 1u && C::looseCount(*world) == 1u, "rider and loose registered");
  C::reserveSlotCapacities(*world, 64u);

  ElementalField field;
  field.addFrost({150.f, 0.f, 150.f}, 130.f, 0.95f);
  field.addFire ({350.f, 0.f, 150.f}, 130.f, 0.95f, 1.0f);

  // Warmup ticks so activeProps, noSlab, frozen, desired reach steady capacity.
  const Tempest::Vec3 obs{250.f, 0.f, 150.f};
  world->tickElemental(field, 0.016f, obs, true);
  world->tickElemental(field, 0.016f, obs, true);
  C::reserveSlotCapacities(*world, 64u);

  const uint32_t inspected = C::lastInspectedProps(*world);
  const size_t   activeCnt = C::activePropsCount(*world);
  require(activeCnt >= 6u && activeCnt <= 8u, "local patch activates the 8 local props");
  require(inspected <= 16u, "spatial query must inspect only local + active props (<= 16, not 4096)");
  require(world->elementalStats().frozenProps >= 3u && world->elementalStats().burningProps >= 3u,
          "local frost & fire props active");

  // Steady-state active tickElemental: 0 heap allocations.
  {
    uint64_t cnt = 0u, bytes = 0u;
    {
      ScopedAllocCounter c(cnt, bytes);
      for(int t = 0; t < 16; ++t)
        world->tickElemental(field, 0.0f, obs, true);
    }
    if(kCanCountAllocs)
      require(cnt == 0u && bytes == 0u, "steady-state active tickElemental must perform 0 allocs");
    require(C::lastInspectedProps(*world) <= 16u, "steady-state inspected props stays <= 16");
  }

  // Empty-field reset & idle ticks: 0 heap allocations.
  field.clear();
  {
    uint64_t cnt = 0u, bytes = 0u;
    {
      ScopedAllocCounter c(cnt, bytes);
      world->tickElemental(field, 0.016f, obs, true); // resets activeProps
      world->tickElemental(field, 0.016f, obs, true); // idle fast-path
      world->tickElemental(field, 0.016f, obs, true);
    }
    if(kCanCountAllocs)
      require(cnt == 0u && bytes == 0u, "empty-field reset & idle tickElemental must perform 0 allocs");
    require(C::activePropsCount(*world) == 0u && C::lastInspectedProps(*world) == 0u,
            "idle tickElemental inspects 0 props with empty activeProps");
  }

  // Warm steady-state track/untrack, riders (updateSupport / same-cell movePlatform), and loose: 0 allocs.
  {
    auto* riderBody = C::findByZenId(*world, 5020u);
    auto* looseBody = C::findEntity(*world, "ALLOC/loose/0");
    auto* platBody  = C::findByZenId(*world, 5000u); // local crate for track/untrack
    auto* testPlat  = C::findEntity(*world, "ALLOC/plat/0"); // unused entity lookup check
    (void)testPlat;
    require(riderBody != nullptr && looseBody != nullptr && platBody != nullptr, "alloc bodies present");

    // Warm up track/untrack, riders/loose slots, and same-cell movePlatform first.
    C::track(*world, *platBody);
    C::untrack(*world, *platBody);
    C::eraseLoose(*world, *looseBody);
    C::insertLoose(*world, *looseBody);
    C::eraseRider(*world, *riderBody);
    C::insertRider(*world, *riderBody);
    C::updateSupport(*world, *riderBody);
    plat.setObjMatrix(makeTransform(-499.f, 10.f, -500.f));
    plat.setObjMatrix(makeTransform(-500.f, 10.f, -500.f));

    uint64_t cnt = 0u, bytes = 0u;
    {
      ScopedAllocCounter c(cnt, bytes);
      for(int k = 0; k < 16; ++k) {
        C::track(*world, *platBody);
        C::untrack(*world, *platBody);
        C::eraseLoose(*world, *looseBody);
        C::insertLoose(*world, *looseBody);
        C::eraseRider(*world, *riderBody);
        C::insertRider(*world, *riderBody);
        C::updateSupport(*world, *riderBody);
        }
      // Small same-cell platform move (stays inside same 400 cm Stream::cells bucket)
      plat.setObjMatrix(makeTransform(-498.f, 10.f, -500.f));
      plat.setObjMatrix(makeTransform(-500.f, 10.f, -500.f));
    }
    if(kCanCountAllocs)
      require(cnt == 0u && bytes == 0u, "steady-state track/untrack, riders, loose, and same-cell movePlatform must perform 0 allocs");
  }
  C::verifyInvariants(*world, "after_4096_zero_alloc");
  (void)riderItem;
  }

// ============================================================================
// 8. MovableVobs Intrusive Swap-Tail, Sort, Callback Safety & Teardown
// ============================================================================

void testMovableVobsSlotsAndCallbackSafety() {
  using C = DynamicWorldElementalContract;

  Resources resources;
  FractureEnvGuard fractureEnv({40.f, 40.f, 40.f});
  ProtoMesh crateProto(PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD), PackedMesh::PK_Visual), "NW_HARBOUR_CRATE_01.MRM");
  ProtoMesh fenceProto(PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD), PackedMesh::PK_Visual), "NW_NATURE_FENCE_01.MRM");
  ProtoMesh platProto (PackedMesh(makeBoxStaticMesh({800.f, 20.f, 800.f}, asset::MaterialGroup::STONE), PackedMesh::PK_Visual), "CONTRACT_PLAT_WIDE.MRM");
  const auto floorMesh  = makeFloorWorldMesh(4000.f, false);
  const auto itemBounds = makeBoxBounds({15.f, 15.f, 15.f});

  // 8A. Head / middle / tail intrusive swap-tail removals across all 5 lists
  {
    DynamicWorld w(nullptr, floorMesh);
    constexpr size_t N = 12u;
    std::vector<DynamicWorld::Item> movItems, looseItems;
    std::vector<C::Body*> movBodies, looseBodies;
    for(size_t i = 0; i < N; ++i) {
      const float x = float(i) * 100.f - 500.f;
      movItems.push_back(w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                         makeTransform(x, 20.f, 0.f), 0.04f, true, "crate", true, uint32_t(6000u + i)));
      movBodies.push_back(C::findByZenId(w, uint32_t(6000u + i)));
      C::track(w, *movBodies.back());
      C::insertRider(w, *movBodies.back());

      const std::string lk = "SLOT/loose/" + std::to_string(i);
      looseItems.push_back(w.addDynamicObj(makeTransform(x, 20.f, 200.f), itemBounds, asset::MaterialGroup::WOOD));
      looseItems.back().bindEntity(lk);
      looseBodies.push_back(C::findEntity(w, lk));
      }

    // Activate all 12 in activeProps via a frost field covering [-600, 700] x [-100, 100]
    ElementalField field;
    for(size_t i = 0; i < N; ++i)
      field.addFrost({float(i) * 100.f - 500.f, 0.f, 0.f}, 180.f, 0.95f);
    w.tickElemental(field, 0.016f, {0.f, 0.f, 0.f}, true);
    require(C::activePropsCount(w) == N, "all 12 props in activeProps");
    C::verifyInvariants(w, "slot_bijection_initial");

    // Remove head (0), middle (5), tail (last) across tracked, riders, loose, and ~BodyData (bodies + activeProps)
    const size_t order[] = {0u, 5u, N - 1u, 3u, 8u, 1u};
    for(const size_t idx : order) {
      C::untrack(w, *movBodies[idx]);
      C::verifyInvariants(w, "slot_untrack");
      C::eraseRider(w, *movBodies[idx]);
      C::verifyInvariants(w, "slot_erase_rider");
      C::eraseLoose(w, *looseBodies[idx]);
      C::verifyInvariants(w, "slot_erase_loose");
      movItems[idx]   = DynamicWorld::Item{};
      looseItems[idx] = DynamicWorld::Item{};
      C::verifyInvariants(w, "slot_destroy_body");
      }
  }

  // 8B. std::sort(tracked) in DynamicWorld::tick() preserves trackedSlot bijection
  {
    DynamicWorld w(nullptr, floorMesh);
    std::vector<DynamicWorld::Item> items;
    for(int i = 0; i < 6; ++i)
      items.push_back(w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                      makeTransform(float(i) * 120.f, 20.f, 0.f), 0.04f, true, "crate", true, uint32_t(6100 + i)));
    // Track in reverse movableOrderIndex order, then wake with tiny impulse.
    for(int i = 5; i >= 0; --i) {
      auto* b = C::findByZenId(w, uint32_t(6100 + i));
      C::track(w, *b);
      items[size_t(i)].addImpulse({0.5f * items[size_t(i)].mass(), 0.f, 0.f});
      }
    C::verifyInvariants(w, "before_sort_tracked");
    w.tick(17);
    C::verifyInvariants(w, "after_sort_tracked");
    for(int t = 0; t < 180 && C::trackedCount(w) > 0u; ++t)
      w.tick(17);
    C::verifyInvariants(w, "after_sort_tracked_settled");
  }

  // 8C. Callback-mutating iteration during DynamicWorld::tick() (tracked loop)
  {
    DynamicWorld w(nullptr, floorMesh);
    auto itemA = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(  0.f, 20.f, 0.f), 0.04f, true, "crate", true, 6200u);
    auto itemB = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(150.f, 20.f, 0.f), 0.04f, true, "crate", true, 6201u);
    auto itemC = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(300.f, 20.f, 0.f), 0.04f, true, "crate", true, 6202u);
    auto itemD = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(450.f, 20.f, 0.f), 0.04f, true, "crate", true, 6203u);
    auto itemE = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(600.f, 20.f, 0.f), 0.04f, true, "crate", true, 6204u);

    auto* bodyD = C::findByZenId(w, 6203u);
    require(bodyD != nullptr, "bodyD lookup");

    bool armed = false;
    int  eVisits = 0;
    int  cBrokenVisits = 0;

    itemB.setTransformCallback([&](const Tempest::Matrix4x4&) {
      if(!armed)
        return;
      itemA = DynamicWorld::Item{}; // destroy earlier visited element
      C::untrack(w, *bodyD);        // untrack future element
      itemB = DynamicWorld::Item{}; // destroy current element (self!) last
      });
    itemC.setFractureCallback([&](bool broken, const std::vector<Tempest::Matrix4x4>&) {
      if(!armed || !broken)
        return;
      ++cBrokenVisits;
      itemC = DynamicWorld::Item{}; // destroy current element inside breakMovableVob -> syncFragments!
      });
    itemE.setTransformCallback([&](const Tempest::Matrix4x4&) {
      if(armed)
        ++eVisits;
      });

    // Wake A, B, D, E gently; break C via strong impulse so pendingBreak=true.
    itemA.addImpulse({1.f * itemA.mass(), 0.f, 0.f});
    itemB.addImpulse({1.f * itemB.mass(), 0.f, 0.f});
    itemC.addImpulse({50.f * itemC.mass(), 0.f, 0.f});
    itemD.addImpulse({1.f * itemD.mass(), 0.f, 0.f});
    itemE.addImpulse({1.f * itemE.mass(), 0.f, 0.f});

    armed = true;
    w.tick(17);
    armed = false;

    require(cBrokenVisits == 1, "itemC fractureCallback must fire before self-destruction");
    require(eVisits == 1, "itemE must still be visited when earlier/middle elements are destroyed or untracked");
    require(itemA.isEmpty() && itemB.isEmpty() && itemC.isEmpty(), "A, B, C destroyed inside callbacks");
    require(!C::isTracked(bodyD), "D must remain untracked after callback untrack");
    C::verifyInvariants(w, "after_tick_callback_mutation");
    (void)itemD;
  }

  // 8D. Callback-mutating iteration during DynamicWorld::movePlatform() (riders loop)
  {
    DynamicWorld w(nullptr, floorMesh);
    auto plat = w.addMovableObj(platProto.attach.at(0).shape.get(), makeTransform(0.f, 10.f, 0.f), "wide_plat");
    plat.bindPlatform("CB/plat/0", makeTransform(0.f, 10.f, 0.f));

    auto r0 = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(-200.f, 40.f, 0.f), 0.04f, true, "crate", true, 6300u);
    auto r1 = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform( -70.f, 40.f, 0.f), 0.04f, true, "crate", true, 6301u);
    auto r2 = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(  70.f, 40.f, 0.f), 0.04f, true, "crate", true, 6302u);
    auto r3 = w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform( 200.f, 40.f, 0.f), 0.04f, true, "crate", true, 6303u);

    for(int t = 0; t < 40; ++t)
      w.tick(17);
    require(C::ridersCount(w) == 4u, "all 4 crates must attach as riders on wide platform");

    bool armed = false;
    int r0Visits = 0, r3Visits = 0;
    r0.setTransformCallback([&](const Tempest::Matrix4x4&) {
      if(armed)
        ++r0Visits;
      });
    r1.setTransformCallback([&](const Tempest::Matrix4x4&) {
      if(!armed)
        return;
      r2 = DynamicWorld::Item{}; // destroy future rider mid movePlatform
      r1 = DynamicWorld::Item{}; // destroy self mid movePlatform last
      });
    r3.setTransformCallback([&](const Tempest::Matrix4x4&) {
      if(armed)
        ++r3Visits;
      });

    armed = true;
    plat.setObjMatrix(makeTransform(25.f, 10.f, 0.f));
    armed = false;

    require(r0Visits == 1 && r3Visits == 1, "surviving riders R0 and R3 must still move with platform");
    require(r1.isEmpty() && r2.isEmpty() && C::ridersCount(w) == 2u, "R1 and R2 removed cleanly during movePlatform");
    C::verifyInvariants(w, "after_movePlatform_callback_mutation");
  }

  // 8E. Item handles outliving DynamicWorld (~DynamicWorld() before ~Item())
  {
    DynamicWorld::Item crateOutlive, fenceOutlive, platOutlive, looseOutlive;
    {
      auto w = std::make_unique<DynamicWorld>(nullptr, floorMesh);
      crateOutlive = w->addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM", makeTransform(0.f, 20.f, 0.f), 0.04f, true, "crate", true, 6400u);
      fenceOutlive = w->addMovableVob(fenceProto, "NW_NATURE_FENCE_01.MRM",  makeTransform(100.f, 20.f, 0.f), 0.04f, true, "fence", true, 6401u);
      platOutlive  = w->addMovableObj(platProto.attach.at(0).shape.get(),   makeTransform(500.f, 10.f, 0.f), "outlive_plat");
      platOutlive.bindPlatform("OUTLIVE/plat", makeTransform(500.f, 10.f, 0.f));
      looseOutlive = w->addDynamicObj(makeTransform(500.f, 35.f, 0.f), itemBounds, asset::MaterialGroup::WOOD);
      looseOutlive.bindEntity("OUTLIVE/loose");

      auto* bCrate = C::findByZenId(*w, 6400u);
      C::track(*w, *bCrate);
      C::insertRider(*w, *bCrate);
      ElementalField field;
      field.addFrost({0.f, 0.f, 0.f}, 180.f, 0.95f);
      w->tickElemental(field, 0.016f, {0.f, 0.f, 0.f}, true);
      require(C::inActiveProps(*w, bCrate), "outliving crate active in ElementalState before DynamicWorld dtor");
      w.reset(); // ~DynamicWorld() runs first!
    }
    // ~Item() for all four handles runs here after DynamicWorld is destroyed -> must not UAF/crash.
    crateOutlive = DynamicWorld::Item{};
    fenceOutlive = DynamicWorld::Item{};
    platOutlive  = DynamicWorld::Item{};
    looseOutlive = DynamicWorld::Item{};
    require(true, "Items outliving DynamicWorld destroyed cleanly");
  }
  }

// ============================================================================
// 9. Paired Release A/B/B/A Microbenchmarks: tickElemental_4096 & movables_churn
// ============================================================================

void runDynamicWorldBenchmarks() {
  using C = DynamicWorldElementalContract;
  constexpr size_t Rounds = 25;

  auto printBench = [](const char* name,
                       const std::vector<double>& bUs, const std::vector<double>& aUs,
                       uint64_t bAllocs, uint64_t bBytes,
                       uint64_t aAllocs, uint64_t aBytes) {
    const BenchStats sb = computeBenchStats(bUs);
    const BenchStats sa = computeBenchStats(aUs);
    const double speedup = (sa.p50Us > 0.0) ? (sb.p50Us / sa.p50Us) : 0.0;
    std::printf("  %-26s base p50=%8.2f us (p95=%8.2f us, allocs=%5llu / %7llu B) | "
                "opt p50=%8.2f us (p95=%8.2f us, allocs=%3llu / %5llu B) | speedup=%.2fx\n",
                name,
                sb.p50Us, sb.p95Us,
                static_cast<unsigned long long>(bAllocs), static_cast<unsigned long long>(bBytes),
                sa.p50Us, sa.p95Us,
                static_cast<unsigned long long>(aAllocs), static_cast<unsigned long long>(aBytes),
                speedup);
    };

  std::printf("[DynamicWorld paired A/B/B/A microbenchmarks] (rounds=%zu)\n", Rounds);

  Resources resources;
  FractureEnvGuard fractureEnv({40.f, 40.f, 40.f});
  ProtoMesh crateProto(PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}, asset::MaterialGroup::WOOD), PackedMesh::PK_Visual), "NW_HARBOUR_CRATE_01.MRM");

  // 1. tickElemental_4096_patch: Stream::cells spatial query vs full bodies scan baseline
  {
    TempDirGuard dirOpt("gothic-bench-elem-opt");
    TempDirGuard dirBase("gothic-bench-elem-base");
    const auto floorMesh = makeFloorWorldMesh(5000.f, false);
    auto wOpt  = createStreamedWorld(dirOpt.path, floorMesh);
    auto wBase = createStreamedWorld(dirBase.path, floorMesh);

    std::vector<DynamicWorld::Item> optItems, baseItems;
    optItems.reserve(4104u);
    baseItems.reserve(4104u);

    auto seedWorld = [&](DynamicWorld& w, std::vector<DynamicWorld::Item>& dst) {
      uint32_t bg = 0u;
      for(int gx = -35; gx <= 35 && bg < 4096u; ++gx) {
        for(int gz = -35; gz <= 35 && bg < 4096u; ++gz) {
          const float x = float(gx) * 105.f;
          const float z = float(gz) * 105.f;
          if(std::fabs(x) < 820.f && std::fabs(z) < 820.f)
            continue;
          dst.push_back(w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                        makeTransform(x, 20.f, z), 0.04f, false, "crate", false, uint32_t(-1)));
          ++bg;
          }
        }
      for(int i = 0; i < 4; ++i)
        dst.push_back(w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                      makeTransform(150.f + float(i % 2) * 45.f, 20.f, 150.f + float(i / 2) * 45.f),
                                      0.04f, true, "crate", true, uint32_t(7000 + i)));
      for(int i = 0; i < 4; ++i)
        dst.push_back(w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                      makeTransform(350.f + float(i % 2) * 45.f, 20.f, 150.f + float(i / 2) * 45.f),
                                      0.04f, true, "crate", true, uint32_t(7010 + i)));
      publishWindow(w, ChunkId{-1, -1}, ChunkId{0, 0});
      C::reserveSlotCapacities(w, 64u);
      };

    seedWorld(*wOpt, optItems);
    seedWorld(*wBase, baseItems);

    std::vector<C::Body*> optLocal, baseLocal;
    for(uint32_t id : {7000u, 7001u, 7002u, 7003u, 7010u, 7011u, 7012u, 7013u}) {
      optLocal.push_back(C::findByZenId(*wOpt, id));
      baseLocal.push_back(C::findByZenId(*wBase, id));
      }

    ElementalField field;
    field.addFrost({150.f, 0.f, 150.f}, 130.f, 0.95f);
    field.addFire ({350.f, 0.f, 150.f}, 130.f, 0.95f, 1.0f);
    const Tempest::Vec3 obs{250.f, 0.f, 150.f};

    // Warmup both worlds so noSlab & activeProps reach steady capacity
    for(int w = 0; w < 3; ++w) {
      wOpt->tickElemental(field, 0.016f, obs, true);
      C::baselineTickElemental(*wBase, field, 0.016f, obs, true);
      }
    C::reserveSlotCapacities(*wOpt, 64u);
    C::reserveSlotCapacities(*wBase, 64u);
    require(C::lastInspectedProps(*wOpt) <= 16u && C::lastInspectedProps(*wBase) == 4104u,
            "bench tickElemental_4096 inspected count mismatch");

    uint64_t bAlloc = 0u, bBytes = 0u, oAlloc = 0u, oBytes = 0u;
    {
      ScopedAllocCounter c(bAlloc, bBytes);
      for(int i = 0; i < 8; ++i)
        C::baselineTickElemental(*wBase, field, 0.016f, obs, true);
    }
    {
      ScopedAllocCounter c(oAlloc, oBytes);
      for(int i = 0; i < 8; ++i)
        wOpt->tickElemental(field, 0.016f, obs, true);
    }
    if(kCanCountAllocs)
      require(oAlloc == 0u && oBytes == 0u, "bench tickElemental_4096 opt must perform 0 allocs");

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      for(auto* b : optLocal)
        C::setHealth(b, 100.f);
      for(auto* b : baseLocal)
        C::setHealth(b, 100.f);

      auto runB = [&]() {
        return measureBatchUs(8u, [&](size_t) {
          C::baselineTickElemental(*wBase, field, 0.016f, obs, true);
          });
        };
      auto runO = [&]() {
        return measureBatchUs(8u, [&](size_t) {
          wOpt->tickElemental(field, 0.016f, obs, true);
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
    printBench("tickElemental_4096_patch", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
  }

  // 2. movables_churn_2048: O(1) swap-tail track/riders/loose vs std::remove + std::set baseline
  {
    const auto floorMesh  = makeFloorWorldMesh(4000.f, false);
    const auto itemBounds = makeBoxBounds({15.f, 15.f, 15.f});
    DynamicWorld w(nullptr, floorMesh);

    constexpr size_t N = 2048u;
    constexpr size_t ChurnCount = 256u;
    std::vector<DynamicWorld::Item> movItems, looseItems;
    std::vector<C::Body*> movBodies, looseBodies;
    movItems.reserve(N);
    looseItems.reserve(N);
    movBodies.reserve(N);
    looseBodies.reserve(N);

    for(size_t i = 0; i < N; ++i) {
      const float x = float(i % 64u) * 50.f - 1600.f;
      const float z = float(i / 64u) * 50.f - 800.f;
      movItems.push_back(w.addMovableVob(crateProto, "NW_HARBOUR_CRATE_01.MRM",
                                         makeTransform(x, 20.f, z), 0.04f, false, "crate", false, uint32_t(8000u + i)));
      movBodies.push_back(C::findByZenId(w, uint32_t(8000u + i)));
      const std::string lk = "BENCH/loose/" + std::to_string(i);
      looseItems.push_back(w.addDynamicObj(makeTransform(x, 20.f, z + 2000.f), itemBounds, asset::MaterialGroup::WOOD));
      looseItems.back().bindEntity(lk);
      looseBodies.push_back(C::findEntity(w, lk));
      }
    C::reserveSlotCapacities(w, N + 16u);
    for(size_t i = 0; i < N; ++i) {
      C::track(w, *movBodies[i]);
      C::insertRider(w, *movBodies[i]);
      }

    // Pre-optimization baseline containers: std::vector + std::remove for tracked, std::set for riders/loose
    struct BaselineMovables final {
      std::vector<C::Body*> tracked;
      std::set<C::Body*>    riders;
      std::set<C::Body*>    loose;
      };
    BaselineMovables baseMv;
    baseMv.tracked.reserve(N);
    for(size_t i = 0; i < N; ++i) {
      baseMv.tracked.push_back(movBodies[i]);
      baseMv.riders.insert(movBodies[i]);
      baseMv.loose.insert(looseBodies[i]);
      }

    auto runBaseChurn = [&]() {
      for(size_t k = 0; k < ChurnCount; ++k) {
        const size_t idx = (k * 7u) % N;
        C::Body* mb = movBodies[idx];
        C::Body* lb = looseBodies[idx];
        baseMv.tracked.erase(std::remove(baseMv.tracked.begin(), baseMv.tracked.end(), mb), baseMv.tracked.end());
        baseMv.riders.erase(mb);
        baseMv.loose.erase(lb);
        baseMv.tracked.push_back(mb);
        baseMv.riders.insert(mb);
        baseMv.loose.insert(lb);
        }
      doNotOptimize(baseMv.tracked.size());
      doNotOptimize(baseMv.riders.size());
      doNotOptimize(baseMv.loose.size());
      };

    auto runOptChurn = [&]() {
      for(size_t k = 0; k < ChurnCount; ++k) {
        const size_t idx = (k * 7u) % N;
        C::Body* mb = movBodies[idx];
        C::Body* lb = looseBodies[idx];
        C::untrack(w, *mb);
        C::eraseRider(w, *mb);
        C::eraseLoose(w, *lb);
        C::track(w, *mb);
        C::insertRider(w, *mb);
        C::insertLoose(w, *lb);
        }
      doNotOptimize(C::trackedCount(w));
      doNotOptimize(C::ridersCount(w));
      doNotOptimize(C::looseCount(w));
      };

    uint64_t bAlloc = 0u, bBytes = 0u, oAlloc = 0u, oBytes = 0u;
    {
      ScopedAllocCounter c(bAlloc, bBytes);
      runBaseChurn();
    }
    {
      ScopedAllocCounter c(oAlloc, oBytes);
      runOptChurn();
    }
    if(kCanCountAllocs) {
      require(oAlloc == 0u && oBytes == 0u, "bench movables_churn_2048 opt must perform 0 allocs");
      require(bAlloc > 0u, "bench movables_churn_2048 baseline std::set allocates");
      }

    std::vector<double> bSamples(Rounds), oSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      auto runB = [&]() {
        return measureBatchUs(4u, [&](size_t) { runBaseChurn(); });
        };
      auto runO = [&]() {
        return measureBatchUs(4u, [&](size_t) { runOptChurn(); });
        };
      if((r % 2u) == 0u) {
        bSamples[r] = runB();
        oSamples[r] = runO();
        } else {
        oSamples[r] = runO();
        bSamples[r] = runB();
        }
      }
    printBench("movables_churn_2048", bSamples, oSamples, bAlloc, bBytes, oAlloc, oBytes);
    require(baseMv.tracked.size() == N && baseMv.riders.size() == N && baseMv.loose.size() == N,
            "bench movables_churn_2048 baseline sizes preserved");
    C::verifyInvariants(w, "bench_movables_churn_end");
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

  testDynamicWorldElementalParity();
  testInspectionCountAndZeroAllocInvariants();
  testMovableVobsSlotsAndCallbackSafety();
  runDynamicWorldBenchmarks();

  std::printf("gothic-elemental-perf-contract: %d checks passed, %d failed\n",
              g_passed.load(std::memory_order_relaxed),
              g_failed.load(std::memory_order_relaxed));
  return g_failed.load(std::memory_order_relaxed) == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
  }
