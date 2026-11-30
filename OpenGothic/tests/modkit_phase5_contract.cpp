// Phase 5A Modkit contract test:
//   - OPENGOTHIC_MODS_DISABLED parsing & discovery filtering
//   - Topological resolveModContentDirs (`mods/<id>/content/` load order)
//   - Multi-root Resources::setExtraContentDirs() / meshOverrides / worldOverrideDirs stacking
//   - Multi-root ParticleContent::load() cross-mod inheritance & override semantics

#include "game/definitions/particlecontent.h"
#include "modkit/modcontent.h"
#include "modkit/worldadapter.h"
#include "resources.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool cond, const std::string& msg) {
  if(!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
    }
  }

void writeFile(const std::filesystem::path& path, const std::string& content) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  require(bool(out), "failed to write " + path.string());
  out << content;
  }

void testDisabledParsingAndContentResolution(const std::filesystem::path& tmp) {
  const auto parsed = modkit::parseDisabledModIds(" alpha , beta;gamma  , ");
  require(parsed.size() == 3 && parsed.count("alpha") == 1 && parsed.count("beta") == 1 && parsed.count("gamma") == 1,
          "parseDisabledModIds must split on comma/semicolon and trim whitespace");

  const auto modsDir = tmp / "mods";
  writeFile(modsDir / "mod_a" / "mod.json", R"({"id":"mod_a","version":"1.0.0","sdk_api":"1.0.0"})");
  writeFile(modsDir / "mod_a" / "content" / "meshes" / "meshes.json",
            R"({"TEST_MOD_A":{"glb":"only_a.glb"},"TEST_SHARED":{"glb":"from_a.glb"}})");
  writeFile(modsDir / "mod_a" / "content" / "meshes" / "only_a.glb", "glTF");
  writeFile(modsDir / "mod_a" / "content" / "meshes" / "from_a.glb", "glTF");

  // mod_b depends on mod_a, so mod_b/content MUST appear AFTER mod_a/content.
  writeFile(modsDir / "mod_b" / "mod.json",
            R"({"id":"mod_b","version":"1.0.0","sdk_api":"1.0.0","dependencies":["mod_a"]})");
  writeFile(modsDir / "mod_b" / "content" / "meshes" / "meshes.json",
            R"({"TEST_MOD_B":{"glb":"only_b.glb"},"TEST_SHARED":{"glb":"from_b.glb"}})");
  writeFile(modsDir / "mod_b" / "content" / "meshes" / "only_b.glb", "glTF");
  writeFile(modsDir / "mod_b" / "content" / "meshes" / "from_b.glb", "glTF");

  // mod_no_content has no content/ directory and must be omitted cleanly.
  writeFile(modsDir / "mod_no_content" / "mod.json",
            R"({"id":"mod_no_content","version":"1.0.0","sdk_api":"1.0.0"})");

  std::string err;
  const auto dirs = modkit::resolveModContentDirs(modsDir, {}, err);
  require(err.empty(), "resolveModContentDirs failed: " + err);
  require(dirs.size() == 2, "expected 2 mod content dirs");
  require(dirs[0] == modsDir / "mod_a" / "content", "mod_a/content must precede dependent mod_b/content");
  require(dirs[1] == modsDir / "mod_b" / "content", "mod_b/content must follow dependency mod_a/content");

  // Disabling mod_b leaves only mod_a/content.
  const auto dirsWithoutB = modkit::resolveModContentDirs(modsDir, {"mod_b"}, err);
  require(err.empty() && dirsWithoutB.size() == 1 && dirsWithoutB[0] == modsDir / "mod_a" / "content",
          "disabling mod_b must leave only mod_a/content");

  // Disabling mod_a while mod_b depends on it must report a dependency error.
  std::string depErr;
  const auto dirsBroken = modkit::resolveModContentDirs(modsDir, {"mod_a"}, depErr);
  require(dirsBroken.empty() && !depErr.empty(),
          "disabling a required dependency must fail resolution with an error");

  std::puts("PASS: Phase 5A OPENGOTHIC_MODS_DISABLED & topological resolveModContentDirs");
  }

void testResourcesMultiRootMeshStacking(const std::filesystem::path& tmp) {
  const auto baseContent = tmp / "base_content";
  writeFile(baseContent / "meshes" / "meshes.json",
            R"({"TEST_BASE":{"glb":"base.glb"},"TEST_SHARED":{"glb":"from_base.glb"}})");
  writeFile(baseContent / "meshes" / "base.glb", "glTF");
  writeFile(baseContent / "meshes" / "from_base.glb", "glTF");

  const std::string baseContentStr = baseContent.string();
#if defined(_WIN32)
  _putenv_s("OPENGOTHIC_CONTENT", baseContentStr.c_str());
#else
  setenv("OPENGOTHIC_CONTENT", baseContentStr.c_str(), 1);
#endif

  Resources resources; // headless Resources

  const auto modsDir = tmp / "mods";
  std::string err;
  const auto dirs = modkit::resolveModContentDirs(modsDir, {}, err);
  require(err.empty() && dirs.size() == 2, "resolveModContentDirs for Resources test");

  Resources::setExtraContentDirs(dirs);
  const auto allDirs = Resources::contentDirs();
  require(allDirs.size() == 3 && allDirs[0] == baseContent && allDirs[1] == dirs[0] && allDirs[2] == dirs[1],
          "Resources::contentDirs must return [OPENGOTHIC_CONTENT, mod_a/content, mod_b/content]");

  const auto worldDirs = Resources::worldOverrideDirs("NEWWORLD.ZEN");
  require(worldDirs.size() == 3 &&
          worldDirs[0] == baseContent / "worlds" / "NEWWORLD" &&
          worldDirs[1] == dirs[0] / "worlds" / "NEWWORLD" &&
          worldDirs[2] == dirs[1] / "worlds" / "NEWWORLD",
          "Resources::worldOverrideDirs must cover base content + all mod content roots");

  const auto meshes = Resources::meshReplacementFiles();
  require(meshes.count("TEST_BASE") == 1 && meshes.at("TEST_BASE").filename() == "base.glb",
          "base content mesh entry must survive mod overlay");
  require(meshes.count("TEST_MOD_A") == 1 && meshes.at("TEST_MOD_A").filename() == "only_a.glb",
          "mod_a mesh entry must be indexed");
  require(meshes.count("TEST_MOD_B") == 1 && meshes.at("TEST_MOD_B").filename() == "only_b.glb",
          "mod_b mesh entry must be indexed");
  require(meshes.count("TEST_SHARED") == 1 && meshes.at("TEST_SHARED").filename() == "from_b.glb",
          "higher-priority mod_b must override mod_a and base content on TEST_SHARED");

  // Disable mod_b -> TEST_SHARED falls back to mod_a, TEST_MOD_B disappears.
  Resources::setExtraContentDirs({dirs[0]});
  const auto meshesWithoutB = Resources::meshReplacementFiles();
  require(meshesWithoutB.count("TEST_MOD_B") == 0, "disabled mod_b mesh must be removed on re-index");
  require(meshesWithoutB.count("TEST_SHARED") == 1 && meshesWithoutB.at("TEST_SHARED").filename() == "from_a.glb",
          "disabling mod_b must fall back to mod_a on TEST_SHARED");

  Resources::setExtraContentDirs({});
  std::puts("PASS: Phase 5A multi-root Resources::contentDirs & mesh override stacking");
  }

void testMultiRootParticleContentStack(const std::filesystem::path& tmp) {
  EffectDefinitionData::Particles stock;
  Def::ParticleEffect baseFlame;
  baseFlame.pps_value = 5.0f;
  baseFlame.vis_alpha_func_s = "ADD";
  baseFlame.use_emitters_for = 0;
  stock.push_back({1, "BASE_FLAME", baseFlame});
  ParticleContent::Catalog catalog(std::move(stock));

  const auto rootA = tmp / "pfx_mod_a";
  const auto rootB = tmp / "pfx_mod_b";
  writeFile(rootA / "particles.d" / "01-a.json", R"({
    "format": 1,
    "effects": [
      {"name": "MOD_SPARK",  "base": "BASE_FLAME", "set": {"ppsValue": 10.0}},
      {"name": "MOD_SHARED", "base": "BASE_FLAME", "set": {"ppsValue": 20.0}, "land": "MOD_SPARK", "drag": 0.4}
    ]
  })");
  writeFile(rootB / "particles.d" / "01-b.json", R"({
    "format": 1,
    "effects": [
      {"name": "MOD_ASH",    "base": "MOD_SPARK",  "set": {"ppsValue": 15.0}},
      {"name": "MOD_SHARED", "base": "BASE_FLAME", "set": {"ppsValue": 99.0}}
    ]
  })");

  const auto loaded = ParticleContent::load(catalog, std::vector<std::filesystem::path>{rootA, rootB});
  require(loaded.errors.empty(),
          "multi-root ParticleContent::load must succeed without errors: " +
              (loaded.errors.empty() ? std::string() : loaded.errors.front()));
  require(loaded.effects.count("MOD_SPARK") == 1 && loaded.effects.at("MOD_SPARK")->pps_value == 10.0f,
          "MOD_SPARK from rootA must load with ppsValue=10");
  require(loaded.effects.count("MOD_ASH") == 1 && loaded.effects.at("MOD_ASH")->pps_value == 15.0f,
          "MOD_ASH from rootB must inherit from MOD_SPARK in rootA");
  require(loaded.effects.count("MOD_SHARED") == 1 && loaded.effects.at("MOD_SHARED")->pps_value == 99.0f,
          "rootB must override MOD_SHARED from rootA (ppsValue=99)");
  require(loaded.land.count("MOD_SHARED") == 0 && loaded.motions.count("MOD_SHARED") == 0,
          "overriding MOD_SHARED from rootB must clear stale land/motions metadata from rootA");

  std::puts("PASS: Phase 5A multi-root ParticleContent::load cross-mod inheritance & override");
  }

void testSaveModDiffDetection() {
  using namespace modkit;

  ContentRegistry reg;
  std::string err;
  require(reg.freeze(err), "freeze empty registry: " + err);

  ModManifest m1; m1.id = "ember_smithing"; m1.version = "1.0.0"; m1.stateSchema = 2;
  ModManifest m2; m2.id = "forge_trial";    m2.version = "1.0.0"; m2.stateSchema = 1;
  ModManifest m3; m3.id = "guild_renown";   m3.version = "1.0.0"; m3.stateSchema = 1;
  const std::vector<ModManifest> savedManifests = {m1, m2, m3};

  const std::string json = reg.serializeManifestJson(savedManifests);
  std::vector<SavedModEntry> parsed;
  require(parseSavedModsJson(json, parsed, err), "parseSavedModsJson must succeed: " + err);
  require(parsed.size() == 3, "must parse 3 saved mod entries");
  require(parsed[0].id == "ember_smithing" && parsed[0].version == "1.0.0" && parsed[0].stateSchema == 2,
          "first saved mod must keep version and state_schema");

  // Exact match produces no warning.
  const auto clean = compareSaveMods(parsed, savedManifests);
  require(!clean.hasWarning() && clean.shortWarning().empty(), "exact match must not warn");

  // Missing mod + version bump + schema downgrade + added mod.
  ModManifest a1; a1.id = "ember_smithing"; a1.version = "1.0.0"; a1.stateSchema = 1; // schema downgrade
  ModManifest a3; a3.id = "guild_renown";   a3.version = "1.2.0"; a3.stateSchema = 1; // version bump
  ModManifest a4; a4.id = "extra_mod";      a4.version = "0.5.0"; a4.stateSchema = 1; // newly added
  const auto diff = compareSaveMods(parsed, {a1, a3, a4});
  require(diff.hasWarning() && diff.hasMissing(), "must flag missing and changed mods");
  require(diff.missingMods.size() == 1 && diff.missingMods[0].id == "forge_trial",
          "forge_trial must be listed as missing");
  require(diff.changedMods.size() == 2, "ember_smithing (schema) and guild_renown (version) must be changed");
  require(diff.changedMods[0].id == "ember_smithing" && diff.changedMods[0].schemaDowngrade(),
          "ember_smithing must report schema downgrade");
  require(diff.changedMods[1].id == "guild_renown" && !diff.changedMods[1].schemaDowngrade() &&
          diff.changedMods[1].savedVersion == "1.0.0" && diff.changedMods[1].activeVersion == "1.2.0",
          "guild_renown must report version change 1.0.0 -> 1.2.0");
  require(diff.addedMods.size() == 1 && diff.addedMods[0].id == "extra_mod",
          "extra_mod must be tracked in addedMods");
  const std::string summary = diff.shortWarning();
  require(summary.find("Missing mods: forge_trial") != std::string::npos,
          "shortWarning must name missing mods: " + summary);
  require(summary.find("Changed mods:") != std::string::npos,
          "shortWarning must name changed mods: " + summary);

  std::puts("PASS: Save v58 mod-mismatch diff & summary");
  }

void testCraftingStatsAndBatchCount() {
  using namespace modkit;

  ContentRegistry reg;
  std::string err;

  ItemArchetype blade;
  blade.id = "ember:blade";
  blade.ownerMod = "ember";
  blade.record.name = "Ember Blade";
  blade.record.flags = ItemFlag::SWORD;
  blade.record.damage_total = 65;
  blade.record.damage[DamageType::EDGE] = 50;
  blade.record.damage[DamageType::FIRE] = 15;
  blade.record.range = 100;
  blade.record.cond_atr[0] = int32_t(NpcAttribute::STRENGTH);
  blade.record.cond_value[0] = 40;
  blade.record.value = 450;
  blade.record.text[0] = "Damage"; // duplicate with damage_total -> must be deduplicated
  blade.record.count[0] = 65;
  blade.record.text[1] = "Bonus";
  blade.record.count[1] = 10;
  ItemInstanceProps defProps;
  defProps.quality = 0.9f;
  blade.defaultProps = defProps;
  require(reg.registerItem(blade, err), "register ember:blade: " + err);

  ItemArchetype ore;
  ore.id = "ember:ore"; ore.ownerMod = "ember"; ore.record.name = "Ore";
  require(reg.registerItem(ore, err), "register ore: " + err);
  ItemArchetype coal;
  coal.id = "ember:coal"; coal.ownerMod = "ember"; coal.record.name = "Coal";
  require(reg.registerItem(coal, err), "register coal: " + err);
  ItemArchetype hammer;
  hammer.id = "ember:hammer"; hammer.ownerMod = "ember"; hammer.record.name = "Hammer";
  require(reg.registerItem(hammer, err), "register hammer: " + err);
  require(reg.freeze(err), "freeze registry: " + err);

  const auto* frozenBlade = reg.findItem("ember:blade");
  require(frozenBlade != nullptr, "frozen ember:blade must exist");
  require(itemCategoryLabel(frozenBlade->record) == "1H Sword", "category must be 1H Sword");

  const auto rows = collectItemStatRows(*frozenBlade);
  auto hasRow = [&](std::string_view lbl, std::string_view substr) {
    for(const auto& r : rows) {
      if(r.label == lbl && r.value.find(substr) != std::string::npos)
        return true;
      }
    return false;
    };
  require(hasRow("Damage", "65 (Edge 50, Fire 15)"), "must include elemental damage breakdown");
  require(hasRow("Range", "100"), "must include range");
  require(hasRow("Req. Strength", "40"), "must include strength requirement");
  require(hasRow("Bonus", "10"), "must include non-duplicate custom text row");
  require(hasRow("Quality", "90%"), "must include defaultProps quality row");
  require(hasRow("Value", "450 gold"), "must include value");
  size_t dmgCount = 0;
  for(const auto& r : rows)
    if(r.label == "Damage") ++dmgCount;
  require(dmgCount == 1, "Damage row must not be duplicated by text[0]");

  RecipeDef rec;
  rec.id = "ember:forge_blade";
  rec.title = "Forge Ember Blade";
  rec.stationScheme = "BSANVIL";
  rec.requiresTool = "ember:hammer";
  rec.ingredients.push_back(RecipeIngredient{"ember:ore", 2, std::nullopt, 500.f});
  rec.ingredients.push_back(RecipeIngredient{"ember:coal", 3, std::nullopt, std::nullopt});
  rec.outputs.push_back(RecipeOutput{"ember:blade", 1});

  HeadlessWorldAdapter world(reg);
  const EntityId hero = world.addActor("HERO", true);

  ItemInstanceProps hot;
  hot.temperature = 700.f;
  ItemInstanceProps cold;
  cold.temperature = 100.f;
  world.giveItem(hero, "ember:ore", 5, hot);
  world.giveItem(hero, "ember:ore", 4, cold);
  world.giveItem(hero, "ember:coal", 9, std::nullopt);

  // Missing required tool -> 0 batches.
  require(maxCraftableBatches(rec, world, hero) == 0, "missing tool must yield 0 craftable batches");

  // With tool: 5 hot ore / 2 = 2, 9 coal / 3 = 3 -> min = 2 batches.
  world.giveItem(hero, "ember:hammer", 1, std::nullopt);
  require(maxCraftableBatches(rec, world, hero) == 2,
          "5 hot ore (need 2) + 9 coal (need 3) + hammer must yield 2 craftable batches");

  std::puts("PASS: CraftingMenu item stats, category badge & max batch count");
  }

} // namespace

int main() {
  const auto tmp = std::filesystem::temp_directory_path() / "gothic_modkit_phase5a_contract";
  std::error_code ec;
  std::filesystem::remove_all(tmp, ec);
  std::filesystem::create_directories(tmp, ec);

  testDisabledParsingAndContentResolution(tmp);
  testResourcesMultiRootMeshStacking(tmp);
  testMultiRootParticleContentStack(tmp);
  testSaveModDiffDetection();
  testCraftingStatsAndBatchCount();

  std::filesystem::remove_all(tmp, ec);
  std::puts("ALL PHASE 5A MODKIT CONTRACT TESTS PASSED");
  return 0;
  }
