#pragma once

#include "daedalus/vm.h"
#include "game/routinedefinitionruntime.h"

namespace RoutineDefinitionRuntime {
Definitions resolve(const RoutineDefinitions::Library& library, const daedalus::DaedalusScript& script);
Definitions load(const std::filesystem::path& base, const daedalus::DaedalusScript& program,
                 std::string_view sha256);
int initialize(daedalus::DaedalusVm& vm, daedalus::DaedalusSymbol* function,
               const Definitions& definitions, const std::function<void(const Row&)>& add);
}
