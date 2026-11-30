#include "modhost.h"
#include "modhost_internal.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace modkit {

using detail::popLuaError;
using detail::pushItemProps;
using detail::readLuaItemProps;
using detail::runtimeFromUpvalue;

namespace {

std::string readLuaStrField(lua_State* L, int tblIdx, const char* key) {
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

bool readLuaOptNumField(lua_State* L, int tblIdx, const char* key, double& out) {
  lua_getfield(L, tblIdx, key);
  const bool ok = (lua_type(L, -1) == LUA_TNUMBER);
  if(ok)
    out = lua_tonumber(L, -1);
  lua_pop(L, 1);
  return ok;
  }

bool readLuaOptBoolField(lua_State* L, int tblIdx, const char* key, bool& out) {
  lua_getfield(L, tblIdx, key);
  const bool ok = lua_isboolean(L, -1) != 0;
  if(ok)
    out = (lua_toboolean(L, -1) != 0);
  lua_pop(L, 1);
  return ok;
  }

void parseOptionListFromLua(lua_State* L, int tblIdx, const char* fieldName,
                            std::vector<UiOptionItem>& out, size_t maxCount) {
  lua_getfield(L, tblIdx, fieldName);
  if(lua_istable(L, -1)) {
    const int n = std::min(lua_objlen(L, -1), int(maxCount));
    for(int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      if(lua_istable(L, -1)) {
        const int oIdx = lua_gettop(L);
        UiOptionItem item;
        item.id    = readLuaStrField(L, oIdx, "id");
        item.label = readLuaStrField(L, oIdx, "label");
        item.value = readLuaStrField(L, oIdx, "value");
        item.badge = readLuaStrField(L, oIdx, "badge");
        const std::string tStr = readLuaStrField(L, oIdx, "tone");
        if(!tStr.empty())
          item.tone = parsePanelTone(tStr);
        bool en = true;
        if(readLuaOptBoolField(L, oIdx, "enabled", en))
          item.enabled = en;
        if(!item.id.empty()) {
          if(item.label.empty())
            item.label = item.id;
          out.push_back(std::move(item));
          }
        }
      lua_pop(L, 1);
      }
    }
  lua_pop(L, 1);
  }

void parseUiNodeListFromLua(lua_State* L, int listIdx, std::vector<UiNode>& out,
                            uint32_t depth, uint32_t& budget) {
  if(depth >= UiLimits::MaxDepth || budget == 0 || !lua_istable(L, listIdx))
    return;
  const int absList = listIdx < 0 ? (lua_gettop(L) + listIdx + 1) : listIdx;
  const int n = std::min(lua_objlen(L, absList), int(budget));
  for(int i = 1; i <= n && budget > 0; ++i) {
    lua_rawgeti(L, absList, i);
    if(lua_istable(L, -1)) {
      const int nIdx = lua_gettop(L);
      const std::string kindStr = readLuaStrField(L, nIdx, "type");
      UiNodeKind kind = UiNodeKind::Text;
      if(parseUiNodeKind(kindStr, kind)) {
        --budget;
        UiNode node;
        node.kind    = kind;
        node.id      = readLuaStrField(L, nIdx, "id");
        node.title   = readLuaStrField(L, nIdx, "title");
        node.text    = readLuaStrField(L, nIdx, "text");
        node.label   = readLuaStrField(L, nIdx, "label");
        node.value   = readLuaStrField(L, nIdx, "value");
        node.itemId      = readLuaStrField(L, nIdx, "item_id");
        node.texture     = readLuaStrField(L, nIdx, "texture");
        node.selected    = readLuaStrField(L, nIdx, "selected");
        node.unit        = readLuaStrField(L, nIdx, "unit");
        node.placeholder = readLuaStrField(L, nIdx, "placeholder");

        const std::string toneStr = readLuaStrField(L, nIdx, "tone");
        if(!toneStr.empty())
          node.tone = parsePanelTone(toneStr);
        const std::string alignStr = readLuaStrField(L, nIdx, "align");
        if(!alignStr.empty())
          node.align = parseUiAlign(alignStr);

        double numVal = 0.0;
        if(kind == UiNodeKind::Bar) {
          double curVal = 0.0, maxVal = 0.0;
          if(readLuaOptNumField(L, nIdx, "current", curVal) &&
             readLuaOptNumField(L, nIdx, "max", maxVal) && maxVal > 0.0) {
            node.progress = float(curVal / maxVal);
            } else if(readLuaOptNumField(L, nIdx, "value", numVal)) {
            node.progress = float(numVal);
            node.value.clear();
            } else if(readLuaOptNumField(L, nIdx, "progress", numVal)) {
            node.progress = float(numVal);
            }
          } else if(kind == UiNodeKind::Slider) {
          if(readLuaOptNumField(L, nIdx, "min", numVal))
            node.minVal = float(numVal);
          if(readLuaOptNumField(L, nIdx, "max", numVal))
            node.maxVal = float(numVal);
          if(readLuaOptNumField(L, nIdx, "step", numVal))
            node.step = float(numVal);
          if(readLuaOptNumField(L, nIdx, "value", numVal))
            node.numValue = float(numVal);
          else
            node.numValue = node.minVal;
          } else if(kind == UiNodeKind::Tabs) {
          parseOptionListFromLua(L, nIdx, "options", node.options, UiLimits::MaxTabsOptions);
          } else if(kind == UiNodeKind::List) {
          parseOptionListFromLua(L, nIdx, "items", node.options, UiLimits::MaxListItems);
          if(node.options.empty())
            parseOptionListFromLua(L, nIdx, "options", node.options, UiLimits::MaxListItems);
          if(readLuaOptNumField(L, nIdx, "max_visible", numVal))
            node.maxVisible = int32_t(std::lround(numVal));
          } else if(kind == UiNodeKind::Input) {
          if(readLuaOptNumField(L, nIdx, "max_length", numVal))
            node.maxLength = int32_t(std::lround(numVal));
          }
        if(readLuaOptNumField(L, nIdx, "flex", numVal))
          node.flex = float(numVal);
        if(readLuaOptNumField(L, nIdx, "gap", numVal))
          node.gap = int32_t(std::lround(numVal));
        if(readLuaOptNumField(L, nIdx, "pad", numVal))
          node.pad = int32_t(std::lround(numVal));
        if(readLuaOptNumField(L, nIdx, "width", numVal))
          node.width = int32_t(std::lround(numVal));
        if(readLuaOptNumField(L, nIdx, "height", numVal))
          node.height = int32_t(std::lround(numVal));
        if(readLuaOptNumField(L, nIdx, "size", numVal))
          node.size = int32_t(std::lround(numVal));

        bool bVal = false;
        if(readLuaOptBoolField(L, nIdx, "wrap", bVal))
          node.wrap = bVal;
        if(readLuaOptBoolField(L, nIdx, "enabled", bVal))
          node.enabled = bVal;
        if(readLuaOptBoolField(L, nIdx, "checked", bVal))
          node.checked = bVal;
        if(readLuaOptBoolField(L, nIdx, "spin", bVal))
          node.spin = bVal;

        if(kind == UiNodeKind::Button && node.label.empty())
          node.label = node.text.empty() ? node.id : node.text;

        if(depth + 1u < UiLimits::MaxDepth && budget > 0) {
          lua_getfield(L, nIdx, "children");
          if(lua_istable(L, -1))
            parseUiNodeListFromLua(L, -1, node.children, depth + 1u, budget);
          lua_pop(L, 1);
          }
        out.push_back(std::move(node));
        }
      }
    lua_pop(L, 1);
    }
  }

PanelSpec parsePanelSpecFromLua(lua_State* L, int idx) {
  luaL_checktype(L, idx, LUA_TTABLE);
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;

  PanelSpec spec;
  spec.id       = readLuaStrField(L, absIdx, "id");
  spec.title    = readLuaStrField(L, absIdx, "title");
  spec.subtitle = readLuaStrField(L, absIdx, "subtitle");

  double numVal = 0.0;
  if(readLuaOptNumField(L, absIdx, "width", numVal))
    spec.width = int32_t(std::lround(numVal));
  if(readLuaOptNumField(L, absIdx, "height", numVal))
    spec.height = int32_t(std::lround(numVal));

  lua_getfield(L, absIdx, "body");
  if(lua_istable(L, -1)) {
    uint32_t budget = UiLimits::MaxPanelNodes;
    parseUiNodeListFromLua(L, -1, spec.body, 0, budget);
    }
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "rows");
  if(lua_istable(L, -1)) {
    const int n = std::min(lua_objlen(L, -1), 64);
    for(int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      if(lua_istable(L, -1)) {
        const int rIdx = lua_gettop(L);
        PanelRowDef row;
        row.label = readLuaStrField(L, rIdx, "label");
        row.value = readLuaStrField(L, rIdx, "value");
        const std::string toneStr = readLuaStrField(L, rIdx, "tone");
        if(!toneStr.empty())
          row.tone = parsePanelTone(toneStr);
        if(!row.label.empty() || !row.value.empty())
          spec.rows.push_back(std::move(row));
        }
      lua_pop(L, 1);
      }
    }
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "actions");
  if(lua_istable(L, -1)) {
    const int n = std::min(lua_objlen(L, -1), 16);
    for(int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      if(lua_istable(L, -1)) {
        const int aIdx = lua_gettop(L);
        PanelActionDef act;
        act.id    = readLuaStrField(L, aIdx, "id");
        act.label = readLuaStrField(L, aIdx, "label");
        bool en = true;
        if(readLuaOptBoolField(L, aIdx, "enabled", en))
          act.enabled = en;
        if(!act.id.empty()) {
          if(act.label.empty())
            act.label = act.id;
          spec.actions.push_back(std::move(act));
          }
        }
      lua_pop(L, 1);
      }
    }
  lua_pop(L, 1);

  sanitizePanelSpec(spec);
  return spec;
  }

std::string qualifyHudId(std::string_view rawId, std::string_view ownerMod) {
  if(rawId.empty())
    return {};
  if(rawId.find(':') != std::string_view::npos)
    return std::string(rawId);
  return std::string(ownerMod) + ":" + std::string(rawId);
  }

HudWidgetSpec parseHudSpecFromLua(lua_State* L, int idx, std::string_view ownerMod) {
  luaL_checktype(L, idx, LUA_TTABLE);
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;

  HudWidgetSpec spec;
  spec.id       = qualifyHudId(readLuaStrField(L, absIdx, "id"), ownerMod);
  spec.ownerMod = std::string(ownerMod);
  spec.title    = readLuaStrField(L, absIdx, "title");

  const std::string anchorStr = readLuaStrField(L, absIdx, "anchor");
  if(!anchorStr.empty())
    spec.anchor = parseHudAnchor(anchorStr);

  double numVal = 0.0;
  if(readLuaOptNumField(L, absIdx, "order", numVal))
    spec.order = int32_t(std::lround(numVal));
  if(readLuaOptNumField(L, absIdx, "width", numVal))
    spec.width = int32_t(std::lround(numVal));

  bool vis = true;
  if(readLuaOptBoolField(L, absIdx, "visible", vis))
    spec.visible = vis;

  lua_getfield(L, absIdx, "body");
  if(lua_istable(L, -1)) {
    uint32_t budget = UiLimits::MaxHudNodes;
    parseUiNodeListFromLua(L, -1, spec.body, 0, budget);
    }
  lua_pop(L, 1);

  sanitizeHudSpec(spec);
  return spec;
  }

struct ReadOnlyGuard final {
  bool& flag;
  bool  prev;
  explicit ReadOnlyGuard(bool& f) : flag(f), prev(f) { flag = true; }
  ~ReadOnlyGuard() { flag = prev; }
  };

} // namespace

void ModHost::rebuildFastFlags() {
  uint32_t mask = 0;
  for(const auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    if(mod->hookRefs.find("damage.calculate") != mod->hookRefs.end())
      mask |= FlagDamageHook;
    if(mod->hookRefs.find("spell.cast") != mod->hookRefs.end())
      mask |= FlagSpellCastHook;
    if(mod->hookRefs.find("loot.roll") != mod->hookRefs.end())
      mask |= FlagLootRollHook;
    if(mod->hookRefs.find("item.tooltip") != mod->hookRefs.end())
      mask |= FlagTooltipHook;
    if(mod->eventRefs.find("modkit:combat_hit") != mod->eventRefs.end())
      mask |= FlagCombatHitListener;
    if(mod->eventRefs.find("modkit:spell_cast") != mod->eventRefs.end())
      mask |= FlagSpellCastListener;
    if(mod->hookRefs.find("combat.formula") != mod->hookRefs.end())
      mask |= FlagCombatFormulaHook;
    if(mod->hookRefs.find("level.up") != mod->hookRefs.end())
      mask |= FlagLevelUpHook;
    }
  fastFlags = mask;
  }

bool ModHost::hasHook(std::string_view hookName) const {
  const std::string key(hookName);
  for(const auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find(key);
    if(it != mod->hookRefs.end() && !it->second.empty())
      return true;
    }
  return false;
  }

bool ModHost::hasEventListener(std::string_view eventName) const {
  const std::string key(eventName);
  for(const auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->eventRefs.find(key);
    if(it != mod->eventRefs.end() && !it->second.empty())
      return true;
    }
  return false;
  }

void ModHost::bindPhase4QueryGlobals(ModRuntime& mod, lua_State* L) {
  auto pushFn = [&](lua_CFunction fn, const char* dbgName) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, dbgName, 1);
    };

  // query.item_id(entity, item_uid) -> string
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    const ItemUid  uid{uint64_t(luaL_checknumber(s, 2))};
    const std::string cid = w ? w->canonicalItemIdOf(ent, uid) : std::string{};
    lua_pushlstring(s, cid.data(), cid.size());
    return 1;
    }, "query.item_id");
  lua_setfield(L, -2, "item_id");

  // query.active_weapon(entity) -> { item_id, uid, props }?
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    const auto info = w ? w->activeWeapon(ent) : std::nullopt;
    if(!info.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    lua_newtable(s);
    lua_pushlstring(s, info->itemId.data(), info->itemId.size());
    lua_setfield(s, -2, "item_id");
    lua_pushnumber(s, double(info->uid.raw));
    lua_setfield(s, -2, "uid");
    if(info->props.has_value()) {
      pushItemProps(s, *info->props);
      lua_setfield(s, -2, "props");
      }
    return 1;
    }, "query.active_weapon");
  lua_setfield(L, -2, "active_weapon");
  }

void ModHost::bindPhase4TxMethods(ModRuntime& mod, lua_State* s) {
  auto bindTx = [&](lua_CFunction fn, const char* name) {
    lua_pushlightuserdata(s, &mod);
    lua_pushcclosure(s, fn, name, 1);
    lua_setfield(s, -2, name);
    };

  bindTx([](lua_State* ls) -> int {
    auto* m = runtimeFromUpvalue(ls);
    auto* tx = m->host->currentTx;
    if(!tx) luaL_error(ls, "transaction expired");
    PanelSpec spec = parsePanelSpecFromLua(ls, 2);
    tx->addShowPanel(std::move(spec));
    lua_pushboolean(ls, 1);
    return 1;
    }, "show_panel");

  bindTx([](lua_State* ls) -> int {
    auto* m = runtimeFromUpvalue(ls);
    auto* tx = m->host->currentTx;
    if(!tx) luaL_error(ls, "transaction expired");
    tx->addClosePanel();
    lua_pushboolean(ls, 1);
    return 1;
    }, "close_panel");

  bindTx([](lua_State* ls) -> int {
    auto* m = runtimeFromUpvalue(ls);
    auto* tx = m->host->currentTx;
    if(!tx) luaL_error(ls, "transaction expired");
    HudWidgetSpec spec = parseHudSpecFromLua(ls, 2, m->manifest.id);
    tx->addSetHud(std::move(spec));
    lua_pushboolean(ls, 1);
    return 1;
    }, "set_hud");

  bindTx([](lua_State* ls) -> int {
    auto* m = runtimeFromUpvalue(ls);
    auto* tx = m->host->currentTx;
    if(!tx) luaL_error(ls, "transaction expired");
    size_t l = 0;
    const char* s = luaL_checklstring(ls, 2, &l);
    tx->addRemoveHud(qualifyHudId(std::string_view(s, l), m->manifest.id));
    lua_pushboolean(ls, 1);
    return 1;
    }, "remove_hud");
  }

DamageHookResult ModHost::evaluateDamageCalculate(IWorldAdapter& world, const DamageHookInput& in) {
  DamageHookResult res;
  res.damage   = in.baseDamage;
  res.critical = in.critical;
  if(!hasDamageHook())
    return res;

  auto* prevWorld = currentWorld;
  currentWorld = &world;
  ReadOnlyGuard roGuard(inReadOnlyHook);

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find("damage.calculate");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled)
        break;
      lua_State* L = mod->L;
      lua_getref(L, fnRef);
      lua_newtable(L);
      lua_pushnumber(L, double(in.attacker.raw));                         lua_setfield(L, -2, "attacker");
      lua_pushlstring(L, in.attackerSymbol.data(), in.attackerSymbol.size()); lua_setfield(L, -2, "attacker_symbol");
      lua_pushnumber(L, double(in.victim.raw));                           lua_setfield(L, -2, "victim");
      lua_pushlstring(L, in.victimSymbol.data(), in.victimSymbol.size()); lua_setfield(L, -2, "victim_symbol");
      lua_pushlstring(L, in.kind.data(), in.kind.size());                 lua_setfield(L, -2, "kind");
      lua_pushlstring(L, in.weaponId.data(), in.weaponId.size());         lua_setfield(L, -2, "weapon_id");
      lua_pushnumber(L, double(in.weaponUid.raw));                        lua_setfield(L, -2, "weapon_uid");
      if(in.weaponProps.has_value()) {
        pushItemProps(L, *in.weaponProps);
        lua_setfield(L, -2, "weapon_props");
        }
      lua_pushnumber(L, double(in.spellId));                              lua_setfield(L, -2, "spell_id");
      lua_pushnumber(L, double(in.baseDamage));                           lua_setfield(L, -2, "base_damage");
      lua_pushnumber(L, double(res.damage));                              lua_setfield(L, -2, "current_damage");
      lua_pushboolean(L, res.critical ? 1 : 0);                           lua_setfield(L, -2, "critical");
      lua_pushboolean(L, in.invincible ? 1 : 0);                          lua_setfield(L, -2, "invincible");

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, L, config.syncHookBudgetUs);
        status = lua_pcall(L, 1, 1, 0);
      }
      currentMod = nullptr;

      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(L));
        continue;
        }
      mod->consecutiveFault = 0;

      if(lua_isnumber(L, -1)) {
        const double d = lua_tonumber(L, -1);
        if(std::isfinite(d)) {
          res.damage   = std::max<int32_t>(0, int32_t(std::lround(d)));
          res.modified = true;
          }
        }
      else if(lua_istable(L, -1)) {
        lua_getfield(L, -1, "damage");
        if(lua_isnumber(L, -1)) {
          const double d = lua_tonumber(L, -1);
          if(std::isfinite(d)) {
            res.damage   = std::max<int32_t>(0, int32_t(std::lround(d)));
            res.modified = true;
            }
          }
        lua_pop(L, 1);

        lua_getfield(L, -1, "critical");
        if(lua_isboolean(L, -1)) {
          res.critical = (lua_toboolean(L, -1) != 0);
          res.modified = true;
          }
        lua_pop(L, 1);
        }
      lua_pop(L, 1);
      }
    }

  currentWorld = prevWorld;
  return res;
  }

SpellCastHookResult ModHost::evaluateSpellCast(IWorldAdapter& world, const SpellCastHookInput& in) {
  SpellCastHookResult res;
  if(!hasSpellCastHook())
    return res;

  auto* prevWorld = currentWorld;
  currentWorld = &world;
  ReadOnlyGuard roGuard(inReadOnlyHook);

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr || res.cancelled)
      continue;
    auto it = mod->hookRefs.find("spell.cast");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled || res.cancelled)
        break;
      lua_State* L = mod->L;
      lua_getref(L, fnRef);
      lua_newtable(L);
      lua_pushnumber(L, double(in.caster.raw));                           lua_setfield(L, -2, "caster");
      lua_pushlstring(L, in.casterSymbol.data(), in.casterSymbol.size()); lua_setfield(L, -2, "caster_symbol");
      lua_pushnumber(L, double(in.target.raw));                           lua_setfield(L, -2, "target");
      lua_pushlstring(L, in.targetSymbol.data(), in.targetSymbol.size()); lua_setfield(L, -2, "target_symbol");
      lua_pushnumber(L, double(in.spellId));                              lua_setfield(L, -2, "spell_id");
      lua_pushlstring(L, in.spellItemId.data(), in.spellItemId.size());   lua_setfield(L, -2, "spell_item_id");
      lua_pushnumber(L, double(in.spellItemUid.raw));                     lua_setfield(L, -2, "spell_item_uid");
      lua_pushboolean(L, in.isScroll ? 1 : 0);                            lua_setfield(L, -2, "is_scroll");
      lua_pushnumber(L, double(in.castLevel));                            lua_setfield(L, -2, "cast_level");
      lua_pushnumber(L, double(in.manaCost));                             lua_setfield(L, -2, "mana_cost");
      lua_pushnumber(L, double(in.damagePerLevel));                       lua_setfield(L, -2, "damage_per_level");

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, L, config.syncHookBudgetUs);
        status = lua_pcall(L, 1, 1, 0);
      }
      currentMod = nullptr;

      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(L));
        continue;
        }
      mod->consecutiveFault = 0;

      if(lua_isboolean(L, -1)) {
        if(lua_toboolean(L, -1) == 0)
          res.cancelled = true;
        }
      else if(lua_istable(L, -1)) {
        lua_getfield(L, -1, "cancel");
        if(lua_isboolean(L, -1) && lua_toboolean(L, -1) != 0)
          res.cancelled = true;
        lua_pop(L, 1);

        lua_getfield(L, -1, "damage_scale");
        if(lua_isnumber(L, -1)) {
          const double sc = lua_tonumber(L, -1);
          if(std::isfinite(sc) && sc >= 0.0)
            res.damageScale *= float(std::clamp(sc, 0.0, 10.0));
          }
        lua_pop(L, 1);

        lua_getfield(L, -1, "bonus_damage");
        if(lua_isnumber(L, -1)) {
          const double bd = lua_tonumber(L, -1);
          if(std::isfinite(bd))
            res.bonusDamage += int32_t(std::lround(bd));
          }
        lua_pop(L, 1);
        }
      lua_pop(L, 1);
      }
    }

  currentWorld = prevWorld;
  return res;
  }

std::vector<LootDropEntry> ModHost::evaluateLootRoll(IWorldAdapter& world, const LootRollInput& in) {
  std::vector<LootDropEntry> out;
  if(!hasLootRollHook())
    return out;

  auto* prevWorld = currentWorld;
  currentWorld = &world;
  ReadOnlyGuard roGuard(inReadOnlyHook);

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find("loot.roll");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled)
        break;
      lua_State* L = mod->L;
      lua_getref(L, fnRef);
      lua_newtable(L);
      lua_pushnumber(L, double(in.victim.raw));                           lua_setfield(L, -2, "victim");
      lua_pushlstring(L, in.victimSymbol.data(), in.victimSymbol.size()); lua_setfield(L, -2, "victim_symbol");
      lua_pushnumber(L, double(in.killer.raw));                           lua_setfield(L, -2, "killer");
      lua_pushlstring(L, in.killerSymbol.data(), in.killerSymbol.size()); lua_setfield(L, -2, "killer_symbol");
      lua_pushboolean(L, in.isMonster ? 1 : 0);                           lua_setfield(L, -2, "is_monster");

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, L, config.cpuBudgetUs);
        status = lua_pcall(L, 1, 1, 0);
      }
      currentMod = nullptr;

      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(L));
        continue;
        }
      mod->consecutiveFault = 0;

      if(lua_istable(L, -1)) {
        const int n = std::min(lua_objlen(L, -1), 16);
        for(int i = 1; i <= n; ++i) {
          lua_rawgeti(L, -1, i);
          if(lua_istable(L, -1)) {
            const int eIdx = lua_gettop(L);
            LootDropEntry entry;
            lua_getfield(L, eIdx, "item");
            if(lua_isstring(L, -1)) {
              size_t l = 0;
              const char* s = lua_tolstring(L, -1, &l);
              entry.itemId.assign(s, l);
              }
            lua_pop(L, 1);

            lua_getfield(L, eIdx, "count");
            if(lua_isnumber(L, -1)) {
              const double c = lua_tonumber(L, -1);
              if(std::isfinite(c) && c >= 1.0)
                entry.count = uint32_t(std::min(c, 999.0));
              }
            lua_pop(L, 1);

            lua_getfield(L, eIdx, "props");
            if(lua_istable(L, -1)) {
              ItemInstanceProps p;
              readLuaItemProps(L, -1, p);
              entry.props = std::move(p);
              }
            lua_pop(L, 1);

            if(!entry.itemId.empty() && activeRegistry != nullptr && activeRegistry->findItem(entry.itemId) != nullptr)
              out.push_back(std::move(entry));
            }
          lua_pop(L, 1);
          }
        }
      lua_pop(L, 1);
      }
    }

  currentWorld = prevWorld;
  return out;
  }

std::vector<TooltipRow> ModHost::evaluateItemTooltip(IWorldAdapter& world, EntityId actor, ItemUid itemUid) {
  std::vector<TooltipRow> out;
  if(!hasTooltipHook())
    return out;

  const std::string itemId = world.canonicalItemIdOf(actor, itemUid);
  const auto props         = world.itemProps(actor, itemUid);

  auto* prevWorld = currentWorld;
  currentWorld = &world;
  ReadOnlyGuard roGuard(inReadOnlyHook);

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find("item.tooltip");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled)
        break;
      lua_State* L = mod->L;
      lua_getref(L, fnRef);
      lua_newtable(L);
      lua_pushnumber(L, double(actor.raw));                    lua_setfield(L, -2, "actor");
      lua_pushnumber(L, double(itemUid.raw));                  lua_setfield(L, -2, "item_uid");
      lua_pushlstring(L, itemId.data(), itemId.size());        lua_setfield(L, -2, "item_id");
      if(props.has_value()) {
        pushItemProps(L, *props);
        lua_setfield(L, -2, "props");
        }

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, L, config.syncHookBudgetUs);
        status = lua_pcall(L, 1, 1, 0);
      }
      currentMod = nullptr;

      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(L));
        continue;
        }
      mod->consecutiveFault = 0;

      if(lua_istable(L, -1)) {
        const int n = std::min(lua_objlen(L, -1), 8);
        for(int i = 1; i <= n; ++i) {
          lua_rawgeti(L, -1, i);
          if(lua_istable(L, -1)) {
            const int rIdx = lua_gettop(L);
            TooltipRow row;
            lua_getfield(L, rIdx, "label");
            if(lua_isstring(L, -1)) {
              size_t l = 0;
              const char* s = lua_tolstring(L, -1, &l);
              row.label.assign(s, l);
              }
            lua_pop(L, 1);

            lua_getfield(L, rIdx, "value");
            if(lua_isstring(L, -1)) {
              size_t l = 0;
              const char* s = lua_tolstring(L, -1, &l);
              row.value.assign(s, l);
              }
            lua_pop(L, 1);

            if(!row.label.empty())
              out.push_back(std::move(row));
            }
          lua_pop(L, 1);
          }
        }
      lua_pop(L, 1);
      }
    }

  currentWorld = prevWorld;
  return out;
  }

void ModHost::dispatchCombatHit(IWorldAdapter& world, const DamageHookInput& in,
                                int32_t appliedDamage, bool critical, bool killed, bool unconscious) {
  if(hasCombatHitListener()) {
    ModEvent ev;
    ev.name = "modkit:combat_hit";
    ev.payload.emplace("attacker",        int64_t(in.attacker.raw));
    ev.payload.emplace("attacker_symbol", in.attackerSymbol);
    ev.payload.emplace("victim",          int64_t(in.victim.raw));
    ev.payload.emplace("victim_symbol",   in.victimSymbol);
    ev.payload.emplace("kind",            in.kind);
    ev.payload.emplace("weapon_id",       in.weaponId);
    ev.payload.emplace("weapon_uid",      int64_t(in.weaponUid.raw));
    ev.payload.emplace("spell_id",        int64_t(in.spellId));
    ev.payload.emplace("damage",          int64_t(appliedDamage));
    ev.payload.emplace("critical",        critical);
    ev.payload.emplace("killed",          killed);
    ev.payload.emplace("unconscious",     unconscious);
    emitEvent(world, ev, 0);
    }
  if(killed)
    dispatchNpcDeath(world, in.victim, in.victimSymbol, in.attacker, in.attackerSymbol);
  }

void ModHost::dispatchSpellCast(IWorldAdapter& world, const SpellCastHookInput& in, bool cancelled) {
  if(!hasSpellCastListener())
    return;
  ModEvent ev;
  ev.name = "modkit:spell_cast";
  ev.payload.emplace("caster",        int64_t(in.caster.raw));
  ev.payload.emplace("caster_symbol", in.casterSymbol);
  ev.payload.emplace("target",        int64_t(in.target.raw));
  ev.payload.emplace("target_symbol", in.targetSymbol);
  ev.payload.emplace("spell_id",      int64_t(in.spellId));
  ev.payload.emplace("spell_item_id", in.spellItemId);
  ev.payload.emplace("cast_level",    int64_t(in.castLevel));
  ev.payload.emplace("cancelled",     cancelled);
  emitEvent(world, ev, 0);
  }

void ModHost::dispatchPanelAction(IWorldAdapter& world, std::string_view panelId, std::string_view actionId) {
  if(panelId == "gothic:mod_hub") {
    handleModHubAction(world, actionId);
    return;
    }
  ModEvent ev;
  ev.name = "modkit:panel_action";
  ev.payload.emplace("panel_id",  std::string(panelId));
  ev.payload.emplace("action_id", std::string(actionId));
  ev.payload.emplace("player",    int64_t(world.heroId().raw));
  emitEvent(world, ev, 0);
  }

void ModHost::dispatchPanelChange(IWorldAdapter& world, std::string_view panelId,
                                  std::string_view controlId, std::string_view kind,
                                  const ItemPropValue& value) {
  if(panelId == "gothic:mod_hub") {
    handleModHubChange(world, controlId, value);
    return;
    }
  ModEvent ev;
  ev.name = "modkit:panel_change";
  ev.payload.emplace("panel_id",   std::string(panelId));
  ev.payload.emplace("control_id", std::string(controlId));
  ev.payload.emplace("kind",       std::string(kind));
  ev.payload.emplace("value",      value);
  ev.payload.emplace("player",     int64_t(world.heroId().raw));
  emitEvent(world, ev, 0);
  }

void ModHost::dispatchOpenPanel(IWorldAdapter& world, std::string_view panelId, EntityId player) {
  ModEvent ev;
  ev.name = "modkit:open_panel";
  ev.payload.emplace("panel_id", std::string(panelId));
  ev.payload.emplace("player",   int64_t(player.raw));
  emitEvent(world, ev, 0);
  }

} // namespace modkit
