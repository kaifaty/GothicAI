// Phase M5c declarative routines, states, activities & lifecycle Luau hooks contract (`gothic-modkit-m5c-contract`):
//   Part A (always runs, 0 Gothic II files):
//     1. Declarative `data/activities.json` (lossless MobActivity, PointActivity, Item, Sleep, Roam,
//        MonsterScheduler, Custom, `scheme_bodystates`, `perception_ranges`) & `data/routines.json`,
//        freeze validation (invalid kind/wake_kind/point_form/time), Pass 2 patching, and
//        `RpgRoutineRuntime` deterministic IDs, `eventActivity`, `routineTimerDue`, `monsterRoutineWindowEnd`,
//        `schemeToBodystate`.
//     2. `ModHost` `routine.enter` & `routine.exit` lifecycle hooks with `FastFlag` zero overhead when unhooked,
//        per-state targeting, `cancel` / `next_state` return handling, `world.transaction` inside lifecycle hooks,
//        and `reloadScripts()` dynamic rewiring.
//     3. Standalone `GameSession` (`meadow.zen`) verifying `ModGameRules` (`aiState`, `findFunction`,
//        `eventActivity`, `schemeToBodystate`, `initializeInstanceNpc` daily routine population,
//        `exchangeNpcRoutine` / `tx:set_routine`, and live `routine.enter`/`routine.exit` firing).
//   Part B (`--g2 <base_dir>` or `--g2-only <base_dir>`):
//     1. `base_gothic/data/{routines,activities}.json` exports lossless MobActivity/PointActivity fields,
//        stock `ZS_*` wake/window catalog, and `scheme_bodystates`.
//     2. Live G2 0-C++-edit mod overlay adding a brand-new declarative point activity (`m5c_mod:zs_custom_watch`),
//        a mod-added routine (`m5c_mod:rtn_custom_watch`), patching stock `base_gothic:zs_smith_anvil` and
//        `base_gothic:zs_guard_passage` (`min_state_time: 15`, `wake_kind: "timer"`), patching a stock NPC
//        routine to invoke the mod-added state, and running `routine.enter`/`routine.exit` hooks.
//     3. `v59` save/load round-trip preserving mod state & `ModState`.

#include "worldchunks.h"
#include "commandline.h"
#include "gamemusic.h"
#include "game/constants.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modgamerules.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/rpg_effects.h"
#include "modkit/rpg_routines.h"
#include "modkit/rpg_story_programs.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void reportFail(const char* expr, const char* file, int line) {
  std::fprintf(stderr, "FAIL [%s:%d]: %s\n", file, line, expr);
  ++failCount;
  }

#define CHECK(expr)                          \
  do {                                       \
    if(!(expr))                              \
      reportFail(#expr, __FILE__, __LINE__); \
    } while(false)

void setEnvVar(const char* name, const char* val) {
#if defined(_WIN32)
  _putenv_s(name, val ? val : "");
#else
  if(val == nullptr)
    unsetenv(name);
  else
    setenv(name, val, 1);
#endif
  }

void writeTextFile(const fs::path& p, std::string_view text) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + p.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material mat{};
  mat.name              = "M5C_MEADOW";
  mat.group             = asset::MaterialGroup::EARTH;
  mat.texture           = "DEFAULT.TGA";
  mat.color             = asset::Color{76, 118, 62, 255};
  mat.disable_collision = false;
  mesh.materials.push_back(mat);

  constexpr int   N    = 4;
  constexpr float HALF = 1600.f;
  constexpr float STEP = (2.f * HALF) / float(N);
  asset::Vec3 bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -HALF + float(ix) * STEP;
      const float z = -HALF + float(iz) * STEP;
      mesh.vertices.push_back(asset::Vec3{x, 0.f, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, 0.f); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, 0.f); bmax.z = std::max(bmax.z, z);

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

// Part A.1: Lossless ActivityDef/RoutineDef schemas, validation, Pass 2 patches, and RpgRoutineRuntime tables
void testPartA1SchemasPatchesAndRuntimeTables() {
  modkit::ContentRegistry reg;
  std::vector<std::string> warns;
  std::string err;

  CHECK(reg.loadDataJson("m5c_pkg", R"JSON({
    "items": [
      { "id": "m5c_pkg:itmi_hammer", "name": "Hammer", "category": "misc", "value": 10 }
    ],
    "activities": [
      {
        "id": "m5c_pkg:zs_forge",
        "kind": "mob",
        "scheme": "BSANVIL",
        "approach": "nearest_waypoint",
        "approach_distance": 500,
        "walk_mode": 1,
        "busy_body_state": 15,
        "use_state": 1,
        "leave_state": -1,
        "loop_result": 0,
        "skip_approach_when_busy": true,
        "required_item": "m5c_pkg:itmi_hammer",
        "equip_item": true,
        "item_end_action": "remove",
        "timer_seconds": 6,
        "roll_range": 4,
        "roll_variable": ".RND",
        "gestures": ["T_HAMMER_1", "T_HAMMER_2"],
        "gesture_thresholds": [1, 3],
        "perceptions_hook": "PERCEPTION_SET_NORMAL"
      },
      {
        "id": "m5c_pkg:zs_watch",
        "kind": "point",
        "point_form": "guard",
        "scheme": "FP_GUARD",
        "approach_distance": 450,
        "walk_mode": 1,
        "enter_animation": "T_STAND_2_LGUARD",
        "leave_animation": "T_LGUARD_2_STAND",
        "leave_body_state": 0,
        "timer_seconds": 5,
        "roll_range": 2,
        "gestures": ["T_LGUARD_SCRATCH", "T_LGUARD_STRETCH"],
        "gesture_reset_timers": [true, false],
        "initial_stage": 1,
        "walking_stage": 2,
        "arrived_stage": 1,
        "pose_stage": 0
      },
      {
        "id": "m5c_pkg:zs_herald",
        "kind": "social",
        "min_state_time": 70,
        "wake_kind": "herald"
      },
      {
        "id": "m5c_pkg:zs_mm_sleep",
        "kind": "sleep",
        "monster_window_start_aivar": 30,
        "monster_window_end_aivar": 31
      }
    ],
    "routines": [
      {
        "id": "m5c_pkg:rtn_smith",
        "npc_id": "m5c_pkg:blacksmith",
        "rows": [
          { "start_hour": 6, "start_minute": 0, "end_hour": 22, "end_minute": 0, "state_id": "m5c_pkg:zs_forge", "waypoint": "WP_ANVIL" },
          { "start_hour": 22, "start_minute": 0, "end_hour": 6, "end_minute": 0, "state_id": "m5c_pkg:zs_watch", "waypoint": "WP_GUARD" }
        ]
      }
    ],
    "scheme_bodystates": {
      "CUSTOM_BENCH": 65547,
      "CUSTOM_BED": 12
    }
  })JSON", err));
  CHECK(err.empty());

  // Patch extended M5c fields in Pass 2
  CHECK(reg.applyPatchesJson("m5c_patch", R"JSON({
    "patches": [
      { "domain": "activities", "target": "m5c_pkg:zs_forge",  "op": "set", "field": "timer_seconds", "value": 9 },
      { "domain": "activities", "target": "m5c_pkg:zs_forge",  "op": "set", "field": "use_state", "value": 2 },
      { "domain": "activities", "target": "m5c_pkg:zs_herald", "op": "set", "field": "min_state_time", "value": 45 },
      { "domain": "activities", "target": "m5c_pkg:zs_watch",  "op": "set", "field": "enter_animation", "value": "T_STAND_2_HGUARD" }
    ]
  })JSON", warns, err));
  CHECK(err.empty());
  CHECK(reg.freeze(err));
  CHECK(err.empty());

  const auto* forgeAct = reg.findActivity("m5c_pkg:zs_forge");
  CHECK(forgeAct != nullptr);
  if(forgeAct != nullptr) {
    CHECK(forgeAct->timerSeconds == 9);
    CHECK(forgeAct->useState == 2);
    CHECK(forgeAct->skipApproachWhenBusy);
    CHECK(forgeAct->gestureThresholds.size() == 2u && forgeAct->gestureThresholds[1] == 3);
    }

  const auto* watchAct = reg.findActivity("m5c_pkg:zs_watch");
  CHECK(watchAct != nullptr && watchAct->enterAnimation == "T_STAND_2_HGUARD");
  CHECK(watchAct != nullptr && watchAct->gestureResetTimers.size() == 2u && !watchAct->gestureResetTimers[1]);

  // Build RpgRoutineRuntime and verify lossless conversion, deterministic IDs, eventActivity & schemeToBodystate
  modkit::RpgRoutineRuntime rt;
  rt.rebuild(&reg, {}, true);

  const ScriptFn forgeInit = rt.findStateInit("m5c_pkg:zs_forge");
  const ScriptFn watchInit = rt.findStateInit("m5c_pkg:zs_watch");
  const ScriptFn heraldLoop = rt.findPhaseFunction("ZS_HERALD_LOOP");
  const ScriptFn rtnSmith  = rt.findRoutineId("m5c_pkg:rtn_smith");
  CHECK(forgeInit.isValid() && forgeInit.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase);
  CHECK(watchInit.isValid() && watchInit.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase);
  CHECK(heraldLoop.isValid());
  CHECK(rtnSmith.isValid() && rtnSmith.ptr >= modkit::RpgRoutineRuntime::ModRoutineIdBase);

  const auto* forgeRec = rt.eventActivity(forgeInit);
  CHECK(forgeRec != nullptr && forgeRec->mob != nullptr && forgeRec->point == nullptr);
  if(forgeRec != nullptr && forgeRec->mob != nullptr) {
    CHECK(forgeRec->mob->scheme == "BSANVIL");
    CHECK(forgeRec->mob->useState == 2);
    CHECK(forgeRec->mob->skipApproachWhenBusy);
    CHECK(forgeRec->mob->item.has_value() && forgeRec->mob->item->equip);
    CHECK(forgeRec->mob->timer.has_value() && forgeRec->mob->timer->timerSeconds == 9);
    CHECK(forgeRec->mob->timer->gestures.size() == 2u && forgeRec->mob->timer->gestures[1].throughRoll == 3);
    }

  const auto* watchRec = rt.eventActivity(watchInit);
  CHECK(watchRec != nullptr && watchRec->point != nullptr && watchRec->mob == nullptr);
  if(watchRec != nullptr && watchRec->point != nullptr) {
    CHECK(watchRec->point->form == ActivityDefinitions::PointActivity::Form::Guard);
    CHECK(watchRec->point->enterAnimation == "T_STAND_2_HGUARD");
    CHECK(watchRec->point->gestures.size() == 2u && watchRec->point->gestures[0].resetTimer && !watchRec->point->gestures[1].resetTimer);
    }

  CHECK(rt.hasWakeOverride(heraldLoop));
  CHECK(rt.hasMonsterWindowOverride(rt.findPhaseFunction("ZS_MM_SLEEP_LOOP")));
  CHECK(rt.schemeToBodystate("CUSTOM_BENCH") == BS_SIT);
  CHECK(rt.schemeToBodystate("CUSTOM_BED") == BS_LIE);
  CHECK(rt.schemeToBodystate("BENCH") == BS_SIT);

  // Verify hash-derived state/routine IDs stay identical when an alphabetically-earlier activity/routine is added
  {
    modkit::ContentRegistry reg2;
    std::string err2;
    CHECK(reg2.loadDataJson("aaa_pkg", R"JSON({
      "activities": [{ "id": "aaa_pkg:zs_alpha", "kind": "custom" }],
      "routines": [{
        "id": "aaa_pkg:rtn_alpha",
        "npc_id": "",
        "rows": [{ "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "aaa_pkg:zs_alpha", "waypoint": "WP_0" }]
      }]
    })JSON", err2));
    CHECK(reg2.loadDataJson("m5c_pkg", R"JSON({
      "activities": [
        { "id": "m5c_pkg:zs_forge", "kind": "mob", "scheme": "BSANVIL" },
        { "id": "m5c_pkg:zs_watch", "kind": "point", "point_form": "guard", "scheme": "FP_GUARD" }
      ],
      "routines": [{
        "id": "m5c_pkg:rtn_smith",
        "npc_id": "m5c_pkg:smith",
        "rows": [{ "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "m5c_pkg:zs_forge", "waypoint": "WP_FORGE" }]
      }]
    })JSON", err2));
    CHECK(reg2.freeze(err2));
    modkit::RpgRoutineRuntime rt2;
    rt2.rebuild(&reg2, {}, true);
    CHECK(rt2.findStateInit("m5c_pkg:zs_forge") == forgeInit);
    CHECK(rt2.findStateInit("m5c_pkg:zs_watch") == watchInit);
    CHECK(rt2.findRoutineId("m5c_pkg:rtn_smith") == rtnSmith);
  }

  // Validation rejects invalid kind, wake_kind, point_form, and routine time ranges
  {
    modkit::ContentRegistry bad;
    std::string berr;
    CHECK(bad.loadDataJson("bad_kind", R"JSON({ "activities": [{ "id": "bad_kind:a", "kind": "spaceship" }] })JSON", berr));
    CHECK(!bad.freeze(berr) && !berr.empty());
  }
  {
    modkit::ContentRegistry bad;
    std::string berr;
    CHECK(bad.loadDataJson("bad_wake", R"JSON({ "activities": [{ "id": "bad_wake:a", "kind": "social", "wake_kind": "magic" }] })JSON", berr));
    CHECK(!bad.freeze(berr) && !berr.empty());
  }
  {
    modkit::ContentRegistry bad;
    std::string berr;
    CHECK(bad.loadDataJson("bad_aivar", R"JSON({ "activities": [{ "id": "bad_aivar:a", "kind": "roam", "monster_window_start_aivar": 100 }] })JSON", berr));
    CHECK(!bad.freeze(berr) && !berr.empty());
  }
  {
    modkit::ContentRegistry bad;
    std::string berr;
    CHECK(bad.loadDataJson("bad_aivar2", R"JSON({ "activities": [{ "id": "bad_aivar2:a", "kind": "roam", "monster_window_end_aivar": 2147483647 }] })JSON", berr));
    CHECK(!bad.freeze(berr) && !berr.empty());
  }
  // Verify non-base_gothic activity sharing a stock suffix gets an independent ID and never shadows stock
  {
    modkit::ContentRegistry nsReg;
    std::string nerr;
    CHECK(nsReg.loadDataJson("base_gothic", R"JSON({ "activities": [{ "id": "base_gothic:zs_sleep", "kind": "sleep", "wake_kind": "sleep" }] })JSON", nerr));
    CHECK(nsReg.loadDataJson("other_mod", R"JSON({ "activities": [{ "id": "other_mod:zs_sleep", "kind": "custom", "min_state_time": 42, "wake_kind": "timer" }] })JSON", nerr));
    CHECK(nsReg.freeze(nerr));
    modkit::RpgRoutineRuntime nsRt;
    auto resolver = [](std::string_view upper) -> std::optional<modkit::RpgRoutineRuntime::StockStateIds> {
      if(upper == "ZS_SLEEP")
        return modkit::RpgRoutineRuntime::StockStateIds{100u, 101u, 102u};
      return std::nullopt;
      };
    nsRt.rebuild(&nsReg, resolver, false);
    const ScriptFn stockSleep = nsRt.findStateInit("base_gothic:zs_sleep");
    const ScriptFn modSleep   = nsRt.findStateInit("other_mod:zs_sleep");
    CHECK(stockSleep.ptr == 100u);
    CHECK(modSleep.isValid() && modSleep.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase);
    CHECK(nsRt.hasPhase(modSleep));
    CHECK(!nsRt.hasPhase(stockSleep));
    CHECK(nsRt.findStateInit("ZS_SLEEP") == stockSleep);
  }
  {
    modkit::ContentRegistry bad;
    std::string berr;
    CHECK(bad.loadDataJson("bad_form", R"JSON({ "activities": [{ "id": "bad_form:a", "kind": "point", "point_form": "fly" }] })JSON", berr));
    CHECK(!bad.freeze(berr) && !berr.empty());
  }
  {
    modkit::ContentRegistry bad;
    std::string berr;
    CHECK(bad.loadDataJson("bad_time", R"JSON({
      "routines": [{ "id": "bad_time:r", "rows": [{ "start_hour": 25, "start_minute": 0, "end_hour": 8, "end_minute": 0, "state_id": "ZS_STAND_WP" }] }]
    })JSON", berr));
    CHECK(!bad.freeze(berr) && !berr.empty());
  }

  std::cout << "PASS: Part A.1 declarative activities/routines schemas, validation, patches & RpgRoutineRuntime\n";
  }

// Part A.2: ModHost routine.enter / routine.exit FastFlag zero overhead, per-state targeting, cancel/next_state, reloadScripts
void testPartA2LifecycleHooksAndFastFlags(const fs::path& tmpRoot) {
  const fs::path gameDir = tmpRoot / "a2_lifecycle";
  fs::remove_all(gameDir);

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "a2_lifecycle",
    "kind": "game",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "game": {
      "title": "A2 Lifecycle",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "PC_HERO"
    },
    "scripts": ["scripts/main.luau"]
  })JSON");
  writeTextFile(gameDir / "scripts" / "main.luau", "-- initially no hooks\n");

  modkit::ModHostConfig cfg;
  modkit::ContentRegistry reg;
  modkit::ModHost host(cfg);
  std::vector<std::string> warns;
  std::string err;
  CHECK(host.loadGamePackage(gameDir, tmpRoot / "a2_empty_mods", reg, false, warns, err));
  CHECK(err.empty());
  // Zero-overhead FastFlag check when no lifecycle hooks are registered
  CHECK(!host.hasRoutineEnterHook());
  CHECK(!host.hasRoutineExitHook());

  bool reloadCbFired = false;
  host.setOnScriptsReloaded([&]() { reloadCbFired = true; });

  writeTextFile(gameDir / "scripts" / "main.luau", R"LUAU(
    hooks.register("routine.enter", "a2_lifecycle:zs_custom_guard", function(ctx)
      world.transaction(function(tx)
        tx:set_state("entered_wp", ctx.waypoint)
        tx:set_state("entered_hour", ctx.hour)
      end)
      if ctx.waypoint == "WP_REDIRECT" then
        return { next_state = "a2_lifecycle:zs_sleep" }
      end
      if ctx.waypoint == "WP_CANCEL" then
        return { cancel = true }
      end
      return nil
    end)

    hooks.register("routine.exit", "a2_lifecycle:zs_custom_guard", function(ctx)
      world.transaction(function(tx)
        tx:set_state("exited_state", ctx.state_id)
      end)
      return nil
    end)
  )LUAU");

  std::string report;
  CHECK(host.reloadScripts(report));
  CHECK(reloadCbFired);
  CHECK(host.hasRoutineEnterHook());
  CHECK(host.hasRoutineExitHook());
  CHECK(host.hasRoutineEnterHookFor("a2_lifecycle:zs_custom_guard"));
  CHECK(!host.hasRoutineEnterHookFor("a2_lifecycle:zs_other"));

  modkit::HeadlessWorldAdapter world(reg);
  const auto npc = world.addActor("GUARD", false);

  modkit::RoutineLifecycleHookInput in;
  in.entity    = npc;
  in.npcSymbol = "GUARD";
  in.stateId   = "a2_lifecycle:zs_custom_guard";
  in.waypoint  = "WP_GATE";
  in.hour      = 14;
  in.minute    = 30;
  const auto r1 = host.evaluateRoutineEnter(world, in);
  CHECK(!r1.cancel && r1.nextState.empty());
  CHECK(host.stateStore().get("a2_lifecycle", "entered_wp") ==
        std::optional<modkit::ItemPropValue>(std::string("WP_GATE")));
  CHECK(host.stateStore().get("a2_lifecycle", "entered_hour") ==
        std::optional<modkit::ItemPropValue>(int64_t(14)));

  in.waypoint = "WP_REDIRECT";
  const auto r2 = host.evaluateRoutineEnter(world, in);
  CHECK(r2.handled && r2.nextState == "a2_lifecycle:zs_sleep");

  in.waypoint = "WP_CANCEL";
  const auto r3 = host.evaluateRoutineEnter(world, in);
  CHECK(r3.handled && r3.cancel);

  host.evaluateRoutineExit(world, in);
  CHECK(host.stateStore().get("a2_lifecycle", "exited_state") ==
        std::optional<modkit::ItemPropValue>(std::string("a2_lifecycle:zs_custom_guard")));

  std::cout << "PASS: Part A.2 routine.enter/routine.exit FastFlags, targeting, cancel/next_state & reloadScripts\n";
  }

// Part A.3: Standalone GameSession + ModGameRules live routine/activity execution
void testPartA3StandaloneSessionRoutines(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path gameDir = tmpRoot / "a3_m5c_game";
  fs::remove_all(gameDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", gameDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const auto meadowMesh = buildMeadowMesh();
  const auto manifest   = writeWorldChunks(meadowMesh, WorldChunkSource{"MEADOW.ZEN", 0, 0},
                                           gameDir / "content" / "worlds" / "meadow", 6400);
  CHECK(!manifest.chunks.empty());
  {
    const fs::path wjsonPath = gameDir / "content" / "worlds" / "meadow" / "world.json";
    std::ifstream wIn(wjsonPath, std::ios::binary);
    std::string wJson{std::istreambuf_iterator<char>(wIn), std::istreambuf_iterator<char>()};
    const size_t closePos = wJson.rfind('}');
    CHECK(closePos != std::string::npos);
    if(closePos != std::string::npos) {
      wJson.insert(closePos,
                   R"(,"waypoints":[{"name":"START","pos":[0,20,0]},{"name":"WP_POST","pos":[250,20,0]},{"name":"WP_CAMP","pos":[-250,20,0]}])");
      writeTextFile(wjsonPath, wJson);
      }
  }

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "m5c_game",
    "version": "1.0.0",
    "kind": "game",
    "title": "M5c Standalone Contract",
    "sdk_api": "^4.0",
    "game": {
      "title": "M5c Standalone Contract",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "PC_HERO"
    },
    "data": [
      "data/worlds.json",
      "data/npcs.json",
      "data/activities.json",
      "data/routines.json"
    ],
    "scripts": ["main.luau"]
  })JSON");

  writeTextFile(gameDir / "data" / "worlds.json", R"JSON({
    "worlds": [{
      "id": "m5c_game:meadow",
      "world_file": "meadow.zen",
      "content_dir": "worlds/meadow",
      "start_waypoint": "START",
      "waypoints": [
        { "name": "START",   "pos": [0, 20, 0] },
        { "name": "WP_POST", "pos": [250, 20, 0] },
        { "name": "WP_CAMP", "pos": [-250, 20, 0] }
      ]
    }]
  })JSON");

  writeTextFile(gameDir / "data" / "npcs.json", R"JSON({
    "items": [
      {"id":"m5c_game:pear","name":"Pear","category":"food"},
      {"id":"m5c_game:plum","name":"Plum","category":"food"},
      {"id":"m5c_game:foil","name":"Foil","category":"1h"}
    ],
    "rules": {"id":"m5c_game:rules","routine_behavior":{
      "foods":[{"item":"PEAR","gesture":"EAT_PEAR"},{"item":"m5c_game:plum","gesture":"EAT_PLUM"}],
      "props":{"ZS_PRACTICE_SWORD":"FOIL"},
      "practice_gestures":[{"max_roll":99,"gesture":"PRACTICE"}]
    }},
    "guilds":[
      {"id":7,"symbol":"WARDENS","display_name":"Wardens","traits":["human"]},
      {"id":27,"symbol":"BEASTS","traits":["monster"]}
    ],
    "dialogs":[{"id":"m5c_game:shop","npc":"WATCHMAN","permanent":true,"trade":true}],
    "trades":[{"id":"m5c_game:wares","trader_id":"m5c_game:watchman","batches":[{
      "id":"market","condition":{"fact":"m5c_game:market_open"},
      "grants":[{"item_symbol":"PEAR"}],"bonus_condition":{"hero_guilds":["WARDENS"]},
      "bonus_grants":[{"item_id":"m5c_game:pear","amount":2}]
    }]}],
    "npcs": [
      {
        "id": "m5c_game:watchman",
        "name": "Watchman",
        "skeleton": "HUMANS.MDS",
        "guild": 1,
        "level": 3,
        "attrs": { "hp": 100, "hp_max": 100, "str": 20, "dex": 15 }
      }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "activities.json", R"JSON({
    "activities": [
      {
        "id": "m5c_game:zs_stand_eating",
        "kind": "item",
        "scheme": "STAND"
      },
      {
        "id": "m5c_game:zs_patrol_guard",
        "kind": "point",
        "point_form": "guard",
        "scheme": "FP_GUARD",
        "approach_distance": 500,
        "walk_mode": 1,
        "timer_seconds": 5,
        "gestures": ["T_LGUARD_SCRATCH"]
      },
      {
        "id": "m5c_game:zs_night_watch",
        "kind": "custom",
        "walk_mode": 1,
        "min_state_time": 10,
        "wake_kind": "timer"
      },
      {
        "id": "m5c_game:zs_sleep_test",
        "kind": "sleep",
        "scheme": "BED",
        "wake_kind": "sleep"
      },
      {
        "id": "m5c_game:zs_oneshot_mob",
        "kind": "mob",
        "scheme": "BENCH",
        "loop_result": 1
      },
      {
        "id": "m5c_game:zs_mm_sched",
        "kind": "monster_scheduler"
      },
      {
        "id": "m5c_game:zs_mm_rest",
        "kind": "roam",
        "monster_window_start_aivar": 20,
        "monster_window_end_aivar": 21
      }
    ],
    "scheme_bodystates": {
      "BENCH": 65547,
      "BED": 12
    }
  })JSON");

  writeTextFile(gameDir / "data" / "routines.json", R"JSON({
    "routines": [
      {
        "id": "m5c_game:rtn_watchman_day",
        "npc_id": "m5c_game:watchman",
        "rows": [
          { "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "m5c_game:zs_patrol_guard", "waypoint": "WP_POST" }
        ]
      },
      {
        "id": "m5c_game:rtn_watchman_night",
        "npc_id": "",
        "rows": [
          { "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "m5c_game:zs_night_watch", "waypoint": "WP_CAMP" }
        ]
      }
    ]
  })JSON");

  writeTextFile(gameDir / "main.luau", R"LUAU(
    hooks.register("routine.enter", "m5c_game:zs_night_watch", function(ctx)
      world.transaction(function(tx)
        tx:set_state("night_watch_entered", 1)
      end)
      return nil
    end)

    hooks.register("routine.exit", "m5c_game:zs_night_watch", function(ctx)
      world.transaction(function(tx)
        tx:set_state("night_watch_exited", 1)
      end)
      return nil
    end)
  )LUAU");

  const std::string gameArg = gameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", nullptr);
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreArg.c_str());

  const char* argv[] = {
    "gothic-modkit-m5c-contract", "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();

  GameMusic music;
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* rules  = dynamic_cast<modkit::ModGameRules*>(session->rules());
  const auto& reg = session->contentRegistry();
  auto& host = session->modHost();
  CHECK(world != nullptr && rules != nullptr);

  const ScriptFn guardInit = rules->findFunction("m5c_game:zs_patrol_guard");
  const ScriptFn nightInit = rules->findFunction("m5c_game:zs_night_watch");
  CHECK(guardInit.isValid() && nightInit.isValid());
  CHECK(rules->aiState(guardInit).mname == "ZS_PATROL_GUARD");
  CHECK(rules->eventActivity(guardInit) != nullptr);
  CHECK(rules->schemeToBodystate("BENCH") == BS_SIT);
  CHECK(rules->schemeToBodystate("BED") == BS_LIE);

  const auto watchmanOpt = reg.runtimeIdOfNpc("m5c_game:watchman");
  CHECK(watchmanOpt.has_value());
  Npc* watchman = watchmanOpt ? world->addNpc(*watchmanOpt, "WP_POST") : nullptr;
  CHECK(watchman != nullptr);
  if(watchman != nullptr) {
    // Routine exchange via GameRules & RealWorldAdapter::setRoutine
    CHECK(rules->exchangeNpcRoutine(*watchman, "m5c_game:rtn_watchman_night"));
    CHECK(watchman->startState(nightInit, "WP_CAMP"));
    session->tick(50);
    CHECK(host.stateStore().get("m5c_game", "night_watch_entered") ==
          std::optional<modkit::ItemPropValue>(int64_t(1)));
    // Transition out fires routine.exit
    CHECK(watchman->startState(guardInit, "WP_POST"));
    session->tick(50);
    CHECK(host.stateStore().get("m5c_game", "night_watch_exited") ==
          std::optional<modkit::ItemPropValue>(int64_t(1)));

    // RealWorldAdapter::setRoutine works in standalone too
    modkit::RealWorldAdapter rwa(*world);
    CHECK(rwa.setRoutine(watchman->entityId(), "m5c_game:rtn_watchman_day"));

    // WakeKind::Sleep uses body-state predicate (!BS_LIE), not aivar[19]
    const ScriptFn sleepLoop = rules->findFunction("ZS_SLEEP_TEST_LOOP");
    CHECK(sleepLoop.isValid());
    watchman->setAivar(19, 0);
    CHECK(rules->routineTimerDue(*watchman, sleepLoop));

    // Terminating mob activity (loop_result=1) is excluded from eventActivity but still executes Loop->1
    const ScriptFn oneshotInit = rules->findFunction("m5c_game:zs_oneshot_mob");
    const ScriptFn oneshotLoop = rules->findFunction("ZS_ONESHOT_MOB_LOOP");
    CHECK(oneshotInit.isValid() && oneshotLoop.isValid());
    CHECK(rules->eventActivity(oneshotInit) == nullptr);
    CHECK(rules->invokeState(watchman, nullptr, nullptr, oneshotLoop) == 1);

    // Monster scheduler queues transition via AiQueue and makes End a no-op (no infinite recursion)
    const ScriptFn schedInit = rules->findFunction("m5c_game:zs_mm_sched");
    const ScriptFn restInit  = rules->findFunction("m5c_game:zs_mm_rest");
    CHECK(schedInit.isValid() && restInit.isValid());
    watchman->mutableHandle().aivar[20] = 0;
    watchman->mutableHandle().aivar[21] = 24;
    CHECK(watchman->startState(schedInit, "WP_POST"));
    for(int i = 0; i < 20 && watchman->currentState() != restInit; ++i)
      session->tick(50);
    CHECK(watchman->currentState() == restInit);

    // Window expiry on roam returns kLoopEnd and queues return to monster_scheduler
    const ScriptFn restLoop = rules->findFunction("ZS_MM_REST_LOOP");
    CHECK(restLoop.isValid());
    const int32_t curHour = int32_t(world->time().hour());
    const int32_t closedStart = (curHour + 4) % 24;
    const int32_t closedEnd   = (curHour + 5) % 24;
    watchman->mutableHandle().aivar[20] = closedStart;
    watchman->mutableHandle().aivar[21] = closedEnd;
    CHECK(rules->invokeState(watchman, nullptr, nullptr, restLoop) == 1);
    for(int i = 0; i < 20 && watchman->currentState() != schedInit; ++i)
      session->tick(50);
    CHECK(watchman->currentState() == schedInit);

    // #2168 item 4: qualified npcCanonicalId (pkg_b:watchman) does NOT fall back to pkg_a:watchman's
    // external routine via suffix match; it applies its own inlineSteps instead
    {
      modkit::ContentRegistry isoReg;
      std::string isoErr;
      CHECK(isoReg.loadDataJson("pkg_a", R"JSON({
        "activities": [
          { "id": "pkg_a:zs_stand_wp", "kind": "point", "point_form": "waypoint" }
        ],
        "routines": [
          {
            "id": "pkg_a:rtn_guard",
            "npc_id": "pkg_a:guard",
            "rows": [
              { "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "pkg_a:zs_stand_wp", "waypoint": "WP_A" }
            ]
          }
        ]
      })JSON", isoErr));
      modkit::RpgRoutineRuntime isoRt;
      isoRt.rebuild(&isoReg, {}, true);
      Npc* isoNpc = world->addNpc(*watchmanOpt, "WP_POST");
      CHECK(isoNpc != nullptr);
      if(isoNpc != nullptr) {
        isoNpc->clearRoutine();
        std::vector<modkit::NpcRoutineStep> bInline = {
          modkit::NpcRoutineStep{0, 0, "WP_B", "pkg_a:zs_stand_wp"}
        };
        CHECK(isoRt.applyNpcInitialRoutine(*world, *isoNpc, "pkg_b:guard", bInline));
        std::string assignedWp;
        isoNpc->forEachRoutine([&](const Npc::RoutineInfo& ri) { assignedWp = ri.point; });
        CHECK(assignedWp == "WP_B");
        }
    }

    // M7d: Native C++ RpgRoutineRuntime behaviors (item, point/bandit, movement, roam)
    {
      std::unordered_map<std::string, int32_t> ruleInts;
      std::vector<std::string>                 spokenLines;
      bool                                     monsterExpired = false;

      modkit::RpgRoutineRuntime::RunCallbacks cb;
      cb.heroActor  = world->player();
      cb.randFn     = [](uint32_t bound, const Npc*) { return bound > 0 ? 1u % bound : 0u; };
      cb.getRuleInt = [&](std::string_view key) {
        auto it = ruleInts.find(std::string(key));
        return it != ruleInts.end() ? it->second : 0;
        };
      cb.setRuleInt = [&](std::string_view key, int32_t val) {
        ruleInts[std::string(key)] = val;
        };
      cb.saySvm = [&](Npc&, Npc*, std::string_view line) {
        spokenLines.emplace_back(line);
        };
      cb.endMonsterRoutine = [&](Npc&, std::string_view) { return monsterExpired; };

      int res = -1;
      auto* hero = world->player();
      const auto oldGuild = hero->handle().guild;
      hero->mutableHandle().guild = 7;
      const auto pear = reg.runtimeIdOfItem("m5c_game:pear").value();
      DlgChoice shop;
      shop.external = "modkit:m5c_game:shop";
      CHECK(session->dialogExec(shop, *hero, *watchman).openTrade);
      CHECK(watchman->itemCount(pear) == 0);
      modkit::ModFact fact;
      fact.factId = "m5c_game:market_open";
      host.stateStore().recordFact(fact);
      CHECK(session->dialogExec(shop, *hero, *watchman).openTrade);
      CHECK(session->dialogExec(shop, *hero, *watchman).openTrade);
      CHECK(watchman->itemCount(pear) == 3);
      hero->mutableHandle().guild = oldGuild;

      // 1. Item behavior: ZS_STAND_EATING logs ZS_STAND_EATING.RANDOM and stores foodChoice in aivar[18]
      watchman->setWaypointName("WP_POST");
      watchman->mutableHandle().aivar[18] = -1;
      watchman->setAivar(19, 0);
      CHECK(modkit::RpgRoutineRuntime::runItemBehavior(*world, *watchman, "ZS_STAND_EATING", res, cb));
      CHECK(res == 0);
      CHECK(watchman->handle().aivar[18] == 1);
      CHECK(watchman->aivar(19) == 1);
      CHECK(ruleInts["ZS_STAND_EATING.RANDOM"] == 1);
      CHECK(watchman->itemCount(reg.runtimeIdOfItem("m5c_game:plum").value()) == 1);
      CHECK(modkit::RpgRoutineRuntime::runItemBehavior(*world, *watchman, "ZS_STAND_EATING_END", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runItemBehavior(*world, *watchman, "ZS_GUARD_HAMMER", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runItemBehavior(*world, *watchman, "ZS_GUARD_HAMMER_END", res, cb));

      // 2. Point & bandit behaviors: ZS_BANDIT, ZS_PRACTICE_MAGIC, ZS_PICK_FP, ZS_PRACTICE_SWORD
      watchman->setAivar(19, 0);
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_BANDIT", res, cb));
      CHECK(watchman->aivar(19) == 1);
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_BANDIT_LOOP", res, cb));
      CHECK(res == 0);
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_BANDIT_END", res, cb));

      watchman->setAivar(19, 0);
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_PRACTICE_MAGIC", res, cb));
      watchman->setStateTime(9000);
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_PRACTICE_MAGIC_LOOP", res, cb));
      CHECK(ruleInts.contains("ZS_PRACTICE_MAGIC_LOOP.ZUFALL"));
      CHECK(watchman->stateTime() == 0u);

      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_PICK_FP", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_PICK_FP_LOOP", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_PRACTICE_SWORD", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runPointBehavior(*world, *watchman, "ZS_PRACTICE_SWORD_LOOP", res, cb));
      CHECK(watchman->itemCount(reg.runtimeIdOfItem("m5c_game:foil").value()) == 1);

      // 3. Movement behaviors: ZS_GOTOBED, ZS_SLEEP, ZS_FLEETOWP
      CHECK(modkit::RpgRoutineRuntime::runMovementBehavior(*world, *watchman, "ZS_GOTOBED", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runMovementBehavior(*world, *watchman, "ZS_SLEEP", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runMovementBehavior(*world, *watchman, "ZS_SLEEP_LOOP", res, cb));
      CHECK(res == 0);
      CHECK(modkit::RpgRoutineRuntime::runMovementBehavior(*world, *watchman, "ZS_SLEEP_END", res, cb));
      CHECK(!spokenLines.empty() && spokenLines.back() == "$AWAKE");

      CHECK(modkit::RpgRoutineRuntime::runMovementBehavior(*world, *watchman, "ZS_FLEETOWP", res, cb));
      watchman->setStateTime(7000);
      CHECK(modkit::RpgRoutineRuntime::runMovementBehavior(*world, *watchman, "ZS_FLEETOWP_LOOP", res, cb));
      CHECK(ruleInts["ZS_FLEETOWP_LOOP.RANDOM"] == 1);
      CHECK(watchman->stateTime() == 0u);

      // 4. Roam behaviors: ZS_MM_RTN_ROAM & ZS_MM_RTN_WUSEL
      CHECK(modkit::RpgRoutineRuntime::runRoamBehavior(*world, *watchman, "ZS_MM_RTN_ROAM", res, cb));
      CHECK(watchman->aivar(19) == 1);
      CHECK(modkit::RpgRoutineRuntime::runRoamBehavior(*world, *watchman, "ZS_MM_RTN_ROAM_LOOP", res, cb));
      CHECK(res == 0);
      CHECK(ruleInts["ZS_MM_RTN_ROAM_LOOP.WANDERTIME"] == 1);
      CHECK(watchman->aivar(19) == 0);
      monsterExpired = true;
      CHECK(modkit::RpgRoutineRuntime::runRoamBehavior(*world, *watchman, "ZS_MM_RTN_ROAM_LOOP", res, cb));
      CHECK(res == 1);
      monsterExpired = false;
      CHECK(modkit::RpgRoutineRuntime::runRoamBehavior(*world, *watchman, "ZS_MM_RTN_WUSEL", res, cb));
      CHECK(modkit::RpgRoutineRuntime::runRoamBehavior(*world, *watchman, "ZS_MM_RTN_WUSEL_LOOP", res, cb));
      CHECK(res == 0);

      const auto meal = rules->findFunction("m5c_game:zs_stand_eating");
      CHECK(meal.isValid());
      watchman->mutableHandle().aivar[18] = -1;
      CHECK(rules->invokeState(watchman, nullptr, nullptr, meal) == 0);
      CHECK(watchman->handle().aivar[18] == 0 || watchman->handle().aivar[18] == 1);

      // 5. End-to-end dispatch through standalone ModGameRules::invokeState() for base_gothic activities
      {
        modkit::ContentRegistry baseReg;
        std::string bErr;
        CHECK(baseReg.loadDataJson("base_gothic", R"JSON({
          "activities": [
            { "id": "base_gothic:zs_stand_eating", "kind": "item", "scheme": "STAND", "timer_seconds": 5 },
            { "id": "base_gothic:zs_bandit", "kind": "point", "scheme": "FP_CAMPFIRE" }
          ]
        })JSON", bErr));
        CHECK(bErr.empty());
        CHECK(baseReg.freeze(bErr));
        modkit::ModGameRules standaloneRules(modkit::ModGameRules::Config{"base_gothic", "base_gothic:hero", 7u, {}, {}});
        standaloneRules.setContentRegistry(&baseReg);
        const ScriptFn eatFn    = standaloneRules.findFunction("ZS_STAND_EATING");
        const ScriptFn banditFn = standaloneRules.findFunction("ZS_BANDIT");
        CHECK(eatFn.isValid() && banditFn.isValid());
        watchman->mutableHandle().aivar[18] = -1;
        watchman->setAivar(19, 0);
        CHECK(standaloneRules.invokeState(watchman, nullptr, nullptr, eatFn) == 0);
        CHECK(watchman->handle().aivar[18] >= 0 && watchman->handle().aivar[18] < 4);
        CHECK(watchman->aivar(19) == 1);
        watchman->setAivar(19, 0);
        CHECK(standaloneRules.invokeState(watchman, nullptr, nullptr, banditFn) == 0);
        CHECK(watchman->aivar(19) == 1);
      }
    }

    // M7d (#2205): Custom mod fear/shrink/sleep_prepay_state spells keep declarative semantics
    {
      modkit::ContentRegistry fxReg;
      std::string fxErr;
      CHECK(fxReg.loadDataJson("base_gothic", R"JSON({
        "statuses": [
          { "id": "base_gothic:magic_sleep", "duration_ms": 5000, "tags": ["sleep"] }
        ],
        "spells": [
          {
            "id": "base_gothic:spl_sleep",
            "name": "Stock Sleep",
            "cost_mana": 10,
            "effect_kind": "status",
            "pre_cast_mode": "sleep_prepay_state",
            "victim_status": "base_gothic:magic_sleep"
          }
        ]
      })JSON", fxErr));
      CHECK(fxErr.empty());
      CHECK(fxReg.loadDataJson("m7d_mod", R"JSON({
        "statuses": [
          { "id": "m7d_mod:custom_fear",   "duration_ms": 5000, "tags": ["fear"] },
          { "id": "m7d_mod:custom_shrink", "duration_ms": 5000, "tags": ["shrink"] },
          { "id": "m7d_mod:custom_sleep",  "duration_ms": 5000, "tags": ["sleep"] }
        ],
        "spells": [
          {
            "id": "m7d_mod:mirror_sleep",
            "name": "Stock Sleep",
            "cost_mana": 10,
            "effect_kind": "status",
            "pre_cast_mode": "sleep_prepay_state",
            "victim_status": "base_gothic:magic_sleep"
          },
          {
            "id": "m7d_mod:targeted_fear",
            "name": "Targeted Fear",
            "cost_mana": 5,
            "effect_kind": "fear",
            "target_mode": "target",
            "victim_status": "m7d_mod:custom_fear"
          },
          {
            "id": "m7d_mod:custom_shrink_spl",
            "name": "Custom Shrink",
            "cost_mana": 10,
            "effect_kind": "shrink",
            "victim_status": "m7d_mod:custom_shrink"
          },
          {
            "id": "m7d_mod:custom_sleep_spl",
            "name": "Custom Sleep",
            "cost_mana": 5,
            "effect_kind": "status",
            "pre_cast_mode": "sleep_prepay_state",
            "victim_status": "m7d_mod:custom_sleep"
          }
        ]
      })JSON", fxErr));
      CHECK(fxErr.empty());
      CHECK(fxReg.freeze(fxErr));

      for(const auto& [sid, entry] : fxReg.statusEffects()) {
        (void)sid;
        StatusDef def;
        def.id         = entry.spec.id;
        def.durationMs = entry.spec.durationMs;
        world->statuses().registerDef(std::move(def));
        }
      Npc* target    = world->addNpc(*watchmanOpt, "WP_POST");
      Npc* bystander = world->addNpc(*watchmanOpt, "WP_POST");
      CHECK(target != nullptr && bystander != nullptr);
      if(target != nullptr && bystander != nullptr) {
        const Tempest::Vec3 p = watchman->position();
        target->setPosition(p + Tempest::Vec3(150.f, 0.f, 0.f));
        bystander->setPosition(p + Tempest::Vec3(0.f, 0.f, 150.f));

        modkit::SpellRuntime spellRt;
        modkit::RpgEffectEnv env;
        env.registry = &fxReg;

        auto makeScrollItem = [&](int32_t spellRtId) {
          Item it(*world, 1, Item::T_Inventory);
          it.mutableHandle().spell = spellRtId;
          it.mutableHandle().main_flag = ITM_CAT_RUNE;
          return it;
          };

        // 1. Custom targeted fear hits ONLY target, NOT nearby bystander
        const auto* fearDef = fxReg.findSpell("m7d_mod:targeted_fear");
        CHECK(fearDef != nullptr);
        if(fearDef != nullptr) {
          Item scroll = makeScrollItem(fearDef->runtimeId);
          spellRt.executeCast(*watchman, target, scroll, env);
          CHECK(world->statuses().hasStatus(target, "m7d_mod:custom_fear"));
          CHECK(!world->statuses().hasStatus(bystander, "m7d_mod:custom_fear"));
          }

        // 2. Custom shrink applies declarative victim_status to monster instead of ZS_MAGICSHRINK
        const auto* shrinkDef = fxReg.findSpell("m7d_mod:custom_shrink_spl");
        CHECK(shrinkDef != nullptr);
        if(shrinkDef != nullptr) {
          target->mutableHandle().guild = int32_t(GIL_WOLF);
          target->mutableHandle().aivar[42] = 0;
          Item scroll = makeScrollItem(shrinkDef->runtimeId);
          spellRt.executeCast(*watchman, target, scroll, env);
          CHECK(world->statuses().hasStatus(target, "m7d_mod:custom_shrink"));
          }

        // 3. Custom sleep_prepay_state without stock prepay applies declarative victim_status
        const auto* sleepDef = fxReg.findSpell("m7d_mod:custom_sleep_spl");
        CHECK(sleepDef != nullptr);
        if(sleepDef != nullptr) {
          target->mutableHandle().guild = 7;
          Item scroll = makeScrollItem(sleepDef->runtimeId);
          spellRt.executeCast(*watchman, target, scroll, env);
          CHECK(world->statuses().hasStatus(target, "m7d_mod:custom_sleep"));
          }

        // The prepayment marker belongs to the cast, independent of the spell owner.
        for(const auto id : {"base_gothic:spl_sleep", "m7d_mod:mirror_sleep"}) {
          Item scroll = makeScrollItem(fxReg.findSpell(id)->runtimeId);
          auto paid = env;
          paid.manaAlreadyPaid = true;
          spellRt.executeCast(*watchman, target, scroll, paid);
          CHECK(!world->statuses().hasStatus(target, "base_gothic:magic_sleep"));
          spellRt.executeCast(*watchman, target, scroll, env);
          CHECK(world->statuses().hasStatus(target, "base_gothic:magic_sleep"));
          world->statuses().remove(target, "base_gothic:magic_sleep", world->tickCount());
          }
        }
      }
    }

  std::cout << "PASS: Part A.3 standalone ModGameRules routines, eventActivity, exchangeNpcRoutine & lifecycle hooks\n";
  }

// Part B: Live Gothic II base_gothic + 0-C++-edit mod routine/activity override + v59 save/load
void testPartBLiveGothic2(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  fs::path gothicDir = g2Arg;
  fs::path explicitBase;
  if(fs::is_regular_file(g2Arg / "base.json")) {
    explicitBase = g2Arg;
    if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && *envG2 != '\0')
      gothicDir = fs::path(envG2);
    }

  const std::string g2Str   = gothicDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();

  const fs::path modsRoot = tmpRoot / "g2_m5c_mods";
  const fs::path modDir   = modsRoot / "m5c_overlay_mod";
  fs::remove_all(modsRoot);

  writeTextFile(modDir / "mod.json", R"JSON({
    "id": "m5c_overlay_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "dependencies": ["base_gothic"],
    "data": ["data/activities.json", "data/routines.json"],
    "patches": ["patches/m5c.json"],
    "scripts": ["scripts/main.luau"]
  })JSON");

  writeTextFile(modDir / "data" / "activities.json", R"JSON({
    "activities": [
      {
        "id": "m5c_overlay_mod:zs_custom_watch",
        "kind": "point",
        "point_form": "guard",
        "scheme": "FP_GUARD",
        "approach_distance": 500,
        "walk_mode": 1,
        "timer_seconds": 7,
        "gestures": ["T_LGUARD_SCRATCH"]
      },
      {
        "id": "m5c_overlay_mod:zs_mod_monster_perc",
        "kind": "point",
        "point_form": "guard",
        "perceptions_hook": "PERCEPTION_SET_MONSTER_RTN",
        "walk_mode": 1
      },
      {
        "id": "m5c_overlay_mod:zs_mod_minimal_perc",
        "kind": "point",
        "point_form": "guard",
        "perceptions_hook": "PERCEPTION_SET_MINIMAL",
        "walk_mode": 1
      },
      {
        "id": "m5c_overlay_mod:zs_mod_portal_watch",
        "kind": "point",
        "point_form": "guard",
        "timer_seconds": 1,
        "gestures": ["T_LGUARD_SCRATCH"],
        "portal_event_function": "m5c_overlay_mod:rtn_custom_watch",
        "portal_roll_range": 1,
        "portal_trigger_roll": 0,
        "portal_excluded_guild": 99,
        "portal_raven_dead": 0,
        "portal_world": 1
      }
    ]
  })JSON");

  writeTextFile(modDir / "data" / "routines.json", R"JSON({
    "routines": [
      {
        "id": "m5c_overlay_mod:rtn_custom_watch",
        "npc_id": "",
        "rows": [
          { "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "m5c_overlay_mod:zs_custom_watch", "waypoint": "NW_CITY_MERCHANT_PATH_33" }
        ]
      }
    ]
  })JSON");

  writeTextFile(modDir / "patches" / "m5c.json", R"JSON({
    "patches": [
      { "domain":"trades", "target":"base_gothic:b_givetradeinv_kardif", "op":"set", "field":"batches[1].minimum_chapter", "value":2 },
      { "domain": "activities", "target": "base_gothic:zs_smith_anvil",   "op": "set", "field": "timer_seconds",   "value": 12 },
      { "domain": "activities", "target": "base_gothic:zs_smith_anvil",   "op": "set", "field": "required_item",   "value": "base_gothic:itmi_hammer" },
      { "domain": "activities", "target": "base_gothic:zs_smith_anvil",   "op": "set", "field": "equip_item",      "value": true },
      { "domain": "activities", "target": "base_gothic:zs_smith_anvil",   "op": "set", "field": "item_end_action", "value": "remove" },
      { "domain": "activities", "target": "base_gothic:zs_smith_anvil",   "op": "set", "field": "end_item",        "value": "base_gothic:itmi_hammer" },
      { "domain": "activities", "target": "base_gothic:zs_guard_passage", "op": "set", "field": "min_state_time",  "value": 15 },
      { "domain": "activities", "target": "base_gothic:zs_guard_passage", "op": "set", "field": "wake_kind",       "value": "timer" },
      { "domain": "activities", "target": "base_gothic:zs_stand_armscrossed", "op": "set", "field": "pose_stage",        "value": 3 },
      { "domain": "activities", "target": "base_gothic:zs_stand_armscrossed", "op": "set", "field": "roll_range",        "value": 999 },
      { "domain": "activities", "target": "base_gothic:zs_stand_armscrossed", "op": "set", "field": "portal_roll_range", "value": 7 },
      { "domain": "activities", "target": "base_gothic:zs_sleep", "op": "set", "field": "wake_kind",      "value": "none" },
      { "domain": "activities", "target": "base_gothic:zs_sleep", "op": "set", "field": "min_state_time", "value": 0 },
      { "domain": "activities", "target": "base_gothic:zs_mm_rtn_sleep", "op": "set", "field": "monster_window_start_aivar", "value": 40 },
      { "domain": "activities", "target": "base_gothic:zs_mm_rtn_sleep", "op": "set", "field": "monster_window_end_aivar",   "value": 41 }
    ]
  })JSON");

  writeTextFile(modDir / "scripts" / "main.luau", R"LUAU(
    hooks.register("routine.enter", "m5c_overlay_mod:zs_custom_watch", function(ctx)
      world.transaction(function(tx)
        tx:set_state("g2_custom_watch_entered", 1)
      end)
      return nil
    end)

    hooks.register("routine.exit", "m5c_overlay_mod:zs_custom_watch", function(ctx)
      world.transaction(function(tx)
        tx:set_state("g2_custom_watch_exited", 1)
      end)
      return nil
    end)

    hooks.register("routine.exit", "base_gothic:zs_stand_wp", function(ctx)
      world.transaction(function(tx)
        tx:set_state("stand_wp_exit_fired", 1)
      end)
      if ctx.npc_symbol == "VLK_413_BOSPER" then
        return { next_state = "m5c_overlay_mod:zs_custom_watch" }
      end
      return nil
    end)
  )LUAU");

  if(!explicitBase.empty())
    setEnvVar("OPENGOTHIC_BASE", explicitBase.string().c_str());
  else
    setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());
  const std::string modsStr = modsRoot.string();
  setEnvVar("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvVar("OPENGOTHIC_MODS_DISABLED", nullptr);

  const char* argv[] = {
    "gothic-modkit-m5c-contract", "-g", g2Str.c_str(),
    "--engine-core", coreStr.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();
  GameMusic music;

  std::vector<uint8_t> savedBytes;
  size_t picksAfterBonus = 0;
  int32_t savedMeal = -1;
  auto visitTrader = [&](GameSession& game, bool first) {
    auto& reg = game.contentRegistry();
    auto* sp = dynamic_cast<modkit::ModGameRules*>(game.rules())->storyPrograms();
    auto* kardif = game.world()->findNpcByInstance(reg.runtimeIdOfNpc("base_gothic:vlk_431_kardif").value());
    CHECK(kardif != nullptr);
    const auto pick = reg.runtimeIdOfItem("base_gothic:itke_lockpick").value();
    auto visit = [&] {
      CHECK(sp->callStoryFunction("B_GIVETRADEINV_KARDIF", kardif, game.player(), {kardif}).ok);
      };
    if(first) {
      CHECK(sp->setGlobalInt("KNOWS_SECRETSIGN", 1));
      CHECK(sp->setGlobalInt("KAPITEL", 1));
      visit();
      picksAfterBonus = kardif->itemCount(pick) + 20;
      CHECK(sp->setGlobalInt("KAPITEL", 2));
      visit();
      CHECK(kardif->itemCount(pick) == picksAfterBonus);
      }
    CHECK(sp->globalInt("KAPITEL").value_or(0) == 2);
    visit();
    CHECK(kardif->itemCount(pick) == picksAfterBonus);
    return kardif;
    };
  {
    auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
    auto* world  = session->world();
    auto* rules  = session->rules();
    const auto& reg = session->contentRegistry();
    auto& host = session->modHost();
    CHECK(world != nullptr && rules != nullptr);

    // Verify lossless base_gothic activities export + stock state catalog + scheme_bodystates
    const auto* smithAct = reg.findActivity("base_gothic:zs_smith_anvil");
    CHECK(smithAct != nullptr && smithAct->timerSeconds == 12 && smithAct->equipItem && smithAct->itemEndAction == "remove");
    const ScriptFn smithInit = rules->findFunction("ZS_SMITH_ANVIL");
    const auto* smithLive = rules->eventActivity(smithInit);
    const auto hammerIdOpt = reg.runtimeIdOfItem("base_gothic:itmi_hammer");
    CHECK(smithLive != nullptr && smithLive->mob != nullptr && smithLive->mob->item.has_value());
    if(smithLive != nullptr && smithLive->mob != nullptr && smithLive->mob->item.has_value() && hammerIdOpt.has_value()) {
      CHECK(smithLive->mob->item->required == int32_t(*hammerIdOpt));
      CHECK(smithLive->mob->item->equip);
      CHECK(smithLive->mob->item->endAction == ActivityDefinitions::MobActivity::Item::End::Remove);
      CHECK(smithLive->mob->item->endItem == int32_t(*hammerIdOpt));
      }
    const auto* guardPassAct = reg.findActivity("base_gothic:zs_guard_passage");
    CHECK(guardPassAct != nullptr && guardPassAct->minStateTime == 15 && guardPassAct->wakeKind == "timer");
    const ScriptFn armsInit = rules->findFunction("ZS_STAND_ARMSCROSSED");
    const auto* armsLive = rules->eventActivity(armsInit);
    CHECK(armsLive != nullptr && armsLive->point != nullptr);
    if(armsLive != nullptr && armsLive->point != nullptr) {
      CHECK(armsLive->point->poseStage == 3);
      CHECK(armsLive->point->rollRange <= int32_t(armsLive->point->gestures.size()));
      if(armsLive->point->portal.has_value())
        CHECK(armsLive->point->portal->rollRange == 7);
      }
    CHECK(reg.findActivity("base_gothic:zs_mm_allscheduler") != nullptr);
    CHECK(reg.findActivity("base_gothic:zs_mm_rtn_sleep") != nullptr);
    CHECK(!reg.schemeBodystates().empty());

    // Verify mod-added state resolves via GameScript::aiState & eventActivity
    const ScriptFn customWatchInit = rules->findFunction("m5c_overlay_mod:zs_custom_watch");
    CHECK(customWatchInit.isValid() && customWatchInit.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase);
    CHECK(rules->aiState(customWatchInit).mname == "ZS_CUSTOM_WATCH");
    CHECK(rules->eventActivity(customWatchInit) != nullptr);

    // Swap live G2 NPC to mod-added routine & state; verify lifecycle hooks fire
    const auto bosperOpt = reg.runtimeIdOfNpc("base_gothic:vlk_413_bosper");
    CHECK(bosperOpt.has_value());
    Npc* bosper = bosperOpt ? world->findNpcByInstance(*bosperOpt, 0) : nullptr;
    CHECK(bosper != nullptr);
    if(bosper != nullptr) {
      // Verify patched min_state_time (15s) on stock ZS_GUARD_PASSAGE_LOOP
      const ScriptFn gpLoop = rules->findFunction("ZS_GUARD_PASSAGE_LOOP");
      CHECK(gpLoop.isValid());
      bosper->setStateTime(5000);
      CHECK(!rules->routineTimerDue(*bosper, gpLoop));
      bosper->setStateTime(16000);
      CHECK(rules->routineTimerDue(*bosper, gpLoop));

      if(auto* pl = world->player())
        pl->setPosition(bosper->position());
      CHECK(rules->exchangeNpcRoutine(*bosper, "m5c_overlay_mod:rtn_custom_watch"));
      CHECK(bosper->startState(customWatchInit, "NW_CITY_MERCHANT_PATH_33"));
      session->tick(50);
      CHECK(host.stateStore().get("m5c_overlay_mod", "g2_custom_watch_entered") ==
            std::optional<modkit::ItemPropValue>(int64_t(1)));

      auto* diner = visitTrader(*session, true);
      diner->setPosition(bosper->position() + Tempest::Vec3(150.f, 0.f, 0.f));
      diner->mutableHandle().aivar[18] = -1;
      CHECK(diner->startState(rules->findFunction("ZS_STAND_EATING"), "NW_CITY_MERCHANT_PATH_33"));
      // Allow the scheduler to wake the relocated trader and finish his previous action.
      for(int tick = 0; tick < 100 && !diner->isStateStarted(); ++tick)
        session->tick(50);
      CHECK(diner->currentState() == rules->findFunction("ZS_STAND_EATING") && diner->isStateStarted());
      savedMeal = diner->handle().aivar[18];
      CHECK(savedMeal >= 0 && savedMeal < 4);

      // Verify the exact imported order independently of the session RNG.

      modkit::RpgRoutineRuntime::RunCallbacks eat;
      eat.randFn = [](uint32_t bound, const Npc*) { CHECK(bound == 4); return 2u; };
      int result = 0;
      CHECK(modkit::RpgRoutineRuntime::runItemBehavior(*world, *bosper, "ZS_STAND_EATING", result, eat));
      CHECK(bosper->handle().aivar[18] == 2);
      CHECK(bosper->itemCount(reg.runtimeIdOfItem("base_gothic:itfo_bacon").value()) > 0);
      // Save v59 snapshot while on mod-added state
      Tempest::MemWriter writer(savedBytes);
      Serialize fout(writer);
      Tempest::Pixmap thumb(1, 1, Tempest::TextureFormat::RGBA8);
      session->save(fout, "m5c_test", thumb);
      CHECK(!savedBytes.empty());

      // Transition out to verify routine.exit on mod state
      const ScriptFn standWp = rules->findFunction("ZS_STAND_WP");
      CHECK(standWp.isValid());
      CHECK(bosper->startState(standWp, "NW_CITY_MERCHANT_PATH_33"));
      for(int i = 0; i < 40 && !bosper->isStateStarted(); ++i)
        session->tick(50);
      CHECK(bosper->isStateStarted());
      CHECK(host.stateStore().get("m5c_overlay_mod", "g2_custom_watch_exited") ==
            std::optional<modkit::ItemPropValue>(int64_t(1)));

      // Verify stock-state routine.exit returning next_state queues transition after cleanup
      const ScriptFn sitBench = rules->findFunction("ZS_SIT_BENCH");
      CHECK(sitBench.isValid());
      CHECK(bosper->startState(sitBench, "NW_CITY_MERCHANT_PATH_33"));
      for(int i = 0; i < 40 && bosper->currentState() != customWatchInit; ++i)
        session->tick(50);
      CHECK(host.stateStore().get("m5c_overlay_mod", "stand_wp_exit_fired") ==
            std::optional<modkit::ItemPropValue>(int64_t(1)));
      CHECK(bosper->currentState() == customWatchInit);

      // #2168 item 1: perceptions_hook dispatches PERCEPTION_SET_MONSTER_RTN and PERCEPTION_SET_MINIMAL in live G2
      const ScriptFn monPercInit = rules->findFunction("m5c_overlay_mod:zs_mod_monster_perc");
      const ScriptFn minPercInit = rules->findFunction("m5c_overlay_mod:zs_mod_minimal_perc");
      CHECK(monPercInit.isValid() && minPercInit.isValid());
      rules->invokeState(bosper, nullptr, nullptr, monPercInit);
      CHECK(bosper->hasPerc(PERC_ASSESSENEMY));
      CHECK(bosper->hasPerc(PERC_ASSESSBODY));
      CHECK(!bosper->hasPerc(PERC_ASSESSTALK));
      CHECK(!bosper->hasPerc(PERC_ASSESSTHEFT));
      rules->invokeState(bosper, nullptr, nullptr, minPercInit);
      CHECK(!bosper->hasPerc(PERC_ASSESSPLAYER));
      CHECK(!bosper->hasPerc(PERC_ASSESSTALK));
      CHECK(bosper->hasPerc(PERC_ASSESSTHEFT));

      // #2168 item 2: patched base_gothic:zs_sleep with wake_kind="none", min_state_time=0 returns routineTimerDue=true
      const ScriptFn sleepLoop = rules->findFunction("ZS_SLEEP_LOOP");
      CHECK(sleepLoop.isValid());
      bosper->setStateTime(0);
      CHECK(rules->routineTimerDue(*bosper, sleepLoop));

      // #2168 item 3: patched monster_window_start_aivar=40, monster_window_end_aivar=41 on ZS_MM_RTN_SLEEP
      // keeps monsterRoutineWindowEnd and runMonsterScheduler consistent
      const ScriptFn mmSleepLoop = rules->findFunction("ZS_MM_RTN_SLEEP_LOOP");
      const ScriptFn mmSchedInit = rules->findFunction("ZS_MM_ALLSCHEDULER");
      const ScriptFn mmSleepInit = rules->findFunction("ZS_MM_RTN_SLEEP");
      CHECK(mmSleepLoop.isValid() && mmSchedInit.isValid() && mmSleepInit.isValid());
      const auto wolfOpt = reg.runtimeIdOfNpc("base_gothic:wolf");
      Npc* wolf = wolfOpt ? world->addNpc(*wolfOpt, "NW_CITY_MERCHANT_PATH_33") : nullptr;
      CHECK(wolf != nullptr);
      if(wolf != nullptr) {
        for(auto& v : wolf->mutableHandle().aivar)
          v = 0;
        wolf->setAivar(19, 0);
        wolf->mutableHandle().aivar[40] = -1; // ONLYROUTINE via patched aivar[40]/aivar[41]
        wolf->mutableHandle().aivar[41] = 0;
        CHECK(rules->monsterRoutineWindowEnd(*wolf, mmSleepLoop, world->time()).has_value());
        rules->invokeState(wolf, nullptr, nullptr, mmSchedInit);
        for(int i = 0; i < 20 && wolf->currentState() != mmSleepInit; ++i)
          session->tick(50);
        CHECK(wolf->currentState() == mmSleepInit);
        }

      // #2168 item 5: mod point activity portal_event_function fires via onPortal callback in live G2
      const ScriptFn portalWatchInit = rules->findFunction("m5c_overlay_mod:zs_mod_portal_watch");
      CHECK(portalWatchInit.isValid());
      const auto* portalAct = rules->eventActivity(portalWatchInit);
      CHECK(portalAct != nullptr && portalAct->point != nullptr && portalAct->point->portal.has_value());
      if(portalAct != nullptr) {
        CHECK(bosper->startState(portalWatchInit, "NW_CITY_MERCHANT_PATH_33"));
        session->tick(50);
        bosper->clearRoutine();
        rules->runActivityGesture(*bosper, *portalAct);
        size_t portalRows = 0;
        bosper->forEachRoutine([&](const Npc::RoutineInfo&) { ++portalRows; });
        CHECK(portalRows == 1u);
        }
      }
  }

  // Reload v59 save and verify mod state + ModState survived
  {
    Tempest::MemReader reader(savedBytes.data(), savedBytes.size());
    Serialize fin(reader);
    auto reloaded = std::make_unique<GameSession>(fin);
    auto* rWorld  = reloaded->world();
    auto* rRules  = reloaded->rules();
    const auto& rReg = reloaded->contentRegistry();
    auto& rHost = reloaded->modHost();
    CHECK(rWorld != nullptr && rRules != nullptr);
    CHECK(rHost.stateStore().get("m5c_overlay_mod", "g2_custom_watch_entered") ==
          std::optional<modkit::ItemPropValue>(int64_t(1)));
    const ScriptFn customWatchInit = rRules->findFunction("m5c_overlay_mod:zs_custom_watch");
    CHECK(customWatchInit.isValid());
    const auto bosperOpt = rReg.runtimeIdOfNpc("base_gothic:vlk_413_bosper");
    Npc* bosper = bosperOpt ? rWorld->findNpcByInstance(*bosperOpt, 0) : nullptr;
    CHECK(bosper != nullptr && bosper->currentState() == customWatchInit);
    auto* diner = visitTrader(*reloaded, false);
    CHECK(diner->currentState() == rRules->findFunction("ZS_STAND_EATING") && diner->isStateStarted());
    CHECK(diner->handle().aivar[18] == savedMeal);
    modkit::RpgRoutineRuntime::RunCallbacks resume;
    resume.randFn = [](uint32_t, const Npc*) { CHECK(false); return 0u; };
    int result = 0;
    CHECK(modkit::RpgRoutineRuntime::runItemBehavior(*rWorld, *diner, "ZS_STAND_EATING_LOOP", result, resume));
    CHECK(diner->handle().aivar[18] == savedMeal);
  }

  std::cout << "PASS: Part B G2 base_gothic M5c + mod routine/activity override + v59 save/load\n";
  }

} // namespace

int main(int argc, char** argv) {
  fs::path g2Path;
  bool g2Only = false;
  for(int i = 1; i + 1 < argc; ++i) {
    if(std::strcmp(argv[i], "--g2") == 0) {
      g2Path = argv[++i];
      } else if(std::strcmp(argv[i], "--g2-only") == 0) {
      g2Path = argv[++i];
      g2Only = true;
      }
    }

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_m5c_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);
    if(!g2Only) {
      testPartA1SchemasPatchesAndRuntimeTables();
      testPartA2LifecycleHooksAndFastFlags(tmpRoot);
      testPartA3StandaloneSessionRoutines(repoRoot, tmpRoot);
      }
    if(!g2Path.empty())
      testPartBLiveGothic2(repoRoot, tmpRoot, g2Path);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-m5c-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M5C ROUTINES CONTRACT TESTS PASSED\n";
  return 0;
  }
