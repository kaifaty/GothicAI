// Standalone S6-a social simulation contract (links only society-core, zero game data required).
// Verifies every architectural invariant locked in reports/society/2026-12-15-social-policy-architecture/README.md:
// - Struct compactness (RelationSlot=12B, BeliefSlot=16B, Task=32B, Pending=12B) & hot state budget;
// - Equal simulation of ALL human NPCs (no static plot-NPC ban);
// - RelationSlot tiered caps (16 ordinary / 32 hub), Pinned/ActiveDebt eviction protection, PlayerId unification, lazy decay;
// - BeliefSlot deduplication, toldCount <= 3, TTL expiry (3d everyday / 14d major), Traveler v2 migration (up to 4 beliefs);
// - 3-resource economy (gold, food_stock, goods_stock), dynamic supply-driven prices, merchant aff <= -50 hard refusal;
// - Paired protocol: Approach -> 2-option Respond [Accept, Decline] -> PairedActivity, simultaneous merge, JoinChat up to 4;
// - Universal DutyGroup staggered shifts, proportional pay, ShiftHandoff belief transfer;
// - Personality-gated Steal (honesty <= 2) + witness Belief(Theft);
// - Validated Patch API (Hero -> Diego -> Lester task chain, StaleSeq rejection, InsufficientResource rejection);
// - Snapshot / serialize v5 / deserialize bit-for-bit replay determinism & trace formatting.
#include "../game/societyduration.h"
#include "../game/societywork.h"
#include "society/core.h"
#include "society/journal.h"
#include "society/society.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_SOCIAL_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_SOCIAL_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_SOCIAL_HAS_ASAN 1
#endif
#if !defined(GOTHIC_SOCIAL_HAS_ASAN)
#  define GOTHIC_SOCIAL_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_SOCIAL_HAS_ASAN == 0);

#if !GOTHIC_SOCIAL_HAS_ASAN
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

#if !GOTHIC_SOCIAL_HAS_ASAN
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

int failures = 0;

void check(bool cond, const std::string& msg) {
  if(!cond) {
    std::printf("FAIL: %s\n",msg.c_str());
    ++failures;
    }
  }

// Synthetic 8-NPC town with innkeeper, merchant, farmer, 2 guards on a 24/7 post, 2 townsfolk (including a thief),
// and a plot leader (Hagen) — exercises every S6-a mechanic in milliseconds.
const char* SyntheticWorld = R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "SOCIAL_TEST.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000000001",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
    {"id": 0, "name": "WP_SQUARE",  "pos": [0.0, 0.0, 0.0],    "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 1, "name": "WP_TAVERN",  "pos": [600.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": "TAVERN"},
    {"id": 2, "name": "WP_GATE",    "pos": [-600.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 3, "name": "WP_BARRACKS","pos": [-900.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": "BARRACKS"},
    {"id": 4, "name": "WP_FIELD",   "pos": [0.0, 0.0, 800.0],  "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 5, "name": "FP_SMALLTALK_01", "pos": [100.0, 0.0, 0.0], "freepoint": true, "near_waypoint": 0, "room": null},
    {"id": 6, "name": "FP_CAMPFIRE_01",  "pos": [550.0, 0.0, 50.0], "freepoint": true, "near_waypoint": 1, "room": null}
  ],
  "rooms": [
    {"name": "BARRACKS", "owner_npc": null, "owner_guild": 2},
    {"name": "TAVERN",   "owner_npc": null, "owner_guild": null}
  ],
  "edges": [
    [0, 1, 600],
    [0, 2, 600],
    [0, 4, 800],
    [1, 0, 600],
    [2, 0, 600],
    [2, 3, 300],
    [3, 2, 300],
    [4, 0, 800]
  ],
  "objects": [
    {"id": 0, "vob": "BED_1", "scheme": "BEDHIGH", "focus": "", "pos": [-900.0,0.0,0.0], "waypoint": 3, "owner_npc": null, "owner_guild": null, "room": "BARRACKS", "container": false},
    {"id": 1, "vob": "BED_2", "scheme": "BEDHIGH", "focus": "", "pos": [600.0,0.0,0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false},
    {"id": 2, "vob": "BENCH_1","scheme": "BENCH",  "focus": "", "pos": [0.0,0.0,0.0],    "waypoint": 0, "owner_npc": null, "owner_guild": null, "room": null,       "container": false},
    {"id": 3, "vob": "STOVE_1","scheme": "STOVE",  "focus": "", "pos": [600.0,0.0,0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false}
  ],
  "npcs": [
    {"id": "VLK_400_CARDIF", "key": "VLK_400_CARDIF#0", "name": "Cardif", "guild": 3, "person": true, "start_waypoint": 1, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
    {"id": "VLK_409_ZURIS",  "key": "VLK_409_ZURIS#0",  "name": "Zuris",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "BAU_900_LOBART", "key": "BAU_900_LOBART#0", "name": "Lobart", "guild": 8, "person": true, "start_waypoint": 4, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [
       {"start": 480, "end": 960,  "state": "ZS_PICK_FP",  "waypoint": 4, "waypoint_name": "WP_FIELD"},
       {"start": 960, "end": 1380, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
       {"start": 1380,"end": 480,  "state": "ZS_GOTOBED",  "waypoint": 1, "waypoint_name": "WP_TAVERN"}
     ]},
    {"id": "MIL_301_GUARD_A","key": "MIL_301_GUARD_A#0","name": "Pablo",  "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "MIL_302_GUARD_B","key": "MIL_302_GUARD_B#0","name": "Mika",   "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "VLK_410_DIEGO",  "key": "VLK_410_DIEGO#0",  "name": "Diego",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "VLK_411_LESTER", "key": "VLK_411_LESTER#0", "name": "Lester", "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "PAL_200_HAGEN",  "key": "PAL_200_HAGEN#0",  "name": "Hagen",  "guild": 1, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]}
  ]
})JSON";

const char* SyntheticConfig = R"JSON({
  "format": "society-config",
  "version": 1,
  "needs": [
    {"id": "food",    "name": "food",    "empty_hours": 16, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": false},
    {"id": "sleep",   "name": "sleep",   "empty_hours": 20, "low": 0.35, "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "safety",  "name": "safety",  "empty_hours": 96, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": true},
    {"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 0.4, "awake_only": true},
    {"id": "work",    "name": "work",    "empty_hours": 14, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "leisure", "name": "leisure", "empty_hours": 24, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true}
  ],
  "states": [
    {"state": "ZS_GOTOBED",        "kind": "anchor", "asleep": false, "fill_hours": {}},
    {"state": "ZS_SLEEP",          "kind": "anchor", "asleep": true,  "fill_hours": {"sleep": 8}},
    {"state": "ZS_STAND_GUARDING", "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_PICK_FP",        "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_COOK_STOVE",     "kind": "anchor", "asleep": false, "fill_hours": {"work": 2, "food": 1}},
    {"state": "ZS_STAND_WP",       "kind": "free",   "asleep": false, "fill_hours": {}},
    {"state": "ZS_SMALLTALK",      "kind": "free",   "asleep": false, "fill_hours": {"social": 1}},
    {"state": "ZS_SIT_BENCH",      "kind": "free",   "asleep": false, "fill_hours": {"leisure": 3}},
    {"state": "ZS_SIT_CAMPFIRE",   "kind": "free",   "asleep": false, "fill_hours": {"social": 3, "leisure": 3}},
    {"state": "ZS_STAND_EATING",   "kind": "free",   "asleep": false, "fill_hours": {"food": 1}}
  ],
  "object_kinds": [
    {"kind": "bed",       "schemes": ["BEDHIGH"], "freepoints": [],              "state": "ZS_SLEEP",        "fill_hours": {"sleep": 8}, "capacity": 1, "minutes": 480},
    {"kind": "bench",     "schemes": ["BENCH"],   "freepoints": [],              "state": "ZS_SIT_BENCH",    "fill_hours": {"leisure": 3},"capacity": 1, "minutes": 60},
    {"kind": "stove",     "schemes": ["STOVE"],   "freepoints": [],              "state": "ZS_COOK_STOVE",   "fill_hours": {"work": 2, "food": 1}, "capacity": 2, "minutes": 60},
    {"kind": "smalltalk", "schemes": [],          "freepoints": ["FP_SMALLTALK"],"state": "ZS_SMALLTALK",    "fill_hours": {"social": 1},"capacity": 1, "minutes": 30},
    {"kind": "campfire",  "schemes": [],          "freepoints": ["FP_CAMPFIRE"], "state": "ZS_SIT_CAMPFIRE", "fill_hours": {"social": 3, "leisure": 3}, "capacity": 4, "minutes": 60}
  ],
  "decisions": {
    "menu": 32,
    "travel_limit_min": 60,
    "min_dwell_min": 10,
    "recheck_min": 30,
    "posts_release_for_needs": true,
    "post_states": ["ZS_STAND_GUARDING"],
    "no_needs_guilds": [59],
    "protected": null,
    "guild_names": {"GIL_PAL": 1, "GIL_MIL": 2, "GIL_VLK": 3, "GIL_BAU": 8},
    "teacher": {
      "n": 4, "m": 2,
      "weights": {"food": 1, "sleep": 1, "safety": 1, "social": 1, "work": 1, "leisure": 1},
      "horizon_min": 60, "travel_cost_per_min": 0.005, "inertia": 0.05, "temperature": 0.0, "top": 1
    }
  },
  "traits": {
    "cards": null,
    "scales": ["greed", "honesty", "courage", "talk", "pushy", "strangers"],
    "middle": 3,
    "noise": 0.0,
    "decay": [{"scale": "talk", "need": "social", "per_point": 0.15}]
  },
  "social": {
    "enabled": true,
    "off_duty_state": "ZS_STAND_WP",
    "talk_state": "ZS_SMALLTALK",
    "meal_state": "ZS_STAND_EATING",
    "merchant_ids": ["ZURIS"],
    "innkeeper_ids": ["CARDIF"],
    "food_states": ["PICK_FP"],
    "guild_roles": [
      {"guilds": [1, 2, 4, 5, 14], "role": "salaried", "duty": "guard"},
      {"guilds": [8], "role": "producer", "duty": "laborer"}
    ],
    "equal_simulation": true,
    "paired_social_only": true,
    "start_gold": 30,
    "start_food": 2,
    "base_meal_price": 6,
    "base_food_price": 8,
    "base_goods_price": 16,
    "default_shift_pay": 25,
    "shift_hours": 8,
    "chat_range_min": 15,
    "gossip_range_min": 30,
    "task_range_min": 60,
    "pair_cooldown_min": 60,
    "steal_cooldown_hours": 12,
    "gossip_ttl_days": 3,
    "major_ttl_days": 14,
    "merchant_refuse_aff": -50,
    "merchant_target_food": 20
  }
})JSON";

void runTo(Society::Sim& sim, Society::Time horizon) {
  Society::DecisionBatch batch;
  std::vector<Society::Choice> choices;
  while(Society::advanceToMenu(sim,batch,horizon)>0) {
    Society::teacher(sim,batch,choices);
    Society::act(sim,choices);
    }
  }

uint64_t splitMix64(uint64_t& state) noexcept {
  state += 0x9e3779b97f4a7c15ull;
  uint64_t z = state;
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
  return z ^ (z >> 31);
  }

bool sameOption(const Society::Option& a, const Society::Option& b) noexcept {
  return a.type==b.type && a.access==b.access && a.kind==b.kind && a.state==b.state &&
         a.point==b.point && a.object==b.object && a.use==b.use && a.travel==b.travel &&
         a.back==b.back && a.socialAction==b.socialAction && a.targetNpc==b.targetNpc &&
         a.payloadSlot==b.payloadSlot && a.goldDelta==b.goldDelta && a.foodDelta==b.foodDelta;
  }

std::string replaceFirstStr(std::string s, const std::string& from, const std::string& to) {
  const size_t pos = s.find(from);
  if(pos!=std::string::npos)
    s.replace(pos,from.size(),to);
  return s;
  }

std::string buildSparseWorldJson(size_t count, double spacingCm) {
  std::string out;
  out.reserve(count*320);
  out += "{\n"
         "  \"format\": \"society-world\",\n"
         "  \"version\": 3,\n"
         "  \"world\": \"SPARSE_TEST.ZEN\",\n"
         "  \"data_fingerprint\": \"0000000000000000000000000000000000000000000000000000000000000002\",\n"
         "  \"engine_commit\": \"test\",\n"
         "  \"start\": {\"day\": 0, \"minute\": 480},\n"
         "  \"clock\": {\"game_seconds_per_real_second\": 14.5},\n"
         "  \"movement\": {\"walk_cm_per_s\": 115.0, \"run_cm_per_s\": 345.0, \"source\": \"synthetic\"},\n"
         "  \"waypoints\": [\n";
  for(size_t i=0; i<count; ++i) {
    out += "    {\"id\": " + std::to_string(i) + ", \"name\": \"WP_" + std::to_string(i) +
           "\", \"pos\": [" + std::to_string(double(i)*spacingCm) + ", 0.0, 0.0], "
           "\"freepoint\": false, \"near_waypoint\": null, \"room\": null}";
    out += (i+1<count) ? ",\n" : "\n";
    }
  out += "  ],\n  \"rooms\": [],\n  \"edges\": [\n";
  const int dist = int(spacingCm);
  for(size_t i=0; i+1<count; ++i) {
    out += "    [" + std::to_string(i) + ", " + std::to_string(i+1) + ", " + std::to_string(dist) + "],\n"
           "    [" + std::to_string(i+1) + ", " + std::to_string(i) + ", " + std::to_string(dist) + "]";
    out += (i+2<count) ? ",\n" : "\n";
    }
  out += "  ],\n"
         "  \"objects\": [\n"
         "    {\"id\": 0, \"vob\": \"BENCH_0\", \"scheme\": \"BENCH\", \"focus\": \"\", \"pos\": [0.0, 0.0, 0.0], "
         "\"waypoint\": 0, \"owner_npc\": null, \"owner_guild\": null, \"room\": null, \"container\": false}\n"
         "  ],\n"
         "  \"npcs\": [\n";
  for(size_t i=0; i<count; ++i) {
    out += "    {\"id\": \"VLK_S_" + std::to_string(i) + "\", \"key\": \"VLK_S_" + std::to_string(i) +
           "#0\", \"name\": \"N" + std::to_string(i) + "\", \"guild\": 3, \"person\": true, "
           "\"start_waypoint\": " + std::to_string(i) + ", \"start_aistate\": null, \"walk_cm_per_s\": 115.0, "
           "\"mm_schedule\": null, \"routine\": [{\"start\": 0, \"end\": 0, \"state\": \"ZS_STAND_WP\", "
           "\"waypoint\": " + std::to_string(i) + ", \"waypoint_name\": \"WP_" + std::to_string(i) + "\"}]}";
    out += (i+1<count) ? ",\n" : "\n";
    }
  out += "  ]\n}\n";
  return out;
  }

void testLazyRelPoolAndValidation(const Society::SimConfig& cfg) {
  std::string sparseCfg = SyntheticConfig;
  sparseCfg = replaceFirstStr(sparseCfg,
                              R"({"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 0.4, "awake_only": true})",
                              R"({"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 1.0, "awake_only": true})");
  sparseCfg = replaceFirstStr(sparseCfg, R"("chat_range_min": 15,)", R"("chat_range_min": 5,)");

  auto wSparse = Society::parseWorld(buildSparseWorldJson(128,4000.0),sparseCfg);
  wSparse.exportHash = 0xCAFEBABE12345678ull;
  auto simSparse = Society::makeSim(wSparse,cfg);

  check(simSparse.s.social.relPool.empty(),"128-NPC unacquainted world must start with empty relPool");
  for(uint32_t i=0; i<128u; ++i)
    check(simSparse.s.social.relOffset[i]==0 && simSparse.s.social.relCount[i]==0 && simSparse.s.social.relCap[i]==0,
          "unacquainted resident must have 0 relOffset/relCount/relCap");

  runTo(simSparse,wSparse.startTime()+1);
  Society::drainEvents(simSparse);
  check(simSparse.s.social.relPool.empty(),"128-NPC sparse world must keep relPool empty with no interactions");

  const std::string emptyCkpt = Society::serialize(simSparse);
  auto simRoundTrip = Society::makeSim(wSparse,cfg);
  Society::deserialize(simRoundTrip,emptyCkpt);
  check(simRoundTrip.s.social.relPool.empty(),"serialize/deserialize round-trip must preserve empty relPool");
  for(uint32_t i=0; i<128u; ++i)
    check(simRoundTrip.s.social.relOffset[i]==0 && simRoundTrip.s.social.relCount[i]==0 &&
          simRoundTrip.s.social.relCap[i]==0,"round-trip unacquainted relOffset/relCount/relCap must remain 0");

  // Imported 0-relation guest must allocate 0 slots in relPool.
  const auto trav0 = Society::exportTraveler(simSparse,10,9100);
  const uint32_t g0 = Society::importTraveler(simSparse,trav0,10,10);
  check(simSparse.s.social.relCap[g0]==0 && simSparse.s.social.relCount[g0]==0 &&
        simSparse.s.social.relOffset[g0]==0 && simSparse.s.social.relPool.empty(),
        "imported 0-relation guest must have relCap == 0 and keep relPool empty");

  // Non-person and no-needs native NPC guard in upsertRelation.
  std::string guardWorldJson = buildSparseWorldJson(3,4000.0);
  guardWorldJson = replaceFirstStr(guardWorldJson,
                                   R"("id": "VLK_S_1", "key": "VLK_S_1#0", "name": "N1", "guild": 3, "person": true)",
                                   R"("id": "VLK_S_1", "key": "VLK_S_1#0", "name": "N1", "guild": 3, "person": false)");
  guardWorldJson = replaceFirstStr(guardWorldJson,
                                   R"("id": "VLK_S_2", "key": "VLK_S_2#0", "name": "N2", "guild": 3, "person": true)",
                                   R"("id": "VLK_S_2", "key": "VLK_S_2#0", "name": "N2", "guild": 59, "person": true)");
  auto wGuard = Society::parseWorld(guardWorldJson,sparseCfg);
  auto simGuard = Society::makeSim(wGuard,cfg);
  Society::upsertRelation(simGuard,1,0,50,10,10,0);
  Society::upsertRelation(simGuard,2,0,50,10,10,0);
  check(simGuard.s.social.relPool.empty() &&
        simGuard.s.social.relCap[1]==0 && simGuard.s.social.relCount[1]==0 &&
        simGuard.s.social.relCap[2]==0 && simGuard.s.social.relCount[2]==0 &&
        Society::findRelation(simGuard,1,0)==nullptr && Society::findRelation(simGuard,2,0)==nullptr,
        "upsertRelation must ignore non-person and no-needs native NPCs");

  // relFree bucket reuse & zero-reset on 4 -> 8 -> 16 growth + deserialize() relFree reconstruction.
  auto simReuse = Society::makeSim(wSparse,cfg);
  runTo(simReuse,wSparse.startTime()+1);
  Society::drainEvents(simReuse);
  for(uint32_t k=0; k<4u; ++k)
    Society::upsertRelation(simReuse,0,1000u+k,20,+5,+5,0);
  check(simReuse.s.social.relOffset[0]==0 && simReuse.s.social.relCount[0]==4 &&
        simReuse.s.social.relCap[0]==4 && simReuse.s.social.relPool.size()==4,
        "first 4 relations must allocate a 4-slot bucket at offset 0");

  Society::upsertRelation(simReuse,0,1004u,20,+5,+5,0); // 4 -> 8
  check(simReuse.s.social.relOffset[0]==4 && simReuse.s.social.relCount[0]==5 &&
        simReuse.s.social.relCap[0]==8 && simReuse.s.social.relPool.size()==12,
        "5th relation must grow 4 -> 8 at offset 4");
  bool zeroReset4 = true;
  for(size_t s=0; s<4; ++s) {
    const auto& r = simReuse.s.social.relPool[s];
    if(r.otherId!=Society::NoNpc || r.fam!=0 || r.aff!=0 || r.trust!=128 ||
       r.roleBits!=0 || r.debt!=0 || r.lastDay!=0)
      zeroReset4 = false;
    }
  check(zeroReset4 && simReuse.s.social.relFree[0].size()==1 && simReuse.s.social.relFree[0][0]==0u,
        "4 -> 8 growth must zero-reset freed 4-slot block and push offset 0 to relFree[0]");

  for(uint32_t k=5u; k<=8u; ++k)
    Society::upsertRelation(simReuse,0,1000u+k,20,+5,+5,0); // 8 -> 16 on k==8
  check(simReuse.s.social.relOffset[0]==12 && simReuse.s.social.relCount[0]==9 &&
        simReuse.s.social.relCap[0]==16 && simReuse.s.social.relPool.size()==28,
        "9th relation must grow 8 -> 16 at offset 12");
  bool zeroReset8 = true;
  for(size_t s=4; s<12; ++s) {
    const auto& r = simReuse.s.social.relPool[s];
    if(r.otherId!=Society::NoNpc || r.fam!=0 || r.aff!=0 || r.trust!=128 ||
       r.roleBits!=0 || r.debt!=0 || r.lastDay!=0)
      zeroReset8 = false;
    }
  check(zeroReset8 && simReuse.s.social.relFree[1].size()==1 && simReuse.s.social.relFree[1][0]==4u,
        "8 -> 16 growth must zero-reset freed 8-slot block and push offset 4 to relFree[1]");

  // Serialize with freed [0..4) and [4..12) gaps, deserialize, and verify relFree reconstruction & reuse.
  Society::drainEvents(simReuse);
  const std::string gapCkpt = Society::serialize(simReuse);
  auto simGapDes = Society::makeSim(wSparse,cfg);
  Society::deserialize(simGapDes,gapCkpt);
  check(simGapDes.s.social.relPool.size()==28 &&
        simGapDes.s.social.relFree[1]==std::vector<uint32_t>({0u}) &&
        simGapDes.s.social.relFree[0]==std::vector<uint32_t>({8u}),
        "deserialize() must greedily reconstruct [0..12) gap into relFree[1]={0} (cap 8) and relFree[0]={8} (cap 4)");

  // Verify relFree reuse on live simReuse (0 -> 4 -> 0).
  for(uint32_t k=0; k<4u; ++k)
    Society::upsertRelation(simReuse,1,2000u+k,15,+4,+4,0);
  check(simReuse.s.social.relOffset[1]==0 && simReuse.s.social.relCap[1]==4 &&
        simReuse.s.social.relPool.size()==28,
        "simReuse NPC 1 must reuse freed 4-slot block at offset 0 without growing relPool");
  Society::upsertRelation(simReuse,1,2004u,15,+4,+4,0); // 4 -> 8 reusing offset 4
  check(simReuse.s.social.relOffset[1]==4 && simReuse.s.social.relCap[1]==8 &&
        simReuse.s.social.relPool.size()==28,
        "simReuse NPC 1 growing 4 -> 8 must reuse freed 8-slot block at offset 4 without growing relPool");
  Society::upsertRelation(simReuse,2,3000u,15,+4,+4,0); // reuses [0..4) freed by NPC 1
  check(simReuse.s.social.relOffset[2]==0 && simReuse.s.social.relCap[2]==4 &&
        simReuse.s.social.relPool.size()==28,
        "simReuse NPC 2 must reuse 4-slot block at offset 0 without growing relPool");

  // Verify relFree reuse on deserialized simGapDes (8 -> 0 -> 8).
  for(uint32_t k=0; k<4u; ++k)
    Society::upsertRelation(simGapDes,1,2000u+k,15,+4,+4,0);
  check(simGapDes.s.social.relOffset[1]==8 && simGapDes.s.social.relCap[1]==4 &&
        simGapDes.s.social.relPool.size()==28,
        "simGapDes NPC 1 must reuse reconstructed 4-slot block at offset 8 without growing relPool");
  Society::upsertRelation(simGapDes,1,2004u,15,+4,+4,0); // 4 -> 8 reusing offset 0, frees offset 8
  check(simGapDes.s.social.relOffset[1]==0 && simGapDes.s.social.relCap[1]==8 &&
        simGapDes.s.social.relPool.size()==28,
        "simGapDes NPC 1 growing 4 -> 8 must reuse reconstructed 8-slot block at offset 0 without growing relPool");
  Society::upsertRelation(simGapDes,2,3000u,15,+4,+4,0); // reuses [8..12) freed by NPC 1
  check(simGapDes.s.social.relOffset[2]==8 && simGapDes.s.social.relCap[2]==4 &&
        simGapDes.s.social.relPool.size()==28,
        "simGapDes NPC 2 must reuse 4-slot block at offset 8 without growing relPool");

  // validateSocial hardening: overlap, non-power-of-2 cap, nonzero offset with 0 cap, cap > relationMaxCap.
  const auto expectInvalidCkpt = [&](auto mutator, const std::string& msg) {
    auto bad = simReuse;
    Society::drainEvents(bad);
    mutator(bad);
    const std::string bytes = Society::serialize(bad);
    auto dst = Society::makeSim(wSparse,cfg);
    bool rejected = false;
    try {
      Society::deserialize(dst,bytes);
      }
    catch(const std::invalid_argument&) {
      rejected = true;
      }
    check(rejected,msg);
    };
  expectInvalidCkpt([](Society::Sim& b) {
    b.s.social.relOffset[3] = b.s.social.relOffset[1];
    b.s.social.relCap[3]    = 4;
    b.s.social.relCount[3]  = 1;
    },"validateSocial must reject overlapping relation buckets");
  expectInvalidCkpt([](Society::Sim& b) {
    b.s.social.relCap[1]   = 6;
    b.s.social.relCount[1] = 1;
    },"validateSocial must reject non-power-of-2 relCap");
  expectInvalidCkpt([](Society::Sim& b) {
    b.s.social.relCap[3]    = 0;
    b.s.social.relCount[3]  = 0;
    b.s.social.relOffset[3] = 4;
    },"validateSocial must reject nonzero relOffset when relCap == 0");
  expectInvalidCkpt([](Society::Sim& b) {
    b.s.social.relPool.resize(60,Society::RelationSlot{});
    b.s.social.relOffset[1] = 28;
    b.s.social.relCap[1]    = 32;
    b.s.social.relCount[1]  = 1;
    },"validateSocial must reject relCap exceeding relationMaxCap");
  }

void testFlatMapAndSimCopy(const Society::SimConfig& cfg) {
  if(kCanCountAllocs) {
    uint64_t allocs = 0, bytes = 0;
    bool emptyOk = false;
    {
      ScopedAllocCounter counter(allocs,bytes);
      Society::FlatMap<uint32_t,int32_t> fmEmpty32;
      Society::FlatMap<uint64_t,Society::SimTime> fmEmpty64;
      emptyOk = fmEmpty32.empty() && fmEmpty64.empty() &&
                fmEmpty32.find(0)==fmEmpty32.end() && !fmEmpty32.contains(42) &&
                fmEmpty32.count(7)==0 && fmEmpty32.erase(0)==0 &&
                fmEmpty64.erase(0)==0 && fmEmpty32==fmEmpty32;
    }
    check(emptyOk && allocs==0 && bytes==0,"empty FlatMap must allocate 0 heap bytes");
    }

  // Differential fuzz vs std::unordered_map on FlatMap<uint32_t, int32_t>.
  {
    Society::FlatMap<uint32_t,int32_t> fm;
    std::unordered_map<uint32_t,int32_t> ref;
    uint64_t rng = 0x9E3779B97F4A7C15ULL;
    const uint32_t specialKeys[] = {0u, 1u, 15u, 16u, 31u, 32u, 0x80000000u, 0xFFFFFFFFu};
    const auto pickKey = [&]() -> uint32_t {
      const uint64_t r = splitMix64(rng);
      if((r & 7u)==0u)
        return specialKeys[(r>>3) & 7u];
      return uint32_t((r>>8) % 256u);
      };

    // Explicitly verify literal 0 key erase without iterator ambiguity.
    fm[0] = 123;
    ref[0] = 123;
    check(fm.erase(0)==1 && ref.erase(0)==1 && !fm.contains(0),"FlatMap::erase(0) must erase key 0 unambiguously");

    for(int step=0; step<6000; ++step) {
      const uint32_t key = pickKey();
      const uint64_t op = splitMix64(rng) % 10u;
      const int32_t val = int32_t((splitMix64(rng) % 20001u)) - 10000;
      if(op<=1u) {
        fm[key] = val;
        ref[key] = val;
        } else if(op==2u) {
        const auto [itF,insF] = fm.try_emplace(key,val);
        const auto [itR,insR] = ref.try_emplace(key,val);
        check(insF==insR && itF->first==itR->first && itF->second==itR->second,
              "FlatMap try_emplace mismatch");
        } else if(op==3u) {
        const auto [itF,insF] = fm.emplace(key,val);
        const auto [itR,insR] = ref.emplace(key,val);
        check(insF==insR && itF->first==itR->first && itF->second==itR->second,
              "FlatMap emplace mismatch");
        } else if(op==4u) {
        const size_t eF = fm.erase(key);
        const size_t eR = ref.erase(key);
        check(eF==eR,"FlatMap erase(key) count mismatch");
        } else if(op==5u) {
        const auto itF = fm.find(key);
        const auto itR = ref.find(key);
        check((itF==fm.end())==(itR==ref.end()),"FlatMap find presence mismatch");
        if(itF!=fm.end())
          check(itF->second==itR->second,"FlatMap find value mismatch");
        check(fm.count(key)==ref.count(key) && fm.contains(key)==(ref.count(key)!=0),
              "FlatMap count/contains mismatch");
        } else if(op==6u) {
        bool threwF = false, threwR = false;
        int32_t vF = 0, vR = 0;
        try { vF = fm.at(key); } catch(const std::out_of_range&) { threwF = true; }
        try { vR = ref.at(key); } catch(const std::out_of_range&) { threwR = true; }
        check(threwF==threwR && (threwF || vF==vR),"FlatMap at() mismatch");
        } else if(op==7u) {
        // Conditional erase(iterator) pruning loop: must visit every element exactly once.
        std::unordered_map<uint32_t,int> visited;
        const size_t beforeSz = fm.size();
        for(auto it = fm.begin(); it != fm.end(); ) {
          ++visited[it->first];
          if((it->second & 1)!=0) {
            ref.erase(it->first);
            it = fm.erase(it);
            } else {
            ++it;
            }
          }
        check(visited.size()==beforeSz,"FlatMap erase(it) loop missed elements");
        for(const auto& [vk, vc] : visited)
          check(vc==1,"FlatMap erase(it) loop double-visited an element");
        } else if(op==8u) {
        // Copy isolation & order-independent operator==.
        Society::FlatMap<uint32_t,int32_t> copyConstructed(fm);
        Society::FlatMap<uint32_t,int32_t> copyAssigned;
        copyAssigned.reserve(64);
        for(const auto& [rk, rv] : ref)
          copyAssigned.emplace(rk,rv);
        check(copyConstructed==fm && copyAssigned==fm,
              "FlatMap operator== must be order- and capacity-independent");
        copyConstructed[999999u] = 42;
        check(!(copyConstructed==fm) && !fm.contains(999999u),
              "FlatMap copy must stay isolated from source");
        } else {
        if(!fm.empty()) {
          const ptrdiff_t stepIdx = ptrdiff_t(splitMix64(rng) % fm.size());
          auto it = fm.begin() + stepIdx;
          const uint32_t kDel = it->first;
          ref.erase(kDel);
          fm.erase(it);
          }
        }
      check(fm.size()==ref.size(),"FlatMap size mismatch vs std::unordered_map");
      if((step % 250)==0) {
        for(const auto& [rk, rv] : ref) {
          const auto itF = fm.find(rk);
          check(itF!=fm.end() && itF->second==rv,"FlatMap full invariant check mismatch");
          }
        }
      }
    }

  // Differential fuzz vs std::unordered_map on FlatMap<uint64_t, SimTime>.
  {
    Society::FlatMap<uint64_t,Society::SimTime> fm64;
    std::unordered_map<uint64_t,Society::SimTime> ref64;
    uint64_t rng = 0x123456789ABCDEF0ULL;
    for(int step=0; step<5500; ++step) {
      const uint64_t r = splitMix64(rng);
      const uint64_t key = (r & 15u)==0u ? 0ull :
                           (r & 15u)==1u ? 0xFFFFFFFFFFFFFFFFull :
                           ((r & 63u) | ((r & 0xF00u)<<24));
      const Society::SimTime val = Society::SimTime((splitMix64(rng) % 100000u));
      const uint64_t op = splitMix64(rng) % 5u;
      if(op==0u) {
        fm64[key] = val;
        ref64[key] = val;
        } else if(op==1u) {
        fm64.try_emplace(key,val);
        ref64.try_emplace(key,val);
        } else if(op==2u) {
        check(fm64.erase(key)==ref64.erase(key),"FlatMap<uint64_t> erase mismatch");
        } else if(op==3u) {
        for(auto it = fm64.begin(); it != fm64.end(); ) {
          if((it->first & 3u)==0u) {
            ref64.erase(it->first);
            it = fm64.erase(it);
            } else {
            ++it;
            }
          }
        } else {
        check(fm64.contains(key)==(ref64.count(key)!=0),"FlatMap<uint64_t> contains mismatch");
        }
      check(fm64.size()==ref64.size(),"FlatMap<uint64_t> size mismatch");
      }
    check(fm64.erase(0)==ref64.erase(0),"FlatMap<uint64_t>::erase(0) mismatch");
  }

  // 256-NPC sparse-population Society::Sim copy parity & telemetry.
  {
    std::string sparseCfg = SyntheticConfig;
    sparseCfg = replaceFirstStr(sparseCfg,
                                R"({"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 0.4, "awake_only": true})",
                                R"({"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 1.0, "awake_only": true})");
    sparseCfg = replaceFirstStr(sparseCfg, R"("chat_range_min": 15,)", R"("chat_range_min": 5,)");
    const auto w256 = Society::parseWorld(buildSparseWorldJson(256,4000.0),sparseCfg);
    auto sim256 = Society::makeSim(w256,cfg);
    runTo(sim256,w256.startTime()+1);
    Society::drainEvents(sim256);

    const auto t0 = std::chrono::steady_clock::now();
    Society::Sim copy256 = sim256;
    const auto t1 = std::chrono::steady_clock::now();
    const double copyUs = std::chrono::duration<double,std::micro>(t1-t0).count();

    check(copy256.s.social.relPool.empty() && sim256.s.social.relPool.empty(),
          "256-NPC sparse Sim and copy must keep relPool empty");
    check(copy256.s.social.gold==sim256.s.social.gold &&
          copy256.s.social.relCap==sim256.s.social.relCap &&
          copy256.s.social.proposals==sim256.s.social.proposals &&
          copy256.s.social.pairCooldowns==sim256.s.social.pairCooldowns &&
          copy256.s.social.merchantFood==sim256.s.social.merchantFood,
          "256-NPC Sim copy must preserve exact SocialState");
    std::printf("256-NPC sparse Sim: relPool_slots=%zu sizeof_SocialState=%zu copy_us=%.1f\n",
                sim256.s.social.relPool.size(),sizeof(Society::SocialState),copyUs);
  }
  }

void testBfsAndCandStamp(const Society::SimConfig& cfg) {
  // 512-waypoint connected 32x16 grid graph.
  constexpr uint32_t kRows = 16;
  constexpr uint32_t kCols = 32;
  constexpr uint32_t kPts  = kRows * kCols; // 512

  auto buildGridWorld = [&](const std::vector<std::pair<uint32_t,bool>>& npcPlacements) {
    std::string out;
    out.reserve(128*1024);
    out += "{\n"
           "  \"format\": \"society-world\",\n"
           "  \"version\": 3,\n"
           "  \"world\": \"BFS512_TEST.ZEN\",\n"
           "  \"data_fingerprint\": \"0000000000000000000000000000000000000000000000000000000000000003\",\n"
           "  \"engine_commit\": \"test\",\n"
           "  \"start\": {\"day\": 0, \"minute\": 480},\n"
           "  \"clock\": {\"game_seconds_per_real_second\": 14.5},\n"
           "  \"movement\": {\"walk_cm_per_s\": 115.0, \"run_cm_per_s\": 345.0, \"source\": \"synthetic\"},\n"
           "  \"waypoints\": [\n";
    for(uint32_t r=0; r<kRows; ++r) {
      for(uint32_t c=0; c<kCols; ++c) {
        const uint32_t id = r*kCols + c;
        out += "    {\"id\": " + std::to_string(id) + ", \"name\": \"WP_" + std::to_string(id) +
               "\", \"pos\": [" + std::to_string(double(c)*500.0) + ", 0.0, " + std::to_string(double(r)*500.0) +
               "], \"freepoint\": false, \"near_waypoint\": null, \"room\": null}";
        out += (id+1<kPts) ? ",\n" : "\n";
        }
      }
    out += "  ],\n  \"rooms\": [],\n  \"edges\": [\n";
    bool firstEdge = true;
    const auto addEdge = [&](uint32_t a, uint32_t b) {
      if(!firstEdge) out += ",\n";
      firstEdge = false;
      out += "    [" + std::to_string(a) + ", " + std::to_string(b) + ", 500]";
      };
    for(uint32_t r=0; r<kRows; ++r) {
      for(uint32_t c=0; c<kCols; ++c) {
        const uint32_t id = r*kCols + c;
        if(r>0)       addEdge(id,id-kCols);
        if(c>0)       addEdge(id,id-1);
        if(c+1<kCols) addEdge(id,id+1);
        if(r+1<kRows) addEdge(id,id+kCols);
        }
      }
    out += "\n  ],\n"
           "  \"objects\": [\n"
           "    {\"id\": 0, \"vob\": \"BENCH_0\", \"scheme\": \"BENCH\", \"focus\": \"\", \"pos\": [0.0, 0.0, 0.0], "
           "\"waypoint\": 0, \"owner_npc\": null, \"owner_guild\": null, \"room\": null, \"container\": false}\n"
           "  ],\n"
           "  \"npcs\": [\n";
    for(size_t i=0; i<npcPlacements.size(); ++i) {
      const uint32_t wp = npcPlacements[i].first;
      const bool isShop = npcPlacements[i].second;
      const std::string pfx = isShop ? "SHOP_" : "VLK_B_";
      out += "    {\"id\": \"" + pfx + std::to_string(i) + "\", \"key\": \"" + pfx + std::to_string(i) +
             "#0\", \"name\": \"" + pfx + std::to_string(i) + "\", \"guild\": 3, \"person\": true, "
             "\"start_waypoint\": " + std::to_string(wp) + ", \"start_aistate\": null, \"walk_cm_per_s\": 115.0, "
             "\"mm_schedule\": null, \"routine\": [{\"start\": 0, \"end\": 0, \"state\": \"ZS_STAND_WP\", "
             "\"waypoint\": " + std::to_string(wp) + ", \"waypoint_name\": \"WP_" + std::to_string(wp) + "\"}]}";
      out += (i+1<npcPlacements.size()) ? ",\n" : "\n";
      }
    out += "  ]\n}\n";
    return out;
    };

  std::string bfsCfg = SyntheticConfig;
  bfsCfg = replaceFirstStr(bfsCfg,R"("travel_limit_min": 60,)",R"("travel_limit_min": 240,)");
  bfsCfg = replaceFirstStr(bfsCfg,R"("merchant_ids": ["ZURIS"],)",R"("merchant_ids": ["SHOP_"],)");
  bfsCfg = replaceFirstStr(bfsCfg,R"("chat_range_min": 15,)",R"("chat_range_min": 240,)");
  bfsCfg = replaceFirstStr(bfsCfg,R"("gossip_range_min": 30,)",R"("gossip_range_min": 240,)");

  // Independent O(qt^2) BFS/dedup oracle producing the exact expected candidate NPC list.
  const auto runOracleCands = [](const Society::Sim& sim, uint32_t npc, uint32_t origin) {
    const auto& w = *sim.world;
    const auto& ss = sim.s.social;
    std::vector<uint32_t> cands;
    const auto activeHuman = [&](uint32_t id) {
      return id<ss.gold.size() && (sim.s.flags[id] & (Society::Dead | Society::Absent))==0 &&
             Society::npcPerson(sim,id) && (id<w.npcs.size() ? w.npcNeeds[id]!=0 : (sim.s.guests[id-w.npcs.size()].flags & Society::Guest::HasNeeds)!=0);
      };
    const auto addCand = [&](uint32_t other) {
      if(other==npc || other>=ss.gold.size() || !activeHuman(other))
        return;
      if(std::find(cands.begin(),cands.end(),other)==cands.end())
        cands.push_back(other);
      };
    const uint32_t rOff = ss.relOffset[npc];
    for(uint8_t i=0; i<ss.relCount[npc]; ++i) {
      const uint32_t oid = ss.relPool[rOff+i].otherId;
      uint32_t slot = Society::NoNpc;
      if(oid>=sim.config.residentOffset && oid-sim.config.residentOffset<w.npcs.size())
        slot = oid-sim.config.residentOffset;
      if(slot<ss.gold.size())
        addCand(slot);
      }
    const uint32_t originG = w.points.graph[origin];
    auto scanG = [&](uint32_t g) {
      ss.forEachAtPoint(g,[&](uint32_t p) {
        if(cands.size()>=48)
          return false;
        addCand(p);
        return true;
        });
      };
    scanG(originG);
    for(uint32_t e=w.edgeBegin[originG]; e<w.edgeBegin[originG+1] && cands.size()<48; ++e)
      scanG(w.edgeTo[e]);
    size_t merchFound = 0;
    for(uint32_t c:cands) {
      const auto role = Society::SocialRole(ss.socialRole[c]);
      if(role==Society::SocialRole::Merchant || role==Society::SocialRole::Innkeeper)
        ++merchFound;
      }
    if((merchFound<4 || true) && originG<ss.atPointHead.size()) {
      uint32_t q[512];
      size_t qh = 0, qt = 0, visited = 0;
      q[qt++] = originG;
      const size_t budget = 512u;
      while(qh<qt && visited<budget) {
        const uint32_t g = q[qh++];
        for(uint32_t e=w.edgeBegin[g]; e<w.edgeBegin[g+1] && qt<budget && visited<budget; ++e) {
          const uint32_t nb = w.edgeTo[e];
          bool seen = false;
          for(size_t k=0; k<qt; ++k)
            if(q[k]==nb) { seen = true; break; }
          if(!seen) {
            q[qt++] = nb;
            ss.forEachAtPoint(nb,[&](uint32_t p) {
              if(++visited>budget)
                return false;
              const auto role = Society::SocialRole(ss.socialRole[p]);
              if(role==Society::SocialRole::Merchant || role==Society::SocialRole::Innkeeper) {
                const size_t before = cands.size();
                addCand(p);
                if(cands.size()>before) ++merchFound;
                } else if(cands.size()<48) {
                addCand(p);
                }
              return true;
              });
            }
          }
        }
      }
    std::sort(cands.begin(),cands.end());
    return cands;
    };

  // Subcase A: 10 NPCs scattered across >2 hops on the 512-waypoint graph (verifies full candNpcs set & sort order).
  {
    const std::vector<std::pair<uint32_t,bool>> sparse10 = {
      {0u, false}, {4u, false}, {35u, true}, {70u, false}, {102u, true},
      {150u, false}, {210u, false}, {280u, false}, {360u, false}, {490u, false}
      };
    const auto w10 = Society::parseWorld(buildGridWorld(sparse10),bfsCfg);
    auto sim10 = Society::makeSim(w10,cfg);
    // NPC 0 has social critical (0.05 -> budget=512) and one distant relation to NPC 9 (at wp 490).
    const size_t socIdx = Society::detail::cachedNeedIndex(w10,w10.socialIdx.needSocial,"social");
    sim10.s.needLevel[0*Society::needCount(w10)+socIdx] = 0.05;
    sim10.s.social.foodStock[0] = 4;
    Society::upsertRelation(sim10,0,Society::detail::residentIdOf(sim10,9),50,+10,+10,0);

    const auto expectedCands = runOracleCands(sim10,0,0);
    check(expectedCands.size()==9u,"10-NPC 512-waypoint BFS must discover all 9 other NPCs");

    Society::DecisionBatch b;
    b.stride = w10.config.decisions.menu;
    b.npc.push_back(0);
    b.cause.push_back(Society::CauseStart);
    b.count.push_back(1);
    b.menu.resize(b.stride);
    b.mask.resize(b.stride,0);
    b.mask[0] = 1;
    size_t cnt = 1;
    Society::detail::appendSocialOptions(sim10,0,b,0,cnt,0,0,false);

    std::vector<uint32_t> chatTargets, shopTargets;
    for(size_t j=1; j<cnt; ++j) {
      if(!b.mask[j]) continue;
      const auto& o = b.menu[j];
      if(o.type==Society::OptionType::Social && o.socialAction==Society::SocialAction::Chat)
        chatTargets.push_back(o.targetNpc);
      if(o.type==Society::OptionType::Social && o.socialAction==Society::SocialAction::TradeBuyMeal)
        shopTargets.push_back(o.targetNpc);
      }
    std::vector<uint32_t> expectedChats(expectedCands.begin(),expectedCands.begin()+8);
    check(chatTargets==expectedChats,"512-waypoint BFS Chat targets must match O(qt^2) oracle in sorted order");
    check(shopTargets==std::vector<uint32_t>({2u,4u}),"512-waypoint BFS must find >2-hop merchants 2 and 4");
  }

  // Subcase B: 60 NPCs on 512-waypoint graph (48-candidate cap, budget=512, + pre-warmed 0-alloc steady state).
  {
    std::vector<std::pair<uint32_t,bool>> dense60;
    dense60.push_back({0u,false});
    for(uint32_t i=1; i<60u; ++i) {
      const uint32_t wp = (i * 8u + 3u) % kPts;
      const bool isShop = (i==15u || i==29u || i==43u || i==57u);
      dense60.push_back({wp,isShop});
      }
    const auto w60 = Society::parseWorld(buildGridWorld(dense60),bfsCfg);
    auto sim60 = Society::makeSim(w60,cfg);
    const size_t socIdx = Society::detail::cachedNeedIndex(w60,w60.socialIdx.needSocial,"social");
    sim60.s.needLevel[0*Society::needCount(w60)+socIdx] = 0.05;
    sim60.s.social.foodStock[0] = 4;
    Society::upsertRelation(sim60,0,Society::detail::residentIdOf(sim60,58),50,+10,+10,0);
    Society::upsertRelation(sim60,0,Society::detail::residentIdOf(sim60,59),50,+10,+10,0);

    const auto expectedCands = runOracleCands(sim60,0,0);
    check(expectedCands.size()>=48u,"60-NPC 512-waypoint BFS must saturate the 48-candidate cap");

    // Pre-warm Nearby::Index, Paths::length, DecisionBatch, and thread_local scratch buffers.
    (void)sim60.nearbyIndexAt(0);
    for(uint32_t pt=0; pt<kPts; ++pt)
      (void)sim60.pathLength(0,pt);

    Society::DecisionBatch bWarm;
    bWarm.stride = w60.config.decisions.menu;
    bWarm.npc.push_back(0);
    bWarm.cause.push_back(Society::CauseStart);
    bWarm.count.push_back(1);
    bWarm.menu.resize(bWarm.stride);
    bWarm.mask.resize(bWarm.stride,0);
    bWarm.mask[0] = 1;
    size_t cntWarm = 1;
    Society::detail::appendSocialOptions(sim60,0,bWarm,0,cntWarm,0,0,false);

    std::vector<uint32_t> chatTargets, shopTargets;
    for(size_t j=1; j<cntWarm; ++j) {
      if(!bWarm.mask[j]) continue;
      const auto& o = bWarm.menu[j];
      if(o.type==Society::OptionType::Social && o.socialAction==Society::SocialAction::Chat)
        chatTargets.push_back(o.targetNpc);
      if(o.type==Society::OptionType::Social && o.socialAction==Society::SocialAction::TradeBuyMeal)
        shopTargets.push_back(o.targetNpc);
      }
    std::vector<uint32_t> expectedChats(expectedCands.begin(),expectedCands.begin()+8);
    std::vector<uint32_t> expectedShops;
    for(uint32_t c:expectedCands)
      if(Society::SocialRole(sim60.s.social.socialRole[c])==Society::SocialRole::Merchant)
        expectedShops.push_back(c);
    if(expectedShops.size()>4u)
      expectedShops.resize(4u);
    check(chatTargets==expectedChats,"60-NPC 512-waypoint BFS Chat targets must match O(qt^2) oracle");
    check(shopTargets==expectedShops,"60-NPC 512-waypoint BFS merchant targets must match O(qt^2) oracle");

    // Pre-warmed steady-state 0-alloc check.
    uint64_t allocs = 0, bytes = 0;
    size_t cntZero = 1;
    {
      ScopedAllocCounter counter(allocs,bytes);
      bWarm.mask[0] = 1;
      Society::detail::appendSocialOptions(sim60,0,bWarm,0,cntZero,0,0,false);
    }
    if(kCanCountAllocs)
      check(allocs==0 && bytes==0,"warm 512-waypoint BFS appendSocialOptions must perform 0 heap allocations");
    check(cntZero==cntWarm,"warm repeat call must produce identical option count");
  }
  }

void testWalkMemoAndNearbyFastPath(const Society::SimConfig& cfg) {
  // Multi-component world exercising:
  // 0: WP_ORIGIN (0,0,0)
  // 1: WP_NEAR (300,0,0) <= NearPointCm
  // 2: WP_MID (1200,0,0) in Nearby::Index::pointSlots
  // 3: FP_SMALLTALK_01 (1350,0,0) freepoint with graphCm=150 > 0 near WP_MID
  // 4: WP_NOTARGET (1800,0,0) in unowned room with no objects/freepoints -> findPointCm(4) == -1
  // 5: WP_FAR (12000,0,0) beyond Nearby::reach (travel_limit_min=5 -> reach ~2488cm), within gossip/task range
  // 6: WP_COMP1 (50000,0,0) disconnected component
  const char* WalkMemoWorld = R"JSON({
    "format": "society-world",
    "version": 3,
    "world": "WALK_MEMO_TEST.ZEN",
    "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000000004",
    "engine_commit": "test",
    "start": {"day": 0, "minute": 480},
    "clock": {"game_seconds_per_real_second": 14.5},
    "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
    "waypoints": [
      {"id": 0, "name": "WP_ORIGIN",       "pos": [0.0, 0.0, 0.0],     "freepoint": false, "near_waypoint": null, "room": null},
      {"id": 1, "name": "WP_NEAR",         "pos": [300.0, 0.0, 0.0],   "freepoint": false, "near_waypoint": null, "room": null},
      {"id": 2, "name": "WP_MID",          "pos": [1200.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": null},
      {"id": 3, "name": "FP_SMALLTALK_01", "pos": [1350.0, 0.0, 0.0],  "freepoint": true,  "near_waypoint": 2,    "room": null},
      {"id": 4, "name": "WP_NOTARGET",     "pos": [1800.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": "EMPTY_ROOM"},
      {"id": 5, "name": "WP_FAR",          "pos": [12000.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": null},
      {"id": 6, "name": "WP_COMP1",        "pos": [50000.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": null}
    ],
    "rooms": [
      {"name": "EMPTY_ROOM", "owner_npc": null, "owner_guild": null}
    ],
    "edges": [
      [0, 1, 300],  [0, 2, 1200], [0, 4, 1800],
      [1, 0, 300],
      [2, 0, 1200], [2, 5, 10800],
      [4, 0, 1800],
      [5, 2, 10800]
    ],
    "objects": [
      {"id": 0, "vob": "BENCH_0", "scheme": "BENCH", "focus": "", "pos": [0.0,0.0,0.0],    "waypoint": 0, "owner_npc": null, "owner_guild": null, "room": null, "container": false},
      {"id": 1, "vob": "BENCH_2", "scheme": "BENCH", "focus": "", "pos": [1200.0,0.0,0.0], "waypoint": 2, "owner_npc": null, "owner_guild": null, "room": null, "container": false}
    ],
    "npcs": [
      {"id": "VLK_ACTOR", "key": "VLK_ACTOR#0", "name": "Actor", "guild": 3, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_ORIGIN"}]},
      {"id": "VLK_FAR", "key": "VLK_FAR#0", "name": "Far", "guild": 3, "person": true, "start_waypoint": 5, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 5, "waypoint_name": "WP_FAR"}]},
      {"id": "VLK_NEAR", "key": "VLK_NEAR#0", "name": "Near", "guild": 3, "person": true, "start_waypoint": 1, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 1, "waypoint_name": "WP_NEAR"}]},
      {"id": "SHOP_MID", "key": "SHOP_MID#0", "name": "Shop", "guild": 3, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 2, "waypoint_name": "WP_MID"}]},
      {"id": "VLK_FP", "key": "VLK_FP#0", "name": "Fp", "guild": 3, "person": true, "start_waypoint": 3, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 3, "waypoint_name": "FP_SMALLTALK_01"}]},
      {"id": "VLK_NOTGT", "key": "VLK_NOTGT#0", "name": "NoTgt", "guild": 3, "person": true, "start_waypoint": 4, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 4, "waypoint_name": "WP_NOTARGET"}]},
      {"id": "VLK_COMP1", "key": "VLK_COMP1#0", "name": "Comp1", "guild": 3, "person": true, "start_waypoint": 6, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
       "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 6, "waypoint_name": "WP_COMP1"}]}
    ]
  })JSON";

  std::string walkCfg = SyntheticConfig;
  walkCfg = replaceFirstStr(walkCfg,R"("travel_limit_min": 60,)",R"("travel_limit_min": 5,)");
  walkCfg = replaceFirstStr(walkCfg,R"("horizon_min": 60,)",R"("horizon_min": 5,)");
  walkCfg = replaceFirstStr(walkCfg,R"("merchant_ids": ["ZURIS"],)",R"("merchant_ids": ["SHOP_"],)");
  walkCfg = replaceFirstStr(walkCfg,R"("chat_range_min": 15,)",R"("chat_range_min": 15,)");
  walkCfg = replaceFirstStr(walkCfg,R"("gossip_range_min": 30,)",R"("gossip_range_min": 60,)");
  walkCfg = replaceFirstStr(walkCfg,R"("task_range_min": 60,)",R"("task_range_min": 120,)");

  auto wWalk = Society::parseWorld(WalkMemoWorld,walkCfg);
  size_t hIdx = 0, gIdx = 0;
  for(size_t k=0; k<wWalk.config.scales.size(); ++k) {
    if(wWalk.config.scales[k]=="honesty") hIdx = k;
    if(wWalk.config.scales[k]=="greed")   gIdx = k;
    }
  wWalk.npcScale.assign(wWalk.npcs.size()*wWalk.config.scales.size(),uint8_t(wWalk.config.middle));
  wWalk.npcScale[0*wWalk.config.scales.size()+hIdx] = 1; // honesty <= 2 for Steal
  wWalk.npcScale[0*wWalk.config.scales.size()+gIdx] = 5; // greed >= 4

  auto simWalk = Society::makeSim(wWalk,cfg);
  // Move Actor (0) from start_waypoint WP_MID (2) to WP_ORIGIN (0) so SafetyShelter travels 0 -> 2.
  Society::syncActor(simWalk,0,{0,false});
  simWalk.s.social.gold[0] = 50;
  simWalk.s.social.goodsStock[0] = 2;
  simWalk.s.social.safety[0] = 3000; // lowSafety -> SafetyShelter to WP_MID (2)
  simWalk.s.social.gold[2] = 25;     // Steal target at WP_NEAR (1)

  // Add a fresh Theft belief on Actor (0) and pre-seed SHOP_MID (3) so Bucket 1 fits all targets including WP_FAR (1).
  Society::BeliefSlot bl{};
  bl.subject = 2; bl.object = 0; bl.timeMin = uint32_t(simWalk.s.now/60);
  bl.kind = uint8_t(Society::BeliefKind::Theft); bl.source = uint8_t(Society::BeliefSource::Saw); bl.strength = 230;
  Society::addBelief(simWalk,0,bl);
  Society::addBelief(simWalk,3,bl);

  // Add relations to VLK_FAR (1) and VLK_COMP1 (6) so both are in candNpcs despite distance/component.
  Society::upsertRelation(simWalk,0,Society::detail::residentIdOf(simWalk,1),50,+10,+10,0);
  Society::upsertRelation(simWalk,0,Society::detail::residentIdOf(simWalk,6),50,+10,+10,0);

  // Patch active Directive task targeting WP_FAR (5) beyond Nearby::reach!
  Society::Patch pt{};
  pt.kind = Society::PatchKind::CreateTask; pt.npc = 0; pt.otherNpc = Society::PlayerId;
  pt.subKind = uint8_t(Society::TaskKind::Directive); pt.point = 5; pt.minutes = 180; pt.goldDelta = 10;
  Society::PatchResult rpt{};
  Society::patch(simWalk,{&pt,1},{&rpt,1});
  check(rpt.status==Society::PatchRejectReason::Ok,"Directive task at WP_FAR must succeed");

  // Verify Nearby::Index coverage of test cases: freepoint (3) in pointSlots, no-targets (4) and far (5) miss.
  const auto& originIdx = simWalk.nearbyIndexAt(0);
  check(originIdx.findPointCm(2)==1200,"WP_MID (2) must be in Nearby::Index::pointSlots");
  check(originIdx.findPointCm(3)==1350,"FP_SMALLTALK_01 (3) with graphCm=150 must be in Nearby::Index::pointSlots");
  check(originIdx.findPointCm(4)==-1,"WP_NOTARGET (4) without w.targets must miss Nearby::Index::findPointCm");
  check(originIdx.findPointCm(5)==-1,"WP_FAR (5) beyond Nearby::reach must miss Nearby::Index::findPointCm");

  // Pre-warm pathLength for all points 0..6 for uncached oracle comparison and 0-alloc test.
  for(uint32_t ptId=0; ptId<7u; ++ptId)
    (void)simWalk.pathLength(0,ptId);

  Society::DecisionBatch b;
  b.stride = wWalk.config.decisions.menu;
  b.npc.push_back(0);
  b.cause.push_back(Society::CauseStart);
  b.count.push_back(1);
  b.menu.resize(b.stride);
  b.mask.resize(b.stride,0);
  b.mask[0] = 1;
  size_t cnt = 1;
  Society::detail::appendSocialOptions(simWalk,0,b,0,cnt,0,0,false);

  bool sawChat = false, sawGossip = false, sawBuyMeal = false, sawSellGoods = false;
  bool sawTaskWork = false, sawShelter = false, sawSteal = false;
  bool sawNearPt = false, sawFpPt = false, sawNoTargetPt = false, sawFarPt = false;
  const double walkSpeed = Society::npcWalkSpeed(simWalk,0);
  for(size_t j=1; j<cnt; ++j) {
    if(!b.mask[j]) continue;
    const auto& o = b.menu[j];
    if(o.type!=Society::OptionType::Social) continue;
    check(o.point!=6u,"disconnected component point 6 must never produce a reachable social option");

    Society::Time expectedTr = 0;
    if(o.point!=0u && !Society::detail::near(wWalk,0u,o.point)) {
      const int64_t cm = simWalk.pathLength(0u,o.point);
      expectedTr = cm<0 ? Society::Time(-1) : Society::travelSeconds(cm,walkSpeed,wWalk.clockRate);
      }
    check(o.travel==expectedTr,"walkTimeBetween memo/Nearby fast-path travel must match uncached pathLength bit-for-bit");

    if(o.socialAction==Society::SocialAction::Chat)           sawChat = true;
    if(o.socialAction==Society::SocialAction::Gossip)         sawGossip = true;
    if(o.socialAction==Society::SocialAction::TradeBuyMeal)   sawBuyMeal = true;
    if(o.socialAction==Society::SocialAction::TradeSellGoods) sawSellGoods = true;
    if(o.socialAction==Society::SocialAction::TaskWork)       sawTaskWork = true;
    if(o.socialAction==Society::SocialAction::SafetyShelter)  sawShelter = true;
    if(o.socialAction==Society::SocialAction::Steal)          sawSteal = true;

    if(o.point==1u) sawNearPt = true;
    if(o.point==3u) sawFpPt = true;
    if(o.point==4u) sawNoTargetPt = true;
    if(o.point==5u) sawFarPt = true;
    }
  check(sawChat && sawGossip && sawBuyMeal && sawSellGoods && sawTaskWork && sawShelter && sawSteal,
        "walk memo test must exercise Chat, Gossip, TradeBuyMeal, TradeSellGoods, TaskWork, SafetyShelter, Steal");
  check(sawNearPt && sawFpPt && sawNoTargetPt && sawFarPt,
        "walk memo test must cover NearPointCm, freepoint graphCm>0, no-targets fallback, and beyond-reach fallback");

  // Pre-warmed steady-state 0-alloc check.
  uint64_t allocs = 0, bytes = 0;
  size_t cntZero = 1;
  {
    ScopedAllocCounter counter(allocs,bytes);
    b.mask[0] = 1;
    Society::detail::appendSocialOptions(simWalk,0,b,0,cntZero,0,0,false);
  }
  if(kCanCountAllocs)
    check(allocs==0 && bytes==0,"warm walkMemo appendSocialOptions must perform 0 heap allocations");
  check(cntZero==cnt,"warm repeat call must preserve exact option count");
  }

void testRowNeedMemoSameSecondCacheParity(const Society::World& w, const Society::SimConfig& cfg) {
  auto simMemo = Society::makeSim(w,cfg);
  const size_t nN = Society::needCount(w);
  const size_t foodIdx    = Society::detail::cachedNeedIndex(w,w.socialIdx.needFood,"food");
  const size_t socialIdx  = Society::detail::cachedNeedIndex(w,w.socialIdx.needSocial,"social");
  const size_t leisureIdx = Society::detail::cachedNeedIndex(w,w.socialIdx.needLeisure,"leisure");

  // Distinct need profiles for Diego (5), Lester (6), and Hagen (7) at WP_SQUARE (0), all needing BENCH_1 (capacity 1).
  simMemo.s.needLevel[5*nN + foodIdx]    = 0.30;
  simMemo.s.needLevel[5*nN + socialIdx]  = 0.35;
  simMemo.s.needLevel[5*nN + leisureIdx] = 0.05;
  simMemo.s.social.gold[5]               = 40;

  simMemo.s.needLevel[6*nN + foodIdx]    = 0.85;
  simMemo.s.needLevel[6*nN + socialIdx]  = 0.25;
  simMemo.s.needLevel[6*nN + leisureIdx] = 0.05;
  simMemo.s.social.gold[6]               = 40;

  simMemo.s.needLevel[7*nN + foodIdx]    = 0.20;
  simMemo.s.needLevel[7*nN + socialIdx]  = 0.90;
  simMemo.s.needLevel[7*nN + leisureIdx] = 0.05;
  simMemo.s.social.gold[7]               = 40;

  Society::BeliefSlot bSlot{};
  bSlot.subject = 2; bSlot.object = 0; bSlot.timeMin = uint32_t(simMemo.s.now/60);
  bSlot.kind = uint8_t(Society::BeliefKind::Theft); bSlot.source = uint8_t(Society::BeliefSource::Saw); bSlot.strength = 220;
  Society::addBelief(simMemo,6,bSlot);
  Society::addBelief(simMemo,7,bSlot);

  // Batch 1 at w.startTime(): populates SameSecondCache. Have 5, 6, 7 pick capacity-1 BENCH_1 (object == 2).
  Society::DecisionBatch b1;
  const size_t rows1 = Society::advanceToMenu(simMemo,b1,w.startTime());
  check(rows1>=4,"Batch 1 must include multiple free-entry deciders");
  std::vector<Society::Choice> ch1;
  ch1.reserve(b1.size());
  bool found5 = false, found6 = false, found7 = false;
  for(size_t r=0; r<b1.size(); ++r) {
    const uint32_t npc = b1.npc[r];
    uint16_t pick = 0;
    if(npc==5u || npc==6u || npc==7u) {
      for(size_t j=1; j<b1.count[r]; ++j) {
        const auto& opt = b1.menu[r*b1.stride+j];
        if(b1.mask[r*b1.stride+j] && opt.type==Society::OptionType::Object && opt.object==2u) {
          pick = uint16_t(j);
          if(npc==5u) found5 = true;
          if(npc==6u) found6 = true;
          if(npc==7u) found7 = true;
          break;
          }
        }
      }
    ch1.push_back({npc,pick,Society::Chooser::External});
    }
  check(found5 && found6 && found7,"NPCs 5, 6, 7 must all see BENCH_1 in Batch 1");
  Society::act(simMemo,ch1);

  // Re-ask Zuris (1) (cache invalidated when he chose Routine) so Batch 2 exercises miss (1) -> hit (6) -> hit (7).
  Society::detail::askSocial(simMemo,1u,Society::CauseFreeEntry);
  check(simMemo.sameSecCache.at==w.startTime() &&
        simMemo.sameSecCache.slotOf[1u]==Society::NoNpc &&
        simMemo.sameSecCache.slotOf[6u]!=Society::NoNpc &&
        simMemo.sameSecCache.slotOf[7u]!=Society::NoNpc,
        "Batch 2 setup must combine cache miss (1) with SameSecondCache hits (6, 7)");

  // Snapshot before Batch 2 for cleared-cache and direct nullptr reference comparison.
  auto simRef = simMemo;
  simRef.sameSecCache.clear();
  auto simDirect = simRef;

  Society::DecisionBatch b2Hit, b2Miss;
  Society::advanceToMenu(simMemo,b2Hit,w.startTime());
  Society::advanceToMenu(simRef,b2Miss,w.startTime());

  check(b2Hit.npc==b2Miss.npc && b2Hit.cause==b2Miss.cause && b2Hit.count==b2Miss.count &&
        b2Hit.mask==b2Miss.mask && b2Hit.menu.size()==b2Miss.menu.size(),
        "SameSecondCache hit batch shape and masks must match cache-miss batch bit-for-bit");
  bool menuMatch = b2Hit.menu.size()==b2Miss.menu.size();
  for(size_t i=0; i<b2Hit.menu.size() && menuMatch; ++i)
    if(!sameOption(b2Hit.menu[i],b2Miss.menu[i]))
      menuMatch = false;
  check(menuMatch,"SameSecondCache hit DecisionBatch menu must match cache-miss menu bit-for-bit");

  std::vector<float> scoresHit(b2Hit.size()*b2Hit.stride);
  std::vector<float> scoresMiss(b2Miss.size()*b2Miss.stride);
  Society::teacherScores(simMemo,b2Hit,scoresHit);
  Society::teacherScores(simRef,b2Miss,scoresMiss);
  check(scoresHit==scoresMiss,"SameSecondCache hit teacherScores must match cache-miss scores bit-for-bit");

  // Direct comparison against appendSocialOptions(..., nullptr) & scoreSocialOption(..., nullptr) for NPCs 6 and 7.
  for(uint32_t targetNpc : {6u, 7u}) {
    size_t rowIdx = b2Hit.size();
    for(size_t r=0; r<b2Hit.size(); ++r)
      if(b2Hit.npc[r]==targetNpc) { rowIdx = r; break; }
    check(rowIdx<b2Hit.size(),"target NPC must appear in Batch 2");
    if(rowIdx>=b2Hit.size())
      continue;

    double nowArr[8]{}, decayArr[8]{};
    Society::detail::RowNeedMemo explicitMemo;
    explicitMemo.valid = true;
    for(size_t k=0; k<nN; ++k) {
      nowArr[k]            = Society::needLevel(simDirect,targetNpc,k);
      decayArr[k]          = Society::needDecay(simDirect,targetNpc,k);
      explicitMemo.now[k]   = nowArr[k];
      explicitMemo.decay[k] = decayArr[k];
      }

    // Extract object-only prefix before Social options, then compare appendSocialOptions(&explicitMemo) vs (nullptr).
    Society::DecisionBatch bWithMemo, bNullMemo;
    bWithMemo.stride = b2Hit.stride;
    bWithMemo.npc.push_back(targetNpc);
    bWithMemo.cause.push_back(b2Hit.cause[rowIdx]);
    bWithMemo.menu.resize(bWithMemo.stride);
    bWithMemo.mask.resize(bWithMemo.stride,0);
    size_t prefixCnt = 0;
    for(size_t j=0; j<b2Hit.count[rowIdx]; ++j) {
      const auto& opt = b2Hit.menu[rowIdx*b2Hit.stride+j];
      if(opt.type==Society::OptionType::Social)
        break;
      bWithMemo.menu[prefixCnt] = opt;
      bWithMemo.mask[prefixCnt] = b2Hit.mask[rowIdx*b2Hit.stride+j];
      ++prefixCnt;
      }
    bWithMemo.count.push_back(uint8_t(prefixCnt));
    bNullMemo = bWithMemo;
    size_t cntMemo = prefixCnt, cntNull = prefixCnt;
    Society::detail::appendSocialOptions(simDirect,targetNpc,bWithMemo,0,cntMemo,simDirect.s.place[targetNpc],0,false,&explicitMemo);
    Society::detail::appendSocialOptions(simDirect,targetNpc,bNullMemo,0,cntNull,simDirect.s.place[targetNpc],0,false,nullptr);
    check(cntMemo==cntNull,"appendSocialOptions(&memo) vs (nullptr) count must match");
    bool directMenuOk = cntMemo==cntNull;
    for(size_t j=0; j<cntMemo && directMenuOk; ++j)
      if(bWithMemo.mask[j]!=bNullMemo.mask[j] || !sameOption(bWithMemo.menu[j],bNullMemo.menu[j]))
        directMenuOk = false;
    check(directMenuOk,"appendSocialOptions(&memo) must match appendSocialOptions(nullptr) bit-for-bit");

    bool directScoreOk = true;
    for(size_t j=0; j<cntNull; ++j) {
      if(!bNullMemo.mask[j] || bNullMemo.menu[j].type!=Society::OptionType::Social)
        continue;
      const double sDecay = Society::detail::scoreSocialOption(simDirect,targetNpc,bNullMemo.menu[j],nowArr,nN,decayArr);
      const double sNull  = Society::detail::scoreSocialOption(simDirect,targetNpc,bNullMemo.menu[j],nowArr,nN,nullptr);
      if(sDecay!=sNull)
        directScoreOk = false;
      }
    check(directScoreOk,"scoreSocialOption(..., decay) must match scoreSocialOption(..., nullptr) bit-for-bit");
    }
  }

} // namespace

int main() {
  try {
    auto w = Society::parseWorld(SyntheticWorld,SyntheticConfig);
    w.exportHash = 0x123456789ABCDEF0ull; // allow serialize/deserialize test

    // 1. Equal simulation: ALL 8 human NPCs decide (including Hagen, guards, innkeeper, merchant).
    for(uint32_t i=0; i<w.npcs.size(); ++i)
      check(Society::decides(w,i),"equal_simulation: npc "+w.npcs.id[i]+" must decide");

    Society::SimConfig cfg;
    cfg.seed = 42;
    cfg.decisions = true;
    auto sim = Society::makeSim(w,cfg);
    check(Society::socialEnabled(sim),"social must be enabled");

    // Paired worlds must differ in assignments without silently changing starting capital.
    {
    std::string source = SyntheticConfig;
    source.insert(source.find(R"("enabled": true)"),R"("uniform_start": true, "strict_economy": true, )");
    const auto paired = Society::parseWorld(SyntheticWorld,source);
    const auto town = Society::makeSim(paired,cfg);
    const auto& stock = town.s.social;
    for(uint32_t i=0; i<paired.npcs.size(); ++i)
      check(stock.gold[i]==paired.config.social.startGold && stock.foodStock[i]==paired.config.social.startFood &&
            stock.goodsStock[i]==1 && stock.foodCargo[i]==0,"uniform stock must not depend on occupation");
    check(stock.merchantFood.at(0)==0 && stock.merchantFood.at(1)==0 && sim.s.social.merchantFood.at(0)>0 &&
          sim.s.social.gold[1]==4*w.config.social.startGold,"only the uniform start removes shop endowments");
    }

    // 2. Lazy relation caps (0 unacquainted / 4 initial -> 16 ordinary / 32 hub) + DutyGroup creation for Pablo(3) & Mika(4).
    check(sim.s.social.relCap[2]==0 && sim.s.social.relCount[2]==0 && sim.s.social.relOffset[2]==0,
          "unacquainted Lobart must start with 0 relCap/relCount/relOffset");
    check(sim.s.social.relCap[7]==0 && sim.s.social.relCount[7]==0 && sim.s.social.relOffset[7]==0,
          "unacquainted Hagen must start with 0 relCap/relCount/relOffset");
    check(sim.s.social.relCap[0]==Society::InitRelCap && sim.s.social.relCap[0]<Society::OrdinaryRelCap,
          "acquainted Cardif must start with lazy InitRelCap (4)");
    check(sim.s.social.relCap[1]==Society::InitRelCap && sim.s.social.relCap[5]==Society::InitRelCap,
          "acquainted Zuris and Diego must start with lazy InitRelCap (4)");
    check(Society::relationMaxCap(sim.s.social,0)==Society::HubRelCap,
          "Cardif (innkeeper) max relation cap must be 32");
    check(Society::relationMaxCap(sim.s.social,1)==Society::HubRelCap,
          "Zuris (merchant) max relation cap must be 32");
    check(Society::relationMaxCap(sim.s.social,5)==Society::OrdinaryRelCap,
          "Diego (ordinary) max relation cap must be 16");
    check(sim.s.social.dutyGroups.size()==1,"Pablo & Mika must form 1 universal DutyGroup");
    check(sim.s.social.dutyGroupOf[3]==0 && sim.s.social.dutyGroupOf[4]==0,"guards assigned to DutyGroup 0");
    check(sim.s.social.dutyPhase[3]!=sim.s.social.dutyPhase[4],"guards must have staggered shift phases");
    check(w.offDutyState!=Society::NoState && sim.s.state[4]==w.offDutyState &&
          w.statePost[sim.s.state[3]],"only the current guard starts on the post");
    {
    auto watch = sim;
    Society::DayDurations duration(watch);
    duration.sample(watch);
    watch.s.flags[3] |= Society::Dead;
    duration.sample(watch);
    check(duration.required==2*Society::Marks::Period && duration.covered==Society::Marks::Period &&
          duration.vacant==Society::Marks::Period,"an absent guard leaves one interval vacant without reducing demand");
    check(duration.explicitMembers[0]==2 && duration.duty[0].demand==duration.required &&
          duration.duty[0].attended==duration.covered,"both guards share one continuous post");
    auto split = w;
    watch = sim;
    watch.world = &split;
    watch.s.place[3] = 0;
    ++split.points.component[0];
    duration.reset();
    duration.sample(watch);
    watch.s.needLevel[3*Society::needCount(w)+w.socialIdx.needFood] = 0;
    duration.sample(watch);
    check(duration.duty[0].noRoute==Society::Marks::Period && duration.duty[0].hunger==Society::Marks::Period,
          "disconnected post and hunger are separate misses even when both apply");
    }
    {
    // Stretch the field entry to 13 hours, leaving its evening and night off the new schedule.
    auto farm = w;
    const auto field = farm.entryIndex(2,0);
    farm.routines.end[field] = farm.routines.start[field+1] = 21*60;
    auto town = Society::makeSim(farm,cfg);
    const auto g = town.s.social.dutyGroupOf[2];
    check(g!=Society::NoDutyGroup && town.s.social.dutyGroups[g].memberCount==1,"long field work needs relief");
    Society::DayDurations duration(town);
    town.s.social.dutyGroups[g].memberCount = 0;
    duration.sample(town);
    town.s.now += 13*3600;
    duration.sample(town);
    check(duration.posts[g].vacant==2*Society::Marks::Period && duration.duty[g].demand==Society::Marks::Period &&
          !duration.duty[g].attended,"a resignation leaves authored hours open, with both legacy vacancies visible");
    duration.reset();
    check(!duration.duty[g].demand && !duration.posts[g].required,"daily reset clears both series");
    }
    check(Society::dutyPartner(sim,3)==4,"Pablo's duty partner must be Mika");
    check(Society::findRelation(sim,3,4)!=nullptr &&
          (Society::findRelation(sim,3,4)->roleBits & Society::RelPinned)!=0,"shift partners must be Pinned");

    // 3. Relation eviction protection (Pinned + PlayerId + ActiveDebt) and lazy bucket growth (4->8->16->32).
    Society::upsertRelation(sim,5,Society::PlayerId,50,+20,+30,0,Society::RelPinned);
    for(uint32_t fake=100; fake<130; ++fake)
      Society::upsertRelation(sim,5,fake,10,+1,0,0,0);
    check(sim.s.social.relCount[5]==Society::OrdinaryRelCap && sim.s.social.relCap[5]==Society::OrdinaryRelCap,
          "ordinary cap 16 must hold");
    check(Society::findRelation(sim,5,Society::PlayerId)!=nullptr,"Pinned PlayerId relation must never be evicted");

    // Hub NPC Cardif (0) starts at relCount==3, relCap==4: verify 4 -> 8 -> 16 -> 32 growth and cap-32 eviction protection.
    Society::upsertRelation(sim,0,Society::PlayerId,40,+15,+20,0,Society::RelPinned);
    check(sim.s.social.relCount[0]==4 && sim.s.social.relCap[0]==4,"Cardif 4th relation must fit in InitRelCap 4");
    Society::upsertRelation(sim,0,200u,30,+5,+5,15,Society::RelActiveDebt);
    check(sim.s.social.relCount[0]==5 && sim.s.social.relCap[0]==8,"Cardif 5th relation must grow relCap 4 -> 8");
    for(uint32_t fake=201u; fake<=204u; ++fake)
      Society::upsertRelation(sim,0,fake,10,+1,0,0,0);
    check(sim.s.social.relCount[0]==9 && sim.s.social.relCap[0]==16,"Cardif 9th relation must grow relCap 8 -> 16");
    for(uint32_t fake=205u; fake<=212u; ++fake)
      Society::upsertRelation(sim,0,fake,10,+1,0,0,0);
    check(sim.s.social.relCount[0]==17 && sim.s.social.relCap[0]==32,"Cardif 17th relation must grow relCap 16 -> 32");
    for(uint32_t fake=213u; fake<=240u; ++fake)
      Society::upsertRelation(sim,0,fake,10,+1,0,0,0);
    check(sim.s.social.relCount[0]==Society::HubRelCap && sim.s.social.relCap[0]==Society::HubRelCap,
          "hub cap 32 must hold on Cardif");
    check(Society::findRelation(sim,0,Society::PlayerId)!=nullptr &&
          Society::findRelation(sim,0,200u)!=nullptr,
          "hub eviction at cap 32 must preserve RelPinned and RelActiveDebt relations");

    // 4. Belief deduplication, TTL, and Traveler v2 migration (up to 4 beliefs).
    for(uint8_t k=1; k<=5; ++k) {
      Society::BeliefSlot b;
      b.subject  = 2;
      b.object   = k;
      b.timeMin  = uint32_t(sim.s.now/60)+k;
      b.kind     = uint8_t(Society::BeliefKind::Theft);
      b.source   = uint8_t(Society::BeliefSource::Saw);
      b.strength = uint8_t(200+k*5);
      check(Society::addBelief(sim,5,b),"addBelief unique slot");
      }
    check(Society::beliefsOf(sim,5).size()==5,"Diego holds 5 distinct beliefs");
    // Duplicate with lower strength must be ignored.
    {
      Society::BeliefSlot dup = Society::beliefsOf(sim,5)[0];
      dup.strength = 50;
      check(!Society::addBelief(sim,5,dup),"weaker duplicate belief must be ignored");
    }
    auto trav = Society::exportTraveler(sim,5,5005);
    check(trav.hasSocial,"Traveler v2 must carry social state");
    check(trav.beliefCount==Society::TravelerBeliefs,"Traveler v2 carries 4 freshest beliefs");
    auto guestSlot = Society::importTraveler(sim,trav,0,1);
    check(Society::beliefsOf(sim,guestSlot).size()==Society::TravelerBeliefs,"imported guest keeps 4 beliefs");

    // Reset fresh sim for live multi-day simulation, economy, paired chat, Patch & serialization!
    sim = Society::makeSim(w,cfg);

    // 5. Dynamic supply-driven pricing + merchant aff <= -50 hard refusal + standalone smalltalk masked out.
    const int32_t normalPrice = Society::mealPrice(sim,0);
    sim.s.social.merchantFood[0] = 4; // scarce!
    const int32_t scarcePrice = Society::mealPrice(sim,0);
    check(scarcePrice>normalPrice,"scarce stock must raise dynamic meal price");
    sim.s.social.merchantFood[0] = 20;

    // Hostile customer (merchant aff <= -50) must be masked out from trading with Cardif (0) AND standalone smalltalk must never be offered!
    Society::upsertRelation(sim,0,5,100,-80,-40,0);
    {
      Society::DecisionBatch b;
      Society::advance(sim,b,w.startTime());
      bool sawCardifTrade = false;
      bool sawStandaloneSmalltalk = false;
      const size_t K = b.stride;
      for(size_t r=0; r<b.size(); ++r) {
        if(b.npc[r]!=5)
          continue;
        for(size_t j=0; j<b.count[r]; ++j) {
          if(!b.mask[r*K+j])
            continue;
          const auto& o = b.menu[r*K+j];
          if(o.type==Society::OptionType::Social &&
             (o.socialAction==Society::SocialAction::TradeBuyMeal ||
              o.socialAction==Society::SocialAction::TradeBuyFood ||
              o.socialAction==Society::SocialAction::TradeSellGoods) &&
             o.targetNpc==0)
            sawCardifTrade = true;
          if(o.type!=Society::OptionType::Social && o.kind<w.config.objectKinds.id.size() &&
             w.config.objectKinds.id[o.kind]=="smalltalk")
            sawStandaloneSmalltalk = true;
          }
        }
      check(!sawCardifTrade,"merchant with aff <= -50 must hard-refuse trade in menu");
      check(!sawStandaloneSmalltalk,"standalone smalltalk must be masked out when social.enabled");
    }

    // 5b. Personality-gated Steal: honest NPC (middle=3) never sees Steal even when starving/broke;
    // dishonest NPC (honesty=1, greed=5) DOES see Steal & executes it!
    {
      auto wThief = w;
      // Set Diego (5) honesty=1, greed=5 in trait scales; Lester (6) stays middle (3,3).
      size_t hIdx = 0, gIdx = 0;
      for(size_t k=0; k<wThief.config.scales.size(); ++k) {
        if(wThief.config.scales[k]=="honesty") hIdx = k;
        if(wThief.config.scales[k]=="greed")   gIdx = k;
        }
      wThief.npcScale.assign(wThief.npcs.size()*wThief.config.scales.size(),uint8_t(wThief.config.middle));
      wThief.npcScale[5*wThief.config.scales.size()+hIdx] = 1;
      wThief.npcScale[5*wThief.config.scales.size()+gIdx] = 5;
      auto simT = Society::makeSim(wThief,cfg);
      simT.s.social.gold[5] = 0;
      simT.s.social.foodStock[5] = 0;
      simT.s.social.gold[6] = 0;
      simT.s.social.foodStock[6] = 0;
      Society::DecisionBatch b;
      Society::advance(simT,b,wThief.startTime());
      bool thiefSawSteal = false, honestSawSteal = false;
      const size_t K = b.stride;
      for(size_t r=0; r<b.size(); ++r) {
        for(size_t j=0; j<b.count[r]; ++j) {
          if(!b.mask[r*K+j]) continue;
          const auto& o = b.menu[r*K+j];
          if(o.type==Society::OptionType::Social && o.socialAction==Society::SocialAction::Steal) {
            if(b.npc[r]==5) thiefSawSteal = true;
            if(b.npc[r]==6) honestSawSteal = true;
            }
          }
        }
      check(thiefSawSteal,"dishonest greedy NPC (honesty<=2, greed>=4) must see Steal");
      check(!honestSawSteal,"honest NPC (honesty>=3) must NEVER see Steal");
    }

    // 5c. RespondDecline + pair cooldown: hostile Lester (-90 aff) declines Diego's chat proposal.
    {
      auto simD = Society::makeSim(w,cfg);
      Society::upsertRelation(simD,6,5,100,-90,-80,0); // Lester hates Diego
      Society::upsertRelation(simD,5,6,100,+80,+80,0); // Diego likes Lester
      Society::DecisionBatch b;
      std::vector<Society::Choice> ch;
      bool declined = false;
      const Society::Time tEnd = w.startTime()+4*3600;
      while(Society::advance(simD,b,tEnd)>0) {
        Society::teacher(simD,b,ch);
        // Force Diego to pick Chat with Lester when offered so we specifically exercise Lester's Respond!
        const size_t K = b.stride;
        for(size_t r=0; r<b.size(); ++r) {
          if(b.npc[r]==5) {
            for(size_t j=0; j<b.count[r]; ++j)
              if(b.mask[r*K+j] && b.menu[r*K+j].type==Society::OptionType::Social &&
                 b.menu[r*K+j].socialAction==Society::SocialAction::Chat && b.menu[r*K+j].targetNpc==6) {
                ch[r].option = uint16_t(j);
                break;
                }
            }
          }
        Society::act(simD,ch);
        if(simD.s.social.stats.proposalsDeclined>0) {
          declined = true;
          break;
          }
        }
      check(declined,"hostile target must choose RespondDecline in 2-option Respond menu");
    }

    // 5d. Hero -> Diego -> Lester task delegation chain: completing child task completes parent task!
    {
      auto simC = Society::makeSim(w,cfg);
      Society::Patch pParent;
      pParent.kind      = Society::PatchKind::CreateTask;
      pParent.npc       = 5;
      pParent.otherNpc  = Society::PlayerId;
      pParent.subKind   = uint8_t(Society::TaskKind::Directive);
      pParent.point     = 1;
      pParent.minutes   = 240;
      pParent.goldDelta = 30;
      Society::PatchResult rParent;
      Society::patch(simC,{&pParent,1},{&rParent,1});
      Society::Patch pChild;
      pChild.kind       = Society::PatchKind::CreateTask;
      pChild.npc        = 6; // Lester
      pChild.otherNpc   = 5; // Diego
      pChild.parentTask = rParent.createdId;
      pChild.subKind    = uint8_t(Society::TaskKind::Directive);
      pChild.point      = 1;
      pChild.minutes    = 180;
      pChild.goldDelta  = 15;
      Society::PatchResult rChild;
      Society::patch(simC,{&pChild,1},{&rChild,1});
      // Give Lester a high reward urgency & run 4 hours; Lester completes child -> parent also completes!
      runTo(simC,w.startTime()+4*3600);
      check(simC.s.social.tasks[rChild.createdId].status==uint8_t(Society::TaskStatus::Done),
            "delegated child task must complete");
      check(simC.s.social.tasks[rParent.createdId].status==uint8_t(Society::TaskStatus::Done),
            "completing child task must auto-complete parent task");
    }

    // Reset clean sim for 3-day test + checkpoint determinism.
    sim = Society::makeSim(w,cfg);

    // 6. Validated Patch API: stale seq rejected, Hero -> Diego -> Lester task chain works.
    Society::Patch pStale;
    pStale.kind        = Society::PatchKind::CreateTask;
    pStale.expectedSeq = sim.s.seq+999;
    pStale.npc         = 5;
    Society::PatchResult rStale;
    Society::patch(sim,{&pStale,1},{&rStale,1});
    check(rStale.status==Society::PatchRejectReason::StaleSeq,"Patch with stale seq must be rejected");

    Society::Patch pInsuff;
    pInsuff.kind      = Society::PatchKind::TransferResource;
    pInsuff.npc       = 5;
    pInsuff.goldDelta = -9999;
    Society::PatchResult rInsuff;
    Society::patch(sim,{&pInsuff,1},{&rInsuff,1});
    check(rInsuff.status==Society::PatchRejectReason::InsufficientResource,"Patch overdrawing gold must be rejected");

    Society::Patch pTask;
    pTask.kind      = Society::PatchKind::CreateTask;
    pTask.expectedSeq = sim.s.seq;
    pTask.npc       = 5; // Diego
    pTask.otherNpc  = Society::PlayerId;
    pTask.subKind   = uint8_t(Society::TaskKind::Directive);
    pTask.point     = 1; // WP_TAVERN
    pTask.minutes   = 180;
    pTask.goldDelta = 20;
    Society::PatchResult rTask;
    Society::patch(sim,{&pTask,1},{&rTask,1});
    check(rTask.status==Society::PatchRejectReason::Ok && rTask.createdId!=Society::NoTask,"Patch CreateTask succeeds");

    // Seed a fresh Theft belief on Diego so gossip propagates during simulation.
    {
      Society::BeliefSlot b;
      b.subject  = 2;
      b.object   = 0;
      b.timeMin  = uint32_t(sim.s.now/60);
      b.kind     = uint8_t(Society::BeliefKind::Theft);
      b.source   = uint8_t(Society::BeliefSource::Saw);
      b.strength = 240;
      Society::addBelief(sim,5,b);
    }

    // 7. Run 3 game days with checkpoint & replay verification mid-run!
    const Society::Time start = w.startTime();
    runTo(sim,start+Society::DaySeconds);
    // Drain journal before serialize.
    auto ev1 = Society::drainEvents(sim);
    check(!ev1.empty(),"day 1 must emit events");
    const std::string sampleTrace = Society::formatTraceLine(w,ev1.front());
    check(!sampleTrace.empty(),"formatTraceLine produces non-empty output");

    const std::string ckpt = Society::serialize(sim);
    auto simCopy = Society::makeSim(w,cfg);
    Society::deserialize(simCopy,ckpt);
    check(simCopy.s.social.stats.pairedChats==sim.s.social.stats.pairedChats &&
          simCopy.s.social.stats.tradesMeal==sim.s.social.stats.tradesMeal,
          "v4 checkpoint must preserve SocialStats counters");

    runTo(sim,start+3*Society::DaySeconds);
    runTo(simCopy,start+3*Society::DaySeconds);
    const auto tailA = Society::drainEvents(sim);
    const auto tailB = Society::drainEvents(simCopy);
    check(tailA.size()==tailB.size(),"v4 checkpoint replay event count must match bit-for-bit");
    bool exact = tailA.size()==tailB.size();
    for(size_t i=0; i<tailA.size() && exact; ++i)
      if(tailA[i].time!=tailB[i].time || tailA[i].npc!=tailB[i].npc || tailA[i].kind!=tailB[i].kind ||
         tailA[i].a!=tailB[i].a || tailA[i].b!=tailB[i].b || tailA[i].c!=tailB[i].c)
        exact = false;
    check(exact,"v4 checkpoint replay tail events must match exactly");
    check(simCopy.s.social.stats.pairedChats==sim.s.social.stats.pairedChats &&
          simCopy.s.social.stats.tradesMeal==sim.s.social.stats.tradesMeal &&
          simCopy.s.social.stats.shiftsPaid==sim.s.social.stats.shiftsPaid,
          "v4 checkpoint replay final SocialStats must match exactly");

    // 9. Codex review regression tests (P1/P2 edge cases).
    {
      // 9a. encode() must handle active OptionType::Social without indexing objectKinds by SocialAction ID (e.g. Steal=18).
      auto simEnc = Society::makeSim(w,cfg);
      simEnc.s.social.gold[7] = 0;
      simEnc.s.social.foodStock[7] = 0;
      simEnc.s.mode[7] = uint8_t(Society::Mode::Chosen);
      auto& act = Society::allocChosenActivity(simEnc.s,7);
      act.type   = uint8_t(Society::OptionType::Social);
      act.kind   = uint16_t(Society::SocialAction::Steal); // 18 > 5 objectKinds
      act.point  = 0;
      act.object = 5;
      Society::DecisionBatch eb;
      eb.stride = w.config.decisions.menu;
      eb.npc.push_back(7);
      eb.cause.push_back(Society::CauseFreeEntry);
      eb.count.push_back(1);
      eb.menu.resize(eb.stride);
      eb.mask.resize(eb.stride,0);
      eb.mask[0] = 1;
      Society::encode(simEnc,eb);
      check(!eb.own.empty(),"encode() with active SocialAction Steal(18) must not crash or overflow");

      // 9b. Dead resident (syncActor dead=true) must be excluded from social options & proposals.
      auto simDead = Society::makeSim(w,cfg);
      Society::syncActor(simDead,6,{0,true}); // kill Lester (6)
      Society::DecisionBatch db;
      Society::advanceToMenu(simDead,db,w.startTime()+60);
      bool offersDead = false;
      for(size_t r=0; r<db.size(); ++r) {
        for(size_t j=0; j<db.count[r]; ++j) {
          const auto& opt = db.menu[r*db.stride+j];
          if(db.mask[r*db.stride+j] && opt.type==Society::OptionType::Social && opt.targetNpc==6)
            offersDead = true;
          }
        }
      check(!offersDead,"dead resident must never be offered as a social target");

      // 9c. FetchFood must not complete when executor holds 0 foodStock (and no food is available).
      auto simFF = Society::makeSim(w,cfg);
      for(auto& fs:simFF.s.social.foodStock) fs = 0;
      for(auto& g:simFF.s.social.gold) g = 0;
      Society::Patch pf;
      pf.kind      = Society::PatchKind::CreateTask;
      pf.npc       = 6; // Lester
      pf.otherNpc  = 5; // Diego
      pf.subKind   = uint8_t(Society::TaskKind::FetchFood);
      pf.point     = 0;
      pf.minutes   = 120;
      pf.goldDelta = 10;
      Society::PatchResult rpf;
      Society::patch(simFF,{&pf,1},{&rpf,1});
      runTo(simFF,w.startTime()+30*60);
      check(simFF.s.social.tasks[rpf.createdId].status!=uint8_t(Society::TaskStatus::Done) &&
            simFF.s.social.foodStock[5]==0,
            "FetchFood must not complete Done while executor has 0 foodStock");

      auto full = Society::makeSim(w,cfg);
      full.s.social.foodStock[5] = 16;
      Society::patch(full,{&pf,1},{&rpf,1});
      runTo(full,w.startTime()+60);
      check(full.s.social.foodStock[6]==2 && full.s.social.gold[6]==30 &&
            full.s.social.tasks[rpf.createdId].status==uint8_t(Society::TaskStatus::Active),
            "a full recipient cannot accept a paid delivery");

      // 9d. Duty shift boundary fires at 18:00 (06:00 + 12h for 2-guard DutyGroup), paying out phase-0 guard at 18:00.
      auto simDuty = Society::makeSim(w,cfg);
      uint32_t morningGuard = Society::NoNpc;
      for(uint32_t g: {3u, 4u}) // Pablo (3) & Mika (4)
        if(simDuty.s.social.dutyGroupOf[g]!=Society::NoDutyGroup && simDuty.s.social.dutyPhase[g]==0)
          morningGuard = g;
      check(morningGuard!=Society::NoNpc,"duty group must have phase-0 (06:00-18:00) guard");
      if(morningGuard!=Society::NoNpc) {
        const int32_t goldBefore = simDuty.s.social.gold[morningGuard];
        runTo(simDuty,18*3600+60); // 18:01 — right after 18:00 shift end!
        check(simDuty.s.social.gold[morningGuard]>goldBefore,
              "06:00-18:00 duty guard must receive shift payout at 18:00 boundary");
        }

      // 9e. Recycled guest slot must reset previous guest's beliefs and relations.
      auto simG = Society::makeSim(w,cfg);
      auto t1 = Society::exportTraveler(simG,5,5001);
      t1.beliefCount = 1;
      t1.beliefs[0] = Society::BeliefSlot{2,0,500,uint8_t(Society::BeliefKind::Theft),uint8_t(Society::BeliefSource::Saw),250,0};
      const uint32_t gSlot1 = Society::importTraveler(simG,t1,0,0);
      Society::upsertRelation(simG,gSlot1,5,100,+30,+20,0);
      check(!Society::beliefsOf(simG,gSlot1).empty() && Society::findRelation(simG,gSlot1,5)!=nullptr,
            "first guest has belief and relation");
      Society::syncActor(simG,gSlot1,{0,true}); // frees gSlot1 into freeGuests
      auto t2 = Society::exportTraveler(simG,6,5002);
      t2.beliefCount = 0;
      const uint32_t gSlot2 = Society::importTraveler(simG,t2,0,0);
      check(gSlot2==gSlot1,"freeGuests slot should be recycled");
      check(Society::beliefsOf(simG,gSlot2).empty() && Society::findRelation(simG,gSlot2,5)==nullptr,
            "recycled guest slot must not inherit previous guest's beliefs or relations");

      // 9f. Cancelling approaching A must not disrupt B's unrelated active session with C.
      auto simCancel = Society::makeSim(w,cfg);
      // Put B(6) and C(4) into an active paired session, and A(5) approaching B(6).
      const uint32_t bcPid = 0;
      simCancel.s.social.pairs.resize(2);
      auto& bc = simCancel.s.social.pairs[bcPid];
      bc.id = bcPid; bc.action = Society::SocialAction::Chat; bc.phase = Society::PairedPhase::Active;
      bc.initiator = 6; bc.participants[0] = 6; bc.participants[1] = 4; bc.count = 2;
      bc.point = 0; bc.deadline = Society::SimTime(w.startTime()+1200);
      simCancel.s.social.pairOf[6] = bcPid;
      simCancel.s.social.pairOf[4] = bcPid;
      simCancel.s.mode[6] = uint8_t(Society::Mode::Chosen);
      auto& actB = Society::allocChosenActivity(simCancel.s,6);
      actB.type = uint8_t(Society::OptionType::Social); actB.kind = uint16_t(Society::SocialAction::Chat);
      const uint32_t abPid = 1;
      auto& ab = simCancel.s.social.pairs[abPid];
      ab.id = abPid; ab.action = Society::SocialAction::Chat; ab.phase = Society::PairedPhase::Approaching;
      ab.initiator = 5; ab.participants[0] = 5; ab.participants[1] = 6; ab.count = 2;
      ab.point = 0; ab.deadline = Society::SimTime(w.startTime()+600);
      simCancel.s.social.pairOf[5] = abPid;
      Society::syncActor(simCancel,5,{0,false}); // cancels A's approach
      check(simCancel.s.social.pairOf[6]==bcPid && simCancel.s.mode[6]==uint8_t(Society::Mode::Chosen),
            "cancelling approaching A must leave B's active B-C session intact");

      // 9g. Merchant becoming hostile or moving away before arrival must cancel trade execution.
      auto simMerch = Society::makeSim(w,cfg);
      Society::syncActor(simMerch,5,{0,false}); // Diego at WP_SQUARE (0)
      Society::syncActor(simMerch,0,{1,false}); // Cardif (0) at WP_TAVERN (1)
      simMerch.s.social.gold[5] = 40;
      const int32_t diegoGold0 = simMerch.s.social.gold[5];
      const int32_t cardifStock0 = simMerch.s.social.merchantFood[0];
      Society::DecisionBatch mb;
      Society::advanceToMenu(simMerch,mb,w.startTime()+30);
      size_t diegoRow = mb.size();
      uint16_t mealOpt = 0xFFFF;
      for(size_t r=0; r<mb.size(); ++r) {
        if(mb.npc[r]==5) {
          diegoRow = r;
          for(size_t j=0; j<mb.count[r]; ++j) {
            const auto& opt = mb.menu[r*mb.stride+j];
            if(mb.mask[r*mb.stride+j] && opt.type==Society::OptionType::Social &&
               opt.socialAction==Society::SocialAction::TradeBuyMeal && opt.targetNpc==0) {
              mealOpt = uint16_t(j);
              break;
              }
            }
          }
        }
      check(diegoRow<mb.size() && mealOpt!=0xFFFF,"Diego must see TradeBuyMeal option for Cardif");
      if(diegoRow<mb.size() && mealOpt!=0xFFFF) {
        std::vector<Society::Choice> ch;
        Society::teacher(simMerch,mb,ch);
        ch[diegoRow].option = mealOpt;
        Society::act(simMerch,ch);
        // Make Cardif hostile and move him away while Diego walks to WP_TAVERN!
        Society::upsertRelation(simMerch,0,5,80,-80,-60,0);
        Society::syncActor(simMerch,0,{3,false});
        runTo(simMerch,w.startTime()+120);
        check(simMerch.s.social.gold[5]==diegoGold0 && simMerch.s.social.merchantFood[0]==cardifStock0,
              "trade must not execute if merchant moved away or became hostile before arrival");
        }

      // 9h. Exported native resident must be excluded from social options until returnHome().
      auto simExp = Society::makeSim(w,cfg);
      const auto expT = Society::exportTraveler(simExp,6,6006); // export Lester (6)
      Society::DecisionBatch expB;
      Society::advanceToMenu(simExp,expB,w.startTime()+60);
      bool offersAbsent = false;
      for(size_t r=0; r<expB.size(); ++r)
        for(size_t j=0; j<expB.count[r]; ++j)
          if(expB.mask[r*expB.stride+j] && expB.menu[r*expB.stride+j].type==Society::OptionType::Social &&
             expB.menu[r*expB.stride+j].targetNpc==6)
            offersAbsent = true;
      check(!offersAbsent,"exported native resident must not be offered as a social target");
      Society::Patch transfer;
      transfer.kind = Society::PatchKind::TransferResource;
      transfer.npc = 5; transfer.otherNpc = 6; transfer.goldDelta = 10;
      Society::PatchResult result;
      Society::patch(simExp,{&transfer,1},{&result,1});
      check(result.status==Society::PatchRejectReason::InvalidNpc && simExp.s.social.gold[5]==30,
            "a transfer cannot debit an absent resident");
      transfer.otherNpc = 9999;
      Society::patch(simExp,{&transfer,1},{&result,1});
      check(result.status==Society::PatchRejectReason::InvalidNpc,"unknown resident cannot fund a transfer");
      Society::returnHome(simExp,6,expT,0);
      check((simExp.s.flags[6] & Society::Absent)==0,"returnHome must clear Absent flag");

      // 9i. Assigning a second CreateTask to the same executor must terminate the displaced first task.
      auto simTwo = Society::makeSim(w,cfg);
      Society::Patch pt1{}, pt2{};
      pt1.kind = pt2.kind = Society::PatchKind::CreateTask;
      pt1.npc  = pt2.npc  = 5;
      pt1.otherNpc = pt2.otherNpc = Society::PlayerId;
      pt1.subKind  = pt2.subKind  = uint8_t(Society::TaskKind::Directive);
      pt1.point    = pt2.point    = 0;
      pt1.minutes  = pt2.minutes  = 15;
      Society::PatchResult rt1{}, rt2{};
      Society::patch(simTwo,{&pt1,1},{&rt1,1});
      pt2.point = uint32_t(w.points.size());
      Society::patch(simTwo,{&pt2,1},{&rt2,1});
      check(rt2.status==Society::PatchRejectReason::InvalidArgs &&
            simTwo.s.social.activeTask[5]==rt1.createdId,"an invalid directive must not replace a valid task");
      pt2.point = 0;
      Society::patch(simTwo,{&pt2,1},{&rt2,1});
      check(simTwo.s.social.tasks[rt1.createdId].status==uint8_t(Society::TaskStatus::Failed) &&
            simTwo.s.social.tasks[rt2.createdId].status==uint8_t(Society::TaskStatus::Active),
            "second CreateTask must mark displaced first task Failed instead of stranding it Active");

      // 9j. Switching state right after a shift-boundary payout must not double-count dutyWorkSec.
      auto simDbl = Society::makeSim(w,cfg);
      runTo(simDbl,18*3600+1); // 06:00-18:00 guard (3) paid at 18:00
      const uint32_t workAfterPay = simDbl.s.social.dutyWorkSec[3];
      const int32_t  goldAt18     = simDbl.s.social.gold[3];
      runTo(simDbl,30*3600+60); // guard (3) is off-shift 18:00-06:00 -> must NOT be paid again at 06:00!
      check(workAfterPay==0 && simDbl.s.social.gold[3]<=goldAt18,
            "off-shift guard must not receive duplicate duty payout from pre-boundary work");

      // 9k + 9l. Mutually selected Chat while 600 cm apart (Diego at WP_SQUARE, Cardif at WP_TAVERN)
      // must stay Approaching until arrival, then activate with ZS_SMALLTALK.
      auto simMut = Society::makeSim(w,cfg);
      Society::DecisionBatch mutB;
      Society::advanceToMenu(simMut,mutB,w.startTime()+30);
      size_t r5 = mutB.size(), r0 = mutB.size();
      uint16_t o5 = 0xFFFF, o0 = 0xFFFF;
      for(size_t r=0; r<mutB.size(); ++r) {
        if(mutB.npc[r]==5) {
          r5 = r;
          for(size_t j=0; j<mutB.count[r]; ++j)
            if(mutB.mask[r*mutB.stride+j] && mutB.menu[r*mutB.stride+j].type==Society::OptionType::Social &&
               mutB.menu[r*mutB.stride+j].socialAction==Society::SocialAction::Chat &&
               mutB.menu[r*mutB.stride+j].targetNpc==0) { o5 = uint16_t(j); break; }
          }
        if(mutB.npc[r]==0) {
          r0 = r;
          for(size_t j=0; j<mutB.count[r]; ++j)
            if(mutB.mask[r*mutB.stride+j] && mutB.menu[r*mutB.stride+j].type==Society::OptionType::Social &&
               mutB.menu[r*mutB.stride+j].socialAction==Society::SocialAction::Chat &&
               mutB.menu[r*mutB.stride+j].targetNpc==5) { o0 = uint16_t(j); break; }
          }
        }
      check(r5<mutB.size() && r0<mutB.size() && o5!=0xFFFF && o0!=0xFFFF,
            "separated Diego and Cardif must see mutual Chat options");
      if(r5<mutB.size() && r0<mutB.size() && o5!=0xFFFF && o0!=0xFFFF) {
        const auto& chatOpt = mutB.menu[r5*mutB.stride+o5];
        check(chatOpt.state<w.stateNames.size() && w.stateNames[chatOpt.state]=="ZS_SMALLTALK",
              "Chat option must resolve ZS_SMALLTALK even when stateNames is not globally sorted");
        std::vector<Society::Choice> ch;
        Society::teacher(simMut,mutB,ch);
        ch[r5].option = o5;
        ch[r0].option = o0;
        Society::act(simMut,ch);
        const uint32_t pid = simMut.s.social.pairOf[5];
        check(pid!=Society::NoPair && simMut.s.social.pairOf[0]==pid &&
              simMut.s.social.pairs[pid].phase==Society::PairedPhase::Approaching,
              "mutually selected Chat while 600 cm apart must remain Approaching until rendezvous");
        runTo(simMut,simMut.s.now+300);
        check(simMut.s.social.pairs[pid].phase==Society::PairedPhase::Active &&
              w.stateNames[simMut.s.state[5]]=="ZS_SMALLTALK",
              "mutual Chat must become Active with ZS_SMALLTALK once participants meet");
        }

      // 9m. Instantaneous need jump from critical (0.125) to normal (0.875) via meal must emit NeedThreshold Up events.
      auto simThr = Society::makeSim(w,cfg);
      simThr.s.social.gold[5] = 40;
      const size_t nN = Society::needCount(w);
      simThr.s.needLevel[5*nN+0] = 0.125; // food critical (zone 2)
      simThr.s.needZones[5*((nN+3)/4)] = uint8_t((simThr.s.needZones[5*((nN+3)/4)] & ~3u) | 2u);
      Society::drainEvents(simThr);
      Society::DecisionBatch tb;
      Society::advanceToMenu(simThr,tb,w.startTime()+30);
      size_t tr5 = tb.size(); uint16_t mealJ = 0xFFFF;
      for(size_t r=0; r<tb.size(); ++r)
        if(tb.npc[r]==5) {
          tr5 = r;
          for(size_t j=0; j<tb.count[r]; ++j)
            if(tb.mask[r*tb.stride+j] && tb.menu[r*tb.stride+j].type==Society::OptionType::Social &&
               tb.menu[r*tb.stride+j].socialAction==Society::SocialAction::TradeBuyMeal) { mealJ = uint16_t(j); break; }
          }
      check(tr5<tb.size() && mealJ!=0xFFFF,"hungry Diego must see TradeBuyMeal");
      if(tr5<tb.size() && mealJ!=0xFFFF) {
        std::vector<Society::Choice> ch;
        Society::teacher(simThr,tb,ch);
        ch[tr5].option = mealJ;
        Society::act(simThr,ch);
        runTo(simThr,simThr.s.now+200); // Diego walks 600 cm to Cardif and eats meal
        const auto evs = Society::drainEvents(simThr);
        int up2 = 0, up1 = 0;
        for(const auto& e:evs)
          if(e.npc==5 && e.kind==Society::EventKind::NeedThreshold && e.reason==uint8_t(Society::NeedDirection::Up) && e.a==0) {
            if(e.b==2) ++up2;
            if(e.b==1) ++up1;
            }
        check(up2==1 && up1==1,"instantaneous meal food jump (0.125 -> 0.875) must emit Up(2) and Up(1) NeedThreshold events");
        }

      // 9n. Security: corrupted v4 checkpoint with out-of-bounds relOffset must be rejected before modifying sim.
      {
        auto simBad = Society::makeSim(w,cfg);
        runTo(simBad,w.startTime()+60);
        Society::drainEvents(simBad);
        simBad.s.social.relOffset[0] = uint32_t(simBad.s.social.relPool.size()) + 100u;
        const std::string badCkpt = Society::serialize(simBad); // validly checksummed, corrupted cross-ref!
        auto simTarget = Society::makeSim(w,cfg);
        bool rejected = false;
        try {
          Society::deserialize(simTarget,badCkpt);
          }
        catch(const std::invalid_argument&) {
          rejected = true;
          }
        check(rejected,"v4 checkpoint with out-of-bounds relOffset must be rejected");
      }

      // 9o. P1: Checkpoints containing Dead and Absent flags must serialize and deserialize cleanly.
      {
        auto simDA = Society::makeSim(w,cfg);
        runTo(simDA,w.startTime()+60);
        Society::syncActor(simDA,6,{0,true});          // Dead
        (void)Society::exportTraveler(simDA,5,5555);   // Absent
        Society::drainEvents(simDA);
        const std::string daCkpt = Society::serialize(simDA);
        auto simDA2 = Society::makeSim(w,cfg);
        Society::deserialize(simDA2,daCkpt);
        check((simDA2.s.flags[6] & Society::Dead)!=0 && (simDA2.s.flags[5] & Society::Absent)!=0,
              "checkpoint with Dead and Absent flags must restore cleanly");
      }

        // 9p. P2: Dead duty guard must not be woken by shift boundary at 18:00.
      {
        auto simDeadDuty = Society::makeSim(w,cfg);
        Society::syncActor(simDeadDuty,3,{2,true}); // kill Pablo (guard 3)
        Society::DecisionBatch ddb;
        Society::advanceToMenu(simDeadDuty,ddb,18*3600+60);
        bool deadAsked = false;
        for(uint32_t id:ddb.npc)
          if(id==3) deadAsked = true;
        check(!deadAsked,"dead DutyGroup guard must not be woken at 14:00 shift boundary");
      }

      // 9q. P2: DeliverNews without a belief must not complete Done; OverrideActivity(NoPoint) & food overflow rejected.
      {
        auto simMisc = Society::makeSim(w,cfg);
        Society::Patch dn{};
        dn.kind = Society::PatchKind::CreateTask; dn.npc = 6; dn.otherNpc = 5;
        dn.subKind = uint8_t(Society::TaskKind::DeliverNews); dn.point = 0; dn.minutes = 60; dn.goldDelta = 5;
        Society::PatchResult rdn{};
        Society::patch(simMisc,{&dn,1},{&rdn,1});
        runTo(simMisc,w.startTime()+30*60);
        check(simMisc.s.social.tasks[rdn.createdId].status!=uint8_t(Society::TaskStatus::Done),
              "DeliverNews without a valid belief must not complete Done");

        Society::Patch ov{};
        ov.kind = Society::PatchKind::OverrideActivity; ov.npc = 5; ov.point = Society::NoPoint;
        Society::PatchResult rov{};
        Society::patch(simMisc,{&ov,1},{&rov,1});
        check(rov.status==Society::PatchRejectReason::InvalidArgs,"OverrideActivity without waypoint must be rejected");

        simMisc.s.social.foodStock[5] = 16;
        simMisc.s.social.foodStock[6] = 2;
        Society::Patch tr{};
        tr.kind = Society::PatchKind::TransferResource; tr.npc = 5; tr.otherNpc = 6; tr.foodDelta = 2;
        Society::PatchResult rtr{};
        Society::patch(simMisc,{&tr,1},{&rtr,1});
        check(rtr.status==Society::PatchRejectReason::InvalidArgs &&
              simMisc.s.social.foodStock[5]==16 && simMisc.s.social.foodStock[6]==2,
              "food transfer exceeding recipient capacity 16 must be rejected without destroying food");
      }

      // 9r. P2: Importing traveler with foreign parentId must not alias destination task 0.
      {
        auto simSrc = Society::makeSim(w,cfg);
        auto simDst = Society::makeSim(w,cfg);
        Society::Patch pDst{};
        pDst.kind = Society::PatchKind::CreateTask; pDst.npc = 5; pDst.otherNpc = Society::PlayerId;
        pDst.subKind = uint8_t(Society::TaskKind::Directive); pDst.point = 0; pDst.minutes = 120;
        Society::PatchResult rDst{};
        Society::patch(simDst,{&pDst,1},{&rDst,1}); // destination task id 0
        auto trav = Society::exportTraveler(simSrc,6,7777);
        trav.activeTask.id = 0; trav.activeTask.parentId = 0; trav.activeTask.status = uint8_t(Society::TaskStatus::Active);
        trav.activeTask.kind = uint8_t(Society::TaskKind::Directive); trav.activeTask.targetObj = 0;
        trav.activeTask.deadline = Society::SimTime(w.startTime()+7200);
        const uint32_t gs = Society::importTraveler(simDst,trav,0,0);
        const uint32_t importedTid = simDst.s.social.activeTask[gs];
        check(importedTid!=Society::NoTask && simDst.s.social.tasks[importedTid].parentId==Society::NoTask,
              "imported traveler task must not alias foreign parentId into destination task pool");
      }

      // 9s. P2: SettleDebt must transfer owed gold and zero debt before completing Done.
      {
        auto simDebt = Society::makeSim(w,cfg);
        Society::upsertRelation(simDebt,6,5,100,+10,+10,-10,Society::RelActiveDebt); // Lester owes Diego 10g
        Society::upsertRelation(simDebt,5,6,100,+10,+10,+10,Society::RelActiveDebt);
        simDebt.s.social.gold[6] = 25;
        const int32_t diegoGold0 = simDebt.s.social.gold[5];
        Society::Patch pd{};
        pd.kind = Society::PatchKind::CreateTask; pd.npc = 6; pd.otherNpc = 5;
        pd.subKind = uint8_t(Society::TaskKind::SettleDebt); pd.point = 0; pd.minutes = 120; pd.goldDelta = 0;
        Society::PatchResult rpd{};
        Society::patch(simDebt,{&pd,1},{&rpd,1});
        runTo(simDebt,w.startTime()+30*60);
        const auto* r65 = Society::findRelation(simDebt,6,5);
        check(simDebt.s.social.tasks[rpd.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              r65!=nullptr && r65->debt==0 && simDebt.s.social.gold[5]>=diegoGold0+10,
              "SettleDebt must settle debt to 0 and transfer owed gold to creditor");
      }

      // 9t. P2: RespondAccept vs RespondDecline must produce distinct encoded option feature vectors;
      // CoverShift rejected; imported traveler task giver does not alias destination NPC slots.
      {
        auto simF = Society::makeSim(w,cfg);
        Society::DecisionBatch fb;
        fb.stride = w.config.decisions.menu;
        fb.npc.push_back(5);
        fb.cause.push_back(Society::CauseFreeEntry);
        fb.count.push_back(2);
        fb.menu.resize(fb.stride);
        fb.mask.resize(fb.stride,0);
        fb.menu[0].type = Society::OptionType::Social;
        fb.menu[0].socialAction = Society::SocialAction::RespondAccept;
        fb.menu[0].targetNpc = 6;
        fb.menu[1].type = Society::OptionType::Social;
        fb.menu[1].socialAction = Society::SocialAction::RespondDecline;
        fb.menu[1].targetNpc = 6;
        fb.mask[0] = fb.mask[1] = 1;
        Society::upsertRelation(simF,5,6,100,+100,+50,0);
        Society::encode(simF,fb);
        const auto lay = Society::featureLayout(w);
        const auto colIndex = [](const std::vector<std::string>& cols, const char* name) {
          const auto it = std::find(cols.begin(),cols.end(),name);
          check(it!=cols.end(),std::string("missing feature column ")+name);
          return it!=cols.end() ? size_t(it-cols.begin()) : size_t(0);
          };
        const size_t C = lay.options.size();
        const size_t affCol  = colIndex(lay.options,"social.rel.aff");
        const size_t foodCol = colIndex(lay.own,"social.food_stock");
        bool diff = false;
        for(size_t k=0; k<C; ++k)
          if(fb.options[k]!=fb.options[C+k]) diff = true;
        const float affPos = fb.options[affCol];
        const float food2  = fb.own[foodCol];
        Society::upsertRelation(simF,5,6,0,-200,0,0); // aff -> -100
        simF.s.social.foodStock[5] = 0;
        Society::encode(simF,fb);
        const float affNeg = fb.options[affCol];
        const float food0  = fb.own[foodCol];
        check(diff && affPos>0.5f && affNeg<-0.5f && food2>food0,
              "encode() must distinguish RespondAccept vs RespondDecline and encode target affinity & foodStock");

        Society::Patch pcs{};
        pcs.kind = Society::PatchKind::CreateTask; pcs.npc = 5;
        pcs.subKind = uint8_t(Society::TaskKind::CoverShift); pcs.point = 2; pcs.minutes = 60;
        Society::PatchResult rcs{};
        Society::patch(simF,{&pcs,1},{&rcs,1});
        check(rcs.status==Society::PatchRejectReason::InvalidArgs,"CoverShift task must be rejected until supported");
        pcs.subKind = 255;
        Society::patch(simF,{&pcs,1},{&rcs,1});
        check(rcs.status==Society::PatchRejectReason::InvalidArgs,"undefined TaskKind 255 must be rejected");

        auto simSrc2 = Society::makeSim(w,cfg);
        auto tr2 = Society::exportTraveler(simSrc2,6,8888);
        tr2.activeTask.id = 0; tr2.activeTask.giver = 5; tr2.activeTask.status = uint8_t(Society::TaskStatus::Active);
        tr2.activeTask.kind = uint8_t(Society::TaskKind::Directive); tr2.activeTask.targetObj = 0;
        tr2.activeTask.deadline = Society::SimTime(w.startTime()+7200);
        const uint32_t gs2 = Society::importTraveler(simF,tr2,0,0);
        check(simF.s.social.tasks[simF.s.social.activeTask[gs2]].giver==Society::NoNpc,
              "imported traveler task must not alias foreign giver into destination NPC slot");

        // 9u. Completing an exported task abroad and returning home must reconcile source task without double payout.
        auto simHome = Society::makeSim(w,cfg);
        auto simAbroad = Society::makeSim(w,cfg);
        Society::Patch ph{};
        ph.kind = Society::PatchKind::CreateTask; ph.npc = 5; ph.otherNpc = Society::PlayerId;
        ph.subKind = uint8_t(Society::TaskKind::Directive); ph.point = 0; ph.minutes = 180; ph.goldDelta = 5;
        Society::PatchResult rph{};
        Society::patch(simHome,{&ph,1},{&rph,1});
        auto tOut = Society::exportTraveler(simHome,5,9001);
        const uint32_t gAb = Society::importTraveler(simAbroad,tOut,0,0);
        runTo(simAbroad,w.startTime()+60*60); // completes Directive abroad (+5g)
        auto tBack = Society::exportTraveler(simAbroad,gAb,9001);
        Society::returnHome(simHome,5,tBack,0);
        check(simHome.s.social.activeTask[5]==Society::NoTask &&
              simHome.s.social.tasks[rph.createdId].status==uint8_t(Society::TaskStatus::Done),
              "returning traveler who completed task abroad must reconcile source task Done without re-executing");

        // 9v. P2: DeliverNews must clear BeliefTaskPinned on the listener's copy so it expires after TTL.
        auto simPin = Society::makeSim(w,cfg);
        Society::BeliefSlot hb{};
        hb.subject = 5; hb.object = 6; hb.timeMin = uint32_t(w.startTime()/60);
        hb.kind = uint8_t(Society::BeliefKind::Helped); hb.source = uint8_t(Society::BeliefSource::Saw); hb.strength = 200;
        Society::addBelief(simPin,6,hb);
        Society::Patch pdn{};
        pdn.kind = Society::PatchKind::CreateTask; pdn.npc = 6; pdn.otherNpc = 5;
        pdn.subKind = uint8_t(Society::TaskKind::DeliverNews); pdn.point = 0; pdn.minutes = 60; pdn.goldDelta = 0;
        Society::PatchResult rpdn{};
        Society::patch(simPin,{&pdn,1},{&rpdn,1});
        runTo(simPin,w.startTime()+30*60);
        const auto dstBl = Society::beliefsOf(simPin,5);
        check(!dstBl.empty() && (dstBl[0].flags & Society::BeliefTaskPinned)==0,
              "DeliverNews must not copy BeliefTaskPinned onto the listener's belief");

        // 9w. P2: Task given by guest (residentId 5005) must resolve residentId to guest slot and debit reward.
        auto simGst = Society::makeSim(w,cfg);
        auto simGstSrc = Society::makeSim(w,cfg);
        auto trG = Society::exportTraveler(simGstSrc,6,5005);
        trG.gold = 30;
        const uint32_t gSlot = Society::importTraveler(simGst,trG,0,0);
        const int32_t execGold0 = simGst.s.social.gold[5];
        Society::Patch pg{};
        pg.kind = Society::PatchKind::CreateTask; pg.npc = 5; pg.otherNpc = gSlot;
        pg.subKind = uint8_t(Society::TaskKind::Directive); pg.point = 0; pg.minutes = 120; pg.goldDelta = 10;
        Society::PatchResult rpg{};
        Society::patch(simGst,{&pg,1},{&rpg,1});
        runTo(simGst,w.startTime()+30*60);
        check(simGst.s.social.tasks[rpg.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              simGst.s.social.gold[gSlot]==20 && simGst.s.social.gold[5]>=execGold0+10,
              "guest-funded task reward must debit guest slot resolved via residentId");

        // 9x. P2: Anchored on-duty recipient with only RespondDecline allowed must decline immediately (not routine).
        auto simAnc = Society::makeSim(w,cfg);
        // Put Diego (5) at Pablo's gate post (wp 2) and send a Chat proposal directly to on-duty Pablo (3).
        simAnc.s.place[5] = 2;
        simAnc.s.place[3] = 2;
        Society::SocialProposal prop{};
        prop.fromNpc = 5; prop.action = Society::SocialAction::Chat; prop.point = 2; prop.pairId = 0;
        prop.expiresAt = Society::SimTime(w.startTime()+600);
        Society::PairedSession ps{};
        ps.id = 0; ps.action = Society::SocialAction::Chat; ps.phase = Society::PairedPhase::WaitingResponse;
        ps.initiator = 5; ps.participants[0] = 5; ps.participants[1] = 3; ps.count = 2; ps.point = 2;
        ps.deadline = prop.expiresAt;
        simAnc.s.social.pairs.push_back(ps);
        simAnc.s.social.pairOf[5] = 0;
        simAnc.s.social.proposals[3] = prop;
        simAnc.s.want[3] = Society::CauseFreeEntry;
        simAnc.s.asked.push_back(3);
        Society::drainEvents(simAnc);
        Society::DecisionBatch ab;
        Society::advanceToMenu(simAnc,ab,w.startTime());
        bool sawDeclineEv = false;
        for(const auto& ev:Society::drainEvents(simAnc))
          if(ev.kind==Society::EventKind::SocialResponded && ev.npc==3 && ev.reason==0)
            sawDeclineEv = true;
        check(sawDeclineEv && simAnc.s.social.stats.proposalsDeclined==1 &&
              simAnc.s.social.proposals.find(3)==simAnc.s.social.proposals.end(),
              "sole allowed RespondDecline for anchored guard must execute decline immediately instead of routine");

        // 9y. P2: Delegated DeliverNews completion must also unpin the parent executor's belief slot.
        auto simDel = Society::makeSim(w,cfg);
        Society::BeliefSlot db{};
        db.subject = 5; db.object = 6; db.timeMin = uint32_t(w.startTime()/60);
        db.kind = uint8_t(Society::BeliefKind::Helped); db.source = uint8_t(Society::BeliefSource::Saw); db.strength = 210;
        Society::addBelief(simDel,5,db);
        Society::Patch pPar{};
        pPar.kind = Society::PatchKind::CreateTask; pPar.npc = 5; pPar.otherNpc = 7;
        pPar.subKind = uint8_t(Society::TaskKind::DeliverNews); pPar.point = 0; pPar.minutes = 120;
        Society::PatchResult rPar{};
        Society::patch(simDel,{&pPar,1},{&rPar,1});
        // Delegate child task to NPC 6 (simulating finishPairedSession delegation).
        Society::addBelief(simDel,6,db);
        Society::Patch pCh{};
        pCh.kind = Society::PatchKind::CreateTask; pCh.npc = 6; pCh.otherNpc = 7;
        pCh.subKind = uint8_t(Society::TaskKind::DeliverNews); pCh.point = 0; pCh.minutes = 120; pCh.parentTask = rPar.createdId;
        Society::PatchResult rCh{};
        Society::patch(simDel,{&pCh,1},{&rCh,1});
        runTo(simDel,w.startTime()+45*60);
        const auto parBl = Society::beliefsOf(simDel,5);
        check(simDel.s.social.tasks[rPar.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              !parBl.empty() && (parBl[0].flags & Society::BeliefTaskPinned)==0,
              "delegated DeliverNews resolution must release BeliefTaskPinned on parent executor");

        // 9z. P2: Replacing active task mid-TaskWork must not complete the new task at the old destination.
        auto simSwap = Society::makeSim(w,cfg);
        Society::Patch pT1{};
        pT1.kind = Society::PatchKind::CreateTask; pT1.npc = 5; pT1.otherNpc = Society::PlayerId;
        pT1.subKind = uint8_t(Society::TaskKind::Directive); pT1.point = 4; pT1.minutes = 120; pT1.goldDelta = 0;
        Society::PatchResult rT1{};
        Society::patch(simSwap,{&pT1,1},{&rT1,1});
        runTo(simSwap,w.startTime()+2); // starts walking toward wp 4
        const int32_t gBefore = simSwap.s.social.gold[5];
        Society::Patch pT2{};
        pT2.kind = Society::PatchKind::CreateTask; pT2.npc = 5; pT2.otherNpc = Society::PlayerId;
        pT2.subKind = uint8_t(Society::TaskKind::Directive); pT2.point = 1; pT2.minutes = 120; pT2.goldDelta = 10;
        Society::PatchResult rT2{};
        Society::patch(simSwap,{&pT2,1},{&rT2,1});
        // Run until either T2 completes or 30m passes; verify when T2 completes, NPC is at wp 1 (not wp 4!).
        bool completedAtWrongWp = false;
        Society::DecisionBatch swb;
        const Society::Time swEnd = w.startTime()+30*60;
        while(simSwap.s.now<swEnd) {
          if(Society::advanceToMenu(simSwap,swb,swEnd)==0) break;
          std::vector<Society::Choice> ch;
          Society::teacher(simSwap,swb,ch);
          Society::act(simSwap,ch);
          if(simSwap.s.social.tasks[rT2.createdId].status==uint8_t(Society::TaskStatus::Done)) {
            if(simSwap.s.place[5]!=1) completedAtWrongWp = true;
            break;
            }
          }
        check(!completedAtWrongWp && simSwap.s.social.tasks[rT2.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              simSwap.s.social.gold[5]>=gBefore+10,
              "replacing Directive mid-approach must complete at new target waypoint, not old destination");

        // 9aa. P1: Steal failed approach against a moving victim must honor pair cooldown (no zero-time loop).
        auto simSt = Society::makeSim(w,cfg);
        // Make Diego (5) desperate & dishonest/greedy, Lester (6) walking toward Diego's point (wp 0) from afar.
        simSt.s.place[5] = 0;
        simSt.s.place[6] = 4;
        simSt.s.dest[6]  = 0;
        simSt.s.depart[6] = Society::SimTime(w.startTime());
        simSt.s.arrive[6] = Society::SimTime(w.startTime()+600);
        simSt.s.flags[6] |= Society::Moving;
        simSt.s.social.gold[5] = 0; simSt.s.social.foodStock[5] = 0;
        simSt.s.social.gold[6] = 50;
        const size_t nCnt = w.config.needs.id.size();
        simSt.s.needLevel[5*nCnt + 0] = 0.05; // critical hunger
        // Run 5 minutes with teacher: must complete without throwing zero-time decision loop!
        bool stOk = true;
        try { runTo(simSt,w.startTime()+300); } catch(...) { stOk = false; }
        check(stOk,"Steal against moving victim must honor failed-approach cooldown without zero-time loop");

        // 9ab. P2: Moving bystander already far from departure point must not witness theft there.
        auto simWit = Society::makeSim(w,cfg);
        simWit.s.place[5] = 0; // thief at wp 0
        simWit.s.place[6] = 0; // sleeping victim at wp 0
        // Put victim 6 asleep and witness 7 moving far away from wp 0 (70% of 1000cm+ road to wp 4).
        for(uint16_t st=0; st<w.stateRow.size(); ++st)
          if(w.stateRow[st]!=Society::NoState && w.config.states.asleep[w.stateRow[st]]) {
            simWit.s.state[6] = st;
            break;
            }
        simWit.s.place[7] = 0;
        simWit.s.dest[7]  = 4;
        simWit.s.depart[7] = Society::SimTime(w.startTime()-800);
        simWit.s.arrive[7] = Society::SimTime(w.startTime()+200);
        simWit.s.flags[7] |= Society::Moving;
        simWit.s.social.gold[5] = 0; simWit.s.social.foodStock[5] = 0;
        simWit.s.social.gold[6] = 40;
        // Ensure no other awake witnesses at wp 0 using public syncActor API.
        for(uint32_t u=0; u<8; ++u)
          if(u!=5 && u!=6 && u!=7 && simWit.s.place[u]==0)
            Society::syncActor(simWit,u,{2,false});
        // Trigger Steal directly at wp 0.
        Society::Option stealOpt{};
        stealOpt.type = Society::OptionType::Social;
        stealOpt.socialAction = Society::SocialAction::Steal;
        stealOpt.targetNpc = 6;
        stealOpt.point = 0;
        Society::DecisionBatch wb;
        wb.stride = w.config.decisions.menu;
        wb.npc.push_back(5); wb.cause.push_back(Society::CauseFreeEntry); wb.count.push_back(1);
        wb.menu.resize(wb.stride); wb.mask.resize(wb.stride,0);
        wb.menu[0] = stealOpt; wb.mask[0] = 1;
        simWit.s.batch = wb;
        Society::Choice sc{5,0,Society::Chooser::Teacher};
        Society::act(simWit,{&sc,1});
        check(simWit.s.social.stats.stealsAttempted==1 && simWit.s.social.stats.stealsCaught==0 &&
              Society::beliefsOf(simWit,7).empty(),
              "moving bystander already far from departure point must not witness theft at departure point");

        // 9ac. P2: Checkpoint with pending TaskWork whose taskId >= total NPC slots must deserialize cleanly.
        auto simCkT = Society::makeSim(w,cfg);
        Society::Patch pFill{};
        pFill.kind = Society::PatchKind::CreateTask; pFill.npc = 5; pFill.otherNpc = Society::PlayerId;
        pFill.subKind = uint8_t(Society::TaskKind::Directive); pFill.point = 4; pFill.minutes = 120;
        Society::PatchResult rFill{};
        for(int k=0; k<10; ++k)
          Society::patch(simCkT,{&pFill,1},{&rFill,1}); // creates taskId 9 (>= 8 NPC slots)
        runTo(simCkT,w.startTime()+2); // starts approaching wp 4 for TaskWork taskId 9
        Society::drainEvents(simCkT);
        const std::string ckT = Society::serialize(simCkT);
        auto simCkT2 = Society::makeSim(w,cfg);
        bool ckTOk = true;
        try { Society::deserialize(simCkT2,ckT); } catch(...) { ckTOk = false; }
        check(ckTOk && simCkT2.s.social.activeTask[5]==9,
              "checkpoint with pending TaskWork taskId >= resident count must deserialize cleanly");

        // 9ad. P2: Replacing an exported task abroad and completing the replacement must return Failed for original task.
        auto simHomeF = Society::makeSim(w,cfg);
        auto simAbrF  = Society::makeSim(w,cfg);
        Society::Patch pOrig{};
        pOrig.kind = Society::PatchKind::CreateTask; pOrig.npc = 5; pOrig.otherNpc = Society::PlayerId;
        pOrig.subKind = uint8_t(Society::TaskKind::Directive); pOrig.point = 4; pOrig.minutes = 180; pOrig.goldDelta = 10;
        Society::PatchResult rOrig{};
        Society::patch(simHomeF,{&pOrig,1},{&rOrig,1});
        auto tOutF = Society::exportTraveler(simHomeF,5,9002);
        const uint32_t gAbrF = Society::importTraveler(simAbrF,tOutF,0,0);
        // Replace abroad with a Directive at wp 0 and complete it before original deadline.
        Society::Patch pRep{};
        pRep.kind = Society::PatchKind::CreateTask; pRep.npc = gAbrF; pRep.otherNpc = Society::PlayerId;
        pRep.subKind = uint8_t(Society::TaskKind::Directive); pRep.point = 0; pRep.minutes = 60;
        Society::PatchResult rRep{};
        Society::patch(simAbrF,{&pRep,1},{&rRep,1});
        runTo(simAbrF,w.startTime()+15*60);
        auto tBackF = Society::exportTraveler(simAbrF,gAbrF,9002);
        Society::returnHome(simHomeF,5,tBackF,0);
        check(simHomeF.s.social.tasks[rOrig.createdId].status==uint8_t(Society::TaskStatus::Failed) &&
              simHomeF.s.social.activeTask[5]==Society::NoTask,
              "returning traveler whose exported task was replaced/failed abroad must mark source task Failed, not Done");

        // 9ae. P2: Purchased TradeBuyMeal must NOT consume the customer's personal foodStock when eating finishes.
        auto simMeal = Society::makeSim(w,cfg);
        simMeal.flows.resize(w.npcs.size());
        simMeal.s.place[5] = 1; // put Diego right at Cardif (WP_TAVERN)
        simMeal.s.social.foodStock[5] = 2;
        simMeal.s.social.gold[5] = 40;
        // Find ZS_STAND_EATING state index if present.
        uint16_t eatSt = 0;
        for(uint16_t st=0; st<w.stateNames.size(); ++st)
          if(w.stateNames[st]=="ZS_STAND_EATING") { eatSt = st; break; }
        Society::Option bmOpt{};
        bmOpt.type = Society::OptionType::Social;
        bmOpt.socialAction = Society::SocialAction::TradeBuyMeal;
        bmOpt.targetNpc = 0; bmOpt.point = 1; bmOpt.state = eatSt;
        Society::DecisionBatch bmb;
        bmb.stride = w.config.decisions.menu;
        bmb.npc.push_back(5); bmb.cause.push_back(Society::CauseFreeEntry); bmb.count.push_back(1);
        bmb.menu.resize(bmb.stride); bmb.mask.resize(bmb.stride,0);
        bmb.menu[0] = bmOpt; bmb.mask[0] = 1;
        simMeal.s.batch = bmb;
        Society::Choice bmc{5,0,Society::Chooser::Teacher};
        Society::act(simMeal,{&bmc,1});
        const auto& buyer = simMeal.flows[5];
        const auto& seller = simMeal.flows[0];
        check(buyer.mealsBought==1 && buyer.foodCost>0 && buyer.goldDelta()==simMeal.s.social.gold[5]-40 &&
              buyer.goldDelta()+seller.goldDelta()==0 && buyer.foodDelta()==0 && seller.shopDelta()==-1,
              "one meal must transfer the price and consume one shop portion");
        // Advance past the 15-min meal so it returns to routine and calls setState/socialOnNeedFilled!
        runTo(simMeal,w.startTime()+20*60);
        check(simMeal.s.social.stats.tradesMeal>=1 && simMeal.s.social.foodStock[5]>=2,
              "purchased TradeBuyMeal must not consume customer's personal foodStock upon returning to routine");

        // A meal selected before a transfer is charged only if food is still available on arrival.
        auto mealWorld = w;
        mealWorld.config.objectKinds.id[2] = "eat_home";
        mealWorld.socialIdx = {}; // invalidate precomputed SocialIndices after mutating objectKinds
        for(bool empty:{false,true}) {
          auto home = Society::makeSim(mealWorld,cfg);
          home.s.social.foodStock[5] = 1;
          Society::DecisionBatch first;
          Society::advanceToMenu(home,first,w.startTime());
          auto& batch = home.s.batch;
          batch = bmb;
          auto& o = batch.menu[0];
          o.type = Society::OptionType::Object; o.kind = 2; o.object = 3;
          o.point = 1; o.state = mealWorld.kindState[2];
          Society::act(home,{&bmc,1});
          if(empty) {
            Society::Patch debit;
            debit.kind = Society::PatchKind::TransferResource;
            debit.npc = 5; debit.foodDelta = -1;
            Society::PatchResult res;
            Society::patch(home,{&debit,1},{&res,1});
            check(res.status==Society::PatchRejectReason::Ok,"food must be available until arrival");
            }
          Society::advanceToMenu(home,first,w.startTime()+100);
          check(home.s.social.foodStock[5]==0 && (home.s.state[5]==mealWorld.kindState[2])!=empty,
                "only a resident with stock on arrival may eat");
          }

        // 9af. P2: NPC-targeted Directive carried abroad must be suspended (not turned into targetless free gold).
        auto simSuspHome = Society::makeSim(w,cfg);
        auto simSuspAbr  = Society::makeSim(w,cfg);
        Society::Patch pNpcDir{};
        pNpcDir.kind = Society::PatchKind::CreateTask; pNpcDir.npc = 5; pNpcDir.otherNpc = 7; // targetNpc = Hagen (7)
        pNpcDir.subKind = uint8_t(Society::TaskKind::Directive); pNpcDir.point = Society::NoPoint;
        pNpcDir.minutes = 180; pNpcDir.goldDelta = 10;
        Society::PatchResult rNpcDir{};
        Society::patch(simSuspHome,{&pNpcDir,1},{&rNpcDir,1});
        auto tSuspOut = Society::exportTraveler(simSuspHome,5,9003);
        const uint32_t gSusp = Society::importTraveler(simSuspAbr,tSuspOut,4,4);
        runTo(simSuspAbr,w.startTime()+15*60);
        check(simSuspAbr.s.social.activeTask[gSusp]==Society::NoTask && simSuspAbr.s.social.stats.tasksCompleted==0,
              "NPC-targeted Directive carried abroad must stay suspended rather than completing targetless");

        // 9ag. P2: OverrideActivity targeting a non-deciding resident (excluded guild) must be rejected.
        Society::World wEx = w;
        wEx.npcs.guild[6] = 59;
        wEx.npcDecider[6] = 0; // excluded guild non-deciding resident
        auto simEx = Society::makeSim(wEx,cfg);
        Society::Patch pEx{};
        pEx.kind = Society::PatchKind::OverrideActivity; pEx.npc = 6; pEx.point = 1; pEx.minutes = 30;
        Society::PatchResult rEx{};
        Society::patch(simEx,{&pEx,1},{&rEx,1});
        check(rEx.status==Society::PatchRejectReason::InvalidArgs,
              "OverrideActivity on a non-deciding resident must be rejected");

        // 9ah. P2: Importing a Directive into a different exported world (different exportHash) must suspend it.
        Society::World wAlien = w;
        wAlien.exportHash ^= 0x123456789ABCDEF0ULL;
        auto simAlienHome = Society::makeSim(w,cfg);
        auto simAlienDst  = Society::makeSim(wAlien,cfg);
        Society::Patch pAl{};
        pAl.kind = Society::PatchKind::CreateTask; pAl.npc = 5; pAl.otherNpc = Society::PlayerId;
        pAl.subKind = uint8_t(Society::TaskKind::Directive); pAl.point = 4; pAl.minutes = 120; pAl.goldDelta = 10;
        Society::PatchResult rAl{};
        Society::patch(simAlienHome,{&pAl,1},{&rAl,1});
        auto tAl = Society::exportTraveler(simAlienHome,5,9004);
        const uint32_t gAl = Society::importTraveler(simAlienDst,tAl,4,4);
        runTo(simAlienDst,w.startTime()+15*60);
        check(simAlienDst.s.social.activeTask[gAl]==Society::NoTask && simAlienDst.s.social.stats.tasksCompleted==0,
              "Directive imported into a different world must stay suspended rather than matching alien waypoint index");

        // 9ai. P2: Traveler who completed task abroad before deadline but returns after source deadline must reconcile Done.
        auto simLateHome = Society::makeSim(w,cfg);
        auto simLateAbr  = Society::makeSim(w,cfg);
        Society::Patch pLt{};
        pLt.kind = Society::PatchKind::CreateTask; pLt.npc = 5; pLt.otherNpc = Society::PlayerId;
        pLt.subKind = uint8_t(Society::TaskKind::Directive); pLt.point = 0; pLt.minutes = 60; pLt.goldDelta = 5;
        Society::PatchResult rLt{};
        Society::patch(simLateHome,{&pLt,1},{&rLt,1});
        auto tLtOut = Society::exportTraveler(simLateHome,5,9005);
        const uint32_t gLt = Society::importTraveler(simLateAbr,tLtOut,0,0);
        runTo(simLateAbr,w.startTime()+15*60); // completes before 60-min deadline
        auto tLtBack = Society::exportTraveler(simLateAbr,gLt,9005);
        runTo(simLateHome,w.startTime()+90*60); // home advances PAST the 60-min deadline while traveler is away!
        Society::returnHome(simLateHome,5,tLtBack,0);
        check(simLateHome.s.social.tasks[rLt.createdId].status==uint8_t(Society::TaskStatus::Done) &&
              simLateHome.s.social.activeTask[5]==Society::NoTask,
              "returning traveler who completed task abroad must reconcile Done even after home deadline fired");

        // 9aj. P2: JoinChat must check proximity to the active group's current point (reject moved group).
        auto simJoin = Society::makeSim(w,cfg);
        // Active chat group at WP_TAVERN (1) with Diego (5) & Cardif (0).
        Society::PairedSession grp{};
        grp.id = 0; grp.action = Society::SocialAction::Chat; grp.phase = Society::PairedPhase::Active;
        grp.initiator = 5; grp.participants[0] = 5; grp.participants[1] = 0; grp.count = 2;
        grp.point = 1; grp.deadline = Society::SimTime(w.startTime()+600);
        simJoin.s.social.pairs.push_back(grp);
        simJoin.s.social.pairOf[5] = 0;
        simJoin.s.social.pairOf[0] = 0;
        // Hagen (7) is at WP_SQUARE (0, 600cm away > NearPointCm) attempting JoinChat with target 5 at point 0.
        simJoin.s.place[7] = 0;
        Society::Option jOpt{};
        jOpt.type = Society::OptionType::Social; jOpt.socialAction = Society::SocialAction::JoinChat;
        jOpt.targetNpc = 5; jOpt.point = 0;
        Society::DecisionBatch jb;
        jb.stride = w.config.decisions.menu;
        jb.npc.push_back(7); jb.cause.push_back(Society::CauseFreeEntry); jb.count.push_back(1);
        jb.menu.resize(jb.stride); jb.mask.resize(jb.stride,0);
        jb.menu[0] = jOpt; jb.mask[0] = 1;
        simJoin.s.batch = jb;
        Society::Choice jc{7,0,Society::Chooser::Teacher};
        Society::act(simJoin,{&jc,1});
        check(simJoin.s.social.pairs[0].count==2 && simJoin.s.social.pairOf[7]==Society::NoPair,
              "JoinChat must reject joining an active group located beyond NearPointCm");

        // 9ak. P2: 4-hour start_aistate restart for a no-routine decider must not clobber an active chosen activity.
        Society::World wNoRt = w;
        wNoRt.npcs.routineBegin[8] = wNoRt.npcs.routineBegin[7]; // remove NPC 7's routine
        wNoRt.npcs.startState[7] = 0; // ZS_STAND_WP
        auto simNoRt = Society::makeSim(wNoRt,cfg);
        runTo(simNoRt,w.startTime()+4*3600-60);
        uint16_t sleepSt = 0;
        for(uint16_t st=0; st<wNoRt.stateRow.size(); ++st)
          if(wNoRt.stateRow[st]!=Society::NoState && wNoRt.config.states.asleep[wNoRt.stateRow[st]]) {
            sleepSt = st; break;
            }
        simNoRt.s.mode[7] = uint8_t(Society::Mode::Chosen);
        auto& actS = Society::allocChosenActivity(simNoRt.s,7);
        actS.type = uint8_t(Society::OptionType::Object); actS.kind = 0; actS.point = 1; actS.object = 1;
        actS.begin = Society::SimTime(simNoRt.s.now); actS.end = Society::SimTime(simNoRt.s.now+1800);
        actS.minEnd = actS.end;
        simNoRt.s.state[7] = sleepSt;
        runTo(simNoRt,w.startTime()+4*3600+30);
        check(simNoRt.s.state[7]==sleepSt,
              "4-hour start_aistate restart must not overwrite an active chosen activity state");

        // 9al. P2: merchantAvailable must reject a moving merchant at arrival (no remote trades).
        auto simMovM = Society::makeSim(w,cfg);
        simMovM.s.place[5] = 0; // Diego at WP_SQUARE
        simMovM.s.place[1] = 0; // Zuris departed WP_SQUARE
        simMovM.s.dest[1]  = 4;
        simMovM.s.depart[1] = Society::SimTime(w.startTime()-500);
        simMovM.s.arrive[1] = Society::SimTime(w.startTime()+500);
        simMovM.s.flags[1] |= Society::Moving;
        Society::Option tmOpt{};
        tmOpt.type = Society::OptionType::Social; tmOpt.socialAction = Society::SocialAction::TradeBuyMeal;
        tmOpt.targetNpc = 1; tmOpt.point = 0;
        Society::DecisionBatch tmb;
        tmb.stride = w.config.decisions.menu;
        tmb.npc.push_back(5); tmb.cause.push_back(Society::CauseFreeEntry); tmb.count.push_back(1);
        tmb.menu.resize(tmb.stride); tmb.mask.resize(tmb.stride,0);
        tmb.menu[0] = tmOpt; tmb.mask[0] = 1;
        simMovM.s.batch = tmb;
        Society::Choice tmc{5,0,Society::Chooser::Teacher};
        Society::act(simMovM,{&tmc,1});
        check(simMovM.s.social.stats.tradesMeal==0,
              "TradeBuyMeal must reject a moving merchant upon arrival");

        // 9am. P2: Perceived danger (ss.safety drop from crime beliefs) must elevate teacher safety action scores.
        auto simDan = Society::makeSim(w,cfg);
        Society::Patch pMur{};
        pMur.kind = Society::PatchKind::InjectBelief; pMur.npc = 5; pMur.otherNpc = 6;
        pMur.subKind = uint8_t(Society::BeliefKind::Murder); pMur.point = 0; pMur.strength = 250;
        Society::PatchResult rMur{};
        Society::patch(simDan,{&pMur,1},{&rMur,1});
        Society::patch(simDan,{&pMur,1},{&rMur,1}); // safety -> 5000 while safety need is still 1.0
        Society::DecisionBatch danB;
        Society::advanceToMenu(simDan,danB,w.startTime());
        std::vector<Society::Choice> danCh;
        Society::teacher(simDan,danB,danCh);
        bool pickedSafety = false;
        for(size_t r=0; r<danB.size(); ++r) {
          if(danB.npc[r]==5) {
            const auto& chosen = danB.menu[r*danB.stride + danCh[r].option];
            if(chosen.type==Society::OptionType::Social &&
               (chosen.socialAction==Society::SocialAction::SafetyShelter ||
                chosen.socialAction==Society::SocialAction::SafetyAlertGuard ||
                chosen.socialAction==Society::SocialAction::SafetyIntervene))
              pickedSafety = true;
            }
          }
        check(pickedSafety,"teacher must respond to perceived danger (ss.safety drop) with a safety action");

        // 9an. P2: Travel time while retaining a work-filling state must not be credited as work/production.
        std::string longRoadJson = SyntheticWorld;
        auto replAll = [](std::string& s, const std::string& from, const std::string& to) {
          for(size_t p=0; (p=s.find(from,p))!=std::string::npos; p+=to.size())
            s.replace(p,from.size(),to);
          };
        replAll(longRoadJson,"[0, 4, 800]","[0, 4, 250000]");
        replAll(longRoadJson,"[4, 0, 800]","[4, 0, 250000]");
        const auto wLong = Society::parseWorld(longRoadJson,SyntheticConfig);
        auto simTrv = Society::makeSim(wLong,cfg);
        simTrv.s.social.goodsStock[2] = 1; // Lobart starts at wp 4, move him to wp 0 so he walks 2500m to wp 4
        Society::syncActor(simTrv,2,{0,false});
        // Run until Lobart arrives at wp 4 after walking > 30 min game time.
        const Society::Time trvLim = wLong.startTime()+8*3600;
        while(simTrv.s.now<trvLim && simTrv.s.place[2]!=4) {
          Society::DecisionBatch tb;
          if(Society::advanceToMenu(simTrv,tb,simTrv.s.now+60)>0) {
            std::vector<Society::Choice> tc;
            Society::teacher(simTrv,tb,tc);
            Society::act(simTrv,tc);
            }
          }
        // Immediately syncActor right after arrival (0 stationary work time elapsed at wp 4).
        Society::syncActor(simTrv,2,{4,false});
        check(simTrv.s.place[2]==4 && simTrv.s.social.goodsStock[2]==1,
              "travel duration while retaining work state must not credit producer goodsStock upon arrival");

        // 9ao. P2: Resident with no stove/eat_home objects but reachable merchants must still have active food need.
        std::string noStoveJson = SyntheticWorld;
        replAll(noStoveJson,"\"scheme\": \"STOVE\"","\"scheme\": \"BENCH\"");
        const auto wNoStove = Society::parseWorld(noStoveJson,SyntheticConfig);
        const size_t fIdx = 0; // food is need 0 in social_config.json
        check(!wNoStove.needActive.empty() && wNoStove.needActive[5*wNoStove.config.needs.id.size()+fIdx]!=0,
              "merchant-dependent resident without stove objects must still have active food need");

        // 9ap. P2: Successive TransferResource patches with the same expectedSeq must reject the second as StaleSeq.
        auto simRev = Society::makeSim(w,cfg);
        simRev.s.social.gold[5] = 30;
        simRev.s.social.gold[6] = 30;
        const uint64_t rev0 = Society::socialRevision(simRev);
        Society::Patch pRev{};
        pRev.kind = Society::PatchKind::TransferResource; pRev.expectedSeq = rev0;
        pRev.npc = 5; pRev.otherNpc = 6; pRev.goldDelta = 10;
        Society::PatchResult rRev1{}, rRev2{};
        Society::patch(simRev,{&pRev,1},{&rRev1,1});
        Society::patch(simRev,{&pRev,1},{&rRev2,1});
        check(rRev1.status==Society::PatchRejectReason::Ok &&
              rRev2.status==Society::PatchRejectReason::StaleSeq &&
              simRev.s.social.gold[5]==40 && simRev.s.social.gold[6]==20,
              "second patch reusing the same expectedSeq after a resource write must be rejected as StaleSeq");

        // 9aq. P2: Salaried non-guard resident (e.g. mage/novice guild 4 without guard post) must earn work wages.
        Society::World wMage = w;
        wMage.npcs.guild[2] = 4; // Lobart as guild-4 mage/novice with work-filling farming routine (not in DutyGroup)
        auto simMage = Society::makeSim(wMage,cfg);
        const int32_t mageGold0 = simMage.s.social.gold[2];
        runTo(simMage,wMage.startTime()+12*3600);
        check(simMage.s.social.dutyGroupOf[2]==Society::NoDutyGroup && simMage.s.social.gold[2]>mageGold0,
              "salaried non-guard resident performing work-filling routine must earn wages");

        // Exhaust the budget while work and merchant activity continue.
        wMage.config.social.strictEconomy = true;
        // Both members can see the same last ration. Only the first arrival gets it.
        for(bool hiring:{false,true}) {
          auto shared = wMage;
          shared.config.social.households = true;
          shared.config.social.privateHiring = hiring;
          auto family = Society::makeSim(shared,cfg);
          family.flows.resize(shared.npcs.size());
          family.pantryTrial = true;
          family.soloPantry = true;
          auto& stock = family.s.social;
          const auto daily = [&] {
            stock.nextDailyAt = Society::detail::toSimTime(family.s.now);
            Society::detail::onSocialEvent(family,0);
            };
          Society::upsertRelation(family,5,6,100,+60,+30,0);
          Society::upsertRelation(family,6,5,100,-60,-30,0);
          daily();
          check(!stock.pool(5),"one willing member cannot enroll a neighbor");
          Society::upsertRelation(family,6,5,100,+100,+80,0);
          stock.foodStock[5] = stock.foodStock[6] = 0;
          stock.gold[5] = 0;
          stock.gold[6] = 30;
          daily();
          check(stock.homes[5].partner==6 && stock.homes[6].partner==5 && stock.homes[5].gold==6 &&
                stock.gold[6]==24 && stock.gold[5]==0 && stock.mealFunds(5)==6,
                "shared purchasing power remains distinct from personal income");
          auto diner = family;
          diner.s.place[5] = 1;
          diner.s.social.merchantFood[0] = 20;
          diner.s.batch = bmb;
          Society::act(diner,{&bmc,1});
          check(diner.s.social.gold[5]==0 && diner.s.social.homes[5].gold==0 &&
                diner.flows[5].homeGoldIn==6 && diner.flows[5].mealsBought==1,
                "a member with no income can use the purse for a meal");
          const auto field = uint16_t(std::find(shared.stateNames.begin(),shared.stateNames.end(),"ZS_PICK_FP")-
                                      shared.stateNames.begin());
          check(Society::homeGrower(family,5) && !Society::homeGrower(family,6),"one resident supplies the pantry");
          Society::detail::socialOnNeedFilled(family,5,field,3600);
          check(stock.homes[5].food==2 && !stock.foodCargo[5] && family.flows[5].homeWork==1 &&
                !family.flows[5].workPay && !Society::takeHomeRation(family,2),
                "unpaid field work produces two shared portions without a saleable lot");
          check(Society::takeHomeRation(family,6),"partner can use the crop");
          --stock.foodStock[6];
          check(stock.hasRation(5) && stock.hasRation(6) && Society::takeHomeRation(family,5) &&
                !Society::takeHomeRation(family,6) && !stock.homes[5].food,"last ration has one recipient");
          stock.homes[5].food = 1;
          Society::upsertRelation(family,6,5,100,-120,0,0);
          daily();
          check(!stock.pool(5) && !stock.pool(6) && stock.gold[5]==3 && stock.gold[6]==27 &&
                stock.foodStock[5]==2 && !stock.foodStock[6] && !Society::takeHomeRation(family,6),
                "withdrawal splits the purse and leaves the odd ration with the remaining member");
          check(family.flows[5].splitFood==1 && family.flows[6].splitFood==0 &&
                family.flows[5].splitGold==3 && family.flows[6].splitGold==3 &&
                family.flows[5].homeFoodIn==2 && family.flows[6].homeFoodIn==1 &&
                diner.flows[5].splitGold==0,"a property return is distinct from a meal withdrawal");
          Society::detail::socialOnNeedFilled(family,6,field,3600);
          check(stock.foodStock[6]==2 && family.flows[6].soloWork==1 && !family.flows[6].homeWork &&
                family.flows[6].foodMade==2 && !family.flows[6].harvested && !family.flows[6].workPay &&
                stock.gold[6]==27,"a newly single worker keeps the two portions instead of selling or earning wages");
          Society::upsertRelation(family,6,5,100,+120,+80,0);
          daily();
          check(stock.homes[5].partner==6 && stock.homes[5].food==2 && stock.foodStock[5]==1 &&
                stock.foodStock[6]==1 && family.flows[6].homeJoined==2 && family.flows[6].homeLeft==1 &&
                stock.gold[5]+stock.gold[6]+stock.homes[5].gold==30,
                "rejoining pools one existing portion per partner and preserves total money");

          if(hiring) {
            auto loss = Society::makeSim(shared,cfg);
            loss.flows.resize(shared.npcs.size());
            auto& ledger = loss.s.social;
            const uint32_t guard = ledger.dutyPhase[3]==0 ? 3 : 4;
            const auto mate = Society::dutyPartner(loss,guard);
            ledger.treasuryGold = 0;
            std::fill(ledger.gold.begin(),ledger.gold.end(),0); // No taxable surplus to restart payroll.
            ledger.foodStock[guard] = 0;
            ledger.foodStock[mate] = 2;
            ledger.careers[guard].missed = 3;
            ledger.dutyWorkSec[guard] = 3600;
            ledger.nextDailyAt = 18*3600;
            loss.s.now = 18*3600;
            Society::detail::onSocialEvent(loss,0);
            Society::detail::onSocialEvent(loss,guard);
            check(loss.flows[guard].leftService==1 && ledger.gold[guard]==0 &&
                  ledger.homes[guard].partner==mate && Society::takeHomeRation(loss,guard) &&
                  ledger.foodStock[mate]==1 && ledger.foodStock[guard]==1,
                  "a guard leaving unpaid service can still eat from a partner's contribution");
            }

          auto replay = Society::makeSim(shared,cfg);
          runTo(replay,replay.s.now+1);
          Society::drainEvents(replay);
          auto& homes = replay.s.social.homes;
          homes[5] = {6,1,6};
          homes[6].partner = 5;
          const auto saved = Society::serialize(replay);
          auto copy = Society::makeSim(shared,cfg);
          Society::deserialize(copy,saved);
          check(copy.s.social.homes==homes,"shared balances survive reload");
          runTo(copy,copy.s.now+3600);
          runTo(replay,replay.s.now+3600);
          const auto a = Society::drainEvents(copy);
          const auto b = Society::drainEvents(replay);
          const auto same = [](const Society::Event& x, const Society::Event& y) {
            return x.time==y.time && x.npc==y.npc && x.kind==y.kind && x.reason==y.reason &&
                   x.entry==y.entry && x.a==y.a && x.b==y.b && x.c==y.c;
            };
          check(!a.empty() && std::equal(a.begin(),a.end(),b.begin(),b.end(),same) &&
                copy.s.social.homes==homes && copy.s.social.gold==replay.s.social.gold &&
                copy.s.social.foodStock==replay.s.social.foodStock,"household replay remains deterministic");
          }
        // A shop buys two real harvests. The second payment stays locked after the first delivery.
        for(bool reserve:{false,true}) {
          auto market = wMage;
          auto& policy = market.config.social;
          policy.privateHiring = policy.supplyOrders = true;
          policy.foodReserve = policy.households = reserve;
          auto town = Society::makeSim(market,cfg);
          town.flows.resize(market.npcs.size());
          auto& store = town.s.social;
          store.merchantFood[0] = store.merchantFood[1] = 0;
          store.gold[0] = 50;
          store.gold[1] = 0;
          town.s.now += 3600;
          policy.harvestContracts = false;
          Society::detail::onSocialEvent(town,0);
          check(store.gold[0]==50 && !town.flows[0].postedAt, "disabled hiring locks no funds");
          policy.harvestContracts = true;
          Society::detail::onSocialEvent(town,0);
          auto& order = store.supply.at(0);
          const auto bid = order.wage;
          check(bid>0 && order.remaining==2 && store.gold[0]==50-2*bid &&
                town.flows[1].orderUnfunded==1 && !store.supply.at(1).remaining,
                "only a solvent shop can lock both payments");
          const auto actAtShop = [&](Society::Sim& test, Society::SocialAction action, uint8_t terms, uint32_t who=5, uint32_t shop=0) {
            Society::detail::socialOnPlaceChange(test,who,test.s.place[who],1);
            test.s.place[who] = 1;
            test.s.batch = bmb;
            test.s.batch.npc[0] = who;
            test.s.batch.menu[0].socialAction = action;
            test.s.batch.menu[0].targetNpc = shop;
            test.s.batch.menu[0].payloadSlot = terms;
            const Society::Choice choice{who,0,Society::Chooser::Teacher};
            Society::act(test,{&choice,1});
            };
          const auto sell = Society::SocialAction::TradeSellGoods;
          const auto field = uint16_t(std::find(market.stateNames.begin(),market.stateNames.end(),"ZS_PICK_FP")-
                                      market.stateNames.begin());
          if(!reserve) {
            {
            Society::ShopDemand history;
            // Each observation influences only the next day. A three-day drought clears the forecast.
            const int expected[] = {6,6,6,4,2,0,2,4,6};
            for(unsigned day=0;day<9;++day) {
              history.sold = day>=3 && day<6 ? 0 : 6;
              Society::DemandDay row;
              history.close(row);
              check(row.forecast==expected[day],"forecast follows a fall and recovery without future orders");
              }
            auto owner = town;
            owner.trackDemand = owner.planDemand = true;
            auto& plan = owner.demand[0];
            plan.own = true;
            plan.target = 4;
            owner.s.now += 3600;
            Society::detail::socialOnNeedFilled(owner,0,field,3600);
            Society::detail::socialOnNeedFilled(owner,0,field,3600);
            check(owner.s.social.merchantFood.at(0)==2 && owner.flows[0].ownLots==1 &&
                  owner.flows[0].harvested==1 && !owner.flows[0].workPay && plan.made==2,
                  "one owner block supplies the shelf once without wages or duplicate cargo");
            auto requests = town;
            requests.trackDemand = requests.planDemand = true;
            const auto meal = Society::SocialAction::TradeBuyMeal;
            requests.s.social.gold[6] = 40;
            actAtShop(requests,meal,0,6);
            actAtShop(requests,meal,0,6);
            const auto& observed = requests.demand.at(0);
            check(observed.refused.size()==1 && observed.refused.at(6)==1 && !observed.sold,
                  "repeated funded requests for an unavailable meal count once");
            requests.s.social.merchantFood[0] = 2;
            actAtShop(requests,meal,0,6);
            check(observed.refused.empty() && observed.sold==1 && requests.flows[0].shopMeals==1,
                  "serving a waiting buyer replaces the refusal with a single actual sale");
            requests.s.social.gold[5] = 0;
            actAtShop(requests,meal,0,5);
            requests.s.state[0] = sleepSt;
            actAtShop(requests,meal,0,6);
            check(observed.cash==1 && observed.closed==1 && observed.refused.empty() && observed.sold==1 &&
                  requests.s.social.merchantFood.at(0)==1,
                  "cash and service failures are distinct and add no funded demand");
            }
            auto shift = town;
            auto& ledger = shift.s.social;
            ledger.goodsStock[5] = ledger.foodCargo[5] = 1;
            const auto wallet = ledger.gold[5];
            actAtShop(shift,sell,uint8_t(Society::HireBase+bid));
            check(ledger.privateJobs.empty(),"a delivery contract excludes workers with unsold cargo");
            shift.fieldShift = true;
            actAtShop(shift,sell,uint8_t(Society::HireBase+bid));
            check(ledger.privateJobs.count(5) && ledger.gold[5]==wallet && !shift.flows[0].orderPaid,
                  "a funded field shift accepts a loaded worker without an advance");
            shift.s.now += 20*60;
            Society::detail::socialOnNeedFilled(shift,5,field,20*60);
            Society::detail::socialOnNeedFilled(shift,5,field,20*60);
            auto interrupted = shift;
            Society::syncActor(interrupted,0,{1,true});
            check(interrupted.s.social.privateJobs.empty() && interrupted.s.social.gold[5]==wallet+bid/3 &&
                  interrupted.flows[5].jobCoinIn==bid/3 && interrupted.flows[0].orderPaid==bid/3 &&
                  interrupted.flows[0].orderRefund==2*bid-bid/3 && interrupted.s.social.foodCargo[5]==1,
                  "closure pays overlapping minutes once and refunds unused escrow");
            shift.s.now += 40*60;
            Society::detail::socialOnNeedFilled(shift,5,field,40*60);
            check(ledger.privateJobs.empty() && ledger.hiredWorker.empty() && ledger.merchantFood.at(0)==2 &&
                  ledger.supply.at(0).remaining==1 && shift.flows[5].jobDone==1 && ledger.gold[5]==wallet+bid,
                  "one hour stocks the employer and pays the worker before any delivery or resale");
            actAtShop(shift,sell,Society::DeliverJob);
            check(shift.flows[0].orderPaid==bid && shift.flows[5].jobCoinIn==bid && !shift.flows[5].workPay &&
                  ledger.foodCargo[5]==1 && ledger.goodsStock[5]==1 && ledger.merchantFood.at(0)==2,
                  "a stale delivery cannot spend personal cargo or collect a second payment");
            const auto hireAtBid = uint8_t(Society::HireBase+bid);
            {
            // Identical two-shop order book. Only the visible menu and the retention bid vary.
            auto jobs = town;
            jobs.fieldShift = jobs.skilledShift = true;
            jobs.localOffers = Society::LocalOffers::Counter;
            policy.farmingSkill[market.npcs.id[5]] = 5;
            policy.farmingSkill[market.npcs.id[6]] = 1;
            jobs.s.social.gold[1] = 50;
            Society::detail::onSocialEvent(jobs,0);
            // A four-portion shelf would cancel the second slot after one master hour.
            jobs.planDemand = true;
            jobs.demand[0].target = jobs.demand[1].target = 8;
            Society::detail::socialOnPlaceChange(jobs,1,jobs.s.place[1],1);
            jobs.s.place[1] = 1;
            actAtShop(jobs,sell,hireAtBid);
            jobs.s.social.fieldTargets[5] = 4;
            jobs.s.now += 3600;
            Society::detail::socialOnNeedFilled(jobs,5,field,3600);
            const auto quotes = [&](Society::Sim& scene) {
              auto options = bmb;
              size_t count = 1;
              Society::detail::appendSocialOptions(scene,5,options,0,count,1,0,false);
              std::map<uint32_t,int> wages;
              for(size_t j=1;j<count;++j) {
                const auto& o = options.menu[j];
                if(options.mask[j] && o.socialAction==sell && o.payloadSlot>=Society::HireBase &&
                   o.payloadSlot<=Society::HireMax)
                  wages[o.targetNpc] = o.goldDelta;
                }
              return wages;
              };
            auto first = jobs;
            first.localOffers = Society::LocalOffers::Single;
            auto nearby = jobs;
            nearby.localOffers = Society::LocalOffers::Nearby;
            auto compare = jobs;
            compare.localOffers = Society::LocalOffers::Compare;
            auto busy = jobs;
            busy.counter.relief = 5;
            busy.counter.reserved = 24;
            busy.counter.opening = busy.s.now+3600;
            check(quotes(busy).empty(),"a funded counter duty rules out overlapping work");
            const auto single = quotes(first), both = quotes(compare), raised = quotes(jobs);
            check(single.size()==1 && single.count(0) && quotes(nearby)==both &&
                  both.size()==2 && both.at(0)==bid && both.at(1)==bid &&
                  raised.size()==2 && raised.at(0)==bid+1 && raised.at(1)==bid &&
                  jobs.s.social.gold[0]==50-2*bid && jobs.flows[0].orderLocked==2*bid,
                  "two reachable shops compete for the same worker without spending on a quote");
            auto empty = jobs;
            empty.s.social.gold[0] = 0;
            actAtShop(empty,sell,uint8_t(hireAtBid+1));
            check(empty.s.social.privateJobs.empty() && empty.flows[5].jobCoinIn==bid &&
                  empty.flows[0].orderLocked==2*bid,"a stale premium cannot borrow from wage escrow");
            auto keep = jobs;
            actAtShop(keep,sell,uint8_t(hireAtBid+1));
            keep.s.social.fieldTargets[5] = 4;
            keep.s.now += 3600;
            Society::detail::socialOnNeedFilled(keep,5,field,3600);
            check(keep.flows[5].jobCoinIn==2*bid+1 && keep.flows[0].orderLocked==2*bid+1 &&
                  keep.flows[0].orderPaid==2*bid+1 && keep.s.social.gold[0]==50-2*bid-1,
                  "one final-slot supplement is funded and paid once");
            actAtShop(jobs,sell,hireAtBid,5,1);
            actAtShop(jobs,sell,hireAtBid,5,0);
            check(jobs.s.social.privateJobs.size()==1 && jobs.s.social.hiredWorker.count(1) &&
                  jobs.flows[0].orderLocked==2*bid,"switching preserves the first wage without booking both jobs");
            jobs.s.now += 600;
            actAtShop(jobs,sell,hireAtBid,6,0);
            jobs.s.social.fieldTargets[5] = jobs.s.social.fieldTargets[6] = 4;
            jobs.s.now += 3000;
            Society::detail::socialOnNeedFilled(jobs,5,field,3600);
            jobs.s.now += 600;
            Society::detail::socialOnNeedFilled(jobs,6,field,3600);
            check(jobs.flows[5].jobCoinIn==2*bid && jobs.flows[6].jobCoinIn==bid &&
                  jobs.s.social.careers[5].experience==2 && jobs.s.social.careers[6].experience==1 &&
                  jobs.s.social.merchantFood[0]==6 && jobs.s.social.merchantFood[1]==4 &&
                  keep.s.social.merchantFood[0]==8 && jobs.flows[0].orderFilled==1 && jobs.flows[1].orderPaid==bid,
                  "the old shop hires a replacement and experience follows the departing worker");
            policy.farmingSkill.erase(market.npcs.id[6]);
            }
            // One paid hour, one tool and one personal cargo lot. Only initial farming skill varies.
            for(uint8_t skill:{uint8_t(1),uint8_t(5)}) {
              auto farm = town;
              farm.fieldShift = farm.skilledShift = true;
              auto& ss = farm.s.social;
              policy.farmingSkill[market.npcs.id[5]] = skill;
              ss.goodsStock[5] = 2;
              ss.foodCargo[5] = 1;
              ss.merchantFood[0] = policy.merchantTargetFood-3;
              actAtShop(farm,sell,hireAtBid);
              check(ss.privateJobs.empty(),"a skilled hour must reserve space for two complete lots");
              ss.merchantFood[0] = 0;
              actAtShop(farm,sell,hireAtBid);
              ss.fieldTargets[5] = 4;
              farm.s.now += 1800;
              Society::detail::socialOnNeedFilled(farm,5,field,1800);
              Society::detail::socialOnNeedFilled(farm,5,field,1800);
              check(ss.careers[5].practice==1800 && !ss.careers[5].experience && !farm.flows[5].jobCoinIn,
                    "overlapping field intervals count once and remain distinct from cash settlement");
              if(skill==1) {
                auto tired = farm;
                tired.depletionWork = true;
                Society::startEnergy(tired);
                tired.s.energy[5].workLevel = 7;
                tired.s.now += 1800;
                Society::detail::socialOnNeedFilled(tired,5,field,1800);
                check(tired.fieldWork.at({0,4})==189000+122850 && tired.flows[5].jobCoinIn==bid &&
                      tired.s.social.careers[5].experience==1 && tired.s.social.privateJobs.empty(),
                      "slower second half preserves the first half, pays and teaches the full shift");
                auto split = farm;
                split.s.social.fieldTargets[5] = 3;
                split.s.now += 1800;
                Society::detail::socialOnNeedFilled(split,5,field,1800);
                check(split.fieldWork.at({0,3})==189000 && split.fieldWork.at({0,4})==189000 &&
                      split.flows[5].jobCoinIn==bid && split.s.social.careers[5].experience==1 && !split.flows[5].fieldLots,
                      "moving between fields preserves both half lots and pays for the full hour");
                auto relay = farm;
                Society::syncActor(relay,5,{1,true});
                auto& crew = relay.s.social;
                check(relay.fieldWork.at({0,4})==189000 && !crew.merchantFood.at(0) && relay.flows[5].jobCoinIn==bid/2,
                      "the employer keeps a half lot at the field after the first worker leaves");
                actAtShop(relay,sell,hireAtBid,6);
                crew.fieldTargets[6] = 4;
                relay.s.now += 1800;
                Society::detail::socialOnNeedFilled(relay,6,field,1800);
                Society::syncActor(relay,6,{1,true});
                check(crew.merchantFood.at(0)==2 && relay.flows[6].fieldLots==1 && !relay.flows[6].jobDone &&
                      crew.careers[6].practice==1800 && relay.flows[6].jobCoinIn==bid/2,
                      "a replacement finishes the employer's lot without inheriting the first worker's practice");
                }
              farm.s.now += 1800;
              Society::detail::socialOnNeedFilled(farm,5,field,1800);
              Society::detail::socialOnNeedFilled(farm,5,field,3600);
              actAtShop(farm,sell,Society::DeliverJob);
              const int lots = skill==1 ? 1 : 2;
              check(ss.careers[5].experience==1 && !ss.careers[5].practice && ss.goodsStock[5]==2 && ss.foodCargo[5]==1 &&
                    farm.flows[5].jobCoinIn==bid && farm.flows[5].jobDone==1 && farm.flows[5].fieldLots==lots &&
                    farm.flows[0].goodsReceived==lots && ss.merchantFood.at(0)==2*lots,
                    "one hour grants one wage and one practice credit without taking cargo or converting tools");
              if(skill==1) {
                auto next = farm;
                actAtShop(next,sell,hireAtBid);
                next.s.social.fieldTargets[5] = 3;
                next.s.now += 3600;
                Society::detail::socialOnNeedFilled(next,5,field,3600);
                check(next.s.social.careers[5].experience==2 && next.fieldWork.at({0,3})==54000 &&
                      next.flows[5].fieldLots==2 && next.flows[5].jobCoinIn==2*bid,
                      "the next hour at a different field uses the worker's level two rate");
                }
              // Synthetic demand: a separate customer requests two or four meals at the posted prices.
              for(int demand:{2,4}) {
                auto sales = farm;
                sales.s.social.gold[6] = 40;
                for(int meal=0; meal<demand; ++meal)
                  actAtShop(sales,Society::SocialAction::TradeBuyMeal,0,6);
                const auto& shop = sales.flows[0];
                const int sold = std::min(demand,2*lots);
                check(bid==7 && shop.shopMeals==sold && shop.shopRevenue==7*sold && shop.salesTax==sold &&
                      shop.shopRevenue-shop.salesTax-shop.orderPaid==6*sold-bid &&
                      sales.s.social.merchantFood.at(0)==2*lots-sold && !shop.shopSpoiled,
                      "extra output increases realized margin only when a buyer takes it");
                }
              }
            // Same two funded shifts and field. Stop the second after 45 minutes.
            policy.farmingSkill[market.npcs.id[5]] = 1;
            policy.farmingSkill[market.npcs.id[6]] = 4;
            for(bool taught:{false,true}) {
              auto lesson = town;
              lesson.fieldShift = lesson.skilledShift = true;
              lesson.mentoring = taught;
              auto& ss = lesson.s.social;
              ss.gold[1] = 50;
              Society::detail::onSocialEvent(lesson,0);
              actAtShop(lesson,sell,hireAtBid);
              ss.fieldTargets[5] = ss.fieldTargets[6] = 4;
              lesson.s.state[6] = field;
              lesson.s.stateStart[6] = Society::SimTime(lesson.s.now);
              const auto tutorCash = ss.gold[6];
              if(taught) {
                auto split = lesson;
                split.s.now += 1800;
                Society::detail::socialOnNeedFilled(split,5,field,1800);
                Society::syncActor(split,5,{1,true});
                check(split.s.social.careers[5].practice==1800 && !split.s.social.careers[5].experience &&
                      !split.flows[6].jobCoinIn && split.flows[5].jobCoinIn==bid/2,
                      "interrupted instruction pays only completed ordinary practice");
                auto joined = lesson;
                joined.s.now += 1800;
                Society::detail::socialOnNeedFilled(joined,5,field,1800);
                joined.s.stateStart[6] += 2400;
                joined.s.now += 1800;
                Society::detail::socialOnNeedFilled(joined,5,field,1800);
                check(joined.s.social.careers[5].experience==2 && joined.flows[6].jobCoinIn==bid,
                      "a demonstration on the last visit can complete a split shift");
                auto capped = lesson;
                capped.s.social.careers[5].experience = 3;
                capped.s.now += 3600;
                Society::detail::socialOnNeedFilled(capped,5,field,3600);
                check(capped.s.social.careers[5].experience==4 && !capped.flows[6].jobCoinIn,
                      "practice reaching the skill cap needs no tuition");
                auto late = lesson;
                late.s.stateStart[6] += 2701;
                late.s.now += 3600;
                Society::detail::socialOnNeedFilled(late,5,field,3600);
                check(late.s.social.careers[5].experience==1 && !late.flows[6].jobCoinIn,
                      "a late tutor cannot claim the full hour");
                }
              lesson.s.now += 3600;
              Society::detail::socialOnNeedFilled(lesson,5,field,3600);
              Society::detail::socialOnNeedFilled(lesson,6,field,3600);
              check(ss.careers[5].experience==1+int(taught) && lesson.flows[5].fieldLots==1 &&
                    ss.gold[0]==50-2*bid-int(taught)*bid && ss.gold[6]==tutorCash+int(taught)*bid &&
                    lesson.flows[6].jobCoinIn==int(taught)*bid && lesson.flows[6].harvested==2*int(!taught),
                    "one tutor hour earns the fee or produces two personal lots, never both");
              for(bool leave:{false,true}) {
                auto next = lesson;
                auto& crew = next.s.social;
                const uint32_t owner = leave ? 1u : 0u;
                if(leave)
                  next.s.place[1] = 1;
                actAtShop(next,sell,hireAtBid,5,owner);
                crew.fieldTargets[5] = 4;
                next.s.now += 2700;
                Society::detail::socialOnNeedFilled(next,5,field,2700);
                Society::syncActor(next,5,{1,true});
                check(next.flows[5].jobCoinIn==12 && next.flows[5].fieldLots==1+int(taught) &&
                      crew.merchantFood.at(owner)==2*int(!leave)+2*int(taught) &&
                      next.flows[0].jobCoinOut==(leave ? 7 : 12)+int(taught)*bid,
                      "skill travels with the worker while training cost stays with the first shop");
                if(leave)
                  continue;
                for(int demand:{2,4}) {
                  auto sales = next;
                  sales.s.social.gold[6] = 40;
                  for(int i=0;i<demand;++i)
                    actAtShop(sales,Society::SocialAction::TradeBuyMeal,0,6);
                  const auto& shop = sales.flows[0];
                  const int sold = taught ? demand : 2;
                  check(shop.shopMeals==sold && shop.shopRevenue-shop.salesTax-shop.jobCoinOut==
                        6*sold-12-int(taught)*bid,"only sold output recovers tuition");
                  }
                }
              }
            policy.farmingSkill.erase(market.npcs.id[6]);
            policy.farmingSkill.erase(market.npcs.id[5]);
            // Same prepaid hour, with zero, one or two ready portions in the quote.
            for(uint8_t portions=0; portions<=2; ++portions) {
              auto village = market;
              auto& terms = village.config.social;
              terms.uniformStart = true;
              terms.startFood = 2;
              terms.foodLifetime = 3*3600;
              auto paid = Society::makeSim(village,cfg);
              paid.fieldShift = paid.matchedPay = true;
              paid.shiftRations = portions;
              paid.flows.resize(village.npcs.size());
              auto& stocks = paid.s.social;
              const int rate = 2*terms.baseMealPrice;
              const auto hire = uint8_t(Society::HireBase+rate);
              const int opening = stocks.gold[5];
              paid.s.now += 3600;
              Society::detail::onSocialEvent(paid,0);
              check(paid.flows[0].orderLocked==2*rate,"every payment form backs both hours with the same budget");
              if(portions==2) {
                auto shortShop = paid;
                Society::detail::takeFood(shortShop,Society::FoodStore::Personal,0);
                --shortShop.s.social.foodStock[0];
                actAtShop(shortShop,sell,hire);
                check(shortShop.s.social.privateJobs.empty() && shortShop.s.social.foodStock[0]==1 &&
                      shortShop.shiftEscrow.empty(),"one portion cannot fund a two-portion job");
                }
              actAtShop(paid,sell,hire);
              check(stocks.privateJobs.count(5) && stocks.foodStock[0]==2-portions && stocks.foodStock[5]==2,
                    "reserve the promised portions without advancing wages");
              if(portions==2) {
                auto stopped = paid;
                Society::syncActor(stopped,0,{1,true});
                check(stopped.shiftEscrow.empty() && stopped.s.social.foodStock[0]==2 &&
                      stopped.flows[0].orderRefund==2*rate,"cancelling before work releases cash and food");
                auto partial = paid;
                partial.s.now += 45*60;
                Society::detail::socialOnNeedFilled(partial,5,field,45*60);
                Society::syncActor(partial,0,{1,true});
                check(partial.s.social.foodStock[0]==1 && partial.s.social.foodStock[5]==3 &&
                      partial.s.social.gold[5]==opening+3 && !partial.flows[5].harvested &&
                      partial.shiftEscrow.empty(),"three quarters of an hour pay one portion and three coins");
                auto aged = paid;
                aged.s.now = village.startTime()+terms.foodLifetime;
                Society::detail::expireFood(aged);
                Society::detail::socialOnNeedFilled(aged,5,field,3600);
                check(aged.s.social.foodStock[5]==0 && aged.s.social.gold[5]==opening+rate &&
                      aged.shiftEscrow.empty(),"expired wages are replaced from reserved coins");
                Society::validateFoodDates(aged.s.social,aged.s.now,terms.foodLifetime);
                }
              paid.s.now += 3600;
              Society::detail::socialOnNeedFilled(paid,5,field,3600);
              const int coins = rate-portions*terms.baseMealPrice;
              check(stocks.gold[5]==opening+coins && stocks.foodStock[5]==2+portions &&
                    paid.flows[5].jobFoodIn==portions && paid.flows[0].jobFoodOut==portions &&
                    paid.flows[0].orderPaid==coins && stocks.merchantFood.at(0)==2 &&
                    paid.shiftEscrow.empty(),"each payment mix buys one harvest and pays the same total value");
              Society::validateFoodDates(stocks,paid.s.now,terms.foodLifetime);
              }
            }
          for(int lot=0; lot<2; ++lot) {
            actAtShop(town,sell,uint8_t(Society::HireBase+bid));
            check(store.privateJobs.count(5)==1,"sign a funded order");
            actAtShop(town,sell,Society::DeliverJob);
            check(town.flows[0].orderPaid==lot*bid,"no advance or duplicate pay");
            town.s.now += 20*60;
            Society::detail::socialOnNeedFilled(town,5,field,20*60);
            if(lot==0) {
              auto cancelled = town;
              Society::syncActor(cancelled,0,{1,true});
              check(cancelled.s.social.privateJobs.empty() && !cancelled.s.social.foodCargo[5] &&
                    !cancelled.flows[0].orderPaid && cancelled.flows[0].orderRefund==2*bid,
                    "closing the shop during work must release escrow without producing a lot");
              }
            town.s.now += 45*60;
            Society::detail::socialOnNeedFilled(town,5,field,40*60);
            if(lot==0) {
              auto road = town;
              Society::detail::socialOnPlaceChange(road,5,1,4);
              road.s.place[5] = 4;
              auto options = bmb;
              size_t count = 1;
              Society::detail::appendSocialOptions(road,5,options,0,count,4,market.config.decisions.travelLimit,false);
              check(road.flows[0].orderNoRoute==1,"a delivery beyond the travel budget is unavailable");
              count = 1;
              Society::detail::appendSocialOptions(road,5,options,0,count,4,0,false);
              road.s.batch = bmb;
              for(size_t j=1; j<count; ++j)
                if(options.menu[j].socialAction==sell && options.menu[j].payloadSlot==Society::DeliverJob)
                  road.s.batch.menu[0] = options.menu[j];
              check(road.s.batch.menu[0].payloadSlot==Society::DeliverJob && road.s.batch.menu[0].travel>0,
                    "reachable return journey offers the actual delivery");
              Society::act(road,{&bmc,1});
              check((road.s.flags[5] & Society::Moving) && road.s.arrive[5]>road.s.now &&
                    !road.flows[0].orderPaid,"selecting a delivery from the field starts a real unpaid walk");
              }
            actAtShop(town,sell,Society::DeliverJob);
            check(order.remaining==1-lot && town.flows[0].orderPaid==(lot+1)*bid &&
                  store.gold[0]==50-2*bid,"debit escrow exactly once per real delivery");
            if(lot==0) {
              auto late = town;
              late.s.now = order.deadline;
              Society::detail::onSocialEvent(late,0);
              check(late.flows[0].orderExpired==1 && late.flows[0].orderPartial==1 &&
                    late.flows[0].orderRefund==bid && late.s.social.gold[0]+late.flows[0].homeGoldOut==50-bid,
                    "timeout refunds only the unfilled part");
              auto stopped = town;
              Society::syncActor(stopped,0,{1,true});
              check(stopped.flows[0].orderCancelled==1 && stopped.flows[0].orderRefund==bid &&
                    !stopped.s.social.supply.count(0),"shop closure cancels the balance");
              }
            }
          actAtShop(town,sell,Society::DeliverJob);
          check(town.flows[0].orderFilled==1 && town.flows[0].orderPaid==2*bid &&
                order.reserve==int(reserve) && store.merchantFood[0]+order.reserve==4,
                "the reserve is carved from delivered food");
          if(reserve) {
            auto stale = town;
            stale.s.now = market.startTime()+7*Society::DaySeconds;
            Society::detail::onSocialEvent(stale,0);
            check(!stale.s.social.supply.at(0).reserve && stale.flows[0].reserveLost==1,
                  "weekly spoilage removes a real reserve portion");
            auto raid = town;
            raid.s.social.foodStock[5] = 0;
            for(uint32_t i=0; i<market.npcs.size(); ++i)
              if(i!=5)
                raid.s.state[i] = uint16_t(std::find(market.stateNames.begin(),market.stateNames.end(),"ZS_SLEEP")-
                                           market.stateNames.begin());
            actAtShop(raid,Society::SocialAction::Steal,0);
            check(raid.flows[0].reserveStolen==1 && !raid.s.social.supply.at(0).reserve &&
                  raid.s.social.foodStock[5]==1,"unwitnessed theft transfers a single portion");
            actAtShop(town,Society::SocialAction::TradeBuyMeal,0);
            check(order.reserve==1 && store.merchantFood[0]==2,"buyers cannot draw the reserve directly");
            actAtShop(town,Society::SocialAction::TradeBuyMeal,0);
            check(!order.reserve && store.merchantFood[0]==2 && town.flows[0].reserveOut==1,
                  "the shop releases only enough to restore two portions");
            }

          auto reload = Society::makeSim(market,cfg);
          runTo(reload,reload.s.now+1);
          Society::drainEvents(reload);
          reload.s.social.supply[0] = {reload.s.now+3600,bid,1,uint8_t(reserve)};
          auto copy = Society::makeSim(market,cfg);
          Society::deserialize(copy,Society::serialize(reload));
          const auto& restored = copy.s.social.supply.at(0);
          check(restored.remaining==1 && restored.wage==bid && restored.reserve==int(reserve) &&
                restored.deadline==reload.s.now+3600,"checkpoint preserves partial order and reserve");
          }
        wMage.config.social.privateHiring = true;
        {
        const auto crop = uint16_t(std::find(wMage.stateNames.begin(),wMage.stateNames.end(),"ZS_PICK_FP")-
                                   wMage.stateNames.begin());
        for(int scenario=0; scenario<5; ++scenario) {
          auto jobs = Society::makeSim(wMage,cfg);
          jobs.flows.resize(wMage.npcs.size());
          jobs.traceMarket = true;
          auto& ledger = jobs.s.social;
          ledger.gold[0] = scenario==1 ? 0 : 50;
          ledger.foodStock[0] = 4;
          ledger.foodStock[5] = 0;
          ledger.merchantFood[0] = 0;
          ledger.merchantFood[1] = 20;
          ledger.careers[5].experience = 1;
          Society::detail::socialOnPlaceChange(jobs,5,jobs.s.place[5],1);
          jobs.s.place[5] = 1;
          auto options = bmb;
          size_t count = 1;
          Society::detail::appendSocialOptions(jobs,5,options,0,count,1,0,false);
          uint8_t offer = 0;
          for(size_t j=1; j<count; ++j)
            if(options.menu[j].socialAction==Society::SocialAction::TradeSellGoods && options.menu[j].targetNpc==0)
              offer = options.menu[j].payloadSlot;
          check(offer>=Society::HireBase && (offer==Society::HireBase)==(scenario==1),"funded harvest quote");
          const auto order = [&](uint8_t terms, uint32_t shop=0) {
            jobs.s.batch = bmb;
            jobs.s.batch.menu[0].targetNpc = shop;
            jobs.s.batch.menu[0].socialAction = Society::SocialAction::TradeSellGoods;
            jobs.s.batch.menu[0].payloadSlot = terms;
            Society::act(jobs,{&bmc,1});
            };
          if(scenario==2)
            ledger.gold[0] = 0;
          order(offer);
          if(scenario==2) {
            check(ledger.privateJobs.empty() && jobs.flows[5].jobRejected==1,"cannot substitute food for quoted cash");
            continue;
            }
          check(ledger.privateJobs.count(5) && !jobs.flows[5].goldDelta(),"agree without advance payment");
          if(!ledger.privateJobs.count(5))
            continue;
          if(scenario==0) {
            auto checkpoint = jobs;
            runTo(checkpoint,checkpoint.s.now+1);
            Society::drainEvents(checkpoint);
            Society::detail::socialOnNeedFilled(checkpoint,5,crop,1800);
            auto copy = Society::makeSim(wMage,cfg);
            Society::deserialize(copy,Society::serialize(checkpoint));
            const auto& restored = copy.s.social.privateJobs.at(5);
            check(restored.wage==offer-Society::HireBase && restored.worked==1 && restored.creditedUntil==copy.s.now &&
                  copy.s.social.hiredWorker.at(0)==5 && copy.s.social.careers[5].experience==1,
                  "only work since signing may survive checkpoint reload");
            Society::detail::socialOnNeedFilled(copy,5,crop,1800);
            check(restored.worked==1,"replaying an interval after reload must not double credit work");
            copy.s.social.privateJobs.at(5).creditedUntil++;
            bool rejected = false;
            try {
              (void)Society::serialize(copy);
              }
            catch(const std::invalid_argument&) {
              rejected = true;
              }
            check(rejected,"future contract credit must be rejected");
            }
          jobs.s.now += 1800;
          Society::detail::socialOnNeedFilled(jobs,5,crop,1800);
          check(!ledger.foodCargo[5] && ledger.privateJobs.at(5).worked==1800 && !ledger.fieldProgress.count(5),
                "private work must not credit the worker's personal field");
          if(scenario==3) {
            jobs.s.now = ledger.privateJobs.at(5).deadline;
            Society::detail::onSocialEvent(jobs,5);
            check(ledger.privateJobs.empty() && jobs.flows[5].jobLapsed==1,"unfinished order expires once");
            ledger.merchantFood[1] = 0;
            ledger.gold[1] = 50;
            Society::detail::socialOnPlaceChange(jobs,1,jobs.s.place[1],1);
            jobs.s.place[1] = 1;
            order(offer,1);
            jobs.s.now += 1800;
            Society::detail::socialOnNeedFilled(jobs,5,crop,1800);
            check(ledger.privateJobs.count(5) && ledger.privateJobs.at(5).employer==1 &&
                  ledger.privateJobs.at(5).worked==1800 && !ledger.foodCargo[5],
                  "the next employer must not inherit expired work");
            continue;
            }
          jobs.s.now += 600;
          Society::detail::socialOnNeedFilled(jobs,5,crop,1800);
          check(ledger.privateJobs.at(5).worked==2400 && !ledger.foodCargo[5],"credit only the non-overlapping tail");
          jobs.s.now += 2400;
          Society::detail::socialOnNeedFilled(jobs,5,crop,1200);
          Society::detail::socialOnNeedFilled(jobs,5,crop,1200);
          check(ledger.foodCargo[5]==1 && !jobs.flows[5].workPay && !ledger.privateJobs.at(5).worked &&
                !ledger.privateJobs.at(5).creditedUntil,"one order produces once without public pay");
          if(scenario==4)
            ledger.gold[0] = 0;
          order(Society::DeliverJob);
          const auto& f = jobs.flows[5];
          if(scenario==4) {
            check(f.jobLapsed==1 && !f.jobDone && ledger.foodCargo[5]==1,"failed payment leaves the crop with worker");
            continue;
            }
          check(!jobs.jobObservations.empty() && std::string(jobs.jobObservations.back().event)=="paid" &&
                jobs.jobObservations.back().wage==offer-Society::HireBase,"trace the agreed payment on delivery");
          check(f.jobDone==1 && ledger.merchantFood[0]==2 && !ledger.foodCargo[5] &&
                f.jobCoinIn==offer-Society::HireBase && f.jobCoinIn==jobs.flows[0].jobCoinOut &&
                f.jobFoodIn==scenario && f.jobFoodIn==jobs.flows[0].jobFoodOut &&
                f.learned==1 && ledger.careers[5].experience==2,"settle agreed terms once and gain experience");
          }
        {
          auto village = Society::makeSim(wMage,cfg);
          village.flows.resize(wMage.npcs.size());
          auto& stock = village.s.social;
          village.exportBudget = 6;
          stock.goodsStock[5] = stock.foodCargo[5] = 3;
          stock.foodStock[5] = 2;
          stock.gold[5] = 0;
          village.s.now = wMage.startTime()+7*Society::DaySeconds;
          Society::detail::onSocialEvent(village,0);
          const auto& sales = village.flows[5];
          check(!village.exportBudget && stock.gold[5]==6 && sales.exportRevenue==6 && sales.goodsRevenue==6 &&
                sales.exportLots==1 && sales.goodsSold==1 && !sales.cargoSold && sales.cargoSpoiled==1 &&
                stock.foodCargo[5]==1 && stock.goodsStock[5]==1 && stock.foodStock[5]==2,
                "collection pays once for raw surplus before ordinary spoilage");
          stock.goodsStock[5] = stock.foodCargo[5] = 3;
          village.s.now += 7*Society::DaySeconds;
          Society::detail::onSocialEvent(village,0);
          check(stock.foodCargo[5]==2 && sales.exportLots==1,"an empty outside purse cannot buy another lot");
        }
        {
          auto port = wMage;
          port.config.social.supplyOrders = true;
          port.config.social.merchantTargetFood = 24;
          const int reserve = port.config.social.merchantTargetFood/4;
          auto village = Society::makeSim(port,cfg);
          village.flows.resize(port.npcs.size());
          village.portTrade = village.portHiring = true;
          village.exportBudget = Society::Sim::ExportPurse;
          auto& stock = village.s.social;
          stock.merchantFood[0] = stock.merchantFood[1] = reserve+4;
          stock.gold[0] = 50;
          const auto day = [&](Society::Sim& town, int d) {
            town.s.now = port.startTime()+d*Society::DaySeconds;
            Society::detail::onSocialEvent(town,0);
            };
          auto last = village;
          last.traceMarket = true;
          last.traders[0].coins = 10;
          last.exportBudget = 310;
          day(last,6);
          last.s.social.merchantFood[0] = reserve;
          day(last,7);
          check(std::count_if(last.marketObservations.begin(),last.marketObservations.end(),[](const auto& m) {
                  return std::string_view(m.kind)=="port_expire";
                })==1 && last.traders[0].coins==10,"only funded lots can expire on a missed sale");
          auto hiring = village;
          hiring.s.social.merchantFood[0] = reserve;
          const auto wage = Society::goodsPrice(hiring,0);
          auto unfunded = hiring;
          unfunded.s.social.gold[0] = 2*wage-1;
          day(unfunded,6);
          check(!unfunded.flows[0].orderLocked && unfunded.s.social.gold[0]==2*wage-1,
                "a future shipment cannot fund missing wages");
          auto backed = hiring;
          backed.portAdvance = backed.fieldShift = true;
          auto& ledger = backed.s.social;
          ledger.gold[0] = wage-1;
          day(backed,6);
          const int advance = wage+1;
          check(ledger.supply.at(0).remaining==2 && !ledger.gold[0] && backed.flows[0].portAdvanced==advance &&
                backed.traders[0].coins==300-advance && backed.exportBudget==Society::Sim::ExportPurse-advance,
                "the port buyer advances only the two-wage shortfall into escrow");
          auto idle = backed;
          day(idle,7);
          check(idle.flows[0].portReturned==advance && !idle.flows[0].portOffset && !idle.flows[0].portLoss &&
                idle.traders[0].coins==300 && idle.exportBudget==Society::Sim::ExportPurse &&
                idle.s.social.gold[0]==wage-1 && !idle.s.social.supply.at(0).remaining,
                "unused escrow returns the advance and the shop's own contribution");
          Society::detail::socialOnPlaceChange(backed,5,backed.s.place[5],backed.s.place[0]);
          backed.s.place[5] = backed.s.place[0];
          backed.s.batch = bmb;
          backed.s.batch.menu[0].point = backed.s.place[0];
          backed.s.batch.menu[0].socialAction = Society::SocialAction::TradeSellGoods;
          backed.s.batch.menu[0].payloadSlot = uint8_t(Society::HireBase+wage);
          Society::act(backed,{&bmc,1});
          backed.s.now += 3600;
          Society::detail::socialOnNeedFilled(backed,5,crop,3600);
          check(backed.flows[5].jobCoinIn==wage && ledger.merchantFood[0]==reserve+2 &&
                ledger.supply.at(0).remaining==1,"a single paid shift leaves one wage unspent");
          auto departed = backed;
          Society::syncActor(departed,0,{1,true});
          day(departed,7);
          check(departed.flows[0].portReturned==wage && departed.flows[0].portLoss==1 &&
                !departed.portOutstanding && departed.flows[5].jobCoinIn==wage && departed.traders[0].coins==299,
                "a departed seller releases unused escrow and the trader absorbs only earned wages");
          for(bool late:{false,true}) {
            auto settled = backed;
            day(settled,late ? 8 : 7);
            const auto& flow = settled.flows[0];
            const int cost = late ? 1 : 10;
            check(flow.portReturned==wage && flow.portOffset==int(!late) && flow.portLoss==int(late) &&
                  settled.s.social.gold[0]==(late ? 0 : 9) && settled.traders[0].coins==300-cost &&
                  settled.exportBudget==Society::Sim::ExportPurse-cost && !settled.s.social.supply.at(0).remaining,
                  "refund the buyer first, then offset the spent coin against the sale or charge it as a loss");
            }
          day(hiring,6);
          check(hiring.s.social.supply.at(0).remaining==2 && hiring.flows[0].orderLocked==2*wage &&
                hiring.s.social.gold[0]==50-2*wage,"a port shortfall locks two wages from the shop wallet");
          day(village,6);
          check(village.portShop==0 && stock.gold[0]==50 && !village.flows[0].orderLocked,
                "a stocked port shop can accept an order without hiring or advance payment");
          for(int surplus:{1,3,4}) {
            auto pickup = village;
            auto& seller = pickup.s.social;
            seller.merchantFood[0] = reserve+surplus;
            day(pickup,7);
            const int lots = surplus/2;
            const int paid = lots==2 ? 19 : lots*10;
            check(pickup.portShop==Society::NoNpc && pickup.flows[0].portLots==lots &&
                  pickup.flows[0].exportRevenue==paid && seller.merchantFood[0]==reserve+surplus-2*lots &&
                  seller.gold[0]==50+paid && pickup.exportBudget==Society::Sim::ExportPurse-paid &&
                  pickup.traders[0].coins==300-paid && pickup.traders[0].lots==lots && pickup.traders[1].coins==300,
                  "the first trader pays only for whole pairs above the local reserve");
            }
          day(village,8);
          check(village.portShop==Society::NoNpc && !village.flows[0].portLots && stock.merchantFood[0]==reserve+4 &&
                stock.gold[0]==50 && village.exportBudget==Society::Sim::ExportPurse,
                "missing a pickup releases the order without a late transfer");
          day(village,13);
          day(village,14);
          check(village.traders[0].coins==300 && village.traders[1].lots==2 && village.traders[1].coins==281,
                "the next week's shipment draws on the second trader's own purse");
        }
        {
          auto village = Society::makeSim(wMage,cfg);
          village.flows.resize(wMage.npcs.size());
          village.advanceExport = true;
          village.exportBudget = 6;
          auto& stock = village.s.social;
          stock.gold[0] = stock.gold[1] = stock.gold[5] = 0;
          stock.goodsStock[5] = stock.foodCargo[5] = 2;
          stock.foodStock[5] = 2;
          village.s.now = wMage.startTime()+6*Society::DaySeconds;
          Society::detail::onSocialEvent(village,0);
          const auto due = village.s.now+Society::DaySeconds;
          check(village.exportOrders.size()==1 && village.exportOrders.count(5) && village.exportOrders.at(5)==6 &&
                village.exportDue==due && village.exportBudget==6 && !stock.gold[5] && stock.foodCargo[5]==1,
                "one funded pickup reserves the purse without paying or preventing daily spoilage");
          auto shortfall = village;
          shortfall.s.now = due;
          Society::detail::onSocialEvent(shortfall,0);
          check(shortfall.exportOrders.empty() && shortfall.exportBudget==6 && !shortfall.flows[5].exportLots &&
                shortfall.flows[5].cargoSpoiled==2,"an unmet order leaves the last lot to local spoilage");
          auto open = village;
          open.keepExportLot = false;
          open.s.now = due;
          Society::detail::onSocialEvent(open,0);
          check(open.flows[5].exportLots==1 && !open.s.social.foodCargo[5] && !open.exportBudget,
                "without a local reserve the same pickup can buy the last lot");
          village.s.now += 3600;
          Society::detail::socialOnNeedFilled(village,5,crop,3600);
          check(stock.foodCargo[5]==2 && village.flows[5].harvested==1 && !stock.gold[5],
                "advance demand supports a second lot only after real unpaid field work");
          for(bool late:{false,true}) {
            auto failed = village;
            if(!late)
              failed.s.social.foodStock[5] = 1;
            failed.s.now = due+(late ? Society::DaySeconds : 0);
            Society::detail::onSocialEvent(failed,0);
            check(failed.exportOrders.empty() && failed.exportBudget==6 && !failed.s.social.gold[5] &&
                  !failed.flows[5].exportLots && failed.s.social.foodCargo[5]==1,
                  "cancellation or missed pickup releases the bid without taking goods");
            }
          village.s.now = due;
          Society::detail::onSocialEvent(village,0);
          check(village.exportOrders.empty() && !village.exportBudget && stock.gold[5]==6 &&
                village.flows[5].exportLots==1 && !stock.foodCargo[5] && village.flows[5].cargoSpoiled==2,
                "pickup pays exactly once before the retained lot spoils");
          village.s.now += 6*Society::DaySeconds;
          stock.goodsStock[5] = stock.foodCargo[5] = 2;
          Society::detail::onSocialEvent(village,0);
          check(village.exportOrders.empty() && village.flows[5].exportLots==1,
                "an exhausted buyer cannot place next week's order");
        }
        auto replacement = Society::makeSim(wMage,cfg);
        replacement.flows.resize(wMage.npcs.size());
        for(auto shop:{0u,1u})
          Society::syncActor(replacement,shop,{0,true});
        auto& ledger = replacement.s.social;
        ledger.gold[5] = ledger.gold[6] = 100;
        ledger.foodStock[6] = 0;
        ledger.nextDailyAt = Society::detail::toSimTime(replacement.s.now);
        Society::detail::onSocialEvent(replacement,0);
        check(ledger.merchantFood.size()==3,"a resident can replace lost retailers");
        auto unpaid = Society::makeSim(wMage,cfg);
        unpaid.flows.resize(wMage.npcs.size());
        auto& payroll = unpaid.s.social;
        const uint32_t guard = payroll.dutyPhase[3]==0 ? 3 : 4;
        auto overlap = Society::makeSim(wMage,cfg);
        overlap.s.now = 18*3600;
        overlap.s.mode[guard] = uint8_t(Society::Mode::Chosen);
        Society::allocChosenActivity(overlap.s,guard).begin = 17*3600;
        overlap.s.state[guard] = crop;
        overlap.s.stateStart[guard] = 17*3600;
        Society::detail::onSocialEvent(overlap,guard);
        check(overlap.s.social.workLastTick[guard]==overlap.s.now && overlap.s.social.stats.shiftsPaid==1,
              "paid work spanning relief must not count again as harvest");
        payroll.treasuryGold = 0;
        payroll.dutyWorkSec[guard] = 3600;
        payroll.careers[guard].missed = 1;
        unpaid.s.now = 18*3600;
        auto loyal = unpaid;
        Society::upsertRelation(unpaid,guard,Society::dutyPartner(unpaid,guard),100,-60,0,0);
        auto daring = loyal;
        auto boldWorld = wMage;
        boldWorld.npcScale[guard*boldWorld.config.scales.size()+2] = 5; // courage in SyntheticConfig
        daring.world = &boldWorld;
        Society::detail::onSocialEvent(daring,guard);
        check(daring.s.social.dutyGroupOf[guard]==Society::NoDutyGroup,"high courage reduces tolerance for missed shifts");
        auto experienced = loyal;
        experienced.s.social.careers[guard].experience = 2;
        Society::detail::onSocialEvent(unpaid,guard);
        Society::detail::onSocialEvent(loyal,guard);
        Society::detail::onSocialEvent(experienced,guard);
        check(payroll.dutyGroupOf[guard]==Society::NoDutyGroup && unpaid.flows[guard].leftService==1 &&
              loyal.s.social.dutyGroupOf[guard]!=Society::NoDutyGroup &&
              experienced.s.social.dutyGroupOf[guard]==Society::NoDutyGroup,
              "loyalty delays exit after two missed wages unless the worker knows another trade");
        }
        wMage.config.social.privateHiring = false;
        wMage.config.social.economicMemory = true;
        // A worker can leave the field only for a legal offer and reconsider when local demand returns.
        {
        auto local = wMage;
        local.config.social.privateHiring = true;
        auto town = Society::makeSim(local,cfg);
        town.flows.resize(local.npcs.size());
        Society::DecisionBatch menu;
        menu.stride = 2;
        menu.count = {2};
        menu.mask = {1,0};
        menu.menu.resize(2);
        menu.menu[0].state = uint16_t(std::find(local.stateNames.begin(),local.stateNames.end(),"ZS_PICK_FP")-
                                     local.stateNames.begin());
        auto& offer = menu.menu[1];
        offer.type = Society::OptionType::Social;
        offer.socialAction = Society::SocialAction::TradeSellGoods;
        offer.targetNpc = 0;
        offer.payloadSlot = Society::HireBase+2;
        offer.goldDelta = 2;
        Society::WorkTrial trial;
        Society::Choice choice{5,0};
        trial.choose(town,menu,0,choice,true);
        check(choice.option==0,"a masked hire cannot displace field work");
        menu.mask[1] = 1;
        trial.choose(town,menu,0,choice,true);
        check(choice.option==1 && trial.left==1,"prefer a funded offer over an unknown outlet");
        Society::addBelief(town,5,{7,3,uint32_t(town.s.now/60),uint8_t(Society::BeliefKind::Shortage),0,240,0});
        trial.choose(town,menu,0,choice,true);
        check(choice.option==0 && trial.returned==1,"local shortage can bring a worker back");
        town.flows[5].cargoSpoiled = 20;
        trial.choose(town,menu,0,choice,true);
        check(choice.option==1,"the worker discounts a history of spoiled lots");
        town.s.social.privateJobs[5] = {0,2,town.s.now+3600,1};
        town.s.social.foodCargo[5] = 1;
        offer.payloadSlot = Society::DeliverJob;
        choice.option = 0;
        trial.choose(town,menu,0,choice,true);
        check(choice.option==1,"deliver a contracted lot before seeking new work");
        }
        // A retracted quote cannot monopolize gossip ahead of a live report.
        {
        auto news = Society::makeSim(wMage,cfg);
        const auto now = uint32_t(news.s.now/60);
        using Kind = Society::BeliefKind;
        Society::addBelief(news,5,{7,3,now,uint8_t(Kind::Price),0,240,0});
        Society::addBelief(news,5,{0,3,now,uint8_t(Kind::Price),0,240,0});
        Society::addBelief(news,5,{5,2,now,uint8_t(Kind::Shortage),0,200,0});
        news.s.now += 600;
        auto options = bmb;
        size_t count = 1;
        Society::detail::appendSocialOptions(news,5,options,0,count,0,0,false);
        bool useful = false;
        for(size_t j=1; j<count; ++j)
          if(options.menu[j].socialAction==Society::SocialAction::Gossip)
            useful |= Society::beliefsOf(news,5)[options.menu[j].payloadSlot].subject==5;
        check(useful,"offer the live shortage instead of the withdrawn price");
        }

        // A remembered counter is a destination, not a reservation or a moving target.
        for(const std::string outcome:{"stock","closed","moved","paid"}) {
          auto visit = Society::makeSim(wMage,cfg);
          visit.traceMarket = true;
          visit.mealTrips.resize(wMage.npcs.size());
          auto& ledger = visit.s.social;
          ledger.foodStock[5] = 0;
          ledger.gold[5] = 30;
          ledger.merchantFood[0] = 2;
          visit.s.needLevel[5*wMage.config.needs.size()+wMage.socialIdx.needFood] = 0;
          Society::detail::socialOnPlaceChange(visit,5,visit.s.place[5],4);
          visit.s.place[5] = 4;
          visit.s.place[0] = 1;
          visit.mealTrips[5] = {0,1,6,visit.s.now-60};
          if(outcome=="paid") {
            auto early = visit;
            early.earlyMeal = true;
            early.counter.shop = 0;
            early.counter.point = 1;
            const auto food = wMage.socialIdx.needFood;
            const auto low = wMage.config.needs.low[food];
            const auto tripTime = [&](Society::Time now,double level,bool anchored=false) -> Society::Time {
              early.s.now = now;
              early.s.needSince[5] = Society::detail::toSimTime(now);
              early.s.needLevel[5*wMage.config.needs.size()+food] = level;
              early.mealTrips[5] = {0,1,6,now-60};
              auto menu = bmb;
              size_t n = 1;
              Society::detail::appendSocialOptions(early,5,menu,0,n,4,0,anchored);
              for(size_t j=1; j<n; ++j) {
                const auto& o = menu.menu[j];
                if(menu.mask[j] && o.socialAction==Society::SocialAction::TradeBuyMeal &&
                   o.targetNpc==0 && o.payloadSlot==1)
                  return o.travel;
                }
              return -1;
              };
            const auto walk = tripTime(8*3600,low);
            check(tripTime(18*3600,low)<0,"a daytime-only counter has no evening trip");
            early.counter.eveningShift = true;
            check(walk>0 && tripTime(18*3600,low)==walk &&
                  tripTime(8*3600-1,low)<0 && tripTime(18*3600-walk,low)<0 && tripTime(22*3600-walk,low)<0,
                  "a remembered municipal meal requires arrival before the current shift ends");
            check(tripTime(8*3600,low,true)<0 && tripTime(8*3600,0)<0 && tripTime(8*3600,1)<0,
                  "only an unanchored buyer with low but noncritical food plans an early trip");
            }
          auto options = bmb;
          size_t count = 1;
          Society::detail::appendSocialOptions(visit,5,options,0,count,4,0,false);
          const auto& menu = visit.marketObservations.back();
          check(menu.tripSeller==0 && menu.tripPoint==1 && menu.tripAge==60,
                "a hungry buyer can visit a personally remembered shop");
          visit.s.batch = bmb;
          for(size_t j=1; j<count; ++j)
            if(options.menu[j].socialAction==Society::SocialAction::TradeBuyMeal)
              visit.s.batch.menu[0] = options.menu[j];
          Society::act(visit,{&bmc,1});
          check((visit.s.flags[5]&Society::Moving) && visit.s.dest[5]==1 && visit.s.arrive[5]>visit.s.now &&
                ledger.gold[5]==30,"walk to the remembered counter before paying");
          if(outcome=="stock")
            ledger.merchantFood[0] = 0;
          if(outcome=="moved")
            visit.s.place[0] = 4;
          if(outcome=="closed")
            for(uint16_t st=0; st<wMage.stateRow.size(); ++st)
              if(wMage.stateRow[st]!=Society::NoState && wMage.config.states.asleep[wMage.stateRow[st]]) {
                visit.s.state[0] = st;
                break;
                }
          // Finish just this walk, keeping the other residents fixed.
          visit.s.now = visit.s.arrive[5];
          visit.s.place[5] = visit.s.dest[5];
          visit.s.flags[5] &= uint8_t(~Society::Moving);
          check(Society::detail::arrivedSocial(visit,5),"settle the chosen trip at its destination");
          const auto& result = visit.marketObservations.back();
          check(result.tripAge==60 && visit.mealTrips[5].seller==Society::NoNpc &&
                (outcome=="paid" ? std::string(result.kind)=="meal_paid" && ledger.gold[5]==30-result.amount :
                 std::string(result.kind)=="meal_failed" && result.reason==outcome && ledger.gold[5]==30),
                "recheck a remembered shop before payment and consume the tip");
          }

        // A distant shortage must not hide a reachable harvest bid.
        {
        auto routes = Society::makeSim(wMage,cfg);
        routes.s.social.foodCargo[2] = routes.s.social.goodsStock[2] = 1;
        const auto now = uint32_t(routes.s.now/60);
        Society::addBelief(routes,2,{7,3,now,uint8_t(Society::BeliefKind::Shortage),0,240,0});
        Society::addBelief(routes,2,{5,0,now,uint8_t(Society::BeliefKind::Price),0,160,0});
        auto options = bmb;
        size_t count = 1;
        // From the field, 150 seconds covers 800 cm to the square, but not 1700 cm to the barracks.
        Society::detail::appendSocialOptions(routes,2,options,0,count,4,wMage.config.decisions.travelLimit-150,false);
        bool reachable = false;
        for(size_t j=1; j<count; ++j) {
          const auto& o = options.menu[j];
          if(o.socialAction==Society::SocialAction::TradeSellGoods && o.targetNpc==Society::NoNpc && o.point==0)
            reachable = true;
          }
        check(reachable,"a reachable price report must survive an out-of-range shortage");

        // Both stores are at the same stop. Only the second can buy the shipment.
        auto& stock = routes.s.social;
        Society::detail::socialOnPlaceChange(routes,1,routes.s.place[1],1);
        routes.s.place[1] = 1;
        Society::detail::socialOnPlaceChange(routes,2,routes.s.place[2],1);
        routes.s.place[2] = 1;
        stock.merchantFood[0] = 0;
        stock.gold[0] = 50;
        routes.s.now += 60;
        stock.merchantFood[1] = wMage.config.social.merchantTargetFood;
        count = 1;
        Society::detail::appendSocialOptions(routes,2,options,0,count,1,0,false);
        const auto* bid = Society::economicBelief(routes,2,Society::BeliefKind::Price);
        const auto* shortage = Society::economicBelief(routes,2,Society::BeliefKind::Shortage);
        check(bid && bid->object==1 && shortage && shortage->object==1,
              "a full shop must not erase the other shop's bid and shortage at the same stop");
        stock.merchantFood[0] = wMage.config.social.merchantTargetFood;
        stock.merchantFood[1] = 0;
        stock.gold[1] = 50;
        routes.s.batch = bmb;
        routes.s.batch.npc[0] = 2;
        auto& delivery = routes.s.batch.menu[0];
        delivery.socialAction = Society::SocialAction::TradeSellGoods;
        delivery.targetNpc = Society::NoNpc;
        delivery.payloadSlot = Society::Hauled;
        const Society::Choice deliver{2,0,Society::Chooser::Teacher};
        Society::act(routes,{&deliver,1});
        check(stock.foodCargo[2]==0 && stock.merchantFood[1]==2,"skip the full shop at a reported stop");
        }

        // A full appetite bar can coexist with a depleted reserve. Score the same offers.
        {
        auto town = Society::makeSim(wMage,cfg);
        Society::startEnergy(town);
        auto menu = bmb;
        menu.menu[0] = {};
        menu.count[0] = 2;
        menu.mask[1] = 1;
        auto& meal = menu.menu[1];
        meal.type = Society::OptionType::Social;
        meal.socialAction = Society::SocialAction::TradeBuyMeal;
        meal.targetNpc = 0;
        meal.goldDelta = -6;
        town.s.social.gold[5] = 8;
        auto& energy = town.s.energy[5];
        energy.reserve = 0;
        energy.depletionTicks = Society::Energy::MaxTicks;
        const auto score = [&](bool enabled, size_t index) {
          town.planMeals = town.planLoad = enabled;
          std::vector<float> scores(menu.stride);
          Society::teacherScores(town,menu,scores);
          return scores[index];
          };
        check(score(true,1)>score(false,1),"a depleted resident values an affordable meal even after eating");
        menu.mask[1] = 0;
        check(score(true,1)<-1000,"planning cannot unlock an unavailable meal");
        const uint32_t guard = town.s.social.dutyPhase[3]==0 ? 3 : 4;
        menu.npc[0] = guard;
        const auto hours = town.s.social.dutyGroups[town.s.social.dutyGroupOf[guard]].shiftHours;
        town.s.now = (6+hours)*3600-900;
        town.s.needSince[guard] = Society::SimTime(town.s.now);
        auto& appetite = town.s.needLevel[guard*wMage.config.needs.low.size()+wMage.socialIdx.needFood];
        appetite = 0.3;
        check(score(true,0)>score(false,0),"adequate reserve supports finishing a short safe shift");
        appetite = 0.05;
        check(score(true,0)==score(false,0),"critical hunger must not receive a shift incentive");

        // A two-portion purchase shares the normal stock trade and its price.
        town.s.now = Society::DaySeconds+5*3600;
        town.s.needSince[guard] = Society::SimTime(town.s.now);
        town.s.social.gold[guard] = 8;
        town.s.social.foodStock[guard] = 0;
        meal.socialAction = Society::SocialAction::TradeBuyFood;
        meal.point = wMage.routines.point[wMage.entryIndex(guard,Society::entryAt(wMage,guard,town.s.now+3600))];
        meal.foodDelta = 2;
        menu.mask[1] = 1;
        const auto pack = [&]() { return Society::detail::canPackForShift(town,guard,meal); };
        check(!pack(),"do not defer critical hunger for a stock purchase");
        appetite = 0.45;
        check(pack(),"a guard can buy a pair before hunger during duty");
        meal.packForShift = pack();
        const auto ordinary = score(false,1);
        town.packMeals = true;
        check(score(false,1)>ordinary,"a feasible stock offer gains priority");
        meal.travel = 3590;
        check(!pack(),"leave time to settle before duty");
        meal.travel = 0;
        town.s.social.gold[guard] = 5;
        check(!pack(),"do not budget a household balance for a personal stock purchase");
        town.s.social.gold[guard] = 8;
        town.s.social.foodStock[guard] = 1;
        check(!pack(),"avoid daily excess spoilage if a ration is already carried");
        }

        // Compare the same alternatives with different information and obligations.
        {
        auto village = Society::makeSim(wMage,cfg);
        auto& ledger = village.s.social;
        using Kind = Society::BeliefKind;
        using Action = Society::SocialAction;
        const auto plan = [&]() { return Society::detail::householdPlan(village,5); };
        const auto tip = [&](Kind kind) { return Society::economicBelief(village,5,kind); };
        Society::Option buy{},sell{},job{},wait{};
        buy.type = sell.type = job.type = Society::OptionType::Social;
        buy.socialAction = Action::TradeBuyFood;
        buy.goldDelta = -8;
        sell.socialAction = Action::TradeSellGoods;
        sell.point = 1;
        job.point = 0;
        job.socialAction = Action::TaskWork;
        wait.type = Society::OptionType::Routine;
        const auto prefers = [&](const Society::Option& a, const Society::Option& b) {
          auto menu = bmb;
          menu.menu[0] = wait;
          menu.menu[1] = a;
          menu.menu[2] = b;
          menu.count[0] = 3;
          menu.mask[1] = menu.mask[2] = 1;
          std::vector<float> scores(menu.stride);
          Society::teacherScores(village,menu,scores);
          return scores[1]>scores[2];
          };
        ledger.gold[5] = 8;
        ledger.foodStock[5] = 2;
        check(prefers(wait,buy),"one day of reserves allows waiting");
        ledger.gold[5] = 0;
        ledger.foodStock[5] = 0;
        check(prefers(job,buy),"seek work with no reserves");
        auto reply = bmb;
        reply.menu[0].point = 1;
        reply.menu[0].socialAction = Action::RespondAccept;
        auto& proposal = ledger.proposals[5];
        proposal.action = Action::TaskDelegate;
        const auto score = [&]() {
          std::vector<float> scores(reply.stride);
          Society::teacherScores(village,reply,scores);
          return scores[0];
          };
        const auto unadvertised = score();
        Society::addBelief(village,5,{8,1,uint32_t(village.s.now/60),uint8_t(Kind::Vacancy),0,240,0});
        check(score()>unadvertised,"a known vacancy must raise the actual work acceptance score");
        ledger.proposals.erase(5);
        check(!Society::detail::bestSupplyBid(village,5,false),"no unseen global harvest bid");
        ledger.dutyGroupOf[5] = uint32_t(ledger.dutyGroups.size());
        ledger.dutyGroups.emplace_back();
        ledger.dutyPhase[5] = 0;
        village.s.now = 12*3600;
        ledger.dutyWorkSec[5] = 4*3600;
        ledger.gold[5] = 8;
        Society::upsertRelation(village,5,6,0,0,0,-10,Society::RelMealLoan);
        ledger.nextDailyAt = 15*3600;
        check(plan().expected==12.5 && plan().cashDays>1 && prefers(buy,job),
              "a payment before settlement covers the loan and a food pack");
        ledger.nextDailyAt = 12*3600;
        Society::detail::onSocialEvent(village,0); // Insufficient cash, the repayment rolls over.
        ledger.nextDailyAt = 14*3600;
        check(plan().cashDays<0 && prefers(sell,job),
              "settlement at the same time as payroll still favors a sale");
        ledger.nextDailyAt = 15*3600;
        const auto now = uint32_t(village.s.now/60);
        Society::addBelief(village,5,{25,1,now,uint8_t(Kind::Nonpayment),0,240,0});
        check(plan().expected<1 && plan().cashDays<0,"missed pay must discount expected wages");
        Society::addBelief(village,6,{7,1,now,uint8_t(Kind::Shortage),0,200,Society::BeliefIsLie});
        auto pass = [&]() {
          auto& batch = village.s.batch;
          batch = bmb;
          batch.npc[0] = 6;
          batch.menu[0].targetNpc = 5;
          batch.menu[0].point = village.s.place[5];
          batch.menu[0].socialAction = Action::Gossip;
          const Society::Choice choice{6,0,Society::Chooser::Teacher};
          Society::act(village,{&choice,1});
          };
        pass();
        check(!tip(Kind::Shortage),"economic gossip must not spread immediately");
        village.s.now += 600;
        pass();
        const auto* rumor = tip(Kind::Shortage);
        check(rumor && rumor->timeMin==now && rumor->source==uint8_t(Society::BeliefSource::Heard) &&
              rumor->strength<200 && plan().adjust(sell)>0.65,"heard demand influences the reported destination");
        // The shop has no shortage. A visit must supersede the rumor without a forced correction.
        ledger.merchantFood[0] = 8;
        village.s.place[5] = village.s.place[0] = 1;
        village.s.batch = bmb;
        const Society::Choice visit{5,0,Society::Chooser::Teacher};
        Society::act(village,{&visit,1});
        check(!tip(Kind::Shortage) && plan().adjust(sell)==0.65,"a local correction removes the false premium");
        village.s.now += (wMage.config.social.gossipTtlDays+1)*Society::DaySeconds;
        check(!tip(Kind::Nonpayment),"old pay history must expire");
        }

        {
        auto credit = Society::makeSim(wMage,cfg);
        runTo(credit,wMage.startTime()+1);
        auto& bank = credit.s.social;
        check(bank.pairOf[5]==Society::NoPair && bank.pairOf[6]==Society::NoPair,"loan partners must start free");
        bank.gold[5] = 40;
        bank.gold[6] = 0;
        uint32_t other = 0;
        while(other<5 && bank.pairOf[other]!=Society::NoPair)
          ++other;
        if(other==5)
          throw std::runtime_error("missing free second lender");
        bank.gold[other] = 40;
        Society::upsertRelation(credit,5,6,40,30,20,0);
        Society::upsertRelation(credit,6,5,40,30,20,0);
        const auto transfer = [&](Society::SocialAction action, uint32_t lender=5) {
          Society::PairedSession ps{};
          ps.action = action;
          ps.phase = Society::PairedPhase::Active;
          ps.count = 2;
          ps.initiator = ps.participants[0] = lender;
          ps.participants[1] = 6;
          ps.goldAmount = 10;
          ps.deadline = Society::SimTime(credit.s.now);
          ps.id = uint32_t(bank.pairs.size());
          bank.pairs.push_back(ps);
          bank.pairOf[lender] = bank.pairOf[6] = ps.id;
          Society::detail::onSocialEvent(credit,lender);
          };
        transfer(Society::SocialAction::HelpGiveCoin);
        Society::upsertRelation(credit,other,6,40,30,20,0);
        Society::upsertRelation(credit,6,other,40,30,20,0);
        bank.gold[6] -= 10;
        bank.gold[other] += 10;
        transfer(Society::SocialAction::HelpGiveCoin,other);
        check(bank.gold[5]==30 && bank.gold[6]==0 && Society::findRelation(credit,6,5)->debt==-10,
              "an unpaid loan must block a second advance");
        bank.gold[other] -= 10;
        bank.gold[6] += 10;
        Society::Patch edit{};
        edit.kind = Society::PatchKind::AdjustRelation;
        edit.npc = 6;
        edit.otherNpc = 5;
        edit.dDebt = 1;
        Society::PatchResult result{};
        Society::patch(credit,{&edit,1},{&result,1});
        check(result.status==Society::PatchRejectReason::InvalidArgs,"cannot edit one side of a meal loan");
        edit.kind = Society::PatchKind::CreateTask;
        edit.subKind = uint8_t(Society::TaskKind::SettleDebt);
        Society::patch(credit,{&edit,1},{&result,1});
        check(result.status==Society::PatchRejectReason::InvalidArgs,"meal loans cannot be settled twice");
        runTo(credit,credit.s.now+1);
        Society::drainEvents(credit);
        const auto due = Society::serialize(credit);
        auto replay = Society::makeSim(wMage,cfg);
        Society::deserialize(replay,due);
        for(auto* test:{&credit,&replay}) {
          auto& ledger = test->s.social;
          ledger.nextDailyAt = Society::SimTime(test->s.now);
          Society::detail::onSocialEvent(*test,0);
          check(Society::findRelation(*test,6,5)->debt==-10,"one meal must remain protected at settlement");
          ledger.gold[6] += 10;
          ledger.gold[5] -= 10;
          ledger.nextDailyAt = Society::SimTime(test->s.now);
          Society::detail::onSocialEvent(*test,0);
          check(Society::findRelation(*test,6,5)->debt==0 && Society::findRelation(*test,5,6)->debt==0 &&
                ledger.gold[6]==10,"funded debt must settle once after reload");
          }
        // The checkpoint writes unordered maps in iteration order. Compare actual balances by resident.
        check(bank.gold==replay.s.social.gold && bank.treasuryGold==replay.s.social.treasuryGold &&
              bank.merchantFood==replay.s.social.merchantFood,"loan replay must match");
        const auto cash = bank.gold;
        transfer(Society::SocialAction::ConflictAmends);
        check(bank.gold==cash,"a stale repayment must not create reverse debt or income");
        bank.merchantFood[0] = wMage.config.social.merchantTargetFood;
        const auto normalBid = Society::goodsPrice(credit,0);
        check(normalBid==6 && Society::foodPrice(credit,0)==8 && Society::mealPrice(credit,0)==6,
              "at target stock a delivery must leave room for sales tax");
        bank.merchantFood[0] = 0;
        check(Society::goodsPrice(credit,0)>normalBid,"depletion must raise the funded bid");

        credit.nextRelief.resize(wMage.npcs.size());
        credit.flows.resize(wMage.npcs.size());
        const int reward = wMage.config.social.baseMealPrice;
        const auto donor = bank.gold[5];
        bank.gold[6] = 0;
        bank.foodStock[5] = 6;
        credit.s.needLevel[6*wMage.config.needs.size()+wMage.socialIdx.needFood] = 0;
        auto share = [&] {
          bank.foodStock[6] = 0;
          transfer(Society::SocialAction::HelpShareFood);
          check(bank.foodStock[6]==1,"food aid completes independently of the reward");
          };
        bank.treasuryGold = Society::SocialState::OpeningTreasury+2*reward;
        share();
        check(bank.gold[5]==donor,"an opening surplus is not levy income");
        credit.reliefCredit = 2*reward;
        bank.treasuryGold = Society::SocialState::OpeningTreasury;
        share();
        check(bank.gold[5]==donor && credit.reliefCredit==2*reward,"protect the treasury floor");
        bank.treasuryGold += 2*reward;
        bank.homes.resize(wMage.npcs.size());
        bank.homes[5].partner = 6;
        bank.homes[6].partner = 5;
        bank.homes[5].gold = reward;
        share();
        bank.homes[5].gold = 0;
        bank.homes[5].food = 1;
        share();
        check(bank.gold[5]==donor && credit.reliefCredit==2*reward,"count family funds and rations before paying");
        bank.homes[5].food = 0;
        share();
        share();
        check(bank.gold[5]==donor+reward && credit.flows[5].publicReward==reward &&
              bank.treasuryGold==Society::SocialState::OpeningTreasury+reward && credit.reliefCredit==reward,
              "only one completed delivery per recipient can earn a reward in 24 hours");
        }

        wMage.config.social.economicMemory = false;
        // Two short visits to the same field can finish a single unfunded lot.
        {
        auto farm = Society::makeSim(wMage,cfg);
        auto& ledger = farm.s.social;
        ledger.socialRole[2] = uint8_t(Society::SocialRole::Producer);
        ledger.goodsStock[2] = 0;
        const auto field = uint16_t(std::find(wMage.stateNames.begin(),wMage.stateNames.end(),"ZS_PICK_FP")-
                                    wMage.stateNames.begin());
        const auto visit = [&](Society::Sim& sim) {
          Society::detail::socialOnNeedFilled(sim,2,field,35*60);
          };
        runTo(farm,farm.s.now+1);
        Society::drainEvents(farm);
        auto slower = farm;
        Society::startEnergy(slower);
        slower.depletionWork = true;
        slower.s.energy[2].depletionTicks = Society::Energy::MaxTicks;
        slower.s.energy[2].workLevel = 7;
        visit(slower);
        auto restored = Society::makeSim(wMage,cfg);
        restored.depletionWork = true;
        Society::deserialize(restored,Society::serialize(slower));
        check(restored.s.energy.at(2).depletion()==7 && restored.s.energy[2].workLevel==7 &&
              restored.s.social.fieldProgress.at(2).seconds==1365,
              "save the reduced field credit and both depletion levels");
        restored.s.now += 35*60;
        visit(restored);
        check(!restored.s.social.foodCargo[2] && restored.s.social.fieldProgress.at(2).seconds==2730,
              "two slow visits retain progress below a lot");
        restored.s.now += 35*60;
        visit(restored);
        check(restored.s.social.foodCargo[2]==1 && restored.s.social.fieldProgress.empty(),
              "a third slow visit completes the interrupted lot");
        visit(farm);
        check(!ledger.foodCargo[2],"unfinished work must not create harvest");
        const auto saved = Society::serialize(farm);
        auto invalid = farm;
        invalid.s.social.fieldProgress.at(2).seconds = 3600;
        bool rejected = false;
        try {
          (void)Society::serialize(invalid);
          } catch(const std::exception&) {
          rejected = true;
          }
        check(rejected,"a complete lot cannot be saved as unfinished work");
        auto resumed = Society::makeSim(wMage,cfg);
        Society::deserialize(resumed,saved);
        resumed.s.now += 45*60;
        visit(resumed);
        check(resumed.s.social.foodCargo[2]==1 && resumed.s.social.goodsStock[2]==1 &&
              resumed.s.social.fieldProgress.empty(),"two short visits across reload must yield one lot");
        auto other = farm;
        const auto first = ledger.fieldProgress.at(2).point;
        const auto second = first==1 ? 2u : 1u;
        Society::allocChosenActivity(other.s,2).point = second;
        Society::detail::setState(other,2,field,Society::ActivityReason::Chosen,first);
        Society::freeChosenActivity(other.s,2);
        other.s.now += 35*60;
        Society::detail::setState(other,2,Society::NoState,Society::ActivityReason::Return,first);
        check(!other.s.social.foodCargo[2] && other.s.social.fieldProgress.at(2).point==second,
              "two fields reached from one waypoint must not share work");
        Society::detail::setState(other,2,Society::NoState,Society::ActivityReason::Return,first);
        check(!other.s.social.foodCargo[2],"repeated settlement must not credit the same interval");
        auto moving = farm;
        moving.s.state[2] = field;
        moving.s.flags[2] |= Society::Moving;
        moving.s.now += 35*60;
        Society::syncActor(moving,2,{first,false});
        check(!moving.s.social.foodCargo[2],"sync must not count travel as field work");
        auto tomorrow = farm;
        tomorrow.s.now += Society::DaySeconds;
        visit(tomorrow);
        check(!tomorrow.s.social.foodCargo[2],"unfinished work must expire at the day boundary");
        auto full = farm;
        full.s.social.goodsStock[2] = 16;
        visit(full);
        check(!full.s.social.foodCargo[2] && full.s.social.goodsStock[2]==16,"respect inventory limit");
        Society::Traveler traveler;
        Society::detail::socialExportTraveler(farm,2,traveler);
        check(ledger.fieldProgress.empty() && !traveler.foodCargo,"work in progress belongs to the source field");
        }
        // Follow a field lot from labor through a funded delivery to one meal.
        {
        auto supply = Society::makeSim(wMage,cfg);
        supply.flows.resize(wMage.npcs.size());
        auto& store = supply.s.social;
        store.socialRole[2] = uint8_t(Society::SocialRole::Producer);
        store.goodsStock[2] = 0;
        const auto field = uint16_t(std::find(wMage.stateNames.begin(),wMage.stateNames.end(),"ZS_PICK_FP")-
                                    wMage.stateNames.begin());
        const auto work = [&](int minutes) {
          Society::detail::socialOnNeedFilled(supply,2,field,minutes*60);
          };
        work(30);
        work(60);
        work(60);
        check(store.foodCargo[2]==1 && supply.flows[2].supplySlow==1 && supply.flows[2].supplyFull==1,
              "full stores permit one buffered lot only after an hour of work");
        auto anchored = supply;
        anchored.traceMarket = true;
        anchored.s.entry[2] = 0; // Lobart's field routine, without a duty group.
        anchored.s.now = anchored.s.social.nextDailyAt;
        Society::detail::onSocialEvent(anchored,0);
        const auto& losses = anchored.marketObservations;
        check(losses.size()==1 && losses.front().npc==2 && losses.front().anchored &&
              std::string(losses.front().kind)=="cargo_loss" && losses.front().cargo==1 &&
              !anchored.s.social.foodCargo[2],"a routine anchor prevents rescue of a lost field lot");
        store.merchantFood[0] = 0;
        work(29);
        check(store.foodCargo[2]==1,"high prices must not skip the labor floor");
        work(30);
        check(store.foodCargo[2]==2,"scarcity should make the next half-hour productive");
        const auto trade = [&](uint32_t who, Society::SocialAction action, uint8_t payload=0) {
          supply.s.place[who] = 1;
          auto& batch = supply.s.batch;
          batch = bmb;
          batch.npc[0] = who;
          batch.menu[0].socialAction = action;
          batch.menu[0].payloadSlot = payload;
          const Society::Choice choice{who,0,Society::Chooser::Teacher};
          Society::act(supply,{&choice,1});
          };
        store.gold[0] = 40;
        supply.traceMarket = true;
        trade(2,Society::SocialAction::TradeSellGoods);
        check(store.foodCargo[2]==1 && store.merchantFood[0]==2 && supply.flows[2].cargoSold==1 &&
              supply.flows[2].goodsRevenue==supply.flows[0].goodsCost && supply.flows[0].goodsCost>0,
              "one crop delivery must fund the supplier and create exactly two portions");
        store.goodsStock[6] = 1;
        trade(6,Society::SocialAction::TradeSellGoods,1);
        check(store.goodsStock[6]==1 && supply.flows[6].deliveryRejected==1 && store.merchantFood[0]==2,
              "the inn must refuse tools without consuming or converting them");
        trade(5,Society::SocialAction::TradeBuyMeal);
        check(supply.flows[5].mealsBought==1 && store.merchantFood[0]==1,
              "a purchased meal must leave exactly one portion from this delivery");
        const auto& events = supply.marketObservations;
        check(events.size()==6 && std::string(events[0].kind)=="sale_start" &&
              std::string(events[1].kind)=="sale_paid" && events[1].cargo==1 &&
              events[1].amount==supply.flows[2].goodsRevenue && events[1].gold==store.gold[2] &&
              std::string(events[3].kind)=="sale_failed" && std::string(events[3].reason)=="capacity" &&
              std::string(events[5].kind)=="meal_paid" && events[5].amount==supply.flows[5].foodCost,
              "market observations must distinguish rejection from settlement and report closing stocks");
        }

        wMage.config.social.economicMemory = true;
        // One standing ask. A stale surplus bid must not silently pay the counter.
        {
        auto market = Society::makeSim(wMage,cfg);
        market.flows.resize(wMage.npcs.size());
        auto& stock = market.s.social;
        using Action = Society::SocialAction;
        const auto trade = [&](Society::Sim& test, uint32_t who, uint32_t other, Action action, uint8_t terms,
                               int8_t quantity=0) {
          Society::detail::socialOnPlaceChange(test,who,test.s.place[who],test.s.place[other]);
          test.s.place[who] = test.s.place[other];
          test.s.flags[who] &= uint8_t(~Society::Moving); // Force arrival at the counter.
          auto& batch = test.s.batch;
          batch = bmb;
          batch.npc[0] = who;
          batch.menu[0].targetNpc = other;
          batch.menu[0].point = test.s.place[other];
          batch.menu[0].socialAction = action;
          batch.menu[0].payloadSlot = terms;
          batch.menu[0].foodDelta = quantity;
          const Society::Choice choice{who,0,Society::Chooser::Teacher};
          Society::act(test,{&choice,1});
          };
        {
          auto town = Society::makeSim(wMage,cfg);
          town.flows.resize(wMage.npcs.size());
          town.nextRelief.resize(wMage.npcs.size());
          auto& ledger = town.s.social;
          ledger.merchantFood[0] = 20;
          ledger.foodStock[5] = 0;
          ledger.gold[5] = 30;
          ledger.goodsStock[5] = ledger.foodCargo[5] = 1;
          Society::upsertRelation(town,0,5,100,-90,-40,0);
          trade(town,5,0,Action::TradeBuyMeal,0);
          check(ledger.gold[5]==30 && ledger.merchantFood[0]==20,"private sellers can refuse a hostile buyer");
          town.civicSellers.resize(wMage.npcs.size());
          town.civicSellers[0] = 1;
          auto options = bmb;
          size_t count = 1;
          Society::detail::appendSocialOptions(town,5,options,0,count,town.s.place[5],0,false);
          bool meal = false, pack = false, sale = false;
          for(size_t j=1; j<count; ++j) {
            const auto& o = options.menu[j];
            if(o.targetNpc!=0 || o.type!=Society::OptionType::Social)
              continue;
            meal |= o.socialAction==Action::TradeBuyMeal;
            pack |= o.socialAction==Action::TradeBuyFood && !o.payloadSlot;
            sale |= o.socialAction==Action::TradeSellGoods;
            }
          check(meal && pack && !sale,"city duty covers retail food only");
          for(int8_t quantity=1; quantity<=2; ++quantity) {
            auto buyer = town;
            buyer.productMeals = true;
            buyer.singlePortion = true;
            Society::startEnergy(buyer);
            auto& ss = buyer.s.social;
            if(quantity==1)
              ss.gold[5] = Society::mealPrice(buyer,0);
            trade(buyer,5,0,Action::TradeBuyFood,0,quantity);
            check(ss.foodStock[5]==quantity && ss.merchantFood[0]==20-quantity && !buyer.s.energy[5].intake,
                  "buying a takeaway transfers stock without crediting its energy");
            for(int i=0; i<quantity; ++i) {
              const auto item = Society::detail::takeFood(buyer,Society::FoodStore::Personal,5);
              --ss.foodStock[5];
              check(item.kcal==(i==0 ? 1300 : 1480),"bread comes first and only the pair adds dry sausage");
              }
            }
          {
            auto buyer = town;
            auto& wallet = buyer.s.social.gold[5];
            const auto one = Society::mealPrice(buyer,0);
            const auto two = Society::foodPrice(buyer,0);
            check(one<two,"a serving costs less than a pair");
            const auto offer = [&]() {
              auto menu = bmb;
              size_t n = 1;
              Society::detail::appendSocialOptions(buyer,5,menu,0,n,buyer.s.place[5],0,false);
              int portions = 0;
              bool dine = false;
              for(size_t j=1; j<n; ++j) {
                const auto& o = menu.menu[j];
                if(o.targetNpc!=0 || o.type!=Society::OptionType::Social)
                  continue;
                dine |= o.socialAction==Action::TradeBuyMeal;
                if(o.socialAction==Action::TradeBuyFood && !o.payloadSlot) {
                  check(!portions && -o.goldDelta==(o.foodDelta==1 ? one : two),"one retail stock quote at full price");
                  portions = o.foodDelta;
                  }
                }
              check(dine,"a takeaway offer keeps the immediate meal available");
              return portions;
              };
            wallet = one;
            check(!offer(),"control cannot pack a single serving");
            buyer.singlePortion = true;
            check(offer()==1,"offer one when a pair is unaffordable");
            wallet = two;
            check(offer()==2,"keep the pair when affordable");
            wallet = one-1;
            trade(buyer,5,0,Action::TradeBuyFood,0,1);
            check(wallet==one-1 && buyer.s.social.merchantFood[0]==20 && !buyer.s.social.foodStock[5],
                  "recheck personal cash before taking a serving");
            wallet = one;
            buyer.s.social.foodStock[5] = 16;
            trade(buyer,5,0,Action::TradeBuyFood,0,1);
            check(wallet==one && buyer.s.social.merchantFood[0]==20 && buyer.s.social.foodStock[5]==16,
                  "recheck personal capacity on arrival");
          }
          {
            auto booth = town;
            auto& s = booth.s;
            auto& ss = s.social;
            booth.counter.shop = 0;
            booth.counter.point = s.place[0];
            s.now = 18*3600;
            trade(booth,5,0,Action::TradeBuyMeal,0);
            check(ss.merchantFood[0]==20,"no evening sale without a replacement");
            booth.counter.relief = 1;
            s.mode[1] = uint8_t(Society::Mode::Routine);
            s.state[1] = s.state[0];
            s.place[1] = s.place[0];
            s.flags[1] |= Society::Moving;
            Society::detail::creditCounter(booth,21*3600);
            check(!booth.counter.seconds,"travel to the counter earns no pay");
            s.now = 21*3600+60;
            s.flags[1] &= uint8_t(~Society::Moving);
            s.flags[0] |= Society::Moving;
            const auto opening = ss.gold[1];
            trade(booth,5,0,Action::TradeBuyMeal,0);
            check(ss.merchantFood[0]==19 && ss.gold[1]==opening && booth.flows[0].shopMeals==1,
                  "the relief clerk serves a hostile buyer from the original shelf and till");
            auto broke = booth;
            broke.s.social.treasuryGold = 0;
            Society::detail::creditCounter(broke,22*3600);
            check(broke.flows[1].shiftMiss==5 && broke.s.social.gold[1]==opening,"record a missed wage without minting coins");
            const auto treasury = ss.treasuryGold;
            Society::detail::creditCounter(booth,22*3600);
            s.now = 22*3600;
            Society::detail::creditCounter(booth,s.now+600);
            trade(booth,5,0,Action::TradeBuyMeal,0);
            check(ss.merchantFood[0]==19 && ss.gold[1]==opening+5 && ss.treasuryGold==treasury-5 &&
                  booth.flows[1].shiftPay==5 && booth.counter.remainder==540,"close on time and carry unpaid minutes");
            s.now += Society::DaySeconds-60;
            Society::detail::creditCounter(booth,s.now+60);
            check(booth.flows[1].shiftPay==6 && ss.gold[1]==opening+6 && !booth.counter.remainder,
                  "one minute the next evening completes the outstanding coin");
          }
          {
            auto booth = town;
            auto& s = booth.s;
            auto& ss = s.social;
            auto& c = booth.counter;
            c.shop = 0;
            c.point = s.place[0];
            const auto first = uint32_t(wMage.npcs.size()-1);
            for(auto i:{first,first-1}) {
              ss.foodStock[i] = 2;
              ss.dutyGroupOf[i] = Society::NoDutyGroup;
              ss.merchantFood.erase(i);
              s.mode[i] = uint8_t(Society::Mode::Routine);
              s.state[i] = s.state[0];
              s.place[i] = c.point;
              s.flags[i] = 0;
              }
            s.now = 8*3600;
            for(bool rotate:{false,true}) {
              auto daily = booth;
              daily.s.social.treasuryGold = 48;
              Society::detail::planCounter(daily,1,2,rotate);
              daily.s.now = daily.counter.opening;
              Society::detail::creditCounter(daily,daily.s.now+4*3600);
              daily.s.now = Society::DaySeconds+8*3600;
              if(rotate) {
                auto fallback = daily;
                fallback.s.flags[first-1] |= Society::Absent;
                Society::detail::planCounter(fallback,1,1,true);
                check(fallback.counter.relief==first,"rotation falls back to the available incumbent");
                }
              Society::detail::planCounter(daily,1,1,rotate);
              check(daily.counter.relief==(rotate ? first-1 : first) && daily.counter.reserved==24 &&
                    !daily.s.social.treasuryGold && daily.flows[first].shiftPay==24,
                    "daily rotation changes the next offer without changing funding or earned pay");
              }
            ss.treasuryGold = 167;
            Society::detail::planCounter(booth,7,7);
            check(!c.reserved && c.relief==Society::NoNpc,"no unfunded weekly contract");
            s.now += Society::DaySeconds;
            ss.treasuryGold = 168;
            Society::detail::planCounter(booth,7,7);
            Society::detail::planCounter(booth,7,7);
            check(c.relief==first && c.reserved==168 && !ss.treasuryGold,"reserve all seven evenings exactly once");
            const auto wallet = ss.gold[first];
            s.now = c.opening+4*3600-61;
            Society::detail::creditCounter(booth,s.now+50);
            Society::detail::creditCounter(booth,s.now+50);
            Society::detail::creditCounter(booth,s.now+61);
            Society::detail::creditCounter(booth,s.now+61);
            check(c.lastAttendance==61,"overlapping attendance callbacks cannot duplicate service");
            check(c.reserved==144 && ss.gold[first]==wallet+1 && ss.treasuryGold==23,
                  "a partial shift settles once with no fractional debt on exit");
            s.now = Society::DaySeconds*2+8*3600;
            Society::detail::planCounter(booth,7,6);
            check(c.relief==first && c.reserved==144,"the signed term survives a short shift");
            s.flags[first] |= Society::Absent;
            s.now = c.opening;
            Society::detail::creditCounter(booth,s.now+4*3600);
            check(c.reserved==120 && ss.gold[first]==wallet+1 && ss.treasuryGold==47,"absence earns nothing");
            s.now = Society::DaySeconds*3+8*3600;
            Society::detail::planCounter(booth,7,5);
            check(c.relief==first-1 && c.reserved==120 && ss.treasuryGold==47 && ss.gold[first]==wallet+1,
                  "release the cancelled term before funding a replacement, preserving earned pay");
          }
          const auto opening = ledger.treasuryGold;
          const auto price = Society::mealPrice(town,0);
          trade(town,5,0,Action::TradeBuyMeal,0);
          const auto bulk = Society::foodPrice(town,0);
          trade(town,5,0,Action::TradeBuyFood,0);
          check(ledger.gold[5]==30-price-bulk && ledger.merchantFood[0]==17 && ledger.foodStock[5]==2 &&
                town.reliefCredit>0 && town.reliefCredit==town.flows[0].salesTax &&
                ledger.treasuryGold==opening+town.reliefCredit,"city meals and packs charge full price and credit actual levy once");
        }
        {
          auto city = wMage;
          city.config.social.baseMealPrice = 10;
          auto town = Society::makeSim(city,cfg);
          town.flows.resize(city.npcs.size());
          town.nextMealAid.resize(city.npcs.size());
          town.civicSellers.resize(city.npcs.size());
          auto& ledger = town.s.social;
          ledger.merchantFood[0] = 20;
          ledger.gold[5] = 1;
          ledger.foodStock[5] = 0;
          ledger.homes.resize(city.npcs.size());
          ledger.homes[5].partner = 6;
          ledger.homes[6].partner = 5;
          ledger.homes[5].gold = 2;
          auto& hunger = town.s.needLevel[5*city.config.needs.size()+city.socialIdx.needFood];
          hunger = 0;
          const auto price = Society::mealPrice(town,0);
          const auto gap = price-3;
          const auto levy = (price+4)/8;
          const auto till = ledger.gold[0];
          const auto floor = Society::SocialState::OpeningTreasury;
          town.reliefCredit = 3*price;
          ledger.treasuryGold = floor+town.reliefCredit;
          const auto mealOffered = [&]() {
            auto options = bmb;
            size_t count = 1;
            Society::detail::appendSocialOptions(town,5,options,0,count,town.s.place[5],0,false);
            for(size_t j=1; j<count; ++j) {
              const auto& o = options.menu[j];
              if(o.targetNpc==0 && o.type==Society::OptionType::Social && o.socialAction==Action::TradeBuyMeal) {
                check(o.goldDelta==-3,"the menu quotes only the household contribution");
                return true;
                }
              }
            return false;
            };
          const auto buy = [&]() { trade(town,5,0,Action::TradeBuyMeal,0); };
          buy();
          check(!mealOffered() && ledger.merchantFood[0]==20,"private shops cannot draw meal aid");
          town.civicSellers[0] = 1;
          ledger.homes[5].food = 1;
          check(!mealOffered(),"family rations take precedence over aid");
          buy();
          ledger.homes[5].food = 0;
          check(mealOffered(),"a hungry resident can order an affordable subsidized meal");
          ledger.treasuryGold = floor+gap-1;
          buy();
          ledger.treasuryGold = floor+3*price;
          town.reliefCredit = gap-1;
          buy();
          town.reliefCredit = 3*price;
          ledger.merchantFood[0] = 0;
          buy();
          check(ledger.gold[5]==1 && ledger.homes[5].gold==2 && ledger.gold[0]==till &&
                town.nextMealAid[5]==0 && town.flows[5].publicReward==0 && town.reliefCredit==3*price &&
                ledger.treasuryGold==floor+3*price,"stale meals recheck funding and stock before charging");
          ledger.merchantFood[0] = 20;
          buy();
          check(ledger.gold[5]==0 && ledger.homes[5].gold==0 && ledger.gold[0]==till+price-levy &&
                ledger.merchantFood[0]==19 && town.flows[5].publicReward==gap && town.flows[5].foodCost==price &&
                town.flows[0].salesTax==levy && town.reliefCredit==3*price-gap+levy &&
                ledger.treasuryGold==floor+town.reliefCredit && town.nextMealAid[5]==town.s.now+Society::DaySeconds,
                "city covers only the shortfall and the shop pays tax on the full meal");
          hunger = 0;
          buy();
          check(!mealOffered() && town.flows[5].mealsBought==1 && ledger.merchantFood[0]==19,
                "a second subsidized meal is blocked during the resident's cooldown");
        }
        {
          auto retail = wMage;
          retail.config.social.merchantTargetFood = 24;
          retail.config.social.economicMemory = false;
          auto shop = Society::makeSim(retail,cfg);
          auto& ledger = shop.s.social;
          ledger.merchantFood[0] = 22;
          ledger.goodsStock[2] = ledger.foodCargo[2] = 2;
          check(Society::mealPrice(shop,0)==6 && Society::goodsPrice(shop,0)==6,
                "22 of 24 portions still round to base meal and bid");
          trade(shop,2,0,Action::TradeSellGoods,0);
          trade(shop,2,0,Action::TradeSellGoods,0);
          check(ledger.merchantFood[0]==24 && ledger.foodCargo[2]==1,"accept exactly one more two-portion lot");
          shop.shelfPrices.resize(retail.npcs.size());
          auto& shelf = shop.shelfPrices[0];
          shelf.received.assign(22,shop.s.now);
          ledger.merchantFood[0] = 22;
          shop.s.now += Society::DaySeconds/2;
          check(Society::mealPrice(shop,0)==5 && Society::foodPrice(shop,0)==6 && Society::goodsPrice(shop,0)==4,
                "aged shelf with zero sales gets a discount before full capacity and lowers the capped bid");
          shelf.yesterday = 22;
          check(Society::mealPrice(shop,0)==6,"a day of demand restores the price");
          shelf.received.clear();
          ledger.merchantFood[0] = 0;
          check(Society::mealPrice(shop,0)==7,"an empty shelf never discounts");
        }
        // Lots harvested on opposite sides of the daily tick get the same shelf life.
        {
          using Store = Society::FoodStore;
          auto dated = wMage;
          auto& policy = dated.config.social;
          policy.foodLifetime = 2*Society::DaySeconds;
          policy.uniformStart = true;
          policy.startFood = 0;
          policy.economicMemory = false;
          auto town = Society::makeSim(dated,cfg);
          auto& food = town.s.social;
          food.socialRole[2] = uint8_t(Society::SocialRole::Producer);
          const auto field = uint16_t(std::find(dated.stateNames.begin(),dated.stateNames.end(),"ZS_PICK_FP")-
                                      dated.stateNames.begin());
          const auto first = dated.startTime()+Society::DaySeconds-1;
          const auto second = first+1800;
          {
            auto solo = town;
            solo.pantryTrial = true;
            solo.soloPantry = true;
            solo.s.social.homes.resize(dated.npcs.size());
            solo.flows.resize(dated.npcs.size());
            solo.s.now = first;
            auto shortVisit = solo;
            Society::detail::socialOnNeedFilled(shortVisit,2,field,3599);
            check(!shortVisit.flows[2].soloWork && !shortVisit.s.social.foodStock[2],
                  "a short field visit cannot fill a personal pantry");
            Society::detail::socialOnNeedFilled(solo,2,field,3600);
            solo.s.now += 3600;
            Society::detail::socialOnNeedFilled(solo,2,field,3600);
            check(solo.flows[2].soloWork==1 && solo.s.social.foodStock[2]==2 && solo.flows[2].harvested>0,
                  "once stocked, the grower can harvest for sale again");
            solo.s.now = first+policy.foodLifetime;
            Society::detail::expireFood(solo);
            check(!solo.s.social.foodStock[2] && solo.flows[2].foodSpoiled==2 && solo.s.social.foodCargo[2]>0,
                  "personal portions expire without removing the younger crop");
            Society::validateFoodDates(solo.s.social,solo.s.now,policy.foodLifetime);
          }
          town.s.now = first;
          Society::detail::socialOnNeedFilled(town,2,field,1800);
          ++town.s.now;
          Society::detail::onSocialEvent(town,0);
          town.s.now = second;
          Society::detail::socialOnNeedFilled(town,2,field,1800);
          check(food.foodCargo[2]==2,"the daily tick must preserve the previous harvest");
          {
            auto cook = town;
            cook.cooking.resize(dated.npcs.size());
            cook.flows.resize(dated.npcs.size());
            auto& pantry = cook.s.social;
            const auto hearth = dated.npcs.startPoint[2];
            cook.s.place[2] = hearth;
            check(Society::detail::canCook(cook,2,hearth,60) &&
                  !Society::detail::canCook(cook,2,dated.npcs.startPoint[0],60),
                  "only the grower's own hearth accepts the harvest");
            cook.s.pointUse[hearth] = 1;
            check(!Society::detail::canCook(cook,2,hearth,60),"an occupied hearth cannot be booked twice");
            cook.s.pointUse[hearth] = 0;
            pantry.privateJobs[2] = {0,2,cook.s.now+7200,1};
            check(!Society::detail::canCook(cook,2,hearth,60),"a contracted harvest belongs to the order");
            pantry.privateJobs.clear();
            Society::detail::beginCooking(cook,2,60);
            cook.s.now += 60;
            Society::detail::finishCooking(cook,2,false);
            check(pantry.foodCargo[2]==2 && !pantry.foodStock[2] && !cook.flows[2].cooked,
                  "interrupted cooking leaves the lot intact");
            auto delayed = cook;
            delayed.s.now = first+policy.foodLifetime-3630;
            check(Society::detail::canCook(delayed,2,hearth,0) && !Society::detail::canCook(delayed,2,hearth,60),
                  "the oldest lot must last through travel and cooking");
            Society::detail::beginCooking(delayed,2,0);
            delayed.s.now = first+policy.foodLifetime;
            Society::detail::expireFood(delayed);
            Society::detail::finishCooking(delayed,2,true);
            check(delayed.s.social.foodCargo[2]==1 && !delayed.s.social.foodStock[2] && !delayed.flows[2].cooked,
                  "a lot lost in transit cannot be replaced with a younger one");
            Society::detail::beginCooking(cook,2,0);
            cook.s.now += 3600;
            const auto goods = pantry.goodsStock[2];
            Society::detail::finishCooking(cook,2,true);
            const auto& portions = pantry.foodDates.at({Store::Personal,2});
            check(cook.flows[2].cooked==1 && pantry.goodsStock[2]+1==goods && pantry.foodCargo[2]==1 &&
                  pantry.foodStock[2]==2 && portions.size()==2 && portions.front().born==first &&
                  portions.back().born==first && pantry.foodDates.at({Store::Cargo,2}).front().born==second,
                  "one harvest becomes two portions without resetting their age");
            Society::validateFoodDates(pantry,cook.s.now,policy.foodLifetime);
          }
          trade(town,2,0,Action::TradeSellGoods,0);
          check(food.merchantFood[0]==2 && food.foodDates.at({Store::Shelf,0}).at(1).born==first &&
                food.foodDates.at({Store::Cargo,2}).at(0).born==second,
                "delivery splits the oldest lot without refreshing either portion");
          auto raid = town;
          policy.foodReserve = true;
          trade(raid,2,0,Action::TradeSellGoods,0);
          policy.foodReserve = false;
          auto& ledger = raid.s.social;
          check(ledger.foodDates.at({Store::Reserve,0}).front().born==first,"reserve keeps the oldest portion");
          for(uint32_t i=0;i<dated.npcs.size();++i)
            if(i!=5)
              raid.s.state[i] = uint16_t(std::find(dated.stateNames.begin(),dated.stateNames.end(),"ZS_SLEEP")-
                                         dated.stateNames.begin());
          trade(raid,5,0,Action::Steal,0);
          check(ledger.foodDates.at({Store::Personal,5}).front().born==first,"theft keeps the reserve date");
          ledger.homes.resize(dated.npcs.size());
          ledger.homes[5].partner = 6;
          ledger.homes[6].partner = 5;
          ledger.homes[5].food = 1;
          --ledger.foodStock[5];
          Society::detail::moveFood(raid,Store::Personal,5,Store::Home,5);
          check(Society::takeHomeRation(raid,6) && ledger.foodDates.at({Store::Personal,6}).front().born==first,
                "withdrawing a family ration keeps its date");
          Society::validateFoodDates(ledger,raid.s.now,policy.foodLifetime);

          trade(town,2,0,Action::TradeSellGoods,0);
          {
            auto corner = dated;
            corner.config.social.merchantTargetFood = 12; // Protect three of four portions.
            auto last = town;
            last.world = &corner;
            last.singlePortion = true;
            last.flows.resize(dated.npcs.size());
            auto& ss = last.s.social;
            ss.foodDates.at({Store::Shelf,0}).front().payee = 2;
            ss.gold[5] = ss.gold[6] = 30;
            const auto till = ss.gold[0];
            const auto treasury = ss.treasuryGold;
            const auto price = Society::mealPrice(last,0);
            const auto tax = (price+4)/8;
            trade(last,5,0,Action::TradeBuyFood,0,1);
            trade(last,6,0,Action::TradeBuyFood,0,1);
            check(ss.merchantFood[0]==3 && ss.foodStock[5]==1 && ss.gold[5]==30-price &&
                  !ss.foodStock[6] && ss.gold[6]==30 && ss.gold[0]==till+price-tax &&
                  ss.treasuryGold==treasury+tax && last.flows[0].shopBulk==1 && last.flows[5].foodBought==1,
                  "only the first buyer pays for the last unprotected serving");
            Society::validateFoodDates(ss,last.s.now,policy.foodLifetime);
            const auto& unit = ss.foodDates.at({Store::Personal,5}).front();
            check(unit.born==first && unit.payee==2,"takeaway keeps the oldest serving and its provenance");
            auto traveler = Society::exportTraveler(last,5,5005);
            const auto saved = Society::serializeTravelerSocial(traveler);
            Society::deserializeTravelerSocial(traveler,saved);
            check(traveler.foodStock==1 && traveler.foodDates.size()==1 && traveler.foodDates.front().born==first,
                  "a single purchased ration retains its age in transit");
          }
          trade(town,5,0,Action::TradeBuyMeal,0);
          town.s.now = first+policy.foodLifetime-1;
          Society::detail::expireFood(town);
          check(food.merchantFood[0]==3,"all unsold portions survive until the exact deadline");
          ++town.s.now;
          Society::detail::expireFood(town);
          check(food.merchantFood[0]==2 && food.foodDates.at({Store::Shelf,0}).at(0).born==second,
                "one older portion was eaten first and the other expired");
          town.s.now = second+policy.foodLifetime;
          Society::detail::expireFood(town);
          check(!food.merchantFood[0] && food.goodsStock[2]==1,"only the tool survives both harvests");
          Society::validateFoodDates(food,town.s.now,policy.foodLifetime);

          policy.startFood = 2;
          auto fresh = Society::makeSim(dated,cfg);
          runTo(fresh,fresh.s.now+1);
          Society::drainEvents(fresh);
          auto restored = Society::makeSim(dated,cfg);
          Society::deserialize(restored,Society::serialize(fresh));
          const auto packet = Society::exportTraveler(restored,5,5005);
          auto arrived = packet;
          arrived.foodDates.clear();
          Society::deserializeTravelerSocial(arrived,Society::serializeTravelerSocial(packet));
          const auto guest = Society::importTraveler(restored,arrived,0,1);
          auto& stores = restored.s.social;
          check(stores.foodDates.at({Store::Personal,guest}).at(0).born==dated.startTime(),
                "reload and travel must preserve the original date of the packed meals");
          Society::syncActor(restored,guest,{0,true});
          restored.flows.resize(dated.npcs.size());
          check(Society::importTraveler(restored,arrived,0,1)==guest,"recycle guest slot");
          Society::validateFoodDates(stores,restored.s.now,policy.foodLifetime);
          restored.s.now = dated.startTime()+policy.foodLifetime;
          Society::detail::expireFood(restored);
          check(!stores.foodStock[guest] && !stores.foodStock[6],"guest and resident meals expire together");
          Society::validateFoodDates(stores,restored.s.now,policy.foodLifetime);
        }
        stock.gold[5] = 13;
        stock.gold[2] = 0;
        stock.foodStock[5] = 0;
        stock.goodsStock[2] = stock.foodCargo[2] = 2;
        {
          auto direct = market;
          direct.traceMarket = true;
          direct.directPrices.resize(wMage.npcs.size());
          auto& lots = direct.directPrices[2];
          lots.received = {direct.s.now,direct.s.now+1};
          direct.s.now += Society::DaySeconds/2;
          lots.yesterday = 2;
          check(!lots.surplus(direct.s.now),"one day of sales covers the old lot");
          lots.refused = true;
          trade(direct,5,2,Action::TradeBuyFood,Society::PeerBid);
          trade(direct,5,2,Action::TradeBuyFood,Society::PeerDiscount);
          trade(direct,5,2,Action::TradeBuyFood,Society::PeerDiscount);
          check(direct.peerSettlements.size()==1 && direct.peerSettlements.front().amount==4 &&
                direct.s.social.gold[5]==9 && lots.today==1 && !lots.refused,
                "stale bids fail and the discount clears with the refused lot");
        }
        wMage.config.social.marketExchange = false;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBid);
        check(stock.gold[5]==13 && stock.foodCargo[2]==2 && !market.flows[5].firstTradeAt,
              "disabled exchange rejects a stale bid");
        wMage.config.social.marketExchange = true;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBid);
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBid);
        check(stock.gold[5]==7 && stock.gold[2]==6 && stock.foodCargo[2]==1 && stock.foodStock[5]==2,
              "only the surplus lot may clear at the opening bid");
        trade(market,5,2,Action::TradeBuyFood,Society::PeerCounter);
        check(stock.gold[5]==0 && stock.gold[2]==13 && stock.foodStock[5]==4 && !stock.goodsStock[2],
              "last lot must clear at the counter price");
        stock.goodsStock[5] = 1;
        stock.goodsStock[2] = stock.foodCargo[2] = 1;
        stock.foodStock[5] = 15;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBarter);
        check(stock.foodStock[5]==15 && stock.goodsStock[5]==1 && stock.foodCargo[2]==1,"reject overflow");
        stock.foodStock[5] = 0;
        trade(market,5,2,Action::TradeBuyFood,Society::PeerBarter);
        check(stock.foodStock[5]==2 && !stock.goodsStock[5] && !stock.foodCargo[2] && stock.goodsStock[2]==1 &&
              stock.gold[2]==13 && !stock.gold[5],"barter must exchange a tool for two portions without cash");

        stock.merchantFood[0] = 0;
        stock.gold[0] = 0;
        stock.gold[5] = 8;
        stock.foodStock[5] = 0;
        stock.goodsStock[2] = stock.foodCargo[2] = 1;
        const auto deposit = [&]() { trade(market,2,0,Action::TradeSellGoods,Society::Consign); };
        deposit();
        check(stock.consignments.count(0) && !stock.goodsStock[2] && stock.gold[2]==13 &&
              !stock.gold[0] && !stock.merchantFood[0],"empty shop must hold the lot without paying");
        trade(market,2,0,Action::TradeSellGoods,Society::Reclaim);
        check(stock.foodCargo[2]==1 && stock.consignments.empty() && market.flows[2].cancelled==1,
              "cancellation must restore exactly one lot");
        deposit();
        runTo(market,market.s.now+1);
        Society::addBelief(market,5,{12,1,uint32_t(market.s.now/60),uint8_t(Society::BeliefKind::Vacancy),0,210,0});
        Society::drainEvents(market);
        auto replay = Society::makeSim(wMage,cfg);
        Society::deserialize(replay,Society::serialize(market));
        const auto* opening = Society::economicBelief(replay,5,Society::BeliefKind::Vacancy);
        check(opening && opening->subject==12 && opening->object==1 && opening->strength==210,
              "economic reports must survive checkpoint reload");
        for(auto* test:{&market,&replay}) {
          auto& ledger = test->s.social;
          const auto treasury = ledger.treasuryGold;
          trade(*test,5,0,Action::TradeBuyFood,Society::BuyConsigned);
          check(ledger.consignments.empty() && ledger.gold[2]==19 && ledger.gold[0]==1 &&
                ledger.treasuryGold==treasury+1 && !ledger.gold[5] && ledger.foodStock[5]==2,
                "commission sale must split eight coins between owner, shop and treasury after reload");
          }
        stock.goodsStock[2] = stock.foodCargo[2] = 1;
        deposit();
        const auto expire = [&]() {
          stock.nextDailyAt = Society::SimTime(market.s.now);
          Society::detail::onSocialEvent(market,0);
          };
        expire();
        check(stock.consignments.empty() && stock.foodCargo[2]==1 && market.flows[2].returned==2,
              "daily close must return the unsold lot");
        deposit();
        stock.goodsStock[2] = stock.foodCargo[2] = 4;
        trade(market,2,0,Action::TradeSellGoods,Society::Reclaim);
        check(stock.consignments.count(0) && stock.foodCargo[2]==4,"a full owner cannot reclaim a fifth lot");
        Society::syncActor(market,0,{1,true});
        check(stock.consignments.empty() && market.flows[2].lotSpoiled==1 && stock.goodsStock[2]==4,
              "an unreturnable lot must spoil once");
        }

        auto closed = Society::makeSim(wMage,cfg);
        closed.flows.resize(wMage.npcs.size());
        auto& ledger = closed.s.social;
        ledger.treasuryGold = 1;
        ledger.merchantFood[0] = 0;
        const auto money = [&]() {
          int64_t total = ledger.treasuryGold;
          for(auto balance:ledger.gold)
            total += balance;
          return total;
          };
        Society::Patch gift{};
        gift.kind = Society::PatchKind::TransferResource;
        gift.npc = 5;
        gift.otherNpc = Society::PlayerId;
        gift.goldDelta = 1;
        Society::PatchResult rejected{};
        const auto initial = money();
        const auto initialGold = ledger.gold;
        const auto initialGoods = ledger.goodsStock;
        const auto initialFood = ledger.foodStock;
        Society::patch(closed,{&gift,1},{&rejected,1});
        check(rejected.status==Society::PatchRejectReason::InvalidArgs && money()==initial,
              "strict economy must reject external resource transfers");
        for(int day=1; day<=7; ++day) {
          runTo(closed,wMage.startTime()+day*Society::DaySeconds);
          check(ledger.treasuryGold>=0 && money()==initial,"strict economy must conserve funded money");
          int64_t expectedTreasury = 1;
          for(size_t i=0; i<closed.flows.size(); ++i) {
            const auto& flows = closed.flows[i];
            expectedTreasury += flows.treasuryDelta(true);
            check(initialGold[i]+flows.goldDelta()==ledger.gold[i] &&
                  initialFood[i]+flows.foodDelta()==ledger.foodStock[i] &&
                  initialGoods[i]+flows.goodsDelta()==ledger.goodsStock[i],"individual daily flows must reconcile");
            }
          check(ledger.treasuryGold==expectedTreasury && ledger.merchantFood[0]==closed.flows[0].shopDelta(),
                "treasury and depleted shop must reconcile daily");
          check(ledger.merchantFood[0]<=int64_t(ledger.stats.tradesGoods)*2,"strict stores cannot restock for free");
          }

        check(closed.flows[3].shiftMissCount+closed.flows[4].shiftMissCount>0,
              "a depleted treasury must skip unfunded guard wages");
        Society::Task due{};
        due.executor = 5;
        due.giver = Society::PlayerId;
        due.status = uint8_t(Society::TaskStatus::Done);
        due.reward = 1;
        due.id = uint32_t(ledger.tasks.size());
        ledger.tasks.push_back(due);
        ledger.unpaidTasks.push_back(due.id);
        ledger.treasuryGold = 10000;
        const auto funded = money();
        runTo(closed,wMage.startTime()+8*Society::DaySeconds);
        check(ledger.unpaidTasks.empty() && money()==funded,"funded rewards must settle without travel");

        // 9ar. P2: Delegated NPC-funded Directive completed abroad must conserve gold (debit giver on returnHome).
        auto simConHome = Society::makeSim(w,cfg);
        auto districtCfg = cfg;
        districtCfg.residentOffset = 8;
        auto simConAbr  = Society::makeSim(w,districtCfg);
        simConHome.s.social.gold[5] = 30; // delegator
        simConHome.s.social.gold[6] = 30; // executor
        Society::Patch pCP{};
        pCP.kind = Society::PatchKind::CreateTask; pCP.npc = 5; pCP.otherNpc = Society::PlayerId;
        pCP.subKind = uint8_t(Society::TaskKind::Directive); pCP.point = 0; pCP.minutes = 180; pCP.goldDelta = 10;
        Society::PatchResult rCP{};
        Society::patch(simConHome,{&pCP,1},{&rCP,1});
        Society::Patch pCC{};
        pCC.kind = Society::PatchKind::CreateTask; pCC.npc = 6; pCC.otherNpc = 5;
        pCC.subKind = uint8_t(Society::TaskKind::Directive); pCC.point = 0; pCC.minutes = 180; pCC.goldDelta = 5;
        pCC.parentTask = rCP.createdId;
        Society::PatchResult rCC{};
        Society::patch(simConHome,{&pCC,1},{&rCC,1});
        // Match real TaskDelegate on a point-targeted Directive: giver=5 (NPC), targetNpc=NoNpc, targetObj=0.
        simConHome.s.social.tasks[rCC.createdId].targetNpc = Society::NoNpc;
        auto tConOut = Society::exportTraveler(simConHome,6,6);
        auto transit = tConOut;
        transit.hasSocial = false;
        transit.gold = 0;
        transit.activeTask = {};
        Society::deserializeTravelerSocial(transit,Society::serializeTravelerSocial(tConOut));
        check(transit.hasSocial && transit.gold==30 && transit.activeTask.id==rCC.createdId,
              "district transit must preserve the wallet and task");
        const uint32_t gCon = Society::importTraveler(simConAbr,transit,0,0);
        runTo(simConAbr,w.startTime()+15*60);
        check(simConAbr.s.social.activeTask[gCon]==Society::NoTask,
              "a visitor's global ID must not resolve to the same-numbered native slot");
        auto tConBack = Society::exportTraveler(simConAbr,gCon,6);
        Society::returnHome(simConHome,6,tConBack,0);
        check(simConHome.s.social.gold[5]==35 && simConHome.s.social.gold[6]==35,
              "delegated NPC-funded task completed abroad must debit giver on returnHome and conserve gold");

        // 9as. P2: Crowded point (>48 residents) must preserve identical candidate menus across checkpoint restore.
        auto simCrd = Society::makeSim(w,cfg);
        auto simCrdSrc = Society::makeSim(w,cfg);
        for(uint32_t k=0; k<60; ++k) {
          auto tg = Society::exportTraveler(simCrdSrc,6,6000+k);
          Society::importTraveler(simCrd,tg,0,0);
          }
        // Trigger swap-and-pop reordering at wp 0 by moving early guests away.
        for(uint32_t k=0; k<16; ++k)
          Society::syncActor(simCrd,8+k,{4,false});
        runTo(simCrd,w.startTime()+10);
        Society::drainEvents(simCrd);
        const std::string crdCk = Society::serialize(simCrd);
        auto simCrd2 = Society::makeSim(w,cfg);
        Society::deserialize(simCrd2,crdCk);
        check(simCrd.s.social.pointOccupants(0)==simCrd2.s.social.pointOccupants(0),
              "crowded-point occupancy order must be preserved bit-for-bit across checkpoint restore");

        // 9at. P2: Relation to a guest with residentId >= slot count must resolve to guest slot in candidate search.
        // The guest is outside the local radius. Sleeping neighbours cannot
        // supply a conversation and must not suppress the longer visit.
        auto visitWorld = w;
        visitWorld.config.decisions.travelLimit = 1;
        auto simRelG = Society::makeSim(visitWorld,cfg);
        for(uint16_t st=0; st<w.stateRow.size(); ++st)
          if(w.stateRow[st]!=Society::NoState && w.config.states.asleep[w.stateRow[st]])
            for(uint32_t i=0; i<w.npcs.size(); ++i)
              if(i!=5)
                simRelG.s.state[i] = st;
        auto simRelSrc = Society::makeSim(w,cfg);
        auto tRelG = Society::exportTraveler(simRelSrc,6,5005);
        const uint32_t gRel = Society::importTraveler(simRelG,tRelG,3,3); // WP_BARRACKS (2 hops from WP_SQUARE)
        Society::upsertRelation(simRelG,5,5005,120,+40,+40,0);
        simRelG.s.needLevel[5*visitWorld.config.needs.size()+visitWorld.socialIdx.needSocial] = 0.2; // low social
        Society::DecisionBatch rgb;
        Society::advanceToMenu(simRelG,rgb,w.startTime()+10);
        bool sawGuestChat = false;
        for(size_t r=0; r<rgb.size(); ++r)
          if(rgb.npc[r]==5)
            for(size_t j=0; j<rgb.count[r]; ++j)
              if(rgb.mask[r*rgb.stride+j] && rgb.menu[r*rgb.stride+j].type==Society::OptionType::Social &&
                 rgb.menu[r*rgb.stride+j].targetNpc==gRel &&
                 rgb.menu[r*rgb.stride+j].socialAction==Society::SocialAction::Chat &&
                 rgb.menu[r*rgb.stride+j].travel>visitWorld.config.decisions.travelLimit)
                sawGuestChat = true;
        check(sawGuestChat,"known guest acquaintance (residentId 5005) must resolve to local slot in social menu");

        // 9au. P2: Outgoing guard paid at shift boundary must retain ShiftHandoff eligibility (DutyHandoffDue).
        auto simHo = Society::makeSim(w,cfg);
        // Run routine-only until 18:00 shift boundary (2 guards -> 12h shifts: 06-18 & 18-06; guard 3 gets paid, DutyHandoffDue set).
        const Society::Time hoEnd = 18*3600+5;
        bool sawHandoffOpt = false;
        while(simHo.s.now<hoEnd) {
          Society::DecisionBatch hb;
          if(Society::advanceToMenu(simHo,hb,hoEnd)==0) break;
          std::vector<Society::Choice> hc(hb.size());
          for(size_t r=0; r<hb.size(); ++r) {
            if(hb.npc[r]==3)
              for(size_t j=0; j<hb.count[r]; ++j)
                if(hb.mask[r*hb.stride+j] && hb.menu[r*hb.stride+j].type==Society::OptionType::Social &&
                   hb.menu[r*hb.stride+j].socialAction==Society::SocialAction::ShiftHandoff)
                  sawHandoffOpt = true;
            hc[r] = {hb.npc[r],0,Society::Chooser::Routine}; // keep everyone on routine
            }
          Society::act(simHo,hc);
          }
        check(sawHandoffOpt,"outgoing guard paid at shift boundary must still be offered ShiftHandoff");

        // 9av. P2: setTravelGoal mid-walk must reindex social occupancy so arrival indexes destination correctly.
        auto simRedir = Society::makeSim(w,cfg);
        Society::syncActor(simRedir,2,{4,false}); // Lobart at wp 4
        Society::setTravelGoal(simRedir,2,3);     // walk 4 -> 0 -> 2 -> 3 (1700 cm = ~214 game sec)
        runTo(simRedir,w.startTime()+130);        // past wp 0 on way to wp 3 (rebased curPoint == 0 != 4)
        Society::setTravelGoal(simRedir,2,1);     // redirect mid-walk toward wp 1
        runTo(simRedir,w.startTime()+400);        // arrives at wp 1
        const uint32_t g1 = w.points.graph[1];
        const bool atDest = simRedir.s.place[2]==1 && simRedir.s.social.isAtPoint(2,g1);
        check(atDest,"setTravelGoal mid-walk must keep social occupancy synchronized at final destination");

        // 9aw. P2: FetchFood targeting guest residentId 10000 must NOT deliver to replacement resident 20000 reusing slot.
        auto simSlot = Society::makeSim(w,cfg);
        auto simSlotSrc = Society::makeSim(w,cfg);
        auto t10k = Society::exportTraveler(simSlotSrc,6,10000);
        const uint32_t g10k = Society::importTraveler(simSlot,t10k,0,0);
        simSlot.s.social.foodStock[5] = 4;
        Society::Patch pFF{};
        pFF.kind = Society::PatchKind::CreateTask; pFF.npc = 5; pFF.otherNpc = g10k;
        pFF.subKind = uint8_t(Society::TaskKind::FetchFood); pFF.point = 0; pFF.minutes = 120;
        Society::PatchResult rFF{};
        Society::patch(simSlot,{&pFF,1},{&rFF,1});
        // Resident 10000 leaves, resident 20000 takes the exact same recycled guest slot!
        Society::exportTraveler(simSlot,g10k,10000);
        auto t20k = Society::exportTraveler(simSlotSrc,6,20000);
        t20k.gold = 0; t20k.foodStock = 0;
        const uint32_t g20k = Society::importTraveler(simSlot,t20k,0,0);
        runTo(simSlot,w.startTime()+15*60);
        check(g20k==g10k && simSlot.s.social.tasks[rFF.createdId].status==uint8_t(Society::TaskStatus::Active) &&
              simSlot.s.social.foodStock[g20k]==0,
              "FetchFood targeting departed guest 10000 must not deliver to replacement guest 20000 in recycled slot");

        // 9ax. P2: In-memory save()/restore() must preserve exact atPoint occupancy order on crowded points.
        auto simMem = Society::makeSim(w,cfg);
        auto simMemSrc = Society::makeSim(w,cfg);
        for(uint32_t k=0; k<55; ++k) {
          auto tg = Society::exportTraveler(simMemSrc,6,7000+k);
          Society::importTraveler(simMem,tg,0,0);
          }
        for(uint32_t k=0; k<12; ++k)
          Society::syncActor(simMem,8+k,{4,false});
        const auto savedMem = Society::save(simMem);
        auto simMem2 = Society::makeSim(w,cfg);
        Society::restore(simMem2,savedMem);
        check(simMem.s.social.pointOccupants(0)==simMem2.s.social.pointOccupants(0),
              "in-memory save()/restore() must preserve exact atPoint occupancy order");

        // 9ay. P2: SettleDebt must not offer TaskDelegate (personal debt cannot be discharged by proxy).
        auto simSd = Society::makeSim(w,cfg);
        Society::upsertRelation(simSd,5,6,120,+40,+120,-10,Society::RelActiveDebt); // Diego owes Lester 10g
        Society::upsertRelation(simSd,5,7,120,+40,+120,0); // Diego trusts Hagen
        Society::Patch pSd{};
        pSd.kind = Society::PatchKind::CreateTask; pSd.npc = 5; pSd.otherNpc = 6;
        pSd.subKind = uint8_t(Society::TaskKind::SettleDebt); pSd.point = 0; pSd.minutes = 120;
        Society::PatchResult rSd{};
        Society::patch(simSd,{&pSd,1},{&rSd,1});
        Society::DecisionBatch sdb;
        Society::advanceToMenu(simSd,sdb,w.startTime());
        bool offeredSdDel = false;
        for(size_t r=0; r<sdb.size(); ++r)
          if(sdb.npc[r]==5)
            for(size_t j=0; j<sdb.count[r]; ++j)
              if(sdb.mask[r*sdb.stride+j] && sdb.menu[r*sdb.stride+j].type==Society::OptionType::Social &&
                 sdb.menu[r*sdb.stride+j].socialAction==Society::SocialAction::TaskDelegate)
                offeredSdDel = true;
        check(!offeredSdDel,"SettleDebt must not offer TaskDelegate to avoid proxy debt discharge");

        // 9az. P2: Compacting expired beliefs must also remap targetObj on suspended delegated DeliverNews parents.
        auto simCmp = Society::makeSim(w,cfg);
        Society::BeliefSlot oldB{}, pinB{};
        oldB.subject = 1; oldB.object = 2; oldB.timeMin = 0; // expires after 3 days
        oldB.kind = uint8_t(Society::BeliefKind::Helped); oldB.source = uint8_t(Society::BeliefSource::Heard); oldB.strength = 100;
        pinB.subject = 5; pinB.object = 6; pinB.timeMin = uint32_t(w.startTime()/60);
        pinB.kind = uint8_t(Society::BeliefKind::Helped); pinB.source = uint8_t(Society::BeliefSource::Saw); pinB.strength = 210;
        Society::addBelief(simCmp,5,oldB); // slot 0
        Society::addBelief(simCmp,5,pinB); // slot 1
        Society::Patch pParC{};
        pParC.kind = Society::PatchKind::CreateTask; pParC.npc = 5; pParC.otherNpc = 7;
        pParC.subKind = uint8_t(Society::TaskKind::DeliverNews); pParC.point = 1; pParC.minutes = 10000;
        Society::PatchResult rParC{};
        Society::patch(simCmp,{&pParC,1},{&rParC,1});
        // Delegate to NPC 6 (clears activeTask[5] while parent stays Active with targetObj == 1).
        Society::addBelief(simCmp,6,pinB);
        Society::Patch pChC{};
        pChC.kind = Society::PatchKind::CreateTask; pChC.npc = 6; pChC.otherNpc = 7;
        pChC.subKind = uint8_t(Society::TaskKind::DeliverNews); pChC.point = 0; pChC.minutes = 10000;
        pChC.parentTask = rParC.createdId;
        Society::PatchResult rChC{};
        Society::patch(simCmp,{&pChC,1},{&rChC,1});
        // Advance clock past gossip TTL and trigger compaction via addBelief on NPC 5.
        simCmp.s.now += 5*Society::DaySeconds;
        Society::BeliefSlot freshB = pinB;
        freshB.subject = 3; freshB.timeMin = uint32_t(simCmp.s.now/60);
        Society::addBelief(simCmp,5,freshB);
        check(simCmp.s.social.tasks[rParC.createdId].targetObj==0,
              "belief compaction must remap targetObj on suspended delegated DeliverNews parent task");

        // 9ba. P2: Delegated parent task must not reward a replacement guest reusing departed executor's slot.
        auto simPEx = Society::makeSim(w,cfg);
        auto simPExSrc = Society::makeSim(w,cfg);
        auto tP10 = Society::exportTraveler(simPExSrc,6,10000);
        tP10.gold = 30;
        const uint32_t gP10 = Society::importTraveler(simPEx,tP10,0,0);
        Society::Patch pGP{};
        pGP.kind = Society::PatchKind::CreateTask; pGP.npc = gP10; pGP.otherNpc = Society::PlayerId;
        pGP.subKind = uint8_t(Society::TaskKind::Directive); pGP.point = 0; pGP.minutes = 180; pGP.goldDelta = 10;
        Society::PatchResult rGP{};
        Society::patch(simPEx,{&pGP,1},{&rGP,1});
        Society::Patch pGC{};
        pGC.kind = Society::PatchKind::CreateTask; pGC.npc = 5; pGC.otherNpc = gP10;
        pGC.subKind = uint8_t(Society::TaskKind::Directive); pGC.point = 0; pGC.minutes = 180;
        pGC.parentTask = rGP.createdId;
        pGC.goldDelta = 5;
        Society::PatchResult rGC{};
        Society::patch(simPEx,{&pGC,1},{&rGC,1});
        simPEx.s.social.tasks[rGC.createdId].targetNpc = Society::NoNpc;
        // Resident 10000 leaves; resident 20000 reuses the exact same guest slot!
        auto departed = Society::exportTraveler(simPEx,gP10,10000);
        auto tP20 = Society::exportTraveler(simPExSrc,6,20000);
        tP20.gold = 30;
        const uint32_t gP20 = Society::importTraveler(simPEx,tP20,0,0);
        runTo(simPEx,w.startTime()+15*60);
        check(gP20==gP10 && simPEx.s.social.gold[gP20]==30,
              "suspended delegated parent must not pay reward to replacement guest reusing departed executor's slot");

        Society::drainEvents(simPEx);
        auto restored = Society::makeSim(w,cfg);
        Society::deserialize(restored,Society::serialize(simPEx));
        auto returned = Society::importTraveler(restored,departed,0,0);
        check(restored.s.social.gold[returned]==35 && restored.s.social.gold[5]==35 &&
              restored.s.social.unpaidTasks.empty(),
              "a returning delegator must receive the reward once, including after reload");

        // 9bb. P2: Declining a proposal while PendingStart is set must re-ask and clear PendingStart (valid checkpoint).
        auto simPS = Society::makeSim(w,cfg);
        simPS.s.mode[6] = uint8_t(Society::Mode::Routine);
        simPS.s.flags[6] |= Society::PendingStart;
        Society::PairedSession psPS{};
        psPS.id = 0; psPS.action = Society::SocialAction::Chat; psPS.phase = Society::PairedPhase::WaitingResponse;
        psPS.initiator = 5; psPS.participants[0] = 5; psPS.participants[1] = 6; psPS.count = 2; psPS.point = 0;
        psPS.deadline = Society::SimTime(w.startTime()+600);
        simPS.s.social.pairs.push_back(psPS);
        simPS.s.social.pairOf[5] = 0;
        Society::SocialProposal propPS{};
        propPS.pairId = 0; propPS.fromNpc = 5; propPS.action = Society::SocialAction::Chat; propPS.point = 0;
        propPS.expiresAt = psPS.deadline;
        simPS.s.social.proposals[6] = propPS;
        simPS.s.want[6] = Society::CauseFreeEntry;
        simPS.s.asked.push_back(6);
        // Decline explicitly then settle decisions and verify checkpoint round-trips without throwing!
        Society::DecisionBatch psB;
        Society::advanceToMenu(simPS,psB,w.startTime());
        std::vector<Society::Choice> psCh;
        Society::teacher(simPS,psB,psCh);
        for(size_t r=0; r<psB.size(); ++r)
          if(psB.npc[r]==6)
            psCh[r] = {6,1,Society::Chooser::Teacher}; // force RespondDecline
        Society::act(simPS,psCh);
        runTo(simPS,w.startTime()+5);
        Society::drainEvents(simPS);
        const std::string psCk = Society::serialize(simPS);
        auto simPS2 = Society::makeSim(w,cfg);
        bool psOk = true;
        try { Society::deserialize(simPS2,psCk); } catch(...) { psOk = false; }
        check(psOk && (simPS.s.flags[6] & Society::PendingStart)==0,
              "declining proposal with PendingStart set must resume routine decision so checkpoint stays valid");

        // 9bc. P2: Starving NPC with 0 gold/food must accept HelpShareFood from a friendly acquaintance.
        auto simHF = Society::makeSim(w,cfg);
        Society::upsertRelation(simHF,6,5,100,+45,+30,0);
        simHF.s.social.gold[6] = 0; simHF.s.social.foodStock[6] = 0;
        simHF.s.needLevel[6*w.config.needs.id.size()+0] = 0.01; // starving!
        Society::PairedSession psHF{};
        psHF.id = 0; psHF.action = Society::SocialAction::HelpShareFood; psHF.phase = Society::PairedPhase::WaitingResponse;
        psHF.initiator = 5; psHF.participants[0] = 5; psHF.participants[1] = 6; psHF.count = 2; psHF.point = 0;
        psHF.foodAmount = 1; psHF.deadline = Society::SimTime(w.startTime()+600);
        simHF.s.social.pairs.push_back(psHF);
        simHF.s.social.pairOf[5] = 0;
        Society::SocialProposal propHF{};
        propHF.pairId = 0; propHF.fromNpc = 5; propHF.action = Society::SocialAction::HelpShareFood;
        propHF.point = 0; propHF.foodAmount = 1; propHF.expiresAt = psHF.deadline;
        simHF.s.social.proposals[6] = propHF;
        simHF.s.want[6] = Society::CauseFreeEntry;
        simHF.s.asked.push_back(6);
        Society::DecisionBatch hfB;
        Society::advanceToMenu(simHF,hfB,w.startTime());
        std::vector<Society::Choice> hfCh;
        Society::teacher(simHF,hfB,hfCh);
        bool acceptedFood = false;
        for(size_t r=0; r<hfB.size(); ++r)
          if(hfB.npc[r]==6 && hfB.menu[r*hfB.stride+hfCh[r].option].socialAction==Society::SocialAction::RespondAccept)
            acceptedFood = true;
        check(acceptedFood,"starving NPC must accept HelpShareFood proposal from friendly acquaintance");

        // 9bd. P2: 2-guard DutyGroup must cover all 24 hours with zero unstaffed shift gaps.
        bool allHoursCovered = true;
        for(int h=0; h<24; ++h) {
          const Society::Time t = Society::Time(h)*3600+60;
          if(!Society::isOnDutyShift(sim,3,t) && !Society::isOnDutyShift(sim,4,t))
            allHoursCovered = false;
          }
        check(allHoursCovered && sim.s.social.dutyGroups[0].shiftHours==12,
              "2-guard DutyGroup must adapt shiftHours to 12h so all 24 hours have an on-duty guard");

        // 9be. P2: Pending Gossip belief slot must be protected & remapped during approach compaction.
        auto simGsp = Society::makeSim(w,cfg);
        Society::BeliefSlot expB{}, chosenB{}, newB{};
        expB.subject = 10; expB.object = 0; expB.timeMin = 0;
        expB.kind = uint8_t(Society::BeliefKind::Helped); expB.source = uint8_t(Society::BeliefSource::Heard); expB.strength = 80;
        chosenB.subject = 11; chosenB.object = 0; chosenB.timeMin = uint32_t(w.startTime()/60);
        chosenB.kind = uint8_t(Society::BeliefKind::Helped); chosenB.source = uint8_t(Society::BeliefSource::Saw); chosenB.strength = 200;
        Society::addBelief(simGsp,5,expB);    // slot 0
        Society::addBelief(simGsp,5,chosenB); // slot 1
        // Put Diego (5) approaching Cardif (0) at WP_TAVERN (1) with Gossip payloadSlot = 1.
        Society::Option gOpt{};
        gOpt.type = Society::OptionType::Social; gOpt.socialAction = Society::SocialAction::Gossip;
        gOpt.targetNpc = 0; gOpt.point = 1; gOpt.payloadSlot = 1;
        Society::DecisionBatch gspB;
        gspB.stride = w.config.decisions.menu;
        gspB.npc.push_back(5); gspB.cause.push_back(Society::CauseFreeEntry); gspB.count.push_back(1);
        gspB.menu.resize(gspB.stride); gspB.mask.resize(gspB.stride,0);
        gspB.menu[0] = gOpt; gspB.mask[0] = 1;
        simGsp.s.batch = gspB;
        Society::Choice gCh{5,0,Society::Chooser::Teacher};
        Society::act(simGsp,{&gCh,1});
        // Expire slot 0 and add unrelated belief subject 12 while Diego is mid-approach!
        simGsp.s.now += 4*Society::DaySeconds;
        chosenB.timeMin = uint32_t(simGsp.s.now/60); // keep chosenB fresh
        simGsp.s.social.beliefBuckets[simGsp.s.social.beliefBucket[5]].slots[1].timeMin = chosenB.timeMin;
        newB = chosenB; newB.subject = 12;
        Society::addBelief(simGsp,5,newB);
        const auto* gAct = Society::chosenActivity(simGsp.s,5);
        check(gAct!=nullptr && gAct->finish==0 && Society::beliefsOf(simGsp,5)[0].subject==11,
              "pending Gossip payloadSlot must remap to chosen belief (subject 11) across compaction");

        // 9bf. P2: Theft witness within NearPointCm at an adjacent graph waypoint must still detect theft.
        std::string adjWitJson = SyntheticWorld;
        replAll(adjWitJson,"[-600.0, 0.0, 0.0]","[-300.0, 0.0, 0.0]");
        const auto wAdj = Society::parseWorld(adjWitJson,SyntheticConfig);
        auto simAdj = Society::makeSim(wAdj,cfg);
        // Diego (5) & sleeping Lester (6) at WP_SQUARE (0,0,0); Pablo (3) stationary at WP_GATE (-300,0,0) (300cm <= NearPointCm!).
        for(uint16_t st=0; st<wAdj.stateRow.size(); ++st)
          if(wAdj.stateRow[st]!=Society::NoState && wAdj.config.states.asleep[wAdj.stateRow[st]]) {
            simAdj.s.state[6] = st; break;
            }
        for(uint32_t u=0; u<8; ++u)
          if(u!=5 && u!=6 && u!=3 && (simAdj.s.place[u]==0 || simAdj.s.place[u]==2))
            Society::syncActor(simAdj,u,{1,false});
        Society::Option stAdj{};
        stAdj.type = Society::OptionType::Social; stAdj.socialAction = Society::SocialAction::Steal;
        stAdj.targetNpc = 6; stAdj.point = 0;
        Society::DecisionBatch adjB;
        adjB.stride = wAdj.config.decisions.menu;
        adjB.npc.push_back(5); adjB.cause.push_back(Society::CauseFreeEntry); adjB.count.push_back(1);
        adjB.menu.resize(adjB.stride); adjB.mask.resize(adjB.stride,0);
        adjB.menu[0] = stAdj; adjB.mask[0] = 1;
        simAdj.s.batch = adjB;
        Society::Choice adjC{5,0,Society::Chooser::Teacher};
        Society::act(simAdj,{&adjC,1});
        check(simAdj.s.social.stats.stealsCaught==1 && !Society::beliefsOf(simAdj,3).empty(),
              "awake witness within NearPointCm at adjacent waypoint must detect theft");

        // 9bg. P2: Recycled guest slot must not inherit previous guest's pairCooldowns.
        auto simCd = Society::makeSim(w,cfg);
        auto simCdSrc = Society::makeSim(w,cfg);
        auto tCd1 = Society::exportTraveler(simCdSrc,6,10000);
        const uint32_t gCd1 = Society::importTraveler(simCd,tCd1,0,0);
        // Put resident 10000 on pair cooldown with Diego (5), then recycle slot with resident 20000.
        simCd.s.social.pairCooldowns[(uint64_t(5)<<32) | 10000u] = Society::SimTime(w.startTime()+3600);
        Society::exportTraveler(simCd,gCd1,10000);
        auto tCd2 = Society::exportTraveler(simCdSrc,6,20000);
        const uint32_t gCd2 = Society::importTraveler(simCd,tCd2,0,0);
        simCd.s.needLevel[5*w.config.needs.id.size()+2] = 0.2;
        Society::DecisionBatch cdB;
        Society::advanceToMenu(simCd,cdB,w.startTime());
        bool sawNewGuest = false;
        for(size_t r=0; r<cdB.size(); ++r)
          if(cdB.npc[r]==5)
            for(size_t j=0; j<cdB.count[r]; ++j)
              if(cdB.mask[r*cdB.stride+j] && cdB.menu[r*cdB.stride+j].type==Society::OptionType::Social &&
                 cdB.menu[r*cdB.stride+j].targetNpc==gCd2)
                sawNewGuest = true;
        check(gCd2==gCd1 && sawNewGuest,
              "replacement guest reusing slot must not inherit previous guest's pair cooldowns");

        // 9bh. P2: Routine-less human decider must resume decisions after syncActor() even when needs are already critical.
        Society::World wNoRtSync = w;
        wNoRtSync.npcs.routineBegin[8] = wNoRtSync.npcs.routineBegin[7];
        wNoRtSync.npcs.startState[7] = 0;
        auto simNRS = Society::makeSim(wNoRtSync,cfg);
        simNRS.s.needLevel[7*wNoRtSync.config.needs.id.size()+0] = 0.05; // already critical hunger
        runTo(simNRS,wNoRtSync.startTime()+10);
        Society::syncActor(simNRS,7,{0,false});
        Society::DecisionBatch nrsB;
        Society::advanceToMenu(simNRS,nrsB,wNoRtSync.startTime()+3600);
        bool askedNrs = false;
        for(uint32_t id:nrsB.npc)
          if(id==7) askedNrs = true;
        check(askedNrs,"routine-less decider must resume decisions after syncActor() with critical needs");

        // 9bi. P2: Cross-world imported beliefs about source-local NPC slots must not incriminate unrelated destination NPCs.
        Society::World wAlienB = w;
        wAlienB.exportHash ^= 0x0F0F0F0F0F0F0F0FULL;
        auto simSrcB = Society::makeSim(w,cfg);
        auto simDstB = Society::makeSim(wAlienB,cfg);
        Society::BeliefSlot locMur{}, plyFame{};
        locMur.subject = 5; locMur.object = 0; locMur.timeMin = uint32_t(w.startTime()/60);
        locMur.kind = uint8_t(Society::BeliefKind::Murder); locMur.source = uint8_t(Society::BeliefSource::Saw); locMur.strength = 250;
        plyFame.subject = Society::PlayerId; plyFame.object = 0; plyFame.timeMin = uint32_t(w.startTime()/60);
        plyFame.kind = uint8_t(Society::BeliefKind::Fame); plyFame.source = uint8_t(Society::BeliefSource::Saw); plyFame.strength = 200;
        Society::addBelief(simSrcB,6,locMur);
        Society::addBelief(simSrcB,6,plyFame);
        auto tCrossB = Society::exportTraveler(simSrcB,6,9010);
        const uint32_t gCrossB = Society::importTraveler(simDstB,tCrossB,0,0);
        const auto impB = Society::beliefsOf(simDstB,gCrossB);
        check(impB.size()==1 && impB[0].subject==Society::PlayerId,
              "cross-world belief import must drop source-local NPC slot subjects while keeping PlayerId beliefs");
        locMur.subject = 4;
        Society::addBelief(simDstB,gCrossB,locMur);
        const auto back = Society::exportTraveler(simDstB,gCrossB,9010);
        Society::returnHome(simSrcB,6,back,0);
        for(const auto& belief:Society::beliefsOf(simSrcB,6))
          check(belief.subject!=4,"returnHome must not accuse an unrelated local resident");

        // 9bj. Precomputed World::SocialIndices, flat intrusive atPoint, and O(1) guestSlotByResId parity.
        {
          check(w.socialIdx.ready,"parseWorld must precompute World::SocialIndices");
          Society::World wFallback = w;
          wFallback.socialIdx = Society::World::SocialIndices{}; // force string-scan fallback path
          auto simFast = Society::makeSim(w,cfg);
          auto simSlow = Society::makeSim(wFallback,cfg);
          const Society::Time parityEnd = w.startTime()+12*3600;
          auto runAndCollect = [&](Society::Sim& s) {
            std::string j;
            Society::DecisionBatch b;
            std::vector<Society::Choice> ch;
            while(Society::advanceToMenu(s,b,parityEnd)!=0) {
              Society::teacher(s,b,ch);
              Society::act(s,ch);
              Society::Journal::append(j,Society::drainEvents(s));
              }
            Society::Journal::append(j,Society::drainEvents(s));
            return std::pair{std::move(j),Society::serialize(s)};
            };
          const auto [jFast,ckFast] = runAndCollect(simFast);
          const auto [jSlow,ckSlow] = runAndCollect(simSlow);
          check(jFast==jSlow,"precomputed World::SocialIndices journal must match string-scan fallback bit-for-bit");
          check(ckFast==ckSlow,"precomputed World::SocialIndices checkpoint must match string-scan fallback bit-for-bit");

          // Verify guestSlotByResId stays synchronized across import, export, dead syncActor, slot reuse, save/restore, and deserialize.
          auto simG    = Society::makeSim(w,cfg);
          auto simGSrc = Society::makeSim(w,cfg);
          std::vector<uint32_t> guestSlots;
          for(uint32_t k=0; k<16; ++k) {
            auto tg = Society::exportTraveler(simGSrc,6,11000u+k);
            guestSlots.push_back(Society::importTraveler(simG,tg,0,0));
            }
          check(simG.s.guestSlotByResId.size()==16u,"guestSlotByResId must index all 16 active guests");
          for(uint32_t k=0; k<16; ++k) {
            const auto it = simG.s.guestSlotByResId.find(11000u+k);
            check(it!=simG.s.guestSlotByResId.end() && it->second==guestSlots[k],"guestSlotByResId mismatch after import");
            }
          // Export 4 guests and kill 4 guests -> verify removal from guestSlotByResId and flat atPoint head/mid/tail unlink.
          for(uint32_t k=0; k<4; ++k)
            Society::exportTraveler(simG,guestSlots[k],11000u+k);
          for(uint32_t k=4; k<8; ++k)
            Society::syncActor(simG,guestSlots[k],{0,true});
          check(simG.s.guestSlotByResId.size()==8u,"guestSlotByResId must drop exported and dead guests");
          for(uint32_t k=0; k<8; ++k)
            check(!simG.s.guestSlotByResId.contains(11000u+k),"departed/dead guest must be absent from guestSlotByResId");
          // Re-import 4 replacement guests into recycled slots.
          for(uint32_t k=0; k<4; ++k) {
            auto tg = Society::exportTraveler(simGSrc,6,12000u+k);
            const uint32_t reused = Society::importTraveler(simG,tg,0,0);
            const auto it = simG.s.guestSlotByResId.find(12000u+k);
            check(it!=simG.s.guestSlotByResId.end() && it->second==reused,"guestSlotByResId must track recycled guest slot");
            }
          check(simG.s.guestSlotByResId.size()==12u,"guestSlotByResId must reflect 12 active guests after reuse");
          // Verify serialize/deserialize and in-memory save/restore preserve both guestSlotByResId and flat atPoint order.
          runTo(simG,w.startTime()+10);
          Society::drainEvents(simG);
          const std::string gCk = Society::serialize(simG);
          auto simGDes = Society::makeSim(w,cfg);
          Society::deserialize(simGDes,gCk);
          check(simGDes.s.guestSlotByResId==simG.s.guestSlotByResId,"deserialize must rebuild exact guestSlotByResId");
          check(simGDes.s.social.pointOccupants(0)==simG.s.social.pointOccupants(0),
                "deserialize must preserve flat intrusive atPoint order");
          auto simGRes = Society::makeSim(w,cfg);
          Society::restore(simGRes,Society::save(simG));
          check(simGRes.s.guestSlotByResId==simG.s.guestSlotByResId,"restore must preserve exact guestSlotByResId");
          check(simGRes.s.social.pointOccupants(0)==simG.s.social.pointOccupants(0),
                "restore must preserve flat intrusive atPoint order");
          Society::reset(simG,42);
          check(simG.s.guestSlotByResId.empty(),"reset must clear guestSlotByResId");
        }

        // 9bk. Crowded-bucket (>48) removal must preserve swap-tail order and select identical candidate IDs.
        {
          auto simCrowd    = Society::makeSim(w,cfg);
          auto simCrowdSrc = Society::makeSim(w,cfg);
          // Isolate bucket 0 to native 5 plus imported guests so all 48 candidate slots come solely from bucket 0.
          for(uint32_t u=0; u<w.npcs.size(); ++u)
            if(u!=5)
              Society::syncActor(simCrowd,u,{0,true});
          const uint32_t g0 = w.points.graph[0];
          std::vector<uint32_t> expected{5u};
          auto swapPopExpected = [&](uint32_t id) {
            const auto it = std::find(expected.begin(),expected.end(),id);
            check(it!=expected.end(),"expected bucket occupant missing");
            *it = expected.back();
            expected.pop_back();
            };
          // Import 48 non-decider guests (slots 8..55, fill the 48-candidate cap without Chat) and 4 decider guests (56..59).
          const auto tBase = Society::exportTraveler(simCrowdSrc,6,13000u);
          for(uint32_t k=0; k<52; ++k) {
            auto tg = tBase;
            tg.residentId = 13000u+k;
            if(k<48)
              tg.flags = uint8_t(tg.flags & ~Society::Guest::Decider);
            else
              tg.flags = uint8_t(tg.flags | Society::Guest::Decider);
            const uint32_t slot = Society::importTraveler(simCrowd,tg,0,0);
            expected.push_back(slot);
            }
          check(simCrowd.s.social.pointOccupants(g0)==expected,"crowded bucket initial order mismatch");

          // Remove early guests 8 and 9 from the >48 bucket: swap-tail moves 59 and 58 into indices 1 and 2,
          // bringing {58, 59} inside the 48-candidate cap while leaving {56, 57} outside (simple unlink would pick {56, 57}).
          Society::syncActor(simCrowd,expected[1],{4,false}); swapPopExpected(expected[1]);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after first mid removal");
          Society::syncActor(simCrowd,expected[2],{4,false}); swapPopExpected(expected[2]);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after second mid removal");

          Society::DecisionBatch cb;
          Society::advanceToMenu(simCrowd,cb,w.startTime()+10);
          std::vector<uint32_t> chatTargets;
          bool foundRow5 = false;
          for(size_t r=0; r<cb.npc.size(); ++r) {
            if(cb.npc[r]!=5) continue;
            foundRow5 = true;
            const size_t base = r*cb.stride;
            for(size_t j=0; j<cb.count[r]; ++j) {
              const auto& o = cb.menu[base+j];
              if(cb.mask[base+j]!=0 && o.type==Society::OptionType::Social &&
                 o.socialAction==Society::SocialAction::Chat)
                chatTargets.push_back(o.targetNpc);
              }
            }
          check(foundRow5,"crowded-bucket test must generate decision menu for resident 5");
          const std::vector<uint32_t> wantChat{58u,59u};
          check(chatTargets==wantChat,
                "crowded-bucket swap-tail removal must expose tail-swapped candidate IDs {58,59} instead of {56,57}");

          // Exercise remaining swap-tail branches on bucket 0: head, adjacent-to-tail, and tail removals.
          const uint32_t headId = expected.front();
          Society::syncActor(simCrowd,headId,{4,false}); swapPopExpected(headId);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after head removal");
          const uint32_t adjTailId = expected[expected.size()-2];
          Society::syncActor(simCrowd,adjTailId,{4,false}); swapPopExpected(adjTailId);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after adjacent-to-tail removal");
          const uint32_t tailId = expected.back();
          Society::syncActor(simCrowd,tailId,{4,false}); swapPopExpected(tailId);
          check(simCrowd.s.social.pointOccupants(g0)==expected,"swap-tail order mismatch after tail removal");

          // Exercise small-bucket edge cases on wp 3: 3-elem head -> 2-elem head -> sole-elem removal.
          const uint32_t g3 = w.points.graph[3];
          Society::syncActor(simCrowd,56,{3,false});
          Society::syncActor(simCrowd,57,{3,false});
          Society::syncActor(simCrowd,58,{3,false});
          check(simCrowd.s.social.pointOccupants(g3)==std::vector<uint32_t>({56u,57u,58u}),"3-elem bucket setup mismatch");
          Society::syncActor(simCrowd,56,{4,false});
          check(simCrowd.s.social.pointOccupants(g3)==std::vector<uint32_t>({58u,57u}),"3-elem head swap-tail mismatch");
          Society::syncActor(simCrowd,58,{4,false});
          check(simCrowd.s.social.pointOccupants(g3)==std::vector<uint32_t>({57u}),"2-elem head swap-tail mismatch");
          Society::syncActor(simCrowd,57,{4,false});
          check(simCrowd.s.social.pointOccupants(g3).empty() && simCrowd.s.social.pointCount(g3)==0u,
                "sole-elem removal must leave empty bucket");
        }
      }
    }

    // Two residents race for the same portion. A later arrival can take the alternative route.
    {
      std::string source = SyntheticConfig;
      source.insert(source.find(R"("enabled": true)"),R"("strict_economy": true, "forage_capacity": 1, "forage_regen_hours": 1, )");
      source.insert(source.find(R"({"state": "ZS_STAND_EATING")"),
                    R"({"state":"ZS_FORAGE","kind":"free","asleep":false,"fill_hours":{"food":2}},)");
      source.insert(source.find(R"({"kind": "bed")"),
                    R"({"kind":"forage","schemes":[],"freepoints":[],"at":"outdoors","state":"ZS_FORAGE",)"
                    R"("fill_hours":{"food":2},"capacity":2,"minutes":10},)");
      auto wild = Society::parseWorld(SyntheticWorld,source);
      wild.exportHash = w.exportHash;
      auto gather = Society::makeSim(wild,cfg);
      gather.flows.resize(wild.npcs.size());
      Society::startEnergy(gather);
      const auto start = wild.startTime();
      bool fallback = false;
      const auto visit = [&](Society::Sim& town, Society::Time until) {
        Society::DecisionBatch menu;
        while(Society::advanceToMenu(town,menu,until)>0) {
          std::vector<Society::Choice> pick;
          for(size_t row=0; row<menu.size(); ++row) {
            const auto npc = menu.npc[row];
            pick.push_back({npc,0,Society::Chooser::External});
            if(npc!=5 && npc!=6)
              continue;
            for(uint16_t j=1; j<menu.count[row]; ++j) {
              const auto at = row*menu.stride+j;
              const auto& opt = menu.menu[at];
              if(!menu.mask[at] || opt.type!=Society::OptionType::Point || opt.state!=wild.forageState)
                continue;
              if(opt.point==0 && (town.s.now==start || town.s.now==start+3600))
                pick.back().option = j;
              if(npc==6 && opt.point!=0 && town.s.now==start && town.flows[6].forageEmpty && !fallback) {
                pick.back().option = j;
                fallback = true;
                }
              }
            }
          Society::act(town,pick);
          }
        };
      visit(gather,start+1);
      check(gather.flows[5].forageTaken==1 && gather.flows[6].forageEmpty==1 &&
            gather.flows[6].forageSkipped>0 && fallback,"depletion must redirect the second gatherer");
      Society::drainEvents(gather);
      auto saved = Society::serialize(gather);
      visit(gather,start+300);
      const auto food = wild.socialIdx.needFood;
      Society::detail::adjustNeedLevel(gather,5,food,-0.75);
      const auto before = Society::needLevel(gather,5,food);
      gather.s.social.foodCargo[5] = gather.s.social.goodsStock[5] = 1;
      const auto packet = Society::exportTraveler(gather,5,5);
      using Society::Energy;
      check(gather.s.energy[5].intake==500*Energy::Scale && gather.s.energy[5].spent==300*205,
            "half of a ten-minute gather credits half a meal and charges five minutes of field work");
      Society::Traveler arrived;
      Society::deserializeTravelerSocial(arrived,Society::serializeTravelerSocial(packet));
      check(packet.needLevel[food]==before+0.375 && arrived.foodCargo==1,"travel must preserve partial meals and cargo");
      check(gather.flows[5].foragePartialSec==300 && gather.flows[5].forageEaten==0 &&
            gather.s.social.forageReady[0]==start+3600,"interruption credits only work done without refunding the source");
      auto resumed = Society::makeSim(wild,cfg);
      resumed.flows.resize(wild.npcs.size());
      Society::deserialize(resumed,saved);
      {
        auto probe = resumed;
        const auto decay = Society::needDecay(probe,5,food);
        check(probe.portionKcal==1000 && probe.satietyPercent==100 && decay>0,"legacy portions and appetite by default");
        probe.portionKcal = 1500;
        probe.satietyPercent = 150;
        Society::updateEnergy(probe,5);
        auto& ledger = probe.s.energy[5];
        ledger.reserve = Energy::Capacity-1000*Energy::Scale;
        Society::consumeEnergy(probe,5,300,600);
        check(ledger.intake==750*Energy::Scale && ledger.reserve==Energy::Capacity-250*Energy::Scale &&
              !ledger.overflow && Society::needDecay(probe,5,food)==decay,
              "a half gather credits half a larger portion without triggering full satiety");
        Society::consumeEnergy(probe,5);
        check(ledger.intake==2250*Energy::Scale && ledger.reserve==Energy::Capacity &&
              ledger.overflow==1250*Energy::Scale && std::abs(Society::needDecay(probe,5,food)*1.5-decay)<1e-12,
              "a full portion slows appetite and records only the excess above capacity as overflow");
      }
      // Same intake over a day, changing only timing, quantity or activity.
      const auto balance = [&](Society::Time mealAt, int portions, bool walking) {
        auto probe = resumed;
        auto& state = probe.s;
        state.needState[5] = Society::NoState;
        state.flags[5] = walking ? Society::NeedMoving : 0;
        state.now = start+mealAt;
        for(int i=0; i<portions; ++i)
          Society::consumeEnergy(probe,5);
        state.now = start+Society::DaySeconds;
        Society::updateEnergy(probe,5);
        return state.energy[5];
        };
      auto early = balance(18*3600,1,false);
      auto late = balance(20*3600,1,false);
      check(early.reserve==late.reserve && late.minimum<early.minimum &&
            late.reserve==Energy::Initial-800*Energy::Scale &&
            balance(20*3600,2,false).reserve==late.reserve+1000*Energy::Scale &&
            balance(20*3600,1,true).spent==4800*Energy::Scale,
            "meal timing changes the minimum, quantity and activity change the balance");
      // Rest costs 1800 kcal/day. Deliver equal portions at each day opening.
      auto feeding = [&](int days, int portions, int recovery) {
        auto probe = resumed;
        auto& state = probe.s;
        state.needState[5] = Society::NoState;
        state.flags[5] = 0;
        state.now = start;
        for(int day=0; day<days+recovery; ++day) {
          for(int i=0; i<(day<days ? portions : 3); ++i)
            Society::consumeEnergy(probe,5);
          state.now += Society::DaySeconds;
          Society::updateEnergy(probe,5);
          }
        return state.energy[5];
        };
      check(feeding(25,2,0).depletionTicks==0 && feeding(10,0,0).depletion()==2 &&
            feeding(21,1,0).depletionTicks==0 && feeding(22,1,0).depletion()==1,
            "empty reserve needs sustained exposure despite daily small meals");
      check(feeding(25,1,0).depletion()==7 && feeding(25,1,1).depletion()==6 &&
            feeding(25,1,7).depletion()==0 && feeding(25,1,8).depletionTicks==0,
            "regular replenishment restores capacity gradually");
      auto kitchen = resumed;
      kitchen.hearthKind = 0;
      auto& activity = *Society::chosenActivity(kitchen.s,5);
      activity.kind = kitchen.hearthKind;
      activity.begin = Society::NoSimTime;
      kitchen.s.needState[5] = wild.offDutyState;
      kitchen.s.now = start+3600;
      Society::updateEnergy(kitchen,5);
      activity.begin = Society::detail::toSimTime(kitchen.s.now);
      kitchen.s.now += 3600;
      Society::updateEnergy(kitchen,5);
      check(kitchen.s.energy[5].spent==3600*(60+105),"idle at home and using a hearth have different costs");
      auto partial = resumed;
      visit(partial,start+300);
      Society::updateEnergy(partial,5);
      check(partial.s.energy.at(5).reserve==Energy::Initial-300*205,
            "checkpoint preserves the open gathering interval");
      check(resumed.s.social.forageReady[0]==start+3600,"checkpoint must preserve depleted gathering points");
      visit(resumed,start+3600);
      check(resumed.s.energy[5].intake==1000*Energy::Scale && resumed.s.energy[6].intake==1000*Energy::Scale,
            "complete gathering credits one meal per resident");
      check(resumed.flows[5].forageEaten==1 && resumed.flows[6].forageEaten==1,
            "the second resident must finish at an alternative source");
      Society::detail::askSocial(resumed,6,Society::CauseFreeEntry);
      visit(resumed,start+3600);
      check(resumed.s.social.forageReady[0]==start+7200,"one portion must regenerate after an hour");
    }

    const auto& st = sim.s.social.stats;
    std::printf("3-day synthetic social stats: paired_chats=%llu joins=%llu acc=%llu dec=%llu gossips=%llu "
                "trades(meal=%llu food=%llu goods=%llu) tasks(done=%llu fail=%llu) handoffs=%llu shifts_paid=%llu\n",
                (unsigned long long)st.pairedChats,(unsigned long long)st.groupJoins,
                (unsigned long long)st.proposalsAccepted,(unsigned long long)st.proposalsDeclined,
                (unsigned long long)st.gossipsPassed,(unsigned long long)st.tradesMeal,
                (unsigned long long)st.tradesFood,(unsigned long long)st.tradesGoods,
                (unsigned long long)st.tasksCompleted,(unsigned long long)st.tasksFailed,
                (unsigned long long)st.shiftHandoffs,(unsigned long long)st.shiftsPaid);

    check(st.pairedChats>0,"paired Chat protocol must produce completed paired chats");
    check(st.proposalsAccepted>0,"Respond [Accept, Decline] must accept proposals");
    check(st.gossipsPassed>0,"gossip must propagate beliefs between NPCs");
    check(st.tradesMeal+st.tradesFood+st.tradesGoods>0,"economy must execute real trades");
    check(st.tasksCompleted>0,"Patch-created task must be executed by SocPolicy/teacher");
    check(st.shiftsPaid+st.shiftHandoffs>0,"DutyGroup guards must receive shift pay / handoffs");

    // 8. Verify Journal v8 header emitted when social.enabled == true.
    const std::string jh = Society::Journal::header(w,42,"teacher");
    uint32_t jver = 0;
    for(size_t i=0; i<4; ++i)
      jver |= uint32_t(uint8_t(jh[8+i]))<<(8*i);
    check(jver==Society::Journal::SocialVersion,"social config must write Journal v8 header");

    // 10. Issue #2713 contracts: lazy relPool & validation, FlatMap fuzz & 256-NPC Sim copy,
    // 512-waypoint O(qt) BFS + 0-alloc, walk memo + Nearby fast-path + 0-alloc, RowNeedMemo SameSecondCache parity.
    testLazyRelPoolAndValidation(cfg);
    testFlatMapAndSimCopy(cfg);
    testBfsAndCandStamp(cfg);
    testWalkMemoAndNearbyFastPath(cfg);
    testRowNeedMemoSameSecondCacheParity(w,cfg);

    if(failures>0) {
      std::printf("FAILED: %d checks failed\n",failures);
      return EXIT_FAILURE;
      }
    std::printf("PASS: gothic-society-social-contract (all checks passed)\n");
    return EXIT_SUCCESS;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"EXCEPTION: %s\n",e.what());
    return EXIT_FAILURE;
    }
  }
