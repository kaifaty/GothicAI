#pragma once

#include "daedalus/classes.h"
#include "daedalus/vm.h"
#include "game/npcdefinitionruntime.h"
#include "import/npchelperruntime_vm.h"

namespace NpcDefinitionRuntime {
Definitions resolve(const NpcDefinitions::Library& library, const daedalus::DaedalusScript& script);
Definitions load(const std::filesystem::path& base, const daedalus::DaedalusScript& program,
                 std::string_view sha256);
void observeCalls(daedalus::DaedalusVm& vm, const Definitions& definitions,
                  const std::filesystem::path& base, std::string_view sha256);
using ApplyCall = std::function<bool(const daedalus::DaedalusSymbol&, const Call&,
                                         const std::function<void()>& observe)>;
using ApplyField = void (*)(NpcRecord&, const Field&);
bool initialize(daedalus::DaedalusVm& vm, const std::shared_ptr<daedalus::INpc>& npc,
                daedalus::DaedalusSymbol* symbol, const Definitions& definitions,
                daedalus::DaedalusSymbol* definitionSymbol = nullptr, const ApplyCall& applyCall = {},
                ApplyField applyField = nullptr);
}
