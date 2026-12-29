#include "modkit/contentregistry.h"
#include "modkit/entityid.h"
#include "modkit/itemprops.h"
#include "modkit/modhost.h"
#include "modkit/sdkschema.h"
#include "modkit/worldadapter.h"
#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/inventory.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gamemusic.h"
#include "gothic.h"
#include "resources.h"
#include "savearchive.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

std::string readFile(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  require(bool(in), "failed to open file for reading");
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
  }

void writeFile(const std::filesystem::path& p, std::string_view text) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  require(bool(out), "failed to open file for writing");
  out.write(text.data(), std::streamsize(text.size()));
  }

std::filesystem::path repoRoot() {
#ifdef MODKIT_REPO_ROOT
  return std::filesystem::path(MODKIT_REPO_ROOT);
#else
  return std::filesystem::current_path();
#endif
  }

void registerStockPlaceholders(modkit::ContentRegistry& reg) {
  auto add = [&](std::string id, uint32_t fixedId, std::string name, int32_t val) {
    ItemRecord rec{};
    rec.name        = std::move(name);
    rec.description = rec.name;
    rec.value       = val;
    std::string err;
    require(reg.registerStockItem(std::move(id), fixedId, std::move(rec), err),
            "registerStockItem must succeed");
    };
  add("gothic:itmi_gold",       100u, "Gold",          1);
  add("gothic:itmiswordraw",    101u, "Raw Steel",     10);
  add("gothic:itmiswordrawhot", 102u, "Hot Raw Steel", 15);
  add("gothic:itmi_hammer",     103u, "Hammer",        20);
  }

void testSdkParity() {
  const auto sdkDir = repoRoot() / "sdk" / "v4";
  const auto luauPath = sdkDir / "gothic_sdk.d.luau";
  const auto mdPath   = sdkDir / "api.md";
  require(std::filesystem::is_regular_file(luauPath), "sdk/v4/gothic_sdk.d.luau must exist");
  require(std::filesystem::is_regular_file(mdPath),   "sdk/v4/api.md must exist");
  require(readFile(luauPath) == modkit::SdkSchema::generateLuauDefinitions(),
          "sdk/v4/gothic_sdk.d.luau must match SdkSchema::generateLuauDefinitions() exactly");
  require(readFile(mdPath) == modkit::SdkSchema::generateMarkdownReference(),
          "sdk/v4/api.md must match SdkSchema::generateMarkdownReference() exactly");
  std::puts("PASS: SDK v4 single-source-of-truth parity");
  }

void testVerticalSliceHeadless() {
  const auto examplesDir = repoRoot() / "mods" / "examples";
  modkit::ContentRegistry reg;
  registerStockPlaceholders(reg);

  modkit::ModHostConfig cfg;
  cfg.cpuBudgetUs = 3000u;
  modkit::ModHost host(cfg);

  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(examplesDir, reg, warnings, err),
          "loadFromDirectory(mods/examples) must succeed");
  require(host.manifests().size() >= 3, "must load at least 3 example mods");
  auto indexOfMod = [&](std::string_view id) -> size_t {
    for(size_t i = 0; i < host.manifests().size(); ++i)
      if(host.manifests()[i].id == id)
        return i;
    return size_t(-1);
    };
  const size_t iEmber  = indexOfMod("ember_smithing");
  const size_t iRenown = indexOfMod("guild_renown");
  const size_t iFaulty = indexOfMod("faulty_listener");
  require(iEmber != size_t(-1) && iRenown != size_t(-1) && iFaulty != size_t(-1) &&
          iEmber < iRenown && iRenown < iFaulty,
          "deterministic load_after order must preserve ember_smithing -> guild_renown -> faulty_listener");

  const auto* bladeArch = reg.findItem("ember_smithing:ember_blade");
  require(bladeArch != nullptr && bladeArch->record.value == 500,
          "Data Stage Pass 2 balance.json patch must raise ember_blade base_value to 500");

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("hero", true);
  const auto trader = world.addActor("trader", false);
  const auto anvil  = world.addStation("BSANVIL");
  world.findActor(hero)->gold = 500;
  world.findActor(hero)->attrs["str"] = 40;
  world.findActor(trader)->gold = 1000;
  world.giveItem(hero, "gothic:itmiswordraw", 4, std::nullopt);

  // Craft 1
  const auto c1 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(c1.ok && c1.createdUids.size() == 1, "first Ember Blade craft must succeed");
  require(world.itemCount(hero, "gothic:itmiswordraw") == 2, "must consume 2 raw steel");
  require(world.findActor(hero)->xp == 250, "tx:once must award 250 XP on first craft");
  require(world.goldCount(hero) == 500, "faulty_listener rollback must preserve hero gold");

  const auto p1 = world.itemProps(hero, c1.createdUids.front());
  require(p1.has_value() && p1->quality.has_value() && std::fabs(*p1->quality - 0.75f) < 1e-4f,
          "recipe.compute_props must compute quality = 0.55 + 40 * 0.005 = 0.75");
  require(p1->temperature.has_value() && std::fabs(*p1->temperature - 720.0f) < 1e-3f,
          "recipe.compute_props must set temperature = 720.0");

  // Craft 2
  const auto c2 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(c2.ok && c2.createdUids.size() == 1, "second Ember Blade craft must succeed");
  require(world.itemCount(hero, "gothic:itmiswordraw") == 0, "must consume remaining 2 raw steel");
  require(world.findActor(hero)->xp == 250, "tx:once must NOT award XP a second time");
  require(world.goldCount(hero) == 500, "faulty_listener rollback must preserve hero gold on second craft");

  // Insufficient ingredients must fail atomically
  const auto c3 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(!c3.ok, "third craft without steel must fail");

  // Guild renown discount via trade.quote (2 blades -> renown=20 -> 20% discount)
  const auto steelUid = world.giveItem(trader, "gothic:itmiswordraw", 1, std::nullopt);
  const int32_t buyQuote = host.evaluateTradeQuote(world, hero, trader, steelUid, 100, true);
  require(buyQuote == 80, "guild_renown (renown=20) must discount buy price 100 -> 80");
  const int32_t sellQuote = host.evaluateTradeQuote(world, trader, hero, c1.createdUids.front(), 100, false);
  require(sellQuote == 120, "guild_renown (renown=20) must boost sell price 100 -> 120");

  // item.use flares hot ember_blade (720 -> 670) and returns false so Inventory::useItem equips it.
  require(!host.dispatchItemUse(world, hero, c1.createdUids.front()),
          "item.use on ember_blade must return false so equipping proceeds after flaring");
  const auto p1After = world.itemProps(hero, c1.createdUids.front());
  require(p1After.has_value() && p1After->temperature.has_value() &&
          std::fabs(*p1After->temperature - 670.0f) < 1e-3f,
          "item.use must cool ember_blade 720 -> 670");

  // item.use on ember_coal consumes coal, stokes active ember_blade back to 720, and returns true.
  world.equipWeapon(hero, c1.createdUids.front());
  const auto coalUid = world.giveItem(hero, "ember_smithing:ember_coal", 1, std::nullopt);
  require(host.dispatchItemUse(world, hero, coalUid),
          "item.use on ember_coal must consume and return true");
  const auto p1Stoked = world.itemProps(hero, c1.createdUids.front());
  require(p1Stoked.has_value() && p1Stoked->temperature.has_value() &&
          std::fabs(*p1Stoked->temperature - 720.0f) < 1e-3f,
          "item.use on ember_coal must reheat active ember_blade to 720");
  require(world.itemCount(hero, "ember_smithing:ember_coal") == 0,
          "item.use on ember_coal must consume 1 coal");

  // Fault isolation check
  bool sawFaulty = false;
  for(const auto& st : host.statuses()) {
    if(st.id == "faulty_listener") {
      require(st.faultCount == 2, "faulty_listener must record 2 faults from 2 blade_forged events");
      require(!host.stateStore().get("faulty_listener", "corrupted").has_value(),
              "faulty_listener state write inside rolled-back tx must NOT persist");
      sawFaulty = true;
      } else {
      require(st.faultCount == 0 && st.enabled, "healthy mods must have zero faults and stay enabled");
      }
    }
  require(sawFaulty, "faulty_listener must be present in statuses");

  std::puts("PASS: Headless 3-mod vertical slice (craft, tx:once, cross-mod events, trade.quote, item.use, fault rollback)");
  }

void testSchemaMigrationV1ToV2() {
  const auto examplesDir = repoRoot() / "mods" / "examples";
  modkit::ContentRegistry reg;
  registerStockPlaceholders(reg);

  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(examplesDir, reg, warnings, err), "load mods for migration test");

  // Synthesize a v58 save whose ember_smithing ModState has schema=1 and legacy_forged=7.
  modkit::ModStateStore v1Store;
  v1Store.setSchema("ember_smithing", 1);
  v1Store.set("ember_smithing", "legacy_forged", int64_t(7));
  v1Store.markOnceKey("ember_smithing", "first_ember_blade_xp");

  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter mw(bytes);
    SaveArchive fout(mw);
    fout.setEntry("mods/manifest.json");
    fout.write(reg.serializeManifestJson(host.manifests()));
    v1Store.save(fout);
  }

  {
    Tempest::MemReader mr(bytes);
    SaveArchive fin(mr);
    std::unordered_map<uint32_t, uint32_t> remap;
    std::vector<std::string> missing;
    require(host.load(fin, remap, missing, err), "ModHost::load must migrate v1 -> v2 cleanly");
  }

  require(host.stateStore().schemaOf("ember_smithing") == 2,
          "migrated ember_smithing schema must advance to 2");
  const auto blades = host.stateStore().get("ember_smithing", "blades_forged");
  require(blades.has_value() && std::holds_alternative<int64_t>(*blades) && std::get<int64_t>(*blades) == 7,
          "migrations.luau must carry legacy_forged=7 into blades_forged=7");
  require(!host.stateStore().get("ember_smithing", "legacy_forged").has_value(),
          "migrations.luau must drop legacy_forged");
  const auto flag = host.stateStore().get("ember_smithing", "migrated_from_v1");
  require(flag.has_value() && std::holds_alternative<bool>(*flag) && std::get<bool>(*flag),
          "migrations.luau must set migrated_from_v1=true");
  require(host.stateStore().hasOnceKey("ember_smithing", "first_ember_blade_xp"),
          "once keys must survive v1->v2 migration");

  std::puts("PASS: Save v58 state_schema v1->v2 migration via scripts/migrations.luau");
  }

void testHotReloadPreservesState() {
  const auto tmpRoot = std::filesystem::temp_directory_path() / "gothic_modkit_phase2_hotreload";
  std::error_code ec;
  std::filesystem::remove_all(tmpRoot, ec);
  std::filesystem::copy(repoRoot() / "mods" / "examples", tmpRoot,
                        std::filesystem::copy_options::recursive, ec);
  require(!ec, "failed to copy mods/examples to temp dir for hot reload test");

  modkit::ContentRegistry reg;
  registerStockPlaceholders(reg);
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmpRoot, reg, warnings, err), "load temp mods for hot reload");

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero  = world.addActor("hero", true);
  const auto anvil = world.addStation("BSANVIL");
  world.findActor(hero)->gold = 500;
  world.findActor(hero)->attrs["str"] = 40;
  world.giveItem(hero, "gothic:itmiswordraw", 4, std::nullopt);

  const auto c1 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(c1.ok && c1.createdUids.size() == 1, "craft before reload must succeed");
  const auto p1 = world.itemProps(hero, c1.createdUids.front());
  require(p1.has_value() && p1->temperature.has_value() && std::fabs(*p1->temperature - 720.0f) < 1e-3f,
          "pre-reload temperature must be 720.0");

  // Edit ember_smithing/scripts/main.luau to change BASE_TEMP to 950.0.
  const auto scriptPath = tmpRoot / "ember_smithing" / "scripts" / "main.luau";
  std::string src = readFile(scriptPath);
  const size_t pos = src.find("local BASE_TEMP = 720.0");
  require(pos != std::string::npos, "expected BASE_TEMP line in ember_smithing/scripts/main.luau");
  src.replace(pos, std::strlen("local BASE_TEMP = 720.0"), "local BASE_TEMP = 950.0");
  writeFile(scriptPath, src);

  std::string report;
  require(host.reloadScripts(report), "reloadScripts must succeed");

  // ModState & once key must survive hot reload!
  const auto bladesBefore = host.stateStore().get("ember_smithing", "blades_forged");
  require(bladesBefore.has_value() && std::get<int64_t>(*bladesBefore) == 1,
          "ModState blades_forged must persist across reloadScripts");
  require(host.stateStore().hasOnceKey("ember_smithing", "first_ember_blade_xp"),
          "once key must persist across reloadScripts");

  // Second craft must use the reloaded formula (950.0) and keep XP at 250!
  const auto c2 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(c2.ok && c2.createdUids.size() == 1, "craft after reload must succeed");
  const auto p2 = world.itemProps(hero, c2.createdUids.front());
  require(p2.has_value() && p2->temperature.has_value() && std::fabs(*p2->temperature - 950.0f) < 1e-3f,
          "post-reload temperature must reflect updated formula 950.0");
  require(world.findActor(hero)->xp == 250, "tx:once must stay deduplicated after reloadScripts");
  const auto bladesAfter = host.stateStore().get("ember_smithing", "blades_forged");
  require(bladesAfter.has_value() && std::get<int64_t>(*bladesAfter) == 2,
          "ModState blades_forged must increment to 2 after reloadScripts");

  std::filesystem::remove_all(tmpRoot, ec);
  std::puts("PASS: Hot reload (reloadScripts) updates formulas while preserving ModState & once keys");
  }

void testMemoryIsolationAndTimers() {
  const auto tmpRoot = std::filesystem::temp_directory_path() / "gothic_modkit_phase2_oom";
  std::error_code ec;
  std::filesystem::remove_all(tmpRoot, ec);

  writeFile(tmpRoot / "oom_mod" / "mod.json", R"({"id":"oom_mod","version":"1.0.0","sdk_api":"^4.0"})");
  writeFile(tmpRoot / "oom_mod" / "scripts" / "main.luau", R"(
events.on("test:boom", function(_)
  local big = {}
  local chunk = string.rep("A", 65536)
  for i = 1, 200 do
    big[i] = chunk .. tostring(i)
  end
end)
)");

  writeFile(tmpRoot / "healthy_mod" / "mod.json",
            R"({"id":"healthy_mod","version":"1.0.0","sdk_api":"^4.0","load_after":["oom_mod"]})");
  writeFile(tmpRoot / "healthy_mod" / "scripts" / "main.luau", R"(
events.on("test:boom", function(_)
  world.transaction(function(tx)
    tx:set_state("survived", true)
  end)
  timers.after(250, function()
    state.set("timer_fired", true)
  end)
end)
)");

  modkit::ContentRegistry reg;
  registerStockPlaceholders(reg);

  modkit::ModHostConfig cfg;
  cfg.memoryLimitBytes = 2u * 1024u * 1024u; // 2 MiB hard cap per mod
  cfg.cpuBudgetUs      = 5000u;
  modkit::ModHost host(cfg);

  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmpRoot, reg, warnings, err), "load OOM isolation mods");

  modkit::HeadlessWorldAdapter world(reg);
  modkit::ModEvent ev;
  ev.name = "test:boom";
  host.emitEvent(world, ev);

  const auto survived = host.stateStore().get("healthy_mod", "survived");
  require(survived.has_value() && std::holds_alternative<bool>(*survived) && std::get<bool>(*survived),
          "healthy_mod must still execute after oom_mod hits boundedAllocator limit");

  bool oomFaulted = false;
  for(const auto& st : host.statuses()) {
    if(st.id == "oom_mod" && st.faultCount >= 1)
      oomFaulted = true;
    if(st.id == "healthy_mod")
      require(st.faultCount == 0, "healthy_mod must have 0 faults");
    }
  require(oomFaulted, "oom_mod must record a fault when hitting memory limit");

  // Verify timer fires after 250ms
  host.tick(world, 100);
  require(!host.stateStore().get("healthy_mod", "timer_fired").has_value(),
          "timer must not fire before delay_ms");
  host.tick(world, 200);
  const auto fired = host.stateStore().get("healthy_mod", "timer_fired");
  require(fired.has_value() && std::holds_alternative<bool>(*fired) && std::get<bool>(*fired),
          "timer must fire once game time reaches delay_ms");

  std::filesystem::remove_all(tmpRoot, ec);
  std::puts("PASS: Bounded allocator OOM isolation + mod timers");
  }

void testProtectedArgPrepAndNonStringErrors() {
  const auto tmpRoot = std::filesystem::temp_directory_path() / "gothic_modkit_phase2_protected";
  std::error_code ec;
  std::filesystem::remove_all(tmpRoot, ec);

  writeFile(tmpRoot / "tight_mod" / "mod.json",
            R"({"id":"tight_mod","version":"1.0.0","sdk_api":"^4.0","data":["data/recipes.json"]})");
  writeFile(tmpRoot / "tight_mod" / "data" / "recipes.json", R"({
  "recipes": [
    {
      "id": "tight_mod:mt_blade",
      "title": "MT Blade",
      "station_scheme": "BSANVIL",
      "ingredients": [{ "item": "gothic:itmiswordraw", "count": 1 }],
      "outputs": [{ "item": "gothic:itmiswordraw", "count": 1 }]
    },
    {
      "id": "tight_mod:blocked_blade",
      "title": "Blocked Blade",
      "station_scheme": "BSANVIL",
      "ingredients": [{ "item": "gothic:itmiswordraw", "count": 1 }],
      "outputs": [{ "item": "gothic:itmiswordraw", "count": 1 }]
    }
  ]
})");
  writeFile(tmpRoot / "tight_mod" / "scripts" / "main.luau", R"(
events.on("test:payload", function(ev)
  if type(ev.tag) == "string" then
    state.set("last_ok", ev.tag)
  end
end)

events.on("test:nonstring_err", function(_)
  error({ code = 42 })
end)

hooks.register("trade.quote", function(ctx)
  return ctx.current_price + 10
end)

hooks.register("recipe.can_craft", function(ctx)
  if ctx.recipe_id == "tight_mod:blocked_blade" then
    return false, { non_string = true }
  end
  return true
end)

hooks.register("recipe.compute_props", function(_ctx)
  return setmetatable({ quality = 0.88 }, {
    __index = function()
      while true do end
    end,
  })
end)
)");

  writeFile(tmpRoot / "sibling_mod" / "mod.json",
            R"({"id":"sibling_mod","version":"1.0.0","sdk_api":"^4.0","load_after":["tight_mod"]})");
  writeFile(tmpRoot / "sibling_mod" / "scripts" / "main.luau", R"(
events.on("test:payload", function(ev)
  if type(ev.tag) == "string" then
    state.set("sibling_tag", ev.tag)
  end
end)
)");

  modkit::ContentRegistry reg;
  registerStockPlaceholders(reg);

  modkit::ModHostConfig cfg;
  cfg.memoryLimitBytes     = 1024u * 1024u; // 1 MiB cap per mod
  cfg.cpuBudgetUs          = 5000u;
  cfg.quarantineFaultLimit = 10;
  modkit::ModHost host(cfg);

  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmpRoot, reg, warnings, err), "load protected-call test mods");

  auto findStatus = [&](std::string_view id) -> modkit::ModStatus {
    for(const auto& st : host.statuses())
      if(st.id == id)
        return st;
    require(false, "missing mod status");
    return {};
    };

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("PC_HERO", true);
  const auto trader = world.addActor("TRADER", false);
  const auto anvil  = world.addStation("BSANVIL");

  // 1. OOM during emitEvent payload preparation must be isolated via recordFault (no exception escape).
  modkit::ModEvent hugeEvt;
  hugeEvt.name           = "test:payload";
  hugeEvt.payload["tag"] = std::string("too_big");
  hugeEvt.payload["blob"] = std::string(1536u * 1024u, 'X');
  host.emitEvent(world, hugeEvt);

  const auto stAfterEvOom = findStatus("tight_mod");
  require(stAfterEvOom.faultCount == 1 && stAfterEvOom.enabled,
          "OOM during emitEvent payload push must record exactly 1 fault without disabling mod");
  require(stAfterEvOom.lastError.find("memory") != std::string::npos,
          "OOM fault message must mention memory");

  // Immediately following valid emitEvent must succeed and reset consecutive faults.
  modkit::ModEvent okEvt;
  okEvt.name           = "test:payload";
  okEvt.payload["tag"] = std::string("recovered");
  host.emitEvent(world, okEvt);
  const auto recVal = host.stateStore().get("tight_mod", "last_ok");
  require(recVal.has_value() && std::get<std::string>(*recVal) == "recovered",
          "tight_mod must recover cleanly on next valid emitEvent after payload OOM");
  const auto sibVal = host.stateStore().get("sibling_mod", "sibling_tag");
  require(sibVal.has_value() && std::get<std::string>(*sibVal) == "recovered",
          "sibling_mod must stay healthy after tight_mod payload OOM");

  // 2. OOM during hook context preparation (trade.quote with huge item props) must be isolated.
  modkit::ItemInstanceProps hugeProps;
  hugeProps.custom["blob"] = std::string(1536u * 1024u, 'Y');
  const auto hugeUid = world.giveItem(trader, "gothic:itmiswordraw", 1, hugeProps);
  const int32_t oomQuote = host.evaluateTradeQuote(world, hero, trader, hugeUid, 100, true);
  require(oomQuote == 100, "trade.quote must keep base price when context push hits OOM");
  require(findStatus("tight_mod").faultCount == 2,
          "trade.quote context OOM must record fault #2");

  const auto smallUid = world.giveItem(trader, "gothic:itmiswordraw", 1, std::nullopt);
  const int32_t okQuote = host.evaluateTradeQuote(world, hero, trader, smallUid, 100, true);
  require(okQuote == 110, "next valid trade.quote call after OOM must succeed (100 -> 110)");

  // 3. Non-string Luau error object must not crash popLuaError and next valid call must succeed.
  modkit::ModEvent errEvt;
  errEvt.name = "test:nonstring_err";
  host.emitEvent(world, errEvt);
  const auto stAfterNonStr = findStatus("tight_mod");
  require(stAfterNonStr.faultCount == 3 && stAfterNonStr.lastError == "non-string Luau error",
          "non-string error object must be handled safely");

  okEvt.payload["tag"] = std::string("after_nonstring");
  host.emitEvent(world, okEvt);
  const auto afterVal = host.stateStore().get("tight_mod", "last_ok");
  require(afterVal.has_value() && std::get<std::string>(*afterVal) == "after_nonstring",
          "mod must continue working after non-string error");

  // 4. Malicious __index on recipe.compute_props must not hang; non-string can_craft reason uses fallback.
  world.giveItem(hero, "gothic:itmiswordraw", 2, std::nullopt);
  std::string blockReason;
  require(!host.canCraftRecipe(world, hero, anvil, "tight_mod:blocked_blade", blockReason),
          "blocked_blade must be blocked by recipe.can_craft");
  require(blockReason == "Blocked by recipe.can_craft",
          "non-string can_craft reason must fall back safely");

  const auto craftRes = host.craftRecipe(world, hero, anvil, "tight_mod:mt_blade");
  require(craftRes.ok && craftRes.createdUids.size() == 1,
          "craftRecipe with malicious __index metatable must complete without hanging");
  const auto craftedProps = world.itemProps(hero, craftRes.createdUids.front());
  require(craftedProps.has_value() && craftedProps->quality.has_value() &&
          std::fabs(*craftedProps->quality - 0.88f) < 1e-4f,
          "craftRecipe must read raw quality=0.88 without invoking __index");
  require(findStatus("tight_mod").faultCount == 3,
          "raw decoding of table with __index must not fault");

  std::filesystem::remove_all(tmpRoot, ec);
  std::puts("PASS: Protected argument prep OOM, non-string errors, and raw recipe result decoding");
  }

void testLiveWorldPhase2(const std::filesystem::path& caseDir) {
  require(caseDir.is_absolute(), "--world case directory must be absolute");
  const auto* game = std::getenv("GOTHIC_DIR");
  require(game != nullptr && *game != '\0', "GOTHIC_DIR must point to a game settings directory");
  setenv("GOTHIC_AI", "0", 1);

  const std::string modsPath = (repoRoot() / "mods" / "examples").string();
  const char* args[] = {"gothic-modkit-phase2-contract", "-g", game, "--mods", modsPath.c_str()};
  CommandLine commandLine(5, args);
  Resources   resources;
  Gothic      gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();
  GameMusic music;
  std::filesystem::create_directories(caseDir);

  gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
  auto* world = gothic.world();
  auto* hero  = world != nullptr ? world->player() : nullptr;
  auto* mh    = world != nullptr ? world->modHost() : nullptr;
  require(world != nullptr && hero != nullptr && mh != nullptr, "NEWWORLD.ZEN must load with hero and ModHost");
  require(mh->manifests().size() >= 3, "live GameSession must load example mods from --mods");

  // Verify BSANVIL recipes registered & patched base_value == 500
  const auto anvilRecipes = world->contentRegistry().recipesForStation("BSANVIL");
  require(!anvilRecipes.empty(), "BSANVIL station must have registered mod recipes");
  const auto* bladeArch = world->contentRegistry().findItem("ember_smithing:ember_blade");
  require(bladeArch != nullptr && bladeArch->record.value == 500,
          "live ContentRegistry must have ember_blade with patched value 500");

  // Find a real BSANVIL interactive (or any interactive if unavailable) and Xardas as trader
  Interactive* anvil = nullptr;
  for(uint32_t i = 0; ; ++i) {
    auto* mob = world->mobsiById(i);
    if(mob == nullptr)
      break;
    if(mob->schemeName() == "BSANVIL") {
      anvil = mob;
      break;
      }
    }
  require(anvil != nullptr, "NEWWORLD.ZEN must contain at least one BSANVIL interactive");

  const auto xardasSym = world->rules().findSymbolIndex("NONE_100_XARDAS");
  auto* xardas = xardasSym != size_t(-1) ? world->findNpcByInstance(xardasSym) : nullptr;
  require(xardas != nullptr, "Xardas must exist in NEWWORLD.ZEN");

  // Give hero raw steel + gold + strength 40
  const auto rawSteelSym = world->rules().findSymbolIndex("gothic:itmiswordraw");
  require(rawSteelSym != size_t(-1), "gothic:itmiswordraw must resolve via findSymbolIndex");
  if(const auto existing = hero->itemCount(rawSteelSym); existing > 0)
    hero->delItem(rawSteelSym, uint32_t(existing));
  hero->addItem(rawSteelSym, 4);

  const auto goldSym = world->rules().goldItemId();
  if(const auto existingGold = hero->itemCount(goldSym); existingGold > 0)
    hero->delItem(goldSym, uint32_t(existingGold));
  hero->addItem(goldSym, 500);
  hero->changeAttribute(ATR_STRENGTH, 40 - hero->attribute(ATR_STRENGTH), false);

  const int32_t xpBefore = hero->experience();

  // Craft 2 Ember Blades through RealWorldAdapter
  modkit::RealWorldAdapter adapter(*world);
  const auto c1 = mh->craftRecipe(adapter, hero->entityId(), anvil->entityId(), "ember_smithing:forge_ember_blade");
  require(c1.ok && c1.createdUids.size() == 1, "live craft 1 must succeed");
  require(hero->itemCount(rawSteelSym) == 2, "live craft 1 must consume 2 raw steel");
  require(hero->experience() == xpBefore + 250, "live craft 1 tx:once must award +250 XP");
  require(hero->inventory().goldCount() == 500, "live faulty_listener rollback must preserve hero gold");

  auto* liveBlade1 = hero->getItemByUid(c1.createdUids.front());
  require(liveBlade1 != nullptr && liveBlade1->clsId() == bladeArch->runtimeId,
          "live crafted Item must exist in hero inventory with mod runtimeId");
  require(liveBlade1->props() != nullptr &&
          liveBlade1->props()->quality.has_value() &&
          std::fabs(*liveBlade1->props()->quality - 0.75f) < 1e-4f &&
          liveBlade1->props()->temperature.has_value() &&
          std::fabs(*liveBlade1->props()->temperature - 720.0f) < 1e-3f,
          "live crafted Ember Blade must carry computed quality=0.75 and temperature=720");

  const auto c2 = mh->craftRecipe(adapter, hero->entityId(), anvil->entityId(), "ember_smithing:forge_ember_blade");
  require(c2.ok && c2.createdUids.size() == 1, "live craft 2 must succeed");
  require(hero->experience() == xpBefore + 250, "live craft 2 tx:once must NOT duplicate XP");
  require(hero->inventory().goldCount() == 500, "live faulty_listener rollback must hold on craft 2");

  // Verify live item.use via Inventory::useByUid cools blade1 (720 -> 670) AND equips it
  require(liveBlade1->swordLength() == 90, "mod 1H sword must default to Gothic 1H range=90");
  require(liveBlade1->uiText(0) == "Damage" && liveBlade1->uiValue(0) == 60,
          "mod weapon must expose Damage UI row");
  require(liveBlade1->uiText(5) == "Value" && liveBlade1->uiValue(5) == 500,
          "mod item must expose patched Value UI row");
  hero->useItemByUid(liveBlade1->uid());
  require(liveBlade1->isEquipped(), "clicking hot Ember Blade in inventory must equip it after flare");
  require(liveBlade1->props() != nullptr && liveBlade1->props()->temperature.has_value() &&
          std::fabs(*liveBlade1->props()->temperature - 670.0f) < 1e-3f,
          "live item.use hook must cool ember_blade 720 -> 670");

  // Verify live trade.quote discount inside Npc::buyItemByUid (Xardas -> Hero)
  // Give Xardas a fresh item with known base cost > 10 (e.g. ember_blade, value=500 -> buy price 500 * 0.8 = 400!)
  auto* xardasBlade = xardas->addItem(bladeArch->runtimeId, 1);
  require(xardasBlade != nullptr && xardasBlade->cost() == 500, "Xardas ember_blade base cost must be 500");
  const auto goldBeforeBuy = hero->inventory().goldCount();
  hero->buyItemByUid(xardasBlade->uid(), *xardas, 1);
  const auto goldAfterBuy = hero->inventory().goldCount();
  require(goldBeforeBuy - goldAfterBuy == 400,
          "live Npc::buyItemByUid must apply guild_renown 20% discount (500 -> 400 gold)");

  // Save full v58 session & reload into fresh GameSession
  const auto blade1Uid = liveBlade1->uid();
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter wr{saveBytes};
    Serialize          out{wr};
    Tempest::Pixmap    preview(1, 1, Tempest::TextureFormat::RGBA8);
    std::memset(preview.data(), 0, 4);
    gothic.gameSession()->save(out, "Modkit Phase 2", preview);
  }
  gothic.clearGame().reset();
  {
    Tempest::MemReader rd{saveBytes.data(), saveBytes.size()};
    Serialize          in{rd};
    gothic.setGame(std::make_unique<GameSession>(in));
  }

  world = gothic.world();
  hero  = world != nullptr ? world->player() : nullptr;
  mh    = world != nullptr ? world->modHost() : nullptr;
  require(world != nullptr && hero != nullptr && mh != nullptr, "reloaded world/hero/ModHost must be valid");

  auto* reloadedBlade = hero->getItemByUid(blade1Uid);
  require(reloadedBlade != nullptr && reloadedBlade->props() != nullptr &&
          reloadedBlade->props()->quality.has_value() &&
          std::fabs(*reloadedBlade->props()->quality - 0.75f) < 1e-4f &&
          reloadedBlade->props()->temperature.has_value() &&
          std::fabs(*reloadedBlade->props()->temperature - 670.0f) < 1e-3f,
          "forged mod item + cooled ItemInstanceProps must survive full v58 save/reload");

  const auto bladesForged = mh->stateStore().get("ember_smithing", "blades_forged");
  const auto smithRenown  = mh->stateStore().get("guild_renown",   "smith_renown");
  require(bladesForged.has_value() && std::get<int64_t>(*bladesForged) == 2,
          "live ModState ember_smithing.blades_forged==2 must survive v58 reload");
  require(smithRenown.has_value() && std::get<int64_t>(*smithRenown) == 20,
          "live ModState guild_renown.smith_renown==20 must survive v58 reload");
  require(mh->stateStore().hasOnceKey("ember_smithing", "first_ember_blade_xp"),
          "live once key must survive v58 reload");

  gothic.clearGame().reset();
  std::puts("PASS: Live NEWWORLD.ZEN Phase 2 contract (3 mods, BSANVIL craft, item.use, trade.quote, fault rollback, v58 save/reload)");
  }

} // namespace

int main(int argc, const char** argv) {
  testSdkParity();
  testVerticalSliceHeadless();
  testSchemaMigrationV1ToV2();
  testHotReloadPreservesState();
  testMemoryIsolationAndTimers();
  testProtectedArgPrepAndNonStringErrors();
  if(argc == 3 && std::string_view(argv[1]) == "--world") {
    testLiveWorldPhase2(argv[2]);
    }
  std::puts("ALL PHASE 2 MODKIT CONTRACT TESTS PASSED");
  return 0;
  }
