#include "routinedefinitionruntime.h"
#include "game/definitions/nativebasecatalog.h"
#include "routineloadprobe.h"

#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace {
using namespace RoutineDefinitionRuntime;

template<class ResolveRoutine, class ResolveState>
Definitions resolveRows(const RoutineDefinitions::Library& library, ResolveRoutine routineId, ResolveState stateId) {
  Definitions definitions;
  for(const auto& [name,rows]:library.routines) {
    try {
      const auto function=routineId(name);
      if(!function)
        throw std::runtime_error("expected a parameterless void routine function");
      std::vector<Row> resolved;
      resolved.reserve(rows.size());
      for(size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        const auto state=stateId(row.state);
        if(!state)
          throw std::runtime_error("row "+std::to_string(i+1)+": unknown state function "+row.state);
        resolved.push_back({row.startHour,row.startMinute,row.endHour,row.endMinute,*state,row.waypoint});
        }
      if(!definitions.routines.emplace(*function,Routine{name,std::move(resolved)}).second)
        throw std::runtime_error("duplicate routine ID");
      definitions.names.emplace(name,*function);
      }
    catch(const std::exception& e) { throw std::runtime_error("routine definitions: "+name+": "+e.what()); }
    }
  return definitions;
  }
}

bool RoutineDefinitionRuntime::enabled() {
  const auto* value=std::getenv("JIVAT_ROUTINE_RECORDS");
  return value==nullptr || std::strcmp(value,"0")!=0;
  }

RoutineDefinitionRuntime::Definitions RoutineDefinitionRuntime::load(const std::filesystem::path& base,
                                                                     const NativeBaseCatalog::Selection& catalog,
                                                                     std::string_view sha256) {
  const auto library=RoutineDefinitions::read(base,sha256);
  if(catalog.routines.size()!=library.routines.size())
    throw std::runtime_error("routine definitions: prepared routine count differs from the catalog");
  std::map<std::string_view,uint32_t,std::less<>> routines,states;
  for(const auto& call : catalog.routines)
    routines.emplace(call.name,call.id);
  for(const auto& state : catalog.states)
    states.emplace(state.name,state.id);
  const auto find = [](const auto& names,std::string_view name) -> std::optional<uint32_t> {
    const auto entry=names.find(name);
    return entry!=names.end() ? std::optional(entry->second) : std::nullopt;
    };
  auto definitions=resolveRows(library,[&](std::string_view name) { return find(routines,name); },
                                       [&](std::string_view name) { return find(states,name); });
  definitions.preparedOnly=true;
  return definitions;
  }
