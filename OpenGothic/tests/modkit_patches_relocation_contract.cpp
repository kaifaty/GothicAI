// Round-5 Codex P2 regressions compiled into `gothic-modkit-patches-contract`:
//   - UI string patches (`4821430202`): GameScript::stringSymbol honors UI string overrides & removal
//   - Disabled/removed item filtering (`4821430207`): Vob::create, Inventory::addItem, wld_insertitem, createinvitem/items
//   - Placement world_id relocation (`4821430214`): original world suppression, destination 1x spawn, same-world no-dup

#include "commandline.h"
#include "game/gamescript.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worlddata.h"

#include <cctype>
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

  // Step 1: Discover a real oCItem VOB instance in NEWWORLD.ZEN for Vob::create disabled-item filtering
  std::string vobItemUpper;
  {
    setEnvLocal("OPENGOTHIC_MODS", nullptr);
    const std::string g2Str = gothicDir.string();
    const char* argv[] = {"gothic-modkit-patches-contract", "-g", g2Str.c_str(), "-nomenu", "-nointro"};
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    Resources res;
    Gothic g;
    g.setupGlobalScripts();
    const auto worldData = WorldData::read(Resources::worldBaseDir("NEWWORLD.ZEN"));
    std::function<void(const std::vector<std::shared_ptr<asset::VirtualObject>>&)> scan;
    scan = [&](const std::vector<std::shared_ptr<asset::VirtualObject>>& vobs) {
      for(const auto& v : vobs) {
        if(!vobItemUpper.empty())
          return;
        if(v->type == asset::VirtualObjectType::oCItem) {
          if(const auto* it = dynamic_cast<const asset::VItem*>(v.get())) {
            if(!it->instance.empty() && it->instance != "ITFO_ADDON_SHELLFLESH")
              vobItemUpper = it->instance;
            }
          }
        scan(v->children);
        }
      };
    scan(worldData.vobs);
    RCHECK(!vobItemUpper.empty());
  }
  const std::string vobItemId = "base_gothic:" + toLowerAscii(vobItemUpper);

  // Step 2: Create isolated Round-5 regression mod patching UI strings, disabled/removed items, and placement world_id
  const fs::path modsRoot = tmpRoot / "round5_mods";
  const fs::path modDir   = modsRoot / "reloc_mod";
  fs::remove_all(modsRoot);
  writeFileText(modDir / "mod.json", R"({
  "id": "reloc_mod",
  "version": "1.0.0",
  "sdk_api": "^2.0",
  "dependencies": ["base_gothic"],
  "patches": ["patches/r5.json"]
})");
  {
    std::ostringstream js;
    js << R"({"patches":[)"
       << R"({"domain":"strings","target":"base_gothic:print_kosten","op":"merge","field":"text.default","value":"COST_PATCHED:"},)"
       << R"({"domain":"strings","target":"base_gothic:print_lp","op":"remove"},)"
       << R"({"domain":"items","target":")" << vobItemId << R"(","op":"disable"},)"
       << R"({"domain":"items","target":"base_gothic:itfo_addon_shellflesh","op":"remove"},)"
       << R"({"domain":"placements","target":"base_gothic:newworld_279","op":"merge","set":{"world_id":"base_gothic:oldworld","waypoint":"OC1"}},)"
       << R"({"domain":"placements","target":"base_gothic:oldworld_166","op":"merge","set":{"world_id":"base_gothic:newworld","waypoint":"START"}},)"
       << R"({"domain":"placements","target":"base_gothic:newworld_14","op":"merge","field":"world_id","value":"base_gothic:newworld"})"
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
  std::cout << "PASS: Round-5 Codex P2 regressions (UI stringSymbol, disabled/removed item filtering, placement world_id relocation)\n";
  return localFails;
  }
