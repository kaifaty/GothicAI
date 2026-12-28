#include "modhost_internal.h"

#include <chrono>

namespace modkit {
namespace {

std::string key(lua_State* L,int index) {
  luaL_checktype(L,index,LUA_TSTRING);
  auto name=detail::checkedText(L,index);
  if(name.empty() || name.size()>128 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=std::string_view::npos)
    luaL_error(L,"invalid component field or event name");
  return std::string(name);
  }

uint32_t integer(lua_State* L,int index) {
  luaL_checktype(L,index,LUA_TNUMBER);
  const double n=lua_tonumber(L,index);
  if(n<1 || n>UINT32_MAX || std::trunc(n)!=n)
    luaL_error(L,"expected a positive 32-bit integer");
  return uint32_t(n);
  }

ItemPropValue scalar(lua_State* L,int index) {
  ItemPropValue value;
  if(!detail::readLuaPropValue(L,index,value) || (value.index()==3 && std::get<3>(value).size()>4096))
    luaL_error(L,"expected a bounded scalar component field");
  return value;
  }

template<class Fn>
void entries(lua_State* L,int index,Fn fn) {
  luaL_checktype(L,index,LUA_TTABLE);
  index=lua_absindex(L,index);
  lua_pushnil(L);
  while(lua_next(L,index)) {
    luaL_checktype(L,-2,LUA_TSTRING);
    fn();
    lua_pop(L,1);
    }
  }

void pushFields(lua_State* L,const ComponentFields& fields) {
  lua_newtable(L);
  for(const auto& [name,value]:fields) {
    detail::pushPropValue(L,value);
    lua_rawsetfield(L,-2,name.c_str());
    }
  lua_setreadonly(L,-1,true);
  }

}

void ModHost::bindComponents(ModRuntime& mod,lua_State* L) {
  lua_newtable(L);
  lua_pushlightuserdata(L,&mod);
  lua_pushcclosure(L,[](lua_State* s)->int {
    auto& rt=*detail::runtimeFromUpvalue(s);
    const auto id=detail::checkedText(s,1);
    if(!rt.definingComponents || !ContentRegistry::isValidCanonicalId(id) ||
       id.substr(0,id.find(':'))!=rt.manifest.id || rt.behaviors.contains(std::string(id)))
      luaL_error(s,"invalid, foreign or duplicate component type");
    ModRuntime::Behavior behavior;
    auto& type=*behavior.type;
    type.id=id;
    type.owner=rt.manifest.id;
    entries(s,2,[&] {
      const auto name=key(s,-2);
      if(name=="version") type.version=integer(s,-1);
      else if(name=="config" || name=="state") {
        auto& defaults=name=="config" ? type.config : type.state;
        entries(s,-1,[&]{ defaults.emplace(key(s,-2),scalar(s,-1)); });
        }
      else if(name=="commands") {
        entries(s,-1,[&] {
          luaL_checktype(s,-1,LUA_TBOOLEAN);
          const auto command=key(s,-2);
          if(command=="open_door") type.openDoor=lua_toboolean(s,-1)!=0;
          else if(command=="after") type.schedule=lua_toboolean(s,-1)!=0;
          else luaL_error(s,"unknown component command");
          });
        }
      else if(name=="events") {
        entries(s,-1,[&] {
          luaL_checktype(s,-1,LUA_TFUNCTION);
          type.events.insert(key(s,-2));
          });
        }
      else if(name=="placements") {
        entries(s,-1,[&] {
          const auto path=detail::checkedText(s,-2);
          if(path.empty() || path.size()>1024) luaL_error(s,"invalid placement key");
          auto& values=type.placements[std::string(path)];
          entries(s,-1,[&]{ values.emplace(key(s,-2),scalar(s,-1)); });
          });
        }
      else luaL_error(s,"unknown component declaration field");
      });
    if(!type.version || type.events.empty() || type.placements.empty())
      luaL_error(s,"component requires version, events and placements");
    for(auto& [path,values]:type.placements) {
      for(const auto& [name,value]:values) {
        const auto it=type.config.find(name);
        if(it==type.config.end() || it->second.index()!=value.index())
          luaL_error(s,"unknown component setting or wrong type");
        }
      values.insert(type.config.begin(),type.config.end());
      }
    // Register the package's functions only after the complete schema is valid.
    lua_rawgetfield(s,2,"events");
    entries(s,-1,[&]{ behavior.handlers.emplace(key(s,-2),lua_ref(s,-1)); });
    rt.behaviors.emplace(std::string(id),std::move(behavior));
    return 0;
    },"components.define",1);
  lua_setfield(L,-2,"define");
  lua_setreadonly(L,-1,true);
  lua_setglobal(L,"components");
  }

std::vector<std::shared_ptr<const ComponentType>> ModHost::componentTypes() const {
  std::vector<std::shared_ptr<const ComponentType>> result;
  for(const auto& mod:mods)
    for(const auto& [id,behavior]:mod->behaviors)
      result.push_back(behavior.type);
  return result;
  }

struct ModHost::ComponentFrame {
  const ComponentCall& call;
  TxPlan plan;
  bool started=false, writing=false, complete=false, invalid=false;
  unsigned commands=0;

  template<class Fn>
  static int write(lua_State* L,Fn append) {
    auto* frame=detail::runtimeFromUpvalue(L)->host->componentFrame;
    if(!frame || frame->invalid) luaL_error(L,"inactive component transaction");
    // A script may catch a command error with pcall. Keep the plan invalid
    // until the command and all its argument checks have succeeded.
    frame->invalid=true;
    if(!frame->writing || ++frame->commands>64)
      luaL_error(L,"inactive component transaction or command limit exceeded");
    append(frame->plan);
    frame->invalid=false;
    return 0;
    }
  };

int ModHost::componentTransaction(lua_State* L) {
  auto* rt=detail::runtimeFromUpvalue(L);
  auto& frame=*rt->host->componentFrame;
  if(frame.started) {
    frame.invalid=true;
    luaL_error(L,"only one transaction per component event");
    }
  frame.started=true;
  luaL_checktype(L,1,LUA_TFUNCTION);
  lua_pushvalue(L,1);
  lua_newtable(L);
  auto method=[&](const char* name,lua_CFunction fn) {
    lua_pushlightuserdata(L,rt);
    lua_pushcclosure(L,fn,name,1);
    lua_setfield(L,-2,name);
    };
  method("set_field",[](lua_State* s)->int {
    return ComponentFrame::write(s,[&](TxPlan& plan) {
      plan.addSetState(key(s,2),scalar(s,3));
      });
    });
  method("open_door",[](lua_State* s)->int {
    return ComponentFrame::write(s,[&](TxPlan& plan) {
      if(lua_gettop(s)!=1) luaL_error(s,"open_door only targets the owning entity");
      plan.addOpenDoor();
      });
    });
  method("after",[](lua_State* s)->int {
    return ComponentFrame::write(s,[&](TxPlan& plan) {
      const auto value=lua_isnoneornil(s,4) ? std::string_view{} : detail::checkedText(s,4);
      if(value.size()>4096) luaL_error(s,"component payload too large");
      plan.addComponentTimer(key(s,2),integer(s,3),std::string(value));
      });
    });
  frame.writing=true;
  const int status=lua_pcall(L,1,0,0);
  frame.writing=false;
  if(status!=LUA_OK) lua_error(L);
  frame.complete=true;
  lua_pushboolean(L,1);
  return 1;
  }

bool ModHost::invokeComponent(const ComponentCall& call,ComponentUpdate& update,std::string& error) {
  for(const auto& mod:mods) {
    if(mod->manifest.id!=call.type.owner || !mod->enabled) continue;
    const auto found=mod->behaviors.find(call.type.id);
    if(found==mod->behaviors.end()) break;
    const auto& behavior=found->second;
    // A code-only reload may replace the Lua closure, never a live schema.
    if(&call.type!=behavior.type.get() && call.type!=*behavior.type) break;
    const auto handler=behavior.handlers.find(call.event);
    if(handler==behavior.handlers.end() || componentFrame) break;
    ComponentFrame frame{call,TxPlan(call.type.owner)};
    detail::ScopeValue<ComponentFrame*> context(componentFrame,&frame);
    detail::ScopeValue<bool> readOnly(inReadOnlyHook,true);
    const auto start=std::chrono::steady_clock::now();
    const bool ok=invokeProtected(*mod,handler->second,0,config.cpuBudgetUs,[](lua_State* L,void* data) {
      const auto& c=static_cast<ComponentFrame*>(data)->call;
      lua_newtable(L);
      const auto text=[&](const char* key,std::string_view value) {
        lua_pushlstring(L,value.data(),value.size());
        lua_rawsetfield(L,-2,key);
        };
      text("entity",std::to_string(c.entity.raw));
      text("component",c.type.id);
      text("event",c.event);
      text("value",c.value);
      text("emitter",c.emitter);
      lua_pushboolean(L,c.reverse); lua_rawsetfield(L,-2,"reverse");
      lua_pushnumber(L,double(c.time)); lua_rawsetfield(L,-2,"time_ms");
      pushFields(L,c.config); lua_rawsetfield(L,-2,"config");
      pushFields(L,c.state); lua_rawsetfield(L,-2,"state");
      return 1;
      },nullptr,&frame);
    if(!ok) {
      error=mod->lastError;
      return false;
      }
    if(std::chrono::steady_clock::now()-start>std::chrono::microseconds(config.cpuBudgetUs)) {
      error="CPU budget exceeded";
      recordFault(*mod,error);
      return false;
      }
    if(frame.invalid || (frame.started && !frame.complete)) {
      error="aborted component transaction";
      return false;
      }
    return frame.plan.stageComponent(call.type,update,error);
    }
  error="component handler unavailable";
  return false;
  }

}
