#pragma once

#include "npcdefinitions.h"
#include "npchelperruntime.h"
#include "game/definitions/nativebasecatalog.h"

#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace NpcDefinitionRuntime {
struct Field {
  uint32_t binding = 0;
  std::string name;
  uint16_t index = 0;
  NpcDefinitions::Value value;
  };
struct Argument {
  NpcDefinitions::Value value;
  NativeBaseCatalog::NpcConstructorType type = NativeBaseCatalog::NpcConstructorType::Integer;
  std::optional<std::pair<uint32_t,uint8_t>> oracleLiteral;
  };
struct Call {
  uint32_t function = 0;
  std::string name;
  std::vector<Argument> args;
  bool deferred = false;
  };
struct GlobalIntWrite {
  uint32_t binding = 0;
  uint16_t index = 0;
  int32_t value = 0;
  };
using Step = std::variant<Field,Call,GlobalIntWrite>;
struct Definitions {
  std::unordered_map<uint32_t,std::vector<Step>> npcs;
  NpcHelperRuntime::Definitions helpers;
  };

bool enabled();
// Resolves constructor records only. Prepared helper bodies are loaded separately.
Definitions load(const std::filesystem::path& base, const NativeBaseCatalog::Selection& catalog,
                 std::string_view sha256);
}
