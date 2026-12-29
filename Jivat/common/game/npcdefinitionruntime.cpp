#include "npcdefinitionruntime.h"

#include "npcloadprobe.h"

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_set>

namespace {
using Prepared = NativeBaseCatalog::NpcConstructorType;
using Value = NpcDefinitions::Value;
using Kind = Value::Kind;

template<class Find>
Value resolveValue(Value value, const Find& find) {
  if(value.kind==Kind::Symbol) {
    const auto id=find(value.text);
    if(!id) throw std::runtime_error("unknown symbol "+value.text);
    value.integer=int32_t(*id);
    value.text.clear();
    }
  return value;
  }

void checkValue(const Value& value, Prepared type) {
  bool ok=false;
  switch(type) {
    case Prepared::String:   ok=value.kind==Kind::String; break;
    case Prepared::Float:    ok=value.kind==Kind::Float; break;
    case Prepared::Instance: ok=value.kind==Kind::Self || value.kind==Kind::Symbol || value.kind==Kind::Null; break;
    case Prepared::Integer:
    case Prepared::Function: ok=value.kind==Kind::Int || value.kind==Kind::Symbol || value.kind==Kind::Null; break;
    }
  if(!ok) throw std::runtime_error("value type differs from script binding");
  }
}

bool NpcDefinitionRuntime::enabled() {
  const auto* value=std::getenv("JIVAT_NPC_RECORDS");
  return value==nullptr || std::strcmp(value,"0")!=0;
  }

NpcDefinitionRuntime::Definitions NpcDefinitionRuntime::load(const std::filesystem::path& base,
                                                            const NativeBaseCatalog::Selection& catalog,
                                                            std::string_view sha256) {
  const auto library=NpcDefinitions::read(base,sha256);
  std::map<std::string_view,uint32_t,std::less<>> npcs,refs;
  for(const auto& npc : catalog.identities.npcs)
    npcs.emplace(npc.name,npc.id);
  for(const auto& item : catalog.identities.items)
    refs.emplace(item.name,item.id);
  for(const auto& state : catalog.states)
    refs.emplace(state.name,state.id);
  for(const auto& routine : catalog.routines)
    refs.emplace(routine.name,routine.id);
  std::map<std::string_view,const NativeBaseCatalog::InitialRow*,std::less<>> globals;
  for(const auto& row : catalog.initialState)
    if(NpcDefinitions::isPlayerTalentArray(row.name))
      globals.emplace(row.name,&row);
  const auto symbolId=[&](std::string_view name) -> std::optional<uint32_t> {
    const auto entry=refs.find(name);
    return entry!=refs.end() ? std::optional(entry->second) : std::nullopt;
    };

  Definitions definitions;
  for(const auto& [name,record] : library.npcs) {
    try {
      const auto npc=npcs.find(name);
      if(npc==npcs.end())
        throw std::runtime_error("unknown NPC identity");
      std::vector<Step> steps;
      steps.reserve(record.steps.size());
      for(const auto& step : record.steps) {
        if(const auto* field=std::get_if<NpcDefinitions::Field>(&step)) {
          const auto entry=catalog.npcConstructor.members.find(field->binding);
          if(entry==catalog.npcConstructor.members.end() || field->index>=entry->second.count)
            throw std::runtime_error("invalid NPC field "+field->binding+"["+std::to_string(field->index)+"]");
          checkValue(field->value,entry->second.type);
          steps.emplace_back(Field{entry->second.id,field->binding,field->index,resolveValue(field->value,symbolId)});
          }
        else if(const auto* write=std::get_if<NpcDefinitions::GlobalIntWrite>(&step)) {
          const auto entry=globals.find(write->binding);
          const auto* values=entry==globals.end() ? nullptr : std::get_if<std::vector<int32_t>>(&entry->second->value);
          if(NativeBaseCatalog::gameProfile(sha256)==nullptr || !NpcDefinitions::writesPlayerTalents(name) ||
             !values || write->index>=values->size())
            throw std::runtime_error("invalid NPC global write "+write->binding+"["+std::to_string(write->index)+"]");
          steps.emplace_back(GlobalIntWrite{entry->second->id,write->index,write->value});
          }
        else {
          const auto& call=std::get<NpcDefinitions::Call>(step);
          const auto entry=catalog.npcConstructor.calls.find(call.function);
          if(entry==catalog.npcConstructor.calls.end() || entry->second.deferred!=call.deferred ||
             entry->second.parameters.size()!=call.args.size())
            throw std::runtime_error("invalid NPC constructor call "+call.function);
          Call resolved;
          resolved.function=entry->second.id;
          resolved.name=call.function;
          resolved.deferred=call.deferred;
          resolved.args.reserve(call.args.size());
          for(size_t i=0;i<call.args.size();++i) {
            const auto type=entry->second.parameters[i];
            checkValue(call.args[i],type);
            resolved.args.push_back({resolveValue(call.args[i],symbolId),type,{}});
            }
          steps.emplace_back(std::move(resolved));
          }
        }
      definitions.npcs.emplace(npc->second,std::move(steps));
      }
    catch(const std::exception& e) { throw std::runtime_error("NPC definitions: "+name+": "+e.what()); }
    }
  return definitions;
  }
