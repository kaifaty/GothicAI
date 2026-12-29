#include "standalonemenu.h"

#include "game/gamehost.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include <Tempest/File>
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "ui/modpanelmenu.h"
#include "world/world.h"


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

void filterAndBindNodes(std::vector<modkit::UiNode>& nodes,
                        bool inGame,
                        bool hasQuickSave,
                        bool hasMods) {
  std::vector<modkit::UiNode> out;
  out.reserve(nodes.size());
  for(auto& n : nodes) {
    if((n.flags & modkit::UiNodeFlag::OnlyIngame) != 0 && !inGame)
      continue;
    if((n.flags & modkit::UiNodeFlag::OnlyOutgame) != 0 && inGame)
      continue;
    if(n.visibleWhen == "only_ingame" && !inGame)
      continue;
    if(n.visibleWhen == "only_outgame" && inGame)
      continue;
    if(n.visibleWhen == "has_quicksave" && !hasQuickSave)
      continue;
    if(n.visibleWhen == "has_mods" && !hasMods)
      continue;

    if(n.id == "engine:load_0")
      n.enabled = hasQuickSave;
    if(n.id == "engine:mod_hub")
      n.enabled = hasMods;

    if(!n.children.empty())
      filterAndBindNodes(n.children, inGame, hasQuickSave, hasMods);
    out.push_back(std::move(n));
    }
  nodes = std::move(out);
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

modkit::PanelSpec buildPanelFromScreen(const modkit::UiScreenDef& screen,
                                       std::string_view title,
                                       std::string_view gameId,
                                       bool inGame,
                                       bool hasQuickSave,
                                       bool hasMods) {
  modkit::PanelSpec spec;
  spec.id       = std::string(PanelId);
  spec.title    = !title.empty() ? std::string(title) : (!screen.title.empty() ? screen.title : "Standalone RPG");
  spec.subtitle = inGame ? "Paused — " + std::string(gameId)
                         : "Standalone Action-RPG Engine — " + std::string(gameId);
  spec.width    = screen.bounds.w > 0.f && screen.bounds.coordMode == modkit::UiCoordMode::LogicalPx
                     ? int32_t(screen.bounds.w)
                     : 460;
  spec.body     = screen.root;
  spec.actions  = screen.actions;
  spec.ownerMod = screen.ownerMod.empty() ? "engine" : screen.ownerMod;
  filterAndBindNodes(spec.body, inGame, hasQuickSave, hasMods);
  return spec;
  }

void show(ModPanelMenu& panel, bool inGame) {
  bool hasQuickSave=false;
  try {
    Tempest::RFile file(SaveArchive::slotPath(0));
    Serialize in(file,SaveArchive::slotPath(0));
    hasQuickSave=SaveGameHeader::load(in,nullptr).isCompatible();
    }
  catch(const std::exception&) {
    // Missing and unreadable slots cannot be resumed.
    }
  auto* world = GameHost::inst().activeWorld();
  const bool hasMods = world != nullptr && world->modHost() != nullptr && world->modHost()->hasMods();
  const auto* mf = GameHost::inst().standaloneGameManifest();
  const std::string_view gid = mf ? std::string_view(mf->id) : std::string_view("standalone");
  const std::string_view title = GameHost::inst().standaloneGameTitle();
  const auto* reg = GameHost::inst().activeUiRegistry();

  if(const auto* scr = reg ? reg->findUiScreen(PanelId) : nullptr;
     scr != nullptr && !scr->disabled) {
    if(!scr->themeId.empty())
      panel.setThemeId(scr->themeId);
    panel.show(buildPanelFromScreen(*scr, title, gid, inGame, hasQuickSave, hasMods));
    return;
    }

  if(const auto* defTheme = reg ? reg->findUiTheme("gothic:default") : nullptr;
     defTheme != nullptr && !defTheme->disabled)
    panel.setThemeId(defTheme->id);
  panel.show(buildPanel(title, gid, inGame, hasQuickSave, hasMods));
  }

bool handleAction(std::string_view panelId, std::string_view actionId, const Callbacks& cb) {
  if(panelId != PanelId)
    return false;
  if(actionId == "engine:resume" || actionId == "MENUITEM_PAUSE_RESUME") {
    if(cb.onResume) cb.onResume();
    return true;
    }
  if(actionId == "engine:new_game" || actionId == "NEW_GAME" || actionId == "MENUITEM_MAIN_NEWGAME") {
    if(cb.onNewGame) cb.onNewGame();
    return true;
    }
  if(actionId == "engine:save_0" || actionId == "SAVEGAME_SAVE") {
    if(cb.onSaveQuick) cb.onSaveQuick();
    return true;
    }
  if(actionId == "engine:load_0" || actionId == "SAVEGAME_LOAD") {
    if(cb.onLoadQuick) cb.onLoadQuick();
    return true;
    }
  if(actionId == "engine:mod_hub") {
    if(cb.onOpenModHub) cb.onOpenModHub();
    return true;
    }
  if(actionId == "engine:quit" || actionId == "LEAVE_GAME" || actionId == "MENUITEM_MAIN_EXIT") {
    if(cb.onQuit) cb.onQuit();
    return true;
    }
  return false;
  }

} // namespace StandaloneMenu
