#include "import/basegothic_ui.h"
#include "import/basegothic_menuscenes.h"

#include "game/definitions/menudefinitions.h"
#include "game/definitions/menurecord.h"
#include "outputunits.h"
#include "programdata.h"
#include "stocklanguage.h"
#include "utils/ascii.h"

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace BaseGothicUi {
namespace {

using Json      = rapidjson::Value;
using Allocator = rapidjson::Document::AllocatorType;

std::string upperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

std::string sanitizeUtf8(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  const auto* p = reinterpret_cast<const uint8_t*>(s.data());
  size_t i = 0;
  const size_t n = s.size();
  while(i < n) {
    const uint8_t b0 = p[i];
    if(b0 < 0x80u) {
      if(b0 == 0) {
        ++i;
        continue;
        }
      out.push_back(char(b0));
      ++i;
      continue;
      }
    auto appendReplacement = [&]() {
      out.append("\xEF\xBF\xBD");
      ++i;
      };
    if((b0 & 0xE0u) == 0xC0u) {
      if(i + 1 >= n || b0 < 0xC2u || (p[i + 1] & 0xC0u) != 0x80u) {
        appendReplacement();
        continue;
        }
      out.push_back(char(b0));
      out.push_back(char(p[i + 1]));
      i += 2;
      } else if((b0 & 0xF0u) == 0xE0u) {
      if(i + 2 >= n || (p[i + 1] & 0xC0u) != 0x80u || (p[i + 2] & 0xC0u) != 0x80u ||
         (b0 == 0xE0u && p[i + 1] < 0xA0u) || (b0 == 0xEDu && p[i + 1] >= 0xA0u)) {
        appendReplacement();
        continue;
        }
      out.push_back(char(b0));
      out.push_back(char(p[i + 1]));
      out.push_back(char(p[i + 2]));
      i += 3;
      } else if((b0 & 0xF8u) == 0xF0u) {
      if(i + 3 >= n || b0 > 0xF4u || (p[i + 1] & 0xC0u) != 0x80u || (p[i + 2] & 0xC0u) != 0x80u ||
         (p[i + 3] & 0xC0u) != 0x80u || (b0 == 0xF0u && p[i + 1] < 0x90u) ||
         (b0 == 0xF4u && p[i + 1] >= 0x90u)) {
        appendReplacement();
        continue;
        }
      out.push_back(char(b0));
      out.push_back(char(p[i + 1]));
      out.push_back(char(p[i + 2]));
      out.push_back(char(p[i + 3]));
      i += 4;
      } else {
      appendReplacement();
      }
    }
  return out;
  }

void addStr(Json& obj, const char* key, std::string_view val, Allocator& a) {
  const std::string clean = sanitizeUtf8(val);
  obj.AddMember(Json(key, a), Json(clean.data(), rapidjson::SizeType(clean.size()), a), a);
  }

void addStrRaw(Json& arr, std::string_view val, Allocator& a) {
  const std::string clean = sanitizeUtf8(val);
  arr.PushBack(Json(clean.data(), rapidjson::SizeType(clean.size()), a), a);
  }

void writeJsonFile(const fs::path& path, const rapidjson::Document& doc) {
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  if(!doc.Accept(writer))
    throw std::runtime_error("base_gothic ui export: failed to encode " + path.string());
  fs::create_directories(path.parent_path());
  const auto tmp = path.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(buffer.GetString(), std::streamsize(buffer.GetSize()));
    out.put('\n');
    if(!out)
      throw std::runtime_error("base_gothic ui export: failed to write " + tmp);
  }
  fs::rename(tmp, path);
  }

rapidjson::Document readJsonFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if(!in)
    throw std::runtime_error("base_gothic ui: cannot read " + path.string());
  const std::string bytes{std::istreambuf_iterator<char>(in), {}};
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(bytes.data(), bytes.size());
  if(doc.HasParseError() || !doc.IsObject())
    throw std::runtime_error("base_gothic ui: invalid JSON in " + path.string());
  return doc;
  }

std::string resolveMenuScreenId(std::string_view name) {
  const std::string u = upperAscii(name);
  if(u == "MENU_MAIN")            return "gothic:main_menu";
  if(u == "MENU_NEW")             return "gothic:menu_new";
  if(u == "MENU_PAUSE")           return "gothic:pause_menu";
  if(u == "MENU_SAVEGAME_SAVE")   return "gothic:save_menu";
  if(u == "MENU_SAVEGAME_LOAD")   return "gothic:load_menu";
  if(u == "MENU_OPTIONS")         return "gothic:menu_options";
  if(u == "MENU_OPT_AUDIO")       return "gothic:menu_opt_audio";
  if(u == "MENU_OPT_VIDEO")       return "gothic:menu_opt_video";
  if(u == "MENU_OPT_CONTROLS")    return "gothic:menu_opt_controls";
  if(u == "MENU_OPT_GAME")        return "gothic:menu_opt_game";
  if(u == "MENU_OPT_PERFORMANCE") return "gothic:menu_opt_performance";
  if(u == "MENU_LOG")             return "gothic:journal";
  if(u == "MENU_STATUS")          return "gothic:status";

  std::string local;
  local.reserve(std::min<size_t>(u.size(), 120));
  for(char ch : u) {
    const char c = GothicText::asciiLower(ch);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '_' || c == '-' || c == '.';
    local.push_back(ok ? c : '_');
    if(local.size() >= 120)
      break;
    }
  if(local.empty())
    local = "menu";
  return "gothic:" + local;
  }

std::string menuTitleFor(std::string_view name) {
  const std::string u = upperAscii(name);
  if(u == "MENU_MAIN")            return "Main Menu";
  if(u == "MENU_NEW")             return "New Game";
  if(u == "MENU_PAUSE")           return "Pause Menu";
  if(u == "MENU_SAVEGAME_SAVE")   return "Save Game";
  if(u == "MENU_SAVEGAME_LOAD")   return "Load Game";
  if(u == "MENU_OPTIONS")         return "Options";
  if(u == "MENU_OPT_AUDIO")       return "Audio Options";
  if(u == "MENU_OPT_VIDEO")       return "Video Options";
  if(u == "MENU_OPT_CONTROLS")    return "Controls";
  if(u == "MENU_OPT_GAME")        return "Game Options";
  if(u == "MENU_OPT_PERFORMANCE") return "Performance Options";
  if(u == "MENU_LOG")             return "Journal";
  if(u == "MENU_STATUS")          return "Character Status";
  return std::string(name);
  }

std::string_view selectActionName(int32_t raw) noexcept {
  using A = MenuDefinitions::MenuItemSelectAction;
  switch(A(raw)) {
    case A::BACK:             return "BACK";
    case A::START_MENU:       return "START_MENU";
    case A::START_ITEM:       return "START_ITEM";
    case A::CLOSE:            return "CLOSE";
    case A::CON_COMMANDS:     return "CON_COMMANDS";
    case A::PLAY_SOUND:       return "PLAY_SOUND";
    case A::EXECUTE_COMMANDS: return "EXECUTE_COMMANDS";
    case A::UNKNOWN:          return {};
    }
  return {};
  }

std::string_view actionKindName(MenuDefinitions::Action::Kind k) noexcept {
  switch(k) {
    case MenuDefinitions::Action::Kind::Video:                   return "Video";
    case MenuDefinitions::Action::Kind::ApplyVideoOptions:       return "ApplyVideoOptions";
    case MenuDefinitions::Action::Kind::ApplyPerformanceOptions: return "ApplyPerformanceOptions";
    }
  return {};
  }

Json makeRect8192(int32_t x, int32_t y, int32_t w, int32_t h,
                  int32_t fx, int32_t fy, int32_t fw, int32_t fh,
                  bool dontScaleDim, bool dontScalePos, bool alignCenter,
                  Allocator& a) {
  Json r(rapidjson::kObjectType);
  r.AddMember("x", x, a);
  r.AddMember("y", y, a);
  r.AddMember("w", w, a);
  r.AddMember("h", h, a);
  if(fx != 0) r.AddMember("frame_x", fx, a);
  if(fy != 0) r.AddMember("frame_y", fy, a);
  if(fw != 0) r.AddMember("frame_w", fw, a);
  if(fh != 0) r.AddMember("frame_h", fh, a);
  addStr(r, "coord_mode", "gothic_8192", a);
  if(dontScaleDim) r.AddMember("dont_scale_dim", true, a);
  if(dontScalePos) r.AddMember("dont_scale_pos", true, a);
  if(alignCenter)  r.AddMember("align_center",   true, a);
  return r;
  }

Json makeRectPx(int32_t x, int32_t y, int32_t w, int32_t h, Allocator& a) {
  Json r(rapidjson::kObjectType);
  r.AddMember("x", x, a);
  r.AddMember("y", y, a);
  r.AddMember("w", w, a);
  r.AddMember("h", h, a);
  addStr(r, "coord_mode", "logical_px", a);
  return r;
  }

Json encodeMenuFlags(MenuDefinitions::MenuFlag flags, Allocator& a) {
  using F = MenuDefinitions::MenuFlag;
  Json arr(rapidjson::kArrayType);
  static constexpr std::pair<F, const char*> kMap[] = {
    {F::OVERTOP,              "OVERTOP"},
    {F::EXCLUSIVE,            "EXCLUSIVE"},
    {F::NO_ANIMATION,         "NO_ANIMATION"},
    {F::DONT_SCALE_DIMENSION, "DONT_SCALE_DIMENSION"},
    {F::DONT_SCALE_POSITION,  "DONT_SCALE_POSITION"},
    {F::ALIGN_CENTER,         "ALIGN_CENTER"},
    {F::SHOW_INFO,            "SHOW_INFO"},
    };
  for(const auto& [bit, name] : kMap) {
    if(flags & bit)
      addStrRaw(arr, name, a);
    }
  return arr;
  }

Json encodeItemFlags(MenuDefinitions::MenuItemFlag flags, Allocator& a) {
  using F = MenuDefinitions::MenuItemFlag;
  Json arr(rapidjson::kArrayType);
  static constexpr std::pair<F, const char*> kMap[] = {
    {F::CHROMAKEYED,    "CHROMAKEYED"},
    {F::TRANSPARENT,    "TRANSPARENT"},
    {F::SELECTABLE,     "SELECTABLE"},
    {F::MOVABLE,        "MOVABLE"},
    {F::CENTERED,       "CENTERED"},
    {F::DISABLED,       "DISABLED"},
    {F::FADE,           "FADE"},
    {F::EFFECTS,        "EFFECTS"},
    {F::ONLY_OUTGAME,   "ONLY_OUTGAME"},
    {F::ONLY_INGAME,    "ONLY_INGAME"},
    {F::PERF_OPTION,    "PERF_OPTION"},
    {F::MULTILINE,      "MULTILINE"},
    {F::NEEDS_APPLY,    "NEEDS_APPLY"},
    {F::NEEDS_RESTART,  "NEEDS_RESTART"},
    {F::EXTENDED_MENU,  "EXTENDED_MENU"},
    {F::HOR_SELECTABLE, "HOR_SELECTABLE"},
    };
  for(const auto& [bit, name] : kMap) {
    if(flags & bit)
      addStrRaw(arr, name, a);
    }
  return arr;
  }

std::string bindingForMenuItem(std::string_view itemName) {
  const std::string u = upperAscii(itemName);
  if(u == "MENUITEM_LOADSAVE_THUMBPIC")        return "save.thumb";
  if(u == "MENUITEM_LOADSAVE_LEVELNAME_VALUE") return "save.level";
  if(u == "MENUITEM_LOADSAVE_DATETIME_VALUE")  return "save.datetime";
  if(u == "MENUITEM_LOADSAVE_GAMETIME_VALUE")  return "save.gametime";
  if(u == "MENUITEM_LOADSAVE_PLAYTIME_VALUE")  return "save.playtime";
  if(u == "MENU_ITEM_PLAYERGUILD")             return "hero.guild";
  if(u == "MENU_ITEM_LEVEL")                   return "hero.level";
  if(u == "MENU_ITEM_EXP")                     return "hero.exp";
  if(u == "MENU_ITEM_LEVEL_NEXT")              return "hero.level_next";
  if(u == "MENU_ITEM_LEARN")                   return "hero.lp";
  if(u == "MENU_ITEM_ATTRIBUTE_1")             return "hero.attr.str";
  if(u == "MENU_ITEM_ATTRIBUTE_2")             return "hero.attr.dex";
  if(u == "MENU_ITEM_ATTRIBUTE_3")             return "hero.attr.mana";
  if(u == "MENU_ITEM_ATTRIBUTE_4")             return "hero.attr.hp";
  if(u == "MENU_ITEM_ARMOR_11")                return "hero.prot.edge";
  if(u == "MENU_ITEM_ARMOR_1")                 return "hero.prot.blunt";
  if(u == "MENU_ITEM_ARMOR_2")                 return "hero.prot.point";
  if(u == "MENU_ITEM_ARMOR_3")                 return "hero.prot.fire";
  if(u == "MENU_ITEM_ARMOR_4")                 return "hero.prot.magic";
  if(u == "MENU_ITEM_DAY")                     return "journal.day";
  if(u == "MENU_ITEM_TIME")                    return "journal.time";
  if(u.rfind("MENU_ITEM_TALENT_", 0) == 0) {
    const std::string rest = u.substr(17);
    if(rest.ends_with("_TITLE"))
      return "hero.talent." + rest.substr(0, rest.size() - 6) + ".title";
    if(rest.ends_with("_SKILL"))
      return "hero.talent." + rest.substr(0, rest.size() - 6) + ".skill";
    return "hero.talent." + rest + ".value";
    }
  if(u.rfind("MENUITEM_LOAD_SLOT", 0) == 0)
    return "save.slot." + u.substr(18);
  if(u.rfind("MENUITEM_SAVE_SLOT", 0) == 0)
    return "save.slot." + u.substr(18);
  return {};
  }

void populateChoiceBox(Json& node, std::string_view rawChoiceText, Allocator& a) {
  addStr(node, "choice_text", rawChoiceText, a);
  const size_t hash = rawChoiceText.find('#');
  std::string_view optsPart = rawChoiceText;
  if(hash != std::string_view::npos) {
    const std::string_view labelPart = rawChoiceText.substr(0, hash);
    if(!labelPart.empty())
      addStr(node, "label", labelPart, a);
    optsPart = rawChoiceText.substr(hash + 1);
    } else if(rawChoiceText.find('|') == std::string_view::npos) {
    return;
    }

  Json opts(rapidjson::kArrayType);
  size_t pos = 0;
  size_t idx = 0;
  while(pos <= optsPart.size()) {
    size_t bar = optsPart.find('|', pos);
    if(bar == std::string_view::npos)
      bar = optsPart.size();
    const std::string_view tok = optsPart.substr(pos, bar - pos);
    Json o(rapidjson::kObjectType);
    addStr(o, "id", std::to_string(idx++), a);
    addStr(o, "label", tok, a);
    opts.PushBack(std::move(o), a);
    if(bar == optsPart.size())
      break;
    pos = bar + 1;
    }
  if(!opts.Empty())
    node.AddMember("options", std::move(opts), a);
  }

const MenuDefinitions::MenuItem* findMenuItem(const MenuDefinitions::Catalog& catalog,
                                              std::string_view name) {
  if(auto it = catalog.items.find(name); it != catalog.items.end())
    return &it->second;
  const std::string upper = upperAscii(name);
  if(auto it = catalog.items.find(upper); it != catalog.items.end())
    return &it->second;
  return nullptr;
  }

Json encodeMenuItemNode(std::string_view itemName,
                        const MenuDefinitions::MenuItem* itemPtr,
                        const MenuDefinitions::Catalog& catalog,
                        Allocator& a) {
  Json node(rapidjson::kObjectType);
  addStr(node, "id", itemName, a);

  if(itemPtr == nullptr) {
    addStr(node, "kind", "text", a);
    addStr(node, "text", "", a);
    node.AddMember("enabled", true, a);
    return node;
    }

  const auto& item = *itemPtr;
  using T = MenuDefinitions::MenuItemType;
  using F = MenuDefinitions::MenuItemFlag;

  std::string_view kind = "text";
  switch(item.type) {
    case T::SLIDER:    kind = "slider";    break;
    case T::CHOICEBOX: kind = "choicebox"; break;
    case T::BUTTON:    kind = "button";    break;
    case T::LISTBOX:   kind = "list";      break;
    case T::INPUT:
      kind = (upperAscii(item.on_chg_set_option_section) == "KEYS") ? "key_bind" : "input";
      break;
    case T::TEXT:
    case T::CURSOR:
    case T::UNKNOWN:
      kind = "text";
      break;
    }
  addStr(node, "kind", kind, a);

  const std::string bindKey = bindingForMenuItem(itemName);
  if(!bindKey.empty())
    addStr(node, "bind", bindKey, a);

  addStr(node, "text", item.text[0], a);
  if(!item.text[1].empty())
    addStr(node, "title", item.text[1], a);
  if(item.type == T::CHOICEBOX)
    populateChoiceBox(node, item.text[0], a);
  if(item.type == T::SLIDER) {
    node.AddMember("min_val", 0.0, a);
    node.AddMember("max_val", 1.0, a);
    node.AddMember("step", 0.03, a);
    }

  if(!item.backpic.empty())
    addStr(node, "texture", item.backpic, a);
  if(!item.fontname.empty())
    addStr(node, "font", item.fontname, a);

  node.AddMember("rect",
                 makeRect8192(item.pos_x, item.pos_y, item.dim_x, item.dim_y,
                              item.frame_posx, item.frame_posy, item.frame_sizex, item.frame_sizey,
                              false, false, false, a),
                 a);

  node.AddMember("flags", encodeItemFlags(item.flags, a), a);
  addStr(node, "align", (item.flags & F::CENTERED) ? "center" : "left", a);
  node.AddMember("wrap", bool(item.flags & F::MULTILINE), a);
  node.AddMember("enabled", !bool(item.flags & F::DISABLED), a);

  Json selArr(rapidjson::kArrayType);
  std::string primaryAction;
  for(uint32_t s = 0; s < MenuDefinitions::MenuItem::select_action_count; ++s) {
    const auto actName = selectActionName(item.on_sel_action[s]);
    const auto& arg    = item.on_sel_action_s[s];
    if(actName.empty() && arg.empty())
      continue;
    Json actObj(rapidjson::kObjectType);
    addStr(actObj, "type", actName.empty() ? "UNKNOWN" : actName, a);
    addStr(actObj, "arg", arg, a);
    selArr.PushBack(std::move(actObj), a);
    if(primaryAction.empty())
      primaryAction = !arg.empty() ? arg : std::string(actName);
    }
  if(!selArr.Empty())
    node.AddMember("on_select_actions", std::move(selArr), a);
  if(!primaryAction.empty())
    addStr(node, "action", primaryAction, a);

  Json evArr(rapidjson::kArrayType);
  const int32_t execSym = item.on_event_action[uint8_t(MenuDefinitions::MenuItemSelectEvent::EXECUTE)];
  if(execSym > 0) {
    if(auto it = catalog.actions.find(execSym); it != catalog.actions.end()) {
      for(const auto& act : it->second) {
        Json actObj(rapidjson::kObjectType);
        addStr(actObj, "type", actionKindName(act.kind), a);
        addStr(actObj, "arg", act.video, a);
        evArr.PushBack(std::move(actObj), a);
        }
      }
    }
  for(uint32_t e = 0; e < MenuDefinitions::MenuItem::event_action_count; ++e) {
    if(e == uint8_t(MenuDefinitions::MenuItemSelectEvent::EXECUTE) || item.on_event_action[e] == 0)
      continue;
    Json actObj(rapidjson::kObjectType);
    addStr(actObj, "type", "EVENT_" + std::to_string(e), a);
    addStr(actObj, "arg", std::to_string(item.on_event_action[e]), a);
    evArr.PushBack(std::move(actObj), a);
    }
  if(!evArr.Empty())
    node.AddMember("on_event_actions", std::move(evArr), a);

  if(!item.on_chg_set_option_section.empty())
    addStr(node, "on_change", item.on_chg_set_option_section, a);
  if(!item.on_chg_set_option.empty())
    addStr(node, "on_chg_action", item.on_chg_set_option, a);
  if(!item.hide_if_option_section_set.empty())
    addStr(node, "hide_option_section", item.hide_if_option_section_set, a);
  if(!item.hide_if_option_set.empty())
    addStr(node, "hide_option", item.hide_if_option_set, a);
  if(!item.hide_if_option_set.empty() || item.hide_on_value != 0)
    node.AddMember("hide_on_value", item.hide_on_value, a);

  bool hasUserStr = false;
  for(const auto& us : item.user_string)
    if(!us.empty()) hasUserStr = true;
  if(hasUserStr) {
    Json arr(rapidjson::kArrayType);
    for(const auto& us : item.user_string)
      addStrRaw(arr, us, a);
    node.AddMember("user_strings", std::move(arr), a);
    }

  bool hasUserFloat = false;
  for(float uf : item.user_float)
    if(uf != 0.f) hasUserFloat = true;
  if(hasUserFloat) {
    Json arr(rapidjson::kArrayType);
    for(float uf : item.user_float)
      arr.PushBack(double(uf), a);
    node.AddMember("user_floats", std::move(arr), a);
    }

  node.AddMember("alpha", item.alpha, a);
  if(!item.alphamode.empty())
    addStr(node, "alpha_mode", item.alphamode, a);
  if(item.open_delay_time != 0.f)
    node.AddMember("open_delay", double(item.open_delay_time), a);
  if(item.open_duration != 0.f)
    node.AddMember("open_duration", double(item.open_duration), a);
  if(item.size_start_scale != 1.f && item.size_start_scale != 0.f)
    node.AddMember("size_start_scale", double(item.size_start_scale), a);

  return node;
  }

int32_t remapSlotIndex(int32_t desiredSlot,
                       const std::array<int32_t, MenuDefinitions::Menu::item_count>& slotToRoot) {
  if(desiredSlot < 0)
    return -1;
  for(uint32_t step = 0; step < MenuDefinitions::Menu::item_count; ++step) {
    const uint32_t idx = (uint32_t(desiredSlot) + step) % MenuDefinitions::Menu::item_count;
    if(slotToRoot[idx] >= 0)
      return slotToRoot[idx];
    }
  return -1;
  }

void writeThemesJson(const fs::path& uiDir) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json themes(rapidjson::kArrayType);

  Json def(rapidjson::kObjectType);
  addStr(def, "id", "gothic:default", a);
  addStr(def, "panel_back_tex", "MENU_INGAME.TGA", a);
  addStr(def, "slot_tex", "INV_SLOT.TGA", a);
  addStr(def, "selection_tex", "INV_SLOT_HIGHLIGHTED.TGA", a);
  addStr(def, "slider_knob_tex", "MENU_SLIDER_POS.TGA", a);
  addStr(def, "font_normal", "FONT_OLD_10_WHITE.TGA", a);
  addStr(def, "font_highlight", "FONT_OLD_10_WHITE_HI.TGA", a);
  addStr(def, "font_disabled", "FONT_OLD_10_WHITE.TGA", a);
  addStr(def, "font_red", "FONT_OLD_10_WHITE_HI.TGA", a);
  addStr(def, "accent_color", "#E09838FF", a);
  addStr(def, "text_color", "#F0EAD8FF", a);
  addStr(def, "danger_color", "#D84434FF", a);
  def.AddMember("padding", 12, a);
  def.AddMember("gap", 8, a);
  def.AddMember("opacity", 1.0, a);
  themes.PushBack(std::move(def), a);

  doc.AddMember("ui_themes", std::move(themes), a);
  writeJsonFile(uiDir / "themes.json", doc);
  }

void writeHudJson(const fs::path& uiDir) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json screens(rapidjson::kArrayType);

  Json scr(rapidjson::kObjectType);
  addStr(scr, "id", "gothic:hud", a);
  addStr(scr, "theme_id", "gothic:default", a);
  addStr(scr, "title", "Gothic HUD", a);
  scr.AddMember("bounds", makeRectPx(0, 0, 1920, 1080, a), a);
  scr.AddMember("pause_game", false, a);
  scr.AddMember("exclusive", false, a);

  Json root(rapidjson::kArrayType);
  auto addBar = [&](const char* id, const char* bind, const char* vis, const char* tex,
                    const char* label, int32_t x, int32_t y, int32_t w, int32_t h) {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", id, a);
    addStr(n, "kind", "bar", a);
    addStr(n, "bind", bind, a);
    addStr(n, "visible_when", vis, a);
    addStr(n, "texture", tex, a);
    addStr(n, "label", label, a);
    n.AddMember("rect", makeRectPx(x, y, w, h, a), a);
    root.PushBack(std::move(n), a);
    };
  auto addText = [&](const char* id, const char* bind, const char* vis, const char* tex,
                     const char* align, int32_t x, int32_t y, int32_t w, int32_t h) {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", id, a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", bind, a);
    if(vis != nullptr && *vis != '\0')
      addStr(n, "visible_when", vis, a);
    if(tex != nullptr && *tex != '\0')
      addStr(n, "texture", tex, a);
    addStr(n, "align", align, a);
    n.AddMember("rect", makeRectPx(x, y, w, h, a), a);
    root.PushBack(std::move(n), a);
    };

  addBar("hud_hp",      "hero.hp",      "opt.showHealthBar",                        "BAR_HEALTH.TGA", "HP",      10,   1044, 180, 26);
  addBar("hud_stamina", "hero.stamina", "hero.has_melee_weapon",                    "BAR_MISC.TGA",   "Stamina", 10,   1012, 180, 22);
  addBar("hud_mana",    "hero.mana",    "opt.showManaBar && hero.is_mage_or_inv",   "BAR_MANA.TGA",   "Mana",    1730, 1044, 180, 26);
  addBar("hud_dive",    "hero.dive",    "opt.showSwimBar && hero.is_diving",        "BAR_MISC.TGA",   "Air",     870,  1044, 180, 26);
  addText("hud_focus",    "hero.focus_name", "hero.has_focus",    "FOCUS_HIGHLIGHT.TGA", "center", 760,  40, 400, 32);
  addText("hud_fps",      "gothic.fps",      "gothic.show_fps",   "",                    "left",   8,    8,  220, 24);
  addText("hud_clock",    "gothic.clock",    "gothic.show_clock", "",                    "right",  1760, 8,  150, 24);
  addText("hud_messages", "dialog.messages", "",                  "",                    "center", 460,  24, 1000, 140);
  addBar("hud_loading_bar", "gothic.loading_progress", "gothic.is_loading", "PROGRESS_BAR.TGA", "Loading", 1420, 120, 320, 28);

  scr.AddMember("root", std::move(root), a);
  screens.PushBack(std::move(scr), a);
  doc.AddMember("ui_screens", std::move(screens), a);
  writeJsonFile(uiDir / "hud.json", doc);
  }

void writeInventoryJson(const fs::path& uiDir) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json screens(rapidjson::kArrayType);

  Json scr(rapidjson::kObjectType);
  addStr(scr, "id", "gothic:inventory", a);
  addStr(scr, "theme_id", "gothic:default", a);
  addStr(scr, "title", "Inventory", a);
  addStr(scr, "back_tex", "INV_BACK.TGA", a);
  scr.AddMember("bounds", makeRectPx(0, 0, 1920, 1080, a), a);
  scr.AddMember("pause_game", false, a);
  scr.AddMember("exclusive", true, a);

  Json root(rapidjson::kArrayType);
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "inv_other_header", a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", "inv.other_title", a);
    addStr(n, "visible_when", "inv.has_other", a);
    addStr(n, "texture", "INV_SLOT.TGA", a);
    addStr(n, "align", "center", a);
    n.AddMember("rect", makeRectPx(43, 70, 350, 34, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "inv_other_grid", a);
    addStr(n, "kind", "item_grid", a);
    addStr(n, "bind", "inv.other", a);
    addStr(n, "visible_when", "inv.has_other", a);
    addStr(n, "grid_source", "other_inv", a);
    addStr(n, "texture", "INV_SLOT.TGA", a);
    n.AddMember("columns", 5, a);
    n.AddMember("slot_size", 70, a);
    n.AddMember("drag_drop", true, a);
    n.AddMember("show_3d_preview", true, a);
    n.AddMember("rect", makeRectPx(43, 134, 350, 560, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "inv_gold_header", a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", "inv.gold", a);
    addStr(n, "visible_when", "inv.show_player", a);
    addStr(n, "texture", "INV_SLOT.TGA", a);
    addStr(n, "align", "center", a);
    n.AddMember("rect", makeRectPx(1737, 70, 140, 34, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "inv_player_grid", a);
    addStr(n, "kind", "item_grid", a);
    addStr(n, "bind", "inv.player", a);
    addStr(n, "visible_when", "inv.show_player", a);
    addStr(n, "grid_source", "player_inv", a);
    addStr(n, "texture", "INV_SLOT.TGA", a);
    n.AddMember("columns", 5, a);
    n.AddMember("slot_size", 70, a);
    n.AddMember("drag_drop", true, a);
    n.AddMember("show_3d_preview", true, a);
    n.AddMember("rect", makeRectPx(1527, 134, 350, 560, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "inv_tooltip", a);
    addStr(n, "kind", "card", a);
    addStr(n, "bind", "inv.selected_tooltip", a);
    addStr(n, "texture", "INV_BACK.TGA", a);
    n.AddMember("rect", makeRectPx(600, 760, 720, 300, a), a);
    root.PushBack(std::move(n), a);
  }

  scr.AddMember("root", std::move(root), a);
  screens.PushBack(std::move(scr), a);
  doc.AddMember("ui_screens", std::move(screens), a);
  writeJsonFile(uiDir / "inventory.json", doc);
  }

void writeDialogJson(const fs::path& uiDir) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json screens(rapidjson::kArrayType);

  Json scr(rapidjson::kObjectType);
  addStr(scr, "id", "gothic:dialog", a);
  addStr(scr, "theme_id", "gothic:default", a);
  addStr(scr, "title", "Dialog", a);
  scr.AddMember("bounds", makeRectPx(0, 0, 1920, 1080, a), a);
  scr.AddMember("pause_game", false, a);
  scr.AddMember("exclusive", false, a);

  Json root(rapidjson::kArrayType);
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "dlg_subtitle", a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", "dialog.subtitle", a);
    addStr(n, "visible_when", "dialog.show_subtitle", a);
    addStr(n, "texture", "DLG_AMBIENT.TGA", a);
    addStr(n, "align", "center", a);
    n.AddMember("wrap", true, a);
    n.AddMember("rect", makeRectPx(660, 20, 600, 100, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "dlg_choices", a);
    addStr(n, "kind", "dialog_choices", a);
    addStr(n, "bind", "dialog.choices", a);
    addStr(n, "visible_when", "dialog.has_choices", a);
    addStr(n, "texture", "DLG_CHOICE.TGA", a);
    n.AddMember("rect", makeRectPx(660, 820, 600, 240, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "dlg_printscreen", a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", "dialog.pscreen", a);
    addStr(n, "align", "center", a);
    n.AddMember("rect", makeRectPx(0, 0, 1920, 1080, a), a);
    root.PushBack(std::move(n), a);
  }

  scr.AddMember("root", std::move(root), a);
  screens.PushBack(std::move(scr), a);
  doc.AddMember("ui_screens", std::move(screens), a);
  writeJsonFile(uiDir / "dialog.json", doc);
  }

void writeDocumentJson(const fs::path& uiDir) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json screens(rapidjson::kArrayType);

  Json scr(rapidjson::kObjectType);
  addStr(scr, "id", "gothic:document", a);
  addStr(scr, "theme_id", "gothic:default", a);
  addStr(scr, "title", "Document", a);
  scr.AddMember("bounds", makeRectPx(0, 0, 1920, 1080, a), a);
  scr.AddMember("pause_game", false, a);
  scr.AddMember("exclusive", true, a);

  Json root(rapidjson::kArrayType);
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "doc_view", a);
    addStr(n, "kind", "document_view", a);
    addStr(n, "bind", "document.active", a);
    addStr(n, "texture", "U.TGA", a);
    n.AddMember("rect", makeRectPx(160, 80, 1600, 920, a), a);
    root.PushBack(std::move(n), a);
  }

  scr.AddMember("root", std::move(root), a);
  screens.PushBack(std::move(scr), a);
  doc.AddMember("ui_screens", std::move(screens), a);
  writeJsonFile(uiDir / "document.json", doc);
  }

void writeChapterJson(const fs::path& uiDir) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json screens(rapidjson::kArrayType);

  Json scr(rapidjson::kObjectType);
  addStr(scr, "id", "gothic:chapter", a);
  addStr(scr, "theme_id", "gothic:default", a);
  addStr(scr, "title", "Chapter", a);
  addStr(scr, "back_tex", "LOADING.TGA", a);
  scr.AddMember("bounds", makeRectPx(0, 0, 1920, 1080, a), a);
  scr.AddMember("pause_game", true, a);
  scr.AddMember("exclusive", true, a);

  Json root(rapidjson::kArrayType);
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "chapter_bg", a);
    addStr(n, "kind", "image", a);
    addStr(n, "bind", "chapter.image", a);
    addStr(n, "texture", "LOADING.TGA", a);
    n.AddMember("rect", makeRectPx(560, 240, 800, 600, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "chapter_title", a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", "chapter.title", a);
    addStr(n, "font", "FONT_OLD_20_WHITE.TGA", a);
    addStr(n, "align", "center", a);
    n.AddMember("rect", makeRectPx(560, 290, 800, 60, a), a);
    root.PushBack(std::move(n), a);
  }
  {
    Json n(rapidjson::kObjectType);
    addStr(n, "id", "chapter_subtitle", a);
    addStr(n, "kind", "text", a);
    addStr(n, "bind", "chapter.subtitle", a);
    addStr(n, "font", "FONT_OLD_10_WHITE.TGA", a);
    addStr(n, "align", "center", a);
    n.AddMember("rect", makeRectPx(560, 760, 800, 40, a), a);
    root.PushBack(std::move(n), a);
  }

  scr.AddMember("root", std::move(root), a);
  screens.PushBack(std::move(scr), a);
  doc.AddMember("ui_screens", std::move(screens), a);
  writeJsonFile(uiDir / "chapter.json", doc);
  }

void writeMenusJson(const fs::path& uiDir, const MenuDefinitions::Catalog* catalog, bool russian) {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json screens(rapidjson::kArrayType);

  if(catalog != nullptr) {
    for(const auto& [menuName, menu] : catalog->menus) {
      Json scr(rapidjson::kObjectType);
      addStr(scr, "id", resolveMenuScreenId(menuName), a);
      addStr(scr, "theme_id", "gothic:default", a);
      addStr(scr, "title", menuTitleFor(menuName), a);
      if(!menu.back_pic.empty())
        addStr(scr, "back_tex", menu.back_pic, a);
      if(!menu.back_world.empty())
        addStr(scr, "back_world", menu.back_world, a);
      if(!menu.music_theme.empty())
        addStr(scr, "music_theme", menu.music_theme, a);

      const int32_t infoX = catalog->infoPosition ? catalog->infoPosition->first  : 1000;
      const int32_t infoY = catalog->infoPosition ? catalog->infoPosition->second : 7500;
      scr.AddMember("bounds",
                    makeRect8192(menu.pos_x, menu.pos_y, menu.dim_x, menu.dim_y,
                                 infoX, infoY, 0, 0,
                                 bool(menu.flags & MenuDefinitions::MenuFlag::DONT_SCALE_DIMENSION),
                                 bool(menu.flags & MenuDefinitions::MenuFlag::DONT_SCALE_POSITION),
                                 bool(menu.flags & MenuDefinitions::MenuFlag::ALIGN_CENTER),
                                 a),
                    a);

      scr.AddMember("alpha", menu.alpha, a);
      scr.AddMember("event_timer_ms", menu.event_timer_msec, a);
      scr.AddMember("flags", encodeMenuFlags(menu.flags, a), a);

      std::array<int32_t, MenuDefinitions::Menu::item_count> slotToRoot{};
      slotToRoot.fill(-1);
      Json root(rapidjson::kArrayType);
      for(uint32_t idx = 0; idx < MenuDefinitions::Menu::item_count; ++idx) {
        if(menu.items[idx].empty())
          continue;
        slotToRoot[idx] = int32_t(root.Size());
        const auto* itemPtr = findMenuItem(*catalog, menu.items[idx]);
        root.PushBack(encodeMenuItemNode(menu.items[idx], itemPtr, *catalog, a), a);
        }

      scr.AddMember("default_outgame", remapSlotIndex(menu.default_outgame, slotToRoot), a);
      scr.AddMember("default_ingame",  remapSlotIndex(menu.default_ingame,  slotToRoot), a);
      scr.AddMember("pause_game", true, a);
      scr.AddMember("exclusive", bool(menu.flags & MenuDefinitions::MenuFlag::EXCLUSIVE), a);
      scr.AddMember("root", std::move(root), a);
      scr.AddMember("actions", Json(rapidjson::kArrayType), a);

      addMenuScenes(scr, resolveMenuScreenId(menuName), russian, a);
      screens.PushBack(std::move(scr), a);
      }
    }

  doc.AddMember("ui_screens", std::move(screens), a);
  writeJsonFile(uiDir / "menus.json", doc);
  }

std::optional<MenuDefinitions::Catalog> loadMenuCatalog(const fs::path& out, bool* russian = nullptr) {
  std::vector<std::string> candidateShas;
  if(fs::is_regular_file(out / "programs" / "programs.json")) {
    const auto programs = ProgramData::readIndex(out / "programs");
    if(fs::is_regular_file(out / "outputunits" / "outputunits.json")) {
      const auto units = OutputUnits::readIndex(out / "outputunits");
      if(const auto stock = ProgramData::stockSelection(programs, units)) {
        if(stock->profile != nullptr)
          candidateShas.emplace_back(stock->profile->menuSha256);
        }
      }
    for(const auto& [name, sha] : programs.programs) {
      (void)name;
      if(NativeBaseCatalog::menuProfile(sha) != nullptr)
        candidateShas.push_back(sha);
      }
    }
  for(const auto* profile : NativeBaseCatalog::profiles)
    candidateShas.emplace_back(profile->menuSha256);

  for(const auto& sha : candidateShas) {
    if(sha.empty())
      continue;
    const auto sec = MenuDefinitions::section(out, sha);
    if(fs::is_regular_file(sec)) {
      if(russian != nullptr)
        *russian = NativeBaseCatalog::menuProfile(sha) == &NativeBaseCatalog::russian;
      return MenuDefinitions::read(out, sha);
      }
    }
  return std::nullopt;
  }

void patchManifestUiList(const fs::path& out, const std::vector<std::string>& uiFiles) {
  const fs::path manifestPath = out / "mod.json";
  rapidjson::Document doc;
  if(fs::is_regular_file(manifestPath)) {
    doc = readJsonFile(manifestPath);
    } else {
    doc.SetObject();
    auto& a = doc.GetAllocator();
    addStr(doc, "id", "base_gothic", a);
    addStr(doc, "version", "1.0.0", a);
    addStr(doc, "kind", "game", a);
    addStr(doc, "title", "Gothic II: Night of the Raven", a);
    addStr(doc, "sdk_api", "^4.0", a);
    doc.AddMember("state_schema", 1u, a);
    Json game(rapidjson::kObjectType);
    addStr(game, "entry_world", "NEWWORLD.ZEN", a);
    doc.AddMember("game", std::move(game), a);
    doc.AddMember("data", Json(rapidjson::kArrayType), a);
    doc.AddMember("patches", Json(rapidjson::kArrayType), a);
    }

  auto& a = doc.GetAllocator();
  if(doc.HasMember("ui"))
    doc.RemoveMember("ui");
  Json uiArr(rapidjson::kArrayType);
  for(const auto& rel : uiFiles)
    addStrRaw(uiArr, rel, a);
  doc.AddMember("ui", std::move(uiArr), a);
  writeJsonFile(manifestPath, doc);
  }

} // namespace

void exportUi(const fs::path& out) {
  const fs::path uiDir = out / "ui";
  fs::create_directories(uiDir);

  bool       russian = false;
  const auto catalog = loadMenuCatalog(out, &russian);

  writeThemesJson(uiDir);
  writeHudJson(uiDir);
  writeInventoryJson(uiDir);
  writeDialogJson(uiDir);
  writeDocumentJson(uiDir);
  writeChapterJson(uiDir);
  writeMenusJson(uiDir, catalog ? &*catalog : nullptr, russian);

  const std::vector<std::string> uiFiles = {
    "ui/themes.json",
    "ui/hud.json",
    "ui/inventory.json",
    "ui/dialog.json",
    "ui/document.json",
    "ui/chapter.json",
    "ui/menus.json",
    };
  patchManifestUiList(out, uiFiles);
  }

void verifyUi(const fs::path& base, const MenuDefinitions::Catalog* expectedCatalog) {
  const auto require = [](bool ok, const std::string& msg) {
    if(!ok)
      throw std::runtime_error("base_gothic ui verify: " + msg);
    };

  const fs::path manifestPath = base / "mod.json";
  require(fs::is_regular_file(manifestPath), "missing mod.json");
  const auto manifest = readJsonFile(manifestPath);
  require(manifest.HasMember("ui") && manifest["ui"].IsArray() && !manifest["ui"].Empty(),
          "mod.json missing non-empty 'ui' array");

  std::set<std::string> listedFiles;
  std::set<std::string> themeIds;
  std::map<std::string, const rapidjson::Value*> screensById;
  std::vector<rapidjson::Document> parsedDocs;

  for(const auto& entry : manifest["ui"].GetArray()) {
    require(entry.IsString(), "mod.json 'ui' entry must be a string");
    const std::string rel(entry.GetString(), entry.GetStringLength());
    require(!rel.empty() && rel.front() != '/' && rel.find('\\') == std::string::npos &&
            rel.find("..") == std::string::npos,
            "unsafe mod.json 'ui' path: " + rel);
    require(listedFiles.insert(rel).second, "duplicate mod.json 'ui' path: " + rel);
    const fs::path file = base / rel;
    require(fs::is_regular_file(file) && !fs::is_symlink(file), "missing or symlink UI file: " + rel);
    parsedDocs.push_back(readJsonFile(file));
    }

  for(const auto& doc : parsedDocs) {
    if(doc.HasMember("ui_themes")) {
      require(doc["ui_themes"].IsArray(), "'ui_themes' must be an array");
      for(const auto& t : doc["ui_themes"].GetArray()) {
        require(t.IsObject() && t.HasMember("id") && t["id"].IsString(), "ui_theme missing 'id'");
        themeIds.emplace(t["id"].GetString(), t["id"].GetStringLength());
        }
      }
    if(doc.HasMember("ui_screens")) {
      require(doc["ui_screens"].IsArray(), "'ui_screens' must be an array");
      for(const auto& s : doc["ui_screens"].GetArray()) {
        require(s.IsObject() && s.HasMember("id") && s["id"].IsString(), "ui_screen missing 'id'");
        const std::string sid(s["id"].GetString(), s["id"].GetStringLength());
        require(!sid.empty(), "empty ui_screen id");
        screensById[sid] = &s;
        }
      }
    }

  require(themeIds.contains("gothic:default") || themeIds.contains("base_gothic:default"),
          "missing gothic:default theme");
  for(const char* coreId : {"gothic:hud", "gothic:inventory", "gothic:dialog", "gothic:document", "gothic:chapter"}) {
    const std::string altId = std::string("base_gothic:") + std::string(coreId).substr(7);
    require(screensById.contains(coreId) || screensById.contains(altId),
            std::string("missing core UI screen ") + coreId);
    }

  std::optional<MenuDefinitions::Catalog> diskCatalog;
  const MenuDefinitions::Catalog* catalog = expectedCatalog;
  if(catalog == nullptr) {
    diskCatalog = loadMenuCatalog(base);
    if(diskCatalog)
      catalog = &*diskCatalog;
    }

  if(catalog != nullptr) {
    for(const auto& [menuName, menu] : catalog->menus) {
      const std::string sid = resolveMenuScreenId(menuName);
      auto sIt = screensById.find(sid);
      if(sIt == screensById.end() && sid.rfind("gothic:", 0) == 0)
        sIt = screensById.find("base_gothic:" + sid.substr(7));
      require(sIt != screensById.end(), "missing exported UI screen for menu " + menuName + " (" + sid + ")");
      const auto& sObj = *sIt->second;

      const auto getStr = [](const rapidjson::Value& o, const char* key) -> std::string {
        auto it = o.FindMember(key);
        return (it != o.MemberEnd() && it->value.IsString())
                 ? std::string(it->value.GetString(), it->value.GetStringLength())
                 : std::string{};
        };
      require(getStr(sObj, "back_tex") == sanitizeUtf8(menu.back_pic),
              menuName + ": back_tex mismatch");
      require(getStr(sObj, "back_world") == sanitizeUtf8(menu.back_world) || sObj.HasMember("back_scenes"), // the package's own
              menuName + ": back_world mismatch");
      require(getStr(sObj, "music_theme") == sanitizeUtf8(menu.music_theme),
              menuName + ": music_theme mismatch");
      require(sObj.HasMember("root") && sObj["root"].IsArray(), menuName + ": missing root array");

      size_t expectedCount = 0;
      for(const auto& itemName : menu.items)
        if(!itemName.empty())
          ++expectedCount;
      require(sObj["root"].Size() == expectedCount,
              menuName + ": item count mismatch (" + std::to_string(sObj["root"].Size()) +
              " vs " + std::to_string(expectedCount) + ")");

      size_t rootIdx = 0;
      for(const auto& itemName : menu.items) {
        if(itemName.empty())
          continue;
        const auto& nObj = sObj["root"][rapidjson::SizeType(rootIdx++)];
        require(nObj.IsObject() && getStr(nObj, "id") == sanitizeUtf8(itemName),
                menuName + ": item id mismatch at index " + std::to_string(rootIdx - 1));
        }
      }
    }
  }

} // namespace BaseGothicUi
