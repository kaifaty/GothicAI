#include "common/import/basegothic_story.h"
#include "modkit/modhooks.h"
#include "common/modkit/contentregistry.h"
#include "common/modkit/modgamerules.h"
#include "common/modkit/modhost.h"
#include "common/modkit/modstate.h"
#include "common/modkit/rpg_story.h"
#include "common/modkit/rpg_story_programs.h"
#include "common/modkit/worldadapter.h"
#include "common/savearchive.h"
#include "storygraph/exprjson.h"

#include <algorithm>
#include <rapidjson/document.h>

#include <cstdio>
#include <cstdlib>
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

void testSaveVersion() {
  CHECK(SaveArchive::Current == 65);
  }

void testWorldDefInitialDeadBonusItems() {
  modkit::ContentRegistry reg;
  std::string err;
  const std::string worldsJson = R"JSON({
    "worlds": [
      {
        "id": "demo:island",
        "world_file": "ISLAND.ZEN",
        "initial_dead_npcs": ["demo:fallen_guard"],
        "initial_dead_bonus_items": ["demo:silver_coin", "demo:rusty_key"]
      }
    ]
  })JSON";
  CHECK(reg.loadDataJson("demo", worldsJson, err));
  if(!err.empty())
    std::fprintf(stderr, "worldsJson err: %s\n", err.c_str());
  CHECK(reg.freeze(err));
  const auto* w = reg.findWorld("demo:island");
  CHECK(w != nullptr);
  if(w != nullptr) {
    CHECK(w->initialDeadNpcs.size() == 1);
    CHECK(w->initialDeadBonusItems.size() == 2);
    CHECK(w->initialDeadBonusItems[0] == "demo:silver_coin");
    CHECK(w->initialDeadBonusItems[1] == "demo:rusty_key");
    }
  }

void testUnifiedStoryIrStandaloneAndPatches() {
  namespace fs = std::filesystem;
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_m8a_storyir_test";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);

  const fs::path modDir = tmpRoot / "m8a_demo";
  writeTextFile(modDir / "mod.json", R"JSON({
    "id": "m8a_demo",
    "version": "1.0.0",
    "title": "M8a StoryIR Demo",
    "sdk_api": "^4.0",
    "data": ["data/dialogs.json", "data/triggers.json"],
    "patches": ["patches/patch.json"]
  })JSON");

  writeTextFile(modDir / "data" / "dialogs.json", R"JSON({
    "dialogs": [
      {
        "id": "m8a_demo:gatekeeper",
        "npc": "NPC_GUARD",
        "title": "Open the gate",
        "nr": 1,
        "permanent": true,
        "condition_ir": ["&&", ["==", ["var", "HAS_KEY"], ["int", 1]], ["==", ["var", "GATE_OPEN"], ["int", 0]]],
        "prepend_steps_ir": [
          {"do": "set", "target": ["var", "PRE_RAN"], "value": ["int", 1]}
        ],
        "steps_ir": [
          {"do": "set", "target": ["var", "GATE_OPEN"], "value": ["int", 1]},
          {"do": "call", "call": ["call", "B_GIVEPLAYERXP", ["int", 250]]}
        ],
        "choices": [
          {
            "id": "secret_pass",
            "title": "Whisper password",
            "nr": 2,
            "condition_ir": ["==", ["var", "KNOWS_PASS"], ["int", 1]],
            "steps_ir": [
              {"do": "set", "target": ["var", "PASS_USED"], "value": ["int", 1]}
            ]
          }
        ]
      }
    ]
  })JSON");

  writeTextFile(modDir / "data" / "triggers.json", R"JSON({
    "triggers": [
      {
        "id": "m8a_demo:gate_trigger",
        "handler": "EVT_OPEN_GATE",
        "once": true,
        "condition_ir": ["==", ["var", "GATE_OPEN"], ["int", 1]],
        "steps_ir": [
          {"do": "set", "target": ["var", "BRIDGE_LOWERED"], "value": ["int", 1]}
        ]
      }
    ]
  })JSON");

  writeTextFile(modDir / "patches" / "patch.json", R"JSON({
    "patches": [
      {
        "target": "m8a_demo:gatekeeper",
        "domain": "dialogs",
        "op": "set",
        "field": "append_steps_ir",
        "value": [
          {"do": "set", "target": ["var", "POST_RAN"], "value": ["int", 7]}
        ]
      }
    ]
  })JSON");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadFromDirectory(tmpRoot, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadFromDirectory err: %s\n", err.c_str());

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero = world.addActor("PC_HERO", true);
  const auto guard = world.addActor("NPC_GUARD", false);

  // Condition false when HAS_KEY == 0
  std::vector<modkit::ModDialogChoice> choices;
  host.collectDialogChoices(world, guard, "NPC_GUARD", false, choices);
  CHECK(choices.empty());

  // Set HAS_KEY = 1 -> condition_ir becomes true
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "HAS_KEY", 1);
  host.collectDialogChoices(world, guard, "NPC_GUARD", false, choices);
  CHECK(choices.size() == 1);
  CHECK(choices[0].dialogId == "m8a_demo:gatekeeper");

  // Sub-choice hidden until KNOWS_PASS == 1
  std::vector<modkit::ModDialogChoice> sub;
  host.collectDialogSubChoices(world, "m8a_demo:gatekeeper", hero, guard, "NPC_GUARD", sub);
  CHECK(sub.empty());
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "KNOWS_PASS", 1);
  host.collectDialogSubChoices(world, "m8a_demo:gatekeeper", hero, guard, "NPC_GUARD", sub);
  CHECK(sub.size() == 1 && sub[0].choiceId == "secret_pass");

  // Execute dialog -> prepend_steps_ir + steps_ir + patched append_steps_ir
  const auto execRes = host.execDialogResult(world, "m8a_demo:gatekeeper", hero, guard, "NPC_GUARD");
  CHECK(execRes.handled);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "PRE_RAN") == 1);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "GATE_OPEN") == 1);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "POST_RAN") == 7);
  CHECK(world.findActor(hero) != nullptr && world.findActor(hero)->xp == 250);

  // Execute sub-choice steps_ir
  const auto subRes = host.execDialogResult(world, "m8a_demo:gatekeeper#secret_pass", hero, guard, "NPC_GUARD");
  CHECK(subRes.handled);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "PASS_USED") == 1);

  // Now dialog condition_ir is false because GATE_OPEN == 1
  choices.clear();
  host.collectDialogChoices(world, guard, "NPC_GUARD", false, choices);
  CHECK(choices.empty());

  // Trigger with condition_ir + steps_ir
  modkit::RpgStoryRuntime storyRt;
  storyRt.setRegistry(&reg);
  storyRt.setStateStore(&host.stateStore());
  CHECK(storyRt.fireWorldTrigger("EVT_OPEN_GATE", "ISLAND", world));
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "BRIDGE_LOWERED") == 1);

  fs::remove_all(tmpRoot, ec);
  }

void testUnifiedModStateStoreInStoryProgramRunner() {
  modkit::ModStateStore store;
  modkit::ModGameRules rules;
  rules.setModStateStore(&store);

  // Seed flags in ModStateStore (NOT in ScriptVars::State) — e.g. Bennet flags on a legacy base.
  modkit::RpgStoryRuntime::setFlag(store, "MIS_BENNET_BRINGORE", 1);
  modkit::RpgStoryRuntime::setFlag(store, "BENNET_TEACHSMITH", 0);

  StockStoryPrograms::Catalog cat;
  NativeBaseCatalog::Selection sel;
  modkit::RpgStoryProgramRunner sp(rules);
  sp.initFromCatalog(std::move(cat), std::move(sel));
  CHECK(sp.isLoaded());

  CHECK(sp.slotWritable("MIS_BENNET_BRINGORE"));
  CHECK(sp.slotWritable("BENNET_TEACHSMITH"));
  CHECK(sp.globalInt("MIS_BENNET_BRINGORE").value_or(-1) == 1);
  CHECK(!sp.slotWritable("COMPLETELY_UNKNOWN_TYPO"));

  // Run a StoryIR program that reads MIS_BENNET_BRINGORE and writes BENNET_TEACHSMITH = 1.
  rapidjson::Document d;
  d.Parse(R"JSON([
    {"do": "if", "cond": ["==", ["var", "MIS_BENNET_BRINGORE"], ["int", 1]],
     "then": [{"do": "set", "target": ["var", "BENNET_TEACHSMITH"], "value": ["int", 1]}]}
  ])JSON");
  const auto prog = storygraph::readProgram(d, false);
  CHECK(prog.error.empty());
  CHECK(sp.checkProgram(prog, 0, false, true).empty());
  const auto res = sp.runStoryProgram(prog, nullptr, nullptr, true);
  CHECK(res.ok);
  CHECK(modkit::RpgStoryRuntime::flag(store, "BENNET_TEACHSMITH") == 1);
  CHECK(sp.globalInt("BENNET_TEACHSMITH").value_or(-1) == 1);
  }

void testWorldTransitionsLuauAndHooks() {
  namespace fs = std::filesystem;
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_m8a_transitions_test";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);

  const fs::path gameDir = tmpRoot / "base_gothic";
  const fs::path modsDir = tmpRoot / "mods";
  fs::create_directories(modsDir);

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "base_gothic",
    "version": "1.0.0",
    "kind": "game",
    "title": "Test Base Gothic",
    "sdk_api": "^4.0",
    "game": {
      "title": "Test Base Gothic",
      "entry_world": "NEWWORLD.ZEN",
      "start_waypoint": "START"
    },
    "data": ["data/npcs.json", "data/items.json", "data/quests.json"],
    "scripts": ["scripts/world_transitions.luau", "scripts/story_hooks.luau", "scripts/leave_tracker.luau"]
  })JSON");

  writeTextFile(gameDir / "data" / "npcs.json", R"JSON({
    "npcs": [
      {"id": "base_gothic:sld_801_torlof_di", "name": "Torlof"},
      {"id": "base_gothic:pc_mage_di", "name": "Milten"},
      {"id": "base_gothic:nov_600_pedro_di", "name": "Pedro"}
    ]
  })JSON");
  writeTextFile(gameDir / "data" / "items.json", R"JSON({
    "items": [
      {"id": "base_gothic:itmi_flask", "name": "Flask"},
      {"id": "base_gothic:itke_ship_levelchange_mis", "name": "Ship Key"}
    ]
  })JSON");
  writeTextFile(gameDir / "data" / "quests.json", R"JSON({
    "quests": [
      {"id": "base_gothic:topic_hallenvonirdorath", "title": "Halls of Irdorath"}
    ]
  })JSON");

  BaseGothicStory::ExportContext sctx;
  sctx.outDir = &gameDir;
  CHECK(BaseGothicStory::exportWorldTransitions(sctx));
  CHECK(BaseGothicStory::exportStoryHooks(sctx));

  writeTextFile(gameDir / "scripts" / "leave_tracker.luau", R"LUAU(
hooks.register("world.leave", function(ctx)
  world.transaction(function(tx)
    tx:set_flag("LEFT_" .. string.upper(ctx.world_stem or ""), 1)
  end)
end)
)LUAU");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadGamePackage(gameDir, modsDir, reg, false, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadGamePackage err: %s\n", err.c_str());
  CHECK(host.hasWorldEnterHook());
  CHECK(host.hasWorldLeaveHook());

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero = world.addActor("PC_HERO", true);
  world.giveItem(hero, "base_gothic:itke_ship_levelchange_mis", 1, std::nullopt);

  world.setStoryConst("TRUE", 1);
  world.setStoryConst("FALSE", 0);
  world.setStoryConst("LOG_SUCCESS", 2);
  world.setStoryConst("DRAGONISLAND_ZEN", 4);
  world.setStoryConst("NEWWORLD_ZEN", 1);
  world.setStoryConst("OLDWORLD_ZEN", 2);
  world.setStoryConst("ADDONWORLD_ZEN", 3);
  world.setStoryConst("VLK_447_CASSIA", 447);
  world.setStoryConst("VLK_446_JESPER", 446);
  world.setStoryConst("VLK_445_RAMIREZ", 445);
  world.setStoryConst("KDW_14030_ADDON_MYXIR_ADW", 14030);
  world.setStoryConst("STRF_1118_ADDON_PATRICK", 1118);

  // 1. DRAGONISLAND firstTime = true
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "TORLOFISCAPTAIN", 1);
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "MILTENNW_ISONBOARD", 2);
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "LESTER_ISONBOARD", 0);
  {
    modkit::WorldEnterHookInput in;
    in.hero      = hero;
    in.worldId   = "DRAGONISLAND.ZEN";
    in.worldStem = "DRAGONISLAND";
    in.prevWorld = "NEWWORLD.ZEN";
    in.firstTime = true;
    in.chapter   = 5;
    const auto r = host.evaluateWorldEnter(world, in);
    CHECK(r.handled);
  }
  CHECK(world.npcBySymbol("base_gothic:sld_801_torlof_di").valid());
  CHECK(world.npcBySymbol("base_gothic:pc_mage_di").valid());
  CHECK(world.npcBySymbol("base_gothic:nov_600_pedro_di").valid());
  CHECK(world.itemCount(hero, "base_gothic:itke_ship_levelchange_mis") == 0);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "CURRENTLEVEL") == 4);
  CHECK(world.videoLog().size() == 1 && world.videoLog()[0] == "SHIP.BIK");
  // The headless world records requests without running the native script.
  // Retrying chapter 6 must leave the first-arrival sequence alone.
  auto chapterCalls = [&] {
    const auto& calls = world.storyIrCallLog();
    return std::count(calls.begin(), calls.end(), "B_KAPITELWECHSEL");
    };
  CHECK(chapterCalls() == 1);
  modkit::WorldEnterHookInput retry;
  retry.hero = hero;
  retry.worldStem = "DRAGONISLAND";
  retry.chapter = 5;
  CHECK(host.evaluateWorldEnter(world, retry).handled);
  CHECK(chapterCalls() == 2);
  CHECK(world.videoLog().size() == 1);
  host.emitEvent(world, modkit::ModEvent{"modkit:chapter_changed", {{"chapter", int64_t(6)}}});
  CHECK(host.evaluateWorldEnter(world, retry).handled);
  CHECK(chapterCalls() == 2);

  // 2. NEWWORLD: Thieves Guild betrayed + ready for chapter 3
  const auto cassia = world.addActor("VLK_447_CASSIA", false);
  (void)cassia;
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "DIEBESGILDE_VERRATEN", 1);
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "MIS_READYFORCHAPTER3", 1);
  {
    modkit::WorldEnterHookInput in;
    in.hero      = hero;
    in.worldId   = "NEWWORLD.ZEN";
    in.worldStem = "NEWWORLD";
    in.firstTime = false;
    in.chapter   = 2;
    const auto r = host.evaluateWorldEnter(world, in);
    CHECK(r.handled);
  }
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "ANDRE_DIEBESGILDE_AUFGERAEUMT") == 1);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "B_CHAPTER3_ONETIME") == 0);
  host.emitEvent(world, modkit::ModEvent{"modkit:chapter_changed", {{"chapter", int64_t(3)}}});
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "B_CHAPTER3_ONETIME") == 1);
  bool sawEnterNw = false;
  int killCount = 0;
  for(const auto& call : world.storyIrCallLog()) {
    if(call == "B_ENTER_NEWWORLD") sawEnterNw = true;
    if(call == "B_KILLNPC") ++killCount;
    }
  CHECK(sawEnterNw);
  CHECK(killCount == 3);
  CHECK(chapterCalls() == 3);

  // 3. ADDONWORLD: Raven dead + slaves gone + chapter 4
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "KAPITEL", 4);
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "RAVENISDEAD", 1);
  modkit::RpgStoryRuntime::setFlag(host.stateStore(), "SKLAVEN_WEG", 1);
  {
    modkit::WorldEnterHookInput in;
    in.hero      = hero;
    in.worldId   = "ADDONWORLD.ZEN";
    in.worldStem = "ADDONWORLD";
    in.firstTime = false;
    in.chapter   = 4;
    const auto r = host.evaluateWorldEnter(world, in);
    CHECK(r.handled);
  }
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "REMOVESKLAVEN") == 1);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "ENTERADW_KAPITEL4") == 1);
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "CURRENTLEVEL") == 3);

  // 4. world.leave hook
  {
    modkit::WorldLeaveHookInput out;
    out.hero      = hero;
    out.worldId   = "ADDONWORLD.ZEN";
    out.worldStem = "ADDONWORLD";
    out.nextWorld = "NEWWORLD.ZEN";
    out.waypoint  = "NW_CITY_ENTRANCE";
    host.evaluateWorldLeave(world, out);
  }
  CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "LEFT_ADDONWORLD") == 1);

  // 5. Codex review regressions:
  //    (a) StoryIR NPC_HASITEMS preserves canonical namespaced item IDs ("demo:key" != "DEMO:KEY")
  //    (b) WorldEnterCtx exposes SDK fields (world, first_enter, waypoint, hero_guild)
  //    (c) tx:call_story_ir executes standalone JSON StoryIR steps directly without stock program runner
  {
    modkit::ContentRegistry demoReg;
    std::string regErr;
    modkit::ItemArchetype keyItem;
    keyItem.id = "demo:key";
    keyItem.runtimeId = modkit::ContentRegistry::ModItemIdBase + 1;
    keyItem.ownerMod = "demo";
    CHECK(demoReg.registerItem(keyItem, regErr));
    CHECK(demoReg.freeze(regErr));

    modkit::HeadlessWorldAdapter demoWorld(demoReg);
    const auto demoHero = demoWorld.addActor("PC_HERO", true);
    const auto demoNpc  = demoWorld.addActor("DEMO_GUARD", false);
    demoWorld.giveItem(demoHero, "demo:key", 1, std::nullopt);

    modkit::ModStateStore demoState;
    const bool hasKey = modkit::RpgStoryRuntime::evaluateConditionIr(
      R"([">=", ["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", "demo:key"]], ["int", 1]])",
      demoState, &demoWorld, demoHero, demoNpc, "DEMO_GUARD");
    CHECK(hasKey);

    const fs::path demoDir = tmpRoot / "demo_sdk_contract";
    const fs::path emptyMods = tmpRoot / "demo_empty_mods";
    fs::create_directories(emptyMods);
    writeTextFile(demoDir / "mod.json", R"({
      "id": "demo",
      "title": "Demo",
      "version": "1.0.0",
      "kind": "game",
      "sdk_api": "^4.0",
      "scripts": ["scripts/main.luau"],
      "game": {
        "title": "Demo",
        "entry_world": "DEMO.ZEN",
        "start_waypoint": "WP_START"
      }
    })");
    writeTextFile(demoDir / "scripts" / "main.luau", R"(
hooks.register("world.enter", function(ctx)
  if ctx.first_enter and ctx.world == "DEMO.ZEN" and ctx.waypoint == "WP_START" and ctx.hero_guild == 5 then
    world.transaction(function(tx)
      tx:call_story_ir('[{"do":"set","target":["var","IR_FROM_LUAU"],"value":["int",42]}]', "DEMO_GUARD")
    end)
    return { handled = true }
  end
  return { handled = false }
end)
)");
    modkit::ContentRegistry demoHostReg;
    modkit::ModHost demoHost;
    std::vector<std::string> demoWarn;
    std::string demoErr;
    CHECK(demoHost.loadStandaloneGame(demoDir, emptyMods, demoHostReg, demoWarn, demoErr));
    modkit::WorldEnterHookInput win;
    win.hero      = demoHero;
    win.worldId   = "DEMO.ZEN";
    win.worldStem = "DEMO";
    win.waypoint  = "WP_START";
    win.firstTime = true;
    win.chapter   = 1;
    win.heroGuild = 5;
    const auto wres = demoHost.evaluateWorldEnter(demoWorld, win);
    CHECK(wres.handled);
    CHECK(modkit::RpgStoryRuntime::flag(demoHost.stateStore(), "IR_FROM_LUAU") == 42);
  }

  fs::remove_all(tmpRoot, ec);
  }

} // namespace

int main() {
  testSaveVersion();
  testWorldDefInitialDeadBonusItems();
  testUnifiedStoryIrStandaloneAndPatches();
  testUnifiedModStateStoreInStoryProgramRunner();
  testWorldTransitionsLuauAndHooks();

  if(gFailures > 0) {
    std::fprintf(stderr, "modkit_m8a_contract FAILED with %d failure(s)\n", gFailures);
    return 1;
    }
  std::cout << "[PASS] modkit_m8a_contract: unified StoryIR + ModStateStore + world.enter/leave + current saves\n";
  return 0;
  }
