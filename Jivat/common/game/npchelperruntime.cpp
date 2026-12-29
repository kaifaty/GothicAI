#include "npchelperruntime.h"

#include "npchelperdefinitions.h"
#include "game/definitions/nativebasecatalog.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace {
using namespace NpcHelperDefinitions;
using Kind = Value::Kind;

std::span<const NativeBaseCatalog::NpcConstructorType> arguments(const Definition& definition) {
  return std::visit([](const auto& helper)->std::span<const NativeBaseCatalog::NpcConstructorType> {
    using T=std::decay_t<decltype(helper)>;
    using Parameter = NativeBaseCatalog::NpcConstructorType;
    static constexpr std::array actor{Parameter::Instance};
    static constexpr std::array actorInt{Parameter::Instance,Parameter::Integer};
    static constexpr std::array actorInts{Parameter::Instance,Parameter::Integer,Parameter::Integer};
    static constexpr std::array visual{Parameter::Instance,Parameter::Integer,Parameter::String,
                                       Parameter::Integer,Parameter::Integer,Parameter::Integer};
    if constexpr(std::is_same_v<T,SetFightSkills> || std::is_same_v<T,AttributesToChapter>) return actorInt;
    if constexpr(std::is_same_v<T,SetNpcVisual>) return visual;
    if constexpr(std::is_same_v<T,AmbientInventory>) return actor;
    if constexpr(std::is_same_v<T,AddFightSkill>) return actorInts;
    return {};
    },definition);
  }
}

bool NpcHelperRuntime::enabled() {
  const auto* value=std::getenv("JIVAT_NPC_HELPER_RECORDS");
  return value==nullptr || std::strcmp(value,"0")!=0;
  }

NpcHelperRuntime::Definitions NpcHelperRuntime::resolve(const Library& library,const NativeBaseCatalog::Selection& catalog) {
  Definitions definitions;
  for(const auto& [name,definition]:library.helpers) {
    const auto function=catalog.npcConstructor.calls.find(name);
    if(function==catalog.npcConstructor.calls.end() || !function->second.deferred ||
       !std::ranges::equal(function->second.parameters,arguments(definition)))
      throw std::runtime_error("NPC helper definitions: invalid prepared signature "+name);
    if(!definitions.helpers.emplace(function->second.id,definition).second)
      throw std::runtime_error("NPC helper definitions: duplicate prepared function "+name);
    }
  return definitions;
  }

NpcHelperRuntime::Definitions NpcHelperRuntime::load(const std::filesystem::path& base,
                                                    const NativeBaseCatalog::Selection& catalog,std::string_view sha256) {
  return resolve(NpcHelperDefinitions::read(base,sha256),catalog);
  }

bool NpcHelperRuntime::invokePrepared(uint32_t function,const Definitions& definitions,
                                     std::span<const Value> args,Host& host) {
  const auto found=definitions.helpers.find(function);
  if(found==definitions.helpers.end())
    return false;
  const auto parameters=arguments(found->second);
  if(args.size()!=parameters.size() || (!args.empty() && args.front().kind!=Kind::Self))
    throw std::runtime_error("NPC helper definitions: invalid prepared helper arguments");
  for(size_t i=1;i<parameters.size();++i) {
    const auto kind=args[i].kind;
    if(parameters[i]==NativeBaseCatalog::NpcConstructorType::String ? kind!=Kind::String :
       kind!=Kind::Int && kind!=Kind::Symbol && kind!=Kind::Null)
      throw std::runtime_error("NPC helper definitions: invalid prepared helper value");
    }
  run(found->second,args,host);
  return true;
  }
