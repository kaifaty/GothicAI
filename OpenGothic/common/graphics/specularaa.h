#pragma once

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include "settings.h"

// Normal-variance specular antialiasing (Kaplanyan & Tokuyoshi, I3D 2019; Toksvig mip-difference variance for
// visibility-buffer tree materials). Raises perceptual roughness `r` (GGX alpha = r^2) where the shaded normal
// turns rapidly across a pixel footprint, suppressing sub-pixel highlight shimmer without blurring albedo.
// [INTERNAL] specularAa=0|1; OPENGOTHIC_SPECULAR_AA=0|1 wins. Read once.
namespace SpecularAa {

constexpr float DefaultVariance  = 0.25f;
constexpr float DefaultThreshold = 0.18f;

inline bool enabled() {
  static const bool on = [] {
    const char* env = std::getenv("OPENGOTHIC_SPECULAR_AA");
    const bool  set = env!=nullptr && *env!='\0';
    const bool  v   = set ? std::string_view(env)!="0" : ::Settings::getI("INTERNAL","specularAa")!=0;
    Tempest::Log::i("render: specular aa = ", v ? 1 : 0, set ? " by OPENGOTHIC_SPECULAR_AA" : " by [INTERNAL] specularAa");
    return v;
    }();
  return on;
  }

// CPU mirror of specularAaNormalVariance() in shader/materials/specular_aa.glsl (tested by gothic-taa-test).
inline float roughness(float r, float normalVarianceSum,
                       float variance = DefaultVariance, float threshold = DefaultThreshold) {
  const float k  = std::min(std::max(variance*normalVarianceSum, 0.f), std::max(threshold, 0.f));
  const float r2 = r*r;
  const float a2 = std::clamp(r2*r2 + k, 0.f, 1.f);
  return std::sqrt(std::sqrt(a2));
  }

}
