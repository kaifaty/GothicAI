#include "common/game/archery.h"
#include "modkit/modhooks.h"
#include "common/game/meleedodge.h"
#include "common/game/movealgo.h"
#include "common/graphics/clothvisual.h"
#include "common/modkit/contentregistry.h"
#include "common/modkit/modgamerules.h"
#include "common/modkit/modhost.h"
#include "common/modkit/worldadapter.h"
#include "common/physics/fracture.h"
#include "common/world/movablevobs.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, line, expr);
    ++gFailures;
    }
  }

#define CHECK(x) checkImpl((x), #x, __LINE__)

void writeTextFile(const std::filesystem::path& p, std::string_view text) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(text.data(), std::streamsize(text.size()));
  }

void testCombatArcheryVobPhysicsAndDodgeHook() {
  namespace fs = std::filesystem;
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_m8c_test";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);

  const fs::path gameDir = tmpRoot / "m8c_game";
  const fs::path modsDir = tmpRoot / "mods";
  fs::create_directories(modsDir);

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "m8c_game",
    "version": "1.0.0",
    "kind": "game",
    "title": "M8c Parameterized Combat & VOB Physics",
    "sdk_api": "^4.0",
    "game": {
      "title": "M8c",
      "entry_world": "ARENA.ZEN",
      "start_waypoint": "START"
    },
    "data": ["data/rules.json", "data/worlds.json", "data/physics_rules.json"],
    "scripts": ["scripts/dodge_hook.luau"]
  })JSON");

  writeTextFile(gameDir / "data" / "rules.json", R"JSON({
    "rules": {
      "id": "m8c_game:rules",
      "combat_melee": {
        "dash_cost": 9.5,
        "roll_cost": 14.0,
        "heavy_roll_cost": 22.0,
        "dash_iframe_begin_ms": 20,
        "dash_iframe_end_ms": 420
      },
      "combat_archery": {
        "head_damage": 3.0,
        "limb_damage": 0.45,
        "speed_light": 6.0,
        "speed_heavy": 9.0
      }
    }
  })JSON");

  writeTextFile(gameDir / "data" / "worlds.json", R"JSON({
    "worlds": [
      {
        "id": "m8c_game:arena",
        "world_file": "ARENA.ZEN",
        "nav_tolerances": {
          "step_height_override": 65.0,
          "slide_angle_override": 52.0,
          "ledge_tolerance": 18.0
        }
      }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "physics_rules.json", R"JSON({
    "physics_rules": {
      "replace_builtins": true,
      "movable": [
        {"visual_pattern": "ASH_KEG_*", "class": "barrel", "mass_multiplier": 0.05, "blocks_walking": true}
      ],
      "destructible": [
        {"visual_pattern": "ASH_CRATE_*", "class": "crate", "health": 75.0, "threshold": 4.0, "impact_damage": 200.0, "arrow_damage": 10.0}
      ],
      "cloth": [
        {"visual": "ASH_BANNER_01", "pins": "y:max:2.0", "stiffness": 0.75, "material": "*"}
      ]
    }
  })JSON");

  writeTextFile(gameDir / "scripts" / "dodge_hook.luau", R"LUAU(
hooks.register("combat.dodge", function(ctx)
  if ctx.kind == "heavy_roll" then
    return { cancel = true }
  end
  if ctx.kind == "dash" then
    return { stamina_cost = 5.0, iframe_end_ms = 500 }
  end
  return nil
end)
)LUAU");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(gameDir, modsDir, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadStandaloneGame err: %s\n", err.c_str());

  // Apply to ModGameRules -> syncs MeleeDodge, Archery, MovableVobs, FractureRule, ClothVisual
  modkit::ModGameRules rules;
  rules.setContentRegistry(&reg);

  // 1. MeleeDodge tuning
  CHECK(std::fabs(MeleeDodge::cost(MeleeDodge::Kind::Dash) - 9.5f) < 1e-4f);
  CHECK(std::fabs(MeleeDodge::cost(MeleeDodge::Kind::Roll) - 14.0f) < 1e-4f);
  CHECK(std::fabs(MeleeDodge::cost(MeleeDodge::Kind::HeavyRoll) - 22.0f) < 1e-4f);
  CHECK(MeleeDodge::invulnerability(MeleeDodge::Kind::Dash).beginMs == 20);
  CHECK(MeleeDodge::invulnerability(MeleeDodge::Kind::Dash).endMs == 420);
  CHECK(MeleeDodge::invulnerable(MeleeDodge::Kind::Dash, 400));

  // 2. Archery tuning
  CHECK(std::fabs(Archery::zoneDamage(HitZones::Head) - 3.0f) < 1e-4f);
  CHECK(std::fabs(Archery::zoneDamage(HitZones::Limb) - 0.45f) < 1e-4f);
  const auto bowStats = Archery::stats(50.f, 50.f, 0.5f, 30.f, 0.f, false, false);
  CHECK(std::fabs(bowStats.speed - 6.0f) < 1e-4f);

  // 3. World nav tolerances
  const auto* arena = reg.findWorld("m8c_game:arena");
  CHECK(arena != nullptr);
  if(arena != nullptr) {
    CHECK(std::fabs(arena->navTolerances.stepHeightOverride - 65.0f) < 1e-4f);
    CHECK(std::fabs(arena->navTolerances.slideAngleOverride - 52.0f) < 1e-4f);
    CHECK(std::fabs(arena->navTolerances.ledgeTolerance - 18.0f) < 1e-4f);
    }
  rules.applyWorldNavTolerances("ARENA.ZEN");
  CHECK(std::fabs(MoveAlgo::navTolerances().maxStepHeightCm - 65.0f) < 1e-4f);
  CHECK(std::fabs(MoveAlgo::navTolerances().maxSlideAngleDeg - 52.0f) < 1e-4f);
  CHECK(std::fabs(MoveAlgo::navTolerances().ledgeDropCm - 18.0f) < 1e-4f);
  rules.applyWorldNavTolerances("UNKNOWN.ZEN");
  CHECK(std::fabs(MoveAlgo::navTolerances().maxStepHeightCm) < 1e-4f);

  // 4. VOB physics runtime rules (replace_builtins = true -> G2 barrels excluded, Ashvale props included)
  const auto* mvAsh = MovableVobs::classifyVisual("ASH_KEG_01.3DS");
  CHECK(mvAsh != nullptr && mvAsh->className == "barrel" && mvAsh->blocksWalking);
  CHECK(MovableVobs::classifyVisual("NW_HARBOUR_BARREL_01.3DS") == nullptr);

  const auto* frAsh = FractureRule::classify("ASH_CRATE_BIG.3DS");
  CHECK(frAsh != nullptr && std::fabs(frAsh->health - 75.0f) < 1e-4f);
  CHECK(FractureRule::classify("NW_HARBOUR_BARREL_01.3DS") == nullptr);

  CHECK(ClothVisual::supports("ASH_BANNER_01.3DS"));
  CHECK(!ClothVisual::supports("OC_LOB_FLAG_SMALL.3DS"));

  // 5. combat.dodge Luau hook
  CHECK(host.hasCombatDodgeHook());
  modkit::HeadlessWorldAdapter world(reg);
  const auto hero = world.addActor("PC_HERO", true);
  {
    modkit::CombatDodgeHookInput in;
    in.actor = hero;
    in.actorSymbol = "PC_HERO";
    in.kind = "dash";
    in.direction = "left";
    in.staminaCost = 9.5f;
    in.iFrameEndMs = 420;
    const auto res = host.evaluateCombatDodge(world, in);
    CHECK(!res.cancel);
    CHECK(res.staminaCostOverride.has_value() && std::fabs(*res.staminaCostOverride - 5.0f) < 1e-4f);
    CHECK(res.iFrameEndMsOverride.has_value() && *res.iFrameEndMsOverride == 500);
  }
  {
    modkit::CombatDodgeHookInput in;
    in.actor = hero;
    in.actorSymbol = "PC_HERO";
    in.kind = "heavy_roll";
    in.direction = "back";
    const auto res = host.evaluateCombatDodge(world, in);
    CHECK(res.cancel);
  }

  // 6. Data reload clearing a single physics category (movable removed while cloth stays with replace_builtins=false)
  {
    modkit::ContentRegistry reloadReg;
    writeTextFile(gameDir / "data" / "physics_rules.json", R"({
      "physics_rules": {
        "replace_builtins": false,
        "cloth": [
          {"visual": "ASH_BANNER_01", "pins": "y:max:2.0", "stiffness": 0.75, "material": "*"}
        ]
      }
    })");
    modkit::ModHost reloadHost;
    std::vector<std::string> reloadWarn;
    std::string reloadErr;
    CHECK(reloadHost.loadStandaloneGame(gameDir, modsDir, reloadReg, reloadWarn, reloadErr));
    rules.setContentRegistry(&reloadReg);
    CHECK(MovableVobs::classifyVisual("ASH_KEG_01.3DS") == nullptr);
    CHECK(MovableVobs::classifyVisual("NW_HARBOUR_BARREL_01.3DS") != nullptr);
    CHECK(FractureRule::classify("ASH_CRATE_BIG.3DS") == nullptr);
    CHECK(ClothVisual::supports("ASH_BANNER_01.3DS"));
    CHECK(ClothVisual::supports("OC_LOB_FLAG_SMALL.3DS"));
  }

  // Restore global tuning/rules cleanly
  MeleeDodge::resetTuning();
  Archery::resetTuning();
  MoveAlgo::resetNavTolerances();
  MovableVobs::clearRuntimeRules();
  FractureRule::clearRuntimeRules();
  ClothVisual::clearRuntimeRules();
  fs::remove_all(tmpRoot, ec);
  }

} // namespace

int main() {
  testCombatArcheryVobPhysicsAndDodgeHook();
  if(gFailures > 0) {
    std::fprintf(stderr, "modkit_m8c_contract FAILED with %d failure(s)\n", gFailures);
    return 1;
    }
  std::cout << "[PASS] modkit_m8c_contract: combat_melee, combat_archery, nav_tolerances, physics_rules & combat.dodge\n";
  return 0;
  }
