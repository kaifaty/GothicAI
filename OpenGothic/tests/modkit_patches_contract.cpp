// Phase M2 universal patches/*.json & base_gothic contract (`gothic-modkit-patches-contract`):
//   Part A (always runs, 0 Gothic II files):
//     - "gothic:*" <-> "base_gothic:*" canonical aliasing across ContentRegistry & ModStateStore reputation
//     - All 17 Data Stage domains + singleton rules patched via patches/*.json
//       (ops: merge, set, remove, array_add, array_remove, disable; dot & bracket nested paths)
//     - Derived ItemArchetype damage_total / damage_type recalculation on damage edits
//     - Deterministic patchProvenance + conflict warnings + ModHost::buildModHubPanel() exposure
//     - "remove" vs "disable" & freeze() cross-reference validation
//     - compareSaveMods root migration ("gothic" -> "base_gothic") tolerance
//   Part B (`--g2 <g2_or_base_dir>` or `--g2-only <dir>`):
//     - base_gothic single-copy package (<base>/{mod.json, data/, content/}, 0 symlinks) mounted at pos 0
//     - OPENGOTHIC_CONTENT preserves highest user override precedence in Resources::contentDirs()
//     - Live GameSession("NEWWORLD.ZEN") G2 runtime patch readback (0 C++ edits):
//         * base_gothic:itmw_1h_sld_sword damage + value
//         * Stock merchant trades (B_GIVETRADEINV_MATTEO via dialog/story fn & Bosper via settleNpcInventory)
//           + patched item price
//         * Wolf death trophy (trophies) via giveDeathTrophies
//         * Starting chest placement (placements in Interactive: pos/yaw, locked, key_item, pick_lock_combo, loot, disabled)
//         * Localization string (ou + svm) patched while preserving original .WAV playback cue
//         * Multi-mod conflict provenance visible in ModHost::buildModHubPanel()
//     - current saves with modded item and NPC records
//       + removed/disabled item archive alignment check


#include "commandline.h"
#include "gamemusic.h"
#include "game/gamesession.h"
#include "game/constants.h"
#include "game/gamerules.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "game/inventory.h"
#include "game/rpgvocabulary.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modhost.h"
#include "modkit/modstate.h"
#include "modkit/modui.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "utils/utf8.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worlddata.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void expect(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

void setEnvVar(const char* name, const char* value) {
#if defined(_WIN32)
  _putenv_s(name, value ? value : "");
#else
  if(value != nullptr)
    setenv(name, value, 1);
  else
    unsetenv(name);
#endif
  }

void writeTextFile(const fs::path& path, std::string_view text) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

void testCanonicalAliasingAndSaveCompare() {
  modkit::ContentRegistry reg;
  reg.registerStockBase();

  ItemRecord swordRec{};
  swordRec.name      = "Rough Sword";
  swordRec.main_flag = int32_t(ITM_CAT_NF);
  swordRec.flags     = ItemFlag::SWORD;
  swordRec.value     = 40;
  swordRec.damage[DamageType::EDGE] = 25;
  swordRec.damage_total = 25;
  swordRec.damage_type  = 1 << DamageType::EDGE;

  ItemRecord goldRec{};
  goldRec.name      = "Gold";
  goldRec.main_flag = int32_t(ITM_CAT_NONE);
  goldRec.value     = 1;

  modkit::NpcArchetypeDef bosper{};
  bosper.id    = "base_gothic:vlk_413_bosper";
  bosper.name  = "Bosper";
  bosper.guild = 1;

  modkit::SpellDef bolt{};
  bolt.id       = "base_gothic:spl_firebolt";
  bolt.name     = "Firebolt";
  bolt.costMana = 5;

  std::string err;
  CHECK(reg.registerStockItem("base_gothic:itmw_1h_sld_sword", 6782u, swordRec, err));
  CHECK(reg.registerStockItem("base_gothic:itmi_gold", 10u, goldRec, err));
  CHECK(reg.registerStockNpc("base_gothic:vlk_413_bosper", 413u, bosper, err));
  CHECK(reg.registerStockSpell("base_gothic:spl_firebolt", 5, bolt, err));

  // Cross-reference using legacy "gothic:*" aliases must resolve against "base_gothic:*" stock records.
  CHECK(reg.loadDataJson("alias_mod", R"({
  "recipes": [
    {
      "id": "alias_mod:forged_sword",
      "title": "Reforged Sword",
      "station_scheme": "BSANVIL",
      "requires_tool": "gothic:itmw_1h_sld_sword",
      "ingredients": [{ "item": "gothic:itmi_gold", "count": 2 }],
      "outputs": [{ "item": "gothic:itmw_1h_sld_sword", "count": 1 }]
    }
  ],
  "trades": [
    {
      "id": "alias_mod:bosper_extra",
      "trader_id": "gothic:vlk_413_bosper",
      "batches": [
        { "id": "b0", "grants": [{ "item_id": "gothic:itmi_gold", "amount": 5 }] }
      ]
    }
  ],
  "trophies": [
    {
      "id": "alias_mod:bosper_trophy",
      "target": "gothic:vlk_413_bosper",
      "talent": "0",
      "grants": [{ "item_id": "gothic:itmi_gold", "amount": 1, "chance": 1.0 }]
    }
  ]
})", err));
  CHECK(err.empty());
  CHECK(reg.freeze(err));

  CHECK(reg.findItem("gothic:itmw_1h_sld_sword") == reg.findItem("base_gothic:itmw_1h_sld_sword"));
  CHECK(reg.runtimeIdOfItem("gothic:itmi_gold") == std::optional<uint32_t>(10u));
  CHECK(reg.findNpc("gothic:vlk_413_bosper") == reg.findNpc("base_gothic:vlk_413_bosper"));
  CHECK(reg.findSpell("gothic:spl_firebolt") == reg.findSpell("base_gothic:spl_firebolt"));
  CHECK(reg.findFaction("gothic:blacksmiths") == reg.findFaction("base_gothic:blacksmiths"));

  // ModStateStore faction reputation aliasing
  modkit::ModStateStore state;
  CHECK(modkit::ModStateStore::normalizeFactionKey("gothic:blacksmiths") == "base_gothic:blacksmiths");
  CHECK(state.modifyReputation("gothic:blacksmiths", 15) == 15);
  CHECK(state.reputation("base_gothic:blacksmiths") == 15);
  CHECK(state.modifyReputation("base_gothic:blacksmiths", 5) == 20);
  CHECK(state.reputation("gothic:blacksmiths") == 20);
  CHECK(state.reputations().size() == 1u);

  modkit::ModStateStore restored;
  CHECK(restored.deserializeReputationJson(R"({"gothic:blacksmiths":12,"base_gothic:blacksmiths":8})", err));
  CHECK(restored.reputation("base_gothic:blacksmiths") == 20);
  CHECK(restored.reputation("gothic:blacksmiths") == 20);

  // compareSaveMods root migration ("gothic" -> "base_gothic")
  std::vector<modkit::SavedModEntry> savedMods = {
    {"gothic", "1.0.0", 1u},
    {"alias_mod", "1.0.0", 1u},
    };
  std::vector<modkit::ModManifest> activeMods;
  {
    modkit::ModManifest rootM;
    rootM.id = "base_gothic";
    rootM.version = "1.0.0";
    rootM.stateSchema = 1u;
    rootM.kind = modkit::ModKind::Game;
    activeMods.push_back(rootM);
    modkit::ModManifest addonM;
    addonM.id = "alias_mod";
    addonM.version = "1.0.0";
    addonM.stateSchema = 1u;
    activeMods.push_back(addonM);
  }
  const auto diff = modkit::compareSaveMods(savedMods, activeMods);
  CHECK(!diff.hasWarning());

  std::cout << "PASS: Canonical aliasing (gothic:* <-> base_gothic:*), ModStateStore reputation, and compareSaveMods root migration\n";
  }

void testAll17DomainsPatchesAndModHub(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path root       = tmpRoot / "synthetic_17_domains";
  const fs::path gameDir    = root / "game";
  const fs::path modsDir    = root / "mods";
  const fs::path modADir    = modsDir / "patch_mod_a";
  const fs::path modBDir    = modsDir / "patch_mod_b";
  const fs::path engineCore = repoRoot / "assets" / "engine-core";

  fs::remove_all(root);
  fs::create_directories(gameDir / "data");
  fs::create_directories(gameDir / "content" / "worlds" / "MEADOW");

  writeTextFile(gameDir / "mod.json", R"({
  "id": "base_gothic",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Synthetic Base Gothic",
  "game": { "entry_world": "MEADOW.ZEN", "start_waypoint": "START", "rules": "data/rules.json" },
  "data": [
    "data/items.json", "data/recipes.json", "data/quests.json", "data/dialogs.json",
    "data/factions.json", "data/worlds.json", "data/npcs.json", "data/mobs.json",
    "data/spells.json", "data/statuses.json", "data/rules.json",
    "data/trades.json", "data/trophies.json", "data/placements.json",
    "data/routines.json", "data/activities.json", "data/strings.json"
  ]
})");

  writeTextFile(gameDir / "data" / "items.json", R"({
  "items": [
    {
      "id": "base_gothic:itmw_1h_sld_sword",
      "runtime_id": 6782,
      "name": "Rough Sword",
      "description": "Stock sword",
      "category": "weapon_1h",
      "base_value": 40,
      "damage": { "edge": 25 },
      "ai_tags": ["melee", "steel"]
    },
    {
      "id": "base_gothic:itmi_gold",
      "runtime_id": 10,
      "name": "Gold",
      "category": "misc",
      "base_value": 1
    },
    {
      "id": "base_gothic:itmi_unused_scrap",
      "runtime_id": 11,
      "name": "Unused Scrap",
      "category": "misc",
      "base_value": 2
    },
    {
      "id": "base_gothic:itmi_disabled_relic",
      "runtime_id": 12,
      "name": "Disabled Relic",
      "category": "misc",
      "base_value": 50
    }
  ]
})");
  writeTextFile(gameDir / "data" / "recipes.json", R"({
  "recipes": [
    {
      "id": "base_gothic:rec_sword",
      "title": "Forge Sword",
      "station_scheme": "BSANVIL",
      "ingredients": [{ "item": "base_gothic:itmi_gold", "count": 2 }],
      "outputs": [{ "item": "base_gothic:itmw_1h_sld_sword", "count": 1 }]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "quests.json", R"({
  "quests": [
    {
      "id": "base_gothic:q_smith",
      "title": "Smith Apprentice",
      "summary": "Initial summary",
      "ai_tags": ["craft"]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "dialogs.json", R"({
  "dialogs": [
    {
      "id": "base_gothic:dlg_matteo",
      "npc": "VLK_416_MATTEO",
      "title": "Trade",
      "nr": 5,
      "important": false,
      "lines": [{ "speaker": "npc", "text": "Stock line" }]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "factions.json", R"({
  "factions": [
    { "id": "base_gothic:blacksmiths", "name": "Smiths", "description": "Original smiths" }
  ]
})");
  writeTextFile(gameDir / "data" / "worlds.json", R"({
  "worlds": [
    {
      "id": "base_gothic:meadow",
      "world_file": "MEADOW.ZEN",
      "start_waypoint": "START",
      "weather": "clear",
      "start_point": [0, 0, 0]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "npcs.json", R"({
  "npcs": [
    {
      "id": "base_gothic:vlk_416_matteo",
      "runtime_id": 11969,
      "name": "Matteo",
      "level": 10,
      "attrs": { "str": 25 },
      "ai_tags": ["merchant"]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "mobs.json", R"({
  "mobs": [
    {
      "id": "base_gothic:chest_big",
      "name": "Big Chest",
      "scheme": "CHESTBIG",
      "locked": false
    }
  ]
})");
  writeTextFile(gameDir / "data" / "spells.json", R"({
  "spells": [
    {
      "id": "base_gothic:spl_firebolt",
      "runtime_id": 5,
      "name": "Firebolt",
      "cost_mana": 5,
      "damage": 25
    }
  ]
})");
  writeTextFile(gameDir / "data" / "statuses.json", R"({
  "statuses": [
    {
      "id": "base_gothic:st_burn",
      "name": "Burning",
      "duration_ms": 3000,
      "tags": ["debuff", "fire"]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "rules.json", R"({
  "rules": {
    "id": "base_gothic:rules",
    "xp_base": 500,
    "combat": { "parry": true }
  }
})");
  writeTextFile(gameDir / "data" / "trades.json", R"({
  "trades": [
    {
      "id": "base_gothic:trade_matteo",
      "trader_id": "base_gothic:vlk_416_matteo",
      "batches": [
        { "id": "batch_0", "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 10 }] }
      ]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "trophies.json", R"({
  "trophies": [
    {
      "id": "base_gothic:trophy_wolf",
      "target": "species:id_wolf",
      "talent": "0",
      "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 2, "chance": 1.0 }]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "placements.json", R"({
  "placements": [
    {
      "id": "base_gothic:chest_0",
      "world_id": "base_gothic:meadow",
      "kind": "mob",
      "placement_key": "NEWWORLD.ZEN/fixture/chest_0",
      "pos": [10, 20, 30],
      "yaw": 0,
      "locked": false,
      "loot": [{ "item_id": "base_gothic:itmi_gold", "count": 5 }]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "routines.json", R"({
  "routines": [
    {
      "id": "base_gothic:rtn_matteo",
      "npc_id": "base_gothic:vlk_416_matteo",
      "rows": [{ "start_hour": 8, "start_minute": 0, "end_hour": 20, "end_minute": 0, "state_id": "ZS_STAND_GUARDS", "waypoint": "WP_OLD" }]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "activities.json", R"({
  "activities": [
    {
      "id": "base_gothic:act_smith",
      "kind": "mob",
      "scheme": "BSANVIL",
      "timer_seconds": 10,
      "gestures": ["G1"]
    }
  ]
})");
  writeTextFile(gameDir / "data" / "strings.json", R"({
  "strings": [
    {
      "id": "base_gothic:ou_greet",
      "category": "ou",
      "audio": "SVM_1_MILGreetings.WAV",
      "text": { "default": "For the King!", "ru": "За короля!" }
    }
  ]
})");

  // Mod A patches all 17 domains + exercises all 6 patch ops (merge, set, remove, array_add, array_remove, disable)
  writeTextFile(modADir / "mod.json", R"({
  "id": "patch_mod_a",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "patches": ["patches/all_domains.json"]
})");
  writeTextFile(modADir / "patches" / "all_domains.json", R"({
  "patches": [
    { "domain": "items", "target": "gothic:itmw_1h_sld_sword", "op": "merge", "set": { "damage": { "edge": 55, "fire": 15 }, "base_value": 250 } },
    { "domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "set", "field": "description", "value": "Tempered Sword" },
    { "domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "array_add", "field": "ai_tags", "value": "enchanted" },
    { "domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "array_remove", "field": "ai_tags", "value": "steel" },
    { "domain": "items", "target": "base_gothic:itmi_unused_scrap", "op": "remove" },
    { "domain": "items", "target": "base_gothic:itmi_disabled_relic", "op": "disable" },

    { "domain": "recipes", "target": "base_gothic:rec_sword", "op": "merge", "field": "title", "value": "Master Sword" },
    { "domain": "quests", "target": "base_gothic:q_smith", "op": "array_add", "field": "ai_tags", "value": "urgent" },
    { "domain": "dialogs", "target": "base_gothic:dlg_matteo", "op": "set", "field": "lines[0].text", "value": "Patched dialog" },
    { "domain": "factions", "target": "gothic:blacksmiths", "op": "merge", "field": "name", "value": "Master Smiths" },
    { "domain": "worlds", "target": "base_gothic:meadow", "op": "merge", "set": { "weather": "rain", "start_point.x": 42.5 } },
    { "domain": "npcs", "target": "base_gothic:vlk_416_matteo", "op": "merge", "set": { "level": 18, "attrs.str": 65 } },
    { "domain": "mobs", "target": "base_gothic:chest_big", "op": "merge", "set": { "name": "Reinforced Chest", "locked": true } },
    { "domain": "spells", "target": "base_gothic:spl_firebolt", "op": "merge", "set": { "cost_mana": 8, "damage": 45 } },
    { "domain": "statuses", "target": "base_gothic:st_burn", "op": "merge", "field": "duration_ms", "value": 6000 },
    { "domain": "rules", "target": "rules", "op": "merge", "set": { "xp_base": 750, "combat.parry": false } },
    { "domain": "trades", "target": "base_gothic:trade_matteo", "op": "merge", "field": "batches[0].grants[0].amount", "value": 33 },
    { "domain": "trophies", "target": "base_gothic:trophy_wolf", "op": "array_add", "field": "grants", "value": { "item_id": "base_gothic:itmw_1h_sld_sword", "amount": 1, "chance": 1.0 } },
    { "domain": "placements", "target": "base_gothic:chest_0", "op": "merge", "set": { "pos.x": 123.0, "yaw": 90.0, "locked": true, "key_item": "base_gothic:itmi_gold", "pick_lock_combo": "LRRL" } },
    { "domain": "routines", "target": "base_gothic:rtn_matteo", "op": "merge", "field": "rows[0].waypoint", "value": "WP_MARKET" },
    { "domain": "activities", "target": "base_gothic:act_smith", "op": "array_add", "field": "gestures", "value": "G2" },
    { "domain": "strings", "target": "base_gothic:ou_greet", "op": "merge", "field": "text.ru", "value": "За Инноса и Короля!" }
  ]
})");

  // Mod B depends on Mod A and intentionally conflicts on sword edge damage
  writeTextFile(modBDir / "mod.json", R"({
  "id": "patch_mod_b",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["patch_mod_a"],
  "patches": ["patches/conflict.json"]
})");
  writeTextFile(modBDir / "patches" / "conflict.json", R"({
  "patches": [
    { "domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "merge", "field": "damage.edge", "value": 85 }
  ]
})");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  const bool loaded17 = host.loadGamePackage(gameDir, modsDir, reg, false, warnings, err);
  if(!loaded17)
    std::fprintf(stderr, "loadGamePackage error: %s\n", err.c_str());
  CHECK(loaded17);
  CHECK(err.empty());
  CHECK(host.activeGameId() == "base_gothic");
  CHECK(host.manifests().size() == 3u && host.manifests()[0].id == "base_gothic");

  // Verify derived damage_total (85 + 15 = 100) + damage_type (EDGE | FIRE)
  const auto* sword = reg.findItem("base_gothic:itmw_1h_sld_sword");
  CHECK(sword != nullptr);
  if(sword != nullptr) {
    CHECK(sword->record.damage[DamageType::EDGE] == 85);
    CHECK(sword->record.damage[DamageType::FIRE] == 15);
    CHECK(sword->record.damage_total == 100);
    CHECK(sword->record.damage_type == ((1 << DamageType::EDGE) | (1 << DamageType::FIRE)));
    CHECK(sword->record.value == 250);
    CHECK(sword->record.description == "Tempered Sword");
    CHECK(sword->aiTags == (std::vector<std::string>{"melee", "enchanted"}));
    }

  // Verify remove vs disable
  CHECK(reg.findItem("base_gothic:itmi_unused_scrap") == nullptr);
  const auto* disRelic = reg.findItem("base_gothic:itmi_disabled_relic");
  CHECK(disRelic != nullptr && disRelic->disabled && disRelic->runtimeId == 12u);

  // Verify all other domains patched
  CHECK(reg.findRecipe("base_gothic:rec_sword")->title == "Master Sword");
  CHECK(reg.findQuest("base_gothic:q_smith")->aiTags == (std::vector<std::string>{"craft", "urgent"}));
  CHECK(reg.findDialog("base_gothic:dlg_matteo")->lines[0].text == "Patched dialog");
  CHECK(reg.findFaction("base_gothic:blacksmiths")->name == "Master Smiths");
  CHECK(reg.findWorld("base_gothic:meadow")->weather == "rain");
  CHECK(std::fabs(reg.findWorld("base_gothic:meadow")->startPoint->x - 42.5f) < 1e-3f);
  CHECK(reg.findNpc("base_gothic:vlk_416_matteo")->level == 18);
  CHECK(reg.findNpc("base_gothic:vlk_416_matteo")->attrs.at("str") == 65);
  CHECK(reg.findMob("base_gothic:chest_big")->locked);
  CHECK(reg.findSpell("base_gothic:spl_firebolt")->costMana == 8);
  CHECK(reg.findSpell("base_gothic:spl_firebolt")->damage == 45);
  CHECK(reg.findStatusEffect("base_gothic:st_burn")->spec.durationMs == 6000u);
  CHECK(reg.rules().xpBase == 750 && !reg.rules().combat.parry);
  CHECK(reg.findTrade("base_gothic:trade_matteo")->batches[0].grants[0].amount == 33u);
  CHECK(reg.findTrophy("base_gothic:trophy_wolf")->grants.size() == 2u);
  {
    const auto* pl = reg.findPlacement("base_gothic:chest_0");
    CHECK(pl != nullptr && pl->pos.has_value() && std::fabs(pl->pos->x - 123.0f) < 1e-3f);
    CHECK(pl != nullptr && std::fabs(pl->yaw - 90.0f) < 1e-3f && pl->locked);
    CHECK(pl != nullptr && pl->keyItem == "base_gothic:itmi_gold" && pl->pickLockCombo == "LRRL");
  }
  CHECK(reg.findRoutine("base_gothic:rtn_matteo")->rows[0].waypoint == "WP_MARKET");
  CHECK(reg.findActivity("base_gothic:act_smith")->gestures == (std::vector<std::string>{"G1", "G2"}));
  {
    const auto* str = reg.findString("base_gothic:ou_greet");
    CHECK(str != nullptr && str->audio == "SVM_1_MILGreetings.WAV");
    CHECK(reg.findStringText("base_gothic:ou_greet", "ru") == "За Инноса и Короля!");
    CHECK(reg.findStringText("base_gothic:ou_greet", "default") == "For the King!");
  }

  // Verify conflict warning + provenance + ModHub panel exposure
  bool sawConflictWarning = false;
  for(const auto& w : warnings) {
    if(w.find("Patch conflict on base_gothic:itmw_1h_sld_sword.damage.edge") != std::string::npos &&
       w.find("patch_mod_b") != std::string::npos &&
       w.find("patch_mod_a") != std::string::npos) {
      sawConflictWarning = true;
      break;
      }
    }
  CHECK(sawConflictWarning);
  CHECK(!reg.patchHistory().empty());
  const auto conflicts = reg.patchConflicts();
  CHECK(conflicts.size() == 1u);
  if(!conflicts.empty()) {
    CHECK(conflicts[0].domain == "items");
    CHECK(conflicts[0].targetId == "base_gothic:itmw_1h_sld_sword");
    CHECK(conflicts[0].field == "damage.edge");
    CHECK(conflicts[0].previousModId == "patch_mod_a");
    CHECK(conflicts[0].modId == "patch_mod_b");
    }

  modkit::HeadlessWorldAdapter hubWorld(reg);
  hubWorld.addActor("HERO", true);
  host.openModHub(hubWorld);
  CHECK(hubWorld.activePanel().has_value());
  bool sawConflictTabBadge = false;
  if(hubWorld.activePanel().has_value() && !hubWorld.activePanel()->body.empty()) {
    for(const auto& opt : hubWorld.activePanel()->body[0].options) {
      if(opt.id == "mods" && opt.badge.find("(1!)") != std::string::npos)
        sawConflictTabBadge = true;
      }
    }
  CHECK(sawConflictTabBadge);

  host.dispatchPanelChange(hubWorld, "gothic:mod_hub", "hub_tab", "tabs", std::string("mods"));
  bool sawConflictCard = false;
  bool sawConflictRow  = false;
  if(hubWorld.activePanel().has_value()) {
    for(const auto& node : hubWorld.activePanel()->body) {
      if(node.kind == modkit::UiNodeKind::Card && node.title.find("Patch Conflicts (1)") != std::string::npos) {
        sawConflictCard = true;
        for(const auto& child : node.children) {
          if(child.label == "base_gothic:itmw_1h_sld_sword.damage.edge" &&
             child.value == "patch_mod_a -> patch_mod_b")
            sawConflictRow = true;
          }
        }
      }
    }
  CHECK(sawConflictCard && sawConflictRow);

  // Switch ModHub to "mods" tab via synthetic world adapter or inspect provenance card on panel
  // (Verify freeze fails cleanly when a referenced item is "remove"d)
  {
    modkit::ContentRegistry badReg;
    CHECK(badReg.loadDataJson("base_gothic", R"({
      "items": [{ "id": "base_gothic:itmi_gold", "runtime_id": 10, "name": "Gold", "category": "misc", "base_value": 1 }],
      "recipes": [{
        "id": "base_gothic:rec_gold", "title": "Need Gold", "station_scheme": "BSANVIL",
        "ingredients": [{ "item": "base_gothic:itmi_gold", "count": 1 }],
        "outputs": [{ "item": "base_gothic:itmi_gold", "count": 1 }]
      }]
    })", err));
    std::vector<std::string> w;
    CHECK(badReg.applyPatchesJson("rm_mod", R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"remove"}]})", w, err));
    CHECK(!badReg.freeze(err));
  }
  (void)engineCore;
  std::cout << "PASS: All 17 domains + rules patches/*.json, derived item damage, remove/disable freeze, provenance & ModHub badge\n";
  }

void testCodexReviewRegressions(const fs::path& tmpRoot) {
  using namespace modkit;
  const fs::path regRoot = tmpRoot / "codex_regressions";
  fs::remove_all(regRoot);

  // Codex P2 (4819989691): Two ID-less data/rules.json mods on top of base_gothic:rules
  {
    const fs::path gameDir = regRoot / "rules_game";
    const fs::path modsDir = regRoot / "rules_mods";
    const fs::path modADir = modsDir / "rules_mod_a";
    const fs::path modBDir = modsDir / "rules_mod_b";
    fs::create_directories(gameDir / "data");
    fs::create_directories(gameDir / "content" / "worlds" / "MEADOW");

    writeTextFile(gameDir / "mod.json", R"({
  "id": "base_gothic",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "game": { "entry_world": "MEADOW.ZEN", "start_waypoint": "START", "rules": "data/rules.json" },
  "data": ["data/rules.json"]
})");
    writeTextFile(gameDir / "data" / "rules.json", R"({"rules":{"id":"base_gothic:rules","xp_base":500,"xp_step":100,"lp_per_level":10}})");

    writeTextFile(modADir / "mod.json", R"({
  "id": "rules_mod_a",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "data": ["data/rules.json"]
})");
    writeTextFile(modADir / "data" / "rules.json", R"({"rules":{"xp_base":600,"xp_step":250}})");

    writeTextFile(modBDir / "mod.json", R"({
  "id": "rules_mod_b",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["rules_mod_a"],
  "data": ["data/rules.json"]
})");
    writeTextFile(modBDir / "data" / "rules.json", R"({"rules":{"lp_per_level":15}})");

    ContentRegistry reg;
    ModHost host;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, modsDir, reg, false, warnings, err));
    CHECK(err.empty());
    CHECK(reg.rules().xpBase == 600);
    CHECK(reg.rules().xpStep == 250);
    CHECK(reg.rules().lpPerLevel == 15);
    // Codex P2 (4820884434): rules.xp_thresholds supports array_add & array_remove cleanly
    {
      ContentRegistry xpReg;
      std::vector<std::string> xpWarn;
      std::string xpErr;
      CHECK(xpReg.loadDataJson("base_gothic", R"({"rules":{"xp_thresholds":[500,1500]}})", xpErr));
      CHECK(xpReg.applyPatchesJson("rules_mod_b", R"({"patches":[{"domain":"rules","target":"base_gothic:rules","op":"array_add","field":"xp_thresholds","value":3000},{"domain":"rules","target":"base_gothic:rules","op":"array_remove","field":"xp_thresholds","value":500}]})", xpWarn, xpErr) && xpErr.empty());
      CHECK((xpReg.rules().xpThresholds == std::vector<int32_t>{1500, 3000}));
    }

    // Explicit foreign "id" in data/rules.json must still be rejected
    ContentRegistry badReg;
    std::string badErr;
    CHECK(!badReg.loadDataJson("rules_mod_bad", R"({"rules":{"id":"base_gothic:rules","xp_base":999}})", badErr));
    CHECK(!badErr.empty());
  }

  // Codex P2 (4819989703): Parent "damage" vs child "damage.edge" patch conflict (both orders + ModHub badge)
  {
    const fs::path gameDir = regRoot / "dmg_game";
    const fs::path modsDir = regRoot / "dmg_mods";
    const fs::path modADir = modsDir / "dmg_mod_a";
    const fs::path modBDir = modsDir / "dmg_mod_b";
    fs::create_directories(gameDir / "data");
    fs::create_directories(gameDir / "content" / "worlds" / "MEADOW");

    writeTextFile(gameDir / "mod.json", R"({
  "id": "base_gothic",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "game": { "entry_world": "MEADOW.ZEN", "start_waypoint": "START" },
  "data": ["data/items.json"]
})");
    writeTextFile(gameDir / "data" / "items.json", R"({
  "items": [{
    "id": "base_gothic:itmw_1h_sld_sword",
    "runtime_id": 6782,
    "name": "Rough Sword",
    "category": "weapon_1h",
    "base_value": 40,
    "damage": { "edge": 25 }
  }]
})");
    writeTextFile(modADir / "mod.json", R"({
  "id": "dmg_mod_a",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "patches": ["patches/p.json"]
})");
    writeTextFile(modADir / "patches" / "p.json", R"({
  "patches": [{ "domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "set", "field": "damage", "value": { "edge": 50, "fire": 10 } }]
})");
    writeTextFile(modBDir / "mod.json", R"({
  "id": "dmg_mod_b",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["dmg_mod_a"],
  "patches": ["patches/p.json"]
})");
    writeTextFile(modBDir / "patches" / "p.json", R"({
  "patches": [{ "domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "set", "field": "damage.edge", "value": 85 }]
})");

    ContentRegistry reg;
    ModHost host;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, modsDir, reg, false, warnings, err));
    CHECK(err.empty());
    bool sawDmgWarning = false;
    for(const auto& w : warnings) {
      if(w.find("Patch conflict on base_gothic:itmw_1h_sld_sword.damage.edge") != std::string::npos &&
         w.find("dmg_mod_b") != std::string::npos &&
         w.find("dmg_mod_a") != std::string::npos) {
        sawDmgWarning = true;
        break;
        }
      }
    CHECK(sawDmgWarning);
    CHECK(reg.patchConflicts().size() == 1u);

    HeadlessWorldAdapter hubWorld(reg);
    hubWorld.addActor("HERO", true);
    host.openModHub(hubWorld);
    bool sawBadge = false;
    if(hubWorld.activePanel().has_value() && !hubWorld.activePanel()->body.empty()) {
      for(const auto& opt : hubWorld.activePanel()->body[0].options) {
        if(opt.id == "mods" && opt.badge.find("(1!)") != std::string::npos)
          sawBadge = true;
        }
      }
    CHECK(sawBadge);

    // Reverse order: child "damage.edge" first, parent "damage" second
    ContentRegistry rev;
    ItemRecord sw{};
    sw.name = "Sword";
    sw.main_flag = int32_t(ITM_CAT_NF);
    sw.damage[DamageType::EDGE] = 25;
    std::string rErr;
    std::vector<std::string> rw;
    CHECK(rev.registerStockItem("base_gothic:itmw_1h_sld_sword", 6782u, sw, rErr));
    CHECK(rev.applyPatchesJson("mod_child", R"({"patches":[{"domain":"items","target":"base_gothic:itmw_1h_sld_sword","op":"set","field":"damage.edge","value":40}]})", rw, rErr));
    CHECK(rev.applyPatchesJson("mod_parent", R"({"patches":[{"domain":"items","target":"base_gothic:itmw_1h_sld_sword","op":"set","field":"damage","value":{"edge":60}}]})", rw, rErr));
    CHECK(rev.patchConflicts().size() == 1u);
  }

  // Codex P2 (4820353366): once:false in patches/*.json (batches[i].once, array_add, set)
  {
    ContentRegistry reg;
    std::string err;
    ItemRecord g{};
    g.name = "Gold";
    g.value = 1;
    CHECK(reg.registerStockItem("base_gothic:itmi_gold", 10u, g, err));
    CHECK(reg.loadDataJson("base_gothic", R"({
      "trades": [{ "id": "base_gothic:tr_test", "trader_id": "base_gothic:npc_0",
        "batches": [{ "id": "LATCH_0", "once": true, "requires_old_world": true, "bonus_condition": "secret_sign", "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 1 }] }] }]
    })", err));
    std::vector<std::string> pw;
    const auto* original = reg.findTrade("base_gothic:tr_test");
    CHECK(original && original->batches[0].condition.fact == "ENTEROW_KAPITEL2");
    CHECK(original->batches[0].bonusCondition.fact == "KNOWS_SECRETSIGN");
    CHECK(reg.applyPatchesJson("p_once", R"({"patches":[
      {"domain":"trades","target":"base_gothic:tr_test","op":"merge","field":"batches[0].requires_old_world","value":false},
      {"domain":"trades","target":"base_gothic:tr_test","op":"merge","field":"batches[0].bonus_condition","value":{"hero_guilds":["WARDENS"]}},
      {"domain":"trades","target":"base_gothic:tr_test","op":"merge","field":"batches[0].once","value":false},
      {"domain":"trades","target":"base_gothic:tr_test","op":"array_add","field":"batches","value":{"id":"b1","once":false,"condition":{"fact":"p_once:ready"},"grants":[{"item_id":"base_gothic:itmi_gold","amount":2}]}}
    ]})", pw, err));
    const auto* tr = reg.findTrade("base_gothic:tr_test");
    CHECK(tr != nullptr && tr->batches.size() == 2u && !tr->batches[0].once && !tr->batches[1].once);
    CHECK(tr->batches[0].condition.empty() && tr->batches[1].condition.fact == "p_once:ready");
    CHECK(tr->batches[0].bonusCondition.heroGuilds == std::vector<std::string>{"WARDENS"});
    CHECK(!reg.applyPatchesJson("p_invalid", R"({"patches":[
      {"domain":"trades","target":"base_gothic:tr_test","op":"merge","field":"batches[1].condition","value":{"hero_guilds":[]}}
    ]})", pw, err));
    CHECK(tr->batches[1].condition.fact == "p_once:ready");
    err.clear();
    CHECK(reg.applyPatchesJson("p_once_set", R"({"patches":[
      {"domain":"trades","target":"base_gothic:tr_test","op":"set","field":"batches","value":[{"id":"b2","once":false,"bonus_condition":"hero_guild","grants":[{"item_id":"base_gothic:itmi_gold","amount":3}]}]}
    ]})", pw, err));
    CHECK(tr->batches.size() == 1u && !tr->batches[0].once);
    CHECK(tr->batches[0].bonusCondition.heroGuilds.size() == 2u);
  }

  std::cout << "PASS: Codex regressions (ID-less rules.json, parent/child damage conflict, trade batch once:false)\n";
  }

void testAdversarialBoundaryProbes() {
  using namespace modkit;
  std::string err;
  std::vector<std::string> warnings;

  // 1. Out-of-range array indices & malformed/deep paths must fail cleanly without UB
  {
    ContentRegistry reg;
    reg.registerStockBase();
    CHECK(reg.loadDataJson("base_gothic", R"({
      "items": [{ "id": "base_gothic:itmi_gold", "runtime_id": 10, "name": "Gold", "category": "misc", "base_value": 1, "ai_tags": ["coin"] }],
      "trades": [{ "id": "base_gothic:tr_0", "trader_id": "base_gothic:npc_0", "batches": [{ "id": "b0", "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 1 }] }] }],
      "trophies": [{ "id": "base_gothic:tf_0", "target": "species:id_wolf", "talent": "0", "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 1, "chance": 1.0 }] }],
      "routines": [{ "id": "base_gothic:rt_0", "npc_id": "base_gothic:npc_0", "rows": [{ "start_hour": 8, "end_hour": 20, "state_id": "ZS_STAND", "waypoint": "WP_0" }] }]
    })", err));

    const char* badPatches[] = {
      R"({"patches":[{"domain":"trophies","target":"base_gothic:tf_0","op":"merge","field":"grants[999].amount","value":5}]})",
      R"({"patches":[{"domain":"trades","target":"base_gothic:tr_0","op":"merge","field":"batches[999].grants[0].amount","value":5}]})",
      R"({"patches":[{"domain":"trades","target":"base_gothic:tr_0","op":"merge","field":"batches[0].grants[999].amount","value":5}]})",
      R"({"patches":[{"domain":"routines","target":"base_gothic:rt_0","op":"merge","field":"rows[999].waypoint","value":"X"}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"ai_tags[999]","value":"x"}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"text[999]","value":"x"}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"damage[999]","value":1}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"protection[999]","value":1}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"array_remove","field":"ai_tags","value":999}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"","value":1}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":".base_value","value":1}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"damage.","value":1}]})",
      R"({"patches":[{"domain":"trophies","target":"base_gothic:tf_0","op":"merge","field":"grants[]","value":1}]})",
      R"({"patches":[{"domain":"trophies","target":"base_gothic:tf_0","op":"merge","field":"grants[abc]","value":1}]})",
      R"({"patches":[{"domain":"trophies","target":"base_gothic:tf_0","op":"merge","field":"grants[999999999999999999999999999999]","value":1}]})",
      R"({"patches":[{"domain":"trophies","target":"base_gothic:tf_0","op":"merge","field":"grants[0]extra","value":1}]})",
      R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"a.b.c.d.e.f","value":1}]})"
    };
    for(const char* p : badPatches) {
      std::string pErr;
      std::vector<std::string> pw;
      CHECK(!reg.applyPatchesJson("bad_mod", p, pw, pErr));
      CHECK(!pErr.empty());
      }
  }

  // 2. Cross-domain collision & explicit domain disambiguation + cyclic load order
  {
    ContentRegistry reg;
    CHECK(reg.loadDataJson("col_mod", R"({
      "items":  [{ "id": "col_mod:shared_id", "name": "Fire Orb", "category": "misc", "base_value": 10 }],
      "spells": [{ "id": "col_mod:shared_id", "name": "Fire Bolt", "cost_mana": 5, "damage": 20 }]
    })", err));
    // Explicit domain disambiguates spells vs items
    CHECK(reg.applyPatchesJson("p_mod", R"({
      "patches": [{ "domain": "spells", "target": "col_mod:shared_id", "op": "merge", "field": "cost_mana", "value": 42 }]
    })", warnings, err));
    CHECK(reg.findSpell("col_mod:shared_id")->costMana == 42);
    CHECK(reg.findItem("col_mod:shared_id")->record.value == 10);
    // Omitted domain hits first domain (items) and fails cleanly on spell-only field
    std::string colErr;
    CHECK(!reg.applyPatchesJson("p_mod", R"({
      "patches": [{ "target": "col_mod:shared_id", "op": "merge", "field": "cost_mana", "value": 99 }]
    })", warnings, colErr));

    ModManifest mx, my;
    mx.id = "mod_x"; mx.version = "1.0.0"; mx.dependencies = {"mod_y"};
    my.id = "mod_y"; my.version = "1.0.0"; my.loadAfter = {"mod_x"};
    std::vector<ModManifest> ordered;
    std::string cycErr;
    CHECK(!ContentRegistry::resolveLoadOrder({mx, my}, ordered, cycErr));
    CHECK(!cycErr.empty());
  }

  {
    ContentRegistry reg;
    CHECK(reg.loadDataJson("props", R"({"placements":[{"kind":"entity","id":"props:crate",
      "world_id":"MEADOW.ZEN","pos":[0,0,0],"components":{"model":"BOX","collision":"BOX","mass_kg":18}}]})",err));
    std::vector<std::string> warnings;
    CHECK(reg.applyPatchesJson("heavy", R"({"patches":[{"domain":"placements","target":"props:crate",
      "op":"merge","set":{"components.mass_kg":25}}]})",warnings,err));
    CHECK(reg.freeze(err));
    CHECK(reg.placements().at("props:crate").massKg==25.f);
  }

  // 3. "gothic:*" vs "base_gothic:*" alias conflict provenance + remove vs disable freeze rules
  {
    ContentRegistry reg;
    ItemRecord goldRec{};
    goldRec.name = "Gold";
    goldRec.value = 1;
    CHECK(reg.registerStockItem("base_gothic:itmi_gold", 10u, goldRec, err));
    CHECK(reg.loadDataJson("base_gothic", R"({
      "trades": [{ "id": "base_gothic:tr_gold", "trader_id": "base_gothic:npc_0", "batches": [{ "id": "b0", "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 1 }] }] }],
      "trophies": [{ "id": "base_gothic:tf_gold", "target": "species:id_wolf", "talent": "0", "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 1, "chance": 1.0 }] }],
      "placements": [{ "id": "base_gothic:pl_gold", "world_id": "NEWWORLD.ZEN", "kind": "mob", "loot": [{ "item_id": "base_gothic:itmi_gold", "count": 1 }] }]
    })", err));

    std::vector<std::string> cw;
    CHECK(reg.applyPatchesJson("mod_a", R"({"patches":[{"domain":"items","target":"gothic:itmi_gold","op":"merge","field":"base_value","value":2}]})", cw, err));
    CHECK(reg.applyPatchesJson("mod_b", R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"merge","field":"base_value","value":3}]})", cw, err));
    CHECK(reg.patchConflicts().size() == 1u);
    CHECK(reg.patchConflicts()[0].targetId == "base_gothic:itmi_gold");
    CHECK(reg.patchConflicts()[0].previousModId == "mod_a");
    CHECK(reg.patchConflicts()[0].modId == "mod_b");

    // Disable keeps runtime ID valid and allows freeze() even with active dependents
    CHECK(reg.applyPatchesJson("mod_c", R"({"patches":[{"domain":"items","target":"gothic:itmi_gold","op":"disable"}]})", cw, err));
    CHECK(reg.findItem("base_gothic:itmi_gold")->disabled);
    CHECK(reg.runtimeIdOfItem("base_gothic:itmi_gold") == std::optional<uint32_t>(10u));
    CHECK(reg.freeze(err));
  }
  {
    // Removing an item referenced by trades / trophies / placements fails freeze()
    for(const char* depJson : {
          R"({"items":[{"id":"base_gothic:itmi_gold","runtime_id":10,"name":"Gold","category":"misc","base_value":1}],"trades":[{"id":"base_gothic:t0","trader_id":"base_gothic:npc_0","batches":[{"id":"b0","grants":[{"item_id":"base_gothic:itmi_gold","amount":1}]}]}]})",
          R"({"items":[{"id":"base_gothic:itmi_gold","runtime_id":10,"name":"Gold","category":"misc","base_value":1}],"trophies":[{"id":"base_gothic:tf0","target":"species:id_wolf","talent":"0","grants":[{"item_id":"base_gothic:itmi_gold","amount":1}]}]})",
          R"({"items":[{"id":"base_gothic:itmi_gold","runtime_id":10,"name":"Gold","category":"misc","base_value":1}],"placements":[{"id":"base_gothic:pl0","world_id":"NEWWORLD.ZEN","kind":"mob","loot":[{"item_id":"base_gothic:itmi_gold","count":1}]}]})"
        }) {
      ContentRegistry bad;
      CHECK(bad.loadDataJson("base_gothic", depJson, err));
      std::vector<std::string> w;
      CHECK(bad.applyPatchesJson("rm", R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"remove"}]})", w, err));
      std::string fErr;
      CHECK(!bad.freeze(fErr));
      }
    // Removing the item succeeds if the dependent trophy is disabled
    ContentRegistry okDisabled;
    CHECK(okDisabled.loadDataJson("base_gothic", R"({
      "items":[{"id":"base_gothic:itmi_gold","runtime_id":10,"name":"Gold","category":"misc","base_value":1}],
      "trophies":[{"id":"base_gothic:tf0","target":"species:id_wolf","talent":"0","grants":[{"item_id":"base_gothic:itmi_gold","amount":1}]}]
    })", err));
    std::vector<std::string> w;
    CHECK(okDisabled.applyPatchesJson("rm", R"({"patches":[{"domain":"items","target":"base_gothic:itmi_gold","op":"remove"},{"domain":"trophies","target":"base_gothic:tf0","op":"disable"}]})", w, err));
    CHECK(okDisabled.freeze(err));
  }

  // 4. Malformed npc_registry_map boundaries + gothic:* alias remap + string_view stability after freeze()
  {
    ContentRegistry reg;
    NpcArchetypeDef bosper{};
    bosper.id = "base_gothic:vlk_413_bosper";
    bosper.name = "Bosper";
    CHECK(reg.registerStockNpc("base_gothic:vlk_413_bosper", 413u, bosper, err));
    for(int i = 0; i < 500; ++i) {
      StringEntryDef s;
      s.id = "str_mod:k_" + std::to_string(i);
      s.ownerMod = "str_mod";
      s.text["default"] = "Value_" + std::to_string(i);
      CHECK(reg.registerString(std::move(s), err));
      }
    CHECK(reg.freeze(err));

    const std::string_view sv = reg.findStringText("str_mod:k_499", "default");
    CHECK(sv == "Value_499");

    std::unordered_map<uint32_t, uint32_t> itemMap, npcMap;
    std::vector<std::string> missing;
    std::string rErr;
    CHECK(!reg.buildSaveRemap(R"({"format":1,"registry_map":{},"npc_registry_map":[]})", itemMap, npcMap, missing, rErr));
    CHECK(!reg.buildSaveRemap(R"({"format":1,"registry_map":{},"npc_registry_map":{"base_gothic:vlk_413_bosper":"bad"}})", itemMap, npcMap, missing, rErr));
    CHECK(!reg.buildSaveRemap(R"({"format":1,"registry_map":{},"npc_registry_map":{"base_gothic:vlk_413_bosper":-1}})", itemMap, npcMap, missing, rErr));
    CHECK(!reg.buildSaveRemap(R"({"format":1,"npc_registry_map":{}})", itemMap, npcMap, missing, rErr));
    CHECK(reg.buildSaveRemap(R"({"format":1,"registry_map":{},"npc_registry_map":{"gothic:vlk_413_bosper":99999,"mod_x:gone":55555}})",
                             itemMap, npcMap, missing, rErr));
    CHECK(npcMap[99999u] == 413u);
    CHECK(missing.size() == 1u && missing[0] == "mod_x:gone");
    CHECK(sv == "Value_499");
  }

  std::cout << "PASS: Adversarial boundary probes (paths, indices, cross-domain, cycles, alias conflicts, remove/disable, malformed npc_registry_map, string_view stability)\n";
  }

void testFrozenLookupParityAndReload() {
  using namespace modkit;

  const std::string longNs(64u, 'a');
  const std::string longItemId      = longNs + ":" + std::string(128u, 'b');
  const std::string longItemMixed   = longNs + ":" + std::string(128u, 'B');
  const std::string longNpcId       = longNs + ":" + std::string(128u, 'n');
  const std::string longNpcMixed    = longNs + ":" + std::string(128u, 'N');
  const std::string longSpellId     = longNs + ":" + std::string(128u, 's');
  const std::string longSpellMixed  = longNs + ":" + std::string(128u, 'S');
  const std::string longUnknown     = std::string(256u, 'x');
  const std::string longSplUnknown  = "SPL_" + std::string(220u, 'z');

  auto populate = [&](ContentRegistry& reg, bool includeReloadedExtras) {
    std::string err;
    std::vector<std::string> warnings;

    auto mkItem = [](const char* name, int32_t val) {
      ItemRecord r{};
      r.name      = name;
      r.main_flag = int32_t(ITM_CAT_NONE);
      r.value     = val;
      return r;
      };

    CHECK(reg.registerStockItem("base_gothic:itmi_gold", 10u, mkItem("Gold", 1), err));
    CHECK(reg.registerStockItem("gothic:itmi_legacy", 11u, mkItem("Legacy", 2), err));
    CHECK(reg.registerStockItem("base_gothic:itmi_disabled", 12u, mkItem("Disabled", 3), err));
    CHECK(reg.registerStockItem("base_gothic:itmi_removed", 13u, mkItem("Removed", 4), err));
    CHECK(reg.registerStockItem("gothic:itmi_removed_legacy", 14u, mkItem("RemovedLegacy", 5), err));

    if(includeReloadedExtras) {
      ItemArchetype extraItem;
      extraItem.id       = "custom_mod:reloaded_gem";
      extraItem.ownerMod = "custom_mod";
      extraItem.record   = mkItem("Reloaded Gem", 88);
      CHECK(reg.registerItem(std::move(extraItem), err));
      }
    {
      ItemArchetype modItem;
      modItem.id       = "custom_mod:relic";
      modItem.ownerMod = "custom_mod";
      modItem.record   = mkItem("Mod Relic", 40);
      CHECK(reg.registerItem(std::move(modItem), err));
    }
    {
      ItemArchetype gameItem;
      gameItem.id       = "custom_game:token";
      gameItem.ownerMod = "custom_game";
      gameItem.record   = mkItem("Game Token", 15);
      CHECK(reg.registerItem(std::move(gameItem), err));
    }
    {
      ItemArchetype longItem;
      longItem.id       = longItemId;
      longItem.ownerMod = longNs;
      longItem.record   = mkItem("Long Item", 99);
      CHECK(reg.registerItem(std::move(longItem), err));
    }

    auto mkNpc = [](std::string id, std::string name) {
      NpcArchetypeDef npc{};
      npc.id    = std::move(id);
      npc.name  = std::move(name);
      npc.guild = 1;
      return npc;
      };
    CHECK(reg.registerStockNpc("base_gothic:vlk_413_bosper", 413u, mkNpc("base_gothic:vlk_413_bosper", "Bosper"), err));
    CHECK(reg.registerStockNpc("gothic:vlk_legacy", 414u, mkNpc("gothic:vlk_legacy", "LegacyNpc"), err));
    CHECK(reg.registerStockNpc("base_gothic:vlk_disabled", 415u, mkNpc("base_gothic:vlk_disabled", "DisabledNpc"), err));
    if(includeReloadedExtras)
      CHECK(reg.registerNpc(mkNpc("custom_mod:reloaded_npc", "ReloadedNpc"), err));
    CHECK(reg.registerNpc(mkNpc("custom_mod:scout", "Scout"), err));
    CHECK(reg.registerNpc(mkNpc("custom_game:warden", "Warden"), err));
    CHECK(reg.registerNpc(mkNpc(longNpcId, "LongNpc"), err));

    auto mkSpell = [](std::string id, std::string name, int32_t mana) {
      SpellDef sp{};
      sp.id       = std::move(id);
      sp.name     = std::move(name);
      sp.costMana = mana;
      return sp;
      };
    CHECK(reg.registerStockSpell("base_gothic:spell_firebolt", 1, mkSpell("base_gothic:spell_firebolt", "Firebolt", 5), err));
    CHECK(reg.registerStockSpell("base_gothic:spl_icebolt", 2, mkSpell("base_gothic:spl_icebolt", "Icebolt", 6), err));
    CHECK(reg.registerStockSpell("gothic:spell_legacy", 3, mkSpell("gothic:spell_legacy", "LegacySpell", 7), err));
    CHECK(reg.registerStockSpell("base_gothic:direct_spell", 4, mkSpell("base_gothic:direct_spell", "DirectSpell", 8), err));
    CHECK(reg.registerStockSpell("base_gothic:spell_spl_echo", 5, mkSpell("base_gothic:spell_spl_echo", "EchoSpell", 9), err));
    CHECK(reg.registerStockSpell("base_gothic:spell_disabled", 6, mkSpell("base_gothic:spell_disabled", "DisabledSpell", 10), err));
    if(includeReloadedExtras)
      CHECK(reg.registerSpell(mkSpell("custom_mod:reloaded_spell", "ReloadedSpell", 9), err));
    CHECK(reg.registerSpell(mkSpell("custom_mod:spark", "Spark", 4), err));
    CHECK(reg.registerSpell(mkSpell(longSpellId, "LongSpell", 12), err));

    CHECK(!reg.hasRemovedItems());
    CHECK(reg.applyPatchesJson("parity_patch", R"({
      "patches": [
        { "domain": "items",  "target": "base_gothic:itmi_disabled",  "op": "disable" },
        { "domain": "items",  "target": "base_gothic:itmi_removed",   "op": "remove"  },
        { "domain": "items",  "target": "gothic:itmi_removed_legacy", "op": "remove"  },
        { "domain": "npcs",   "target": "base_gothic:vlk_disabled",   "op": "disable" },
        { "domain": "spells", "target": "base_gothic:spell_disabled", "op": "disable" }
      ]
    })", warnings, err));
    CHECK(err.empty());
    CHECK(reg.hasRemovedItems());
    };

  struct ProbeSnapshot final {
    std::string ns;
    std::string query;
    bool        itemDisabled = false;
    std::string itemId;
    bool        itemArchDisabled = false;
    std::string npcId;
    bool        npcDisabled = false;
    std::string spellId;
    bool        spellDisabled = false;
    };

  const std::vector<std::string> namespaces = {"", "gothic", "custom_game"};
  const std::vector<std::string> queries = {
    "base_gothic:itmi_gold",
    "GOTHIC:ITMI_GOLD",
    "itmi_gold",
    "ITMI_GOLD",
    "gothic:itmi_legacy",
    "BASE_GOTHIC:ITMI_LEGACY",
    "ITMI_LEGACY",
    "custom_mod:relic",
    "Custom_Mod:Relic",
    "custom_game:token",
    "TOKEN",
    "base_gothic:itmi_disabled",
    "GOTHIC:ITMI_DISABLED",
    "ITMI_DISABLED",
    "base_gothic:itmi_removed",
    "gothic:itmi_removed",
    "GOTHIC:ITMI_REMOVED",
    "ITMI_REMOVED",
    "gothic:itmi_removed_legacy",
    "BASE_GOTHIC:ITMI_REMOVED_LEGACY",
    "itmi_removed_legacy",
    "unknown_item",
    "custom_mod:unknown",
    "base_gothic:vlk_413_bosper",
    "GOTHIC:VLK_413_BOSPER",
    "VLK_413_Bosper",
    "gothic:vlk_legacy",
    "BASE_GOTHIC:VLK_LEGACY",
    "vlk_legacy",
    "custom_mod:scout",
    "CUSTOM_MOD:SCOUT",
    "custom_game:warden",
    "VLK_DISABLED",
    "GOTHIC:VLK_DISABLED",
    "SPL_Firebolt",
    "spl_firebolt",
    "FIREBOLT",
    "gothic:spell_firebolt",
    "SPL_ICEBOLT",
    "GOTHIC:SPL_ICEBOLT",
    "SPL_LEGACY",
    "BASE_GOTHIC:SPELL_LEGACY",
    "DIRECT_SPELL",
    "GOTHIC:DIRECT_SPELL",
    "spl_spl_echo",
    "SPL_DISABLED",
    "custom_mod:spark",
    "CUSTOM_MOD:SPARK",
    "SPL_UNKNOWN",
    longItemId,
    longItemMixed,
    longNpcId,
    longNpcMixed,
    longSpellId,
    longSpellMixed,
    longUnknown,
    longSplUnknown,
    };

  auto captureSnapshots = [&](ContentRegistry& reg) -> std::vector<ProbeSnapshot> {
    std::vector<ProbeSnapshot> out;
    out.reserve(namespaces.size() * queries.size());
    for(const std::string& ns : namespaces) {
      reg.setActiveGameId(ns);
      for(const std::string& q : queries) {
        ProbeSnapshot snap;
        snap.ns           = ns;
        snap.query        = q;
        snap.itemDisabled = reg.isItemDisabled(q);
        if(const auto* it = reg.findItemBySymbolOrId(q)) {
          snap.itemId           = it->id;
          snap.itemArchDisabled = it->disabled;
          }
        if(const auto* npc = reg.findNpcBySymbolOrId(q)) {
          snap.npcId       = npc->id;
          snap.npcDisabled = npc->disabled;
          }
        if(const auto* sp = reg.findSpellBySymbolOrId(q)) {
          snap.spellId       = sp->id;
          snap.spellDisabled = sp->disabled;
          }
        out.push_back(std::move(snap));
        }
      }
    reg.setActiveGameId("");
    return out;
    };

  auto assertSnapshotsEqual = [](const std::vector<ProbeSnapshot>& expected,
                                 const std::vector<ProbeSnapshot>& actual) {
    CHECK(expected.size() == actual.size());
    for(size_t i = 0; i < std::min(expected.size(), actual.size()); ++i) {
      const auto& e = expected[i];
      const auto& a = actual[i];
      CHECK(e.ns == a.ns);
      CHECK(e.query == a.query);
      CHECK(e.itemDisabled == a.itemDisabled);
      CHECK(e.itemId == a.itemId);
      CHECK(e.itemArchDisabled == a.itemArchDisabled);
      CHECK(e.npcId == a.npcId);
      CHECK(e.npcDisabled == a.npcDisabled);
      CHECK(e.spellId == a.spellId);
      CHECK(e.spellDisabled == a.spellDisabled);
      }
    };

  ContentRegistry reg;
  populate(reg, false);
  CHECK(!reg.isFrozen());
  CHECK(reg.hasRemovedItems());
  const std::vector<ProbeSnapshot> unfrozenSnapshots = captureSnapshots(reg);

  // Sanity-check key expectations on captured unfrozen snapshots (removed, disabled, alias, custom_game, oversized).
  {
    reg.setActiveGameId("");
    CHECK(!reg.isItemDisabled("GOTHIC:ITMI_GOLD"));
    CHECK(reg.isItemDisabled("ITMI_DISABLED"));
    CHECK(reg.isItemDisabled("GOTHIC:ITMI_REMOVED"));
    CHECK(reg.isItemDisabled("BASE_GOTHIC:ITMI_REMOVED_LEGACY"));
    CHECK(reg.findItemBySymbolOrId("itmi_removed") == nullptr);
    CHECK(reg.findItemBySymbolOrId(longItemMixed) != nullptr);
    CHECK(reg.findNpcBySymbolOrId(longNpcMixed) != nullptr);
    CHECK(reg.findSpellBySymbolOrId(longSpellMixed) != nullptr);
    reg.setActiveGameId("custom_game");
    CHECK(reg.findItemBySymbolOrId("TOKEN") != nullptr);
    CHECK(reg.findItemBySymbolOrId("itmi_gold") == nullptr);
    CHECK(!reg.isItemDisabled("itmi_removed"));
    reg.setActiveGameId("");
  }

  std::string err;
  CHECK(reg.freeze(err) && err.empty());
  CHECK(reg.isFrozen());
  CHECK(reg.hasRemovedItems());
  CHECK(reg.hasDisabledItems());

  const std::vector<ProbeSnapshot> frozenSnapshots = captureSnapshots(reg);
  assertSnapshotsEqual(unfrozenSnapshots, frozenSnapshots);

  // Verify reloadDataPreservingRuntimeIds() preserves hasRemovedItems(), hasDisabledItems(), runtimeIds, and lookup parity.
  const auto prevRelicId = reg.runtimeIdOfItem("custom_mod:relic");
  const auto prevScoutId = reg.runtimeIdOfNpc("custom_mod:scout");
  const auto* prevSpark  = reg.findSpellBySymbolOrId("custom_mod:spark");
  CHECK(prevRelicId.has_value() && prevScoutId.has_value() && prevSpark != nullptr);
  const int32_t prevSparkId = prevSpark ? prevSpark->runtimeId : 0;

  {
    ContentRegistry staged;
    populate(staged, true);
    CHECK(staged.freeze(err) && err.empty());

    DataReloadResult reloadOut;
    CHECK(reg.reloadDataPreservingRuntimeIds(std::move(staged), reloadOut));
    CHECK(reloadOut.ok);
    CHECK(reg.isFrozen());
    CHECK(reg.hasRemovedItems());
    CHECK(reg.hasDisabledItems());
    CHECK(reg.runtimeIdOfItem("custom_mod:relic") == prevRelicId);
    CHECK(reg.runtimeIdOfNpc("custom_mod:scout") == prevScoutId);
    const auto* reloadedSpark = reg.findSpellBySymbolOrId("CUSTOM_MOD:SPARK");
    CHECK(reloadedSpark != nullptr && reloadedSpark->runtimeId == prevSparkId);

    const std::vector<ProbeSnapshot> reloadedSnapshots = captureSnapshots(reg);
    assertSnapshotsEqual(unfrozenSnapshots, reloadedSnapshots);

    CHECK(reg.findItemBySymbolOrId("CUSTOM_MOD:RELOADED_GEM") == reg.findItem("custom_mod:reloaded_gem"));
    CHECK(reg.findNpcBySymbolOrId("CUSTOM_MOD:RELOADED_NPC") == reg.findNpc("custom_mod:reloaded_npc"));
    CHECK(reg.findSpellBySymbolOrId("CUSTOM_MOD:RELOADED_SPELL") == reg.findSpell("custom_mod:reloaded_spell"));
  }

  // Verify clear() resets frozen, removed, and disabled flags as well as lookup tables.
  reg.clear();
  CHECK(!reg.isFrozen());
  CHECK(!reg.hasRemovedItems());
  CHECK(!reg.hasDisabledItems());
  CHECK(!reg.isItemDisabled("base_gothic:itmi_removed"));
  CHECK(reg.findItemBySymbolOrId("base_gothic:itmi_gold") == nullptr);
  CHECK(reg.findNpcBySymbolOrId("VLK_413_BOSPER") == nullptr);
  CHECK(reg.findSpellBySymbolOrId("SPL_FIREBOLT") == nullptr);

  std::cout << "PASS: Frozen vs unfrozen lookup parity, activeGameNamespace(), oversized keys, clear(), and reloadDataPreservingRuntimeIds()\n";
  }

void testG2BaseAndRuntimePatches(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  fs::path gothicDir = g2Arg;
  if(fs::is_regular_file(g2Arg / "base.json")) {
    setEnvVar("OPENGOTHIC_BASE", g2Arg.string().c_str());
    if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && *envG2 != '\0')
      gothicDir = fs::path(envG2);
    } else {
    setEnvVar("OPENGOTHIC_BASE", nullptr);
    }
  setEnvVar("OPENGOTHIC_BASE_STORE", "");
  setEnvVar("OPENGOTHIC_MODS_DISABLED", nullptr);
  setEnvVar("OPENGOTHIC_GAME", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);

  const fs::path modsRoot = tmpRoot / "g2_patch_mods";
  const fs::path modADir  = modsRoot / "patch_mod_a";
  const fs::path modBDir  = modsRoot / "patch_mod_b";
  const fs::path userContent = tmpRoot / "user_content";
  fs::remove_all(modsRoot);
  fs::remove_all(userContent);
  fs::create_directories(userContent / "textures");
  writeTextFile(userContent / "textures" / "USER_DUMMY.TXT", "ok");

  // Step 1: Probe stock base_gothic layout + discover a real starting chest VOB in NEWWORLD.ZEN
  fs::path baseRoot;
  std::string firstKey,secondKey;
  uint32_t chestAId = 0;
  std::string chestAVobName;
  Tempest::Vec3 chestAPos{};
  uint32_t chestBId = 0;
  std::string chestBVobName;
  {
    setEnvVar("OPENGOTHIC_CONTENT", nullptr);
    setEnvVar("OPENGOTHIC_MODS", nullptr);
    const std::string g2Str = gothicDir.string();
    const char* argv[] = {"gothic-modkit-patches-contract", "-g", g2Str.c_str(), "-nomenu", "-nointro"};
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    Resources res;
    Gothic g;
    g.setupGlobalScripts();

    baseRoot = Resources::baseDir();
    CHECK(!baseRoot.empty());
    CHECK(fs::is_regular_file(baseRoot / "mod.json"));
    CHECK(fs::is_regular_file(baseRoot / "data" / "items.json"));
    CHECK(fs::is_regular_file(baseRoot / "data" / "trades.json"));
    CHECK(fs::is_regular_file(baseRoot / "data" / "trophies.json"));
    CHECK(fs::is_regular_file(baseRoot / "data" / "placements.json"));
    CHECK(fs::is_regular_file(baseRoot / "data" / "ou.json"));
    CHECK(fs::is_regular_file(baseRoot / "data" / "svm.json"));
    CHECK(fs::is_directory(baseRoot / "content" / "worlds"));
    CHECK(fs::is_directory(baseRoot / "content" / "audio"));
    // Single-copy check: no duplicate asset dirs at baseRoot/ and zero symlinks anywhere under baseRoot
    CHECK(!fs::exists(baseRoot / "textures"));
    CHECK(!fs::exists(baseRoot / "worlds"));
    CHECK(!fs::exists(baseRoot / "audio"));
    CHECK(!fs::exists(baseRoot / "music"));
    size_t symlinks = 0;
    for(const auto& entry : fs::recursive_directory_iterator(baseRoot, fs::directory_options::skip_permission_denied)) {
      std::error_code ec;
      if(entry.is_symlink(ec))
        ++symlinks;
      }
    CHECK(symlinks == 0u);

    // Find two oCMobContainer chests in NEWWORLD.ZEN
    const auto worldData = WorldData::read(Resources::worldBaseDir("NEWWORLD.ZEN"));
    for(const auto& row:worldData.scene) {
      if(row->role!=WorldEntities::Role::Container || row->use->contents.empty()) continue;
      if(firstKey.empty()) {
        firstKey=row->placement.path;
        chestAId=row->handle;
        chestAVobName=row->name;
        chestAPos={row->position.x,row->position.y,row->position.z};
        } else {
        secondKey=row->placement.path;
        chestBId=row->handle;
        chestBVobName=row->name;
        break;
        }
      }
    CHECK(chestAId != 0 && chestBId != 0);
  }

  // Discover both a latched chapter trade (once: true) and a repeatable trade (once: false) for Codex #4819989687
  std::string latchedTradeId;
  std::string latchedFnName;
  std::string latchedBatchSymbol;
  size_t      latchedBatchIdx = 0;
  std::string repeatableTradeId;
  std::string repeatableFnName;
  size_t      repeatableBatchIdx = 0;
  size_t      onceTrueCount   = 0;
  size_t      onceFalseCount  = 0;
  {
    std::ifstream tf(baseRoot / "data" / "trades.json", std::ios::binary);
    const std::string tText{std::istreambuf_iterator<char>(tf), std::istreambuf_iterator<char>()};
    rapidjson::Document td;
    td.Parse(tText.data(), tText.size());
    CHECK(!td.HasParseError() && td.IsObject() && td.HasMember("trades") && td["trades"].IsArray());
    if(!td.HasParseError() && td.IsObject() && td.HasMember("trades") && td["trades"].IsArray()) {
      for(const auto& tr : td["trades"].GetArray()) {
        if(!tr.IsObject() || !tr.HasMember("batches") || !tr["batches"].IsArray())
          continue;
        const std::string tid = tr.HasMember("id") && tr["id"].IsString() ? tr["id"].GetString() : "";
        const std::string fn  = tr.HasMember("function_name") && tr["function_name"].IsString() ? tr["function_name"].GetString() : "";
        const auto& batches = tr["batches"].GetArray();
        for(rapidjson::SizeType bi = 0; bi < batches.Size(); ++bi) {
          const auto& b = batches[bi];
          if(!b.IsObject())
            continue;
          const bool isOnce = b.HasMember("once") && b["once"].IsBool() && b["once"].GetBool();
          const std::string bid = b.HasMember("id") && b["id"].IsString() ? b["id"].GetString() : "";
          const int minCh = b.HasMember("minimum_chapter") && b["minimum_chapter"].IsInt() ? b["minimum_chapter"].GetInt() : 0;
          const bool reqOw = b.HasMember("condition") || (b.HasMember("requires_old_world") && b["requires_old_world"].IsBool() && b["requires_old_world"].GetBool());
          if(isOnce) {
            ++onceTrueCount;
            CHECK(!bid.empty() && bid.rfind("batch_", 0) != 0);
            if(latchedTradeId.empty() && minCh <= 1 && !reqOw && !tid.empty() && !fn.empty() && !bid.empty() &&
               tid != "base_gothic:b_givetradeinv_matteo" && tid != "base_gothic:b_givetradeinv_bosper") {
              latchedTradeId     = tid;
              latchedFnName      = fn;
              latchedBatchSymbol = bid;
              latchedBatchIdx    = size_t(bi);
              }
            } else {
            ++onceFalseCount;
            if(repeatableTradeId.empty() && minCh <= 1 && !reqOw && !tid.empty() && !fn.empty() &&
               tid != "base_gothic:b_givetradeinv_matteo" && tid != "base_gothic:b_givetradeinv_bosper") {
              repeatableTradeId  = tid;
              repeatableFnName   = fn;
              repeatableBatchIdx = size_t(bi);
              }
            }
          }
        }
      }
  }
  CHECK(onceTrueCount > 0u && onceFalseCount > 0u && !latchedTradeId.empty() && !repeatableTradeId.empty());

  // Step 2: Create two addon mods patching stock G2 records via patches/*.json ONLY (0 C++ changes)
  // Mod A: registers starter chest placement entries + custom mod NPC + mod trophy + patches sword damage, trades, trophies, dialogs, ou, svm
  writeTextFile(modADir / "mod.json", R"({
  "id": "patch_mod_a",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["base_gothic"],
  "data": ["data/placements.json", "data/npcs.json", "data/trophies.json"],
  "patches": ["patches/mod_a.json"]
})");
  writeTextFile(modADir / "data" / "npcs.json", R"({
  "npcs": [
    {
      "id": "patch_mod_a:custom_scout",
      "name": "Custom Scout",
      "skeleton": "HUMANS.MDS",
      "guild": 1,
      "level": 12,
      "attrs": { "hp": 180, "hp_max": 180, "str": 40 },
      "equipment": ["base_gothic:itmw_1h_sld_sword"],
      "inventory": [{ "item_id": "base_gothic:itfo_cheese", "count": 3 }]
    },
    {
      "id": "patch_mod_a:wp_scout",
      "name": "Waypoint Scout",
      "skeleton": "HUMANS.MDS",
      "guild": 1,
      "level": 5
    },
    {
      "id": "patch_mod_a:any_scout",
      "name": "AnyWorld Scout",
      "skeleton": "HUMANS.MDS",
      "guild": 1,
      "level": 5
    }
  ]
})");
  writeTextFile(modADir / "data" / "trophies.json", R"({
  "trophies": [
    {
      "id": "patch_mod_a:wolf_extra_gold",
      "target": "species:wolf",
      "talent": "unconditional",
      "grants": [{ "item_id": "base_gothic:itmi_gold", "amount": 3, "chance": 1.0 }]
    }
  ]
})");
  {
    std::ostringstream pl;
    pl << R"({"placements":[)"
       << R"({"id":"patch_mod_a:newworld_mob_)" << chestAId << R"(","placement_key":")" << firstKey << R"(","world_id":"base_gothic:newworld","kind":"mob",)"
       << R"("pos":[)" << chestAPos.x << "," << chestAPos.y << "," << chestAPos.z << R"(],"locked":false},)"
       << R"({"id":"patch_mod_a:newworld_mob_)" << chestBId << R"(","placement_key":")" << secondKey << R"(","world_id":"base_gothic:newworld","kind":"mob","locked":false},)"
       << R"({"id":"patch_mod_a:spawn_custom_scout","world_id":"base_gothic:newworld","kind":"npc",)"
       << R"("archetype_id":"patch_mod_a:custom_scout","pos":[150.0,250.0,350.0],"yaw":90.0},)"
       << R"({"id":"patch_mod_a:spawn_wp_scout","world_id":"base_gothic:newworld","kind":"npc",)"
       << R"("archetype_id":"patch_mod_a:wp_scout","waypoint":"START","yaw":223.0},)"
       << R"({"id":"patch_mod_a:spawn_any_scout","kind":"npc","archetype_id":"patch_mod_a:any_scout","pos":[200.0,250.0,400.0]})"
       << R"(]})";
    writeTextFile(modADir / "data" / "placements.json", pl.str());
  }
  {
    std::ostringstream ma;
    ma << R"({"patches":[)"
       << R"({"domain":"items","target":"base_gothic:itmw_1h_sld_sword","op":"merge","field":"damage.edge","value":77},)"
       << R"({"domain":"items","target":"base_gothic:itfo_cheese","op":"merge","field":"base_value","value":777},)"
       << R"({"domain":"trades","target":"base_gothic:b_givetradeinv_matteo","op":"array_add","field":"batches[0].grants","value":{"item_id":"base_gothic:itmw_1h_sld_sword","amount":3}},)"
       << R"({"domain":"trades","target":"base_gothic:b_givetradeinv_bosper","op":"array_add","field":"batches[0].grants","value":{"item_id":"base_gothic:itmw_1h_sld_sword","amount":2}},)"
       << R"({"domain":"trades","target":")" << latchedTradeId << R"(","op":"array_add","field":"batches[)" << latchedBatchIdx << R"(].grants","value":{"item_id":"base_gothic:itmw_1h_sld_sword","amount":1}},)"
       << R"({"domain":"trades","target":")" << repeatableTradeId << R"(","op":"array_add","field":"batches[)" << repeatableBatchIdx << R"(].grants","value":{"item_id":"base_gothic:itmw_1h_sld_sword","amount":3}},)"
       << R"({"domain":"trophies","target":"base_gothic:trophy_taught_0_0","op":"merge","set":{"talent":"unconditional","grants[0].amount":5}},)"
       << R"({"domain":"trophies","target":"base_gothic:trophy_rand_0_0_0","op":"merge","set":{"talent":"unconditional","grants":[{"item_id":"base_gothic:itmi_silverring","amount":1,"chance":1.0}]}},)"
       << R"({"domain":"trophies","target":"base_gothic:trophy_rand_0_0_1","op":"merge","set":{"talent":"unconditional","grants":[{"item_id":"base_gothic:itmw_1h_sld_sword","amount":1,"chance":1.0}]}},)"
       << R"({"domain":"trades","target":"base_gothic:b_givetradeinv_addon_samuel","op":"array_add","field":"batches[0].grants","value":{"item_id":"base_gothic:itmw_1h_sld_sword","amount":1}},)"
       << R"({"domain":"trades","target":"base_gothic:b_givetradeinv_addon_samuel","op":"array_add","field":"batches[0].grants","value":{"item_symbol":"ITFO_CHEESE","amount":2}},)"
       << R"({"domain":"npcs","target":"base_gothic:vlk_413_bosper","op":"merge","set":{"level":44,"attrs.str":111}},)"
       << R"({"domain":"npcs","target":"base_gothic:vlk_407_hakon","op":"merge","set":{"inventory":[{"item_id":"base_gothic:itfo_cheese","count":4}]}},)"
       << R"({"domain":"npcs","target":"base_gothic:mil_312_wulfgar","op":"merge","set":{"inventory":[]}},)"
       << R"({"domain":"npcs","target":"base_gothic:bau_935_bronko","op":"array_add","field":"inventory","value":{"item_id":"base_gothic:itfo_cheese","count":2}},)"
       << R"({"domain":"npcs","target":"base_gothic:vlk_410_baltram","op":"disable"},)"
       << R"({"domain":"placements","target":"base_gothic:newworld_12","op":"merge","field":"yaw","value":137.0},)"
       << R"({"domain":"dialogs","target":"base_gothic:dia_matteo_exit","op":"merge","field":"title","value":"PATCHED_MATTEO_EXIT"},)"
       << R"({"domain":"ou","target":"base_gothic:svm_1_milgreetings","op":"merge","field":"text.default","value":"PATCHED_FOR_THE_KING_UTF8"},)"
       << R"({"domain":"ou","target":"base_gothic:dia_xardas_aboutlester_15_05","op":"merge","field":"audio","value":"DIA_Xardas_KdfSecret_14_04.WAV"},)"
       << R"({"domain":"svm","target":"base_gothic:svm.1.milgreetings","op":"merge","field":"text.default","value":"SVM_PATCHED_GREET"})"
       << R"(]})";
    writeTextFile(modADir / "patches" / "mod_a.json", ma.str());
  }

  // Mod B depends on Mod A: overwrites sword edge damage (conflict!), patches mod-added trophy, chest A & disables chest B
  writeTextFile(modBDir / "mod.json", R"({
  "id": "patch_mod_b",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["patch_mod_a"],
  "patches": ["patches/mod_b.json"]
})");
  {
    std::ostringstream mb;
    mb << R"({"patches":[)"
       << R"({"domain":"items","target":"base_gothic:itmw_1h_sld_sword","op":"merge","set":{"damage.edge":99,"base_value":432}},)"
       << R"({"domain":"trophies","target":"patch_mod_a:wolf_extra_gold","op":"merge","field":"grants[0].amount","value":7},)"
       << R"({"domain":"placements","target":"patch_mod_a:newworld_mob_)" << chestAId << R"(","op":"merge","set":{)"
       << R"("pos.y":)" << (chestAPos.y + 50.0f) << R"(,"yaw":45.0,"locked":true,"key_item":"base_gothic:itmi_gold","pick_lock_combo":"LRRL",)"
       << R"("loot":[{"item_id":"base_gothic:itmw_1h_sld_sword","count":4}]}},)"
       << R"({"domain":"placements","target":"patch_mod_a:newworld_mob_)" << chestBId << R"(","op":"disable"})"
       << R"(]})";
    writeTextFile(modBDir / "patches" / "mod_b.json", mb.str());
  }

  // Codex P2 (4820522640): Add-on declaring "dependencies": ["base_gothic"] resolves cleanly
  {
    std::vector<modkit::ModManifest> ordered;
    std::map<std::string, fs::path>  dirByMod;
    std::string                      depErr;
    CHECK(modkit::discoverMods(modsRoot, {}, ordered, dirByMod, depErr, false, baseRoot) && depErr.empty());
    CHECK(ordered.size() == 3u && ordered[0].id == "base_gothic" && ordered[1].id == "patch_mod_a" && ordered[2].id == "patch_mod_b");
    (void)modkit::resolveModContentDirs(modsRoot, {}, depErr, baseRoot);
    CHECK(depErr.empty());
    modkit::ContentRegistry depReg;
    modkit::ModHost         depHost;
    std::vector<std::string> depWarn;
    CHECK(depHost.loadGamePackage(baseRoot, modsRoot, depReg, true, depWarn, depErr) && depErr.empty());
  }

  // Step 3: Mount base_gothic + mods + OPENGOTHIC_CONTENT and launch live GameSession("NEWWORLD.ZEN")
  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = modsRoot.string();
  const std::string userStr = userContent.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_CONTENT", userStr.c_str());
  setEnvVar("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());

  const char* argv[] = {
    "gothic-modkit-patches-contract",
    "-g", g2Str.c_str(),
    "--mods", modsStr.c_str(),
    "--engine-core", coreStr.c_str(),
    "-nomenu",
    "-nointro",
    };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();

  // Verify contentDirs() precedence: engine-core < base_gothic/content < mod_a < mod_b < OPENGOTHIC_CONTENT
  const auto cdirs = Resources::contentDirs();
  CHECK(!cdirs.empty() && cdirs.back() == fs::path(userStr));
  size_t posBase = size_t(-1), posCore = size_t(-1), posUser = cdirs.size() - 1u;
  for(size_t i = 0; i < cdirs.size(); ++i) {
    std::error_code ec;
    if(fs::equivalent(cdirs[i], baseRoot / "content", ec))
      posBase = i;
    else if(fs::equivalent(cdirs[i], fs::path(coreStr), ec))
      posCore = i;
    }
  CHECK(posCore != size_t(-1) && posBase != size_t(-1));
  CHECK(posCore < posBase && posBase < posUser);

  GameMusic music;
  auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
  auto* vm    = dynamic_cast<modkit::ModGameRules*>(session->rules());
  auto* sp    = vm != nullptr ? vm->storyPrograms() : nullptr;
  auto* world = session->world();
  Npc* player = session->player();
  CHECK(vm != nullptr && sp != nullptr && world != nullptr && player != nullptr);

  const auto& reg  = session->contentRegistry();
  const auto& host = session->modHost();
  CHECK(host.activeGameId() == "base_gothic");
  CHECK(!host.manifests().empty() && host.manifests()[0].id == "base_gothic");
  CHECK(host.manifests()[0].kind == modkit::ModKind::Game);

  // (1) Verify stock sword (base_gothic:itmw_1h_sld_sword) damage & price patched in GameScript
  const auto swordIdOpt  = reg.runtimeIdOfItem("base_gothic:itmw_1h_sld_sword");
  const auto cheeseIdOpt = reg.runtimeIdOfItem("base_gothic:itfo_cheese");
  const auto teethIdOpt  = reg.runtimeIdOfItem("base_gothic:itat_teeth");
  const auto goldIdOpt   = reg.runtimeIdOfItem("base_gothic:itmi_gold");
  const auto ringIdOpt   = reg.runtimeIdOfItem("base_gothic:itmi_silverring");
  const auto scoutRtOpt  = reg.runtimeIdOfNpc("patch_mod_a:custom_scout");
  const auto wpScoutOpt  = reg.runtimeIdOfNpc("patch_mod_a:wp_scout");
  const auto anyScoutOpt = reg.runtimeIdOfNpc("patch_mod_a:any_scout");
  CHECK(swordIdOpt.has_value() && cheeseIdOpt.has_value() && teethIdOpt.has_value() && goldIdOpt.has_value() && ringIdOpt.has_value());
  CHECK(scoutRtOpt.has_value() && *scoutRtOpt >= modkit::ContentRegistry::ModNpcIdBase && wpScoutOpt.has_value() && anyScoutOpt.has_value());

  // Codex P1 (4819989698) & P2 (4820353373, 4820353377): declarative mod NPC spawn, 1x inventory, and waypoint+yaw without pos
  {
    Npc* scout = world->findNpcByInstance(*scoutRtOpt);
    CHECK(scout != nullptr);
    if(scout != nullptr) {
      CHECK(scout->displayName() == "Custom Scout");
      CHECK(scout->attribute(ATR_HITPOINTSMAX) == 180);
      CHECK(scout->attribute(ATR_STRENGTH) == 40);
      CHECK(scout->itemCount(*swordIdOpt) == 1u && scout->itemCount(*cheeseIdOpt) == 3u);
      }
    modkit::RealWorldAdapter rwa(*world);
    const modkit::EntityId txId = rwa.spawnNpc("patch_mod_a:custom_scout", modkit::Vec3f{180.f, 250.f, 350.f}, "");
    Npc* txScout = world->findNpcByEntityId(txId);
    CHECK(txScout != nullptr && txScout->itemCount(*swordIdOpt) == 1u && txScout->itemCount(*cheeseIdOpt) == 3u);

    Npc* wpScout = world->findNpcByInstance(*wpScoutOpt);
    const auto* startWp = world->findPoint("START");
    CHECK(wpScout != nullptr && startWp != nullptr);
    if(wpScout != nullptr && startWp != nullptr) {
      CHECK(std::fabs(wpScout->rotation() - 223.0f) < 1.0f);
      CHECK((wpScout->position() - startWp->position()).quadLength() < 500.f * 500.f);
      }
    // Codex P2 (4820997538): world-agnostic placement (world_id == "") spawns exact 1x
    CHECK(world->findNpcByInstance(*anyScoutOpt, 0) != nullptr && world->findNpcByInstance(*anyScoutOpt, 1) == nullptr);
  }
  Item* heroSword = player->addItem(*swordIdOpt, 1u);
  CHECK(heroSword != nullptr);
  if(heroSword != nullptr) {
    CHECK(heroSword->handle().damage[DamageType::EDGE] == 99);
    CHECK(heroSword->handle().damage_total == 99);
    CHECK(heroSword->cost() == 432);
    // Regression M2: patching damage/base_value on a stock weapon must preserve stock equip requirements
    CHECK(heroSword->handle().cond_value[2] == 50);
    }

  // (2) Verify stock merchant trade patched in BOTH dialogFunction (Matteo) & settleNpcInventory (Bosper) + item price
  const auto matteoIdOpt = reg.runtimeIdOfNpc("base_gothic:vlk_416_matteo");
  const auto bosperIdOpt = reg.runtimeIdOfNpc("base_gothic:vlk_413_bosper");
  CHECK(matteoIdOpt.has_value() && bosperIdOpt.has_value());

  Npc* matteo = world->findNpcByInstance(*matteoIdOpt);
  CHECK(matteo != nullptr);
  if(matteo != nullptr) {
    // Codex P2 (4820353377): stock placement yaw patch without pos override preserves active routine point
    const auto* matteoTaWp = world->findPoint("NW_CITY_MATTEO");
    CHECK(matteoTaWp != nullptr && std::fabs(matteo->rotation() - 137.0f) < 1.0f);
    if(matteoTaWp != nullptr)
      CHECK((matteo->position() - matteoTaWp->position()).quadLength() < 2000.f * 2000.f);
    const size_t beforeSwords = matteo->itemCount(*swordIdOpt);
    const auto resMat = sp->callStoryFunction("B_GIVETRADEINV_MATTEO", matteo, player, {matteo});
    CHECK(resMat.ok);
    CHECK(matteo->itemCount(*swordIdOpt) >= beforeSwords + 3u);

    // Codex P2 (4819989687): repeatable once:false trade batch runs again on re-invoke,
    // while already-latched once:true stock trade batch is NOT re-granted.
    const auto* repTrade = reg.findTrade(repeatableTradeId);
    CHECK(repTrade != nullptr && repeatableBatchIdx < repTrade->batches.size() && !repTrade->batches[repeatableBatchIdx].once);
    const size_t beforeRep1 = matteo->itemCount(*swordIdOpt);
    const auto resRep1 = sp->callStoryFunction(repeatableFnName, matteo, player, {matteo});
    CHECK(resRep1.ok);
    const size_t afterRep1 = matteo->itemCount(*swordIdOpt);
    CHECK(afterRep1 >= beforeRep1 + 3u);
    const auto resRep2 = sp->callStoryFunction(repeatableFnName, matteo, player, {matteo});
    CHECK(resRep2.ok);
    CHECK(matteo->itemCount(*swordIdOpt) >= afterRep1 + 3u);

    {
      std::string upperLatch;
      upperLatch.reserve(latchedBatchSymbol.size());
      for(char c : latchedBatchSymbol)
        upperLatch.push_back(char(std::toupper(static_cast<unsigned char>(c))));
      CHECK(sp->globalInt(upperLatch).has_value());
      CHECK(sp->setGlobalInt(upperLatch, 1));
      const size_t beforeLatched = matteo->itemCount(*swordIdOpt);
      const auto resLatched = sp->callStoryFunction(latchedFnName, matteo, player, {matteo});
      CHECK(resLatched.ok);
      CHECK(matteo->itemCount(*swordIdOpt) == beforeLatched);
    }

    // Codex P1 (4819989682): exported base_gothic dialogs excluded from ModHost::collectDialogChoices,
    // while patched stock dialog title still applies in GameScript::dialogChoices.
    {
      CHECK(!reg.dialogsForNpc("VLK_416_MATTEO").empty());
      modkit::RealWorldAdapter rwa(*world);
      std::vector<modkit::ModDialogChoice> modChoices;
      session->modHost().collectDialogChoices(rwa, matteo->entityId(), "VLK_416_MATTEO", false, modChoices);
      session->modHost().collectDialogChoices(rwa, matteo->entityId(), "VLK_416_MATTEO", true, modChoices);
      bool sawBaseDuplicate = false;
      for(const auto& mc : modChoices) {
        if(mc.dialogId.rfind("base_gothic:", 0) == 0 || mc.dialogId.rfind("gothic:", 0) == 0)
          sawBaseDuplicate = true;
        }
      CHECK(!sawBaseDuplicate);

      const auto stockChoices = vm->dialogChoices(player->handlePtr(), matteo->handlePtr(), {}, false);
      bool sawPatchedDialogTitle = false;
      bool sawModkitBaseDup      = false;
      for(const auto& sc : stockChoices) {
        if(sc.title == "PATCHED_MATTEO_EXIT")
          sawPatchedDialogTitle = true;
        if(sc.external.rfind("modkit:base_gothic:", 0) == 0 || sc.external.rfind("modkit:gothic:", 0) == 0)
          sawModkitBaseDup = true;
        }
      CHECK(sawPatchedDialogTitle && !sawModkitBaseDup);
    }

    bool sawPatchedCheese = false;
    for(auto it = matteo->inventory().iterator(Inventory::T_Inventory); it.isValid(); ++it) {
      if(it->clsId() == *cheeseIdOpt) {
        CHECK(it->cost() == 777);
        // Regression M2: patching only base_value on a stock item must preserve its stock main_flag & on_state callback
        CHECK(it->handle().main_flag == int32_t(ITM_CAT_FOOD));
        CHECK(it->handle().on_state[0] != 0);
        sawPatchedCheese = true;
        }
      }
    CHECK(sawPatchedCheese);
    }

  // Regression M2: base_gothic exported item categories and NPC protections must match Gothic II bitmasks & DamageType indices
  {
    const auto* palArmor = reg.findItem("base_gothic:itar_pal_m");
    CHECK(palArmor != nullptr);
    if(palArmor != nullptr) {
      CHECK(palArmor->record.main_flag == int32_t(ITM_CAT_ARMOR));
      CHECK(!palArmor->stackable);
      }
    const auto* healthPot = reg.findItem("base_gothic:itpo_health_01");
    CHECK(healthPot != nullptr);
    if(healthPot != nullptr)
      CHECK(healthPot->record.main_flag == int32_t(ITM_CAT_POTION));
    const auto* fireRune = reg.findItem("base_gothic:itru_firebolt");
    CHECK(fireRune != nullptr);
    if(fireRune != nullptr)
      CHECK(fireRune->record.main_flag == int32_t(ITM_CAT_RUNE));

    const auto* troll = reg.findNpc("base_gothic:troll");
    CHECK(troll != nullptr);
    if(troll != nullptr) {
      auto pMagic = troll->protections.find("magic");
      auto pPoint = troll->protections.find("point");
      CHECK(pMagic != troll->protections.end() && pMagic->second == 250);
      CHECK(pPoint != troll->protections.end() && pPoint->second == -1);
      }
  }

  Npc* bosper = world->findNpcByInstance(*bosperIdOpt);
  CHECK(bosper != nullptr);
  if(bosper != nullptr) {
    // Codex P2 (4820353351): stock NPC constructor patch (level/attrs.str) preserves stock guild/name/HP
    CHECK(bosper->handle().level == 44);
    CHECK(bosper->attribute(ATR_STRENGTH) == 111);
    CHECK(!bosper->displayName().empty() && bosper->guild() == GIL_VLK && bosper->attribute(ATR_HITPOINTSMAX) > 0);
    bosper->setSimTier(NpcSimTier::Full);
    bosper->setProcessPolicy(NpcProcessPolicy::AiNormal);
    bosper->mutableHandle().aivar[49] = 0;
    const size_t beforeSwords = bosper->itemCount(*swordIdOpt);
    const auto resBos = sp->callStoryFunction("B_GIVETRADEINV", bosper, bosper, {bosper});
    CHECK(resBos.ok);
    const size_t afterSwords = bosper->itemCount(*swordIdOpt);
    CHECK(afterSwords >= beforeSwords + 2u);
    }

  // Codex P2 (4820522647): disabled NPC archetype suppresses unpatched stock placement
  {
    const auto baltramIdOpt = reg.runtimeIdOfNpc("base_gothic:vlk_410_baltram");
    CHECK(baltramIdOpt.has_value() && world->findNpcByInstance(*baltramIdOpt) == nullptr);
  }

  // Codex P2 (4820884420): stock NPC inventory replacement preserves equipment and clears old stock inventory
  {
    auto countInv = [](Npc* n, bool eqOnly) -> size_t {
      size_t total = 0;
      for(auto it = n->inventory().iterator(Inventory::T_Inventory); it.isValid(); ++it)
        if(it.isEquipped() == eqOnly)
          total += it.count();
      return total;
      };
    const auto hakonIdOpt   = reg.runtimeIdOfNpc("base_gothic:vlk_407_hakon");
    const auto wulfgarIdOpt = reg.runtimeIdOfNpc("base_gothic:mil_312_wulfgar");
    Npc* hakon   = hakonIdOpt ? world->findNpcByInstance(*hakonIdOpt) : nullptr;
    Npc* wulfgar = wulfgarIdOpt ? world->findNpcByInstance(*wulfgarIdOpt) : nullptr;
    CHECK(hakon != nullptr && wulfgar != nullptr);
    if(hakon != nullptr) {
      CHECK(countInv(hakon, true) >= 1u && countInv(hakon, false) == 4u && hakon->itemCount(*cheeseIdOpt) == 4u);
      }
    if(wulfgar != nullptr) {
      CHECK(countInv(wulfgar, true) >= 1u && countInv(wulfgar, false) == 0u);
      }
    // Codex P2 (4820997531): exported constructor equipment/inventory preserved on array_add
    const auto* bronkoArch = reg.findNpc("base_gothic:bau_935_bronko");
    CHECK(bronkoArch != nullptr && !bronkoArch->equipment.empty() && bronkoArch->inventory.size() >= 2u);
    const auto bronkoIdOpt = reg.runtimeIdOfNpc("base_gothic:bau_935_bronko");
    Npc* bronko = bronkoIdOpt ? world->findNpcByInstance(*bronkoIdOpt) : nullptr;
    CHECK(bronko != nullptr);
    if(bronko != nullptr)
      CHECK(countInv(bronko, true) >= 1u && bronko->itemCount(*goldIdOpt) >= 35u && bronko->itemCount(*cheeseIdOpt) == 2u);
  }

  // Codex P2 (4820522649): trade live-symbol item_symbol grants (RI_PROTFIRE02) exported & granted
  {
    const auto* samTrade = reg.findTrade("base_gothic:b_givetradeinv_addon_samuel");
    bool        sawRiSym = false;
    if(samTrade != nullptr && !samTrade->batches.empty()) {
      for(const auto& g : samTrade->batches[0].grants)
        if(g.itemSymbol == "RI_PROTFIRE02")
          sawRiSym = true;
      }
    CHECK(sawRiSym);
    const auto riProt = sp->globalInt("RI_PROTFIRE02");
    Npc*       samuel = world->addNpc("PIR_1351_ADDON_SAMUEL", "START");
    CHECK(riProt.has_value() && *riProt > 0 && samuel != nullptr);
    if(riProt.has_value() && *riProt > 0 && samuel != nullptr) {
      const auto resSam = sp->callStoryFunction("B_GIVETRADEINV_ADDON_SAMUEL", samuel, player, {samuel});
      CHECK(resSam.ok && samuel->itemCount(*cheeseIdOpt) == 2u && samuel->itemCount(*swordIdOpt) >= 1u && samuel->itemCount(*goldIdOpt) >= 100u);
      }
  }

  // (3) Verify wolf death trophy patched & read back in giveDeathTrophies
  // Also Codex P2 (4819989678 & 4820353360): patched mod-added trophy evaluated once; choice-group returns first match only
  Npc* wolf = world->addNpc("WOLF", "START");
  CHECK(wolf != nullptr);
  if(wolf != nullptr) {
    const size_t beforeTeeth = wolf->itemCount(*teethIdOpt);
    const size_t beforeGold  = wolf->itemCount(*goldIdOpt);
    wolf->changeAttribute(ATR_HITPOINTS, -wolf->attribute(ATR_HITPOINTSMAX) - 10, false);
    world->tick(50);
    CHECK(wolf->itemCount(*teethIdOpt) >= beforeTeeth + 5u);
    CHECK(wolf->itemCount(*goldIdOpt) == beforeGold + 7u);
    }
  Npc* gobbo = world->addNpc("GOBBO_GREEN", "START");
  CHECK(gobbo != nullptr);
  if(gobbo != nullptr) {
    const size_t beforeRing  = gobbo->itemCount(*ringIdOpt);
    const size_t beforeSword = gobbo->itemCount(*swordIdOpt);
    gobbo->changeAttribute(ATR_HITPOINTS, -gobbo->attribute(ATR_HITPOINTSMAX) - 10, false);
    world->tick(50);
    CHECK(gobbo->itemCount(*ringIdOpt) == beforeRing + 1u);
    CHECK(gobbo->itemCount(*swordIdOpt) == beforeSword);
    }

  // (4) Verify starting chest placement (pos, yaw, locked, key_item, pick_lock_combo, loot, disabled) in Interactive
  Interactive* foundChestA = nullptr;
  Interactive* foundChestB = nullptr;
  for(uint32_t i = 0; ; ++i) {
    Interactive* mob = world->mobsiById(i);
    if(mob == nullptr)
      break;
    if(mob->placementKey().path == firstKey)
      foundChestA = mob;
    else if(mob->placementKey().path == secondKey)
      foundChestB = mob;
    }
  CHECK(foundChestA != nullptr && foundChestB != nullptr);
  if(foundChestA != nullptr) {
    if(std::fabs(foundChestA->position().y - (chestAPos.y + 50.0f)) >= 1.0f) {
      std::fprintf(stderr, "DIAG chestA id=%u vob='%s' posY=%.2f expected=%.2f locked=%d key='%s' pick='%s' swords=%zu\n",
                   chestAId, chestAVobName.c_str(), foundChestA->position().y, chestAPos.y + 50.0f,
                   int(foundChestA->isLocked()), std::string(foundChestA->keyName()).c_str(),
                   std::string(foundChestA->pickLockCode()).c_str(),
                   foundChestA->inventory().itemCount(*swordIdOpt));
      }
    CHECK(std::fabs(foundChestA->position().y - (chestAPos.y + 50.0f)) < 1.0f);
    CHECK(foundChestA->isLocked());
    CHECK(foundChestA->keyName() == "base_gothic:itmi_gold");
    CHECK(foundChestA->pickLockCode() == "LRRL");
    CHECK(foundChestA->inventory().itemCount(*swordIdOpt) == 4u);
    }
  if(foundChestB != nullptr) {
    if(!foundChestB->startItems().empty() || !foundChestB->inventory().isEmpty()) {
      std::fprintf(stderr, "DIAG chestB id=%u vob='%s' locked=%d startItems='%s' invEmpty=%d\n",
                   chestBId, chestBVobName.c_str(), int(foundChestB->isLocked()),
                   std::string(foundChestB->startItems()).c_str(),
                   int(foundChestB->inventory().isEmpty()));
      }
    CHECK(!foundChestB->isLocked());
    CHECK(foundChestB->startItems().empty());
    CHECK(foundChestB->inventory().isEmpty());
    }

  // (5) Verify OU & SVM localization strings patched while preserving original .WAV audio cue
  CHECK(session->messageByName("SVM_1_MILGreetings") == "PATCHED_FOR_THE_KING_UTF8");
  const auto* ouEntry = reg.findString("base_gothic:svm_1_milgreetings");
  CHECK(ouEntry != nullptr && ouEntry->audio == "SVM_1_MILGreetings.WAV");
  CHECK(session->messageFromSvm("$MILGreetings", 1) == "SVM_PATCHED_GREET");
  // Codex P2 (4820522653): patched OU audio cue propagates to resolveOutputAudioCue & messageTime
  const uint32_t origCueMs    = uint32_t(Resources::loadSoundBuffer("DIA_Xardas_ABOUTLESTER_15_05.WAV").timeLength());
  const uint32_t patchedCueMs = uint32_t(Resources::loadSoundBuffer("DIA_Xardas_KdfSecret_14_04.WAV").timeLength());
  CHECK(vm->resolveOutputAudioCue("DIA_Xardas_ABOUTLESTER_15_05") == "DIA_Xardas_KdfSecret_14_04.WAV");
  CHECK(patchedCueMs > origCueMs && session->messageTime("DIA_Xardas_ABOUTLESTER_15_05") == patchedCueMs);

  // (6) Verify multi-mod conflict provenance & ModHub badge in G2 session
  CHECK(reg.patchConflicts().size() == 1u);
  {
    modkit::HeadlessWorldAdapter g2HubWorld(reg);
    g2HubWorld.addActor("HERO", true);
    session->modHost().openModHub(g2HubWorld);
    bool g2SawConflictBadge = false;
    if(g2HubWorld.activePanel().has_value() && !g2HubWorld.activePanel()->body.empty()) {
      for(const auto& opt : g2HubWorld.activePanel()->body[0].options) {
        if(opt.id == "mods" && opt.badge.find("(1!)") != std::string::npos)
          g2SawConflictBadge = true;
        }
      }
    CHECK(g2SawConflictBadge);
  }

  // Verify a complete save with the active game and its registry.
  session->modHost().stateStore().modifyReputation("gothic:blacksmiths", 25);
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter w(saveBytes);
    Serialize fout(w);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "M2 Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  std::string savedManifest;
  std::string savedRep;
  {
    Tempest::MemReader r(saveBytes);
    Serialize fin(r);
    CHECK(fin.setEntry("mods/manifest.json"));
    fin.read(savedManifest);
    CHECK(fin.setEntry("mods/reputation.json"));
    fin.read(savedRep);
  }
  CHECK(savedManifest.find("\"game_id\":\"base_gothic\"") != std::string::npos);
  CHECK(savedManifest.find("\"npc_registry_map\"") != std::string::npos);
  CHECK(savedManifest.find("\"base_gothic:itmw_1h_sld_sword\"") != std::string::npos);

  CHECK(modkit::ContentRegistry::manifestHasNpcRegistryMap(savedManifest));
  // A removed item must still consume its entire record.
  {
    std::vector<uint8_t> streamBytes;
    {
      Tempest::MemWriter w(streamBytes);
      Serialize fout(w);
      fout.setEntry("items");
      uint32_t symSword = *swordIdOpt;
      ItemRecord itemRecord{};
      itemRecord.name        = "Меч";
      itemRecord.description = "Опис";
      itemRecord.value       = 123;
      fout.write(symSword, itemRecord);

      uint32_t missingSym = modkit::ContentRegistry::ModItemIdBase + 7777u;
      ItemRecord remRec{};
      remRec.name = "RemovedModSword";
      uint32_t sentinel = 0xC0FFEE42u;
      fout.write(missingSym, remRec, sentinel);
    }
    Tempest::MemReader r(streamBytes);
    Serialize fin(r);
    CHECK(fin.setEntry("items"));

    Item scratchItem(*world, *swordIdOpt, Item::T_Inventory);
    uint32_t kindLoaded = 0;
    auto loadedItem = vm->loadItem(fin, scratchItem, kindLoaded);
    CHECK(loadedItem != nullptr && loadedItem->name == "Меч" && loadedItem->description == "Опис");

    uint32_t remKind = 0;
    auto loadedMissing = vm->loadItem(fin, scratchItem, remKind);
    CHECK(loadedMissing != nullptr && remKind == uint32_t(-1));
    uint32_t sentinelOut = 0;
    fin.read(sentinelOut);
    CHECK(sentinelOut == 0xC0FFEE42u);
  }

  // Also verify Gothic::messageAudio & Gothic::messageTime on active game session (Codex P2 4820522653)
  gothic.startLoad("", [&](std::unique_ptr<GameSession>&&) { return std::move(session); });
  while(gothic.checkLoading() == Gothic::LoadState::Loading)
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK(gothic.finishLoading());
  CHECK(gothic.messageAudio("DIA_Xardas_ABOUTLESTER_15_05") == "DIA_Xardas_KdfSecret_14_04.WAV");
  CHECK(gothic.messageTime("DIA_Xardas_ABOUTLESTER_15_05") == patchedCueMs);
  gothic.startLoad("", [](std::unique_ptr<GameSession>&&) -> std::unique_ptr<GameSession> { return nullptr; });
  while(gothic.checkLoading() == Gothic::LoadState::Loading)
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK(gothic.finishLoading());

  {
    Tempest::MemReader reader(saveBytes);
    Serialize in(reader);
    auto reloaded = std::make_unique<GameSession>(in);
    CHECK(reloaded->takeModLoadWarning().empty());
    CHECK(reloaded->player() && reloaded->player()->itemCount(*swordIdOpt) >= 1u);
    CHECK(reloaded->modHost().stateStore().reputation("base_gothic:blacksmiths") == 25);
    CHECK(reloaded->modHost().stateStore().reputation("gothic:blacksmiths") == 25);
    CHECK(reloaded->world() && reloaded->world()->findNpcByInstance(*matteoIdOpt) != nullptr);
    CHECK(reloaded->modHost().hasSavedNpcRemap());
    CHECK(reloaded->remapSavedNpcId(modkit::ContentRegistry::ModNpcIdBase + 9999u) == uint32_t(-1));
  }
  std::cout << "PASS: Live G2 base_gothic + patches/*.json runtime hooks & current saves\n";
  }

} // namespace

int testRound5PatchRegressions(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg);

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

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_patches_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);

    if(!g2Only) {
      testCanonicalAliasingAndSaveCompare();
      testAll17DomainsPatchesAndModHub(repoRoot, tmpRoot);
      testAdversarialBoundaryProbes();
      testFrozenLookupParityAndReload();
      testCodexReviewRegressions(tmpRoot);
      }
    if(!g2Path.empty()) {
      testG2BaseAndRuntimePatches(repoRoot, tmpRoot, g2Path);
      failCount += testRound5PatchRegressions(repoRoot, tmpRoot, g2Path);
      }
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-patches-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M2 MODKIT PATCHES CONTRACT TESTS PASSED\n";
  return 0;
  }
