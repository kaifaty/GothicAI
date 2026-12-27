#include "common/modkit/contentregistry.h"
#include "modkit/modhooks.h"
#include "common/modkit/modhost.h"
#include "common/modkit/rpg_perceptions.h"
#include "common/modkit/rpg_story.h"
#include "common/modkit/worldadapter.h"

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

void testGuildEcologyAndAivarRules() {
  namespace fs = std::filesystem;
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_m8b_rules_test";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);

  const fs::path gameDir = tmpRoot / "ashvale_test";
  const fs::path modsDir = tmpRoot / "mods";
  fs::create_directories(modsDir);

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "ashvale_test",
    "version": "1.0.0",
    "kind": "game",
    "title": "Ashvale M8b Test",
    "sdk_api": "^4.0",
    "game": {
      "title": "Ashvale",
      "entry_world": "VALLEY.ZEN",
      "start_waypoint": "START"
    },
    "data": ["data/items.json", "data/rules.json"],
    "scripts": ["scripts/ai_hooks.luau"]
  })JSON");

  writeTextFile(gameDir / "data" / "items.json", R"JSON({
    "items": [
      {"id": "ashvale_test:silver_mark", "name": "Silver Mark"}
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "rules.json", R"JSON({
    "rules": {
      "id": "ashvale_test:rules",
      "combat_formula": {
        "mode": "action_rpg",
        "use_legacy_hit_scaling": false
      },
      "trade": {
        "currency_item": "ashvale_test:silver_mark"
      },
      "aivar_slots": {
        "attack_reason": 12,
        "tough_guy": 72,
        "inv_chapter": 50
      },
      "guild_ecology": {
        "human_separator": 20,
        "fire_immune_guilds": [105],
        "ice_immune_guilds": [106],
        "evil_guilds": [110],
        "guard_alarm_guilds": [3, 4],
        "predator_guilds": [101],
        "prey_guilds": [102],
        "flee_only_guilds": [103]
      },
      "routine_behavior": {
        "bed_scheme": "COT_LOW",
        "flee_overlay": "ASHVALE_FLEE.MDS",
        "sanctum_waypoint": "",
        "sanctum_item": "",
        "sanctum_freepoint": ""
      }
    }
  })JSON");

  writeTextFile(gameDir / "scripts" / "ai_hooks.luau", R"LUAU(
hooks.register("perception.assess", function(ctx)
  if ctx.perception == "B_ASSESSTHEFT" then
    world.transaction(function(tx)
      tx:set_flag("PERC_THEFT_INTERCEPTED", 1)
    end)
    return { handled = true }
  end
  return nil
end)

hooks.register("ai_state.enter", function(ctx)
  if ctx.state == "ZS_ATTACK" then
    world.transaction(function(tx)
      tx:set_flag("ENTERED_ATTACK", 1)
    end)
    return { handled = true }
  end
  return nil
end)

hooks.register("ai_state.exit", function(ctx)
  world.transaction(function(tx)
    tx:set_flag("EXITED_" .. ctx.state, 1)
  end)
end)

hooks.register("crime.report", function(ctx)
  if ctx.crime == 2 then
    return { cancel = true }
  end
  if ctx.crime == 3 then
    return { crime = 4 }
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

  // 1. Active game namespace & parsed M8b rules
  CHECK(reg.activeGameNamespace() == "ashvale_test");
  const auto& r = reg.rules();
  CHECK(r.trade.currencyItem == "ashvale_test:silver_mark");
  CHECK(!r.combatFormula.useLegacyHitScaling);
  CHECK(r.aivarSlots.attackReason == 12);
  CHECK(r.aivarSlots.toughGuy == 72);
  CHECK(r.aivarSlots.invChapter == 50);
  CHECK(r.guildEcology.hasConfig);
  CHECK(r.guildEcology.humanSeparator == 20);
  CHECK(r.routineBehavior.bedScheme == "COT_LOW");
  CHECK(r.routineBehavior.fleeOverlay == "ASHVALE_FLEE.MDS");
  CHECK(r.routineBehavior.sanctumWaypoint.empty());

  // 2. Monster ecology obeys standalone rules (NOT G2 Wolf=27 / Sheep=18)
  CHECK(modkit::RpgPerceptionRuntime::isMonsterPrey(101, 102, &r));
  CHECK(!modkit::RpgPerceptionRuntime::isMonsterPrey(27, 18, &r));
  CHECK(modkit::RpgPerceptionRuntime::isMonsterFleeOnly(103, &r));
  CHECK(!modkit::RpgPerceptionRuntime::isMonsterFleeOnly(18, &r));

  // 3. FastFlags & Luau AI hooks
  CHECK(host.hasPerceptionAssessHook());
  CHECK(host.hasAiStateEnterHook());
  CHECK(host.hasAiStateExitHook());
  CHECK(host.hasCrimeReportHook());

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero = world.addActor("PC_HERO", true);
  const auto guard = world.addActor("ASH_GUARD", false);

  {
    modkit::PerceptionAssessHookInput in;
    in.npc = guard;
    in.npcSymbol = "ASH_GUARD";
    in.other = hero;
    in.otherSymbol = "PC_HERO";
    in.perceptionName = "B_ASSESSTHEFT";
    const auto res = host.evaluatePerceptionAssess(world, in);
    CHECK(res.handled);
    CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "PERC_THEFT_INTERCEPTED") == 1);
  }
  {
    modkit::AiStateHookInput in;
    in.npc = guard;
    in.npcSymbol = "ASH_GUARD";
    in.other = hero;
    in.stateName = "ZS_ATTACK";
    const auto res = host.evaluateAiStateEnter(world, in);
    CHECK(res.handled);
    CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "ENTERED_ATTACK") == 1);
    host.evaluateAiStateExit(world, in);
    CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "EXITED_ZS_ATTACK") == 1);
  }
  {
    modkit::CrimeReportHookInput in;
    in.witness = guard;
    in.witnessSymbol = "ASH_GUARD";
    in.offender = hero;
    in.crime = 2;
    in.day = 1;
    const auto cancelRes = host.evaluateCrimeReport(world, in);
    CHECK(cancelRes.cancel);

    in.crime = 3;
    const auto overrideRes = host.evaluateCrimeReport(world, in);
    CHECK(!overrideRes.cancel);
    CHECK(overrideRes.crimeOverride.has_value() && *overrideRes.crimeOverride == 4);
  }

  fs::remove_all(tmpRoot, ec);
  }

} // namespace

int main() {
  testGuildEcologyAndAivarRules();
  if(gFailures > 0) {
    std::fprintf(stderr, "modkit_m8b_contract FAILED with %d failure(s)\n", gFailures);
    return 1;
    }
  std::cout << "[PASS] modkit_m8b_contract: guild ecology, aivar_slots, activeGameNamespace & Luau AI hooks\n";
  return 0;
  }
