#include "standalonemenu.h"

#include "gothic.h"
#include "ui/modpanelmenu.h"

#include <filesystem>

namespace StandaloneMenu {

namespace {

modkit::UiNode makeButton(std::string id, std::string label, bool enabled = true,
                          modkit::PanelTone tone = modkit::PanelTone::Normal) {
  modkit::UiNode n;
  n.kind    = modkit::UiNodeKind::Button;
  n.id      = std::move(id);
  n.label   = std::move(label);
  n.enabled = enabled;
  n.tone    = tone;
  return n;
  }

} // namespace

modkit::PanelSpec buildPanel(std::string_view title,
                             std::string_view gameId,
                             bool inGame,
                             bool hasQuickSave,
                             bool hasMods) {
  modkit::PanelSpec spec;
  spec.id       = std::string(PanelId);
  spec.title    = title.empty() ? "Standalone RPG" : std::string(title);
  spec.subtitle = inGame ? "Paused — " + std::string(gameId)
                         : "Standalone Action-RPG Engine — " + std::string(gameId);
  spec.width    = 460;
  spec.ownerMod = "engine";

  modkit::UiNode col;
  col.kind = modkit::UiNodeKind::VStack;
  col.gap  = 8;

  if(inGame)
    col.children.push_back(makeButton("engine:resume", "Resume Game", true, modkit::PanelTone::Accent));

  col.children.push_back(makeButton("engine:new_game", "New Game", true,
                                    inGame ? modkit::PanelTone::Normal : modkit::PanelTone::Accent));

  if(inGame)
    col.children.push_back(makeButton("engine:save_0", "Quick Save", true));

  col.children.push_back(makeButton("engine:load_0", hasQuickSave ? "Load Quick Save" : "Load Quick Save (empty)",
                                    hasQuickSave));

  if(inGame)
    col.children.push_back(makeButton("engine:mod_hub", "Mod Hub (F11)", hasMods));

  modkit::UiNode div;
  div.kind = modkit::UiNodeKind::Divider;
  col.children.push_back(std::move(div));

  col.children.push_back(makeButton("engine:quit", "Quit", true, modkit::PanelTone::Warn));

  spec.body.push_back(std::move(col));
  return spec;
  }

void show(ModPanelMenu& panel, bool inGame) {
  std::error_code ec;
  const bool hasQuickSave = std::filesystem::is_regular_file("save_slot_0.sav", ec);
  auto* world = Gothic::inst().world();
  const bool hasMods = world != nullptr && world->modHost() != nullptr && world->modHost()->hasMods();
  const auto* mf = Gothic::inst().standaloneGameManifest();
  const std::string_view gid = mf ? std::string_view(mf->id) : std::string_view("standalone");
  panel.show(buildPanel(Gothic::inst().standaloneGameTitle(), gid, inGame, hasQuickSave, hasMods));
  }

bool handleAction(std::string_view panelId, std::string_view actionId, const Callbacks& cb) {
  if(panelId != PanelId)
    return false;
  if(actionId == "engine:resume") {
    if(cb.onResume) cb.onResume();
    return true;
    }
  if(actionId == "engine:new_game") {
    if(cb.onNewGame) cb.onNewGame();
    return true;
    }
  if(actionId == "engine:save_0") {
    if(cb.onSaveQuick) cb.onSaveQuick();
    return true;
    }
  if(actionId == "engine:load_0") {
    if(cb.onLoadQuick) cb.onLoadQuick();
    return true;
    }
  if(actionId == "engine:mod_hub") {
    if(cb.onOpenModHub) cb.onOpenModHub();
    return true;
    }
  if(actionId == "engine:quit") {
    if(cb.onQuit) cb.onQuit();
    return true;
    }
  return false;
  }

} // namespace StandaloneMenu
