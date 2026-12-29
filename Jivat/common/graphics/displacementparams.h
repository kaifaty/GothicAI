#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Displacement {

enum class Source : uint8_t {
  OrmAlpha  = 0, // height map packed in orm.a (DXT5/BC3 independent 8-bit channel)
  OrmAo     = 1, // optional AO-derived height from orm.r
  HeightMap = 2, // dedicated linear height texture (bound via fringeTex / BK2_DISPLACEMENT_TEX)
  };

constexpr float    DefaultCenter      = 0.5f;
constexpr float    DefaultFadeStartCm = 800.0f;   // 8 m: matches Parallax::FadeStartCm
constexpr float    DefaultFadeEndCm   = 1600.0f;  // 16 m: matches Parallax::FadeEndCm
constexpr float    MaxFadeCm          = 65535.0f;
constexpr uint8_t  MinSubdiv          = 1u;
constexpr uint8_t  MaxSubdiv          = 8u;
constexpr uint8_t  DefaultMaxSubdiv   = 8u;

struct Params final {
  float   scaleCm     = 0.f;                // world displacement range in cm (0 = off)
  float   center      = DefaultCenter;      // neutral height in [0, 1] producing 0 cm offset
  float   fadeStartCm = DefaultFadeStartCm; // distance (cm) where full displacement begins fading out
  float   fadeEndCm   = DefaultFadeEndCm;   // distance (cm) where displacement reaches 0
  uint8_t maxSubdiv   = DefaultMaxSubdiv;   // max edge subdivision factor [1..8]
  Source  source      = Source::OrmAlpha;

  bool operator==(const Params&) const = default;
  bool enabled() const { return scaleCm > 0.f; }

  // Signed inward/outward bounds in cm along the smooth displacement normal.
  float minOffsetCm() const { return enabled() ? -scaleCm * center : 0.f; }
  float maxOffsetCm() const { return enabled() ? scaleCm * (1.f - center) : 0.f; }

  // Conservative radial bounds inflation: max(|scale_cm * (1 - center)|, |scale_cm * center|).
  float maxAbsCm() const { return enabled() ? scaleCm * std::max(center, 1.f - center) : 0.f; }

  float fadeWeight(float distCm) const {
    if(!enabled())
      return 0.f;
    const float span = fadeEndCm - fadeStartCm;
    if(!(span > 0.f))
      return distCm < fadeStartCm ? 1.f : 0.f;
    const float t = std::clamp((distCm - fadeStartCm) / span, 0.f, 1.f);
    return 1.f - (t * t * (3.f - 2.f * t));
    }

  uint32_t packParams() const {
    const uint32_t c16 = uint32_t(std::clamp<long>(std::lround(std::clamp(center, 0.f, 1.f) * 65535.f), 0l, 65535l));
    const uint32_t sub = uint32_t(std::clamp<uint8_t>(maxSubdiv, MinSubdiv, MaxSubdiv));
    return (c16 & 0xFFFFu) | ((sub & 0xFFu) << 16u);
    }

  uint32_t packFade() const {
    const uint32_t s16 = uint32_t(std::clamp<long>(std::lround(std::clamp(fadeStartCm, 0.f, MaxFadeCm)), 0l, 65535l));
    const uint32_t e16 = uint32_t(std::clamp<long>(std::lround(std::clamp(fadeEndCm, 0.f, MaxFadeCm)), 0l, 65535l));
    return (s16 & 0xFFFFu) | ((e16 & 0xFFFFu) << 16u);
    }

  static float unpackCenter(uint32_t packed) {
    return float(packed & 0xFFFFu) * (1.f / 65535.f);
    }
  static uint32_t unpackMaxSubdiv(uint32_t packed) {
    return (packed >> 16u) & 0xFFu;
    }
  static float unpackFadeStartCm(uint32_t packed) {
    return float(packed & 0xFFFFu);
    }
  static float unpackFadeEndCm(uint32_t packed) {
    return float((packed >> 16u) & 0xFFFFu);
    }
  };

} // namespace Displacement
