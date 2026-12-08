#pragma once

#include "grading.h"

#include <Tempest/Vec>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string_view>

// Display tonemapping selection and CPU mirror of shader/lighting/tonemapping.glsl
// (reports/render-features/2026-11-30-tonemapper-agx/README.md).
// [INTERNAL] tonemap=aces|agx|agx-base|neutral; OPENGOTHIC_TONEMAP overrides INI.
// OPENGOTHIC_AGX_LOOK=<exposure>,<power>,<saturation> overrides the active AgX look parameters.
namespace Tonemap {

enum class Mode : uint32_t {
  Aces       = 0, // Narkowicz 2015 scalar ACES (legacy default)
  Agx        = 1, // Blender 4.0 / Three.js AgX with Punchy look
  AgxBase    = 2, // Blender 4.0 / Three.js AgX without look boost
  PbrNeutral = 3, // Khronos PBR Neutral
  };

struct Look {
  float exposure   = 1.f;
  float power      = 1.f;
  float saturation = 1.f;
  };

// Default AgX parameters aligned to OpenGothic's exposure scale (which omits Narkowicz's 0.6x factor).
// Tuned on RTX 3080 across day/sunset/night/fire scenes (reports/render-features/2026-11-30-tonemapper-agx/README.md):
// preserves incandescent fire cores and vivid midtones without crushing dark unlit night shadows.
constexpr Look AgxDefaultLook = {1.75f, 1.22f, 1.25f};
constexpr Look AgxBaseLook    = {1.50f, 1.00f, 1.00f};

// Matches VideoSettings in OpenGothic/shader/lighting/tonemapping.glsl (96 bytes, std140-aligned).
struct VideoSettings {
  float         brightness      = 0.f;
  float         contrast        = 1.f;
  float         gamma           = 1.f / 2.2f;
  float         mulExposure     = 1.f;
  uint32_t      tonemapMode     = uint32_t(Mode::Agx);
  float         agxExposure     = AgxDefaultLook.exposure;
  float         agxPower        = AgxDefaultLook.power;
  float         agxSaturation   = AgxDefaultLook.saturation;
  Tempest::Vec4 gradeBalance    = {1.f, 1.f, 1.f, 0.f};   // rgb: white balance/gain, a: vibrance
  Tempest::Vec4 gradeShadows    = {1.f, 1.f, 1.f, 0.22f}; // rgb: shadow tint, a: shadow pivot luma
  Tempest::Vec4 gradeHighlights = {1.f, 1.f, 1.f, 0.f};   // rgb: highlight tint, a: vignette strength
  Tempest::Vec4 gradeScreen     = {0.f, 0.f, 0.f, 0.f};   // xy: invScreenRes, zw: reserved
  };
static_assert(sizeof(VideoSettings) == 96);

inline Look defaultLook(Mode m) {
  switch(m) {
    case Mode::Agx:        return AgxDefaultLook;
    case Mode::AgxBase:    return AgxBaseLook;
    case Mode::Aces:
    case Mode::PbrNeutral: return {1.f, 1.f, 1.f};
    }
  return {1.f, 1.f, 1.f};
  }

inline const char* modeName(Mode m) {
  switch(m) {
    case Mode::Aces:       return "aces";
    case Mode::Agx:        return "agx";
    case Mode::AgxBase:    return "agx-base";
    case Mode::PbrNeutral: return "neutral";
    }
  return "aces";
  }

inline bool parseMode(std::string_view s, Mode& out) {
  if(s=="aces" || s=="0") {
    out = Mode::Aces;
    return true;
    }
  if(s=="agx" || s=="agx-punchy" || s=="1") {
    out = Mode::Agx;
    return true;
    }
  if(s=="agx-base" || s=="agx_base" || s=="2") {
    out = Mode::AgxBase;
    return true;
    }
  if(s=="neutral" || s=="pbr-neutral" || s=="pbr_neutral" || s=="3") {
    out = Mode::PbrNeutral;
    return true;
    }
  return false;
  }

inline bool parseLook(std::string_view s, Look& out) {
  if(s.empty())
    return false;
  // Null-terminate into a tiny stack buffer for sscanf.
  char buf[96];
  if(s.size()>=sizeof(buf))
    return false;
  std::copy(s.begin(), s.end(), buf);
  buf[s.size()] = '\0';
  float exp = out.exposure, pow = out.power, sat = out.saturation;
  const int n = std::sscanf(buf, "%f,%f,%f", &exp, &pow, &sat);
  if(n<1 || !std::isfinite(exp) || exp<=0.f)
    return false;
  out.exposure = std::clamp(exp, 0.05f, 16.f);
  if(n>=2 && std::isfinite(pow) && pow>0.f)
    out.power = std::clamp(pow, 0.25f, 4.f);
  if(n>=3 && std::isfinite(sat) && sat>=0.f)
    out.saturation = std::clamp(sat, 0.f, 4.f);
  return true;
  }

inline Tempest::Vec3 acesTonemap(Tempest::Vec3 x) {
  auto f = [](float v) {
    constexpr float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return std::clamp((v*(a*v + b)) / (v*(c*v + d) + e), 0.f, 1.f);
    };
  return {f(x.x), f(x.y), f(x.z)};
  }

inline Tempest::Vec3 agxTonemap(Tempest::Vec3 color, float exposure, float power, float saturation) {
  auto mulCol = [](const float m[3][3], Tempest::Vec3 v) -> Tempest::Vec3 {
    return {
      m[0][0]*v.x + m[1][0]*v.y + m[2][0]*v.z,
      m[0][1]*v.x + m[1][1]*v.y + m[2][1]*v.z,
      m[0][2]*v.x + m[1][2]*v.y + m[2][2]*v.z,
      };
    };
  // Column-major matrices matching GLSL mat3 in shader/lighting/tonemapping.glsl.
  static constexpr float LinearSrgbToRec2020[3][3] = {
    { 0.6274039f, 0.0690973f, 0.0163914f},
    { 0.3292830f, 0.9195404f, 0.0880133f},
    { 0.0433131f, 0.0113623f, 0.8955953f},
    };
  static constexpr float LinearRec2020ToSrgb[3][3] = {
    { 1.6604910f, -0.1245505f, -0.0181508f},
    {-0.5876411f,  1.1328999f, -0.1005789f},
    {-0.0728499f, -0.0083494f,  1.1187297f},
    };
  static constexpr float AgXInset[3][3] = {
    {0.856627153315983f,  0.137318972929847f,  0.11189821299995f  },
    {0.0951212405381588f, 0.761241990602591f,  0.0767994186031903f},
    {0.0482516061458583f, 0.101439036467562f,  0.811302368396859f },
    };
  static constexpr float AgXOutset[3][3] = {
    { 1.1271005818144368f,  -0.1413297634984383f,  -0.14132976349843826f},
    {-0.11060664309660323f,  1.157823702216272f,   -0.11060664309660294f},
    {-0.016493938717834573f,-0.016493938717834257f, 1.2519364065950405f },
    };
  constexpr float MinEv = -12.47393f;
  constexpr float MaxEv =   4.026069f;

  Tempest::Vec3 v = {
    std::max(color.x * exposure, 0.f),
    std::max(color.y * exposure, 0.f),
    std::max(color.z * exposure, 0.f),
    };
  v = mulCol(AgXInset, mulCol(LinearSrgbToRec2020, v));

  auto encodeLog = [=](float c) {
    const float ev = std::clamp(std::log2(std::max(c, 1e-10f)), MinEv, MaxEv);
    const float x  = (ev - MinEv) / (MaxEv - MinEv);
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return 15.5f*x4*x2 - 40.14f*x4*x + 31.96f*x4 - 6.868f*x2*x + 0.4298f*x2 + 0.1191f*x - 0.00232f;
    };
  v = {encodeLog(v.x), encodeLog(v.y), encodeLog(v.z)};

  if(power!=1.f || saturation!=1.f) {
    float luma = 0.2627f*v.x + 0.6780f*v.y + 0.0593f*v.z;
    v    = {std::pow(std::max(v.x, 0.f), power),
            std::pow(std::max(v.y, 0.f), power),
            std::pow(std::max(v.z, 0.f), power)};
    luma = std::pow(std::max(luma, 0.f), power);
    v    = {luma + saturation*(v.x - luma),
            luma + saturation*(v.y - luma),
            luma + saturation*(v.z - luma)};
    }

  v = mulCol(AgXOutset, v);
  v = {std::pow(std::max(v.x, 0.f), 2.2f),
       std::pow(std::max(v.y, 0.f), 2.2f),
       std::pow(std::max(v.z, 0.f), 2.2f)};
  v = mulCol(LinearRec2020ToSrgb, v);
  return {std::clamp(v.x, 0.f, 1.f), std::clamp(v.y, 0.f, 1.f), std::clamp(v.z, 0.f, 1.f)};
  }

inline Tempest::Vec3 pbrNeutralTonemap(Tempest::Vec3 color) {
  constexpr float StartCompression = 0.8f - 0.04f;
  constexpr float Desaturation     = 0.15f;
  color = {std::max(color.x, 0.f), std::max(color.y, 0.f), std::max(color.z, 0.f)};
  const float x      = std::min({color.x, color.y, color.z});
  const float offset = x<0.08f ? x - 6.25f*x*x : 0.04f;
  color = {color.x - offset, color.y - offset, color.z - offset};
  const float peak = std::max({color.x, color.y, color.z});
  if(peak<StartCompression)
    return {std::clamp(color.x, 0.f, 1.f), std::clamp(color.y, 0.f, 1.f), std::clamp(color.z, 0.f, 1.f)};
  const float d       = 1.f - StartCompression;
  const float newPeak = 1.f - d*d / (peak + d - StartCompression);
  const float scale   = newPeak / peak;
  color = {color.x * scale, color.y * scale, color.z * scale};
  const float g = 1.f - 1.f / (Desaturation*(peak - newPeak) + 1.f);
  return {
    std::clamp(color.x + g*(newPeak - color.x), 0.f, 1.f),
    std::clamp(color.y + g*(newPeak - color.y), 0.f, 1.f),
    std::clamp(color.z + g*(newPeak - color.z), 0.f, 1.f),
    };
  }

inline Tempest::Vec3 applyColorGradingPre(Tempest::Vec3 color, const VideoSettings& s) {
  color = {color.x * s.gradeBalance.x, color.y * s.gradeBalance.y, color.z * s.gradeBalance.z};
  const float luma  = 0.2126f*color.x + 0.7152f*color.y + 0.0722f*color.z;
  const float pivot = std::max(s.gradeShadows.w, 0.01f);
  const float shW   = 1.f - Grading::smoothstep(0.f, pivot, luma);
  const float hiW   = Grading::smoothstep(pivot, pivot * 4.5f, luma);
  auto tintC = [](float sh, float hi, float sw, float hw) {
    return (1.f + (sh - 1.f)*sw) * (1.f + (hi - 1.f)*hw);
    };
  color = {
    color.x * tintC(s.gradeShadows.x, s.gradeHighlights.x, shW, hiW),
    color.y * tintC(s.gradeShadows.y, s.gradeHighlights.y, shW, hiW),
    color.z * tintC(s.gradeShadows.z, s.gradeHighlights.z, shW, hiW),
    };
  const float vib = s.gradeBalance.w;
  if(vib!=0.f) {
    const float mx  = std::max({color.x, color.y, color.z});
    const float mn  = std::min({color.x, color.y, color.z});
    const float sat = mx>1e-5f ? (mx - mn)/mx : 0.f;
    const float l2  = 0.2126f*color.x + 0.7152f*color.y + 0.0722f*color.z;
    const float fac = 1.f + vib*(1.f - sat);
    color = {
      std::max(l2 + (color.x - l2)*fac, 0.f),
      std::max(l2 + (color.y - l2)*fac, 0.f),
      std::max(l2 + (color.z - l2)*fac, 0.f),
      };
    }
  return color;
  }

inline Tempest::Vec3 applyVignette(Tempest::Vec3 color, Tempest::Vec2 uv, float strength) {
  if(strength<=0.f)
    return color;
  const float dx = (uv.x - 0.5f) * 1.41421356f;
  const float dy = (uv.y - 0.5f) * 1.41421356f;
  const float r2 = dx*dx + dy*dy;
  const float v  = std::max(1.f - strength * Grading::smoothstep(0.25f, 1.35f, r2), 0.f);
  return {color.x * v, color.y * v, color.z * v};
  }

inline Tempest::Vec3 gameTonemap(Tempest::Vec3 color, const VideoSettings& s, Tempest::Vec2 screenUv = {0.5f, 0.5f}) {
  color = {
    std::max(0.f, color.x*s.mulExposure + s.brightness) * s.contrast,
    std::max(0.f, color.y*s.mulExposure + s.brightness) * s.contrast,
    std::max(0.f, color.z*s.mulExposure + s.brightness) * s.contrast,
    };
  color = applyColorGradingPre(color, s);
  if(s.tonemapMode==uint32_t(Mode::Agx) || s.tonemapMode==uint32_t(Mode::AgxBase))
    color = agxTonemap(color, s.agxExposure, s.agxPower, s.agxSaturation);
  else if(s.tonemapMode==uint32_t(Mode::PbrNeutral))
    color = pbrNeutralTonemap(color);
  else
    color = acesTonemap(color);
  color = applyVignette(color, screenUv, s.gradeHighlights.w);
  return {
    std::pow(std::max(color.x, 0.f), s.gamma),
    std::pow(std::max(color.y, 0.f), s.gamma),
    std::pow(std::max(color.z, 0.f), s.gamma),
    };
  }

}
