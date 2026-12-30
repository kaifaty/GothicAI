// SimEventBus + sparse StatusEffectSystem contract & 100k-NPC scale test.
// Standalone RPG-layer test — no game data required.
#include "world/simeventbus.h"
#include "world/simscheduler.h"
#include "world/statuseffects.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MECHANICS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_MECHANICS_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MECHANICS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_MECHANICS_HAS_ASAN)
#  define GOTHIC_MECHANICS_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_MECHANICS_HAS_ASAN == 0);

#if !GOTHIC_MECHANICS_HAS_ASAN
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

void trackedFree(void* ptr) noexcept { std::free(ptr); }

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

} // namespace

#if !GOTHIC_MECHANICS_HAS_ASAN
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

void require(bool ok, std::string_view msg) {
  if(!ok)
    throw std::runtime_error("mechanics_contract: " + std::string(msg));
  }

bool near(float a, float b, float eps = 1e-4f) {
  return std::fabs(a-b)<=eps;
  }

Npc* fakeNpc(uintptr_t id) {
  return reinterpret_cast<Npc*>(id*64u);
  }

void testEventBus() {
  SimEventBus bus;
  require(!bus.hasDamageListeners() && !bus.hasStatusListeners() && !bus.hasLifecycleListeners(),
          "fresh bus must have no listeners");

  std::vector<int> log;
  SimEventBus::Subscription s1, s2, s3;
  s1 = bus.subscribeDamage([&](const SimEventBus::DamageAppliedEvent& e) {
    log.push_back(e.amount);
    // Unsubscribe s2 during first dispatch + add s3 (must not fire during this emit, fires on next).
    if(s2) {
      require(bus.unsubscribe(s2), "unsubscribe s2 during dispatch failed");
      s2 = {};
      }
    if(!s3) {
      s3 = bus.subscribeDamage([&](const SimEventBus::DamageAppliedEvent& e2) {
        log.push_back(e2.amount + 1000);
        });
      }
    });
  s2 = bus.subscribeDamage([&](const SimEventBus::DamageAppliedEvent&) {
    log.push_back(-999);
    });
  require(bus.hasDamageListeners(), "damage listener flag should be true");

  bus.emitDamage({fakeNpc(1),fakeNpc(2),42,0,false,false,false,100});
  require(log==std::vector<int>({42}), "tombstoned s2 or newly added s3 fired unexpectedly");

  bus.emitDamage({fakeNpc(1),fakeNpc(2),7,0,false,false,false,200});
  require(log==std::vector<int>({42,7,1007}), "second emit did not invoke s1 and s3");

  require(bus.unsubscribe(s1), "unsubscribe s1 failed");
  require(bus.unsubscribe(s3), "unsubscribe s3 failed");
  require(!bus.unsubscribe(s3), "double unsubscribe succeeded");
  require(!bus.hasDamageListeners(), "all damage listeners removed");
  }

void testStatusStackingAndElements() {
  WorldScheduler sched;
  SimEventBus    bus;
  StatusEffectSystem statuses(sched,bus);

  std::vector<bool> actorFlags(16,false);
  int32_t totalHpDelta   = 0;
  int32_t totalManaDelta = 0;
  statuses.setFlagSink([&](Npc* n, bool hasAny) {
    const size_t idx = size_t(reinterpret_cast<uintptr_t>(n)/64u);
    if(idx<actorFlags.size())
      actorFlags[idx] = hasAny;
    });
  statuses.setTickSink([&](Npc*, int32_t hp, int32_t mana, Npc*) {
    totalHpDelta   += hp;
    totalManaDelta += mana;
    });

  // Register elemental & gameplay statuses
  {
    StatusDef burn;
    burn.id             = "burning";
    burn.tags           = StatusTag::Debuff | StatusTag::Fire | StatusTag::DoT;
    burn.dispelsTags    = StatusTag::Frost;
    burn.blockedByTags  = StatusTag::Wet;
    burn.stackPolicy    = StatusStackPolicy::Stack;
    burn.maxStacks      = 3;
    burn.durationMs     = 3000;
    burn.tickIntervalMs = 1000;
    burn.modifiers.hpTickDelta         = -10;
    burn.modifiers.damageIncomingScale = 1.1f;
    require(statuses.registerDef(std::move(burn)), "register burning failed");
  }
  {
    StatusDef wet;
    wet.id          = "wet";
    wet.tags        = StatusTag::Wet;
    wet.dispelsTags = StatusTag::Fire;
    wet.stackPolicy = StatusStackPolicy::Refresh;
    wet.durationMs  = 2000;
    wet.modifiers.damageIncomingScale = 1.25f;
    require(statuses.registerDef(std::move(wet)), "register wet failed");
  }
  {
    StatusDef chill;
    chill.id          = "chilled";
    chill.tags        = StatusTag::Debuff | StatusTag::Frost | StatusTag::Slow;
    chill.stackPolicy = StatusStackPolicy::ReplaceStrongest;
    chill.durationMs  = 4000;
    chill.magnitude   = 1.f;
    chill.modifiers.moveSpeedScale    = 0.7f;
    chill.modifiers.staminaRegenScale = 0.5f;
    require(statuses.registerDef(std::move(chill)), "register chilled failed");
  }
  {
    StatusDef shield;
    shield.id          = "iron_skin";
    shield.tags        = StatusTag::Buff | StatusTag::Shield;
    shield.stackPolicy = StatusStackPolicy::Independent;
    shield.durationMs  = 5000;
    shield.modifiers.armorFlat = 15;
    require(statuses.registerDef(std::move(shield)), "register iron_skin failed");
  }

  std::vector<SimEventBus::StatusChangeKind> eventsLog;
  auto sub = bus.subscribeStatus([&](const SimEventBus::StatusChangedEvent& e) {
    eventsLog.push_back(e.kind);
    });
  (void)sub;

  Npc* hero = fakeNpc(1);
  Npc* mage = fakeNpc(2);

  // Apply chilled (ReplaceStrongest)
  require(statuses.apply(hero,"chilled",0,mage,0,2.f)==StatusEffectSystem::ApplyResult::Applied, "chill apply");
  require(actorFlags[1], "flagSink did not set true");
  require(near(statuses.modifiers(hero).moveSpeedScale,0.7f), "moveSpeedScale mismatch");
  require(near(statuses.modifiers(hero).staminaRegenScale,0.5f), "staminaRegenScale mismatch");
  require(statuses.apply(hero,"chilled",100,mage,0,1.f)==StatusEffectSystem::ApplyResult::Blocked, "weaker chill must be blocked");
  require(statuses.apply(hero,"chilled",200,mage,0,3.f)==StatusEffectSystem::ApplyResult::Replaced, "stronger chill must replace");

  // Apply burning -> automatically dispels chilled (Frost)
  require(statuses.apply(hero,"burning",500,mage)==StatusEffectSystem::ApplyResult::Applied, "burn apply");
  require(!statuses.hasStatus(hero,"chilled"), "burning must dispel Frost");
  require(statuses.hasTag(hero,StatusTag::Fire), "hero must have Fire tag");
  require(near(statuses.modifiers(hero).moveSpeedScale,1.f), "moveSpeedScale should reset after chill dispel");

  // Stack burning twice -> 3 stacks (max) + refresh on 4th
  require(statuses.apply(hero,"burning",600,mage)==StatusEffectSystem::ApplyResult::Stacked, "burn stack 2");
  require(statuses.apply(hero,"burning",700,mage)==StatusEffectSystem::ApplyResult::Stacked, "burn stack 3");
  require(statuses.apply(hero,"burning",800,mage)==StatusEffectSystem::ApplyResult::Refreshed, "burn refresh at max");
  require(statuses.stacks(hero,"burning")==3, "expected 3 burn stacks");
  require(near(statuses.modifiers(hero).damageIncomingScale,1.1f*1.1f*1.1f), "stacked damageIncomingScale mismatch");

  // Periodic DoT ticks at 1800, 2800 (-30 HP each = -60 HP)
  sched.advanceSim(2900);
  require(totalHpDelta==-60, "expected -60 HP from 2 burn ticks at 3 stacks, got " + std::to_string(totalHpDelta));

  // Wet extinguishes burning AND blocks re-ignition
  require(statuses.apply(hero,"wet",2950,nullptr)==StatusEffectSystem::ApplyResult::Applied, "wet apply");
  require(!statuses.hasStatus(hero,"burning"), "wet must extinguish burning");
  require(statuses.apply(hero,"burning",3000,mage)==StatusEffectSystem::ApplyResult::Blocked, "wet must block burning");

  // Independent stacking (iron_skin x2 -> +30 flat armor)
  require(statuses.apply(hero,"iron_skin",3000)==StatusEffectSystem::ApplyResult::Applied, "shield 1");
  require(statuses.apply(hero,"iron_skin",3100)==StatusEffectSystem::ApplyResult::Applied, "shield 2");
  require(statuses.modifiers(hero).armorFlat==30, "expected +30 flat armor from 2 independent shields");

  // Wet expires at 4950; shields expire at 8000 & 8100 -> actor becomes completely empty & flag resets
  sched.advanceSim(5000);
  require(!statuses.hasTag(hero,StatusTag::Wet), "wet should expire");
  require(statuses.modifiers(hero).armorFlat==30, "shields still active");
  sched.advanceSim(8200);
  require(statuses.activeActorCount()==0 && statuses.activeInstanceCount()==0, "all statuses should expire");
  require(!actorFlags[1], "flagSink must reset to false when last status expires");
  require(sched.empty(), "scheduler must be completely empty after all expirations");

  // Forget cancels pending timers cleanly with zero dangling fires
  Npc* bandit = fakeNpc(3);
  require(statuses.apply(bandit,"burning",9000,mage)==StatusEffectSystem::ApplyResult::Applied, "bandit burn");
  require(actorFlags[3], "bandit flag should be true");
  statuses.forget(bandit);
  require(!actorFlags[3] && statuses.activeActorCount()==0 && sched.empty(), "forget must cancel all timers");
  const int32_t hpBefore = totalHpDelta;
  sched.advanceSim(20000);
  require(totalHpDelta==hpBefore, "forgotten actor fired a tick");
  }

void testScale100kUnaffectedPlus1kActive() {
  using Clock = std::chrono::steady_clock;
  WorldScheduler sched;
  SimEventBus    bus;
  StatusEffectSystem statuses(sched,bus);

  StatusDef dot;
  dot.id             = "poison";
  dot.tags           = StatusTag::Debuff | StatusTag::Poison | StatusTag::DoT;
  dot.stackPolicy    = StatusStackPolicy::Refresh;
  dot.durationMs     = 5000;
  dot.tickIntervalMs = 500;
  dot.modifiers.hpTickDelta = -5;
  dot.modifiers.moveSpeedScale = 0.85f;
  statuses.registerDef(std::move(dot));

  // 100,000 NPCs exist in the world; only 1,000 receive poison.
  constexpr size_t TotalNpcs  = 100000;
  constexpr size_t ActiveNpcs = 1000;
  std::vector<uint8_t> hasFlag(TotalNpcs,0);
  statuses.setFlagSink([&](Npc* n, bool hasAny) {
    const size_t idx = size_t(reinterpret_cast<uintptr_t>(n)/64u) - 1;
    hasFlag[idx] = hasAny ? 1 : 0;
    });
  uint64_t ticksFired = 0;
  statuses.setTickSink([&](Npc*, int32_t, int32_t, Npc*) { ++ticksFired; });

  auto t0 = Clock::now();
  for(size_t i=0; i<ActiveNpcs; ++i)
    statuses.apply(fakeNpc(i+1),"poison",i%100);
  auto t1 = Clock::now();

  // Simulate 600 frames at 120 FPS (8.33 ms/frame = 5,000 ms total).
  uint64_t now = 0;
  for(int frame=0; frame<620; ++frame) {
    now += 8;
    sched.advanceSim(now);
    }
  auto t2 = Clock::now();
  // Drain the remaining ~100 ms so all 1,000 expire cleanly.
  sched.advanceSim(6000);

  require(statuses.activeActorCount()==0 && statuses.activeInstanceCount()==0 && sched.empty(),
          "all 1000 scaled statuses should have expired");
  // Verify the 99,000 unaffected NPCs never touched StatusEffectSystem
  size_t flaggedCount = 0;
  for(uint8_t f:hasFlag)
    flaggedCount += f;
  require(flaggedCount==0, "all flags should be cleared");
  require(ticksFired>=ActiveNpcs*9, "expected periodic ticks across 1000 actors");

  const double applyMs = std::chrono::duration<double,std::milli>(t1-t0).count();
  const double simMs   = std::chrono::duration<double,std::milli>(t2-t1).count();
  std::printf("Scale 100k world (1k active poison over 620 frames @120FPS, %llu ticks): apply %.2f ms, 620 frames total %.2f ms (%.2f us/frame)\n",
              static_cast<unsigned long long>(ticksFired), applyMs, simMs, simMs*1000.0/620.0);
  }

void testSnapshotAndRestore() {
  WorldScheduler     schedA;
  SimEventBus        busA;
  StatusEffectSystem sysA(schedA, busA);

  auto makePoison = []() {
    StatusDef def;
    def.id             = "poison";
    def.tags           = StatusTag::Debuff | StatusTag::Poison | StatusTag::DoT;
    def.stackPolicy    = StatusStackPolicy::Stack;
    def.maxStacks      = 5;
    def.durationMs     = 5000;
    def.tickIntervalMs = 1000;
    def.magnitude      = 1.0f;
    def.modifiers.hpTickDelta    = -4;
    def.modifiers.moveSpeedScale = 0.9f;
    return def;
    };
  auto makeAura = []() {
    StatusDef def;
    def.id             = "blessing";
    def.tags           = StatusTag::Buff | StatusTag::Magic;
    def.stackPolicy    = StatusStackPolicy::Refresh;
    def.durationMs     = 0; // permanent
    def.modifiers.armorFlat = 15;
    return def;
    };

  sysA.registerDef(makePoison());
  sysA.registerDef(makeAura());

  Npc* hero = fakeNpc(1);
  Npc* foe  = fakeNpc(2);
  require(sysA.apply(hero, "poison", 1000, foe, 0, 1.5f) == StatusEffectSystem::ApplyResult::Applied,
          "initial poison apply");
  require(sysA.apply(hero, "poison", 1200, foe, 0, 1.5f) == StatusEffectSystem::ApplyResult::Stacked,
          "second poison stack");
  require(sysA.apply(hero, "blessing", 1200) == StatusEffectSystem::ApplyResult::Applied,
          "permanent blessing apply");

  // Advance to 2500 ms: poison expires at 1200 + 5000 = 6200 (remaining = 3700),
  // next tick after 2200 is at 3200 (nextTickInMs = 700).
  schedA.advanceSim(2500);
  const auto snap = sysA.snapshot(2500);
  require(snap.size() == 2, "expected 2 active status instances in snapshot");

  const StatusEffectSystem::SavedInstance* poisonRec = nullptr;
  const StatusEffectSystem::SavedInstance* auraRec   = nullptr;
  for(const auto& rec : snap) {
    if(rec.statusId == "poison")
      poisonRec = &rec;
    else if(rec.statusId == "blessing")
      auraRec = &rec;
    }
  require(poisonRec != nullptr && auraRec != nullptr, "both statuses present in snapshot");
  require(poisonRec->target == hero && poisonRec->source == foe, "target/source preserved");
  require(poisonRec->stacks == 2, "stacks=2 preserved");
  require(std::fabs(poisonRec->magnitude - 1.5f) < 1e-4f, "magnitude preserved");
  require(poisonRec->remainingMs == 3700, "exact remainingMs preserved");
  require(poisonRec->nextTickInMs == 700, "exact nextTickInMs phase preserved");
  require(auraRec->remainingMs == 0 && auraRec->nextTickInMs == 0, "permanent status remaining=0");

  // Restore into a fresh StatusEffectSystem at a different base sim clock (10000 ms).
  WorldScheduler     schedB;
  SimEventBus        busB;
  StatusEffectSystem sysB(schedB, busB);
  sysB.registerDef(makePoison());
  sysB.registerDef(makeAura());

  bool flagSet = false;
  sysB.setFlagSink([&](Npc* n, bool hasAny) {
    if(n == hero)
      flagSet = hasAny;
    });
  std::vector<std::pair<uint64_t, int32_t>> tickLog;
  uint64_t simClock = 10000;
  sysB.setTickSink([&](Npc* n, int32_t hpDelta, int32_t, Npc* src) {
    require(n == hero && src == foe, "restored tick carries target & source");
    tickLog.emplace_back(simClock, hpDelta);
    });

  for(const auto& rec : snap)
    require(sysB.restore(rec, simClock), "restore known status should succeed");

  // Unknown status ID must skip gracefully without crashing or affecting state.
  StatusEffectSystem::SavedInstance unknown;
  unknown.target      = hero;
  unknown.statusId    = "removed_mod:curse";
  unknown.remainingMs = 1000;
  require(!sysB.restore(unknown, simClock), "unknown status id must return false");

  require(flagSet, "flagSink must be raised on restore");
  require(sysB.stacks(hero, "poison") == 2, "restored poison stacks == 2");
  require(sysB.hasStatus(hero, "blessing"), "restored blessing active");
  require(sysB.modifiers(hero).armorFlat == 15, "restored armorFlat == 15");

  // Advance step-by-step to check exact tick timing: 10700, 11700, 12700, 13700 (expiry at 13700).
  simClock = 10699; schedB.advanceSim(simClock);
  require(tickLog.empty(), "no tick before 10700");
  simClock = 10700; schedB.advanceSim(simClock);
  require(tickLog.size() == 1 && tickLog[0].second == -8, "first restored tick at +700ms with 2x(-4)=-8");
  simClock = 11700; schedB.advanceSim(simClock);
  require(tickLog.size() == 2, "second restored tick at +1700ms");
  simClock = 12700; schedB.advanceSim(simClock);
  require(tickLog.size() == 3, "third restored tick at +2700ms");
  simClock = 13700; schedB.advanceSim(simClock);
  require(!sysB.hasStatus(hero, "poison"), "poison expired at 10000+3700=13700");
  require(sysB.hasStatus(hero, "blessing"), "permanent blessing still active after poison expiry");
  require(flagSet, "flagSink stays true while blessing remains");

  simClock = 500000; schedB.advanceSim(simClock);
  require(sysB.hasStatus(hero, "blessing"), "permanent blessing never expires");
  }

void testOffScreenFastForward() {
  WorldScheduler     sched;
  SimEventBus        bus;
  StatusEffectSystem sys(sched, bus);

  StatusDef poison;
  poison.id             = "poison";
  poison.tags           = StatusTag::Debuff | StatusTag::Poison | StatusTag::DoT;
  poison.stackPolicy    = StatusStackPolicy::Stack;
  poison.maxStacks      = 5;
  poison.durationMs     = 5000;
  poison.tickIntervalMs = 1000;
  poison.modifiers.hpTickDelta = -4;
  sys.registerDef(poison);

  StatusDef aura;
  aura.id                  = "aura";
  aura.tags                = StatusTag::Buff;
  aura.durationMs          = 0; // permanent
  aura.modifiers.armorFlat = 12;
  sys.registerDef(aura);

  Npc* residentA = fakeNpc(10);
  Npc* residentB = fakeNpc(11);
  sys.apply(residentA, "poison", 1000);
  sys.apply(residentA, "poison", 1200); // 2 stacks, expires at 6200, ticks at 2200, 3200, 4200, 5200
  sys.apply(residentA, "aura", 1200);
  sys.apply(residentB, "aura", 1200);   // unrelated NPC to verify snapshotFor isolates residentA

  sched.advanceSim(2500);
  const auto saved = sys.snapshotFor(residentA, 2500);
  require(saved.size() == 2, "snapshotFor must capture only residentA's 2 statuses");

  // Simulate dematerialize: forget residentA.
  sys.forget(residentA);
  require(!sys.hasStatus(residentA, "poison") && !sys.hasStatus(residentA, "aura"), "forgotten resident has no statuses");
  require(sys.hasStatus(residentB, "aura"), "residentB untouched");

  // Case 1: Rematerialize after 2000 ms off-screen (at sim clock 4500).
  // Poison had remaining=3700, nextTickIn=700 -> ticks at +700 and +1700 (2 ticks * 2 stacks * -4 = -16 HP),
  // remaining=1700, next tick in 700 ms (at 5200), expires at 6200.
  int32_t hpDeltaAccum = 0;
  uint64_t liveTicks   = 0;
  sys.setTickSink([&](Npc* n, int32_t hp, int32_t, Npc*) {
    if(n == residentA) {
      hpDeltaAccum += hp;
      ++liveTicks;
      }
    });

  auto ff1 = sys.fastForwardAndRestore(residentA, saved, 2000, 4500);
  require(ff1.restored == 2 && ff1.expired == 0 && ff1.ticksApplied == 2, "partial fast-forward counts");
  require(hpDeltaAccum == -16, "partial fast-forward applied exact -16 HP");
  require(sys.stacks(residentA, "poison") == 2 && sys.hasStatus(residentA, "aura"), "both statuses active");

  // Verify live timer resumes at exact phase: no tick at 5199, tick at 5200 (-8 HP), expiry at 6200.
  sched.advanceSim(5199);
  require(hpDeltaAccum == -16, "no premature tick before 5200");
  sched.advanceSim(5200);
  require(hpDeltaAccum == -24, "live resumed tick at 5200 (-8 HP)");
  sched.advanceSim(6200);
  require(!sys.hasStatus(residentA, "poison"), "resumed poison expired at 6200");
  require(sys.hasStatus(residentA, "aura"), "permanent aura survives");

  // Case 2: Rematerialize after 10000 ms off-screen (poison fully expired off-screen).
  // Remaining=3700, nextTickIn=700 -> ticks strictly before expiry: +700, +1700, +2700 = 3 ticks (-24 HP).
  sys.forget(residentA);
  hpDeltaAccum = 0;
  auto savedWithUnknown = saved;
  StatusEffectSystem::SavedInstance unknown;
  unknown.statusId = "removed_mod:hex";
  unknown.remainingMs = 9999;
  savedWithUnknown.push_back(unknown);

  auto ff2 = sys.fastForwardAndRestore(residentA, savedWithUnknown, 10000, 12500);
  require(ff2.restored == 1 && ff2.expired == 1 && ff2.ticksApplied == 3, "expired fast-forward counts");
  require(hpDeltaAccum == -24, "expired DOT applied exact 3 off-screen ticks (-24 HP)");
  require(!sys.hasStatus(residentA, "poison"), "expired poison not restored");
  require(sys.hasStatus(residentA, "aura") && sys.modifiers(residentA).armorFlat == 12, "permanent aura restored");
  }

void testReentrancySwapRemoveAndOverflow() {
  // A. Re-entrant remove(): onExpire forgets dense index 0 (swap-removing target) + triggers growth/rehash.
  {
    WorldScheduler     sched;
    SimEventBus        bus;
    StatusEffectSystem sys(sched, bus);

    Npc* actorA = fakeNpc(1);
    Npc* actorB = fakeNpc(2);
    Npc* actorC = fakeNpc(3);

    StatusDef filler;
    filler.id                  = "filler";
    filler.tags                = StatusTag::Buff;
    filler.modifiers.armorFlat = 5;
    sys.registerDef(filler);

    int       expireCalls = 0;
    StatusDef shield;
    shield.id                  = "shield";
    shield.tags                = StatusTag::Buff | StatusTag::Shield;
    shield.stackPolicy         = StatusStackPolicy::Independent;
    shield.modifiers.armorFlat = 10;
    shield.onExpire            = [&](Npc* tgt, uint16_t) {
      ++expireCalls;
      if(expireCalls == 1 && tgt == actorC) {
        // Force actorC (last dense slot) to swap-remove into slot 0, then grow & rehash table.
        sys.forget(actorA);
        for(uintptr_t k = 100; k < 140; ++k)
          sys.apply(fakeNpc(k), "filler", 10);
        }
      };
    sys.registerDef(shield);

    sys.apply(actorA, "filler", 0);
    sys.apply(actorB, "filler", 0);
    sys.apply(actorC, "shield", 0);
    sys.apply(actorC, "shield", 1);
    require(sys.modifiers(actorC).armorFlat == 20, "two shields before re-entrant remove");

    require(sys.remove(actorC, "shield", 20), "re-entrant remove must succeed");
    require(expireCalls == 2, "both independent shield instances must expire");
    require(!sys.hasStatus(actorC, "shield") && sys.modifiers(actorC).armorFlat == 0,
            "actorC must be empty after re-entrant remove");
    require(!sys.hasStatus(actorA, "filler"), "actorA forgotten inside callback");
    require(sys.hasStatus(actorB, "filler") && sys.modifiers(actorB).armorFlat == 5,
            "actorB must remain intact after swap-remove + rehash");
    require(sys.activeActorCount() == 41u, "actorB + 40 filler actors must remain active");
    for(uintptr_t k = 100; k < 140; ++k)
      require(sys.modifiers(fakeNpc(k)).armorFlat == 5, "all newly added filler actors intact");
  }

  // B. Re-entrant apply(): dispelByTag onExpire forces swap-remove + rehash + re-applies incoming status.
  {
    WorldScheduler     sched;
    SimEventBus        bus;
    StatusEffectSystem sys(sched, bus);

    Npc* actorA = fakeNpc(10);
    Npc* actorB = fakeNpc(11);

    StatusDef filler;
    filler.id                  = "filler";
    filler.modifiers.armorFlat = 3;
    sys.registerDef(filler);

    StatusDef burn;
    burn.id          = "burn";
    burn.tags        = StatusTag::Fire;
    burn.dispelsTags = StatusTag::Frost;
    burn.stackPolicy = StatusStackPolicy::Stack;
    burn.maxStacks   = 3;
    burn.vfx         = "vfx_burn";
    uint16_t observedApplyStacks = 0;
    burn.onApply                 = [&](Npc*, uint16_t st, Npc*) { observedApplyStacks = st; };
    sys.registerDef(burn);

    StatusDef frost;
    frost.id       = "frost";
    frost.tags     = StatusTag::Frost;
    frost.onExpire = [&](Npc* tgt, uint16_t) {
      sys.forget(actorB);
      for(uintptr_t k = 200; k < 240; ++k)
        sys.apply(fakeNpc(k), "filler", 5);
      // Re-entrantly apply burn before outer apply() finishes.
      sys.apply(tgt, "burn", 5);
      };
    sys.registerDef(frost);

    // Also test visualSink mutating actors during apply() without invalidating curStacks.
    bool visualMutated = false;
    sys.setVisualSink([&](Npc*, Npc*, const StatusDef& def, bool isApply) {
      if(isApply && def.id == "burn" && !visualMutated) {
        visualMutated = true;
        for(uintptr_t k = 240; k < 260; ++k)
          sys.apply(fakeNpc(k), "filler", 6);
        }
      });

    sys.apply(actorB, "filler", 0);
    sys.apply(actorA, "frost", 0);
    const auto res = sys.apply(actorA, "burn", 10);
    require(res == StatusEffectSystem::ApplyResult::Stacked,
            "outer apply must stack onto burn applied inside dispelByTag callback");
    require(sys.stacks(actorA, "burn") == 2u && observedApplyStacks == 2u,
            "re-entrant burn apply must report exact stack count 2");
    require(!sys.hasStatus(actorB, "filler") && sys.activeActorCount() == 61u,
            "actorA + 60 filler actors must remain active");
  }

  // C. Re-entrant handleTick / handleExpire / clear() flagSink.
  {
    WorldScheduler     sched;
    SimEventBus        bus;
    StatusEffectSystem sys(sched, bus);

    Npc* a1 = fakeNpc(30);
    Npc* a2 = fakeNpc(31);

    StatusDef followUp;
    followUp.id                  = "afterburn";
    followUp.modifiers.armorFlat = 7;
    sys.registerDef(followUp);

    StatusDef dot;
    dot.id             = "dot";
    dot.durationMs     = 200;
    dot.tickIntervalMs = 100;
    dot.onTick         = [&](Npc*, uint16_t, Npc*) {
      sys.forget(a2);
      for(uintptr_t k = 300; k < 320; ++k)
        sys.apply(fakeNpc(k), "afterburn", 100);
      };
    dot.onExpire = [&](Npc* tgt, uint16_t) {
      sys.apply(tgt, "afterburn", 200);
      };
    sys.registerDef(dot);

    sys.apply(a2, "afterburn", 0);
    sys.apply(a1, "dot", 0);
    sched.advanceSim(100);
    require(!sys.hasStatus(a2, "afterburn") && sys.activeActorCount() == 21u,
            "re-entrant onTick swap-remove + growth");
    sched.advanceSim(200);
    require(!sys.hasStatus(a1, "dot") && sys.hasStatus(a1, "afterburn") &&
                sys.modifiers(a1).armorFlat == 7,
            "re-entrant onExpire re-applied afterburn cleanly");

    // clear() must detach state before calling flagSink AND must not clobber flags for
    // another actor re-applied inside an earlier flagSink(target, false) callback.
    bool sawEmptyInClear = false;
    bool reappliedA2     = false;
    bool a2Flag          = false;
    sys.apply(a2, "afterburn", 205);
    a2Flag = true;
    sys.setFlagSink([&](Npc* tgt, bool hasAny) {
      if(tgt == a2)
        a2Flag = hasAny;
      if(!hasAny && tgt == a1 && !reappliedA2) {
        sawEmptyInClear = (sys.activeActorCount() == 0u && sys.activeInstanceCount() == 0u);
        reappliedA2     = true;
        sys.apply(a2, "afterburn", 210);
        }
      });
    sys.clear();
    require(sawEmptyInClear && reappliedA2, "clear() must detach state before invoking flagSink");
    require(a2Flag && sys.hasStatus(a2, "afterburn") && sys.activeActorCount() == 1u,
            "clear() must not clobber flag to false for actor re-applied inside flagSink");
    sys.setFlagSink({});
    sys.clear();
    require(sys.activeActorCount() == 0u && sched.empty(), "final clear leaves system empty");
  }

  // C2. modifiers() returns by value (survives dense swap-remove & vector reallocation) AND
  //     retired StatusDef survives nested pruneDefs() / clear() inside active callbacks.
  {
    WorldScheduler     sched;
    SimEventBus        bus;
    StatusEffectSystem sys(sched, bus);

    Npc* a1 = fakeNpc(40);
    Npc* a2 = fakeNpc(41);

    bool expiredFired = false;
    StatusDef legacyDef;
    legacyDef.id                  = "retired_burn";
    legacyDef.tags                = StatusTag::Fire;
    legacyDef.durationMs          = 100;
    legacyDef.vfx                 = "vfx_old";
    legacyDef.modifiers.armorFlat = 19;
    legacyDef.onExpire            = [&](Npc*, uint16_t) { expiredFired = true; };
    sys.registerDef(legacyDef);

    StatusDef keepDef;
    keepDef.id                  = "keep_buff";
    keepDef.modifiers.armorFlat = 4;
    sys.registerDef(keepDef);

    sys.apply(a1, "retired_burn", 0);
    sys.apply(a2, "keep_buff", 0);

    // Value returned by modifiers() (even bound to const auto&) must survive swap-remove + reallocation.
    const auto& savedMods = sys.modifiers(a1);
    sys.forget(a2);
    for(uintptr_t k = 400; k < 440; ++k)
      sys.apply(fakeNpc(k), "keep_buff", 1);
    require(savedMods.armorFlat == 19, "modifiers() result must stay valid across dense mutation");

    // Retire retired_burn while active on a1, then trigger nested clear() + pruneDefs() in visualSink
    // during handleExpire before def->onExpire runs (must defer def erasure until callbackDepth == 0).
    sys.pruneDefs({"keep_buff"});
    require(sys.findDef("retired_burn") == nullptr, "retired def hidden from findDef");
    bool nestedPruned = false;
    sys.setVisualSink([&](Npc*, Npc*, const StatusDef& def, bool isApply) {
      if(!isApply && def.id == "retired_burn" && !nestedPruned) {
        nestedPruned = true;
        sys.clear();
        sys.pruneDefs({"keep_buff"});
        }
      });
    sched.advanceSim(100);
    require(nestedPruned && expiredFired,
            "retired StatusDef must remain alive for onExpire after nested clear/pruneDefs");
    require(sys.findDef("retired_burn") == nullptr && sys.activeActorCount() == 0u,
            "deferred retired def sweep completes cleanly after callback exits");
  }

  // D. SmallInstanceList >2 inline spill (2->4->8->16) + dispelByTag >8 stack overflow + exact order.
  {
    WorldScheduler     sched;
    SimEventBus        bus;
    StatusEffectSystem sys(sched, bus);

    for(int i = 0; i < 12; ++i) {
      StatusDef d;
      d.id                       = "s_" + std::to_string(i);
      d.tags                     = (i == 3 || i == 9) ? StatusTag::Buff : StatusTag::Debuff;
      d.stackPolicy              = StatusStackPolicy::Independent;
      d.modifiers.armorFlat      = i + 1;
      d.modifiers.moveSpeedScale = (i == 3 || i == 9) ? 1.0f : 0.99f;
      sys.registerDef(d);
      }

    Npc* hero = fakeNpc(500);
    for(int i = 0; i < 12; ++i)
      require(sys.apply(hero, "s_" + std::to_string(i), uint64_t(i)) ==
                  StatusEffectSystem::ApplyResult::Applied,
              "spill apply");
    require(sys.activeInstanceCount() == 12u, "12 active instances after inline->heap spill");
    require(sys.modifiers(hero).armorFlat == 78, "sum(1..12) == 78");

    const auto beforeSnap = sys.snapshotFor(hero, 20);
    require(beforeSnap.size() == 12u, "snapshotFor captures all 12 spilled instances");
    for(size_t i = 0; i < 12u; ++i)
      require(beforeSnap[i].statusId == "s_" + std::to_string(i), "exact insertion order preserved");

    std::vector<std::string> dispelledOrder;
    const auto               sub = bus.subscribeStatus([&](const SimEventBus::StatusChangedEvent& e) {
      if(e.kind == SimEventBus::StatusChangeKind::Dispelled)
        dispelledOrder.push_back(std::string(e.statusId));
      });
    const size_t dispelled = sys.dispelByTag(hero, StatusTag::Debuff, 30);
    bus.unsubscribe(sub);
    require(dispelled == 10u, "dispelByTag >8 overflow must dispel all 10 debuffs");
    require(dispelledOrder.size() == 10u && dispelledOrder.front() == "s_0" && dispelledOrder.back() == "s_11",
            "dispelByTag must preserve exact removal order");

    const auto afterSnap = sys.snapshotFor(hero, 30);
    require(afterSnap.size() == 2u && afterSnap[0].statusId == "s_3" && afterSnap[1].statusId == "s_9",
            "remaining 2 buffs must preserve exact order");
    require(sys.modifiers(hero).armorFlat == 14, "remaining armorFlat == 4 + 10");
  }

  // E. Backward-shift deletion & dense swap-remove stress across 2,000 actors.
  {
    WorldScheduler     sched;
    SimEventBus        bus;
    StatusEffectSystem sys(sched, bus);

    for(int t = 0; t < 4; ++t) {
      StatusDef d;
      d.id                  = "tag_" + std::to_string(t);
      d.tags                = 1u << uint32_t(t);
      d.modifiers.armorFlat = (t + 1) * 3;
      sys.registerDef(d);
      }

    constexpr size_t N = 2000;
    for(size_t i = 0; i < N; ++i) {
      sys.apply(fakeNpc(1000u + i), "tag_" + std::to_string(i % 4u), 0);
      }
    require(sys.activeActorCount() == N && sys.activeInstanceCount() == N, "2000 actors inserted");

    // Delete every even actor (1,000 backward-shift + dense swap-removes).
    for(size_t i = 0; i < N; i += 2)
      sys.forget(fakeNpc(1000u + i));
    require(sys.activeActorCount() == N / 2u, "1000 surviving actors after even forget");

    for(size_t i = 0; i < N; ++i) {
      Npc* n = fakeNpc(1000u + i);
      if((i % 2u) == 0u) {
        require(!sys.hasTag(n, 0xFu) && sys.modifiers(n).armorFlat == 0, "forgotten actor must be absent");
        } else {
        const int expectedArmor = int((i % 4u) + 1u) * 3;
        require(sys.modifiers(n).armorFlat == expectedArmor, "surviving actor modifier must remain exact");
        }
      }

    // Re-insert 1,000 new actors and remove all 2,000 in coprime stride order.
    for(size_t i = 0; i < N / 2u; ++i)
      sys.apply(fakeNpc(5000u + i), "tag_0", 1);
    require(sys.activeActorCount() == N, "2000 actors after re-insert");

    constexpr size_t Step = 797; // coprime to 1000
    for(size_t k = 0; k < N / 2u; ++k) {
      const size_t idx = (k * Step) % (N / 2u);
      sys.forget(fakeNpc(1000u + idx * 2u + 1u));
      sys.forget(fakeNpc(5000u + idx));
      }
    require(sys.activeActorCount() == 0u && sys.activeInstanceCount() == 0u,
            "all 2000 actors cleanly removed with zero leaked buckets");
  }
  }

void testSteadyStateZeroAllocLifecycle() {
  WorldScheduler     sched;
  SimEventBus        bus;
  StatusEffectSystem sys(sched, bus);

  StatusDef dot;
  dot.id                       = "poison";
  dot.tags                     = StatusTag::Debuff | StatusTag::Poison | StatusTag::DoT;
  dot.stackPolicy              = StatusStackPolicy::Stack;
  dot.maxStacks                = 3;
  dot.durationMs               = 1000;
  dot.tickIntervalMs           = 250;
  dot.modifiers.hpTickDelta    = -5;
  dot.modifiers.moveSpeedScale = 0.9f;
  sys.registerDef(dot);

  StatusDef chill;
  chill.id          = "chill";
  chill.tags        = StatusTag::Debuff | StatusTag::Frost;
  chill.stackPolicy = StatusStackPolicy::Refresh;
  chill.durationMs  = 1000;
  sys.registerDef(chill);

  uint64_t ticks = 0;
  sys.setTickSink([&](Npc*, int32_t, int32_t, Npc*) { ++ticks; });
  sys.setFlagSink([](Npc*, bool) {});

  constexpr size_t WaveN = 256;
  auto runWave = [&](uintptr_t baseId, uint64_t t0) {
    // 2 concurrent statuses per actor (<= SmallInstanceList::InlineCap = 2) -> 0 steady-state allocs.
    for(size_t i = 0; i < WaveN; ++i) {
      Npc* n = fakeNpc(baseId + i);
      sys.apply(n, "poison", t0);
      sys.apply(n, "poison", t0 + 1); // Stack (single-probe fast path)
      sys.apply(n, "chill", t0 + 2);
      }
    sched.advanceSim(t0 + 600);
    for(size_t i = 0; i < WaveN; ++i) {
      Npc* n = fakeNpc(baseId + i);
      require(sys.dispelByTag(n, StatusTag::Frost, t0 + 600) == 1u, "steady dispel chill");
      }
    sched.advanceSim(t0 + 1200);
    require(sys.activeActorCount() == 0u && sys.activeInstanceCount() == 0u && sched.empty(),
            "wave drained cleanly");
    };

  // Wave 1 warms up dense actor storage, open-addressed buckets, and WorldScheduler slots.
  runWave(10000u, 0u);
  const uint64_t ticksAfterWarmup = ticks;

  // Wave 2 on 256 brand-new NPC pointers must perform 0 heap allocations.
  uint64_t allocs = 0, bytes = 0;
  {
    ScopedAllocCounter c(allocs, bytes);
    runWave(20000u, 5000u);
  }
  require(ticks > ticksAfterWarmup, "steady wave fired periodic ticks");
  std::printf("Steady-state 256-actor status lifecycle (2 statuses/actor, apply+stack+tick+dispel+expire): "
              "allocs=%llu, bytes=%llu\n",
              static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
  if constexpr(kCanCountAllocs)
    require(allocs == 0u && bytes == 0u, "steady-state status lifecycle must be 0-alloc");

  // Also measure exact heap allocations/bytes on fresh 256-actor fill at 1, 2, and 4 concurrent statuses.
  auto measureHeap = [&](size_t statusesPerActor) -> std::pair<uint64_t, uint64_t> {
    WorldScheduler     mSched;
    SimEventBus        mBus;
    StatusEffectSystem mSys(mSched, mBus);
    std::vector<std::string> ids;
    ids.reserve(statusesPerActor);
    for(size_t k = 0; k < statusesPerActor; ++k) {
      ids.push_back("m_" + std::to_string(k));
      StatusDef d;
      d.id          = ids.back();
      d.stackPolicy = StatusStackPolicy::Independent;
      mSys.registerDef(d);
      }
    constexpr size_t Count = 256;
    uint64_t         mAllocs = 0, mBytes = 0;
    {
      ScopedAllocCounter c(mAllocs, mBytes);
      for(size_t i = 0; i < Count; ++i) {
        Npc* n = fakeNpc(30000u + i);
        for(size_t k = 0; k < statusesPerActor; ++k)
          mSys.apply(n, ids[k], 0u);
        }
    }
    return {mAllocs, mBytes / Count};
    };
  if constexpr(kCanCountAllocs) {
    const auto [a1, b1] = measureHeap(1);
    const auto [a2, b2] = measureHeap(2);
    const auto [a4, b4] = measureHeap(4);
    std::printf("StatusEffectSystem cold 256-actor fill: 1-fx=%llu allocs (%llu B/npc), "
                "2-fx=%llu allocs (%llu B/npc), 4-fx=%llu allocs (%llu B/npc)\n",
                static_cast<unsigned long long>(a1), static_cast<unsigned long long>(b1),
                static_cast<unsigned long long>(a2), static_cast<unsigned long long>(b2),
                static_cast<unsigned long long>(a4), static_cast<unsigned long long>(b4));
    }
  }

} // namespace

int main() {
  try {
    testEventBus();
    testStatusStackingAndElements();
    testScale100kUnaffectedPlus1kActive();
    testSnapshotAndRestore();
    testOffScreenFastForward();
    testReentrancySwapRemoveAndOverflow();
    testSteadyStateZeroAllocLifecycle();
    std::printf("Mechanics contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
    }
  }
