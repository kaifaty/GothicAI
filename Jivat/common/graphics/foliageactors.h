#pragma once

#include <Tempest/Log>
#include <Tempest/Vec>

#include <cstddef>
#include <cstdlib>
#include <string_view>

// Nearby character capsules for interactive bush bending (reports/engine/2026-12-08-modern-bushes-foliage/README.md).
// World collects the hero and up to MaxActors-1 nearest NPCs within MaxRangeCm once per frame (after animation),
// packs each as Vec4(waistX, waistY, waistZ, pushRadiusCm) and hands the array to WorldView -> SceneGlobals.
// Pure graphics-layer header: no dependency on World or Npc.
// Switch: JIVAT_FOLIAGE_INTERACT=0 disables interactive bending (default: on).
namespace FoliageActors {

constexpr std::size_t MaxActors = 12;      // matches FOLIAGE_ACTORS_MAX in shader/scene.glsl

struct Candidate final {
  Tempest::Vec4 capsule; // xyz: waist world pos (cm), w: effective push radius (cm)
  float         distSq = 0.f;
  };

inline bool enabled() {
  static const bool on = [] {
    const char* env = std::getenv("JIVAT_FOLIAGE_INTERACT");
    const bool  set = env!=nullptr && *env!='\0';
    const bool  v   = !set || std::string_view(env)!="0";
    if(set)
      Tempest::Log::i("render: interactive foliage bending = ", v ? "1" : "0", " by JIVAT_FOLIAGE_INTERACT");
    return v;
    }();
  return on;
  }

}
