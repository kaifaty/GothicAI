// Phase M6c contract:
// 1. Mod Hub "provenance" ("Patches & Conflicts") tab, prefix conflict detection,
//    no hiding of patchHistory when conflicts exist, domain/conflicts filters, and
//    strict UiLimits::MaxPanelNodes (96) / UiLimits::MaxListItems (48) budget under 65+ patches.
// 2. ContentRegistry::reloadDataPreservingRuntimeIds + ModHost::reloadData:
//    live reload of items/patches/rules/strings/ui/scripts preserving runtimeId + ModState + ModHub,
//    explicit ai/*.json WorldPack note, and atomic structural rejection recommending `mod reload --full`.
// 3. `mod reload --check`: ModHost::previewReload agrees with a real reload of a separate copy,
//    names the edit to blame and leaves data, ids, scripts and ModState alone.
// 4. Marvin command dispatch: `mod reload`, `mod reload --data`, `mod reload --full`, `mod reload --check`,
//    and `mod reload --invalid` returning syntax error without mutating state.

#include "game/gamehost.h"
#include "marvin.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/modui.h"
#include "modkit/worldadapter.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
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

void writeFile(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out) {
    std::cerr << "Failed to write " << p << "\n";
    std::exit(2);
    }
  out << content;
  }

size_t countNodes(const std::vector<modkit::UiNode>& nodes) {
  size_t total = 0;
  for(const auto& n : nodes) {
    ++total;
    total += countNodes(n.children);
    }
  return total;
  }

const modkit::UiNode* findNodeById(const std::vector<modkit::UiNode>& nodes, std::string_view id) {
  for(const auto& n : nodes) {
    if(n.id == id)
      return &n;
    if(const auto* found = findNodeById(n.children, id))
      return found;
    }
  return nullptr;
  }

const modkit::UiNode* findCardByTitlePrefix(const std::vector<modkit::UiNode>& nodes, std::string_view prefix) {
  for(const auto& n : nodes) {
    if(n.kind == modkit::UiNodeKind::Card && n.title.rfind(prefix, 0) == 0)
      return &n;
    if(const auto* found = findCardByTitlePrefix(n.children, prefix))
      return found;
    }
  return nullptr;
  }

void testModHubProvenanceAndNodeBudget(const fs::path& tmpRoot) {
  using namespace modkit;

  const fs::path gameDir = tmpRoot / "prov_game";
  const fs::path modsDir = tmpRoot / "prov_mods";
  fs::create_directories(gameDir);
  fs::create_directories(modsDir);

  writeFile(gameDir / "mod.json", R"({
    "id": "prov_game",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "kind": "game",
    "title": "Provenance Test Game",
    "game": {
      "entry_world": "test.zen",
      "player_archetype": "prov_game:hero"
    },
    "data": ["data/items.json", "data/recipes.json", "data/rules.json", "data/npcs.json", "data/worlds.json"]
  })");
  writeFile(gameDir / "data/worlds.json", R"({
    "worlds": [{ "id": "prov_game:w_main", "zen": "test.zen", "name": "Test", "start_point": [0, 0, 0] }]
  })");
  writeFile(gameDir / "data/npcs.json", R"({
    "npcs": [{ "id": "prov_game:hero", "name": "Hero", "level": 1 }]
  })");
  writeFile(gameDir / "data/items.json", R"({
    "items": [
      { "id": "prov_game:sword", "name": "Sword", "category": "weapon_1h", "base_value": 100, "damage": { "edge": 40, "blunt": 5 } },
      { "id": "prov_game:ore", "name": "Ore", "category": "misc", "base_value": 10 },
      { "id": "prov_game:ingot", "name": "Ingot", "category": "misc", "base_value": 25 }
    ]
  })");
  writeFile(gameDir / "data/recipes.json", R"({
    "recipes": [{
      "id": "prov_game:rec_sword",
      "title": "Forge Sword",
      "station_scheme": "BSANVIL",
      "ingredients": [{ "item": "prov_game:ore", "count": 1 }],
      "outputs": [{ "item": "prov_game:sword", "count": 1 }]
    }]
  })");
  writeFile(gameDir / "data/rules.json", R"({
    "rules": { "id": "prov_game:rules", "lp_per_level": 10 }
  })");

  // Mod A sets `damage` (parent), adds ingredient `ingot`, sets rules `lp_per_level`.
  writeFile(modsDir / "mod_a/mod.json", R"({
    "id": "mod_a",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "patches": ["patches/a.json"]
  })");
  writeFile(modsDir / "mod_a/patches/a.json", R"({
    "patches": [
      { "domain": "items", "target": "prov_game:sword", "op": "set", "field": "damage", "value": { "edge": 50, "blunt": 10 } },
      { "domain": "recipes", "target": "prov_game:rec_sword", "op": "add_ingredient", "item": "prov_game:ingot", "count": 2 },
      { "domain": "rules", "target": "prov_game:rules", "op": "merge", "set": { "lp_per_level": 12 } }
    ]
  })");

  // Mod B conflicts on `damage.edge` (prefix conflict with `damage`!), removes `ingot` ingredient (`ingredients[prov_game:ingot]`),
  // and edits an unrelated field `base_value` (non-conflict).
  writeFile(modsDir / "mod_b/mod.json", R"({
    "id": "mod_b",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "load_after": ["mod_a"],
    "patches": ["patches/b.json"]
  })");
  writeFile(modsDir / "mod_b/patches/b.json", R"({
    "patches": [
      { "domain": "items", "target": "prov_game:sword", "op": "merge", "set": { "damage": { "edge": 65 }, "base_value": 180 } },
      { "domain": "recipes", "target": "prov_game:rec_sword", "op": "remove_ingredient", "item": "prov_game:ingot" }
    ]
  })");

  ContentRegistry reg;
  ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(gameDir, modsDir, reg, warnings, err));
  if(!err.empty())
    std::cerr << "loadStandaloneGame err: " << err << "\n";

  const auto conflicts = reg.patchConflicts();
  CHECK(conflicts.size() == 2u);
  bool sawPrefixConflict = false;
  bool sawIngredientConflict = false;
  for(const auto& c : conflicts) {
    if(c.domain == "items" && c.targetId == "prov_game:sword" && c.field == "damage.edge" &&
       c.previousModId == "mod_a" && c.modId == "mod_b")
      sawPrefixConflict = true;
    if(c.domain == "recipes" && c.targetId == "prov_game:rec_sword" &&
       c.field == "ingredients[prov_game:ingot]" &&
       c.previousModId == "mod_a" && c.modId == "mod_b")
      sawIngredientConflict = true;
    }
  CHECK(sawPrefixConflict);
  CHECK(sawIngredientConflict);

  HeadlessWorldAdapter world(reg);
  world.addActor("HERO", true);
  host.openModHub(world);
  CHECK(world.activePanel().has_value());

  // Verify 4-tab strip includes "provenance" with conflict badge.
  const UiNode* hubTabs = findNodeById(world.activePanel()->body, "hub_tab");
  CHECK(hubTabs != nullptr);
  CHECK(hubTabs != nullptr && hubTabs->options.size() == 4u);
  bool hasProvenanceTab = false;
  if(hubTabs != nullptr) {
    for(const auto& opt : hubTabs->options) {
      if(opt.id == "provenance" && opt.badge.find("2!") != std::string::npos)
        hasProvenanceTab = true;
      }
    }
  CHECK(hasProvenanceTab);

  // Switch to "mods" tab: BOTH Patch Conflicts AND Patch Provenance must be shown (not hidden by else-if!).
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("mods"));
  CHECK(world.activePanel().has_value());
  CHECK(findCardByTitlePrefix(world.activePanel()->body, "Patch Conflicts (2)") != nullptr);
  CHECK(findCardByTitlePrefix(world.activePanel()->body, "Patch Provenance (") != nullptr);
  CHECK(countNodes(world.activePanel()->body) <= UiLimits::MaxPanelNodes);

  // Switch to "provenance" tab and inspect controls + filtering + detail card.
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("provenance"));
  CHECK(world.activePanel().has_value());
  CHECK(countNodes(world.activePanel()->body) <= UiLimits::MaxPanelNodes);
  const UiNode* domainFilter = findNodeById(world.activePanel()->body, "patch_domain_filter");
  const UiNode* onlyConfToggle = findNodeById(world.activePanel()->body, "patch_only_conflicts");
  const UiNode* patchList = findNodeById(world.activePanel()->body, "patch_list");
  CHECK(domainFilter != nullptr);
  CHECK(onlyConfToggle != nullptr);
  CHECK(patchList != nullptr);
  CHECK(patchList != nullptr && patchList->options.size() == reg.patchHistory().size());

  // Toggle Conflicts Only -> list shrinks to 2 conflicts, detail card shows Conflict Detail & load_after tip.
  host.dispatchPanelChange(world, "gothic:mod_hub", "patch_only_conflicts", "toggle", true);
  patchList = findNodeById(world.activePanel()->body, "patch_list");
  CHECK(patchList != nullptr && patchList->options.size() == 2u);
  const UiNode* detailCard = findCardByTitlePrefix(world.activePanel()->body, "Conflict Detail");
  CHECK(detailCard != nullptr);
  bool sawOverwrite = false;
  bool sawTip = false;
  if(detailCard != nullptr) {
    for(const auto& child : detailCard->children) {
      if(child.label == "Overwrite" && child.value == "mod_a -> mod_b")
        sawOverwrite = true;
      if(child.kind == UiNodeKind::Text && child.text.find("load_after") != std::string::npos)
        sawTip = true;
      }
    }
  CHECK(sawOverwrite);
  CHECK(sawTip);

  // Filter by domain "recipes" while Conflicts Only is active -> exactly 1 conflict.
  host.dispatchPanelChange(world, "gothic:mod_hub", "patch_domain_filter", "tabs", std::string("recipes"));
  patchList = findNodeById(world.activePanel()->body, "patch_list");
  CHECK(patchList != nullptr && patchList->options.size() == 1u);

  // Stress test with 65 patch edits: verify node budget <= 96 and list items <= 48!
  const fs::path stressMods = tmpRoot / "stress_mods";
  fs::create_directories(stressMods);
  std::string itemsJson = "{\"items\":[";
  std::string patchAJson = "{\"patches\":[";
  std::string patchBJson = "{\"patches\":[";
  for(int i = 0; i < 65; ++i) {
    if(i > 0) {
      itemsJson += ",";
      patchAJson += ",";
      patchBJson += ",";
      }
    const std::string id = "prov_game:item_" + std::to_string(i);
    itemsJson += "{\"id\":\"" + id + "\",\"name\":\"Item " + std::to_string(i) + "\",\"category\":\"misc\",\"base_value\":10}";
    patchAJson += "{\"domain\":\"items\",\"target\":\"" + id + "\",\"op\":\"set\",\"field\":\"base_value\",\"value\":20}";
    patchBJson += "{\"domain\":\"items\",\"target\":\"" + id + "\",\"op\":\"set\",\"field\":\"base_value\",\"value\":30}";
    }
  itemsJson += "]}";
  patchAJson += "]}";
  patchBJson += "]}";
  writeFile(gameDir / "data/items.json", itemsJson);
  writeFile(stressMods / "s_a/mod.json", R"({"id":"s_a","version":"1.0.0","sdk_api":"^4.0","patches":["patches/p.json"]})");
  writeFile(stressMods / "s_a/patches/p.json", patchAJson);
  writeFile(stressMods / "s_b/mod.json", R"({"id":"s_b","version":"1.0.0","sdk_api":"^4.0","load_after":["s_a"],"patches":["patches/p.json"]})");
  writeFile(stressMods / "s_b/patches/p.json", patchBJson);

  // Re-write recipes.json without deleted items so freeze succeeds.
  writeFile(gameDir / "data/recipes.json", R"({"recipes":[]})");

  ContentRegistry stressReg;
  ModHost stressHost;
  warnings.clear();
  err.clear();
  CHECK(stressHost.loadStandaloneGame(gameDir, stressMods, stressReg, warnings, err));
  CHECK(stressReg.patchHistory().size() == 130u);
  CHECK(stressReg.patchConflicts().size() == 65u);

  HeadlessWorldAdapter stressWorld(stressReg);
  stressWorld.addActor("HERO", true);
  stressHost.openModHub(stressWorld);
  stressHost.dispatchPanelChange(stressWorld, "gothic:mod_hub", "hub_tab", "tabs", std::string("provenance"));
  CHECK(stressWorld.activePanel().has_value());
  const size_t stressNodes = countNodes(stressWorld.activePanel()->body);
  CHECK(stressNodes <= UiLimits::MaxPanelNodes);
  const UiNode* stressList = findNodeById(stressWorld.activePanel()->body, "patch_list");
  CHECK(stressList != nullptr && stressList->options.size() == UiLimits::MaxListItems);

  // Also check "mods" tab under 65 conflicts stays <= 96 nodes.
  stressHost.dispatchPanelChange(stressWorld, "gothic:mod_hub", "hub_tab", "tabs", std::string("mods"));
  CHECK(countNodes(stressWorld.activePanel()->body) <= UiLimits::MaxPanelNodes);

  std::cout << "PASS: ModHub provenance inspector, prefix/ingredient conflicts & node budget ("
            << stressNodes << "/" << UiLimits::MaxPanelNodes << " nodes under 130 edits)\n";
  }

void testReloadDataPreservingRuntimeIdsAndStructuralReject(const fs::path& tmpRoot) {
  using namespace modkit;

  const fs::path gameDir = tmpRoot / "reload_game";
  const fs::path modsDir = tmpRoot / "reload_mods";
  fs::create_directories(gameDir);
  fs::create_directories(modsDir);

  writeFile(gameDir / "mod.json", R"({
    "id": "reload_game",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "kind": "game",
    "title": "Reload Test Game",
    "game": {
      "entry_world": "valley.zen",
      "player_archetype": "reload_game:hero"
    },
    "data": [
      "data/worlds.json",
      "data/npcs.json",
      "data/items.json",
      "data/spells.json",
      "data/rules.json",
      "data/strings.json"
    ],
    "ui": ["ui/hud.json"]
  })");
  writeFile(gameDir / "data/worlds.json", R"({
    "worlds": [{ "id": "reload_game:valley", "zen": "valley.zen", "name": "Valley", "start_point": [0, 0, 0] }]
  })");
  writeFile(gameDir / "data/npcs.json", R"({
    "factions": [{ "id": "reload_game:guards", "name": "Guards" }],
    "npcs": [{ "id": "reload_game:hero", "name": "Hero", "level": 1 }]
  })");
  writeFile(gameDir / "data/items.json", R"({
    "items": [
      { "id": "reload_game:blade", "name": "Iron Blade", "category": "weapon_1h", "base_value": 100, "damage": { "edge": 30 } },
      { "id": "reload_game:potion", "name": "Small Potion", "category": "potion", "base_value": 25 }
    ]
  })");
  writeFile(gameDir / "data/spells.json", R"({
    "spells": [
      { "id": "reload_game:spark", "name": "Spark", "mana_cost": 5, "base_damage": 20 }
    ]
  })");
  writeFile(gameDir / "data/rules.json", R"({
    "rules": { "id": "reload_game:rules", "lp_per_level": 10 }
  })");
  writeFile(gameDir / "data/strings.json", R"({
    "strings": [{ "id": "reload_game:greeting", "text": "Old Greeting" }]
  })");
  writeFile(gameDir / "ui/hud.json", R"({
    "ui_screens": [{
      "id": "reload_game:title_screen",
      "title": "Old Title",
      "root": []
    }]
  })");
  writeFile(gameDir / "ai/world.json", R"({ "world": "valley" })");

  writeFile(modsDir / "addon_a/mod.json", R"({
    "id": "addon_a",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "patches": ["patches/balance.json"],
    "scripts": ["scripts/main.luau"]
  })");
  writeFile(modsDir / "addon_a/patches/balance.json", R"({
    "patches": [
      { "domain": "items", "target": "reload_game:blade", "op": "merge", "set": { "damage": { "edge": 45 } } }
    ]
  })");
  writeFile(modsDir / "addon_a/scripts/main.luau", R"(
    hooks.register("trade.quote", function(ctx)
      return ctx.base_price * 2
    end)
  )");

  ContentRegistry reg;
  ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(gameDir, modsDir, reg, warnings, err));

  CHECK(reg.factions().size() == 1 && reg.findFaction("reload_game:guards") != nullptr);
  const auto* bladeBefore = reg.findItem("reload_game:blade");
  const auto* potionBefore = reg.findItem("reload_game:potion");
  const auto* heroBefore = reg.findNpc("reload_game:hero");
  const auto* sparkBefore = reg.findSpell("reload_game:spark");
  CHECK(bladeBefore != nullptr && potionBefore != nullptr && heroBefore != nullptr && sparkBefore != nullptr);
  const uint32_t bladeRid = bladeBefore->runtimeId;
  const uint32_t potionRid = potionBefore->runtimeId;
  const uint32_t heroRid = heroBefore->runtimeId;
  const int32_t sparkRid = sparkBefore->runtimeId;
  CHECK(bladeBefore->record.damage[2] == 45 && bladeBefore->record.damage_total == 45);
  CHECK(reg.rules().lpPerLevel == 10);
  CHECK(reg.findStringText("reload_game:greeting") == "Old Greeting");
  CHECK(reg.findUiScreen("reload_game:title_screen") != nullptr &&
        reg.findUiScreen("reload_game:title_screen")->title == "Old Title");

  // Persist ModState value and open Mod Hub on "provenance" tab before reloading.
  host.stateStore().set("addon_a", "progress", int64_t(42));
  HeadlessWorldAdapter world(reg);
  const EntityId heroEnt = world.addActor("HERO", true);
  const EntityId traderEnt = world.addActor("TRADER", false);
  CHECK(host.evaluateTradeQuote(world, heroEnt, traderEnt, ItemUid{1}, 100, true) == 200);

  host.openModHub(world);
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("provenance"));

  // Mutate items, patches, rules, strings, UI, and Luau script on disk (also add a new item!).
  writeFile(gameDir / "data/items.json", R"({
    "items": [
      { "id": "reload_game:blade", "name": "Tempered Blade", "category": "weapon_1h", "base_value": 150, "damage": { "edge": 35 } },
      { "id": "reload_game:potion", "name": "Small Potion", "category": "potion", "base_value": 25 },
      { "id": "reload_game:ring", "name": "New Ring", "category": "ring", "base_value": 500 }
    ]
  })");
  writeFile(modsDir / "addon_a/patches/balance.json", R"({
    "patches": [
      { "domain": "items", "target": "reload_game:blade", "op": "merge", "set": { "damage": { "edge": 88 } } }
    ]
  })");
  writeFile(gameDir / "data/rules.json", R"({
    "rules": { "id": "reload_game:rules", "lp_per_level": 18 }
  })");
  writeFile(gameDir / "data/strings.json", R"({
    "strings": [{ "id": "reload_game:greeting", "text": "Updated Greeting" }]
  })");
  writeFile(gameDir / "ui/hud.json", R"({
    "ui_screens": [{
      "id": "reload_game:title_screen",
      "title": "Updated Title",
      "root": []
    }]
  })");
  writeFile(modsDir / "addon_a/scripts/main.luau", R"(
    hooks.register("trade.quote", function(ctx)
      return ctx.base_price * 3
    end)
  )");

  // Wire adapter reload handler and trigger reload through Mod Hub's "reload_data" button!
  std::string reloadReport;
  bool reloadCalled = false;
  world.setReloadDataHandler([&](std::string& rep) {
    reloadCalled = true;
    std::vector<std::string> w;
    bool reqFull = false;
    const bool ok = host.reloadData(reg, modsDir, w, rep, &reqFull);
    reloadReport = rep;
    return ok;
    });
  host.dispatchPanelAction(world, "gothic:mod_hub", "reload_data");
  CHECK(reloadCalled);
  CHECK(reloadReport.find("Reloaded data & scripts") != std::string::npos);
  CHECK(reloadReport.find("ai/*.json") != std::string::npos);

  // Verify runtimeIds preserved, new item got a non-colliding ID, and live values updated!
  CHECK(reg.factions().size() == 1 && reg.findFaction("reload_game:guards") != nullptr);
  const auto* bladeAfter = reg.findItem("reload_game:blade");
  const auto* potionAfter = reg.findItem("reload_game:potion");
  const auto* ringAfter = reg.findItem("reload_game:ring");
  const auto* heroAfter = reg.findNpc("reload_game:hero");
  const auto* sparkAfter = reg.findSpell("reload_game:spark");
  CHECK(bladeAfter != nullptr && bladeAfter->runtimeId == bladeRid);
  CHECK(potionAfter != nullptr && potionAfter->runtimeId == potionRid);
  CHECK(ringAfter != nullptr && ringAfter->runtimeId != bladeRid && ringAfter->runtimeId != potionRid);
  CHECK(heroAfter != nullptr && heroAfter->runtimeId == heroRid);
  CHECK(sparkAfter != nullptr && sparkAfter->runtimeId == sparkRid);

  CHECK(bladeAfter->record.name == "Tempered Blade");
  CHECK(bladeAfter->record.damage[2] == 88 && bladeAfter->record.damage_total == 88);
  CHECK(reg.rules().lpPerLevel == 18);
  CHECK(reg.findStringText("reload_game:greeting") == "Updated Greeting");
  CHECK(reg.findUiScreen("reload_game:title_screen") != nullptr &&
        reg.findUiScreen("reload_game:title_screen")->title == "Updated Title");
  CHECK(host.evaluateTradeQuote(world, heroEnt, traderEnt, ItemUid{1}, 100, true) == 300);

  // Verify ModState & open Mod Hub tab preserved!
  const auto savedVal = host.stateStore().get("addon_a", "progress");
  CHECK(savedVal.has_value() && std::holds_alternative<int64_t>(*savedVal) && std::get<int64_t>(*savedVal) == 42);
  CHECK(world.activePanel().has_value());
  const UiNode* tabAfter = findNodeById(world.activePanel()->body, "hub_tab");
  CHECK(tabAfter != nullptr && tabAfter->selected == "provenance");

  // Structural reject 1: Adding a new world must fail cleanly & recommend `mod reload --full` without mutating registry.
  writeFile(gameDir / "data/worlds.json", R"({
    "worlds": [
      { "id": "reload_game:valley", "zen": "valley.zen", "name": "Valley", "start_point": [0, 0, 0] },
      { "id": "reload_game:cavern", "zen": "cavern.zen", "name": "Cavern", "start_point": [10, 0, 10] }
    ]
  })");
  std::string structReport;
  bool requiresFull = false;
  warnings.clear();
  CHECK(!host.reloadData(reg, modsDir, warnings, structReport, &requiresFull));
  CHECK(requiresFull);
  CHECK(structReport.find("mod reload --full") != std::string::npos);
  CHECK(reg.worlds().size() == 1u);

  // Restore worlds.json, then test Structural reject 2: Removing an existing item archetype.
  writeFile(gameDir / "data/worlds.json", R"({
    "worlds": [{ "id": "reload_game:valley", "zen": "valley.zen", "name": "Valley", "start_point": [0, 0, 0] }]
  })");
  writeFile(gameDir / "data/items.json", R"({
    "items": [
      { "id": "reload_game:blade", "name": "Tempered Blade", "category": "weapon_1h", "base_value": 150, "damage": { "edge": 35 } }
    ]
  })");
  structReport.clear();
  requiresFull = false;
  CHECK(!host.reloadData(reg, modsDir, warnings, structReport, &requiresFull));
  CHECK(requiresFull);
  CHECK(structReport.find("mod reload --full") != std::string::npos);
  // Live registry remained completely intact!
  CHECK(reg.findItem("reload_game:potion") != nullptr && reg.findItem("reload_game:potion")->runtimeId == potionRid);
  CHECK(reg.findItem("reload_game:ring") != nullptr);

  // Restore items.json, then test transactional rollback on broken script during reloadData:
  writeFile(gameDir / "data/items.json", R"({
    "items": [
      { "id": "reload_game:blade", "name": "Tempered Blade", "category": "weapon_1h", "base_value": 150, "damage": { "edge": 35 } },
      { "id": "reload_game:potion", "name": "Small Potion", "category": "potion", "base_value": 25 },
      { "id": "reload_game:ring", "name": "New Ring", "category": "ring", "base_value": 500 }
    ]
  })");
  writeFile(modsDir / "addon_a/patches/balance.json", R"({
    "patches": [
      { "domain": "items", "target": "reload_game:blade", "op": "merge", "set": { "damage": { "edge": 999 } } }
    ]
  })");
  // Test transactional rollback when staged script writes ModState before raising a runtime error:
  writeFile(modsDir / "addon_a/scripts/main.luau", R"(
    state.set("progress", 999)
    error("boom during init")
  )");
  structReport.clear();
  requiresFull = false;
  CHECK(!host.reloadData(reg, modsDir, warnings, structReport, &requiresFull));
  CHECK(structReport.find("rolled back") != std::string::npos);
  // Live registry, live scripts, AND ModState must all remain completely unchanged!
  CHECK(reg.findItem("reload_game:blade")->record.damage[2] == 88);
  CHECK(host.evaluateTradeQuote(world, heroEnt, traderEnt, ItemUid{1}, 100, true) == 300);
  CHECK(reg.factions().size() == 1 && reg.findFaction("reload_game:guards") != nullptr);
  CHECK(reg.findItem("reload_game:blade")->runtimeId == bladeRid);
  const auto rolledBackVal = host.stateStore().get("addon_a", "progress");
  CHECK(rolledBackVal.has_value() && std::holds_alternative<int64_t>(*rolledBackVal) &&
        std::get<int64_t>(*rolledBackVal) == 42);

  // Restore valid script, then test state_schema change rejection (must not relabel preserved state without migration):
  writeFile(modsDir / "addon_a/scripts/main.luau", R"(
    hooks.register("trade.quote", function(ctx)
      return ctx.base_price * 3
    end)
  )");
  writeFile(modsDir / "addon_a/mod.json", R"({
    "id": "addon_a",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "state_schema": 2,
    "patches": ["patches/balance.json"],
    "scripts": ["scripts/main.luau"]
  })");
  structReport.clear();
  requiresFull = false;
  CHECK(!host.reloadData(reg, modsDir, warnings, structReport, &requiresFull));
  CHECK(requiresFull);
  CHECK(structReport.find("state_schema") != std::string::npos);
  CHECK(host.stateStore().schemaOf("addon_a") == 1u);
  CHECK(reg.findItem("reload_game:blade")->record.damage[2] == 88);

  // Restore valid manifest, then verify #2191: changing equip_effects during `--data` reload is rejected cleanly.
  writeFile(modsDir / "addon_a/mod.json", R"({
    "id": "addon_a",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "state_schema": 1,
    "patches": ["patches/balance.json"],
    "scripts": ["scripts/main.luau"]
  })");
  writeFile(gameDir / "data/items.json", R"({
    "items": [
      { "id": "reload_game:blade", "name": "Tempered Blade", "category": "weapon_1h", "base_value": 150, "damage": { "edge": 35 } },
      { "id": "reload_game:potion", "name": "Small Potion", "category": "potion", "base_value": 25 },
      {
        "id": "reload_game:ring",
        "name": "New Ring",
        "category": "ring",
        "base_value": 500,
        "effects": {
          "equip_effects": [{ "type": "stat_delta", "stat": "str", "amount": 5 }]
        }
      }
    ]
  })");
  {
    std::vector<std::string> equipWarn;
    std::string equipReport;
    bool equipReqFull = false;
    const bool equipOk = host.reloadData(reg, modsDir, equipWarn, equipReport, &equipReqFull);
    CHECK(!equipOk);
    CHECK(equipReqFull);
    CHECK(equipReport.find("equip/unequip effects") != std::string::npos);
    }

  // Issue #2191: StatusEffectSystem::pruneDefs blocks new apply() for removed statuses while keeping active instances alive.
  {
    StatusSpec tempSpec{};
    tempSpec.id         = "reload_game:temp_buff";
    tempSpec.durationMs = 5000;
    CHECK(world.registerStatusDef(tempSpec));
    CHECK(world.applyStatus(heroEnt, "reload_game:temp_buff") == 0u);
    CHECK(world.hasStatus(heroEnt, "reload_game:temp_buff"));
    host.syncStatusDefs(world); // prunes "reload_game:temp_buff" (not in activeRegistry/mods)
    CHECK(world.hasStatus(heroEnt, "reload_game:temp_buff")); // active instance preserved!
    CHECK(world.applyStatus(traderEnt, "reload_game:temp_buff") == 5u); // UnknownDef for new applications!
    }

  // A mod directory without a game still supplies the legacy faction aliases.
  const auto catalog = tmpRoot / "catalog";
  writeFile(catalog / "addon/mod.json", R"({"id":"addon","version":"1.0.0","sdk_api":"^4.0"})");
  ContentRegistry catalogReg;
  ModHost catalogHost;
  CHECK(catalogHost.loadFromDirectory(catalog, catalogReg, warnings, err));
  CHECK(catalogReg.findFaction("gothic:citizens") != nullptr);
  CHECK(catalogHost.reloadData(catalogReg, catalog, warnings, reloadReport));
  CHECK(catalogReg.findFaction("gothic:citizens") != nullptr);
  CHECK(catalogReg.findFaction("gothic:citizens") == catalogReg.findFaction("base_gothic:citizens"));

  std::cout << "PASS: ModHost::reloadData preserves runtimeIds/ModState/ModHub, rolls back script errors & rejects schema/structural edits\n";
  }

// `mod reload --check`: the preview is compared with a real reload of a separate copy of the same package.
struct PreviewSession final {
  fs::path                 root;
  modkit::ContentRegistry  reg;
  modkit::ModHost          host;

  explicit PreviewSession(fs::path dir) : root(std::move(dir)) {
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadStandaloneGame(root / "game", root / "mods", reg, warnings, err));
    if(!err.empty())
      std::cerr << "load: " << err << "\n";
    host.stateStore().set("addon", "progress", int64_t(42));
    }

  bool reload(std::string& report, bool& full) {
    std::vector<std::string> warnings;
    return host.reloadData(reg, root / "mods", warnings, report, &full);
    }

  modkit::ReloadPreview preview() { return host.previewReload(reg, root / "mods"); }

  // Everything the preview must leave alone: ids, data, scripts, saved state, logs.
  std::string snapshot() {
    modkit::HeadlessWorldAdapter world(reg);
    const auto hero = world.addActor("HERO", true), trader = world.addActor("TRADER", false);
    std::string out = reg.serializeManifestJson(host.manifests(), host.activeGameId());
    for(const char* mod : {"pv", "addon", "plain", "extra"})
      out += "\n" + host.stateStore().serializeModJson(mod) + (host.stateStore().bucket(mod) ? "+" : "-");
    for(const char* id : {"pv:blade", "pv:potion", "pv:ring"})
      if(const auto* item = reg.findItem(id))
        out += "\n" + std::string(id) + "=" + std::to_string(item->record.value) + "/" +
               std::to_string(item->effects.equipEffects.size());
    out += "\nquote=" + std::to_string(host.evaluateTradeQuote(world, hero, trader, modkit::ItemUid{1}, 100, true));
    out += "\nrevision=" + std::to_string(host.bindingsRevision()) + " registry=" + (host.registry() == &reg ? "live" : "lost");
    for(const auto& s : host.statuses())
      out += "\n" + s.id + (s.enabled ? " on " : " off ") + std::to_string(s.faultCount) + " " + s.lastError;
    for(const auto& l : host.logs())
      out += "\n" + l;
    return out;
    }
  };

const modkit::ReloadFile* rowOf(const modkit::ReloadPreview& p, std::string_view mod, std::string_view file) {
  for(const auto& f : p.files)
    if(f.modId == mod && f.file == file)
      return &f;
  return nullptr;
  }

size_t blockers(const modkit::ReloadPreview& p) {
  size_t n = 0;
  for(const auto& f : p.files)
    n += f.blocks ? 1u : 0u;
  return n;
  }

constexpr const char* PvItems = R"({ "items": [
  { "id": "pv:blade",  "name": "Blade",  "category": "weapon_1h", "base_value": 100, "damage": { "edge": 30 } },
  { "id": "pv:potion", "name": "Potion", "category": "potion",    "base_value": 25 },
  { "id": "pv:ring",   "name": "Ring",   "category": "ring",      "base_value": 500 }
]})";
constexpr const char* PvWorlds = R"({ "worlds": [{ "id": "pv:valley", "zen": "valley.zen", "name": "Valley", "start_point": [0,0,0] }]})";
constexpr const char* PvTwoWorlds = R"({ "worlds": [
  { "id": "pv:valley", "zen": "valley.zen", "name": "Valley", "start_point": [0,0,0] },
  { "id": "pv:cavern", "zen": "cavern.zen", "name": "Cavern", "start_point": [0,0,0] }]})";
constexpr const char* PvScript = "hooks.register(\"trade.quote\", function(ctx) return ctx.base_price * 2 end)\n";

std::string addonManifest(int schema, const char* extra = "") {
  return R"({ "id": "addon", "version": "1.0.0", "sdk_api": "^4.0", "state_schema": )" + std::to_string(schema) +
         R"(, "patches": ["patches/balance.json"], "scripts": ["scripts/main.luau"])" + extra + " }";
  }

void writePreviewBase(const fs::path& root) {
  writeFile(root / "game/mod.json", R"({ "id": "pv", "version": "1.0.0", "sdk_api": "^4.0", "kind": "game", "title": "Preview",
    "game": { "entry_world": "valley.zen", "player_archetype": "pv:hero" },
    "data": ["data/worlds.json", "data/npcs.json", "data/items.json", "data/spells.json", "data/recipes.json"] })");
  writeFile(root / "game/data/worlds.json", PvWorlds);
  writeFile(root / "game/data/npcs.json", R"({ "npcs": [{ "id": "pv:hero", "name": "Hero", "level": 1 }] })");
  writeFile(root / "game/data/items.json", PvItems);
  writeFile(root / "game/data/spells.json", R"({ "spells": [{ "id": "pv:spark", "name": "Spark", "mana_cost": 5, "base_damage": 20 }] })");
  writeFile(root / "game/data/recipes.json", R"({ "recipes": [{ "id": "pv:brew", "title": "Brew", "station_scheme": "BSFIRE",
    "ingredients": [{ "item": "pv:ring", "count": 1 }], "outputs": [{ "item": "pv:potion", "count": 1 }] }] })");
  writeFile(root / "game/ai/world.json", "{}");
  writeFile(root / "mods/addon/mod.json", addonManifest(1));
  // The potion's equip effect comes from this patch alone.
  writeFile(root / "mods/addon/patches/balance.json", R"({ "patches": [
    { "domain": "items", "target": "pv:blade", "op": "merge", "set": { "damage": { "edge": 45 } } },
    { "domain": "items", "target": "pv:potion", "op": "array_add", "field": "equip_effects",
      "value": { "type": "stat_delta", "stat": "dex", "amount": 1 } }]})");
  writeFile(root / "mods/addon/scripts/main.luau", PvScript);
  writeFile(root / "mods/addon/content/textures/a.txt", "a");
  writeFile(root / "mods/plain/mod.json", R"({ "id": "plain", "version": "1.0.0", "sdk_api": "^4.0" })");
  writeFile(root / "mods/plain/scripts/main.luau", "log.info(\"plain\")\n");
  // Written long before the session started.
  for(const auto& e : fs::recursive_directory_iterator(root))
    if(e.is_regular_file())
      fs::last_write_time(e.path(), fs::file_time_type::clock::now() - std::chrono::hours(1));
  }

std::string withoutRoot(std::string text, const fs::path& root) {
  for(const auto& r : {fs::weakly_canonical(root).string(), root.string()})
    for(size_t at = text.find(r); at != std::string::npos; at = text.find(r, at))
      text.replace(at, r.size(), "<root>");
  return text;
  }

// Applies `edit` to two copies of a running session: one is previewed, the other is really reloaded.
modkit::ReloadPreview previewCase(const fs::path& tmpRoot, const char* name,
                                  const std::function<void(const fs::path&)>& edit) {
  const int  before = gFailures;
  const auto dir    = tmpRoot / "preview" / name;
  writePreviewBase(dir / "seen");
  writePreviewBase(dir / "real");
  PreviewSession seen(dir / "seen"), real(dir / "real");
  CHECK(seen.snapshot() == real.snapshot());
  CHECK(seen.preview().files.empty());

  edit(seen.root);
  edit(real.root);
  // Whatever the clock step of the file system, an edit is newer than the session.
  const auto now = fs::file_time_type::clock::now();
  for(const auto& e : fs::recursive_directory_iterator(dir))
    if(e.is_regular_file() && e.last_write_time() > now - std::chrono::minutes(30))
      fs::last_write_time(e.path(), now);
  const auto untouched = seen.snapshot();
  const auto preview   = seen.preview();
  CHECK(seen.snapshot() == untouched);
  CHECK(seen.preview().text() == preview.text());

  std::string report, again;
  bool full = false, fullAgain = false;
  const bool ok = real.reload(report, full);
  CHECK(preview.accepted == ok);
  CHECK(preview.requiresFullReload == full);
  CHECK(withoutRoot(preview.loaderReport, seen.root) == (ok ? std::string() : withoutRoot(report, real.root)));
  CHECK((blockers(preview) > 0) == !ok);

  // The previewed session still reloads exactly like the one that was never previewed.
  CHECK(seen.reload(again, fullAgain) == ok && fullAgain == full);
  CHECK(withoutRoot(again, seen.root) == withoutRoot(report, real.root));
  CHECK(seen.snapshot() == real.snapshot());
  if(gFailures != before)
    std::cerr << "  in preview case '" << name << "'\n" << preview.text() << "\n  real: " << report << "\n";
  return preview;
  }

void testReloadPreview(const fs::path& tmpRoot) {
  using modkit::ReloadDecision;
  const auto is = [](const modkit::ReloadPreview& p, std::string_view mod, std::string_view file,
                     std::string_view change, ReloadDecision decision, bool blocks) {
    const auto* row = rowOf(p, mod, file);
    const bool  ok  = row != nullptr && row->change == change && row->decision == decision &&
                      row->blocks == blocks && !row->reason.empty() && fs::path(row->path).filename() == fs::path(file).filename();
    if(!ok)
      std::cerr << "row " << mod << "/" << file << " in:\n" << p.text() << "\n";
    return ok;
    };
  const auto reason = [](const modkit::ReloadPreview& p, std::string_view mod, std::string_view file) {
    const auto* row = rowOf(p, mod, file);
    return row ? row->reason : std::string();
    };
  const auto has = [](const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; };
  const std::string newPrice = std::string(PvItems).replace(std::string(PvItems).find("100"), 3, "150");

  // The three cases of the issue.
  auto p = previewCase(tmpRoot, "price", [&](const fs::path& r) { writeFile(r / "game/data/items.json", newPrice); });
  CHECK(p.accepted && p.files.size() == 1 && is(p, "pv", "data/items.json", "changed", ReloadDecision::Data, false));

  p = previewCase(tmpRoot, "world", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", newPrice);
    writeFile(r / "game/data/worlds.json", PvTwoWorlds);
    });
  CHECK(!p.accepted && p.requiresFullReload && p.files.size() == 2 && blockers(p) == 1);
  CHECK(p.files.front().file == "data/worlds.json");
  CHECK(is(p, "pv", "data/worlds.json", "changed", ReloadDecision::Full, true));
  CHECK(has(reason(p, "pv", "data/worlds.json"), "pv:cavern"));
  CHECK(is(p, "pv", "data/items.json", "changed", ReloadDecision::Data, false));
  CHECK(has(reason(p, "pv", "data/items.json"), "once the blocking edits are resolved"));

  p = previewCase(tmpRoot, "schema", [&](const fs::path& r) {
    writeFile(r / "mods/addon/mod.json", addonManifest(2));
    writeFile(r / "mods/addon/scripts/migrations.luau", "function migrate(from, to, data) return data end\n");
    });
  CHECK(!p.accepted && p.requiresFullReload && blockers(p) == 1);
  CHECK(is(p, "addon", "mod.json", "changed", ReloadDecision::Migrate, true));
  CHECK(has(reason(p, "addon", "mod.json"), "state_schema 1 -> 2") &&
        has(reason(p, "addon", "mod.json"), "migrations.luau converts the state"));
  CHECK(is(p, "addon", "scripts/migrations.luau", "changed", ReloadDecision::Unused, false));
  p = previewCase(tmpRoot, "schema-bare", [&](const fs::path& r) { writeFile(r / "mods/addon/mod.json", addonManifest(2)); });
  CHECK(has(reason(p, "addon", "mod.json"), "migrations.luau is missing"));

  // One of several edits is to blame.
  constexpr const char* ringEffect = R"({ "patches": [
    { "domain": "items", "target": "pv:potion", "op": "array_add", "field": "equip_effects",
      "value": { "type": "stat_delta", "stat": "dex", "amount": 1 } },
    { "domain": "items", "target": "pv:blade", "op": "merge", "set": { "damage": { "edge": 60 } } },
    { "domain": "items", "target": "pv:ring", "op": "set", "field": "equip_effects",
      "value": [{ "type": "stat_delta", "stat": "str", "amount": 5 }] }]})";
  p = previewCase(tmpRoot, "equip-patch", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", newPrice);
    writeFile(r / "mods/addon/patches/balance.json", ringEffect);
    });
  CHECK(!p.accepted && blockers(p) == 1);
  CHECK(is(p, "addon", "patches/balance.json", "changed", ReloadDecision::Full, true));
  CHECK(is(p, "pv", "data/items.json", "changed", ReloadDecision::Data, false));

  const std::string ringItem = std::string(PvItems).replace(std::string(PvItems).find("500 }"), 5,
    R"(500, "effects": { "equip_effects": [{ "type": "stat_delta", "stat": "str", "amount": 5 }] } })");
  p = previewCase(tmpRoot, "equip-item", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", ringItem);
    writeFile(r / "mods/addon/patches/balance.json", R"({ "patches": [
      { "domain": "items", "target": "pv:potion", "op": "array_add", "field": "equip_effects",
        "value": { "type": "stat_delta", "stat": "dex", "amount": 1 } },
      { "domain": "items", "target": "pv:ring", "op": "set", "field": "base_value", "value": 600 }]})");
    });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "pv", "data/items.json", "changed", ReloadDecision::Full, true));

  // The patch that gave the effect is gone: the edited price beside it is innocent.
  p = previewCase(tmpRoot, "equip-dropped", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", newPrice);
    writeFile(r / "mods/addon/patches/balance.json", R"({ "patches": [] })");
    });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "addon", "patches/balance.json", "changed", ReloadDecision::Full, true));

  // An untouched patch of the same item is not listed next to the edit that broke the reload.
  const std::string potionItem = std::string(PvItems).replace(std::string(PvItems).find("25 }"), 4,
    R"(25, "effects": { "equip_effects": [{ "type": "stat_delta", "stat": "str", "amount": 5 }] } })");
  p = previewCase(tmpRoot, "equip-beside-patch", [&](const fs::path& r) { writeFile(r / "game/data/items.json", potionItem); });
  CHECK(!p.accepted && p.files.size() == 1 && is(p, "pv", "data/items.json", "changed", ReloadDecision::Full, true));

  p = previewCase(tmpRoot, "remove-spell", [&](const fs::path& r) {
    writeFile(r / "game/data/spells.json", R"({ "spells": [] })");
    writeFile(r / "game/data/npcs.json", R"({ "npcs": [{ "id": "pv:hero", "name": "Renamed", "level": 2 }] })");
    });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "pv", "data/spells.json", "changed", ReloadDecision::Full, true));

  // Every kind of blocker at once, each on its own file.
  p = previewCase(tmpRoot, "all", [&](const fs::path& r) {
    writeFile(r / "game/data/worlds.json", PvTwoWorlds);
    writeFile(r / "game/data/spells.json", R"({ "spells": [] })");
    writeFile(r / "mods/addon/mod.json", addonManifest(3));
    writeFile(r / "mods/addon/scripts/main.luau", "state.set(\"progress\", 7)\nlog.info(\"hi\")\nerror(\"boom\")\n");
    });
  CHECK(blockers(p) == 4 && p.requiresFullReload);
  CHECK(is(p, "addon", "scripts/main.luau", "changed", ReloadDecision::Fix, true));
  CHECK(has(reason(p, "addon", "scripts/main.luau"), "boom"));
  CHECK(has(p.text(), "Fix the errors first"));

  // Scripts that do run leave no trace of the trial either: state, logs, statuses and timers.
  p = previewCase(tmpRoot, "script", [&](const fs::path& r) {
    writeFile(r / "mods/addon/scripts/main.luau", R"(state.set("progress", 7)
      state.set("fresh", true)
      log.info("trial")
      status.register({ id = "addon:haste", duration_ms = 1000 })
      timers.after(10, function() end)
      hooks.register("trade.quote", function(ctx) return ctx.base_price * 5 end))");
    });
  CHECK(p.accepted && p.files.size() == 1 && is(p, "addon", "scripts/main.luau", "changed", ReloadDecision::Data, false));

  // Files the loader cannot read or combine.
  p = previewCase(tmpRoot, "bad-json", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", "{ \"items\": [ ");
    writeFile(r / "mods/addon/scripts/main.luau", std::string(PvScript) + "-- edited\n");
    });
  CHECK(!p.accepted && !p.requiresFullReload && blockers(p) == 1);
  CHECK(is(p, "pv", "data/items.json", "changed", ReloadDecision::Fix, true));
  CHECK(is(p, "addon", "scripts/main.luau", "changed", ReloadDecision::Unchecked, false));

  p = previewCase(tmpRoot, "bad-manifest", [&](const fs::path& r) {
    writeFile(r / "mods/addon/mod.json", "{ broken");
    writeFile(r / "game/data/items.json", newPrice);
    writeFile(r / "mods/other_game/mod.json", R"({ "id": "other_game", "version": "1.0.0", "sdk_api": "^4.0", "kind": "game" })");
    });
  CHECK(!p.accepted && blockers(p) == 1 && p.files.size() == 2);
  CHECK(is(p, "addon", "mod.json", "changed", ReloadDecision::Fix, true));
  CHECK(is(p, "pv", "data/items.json", "changed", ReloadDecision::Unchecked, false));

  p = previewCase(tmpRoot, "missing-dependency", [&](const fs::path& r) {
    writeFile(r / "mods/addon/mod.json", addonManifest(1, R"(, "dependencies": ["nobody"])"));
    writeFile(r / "game/data/items.json", newPrice);
    });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "addon", "mod.json", "changed", ReloadDecision::Fix, true));

  p = previewCase(tmpRoot, "missing-file", [&](const fs::path& r) { fs::remove(r / "mods/addon/patches/balance.json"); });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "addon", "patches/balance.json", "removed", ReloadDecision::Fix, true));

  // The recipe that uses the ring did not change: the file that dropped the ring is named.
  p = previewCase(tmpRoot, "dangling", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", R"({ "items": [
      { "id": "pv:blade", "name": "Blade", "category": "weapon_1h", "base_value": 100 },
      { "id": "pv:potion", "name": "Potion", "category": "potion", "base_value": 25 }]})");
    writeFile(r / "game/data/npcs.json", R"({ "npcs": [{ "id": "pv:hero", "name": "Renamed", "level": 2 }] })");
    });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "pv", "data/items.json", "changed", ReloadDecision::Fix, true));
  CHECK(has(reason(p, "pv", "data/items.json"), "pv:ring"));
  p = previewCase(tmpRoot, "dangling-new", [&](const fs::path& r) {
    writeFile(r / "game/data/items.json", newPrice);
    writeFile(r / "game/data/recipes.json", R"({ "recipes": [{ "id": "pv:brew", "title": "Brew", "station_scheme": "BSFIRE",
      "ingredients": [{ "item": "pv:nothing", "count": 1 }], "outputs": [{ "item": "pv:potion", "count": 1 }] }] })");
    });
  CHECK(!p.accepted && blockers(p) == 1 && is(p, "pv", "data/recipes.json", "changed", ReloadDecision::Fix, true));

  // Files outside the data reload, a new mod and a dropped one.
  p = previewCase(tmpRoot, "assets", [&](const fs::path& r) {
    writeFile(r / "mods/addon/content/textures/a.txt", "b");
    writeFile(r / "mods/addon/content/sfx.d/hit.json", "{}");
    writeFile(r / "mods/addon/README.md", "notes");
    writeFile(r / "mods/addon/.git/index", "x");
    writeFile(r / "mods/addon/content/.cache/a.bin", "x");
    writeFile(r / "mods/addon/content/.hidden", "x");
    writeFile(r / "game/ai/world.json", "{ }");
    writeFile(r / "mods/addon/data/strings.json", R"({ "strings": { "HELLO": "Hi" } })");
    });
  CHECK(p.accepted && !p.requiresFullReload && p.files.size() == 5);
  CHECK(is(p, "addon", "data/strings.json", "changed", ReloadDecision::Data, false));
  CHECK(is(p, "addon", "content/textures/a.txt", "changed", ReloadDecision::Full, false));
  CHECK(is(p, "addon", "content/sfx.d/hit.json", "changed", ReloadDecision::Data, false));
  CHECK(is(p, "addon", "README.md", "changed", ReloadDecision::Unused, false));
  CHECK(is(p, "pv", "ai/world.json", "changed", ReloadDecision::Full, false));
  CHECK(has(p.text(), "2 file(s) also need 'mod reload --full'"));

  p = previewCase(tmpRoot, "new-mod", [&](const fs::path& r) {
    writeFile(r / "mods/extra/mod.json", R"({ "id": "extra", "version": "1.0.0", "sdk_api": "^4.0", "data": ["data/items.json"] })");
    writeFile(r / "mods/extra/data/items.json", R"({ "items": [{ "id": "extra:cup", "name": "Cup", "category": "misc", "base_value": 1 }] })");
    writeFile(r / "mods/extra/scripts/main.luau", "state.set(\"born\", 1)\n");
    writeFile(r / "mods/extra/content/cup.txt", "cup");
    });
  CHECK(p.accepted && p.files.size() == 4);
  CHECK(is(p, "extra", "data/items.json", "added", ReloadDecision::Data, false));
  CHECK(is(p, "extra", "scripts/main.luau", "added", ReloadDecision::Data, false));
  CHECK(is(p, "extra", "content/cup.txt", "added", ReloadDecision::Full, false));

  p = previewCase(tmpRoot, "drop-mod", [&](const fs::path& r) { fs::remove_all(r / "mods/plain"); });
  CHECK(p.accepted && p.files.size() == 2);
  CHECK(is(p, "plain", "scripts/main.luau", "removed", ReloadDecision::Data, false));
  p = previewCase(tmpRoot, "drop-patching-mod", [&](const fs::path& r) { fs::remove_all(r / "mods/addon"); });
  CHECK(!p.accepted && p.files.size() == 3 && blockers(p) == 1);
  CHECK(is(p, "addon", "patches/balance.json", "removed", ReloadDecision::Full, true));
  CHECK(is(p, "addon", "scripts/main.luau", "removed", ReloadDecision::Data, false));

  p = previewCase(tmpRoot, "unlisted", [&](const fs::path& r) {
    writeFile(r / "mods/addon/mod.json", R"({ "id": "addon", "version": "1.0.0", "sdk_api": "^4.0" })");
    });
  CHECK(!p.accepted && is(p, "addon", "patches/balance.json", "unlisted", ReloadDecision::Full, true));
  p = previewCase(tmpRoot, "unlisted-free", [&](const fs::path& r) {
    writeFile(r / "game/mod.json", R"({ "id": "pv", "version": "1.0.0", "sdk_api": "^4.0", "kind": "game", "title": "Preview",
      "game": { "entry_world": "valley.zen", "player_archetype": "pv:hero" },
      "data": ["data/worlds.json", "data/npcs.json", "data/items.json", "data/spells.json"] })");
    });
  CHECK(p.accepted && p.files.size() == 2 && is(p, "pv", "data/recipes.json", "unlisted", ReloadDecision::Data, false));

  // Items of base_gothic carry their own runtime id and take another path through the loader.
  {
    const auto dir = tmpRoot / "preview/fixed-id";
    const auto items = [](const char* effects) {
      return std::string(R"({ "items": [{ "id": "base_gothic:ring", "name": "Ring", "category": "ring", "base_value": 5, "runtime_id": 7)") +
             effects + " }] }";
      };
    writeFile(dir / "base_gothic/mod.json", R"({ "id": "base_gothic", "version": "1.0.0", "sdk_api": "^4.0", "data": ["data/items.json"] })");
    writeFile(dir / "base_gothic/data/items.json", items(""));
    modkit::ContentRegistry  reg;
    modkit::ModHost          host;
    std::vector<std::string> warnings;
    std::string              report, err;
    CHECK(host.loadFromDirectory(dir, reg, warnings, err));
    CHECK(reg.findItem("base_gothic:ring") != nullptr);
    writeFile(dir / "base_gothic/data/items.json", items(R"(, "equip_effects": [{ "type": "stat_delta", "stat": "dex", "amount": 1 }])"));
    const auto fixed = host.previewReload(reg, dir);
    CHECK(!fixed.accepted && blockers(fixed) == 1);
    CHECK(is(fixed, "base_gothic", "data/items.json", "changed", ReloadDecision::Full, true));
    bool full = false;
    CHECK(!host.reloadData(reg, dir, warnings, report, &full) && full);
    }

  // An accepted reload becomes the new starting point. Cached assets still wait for the full one.
  {
    const auto dir = tmpRoot / "preview/after";
    writePreviewBase(dir);
    PreviewSession s(dir);
    writeFile(dir / "game/data/items.json", newPrice);
    writeFile(dir / "mods/addon/content/textures/a.txt", "b");
    writeFile(dir / "mods/addon/content/sfx.d/hit.json", "{}");
    writeFile(dir / "game/ai/world.json", "{ }");
    for(const char* f : {"mods/addon/content/textures/a.txt", "mods/addon/content/sfx.d/hit.json", "game/ai/world.json"})
      fs::last_write_time(dir / f, fs::file_time_type::clock::now());
    CHECK(s.preview().files.size() == 4);
    std::string report;
    bool full = false;
    CHECK(s.reload(report, full));
    const auto left = s.preview();
    CHECK(left.accepted && left.files.size() == 2);
    CHECK(is(left, "addon", "content/textures/a.txt", "changed", ReloadDecision::Full, false));
    CHECK(is(left, "pv", "ai/world.json", "changed", ReloadDecision::Full, false));
    writeFile(dir / "mods/addon/scripts/main.luau", std::string(PvScript) + "-- edited\n");
    CHECK(rowOf(s.preview(), "addon", "scripts/main.luau") != nullptr);
    CHECK(s.host.reloadScripts(report));
    CHECK(rowOf(s.preview(), "addon", "scripts/main.luau") == nullptr);
    }
  std::cout << "PASS: `mod reload --check` agrees with a real reload of a copy, names the file to blame & changes nothing\n";
  }

struct MockReloadHost final : public GameHost {
  int dataCalls = 0;
  int fullCalls = 0;
  int clearHudCalls = 0;
  int checkCalls = 0;

  void clearModHud(std::string_view) override { ++clearHudCalls; }
  bool reloadModData(std::string& report) override {
    ++dataCalls;
    report = "mock-data-reloaded";
    return true;
    }
  bool previewModReload(std::string& report) override {
    ++checkCalls;
    report = "mock-preview\nsecond line";
    return true;
    }
  bool reloadModFull(std::string& report) override {
    ++fullCalls;
    report = "mock-full-reloaded";
    return true;
    }
  };

struct PrintSink final {
  std::vector<std::string> lines;
  void onPrint(std::string_view s) { lines.emplace_back(s); }
  };

void testMarvinReloadCommands() {
  MockReloadHost host;
  Marvin marvin;
  PrintSink sink;
  marvin.print.bind(&sink, &PrintSink::onPrint);

  // Bare `mod reload` defaults to `--data`.
  CHECK(marvin.exec("mod reload"));
  CHECK(host.dataCalls == 1 && host.fullCalls == 0 && host.clearHudCalls == 1);
  CHECK(!sink.lines.empty() && sink.lines.back() == "mock-data-reloaded");

  // Explicit `mod reload --data`.
  CHECK(marvin.exec("mod reload --data"));
  CHECK(host.dataCalls == 2 && host.fullCalls == 0 && host.clearHudCalls == 2);

  // Explicit `mod reload --full`.
  CHECK(marvin.exec("mod reload --full"));
  CHECK(host.dataCalls == 2 && host.fullCalls == 1);
  CHECK(!sink.lines.empty() && sink.lines.back() == "mock-full-reloaded");

  // `mod reload --check` prints line by line, reloads nothing and keeps the HUD.
  CHECK(marvin.exec("mod reload --check"));
  CHECK(host.checkCalls == 1 && host.dataCalls == 2 && host.fullCalls == 1 && host.clearHudCalls == 2);
  CHECK(sink.lines.size() >= 2 && sink.lines.back() == "second line" && sink.lines[sink.lines.size() - 2] == "mock-preview");

  // Unknown flag returns syntax error without invoking reload.
  CHECK(!marvin.exec("mod reload --invalid"));
  CHECK(host.dataCalls == 2 && host.fullCalls == 1);
  CHECK(!sink.lines.empty() && sink.lines.back() == "Usage: mod reload [--data|--full|--check]");

  std::cout << "PASS: Marvin `mod reload [--data|--full|--check]` & syntax rejection verified\n";
  }

} // namespace

int main() {
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_m6c_reload_provenance_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot, ec);

  testModHubProvenanceAndNodeBudget(tmpRoot);
  testReloadDataPreservingRuntimeIdsAndStructuralReject(tmpRoot);
  testReloadPreview(tmpRoot);
  testMarvinReloadCommands();

  fs::remove_all(tmpRoot, ec);
  if(gFailures != 0) {
    std::cerr << "modkit_m6c_reload_provenance_contract FAILED with " << gFailures << " error(s)\n";
    return 1;
    }
  std::cout << "ALL M6c CONTRACT CHECKS PASSED\n";
  return 0;
  }
