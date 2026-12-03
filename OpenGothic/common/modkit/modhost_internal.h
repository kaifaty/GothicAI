#pragma once

#include "modhost.h"
#include "utils/deadlineheap.h"

#include <lua.h>
#include <lualib.h>

#include <cmath>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace modkit {

struct ModHost::TimerRecord final {
  uint64_t id         = 0;
  uint64_t intervalMs = 0; // 0 = one-shot (`timers.after`), > 0 = periodic (`timers.every`)
  uint32_t heapHandle = IndexedDeadlineHeap<uint64_t, uint64_t, uint64_t>::InvalidHandle;
  int      fnRef      = LUA_NOREF;
  bool     inCallback = false;
  bool     cancelled  = false;
  };

struct ModHost::ModRuntime final {
  ModManifest                                       manifest;
  std::filesystem::path                             rootDir;
  ModHost::AllocTracker                             alloc;
  lua_State*                                        L                = nullptr;
  int                                               trampolineRef    = LUA_NOREF;
  bool                                              enabled          = true;
  uint32_t                                          faultCount       = 0;
  uint32_t                                          consecutiveFault = 0;
  std::string                                       lastError;
  std::map<std::string, std::vector<int>>           eventRefs;
  std::map<std::string, std::vector<int>>           hookRefs;
  std::vector<RegisteredPanelDef>                   registeredPanels;
  std::vector<RegisteredSettingDef>                 registeredSettings;
  std::vector<RegisteredHotkeyDef>                  registeredHotkeys;
  std::vector<StatusSpec>                           registeredStatuses;
  IndexedDeadlineHeap<uint64_t, uint64_t, uint64_t> timerHeap;
  std::unordered_map<uint64_t, TimerRecord>         timerRecords;
  ModHost*                                          host             = nullptr;
  };

namespace detail {

inline void pushPropValue(lua_State* L, const ItemPropValue& v) {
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

inline bool readLuaPropValue(lua_State* L, int idx, ItemPropValue& out) {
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

inline void pushItemProps(lua_State* L, const ItemInstanceProps& p) {
  lua_newtable(L);
  if(p.quality.has_value()) {
    lua_pushnumber(L, double(*p.quality));
    lua_rawsetfield(L, -2, "quality");
    }
  if(p.durability.has_value()) {
    lua_pushnumber(L, double(*p.durability));
    lua_rawsetfield(L, -2, "durability");
    }
  if(p.maxDurability.has_value()) {
    lua_pushnumber(L, double(*p.maxDurability));
    lua_rawsetfield(L, -2, "max_durability");
    }
  if(p.temperature.has_value()) {
    lua_pushnumber(L, double(*p.temperature));
    lua_rawsetfield(L, -2, "temperature");
    }
  if(p.unique) {
    lua_pushboolean(L, 1);
    lua_rawsetfield(L, -2, "unique");
    }
  if(!p.custom.empty()) {
    lua_newtable(L);
    for(const auto& [k, v] : p.custom) {
      pushPropValue(L, v);
      lua_rawsetfield(L, -2, k.c_str());
      }
    lua_rawsetfield(L, -2, "custom");
    }
  }

inline bool rawFieldNumber(lua_State* L, int tblIdx, const char* key, double& out) {
  lua_rawgetfield(L, tblIdx, key);
  const bool ok = (lua_type(L, -1) == LUA_TNUMBER);
  if(ok)
    out = lua_tonumber(L, -1);
  lua_pop(L, 1);
  return ok && std::isfinite(out);
  }

inline bool rawFieldBool(lua_State* L, int tblIdx, const char* key, bool& out) {
  lua_rawgetfield(L, tblIdx, key);
  const bool ok = (lua_type(L, -1) == LUA_TBOOLEAN);
  if(ok)
    out = (lua_toboolean(L, -1) != 0);
  lua_pop(L, 1);
  return ok;
  }

inline bool rawFieldString(lua_State* L, int tblIdx, const char* key, std::string& out) {
  lua_rawgetfield(L, tblIdx, key);
  const bool ok = (lua_type(L, -1) == LUA_TSTRING);
  if(ok) {
    size_t len = 0;
    const char* s = lua_tolstring(L, -1, &len);
    out.assign(s, len);
    }
  lua_pop(L, 1);
  return ok;
  }

inline bool readLuaItemProps(lua_State* L, int idx, ItemInstanceProps& out) {
  if(!lua_istable(L, idx))
    return false;
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;

  double num = 0.0;
  if(rawFieldNumber(L, absIdx, "quality", num))
    out.quality = float(num);
  if(rawFieldNumber(L, absIdx, "durability", num))
    out.durability = float(num);
  if(rawFieldNumber(L, absIdx, "max_durability", num))
    out.maxDurability = float(num);
  if(rawFieldNumber(L, absIdx, "temperature", num))
    out.temperature = float(num);

  bool flag = false;
  if(rawFieldBool(L, absIdx, "unique", flag))
    out.unique = flag;

  lua_rawgetfield(L, absIdx, "custom");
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

struct ProtectedCall final {
  int   fnRef                                = LUA_NOREF;
  int   nresults                             = 0;
  int (*pushArgs)(lua_State*, void*)         = nullptr;
  void (*readResult)(lua_State*, void*, int) = nullptr;
  void* userData                             = nullptr;
  };

inline int protectedTrampoline(lua_State* L) {
  auto* call = static_cast<ProtectedCall*>(lua_touserdata(L, 1));
  lua_pop(L, 1);
  if(call->fnRef >= 0)
    lua_getref(L, call->fnRef);
  const int nargs = call->pushArgs ? call->pushArgs(L, call->userData) : 0;
  lua_call(L, nargs, call->nresults);
  if(call->readResult != nullptr && call->nresults > 0) {
    const int baseIdx = lua_gettop(L) - call->nresults + 1;
    call->readResult(L, call->userData, baseIdx);
    }
  return 0;
  }

inline ModHost::ModRuntime* runtimeFromUpvalue(lua_State* L) {
  return static_cast<ModHost::ModRuntime*>(lua_touserdata(L, lua_upvalueindex(1)));
  }

inline std::string popLuaError(lua_State* L, int status = LUA_ERRRUN) {
  if(lua_gettop(L) == 0)
    return status == LUA_ERRMEM ? std::string("not enough memory") : std::string("unknown Luau error");
  std::string out;
  if(lua_type(L, -1) == LUA_TSTRING) {
    size_t len = 0;
    const char* msg = lua_tolstring(L, -1, &len);
    out = msg ? std::string(msg, len) : std::string("unknown Luau error");
    } else {
    out = status == LUA_ERRMEM ? std::string("not enough memory") : std::string("non-string Luau error");
    }
  lua_pop(L, 1);
  return out;
  }

template<class T>
struct ScopeValue final {
  T& slot;
  T  prev;
  ScopeValue(T& s, T next) : slot(s), prev(s) { slot = next; }
  ~ScopeValue() { slot = prev; }
  };

} // namespace detail
} // namespace modkit
