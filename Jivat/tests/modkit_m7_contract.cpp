#include "common/game/questlog.h"
#include "common/game/serialize.h"
#include "common/game/storyscripthost.h"
#include "common/modkit/contentregistry.h"
#include "common/modkit/modgamerules.h"
#include "common/modkit/modstate.h"
#include "common/modkit/rpg_story_programs.h"
#include "common/world/records/liveinstances.h"
#include "ai_bridge/storygraph/expr.h"
#include "ai_bridge/storygraph/program.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace modkit;
using namespace storygraph;

int gFailures = 0;

void check(bool cond, const char* msg) {
  if(!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    ++gFailures;
    }
  }

StockStoryPrograms::Catalog makeSyntheticCatalog() {
  StockStoryPrograms::Catalog cat;
  cat.symbols["TEST_COUNTER"]        = 1001u;
  cat.symbols["ACT_NO"]             = 1002u;
  cat.symbols["MOB_LOCKED"]          = 1003u;
  cat.symbols["MOB_USED_COUNT"]      = 1004u;
  cat.symbols["TRIGGER_FIRED_COUNT"] = 1005u;
  cat.symbols["TEST_LABEL"]          = 1006u;
  cat.symbols["SUB_ADD_FIVE"]        = 2001u;
  cat.symbols["RUN_STORY_STEP"]      = 2002u;
  cat.symbols["COND_MOB_UNLOCKED"]   = 2003u;
  cat.symbols["ON_USE_SHRINE_S1"]    = 2004u;
  cat.symbols["EVT_GATE_TRIGGER"]    = 2005u;
  cat.symbols["DIA_GUARD_HELLO"]          = 3001u;
  cat.symbols["DIA_GUARD_COND"]           = 2006u;
  cat.symbols["DIA_GUARD_INFO"]           = 2007u;
  cat.symbols["DIA_AMB_VLK_1"]            = 3002u;
  cat.symbols["DIA_AMBIENTDEMENTOR"]      = 3003u;
  cat.symbols["DIA_AMBIENTDEMENTOR_EXIT"] = 3004u;
  cat.symbols["NPC_GUARD"]                = 4001u;
  cat.symbols["PC_HERO"]             = 4002u;

  cat.integers["TRUE"]  = 1;
  cat.integers["FALSE"] = 0;
  cat.strings["TOPIC_M7"] = "M7 Story Quest";

  // 2001: int SUB_ADD_FIVE() { TEST_COUNTER = TEST_COUNTER + 5; return TEST_COUNTER; }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2001u;
    e.name       = "SUB_ADD_FIVE";
    e.returnType = 2u; // Int
    e.program.returns = true;
    {
      Step s;
      s.kind   = Step::Store;
      s.target = ex::var("TEST_COUNTER");
      s.value  = ex::exact("+", {ex::var("TEST_COUNTER"), ex::integer(5)});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind  = Step::Return;
      s.value = ex::var("TEST_COUNTER");
      e.program.steps.push_back(std::move(s));
    }
    cat.programs.emplace(e.id, std::move(e));
  }

  // 2002: int RUN_STORY_STEP() {
  //   SUB_ADD_FIVE();
  //   ACT_NO = 2;
  //   TEST_LABEL = CONCATSTRINGS("ch=", INTTOSTRING(ACT_NO));
  //   LOG_CREATETOPIC(TOPIC_M7, 1);
  //   LOG_ADDENTRY(TOPIC_M7, "Started via RpgStoryProgramRunner");
  //   LOG_SETTOPICSTATUS(TOPIC_M7, 2);
  //   INFO_ADDCHOICE(3001, "Option A", 2001);
  //   return TEST_COUNTER;
  // }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2002u;
    e.name       = "RUN_STORY_STEP";
    e.returnType = 2u;
    e.program.returns = true;
    {
      Step s;
      s.kind = Step::Call;
      s.call = ex::fn("SUB_ADD_FIVE", {});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind   = Step::Store;
      s.target = ex::var("ACT_NO");
      s.value  = ex::integer(2);
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind   = Step::Store;
      s.target = ex::var("TEST_LABEL");
      s.value  = ex::call("CONCATSTRINGS", {ex::str("ch="), ex::call("INTTOSTRING", {ex::var("ACT_NO")})});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind = Step::Call;
      s.call = ex::call("LOG_CREATETOPIC", {ex::var("TOPIC_M7"), ex::integer(1)});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind = Step::Call;
      s.call = ex::call("LOG_ADDENTRY", {ex::var("TOPIC_M7"), ex::str("Started via RpgStoryProgramRunner")});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind = Step::Call;
      s.call = ex::call("LOG_SETTOPICSTATUS", {ex::var("TOPIC_M7"), ex::integer(2)});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind = Step::Call;
      s.call = ex::call("INFO_ADDCHOICE", {ex::integer(3001), ex::str("Option A"), ex::integer(2001)});
      e.program.steps.push_back(std::move(s));
    }
    {
      Step s;
      s.kind  = Step::Return;
      s.value = ex::var("TEST_COUNTER");
      e.program.steps.push_back(std::move(s));
    }
    cat.programs.emplace(e.id, std::move(e));
  }

  // 2003: int COND_MOB_UNLOCKED() { return MOB_LOCKED == 0; }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2003u;
    e.name       = "COND_MOB_UNLOCKED";
    e.returnType = 2u;
    e.program.returns = true;
    Step s;
    s.kind  = Step::Return;
    s.value = ex::exact("==", {ex::var("MOB_LOCKED"), ex::integer(0)});
    e.program.steps.push_back(std::move(s));
    cat.programs.emplace(e.id, std::move(e));
  }

  // 2004: void ON_USE_SHRINE_S1() { MOB_USED_COUNT = MOB_USED_COUNT + 1; }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2004u;
    e.name       = "ON_USE_SHRINE_S1";
    e.returnType = 0u;
    Step s;
    s.kind   = Step::Store;
    s.target = ex::var("MOB_USED_COUNT");
    s.value  = ex::exact("+", {ex::var("MOB_USED_COUNT"), ex::integer(1)});
    e.program.steps.push_back(std::move(s));
    cat.programs.emplace(e.id, std::move(e));
  }

  // 2005: void EVT_GATE_TRIGGER() { TRIGGER_FIRED_COUNT = TRIGGER_FIRED_COUNT + 1; }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2005u;
    e.name       = "EVT_GATE_TRIGGER";
    e.returnType = 0u;
    Step s;
    s.kind   = Step::Store;
    s.target = ex::var("TRIGGER_FIRED_COUNT");
    s.value  = ex::exact("+", {ex::var("TRIGGER_FIRED_COUNT"), ex::integer(1)});
    e.program.steps.push_back(std::move(s));
    cat.programs.emplace(e.id, std::move(e));
  }

  // 2006: int DIA_GUARD_COND() { return TEST_COUNTER >= 5; }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2006u;
    e.name       = "DIA_GUARD_COND";
    e.returnType = 2u;
    e.program.returns = true;
    Step s;
    s.kind  = Step::Return;
    s.value = ex::exact(">=", {ex::var("TEST_COUNTER"), ex::integer(5)});
    e.program.steps.push_back(std::move(s));
    cat.programs.emplace(e.id, std::move(e));
  }

  // 2007: void DIA_GUARD_INFO() { TEST_COUNTER = TEST_COUNTER + 10; }
  {
    StockStoryPrograms::Entry e;
    e.id         = 2007u;
    e.name       = "DIA_GUARD_INFO";
    e.returnType = 0u;
    Step s;
    s.kind   = Step::Store;
    s.target = ex::var("TEST_COUNTER");
    s.value  = ex::exact("+", {ex::var("TEST_COUNTER"), ex::integer(10)});
    e.program.steps.push_back(std::move(s));
    cat.programs.emplace(e.id, std::move(e));
  }

  return cat;
  }

NativeBaseCatalog::Selection makeSyntheticNativeCatalog() {
  NativeBaseCatalog::Selection sel;
  sel.directorFirstId = 50000u;
  sel.initialState = {
    {1001u, "TEST_COUNTER",        std::vector<int32_t>{0}},
    {1002u, "ACT_NO",             std::vector<int32_t>{1}},
    {1003u, "MOB_LOCKED",          std::vector<int32_t>{1}},
    {1004u, "MOB_USED_COUNT",      std::vector<int32_t>{0}},
    {1005u, "TRIGGER_FIRED_COUNT", std::vector<int32_t>{0}},
    {1006u, "TEST_LABEL",          std::vector<std::string>{""}},
    };
  sel.identities.npcs    = {{4001u, "NPC_GUARD"}, {4002u, "PC_HERO"}};
  sel.identities.dialogs = {
    {3001u, "DIA_GUARD_HELLO"}, {3002u, "DIA_AMB_VLK_1"},
    {3003u, "DIA_AMBIENTDEMENTOR"}, {3004u, "DIA_AMBIENTDEMENTOR_EXIT"}
    };
  return sel;
  }

std::vector<std::shared_ptr<DialogInstance>> makeSyntheticDialogs() {
  auto d1 = std::make_shared<DialogInstance>();
  d1->setRecordIdentity(3001u);
  d1->npc         = 4001;
  d1->nr          = 10;
  d1->important   = 0;
  d1->condition   = 2006;
  d1->information = 2007;
  d1->description = "Hail, guard!";
  d1->trade       = 0;
  d1->permanent   = 0;

  auto d2 = std::make_shared<DialogInstance>();
  d2->setRecordIdentity(3002u);
  d2->npc         = 0;
  d2->nr          = 20;
  d2->important   = 0;
  d2->condition   = 0;
  d2->information = 0;
  d2->description = "What's new in town?";
  d2->trade       = 0;
  d2->permanent   = 1;

  auto d3 = std::make_shared<DialogInstance>();
  d3->setRecordIdentity(3003u);
  d3->npc = 0;

  auto d4 = std::make_shared<DialogInstance>();
  d4->setRecordIdentity(3004u);
  d4->npc = 0;

  return {d1, d2, d3, d4};
  }

StoryBindings syntheticBindings() {
  StoryBindings bindings;
  bindings.chapterGlobal = "ACT_NO";
  return bindings;
  }

void testStoryProgramRunnerAndHost() {
  ModGameRules  rules;
  ModStateStore state;
  rules.setModStateStore(&state);

  auto& runner = rules.ensureStoryPrograms();
  runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs(),
                         {{3, 1u << uint32_t(NpcType::G2_AMBIENT), 1, "VLK_1", {3002u}}}, syntheticBindings());
  check(runner.isLoaded(), "runner should be loaded");

  int32_t result = 0;
  bool    failed = false;
  const bool ran = runner.runProgramByName("RUN_STORY_STEP", nullptr, nullptr, result, &failed);
  check(ran && !failed, "RUN_STORY_STEP should run without error");
  check(result == 5, "RUN_STORY_STEP should return 5 from SUB_ADD_FIVE");
  check(runner.globalInt("TEST_COUNTER") == 5, "TEST_COUNTER should be 5");
  check(runner.globalInt("ACT_NO") == 2, "ACT_NO should be updated to 2");
  check(RpgStoryRuntime::chapter(state) == 2, "ModStateStore chapter should mirror ACT_NO=2");
  check(runner.stringSymbol("TEST_LABEL") == "ch=2", "CONCATSTRINGS + INTTOSTRING should produce 'ch=2'");

  const auto* q = rules.story().questLog().findQuest("M7 Story Quest");
  check(q != nullptr, "LOG_CREATETOPIC should register quest in ModGameRules::story().questLog()");
  check(q != nullptr && q->status == QuestLog::Status::Success, "LOG_SETTOPICSTATUS should update quest status");
  check(q != nullptr && q->entry.size() == 1 && q->entry[0] == "Started via RpgStoryProgramRunner",
        "LOG_ADDENTRY should append quest log entry");

  const auto* dlg = runner.findInfo(3001u);
  check(dlg != nullptr && dlg->choices.size() == 1 && dlg->choices[0].text == "Option A",
        "INFO_ADDCHOICE should register sub-choice on DialogInstance");

  // ModStoryHost (IStoryScriptHost) delegation check.
  IStoryScriptHost* host = rules.storyHost();
  check(host != nullptr, "ModGameRules::storyHost() must return ModStoryHost");
  check(host->storySymbolIndex("DIA_GUARD_HELLO") == 3001, "ModStoryHost::storySymbolIndex should find dialog");
  check(host->storySymbolKind("DIA_GUARD_HELLO") == StorySymbolKind::Info, "ModStoryHost::storySymbolKind Info");
  check(host->storyDialogName(3001u) == "DIA_GUARD_HELLO", "ModStoryHost::storyDialogName");
  check(host->storyDialogFunction("DIA_GUARD_HELLO", true) == 2006u, "ModStoryHost::storyDialogFunction cond");
  check(host->storyDialogFunction("DIA_GUARD_HELLO", false) == 2007u, "ModStoryHost::storyDialogFunction info");
  check(host->preparedStockProgram(2001u) != nullptr, "ModStoryHost::preparedStockProgram");

  int32_t subRes = 0;
  bool    subFail = false;
  check(host->invokeStockProgram(2001u, subRes, &subFail) && !subFail && subRes == 10,
        "ModStoryHost::invokeStockProgram should advance TEST_COUNTER to 10");

  // Loaded DialogInstance must be bound into its ScriptVars::State slot.
  {
    auto* dlgSlot = runner.ownedInstance(3001u);
    check(dlgSlot != nullptr && *dlgSlot != nullptr && dlgSlot->get() == runner.findInfo(3001u),
          "DialogInstance must be bound into its runtime state slot");
    Program readDlgNr;
    readDlgNr.returns = true;
    Step s;
    s.kind  = Step::Return;
    s.value = ex::field(ex::inst("DIA_GUARD_HELLO"), "NR");
    readDlgNr.steps.push_back(std::move(s));
    const auto res = runner.runStoryProgram(readDlgNr, nullptr, nullptr, false);
    check(res.ok && res.returned.type == NativeValue::Int && res.returned.i == 10,
          "Prepared program should read DIA_GUARD_HELLO.NR == 10 from bound DialogInstance slot");
  }

  // ModStateSymbolBridge must share globals with RpgStoryProgramRunner.
  {
    IScriptSymbolBridge* br = rules.symbolBridge();
    check(br != nullptr, "ModGameRules::symbolBridge() must be non-null");
    check(br->getInt("TEST_COUNTER") == 10, "symbolBridge::getInt should read runner global TEST_COUNTER=10");
    check(br->setInt("TEST_COUNTER", 21) && runner.globalInt("TEST_COUNTER") == 21,
          "symbolBridge::setInt should write through to runner global TEST_COUNTER");
    check(br->getText("TOPIC_M7") == "M7 Story Quest", "symbolBridge::getText should read runner string symbol");
  }

  // Known dialog normalization (`DIA_GUARD_HELLO` <-> `base_gothic:dia_guard_hello`).
  runner.setNpcInfoKnown(4002u, 3001u);
  check(rules.hasKnownDialog("DIA_GUARD_HELLO"), "hasKnownDialog uppercase stock name");
  check(rules.hasKnownDialog("base_gothic:dia_guard_hello"), "hasKnownDialog canonical base_gothic:* name");

  // Director variable via OwnSymbols (`addStoryVariable` returns empty string on success, error message otherwise).
  const std::string dirVarErr = host->addStoryVariable("DIR_M7_FLAG", 42);
  check(dirVarErr.empty(), "addStoryVariable should return empty error string on success");
  check(host->hasDirectorNpcVisual(), "hasDirectorNpcVisual should be true when story programs are loaded");
  check(host->findDirectorSymbol("DIR_M7_FLAG").has_value(), "findDirectorSymbol should locate DIR_M7_FLAG");
  check(host->directorIntValue("DIR_M7_FLAG") == 42, "directorIntValue should read 42");
  check(host->setDirectorIntValue("DIR_M7_FLAG", 77) && host->directorIntValue("DIR_M7_FLAG") == 77,
        "setDirectorIntValue should update DIR_M7_FLAG to 77");
  }

void testMobsiAndWorldTriggers() {
  ModGameRules rules;
  auto& runner = rules.ensureStoryPrograms();
  runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs());

  // Fake Npc pointer is never dereferenced by COND_MOB_UNLOCKED / ON_USE_SHRINE_S1 when passed via invokeCond/useInteractive;
  // test via runProgramByName + ModGameRules::invokeWorldTrigger + ModGameRules::useInteractive(nullptr, ...).
  int32_t condVal = -1;
  bool    failed  = false;
  check(runner.runProgramByName("COND_MOB_UNLOCKED", nullptr, nullptr, condVal, &failed) && !failed && condVal == 0,
        "MOB_LOCKED=1 => COND_MOB_UNLOCKED should return 0");
  runner.setGlobalInt("MOB_LOCKED", 0);
  check(runner.runProgramByName("COND_MOB_UNLOCKED", nullptr, nullptr, condVal, &failed) && !failed && condVal == 1,
        "MOB_LOCKED=0 => COND_MOB_UNLOCKED should return 1");

  // useInteractive falls through to RpgStoryProgramRunner.
  rules.useInteractive(nullptr, "ON_USE_SHRINE_S1");
  check(runner.globalInt("MOB_USED_COUNT") == 1, "useInteractive should execute ON_USE_SHRINE_S1");

  // invokeWorldTrigger falls through to RpgStoryProgramRunner unless handled by declarative/Luau hook.
  rules.invokeWorldTrigger("EVT_GATE_TRIGGER");
  check(runner.globalInt("TRIGGER_FIRED_COUNT") == 1, "invokeWorldTrigger should run EVT_GATE_TRIGGER");

  rules.setWorldTriggerHandledCallback([](std::string_view fn) { return fn == "EVT_GATE_TRIGGER"; });
  rules.invokeWorldTrigger("EVT_GATE_TRIGGER");
  check(runner.globalInt("TRIGGER_FIRED_COUNT") == 1, "worldTriggerHandledCallback should suppress stock trigger");
  }

void testDialogChoicesPatchAndAmbient() {
  ContentRegistry reg;
  std::string     err;
  const char* ambientJson = R"JSON({
    "ambient_dialogs": [
      { "guild": 3, "npc_types": 1, "voice": 1, "suffix": "VLK_1", "dialogs": ["DIA_AMB_VLK_1"] }
    ]
  })JSON";
  check(reg.loadDataJson("base_gothic", ambientJson, err), "ContentRegistry should parse ambient_dialogs JSON");
  check(reg.ambientDialogs().size() == 1 && reg.ambientDialogs()[0].suffix == "VLK_1",
        "ContentRegistry::ambientDialogs() should expose parsed selector");
  check(reg.freeze(err), "registry freeze should succeed");

  ModGameRules rules;
  rules.setContentRegistry(&reg);
  auto& runner = rules.ensureStoryPrograms();
  // Pass non-empty defaults (like initFromBase does) and verify ContentRegistry overrides VLK_1 topics.
  runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs(),
                         {{3, 1u << uint32_t(NpcType::G2_AMBIENT), 1, "VLK_1", {}}});
  check(runner.ambientDialogSelectors().size() == 1 &&
        runner.ambientDialogSelectors()[0].topics.size() == 1 &&
        runner.ambientDialogSelectors()[0].topics[0] == 3002u,
        "runner should merge/override ambient selectors from ContentRegistry even when defaults are non-empty");

  // Ambient assignment to a VLK voice-1 G2_AMBIENT NPC.
  auto citizen = std::make_shared<NpcInstance>();
  citizen->setRecordIdentity(4001u);
  citizen->guild = 3;
  citizen->type  = NpcType::G2_AMBIENT;
  citizen->voice = 1;
  runner.assignAmbientInfos(citizen);
  check(runner.findInfo(3002u)->npc == 4001, "B_ASSIGNAMBIENTINFOS should bind DIA_AMB_VLK_1 to citizen");

  auto hero = std::make_shared<NpcInstance>();
  hero->setRecordIdentity(4002u);

  // Before TEST_COUNTER >= 5, DIA_GUARD_HELLO condition is false, only ambient dialog is offered.
  auto choicesBefore = rules.dialogChoices(hero, citizen, {}, false);
  check(choicesBefore.size() == 1 && choicesBefore[0].infoSymbol == 3002u,
        "Only ambient dialog should show before TEST_COUNTER >= 5");

  runner.setGlobalInt("TEST_COUNTER", 5);
  auto choicesAfter = rules.dialogChoices(hero, citizen, {}, false);
  check(choicesAfter.size() == 2 && choicesAfter[0].infoSymbol == 3001u && choicesAfter[1].infoSymbol == 3002u,
        "Both DIA_GUARD_HELLO and ambient dialog should show sorted by nr");

  // Special Seeker (GIL_DMT=11, voice=19, empty suffix) ambient selector must assign DIA_AMBIENTDEMENTOR*.
  runner.setAmbientSelectors(RpgStoryProgramRunner::defaultG2AmbientSelectors());
  auto seeker = std::make_shared<NpcInstance>();
  seeker->setRecordIdentity(4099u);
  seeker->guild = 11;
  seeker->type  = NpcType::G2_AMBIENT;
  seeker->voice = 19;
  runner.assignAmbientInfos(seeker);
  check(runner.findInfo(3003u)->npc == 4099 && runner.findInfo(3004u)->npc == 4099,
        "Seeker ambient selector must assign DIA_AMBIENTDEMENTOR and DIA_AMBIENTDEMENTOR_EXIT");
  }

void testSaveLoadRoundTrip() {
  std::vector<uint8_t> buffer;
  {
    ModGameRules rules;
    auto& runner = rules.ensureStoryPrograms();
    runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs());
    runner.setGlobalInt("TEST_COUNTER", 123);
    runner.setNpcInfoKnown(4002u, 3001u);
    std::string why;
    check(runner.ownSymbols().addInt("DIR_SAVED_VAR", why), "addInt DIR_SAVED_VAR");
    check(runner.ownSymbols().setInt("DIR_SAVED_VAR", 999), "setInt DIR_SAVED_VAR");

    Tempest::MemWriter writer(buffer);
    Serialize fout(writer);
    fout.setEntry("game/director");
    runner.saveDirectorSymbols(fout);
    fout.setEntry("game/runtime");
    runner.saveRuntimeState(fout);
    fout.setEntry("game/dialogs");
    runner.saveKnownDialogs(fout);
  }

  {
    ModGameRules rules;
    auto& runner = rules.ensureStoryPrograms();
    runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs());

    Tempest::MemReader reader(buffer);
    Serialize fin(reader);
    check(fin.setEntry("game/director") && runner.loadDirectorSymbols(fin), "loadDirectorSymbols");
    check(fin.setEntry("game/runtime"), "setEntry game/runtime");
    runner.loadRuntimeState(fin);
    check(fin.setEntry("game/dialogs"), "setEntry game/dialogs");
    runner.loadKnownDialogs(fin);

    check(runner.globalInt("TEST_COUNTER") == 123, "saved TEST_COUNTER=123 should round-trip");
    check(runner.doesNpcKnowInfo(4002u, 3001u), "saved dlgKnownInfos should round-trip");
    check(runner.ownSymbols().intValue("DIR_SAVED_VAR") == 999, "saved DIR_SAVED_VAR=999 should round-trip");
  }
  }

void testStoryHooksSwampratFix() {
  const std::string path = std::string(MODKIT_REPO_ROOT) + "/sdk/content/native/common/import/basegothic_story.cpp";
  std::ifstream in(path);
  check(bool(in), "basegothic_story.cpp should be readable");
  const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  check(content.find("SWAMPRAT        = \"ALLIGATORJACK_KROKOSKILLED\"") != std::string::npos,
        "story_hooks.luau must map SWAMPRAT to ALLIGATORJACK_KROKOSKILLED (#2210)");
  check(content.find("ALLIGATOR       = \"ALLIGATORJACK_KROKOSKILLED\"") == std::string::npos,
        "stale ALLIGATOR key must be removed (#2210)");
  }

void testIssue2212Regressions() {
  // 1. createNpc binds newly created authored NPCs to ScriptVars::State immediately (#2212 item 3).
  {
    ModGameRules rules;
    auto& runner = rules.ensureStoryPrograms();
    runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs());
    uint32_t kind = 0;
    // Pass a non-null dummy owner pointer; createNpc only stores the pointer without dereferencing it.
    Npc* dummyOwner = reinterpret_cast<Npc*>(uintptr_t(0x1000));
    auto rec = rules.createNpc(*dummyOwner, 4002u, "WP_TEST", kind);
    check(kind == 4002u, "createNpc should preserve authored runtime id 4002");
    auto* slot = runner.ownedInstance(4002u);
    check(slot != nullptr && slot->get() == static_cast<NpcInstance*>(rec.get()),
          "createNpc must bind authored NPC into ScriptVars::State slot (#2212)");
    rules.detachNpc(rec, *dummyOwner);
  }

  // 2. storyChapterValue() prefers live ACT_NO from storyPrograms() & savePerc/saveQuests round-trip.
  {
    std::vector<uint8_t> buf;
    ModStateStore store;
    {
      ModGameRules rules;
      rules.setModStateStore(&store);
      auto& runner = rules.ensureStoryPrograms();
      auto cat = makeSyntheticNativeCatalog();
      runner.initFromCatalog(makeSyntheticCatalog(), std::move(cat), makeSyntheticDialogs(), {}, syntheticBindings());
      check(runner.setGlobalInt("ACT_NO", 3), "setGlobalInt ACT_NO=3");
      check(rules.storyChapterValue() == 3, "storyChapterValue() should reflect ACT_NO=3 from storyPrograms");
      rules.percRangesMut().range[PERC_ASSESSPLAYER] = 2222;
      runner.setNpcInfoKnown(4002u, 3001u);

      Tempest::MemWriter w(buf);
      Serialize fout(w);
      fout.setEntry("game/perc");
      rules.savePerc(fout);
      fout.setEntry("game/quests");
      rules.saveQuests(fout);
    }
    {
      ModGameRules rules;
      rules.setModStateStore(&store);
      auto& runner = rules.ensureStoryPrograms();
      runner.initFromCatalog(makeSyntheticCatalog(), makeSyntheticNativeCatalog(), makeSyntheticDialogs());

      Tempest::MemReader r(buf);
      Serialize fin(r);
      check(fin.setEntry("game/perc"), "setEntry game/perc");
      rules.loadPerc(fin);
      check(rules.percRanges().range[PERC_ASSESSPLAYER] == 2222, "loadPerc should restore PERC_ASSESSPLAYER=2222");
      check(fin.setEntry("game/quests"), "setEntry game/quests");
      rules.loadQuests(fin);
      check(runner.doesNpcKnowInfo(4002u, 3001u), "loadQuests should restore known dialogs");
    }
  }
  }

} // namespace

int main() {
  testStoryProgramRunnerAndHost();
  testMobsiAndWorldTriggers();
  testDialogChoicesPatchAndAmbient();
  testSaveLoadRoundTrip();
  testStoryHooksSwampratFix();
  testIssue2212Regressions();

  if(gFailures != 0) {
    std::cerr << "[FAIL] modkit_m7_contract: " << gFailures << " failure(s)\n";
    return 1;
    }
  std::cout << "[PASS] modkit_m7_contract: all M7f StoryProgramRunner + ModStoryHost + MOBSI + ambient + save contracts passed\n";
  return 0;
  }
