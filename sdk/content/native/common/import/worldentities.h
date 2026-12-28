#pragma once

#include "../worldentities.h"

namespace WorldData { struct Source; }

namespace BaseImport {
// Standalone imports require every visual to have a portable component.
enum class EntityScope { CompleteScene, Supported };
std::vector<WorldEntities::Placement> importEntities(const WorldData::Source& data,
                                                     EntityScope scope=EntityScope::CompleteScene);
}
