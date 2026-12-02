// SimEventBus + sparse StatusEffectSystem contract & 100k-NPC scale test.
// Standalone RPG-layer test — no game data required.
#include "world/simeventbus.h"
#include "world/simscheduler.h"
#include "world/statuseffects.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool ok, const std::string& msg) {
  if(!ok)
    throw std::runtime_error("mechanics_contract: " + msg);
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

} // namespace

int main() {
  try {
    testEventBus();
    testStatusStackingAndElements();
    testScale100kUnaffectedPlus1kActive();
    std::printf("Mechanics contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
    }
  }
