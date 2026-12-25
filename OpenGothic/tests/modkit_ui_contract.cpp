// Phase M3 declarative UI, theming & MENU.DAT removal contract (`gothic-modkit-ui-contract`):
//   Part A (standalone, 0 Gothic II files):
//     a. ModManifest::uiFiles parsing & path traversal rejection (`..`, `/abs`, `\`, empty, bad type)
//     b. Layer-0 `assets/engine-core/ui/*.json` loading & validation
//        (`gothic:default`, `gothic:hud`, `gothic:inventory`, `gothic:dialog`, `gothic:document`,
//         `gothic:chapter`, `gothic:main_menu`, `gothic:pause_menu`, `gothic:menu_options`)
//     c. `ContentRegistry` `ui_screens`/`ui_themes` Pass 1 override aliases (`gothic:*` <-> `base_gothic:*`),
//        Pass 2 `patches/*.json` (`set`, `merge`, `remove`, `array_add`, `array_remove`, `disable`,
//        `patchProvenance` conflict tracking), `applyUiPatchesJson` (cleanly skips RPG domains while
//        rejecting explicit missing UI targets), and dynamic `@strings:<id>` locale lookup without
//        post-`freeze()` mutation
//     d. Zero-C++ Mod Restyling Test (standalone): in-temp mod with ONLY `mod.json`, `ui/*.json`,
//        `patches/*.json`, and `content/textures/*.png` restyling HUD layout, inventory theme/columns/
//        textures, and system menu background/skin/font, verified via ContentRegistry + ModUiRenderer +
//        SystemScreens + Resources::contentDirs()
//     e. `ModHudOverlay::statusSummary()` NOT polluted by `gothic:hud`
//
//   Part B (`--g2 <base_path>` or `--g2-only <base_path>`):
//     f. G2 `base_gothic/ui/*.json` canonical screens (`main_menu`, `pause_menu`, `save_menu`, `load_menu`,
//        `menu_options`, `menu_opt_*`, `journal`, `status`, `hud`, `inventory`, `dialog`, `document`,
//        `chapter`) and zero runtime dependency on `MENU.DAT`
//     d2. Zero-C++ Mod Restyling Test on G2 `base_gothic` + live `GameSession` / `Gothic::uiRegistry()`

#include "commandline.h"
#include "gamemusic.h"
#include "game/gamesession.h"
#include "game/playercontrol.h"
#include "gothic.h"
#include "graphics/shaders.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/modui.h"
#include "modkit/modui_screens.h"
#include "resources.h"
#include "settings.h"
#include "ui/chapterscreen.h"
#include "ui/dialogmenu.h"
#include "ui/documentmenu.h"
#include "ui/frontmenu.h"
#include "ui/gamemenu.h"
#include "ui/inventorymenu.h"
#include "ui/menuroot.h"
#include "ui/modhudoverlay.h"
#include "ui/modpanelmenu.h"
#include "ui/moduirenderer.h"
#include "ui/standalonemenu.h"
#include "ui/systemhud.h"
#include "ui/systemscreens.h"
#include "utils/keycodec.h"
#include "world/objects/npc.h"
#include "game/gamerules.h"
#include "world/world.h"

#include <Tempest/Device>
#include <Tempest/PaintDevice>
#include <Tempest/Painter>
#include <Tempest/Pixmap>
#include <Tempest/TextureAtlas>
#include <Tempest/VectorImage>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void checkImpl(bool ok, const char* expr, int line) {
  if(!ok) {
    ++failCount;
    std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
    }
  }

void checkOkImpl(bool ok, const char* expr, const std::string& err, int line) {
  if(!ok || !err.empty()) {
    ++failCount;
    std::fprintf(stderr, "FAIL [line %d]: %s (err='%s')\n", line, expr, err.c_str());
    }
  }

#define CHECK(expr) checkImpl(bool(expr), #expr, __LINE__)
#define CHECK_OK(expr, err) checkOkImpl(bool(expr), #expr, (err), __LINE__)

void setEnvVar(const char* name, const char* value) {
#ifdef _WIN32
  _putenv_s(name, value ? value : "");
#else
  if(value == nullptr)
    unsetenv(name);
  else
    setenv(name, value, 1);
#endif
  }

std::string readTextFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if(!in)
    return {};
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  }

void writeTextFile(const fs::path& p, std::string_view text) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("Cannot write file: " + p.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

void writeSolidPng(const fs::path& p, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  Tempest::Pixmap pm(16, 16, Tempest::TextureFormat::RGBA8);
  auto* pix = reinterpret_cast<uint8_t*>(pm.data());
  for(size_t i = 0; i < 16u * 16u; ++i) {
    pix[i * 4u + 0u] = r;
    pix[i * 4u + 1u] = g;
    pix[i * 4u + 2u] = b;
    pix[i * 4u + 3u] = a;
    }
  pm.save(p.string().c_str());
  }

bool loadEngineCoreLayer0(const fs::path& repoRoot, modkit::ContentRegistry& reg, std::string& err) {
  const fs::path coreDir = repoRoot / "assets" / "engine-core";
  const fs::path uiDir   = coreDir / "ui";
  std::error_code ec;
  if(!fs::is_directory(uiDir, ec)) {
    err = "Missing engine-core ui dir: " + uiDir.string();
    return false;
    }

  std::vector<fs::path> jsonFiles;
  for(const auto& entry : fs::directory_iterator(uiDir, ec)) {
    if(ec) {
      err = ec.message();
      return false;
      }
    if(entry.is_regular_file() && entry.path().extension() == ".json")
      jsonFiles.push_back(entry.path());
    }
  std::sort(jsonFiles.begin(), jsonFiles.end());

  // Load themes first, then screens (matching ModHost Layer-0 order).
  for(const auto& p : jsonFiles) {
    if(p.filename() == "themes.json") {
      if(!reg.loadUiJson("engine", readTextFile(p), err, true))
        return false;
      }
    }
  for(const auto& p : jsonFiles) {
    if(p.filename() != "themes.json") {
      if(!reg.loadUiJson("engine", readTextFile(p), err, true))
        return false;
      }
    }
  return true;
  }

bool containsContentDir(const std::vector<fs::path>& dirs, const fs::path& want) {
  std::error_code ec;
  for(const auto& d : dirs) {
    if(fs::equivalent(d, want, ec))
      return true;
    }
  return false;
  }

// (a) ModManifest::uiFiles parsing & path traversal rejection.
void testManifestUiFilesAndTraversal(const fs::path& repoRoot, const fs::path& tmpRoot) {
  {
    modkit::ModManifest m;
    std::string err;
    const bool ok = modkit::ContentRegistry::parseManifestJson(R"({
  "id": "ui_manifest_ok",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "ui": ["ui/hud.json", "ui/inventory.json"]
})", m, err);
    CHECK(ok && err.empty());
    CHECK(m.uiFiles.size() == 2u);
    CHECK(m.uiFiles[0] == "ui/hud.json");
    CHECK(m.uiFiles[1] == "ui/inventory.json");
  }

  const char* badPaths[] = {
    "../escape.json",
    "ui/../../secret.json",
    "/abs/path/hud.json",
    "ui\\hud.json",
    "",
  };
  for(const char* bad : badPaths) {
    modkit::ModManifest m;
    std::string err;
    const std::string json = std::string(R"({"id":"bad_ui_mod","version":"1.0.0","sdk_api":"^4.0","ui":[")") +
                             bad + R"("]})";
    const bool ok = modkit::ContentRegistry::parseManifestJson(json, m, err);
    CHECK(!ok && !err.empty());
    }

  // Non-string entry in "ui" array and non-array "ui" must fail cleanly.
  {
    modkit::ModManifest m;
    std::string err;
    CHECK(!modkit::ContentRegistry::parseManifestJson(
      R"({"id":"bad_ui_type","version":"1.0.0","sdk_api":"^4.0","ui":[123]})", m, err));
    CHECK(!err.empty());
    err.clear();
    CHECK(!modkit::ContentRegistry::parseManifestJson(
      R"({"id":"bad_ui_obj","version":"1.0.0","sdk_api":"^4.0","ui":"ui/hud.json"})", m, err));
    CHECK(!err.empty());
  }

  // Missing file declared in manifest "ui" fails during ModHost::loadResolvedMods.
  {
    const fs::path modsDir = tmpRoot / "bad_ui_load";
    writeTextFile(modsDir / "missing_ui_mod" / "mod.json", R"({
  "id": "missing_ui_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "ui": ["ui/does_not_exist.json"]
})");
    modkit::ContentRegistry reg;
    std::string err;
    CHECK_OK(loadEngineCoreLayer0(repoRoot, reg, err), err);
    modkit::ModHost host;
    std::vector<std::string> warnings;
    const bool loaded = host.loadFromDirectory(modsDir, reg, warnings, err);
    CHECK(!loaded && !err.empty());
  }

  std::cout << "PASS (a): ModManifest::uiFiles parsing & path traversal rejection\n";
  }

// (b) Layer-0 assets/engine-core/ui/*.json validation.
void testEngineCoreLayer0Screens(const fs::path& repoRoot) {
  modkit::ContentRegistry reg;
  std::string err;
  CHECK_OK(loadEngineCoreLayer0(repoRoot, reg, err), err);
  CHECK_OK(reg.freeze(err), err);

  const auto* defTheme = reg.findUiTheme("gothic:default");
  CHECK(defTheme != nullptr);
  if(defTheme != nullptr) {
    CHECK(!defTheme->fontNormal.empty());
    CHECK(!defTheme->panelBackTex.empty());
    }

  const char* expectedScreens[] = {
    "engine:standalone_menu",
    "gothic:hud",
    "gothic:inventory",
    "gothic:dialog",
    "gothic:document",
    "gothic:chapter",
    "gothic:pause_menu",
    "gothic:menu_options",
  };
  for(const char* id : expectedScreens) {
    const auto* scr = reg.findUiScreen(id);
    CHECK(scr != nullptr);
    if(scr != nullptr) {
      CHECK(!scr->disabled);
      CHECK(!scr->root.empty());
      }
    }

  // Verify Layer-0 standalone_menu, inventory, and hud visible_when / grid contracts.
  {
    const auto* standaloneMenu = reg.findUiScreen("engine:standalone_menu");
    CHECK(standaloneMenu != nullptr);
    if(standaloneMenu != nullptr) {
      CHECK(!standaloneMenu->disabled && !standaloneMenu->root.empty());
      CHECK(ModUiRenderer::findNodeById(standaloneMenu->root, "engine:new_game") != nullptr);
      CHECK(ModUiRenderer::findNodeById(standaloneMenu->root, "engine:quit") != nullptr);
      }

    const auto* invScr = reg.findUiScreen("gothic:inventory");
    CHECK(invScr != nullptr);
    if(invScr != nullptr) {
      const auto* otherGrid = ModUiRenderer::findNodeById(invScr->root, "inv_other_grid");
      CHECK(otherGrid != nullptr);
      if(otherGrid != nullptr) {
        CHECK(otherGrid->gridSource == "other_inv");
        CHECK(otherGrid->visibleWhen == "inv.has_other");
        }
      const auto* playerSlots = ModUiRenderer::findNodeById(invScr->root, "inv_slots");
      CHECK(playerSlots != nullptr);
      if(playerSlots != nullptr) {
        CHECK(playerSlots->dragDrop);
        CHECK(playerSlots->visibleWhen == "inv.show_player");
        }
      }

    const auto* hudScr = reg.findUiScreen("gothic:hud");
    CHECK(hudScr != nullptr);
    if(hudScr != nullptr) {
      for(const char* nid : {"mana_bar", "swim_bar", "hp_bar", "focus_label"}) {
        const auto* node = ModUiRenderer::findNodeById(hudScr->root, nid);
        CHECK(node != nullptr && !node->visibleWhen.empty());
        }
      }

    // Codex R2 P2: assets/engine-core/ui/options.json must bind sound slider to SOUND.soundVolume.
    const auto* optScr = reg.findUiScreen("gothic:menu_options");
    CHECK(optScr != nullptr);
    if(optScr != nullptr) {
      const auto* sndSlider = ModUiRenderer::findNodeById(optScr->root, "MENUITEM_OPT_SFX_VOL");
      CHECK(sndSlider != nullptr && sndSlider->onChange == "SOUND" && sndSlider->onChgAction == "soundVolume");
      }
  }

  // Verify resolveSystemScreenId canonical alias mappings.
  CHECK(modkit::resolveSystemScreenId("MENU_MAIN") == "gothic:main_menu");
  CHECK(modkit::resolveSystemScreenId("MENU_PAUSE") == "gothic:pause_menu");
  CHECK(modkit::resolveSystemScreenId("MENU_OPTIONS") == "gothic:menu_options");
  CHECK(modkit::resolveSystemScreenId("MENU_SAVEGAME_SAVE") == "gothic:save_menu");
  CHECK(modkit::resolveSystemScreenId("MENU_SAVEGAME_LOAD") == "gothic:load_menu");
  CHECK(modkit::resolveSystemScreenId("MENU_LOG") == "gothic:journal");
  CHECK(modkit::resolveSystemScreenId("MENU_STATUS") == "gothic:status");

  std::cout << "PASS (b): Layer-0 assets/engine-core/ui/*.json screens & themes validated\n";
  }

// (c) Pass 1 override aliases, Pass 2 patches/*.json ops + conflict tracking, applyUiPatchesJson,
//     dynamic @strings:<id> lookup, and post-freeze immutability.
void testRegistryAliasesPatchesAndLocale(const fs::path& repoRoot) {
  modkit::ContentRegistry reg;
  std::string err;
  CHECK_OK(loadEngineCoreLayer0(repoRoot, reg, err), err);

  // Pass 1: Non-game mod (allowOverride = false) cannot overwrite Layer-0 screen or theme.
  CHECK(!reg.loadUiJson("addon_mod", R"({
  "ui_screens": [{
    "id": "gothic:hud",
    "root": [{"id":"x","kind":"text","text":"Nope"}]
  }]
})", err, /*allowOverride=*/false));
  CHECK(!err.empty());
  err.clear();

  CHECK(!reg.loadUiJson("addon_mod", R"({
  "ui_themes": [{
    "id": "gothic:default",
    "panel_back_tex": "NOPE.TGA"
  }]
})", err, /*allowOverride=*/false));
  CHECK(!err.empty());
  err.clear();

  // Pass 1: Game mod (allowOverride = true) can register "base_gothic:hud" & "base_gothic:default",
  // visible under BOTH "base_gothic:*" and "gothic:*" aliases.
  CHECK_OK(reg.loadUiJson("base_gothic", R"({
  "ui_themes": [{
    "id": "base_gothic:default",
    "panel_back_tex": "GAME_PANEL.TGA",
    "slot_tex": "GAME_SLOT.TGA",
    "selection_tex": "GAME_SEL.TGA",
    "font_normal": "FONT_OLD_10_WHITE.TGA",
    "accent_color": "#D4A440FF"
  }],
  "ui_screens": [
    {
      "id": "base_gothic:hud",
      "title": "Game HUD",
      "bounds": {"x": 0, "y": 0, "w": 800, "h": 600, "coord_mode": "logical_px"},
      "root": [
        {"id":"hp_bar","kind":"bar","bind":"hero.hp","rect":{"x":20,"y":560,"w":180,"h":20,"coord_mode":"logical_px"},"text":"HP"}
      ]
    },
    {
      "id": "base_gothic:temp_screen",
      "title": "Temp Screen",
      "root": [{"id":"t_lbl","kind":"text","text":"Temporary"}]
    }
  ]
})", err, /*allowOverride=*/true), err);

  CHECK(reg.findUiScreen("base_gothic:hud") != nullptr);
  CHECK(reg.findUiScreen("gothic:hud") == reg.findUiScreen("base_gothic:hud"));
  CHECK(reg.findUiTheme("base_gothic:default") != nullptr);
  CHECK(reg.findUiTheme("gothic:default") == reg.findUiTheme("base_gothic:default"));

  // Add-on mod can register its OWN screen + localized strings.
  CHECK_OK(reg.loadUiJson("loc_mod", R"({
  "ui_themes": [{
    "id": "loc_mod:custom_theme",
    "panel_back_tex": "CUSTOM_BACK.TGA",
    "font_normal": "FONT_OLD_10_WHITE.TGA"
  }],
  "ui_screens": [{
    "id": "loc_mod:custom_panel",
    "theme_id": "loc_mod:custom_theme",
    "title": "@strings:loc_mod:title",
    "root": [{"id":"lbl","kind":"text","text":"@strings:loc_mod:greeting"}]
  }]
})", err, false), err);

  CHECK_OK(reg.loadUiDataStringsJson("loc_mod", R"({
  "strings": [
    {
      "id": "loc_mod:title",
      "text": {"default": "Default Title", "ru": "Русский заголовок", "de": "Deutscher Titel"}
    },
    {
      "id": "loc_mod:greeting",
      "text": {"default": "Hello", "ru": "Привет"}
    }
  ]
})", err), err);

  // Pass 2: applyUiPatchesJson skips non-UI RPG domains cleanly, rejects missing explicit UI target.
  std::vector<std::string> warnings;
  CHECK_OK(reg.applyUiPatchesJson("mod_a", R"({
  "patches": [
    {"domain": "items", "target": "base_gothic:itmw_1h_sld_sword", "op": "merge", "field": "base_value", "value": 999},
    {"domain": "npcs",  "target": "base_gothic:vlk_413_bosper", "op": "merge", "field": "level", "value": 50}
  ]
})", warnings, err), err);
  CHECK(warnings.empty());

  CHECK(!reg.applyUiPatchesJson("mod_a", R"({
  "patches": [
    {"domain": "ui_screens", "target": "gothic:does_not_exist", "op": "merge", "field": "title", "value": "X"}
  ]
})", warnings, err));
  CHECK(!err.empty());
  err.clear();

  CHECK(!reg.applyUiPatchesJson("mod_a", R"({
  "patches": [
    {"domain": "ui_themes", "target": "gothic:missing_theme", "op": "merge", "field": "padding", "value": 12}
  ]
})", warnings, err));
  CHECK(!err.empty());
  err.clear();

  // Exercise set, merge, array_add, array_remove, disable, remove, and patchProvenance conflict tracking.
  CHECK(reg.applyUiPatchesJson("mod_a", R"({
  "patches": [
    {"domain": "ui_screens", "target": "gothic:hud", "op": "set", "field": "nodes.hp_bar.rect.x", "value": 48},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "merge", "set": {"title": "ModA HUD", "nodes.hp_bar.text": "@strings:loc_mod:greeting"}},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "array_add", "field": "root", "value": {"id":"extra_a","kind":"text","text":"Extra A"}},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "array_add", "field": "root", "value": {"id":"extra_b","kind":"text","text":"Extra B"}},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "array_remove", "field": "root", "value": "extra_b"},
    {"domain": "ui_themes",  "target": "base_gothic:default", "op": "merge", "set": {"padding": 14, "accent_color": "#112233FF"}},
    {"domain": "ui_screens", "target": "gothic:inventory", "op": "disable"},
    {"domain": "ui_screens", "target": "base_gothic:temp_screen", "op": "remove"}
  ]
})", warnings, err) && err.empty());

  // Mod B overwrites gothic:hud title -> triggers deterministic patchProvenance conflict!
  CHECK(reg.applyUiPatchesJson("mod_b", R"({
  "patches": [
    {"domain": "ui_screens", "target": "base_gothic:hud", "op": "set", "field": "title", "value": "ModB HUD"}
  ]
})", warnings, err) && err.empty());
  CHECK(!warnings.empty());
  CHECK(!reg.patchConflicts().empty());

  const auto* hud = reg.findUiScreen("gothic:hud");
  CHECK(hud != nullptr);
  if(hud != nullptr) {
    CHECK(hud->title == "ModB HUD");
    const auto* hp = ModUiRenderer::findNodeById(hud->root, "hp_bar");
    CHECK(hp != nullptr);
    if(hp != nullptr) {
      CHECK(int(hp->rect.x) == 48);
      CHECK(hp->text == "@strings:loc_mod:greeting");
      }
    CHECK(ModUiRenderer::findNodeById(hud->root, "extra_a") != nullptr);
    CHECK(ModUiRenderer::findNodeById(hud->root, "extra_b") == nullptr);
    }
  const auto* inv = reg.findUiScreen("gothic:inventory");
  CHECK(inv != nullptr && inv->disabled);
  CHECK(reg.findUiScreen("base_gothic:temp_screen") == nullptr);
  const auto* defT = reg.findUiTheme("gothic:default");
  CHECK(defT != nullptr && defT->padding == 14 && defT->accentColor.r == 0x11 && defT->accentColor.g == 0x22);

  // Freeze registry, then verify dynamic @strings:<id> locale lookup + post-freeze immutability.
  CHECK(reg.freeze(err) && err.empty());
  CHECK(reg.isFrozen());

  CHECK(ModUiRenderer::resolveLocalizedText("@strings:loc_mod:title", &reg, "ru") == "Русский заголовок");
  CHECK(ModUiRenderer::resolveLocalizedText("@strings:loc_mod:title", &reg, "de") == "Deutscher Titel");
  CHECK(ModUiRenderer::resolveLocalizedText("@strings:loc_mod:title", &reg, "fr") == "Default Title");
  CHECK(ModUiRenderer::resolveLocalizedText("@strings:loc_mod:greeting", &reg, "ru") == "Привет");
  CHECK(ModUiRenderer::resolveLocalizedText("@strings:loc_mod:greeting", &reg, "en") == "Hello");

  // Post-freeze mutation attempts must fail cleanly.
  CHECK(!reg.loadUiJson("late", R"({"ui_screens":[{"id":"late:s","root":[]}]})", err, false));
  CHECK(!err.empty());
  err.clear();
  CHECK(!reg.loadUiDataStringsJson("late", R"({"strings":[{"id":"late:str","text":"x"}]})", err));
  CHECK(!err.empty());
  err.clear();
  CHECK(!reg.applyUiPatchesJson("late", R"({"patches":[]})", warnings, err));
  CHECK(!err.empty());

  // P2 regression checks:
  //  - op:"set" on rect resets coordMode (no stale LogicalPx leak);
  //  - disjoint op:"merge" on root[0] (text vs label) produces 0 new patchConflicts();
  //  - applyUiScreenPath clamps alpha (0..255) & event_timer_ms (>= 0) and updates user_strings/user_floats.
  {
    modkit::ContentRegistry p2Reg;
    std::string p2Err;
    CHECK_OK(loadEngineCoreLayer0(repoRoot, p2Reg, p2Err), p2Err);
    CHECK_OK(p2Reg.loadUiJson("p2_mod", R"({
  "ui_screens": [{
    "id": "p2_mod:patch_target",
    "title": "P2 Target",
    "alpha": 128,
    "event_timer_ms": 50,
    "root": [{
      "id": "n0",
      "kind": "text",
      "text": "InitText",
      "label": "InitLabel",
      "rect": {"x": 100, "y": 120, "w": 300, "h": 40, "coord_mode": "logical_px"}
    }]
  }]
})", p2Err, false), p2Err);

    const auto* before = p2Reg.findUiScreen("p2_mod:patch_target");
    CHECK(before != nullptr && before->root.size() == 1u);
    if(before != nullptr && !before->root.empty())
      CHECK(before->root[0].rect.coordMode == modkit::UiCoordMode::LogicalPx);

    std::vector<std::string> p2Warn;
    CHECK_OK(p2Reg.applyUiPatchesJson("p2_writer_a", R"({
  "patches": [
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "nodes.n0.rect",
     "value": {"x": 0.1, "y": 0.2, "w": 0.5, "h": 0.1}},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "merge",
     "set": {"root[0]": {"text": "ModA Text"}}},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "alpha", "value": 999},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "event_timer_ms", "value": -500},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "nodes.n0.user_strings", "value": ["S0", "S1"]},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "nodes.n0.user_strings[2]", "value": "S2"},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "array_add", "field": "nodes.n0.user_strings", "value": "S3"},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "array_remove", "field": "nodes.n0.user_strings", "value": "S1"},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "nodes.n0.user_floats", "value": [1.5, 2.5]},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "nodes.n0.user_floats[2]", "value": 3.5},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "array_add", "field": "nodes.n0.user_floats", "value": 4.5},
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "array_remove", "field": "nodes.n0.user_floats", "value": 1}
  ]
})", p2Warn, p2Err), p2Err);
    CHECK(p2Warn.empty());
    CHECK(p2Reg.patchConflicts().empty());

    // Disjoint merge on root[0].label from a second mod must produce zero conflicts.
    CHECK_OK(p2Reg.applyUiPatchesJson("p2_writer_b", R"({
  "patches": [
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "merge",
     "set": {"root[0]": {"label": "ModB Label"}}}
  ]
})", p2Warn, p2Err), p2Err);
    CHECK(p2Warn.empty());
    CHECK(p2Reg.patchConflicts().empty());

    const auto* after = p2Reg.findUiScreen("p2_mod:patch_target");
    CHECK(after != nullptr);
    if(after != nullptr) {
      CHECK(after->alpha == 255);
      CHECK(after->eventTimerMs == 0);
      CHECK(after->root.size() == 1u);
      if(!after->root.empty()) {
        const auto& n0 = after->root[0];
        CHECK(n0.rect.hasRect);
        // op:"set" resets coordMode to Auto (no stale LogicalPx leak) and resolves as normalized.
        CHECK(n0.rect.coordMode == modkit::UiCoordMode::Auto);
        const auto nr = ModUiRenderer::resolveNodeRect(n0, 0, 0, 1000, 1000, 1.f);
        CHECK(nr.x == 100 && nr.y == 200 && nr.w == 500 && nr.h == 100);
        CHECK(n0.text == "ModA Text");
        CHECK(n0.label == "ModB Label");
        CHECK(n0.userStrings[0] == "S0");
        CHECK(n0.userStrings[1].empty());
        CHECK(n0.userStrings[2] == "S2");
        CHECK(n0.userStrings[3] == "S3");
        CHECK(n0.userFloats[0] == 1.5f);
        CHECK(n0.userFloats[1] == 0.f);
        CHECK(n0.userFloats[2] == 3.5f);
        CHECK(n0.userFloats[3] == 4.5f);
        }
      }

    // Also verify negative alpha clamps to 0.
    CHECK_OK(p2Reg.applyUiPatchesJson("p2_writer_c", R"({
  "patches": [
    {"domain": "ui_screens", "target": "p2_mod:patch_target", "op": "set", "field": "alpha", "value": -25}
  ]
})", p2Warn, p2Err), p2Err);
    CHECK(after != nullptr && after->alpha == 0);
    CHECK_OK(p2Reg.freeze(p2Err), p2Err);
  }

  // P1 InventoryMenu regression: patching gothic:default panel_back_tex and inv_player_grid.columns
  // (independently of inv_other_grid.columns) resolves cleanly via ContentRegistry + ModUiRenderer::resolveTheme.
  {
    modkit::ContentRegistry invReg;
    std::string invErr;
    CHECK_OK(loadEngineCoreLayer0(repoRoot, invReg, invErr), invErr);
    CHECK_OK(invReg.loadUiJson("base_gothic", R"({
  "ui_screens": [{
    "id": "base_gothic:inventory",
    "theme_id": "gothic:default",
    "title": "Inventory",
    "bounds": {"x": 0, "y": 0, "w": 1920, "h": 1080, "coord_mode": "logical_px"},
    "root": [
      {"id": "inv_other_grid", "kind": "item_grid", "grid_source": "other_inv", "bind": "inv.other",
       "visible_when": "inv.has_other", "columns": 5, "rect": {"x": 43, "y": 134, "w": 350, "h": 560, "coord_mode": "logical_px"}},
      {"id": "inv_player_grid", "kind": "item_grid", "grid_source": "player_inv", "bind": "inv.player",
       "visible_when": "inv.show_player", "columns": 5, "rect": {"x": 1527, "y": 134, "w": 350, "h": 560, "coord_mode": "logical_px"}}
    ]
  }]
})", invErr, true), invErr);

    std::vector<std::string> invWarn;
    CHECK_OK(invReg.applyUiPatchesJson("inv_patch_mod", R"({
  "patches": [
    {"domain": "ui_themes",  "target": "gothic:default",   "op": "set", "field": "panel_back_tex", "value": "PATCHED_DEFAULT_BACK.TGA"},
    {"domain": "ui_screens", "target": "gothic:inventory", "op": "set", "field": "nodes.inv_player_grid.columns", "value": 7},
    {"domain": "ui_screens", "target": "gothic:inventory", "op": "set", "field": "nodes.inv_other_grid.columns",  "value": 4}
  ]
})", invWarn, invErr), invErr);
    CHECK(invWarn.empty());
    CHECK_OK(invReg.freeze(invErr), invErr);

    const auto* invScr = invReg.findUiScreen("gothic:inventory");
    CHECK(invScr != nullptr);
    if(invScr != nullptr) {
      const auto* theme = ModUiRenderer::resolveTheme(&invReg, invScr->ownerMod, "inventory", invScr->themeId);
      CHECK(theme != nullptr && theme->id == "gothic:default");
      if(theme != nullptr)
        CHECK(theme->panelBackTex == "PATCHED_DEFAULT_BACK.TGA");
      const auto* pGrid = ModUiRenderer::findNodeById(invScr->root, "inv_player_grid");
      const auto* oGrid = ModUiRenderer::findNodeById(invScr->root, "inv_other_grid");
      CHECK(pGrid != nullptr && pGrid->columns == 7);
      CHECK(oGrid != nullptr && oGrid->columns == 4);
      }
  }

  std::cout << "PASS (c): Pass 1 aliases, Pass 2 patches + conflicts, applyUiPatchesJson, @strings locale & freeze\n";
  }

// Writes an in-temp zero-C++ restyle mod (ONLY mod.json + ui/*.json + patches/*.json + content/textures/*.png).
fs::path writeZeroCppRestyleMod(const fs::path& modsDir, bool isG2Mode) {
  const fs::path modDir = modsDir / "ui_restyle_mod";
  writeTextFile(modDir / "mod.json", R"({
  "id": "ui_restyle_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "data": ["data/strings.json"],
  "ui": ["ui/restyle_theme.json"],
  "patches": ["patches/restyle_ui.json"]
})");

  // Custom textures loaded via mod content/textures/*.png
  writeSolidPng(modDir / "content" / "textures" / "MOD_HUD_BAR.png",  220,  40,  40);
  writeSolidPng(modDir / "content" / "textures" / "MOD_INV_BACK.png",  24,  28,  36);
  writeSolidPng(modDir / "content" / "textures" / "MOD_INV_SLOT.png",  48,  52,  64);
  writeSolidPng(modDir / "content" / "textures" / "MOD_INV_SEL.png",  212, 164,  64);
  writeSolidPng(modDir / "content" / "textures" / "MOD_MENU_BACK.png", 18,  20,  26);

  // Localized strings via data/strings.json
  writeTextFile(modDir / "data" / "strings.json", R"({
  "strings": [
    {
      "id": "ui_restyle_mod:hud_badge_text",
      "text": {"default": "RESTYLED HUD", "ru": "ОБНОВЛЁННЫЙ HUD"}
    },
    {
      "id": "ui_restyle_mod:menu_title",
      "text": {"default": "RESTYLED MENU", "ru": "ОБНОВЛЁННОЕ МЕНЮ"}
    }
  ]
})");

  // Custom inventory & menu theme overrides via ui/*.json
  writeTextFile(modDir / "ui" / "restyle_theme.json", R"({
  "ui_themes": [
    {
      "id": "ui_restyle_mod:inv_theme",
      "panel_back_tex": "MOD_INV_BACK.PNG",
      "slot_tex": "MOD_INV_SLOT.PNG",
      "selection_tex": "MOD_INV_SEL.PNG",
      "font_normal": "FONT_OLD_20_WHITE.TGA",
      "accent_color": "#D4A440FF",
      "text_color": "#F5ECD8FF",
      "padding": 14,
      "gap": 6
    },
    {
      "id": "ui_restyle_mod:menu_theme",
      "panel_back_tex": "MOD_MENU_BACK.PNG",
      "font_normal": "FONT_OLD_20_WHITE.TGA",
      "font_highlight": "FONT_OLD_20_WHITE_HI.TGA",
      "accent_color": "#E08A2EFF",
      "text_color": "#FFF6E5FF",
      "padding": 18
    }
  ]
})");

  // Patch HUD, Inventory, Main Menu, Pause Menu using ZERO C++ changes!
  const std::string hudNodeId  = isG2Mode ? "hud_hp" : "hp_bar";
  const std::string manaNodeId = isG2Mode ? "hud_mana" : "mana_bar";
  const std::string invGridId  = isG2Mode ? "inv_player_grid" : "inv_slots";

  std::string patchJson = R"({"patches":[)";
  patchJson += R"({"domain":"ui_screens","target":"gothic:hud","op":"merge","set":{)";
  patchJson += R"("nodes.)" + hudNodeId + R"(.rect":{"coord_mode":"normalized","x":0.06,"y":0.84,"w":0.24,"h":0.03},)";
  patchJson += R"("nodes.)" + hudNodeId + R"(.texture":"MOD_HUD_BAR.PNG",)";
  patchJson += R"("nodes.)" + hudNodeId + R"(.label":"@strings:ui_restyle_mod:hud_badge_text",)";
  patchJson += R"("nodes.)" + manaNodeId + R"(.visible_when":"false")";
  patchJson += R"(}},)";
  patchJson += R"({"domain":"ui_screens","target":"gothic:hud","op":"array_add","field":"root","value":{)";
  patchJson += R"("id":"restyle_badge","kind":"text","text":"@strings:ui_restyle_mod:hud_badge_text",)";
  patchJson += R"("rect":{"coord_mode":"normalized","x":0.06,"y":0.80,"w":0.24,"h":0.03})";
  patchJson += R"(}},)";
  patchJson += R"({"domain":"ui_screens","target":"gothic:inventory","op":"merge","set":{)";
  patchJson += R"("theme_id":"ui_restyle_mod:inv_theme",)";
  patchJson += R"("back_tex":"MOD_INV_BACK.PNG",)";
  patchJson += R"("nodes.)" + invGridId + R"(.columns":7)";
  patchJson += R"(}},)";
  patchJson += R"({"domain":"ui_themes","target":"gothic:default","op":"merge","set":{)";
  patchJson += R"("panel_back_tex":"MOD_INV_BACK.PNG",)";
  patchJson += R"("slot_tex":"MOD_INV_SLOT.PNG",)";
  patchJson += R"("selection_tex":"MOD_INV_SEL.PNG")";
  patchJson += R"(}},)";
  const std::string mainTargetId = isG2Mode ? "gothic:main_menu" : "engine:standalone_menu";
  patchJson += R"({"domain":"ui_screens","target":")" + mainTargetId + R"(","op":"merge","set":{)";
  patchJson += R"("theme_id":"ui_restyle_mod:menu_theme",)";
  patchJson += R"("back_tex":"MOD_MENU_BACK.PNG",)";
  patchJson += R"("title":"@strings:ui_restyle_mod:menu_title")";
  patchJson += R"(}},)";
  patchJson += R"({"domain":"ui_screens","target":"gothic:pause_menu","op":"merge","set":{)";
  patchJson += R"("theme_id":"ui_restyle_mod:menu_theme",)";
  patchJson += R"("back_tex":"MOD_MENU_BACK.PNG",)";
  patchJson += R"("title":"@strings:ui_restyle_mod:menu_title")";
  patchJson += R"(}})";
  patchJson += R"(]})";

  writeTextFile(modDir / "patches" / "restyle_ui.json", patchJson);
  return modDir;
  }

void verifyRestyledUiRegistry(const modkit::ContentRegistry& reg, const fs::path& modDir,
                              bool isG2Mode, bool checkSystemScreens) {
  const std::string hudNodeId  = isG2Mode ? "hud_hp" : "hp_bar";
  const std::string manaNodeId = isG2Mode ? "hud_mana" : "mana_bar";
  const std::string invGridId  = isG2Mode ? "inv_player_grid" : "inv_slots";

  // Verify mod content textures exist and content/ dir is active.
  CHECK(fs::is_regular_file(modDir / "content" / "textures" / "MOD_INV_BACK.png"));
  CHECK(fs::is_regular_file(modDir / "content" / "textures" / "MOD_INV_SLOT.png"));
  CHECK(fs::is_regular_file(modDir / "content" / "textures" / "MOD_INV_SEL.png"));
  CHECK(fs::is_regular_file(modDir / "content" / "textures" / "MOD_MENU_BACK.png"));
  CHECK(containsContentDir(Resources::contentDirs(), modDir / "content"));

  // 1. HUD restyling: position/size/texture/label, visibility expression, added widget.
  const auto* hudScr = reg.findUiScreen("gothic:hud");
  CHECK(hudScr != nullptr);
  if(hudScr != nullptr) {
    const auto* hp = ModUiRenderer::findNodeById(hudScr->root, hudNodeId);
    CHECK(hp != nullptr);
    if(hp != nullptr) {
      CHECK(hp->texture == "MOD_HUD_BAR.PNG");
      CHECK(ModUiRenderer::resolveLocalizedText(hp->label, &reg, "ru") == "ОБНОВЛЁННЫЙ HUD");
      const auto r = ModUiRenderer::resolveNodeRect(*hp, 0, 0, 1000, 1000, 1.f);
      CHECK(r.x == 60 && r.y == 840 && r.w == 240 && r.h == 30);
      }
    const auto* mana = ModUiRenderer::findNodeById(hudScr->root, manaNodeId);
    CHECK(mana != nullptr && mana->visibleWhen == "false");
    const auto* badge = ModUiRenderer::findNodeById(hudScr->root, "restyle_badge");
    CHECK(badge != nullptr);
    if(badge != nullptr)
      CHECK(ModUiRenderer::resolveLocalizedText(badge->text, &reg, "default") == "RESTYLED HUD");
    }

  // 2. Inventory theme/skin/textures/columns restyling.
  const auto* invScr = reg.findUiScreen("gothic:inventory");
  CHECK(invScr != nullptr);
  if(invScr != nullptr) {
    CHECK(invScr->backTex == "MOD_INV_BACK.PNG");
    CHECK(invScr->themeId == "ui_restyle_mod:inv_theme");
    const auto* invTheme = ModUiRenderer::resolveTheme(&reg, invScr->ownerMod, "inventory", invScr->themeId);
    CHECK(invTheme != nullptr);
    if(invTheme != nullptr) {
      CHECK(invTheme->panelBackTex == "MOD_INV_BACK.PNG");
      CHECK(invTheme->slotTex == "MOD_INV_SLOT.PNG");
      CHECK(invTheme->selectionTex == "MOD_INV_SEL.PNG");
      CHECK(invTheme->fontNormal == "FONT_OLD_20_WHITE.TGA");
      }
    const auto* grid = ModUiRenderer::findNodeById(invScr->root, invGridId);
    CHECK(grid != nullptr && grid->columns == 7);
    const auto* otherGrid = ModUiRenderer::findNodeById(invScr->root, "inv_other_grid");
    CHECK(otherGrid != nullptr && otherGrid->columns == 5);
    const auto* defTheme = reg.findUiTheme("gothic:default");
    CHECK(defTheme != nullptr && defTheme->panelBackTex == "MOD_INV_BACK.PNG");
    const auto* resolvedDef = ModUiRenderer::resolveTheme(&reg, invScr->ownerMod, "inventory", "gothic:default");
    CHECK(resolvedDef != nullptr && resolvedDef->panelBackTex == "MOD_INV_BACK.PNG");
    }

  // 3. System menu background/skin/font restyling + SystemScreens resolution.
  const std::string mainTargetId = isG2Mode ? "gothic:main_menu" : "engine:standalone_menu";
  const auto* mainScr = reg.findUiScreen(mainTargetId);
  const auto* pauseScr = reg.findUiScreen("gothic:pause_menu");
  CHECK(mainScr != nullptr && pauseScr != nullptr);
  if(mainScr != nullptr) {
    CHECK(mainScr->backTex == "MOD_MENU_BACK.PNG");
    CHECK(mainScr->themeId == "ui_restyle_mod:menu_theme");
    const auto* mTheme = ModUiRenderer::resolveTheme(&reg, mainScr->ownerMod, "menu", mainScr->themeId);
    CHECK(mTheme != nullptr);
    if(mTheme != nullptr) {
      CHECK(mTheme->panelBackTex == "MOD_MENU_BACK.PNG");
      CHECK(mTheme->fontNormal == "FONT_OLD_20_WHITE.TGA");
      CHECK(mTheme->fontHighlight == "FONT_OLD_20_WHITE_HI.TGA");
      }
    CHECK(ModUiRenderer::resolveLocalizedText(mainScr->title, &reg, "ru") == "ОБНОВЛЁННОЕ МЕНЮ");
    }
  if(pauseScr != nullptr) {
    CHECK(pauseScr->backTex == "MOD_MENU_BACK.PNG");
    CHECK(pauseScr->themeId == "ui_restyle_mod:menu_theme");
    }

  if(checkSystemScreens) {
    const char* primaryMenu = isG2Mode ? "MENU_MAIN" : "MENU_PAUSE";
    CHECK(SystemScreens::hasScreen(primaryMenu));
    CHECK(SystemScreens::hasScreen("MENU_PAUSE"));
    const auto* ssMain = SystemScreens::findScreen(primaryMenu);
    const auto* ssPause = SystemScreens::findScreen("MENU_PAUSE");
    CHECK(ssMain != nullptr && ssMain->backTex == "MOD_MENU_BACK.PNG");
    CHECK(ssPause != nullptr && ssPause->backTex == "MOD_MENU_BACK.PNG");

    SystemScreens::State st;
    st.screenId = primaryMenu;
    SystemScreens::initItems(st);
    CHECK(!st.items.empty());

    // A row whose condition is false is neither shown nor chosen: the menu shows and runs rows by the same check.
    modkit::UiNode row;
    row.id    = "row";
    row.kind  = modkit::UiNodeKind::Text;
    row.flags = modkit::UiNodeFlag::Selectable;
    CHECK(SystemScreens::isVisibleNow(row) && SystemScreens::isSelectable(row));
    row.visibleWhen = "only_ingame";
    CHECK(!SystemScreens::isVisibleNow(row) && !SystemScreens::isSelectable(row));
    row.visibleWhen = "only_outgame";
    CHECK(SystemScreens::isVisibleNow(row) && SystemScreens::isSelectable(row));

    // The layouts of the main menu never lose anything of a mod: a screen they have no place for keeps its theme.
    auto screen = [](std::initializer_list<const char*> texts) { // "" is a row, the rest are texts of the screen
      SystemScreens::State ret;
      for(const std::string_view text:texts) {
        SystemScreens::Item it;
        it.name       = "item";
        it.node.id    = it.name;
        it.node.kind  = modkit::UiNodeKind::Text;
        it.node.text  = text.empty() ? "row" : std::string(text);
        it.node.flags = text.empty() ? modkit::UiNodeFlag::Selectable : 0;
        ret.items.push_back(std::move(it));
        }
      return ret;
      };
    CHECK(FrontMenu::placesAll(screen({"",""}),"column"));
    CHECK(!FrontMenu::placesAll(screen({"","","after the rows"}),"column"));
    CHECK(!FrontMenu::placesAll(screen({"over the rows","",""}),"column"));
    CHECK(FrontMenu::placesAll(screen({"title","",""}),"window"));
    CHECK(!FrontMenu::placesAll(screen({"","","after the rows"}),"window"));
    CHECK(!FrontMenu::placesAll(screen({"title","second","",""}),"window"));
    auto hidden = screen({"","","after the rows"});
    hidden.items.back().node.visibleWhen = "only_ingame";
    CHECK(FrontMenu::placesAll(hidden,"column"));

    // a value belongs to the row before it, and only a window shows values
    auto valued = screen({"",""});
    SystemScreens::Item value;
    value.name = value.node.id = "value";
    value.node.kind = modkit::UiNodeKind::ChoiceBox;
    valued.items.insert(valued.items.begin()+1,value);
    CHECK(!FrontMenu::placesAll(valued,"window")); // nobody's value
    valued.items[0].node.flags |= modkit::UiNodeFlag::Effects;
    CHECK(FrontMenu::placesAll(valued,"window"));
    CHECK(!FrontMenu::placesAll(valued,"column"));
    auto alone = screen({"",""});
    alone.items[1].node.kind = modkit::UiNodeKind::Slider; // chosen by itself, without a label
    CHECK(!FrontMenu::placesAll(alone,"window"));
    // the fields of a save have a place beside a list of saves only, and only the known ones
    auto field = screen({"","","12:00"});
    field.items[2].name = "MENUITEM_LOADSAVE_DATETIME_VALUE";
    CHECK(!FrontMenu::placesAll(field,"window"));
    modkit::UiSelectAction load;
    load.kind = modkit::UiSelectActionKind::SaveGameLoad;
    field.items[0].node.onSelectActions = {load};
    CHECK(FrontMenu::placesAll(field,"window"));
    field.items[2].name = "MENUITEM_LOADSAVE_HINT";
    CHECK(!FrontMenu::placesAll(field,"window"));

    KeyCodec    kc;
    Tempest::Widget dummyOwner;
    const char* layoutMenus[] = {
      primaryMenu,
      isG2Mode ? "MENU_PAUSE" : "MENU_OPTIONS"
    };
    for(const char* name : layoutMenus) {
      SystemScreens::State s;
      s.screenId = name;
      Tempest::Rect  sRect;
      Tempest::Point infoPos;
      SystemScreens::computeLayout(s, dummyOwner, 1280, 720, sRect, infoPos);
      CHECK(sRect.w > 0 && sRect.h > 0);
      }
    (void)kc;
    }
  }

// (d) Standalone Zero-C++ Mod Restyling + (e) ModHudOverlay::statusSummary() isolation check.
void testStandaloneRestyleAndHudOverlay(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path gameDir = tmpRoot / "standalone_game";
  fs::create_directories(gameDir / "content");
  writeTextFile(gameDir / "mod.json", R"({
  "id": "ui_standalone_demo",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "UI Contract Standalone Demo",
  "game": {
    "entry_world": "EMPTY.ZEN",
    "start_waypoint": "START"
  },
  "state_schema": 1
})");

  const fs::path modsDir = tmpRoot / "standalone_restyle_mods";
  const fs::path modDir  = writeZeroCppRestyleMod(modsDir, /*isG2Mode=*/false);
  const std::string gameStr = gameDir.string();
  const std::string modsStr = modsDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();

  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_GAME", nullptr);

  const char* argv[] = {
    "gothic-modkit-ui-contract",
    "--game", gameStr.c_str(),
    "--mods", modsStr.c_str(),
    "--engine-core", coreStr.c_str(),
    "-nomenu",
    "-nointro",
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  Resources res;
  Gothic gothic;
  CHECK(gothic.isStandaloneGame());
  gothic.refreshFrontendUi();

  const auto& reg = gothic.uiRegistry();
  verifyRestyledUiRegistry(reg, modDir, /*isG2Mode=*/false, /*checkSystemScreens=*/true);

  // (e) Verify ModHudOverlay::statusSummary() is NOT polluted by gothic:hud.
  ModHudOverlay hud;
  const std::string emptySummary = hud.statusSummary();
  CHECK(emptySummary == "count=0");
  CHECK(emptySummary.find("gothic:hud") == std::string::npos);

  modkit::HudWidgetSpec custom;
  custom.id       = "ui_restyle_mod:custom_stat";
  custom.ownerMod = "ui_restyle_mod";
  custom.title    = "Ready";
  custom.visible  = true;
  hud.setWidget(custom);
  const std::string oneSummary = hud.statusSummary();
  CHECK(oneSummary.find("count=1") != std::string::npos);
  CHECK(oneSummary.find("ui_restyle_mod:custom_stat") != std::string::npos);
  CHECK(oneSummary.find("gothic:hud") == std::string::npos);

  std::cout << "PASS (d/e): Standalone zero-C++ restyle mod + ModHudOverlay statusSummary isolation\n";
  }

// (f) & (d2) G2 base_gothic/ui/*.json canonical screens, zero MENU.DAT runtime dependency,
//            and zero-C++ restyle on live G2 GameSession (or ModHost base_gothic package).
void testG2BaseAndLiveSession(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  std::error_code ec;
  CHECK(fs::exists(g2Arg, ec));
  if(!fs::exists(g2Arg, ec))
    return;

  const bool isBasePackage = fs::is_regular_file(g2Arg / "mod.json", ec) &&
                             fs::is_directory(g2Arg / "ui", ec);
  if(isBasePackage) {
    // Verify no MENU.DAT is required in base_gothic package.
    CHECK(!fs::exists(g2Arg / "MENU.DAT", ec));
    CHECK(!fs::exists(g2Arg / "content" / "MENU.DAT", ec));

    // Verify canonical G2 base_gothic screens via ModHost::loadGamePackage + Layer-0 engine-core.
    const fs::path coreDir = repoRoot / "assets" / "engine-core";
    modkit::ContentRegistry baseReg;
    std::string err;
    CHECK(loadEngineCoreLayer0(repoRoot, baseReg, err) && err.empty());
    modkit::ModHost baseHost;
    std::vector<std::string> baseWarn;
    CHECK(baseHost.loadGamePackage(g2Arg, {}, baseReg, false, baseWarn, err) && err.empty());
    CHECK(baseHost.activeGameId() == "base_gothic");

    const char* canonicalScreens[] = {
      "gothic:main_menu",
      "gothic:pause_menu",
      "gothic:save_menu",
      "gothic:load_menu",
      "gothic:menu_options",
      "gothic:menu_opt_video",
      "gothic:menu_opt_audio",
      "gothic:menu_opt_controls",
      "gothic:menu_opt_game",
      "gothic:journal",
      "gothic:status",
      "gothic:hud",
      "gothic:inventory",
      "gothic:dialog",
      "gothic:document",
      "gothic:chapter",
    };
    for(const char* sid : canonicalScreens) {
      const auto* scr = baseReg.findUiScreen(sid);
      CHECK(scr != nullptr);
      if(scr != nullptr)
        CHECK(!scr->disabled && !scr->root.empty());
      }
    CHECK(baseReg.findUiTheme("gothic:default") != nullptr);
    (void)coreDir;
    std::cout << "PASS (f-pkg): base_gothic/ui/*.json canonical screens & zero MENU.DAT\n";
    }

  // Locate raw Gothic II install dir if available for full GameSession verification.
  fs::path gothicDir;
  if(!isBasePackage) {
    gothicDir = g2Arg;
    } else if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && envG2[0] != '\0') {
    gothicDir = envG2;
    } else if(fs::is_directory("/Volumes/DevSSD/Dev/games/Gothic II", ec)) {
    gothicDir = "/Volumes/DevSSD/Dev/games/Gothic II";
    }

  if(gothicDir.empty() || !fs::is_directory(gothicDir, ec)) {
    std::cout << "NOTE: Skipping live GameSession G2 boot (GOTHIC_DIR not found); package checks passed\n";
    return;
    }

  const fs::path modsDir = tmpRoot / "g2_restyle_mods";
  const fs::path modDir  = writeZeroCppRestyleMod(modsDir, /*isG2Mode=*/true);
  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = modsDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  const std::string baseStr = isBasePackage ? g2Arg.string() : std::string();

  if(!baseStr.empty()) {
    setEnvVar("OPENGOTHIC_BASE", baseStr.c_str());
    setEnvVar("OPENGOTHIC_BASE_STORE", "");
    } else {
    setEnvVar("OPENGOTHIC_BASE", nullptr);
    }
  setEnvVar("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());
  setEnvVar("OPENGOTHIC_CONTENT", "");

  const char* argv[] = {
    "gothic-modkit-ui-contract",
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

  GameMusic music;
  auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
  CHECK(session->world() != nullptr && session->player() != nullptr);

  const auto& sessReg = session->contentRegistry();
  const auto& sessHost = session->modHost();
  CHECK(sessHost.activeGameId() == "base_gothic");

  // Verify zero-C++ restyle on live G2 session + frontend UI registry!
  verifyRestyledUiRegistry(sessReg, modDir, /*isG2Mode=*/true, /*checkSystemScreens=*/true);

  const char* sysMenuNames[] = {
    "MENU_MAIN",
    "MENU_PAUSE",
    "MENU_SAVEGAME_SAVE",
    "MENU_SAVEGAME_LOAD",
    "MENU_OPTIONS",
    "MENU_OPT_VIDEO",
    "MENU_OPT_AUDIO",
    "MENU_OPT_CONTROLS",
    "MENU_OPT_GAME",
    "MENU_LOG",
    "MENU_STATUS",
  };
  for(const char* name : sysMenuNames)
    CHECK(SystemScreens::hasScreen(name));

  // Verify SystemScreens can initialize items and compute layout for G2 journal/options/save menus cleanly.
  {
    SystemScreens::State stOpt;
    stOpt.screenId = "MENU_OPTIONS";
    SystemScreens::initItems(stOpt);
    CHECK(!stOpt.items.empty());
  }
  {
    SystemScreens::State stLog;
    stLog.screenId = "MENU_LOG";
    stLog.diary    = true;
    SystemScreens::initItems(stLog);
    CHECK(!stLog.items.empty());

    Tempest::Widget dummyOwner;
    for(const char* name : {"MENU_MAIN", "MENU_PAUSE", "MENU_LOG"}) {
      SystemScreens::State s;
      s.screenId = name;
      s.diary    = (std::strcmp(name, "MENU_LOG") == 0);
      Tempest::Rect  sRect;
      Tempest::Point infoPos;
      SystemScreens::computeLayout(s, dummyOwner, 1280, 720, sRect, infoPos);
      CHECK(sRect.w > 0 && sRect.h > 0);
      }
  }

  std::cout << "PASS (d2/f-live): Live G2 GameSession + SystemScreens zero-C++ restyle & zero MENU.DAT dependency\n";
  }

// Computes exact KeyCodec::Back steps from a menu's initial selection to `targetItemId`.
int stepsToMenuItem(std::string_view menuName, std::string_view targetItemId) {
  SystemScreens::State st;
  st.screenId = SystemScreens::canonicalId(menuName);
  if(SystemScreens::findScreen(st.screenId) == nullptr)
    st.screenId = std::string(menuName);
  SystemScreens::initItems(st);
  const auto* scr = SystemScreens::findScreen(st.screenId);
  const int defSel = (scr != nullptr)
      ? (Gothic::inst().isInGameAndAlive() ? scr->defaultIngame : scr->defaultOutgame)
      : 0;
  SystemScreens::setSelection(st, defSel);
  if(st.curItem >= st.items.size())
    return -1;
  for(size_t step = 0; step < st.items.size(); ++step) {
    if(const auto* cur = SystemScreens::selectedItem(st)) {
      if(cur->name == targetItemId)
        return int(step);
      }
    SystemScreens::setSelection(st, int(st.curItem) + 1, +1);
    }
  return -1;
  }

// (h) P1 SystemHud visible_when / Disabled guard & P2 DocumentMenu/ChapterScreen disabled guard
//     (headless evaluation + live Painter/Widget rendering when GPU device is available).
void testHudVisibilityAndDisabledGuards(const fs::path& repoRoot, const fs::path& tmpRoot) {
  modkit::ContentRegistry reg;
  std::string err;
  CHECK_OK(loadEngineCoreLayer0(repoRoot, reg, err), err);

  std::vector<std::string> warnings;
  CHECK_OK(reg.applyUiPatchesJson("hud_vis_mod", R"({
  "patches": [
    {"domain": "ui_screens", "target": "gothic:hud", "op": "merge", "set": {
      "nodes.hp_bar.visible_when": "false",
      "nodes.mana_bar.flags": ["DISABLED"],
      "nodes.stamina_bar.visible_when": "false",
      "nodes.swim_bar.flags": ["DISABLED"],
      "nodes.hud_fps.visible_when": "false",
      "nodes.hud_clock.flags": ["DISABLED"]
    }},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "array_add", "field": "root", "value": {
      "id": "hud_diag_group",
      "kind": "vstack",
      "visible_when": "false",
      "children": [
        {"id": "nested_fps", "kind": "text", "bind": "gothic.fps", "visible_when": "gothic.show_fps"},
        {"id": "nested_clock", "kind": "text", "bind": "gothic.clock", "visible_when": "gothic.show_clock"}
      ]
    }},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "array_add", "field": "root", "value": {
      "id": "hud_diag_disabled",
      "kind": "vstack",
      "flags": ["DISABLED"],
      "children": [
        {"id": "nested_fps_dis", "kind": "text", "bind": "gothic.fps", "visible_when": "gothic.show_fps"},
        {"id": "nested_clock_dis", "kind": "text", "bind": "gothic.clock", "flags": ["DISABLED"]}
      ]
    }},
    {"domain": "ui_screens", "target": "gothic:document", "op": "disable"},
    {"domain": "ui_screens", "target": "gothic:chapter",  "op": "disable"}
  ]
})", warnings, err), err);
  CHECK(warnings.empty());
  CHECK_OK(reg.freeze(err), err);

  const auto* hudScr = reg.findUiScreen("gothic:hud");
  const auto* docScr = reg.findUiScreen("gothic:document");
  const auto* chapScr = reg.findUiScreen("gothic:chapter");
  CHECK(hudScr != nullptr);
  CHECK(docScr != nullptr && docScr->disabled);
  CHECK(chapScr != nullptr && chapScr->disabled);
  if(hudScr != nullptr) {
    const auto* hp   = ModUiRenderer::findNodeById(hudScr->root, "hp_bar");
    const auto* mana = ModUiRenderer::findNodeById(hudScr->root, "mana_bar");
    const auto* stam = ModUiRenderer::findNodeById(hudScr->root, "stamina_bar");
    const auto* swim = ModUiRenderer::findNodeById(hudScr->root, "swim_bar");
    const auto* grp  = ModUiRenderer::findNodeById(hudScr->root, "hud_diag_group");
    const auto* dGrp = ModUiRenderer::findNodeById(hudScr->root, "hud_diag_disabled");
    CHECK(hp != nullptr && hp->visibleWhen == "false");
    CHECK(mana != nullptr && (mana->flags & modkit::UiNodeFlag::Disabled) != 0);
    CHECK(stam != nullptr && stam->visibleWhen == "false");
    CHECK(swim != nullptr && (swim->flags & modkit::UiNodeFlag::Disabled) != 0);
    CHECK(grp != nullptr && grp->visibleWhen == "false" && grp->children.size() == 2u);
    CHECK(dGrp != nullptr && (dGrp->flags & modkit::UiNodeFlag::Disabled) != 0);
    }

  std::unique_ptr<Tempest::AbstractGraphicsApi> api;
  std::unique_ptr<Tempest::Device>              device;
  try {
#if defined(__APPLE__)
    api = std::make_unique<Tempest::MetalApi>(Tempest::ApiFlags::NoFlags);
#else
    api = std::make_unique<Tempest::VulkanApi>(Tempest::ApiFlags::NoFlags);
#endif
    device = std::make_unique<Tempest::Device>(*api);
    }
  catch(const std::exception& ex) {
    std::cout << "NOTE: Skipping live Painter HUD/Document/Chapter disabled guard check (no GPU device: "
              << ex.what() << ")\n";
    return;
    }

  const fs::path gameDir = tmpRoot / "hud_guard_game";
  fs::create_directories(gameDir / "content");
  writeTextFile(gameDir / "mod.json", R"({
  "id": "ui_hud_guard_demo",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "HUD & Disabled Guard Demo",
  "game": { "entry_world": "EMPTY.ZEN", "start_waypoint": "START" },
  "state_schema": 1
})");
  const fs::path modsDir = tmpRoot / "hud_guard_mods";
  writeTextFile(modsDir / "hud_guard_mod" / "mod.json", R"({
  "id": "hud_guard_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "patches": ["patches/hud_guard.json"]
})");
  writeTextFile(modsDir / "hud_guard_mod" / "patches" / "hud_guard.json", R"({
  "patches": [
    {"domain": "ui_screens", "target": "gothic:hud", "op": "merge", "set": {
      "nodes.hp_bar.visible_when": "false",
      "nodes.mana_bar.visible_when": "false",
      "nodes.stamina_bar.visible_when": "false",
      "nodes.swim_bar.visible_when": "false",
      "nodes.hud_fps.visible_when": "false",
      "nodes.hud_clock.visible_when": "false"
    }},
    {"domain": "ui_screens", "target": "gothic:hud", "op": "array_add", "field": "root", "value": {
      "id": "hud_diag_group",
      "kind": "vstack",
      "visible_when": "false",
      "children": [
        {"id": "nested_fps", "kind": "text", "bind": "gothic.fps", "visible_when": "gothic.show_fps"},
        {"id": "nested_clock", "kind": "text", "bind": "gothic.clock", "visible_when": "gothic.show_clock"}
      ]
    }},
    {"domain": "ui_screens", "target": "gothic:document", "op": "disable"},
    {"domain": "ui_screens", "target": "gothic:chapter",  "op": "disable"}
  ]
})");

  const std::string gameStr = gameDir.string();
  const std::string modsStr = modsDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", "");
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", "");
  setEnvVar("OPENGOTHIC_GAME", nullptr);

  const char* argv[] = {
    "gothic-modkit-ui-contract",
    "--game", gameStr.c_str(),
    "--mods", modsStr.c_str(),
    "--engine-core", coreStr.c_str(),
    "-nomenu",
    "-nointro",
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources   res(*device);
  Gothic      gothic;
  gothic.refreshFrontendUi();
  KeyCodec    keyCodec;

  const auto& liveReg = gothic.uiRegistry();
  const auto* liveHud = liveReg.findUiScreen("gothic:hud");
  CHECK(liveHud != nullptr);
  CHECK(liveReg.findUiScreen("gothic:document") != nullptr && liveReg.findUiScreen("gothic:document")->disabled);
  CHECK(liveReg.findUiScreen("gothic:chapter") != nullptr && liveReg.findUiScreen("gothic:chapter")->disabled);

  Tempest::VectorImage  img;
  Tempest::TextureAtlas ta(*device);
  Tempest::PaintEvent   pe(img, ta, 1280, 720);
  Tempest::Painter      p(pe);

  if(liveHud != nullptr) {
    std::vector<std::string> queriedBinds;
    ModUiRenderer::UiDataResolver resolver;
    resolver.getBool = [](std::string_view, bool& out) -> bool {
      out = true;
      return true;
      };
    resolver.getFloat = [&](std::string_view key, float& out) -> bool {
      queriedBinds.emplace_back(key);
      out = 0.5f;
      return true;
      };
    resolver.getString = [&](std::string_view key, std::string& out) -> bool {
      queriedBinds.emplace_back(key);
      out = "val";
      return true;
      };

    ModUiRenderer::PaintContext ctx{p};
    ctx.scale          = 1.f;
    ctx.registry       = &liveReg;
    ctx.theme          = ModUiRenderer::resolveTheme(&liveReg, liveHud->ownerMod, "hud", liveHud->themeId);
    ctx.locale         = ModUiRenderer::defaultLocale();
    ctx.resolver       = &resolver;
    ctx.inGameOverride = 1;

    for(const char* nid : {"hp_bar", "mana_bar", "stamina_bar", "swim_bar", "hud_diag_group"}) {
      const auto* node = ModUiRenderer::findNodeById(liveHud->root, nid);
      CHECK(node != nullptr && !ModUiRenderer::evaluateVisibleWhen(ctx, *node));
      }

    ModUiRenderer::paintScreen(ctx, *liveHud, 0, 0, 1280, 720);
    auto wasQueried = [&](std::string_view k) {
      return std::find(queriedBinds.begin(), queriedBinds.end(), k) != queriedBinds.end();
      };
    CHECK(!wasQueried("hero.hp"));
    CHECK(!wasQueried("hero.mana"));
    CHECK(!wasQueried("hero.stamina"));
    CHECK(!wasQueried("hero.dive"));
    CHECK(!wasQueried("gothic.fps"));
    CHECK(!wasQueried("gothic.clock"));
    }

  // Disabled DocumentMenu & ChapterScreen must paint safely via legacy fallback without crash.
  {
    struct PaintableDocumentMenu final : DocumentMenu {
      using DocumentMenu::DocumentMenu;
      void paintNow(Tempest::PaintEvent& e) { paintEvent(e); }
      };
    struct PaintableChapterScreen final : ChapterScreen {
      using ChapterScreen::ChapterScreen;
      void paintNow(Tempest::PaintEvent& e) { paintEvent(e); }
      };

    PaintableDocumentMenu doc(keyCodec);
    doc.resize(1280, 720);
    DocumentMenu::Show docShow;
    DocumentMenu::Page pg;
    pg.text = "Disabled document screen check";
    docShow.pages.push_back(std::move(pg));
    doc.show(docShow);
    CHECK(doc.isActive());
    {
      Tempest::PaintEvent docPe(img, ta, 1280, 720);
      doc.paintNow(docPe);
    }
    doc.close();
    CHECK(!doc.isActive());

    PaintableChapterScreen chap;
    chap.resize(1280, 720);
    ChapterScreen::Show cs;
    cs.title    = "Chapter 1";
    cs.subtitle = "Disabled chapter screen check";
    chap.show(cs);
    CHECK(chap.isActive());
    {
      Tempest::PaintEvent chapPe(img, ta, 1280, 720);
      chap.paintNow(chapPe);
    }
  }

  std::cout << "PASS (h): SystemHud visible_when / Disabled evaluation & DocumentMenu/ChapterScreen disabled guard\n";
  }

struct CountingPaintDevice final : Tempest::PaintDevice {
  size_t pointsAdded  = 0;
  size_t stateChanges = 0;

  void   clear() override {}
  void   addPoint(const Point&) override { ++pointsAdded; }
  void   commitPoints() override {}
  void   beginPaint(bool, uint32_t, uint32_t) override {}
  void   endPaint() override {}
  size_t pushState() override { return 0; }
  void   popState(size_t) override {}
  void   setState(const TexPtr&, const Tempest::Color&, Tempest::TextureFormat, Tempest::ClampMode) override { ++stateChanges; }
  void   setState(const Tempest::Sprite&, const Tempest::Color&) override { ++stateChanges; }
  void   setTopology(Tempest::Topology) override {}
  void   setBlend(const Blend) override {}
  };

struct PaintableDialogMenu final : DialogMenu {
  using DialogMenu::DialogMenu;
  void paintNow(Tempest::PaintEvent& e) { paintEvent(e); }
  void mouseDownNow(Tempest::MouseEvent& e) { mouseDownEvent(e); }
  };

// Exercises DialogMenu::paintEvent on live Xardas dialog and returns rendered vertex counts
// for subtitle phase and choice-menu phase.
void measureDialogRenderPoints(Tempest::Device& device, KeyCodec& keyCodec,
                               size_t& outSubPoints, size_t& outChoicePoints) {
  outSubPoints    = 0;
  outChoicePoints = 0;
  auto* world = Gothic::inst().world();
  auto* pl    = Gothic::inst().player();
  if(world == nullptr || pl == nullptr)
    return;

  Settings::setI("GAME", "subTitles", 1);
  Settings::setI("GAME", "subTitlesPlayer", 1);

  const size_t xardasIdx = world->rules().findSymbolIndex("NONE_100_XARDAS");
  Npc* xardas = (xardasIdx != size_t(-1)) ? world->findNpcByInstance(xardasIdx) : nullptr;
  CHECK(xardas != nullptr);
  if(xardas == nullptr)
    return;

  InventoryMenu       invMenu(keyCodec);
  PaintableDialogMenu dlgMenu(invMenu);
  dlgMenu.resize(1280, 720);

  Gothic::inst().onDialogPipe.bind(&dlgMenu, &DialogMenu::openPipe);
  Gothic::inst().isNpcInDialogFn = std::bind(&DialogMenu::isNpcInDialog, &dlgMenu, std::placeholders::_1);

  xardas->startDialog(*pl);
  Tempest::TextureAtlas ta(device);
  for(int step = 0; step < 30; ++step) {
    world->tick(50);
    dlgMenu.tick(250);
    CountingPaintDevice cpd;
    Tempest::PaintEvent pe(cpd, ta, 1280, 720);
    dlgMenu.paintNow(pe);
    outSubPoints = std::max(outSubPoints, cpd.pointsAdded);
    if(outSubPoints > 0 && dlgMenu.entries().empty())
      break;
    }

  // Skip through greeting lines until dialog choices become active.
  Tempest::MouseEvent rclick(10, 10, Tempest::Event::ButtonRight, Tempest::Event::M_NoModifier,
                             0, 0, Tempest::Event::MouseDown);
  for(int step = 0; step < 40 && dlgMenu.entries().empty(); ++step) {
    dlgMenu.mouseDownNow(rclick);
    world->tick(50);
    dlgMenu.tick(50);
    }
  dlgMenu.tick(250);
  CHECK(!dlgMenu.entries().empty());

  {
    CountingPaintDevice cpd;
    Tempest::PaintEvent pe(cpd, ta, 1280, 720);
    dlgMenu.paintNow(pe);
    outChoicePoints = cpd.pointsAdded;
  }

  dlgMenu.clear();
  Gothic::inst().onDialogPipe.ubind(&dlgMenu, &DialogMenu::openPipe);
  Gothic::inst().isNpcInDialogFn = [](const Npc*) { return false; };
  }

// (g) Regression test for P0 0x0 GameMenu / MenuRoot::setMenu visibility bug
//     and P0 GameMenu::onKeyboard / onMouseDown UAF after popMenu() / closeAll().
void testMenuRootAndGameMenuSizing(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  std::unique_ptr<Tempest::AbstractGraphicsApi> api;
  std::unique_ptr<Tempest::Device>              device;
  try {
#if defined(__APPLE__)
    api = std::make_unique<Tempest::MetalApi>(Tempest::ApiFlags::NoFlags);
#else
    api = std::make_unique<Tempest::VulkanApi>(Tempest::ApiFlags::NoFlags);
#endif
    device = std::make_unique<Tempest::Device>(*api);
    }
  catch(const std::exception& ex) {
    std::cout << "NOTE: Skipping live MenuRoot/GameMenu widget sizing check (no GPU device: " << ex.what() << ")\n";
    return;
    }

  const bool isG2 = !g2Arg.empty();
  std::error_code ec;
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();

  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", "");
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", "");
  setEnvVar("OPENGOTHIC_GAME", nullptr);

  std::vector<std::string> argStorage;
  if(isG2) {
    const bool isBasePackage = fs::is_regular_file(g2Arg / "mod.json", ec) &&
                               fs::is_directory(g2Arg / "ui", ec);
    fs::path gothicDir;
    if(!isBasePackage)
      gothicDir = g2Arg;
    else if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && envG2[0] != '\0')
      gothicDir = envG2;
    else if(fs::is_directory("/Volumes/DevSSD/Dev/games/Gothic II", ec))
      gothicDir = "/Volumes/DevSSD/Dev/games/Gothic II";

    if(gothicDir.empty() || !fs::is_directory(gothicDir, ec)) {
      std::cout << "NOTE: Skipping G2 MenuRoot/GameMenu sizing check (GOTHIC_DIR not found)\n";
      return;
      }
    if(isBasePackage)
      setEnvVar("OPENGOTHIC_BASE", g2Arg.string().c_str());

    argStorage = {
      "gothic-modkit-ui-contract",
      "-g", gothicDir.string(),
      "--engine-core", coreStr,
      "-nointro",
    };
    } else {
    const fs::path gameDir = tmpRoot / "standalone_menu_sizing_game";
    fs::create_directories(gameDir / "content");
    writeTextFile(gameDir / "mod.json", R"({
  "id": "ui_sizing_demo",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "UI Sizing Demo",
  "game": {
    "entry_world": "EMPTY.ZEN",
    "start_waypoint": "START"
  },
  "state_schema": 1
})");
    argStorage = {
      "gothic-modkit-ui-contract",
      "--game", gameDir.string(),
      "--engine-core", coreStr,
      "-nointro",
    };
    }

  std::vector<const char*> argv;
  argv.reserve(argStorage.size());
  for(const auto& s : argStorage)
    argv.push_back(s.c_str());

  CommandLine cmd(int(argv.size()), argv.data());
  Resources   res(*device);
  Shaders     shaders;
  if(isG2)
    shaders.waitCompiler();
  Gothic      gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();
  KeyCodec    keyCodec;
  GameMusic   music;

  // Case 1: Boot order (setMenu before MenuRoot receives its initial resize).
  {
    MenuRoot root(keyCodec);
    if(isG2)
      root.setMainMenu();
    else
      root.setMenu("MENU_PAUSE", KeyCodec::Escape);
    root.resize(1280, 720);
    CHECK(root.isActive());
    CHECK(root.widgetsCount() == 1u);
    if(root.widgetsCount() == 1u)
      CHECK(root.widget(0).w() > 0 && root.widget(0).h() > 0);
  }

  // Case 2: Pre-sized MenuRoot (in-game / post-layout) with direct GameMenu construction and setMenu(...).
  {
    MenuRoot root(keyCodec);
    root.resize(1280, 720);

    std::vector<const char*> menus = isG2
        ? std::vector<const char*>{"MENU_MAIN", "MENU_PAUSE", "MENU_LOG"}
        : std::vector<const char*>{"MENU_PAUSE", "MENU_OPTIONS"};

    for(const char* name : menus) {
      auto* gm = new GameMenu(root, keyCodec, name, KeyCodec::Escape);
      CHECK(gm->w() > 0 && gm->h() > 0);
      root.setMenu(gm);
      CHECK(root.isActive());
      CHECK(root.widgetsCount() == 1u);
      if(root.widgetsCount() == 1u) {
        CHECK(&root.widget(0) == gm);
        CHECK(root.widget(0).w() > 0 && root.widget(0).h() > 0);
        }

      root.setMenu(name, KeyCodec::Escape);
      CHECK(root.isActive());
      CHECK(root.widgetsCount() == 1u);
      if(root.widgetsCount() == 1u)
        CHECK(root.widget(0).w() > 0 && root.widget(0).h() > 0);
      }
  }

  // Case 3: P0 UAF regression — MenuRoot push MENU_OPTIONS -> Escape / onKeyboard BACK / onMouseDown BACK
  //         and MENU_PAUSE -> onKeyboard CLOSE must pop/close cleanly without UAF on GameMenu::update().
  {
    MenuRoot root(keyCodec);
    root.resize(1280, 720);
    const char* baseMenu = isG2 ? "MENU_MAIN" : "MENU_PAUSE";
    root.setMenu(baseMenu, KeyCodec::Escape);
    CHECK(root.isActive() && root.widgetsCount() == 1u);
    if(root.widgetsCount() == 1u) {
      Tempest::Widget* mainPtr = &root.widget(0);

    // 3a) Escape on MENU_OPTIONS pops back to MENU_MAIN.
    {
      auto* opt = new GameMenu(root, keyCodec, "MENU_OPTIONS", KeyCodec::Escape);
      root.pushMenu(opt);
      CHECK(root.isActive() && root.widgetsCount() == 1u && &root.widget(0) == opt);
      Tempest::KeyEvent esc(Tempest::Event::K_ESCAPE, Tempest::Event::M_NoModifier, Tempest::Event::KeyDown);
      root.keyDownEvent(esc);
      CHECK(root.isActive() && root.widgetsCount() == 1u && &root.widget(0) == mainPtr);
    }

    // 3b) onKeyboard(ActionGeneric) on MENUITEM_OPT_BACK deletes opt via popMenu() cleanly without UAF.
    {
      const int steps = stepsToMenuItem("MENU_OPTIONS", "MENUITEM_OPT_BACK");
      CHECK(steps >= 0);
      auto* opt = new GameMenu(root, keyCodec, "MENU_OPTIONS", KeyCodec::Escape);
      root.pushMenu(opt);
      CHECK(root.widgetsCount() == 1u && &root.widget(0) == opt);
      for(int i = 0; i < steps; ++i)
        opt->onKeyboard(KeyCodec::Back);
      opt->onKeyboard(KeyCodec::ActionGeneric);
      CHECK(root.isActive() && root.widgetsCount() == 1u && &root.widget(0) == mainPtr);
    }

    // 3c) onMouseDown on MENUITEM_OPT_BACK deletes opt via popMenu() cleanly without UAF.
    {
      const int steps = stepsToMenuItem("MENU_OPTIONS", "MENUITEM_OPT_BACK");
      CHECK(steps >= 0);
      auto* opt = new GameMenu(root, keyCodec, "MENU_OPTIONS", KeyCodec::Escape);
      root.pushMenu(opt);
      CHECK(root.widgetsCount() == 1u && &root.widget(0) == opt);
      for(int i = 0; i < steps; ++i)
        opt->onKeyboard(KeyCodec::Back);
      Tempest::MouseEvent click(10, 10, Tempest::Event::ButtonLeft, Tempest::Event::M_NoModifier,
                                0, 0, Tempest::Event::MouseDown);
      opt->onMouseDown(click);
      CHECK(root.isActive() && root.widgetsCount() == 1u && &root.widget(0) == mainPtr);
    }

    // 3d) onKeyboard(ActionGeneric) on MENUITEM_PAUSE_RESUME (CLOSE) triggers closeAll() cleanly without UAF.
    {
      const int steps = stepsToMenuItem("MENU_PAUSE", "MENUITEM_PAUSE_RESUME");
      CHECK(steps >= 0);
      auto* pauseM = new GameMenu(root, keyCodec, "MENU_PAUSE", KeyCodec::Escape);
      root.pushMenu(pauseM);
      CHECK(root.widgetsCount() == 1u && &root.widget(0) == pauseM);
      for(int i = 0; i < steps; ++i)
        pauseM->onKeyboard(KeyCodec::Back);
      pauseM->onKeyboard(KeyCodec::ActionGeneric);
    }
    }
  }

  // Case 4 (G2 live GameSession): exercise live SystemHud::paint + in-game closeAll() widget destruction inside onKeyboard().
  if(isG2) {
    gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
    CHECK(gothic.isInGame() && gothic.world() != nullptr && gothic.camera() != nullptr);

    {
      Tempest::VectorImage  img;
      Tempest::TextureAtlas ta(*device);
      Tempest::PaintEvent   pe(img, ta, 1280, 720);
      Tempest::Painter      p(pe);
      SystemHud             sysHud;
      InventoryMenu         invMenu(keyCodec);
      DialogMenu            dlgMenu(invMenu);
      PlayerControl         pc(dlgMenu, invMenu);
      Tempest::Widget       hudOwner;
      hudOwner.resize(1280, 720);
      sysHud.paint(p, hudOwner, 1280, 720, pc, dlgMenu, false, 60.0);
    }

    // Live DialogMenu::paintEvent with normal gothic:dialog must emit vertices for both subtitle & choice phases.
    {
      size_t subPts = 0, choicePts = 0;
      measureDialogRenderPoints(*device, keyCodec, subPts, choicePts);
      CHECK(subPts > 0u);
      CHECK(choicePts > 0u);
    }

    {
      MenuRoot inGameRoot(keyCodec);
      inGameRoot.resize(1280, 720);
      auto* pauseM = new GameMenu(inGameRoot, keyCodec, "MENU_PAUSE", KeyCodec::Escape);
      inGameRoot.setMenu(pauseM);
      CHECK(inGameRoot.isActive() && inGameRoot.widgetsCount() == 1u);
      const int steps = stepsToMenuItem("MENU_PAUSE", "MENUITEM_PAUSE_RESUME");
      CHECK(steps >= 0);
      for(int i = 0; i < steps; ++i)
        pauseM->onKeyboard(KeyCodec::Back);
      // In-game CLOSE destroys pauseM via closeAll() + removeAllWidgets(); must NOT UAF in GameMenu::onKeyboard!
      pauseM->onKeyboard(KeyCodec::ActionGeneric);
      CHECK(!inGameRoot.isActive() && inGameRoot.widgetsCount() == 0u);
    }

    gothic.clearGame();
  }

  std::cout << "PASS (g): MenuRoot::setMenu, GameMenu non-zero sizing & popMenu/closeAll UAF safety ("
            << (isG2 ? "G2" : "standalone") << ")\n";
  }

// (i) Codex Review Round 1 P2 regressions:
//     1. Nested controls inside vstack/card in gothic:pause_menu (flattened by collectScreenItems,
//        painted via syncNodeFromItems, selectable & activatable via GameMenu::onKeyboard/onMouseDown).
//     2. ModPanelMenu pre-game Gothic::uiRegistry() theme & @strings resolution when world == nullptr,
//        plus ModHost::loadFromDirectory honoring external CommandLine --engine-core dir.
//     3. SystemScreens live draft editingInputText / textOverride & restore on cancellation.
void testCodexRound1Regressions(const fs::path& repoRoot, const fs::path& tmpRoot) {
  // Part 1: ModHost::loadFromDirectory honors explicit CommandLine --engine-core outside repo root.
  {
    const fs::path extCore = tmpRoot / "external_engine_core";
    const fs::path extMods = tmpRoot / "external_core_mods";
    writeTextFile(extMods / "dummy_ext_mod" / "mod.json", R"({
  "id": "dummy_ext_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0"
})");
    writeTextFile(extCore / "fonts" / "engine_font.json", "{}\n");
    writeTextFile(extCore / "mod.json", R"({
  "id": "engine",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "ui": ["ui/themes.json", "ui/sentinel.json"]
})");
    writeTextFile(extCore / "ui" / "themes.json", R"({
  "ui_themes": [{
    "id": "gothic:default",
    "panel_back_tex": "MENU_INGAME.TGA",
    "font_normal": "engine_font.json"
  }]
})");
    writeTextFile(extCore / "ui" / "sentinel.json", R"({
  "ui_screens": [{
    "id": "engine:external_core_sentinel",
    "title": "External Core Sentinel",
    "root": [{"id": "sentinel_txt", "kind": "text", "text": "External Engine Core Active"}]
  }]
})");

    const std::string extCoreStr = extCore.string();
    const std::string extModsStr = extMods.string();
    setEnvVar("OPENGOTHIC_MODS", nullptr);
    setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
    setEnvVar("OPENGOTHIC_CONTENT", "");
    setEnvVar("OPENGOTHIC_BASE", nullptr);
    setEnvVar("OPENGOTHIC_BASE_STORE", "");
    setEnvVar("OPENGOTHIC_GAME", nullptr);

    const char* extArgv[] = {
      "gothic-modkit-ui-contract",
      "--engine-core", extCoreStr.c_str(),
      "--mods", extModsStr.c_str(),
      "-nomenu",
      "-nointro",
    };
    CommandLine cmd(int(sizeof(extArgv) / sizeof(extArgv[0])), extArgv);
    CHECK(cmd.engineCoreDir() == extCoreStr);

    modkit::ModHost host;
    modkit::ContentRegistry reg;
    std::vector<std::string> warn;
    std::string err;
    CHECK_OK(host.loadFromDirectory(extMods, reg, warn, err), err);
    CHECK(reg.findUiScreen("engine:external_core_sentinel") != nullptr);
  }

  std::unique_ptr<Tempest::AbstractGraphicsApi> api;
  std::unique_ptr<Tempest::Device>              device;
  try {
#if defined(__APPLE__)
    api = std::make_unique<Tempest::MetalApi>(Tempest::ApiFlags::NoFlags);
#else
    api = std::make_unique<Tempest::VulkanApi>(Tempest::ApiFlags::NoFlags);
#endif
    device = std::make_unique<Tempest::Device>(*api);
    }
  catch(const std::exception& ex) {
    std::cout << "NOTE: Skipping live Codex R1 widget/Painter checks (no GPU device: " << ex.what() << ")\n";
    return;
    }

  const fs::path gameDir = tmpRoot / "codex_r1_game";
  fs::create_directories(gameDir / "content");
  writeTextFile(gameDir / "mod.json", R"({
  "id": "codex_r1_demo",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Codex R1 Demo",
  "game": { "entry_world": "EMPTY.ZEN", "start_waypoint": "START" },
  "state_schema": 1
})");

  const fs::path modsDir = tmpRoot / "codex_r1_mods";
  writeSolidPng(modsDir / "codex_r1_mod" / "content" / "textures" / "CUSTOM_PANEL.png", 32, 36, 44);
  writeTextFile(modsDir / "codex_r1_mod" / "mod.json", R"({
  "id": "codex_r1_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "data": ["data/strings.json"],
  "ui": ["ui/r1_theme.json"],
  "patches": ["patches/r1_patches.json"]
})");
  writeTextFile(modsDir / "codex_r1_mod" / "data" / "strings.json", R"({
  "strings": [{
    "id": "codex_r1_mod:menu_title",
    "text": {"default": "PREGAME THEME TITLE", "ru": "ПРЕДИГРОВОЕ МЕНЮ"}
  }]
})");
  writeTextFile(modsDir / "codex_r1_mod" / "ui" / "r1_theme.json", R"({
  "ui_themes": [{
    "id": "codex_r1_mod:panel_theme",
    "panel_back_tex": "CUSTOM_PANEL.PNG",
    "font_normal": "FONT_OLD_20_WHITE.TGA",
    "font_highlight": "FONT_OLD_20_WHITE_HI.TGA",
    "padding": 16
  }]
})");
  writeTextFile(modsDir / "codex_r1_mod" / "patches" / "r1_patches.json", R"({
  "patches": [
    {"domain": "ui_screens", "target": "engine:standalone_menu", "op": "merge", "set": {
      "theme_id": "codex_r1_mod:panel_theme",
      "title": "@strings:codex_r1_mod:menu_title",
      "nodes.engine:new_game.label": "@strings:codex_r1_mod:menu_title"
    }},
    {"domain": "ui_screens", "target": "gothic:pause_menu", "op": "array_add", "field": "root", "value": {
      "id": "nested_card",
      "kind": "card",
      "title": "Nested Group",
      "rect": {"x": 800, "y": 5600, "w": 6591, "h": 2200, "coord_mode": "gothic_8192"},
      "children": [{
        "id": "nested_col",
        "kind": "vstack",
        "gap": 6,
        "children": [
          {"id": "nested_opt_slider", "kind": "slider", "label": "Nested Vol",
           "min_val": 0.0, "max_val": 1.0, "step": 0.05,
           "on_change": "SOUND", "on_chg_action": "sfxVolume"},
          {"id": "nested_back_btn", "kind": "button", "label": "Nested Back",
           "on_select_actions": [{"type": "BACK", "arg": ""}]},
          {"id": "save_slot_input", "kind": "input", "label": "Save Name",
           "bind": "save.slot_0", "value": "OldSave"}
        ]
      }]
    }}
  ]
})");

  const std::string gameStr = gameDir.string();
  const std::string modsStr = modsDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", "");
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", "");
  setEnvVar("OPENGOTHIC_GAME", nullptr);

  const char* argv[] = {
    "gothic-modkit-ui-contract",
    "--game", gameStr.c_str(),
    "--mods", modsStr.c_str(),
    "--engine-core", coreStr.c_str(),
    "-nomenu",
    "-nointro",
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources   res(*device);
  Shaders     shaders;
  Gothic      gothic;
  gothic.setupGlobalScripts();
  gothic.refreshFrontendUi();
  KeyCodec    keyCodec;
  GameMusic   music;

  Tempest::VectorImage  img;
  Tempest::TextureAtlas ta(*device);

  // Part 2: ModPanelMenu pre-game Gothic::uiRegistry() theme & @strings resolution (world == nullptr).
  {
    CHECK(gothic.world() == nullptr);
    struct PaintableModPanelMenu final : ModPanelMenu {
      using ModPanelMenu::ModPanelMenu;
      void paintNow(Tempest::PaintEvent& e) { paintEvent(e); }
      };

    PaintableModPanelMenu panel(keyCodec);
    panel.resize(1280, 720);
    StandaloneMenu::show(panel, false);
    CHECK(panel.isActive());
    CHECK(panel.activePanelId() == "engine:standalone_menu");
    {
      Tempest::PaintEvent pe(img, ta, 1280, 720);
      panel.paintNow(pe);
    }

    const auto& reg = gothic.uiRegistry();
    const auto* preTheme = ModUiRenderer::resolveTheme(&reg, "engine", "panel", "codex_r1_mod:panel_theme");
    CHECK(preTheme != nullptr && preTheme->panelBackTex == "CUSTOM_PANEL.PNG");
    CHECK(ModUiRenderer::resolveLocalizedText("@strings:codex_r1_mod:menu_title", &reg, "ru") == "ПРЕДИГРОВОЕ МЕНЮ");
    panel.close();
    CHECK(!panel.isActive());
  }

  // Part 3: Nested controls inside card/vstack in gothic:pause_menu + SystemScreens SavNameDialog live draft.
  {
    SystemScreens::State st;
    st.screenId = "MENU_PAUSE";
    SystemScreens::initItems(st);

    bool foundNestedSlider = false;
    bool foundNestedBtn    = false;
    SystemScreens::Item* inputItem = nullptr;
    for(auto& it : st.items) {
      if(it.name == "nested_opt_slider") {
        foundNestedSlider = true;
        CHECK(it.isNestedChild);
        CHECK((it.node.flags & modkit::UiNodeFlag::Selectable) != 0);
        } else if(it.name == "nested_back_btn") {
        foundNestedBtn = true;
        CHECK(it.isNestedChild);
        CHECK((it.node.flags & modkit::UiNodeFlag::Selectable) != 0);
        } else if(it.name == "save_slot_input") {
        inputItem = &it;
        CHECK(it.isNestedChild);
        CHECK((it.node.flags & modkit::UiNodeFlag::Selectable) != 0);
        }
      }
    CHECK(foundNestedSlider && foundNestedBtn && inputItem != nullptr);

    MenuRoot root(keyCodec);
    root.resize(1280, 720);
    Tempest::Widget dummyWidget;
    dummyWidget.resize(1280, 720);

    // Verify SystemScreens::paint populates paintedHits for nested controls + live SavNameDialog editingInputText.
    if(inputItem != nullptr) {
      st.ctrlInput = inputItem;
      inputItem->textOverride    = "LiveDraftName";
      inputItem->hasTextOverride = true;
      {
        Tempest::PaintEvent pe(img, ta, 1280, 720);
        Tempest::Painter p(pe);
        SystemScreens::paint(st, p, dummyWidget, root, 1280, 720, nullptr, nullptr);
      }

      bool hitBtn   = false;
      bool hitInput = false;
      ModUiRenderer::ControlHit btnHit{};
      for(const auto& h : st.paintedHits) {
        if(h.id == "nested_back_btn") {
          hitBtn = true;
          btnHit = h;
          } else if(h.id == "save_slot_input") {
          hitInput = true;
          CHECK(h.textVal == "LiveDraftName");
          }
        }
      CHECK(hitBtn && hitInput);

      // Escape cancellation restores previous textOverride cleanly.
      inputItem->textOverride = "OldSave";
      st.ctrlInput = nullptr;
      {
        Tempest::PaintEvent pe(img, ta, 1280, 720);
        Tempest::Painter p(pe);
        SystemScreens::paint(st, p, dummyWidget, root, 1280, 720, nullptr, nullptr);
      }
      bool restoredInput = false;
      for(const auto& h : st.paintedHits) {
        if(h.id == "save_slot_input") {
          restoredInput = true;
          CHECK(h.textVal == "OldSave");
          }
        }
      CHECK(restoredInput);

      // Live MenuRoot + GameMenu: navigate via keyboard to nested_back_btn and activate via onKeyboard + onMouseDown.
      struct PaintableGameMenu final : GameMenu {
        using GameMenu::GameMenu;
        void paintNow(Tempest::PaintEvent& e) { paintEvent(e); }
        };

      root.setMenu("MENU_OPTIONS", KeyCodec::Escape);
      CHECK(root.isActive() && root.widgetsCount() == 1u);
      Tempest::Widget* optPtr = &root.widget(0);

      const int stepsToNested = stepsToMenuItem("MENU_PAUSE", "nested_back_btn");
      CHECK(stepsToNested >= 0);

      // Keyboard activation of nested_back_btn inside card/vstack triggers BACK -> popMenu().
      {
        auto* gm = new PaintableGameMenu(root, keyCodec, "MENU_PAUSE", KeyCodec::Escape);
        root.pushMenu(gm);
        CHECK(root.widgetsCount() == 1u && &root.widget(0) == gm);
        for(int i = 0; i < stepsToNested; ++i)
          gm->onKeyboard(KeyCodec::Back);
        gm->onKeyboard(KeyCodec::ActionGeneric);
        CHECK(root.isActive() && root.widgetsCount() == 1u && &root.widget(0) == optPtr);
      }

      // Painted mouse click inside nested_back_btn hit rect triggers BACK -> popMenu().
      if(hitBtn && btnHit.w > 0 && btnHit.h > 0) {
        auto* gm = new PaintableGameMenu(root, keyCodec, "MENU_PAUSE", KeyCodec::Escape);
        root.pushMenu(gm);
        CHECK(root.widgetsCount() == 1u && &root.widget(0) == gm);
        {
          Tempest::PaintEvent pe(img, ta, gm->w(), gm->h());
          gm->paintNow(pe);
        }
        Tempest::MouseEvent click(gm->x() + btnHit.x + btnHit.w / 2,
                                  gm->y() + btnHit.y + btnHit.h / 2,
                                  Tempest::Event::ButtonLeft, Tempest::Event::M_NoModifier,
                                  0, 0, Tempest::Event::MouseDown);
        gm->onMouseDown(click);
        CHECK(root.isActive() && root.widgetsCount() == 1u && &root.widget(0) == optPtr);
      }
    }
  }

  std::cout << "PASS (i): Nested vstack/card SystemScreens interaction, ModPanelMenu pre-game UI & SavNameDialog live draft\n";
  }

// (j) Codex Review Round 2 P2 regressions:
//     1. assets/engine-core/ui/options.json sound slider binds to SOUND.soundVolume.
//     2. Root-level Slider/Toggle/ChoiceBox (LogicalPx) in SystemScreens reflect live updated
//        Settings / Item::value when painted (via syncNodeFromItems -> paintedHits).
//     3. (G2) DialogMenu::paintEvent suppresses both subtitle & choice rendering when
//        visible_when: "false" is patched onto gothic:dialog nodes.
void testCodexRound2Regressions(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  std::unique_ptr<Tempest::AbstractGraphicsApi> api;
  std::unique_ptr<Tempest::Device>              device;
  try {
#if defined(__APPLE__)
    api = std::make_unique<Tempest::MetalApi>(Tempest::ApiFlags::NoFlags);
#else
    api = std::make_unique<Tempest::VulkanApi>(Tempest::ApiFlags::NoFlags);
#endif
    device = std::make_unique<Tempest::Device>(*api);
    }
  catch(const std::exception& ex) {
    std::cout << "NOTE: Skipping live Codex R2 Painter checks (no GPU device: " << ex.what() << ")\n";
    return;
    }

  const bool isG2 = !g2Arg.empty();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();

  if(!isG2) {
    const fs::path gameDir = tmpRoot / "codex_r2_game";
    fs::create_directories(gameDir / "content");
    writeTextFile(gameDir / "mod.json", R"({
  "id": "codex_r2_demo",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Codex R2 Demo",
  "game": { "entry_world": "EMPTY.ZEN", "start_waypoint": "START" },
  "state_schema": 1
})");
    const fs::path modsDir = tmpRoot / "codex_r2_mods";
    writeTextFile(modsDir / "codex_r2_mod" / "mod.json", R"({
  "id": "codex_r2_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "data": ["data/localization.json"],
  "patches": ["patches/r2_root_controls.json"]
})");
    writeTextFile(modsDir / "codex_r2_mod" / "data" / "localization.json", R"({
  "strings": [
    {"id": "codex_r2_mod:custom_loc_title", "category": "ui", "text": {"default": "Custom Loc Title"}}
  ]
})");
    writeTextFile(modsDir / "codex_r2_mod" / "patches" / "r2_root_controls.json", R"({
  "patches": [{
    "domain": "ui_screens",
    "target": "gothic:pause_menu",
    "op": "merge",
    "set": {
      "bounds": {"x": 0, "y": 0, "w": 1280, "h": 720, "coord_mode": "logical_px"},
      "root": [
        {"id": "r2_slider", "kind": "slider", "label": "Root Vol",
         "min_val": 0.0, "max_val": 1.0, "step": 0.05,
         "on_change": "SOUND", "on_chg_action": "soundVolume",
         "rect": {"x": 100, "y": 100, "w": 400, "h": 48, "coord_mode": "logical_px"}},
        {"id": "r2_toggle", "kind": "toggle", "label": "Root Subtitles",
         "on_change": "GAME", "on_chg_action": "subTitles",
         "rect": {"x": 100, "y": 170, "w": 400, "h": 40, "coord_mode": "logical_px"}},
        {"id": "r2_choice", "kind": "choicebox", "label": "Root Mode",
         "options": ["OptA", "OptB", "OptC"], "choice_text": "OptA|OptB|OptC",
         "on_change": "GAME", "on_chg_action": "animatedWindows",
         "rect": {"x": 100, "y": 230, "w": 400, "h": 40, "coord_mode": "logical_px"}},
        {"id": "debt_slider_range", "kind": "slider", "label": "Range Slider",
         "min_val": 10.0, "max_val": 100.0, "step": 15.0,
         "on_change": "MOD_DEBT", "on_chg_action": "rangeVal",
         "rect": {"x": 100, "y": 290, "w": 400, "h": 48, "coord_mode": "logical_px"}},
        {"id": "debt_choice_opts", "kind": "choicebox", "label": "Opts Only",
         "options": [{"id": "a", "label": "Alpha"}, {"id": "b", "label": "Beta"}, {"id": "c", "label": "Gamma"}],
         "on_change": "MOD_DEBT", "on_chg_action": "choiceVal",
         "rect": {"x": 100, "y": 350, "w": 400, "h": 40, "coord_mode": "logical_px"}},
        {"id": "debt_auto_btn1", "kind": "button", "label": "Auto First", "action": "BACK"},
        {"id": "debt_auto_btn2", "kind": "button", "label": "Auto Second", "action": "BACK"},
        {"id": "debt_inferred_rect", "kind": "button", "label": "Inferred Rect", "action": "BACK",
         "rect": {"x": 600, "y": 420, "w": 220, "h": 44}}
      ]
    }
  },
  {
    "domain": "ui_screens",
    "target": "gothic:document",
    "op": "merge",
    "set": {
      "root": [
        {"id": "doc_view", "kind": "document_view", "visible_when": "false"}
      ]
    }
  }]
})");

    const std::string gameStr = gameDir.string();
    const std::string modsStr = modsDir.string();
    setEnvVar("OPENGOTHIC_MODS", nullptr);
    setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
    setEnvVar("OPENGOTHIC_CONTENT", "");
    setEnvVar("OPENGOTHIC_BASE", nullptr);
    setEnvVar("OPENGOTHIC_BASE_STORE", "");
    setEnvVar("OPENGOTHIC_GAME", nullptr);

    const char* argv[] = {
      "gothic-modkit-ui-contract",
      "--game", gameStr.c_str(),
      "--mods", modsStr.c_str(),
      "--engine-core", coreStr.c_str(),
      "-nomenu",
      "-nointro",
    };
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    Resources   res(*device);
    Shaders     shaders;
    Gothic      gothic;
    gothic.setupGlobalScripts();
    gothic.refreshFrontendUi();
    KeyCodec    keyCodec;
    GameMusic   music;

    // Verify options.json binding in live uiRegistry() too.
    const auto* optScr = gothic.uiRegistry().findUiScreen("gothic:menu_options");
    CHECK(optScr != nullptr);
    if(optScr != nullptr) {
      const auto* snd = ModUiRenderer::findNodeById(optScr->root, "MENUITEM_OPT_SFX_VOL");
      CHECK(snd != nullptr && snd->onChange == "SOUND" && snd->onChgAction == "soundVolume");
      }

    // #2124 item 5: initFrontendUi() loads strings from non-strings.json data files (data/localization.json).
    CHECK(gothic.uiRegistry().findStringText("codex_r2_mod:custom_loc_title", "default") == "Custom Loc Title");

    // Root-level LogicalPx Slider / Toggle / ChoiceBox must sync live Settings / Item::value before painting.
    Settings::setF("SOUND", "soundVolume", 0.25f);
    Settings::setF("MOD_DEBT", "rangeVal", 10.f);
    Settings::setI("MOD_DEBT", "choiceVal", 0);
    SystemScreens::State st;
    st.screenId = "MENU_PAUSE";
    SystemScreens::initItems(st);
    CHECK(st.items.size() == 8u);

    auto setRootValue = [&](std::string_view id, int32_t val) {
      for(auto& it : st.items) {
        if(it.name == id)
          it.value = val;
        }
      };

    Settings::setF("SOUND", "soundVolume", 0.75f);
    setRootValue("r2_toggle", 1);
    setRootValue("r2_choice", 2);

    MenuRoot root(keyCodec);
    root.resize(1280, 720);
    Tempest::Widget dummyOwner;
    dummyOwner.resize(1280, 720);
    Tempest::VectorImage  img;
    Tempest::TextureAtlas ta(*device);

    auto repaintAndFind = [&](std::string_view id, ModUiRenderer::ControlHit& out) -> bool {
      Tempest::PaintEvent pe(img, ta, 1280, 720);
      Tempest::Painter    p(pe);
      SystemScreens::paint(st, p, dummyOwner, root, 1280, 720, nullptr, nullptr);
      for(const auto& h : st.paintedHits) {
        if(h.id == id) {
          out = h;
          return true;
          }
        }
      return false;
      };

    ModUiRenderer::ControlHit hit{};
    CHECK(repaintAndFind("r2_slider", hit) && std::fabs(hit.numVal - 0.75f) < 0.06f);
    CHECK(repaintAndFind("r2_toggle", hit) && hit.checked);
    CHECK(repaintAndFind("r2_choice", hit) && hit.numVal == 2.f && hit.textVal == "OptC");

    // Mutate again and verify live resync on subsequent paint without re-initItems().
    Settings::setF("SOUND", "soundVolume", 0.40f);
    setRootValue("r2_toggle", 0);
    setRootValue("r2_choice", 1);

    CHECK(repaintAndFind("r2_slider", hit) && std::fabs(hit.numVal - 0.40f) < 0.06f);
    CHECK(repaintAndFind("r2_toggle", hit) && !hit.checked);
    CHECK(repaintAndFind("r2_choice", hit) && hit.numVal == 1.f && hit.textVal == "OptB");

    // #2124 item 1: Custom range slider [10..100] step 15 via keyboard Left/Right.
    auto selectById = [&](std::string_view id) {
      for(size_t i = 0; i < st.items.size(); ++i) {
        if(st.items[i].name == id) {
          st.curItem = uint32_t(i);
          return true;
          }
        }
      return false;
      };
    CHECK(selectById("debt_slider_range"));
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Right, KeyCodec::Escape, nullptr);
    CHECK(std::fabs(Settings::getF("MOD_DEBT", "rangeVal") - 25.f) < 0.01f);
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Left, KeyCodec::Escape, nullptr);
    CHECK(std::fabs(Settings::getF("MOD_DEBT", "rangeVal") - 10.f) < 0.01f);
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Left, KeyCodec::Escape, nullptr);
    CHECK(std::fabs(Settings::getF("MOD_DEBT", "rangeVal") - 10.f) < 0.01f);
    // Preserve exact slider endpoints when range is not evenly divisible by step (e.g. [0, 1] with step 0.03).
    CHECK(selectById("r2_slider"));
    st.items[st.curItem].node.step = 0.03f;
    Settings::setF("SOUND", "soundVolume", 0.99f);
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Right, KeyCodec::Escape, nullptr);
    CHECK(std::fabs(Settings::getF("SOUND", "soundVolume") - 1.0f) < 0.0001f);
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Right, KeyCodec::Escape, nullptr);
    CHECK(std::fabs(Settings::getF("SOUND", "soundVolume") - 1.0f) < 0.0001f);

    // #2124 item 2: Options-only ChoiceBox (no '#'/'|' in text) via keyboard Left/Right.
    CHECK(selectById("debt_choice_opts"));
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Right, KeyCodec::Escape, nullptr);
    CHECK(Settings::getI("MOD_DEBT", "choiceVal") == 1);
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Right, KeyCodec::Escape, nullptr);
    CHECK(Settings::getI("MOD_DEBT", "choiceVal") == 2);
    SystemScreens::onKeyboard(st, root, keyCodec, KeyCodec::Right, KeyCodec::Escape, nullptr);
    CHECK(Settings::getI("MOD_DEBT", "choiceVal") == 2);

    // #2124 item 4: Consecutive CoordMode::Auto root nodes stack vertically without overlapping,
    // while explicit rects with omitted coord_mode preserve their inferred position/size.
    ModUiRenderer::ControlHit auto1{}, auto2{}, inferred{};
    CHECK(repaintAndFind("debt_auto_btn1", auto1));
    CHECK(repaintAndFind("debt_auto_btn2", auto2));
    CHECK(auto2.y >= auto1.y + auto1.h);
    CHECK(repaintAndFind("debt_inferred_rect", inferred));
    CHECK(inferred.x >= 550 && inferred.w <= 300);

    // #2124 item 3: DocumentMenu suppresses legacy page rendering when DocumentView has visible_when="false".
    {
      struct PaintableDocMenu final : DocumentMenu {
        explicit PaintableDocMenu(const KeyCodec& k) : DocumentMenu(k) {}
        void paintNow(Tempest::PaintEvent& e) { paintEvent(e); }
        };
      PaintableDocMenu docMenu(keyCodec);
      docMenu.resize(1280, 720);
      DocumentMenu::Show docShow;
      docShow.img = "BAR_MISC.TGA";
      DocumentMenu::Page pg;
      pg.img = "BAR_MISC.TGA";
      pg.text = "Hidden legacy page";
      docShow.pages.push_back(std::move(pg));
      docMenu.show(docShow);
      CountingPaintDevice docCpd;
      {
        Tempest::PaintEvent pe(docCpd, ta, 1280, 720);
        docMenu.paintNow(pe);
      }
      CHECK(docCpd.pointsAdded == 0u);
    }

    std::cout << "PASS (j-standalone): options.json soundVolume, root-level controls, and #2124 UI debt regressions\n";
    return;
    }

  // G2 mode: verify DialogMenu::paintEvent suppresses both subtitle & choice rendering when visible_when="false".
  std::error_code ec;
  const bool isBasePackage = fs::is_regular_file(g2Arg / "mod.json", ec) &&
                             fs::is_directory(g2Arg / "ui", ec);
  fs::path gothicDir;
  if(!isBasePackage)
    gothicDir = g2Arg;
  else if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && envG2[0] != '\0')
    gothicDir = envG2;
  else if(fs::is_directory("/Volumes/DevSSD/Dev/games/Gothic II", ec))
    gothicDir = "/Volumes/DevSSD/Dev/games/Gothic II";

  if(gothicDir.empty() || !fs::is_directory(gothicDir, ec)) {
    std::cout << "NOTE: Skipping G2 DialogMenu visible_when suppression check (GOTHIC_DIR not found)\n";
    return;
    }

  const fs::path dlgModsDir = tmpRoot / "g2_dialog_suppress_mods";
  writeTextFile(dlgModsDir / "dlg_suppress_mod" / "mod.json", R"({
  "id": "dlg_suppress_mod",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "patches": ["patches/hide_dialog.json"]
})");
  writeTextFile(dlgModsDir / "dlg_suppress_mod" / "patches" / "hide_dialog.json", R"({
  "patches": [{
    "domain": "ui_screens",
    "target": "gothic:dialog",
    "op": "merge",
    "set": {
      "nodes.dlg_subtitle.visible_when": "false",
      "nodes.dlg_choices.visible_when":  "false"
    }
  }]
})");

  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", "");
  setEnvVar("OPENGOTHIC_GAME", nullptr);
  if(isBasePackage) {
    setEnvVar("OPENGOTHIC_BASE", g2Arg.string().c_str());
    setEnvVar("OPENGOTHIC_BASE_STORE", "");
    } else {
    setEnvVar("OPENGOTHIC_BASE", nullptr);
    }

  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = dlgModsDir.string();
  const char* argv[] = {
    "gothic-modkit-ui-contract",
    "-g", g2Str.c_str(),
    "--mods", modsStr.c_str(),
    "--engine-core", coreStr.c_str(),
    "-nomenu",
    "-nointro",
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources   res(*device);
  Shaders     shaders;
  shaders.waitCompiler();
  Gothic      gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();
  KeyCodec    keyCodec;
  GameMusic   music;
  gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));

  size_t subPts = 1, choicePts = 1;
  measureDialogRenderPoints(*device, keyCodec, subPts, choicePts);
  CHECK(subPts == 0u);
  CHECK(choicePts == 0u);
  gothic.clearGame();

  std::cout << "PASS (j-g2): DialogMenu::paintEvent suppresses subtitle & choice rendering via visible_when=\"false\"\n";
  }

} // namespace

int main(int argc, char** argv) {
  fs::path g2Path;
  bool g2Only = false;
  for(int i = 1; i + 1 < argc; ++i) {
    if(std::strcmp(argv[i], "--g2") == 0) {
      g2Path = argv[++i];
      } else if(std::strcmp(argv[i], "--g2-only") == 0) {
      g2Path = argv[++i];
      g2Only = true;
      }
    }

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_ui_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);

    if(!g2Only) {
      testManifestUiFilesAndTraversal(repoRoot, tmpRoot);
      testEngineCoreLayer0Screens(repoRoot);
      testRegistryAliasesPatchesAndLocale(repoRoot);
      testHudVisibilityAndDisabledGuards(repoRoot, tmpRoot);
      testStandaloneRestyleAndHudOverlay(repoRoot, tmpRoot);
      testMenuRootAndGameMenuSizing(repoRoot, tmpRoot, {});
      testCodexRound1Regressions(repoRoot, tmpRoot);
      testCodexRound2Regressions(repoRoot, tmpRoot, {});
      }
    if(!g2Path.empty()) {
      testG2BaseAndLiveSession(repoRoot, tmpRoot, g2Path);
      testMenuRootAndGameMenuSizing(repoRoot, tmpRoot, g2Path);
      testCodexRound2Regressions(repoRoot, tmpRoot, g2Path);
      }
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-ui-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M3 MODKIT UI CONTRACT TESTS PASSED\n";
  return 0;
  }
