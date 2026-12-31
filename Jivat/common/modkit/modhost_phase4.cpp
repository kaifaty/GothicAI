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
using detail::rawFieldBool;
using detail::rawFieldNumber;
using detail::rawFieldString;
using detail::readLuaItemProps;
using detail::runtimeFromUpvalue;

namespace {

std::string readLuaStrField(lua_State* L, int tblIdx, const char* key) {
  std::string out;
  rawFieldString(L, tblIdx, key, out);
  return out;
  }

bool readLuaOptNumField(lua_State* L, int tblIdx, const char* key, double& out) {
  return rawFieldNumber(L, tblIdx, key, out);
  }

bool readLuaOptBoolField(lua_State* L, int tblIdx, const char* key, bool& out) {
  return rawFieldBool(L, tblIdx, key, out);
  }

void parseOptionListFromLua(lua_State* L, int tblIdx, const char* fieldName,
                            std::vector<UiOptionItem>& out, size_t maxCount) {
  lua_rawgetfield(L, tblIdx, fieldName);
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
          lua_rawgetfield(L, nIdx, "children");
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

  lua_rawgetfield(L, absIdx, "body");
  if(lua_istable(L, -1)) {
    uint32_t budget = UiLimits::MaxPanelNodes;
    parseUiNodeListFromLua(L, -1, spec.body, 0, budget);
    }
  lua_pop(L, 1);

  lua_rawgetfield(L, absIdx, "rows");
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

  lua_rawgetfield(L, absIdx, "actions");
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

  lua_rawgetfield(L, absIdx, "body");
  if(lua_istable(L, -1)) {
    uint32_t budget = UiLimits::MaxHudNodes;
    parseUiNodeListFromLua(L, -1, spec.body, 0, budget);
    }
  lua_pop(L, 1);

  sanitizeHudSpec(spec);
  return spec;
  }

bool hasActiveIndexedHook(const ModHost::EffectsHookIndex& index, std::string_view hookName) {
  if(const auto it = index.byId.find(hookName); it != index.byId.end()) {
    for(const auto& [targetId, vec] : it->second) {
      (void)targetId;
      for(const auto& e : vec) {
        if(e.mod != nullptr && e.mod->enabled && e.mod->L != nullptr && e.fnRef != LUA_NOREF)
          return true;
        }
      }
    }
  if(const auto it = index.catchAll.find(hookName); it != index.catchAll.end()) {
    for(const auto& e : it->second) {
      if(e.mod != nullptr && e.mod->enabled && e.mod->L != nullptr && e.fnRef != LUA_NOREF)
        return true;
      }
    }
  return false;
  }

} // namespace

void ModHost::rebuildFastFlags() {
  uint32_t mask = 0;
  eventIndex.clear();
  for(const auto& mod : mods) {
    if(mod->L == nullptr)
      continue;
    for(const auto& [eventName, refs] : mod->eventRefs) {
      if(refs.empty())
        continue;
      auto& bucket = eventIndex[eventName];
      for(int fnRef : refs) {
        if(fnRef != LUA_NOREF)
          bucket.push_back(IndexedHookRef{mod.get(), fnRef});
        }
      }
    if(!mod->enabled)
      continue;
    if(mod->hookRefs.find("damage.calculate") != mod->hookRefs.end())
      mask |= FlagDamageHook;
    if(mod->hookRefs.find("spell.cast") != mod->hookRefs.end())
      mask |= FlagSpellCastHook;
    if(mod->hookRefs.find("loot.roll") != mod->hookRefs.end())
      mask |= FlagLootRollHook;
    if(mod->hookRefs.find("item.tooltip") != mod->hookRefs.end())
      mask |= FlagTooltipHook;
    if(mod->hookRefs.find("combat.formula") != mod->hookRefs.end())
      mask |= FlagCombatFormulaHook;
    if(mod->hookRefs.find("level.up") != mod->hookRefs.end())
      mask |= FlagLevelUpHook;
    if(mod->hookRefs.find("trade.quote") != mod->hookRefs.end())
      mask |= FlagTradeQuoteHook;
    if(mod->hookRefs.find("routine.enter") != mod->hookRefs.end())
      mask |= FlagRoutineEnterHook;
    if(mod->hookRefs.find("routine.exit") != mod->hookRefs.end())
      mask |= FlagRoutineExitHook;
    if(mod->hookRefs.find("dialog.can_show") != mod->hookRefs.end())
      mask |= FlagDialogCanShowHook;
    if(mod->hookRefs.find("dialog.exec") != mod->hookRefs.end())
      mask |= FlagDialogExecHook;
    if(mod->hookRefs.find("dialog.choices") != mod->hookRefs.end())
      mask |= FlagDialogChoicesHook;
    if(mod->hookRefs.find("chapter.enter") != mod->hookRefs.end())
      mask |= FlagChapterEnterHook;
    if(mod->hookRefs.find("trigger.fire") != mod->hookRefs.end())
      mask |= FlagTriggerFireHook;
    if(mod->hookRefs.find("world.enter") != mod->hookRefs.end())
      mask |= FlagWorldEnterHook;
    if(mod->hookRefs.find("world.leave") != mod->hookRefs.end())
      mask |= FlagWorldLeaveHook;
    if(mod->hookRefs.find("perception.assess") != mod->hookRefs.end())
      mask |= FlagPerceptionAssessHook;
    if(mod->hookRefs.find("ai_state.enter") != mod->hookRefs.end())
      mask |= FlagAiStateEnterHook;
    if(mod->hookRefs.find("ai_state.exit") != mod->hookRefs.end())
      mask |= FlagAiStateExitHook;
    if(mod->hookRefs.find("crime.report") != mod->hookRefs.end())
      mask |= FlagCrimeReportHook;
    if(mod->hookRefs.find("combat.dodge") != mod->hookRefs.end())
      mask |= FlagCombatDodgeHook;
    if(mod->hookRefs.find("ai.tool_call") != mod->hookRefs.end())
      mask |= FlagAiToolCallHook;
    }
  auto hasActiveEvent = [&](std::string_view name) {
    const auto it = eventIndex.find(name);
    if(it == eventIndex.end())
      return false;
    for(const auto& e : it->second) {
      if(e.mod != nullptr && e.mod->enabled && e.mod->L != nullptr && e.fnRef != LUA_NOREF)
        return true;
      }
    return false;
    };
  if(hasActiveEvent("modkit:combat_hit"))
    mask |= FlagCombatHitListener;
  if(hasActiveEvent("modkit:spell_cast"))
    mask |= FlagSpellCastListener;
  if(hasActiveEvent("status.changed"))
    mask |= FlagStatusChangedListener;
  if(hasActiveEvent("sim.damage"))
    mask |= FlagSimDamageListener;
  if(hasActiveEvent("sim.npc_lifecycle") || hasActiveEvent("modkit:npc_death"))
    mask |= FlagNpcLifecycleListener;
  if(hasActiveEvent("quest.changed"))
    mask |= FlagQuestChangedListener;
  if(hasActiveEvent("modkit:tick"))
    mask |= FlagTickListener;
  if(hasActiveIndexedHook(effectsIndex, "damage.calculate"))
    mask |= FlagDamageHook;
  if(hasActiveIndexedHook(effectsIndex, "spell.cast"))
    mask |= FlagSpellCastHook;
  if(hasActiveIndexedHook(effectsIndex, "loot.roll"))
    mask |= FlagLootRollHook;
  if(hasActiveIndexedHook(effectsIndex, "item.tooltip"))
    mask |= FlagTooltipHook;
  if(hasActiveIndexedHook(effectsIndex, "combat.formula"))
    mask |= FlagCombatFormulaHook;
  if(hasActiveIndexedHook(effectsIndex, "level.up"))
    mask |= FlagLevelUpHook;
  if(hasActiveIndexedHook(effectsIndex, "trade.quote"))
    mask |= FlagTradeQuoteHook;
  if(hasActiveIndexedHook(effectsIndex, "routine.enter"))
    mask |= FlagRoutineEnterHook;
  if(hasActiveIndexedHook(effectsIndex, "routine.exit"))
    mask |= FlagRoutineExitHook;
  if(hasActiveIndexedHook(effectsIndex, "dialog.can_show"))
    mask |= FlagDialogCanShowHook;
  if(hasActiveIndexedHook(effectsIndex, "dialog.exec"))
    mask |= FlagDialogExecHook;
  if(hasActiveIndexedHook(effectsIndex, "dialog.choices"))
    mask |= FlagDialogChoicesHook;
  if(hasActiveIndexedHook(effectsIndex, "chapter.enter"))
    mask |= FlagChapterEnterHook;
  if(hasActiveIndexedHook(effectsIndex, "trigger.fire"))
    mask |= FlagTriggerFireHook;
  if(hasActiveIndexedHook(effectsIndex, "world.enter"))
    mask |= FlagWorldEnterHook;
  if(hasActiveIndexedHook(effectsIndex, "world.leave"))
    mask |= FlagWorldLeaveHook;
  if(hasActiveIndexedHook(effectsIndex, "perception.assess"))
    mask |= FlagPerceptionAssessHook;
  if(hasActiveIndexedHook(effectsIndex, "ai_state.enter"))
    mask |= FlagAiStateEnterHook;
  if(hasActiveIndexedHook(effectsIndex, "ai_state.exit"))
    mask |= FlagAiStateExitHook;
  if(hasActiveIndexedHook(effectsIndex, "crime.report"))
    mask |= FlagCrimeReportHook;
  if(hasActiveIndexedHook(effectsIndex, "combat.dodge"))
    mask |= FlagCombatDodgeHook;
  if(hasActiveIndexedHook(effectsIndex, "ai.tool_call"))
    mask |= FlagAiToolCallHook;
  fastFlags = mask;
  ++bindingsVersion;
  }

bool ModHost::hasHook(std::string_view hookName) const {
  for(const auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find(hookName);
    if(it != mod->hookRefs.end() && !it->second.empty())
      return true;
    }
  return hasActiveIndexedHook(effectsIndex, hookName);
  }

bool ModHost::hasEventListener(std::string_view eventName) const {
  const auto it = eventIndex.find(eventName);
  if(it == eventIndex.end())
    return false;
  for(const auto& e : it->second) {
    if(e.mod != nullptr && e.mod->enabled && e.mod->L != nullptr && e.fnRef != LUA_NOREF)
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

  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct DamageCtx final {
    const DamageHookInput* in          = nullptr;
    int32_t                curDamage   = 0;
    bool                   curCritical = false;
    bool                   hasDamage   = false;
    int32_t                outDamage   = 0;
    bool                   hasCritical = false;
    bool                   outCritical = false;
    };

  SmallHookList targets;
  collectHooksForKeys("damage.calculate", {in.weaponId, in.attackerSymbol, in.victimSymbol, in.kind}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    DamageCtx ctx{&in, res.damage, res.critical, false, 0, false, false};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<DamageCtx*>(ud);
        const auto& d = *c->in;
        lua_newtable(s);
        lua_pushnumber(s, double(d.attacker.raw));                           lua_rawsetfield(s, -2, "attacker");
        lua_pushlstring(s, d.attackerSymbol.data(), d.attackerSymbol.size()); lua_rawsetfield(s, -2, "attacker_symbol");
        lua_pushnumber(s, double(d.victim.raw));                             lua_rawsetfield(s, -2, "victim");
        lua_pushlstring(s, d.victimSymbol.data(), d.victimSymbol.size());     lua_rawsetfield(s, -2, "victim_symbol");
        lua_pushlstring(s, d.kind.data(), d.kind.size());                     lua_rawsetfield(s, -2, "kind");
        lua_pushlstring(s, d.weaponId.data(), d.weaponId.size());             lua_rawsetfield(s, -2, "weapon_id");
        lua_pushnumber(s, double(d.weaponUid.raw));                           lua_rawsetfield(s, -2, "weapon_uid");
        if(d.weaponProps.has_value()) {
          pushItemProps(s, *d.weaponProps);
          lua_rawsetfield(s, -2, "weapon_props");
          }
        lua_pushnumber(s, double(d.spellId));                                 lua_rawsetfield(s, -2, "spell_id");
        lua_pushnumber(s, double(d.baseDamage));                              lua_rawsetfield(s, -2, "base_damage");
        lua_pushnumber(s, double(c->curDamage));                              lua_rawsetfield(s, -2, "current_damage");
        lua_pushboolean(s, c->curCritical ? 1 : 0);                           lua_rawsetfield(s, -2, "critical");
        lua_pushboolean(s, d.invincible ? 1 : 0);                             lua_rawsetfield(s, -2, "invincible");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<DamageCtx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TNUMBER) {
          const double d = lua_tonumber(s, baseIdx);
          if(std::isfinite(d)) {
            c->outDamage = std::max<int32_t>(0, int32_t(std::lround(d)));
            c->hasDamage = true;
            }
          }
        else if(lua_istable(s, baseIdx)) {
          double d = 0.0;
          if(rawFieldNumber(s, baseIdx, "damage", d)) {
            c->outDamage = std::max<int32_t>(0, int32_t(std::lround(d)));
            c->hasDamage = true;
            }
          bool crit = false;
          if(rawFieldBool(s, baseIdx, "critical", crit)) {
            c->outCritical = crit;
            c->hasCritical = true;
            }
          }
        },
      &ctx);
    if(ok) {
      if(ctx.hasDamage) {
        res.damage   = ctx.outDamage;
        res.modified = true;
        }
      if(ctx.hasCritical) {
        res.critical = ctx.outCritical;
        res.modified = true;
        }
      }
    }

  return res;
  }

SpellCastHookResult ModHost::evaluateSpellCast(IWorldAdapter& world, const SpellCastHookInput& in) {
  SpellCastHookResult res;
  if(!hasSpellCastHook())
    return res;

  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct SpellCastCtx final {
    const SpellCastHookInput* in          = nullptr;
    bool                      cancelled   = false;
    bool                      hasScale    = false;
    float                     damageScale = 1.f;
    bool                      hasBonus    = false;
    int32_t                   bonusDamage = 0;
    };

  auto invokeSpellCastEntry = [&](ModRuntime& mod, int fnRef) {
    if(!mod.enabled || mod.L == nullptr || fnRef == LUA_NOREF || res.cancelled)
      return;
    SpellCastCtx ctx{&in, false, false, 1.f, false, 0};
    const bool ok = invokeProtected(
      mod, fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<SpellCastCtx*>(ud);
        const auto& d = *c->in;
        lua_newtable(s);
        lua_pushnumber(s, double(d.caster.raw));                             lua_rawsetfield(s, -2, "caster");
        lua_pushlstring(s, d.casterSymbol.data(), d.casterSymbol.size());     lua_rawsetfield(s, -2, "caster_symbol");
        lua_pushnumber(s, double(d.target.raw));                             lua_rawsetfield(s, -2, "target");
        lua_pushlstring(s, d.targetSymbol.data(), d.targetSymbol.size());     lua_rawsetfield(s, -2, "target_symbol");
        lua_pushnumber(s, double(d.spellId));                                 lua_rawsetfield(s, -2, "spell_id");
        lua_pushlstring(s, d.spellItemId.data(), d.spellItemId.size());       lua_rawsetfield(s, -2, "spell_item_id");
        lua_pushnumber(s, double(d.spellItemUid.raw));                        lua_rawsetfield(s, -2, "spell_item_uid");
        lua_pushboolean(s, d.isScroll ? 1 : 0);                               lua_rawsetfield(s, -2, "is_scroll");
        lua_pushnumber(s, double(d.castLevel));                               lua_rawsetfield(s, -2, "cast_level");
        lua_pushnumber(s, double(d.manaCost));                                lua_rawsetfield(s, -2, "mana_cost");
        lua_pushnumber(s, double(d.damagePerLevel));                          lua_rawsetfield(s, -2, "damage_per_level");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<SpellCastCtx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TBOOLEAN) {
          if(lua_toboolean(s, baseIdx) == 0)
            c->cancelled = true;
          }
        else if(lua_istable(s, baseIdx)) {
          bool cancel = false;
          if(rawFieldBool(s, baseIdx, "cancel", cancel) && cancel)
            c->cancelled = true;

          double sc = 0.0;
          if(rawFieldNumber(s, baseIdx, "damage_scale", sc) && sc >= 0.0) {
            c->damageScale = float(std::clamp(sc, 0.0, 10.0));
            c->hasScale    = true;
            }

          double bd = 0.0;
          if(rawFieldNumber(s, baseIdx, "bonus_damage", bd)) {
            c->bonusDamage = int32_t(std::lround(bd));
            c->hasBonus    = true;
            }
          }
        },
      &ctx);
    if(ok) {
      if(ctx.cancelled)
        res.cancelled = true;
      if(ctx.hasScale)
        res.damageScale *= ctx.damageScale;
      if(ctx.hasBonus)
        res.bonusDamage += ctx.bonusDamage;
      }
    };

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr || res.cancelled)
      continue;
    auto it = mod->hookRefs.find("spell.cast");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled || res.cancelled)
        break;
      invokeSpellCastEntry(*mod, fnRef);
      }
    }

  if(!res.cancelled) {
    if(const auto itByName = effectsIndex.byId.find("spell.cast"); itByName != effectsIndex.byId.end()) {
      auto dispatchForTarget = [&](std::string_view targetId) {
        if(targetId.empty() || res.cancelled)
          return;
        if(const auto tid = itByName->second.find(targetId); tid != itByName->second.end()) {
          for(const auto& entry : tid->second) {
            if(res.cancelled)
              break;
            if(entry.mod != nullptr)
              invokeSpellCastEntry(*entry.mod, entry.fnRef);
            }
          }
        };
      dispatchForTarget(in.spellItemId);
      if(in.spellCanonicalId != in.spellItemId)
        dispatchForTarget(in.spellCanonicalId);
      }
    }

  if(!res.cancelled) {
    if(const auto itCatch = effectsIndex.catchAll.find("spell.cast"); itCatch != effectsIndex.catchAll.end()) {
      for(const auto& entry : itCatch->second) {
        if(res.cancelled)
          break;
        if(entry.mod == nullptr)
          continue;
        const auto hr = entry.mod->hookRefs.find("spell.cast");
        if(hr != entry.mod->hookRefs.end() &&
           std::find(hr->second.begin(), hr->second.end(), entry.fnRef) != hr->second.end())
          continue;
        invokeSpellCastEntry(*entry.mod, entry.fnRef);
        }
      }
    }

  return res;
  }

std::vector<LootDropEntry> ModHost::evaluateLootRoll(IWorldAdapter& world, const LootRollInput& in) {
  std::vector<LootDropEntry> out;
  if(!hasLootRollHook())
    return out;

  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct LootRollCtx final {
    const LootRollInput*       in       = nullptr;
    const ContentRegistry*     registry = nullptr;
    std::vector<LootDropEntry> entries;
    };

  SmallHookList targets;
  collectHooksForKeys("loot.roll", {in.victimSymbol, in.killerSymbol}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    LootRollCtx ctx{&in, activeRegistry, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<LootRollCtx*>(ud);
        const auto& d = *c->in;
        lua_newtable(s);
        lua_pushnumber(s, double(d.victim.raw));                             lua_rawsetfield(s, -2, "victim");
        lua_pushlstring(s, d.victimSymbol.data(), d.victimSymbol.size());     lua_rawsetfield(s, -2, "victim_symbol");
        lua_pushnumber(s, double(d.killer.raw));                             lua_rawsetfield(s, -2, "killer");
        lua_pushlstring(s, d.killerSymbol.data(), d.killerSymbol.size());     lua_rawsetfield(s, -2, "killer_symbol");
        lua_pushboolean(s, d.isMonster ? 1 : 0);                              lua_rawsetfield(s, -2, "is_monster");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<LootRollCtx*>(ud);
        if(!lua_istable(s, baseIdx))
          return;
        const int n = std::min(lua_objlen(s, baseIdx), 16);
        for(int i = 1; i <= n; ++i) {
          lua_rawgeti(s, baseIdx, i);
          if(lua_istable(s, -1)) {
            const int eIdx = lua_gettop(s);
            LootDropEntry entry;
            rawFieldString(s, eIdx, "item", entry.itemId);

            double cnt = 0.0;
            if(rawFieldNumber(s, eIdx, "count", cnt) && cnt >= 1.0)
              entry.count = uint32_t(std::min(cnt, 999.0));

            lua_rawgetfield(s, eIdx, "props");
            if(lua_istable(s, -1)) {
              ItemInstanceProps p;
              readLuaItemProps(s, -1, p);
              entry.props = std::move(p);
              }
            lua_pop(s, 1);

            if(!entry.itemId.empty() && c->registry != nullptr && c->registry->findItem(entry.itemId) != nullptr)
              c->entries.push_back(std::move(entry));
            }
          lua_pop(s, 1);
          }
        },
      &ctx);
    if(ok) {
      for(auto& e : ctx.entries)
        out.push_back(std::move(e));
      }
    }

  return out;
  }

std::vector<TooltipRow> ModHost::evaluateItemTooltip(IWorldAdapter& world, EntityId actor, ItemUid itemUid) {
  std::vector<TooltipRow> out;
  if(!hasTooltipHook())
    return out;

  const std::string itemId = world.canonicalItemIdOf(actor, itemUid);
  const auto props         = world.itemProps(actor, itemUid);

  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct TooltipCtx final {
    EntityId                                actor;
    ItemUid                                 itemUid;
    const std::string*                      itemId = nullptr;
    const std::optional<ItemInstanceProps>* props  = nullptr;
    std::vector<TooltipRow>                 rows;
    };

  SmallHookList targets;
  collectHooksForKeys("item.tooltip", {itemId}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    TooltipCtx ctx{actor, itemUid, &itemId, &props, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<TooltipCtx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->actor.raw));                  lua_rawsetfield(s, -2, "actor");
        lua_pushnumber(s, double(c->itemUid.raw));                lua_rawsetfield(s, -2, "item_uid");
        lua_pushlstring(s, c->itemId->data(), c->itemId->size()); lua_rawsetfield(s, -2, "item_id");
        if(c->props->has_value()) {
          pushItemProps(s, **c->props);
          lua_rawsetfield(s, -2, "props");
          }
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<TooltipCtx*>(ud);
        if(!lua_istable(s, baseIdx))
          return;
        const int n = std::min(lua_objlen(s, baseIdx), 8);
        for(int i = 1; i <= n; ++i) {
          lua_rawgeti(s, baseIdx, i);
          if(lua_istable(s, -1)) {
            const int rIdx = lua_gettop(s);
            TooltipRow row;
            rawFieldString(s, rIdx, "label", row.label);
            rawFieldString(s, rIdx, "value", row.value);
            if(!row.label.empty())
              c->rows.push_back(std::move(row));
            }
          lua_pop(s, 1);
          }
        },
      &ctx);
    if(ok) {
      for(auto& r : ctx.rows)
        out.push_back(std::move(r));
      }
    }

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
  if(!cancelled && activeRegistry != nullptr) {
    const SpellDef* sdef = in.spellId != 0 ? activeRegistry->findSpellByRuntimeId(in.spellId) : nullptr;
    if(sdef == nullptr && !in.spellItemId.empty())
      sdef = activeRegistry->findSpell(in.spellItemId);
    if(sdef != nullptr && !sdef->applyStatus.empty()) {
      const EntityId dest = (sdef->targetMode == "self") ? in.caster : in.target;
      if(dest.valid() && world.entityExists(dest))
        world.applyStatus(dest, sdef->applyStatus, in.caster);
      }
    }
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
