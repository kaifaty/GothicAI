#pragma once

#include <rapidjson/document.h>

#include <string>
#include <string_view>

// What base_gothic shows out of a game: the places of Khorinis behind the main menu and the layout of its screens.
// They are data of the package (ui/menus.json), the engine knows none of them.
namespace BaseGothicUi {

// Adds `title`, `layout_outgame`, `back_world` and `back_scenes` to a screen exported from MENU.DAT.
void addMenuScenes(rapidjson::Value& screen, std::string_view screenId, bool russian,
                   rapidjson::Document::AllocatorType& a);

}
