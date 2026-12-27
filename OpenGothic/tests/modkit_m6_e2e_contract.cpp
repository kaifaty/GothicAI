// Phase M6e end-to-end regression contract (`gothic-modkit-m6e-contract` / `check-modkit-m6e`):
// 1. Verifies SDK v4.0.0 documentation consolidation: `sdk/v4/{llms.txt,gothic_sdk.d.luau,api.md,schemas/index.json}`
//    exist and cover all SDK v4 capabilities, `sdk/v1/` is retired, and active modding docs/skills point to `sdk/v4/`.
// 2. Builds a complete total-conversion + patch-mod package with zero C++/Python edits combining:
//    - Open-format audio (.wav PCM16) + M1 `content/sfx.d/sfx.json`
//    - Declarative system UI (`ui/themes.json`, `ui/hud.json`)
//    - Combat/trade rules (`data/rules.json`, `data/items.json`, `patches/balance.json` + provenance)
//    - NPC routines & activities (`data/activities.json`, `data/routines.json`, `data/npcs.json`)
//    - Sandboxed Luau logic (`scripts/main.luau`: combat.formula, trade.quote, routine.enter, Mod Hub panel/settings/hotkey, tx:play_sound/emit_fact)
//    - AI WorldPack lore (`ai/world.json`, `ai/places.json`, `ai/characters.json`, `ai/lore.json`)
// 3. Exercises the package end-to-end through `ContentRegistry`, `ModHost`, `RpgRoutineRuntime`,
//    transactional `ModHost::reloadData`, `ModHub` 4th tab `"provenance"`, and `Gothic` + `SoundDefinitions` (M1 audio overlay).

#include "commandline.h"
#include "game/definitions/sounddefinitions.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/modui.h"
#include "modkit/rpg_routines.h"
#include "modkit/worldadapter.h"
#include "resources.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <Tempest/Sound>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(!cond) {
    std::cerr << "FAIL [line " << line << "]: " << expr << "\n";
    ++gFailures;
    }
  }

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __LINE__)

std::string readText(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if(!in)
    return {};
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }

void writeText(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out) {
    std::cerr << "Failed to write " << p << "\n";
    std::exit(2);
    }
  out << content;
  }

void writeMinimalPcm16Wav(const fs::path& p) {
  fs::create_directories(p.parent_path());
  constexpr uint32_t sampleRate = 22050;
  constexpr uint16_t channels = 1;
  constexpr uint16_t bitsPerSample = 16;
  constexpr uint32_t numSamples = 512;
  const uint32_t dataBytes = numSamples * channels * (bitsPerSample / 8);
  const uint32_t riffSize = 36 + dataBytes;

  std::vector<uint8_t> buf;
  buf.reserve(44 + dataBytes);
  auto pushStr = [&](const char* s) {
    for(size_t i = 0; i < 4; ++i)
      buf.push_back(uint8_t(s[i]));
    };
  auto pushU16 = [&](uint16_t v) {
    buf.push_back(uint8_t(v & 0xFF));
    buf.push_back(uint8_t((v >> 8) & 0xFF));
    };
  auto pushU32 = [&](uint32_t v) {
    buf.push_back(uint8_t(v & 0xFF));
    buf.push_back(uint8_t((v >> 8) & 0xFF));
    buf.push_back(uint8_t((v >> 16) & 0xFF));
    buf.push_back(uint8_t((v >> 24) & 0xFF));
    };

  pushStr("RIFF");
  pushU32(riffSize);
  pushStr("WAVE");
  pushStr("fmt ");
  pushU32(16);
  pushU16(1); // PCM
  pushU16(channels);
  pushU32(sampleRate);
  pushU32(sampleRate * channels * (bitsPerSample / 8));
  pushU16(uint16_t(channels * (bitsPerSample / 8)));
  pushU16(bitsPerSample);
  pushStr("data");
  pushU32(dataBytes);
  for(uint32_t i = 0; i < numSamples; ++i) {
    const double phase = 2.0 * 3.14159265358979323846 * 440.0 * double(i) / double(sampleRate);
    const int16_t sample = int16_t(std::sin(phase) * 12000.0);
    pushU16(uint16_t(sample));
    }

  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out) {
    std::cerr << "Failed to write wav " << p << "\n";
    std::exit(2);
    }
  out.write(reinterpret_cast<const char*>(buf.data()), std::streamsize(buf.size()));
  }

void testSdkV3DocsAndRetirement() {
  const fs::path repo(MODKIT_REPO_ROOT);

  // 1. Retired sdk/v1/ must not exist; sdk/v4/ SSOT + llms.txt + schemas must exist.
  CHECK(!fs::exists(repo / "sdk" / "v1"));
  CHECK(fs::is_regular_file(repo / "sdk" / "v4" / "llms.txt"));
  CHECK(fs::is_regular_file(repo / "sdk" / "v4" / "api.md"));
  CHECK(fs::is_regular_file(repo / "sdk" / "v4" / "gothic_sdk.d.luau"));
  CHECK(fs::is_regular_file(repo / "sdk" / "v4" / "schemas" / "index.json"));
  CHECK(fs::is_regular_file(repo / "assets" / "engine-core" / "animations" / "humanoid_ue65.json"));

  const std::string llms = readText(repo / "sdk" / "v4" / "llms.txt");
  CHECK(!llms.empty());
  CHECK(llms.find("SDK v4.0.0") != std::string::npos);
  CHECK(llms.find("sdk/v4/schemas/index.json") != std::string::npos);
  CHECK(llms.find("patches/*.json") != std::string::npos);
  CHECK(llms.find("ui/*.json") != std::string::npos);
  CHECK(llms.find("ai/*.json") != std::string::npos);
  CHECK(llms.find("mod reload --data") != std::string::npos);
  CHECK(llms.find("mod reload --full") != std::string::npos);
  CHECK(llms.find("humanoid_ue65.json") != std::string::npos);
  CHECK(llms.find("Patches & Conflicts") != std::string::npos);
  CHECK(llms.find("sdk/v1/") == std::string::npos);

  // 2. Active docs and agent skills point to sdk/v4/, never sdk/v1/api-v1.md or SDK v1.4.
  for(const char* rel : {"docs/modding.md", "mods/AGENTS.md", ".agents/skills/modding/SKILL.md", "README.md", "CONTRIBUTING.md"}) {
    const std::string text = readText(repo / rel);
    CHECK(!text.empty());
    CHECK(text.find("sdk/v4/") != std::string::npos);
    CHECK(text.find("sdk/v1/api-v1.md") == std::string::npos);
    CHECK(text.find("SDK v1.4") == std::string::npos);
    }

  std::cout << "PASS: SDK v4.0 docs consolidation, llms.txt completeness, and sdk/v1 retirement\n";
  }

void testComprehensiveTotalConversionAndPatchMod(const fs::path& tmpRoot) {
  using namespace modkit;

  const fs::path gameDir = tmpRoot / "m6e_base_game";
  const fs::path modsDir = tmpRoot / "m6e_mods";
  const fs::path modDir  = modsDir / "crimson_dawn";
  fs::create_directories(gameDir);
  fs::create_directories(modDir);

  // Base standalone game package (`kind: "game"`).
  writeText(gameDir / "mod.json", R"({
    "id": "m6e_game",
    "version": "1.0.0",
    "kind": "game",
    "sdk_api": "^4.0",
    "title": "M6e Base Game",
    "game": {
      "title": "M6e Base Game",
      "entry_world": "M6E_TEST.ZEN",
      "start_waypoint": "START",
      "player_archetype": "m6e_game:hero",
      "ai_pack": "ai"
    },
    "data": ["data/worlds.json", "data/npcs.json", "data/items.json", "data/rules.json", "data/strings.json"],
    "ui": ["ui/hud.json"]
  })");
  writeText(gameDir / "data/worlds.json", R"({
    "worlds": [{ "id": "m6e_game:world_main", "zen": "M6E_TEST.ZEN", "name": "Test Valley", "start_point": [0, 0, 0] }]
  })");
  writeText(gameDir / "data/npcs.json", R"({
    "npcs": [{ "id": "m6e_game:hero", "name": "Hero", "level": 1 }]
  })");
  writeText(gameDir / "data/items.json", R"({
    "items": [
      { "id": "m6e_game:iron_blade", "name": "Iron Blade", "category": "weapon_1h", "base_value": 100, "damage": { "edge": 30, "blunt": 5 } }
    ]
  })");
  writeText(gameDir / "data/rules.json", R"({
    "rules": {
      "id": "m6e_game:rules",
      "trade_multiplier": 0.30,
      "combat_formula": { "mode": "action_rpg", "min_damage": 3 },
      "trade": { "buy_multiplier": 1.0, "sell_multiplier": 0.30 }
    }
  })");
  writeText(gameDir / "data/strings.json", R"({
    "strings": [{ "id": "m6e_game:greeting", "text": "Welcome to the valley." }]
  })");
  writeText(gameDir / "ui/hud.json", R"({
    "ui_screens": [{
      "id": "m6e_game:hud",
      "root": [{ "id": "hp_bar", "type": "bar", "bind": "hero.hp", "rect": { "x": 0.02, "y": 0.92, "w": 0.2, "h": 0.025, "coord_mode": "normalized" } }]
    }]
  })");

  // Comprehensive overhaul/patch mod touching ALL 6 domains (audio/SFX, UI, rules/patches, routines/activities, Luau, AI lore).
  writeText(modDir / "mod.json", R"({
    "id": "crimson_dawn",
    "version": "1.0.0",
    "kind": "mod",
    "sdk_api": "^4.0",
    "title": "Crimson Dawn Overhaul",
    "description": "End-to-end M6e overhaul touching SFX, UI, rules, routines, Luau and AI WorldPack.",
    "author": "M6eContract",
    "state_schema": 1,
    "load_after": ["m6e_game"],
    "data": ["data/items.json", "data/npcs.json", "data/activities.json", "data/routines.json", "data/strings.json"],
    "ui": ["ui/themes.json", "ui/hud.json"],
    "patches": ["patches/balance.json"],
    "scripts": ["scripts/main.luau"]
  })");
  writeMinimalPcm16Wav(modDir / "content/sounds/crimson_bell.wav");
  writeText(modDir / "content/sfx.d/sfx.json", R"({
    "sfx": [
      { "name": "CRIMSON_BELL", "file": "crimson_bell.wav", "vol": 110 }
    ]
  })");
  writeText(modDir / "data/items.json", R"({
    "items": [
      { "id": "crimson_dawn:dawn_elixir", "name": "Dawn Elixir", "category": "potion", "base_value": 75, "stackable": true }
    ]
  })");
  writeText(modDir / "data/npcs.json", R"({
    "npcs": [
      { "id": "crimson_dawn:gate_warden", "name": "Gate Warden", "level": 8 }
    ]
  })");
  writeText(modDir / "data/activities.json", R"({
    "activities": [
      { "id": "crimson_dawn:watch_gate", "kind": "point", "approach": "waypoint", "walk_mode": 1, "enter_animation": "T_STAND_2_GUARD", "timer_seconds": 25 }
    ]
  })");
  writeText(modDir / "data/routines.json", R"({
    "routines": [
      {
        "id": "crimson_dawn:warden_schedule",
        "npc_id": "crimson_dawn:gate_warden",
        "rows": [
          { "start_hour": 6,  "start_minute": 0, "end_hour": 22, "end_minute": 0, "state_id": "crimson_dawn:watch_gate", "waypoint": "WP_GATE" },
          { "start_hour": 22, "start_minute": 0, "end_hour": 6,  "end_minute": 0, "state_id": "crimson_dawn:watch_gate", "waypoint": "WP_BARRACKS" }
        ]
      }
    ]
  })");
  writeText(modDir / "data/strings.json", R"({
    "strings": [{ "id": "crimson_dawn:banner", "text": "Crimson Dawn Active" }]
  })");
  writeText(modDir / "ui/themes.json", R"({
    "ui_themes": [
      { "id": "crimson_dawn:theme", "font_normal": "FONT_OLD_10_WHITE.TGA", "accent_color": "#C94A38", "text_color": "#F2E6D8" }
    ]
  })");
  writeText(modDir / "ui/hud.json", R"({
    "ui_screens": [
      {
        "id": "crimson_dawn:hud_overlay",
        "theme_id": "crimson_dawn:theme",
        "root": [
          { "id": "hp_bar", "type": "bar", "bind": "hero.hp", "rect": { "x": 0.02, "y": 0.93, "w": 0.24, "h": 0.024, "coord_mode": "normalized" } }
        ]
      }
    ]
  })");
  writeText(modDir / "patches/balance.json", R"({
    "patches": [
      {
        "domain": "rules",
        "target": "rules",
        "op": "merge",
        "set": { "trade": { "sell_multiplier": 0.55 }, "combat_formula": { "min_damage": 7 } }
      },
      {
        "domain": "items",
        "target": "m6e_game:iron_blade",
        "op": "merge",
        "set": { "base_value": 160, "damage": { "edge": 42 } }
      },
      {
        "domain": "ui_screens",
        "target": "m6e_game:hud",
        "op": "merge",
        "set": { "theme_id": "crimson_dawn:theme" }
      }
    ]
  })");
  writeText(modDir / "scripts/main.luau", R"(-- Crimson Dawn E2E Luau script
ui.register_panel({
  id = "crimson_dawn:overview",
  title = "Crimson Dawn",
  description = "Tracks overhaul combat bonus and sounds.",
  category = "Overhaul",
  icon_item = "crimson_dawn:dawn_elixir",
})

ui.register_setting({
  id = "bonus_damage",
  label = "Dawn Bonus Damage",
  kind = "slider",
  default = 5,
  min = 0,
  max = 20,
  step = 1,
})

ui.register_hotkey({
  id = "open_overview",
  label = "Open Crimson Dawn",
  default_key = "F7",
  panel_id = "crimson_dawn:overview",
})

hooks.register("combat.formula", function(ctx)
  local bonus = ui.get_setting("bonus_damage") or 5
  return { damage = (ctx.damage or 10) + bonus, critical = false }
end)

hooks.register("trade.quote", function(ctx)
  return math.floor((ctx.current_price or 0) * 1.1)
end)

hooks.register("routine.enter", "crimson_dawn:watch_gate", function(ctx)
  world.transaction(function(tx)
    tx:set_state("gate_watches", (state.get("gate_watches") or 0) + 1)
    tx:play_sound("CRIMSON_BELL")
    tx:emit_fact("crimson_dawn:warden_on_duty", "The Gate Warden began his watch.")
  end)
  return true
end)

events.on("modkit:open_panel", function(p)
  if p.panel_id ~= "crimson_dawn:overview" then return end
  world.transaction(function(tx)
    tx:show_panel({
      id = "crimson_dawn:overview",
      title = "Crimson Dawn",
      subtitle = query.string("crimson_dawn:banner") or "SDK v4.0",
      width = 620,
      height = 380,
      body = {
        { type = "kv", label = "Watches", value = tostring(state.get("gate_watches") or 0), tone = "accent" },
      },
      actions = { { id = "close", label = "Close" } },
    })
  end)
end)
)");
  writeText(modDir / "ai/world.json", R"({
    "id": "crimson_dawn",
    "game_id": "m6e_game",
    "title": "Crimson Dawn Valley",
    "setting_en": "A mist-shrouded valley where wardens guard the northern pass.",
    "setting_ru": "Туманная долина, где стражи охраняют северный перевал.",
    "is_gothic_default": false
  })");
  writeText(modDir / "ai/places.json", R"({
    "places": [
      { "id": "WP_GATE", "name": "Northern Gate", "description": "Iron-bound pass guarded at dawn." }
    ]
  })");
  writeText(modDir / "ai/characters.json", R"({
    "version": 1,
    "cards": {
      "crimson_dawn:gate_warden": {
        "name": "Gate Warden",
        "role": "Watchman of the Northern Gate",
        "personality": "Vigilant and terse."
      }
    }
  })");
  writeText(modDir / "ai/lore.json", R"({
    "version": 1,
    "world": "crimson_dawn",
    "world_facts": [{ "text": "The Crimson Dawn bell tolls at every shift change." }]
  })");

  // 1. Validate AI WorldPack JSON files parse cleanly.
  for(const char* f : {"ai/world.json", "ai/places.json", "ai/characters.json", "ai/lore.json"}) {
    const std::string raw = readText(modDir / f);
    rapidjson::Document d;
    d.Parse(raw.data(), raw.size());
    CHECK(!d.HasParseError() && d.IsObject());
    }

  // 2. Load base game + overhaul mod in ContentRegistry & ModHost and verify all domains + patches + UI + provenance.
  ContentRegistry registry;
  ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(gameDir, modsDir, registry, warnings, err));
  if(!err.empty())
    std::cerr << "ModHost loadStandaloneGame error: " << err << "\n";

  const auto* blade = registry.findItem("m6e_game:iron_blade");
  CHECK(blade != nullptr);
  if(blade) {
    CHECK(blade->record.value == 160);
    CHECK(blade->record.damage[2] == 42);
    }
  CHECK(registry.findItem("crimson_dawn:dawn_elixir") != nullptr);
  CHECK(std::fabs(registry.rules().trade.sellMultiplier - 0.55f) < 1e-4f);
  CHECK(registry.rules().combatFormula.minDamage == 7);
  CHECK(registry.findUiTheme("crimson_dawn:theme") != nullptr);
  CHECK(registry.findUiScreen("crimson_dawn:hud_overlay") != nullptr);
  const auto* hud = registry.findUiScreen("m6e_game:hud");
  CHECK(hud != nullptr && hud->themeId == "crimson_dawn:theme");
  CHECK(registry.findActivity("crimson_dawn:watch_gate") != nullptr);
  CHECK(registry.findRoutine("crimson_dawn:warden_schedule") != nullptr);
  CHECK(registry.patchHistory().size() >= 2u);

  // 3. Load RpgRoutineRuntime from registry and verify declarative activity/routine resolution.
  RpgRoutineRuntime routineRt;
  routineRt.rebuild(&registry, {}, true);
  const ScriptFn actInitFn = routineRt.findStateInit("crimson_dawn:watch_gate");
  CHECK(actInitFn.isValid());
  const auto* actState = routineRt.findStateByPhase(actInitFn);
  CHECK(actState != nullptr && actState->def.timerSeconds == 25);
  const ScriptFn rtnFn = routineRt.findRoutineId("crimson_dawn:warden_schedule");
  CHECK(rtnFn.isValid() && routineRt.hasRoutine(rtnFn));

  // 4. Exercise ModHost runtime: hooks (combat.formula, trade.quote, routine.enter), Mod Hub provenance, & reloadData.
  HeadlessWorldAdapter world(registry);
  const EntityId heroEnt   = world.addActor("HERO", true);
  const EntityId wardenEnt = world.addActor("CRIMSON_DAWN:GATE_WARDEN", false);

  // 4a. Combat formula hook (read-only <= 0.25 ms).
  CombatFormulaInput cfIn{};
  cfIn.attacker = heroEnt;
  cfIn.victim = wardenEnt;
  cfIn.defaultDamage = 20;
  const auto cfOut = host.evaluateCombatFormula(world, cfIn);
  CHECK(cfOut.handled && cfOut.damage == 25);

  // 4b. Trade quote hook (read-only <= 0.25 ms).
  const int32_t quoted = host.evaluateTradeQuote(world, heroEnt, wardenEnt, ItemUid{1}, 100, true);
  CHECK(quoted == 110);

  // 4c. Routine enter hook -> atomic transaction sets state, plays SFX, emits AI fact.
  RoutineLifecycleHookInput rIn{};
  rIn.entity = wardenEnt;
  rIn.stateId = "crimson_dawn:watch_gate";
  rIn.npcSymbol = "crimson_dawn:gate_warden";
  const auto rOut = host.evaluateRoutineEnter(world, rIn);
  CHECK(!rOut.cancel);
  const auto watchesVal = host.stateStore().get("crimson_dawn", "gate_watches");
  CHECK(watchesVal.has_value() && std::holds_alternative<int64_t>(*watchesVal) && std::get<int64_t>(*watchesVal) == 1);
  CHECK(host.stateStore().hasFact("crimson_dawn:warden_on_duty"));

  // 4d. Mod Hub 4th tab "provenance" shows the mod's patch edits within node budget.
  host.openModHub(world);
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("provenance"));
  CHECK(world.activePanel().has_value() && world.activePanel()->id == "gothic:mod_hub");
  CHECK(!world.activePanel()->body.empty());

  // 4e. Live transactional `reloadData` (`mod reload --data`) updates patch & preserves runtimeId + ModState!
  const uint32_t oldBladeRuntimeId = blade ? blade->runtimeId : 0u;
  writeText(modDir / "patches/balance.json", R"({
    "patches": [
      {
        "domain": "rules",
        "target": "rules",
        "op": "merge",
        "set": { "trade": { "sell_multiplier": 0.65 }, "combat_formula": { "min_damage": 9 } }
      },
      {
        "domain": "items",
        "target": "m6e_game:iron_blade",
        "op": "merge",
        "set": { "base_value": 195, "damage": { "edge": 48 } }
      }
    ]
  })");
  std::vector<std::string> reloadWarnings;
  std::string reloadReport;
  bool requiresFull = false;
  CHECK(host.reloadData(registry, modsDir, reloadWarnings, reloadReport, &requiresFull));
  CHECK(!requiresFull);
  const auto* bladeAfter = registry.findItem("m6e_game:iron_blade");
  CHECK(bladeAfter != nullptr);
  if(bladeAfter) {
    CHECK(bladeAfter->runtimeId == oldBladeRuntimeId);
    CHECK(bladeAfter->record.value == 195);
    CHECK(bladeAfter->record.damage[2] == 48);
    }
  CHECK(std::fabs(registry.rules().trade.sellMultiplier - 0.65f) < 1e-4f);
  CHECK(registry.rules().combatFormula.minDamage == 9);
  const auto watchesAfter = host.stateStore().get("crimson_dawn", "gate_watches");
  CHECK(watchesAfter.has_value() && std::holds_alternative<int64_t>(*watchesAfter) && std::get<int64_t>(*watchesAfter) == 1);

  // 5. Exercise M1 audio/SFX overlay through live Gothic + SoundDefinitions (zero Gothic II files).
  {
    const fs::path engineCore = fs::path(MODKIT_REPO_ROOT) / "assets" / "engine-core";
    std::string arg0 = "gothic-modkit-m6e-contract";
    std::string arg1 = "--game";
    std::string arg2 = gameDir.string();
    std::string arg3 = "--mods";
    std::string arg4 = modsDir.string();
    std::string arg5 = "--engine-core";
    std::string arg6 = engineCore.string();
    std::string arg7 = "-nomenu";
    std::string arg8 = "-nointro";
    const char* argv[] = {
      arg0.c_str(), arg1.c_str(), arg2.c_str(), arg3.c_str(), arg4.c_str(),
      arg5.c_str(), arg6.c_str(), arg7.c_str(), arg8.c_str(),
      };
    CommandLine cmd(int(std::size(argv)), argv);
    CHECK(cmd.isStandaloneGame());
    Resources resources;
    Gothic gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());
    const auto& bellSfx = Gothic::sfx()["CRIMSON_BELL"];
    CHECK(bellSfx.file == "crimson_bell.wav");
    CHECK(bellSfx.vol == 110);
    const auto wavBuf = Resources::loadSoundBuffer("crimson_bell.wav");
    CHECK(!wavBuf.isEmpty());
  }

  std::cout << "PASS: Comprehensive M6e total-conversion + patch mod (SFX/WAV, UI, rules/patches, routines/activities, Luau, AI lore, reloadData)\n";
  }

} // namespace

int main() {
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_m6e_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    testSdkV3DocsAndRetirement();
    testComprehensiveTotalConversionAndPatchMod(tmpRoot);
    }
  catch(const std::exception& ex) {
    std::cerr << "UNHANDLED EXCEPTION: " << ex.what() << "\n";
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(gFailures != 0) {
    std::cerr << "gothic-modkit-m6e-contract: " << gFailures << " failure(s)\n";
    return 1;
    }
  std::cout << "ALL PHASE M6E E2E & DOCS CONTRACT CHECKS PASSED\n";
  return 0;
  }
