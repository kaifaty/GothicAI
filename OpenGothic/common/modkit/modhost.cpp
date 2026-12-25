#include "modhost.h"
#include "modcontent.h"
#include "modhost_internal.h"

#include "commandline.h"
#include "savearchive.h"

#include <lua.h>
#include <lualib.h>
#include <Luau/Compiler.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>

#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

namespace modkit {

using detail::popLuaError;
using detail::pushItemProps;
using detail::pushPropValue;
using detail::readLuaItemProps;
using detail::readLuaPropValue;
using detail::runtimeFromUpvalue;

namespace {

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if(!in) {
    error = "Failed to open file: " + path.string();
    return false;
    }
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
  }

} // namespace

namespace {

inline int64_t steadyNowNs() noexcept {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
           std::chrono::steady_clock::now().time_since_epoch()).count();
  }

} // namespace

void ModHost::Watchdog::start() {
  if(worker.joinable())
    return;
  stop.store(false, std::memory_order_release);
  sleeping.store(false, std::memory_order_release);
  firing.store(false, std::memory_order_release);
  activeEpoch.store(0, std::memory_order_release);
  targetL.store(nullptr, std::memory_order_release);
  deadlineNs.store(0, std::memory_order_release);
  worker = std::thread([this]() {
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
    // Stay awake for a short burst window (~20 ms) while hooks are firing so arm()/disarm()
    // execute completely lock-free without futex wakeups; sleep on wakeCv when truly idle.
    constexpr uint32_t kIdlePollsBeforeSleep = 200u;
    uint32_t idlePolls = 0;
    while(!stop.load(std::memory_order_acquire)) {
      uint64_t ep = activeEpoch.load(std::memory_order_acquire);
      if(ep == 0) {
        if(idlePolls < kIdlePollsBeforeSleep) {
          ++idlePolls;
          std::this_thread::sleep_for(std::chrono::microseconds(100));
          continue;
          }
        std::unique_lock<std::mutex> lock(wakeMtx);
        sleeping.store(true, std::memory_order_seq_cst);
        if(stop.load(std::memory_order_acquire) || activeEpoch.load(std::memory_order_seq_cst) != 0) {
          sleeping.store(false, std::memory_order_relaxed);
          idlePolls = 0;
          continue;
          }
        wakeCv.wait(lock, [this]() {
          return stop.load(std::memory_order_acquire) || activeEpoch.load(std::memory_order_acquire) != 0;
          });
        sleeping.store(false, std::memory_order_relaxed);
        idlePolls = 0;
        continue;
        }
      idlePolls = 0;
      const int64_t dl  = deadlineNs.load(std::memory_order_acquire);
      const int64_t now = steadyNowNs();
      if(dl > 0 && now >= dl) {
        firing.store(true, std::memory_order_release);
        if(activeEpoch.compare_exchange_strong(ep, 0, std::memory_order_acq_rel)) {
          if(lua_State* L = targetL.load(std::memory_order_acquire))
            lua_callbacks(L)->interrupt = &ModHost::watchdogInterrupt;
          }
        firing.store(false, std::memory_order_release);
        continue;
        }
      const int64_t remUs = (dl > now) ? std::clamp<int64_t>((dl - now) / 1000, 20, 200) : 20;
      std::this_thread::sleep_for(std::chrono::microseconds(remUs));
      }
    });
  }

void ModHost::Watchdog::shutdown() {
  stop.store(true, std::memory_order_release);
  activeEpoch.store(0, std::memory_order_release);
  deadlineNs.store(0, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(wakeMtx);
  }
  wakeCv.notify_all();
  if(worker.joinable())
    worker.join();
  }

void ModHost::Watchdog::arm(lua_State* L, uint32_t budgetUs) {
  lua_callbacks(L)->interrupt = nullptr;
  const int64_t dl = steadyNowNs() + int64_t(budgetUs) * 1000;
  targetL.store(L, std::memory_order_relaxed);
  deadlineNs.store(dl, std::memory_order_release);
  armedEpoch = ++nextEpoch;
  if(armedEpoch == 0)
    armedEpoch = ++nextEpoch;
  activeEpoch.store(armedEpoch, std::memory_order_seq_cst);
  if(sleeping.load(std::memory_order_seq_cst)) {
    std::lock_guard<std::mutex> lock(wakeMtx);
    wakeCv.notify_one();
    }
  }

void ModHost::Watchdog::disarm(lua_State* L) {
  deadlineNs.store(0, std::memory_order_relaxed);
  uint64_t expected = armedEpoch;
  if(!activeEpoch.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) {
    // The watchdog worker won the CAS for this epoch and is finishing lua_callbacks(L)->interrupt.
    while(firing.load(std::memory_order_acquire))
      std::this_thread::yield();
    }
  targetL.store(nullptr, std::memory_order_relaxed);
  lua_callbacks(L)->interrupt = nullptr;
  }

void* ModHost::boundedAlloc(void* ud, void* ptr, size_t osize, size_t nsize) {
  auto* tracker = static_cast<AllocTracker*>(ud);
  if(nsize == 0) {
    if(ptr != nullptr) {
      tracker->liveBytes = (tracker->liveBytes >= osize) ? (tracker->liveBytes - osize) : 0;
      std::free(ptr);
      }
    return nullptr;
    }
  const size_t prev = (ptr != nullptr) ? osize : 0;
  const size_t next = (tracker->liveBytes >= prev) ? (tracker->liveBytes - prev + nsize) : nsize;
  if(tracker->limitBytes > 0 && next > tracker->limitBytes)
    return nullptr;
  void* res = std::realloc(ptr, nsize);
  if(res == nullptr)
    return nullptr;
  tracker->liveBytes = next;
  if(tracker->liveBytes > tracker->peakBytes)
    tracker->peakBytes = tracker->liveBytes;
  return res;
  }

void ModHost::watchdogInterrupt(lua_State* L, int gc) {
  if(gc >= 0)
    return;
  lua_callbacks(L)->interrupt = nullptr;
  luaL_error(L, "CPU budget exceeded");
  }

ModHost::ModHost(ModHostConfig cfg) : config(cfg) {
  watchdog.start();
  }

ModHost::~ModHost() {
  for(auto& m : mods)
    closeModLua(*m);
  mods.clear();
  watchdog.shutdown();
  }

void ModHost::closeModLua(ModRuntime& mod) {
  clearModTimers(mod);
  clearModEffectsHooks(mod);
  if(mod.L != nullptr) {
    lua_close(mod.L);
    mod.L = nullptr;
    }
  mod.trampolineRef = LUA_NOREF;
  mod.behaviors.clear();
  mod.eventRefs.clear();
  mod.hookRefs.clear();
  mod.registeredPanels.clear();
  mod.registeredSettings.clear();
  mod.registeredHotkeys.clear();
  mod.registeredStatuses.clear();
  mod.alloc.liveBytes = 0;
  }

void ModHost::recordFault(ModRuntime& mod, std::string_view err) {
  ++mod.faultCount;
  ++mod.consecutiveFault;
  mod.lastError = std::string(err);
  logLines.push_back("[fault:" + mod.manifest.id + "] " + mod.lastError);
  if(config.quarantineFaultLimit > 0 && mod.consecutiveFault >= config.quarantineFaultLimit) {
    mod.enabled = false;
    logLines.push_back("[quarantine:" + mod.manifest.id + "] disabled after " +
                       std::to_string(mod.consecutiveFault) + " consecutive faults");
    rebuildFastFlags();
    }
  }

bool ModHost::invokeProtected(ModRuntime& mod, int fnRef, int nresults, uint32_t budgetUs,
                              int (*pushArgs)(lua_State*, void*),
                              void (*readResult)(lua_State*, void*, int),
                              void* userData) {
  lua_State* L = mod.L;
  if(L == nullptr || mod.trampolineRef < 0)
    return false;

  const int savedTop = lua_gettop(L);
  if(!lua_checkstack(L, 2)) {
    lua_gc(L, LUA_GCCOLLECT, 0);
    recordFault(mod, "not enough memory");
    return false;
    }

  detail::ProtectedCall call;
  call.fnRef      = fnRef;
  call.nresults   = nresults;
  call.pushArgs   = pushArgs;
  call.readResult = readResult;
  call.userData   = userData;

  lua_getref(L, mod.trampolineRef);
  lua_pushlightuserdata(L, &call);

  detail::ScopeValue<ModRuntime*> modScope(currentMod, &mod);
  int status = LUA_OK;
  {
    WatchdogGuard guard(watchdog, L, budgetUs);
    status = lua_pcall(L, 1, 0, 0);
  }

  if(status != LUA_OK) {
    const std::string err = popLuaError(L, status);
    lua_settop(L, savedTop);
    if(status == LUA_ERRMEM)
      lua_gc(L, LUA_GCCOLLECT, 0);
    recordFault(mod, err);
    return false;
    }

  lua_settop(L, savedTop);
  mod.consecutiveFault = 0;
  return true;
  }

void ModHost::bindSdkGlobals(ModRuntime& mod, lua_State* L) {
  auto pushFn = [&](lua_CFunction fn, const char* dbgName) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, dbgName, 1);
    };

  bindComponents(mod,L);

  // events.on(name, fn)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "events.on is forbidden inside a read-only synchronous hook");
    const auto name = detail::checkedText(s, 1);
    luaL_checktype(s, 2, LUA_TFUNCTION);
    lua_pushvalue(s, 2);
    const int ref = lua_ref(s, -1);
    lua_pop(s, 1);
    rt->eventRefs[std::string(name)].push_back(ref);
    if(rt->host->currentWorld != nullptr)
      rt->host->rebuildFastFlags();
    return 0;
    }, "events.on");
  lua_setfield(L, -2, "on");
  lua_setglobal(L, "events");

  // hooks.register(name, fn) or hooks.register(name, canonicalTargetId, fn)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "hooks.register is forbidden inside a read-only synchronous hook");
    rt->host->registerModHook(*rt, s);
    return 0;
    }, "hooks.register");
  lua_setfield(L, -2, "register");
  lua_setglobal(L, "hooks");

  // timers.after / timers.every / timers.cancel (backed by IndexedDeadlineHeap)
  bindTimerGlobals(mod, L);

  // state.get(key) / state.set(key, val)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto key = detail::checkedText(s, 1);
    const auto val = rt->host->state.get(rt->manifest.id, key);
    if(!val.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    pushPropValue(s, *val);
    return 1;
    }, "state.get");
  lua_setfield(L, -2, "get");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt->host->inReadOnlyHook)
      luaL_error(s, "state.set is forbidden inside a read-only synchronous hook");
    const auto key = detail::checkedText(s, 1);
    if(lua_isnil(s, 2)) {
      rt->host->state.erase(rt->manifest.id, key);
      return 0;
      }
    ItemPropValue pv;
    if(!readLuaPropValue(s, 2, pv))
      luaL_error(s, "state.set: value must be scalar (number, boolean, string)");
    rt->host->state.set(rt->manifest.id, std::string(key), std::move(pv));
    return 0;
    }, "state.set");
  lua_setfield(L, -2, "set");
  lua_setglobal(L, "state");

  // query.*
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    lua_pushnumber(s, w ? double(w->heroId().raw) : 0.0);
    return 1;
    }, "query.hero_id");
  lua_setfield(L, -2, "hero_id");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    size_t len = 0;
    const char* itemId = luaL_checklstring(s, 2, &len);
    const size_t cnt = w ? w->itemCount(ent, std::string_view(itemId, len)) : 0;
    lua_pushnumber(s, double(cnt));
    return 1;
    }, "query.item_count");
  lua_setfield(L, -2, "item_count");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    lua_pushnumber(s, w ? double(w->goldCount(ent)) : 0.0);
    return 1;
    }, "query.gold");
  lua_setfield(L, -2, "gold");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    size_t len = 0;
    const char* attr = luaL_checklstring(s, 2, &len);
    lua_pushnumber(s, w ? double(w->attribute(ent, std::string_view(attr, len))) : 0.0);
    return 1;
    }, "query.attr");
  lua_setfield(L, -2, "attr");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    const ItemUid uid{uint64_t(luaL_checknumber(s, 2))};
    if(!w) {
      lua_pushnil(s);
      return 1;
      }
    const auto p = w->itemProps(ent, uid);
    if(!p.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    pushItemProps(s, *p);
    return 1;
    }, "query.item_props");
  lua_setfield(L, -2, "item_props");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* qid = luaL_checklstring(s, 1, &len);
    const auto st = questStatusName(rt->host->state.questStatus(std::string_view(qid, len)));
    lua_pushlstring(s, st.data(), st.size());
    return 1;
    }, "query.quest_status");
  lua_setfield(L, -2, "quest_status");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* fid = luaL_checklstring(s, 1, &len);
    lua_pushnumber(s, double(rt->host->state.reputation(std::string_view(fid, len))));
    return 1;
    }, "query.reputation");
  lua_setfield(L, -2, "reputation");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* fid = luaL_checklstring(s, 1, &len);
    lua_pushboolean(s, rt->host->state.hasFact(std::string_view(fid, len)) ? 1 : 0);
    return 1;
    }, "query.has_fact");
  lua_setfield(L, -2, "has_fact");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    size_t len = 0;
    const char* sym = luaL_checklstring(s, 1, &len);
    const EntityId id = w ? w->npcBySymbol(std::string_view(sym, len)) : EntityId{};
    if(!id.valid()) {
      lua_pushnil(s);
      return 1;
      }
    lua_pushnumber(s, double(id.raw));
    return 1;
    }, "query.npc_by_symbol");
  lua_setfield(L, -2, "npc_by_symbol");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt->host->currentWorld;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    const std::string sym = w ? w->npcSymbol(ent) : std::string{};
    lua_pushlstring(s, sym.data(), sym.size());
    return 1;
    }, "query.npc_symbol");
  lua_setfield(L, -2, "npc_symbol");
  bindPhase4QueryGlobals(mod, L);
  bindV2QueryGlobals(mod, L);
  lua_setglobal(L, "query");
  bindStatusGlobals(mod, L);

  // log.info / log.warn
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto msg = detail::checkedText(s, 1);
    rt->host->logLines.push_back("[info:" + rt->manifest.id + "] " + std::string(msg));
    return 0;
    }, "log.info");
  lua_setfield(L, -2, "info");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto msg = detail::checkedText(s, 1);
    rt->host->logLines.push_back("[warn:" + rt->manifest.id + "] " + std::string(msg));
    return 0;
    }, "log.warn");
  lua_setfield(L, -2, "warn");
  lua_setglobal(L, "log");

  bindUiGlobals(mod, L);

  // world.transaction(function(tx) ... end) -> (ok, err?)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    auto* host = rt->host;
    if(host->componentFrame)
      return componentTransaction(s);
    if(host->inReadOnlyHook)
      luaL_error(s, "world.transaction is forbidden inside a read-only synchronous hook");
    luaL_checktype(s, 1, LUA_TFUNCTION);
    if(host->currentWorld == nullptr || host->activeRegistry == nullptr) {
      lua_pushboolean(s, 0);
      lua_pushstring(s, "world.transaction requires an active world context");
      return 2;
      }
    if(host->currentTx != nullptr) {
      lua_pushboolean(s, 0);
      lua_pushstring(s, "nested world.transaction is not allowed");
      return 2;
      }

    TxPlan plan(rt->manifest.id);
    host->currentTx = &plan;

    // Build tx table with methods bound to &mod.
    lua_newtable(s);
    auto bindTx = [&](lua_CFunction fn, const char* name) {
      lua_pushlightuserdata(s, rt);
      lua_pushcclosure(s, fn, name, 1);
      lua_setfield(s, -2, name);
      };

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      size_t len = 0;
      const char* item = luaL_checklstring(ls, 3, &len);
      const uint32_t cnt = uint32_t(luaL_checknumber(ls, 4));
      std::optional<float> minQ, minT;
      if(lua_isnumber(ls, 5)) minQ = float(lua_tonumber(ls, 5));
      if(lua_isnumber(ls, 6)) minT = float(lua_tonumber(ls, 6));
      tx->addConsumeItem(ent, std::string(item, len), cnt, minQ, minT);
      lua_pushboolean(ls, 1);
      return 1;
      }, "consume_item");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      size_t len = 0;
      const char* item = luaL_checklstring(ls, 3, &len);
      const uint32_t cnt = uint32_t(luaL_checknumber(ls, 4));
      std::optional<ItemInstanceProps> props;
      if(lua_istable(ls, 5)) {
        ItemInstanceProps p;
        readLuaItemProps(ls, 5, p);
        props = std::move(p);
        }
      tx->addGiveItem(ent, std::string(item, len), cnt, std::move(props));
      lua_pushboolean(ls, 1);
      return 1;
      }, "give_item");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      const ItemUid uid{uint64_t(luaL_checknumber(ls, 3))};
      ItemInstanceProps p;
      if(!readLuaItemProps(ls, 4, p))
        luaL_error(ls, "set_item_props: props table required");
      tx->addSetItemProps(ent, uid, std::move(p));
      lua_pushboolean(ls, 1);
      return 1;
      }, "set_item_props");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      const int64_t delta = int64_t(luaL_checknumber(ls, 3));
      tx->addModifyGold(ent, delta);
      lua_pushboolean(ls, 1);
      return 1;
      }, "modify_gold");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      const int32_t amount = int32_t(luaL_checknumber(ls, 3));
      tx->addXp(ent, amount);
      lua_pushboolean(ls, 1);
      return 1;
      }, "add_xp");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      size_t len = 0;
      const char* attr = luaL_checklstring(ls, 3, &len);
      const int32_t delta = int32_t(luaL_checknumber(ls, 4));
      tx->addModifyAttr(ent, std::string(attr, len), delta);
      lua_pushboolean(ls, 1);
      return 1;
      }, "modify_attr");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const auto key = detail::checkedText(ls, 2);
      ItemPropValue pv;
      if(!readLuaPropValue(ls, 3, pv))
        luaL_error(ls, "tx:set_state: value must be scalar");
      tx->addSetState(std::string(key), std::move(pv));
      return 0;
      }, "set_state");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const auto key = detail::checkedText(ls, 2);
      luaL_checktype(ls, 3, LUA_TFUNCTION);
      if(m->host->state.hasOnceKey(m->manifest.id, key) || tx->hasPendingOnceKey(key)) {
        lua_pushboolean(ls, 0);
        return 1;
        }
      tx->addOnceKey(std::string(key));
      lua_pushvalue(ls, 3);
      lua_call(ls, 0, 0);
      lua_pushboolean(ls, 1);
      return 1;
      }, "once");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const auto evName = detail::checkedText(ls, 2);
      std::map<std::string, ItemPropValue> payload;
      if(lua_istable(ls, 3))
        detail::readPropertyTable(ls, 3, payload);
      tx->addEmitEvent(std::string(evName), std::move(payload));
      return 0;
      }, "emit_event");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      tx->addToast(std::string(detail::checkedText(ls, 2)));
      return 0;
      }, "toast");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t qlen = 0;
      const char* qid = luaL_checklstring(ls, 2, &qlen);
      std::string title;
      if(lua_isstring(ls, 3))
        title.assign(detail::checkedText(ls, 3));
      QuestSection sec = QuestSection::Mission;
      if(lua_isstring(ls, 4)) {
        size_t slen = 0;
        const char* ss = lua_tolstring(ls, 4, &slen);
        if(std::string_view(ss, slen) == "note")
          sec = QuestSection::Note;
        }
      tx->addQuestStart(std::string(qid, qlen), std::move(title), sec);
      lua_pushboolean(ls, 1);
      return 1;
      }, "quest_start");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t qlen = 0;
      const char* qid   = luaL_checklstring(ls, 2, &qlen);
      tx->addQuestEntry(std::string(qid, qlen), std::string(detail::checkedText(ls, 3)));
      lua_pushboolean(ls, 1);
      return 1;
      }, "quest_entry");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t qlen = 0, slen = 0;
      const char* qid = luaL_checklstring(ls, 2, &qlen);
      const char* st  = luaL_checklstring(ls, 3, &slen);
      const auto parsed = parseQuestStatus(std::string_view(st, slen));
      if(!parsed.has_value() || *parsed == QuestStatus::None)
        luaL_error(ls, "quest_status: expected running|success|failed|obsolete");
      tx->addQuestStatus(std::string(qid, qlen), *parsed);
      lua_pushboolean(ls, 1);
      return 1;
      }, "quest_status");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t flen = 0;
      const char* fid = luaL_checklstring(ls, 2, &flen);
      const int32_t delta = int32_t(luaL_checknumber(ls, 3));
      tx->addModifyReputation(std::string(fid, flen), delta);
      lua_pushboolean(ls, 1);
      return 1;
      }, "modify_reputation");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
      size_t rlen = 0;
      const char* rname = luaL_checklstring(ls, 3, &rlen);
      tx->addSetRoutine(ent, std::string(rname, rlen));
      lua_pushboolean(ls, 1);
      return 1;
      }, "set_routine");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      ModFact fact;
      fact.factId.assign(detail::checkedText(ls, 2));
      fact.text.assign(detail::checkedText(ls, 3));
      fact.scope = "global";
      if(lua_istable(ls, 4)) {
        lua_getfield(ls, 4, "scope");
        if(lua_isstring(ls, -1))
          fact.scope.assign(detail::checkedText(ls, -1));
        lua_pop(ls, 1);
        lua_getfield(ls, 4, "subject");
        if(lua_isstring(ls, -1))
          fact.subject.assign(detail::checkedText(ls, -1));
        lua_pop(ls, 1);
        lua_getfield(ls, 4, "tags");
        if(lua_istable(ls, -1)) {
          const int n = lua_objlen(ls, -1);
          for(int i = 1; i <= n; ++i) {
            lua_rawgeti(ls, -1, i);
            if(lua_isstring(ls, -1))
              fact.tags.emplace_back(detail::checkedText(ls, -1));
            lua_pop(ls, 1);
            }
          }
        lua_pop(ls, 1);
        }
      tx->addEmitFact(std::move(fact));
      lua_pushboolean(ls, 1);
      return 1;
      }, "emit_fact");

    host->bindPhase4TxMethods(*rt, s);
    host->bindV2TxMethods(*rt, s);
    host->bindStatusTxMethods(*rt, s);

    // Invoke callback: fn(tx). Propagate errors (and roll back plan) to outer pcall!
    lua_pushvalue(s, 1);
    lua_pushvalue(s, -2);
    const int status = lua_pcall(s, 1, 0, 0);
    host->currentTx = nullptr;

    if(status != LUA_OK) {
      // Plan is discarded automatically (full rollback). Re-throw into mod fault handler!
      lua_error(s);
      }

    std::vector<ModEvent> queuedEvents;
    std::vector<ItemUid>  givenUids;
    std::string           txErr;
    auto* savedWorld = host->currentWorld;
    auto* savedMod   = host->currentMod;
    host->watchdog.disarm(s);
    TxPlan::StoryHooks storyHooks;
    storyHooks.advanceChapter = [host, savedWorld, &queuedEvents](int32_t nextCh) {
      return host->advanceStoryChapter(*savedWorld, nextCh, &queuedEvents);
      };
    const bool ok = plan.commit(*savedWorld, *host->activeRegistry, host->state,
                                queuedEvents, givenUids, txErr, storyHooks);
    if(ok) {
      const auto xpEnts = plan.xpTargets();
      for(const auto& ev : queuedEvents)
        host->emitEvent(*savedWorld, ev, 1);
      for(const auto ent : xpEnts)
        host->checkLevelUp(*savedWorld, ent);
      }
    host->currentWorld = savedWorld;
    host->currentMod   = savedMod;
    host->watchdog.arm(s, host->config.cpuBudgetUs);
    if(!ok) {
      lua_pushboolean(s, 0);
      lua_pushlstring(s, txErr.data(), txErr.size());
      return 2;
      }

    lua_pushboolean(s, 1);
    return 1;
    }, "world.transaction");
  lua_setfield(L, -2, "transaction");
  lua_setglobal(L, "world");

  lua_pushcfunction(L, &detail::protectedTrampoline, "modhost.trampoline");
  mod.trampolineRef = lua_ref(L, -1);
  lua_pop(L, 1);
  }

bool ModHost::loadFromDirectory(const std::filesystem::path& modsRoot,
                                ContentRegistry& registry,
                                std::vector<std::string>& warnings,
                                std::string& error) {
  for(auto& m : mods)
    closeModLua(*m);
  mods.clear();
  orderedManifests.clear();
  gameId.clear();
  activeGamePath.clear();
  activeAiPackRel.clear();
  activeRegistry = &registry;

  std::map<std::string, std::filesystem::path> dirByMod;
  const auto disabledIds = disabledModIdsFromEnv();
  if(!discoverMods(modsRoot, disabledIds, orderedManifests, dirByMod, error))
    return false;
  if(orderedManifests.empty())
    return true;

  return loadResolvedMods(dirByMod, registry, /*registerGothicStockBase=*/true, warnings, error);
  }

bool ModHost::loadGamePackage(const std::filesystem::path& gameDir,
                              const std::filesystem::path& extraModsRoot,
                              ContentRegistry& registry,
                              bool registerGothicStockBaseFallback,
                              std::vector<std::string>& warnings,
                              std::string& error) {
  for(auto& m : mods)
    closeModLua(*m);
  mods.clear();
  orderedManifests.clear();
  gameId.clear();
  activeGamePath.clear();
  activeAiPackRel.clear();
  activeRegistry = &registry;

  ModManifest gameManifest;
  std::filesystem::path resolvedGameDir;
  if(!resolveStandaloneGame(gameDir.string(), {}, gameManifest, resolvedGameDir, error))
    return false;

  std::map<std::string, std::filesystem::path> dirByMod;
  const auto disabledIds = disabledModIdsFromEnv();
  if(!discoverMods(extraModsRoot, disabledIds, orderedManifests, dirByMod, error,
                   /*includeGames=*/false, resolvedGameDir))
    return false;
  if(orderedManifests.empty()) {
    dirByMod[gameManifest.id] = resolvedGameDir;
    orderedManifests.push_back(gameManifest);
    }
  gameId = gameManifest.id;
  activeGamePath = resolvedGameDir;
  if(gameManifest.game && !gameManifest.game->aiPack.empty())
    activeAiPackRel = gameManifest.game->aiPack;
  return loadResolvedMods(dirByMod, registry, registerGothicStockBaseFallback, warnings, error);
  }

bool ModHost::loadStandaloneGame(const std::filesystem::path& gameDir,
                                 const std::filesystem::path& extraModsRoot,
                                 ContentRegistry& registry,
                                 std::vector<std::string>& warnings,
                                 std::string& error) {
  return loadGamePackage(gameDir, extraModsRoot, registry, /*registerGothicStockBaseFallback=*/false, warnings, error);
  }

bool ModHost::loadSinglePackage(const std::filesystem::path& pkgDir,
                                ContentRegistry& registry,
                                std::vector<std::string>& warnings,
                                std::string& error) {
  for(auto& m : mods)
    closeModLua(*m);
  mods.clear();
  orderedManifests.clear();
  gameId.clear();
  activeGamePath.clear();
  activeAiPackRel.clear();
  activeRegistry = &registry;

  std::map<std::string, std::filesystem::path> dirByMod;
  const auto disabledIds = disabledModIdsFromEnv();
  if(!discoverMods({}, disabledIds, orderedManifests, dirByMod, error,
                   /*includeGames=*/true, pkgDir))
    return false;
  if(orderedManifests.empty()) {
    error = "No mod.json found in '" + pkgDir.string() + "'";
    return false;
    }
  const bool isGame = orderedManifests.front().kind == ModKind::Game;
  if(isGame) {
    gameId = orderedManifests.front().id;
    activeGamePath = pkgDir;
    if(orderedManifests.front().game && !orderedManifests.front().game->aiPack.empty())
      activeAiPackRel = orderedManifests.front().game->aiPack;
    }
  return loadResolvedMods(dirByMod, registry, /*registerGothicStockBase=*/!isGame, warnings, error);
  }

bool ModHost::populateRegistryFromManifests(const std::vector<ModManifest>& manifests,
                                            const std::map<std::string, std::filesystem::path>& dirByMod,
                                            ContentRegistry& registry,
                                            bool registerGothicStockBase,
                                            std::vector<std::string>& warnings,
                                            std::string& error) {
  if(registerGothicStockBase)
    registry.registerStockBase();
  for(const auto& m : manifests) {
    if(m.kind == ModKind::Game && !m.id.empty()) {
      registry.setActiveGameId(m.id);
      break;
      }
    }

  // Layer 0: open assets/engine-core UI defaults before game/mod Pass 1 definitions.
  const std::string_view cliCoreDir = CommandLine::hasInstance()
      ? CommandLine::inst().engineCoreDir()
      : std::string_view{};
  if(const auto coreDir = findEngineCoreDir(cliCoreDir); !coreDir.empty()) {
    std::error_code ec;
    const auto coreManifestPath = coreDir / "mod.json";
    bool loadedCoreUi = false;
    if(std::filesystem::is_regular_file(coreManifestPath, ec)) {
      std::string mText;
      if(!readTextFile(coreManifestPath, mText, error))
        return false;
      ModManifest coreManifest;
      if(!ContentRegistry::parseManifestJson(mText, coreManifest, error))
        return false;
      if(dirByMod.find(coreManifest.id) != dirByMod.end()) {
        loadedCoreUi = true;
        } else if(!coreManifest.uiFiles.empty()) {
        for(const auto& rel : coreManifest.uiFiles) {
          std::string text;
          if(!readTextFile(coreDir / rel, text, error))
            return false;
          if(!registry.loadUiJson(coreManifest.id, text, error, /*allowOverride=*/true))
            return false;
          }
        loadedCoreUi = true;
        }
      }
    if(!loadedCoreUi) {
      const auto coreUiDir = coreDir / "ui";
      if(std::filesystem::is_directory(coreUiDir, ec)) {
        std::vector<std::filesystem::path> uiPaths;
        for(const auto& entry : std::filesystem::directory_iterator(coreUiDir, ec)) {
          if(entry.is_regular_file() && entry.path().extension() == ".json")
            uiPaths.push_back(entry.path());
          }
        std::sort(uiPaths.begin(), uiPaths.end());
        for(const auto& p : uiPaths) {
          std::string text;
          if(!readTextFile(p, text, error))
            return false;
          if(!registry.loadUiJson("engine", text, error, /*allowOverride=*/true))
            return false;
          }
        }
      }
    }

  // Data Stage Pass 1: items, recipes, quests, dialogs, factions & UI screens/themes in deterministic load order.
  for(const auto& m : manifests) {
    const auto& dir = dirByMod.at(m.id);
    for(const auto& rel : m.dataFiles) {
      std::string text;
      if(!readTextFile(dir / rel, text, error))
        return false;
      if(!registry.loadDataJson(m.id, text, error))
        return false;
      }
    if(m.game && !m.game->rulesFile.empty() &&
       std::find(m.dataFiles.begin(), m.dataFiles.end(), m.game->rulesFile) == m.dataFiles.end()) {
      std::string text;
      if(!readTextFile(dir / m.game->rulesFile, text, error))
        return false;
      if(!registry.loadDataJson(m.id, text, error))
        return false;
      }
    const bool allowUiOverride = (m.kind == ModKind::Game || m.id == "base_gothic");
    for(const auto& rel : m.uiFiles) {
      std::string text;
      if(!readTextFile(dir / rel, text, error))
        return false;
      if(!registry.loadUiJson(m.id, text, error, allowUiOverride))
        return false;
      }
    }

  // Data Stage Pass 2: patches in deterministic load order.
  for(const auto& m : manifests) {
    const auto& dir = dirByMod.at(m.id);
    for(const auto& rel : m.patchFiles) {
      std::string text;
      if(!readTextFile(dir / rel, text, error))
        return false;
      if(!registry.applyPatchesJson(m.id, text, warnings, error))
        return false;
      }
    }

  return registry.freeze(error);
  }

bool ModHost::loadResolvedMods(const std::map<std::string, std::filesystem::path>& dirByMod,
                               ContentRegistry& registry,
                               bool registerGothicStockBase,
                               std::vector<std::string>& warnings,
                               std::string& error) {
  if(!populateRegistryFromManifests(orderedManifests, dirByMod, registry,
                                    registerGothicStockBase, warnings, error))
    return false;

  // Compile & initialize per-mod sandboxed Luau states.
  for(const auto& m : orderedManifests) {
    auto rt = std::make_unique<ModRuntime>();
    rt->manifest         = m;
    rt->rootDir          = dirByMod.at(m.id);
    rt->alloc.limitBytes = config.memoryLimitBytes;
    rt->host             = this;
    state.setSchema(m.id, m.stateSchema);

    if(!loadModScripts(*rt, rt->rootDir, error)) {
      closeModLua(*rt);
      return false;
      }
    mods.push_back(std::move(rt));
    }

  rebuildFastFlags();
  return true;
  }

static bool hasAiJsonFiles(const std::filesystem::path& dir) {
  std::error_code ec;
  if(!std::filesystem::is_directory(dir, ec) || ec)
    return false;
  for(const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if(ec)
      return false;
    std::error_code fileEc;
    if(entry.is_regular_file(fileEc) && !fileEc && entry.path().extension() == ".json")
      return true;
    }
  return false;
  }

std::filesystem::path ModHost::activeAiPackDir() const {
  if(activeGamePath.empty())
    return {};
  const std::string rel = activeAiPackRel.empty() ? std::string("ai") : activeAiPackRel;
  std::filesystem::path candidate(rel);
  if(candidate.is_relative())
    candidate = activeGamePath / candidate;
  if(hasAiJsonFiles(candidate))
    return candidate.lexically_normal();
  return {};
  }

std::vector<std::filesystem::path> ModHost::aiOverlayDirs() const {
  std::vector<std::filesystem::path> out;
  for(const auto& m : mods) {
    if(!m->enabled || m->manifest.kind == ModKind::Game || m->rootDir.empty())
      continue;
    const auto aiDir = m->rootDir / "ai";
    if(hasAiJsonFiles(aiDir))
      out.push_back(aiDir);
    }
  return out;
  }

std::vector<ModStatus> ModHost::statuses() const {
  std::vector<ModStatus> out;
  out.reserve(mods.size());
  for(const auto& m : mods) {
    ModStatus s;
    s.id          = m->manifest.id;
    s.version     = m->manifest.version;
    s.stateSchema = m->manifest.stateSchema;
    s.enabled     = m->enabled;
    s.faultCount  = m->faultCount;
    s.liveBytes   = m->alloc.liveBytes;
    s.peakBytes   = m->alloc.peakBytes;
    s.lastError   = m->lastError;
    out.push_back(std::move(s));
    }
  return out;
  }

bool ModHost::setModEnabled(std::string_view modId, bool enabled) {
  for(auto& m : mods) {
    if(m->manifest.id == modId) {
      m->enabled = enabled;
      if(enabled)
        m->consecutiveFault = 0;
      rebuildFastFlags();
      return true;
      }
    }
  return false;
  }

bool ModHost::reloadScripts(std::string& report) {
  size_t reloaded = 0;
  size_t failed   = 0;
  std::ostringstream oss;

  for(auto& slot : mods) {
    std::vector<std::filesystem::path> scripts;
    std::string err;
    if(!resolveModScriptPaths(slot->rootDir, slot->manifest, scripts, err)) {
      ++failed;
      oss << slot->manifest.id << ": " << err << "\n";
      continue;
      }
    if(scripts.empty())
      continue;

    auto fresh = std::make_unique<ModRuntime>();
    fresh->manifest         = slot->manifest;
    fresh->rootDir          = slot->rootDir;
    fresh->alloc.limitBytes = config.memoryLimitBytes;
    fresh->enabled          = slot->enabled;
    fresh->faultCount       = slot->faultCount;
    fresh->host             = this;

    if(!loadModScripts(*fresh, fresh->rootDir, err)) {
      ++failed;
      oss << fresh->manifest.id << ": " << err << "\n";
      closeModLua(*fresh);
      continue;
      }

    closeModLua(*slot);
    slot = std::move(fresh);
    ++reloaded;
    }

  rebuildFastFlags();
  if(scriptsReloadedCb)
    scriptsReloadedCb();
  oss << "Reloaded " << reloaded << " mod(s), " << failed << " failed (ModState preserved)";
  report = oss.str();
  return failed == 0;
  }

bool ModHost::reloadData(ContentRegistry& registry,
                         const std::filesystem::path& modsRoot,
                         std::vector<std::string>& warnings,
                         std::string& report,
                         bool* requiresFullReload) {
  if(requiresFullReload != nullptr)
    *requiresFullReload = false;

  std::vector<ModManifest> nextManifests;
  std::map<std::string, std::filesystem::path> nextDirs;
  std::string err;
  std::string nextGameId;
  std::filesystem::path nextGamePath;
  std::string nextAiPackRel;

  const auto disabledIds = disabledModIdsFromEnv();
  if(!activeGamePath.empty()) {
    ModManifest gameManifest;
    std::filesystem::path resolvedGameDir;
    if(!resolveStandaloneGame(activeGamePath.string(), {}, gameManifest, resolvedGameDir, err)) {
      report = "Reload data failed: " + err;
      return false;
      }
    if(!discoverMods(modsRoot, disabledIds, nextManifests, nextDirs, err,
                     /*includeGames=*/false, resolvedGameDir)) {
      report = "Reload data failed: " + err;
      return false;
      }
    if(nextManifests.empty()) {
      nextDirs[gameManifest.id] = resolvedGameDir;
      nextManifests.push_back(gameManifest);
      }
    nextGameId   = gameManifest.id;
    nextGamePath = resolvedGameDir;
    if(gameManifest.game && !gameManifest.game->aiPack.empty())
      nextAiPackRel = gameManifest.game->aiPack;
    } else {
    if(!discoverMods(modsRoot, disabledIds, nextManifests, nextDirs, err)) {
      report = "Reload data failed: " + err;
      return false;
      }
    }

  ContentRegistry staged;

  if(!nextManifests.empty()) {
    if(!populateRegistryFromManifests(nextManifests, nextDirs, staged,
                                      activeGamePath.empty(), warnings, err)) {
      report = "Reload data failed: " + err;
      return false;
      }
    } else {
    if(activeGamePath.empty())
      staged.registerStockBase();
    if(!staged.freeze(err)) {
      report = "Reload data failed: " + err;
      return false;
      }
    }

  DataReloadResult reloadRes;
  if(!registry.prepareReloadPreservingRuntimeIds(staged, reloadRes)) {
    if(requiresFullReload != nullptr)
      *requiresFullReload = reloadRes.requiresFullReload;
    report = "Reload data rejected: " + reloadRes.error;
    return false;
    }

  // Reject state_schema changes on hot data reload rather than relabeling preserved state without migration.
  for(const auto& m : nextManifests) {
    if(const auto* bucket = state.bucket(m.id); bucket != nullptr && bucket->schema != m.stateSchema) {
      if(requiresFullReload != nullptr)
        *requiresFullReload = true;
      report = "Reload data rejected: mod '" + m.id + "' changed state_schema (" +
               std::to_string(bucket->schema) + " -> " + std::to_string(m.stateSchema) +
               "); run 'mod reload --full' or reload save to run migrations.";
      return false;
      }
    }

  // Preserve per-mod enabled flags & fault counts across data+script reload.
  std::unordered_map<std::string, std::pair<bool, uint32_t>> prevState;
  for(const auto& m : mods)
    prevState[m->manifest.id] = {m->enabled, m->faultCount};

  // Transactionally compile & load all next scripts against `staged` before mutating live `registry`, `mods`, or `state`.
  ContentRegistry* const prevActiveRegistry = activeRegistry;
  const ModStateStore    savedState         = state;
  activeRegistry = &staged;
  // Initialize declared schemas for newly added mods before script init writes to ModState (rolled back on failure).
  for(const auto& m : nextManifests) {
    if(state.bucket(m.id) == nullptr)
      state.setSchema(m.id, m.stateSchema);
    }

  std::vector<std::unique_ptr<ModRuntime>> nextMods;
  nextMods.reserve(nextManifests.size());
  size_t scriptReloaded = 0;
  size_t scriptFailed   = 0;
  std::ostringstream scriptErrs;

  for(const auto& m : nextManifests) {
    auto rt = std::make_unique<ModRuntime>();
    rt->manifest         = m;
    rt->rootDir          = nextDirs.at(m.id);
    rt->alloc.limitBytes = config.memoryLimitBytes;
    rt->host             = this;
    if(auto it = prevState.find(m.id); it != prevState.end()) {
      rt->enabled    = it->second.first;
      rt->faultCount = it->second.second;
      }

    std::string sErr;
    if(!loadModScripts(*rt, rt->rootDir, sErr)) {
      ++scriptFailed;
      rt->lastError = sErr;
      scriptErrs << m.id << ": " << sErr << "\n";
      closeModLua(*rt);
      } else {
      ++scriptReloaded;
      }
    nextMods.push_back(std::move(rt));
    }

  if(scriptFailed > 0) {
    for(auto& rt : nextMods)
      closeModLua(*rt);
    activeRegistry = prevActiveRegistry;
    state          = savedState;
    report = "Reload data rolled back due to " + std::to_string(scriptFailed) +
             " script error(s); live data & scripts unchanged.\n" + scriptErrs.str();
    return false;
    }

  // Commit staged registry, manifests, and Luau runtimes atomically.
  registry         = std::move(staged);
  activeRegistry   = &registry;
  orderedManifests = std::move(nextManifests);
  gameId           = std::move(nextGameId);
  activeGamePath   = std::move(nextGamePath);
  activeAiPackRel  = std::move(nextAiPackRel);

  for(auto& oldMod : mods)
    closeModLua(*oldMod);
  mods = std::move(nextMods);

  rebuildFastFlags();
  if(scriptsReloadedCb)
    scriptsReloadedCb();

  std::ostringstream oss;
  oss << "Reloaded data & scripts (" << scriptReloaded << "/" << orderedManifests.size() << " mod(s), "
      << reloadRes.preservedItems << " items / " << reloadRes.preservedNpcs
      << " npcs / " << reloadRes.preservedSpells << " spells preserved, "
      << registry.patchHistory().size() << " patch edit(s), "
      << registry.patchConflicts().size() << " conflict(s); ModState preserved)";
  if(!activeAiPackDir().empty() || !aiOverlayDirs().empty())
    oss << "\nNote: ai/*.json WorldPack changes require AI session reconnect or 'mod reload --full'.";
  report = oss.str();
  return true;
  }

void ModHost::tick(IWorldAdapter& world, uint64_t dtMs) {
  simTimeMs += dtMs;
  world.advanceWorldSim(dtMs);
  tickTimers(world);
  tickV2(world, dtMs);
  }

void ModHost::emitEvent(IWorldAdapter& world, const ModEvent& evt, uint32_t depth) {
  if(depth >= config.maxEventDepth) {
    logLines.push_back("[warn] event depth limit exceeded for '" + evt.name + "'");
    return;
    }
  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->eventRefs.find(evt.name);
    if(it == mod->eventRefs.end())
      continue;
    const auto refs = it->second;
    for(int fnRef : refs) {
      if(!mod->enabled)
        break;
      auto* payloadPtr = const_cast<std::map<std::string, ItemPropValue>*>(&evt.payload);
      invokeProtected(
        *mod, fnRef, 0, config.cpuBudgetUs,
        [](lua_State* s, void* ud) -> int {
          detail::pushPropertyTable(s, *static_cast<const std::map<std::string, ItemPropValue>*>(ud));
          return 1;
          },
        nullptr, payloadPtr);
      }
    }
  }

bool ModHost::canCraftRecipe(IWorldAdapter& world, EntityId crafter, EntityId station,
                             std::string_view recipeId, std::string& reason) {
  if(activeRegistry == nullptr) {
    reason = "ContentRegistry is not attached";
    return false;
    }
  const auto* rec = activeRegistry->findRecipe(recipeId);
  if(rec == nullptr) {
    reason = "Unknown recipe";
    return false;
    }
  if(!world.entityExists(crafter)) {
    reason = "Invalid crafter entity";
    return false;
    }
  if(!rec->requiresTool.empty() && world.itemCount(crafter, rec->requiresTool) == 0) {
    reason = "Missing tool: " + rec->requiresTool;
    return false;
    }
  for(const auto& ing : rec->ingredients) {
    const size_t have = world.itemCount(crafter, ing.itemId, ing.minQuality, ing.minTemperature);
    if(have < ing.count) {
      reason = "Need " + std::to_string(ing.count) + "x " + ing.itemId + " (have " + std::to_string(have) + ")";
      return false;
      }
    }

  // Invoke optional `recipe.can_craft` hooks.
  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  struct CanCraftCtx final {
    EntityId         crafter;
    EntityId         station;
    const RecipeDef* rec     = nullptr;
    bool             allowed = true;
    std::string      reason;
    };

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("recipe.can_craft", {rec->id, rec->stationScheme}, targets,
                      !rec->canCraftHook.empty(), rec->ownerMod);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    CanCraftCtx ctx{crafter, station, rec, true, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 2, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<CanCraftCtx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->crafter.raw));                      lua_rawsetfield(s, -2, "actor");
        lua_pushnumber(s, double(c->station.raw));                      lua_rawsetfield(s, -2, "station");
        lua_pushlstring(s, c->rec->id.data(), c->rec->id.size());       lua_rawsetfield(s, -2, "recipe_id");
        lua_pushlstring(s, c->rec->stationScheme.data(), c->rec->stationScheme.size());
        lua_rawsetfield(s, -2, "station_scheme");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<CanCraftCtx*>(ud);
        c->allowed = lua_isnil(s, baseIdx) ? true : (lua_toboolean(s, baseIdx) != 0);
        if(!c->allowed) {
          if(lua_type(s, baseIdx + 1) == LUA_TSTRING) {
            c->reason.assign(detail::checkedText(s, baseIdx + 1));
            } else {
            c->reason = "Blocked by recipe.can_craft";
            }
          }
        },
      &ctx);
    if(ok && !ctx.allowed) {
      reason = std::move(ctx.reason);
      return false;
      }
    }
  return true;
  }

CraftResult ModHost::craftRecipe(IWorldAdapter& world, EntityId crafter, EntityId station,
                                 std::string_view recipeId) {
  CraftResult res;
  if(!canCraftRecipe(world, crafter, station, recipeId, res.error))
    return res;

  const auto* rec = activeRegistry->findRecipe(recipeId);
  std::optional<ItemInstanceProps> computedProps;

  // Evaluate `recipe.compute_props` hook on the recipe owner mod (or any registered hook).
  {
    detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
    struct ComputePropsCtx final {
      EntityId          crafter;
      EntityId          station;
      const RecipeDef*  rec      = nullptr;
      bool              hasProps = false;
      ItemInstanceProps props;
      };

    std::vector<IndexedHookRef> targets;
    collectHooksForKeys("recipe.compute_props", {rec->id, rec->stationScheme}, targets,
                        true, rec->ownerMod);
    for(const auto& entry : targets) {
      if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
        continue;
      ComputePropsCtx ctx{crafter, station, rec, false, {}};
      const bool ok = invokeProtected(
        *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
        [](lua_State* s, void* ud) -> int {
          auto* c = static_cast<ComputePropsCtx*>(ud);
          lua_newtable(s);
          lua_pushnumber(s, double(c->crafter.raw));                      lua_rawsetfield(s, -2, "actor");
          lua_pushnumber(s, double(c->station.raw));                      lua_rawsetfield(s, -2, "station");
          lua_pushlstring(s, c->rec->id.data(), c->rec->id.size());       lua_rawsetfield(s, -2, "recipe_id");
          lua_pushlstring(s, c->rec->stationScheme.data(), c->rec->stationScheme.size());
          lua_rawsetfield(s, -2, "station_scheme");
          return 1;
          },
        [](lua_State* s, void* ud, int baseIdx) {
          auto* c = static_cast<ComputePropsCtx*>(ud);
          if(lua_istable(s, baseIdx)) {
            ItemInstanceProps p;
            if(readLuaItemProps(s, baseIdx, p)) {
              c->props    = std::move(p);
              c->hasProps = true;
              }
            }
          },
        &ctx);
      if(ok && ctx.hasProps)
        computedProps = std::move(ctx.props);
      }
  }

  TxPlan plan(rec->ownerMod);
  for(const auto& ing : rec->ingredients)
    plan.addConsumeItem(crafter, ing.itemId, ing.count, ing.minQuality, ing.minTemperature);

  for(const auto& out : rec->outputs) {
    std::optional<ItemInstanceProps> finalProps;
    if(const auto* arch = activeRegistry->findItem(out.itemId)) {
      if(arch->defaultProps.has_value())
        finalProps = arch->defaultProps;
      if(computedProps.has_value()) {
        if(!finalProps.has_value())
          finalProps = ItemInstanceProps{};
        if(computedProps->quality)       finalProps->quality       = computedProps->quality;
        if(computedProps->durability)    finalProps->durability    = computedProps->durability;
        if(computedProps->maxDurability) finalProps->maxDurability = computedProps->maxDurability;
        if(computedProps->temperature)   finalProps->temperature   = computedProps->temperature;
        if(computedProps->unique)        finalProps->unique        = true;
        for(const auto& [k, v] : computedProps->custom)
          finalProps->custom[k] = v;
        }
      } else {
      finalProps = computedProps;
      }
    plan.addGiveItem(crafter, out.itemId, out.count, std::move(finalProps));
    }

  std::vector<ModEvent> queued;
  if(!plan.commit(world, *activeRegistry, state, queued, res.createdUids, res.error))
    return res;

  res.ok = true;

  ModEvent crafted;
  crafted.name                  = "modkit:item_crafted";
  crafted.payload["recipe_id"]  = rec->id;
  crafted.payload["crafter"]    = int64_t(crafter.raw);
  crafted.payload["station"]    = int64_t(station.raw);
  if(!rec->outputs.empty())
    crafted.payload["output_item"] = rec->outputs.front().itemId;
  if(!res.createdUids.empty())
    crafted.payload["output_uid"]  = int64_t(res.createdUids.front().raw);
  if(computedProps.has_value()) {
    if(computedProps->quality)
      crafted.payload["quality"] = double(*computedProps->quality);
    if(computedProps->temperature)
      crafted.payload["temperature"] = double(*computedProps->temperature);
    }
  emitEvent(world, crafted, 0);
  for(const auto& ev : queued)
    emitEvent(world, ev, 0);

  return res;
  }

int32_t ModHost::evaluateTradeQuote(IWorldAdapter& world, EntityId buyer, EntityId seller,
                                    ItemUid itemUid, int32_t basePrice, bool isBuying) {
  if(!hasTradeQuoteHook() || basePrice < 0)
    return std::max<int32_t>(0, basePrice);

  const EntityId holder  = seller;
  const std::string itemId = world.canonicalItemIdOf(holder, itemUid);
  const auto props         = world.itemProps(holder, itemUid);

  int32_t currentPrice = basePrice;
  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  detail::ScopeValue<bool>           roScope(inReadOnlyHook, true);
  struct TradeQuoteCtx final {
    EntityId                                buyer;
    EntityId                                seller;
    ItemUid                                 itemUid;
    const std::string*                      itemId       = nullptr;
    int32_t                                 basePrice    = 0;
    int32_t                                 currentPrice = 0;
    bool                                    isBuying     = false;
    const std::optional<ItemInstanceProps>* props        = nullptr;
    bool                                    hasQuoted    = false;
    int32_t                                 quotedPrice  = 0;
    };

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("trade.quote", {itemId}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    TradeQuoteCtx ctx{buyer, seller, itemUid, &itemId, basePrice, currentPrice, isBuying, &props, false, 0};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<TradeQuoteCtx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->buyer.raw));                   lua_rawsetfield(s, -2, "buyer");
        lua_pushnumber(s, double(c->seller.raw));                  lua_rawsetfield(s, -2, "seller");
        lua_pushnumber(s, double(c->itemUid.raw));                 lua_rawsetfield(s, -2, "item_uid");
        lua_pushlstring(s, c->itemId->data(), c->itemId->size());  lua_rawsetfield(s, -2, "item_id");
        lua_pushnumber(s, double(c->basePrice));                   lua_rawsetfield(s, -2, "base_price");
        lua_pushnumber(s, double(c->currentPrice));                lua_rawsetfield(s, -2, "current_price");
        lua_pushboolean(s, c->isBuying ? 1 : 0);                   lua_rawsetfield(s, -2, "is_buying");
        if(c->props->has_value()) {
          pushItemProps(s, **c->props);
          lua_rawsetfield(s, -2, "props");
          }
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<TradeQuoteCtx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TNUMBER) {
          const double quoted = lua_tonumber(s, baseIdx);
          if(std::isfinite(quoted)) {
            const double clamped = std::clamp(quoted, 0.0, double(std::numeric_limits<int32_t>::max()));
            c->quotedPrice = int32_t(std::lround(clamped));
            c->hasQuoted   = true;
            }
          }
        },
      &ctx);
    if(ok && ctx.hasQuoted)
      currentPrice = ctx.quotedPrice;
    }

  return currentPrice;
  }

bool ModHost::dispatchItemUse(IWorldAdapter& world, EntityId actor, ItemUid itemUid) {
  if(mods.empty() || !itemUid.valid())
    return false;

  const std::string itemId = world.canonicalItemIdOf(actor, itemUid);
  const auto props         = world.itemProps(actor, itemUid);

  bool handled = false;
  detail::ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  struct ItemUseCtx final {
    EntityId                                actor;
    ItemUid                                 itemUid;
    const std::string*                      itemId  = nullptr;
    const std::optional<ItemInstanceProps>* props   = nullptr;
    bool                                    handled = false;
    };

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("item.use", {itemId}, targets);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    ItemUseCtx ctx{actor, itemUid, &itemId, &props, false};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<ItemUseCtx*>(ud);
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
        auto* c = static_cast<ItemUseCtx*>(ud);
        if(lua_toboolean(s, baseIdx) != 0)
          c->handled = true;
        },
      &ctx);
    if(ok && ctx.handled)
      handled = true;
    }

  return handled;
  }

bool ModHost::runMigrationIfNeeded(ModRuntime& mod, uint32_t savedSchema, std::string& error) {
  const uint32_t targetSchema = mod.manifest.stateSchema;
  if(savedSchema == 0 || savedSchema >= targetSchema) {
    state.setSchema(mod.manifest.id, targetSchema);
    return true;
    }

  const auto migPath = mod.rootDir / "scripts" / "migrations.luau";
  if(!std::filesystem::is_regular_file(migPath)) {
    state.setSchema(mod.manifest.id, targetSchema);
    return true;
    }

  std::string source;
  if(!readTextFile(migPath, source, error))
    return false;

  Luau::CompileOptions opts;
  opts.optimizationLevel = 2;
  opts.debugLevel        = 1;
  const std::string bytecode = Luau::compile(source, opts);

  AllocTracker migAlloc;
  migAlloc.limitBytes = config.memoryLimitBytes;
  lua_State* L = lua_newstate(&ModHost::boundedAlloc, &migAlloc);
  if(L == nullptr) {
    error = "Failed to allocate migration lua_State for '" + mod.manifest.id + "'";
    return false;
    }
  luaL_openlibs(L);
  lua_pushnil(L); lua_setglobal(L, "require");
  lua_pushnil(L); lua_setglobal(L, "loadstring");
  luaL_sandbox(L);
  luaL_sandboxthread(L);

  lua_pushcfunction(L, &detail::protectedTrampoline, "modhost.migrate");
  const int trampolineRef = lua_ref(L, -1);
  lua_pop(L, 1);

  const std::string chunkName = "@" + mod.manifest.id + "/scripts/migrations.luau";
  if(luau_load(L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0) != 0) {
    error = "Migration load error (" + mod.manifest.id + "): " + popLuaError(L);
    lua_close(L);
    return false;
    }

  int status = LUA_OK;
  {
    WatchdogGuard guard(watchdog, L, config.initBudgetUs);
    status = lua_pcall(L, 0, 0, 0);
  }
  if(status != LUA_OK) {
    error = "Migration chunk error (" + mod.manifest.id + "): " + popLuaError(L, status);
    lua_close(L);
    return false;
    }

  struct MigrateCtx final {
    uint32_t                                                 savedSchema    = 0;
    uint32_t                                                 targetSchema   = 0;
    const std::map<std::string, ItemPropValue, std::less<>>* input          = nullptr;
    bool                                                     missingMigrate = false;
    bool                                                     hasMigrated    = false;
    std::map<std::string, ItemPropValue, std::less<>>        migrated;
    };
  auto& bucket = state.mutableBucket(mod.manifest.id);
  MigrateCtx ctx{savedSchema, targetSchema, &bucket.values, false, false, {}};

  detail::ProtectedCall call;
  call.fnRef    = LUA_NOREF;
  call.nresults = 1;
  call.userData = &ctx;
  call.pushArgs = [](lua_State* s, void* ud) -> int {
    auto* c = static_cast<MigrateCtx*>(ud);
    lua_getglobal(s, "migrate");
    if(!lua_isfunction(s, -1)) {
      c->missingMigrate = true;
      luaL_error(s, "missing migrate");
      }
    lua_pushnumber(s, double(c->savedSchema));
    lua_pushnumber(s, double(c->targetSchema));
    detail::pushPropertyTable(s, *c->input);
    return 3;
    };
  call.readResult = [](lua_State* s, void* ud, int baseIdx) {
    auto* c = static_cast<MigrateCtx*>(ud);
    if(lua_istable(s, baseIdx)) {
      detail::readPropertyTable(s, baseIdx, c->migrated);
      c->hasMigrated = true;
      }
    };

  if(!lua_checkstack(L, 2)) {
    error = "Migration runtime error (" + mod.manifest.id + "): not enough memory";
    lua_close(L);
    return false;
    }
  lua_getref(L, trampolineRef);
  lua_pushlightuserdata(L, &call);
  {
    WatchdogGuard guard(watchdog, L, config.initBudgetUs);
    status = lua_pcall(L, 1, 0, 0);
  }
  if(status != LUA_OK) {
    if(ctx.missingMigrate)
      error = "scripts/migrations.luau for '" + mod.manifest.id + "' must define function migrate(from, to, state)";
    else
      error = "Migration runtime error (" + mod.manifest.id + "): " + popLuaError(L, status);
    lua_close(L);
    return false;
    }

  if(ctx.hasMigrated)
    bucket.values = std::move(ctx.migrated);
  bucket.schema = targetSchema;
  lua_close(L);
  return true;
  }

void ModHost::save(SaveArchive& fout) const {
  if(activeRegistry != nullptr) {
    const std::string manifest = activeRegistry->serializeManifestJson(orderedManifests, gameId);
    fout.setEntry("mods/manifest.json");
    fout.write(manifest);
    }
  state.save(fout);
  }

bool ModHost::load(SaveArchive& fin,
                   std::unordered_map<uint32_t, uint32_t>& outSaveRemap,
                   std::vector<std::string>& outMissingArchetypes,
                   std::string& error) {
  std::unordered_map<uint32_t, uint32_t> unusedNpcRemap;
  return load(fin, outSaveRemap, unusedNpcRemap, outMissingArchetypes, error);
  }

bool ModHost::load(SaveArchive& fin,
                   std::unordered_map<uint32_t, uint32_t>& outSaveRemap,
                   std::unordered_map<uint32_t, uint32_t>& outNpcSaveRemap,
                   std::vector<std::string>& outMissingArchetypes,
                   std::string& error) {
  outSaveRemap.clear();
  outNpcSaveRemap.clear();
  outMissingArchetypes.clear();
  savedNpcRemapPresent = false;

  if(activeRegistry != nullptr && fin.setEntry("mods/manifest.json")) {
    std::string manifestJson;
    try {
      fin.read(manifestJson);
      }
    catch(...) {
      // Legacy Phase 1 saves may have written raw bytes; tolerate gracefully.
      manifestJson.clear();
      }
    if(!manifestJson.empty()) {
      savedNpcRemapPresent = ContentRegistry::manifestHasNpcRegistryMap(manifestJson);
      if(!activeRegistry->buildSaveRemap(manifestJson, outSaveRemap, outNpcSaveRemap, outMissingArchetypes, error))
        return false;
      }
    }

  std::vector<std::string> ids;
  ids.reserve(mods.size());
  for(const auto& m : mods)
    ids.push_back(m->manifest.id);

  if(!state.load(fin, ids, error))
    return false;

  for(auto& m : mods) {
    const uint32_t savedSchema = state.schemaOf(m->manifest.id);
    if(savedSchema > 0 && savedSchema < m->manifest.stateSchema) {
      if(!runMigrationIfNeeded(*m, savedSchema, error))
        return false;
      } else {
      state.setSchema(m->manifest.id, m->manifest.stateSchema);
      }
    }
  return true;
  }

} // namespace modkit
