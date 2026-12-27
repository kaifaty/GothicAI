// Round-5 & Round-6 Codex P2 regressions compiled into `gothic-modkit-patches-contract`:
//   - UI string patches (`4821430202`): GameScript::stringSymbol honors UI string overrides & removal
//   - Disabled/removed item filtering (`4821430207`): Vob::create, Inventory::addItem, wld_insertitem, createinvitem/items
//   - Placement world_id relocation (`4821430214`): original world suppression, destination 1x spawn, same-world no-dup
//   - Patched routine schedule (`4822291689`): live Npc routine reflects patched rows; removed routine yields 0 rows cleanly
//   - Lesson dialog caption preservation (`4822291700`): unrelated field patch keeps `(cost, LP)` suffix; title patch updates description
//   - AI bridge chest startItems (`4822291704`): NpcChests::of parses canonical `ns:item[:count]` into valid `start` + `items` JSON
//   - Activity patches (`4822929851`): eventActivity() reflects patched mob/point fields; removed activity erased cleanly
//   - Patched dialog npc owner (`4822929862`): moving stock dialog `npc` removes it from old NPC and exposes it on new NPC
//   - Patched spell fields (`4822929869`): spellDesc(SPL_FIREBOLT) honors patched damage/damage_type/range while preserving other fields
//   - Bridge NPC lookup (`4822929885`): storyNpcId (exact & uppercase) and storyNpcName resolve declarative mod NPCs cleanly
//   - Patched spell cost_mana (`4824117331`): directRuneManaCost, invokeMana admission/rejection, and invokeSpell mana debit
//   - Disabled NPC boundary filtering (`4824117342`): wld_spawnnpcrange and wld_insertnpc skip disabled stock NPCs
//   - Array element merge preservation (`4824945958`): op:"merge" on batches[0] preserves omitted fields while op:"set" replaces
//   - Patched stock trade trader_id relocation (`4824945949`): B_GIVETRADEINV_MATTEO skips Matteo and grants to new owner Bartok
//   - Disabled/removed stock spells (`4824945936`): directRuneManaCost==0, invokeMana/Release==SPL_SENDSTOP, invokeSpell no mana debit

#include "ai_bridge/npcchests.h"
#include "asset/activitydefinitions.h"
#include "commandline.h"
#include "game/gamerules.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "game/gamesession.h"
#include "game/rpgvocabulary.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/records/spellrecord.h"
#include "world/world.h"
#include "worlddata.h"

#include <rapidjson/document.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void setEnvLocal(const char* name, const char* value) {
#if defined(_WIN32)
  _putenv_s(name, value ? value : "");
#else
  if(value != nullptr)
    setenv(name, value, 1);
  else
    unsetenv(name);
#endif
  }

void writeFileText(const fs::path& p, const std::string& body) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  if(!out)
    throw std::runtime_error("Cannot open " + p.string());
  out.write(body.data(), std::streamsize(body.size()));
  }

std::string toLowerAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  return out;
  }

} // namespace

int testRound5PatchRegressions(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  int localFails = 0;
  auto check = [&](bool cond, const char* expr, int line) {
    if(!cond) {
      std::fprintf(stderr, "FAIL reloc line %d: %s\n", line, expr);
      ++localFails;
      }
    };
#define RCHECK(expr) check(bool(expr), #expr, __LINE__)

  fs::path gothicDir = g2Arg;
  if(fs::is_regular_file(g2Arg / "base.json")) {
    setEnvLocal("OPENGOTHIC_BASE", g2Arg.string().c_str());
    if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && *envG2 != '\0')
      gothicDir = fs::path(envG2);
    } else {
    setEnvLocal("OPENGOTHIC_BASE", nullptr);
    }
  setEnvLocal("OPENGOTHIC_BASE_STORE", "");
  setEnvLocal("OPENGOTHIC_MODS_DISABLED", nullptr);
  setEnvLocal("OPENGOTHIC_GAME", nullptr);
  setEnvLocal("OPENGOTHIC_CONTENT", nullptr);
  setEnvLocal("OPENGOTHIC_ENGINE_CORE", nullptr);

  // Step 0 (4824945958): Array element `op: "merge"` preserves omitted fields while `op: "set"` replaces
  {
    modkit::ContentRegistry creg;
    std::string cerr;
    modkit::ItemArchetype gold;
    gold.id        = "base_gothic:itmi_gold";
    gold.runtimeId = 1;
    gold.ownerMod  = "base_gothic";
    RCHECK(creg.registerItem(std::move(gold), cerr));

    auto makeTrade = [](std::string id) {
      modkit::TradeDef td;
      td.id           = std::move(id);
      td.traderId     = "base_gothic:vlk_416_matteo";
      td.functionName = "B_GIVETRADEINV_TEST";
      td.ownerMod     = "base_gothic";
      modkit::TradeBatchDef b;
      b.id             = "CH1_KEEP";
      b.minimumChapter = 1;
      b.once           = true;
      b.grants.push_back(modkit::TradeGrantDef{"base_gothic:itmi_gold", {}, 10u});
      td.batches.push_back(std::move(b));
      return td;
      };
    RCHECK(creg.registerTrade(makeTrade("base_gothic:t_merge"), cerr));
    RCHECK(creg.registerTrade(makeTrade("base_gothic:t_set"), cerr));

    std::vector<std::string> warns;
    const bool ok = creg.applyPatchesJson("patch_mod", R"({
  "patches": [
    {"domain":"trades","target":"base_gothic:t_merge","op":"merge","field":"batches[0]","value":{"minimum_chapter":5}},
    {"domain":"trades","target":"base_gothic:t_set","op":"set","field":"batches[0]","value":{"minimum_chapter":5}}
  ]
})", warns, cerr);
    RCHECK(ok && cerr.empty());
    const auto* tm = creg.findTrade("base_gothic:t_merge");
    const auto* ts = creg.findTrade("base_gothic:t_set");
    RCHECK(tm != nullptr && tm->batches.size() == 1u);
    if(tm != nullptr && !tm->batches.empty()) {
      RCHECK(tm->batches[0].minimumChapter == 5);
      RCHECK(tm->batches[0].id == "CH1_KEEP");
      RCHECK(tm->batches[0].grants.size() == 1u && tm->batches[0].grants[0].itemId == "base_gothic:itmi_gold" &&
             tm->batches[0].grants[0].amount == 10u);
      }
    RCHECK(ts != nullptr && ts->batches.size() == 1u);
    if(ts != nullptr && !ts->batches.empty()) {
      RCHECK(ts->batches[0].minimumChapter == 5);
      RCHECK(ts->batches[0].id.empty());
      RCHECK(ts->batches[0].grants.empty());
      }
  }

  // Step 1: Discover a real oCItem VOB and an owned oCMobContainer chest in NEWWORLD.ZEN
  std::string vobItemUpper;
  std::string ownedKey;
  uint32_t    ownedChestId = 0;
  std::string ownedChestOwner;
  std::string ownedChestMobId;
  {
    setEnvLocal("OPENGOTHIC_MODS", nullptr);
    const std::string g2Str = gothicDir.string();
    const char* argv[] = {"gothic-modkit-patches-contract", "-g", g2Str.c_str(), "-nomenu", "-nointro"};
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    Resources res;
    Gothic g;
    g.setupGlobalScripts();
    const auto worldData = WorldData::read(Resources::worldBaseDir("NEWWORLD.ZEN"));
    auto isPreferredOwner = [](const std::string& owner) {
      return owner.find("LOBART") != std::string::npos ||
             owner.find("LEE") != std::string::npos ||
             owner.find("RUKHAR") != std::string::npos;
      };
    const auto directory=Resources::worldBaseDir("NEWWORLD.ZEN");
    const auto catalogue=WorldEntities::Catalogue::open(directory/"entities",readWorldChunkManifest(directory));
    for(auto& block:catalogue.blocks()) {
      if(block.kind!=WorldEntities::Kind::Pickup) continue;
      for(auto& entry:catalogue.read(block.kind,block.cell)) {
        auto& item=std::get<WorldEntities::Pickup>(entry.value);
        if(!item.instance.empty() && item.instance!="ITFO_ADDON_SHELLFLESH") {
          vobItemUpper=item.instance;
          break;
          }
        }
      if(!vobItemUpper.empty()) break;
      }
    for(const auto& c:worldData.scene) {
      if(c->role!=WorldEntities::Role::Container) continue;
            if(!c->use->owner.empty() && (ownedChestId == 0 || (isPreferredOwner(c->use->owner) && !isPreferredOwner(ownedChestOwner)))) {
              ownedChestId    = c->handle;
              ownedKey=c->placement.path;
              ownedChestOwner = c->use->owner;
              if(!c->name.empty()) {
                ownedChestMobId.clear();
                for(char ch : c->name)
                  ownedChestMobId.push_back(char(std::toupper(static_cast<unsigned char>(ch))));
                } else {
                ownedChestMobId = "MOB_" + std::to_string(long(std::lround(c->position.x))) + "_" +
                                  std::to_string(long(std::lround(c->position.y))) + "_" +
                                  std::to_string(long(std::lround(c->position.z)));
                }
              }
      }
    RCHECK(!vobItemUpper.empty());
    RCHECK(ownedChestId != 0 && !ownedChestOwner.empty() && !ownedChestMobId.empty());
  }
  const std::string vobItemId = "base_gothic:" + toLowerAscii(vobItemUpper);

  // Step 2: Create isolated regression mod patching UI strings, disabled/removed items, placements, routines & dialogs
  const fs::path modsRoot = tmpRoot / "round5_mods";
  const fs::path modDir   = modsRoot / "reloc_mod";
  fs::remove_all(modsRoot);
  writeFileText(modDir / "mod.json", R"({
  "id": "reloc_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["base_gothic"],
  "data": ["data/npcs.json", "data/placements.json"],
  "patches": ["patches/r5.json"]
})");
  writeFileText(modDir / "data" / "npcs.json", R"({
  "npcs": [
    {
      "id": "reloc_mod:bridge_scout",
      "name": "Bridge Scout",
      "skeleton": "HUMANS.MDS",
      "guild": 1,
      "level": 5
    }
  ]
})");
  {
    std::ostringstream pl;
    pl << R"({"placements":[)"
       << R"({"id":"reloc_mod:newworld_mob_)" << ownedChestId << R"(","placement_key":")" << ownedKey << R"(","world_id":"base_gothic:newworld","kind":"mob","locked":false,)"
       << R"("loot":[{"item_id":"base_gothic:itmi_gold","count":5},{"item_id":"base_gothic:itfo_apple","count":1}]},)"
       << R"({"id":"reloc_mod:spawn_bridge_scout","world_id":"base_gothic:newworld","kind":"npc","archetype_id":"reloc_mod:bridge_scout","waypoint":"START"})"
       << R"(]})";
    writeFileText(modDir / "data" / "placements.json", pl.str());
  }
  {
    std::ostringstream js;
    js << R"({"patches":[)"
       << R"({"domain":"strings","target":"base_gothic:print_kosten","op":"merge","field":"text.default","value":"COST_PATCHED:"},)"
       << R"({"domain":"strings","target":"base_gothic:print_lp","op":"remove"},)"
       << R"({"domain":"items","target":")" << vobItemId << R"(","op":"disable"},)"
       << R"({"domain":"items","target":"base_gothic:itfo_addon_shellflesh","op":"remove"},)"
       << R"({"domain":"placements","target":"base_gothic:newworld_279","op":"merge","set":{"world_id":"base_gothic:oldworld","waypoint":"OC1"}},)"
       << R"({"domain":"placements","target":"base_gothic:oldworld_166","op":"merge","set":{"world_id":"base_gothic:newworld","waypoint":"START"}},)"
       << R"({"domain":"placements","target":"base_gothic:newworld_14","op":"merge","field":"world_id","value":"base_gothic:newworld"},)"
       << R"({"domain":"routines","target":"base_gothic:rtn_start_425","op":"set","field":"rows","value":[{"start_hour":6,"start_minute":15,"end_hour":19,"end_minute":45,"state_id":"ZS_STAND_GUARDING","waypoint":"START"}]},)"
       << R"({"domain":"routines","target":"base_gothic:rtn_start_413","op":"remove"},)"
       << R"({"domain":"dialogs","target":"base_gothic:dia_bartok_teachsneak","op":"merge","field":"nr","value":777},)"
       << R"({"domain":"dialogs","target":"base_gothic:dia_thorben_teach","op":"merge","field":"title","value":"THORBEN_TRAIN_PATCHED"},)"
       << R"({"domain":"dialogs","target":"base_gothic:dia_thorben_teach","op":"merge","field":"npc","value":"base_gothic:vlk_440_bartok"},)"
       << R"({"domain":"activities","target":"base_gothic:zs_stand_guarding","op":"merge","field":"approach_distance","value":777},)"
       << R"({"domain":"activities","target":"base_gothic:zs_stand_guarding","op":"merge","field":"timer_seconds","value":17},)"
       << R"({"domain":"activities","target":"base_gothic:zs_stand_guarding","op":"merge","field":"scheme","value":"GUARD_PATCHED"},)"
       << R"({"domain":"activities","target":"base_gothic:zs_smith_anvil","op":"merge","field":"approach_distance","value":333},)"
       << R"({"domain":"activities","target":"base_gothic:zs_smith_anvil","op":"merge","field":"scheme","value":"ANVIL_PATCHED"},)"
       << R"({"domain":"activities","target":"base_gothic:zs_cook_cauldron","op":"remove"},)"
       << R"({"domain":"spells","target":"base_gothic:spell_firebolt","op":"merge","field":"damage","value":123},)"
       << R"({"domain":"spells","target":"base_gothic:spell_firebolt","op":"merge","field":"damage_type","value":"fire"},)"
       << R"({"domain":"spells","target":"base_gothic:spell_firebolt","op":"merge","field":"range","value":4321.0},)"
       << R"({"domain":"spells","target":"base_gothic:spell_firebolt","op":"merge","field":"cost_mana","value":42},)"
       << R"({"domain":"trades","target":"base_gothic:b_givetradeinv_matteo","op":"merge","field":"trader_id","value":"base_gothic:vlk_440_bartok"},)"
       << R"({"domain":"trades","target":"base_gothic:b_givetradeinv_matteo","op":"array_add","field":"batches[0].grants","value":{"item_id":"base_gothic:itmw_1h_sld_sword","amount":17}},)"
       << R"({"domain":"npcs","target":"base_gothic:summoned_skeleton","op":"disable"},)"
       << R"({"domain":"npcs","target":"base_gothic:vlk_425_regis","op":"merge","set":{"protections.fly":33,"protections.barrier":44}},)"
       << R"({"domain":"ou","target":"base_gothic:svm_1_milgreetings","op":"disable"},)"
       << R"({"domain":"ou","target":"base_gothic:svm_1_palgreetings","op":"remove"})"
       << R"(]})";
    writeFileText(modDir / "patches" / "r5.json", js.str());
  }

  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = modsRoot.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  setEnvLocal("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvLocal("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());

  {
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

  // Step 3: Verify NEWWORLD.ZEN
  {
    auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
    auto* vm     = dynamic_cast<modkit::ModGameRules*>(session->rules());
    auto* sp     = vm != nullptr ? vm->storyPrograms() : nullptr;
    auto* world  = session->world();
    Npc* player  = session->player();
    const auto& reg = session->contentRegistry();
    RCHECK(vm != nullptr && sp != nullptr && world != nullptr && player != nullptr);

    // 4821430202: GameScript::stringSymbol honors UI string patches & removal
    RCHECK(vm->stringSymbol("PRINT_KOSTEN") == "COST_PATCHED:");
    RCHECK(vm->stringSymbol("PRINT_LP").empty());

    // 4821430207: Disabled oCItem skipped in Vob::create, Inventory::addItem, wld_insertitem, createinvitem/items
    const auto disItemOpt = reg.runtimeIdOfItem(vobItemId);
    RCHECK(disItemOpt.has_value());
    if(disItemOpt.has_value()) {
      const uint32_t rtId = *disItemOpt;
      RCHECK(world->findItemByInstance(rtId) == nullptr);
      RCHECK(player->addItem(rtId, 1u) == nullptr);
      RCHECK(sp->callStoryFunction("WLD_INSERTITEM", player, player, {int32_t(rtId), std::string("START")}).ok);
      RCHECK(world->findItemByInstance(rtId) == nullptr);
      RCHECK(sp->callStoryFunction("CREATEINVITEM", player, player, {player, int32_t(rtId)}).ok);
      RCHECK(sp->callStoryFunction("CREATEINVITEMS", player, player, {player, int32_t(rtId), int32_t(3)}).ok);
      RCHECK(player->itemCount(rtId) == 0u);
      }

    // 4821430207: Removed item blocked in Inventory::addItem, wld_insertitem, createinvitem/items
    const size_t remSym = vm->findSymbolIndex("ITFO_ADDON_SHELLFLESH");
    RCHECK(remSym != size_t(-1));
    if(remSym != size_t(-1)) {
      RCHECK(player->addItem(remSym, 1u) == nullptr);
      RCHECK(sp->callStoryFunction("WLD_INSERTITEM", player, player, {int32_t(remSym), std::string("START")}).ok);
      RCHECK(world->findItemByInstance(remSym) == nullptr);
      RCHECK(sp->callStoryFunction("CREATEINVITEM", player, player, {player, int32_t(remSym)}).ok);
      RCHECK(sp->callStoryFunction("CREATEINVITEMS", player, player, {player, int32_t(remSym), int32_t(2)}).ok);
      RCHECK(player->itemCount(remSym) == 0u);
      }

    // 4821430214: Placement world_id relocation in NEWWORLD.ZEN
    const auto bugOpt    = reg.runtimeIdOfNpc("base_gothic:ygiant_bug_vinoritual1");
    const auto lurkerOpt = reg.runtimeIdOfNpc("base_gothic:kervo_lurker1");
    const auto regisOpt  = reg.runtimeIdOfNpc("base_gothic:vlk_425_regis");
    RCHECK(bugOpt.has_value() && lurkerOpt.has_value() && regisOpt.has_value());
    if(bugOpt.has_value())
      RCHECK(world->findNpcByInstance(*bugOpt) == nullptr);
    if(lurkerOpt.has_value())
      RCHECK(world->findNpcByInstance(*lurkerOpt, 0) != nullptr && world->findNpcByInstance(*lurkerOpt, 1) == nullptr);
    if(regisOpt.has_value())
      RCHECK(world->findNpcByInstance(*regisOpt, 0) != nullptr && world->findNpcByInstance(*regisOpt, 1) == nullptr);

    // 4822291689: Patched stock routine updates spawned NPC's live schedule; removed routine yields 0 rows cleanly
    if(regisOpt.has_value()) {
      const Npc* regisNpc = world->findNpcByInstance(*regisOpt, 0);
      RCHECK(regisNpc != nullptr);
      if(regisNpc != nullptr) {
        // #2113 item 2: protections.fly & protections.barrier patched onto stock NPC overlay
        RCHECK(regisNpc->protection(PROT_FLY) == 33);
        RCHECK(regisNpc->protection(PROT_BARRIER) == 44);
        size_t routineCount = 0;
        regisNpc->forEachRoutine([&](const Npc::RoutineInfo& r) {
          ++routineCount;
          RCHECK(r.start.hour() == 6 && r.start.minute() == 15);
          RCHECK(r.end.hour() == 19 && r.end.minute() == 45);
          RCHECK(r.point == "START");
          RCHECK(r.state.ptr == vm->findSymbolIndex("ZS_STAND_GUARDING"));
          });
        RCHECK(routineCount == 1u);
        }
      }
    const auto bosperOpt = reg.runtimeIdOfNpc("base_gothic:vlk_413_bosper");
    RCHECK(bosperOpt.has_value());
    if(bosperOpt.has_value()) {
      const Npc* bosperNpc = world->findNpcByInstance(*bosperOpt, 0);
      RCHECK(bosperNpc != nullptr);
      if(bosperNpc != nullptr) {
        size_t routineCount = 0;
        bosperNpc->forEachRoutine([&](const Npc::RoutineInfo&) { ++routineCount; });
        RCHECK(routineCount == 0u);
        }
      }

    // 4822291700 & 4822929862: Lesson caption preserved on nr patch; title + npc owner move removes from Thorben and exposes on Bartok
    RCHECK(sp->setGlobalInt("BARTOK_TEACHPLAYER", 1));
    RCHECK(sp->setGlobalInt("THORBEN_TEACHPLAYER", 1));
    const auto bartokOpt  = reg.runtimeIdOfNpc("base_gothic:vlk_440_bartok");
    const auto thorbenOpt = reg.runtimeIdOfNpc("base_gothic:vlk_462_thorben");
    RCHECK(bartokOpt.has_value() && thorbenOpt.has_value());
    if(bartokOpt.has_value()) {
      Npc* bartokNpc = world->findNpcByInstance(*bartokOpt, 0);
      RCHECK(bartokNpc != nullptr);
      if(bartokNpc != nullptr) {
        const auto choices = vm->dialogChoices(player->handlePtr(), bartokNpc->handlePtr(), {}, false);
        bool sawBartokLesson = false;
        bool sawMovedPatchedTitle = false;
        const std::string_view prefix = "\xD0\x9D\xD0\xB0\xD1\x83\xD1\x87\xD0\xB8 \xD0\xBC\xD0\xB5\xD0\xBD\xD1\x8F \xD0\xBA\xD1\x80\xD0\xB0\xD1\x81\xD1\x82\xD1\x8C\xD1\x81\xD1\x8F!";
        for(const auto& ch : choices) {
          if(ch.sort == 777 && ch.title.rfind(prefix.data(), 0) == 0 && ch.title.size() > prefix.size())
            sawBartokLesson = true;
          if(ch.title == "THORBEN_TRAIN_PATCHED")
            sawMovedPatchedTitle = true;
          }
        RCHECK(sawBartokLesson);
        RCHECK(sawMovedPatchedTitle);
        }
      }
    if(thorbenOpt.has_value()) {
      Npc* thorbenNpc = world->findNpcByInstance(*thorbenOpt, 0);
      RCHECK(thorbenNpc != nullptr);
      if(thorbenNpc != nullptr) {
        const auto choices = vm->dialogChoices(player->handlePtr(), thorbenNpc->handlePtr(), {}, false);
        bool sawOnOldOwner = false;
        for(const auto& ch : choices) {
          if(ch.title == "THORBEN_TRAIN_PATCHED")
            sawOnOldOwner = true;
          }
        RCHECK(!sawOnOldOwner);
        }
      }

    // 4822291704: AI bridge NpcChests::of parses canonical `ns:item[:count]` startItems cleanly
    const auto ownerOpt = reg.runtimeIdOfNpc("base_gothic:" + toLowerAscii(ownedChestOwner));
    RCHECK(ownerOpt.has_value());
    if(ownerOpt.has_value()) {
      Npc* ownerNpc = world->findNpcByInstance(*ownerOpt, 0);
      RCHECK(ownerNpc != nullptr);
      if(ownerNpc != nullptr) {
        const std::string chestsJson = NpcChests::of(*world, *ownerNpc);
        rapidjson::Document cd;
        cd.Parse(chestsJson.data(), chestsJson.size());
        RCHECK(!cd.HasParseError() && cd.IsArray());
        bool foundPatchedChest = false;
        if(!cd.HasParseError() && cd.IsArray()) {
          for(const auto& entry : cd.GetArray()) {
            if(!entry.IsObject() || !entry.HasMember("id") || !entry["id"].IsString())
              continue;
            if(std::string_view(entry["id"].GetString()) != ownedChestMobId)
              continue;
            foundPatchedChest = true;
            RCHECK(entry.HasMember("start") && entry["start"].IsArray() && entry["start"].Size() == 2u);
            if(entry.HasMember("start") && entry["start"].IsArray() && entry["start"].Size() == 2u) {
              const auto& s0 = entry["start"][0];
              const auto& s1 = entry["start"][1];
              RCHECK(s0.IsObject() && std::string_view(s0["item"].GetString()) == "ITMI_GOLD" && s0["count"].GetInt64() == 5);
              RCHECK(s1.IsObject() && std::string_view(s1["item"].GetString()) == "ITFO_APPLE" && s1["count"].GetInt64() == 1);
              }
            RCHECK(entry.HasMember("items") && entry["items"].IsArray() && entry["items"].Size() == 2u);
            if(entry.HasMember("items") && entry["items"].IsArray()) {
              bool sawGold = false, sawApple = false;
              for(const auto& it : entry["items"].GetArray()) {
                if(!it.IsObject())
                  continue;
                if(std::string_view(it["item"].GetString()) == "ITMI_GOLD" && it["count"].GetUint64() == 5u)
                  sawGold = true;
                if(std::string_view(it["item"].GetString()) == "ITFO_APPLE" && it["count"].GetUint64() == 1u)
                  sawApple = true;
                }
              RCHECK(sawGold && sawApple);
              }
            break;
            }
          }
        RCHECK(foundPatchedChest);
        }
      }

    // 4822929851: Activity patches propagate into live activityDefinitions; removed activity phases are erased cleanly
    const size_t guardSym    = vm->findSymbolIndex("ZS_STAND_GUARDING");
    const size_t anvilSym    = vm->findSymbolIndex("ZS_SMITH_ANVIL");
    const size_t cauldronSym = vm->findSymbolIndex("ZS_COOK_CAULDRON");
    RCHECK(guardSym != size_t(-1) && anvilSym != size_t(-1) && cauldronSym != size_t(-1));
    const auto* guardRec = vm->eventActivity(ScriptFn(guardSym));
    RCHECK(guardRec != nullptr && guardRec->point != nullptr);
    if(guardRec != nullptr && guardRec->point != nullptr) {
      RCHECK(guardRec->point->approachDistance == 777);
      RCHECK(guardRec->point->timerSeconds == 17);
      RCHECK(guardRec->point->point == "GUARD_PATCHED");
      }
    const auto* anvilRec = vm->eventActivity(ScriptFn(anvilSym));
    RCHECK(anvilRec != nullptr && anvilRec->mob != nullptr);
    if(anvilRec != nullptr && anvilRec->mob != nullptr) {
      RCHECK(anvilRec->mob->approachDistance == 333);
      RCHECK(anvilRec->mob->scheme == "ANVIL_PATCHED");
      }
    RCHECK(vm->eventActivity(ScriptFn(cauldronSym)) == nullptr);
    {
      const auto names = vm->routineRuntime().eventActivityNames();
      bool sawCauldron = false;
      for(const auto nm : names) {
        if(nm == "ZS_COOK_CAULDRON")
          sawCauldron = true;
        }
      RCHECK(!sawCauldron);
    }

    // 4822929869 & 4824117331: Patched spell damage/damage_type/range/cost_mana in spellDesc, directRuneManaCost, invokeMana, invokeSpell
    const auto fireboltId = vm->intConstant("SPL_FIREBOLT");
    RCHECK(fireboltId.has_value());
    if(fireboltId.has_value()) {
      const auto& sp = vm->spellDesc(*fireboltId);
      RCHECK(sp.damage_per_level == 123);
      RCHECK(sp.damage_type == (1 << PROT_FIRE));
      RCHECK(sp.target_collect_range == 4321);
      RCHECK(sp.time_per_mana > 0.f || sp.target_collect_algo != 0 || sp.can_turn_during_invest != 0);
      RCHECK(vm->directRuneManaCost(*fireboltId) == 42);

      const auto runeOpt = reg.runtimeIdOfItem("base_gothic:itru_firebolt");
      RCHECK(runeOpt.has_value());
      if(runeOpt.has_value()) {
        Item* runeItem = player->addItem(*runeOpt, 1u);
        RCHECK(runeItem != nullptr);
        RCHECK(player->drawSpell(*fireboltId));
        RCHECK(player->activeWeapon() != nullptr && player->activeWeapon()->isSpellOrRune());

        player->changeAttribute(ATR_MANAMAX, 100 - player->attribute(ATR_MANAMAX), false);
        player->changeAttribute(ATR_MANA, 10 - player->attribute(ATR_MANA), false);
        RCHECK(player->attribute(ATR_MANA) == 10);
        RCHECK(vm->invokeMana(*player, nullptr, 0) == SPL_SENDSTOP);

        player->changeAttribute(ATR_MANA, 50 - player->attribute(ATR_MANA), false);
        RCHECK(player->attribute(ATR_MANA) == 50);
        RCHECK(vm->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
        vm->invokeSpell(*player, nullptr, *player->activeWeapon());
        RCHECK(player->attribute(ATR_MANA) == 8);
        }
      }

    // 4824117342: Disabled stock NPCs are skipped at dynamic spawn boundaries (wld_spawnnpcrange & wld_insertnpc)
    const auto skelOpt = reg.runtimeIdOfNpc("base_gothic:summoned_skeleton");
    RCHECK(skelOpt.has_value());
    if(skelOpt.has_value()) {
      const uint32_t npcsBefore = world->npcCount();
      RCHECK(sp->callStoryFunction("WLD_SPAWNNPCRANGE", player, player, {player, int32_t(*skelOpt), int32_t(2), 0.f}).ok);
      RCHECK(world->npcCount() == npcsBefore);
      RCHECK(sp->callStoryFunction("WLD_INSERTNPC", player, player, {int32_t(*skelOpt), std::string("START")}).ok);
      RCHECK(world->npcCount() == npcsBefore);
      RCHECK(world->findNpcByInstance(*skelOpt) == nullptr);
      }

    // 4822929885: GameScript::storyNpcId (exact & uppercase) and storyNpcName resolve declarative mod NPCs cleanly
    const auto bridgeModOpt = reg.runtimeIdOfNpc("reloc_mod:bridge_scout");
    RCHECK(bridgeModOpt.has_value() && *bridgeModOpt >= modkit::ContentRegistry::ModNpcIdBase);
    if(bridgeModOpt.has_value()) {
      RCHECK(vm->findNpcInstance("reloc_mod:bridge_scout") == bridgeModOpt);
      RCHECK(vm->findNpcInstance("RELOC_MOD:BRIDGE_SCOUT") == bridgeModOpt);
      RCHECK(vm->symbolName(*bridgeModOpt) == "reloc_mod:bridge_scout");
      RCHECK(world->findNpcByInstance(*bridgeModOpt, 0) != nullptr);
      }

    // #2113 item 3: Disabled & removed OU strings return empty text, empty audio cue, and 0 ms duration (control remains live)
    RCHECK(!vm->messageByName("SVM_1_WEATHER").empty());
    RCHECK(!vm->resolveOutputAudioCue("SVM_1_WEATHER").empty());
    RCHECK(vm->messageTime("SVM_1_WEATHER") > 0u);
    RCHECK(vm->messageByName("SVM_1_MILGREETINGS").empty());
    RCHECK(vm->resolveOutputAudioCue("SVM_1_MILGREETINGS").empty());
    RCHECK(vm->messageTime("SVM_1_MILGREETINGS") == 0u);
    RCHECK(vm->messageByName("SVM_1_PALGREETINGS").empty());
    RCHECK(vm->resolveOutputAudioCue("SVM_1_PALGREETINGS").empty());
    RCHECK(vm->messageTime("SVM_1_PALGREETINGS") == 0u);

    // #2113 item 4: array_remove on string vectors (equipment) normalizes gothic:* <-> base_gothic:* aliases
    {
      modkit::ContentRegistry aliasReg;
      std::string aerr;
      std::vector<std::string> awarns;
      RCHECK(aliasReg.loadDataJson("base_gothic", R"({
        "npcs": [{
          "id": "base_gothic:alias_guard",
          "name": "Alias Guard",
          "equipment": ["base_gothic:itmw_1h_sld_sword", "gothic:itar_mil_l", "example_mod:custom_helm"]
        }]
      })", aerr));
      RCHECK(aliasReg.applyPatchesJson("addon", R"({
        "patches": [
          {"domain":"npcs","target":"base_gothic:alias_guard","op":"array_remove","field":"equipment","value":""},
          {"domain":"npcs","target":"base_gothic:alias_guard","op":"array_remove","field":"equipment","value":"gothic:itmw_1h_sld_sword"},
          {"domain":"npcs","target":"base_gothic:alias_guard","op":"array_remove","field":"equipment","value":"base_gothic:itar_mil_l"}
        ]
      })", awarns, aerr));
      const auto* ag = aliasReg.findNpc("base_gothic:alias_guard");
      RCHECK(ag != nullptr && ag->equipment.size() == 1u && ag->equipment[0] == "example_mod:custom_helm");
    }

    // 4824945949: Patched stock trade trader_id skips old owner Matteo and grants to new owner Bartok
    const auto matteoOpt = reg.runtimeIdOfNpc("base_gothic:vlk_416_matteo");
    const auto swordOpt  = reg.runtimeIdOfItem("base_gothic:itmw_1h_sld_sword");
    RCHECK(matteoOpt.has_value() && bartokOpt.has_value() && swordOpt.has_value());
    if(matteoOpt.has_value() && bartokOpt.has_value() && swordOpt.has_value()) {
      Npc* matteoNpc = world->findNpcByInstance(*matteoOpt, 0);
      Npc* bartokNpc = world->findNpcByInstance(*bartokOpt, 0);
      RCHECK(matteoNpc != nullptr && bartokNpc != nullptr);
      if(matteoNpc != nullptr && bartokNpc != nullptr) {
        const size_t matteoBefore = matteoNpc->itemCount(*swordOpt);
        RCHECK(sp->callStoryFunction("B_GIVETRADEINV_MATTEO", matteoNpc, player, {matteoNpc}).ok);
        RCHECK(matteoNpc->itemCount(*swordOpt) == matteoBefore);

        bartokNpc->mutableHandle().aivar[49] = 0;
        const size_t bartokBefore = bartokNpc->itemCount(*swordOpt);
        const size_t uncSym       = vm->findSymbolIndex("ZS_UNCONSCIOUS");
        RCHECK(uncSym != size_t(-1));
        if(uncSym != size_t(-1))
          vm->invokeState(bartokNpc, player, nullptr, ScriptFn(uncSym));
        RCHECK(bartokNpc->itemCount(*swordOpt) == bartokBefore + 17u);
        }
      }
  }

  // Step 4: Verify OLDWORLD.ZEN (relocated ygiant_bug_vinoritual1 spawned 1x; relocated kervo_lurker1 suppressed)
  {
    auto owSession = std::make_unique<GameSession>("OLDWORLD.ZEN");
    auto* owWorld  = owSession->world();
    const auto& reg = owSession->contentRegistry();
    RCHECK(owWorld != nullptr);
    const auto bugOpt    = reg.runtimeIdOfNpc("base_gothic:ygiant_bug_vinoritual1");
    const auto lurkerOpt = reg.runtimeIdOfNpc("base_gothic:kervo_lurker1");
    RCHECK(bugOpt.has_value() && lurkerOpt.has_value());
    if(owWorld != nullptr && bugOpt.has_value())
      RCHECK(owWorld->findNpcByInstance(*bugOpt, 0) != nullptr && owWorld->findNpcByInstance(*bugOpt, 1) == nullptr);
    if(owWorld != nullptr && lurkerOpt.has_value())
      RCHECK(owWorld->findNpcByInstance(*lurkerOpt) == nullptr);
  }
  }

  // Step 5 (4824945936): Disabled (spell_firebolt) and removed (spell_icebolt) stock spells reject casting & keep mana intact
  {
    const fs::path spellModsRoot = tmpRoot / "round9_spell_mods";
    const fs::path spellModDir   = spellModsRoot / "spell_off_mod";
    fs::remove_all(spellModsRoot);
    writeFileText(spellModDir / "mod.json", R"({
  "id": "spell_off_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "dependencies": ["base_gothic"],
  "patches": ["patches/spell_off.json"]
})");
    writeFileText(spellModDir / "patches" / "spell_off.json", R"({
  "patches": [
    {"domain":"spells","target":"base_gothic:spell_firebolt","op":"disable"},
    {"domain":"spells","target":"base_gothic:spell_icebolt","op":"remove"}
  ]
})");
    const std::string spellModsStr = spellModsRoot.string();
    setEnvLocal("OPENGOTHIC_MODS", spellModsStr.c_str());
    const char* sargv[] = {
      "gothic-modkit-patches-contract",
      "-g", g2Str.c_str(),
      "--mods", spellModsStr.c_str(),
      "--engine-core", coreStr.c_str(),
      "-nomenu",
      "-nointro",
      };
    CommandLine scmd(int(sizeof(sargv) / sizeof(sargv[0])), sargv);
    Resources sres;
    Gothic sgothic;
    sgothic.isNpcInDialogFn = [](const Npc*) { return false; };
    sgothic.setupGlobalScripts();

    auto ssession = std::make_unique<GameSession>("NEWWORLD.ZEN");
    auto* svm     = dynamic_cast<modkit::ModGameRules*>(ssession->rules());
    Npc* splayer  = ssession->player();
    const auto& sreg = ssession->contentRegistry();
    RCHECK(svm != nullptr && splayer != nullptr);

    auto verifyBlockedSpell = [&](const char* spellConst, const char* runeCanonicalId) {
      const auto splId    = svm->intConstant(spellConst);
      const auto runeOpt  = sreg.runtimeIdOfItem(runeCanonicalId);
      RCHECK(splId.has_value() && runeOpt.has_value());
      if(!splId.has_value() || !runeOpt.has_value())
        return;
      RCHECK(svm->directRuneManaCost(*splId) == 0);
      Item* rune = splayer->addItem(*runeOpt, 1u);
      RCHECK(rune != nullptr);
      RCHECK(splayer->drawSpell(*splId));
      RCHECK(splayer->activeWeapon() != nullptr && splayer->activeWeapon()->isSpellOrRune());
      splayer->changeAttribute(ATR_MANAMAX, 100 - splayer->attribute(ATR_MANAMAX), false);
      splayer->changeAttribute(ATR_MANA, 50 - splayer->attribute(ATR_MANA), false);
      RCHECK(splayer->attribute(ATR_MANA) == 50);
      RCHECK(svm->invokeMana(*splayer, nullptr, 0) == SPL_SENDSTOP);
      RCHECK(svm->invokeManaRelease(*splayer, nullptr, 0) == SPL_SENDSTOP);
      svm->invokeSpell(*splayer, nullptr, *splayer->activeWeapon());
      RCHECK(splayer->attribute(ATR_MANA) == 50);
      };
    verifyBlockedSpell("SPL_FIREBOLT", "base_gothic:itru_firebolt");
    verifyBlockedSpell("SPL_ICEBOLT", "base_gothic:itru_icebolt");
  }

#undef RCHECK
  std::cout << "PASS: Round-5..Round-9 Codex P2 regressions (UI stringSymbol, disabled/removed item filtering, placement world_id relocation, routine schedule, lesson caption, NpcChests startItems, activities, dialog npc owner, spellDesc+cost_mana, mod bridge storyNpcId/Name, disabled NPC dynamic spawn, array merge, relocated trade trader_id, disabled/removed spells)\n";
  return localFails;
  }
