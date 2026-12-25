#include "modhost.h"
#include "modhost_internal.h"
#include "modkit_text.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace modkit {

using detail::runtimeFromUpvalue;
using detail::toLowerAscii;

namespace {

std::string readLuaStr(lua_State* L, int tblIdx, const char* key) {
  std::string out;
  lua_getfield(L, tblIdx, key);
  if(lua_type(L, -1) == LUA_TSTRING)
    out.assign(detail::checkedText(L, -1));
  lua_pop(L, 1);
  return out;
  }

bool containsCaseInsensitive(std::string_view haystack, std::string_view needleLower) {
  if(needleLower.empty())
    return true;
  return toLowerAscii(haystack).find(needleLower) != std::string::npos;
  }

std::string normalizeModHotkey(std::string_view raw) {
  if(raw.empty())
    return {};
  const std::string low = toLowerAscii(raw);
  for(const auto k : AllowedModHotkeys) {
    if(toLowerAscii(k) == low)
      return std::string(k);
    }
  return {};
  }

std::string formatSliderText(double v, float step) {
  char buf[48];
  if(std::fabs(double(step) - std::round(double(step))) < 1e-4)
    std::snprintf(buf, sizeof(buf), "%.0f", std::round(v));
  else
    std::snprintf(buf, sizeof(buf), "%.2f", v);
  return std::string(buf);
  }

bool qualifyModKey(std::string_view modId, std::string_view rawId,
                   std::string& fullId, std::string& shortId) {
  if(rawId.empty())
    return false;
  const size_t colon = rawId.find(':');
  if(colon == std::string_view::npos) {
    shortId = std::string(rawId);
    fullId  = std::string(modId) + ":" + shortId;
    } else {
    fullId  = std::string(rawId);
    shortId = std::string(rawId.substr(colon + 1));
    }
  const std::string prefix = std::string(modId) + ":";
  if(shortId.empty() || !ContentRegistry::isValidCanonicalId(fullId) || fullId.rfind(prefix, 0) != 0)
    return false;
  return true;
  }

ItemPropValue defaultValueOf(const RegisteredSettingDef& def) {
  switch(def.kind) {
    case ModSettingKind::Toggle: return def.defaultBool;
    case ModSettingKind::Slider: return def.defaultNum;
    case ModSettingKind::Choice: return def.defaultStr;
    }
  return def.defaultBool;
  }

void pushPropValueToLua(lua_State* L, const ItemPropValue& v) {
  if(std::holds_alternative<bool>(v))
    lua_pushboolean(L, std::get<bool>(v) ? 1 : 0);
  else if(std::holds_alternative<int64_t>(v))
    lua_pushnumber(L, double(std::get<int64_t>(v)));
  else if(std::holds_alternative<double>(v))
    lua_pushnumber(L, std::get<double>(v));
  else if(std::holds_alternative<std::string>(v)) {
    const auto& s = std::get<std::string>(v);
    lua_pushlstring(L, s.data(), s.size());
    } else {
    lua_pushnil(L);
    }
  }

} // namespace

void ModHost::bindUiGlobals(ModRuntime& mod, lua_State* L) {
  lua_newtable(L);

  auto bindFn = [&](const char* field, const char* dbg, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, dbg, 1);
    lua_setfield(L, -2, field);
    };

  // ui.register_panel(spec) -> boolean
  bindFn("register_panel", "ui.register_panel", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "ui.register_panel is forbidden inside a read-only synchronous hook");
    luaL_checktype(s, 1, LUA_TTABLE);
    std::string rawId = readLuaStr(s, 1, "id");
    std::string title = readLuaStr(s, 1, "title");
    std::string desc  = readLuaStr(s, 1, "description");
    std::string cat   = readLuaStr(s, 1, "category");
    std::string icon  = readLuaStr(s, 1, "icon_item");

    std::string fullId, shortId;
    if(!qualifyModKey(rt->manifest.id, rawId, fullId, shortId)) {
      lua_pushboolean(s, 0);
      return 1;
      }
    if(!icon.empty() && !ContentRegistry::isValidCanonicalId(icon))
      icon.clear();
    if(title.empty())
      title = shortId;

    for(auto& existing : rt->registeredPanels) {
      if(existing.id == fullId) {
        existing.title       = std::move(title);
        existing.description = std::move(desc);
        existing.category    = std::move(cat);
        existing.iconItem    = std::move(icon);
        lua_pushboolean(s, 1);
        return 1;
        }
      }
    if(rt->registeredPanels.size() >= UiLimits::MaxRegisteredPanelsPerMod) {
      lua_pushboolean(s, 0);
      return 1;
      }
    RegisteredPanelDef def;
    def.id          = std::move(fullId);
    def.ownerMod    = rt->manifest.id;
    def.title       = std::move(title);
    def.description = std::move(desc);
    def.category    = std::move(cat);
    def.iconItem    = std::move(icon);
    rt->registeredPanels.push_back(std::move(def));
    lua_pushboolean(s, 1);
    return 1;
    });

  // ui.register_setting(spec) -> boolean
  bindFn("register_setting", "ui.register_setting", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "ui.register_setting is forbidden inside a read-only synchronous hook");
    luaL_checktype(s, 1, LUA_TTABLE);
    std::string rawId   = readLuaStr(s, 1, "id");
    std::string label   = readLuaStr(s, 1, "label");
    std::string desc    = readLuaStr(s, 1, "description");
    std::string kindStr = readLuaStr(s, 1, "kind");

    std::string fullId, shortId;
    if(!qualifyModKey(rt->manifest.id, rawId, fullId, shortId)) {
      lua_pushboolean(s, 0);
      return 1;
      }
    if(label.empty())
      label = shortId;

    RegisteredSettingDef def;
    def.id          = fullId;
    def.shortId     = shortId;
    def.ownerMod    = rt->manifest.id;
    def.label       = std::move(label);
    def.description = std::move(desc);

    if(kindStr == "slider")
      def.kind = ModSettingKind::Slider;
    else if(kindStr == "choice")
      def.kind = ModSettingKind::Choice;
    else
      def.kind = ModSettingKind::Toggle;

    if(def.kind == ModSettingKind::Toggle) {
      lua_getfield(s, 1, "default");
      if(lua_type(s, -1) == LUA_TBOOLEAN)
        def.defaultBool = lua_toboolean(s, -1) != 0;
      lua_pop(s, 1);
      } else if(def.kind == ModSettingKind::Slider) {
      lua_getfield(s, 1, "min");
      if(lua_type(s, -1) == LUA_TNUMBER) def.minVal = float(lua_tonumber(s, -1));
      lua_pop(s, 1);
      lua_getfield(s, 1, "max");
      if(lua_type(s, -1) == LUA_TNUMBER) def.maxVal = float(lua_tonumber(s, -1));
      lua_pop(s, 1);
      lua_getfield(s, 1, "step");
      if(lua_type(s, -1) == LUA_TNUMBER) def.step = float(lua_tonumber(s, -1));
      lua_pop(s, 1);
      if(def.maxVal < def.minVal)
        std::swap(def.minVal, def.maxVal);
      if(def.step <= 0.f)
        def.step = 1.f;
      def.defaultNum = double(def.minVal);
      lua_getfield(s, 1, "default");
      if(lua_type(s, -1) == LUA_TNUMBER)
        def.defaultNum = double(quantizeSliderValue(def.minVal, def.maxVal, def.step, float(lua_tonumber(s, -1))));
      lua_pop(s, 1);
      } else {
      lua_getfield(s, 1, "options");
      if(lua_istable(s, -1)) {
        const int n = lua_objlen(s, -1);
        for(int i = 1; i <= n && def.options.size() < UiLimits::MaxTabsOptions; ++i) {
          lua_rawgeti(s, -1, i);
          if(lua_type(s, -1) == LUA_TSTRING) {
            size_t l = 0;
            const char* str = lua_tolstring(s, -1, &l);
            std::string val(str, l);
            if(!val.empty())
              def.options.push_back(UiOptionItem{val, val, "", "", PanelTone::Normal, true});
            } else if(lua_istable(s, -1)) {
            UiOptionItem opt;
            opt.id    = readLuaStr(s, -1, "id");
            opt.label = readLuaStr(s, -1, "label");
            if(opt.label.empty()) opt.label = opt.id;
            if(!opt.id.empty())
              def.options.push_back(std::move(opt));
            }
          lua_pop(s, 1);
          }
        }
      lua_pop(s, 1);
      if(def.options.empty()) {
        lua_pushboolean(s, 0);
        return 1;
        }
      def.defaultStr = readLuaStr(s, 1, "default");
      bool validDef = false;
      for(const auto& o : def.options)
        if(o.id == def.defaultStr) { validDef = true; break; }
      if(!validDef)
        def.defaultStr = def.options.front().id;
      }

    // Seed ModStateStore with default ONLY if absent so player edits survive reload & save/load.
    const std::string stateKey = "cfg:" + def.shortId;
    if(!rt->host->state.get(rt->manifest.id, stateKey).has_value())
      rt->host->state.set(rt->manifest.id, stateKey, defaultValueOf(def));

    for(auto& existing : rt->registeredSettings) {
      if(existing.id == fullId) {
        existing = std::move(def);
        lua_pushboolean(s, 1);
        return 1;
        }
      }
    if(rt->registeredSettings.size() >= UiLimits::MaxSettingsPerMod) {
      lua_pushboolean(s, 0);
      return 1;
      }
    rt->registeredSettings.push_back(std::move(def));
    lua_pushboolean(s, 1);
    return 1;
    });

  // ui.get_setting(id) -> boolean | number | string | nil
  bindFn("get_setting", "ui.get_setting", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* raw = luaL_checklstring(s, 1, &len);
    std::string fullId, shortId;
    if(!qualifyModKey(rt->manifest.id, std::string_view(raw, len), fullId, shortId)) {
      lua_pushnil(s);
      return 1;
      }
    const auto val = rt->host->settingValue(rt->manifest.id, shortId);
    if(!val.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    pushPropValueToLua(s, *val);
    return 1;
    });

  // ui.register_hotkey(spec) -> boolean
  bindFn("register_hotkey", "ui.register_hotkey", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "ui.register_hotkey is forbidden inside a read-only synchronous hook");
    luaL_checktype(s, 1, LUA_TTABLE);
    std::string rawId   = readLuaStr(s, 1, "id");
    std::string label   = readLuaStr(s, 1, "label");
    std::string desc    = readLuaStr(s, 1, "description");
    std::string defKey  = normalizeModHotkey(readLuaStr(s, 1, "default_key"));
    std::string panelId = readLuaStr(s, 1, "panel_id");

    std::string fullId, shortId;
    if(!qualifyModKey(rt->manifest.id, rawId, fullId, shortId)) {
      lua_pushboolean(s, 0);
      return 1;
      }
    if(label.empty())
      label = shortId;

    if(!panelId.empty()) {
      std::string fullPanel, shortPanel;
      if(!qualifyModKey(rt->manifest.id, panelId, fullPanel, shortPanel)) {
        lua_pushboolean(s, 0);
        return 1;
        }
      panelId = std::move(fullPanel);
      }

    RegisteredHotkeyDef def;
    def.id          = fullId;
    def.shortId     = shortId;
    def.ownerMod    = rt->manifest.id;
    def.label       = std::move(label);
    def.description = std::move(desc);
    def.defaultKey  = defKey;
    def.panelId     = std::move(panelId);

    const std::string stateKey = "hotkey:" + def.shortId;
    const auto existingState = rt->host->state.get(rt->manifest.id, stateKey);
    if(!existingState.has_value()) {
      std::string initialKey = defKey;
      if(!initialKey.empty()) {
        // Avoid silent collisions with another enabled mod's active binding.
        for(const auto& other : rt->host->registeredHotkeys(true)) {
          if(other.id == fullId)
            continue;
          if(rt->host->hotkeyBinding(other.ownerMod, other.shortId) == initialKey) {
            initialKey.clear();
            break;
            }
          }
        }
      rt->host->state.set(rt->manifest.id, stateKey, initialKey);
      }

    for(auto& existing : rt->registeredHotkeys) {
      if(existing.id == fullId) {
        existing = std::move(def);
        lua_pushboolean(s, 1);
        return 1;
        }
      }
    if(rt->registeredHotkeys.size() >= UiLimits::MaxHotkeysPerMod) {
      lua_pushboolean(s, 0);
      return 1;
      }
    rt->registeredHotkeys.push_back(std::move(def));
    lua_pushboolean(s, 1);
    return 1;
    });

  lua_setglobal(L, "ui");
  }

std::vector<RegisteredPanelDef> ModHost::registeredPanels(bool onlyEnabled) const {
  std::vector<RegisteredPanelDef> out;
  for(const auto& m : mods) {
    if(onlyEnabled && !m->enabled)
      continue;
    for(const auto& p : m->registeredPanels) {
      if(out.size() >= UiLimits::MaxRegisteredPanelsTotal)
        return out;
      out.push_back(p);
      }
    }
  return out;
  }

std::vector<RegisteredSettingDef> ModHost::registeredSettings(bool onlyEnabled) const {
  std::vector<RegisteredSettingDef> out;
  for(const auto& m : mods) {
    if(onlyEnabled && !m->enabled)
      continue;
    for(const auto& s : m->registeredSettings) {
      if(out.size() >= UiLimits::MaxSettingsTotal)
        return out;
      out.push_back(s);
      }
    }
  return out;
  }

std::vector<RegisteredHotkeyDef> ModHost::registeredHotkeys(bool onlyEnabled) const {
  std::vector<RegisteredHotkeyDef> out;
  for(const auto& m : mods) {
    if(onlyEnabled && !m->enabled)
      continue;
    for(const auto& hk : m->registeredHotkeys) {
      if(out.size() >= UiLimits::MaxHotkeysTotal)
        return out;
      out.push_back(hk);
      }
    }
  return out;
  }

std::optional<ItemPropValue> ModHost::settingValue(std::string_view modId, std::string_view shortId) const {
  const std::string key = "cfg:" + std::string(shortId);
  if(auto stored = state.get(modId, key); stored.has_value())
    return stored;
  for(const auto& m : mods) {
    if(m->manifest.id != modId)
      continue;
    for(const auto& s : m->registeredSettings) {
      if(s.shortId == shortId)
        return defaultValueOf(s);
      }
    }
  return std::nullopt;
  }

std::string ModHost::hotkeyBinding(std::string_view modId, std::string_view shortId) const {
  const std::string key = "hotkey:" + std::string(shortId);
  if(auto stored = state.get(modId, key); stored.has_value() && std::holds_alternative<std::string>(*stored)) {
    const std::string& raw = std::get<std::string>(*stored);
    return raw.empty() ? std::string{} : normalizeModHotkey(raw);
    }
  for(const auto& m : mods) {
    if(m->manifest.id != modId)
      continue;
    for(const auto& hk : m->registeredHotkeys) {
      if(hk.shortId == shortId)
        return hk.defaultKey;
      }
    }
  return {};
  }

bool ModHost::dispatchHotkey(IWorldAdapter& world, std::string_view keyName, std::string_view activePanelId) {
  const std::string norm = normalizeModHotkey(keyName);
  if(norm.empty())
    return false;
  for(const auto& m : mods) {
    if(!m->enabled)
      continue;
    for(const auto& hk : m->registeredHotkeys) {
      if(hotkeyBinding(m->manifest.id, hk.shortId) != norm)
        continue;
      ModEvent ev;
      ev.name = "modkit:hotkey";
      ev.payload.emplace("hotkey_id", hk.id);
      ev.payload.emplace("mod_id",    m->manifest.id);
      ev.payload.emplace("key",       norm);
      ev.payload.emplace("player",    int64_t(world.heroId().raw));
      emitEvent(world, ev);
      if(!hk.panelId.empty()) {
        if(!activePanelId.empty() && activePanelId == hk.panelId)
          world.closePanel();
        else
          dispatchOpenPanel(world, hk.panelId, world.heroId());
        }
      return true;
      }
    }
  return false;
  }

PanelSpec ModHost::buildModHubPanel() const {
  const auto panels   = registeredPanels(true);
  const auto settings = registeredSettings(true);
  const auto hotkeys  = registeredHotkeys(true);
  const auto stList     = statuses();
  const auto conflicts  = (activeRegistry != nullptr) ? activeRegistry->patchConflicts()
                                                      : std::vector<PatchProvenanceRecord>{};
  const auto history    = (activeRegistry != nullptr) ? activeRegistry->patchHistory()
                                                      : std::vector<PatchProvenanceRecord>{};

  PanelSpec spec;
  spec.id       = "gothic:mod_hub";
  spec.title    = "Mod Hub";
  spec.subtitle = "Mod Panels, Settings & Hotkeys, and Runtime";
  spec.ownerMod = "gothic";
  spec.width    = 790;
  spec.height   = 620;

  // Top 4-tab strip
  UiNode tabs;
  tabs.kind     = UiNodeKind::Tabs;
  tabs.id       = "hub_tab";
  if(hubState.activeTab == "settings")
    tabs.selected = "settings";
  else if(hubState.activeTab == "mods")
    tabs.selected = "mods";
  else if(hubState.activeTab == "provenance")
    tabs.selected = "provenance";
  else
    tabs.selected = "panels";
  tabs.options.push_back(UiOptionItem{"panels",     "Panels",              "", std::to_string(panels.size()), PanelTone::Accent, true});
  tabs.options.push_back(UiOptionItem{"settings",   "Settings & Keys",     "", std::to_string(settings.size() + hotkeys.size()), PanelTone::Good, true});
  tabs.options.push_back(UiOptionItem{"mods",       "Loaded Mods",         "",
                                      conflicts.empty()
                                        ? std::to_string(stList.size())
                                        : std::to_string(stList.size()) + " (" + std::to_string(conflicts.size()) + "!)",
                                      conflicts.empty() ? PanelTone::Normal : PanelTone::Warn, true});
  tabs.options.push_back(UiOptionItem{"provenance", "Patches & Conflicts", "",
                                      conflicts.empty()
                                        ? std::to_string(history.size())
                                        : std::to_string(history.size()) + " (" + std::to_string(conflicts.size()) + "!)",
                                      conflicts.empty() ? PanelTone::Accent : PanelTone::Warn, true});
  spec.body.push_back(std::move(tabs));

  if(spec.body[0].selected == "panels") {
    UiNode search;
    search.kind        = UiNodeKind::Input;
    search.id          = "panel_search";
    search.label       = "Filter Mod Panels";
    search.value       = hubState.panelSearch;
    search.placeholder = "Type panel title, mod id, or category...";
    search.maxLength   = 48;
    spec.body.push_back(std::move(search));

    const std::string q = toLowerAscii(hubState.panelSearch);
    std::vector<const RegisteredPanelDef*> filtered;
    const RegisteredPanelDef* chosen = nullptr;
    for(const auto& p : panels) {
      if(containsCaseInsensitive(p.title, q) ||
         containsCaseInsensitive(p.ownerMod, q) ||
         containsCaseInsensitive(p.category, q) ||
         containsCaseInsensitive(p.description, q)) {
        filtered.push_back(&p);
        if(p.id == hubState.selectedPanel)
          chosen = &p;
        }
      }
    if(chosen == nullptr && !filtered.empty())
      chosen = filtered.front();

    UiNode list;
    list.kind       = UiNodeKind::List;
    list.id         = "panel_list";
    list.flex       = 1.0f;
    list.maxVisible = 6;
    list.selected   = chosen ? chosen->id : std::string{};
    for(const auto* p : filtered) {
      UiOptionItem item;
      item.id    = p->id;
      item.label = p->title;
      item.badge = !p->category.empty() ? p->category : p->ownerMod;
      item.tone  = PanelTone::Accent;
      list.options.push_back(std::move(item));
      }

    UiNode detail;
    detail.kind = UiNodeKind::Card;
    detail.flex = 1.4f;
    if(chosen != nullptr) {
      detail.title = chosen->title;
      detail.tone  = PanelTone::Accent;

      // Find any bound hotkey that launches this panel
      std::string boundKey;
      for(const auto& hk : hotkeys) {
        if(hk.panelId == chosen->id) {
          boundKey = hotkeyBinding(hk.ownerMod, hk.shortId);
          if(!boundKey.empty())
            break;
          }
        }

      UiNode metaCol;
      metaCol.kind = UiNodeKind::VStack;
      metaCol.gap  = 6;
      metaCol.flex = 1.0f;

      if(!chosen->category.empty() || !boundKey.empty()) {
        UiNode badgeRow;
        badgeRow.kind = UiNodeKind::HStack;
        badgeRow.gap  = 8;
        if(!chosen->category.empty()) {
          UiNode b;
          b.kind = UiNodeKind::Badge;
          b.text = chosen->category;
          b.tone = PanelTone::Good;
          badgeRow.children.push_back(std::move(b));
          }
        if(!boundKey.empty()) {
          UiNode hkB;
          hkB.kind = UiNodeKind::Badge;
          hkB.text = "Key: " + boundKey;
          hkB.tone = PanelTone::Accent;
          badgeRow.children.push_back(std::move(hkB));
          }
        metaCol.children.push_back(std::move(badgeRow));
        }

      UiNode kvMod;
      kvMod.kind  = UiNodeKind::KeyValue;
      kvMod.label = "Owner Mod";
      kvMod.value = chosen->ownerMod;
      kvMod.tone  = PanelTone::Normal;
      metaCol.children.push_back(std::move(kvMod));

      UiNode kvId;
      kvId.kind  = UiNodeKind::KeyValue;
      kvId.label = "Panel ID";
      kvId.value = chosen->id;
      kvId.tone  = PanelTone::Muted;
      metaCol.children.push_back(std::move(kvId));

      if(!chosen->iconItem.empty()) {
        UiNode preview;
        preview.kind   = UiNodeKind::ItemPreview;
        preview.itemId = chosen->iconItem;
        preview.width  = 112;
        preview.height = 112;
        preview.spin   = true;

        UiNode headerRow;
        headerRow.kind     = UiNodeKind::HStack;
        headerRow.gap      = 12;
        headerRow.children = {std::move(metaCol), std::move(preview)};
        detail.children.push_back(std::move(headerRow));
        } else {
        detail.children.push_back(std::move(metaCol));
        }

      UiNode div;
      div.kind = UiNodeKind::Divider;
      detail.children.push_back(std::move(div));

      UiNode desc;
      desc.kind = UiNodeKind::Text;
      desc.text = chosen->description.empty()
          ? "Press Open Panel to launch this mod's interactive UI."
          : chosen->description;
      desc.tone = PanelTone::Normal;
      desc.wrap = true;
      detail.children.push_back(std::move(desc));
      } else {
      detail.title = "No Mod Panels";
      detail.tone  = PanelTone::Muted;
      UiNode emptyMsg;
      emptyMsg.kind = UiNodeKind::Text;
      emptyMsg.text = panels.empty()
          ? "No active mods have registered panels via ui.register_panel()."
          : "No panels match the current search filter.";
      emptyMsg.tone = PanelTone::Muted;
      emptyMsg.wrap = true;
      detail.children.push_back(std::move(emptyMsg));
      }

    UiNode row;
    row.kind     = UiNodeKind::HStack;
    row.gap      = 12;
    row.children = {std::move(list), std::move(detail)};
    spec.body.push_back(std::move(row));

    if(!conflicts.empty()) {
      UiNode conflictCard;
      conflictCard.kind  = UiNodeKind::Card;
      conflictCard.title = "Patch Conflicts (" + std::to_string(conflicts.size()) + ")";
      conflictCard.tone  = PanelTone::Warn;
      constexpr size_t kMaxConflictRows = 8;
      const size_t shown = std::min(conflicts.size(), kMaxConflictRows);
      for(size_t i = 0; i < shown; ++i) {
        const auto& c = conflicts[i];
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = c.targetId + "." + c.field;
        kv.value = c.previousModId + " -> " + c.modId;
        kv.tone  = PanelTone::Warn;
        conflictCard.children.push_back(std::move(kv));
        }
      if(conflicts.size() > kMaxConflictRows) {
        UiNode more;
        more.kind = UiNodeKind::Text;
        more.text = "... and " + std::to_string(conflicts.size() - kMaxConflictRows) + " more conflict(s)";
        more.tone = PanelTone::Muted;
        conflictCard.children.push_back(std::move(more));
        }
      spec.body.push_back(std::move(conflictCard));
      } else if(!history.empty()) {
      UiNode provCard;
      provCard.kind  = UiNodeKind::Card;
      provCard.title = "Patch Provenance (" + std::to_string(history.size()) + ")";
      provCard.tone  = PanelTone::Normal;
      constexpr size_t kMaxProvRows = 6;
      const size_t shown = std::min(history.size(), kMaxProvRows);
      for(size_t i = 0; i < shown; ++i) {
        const auto& r = history[i];
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = r.targetId + "." + r.field;
        kv.value = r.modId + " [" + r.op + "]";
        kv.tone  = PanelTone::Accent;
        provCard.children.push_back(std::move(kv));
        }
      if(history.size() > kMaxProvRows) {
        UiNode more;
        more.kind = UiNodeKind::Text;
        more.text = "... and " + std::to_string(history.size() - kMaxProvRows) + " more patched field(s)";
        more.tone = PanelTone::Muted;
        provCard.children.push_back(std::move(more));
        }
      spec.body.push_back(std::move(provCard));
      }

    spec.actions.push_back(PanelActionDef{"open_selected", "Open Panel", chosen != nullptr});
    spec.actions.push_back(PanelActionDef{"close", "Close", true});
    } else if(spec.body[0].selected == "settings") {
    // Settings & Keys tab
    std::vector<const ModRuntime*> cfgMods;
    const ModRuntime* chosenCfgMod = nullptr;
    for(const auto& m : mods) {
      if(!m->enabled)
        continue;
      if(m->registeredSettings.empty() && m->registeredHotkeys.empty())
        continue;
      cfgMods.push_back(m.get());
      if(m->manifest.id == hubState.selectedSettingsMod)
        chosenCfgMod = m.get();
      }
    if(chosenCfgMod == nullptr && !cfgMods.empty())
      chosenCfgMod = cfgMods.front();

    UiNode list;
    list.kind       = UiNodeKind::List;
    list.id         = "settings_mod_list";
    list.flex       = 0.85f;
    list.maxVisible = 6;
    list.selected   = chosenCfgMod ? chosenCfgMod->manifest.id : std::string{};
    for(const auto* m : cfgMods) {
      UiOptionItem item;
      item.id    = m->manifest.id;
      item.label = m->manifest.id;
      item.badge = std::to_string(m->registeredSettings.size() + m->registeredHotkeys.size());
      item.tone  = PanelTone::Good;
      list.options.push_back(std::move(item));
      }

    UiNode detail;
    detail.kind = UiNodeKind::Card;
    detail.flex = 1.55f;
    if(chosenCfgMod != nullptr) {
      detail.title = chosenCfgMod->manifest.id + " - Settings & Keys";
      detail.tone  = PanelTone::Accent;

      for(const auto& sdef : chosenCfgMod->registeredSettings) {
        const auto curVal = settingValue(chosenCfgMod->manifest.id, sdef.shortId);
        if(sdef.kind == ModSettingKind::Toggle) {
          UiNode t;
          t.kind    = UiNodeKind::Toggle;
          t.id      = "cfg:" + sdef.shortId;
          t.label   = sdef.label;
          t.text    = sdef.description;
          t.checked = (curVal.has_value() && std::holds_alternative<bool>(*curVal))
              ? std::get<bool>(*curVal)
              : sdef.defaultBool;
          t.tone    = PanelTone::Good;
          detail.children.push_back(std::move(t));
          } else if(sdef.kind == ModSettingKind::Slider) {
          double v = sdef.defaultNum;
          if(curVal.has_value()) {
            if(std::holds_alternative<double>(*curVal))       v = std::get<double>(*curVal);
            else if(std::holds_alternative<int64_t>(*curVal)) v = double(std::get<int64_t>(*curVal));
            }
          UiNode sl;
          sl.kind     = UiNodeKind::Slider;
          sl.id       = "cfg:" + sdef.shortId;
          sl.label    = sdef.label;
          sl.minVal   = sdef.minVal;
          sl.maxVal   = sdef.maxVal;
          sl.step     = sdef.step;
          sl.numValue = float(v);
          sl.text     = formatSliderText(v, sdef.step);
          sl.tone     = PanelTone::Accent;
          detail.children.push_back(std::move(sl));
          } else {
          std::string sel = sdef.defaultStr;
          if(curVal.has_value() && std::holds_alternative<std::string>(*curVal))
            sel = std::get<std::string>(*curVal);
          UiNode ch;
          ch.kind     = UiNodeKind::Tabs;
          ch.id       = "cfg:" + sdef.shortId;
          ch.label    = sdef.label;
          ch.selected = sel;
          ch.options  = sdef.options;
          detail.children.push_back(std::move(ch));
          }
        }

      if(!chosenCfgMod->registeredSettings.empty() && !chosenCfgMod->registeredHotkeys.empty()) {
        UiNode div;
        div.kind = UiNodeKind::Divider;
        detail.children.push_back(std::move(div));
        }

      for(const auto& hk : chosenCfgMod->registeredHotkeys) {
        const std::string bound = hotkeyBinding(chosenCfgMod->manifest.id, hk.shortId);
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = hk.label;
        kv.value = bound.empty() ? "Unbound" : bound;
        kv.tone  = bound.empty() ? PanelTone::Muted : PanelTone::Accent;
        detail.children.push_back(std::move(kv));

        UiNode nextBtn;
        nextBtn.kind    = UiNodeKind::Button;
        nextBtn.id      = "hk_cycle:" + hk.shortId;
        nextBtn.label   = "Next Free Key";
        nextBtn.tone    = PanelTone::Accent;
        nextBtn.enabled = true;

        UiNode clrBtn;
        clrBtn.kind    = UiNodeKind::Button;
        clrBtn.id      = "hk_clear:" + hk.shortId;
        clrBtn.label   = "Unbind";
        clrBtn.tone    = PanelTone::Muted;
        clrBtn.enabled = !bound.empty();

        UiNode btnRow;
        btnRow.kind     = UiNodeKind::HStack;
        btnRow.gap      = 8;
        btnRow.children = {std::move(nextBtn), std::move(clrBtn)};
        detail.children.push_back(std::move(btnRow));
        }
      } else {
      detail.title = "No Configurable Mods";
      detail.tone  = PanelTone::Muted;
      UiNode emptyMsg;
      emptyMsg.kind = UiNodeKind::Text;
      emptyMsg.text = "No active mods have registered settings or hotkeys via ui.register_setting() / ui.register_hotkey().";
      emptyMsg.tone = PanelTone::Muted;
      emptyMsg.wrap = true;
      detail.children.push_back(std::move(emptyMsg));
      }

    UiNode row;
    row.kind     = UiNodeKind::HStack;
    row.gap      = 12;
    row.children = {std::move(list), std::move(detail)};
    spec.body.push_back(std::move(row));

    if(!conflicts.empty()) {
      UiNode conflictCard;
      conflictCard.kind  = UiNodeKind::Card;
      conflictCard.title = "Patch Conflicts (" + std::to_string(conflicts.size()) + ")";
      conflictCard.tone  = PanelTone::Warn;
      constexpr size_t kMaxConflictRows = 4;
      const size_t shown = std::min(conflicts.size(), kMaxConflictRows);
      for(size_t i = 0; i < shown; ++i) {
        const auto& c = conflicts[i];
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = c.targetId + "." + c.field;
        kv.value = c.previousModId + " -> " + c.modId;
        kv.tone  = PanelTone::Warn;
        conflictCard.children.push_back(std::move(kv));
        }
      if(conflicts.size() > kMaxConflictRows) {
        UiNode more;
        more.kind = UiNodeKind::Text;
        more.text = "... and " + std::to_string(conflicts.size() - kMaxConflictRows) + " more conflict(s)";
        more.tone = PanelTone::Muted;
        conflictCard.children.push_back(std::move(more));
        }
      spec.body.push_back(std::move(conflictCard));
      }
    if(!history.empty()) {
      UiNode provCard;
      provCard.kind  = UiNodeKind::Card;
      provCard.title = "Patch Provenance (" + std::to_string(history.size()) + ")";
      provCard.tone  = PanelTone::Normal;
      constexpr size_t kMaxProvRows = 4;
      const size_t shown = std::min(history.size(), kMaxProvRows);
      for(size_t i = 0; i < shown; ++i) {
        const auto& r = history[i];
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = r.targetId + "." + r.field;
        kv.value = r.modId + " [" + r.op + "]";
        kv.tone  = PanelTone::Accent;
        provCard.children.push_back(std::move(kv));
        }
      if(history.size() > kMaxProvRows) {
        UiNode more;
        more.kind = UiNodeKind::Text;
        more.text = "... and " + std::to_string(history.size() - kMaxProvRows) + " more patched field(s)";
        more.tone = PanelTone::Muted;
        provCard.children.push_back(std::move(more));
        }
      spec.body.push_back(std::move(provCard));
      }

    if(!hubState.statusNote.empty()) {
      UiNode note;
      note.kind = UiNodeKind::Badge;
      note.text = hubState.statusNote;
      note.tone = PanelTone::Good;
      spec.body.push_back(std::move(note));
      }

    spec.actions.push_back(PanelActionDef{"reset_settings", "Reset Defaults", chosenCfgMod != nullptr});
    spec.actions.push_back(PanelActionDef{"close", "Close", true});
    } else if(spec.body[0].selected == "provenance") {
    // Patches & Conflicts inspector tab (bounded strictly within UiLimits::MaxPanelNodes = 96)
    std::set<std::string> domains;
    for(const auto& rec : history) {
      if(!rec.domain.empty())
        domains.insert(rec.domain);
      }
    std::string activeDomain = hubState.patchDomainFilter.empty() ? std::string("all") : hubState.patchDomainFilter;
    if(activeDomain != "all" && domains.find(activeDomain) == domains.end())
      activeDomain = "all";

    UiNode domTabs;
    domTabs.kind     = UiNodeKind::Tabs;
    domTabs.id       = "patch_domain_filter";
    domTabs.selected = activeDomain;
    domTabs.options.push_back(UiOptionItem{"all", "All", "", std::to_string(history.size()), PanelTone::Accent, true});
    constexpr size_t kMaxDomainTabs = 7;
    size_t addedDomains = 0;
    for(const auto& dom : domains) {
      if(addedDomains >= kMaxDomainTabs)
        break;
      if(addedDomains == kMaxDomainTabs - 1 && activeDomain != "all" && dom != activeDomain) {
        bool alreadyPresent = false;
        for(const auto& opt : domTabs.options)
          if(opt.id == activeDomain) alreadyPresent = true;
        if(!alreadyPresent) {
          domTabs.options.push_back(UiOptionItem{activeDomain, activeDomain, "", "", PanelTone::Normal, true});
          ++addedDomains;
          break;
          }
        }
      domTabs.options.push_back(UiOptionItem{dom, dom, "", "", PanelTone::Normal, true});
      ++addedDomains;
      }
    spec.body.push_back(std::move(domTabs));

    UiNode filterRow;
    filterRow.kind = UiNodeKind::HStack;
    filterRow.gap  = 10;
    {
      UiNode confToggle;
      confToggle.kind    = UiNodeKind::Toggle;
      confToggle.id      = "patch_only_conflicts";
      confToggle.label   = "Conflicts Only";
      confToggle.checked = hubState.patchOnlyConflicts;
      filterRow.children.push_back(std::move(confToggle));

      UiNode cBadge;
      cBadge.kind = UiNodeKind::Badge;
      cBadge.id   = "provenance_conflict_badge";
      cBadge.text = "Conflicts: " + std::to_string(conflicts.size());
      cBadge.tone = conflicts.empty() ? PanelTone::Good : PanelTone::Warn;
      filterRow.children.push_back(std::move(cBadge));

      UiNode tBadge;
      tBadge.kind = UiNodeKind::Badge;
      tBadge.id   = "provenance_total_badge";
      tBadge.text = "Total Edits: " + std::to_string(history.size());
      tBadge.tone = PanelTone::Accent;
      filterRow.children.push_back(std::move(tBadge));
    }
    spec.body.push_back(std::move(filterRow));

    std::vector<size_t> matchingIndices;
    matchingIndices.reserve(history.size());
    for(size_t i = 0; i < history.size(); ++i) {
      const auto& r = history[i];
      if(activeDomain != "all" && r.domain != activeDomain)
        continue;
      if(!hubState.patchModFilter.empty() && r.modId != hubState.patchModFilter &&
         r.previousModId != hubState.patchModFilter)
        continue;
      if(hubState.patchOnlyConflicts && (r.previousModId.empty() || r.previousModId == r.modId))
        continue;
      matchingIndices.push_back(i);
      }

    size_t selectedHistIdx = matchingIndices.empty() ? size_t(-1) : matchingIndices.front();
    for(const size_t idx : matchingIndices) {
      if(idx == hubState.selectedPatchIndex) {
        selectedHistIdx = idx;
        break;
        }
      }

    UiNode patchList;
    patchList.kind       = UiNodeKind::List;
    patchList.id         = "patch_list";
    patchList.flex       = 1.25f;
    patchList.maxVisible = 8;
    patchList.selected   = (selectedHistIdx != size_t(-1)) ? std::to_string(selectedHistIdx) : std::string{};
    const size_t listLimit = std::min(matchingIndices.size(), size_t(UiLimits::MaxListItems));
    for(size_t i = 0; i < listLimit; ++i) {
      const size_t idx = matchingIndices[i];
      const auto& r = history[idx];
      const bool isConf = !r.previousModId.empty() && r.previousModId != r.modId;
      UiOptionItem item;
      item.id    = std::to_string(idx);
      item.label = r.targetId + "." + r.field;
      item.badge = isConf ? (r.previousModId + " -> " + r.modId) : (r.modId + " [" + r.op + "]");
      item.tone  = isConf ? PanelTone::Warn : PanelTone::Accent;
      patchList.options.push_back(std::move(item));
      }

    UiNode detail;
    detail.kind = UiNodeKind::Card;
    detail.flex = 1.15f;
    if(selectedHistIdx != size_t(-1) && selectedHistIdx < history.size()) {
      const auto& r = history[selectedHistIdx];
      const bool isConf = !r.previousModId.empty() && r.previousModId != r.modId;
      detail.title = isConf ? "Conflict Detail" : "Patch Detail";
      detail.tone  = isConf ? PanelTone::Warn : PanelTone::Accent;

      auto addKv = [&](std::string lbl, std::string val, PanelTone t = PanelTone::Normal) {
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = std::move(lbl);
        kv.value = std::move(val);
        kv.tone  = t;
        detail.children.push_back(std::move(kv));
        };
      addKv("Domain", r.domain, PanelTone::Accent);
      addKv("Target", r.targetId);
      addKv("Field", r.field);
      addKv("Op", r.op);
      addKv("Order", "#" + std::to_string(r.order));
      if(isConf) {
        addKv("Overwrite", r.previousModId + " -> " + r.modId, PanelTone::Warn);
        UiNode hint;
        hint.kind = UiNodeKind::Text;
        hint.text = "Tip: adjust load_after in mod.json if '" + r.previousModId + "' should win.";
        hint.tone = PanelTone::Muted;
        hint.wrap = true;
        detail.children.push_back(std::move(hint));
        } else {
        addKv("Mod", r.modId, PanelTone::Good);
        }
      if(matchingIndices.size() > listLimit) {
        UiNode trunc;
        trunc.kind = UiNodeKind::Text;
        trunc.text = "Showing first " + std::to_string(listLimit) + " of " +
                     std::to_string(matchingIndices.size()) + " matching patch edit(s).";
        trunc.tone = PanelTone::Muted;
        trunc.wrap = true;
        detail.children.push_back(std::move(trunc));
        }
      } else {
      detail.title = "No Matching Patches";
      detail.tone  = PanelTone::Muted;
      UiNode emptyMsg;
      emptyMsg.kind = UiNodeKind::Text;
      emptyMsg.text = hubState.patchOnlyConflicts
        ? "No cross-mod patch conflicts match the active filters."
        : "No Data Stage Pass 2 patches are active in the current registry.";
      emptyMsg.tone = PanelTone::Muted;
      emptyMsg.wrap = true;
      detail.children.push_back(std::move(emptyMsg));
      }

    UiNode splitRow;
    splitRow.kind     = UiNodeKind::HStack;
    splitRow.gap      = 12;
    splitRow.children = {std::move(patchList), std::move(detail)};
    spec.body.push_back(std::move(splitRow));

    if(!hubState.statusNote.empty()) {
      UiNode note;
      note.kind = UiNodeKind::Badge;
      note.text = hubState.statusNote;
      note.tone = PanelTone::Accent;
      spec.body.push_back(std::move(note));
      }

    spec.actions.push_back(PanelActionDef{"reload_data", "Reload Data & Scripts", !stList.empty()});
    spec.actions.push_back(PanelActionDef{"close", "Close", true});
    } else {
    // Loaded Mods tab
    UiNode badgeRow;
    badgeRow.kind = UiNodeKind::HStack;
    badgeRow.gap  = 8;
    {
      UiNode cBadge;
      cBadge.kind = UiNodeKind::Badge;
      cBadge.id   = "patch_conflict_badge";
      cBadge.text = "Patch Conflicts: " + std::to_string(conflicts.size());
      cBadge.tone = conflicts.empty() ? PanelTone::Good : PanelTone::Warn;
      badgeRow.children.push_back(std::move(cBadge));

      if(!history.empty()) {
        UiNode pBadge;
        pBadge.kind = UiNodeKind::Badge;
        pBadge.id   = "patch_history_badge";
        pBadge.text = "Patched Fields: " + std::to_string(history.size());
        pBadge.tone = PanelTone::Accent;
        badgeRow.children.push_back(std::move(pBadge));
        }
    }
    spec.body.push_back(std::move(badgeRow));

    const ModStatus* chosenMod = nullptr;
    for(const auto& st : stList) {
      if(st.id == hubState.selectedMod) {
        chosenMod = &st;
        break;
        }
      }
    if(chosenMod == nullptr && !stList.empty())
      chosenMod = &stList.front();

    UiNode list;
    list.kind       = UiNodeKind::List;
    list.id         = "mod_list";
    list.flex       = 1.05f;
    list.maxVisible = 6;
    list.selected   = chosenMod ? chosenMod->id : std::string{};
    for(const auto& st : stList) {
      UiOptionItem item;
      item.id    = st.id;
      item.label = st.id;
      item.badge = st.enabled ? "ON" : "OFF";
      item.tone  = !st.enabled ? PanelTone::Warn : (st.faultCount > 0 ? PanelTone::Warn : PanelTone::Good);
      list.options.push_back(std::move(item));
      }

    UiNode detail;
    detail.kind = UiNodeKind::Card;
    detail.flex = 1.3f;
    if(chosenMod != nullptr) {
      detail.title = chosenMod->id;
      detail.tone  = chosenMod->enabled ? (chosenMod->faultCount > 0 ? PanelTone::Warn : PanelTone::Good)
                                        : PanelTone::Muted;

      UiNode badge;
      badge.kind = UiNodeKind::Badge;
      badge.text = chosenMod->enabled ? "Enabled" : "Disabled";
      badge.tone = chosenMod->enabled ? PanelTone::Good : PanelTone::Warn;
      detail.children.push_back(std::move(badge));

      auto addKv = [&](std::string lbl, std::string val, PanelTone t = PanelTone::Normal) {
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = std::move(lbl);
        kv.value = std::move(val);
        kv.tone  = t;
        detail.children.push_back(std::move(kv));
        };
      addKv("Version", chosenMod->version, PanelTone::Accent);
      addKv("State Schema", "v" + std::to_string(chosenMod->stateSchema));
      addKv("Lua Memory", std::to_string(chosenMod->liveBytes / 1024u) + " KiB");
      addKv("Faults", std::to_string(chosenMod->faultCount),
            chosenMod->faultCount > 0 ? PanelTone::Warn : PanelTone::Good);
      if(!history.empty()) {
        size_t modEdits = 0;
        size_t modConf  = 0;
        for(const auto& r : history) {
          if(r.modId == chosenMod->id)
            ++modEdits;
          if(!r.previousModId.empty() && (r.modId == chosenMod->id || r.previousModId == chosenMod->id))
            ++modConf;
          }
        addKv("Patch Edits",
              modConf > 0 ? (std::to_string(modEdits) + " (" + std::to_string(modConf) + " conflicts)")
                          : std::to_string(modEdits),
              modConf > 0 ? PanelTone::Warn : PanelTone::Normal);
        }

      if(!chosenMod->lastError.empty()) {
        UiNode div; div.kind = UiNodeKind::Divider;
        detail.children.push_back(std::move(div));
        UiNode errTxt;
        errTxt.kind = UiNodeKind::Text;
        errTxt.text = "Last error: " + chosenMod->lastError;
        errTxt.tone = PanelTone::Warn;
        errTxt.wrap = true;
        detail.children.push_back(std::move(errTxt));
        }

      UiNode toggleBtn;
      toggleBtn.kind    = UiNodeKind::Button;
      toggleBtn.id      = "toggle_mod";
      toggleBtn.label   = chosenMod->enabled ? "Disable Mod" : "Enable Mod";
      toggleBtn.tone    = chosenMod->enabled ? PanelTone::Warn : PanelTone::Good;
      toggleBtn.enabled = true;
      detail.children.push_back(std::move(toggleBtn));
      } else {
      detail.title = "No Mods Loaded";
      detail.tone  = PanelTone::Muted;
      }

    UiNode row;
    row.kind     = UiNodeKind::HStack;
    row.gap      = 12;
    row.children = {std::move(list), std::move(detail)};
    spec.body.push_back(std::move(row));

    if(!conflicts.empty()) {
      UiNode conflictCard;
      conflictCard.kind  = UiNodeKind::Card;
      conflictCard.title = "Patch Conflicts (" + std::to_string(conflicts.size()) + ")";
      conflictCard.tone  = PanelTone::Warn;
      constexpr size_t kMaxConflictRows = 4;
      const size_t shown = std::min(conflicts.size(), kMaxConflictRows);
      for(size_t i = 0; i < shown; ++i) {
        const auto& c = conflicts[i];
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = c.targetId + "." + c.field;
        kv.value = c.previousModId + " -> " + c.modId;
        kv.tone  = PanelTone::Warn;
        conflictCard.children.push_back(std::move(kv));
        }
      if(conflicts.size() > kMaxConflictRows) {
        UiNode more;
        more.kind = UiNodeKind::Text;
        more.text = "... and " + std::to_string(conflicts.size() - kMaxConflictRows) + " more conflict(s)";
        more.tone = PanelTone::Muted;
        conflictCard.children.push_back(std::move(more));
        }
      spec.body.push_back(std::move(conflictCard));
      }
    if(!history.empty()) {
      UiNode provCard;
      provCard.kind  = UiNodeKind::Card;
      provCard.title = "Patch Provenance (" + std::to_string(history.size()) + ")";
      provCard.tone  = PanelTone::Normal;
      constexpr size_t kMaxProvRows = 4;
      const size_t shown = std::min(history.size(), kMaxProvRows);
      for(size_t i = 0; i < shown; ++i) {
        const auto& r = history[i];
        UiNode kv;
        kv.kind  = UiNodeKind::KeyValue;
        kv.label = r.targetId + "." + r.field;
        kv.value = r.modId + " [" + r.op + "]";
        kv.tone  = PanelTone::Accent;
        provCard.children.push_back(std::move(kv));
        }
      if(history.size() > kMaxProvRows) {
        UiNode more;
        more.kind = UiNodeKind::Text;
        more.text = "... and " + std::to_string(history.size() - kMaxProvRows) + " more patched field(s)";
        more.tone = PanelTone::Muted;
        provCard.children.push_back(std::move(more));
        }
      spec.body.push_back(std::move(provCard));
      }

    if(!hubState.statusNote.empty()) {
      UiNode note;
      note.kind = UiNodeKind::Badge;
      note.text = hubState.statusNote;
      note.tone = PanelTone::Accent;
      spec.body.push_back(std::move(note));
      }

    spec.actions.push_back(PanelActionDef{"reload_data", "Reload Data & Scripts", !stList.empty()});
    spec.actions.push_back(PanelActionDef{"reload_scripts", "Reload Scripts", !stList.empty()});
    spec.actions.push_back(PanelActionDef{"close", "Close", true});
    }

  sanitizePanelSpec(spec);
  return spec;
  }

void ModHost::openModHub(IWorldAdapter& world) {
  hubState.statusNote.clear();
  world.showPanel(buildModHubPanel());
  }

void ModHost::handleModHubChange(IWorldAdapter& world, std::string_view controlId, const ItemPropValue& value) {
  if(controlId == "hub_tab" && std::holds_alternative<std::string>(value)) {
    hubState.activeTab = std::get<std::string>(value);
    hubState.statusNote.clear();
    } else if(controlId == "panel_search" && std::holds_alternative<std::string>(value)) {
    hubState.panelSearch = std::get<std::string>(value);
    } else if(controlId == "panel_list" && std::holds_alternative<std::string>(value)) {
    hubState.selectedPanel = std::get<std::string>(value);
    } else if(controlId == "settings_mod_list" && std::holds_alternative<std::string>(value)) {
    hubState.selectedSettingsMod = std::get<std::string>(value);
    hubState.statusNote.clear();
    } else if(controlId == "mod_list" && std::holds_alternative<std::string>(value)) {
    hubState.selectedMod = std::get<std::string>(value);
    } else if(controlId == "patch_domain_filter" && std::holds_alternative<std::string>(value)) {
    hubState.patchDomainFilter  = std::get<std::string>(value);
    hubState.selectedPatchIndex = 0;
    } else if(controlId == "patch_only_conflicts" && std::holds_alternative<bool>(value)) {
    hubState.patchOnlyConflicts = std::get<bool>(value);
    hubState.selectedPatchIndex = 0;
    } else if(controlId == "patch_list" && std::holds_alternative<std::string>(value)) {
    const auto& s = std::get<std::string>(value);
    try {
      hubState.selectedPatchIndex = static_cast<size_t>(std::stoull(s));
      } catch(...) {
      hubState.selectedPatchIndex = 0;
      }
    } else if(controlId.rfind("cfg:", 0) == 0) {
    const std::string_view shortId = controlId.substr(4);
    const ModRuntime* targetMod = nullptr;
    for(const auto& m : mods) {
      if(!m->enabled || (m->registeredSettings.empty() && m->registeredHotkeys.empty()))
        continue;
      if(targetMod == nullptr)
        targetMod = m.get();
      if(m->manifest.id == hubState.selectedSettingsMod) {
        targetMod = m.get();
        break;
        }
      }
    if(targetMod != nullptr) {
      hubState.selectedSettingsMod = targetMod->manifest.id;
      for(const auto& sdef : targetMod->registeredSettings) {
        if(sdef.shortId != shortId)
          continue;
        ItemPropValue storedVal = value;
        if(sdef.kind == ModSettingKind::Slider) {
          double v = sdef.defaultNum;
          if(std::holds_alternative<double>(value))       v = std::get<double>(value);
          else if(std::holds_alternative<int64_t>(value)) v = double(std::get<int64_t>(value));
          storedVal = double(quantizeSliderValue(sdef.minVal, sdef.maxVal, sdef.step, float(v)));
          }
        state.set(targetMod->manifest.id, "cfg:" + sdef.shortId, storedVal);
        hubState.statusNote = "Saved: " + sdef.label;

        ModEvent ev;
        ev.name = "modkit:setting_changed";
        ev.payload.emplace("mod_id",     targetMod->manifest.id);
        ev.payload.emplace("setting_id", sdef.id);
        ev.payload.emplace("key",        sdef.shortId);
        ev.payload.emplace("value",      storedVal);
        emitEvent(world, ev);
        break;
        }
      }
    }
  world.showPanel(buildModHubPanel());
  }

void ModHost::handleModHubAction(IWorldAdapter& world, std::string_view actionId) {
  if(actionId == "close") {
    world.closePanel();
    return;
    }
  if(actionId == "open_selected") {
    const auto panels = registeredPanels(true);
    const std::string q = toLowerAscii(hubState.panelSearch);
    std::string targetId;
    for(const auto& p : panels) {
      if(!(containsCaseInsensitive(p.title, q) || containsCaseInsensitive(p.ownerMod, q) ||
           containsCaseInsensitive(p.category, q) || containsCaseInsensitive(p.description, q)))
        continue;
      if(targetId.empty())
        targetId = p.id;
      if(p.id == hubState.selectedPanel) {
        targetId = p.id;
        break;
        }
      }
    if(!targetId.empty()) {
      hubState.selectedPanel = targetId;
      dispatchOpenPanel(world, targetId, world.heroId());
      }
    return;
    }

  // Hotkey cycle / clear and Reset Defaults on Settings & Keys tab
  if(actionId.rfind("hk_cycle:", 0) == 0 || actionId.rfind("hk_clear:", 0) == 0 || actionId == "reset_settings") {
    const ModRuntime* targetMod = nullptr;
    for(const auto& m : mods) {
      if(!m->enabled || (m->registeredSettings.empty() && m->registeredHotkeys.empty()))
        continue;
      if(targetMod == nullptr)
        targetMod = m.get();
      if(m->manifest.id == hubState.selectedSettingsMod) {
        targetMod = m.get();
        break;
        }
      }
    if(targetMod != nullptr) {
      hubState.selectedSettingsMod = targetMod->manifest.id;
      if(actionId == "reset_settings") {
        for(const auto& sdef : targetMod->registeredSettings) {
          const ItemPropValue defVal = defaultValueOf(sdef);
          state.set(targetMod->manifest.id, "cfg:" + sdef.shortId, defVal);
          ModEvent ev;
          ev.name = "modkit:setting_changed";
          ev.payload.emplace("mod_id",     targetMod->manifest.id);
          ev.payload.emplace("setting_id", sdef.id);
          ev.payload.emplace("key",        sdef.shortId);
          ev.payload.emplace("value",      defVal);
          emitEvent(world, ev);
          }
        for(const auto& hk : targetMod->registeredHotkeys) {
          std::string key = hk.defaultKey;
          if(!key.empty()) {
            for(const auto& other : registeredHotkeys(true)) {
              if(other.ownerMod == targetMod->manifest.id && other.shortId == hk.shortId)
                continue;
              if(hotkeyBinding(other.ownerMod, other.shortId) == key) {
                key.clear();
                break;
                }
              }
            }
          state.set(targetMod->manifest.id, "hotkey:" + hk.shortId, key);
          }
        hubState.statusNote = "Defaults restored for " + targetMod->manifest.id;
        world.showToast(hubState.statusNote);
        } else {
        const bool isClear = actionId.rfind("hk_clear:", 0) == 0;
        const std::string_view shortId = actionId.substr(9);
        for(const auto& hk : targetMod->registeredHotkeys) {
          if(hk.shortId != shortId)
            continue;
          std::string nextKey;
          if(!isClear) {
            std::set<std::string> used;
            for(const auto& other : registeredHotkeys(true)) {
              if(other.id == hk.id)
                continue;
              const std::string b = hotkeyBinding(other.ownerMod, other.shortId);
              if(!b.empty())
                used.insert(b);
              }
            const std::string cur = hotkeyBinding(targetMod->manifest.id, hk.shortId);
            size_t startIdx = 0;
            if(!cur.empty()) {
              for(size_t i = 0; i < AllowedModHotkeys.size(); ++i) {
                if(AllowedModHotkeys[i] == cur) {
                  startIdx = (i + 1) % AllowedModHotkeys.size();
                  break;
                  }
                }
              }
            for(size_t off = 0; off < AllowedModHotkeys.size(); ++off) {
              const std::string cand(AllowedModHotkeys[(startIdx + off) % AllowedModHotkeys.size()]);
              if(used.count(cand) == 0) {
                nextKey = cand;
                break;
                }
              }
            }
          state.set(targetMod->manifest.id, "hotkey:" + hk.shortId, nextKey);
          hubState.statusNote = hk.label + ": " + (nextKey.empty() ? "Unbound" : nextKey);
          ModEvent ev;
          ev.name = "modkit:setting_changed";
          ev.payload.emplace("mod_id",     targetMod->manifest.id);
          ev.payload.emplace("setting_id", hk.id);
          ev.payload.emplace("key",        "hotkey:" + hk.shortId);
          ev.payload.emplace("value",      nextKey);
          emitEvent(world, ev);
          break;
          }
        }
      }
    world.showPanel(buildModHubPanel());
    return;
    }

  if(actionId == "toggle_mod") {
    const auto stList = statuses();
    std::string targetMod = hubState.selectedMod;
    bool curEnabled = true;
    bool found = false;
    for(const auto& st : stList) {
      if(!found) {
        if(targetMod.empty())
          targetMod = st.id;
        }
      if(st.id == targetMod) {
        curEnabled = st.enabled;
        found = true;
        break;
        }
      }
    if(found) {
      hubState.selectedMod = targetMod;
      const bool next = !curEnabled;
      setModEnabled(targetMod, next);
      if(!next)
        world.clearModHud(targetMod);
      hubState.statusNote = targetMod + (next ? " enabled" : " disabled");
      world.showToast("Mod " + hubState.statusNote);
      }
    world.showPanel(buildModHubPanel());
    return;
    }
  if(actionId == "reload_data") {
    world.clearModHud("");
    std::string report;
    bool ok = world.reloadModData(report);
    if(!ok && report.empty()) {
      ok = reloadScripts(report);
      if(ok)
        world.notifyCatalogChanged();
      }
    const size_t nl = report.find('\n');
    hubState.statusNote = (nl != std::string::npos) ? report.substr(0, nl) : report;
    if(hubState.statusNote.empty())
      hubState.statusNote = ok ? "Data & scripts reloaded" : "Data reload reported errors";
    world.showToast(hubState.statusNote);
    world.showPanel(buildModHubPanel());
    return;
    }
  if(actionId == "reload_scripts") {
    world.clearModHud("");
    std::string report;
    const bool ok = reloadScripts(report);
    if(ok)
      world.notifyCatalogChanged();
    const size_t nl = report.find('\n');
    hubState.statusNote = (nl != std::string::npos) ? report.substr(0, nl) : report;
    if(hubState.statusNote.empty())
      hubState.statusNote = ok ? "Scripts reloaded" : "Reload reported errors";
    world.showToast(hubState.statusNote);
    world.showPanel(buildModHubPanel());
    return;
    }
  }

} // namespace modkit
