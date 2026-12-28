#pragma once

#include "asset/npchelperdefinitions.h"

#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <unordered_map>

namespace NativeBaseCatalog { struct Selection; }

namespace NpcHelperRuntime {
struct Definitions {
  std::unordered_map<uint32_t,NpcHelperDefinitions::Definition> helpers;
  std::map<std::string,std::pair<uint32_t,uint8_t>> literals;
  };
bool enabled();
Definitions resolve(const NpcHelperDefinitions::Library& library,const NativeBaseCatalog::Selection& catalog);
Definitions load(const std::filesystem::path& base,const NativeBaseCatalog::Selection& catalog,std::string_view sha256);
bool invokePrepared(uint32_t function,const Definitions& definitions,
                    std::span<const NpcHelperDefinitions::Value> args,NpcHelperDefinitions::Host& host);
}
