#include "modhost.h"
#include "modhost_internal.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

namespace modkit {

using detail::popLuaError;
using detail::rawFieldBool;
using detail::rawFieldNumber;
using detail::runtimeFromUpvalue;

namespace {

bool readVec3Table(lua_State* L, int idx, Vec3f& out) {
  if(!lua_istable(L, idx))
    return false;
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;
  double x = 0.0, y = 0.0, z = 0.0;
  if(rawFieldNumber(L, absIdx, "x", x) &&
     rawFieldNumber(L, absIdx, "y", y) &&
     rawFieldNumber(L, absIdx, "z", z)) {
    out = Vec3f{float(x), float(y), float(z)};
    return true;
    }
  lua_rawgeti(L, absIdx, 1);
  lua_rawgeti(L, absIdx, 2);
  lua_rawgeti(L, absIdx, 3);
  const bool okArr = lua_type(L, -3) == LUA_TNUMBER &&
                     lua_type(L, -2) == LUA_TNUMBER &&
                     lua_type(L, -1) == LUA_TNUMBER;
  bool finite = false;
  if(okArr) {
    const double ax = lua_tonumber(L, -3);
    const double ay = lua_tonumber(L, -2);
    const double az = lua_tonumber(L, -1);
    finite = std::isfinite(ax) && std::isfinite(ay) && std::isfinite(az);
    if(finite)
      out = Vec3f{float(ax), float(ay), float(az)};
    }
  lua_pop(L, 3);
  return okArr && finite;
  }

bool readVec3TableWater(lua_State* L, int idx, Vec3f& out) {
  if(!lua_istable(L, idx))
    return false;
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;
  lua_rawgetfield(L, absIdx, "x");
  lua_rawgetfield(L, absIdx, "y");
  lua_rawgetfield(L, absIdx, "z");
  const bool okObj = lua_type(L, -3) == LUA_TNUMBER &&
                     lua_type(L, -2) == LUA_TNUMBER &&
                     lua_type(L, -1) == LUA_TNUMBER;
  if(okObj) {
    out = Vec3f{float(lua_tonumber(L, -3)), float(lua_tonumber(L, -2)), float(lua_tonumber(L, -1))};
    lua_pop(L, 3);
    return true;
    }
  lua_pop(L, 3);
  lua_rawgeti(L, absIdx, 1);
  lua_rawgeti(L, absIdx, 2);
  lua_rawgeti(L, absIdx, 3);
  const bool okArr = lua_type(L, -3) == LUA_TNUMBER &&
                     lua_type(L, -2) == LUA_TNUMBER &&
                     lua_type(L, -1) == LUA_TNUMBER;
  if(okArr)
    out = Vec3f{float(lua_tonumber(L, -3)), float(lua_tonumber(L, -2)), float(lua_tonumber(L, -1))};
  lua_pop(L, 3);
  return okArr;
  }

void pushVec3Table(lua_State* L, const Vec3f& v) {
  lua_newtable(L);
  lua_pushnumber(L, double(v.x)); lua_setfield(L, -2, "x");
  lua_pushnumber(L, double(v.y)); lua_setfield(L, -2, "y");
  lua_pushnumber(L, double(v.z)); lua_setfield(L, -2, "z");
  }

const char* waterShapeName(WaterBodyShape shape) noexcept {
  switch(shape) {
    case WaterBodyShape::Box:      return "box";
    case WaterBodyShape::Cylinder: return "cylinder";
    case WaterBodyShape::Sphere:   return "sphere";
    }
  return "box";
  }

void pushWaterPortState(lua_State* L, const WaterPortState& st) {
  lua_newtable(L);
  lua_pushlstring(L, st.id.data(), st.id.size());         lua_setfield(L, -2, "id");
  lua_pushlstring(L, st.bodyId.data(), st.bodyId.size()); lua_setfield(L, -2, "body_id");
  pushVec3Table(L, st.pos);                               lua_setfield(L, -2, "pos");
  lua_pushnumber(L, double(st.radius));                   lua_setfield(L, -2, "radius");
  lua_pushnumber(L, double(st.rate));                     lua_setfield(L, -2, "rate");
  pushVec3Table(L, st.flow);                              lua_setfield(L, -2, "flow");
  lua_pushboolean(L, st.enabled ? 1 : 0);                 lua_setfield(L, -2, "enabled");
  lua_pushboolean(L, st.persistent ? 1 : 0);              lua_setfield(L, -2, "persistent");
  }

void parseWaterBodyOpts(lua_State* ls, int idx, std::optional<bool>& persistent,
                        std::optional<std::string>& world, const char* fnName) {
  const int t = lua_type(ls, idx);
  if(t == LUA_TNONE || t == LUA_TNIL)
    return;
  if(t == LUA_TBOOLEAN) {
    persistent = (lua_toboolean(ls, idx) != 0);
    return;
    }
  if(t == LUA_TTABLE) {
    lua_rawgetfield(ls, idx, "persistent");
    if(!lua_isnil(ls, -1)) {
      if(lua_type(ls, -1) != LUA_TBOOLEAN)
        luaL_error(ls, "%s: opts.persistent must be a boolean", fnName);
      persistent = (lua_toboolean(ls, -1) != 0);
      }
    lua_pop(ls, 1);

    lua_rawgetfield(ls, idx, "world");
    if(!lua_isnil(ls, -1)) {
      if(lua_type(ls, -1) != LUA_TSTRING)
        luaL_error(ls, "%s: opts.world must be a string", fnName);
      world = std::string(detail::checkedText(ls, -1));
      }
    lua_pop(ls, 1);
    return;
    }
  luaL_error(ls, "%s: opts must be a table or boolean", fnName);
  }

void parseWaterPortOpts(lua_State* ls, int idx,
                        std::optional<bool>& enabled,
                        std::optional<float>& rate,
                        std::optional<Vec3f>& flow,
                        std::optional<float>& radius,
                        std::optional<bool>& persistent,
                        std::optional<std::string>& world,
                        const char* fnName) {
  const int t = lua_type(ls, idx);
  if(t == LUA_TBOOLEAN) {
    persistent = (lua_toboolean(ls, idx) != 0);
    return;
    }
  if(t != LUA_TTABLE)
    luaL_error(ls, "%s: opts must be a table or boolean", fnName);

  lua_rawgetfield(ls, idx, "enabled");
  if(!lua_isnil(ls, -1)) {
    if(lua_type(ls, -1) != LUA_TBOOLEAN)
      luaL_error(ls, "%s: opts.enabled must be a boolean", fnName);
    enabled = (lua_toboolean(ls, -1) != 0);
    }
  lua_pop(ls, 1);

  lua_rawgetfield(ls, idx, "rate");
  if(!lua_isnil(ls, -1)) {
    if(lua_type(ls, -1) != LUA_TNUMBER)
      luaL_error(ls, "%s: opts.rate must be a number", fnName);
    rate = float(lua_tonumber(ls, -1));
    }
  lua_pop(ls, 1);

  lua_rawgetfield(ls, idx, "flow");
  if(!lua_isnil(ls, -1)) {
    Vec3f v{};
    if(!readVec3TableWater(ls, -1, v))
      luaL_error(ls, "%s: opts.flow must be a Vec3", fnName);
    flow = v;
    }
  lua_pop(ls, 1);

  lua_rawgetfield(ls, idx, "radius");
  if(!lua_isnil(ls, -1)) {
    if(lua_type(ls, -1) != LUA_TNUMBER)
      luaL_error(ls, "%s: opts.radius must be a number", fnName);
    radius = float(lua_tonumber(ls, -1));
    }
  lua_pop(ls, 1);

  lua_rawgetfield(ls, idx, "persistent");
  if(!lua_isnil(ls, -1)) {
    if(lua_type(ls, -1) != LUA_TBOOLEAN)
      luaL_error(ls, "%s: opts.persistent must be a boolean", fnName);
    persistent = (lua_toboolean(ls, -1) != 0);
    }
  lua_pop(ls, 1);

  lua_rawgetfield(ls, idx, "world");
  if(!lua_isnil(ls, -1)) {
    if(lua_type(ls, -1) != LUA_TSTRING)
      luaL_error(ls, "%s: opts.world must be a string", fnName);
    world = std::string(detail::checkedText(ls, -1));
    }
  lua_pop(ls, 1);
  }

bool pointInsideZone(const EntityPose& p, const WorldZoneDef& z) noexcept {
  const float dx = p.x - z.center.x;
  const float dy = p.y - z.center.y;
  const float dz = p.z - z.center.z;
  if(z.shape == "sphere") {
    const float r = std::max(0.f, z.radius);
    return (dx * dx + dy * dy + dz * dz) <= r * r;
    }
  return std::fabs(dx) <= std::fabs(z.halfExtents.x) &&
         std::fabs(dy) <= std::fabs(z.halfExtents.y) &&
         std::fabs(dz) <= std::fabs(z.halfExtents.z);
  }

} // namespace

// Expects the `query` table on top of the Luau stack.
void ModHost::bindV2QueryGlobals(ModRuntime& mod, lua_State* L) {
  auto addQueryFn = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  // query.entity_pos(entity) -> { x, y, z, yaw } | nil
  addQueryFn("entity_pos", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt == nullptr || rt->host->currentWorld == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const EntityId ent{uint64_t(std::max<double>(0.0, luaL_checknumber(s, 1)))};
    const auto pose = rt->host->currentWorld->entityPos(ent);
    if(!pose.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    lua_newtable(s);
    lua_pushnumber(s, double(pose->x));   lua_setfield(s, -2, "x");
    lua_pushnumber(s, double(pose->y));   lua_setfield(s, -2, "y");
    lua_pushnumber(s, double(pose->z));   lua_setfield(s, -2, "z");
    lua_pushnumber(s, double(pose->yaw)); lua_setfield(s, -2, "yaw");
    return 1;
    });

  // query.entities_in_radius(x, y, z, radius) or query.entities_in_radius(pos, radius) -> { EntityId }
  addQueryFn("entities_in_radius", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    lua_newtable(s);
    if(rt == nullptr || rt->host->currentWorld == nullptr)
      return 1;
    Vec3f center{};
    float radius = 0.f;
    if(lua_istable(s, 1)) {
      if(!readVec3Table(s, 1, center))
        return 1;
      radius = float(luaL_checknumber(s, 2));
      } else {
      center.x = float(luaL_checknumber(s, 1));
      center.y = float(luaL_checknumber(s, 2));
      center.z = float(luaL_checknumber(s, 3));
      radius   = float(luaL_checknumber(s, 4));
      }
    const auto found = rt->host->currentWorld->entitiesInRadius(center, radius);
    int idx = 1;
    for(const auto id : found) {
      lua_pushnumber(s, double(id.raw));
      lua_rawseti(s, -2, idx++);
      }
    return 1;
    });

  // query.time_of_day() -> { day, hour, minute }
  addQueryFn("time_of_day", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const TimeOfDay t = (rt != nullptr && rt->host->currentWorld != nullptr)
                          ? rt->host->currentWorld->timeOfDay()
                          : TimeOfDay{};
    lua_newtable(s);
    lua_pushinteger(s, t.day);    lua_setfield(s, -2, "day");
    lua_pushinteger(s, t.hour);   lua_setfield(s, -2, "hour");
    lua_pushinteger(s, t.minute); lua_setfield(s, -2, "minute");
    return 1;
    });

  // query.world_id() -> string
  addQueryFn("world_id", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt == nullptr || rt->host->currentWorld == nullptr) {
      lua_pushliteral(s, "");
      return 1;
      }
    const std::string_view wid = rt->host->currentWorld->worldId();
    lua_pushlstring(s, wid.data(), wid.size());
    return 1;
    });

  // query.level(entity) -> number
  addQueryFn("level", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt == nullptr || rt->host->currentWorld == nullptr) {
      lua_pushinteger(s, 1);
      return 1;
      }
    const EntityId ent{uint64_t(std::max<double>(0.0, luaL_checknumber(s, 1)))};
    lua_pushinteger(s, rt->host->currentWorld->levelOf(ent));
    return 1;
    });

  // query.rules() -> table
  addQueryFn("rules", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const RulesDef r = (rt != nullptr && rt->host->activeRegistry != nullptr)
                         ? rt->host->activeRegistry->rules()
                         : RulesDef{};
    lua_newtable(s);
    lua_pushinteger(s, r.lpPerLevel);            lua_setfield(s, -2, "lp_per_level");
    lua_pushinteger(s, r.hpPerLevel);            lua_setfield(s, -2, "hp_per_level");
    lua_pushnumber(s, double(r.tradeMultiplier));lua_setfield(s, -2, "trade_multiplier");
    lua_pushlstring(s, r.hudPreset.data(), r.hudPreset.size());
    lua_setfield(s, -2, "hud_preset");
    lua_newtable(s);
    lua_pushboolean(s, r.combat.stamina  ? 1 : 0); lua_setfield(s, -2, "stamina");
    lua_pushboolean(s, r.combat.dodge    ? 1 : 0); lua_setfield(s, -2, "dodge");
    lua_pushboolean(s, r.combat.parry    ? 1 : 0); lua_setfield(s, -2, "parry");
    lua_pushboolean(s, r.combat.posture  ? 1 : 0); lua_setfield(s, -2, "posture");
    lua_pushboolean(s, r.combat.backstab ? 1 : 0); lua_setfield(s, -2, "backstab");
    lua_pushboolean(s, r.combat.charge   ? 1 : 0); lua_setfield(s, -2, "charge");
    lua_setfield(s, -2, "combat");

    lua_newtable(s);
    lua_pushlstring(s, r.combatFormula.mode.data(), r.combatFormula.mode.size()); lua_setfield(s, -2, "mode");
    lua_pushinteger(s, r.combatFormula.minDamage);       lua_setfield(s, -2, "min_damage");
    lua_pushinteger(s, r.combatFormula.nonCritDivisor);  lua_setfield(s, -2, "non_crit_divisor");
    lua_pushnumber(s, double(r.combatFormula.rangedChanceMinDist)); lua_setfield(s, -2, "ranged_chance_min_dist");
    lua_pushnumber(s, double(r.combatFormula.rangedChanceMaxDist)); lua_setfield(s, -2, "ranged_chance_max_dist");
    lua_pushnumber(s, double(r.combatFormula.maxMagicRange));       lua_setfield(s, -2, "max_magic_range");
    lua_pushnumber(s, double(r.combatFormula.attackFinishDistance)); lua_setfield(s, -2, "attack_finish_distance");
    lua_setfield(s, -2, "combat_formula");

    lua_newtable(s);
    lua_pushlstring(s, r.progression.mode.data(), r.progression.mode.size()); lua_setfield(s, -2, "mode");
    lua_pushboolean(s, r.progression.allowLevelZero ? 1 : 0); lua_setfield(s, -2, "allow_level_zero");
    lua_pushinteger(s, r.progression.xpPerVictory);    lua_setfield(s, -2, "xp_per_victory");
    lua_pushinteger(s, r.progression.xpPerLevelStep);  lua_setfield(s, -2, "xp_per_level_step");
    lua_pushinteger(s, r.progression.lpPerLevel);      lua_setfield(s, -2, "lp_per_level");
    lua_pushinteger(s, r.progression.hpPerLevel);      lua_setfield(s, -2, "hp_per_level");
    lua_setfield(s, -2, "progression");

    lua_newtable(s);
    lua_pushnumber(s, double(r.trade.buyMultiplier));  lua_setfield(s, -2, "buy_multiplier");
    lua_pushnumber(s, double(r.trade.sellMultiplier)); lua_setfield(s, -2, "sell_multiplier");
    lua_pushlstring(s, r.trade.currencyItem.data(), r.trade.currencyItem.size()); lua_setfield(s, -2, "currency_item");
    lua_setfield(s, -2, "trade");

    // Expose the existing SDK v4 data after patches, including on reload.
    const auto& penalty = r.crime.beliarPenalty;
    lua_newtable(s);
    lua_newtable(s);
    lua_pushinteger(s, penalty.hpNum); lua_setfield(s, -2, "hp_num");
    lua_pushinteger(s, penalty.hpDen); lua_setfield(s, -2, "hp_den");
    lua_pushinteger(s, penalty.minHp); lua_setfield(s, -2, "min_hp");
    lua_pushlstring(s, penalty.vfx.data(), penalty.vfx.size()); lua_setfield(s, -2, "vfx");
    lua_setfield(s, -2, "beliar_penalty");
    lua_setfield(s, -2, "crime");
    return 1;
    });

  // query.spell(id) -> table | nil
  addQueryFn("spell", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* raw = luaL_checklstring(s, 1, &len);
    if(rt == nullptr || rt->host->activeRegistry == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto* sp = rt->host->activeRegistry->findSpell(std::string_view(raw, len));
    if(sp == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    lua_newtable(s);
    lua_pushlstring(s, sp->id.data(), sp->id.size());                 lua_setfield(s, -2, "id");
    lua_pushinteger(s, sp->runtimeId);                                lua_setfield(s, -2, "runtime_id");
    lua_pushlstring(s, sp->name.data(), sp->name.size());             lua_setfield(s, -2, "name");
    lua_pushinteger(s, sp->costMana);                                 lua_setfield(s, -2, "cost_mana");
    lua_pushinteger(s, sp->costStamina);                              lua_setfield(s, -2, "cost_stamina");
    lua_pushnumber(s, double(sp->cooldownMs));                        lua_setfield(s, -2, "cooldown_ms");
    lua_pushlstring(s, sp->targetMode.data(), sp->targetMode.size()); lua_setfield(s, -2, "target_mode");
    lua_pushinteger(s, sp->damage);                                   lua_setfield(s, -2, "damage");
    lua_pushlstring(s, sp->damageType.data(), sp->damageType.size()); lua_setfield(s, -2, "damage_type");
    lua_pushnumber(s, double(sp->range));                             lua_setfield(s, -2, "range");
    if(!sp->applyStatus.empty()) {
      lua_pushlstring(s, sp->applyStatus.data(), sp->applyStatus.size());
      lua_setfield(s, -2, "apply_status");
      }
    return 1;
    });

  // query.npc_archetype(id) -> table | nil
  addQueryFn("npc_archetype", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* raw = luaL_checklstring(s, 1, &len);
    if(rt == nullptr || rt->host->activeRegistry == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto* npc = rt->host->activeRegistry->findNpc(std::string_view(raw, len));
    if(npc == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    lua_newtable(s);
    lua_pushlstring(s, npc->id.data(), npc->id.size());           lua_setfield(s, -2, "id");
    lua_pushlstring(s, npc->name.data(), npc->name.size());       lua_setfield(s, -2, "name");
    lua_pushinteger(s, npc->level);                               lua_setfield(s, -2, "level");
    lua_pushnumber(s, double(npc->guild));                        lua_setfield(s, -2, "guild");
    lua_pushlstring(s, npc->faction.data(), npc->faction.size()); lua_setfield(s, -2, "faction");
    lua_pushboolean(s, npc->isMonster ? 1 : 0);                   lua_setfield(s, -2, "is_monster");
    lua_pushboolean(s, npc->isBoss ? 1 : 0);                      lua_setfield(s, -2, "is_boss");
    return 1;
    });

  // query.water_at(pos | x, y, z) -> WaterSample
  addQueryFn("water_at", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    Vec3f pos{};
    if(lua_istable(s, 1)) {
      if(!readVec3Table(s, 1, pos))
        luaL_error(s, "query.water_at expects Vec3 {x,y,z} or (x, y, z)");
      } else {
      const double x = luaL_checknumber(s, 1);
      const double y = luaL_checknumber(s, 2);
      const double z = luaL_checknumber(s, 3);
      if(!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
        luaL_error(s, "query.water_at expects finite coordinates");
      pos = Vec3f{float(x), float(y), float(z)};
      }
    const WaterQuerySample sample = (rt != nullptr && rt->host->currentWorld != nullptr)
                                      ? rt->host->currentWorld->waterAt(pos.x, pos.y, pos.z)
                                      : WaterQuerySample{};
    lua_newtable(s);
    lua_pushboolean(s, sample.submerged ? 1 : 0); lua_setfield(s, -2, "submerged");
    if(sample.hasSurfaceY) {
      lua_pushnumber(s, double(sample.surfaceY));
      lua_setfield(s, -2, "surface_y");
      }
    lua_pushnumber(s, double(sample.depth));     lua_setfield(s, -2, "depth");
    pushVec3Table(s, sample.flow);                lua_setfield(s, -2, "flow");
    lua_pushnumber(s, double(sample.viscosity)); lua_setfield(s, -2, "viscosity");
    if(!sample.bodyId.empty()) {
      lua_pushlstring(s, sample.bodyId.data(), sample.bodyId.size());
      lua_setfield(s, -2, "body_id");
      }
    return 1;
    });

  // query.water_body(body_id) -> WaterBodyState?
  addQueryFn("water_body", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto bodyId = detail::checkedText(s, 1);
    if(rt == nullptr || rt->host->currentWorld == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto st = rt->host->currentWorld->waterBody(bodyId);
    if(!st.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    lua_newtable(s);
    lua_pushlstring(s, st->id.data(), st->id.size()); lua_setfield(s, -2, "id");
    const char* shape = waterShapeName(st->shape);
    lua_pushstring(s, shape);                         lua_setfield(s, -2, "shape");
    lua_pushnumber(s, double(st->level));             lua_setfield(s, -2, "level");
    lua_pushnumber(s, double(st->defaultLevel));      lua_setfield(s, -2, "default_level");
    lua_pushnumber(s, double(st->minLevel));          lua_setfield(s, -2, "min_level");
    lua_pushnumber(s, double(st->maxLevel));          lua_setfield(s, -2, "max_level");
    lua_pushnumber(s, double(st->viscosity));         lua_setfield(s, -2, "viscosity");
    lua_pushnumber(s, double(st->recoveryRate));      lua_setfield(s, -2, "recovery_rate");
    pushVec3Table(s, st->flow);                       lua_setfield(s, -2, "flow");
    lua_pushboolean(s, st->persistent ? 1 : 0);       lua_setfield(s, -2, "persistent");
    return 1;
    });

  // query.water_source(source_id) -> WaterPortState?
  addQueryFn("water_source", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto sourceId = detail::checkedText(s, 1);
    if(rt == nullptr || rt->host->currentWorld == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto st = rt->host->currentWorld->waterSource(sourceId);
    if(!st.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    pushWaterPortState(s, *st);
    return 1;
    });

  // query.water_sink(sink_id) -> WaterPortState?
  addQueryFn("water_sink", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto sinkId = detail::checkedText(s, 1);
    if(rt == nullptr || rt->host->currentWorld == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto st = rt->host->currentWorld->waterSink(sinkId);
    if(!st.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    pushWaterPortState(s, *st);
    return 1;
    });

  bindEffectsQueryGlobals(mod, L);
  bindEffectsGlobals(mod, L);
  bindStoryQueryGlobals(mod, L);
  }

// Expects the `tx` table on top of the Luau stack inside `world.transaction(...)`.
void ModHost::bindV2TxMethods(ModRuntime& mod, lua_State* L) {
  auto addTxMethod = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  // tx:spawn_npc(archetype_id, pos_or_waypoint)
  addTxMethod("spawn_npc", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    size_t alen = 0;
    const char* arch = luaL_checklstring(ls, 2, &alen);
    std::optional<Vec3f> pos;
    std::string wp;
    if(lua_isstring(ls, 3)) {
      size_t wlen = 0;
      const char* w = lua_tolstring(ls, 3, &wlen);
      wp.assign(w, wlen);
      } else if(lua_istable(ls, 3)) {
      Vec3f v{};
      if(!readVec3Table(ls, 3, v))
        luaL_error(ls, "spawn_npc expects position {x,y,z} or waypoint string");
      pos = v;
      } else {
      luaL_error(ls, "spawn_npc expects position {x,y,z} or waypoint string");
      }
    r->host->currentTx->addSpawnNpc(std::string(arch, alen), pos, std::move(wp));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:despawn_npc(entity_id)
  addTxMethod("despawn_npc", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(std::max<double>(0.0, luaL_checknumber(ls, 2)))};
    r->host->currentTx->addDespawnNpc(ent);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:spawn_item(item_id, pos, count?)
  addTxMethod("spawn_item", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    size_t ilen = 0;
    const char* item = luaL_checklstring(ls, 2, &ilen);
    Vec3f pos{};
    if(!readVec3Table(ls, 3, pos))
      luaL_error(ls, "spawn_item expects position {x,y,z}");
    const uint32_t cnt = lua_isnumber(ls, 4) ? uint32_t(std::max<double>(1.0, lua_tonumber(ls, 4))) : 1u;
    r->host->currentTx->addSpawnItem(std::string(item, ilen), pos, cnt);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:teleport(entity_id, pos_or_waypoint, yaw?)
  addTxMethod("teleport", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(std::max<double>(0.0, luaL_checknumber(ls, 2)))};
    std::optional<Vec3f> pos;
    std::string wp;
    if(lua_isstring(ls, 3)) {
      size_t wlen = 0;
      const char* w = lua_tolstring(ls, 3, &wlen);
      wp.assign(w, wlen);
      } else if(lua_istable(ls, 3)) {
      Vec3f v{};
      if(!readVec3Table(ls, 3, v))
        luaL_error(ls, "teleport expects position {x,y,z} or waypoint string");
      pos = v;
      } else {
      luaL_error(ls, "teleport expects position {x,y,z} or waypoint string");
      }
    std::optional<float> yaw;
    if(lua_isnumber(ls, 4))
      yaw = float(lua_tonumber(ls, 4));
    r->host->currentTx->addTeleport(ent, pos, std::move(wp), yaw);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_time(hour, minute)
  addTxMethod("set_time", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const int32_t h = int32_t(luaL_checkinteger(ls, 2));
    const int32_t m = lua_isnumber(ls, 3) ? int32_t(lua_tointeger(ls, 3)) : 0;
    r->host->currentTx->addSetTime(h, m);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_weather(weather)
  addTxMethod("set_weather", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    size_t len = 0;
    const char* w = luaL_checklstring(ls, 2, &len);
    r->host->currentTx->addSetWeather(std::string(w, len));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_camera_mode(mode)
  addTxMethod("set_camera_mode", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    size_t len = 0;
    const char* m = luaL_checklstring(ls, 2, &len);
    r->host->currentTx->addSetCameraMode(std::string(m, len));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:play_sound(sound_name, pos?)
  addTxMethod("play_sound", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    size_t len = 0;
    const char* s = luaL_checklstring(ls, 2, &len);
    std::optional<Vec3f> pos;
    if(lua_istable(ls, 3)) {
      Vec3f v{};
      if(readVec3Table(ls, 3, v))
        pos = v;
      }
    r->host->currentTx->addPlaySound(std::string(s, len), pos);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_water_level(body_id, level, opts?)
  addTxMethod("set_water_level", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr || r->host->inReadOnlyHook)
      luaL_error(ls, "tx expired");
    const auto bodyId = detail::checkedText(ls, 2);
    const double level = luaL_checknumber(ls, 3);
    std::optional<bool> persistent;
    std::optional<std::string> world;
    parseWaterBodyOpts(ls, 4, persistent, world, "set_water_level");
    r->host->currentTx->addSetWaterLevel(std::string(bodyId), float(level), persistent, std::move(world));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_water_flow(body_id, flow, opts?)
  addTxMethod("set_water_flow", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr || r->host->inReadOnlyHook)
      luaL_error(ls, "tx expired");
    const auto bodyId = detail::checkedText(ls, 2);
    Vec3f flow{};
    if(!readVec3TableWater(ls, 3, flow))
      luaL_error(ls, "set_water_flow expects flow {x,y,z}");
    std::optional<bool> persistent;
    std::optional<std::string> world;
    parseWaterBodyOpts(ls, 4, persistent, world, "set_water_flow");
    r->host->currentTx->addSetWaterFlow(std::string(bodyId), flow, persistent, std::move(world));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_water_viscosity(body_id, viscosity, opts?)
  addTxMethod("set_water_viscosity", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr || r->host->inReadOnlyHook)
      luaL_error(ls, "tx expired");
    const auto bodyId = detail::checkedText(ls, 2);
    const double viscosity = luaL_checknumber(ls, 3);
    std::optional<bool> persistent;
    std::optional<std::string> world;
    parseWaterBodyOpts(ls, 4, persistent, world, "set_water_viscosity");
    r->host->currentTx->addSetWaterViscosity(std::string(bodyId), float(viscosity), persistent, std::move(world));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_water_source(source_id, opts)
  addTxMethod("set_water_source", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr || r->host->inReadOnlyHook)
      luaL_error(ls, "tx expired");
    const auto sourceId = detail::checkedText(ls, 2);
    std::optional<bool> enabled;
    std::optional<float> rate;
    std::optional<Vec3f> flow;
    std::optional<float> radius;
    std::optional<bool> persistent;
    std::optional<std::string> world;
    parseWaterPortOpts(ls, 3, enabled, rate, flow, radius, persistent, world, "set_water_source");
    r->host->currentTx->addSetWaterSource(std::string(sourceId), enabled, rate, flow, radius, persistent, std::move(world));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:set_water_sink(sink_id, opts)
  addTxMethod("set_water_sink", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr || r->host->inReadOnlyHook)
      luaL_error(ls, "tx expired");
    const auto sinkId = detail::checkedText(ls, 2);
    std::optional<bool> enabled;
    std::optional<float> rate;
    std::optional<Vec3f> flow;
    std::optional<float> radius;
    std::optional<bool> persistent;
    std::optional<std::string> world;
    parseWaterPortOpts(ls, 3, enabled, rate, flow, radius, persistent, world, "set_water_sink");
    r->host->currentTx->addSetWaterSink(std::string(sinkId), enabled, rate, flow, radius, persistent, std::move(world));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:reset_water_body(body_id, world?)
  addTxMethod("reset_water_body", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr || r->host->inReadOnlyHook)
      luaL_error(ls, "tx expired");
    const auto bodyId = detail::checkedText(ls, 2);
    std::optional<std::string> world;
    const int wt = lua_type(ls, 3);
    if(wt != LUA_TNONE && wt != LUA_TNIL) {
      if(wt != LUA_TSTRING)
        luaL_error(ls, "reset_water_body: world must be a string");
      world = std::string(detail::checkedText(ls, 3));
      }
    r->host->currentTx->addResetWaterBody(std::string(bodyId), std::move(world));
    lua_pushboolean(ls, 1);
    return 1;
    });

  bindEffectsTxMethods(mod, L);
  bindStoryTxMethods(mod, L);
  }

void ModHost::invalidateZoneCache() noexcept {
  ++zoneCacheEpoch;
  cachedZoneRegistry      = nullptr;
  cachedZoneWorldCount    = 0;
  cachedZoneWorldRevision = 0;
  cachedZoneWorldId.clear();
  cachedZoneWorldDef      = nullptr;
  cachedZoneInside.clear();
  cachedZoneDuplicateIds  = false;
  }

void ModHost::tickV2(IWorldAdapter& world, uint64_t dtMs) {
  if((fastFlags & FlagTickListener) != 0u) {
    ModEvent ev;
    ev.name = "modkit:tick";
    ev.payload.emplace("dt_ms",       int64_t(dtMs));
    ev.payload.emplace("sim_time_ms", int64_t(simTimeMs));
    emitEvent(world, ev, 0);
    }

  if(activeRegistry == nullptr || activeRegistry->worldCount() == 0)
    return;
  const std::string_view wid = world.worldId();
  const size_t   worldCount  = activeRegistry->worldCount();
  const uint64_t worldRev    = activeRegistry->worldRevision();
  if(cachedZoneRegistry != activeRegistry ||
     cachedZoneWorldCount != worldCount ||
     cachedZoneWorldRevision != worldRev ||
     cachedZoneWorldId != wid) {
    ++zoneCacheEpoch;
    cachedZoneRegistry      = activeRegistry;
    cachedZoneWorldCount    = worldCount;
    cachedZoneWorldRevision = worldRev;
    cachedZoneWorldId.assign(wid);
    cachedZoneWorldDef      = activeRegistry->findWorldByFile(wid);
    cachedZoneInside.clear();
    cachedZoneDuplicateIds  = false;
    if(cachedZoneWorldDef != nullptr && !cachedZoneWorldDef->zones.empty()) {
      const size_t n = cachedZoneWorldDef->zones.size();
      cachedZoneInside.resize(n, uint8_t{0});
      std::unordered_set<std::string_view> seenIds;
      if(n > 1)
        seenIds.reserve(n);
      for(size_t i = 0; i < n; ++i) {
        const auto& zid = cachedZoneWorldDef->zones[i].id;
        cachedZoneInside[i] = activeHeroZones.count(zid) != 0 ? uint8_t{1} : uint8_t{0};
        if(n > 1 && !seenIds.insert(zid).second)
          cachedZoneDuplicateIds = true;
        }
      }
    }

  const auto* wdef = cachedZoneWorldDef;
  if(wdef == nullptr || wdef->zones.empty())
    return;
  const EntityId hero = world.heroId();
  const auto pose = world.entityPos(hero);
  if(!pose.has_value())
    return;

  const uint64_t epoch = zoneCacheEpoch;
  const size_t n = wdef->zones.size();
  auto isZoneCacheValid = [&]() noexcept -> bool {
    return zoneCacheEpoch == epoch &&
           activeRegistry != nullptr &&
           cachedZoneRegistry == activeRegistry &&
           activeRegistry->worldCount() == worldCount &&
           activeRegistry->worldRevision() == worldRev &&
           cachedZoneWorldDef == wdef &&
           cachedZoneInside.size() == n;
    };

  for(size_t i = 0; i < n; ++i) {
    const auto& zone  = wdef->zones[i];
    const bool inside = pointInsideZone(*pose, zone);
    const bool wasIn  = cachedZoneDuplicateIds
                            ? (activeHeroZones.count(zone.id) != 0)
                            : (cachedZoneInside[i] != uint8_t{0});
    if(inside && !wasIn) {
      const std::string zoneId       = zone.id;
      const std::string zoneName     = zone.name;
      const std::string applyStatus  = zone.applyStatus;
      const std::string onEnterEvent = zone.onEnterEvent;
      const std::string worldIdCopy  = cachedZoneWorldId;
      activeHeroZones.insert(zoneId);
      if(!cachedZoneDuplicateIds)
        cachedZoneInside[i] = uint8_t{1};
      if(!applyStatus.empty()) {
        world.applyStatus(hero, applyStatus);
        if(!isZoneCacheValid())
          return;
        }
      ModEvent ev;
      ev.name = "modkit:zone_enter";
      ev.payload.emplace("zone_id",   zoneId);
      ev.payload.emplace("zone_name", zoneName);
      ev.payload.emplace("entity",    int64_t(hero.raw));
      ev.payload.emplace("world_id",  worldIdCopy);
      emitEvent(world, ev, 0);
      if(!isZoneCacheValid())
        return;
      if(!onEnterEvent.empty()) {
        ModEvent custom = ev;
        custom.name = onEnterEvent;
        emitEvent(world, custom, 0);
        if(!isZoneCacheValid())
          return;
        }
      }
    else if(!inside && wasIn) {
      const std::string zoneId       = zone.id;
      const std::string zoneName     = zone.name;
      const std::string applyStatus  = zone.applyStatus;
      const bool        removeOnExit = zone.removeStatusOnExit;
      const std::string onExitEvent  = zone.onExitEvent;
      const std::string worldIdCopy  = cachedZoneWorldId;
      activeHeroZones.erase(zoneId);
      if(!cachedZoneDuplicateIds)
        cachedZoneInside[i] = uint8_t{0};
      if(!applyStatus.empty() && removeOnExit) {
        world.removeStatus(hero, applyStatus);
        if(!isZoneCacheValid())
          return;
        }
      ModEvent ev;
      ev.name = "modkit:zone_exit";
      ev.payload.emplace("zone_id",   zoneId);
      ev.payload.emplace("zone_name", zoneName);
      ev.payload.emplace("entity",    int64_t(hero.raw));
      ev.payload.emplace("world_id",  worldIdCopy);
      emitEvent(world, ev, 0);
      if(!isZoneCacheValid())
        return;
      if(!onExitEvent.empty()) {
        ModEvent custom = ev;
        custom.name = onExitEvent;
        emitEvent(world, custom, 0);
        if(!isZoneCacheValid())
          return;
        }
      }
    }
  }

void ModHost::dispatchWorldLoaded(IWorldAdapter& world) {
  activeHeroZones.clear();
  invalidateZoneCache();
  ModEvent ev;
  ev.name = "modkit:world_loaded";
  ev.payload.emplace("world_id", std::string(world.worldId()));
  ev.payload.emplace("game_id",  gameId);
  emitEvent(world, ev, 0);
  }

size_t ModHost::populateWorldSpawns(IWorldAdapter& world) {
  if(activeRegistry == nullptr)
    return 0;
  const auto* wdef = activeRegistry->findWorldByFile(world.worldId());
  if(wdef == nullptr)
    return 0;
  size_t count = 0;
  for(const auto& sp : wdef->spawns) {
    for(uint32_t i = 0; i < sp.count; ++i) {
      if(world.spawnNpc(sp.npcId, sp.pos, sp.waypoint).valid())
        ++count;
      }
    }
  return count;
  }

void ModHost::dispatchNpcDeath(IWorldAdapter& world, EntityId victim, std::string_view victimSymbol,
                               EntityId killer, std::string_view killerSymbol) {
  ModEvent ev;
  ev.name = "modkit:npc_death";
  ev.payload.emplace("victim",        int64_t(victim.raw));
  ev.payload.emplace("victim_symbol", std::string(victimSymbol));
  ev.payload.emplace("killer",        int64_t(killer.raw));
  ev.payload.emplace("killer_symbol", std::string(killerSymbol));
  emitEvent(world, ev, 0);
  }

void ModHost::dispatchInteract(IWorldAdapter& world, EntityId actor, std::string_view mobId,
                               std::string_view scheme, bool locked) {
  ModEvent ev;
  ev.name = "modkit:interact";
  ev.payload.emplace("actor",  int64_t(actor.raw));
  ev.payload.emplace("mob_id", std::string(mobId));
  ev.payload.emplace("scheme", std::string(scheme));
  ev.payload.emplace("locked", locked);
  emitEvent(world, ev, 0);

  if(activeRegistry != nullptr && !mobId.empty()) {
    if(const auto* mdef = activeRegistry->findMob(mobId); mdef != nullptr && !mdef->onUseEvent.empty()) {
      ModEvent custom = ev;
      custom.name = mdef->onUseEvent;
      emitEvent(world, custom, 0);
      }
    }
  }

void ModHost::checkLevelUp(IWorldAdapter& world, EntityId entity) {
  if(activeRegistry == nullptr || !entity.valid() || !world.entityExists(entity))
    return;
  const RulesDef& rules = activeRegistry->rules();
  const int32_t totalXp = world.attribute(entity, "xp");
  const bool g2Prog = rules.progression.allowLevelZero || rules.progression.mode == "gothic2";
  int32_t curLevel = g2Prog ? std::max<int32_t>(0, world.levelOf(entity))
                            : std::max<int32_t>(1, world.levelOf(entity));

  for(int guard = 0; guard < 10; ++guard) {
    const int32_t needed = rules.xpRequiredForLevel(curLevel + 1);
    if(totalXp < needed)
      break;
    const int32_t oldLevel = curLevel;
    const int32_t newLevel = curLevel + 1;
    LevelUpHookInput in;
    in.entity   = entity;
    in.oldLevel = oldLevel;
    in.newLevel = newLevel;
    in.totalXp  = totalXp;
    in.lpGained = g2Prog ? rules.progression.lpPerLevel : rules.lpPerLevel;
    in.hpGained = g2Prog ? rules.progression.hpPerLevel : rules.hpPerLevel;
    const auto hookRes = evaluateLevelUp(world, in);
    world.setLevel(entity, newLevel, hookRes.lpGained, hookRes.hpGained);
    curLevel = newLevel;

    ModEvent ev;
    ev.name = "modkit:level_up";
    ev.payload.emplace("entity",    int64_t(entity.raw));
    ev.payload.emplace("old_level", int64_t(oldLevel));
    ev.payload.emplace("new_level", int64_t(newLevel));
    ev.payload.emplace("lp_gained", int64_t(hookRes.lpGained));
    ev.payload.emplace("hp_gained", int64_t(hookRes.hpGained));
    emitEvent(world, ev, 0);
    }
  }

CombatFormulaResult ModHost::evaluateCombatFormula(IWorldAdapter& world, const CombatFormulaInput& in) {
  CombatFormulaResult res;
  res.damage   = in.defaultDamage;
  res.critical = in.critical;
  res.handled  = false;
  if(!hasCombatFormulaHook())
    return res;

  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct CombatFormulaCtx final {
    const CombatFormulaInput* in          = nullptr;
    int32_t                   curDamage   = 0;
    bool                      curCritical = false;
    bool                      hasDamage   = false;
    int32_t                   outDamage   = 0;
    bool                      hasCritical = false;
    bool                      outCritical = false;
    };

  SmallHookList targets;
  collectHooksForKeys("combat.formula", {in.kind, in.attackerSymbol, in.victimSymbol}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    CombatFormulaCtx ctx{&in, res.damage, res.critical, false, 0, false, false};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<CombatFormulaCtx*>(ud);
        const auto& d = *c->in;
        lua_newtable(s);
        lua_pushnumber(s, double(d.attacker.raw));                           lua_rawsetfield(s, -2, "attacker");
        lua_pushlstring(s, d.attackerSymbol.data(), d.attackerSymbol.size()); lua_rawsetfield(s, -2, "attacker_symbol");
        lua_pushnumber(s, double(d.victim.raw));                             lua_rawsetfield(s, -2, "victim");
        lua_pushlstring(s, d.victimSymbol.data(), d.victimSymbol.size());     lua_rawsetfield(s, -2, "victim_symbol");
        lua_pushlstring(s, d.kind.data(), d.kind.size());                     lua_rawsetfield(s, -2, "kind");
        lua_pushinteger(s, d.attackerStrength);                               lua_rawsetfield(s, -2, "attacker_str");
        lua_pushinteger(s, d.attackerDexterity);                              lua_rawsetfield(s, -2, "attacker_dex");
        lua_pushinteger(s, d.weaponDamage);                                   lua_rawsetfield(s, -2, "weapon_damage");
        lua_pushinteger(s, d.victimProtection);                               lua_rawsetfield(s, -2, "victim_protection");
        lua_pushinteger(s, d.spellId);                                        lua_rawsetfield(s, -2, "spell_id");
        lua_pushinteger(s, c->curDamage);                                     lua_rawsetfield(s, -2, "damage");
        lua_pushboolean(s, c->curCritical ? 1 : 0);                           lua_rawsetfield(s, -2, "critical");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<CombatFormulaCtx*>(ud);
        auto clampNonNegInt32 = [](double v) -> int32_t {
          const double clamped = std::clamp(v, 0.0, double(std::numeric_limits<int32_t>::max()));
          return int32_t(std::lround(clamped));
          };
        if(lua_istable(s, baseIdx)) {
          double d = 0.0;
          if(rawFieldNumber(s, baseIdx, "damage", d) && std::isfinite(d)) {
            c->outDamage = clampNonNegInt32(d);
            c->hasDamage = true;
            }
          bool crit = false;
          if(rawFieldBool(s, baseIdx, "critical", crit)) {
            c->outCritical = crit;
            c->hasCritical = true;
            }
          }
        else if(lua_type(s, baseIdx) == LUA_TNUMBER) {
          const double d = lua_tonumber(s, baseIdx);
          if(std::isfinite(d)) {
            c->outDamage = clampNonNegInt32(d);
            c->hasDamage = true;
            }
          }
        },
      &ctx);
    if(ok) {
      if(ctx.hasDamage) {
        res.damage  = ctx.outDamage;
        res.handled = true;
        }
      if(ctx.hasCritical) {
        res.critical = ctx.outCritical;
        res.handled  = true;
        }
      }
    }

  return res;
  }

LevelUpHookResult ModHost::evaluateLevelUp(IWorldAdapter& world, const LevelUpHookInput& in) {
  LevelUpHookResult res;
  res.lpGained = in.lpGained;
  res.hpGained = in.hpGained;
  res.modified = false;
  if(!hasLevelUpHook())
    return res;

  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct LevelUpCtx final {
    const LevelUpHookInput* in     = nullptr;
    int32_t                 curLp  = 0;
    int32_t                 curHp  = 0;
    bool                    hasLp  = false;
    int32_t                 outLp  = 0;
    bool                    hasHp  = false;
    int32_t                 outHp  = 0;
    };

  std::string npcSym;
  if(effectsIndex.byId.find("level.up") != effectsIndex.byId.end())
    npcSym = world.npcSymbol(in.entity);

  SmallHookList targets;
  collectHooksForKeys("level.up", {npcSym}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    LevelUpCtx ctx{&in, res.lpGained, res.hpGained, false, 0, false, 0};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<LevelUpCtx*>(ud);
        const auto& d = *c->in;
        lua_newtable(s);
        lua_pushnumber(s, double(d.entity.raw)); lua_rawsetfield(s, -2, "entity");
        lua_pushinteger(s, d.oldLevel);          lua_rawsetfield(s, -2, "old_level");
        lua_pushinteger(s, d.newLevel);          lua_rawsetfield(s, -2, "new_level");
        lua_pushinteger(s, d.totalXp);           lua_rawsetfield(s, -2, "total_xp");
        lua_pushinteger(s, c->curLp);            lua_rawsetfield(s, -2, "lp_gained");
        lua_pushinteger(s, c->curHp);            lua_rawsetfield(s, -2, "hp_gained");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<LevelUpCtx*>(ud);
        if(!lua_istable(s, baseIdx))
          return;
        auto clampNonNegInt32 = [](double v) -> int32_t {
          const double clamped = std::clamp(v, 0.0, double(std::numeric_limits<int32_t>::max()));
          return int32_t(std::lround(clamped));
          };
        double lp = 0.0;
        if(rawFieldNumber(s, baseIdx, "lp_gained", lp) && std::isfinite(lp)) {
          c->outLp = clampNonNegInt32(lp);
          c->hasLp = true;
          }
        double hp = 0.0;
        if(rawFieldNumber(s, baseIdx, "hp_gained", hp) && std::isfinite(hp)) {
          c->outHp = clampNonNegInt32(hp);
          c->hasHp = true;
          }
        },
      &ctx);
    if(ok) {
      if(ctx.hasLp) {
        res.lpGained = ctx.outLp;
        res.modified = true;
        }
      if(ctx.hasHp) {
        res.hpGained = ctx.outHp;
        res.modified = true;
        }
      }
    }

  return res;
  }

} // namespace modkit
