#pragma once

#include <cstddef>
#include <cstdint>

namespace Grass {

constexpr std::size_t MaxCarpetSlices = 8;

// Near volumetric carpet under the grass blades (reports/engine/2026-12-07-grass-carpet): N horizontal height
// slabs raymarched front-to-back in grass_layers.glsl within ~10 m of the camera.
struct Carpet final {
  bool    on    = false;
  float   tile  = 2.f;   // metres of the world per repeat
  float   depth = 6.f;   // cm: total vertical thickness of the stack of slices
  uint8_t count = 0;     // number of slices: slice 0 opaque floor, slices 1..count-1 translucent RGBA
  bool    operator==(const Carpet&) const = default;
  };

struct Ground final {
  bool   on        = false;
  float  swardTile = 4.f;   // metres of the world per repeat
  float  earthTile = 2.f;
  float  far       = 5.3f;  // the sward's colour is taken once more at a tile this much larger, from afar; 0: not
  Carpet carpet;
  bool   operator==(const Ground&) const = default;
  };

struct Verge final {
  bool  on     = false;
  float reach  = 90.f;     // cm: the tongues of the sward come this far over the border
  float margin = 50.f;     // cm: the strip of the road where the meadow's layers lie in place of its paint
  bool  operator==(const Verge&) const = default;
  };

struct Track final {
  bool  on        = false;
  float crustTile = 4.f;   // metres of the world per repeat
  float looseTile = 3.f;
  float wander    = 9.f;   // cm: the ribbon's drawing wanders to either side by the world's noise
  float fade      = 0.6f;  // 0..1: how much of their depth and tone the ruts lose where they fade
  float ragged    = 1.f;   // 0..2: the world's noise on the wear - the ruts' edges widen, narrow and stain
  bool  operator==(const Track&) const = default;
  };

}
