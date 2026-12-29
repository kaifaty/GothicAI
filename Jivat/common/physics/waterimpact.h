#pragma once

#include <Tempest/Point>

// A thing or a character touches the water from above, in the step or the frame it happens.
struct WaterImpact final {
  Tempest::Vec3 pos;             // on the surface, cm
  Tempest::Vec3 speed;           // m/s
  float         radius = 0.f;    // cm, of what enters
  float         mass   = 0.f;    // kg
  };
