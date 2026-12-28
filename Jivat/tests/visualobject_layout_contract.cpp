// Headless CPU-only contract test for #2708 (`VisualObjects::Object` cold-state extraction):
//   - Compile-time sizeof(VisualObjectsLayout::Object) <= 320 B, sizeof(VisualObjects::Object) <= 320 B,
//     type identity with VisualObjectsContractAccess::Object, kInvalidSideSlot == UINT32_MAX, and
//     nothrow-move traits on MorphState, DeformState, LevelBandState, TextureOwnerState, and Object
//   - Global operator new ScopedAllocCounter 0-alloc & 0-side-pool-alloc invariants across 320+ standard
//     Static / Movable / Animated / non-chunked Landscape objects in ObjectSlots
//   - ObjectSlots::trim() page-drop & dense slot address stability with 0 side-pool allocations
//   - Exact state parity, cross-object isolation, clean default-reset on free-list reuse (0 stale fields,
//     0 heap allocations after warmup), combined detachAll()/clear(), and InstanceStorage::Id release
//     across all 4 side pools (MorphState, DeformState, LevelBandState, TextureOwnerState)
//   - Multi-threaded concurrent read-only safety across mixed hot/cold objects in ObjectSlots + ColdPools
// (zero Gothic II assets, zero GPU/window, platform-layer only).

#include "graphics/visualobjects.h"
#include "graphics/visualobjectslayout.h"
#include "engineconstants.h"
#include "resources.h"
#include "resourcetypes.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

struct VisualObjectsContractAccess {
  using Object            = VisualObjects::Object;
  using MorphAnim         = VisualObjects::MorphAnim;
  using MorphState        = VisualObjects::MorphState;
  using DeformState       = VisualObjects::DeformState;
  using LevelBandState    = VisualObjects::LevelBandState;
  using TextureOwnerState = VisualObjects::TextureOwnerState;
  using ColdPools         = VisualObjects::ColdPools;
  using ObjectSlots       = VisualObjects::ObjectSlots;
  static constexpr uint32_t InvalidSideSlot = VisualObjects::InvalidSideSlot;
  static constexpr uint8_t  NoLevels        = VisualObjects::NoLevels;
  };

static_assert(sizeof(VisualObjectsLayout::Object) <= 320,
              "VisualObjectsLayout::Object must stay <= 320 bytes");
static_assert(sizeof(VisualObjectsContractAccess::Object) <= 320,
              "VisualObjects::Object must stay <= 320 bytes");
static_assert(std::is_same_v<VisualObjectsContractAccess::Object, VisualObjectsLayout::Object>,
              "VisualObjects::Object must alias VisualObjectsLayout::Object");
static_assert(VisualObjectsLayout::kInvalidSideSlot == UINT32_MAX,
              "kInvalidSideSlot must equal UINT32_MAX");
static_assert(VisualObjectsContractAccess::InvalidSideSlot == VisualObjectsLayout::kInvalidSideSlot,
              "VisualObjects::InvalidSideSlot must match kInvalidSideSlot");
static_assert(VisualObjectsContractAccess::NoLevels == VisualObjectsLayout::kNoLevels,
              "VisualObjects::NoLevels must match kNoLevels");
static_assert(VisualObjectsContractAccess::ObjectSlots::PageSize == 256,
              "ObjectSlots::PageSize expected to remain 256");

static_assert(std::is_nothrow_move_constructible_v<VisualObjectsLayout::MorphState> &&
              std::is_nothrow_move_assignable_v<VisualObjectsLayout::MorphState>,
              "MorphState must support nothrow move semantics");
static_assert(std::is_nothrow_move_constructible_v<VisualObjectsLayout::DeformState> &&
              std::is_nothrow_move_assignable_v<VisualObjectsLayout::DeformState>,
              "DeformState must support nothrow move semantics");
static_assert(std::is_nothrow_move_constructible_v<VisualObjectsLayout::LevelBandState> &&
              std::is_nothrow_move_assignable_v<VisualObjectsLayout::LevelBandState>,
              "LevelBandState must support nothrow move semantics");
static_assert(std::is_nothrow_move_constructible_v<VisualObjectsLayout::TextureOwnerState> &&
              std::is_nothrow_move_assignable_v<VisualObjectsLayout::TextureOwnerState>,
              "TextureOwnerState must support nothrow move semantics");
static_assert(std::is_nothrow_move_constructible_v<VisualObjectsLayout::Object> &&
              std::is_nothrow_move_assignable_v<VisualObjectsLayout::Object>,
              "VisualObjectsLayout::Object must support nothrow move semantics");

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_VOLAYOUT_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_VOLAYOUT_HAS_ASAN 1
#  else
#    define GOTHIC_VOLAYOUT_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_VOLAYOUT_HAS_ASAN 0
#endif

namespace {

constexpr bool kAllocCountingEnabled = (GOTHIC_VOLAYOUT_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_VOLAYOUT_HAS_ASAN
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
  const std::size_t rounded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(rounded, align);
#else
  void* p = std::aligned_alloc(align, rounded);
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
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = prevActive;
    g_allocTracker.count  = prevCount;
    g_allocTracker.bytes  = prevBytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;

  uint64_t count() const noexcept { return g_allocTracker.count; }
  };

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

using Access            = VisualObjectsContractAccess;
using Object            = Access::Object;
using MorphAnim         = Access::MorphAnim;
using MorphState        = Access::MorphState;
using DeformState       = Access::DeformState;
using LevelBandState    = Access::LevelBandState;
using TextureOwnerState = Access::TextureOwnerState;
using ColdPools         = Access::ColdPools;
using ObjectSlots       = Access::ObjectSlots;

template<class T>
bool bitsEqual(const T& a, const T& b) {
  static_assert(std::is_trivially_copyable_v<T>);
  return std::memcmp(&a, &b, sizeof(T)) == 0;
  }

bool vec3Equal(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return bitsEqual(a.x, b.x) && bitsEqual(a.y, b.y) && bitsEqual(a.z, b.z);
  }

bool texelEqual(const TexelDensity& a, const TexelDensity& b) {
  return bitsEqual(a.uvPerMetre, b.uvPerMetre) &&
         vec3Equal(a.min, b.min) &&
         vec3Equal(a.max, b.max) &&
         a.flat == b.flat;
  }

bool morphAnimEqual(const MorphAnim& a, const MorphAnim& b) {
  return a.id == b.id &&
         a.timeStart == b.timeStart &&
         a.timeUntil == b.timeUntil &&
         a.frame0 == b.frame0 &&
         a.frame1 == b.frame1 &&
         bitsEqual(a.intensity, b.intensity) &&
         bitsEqual(a.alpha, b.alpha) &&
         a.manual == b.manual;
  }

bool morphStateEqual(const MorphState& a, const MorphState& b) {
  for(size_t i = 0; i < MaxMorphLayers; ++i) {
    if(!morphAnimEqual(a.morphAnim[i], b.morphAnim[i]))
      return false;
    }
  return a.objMorphAnim.isEmpty() == b.objMorphAnim.isEmpty();
  }

bool deformStateEqual(const DeformState& a, const DeformState& b) {
  return a.objDeform.isEmpty() == b.objDeform.isEmpty() &&
         a.deformCount == b.deformCount &&
         a.deformFirst == b.deformFirst;
  }

bool levelBandStateEqual(const LevelBandState& a, const LevelBandState& b) {
  return a.bandInstance.isEmpty() == b.bandInstance.isEmpty() &&
         a.bandCluster == b.bandCluster &&
         a.bandReserve == b.bandReserve &&
         a.bandWord == b.bandWord &&
         a.bandCmd == b.bandCmd;
  }

bool textureOwnerStateEqual(const TextureOwnerState& a, const TextureOwnerState& b) {
  if(a.textureStamp != b.textureStamp ||
     !texelEqual(a.textureLocal, b.textureLocal) ||
     !texelEqual(a.textureTexel, b.textureTexel) ||
     !vec3Equal(a.textureAnchor, b.textureAnchor) ||
     !vec3Equal(a.texturePosition, b.texturePosition) ||
     a.textureNeed != b.textureNeed ||
     a.textureChunk != b.textureChunk ||
     a.textureSlot != b.textureSlot ||
     !bitsEqual(a.textureRadius, b.textureRadius) ||
     !bitsEqual(a.textureScale, b.textureScale) ||
     !bitsEqual(a.textureReach, b.textureReach) ||
     a.texturePlaced != b.texturePlaced ||
     a.textureScheduled != b.textureScheduled ||
     a.textureChunkRegistered != b.textureChunkRegistered ||
     a.textureLocalInitialized != b.textureLocalInitialized)
    return false;
  for(int r = 0; r < 3; ++r)
    for(int c = 0; c < 3; ++c)
      if(!bitsEqual(a.textureAxes[r][c], b.textureAxes[r][c]))
        return false;
  return true;
  }

MorphState makeMorphFixture(uint32_t seed) {
  MorphState s{};
  for(size_t l = 0; l < MaxMorphLayers; ++l) {
    const uint32_t v = seed * 17u + uint32_t(l) * 5u + 1u;
    auto& a = s.morphAnim[l];
    a.id        = size_t(v);
    a.timeStart = uint64_t(1000u + v * 13u);
    a.timeUntil = uint64_t(2500u + v * 29u);
    a.frame0    = v + 3u;
    a.frame1    = v + 4u;
    a.intensity = 0.25f + static_cast<float>((v % 7u)) * 0.1f;
    a.alpha     = 0.125f + static_cast<float>((v % 5u)) * 0.15f;
    a.manual    = (v % 2u) != 0u;
    }
  return s;
  }

DeformState makeDeformFixture(uint32_t seed) {
  DeformState s{};
  s.deformCount = 16u + seed * 3u;
  s.deformFirst = 4u + seed * 7u;
  return s;
  }

LevelBandState makeLevelBandFixture(uint32_t seed) {
  LevelBandState s{};
  s.bandCluster = 100u + seed * 11u;
  s.bandReserve = 8u + (seed % 32u);
  s.bandWord    = 0x10000000u + seed * 0x0101u;
  s.bandCmd     = uint16_t(1u + (seed % 200u));
  return s;
  }

TextureOwnerState makeTextureFixture(uint32_t seed) {
  TextureOwnerState s{};
  const float f = static_cast<float>(seed + 1u);
  s.textureStamp = uint64_t(9000u + seed * 31u);
  s.textureLocal = {1.5f + f * 0.05f, {f, f + 1.f, f + 2.f}, {f + 10.f, f + 11.f, f + 12.f}, (seed % 3u) == 0u};
  s.textureTexel = {0.75f + f * 0.025f, {-f, 0.f, -f}, {f * 2.f, f * 3.f, f * 4.f}, (seed % 4u) == 0u};
  for(int r = 0; r < 3; ++r)
    for(int c = 0; c < 3; ++c)
      s.textureAxes[r][c] = (r == c ? 1.f : 0.f) + static_cast<float>(r * 3 + c) * 0.01f * f;
  s.textureAnchor           = {f * 100.f, f * 10.f, -f * 50.f};
  s.texturePosition         = {f * 102.f, f * 11.f, -f * 49.f};
  s.textureNeed             = {uint32_t(seed % 5u), int32_t(-4 + int32_t(seed % 9u)), int32_t(-3 + int32_t(seed % 7u))};
  s.textureChunk            = {int32_t(seed % 17u) - 8, int32_t((seed * 3u) % 19u) - 9};
  s.textureSlot             = 40u + seed;
  s.textureRadius           = 120.f + f * 2.f;
  s.textureScale            = 1.f + f * 0.01f;
  s.textureReach            = 45.f + f * 0.5f;
  s.texturePlaced           = true;
  s.textureScheduled        = (seed % 2u) == 0u;
  s.textureChunkRegistered  = (seed % 3u) != 0u;
  s.textureLocalInitialized = true;
  return s;
  }

void copyMorphFields(MorphState& dst, const MorphState& src) {
  for(size_t i = 0; i < MaxMorphLayers; ++i)
    dst.morphAnim[i] = src.morphAnim[i];
  }

void copyDeformFields(DeformState& dst, const DeformState& src) {
  dst.deformCount = src.deformCount;
  dst.deformFirst = src.deformFirst;
  }

void copyLevelBandFields(LevelBandState& dst, const LevelBandState& src) {
  dst.bandCluster = src.bandCluster;
  dst.bandReserve = src.bandReserve;
  dst.bandWord    = src.bandWord;
  dst.bandCmd     = src.bandCmd;
  }

// ============================================================================
// 1. Standard objects (Static / Movable / Animated / non-chunked Landscape) -> 0 side-pool & 0 read allocs
// ============================================================================
void testColdStandardObjectsZeroSideAllocs() {
  ObjectSlots slots;
  ColdPools   pools;

  constexpr size_t kObjectCount = 320; // > ObjectSlots::PageSize (256)
  for(size_t i = 0; i < kObjectCount; ++i) {
    const size_t id = slots.append();
    CHECK(id == i);
    Object& obj = slots[id];
    obj.cmdId = uint16_t(1u + (i % 15u));
    switch(i % 4u) {
      case 0:
        obj.type            = DrawCommands::Static;
        obj.textureCategory = ResourceTypes::TextureCategory::Static;
        break;
      case 1:
        obj.type            = DrawCommands::Movable;
        obj.textureCategory = ResourceTypes::TextureCategory::Dynamic;
        obj.textureMeasured = true;
        obj.textureDemand   = true;
        break;
      case 2:
        obj.type            = DrawCommands::Animated;
        obj.textureCategory = ResourceTypes::TextureCategory::Dynamic;
        obj.textureMeasured = true;
        obj.textureDemand   = true;
        break;
      default:
        obj.type                    = DrawCommands::Landscape;
        obj.textureCategory         = ResourceTypes::TextureCategory::Landscape;
        obj.textureChunkedLandscape = false;
        break;
      }
    }

  CHECK(slots.size() == kObjectCount);
  CHECK(slots.pages.size() == 2u);
  CHECK(pools.empty());
  CHECK(pools.morph.activeCount() == 0u);
  CHECK(pools.deform.activeCount() == 0u);
  CHECK(pools.levelBand.activeCount() == 0u);
  CHECK(pools.texture.activeCount() == 0u);

  for(size_t i = 0; i < kObjectCount; ++i) {
    const Object& obj = slots[i];
    CHECK(!obj.isEmpty());
    CHECK(obj.morphSlot == Access::InvalidSideSlot);
    CHECK(obj.deformSlot == Access::InvalidSideSlot);
    CHECK(obj.bandSlot == Access::InvalidSideSlot);
    CHECK(obj.textureStateSlot == Access::InvalidSideSlot);
    }

  {
    ScopedAllocCounter ac;
    for(size_t pass = 0; pass < 4u; ++pass) {
      for(size_t i = 0; i < kObjectCount; ++i) {
        const Object& obj = slots[i];
        CHECK(pools.deformCount(obj) == 0u);
        CHECK(pools.deformFirst(obj) == 0u);
        CHECK(pools.bandCluster(obj) == uint32_t(-1));
        CHECK(pools.bandWord(obj) == 0u);
        CHECK(pools.textureNeed(obj) == ResourceTypes::TextureNeed{});
        CHECK(!pools.textureChunkRegistered(obj));
        CHECK(!pools.texturePlaced(obj));
        CHECK(!pools.textureScheduled(obj));
        CHECK(pools.morph.tryGet(obj.morphSlot) == nullptr);
        CHECK(pools.deform.tryGet(obj.deformSlot) == nullptr);
        CHECK(pools.levelBand.tryGet(obj.bandSlot) == nullptr);
        CHECK(pools.texture.tryGet(obj.textureStateSlot) == nullptr);
        }
      }
    if(kAllocCountingEnabled)
      CHECK(ac.count() == 0u);
    }

  CHECK(pools.empty());
  }

// ============================================================================
// 2. ObjectSlots::trim() page retention, tail shrinkage & pointer stability
// ============================================================================
void testObjectSlotsTrimAndStability() {
  ObjectSlots slots;
  ColdPools   pools;

  constexpr size_t kInitial = 600; // 3 pages: 256, 256, 88
  for(size_t i = 0; i < kInitial; ++i) {
    const size_t id = slots.append();
    CHECK(id == i);
    slots[id].cmdId = uint16_t(10u + (i % 100u));
    }
  CHECK(slots.size() == kInitial);
  CHECK(slots.pages.size() == 3u);

  const Object* p0   = &slots[0];
  const Object* p123 = &slots[123];
  const Object* p256 = &slots[256];
  const Object* p511 = &slots[511];

  // Appending across page 3 preserves all existing dense object addresses.
  for(size_t i = kInitial; i < 650u; ++i) {
    const size_t id = slots.append();
    CHECK(id == i);
    slots[id].cmdId = uint16_t(20u);
    }
  CHECK(&slots[0] == p0 && &slots[123] == p123 && &slots[256] == p256 && &slots[511] == p511);

  // Freeing interior slots does not drop trailing pages while tail slots are live.
  slots[5]   = Object();
  slots[300] = Object();
  slots.trim();
  CHECK(slots.size() == 650u);
  CHECK(slots.pages.size() == 3u);
  CHECK(&slots[0] == p0 && &slots[123] == p123 && &slots[256] == p256 && &slots[511] == p511);

  // Freeing tail slots across page 2 and part of page 1 drops empty trailing pages cleanly.
  for(size_t i = 200u; i < 650u; ++i)
    slots[i] = Object();
  slots.trim();
  CHECK(slots.size() == 200u);
  CHECK(slots.pages.size() == 1u);
  CHECK(&slots[0] == p0 && &slots[123] == p123);

  // Freeing remaining slots drops the last page as well.
  for(size_t i = 0u; i < 200u; ++i)
    slots[i] = Object();
  slots.trim();
  CHECK(slots.size() == 0u);
  CHECK(slots.pages.empty());
  CHECK(pools.empty());
  }

// ============================================================================
// 3. Per-pool & combined state parity, cross-object isolation & 0-alloc reuse
// ============================================================================
void testSidePoolsParityIsolationAndReuse() {
  constexpr size_t kBatch = 64;
  ObjectSlots slots;
  ColdPools   pools;
  for(size_t i = 0; i < kBatch; ++i) {
    const size_t id = slots.append();
    slots[id].cmdId = uint16_t(1u + i);
    }

  // --- MorphState ---
  {
    std::vector<MorphState> expected(kBatch);
    std::vector<uint32_t>   origSlots(kBatch, Access::InvalidSideSlot);
    for(size_t i = 0; i < kBatch; ++i) {
      expected[i] = makeMorphFixture(uint32_t(i));
      auto& ms = pools.morph.getOrAlloc(slots[i].morphSlot);
      copyMorphFields(ms, expected[i]);
      origSlots[i] = slots[i].morphSlot;
      CHECK(origSlots[i] != Access::InvalidSideSlot);
      }
    CHECK(pools.morph.activeCount() == kBatch);
    CHECK(pools.deform.empty() && pools.levelBand.empty() && pools.texture.empty());

    // Mutate one entry and verify full isolation + exact readback after vector growth.
    expected[17].morphAnim[2].intensity = 0.99f;
    pools.morph.tryGet(slots[17].morphSlot)->morphAnim[2].intensity = 0.99f;
    for(size_t i = 0; i < kBatch; ++i) {
      const auto* got = pools.morph.tryGet(slots[i].morphSlot);
      CHECK(got != nullptr && morphStateEqual(*got, expected[i]));
      }

    // Warm freeList capacity to full kBatch before ScopedAllocCounter checks.
    for(size_t i = 0; i < kBatch; ++i)
      pools.morph.free(slots[i].morphSlot);
    CHECK(pools.morph.freeList.size() == kBatch);
    for(size_t i = 0; i < kBatch; ++i)
      copyMorphFields(pools.morph.getOrAlloc(slots[i].morphSlot), expected[i]);
    CHECK(pools.morph.activeCount() == kBatch);

    // Free odd slots -> verify activeCount, freeList & idempotent free.
    for(size_t i = 1; i < kBatch; i += 2u) {
      pools.morph.free(slots[i].morphSlot);
      CHECK(slots[i].morphSlot == Access::InvalidSideSlot);
      pools.morph.free(slots[i].morphSlot); // no-op
      CHECK(slots[i].morphSlot == Access::InvalidSideSlot);
      }
    CHECK(pools.morph.activeCount() == kBatch / 2u);
    CHECK(pools.morph.freeList.size() == kBatch / 2u);

    // Re-attach on warmed freeList with ScopedAllocCounter -> 0 heap allocations & clean default reset.
    {
      ScopedAllocCounter ac;
      for(size_t i = 1; i < kBatch; i += 2u) {
        auto& reused = pools.morph.getOrAlloc(slots[i].morphSlot);
        CHECK(slots[i].morphSlot != Access::InvalidSideSlot);
        CHECK(morphStateEqual(reused, MorphState{})); // zero/default reset, no stale fields
        copyMorphFields(reused, expected[i]);
        }
      for(size_t i = 0; i < kBatch; ++i)
        pools.morph.free(slots[i].morphSlot);
      if(kAllocCountingEnabled)
        CHECK(ac.count() == 0u);
    }
    CHECK(pools.morph.empty() && pools.morph.activeCount() == 0u);
    pools.morph.clear();
  }

  // --- DeformState ---
  {
    std::vector<DeformState> expected(kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      expected[i] = makeDeformFixture(uint32_t(i));
      auto& ds = pools.deform.getOrAlloc(slots[i].deformSlot);
      copyDeformFields(ds, expected[i]);
      }
    CHECK(pools.deform.activeCount() == kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      const auto* got = pools.deform.tryGet(slots[i].deformSlot);
      CHECK(got != nullptr && deformStateEqual(*got, expected[i]));
      CHECK(pools.deformCount(slots[i]) == expected[i].deformCount);
      CHECK(pools.deformFirst(slots[i]) == expected[i].deformFirst);
      }

    // Warm freeList capacity to full kBatch before ScopedAllocCounter checks.
    for(size_t i = 0; i < kBatch; ++i)
      pools.deform.free(slots[i].deformSlot);
    CHECK(pools.deform.freeList.size() == kBatch);
    for(size_t i = 0; i < kBatch; ++i)
      copyDeformFields(pools.deform.getOrAlloc(slots[i].deformSlot), expected[i]);
    CHECK(pools.deform.activeCount() == kBatch);

    for(size_t i = 0; i < kBatch; i += 2u) {
      pools.deform.free(slots[i].deformSlot);
      CHECK(slots[i].deformSlot == Access::InvalidSideSlot);
      CHECK(pools.deformCount(slots[i]) == 0u);
      CHECK(pools.deformFirst(slots[i]) == 0u);
      }
    CHECK(pools.deform.activeCount() == kBatch / 2u);

    {
      ScopedAllocCounter ac;
      for(size_t i = 0; i < kBatch; i += 2u) {
        auto& reused = pools.deform.getOrAlloc(slots[i].deformSlot);
        CHECK(deformStateEqual(reused, DeformState{}));
        copyDeformFields(reused, expected[i]);
        }
      for(size_t i = 0; i < kBatch; ++i)
        pools.deform.free(slots[i].deformSlot);
      if(kAllocCountingEnabled)
        CHECK(ac.count() == 0u);
    }
    CHECK(pools.deform.empty());
    pools.deform.clear();
  }

  // --- LevelBandState ---
  {
    std::vector<LevelBandState> expected(kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      expected[i] = makeLevelBandFixture(uint32_t(i));
      auto& bs = pools.levelBand.getOrAlloc(slots[i].bandSlot);
      copyLevelBandFields(bs, expected[i]);
      }
    CHECK(pools.levelBand.activeCount() == kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      const auto* got = pools.levelBand.tryGet(slots[i].bandSlot);
      CHECK(got != nullptr && levelBandStateEqual(*got, expected[i]));
      CHECK(pools.bandCluster(slots[i]) == expected[i].bandCluster);
      CHECK(pools.bandWord(slots[i]) == expected[i].bandWord);
      }

    // Warm freeList capacity to full kBatch before ScopedAllocCounter checks.
    for(size_t i = 0; i < kBatch; ++i)
      pools.levelBand.free(slots[i].bandSlot);
    CHECK(pools.levelBand.freeList.size() == kBatch);
    for(size_t i = 0; i < kBatch; ++i)
      copyLevelBandFields(pools.levelBand.getOrAlloc(slots[i].bandSlot), expected[i]);
    CHECK(pools.levelBand.activeCount() == kBatch);

    for(size_t i = 0; i < kBatch; ++i)
      if((i % 3u) == 0u) {
        pools.levelBand.free(slots[i].bandSlot);
        CHECK(slots[i].bandSlot == Access::InvalidSideSlot);
        CHECK(pools.bandCluster(slots[i]) == uint32_t(-1));
        CHECK(pools.bandWord(slots[i]) == 0u);
        }

    {
      ScopedAllocCounter ac;
      for(size_t i = 0; i < kBatch; ++i)
        if((i % 3u) == 0u) {
          auto& reused = pools.levelBand.getOrAlloc(slots[i].bandSlot);
          CHECK(levelBandStateEqual(reused, LevelBandState{}));
          copyLevelBandFields(reused, expected[i]);
          }
      for(size_t i = 0; i < kBatch; ++i)
        pools.levelBand.free(slots[i].bandSlot);
      if(kAllocCountingEnabled)
        CHECK(ac.count() == 0u);
    }
    CHECK(pools.levelBand.empty());
    pools.levelBand.clear();
  }

  // --- TextureOwnerState ---
  {
    std::vector<TextureOwnerState> expected(kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      expected[i] = makeTextureFixture(uint32_t(i));
      auto& ts = pools.texture.getOrAlloc(slots[i].textureStateSlot);
      ts = expected[i];
      }
    CHECK(pools.texture.activeCount() == kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      const auto* got = pools.texture.tryGet(slots[i].textureStateSlot);
      CHECK(got != nullptr && textureOwnerStateEqual(*got, expected[i]));
      CHECK(pools.textureNeed(slots[i]) == expected[i].textureNeed);
      CHECK(pools.textureChunkRegistered(slots[i]) == expected[i].textureChunkRegistered);
      CHECK(pools.texturePlaced(slots[i]) == expected[i].texturePlaced);
      CHECK(pools.textureScheduled(slots[i]) == expected[i].textureScheduled);
      }

    // Warm freeList capacity to full kBatch before ScopedAllocCounter checks.
    for(size_t i = 0; i < kBatch; ++i)
      pools.texture.free(slots[i].textureStateSlot);
    CHECK(pools.texture.freeList.size() == kBatch);
    for(size_t i = 0; i < kBatch; ++i)
      pools.texture.getOrAlloc(slots[i].textureStateSlot) = expected[i];
    CHECK(pools.texture.activeCount() == kBatch);

    for(size_t i = 0; i < kBatch / 2u; ++i) {
      pools.texture.free(slots[i].textureStateSlot);
      CHECK(slots[i].textureStateSlot == Access::InvalidSideSlot);
      CHECK(pools.textureNeed(slots[i]) == ResourceTypes::TextureNeed{});
      CHECK(!pools.textureChunkRegistered(slots[i]));
      CHECK(!pools.texturePlaced(slots[i]));
      CHECK(!pools.textureScheduled(slots[i]));
      }

    {
      ScopedAllocCounter ac;
      for(size_t i = 0; i < kBatch / 2u; ++i) {
        auto& reused = pools.texture.getOrAlloc(slots[i].textureStateSlot);
        CHECK(textureOwnerStateEqual(reused, TextureOwnerState{}));
        reused = expected[i];
        }
      for(size_t i = 0; i < kBatch; ++i)
        pools.texture.free(slots[i].textureStateSlot);
      if(kAllocCountingEnabled)
        CHECK(ac.count() == 0u);
    }
    CHECK(pools.texture.empty());
    pools.texture.clear();
  }

  // --- Combined 4-pool attach + detachAll + clear() warm reuse ---
  {
    std::vector<MorphState>        mExp(kBatch);
    std::vector<DeformState>       dExp(kBatch);
    std::vector<LevelBandState>    bExp(kBatch);
    std::vector<TextureOwnerState> tExp(kBatch);
    for(size_t i = 0; i < kBatch; ++i) {
      mExp[i] = makeMorphFixture(uint32_t(100u + i));
      dExp[i] = makeDeformFixture(uint32_t(100u + i));
      bExp[i] = makeLevelBandFixture(uint32_t(100u + i));
      tExp[i] = makeTextureFixture(uint32_t(100u + i));
      copyMorphFields(pools.morph.getOrAlloc(slots[i].morphSlot), mExp[i]);
      copyDeformFields(pools.deform.getOrAlloc(slots[i].deformSlot), dExp[i]);
      copyLevelBandFields(pools.levelBand.getOrAlloc(slots[i].bandSlot), bExp[i]);
      pools.texture.getOrAlloc(slots[i].textureStateSlot) = tExp[i];
      }
    CHECK(pools.morph.activeCount() == kBatch &&
          pools.deform.activeCount() == kBatch &&
          pools.levelBand.activeCount() == kBatch &&
          pools.texture.activeCount() == kBatch);

    // Warm all 4 freeList capacities to full kBatch before ScopedAllocCounter checks.
    for(size_t i = 0; i < kBatch; ++i)
      pools.detachAll(slots[i]);
    CHECK(pools.empty());
    for(size_t i = 0; i < kBatch; ++i) {
      copyMorphFields(pools.morph.getOrAlloc(slots[i].morphSlot), mExp[i]);
      copyDeformFields(pools.deform.getOrAlloc(slots[i].deformSlot), dExp[i]);
      copyLevelBandFields(pools.levelBand.getOrAlloc(slots[i].bandSlot), bExp[i]);
      pools.texture.getOrAlloc(slots[i].textureStateSlot) = tExp[i];
      }

    // detachAll on first half leaves second half untouched.
    for(size_t i = 0; i < kBatch / 2u; ++i) {
      pools.detachAll(slots[i]);
      CHECK(slots[i].morphSlot == Access::InvalidSideSlot);
      CHECK(slots[i].deformSlot == Access::InvalidSideSlot);
      CHECK(slots[i].bandSlot == Access::InvalidSideSlot);
      CHECK(slots[i].textureStateSlot == Access::InvalidSideSlot);
      }
    for(size_t i = kBatch / 2u; i < kBatch; ++i) {
      CHECK(morphStateEqual(*pools.morph.tryGet(slots[i].morphSlot), mExp[i]));
      CHECK(deformStateEqual(*pools.deform.tryGet(slots[i].deformSlot), dExp[i]));
      CHECK(levelBandStateEqual(*pools.levelBand.tryGet(slots[i].bandSlot), bExp[i]));
      CHECK(textureOwnerStateEqual(*pools.texture.tryGet(slots[i].textureStateSlot), tExp[i]));
      }

    // Re-attach & detachAll with 0 heap allocations on warmed pools.
    {
      ScopedAllocCounter ac;
      for(size_t i = 0; i < kBatch / 2u; ++i) {
        auto& ms = pools.morph.getOrAlloc(slots[i].morphSlot);
        auto& ds = pools.deform.getOrAlloc(slots[i].deformSlot);
        auto& bs = pools.levelBand.getOrAlloc(slots[i].bandSlot);
        auto& ts = pools.texture.getOrAlloc(slots[i].textureStateSlot);
        CHECK(morphStateEqual(ms, MorphState{}));
        CHECK(deformStateEqual(ds, DeformState{}));
        CHECK(levelBandStateEqual(bs, LevelBandState{}));
        CHECK(textureOwnerStateEqual(ts, TextureOwnerState{}));
        copyMorphFields(ms, mExp[i]);
        copyDeformFields(ds, dExp[i]);
        copyLevelBandFields(bs, bExp[i]);
        ts = tExp[i];
        }
      for(size_t i = 0; i < kBatch; ++i)
        pools.detachAll(slots[i]);
      if(kAllocCountingEnabled)
        CHECK(ac.count() == 0u);
    }
    CHECK(pools.empty());

    // clear() preserves capacity for warm re-populate without heap allocations.
    pools.clear();
    {
      ScopedAllocCounter ac;
      for(size_t i = 0; i < kBatch; ++i) {
        copyMorphFields(pools.morph.getOrAlloc(slots[i].morphSlot), mExp[i]);
        copyDeformFields(pools.deform.getOrAlloc(slots[i].deformSlot), dExp[i]);
        copyLevelBandFields(pools.levelBand.getOrAlloc(slots[i].bandSlot), bExp[i]);
        pools.texture.getOrAlloc(slots[i].textureStateSlot) = tExp[i];
        }
      for(size_t i = 0; i < kBatch; ++i)
        pools.detachAll(slots[i]);
      if(kAllocCountingEnabled)
        CHECK(ac.count() == 0u);
    }
    pools.clear();
    CHECK(pools.empty());
  }

  // --- InstanceStorage::Id release and destruction order ---
  {
    InstanceStorage storage;
    ColdPools       ownedPools; // declared after storage, mirroring VisualObjects

    auto idM = storage.alloc(64);
    auto idD = storage.alloc(64);
    auto idB = storage.alloc(128);
    const uint32_t firstOffset = idM.offsetId<Tempest::Matrix4x4>();
    CHECK(firstOffset == 1u); // initial 64 B identity matrix occupies matrix offset 0 (bytes 0..63)
    CHECK(idD.offsetId<Tempest::Matrix4x4>() == 2u);
    CHECK(idB.offsetId<Tempest::Matrix4x4>() == 3u);

    Object obj;
    ownedPools.morph.getOrAlloc(obj.morphSlot).objMorphAnim      = std::move(idM);
    ownedPools.deform.getOrAlloc(obj.deformSlot).objDeform       = std::move(idD);
    ownedPools.levelBand.getOrAlloc(obj.bandSlot).bandInstance   = std::move(idB);
    ownedPools.detachAll(obj);
    CHECK(ownedPools.empty());

    // All 64+64+128 = 256 bytes (power-of-two aligned in InstanceStorage::alloc) must have coalesced back
    // to InstanceStorage at the exact initial offset.
    auto coalesced = storage.alloc(256);
    CHECK(coalesced.offsetId<Tempest::Matrix4x4>() == firstOffset);

    // Leaving active InstanceStorage::Id inside ownedPools through scope exit must release safely
    // before `storage` is destroyed.
    ownedPools.morph.getOrAlloc(obj.morphSlot).objMorphAnim = storage.alloc(64);
    ownedPools.deform.getOrAlloc(obj.deformSlot).objDeform   = storage.alloc(64);
    ownedPools.levelBand.getOrAlloc(obj.bandSlot).bandInstance = storage.alloc(64);
  }
  }

// ============================================================================
// 4. Multi-thread concurrent read-only safety across mixed hot/cold objects
// ============================================================================
void testConcurrentReadOnlyMixedHotCold() {
  constexpr size_t kObjects = 512;
  constexpr size_t kWorkers = 8;
  constexpr size_t kPasses  = 32;

  ObjectSlots slots;
  ColdPools   pools;

  struct Expected final {
    bool              hasMorph     = false;
    bool              hasDeform    = false;
    bool              hasBand      = false;
    bool              hasTexture   = false;
    MorphState        morph;
    DeformState       deform;
    LevelBandState    band;
    TextureOwnerState texture;
    };
  std::vector<Expected> expected(kObjects);

  for(size_t i = 0; i < kObjects; ++i) {
    const size_t id = slots.append();
    Object& obj = slots[id];
    obj.cmdId = uint16_t(1u + (i % 32u));
    auto& e = expected[i];
    if((i % 5u) == 0u)
      continue; // cold object
    if((i % 2u) == 0u) {
      e.hasMorph = true;
      e.morph = makeMorphFixture(uint32_t(i));
      copyMorphFields(pools.morph.getOrAlloc(obj.morphSlot), e.morph);
      }
    if((i % 3u) == 0u) {
      e.hasDeform = true;
      e.deform = makeDeformFixture(uint32_t(i));
      copyDeformFields(pools.deform.getOrAlloc(obj.deformSlot), e.deform);
      }
    if((i % 7u) == 0u) {
      e.hasBand = true;
      e.band = makeLevelBandFixture(uint32_t(i));
      copyLevelBandFields(pools.levelBand.getOrAlloc(obj.bandSlot), e.band);
      }
    if((i % 4u) != 0u) {
      e.hasTexture = true;
      e.texture = makeTextureFixture(uint32_t(i));
      pools.texture.getOrAlloc(obj.textureStateSlot) = e.texture;
      }
    }

  std::atomic<size_t> ready{0};
  std::atomic<bool>   start{false};
  std::atomic<size_t> mismatches{0};
  std::vector<std::thread> workers;
  workers.reserve(kWorkers);

  for(size_t w = 0; w < kWorkers; ++w) {
    workers.emplace_back([&, w] {
      ready.fetch_add(1u, std::memory_order_release);
      while(!start.load(std::memory_order_acquire))
        std::this_thread::yield();

      for(size_t pass = 0; pass < kPasses; ++pass) {
        for(size_t step = 0; step < kObjects; ++step) {
          const size_t i = (step + w * 37u + pass * 13u) % kObjects;
          const Object& obj = slots[i];
          const Expected& e = expected[i];

          const auto* ms = pools.morph.tryGet(obj.morphSlot);
          if((ms != nullptr) != e.hasMorph || (e.hasMorph && !morphStateEqual(*ms, e.morph)))
            mismatches.fetch_add(1u, std::memory_order_relaxed);

          const auto* ds = pools.deform.tryGet(obj.deformSlot);
          if((ds != nullptr) != e.hasDeform ||
             (e.hasDeform && !deformStateEqual(*ds, e.deform)) ||
             pools.deformCount(obj) != (e.hasDeform ? e.deform.deformCount : 0u) ||
             pools.deformFirst(obj) != (e.hasDeform ? e.deform.deformFirst : 0u))
            mismatches.fetch_add(1u, std::memory_order_relaxed);

          const auto* bs = pools.levelBand.tryGet(obj.bandSlot);
          if((bs != nullptr) != e.hasBand ||
             (e.hasBand && !levelBandStateEqual(*bs, e.band)) ||
             pools.bandCluster(obj) != (e.hasBand ? e.band.bandCluster : uint32_t(-1)) ||
             pools.bandWord(obj) != (e.hasBand ? e.band.bandWord : 0u))
            mismatches.fetch_add(1u, std::memory_order_relaxed);

          const auto* ts = pools.texture.tryGet(obj.textureStateSlot);
          if((ts != nullptr) != e.hasTexture ||
             (e.hasTexture && !textureOwnerStateEqual(*ts, e.texture)) ||
             pools.textureNeed(obj) != (e.hasTexture ? e.texture.textureNeed : ResourceTypes::TextureNeed{}) ||
             pools.textureChunkRegistered(obj) != (e.hasTexture && e.texture.textureChunkRegistered) ||
             pools.texturePlaced(obj) != (e.hasTexture && e.texture.texturePlaced) ||
             pools.textureScheduled(obj) != (e.hasTexture && e.texture.textureScheduled))
            mismatches.fetch_add(1u, std::memory_order_relaxed);
          }
        }
      });
    }

  while(ready.load(std::memory_order_acquire) != kWorkers)
    std::this_thread::yield();
  start.store(true, std::memory_order_release);
  for(auto& t : workers)
    t.join();

  CHECK(mismatches.load(std::memory_order_relaxed) == 0u);
  }

} // namespace

#if !GOTHIC_VOLAYOUT_HAS_ASAN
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

int main() {
  CHECK(!Resources::hasGraphicsDevice());

  std::printf("VisualObjects layout: sizeof(Object)=%zu B, sizeof(MorphState)=%zu B, "
              "sizeof(DeformState)=%zu B, sizeof(LevelBandState)=%zu B, sizeof(TextureOwnerState)=%zu B\n",
              sizeof(VisualObjectsContractAccess::Object),
              sizeof(VisualObjectsContractAccess::MorphState),
              sizeof(VisualObjectsContractAccess::DeformState),
              sizeof(VisualObjectsContractAccess::LevelBandState),
              sizeof(VisualObjectsContractAccess::TextureOwnerState));

  testColdStandardObjectsZeroSideAllocs();
  testObjectSlotsTrimAndStability();
  testSidePoolsParityIsolationAndReuse();
  testConcurrentReadOnlyMixedHotCold();

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-visualobject-layout-contract FAILED (%d failures)\n", g_failCount);
    return EXIT_FAILURE;
    }

  std::puts("gothic-visualobject-layout-contract passed");
  return EXIT_SUCCESS;
  }
