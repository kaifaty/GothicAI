#pragma once

#include "foliageactors.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace FoliageActors {

constexpr float  MaxRangeCm  = 1500.f;  // 15 m around hero: distant bushes skip the loop
constexpr float  RadiusPadCm = 25.f;    // branch reach beyond body capsule radius
constexpr float  MinRadiusCm = 45.f;
constexpr float  MaxRadiusCm = 160.f;

// Pack feet position and physics capsule (radius, fullHeight) into Vec4(waistPos, pushRadius).
inline Tempest::Vec4 packCapsule(const Tempest::Vec3& feetPos, float capsuleRadiusCm, float capsuleHeightCm) {
  const float height = std::clamp(capsuleHeightCm, 60.f, 360.f);
  const float radius = std::clamp(capsuleRadiusCm + RadiusPadCm, MinRadiusCm, MaxRadiusCm);
  return Tempest::Vec4(feetPos.x, feetPos.y + 0.5f*height, feetPos.z, radius);
  }

// Select up to MaxActors closest candidates (hero slot 0 if `hasHero`, then sorted nearest others).
inline uint32_t select(const Tempest::Vec4* hero, Candidate* others, size_t otherCount,
                       std::array<Tempest::Vec4,MaxActors>& out) {
  uint32_t n = 0;
  if(hero!=nullptr && hero->w>0.f)
    out[n++] = *hero;
  const size_t room = MaxActors - n;
  if(otherCount>room) {
    std::nth_element(others, others + room, others + otherCount,
                     [](const Candidate& a, const Candidate& b) { return a.distSq < b.distSq; });
    otherCount = room;
    }
  std::sort(others, others + otherCount,
            [](const Candidate& a, const Candidate& b) { return a.distSq < b.distSq; });
  for(size_t i=0; i<otherCount && n<MaxActors; ++i)
    if(others[i].capsule.w>0.f)
      out[n++] = others[i].capsule;
  return n;
  }

}
