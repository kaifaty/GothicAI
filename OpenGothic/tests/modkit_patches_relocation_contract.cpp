// Round-5 & Round-6 Codex P2 regressions compiled into `gothic-modkit-patches-contract`:
//   - UI string patches (`4821430202`): GameScript::stringSymbol honors UI string overrides & removal
//   - Disabled/removed item filtering (`4821430207`): Vob::create, Inventory::addItem, wld_insertitem, createinvitem/items
//   - Placement world_id relocation (`4821430214`): original world suppression, destination 1x spawn, same-world no-dup
//   - Patched routine schedule (`4822291689`): live Npc routine reflects patched rows; removed routine yields 0 rows cleanly
//   - Lesson dialog caption preservation (`4822291700`): unrelated field patch keeps `(cost, LP)` suffix; title patch updates description
//   - AI bridge chest startItems (`4822291704`): NpcChests::of parses canonical `ns:item[:count]` into valid `start` + `items` JSON

#include "ai_bridge/npcchests.h"
#include "commandline.h"
#include "game/gamescript.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "world/objects/npc.h"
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

  // Step 1: Discover a real oCItem VOB and an owned oCMobContainer chest in NEWWORLD.ZEN
  std::string vobItemUpper;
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
    std::function<void(const std::vector<std::shared_ptr<asset::VirtualObject>>&)> scan;
    scan = [&](const std::vector<std::shared_ptr<asset::VirtualObject>>& vobs) {
      for(const auto& v : vobs) {
        if(vobItemUpper.empty() && v->type == asset::VirtualObjectType::oCItem) {
          if(const auto* it = dynamic_cast<const asset::VItem*>(v.get())) {
            if(!it->instance.empty() && it->instance != "ITFO_ADDON_SHELLFLESH")
              vobItemUpper = it->instance;
            }
          }
        if(v->type == asset::VirtualObjectType::oCMobContainer) {
          if(const auto* c = dynamic_cast<const asset::VContainer*>(v.get())) {
            if(!c->owner.empty() && (ownedChestId == 0 || (isPreferredOwner(c->owner) && !isPreferredOwner(ownedChestOwner)))) {
              ownedChestId    = c->id;
              ownedChestOwner = c->owner;
              if(!c->vob_name.empty()) {
                ownedChestMobId.clear();
                for(char ch : c->vob_name)
                  ownedChestMobId.push_back(char(std::toupper(static_cast<unsigned char>(ch))));
                } else {
                ownedChestMobId = "MOB_" + std::to_string(long(std::lround(c->position.x))) + "_" +
                                  std::to_string(long(std::lround(c->position.y))) + "_" +
                                  std::to_string(long(std::lround(c->position.z)));
                }
              }
            }
          }
        scan(v->children);
        }
      };
    scan(worldData.vobs);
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
  "sdk_api": "^2.0",
  "dependencies": ["base_gothic"],
  "data": ["data/placements.json"],
  "patches": ["patches/r5.json"]
})");
  {
    std::ostringstream pl;
    pl << R"({"placements":[)"
       << R"({"id":"reloc_mod:newworld_mob_)" << ownedChestId << R"(","world_id":"base_gothic:newworld","kind":"mob","locked":false,)"
       << R"("loot":[{"item_id":"base_gothic:itmi_gold","count":5},{"item_id":"base_gothic:itfo_apple","count":1}]})"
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
       << R"({"domain":"dialogs","target":"base_gothic:dia_thorben_teach","op":"merge","field":"title","value":"THORBEN_TRAIN_PATCHED"})"
       << R"(]})";
    writeFileText(modDir / "patches" / "r5.json", js.str());
  }

  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = modsRoot.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  setEnvLocal("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvLocal("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());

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
    auto* vm     = session->script();
    auto* world  = session->world();
    Npc* player  = session->player();
    const auto& reg = session->contentRegistry();
    RCHECK(vm != nullptr && world != nullptr && player != nullptr);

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
      RCHECK(vm->callStoryFunction("WLD_INSERTITEM", player, player, {int32_t(rtId), std::string("START")}).ok);
      RCHECK(world->findItemByInstance(rtId) == nullptr);
      RCHECK(vm->callStoryFunction("CREATEINVITEM", player, player, {player, int32_t(rtId)}).ok);
      RCHECK(vm->callStoryFunction("CREATEINVITEMS", player, player, {player, int32_t(rtId), int32_t(3)}).ok);
      RCHECK(player->itemCount(rtId) == 0u);
      }

    // 4821430207: Removed item blocked in Inventory::addItem, wld_insertitem, createinvitem/items
    const size_t remSym = vm->findSymbolIndex("ITFO_ADDON_SHELLFLESH");
    RCHECK(remSym != size_t(-1));
    if(remSym != size_t(-1)) {
      RCHECK(player->addItem(remSym, 1u) == nullptr);
      RCHECK(vm->callStoryFunction("WLD_INSERTITEM", player, player, {int32_t(remSym), std::string("START")}).ok);
      RCHECK(world->findItemByInstance(remSym) == nullptr);
      RCHECK(vm->callStoryFunction("CREATEINVITEM", player, player, {player, int32_t(remSym)}).ok);
      RCHECK(vm->callStoryFunction("CREATEINVITEMS", player, player, {player, int32_t(remSym), int32_t(2)}).ok);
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

    // 4822291700: Patching unrelated field preserves lessonCaption() `(cost, LP)` suffix; patching title updates description
    RCHECK(vm->setGlobalIntSymbol("BARTOK_TEACHPLAYER", 1));
    RCHECK(vm->setGlobalIntSymbol("THORBEN_TEACHPLAYER", 1));
    const auto bartokOpt  = reg.runtimeIdOfNpc("base_gothic:vlk_440_bartok");
    const auto thorbenOpt = reg.runtimeIdOfNpc("base_gothic:vlk_462_thorben");
    RCHECK(bartokOpt.has_value() && thorbenOpt.has_value());
    if(bartokOpt.has_value()) {
      Npc* bartokNpc = world->findNpcByInstance(*bartokOpt, 0);
      RCHECK(bartokNpc != nullptr);
      if(bartokNpc != nullptr) {
        const auto choices = vm->dialogChoices(player->handlePtr(), bartokNpc->handlePtr(), {}, false);
        bool sawBartokLesson = false;
        const std::string_view prefix = "\xD0\x9D\xD0\xB0\xD1\x83\xD1\x87\xD0\xB8 \xD0\xBC\xD0\xB5\xD0\xBD\xD1\x8F \xD0\xBA\xD1\x80\xD0\xB0\xD1\x81\xD1\x82\xD1\x8C\xD1\x81\xD1\x8F!";
        for(const auto& ch : choices) {
          if(ch.sort == 777 && ch.title.rfind(prefix.data(), 0) == 0 && ch.title.size() > prefix.size())
            sawBartokLesson = true;
          }
        RCHECK(sawBartokLesson);
        }
      }
    if(thorbenOpt.has_value()) {
      Npc* thorbenNpc = world->findNpcByInstance(*thorbenOpt, 0);
      RCHECK(thorbenNpc != nullptr);
      if(thorbenNpc != nullptr) {
        const auto choices = vm->dialogChoices(player->handlePtr(), thorbenNpc->handlePtr(), {}, false);
        bool sawPatchedTitle = false;
        for(const auto& ch : choices) {
          if(ch.title == "THORBEN_TRAIN_PATCHED")
            sawPatchedTitle = true;
          }
        RCHECK(sawPatchedTitle);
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

#undef RCHECK
  std::cout << "PASS: Round-5 & Round-6 Codex P2 regressions (UI stringSymbol, disabled/removed item filtering, placement world_id relocation, routine schedule, lesson caption, NpcChests startItems)\n";
  return localFails;
  }
