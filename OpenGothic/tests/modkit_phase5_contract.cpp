// Phase 5A Modkit contract test:
//   - OPENGOTHIC_MODS_DISABLED parsing & discovery filtering
//   - Topological resolveModContentDirs (`mods/<id>/content/` load order)
//   - Multi-root Resources::setExtraContentDirs() / meshOverrides / worldOverrideDirs stacking
//   - Multi-root ParticleContent::load() cross-mod inheritance & override semantics

#include "game/definitions/particlecontent.h"
#include "modkit/modcontent.h"
#include "modkit/modhost.h"
#include "modkit/modui.h"
#include "modkit/worldadapter.h"
#include "resources.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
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
            R"({"TEST_MOD_A":{"glb":"only_a.glb"},"TEST_MOD_STACK":{"glb":"mod_a_stack.glb"},"TEST_SHARED":{"glb":"from_a.glb"}})");
  writeFile(modsDir / "mod_a" / "content" / "meshes" / "only_a.glb", "glTF");
  writeFile(modsDir / "mod_a" / "content" / "meshes" / "mod_a_stack.glb", "glTF");
  writeFile(modsDir / "mod_a" / "content" / "meshes" / "from_a.glb", "glTF");

  // mod_b depends on mod_a, so mod_b/content MUST appear AFTER mod_a/content.
  writeFile(modsDir / "mod_b" / "mod.json",
            R"({"id":"mod_b","version":"1.0.0","sdk_api":"1.0.0","dependencies":["mod_a"]})");
  writeFile(modsDir / "mod_b" / "content" / "meshes" / "meshes.json",
            R"({"TEST_MOD_B":{"glb":"only_b.glb"},"TEST_MOD_STACK":{"glb":"mod_b_stack.glb"},"TEST_SHARED":{"glb":"from_b.glb"}})");
  writeFile(modsDir / "mod_b" / "content" / "meshes" / "only_b.glb", "glTF");
  writeFile(modsDir / "mod_b" / "content" / "meshes" / "mod_b_stack.glb", "glTF");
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
  require(allDirs.size() == 3 && allDirs[0] == dirs[0] && allDirs[1] == dirs[1] && allDirs[2] == baseContent,
          "Resources::contentDirs must return lowest-to-highest [mod_a/content, mod_b/content, OPENGOTHIC_CONTENT]");

  const auto worldDirs = Resources::worldOverrideDirs("NEWWORLD.ZEN");
  require(worldDirs.size() == 3 &&
          worldDirs[0] == dirs[0] / "worlds" / "NEWWORLD" &&
          worldDirs[1] == dirs[1] / "worlds" / "NEWWORLD" &&
          worldDirs[2] == baseContent / "worlds" / "NEWWORLD",
          "Resources::worldOverrideDirs must cover all mod content roots then OPENGOTHIC_CONTENT");

  const auto meshes = Resources::meshReplacementFiles();
  require(meshes.count("TEST_BASE") == 1 && meshes.at("TEST_BASE").filename() == "base.glb",
          "base content mesh entry must survive mod overlay");
  require(meshes.count("TEST_MOD_A") == 1 && meshes.at("TEST_MOD_A").filename() == "only_a.glb",
          "mod_a mesh entry must be indexed");
  require(meshes.count("TEST_MOD_B") == 1 && meshes.at("TEST_MOD_B").filename() == "only_b.glb",
          "mod_b mesh entry must be indexed");
  require(meshes.count("TEST_MOD_STACK") == 1 && meshes.at("TEST_MOD_STACK").filename() == "mod_b_stack.glb",
          "higher-priority mod_b must override mod_a on TEST_MOD_STACK");
  require(meshes.count("TEST_SHARED") == 1 && meshes.at("TEST_SHARED").filename() == "from_base.glb",
          "OPENGOTHIC_CONTENT must preserve highest user override precedence over mods on TEST_SHARED");

  // Disable mod_b -> TEST_MOD_STACK falls back to mod_a, TEST_MOD_B disappears, OPENGOTHIC_CONTENT stays highest.
  Resources::setExtraContentDirs({dirs[0]});
  const auto meshesWithoutB = Resources::meshReplacementFiles();
  require(meshesWithoutB.count("TEST_MOD_B") == 0, "disabled mod_b mesh must be removed on re-index");
  require(meshesWithoutB.count("TEST_MOD_STACK") == 1 && meshesWithoutB.at("TEST_MOD_STACK").filename() == "mod_a_stack.glb",
          "disabling mod_b must fall back to mod_a on TEST_MOD_STACK");
  require(meshesWithoutB.count("TEST_SHARED") == 1 && meshesWithoutB.at("TEST_SHARED").filename() == "from_base.glb",
          "OPENGOTHIC_CONTENT must keep precedence on TEST_SHARED when mod_b is disabled");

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

void testModUiV11Contracts(const std::filesystem::path& tmp) {
  using namespace modkit;

  // 1. Direct sanitizer checks: depth cap, node budget, progress clamping, HUD interactive stripping.
  PanelSpec deepPanel;
  deepPanel.id    = "ui_mod:deep";
  deepPanel.title = "Deep Panel";
  deepPanel.width = 5000;
  UiNode root;
  root.kind = UiNodeKind::VStack;
  UiNode* cur = &root;
  for(uint32_t d = 0; d < 10; ++d) {
    UiNode child;
    child.kind = UiNodeKind::VStack;
    cur->children.push_back(std::move(child));
    cur = &cur->children.back();
    }
  deepPanel.body.push_back(std::move(root));
  sanitizePanelSpec(deepPanel);
  require(deepPanel.width == UiLimits::MaxPanelWidth, "panel width must clamp to MaxPanelWidth");
  require(countUiNodes(deepPanel.body) == UiLimits::MaxDepth,
          "deep UiNode tree must truncate at UiLimits::MaxDepth");

  HudWidgetSpec rawHud;
  rawHud.id       = "ui_mod:hud";
  rawHud.ownerMod = "ui_mod";
  rawHud.width    = 10; // below MinHudWidth
  UiNode badBtn; badBtn.kind = UiNodeKind::Button; badBtn.id = "nope";
  UiNode bad3d;  bad3d.kind  = UiNodeKind::ItemPreview; bad3d.itemId = "ui_mod:item";
  UiNode bar;    bar.kind    = UiNodeKind::Bar; bar.progress = 2.5f;
  UiNode nanBar; nanBar.kind = UiNodeKind::Bar; nanBar.progress = std::numeric_limits<float>::quiet_NaN();
  rawHud.body = {badBtn, bad3d, bar, nanBar};
  for(uint32_t i = 0; i < 40; ++i) {
    UiNode t; t.kind = UiNodeKind::Text; t.text = "line";
    rawHud.body.push_back(std::move(t));
    }
  sanitizeHudSpec(rawHud);
  require(rawHud.width == UiLimits::MinHudWidth, "hud width must clamp to MinHudWidth");
  require(countUiNodes(rawHud.body) == UiLimits::MaxHudNodes, "hud nodes must cap at MaxHudNodes");
  require(rawHud.body[0].kind == UiNodeKind::Bar && std::fabs(rawHud.body[0].progress - 1.f) < 1e-4f,
          "HUD sanitizer must strip Button/ItemPreview and clamp progress to 1.0");
  require(rawHud.body[1].kind == UiNodeKind::Bar && std::fabs(rawHud.body[1].progress) < 1e-4f,
          "HUD sanitizer must clamp NaN progress to 0.0");

  // 2. End-to-end Luau ModHost test: v1.1 panel body, tx:set_hud / tx:remove_hud, namespace enforcement, per-mod cap.
  const auto modsDir = tmp / "ui_v11_mods";
  writeFile(modsDir / "ui_demo" / "mod.json",
            R"({"id":"ui_demo","version":"1.0.0","sdk_api":"^1.1","state_schema":1})");
  writeFile(modsDir / "ui_demo" / "scripts" / "main.luau", R"LUA(
events.on("modkit:open_panel", function(p)
  if p.panel_id == "ui_demo:main" then
    world.transaction(function(tx)
      tx:show_panel({
        id = "ui_demo:main",
        title = "UI v1.1 Demo",
        width = 760,
        body = {
          {
            type = "hstack",
            children = {
              {
                type = "card",
                title = "Meters",
                children = {
                  { type = "bar", label = "Heat", current = 600, max = 800, text = "600 C", tone = "accent" },
                  { type = "badge", text = "Hot", tone = "good" },
                  { type = "button", id = "ping", label = "Ping", enabled = true },
                },
              },
              { type = "item_preview", item_id = "ui_demo:sword", size = 128, spin = true },
            },
          },
        },
        actions = {
          { id = "close", label = "Close", enabled = true },
        },
      })
      tx:set_hud({
        id = "heat_bar",
        anchor = "top_right",
        order = 5,
        width = 240,
        title = "Heat",
        body = {
          { type = "bar", label = "Forge", value = 0.75, text = "75%", tone = "accent" },
        },
      })
    end)
  end
end)

events.on("modkit:panel_action", function(p)
  if p.action_id == "hijack_hud" then
    local ok, err = world.transaction(function(tx)
      tx:set_hud({
        id = "other_mod:stolen",
        anchor = "top_left",
        body = { { type = "text", text = "nope" } },
      })
    end)
    state.set("hijack_ok", ok)
    state.set("hijack_err", err or "")
  elseif p.action_id == "remove_own" then
    world.transaction(function(tx)
      tx:remove_hud("heat_bar")
    end)
  elseif p.action_id == "flood_hud" then
    for i = 1, 6 do
      world.transaction(function(tx)
        tx:set_hud({
          id = "slot_" .. tostring(i),
          anchor = "top_left",
          body = { { type = "text", text = "slot " .. tostring(i) } },
        })
      end)
    end
  end
end)
)LUA");

  ContentRegistry reg;
  std::vector<std::string> warnings;
  std::string err;
  ModHost host;
  require(host.loadFromDirectory(modsDir, reg, warnings, err), "load ui_demo mod: " + err);

  HeadlessWorldAdapter world(reg);
  const EntityId hero = world.addActor("HERO", true);

  host.dispatchOpenPanel(world, "ui_demo:main", hero);
  require(world.activePanel().has_value(), "ui_demo:main panel must be active");
  require(world.activePanel()->body.size() == 1 &&
          world.activePanel()->body[0].kind == UiNodeKind::HStack,
          "v1.1 panel body must preserve HStack root");
  require(countUiNodes(world.activePanel()->body) == 6,
          "v1.1 panel body node count must be 6 (got " +
          std::to_string(countUiNodes(world.activePanel()->body)) + ")");
  const auto& card = world.activePanel()->body[0].children[0];
  require(card.children[0].kind == UiNodeKind::Bar &&
          std::fabs(card.children[0].progress - 0.75f) < 1e-4f,
          "Bar with current=600, max=800 must resolve to progress=0.75");

  require(world.activeHuds().size() == 1 &&
          world.activeHuds().count("ui_demo:heat_bar") == 1,
          "short hud id 'heat_bar' must qualify to 'ui_demo:heat_bar'");
  const auto& hud = world.activeHuds().at("ui_demo:heat_bar");
  require(hud.anchor == HudAnchor::TopRight && hud.body.size() == 1 &&
          std::fabs(hud.body[0].progress - 0.75f) < 1e-4f,
          "Bar with numeric value=0.75 must preserve progress=0.75");

  // Namespace isolation: writing to other_mod:stolen must fail validation and roll back.
  host.dispatchPanelAction(world, "ui_demo:main", "hijack_hud");
  const auto hijackOk = host.stateStore().get("ui_demo", "hijack_ok");
  require(hijackOk.has_value() && std::holds_alternative<bool>(*hijackOk) && !std::get<bool>(*hijackOk),
          "cross-namespace tx:set_hud must fail transaction validation");
  require(world.activeHuds().count("other_mod:stolen") == 0,
          "failed cross-namespace set_hud must not create widget");

  // Removing own HUD widget works.
  host.dispatchPanelAction(world, "ui_demo:main", "remove_own");
  require(world.activeHuds().empty(), "tx:remove_hud must remove ui_demo:heat_bar");

  // Per-mod HUD widget cap enforced at UiLimits::MaxHudPerMod (4).
  host.dispatchPanelAction(world, "ui_demo:main", "flood_hud");
  require(world.activeHuds().size() == UiLimits::MaxHudPerMod,
          "per-mod HUD count must cap at UiLimits::MaxHudPerMod");

  world.clearModHud("ui_demo");
  require(world.activeHuds().empty(), "clearModHud must remove all widgets for the mod");

  std::puts("PASS: Mod-UI v1.1 declarative widget tree, HUD layer & namespace/budget guards");
  }

void testModUiV12InteractiveContracts(const std::filesystem::path& tmp) {
  using namespace modkit;

  // 1. Sanitizer checks for all 5 interactive v1.2 controls + HUD stripping.
  PanelSpec panel;
  panel.id    = "ui_v12:ctrl";
  panel.title = "Controls";
  UiNode tabs;
  tabs.kind = UiNodeKind::Tabs;
  tabs.id   = "t";
  for(int i = 0; i < 12; ++i)
    tabs.options.push_back(UiOptionItem{"o" + std::to_string(i), "Tab " + std::to_string(i)});
  UiNode list;
  list.kind       = UiNodeKind::List;
  list.id         = "l";
  list.maxVisible = 99;
  for(int i = 0; i < 60; ++i)
    list.options.push_back(UiOptionItem{"i" + std::to_string(i), "Item " + std::to_string(i)});
  UiNode slider;
  slider.kind     = UiNodeKind::Slider;
  slider.id       = "s";
  slider.minVal   = 400.f;
  slider.maxVal   = 800.f;
  slider.step     = 20.f;
  slider.numValue = 753.f; // must quantize to 760
  UiNode input;
  input.kind      = UiNodeKind::Input;
  input.id        = "inp";
  input.maxLength = 10;
  input.value     = "0123456789ABCDEF";
  panel.body = {tabs, list, slider, input};
  sanitizePanelSpec(panel);
  require(panel.body[0].options.size() == UiLimits::MaxTabsOptions, "tabs must cap at MaxTabsOptions");
  require(panel.body[0].selected == "o0", "tabs must default selected to first option");
  require(panel.body[1].options.size() == UiLimits::MaxListItems, "list must cap at MaxListItems");
  require(panel.body[1].maxVisible == UiLimits::MaxListVisible, "list maxVisible must clamp to MaxListVisible");
  require(std::fabs(panel.body[2].numValue - 760.f) < 1e-3f, "slider must quantize 753 -> 760");
  require(panel.body[3].value == "0123456789", "input value must truncate to maxLength");

  HudWidgetSpec hud;
  hud.id = "ui_v12:hud"; hud.ownerMod = "ui_v12";
  UiNode tog; tog.kind = UiNodeKind::Toggle; tog.id = "tg";
  UiNode txt; txt.kind = UiNodeKind::Text; txt.text = "kept";
  hud.body = {tabs, list, slider, input, tog, txt};
  sanitizeHudSpec(hud);
  require(hud.body.size() == 1 && hud.body[0].kind == UiNodeKind::Text,
          "HUD sanitizer must strip all v1.2 interactive controls");

  // 2. End-to-end Luau dispatchPanelChange round-trip (tabs, toggle, slider, input, list).
  const auto modsDir = tmp / "ui_v12_mods";
  writeFile(modsDir / "ui_v12" / "mod.json",
            R"({"id":"ui_v12","version":"1.0.0","sdk_api":"^1.2","state_schema":1})");
  writeFile(modsDir / "ui_v12" / "scripts" / "main.luau", R"LUA(
local function make_panel()
  return {
    id = "ui_v12:main",
    title = "Mod-UI v1.2",
    body = {
      {
        type = "tabs", id = "tab", selected = state.get("tab") or "a",
        options = { { id = "a", label = "A" }, { id = "b", label = "B" } },
      },
      { type = "toggle", id = "flag", label = "Flag", checked = state.get("flag") == true },
      { type = "slider", id = "heat", label = "Heat", min = 400, max = 800, step = 20, value = state.get("heat") or 720, unit = " C" },
      { type = "input",  id = "note", label = "Note", value = state.get("note") or "", max_length = 32 },
      {
        type = "list", id = "pick", selected = state.get("pick") or "k1", max_visible = 4,
        items = { { id = "k1", label = "One" }, { id = "k2", label = "Two", badge = "OK" } },
      },
    },
  }
end

events.on("modkit:open_panel", function(p)
  if p.panel_id == "ui_v12:main" then
    world.transaction(function(tx) tx:show_panel(make_panel()) end)
  end
end)

events.on("modkit:panel_change", function(p)
  if p.panel_id ~= "ui_v12:main" then return end
  world.transaction(function(tx)
    tx:set_state(p.control_id, p.value)
  end)
  world.transaction(function(tx)
    tx:show_panel(make_panel())
  end)
end)
)LUA");

  ContentRegistry reg;
  std::vector<std::string> warnings;
  std::string err;
  ModHost host;
  require(host.loadFromDirectory(modsDir, reg, warnings, err), "load ui_v12 mod: " + err);
  HeadlessWorldAdapter world(reg);
  const EntityId hero = world.addActor("HERO", true);

  host.dispatchOpenPanel(world, "ui_v12:main", hero);
  require(world.activePanel().has_value() && world.activePanel()->body.size() == 5,
          "ui_v12:main must render 5 interactive nodes");

  host.dispatchPanelChange(world, "ui_v12:main", "tab",  "tabs",   std::string("b"));
  host.dispatchPanelChange(world, "ui_v12:main", "flag", "toggle", true);
  host.dispatchPanelChange(world, "ui_v12:main", "heat", "slider", double(760.0));
  host.dispatchPanelChange(world, "ui_v12:main", "note", "input",  std::string("Dragonfire"));
  host.dispatchPanelChange(world, "ui_v12:main", "pick", "list",   std::string("k2"));

  const auto& b = world.activePanel()->body;
  require(b[0].selected == "b", "tabs panel_change must select 'b'");
  require(b[1].checked == true, "toggle panel_change must set checked=true");
  require(std::fabs(b[2].numValue - 760.f) < 1e-3f, "slider panel_change must update heat to 760");
  require(b[3].value == "Dragonfire", "input panel_change must update note to 'Dragonfire'");
  require(b[4].selected == "k2", "list panel_change must select 'k2'");

  std::puts("PASS: Mod-UI v1.2 interactive controls (tabs, list, toggle, slider, input) & panel_change");
  }

void testModHubAndPanelRegistry(const std::filesystem::path& tmp) {
  using namespace modkit;

  const auto modsDir = tmp / "mod_hub_mods";
  writeFile(modsDir / "alpha_mod" / "mod.json",
            R"({"id":"alpha_mod","version":"1.2.0","sdk_api":"^1.3","state_schema":1})");
  writeFile(modsDir / "alpha_mod" / "scripts" / "main.luau", R"LUA(
local ok_short = ui.register_panel({
  id = "forge_view",
  title = "Alpha Forge",
  description = "Alpha mod crafting telemetry",
  category = "Crafting",
})
local ok_hijack = ui.register_panel({
  id = "beta_mod:stolen",
  title = "Stolen",
})
for i = 1, 10 do
  ui.register_panel({ id = "extra_" .. tostring(i), title = "Extra " .. tostring(i) })
end
state.set("ok_short", ok_short)
state.set("ok_hijack", ok_hijack)

events.on("modkit:open_panel", function(p)
  if p.panel_id == "alpha_mod:forge_view" then
    world.transaction(function(tx)
      tx:show_panel({
        id = "alpha_mod:forge_view",
        title = "Alpha Forge",
        body = { { type = "text", text = "Opened from Mod Hub" } },
      })
      tx:set_hud({
        id = "alpha_hud",
        anchor = "top_right",
        body = { { type = "text", text = "Alpha HUD" } },
      })
    end)
  end
end)
)LUA");

  writeFile(modsDir / "beta_mod" / "mod.json",
            R"({"id":"beta_mod","version":"2.0.0","sdk_api":"^1.3","state_schema":1})");
  writeFile(modsDir / "beta_mod" / "scripts" / "main.luau", R"LUA(
ui.register_panel({
  id = "beta_mod:codex",
  title = "Beta Codex",
  description = "Lore archive",
  category = "Lore",
})
)LUA");

  ContentRegistry reg;
  std::vector<std::string> warnings;
  std::string err;
  ModHost host;
  require(host.loadFromDirectory(modsDir, reg, warnings, err), "load mod_hub_mods: " + err);
  HeadlessWorldAdapter world(reg);
  world.addActor("HERO", true);

  // 1. Panel registry caps & namespace enforcement.
  const auto okShort  = host.stateStore().get("alpha_mod", "ok_short");
  const auto okHijack = host.stateStore().get("alpha_mod", "ok_hijack");
  require(okShort.has_value() && std::get<bool>(*okShort) == true, "short panel id must register");
  require(okHijack.has_value() && std::get<bool>(*okHijack) == false, "cross-namespace panel id must fail");
  const auto allPanels = host.registeredPanels(true);
  require(allPanels.size() == UiLimits::MaxRegisteredPanelsPerMod + 1,
          "alpha_mod must cap at MaxRegisteredPanelsPerMod (8) + 1 from beta_mod");
  require(allPanels[0].id == "alpha_mod:forge_view", "first panel must qualify to alpha_mod:forge_view");

  // 2. Open Mod Hub -> filter -> launch alpha_mod:forge_view via open_selected!
  host.openModHub(world);
  require(world.activePanel().has_value() && world.activePanel()->id == "gothic:mod_hub",
          "openModHub must show gothic:mod_hub");
  host.dispatchPanelChange(world, "gothic:mod_hub", "panel_search", "input", std::string("alpha forge"));
  host.dispatchPanelAction(world, "gothic:mod_hub", "open_selected");
  require(world.activePanel().has_value() && world.activePanel()->id == "alpha_mod:forge_view",
          "open_selected from Mod Hub must launch alpha_mod:forge_view");
  require(world.activeHuds().count("alpha_mod:alpha_hud") == 1,
          "opening alpha_mod:forge_view must activate its HUD");

  // 3. Switch to Loaded Mods tab -> disable alpha_mod -> hides its panels & clears its HUD.
  host.openModHub(world);
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("mods"));
  host.dispatchPanelChange(world, "gothic:mod_hub", "mod_list", "list", std::string("alpha_mod"));
  host.dispatchPanelAction(world, "gothic:mod_hub", "toggle_mod");
  require(world.activeHuds().empty(), "disabling alpha_mod in Mod Hub must clear its HUD");
  require(host.registeredPanels(true).size() == 1 && host.registeredPanels(true)[0].id == "beta_mod:codex",
          "disabled mod's panels must be hidden from registeredPanels(onlyEnabled=true)");

  // 4. Re-enable & reload scripts cleanly.
  host.dispatchPanelAction(world, "gothic:mod_hub", "toggle_mod");
  host.dispatchPanelAction(world, "gothic:mod_hub", "reload_scripts");
  require(host.registeredPanels(true).size() == UiLimits::MaxRegisteredPanelsPerMod + 1,
          "reload_scripts must cleanly rebuild registeredPanels without duplicates");

  std::puts("PASS: In-Game Mod Hub & ui.register_panel registry (caps, namespace, launch, toggle, reload)");
  }

void testModSettingsHotkeysAndHubPreview(const std::filesystem::path& tmp) {
  using namespace modkit;

  const auto modsDir = tmp / "mod_v14_mods";
  writeFile(modsDir / "mod_a" / "mod.json",
            R"({"id":"mod_a","version":"1.0.0","sdk_api":"^1.4","state_schema":1})");
  writeFile(modsDir / "mod_a" / "scripts" / "main.luau", R"LUA(
ui.register_panel({
  id          = "codex",
  title       = "Mod A Codex",
  description = "Panel with 3D item icon",
  category    = "Combat",
  icon_item   = "base_gothic:itmi_gold",
})
local ok_t = ui.register_setting({
  id      = "enable_glow",
  label   = "Enable Glow",
  kind    = "toggle",
  default = true,
})
local ok_s = ui.register_setting({
  id      = "heat_cap",
  label   = "Heat Cap",
  kind    = "slider",
  min     = 400,
  max     = 800,
  step    = 20,
  default = 700,
})
local ok_c = ui.register_setting({
  id      = "theme",
  label   = "Theme",
  kind    = "choice",
  options = { "ember", "steel" },
  default = "ember",
})
local ok_hk = ui.register_hotkey({
  id          = "open_codex",
  label       = "Open Mod A Codex",
  default_key = "F6",
  panel_id    = "codex",
})
state.set("reg_ok", ok_t and ok_s and ok_c and ok_hk)
state.set("init_glow", ui.get_setting("enable_glow"))
state.set("init_cap",  ui.get_setting("heat_cap"))

events.on("modkit:setting_changed", function(p)
  if p.mod_id == "mod_a" then
    state.set("last_changed_key", p.key)
  end
end)

events.on("modkit:hotkey", function(p)
  if p.hotkey_id == "mod_a:open_codex" then
    state.set("last_hotkey", p.key)
  end
end)

events.on("modkit:open_panel", function(p)
  if p.panel_id == "mod_a:codex" then
    world.transaction(function(tx)
      tx:show_panel({
        id = "mod_a:codex",
        title = "Mod A Codex",
        body = { { type = "text", text = "Opened via hotkey" } },
      })
    end)
  end
end)
)LUA");

  writeFile(modsDir / "mod_b" / "mod.json",
            R"({"id":"mod_b","version":"1.0.0","sdk_api":"^1.4","state_schema":1})");
  writeFile(modsDir / "mod_b" / "scripts" / "main.luau", R"LUA(
-- Intentionally requests same default_key "F6" as mod_a to verify collision protection.
ui.register_hotkey({
  id          = "quick_b",
  label       = "Mod B Quick",
  default_key = "F6",
})
)LUA");

  ContentRegistry reg;
  std::vector<std::string> warnings;
  std::string err;
  ModHost host;
  require(host.loadFromDirectory(modsDir, reg, warnings, err), "load mod_v14_mods: " + err);
  HeadlessWorldAdapter world(reg);
  world.addActor("HERO", true);

  // 1. Registration, defaults, and hotkey collision guard.
  const auto regOk = host.stateStore().get("mod_a", "reg_ok");
  require(regOk.has_value() && std::get<bool>(*regOk) == true, "all v1.4 registrations must succeed");
  require(host.registeredSettings(true).size() == 3, "expected 3 settings");
  require(host.registeredHotkeys(true).size() == 2, "expected 2 hotkeys");
  require(host.hotkeyBinding("mod_a", "open_codex") == "F6", "mod_a must own F6");
  require(host.hotkeyBinding("mod_b", "quick_b").empty(),
          "mod_b must stay unbound on F6 collision with mod_a");

  // 2. Mod Hub Panels tab contains 3D ItemPreview node for icon_item.
  host.openModHub(world);
  require(world.activePanel().has_value() && world.activePanel()->id == "gothic:mod_hub",
          "Mod Hub must open");
  bool foundPreview = false;
  auto scanNodes = [&](auto&& self, const std::vector<UiNode>& list) -> void {
    for(const auto& n : list) {
      if(n.kind == UiNodeKind::ItemPreview && n.itemId == "base_gothic:itmi_gold")
        foundPreview = true;
      self(self, n.children);
      }
    };
  scanNodes(scanNodes, world.activePanel()->body);
  require(foundPreview, "Mod Hub detail card must include ItemPreview for icon_item");

  // 3. Edit settings in Settings & Keys tab -> persists in ModState, emits setting_changed, survives reload.
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("settings"));
  host.dispatchPanelChange(world, "gothic:mod_hub", "cfg:enable_glow", "toggle", false);
  host.dispatchPanelChange(world, "gothic:mod_hub", "cfg:heat_cap", "slider", 760.0);
  const auto glowVal = host.settingValue("mod_a", "enable_glow");
  const auto capVal  = host.settingValue("mod_a", "heat_cap");
  require(glowVal.has_value() && std::get<bool>(*glowVal) == false, "toggle setting must persist");
  require(capVal.has_value() && std::get<double>(*capVal) == 760.0, "slider setting must persist");
  const auto lastChg = host.stateStore().get("mod_a", "last_changed_key");
  require(lastChg.has_value() && std::get<std::string>(*lastChg) == "heat_cap",
          "modkit:setting_changed must fire");

  std::string reloadReport;
  require(host.reloadScripts(reloadReport), "reloadScripts must succeed");
  require(host.settingValue("mod_a", "enable_glow").has_value() &&
          std::get<bool>(*host.settingValue("mod_a", "enable_glow")) == false,
          "edited setting must survive reloadScripts");

  // 4. Rebind hotkey via hk_cycle (skips occupied keys cleanly), fire dispatchHotkey to toggle panel, and reset_settings.
  host.dispatchPanelAction(world, "gothic:mod_hub", "hk_cycle:open_codex");
  require(host.hotkeyBinding("mod_a", "open_codex") == "F7", "cycling from F6 must bind F7");
  world.closePanel();
  require(host.dispatchHotkey(world, "F7", ""), "dispatchHotkey(F7) must open mod_a:codex");
  require(world.activePanel().has_value() && world.activePanel()->id == "mod_a:codex",
          "hotkey must open panel_id");
  require(host.dispatchHotkey(world, "F7", "mod_a:codex"), "second F7 must toggle panel closed");
  require(!world.activePanel().has_value(), "second F7 must close mod_a:codex");
  const auto lastHk = host.stateStore().get("mod_a", "last_hotkey");
  require(lastHk.has_value() && std::get<std::string>(*lastHk) == "F7", "modkit:hotkey must fire");

  host.openModHub(world);
  host.dispatchPanelChange(world, "gothic:mod_hub", "hub_tab", "tabs", std::string("settings"));
  host.dispatchPanelAction(world, "gothic:mod_hub", "reset_settings");
  require(std::get<bool>(*host.settingValue("mod_a", "enable_glow")) == true,
          "reset_settings must restore default toggle");
  require(host.hotkeyBinding("mod_a", "open_codex") == "F6",
          "reset_settings must restore default hotkey F6");

  std::puts("PASS: Mod-UI v1.4 settings, hotkeys (collision guard & toggle), and Mod Hub 3D preview");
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
  testModUiV11Contracts(tmp);
  testModUiV12InteractiveContracts(tmp);
  testModHubAndPanelRegistry(tmp);
  testModSettingsHotkeysAndHubPreview(tmp);

  std::filesystem::remove_all(tmp, ec);
  std::puts("ALL PHASE 5A MODKIT CONTRACT TESTS PASSED");
  return 0;
  }
