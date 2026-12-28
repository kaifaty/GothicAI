#pragma once

#include "routinedefinitions.h"

#include <functional>
#include <map>
#include <unordered_map>

namespace NativeBaseCatalog { struct Selection; }

namespace RoutineDefinitionRuntime {
struct Row {
  int startHour=0, startMinute=0, endHour=0, endMinute=0;
  uint32_t state=0;
  std::string waypoint;
  };
struct Routine {
  std::string name;
  std::vector<Row> rows;
  };
struct Definitions {
  std::unordered_map<uint32_t,Routine> routines;
  std::map<std::string,uint32_t,std::less<>> names;
  bool preparedOnly = false;
  };
bool enabled();
Definitions load(const std::filesystem::path& base, const NativeBaseCatalog::Selection& catalog,
                 std::string_view sha256);
}
