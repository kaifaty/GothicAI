#include "modhost.h"

#include "savearchive.h"

#include <lua.h>
#include <lualib.h>
#include <Luau/Compiler.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

namespace modkit {

struct ModHost::ModRuntime final {
  ModManifest               manifest;
  std::filesystem::path     rootDir;
  AllocTracker              alloc;
  lua_State*                L                = nullptr;
  bool                      enabled          = true;
  uint32_t                  faultCount       = 0;
  uint32_t                  consecutiveFault = 0;
  std::string               lastError;
  std::map<std::string, std::vector<int>> eventRefs;
  std::map<std::string, std::vector<int>> hookRefs;
  std::vector<TimerEntry>   timers;
  ModHost*                  host             = nullptr;
  };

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

void pushPropValue(lua_State* L, const ItemPropValue& v) {
  switch(v.index()) {
    case 0:
      lua_pushnumber(L, double(std::get<int64_t>(v)));
      break;
    case 1:
      lua_pushnumber(L, std::get<double>(v));
      break;
    case 2:
      lua_pushboolean(L, std::get<bool>(v) ? 1 : 0);
      break;
    case 3: {
      const auto& s = std::get<std::string>(v);
      lua_pushlstring(L, s.data(), s.size());
      break;
      }
    }
  }

bool readLuaPropValue(lua_State* L, int idx, ItemPropValue& out) {
  const int t = lua_type(L, idx);
  if(t == LUA_TBOOLEAN) {
    out = (lua_toboolean(L, idx) != 0);
    return true;
    }
  if(t == LUA_TNUMBER) {
    const double d = lua_tonumber(L, idx);
    if(!std::isfinite(d))
      return false;
    const double truncated = std::trunc(d);
    if(truncated == d && d >= -9007199254740992.0 && d <= 9007199254740992.0)
      out = int64_t(truncated); else
      out = d;
    return true;
    }
  if(t == LUA_TSTRING) {
    size_t len = 0;
    const char* s = lua_tolstring(L, idx, &len);
    out = std::string(s, len);
    return true;
    }
  return false;
  }

void pushItemProps(lua_State* L, const ItemInstanceProps& p) {
  lua_newtable(L);
  if(p.quality.has_value()) {
    lua_pushnumber(L, double(*p.quality));
    lua_setfield(L, -2, "quality");
    }
  if(p.durability.has_value()) {
    lua_pushnumber(L, double(*p.durability));
    lua_setfield(L, -2, "durability");
    }
  if(p.maxDurability.has_value()) {
    lua_pushnumber(L, double(*p.maxDurability));
    lua_setfield(L, -2, "max_durability");
    }
  if(p.temperature.has_value()) {
    lua_pushnumber(L, double(*p.temperature));
    lua_setfield(L, -2, "temperature");
    }
  if(p.unique) {
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "unique");
    }
  if(!p.custom.empty()) {
    lua_newtable(L);
    for(const auto& [k, v] : p.custom) {
      pushPropValue(L, v);
      lua_setfield(L, -2, k.c_str());
      }
    lua_setfield(L, -2, "custom");
    }
  }

bool readLuaItemProps(lua_State* L, int idx, ItemInstanceProps& out) {
  if(!lua_istable(L, idx))
    return false;
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;

  lua_getfield(L, absIdx, "quality");
  if(lua_isnumber(L, -1))
    out.quality = float(lua_tonumber(L, -1));
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "durability");
  if(lua_isnumber(L, -1))
    out.durability = float(lua_tonumber(L, -1));
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "max_durability");
  if(lua_isnumber(L, -1))
    out.maxDurability = float(lua_tonumber(L, -1));
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "temperature");
  if(lua_isnumber(L, -1))
    out.temperature = float(lua_tonumber(L, -1));
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "unique");
  if(lua_isboolean(L, -1))
    out.unique = (lua_toboolean(L, -1) != 0);
  lua_pop(L, 1);

  lua_getfield(L, absIdx, "custom");
  if(lua_istable(L, -1)) {
    const int customIdx = lua_gettop(L);
    lua_pushnil(L);
    while(lua_next(L, customIdx) != 0) {
      if(lua_type(L, -2) == LUA_TSTRING) {
        size_t klen = 0;
        const char* kstr = lua_tolstring(L, -2, &klen);
        ItemPropValue pv;
        if(readLuaPropValue(L, -1, pv))
          out.custom.emplace(std::string(kstr, klen), std::move(pv));
        }
      lua_pop(L, 1);
      }
    }
  lua_pop(L, 1);
  return true;
  }

void pushPayloadTable(lua_State* L, const std::map<std::string, ItemPropValue>& payload) {
  lua_newtable(L);
  for(const auto& [k, v] : payload) {
    pushPropValue(L, v);
    lua_setfield(L, -2, k.c_str());
    }
  }

void readPayloadTable(lua_State* L, int idx, std::map<std::string, ItemPropValue>& out) {
  if(!lua_istable(L, idx))
    return;
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;
  lua_pushnil(L);
  while(lua_next(L, absIdx) != 0) {
    if(lua_type(L, -2) == LUA_TSTRING) {
      size_t klen = 0;
      const char* kstr = lua_tolstring(L, -2, &klen);
      ItemPropValue pv;
      if(readLuaPropValue(L, -1, pv))
        out.emplace(std::string(kstr, klen), std::move(pv));
      }
    lua_pop(L, 1);
    }
  }

ModHost::ModRuntime* runtimeFromUpvalue(lua_State* L) {
  return static_cast<ModHost::ModRuntime*>(lua_touserdata(L, lua_upvalueindex(1)));
  }

std::string popLuaError(lua_State* L) {
  size_t len = 0;
  const char* msg = lua_tolstring(L, -1, &len);
  std::string out = msg ? std::string(msg, len) : std::string("unknown Luau error");
  lua_pop(L, 1);
  return out;
  }

} // namespace

void ModHost::Watchdog::start() {
  if(worker.joinable())
    return;
  stop = false;
  worker = std::thread([this]() {
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
    std::unique_lock<std::mutex> lock(mtx);
    while(!stop) {
      if(!armed) {
        cv.wait(lock, [this]() { return stop || armed; });
        continue;
        }
      if(cv.wait_until(lock, deadline, [this]() { return stop || !armed; }))
        continue;
      if(armed && targetL != nullptr) {
        lua_callbacks(targetL)->interrupt = &ModHost::watchdogInterrupt;
        armed = false;
        }
      }
    });
  }

void ModHost::Watchdog::shutdown() {
  {
    std::lock_guard<std::mutex> lock(mtx);
    stop  = true;
    armed = false;
  }
  cv.notify_all();
  if(worker.joinable())
    worker.join();
  }

void ModHost::Watchdog::arm(lua_State* L, uint32_t budgetUs) {
  lua_callbacks(L)->interrupt = nullptr;
  {
    std::lock_guard<std::mutex> lock(mtx);
    targetL  = L;
    deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(budgetUs);
    armed    = true;
  }
  cv.notify_one();
  }

void ModHost::Watchdog::disarm(lua_State* L) {
  {
    std::lock_guard<std::mutex> lock(mtx);
    armed   = false;
    targetL = nullptr;
  }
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
  if(mod.L != nullptr) {
    lua_close(mod.L);
    mod.L = nullptr;
    }
  mod.eventRefs.clear();
  mod.hookRefs.clear();
  mod.timers.clear();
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
    }
  }

void ModHost::bindSdkGlobals(ModRuntime& mod, lua_State* L) {
  auto pushFn = [&](lua_CFunction fn, const char* dbgName) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, dbgName, 1);
    };

  // events.on(name, fn)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* name = luaL_checklstring(s, 1, &len);
    luaL_checktype(s, 2, LUA_TFUNCTION);
    lua_pushvalue(s, 2);
    const int ref = lua_ref(s, -1);
    lua_pop(s, 1);
    rt->eventRefs[std::string(name, len)].push_back(ref);
    return 0;
    }, "events.on");
  lua_setfield(L, -2, "on");
  lua_setglobal(L, "events");

  // hooks.register(name, fn)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* name = luaL_checklstring(s, 1, &len);
    luaL_checktype(s, 2, LUA_TFUNCTION);
    lua_pushvalue(s, 2);
    const int ref = lua_ref(s, -1);
    lua_pop(s, 1);
    rt->hookRefs[std::string(name, len)].push_back(ref);
    return 0;
    }, "hooks.register");
  lua_setfield(L, -2, "register");
  lua_setglobal(L, "hooks");

  // timers.after(delay_ms, fn) -> timer_id
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const double delay = luaL_checknumber(s, 1);
    luaL_checktype(s, 2, LUA_TFUNCTION);
    const uint64_t delayMs = delay > 0.0 ? uint64_t(delay) : 0u;
    lua_pushvalue(s, 2);
    const int ref = lua_ref(s, -1);
    lua_pop(s, 1);
    const uint64_t id = rt->host->nextTimerId++;
    rt->timers.push_back(TimerEntry{id, rt->host->simTimeMs + delayMs, ref});
    lua_pushnumber(s, double(id));
    return 1;
    }, "timers.after");
  lua_setfield(L, -2, "after");
  lua_setglobal(L, "timers");

  // state.get(key) / state.set(key, val)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* key = luaL_checklstring(s, 1, &len);
    const auto val = rt->host->state.get(rt->manifest.id, std::string_view(key, len));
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
    size_t len = 0;
    const char* key = luaL_checklstring(s, 1, &len);
    if(lua_isnil(s, 2)) {
      rt->host->state.erase(rt->manifest.id, std::string_view(key, len));
      return 0;
      }
    ItemPropValue pv;
    if(!readLuaPropValue(s, 2, pv))
      luaL_error(s, "state.set: value must be scalar (number, boolean, string)");
    rt->host->state.set(rt->manifest.id, std::string(key, len), std::move(pv));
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
  lua_setglobal(L, "query");

  // log.info / log.warn
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* msg = luaL_checklstring(s, 1, &len);
    rt->host->logLines.push_back("[info:" + rt->manifest.id + "] " + std::string(msg, len));
    return 0;
    }, "log.info");
  lua_setfield(L, -2, "info");

  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    size_t len = 0;
    const char* msg = luaL_checklstring(s, 1, &len);
    rt->host->logLines.push_back("[warn:" + rt->manifest.id + "] " + std::string(msg, len));
    return 0;
    }, "log.warn");
  lua_setfield(L, -2, "warn");
  lua_setglobal(L, "log");

  // world.transaction(function(tx) ... end) -> (ok, err?)
  lua_newtable(L);
  pushFn([](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    auto* host = rt->host;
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
      size_t len = 0;
      const char* key = luaL_checklstring(ls, 2, &len);
      ItemPropValue pv;
      if(!readLuaPropValue(ls, 3, pv))
        luaL_error(ls, "tx:set_state: value must be scalar");
      tx->addSetState(std::string(key, len), std::move(pv));
      return 0;
      }, "set_state");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t len = 0;
      const char* key = luaL_checklstring(ls, 2, &len);
      luaL_checktype(ls, 3, LUA_TFUNCTION);
      const std::string_view keySv(key, len);
      if(m->host->state.hasOnceKey(m->manifest.id, keySv) || tx->hasPendingOnceKey(keySv)) {
        lua_pushboolean(ls, 0);
        return 1;
        }
      tx->addOnceKey(std::string(keySv));
      lua_pushvalue(ls, 3);
      lua_call(ls, 0, 0);
      lua_pushboolean(ls, 1);
      return 1;
      }, "once");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t len = 0;
      const char* evName = luaL_checklstring(ls, 2, &len);
      std::map<std::string, ItemPropValue> payload;
      if(lua_istable(ls, 3))
        readPayloadTable(ls, 3, payload);
      tx->addEmitEvent(std::string(evName, len), std::move(payload));
      return 0;
      }, "emit_event");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t len = 0;
      const char* msg = luaL_checklstring(ls, 2, &len);
      tx->addToast(std::string(msg, len));
      return 0;
      }, "toast");

    bindTx([](lua_State* ls) -> int {
      auto* m = runtimeFromUpvalue(ls);
      auto* tx = m->host->currentTx;
      if(!tx) luaL_error(ls, "transaction expired");
      size_t qlen = 0;
      const char* qid = luaL_checklstring(ls, 2, &qlen);
      std::string title;
      if(lua_isstring(ls, 3)) {
        size_t tlen = 0;
        const char* ts = lua_tolstring(ls, 3, &tlen);
        title.assign(ts, tlen);
        }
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
      size_t qlen = 0, elen = 0;
      const char* qid   = luaL_checklstring(ls, 2, &qlen);
      const char* entry = luaL_checklstring(ls, 3, &elen);
      tx->addQuestEntry(std::string(qid, qlen), std::string(entry, elen));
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
      size_t flen = 0, tlen = 0;
      const char* fid  = luaL_checklstring(ls, 2, &flen);
      const char* text = luaL_checklstring(ls, 3, &tlen);
      ModFact fact;
      fact.factId.assign(fid, flen);
      fact.text.assign(text, tlen);
      fact.scope = "global";
      if(lua_istable(ls, 4)) {
        lua_getfield(ls, 4, "scope");
        if(lua_isstring(ls, -1)) {
          size_t l = 0;
          const char* sVal = lua_tolstring(ls, -1, &l);
          fact.scope.assign(sVal, l);
          }
        lua_pop(ls, 1);
        lua_getfield(ls, 4, "subject");
        if(lua_isstring(ls, -1)) {
          size_t l = 0;
          const char* sVal = lua_tolstring(ls, -1, &l);
          fact.subject.assign(sVal, l);
          }
        lua_pop(ls, 1);
        lua_getfield(ls, 4, "tags");
        if(lua_istable(ls, -1)) {
          const int n = lua_objlen(ls, -1);
          for(int i = 1; i <= n; ++i) {
            lua_rawgeti(ls, -1, i);
            if(lua_isstring(ls, -1)) {
              size_t l = 0;
              const char* tag = lua_tolstring(ls, -1, &l);
              fact.tags.emplace_back(tag, l);
              }
            lua_pop(ls, 1);
            }
          }
        lua_pop(ls, 1);
        }
      tx->addEmitFact(std::move(fact));
      lua_pushboolean(ls, 1);
      return 1;
      }, "emit_fact");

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
    const bool ok = plan.commit(*host->currentWorld, *host->activeRegistry, host->state,
                                queuedEvents, givenUids, txErr);
    if(!ok) {
      lua_pushboolean(s, 0);
      lua_pushlstring(s, txErr.data(), txErr.size());
      return 2;
      }

    // Dispatch buffered events after commit (temporarily suspend currentMod/watchdog cleanly).
    if(!queuedEvents.empty()) {
      auto* savedWorld = host->currentWorld;
      auto* savedMod   = host->currentMod;
      host->watchdog.disarm(s);
      for(const auto& ev : queuedEvents)
        host->emitEvent(*savedWorld, ev, 1);
      host->currentWorld = savedWorld;
      host->currentMod   = savedMod;
      host->watchdog.arm(s, host->config.cpuBudgetUs);
      }

    lua_pushboolean(s, 1);
    return 1;
    }, "world.transaction");
  lua_setfield(L, -2, "transaction");
  lua_setglobal(L, "world");
  }

bool ModHost::loadFromDirectory(const std::filesystem::path& modsRoot,
                                ContentRegistry& registry,
                                std::vector<std::string>& warnings,
                                std::string& error) {
  for(auto& m : mods)
    closeModLua(*m);
  mods.clear();
  orderedManifests.clear();
  activeRegistry = &registry;

  if(!std::filesystem::exists(modsRoot) || !std::filesystem::is_directory(modsRoot))
    return true;

  std::vector<ModManifest> discovered;
  std::map<std::string, std::filesystem::path> dirByMod;

  std::vector<std::filesystem::path> entries;
  for(const auto& entry : std::filesystem::directory_iterator(modsRoot)) {
    if(entry.is_directory())
      entries.push_back(entry.path());
    }
  std::sort(entries.begin(), entries.end());

  for(const auto& dir : entries) {
    const auto manifestPath = dir / "mod.json";
    if(!std::filesystem::is_regular_file(manifestPath))
      continue;
    std::string text;
    if(!readTextFile(manifestPath, text, error))
      return false;
    ModManifest m;
    if(!ContentRegistry::parseManifestJson(text, m, error))
      return false;
    dirByMod[m.id] = dir;
    discovered.push_back(std::move(m));
    }

  if(!ContentRegistry::resolveLoadOrder(discovered, orderedManifests, error))
    return false;

  // Register baseline stock Gothic II factions (`gothic:*`) before Pass 1.
  registry.registerStockBase();

  // Data Stage Pass 1: items, recipes, quests, dialogs & factions in deterministic load order.
  for(const auto& m : orderedManifests) {
    const auto& dir = dirByMod.at(m.id);
    for(const auto& rel : m.dataFiles) {
      std::string text;
      if(!readTextFile(dir / rel, text, error))
        return false;
      if(!registry.loadDataJson(m.id, text, error))
        return false;
      }
    }

  // Data Stage Pass 2: patches in deterministic load order.
  for(const auto& m : orderedManifests) {
    const auto& dir = dirByMod.at(m.id);
    for(const auto& rel : m.patchFiles) {
      std::string text;
      if(!readTextFile(dir / rel, text, error))
        return false;
      if(!registry.applyPatchesJson(m.id, text, warnings, error))
        return false;
      }
    }

  if(!registry.freeze(error))
    return false;

  // Compile & initialize per-mod sandboxed Luau states.
  for(const auto& m : orderedManifests) {
    auto rt = std::make_unique<ModRuntime>();
    rt->manifest         = m;
    rt->rootDir          = dirByMod.at(m.id);
    rt->alloc.limitBytes = config.memoryLimitBytes;
    rt->host             = this;
    state.setSchema(m.id, m.stateSchema);

    const auto scriptPath = rt->rootDir / "scripts" / "main.luau";
    if(std::filesystem::is_regular_file(scriptPath)) {
      std::string source;
      if(!readTextFile(scriptPath, source, error))
        return false;
      Luau::CompileOptions opts;
      opts.optimizationLevel = 2;
      opts.debugLevel        = 1;
      const std::string bytecode = Luau::compile(source, opts);

      rt->L = lua_newstate(&ModHost::boundedAlloc, &rt->alloc);
      if(rt->L == nullptr) {
        error = "Failed to allocate lua_State for mod '" + m.id + "'";
        return false;
        }
      luaL_openlibs(rt->L);
      lua_pushnil(rt->L); lua_setglobal(rt->L, "require");
      lua_pushnil(rt->L); lua_setglobal(rt->L, "loadstring");
      luaL_sandbox(rt->L);
      luaL_sandboxthread(rt->L);
      bindSdkGlobals(*rt, rt->L);

      const std::string chunkName = "@" + m.id + "/scripts/main.luau";
      if(luau_load(rt->L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0) != 0) {
        error = "Failed to load " + chunkName + ": " + popLuaError(rt->L);
        closeModLua(*rt);
        return false;
        }

      currentMod = rt.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, rt->L, config.cpuBudgetUs);
        status = lua_pcall(rt->L, 0, 0, 0);
      }
      currentMod = nullptr;

      if(status != LUA_OK) {
        error = "Init error in " + chunkName + ": " + popLuaError(rt->L);
        closeModLua(*rt);
        return false;
        }
      }
    mods.push_back(std::move(rt));
    }

  return true;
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
    const auto scriptPath = slot->rootDir / "scripts" / "main.luau";
    if(!std::filesystem::is_regular_file(scriptPath))
      continue;

    std::string source;
    std::string err;
    if(!readTextFile(scriptPath, source, err)) {
      ++failed;
      oss << slot->manifest.id << ": " << err << "\n";
      continue;
      }

    Luau::CompileOptions opts;
    opts.optimizationLevel = 2;
    opts.debugLevel        = 1;
    const std::string bytecode = Luau::compile(source, opts);

    auto fresh = std::make_unique<ModRuntime>();
    fresh->manifest         = slot->manifest;
    fresh->rootDir          = slot->rootDir;
    fresh->alloc.limitBytes = config.memoryLimitBytes;
    fresh->enabled          = slot->enabled;
    fresh->faultCount       = slot->faultCount;
    fresh->host             = this;
    fresh->L                = lua_newstate(&ModHost::boundedAlloc, &fresh->alloc);
    if(fresh->L == nullptr) {
      ++failed;
      oss << slot->manifest.id << ": OOM creating lua_State\n";
      continue;
      }
    luaL_openlibs(fresh->L);
    lua_pushnil(fresh->L); lua_setglobal(fresh->L, "require");
    lua_pushnil(fresh->L); lua_setglobal(fresh->L, "loadstring");
    luaL_sandbox(fresh->L);
    luaL_sandboxthread(fresh->L);
    bindSdkGlobals(*fresh, fresh->L);

    const std::string chunkName = "@" + fresh->manifest.id + "/scripts/main.luau";
    if(luau_load(fresh->L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0) != 0) {
      ++failed;
      oss << fresh->manifest.id << ": " << popLuaError(fresh->L) << "\n";
      closeModLua(*fresh);
      continue;
      }

    currentMod = fresh.get();
    int status = LUA_OK;
    {
      WatchdogGuard guard(watchdog, fresh->L, config.cpuBudgetUs);
      status = lua_pcall(fresh->L, 0, 0, 0);
    }
    currentMod = nullptr;

    if(status != LUA_OK) {
      ++failed;
      oss << fresh->manifest.id << ": " << popLuaError(fresh->L) << "\n";
      closeModLua(*fresh);
      continue;
      }

    closeModLua(*slot);
    slot = std::move(fresh);
    ++reloaded;
    }

  oss << "Reloaded " << reloaded << " mod(s), " << failed << " failed (ModState preserved)";
  report = oss.str();
  return failed == 0;
  }

void ModHost::tick(IWorldAdapter& world, uint64_t dtMs) {
  simTimeMs += dtMs;
  currentWorld = &world;
  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr || mod->timers.empty())
      continue;
    std::vector<TimerEntry> due;
    std::vector<TimerEntry> keep;
    for(const auto& t : mod->timers) {
      if(t.fireAtMs <= simTimeMs)
        due.push_back(t); else
        keep.push_back(t);
      }
    mod->timers = std::move(keep);
    for(const auto& t : due) {
      if(!mod->enabled)
        break;
      lua_getref(mod->L, t.fnRef);
      lua_unref(mod->L, t.fnRef);
      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
        status = lua_pcall(mod->L, 0, 0, 0);
      }
      currentMod = nullptr;
      if(status != LUA_OK)
        recordFault(*mod, popLuaError(mod->L)); else
        mod->consecutiveFault = 0;
      }
    }
  currentWorld = nullptr;
  }

void ModHost::emitEvent(IWorldAdapter& world, const ModEvent& evt, uint32_t depth) {
  if(depth >= config.maxEventDepth) {
    logLines.push_back("[warn] event depth limit exceeded for '" + evt.name + "'");
    return;
    }
  auto* prevWorld = currentWorld;
  auto* prevMod   = currentMod;
  currentWorld    = &world;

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
      lua_getref(mod->L, fnRef);
      pushPayloadTable(mod->L, evt.payload);
      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
        status = lua_pcall(mod->L, 1, 0, 0);
      }
      currentMod = nullptr;
      if(status != LUA_OK)
        recordFault(*mod, popLuaError(mod->L)); else
        mod->consecutiveFault = 0;
      }
    }

  currentWorld = prevWorld;
  currentMod   = prevMod;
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
  auto* prevWorld = currentWorld;
  currentWorld = &world;
  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    if(!rec->canCraftHook.empty() && mod->manifest.id != rec->ownerMod)
      continue;
    auto it = mod->hookRefs.find("recipe.can_craft");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      lua_getref(mod->L, fnRef);
      lua_newtable(mod->L);
      lua_pushnumber(mod->L, double(crafter.raw));          lua_setfield(mod->L, -2, "actor");
      lua_pushnumber(mod->L, double(station.raw));          lua_setfield(mod->L, -2, "station");
      lua_pushlstring(mod->L, rec->id.data(), rec->id.size()); lua_setfield(mod->L, -2, "recipe_id");
      lua_pushlstring(mod->L, rec->stationScheme.data(), rec->stationScheme.size());
      lua_setfield(mod->L, -2, "station_scheme");

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
        status = lua_pcall(mod->L, 1, 2, 0);
      }
      currentMod = nullptr;
      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(mod->L));
        continue;
        }
      mod->consecutiveFault = 0;
      const bool allowed = lua_isnil(mod->L, -2) ? true : (lua_toboolean(mod->L, -2) != 0);
      if(!allowed) {
        if(lua_isstring(mod->L, -1))
          reason = lua_tostring(mod->L, -1); else
          reason = "Blocked by recipe.can_craft";
        lua_pop(mod->L, 2);
        currentWorld = prevWorld;
        return false;
        }
      lua_pop(mod->L, 2);
      }
    }
  currentWorld = prevWorld;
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
  auto* prevWorld = currentWorld;
  currentWorld = &world;
  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    if(mod->manifest.id != rec->ownerMod)
      continue;
    auto it = mod->hookRefs.find("recipe.compute_props");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      lua_getref(mod->L, fnRef);
      lua_newtable(mod->L);
      lua_pushnumber(mod->L, double(crafter.raw));             lua_setfield(mod->L, -2, "actor");
      lua_pushnumber(mod->L, double(station.raw));             lua_setfield(mod->L, -2, "station");
      lua_pushlstring(mod->L, rec->id.data(), rec->id.size()); lua_setfield(mod->L, -2, "recipe_id");
      lua_pushlstring(mod->L, rec->stationScheme.data(), rec->stationScheme.size());
      lua_setfield(mod->L, -2, "station_scheme");

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
        status = lua_pcall(mod->L, 1, 1, 0);
      }
      currentMod = nullptr;
      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(mod->L));
        continue;
        }
      mod->consecutiveFault = 0;
      if(lua_istable(mod->L, -1)) {
        ItemInstanceProps p;
        if(readLuaItemProps(mod->L, -1, p))
          computedProps = std::move(p);
        }
      lua_pop(mod->L, 1);
      }
    }
  currentWorld = prevWorld;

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
  if(mods.empty() || basePrice <= 0)
    return basePrice;

  const EntityId holder  = seller;
  const std::string itemId = world.canonicalItemIdOf(holder, itemUid);
  const auto props         = world.itemProps(holder, itemUid);

  int32_t currentPrice = basePrice;
  auto* prevWorld = currentWorld;
  currentWorld = &world;

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find("trade.quote");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled)
        break;
      lua_getref(mod->L, fnRef);
      lua_newtable(mod->L);
      lua_pushnumber(mod->L, double(buyer.raw));         lua_setfield(mod->L, -2, "buyer");
      lua_pushnumber(mod->L, double(seller.raw));        lua_setfield(mod->L, -2, "seller");
      lua_pushnumber(mod->L, double(itemUid.raw));       lua_setfield(mod->L, -2, "item_uid");
      lua_pushlstring(mod->L, itemId.data(), itemId.size()); lua_setfield(mod->L, -2, "item_id");
      lua_pushnumber(mod->L, double(basePrice));         lua_setfield(mod->L, -2, "base_price");
      lua_pushnumber(mod->L, double(currentPrice));      lua_setfield(mod->L, -2, "current_price");
      lua_pushboolean(mod->L, isBuying ? 1 : 0);         lua_setfield(mod->L, -2, "is_buying");
      if(props.has_value()) {
        pushItemProps(mod->L, *props);
        lua_setfield(mod->L, -2, "props");
        }

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
        status = lua_pcall(mod->L, 1, 1, 0);
      }
      currentMod = nullptr;
      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(mod->L));
        continue;
        }
      mod->consecutiveFault = 0;
      if(lua_isnumber(mod->L, -1)) {
        const double quoted = lua_tonumber(mod->L, -1);
        if(std::isfinite(quoted))
          currentPrice = std::max<int32_t>(1, int32_t(std::lround(quoted)));
        }
      lua_pop(mod->L, 1);
      }
    }

  currentWorld = prevWorld;
  return currentPrice;
  }

bool ModHost::dispatchItemUse(IWorldAdapter& world, EntityId actor, ItemUid itemUid) {
  if(mods.empty() || !itemUid.valid())
    return false;

  const std::string itemId = world.canonicalItemIdOf(actor, itemUid);
  const auto props         = world.itemProps(actor, itemUid);

  bool handled = false;
  auto* prevWorld = currentWorld;
  currentWorld = &world;

  for(auto& mod : mods) {
    if(!mod->enabled || mod->L == nullptr)
      continue;
    auto it = mod->hookRefs.find("item.use");
    if(it == mod->hookRefs.end())
      continue;
    for(int fnRef : it->second) {
      if(!mod->enabled)
        break;
      lua_getref(mod->L, fnRef);
      lua_newtable(mod->L);
      lua_pushnumber(mod->L, double(actor.raw));         lua_setfield(mod->L, -2, "actor");
      lua_pushnumber(mod->L, double(itemUid.raw));       lua_setfield(mod->L, -2, "item_uid");
      lua_pushlstring(mod->L, itemId.data(), itemId.size()); lua_setfield(mod->L, -2, "item_id");
      if(props.has_value()) {
        pushItemProps(mod->L, *props);
        lua_setfield(mod->L, -2, "props");
        }

      currentMod = mod.get();
      int status = LUA_OK;
      {
        WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
        status = lua_pcall(mod->L, 1, 1, 0);
      }
      currentMod = nullptr;
      if(status != LUA_OK) {
        recordFault(*mod, popLuaError(mod->L));
        continue;
        }
      mod->consecutiveFault = 0;
      if(lua_toboolean(mod->L, -1) != 0)
        handled = true;
      lua_pop(mod->L, 1);
      }
    }

  currentWorld = prevWorld;
  return handled;
  }

void ModHost::collectDialogChoices(IWorldAdapter& world, EntityId npc, std::string_view npcSymbol,
                                   bool important, std::vector<ModDialogChoice>& out) {
  if(activeRegistry == nullptr || npcSymbol.empty())
    return;
  const auto dialogs = activeRegistry->dialogsForNpc(npcSymbol);
  if(dialogs.empty())
    return;

  auto* prevWorld = currentWorld;
  currentWorld = &world;
  const EntityId playerId = world.heroId();

  for(const auto* dlg : dialogs) {
    if(dlg->important != important)
      continue;
    if(!dlg->permanent && state.hasOnceKey(dlg->ownerMod, "dialog:" + dlg->id))
      continue;
    if(!dlg->requiresQuest.empty() && state.questStatus(dlg->requiresQuest) != dlg->requiresQuestStatus)
      continue;

    bool visible = true;
    for(auto& mod : mods) {
      if(!mod->enabled || mod->L == nullptr)
        continue;
      auto it = mod->hookRefs.find("dialog.can_show");
      if(it == mod->hookRefs.end())
        continue;
      for(int fnRef : it->second) {
        if(!mod->enabled || !visible)
          break;
        lua_getref(mod->L, fnRef);
        lua_newtable(mod->L);
        lua_pushlstring(mod->L, dlg->id.data(), dlg->id.size()); lua_setfield(mod->L, -2, "dialog_id");
        lua_pushnumber(mod->L, double(npc.raw));                 lua_setfield(mod->L, -2, "npc");
        lua_pushlstring(mod->L, npcSymbol.data(), npcSymbol.size()); lua_setfield(mod->L, -2, "npc_symbol");
        lua_pushnumber(mod->L, double(playerId.raw));            lua_setfield(mod->L, -2, "player");

        currentMod = mod.get();
        int status = LUA_OK;
        {
          WatchdogGuard guard(watchdog, mod->L, config.cpuBudgetUs);
          status = lua_pcall(mod->L, 1, 1, 0);
        }
        currentMod = nullptr;
        if(status != LUA_OK) {
          recordFault(*mod, popLuaError(mod->L));
          continue;
          }
        mod->consecutiveFault = 0;
        if(lua_isboolean(mod->L, -1) && lua_toboolean(mod->L, -1) == 0)
          visible = false;
        lua_pop(mod->L, 1);
        }
      }

    if(visible) {
      ModDialogChoice ch;
      ch.dialogId  = dlg->id;
      ch.title     = dlg->title;
      ch.nr        = dlg->nr;
      ch.important = dlg->important;
      out.push_back(std::move(ch));
      }
    }

  currentWorld = prevWorld;
  }

bool ModHost::execDialog(IWorldAdapter& world, std::string_view dialogId,
                         EntityId player, EntityId npc, std::string_view npcSymbol) {
  if(activeRegistry == nullptr)
    return false;
  const auto* dlg = activeRegistry->findDialog(dialogId);
  if(dlg == nullptr)
    return false;
  if(!dlg->permanent)
    state.markOnceKey(dlg->ownerMod, "dialog:" + dlg->id);
  if(!dlg->lines.empty())
    world.playDialogLines(player, npc, dlg->lines);

  ModEvent ev;
  ev.name = "modkit:dialog_chosen";
  ev.payload.emplace("dialog_id",  dlg->id);
  ev.payload.emplace("npc",        int64_t(npc.raw));
  ev.payload.emplace("npc_symbol", std::string(npcSymbol));
  ev.payload.emplace("player",     int64_t(player.raw));
  emitEvent(world, ev, 0);
  return true;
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

  const std::string chunkName = "@" + mod.manifest.id + "/scripts/migrations.luau";
  if(luau_load(L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0) != 0) {
    error = "Migration load error (" + mod.manifest.id + "): " + popLuaError(L);
    lua_close(L);
    return false;
    }

  int status = LUA_OK;
  {
    WatchdogGuard guard(watchdog, L, config.cpuBudgetUs);
    status = lua_pcall(L, 0, 0, 0);
  }
  if(status != LUA_OK) {
    error = "Migration chunk error (" + mod.manifest.id + "): " + popLuaError(L);
    lua_close(L);
    return false;
    }

  lua_getglobal(L, "migrate");
  if(!lua_isfunction(L, -1)) {
    lua_pop(L, 1);
    error = "scripts/migrations.luau for '" + mod.manifest.id + "' must define function migrate(from, to, state)";
    lua_close(L);
    return false;
    }

  lua_pushnumber(L, double(savedSchema));
  lua_pushnumber(L, double(targetSchema));
  auto& bucket = state.mutableBucket(mod.manifest.id);
  pushPayloadTable(L, bucket.values);

  {
    WatchdogGuard guard(watchdog, L, config.cpuBudgetUs);
    status = lua_pcall(L, 3, 1, 0);
  }
  if(status != LUA_OK) {
    error = "Migration runtime error (" + mod.manifest.id + "): " + popLuaError(L);
    lua_close(L);
    return false;
    }

  if(lua_istable(L, -1)) {
    std::map<std::string, ItemPropValue> migrated;
    readPayloadTable(L, -1, migrated);
    bucket.values = std::move(migrated);
    }
  bucket.schema = targetSchema;
  lua_pop(L, 1);
  lua_close(L);
  return true;
  }

void ModHost::save(SaveArchive& fout) const {
  if(activeRegistry != nullptr) {
    const std::string manifest = activeRegistry->serializeManifestJson(orderedManifests);
    fout.setEntry("mods/manifest.json");
    fout.write(manifest);
    }
  state.save(fout);
  }

bool ModHost::load(SaveArchive& fin,
                   std::unordered_map<uint32_t, uint32_t>& outSaveRemap,
                   std::vector<std::string>& outMissingArchetypes,
                   std::string& error) {
  outSaveRemap.clear();
  outMissingArchetypes.clear();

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
      if(!activeRegistry->buildSaveRemap(manifestJson, outSaveRemap, outMissingArchetypes, error))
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
