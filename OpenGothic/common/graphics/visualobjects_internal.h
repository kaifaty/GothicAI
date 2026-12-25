#pragma once

#include "visualobjects.h"

#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <vector>

#include "graphics/drawcommands.h"
#include "graphics/material.h"
#include "resources.h"

struct VisualObjects::MorphDesc final {
  uint32_t indexOffset = 0;
  uint32_t sample0     = 0;
  uint32_t sample1     = 0;
  uint16_t alpha       = 0;
  uint16_t intensity   = 0;
  };

struct VisualObjects::MorphData {
  MorphDesc morph[Resources::MAX_MORPH_LAYERS];
  };

namespace VisualObjectsInternal {
bool isVisBufferEligible(DrawCommands::Type type, const Material& mat, bool isGhost, uint32_t deformCount);
void refreshIds(const std::unordered_set<size_t>& set, std::vector<size_t>& ids, bool& dirty);
}
