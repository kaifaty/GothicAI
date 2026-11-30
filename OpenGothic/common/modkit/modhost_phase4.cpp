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

PanelTone parsePanelTone(std::string_view s) noexcept {
  if(s == "accent") return PanelTone::Accent;
  if(s == "muted")  return PanelTone::Muted;
  if(s == "good")   return PanelTone::Good;
  if(s == "warn")   return PanelTone::Warn;
  return PanelTone::Normal;
  }

PanelSpec parsePanelSpecFromLua(lua_State* L, int idx) {
  luaL_checktype(L, idx, LUA_TTABLE);
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;

  PanelSpec spec;
  auto readStr = [&](const char* key, std::string& dst) {
    lua_getfield(L, absIdx, key);
    if(lua_isstring(L, -1)) {
      size_t l = 0;
      const char* s = lua_tolstring(L, -1, &l);
      dst.assign(s, l);
      }
    lua_pop(L, 1);
    };

  readStr("id", spec.id);
  readStr("title", spec.title);
  readStr("subtitle", spec.subtitle);

  lua_getfield(L, absIdx, "rows");
  if(lua_istable(L, -1)) {
    const int n = std::min(lua_objlen(L, -1), 64);
    for(int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      if(lua_istable(L, -1)) {
        const int rIdx = lua_gettop(L);
        PanelRowDef row;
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

        lua_getfield(L, rIdx, "tone");
        if(lua_isstring(L, -1)) {
          size_t l = 0;
          const char* s = lua_tolstring(L, -1, &l);
          row.tone = parsePanelTone(std::string_view(s, l));
          }
        lua_pop(L, 1);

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
        lua_getfield(L, aIdx, "id");
        if(lua_isstring(L, -1)) {
          size_t l = 0;
          const char* s = lua_tolstring(L, -1, &l);
          act.id.assign(s, l);
          }
        lua_pop(L, 1);

        lua_getfield(L, aIdx, "label");
        if(lua_isstring(L, -1)) {
          size_t l = 0;
          const char* s = lua_tolstring(L, -1, &l);
          act.label.assign(s, l);
          }
        lua_pop(L, 1);

        lua_getfield(L, aIdx, "enabled");
        if(lua_isboolean(L, -1))
          act.enabled = (lua_toboolean(L, -1) != 0);
        lua_pop(L, 1);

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
  if(!hasCombatHitListener())
    return;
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
  ModEvent ev;
  ev.name = "modkit:panel_action";
  ev.payload.emplace("panel_id",  std::string(panelId));
  ev.payload.emplace("action_id", std::string(actionId));
  ev.payload.emplace("player",    int64_t(world.heroId().raw));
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
