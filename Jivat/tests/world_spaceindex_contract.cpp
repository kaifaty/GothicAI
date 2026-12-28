// Headless contract test, consumer tie-breaking audit, and paired 1k/10k CI
// before/after benchmark for BaseSpaceIndex (Stage 2 nth_element KD-tree
// median selection, Stage 3 lazy dirty flag / tombstones / 25% compaction,
// and flat BuildEntry buildIndex() cache; zero Gothic II files, zero GPU/window).

#include "commandline.h"
#include "../ai_bridge/npcchests.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "physics/dynamicworld.h"
#include "physics/itemwakepath.h"
#include "resources.h"
#include "world/focus.h"
#include "world/objects/interactive.h"
#include "world/mechanism.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/objects/placedobject.h"
#include "world/spaceindex.h"
#include "world/world.h"
#include "world_placement_fixture.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/Matrix4x4>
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
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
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
  const std::size_t align  = std::max(static_cast<std::size_t>(al), sizeof(void*));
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

struct SpaceIndexContract final {
  using BuildProbe = BaseSpaceIndex::BuildProbe;
  using BuildEntry = BaseSpaceIndex::BuildEntry;
  using QueryProbe = InteractionIndex::QueryProbe;

  struct BuildProbeGuard final {
    BuildProbe  probe{};
    BuildProbe* prev = nullptr;

    BuildProbeGuard() noexcept : prev(BaseSpaceIndex::buildProbe) {
      BaseSpaceIndex::buildProbe = &probe;
      }
    ~BuildProbeGuard() noexcept {
      BaseSpaceIndex::buildProbe = prev;
      }
    BuildProbeGuard(const BuildProbeGuard&)            = delete;
    BuildProbeGuard& operator=(const BuildProbeGuard&) = delete;
    };

  struct QueryProbeGuard final {
    QueryProbe  probe{};
    QueryProbe* prev = nullptr;

    QueryProbeGuard() noexcept : prev(InteractionIndex::queryProbe) {
      InteractionIndex::queryProbe = &probe;
      }
    ~QueryProbeGuard() noexcept {
      InteractionIndex::queryProbe = prev;
      }
    QueryProbeGuard(const QueryProbeGuard&)            = delete;
    QueryProbeGuard& operator=(const QueryProbeGuard&) = delete;
    };

  static WorldObjects& wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static const InteractionIndex& interactions(const WorldObjects& wo) noexcept { return wo.interactions; }
  static InteractionIndex&       interactions(WorldObjects& wo) noexcept { return wo.interactions; }
  static size_t interactionTreeSize(const InteractionIndex& idx) noexcept { return idx.tree.size(); }

  static bool detectItemHitsInUse(const WorldObjects& wo) noexcept { return wo.detectItemHitsInUse; }
  static const std::vector<Item*>& detectItemHitsScratch(const WorldObjects& wo) noexcept {
    return wo.detectItemHitsScratch;
    }

  static const std::vector<PlacedObject*>&   arr(const BaseSpaceIndex& s) noexcept { return s.arr; }
  static std::vector<PlacedObject*>&         arr(BaseSpaceIndex& s) noexcept { return s.arr; }
  static const std::vector<PlacedObject*>&   index(const BaseSpaceIndex& s) noexcept { return s.index; }
  static std::vector<PlacedObject*>&         index(BaseSpaceIndex& s) noexcept { return s.index; }
  static const std::vector<float>&  indexSplits(const BaseSpaceIndex& s) noexcept { return s.indexSplits; }
  static std::vector<float>&        indexSplits(BaseSpaceIndex& s) noexcept { return s.indexSplits; }
  static const std::vector<PlacedObject*>&   dynamic(const BaseSpaceIndex& s) noexcept { return s.dynamic; }
  static std::vector<PlacedObject*>&         dynamic(BaseSpaceIndex& s) noexcept { return s.dynamic; }
  static size_t                     tombstones(const BaseSpaceIndex& s) noexcept { return s.tombstones; }
  static uint64_t                   ver(const BaseSpaceIndex& s) noexcept { return s.ver; }
  static bool                       dirty(const BaseSpaceIndex& s) noexcept { return s.dirty; }

  struct Snapshot final {
    std::vector<PlacedObject*>  arr;
    std::vector<PlacedObject*>  index;
    std::vector<float> indexSplits;
    std::vector<PlacedObject*>  dynamic;
    size_t             tombstones = 0;
    uint64_t           ver        = 1;
    bool               dirty      = false;
    };

  static Snapshot captureSnapshot(const BaseSpaceIndex& s) {
    Snapshot snap;
    snap.arr         = s.arr;
    snap.index       = s.index;
    snap.indexSplits = s.indexSplits;
    snap.dynamic     = s.dynamic;
    snap.tombstones  = s.tombstones;
    snap.ver         = s.ver;
    snap.dirty       = s.dirty;
    return snap;
    }

  static void restoreSnapshot(BaseSpaceIndex& s, const Snapshot& snap) {
    s.arr.assign(snap.arr.begin(), snap.arr.end());
    s.index.assign(snap.index.begin(), snap.index.end());
    s.indexSplits.assign(snap.indexSplits.begin(), snap.indexSplits.end());
    s.dynamic.assign(snap.dynamic.begin(), snap.dynamic.end());
    s.tombstones = snap.tombstones;
    s.ver        = snap.ver;
    s.dirty      = snap.dirty;
    if(s.ptrTable) {
      s.ptrTable->slots.clear();
      s.ptrTable->live = 0;
      s.ptrTable->tombstones = 0;
      s.ptrTable->valid = false;
      }
    }

  static bool ptrTableAllocated(const BaseSpaceIndex& s) noexcept { return s.ptrTable != nullptr; }
  static bool ptrTableValid(const BaseSpaceIndex& s) noexcept { return s.ptrTable != nullptr && s.ptrTable->valid; }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static bool baselineHasObject(const BaseSpaceIndex& s, const PlacedObject* v) noexcept {
    if(v == nullptr)
      return false;
    for(size_t i = 0; i < s.arr.size(); ++i)
      if(s.arr[i] == v)
        return true;
    return false;
    }

  static void buildIndex(BaseSpaceIndex& s) { s.buildIndex(); }
  static void buildIndex(BaseSpaceIndex& s, PlacedObject** v, size_t cnt, uint8_t depth) {
    s.buildIndex(v, cnt, depth);
    }
  static void find(BaseSpaceIndex& s,
                   const Tempest::Vec3& p,
                   float R,
                   const void* ctx,
                   void (*func)(const void*, PlacedObject*)) {
    s.find(p, R, ctx, func);
    }
  static void findStatic(BaseSpaceIndex& s,
                         const Tempest::Vec3& p,
                         float R,
                         const void* ctx,
                         void (*func)(const void*, PlacedObject*)) {
    s.findStatic(p, R, ctx, func);
    }

  static void restoreAtSlot(BaseSpaceIndex& s, PlacedObject* v, size_t slot) {
    s.arr.push_back(v);
    const size_t backSlot = s.arr.size() - 1;
    if(slot < backSlot)
      std::swap(s.arr[slot], s.arr[backSlot]);
    s.index.clear();
    s.indexSplits.clear();
    s.dynamic.clear();
    s.tombstones = 0;
    s.dirty      = !s.arr.empty();
    ++s.ver;
    }

  // Exact pre-Stage-3 del() behavior: swap-pop from arr, clear index & dynamic, ++ver.
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineDel(BaseSpaceIndex& s, PlacedObject* v) {
    if(v == nullptr)
      return;
    for(size_t i = 0; i < s.arr.size(); ++i) {
      if(s.arr[i] == v) {
        s.arr[i] = s.arr.back();
        s.arr.pop_back();
        s.index.clear();
        s.indexSplits.clear();
        s.dynamic.clear();
        s.tombstones = 0;
        s.dirty      = false;
        ++s.ver;
        return;
        }
      }
    }

  // Exact pre-change std::sort recursive KD-tree logic (`depth % 3`, `mid = cnt / 2`, `[0..mid)`, `(mid..cnt)`).
  static void baselineSortSubtree(PlacedObject** v, size_t cnt, uint8_t depth) {
    if(cnt <= 1)
      return;
    depth = uint8_t(depth % 3u);
    switch(depth) {
      case 0:
        std::sort(v, v + cnt, [](const PlacedObject* a, const PlacedObject* b) { return a->position().x < b->position().x; });
        break;
      case 1:
        std::sort(v, v + cnt, [](const PlacedObject* a, const PlacedObject* b) { return a->position().y < b->position().y; });
        break;
      default:
        std::sort(v, v + cnt, [](const PlacedObject* a, const PlacedObject* b) { return a->position().z < b->position().z; });
        break;
      }
    const size_t mid = cnt / 2;
    if(mid > 0)
      baselineSortSubtree(v, mid, uint8_t(depth + 1u));
    if(mid + 1 < cnt)
      baselineSortSubtree(v + mid + 1, cnt - mid - 1, uint8_t(depth + 1u));
    }

  static void baselineSortSubtreeInstrumented(PlacedObject** v, size_t cnt, uint8_t depth, uint64_t& cmpCount) {
    if(cnt <= 1)
      return;
    depth = uint8_t(depth % 3u);
    auto cmp = [&](const PlacedObject* a, const PlacedObject* b) -> bool {
      ++cmpCount;
      switch(depth) {
        case 0: return a->position().x < b->position().x;
        case 1: return a->position().y < b->position().y;
        default: return a->position().z < b->position().z;
        }
      };
    std::sort(v, v + cnt, cmp);
    const size_t mid = cnt / 2;
    if(mid > 0)
      baselineSortSubtreeInstrumented(v, mid, uint8_t(depth + 1u), cmpCount);
    if(mid + 1 < cnt)
      baselineSortSubtreeInstrumented(v + mid + 1, cnt - mid - 1, uint8_t(depth + 1u), cmpCount);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineBuildIndex(BaseSpaceIndex& s) {
    if(BaseSpaceIndex::buildProbe != nullptr)
      ++BaseSpaceIndex::buildProbe->rebuilds;
    size_t cnt = 0;
    s.index.resize(s.arr.size());
    s.dynamic.clear();
    for(size_t i = 0; i < s.arr.size(); ++i) {
      if(s.arr[i]->isDynamic()) {
        s.dynamic.push_back(s.arr[i]);
        } else {
        s.index[cnt] = s.arr[i];
        ++cnt;
        }
      }
    s.index.resize(cnt);
    s.indexSplits.clear();
    s.tombstones = 0;
    s.dirty      = false;
    baselineSortSubtree(s.index.data(), s.index.size(), 0);
    }

  // Pre-Stage-3 Stage-2 build/find/findStatic (std::nth_element + index.size() == 0 trigger).
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineBuildIndexV2(BaseSpaceIndex& s) {
    if(BaseSpaceIndex::buildProbe != nullptr)
      ++BaseSpaceIndex::buildProbe->rebuilds;
    size_t cnt = 0;
    s.index.resize(s.arr.size());
    s.dynamic.clear();
    for(size_t i = 0; i < s.arr.size(); ++i) {
      if(s.arr[i]->isDynamic()) {
        s.dynamic.push_back(s.arr[i]);
        } else {
        s.index[cnt] = s.arr[i];
        ++cnt;
        }
      }
    s.index.resize(cnt);
    s.indexSplits.clear();
    s.tombstones = 0;
    s.dirty      = false;
    s.buildIndex(s.index.data(), s.index.size(), 0);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineV2Find(BaseSpaceIndex& s,
                             const Tempest::Vec3& p,
                             float R,
                             const void* ctx,
                             void (*func)(const void*, PlacedObject*)) {
    if(s.index.size() == 0)
      baselineBuildIndexV2(s);
    for(auto& i : s.dynamic)
      (*func)(ctx, i);
    s.implFind(s.index.data(), s.index.size(), 0, p, R, ctx, func);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineV2FindStatic(BaseSpaceIndex& s,
                                   const Tempest::Vec3& p,
                                   float R,
                                   const void* ctx,
                                   void (*func)(const void*, PlacedObject*)) {
    if(s.index.size() == 0 && s.dynamic.size() == 0 && !s.arr.empty())
      baselineBuildIndexV2(s);
    s.implFind(s.index.data(), s.index.size(), 0, p, R, ctx, func);
    }

  // Exact f73fddd73 V3 build/find/findStatic (PlacedObject::position() in std::nth_element + indexSplits + Stage-3 del()).
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineBuildIndexV3(BaseSpaceIndex& s) {
    if(BaseSpaceIndex::buildProbe != nullptr)
      ++BaseSpaceIndex::buildProbe->rebuilds;
    size_t cnt = 0;
    s.index.resize(s.arr.size());
    s.dynamic.clear();
    for(size_t i = 0; i < s.arr.size(); ++i) {
      if(s.arr[i]->isDynamic()) {
        s.dynamic.push_back(s.arr[i]);
        } else {
        s.index[cnt] = s.arr[i];
        ++cnt;
        }
      }
    s.index.resize(cnt);
    s.indexSplits.resize(cnt);
    s.buildIndexImpl(s.index.data(), s.indexSplits.data(), s.index.size(), 0);
    s.tombstones = 0;
    s.dirty      = false;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineV3Find(BaseSpaceIndex& s,
                             const Tempest::Vec3& p,
                             float R,
                             const void* ctx,
                             void (*func)(const void*, PlacedObject*)) {
    if(s.dirty)
      baselineBuildIndexV3(s);
    for(auto& i : s.dynamic)
      (*func)(ctx, i);
    s.implFind(s.index.data(), s.indexSplits.data(), s.index.size(), 0, p, R, ctx, func);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineV3FindStatic(BaseSpaceIndex& s,
                                   const Tempest::Vec3& p,
                                   float R,
                                   const void* ctx,
                                   void (*func)(const void*, PlacedObject*)) {
    if(s.dirty)
      baselineBuildIndexV3(s);
    s.implFind(s.index.data(), s.indexSplits.data(), s.index.size(), 0, p, R, ctx, func);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineFind(BaseSpaceIndex& s,
                           const Tempest::Vec3& p,
                           float R,
                           const void* ctx,
                           void (*func)(const void*, PlacedObject*)) {
    if(s.index.size() == 0)
      baselineBuildIndex(s);
    for(auto& i : s.dynamic)
      (*func)(ctx, i);
    s.implFind(s.index.data(), s.index.size(), 0, p, R, ctx, func);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineFindStatic(BaseSpaceIndex& s,
                                 const Tempest::Vec3& p,
                                 float R,
                                 const void* ctx,
                                 void (*func)(const void*, PlacedObject*)) {
    if(s.index.size() == 0 && s.dynamic.size() == 0 && !s.arr.empty())
      baselineBuildIndex(s);
    s.implFind(s.index.data(), s.index.size(), 0, p, R, ctx, func);
    }

  static void optimizedNthSubtreeInstrumented(PlacedObject** v, size_t cnt, uint8_t depth, uint64_t& cmpCount) {
    if(cnt <= 1)
      return;
    depth = uint8_t(depth % 3u);
    const size_t mid = cnt / 2;
    auto cmp = [&](const PlacedObject* a, const PlacedObject* b) -> bool {
      ++cmpCount;
      switch(depth) {
        case 0: return a->position().x < b->position().x;
        case 1: return a->position().y < b->position().y;
        default: return a->position().z < b->position().z;
        }
      };
    std::nth_element(v, v + mid, v + cnt, cmp);
    if(mid > 0)
      optimizedNthSubtreeInstrumented(v, mid, uint8_t(depth + 1u), cmpCount);
    if(mid + 1 < cnt)
      optimizedNthSubtreeInstrumented(v + mid + 1, cnt - mid - 1, uint8_t(depth + 1u), cmpCount);
    }

  static void buildEntryNthSubtreeInstrumented(BuildEntry* e, size_t cnt, uint8_t depth, uint64_t& cmpCount) {
    if(cnt <= 1)
      return;
    depth = uint8_t(depth % 3u);
    const size_t mid = cnt / 2;
    auto cmp = [&](const BuildEntry& a, const BuildEntry& b) -> bool {
      ++cmpCount;
      switch(depth) {
        case 0: return a.x < b.x;
        case 1: return a.y < b.y;
        default: return a.z < b.z;
        }
      };
    std::nth_element(e, e + mid, e + cnt, cmp);
    if(mid > 0)
      buildEntryNthSubtreeInstrumented(e, mid, uint8_t(depth + 1u), cmpCount);
    if(mid + 1 < cnt)
      buildEntryNthSubtreeInstrumented(e + mid + 1, cnt - mid - 1, uint8_t(depth + 1u), cmpCount);
    }
  };

namespace {

using Clock = std::chrono::steady_clock;

#if defined(__x86_64__) && defined(__LP64__)
static_assert(sizeof(BaseSpaceIndex) == 128, "BaseSpaceIndex size must be 128 bytes on x86_64 LP64");
static_assert(sizeof(PlacedObject) == 200, "PlacedObject size must remain 200 bytes on x86_64 LP64");
static_assert(sizeof(Item) == 312, "Item size must remain 312 bytes on x86_64 LP64");
static_assert(sizeof(SpaceIndexContract::BuildEntry) == 24,
              "BaseSpaceIndex::BuildEntry size must be 24 bytes on x86_64 LP64");
#endif
static_assert(std::is_trivially_copyable_v<SpaceIndexContract::BuildEntry>,
              "BaseSpaceIndex::BuildEntry must be trivially copyable");
static_assert(sizeof(Item) > sizeof(PlacedObject), "Item must extend PlacedObject");
static_assert(sizeof(Interactive) > sizeof(PlacedObject), "Interactive must extend PlacedObject");
static_assert(sizeof(std::vector<float>) == sizeof(std::vector<PlacedObject*>),
              "std::vector<float> and std::vector<PlacedObject*> must share layout size");
static_assert(sizeof(BaseSpaceIndex) ==
                4 * sizeof(std::vector<PlacedObject*>) + sizeof(size_t) + sizeof(uint64_t) + 2 * sizeof(void*),
              "BaseSpaceIndex must match Stage 3 + lazy ptrTable layout");

volatile uint64_t benchCountSink = 0;

int failCount = 0;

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

class TestSpaceIndex final : public BaseSpaceIndex {
  public:
    using BaseSpaceIndex::BaseSpaceIndex;
    using BaseSpaceIndex::insert;
    using BaseSpaceIndex::update;

    void add(PlacedObject* v) { BaseSpaceIndex::add(v); }
    void del(PlacedObject* v) { BaseSpaceIndex::del(v); }
    void baselineDel(PlacedObject* v) { SpaceIndexContract::baselineDel(*this, v); }
    bool hasObject(const PlacedObject* v) const { return BaseSpaceIndex::hasObject(v); }

    template<class Func>
    void find(const Tempest::Vec3& p, float R, const Func& f) {
      BaseSpaceIndex::find(p, R, &f, [](const void* ctx, PlacedObject* v) {
        const auto& fn = *reinterpret_cast<const Func*>(ctx);
        fn(*v);
        });
      }

    template<class Func>
    void findStatic(const Tempest::Vec3& p, float R, const Func& f) {
      BaseSpaceIndex::findStatic(p, R, &f, [](const void* ctx, PlacedObject* v) {
        const auto& fn = *reinterpret_cast<const Func*>(ctx);
        fn(*v);
        });
      }

    template<class Func>
    void baselineFind(const Tempest::Vec3& p, float R, const Func& f) {
      SpaceIndexContract::baselineFind(*this, p, R, &f, [](const void* ctx, PlacedObject* v) {
        const auto& fn = *reinterpret_cast<const Func*>(ctx);
        fn(*v);
        });
      }

    template<class Func>
    void baselineFindStatic(const Tempest::Vec3& p, float R, const Func& f) {
      SpaceIndexContract::baselineFindStatic(*this, p, R, &f, [](const void* ctx, PlacedObject* v) {
        const auto& fn = *reinterpret_cast<const Func*>(ctx);
        fn(*v);
        });
      }

    template<class Func>
    void baselineV3Find(const Tempest::Vec3& p, float R, const Func& f) {
      SpaceIndexContract::baselineV3Find(*this, p, R, &f, [](const void* ctx, PlacedObject* v) {
        const auto& fn = *reinterpret_cast<const Func*>(ctx);
        fn(*v);
        });
      }

    template<class Func>
    void baselineV3FindStatic(const Tempest::Vec3& p, float R, const Func& f) {
      SpaceIndexContract::baselineV3FindStatic(*this, p, R, &f, [](const void* ctx, PlacedObject* v) {
        const auto& fn = *reinterpret_cast<const Func*>(ctx);
        fn(*v);
        });
      }
  };

class TestVob final : public PlacedObject {
  public:
    bool dynamicFlag = false;

    TestVob(World& owner, float x, float y, float z, bool dyn = false)
      : PlacedObject(owner), dynamicFlag(dyn) {
      setPos(x, y, z);
      }

    void setPos(float x, float y, float z) {
      auto m = Tempest::Matrix4x4::mkIdentity();
      m.translate(x, y, z);
      setGlobalTransform(m);
      }

    bool isDynamic() const override { return dynamicFlag; }
  };

float axisCoord(const Tempest::Vec3& v, uint8_t depth) noexcept {
  switch(depth % 3u) {
    case 0: return v.x;
    case 1: return v.y;
    default: return v.z;
    }
  }

void checkKdTreeInvariantRec(const std::vector<PlacedObject*>& tree,
                             const std::vector<float>& splits,
                             size_t lo,
                             size_t cnt,
                             uint8_t depth) {
  if(cnt == 0)
    return;
  depth = uint8_t(depth % 3u);
  if(cnt == 1) {
    if(tree[lo] != nullptr)
      CHECK(splits[lo] == axisCoord(tree[lo]->position(), depth));
    return;
    }
  const size_t mid      = cnt / 2;
  const float  pivotVal = (tree[lo + mid] != nullptr)
                            ? axisCoord(tree[lo + mid]->position(), depth)
                            : splits[lo + mid];
  if(tree[lo + mid] != nullptr)
    CHECK(splits[lo + mid] == pivotVal);
  for(size_t i = 0; i < mid; ++i) {
    if(tree[lo + i] != nullptr)
      CHECK(axisCoord(tree[lo + i]->position(), depth) <= pivotVal);
    }
  for(size_t i = mid + 1; i < cnt; ++i) {
    if(tree[lo + i] != nullptr)
      CHECK(axisCoord(tree[lo + i]->position(), depth) >= pivotVal);
    }
  if(mid > 0)
    checkKdTreeInvariantRec(tree, splits, lo, mid, uint8_t(depth + 1u));
  if(mid + 1 < cnt)
    checkKdTreeInvariantRec(tree, splits, lo + mid + 1, cnt - mid - 1, uint8_t(depth + 1u));
  }

void verifyKdTreeInvariant(const BaseSpaceIndex& s) {
  const auto& arr    = SpaceIndexContract::arr(s);
  const auto& tree   = SpaceIndexContract::index(s);
  const auto& splits = SpaceIndexContract::indexSplits(s);
  const auto& dyn    = SpaceIndexContract::dynamic(s);
  const size_t tombs = SpaceIndexContract::tombstones(s);

  if(SpaceIndexContract::dirty(s)) {
    CHECK(!arr.empty());
    CHECK(tree.empty());
    CHECK(splits.empty());
    CHECK(dyn.empty());
    CHECK(tombs == 0);
    return;
    }

  CHECK(tree.size() == splits.size());
  size_t nullCount = 0;
  for(PlacedObject* v : tree) {
    if(v == nullptr)
      ++nullCount;
    }
  CHECK(nullCount == tombs);
  if(arr.empty()) {
    CHECK(tree.empty());
    CHECK(splits.empty());
    CHECK(dyn.empty());
    CHECK(tombs == 0);
    return;
    }
  CHECK((tree.size() - tombs) + dyn.size() == arr.size());
  if(tree.empty())
    CHECK(tombs == 0);
  else
    CHECK(tombs * 4u < tree.size());
  checkKdTreeInvariantRec(tree, splits, 0, tree.size(), 0);
  }

std::vector<PlacedObject*> collectOptimizedFind(TestSpaceIndex& s, const Tempest::Vec3& p, float R) {
  std::vector<PlacedObject*> out;
  s.find(p, R, [&](PlacedObject& v) { out.push_back(&v); });
  return out;
  }

std::vector<PlacedObject*> collectOptimizedFindStatic(TestSpaceIndex& s, const Tempest::Vec3& p, float R) {
  std::vector<PlacedObject*> out;
  s.findStatic(p, R, [&](PlacedObject& v) { out.push_back(&v); });
  return out;
  }

std::vector<PlacedObject*> collectBaselineFind(TestSpaceIndex& s, const Tempest::Vec3& p, float R) {
  std::vector<PlacedObject*> out;
  s.baselineFind(p, R, [&](PlacedObject& v) { out.push_back(&v); });
  return out;
  }

std::vector<PlacedObject*> collectBaselineFindStatic(TestSpaceIndex& s, const Tempest::Vec3& p, float R) {
  std::vector<PlacedObject*> out;
  s.baselineFindStatic(p, R, [&](PlacedObject& v) { out.push_back(&v); });
  return out;
  }

std::vector<PlacedObject*> collectV3Find(TestSpaceIndex& s, const Tempest::Vec3& p, float R) {
  std::vector<PlacedObject*> out;
  s.baselineV3Find(p, R, [&](PlacedObject& v) { out.push_back(&v); });
  return out;
  }

std::vector<PlacedObject*> collectV3FindStatic(TestSpaceIndex& s, const Tempest::Vec3& p, float R) {
  std::vector<PlacedObject*> out;
  s.baselineV3FindStatic(p, R, [&](PlacedObject& v) { out.push_back(&v); });
  return out;
  }

template<class T>
void checkMultisetEqual(std::vector<T*> a, std::vector<T*> b, const char* label) {
  std::sort(a.begin(), a.end());
  std::sort(b.begin(), b.end());
  if(a != b) {
    std::fprintf(stderr, "Multiset mismatch in %s: lhs=%zu rhs=%zu\n", label, a.size(), b.size());
    CHECK(false);
    }
  }

std::vector<PlacedObject*> filterBaselineDynamicOutputs(std::vector<PlacedObject*> out,
                                                        const Tempest::Vec3& p,
                                                        float R) {
  const double qR  = double(R) + 675.0;
  const double qR2 = qR * qR;
  out.erase(
    std::remove_if(out.begin(), out.end(), [&](PlacedObject* v) {
      if(!v->isDynamic())
        return false;
      return !(qR >= 0.0 && double((v->position() - p).quadLength()) <= qR2);
      }),
    out.end());
  return out;
  }

void checkBothModesEqual(TestSpaceIndex& baseIdx,
                         TestSpaceIndex& optIdx,
                         const Tempest::Vec3& p,
                         float R,
                         const char* label) {
  auto baseAll = filterBaselineDynamicOutputs(collectBaselineFind(baseIdx, p, R), p, R);
  auto optAll  = collectOptimizedFind(optIdx, p, R);
  verifyKdTreeInvariant(optIdx);
  checkMultisetEqual(baseAll, optAll, label);

  auto baseStatic = collectBaselineFindStatic(baseIdx, p, R);
  auto optStatic  = collectOptimizedFindStatic(optIdx, p, R);
  verifyKdTreeInvariant(optIdx);
  checkMultisetEqual(baseStatic, optStatic, label);
  }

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

void writeTestBoxGlb(const fs::path& path) {
  std::vector<uint8_t> bin;
  auto pushU16 = [&](uint16_t v) {
    bin.push_back(uint8_t(v & 0xFFu));
    bin.push_back(uint8_t((v >> 8) & 0xFFu));
    };
  auto pushF32 = [&](float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    for(unsigned i = 0; i < 4; ++i)
      bin.push_back(uint8_t((bits >> (8u * i)) & 0xFFu));
    };

  // Symmetric 20cm x 20cm x 20cm cube in meters centered at origin.
  const float pos[8][3] = {
    {-0.1f, -0.1f, -0.1f},
    { 0.1f, -0.1f, -0.1f},
    { 0.1f,  0.1f, -0.1f},
    {-0.1f,  0.1f, -0.1f},
    {-0.1f, -0.1f,  0.1f},
    { 0.1f, -0.1f,  0.1f},
    { 0.1f,  0.1f,  0.1f},
    {-0.1f,  0.1f,  0.1f},
    };
  for(const auto& v : pos) {
    pushF32(v[0]);
    pushF32(v[1]);
    pushF32(v[2]);
    }
  const size_t nrmOff = bin.size(); // 96
  for(int i = 0; i < 8; ++i) {
    pushF32(0.f);
    pushF32(1.f);
    pushF32(0.f);
    }
  const size_t uvOff = bin.size(); // 192
  for(int i = 0; i < 8; ++i) {
    pushF32(0.f);
    pushF32(0.f);
    }
  const size_t idxOff = bin.size(); // 256
  const uint16_t indices[36] = {
    0, 2, 1,  0, 3, 2, // -Z
    4, 5, 6,  4, 6, 7, // +Z
    0, 1, 5,  0, 5, 4, // -Y
    3, 7, 6,  3, 6, 2, // +Y
    0, 4, 7,  0, 7, 3, // -X
    1, 2, 6,  1, 6, 5, // +X
    };
  for(uint16_t idx : indices)
    pushU16(idx);
  const size_t idxLen = bin.size() - idxOff; // 72
  while(bin.size() % 4u != 0u)
    bin.push_back(0);

  std::string json =
    "{\"asset\":{\"version\":\"2.0\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
    "\"nodes\":[{\"mesh\":0}],"
    "\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}],"
    "\"bufferViews\":["
      "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" + std::to_string(nrmOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(nrmOff) + ",\"byteLength\":" + std::to_string(uvOff - nrmOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uvOff) + ",\"byteLength\":" + std::to_string(idxOff - uvOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(idxOff) + ",\"byteLength\":" + std::to_string(idxLen) + "}"
    "],"
    "\"accessors\":["
      "{\"bufferView\":0,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\",\"min\":[-0.1,-0.1,-0.1],\"max\":[0.1,0.1,0.1]},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\"},"
      "{\"bufferView\":2,\"componentType\":5126,\"count\":8,\"type\":\"VEC2\"},"
      "{\"bufferView\":3,\"componentType\":5123,\"count\":36,\"type\":\"SCALAR\"}"
    "],"
    "\"materials\":[{\"name\":\"DEFAULT.TGA\",\"alphaMode\":\"OPAQUE\",\"extras\":{\"group\":\"WOOD\"}}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},\"indices\":3,\"material\":0,\"mode\":4}]}]}";
  while(json.size() % 4u != 0u)
    json.push_back(' ');

  std::vector<uint8_t> glb;
  auto pushU32 = [&](uint32_t v) {
    for(unsigned i = 0; i < 4; ++i)
      glb.push_back(uint8_t((v >> (8u * i)) & 0xFFu));
    };
  const uint32_t totalBytes = uint32_t(12u + 8u + json.size() + 8u + bin.size());
  pushU32(0x46546C67u);
  pushU32(2u);
  pushU32(totalBytes);
  pushU32(uint32_t(json.size()));
  pushU32(0x4E4F534Au);
  glb.insert(glb.end(), json.begin(), json.end());
  pushU32(uint32_t(bin.size()));
  pushU32(0x004E4942u);
  glb.insert(glb.end(), bin.begin(), bin.end());

  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(glb.data()), std::streamsize(glb.size()));
  if(!out.good())
    throw std::runtime_error("Failed to write synthetic test_box.glb");
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  writeTestBoxGlb(outDir / "content" / "meshes" / "test_box.glb");
  {
    std::ofstream meshesOut(outDir / "content" / "meshes" / "meshes.json", std::ios::binary | std::ios::trunc);
    meshesOut << "{\n  \"TEST_BOX\": { \"glb\": \"test_box.glb\" }\n}\n";
    if(!meshesOut.good())
      throw std::runtime_error("Failed to write synthetic meshes.json");
  }

  {
    std::ofstream itemsOut(outDir / "data" / "items.json", std::ios::binary | std::ios::trunc);
    itemsOut << R"({
  "items": [
    {
      "id": "empty_game:traveler_blade",
      "name": "Traveler's Blade",
      "description": "A simple iron blade forged for testing standalone RPG worlds.",
      "category": "weapon_1h",
      "visual": "TEST_BOX.3DS",
      "value": 60,
      "damage_total": 25,
      "damage_type": "edge",
      "range": 95,
      "stackable": false
    },
    {
      "id": "empty_game:meadow_herb",
      "name": "Meadow Herb",
      "description": "Restores vitality on the road.",
      "category": "food",
      "visual": "TEST_BOX.3DS",
      "value": 12,
      "stackable": true
    }
  ]
}
)";
    if(!itemsOut.good())
      throw std::runtime_error("Failed to write synthetic items.json");
  }

  {
    std::ofstream mobsOut(outDir / "data" / "mobs.json", std::ios::binary | std::ios::trunc);
    mobsOut << R"({
  "mobs": [
    {
      "id": "empty_game:test_anvil",
      "name": "Test Anvil",
      "scheme": "BSANVIL"
    }
  ]
}
)";
    if(!mobsOut.good())
      throw std::runtime_error("Failed to write synthetic mobs.json");
  }

  {
    std::ofstream modOut(outDir / "mod.json", std::ios::binary | std::ios::trunc);
    modOut << R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG Template",
  "description": "Minimal standalone Action-RPG package running on engine-core + engine-rpg with zero Gothic II files.",
  "author": "GothicAI",
  "sdk_api": "^4.0",
  "state_schema": 1,
  "game": {
    "title": "Empty RPG Template",
    "entry_world": "meadow.zen",
    "start_waypoint": "START",
    "player_archetype": "PC_HERO"
  },
  "data": [
    "data/items.json",
    "data/mobs.json"
  ],
  "patches": []
}
)";
    if(!modOut.good())
      throw std::runtime_error("Failed to write synthetic mod.json");
  }

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

Item* placeItem(World& world,uint32_t handle,std::string_view instance,float x,float y,float z) {
  WorldEntities::SceneEntry row;
  row.role=WorldEntities::Role::Pickup;
  row.handle=handle;
  row.placement=WorldEntities::Key::placed(world.name(),"fixture",std::to_string(handle));
  row.position=asset::Vec3{x,y,z};
  return world.addItem(row,WorldEntities::Pickup{std::string(instance)});
  }

size_t resolveSymbol(World& world, std::string_view name) {
  const size_t sym = world.rules().findSymbolIndex(name);
  CHECK(sym != size_t(-1));
  return sym;
  }

// 1. Structural invariants, ver/arr/index/indexSplits/dynamic/tombstones/dirty semantics, and rebuild frequency checks.
void testLayoutAndInvariants(World& world) {
  TestSpaceIndex idx;
  CHECK(idx.size() == 0);
  CHECK(idx.version() == 1);
  CHECK(!SpaceIndexContract::dirty(idx));
  CHECK(SpaceIndexContract::tombstones(idx) == 0);
  CHECK(SpaceIndexContract::indexSplits(idx).empty());
  verifyKdTreeInvariant(idx);

  SpaceIndexContract::BuildProbeGuard probeGuard;

  // An item can cross the root split while awake. Its replacement position
  // must not change which half contains the other sleeping items.
  {
    TestSpaceIndex live;
    std::deque<TestVob> objects;
    for(int i=-8;i<=8;++i) {
      objects.emplace_back(world,float(i)*2000.f,0.f,0.f);
      live.insert(&objects.back());
      }
    CHECK(collectOptimizedFindStatic(live,{},1).size()==1);
    const auto version = live.version();
    auto& pivot = objects[8];
    pivot.dynamicFlag = true;
    live.update(&pivot);
    CHECK(live.version()==version+1);
    CHECK(collectOptimizedFindStatic(live,{},1).empty());
    CHECK(collectOptimizedFind(live,{},1)==std::vector<PlacedObject*>{&pivot});
    pivot.setPos(30000,0,0);
    pivot.dynamicFlag = false;
    live.update(&pivot);
    CHECK(collectOptimizedFindStatic(live,pivot.position(),1)==std::vector<PlacedObject*>{&pivot});
    CHECK(collectOptimizedFind(live,objects[9].position(),1)==std::vector<PlacedObject*>{&objects[9]});
    auto& moved = objects.front();
    moved.setPos(35000,0,0);
    live.update(&moved);
    CHECK(collectOptimizedFindStatic(live,{-16000,0,0},1).empty());
    CHECK(collectOptimizedFindStatic(live,moved.position(),1)==std::vector<PlacedObject*>{&moved});
    live.del(&moved);
    CHECK(collectOptimizedFind(live,moved.position(),1).empty());
    CHECK(collectOptimizedFind(live,{},50000).size()==16);
    CHECK(probeGuard.probe.rebuilds==1);

    // A vacant left leaf cannot host new objects to the right of the root.
    // Keep them radius-filtered even while dynamic membership changes.
    for(int i=0;i<63;++i) {
      objects.emplace_back(world,40000.f,0.f,0.f);
      live.insert(&objects.back());
      }
    pivot.dynamicFlag = true;
    live.update(&pivot);
    CHECK(collectOptimizedFind(live,pivot.position(),1)==std::vector<PlacedObject*>{&pivot});
    CHECK(collectOptimizedFindStatic(live,{40000,0,0},1).size()==63);
    pivot.dynamicFlag = false;
    live.update(&pivot);
    CHECK(collectOptimizedFind(live,{},50000).size()==79);
    CHECK(probeGuard.probe.rebuilds==1);
    objects.emplace_back(world,40000.f,0.f,0.f);
    live.insert(&objects.back());
    CHECK(probeGuard.probe.rebuilds==1);
    CHECK(collectOptimizedFindStatic(live,{40000,0,0},1).size()==64);
    CHECK(probeGuard.probe.rebuilds==2);
    probeGuard.probe.rebuilds=0;
  }

  // Empty index: find() and findStatic() trigger 0 rebuilds, even after invalidate().
  {
    const auto out0 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(out0.empty());
    CHECK(probeGuard.probe.rebuilds == 0);

    const auto out1 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(out1.empty());
    CHECK(probeGuard.probe.rebuilds == 0);

    const auto outS = collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(outS.empty());
    CHECK(probeGuard.probe.rebuilds == 0);

    idx.invalidate();
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f).empty());
    CHECK(probeGuard.probe.rebuilds == 0);
  }

  // Dynamic-only index:
  // - After add()/invalidate(), first find() OR findStatic() triggers 1 rebuild (clearing dirty),
  //   subsequent find() and findStatic() calls trigger 0 rebuilds.
  // - del() removes directly from dynamic without setting dirty, and deleting to empty keeps dirty = false.
  {
    probeGuard.probe.rebuilds = 0;
    TestVob d0(world, 10.f, 20.f, 30.f, true);
    TestVob d1(world, 40.f, 50.f, 60.f, true);
    const uint64_t v0 = idx.version();
    idx.add(&d0);
    CHECK(idx.version() == v0 + 1);
    CHECK(SpaceIndexContract::dirty(idx));
    idx.add(&d1);
    CHECK(idx.version() == v0 + 2);
    CHECK(idx.size() == 2);
    CHECK(idx.hasObject(&d0) && idx.hasObject(&d1));
    CHECK(!idx.hasObject(nullptr));
    CHECK(SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::index(idx).empty());
    CHECK(SpaceIndexContract::indexSplits(idx).empty());
    CHECK(SpaceIndexContract::dynamic(idx).empty());
    CHECK(SpaceIndexContract::tombstones(idx) == 0);

    const auto s0 = collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(s0.empty());
    CHECK(probeGuard.probe.rebuilds == 1);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::index(idx).empty());
    CHECK(SpaceIndexContract::indexSplits(idx).empty());
    CHECK(SpaceIndexContract::dynamic(idx).size() == 2);

    const auto s1 = collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(s1.empty());
    CHECK(probeGuard.probe.rebuilds == 1);

    const auto a0 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(a0.size() == 2);
    CHECK(probeGuard.probe.rebuilds == 1);

    const auto a1 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(a1.size() == 2);
    CHECK(probeGuard.probe.rebuilds == 1);

    idx.invalidate();
    CHECK(idx.version() == v0 + 3);
    CHECK(SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::index(idx).empty());
    CHECK(SpaceIndexContract::indexSplits(idx).empty());
    CHECK(SpaceIndexContract::dynamic(idx).empty());

    const auto a2 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(a2.size() == 2);
    CHECK(probeGuard.probe.rebuilds == 2);
    CHECK(!SpaceIndexContract::dirty(idx));
    (void)collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(probeGuard.probe.rebuilds == 2);

    idx.del(&d0);
    CHECK(idx.version() == v0 + 4);
    CHECK(idx.size() == 1);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::dynamic(idx).size() == 1);
    const auto a3 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f);
    CHECK(a3.size() == 1 && a3[0] == &d1);
    CHECK(probeGuard.probe.rebuilds == 2);

    idx.del(&d1);
    CHECK(idx.size() == 0);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(SpaceIndexContract::dynamic(idx).empty());
    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f).empty());
    CHECK(probeGuard.probe.rebuilds == 2);
  }

  // Static & mixed: del(nullptr), del(missing), single tombstone del, repeated del, delete to empty.
  {
    idx.clear();
    CHECK(idx.size() == 0);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(SpaceIndexContract::index(idx).empty());
    CHECK(SpaceIndexContract::indexSplits(idx).empty());
    CHECK(SpaceIndexContract::dynamic(idx).empty());

    std::deque<TestVob> statics;
    for(size_t i = 0; i < 8; ++i)
      statics.emplace_back(world, float(i) * 50.f, 0.f, 0.f, false);
    TestVob d0(world, 200.f, 0.f, 0.f, true);
    TestVob d1(world, 250.f, 0.f, 0.f, true);
    for(auto& s : statics)
      idx.add(&s);
    idx.add(&d0);
    idx.add(&d1);

    probeGuard.probe.rebuilds = 0;
    const auto f0 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 1000.f);
    CHECK(f0.size() == 10);
    CHECK(probeGuard.probe.rebuilds == 1);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::index(idx).size() == 8);
    CHECK(SpaceIndexContract::indexSplits(idx).size() == 8);
    CHECK(SpaceIndexContract::dynamic(idx).size() == 2);
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    verifyKdTreeInvariant(idx);

    const auto f1 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 1000.f);
    CHECK(f1.size() == 10);
    CHECK(probeGuard.probe.rebuilds == 1);

    const auto fs0 = collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 1000.f);
    CHECK(fs0.size() == 8);
    CHECK(probeGuard.probe.rebuilds == 1);

    const uint64_t vBeforeNoops = idx.version();
    idx.del(nullptr);
    CHECK(idx.version() == vBeforeNoops);
    CHECK(idx.size() == 10);
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(!SpaceIndexContract::dirty(idx));

    TestVob missing(world, 50.f, 0.f, 0.f, false);
    idx.del(&missing);
    CHECK(idx.version() == vBeforeNoops);
    CHECK(idx.size() == 10);
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(!SpaceIndexContract::dirty(idx));
    (void)collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 1000.f);
    CHECK(probeGuard.probe.rebuilds == 1);

    // Single del() on 8-element static index (threshold = 2): tombstones without dirty or rebuild.
    idx.del(&statics[0]);
    CHECK(idx.version() == vBeforeNoops + 1);
    CHECK(idx.size() == 9);
    CHECK(!idx.hasObject(&statics[0]));
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 1);
    CHECK(SpaceIndexContract::index(idx).size() == 8);
    CHECK(SpaceIndexContract::indexSplits(idx).size() == 8);
    verifyKdTreeInvariant(idx);

    const auto fs1 = collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 1000.f);
    CHECK(fs1.size() == 7);
    CHECK(probeGuard.probe.rebuilds == 1);
    const auto f2 = collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 1000.f);
    CHECK(f2.size() == 9);
    CHECK(probeGuard.probe.rebuilds == 1);

    // Repeated del() on same pointer is a no-op.
    idx.del(&statics[0]);
    CHECK(idx.version() == vBeforeNoops + 1);
    CHECK(idx.size() == 9);
    CHECK(SpaceIndexContract::tombstones(idx) == 1);
    CHECK(!SpaceIndexContract::dirty(idx));

    // Delete remaining elements down to empty: dirty resets to false, 0 rebuilds on next find/findStatic.
    for(size_t i = 1; i < statics.size(); ++i)
      idx.del(&statics[i]);
    idx.del(&d0);
    idx.del(&d1);
    CHECK(idx.size() == 0);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(SpaceIndexContract::index(idx).empty());
    CHECK(SpaceIndexContract::indexSplits(idx).empty());
    CHECK(SpaceIndexContract::dynamic(idx).empty());
    verifyKdTreeInvariant(idx);

    const uint64_t rebuildsAtEmpty = probeGuard.probe.rebuilds;
    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 1000.f).empty());
    CHECK(collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 1000.f).empty());
    CHECK(probeGuard.probe.rebuilds == rebuildsAtEmpty);
  }

  // Compaction threshold: verify threshold - 1 stays clean (0 rebuilds), threshold triggers dirty (1 rebuild).
  for(size_t cnt : {size_t(1), size_t(4), size_t(5), size_t(8), size_t(9), size_t(12)}) {
    idx.clear();
    std::deque<TestVob> pool;
    for(size_t i = 0; i < cnt; ++i)
      pool.emplace_back(world, float(i) * 40.f, float((i * 7) % 11) * 10.f, float((i * 3) % 5) * 20.f, false);
    // Add 1 dynamic object so even when cnt == 1 is deleted, arr remains non-empty and dirty == true is observable.
    TestVob keepDyn(world, 5.f, 5.f, 5.f, true);
    for(auto& v : pool)
      idx.add(&v);
    idx.add(&keepDyn);

    probeGuard.probe.rebuilds = 0;
    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 2000.f).size() == cnt + 1);
    CHECK(probeGuard.probe.rebuilds == 1);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    verifyKdTreeInvariant(idx);

    const size_t threshold = (cnt + 3u) / 4u;
    for(size_t k = 0; k + 1 < threshold; ++k) {
      idx.del(&pool[k]);
      CHECK(!SpaceIndexContract::dirty(idx));
      CHECK(SpaceIndexContract::tombstones(idx) == k + 1);
      CHECK(SpaceIndexContract::index(idx).size() == cnt);
      verifyKdTreeInvariant(idx);
      }
    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 2000.f).size() == (cnt - (threshold - 1)) + 1);
    CHECK(collectOptimizedFindStatic(idx, {0.f, 0.f, 0.f}, 2000.f).size() == cnt - (threshold - 1));
    CHECK(probeGuard.probe.rebuilds == 1);

    idx.del(&pool[threshold - 1]);
    CHECK(SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(SpaceIndexContract::index(idx).empty());
    CHECK(SpaceIndexContract::indexSplits(idx).empty());
    CHECK(SpaceIndexContract::dynamic(idx).empty());
    verifyKdTreeInvariant(idx);

    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 2000.f).size() == (cnt - threshold) + 1);
    CHECK(probeGuard.probe.rebuilds == 2);
    CHECK(!SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);
    CHECK(SpaceIndexContract::index(idx).size() == cnt - threshold);
    CHECK(SpaceIndexContract::indexSplits(idx).size() == cnt - threshold);
    verifyKdTreeInvariant(idx);

    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 2000.f).size() == (cnt - threshold) + 1);
    CHECK(probeGuard.probe.rebuilds == 2);
    }

  // Deleting while already dirty stays dirty until empty, then clears dirty to false.
  {
    idx.clear();
    TestVob s0(world, 0.f, 0.f, 0.f, false);
    TestVob s1(world, 10.f, 0.f, 0.f, false);
    TestVob s2(world, 20.f, 0.f, 0.f, false);
    idx.add(&s0);
    idx.add(&s1);
    idx.add(&s2);
    CHECK(SpaceIndexContract::dirty(idx));

    idx.del(&s1);
    CHECK(idx.size() == 2);
    CHECK(SpaceIndexContract::dirty(idx));
    CHECK(SpaceIndexContract::tombstones(idx) == 0);

    idx.del(&s0);
    CHECK(idx.size() == 1);
    CHECK(SpaceIndexContract::dirty(idx));

    idx.del(&s2);
    CHECK(idx.size() == 0);
    CHECK(!SpaceIndexContract::dirty(idx));
    probeGuard.probe.rebuilds = 0;
    CHECK(collectOptimizedFind(idx, {0.f, 0.f, 0.f}, 500.f).empty());
    CHECK(probeGuard.probe.rebuilds == 0);
  }
  }

// 2. Exact multiset equivalence of find() and findStatic() across all required edge cases.
void testEquivalenceMatrix(World& world) {
  // 2a. Empty, 1 static, 1 dynamic, and small sizes cnt = 2..32 (static, dynamic, mixed).
  for(size_t cnt : {size_t(0), size_t(1), size_t(2), size_t(3), size_t(4), size_t(5), size_t(7), size_t(8),
                    size_t(15), size_t(16), size_t(31), size_t(32)}) {
    for(int mode = 0; mode < 3; ++mode) { // 0=static-only, 1=dynamic-only, 2=mixed
      std::deque<TestVob> storage;
      std::mt19937 rng(uint32_t(1000u + cnt * 13u + size_t(mode)));
      std::uniform_real_distribution<float> dist(-2500.f, 2500.f);
      for(size_t i = 0; i < cnt; ++i) {
        const bool isDyn = (mode == 1) || (mode == 2 && (i % 3u == 0u));
        storage.emplace_back(world, dist(rng), dist(rng), dist(rng), isDyn);
        }

      TestSpaceIndex baseIdx, optIdx;
      for(auto& v : storage) {
        baseIdx.add(&v);
        optIdx.add(&v);
        }

      const Tempest::Vec3 queries[] = {
        {0.f, 0.f, 0.f},
        {500.f, -300.f, 200.f},
        {-1800.f, 1200.f, -1500.f},
        };
      const float radii[] = {0.f, 0.1f, 500.f, 3000.f};
      for(const auto& qp : queries) {
        for(float R : radii)
          checkBothModesEqual(baseIdx, optIdx, qp, R, "small_cnt_matrix");
        }
      }
    }

  // 2b. Identical coordinates (all 24 static elements at same (x, y, z)) and shared single-axis coordinates.
  {
    std::deque<TestVob> storage;
    for(size_t i = 0; i < 24; ++i)
      storage.emplace_back(world, 123.f, 45.f, -67.f, false);

    TestSpaceIndex baseIdx, optIdx;
    for(auto& v : storage) {
      baseIdx.add(&v);
      optIdx.add(&v);
      }
    checkBothModesEqual(baseIdx, optIdx, {123.f, 45.f, -67.f}, 0.f, "identical_coords_hit");
    checkBothModesEqual(baseIdx, optIdx, {123.f, 45.f, -67.f}, -675.f, "identical_coords_point");
    checkBothModesEqual(baseIdx, optIdx, {2000.f, 45.f, -67.f}, 100.f, "identical_coords_miss");
  }

  for(int sharedAxis = 0; sharedAxis < 3; ++sharedAxis) {
    std::deque<TestVob> storage;
    for(size_t i = 0; i < 31; ++i) {
      const float a = float((int(i) - 15) * 90);
      const float b = float(((int(i) * 7) % 13 - 6) * 110);
      const float x = (sharedAxis == 0) ? 250.f : a;
      const float y = (sharedAxis == 1) ? 250.f : (sharedAxis == 0 ? a : b);
      const float z = (sharedAxis == 2) ? 250.f : b;
      storage.emplace_back(world, x, y, z, (i % 7u == 0u));
      }
    TestSpaceIndex baseIdx, optIdx;
    for(auto& v : storage) {
      baseIdx.add(&v);
      optIdx.add(&v);
      }
    checkBothModesEqual(baseIdx, optIdx, {250.f, 250.f, 250.f}, 0.f, "shared_axis_r0");
    checkBothModesEqual(baseIdx, optIdx, {250.f, 250.f, 250.f}, 500.f, "shared_axis_r500");
    checkBothModesEqual(baseIdx, optIdx, {0.f, 0.f, 0.f}, 3000.f, "shared_axis_r3000");
    }

  // 2c. Duplicate identical PlacedObject* pointers (`add(v); add(v); find(); del(v); find();`).
  {
    TestVob v0(world, 50.f, 60.f, 70.f, false);
    TestVob v1(world, 150.f, 60.f, 70.f, false);
    TestSpaceIndex baseIdx, optIdx;
    baseIdx.add(&v0); baseIdx.add(&v0); baseIdx.add(&v1);
    optIdx.add(&v0);  optIdx.add(&v0);  optIdx.add(&v1);

    CHECK(optIdx.size() == 3);
    CHECK(optIdx.hasObject(&v0));
    auto res2 = collectOptimizedFind(optIdx, {50.f, 60.f, 70.f}, 0.f);
    CHECK(res2.size() == 3);
    CHECK(std::count(res2.begin(), res2.end(), &v0) == 2);
    checkBothModesEqual(baseIdx, optIdx, {50.f, 60.f, 70.f}, 0.f, "duplicate_ptr_before_del");

    baseIdx.baselineDel(&v0);
    optIdx.del(&v0);
    CHECK(optIdx.size() == 2);
    CHECK(optIdx.hasObject(&v0));
    auto res1 = collectOptimizedFind(optIdx, {50.f, 60.f, 70.f}, 0.f);
    CHECK(res1.size() == 2);
    CHECK(std::count(res1.begin(), res1.end(), &v0) == 1);
    checkBothModesEqual(baseIdx, optIdx, {50.f, 60.f, 70.f}, 0.f, "duplicate_ptr_after_first_del");

    baseIdx.baselineDel(&v0);
    optIdx.del(&v0);
    CHECK(optIdx.size() == 1);
    CHECK(!optIdx.hasObject(&v0));
    checkBothModesEqual(baseIdx, optIdx, {50.f, 60.f, 70.f}, 0.f, "duplicate_ptr_after_second_del");

    // Non-compacting duplicate pointer test (cnt = 9, threshold = 3):
    // 1st and 2nd del(&dup0) stay clean with tombstones == 1 and 2; 3rd deletion compacts.
    TestVob dup0(world, 80.f, 90.f, 100.f, false);
    std::deque<TestVob> dupExtras;
    for(size_t i = 0; i < 7; ++i)
      dupExtras.emplace_back(world, 200.f + float(i) * 90.f, 90.f, 100.f, false);
    TestSpaceIndex dupBase, dupOpt;
    dupBase.add(&dup0); dupBase.add(&dup0);
    dupOpt.add(&dup0);  dupOpt.add(&dup0);
    for(auto& e : dupExtras) {
      dupBase.add(&e);
      dupOpt.add(&e);
      }
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 0.f, "dup_noncompact_init_r0");
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "dup_noncompact_init_all");

    dupBase.baselineDel(&dup0);
    dupOpt.del(&dup0);
    CHECK(dupOpt.size() == 8);
    CHECK(dupOpt.hasObject(&dup0));
    CHECK(!SpaceIndexContract::dirty(dupOpt));
    CHECK(SpaceIndexContract::tombstones(dupOpt) == 1);
    verifyKdTreeInvariant(dupOpt);
    auto dupRes1 = collectOptimizedFind(dupOpt, {80.f, 90.f, 100.f}, 0.f);
    CHECK(std::count(dupRes1.begin(), dupRes1.end(), &dup0) == 1);
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 0.f, "dup_noncompact_del1_r0");
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "dup_noncompact_del1_all");

    dupBase.baselineDel(&dup0);
    dupOpt.del(&dup0);
    CHECK(dupOpt.size() == 7);
    CHECK(!dupOpt.hasObject(&dup0));
    CHECK(!SpaceIndexContract::dirty(dupOpt));
    CHECK(SpaceIndexContract::tombstones(dupOpt) == 2);
    verifyKdTreeInvariant(dupOpt);
    auto dupRes2 = collectOptimizedFind(dupOpt, {80.f, 90.f, 100.f}, 0.f);
    CHECK(std::count(dupRes2.begin(), dupRes2.end(), &dup0) == 0);
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 0.f, "dup_noncompact_del2_r0");
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "dup_noncompact_del2_all");

    dupBase.baselineDel(&dupExtras[0]);
    dupOpt.del(&dupExtras[0]);
    CHECK(dupOpt.size() == 6);
    CHECK(SpaceIndexContract::dirty(dupOpt));
    CHECK(SpaceIndexContract::tombstones(dupOpt) == 0);
    verifyKdTreeInvariant(dupOpt);
    checkBothModesEqual(dupBase, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "dup_noncompact_del3_compacted");
    CHECK(!SpaceIndexContract::dirty(dupOpt));
    CHECK(SpaceIndexContract::index(dupOpt).size() == 6);
  }

  // 2d. Exact radius boundaries (`qR = double(R) + 675.0`, `quadLength <= qR*qR`, `pos.axis == p.axis +- qR`).
  {
    const Tempest::Vec3 qPos{100.f, 200.f, 300.f};
    std::deque<TestVob> storage;
    // R = 0.0f -> qR = 675.0, qR^2 = 455625.0 (exact in float & double).
    // Include median and subtree points right on +-qR across X/Y/Z and +/- 1 cm outside.
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z, false);                    // exact center
    storage.emplace_back(world, qPos.x - 675.f, qPos.y, qPos.z, false);            // X lower bound, included
    storage.emplace_back(world, qPos.x + 675.f, qPos.y, qPos.z, false);            // X upper bound, included
    storage.emplace_back(world, qPos.x - 675.f, qPos.y + 1.f, qPos.z, false);      // X plane hit, sphere miss
    storage.emplace_back(world, qPos.x + 676.f, qPos.y, qPos.z, false);            // X just outside
    storage.emplace_back(world, qPos.x, qPos.y - 675.f, qPos.z, false);            // Y lower bound, included
    storage.emplace_back(world, qPos.x, qPos.y + 675.f, qPos.z, false);            // Y upper bound, included
    storage.emplace_back(world, qPos.x, qPos.y + 675.f, qPos.z + 1.f, false);      // Y plane hit, sphere miss
    storage.emplace_back(world, qPos.x, qPos.y - 676.f, qPos.z, false);            // Y just outside
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z - 675.f, false);            // Z lower bound, included
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z + 675.f, false);            // Z upper bound, included
    storage.emplace_back(world, qPos.x + 1.f, qPos.y, qPos.z - 675.f, false);      // Z plane hit, sphere miss
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z + 676.f, false);            // Z just outside
    // R = 325.0f -> qR = 1000.0, 600^2 + 800^2 = 1000^2 exact.
    storage.emplace_back(world, qPos.x + 600.f, qPos.y + 800.f, qPos.z, false);
    storage.emplace_back(world, qPos.x - 600.f, qPos.y, qPos.z - 800.f, false);
    storage.emplace_back(world, qPos.x + 601.f, qPos.y + 800.f, qPos.z, false);
    // Distinct coordinates around center for R = -675.0f (qR = 0) and R = -700.0f (qR = -25).
    for(int i = 0; i < 16; ++i)
      storage.emplace_back(world, qPos.x + float(i * 41 - 310), qPos.y + float((i * 19) % 211 - 105),
                           qPos.z + float((i * 37) % 271 - 135), false);

    TestSpaceIndex baseIdx, optIdx;
    for(auto& v : storage) {
      baseIdx.add(&v);
      optIdx.add(&v);
      }

    for(float R : {0.0f, 0.1f, 325.0f, 500.0f, 3000.0f, -675.0f})
      checkBothModesEqual(baseIdx, optIdx, qPos, R, "radius_boundaries");

    // On strictly distinct coordinates, R = -700.0f (qR < 0) produces identical tree & empty result.
    std::deque<TestVob> distinct;
    for(int i = 0; i < 25; ++i)
      distinct.emplace_back(world, float(i * 17 - 200), float((i * 29) % 199 - 99), float((i * 43) % 251 - 125), false);
    TestSpaceIndex baseDist, optDist;
    for(auto& v : distinct) {
      baseDist.add(&v);
      optDist.add(&v);
      }
    checkBothModesEqual(baseDist, optDist, {0.f, 0.f, 0.f}, -700.0f, "radius_negative_qr_distinct");
    CHECK(collectOptimizedFind(optDist, {0.f, 0.f, 0.f}, -700.0f).empty());
  }

  // 2e. Interleaved add / del / invalidate / dynamic<->static transitions across repeated queries.
  {
    std::deque<TestVob> pool;
    std::mt19937 rng(0xBADC0FFE);
    std::uniform_real_distribution<float> dist(-2000.f, 2000.f);
    for(size_t i = 0; i < 128; ++i) {
      const float x = (i % 4u == 0u) ? 0.f : dist(rng);
      const float y = (i % 5u == 0u) ? 100.f : dist(rng);
      pool.emplace_back(world, x, y, dist(rng), (i % 6u == 0u));
      }

    TestSpaceIndex       baseIdx, optIdx;
    std::vector<PlacedObject*>    live;
    for(size_t i = 0; i < 48; ++i) {
      baseIdx.add(&pool[i]);
      optIdx.add(&pool[i]);
      live.push_back(&pool[i]);
      }

    size_t nextPool = 48;
    for(size_t step = 0; step < 40; ++step) {
      const Tempest::Vec3 qp{float((int(step) % 5 - 2) * 300), 100.f, float(((int(step) * 3) % 7 - 3) * 250)};
      const float         R = (step % 3u == 0u) ? 0.f : ((step % 3u == 1u) ? 600.f : 2500.f);
      checkBothModesEqual(baseIdx, optIdx, qp, R, "interleaved_pre");

      if(nextPool < pool.size()) {
        PlacedObject* added = &pool[nextPool++];
        baseIdx.add(added);
        optIdx.add(added);
        live.push_back(added);
        }

      if(!live.empty()) {
        size_t delIdx = 0;
        if((step % 3u) == 1u)
          delIdx = live.size() / 2u;
        else if((step % 3u) == 2u)
          delIdx = live.size() - 1u;
        PlacedObject* victim = live[delIdx];
        baseIdx.baselineDel(victim);
        optIdx.del(victim);
        live.erase(live.begin() + ptrdiff_t(delIdx));
        }

      if((step % 4u) == 0u && !live.empty()) {
        auto* tv = static_cast<TestVob*>(live[step % live.size()]);
        tv->dynamicFlag = !tv->dynamicFlag;
        baseIdx.invalidate();
        optIdx.invalidate();
        }

      checkBothModesEqual(baseIdx, optIdx, qp, R, "interleaved_post");
      }
  }

  // 2f. Multi-step deletion series (< 25% tombstones and >= 25% compaction) on 200+ static & mixed indices,
  //     explicitly deleting KD-tree root and internal pivots with queries after every step.
  for(int mode = 0; mode < 2; ++mode) { // 0=static-only, 1=mixed
    constexpr size_t N = 256;
    std::deque<TestVob> pool;
    std::mt19937 rng(0xD315E413u + uint32_t(mode));
    std::uniform_real_distribution<float> dist(-3000.f, 3000.f);
    for(size_t i = 0; i < N; ++i) {
      const bool isDyn = (mode == 1) && ((i % 5u) == 0u);
      const float x = (i % 8u == 0u) ? 0.f : dist(rng);
      const float y = (i % 9u == 0u) ? 120.f : dist(rng);
      pool.emplace_back(world, x, y, dist(rng), isDyn);
      }

    TestSpaceIndex baseIdx, optIdx;
    for(auto& v : pool) {
      baseIdx.add(&v);
      optIdx.add(&v);
      }
    checkBothModesEqual(baseIdx, optIdx, {0.f, 120.f, 0.f}, 1200.f, "del_series_init");

    const size_t initialStaticCount = SpaceIndexContract::index(optIdx).size();
    const size_t compactThreshold   = (initialStaticCount + 3u) / 4u;
    CHECK(initialStaticCount >= 200);

    const Tempest::Vec3 seriesQueries[] = {
      {0.f, 120.f, 0.f},
      {-1200.f, -500.f, 900.f},
      {1500.f, 400.f, -1100.f},
      };
    const float seriesRadii[] = {0.f, 650.f, 2200.f};

    std::vector<PlacedObject*> delQueue;
    {
      const auto& tree = SpaceIndexContract::index(optIdx);
      const size_t rootIdx  = tree.size() / 2u;
      const size_t leftIdx  = rootIdx / 2u;
      const size_t rightIdx = rootIdx + 1u + (tree.size() - rootIdx - 1u) / 2u;
      delQueue.push_back(tree[rootIdx]);
      delQueue.push_back(tree[leftIdx]);
      delQueue.push_back(tree[rightIdx]);
      std::unordered_set<PlacedObject*> seen(delQueue.begin(), delQueue.end());
      for(PlacedObject* v : tree) {
        if(delQueue.size() >= compactThreshold + 12u)
          break;
        if(seen.insert(v).second)
          delQueue.push_back(v);
        }
    }

    bool observedCompaction = false;
    for(size_t step = 0; step < delQueue.size(); ++step) {
      PlacedObject* victim = delQueue[step];
      baseIdx.baselineDel(victim);
      optIdx.del(victim);
      CHECK(optIdx.size() == baseIdx.size());
      CHECK(optIdx.version() == baseIdx.version());

      if(step + 1u < compactThreshold) {
        CHECK(!SpaceIndexContract::dirty(optIdx));
        CHECK(SpaceIndexContract::tombstones(optIdx) == step + 1u);
        } else if(step + 1u == compactThreshold) {
        CHECK(SpaceIndexContract::dirty(optIdx));
        CHECK(SpaceIndexContract::tombstones(optIdx) == 0);
        observedCompaction = true;
        }
      verifyKdTreeInvariant(optIdx);

      const auto& qp = seriesQueries[step % 3u];
      const float R  = seriesRadii[step % 3u];
      checkBothModesEqual(baseIdx, optIdx, qp, R, "del_series_step");
      }
    CHECK(observedCompaction);

    if(mode == 1) {
      // Also delete several dynamic elements directly from the built mixed index.
      size_t dynRemoved = 0;
      for(auto& v : pool) {
        if(v.isDynamic() && optIdx.hasObject(&v)) {
          baseIdx.baselineDel(&v);
          optIdx.del(&v);
          verifyKdTreeInvariant(optIdx);
          checkBothModesEqual(baseIdx, optIdx, {0.f, 120.f, 0.f}, 2500.f, "del_series_mixed_dyn");
          if(++dynRemoved >= 5u)
            break;
          }
        }
      CHECK(dynRemoved == 5u);
      }
  }

  // 2g. External position mutation on a static TestVob without invalidate(), followed by del() linear fallback.
  {
    std::deque<TestVob> pool;
    for(size_t i = 0; i < 64; ++i)
      pool.emplace_back(world, float(i * 75) - 2400.f, float((i * 19) % 13) * 30.f, float((i * 41) % 17) * 50.f, false);

    TestSpaceIndex baseIdx, optIdx;
    for(auto& v : pool) {
      baseIdx.add(&v);
      optIdx.add(&v);
      }
    checkBothModesEqual(baseIdx, optIdx, {0.f, 100.f, 0.f}, 1500.f, "external_pos_mutate_pre");

    TestVob* victim = &pool[27];
    victim->setPos(99999.f, -99999.f, 99999.f);
    baseIdx.baselineDel(victim);
    optIdx.del(victim);
    CHECK(optIdx.size() == 63);
    CHECK(!optIdx.hasObject(victim));
    CHECK(SpaceIndexContract::tombstones(optIdx) == 1);
    CHECK(!SpaceIndexContract::dirty(optIdx));
    verifyKdTreeInvariant(optIdx);
    checkBothModesEqual(baseIdx, optIdx, {0.f, 100.f, 0.f}, 1500.f, "external_pos_mutate_post");
    checkBothModesEqual(baseIdx, optIdx, {99999.f, -99999.f, 99999.f}, 500.f, "external_pos_mutate_far");
  }

  // 2h. Freed-PlacedObject* tombstone test: destroy deleted objects immediately while tombstoned
  //     (including KD-tree root pivot), then query and perform another del() traversing the tombstone.
  {
    constexpr size_t N = 16;
    std::vector<std::unique_ptr<TestVob>> storage;
    storage.reserve(N);
    for(size_t i = 0; i < N; ++i) {
      const float x = float(int(i) - 8) * 110.f;
      const float y = float(((i * 5u) % 7u)) * 45.f;
      const float z = float(int((i * 3u) % 9u) - 4) * 95.f;
      storage.push_back(std::make_unique<TestVob>(world, x, y, z, false));
      }

    TestSpaceIndex baseIdx, optIdx;
    for(const auto& up : storage) {
      baseIdx.add(up.get());
      optIdx.add(up.get());
      }
    checkBothModesEqual(baseIdx, optIdx, {0.f, 0.f, 0.f}, 2000.f, "freed_tombstone_init");

    auto destroyAndDelete = [&](PlacedObject* targetPtr) {
      baseIdx.baselineDel(targetPtr);
      optIdx.del(targetPtr);
      bool destroyed = false;
      for(auto& up : storage) {
        if(up.get() == targetPtr) {
          up.reset();
          destroyed = true;
          break;
          }
        }
      CHECK(destroyed);
      };

    const auto& tree = SpaceIndexContract::index(optIdx);
    CHECK(tree.size() == N);
    PlacedObject* const rootPtr   = tree[tree.size() / 2u];
    PlacedObject* const secondPtr = tree[3];
    PlacedObject* const thirdPtr  = tree[tree.size() - 2u];
    CHECK(rootPtr != secondPtr && rootPtr != thirdPtr && secondPtr != thirdPtr);

    destroyAndDelete(rootPtr);
    destroyAndDelete(secondPtr);
    CHECK(!SpaceIndexContract::dirty(optIdx));
    CHECK(SpaceIndexContract::tombstones(optIdx) == 2);
    verifyKdTreeInvariant(optIdx);
    checkBothModesEqual(baseIdx, optIdx, {0.f, 0.f, 0.f}, 2000.f, "freed_tombstone_query_all");
    checkBothModesEqual(baseIdx, optIdx, {200.f, 50.f, -100.f}, 600.f, "freed_tombstone_query_sub");

    // 3rd del() on a live object must traverse through the destroyed root pivot using indexSplits.
    destroyAndDelete(thirdPtr);
    CHECK(!SpaceIndexContract::dirty(optIdx));
    CHECK(SpaceIndexContract::tombstones(optIdx) == 3);
    verifyKdTreeInvariant(optIdx);
    checkBothModesEqual(baseIdx, optIdx, {0.f, 0.f, 0.f}, 2000.f, "freed_tombstone_after_3rd_del");
  }
  }

void checkExactV3Parity(TestSpaceIndex& v3Idx,
                        TestSpaceIndex& optIdx,
                        const Tempest::Vec3& p,
                        float R,
                        const char* label) {
  auto v3All  = filterBaselineDynamicOutputs(collectV3Find(v3Idx, p, R), p, R);
  auto optAll = collectOptimizedFind(optIdx, p, R);
  verifyKdTreeInvariant(v3Idx);
  verifyKdTreeInvariant(optIdx);
  CHECK(optIdx.size() == v3Idx.size());
  CHECK(optIdx.version() == v3Idx.version());
  CHECK(SpaceIndexContract::index(optIdx) == SpaceIndexContract::index(v3Idx));
  CHECK(SpaceIndexContract::indexSplits(optIdx) == SpaceIndexContract::indexSplits(v3Idx));
  CHECK(SpaceIndexContract::dynamic(optIdx) == SpaceIndexContract::dynamic(v3Idx));
  CHECK(SpaceIndexContract::tombstones(optIdx) == SpaceIndexContract::tombstones(v3Idx));
  CHECK(SpaceIndexContract::dirty(optIdx) == SpaceIndexContract::dirty(v3Idx));
  if(v3All != optAll) {
    std::fprintf(stderr, "Exact find order mismatch in %s: lhs=%zu rhs=%zu\n", label, v3All.size(), optAll.size());
    CHECK(false);
    }
  checkMultisetEqual(v3All, optAll, label);

  auto v3Static  = collectV3FindStatic(v3Idx, p, R);
  auto optStatic = collectOptimizedFindStatic(optIdx, p, R);
  verifyKdTreeInvariant(v3Idx);
  verifyKdTreeInvariant(optIdx);
  if(v3Static != optStatic) {
    std::fprintf(stderr, "Exact findStatic order mismatch in %s: lhs=%zu rhs=%zu\n",
                 label, v3Static.size(), optStatic.size());
    CHECK(false);
    }
  checkMultisetEqual(v3Static, optStatic, label);
  }

std::vector<PlacedObject*> extractStaticVobs(const std::vector<PlacedObject*>& arr) {
  std::vector<PlacedObject*> out;
  out.reserve(arr.size());
  for(PlacedObject* v : arr) {
    if(!v->isDynamic())
      out.push_back(v);
    }
  return out;
  }

uint64_t countNthRebuildComparisons(std::vector<PlacedObject*> staticVobs) {
  uint64_t cmp = 0;
  SpaceIndexContract::optimizedNthSubtreeInstrumented(staticVobs.data(), staticVobs.size(), 0, cmp);
  return cmp;
  }

uint64_t countBuildEntryRebuildComparisons(const std::vector<PlacedObject*>& staticVobs) {
  std::vector<SpaceIndexContract::BuildEntry> entries;
  entries.reserve(staticVobs.size());
  for(PlacedObject* v : staticVobs) {
    const Tempest::Vec3 pos = v->position();
    entries.push_back(SpaceIndexContract::BuildEntry{pos.x, pos.y, pos.z, v});
    }
  uint64_t cmp = 0;
  SpaceIndexContract::buildEntryNthSubtreeInstrumented(entries.data(), entries.size(), 0, cmp);
  return cmp;
  }

uint64_t expectedBuildAllocBytes(const std::vector<PlacedObject*>& arr) {
  for(size_t i = 0; i < arr.size(); ++i) {
    if(!arr[i]->isDynamic())
      return uint64_t(arr.size() - i) * uint64_t(sizeof(SpaceIndexContract::BuildEntry));
    }
  return 0;
  }

// 2i. Exact V3 vs BuildEntry structural/result/comparison parity & allocation invariants.
void testBuildEntryParityVsV3(World& world) {
  // 1) Empty (0) and small sizes cnt = 1..32 (static, dynamic, mixed).
  for(size_t cnt = 0; cnt <= 32; ++cnt) {
    for(int mode = 0; mode < 3; ++mode) { // 0=static-only, 1=dynamic-only, 2=mixed
      std::deque<TestVob> storage;
      std::mt19937 rng(uint32_t(2000u + cnt * 17u + size_t(mode)));
      std::uniform_real_distribution<float> dist(-2500.f, 2500.f);
      for(size_t i = 0; i < cnt; ++i) {
        const bool isDyn = (mode == 1) || (mode == 2 && (i % 3u == 0u));
        storage.emplace_back(world, dist(rng), dist(rng), dist(rng), isDyn);
        }

      TestSpaceIndex v3Idx, optIdx;
      for(auto& v : storage) {
        v3Idx.add(&v);
        optIdx.add(&v);
        }

      const Tempest::Vec3 queries[] = {
        {0.f, 0.f, 0.f},
        {500.f, -300.f, 200.f},
        {-1800.f, 1200.f, -1500.f},
        };
      const float radii[] = {0.f, 0.1f, 500.f, 3000.f};
      for(const auto& qp : queries) {
        for(float R : radii)
          checkExactV3Parity(v3Idx, optIdx, qp, R, "v3_small_cnt_matrix");
        }

      if(cnt == 32 && mode != 1) {
        const auto statics = extractStaticVobs(SpaceIndexContract::arr(optIdx));
        CHECK(countNthRebuildComparisons(statics) == countBuildEntryRebuildComparisons(statics));
        }
      }
    }

  // 2) Identical coordinates (24 static elements at same xyz) and shared single-axis coordinates.
  {
    std::deque<TestVob> storage;
    for(size_t i = 0; i < 24; ++i)
      storage.emplace_back(world, 123.f, 45.f, -67.f, false);

    TestSpaceIndex v3Idx, optIdx;
    for(auto& v : storage) {
      v3Idx.add(&v);
      optIdx.add(&v);
      }
    checkExactV3Parity(v3Idx, optIdx, {123.f, 45.f, -67.f}, 0.f, "v3_identical_coords_hit");
    checkExactV3Parity(v3Idx, optIdx, {123.f, 45.f, -67.f}, -675.f, "v3_identical_coords_point");
    checkExactV3Parity(v3Idx, optIdx, {2000.f, 45.f, -67.f}, 100.f, "v3_identical_coords_miss");
  }

  for(int sharedAxis = 0; sharedAxis < 3; ++sharedAxis) {
    std::deque<TestVob> storage;
    for(size_t i = 0; i < 31; ++i) {
      const float a = float((int(i) - 15) * 90);
      const float b = float(((int(i) * 7) % 13 - 6) * 110);
      const float x = (sharedAxis == 0) ? 250.f : a;
      const float y = (sharedAxis == 1) ? 250.f : (sharedAxis == 0 ? a : b);
      const float z = (sharedAxis == 2) ? 250.f : b;
      storage.emplace_back(world, x, y, z, (i % 7u == 0u));
      }
    TestSpaceIndex v3Idx, optIdx;
    for(auto& v : storage) {
      v3Idx.add(&v);
      optIdx.add(&v);
      }
    checkExactV3Parity(v3Idx, optIdx, {250.f, 250.f, 250.f}, 0.f, "v3_shared_axis_r0");
    checkExactV3Parity(v3Idx, optIdx, {250.f, 250.f, 250.f}, 500.f, "v3_shared_axis_r500");
    checkExactV3Parity(v3Idx, optIdx, {0.f, 0.f, 0.f}, 3000.f, "v3_shared_axis_r3000");
    }

  // 3) Duplicate PlacedObject* pointers + del().
  {
    TestVob v0(world, 50.f, 60.f, 70.f, false);
    TestVob v1(world, 150.f, 60.f, 70.f, false);
    TestSpaceIndex v3Idx, optIdx;
    v3Idx.add(&v0); v3Idx.add(&v0); v3Idx.add(&v1);
    optIdx.add(&v0); optIdx.add(&v0); optIdx.add(&v1);
    checkExactV3Parity(v3Idx, optIdx, {50.f, 60.f, 70.f}, 0.f, "v3_dup_before_del");

    v3Idx.del(&v0);
    optIdx.del(&v0);
    checkExactV3Parity(v3Idx, optIdx, {50.f, 60.f, 70.f}, 0.f, "v3_dup_after_first_del");

    v3Idx.del(&v0);
    optIdx.del(&v0);
    checkExactV3Parity(v3Idx, optIdx, {50.f, 60.f, 70.f}, 0.f, "v3_dup_after_second_del");

    TestVob dup0(world, 80.f, 90.f, 100.f, false);
    std::deque<TestVob> dupExtras;
    for(size_t i = 0; i < 7; ++i)
      dupExtras.emplace_back(world, 200.f + float(i) * 90.f, 90.f, 100.f, false);
    TestSpaceIndex dupV3, dupOpt;
    dupV3.add(&dup0);  dupV3.add(&dup0);
    dupOpt.add(&dup0); dupOpt.add(&dup0);
    for(auto& e : dupExtras) {
      dupV3.add(&e);
      dupOpt.add(&e);
      }
    checkExactV3Parity(dupV3, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "v3_dup_noncompact_init");

    dupV3.del(&dup0);
    dupOpt.del(&dup0);
    checkExactV3Parity(dupV3, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "v3_dup_noncompact_del1");

    dupV3.del(&dup0);
    dupOpt.del(&dup0);
    checkExactV3Parity(dupV3, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "v3_dup_noncompact_del2");

    dupV3.del(&dupExtras[0]);
    dupOpt.del(&dupExtras[0]);
    checkExactV3Parity(dupV3, dupOpt, {80.f, 90.f, 100.f}, 2000.f, "v3_dup_noncompact_del3_compacted");
  }

  // 4) Radius boundaries (qR = double(R) + 675.0).
  {
    const Tempest::Vec3 qPos{100.f, 200.f, 300.f};
    std::deque<TestVob> storage;
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z, false);
    storage.emplace_back(world, qPos.x - 675.f, qPos.y, qPos.z, false);
    storage.emplace_back(world, qPos.x + 675.f, qPos.y, qPos.z, false);
    storage.emplace_back(world, qPos.x - 675.f, qPos.y + 1.f, qPos.z, false);
    storage.emplace_back(world, qPos.x + 676.f, qPos.y, qPos.z, false);
    storage.emplace_back(world, qPos.x, qPos.y - 675.f, qPos.z, false);
    storage.emplace_back(world, qPos.x, qPos.y + 675.f, qPos.z, false);
    storage.emplace_back(world, qPos.x, qPos.y + 675.f, qPos.z + 1.f, false);
    storage.emplace_back(world, qPos.x, qPos.y - 676.f, qPos.z, false);
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z - 675.f, false);
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z + 675.f, false);
    storage.emplace_back(world, qPos.x + 1.f, qPos.y, qPos.z - 675.f, false);
    storage.emplace_back(world, qPos.x, qPos.y, qPos.z + 676.f, false);
    storage.emplace_back(world, qPos.x + 600.f, qPos.y + 800.f, qPos.z, false);
    storage.emplace_back(world, qPos.x - 600.f, qPos.y, qPos.z - 800.f, false);
    storage.emplace_back(world, qPos.x + 601.f, qPos.y + 800.f, qPos.z, false);
    for(int i = 0; i < 16; ++i)
      storage.emplace_back(world, qPos.x + float(i * 41 - 310), qPos.y + float((i * 19) % 211 - 105),
                           qPos.z + float((i * 37) % 271 - 135), false);

    TestSpaceIndex v3Idx, optIdx;
    for(auto& v : storage) {
      v3Idx.add(&v);
      optIdx.add(&v);
      }
    for(float R : {0.0f, 0.1f, 325.0f, 500.0f, 3000.0f, -675.0f, -700.0f})
      checkExactV3Parity(v3Idx, optIdx, qPos, R, "v3_radius_boundaries");
  }

  // 5) Tombstone series + 25% compaction + root/pivot deletions, plus del() while dirty.
  for(int mode = 0; mode < 2; ++mode) { // 0=static-only, 1=mixed
    constexpr size_t N = 256;
    std::deque<TestVob> pool;
    std::mt19937 rng(0xE315E413u + uint32_t(mode));
    std::uniform_real_distribution<float> dist(-3000.f, 3000.f);
    for(size_t i = 0; i < N; ++i) {
      const bool isDyn = (mode == 1) && ((i % 5u) == 0u);
      const float x = (i % 8u == 0u) ? 0.f : dist(rng);
      const float y = (i % 9u == 0u) ? 120.f : dist(rng);
      pool.emplace_back(world, x, y, dist(rng), isDyn);
      }

    TestSpaceIndex v3Idx, optIdx;
    for(auto& v : pool) {
      v3Idx.add(&v);
      optIdx.add(&v);
      }
    checkExactV3Parity(v3Idx, optIdx, {0.f, 120.f, 0.f}, 1200.f, "v3_del_series_init");

    const size_t initialStaticCount = SpaceIndexContract::index(optIdx).size();
    const size_t compactThreshold   = (initialStaticCount + 3u) / 4u;
    std::vector<PlacedObject*> delQueue;
    {
      const auto& tree     = SpaceIndexContract::index(optIdx);
      const size_t rootIdx = tree.size() / 2u;
      const size_t leftIdx = rootIdx / 2u;
      const size_t rightIdx = rootIdx + 1u + (tree.size() - rootIdx - 1u) / 2u;
      delQueue.push_back(tree[rootIdx]);
      delQueue.push_back(tree[leftIdx]);
      delQueue.push_back(tree[rightIdx]);
      std::unordered_set<PlacedObject*> seen(delQueue.begin(), delQueue.end());
      for(PlacedObject* v : tree) {
        if(delQueue.size() >= compactThreshold + 12u)
          break;
        if(seen.insert(v).second)
          delQueue.push_back(v);
        }
    }

    const Tempest::Vec3 seriesQueries[] = {
      {0.f, 120.f, 0.f},
      {-1200.f, -500.f, 900.f},
      {1500.f, 400.f, -1100.f},
      };
    const float seriesRadii[] = {0.f, 650.f, 2200.f};

    for(size_t step = 0; step < delQueue.size(); ++step) {
      PlacedObject* victim = delQueue[step];
      v3Idx.del(victim);
      optIdx.del(victim);
      checkExactV3Parity(v3Idx, optIdx, seriesQueries[step % 3u], seriesRadii[step % 3u], "v3_del_series_step");
      }
    }

  {
    // del() while dirty (after add, after invalidate, and down to empty).
    std::deque<TestVob> pool;
    for(size_t i = 0; i < 16; ++i)
      pool.emplace_back(world, float(i) * 55.f - 400.f, float((i * 7) % 13) * 20.f, float((i * 3) % 5) * 40.f,
                        (i % 4u) == 0u);
    TestSpaceIndex v3Idx, optIdx;
    for(auto& v : pool) {
      v3Idx.add(&v);
      optIdx.add(&v);
      }
    for(size_t i : {size_t(0), size_t(3), size_t(8), size_t(15)}) {
      v3Idx.del(&pool[i]);
      optIdx.del(&pool[i]);
      }
    CHECK(SpaceIndexContract::dirty(optIdx));
    checkExactV3Parity(v3Idx, optIdx, {0.f, 50.f, 50.f}, 800.f, "v3_del_while_dirty_after_add");

    v3Idx.invalidate();
    optIdx.invalidate();
    v3Idx.del(&pool[1]);
    optIdx.del(&pool[1]);
    v3Idx.del(&pool[4]);
    optIdx.del(&pool[4]);
    CHECK(SpaceIndexContract::dirty(optIdx));
    checkExactV3Parity(v3Idx, optIdx, {0.f, 50.f, 50.f}, 800.f, "v3_del_while_dirty_after_invalidate");

    v3Idx.invalidate();
    optIdx.invalidate();
    for(auto& v : pool) {
      v3Idx.del(&v);
      optIdx.del(&v);
      }
    CHECK(!SpaceIndexContract::dirty(optIdx));
    checkExactV3Parity(v3Idx, optIdx, {0.f, 50.f, 50.f}, 800.f, "v3_del_while_dirty_to_empty");
  }

  // 6) 1k / 10k static, mixed, and all-dynamic exact parity + comparison-count parity.
  for(size_t n : {size_t(1000), size_t(10000)}) {
    for(int mode = 0; mode < 3; ++mode) { // 0=static, 1=mixed, 2=all_dynamic
      std::deque<TestVob> vobs;
      std::mt19937 rng(0xB01D0000u + uint32_t(n) + uint32_t(mode));
      std::uniform_real_distribution<float> xzDist(-5000.f, 5000.f);
      std::uniform_real_distribution<float> yDist(-200.f, 200.f);
      for(size_t i = 0; i < n; ++i) {
        const bool dyn = (mode == 2) || (mode == 1 && (i % 10u == 0u));
        vobs.emplace_back(world, xzDist(rng), yDist(rng), xzDist(rng), dyn);
        }

      TestSpaceIndex v3Idx, optIdx;
      for(auto& v : vobs) {
        v3Idx.add(&v);
        optIdx.add(&v);
        }
      checkExactV3Parity(v3Idx, optIdx, {0.f, 120.f, 0.f}, 1500.f, "v3_large_init_center");
      checkExactV3Parity(v3Idx, optIdx, {-2000.f, 0.f, 2000.f}, 800.f, "v3_large_init_corner");

      if(mode != 2) {
        const auto statics = extractStaticVobs(SpaceIndexContract::arr(optIdx));
        CHECK(countNthRebuildComparisons(statics) == countBuildEntryRebuildComparisons(statics));

        v3Idx.invalidate();
        optIdx.invalidate();
        checkExactV3Parity(v3Idx, optIdx, {0.f, 120.f, 0.f}, 1500.f, "v3_large_invalidate");

        TestVob extra(world, 75.f, 120.f, -150.f, false);
        v3Idx.add(&extra);
        optIdx.add(&extra);
        checkExactV3Parity(v3Idx, optIdx, {0.f, 120.f, 0.f}, 1500.f, "v3_large_add");

        const size_t kCompact = (SpaceIndexContract::index(optIdx).size() + 3u) / 4u;
        const std::vector<PlacedObject*> targets(statics.begin(), statics.begin() + ptrdiff_t(std::min(kCompact, statics.size())));
        for(PlacedObject* v : targets) {
          v3Idx.del(v);
          optIdx.del(v);
          }
        checkExactV3Parity(v3Idx, optIdx, {0.f, 120.f, 0.f}, 1500.f, "v3_large_compact");
        }
      }
    }

  // 7) Allocation invariants (empty, all-dynamic, static, mixed, and 3-arg buildIndex).
  {
    size_t          visitCount = 0;
    auto            countCb    = [](const void* ctx, PlacedObject*) {
      auto* c = const_cast<size_t*>(reinterpret_cast<const size_t*>(ctx));
      ++(*c);
      };

    // Empty index: 0 allocs and 0 capacity on index/indexSplits.
    TestSpaceIndex emptyIdx;
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      SpaceIndexContract::buildIndex(emptyIdx);
    }
    CHECK(allocCnt == 0 && allocByt == 0);
    CHECK(SpaceIndexContract::index(emptyIdx).capacity() == 0);
    CHECK(SpaceIndexContract::indexSplits(emptyIdx).capacity() == 0);

    // All-dynamic index: 0 capacity on index/indexSplits, 0 allocs after warming dynamic.
    for(size_t dynN : {size_t(32), size_t(1000)}) {
      std::deque<TestVob> dynVobs;
      for(size_t i = 0; i < dynN; ++i)
        dynVobs.emplace_back(world, float(i) * 10.f, 0.f, 0.f, true);
      TestSpaceIndex dynIdx;
      for(auto& v : dynVobs)
        dynIdx.add(&v);
      SpaceIndexContract::buildIndex(dynIdx);
      CHECK(SpaceIndexContract::index(dynIdx).capacity() == 0);
      CHECK(SpaceIndexContract::indexSplits(dynIdx).capacity() == 0);
      CHECK(SpaceIndexContract::dynamic(dynIdx).size() == dynN);

      dynIdx.invalidate();
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        SpaceIndexContract::buildIndex(dynIdx);
      }
      CHECK(allocCnt == 0 && allocByt == 0);
      CHECK(SpaceIndexContract::index(dynIdx).capacity() == 0);
      CHECK(SpaceIndexContract::indexSplits(dynIdx).capacity() == 0);

      dynIdx.invalidate();
      visitCount = 0;
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        SpaceIndexContract::find(dynIdx, {0.f, 0.f, 0.f}, 5000.f, &visitCount, countCb);
      }
      CHECK(allocCnt == 0 && allocByt == 0);
      const size_t expectedVisits = (dynN == 32) ? 32u : 568u;
      CHECK(visitCount == expectedVisits);
      }

    // Warmed static: exactly 1 allocation of N * sizeof(BuildEntry).
    for(size_t stN : {size_t(1), size_t(32), size_t(1000)}) {
      std::deque<TestVob> stVobs;
      for(size_t i = 0; i < stN; ++i)
        stVobs.emplace_back(world, float(i) * 15.f, float(i % 7u), float(i % 5u), false);
      TestSpaceIndex stIdx;
      for(auto& v : stVobs)
        stIdx.add(&v);
      SpaceIndexContract::buildIndex(stIdx);
      CHECK(SpaceIndexContract::index(stIdx).capacity() == stN);
      CHECK(SpaceIndexContract::indexSplits(stIdx).capacity() == stN);

      stIdx.invalidate();
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        SpaceIndexContract::buildIndex(stIdx);
      }
      CHECK(allocCnt == 1);
      CHECK(allocByt == uint64_t(stN) * uint64_t(sizeof(SpaceIndexContract::BuildEntry)));

      auto& tree = SpaceIndexContract::index(stIdx);
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        SpaceIndexContract::buildIndex(stIdx, tree.data(), tree.size(), 0);
      }
      CHECK(allocCnt == 0 && allocByt == 0);
      }

    // Warmed mixed (both firstStaticIdx == 0 and firstStaticIdx > 0): 1 alloc in [staticCount, arr.size()] * sizeof(BuildEntry).
    for(size_t leadDyn : {size_t(0), size_t(5)}) {
      constexpr size_t mxN = 32;
      std::deque<TestVob> mxVobs;
      size_t staticCount = 0;
      for(size_t i = 0; i < mxN; ++i) {
        const bool isDyn = (i < leadDyn) || ((i >= leadDyn) && ((i % 4u) == 3u));
        if(!isDyn)
          ++staticCount;
        mxVobs.emplace_back(world, float(i) * 20.f, float(i % 5u), 0.f, isDyn);
        }
      TestSpaceIndex mxIdx;
      for(auto& v : mxVobs)
        mxIdx.add(&v);
      SpaceIndexContract::buildIndex(mxIdx);
      CHECK(SpaceIndexContract::index(mxIdx).capacity() == staticCount);
      CHECK(SpaceIndexContract::indexSplits(mxIdx).capacity() == staticCount);

      mxIdx.invalidate();
      {
        ScopedAllocCounter ac(allocCnt, allocByt);
        SpaceIndexContract::buildIndex(mxIdx);
      }
      CHECK(allocCnt == 1);
      CHECK(allocByt >= uint64_t(staticCount) * uint64_t(sizeof(SpaceIndexContract::BuildEntry)));
      CHECK(allocByt <= uint64_t(mxIdx.size()) * uint64_t(sizeof(SpaceIndexContract::BuildEntry)));
      CHECK(allocByt == expectedBuildAllocBytes(SpaceIndexContract::arr(mxIdx)));
      }
  }
  }

template<class T>
std::vector<T*> baselineOrderInRadius(const std::vector<T*>& objects, const Tempest::Vec3& p, float R) {
  TestSpaceIndex tmp;
  for(T* obj : objects)
    tmp.add(obj);
  std::vector<T*> out;
  tmp.baselineFind(p, R, [&](PlacedObject& v) { out.push_back(static_cast<T*>(&v)); });
  return out;
  }

// 3a. Consumer-level checks on non-tied unambiguous datasets.
void testConsumersNonTied(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  hero->setPosition(0.f, 100.f, 0.f);
  hero->setDirection(0.f);
  hero->updateTransform();

  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  // The bridge must distinguish identical positions without binding future
  // interactions to a stale proxy or to whichever chest is enumerated first.
  {
    uint32_t first=0;
    while(world->mobsiById(first)) ++first;
    for(uint32_t n=0;n<3;++n) {
      world->addPlacement(WorldFixture::makeMob(*world,901+n,"",n==2 ? 9500.f : 9000.f,0.f,0.f,true),true);
      }
    auto* a=world->mobsiById(first);
    auto* b=world->mobsiById(first+1);
    CHECK(a && b);
    if(!a || !b) return;
    const auto left=NpcChests::id(*a), right=NpcChests::id(*b);
    CHECK(left!=right && NpcChests::find(*world,"MOB_9000_0_0")==nullptr);
    const auto focus=Focus(*a);
    auto pose=a->localTransform();
    pose.set(3,0,11000.f);
    a->setLocalTransform(pose);
    CHECK(NpcChests::find(*world,left)==a && NpcChests::find(*world,right)==b);
    CHECK(NpcChests::find(*world,"MOB_9000_0_0")==nullptr && world->validateFocus(focus).interactive==a);
    auto* unique=NpcChests::find(*world,"MOB_9500_0_0");
    CHECK(unique!=nullptr);
    if(unique) unique->setLocalTransform(pose);
    CHECK(NpcChests::find(*world,"MOB_9500_0_0")==unique);
    InteractionIndex index;
    index.rebuild({{a->entityId(),a->position(),10.f},{b->entityId(),b->position(),10.f}});
    auto query=[&] {
      std::vector<modkit::EntityId> matches;
      index.find(a->position(),1.f,[&](auto id){ matches.push_back(id); });
      return matches;
      };
    CHECK(query()==std::vector<modkit::EntityId>{a->entityId()});
    index.invalidate();
    CHECK(query().empty());
    index.rebuild({{b->entityId(),b->position(),10.f}});
    CHECK(query().empty());
    index.rebuild({{a->entityId(),a->position(),10.f}});
    CHECK(query()==std::vector<modkit::EntityId>{a->entityId()});
  }

  // 1) Interactive focus (`World::findFocus` / `World::findInteractive`) & `availableMob`.
  {
    std::vector<Interactive*> mobs;
    uint32_t mobIdx = 0;
    while(world->mobsiById(mobIdx) != nullptr)
      ++mobIdx;
    for(size_t i = 0; i < 16; ++i) {
      const float x = 70.f + float(i) * 18.f; // closest = 70.f (< 100 and < 350)
      const float z = (i == 0) ? 0.f : float((i % 2 == 0) ? 12.f : -12.f);
      world->addPlacement(WorldFixture::makeMob(*world,uint32_t(100 + i), "empty_game:test_anvil", x, 100.f, z), true);
      Interactive* mob = world->mobsiById(mobIdx++);
      CHECK(mob != nullptr);
      if(mob != nullptr)
        mobs.push_back(mob);
      }
    CHECK(world->mobsiById(mobIdx) == nullptr);
    CHECK(mobs.size() == 16);
    if(mobs.size() == 16) {
      const Focus f = world->findFocus(*hero, Focus());
      CHECK(f.interactive == mobs[0]);
      // Def retention.
      const Focus fDef = world->findFocus(*hero, Focus(*mobs[1]));
      CHECK(fDef.interactive == mobs[1]);
      CHECK(world->findInteractive(*hero) == mobs[0]);
      CHECK(world->availableMob(*hero, "BSANVIL") == mobs[0]);

      // Reserve mobs[0] via another NPC -> availableMob must pick mobs[1].
      Npc* other = world->addNpc(size_t(hero->instanceSymbol()), Tempest::Vec3{0.f, 100.f, -200.f});
      CHECK(other != nullptr);
      if(other != nullptr) {
        world->mobReservations().reserve(*other, *mobs[0]);
        CHECK(world->availableMob(*hero, "BSANVIL") == mobs[1]);
        world->mobReservations().release(*other);
        }
      }
  }

  // 2) Item focus (`World::findFocus`), `detectItem`, `enableCharacterItems`, and `wakeItems` (within budget).
  {
    // Move hero away from the interactives placed near (0, 100, 0).
    const Tempest::Vec3 zoneCenter{2500.f, 100.f, 2500.f};
    hero->setPosition(zoneCenter);
    hero->setDirection(0.f);
    hero->updateTransform();

    std::vector<Item*> focusItems;
    for(size_t i = 0; i < 16; ++i) {
      const float x = zoneCenter.x + 60.f + float(i) * 16.f;
      Item* it = world->addItem((i % 2 == 0) ? bladeSym : herbSym, Tempest::Vec3{x, 100.f, zoneCenter.z});
      CHECK(it != nullptr);
      if(it != nullptr)
        focusItems.push_back(it);
      }
    CHECK(focusItems.size() == 16);
    if(focusItems.size() == 16) {
      const Focus f = world->findFocus(*hero, Focus());
      CHECK(f.item == focusItems[0]);
      const Focus fDef = world->findFocus(*hero, Focus(*focusItems[2]));
      CHECK(fDef.item == focusItems[2]);
      }

    // Add 1 dynamic item + 4 out-of-range static items + 4 placed items for detectItem / enableCharacterItems.
    Tempest::Matrix4x4 dynMat = Tempest::Matrix4x4::mkIdentity();
    dynMat.translate(zoneCenter.x + 120.f, 100.f, zoneCenter.z + 20.f);
    Item* dynIt = world->addItemDyn(bladeSym, dynMat, size_t(-1));
    CHECK(dynIt != nullptr && dynIt->isDynamic());

    std::vector<Item*> placedNear;
    for(size_t i = 0; i < 4; ++i) {
      Item* pit = placeItem(*world,uint32_t(500 + i), "empty_game:traveler_blade",
                                           zoneCenter.x + 80.f + float(i) * 20.f, 100.f, zoneCenter.z + 40.f);
      CHECK(pit != nullptr);
      if(pit != nullptr)
        placedNear.push_back(pit);
      }
    std::vector<Item*> farItems;
    for(size_t i = 0; i < 4; ++i) {
      Item* fit = world->addItem(herbSym, Tempest::Vec3{zoneCenter.x + 1200.f + float(i) * 30.f, 100.f, zoneCenter.z});
      CHECK(fit != nullptr);
      if(fit != nullptr)
        farItems.push_back(fit);
      }

    std::vector<Item*> allZoneItems = focusItems;
    if(dynIt != nullptr)
      allZoneItems.push_back(dynIt);
    allZoneItems.insert(allZoneItems.end(), placedNear.begin(), placedNear.end());
    allZoneItems.insert(allZoneItems.end(), farItems.begin(), farItems.end());

    // detectItem multiset parity against baselineBuildIndex.
    constexpr float detectR = 400.f;
    std::vector<Item*> liveDetected;
    world->detectItem(zoneCenter, detectR, [&](Item& it) { liveDetected.push_back(&it); });
    std::vector<Item*> baseDetected;
    for(Item* it : baselineOrderInRadius(allZoneItems, zoneCenter, detectR)) {
      if((it->position() - zoneCenter).quadLength() < detectR * detectR)
        baseDetected.push_back(it);
      }
    checkMultisetEqual(baseDetected, liveDetected, "non_tied_detectItem");

    // enableCharacterItems(skipPlaced = true) enables only non-placed items in range; skipPlaced = false enables placed too.
    world->enableCharacterItems(zoneCenter, detectR, true);
    for(Item* it : focusItems)
      CHECK(it->isDynamic());
    for(Item* it : placedNear)
      CHECK(!it->isDynamic());
    for(Item* it : farItems)
      CHECK(!it->isDynamic());

    world->enableCharacterItems(zoneCenter, detectR, false);
    for(Item* it : placedNear)
      CHECK(it->isDynamic());
    for(Item* it : farItems)
      CHECK(!it->isDynamic());

    // wakeItems within budget (count = 6 <= budget = 8).
    const Tempest::Vec3 wakeCenter{-2500.f, 100.f, -2500.f};
    std::vector<Item*>  wakePool;
    for(size_t i = 0; i < 6; ++i) {
      Item* wi = world->addItem(bladeSym, Tempest::Vec3{wakeCenter.x + float(i) * 35.f, 100.f, wakeCenter.z});
      CHECK(wi != nullptr && !wi->isDynamic());
      if(wi != nullptr)
        wakePool.push_back(wi);
      }
    std::vector<Item*> wakeOutside;
    for(size_t i = 0; i < 4; ++i) {
      Item* wo = world->addItem(herbSym, Tempest::Vec3{wakeCenter.x + 800.f + float(i) * 35.f, 100.f, wakeCenter.z});
      CHECK(wo != nullptr && !wo->isDynamic());
      if(wo != nullptr)
        wakeOutside.push_back(wo);
      }
    const Tempest::Vec3 wMin = wakeCenter - Tempest::Vec3{250.f, 20.f, 250.f};
    const Tempest::Vec3 wMax = wakeCenter + Tempest::Vec3{250.f, 20.f, 250.f};
    const size_t        created = world->wakeItems(wMin, wMax, {}, 8);
    CHECK(created == 6);
    for(Item* wi : wakePool)
      CHECK(wi->isDynamic());
    for(Item* wo : wakeOutside)
      CHECK(!wo->isDynamic());
  }

  // 3) takeItem() / removeItem() updates focus to next nearest item, increments itemsVersion(),
  //    and leaves mobsiCount()/mobsi() intact.
  {
    std::vector<Interactive*> mobsiBefore;
    for(uint32_t id = 0;; ++id) {
      Interactive* m = world->mobsiById(id);
      if(m == nullptr)
        break;
      mobsiBefore.push_back(m);
      }

    const Tempest::Vec3 delZone{6000.f, 100.f, 6000.f};
    hero->setPosition(delZone);
    hero->setDirection(0.f);
    hero->updateTransform();

    std::vector<Item*> delItems;
    for(size_t i = 0; i < 12; ++i) {
      const float x = delZone.x + 60.f + float(i) * 20.f;
      Item* it = world->addItem((i % 2 == 0) ? bladeSym : herbSym, Tempest::Vec3{x, 100.f, delZone.z});
      CHECK(it != nullptr);
      if(it != nullptr)
        delItems.push_back(it);
      }
    // Add extra static items nearby (outside focus range) so single/double del stays below 25% compaction.
    for(size_t i = 0; i < 16; ++i) {
      Item* extra = world->addItem(herbSym, Tempest::Vec3{delZone.x + 900.f + float(i) * 20.f, 100.f, delZone.z});
      CHECK(extra != nullptr);
      }
    CHECK(delItems.size() == 12);
    if(delItems.size() == 12) {
      CHECK(world->findFocus(*hero, Focus()).item == delItems[0]);
      const uint64_t ver0 = world->itemsVersion();

      std::unique_ptr<Item> taken0 = world->takeItem(*delItems[0]);
      CHECK(taken0 != nullptr);
      CHECK(world->itemsVersion() == ver0 + 1);
      CHECK(world->findFocus(*hero, Focus()).item == delItems[1]);

      world->removeItem(*delItems[1]);
      CHECK(world->itemsVersion() == ver0 + 2);
      CHECK(world->findFocus(*hero, Focus()).item == delItems[2]);

      std::vector<Item*> detectedAfterDel;
      world->detectItem(delZone, 350.f, [&](Item& it) { detectedAfterDel.push_back(&it); });
      std::vector<Item*> expectedAfterDel(delItems.begin() + 2, delItems.end());
      checkMultisetEqual(expectedAfterDel, detectedAfterDel, "non_tied_post_del_detectItem");
      }

    for(uint32_t id = 0; id < uint32_t(mobsiBefore.size()); ++id) {
      CHECK(world->mobsiById(id) == mobsiBefore[id]);
      CHECK(world->mobsiId(mobsiBefore[id]) == id);
      }
    CHECK(world->mobsiById(uint32_t(mobsiBefore.size())) == nullptr);
  }
  }

// 3b. Consumer-level audit on tied / callback-order-sensitive datasets (recorded, NOT silenced).
void testConsumersTiedAudit(Gothic& gothic) {
  // 1) 24 static Items of different classes at identical (x, y, z): detectItem set parity + findItem/wld_detectitem tie audit.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world == nullptr || hero == nullptr)
      return;

    hero->setPosition(0.f, 100.f, 0.f);
    hero->setDirection(0.f);
    hero->updateTransform();
    const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
    const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

    std::vector<Item*> tiedItems;
    tiedItems.reserve(24);
    for(size_t i = 0; i < 24; ++i) {
      Item* it = world->addItem((i % 2 == 0) ? bladeSym : herbSym, Tempest::Vec3{150.f, 100.f, 0.f});
      CHECK(it != nullptr);
      if(it != nullptr)
        tiedItems.push_back(it);
      }
    CHECK(tiedItems.size() == 24);

    std::vector<Item*> liveDetected;
    world->detectItem({150.f, 100.f, 0.f}, 50.f, [&](Item& it) { liveDetected.push_back(&it); });
    CHECK(liveDetected.size() == 24);
    checkMultisetEqual(tiedItems, liveDetected, "tied_24_items_detectItem");

    Item* liveFocus = world->findFocus(*hero, Focus()).item;
    CHECK(liveFocus != nullptr);
    CHECK(std::find(tiedItems.begin(), tiedItems.end(), liveFocus) != tiedItems.end());

    // Simulate wld_detectitem-style strict `<` first-seen-wins over detectItem.
    Item* liveDetectWinner = nullptr;
    float bestDist         = 1e9f;
    for(Item* it : liveDetected) {
      const float d = hero->qDistTo(*it);
      if(d < bestDist) {
        bestDist         = d;
        liveDetectWinner = it;
        }
      }
    CHECK(liveDetectWinner != nullptr);

    const auto baseOrder = baselineOrderInRadius(tiedItems, hero->position(), 300.f);
    CHECK(baseOrder.size() == 24);
    Item* baselineFirst = baseOrder.empty() ? nullptr : baseOrder.front();
    const bool focusDiffers  = (baselineFirst != liveFocus);
    const bool detectDiffers = (baselineFirst != liveDetectWinner);
    std::printf("AUDIT tied_items_24 baseline_first=%p live_findItem=%p live_detectItem_winner=%p "
                "findItem_differs=%d detectItem_winner_differs=%d\n",
                static_cast<const void*>(baselineFirst),
                static_cast<const void*>(liveFocus),
                static_cast<const void*>(liveDetectWinner),
                int(focusDiffers),
                int(detectDiffers));

    // Delete 4 items (< 25% of 24 -> tombstone path without rebuild) and re-audit.
    for(size_t i = 0; i < 4; ++i)
      world->removeItem(*tiedItems[i]);
    std::vector<Item*> remainingItems(tiedItems.begin() + 4, tiedItems.end());

    std::vector<Item*> postDelDetected;
    world->detectItem({150.f, 100.f, 0.f}, 50.f, [&](Item& it) { postDelDetected.push_back(&it); });
    CHECK(postDelDetected.size() == 20);
    checkMultisetEqual(remainingItems, postDelDetected, "tied_20_post_del_detectItem");

    Item* postDelFocus = world->findFocus(*hero, Focus()).item;
    CHECK(postDelFocus != nullptr);
    CHECK(std::find(remainingItems.begin(), remainingItems.end(), postDelFocus) != remainingItems.end());

    Item* postDelDetectWinner = nullptr;
    float postBestDist        = 1e9f;
    for(Item* it : postDelDetected) {
      const float d = hero->qDistTo(*it);
      if(d < postBestDist) {
        postBestDist        = d;
        postDelDetectWinner = it;
        }
      }
    CHECK(postDelDetectWinner != nullptr);

    const auto postBaseOrder = baselineOrderInRadius(remainingItems, hero->position(), 300.f);
    CHECK(postBaseOrder.size() == 20);
    Item*      postBaseFirst     = postBaseOrder.empty() ? nullptr : postBaseOrder.front();
    const bool postFocusDiffers  = (postBaseFirst != postDelFocus);
    const bool postDetectDiffers = (postBaseFirst != postDelDetectWinner);
    std::printf("AUDIT tied_items_post_del_20 baseline_first=%p live_findItem=%p live_detectItem_winner=%p "
                "findItem_differs=%d detectItem_winner_differs=%d\n",
                static_cast<const void*>(postBaseFirst),
                static_cast<const void*>(postDelFocus),
                static_cast<const void*>(postDelDetectWinner),
                int(postFocusDiffers),
                int(postDetectDiffers));
  }

  // 2) 24 free static Interactive mobs of the same scheme at exact equidistant positions sharing Y.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world == nullptr || hero == nullptr)
      return;

    hero->setPosition(0.f, 100.f, 0.f);
    hero->setDirection(0.f);
    hero->updateTransform();

    // 24 strictly distinct integer offsets with dx^2 + dz^2 = 422500.0f (distance = 650.0f) and shared Y = 100.0f.
    const std::pair<float, float> offsets[24] = {
      { 650.f,    0.f}, {-650.f,    0.f}, {   0.f,  650.f}, {   0.f, -650.f},
      { 390.f,  520.f}, { 390.f, -520.f}, {-390.f,  520.f}, {-390.f, -520.f},
      { 520.f,  390.f}, { 520.f, -390.f}, {-520.f,  390.f}, {-520.f, -390.f},
      { 250.f,  600.f}, { 250.f, -600.f}, {-250.f,  600.f}, {-250.f, -600.f},
      { 600.f,  250.f}, { 600.f, -250.f}, {-600.f,  250.f}, {-600.f, -250.f},
      { 160.f,  630.f}, { 160.f, -630.f}, {-160.f,  630.f}, {-160.f, -630.f},
      };

    std::vector<Interactive*> mobs;
    mobs.reserve(24);
    uint32_t mobIdx = 0;
    while(world->mobsiById(mobIdx) != nullptr)
      ++mobIdx;
    for(size_t i = 0; i < 24; ++i) {
      world->addPlacement(WorldFixture::makeMob(*world,uint32_t(200 + i), "empty_game:test_anvil",
                                 offsets[i].first, 100.f, offsets[i].second),
                        true);
      Interactive* mob = world->mobsiById(mobIdx++);
      CHECK(mob != nullptr);
      if(mob != nullptr)
        mobs.push_back(mob);
      }
    CHECK(world->mobsiById(mobIdx) == nullptr);
    CHECK(mobs.size() == 24);
    for(Interactive* m : mobs)
      CHECK(hero->qDistTo(*m) == 422500.f);

    Interactive* liveMob = world->availableMob(*hero, "BSANVIL");
    CHECK(liveMob != nullptr);
    if(liveMob != nullptr) {
      CHECK(std::find(mobs.begin(), mobs.end(), liveMob) != mobs.end());
      CHECK(hero->qDistTo(*liveMob) == 422500.f);
      }

    const auto baseOrder = baselineOrderInRadius(mobs, hero->position(), 1000.f);
    CHECK(baseOrder.size() == 24);
    Interactive* baselineFirst = baseOrder.empty() ? nullptr : baseOrder.front();
    const bool   mobDiffers    = (baselineFirst != liveMob);
    std::printf("AUDIT tied_mobs_24 baseline_first=%p live_availableMob=%p differs=%d\n",
                static_cast<const void*>(baselineFirst),
                static_cast<const void*>(liveMob),
                int(mobDiffers));
  }

  // 3) World::wakeItems with 16 sleeping static items inside [min, max] sharing Y (budget = 8).
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    CHECK(world != nullptr);
    if(world == nullptr)
      return;

    const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
    std::vector<Item*> items;
    items.reserve(16);
    for(int ix = 0; ix < 4; ++ix) {
      for(int iz = 0; iz < 4; ++iz) {
        const float x = float((ix - 1) * 80 - 40);
        const float z = float((iz - 1) * 80 - 40);
        Item* it = world->addItem(bladeSym, Tempest::Vec3{x, 100.f, z});
        CHECK(it != nullptr && !it->isDynamic());
        if(it != nullptr)
          items.push_back(it);
        }
      }
    CHECK(items.size() == 16);

    const Tempest::Vec3 wMin{-300.f, 90.f, -300.f};
    const Tempest::Vec3 wMax{ 300.f, 110.f,  300.f};
    const Tempest::Vec3 center = (wMin + wMax) * 0.5f;
    const float         radius = (wMax - wMin).length() * 0.5f;

    std::vector<Item*> baseOrder = baselineOrderInRadius(items, center, radius);
    std::vector<Item*> baseWoken;
    for(Item* it : baseOrder) {
      const auto p = it->position();
      if(p.x < wMin.x || p.x > wMax.x || p.y < wMin.y || p.y > wMax.y || p.z < wMin.z || p.z > wMax.z)
        continue;
      if((p - center).quadLength() >= radius * radius)
        continue;
      baseWoken.push_back(it);
      if(baseWoken.size() == 8)
        break;
      }

    const size_t created = world->wakeItems(wMin, wMax, {}, 8);
    CHECK(created == 8);

    std::vector<Item*> liveWoken;
    for(Item* it : items) {
      if(it->isDynamic()) {
        const auto p = it->position();
        CHECK(p.x >= wMin.x && p.x <= wMax.x && p.y >= wMin.y && p.y <= wMax.y && p.z >= wMin.z && p.z <= wMax.z);
        liveWoken.push_back(it);
        }
      }
    CHECK(liveWoken.size() == 8);

    std::sort(baseWoken.begin(), baseWoken.end());
    std::sort(liveWoken.begin(), liveWoken.end());
    const bool subsetDiffers = (baseWoken != liveWoken);
    std::printf("AUDIT wakeItems_16_budget_8 created=%zu woken=%zu subset_differs=%d\n",
                created, liveWoken.size(), int(subsetDiffers));
    SpaceIndexContract::BuildProbeGuard probe;
    CHECK(world->wakeItems(wMin, wMax, {}, 8)==8);
    CHECK(world->wakeItems(wMin, wMax, {}, 8)==0);
    for(auto* it:items)
      it->setPhysicsDisable();
    CHECK(world->wakeItems(wMin, wMax, {}, 8)==8);
    std::vector<Item*> found;
    world->detectItem(center,radius,[&](Item& item) { found.push_back(&item); });
    checkMultisetEqual(items,found,"wake_sleep_wake");
    CHECK(probe.probe.rebuilds==0);
  }
  }

// A table full of Items without bodies: the one on the way of an arrow or a blade takes the blow, in whatever order they
// were placed.
void testWakeOnTheWay(Gothic& gothic) {
  auto  session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world   = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto&             physic   = *world->physic();
  const size_t      bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  std::mt19937      rng(2403);

  struct Flight final : DynamicWorld::BulletCallback {
    bool stopsAtWorldHit() const override { return true; }
    void onWorldHit(const DynamicWorld::BulletWorldHit&) override { ++attachments; }
    void onCollide(asset::MaterialGroup) override { ++collisions; }
    int  attachments = 0, collisions = 0;
    };
  // Cubes of 20 cm. The first is on the way along x, the others are around it.
  const auto spots = [](const Tempest::Vec3& at) {
    std::vector<Tempest::Vec3> ret;
    for(float x : {0.f, -60.f, -30.f, 30.f})
      for(const auto& side : {Tempest::Vec3{0, 0, 0}, Tempest::Vec3{0, 0, 30}, Tempest::Vec3{0, 0, -30}, Tempest::Vec3{0, 40, 0}, Tempest::Vec3{0, -40, 0}})
        if(x == 0.f || side.z != 0.f || side.y != 0.f)
          ret.push_back(at + Tempest::Vec3{x, 0, 0} + side);
    return ret;
    };
  const auto place = [&](const std::vector<Tempest::Vec3>& at, size_t count, bool shuffle) {
    std::vector<size_t> order(count);
    for(size_t i = 0; i < count; ++i)
      order[i] = count - 1 - i; // the one on the way is the last
    if(shuffle)
      std::shuffle(order.begin(), order.end(), rng);
    std::vector<Item*> items(count);
    for(size_t i : order) {
      items[i] = world->addItem(bladeSym, at[i]);
      CHECK(items[i] != nullptr && !items[i]->isDynamic());
      CHECK(items[i]->hasVisualAllocated() && !items[i]->hasPhysicsTransform());
      }
    return items;
    };
  const auto clear = [&](std::vector<Item*>& items) {
    for(auto* i : items)
      world->removeItem(*i);
    items.clear();
    };
  const auto moved = [](const Item& item) { return item.isDynamic() && item.physicsVelocity().x * .01f * item.physicsMass() > 1.f; }; // Ns

  int weaponId = 0;
  auto* actor  = reinterpret_cast<Npc*>(&weaponId);
  const auto swing = [&](uint64_t id, const Tempest::Vec3& at, float dir) {
    const Tempest::Vec3 low{0, -8, 0}, high{0, 8, 0}, way{100 * dir, 0, 0};
    physic.updateShadowBlade(actor, id, {MeleeBladeSegment{at - way + low, at - way + high, {0, 0, 1}, 2.f}}, 0, 0, 100, .7f, {}, MeleeImpact::Weapon::OneHand);
    physic.updateShadowBlade(actor, id, {MeleeBladeSegment{at + way + low, at + way + high, {0, 0, 1}, 2.f}}, 100, 0, 100, .7f, {}, MeleeImpact::Weapon::OneHand);
    };

  uint64_t swingId = 0;
  for(const bool blade : {false, true})
    for(const size_t count : {size_t(8), size_t(9), size_t(16)})
      for(int round = 0; round < 12; ++round) {
        const Tempest::Vec3 at{float(round) * 400.f - 2200.f, 1500.f, blade ? 900.f : -900.f};
        auto items = place(spots(at), count, round != 0);
        Flight flight;
        DynamicWorld::BulletBody* arrow = nullptr;
        if(blade) {
          swing(++swingId, at, 1);
          physic.flushShadowBlades();
          } else {
          arrow = physic.bulletObj(&flight);
          arrow->setPosition(at - Tempest::Vec3{40, 0, 0});
          arrow->setDirection({3, 0, 0});
          physic.tick(17);
          CHECK(flight.collisions == 1 && flight.attachments == 0);
          }
        CHECK(moved(*items[0]));
        CHECK(items[0]->hasVisualAllocated() && !items[0]->hasPhysicsTransform());
        CHECK(std::abs(items[0]->physicsVelocity().z) < items[0]->physicsVelocity().x * .05f);
        size_t bodies = 0;
        for(size_t i = 1; i < items.size(); ++i) {
          bodies += items[i]->isDynamic();
          CHECK(!moved(*items[i]));
          }
        CHECK(!blade || bodies == 0); // nobody beside the way takes a body from the others
        if(arrow != nullptr)
          physic.deleteObj(arrow);
        physic.takeShadowBladeContacts(actor);
        clear(items);
        for(int i = 0; i < 2; ++i)
          physic.tick(17);
        }

  // Two arrows at two tables in one frame share eight bodies.
  for(int round = 0; round < 6; ++round) {
    const Tempest::Vec3 at[] = {{0, 1500, 2400}, {0, 1500, -2400}};
    std::vector<Item*>  tables[2];
    DynamicWorld::BulletBody* arrows[2];
    Flight flight;
    for(int i = 0; i < 2; ++i) {
      tables[i] = place(spots(at[i]), 16, round != 0);
      arrows[i] = physic.bulletObj(&flight);
      arrows[i]->setPosition(at[i] - Tempest::Vec3{40, 0, 0});
      arrows[i]->setDirection({3, 0, 0});
      }
    physic.tick(17);
    CHECK(moved(*tables[0][0]) && moved(*tables[1][0]) && flight.collisions == 2);
    for(int i = 0; i < 2; ++i) {
      physic.deleteObj(arrows[i]);
      clear(tables[i]);
      }
    physic.tick(17);
    }

  // Twelve in a row on the way: an arrow stops at the first. A blade meets eight and begins with the nearest, a
  // stroke of its way is up to 10 cm.
  std::vector<bool> eight[2];
  for(const bool blade : {false, true})
    for(int round = 0; round < 6; ++round) {
      const float         dir = round % 2 == 0 ? 1.f : -1.f;
      const Tempest::Vec3 at{0, 1500, blade ? 3600.f : -3600.f};
      std::vector<Tempest::Vec3> row;
      for(int i = 0; i < 12; ++i)
        row.push_back(at + Tempest::Vec3{dir * (float(i) * 4.f - (blade ? 0.f : 10.f)), 0, 0});
      auto items = place(row, row.size(), round != 0);
      Flight flight;
      if(blade) {
        swing(++swingId, at, dir);
        physic.flushShadowBlades();
        std::vector<bool> got;
        for(size_t i = 0; i < items.size(); ++i) {
          got.push_back(items[i]->isDynamic());
          CHECK(!got[i] || items[i]->physicsVelocity().x * dir > 1.f);
          CHECK(got[i] || i >= 5);
          }
        CHECK(std::count(got.begin(), got.end(), true) == 8);
        auto& same = eight[round % 2];
        if(same.empty())
          same = got;
        CHECK(same == got); // whatever the order they were placed in
        } else {
        auto* arrow = physic.bulletObj(&flight);
        arrow->setPosition(at - Tempest::Vec3{40 * dir, 0, 0});
        arrow->setDirection({3 * dir, 0, 0});
        physic.tick(17);
        CHECK(items[0]->isDynamic() && flight.collisions == 1);
        physic.deleteObj(arrow);
        }
      physic.takeShadowBladeContacts(actor);
      clear(items);
      physic.tick(17);
      }

  // The ground is between: who lies under it stays without a body.
  const auto land = physic.landRay({300, 1000, 300});
  CHECK(land.hasCol);
  auto below = place({land.v - Tempest::Vec3{0, 30, 0}}, 1, false);
  Flight flight;
  auto* arrow = physic.bulletObj(&flight);
  arrow->setPosition(land.v + Tempest::Vec3{0, 20, 0});
  arrow->setDirection({0, -4, 0});
  physic.tick(17);
  CHECK(flight.collisions == 1 && flight.attachments == 1);
  CHECK(!below[0]->isDynamic());
  physic.deleteObj(arrow);
  clear(below);

  // What the choice costs with a full table around the way.
  auto items = place(spots({0, 1500, 0}), 16, true);
  constexpr int Runs = 2000;
  const ItemWakeStroke way{{-40, 1600, 0}, {11, 1600, 0}, 0}; // over the table, nobody gets a body
  const auto start = std::chrono::steady_clock::now();
  for(int i = 0; i < Runs; ++i)
    CHECK(world->wakeItems({-90, 1450, -50}, {61, 1650, 50}, {&way, 1}, 8) == 0);
  const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
  std::printf("wakeItems on the way of an arrow, 16 Items around: %.2f us\n", us / Runs);
  clear(items);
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

template<class BeforeFn, class BeforePrep, class AfterFn, class AfterPrep>
void measurePairedOp(const char* label,
                     const char* opName,
                     size_t n,
                     size_t warmup,
                     size_t rounds,
                     BeforeFn&& beforeFn,
                     BeforePrep&& beforePrep,
                     AfterFn&& afterFn,
                     AfterPrep&& afterPrep,
                     uint64_t expectedBeforeRebuilds,
                     uint64_t expectedAfterRebuilds,
                     uint64_t beforeCmp,
                     uint64_t afterCmp,
                     uint64_t expectedBeforeAllocCnt,
                     uint64_t expectedAfterAllocCnt,
                     uint64_t expectedAfterAllocBytes,
                     size_t indexCapBytes,
                     size_t splitsCapBytes,
                     size_t dynamicCapBytes) {
  for(size_t w = 0; w < warmup; ++w) {
    beforePrep();
    (void)beforeFn();
    afterPrep();
    (void)afterFn();
    }

  std::vector<double> beforeUs, afterUs;
  beforeUs.reserve(rounds);
  afterUs.reserve(rounds);
  for(size_t r = 0; r < rounds; ++r) {
    if((r & 1u) == 0u) {
      beforePrep();
      beforeUs.push_back(beforeFn());
      afterPrep();
      afterUs.push_back(afterFn());
      } else {
      afterPrep();
      afterUs.push_back(afterFn());
      beforePrep();
      beforeUs.push_back(beforeFn());
      }
    }

  const TimingStats beforeTime = summarizeTimingsUs(beforeUs);
  const TimingStats afterTime  = summarizeTimingsUs(afterUs);
  uint64_t          beforeRebuilds = 0;
  uint64_t          afterRebuilds  = 0;
  uint64_t          beforeAllocCnt = 0;
  uint64_t          beforeAllocByt = 0;
  uint64_t          afterAllocCnt  = 0;
  uint64_t          afterAllocByt  = 0;

  // Separate probe & transient allocation pass (outside timing loop).
  {
    beforePrep();
    SpaceIndexContract::BuildProbeGuard pg;
    {
      ScopedAllocCounter ac(beforeAllocCnt, beforeAllocByt);
      (void)beforeFn();
    }
    beforeRebuilds = pg.probe.rebuilds;
  }
  {
    afterPrep();
    SpaceIndexContract::BuildProbeGuard pg;
    {
      ScopedAllocCounter ac(afterAllocCnt, afterAllocByt);
      (void)afterFn();
    }
    afterRebuilds = pg.probe.rebuilds;
  }

  CHECK(beforeRebuilds == expectedBeforeRebuilds);
  CHECK(afterRebuilds == expectedAfterRebuilds);
  CHECK(beforeAllocCnt == expectedBeforeAllocCnt && beforeAllocByt == 0);
  CHECK(afterAllocCnt == expectedAfterAllocCnt && afterAllocByt == expectedAfterAllocBytes);

  std::printf("BENCH %s_%s N=%zu rounds=%zu "
              "before_median_us=%.3f before_p95_us=%.3f "
              "after_median_us=%.3f after_p95_us=%.3f "
              "before_comparisons=%llu after_comparisons=%llu "
              "before_rebuilds=%llu after_rebuilds=%llu "
              "before_temp_alloc_count=%llu before_temp_alloc_bytes=%llu "
              "after_temp_alloc_count=%llu after_temp_alloc_bytes=%llu "
              "index_cap_bytes=%zu splits_cap_bytes=%zu dynamic_cap_bytes=%zu\n",
              label, opName, n, rounds,
              beforeTime.medianUs, beforeTime.p95Us,
              afterTime.medianUs, afterTime.p95Us,
              static_cast<unsigned long long>(beforeCmp),
              static_cast<unsigned long long>(afterCmp),
              static_cast<unsigned long long>(beforeRebuilds),
              static_cast<unsigned long long>(afterRebuilds),
              static_cast<unsigned long long>(beforeAllocCnt),
              static_cast<unsigned long long>(beforeAllocByt),
              static_cast<unsigned long long>(afterAllocCnt),
              static_cast<unsigned long long>(afterAllocByt),
              indexCapBytes, splitsCapBytes, dynamicCapBytes);
  std::fflush(stdout);
  }

void runPairedDatasetBench(World& world,
                           const char* label,
                           size_t n,
                           bool mixed,
                           size_t warmup,
                           size_t rounds) {
  std::deque<TestVob> vobs;
  std::mt19937 rng(0x53504143u + uint32_t(n) + uint32_t(mixed ? 1u : 0u));
  std::uniform_real_distribution<float> xzDist(-5000.f, 5000.f);
  std::uniform_real_distribution<float> yJitter(-200.f, 200.f);
  const float floorLevels[4] = {0.f, 120.f, 240.f, 480.f};

  for(size_t i = 0; i < n; ++i) {
    const float x = xzDist(rng);
    const float y = (i % 3u == 0u) ? floorLevels[i % 4u] : yJitter(rng);
    const float z = xzDist(rng);
    const bool  dyn = mixed && ((i % 10u) == 0u);
    vobs.emplace_back(world, x, y, z, dyn);
    }

  TestSpaceIndex beforeIdx, afterIdx;
  for(auto& v : vobs) {
    beforeIdx.add(&v);
    afterIdx.add(&v);
    }

  // Warm vector capacities before measuring (Before = V3 PlacedObject::position() nth_element; After = BuildEntry flat buffer).
  SpaceIndexContract::baselineBuildIndexV3(beforeIdx);
  SpaceIndexContract::buildIndex(afterIdx);
  const size_t beforeIndexCapBytes   = SpaceIndexContract::index(beforeIdx).capacity() * sizeof(PlacedObject*);
  const size_t beforeDynamicCapBytes = SpaceIndexContract::dynamic(beforeIdx).capacity() * sizeof(PlacedObject*);
  const size_t afterIndexCapBytes    = SpaceIndexContract::index(afterIdx).capacity() * sizeof(PlacedObject*);
  const size_t afterSplitsCapBytes   = SpaceIndexContract::indexSplits(afterIdx).capacity() * sizeof(float);
  const size_t afterDynamicCapBytes  = SpaceIndexContract::dynamic(afterIdx).capacity() * sizeof(PlacedObject*);
  CHECK(afterIndexCapBytes <= beforeIndexCapBytes);
  CHECK(beforeDynamicCapBytes == afterDynamicCapBytes);

  const auto beforeSnap = SpaceIndexContract::captureSnapshot(beforeIdx);
  const auto afterSnap  = SpaceIndexContract::captureSnapshot(afterIdx);

  std::vector<PlacedObject*> staticVobs;
  staticVobs.reserve(n);
  for(auto& v : vobs) {
    if(!v.isDynamic())
      staticVobs.push_back(&v);
    }
  const size_t staticCount = staticVobs.size();
  CHECK(staticCount == SpaceIndexContract::index(afterIdx).size());
  CHECK(afterIndexCapBytes == staticCount * sizeof(PlacedObject*));
  CHECK(afterSplitsCapBytes == staticCount * sizeof(float));

  // Ensure middle target is static.
  size_t midSlot = n / 2;
  while(midSlot < n && vobs[midSlot].isDynamic())
    ++midSlot;
  CHECK(midSlot < n);
  PlacedObject* const target = &vobs[midSlot];
  CHECK(SpaceIndexContract::arr(beforeIdx)[midSlot] == target);
  CHECK(SpaceIndexContract::arr(afterIdx)[midSlot] == target);

  const size_t kBelow   = staticCount / 10u;
  const size_t kCompact = (staticCount + 3u) / 4u;
  CHECK(kBelow > 0 && kBelow * 4u < staticCount);
  CHECK(kCompact * 4u >= staticCount);

  std::vector<PlacedObject*> belowTargets(staticVobs.begin(), staticVobs.begin() + ptrdiff_t(kBelow));
  std::vector<PlacedObject*> compactTargets(staticVobs.begin(), staticVobs.begin() + ptrdiff_t(kCompact));

  const uint64_t cmpFull = countNthRebuildComparisons(staticVobs);
  const uint64_t expectedFullAllocBytes = expectedBuildAllocBytes(SpaceIndexContract::arr(afterIdx));
  if(!mixed)
    CHECK(expectedFullAllocBytes == uint64_t(n) * uint64_t(sizeof(SpaceIndexContract::BuildEntry)));

  SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap);
  for(PlacedObject* v : compactTargets)
    afterIdx.del(v);
  const uint64_t expectedCompactAllocBytes = expectedBuildAllocBytes(SpaceIndexContract::arr(afterIdx));
  const uint64_t cmpKCompact = countNthRebuildComparisons(extractStaticVobs(SpaceIndexContract::arr(afterIdx)));
  if(!mixed)
    CHECK(expectedCompactAllocBytes == uint64_t(n - kCompact) * uint64_t(sizeof(SpaceIndexContract::BuildEntry)));

  TestVob extraVob(world, 125.f, 120.f, -250.f, false);
  uint64_t cmpAdd = 0;
  {
    std::vector<PlacedObject*> copy = staticVobs;
    copy.push_back(&extraVob);
    cmpAdd = countNthRebuildComparisons(copy);
  }

  const Tempest::Vec3 queryPos{0.f, 120.f, 0.f};
  constexpr float     queryRadius = 1500.f;
  size_t              visitCount  = 0;
  auto                countCb     = [](const void* ctx, PlacedObject*) {
    auto* c = const_cast<size_t*>(reinterpret_cast<const size_t*>(ctx));
    ++(*c);
    };

  auto runOp = [&](const char* opName,
                   auto&& beforeFn,
                   auto&& beforePrep,
                   auto&& afterFn,
                   auto&& afterPrep,
                   uint64_t expectedBeforeRebuilds,
                   uint64_t expectedAfterRebuilds,
                   uint64_t beforeCmp,
                   uint64_t afterCmp,
                   uint64_t expectedBeforeAllocCnt,
                   uint64_t expectedAfterAllocCnt,
                   uint64_t expectedAfterAllocBytes) {
    measurePairedOp(label, opName, n, warmup, rounds,
                    beforeFn, beforePrep, afterFn, afterPrep,
                    expectedBeforeRebuilds, expectedAfterRebuilds,
                    beforeCmp, afterCmp,
                    expectedBeforeAllocCnt, expectedAfterAllocCnt, expectedAfterAllocBytes,
                    afterIndexCapBytes, afterSplitsCapBytes, afterDynamicCapBytes);
    };

  // 1. build: direct buildIndex() on warmed dirty index (1 rebuild before & after, 1 BuildEntry alloc after).
  runOp(
    "build",
    [&]() -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::baselineBuildIndexV3(beforeIdx);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = SpaceIndexContract::index(beforeIdx).size();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() {
      SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap);
      beforeIdx.invalidate();
      },
    [&]() -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::buildIndex(afterIdx);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = SpaceIndexContract::index(afterIdx).size();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() {
      SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap);
      afterIdx.invalidate();
      },
    1u, 1u, cmpFull, cmpFull,
    0u, 1u, expectedFullAllocBytes);

  // 2. del: single del(target) (0 rebuilds & 0 allocs before & after).
  runOp(
    "del",
    [&]() -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      beforeIdx.del(target);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = beforeIdx.version();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap); },
    [&]() -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      afterIdx.del(target);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = afterIdx.version();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap); },
    0u, 0u, 0u, 0u,
    0u, 0u, 0u);

  // 3. del_first_find: single del(target) + find() (0 rebuilds & 0 allocs before & after under V3 tombstones).
  runOp(
    "del_first_find",
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      beforeIdx.del(target);
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap); },
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      afterIdx.del(target);
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap); },
    0u, 0u, 0u, 0u,
    0u, 0u, 0u);

  // 4. k_del_below_find: K = staticCount / 10 deletions below 25% threshold + find() (0 rebuilds before & after).
  runOp(
    "k_del_below_find",
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      for(PlacedObject* v : belowTargets)
        beforeIdx.del(v);
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap); },
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      for(PlacedObject* v : belowTargets)
        afterIdx.del(v);
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap); },
    0u, 0u, 0u, 0u,
    0u, 0u, 0u);

  // 5. k_del_compact_find: K = (staticCount + 3) / 4 deletions reaching 25% threshold + find() (1 rebuild before & after).
  runOp(
    "k_del_compact_find",
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      for(PlacedObject* v : compactTargets)
        beforeIdx.del(v);
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap); },
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      for(PlacedObject* v : compactTargets)
        afterIdx.del(v);
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap); },
    1u, 1u, cmpKCompact, cmpKCompact,
    0u, 1u, expectedCompactAllocBytes);

  // 6. invalidate_find: invalidate() + find() (1 rebuild before & after).
  runOp(
    "invalidate_find",
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      beforeIdx.invalidate();
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap); },
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      afterIdx.invalidate();
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap); },
    1u, 1u, cmpFull, cmpFull,
    0u, 1u, expectedFullAllocBytes);

  // 7. warm_find: find() on already-built index (0 rebuilds & 0 allocs before & after).
  SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap);
  SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap);
  runOp(
    "warm_find",
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() {},
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() {},
    0u, 0u, 0u, 0u,
    0u, 0u, 0u);

  // 8. add_find: add(extra) + find() with capacities pre-reserved for N + 1 (1 rebuild before & after).
  SpaceIndexContract::arr(beforeIdx).reserve(n + 1);
  SpaceIndexContract::index(beforeIdx).reserve(n + 1);
  SpaceIndexContract::indexSplits(beforeIdx).reserve(n + 1);
  SpaceIndexContract::dynamic(beforeIdx).reserve(n + 1);
  SpaceIndexContract::arr(afterIdx).reserve(n + 1);
  SpaceIndexContract::index(afterIdx).reserve(n + 1);
  SpaceIndexContract::indexSplits(afterIdx).reserve(n + 1);
  SpaceIndexContract::dynamic(afterIdx).reserve(n + 1);

  SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap);
  afterIdx.add(&extraVob);
  const uint64_t expectedAddAllocBytes = expectedBuildAllocBytes(SpaceIndexContract::arr(afterIdx));
  if(!mixed)
    CHECK(expectedAddAllocBytes == uint64_t(n + 1) * uint64_t(sizeof(SpaceIndexContract::BuildEntry)));

  runOp(
    "add_find",
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      beforeIdx.add(&extraVob);
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(beforeIdx, beforeSnap); },
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      afterIdx.add(&extraVob);
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap); },
    1u, 1u, cmpAdd, cmpAdd,
    0u, 1u, expectedAddAllocBytes);

  // Explicitly verify zero transient heap allocations inside 3-arg buildIndex(PlacedObject**, size_t, uint8_t).
  {
    SpaceIndexContract::restoreSnapshot(afterIdx, afterSnap);
    auto& tree = SpaceIndexContract::index(afterIdx);
    uint64_t subAllocCnt = 0;
    uint64_t subAllocByt = 0;
    {
      ScopedAllocCounter ac(subAllocCnt, subAllocByt);
      SpaceIndexContract::buildIndex(afterIdx, tree.data(), tree.size(), 0);
    }
    CHECK(subAllocCnt == 0 && subAllocByt == 0);
  }
  }

void runAllDynamicBench(World& world,
                        const char* label,
                        size_t n,
                        size_t warmup,
                        size_t rounds) {
  std::deque<TestVob> vobs;
  std::mt19937 rng(0xD7A41C00u + uint32_t(n));
  std::uniform_real_distribution<float> xzDist(-5000.f, 5000.f);
  std::uniform_real_distribution<float> yDist(-200.f, 200.f);

  for(size_t i = 0; i < n; ++i)
    vobs.emplace_back(world, xzDist(rng), yDist(rng), xzDist(rng), true);

  TestSpaceIndex beforeIdx, afterIdx;
  for(auto& v : vobs) {
    beforeIdx.add(&v);
    afterIdx.add(&v);
    }

  SpaceIndexContract::baselineBuildIndexV3(beforeIdx);
  SpaceIndexContract::buildIndex(afterIdx);
  CHECK(SpaceIndexContract::index(beforeIdx).empty());
  CHECK(SpaceIndexContract::index(afterIdx).empty());
  CHECK(SpaceIndexContract::index(afterIdx).capacity() == 0);
  CHECK(SpaceIndexContract::indexSplits(afterIdx).capacity() == 0);
  CHECK(SpaceIndexContract::dynamic(beforeIdx).size() == n);
  CHECK(SpaceIndexContract::dynamic(afterIdx).size() == n);
  CHECK(!SpaceIndexContract::dirty(afterIdx));

  const size_t afterIndexCapBytes   = SpaceIndexContract::index(afterIdx).capacity() * sizeof(PlacedObject*);
  const size_t afterSplitsCapBytes  = SpaceIndexContract::indexSplits(afterIdx).capacity() * sizeof(float);
  const size_t afterDynamicCapBytes = SpaceIndexContract::dynamic(afterIdx).capacity() * sizeof(PlacedObject*);

  const Tempest::Vec3 queryPos{0.f, 120.f, 0.f};
  constexpr float     queryRadius = 1500.f;
  size_t              visitCount  = 0;
  auto                countCb     = [](const void* ctx, PlacedObject*) {
    auto* c = const_cast<size_t*>(reinterpret_cast<const size_t*>(ctx));
    ++(*c);
    };

  measurePairedOp(
    label, "all_dynamic_find", n, warmup, rounds,
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::baselineV3Find(beforeIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() {},
    [&]() -> double {
      visitCount = 0;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::find(afterIdx, queryPos, queryRadius, &visitCount, countCb);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = visitCount;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() {},
    0u, 0u, 0u, 0u,
    0u, 0u, 0u,
    afterIndexCapBytes, afterSplitsCapBytes, afterDynamicCapBytes);

  measurePairedOp(
    label, "all_dynamic_build", n, warmup, rounds,
    [&]() -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::baselineBuildIndexV3(beforeIdx);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = SpaceIndexContract::dynamic(beforeIdx).size();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { beforeIdx.invalidate(); },
    [&]() -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      SpaceIndexContract::buildIndex(afterIdx);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchCountSink = SpaceIndexContract::dynamic(afterIdx).size();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      },
    [&]() { afterIdx.invalidate(); },
    1u, 1u, 0u, 0u,
    0u, 0u, 0u,
    afterIndexCapBytes, afterSplitsCapBytes, afterDynamicCapBytes);

  CHECK(SpaceIndexContract::index(afterIdx).capacity() == 0);
  CHECK(SpaceIndexContract::indexSplits(afterIdx).capacity() == 0);
  }

void runPairedBenchmarks(World& world) {
  std::printf("LAYOUT sizeof_Vob=%zu sizeof_Item=%zu sizeof_BaseSpaceIndex=%zu\n",
              sizeof(PlacedObject), sizeof(Item), sizeof(BaseSpaceIndex));
  std::fflush(stdout);

  runPairedDatasetBench(world, "1k_static",  1000,  false, 8,  60);
  runPairedDatasetBench(world, "1k_mixed",   1000,  true,  8,  60);
  runAllDynamicBench   (world, "1k_all_dynamic",  1000,  8,  60);
  runPairedDatasetBench(world, "10k_static", 10000, false, 5,  30);
  runPairedDatasetBench(world, "10k_mixed",  10000, true,  5,  30);
  runAllDynamicBench   (world, "10k_all_dynamic", 10000, 5,  30);

  // O(1) BaseSpaceIndex::hasObject & warm-ptrTable del contract + 10k paired A/B/B/A benchmark.
  {
    const PlacedObject* const tombstoneSentinel = reinterpret_cast<const PlacedObject*>(uintptr_t(1));

    // Small (<= 64): zero ptrTable allocation, exact linear parity.
    {
      std::deque<TestVob> smallVobs;
      TestSpaceIndex smallIdx;
      for(size_t i = 0; i < 64; ++i) {
        smallVobs.emplace_back(world, float(i * 10), 0.f, 0.f, false);
        smallIdx.add(&smallVobs.back());
        }
      uint64_t acCnt = 0, acByt = 0;
      {
        ScopedAllocCounter ac(acCnt, acByt);
        CHECK(!smallIdx.hasObject(nullptr));
        CHECK(!smallIdx.hasObject(tombstoneSentinel));
        CHECK(smallIdx.hasObject(&smallVobs[0]));
        CHECK(smallIdx.hasObject(&smallVobs[63]));
        }
      CHECK(acCnt == 0 && acByt == 0);
      CHECK(!SpaceIndexContract::ptrTableAllocated(smallIdx));
      }

    // Large (> 64): lazy build on first hasObject, 0-alloc steady queries, dangling/sentinel safety,
    // duplicates, invalidate preservation, 0-alloc warm del + tombstone compaction, shrink <= 64 cleanup.
    {
      constexpr size_t N = 256;
      std::deque<TestVob> vobs;
      TestSpaceIndex idx;
      for(size_t i = 0; i < N; ++i) {
        vobs.emplace_back(world, float(i * 20), 10.f, float((i % 13) * 15), false);
        idx.add(&vobs.back());
        }
      CHECK(!SpaceIndexContract::ptrTableAllocated(idx));
      // Build KD-tree first; ptrTable remains unallocated until hasObject().
      SpaceIndexContract::buildIndex(idx);
      CHECK(!SpaceIndexContract::ptrTableAllocated(idx));

      // First hasObject triggers lazy ptrTable build.
      CHECK(idx.hasObject(&vobs[N - 1]));
      CHECK(SpaceIndexContract::ptrTableValid(idx));

      // Steady-state hasObject (hits, misses, nullptr, tombstone sentinel, freed/dangling pointer): 0 allocs.
      const PlacedObject* freedPtr = nullptr;
      {
        auto ephemeral = std::make_unique<TestVob>(world, -999.f, 0.f, -999.f, false);
        freedPtr = ephemeral.get();
        }
      TestVob missing(world, 9999.f, 0.f, 9999.f, false);
      uint64_t acCnt = 0, acByt = 0;
      {
        ScopedAllocCounter ac(acCnt, acByt);
        for(size_t i = 0; i < N; ++i)
          CHECK(idx.hasObject(&vobs[i]));
        CHECK(!idx.hasObject(nullptr));
        CHECK(!idx.hasObject(tombstoneSentinel));
        CHECK(!idx.hasObject(&missing));
        CHECK(!idx.hasObject(freedPtr));
        }
      CHECK(acCnt == 0 && acByt == 0);

      // invalidate() preserves ptrTable validity (arr unchanged).
      idx.invalidate();
      CHECK(SpaceIndexContract::ptrTableValid(idx));
      CHECK(idx.hasObject(&vobs[0]) && idx.hasObject(&vobs[N - 1]));
      SpaceIndexContract::buildIndex(idx);

      // Warm-ptrTable del() including tombstone compaction: 0 heap allocations & exact parity.
      {
        ScopedAllocCounter ac(acCnt, acByt);
        for(size_t i = 0; i < 160; ++i)
          idx.del(&vobs[i]);
        idx.del(nullptr);
        idx.del(const_cast<PlacedObject*>(tombstoneSentinel));
        idx.del(&missing);
        }
      CHECK(acCnt == 0 && acByt == 0);
      CHECK(idx.size() == N - 160);
      for(size_t i = 0; i < 160; ++i)
        CHECK(!idx.hasObject(&vobs[i]));
      for(size_t i = 160; i < N; ++i)
        CHECK(idx.hasObject(&vobs[i]));

      // Duplicate pointer insertion/deletion above threshold preserves exact multiplicity,
      // including swap-popping a duplicate arr.back() when deleting a unique pointer.
      TestVob dup(world, 42.f, 42.f, 42.f, false);
      idx.add(&dup);
      idx.add(&dup);
      CHECK(idx.hasObject(&dup));
      CHECK(SpaceIndexContract::ptrTableValid(idx));
      // arr.back() is currently &dup (count == 2); deleting unique &vobs[160] triggers movedEntry->count != 1 fallback.
      idx.del(&vobs[160]);
      CHECK(!SpaceIndexContract::ptrTableValid(idx));
      CHECK(!idx.hasObject(&vobs[160]));
      CHECK(SpaceIndexContract::ptrTableValid(idx));
      CHECK(idx.hasObject(&dup));
      idx.del(&dup);
      CHECK(idx.hasObject(&dup));
      idx.del(&dup);
      CHECK(!idx.hasObject(&dup));

      // Shrinking back to <= 64 clears ptrTable cleanly; re-growing > 64 rebuilds cleanly; clear() invalidates warm table.
      for(size_t i = 161; i < N - 32; ++i)
        idx.del(&vobs[i]);
      CHECK(idx.size() == 32);
      CHECK(!SpaceIndexContract::ptrTableValid(idx));
      for(size_t i = N - 32; i < N; ++i)
        CHECK(idx.hasObject(&vobs[i]));

      for(size_t i = 0; i < 48; ++i)
        idx.add(&vobs[i]);
      CHECK(idx.size() == 80);
      CHECK(idx.hasObject(&vobs[47]));
      CHECK(SpaceIndexContract::ptrTableValid(idx));
      CHECK(idx.hasObject(&vobs[N - 1]));

      idx.clear();
      CHECK(idx.size() == 0);
      CHECK(!SpaceIndexContract::ptrTableValid(idx));
      CHECK(!idx.hasObject(&vobs[47]));
      CHECK(!idx.hasObject(&vobs[N - 1]));
      }

    // 10k paired A/B/B/A microbenchmark: baseline linear hasObject vs O(1) BaseSpaceIndex::hasObject.
    {
      constexpr size_t N10k = 10000;
      constexpr size_t QBatch = 256;
      constexpr size_t BenchRounds = 40;
      std::deque<TestVob> vobs;
      TestSpaceIndex idx;
      for(size_t i = 0; i < N10k; ++i) {
        vobs.emplace_back(world, float((i % 100) * 50), 0.f, float((i / 100) * 50), false);
        idx.add(&vobs.back());
        }
      TestVob missingA(world, -1.f, -1.f, -1.f, false);
      TestVob missingB(world, -2.f, -2.f, -2.f, false);
      // Warm ptrTable once before timed steady-state loop.
      CHECK(idx.hasObject(&vobs[N10k - 1]));
      CHECK(SpaceIndexContract::ptrTableValid(idx));

      std::vector<const PlacedObject*> queries;
      queries.reserve(QBatch);
      for(size_t q = 0; q < QBatch; ++q) {
        if((q & 3u) == 3u)
          queries.push_back((q & 4u) ? &missingA : &missingB);
        else
          queries.push_back(&vobs[(N10k - 1u) - (q * 31u) % N10k]);
        }

      std::vector<double> beforeUs, afterUs;
      beforeUs.reserve(BenchRounds);
      afterUs.reserve(BenchRounds);
      for(size_t r = 0; r < BenchRounds; ++r) {
        auto runBefore = [&]() {
          const auto t0 = Clock::now();
          uint64_t hits = 0;
          for(const PlacedObject* q : queries)
            hits += SpaceIndexContract::baselineHasObject(idx, q) ? 1u : 0u;
          const auto t1 = Clock::now();
          benchCountSink = hits;
          beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
          };
        auto runAfter = [&]() {
          const auto t0 = Clock::now();
          uint64_t hits = 0;
          for(const PlacedObject* q : queries)
            hits += idx.hasObject(q) ? 1u : 0u;
          const auto t1 = Clock::now();
          benchCountSink = hits;
          afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
          };
        if((r & 1u) == 0u) {
          runBefore();
          runAfter();
          } else {
          runAfter();
          runBefore();
          }
        }
      std::sort(beforeUs.begin(), beforeUs.end());
      std::sort(afterUs.begin(), afterUs.end());
      const double bMed = beforeUs[beforeUs.size() / 2];
      const double bP95 = beforeUs[size_t(0.95 * double(beforeUs.size() - 1))];
      const double aMed = afterUs[afterUs.size() / 2];
      const double aP95 = afterUs[size_t(0.95 * double(afterUs.size() - 1))];
      std::printf("BENCH hasObject_256q N=%zu rounds=%zu "
                  "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                  N10k, BenchRounds, bMed, bP95, aMed, aP95);
      std::fflush(stdout);
      }
    }
  }

void testBaseSpaceIndexDynamicRangePruning(World& world) {
  constexpr size_t kDynCount    = 1000;
  constexpr size_t kStaticCount = 500;

  std::deque<TestVob> dynVobs;
  std::deque<TestVob> staticVobs;
  std::mt19937 rng(0xD91A41C5u);
  std::uniform_real_distribution<float> xzDist(-20000.f, 20000.f);
  std::uniform_real_distribution<float> yDist(-200.f, 200.f);

  for(size_t i = 0; i < kDynCount; ++i)
    dynVobs.emplace_back(world, xzDist(rng), yDist(rng), xzDist(rng), true);

  for(size_t i = 0; i < kStaticCount; ++i) {
    float x = xzDist(rng);
    float z = xzDist(rng);
    // Keep static entries away from the negative-qR probe origin {99999, 0, 99999}.
    if(x > 90000.f)
      x = -x;
    staticVobs.emplace_back(world, x, yDist(rng), z, false);
    }

  TestSpaceIndex idx;
  for(auto& v : dynVobs)
    idx.add(&v);
  for(auto& v : staticVobs)
    idx.add(&v);

  SpaceIndexContract::buildIndex(idx);
  CHECK(!SpaceIndexContract::dirty(idx));
  CHECK(SpaceIndexContract::dynamic(idx).size() == kDynCount);
  CHECK(SpaceIndexContract::index(idx).size() == kStaticCount);

  const Tempest::Vec3 localQuery{2500.f, 50.f, -2500.f};
  // Move 50 dynamic entries in-place into localQuery (including exact qR=1675 boundary for R=1000) without invalidate().
  for(size_t i = 0; i < 50; ++i) {
    if(i == 0)
      dynVobs[i].setPos(localQuery.x + 1675.f, localQuery.y, localQuery.z);
    else
      dynVobs[i].setPos(localQuery.x + static_cast<float>(i % 7u) * 35.f - 105.f,
                        localQuery.y,
                        localQuery.z + static_cast<float>(i / 7u) * 35.f - 105.f);
    }
  // Move another 50 dynamic entries out to a distant corner without invalidate().
  for(size_t i = 50; i < 100; ++i)
    dynVobs[i].setPos(-18000.f - static_cast<float>(i), 0.f, 18000.f + static_cast<float>(i));

  CHECK(!SpaceIndexContract::dirty(idx));

  auto bruteForceBaseSpace = [&](const Tempest::Vec3& p, float R) -> std::vector<PlacedObject*> {
    std::vector<PlacedObject*> out;
    const double qR  = double(R) + 675.0;
    const double qR2 = qR * qR;
    for(auto& v : dynVobs) {
      if(qR >= 0.0 && double((v.position() - p).quadLength()) <= qR2)
        out.push_back(&v);
      }
    for(auto& v : staticVobs) {
      if(double((v.position() - p).quadLength()) <= qR2)
        out.push_back(&v);
      }
    return out;
    };

  struct DynQuery {
    Tempest::Vec3 pos;
    float         radius;
    };
  const DynQuery queries[] = {
    {localQuery, 0.f},
    {localQuery, 500.f},
    {localQuery, 1000.f},
    {{-18000.f, 0.f, 18000.f}, 500.f},
    {{-15000.f, 0.f, 15000.f}, 500.f},
    {{0.f, 0.f, 0.f}, 500.f},
    {{99999.f, 0.f, 99999.f}, -700.f},
    };
  for(const auto& q : queries) {
    const auto got      = collectOptimizedFind(idx, q.pos, q.radius);
    const auto expected = bruteForceBaseSpace(q.pos, q.radius);
    checkMultisetEqual(expected, got, "base_spaceindex_dyn_1000_moved");
    if(q.radius == 500.f)
      CHECK(got.size() < 200u);
    }
  CHECK(collectOptimizedFind(idx, {99999.f, 0.f, 99999.f}, -700.f).empty());

  // Warm 0-alloc check with stack-local callback.
  struct StackHits final {
    std::array<PlacedObject*, 256> ptrs{};
    size_t                         count = 0;
    };
  StackHits hits{};
  uint64_t  allocCnt = 0;
  uint64_t  allocByt = 0;
  {
    ScopedAllocCounter ac(allocCnt, allocByt);
    idx.find(localQuery, 500.f, [&](PlacedObject& obj) {
      if(hits.count < hits.ptrs.size())
        hits.ptrs[hits.count] = &obj;
      ++hits.count;
      });
  }
  CHECK(allocCnt == 0 && allocByt == 0);
  CHECK(hits.count == bruteForceBaseSpace(localQuery, 500.f).size());
  }

size_t countGlobalExtentInteractionVisited(std::vector<InteractionIndex::Bounds> entries,
                                           const Tempest::Vec3& p,
                                           float radius) {
  if(entries.empty())
    return 0;
  float extent = 0.f;
  for(const auto& e : entries)
    if(e.radius > extent)
      extent = e.radius;

  auto axisOf = [](const Tempest::Vec3& v, unsigned axis) -> float {
    return axis == 0u ? v.x : (axis == 1u ? v.y : v.z);
    };
  auto buildRec = [&](auto& self, size_t lo, size_t len, unsigned axis) -> void {
    if(len <= 1u)
      return;
    const size_t mid = len / 2u;
    std::nth_element(entries.begin() + static_cast<std::ptrdiff_t>(lo),
                     entries.begin() + static_cast<std::ptrdiff_t>(lo + mid),
                     entries.begin() + static_cast<std::ptrdiff_t>(lo + len),
                     [&](const InteractionIndex::Bounds& a, const InteractionIndex::Bounds& b) {
                       return axisOf(a.center, axis) < axisOf(b.center, axis);
                       });
    const unsigned nextAxis = (axis + 1u) % 3u;
    if(mid > 0u)
      self(self, lo, mid, nextAxis);
    if(mid + 1u < len)
      self(self, lo + mid + 1u, len - mid - 1u, nextAxis);
    };
  buildRec(buildRec, 0u, entries.size(), 0u);

  const double qR = double(radius) + double(extent);
  size_t visited = 0;
  auto visitRec = [&](auto& self, size_t lo, size_t len, unsigned axis) -> void {
    if(len == 0u)
      return;
    const size_t mid = len / 2u;
    const auto&  node = entries[lo + mid];
    ++visited;
    const double delta    = double(axisOf(p, axis)) - double(axisOf(node.center, axis));
    const unsigned nextAx = (axis + 1u) % 3u;
    if(delta <= qR && mid > 0u)
      self(self, lo, mid, nextAx);
    if(delta >= -qR && mid + 1u < len)
      self(self, lo + mid + 1u, len - mid - 1u, nextAx);
    };
  visitRec(visitRec, 0u, entries.size(), 0u);
  return visited;
  }

void testInteractionIndexLargeOutlierAndDirectDispatch(Gothic& gothic) {
  auto bruteForceInteractionFind = [](const std::vector<InteractionIndex::Bounds>& all,
                                      const Tempest::Vec3& p,
                                      float radius) -> std::vector<modkit::EntityId> {
    std::vector<modkit::EntityId> out;
    if(!(radius == radius) || !(p.x == p.x) || !(p.y == p.y) || !(p.z == p.z))
      return out;
    for(const auto& e : all) {
      const double reach = double(radius) + double(e.radius);
      const double dx = double(p.x) - double(e.center.x);
      const double dy = double(p.y) - double(e.center.y);
      const double dz = double(p.z) - double(e.center.z);
      if(reach >= 0.0 && (dx * dx + dy * dy + dz * dz) <= reach * reach)
        out.push_back(e.id);
      }
    return out;
    };

  auto checkIdMultiset = [](std::vector<modkit::EntityId> a,
                            std::vector<modkit::EntityId> b,
                            const char* label) {
    auto cmp = [](const modkit::EntityId& x, const modkit::EntityId& y) { return x.raw < y.raw; };
    std::sort(a.begin(), a.end(), cmp);
    std::sort(b.begin(), b.end(), cmp);
    auto eq = [](const modkit::EntityId& x, const modkit::EntityId& y) { return x.raw == y.raw; };
    if(a.size() != b.size() || !std::equal(a.begin(), a.end(), b.begin(), eq)) {
      std::fprintf(stderr, "EntityId multiset mismatch in %s: lhs=%zu rhs=%zu\n", label, a.size(), b.size());
      CHECK(false);
      }
    };

  // 1) Empty index & invalidate() semantics.
  {
    InteractionIndex emptyIdx;
    CHECK(!emptyIdx.valid());
    std::vector<modkit::EntityId> ids;
    std::vector<Interactive*>     targets;
    {
      SpaceIndexContract::QueryProbeGuard qpg;
      emptyIdx.find({0.f, 0.f, 0.f}, 1000.f, [&](modkit::EntityId id) { ids.push_back(id); });
      emptyIdx.findTargets({0.f, 0.f, 0.f}, 1000.f, [&](Interactive& it) { targets.push_back(&it); });
      CHECK(qpg.probe.nodesVisited == 0);
      CHECK(qpg.probe.candidatesMatched == 0);
    }
    CHECK(ids.empty());
    CHECK(targets.empty());

    emptyIdx.rebuild({{modkit::EntityId{1u}, {0.f, 0.f, 0.f}, 500.f, nullptr}});
    CHECK(emptyIdx.valid());
    emptyIdx.invalidate();
    CHECK(!emptyIdx.valid());
    {
      SpaceIndexContract::QueryProbeGuard qpg;
      emptyIdx.find({0.f, 0.f, 0.f}, 1000.f, [&](modkit::EntityId id) { ids.push_back(id); });
      CHECK(qpg.probe.nodesVisited == 0);
    }
    CHECK(ids.empty());
  }

  // 2) M = 5,000 interactives across [-50000, 50000] XZ + large-radius outlier at (-45000, 0, -45000).
  {
    constexpr size_t kM = 5000;
    std::vector<InteractionIndex::Bounds> entries;
    entries.reserve(kM + 1u);
    std::mt19937 rng(0x147E4AC7u);
    std::uniform_real_distribution<float> xzDist(-50000.f, 50000.f);
    std::uniform_real_distribution<float> yDist(-500.f, 500.f);
    for(size_t i = 0; i < kM; ++i) {
      entries.push_back(InteractionIndex::Bounds{
        modkit::EntityId{uint64_t(i + 1u)},
        Tempest::Vec3{xzDist(rng), yDist(rng), xzDist(rng)},
        675.f + static_cast<float>((i % 7u) * 60u),
        nullptr
        });
      }
    const modkit::EntityId outlierId{uint64_t(kM + 1u)};
    entries.push_back(InteractionIndex::Bounds{
      outlierId,
      Tempest::Vec3{-45000.f, 0.f, -45000.f},
      50000.f,
      nullptr
      });

    InteractionIndex idx;
    idx.rebuild(entries);
    CHECK(idx.valid());

    auto queryIndex = [&](const Tempest::Vec3& p, float r, SpaceIndexContract::QueryProbe* outProbe = nullptr) {
      std::vector<modkit::EntityId> out;
      SpaceIndexContract::QueryProbeGuard qpg;
      idx.find(p, r, [&](modkit::EntityId id) { out.push_back(id); });
      if(outProbe != nullptr)
        *outProbe = qpg.probe;
      return out;
      };

    // Hit the outlier.
    {
      const Tempest::Vec3 pHit{-35000.f, 0.f, -35000.f};
      const auto got = queryIndex(pHit, 1000.f);
      const auto exp = bruteForceInteractionFind(entries, pHit, 1000.f);
      checkIdMultiset(exp, got, "interaction_5k_hit_outlier");
      CHECK(std::any_of(got.begin(), got.end(), [&](modkit::EntityId id) { return id.raw == outlierId.raw; }));
    }

    // Outlier AABB overlaps {0, 0, 0} (max=5000), but Euclidean distance 63639.6 > 51000 -> outlier excluded.
    {
      const Tempest::Vec3 pMissSphere{0.f, 0.f, 0.f};
      const auto got = queryIndex(pMissSphere, 1000.f);
      const auto exp = bruteForceInteractionFind(entries, pMissSphere, 1000.f);
      checkIdMultiset(exp, got, "interaction_5k_miss_outlier_sphere");
      CHECK(std::none_of(got.begin(), got.end(), [&](modkit::EntityId id) { return id.raw == outlierId.raw; }));
    }

    // Far away from outlier at (40000, 0, 40000): strictly pruned (< 10% of M and << global-extent baseline).
    {
      const Tempest::Vec3 pFar{40000.f, 0.f, 40000.f};
      SpaceIndexContract::QueryProbe probe{};
      const auto got = queryIndex(pFar, 1000.f, &probe);
      const auto exp = bruteForceInteractionFind(entries, pFar, 1000.f);
      checkIdMultiset(exp, got, "interaction_5k_far_from_outlier");
      CHECK(std::none_of(got.begin(), got.end(), [&](modkit::EntityId id) { return id.raw == outlierId.raw; }));
      CHECK(probe.candidatesMatched == got.size());
      CHECK(probe.nodesVisited < entries.size() / 10u);
      const size_t globalVisited = countGlobalExtentInteractionVisited(entries, pFar, 1000.f);
      CHECK(probe.nodesVisited * 5u < globalVisited);
    }

    // Scattered multi-point / multi-radius parity + zero/negative/NaN guards.
    const Tempest::Vec3 pts[] = {
      {-45000.f, 0.f, -45000.f},
      {-20000.f, 200.f, 15000.f},
      {12500.f, -150.f, -22000.f},
      {48000.f, 0.f, -48000.f},
      entries[123].center,
      };
    for(const auto& p : pts) {
      for(float r : {-100000.f, -1.f, 0.f, 500.f, 1500.f, 4000.f}) {
        const auto got = queryIndex(p, r);
        const auto exp = bruteForceInteractionFind(entries, p, r);
        checkIdMultiset(exp, got, "interaction_5k_grid");
        }
      }

    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    for(const auto& bad : {std::pair<Tempest::Vec3, float>{{0.f, 0.f, 0.f}, nanVal},
                           std::pair<Tempest::Vec3, float>{{nanVal, 0.f, 0.f}, 1000.f},
                           std::pair<Tempest::Vec3, float>{{0.f, nanVal, 0.f}, 1000.f},
                           std::pair<Tempest::Vec3, float>{{0.f, 0.f, nanVal}, 1000.f}}) {
      SpaceIndexContract::QueryProbe probe{};
      const auto got = queryIndex(bad.first, bad.second, &probe);
      CHECK(got.empty());
      CHECK(probe.nodesVisited == 0);
      }
  }

  // 3) Large-coordinate (~100,000 cm) exact boundary `dist == radius + node.radius` and negative/NaN entry radii.
  {
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    const std::vector<InteractionIndex::Bounds> boundaryEntries = {
      {modkit::EntityId{1u}, {100000.f, 0.f, 100000.f}, 120.f, nullptr},
      {modkit::EntityId{2u}, {100000.f, 100000.f, 100000.f}, 100.f, nullptr},
      {modkit::EntityId{3u}, {131072.f, 0.f, 131072.f}, 0.25f, nullptr},
      {modkit::EntityId{4u}, {100000.f, 0.f, 100000.f}, -5.f, nullptr},
      {modkit::EntityId{5u}, {100000.f, 0.f, 100000.f}, nanVal, nullptr},
      };
    InteractionIndex bIdx;
    bIdx.rebuild(boundaryEntries);

    struct BoundaryCase {
      Tempest::Vec3 p;
      float         r;
      };
    const BoundaryCase cases[] = {
      {{100300.f, 0.f, 100400.f}, 380.f},       // dist=500 == 380+120 exact hit
      {{100301.f, 0.f, 100400.f}, 380.f},       // dist>500 miss
      {{100200.f, 100400.f, 100400.f}, 500.f},  // 3D dist=600 == 500+100 exact hit
      {{131072.5f, 0.f, 131072.f}, 0.25f},      // dist=0.5 == 0.25+0.25 exact hit at 131072 cm
      {{100000.f, 0.f, 100000.f}, 4.f},         // negative/NaN entry radii skipped
      {{100000.f, 0.f, 100000.f}, 0.f},
      };
    for(const auto& c : cases) {
      std::vector<modkit::EntityId> got;
      bIdx.find(c.p, c.r, [&](modkit::EntityId id) { got.push_back(id); });
      const auto exp = bruteForceInteractionFind(boundaryEntries, c.p, c.r);
      checkIdMultiset(exp, got, "interaction_boundary_100k");
      }

    // Float-vs-double monotonicity regression: (-0.001f, 0, 0) queried at (100000.f, 0, 0) with r=100000.f
    // must be rejected (dist = 100000.001 > 100000.0) both alone (0 hits) and when a sibling at (1.f, 0, 0)
    // expands subMax[0] to 1.0 (only entity 11 at dist = 99999.0 hits; entity 10 stays absent).
    const Tempest::Vec3 qMono{100000.f, 0.f, 0.f};
    constexpr float     rMono = 100000.f;
    const std::vector<InteractionIndex::Bounds> soloEntry = {
      {modkit::EntityId{10u}, {-0.001f, 0.f, 0.f}, 0.f, nullptr},
      };
    const std::vector<InteractionIndex::Bounds> withSiblingEntries = {
      {modkit::EntityId{10u}, {-0.001f, 0.f, 0.f}, 0.f, nullptr},
      {modkit::EntityId{11u}, {1.f, 0.f, 0.f}, 0.f, nullptr},
      };
    InteractionIndex soloIdx;
    soloIdx.rebuild(soloEntry);
    std::vector<modkit::EntityId> soloGot;
    soloIdx.find(qMono, rMono, [&](modkit::EntityId id) { soloGot.push_back(id); });
    CHECK(soloGot.empty());
    checkIdMultiset(bruteForceInteractionFind(soloEntry, qMono, rMono), soloGot, "interaction_mono_solo");

    InteractionIndex sibIdx;
    sibIdx.rebuild(withSiblingEntries);
    std::vector<modkit::EntityId> sibGot;
    sibIdx.find(qMono, rMono, [&](modkit::EntityId id) { sibGot.push_back(id); });
    CHECK(sibGot.size() == 1u && sibGot[0].raw == 11u);
    checkIdMultiset(bruteForceInteractionFind(withSiblingEntries, qMono, rMono), sibGot, "interaction_mono_sibling");
  }

  // 4) Live World with M = 5,000 interactives + large-radius outlier:
  //    findTargets vs find + findInteractiveByEntityId parity, QueryProbe reduction, and 0-alloc warm queries.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world == nullptr || hero == nullptr)
      return;

    auto& wobj = SpaceIndexContract::wobj(*world);
    constexpr size_t kM = 5000;
    for(size_t i = 0; i < kM; ++i) {
      const size_t gx = i % 100u;
      const size_t gz = i / 100u;
      const float  x  = -50000.f + static_cast<float>(gx) * 1000.f;
      const float  z  = -50000.f + static_cast<float>(gz) * 2000.f;
      const float  y  = 100.f;
      world->addPlacement(WorldFixture::makeMob(*world, uint32_t(20000u + i), "empty_game:test_anvil", x, y, z), true);
      }
    // Add 1 nearby interactive inside meadow.zen terrain bounds for World::findInteractive(*hero) 0-alloc check.
    world->addPlacement(WorldFixture::makeMob(*world, 29999u, "empty_game:test_anvil", 1070.f, 100.f, 1000.f), true);
    Interactive* nearMob = world->mobsiById(uint32_t(wobj.mobsiCount() - 1u));
    // Add 1 large-radius outlier at (-45000, 100, -45000) with radius=25000 (extendedSearchRadius=50000).
    world->addPlacement(WorldFixture::makeMob(*world, 30000u, "empty_game:test_anvil", -45000.f, 100.f, -45000.f, false, 25000.f), true);
    Interactive* outlierMob = world->mobsiById(uint32_t(wobj.mobsiCount() - 1u));
    CHECK(nearMob != nullptr && outlierMob != nullptr);
    CHECK(wobj.mobsiCount() >= kM + 2u);

    const auto& interactions = SpaceIndexContract::interactions(wobj);
    CHECK(!interactions.valid());

    // Warm interactions index via availableMob and verify tree size.
    hero->setPosition(40000.f, 100.f, 40000.f);
    hero->updateTransform();
    Interactive* farFound = world->availableMob(*hero, "BSANVIL");
    CHECK(farFound != nullptr);
    CHECK(interactions.valid());
    CHECK(SpaceIndexContract::interactionTreeSize(interactions) == wobj.mobsiCount());

    // Parity between InteractionIndex::findTargets (Interactive&) and find (EntityId) + findInteractiveByEntityId.
    const Tempest::Vec3 checkPts[] = {
      {-35000.f, 100.f, -35000.f}, // hits outlier
      {0.f, 100.f, 0.f},           // outlier AABB overlap, sphere miss
      {40000.f, 100.f, 40000.f},   // far from outlier
      {1000.f, 100.f, 1000.f},     // inside meadow terrain
      };
    for(const auto& p : checkPts) {
      std::vector<Interactive*> viaFind;
      std::vector<Interactive*> viaTargets;
      interactions.find(p, 1000.f, [&](modkit::EntityId id) {
        Interactive* it = world->findInteractiveByEntityId(id);
        CHECK(it != nullptr);
        if(it != nullptr)
          viaFind.push_back(it);
        });
      interactions.findTargets(p, 1000.f, [&](Interactive& it) {
        viaTargets.push_back(&it);
        });
      checkMultisetEqual(viaFind, viaTargets, "live_interaction_find_vs_findTargets");
      }

    // Verify pruned traversal away from outlier via QueryProbeGuard.
    {
      SpaceIndexContract::QueryProbeGuard qpg;
      size_t hits = 0;
      interactions.findTargets({40000.f, 100.f, 40000.f}, 1000.f, [&](Interactive&) { ++hits; });
      CHECK(hits > 0u);
      CHECK(qpg.probe.nodesVisited < wobj.mobsiCount() / 10u);
    }

    // Warm World::findInteractive and World::availableMob at (1000, 100, 1000),
    // then verify 0 heap allocations inside ScopedAllocCounter.
    hero->setPosition(1000.f, 100.f, 1000.f);
    hero->setDirection(0.f);
    hero->updateTransform();
    Interactive* warmFi = world->findInteractive(*hero);
    CHECK(warmFi == nearMob);
    Interactive* warmAvail = world->availableMob(*hero, "BSANVIL");
    CHECK(warmAvail != nullptr);

    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      size_t idCount     = 0;
      size_t targetCount = 0;
      ScopedAllocCounter ac(allocCnt, allocByt);
      interactions.find({40000.f, 100.f, 40000.f}, 1000.f, [&](modkit::EntityId) { ++idCount; });
      interactions.findTargets({40000.f, 100.f, 40000.f}, 1000.f, [&](Interactive&) { ++targetCount; });
      Interactive* avail = world->availableMob(*hero, "BSANVIL");
      Interactive* fi    = world->findInteractive(*hero);
      CHECK(idCount > 0u && idCount == targetCount);
      CHECK(avail != nullptr);
      CHECK(fi == nearMob);
    }
    CHECK(allocCnt == 0 && allocByt == 0);
  }

  // 5) WorldObjects::load must invalidate `interactions` when an interactive moved between save & load.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world == nullptr || hero == nullptr)
      return;

    auto& wobj = SpaceIndexContract::wobj(*world);
    const Tempest::Vec3 savedPos{500.f, 100.f, 500.f};
    const Tempest::Vec3 movedPos{5000.f, 100.f, 5000.f};
    world->addPlacement(WorldFixture::makeMob(*world, 40001u, "empty_game:test_anvil", savedPos.x, savedPos.y, savedPos.z), true);
    Interactive* mob = world->mobsiById(uint32_t(wobj.mobsiCount() - 1u));
    CHECK(mob != nullptr);
    if(mob == nullptr)
      return;

    std::vector<uint8_t> saveBytes;
    {
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "Interaction Load Invalidation", emptyThumb);
    }
    CHECK(!saveBytes.empty());

    // Move the interactive without reloading and warm interactions at movedPos.
    auto movedMat = Tempest::Matrix4x4::mkIdentity();
    movedMat.translate(movedPos.x, movedPos.y, movedPos.z);
    mob->setLocalTransform(movedMat);
    hero->setPosition(movedPos);
    hero->updateTransform();
    CHECK(world->availableMob(*hero, "BSANVIL") == mob);
    CHECK(SpaceIndexContract::interactions(wobj).valid());
    hero->setPosition(savedPos);
    hero->updateTransform();
    CHECK(world->availableMob(*hero, "BSANVIL") == nullptr);

    // Reload saved world: WorldObjects::load must invalidate `interactions` and restore mob to savedPos.
    {
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      const auto         hdr = SaveGameHeader::load(fin, nullptr);
      CHECK(hdr.isCompatible());
      world->load(fin);
    }
    CHECK(!SpaceIndexContract::interactions(wobj).valid());

    hero = world->player();
    CHECK(hero != nullptr);
    if(hero != nullptr) {
      hero->setPosition(savedPos);
      hero->updateTransform();
      CHECK(world->availableMob(*hero, "BSANVIL") == mob);
      hero->setPosition(movedPos);
      hero->updateTransform();
      CHECK(world->availableMob(*hero, "BSANVIL") == nullptr);
      }
  }
  }

void testDetectItemScratchAndAlloc(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto& wobj = SpaceIndexContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  const Tempest::Vec3 center{3000.f, 100.f, 3000.f};
  const Tempest::Vec3 farCenter{-3000.f, 100.f, -3000.f};

  for(size_t i = 0; i < 64u; ++i) {
    const float dx = static_cast<float>(i % 8u) * 45.f - 160.f;
    const float dz = static_cast<float>(i / 8u) * 45.f - 160.f;
    Item* it = world->addItem((i % 2u == 0u) ? bladeSym : herbSym,
                              Tempest::Vec3{center.x + dx, center.y, center.z + dz});
    CHECK(it != nullptr);
    }
  for(size_t i = 0; i < 16u; ++i) {
    auto mat = Tempest::Matrix4x4::mkIdentity();
    mat.translate(center.x + static_cast<float>(i % 4u) * 60.f - 90.f,
                  center.y,
                  center.z + static_cast<float>(i / 4u) * 60.f - 90.f);
    Item* dyn = world->addItemDyn(bladeSym, mat, size_t(-1));
    CHECK(dyn != nullptr && dyn->isDynamic());
    }
  // Exact boundary at dist == 500.f (strict `<` excludes it at r=500, includes it at r=600).
  Item* boundaryIt = world->addItem(herbSym, Tempest::Vec3{center.x + 300.f, center.y, center.z + 400.f});
  CHECK(boundaryIt != nullptr);

  // Far cluster for re-entrant query & pruning checks.
  for(size_t i = 0; i < 20u; ++i) {
    Item* fit = world->addItem((i % 2u == 0u) ? bladeSym : herbSym,
                               Tempest::Vec3{farCenter.x + static_cast<float>(i % 5u) * 40.f,
                                             farCenter.y,
                                             farCenter.z + static_cast<float>(i / 5u) * 40.f});
    CHECK(fit != nullptr);
    }

  auto bruteForceDetectItems = [&](const Tempest::Vec3& c, float r) -> std::vector<Item*> {
    std::vector<Item*> out;
    if(!(r > 0.f))
      return out;
    const float maxDist = r * r;
    for(size_t i = 0; i < wobj.itmCount(); ++i) {
      Item& it = wobj.itm(i);
      if((it.position() - c).quadLength() < maxDist)
        out.push_back(&it);
      }
    return out;
    };

  // Warm detectItem once so BaseSpaceIndex and detectItemHitsScratch are ready.
  {
    size_t warmCount = 0;
    world->detectItem(center, 1000.f, [&](Item&) { ++warmCount; });
    CHECK(warmCount == 81u);
    CHECK(!SpaceIndexContract::detectItemHitsInUse(wobj));
    CHECK(SpaceIndexContract::detectItemHitsScratch(wobj).empty());
    CHECK(SpaceIndexContract::detectItemHitsScratch(wobj).capacity() >= 81u);
  }

  // SBO-sized lambda capture (<= 16 B) so std::function itself does not heap-allocate.
  struct DetectAccum final {
    std::array<Item*, 128> hits{};
    size_t                 count = 0;
    };
  DetectAccum accum{};
  DetectAccum* const accumPtr = &accum;
  auto sboCb = [accumPtr](Item& it) {
    if(accumPtr->count < accumPtr->hits.size())
      accumPtr->hits[accumPtr->count] = &it;
    ++accumPtr->count;
    };
  static_assert(sizeof(sboCb) <= sizeof(void*) * 2u, "Lambda capture must fit in std::function SBO");

  const float nanVal = std::numeric_limits<float>::quiet_NaN();
  for(float r : {500.f, 600.f, 1000.f, 0.f, -10.f, nanVal}) {
    accum.count = 0;
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      world->detectItem(center, r, sboCb);
    }
    CHECK(allocCnt == 0 && allocByt == 0);
    CHECK(!SpaceIndexContract::detectItemHitsInUse(wobj));
    CHECK(SpaceIndexContract::detectItemHitsScratch(wobj).empty());

    std::vector<Item*> got(accum.hits.begin(), accum.hits.begin() + static_cast<std::ptrdiff_t>(accum.count));
    const auto         exp = bruteForceDetectItems(center, r);
    checkMultisetEqual(exp, got, "detectItem_sbo_parity");
    }

  // Re-entrant detectItem inside callback.
  {
    std::vector<Item*> outerHits;
    std::vector<Item*> innerHits;
    bool               ranInner = false;
    world->detectItem(center, 1000.f, [&](Item& outerIt) {
      CHECK(SpaceIndexContract::detectItemHitsInUse(wobj));
      if(!ranInner) {
        ranInner = true;
        world->detectItem(farCenter, 1000.f, [&](Item& innerIt) {
          innerHits.push_back(&innerIt);
          });
        CHECK(SpaceIndexContract::detectItemHitsInUse(wobj));
        }
      outerHits.push_back(&outerIt);
      });
    CHECK(ranInner);
    CHECK(!SpaceIndexContract::detectItemHitsInUse(wobj));
    CHECK(SpaceIndexContract::detectItemHitsScratch(wobj).empty());
    checkMultisetEqual(bruteForceDetectItems(center, 1000.f), outerHits, "detectItem_reentrant_outer");
    checkMultisetEqual(bruteForceDetectItems(farCenter, 1000.f), innerHits, "detectItem_reentrant_inner");
  }

  // Exception-safety: throwing inside callback must release detectItemHitsInUse and clear detectItemHitsScratch.
  {
    struct DetectAbortException final : std::runtime_error {
      using std::runtime_error::runtime_error;
      };
    bool caught = false;
    try {
      world->detectItem(center, 1000.f, [&](Item&) {
        CHECK(SpaceIndexContract::detectItemHitsInUse(wobj));
        throw DetectAbortException("detectItem abort");
        });
      CHECK(false);
      }
    catch(const DetectAbortException&) {
      caught = true;
      }
    CHECK(caught);
    CHECK(!SpaceIndexContract::detectItemHitsInUse(wobj));
    CHECK(SpaceIndexContract::detectItemHitsScratch(wobj).empty());

    accum.count = 0;
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocByt);
      world->detectItem(center, 1000.f, sboCb);
    }
    CHECK(allocCnt == 0 && allocByt == 0);
    std::vector<Item*> got(accum.hits.begin(), accum.hits.begin() + static_cast<std::ptrdiff_t>(accum.count));
    checkMultisetEqual(bruteForceDetectItems(center, 1000.f), got, "detectItem_post_exception_0alloc");
  }
  }

} // namespace

int main() {
  // Touch TLS alloc tracker early before any measured scopes.
  g_allocTracker.active = false;

  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_spaceindex_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-spaceindex-contract",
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
        testLayoutAndInvariants(*world);
        testEquivalenceMatrix(*world);
        testBuildEntryParityVsV3(*world);
        testBaseSpaceIndexDynamicRangePruning(*world);
        runPairedBenchmarks(*world);
        }
    }

    testConsumersNonTied(gothic);
    testConsumersTiedAudit(gothic);
    testWakeOnTheWay(gothic);
    testInteractionIndexLargeOutlierAndDirectDispatch(gothic);
    testDetectItemScratchAndAlloc(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-spaceindex-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-spaceindex-contract: ALL PASSED\n");
  return 0;
  }
