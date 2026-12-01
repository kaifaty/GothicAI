#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

// Height-map Parallax Occlusion Mapping (POM, docs/world-detail-plan.md step D4;
// reports/render-features/2026-12-01-wet-pom/README.md).
// Height map lives in ORM alpha (BC3/DXT5, mutually exclusive with emissive) or optionally in ORM red (AO fallback).
// [INTERNAL] parallax=1 (0 turns off); OPENGOTHIC_PARALLAX=0|1 overrides INI; bench `pom on|off|default [scale]`.
namespace Parallax {

enum class Source : uint8_t {
  Alpha = 0, // height map packed in orm.a (DXT5/BC3 independent 8-bit channel)
  Ao    = 1, // optional AO-derived height from orm.r (for DXT1 ORM without alpha)
  };

struct Params {
  float  scale  = 0.f;           // normalized UV depth scale (0 = off; typical stone/cobble 0.02..0.045)
  Source source = Source::Alpha;
  bool operator==(const Params&) const = default;
  bool enabled() const { return scale > 0.f; }
  };

constexpr float DefaultScale = 0.022f;
constexpr float MaxScale     = 0.12f;
constexpr float FadeStartCm  = 800.f;  // 8 m: full POM detail
constexpr float FadeEndCm    = 1600.f; // 16 m: smoothly faded to 0 (0 ms cost & zero TAA shimmer afar)
constexpr int   MinSteps     = 6;
constexpr int   MaxSteps     = 20;

inline float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

// Combined distance & grazing-angle fade matching shader/materials/parallax.glsl.
inline float fadeWeight(float distCm, float noV) {
  const float distFade  = 1.f - smoothstep(FadeStartCm, FadeEndCm, distCm);
  const float angleFade = smoothstep(0.08f, 0.30f, noV);
  return distFade * angleFade;
  }

// Adaptive linear raymarch step count by view incidence cos(theta) = noV in [0, 1].
inline int stepCount(float noV) {
  const float t = std::clamp(noV, 0.f, 1.f);
  const float s = float(MaxSteps) + (float(MinSteps) - float(MaxSteps)) * t;
  return std::clamp(int(std::lround(s)), MinSteps, MaxSteps);
  }

inline bool parseSwitch(std::string_view s, bool& out) {
  if(s=="0" || s=="off" || s=="false" || s=="no") {
    out = false;
    return true;
    }
  if(s=="1" || s=="on" || s=="true" || s=="yes") {
    out = true;
    return true;
    }
  return false;
  }

} // namespace Parallax
