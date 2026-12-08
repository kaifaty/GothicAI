#include "modhost.h"
#include "modhost_internal.h"
#include "world/simeventbus.h"
#include "world/statuseffects.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

namespace modkit {

using detail::rawFieldNumber;
using detail::rawFieldString;
using detail::runtimeFromUpvalue;

namespace {

std::string toLowerAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
  return out;
  }

uint32_t parseSingleStatusTag(std::string_view raw) {
  const std::string tag = toLowerAscii(raw);
  if(tag == "buff")     return StatusTag::Buff;
  if(tag == "debuff")   return StatusTag::Debuff;
  if(tag == "fire")     return StatusTag::Fire;
  if(tag == "frost")    return StatusTag::Frost;
  if(tag == "poison")   return StatusTag::Poison;
  if(tag == "bleed")    return StatusTag::Bleed;
  if(tag == "wet")      return StatusTag::Wet;
  if(tag == "electric") return StatusTag::Electric;
  if(tag == "stun")     return StatusTag::Stun;
  if(tag == "slow")     return StatusTag::Slow;
  if(tag == "haste")    return StatusTag::Haste;
  if(tag == "shield")   return StatusTag::Shield;
  if(tag == "dot")      return StatusTag::DoT;
  if(tag == "hot")      return StatusTag::HoT;
  if(tag == "magic")    return StatusTag::Magic;
  if(tag == "alchemy")  return StatusTag::Alchemy;
  return StatusTag::None;
  }

uint32_t readTagMaskAt(lua_State* L, int idx) {
  const int t = lua_type(L, idx);
  if(t == LUA_TSTRING) {
    size_t len = 0;
    const char* s = lua_tolstring(L, idx, &len);
    return parseSingleStatusTag(std::string_view(s, len));
    }
  if(t == LUA_TNUMBER) {
    const double d = lua_tonumber(L, idx);
    if(std::isfinite(d) && d >= 0.0)
      return static_cast<uint32_t>(d);
    return 0u;
    }
  if(t == LUA_TTABLE) {
    const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;
    const int n = lua_objlen(L, absIdx);
    uint32_t mask = 0u;
    for(int i = 1; i <= n; ++i) {
      lua_rawgeti(L, absIdx, i);
      if(lua_type(L, -1) == LUA_TSTRING) {
        size_t len = 0;
        const char* s = lua_tolstring(L, -1, &len);
        mask |= parseSingleStatusTag(std::string_view(s, len));
        }
      lua_pop(L, 1);
      }
    return mask;
    }
  return 0u;
  }

uint32_t readFieldTagMask(lua_State* L, int tblIdx, const char* key) {
  lua_rawgetfield(L, tblIdx, key);
  const uint32_t mask = readTagMaskAt(L, -1);
  lua_pop(L, 1);
  return mask;
  }

uint8_t parseStackPolicy(std::string_view raw) {
  const std::string p = toLowerAscii(raw);
  if(p == "stack")            return static_cast<uint8_t>(StatusStackPolicy::Stack);
  if(p == "replace_strongest") return static_cast<uint8_t>(StatusStackPolicy::ReplaceStrongest);
  if(p == "independent")      return static_cast<uint8_t>(StatusStackPolicy::Independent);
  return static_cast<uint8_t>(StatusStackPolicy::Refresh);
  }

const char* applyResultName(uint8_t r) noexcept {
  switch(static_cast<StatusEffectSystem::ApplyResult>(r)) {
    case StatusEffectSystem::ApplyResult::Applied:       return "applied";
    case StatusEffectSystem::ApplyResult::Refreshed:     return "refreshed";
    case StatusEffectSystem::ApplyResult::Stacked:       return "stacked";
    case StatusEffectSystem::ApplyResult::Replaced:      return "replaced";
    case StatusEffectSystem::ApplyResult::Blocked:       return "blocked";
    case StatusEffectSystem::ApplyResult::UnknownDef:    return "unknown_def";
    case StatusEffectSystem::ApplyResult::InvalidTarget: return "invalid_target";
    }
  return "invalid_target";
  }

bool applyResultSucceeded(uint8_t r) noexcept {
  const auto res = static_cast<StatusEffectSystem::ApplyResult>(r);
  return res == StatusEffectSystem::ApplyResult::Applied ||
         res == StatusEffectSystem::ApplyResult::Refreshed ||
         res == StatusEffectSystem::ApplyResult::Stacked ||
         res == StatusEffectSystem::ApplyResult::Replaced;
  }

const char* statusChangeKindName(uint8_t k) noexcept {
  switch(static_cast<SimEventBus::StatusChangeKind>(k)) {
    case SimEventBus::StatusChangeKind::Applied:   return "applied";
    case SimEventBus::StatusChangeKind::Refreshed: return "refreshed";
    case SimEventBus::StatusChangeKind::Stacked:   return "stacked";
    case SimEventBus::StatusChangeKind::Replaced:  return "replaced";
    case SimEventBus::StatusChangeKind::Ticked:    return "ticked";
    case SimEventBus::StatusChangeKind::Expired:   return "expired";
    case SimEventBus::StatusChangeKind::Dispelled: return "dispelled";
    }
  return "applied";
  }

const char* lifecycleKindName(uint8_t k) noexcept {
  switch(static_cast<SimEventBus::LifecycleKind>(k)) {
    case SimEventBus::LifecycleKind::Spawned:     return "spawned";
    case SimEventBus::LifecycleKind::Died:        return "died";
    case SimEventBus::LifecycleKind::Unconscious: return "unconscious";
    case SimEventBus::LifecycleKind::Destroyed:   return "destroyed";
    }
  return "spawned";
  }

struct DepthGuard final {
  uint32_t& depth;
  explicit DepthGuard(uint32_t& d) noexcept : depth(d) { ++depth; }
  ~DepthGuard() noexcept { --depth; }
  };

} // namespace

void ModHost::bindStatusGlobals(ModRuntime& mod, lua_State* L) {
  auto addFn = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  lua_newtable(L);

  // status.register(spec) -> (ok: boolean, err?: string)
  addFn("register", [](lua_State* s) -> int {
    auto* rt   = runtimeFromUpvalue(s);
    auto* host = rt->host;
    if(host->inReadOnlyHook)
      luaL_error(s, "status.register is forbidden inside a read-only synchronous hook");
    luaL_checktype(s, 1, LUA_TTABLE);

    StatusSpec spec;
    if(!rawFieldString(s, 1, "id", spec.id) || spec.id.empty()) {
      lua_pushboolean(s, 0);
      lua_pushstring(s, "status.register requires a non-empty string 'id'");
      return 2;
      }

    spec.tags          = readFieldTagMask(s, 1, "tags");
    spec.dispelsTags   = readFieldTagMask(s, 1, "dispels_tags");
    spec.blockedByTags = readFieldTagMask(s, 1, "blocked_by_tags");

    std::string policy;
    if(rawFieldString(s, 1, "stack_policy", policy))
      spec.stackPolicy = parseStackPolicy(policy);

    double num = 0.0;
    if(rawFieldNumber(s, 1, "max_stacks", num)) {
      const double clamped = std::clamp(std::trunc(num), 1.0, 1000.0);
      spec.maxStacks = static_cast<uint16_t>(clamped);
      }
    if(rawFieldNumber(s, 1, "duration_ms", num) && num > 0.0)
      spec.durationMs = static_cast<uint64_t>(std::trunc(num));
    if(rawFieldNumber(s, 1, "tick_interval_ms", num) && num > 0.0)
      spec.tickIntervalMs = static_cast<uint64_t>(std::trunc(num));
    if(rawFieldNumber(s, 1, "magnitude", num) && num > 0.0)
      spec.magnitude = static_cast<float>(num);

    lua_rawgetfield(s, 1, "modifiers");
    if(lua_istable(s, -1)) {
      const int modIdx = lua_gettop(s);
      if(rawFieldNumber(s, modIdx, "damage_outgoing_scale", num))
        spec.damageOutgoingScale = static_cast<float>(num);
      if(rawFieldNumber(s, modIdx, "damage_incoming_scale", num))
        spec.damageIncomingScale = static_cast<float>(num);
      if(rawFieldNumber(s, modIdx, "move_speed_scale", num))
        spec.moveSpeedScale = static_cast<float>(num);
      if(rawFieldNumber(s, modIdx, "stamina_regen_scale", num))
        spec.staminaRegenScale = static_cast<float>(num);
      if(rawFieldNumber(s, modIdx, "armor_flat", num))
        spec.armorFlat = static_cast<int32_t>(std::trunc(num));
      if(rawFieldNumber(s, modIdx, "hp_tick_delta", num))
        spec.hpTickDelta = static_cast<int32_t>(std::trunc(num));
      if(rawFieldNumber(s, modIdx, "mana_tick_delta", num))
        spec.manaTickDelta = static_cast<int32_t>(std::trunc(num));
      }
    lua_pop(s, 1);

    // Upsert by id on this mod so hot-reload / re-register stays idempotent.
    bool updated = false;
    for(auto& existing : rt->registeredStatuses) {
      if(existing.id == spec.id) {
        existing = spec;
        updated = true;
        break;
        }
      }
    if(!updated)
      rt->registeredStatuses.push_back(spec);
    ++host->bindingsVersion;

    if(host->currentWorld != nullptr)
      host->currentWorld->registerStatusDef(spec);

    lua_pushboolean(s, 1);
    return 1;
    });

  // status.apply(entity, statusId, opts?) -> (ok: boolean, outcome: string)
  addFn("apply", [](lua_State* s) -> int {
    auto* rt   = runtimeFromUpvalue(s);
    auto* host = rt->host;
    if(host->inReadOnlyHook)
      luaL_error(s, "status.apply is forbidden inside a read-only synchronous hook");
    if(host->currentWorld == nullptr) {
      lua_pushboolean(s, 0);
      lua_pushstring(s, "no_world");
      return 2;
      }

    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    size_t idLen = 0;
    const char* idStr = luaL_checklstring(s, 2, &idLen);
    const std::string statusId(idStr, idLen);

    EntityId source{};
    uint64_t durationOverrideMs = 0;
    float    magnitudeOverride  = -1.f;
    if(lua_istable(s, 3)) {
      double num = 0.0;
      if(rawFieldNumber(s, 3, "source", num) && num > 0.0)
        source = EntityId{static_cast<uint64_t>(num)};
      if(rawFieldNumber(s, 3, "duration_ms", num) && num > 0.0)
        durationOverrideMs = static_cast<uint64_t>(std::trunc(num));
      if(rawFieldNumber(s, 3, "magnitude", num) && num > 0.0)
        magnitudeOverride = static_cast<float>(num);
      }

    auto* savedWorld = host->currentWorld;
    auto* savedMod   = host->currentMod;
    host->watchdog.disarm(s);
    const uint8_t res = savedWorld->applyStatus(target, statusId, source, durationOverrideMs, magnitudeOverride);
    host->currentWorld = savedWorld;
    host->currentMod   = savedMod;
    host->watchdog.arm(s, host->config.cpuBudgetUs);

    lua_pushboolean(s, applyResultSucceeded(res) ? 1 : 0);
    lua_pushstring(s, applyResultName(res));
    return 2;
    });

  // status.remove(entity, statusId) -> boolean
  addFn("remove", [](lua_State* s) -> int {
    auto* rt   = runtimeFromUpvalue(s);
    auto* host = rt->host;
    if(host->inReadOnlyHook)
      luaL_error(s, "status.remove is forbidden inside a read-only synchronous hook");
    if(host->currentWorld == nullptr) {
      lua_pushboolean(s, 0);
      return 1;
      }

    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    size_t idLen = 0;
    const char* idStr = luaL_checklstring(s, 2, &idLen);
    const std::string statusId(idStr, idLen);

    auto* savedWorld = host->currentWorld;
    auto* savedMod   = host->currentMod;
    host->watchdog.disarm(s);
    const bool removed = savedWorld->removeStatus(target, statusId);
    host->currentWorld = savedWorld;
    host->currentMod   = savedMod;
    host->watchdog.arm(s, host->config.cpuBudgetUs);

    lua_pushboolean(s, removed ? 1 : 0);
    return 1;
    });

  // status.dispel(entity, tags) -> integer (removed count)
  addFn("dispel", [](lua_State* s) -> int {
    auto* rt   = runtimeFromUpvalue(s);
    auto* host = rt->host;
    if(host->inReadOnlyHook)
      luaL_error(s, "status.dispel is forbidden inside a read-only synchronous hook");
    if(host->currentWorld == nullptr) {
      lua_pushnumber(s, 0.0);
      return 1;
      }

    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    const uint32_t tagMask = readTagMaskAt(s, 2);

    auto* savedWorld = host->currentWorld;
    auto* savedMod   = host->currentMod;
    host->watchdog.disarm(s);
    const size_t removed = savedWorld->dispelStatusByTag(target, tagMask);
    host->currentWorld = savedWorld;
    host->currentMod   = savedMod;
    host->watchdog.arm(s, host->config.cpuBudgetUs);

    lua_pushnumber(s, static_cast<double>(removed));
    return 1;
    });

  // status.has(entity, statusId) -> boolean (read-only)
  addFn("has", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    size_t idLen = 0;
    const char* idStr = luaL_checklstring(s, 2, &idLen);
    const bool ok = w != nullptr && w->hasStatus(target, std::string_view(idStr, idLen));
    lua_pushboolean(s, ok ? 1 : 0);
    return 1;
    });

  // status.has_tag(entity, tags) -> boolean (read-only)
  addFn("has_tag", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    const uint32_t tagMask = readTagMaskAt(s, 2);
    const bool ok = w != nullptr && w->hasStatusTag(target, tagMask);
    lua_pushboolean(s, ok ? 1 : 0);
    return 1;
    });

  // status.stacks(entity, statusId) -> integer (read-only)
  addFn("stacks", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    size_t idLen = 0;
    const char* idStr = luaL_checklstring(s, 2, &idLen);
    const uint16_t count = w != nullptr ? w->statusStacks(target, std::string_view(idStr, idLen)) : 0u;
    lua_pushnumber(s, static_cast<double>(count));
    return 1;
    });

  // status.modifiers(entity) -> table (read-only)
  addFn("modifiers", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(s, 1))};
    const StatusModSummary m = w != nullptr ? w->statusModifiers(target) : StatusModSummary{};
    lua_newtable(s);
    lua_pushnumber(s, static_cast<double>(m.damageOutgoingScale));
    lua_rawsetfield(s, -2, "damage_outgoing_scale");
    lua_pushnumber(s, static_cast<double>(m.damageIncomingScale));
    lua_rawsetfield(s, -2, "damage_incoming_scale");
    lua_pushnumber(s, static_cast<double>(m.moveSpeedScale));
    lua_rawsetfield(s, -2, "move_speed_scale");
    lua_pushnumber(s, static_cast<double>(m.staminaRegenScale));
    lua_rawsetfield(s, -2, "stamina_regen_scale");
    lua_pushnumber(s, static_cast<double>(m.armorFlat));
    lua_rawsetfield(s, -2, "armor_flat");
    return 1;
    });

  lua_setglobal(L, "status");
  }

void ModHost::syncStatusDefs(IWorldAdapter& world) const {
  if(activeRegistry != nullptr) {
    for(const auto& [id, def] : activeRegistry->statusEffects())
      world.registerStatusDef(def.spec);
    }
  for(const auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    for(const auto& spec : mod->registeredStatuses)
      world.registerStatusDef(spec);
    }
  }

// Expects the `tx` table on top of the Luau stack inside `world.transaction(...)`.
void ModHost::bindStatusTxMethods(ModRuntime& mod, lua_State* L) {
  auto addTxMethod = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  // tx:apply_status(entity, statusId, opts?)
  addTxMethod("apply_status", [](lua_State* ls) -> int {
    auto* rt = runtimeFromUpvalue(ls);
    auto* tx = rt != nullptr ? rt->host->currentTx : nullptr;
    if(tx == nullptr)
      luaL_error(ls, "transaction expired");
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(ls, 2))};
    size_t idLen = 0;
    const char* idStr = luaL_checklstring(ls, 3, &idLen);

    EntityId source{};
    uint64_t durationMs = 0;
    float    magnitude  = -1.f;
    if(lua_istable(ls, 4)) {
      double num = 0.0;
      if(rawFieldNumber(ls, 4, "source", num) && num > 0.0)
        source = EntityId{static_cast<uint64_t>(num)};
      if(rawFieldNumber(ls, 4, "duration_ms", num) && num > 0.0)
        durationMs = static_cast<uint64_t>(std::trunc(num));
      if(rawFieldNumber(ls, 4, "magnitude", num) && num > 0.0)
        magnitude = static_cast<float>(num);
      }

    tx->addApplyStatus(target, std::string(idStr, idLen), source, durationMs, magnitude);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:remove_status(entity, statusId)
  addTxMethod("remove_status", [](lua_State* ls) -> int {
    auto* rt = runtimeFromUpvalue(ls);
    auto* tx = rt != nullptr ? rt->host->currentTx : nullptr;
    if(tx == nullptr)
      luaL_error(ls, "transaction expired");
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(ls, 2))};
    size_t idLen = 0;
    const char* idStr = luaL_checklstring(ls, 3, &idLen);
    tx->addRemoveStatus(target, std::string(idStr, idLen));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:dispel_status(entity, tags)
  addTxMethod("dispel_status", [](lua_State* ls) -> int {
    auto* rt = runtimeFromUpvalue(ls);
    auto* tx = rt != nullptr ? rt->host->currentTx : nullptr;
    if(tx == nullptr)
      luaL_error(ls, "transaction expired");
    const EntityId target{static_cast<uint64_t>(luaL_checknumber(ls, 2))};
    const uint32_t tagMask = readTagMaskAt(ls, 3);
    tx->addDispelStatus(target, tagMask);
    lua_pushboolean(ls, 1);
    return 1;
    });
  }

void ModHost::bindTimerGlobals(ModRuntime& mod, lua_State* L) {
  auto addFn = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  lua_newtable(L);

  // timers.after(delay_ms, fn) -> timer_id
  addFn("after", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "timers.after is forbidden inside a read-only synchronous hook");
    const double delay = luaL_checknumber(s, 1);
    luaL_checktype(s, 2, LUA_TFUNCTION);
    const uint64_t delayMs = (std::isfinite(delay) && delay > 0.0) ? static_cast<uint64_t>(delay) : 0u;
    lua_pushvalue(s, 2);
    const int ref = lua_ref(s, -1);
    lua_pop(s, 1);
    const uint64_t id = rt->host->nextTimerId++;
    const uint64_t due = rt->host->simTimeMs + delayMs;
    const uint32_t handle = rt->timerHeap.push(due, id, id);
    rt->timerRecords.emplace(id, TimerRecord{id, 0u, handle, ref, false, false});
    lua_pushnumber(s, static_cast<double>(id));
    return 1;
    });

  // timers.every(interval_ms, fn) -> timer_id
  addFn("every", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "timers.every is forbidden inside a read-only synchronous hook");
    const double interval = luaL_checknumber(s, 1);
    luaL_checktype(s, 2, LUA_TFUNCTION);
    const uint64_t intervalMs = (std::isfinite(interval) && interval >= 1.0)
                                  ? static_cast<uint64_t>(interval)
                                  : 1u;
    lua_pushvalue(s, 2);
    const int ref = lua_ref(s, -1);
    lua_pop(s, 1);
    const uint64_t id = rt->host->nextTimerId++;
    const uint64_t due = rt->host->simTimeMs + intervalMs;
    const uint32_t handle = rt->timerHeap.push(due, id, id);
    rt->timerRecords.emplace(id, TimerRecord{id, intervalMs, handle, ref, false, false});
    lua_pushnumber(s, static_cast<double>(id));
    return 1;
    });

  // timers.cancel(timer_id) -> boolean
  addFn("cancel", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "timers.cancel is forbidden inside a read-only synchronous hook");
    const double rawId = luaL_checknumber(s, 1);
    if(!std::isfinite(rawId) || rawId < 1.0) {
      lua_pushboolean(s, 0);
      return 1;
      }
    const uint64_t id = static_cast<uint64_t>(rawId);
    auto it = rt->timerRecords.find(id);
    if(it == rt->timerRecords.end()) {
      lua_pushboolean(s, 0);
      return 1;
      }
    if(it->second.inCallback) {
      if(it->second.cancelled) {
        lua_pushboolean(s, 0);
        return 1;
        }
      it->second.cancelled = true;
      lua_pushboolean(s, 1);
      return 1;
      }
    constexpr uint32_t kInvalid = IndexedDeadlineHeap<uint64_t, uint64_t, uint64_t>::InvalidHandle;
    if(it->second.heapHandle != kInvalid)
      rt->timerHeap.erase(it->second.heapHandle);
    if(rt->L != nullptr && it->second.fnRef >= 0)
      lua_unref(rt->L, it->second.fnRef);
    rt->timerRecords.erase(it);
    lua_pushboolean(s, 1);
    return 1;
    });

  lua_setglobal(L, "timers");
  }

void ModHost::clearModTimers(ModRuntime& mod) {
  if(mod.L != nullptr) {
    for(const auto& [id, rec] : mod.timerRecords) {
      if(rec.fnRef >= 0)
        lua_unref(mod.L, rec.fnRef);
      }
    }
  mod.timerRecords.clear();
  mod.timerHeap.clear();
  }

void ModHost::tickTimers(IWorldAdapter& world) {
  constexpr uint32_t kInvalid = IndexedDeadlineHeap<uint64_t, uint64_t, uint64_t>::InvalidHandle;
  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  std::vector<uint64_t> dueIds;
  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr || mod->timerHeap.empty())
      continue;
    if(mod->timerHeap.topTime() > simTimeMs)
      continue;
    dueIds.clear();
    while(!mod->timerHeap.empty() && mod->timerHeap.topTime() <= simTimeMs) {
      const auto entry = mod->timerHeap.pop();
      if(auto it = mod->timerRecords.find(entry.payload); it != mod->timerRecords.end())
        it->second.heapHandle = kInvalid;
      dueIds.push_back(entry.payload);
      }
    for(const uint64_t id : dueIds) {
      auto it = mod->timerRecords.find(id);
      if(it == mod->timerRecords.end())
        continue;
      it->second.inCallback = true;
      const int fnRef = it->second.fnRef;
      if(mod->enabled && mod->L != nullptr)
        invokeProtected(*mod, fnRef, 0, config.cpuBudgetUs);
      it = mod->timerRecords.find(id);
      if(it == mod->timerRecords.end())
        continue;
      it->second.inCallback = false;
      if(!it->second.cancelled && it->second.intervalMs > 0u && mod->enabled && mod->L != nullptr) {
        const uint64_t nextDue = simTimeMs + it->second.intervalMs;
        it->second.heapHandle = mod->timerHeap.push(nextDue, id, id);
        } else {
        if(mod->L != nullptr && it->second.fnRef >= 0)
          lua_unref(mod->L, it->second.fnRef);
        mod->timerRecords.erase(it);
        }
      }
    }
  }

void ModHost::dispatchStatusChanged(IWorldAdapter& world, EntityId target, EntityId source,
                                    std::string_view statusId, uint32_t tagMask,
                                    uint16_t stacks, uint8_t kind, uint64_t tick) {
  if(!hasStatusChangedListener())
    return;
  if(activeEventDepth >= config.maxEventDepth) {
    logLines.push_back("[warn] event depth limit exceeded for 'status.changed'");
    return;
    }
  DepthGuard depthGuard(activeEventDepth);
  ModEvent evt;
  evt.name = "status.changed";
  evt.payload["target"]    = static_cast<int64_t>(target.raw);
  evt.payload["source"]    = static_cast<int64_t>(source.raw);
  evt.payload["status_id"] = std::string(statusId);
  evt.payload["tags"]      = static_cast<int64_t>(tagMask);
  evt.payload["stacks"]    = static_cast<int64_t>(stacks);
  evt.payload["kind"]      = std::string(statusChangeKindName(kind));
  evt.payload["tick"]      = static_cast<int64_t>(tick);
  emitEvent(world, evt, activeEventDepth - 1u);
  }

void ModHost::dispatchSimDamage(IWorldAdapter& world, EntityId victim, EntityId attacker,
                                int32_t amount, int32_t spellId,
                                bool critical, bool killed, bool unconscious, uint64_t tick) {
  if(!hasSimDamageListener())
    return;
  if(activeEventDepth >= config.maxEventDepth) {
    logLines.push_back("[warn] event depth limit exceeded for 'sim.damage'");
    return;
    }
  DepthGuard depthGuard(activeEventDepth);
  ModEvent evt;
  evt.name = "sim.damage";
  evt.payload["victim"]      = static_cast<int64_t>(victim.raw);
  evt.payload["attacker"]    = static_cast<int64_t>(attacker.raw);
  evt.payload["amount"]      = static_cast<int64_t>(amount);
  evt.payload["spell_id"]    = static_cast<int64_t>(spellId);
  evt.payload["critical"]    = critical;
  evt.payload["killed"]      = killed;
  evt.payload["unconscious"] = unconscious;
  evt.payload["tick"]        = static_cast<int64_t>(tick);
  emitEvent(world, evt, activeEventDepth - 1u);
  }

void ModHost::dispatchNpcLifecycle(IWorldAdapter& world, EntityId npc, uint8_t kind, uint64_t tick) {
  if(!hasNpcLifecycleListener())
    return;
  if(activeEventDepth >= config.maxEventDepth) {
    logLines.push_back("[warn] event depth limit exceeded for 'sim.npc_lifecycle'");
    return;
    }
  DepthGuard depthGuard(activeEventDepth);
  ModEvent evt;
  evt.name = "sim.npc_lifecycle";
  evt.payload["npc"]  = static_cast<int64_t>(npc.raw);
  evt.payload["kind"] = std::string(lifecycleKindName(kind));
  evt.payload["tick"] = static_cast<int64_t>(tick);
  emitEvent(world, evt, activeEventDepth - 1u);
  }

} // namespace modkit
