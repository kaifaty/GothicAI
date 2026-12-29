#pragma once

#include <cstdint>

namespace Waterfalls {

enum class Kind : uint8_t {
  None        = 0,
  Body        = 1, // Falling water curtain (OWODWFALL_A0, OWODWFALL_WATERFALL_01, NW_NATURE_LAKE01_WATERFALL_01)
  HitSurface  = 2, // Plunge-pool impact collar (OWODWFALL_HITSURFACE_A0)
  StoneSplash = 3, // Ledge/rock splash decals & meshes (OWODWFALL_STONE_A0)
  };

}
