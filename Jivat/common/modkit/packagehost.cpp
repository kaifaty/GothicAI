#include "packagehost.h"

#include "hotkey.h"
#include "manifest.h"
#include "packagecommand.h"
#include "scriptpaths.h"
#include "scriptvalue.h"
#include "savearchive.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>

using namespace modkit;

namespace {
constexpr int MaxLines = 4;
constexpr size_t MaxText = 256;

bool validText(std::string_view text) {
  return text.size()<=MaxText && text.find_first_of("\r\n\0",0,3)==std::string_view::npos && GothicText::valid(text);
  }

std::string textField(lua_State* L, int index, const char* field, const char* fallback = nullptr) {
  lua_rawgetfield(L,index,field);
  if(lua_isnil(L,-1) && fallback!=nullptr) {
    lua_pop(L,1);
    return std::string(fallback);
    }
  if(lua_type(L,-1)!=LUA_TSTRING)
    luaL_error(L,"Expected string field '%s'",field);
  size_t size = 0;
  const char* text = lua_tolstring(L,-1,&size);
  if(!validText({text,size}))
    luaL_error(L,"Expected single-line UTF-8 of at most 256 bytes for '%s'",field);
  std::string value(text,size);
  lua_pop(L,1);
  return value;
  }

void checkFields(lua_State* L, int index, std::initializer_list<std::string_view> names) {
  luaL_checktype(L,index,LUA_TTABLE);
  lua_pushnil(L);
  while(lua_next(L,index)) {
    if(lua_type(L,-2)!=LUA_TSTRING)
      luaL_error(L,"tx:set_hud: expected named fields");
    const auto key = detail::checkedText(L,-2);
    if(std::find(names.begin(),names.end(),key)==names.end())
      luaL_error(L,"tx:set_hud: unsupported field '%s'",key.data());
    lua_pop(L,1);
    }
  }

struct TextHud {
  std::string id, title;
  std::vector<std::string> lines;

  static TextHud parse(lua_State* L, const std::string& owner) {
    if(lua_gettop(L)!=2)
      luaL_error(L,"tx:set_hud: expected one HUD spec");
    checkFields(L,2,{"id","title","body"});
    TextHud hud;
    std::string local;
    if(!qualifyModKey(owner,textField(L,2,"id"),hud.id,local) || hud.id.size()>MaxText)
      luaL_error(L,"tx:set_hud: invalid widget id");
    hud.title = textField(L,2,"title","");
    lua_rawgetfield(L,2,"body");
    luaL_checktype(L,3,LUA_TTABLE);
    const int count = lua_objlen(L,3);
    if(count<1 || count>MaxLines)
      luaL_error(L,"tx:set_hud: expected 1 to 4 text nodes");
    lua_pushnil(L);
    while(lua_next(L,3)) {
      const auto key = lua_tonumber(L,-2);
      if(lua_type(L,-2)!=LUA_TNUMBER || key<1 || key>count || key!=std::floor(key))
        luaL_error(L,"tx:set_hud: body must be an array");
      lua_pop(L,1);
      }
    for(int i=1;i<=count;++i) {
      lua_rawgeti(L,3,i);
      checkFields(L,4,{"type","text"});
      if(textField(L,4,"type")!="text")
        luaL_error(L,"tx:set_hud: only text nodes are supported");
      hud.lines.push_back(textField(L,4,"text"));
      lua_pop(L,1);
      }
    return hud;
    }

  bool load(SaveArchive& in, const std::string& owner) {
    const auto size = in.entrySize("mods/hud");
    if(!size)
      return true; // Older slots and games without a HUD.
    if(*size>(MaxLines+2)*(MaxText+sizeof(uint32_t))+sizeof(uint32_t) || !in.setEntry("mods/hud"))
      return false;
    // Bound the archive's string and array lengths before allocating.
    auto readText = [&](std::string& text) {
      uint32_t length = 0;
      in.read(length);
      if(length>MaxText)
        return false;
      text.resize(length);
      if(length>0)
        in.readBytes(text.data(),length);
      return validText(text);
      };
    if(!readText(id) || !isValidCanonicalId(id) || !id.starts_with(owner+":") || !readText(title))
      return false;
    uint32_t count = 0;
    in.read(count);
    if(count<1 || count>MaxLines)
      return false;
    lines.resize(count);
    return std::all_of(lines.begin(),lines.end(),readText);
    }
  };
}

struct PackageHost::Runtime {
  PackageHost& host;
  ScriptVm vm;
  ModManifest manifest;
  std::filesystem::path root;
  PackageState state;
  std::map<std::string,std::string> keys, labels;
  TextHud hud;
  std::optional<TextHud> pendingHud;
  bool invalidHud = false;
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
    rt.labels.emplace(key,textField(L,1,"label",local.c_str()));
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

  enum Command { SetState, SetTime, SetHud };

  static int stage(lua_State* L) {
    auto& rt = self(L);
    if(!rt.transaction || rt.transaction!=lua_topointer(L,1) || !lua_rawequal(L,1,lua_upvalueindex(2)))
      luaL_error(L,"transaction expired");
    const int command = lua_tointeger(L,lua_upvalueindex(3));
    if(command==SetHud) {
      // A script may catch a validation error with pcall. Never commit that transaction.
      if(rt.invalidHud)
        luaL_error(L,"tx:set_hud: invalid transaction");
      rt.invalidHud = true;
      auto hud = TextHud::parse(L,rt.manifest.id);
      const auto& id = rt.pendingHud ? rt.pendingHud->id : rt.hud.id;
      if(!id.empty() && id!=hud.id)
        luaL_error(L,"tx:set_hud: only one widget is supported");
      rt.pendingHud = std::move(hud);
      rt.invalidHud = false;
      }
    else if(command==SetTime) {
      const auto hour = luaL_checkinteger(L,2);
      const auto minute = luaL_optinteger(L,3,0);
      rt.pending.push_back({PackageCommand::SetTime{hour,minute}});
      }
    else {
      auto key = detail::checkedText(L,2);
      ItemPropValue value;
      if(!detail::readLuaPropValue(L,3,value))
        luaL_error(L,"tx:set_state: value must be scalar");
      rt.pending.push_back({PackageCommand::SetState{std::string(key),std::move(value),{}}});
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
    auto bind = [&](const char* name, Command command) {
      lua_pushlightuserdata(L,&rt);
      lua_pushvalue(L,-2);
      lua_pushinteger(L,command);
      lua_pushcclosure(L,stage,name,3);
      lua_setfield(L,-2,name);
      };
    bind("set_state",SetState);
    bind("set_time",SetTime);
    bind("set_hud",SetHud);
    lua_newtable(L);
    lua_pushcfunction(L,unknownCommand,"transaction.__index");
    lua_setfield(L,-2,"__index");
    lua_setmetatable(L,-2);
    rt.pending.clear();
    rt.pendingHud.reset();
    rt.invalidHud = false;
    rt.transaction = lua_topointer(L,-1);
    const int status = lua_pcall(L,1,0,0);
    rt.transaction = nullptr;
    if(status!=LUA_OK) {
      rt.pending.clear();
      rt.pendingHud.reset();
      lua_error(L);
      }
    if(rt.invalidHud)
      luaL_error(L,"tx:set_hud: invalid transaction");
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
    if(rt.pendingHud)
      rt.hud = std::move(*rt.pendingHud);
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
  next->hud = game->hud;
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

const std::string& PackageHost::hudTitle() const {
  return game->hud.title;
  }

const std::vector<std::string>& PackageHost::hudLines() const {
  return game->hud.lines;
  }

const std::map<std::string,std::string>& PackageHost::hotkeyLabels() const {
  return game->labels;
  }

void PackageHost::save(SaveArchive& out) const {
  game->state.save(out);
  const auto& hud = game->hud;
  if(!hud.id.empty()) {
    out.setEntry("mods/hud");
    out.write(hud.id,hud.title,hud.lines);
    }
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
  TextHud hud;
  if(!hud.load(in,m.id)) {
    error = "Invalid saved HUD";
    return false;
    }
  game->hud = std::move(hud);
  game->state = std::move(next);
  return true;
  }
