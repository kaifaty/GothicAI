#include "packagehost.h"

#include "hotkey.h"
#include "manifest.h"
#include "packagecommand.h"
#include "scriptpaths.h"
#include "scriptvalue.h"

#include <fstream>
#include <iterator>

using namespace modkit;

struct PackageHost::Runtime {
  PackageHost& host;
  ScriptVm vm;
  ModManifest manifest;
  std::filesystem::path root;
  PackageState state;
  std::map<std::string,std::string> keys;
  std::vector<int> handlers;
  std::vector<PackageCommand> pending;
  bool running = false;
  const void* transaction = nullptr;

  explicit Runtime(PackageHost& owner) : host(owner) {}

  static Runtime& self(lua_State* L) {
    return *static_cast<Runtime*>(lua_touserdata(L,lua_upvalueindex(1)));
    }

  static int registerKey(lua_State* L) {
    auto& rt = self(L);
    if(rt.running)
      luaL_error(L, "hotkeys must be registered during startup");
    luaL_checktype(L,1,LUA_TTABLE);
    lua_getfield(L,1,"id");
    lua_getfield(L,1,"default_key");
    const auto id = detail::checkedText(L,-2);
    const auto key = normalizeModHotkey(detail::checkedText(L,-1));
    std::string full, local;
    if(key.empty() || !qualifyModKey(rt.manifest.id,id,full,local) ||
       rt.keys.size()>=MaxHotkeysPerMod || rt.keys.contains(key))
      luaL_error(L,"invalid, duplicate or excessive hotkey");
    for(auto& entry:rt.keys)
      if(entry.second==full)
        luaL_error(L,"duplicate hotkey id");
    rt.keys.emplace(key,full);
    lua_pushboolean(L,1);
    return 1;
    }

  struct Hotkey {
    const char* key;
    const char* id;
    const char* mod;
    };

  // Event allocation and the handler share one protected call and CPU budget.
  static int invokeHotkey(lua_State* L) {
    const auto* event = static_cast<const Hotkey*>(lua_tolightuserdata(L,1));
    if(!event)
      luaL_error(L,"missing hotkey context");
    lua_pop(L,1);
    lua_pushvalue(L,lua_upvalueindex(1));
    lua_createtable(L,0,3);
    lua_pushstring(L,event->key);
    lua_setfield(L,-2,"key");
    lua_pushstring(L,event->id);
    lua_setfield(L,-2,"hotkey_id");
    lua_pushstring(L,event->mod);
    lua_setfield(L,-2,"mod_id");
    lua_call(L,1,0);
    return 0;
    }

  static int subscribe(lua_State* L) {
    auto& rt = self(L);
    if(rt.running || detail::checkedText(L,1)!="modkit:hotkey")
      luaL_error(L,"expected a modkit:hotkey subscription during startup");
    luaL_checktype(L,2,LUA_TFUNCTION);
    lua_pushvalue(L,2);
    lua_pushcclosure(L,invokeHotkey,"modkit:hotkey",1);
    rt.handlers.push_back(lua_ref(L,-1));
    return 0;
    }

  static int get(lua_State* L) {
    auto& rt = self(L);
    auto value = rt.state.get(rt.manifest.id,detail::checkedText(L,1));
    if(value)
      detail::pushPropValue(L,*value);
    else
      lua_pushnil(L);
    return 1;
    }

  static int stage(lua_State* L) {
    auto& rt = self(L);
    if(!rt.transaction || rt.transaction!=lua_topointer(L,1) || !lua_rawequal(L,1,lua_upvalueindex(2)))
      luaL_error(L,"transaction expired");
    if(lua_toboolean(L,lua_upvalueindex(3))) {
      const auto hour = luaL_checkinteger(L,2);
      const auto minute = luaL_optinteger(L,3,0);
      rt.pending.push_back({PackageCommand::SetTime{hour,minute}});
      }
    else {
      auto key = detail::checkedText(L,2);
      ItemPropValue value;
      if(!detail::readLuaPropValue(L,3,value))
        luaL_error(L,"tx:set_state: value must be scalar");
      rt.pending.push_back({PackageCommand::SetState{std::string(key),std::move(value)}});
      }
    lua_pushboolean(L,1);
    return 1;
    }

  bool setTime(int32_t hour, int32_t minute) {
    host.onSetTime(hour,minute);
    return true;
    }

  static int unknownCommand(lua_State* L) {
    luaL_error(L,"Unsupported transaction operation: tx:%s",luaL_checkstring(L,2));
    }

  static int transact(lua_State* L) {
    auto& rt = self(L);
    if(!rt.running || rt.transaction)
      luaL_error(L,"transaction outside event or nested transaction");
    luaL_checktype(L,1,LUA_TFUNCTION);
    lua_settop(L,1);
    lua_newtable(L);
    for(bool time:{false,true}) {
      lua_pushlightuserdata(L,&rt);
      lua_pushvalue(L,-2);
      lua_pushboolean(L,time);
      const auto name = time ? "set_time" : "set_state";
      lua_pushcclosure(L,stage,name,3);
      lua_setfield(L,-2,name);
      }
    lua_newtable(L);
    lua_pushcfunction(L,unknownCommand,"transaction.__index");
    lua_setfield(L,-2,"__index");
    lua_setmetatable(L,-2);
    rt.pending.clear();
    rt.transaction = lua_topointer(L,-1);
    const int status = lua_pcall(L,1,0,0);
    rt.transaction = nullptr;
    if(status!=LUA_OK) {
      rt.pending.clear();
      lua_error(L);
      }
    std::string error;
    for(auto& op:rt.pending) {
      if(!op.validate(error))
        luaL_error(L,"%s",error.c_str());
      if(std::holds_alternative<PackageCommand::SetTime>(op.action) && !rt.host.onSetTime)
        luaL_error(L,"set_time requires a scene clock");
      }
    for(auto& op:rt.pending)
      if(!op.apply(rt,rt.state,rt.manifest.id,error))
        luaL_error(L,"%s",error.c_str());
    rt.pending.clear();
    lua_pushboolean(L,1);
    return 1;
    }

  bool start(std::string& error) {
    auto* L = vm.open();
    if(!L) {
      error = "Cannot create package VM";
      return false;
      }
    auto bind = [&](const char* table, const char* method, lua_CFunction fn) {
      lua_newtable(L);
      lua_pushlightuserdata(L,this);
      lua_pushcclosure(L,fn,method,1);
      lua_setfield(L,-2,method);
      lua_setglobal(L,table);
      };
    bind("ui","register_hotkey",registerKey);
    bind("events","on",subscribe);
    bind("state","get",get);
    bind("world","transaction",transact);
    std::vector<std::filesystem::path> scripts;
    if(!resolveModScriptPaths(root,manifest,scripts,error))
      return false;
    for(const auto& path:scripts) {
      const auto script = path.lexically_relative(root).generic_string();
      std::ifstream file(path,std::ios::binary);
      if(!file) {
        error = "Cannot read "+script;
        return false;
        }
      const std::string source{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
      int status = vm.load(source,script);
      if(status==LUA_OK)
        status = host.watchdog.pcall(L,0,0,ScriptVm::InitBudgetUs);
      if(status!=LUA_OK) {
        error = detail::popLuaError(L,status);
        return false;
        }
      }
    return true;
    }
  };

PackageHost::PackageHost() : game(std::make_unique<Runtime>(*this)) {}
PackageHost::~PackageHost() = default;

bool PackageHost::loadGame(const std::filesystem::path& directory, std::string& error) {
  auto next = std::make_unique<Runtime>(*this);
  std::error_code ec;
  next->root = std::filesystem::canonical(directory,ec);
  if(ec) {
    error = "Missing package directory";
    return false;
    }
  std::ifstream file(next->root/"mod.json",std::ios::binary);
  const std::string json{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
  auto& m = next->manifest;
  if(!parseManifestJson(json,m,error))
    return false;
  if(m.kind!=ModKind::Game || !m.dependencies.empty() || !m.dataFiles.empty() ||
     !m.patchFiles.empty() || !m.uiFiles.empty() || !m.permissions.empty() ||
     !m.game->rulesFile.empty() || !m.game->aiPack.empty() || m.game->playerArchetype!="@none") {
    error = "Expected a standalone script-only game without RPG services";
    return false;
    }
  next->state.setSchema(m.id,m.stateSchema);
  if(!next->start(error))
    return false;
  game = std::move(next);
  return true;
  }

bool PackageHost::reload(std::string& error) {
  auto next = std::make_unique<Runtime>(*this);
  next->root = game->root;
  next->manifest = game->manifest;
  next->state = game->state;
  if(!next->start(error))
    return false;
  game = std::move(next);
  return true;
  }

bool PackageHost::dispatchHotkey(std::string_view key, std::string& error) {
  error.clear();
  auto found = game->keys.find(normalizeModHotkey(key));
  if(found==game->keys.end())
    return false;
  auto* L = game->vm.state();
  Runtime::Hotkey event{found->first.c_str(),found->second.c_str(),game->manifest.id.c_str()};
  for(int ref:game->handlers) {
    if(!lua_checkstack(L,2)) {
      error = "not enough memory";
      return false;
      }
    lua_getref(L,ref);
    lua_pushlightuserdata(L,&event);
    game->running = true;
    const int status = watchdog.pcall(L,1,0,ScriptVm::CpuBudgetUs);
    game->running = false;
    if(status!=LUA_OK) {
      error = detail::popLuaError(L,status);
      return false;
      }
    }
  return true;
  }

const ModManifest& PackageHost::manifest() const {
  return game->manifest;
  }

const PackageState& PackageHost::state() const {
  return game->state;
  }

void PackageHost::save(SaveArchive& out) const {
  game->state.save(out);
  }

bool PackageHost::load(SaveArchive& in, std::string& error) {
  PackageState next;
  const auto& m = game->manifest;
  if(!next.load(in,{m.id},error))
    return false;
  if(!next.bucket(m.id) || next.schemaOf(m.id)!=m.stateSchema) {
    error = "Missing or incompatible game state";
    return false;
    }
  game->state = std::move(next);
  return true;
  }
