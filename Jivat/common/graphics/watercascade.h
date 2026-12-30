#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Water between the solver (graphics/watersolver.h) and a baked fall (graphics/waterfallstream.h): what crosses the
// edge of the cliff leaves the solver, flies with the fall's packets and comes back where and when they land.
// Metres and cubic metres.
namespace WaterCascade {

constexpr size_t MaxFalls    = 8;
constexpr size_t MaxArrivals = 256; // of a frame
constexpr float  UnfedVolume = 0.001f; // of a packet, where the world has no water over the edge

// Within the box water goes over an edge where the ground drops from above the split to below it (water_solver.comp).
struct Fall {
  float x0 = 0.f, z0 = 0.f, x1 = 0.f, z1 = 0.f;
  float split = 0.f;
  float pad[3] = {};
  };
static_assert(sizeof(Fall) == 32);

// Water that lands (water_falls.comp).
struct Arrival {
  static constexpr float Radius = 1.6f;
  float x = 0.f, z = 0.f;
  float level  = 0.f;             // of the water it falls into
  float volume = 0.f;
  float crater = 0.f;             // depth of the hollow it strikes, with the water of it in a ring around
  float pad[3] = {};
  };
static_assert(sizeof(Arrival) == 32);

// Of water that lands at this speed. A twentieth of its energy raises waves, the rest goes into spray and bubbles:
// the hollow and its ring (water_falls.comp) hold 0.0857/2 * pi * g * (Radius * crater)^2 of it per kg/m3.
inline float crater(float volume, float speed) {
  constexpr float share = 0.05f, held = 0.0857f * 3.14159f * 9.81f;
  return std::abs(speed) / Arrival::Radius * std::sqrt(volume * share / held);
  }

using Volumes = std::array<double, MaxFalls>;

} // namespace WaterCascade
