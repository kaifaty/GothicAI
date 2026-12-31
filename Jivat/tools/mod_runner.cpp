#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/sdkschema.h"
#include "modkit/worldadapter.h"
#include "mod_upgrade.h"
#include "mod_worldbuilder.h"
#include "savearchive.h"
#include "game/serialize.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

int exportSdk(const std::filesystem::path& outDir) {
  std::error_code ec;
  std::filesystem::create_directories(outDir, ec);
  if(ec) {
    std::cerr << "Failed to create SDK output directory " << outDir << ": " << ec.message() << "\n";
    return 1;
    }

  const auto luauPath = outDir / "gothic_sdk.d.luau";
  const auto mdPath   = outDir / "api.md";

  {
    std::ofstream out(luauPath, std::ios::binary | std::ios::trunc);
    if(!out) {
      std::cerr << "Failed to write " << luauPath << "\n";
      return 1;
      }
    out << modkit::SdkSchema::generateLuauDefinitions();
  }
  {
    std::ofstream out(mdPath, std::ios::binary | std::ios::trunc);
    if(!out) {
      std::cerr << "Failed to write " << mdPath << "\n";
      return 1;
      }
    out << modkit::SdkSchema::generateMarkdownReference();
  }

  std::cout << "Exported SDK v" << modkit::SdkSchema::ApiVersion
            << " to " << luauPath.string() << " and " << mdPath.string() << "\n";
  return 0;
  }

int validatePackage(const std::filesystem::path& pkgDir, const std::filesystem::path& mods = {}) {
  std::error_code ec;
  const auto manifestPath = pkgDir / "mod.json";
  if(!std::filesystem::is_regular_file(manifestPath, ec)) {
    std::cerr << "Validation FAILED: missing " << manifestPath.string() << "\n";
    return 1;
    }

  std::string manifestText;
  {
    std::ifstream in(manifestPath, std::ios::binary);
    if(!in) {
      std::cerr << "Validation FAILED: cannot open " << manifestPath.string() << "\n";
      return 1;
      }
    std::ostringstream ss;
    ss << in.rdbuf();
    manifestText = ss.str();
  }

  modkit::ModManifest manifest;
  std::string err;
  if(!modkit::ContentRegistry::parseManifestJson(manifestText, manifest, err)) {
    std::cerr << "Validation FAILED: " << err << "\n";
    return 1;
    }

  modkit::ContentRegistry registry;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  bool ok = false;
  if(manifest.kind == modkit::ModKind::Game && manifest.game.has_value()) {
    if(!mods.empty())
      ok = host.loadStandaloneGame(pkgDir, mods, registry, warnings, err);
    else
      ok = host.loadGamePackage(pkgDir, {}, registry, /*registerGothicStockBaseFallback=*/false, warnings, err);
    } else {
    if(manifest.kind != modkit::ModKind::Game)
      registerDefaultStockPlaceholders(registry);
    ok = host.loadSinglePackage(pkgDir, registry, warnings, err);
    }
  if(!ok) {
    std::cerr << "Validation FAILED: " << err << "\n";
    return 1;
    }

  for(const auto& w : warnings)
    std::cout << "[warn] " << w << "\n";

  uint32_t totalFaults = 0;
  for(const auto& s : host.statuses())
    totalFaults += s.faultCount;

  std::cout << "Validated " << host.manifests().size() << " mod(s) in " << pkgDir.string()
            << " (items=" << registry.itemCount()
            << ", recipes=" << registry.recipeCount()
            << ", spells=" << registry.spellCount()
            << ", faults=" << totalFaults << ")\n";
  for(const auto& s : host.statuses()) {
    std::cout << "  - " << s.id << "@" << s.version
              << " schema=" << s.stateSchema
              << " mem=" << (s.liveBytes / 1024u) << "KiB"
              << " faults=" << s.faultCount << "\n";
    }
  if(totalFaults != 0) {
    std::cerr << "Validation FAILED: " << totalFaults << " script fault(s)\n";
    return 1;
    }
  return 0;
  }

int validateMods(const std::filesystem::path& modsDir) {
  std::error_code ec;
  if(std::filesystem::is_regular_file(modsDir / "mod.json", ec))
    return validatePackage(modsDir);

  modkit::ContentRegistry registry;
  registerDefaultStockPlaceholders(registry);

  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  if(!host.loadFromDirectory(modsDir, registry, warnings, err)) {
    std::cerr << "Validation FAILED: " << err << "\n";
    return 1;
    }

  for(const auto& w : warnings)
    std::cout << "[warn] " << w << "\n";

  std::cout << "Validated " << host.manifests().size() << " mod(s) in " << modsDir.string()
            << " (items=" << registry.itemCount()
            << ", recipes=" << registry.recipeCount() << ")\n";
  for(const auto& s : host.statuses()) {
    std::cout << "  - " << s.id << "@" << s.version
              << " schema=" << s.stateSchema
              << " mem=" << (s.liveBytes / 1024u) << "KiB\n";
    }
  return 0;
  }

int runVerticalSlice(const std::filesystem::path& modsDir) {
  modkit::ContentRegistry registry;
  registerDefaultStockPlaceholders(registry);

  modkit::ModHostConfig cfg;
  cfg.cpuBudgetUs = 3000u;
  modkit::ModHost host(cfg);

  std::vector<std::string> warnings;
  std::string err;
  if(!host.loadFromDirectory(modsDir, registry, warnings, err)) {
    std::cerr << "Vertical slice load FAILED: " << err << "\n";
    return 1;
    }

  modkit::HeadlessWorldAdapter world(registry);
  const auto hero   = world.addActor("hero", true);
  const auto trader = world.addActor("trader", false);
  const auto anvil  = world.addStation("BSANVIL");
  world.findActor(hero)->gold = 500;
  world.findActor(hero)->attrs["str"] = 40;
  world.findActor(trader)->gold = 1000;

  world.giveItem(hero, "gothic:itmiswordraw", 4, std::nullopt);

  // 1. First craft: consumes 2 steel, computes props, grants tx:once XP, fires blade_forged -> guild_renown & faulty_listener.
  const auto c1 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  if(!c1.ok || c1.createdUids.empty()) {
    std::cerr << "Craft 1 failed: " << c1.error << "\n";
    return 1;
    }
  if(world.itemCount(hero, "gothic:itmiswordraw") != 2) {
    std::cerr << "Expected 2 raw steel remaining after craft 1\n";
    return 1;
    }
  if(world.findActor(hero)->xp != 250) {
    std::cerr << "Expected 250 XP from tx:once after craft 1, got " << world.findActor(hero)->xp << "\n";
    return 1;
    }
  if(world.goldCount(hero) != 500) {
    std::cerr << "Faulty listener transaction leaked gold mutation! gold=" << world.goldCount(hero) << "\n";
    return 1;
    }

  // 2. Second craft: tx:once must NOT grant XP again.
  const auto c2 = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  if(!c2.ok || c2.createdUids.empty()) {
    std::cerr << "Craft 2 failed: " << c2.error << "\n";
    return 1;
    }
  if(world.findActor(hero)->xp != 250) {
    std::cerr << "tx:once fired twice! xp=" << world.findActor(hero)->xp << "\n";
    return 1;
    }

  // 3. Guild renown discount via trade.quote.
  const auto traderSteelUid = world.giveItem(trader, "gothic:itmiswordraw", 1, std::nullopt);
  const int32_t quoted = host.evaluateTradeQuote(world, hero, trader, traderSteelUid, 100, true);
  if(quoted >= 100) {
    std::cerr << "Expected guild_renown discount (<100), got " << quoted << "\n";
    return 1;
    }

  // 4. Item use hook on crafted ember blade (flares & allows equip) and ember coal (consumes & reheats).
  const auto bladeUid = c1.createdUids.front();
  const auto propsBefore = world.itemProps(hero, bladeUid);
  if(!propsBefore.has_value() || !propsBefore->temperature.has_value()) {
    std::cerr << "Crafted ember blade missing temperature prop\n";
    return 1;
    }
  if(host.dispatchItemUse(world, hero, bladeUid)) {
    std::cerr << "Expected ember_smithing item.use on ember_blade to return false so equip proceeds\n";
    return 1;
    }
  const auto propsAfter = world.itemProps(hero, bladeUid);
  if(!propsAfter.has_value() || !propsAfter->temperature.has_value() ||
     *propsAfter->temperature >= *propsBefore->temperature) {
    std::cerr << "Expected ember_blade temperature to drop after item.use\n";
    return 1;
    }
  world.equipWeapon(hero, bladeUid);
  const auto coalUid = world.giveItem(hero, "ember_smithing:ember_coal", 1, std::nullopt);
  if(!host.dispatchItemUse(world, hero, coalUid)) {
    std::cerr << "Expected ember_smithing item.use on ember_coal to handle and return true\n";
    return 1;
    }
  const auto propsStoked = world.itemProps(hero, bladeUid);
  if(!propsStoked.has_value() || !propsStoked->temperature.has_value() ||
     *propsStoked->temperature < 719.0f) {
    std::cerr << "Expected ember_coal item.use to stoke active ember_blade back to 720\n";
    return 1;
    }

  // 5. Verify faulty_listener faulted & isolated.
  bool faultySawFault = false;
  for(const auto& st : host.statuses()) {
    if(st.id == "faulty_listener" && st.faultCount >= 2)
      faultySawFault = true;
    if((st.id == "ember_smithing" || st.id == "guild_renown") && st.faultCount != 0) {
      std::cerr << "Healthy mod '" << st.id << "' unexpectedly faulted: " << st.lastError << "\n";
      return 1;
      }
    }
  if(!faultySawFault) {
    std::cerr << "Expected faulty_listener to accumulate faults\n";
    return 1;
    }

  // 6. Save & reload persistence check.
  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter mw(bytes);
    Serialize fout(mw);
    host.save(fout);
  }
  modkit::ContentRegistry registryReloaded;
  registerDefaultStockPlaceholders(registryReloaded);
  modkit::ModHost hostReloaded(cfg);
  if(!hostReloaded.loadFromDirectory(modsDir, registryReloaded, warnings, err)) {
    std::cerr << "Reload host failed: " << err << "\n";
    return 1;
    }
  {
    Tempest::MemReader mr(bytes);
    Serialize fin(mr);
    std::unordered_map<uint32_t, uint32_t> remap;
    std::vector<std::string> missing;
    if(!hostReloaded.load(fin, remap, missing, err)) {
      std::cerr << "Save load failed: " << err << "\n";
      return 1;
      }
  }
  const auto bladesVal = hostReloaded.stateStore().get("ember_smithing", "blades_forged");
  if(!bladesVal.has_value() || !std::holds_alternative<int64_t>(*bladesVal) || std::get<int64_t>(*bladesVal) != 2) {
    std::cerr << "Persisted blades_forged mismatch after reload\n";
    return 1;
    }
  if(!hostReloaded.stateStore().hasOnceKey("ember_smithing", "first_ember_blade_xp")) {
    std::cerr << "Persisted once key missing after reload\n";
    return 1;
    }

  std::cout << "Vertical slice PASS: crafted 2 blades, xp=250 (once), quote=" << quoted
            << "/100, faulty_listener isolated & rolled back, save/reload intact\n";
  return 0;
  }

int makeStateSave(const std::filesystem::path& modsDir, const std::filesystem::path& save) {
  try {
    writeStateSave(modsDir, save);
    }
  catch(const std::exception& e) {
    std::cerr << "Save FAILED: " << e.what() << "\n";
    return 1;
    }
  std::cout << "Saved the state of the mods in " << modsDir.string() << " to " << save.string() << "\n";
  return 0;
  }

int checkUpgrade(int argc, char** argv) {
  std::filesystem::path out, game;
  for(int i = 4; i < argc; i += 2) {
    const std::string_view arg = argv[i];
    if((arg != "--out" && arg != "--game") || i + 1 >= argc) {
      std::cerr << "Unknown or incomplete --check-upgrade argument: " << arg << "\n";
      return 1;
      }
    (arg == "--out" ? out : game) = argv[i + 1];
    }
  const auto report = checkModUpgrade(argv[2], argv[3], out, game);
  (report.ok ? std::cout : std::cerr) << report.text();
  return report.ok ? 0 : 1;
  }

int buildWorldCli(int argc, char** argv) {
  modkit::WorldBuildOptions opts;
  opts.glbPath = argv[2];
  for(int i = 3; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if(arg == "--out" && i + 1 < argc)
      opts.outDir = argv[++i];
    else if(arg == "--world-name" && i + 1 < argc)
      opts.worldName = argv[++i];
    else if(arg == "--chunk-size" && i + 1 < argc)
      opts.chunkSize = std::stoi(argv[++i]);
    else if(arg == "--no-navmesh")
      opts.bakeNavmesh = false;
    else if(arg == "--no-collision")
      opts.verifyCollision = false;
    else if(arg == "--worlds-json" && i + 1 < argc)
      opts.worldsJsonPath = argv[++i];
    else if(arg == "--mod-id" && i + 1 < argc)
      opts.modId = argv[++i];
    else if(arg == "--world-id" && i + 1 < argc)
      opts.worldId = argv[++i];
    else {
      std::cerr << "Unknown or incomplete --build-world argument: " << arg << "\n";
      return 1;
      }
    }
  if(opts.outDir.empty()) {
    std::cerr << "--build-world requires --out <dir>\n";
    return 1;
    }

  const auto report = modkit::buildWorldFromGlb(opts);
  if(!report.ok) {
    std::cerr << "build-world FAILED: " << report.error << "\n";
    return 1;
    }
  std::cout << "Built world " << report.worldName
            << " -> " << opts.outDir.string()
            << " (tris=" << report.triangles
            << ", chunks=" << report.chunks
            << ", materials=" << report.materials
            << ", waypoints=" << report.waypoints.size()
            << ", zones=" << report.zones.size()
            << ", spawns=" << report.spawns.size()
            << ", mobs=" << report.mobs.size()
            << ", lights=" << report.lights.size();
  if(report.collisionVerified)
    std::cout << ", jolt_tris=" << report.collisionTriangles;
  if(report.navmeshBaked)
    std::cout << ", navmesh_tiles=" << report.navmeshTiles
              << ", navmesh_polys=" << report.navmeshPolygons;
  std::cout << ")\n";
  return 0;
  }

void printUsage() {
  std::cout << "Usage:\n"
            << "  gothic-mod-runner --export-sdk <out_dir>\n"
            << "  gothic-mod-runner --validate <mods_dir>\n"
            << "  gothic-mod-runner --validate-package <pkg_dir> [mods_dir]\n"
            << "  gothic-mod-runner --run-vertical-slice <mods_dir>\n"
            << "  gothic-mod-runner --make-save <mods_dir> <new.sav>\n"
            << "  gothic-mod-runner --check-upgrade <save.sav> <mods_dir> [--game <game_dir>] [--out <new.sav>]\n"
            << "  gothic-mod-runner --build-world <scene.glb> --out <dir> [--world-name <name>] [--worlds-json <path> --mod-id <id>] [--no-navmesh]\n";
  }

} // namespace

int main(int argc, char** argv) {
  if(argc < 3) {
    printUsage();
    return 1;
    }
  const std::string_view cmd = argv[1];
  const std::filesystem::path target = argv[2];
  if(cmd == "--export-sdk")
    return exportSdk(target);
  if(cmd == "--validate")
    return validateMods(target);
  if(cmd == "--validate-package" && argc <= 4)
    return validatePackage(target, argc == 4 ? argv[3] : "");
  if(cmd == "--run-vertical-slice")
    return runVerticalSlice(target);
  if(cmd == "--make-save" && argc == 4)
    return makeStateSave(target, argv[3]);
  if(cmd == "--check-upgrade" && argc >= 4)
    return checkUpgrade(argc, argv);
  if(cmd == "--build-world")
    return buildWorldCli(argc, argv);
  printUsage();
  return 1;
  }
