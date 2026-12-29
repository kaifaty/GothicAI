#pragma once

#include <Tempest/Point>

#include <algorithm>

// A thing or a character touches the water from above, in the step or the frame it happens.
struct WaterImpact final {
  static constexpr float ActorRadius = 38.f; // cm
  Tempest::Vec3 pos;             // on the surface, cm
  Tempest::Vec3 speed;           // m/s
  float         radius = 0.f;    // cm, of what enters
  float         mass   = 0.f;    // kg

  // A foot goes under the surface at downMs, its owner moves at paceMs. The leg gives way, so the water gets about half
  // of the fall. The foot swings on and throws it ahead.
  static WaterImpact ofStep(const Tempest::Vec3& foot, float levelCm, float downMs, const Tempest::Vec3& paceMs) {
    constexpr float FootRadius = 24.f, LegMass = 40.f;
    const float down = std::clamp(downMs,0.f,6.f)*0.45f;
    return {{foot.x,levelCm,foot.z},{paceMs.x*0.9f,-down,paceMs.z*0.9f},FootRadius,LegMass};
    }
  };
