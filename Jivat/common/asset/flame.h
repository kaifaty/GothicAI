#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace PfxMotion {

struct Flicker {
  float    pulseHz  = 0;  // the flame's puffing
  float    jitterHz = 0;  // the tips' trembling
  float    amount   = 0;  // the largest deviation of the brightness from 1
  uint32_t seed     = 0;

  bool active() const { return amount>0; }
  };

}

namespace WorldEntities {

inline constexpr float DefaultLightSourceCm = 6.f;

struct LampExtra {
  float sourceCm = DefaultLightSourceCm; // the flame's size ("source_cm")
  std::string        flickerFrom; // the emitter's key whose signal drives the light ("flicker_from")
  PfxMotion::Flicker flicker;
  float              jitterCm  = 0; // the light's trembling ("jitter_cm")
  float              swayHz    = 0; // the trembling's own frequency ("sway_hz"); 0: the signal's jitter_hz
  float              nearLimit = 0; // the lamp's own limit of the light near it ("near"); 0: the common one
  // Where the light sits from the lamp's own place, cm along the world's axes ("offset_cm", base lamps only)
  std::array<float,3> offsetCm = {};
  };
}
