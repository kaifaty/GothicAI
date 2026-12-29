// Headless contract test and 10k+ before/after visit-count & timing comparison
// for WorldObjects::syncDeferredAnimation() (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "settings.h"
#include "world/animationlod.h"
#include "world/npcsimtick.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace fs = std::filesystem;

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN 1
#  else
#    define GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN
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

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };

} // namespace

#if !GOTHIC_WORLD_DEFERRED_ANIM_HAS_ASAN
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

struct WorldDeferredAnimContract final {
  static WorldObjects& wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static size_t deferredCount(const WorldObjects& wo) noexcept {
    return wo.deferredAnimations.size();
    }
  static size_t pendingChangeCount(const WorldObjects& wo) noexcept {
    return wo.deferredAnimChanges.size();
    }
  static const std::vector<Npc*>& deferredList(const WorldObjects& wo) noexcept {
    return wo.deferredAnimations;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept {
    return wo.npcArr;
    }

  static uint64_t pendingDt(const Npc& n) noexcept { return n.actorAnimation.pending; }
  static bool     inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }
  static uint64_t orderSeq(const Npc& n) noexcept { return n.npcOrderSeq; }
  static uint32_t deferredIdx(const Npc& n) noexcept { return n.deferredAnimIdx; }
  static uint32_t nativePoseSlot(const Npc& n) noexcept { return n.nativePoseSlot; }
  static bool     societyPoseSuspended(const Npc& n) noexcept { return n.societyPoseSuspended; }
  static bool     societySleeping(const Npc& n) noexcept { return n.societySleeping; }
  static const Npc* farOpponent(const Npc& n) noexcept { return n.farOpponent; }
  static uint32_t ragdollPrepareIdx(const Npc& n) noexcept { return n.ragdollPrepareIdx; }
  static bool     canParkRagdollPrepare(const Npc& n) { return n.canParkRagdollPrepare(); }
  static uint32_t societyDispatchIndex(const Npc& n) noexcept { return n.societyDispatchIndex; }

  static const std::vector<size_t>& nativePoseIndices(const WorldObjects& wo) noexcept {
    return wo.nativePoseIndices;
    }
  static const std::vector<Npc*>& ragdollPrepareNpcs(const WorldObjects& wo) noexcept {
    return wo.ragdollPrepareNpcs;
    }
  static bool ragdollPrepareOrderDirty(const WorldObjects& wo) noexcept {
    return wo.ragdollPrepareOrderDirty;
    }
  static bool npcDispatchDirty(const WorldObjects& wo) noexcept { return wo.npcDispatchDirty; }
  static bool poseDispatchDirty(const WorldObjects& wo) noexcept { return wo.poseDispatchDirty; }
  static bool nativePoseOrderDirty(const WorldObjects& wo) noexcept { return wo.nativePoseOrderDirty; }
  static void setNativePoseIterDepth(WorldObjects& wo, uint32_t d) noexcept { wo.nativePoseIterDepth = d; }
  static void invalidateNpcOrder(WorldObjects& wo) { wo.invalidateNpcOrder(); }
  static void refreshSocietyDispatch(WorldObjects& wo) { wo.refreshSocietyDispatch(); }
  static void refreshSocietyPoseDispatch(WorldObjects& wo) { wo.refreshSocietyPoseDispatch(); }
  static void updateSocietyDispatch(WorldObjects& wo, Npc& npc) { wo.updateSocietyDispatch(npc); }
  static void setSocietySleeping(WorldObjects& wo, Npc& npc, bool sleeping) {
    npc.societySleeping = sleeping;
    wo.updateSocietyDispatch(npc);
    }
  static void setSocietyPoseSuspended(WorldObjects& wo, Npc& npc, bool suspended) {
    npc.societyPoseSuspended = suspended;
    wo.updateSocietyDispatch(npc);
    }
  static void setFarOpponent(WorldObjects& wo, Npc& npc, Npc* opponent) {
    npc.farOpponent = opponent;
    wo.updateSocietyDispatch(npc);
    }

  static void updateSimTiersBeforeTick(WorldObjects& wo) { wo.updateSimTiers(true); }

  static void setSyncOrderProbe(WorldObjects& wo, std::vector<uint64_t>* probe) noexcept {
    wo.deferredSyncOrderProbe = probe;
    }

  static bool makeAnimLodView(const WorldObjects& wo, AnimationLod::View& out) {
    return wo.makeAnimationLodView(out);
    }

  using IdleBitBucket = WorldObjects::IdleBitBucket;
  static constexpr size_t IdleAgeSlots = WorldObjects::IdleAgeSlots;

  static size_t idleBucketHeapBytes(const WorldObjects& wo) noexcept {
    size_t total = 0;
    for(const auto& b : wo.idlePhase)
      total += b.heapBytes();
    for(const auto& b : wo.idleAge)
      total += b.heapBytes();
    for(const auto& slab : wo.idleDensePool)
      total += slab.capacity() * sizeof(uint64_t);
    return total;
    }

  static ScriptFn perceptionFn(const Npc& n, PercType t) { return n.perceptionFn(t); }
  static void     clearPerceptions(Npc& n) noexcept { n.clearPerceptions(); }
  static bool     hasPendingItemUse(const Npc& n) noexcept { return n.hasPendingItemUse(); }
  static bool     hasActiveFoodPool(const Npc& n) noexcept { return n.hasActiveFoodPool(); }
  static bool     hasAiQueueOverlay(const Npc& n) noexcept { return n.hasAiQueueOverlay(); }
  static void     setItemUseFood(Npc& n, size_t item, uint64_t started, bool food, int hp, int mana) {
    auto& st = n.ensureItemUseFood();
    st.itemUse = {item, started, food};
    if(hp > 0 || mana > 0)
      Healing::add(st.foodPool, hp, mana);
    }
  static void     tickFoodPool(Npc& n) { n.tickFoodPool(); }
  static void     expireFoodPool(Npc& n) {
    if(n.itemUseFood) {
      n.itemUseFood->foodPool.remaining = 1;
      n.itemUseFood->foodPoolTick = 0;
      }
    }
  static void     setCharacterVisualOffset(Npc& n, float yOffset) {
    auto& cv = n.ensureCharacterVisual();
    cv.yOffset = yOffset;
    cv.hasSample = true;
    }
  static void     resetCharacterVisualHeight(Npc& n) { n.resetCharacterVisualHeight(); }
  static void     pushOverlaySvm(Npc& n, std::string_view text) {
    AiQueue::AiAction act;
    act.act = AI_OutputSvmOverlay;
    act.s0  = std::string(text);
    n.aiPush(std::move(act));
    }
  static void     setPhysicsInvestigation(Npc& n, uint64_t untilTick) {
    auto& pn = n.ensurePhysicsNoise();
    pn.investigationUntil = untilTick;
    pn.investigationPosition = n.position();
    }
  static void     tickAttention(Npc& n) { n.tickAttention(); }
  static void     updateQuiver(Npc& n) { n.updateQuiver(); }
  static constexpr size_t sizeofRagdollRuntimeState() noexcept { return sizeof(Npc::RagdollRuntimeState); }
  static constexpr size_t sizeofMeleeCombatState() noexcept { return sizeof(Npc::MeleeCombatState); }
#if defined(__LP64__) || (defined(_WIN64) && defined(NDEBUG))
  static_assert(sizeof(Npc) <= 3328,
                "Npc inline footprint regressed after lazy-boxing melee/ragdoll cold states");
#endif
  static void     tickMeleeStamina(Npc& n) { n.tickMeleeStamina(); }
  static bool     tickMeleePosture(Npc& n, uint64_t dt) { return n.tickMeleePosture(dt); }
  static void     tickMeleeCharge(Npc& n) { n.tickMeleeCharge(); }
  static void     tickMeleeParry(Npc& n) { n.tickMeleeParry(); }
  static void     tickBodyImpact(Npc& n) { n.tickBodyImpact(); }
  static bool     allowStaminaAction(Npc& n, std::string_view action, float cost, bool fullCost) {
    return n.allowStaminaAction(action, cost, fullCost);
    }
  static void     spendStamina(Npc& n, std::string_view action, float cost) { n.spendStamina(action, cost); }
  static void     endMeleeStun(Npc& n, std::string_view reason) { n.endMeleeStun(reason); }
  static void     endMeleeAiSpecial(Npc& n) { n.endMeleeAiSpecial(); }
  static void     cancelMeleeCharge(Npc& n, std::string_view reason) { n.cancelMeleeCharge(reason); }
  static void     clearFightAlgoTarget(Npc& n) noexcept { n.clearFightAlgoTarget(); }
  static auto     fightAlgoQueueSnapshot(const Npc& n) { return n.fightAlgo().queueSnapshot(); }
  static bool     fightAlgoIsDefault(const Npc& n) noexcept { return n.fightAlgo().isDefault(); }
  static void     fightAlgoOnTakeHit(Npc& n) { n.ensureFightAlgo().onTakeHit(); }
  static void     setRagdollQuestReturn(Npc& n, const Tempest::Vec3& anchor, float angle, bool armed, uint8_t hazards) {
    auto& qr = n.ensureRagdollState().questReturn;
    qr.anchor    = anchor;
    qr.angle     = angle;
    qr.hasAnchor = true;
    qr.armed     = armed;
    qr.hazards   = hazards;
    }
  static bool     postureHit(Npc& n, float impulseNs, uint64_t nowMs) {
    return n.ensureMeleeCombat().posture.hit(impulseNs, n.physicsMass(), nowMs, 1.f);
    }
  static float    postureValue(const Npc& n) noexcept {
    return n.meleeCombat ? n.meleeCombat->posture.value : 0.f;
    }
  static size_t idleDensePoolSize(const WorldObjects& wo) noexcept { return wo.idleDensePool.size(); }
  static bool   assertIdlePoolAllZero(const WorldObjects& wo) noexcept {
    for(const auto& slab : wo.idleDensePool)
      for(const uint64_t w : slab)
        if(w != 0)
          return false;
    return true;
    }
  static size_t idlePhaseNonEmptyCount(const WorldObjects& wo) noexcept {
    size_t c = 0;
    for(const auto& b : wo.idlePhase)
      if(!b.empty())
        ++c;
    return c;
    }
  static size_t idleAgeNonEmptyCount(const WorldObjects& wo) noexcept {
    size_t c = 0;
    for(const auto& b : wo.idleAge)
      if(!b.empty())
        ++c;
    return c;
    }
  static size_t   idleParkedCount(const WorldObjects& wo) noexcept { return wo.idleParkedCount; }
  static uint64_t idlePeriod(const WorldObjects& wo) noexcept { return wo.idlePeriod; }
  static uint64_t simTickClock(const WorldObjects& wo) noexcept { return wo.simTickClock; }
  static void     setSimTickClock(WorldObjects& wo, uint64_t t) noexcept { wo.simTickClock = t; }
  static uint64_t societyWalkDeferred(const WorldObjects& wo) noexcept { return wo.simTiers.societyWalkDeferred; }
  static const std::vector<uint64_t>& idleReady(const WorldObjects& wo) noexcept { return wo.idleReady; }
  static const std::vector<uint64_t>& idleParked(const WorldObjects& wo) noexcept { return wo.idleParked; }
  static const std::vector<uint64_t>& nativeNpcMask(const WorldObjects& wo) noexcept { return wo.nativeNpcMask; }
  static void   prepareIdleNpcCadence(WorldObjects& wo, uint64_t dt, uint64_t period) {
    wo.prepareIdleNpcCadence(dt, period);
    }
  static size_t clearIdleNpcCadence(WorldObjects& wo, uint64_t clock, size_t visited = 0,
                                    size_t* nativeDeferred = nullptr) {
    return wo.clearIdleNpcCadence(clock, visited, nativeDeferred);
    }
  static void   parkIdleNpc(WorldObjects& wo, Npc& npc, bool nativeCombat) {
    wo.parkIdleNpc(npc, nativeCombat);
    }
  static void   unparkIdleNpc(WorldObjects& wo, Npc& npc, uint64_t clock) {
    wo.unparkIdleNpc(npc, clock);
    }
  static void   noteIdleNpcChange(WorldObjects& wo, Npc& npc) {
    wo.noteIdleNpcChange(npc);
    }
  static size_t nextNativeNpc(const WorldObjects& wo, size_t first, bool persistent, bool idleCadence) {
    return wo.nextNativeNpc(first, persistent, idleCadence);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static size_t baselineFullPrepareRagdolls(WorldObjects& wo) {
    wo.refreshSocietyDispatch();
    size_t visited = 0;
    for(size_t word = 0; word < wo.nativeNpcMask.size(); ++word) {
      uint64_t bits = wo.nativeNpcMask[word];
      while(bits != 0) {
        const auto idx = word * 64 + size_t(std::countr_zero(bits));
        bits &= bits - 1;
        ++visited;
        wo.npcArr[idx]->prepareRagdollAndLiving();
        }
      }
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sink = visited;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    return sink;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineFullPoseScan(const WorldObjects& wo, std::vector<size_t>& out) {
    out.clear();
    for(size_t i = 0; i < wo.npcArr.size(); ++i)
      if(!wo.npcArr[i]->societyPoseSuspended && !wo.npcArr[i]->farOpponent)
        out.push_back(i);
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sink = out.size();
    (void)sink;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static std::pair<size_t, size_t> baselineFullScan(WorldObjects& wo) {
    size_t visited = 0;
    size_t updated = 0;
    for(auto& npc : wo.npcArr) {
      ++visited;
      if(npc->hasDeferredAnimation()) {
        ++updated;
        npc->updateAnimation(0);
        }
      }
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sinkVisited = visited;
    volatile size_t sinkUpdated = updated;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const size_t outVisited = sinkVisited;
    const size_t outUpdated = sinkUpdated;
    return {outVisited, outUpdated};
    }
  };

namespace {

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
  }

void configureHeadlessCamera(GameSession& session, const Tempest::Vec3& pos) {
  auto& cam = session.camera();
  cam.setViewport(1280, 720);
  cam.setMarvinMode(Camera::M_Free);
  cam.setPosition(pos);
  cam.setAngles(Tempest::PointF{0.f, 0.f});
  }

Tempest::Vec3 findFarOutsidePosition(WorldObjects& wobj, Npc& probeNpc, const Tempest::Vec3& camOrigin) {
  const Tempest::Vec3 savedPos = probeNpc.position();
  AnimationLod::View  view;
  CHECK(WorldDeferredAnimContract::makeAnimLodView(wobj, view));

  const Tempest::Vec3 candidates[] = {
    camOrigin + Tempest::Vec3{-20000.f, -200.f, -20000.f},
    camOrigin + Tempest::Vec3{ 20000.f, -200.f,  20000.f},
    camOrigin + Tempest::Vec3{-20000.f, -200.f,  20000.f},
    camOrigin + Tempest::Vec3{ 20000.f, -200.f, -20000.f},
    };
  Tempest::Vec3 chosen = candidates[0];
  bool          found  = false;
  for(const auto& cand : candidates) {
    probeNpc.setPosition(cand);
    probeNpc.updateTransform();
    if(!view.visible(probeNpc) && !view.nearCamera(probeNpc)) {
      chosen = cand;
      found  = true;
      break;
      }
    }
  probeNpc.setPosition(savedPos);
  probeNpc.updateTransform();
  CHECK(found);
  return chosen;
  }

void assertDeferredInvariants(const WorldObjects& wobj) {
  const auto& arr  = WorldDeferredAnimContract::npcArr(wobj);
  const auto& list = WorldDeferredAnimContract::deferredList(wobj);
  CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);

  for(size_t i = 0; i < arr.size(); ++i) {
    const Npc& n = *arr[i];
    CHECK(WorldDeferredAnimContract::inNpcArr(n));
    if(i > 0)
      CHECK(WorldDeferredAnimContract::orderSeq(*arr[i - 1]) < WorldDeferredAnimContract::orderSeq(n));
    if(n.hasDeferredAnimation()) {
      const uint32_t idx = WorldDeferredAnimContract::deferredIdx(n);
      CHECK(idx < list.size());
      if(idx < list.size())
        CHECK(list[idx] == &n);
      } else {
      CHECK(WorldDeferredAnimContract::deferredIdx(n) == uint32_t(-1));
      }
    }

  for(size_t j = 0; j < list.size(); ++j) {
    const Npc* p = list[j];
    CHECK(p != nullptr);
    if(p == nullptr)
      continue;
    CHECK(WorldDeferredAnimContract::inNpcArr(*p));
    CHECK(p->hasDeferredAnimation());
    CHECK(WorldDeferredAnimContract::deferredIdx(*p) == uint32_t(j));
    }
  }

std::vector<Npc*> expectedOrderFromArr(const WorldObjects& wobj) {
  const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
  std::vector<Npc*> out;
  for(const auto& up : arr) {
    if(up->hasDeferredAnimation())
      out.push_back(up.get());
    }
  return out;
  }

std::vector<uint64_t> expectedOrderSeqFromArr(const WorldObjects& wobj) {
  const auto&           arr = WorldDeferredAnimContract::npcArr(wobj);
  std::vector<uint64_t> out;
  for(const auto& up : arr) {
    if(up->hasDeferredAnimation())
      out.push_back(WorldDeferredAnimContract::orderSeq(*up));
    }
  return out;
  }

struct DeferredSyncOrderProbeGuard final {
  WorldObjects&         wobj;
  std::vector<uint64_t> actualOrder;

  explicit DeferredSyncOrderProbeGuard(WorldObjects& wo) : wobj(wo) {
    WorldDeferredAnimContract::setSyncOrderProbe(wobj, &actualOrder);
    }
  ~DeferredSyncOrderProbeGuard() {
    WorldDeferredAnimContract::setSyncOrderProbe(wobj, nullptr);
    }
  DeferredSyncOrderProbeGuard(const DeferredSyncOrderProbeGuard&)            = delete;
  DeferredSyncOrderProbeGuard& operator=(const DeferredSyncOrderProbeGuard&) = delete;
  };

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  double totalMs  = 0.0;
  };

TimingStats summarizeTimings(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  double sumUs = 0.0;
  for(double x : samplesUs)
    sumUs += x;
  stats.totalMs = sumUs * 0.001;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

void testCorrectnessAndSaveLoad(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldDeferredAnimContract::wobj(*world);
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);

  constexpr size_t kInitialCount = 64;
  std::vector<Npc*> npcs;
  npcs.reserve(kInitialCount);
  for(size_t i = 0; i < kInitialCount; ++i) {
    auto* n = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f + float(i) * 10.f, 0.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  CHECK(npcs.size() == kInitialCount);
  if(npcs.size() != kInitialCount)
    return;

  const Tempest::Vec3 farPos = findFarOutsidePosition(wobj, *npcs[0], camOrigin);
  for(size_t i = 0; i < npcs.size(); ++i) {
    npcs[i]->setPosition(farPos + Tempest::Vec3{float(i % 8), 0.f, float(i / 8)});
    npcs[i]->updateTransform();
    }
  session->tick(16);
  for(Npc* n : npcs)
    CHECK(n->processPolicy() == NpcProcessPolicy::AiFar2);

  assertDeferredInvariants(wobj);

  // 1a. Order preservation with mixed deferral APIs in scrambled call order.
  {
    const size_t scramble[] = {44, 5, 62, 1, 29, 17};
    npcs[44]->deferAnimation(16);
    npcs[5]->deferDistantAnimation(24, world->tickCount());
    npcs[62]->deferSocietyAnimation(32);
    npcs[1]->deferAnimation(16);
    npcs[29]->deferAnimation(16);
    npcs[17]->deferDistantAnimation(16, world->tickCount());

    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == sizeof(scramble) / sizeof(scramble[0]));
    assertDeferredInvariants(wobj);

    const auto expected     = expectedOrderFromArr(wobj);
    const auto expectedSeqs = expectedOrderSeqFromArr(wobj);
    CHECK(expected.size() == 6);
    CHECK(expectedSeqs.size() == 6);

    {
      DeferredSyncOrderProbeGuard probeGuard(wobj);
      wobj.syncDeferredAnimation();
      CHECK(probeGuard.actualOrder == expectedSeqs);
      CHECK(std::is_sorted(probeGuard.actualOrder.begin(), probeGuard.actualOrder.end()));
    }
    CHECK(wobj.lastDeferredSyncVisited() == 6);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    assertDeferredInvariants(wobj);
    for(const auto& up : WorldDeferredAnimContract::npcArr(wobj)) {
      CHECK(!up->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*up) == 0);
      }
  }

  // 1b. Order preservation across addNpc, takeNpc, and updateSimTiers(true) sorting npcArr.
  {
    hero->mutableHandle().id = -1000000;
    for(size_t i = 0; i < npcs.size(); ++i)
      npcs[i]->mutableHandle().id = int32_t(10000 - i);

    auto takenMid = wobj.takeNpc(npcs[30]);
    CHECK(takenMid != nullptr);
    CHECK(!WorldDeferredAnimContract::inNpcArr(*takenMid));
    takenMid.reset();

    auto* addedHi = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{2.f, 0.f, 2.f});
    auto* addedLo = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{4.f, 0.f, 4.f});
    CHECK(addedHi != nullptr && addedLo != nullptr);
    if(addedHi != nullptr && addedLo != nullptr) {
      addedHi->setProcessPolicy(NpcProcessPolicy::AiFar2);
      addedLo->setProcessPolicy(NpcProcessPolicy::AiFar2);
      addedHi->mutableHandle().id = 15000;
      addedLo->mutableHandle().id = 50;
      }

    WorldDeferredAnimContract::updateSimTiersBeforeTick(wobj);
    assertDeferredInvariants(wobj);

    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    CHECK(arr.size() >= 65);
    for(size_t i = 1; i < arr.size(); ++i)
      CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);

    // Defer sparse indices in reverse npcArr order.
    const size_t picks[] = {arr.size() - 1, arr.size() - 11, arr.size() / 2, 12, 2};
    for(size_t idx : picks)
      arr[idx]->deferAnimation(16);

    const auto expected     = expectedOrderFromArr(wobj);
    const auto expectedSeqs = expectedOrderSeqFromArr(wobj);
    CHECK(expected.size() == 5);
    CHECK(expectedSeqs.size() == 5);

    {
      DeferredSyncOrderProbeGuard probeGuard(wobj);
      wobj.syncDeferredAnimation();
      CHECK(probeGuard.actualOrder == expectedSeqs);
      CHECK(std::is_sorted(probeGuard.actualOrder.begin(), probeGuard.actualOrder.end()));
    }
    CHECK(wobj.lastDeferredSyncVisited() == 5);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    assertDeferredInvariants(wobj);
  }

  // 1c. Parallel Workers::parallelFor deferral via wobj.updateAnimation(dt).
  {
    AnimationLod::View view;
    CHECK(WorldDeferredAnimContract::makeAnimLodView(wobj, view));
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    for(const auto& up : arr) {
      if(up->isPlayer())
        continue;
      up->setProcessPolicy(NpcProcessPolicy::AiFar2);
      CHECK(!view.visible(*up));
      CHECK(!view.nearCamera(*up));
      }

    for(int step = 0; step < 4 && WorldDeferredAnimContract::deferredCount(wobj) < 16; ++step)
      wobj.updateAnimation(16);

    const size_t parallelDeferred = WorldDeferredAnimContract::deferredCount(wobj);
    CHECK(parallelDeferred >= 16);
    CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
    assertDeferredInvariants(wobj);

    const auto expected     = expectedOrderFromArr(wobj);
    const auto expectedSeqs = expectedOrderSeqFromArr(wobj);
    CHECK(expected.size() == parallelDeferred);
    CHECK(expectedSeqs.size() == parallelDeferred);

    {
      DeferredSyncOrderProbeGuard probeGuard(wobj);
      wobj.syncDeferredAnimation();
      CHECK(probeGuard.actualOrder == expectedSeqs);
      CHECK(std::is_sorted(probeGuard.actualOrder.begin(), probeGuard.actualOrder.end()));
    }
    CHECK(wobj.lastDeferredSyncVisited() == parallelDeferred);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    assertDeferredInvariants(wobj);
    for(const auto& up : arr) {
      CHECK(!up->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*up) == 0);
      }
  }

  // 2. Re-queuing / multiple deferrals on the same NPC.
  {
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    Npc* target = arr[3].get();
    target->deferAnimation(16);
    target->deferAnimation(32);
    target->deferSocietyAnimation(16);

    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 1);
    CHECK(WorldDeferredAnimContract::deferredList(wobj)[0] == target);
    CHECK(WorldDeferredAnimContract::pendingDt(*target) == uint64_t(64));
    assertDeferredInvariants(wobj);

    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 1);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    CHECK(!target->hasDeferredAnimation());
    CHECK(WorldDeferredAnimContract::pendingDt(*target) == uint64_t(0));
    CHECK(WorldDeferredAnimContract::deferredIdx(*target) == uint32_t(-1));

    // Re-defer after sync.
    target->deferAnimation(20);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 1);
    CHECK(WorldDeferredAnimContract::pendingDt(*target) == uint64_t(20));
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 1);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    CHECK(!target->hasDeferredAnimation());
  }

  // 3. takeNpc & removeNpc safety on deferred NPCs.
  {
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    CHECK(arr.size() >= 20);
    Npc* a = arr[2].get();
    Npc* b = arr[4].get();
    Npc* c = arr[6].get();
    Npc* d = arr[8].get();
    Npc* e = arr[10].get();
    Npc* f = arr[12].get();
    Npc* x = arr[14].get();
    Npc* y = arr[16].get();

    for(Npc* p : {a, b, c, d, e, f})
      p->deferAnimation(16);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 6);

    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(WorldDeferredAnimContract::nativePoseSlot(*b) != uint32_t(-1));

    auto takenB = wobj.takeNpc(b);
    CHECK(takenB != nullptr);
    if(takenB != nullptr) {
      CHECK(!WorldDeferredAnimContract::inNpcArr(*takenB));
      CHECK(WorldDeferredAnimContract::deferredIdx(*takenB) == uint32_t(-1));
      CHECK(WorldDeferredAnimContract::nativePoseSlot(*takenB) == uint32_t(-1));
      CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*takenB) == uint32_t(-1));
      CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
      // Out-of-npcArr NPC passed to updateSocietyDispatch after rebuild must safely no-op.
      WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
      const auto poseCountBefore = WorldDeferredAnimContract::nativePoseIndices(wobj).size();
      WorldDeferredAnimContract::updateSocietyDispatch(wobj, *takenB);
      CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() == poseCountBefore);
      CHECK(WorldDeferredAnimContract::nativePoseSlot(*takenB) == uint32_t(-1));
      takenB.reset();
      }
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 5);

    wobj.removeNpc(*d);
    CHECK(!WorldDeferredAnimContract::inNpcArr(*d));
    CHECK(WorldDeferredAnimContract::deferredIdx(*d) == uint32_t(-1));
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 4);

    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 4);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    for(Npc* p : {a, c, e, f}) {
      CHECK(!p->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*p) == 0);
      }
    assertDeferredInvariants(wobj);

    // Removing all deferred NPCs leaves syncDeferredAnimation visiting 0.
    x->deferAnimation(16);
    y->deferSocietyAnimation(24);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 2);
    auto takenX = wobj.takeNpc(x);
    CHECK(takenX != nullptr);
    takenX.reset();
    wobj.removeNpc(*y);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 0);
    assertDeferredInvariants(wobj);
  }

  // 4. World save/load reset invariance.
  {
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    CHECK(arr.size() >= 10);
    arr[1]->deferAnimation(16);
    arr[3]->deferDistantAnimation(20, world->tickCount());
    arr[5]->deferSocietyAnimation(24);
    arr[7]->deferAnimation(32);
    arr[9]->deferAnimation(16);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 5);

    std::vector<modkit::EntityId> savedIds;
    savedIds.reserve(arr.size());
    for(const auto& up : arr)
      savedIds.push_back(up->entityId());

    std::vector<uint8_t> saveBytes;
    {
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "DeferredAnim Contract Save", emptyThumb);
    }
    CHECK(!saveBytes.empty());
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
    for(const auto& up : arr) {
      CHECK(!up->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*up) == 0);
      }

    const uint32_t savedNpcCount = world->npcCount();
    session.reset();

    {
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
      CHECK(reloaded->world() != nullptr);
      CHECK(reloaded->player() != nullptr);
      if(reloaded->world() != nullptr) {
        auto* rw = reloaded->world();
        auto& rwo = WorldDeferredAnimContract::wobj(*rw);
        CHECK(rw->npcCount() == savedNpcCount);
        CHECK(WorldDeferredAnimContract::deferredCount(rwo) == 0);
        CHECK(WorldDeferredAnimContract::pendingChangeCount(rwo) == 0);
        CHECK(rwo.lastDeferredSyncVisited() == 0);
        assertDeferredInvariants(rwo);
        for(size_t i = 0; i < savedIds.size(); ++i) {
          if(savedIds[i].valid())
            CHECK(rw->findNpcByEntityId(savedIds[i]) != nullptr);
          }
        // Verify deferred tracking remains functional after load.
        const auto& rarr = WorldDeferredAnimContract::npcArr(rwo);
        CHECK(rarr.size() >= 2);
        if(rarr.size() >= 2) {
          rarr[1]->deferAnimation(16);
          CHECK(WorldDeferredAnimContract::deferredCount(rwo) == 1);
          rwo.syncDeferredAnimation();
          CHECK(rwo.lastDeferredSyncVisited() == 1);
          CHECK(WorldDeferredAnimContract::deferredCount(rwo) == 0);
          }
        }
    }
  }
  }

void test10kScaleAndBenchmark(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldDeferredAnimContract::wobj(*world);
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);

  Npc* probe = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  CHECK(probe != nullptr);
  if(probe == nullptr)
    return;
  const Tempest::Vec3 farPos = findFarOutsidePosition(wobj, *probe, camOrigin);
  probe->setPosition(farPos);
  probe->updateTransform();
  probe->setProcessPolicy(NpcProcessPolicy::AiFar2);

  constexpr size_t kTargetTotalNpcs = 10001;
  while(wobj.npcCount() < kTargetTotalNpcs) {
    const size_t idx = wobj.npcCount();
    const float  dx  = float(idx % 10);
    const float  dz  = float((idx / 10) % 10);
    Npc*         n   = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{dx, 0.f, dz});
    if(n == nullptr) {
      CHECK(n != nullptr);
      return;
      }
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }

  const size_t totalNpcs = wobj.npcCount();
  CHECK(totalNpcs >= 10000);
  WorldDeferredAnimContract::updateSimTiersBeforeTick(wobj);
  const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
  std::vector<Npc*> nonPlayerNpcs;
  nonPlayerNpcs.reserve(arr.size());
  for(size_t i = 0; i < arr.size(); ++i) {
    if(!arr[i]->isPlayer()) {
      arr[i]->setProcessPolicy(NpcProcessPolicy::AiFar2);
      nonPlayerNpcs.push_back(arr[i].get());
      }
    }
  CHECK(nonPlayerNpcs.size() >= 10000);
  assertDeferredInvariants(wobj);

  // 1. Empty queue at 10k+ scale.
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);

  // 2. Clear via updateAnimation(), Npc::syncDeferredAnimation(), and catchUpAnimation() at 10k+ scale.
  for(Npc* p : nonPlayerNpcs)
    p->deferAnimation(16);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == nonPlayerNpcs.size());

  for(Npc* p : nonPlayerNpcs)
    p->updateAnimation(0);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);

  for(size_t i = 0; i < 16 && i < nonPlayerNpcs.size(); ++i)
    nonPlayerNpcs[i]->deferAnimation(16);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 16);
  for(size_t i = 0; i < 16 && i < nonPlayerNpcs.size(); ++i)
    nonPlayerNpcs[i]->syncDeferredAnimation();
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);

  // catchUpAnimation() clear when camera moves near all deferred 10k+ NPCs.
  wobj.updateAnimation(16);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) > 0);
  configureHeadlessCamera(*session, farPos + Tempest::Vec3{0.f, 100.f, 0.f});
  wobj.catchUpAnimation();
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);
  configureHeadlessCamera(*session, camOrigin);
  assertDeferredInvariants(wobj);

  // 3. 10k+ Before/After Visit-Count & Comparable Timing Comparison.
  using Clock = std::chrono::steady_clock;
  constexpr size_t kWarmupRounds = 10;
  constexpr size_t kBenchRounds  = 200;
  constexpr size_t kSparseK      = 64;

  std::vector<Npc*> sparseTargets;
  sparseTargets.reserve(kSparseK);
  const size_t stride = nonPlayerNpcs.size() / kSparseK;
  for(size_t k = 0; k < kSparseK; ++k)
    sparseTargets.push_back(nonPlayerNpcs[k * stride]);

  // Warmup.
  for(size_t r = 0; r < kWarmupRounds; ++r) {
    const auto [bv, bu] = WorldDeferredAnimContract::baselineFullScan(wobj);
    CHECK(bv == totalNpcs && bu == 0);
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 0);

    for(Npc* p : sparseTargets)
      p->deferAnimation(16);
    const auto [sv, su] = WorldDeferredAnimContract::baselineFullScan(wobj);
    CHECK(sv == totalNpcs && su == kSparseK);
    for(Npc* p : sparseTargets)
      p->deferAnimation(16);
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == kSparseK);
    }

  // Empty queue (N >= 10000, K = 0).
  std::vector<double> emptyBeforeUs;
  std::vector<double> emptyAfterUs;
  emptyBeforeUs.reserve(kBenchRounds);
  emptyAfterUs.reserve(kBenchRounds);

  for(size_t r = 0; r < kBenchRounds; ++r) {
    auto runBefore = [&]() {
      const auto t0       = Clock::now();
      const auto [bv, bu] = WorldDeferredAnimContract::baselineFullScan(wobj);
      const auto t1       = Clock::now();
      CHECK(bv == totalNpcs);
      CHECK(bu == 0);
      emptyBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    auto runAfter = [&]() {
      const auto t0 = Clock::now();
      wobj.syncDeferredAnimation();
      const auto t1 = Clock::now();
      CHECK(wobj.lastDeferredSyncVisited() == 0);
      emptyAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    if((r & 1u) == 0u) {
      runBefore();
      runAfter();
      } else {
      runAfter();
      runBefore();
      }
    }

  const TimingStats emptyBeforeStats = summarizeTimings(emptyBeforeUs);
  const TimingStats emptyAfterStats  = summarizeTimings(emptyAfterUs);
  std::printf("BENCH empty_queue N=%zu K=0 rounds=%zu "
              "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f before_total_ms=%.3f "
              "after_visited=0 after_median_us=%.3f after_p95_us=%.3f after_total_ms=%.3f\n",
              totalNpcs, kBenchRounds,
              totalNpcs, emptyBeforeStats.medianUs, emptyBeforeStats.p95Us, emptyBeforeStats.totalMs,
              emptyAfterStats.medianUs, emptyAfterStats.p95Us, emptyAfterStats.totalMs);

  // Non-empty sparse queue (N >= 10000, K = 64).
  std::vector<double> sparseBeforeUs;
  std::vector<double> sparseAfterUs;
  sparseBeforeUs.reserve(kBenchRounds);
  sparseAfterUs.reserve(kBenchRounds);

  for(size_t r = 0; r < kBenchRounds; ++r) {
    auto runBefore = [&]() {
      for(Npc* p : sparseTargets)
        p->deferAnimation(16);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == kSparseK);
      const auto t0       = Clock::now();
      const auto [sv, su] = WorldDeferredAnimContract::baselineFullScan(wobj);
      const auto t1       = Clock::now();
      CHECK(sv == totalNpcs);
      CHECK(su == kSparseK);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
      for(Npc* p : sparseTargets)
        CHECK(!p->hasDeferredAnimation());
      sparseBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    auto runAfter = [&]() {
      for(Npc* p : sparseTargets)
        p->deferAnimation(16);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == kSparseK);
      const auto t0 = Clock::now();
      wobj.syncDeferredAnimation();
      const auto t1 = Clock::now();
      CHECK(wobj.lastDeferredSyncVisited() == kSparseK);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
      for(Npc* p : sparseTargets)
        CHECK(!p->hasDeferredAnimation());
      sparseAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    if((r & 1u) == 0u) {
      runBefore();
      runAfter();
      } else {
      runAfter();
      runBefore();
      }
    }

  const TimingStats sparseBeforeStats = summarizeTimings(sparseBeforeUs);
  const TimingStats sparseAfterStats  = summarizeTimings(sparseAfterUs);
  std::printf("BENCH sparse_queue N=%zu K=%zu rounds=%zu "
              "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f before_total_ms=%.3f "
              "after_visited=%zu after_median_us=%.3f after_p95_us=%.3f after_total_ms=%.3f\n",
              totalNpcs, kSparseK, kBenchRounds,
              totalNpcs, sparseBeforeStats.medianUs, sparseBeforeStats.p95Us, sparseBeforeStats.totalMs,
              kSparseK, sparseAfterStats.medianUs, sparseAfterStats.p95Us, sparseAfterStats.totalMs);

  // 4. Incremental WorldObjects::refreshSocietyPoseDispatch() correctness, re-entrancy & 10k+ A/B/B/A benchmark.
  auto assertNativePoseInvariants = [&](const WorldObjects& wo) {
    CHECK(!WorldDeferredAnimContract::npcDispatchDirty(wo));
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wo));
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wo));
    const auto& actual = WorldDeferredAnimContract::nativePoseIndices(wo);
    std::vector<size_t> expected;
    WorldDeferredAnimContract::baselineFullPoseScan(wo, expected);
    CHECK(actual == expected);
    for(size_t k = 1; k < actual.size(); ++k)
      CHECK(actual[k - 1] < actual[k]);
    const auto& npcs = WorldDeferredAnimContract::npcArr(wo);
    for(size_t i = 0; i < npcs.size(); ++i) {
      const Npc& n = *npcs[i];
      const bool want = !WorldDeferredAnimContract::societyPoseSuspended(n) &&
                        WorldDeferredAnimContract::farOpponent(n) == nullptr;
      const uint32_t slot = WorldDeferredAnimContract::nativePoseSlot(n);
      if(want) {
        CHECK(slot < actual.size() && actual[slot] == i);
        } else {
        CHECK(slot == uint32_t(-1));
        }
      }
    };

  // 4a. Inline build inside refreshSocietyDispatch() leaves nativePoseIndices ready without a second O(N) scan.
  WorldDeferredAnimContract::invalidateNpcOrder(wobj);
  CHECK(WorldDeferredAnimContract::npcDispatchDirty(wobj));
  CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
  WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
  assertNativePoseInvariants(wobj);

  // 4b. No-op updateSocietyDispatch() churn (e.g. walk-interval plan/finish) must not dirty pose dispatch.
  for(size_t i = 0; i < 32 && i < nonPlayerNpcs.size(); ++i)
    WorldDeferredAnimContract::updateSocietyDispatch(wobj, *nonPlayerNpcs[i]);
  CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
  CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));

  // 4c. Incremental suspend/resume (head, middle, tail, out-of-order, overlap with farOpponent, idempotency).
  {
    const size_t nCount = nonPlayerNpcs.size();
    Npc* nHead = nonPlayerNpcs[0];
    Npc* nMid  = nonPlayerNpcs[nCount / 2];
    const size_t actualTailIdx = WorldDeferredAnimContract::nativePoseIndices(wobj).back();
    Npc* nTail = arr[actualTailIdx].get();

    // Tail removal stays in order (no sort needed), and tail re-append also stays in order.
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nTail, true);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nTail, false);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    assertNativePoseInvariants(wobj);

    // Middle & head suspend + duplicate idempotent suspend.
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nMid, true);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, true);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, true);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    // Overlap: both societyPoseSuspended and farOpponent set; clearing only one keeps NPC excluded.
    WorldDeferredAnimContract::setFarOpponent(wobj, *nMid, nHead);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nMid, false);
    CHECK(WorldDeferredAnimContract::nativePoseSlot(*nMid) == uint32_t(-1));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    // Clearing farOpponent re-admits nMid; resume remaining in descending order.
    WorldDeferredAnimContract::setFarOpponent(wobj, *nMid, nullptr);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, false);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, false);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 4d. Re-entrancy protection during loopSparse (nativePoseIterDepth > 0):
  //     mutations must not alter nativePoseIndices mid-iteration and must recover cleanly afterwards.
  {
    const std::vector<size_t> frozenSnapshot = WorldDeferredAnimContract::nativePoseIndices(wobj);
    Npc* nA = nonPlayerNpcs[10];
    Npc* nB = nonPlayerNpcs[20];
    WorldDeferredAnimContract::setNativePoseIterDepth(wobj, 1);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nA, true);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);
    CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));

    WorldDeferredAnimContract::invalidateNpcOrder(wobj);
    WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);
    CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);
    CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nB, true);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);

    WorldDeferredAnimContract::setNativePoseIterDepth(wobj, 0);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nA, false);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nB, false);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 4d2. Empty nativePoseIndices transition (all NPCs suspended -> empty -> resume 1 -> suspend 1 -> restore).
  {
    for(const auto& up : arr)
      WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *up, true);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).empty());
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nonPlayerNpcs[0], false);
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() == 1);
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nonPlayerNpcs[0], true);
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).empty());
    assertNativePoseInvariants(wobj);

    for(const auto& up : arr)
      WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *up, false);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 4e. 10k+ paired A/B/B/A microbenchmark: N >= 10000 NPCs with K = 256 active posed NPCs.
  {
    constexpr size_t kActivePoseK = 256;
    const size_t activeStride = std::max<size_t>(1, nonPlayerNpcs.size() / kActivePoseK);
    std::vector<Npc*> activePosed;
    std::vector<Npc*> suspendedPool;
    activePosed.reserve(kActivePoseK);
    suspendedPool.reserve(nonPlayerNpcs.size());
    for(size_t i = 0; i < nonPlayerNpcs.size(); ++i) {
      if((i % activeStride) == 0 && activePosed.size() < kActivePoseK) {
        activePosed.push_back(nonPlayerNpcs[i]);
        } else {
        WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nonPlayerNpcs[i], true);
        suspendedPool.push_back(nonPlayerNpcs[i]);
        }
      }
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() >= kActivePoseK);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() <= kActivePoseK + 4);

    std::vector<size_t> baselineOut;
    baselineOut.reserve(totalNpcs);
    std::vector<double> noopBeforeUs, noopAfterUs;
    std::vector<double> churnBeforeUs, churnAfterUs;
    noopBeforeUs.reserve(kBenchRounds);
    noopAfterUs.reserve(kBenchRounds);
    churnBeforeUs.reserve(kBenchRounds);
    churnAfterUs.reserve(kBenchRounds);

    // Scenario A: walk-interval / position churn (16 updateSocietyDispatch calls with unchanged pose flags).
    for(size_t r = 0; r < kBenchRounds; ++r) {
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        for(size_t u = 0; u < 16; ++u)
          WorldDeferredAnimContract::updateSocietyDispatch(wobj, *suspendedPool[(r * 16 + u) % suspendedPool.size()]);
        WorldDeferredAnimContract::baselineFullPoseScan(wobj, baselineOut);
        const auto t1 = Clock::now();
        CHECK(baselineOut == WorldDeferredAnimContract::nativePoseIndices(wobj));
        noopBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        for(size_t u = 0; u < 16; ++u)
          WorldDeferredAnimContract::updateSocietyDispatch(wobj, *suspendedPool[(r * 16 + u) % suspendedPool.size()]);
        WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
        const auto t1 = Clock::now();
        CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
        CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
        noopAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    // Scenario B: 8 pose-suspension transitions per frame (4 suspend + 4 resume, out of order).
    for(size_t r = 0; r < kBenchRounds; ++r) {
      const size_t aOff = (r * 4) % (activePosed.size() - 4);
      const size_t sOff = (r * 4) % (suspendedPool.size() - 4);
      auto toggleDownUp = [&]() {
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *activePosed[aOff + u], true);
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *suspendedPool[sOff + u], false);
        };
      auto restoreToggle = [&]() {
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *suspendedPool[sOff + u], true);
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *activePosed[aOff + u], false);
        WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
        };
      auto runBefore = [&]() {
        toggleDownUp();
        const auto t0 = Clock::now();
        WorldDeferredAnimContract::baselineFullPoseScan(wobj, baselineOut);
        const auto t1 = Clock::now();
        churnBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        restoreToggle();
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        toggleDownUp();
        WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
        const auto t1 = Clock::now();
        churnAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        WorldDeferredAnimContract::baselineFullPoseScan(wobj, baselineOut);
        CHECK(baselineOut == WorldDeferredAnimContract::nativePoseIndices(wobj));
        restoreToggle();
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    const TimingStats noopBeforeStats  = summarizeTimings(noopBeforeUs);
    const TimingStats noopAfterStats   = summarizeTimings(noopAfterUs);
    const TimingStats churnBeforeStats = summarizeTimings(churnBeforeUs);
    const TimingStats churnAfterStats  = summarizeTimings(churnAfterUs);
    std::printf("BENCH pose_dispatch_noop_churn N=%zu K=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                totalNpcs, WorldDeferredAnimContract::nativePoseIndices(wobj).size(), kBenchRounds,
                noopBeforeStats.medianUs, noopBeforeStats.p95Us, noopAfterStats.medianUs, noopAfterStats.p95Us);
    std::printf("BENCH pose_dispatch_toggle_8 N=%zu K=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                totalNpcs, WorldDeferredAnimContract::nativePoseIndices(wobj).size(), kBenchRounds,
                churnBeforeStats.medianUs, churnBeforeStats.p95Us, churnAfterStats.medianUs, churnAfterStats.p95Us);

    // Restore suspended NPCs cleanly.
    for(Npc* p : suspendedPool)
      WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *p, false);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 5. Active-set WorldObjects::prepareRagdolls() invariants, transitions & 10k+ paired A/B/B/A benchmark.
  {
    auto assertRagdollPrepareInvariants = [&](const WorldObjects& wo, bool requireSorted = true) {
      if(requireSorted)
        CHECK(!WorldDeferredAnimContract::ragdollPrepareOrderDirty(wo));
      const auto& list = WorldDeferredAnimContract::ragdollPrepareNpcs(wo);
      const bool checkOrder = !WorldDeferredAnimContract::ragdollPrepareOrderDirty(wo);
      for(size_t k = 0; k < list.size(); ++k) {
        CHECK(list[k] != nullptr);
        CHECK(WorldDeferredAnimContract::inNpcArr(*list[k]));
        CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*list[k]) == uint32_t(k));
        if(checkOrder && k > 0) {
          CHECK(WorldDeferredAnimContract::societyDispatchIndex(*list[k - 1]) <
                WorldDeferredAnimContract::societyDispatchIndex(*list[k]));
          }
        }
      const auto& npcs = WorldDeferredAnimContract::npcArr(wo);
      for(const auto& up : npcs) {
        const Npc& n = *up;
        const uint32_t idx = WorldDeferredAnimContract::ragdollPrepareIdx(n);
        if(!WorldDeferredAnimContract::canParkRagdollPrepare(n)) {
          CHECK(idx < list.size() && list[idx] == &n);
          }
        if(idx != uint32_t(-1)) {
          CHECK(idx < list.size() && list[idx] == &n);
          }
        }
      };

    // 5a. Ensure all non-player NPCs are Simplified so they self-park on prepareRagdolls().
    for(Npc* p : nonPlayerNpcs)
      p->setSimTier(NpcSimTier::Simplified);
    wobj.prepareRagdolls(); // first pass parks all eligible Simplified NPCs
    wobj.prepareRagdolls(); // second pass visits only non-parkable active NPCs (player)
    assertRagdollPrepareInvariants(wobj);
    const size_t baseActiveVisited = wobj.lastRagdollPrepareVisited();
    CHECK(baseActiveVisited <= 4);
    CHECK(WorldDeferredAnimContract::ragdollPrepareNpcs(wobj).size() == baseActiveVisited);

    // 5b. Tier promotion (Simplified -> Full -> Simplified) & logicalPhysics transitions.
    Npc* nFirst = nonPlayerNpcs[0];
    Npc* nMid   = nonPlayerNpcs[nonPlayerNpcs.size() / 2];
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nFirst) == uint32_t(-1));
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));

    // Promote out of order to verify deterministic ascending societyDispatchIndex sort.
    nMid->setSimTier(NpcSimTier::Full);
    nFirst->setSimTier(NpcSimTier::Full);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nFirst) != uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited + 2);
    CHECK(WorldDeferredAnimContract::ragdollPrepareNpcs(wobj).size() == baseActiveVisited + 2);

    // Logical physics parks even a Full-tier NPC on next prepareRagdolls(), and clearing logicalPhysics wakes it.
    nMid->setLogicalPhysics(true);
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj, false);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj, true);
    nMid->setLogicalPhysics(false);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj, true);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));

    // 5c. Sleep/wake via updateSocietyDispatch removes on sleep and re-admits on wake.
    WorldDeferredAnimContract::setSocietySleeping(wobj, *nMid, true);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited + 1);
    WorldDeferredAnimContract::setSocietySleeping(wobj, *nMid, false);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited + 2);

    // Demote back to Simplified -> self-parks cleanly.
    nFirst->setSimTier(NpcSimTier::Simplified);
    nMid->setSimTier(NpcSimTier::Simplified);
    wobj.prepareRagdolls(); // runs once and self-parks both
    wobj.prepareRagdolls(); // steady-state visits only baseActiveVisited
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nFirst) == uint32_t(-1));
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));

    // 5d. Global physics-flag toggle triggers policy-stamp resync cleanly.
    {
      auto& physFlags = const_cast<Settings::PhysicsFlags&>(Settings::physicsFlags());
      const bool prevRagdoll = physFlags.ragdoll;
      physFlags.ragdoll = !prevRagdoll;
      wobj.prepareRagdolls();
      assertRagdollPrepareInvariants(wobj);
      physFlags.ragdoll = prevRagdoll;
      wobj.prepareRagdolls();
      assertRagdollPrepareInvariants(wobj);
      }

    // 5e. 10k+ paired A/B/B/A microbenchmark: N >= 10000 NPCs, K = 64 Full + rest Simplified parked.
    constexpr size_t kActiveRagdollK = 64;
    const size_t ragStride = std::max<size_t>(1, nonPlayerNpcs.size() / kActiveRagdollK);
    std::vector<Npc*> fullNpcs;
    fullNpcs.reserve(kActiveRagdollK);
    for(size_t k = 0; k < kActiveRagdollK; ++k) {
      Npc* p = nonPlayerNpcs[k * ragStride];
      p->setSimTier(NpcSimTier::Full);
      fullNpcs.push_back(p);
      }
    wobj.prepareRagdolls();
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    const size_t expectedActiveK = baseActiveVisited + kActiveRagdollK;
    CHECK(wobj.lastRagdollPrepareVisited() == expectedActiveK);

    std::vector<double> prepBeforeUs, prepAfterUs;
    prepBeforeUs.reserve(kBenchRounds);
    prepAfterUs.reserve(kBenchRounds);
    for(size_t r = 0; r < kBenchRounds; ++r) {
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        const size_t v = WorldDeferredAnimContract::baselineFullPrepareRagdolls(wobj);
        const auto t1 = Clock::now();
        CHECK(v == totalNpcs);
        prepBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        wobj.prepareRagdolls();
        const auto t1 = Clock::now();
        CHECK(wobj.lastRagdollPrepareVisited() == expectedActiveK);
        prepAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    const TimingStats prepBeforeStats = summarizeTimings(prepBeforeUs);
    const TimingStats prepAfterStats  = summarizeTimings(prepAfterUs);
    std::printf("BENCH prepare_ragdolls N=%zu K=%zu rounds=%zu "
                "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f "
                "after_visited=%zu after_median_us=%.3f after_p95_us=%.3f\n",
                totalNpcs, expectedActiveK, kBenchRounds,
                totalNpcs, prepBeforeStats.medianUs, prepBeforeStats.p95Us,
                expectedActiveK, prepAfterStats.medianUs, prepAfterStats.p95Us);

    for(Npc* p : fullNpcs)
      p->setSimTier(NpcSimTier::Simplified);
    wobj.prepareRagdolls();
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    }

  // 6. Sparse idle NPC cadence wheel (WorldObjects::prepareIdleNpcCadence):
  //    10k+ real-WorldObjects bit-exact parity, edge cases & paired A/B/B/A microbenchmarks.
  {
    static_assert(sizeof(NpcSimTick::State) <= 24,
                  "NpcSimTick::State must not grow for sparse idle cadence buckets");

    WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
    const size_t words = WorldDeferredAnimContract::nativeNpcMask(wobj).size();
    CHECK(words > 150);

    // Dense reference oracle mirroring the pre-change 199-mask WorldObjects cadence wheel.
    struct DenseWheelOracle final {
      std::array<std::vector<uint64_t>, NpcSimTick::MaxPeriodMs> phase;
      std::array<std::vector<uint64_t>, WorldDeferredAnimContract::IdleAgeSlots> age;
      std::vector<uint64_t> parked, ready, walkParked, nativeParked, urgent;
      uint64_t period = 0;

      void rebuild(size_t w, uint64_t p) {
        period = p;
        parked.assign(w, 0);
        ready.assign(w, 0);
        walkParked.assign(w, 0);
        nativeParked.assign(w, 0);
        urgent.assign(w, 0);
        for(auto& m : phase) m.assign(w, 0);
        for(auto& m : age)   m.assign(w, 0);
        }

      void prepare(uint64_t clock, uint64_t dt) {
        if(period == 0)
          return;
        if(dt >= period) {
          ready = parked;
          return;
          }
        std::fill(ready.begin(), ready.end(), 0);
        const uint64_t prev = clock - dt;
        for(uint64_t t = prev + 1; t <= clock; ++t) {
          const auto& m = phase[t % period];
          for(size_t i = 0; i < m.size(); ++i)
            ready[i] |= m[i];
          }
        for(uint64_t t = prev + 1; t <= clock + dt; ++t) {
          const auto& m = age[t % WorldDeferredAnimContract::IdleAgeSlots];
          for(size_t i = 0; i < m.size(); ++i)
            ready[i] |= m[i];
          }
        }

      void park(size_t idx, uint64_t ph, uint64_t lastTick, bool walk, bool nativeCombat) {
        const size_t w = idx / 64;
        const uint64_t bit = uint64_t(1) << (idx % 64);
        const uint64_t ag = lastTick + 3 * period / 2 + 1;
        parked[w] |= bit;
        if(walk) walkParked[w] |= bit;
        if(nativeCombat) nativeParked[w] |= bit;
        ready[w] |= bit;
        phase[ph][w] |= bit;
        age[ag % WorldDeferredAnimContract::IdleAgeSlots][w] |= bit;
        }

      void unpark(size_t idx, uint64_t ph, uint64_t lastTick) {
        const size_t w = idx / 64;
        const uint64_t bit = uint64_t(1) << (idx % 64);
        const uint64_t ag = lastTick + 3 * period / 2 + 1;
        parked[w] &= ~bit;
        walkParked[w] &= ~bit;
        nativeParked[w] &= ~bit;
        urgent[w] &= ~bit;
        phase[ph][w] &= ~bit;
        age[ag % WorldDeferredAnimContract::IdleAgeSlots][w] &= ~bit;
        }

      void noteUrgent(size_t idx) {
        urgent[idx / 64] |= (uint64_t(1) << (idx % 64));
        }

      size_t heapBytes() const noexcept {
        size_t total = 0;
        for(const auto& m : phase) total += m.capacity() * sizeof(uint64_t);
        for(const auto& m : age)   total += m.capacity() * sizeof(uint64_t);
        return total;
        }
      };

    const uint64_t savedClock = WorldDeferredAnimContract::simTickClock(wobj);
    uint64_t clock = 10000;
    WorldDeferredAnimContract::setSimTickClock(wobj, clock);
    WorldDeferredAnimContract::invalidateNpcOrder(wobj);
    WorldDeferredAnimContract::refreshSocietyDispatch(wobj);

    // 6a. P = 0 (empty wheel): 0 B bucket heap, 0 ready bits, period=0 releases everything.
    WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, 8, 33);
    CHECK(WorldDeferredAnimContract::idlePeriod(wobj) == 33);
    CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 0);
    CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) == 0);
    CHECK(WorldDeferredAnimContract::idlePhaseNonEmptyCount(wobj) == 0);
    CHECK(WorldDeferredAnimContract::idleAgeNonEmptyCount(wobj) == 0);

    // 6b. Multi-frame bit-exact parity across Sparse, Dense, dt=0, dt=8, dt=16, dt=25 (age deadline!),
    //     dt=33 (dt>=period fast path), noteIdleNpcChange (idleUrgent), and period change (33 -> 50 -> 0 -> 33).
    DenseWheelOracle oracle;
    oracle.rebuild(words, 33);

    const auto& curArr = WorldDeferredAnimContract::npcArr(wobj);
    std::vector<uint64_t> parkedLastTick(curArr.size(), 0);
    std::vector<uint8_t>  isParked(curArr.size(), 0);
    auto verifyWheelParity = [&]() {
      CHECK(WorldDeferredAnimContract::idleReady(wobj) == oracle.ready);
      CHECK(WorldDeferredAnimContract::idleParked(wobj) == oracle.parked);
      CHECK(WorldDeferredAnimContract::assertIdlePoolAllZero(wobj));
      size_t pop = 0;
      for(const uint64_t m : oracle.parked)
        pop += size_t(std::popcount(m));
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == pop);
      };

    // Park 400 scattered NPCs (Sparse mode on words=157 where maxSparseCap=64 -> promotes > 40 words).
    for(size_t k = 0; k < 400; ++k) {
      const size_t idx = (k * 23 + 1) % curArr.size();
      if(isParked[idx])
        continue;
      Npc& npc = *curArr[idx];
      npc.simTick().pending = (k % 3) * 4;
      npc.simTick().walkScheduled = ((k & 3u) == 0u);
      const uint64_t ph = NpcSimTick::phase(npc, 33);
      const uint64_t lastTick = clock - npc.simTick().pending;
      WorldDeferredAnimContract::parkIdleNpc(wobj, npc, (k & 7u) == 0u);
      oracle.park(idx, ph, lastTick, npc.simTick().walkScheduled, (k & 7u) == 0u);
      parkedLastTick[idx] = lastTick;
      isParked[idx] = 1;
      }
    verifyWheelParity();
    CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) < oracle.heapBytes() / 4);

    // Trigger urgent wake on several parked NPCs before stepping.
    for(size_t k = 0; k < 15; ++k) {
      const size_t idx = (k * 23 + 1) % curArr.size();
      if(isParked[idx]) {
        WorldDeferredAnimContract::noteIdleNpcChange(wobj, *curArr[idx]);
        oracle.noteUrgent(idx);
        }
      }

    const uint64_t stepSchedule[] = {0, 8, 8, 8, 16, 25, 8, 33, 8, 8, 22, 0, 8};
    for(size_t step = 0; step < sizeof(stepSchedule) / sizeof(stepSchedule[0]); ++step) {
      const uint64_t dt = stepSchedule[step];
      const uint64_t prev = clock;
      clock += dt;
      WorldDeferredAnimContract::setSimTickClock(wobj, clock);
      WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, dt, 33);
      oracle.prepare(clock, dt);
      verifyWheelParity();

      // On step 0 (dt == 0), idleReady is all zeros, yet noteIdleNpcChange (idleUrgent) must make urgent NPCs visitable.
      if(step == 0) {
        size_t urgentSeen = 0;
        for(size_t idx = WorldDeferredAnimContract::nextNativeNpc(wobj, 0, false, true);
            idx < curArr.size();
            idx = WorldDeferredAnimContract::nextNativeNpc(wobj, idx + 1, false, true)) {
          const size_t w = idx / 64;
          const uint64_t bit = uint64_t(1) << (idx % 64);
          if((oracle.parked[w] & bit) != 0) {
            CHECK((oracle.urgent[w] & bit) != 0);
            ++urgentSeen;
            }
          }
        CHECK(urgentSeen == 15);
        }

      // Unpark every ready or urgent parked NPC (exact same selection as tickNpcs) and re-park a subset.
      for(size_t w = 0; w < words; ++w) {
        uint64_t wake = oracle.parked[w] & (oracle.ready[w] | oracle.urgent[w]);
        while(wake != 0) {
          const size_t idx = w * 64 + size_t(std::countr_zero(wake));
          wake &= wake - 1;
          Npc& npc = *curArr[idx];
          const uint64_t ph = NpcSimTick::phase(npc, 33);
          WorldDeferredAnimContract::unparkIdleNpc(wobj, npc, prev);
          oracle.unpark(idx, ph, parkedLastTick[idx]);
          isParked[idx] = 0;
          CHECK(!npc.simTick().idleParked);
          CHECK(npc.simTick().pending == prev - parkedLastTick[idx]);
          if(dt < 33 && ((idx + step) % 5 != 0)) {
            npc.simTick().pending = 0;
            WorldDeferredAnimContract::parkIdleNpc(wobj, npc, (idx & 7u) == 0u);
            oracle.park(idx, ph, clock, npc.simTick().walkScheduled, (idx & 7u) == 0u);
            parkedLastTick[idx] = clock;
            isParked[idx] = 1;
            }
          }
        }
      verifyWheelParity();

      // On step 3, ramp up to ALL non-player NPCs (Dense phase buckets) to verify Sparse->Dense->Sparse.
      if(step == 3) {
        for(size_t idx = 1; idx < curArr.size(); ++idx) {
          if(isParked[idx])
            continue;
          Npc& npc = *curArr[idx];
          npc.simTick().pending = 0;
          const uint64_t ph = NpcSimTick::phase(npc, 33);
          WorldDeferredAnimContract::parkIdleNpc(wobj, npc, (idx & 3u) == 0u);
          oracle.park(idx, ph, clock, npc.simTick().walkScheduled, (idx & 3u) == 0u);
          parkedLastTick[idx] = clock;
          isParked[idx] = 1;
          }
        verifyWheelParity();
        CHECK(WorldDeferredAnimContract::idleAgeNonEmptyCount(wobj) <= 6);
        CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) < oracle.heapBytes() / 3);
        }
      if(step == 7) {
        // dt == 33 woke & unparked every NPC -> all buckets Empty, dense pool bounded.
        CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 0);
        CHECK(WorldDeferredAnimContract::idlePhaseNonEmptyCount(wobj) == 0);
        CHECK(WorldDeferredAnimContract::idleAgeNonEmptyCount(wobj) == 0);
        CHECK(WorldDeferredAnimContract::idleDensePoolSize(wobj) <=
              WorldDeferredAnimContract::IdleBitBucket::MaxPooledDense);
        }
      if(step == 8) {
        // Re-park 200 NPCs from Empty state so steps 9..12 test re-growth, age deadline (dt=22), and dt=0.
        for(size_t k = 0; k < 200; ++k) {
          const size_t idx = (k * 37 + 2) % curArr.size();
          if(idx == 0 || isParked[idx])
            continue;
          Npc& npc = *curArr[idx];
          npc.simTick().pending = 0;
          const uint64_t ph = NpcSimTick::phase(npc, 33);
          WorldDeferredAnimContract::parkIdleNpc(wobj, npc, (k & 3u) == 0u);
          oracle.park(idx, ph, clock, npc.simTick().walkScheduled, (k & 3u) == 0u);
          parkedLastTick[idx] = clock;
          isParked[idx] = 1;
          }
        verifyWheelParity();
        }
      }

    // 6c. clearIdleNpcCadence fast-path (!npcDispatchDirty) exact deferred/walk/native accounting.
    {
      const uint64_t prev = clock;
      clock += 8;
      WorldDeferredAnimContract::setSimTickClock(wobj, clock);
      WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, 8, 33);
      oracle.prepare(clock, 8);
      verifyWheelParity();

      const size_t visitedCutoff = curArr.size() / 2;
      size_t expectedDef = 0, expectedWalkDef = 0, expectedNativeDef = 0;
      for(size_t idx = 0; idx < visitedCutoff; ++idx) {
        const size_t w = idx / 64;
        const uint64_t bit = uint64_t(1) << (idx % 64);
        if((oracle.parked[w] & bit) != 0 && (oracle.ready[w] & bit) == 0) {
          ++expectedDef;
          if((oracle.walkParked[w] & bit) != 0)
            ++expectedWalkDef;
          if((oracle.nativeParked[w] & bit) != 0)
            ++expectedNativeDef;
          }
        }
      const uint64_t walkBefore = WorldDeferredAnimContract::societyWalkDeferred(wobj);
      size_t gotNativeDef = 0;
      const size_t gotDef = WorldDeferredAnimContract::clearIdleNpcCadence(wobj, prev, visitedCutoff, &gotNativeDef);
      CHECK(gotDef > 0);
      CHECK(gotDef == expectedDef);
      CHECK(WorldDeferredAnimContract::societyWalkDeferred(wobj) - walkBefore == expectedWalkDef);
      CHECK(gotNativeDef == expectedNativeDef);
      CHECK(WorldDeferredAnimContract::idlePeriod(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleDensePoolSize(wobj) == 0);
      for(size_t idx = 0; idx < curArr.size(); ++idx) {
        if(isParked[idx]) {
          CHECK(!curArr[idx]->simTick().idleParked);
          const uint64_t expectPending = (idx < visitedCutoff ? clock : prev) - parkedLastTick[idx];
          CHECK(curArr[idx]->simTick().pending == expectPending);
          isParked[idx] = 0;
          }
        }
    }

    // 6d. Mid-wheel period change (33 -> 50 -> 0), clearIdleNpcCadence fallback (npcDispatchDirty == true),
    //     and stale-bitset regression (takeNpc -> refreshSocietyDispatch -> prepareIdleNpcCadence with shifted tail).
    {
      // 6d-0: Mid-wheel period change (33 -> 50 -> 0) automatically clears parked NPCs and releases buckets.
      clock += 8;
      WorldDeferredAnimContract::setSimTickClock(wobj, clock);
      WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, 8, 33);
      CHECK(WorldDeferredAnimContract::idlePeriod(wobj) == 33);
      for(size_t idx = 1; idx <= 12; ++idx) {
        curArr[idx]->simTick().pending = 0;
        WorldDeferredAnimContract::parkIdleNpc(wobj, *curArr[idx], false);
        }
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 12);
      clock += 8;
      WorldDeferredAnimContract::setSimTickClock(wobj, clock);
      WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, 8, 50);
      CHECK(WorldDeferredAnimContract::idlePeriod(wobj) == 50);
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) == 0);
      for(size_t idx = 1; idx <= 12; ++idx)
        CHECK(!curArr[idx]->simTick().idleParked);

      // Park head AND tail NPCs, then takeNpc(victim) mid-wheel and call clearIdleNpcCadence directly.
      std::vector<Npc*> parkedGroup;
      for(size_t idx = 1; idx <= 20; ++idx) {
        Npc& npc = *curArr[idx];
        npc.simTick().pending = 0;
        WorldDeferredAnimContract::parkIdleNpc(wobj, npc, false);
        parkedGroup.push_back(&npc);
        }
      for(size_t idx = curArr.size() - 4; idx < curArr.size(); ++idx) {
        Npc& npc = *curArr[idx];
        npc.simTick().pending = 0;
        WorldDeferredAnimContract::parkIdleNpc(wobj, npc, false);
        parkedGroup.push_back(&npc);
        }
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 24);
      Npc* victim = parkedGroup[5];
      auto taken = wobj.takeNpc(victim);
      CHECK(taken != nullptr);
      CHECK(!taken->simTick().idleParked);
      CHECK(WorldDeferredAnimContract::npcDispatchDirty(wobj));
      const size_t gotDef = WorldDeferredAnimContract::clearIdleNpcCadence(wobj, clock, 100, nullptr);
      CHECK(gotDef == 0); // All 24 were freshly parked this tick (idleReady bit set).
      CHECK(WorldDeferredAnimContract::idlePeriod(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleDensePoolSize(wobj) == 0);
      for(size_t k = 0; k < parkedGroup.size(); ++k)
        if(k != 5)
          CHECK(!parkedGroup[k]->simTick().idleParked);
      taken.reset();
      WorldDeferredAnimContract::refreshSocietyDispatch(wobj);

      // 6d-1: Stale-bitset regression: takeNpc(head) + refreshSocietyDispatch() clears npcDispatchDirty
      //       while idleCadenceInvalid remains true and tail NPCs have shifted indices!
      clock += 8;
      WorldDeferredAnimContract::setSimTickClock(wobj, clock);
      WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, 8, 33);
      const auto& afterTakeArr = WorldDeferredAnimContract::npcArr(wobj);
      Npc* headVictim = afterTakeArr[2].get();
      std::vector<Npc*> shiftedTail;
      for(size_t idx = afterTakeArr.size() - 5; idx < afterTakeArr.size(); ++idx) {
        Npc& npc = *afterTakeArr[idx];
        npc.simTick().pending = 0;
        WorldDeferredAnimContract::parkIdleNpc(wobj, npc, false);
        shiftedTail.push_back(&npc);
        }
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 5);
      auto takenHead = wobj.takeNpc(headVictim);
      CHECK(takenHead != nullptr);
      WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
      CHECK(!WorldDeferredAnimContract::npcDispatchDirty(wobj));
      // Now prepareIdleNpcCadence must still clear all 5 shifted tail NPCs via npcArr fallback!
      clock += 8;
      WorldDeferredAnimContract::setSimTickClock(wobj, clock);
      WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, 8, 0);
      CHECK(WorldDeferredAnimContract::idlePeriod(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleParkedCount(wobj) == 0);
      CHECK(WorldDeferredAnimContract::idleBucketHeapBytes(wobj) == 0);
      for(Npc* tailNpc : shiftedTail)
        CHECK(!tailNpc->simTick().idleParked);
      takenHead.reset();
      WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
    }

    // 6e. Real WorldObjects N=10,000 paired A/B/B/A prepareIdleNpcCadence microbenchmarks (P=0, P=500, P=10000).
    {
      const auto& benchArr = WorldDeferredAnimContract::npcArr(wobj);
      const size_t benchWords = WorldDeferredAnimContract::nativeNpcMask(wobj).size();
      const uint64_t benchPeriod = 33;
      const uint64_t benchDt = 8;

      auto runWorldBench = [&](const char* label, size_t parkTarget) {
        WorldDeferredAnimContract::invalidateNpcOrder(wobj);
        WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
        uint64_t t = 50000;
        WorldDeferredAnimContract::setSimTickClock(wobj, t);
        WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, benchDt, benchPeriod);
        DenseWheelOracle base;
        base.rebuild(benchWords, benchPeriod);

        const size_t stride = parkTarget == 0 ? 1 : std::max<size_t>(1, (benchArr.size() - 1) / parkTarget);
        size_t parked = 0;
        for(size_t idx = 1; idx < benchArr.size() && parked < parkTarget; idx += stride) {
          Npc& npc = *benchArr[idx];
          npc.simTick().pending = (parked % 4) * benchDt;
          const uint64_t ph = NpcSimTick::phase(npc, benchPeriod);
          const uint64_t lastT = t - npc.simTick().pending;
          WorldDeferredAnimContract::parkIdleNpc(wobj, npc, false);
          base.park(idx, ph, lastT, false, false);
          ++parked;
          }
        const size_t beforeBytes = base.heapBytes();
        const size_t afterBytes  = WorldDeferredAnimContract::idleBucketHeapBytes(wobj);

        std::vector<double> beforeUs, afterUs;
        beforeUs.reserve(kBenchRounds);
        afterUs.reserve(kBenchRounds);
        constexpr size_t kStepsPerRound = 16;
        for(size_t r = 0; r < kBenchRounds; ++r) {
          const uint64_t baseClock = t + benchDt;
          auto runBefore = [&]() {
            const auto t0 = Clock::now();
            uint64_t acc = 0;
            for(size_t s = 0; s < kStepsPerRound; ++s) {
              base.prepare(baseClock + s * benchDt, benchDt);
              acc += base.ready[0];
              }
            const auto t1 = Clock::now();
            volatile uint64_t sink = acc;
            (void)sink;
            beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kStepsPerRound));
            };
          auto runAfter = [&]() {
            const auto t0 = Clock::now();
            uint64_t acc = 0;
            for(size_t s = 0; s < kStepsPerRound; ++s) {
              WorldDeferredAnimContract::setSimTickClock(wobj, baseClock + s * benchDt);
              WorldDeferredAnimContract::prepareIdleNpcCadence(wobj, benchDt, benchPeriod);
              acc += WorldDeferredAnimContract::idleReady(wobj)[0];
              }
            const auto t1 = Clock::now();
            volatile uint64_t sink = acc;
            (void)sink;
            afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kStepsPerRound));
            };
          if((r & 1u) == 0u) {
            runBefore();
            runAfter();
            } else {
            runAfter();
            runBefore();
            }
          CHECK(WorldDeferredAnimContract::idleReady(wobj) == base.ready);
          }

        const TimingStats bSt = summarizeTimings(beforeUs);
        const TimingStats aSt = summarizeTimings(afterUs);
        std::printf("BENCH idle_cadence_prepare [%s] N=%zu P=%zu words=%zu rounds=%zu "
                    "before_bytes=%zu after_bytes=%zu "
                    "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                    label, benchArr.size(), parked, benchWords, kBenchRounds,
                    beforeBytes, afterBytes, bSt.medianUs, bSt.p95Us, aSt.medianUs, aSt.p95Us);
        WorldDeferredAnimContract::clearIdleNpcCadence(wobj, t, 0, nullptr);
        };

      runWorldBench("world10k_P0", 0);
      runWorldBench("world10k_P500", 500);
      runWorldBench("world10k_P10000", benchArr.size() - 1);
    }

    WorldDeferredAnimContract::setSimTickClock(wobj, savedClock);
    WorldDeferredAnimContract::invalidateNpcOrder(wobj);
    WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
  }
  }

void testIdleBitBucketUnitAnd1MScale() {
  using Bucket = WorldDeferredAnimContract::IdleBitBucket;
  using Clock  = std::chrono::steady_clock;

  // 1. Small-world direct-to-Dense (W <= 16, i.e. N <= 1024): Empty -> Dense -> Empty (pool recycled).
  {
    constexpr size_t kSmallW = 16;
    std::vector<std::vector<uint64_t>> pool;
    Bucket b;
    CHECK(b.empty() && b.heapBytes() == 0);
    b.set(3, uint64_t(1) << 17, kSmallW, pool);
    CHECK(b.mode == Bucket::Mode::Dense && b.activeWords == 1);
    b.clear(3, uint64_t(1) << 17, kSmallW, pool);
    CHECK(b.empty() && b.heapBytes() == 0 && pool.size() == 1);
    for(const uint64_t v : pool[0])
      CHECK(v == 0);
  }

  // 2. Large-world (W = 15,625 -> 1,000,000 NPCs) full lifecycle:
  //    Empty -> Sparse -> rehash -> Dense -> demoteToSparse -> shrink -> Empty, bit-exact vs dense oracle.
  {
    constexpr size_t kLargeW = 15625;
    std::vector<std::vector<uint64_t>> pool;
    std::vector<uint64_t> ref(kLargeW, 0);
    Bucket b;
    auto checkParity = [&]() {
      std::vector<uint64_t> ready(kLargeW, 0);
      std::vector<uint32_t> dirty;
      bool allDirty = false;
      b.applyTo(ready, dirty, allDirty);
      CHECK(ready == ref);
      if(!allDirty) {
        for(const uint32_t w : dirty)
          ready[w] = 0;
        for(const uint64_t v : ready)
          CHECK(v == 0);
        }
      for(const auto& slab : pool)
        for(const uint64_t v : slab)
          CHECK(v == 0);
      };

    // Idempotency & missing-word clear safety in Mode::Sparse before stress churn.
    b.set(42, uint64_t(1) << 3, kLargeW, pool);
    b.set(42, uint64_t(1) << 3, kLargeW, pool); // duplicate bit must not double-count activeWords
    b.set(42, uint64_t(1) << 9, kLargeW, pool);
    CHECK(b.mode == Bucket::Mode::Sparse && b.activeWords == 1);
    b.clear(999, uint64_t(1) << 1, kLargeW, pool); // missing word
    b.clear(42, uint64_t(1) << 5, kLargeW, pool);  // missing bit in existing word
    CHECK(b.activeWords == 1);
    b.clear(42, uint64_t(1) << 3, kLargeW, pool);  // partial bit clear leaves word active
    CHECK(b.activeWords == 1);
    b.clear(42, uint64_t(1) << 9, kLargeW, pool);  // last bit returns to Empty
    CHECK(b.empty() && b.heapBytes() == 0);

    // Heavy randomized Sparse collision churn (insert + backward-shift delete + re-insert).
    uint32_t rng = 0x12345678u;
    auto nextRng = [&]() -> uint32_t {
      rng ^= rng << 13;
      rng ^= rng >> 17;
      rng ^= rng << 5;
      return rng;
      };
    for(size_t step = 0; step < 4000; ++step) {
      const size_t w = size_t(nextRng() % 128u) * 97u; // Spread across kLargeW with frequent collisions in small cap.
      const uint64_t bit = uint64_t(1) << (nextRng() & 63u);
      if((nextRng() & 1u) != 0u) {
        b.set(w, bit, kLargeW, pool);
        ref[w] |= bit;
        } else {
        b.clear(w, bit, kLargeW, pool);
        ref[w] &= ~bit;
        }
      if((step & 63u) == 63u)
        checkParity();
      }
    checkParity();
    CHECK(b.mode == Bucket::Mode::Sparse);

    // Push past maxSparseLoad(4096) = 2560 active words -> promotes to Dense.
    for(size_t w = 0; w < 3000; ++w) {
      const uint64_t bit = uint64_t(1) << (w & 63u);
      b.set(w * 5, bit, kLargeW, pool);
      ref[w * 5] |= bit;
      }
    CHECK(b.mode == Bucket::Mode::Dense);
    checkParity();

    // Hysteresis check: dropping to ~1000 words (between demote=640 and promote=2560) stays Dense (no thrash).
    for(size_t w = 0; w < kLargeW; ++w) {
      if(ref[w] != 0 && (w % 3) != 0) {
        b.clear(w, ref[w], kLargeW, pool);
        ref[w] = 0;
        }
      }
    CHECK(b.mode == Bucket::Mode::Dense);
    checkParity();

    // Clear down below demoteThreshold(15625) = 640 -> demotes to Sparse & returns zeroed slab to pool!
    for(size_t w = 0; w < kLargeW; ++w) {
      if(ref[w] != 0 && (w % 13) != 0) {
        b.clear(w, ref[w], kLargeW, pool);
        ref[w] = 0;
        }
      }
    CHECK(b.mode == Bucket::Mode::Sparse);
    CHECK(pool.size() == 1);
    checkParity();

    // Clear all remaining bits -> shrinks & returns to Empty with 0 B heap.
    for(size_t w = 0; w < kLargeW; ++w) {
      if(ref[w] != 0) {
        b.clear(w, ref[w], kLargeW, pool);
        ref[w] = 0;
        }
      }
    CHECK(b.empty() && b.heapBytes() == 0);
    checkParity();
  }

  // 3. Synthetic 1,000,000-NPC timing wheel (W = 15,625, period = 33 ms, dt = 8 ms):
  //    verify footprint & paired A/B/B/A prepareIdleNpcCadence across P=0, P=10k, and P=1M.
  {
    constexpr size_t   kWords1M = 15625; // 1,000,000 NPCs / 64
    constexpr uint64_t kPeriod  = 33;
    constexpr uint64_t kDt      = 8;
    constexpr size_t   kRounds  = 24;
    constexpr size_t   kDenseBaselineBytes = (NpcSimTick::MaxPeriodMs + WorldDeferredAnimContract::IdleAgeSlots) *
                                             kWords1M * sizeof(uint64_t);

    auto run1MRegime = [&](const char* label, size_t parkCount, size_t maxExpectedBytes) {
      std::array<Bucket, NpcSimTick::MaxPeriodMs>                  sparsePhase;
      std::array<Bucket, WorldDeferredAnimContract::IdleAgeSlots>  sparseAge;
      std::vector<std::vector<uint64_t>>                           pool;
      std::vector<uint64_t>                                        sparseReady(kWords1M, 0);
      std::vector<uint32_t>                                        dirtyWords;
      bool                                                         allDirty = false;

      std::array<std::vector<uint64_t>, NpcSimTick::MaxPeriodMs>                 densePhase;
      std::array<std::vector<uint64_t>, WorldDeferredAnimContract::IdleAgeSlots> denseAge;
      std::vector<uint64_t>                                                      denseReady(kWords1M, 0);
      for(auto& v : densePhase) v.assign(kWords1M, 0);
      for(auto& v : denseAge)   v.assign(kWords1M, 0);

      const uint64_t clock0 = 10000;
      const size_t stride = parkCount == 0 ? 1 : std::max<size_t>(1, (kWords1M * 64) / parkCount);
      size_t inserted = 0;
      for(size_t idx = 0; idx < kWords1M * 64 && inserted < parkCount; idx += stride) {
        const size_t w = idx / 64;
        const uint64_t bit = uint64_t(1) << (idx % 64);
        const uint64_t ph = NpcSimTick::phase(uint32_t(idx + 1), kPeriod);
        // Steady 120 FPS (dt=8 ms, period=33 ms): lastIdleTick is one of the 4 most recent frames.
        const uint64_t lastTick = clock0 - (inserted % 4) * kDt;
        const uint64_t ageSlot = (lastTick + 3 * kPeriod / 2 + 1) % WorldDeferredAnimContract::IdleAgeSlots;
        sparsePhase[ph].set(w, bit, kWords1M, pool);
        sparseAge[ageSlot].set(w, bit, kWords1M, pool);
        densePhase[ph][w] |= bit;
        denseAge[ageSlot][w] |= bit;
        ++inserted;
        }

      size_t afterBytes = 0;
      for(const auto& b : sparsePhase) afterBytes += b.heapBytes();
      for(const auto& b : sparseAge)   afterBytes += b.heapBytes();
      for(const auto& s : pool)        afterBytes += s.capacity() * sizeof(uint64_t);
      CHECK(afterBytes <= maxExpectedBytes);

      std::vector<double> beforeUs, afterUs;
      beforeUs.reserve(kRounds);
      afterUs.reserve(kRounds);
      for(size_t r = 0; r < kRounds; ++r) {
        const uint64_t clk = clock0 + (r + 1) * kDt;
        const uint64_t prev = clk - kDt;
        auto runBefore = [&]() {
          const auto t0 = Clock::now();
          std::fill(denseReady.begin(), denseReady.end(), 0);
          for(uint64_t t = prev + 1; t <= clk; ++t) {
            const auto& m = densePhase[t % kPeriod];
            for(size_t i = 0; i < kWords1M; ++i)
              denseReady[i] |= m[i];
            }
          for(uint64_t t = prev + 1; t <= clk + kDt; ++t) {
            const auto& m = denseAge[t % WorldDeferredAnimContract::IdleAgeSlots];
            for(size_t i = 0; i < kWords1M; ++i)
              denseReady[i] |= m[i];
            }
          const auto t1 = Clock::now();
          volatile uint64_t sink = denseReady[0];
          (void)sink;
          beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
          };
        auto runAfter = [&]() {
          const auto t0 = Clock::now();
          if(allDirty) {
            std::fill(sparseReady.begin(), sparseReady.end(), 0);
            dirtyWords.clear();
            allDirty = false;
            } else if(!dirtyWords.empty()) {
            for(const uint32_t w : dirtyWords)
              sparseReady[w] = 0;
            dirtyWords.clear();
            }
          if(inserted != 0) {
            for(uint64_t t = prev + 1; t <= clk; ++t)
              sparsePhase[t % kPeriod].applyTo(sparseReady, dirtyWords, allDirty);
            for(uint64_t t = prev + 1; t <= clk + kDt; ++t)
              sparseAge[t % WorldDeferredAnimContract::IdleAgeSlots].applyTo(sparseReady, dirtyWords, allDirty);
            }
          const auto t1 = Clock::now();
          volatile uint64_t sink = sparseReady[0];
          (void)sink;
          afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
          };
        if((r & 1u) == 0u) {
          runBefore();
          runAfter();
          } else {
          runAfter();
          runBefore();
          }
        CHECK(sparseReady == denseReady);
        }

      const TimingStats bSt = summarizeTimings(beforeUs);
      const TimingStats aSt = summarizeTimings(afterUs);
      std::printf("BENCH idle_cadence_wheel_1M [%s] words=%zu P=%zu rounds=%zu "
                  "before_bytes=%zu after_bytes=%zu "
                  "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                  label, kWords1M, inserted, kRounds,
                  kDenseBaselineBytes, afterBytes, bSt.medianUs, bSt.p95Us, aSt.medianUs, aSt.p95Us);
      };

    run1MRegime("1M_P0", 0, 0);
    run1MRegime("1M_P10k", 10000, 1500000);
    run1MRegime("1M_P1M", 1000000, 6500000);
  }
  }

void testNpcColdStateLazyAndInterning(Gothic& gothic) {
  std::printf("INFO sizeof(Npc)=%zu sizeof(NpcPerceptionTables::Table)=%zu sizeof(NpcTalentTables::Table)=%zu "
              "sizeof(Attention)=%zu sizeof(AiQueue)=%zu sizeof(RagdollRuntimeState)=%zu sizeof(MeleeCombatState)=%zu\n",
              sizeof(Npc), sizeof(NpcPerceptionTables::Table), sizeof(NpcTalentTables::Table),
              sizeof(Attention), sizeof(AiQueue),
              WorldDeferredAnimContract::sizeofRagdollRuntimeState(),
              WorldDeferredAnimContract::sizeofMeleeCombatState());

  // 1. Unit-test NpcPerceptionTables & NpcTalentTables deduplication, isolation, and OOB safety.
  {
    NpcPerceptionTables pt;
    CHECK(pt.tableCount() == 1);
    CHECK(!pt.get(0)[PERC_ASSESSPLAYER].isValid());
    const uint32_t zeroId = pt.intern(NpcPerceptionTables::Table{});
    CHECK(zeroId == 0);
    CHECK(pt.tableCount() == 1);

    const uint32_t idA = pt.set(0, PERC_ASSESSPLAYER, ScriptFn(111));
    const uint32_t idB = pt.set(idA, PERC_ASSESSDAMAGE, ScriptFn(222));
    CHECK(idA != 0 && idB != 0 && idB != idA);
    CHECK(pt.tableCount() == 3);
    // Re-applying identical slots returns the exact same interned ID without growing the table.
    CHECK(pt.set(0, PERC_ASSESSPLAYER, ScriptFn(111)) == idA);
    CHECK(pt.set(idA, PERC_ASSESSDAMAGE, ScriptFn(222)) == idB);
    CHECK(pt.tableCount() == 3);
    // Out-of-bounds PercType is a safe no-op.
    CHECK(pt.set(idB, PERC_Count, ScriptFn(999)) == idB);
    CHECK(pt.tableCount() == 3);
    // Disabling all slots returns to canonical ID 0.
    const uint32_t idBack = pt.set(pt.set(idB, PERC_ASSESSDAMAGE, ScriptFn()), PERC_ASSESSPLAYER, ScriptFn());
    CHECK(idBack == 0);

    NpcTalentTables tt;
    CHECK(tt.tableCount() == 1);
    CHECK(tt.intern(NpcTalentTables::Table{}) == 0);
    const uint32_t t1 = tt.setSkill(0, TALENT_1H, 1);
    const uint32_t t2 = tt.setValue(t1, TALENT_1H, 35);
    CHECK(t1 != 0 && t2 != 0 && t2 != t1);
    CHECK(tt.tableCount() == 3);
    CHECK(tt.setValue(tt.setSkill(0, TALENT_1H, 1), TALENT_1H, 35) == t2);
    CHECK(tt.setSkill(t2, TALENT_MAX_G2, 5) == t2);
    CHECK(tt.setValue(t2, TALENT_MAX_G2, 50) == t2);
    CHECK(tt.tableCount() == 3);
    const uint32_t tZero = tt.setValue(tt.setSkill(t2, TALENT_1H, 0), TALENT_1H, 0);
    CHECK(tZero == 0);
  }

  // 2. Live World 200-NPC interning, 0-alloc dormant lazy-box invariants, lifecycle, and save/load round-trip.
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  World* world = session->world();
  Npc*   hero  = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  constexpr size_t kCount = 200;
  std::vector<Npc*>             npcs;
  std::vector<modkit::EntityId> ids;
  npcs.reserve(kCount);
  ids.reserve(kCount);
  const Tempest::Vec3 farPos = hero->position() + Tempest::Vec3{20000.f, 0.f, 20000.f};

  for(size_t i = 0; i < kCount; ++i) {
    const float col = float(i % 20) * 120.f;
    const float row = float(i / 20) * 120.f;
    Npc* n = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{col, 0.f, row});
    CHECK(n != nullptr);
    if(n == nullptr)
      return;
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    n->setSimTierOverride(NpcSimTier::Simplified);
    n->setPerceptionEnable(PERC_ASSESSPLAYER, 101);
    n->setPerceptionEnable(PERC_ASSESSDAMAGE, 202);
    n->setTalentSkill(TALENT_1H, 1);
    n->setTalentValue(TALENT_1H, 35);
    npcs.push_back(n);
    ids.push_back(n->entityId());
    }

  const uint32_t sharedPercId   = npcs[3]->perceptionTableIdForContract();
  const uint32_t sharedTalentId = npcs[3]->talentTableIdForContract();
  CHECK(sharedPercId != 0);
  CHECK(sharedTalentId != 0);
  for(size_t i = 0; i < kCount; ++i) {
    CHECK(npcs[i]->perceptionTableIdForContract() == sharedPercId);
    CHECK(npcs[i]->talentTableIdForContract() == sharedTalentId);
    }
  const size_t percTablesAfter200   = world->npcPerceptionTables().tableCount();
  const size_t talentTablesAfter200 = world->npcTalentTables().tableCount();
  CHECK(percTablesAfter200 <= 5);
  CHECK(talentTablesAfter200 <= 5);

  // Isolate mutations on NPC #1 and clear-to-zero on NPC #2.
  npcs[1]->setPerceptionEnable(PERC_ASSESSTALK, 303);
  npcs[1]->setTalentSkill(TALENT_2H, 2);
  CHECK(npcs[1]->perceptionTableIdForContract() != sharedPercId);
  CHECK(npcs[1]->talentTableIdForContract() != sharedTalentId);
  CHECK(!npcs[3]->hasPerc(PERC_ASSESSTALK));
  CHECK(npcs[3]->talentSkill(TALENT_2H) == 0);

  npcs[2]->setPerceptionDisable(PERC_ASSESSPLAYER);
  npcs[2]->setPerceptionDisable(PERC_ASSESSDAMAGE);
  npcs[2]->setTalentSkill(TALENT_1H, 0);
  npcs[2]->setTalentValue(TALENT_1H, 0);
  CHECK(npcs[2]->perceptionTableIdForContract() == 0);
  CHECK(npcs[2]->talentTableIdForContract() == 0);

  // Default read-only queries & no-op setters on dormant NPCs #5..#199 must NEVER allocate lazy boxes.
  world->tick(16);
  world->tick(16);
  for(size_t i = 5; i < kCount; ++i) {
    Npc& n = *npcs[i];
    CHECK(n.bodyTrace().id == 0);
    CHECK(n.bloodHitAt() == -1);
    (void)n.bloodWound();
    CHECK(!n.isPhysicsInvestigating());
    CHECK(n.physicsInvestigationResult().empty());
    n.stopPhysicsInvestigation(false);
    CHECK(n.attentionTarget() == nullptr);
    WorldDeferredAnimContract::tickAttention(n);
    CHECK(n.isParkourSkillEnabled(0));
    CHECK(!n.isParkourSkillEnabled(1));
    n.setParkourSkillEnabled(1, false); // matches default -> 0-alloc
    n.setBodyTrace(Npc::BodyTrace{});   // empty trace -> 0-alloc
    CHECK(!n.hasCharacterVisualAllocated());
    WorldDeferredAnimContract::resetCharacterVisualHeight(n);
    n.clearAiQueue();
    WorldDeferredAnimContract::updateQuiver(n);

    // Melee & ragdoll cold-state default parity + 0-alloc invariant under ScopedAllocCounter.
    {
      ScopedAllocCounter allocs;
      CHECK(n.stamina() == n.staminaMax());
      CHECK(std::abs(n.staminaFraction() - 1.f) < 1e-5f);
      CHECK(!n.isStaminaExhausted());
      CHECK(!n.isMeleeStunned());
      CHECK(n.meleeStunSecondBeat());
      CHECK(!n.isMeleeCharging());
      CHECK(!n.isMeleeChargeReleasing());
      CHECK(n.meleeChargeMultiplier() == 1.f);
      CHECK(!n.isMeleeDodging());
      CHECK(!n.isMeleeDodgeRoll());
      CHECK(!n.isMeleeDodgeInvulnerable());
      CHECK(!n.isMeleeKnockedDown());
      CHECK(!n.isLiveRagdollFall());
      CHECK(!n.isMeleeFighter());
      CHECK(!n.hasBodyImpactSpellFlight());
      CHECK(n.bodyImpactCulprit() == nullptr);
      CHECK(!n.ragdollQuestReturnState().hasAnchor);
      CHECK(!n.ragdollQuestReturnState().armed);
      CHECK(n.ragdollQuestReturnCount() == 0);
      CHECK(n.ragdollQuestReturnFrom() == Tempest::Vec3{});
      CHECK(n.arrowPhysicsProbe().hits == 0);
      CHECK(n.meleeReactionProbe().hits == 0);
      CHECK(WorldDeferredAnimContract::fightAlgoIsDefault(n));
      const auto qSnap = WorldDeferredAnimContract::fightAlgoQueueSnapshot(n);
      CHECK(qSnap[0] == FightAlgo::MV_NULL);
      CHECK(WorldDeferredAnimContract::allowStaminaAction(n, "attack", 10.f, true));
      WorldDeferredAnimContract::tickMeleeStamina(n);
      CHECK(!WorldDeferredAnimContract::tickMeleePosture(n, 16));
      WorldDeferredAnimContract::tickMeleeCharge(n);
      WorldDeferredAnimContract::tickMeleeParry(n);
      WorldDeferredAnimContract::tickBodyImpact(n);
      WorldDeferredAnimContract::endMeleeStun(n, "noop");
      WorldDeferredAnimContract::endMeleeAiSpecial(n);
      WorldDeferredAnimContract::cancelMeleeCharge(n, "noop");
      WorldDeferredAnimContract::clearFightAlgoTarget(n);
      if(kCanCountAllocs)
        CHECK(allocs.count() == 0 && allocs.bytes() == 0);
    }

    CHECK(!n.hasPhysicsNoiseAllocated());
    CHECK(!n.hasBodyBloodAllocated());
    CHECK(!n.hasItemUseFoodAllocated());
    CHECK(!n.hasCharacterVisualAllocated());
    CHECK(!n.hasAttentionAllocated());
    CHECK(!n.hasAiQueueOverlayAllocated());
    CHECK(!n.hasParkourInputAllocated());
    CHECK(!n.hasRangedAllocated());
    CHECK(!n.hasServerDeedAllocated());
    CHECK(!n.hasRagdollStateAllocated());
    CHECK(!n.hasMeleeCombatAllocated());
    }

  // Steady dormant tick under ScopedAllocCounter must perform 0 heap allocations.
  {
    Npc& dormant = *npcs[5];
    dormant.tick(16); // Warm up any first-tick logical state regardless of NpcSimTick::phase.
    CHECK(!dormant.hasMeleeCombatAllocated());
    CHECK(!dormant.hasRagdollStateAllocated());
    ScopedAllocCounter allocs;
    dormant.tick(16);
    if(kCanCountAllocs)
      CHECK(allocs.count() == 0 && allocs.bytes() == 0);
    CHECK(!dormant.hasMeleeCombatAllocated());
    CHECK(!dormant.hasRagdollStateAllocated());
  }

  // First-use lazy activation and cleanup lifecycle on live NPC #0 and dead NPC #4.
  {
    Npc& a = *npcs[0];
    a.setBloodHit(12345, Tempest::Vec3{1.f, 2.f, 3.f});
    CHECK(a.hasBodyBloodAllocated());
    CHECK(a.bloodHitAt() == 12345);

    a.setParkourSkillEnabled(2, true);
    CHECK(a.hasParkourInputAllocated());
    CHECK(a.isParkourSkillEnabled(0));
    CHECK(a.isParkourSkillEnabled(2));

    WorldDeferredAnimContract::pushOverlaySvm(a, "SVM_CONTRACT_TEST");
    CHECK(a.hasAiQueueOverlayAllocated());
    CHECK(WorldDeferredAnimContract::hasAiQueueOverlay(a));

    WorldDeferredAnimContract::setPhysicsInvestigation(a, world->tickCount() + 5000);
    CHECK(a.hasPhysicsNoiseAllocated());
    CHECK(a.isPhysicsInvestigating());
    a.stopPhysicsInvestigation(false, "contract_done");
    CHECK(!a.isPhysicsInvestigating());
    CHECK(a.physicsInvestigationResult() == "contract_done");

    WorldDeferredAnimContract::setCharacterVisualOffset(a, 7.5f);
    CHECK(a.hasCharacterVisualAllocated());
    WorldDeferredAnimContract::resetCharacterVisualHeight(a);
    CHECK(!a.hasCharacterVisualAllocated());

    // FoodPool allocation & automatic deallocation when drained.
    WorldDeferredAnimContract::setItemUseFood(a, 0, 0, false, 20, 10);
    CHECK(a.hasItemUseFoodAllocated());
    CHECK(WorldDeferredAnimContract::hasActiveFoodPool(a));
    WorldDeferredAnimContract::expireFoodPool(a);
    WorldDeferredAnimContract::tickFoodPool(a);
    CHECK(!a.hasItemUseFoodAllocated());

    // Melee combat lazy activation: stamina lazy-init from max before drain, posture, stun, FightAlgo.
    // Run before setting pending itemUse because startMeleeStun() intentionally interrupts active item use.
    CHECK(!a.hasMeleeCombatAllocated());
    if(a.hasStamina()) {
      const float maxStam = a.staminaMax();
      CHECK(maxStam > 20.f);
      WorldDeferredAnimContract::spendStamina(a, "attack", 12.f);
      CHECK(a.hasMeleeCombatAllocated());
      CHECK(std::abs(a.stamina() - (maxStam - 12.f)) < 1e-3f);
      WorldDeferredAnimContract::tickMeleeStamina(a);
      CHECK(a.stamina() >= maxStam - 12.f - 1e-3f);
      }
    WorldDeferredAnimContract::postureHit(a, 5.f, world->tickCount());
    CHECK(a.hasMeleeCombatAllocated());
    CHECK(WorldDeferredAnimContract::postureValue(a) > 0.f);
    if(a.isHuman() && Settings::physicsFlags().meleeStagger) {
      a.startMeleeStun(*npcs[3], "posture");
      CHECK(a.isMeleeStunned());
      CHECK(!a.meleeStunSecondBeat());
      WorldDeferredAnimContract::endMeleeStun(a, "contract_done");
      CHECK(!a.isMeleeStunned());
      }
    WorldDeferredAnimContract::fightAlgoOnTakeHit(a);
    CHECK(!WorldDeferredAnimContract::fightAlgoIsDefault(a));

    // Re-populate both itemUse and foodPool for save/load round-trip check.
    WorldDeferredAnimContract::setItemUseFood(a, 9876, 4321, true, 30, 15);
    CHECK(a.hasItemUseFoodAllocated());
    CHECK(WorldDeferredAnimContract::hasPendingItemUse(a));
    CHECK(WorldDeferredAnimContract::hasActiveFoodPool(a));

    // Ragdoll runtime lazy activation: body impact + quest return for save/load round-trip.
    CHECK(!a.hasRagdollStateAllocated());
    a.recordBodyImpact(2.5f, npcs[3], "ragdoll");
    CHECK(a.hasRagdollStateAllocated());
    WorldDeferredAnimContract::setRagdollQuestReturn(a, Tempest::Vec3{100.f, 200.f, 300.f}, 45.f, true, 1);
    CHECK(a.ragdollQuestReturnState().hasAnchor);
    CHECK(a.ragdollQuestReturnState().armed);
    CHECK(a.ragdollQuestReturnState().hazards == 1);

    // Dead NPC #4: body-trace entry is only serialized when isDead() is true.
    Npc& dead = *npcs[4];
    const ScriptFn fdead = world->rules().findFunction("ZS_DEAD");
    CHECK(fdead.isValid());
    if(fdead.isValid()) {
      dead.startState(fdead, "", gtime::endOfTime(), true);
      CHECK(dead.isDead());
      Npc::BodyTrace tr;
      tr.id        = 77;
      tr.diedAt    = 500;
      tr.clockFrom = 500;
      tr.culprit   = "PLAYER";
      dead.setBodyTrace(tr);
      CHECK(dead.hasBodyBloodAllocated());
      CHECK(dead.bodyTrace().id == 77);
      CHECK(dead.bodyTrace().culprit == "PLAYER");
      }
  }

  // 3. Save/load round-trip: preserve active state AND keep dormant NPCs 0-alloc & interned.
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "NpcColdState Contract Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());
  session.reset();

  {
    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    World*             rw       = reloaded->world();
    CHECK(rw != nullptr);
    if(rw == nullptr)
      return;

    Npc* r0 = rw->findNpcByEntityId(ids[0]);
    Npc* r1 = rw->findNpcByEntityId(ids[1]);
    Npc* r2 = rw->findNpcByEntityId(ids[2]);
    Npc* r4 = rw->findNpcByEntityId(ids[4]);
    Npc* r5 = rw->findNpcByEntityId(ids[5]);
    CHECK(r0 != nullptr && r1 != nullptr && r2 != nullptr && r4 != nullptr && r5 != nullptr);
    if(r0 == nullptr || r1 == nullptr || r2 == nullptr || r4 == nullptr || r5 == nullptr)
      return;

    // Live active NPC #0 preserved across save/load (transient bloodHit is not serialized).
    CHECK(!r0->hasBodyBloodAllocated());
    CHECK(r0->hasItemUseFoodAllocated());
    CHECK(WorldDeferredAnimContract::hasPendingItemUse(*r0));
    CHECK(WorldDeferredAnimContract::hasActiveFoodPool(*r0));
    CHECK(r0->hasAiQueueOverlayAllocated());
    CHECK(WorldDeferredAnimContract::hasAiQueueOverlay(*r0));
    CHECK(r0->hasMeleeCombatAllocated());
    CHECK(!WorldDeferredAnimContract::fightAlgoIsDefault(*r0));
    CHECK(r0->hasRagdollStateAllocated());
    CHECK(r0->ragdollQuestReturnState().hasAnchor);
    CHECK(r0->ragdollQuestReturnState().armed);
    CHECK(r0->ragdollQuestReturnState().hazards == 1);
    const Tempest::Vec3 expectedAnchor{100.f, 200.f, 300.f};
    CHECK(r0->ragdollQuestReturnState().anchor == expectedAnchor);
    CHECK(std::abs(r0->ragdollQuestReturnState().angle - 45.f) < 1e-4f);

    // Dead NPC #4 preserves serialized bodyTrace across save/load.
    CHECK(r4->isDead());
    CHECK(r4->hasBodyBloodAllocated());
    CHECK(r4->bodyTrace().id == 77);
    CHECK(r4->bodyTrace().diedAt == 500);
    CHECK(r4->bodyTrace().clockFrom == 500);
    CHECK(r4->bodyTrace().culprit == "PLAYER");

    // Isolated NPC #1 & cleared NPC #2 preserved across save/load.
    CHECK(r1->hasPerc(PERC_ASSESSTALK));
    CHECK(WorldDeferredAnimContract::perceptionFn(*r1, PERC_ASSESSTALK).ptr == 303);
    CHECK(r1->talentSkill(TALENT_2H) == 2);
    CHECK(r2->perceptionTableIdForContract() == 0);
    CHECK(r2->talentTableIdForContract() == 0);
    CHECK(!r2->hasPerc(PERC_ASSESSPLAYER));
    CHECK(r2->talentSkill(TALENT_1H) == 0);

    // Dormant NPCs #5..#199 remain interned to a single table ID each AND have 0 lazy boxes allocated.
    const uint32_t reloadedPercId   = r5->perceptionTableIdForContract();
    const uint32_t reloadedTalentId = r5->talentTableIdForContract();
    CHECK(reloadedPercId != 0 && reloadedTalentId != 0);
    CHECK(rw->npcPerceptionTables().tableCount() <= 5);
    CHECK(rw->npcTalentTables().tableCount() <= 5);
    for(size_t i = 5; i < kCount; ++i) {
      Npc* rn = rw->findNpcByEntityId(ids[i]);
      CHECK(rn != nullptr);
      if(rn == nullptr)
        continue;
      CHECK(rn->perceptionTableIdForContract() == reloadedPercId);
      CHECK(rn->talentTableIdForContract() == reloadedTalentId);
      CHECK(WorldDeferredAnimContract::perceptionFn(*rn, PERC_ASSESSPLAYER).ptr == 101);
      CHECK(WorldDeferredAnimContract::perceptionFn(*rn, PERC_ASSESSDAMAGE).ptr == 202);
      CHECK(rn->talentSkill(TALENT_1H) == 1);
      CHECK(rn->talentValue(TALENT_1H) == 35);
      CHECK(!rn->hasPhysicsNoiseAllocated());
      CHECK(!rn->hasBodyBloodAllocated());
      CHECK(!rn->hasItemUseFoodAllocated());
      CHECK(!rn->hasCharacterVisualAllocated());
      CHECK(!rn->hasAttentionAllocated());
      CHECK(!rn->hasAiQueueOverlayAllocated());
      CHECK(!rn->hasParkourInputAllocated());
      CHECK(!rn->hasRangedAllocated());
      CHECK(!rn->hasServerDeedAllocated());
      CHECK(!rn->hasRagdollStateAllocated());
      CHECK(!rn->hasMeleeCombatAllocated());
      CHECK(WorldDeferredAnimContract::fightAlgoIsDefault(*rn));
      CHECK(rn->meleeStunSecondBeat());
      CHECK(rn->meleeChargeMultiplier() == 1.f);
      CHECK(rn->stamina() == rn->staminaMax());
      }
  }
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_deferred_anim_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-deferred-anim-contract",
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

    testCorrectnessAndSaveLoad(gothic);
    testNpcColdStateLazyAndInterning(gothic);
    testIdleBitBucketUnitAnd1MScale();
    test10kScaleAndBenchmark(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-deferred-anim-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-deferred-anim-contract: ALL PASSED\n");
  return 0;
  }
