#pragma once

#include "daedalus/classes.h"
#include "daedalus/vm.h"
#include "game/npchelperruntime.h"

namespace NpcHelperRuntime {
Definitions resolve(const NpcHelperDefinitions::Library& library,const daedalus::DaedalusScript& script);
Definitions load(const std::filesystem::path& base,const daedalus::DaedalusScript& script,std::string_view sha256);
bool invoke(daedalus::DaedalusVm& vm,const std::shared_ptr<daedalus::INpc>& npc,
            const daedalus::DaedalusSymbol* function,const Definitions& definitions);
using InvokeExternal=std::function<int32_t(const daedalus::DaedalusSymbol&, std::span<const NpcHelperDefinitions::Value>,
                                           const std::function<void()>& observe)>;
bool invokePrepared(daedalus::DaedalusVm& vm,const std::shared_ptr<daedalus::INpc>& npc,
                    uint32_t function,const Definitions& definitions,std::span<const NpcHelperDefinitions::Value> args,
                    const InvokeExternal& invokeExternal={});
}
