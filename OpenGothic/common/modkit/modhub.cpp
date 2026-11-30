#include "modhost.h"
#include "modhost_internal.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace modkit {

using detail::runtimeFromUpvalue;

namespace {

std::string readLuaStr(lua_State* L, int tblIdx, const char* key) {
  std::string out;
  lua_getfield(L, tblIdx, key);
  if(lua_type(L, -1) == LUA_TSTRING) {
    size_t l = 0;
    const char* s = lua_tolstring(L, -1, &l);
    out.assign(s, l);
    }
  lua_pop(L, 1);
  return out;
  }

std::string toLowerAscii(std::string_view s) {
  std::string out(s);
  for(char& ch : out)
    ch = char(std::tolower(static_cast<unsigned char>(ch)));
  return out;
  }

bool containsCaseInsensitive(std::string_view haystack, std::string_view needleLower) {
  if(needleLower.empty())
    return true;
  return toLowerAscii(haystack).find(needleLower) != std::string::npos;
  }

} // namespace

void ModHost::bindUiGlobals(ModRuntime& mod, lua_State* L) {
  lua_newtable(L);
  lua_pushlightuserdata(L, &mod);
  lua_pushcclosure(L, [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    luaL_checktype(s, 1, LUA_TTABLE);
    std::string rawId = readLuaStr(s, 1, "id");
    std::string title = readLuaStr(s, 1, "title");
    std::string desc  = readLuaStr(s, 1, "description");
    std::string cat   = readLuaStr(s, 1, "category");

    if(rawId.empty()) {
      lua_pushboolean(s, 0);
      return 1;
      }
    std::string fullId = (rawId.find(':') != std::string::npos)
        ? rawId
        : (rt->manifest.id + ":" + rawId);
    const std::string prefix = rt->manifest.id + ":";
    if(!ContentRegistry::isValidCanonicalId(fullId) || fullId.rfind(prefix, 0) != 0) {
      lua_pushboolean(s, 0);
      return 1;
      }
    if(title.empty())
      title = rawId;

    for(auto& existing : rt->registeredPanels) {
      if(existing.id == fullId) {
        existing.title       = std::move(title);
        existing.description = std::move(desc);
        existing.category    = std::move(cat);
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
    rt->registeredPanels.push_back(std::move(def));
    lua_pushboolean(s, 1);
    return 1;
    }, "ui.register_panel", 1);
  lua_setfield(L, -2, "register_panel");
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

PanelSpec ModHost::buildModHubPanel() const {
  const auto panels = registeredPanels(true);
  const auto stList = statuses();

  PanelSpec spec;
  spec.id       = "gothic:mod_hub";
  spec.title    = "Mod Hub";
  spec.subtitle = "Registered Mod Panels & Active Mod Runtime";
  spec.ownerMod = "gothic";
  spec.width    = 780;
  spec.height   = 600;

  // Top tab strip
  UiNode tabs;
  tabs.kind     = UiNodeKind::Tabs;
  tabs.id       = "hub_tab";
  tabs.selected = (hubState.activeTab == "mods") ? "mods" : "panels";
  tabs.options.push_back(UiOptionItem{"panels", "Panels", "", std::to_string(panels.size()), PanelTone::Accent, true});
  tabs.options.push_back(UiOptionItem{"mods", "Loaded Mods", "", std::to_string(stList.size()), PanelTone::Normal, true});
  spec.body.push_back(std::move(tabs));

  if(spec.body[0].selected == "panels") {
    // Search bar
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
    detail.flex = 1.35f;
    if(chosen != nullptr) {
      detail.title = chosen->title;
      detail.tone  = PanelTone::Accent;

      if(!chosen->category.empty()) {
        UiNode badge;
        badge.kind = UiNodeKind::Badge;
        badge.text = chosen->category;
        badge.tone = PanelTone::Good;
        detail.children.push_back(std::move(badge));
        }

      UiNode kvMod;
      kvMod.kind  = UiNodeKind::KeyValue;
      kvMod.label = "Owner Mod";
      kvMod.value = chosen->ownerMod;
      kvMod.tone  = PanelTone::Normal;
      detail.children.push_back(std::move(kvMod));

      UiNode kvId;
      kvId.kind  = UiNodeKind::KeyValue;
      kvId.label = "Panel ID";
      kvId.value = chosen->id;
      kvId.tone  = PanelTone::Muted;
      detail.children.push_back(std::move(kvId));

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

    spec.actions.push_back(PanelActionDef{"open_selected", "Open Panel", chosen != nullptr});
    spec.actions.push_back(PanelActionDef{"close", "Close", true});
    } else {
    // Loaded Mods tab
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

    if(!hubState.statusNote.empty()) {
      UiNode note;
      note.kind = UiNodeKind::Badge;
      note.text = hubState.statusNote;
      note.tone = PanelTone::Accent;
      spec.body.push_back(std::move(note));
      }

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
    } else if(controlId == "mod_list" && std::holds_alternative<std::string>(value)) {
    hubState.selectedMod = std::get<std::string>(value);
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
