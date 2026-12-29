#pragma once

#include "graphics/pfx/gpuparticles.h"
#include "physics/waterimpact.h"

#include <array>
#include <cstdint>
#include <span>

// The drops and the foam that a body throws up where it enters the water. The faster it falls the higher they fly, the
// wider it is the wider the ring, the more energy it brings the more drops there are. Each step in the shallows leaves a few
// drops ahead of the foot, a heavy fall also a jet over the place where the water closes again.
namespace WaterSplash {

inline constexpr float    SlowestMs   = 0.5f;  // below it the water only parts
inline constexpr uint32_t MostDrops   = 160u;  // of one splash
inline constexpr uint32_t FrameDrops  = 640u;  // of all in a frame

inline constexpr uint32_t Petals      = 8u;    // parts of a wide ring

struct Foam final {
  float x = 0.f, z = 0.f;  // m
  float radius   = 0.f;    // m
  float strength = 0.f;    // 0..1
  };
static_assert(sizeof(Foam) == 16);

struct Splash final {
  std::array<GpuPfx::SpawnParams, 2u * Petals + 2u> drops; // drops and lumps of the ring, then of the jet
  uint32_t                           kinds = 0;
  Foam                               foam;
  std::span<const GpuPfx::SpawnParams> all() const { return {drops.data(), kinds}; }
  uint32_t count() const;
  };

// depthCm: of the water there. most: drops left for this frame.
Splash of(const WaterImpact& impact, float depthCm, uint32_t most = MostDrops);

}
