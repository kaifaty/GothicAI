#include "modhost.h"
#include "modhost_internal.h"
#include "modcontent.h"
#include "rpg_effects.h"

#include <Luau/Compiler.h>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace modkit {

using detail::checkedText;
using detail::popLuaError;
using detail::rawFieldBool;
using detail::rawFieldNumber;
using detail::runtimeFromUpvalue;
using detail::ScopeValue;

namespace {

bool rawFieldInt(lua_State* L, int tblIdx, const char* key, int64_t& out) {
  double num = 0.0;
  if(!rawFieldNumber(L, tblIdx, key, num) || !std::isfinite(num))
    return false;
  out = int64_t(std::llround(num));
  return true;
  }

bool readScriptFile(const std::filesystem::path& path, std::string& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if(!in) {
    error = "Failed to open script: " + path.string();
    return false;
    }
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
  }

std::string toLowerAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  return out;
  }

int32_t parseTalentArg(lua_State* L, int idx) {
  if(lua_type(L, idx) == LUA_TNUMBER)
    return int32_t(lua_tointeger(L, idx));
  const std::string key = toLowerAscii(checkedText(L, idx));
  if(key == "1h" || key == "talent_1h") return 1;
  if(key == "2h" || key == "talent_2h") return 2;
  if(key == "bow" || key == "talent_bow") return 3;
  if(key == "crossbow" || key == "talent_crossbow") return 4;
  if(key == "picklock" || key == "talent_picklock") return 5;
  if(key == "mage" || key == "talent_mage") return 7;
  if(key == "sneak" || key == "talent_sneak") return 8;
  if(key == "regenerate" || key == "talent_regenerate") return 9;
  if(key == "firemaster" || key == "talent_firemaster") return 10;
  if(key == "acrobat" || key == "talent_acrobat") return 11;
  if(key == "pickpocket" || key == "talent_pickpocket") return 12;
  if(key == "smith" || key == "talent_smith") return 13;
  if(key == "runes" || key == "talent_runes") return 14;
  if(key == "alchemy" || key == "talent_alchemy") return 15;
  if(key == "takeanimaltrophy" || key == "talent_takeanimaltrophy") return 16;
  if(key == "foreignlanguage" || key == "talent_foreignlanguage") return 17;
  if(key == "wispdetector" || key == "talent_wispdetector") return 18;
  if(key == "c" || key == "talent_c") return 19;
  if(key == "d" || key == "talent_d") return 20;
  if(key == "e" || key == "talent_e") return 21;
  luaL_error(L, "unknown talent identifier '%s'", key.c_str());
  return -1;
  }

bool hasMatchingHook(const ModHost::EffectsHookIndex& index,
                     std::string_view hookName,
                     std::string_view targetId,
                     bool externalOnly = false) {
  auto isMatch = [&](const ModHost::IndexedHookRef& e) {
    if(e.mod == nullptr || !e.mod->enabled || e.mod->L == nullptr || e.fnRef == LUA_NOREF)
      return false;
    if(externalOnly && e.mod->manifest.id == "base_gothic")
      return false;
    return true;
    };
  if(const auto it = index.byId.find(hookName); it != index.byId.end()) {
    if(const auto tid = it->second.find(targetId); tid != it->second.end()) {
      for(const auto& e : tid->second) {
        if(isMatch(e))
          return true;
        }
      }
    }
  if(const auto it = index.catchAll.find(hookName); it != index.catchAll.end()) {
    for(const auto& e : it->second) {
      if(isMatch(e))
        return true;
      }
    }
  return false;
  }

bool parseSpellManaStatusString(std::string_view raw, int32_t& outStatus) {
  const std::string k = toLowerAscii(raw);
  if(k == "dont_invest" || k == "spl_dontinvest" || k == "dontinvest") {
    outStatus = 0;
    return true;
    }
  if(k == "continue" || k == "spl_receiveinvest" || k == "receive_invest") {
    outStatus = 1;
    return true;
    }
  if(k == "cast" || k == "spl_sendcast" || k == "send_cast") {
    outStatus = 2;
    return true;
    }
  if(k == "stop" || k == "spl_sendstop" || k == "send_stop") {
    outStatus = 3;
    return true;
    }
  if(k == "next_level" || k == "spl_nextlevel" || k == "nextlevel") {
    outStatus = 4;
    return true;
    }
  if(k == "no_manadec" || k == "spl_status_caninvest_no_manadec" || k == "caninvest_no_manadec") {
    outStatus = 8;
    return true;
    }
  return false;
  }

void collectMatchingHooks(const ModHost::EffectsHookIndex& index,
                          std::string_view hookName,
                          std::string_view targetId,
                          std::vector<ModHost::IndexedHookRef>& out) {
  out.clear();
  if(const auto it = index.byId.find(hookName); it != index.byId.end()) {
    if(const auto tid = it->second.find(targetId); tid != it->second.end()) {
      for(const auto& e : tid->second) {
        if(e.mod != nullptr && e.mod->enabled && e.mod->L != nullptr && e.fnRef != LUA_NOREF)
          out.push_back(e);
        }
      }
    }
  if(const auto it = index.catchAll.find(hookName); it != index.catchAll.end()) {
    for(const auto& e : it->second) {
      if(e.mod != nullptr && e.mod->enabled && e.mod->L != nullptr && e.fnRef != LUA_NOREF)
        out.push_back(e);
      }
    }
  }

void readIntArray4(lua_State* L, int tblIdx, std::array<int32_t, 4>& out) {
  if(!lua_istable(L, tblIdx))
    return;
  const int absIdx = tblIdx < 0 ? (lua_gettop(L) + tblIdx + 1) : tblIdx;
  for(int i = 0; i < 4; ++i) {
    lua_rawgeti(L, absIdx, i + 1);
    if(lua_isnumber(L, -1))
      out[size_t(i)] = int32_t(lua_tointeger(L, -1));
    lua_pop(L, 1);
    }
  }

DocumentOpenSpec readDocumentSpec(lua_State* L, int idx) {
  luaL_checktype(L, idx, LUA_TTABLE);
  const int absIdx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;
  DocumentOpenSpec spec;
  bool isMap = false;
  if(rawFieldBool(L, absIdx, "is_map", isMap) || rawFieldBool(L, absIdx, "map", isMap))
    spec.isMap = isMap;
  lua_rawgetfield(L, absIdx, "level");
  if(lua_isstring(L, -1))
    spec.level = std::string(checkedText(L, -1));
  lua_pop(L, 1);
  lua_rawgetfield(L, absIdx, "level_coords");
  readIntArray4(L, -1, spec.levelCoords);
  lua_pop(L, 1);

  lua_rawgetfield(L, absIdx, "pages");
  if(lua_istable(L, -1)) {
    const int n = lua_objlen(L, -1);
    for(int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      if(lua_istable(L, -1)) {
        DocumentPageSpec pg;
        const int pIdx = lua_gettop(L);
        lua_rawgetfield(L, pIdx, "texture");
        if(lua_isstring(L, -1))
          pg.texture = std::string(checkedText(L, -1));
        lua_pop(L, 1);
        lua_rawgetfield(L, pIdx, "font");
        if(lua_isstring(L, -1))
          pg.font = std::string(checkedText(L, -1));
        lua_pop(L, 1);
        int64_t scaleVal = 0;
        if(rawFieldInt(L, pIdx, "scale", scaleVal))
          pg.scale = int32_t(scaleVal);
        lua_rawgetfield(L, pIdx, "margins");
        readIntArray4(L, -1, pg.margins);
        lua_pop(L, 1);
        lua_rawgetfield(L, pIdx, "lines");
        if(lua_istable(L, -1)) {
          const int ln = lua_objlen(L, -1);
          for(int j = 1; j <= ln; ++j) {
            lua_rawgeti(L, -1, j);
            if(lua_isstring(L, -1))
              pg.lines.emplace_back(checkedText(L, -1));
            lua_pop(L, 1);
            }
          }
        lua_pop(L, 1);
        spec.pages.push_back(std::move(pg));
        }
      lua_pop(L, 1);
      }
    }
  lua_pop(L, 1);
  return spec;
  }

} // namespace

void ModHost::registerModHook(ModRuntime& mod, lua_State* L) {
  size_t len = 0;
  const char* name = luaL_checklstring(L, 1, &len);
  const std::string hookName(name, len);

  if(lua_gettop(L) >= 3 && lua_type(L, 2) == LUA_TSTRING && lua_type(L, 3) == LUA_TFUNCTION) {
    const auto targetId = checkedText(L, 2);
    lua_pushvalue(L, 3);
    const int ref = lua_ref(L, -1);
    lua_pop(L, 1);
    effectsIndex.byId[hookName][std::string(targetId)].push_back(IndexedHookRef{&mod, ref});
    if(currentWorld != nullptr)
      rebuildFastFlags();
    return;
    }

  if(lua_gettop(L) >= 3 && lua_type(L, 2) == LUA_TFUNCTION && lua_type(L, 3) == LUA_TSTRING) {
    const auto targetId = checkedText(L, 3);
    lua_pushvalue(L, 2);
    const int ref = lua_ref(L, -1);
    lua_pop(L, 1);
    effectsIndex.byId[hookName][std::string(targetId)].push_back(IndexedHookRef{&mod, ref});
    if(currentWorld != nullptr)
      rebuildFastFlags();
    return;
    }

  luaL_checktype(L, 2, LUA_TFUNCTION);
  lua_pushvalue(L, 2);
  const int ref = lua_ref(L, -1);
  lua_pop(L, 1);
  mod.hookRefs[hookName].push_back(ref);
  effectsIndex.catchAll[hookName].push_back(IndexedHookRef{&mod, ref});
  if(currentWorld != nullptr)
    rebuildFastFlags();
  }

void ModHost::collectHooksForKeys(std::string_view hookName,
                                  std::initializer_list<std::string_view> targetKeys,
                                  std::vector<IndexedHookRef>& out,
                                  bool filterCatchAllByOwner,
                                  std::string_view ownerMod) const {
  out.clear();
  if(const auto it = effectsIndex.catchAll.find(hookName); it != effectsIndex.catchAll.end()) {
    for(const auto& e : it->second) {
      if(e.mod == nullptr || !e.mod->enabled || e.mod->L == nullptr || e.fnRef == LUA_NOREF)
        continue;
      if(filterCatchAllByOwner && e.mod->manifest.id != ownerMod)
        continue;
      out.push_back(e);
      }
    }
  const size_t catchAllCount = out.size();
  if(const auto it = effectsIndex.byId.find(hookName); it != effectsIndex.byId.end()) {
    for(const std::string_view key : targetKeys) {
      if(key.empty())
        continue;
      if(const auto tid = it->second.find(key); tid != it->second.end()) {
        for(const auto& e : tid->second) {
          if(e.mod == nullptr || !e.mod->enabled || e.mod->L == nullptr || e.fnRef == LUA_NOREF)
            continue;
          bool dup = false;
          for(size_t i = catchAllCount; i < out.size(); ++i) {
            if(out[i].mod == e.mod && out[i].fnRef == e.fnRef) {
              dup = true;
              break;
              }
            }
          if(!dup)
            out.push_back(e);
          }
        }
      }
    }
  }

void ModHost::clearModEffectsHooks(ModRuntime& mod) {
  for(auto it = effectsIndex.byId.begin(); it != effectsIndex.byId.end();) {
    auto& idMap = it->second;
    for(auto tid = idMap.begin(); tid != idMap.end();) {
      auto& vec = tid->second;
      vec.erase(std::remove_if(vec.begin(), vec.end(),
                               [&](const IndexedHookRef& r) { return r.mod == &mod; }),
                vec.end());
      if(vec.empty())
        tid = idMap.erase(tid);
      else
        ++tid;
      }
    if(idMap.empty())
      it = effectsIndex.byId.erase(it);
    else
      ++it;
    }

  for(auto it = effectsIndex.catchAll.begin(); it != effectsIndex.catchAll.end();) {
    auto& vec = it->second;
    vec.erase(std::remove_if(vec.begin(), vec.end(),
                             [&](const IndexedHookRef& r) { return r.mod == &mod; }),
              vec.end());
    if(vec.empty())
      it = effectsIndex.catchAll.erase(it);
    else
      ++it;
    }
  }

bool ModHost::loadModScripts(ModRuntime& mod, const std::filesystem::path& modRoot, std::string& error) {
  std::vector<std::filesystem::path> scripts;
  if(!resolveModScriptPaths(modRoot, mod.manifest, scripts, error))
    return false;
  if(scripts.empty())
    return true;

  mod.L = lua_newstate(&ModHost::boundedAlloc, &mod.alloc);
  if(mod.L == nullptr) {
    error = "Failed to allocate lua_State for mod '" + mod.manifest.id + "'";
    return false;
    }
  luaL_openlibs(mod.L);
  lua_pushnil(mod.L); lua_setglobal(mod.L, "require");
  lua_pushnil(mod.L); lua_setglobal(mod.L, "loadstring");
  luaL_sandbox(mod.L);
  luaL_sandboxthread(mod.L);
  bindSdkGlobals(mod, mod.L);
  detail::ScopeValue<bool> defining(mod.definingComponents,true);

  Luau::CompileOptions opts;
  opts.optimizationLevel = 2;
  opts.debugLevel        = 1;

  for(const auto& scriptPath : scripts) {
    std::string source;
    if(!readScriptFile(scriptPath, source, error))
      return false;
    const std::string bytecode = Luau::compile(source, opts);
    std::error_code ec;
    const auto rel = std::filesystem::relative(scriptPath, modRoot, ec).generic_string();
    const std::string chunkName = "@" + mod.manifest.id + "/" + (rel.empty() ? scriptPath.filename().generic_string() : rel);
    if(luau_load(mod.L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0) != 0) {
      error = "Failed to load " + chunkName + ": " + popLuaError(mod.L);
      return false;
      }

    ScopeValue<ModRuntime*> modScope(currentMod, &mod);
    int status = LUA_OK;
    {
      WatchdogGuard guard(watchdog, mod.L, config.initBudgetUs);
      status = lua_pcall(mod.L, 0, 0, 0);
    }
    if(status != LUA_OK) {
      error = "Init error in " + chunkName + ": " + popLuaError(mod.L, status);
      return false;
      }
    }
  return true;
  }

// Expects the `query` table on top of the Luau stack.
void ModHost::bindEffectsQueryGlobals(ModRuntime& mod, lua_State* L) {
  auto addQueryFn = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  addQueryFn("guild", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    lua_pushinteger(s, w ? w->guild(ent) : 0);
    return 1;
    });

  addQueryFn("is_player", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    lua_pushboolean(s, (w && w->isPlayer(ent)) ? 1 : 0);
    return 1;
    });

  addQueryFn("is_dead", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    lua_pushboolean(s, (w && w->isDead(ent)) ? 1 : 0);
    return 1;
    });

  addQueryFn("is_unconscious", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    lua_pushboolean(s, (w && w->isUnconscious(ent)) ? 1 : 0);
    return 1;
    });

  addQueryFn("talent", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    const int32_t tal = parseTalentArg(s, 2);
    lua_pushinteger(s, w ? w->talent(ent, tal) : 0);
    return 1;
    });

  addQueryFn("npc_flag", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    const int32_t flags = w ? w->npcFlag(ent) : 0;
    if(lua_gettop(s) >= 2 && !lua_isnil(s, 2)) {
      if(lua_type(s, 2) == LUA_TNUMBER) {
        const uint32_t mask = static_cast<uint32_t>(lua_tointeger(s, 2));
        lua_pushboolean(s, (static_cast<uint32_t>(flags) & mask) != 0u ? 1 : 0);
        return 1;
        }
      const std::string key = toLowerAscii(checkedText(s, 2));
      if(key == "none" || key == "npc_flag_none") {
        lua_pushboolean(s, flags == 0 ? 1 : 0);
        return 1;
        }
      uint32_t mask = 0u;
      if(key == "friend" || key == "friends" || key == "npc_flag_friend" || key == "npc_flag_friends")
        mask = 1u << 0u;
      else if(key == "immortal" || key == "npc_flag_immortal")
        mask = 1u << 1u;
      else if(key == "ghost" || key == "npc_flag_ghost")
        mask = 1u << 2u;
      else if(key == "protected" || key == "npc_flag_protected")
        mask = 1u << 3u;
      lua_pushboolean(s, (mask != 0u && (static_cast<uint32_t>(flags) & mask) != 0u) ? 1 : 0);
      return 1;
      }
    lua_pushinteger(s, flags);
    return 1;
    });

  addQueryFn("has_transform", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    const EntityId ent{uint64_t(luaL_checknumber(s, 1))};
    lua_pushboolean(s, (w && w->hasTransform(ent)) ? 1 : 0);
    return 1;
    });
  }

// Registers standalone `bridge.*` global table (does not alter caller stack top).
void ModHost::bindEffectsGlobals(ModRuntime& mod, lua_State* L) {
  auto addBridgeFn = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  lua_newtable(L);
  addBridgeFn("get_int", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto sym = checkedText(s, 1);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    auto* br = w ? w->symbolBridge() : nullptr;
    if(br == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto val = br->getInt(sym);
    if(!val.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    lua_pushinteger(s, *val);
    return 1;
    });

  addBridgeFn("set_int", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    if(rt != nullptr && rt->host->inReadOnlyHook)
      luaL_error(s, "bridge.set_int is forbidden inside a read-only synchronous hook");
    const auto sym = checkedText(s, 1);
    const int32_t val = int32_t(luaL_checkinteger(s, 2));
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    auto* br = w ? w->symbolBridge() : nullptr;
    lua_pushboolean(s, (br != nullptr && br->setInt(sym, val)) ? 1 : 0);
    return 1;
    });

  addBridgeFn("get_text", [](lua_State* s) -> int {
    auto* rt = runtimeFromUpvalue(s);
    const auto sym = checkedText(s, 1);
    const auto* w = rt ? rt->host->currentWorld : nullptr;
    auto* br = w ? w->symbolBridge() : nullptr;
    if(br == nullptr) {
      lua_pushnil(s);
      return 1;
      }
    const auto val = br->getText(sym);
    if(!val.has_value()) {
      lua_pushnil(s);
      return 1;
      }
    lua_pushlstring(s, val->data(), val->size());
    return 1;
    });
  lua_setglobal(L, "bridge");
  }

// Expects the `tx` table on top of the Luau stack.
void ModHost::bindEffectsTxMethods(ModRuntime& mod, lua_State* L) {
  auto addTxMethod = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  // tx:modify_talent(entity, talent_id_or_name, delta)
  addTxMethod("modify_talent", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
    const int32_t tal = parseTalentArg(ls, 3);
    const int32_t delta = int32_t(luaL_checkinteger(ls, 4));
    r->host->currentTx->addModifyTalent(ent, tal, delta);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:play_vfx(fx_name, origin, target, level?, damage?, damage_type?, is_projectile?)
  addTxMethod("play_vfx", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const auto fx = checkedText(ls, 2);
    const EntityId origin = lua_isnumber(ls, 3) ? EntityId{uint64_t(lua_tonumber(ls, 3))} : EntityId{};
    const EntityId target = lua_isnumber(ls, 4) ? EntityId{uint64_t(lua_tonumber(ls, 4))} : origin;
    const int32_t level = lua_isnumber(ls, 5) ? int32_t(lua_tointeger(ls, 5)) : 0;
    const int32_t dmg   = lua_isnumber(ls, 6) ? int32_t(lua_tointeger(ls, 6)) : 0;
    const int32_t dtype = lua_isnumber(ls, 7) ? int32_t(lua_tointeger(ls, 7)) : 0;
    const bool    proj  = lua_isboolean(ls, 8) && lua_toboolean(ls, 8) != 0;
    r->host->currentTx->addPlayVfx(std::string(fx), origin, target, level, dmg, dtype, proj);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:play_ani(entity, anim_name)
  auto playAniFn = [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
    const auto anim = checkedText(ls, 3);
    r->host->currentTx->addPlayAnim(ent, std::string(anim));
    lua_pushboolean(ls, 1);
    return 1;
    };
  addTxMethod("play_ani", playAniFn);
  addTxMethod("play_anim", playAniFn);

  // tx:standup(entity, force_quick?)
  addTxMethod("standup", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
    const bool quick = lua_isboolean(ls, 3) && lua_toboolean(ls, 3) != 0;
    r->host->currentTx->addStandup(ent, quick);
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:print_screen(msg, pos_x?, pos_y?, font?, time_sec?)
  auto printScreenFn = [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const auto msg = checkedText(ls, 2);
    const int32_t px = lua_isnumber(ls, 3) ? int32_t(lua_tointeger(ls, 3)) : -1;
    const int32_t py = lua_isnumber(ls, 4) ? int32_t(lua_tointeger(ls, 4)) : -1;
    std::string font;
    if(lua_isstring(ls, 5))
      font = std::string(checkedText(ls, 5));
    const int32_t tsec = lua_isnumber(ls, 6) ? int32_t(lua_tointeger(ls, 6)) : 2;
    r->host->currentTx->addPrintScreen(std::string(msg), px, py, std::move(font), tsec);
    lua_pushboolean(ls, 1);
    return 1;
    };
  addTxMethod("print_screen", printScreenFn);
  addTxMethod("print_notice", printScreenFn);

  // tx:show_document(doc_spec_or_item_id)
  addTxMethod("show_document", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    if(lua_type(ls, 2) == LUA_TSTRING) {
      const auto itemId = checkedText(ls, 2);
      const ContentRegistry* reg = r->host->registry();
      const ItemArchetype* arch = reg != nullptr ? reg->findItemBySymbolOrId(itemId) : nullptr;
      if(arch == nullptr || !arch->effects.document.has_value()) {
        lua_pushboolean(ls, 0);
        return 1;
        }
      const IScriptSymbolBridge* bridge = r->host->currentWorld ? r->host->currentWorld->symbolBridge() : nullptr;
      r->host->currentTx->addShowDocument(ItemEffectRuntime::buildDocumentSpec(*arch->effects.document, bridge));
      lua_pushboolean(ls, 1);
      return 1;
      }
    r->host->currentTx->addShowDocument(readDocumentSpec(ls, 2));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:transform_npc(entity, npc_symbol)
  addTxMethod("transform_npc", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
    const auto sym = checkedText(ls, 3);
    r->host->currentTx->addTransformNpc(ent, std::string(sym));
    lua_pushboolean(ls, 1);
    return 1;
    });

  // tx:transform_back(entity)
  addTxMethod("transform_back", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r == nullptr || r->host->currentTx == nullptr)
      luaL_error(ls, "tx expired");
    const EntityId ent{uint64_t(luaL_checknumber(ls, 2))};
    r->host->currentTx->addTransformBack(ent);
    lua_pushboolean(ls, 1);
    return 1;
    });
  }

bool ModHost::hasItemUseEffectHook(std::string_view canonicalItemId) const {
  return hasMatchingHook(effectsIndex, "item.use_effect", canonicalItemId);
  }

bool ModHost::hasExternalItemUseEffectHook(std::string_view canonicalItemId) const {
  return hasMatchingHook(effectsIndex, "item.use_effect", canonicalItemId, true);
  }

bool ModHost::hasItemEquipHook(std::string_view canonicalItemId) const {
  return hasMatchingHook(effectsIndex, "item.equip", canonicalItemId);
  }

bool ModHost::hasItemUnequipHook(std::string_view canonicalItemId) const {
  return hasMatchingHook(effectsIndex, "item.unequip", canonicalItemId);
  }

bool ModHost::hasSpellManaHook(std::string_view canonicalSpellId) const {
  return hasMatchingHook(effectsIndex, "spell.mana", canonicalSpellId);
  }

bool ModHost::hasSpellExecuteHook(std::string_view canonicalSpellId) const {
  return hasMatchingHook(effectsIndex, "spell.execute", canonicalSpellId);
  }

bool ModHost::dispatchItemUseEffect(IWorldAdapter& world, const ItemUseHookInput& in) {
  if(!hasItemUseEffectHook(in.itemId))
    return false;

  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "item.use_effect", in.itemId, targets);
  if(targets.empty())
    return false;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  bool handled = false;
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    bool callRet = false;
    struct ArgPack { const ItemUseHookInput* in; bool* ret; } pack{&in, &callRet};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* L, void* ud) -> int {
        const auto* p = static_cast<ArgPack*>(ud)->in;
        lua_newtable(L);
        lua_pushnumber(L, double(p->actor.raw));
        lua_setfield(L, -2, "actor");
        lua_pushlstring(L, p->itemId.data(), p->itemId.size());
        lua_setfield(L, -2, "item_id");
        lua_pushlstring(L, p->scriptFn.data(), p->scriptFn.size());
        lua_setfield(L, -2, "script_fn");
        lua_pushinteger(L, p->stateIndex);
        lua_setfield(L, -2, "state_index");
        lua_pushboolean(L, p->isPlayer ? 1 : 0);
        lua_setfield(L, -2, "is_player");
        return 1;
        },
      [](lua_State* L, void* ud, int baseIdx) {
        if(lua_isboolean(L, baseIdx))
          *static_cast<ArgPack*>(ud)->ret = (lua_toboolean(L, baseIdx) != 0);
        },
      &pack);
    if(ok && callRet)
      handled = true;
    }
  return handled;
  }

bool ModHost::dispatchItemEquip(IWorldAdapter& world, const ItemEquipHookInput& in) {
  const std::string_view hookName = in.failedAttribute >= 0 ? "item.equip_rejected" :
                                    in.equip ? "item.equip" : "item.unequip";
  if(!hasMatchingHook(effectsIndex, hookName, in.itemId))
    return false;

  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, hookName, in.itemId, targets);
  if(targets.empty())
    return false;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  bool handled = false;
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    bool callRet = false;
    struct ArgPack { const ItemEquipHookInput* in; bool* ret; } pack{&in, &callRet};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* L, void* ud) -> int {
        const auto* p = static_cast<ArgPack*>(ud)->in;
        lua_newtable(L);
        lua_pushnumber(L, double(p->actor.raw));
        lua_setfield(L, -2, "actor");
        lua_pushlstring(L, p->itemId.data(), p->itemId.size());
        lua_setfield(L, -2, "item_id");
        lua_pushlstring(L, p->scriptFn.data(), p->scriptFn.size());
        lua_setfield(L, -2, "script_fn");
        if(p->failedAttribute >= 0) {
          lua_pushstring(L, "attribute");
          lua_setfield(L, -2, "reason");
          lua_pushinteger(L, p->failedAttribute);
          lua_setfield(L, -2, "attribute");
          lua_pushinteger(L, p->requiredValue);
          lua_setfield(L, -2, "required");
          }
        else {
          lua_pushboolean(L, p->equip ? 1 : 0);
          lua_setfield(L, -2, "equip");
          }
        lua_pushboolean(L, p->isPlayer ? 1 : 0);
        lua_setfield(L, -2, "is_player");
        return 1;
        },
      [](lua_State* L, void* ud, int baseIdx) {
        if(lua_isboolean(L, baseIdx))
          *static_cast<ArgPack*>(ud)->ret = (lua_toboolean(L, baseIdx) != 0);
        },
      &pack);
    if(ok && callRet)
      handled = true;
    }
  return handled;
  }

SpellManaHookResult ModHost::evaluateSpellMana(IWorldAdapter& world, const SpellManaHookInput& in) {
  SpellManaHookResult res;
  if(!hasSpellManaHook(in.spellCanonicalId))
    return res;

  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "spell.mana", in.spellCanonicalId, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  ScopeValue<bool>           roScope(inReadOnlyHook, true);

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    struct CtxPack {
      const SpellManaHookInput* in;
      SpellManaHookResult*      out;
      } pack{&in, &res};

    invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* L, void* ud) -> int {
        const auto* p = static_cast<CtxPack*>(ud)->in;
        lua_newtable(L);
        lua_pushnumber(L, double(p->caster.raw));
        lua_setfield(L, -2, "caster");
        lua_pushnumber(L, double(p->target.raw));
        lua_setfield(L, -2, "target");
        lua_pushinteger(L, p->spellId);
        lua_setfield(L, -2, "spell_id");
        lua_pushlstring(L, p->spellCanonicalId.data(), p->spellCanonicalId.size());
        lua_setfield(L, -2, "canonical_id");
        lua_pushlstring(L, p->scriptFn.data(), p->scriptFn.size());
        lua_setfield(L, -2, "script_fn");
        lua_pushinteger(L, p->manaInvested);
        lua_setfield(L, -2, "mana_invested");
        lua_pushinteger(L, p->manaCost);
        lua_setfield(L, -2, "mana_cost");
        lua_pushinteger(L, p->spellLevel);
        lua_setfield(L, -2, "spell_level");
        lua_pushboolean(L, p->isScroll ? 1 : 0);
        lua_setfield(L, -2, "is_scroll");
        lua_pushboolean(L, p->targetSelected ? 1 : 0);
        lua_setfield(L, -2, "target_selected");
        lua_pushboolean(L, p->release ? 1 : 0);
        lua_setfield(L, -2, "release");
        return 1;
        },
      [](lua_State* L, void* ud, int baseIdx) {
        auto* out = static_cast<CtxPack*>(ud)->out;
        if(lua_istable(L, baseIdx)) {
          bool handled = true;
          rawFieldBool(L, baseIdx, "handled", handled);
          if(!handled)
            return;
          out->handled = true;
          lua_rawgetfield(L, baseIdx, "status");
          if(lua_type(L, -1) == LUA_TNUMBER) {
            const double d = lua_tonumber(L, -1);
            if(std::isfinite(d)) {
              out->status    = int32_t(std::llround(d));
              out->hasStatus = true;
              }
            } else if(lua_type(L, -1) == LUA_TSTRING) {
            int32_t parsed = 0;
            if(parseSpellManaStatusString(checkedText(L, -1), parsed)) {
              out->status    = parsed;
              out->hasStatus = true;
              }
            }
          lua_pop(L, 1);
          int64_t tmp = 0;
          if(rawFieldInt(L, baseIdx, "mana_cost", tmp))
            out->manaCost = int32_t(tmp);
          if(rawFieldInt(L, baseIdx, "next_level", tmp))
            out->nextLevel = int32_t(tmp);
          lua_rawgetfield(L, baseIdx, "fx_name");
          if(lua_isstring(L, -1))
            out->fxName = std::string(checkedText(L, -1));
          lua_pop(L, 1);
          } else if(lua_type(L, baseIdx) == LUA_TNUMBER) {
          out->handled   = true;
          out->hasStatus = true;
          out->status    = int32_t(lua_tointeger(L, baseIdx));
          } else if(lua_type(L, baseIdx) == LUA_TSTRING) {
          int32_t parsed = 0;
          if(parseSpellManaStatusString(checkedText(L, -1), parsed)) {
            out->handled   = true;
            out->hasStatus = true;
            out->status    = parsed;
            }
          } else if(lua_isboolean(L, baseIdx) && lua_toboolean(L, baseIdx) != 0) {
          out->handled   = true;
          out->hasStatus = true;
          out->status    = 2; // SPL_SENDCAST
          }
        },
      &pack);
    }
  return res;
  }

bool ModHost::dispatchSpellExecute(IWorldAdapter& world, const SpellExecuteHookInput& in) {
  if(!hasSpellExecuteHook(in.spellCanonicalId))
    return false;

  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "spell.execute", in.spellCanonicalId, targets);
  if(targets.empty())
    return false;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  bool handled = false;
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    bool callRet = false;
    struct ArgPack { const SpellExecuteHookInput* in; bool* ret; } pack{&in, &callRet};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* L, void* ud) -> int {
        const auto* p = static_cast<ArgPack*>(ud)->in;
        lua_newtable(L);
        lua_pushnumber(L, double(p->caster.raw));
        lua_setfield(L, -2, "caster");
        lua_pushnumber(L, double(p->target.raw));
        lua_setfield(L, -2, "target");
        lua_pushinteger(L, p->spellId);
        lua_setfield(L, -2, "spell_id");
        lua_pushlstring(L, p->spellCanonicalId.data(), p->spellCanonicalId.size());
        lua_setfield(L, -2, "canonical_id");
        lua_pushlstring(L, p->scriptFn.data(), p->scriptFn.size());
        lua_setfield(L, -2, "script_fn");
        lua_pushinteger(L, p->manaInvested);
        lua_setfield(L, -2, "mana_invested");
        lua_pushinteger(L, p->spellLevel);
        lua_setfield(L, -2, "spell_level");
        lua_pushboolean(L, p->isScroll ? 1 : 0);
        lua_setfield(L, -2, "is_scroll");
        return 1;
        },
      [](lua_State* L, void* ud, int baseIdx) {
        if(lua_isboolean(L, baseIdx))
          *static_cast<ArgPack*>(ud)->ret = (lua_toboolean(L, baseIdx) != 0);
        },
      &pack);
    if(ok && callRet)
      handled = true;
    }
  return handled;
  }

bool ModHost::hasRoutineEnterHookFor(std::string_view stateId) const {
  if(!hasRoutineEnterHook())
    return false;
  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "routine.enter", stateId, targets);
  return !targets.empty();
  }

bool ModHost::hasRoutineExitHookFor(std::string_view stateId) const {
  if(!hasRoutineExitHook())
    return false;
  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "routine.exit", stateId, targets);
  return !targets.empty();
  }

RoutineLifecycleHookResult ModHost::evaluateRoutineEnter(IWorldAdapter& world,
                                                         const RoutineLifecycleHookInput& in) {
  RoutineLifecycleHookResult res;
  if(!hasRoutineEnterHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "routine.enter", in.stateId, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    struct ArgPack { const RoutineLifecycleHookInput* in; RoutineLifecycleHookResult* out; } pack{&in, &res};
    invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* L, void* ud) -> int {
        const auto* p = static_cast<ArgPack*>(ud)->in;
        lua_newtable(L);
        lua_pushnumber(L, double(p->entity.raw));
        lua_setfield(L, -2, "entity");
        lua_pushlstring(L, p->npcSymbol.data(), p->npcSymbol.size());
        lua_setfield(L, -2, "npc_symbol");
        lua_pushlstring(L, p->stateId.data(), p->stateId.size());
        lua_setfield(L, -2, "state_id");
        lua_pushlstring(L, p->waypoint.data(), p->waypoint.size());
        lua_setfield(L, -2, "waypoint");
        lua_pushinteger(L, p->hour);
        lua_setfield(L, -2, "hour");
        lua_pushinteger(L, p->minute);
        lua_setfield(L, -2, "minute");
        return 1;
        },
      [](lua_State* L, void* ud, int baseIdx) {
        auto* out = static_cast<ArgPack*>(ud)->out;
        if(lua_istable(L, baseIdx)) {
          out->handled = true;
          lua_getfield(L, baseIdx, "cancel");
          if(lua_isboolean(L, -1) && lua_toboolean(L, -1) != 0)
            out->cancel = true;
          lua_pop(L, 1);
          lua_getfield(L, baseIdx, "next_state");
          if(lua_isstring(L, -1))
            out->nextState = std::string(checkedText(L, -1));
          lua_pop(L, 1);
          } else if(lua_isboolean(L, baseIdx) && lua_toboolean(L, baseIdx) == 0) {
          out->handled = true;
          out->cancel  = true;
          }
        },
      &pack);
    }
  return res;
  }

RoutineLifecycleHookResult ModHost::evaluateRoutineExit(IWorldAdapter& world,
                                                        const RoutineLifecycleHookInput& in) {
  RoutineLifecycleHookResult res;
  if(!hasRoutineExitHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectMatchingHooks(effectsIndex, "routine.exit", in.stateId, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    struct ArgPack { const RoutineLifecycleHookInput* in; RoutineLifecycleHookResult* out; } pack{&in, &res};
    invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* L, void* ud) -> int {
        const auto* p = static_cast<ArgPack*>(ud)->in;
        lua_newtable(L);
        lua_pushnumber(L, double(p->entity.raw));
        lua_setfield(L, -2, "entity");
        lua_pushlstring(L, p->npcSymbol.data(), p->npcSymbol.size());
        lua_setfield(L, -2, "npc_symbol");
        lua_pushlstring(L, p->stateId.data(), p->stateId.size());
        lua_setfield(L, -2, "state_id");
        lua_pushlstring(L, p->waypoint.data(), p->waypoint.size());
        lua_setfield(L, -2, "waypoint");
        lua_pushinteger(L, p->hour);
        lua_setfield(L, -2, "hour");
        lua_pushinteger(L, p->minute);
        lua_setfield(L, -2, "minute");
        return 1;
        },
      [](lua_State* L, void* ud, int baseIdx) {
        auto* out = static_cast<ArgPack*>(ud)->out;
        if(lua_istable(L, baseIdx)) {
          out->handled = true;
          lua_getfield(L, baseIdx, "next_state");
          if(lua_isstring(L, -1))
            out->nextState = std::string(checkedText(L, -1));
          lua_pop(L, 1);
          }
        },
      &pack);
    }
  return res;
  }

} // namespace modkit
