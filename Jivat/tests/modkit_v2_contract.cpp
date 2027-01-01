// Phase R2 SDK v2.0 & build-world contract test (zero Gothic II files required):
//   1. Declarative data/ schemas (worlds.json, npcs.json, mobs.json, spells.json, rules.json)
//      + cross-reference freeze validation & negative tests.
//   2. Headless vertical slice exercising every SDK v2.0 query.*, tx:*, event
//      (world_loaded, zone_enter/exit box+sphere, npc_death, interact, level_up, tick),
//      and <=0.25 ms read-only hooks (combat.formula, level.up).
//   3. buildWorldFromGlb on a synthetic Blender-convention .glb with markers
//      (WP_START, WP_FORGE, FP_GUARD, ZONE_VILLAGE, SPAWN_GUARD, MOB_ANVIL, LIGHT_TORCH),
//      Jolt collision verification, Recast/Detour navmesh.bin bake + NavMesh::loadCache,
//      and live standalone GameSession boot via ModGameRules.

#include "commandline.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "gothicglb.h"
#include "modkit/contentregistry.h"
#include "modkit/modgamerules.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "physics/navmesh.h"
#include "resources.h"
#include "tools/mod_worldbuilder.h"
#include "world/objects/npc.h"
#include "world/simeventbus.h"
#include "world/statuseffects.h"
#include "world/world.h"

#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

#if defined(_WIN32)
#  include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MODKIT_V2_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_MODKIT_V2_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MODKIT_V2_HAS_ASAN 1
#endif
#if !defined(GOTHIC_MODKIT_V2_HAS_ASAN)
#  define GOTHIC_MODKIT_V2_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_MODKIT_V2_HAS_ASAN == 0);

#if !GOTHIC_MODKIT_V2_HAS_ASAN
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

#if !GOTHIC_MODKIT_V2_HAS_ASAN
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

int failCount = 0;

void expect(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

void writeText(const std::filesystem::path& path, const std::string& content) {
  if(path.has_parent_path())
    std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out << content;
  }

// Generates a standard right-handed Y-up glTF 2.0 .glb in metres with:
//   - 40m x 40m terrain plane at Y=0 (CCW upward winding)
//   - Marker nodes: WP_START, WP_FORGE, FP_GUARD, ZONE_VILLAGE, SPAWN_GUARD, MOB_ANVIL, LIGHT_TORCH
void writeSyntheticSceneGlb(const std::filesystem::path& path) {
  constexpr int   N    = 8;
  constexpr float Half = 20.f; // metres
  constexpr float Step = (2.f * Half) / float(N);

  std::vector<float> pos;
  std::vector<float> nrm;
  std::vector<float> uv;
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      pos.push_back(x);
      pos.push_back(0.f);
      pos.push_back(z);
      nrm.push_back(0.f);
      nrm.push_back(1.f);
      nrm.push_back(0.f);
      uv.push_back(float(ix) / float(N));
      uv.push_back(float(iz) / float(N));
      }
    }

  std::vector<uint32_t> idx;
  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);
      idx.push_back(v00); idx.push_back(v01); idx.push_back(v10);
      idx.push_back(v10); idx.push_back(v01); idx.push_back(v11);
      }
    }

  gothicglb::GlbBuilder glb;
  const std::string minMax = ",\"min\":[-20,0,-20],\"max\":[20,0,20]";
  const size_t aPos = glb.accessor(pos, 5126, "VEC3", 3, false, 34962, minMax);
  const size_t aNrm = glb.accessor(nrm, 5126, "VEC3", 3, false, 34962);
  const size_t aUv  = glb.accessor(uv,  5126, "VEC2", 2, false, 34962);
  const size_t aIdx = glb.accessor(idx, 5125, "SCALAR", 1, false, 34963);

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"modkit_v2_contract\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0,1,2,3,4,5,6,7]}],"
    "\"nodes\":["
      "{\"name\":\"Terrain\",\"mesh\":0},"
      "{\"name\":\"WP_START\",\"translation\":[0,0.5,0]},"
      "{\"name\":\"WP_FORGE\",\"translation\":[-5,0,4]},"
      "{\"name\":\"FP_GUARD\",\"translation\":[4,0,-3]},"
      "{\"name\":\"ZONE_VILLAGE\",\"translation\":[0,1,10],\"scale\":[4,3,4]},"
      "{\"name\":\"SPAWN_GUARD\",\"translation\":[-3,0.5,2]},"
      "{\"name\":\"MOB_ANVIL\",\"translation\":[-5,0,4]},"
      "{\"name\":\"LIGHT_TORCH\",\"translation\":[0,2.5,2],\"scale\":[6,6,6]}"
    "],"
    "\"meshes\":[{\"name\":\"Terrain\",\"primitives\":[{"
      "\"attributes\":{\"POSITION\":" + std::to_string(aPos) +
      ",\"NORMAL\":" + std::to_string(aNrm) +
      ",\"TEXCOORD_0\":" + std::to_string(aUv) + "},"
      "\"indices\":" + std::to_string(aIdx) + ",\"material\":0,\"mode\":4}]}],"
    "\"materials\":[{\"name\":\"STONE_COURTYARD\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.6,0.6,0.55,1.0]}}],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  }

void createV2ModSkeleton(const std::filesystem::path& modRoot, const std::string& worldDirRel) {
  writeText(modRoot / "mod.json", R"({
  "id": "valoria",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Valoria RPG",
  "game": {
    "entry_world": "VALLEY.ZEN",
    "start_waypoint": "WP_START"
  },
  "state_schema": 1,
  "data": [
    "data/items.json",
    "data/npcs.json",
    "data/mobs.json",
    "data/spells.json",
    "data/rules.json",
    "data/worlds.json"
  ],
  "patches": []
})");

  writeText(modRoot / "data/items.json", R"({
  "items": [
    {
      "id": "valoria:iron_sword",
      "name": "Iron Sword",
      "description": "Forged blade of Valoria.",
      "category": "weapon",
      "damage": 35,
      "base_value": 120,
      "stackable": false
    },
    {
      "id": "valoria:healing_herb",
      "name": "Healing Herb",
      "description": "Restores vitality.",
      "category": "potion",
      "base_value": 15,
      "stackable": true
    }
  ]
})");

  writeText(modRoot / "data/npcs.json", R"({
  "npcs": [
    {
      "id": "valoria:guard",
      "name": "Village Guard",
      "guild": 1,
      "level": 4,
      "attrs": { "hp": 220, "hp_max": 220, "mana": 30, "mana_max": 30, "str": 45, "dex": 25 },
      "equipment": ["valoria:iron_sword"],
      "inventory": [{ "item_id": "valoria:healing_herb", "count": 2 }],
      "ai_persona": "guard_watch"
    }
  ]
})");

  writeText(modRoot / "data/mobs.json", R"({
  "mobs": [
    {
      "id": "valoria:anvil",
      "name": "Blacksmith Anvil",
      "scheme": "BSANVIL",
      "visual": "anvil.glb",
      "on_use_event": "valoria:anvil_used"
    }
  ]
})");

  writeText(modRoot / "data/spells.json", R"({
  "spells": [
    {
      "id": "valoria:firebolt",
      "name": "Firebolt",
      "cost_mana": 12,
      "damage": 48,
      "damage_type": "fire",
      "cooldown_ms": 600,
      "range": 1800,
      "target_mode": "target",
      "vfx": "MFX_FIREBOLT"
    }
  ]
})");

  writeText(modRoot / "data/rules.json", R"({
  "rules": {
    "id": "valoria:core_rules",
    "start_attrs": { "hp": 120, "hp_max": 120, "mana": 40, "mana_max": 40, "str": 20, "dex": 15 },
    "xp_thresholds": [200, 500, 1000],
    "lp_per_level": 12,
    "hp_per_level": 18,
    "trade_multiplier": 0.4,
    "fall_damage_threshold": 600.0
  }
})");

  writeText(modRoot / "data/worlds.json", std::string(R"({
  "worlds": [
    {
      "id": "valoria:valley",
      "world_file": "VALLEY.ZEN",
      "content_dir": ")") + worldDirRel + R"(",
      "start_waypoint": "WP_START",
      "start_point": [0, 50, 0],
      "navmesh": "navmesh.bin",
      "zones": [
        { "id": "village", "shape": "box", "center": [0, 100, 1000], "half_extents": [400, 300, 400] },
        { "id": "shrine",  "shape": "sphere", "center": [800, 0, 800], "radius": 250 }
      ],
      "spawns": [
        { "npc_id": "valoria:guard", "pos": [300, 50, 200], "count": 1 }
      ]
    }
  ]
})");

  writeText(modRoot / "scripts/main.luau", R"(
events.on("modkit:world_loaded", function(ev)
  state.set("loaded_world", ev.world_id)
  state.set("world_loaded_count", (state.get("world_loaded_count") or 0) + 1)
  world.transaction(function(tx)
    tx:set_time(14, 30)
    tx:set_weather("rain")
    tx:set_camera_mode("dialog")
    tx:play_sound("SFX_CHIME")
  end)
end)

events.on("modkit:zone_enter", function(ev)
  state.set("last_zone_enter", ev.zone_id)
  state.set("zone_enters", (state.get("zone_enters") or 0) + 1)
  if ev.zone_id == "village" then
    world.transaction(function(tx)
      tx:spawn_item("valoria:healing_herb", {0, 50, 1000}, 1)
    end)
  end
end)

events.on("modkit:zone_exit", function(ev)
  state.set("last_zone_exit", ev.zone_id)
  state.set("zone_exits", (state.get("zone_exits") or 0) + 1)
end)

events.on("modkit:npc_death", function(ev)
  state.set("last_killed", ev.victim)
  state.set("death_count", (state.get("death_count") or 0) + 1)
  if ev.killer ~= nil and ev.killer ~= 0 then
    world.transaction(function(tx)
      tx:add_xp(ev.killer, 250)
    end)
  end
end)

events.on("modkit:interact", function(ev)
  state.set("last_interact_mob", ev.mob_id)
  world.transaction(function(tx)
    tx:spawn_npc("valoria:guard", {100, 0, 100})
  end)
end)

events.on("modkit:level_up", function(ev)
  state.set("level_up_new_level", ev.new_level)
  state.set("level_up_lp", ev.lp_gained)
  state.set("level_up_hp", ev.hp_gained)
end)

events.on("modkit:tick", function(ev)
  state.set("tick_count", (state.get("tick_count") or 0) + 1)
  local pos = query.entity_pos(query.hero_id())
  if pos ~= nil then
    state.set("hero_z", pos.z)
  end
  local nearby = query.entities_in_radius({0, 0, 0}, 5000)
  state.set("nearby_count", #nearby)
  local r = query.rules()
  state.set("rules_lp", r.lp_per_level)
  local sp = query.spell("valoria:firebolt")
  if sp ~= nil then
    state.set("firebolt_dmg", sp.damage)
  end
  local arch = query.npc_archetype("valoria:guard")
  if arch ~= nil then
    state.set("guard_level", arch.level)
  end
end)

hooks.register("combat.formula", function(ctx)
  local dmg = ctx.weapon_damage + ctx.attacker_str * 2 - ctx.victim_protection
  if dmg < 5 then dmg = 5 end
  return { damage = dmg, critical = (ctx.attacker_str >= 40) }
end)

hooks.register("level.up", function(ctx)
  return { lp_gained = 15, hp_gained = 25 }
end)
)");
  }

void testV2SchemasAndValidation(const std::filesystem::path& tmpRoot) {
  const auto validDir = tmpRoot / "schema_valid";
  std::filesystem::remove_all(validDir);
  createV2ModSkeleton(validDir / "valoria", "content/worlds/VALLEY");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(validDir / "valoria", {}, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadStandaloneGame err: %s\n", err.c_str());

  CHECK(reg.worldCount() == 1);
  CHECK(reg.npcCount() == 1);
  CHECK(reg.mobCount() == 1);
  CHECK(reg.spellCount() == 1);
  const auto* valley = reg.findWorldByFile("VALLEY.ZEN");
  CHECK(valley != nullptr);
  // The file name is matched by its stem in any case, with or without a directory and an extension.
  CHECK(reg.findWorldByFile("valley.zen") == valley);
  CHECK(reg.findWorldByFile("Valley") == valley);
  CHECK(reg.findWorldByFile("content/worlds/VALLEY") == valley);
  CHECK(reg.findWorldByFile("_work/data/worlds/Valley.zen") == valley);
  CHECK(reg.findWorldByFile("valoria:valley") == valley);
  CHECK(reg.findWorldByFile("VALLEY2.ZEN") == nullptr);
  CHECK(reg.findWorldByFile("VALLEY.OLD.ZEN") == nullptr);
  CHECK(reg.findWorldByFile("content/worlds/VALLEY/") == nullptr);
  CHECK(reg.findWorldByFile(".zen") == nullptr);
  CHECK(reg.findWorldByFile("") == nullptr);
  CHECK(reg.findNpc("valoria:guard") != nullptr);
  CHECK(reg.npcAiKey(*reg.findNpc("valoria:guard")) == "guard_watch");
  CHECK(reg.findMob("valoria:anvil") != nullptr);
  CHECK(reg.findSpell("valoria:firebolt") != nullptr);
  CHECK(reg.rules().lpPerLevel == 12);
  CHECK(reg.rules().hpPerLevel == 18);
  CHECK(reg.rules().xpRequiredForLevel(1) == 0);
  CHECK(reg.rules().xpRequiredForLevel(2) == 200);
  CHECK(reg.rules().xpRequiredForLevel(3) == 500);
  CHECK(reg.rules().xpRequiredForLevel(4) == 1000);
  CHECK(reg.rules().xpRequiredForLevel(5) > 1000);

  // Negative check: dangling npc_id reference in worlds.json must fail freeze.
  const auto badDir = tmpRoot / "schema_bad_ref";
  std::filesystem::remove_all(badDir);
  createV2ModSkeleton(badDir / "valoria", "content/worlds/VALLEY");
  writeText(badDir / "valoria/data/worlds.json", R"({
  "worlds": [
    {
      "id": "valoria:valley",
      "world_file": "VALLEY.ZEN",
      "spawns": [
        { "npc_id": "valoria:missing_bandit", "pos": [0, 0, 0], "count": 1 }
      ]
    }
  ]
})");
  modkit::ContentRegistry badReg;
  modkit::ModHost badHost;
  std::string badErr;
  CHECK(!badHost.loadStandaloneGame(badDir / "valoria", {}, badReg, warnings, badErr));
  CHECK(badErr.find("missing_bandit") != std::string::npos);

  std::cout << "PASS: SDK v2.0 declarative schemas & freeze validation\n";
  }

void testHeadlessV2VerticalSlice(const std::filesystem::path& tmpRoot) {
  const auto modsDir = tmpRoot / "headless_v2";
  std::filesystem::remove_all(modsDir);
  createV2ModSkeleton(modsDir / "valoria", "content/worlds/VALLEY");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(modsDir / "valoria", {}, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  world.setWorldId("VALLEY.ZEN");
  const auto hero = world.addActor("hero", true);
  world.findActor(hero)->pose = {0.f, 50.f, 0.f, 0.f};

  // 1. world_loaded fires & runs set_time, set_weather, set_camera_mode, play_sound.
  host.dispatchWorldLoaded(world);
  CHECK(world.timeOfDay().hour == 14);
  CHECK(world.timeOfDay().minute == 30);
  CHECK(world.weather() == "rain");
  CHECK(world.cameraMode() == "dialog");
  CHECK(world.soundLog().size() == 1 && world.soundLog().front() == "SFX_CHIME");

  // 2. populateWorldSpawns creates guard from worlds.json + npcs.json.
  CHECK(host.populateWorldSpawns(world) == 1);
  const auto nearbyAll = world.entitiesInRadius({0.f, 0.f, 0.f}, 5000.f);
  CHECK(nearbyAll.size() == 2); // hero + spawned guard

  // 3. tick fires modkit:tick and populates query.* values.
  host.tick(world, 16);
  const auto lpVal = host.stateStore().get("valoria", "rules_lp");
  CHECK(lpVal.has_value() && std::get<int64_t>(*lpVal) == 12);
  const auto fbVal = host.stateStore().get("valoria", "firebolt_dmg");
  CHECK(fbVal.has_value() && std::get<int64_t>(*fbVal) == 48);
  const auto glVal = host.stateStore().get("valoria", "guard_level");
  CHECK(glVal.has_value() && std::get<int64_t>(*glVal) == 4);
  const auto nearVal = host.stateStore().get("valoria", "nearby_count");
  CHECK(nearVal.has_value() && std::get<int64_t>(*nearVal) == 2);

  // 4. Zone enter (box "village") + spawn_item inside zone_enter + zone exit + sphere "shrine".
  CHECK(world.teleportEntity(hero, modkit::Vec3f{0.f, 100.f, 1000.f}, {}, std::nullopt));
  host.tick(world, 16);
  const auto zEnter = host.stateStore().get("valoria", "last_zone_enter");
  CHECK(zEnter.has_value() && std::get<std::string>(*zEnter) == "village");
  CHECK(world.groundItems().size() == 1);
  if(!world.groundItems().empty())
    CHECK(world.groundItems().front().canonicalId == "valoria:healing_herb");

  CHECK(world.teleportEntity(hero, modkit::Vec3f{800.f, 0.f, 800.f}, {}, std::nullopt));
  host.tick(world, 16);
  const auto zExit = host.stateStore().get("valoria", "last_zone_exit");
  CHECK(zExit.has_value() && std::get<std::string>(*zExit) == "village");
  const auto zShrine = host.stateStore().get("valoria", "last_zone_enter");
  CHECK(zShrine.has_value() && std::get<std::string>(*zShrine) == "shrine");

  // 5. interact event -> tx:spawn_npc + despawn_npc check.
  host.dispatchInteract(world, hero, "valoria:anvil", "BSANVIL", false);
  CHECK(world.entitiesInRadius({0.f, 0.f, 0.f}, 5000.f).size() == 3);
  modkit::EntityId extraGuard{};
  for(const auto eid : world.entitiesInRadius({100.f, 0.f, 100.f}, 50.f))
    extraGuard = eid;
  CHECK(extraGuard.valid());
  CHECK(world.despawnNpc(extraGuard));
  CHECK(world.entitiesInRadius({0.f, 0.f, 0.f}, 5000.f).size() == 2);

  // 6. npc_death grants 250 XP -> triggers level.up hook (lp=15, hp=25) & modkit:level_up!
  modkit::EntityId guardEnt{};
  for(const auto eid : world.entitiesInRadius({0.f, 0.f, 0.f}, 5000.f)) {
    if(eid != hero)
      guardEnt = eid;
    }
  CHECK(guardEnt.valid());
  host.dispatchNpcDeath(world, guardEnt, "valoria:guard", hero, "hero");
  CHECK(world.levelOf(hero) == 2);
  const auto lvlNew = host.stateStore().get("valoria", "level_up_new_level");
  const auto lvlLp  = host.stateStore().get("valoria", "level_up_lp");
  const auto lvlHp  = host.stateStore().get("valoria", "level_up_hp");
  CHECK(lvlNew.has_value() && std::get<int64_t>(*lvlNew) == 2);
  CHECK(lvlLp.has_value()  && std::get<int64_t>(*lvlLp)  == 15);
  CHECK(lvlHp.has_value()  && std::get<int64_t>(*lvlHp)  == 25);

  // 7. combat.formula hook evaluation.
  modkit::CombatFormulaInput cIn;
  cIn.attacker          = hero;
  cIn.victim            = guardEnt;
  cIn.kind              = "melee";
  cIn.weaponDamage      = 30;
  cIn.attackerStrength  = 45;
  cIn.victimProtection  = 10;
  cIn.defaultDamage     = 30;
  const auto cOut = host.evaluateCombatFormula(world, cIn);
  CHECK(cOut.handled);
  CHECK(cOut.damage == 110); // 30 + 2*45 - 10
  CHECK(cOut.critical);

  std::cout << "PASS: Headless SDK v2.0 vertical slice (queries, tx, zones, death, level_up, combat.formula)\n";
  }

// A frame in which nothing happens must not touch the heap, whatever the world is called.
void testIdleTickDoesNotAllocate(const std::filesystem::path& tmpRoot) {
  const auto modRoot = tmpRoot / "idle_tick" / "valoria";
  std::filesystem::remove_all(modRoot);
  createV2ModSkeleton(modRoot, "content/worlds/VALLEY");
  // Names longer than any small-string buffer.
  writeText(modRoot / "data/worlds.json", R"({
  "worlds": [
    { "id": "valoria:a_mountain_pass_with_a_long_name", "world_file": "A_MOUNTAIN_PASS_WITH_A_LONG_NAME.ZEN" },
    {
      "id": "valoria:valley",
      "world_file": "THE_VALLEY_WITH_A_VERY_LONG_FILE_NAME.ZEN",
      "content_dir": "content/worlds/VALLEY",
      "zones": [
        { "id": "a_shrine_with_a_very_long_identifier", "shape": "sphere", "center": [800, 0, 800], "radius": 250 }
      ]
    }
  ]
})");
  writeText(modRoot / "scripts/main.luau", R"(
events.on("modkit:zone_enter", function(ev)
  state.set("entered", ev.world_id)
end)
)");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(modRoot, {}, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadStandaloneGame err: %s\n", err.c_str());
  CHECK(!host.hasEventListener("modkit:tick"));

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero = world.addActor("hero", true);
  world.findActor(hero)->pose = {0.f, 50.f, 0.f, 0.f};

  auto idleTicks = [&](const char* worldFile) {
    world.setWorldId(worldFile);
    host.tick(world, 16);
    uint64_t count = 0, bytes = 0;
    {
      ScopedAllocCounter allocs(count, bytes);
      for(int i = 0; i < 100; ++i)
        host.tick(world, 16);
    }
    if(count != 0)
      std::fprintf(stderr, "%s: %llu allocations, %llu bytes in 100 idle ticks\n", worldFile,
                   static_cast<unsigned long long>(count), static_cast<unsigned long long>(bytes));
    return count;
    };

  if(kCanCountAllocs) {
    // The counter itself works.
    uint64_t count = 0, bytes = 0;
    {
      ScopedAllocCounter allocs(count, bytes);
      const auto probe = std::make_unique<int>(1);
      CHECK(*probe == 1);
    }
    CHECK(count == 1);
    }
  CHECK(idleTicks("THE_VALLEY_WITH_A_VERY_LONG_FILE_NAME.ZEN") == 0);  // a world with zones, hero outside
  CHECK(idleTicks("A_MOUNTAIN_PASS_WITH_A_LONG_NAME.ZEN") == 0);       // a world without zones
  CHECK(idleTicks("A_WORLD_NO_PACKAGE_KNOWS_ANYTHING_ABOUT.ZEN") == 0);

  // The zone still works and reports the world by its file name.
  world.setWorldId("THE_VALLEY_WITH_A_VERY_LONG_FILE_NAME.ZEN");
  CHECK(world.teleportEntity(hero, modkit::Vec3f{800.f, 0.f, 800.f}, {}, std::nullopt));
  host.tick(world, 16);
  const auto entered = host.stateStore().get("valoria", "entered");
  CHECK(entered.has_value() && std::get<std::string>(*entered) == "THE_VALLEY_WITH_A_VERY_LONG_FILE_NAME.ZEN");

  // Staying inside an active zone must also remain allocation-free (cached WorldDef* + flat flags).
  {
    uint64_t count = 0, bytes = 0;
    {
      ScopedAllocCounter allocs(count, bytes);
      for(int i = 0; i < 100; ++i)
        host.tick(world, 16);
    }
    if(count != 0)
      std::fprintf(stderr, "inside-zone: %llu allocations, %llu bytes in 100 idle ticks\n",
                   static_cast<unsigned long long>(count), static_cast<unsigned long long>(bytes));
    CHECK(count == 0);
  }

  std::cout << "PASS: Idle mod tick does not allocate\n";
  }

// The tick event follows the listener: a disabled mod gets none and gets it back when enabled.
void testTickListenerFollowsMod(const std::filesystem::path& tmpRoot) {
  const auto modRoot = tmpRoot / "tick_listener" / "valoria";
  std::filesystem::remove_all(modRoot);
  createV2ModSkeleton(modRoot, "content/worlds/VALLEY");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(modRoot, {}, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  world.setWorldId("VALLEY.ZEN");
  world.addActor("hero", true);

  auto ticks = [&]() -> int64_t {
    const auto v = host.stateStore().get("valoria", "tick_count");
    return v.has_value() ? std::get<int64_t>(*v) : 0;
    };
  host.tick(world, 16);
  CHECK(ticks() == 1);
  CHECK(host.setModEnabled("valoria", false));
  host.tick(world, 16);
  CHECK(ticks() == 1);
  CHECK(host.setModEnabled("valoria", true));
  host.tick(world, 16);
  CHECK(ticks() == 2);

  std::cout << "PASS: Tick event follows the enabled state of its listener\n";
  }

void testBuildWorldAndLiveStandaloneSession(const std::filesystem::path& tmpRoot) {
  const auto repoRoot   = std::filesystem::path(MODKIT_REPO_ROOT);
  const auto engineCore = repoRoot / "assets" / "engine-core";
  CHECK(std::filesystem::is_directory(engineCore));

  const auto gameRoot   = tmpRoot / "live_valoria";
  const auto sceneGlb   = tmpRoot / "valley.glb";
  const auto worldOut   = gameRoot / "content" / "worlds" / "VALLEY";
  const auto autoWorlds = tmpRoot / "auto_worlds.json";
  std::filesystem::remove_all(gameRoot);
  std::filesystem::remove(sceneGlb);
  std::filesystem::remove(autoWorlds);

  writeSyntheticSceneGlb(sceneGlb);

  modkit::WorldBuildOptions opts;
  opts.glbPath         = sceneGlb;
  opts.outDir          = worldOut;
  opts.worldName       = "VALLEY.ZEN";
  opts.verifyCollision = true;
  opts.bakeNavmesh     = true;
  opts.worldsJsonPath  = autoWorlds;
  opts.modId           = "valoria";
  const auto report = modkit::buildWorldFromGlb(opts);
  if(!report.ok)
    std::fprintf(stderr, "buildWorldFromGlb error: %s\n", report.error.c_str());
  CHECK(report.ok);
  CHECK(report.triangles == 128);
  CHECK(report.chunks >= 1);
  CHECK(report.collisionVerified);
  CHECK(report.collisionTriangles >= 128);
  CHECK(report.navmeshBaked);
  CHECK(report.navmeshTiles >= 1);
  CHECK(report.navmeshPolygons >= 1);
  CHECK(report.startWaypoint == "WP_START");
  CHECK(report.waypoints.size() == 3); // WP_START, WP_FORGE, FP_GUARD
  CHECK(report.zones.size() == 1 && report.zones.front().id == "village");
  CHECK(report.spawns.size() == 1 && report.spawns.front().archetype == "guard");
  CHECK(report.mobs.size() == 1 && report.mobs.front().mob == "anvil");
  CHECK(report.lights.size() == 1);
  CHECK(std::filesystem::is_regular_file(worldOut / "world.json"));
  CHECK(std::filesystem::is_regular_file(worldOut / "navmesh.bin"));
  CHECK(std::filesystem::is_regular_file(autoWorlds));

  // Verify baked navmesh.bin loads cleanly with NavMesh::loadCache and finds a path.
  {
    NavMesh loadedNav;
    NavMesh::Params navParams;
    loadedNav.loadCache(worldOut / "navmesh.bin", navParams);
    const auto path = loadedNav.findPath({0.f, 0.f, 0.f}, {5.f, 0.f, 4.f}, false);
    CHECK(path.complete);
    CHECK(path.corners.size() >= 2);
  }

  // Create full standalone game mod around the built world and boot GameSession with ZERO Gothic II files!
  createV2ModSkeleton(gameRoot, "content/worlds/VALLEY");

  const std::string gameArg = gameRoot.string();
  const std::string coreArg = engineCore.string();
  const char* argv[] = {
      "gothic-modkit-v2-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty());

  Resources resources;
  Gothic gothic;
  gothic.setupGlobalScripts();

  auto session = std::make_unique<GameSession>("VALLEY.ZEN", gothic.createStandaloneRules());
  auto* world = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  // Verify waypoints extracted from .glb are present in live WayMatrix!
  CHECK(world->findPoint("WP_FORGE") != nullptr);
  CHECK(world->findPoint("FP_GUARD") != nullptr);

  // Verify world_loaded fired on boot and mutated real world time!
  CHECK(world->time().hour() == 14);
  CHECK(world->time().minute() == 30);

  // Verify worlds.json auto-spawned the guard NPC with npcs.json attributes & level.
  Npc* hero  = session->player();
  Npc* guard = nullptr;
  CHECK(hero != nullptr);
  world->detectNpc({0.f, 0.f, 0.f}, 5000.f, [&](Npc& n) {
    if(&n != hero)
      guard = &n;
    });
  CHECK(guard != nullptr);
  if(guard != nullptr) {
    CHECK(guard->attribute(ATR_HITPOINTSMAX) == 220);
    CHECK(guard->attribute(ATR_STRENGTH) == 45);
    CHECK(guard->level() == 4);
    }

  // Verify ModGameRules::damageValue routes through Luau combat.formula hook!
  if(hero != nullptr && guard != nullptr && session->rules() != nullptr) {
    const auto dv = session->rules()->damageValue(*guard, *hero, nullptr, false, {}, COLL_APPLYDAMAGE);
    // guard has STR=45, iron_sword damage=35 (or 0 if unequipped), hero armor=0 -> weapon + 2*45 >= 90
    CHECK(dv.hasHit);
    CHECK(dv.value >= 90);
    }

  // Verify ModGameRules::spellDesc resolves spells.json!
  const auto* spellDef = session->contentRegistry().findSpell("valoria:firebolt");
  CHECK(spellDef != nullptr);
  if(spellDef != nullptr && session->rules() != nullptr) {
    const auto& srec = session->rules()->spellDesc(spellDef->runtimeId);
    CHECK(srec.damage_per_level == 48);
    CHECK(srec.target_collect_range == 1800);
    CHECK(session->rules()->directRuneManaCost(spellDef->runtimeId) == 12);
    }

  // Teleport hero into ZONE_VILLAGE and tick: modkit:zone_enter fires!
  if(hero != nullptr) {
    hero->setPosition(0.f, 100.f, 1000.f);
    session->tick(16);
    const auto zEnter = session->modHost().stateStore().get("valoria", "last_zone_enter");
    CHECK(zEnter.has_value() && std::get<std::string>(*zEnter) == "village");
    }

  session.reset();
  std::cout << "PASS: buildWorldFromGlb (Jolt + Recast navmesh.bin) + live standalone GameSession\n";
  }

void testV2ProtectedHooksAndMetamethods(const std::filesystem::path& tmpRoot) {
  const auto modsDir = tmpRoot / "v2_protected_mods";
  std::error_code ec;
  std::filesystem::remove_all(modsDir, ec);
  writeText(modsDir / "guard_mod" / "mod.json",
            R"({"id":"guard_mod","version":"1.0.0","sdk_api":"^4.0","state_schema":1})");
  writeText(modsDir / "guard_mod" / "scripts" / "main.luau", R"(
hooks.register("combat.formula", function(ctx)
  if ctx.kind == "hang_mt" then
    return setmetatable({}, { __index = function() while true do end end })
  elseif ctx.kind == "err_mt" then
    return setmetatable({ damage = 77, critical = true }, { __index = function() error("escaped_combat") end })
  end
  return { damage = ctx.damage + 10 }
end)

hooks.register("level.up", function(ctx)
  if ctx.new_level == 2 then
    return setmetatable({}, { __index = function() while true do end end })
  elseif ctx.new_level == 3 then
    return setmetatable({ lp_gained = 15, hp_gained = 25 }, { __index = function() error("escaped_lvl") end })
  end
  return { lp_gained = 20 }
end)
)");

  modkit::ContentRegistry reg;
  modkit::ModHostConfig cfg;
  cfg.memoryLimitBytes     = 1024u * 1024u;
  cfg.syncHookBudgetUs     = 2000u;
  cfg.quarantineFaultLimit = 10;
  modkit::ModHost host(cfg);
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadFromDirectory(modsDir, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("PC_HERO", true);
  const auto target = world.addActor("BDT_1", false);

  modkit::CombatFormulaInput cf;
  cf.attacker      = hero;
  cf.victim        = target;
  cf.defaultDamage = 30;

  cf.kind = "hang_mt";
  const auto cfHang = host.evaluateCombatFormula(world, cf);
  CHECK(!cfHang.handled && cfHang.damage == 30 && !cfHang.critical);

  cf.kind = "err_mt";
  const auto cfErr = host.evaluateCombatFormula(world, cf);
  CHECK(cfErr.handled && cfErr.damage == 77 && cfErr.critical);

  cf.kind           = "normal";
  cf.attackerSymbol = std::string(1536u * 1024u, 'A');
  const auto cfOom = host.evaluateCombatFormula(world, cf);
  CHECK(!cfOom.handled && cfOom.damage == 30);
  CHECK(host.statuses().size() == 1 && host.statuses()[0].faultCount == 1);

  cf.attackerSymbol = "PC_HERO";
  const auto cfOk = host.evaluateCombatFormula(world, cf);
  CHECK(cfOk.handled && cfOk.damage == 40);

  modkit::LevelUpHookInput lu;
  lu.entity   = hero;
  lu.oldLevel = 1;
  lu.newLevel = 2;
  lu.lpGained = 10;
  lu.hpGained = 12;
  const auto luHang = host.evaluateLevelUp(world, lu);
  CHECK(!luHang.modified && luHang.lpGained == 10 && luHang.hpGained == 12);

  lu.newLevel = 3;
  const auto luErr = host.evaluateLevelUp(world, lu);
  CHECK(luErr.modified && luErr.lpGained == 15 && luErr.hpGained == 25);
  CHECK(host.statuses().size() == 1 && host.statuses()[0].faultCount == 1);

  std::cout << "PASS: V2 protected hooks (combat.formula & level.up OOM + malicious __index)\n";
  }

void testModHostDispatchIndexesAndReloadSafety(const std::filesystem::path& tmpRoot) {
  const char* stage = "setup";
  try {
  const auto modsDir = tmpRoot / "dispatch_indexes_reload";
  std::error_code ec;
  std::filesystem::remove_all(modsDir, ec);

  // 1. Scriptless data-only mod (`L == nullptr`) defining a world with a zone.
  writeText(modsDir / "a_dataonly" / "mod.json", R"({
  "id": "a_dataonly",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "state_schema": 1,
  "data": ["data/worlds.json"]
})");
  writeText(modsDir / "a_dataonly" / "data" / "worlds.json", R"({
  "worlds": [
    {
      "id": "a_dataonly:arena",
      "world_file": "ARENA_DISPATCH_TEST.ZEN",
      "zones": [
        { "id": "zone_alpha", "name": "Alpha", "shape": "sphere", "center": [500, 0, 500], "radius": 200 }
      ]
    }
  ]
})");

  // 2. First scripted mod: 5 fanout listeners, re-entrant events.on, zone counters, and routine.enter hook.
  writeText(modsDir / "b_alpha" / "mod.json",
            R"({"id":"b_alpha","version":"1.0.0","sdk_api":"^4.0","state_schema":1})");
  writeText(modsDir / "b_alpha" / "scripts" / "main.luau", R"(
for i = 1, 5 do
  local tag = "a" .. tostring(i)
  events.on("test:fanout", function()
    log.info(tag)
  end)
end

local addedDynamic = false
events.on("test:reentrant", function(ev)
  if ev.nested then
    log.info("r_first_nested")
    return
  end
  log.info("r_first")
  if not addedDynamic then
    addedDynamic = true
    events.on("test:reentrant", function(ev2)
      if ev2.nested then
        log.info("r_dynamic_nested")
      else
        log.info("r_dynamic")
      end
    end)
    assert(world.transaction(function(tx)
      tx:emit_event("test:reentrant", { nested = true })
    end))
  end
end)

events.on("test:enable_sibling", function()
  log.info("b_enable")
  assert(world.transaction(function(tx)
    tx:apply_status(query.hero_id(), "b_alpha:enable_c")
  end))
end)

events.on("test:reentrant_reload", function()
  log.info("b_try_reload")
  assert(world.transaction(function(tx)
    tx:apply_status(query.hero_id(), "b_alpha:try_reload")
  end))
end)

events.on("test:after_fault", function()
  log.info("b_alive")
end)

events.on("modkit:zone_enter", function(ev)
  local k = "enter_" .. ev.zone_id
  state.set(k, (state.get(k) or 0) + 1)
end)

events.on("modkit:zone_exit", function(ev)
  local k = "exit_" .. ev.zone_id
  state.set(k, (state.get(k) or 0) + 1)
end)

hooks.register("routine.enter", "ZS_TEST_STATE", function()
  return { handled = true }
end)
)");

  // 3. Second scripted mod: 5 more fanout listeners (total 10 > SmallHookList::InlineCap=8) + faulting listener.
  writeText(modsDir / "c_beta" / "mod.json",
            R"({"id":"c_beta","version":"1.0.0","sdk_api":"^4.0","state_schema":1})");
  writeText(modsDir / "c_beta" / "scripts" / "main.luau", R"(
for i = 1, 5 do
  local tag = "b" .. tostring(i)
  events.on("test:fanout", function()
    log.info(tag)
  end)
end

events.on("test:enable_sibling", function()
  log.info("c_enabled_in_flight")
end)

events.on("test:reentrant_reload", function()
  log.info("c_still_runs")
end)

events.on("test:fault", function()
  error("boom")
end)

events.on("test:after_fault", function()
  log.info("c_alive")
end)
)");

  stage = "commandline_exception_safety";
  CHECK(!CommandLine::hasInstance());
  {
    const char* baseArgv[] = {"gothic-modkit-v2-contract", "--game", "test_game", "--engine-core", "base_core_dir"};
    CommandLine baseCmd(int(sizeof(baseArgv) / sizeof(baseArgv[0])), baseArgv);
    CHECK(CommandLine::hasInstance() && CommandLine::inst().engineCoreDir() == "base_core_dir");
    bool threwMissingSave = false;
    try {
      const char* badArgv[] = {"gothic-modkit-v2-contract", "--game", "test_game", "-save"};
      CommandLine badCmd(int(sizeof(badArgv) / sizeof(badArgv[0])), badArgv);
      (void)badCmd;
      }
    catch(const std::invalid_argument&) {
      threwMissingSave = true;
      }
    CHECK(threwMissingSave);
    CHECK(CommandLine::hasInstance() && CommandLine::inst().engineCoreDir() == "base_core_dir");
  }
  CHECK(!CommandLine::hasInstance());

  stage = "loadFromDirectory";
  modkit::ContentRegistry reg;
  modkit::ModHostConfig cfg;
  cfg.quarantineFaultLimit = 2;
  modkit::ModHost host(cfg);
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadFromDirectory(modsDir, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "dispatch test loadFromDirectory err: %s\n", err.c_str());

  CHECK(host.hasEventListener("test:fanout"));
  CHECK(host.hasEventListener("test:fault"));
  CHECK(!host.hasEventListener("test:no_such_event"));
  CHECK(host.hasRoutineEnterHookFor("ZS_TEST_STATE"));
  CHECK(!host.hasRoutineEnterHookFor("ZS_OTHER_STATE"));
  CHECK(!host.hasRoutineExitHookFor("ZS_TEST_STATE"));

  stage = "world_init";
  modkit::HeadlessWorldAdapter world(reg);
  world.setWorldId("ARENA_DISPATCH_TEST.ZEN");
  const auto hero = world.addActor("PC_HERO", true);
  world.findActor(hero)->pose = {0.f, 0.f, 0.f, 0.f};

  // Register test statuses used by mid-dispatch and applyStatus/removeStatus lifecycle checks.
  for(const char* sid : {"b_alpha:enable_c", "b_alpha:try_reload", "b_alpha:zone_aura"}) {
    modkit::StatusSpec sp{};
    sp.id         = sid;
    sp.durationMs = 60000;
    CHECK(world.registerStatusDef(sp));
    }

  // a) 10-listener SmallHookList spill preserves exact mod load order & registration order.
  stage = "fanout_spill";
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:fanout", {}}, 0);
  const std::vector<std::string> expectedFanout = {
    "[info:b_alpha] a1", "[info:b_alpha] a2", "[info:b_alpha] a3", "[info:b_alpha] a4", "[info:b_alpha] a5",
    "[info:c_beta] b1",  "[info:c_beta] b2",  "[info:c_beta] b3",  "[info:c_beta] b4",  "[info:c_beta] b5",
    };
  CHECK(host.logs() == expectedFanout);

  // b) Disabling & re-enabling preserves exact order in eventIndex.
  stage = "toggle_mod_enabled";
  CHECK(host.setModEnabled("b_alpha", false));
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:fanout", {}}, 0);
  CHECK(host.logs().size() == 5 && host.logs().front() == "[info:c_beta] b1");
  CHECK(host.setModEnabled("b_alpha", true));
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:fanout", {}}, 0);
  CHECK(host.logs() == expectedFanout);

  // c) Re-entrant events.on() during emitEvent: outer snapshot skips new listener, nested & next calls see it.
  stage = "reentrant_events_on";
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:reentrant", {}}, 0);
  const std::vector<std::string> expectedReentrant1 = {
    "[info:b_alpha] r_first",
    "[info:b_alpha] r_first_nested",
    "[info:b_alpha] r_dynamic_nested",
    };
  CHECK(host.logs() == expectedReentrant1);
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:reentrant", {}}, 0);
  const std::vector<std::string> expectedReentrant2 = {
    "[info:b_alpha] r_first",
    "[info:b_alpha] r_dynamic",
    };
  CHECK(host.logs() == expectedReentrant2);

  // c2) Enabling a disabled sibling mod mid-dispatch preserves legacy order; re-entrant reload is rejected cleanly.
  stage = "nested_enable_sibling";
  bool        reentrantScriptsOk = true;
  bool        reentrantDataOk    = true;
  std::string reentrantScriptsRep;
  std::string reentrantDataRep;
  bool statusCbInvalidateOnEnter = false;
  bool statusCbReplaceOnExit     = false;
  int  statusCbHits              = 0;
  auto makeReplacementWorld = [](std::string zoneId, float cx, std::string applyStatus = {}) {
    modkit::WorldDef w{};
    w.id        = "a_dataonly:arena";
    w.ownerMod  = "a_dataonly";
    w.worldFile = "ARENA_DISPATCH_TEST.ZEN";
    modkit::WorldZoneDef z{};
    z.id                 = std::move(zoneId);
    z.name               = "Replaced";
    z.shape              = "sphere";
    z.center             = {cx, 0.f, 500.f};
    z.radius             = 200.f;
    z.applyStatus        = std::move(applyStatus);
    z.removeStatusOnExit = true;
    w.zones.push_back(std::move(z));
    return w;
    };
  const auto statusSub = world.simEventBus().subscribeStatus([&](const SimEventBus::StatusChangedEvent& ev) {
    if(ev.statusId == "b_alpha:enable_c" && ev.kind == SimEventBus::StatusChangeKind::Applied) {
      host.setModEnabled("c_beta", true);
      }
    else if(ev.statusId == "b_alpha:try_reload" && ev.kind == SimEventBus::StatusChangeKind::Applied) {
      std::vector<std::string> rw;
      bool reqFull = true;
      reentrantScriptsOk = host.reloadScripts(reentrantScriptsRep);
      reentrantDataOk    = host.reloadData(reg, modsDir, rw, reentrantDataRep, &reqFull);
      CHECK(!reqFull);
      }
    else if(ev.statusId == "b_alpha:zone_aura") {
      if(statusCbInvalidateOnEnter && ev.kind == SimEventBus::StatusChangeKind::Applied) {
        statusCbInvalidateOnEnter = false;
        ++statusCbHits;
        host.dispatchWorldLoaded(world);
        }
      else if(statusCbReplaceOnExit && ev.kind == SimEventBus::StatusChangeKind::Dispelled) {
        statusCbReplaceOnExit = false;
        ++statusCbHits;
        std::string rErr;
        reg.clear();
        CHECK(reg.registerWorld(makeReplacementWorld("zone_after_exit", 3000.f), rErr));
        CHECK(reg.freeze(rErr));
        }
      }
    });

  CHECK(host.setModEnabled("c_beta", false));
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:enable_sibling", {}}, 0);
  const std::vector<std::string> expectedEnableSibling = {
    "[info:b_alpha] b_enable",
    "[info:c_beta] c_enabled_in_flight",
    };
  CHECK(host.logs() == expectedEnableSibling);

  stage = "reentrant_reload_rejected";
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:reentrant_reload", {}}, 0);
  CHECK(!reentrantScriptsOk && reentrantScriptsRep.find("active") != std::string::npos);
  CHECK(!reentrantDataOk    && reentrantDataRep.find("active")    != std::string::npos);
  const std::vector<std::string> expectedReentrantReload = {
    "[info:b_alpha] b_try_reload",
    "[info:c_beta] c_still_runs",
    };
  CHECK(host.logs() == expectedReentrantReload);

  // d) Quarantine auto-disables faulting mod without disrupting sibling listeners.
  stage = "quarantine";
  host.emitEvent(world, modkit::ModEvent{"test:fault", {}}, 0);
  CHECK(host.hasEventListener("test:fault"));
  host.emitEvent(world, modkit::ModEvent{"test:fault", {}}, 0);
  CHECK(!host.hasEventListener("test:fault"));
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:after_fault", {}}, 0);
  CHECK(host.logs().size() == 1 && host.logs()[0] == "[info:b_alpha] b_alive");
  CHECK(host.setModEnabled("c_beta", true));
  CHECK(host.hasEventListener("test:fault"));

  // e) Zone enter -> previewReload -> failed reloadScripts -> successful reloadScripts -> reloadData inside zone.
  stage = "zone_enter";
  CHECK(world.teleportEntity(hero, modkit::Vec3f{500.f, 0.f, 500.f}, {}, std::nullopt));
  host.tick(world, 16);
  auto stateInt = [&](std::string_view key) -> int64_t {
    const auto v = host.stateStore().get("b_alpha", key);
    return v.has_value() ? std::get<int64_t>(*v) : 0;
    };
  CHECK(stateInt("enter_zone_alpha") == 1);

  stage = "previewReload";
  const uint64_t revBeforePreview = host.bindingsRevision();
  (void)host.previewReload(reg, modsDir);
  CHECK(host.bindingsRevision() == revBeforePreview);
  host.tick(world, 16);
  CHECK(stateInt("enter_zone_alpha") == 1);

  // Failed reloadScripts keeps live eventIndex & scripts intact.
  stage = "failed_reloadScripts";
  writeText(modsDir / "c_beta" / "scripts" / "main.luau", "this is invalid luau !!!");
  std::string reloadReport;
  CHECK(!host.reloadScripts(reloadReport));
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:fanout", {}}, 0);
  CHECK(host.logs() == expectedFanout);

  // Successful reloadScripts updates c_beta in place while preserving mod load order & scriptless a_dataonly.
  stage = "ok_reloadScripts";
  writeText(modsDir / "c_beta" / "scripts" / "main.luau", R"(
events.on("test:fanout", function()
  log.info("b_reloaded")
end)
)");
  CHECK(host.reloadScripts(reloadReport));
  host.clearLogs();
  host.emitEvent(world, modkit::ModEvent{"test:fanout", {}}, 0);
  CHECK(host.logs().size() == 6);
  CHECK(host.logs().front() == "[info:b_alpha] a1");
  CHECK(host.logs().back() == "[info:c_beta] b_reloaded");

  // reloadData replaces ContentRegistry while hero is INSIDE zone_alpha: no dangling WorldDef*, no spurious re-enter.
  stage = "reloadData_inside_zone";
  writeText(modsDir / "a_dataonly" / "data" / "worlds.json", R"({
  "worlds": [
    {
      "id": "a_dataonly:arena",
      "world_file": "ARENA_DISPATCH_TEST.ZEN",
      "zones": [
        { "id": "zone_alpha", "name": "Alpha", "shape": "sphere", "center": [500, 0, 500], "radius": 200 },
        { "id": "zone_beta",  "name": "Beta",  "shape": "sphere", "center": [1200, 0, 500], "radius": 200 }
      ]
    }
  ]
})");
  bool requiresFull = false;
  warnings.clear();
  CHECK(host.reloadData(reg, modsDir, warnings, reloadReport, &requiresFull));
  CHECK(!requiresFull);
  host.tick(world, 16);
  CHECK(stateInt("enter_zone_alpha") == 1);
  CHECK(stateInt("exit_zone_alpha") == 0);
  CHECK(stateInt("enter_zone_beta") == 0);

  // Stepping from zone_alpha into newly added zone_beta triggers exit_zone_alpha & enter_zone_beta.
  stage = "zone_beta_transition";
  CHECK(world.teleportEntity(hero, modkit::Vec3f{1200.f, 0.f, 500.f}, {}, std::nullopt));
  host.tick(world, 16);
  CHECK(stateInt("exit_zone_alpha") == 1);
  CHECK(stateInt("enter_zone_beta") == 1);

  // e2) External reg.clear() + reg.registerWorld() with the SAME worldCount()==1 must invalidate cached WorldDef*.
  stage = "external_clear_same_count";
  CHECK(reg.worldCount() == 1);
  reg.clear();
  {
    modkit::StatusEffectDef auraDef{};
    auraDef.spec.id         = "b_alpha:zone_aura";
    auraDef.spec.durationMs = 60000;
    auraDef.ownerMod        = "b_alpha";
    CHECK(reg.registerStatusEffect(auraDef, err));
  }
  CHECK(reg.registerWorld(makeReplacementWorld("zone_replaced", 2000.f, "b_alpha:zone_aura"), err));
  CHECK(reg.freeze(err));
  CHECK(reg.worldCount() == 1);

  // First entry triggers applyStatus callback BEFORE emitEvent -> dispatchWorldLoaded invalidates cache safely.
  stage = "applyStatus_cb_before_emit";
  statusCbInvalidateOnEnter = true;
  CHECK(world.teleportEntity(hero, modkit::Vec3f{2000.f, 0.f, 500.f}, {}, std::nullopt));
  host.tick(world, 16);
  CHECK(statusCbHits == 1);
  CHECK(stateInt("enter_zone_replaced") == 0);

  // Second entry (without callback invalidation) fires zone_enter normally.
  host.tick(world, 16);
  CHECK(stateInt("enter_zone_replaced") == 1);

  // Exit triggers removeStatus callback BEFORE emitEvent -> external reg.clear()+registerWorld invalidates cache safely.
  stage = "removeStatus_cb_before_emit";
  statusCbReplaceOnExit = true;
  CHECK(world.teleportEntity(hero, modkit::Vec3f{0.f, 0.f, 0.f}, {}, std::nullopt));
  host.tick(world, 16);
  CHECK(statusCbHits == 2);
  CHECK(stateInt("exit_zone_replaced") == 0);

  // Newly registered replacement world from removeStatus callback is immediately active on next tick.
  CHECK(world.teleportEntity(hero, modkit::Vec3f{3000.f, 0.f, 500.f}, {}, std::nullopt));
  host.tick(world, 16);
  CHECK(stateInt("enter_zone_after_exit") == 1);

  world.simEventBus().unsubscribe(statusSub);

  // f) Zero-alloc steady-state checks for unsubscribed emitEvent, hasEventListener, and routine hook queries.
  stage = "zero_alloc_queries";
  const modkit::ModEvent missEv{"test:unsubscribed_long_event_name_past_sso", {}};
  int hitCount = 0;
  uint64_t allocCount = 0, allocBytes = 0;
  {
    ScopedAllocCounter allocs(allocCount, allocBytes);
    for(int i = 0; i < 100; ++i) {
      host.emitEvent(world, missEv, 0);
      if(host.hasEventListener("test:unsubscribed_long_event_name_past_sso"))
        ++hitCount;
      if(host.hasRoutineEnterHookFor("ZS_TEST_STATE"))
        ++hitCount;
      if(host.hasRoutineEnterHookFor("ZS_UNREGISTERED_ROUTINE_STATE_LONG"))
        ++hitCount;
      if(host.hasRoutineExitHookFor("ZS_UNREGISTERED_ROUTINE_STATE_LONG"))
        ++hitCount;
      }
  }
  CHECK(hitCount == 100);
  if(allocCount != 0)
    std::fprintf(stderr, "dispatch queries allocated %llu times (%llu bytes)\n",
                 static_cast<unsigned long long>(allocCount), static_cast<unsigned long long>(allocBytes));
  CHECK(allocCount == 0);

  std::cout << "PASS: ModHost flat indexes, SmallHookList spill, re-entrant events.on, scriptless mod & reload safety\n";
  }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "FAIL testModHostDispatchIndexesAndReloadSafety at stage '%s': %s\n", stage, ex.what());
    throw;
    }
  }

} // namespace

int main() {
  try {
    const auto tmpRoot = std::filesystem::temp_directory_path() / "gothic_modkit_v2_contract";
    std::filesystem::remove_all(tmpRoot);
    std::filesystem::create_directories(tmpRoot);

    testV2SchemasAndValidation(tmpRoot);
    testHeadlessV2VerticalSlice(tmpRoot);
    testIdleTickDoesNotAllocate(tmpRoot);
    testTickListenerFollowsMod(tmpRoot);
    testBuildWorldAndLiveStandaloneSession(tmpRoot);
    testV2ProtectedHooksAndMetamethods(tmpRoot);
    testModHostDispatchIndexesAndReloadSafety(tmpRoot);

    std::error_code ec;
    std::filesystem::remove_all(tmpRoot, ec);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    return 1;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-v2-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE R2 MODKIT V2 CONTRACT TESTS PASSED\n";
  return 0;
  }
