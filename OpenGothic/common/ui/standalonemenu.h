#pragma once

#include "modkit/modui.h"
#include "modkit/modui_screens.h"

#include <functional>
#include <string_view>

class ModPanelMenu;

// Main menu & in-game pause menu for standalone `--game` RPGs built on ModPanelMenu
// and declarative `ui/*.json` screens (zero dependency on Daedalus MENU.DAT).
namespace StandaloneMenu {

inline constexpr std::string_view PanelId = "engine:standalone_menu";

struct Callbacks final {
  std::function<void()> onResume;
  std::function<void()> onNewGame;
  std::function<void()> onSaveQuick;
  std::function<void()> onLoadQuick;
  std::function<void()> onOpenModHub;
  std::function<void()> onQuit;
  };

modkit::PanelSpec buildPanel(std::string_view title,
                             std::string_view gameId,
                             bool inGame,
                             bool hasQuickSave,
                             bool hasMods);

modkit::PanelSpec buildPanelFromScreen(const modkit::UiScreenDef& screen,
                                       std::string_view title,
                                       std::string_view gameId,
                                       bool inGame,
                                       bool hasQuickSave,
                                       bool hasMods);

void show(ModPanelMenu& panel, bool inGame);
bool handleAction(std::string_view panelId, std::string_view actionId, const Callbacks& cb);

} // namespace StandaloneMenu
