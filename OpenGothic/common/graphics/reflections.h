#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "settings.h"

namespace Reflections {

enum class Mode : uint32_t {
  Auto   = 0, // Analytic RT on ray-query GPUs, else SSR if enabled, else sky
  Rt     = 1, // Pure analytic RT (falls back to SSR if GPU lacks ray query)
  Ssr    = 2, // Screen-space reflections with sky fallback (no RT)
  Sky    = 3, // Sky LUT only (no SSR, no RT)
  Hybrid = 4, // Hybrid short-range SSR -> RT fallback
  };

enum Flags : uint32_t {
  FlagUseSsr            = 1u << 0,
  FlagUseHzb            = 1u << 1,
  FlagHalfResPhaseShift = 8u,
  FlagHalfResPhaseMask  = 3u << 8u,
  };

struct Push {
  uint32_t flags = 0;
  };
static_assert(sizeof(Push) == 4);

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

inline std::optional<bool>& halfResOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setHalfResOverride(std::optional<bool> ov) {
  halfResOverride() = ov;
  }

inline bool resolveHalfRes(bool iniEnabled, const char* envValue) {
  if(const auto& ov = halfResOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniHalfRes(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "reflectionsHalfRes");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_REFL_HALF_RES");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isHalfResEnabled(bool settingsValue) {
  if(const auto& ov = halfResOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

inline std::optional<bool>& hzbOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setHzbOverride(std::optional<bool> ov) {
  hzbOverride() = ov;
  }

inline bool resolveHzb(bool iniEnabled, const char* envValue) {
  if(const auto& ov = hzbOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniHzb(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "reflectionsHzb");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_REFL_HZB");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isHzbEnabled(bool settingsValue) {
  if(const auto& ov = hzbOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

struct HalfSize {
  uint32_t w = 1;
  uint32_t h = 1;
  };

inline HalfSize halfResolution(uint32_t w, uint32_t h) {
  return { std::max((w + 1u) / 2u, 1u), std::max((h + 1u) / 2u, 1u) };
  }

// 16-aligned half-res dimensions for the 5-mip (mips 0..4 = 2x2..32x32) conservative MIN-depth HZB.
// Guarantees every mip level 0..4 divides evenly by 2 and 2*hzb >= full viewport.
inline HalfSize hzbSize(uint32_t w, uint32_t h) {
  const uint32_t hw = std::max(16u, ((w + 31u) / 32u) * 16u);
  const uint32_t hh = std::max(16u, ((h + 31u) / 32u) * 16u);
  return { hw, hh };
  }

inline void phaseOffset(uint32_t phase, uint32_t& ox, uint32_t& oy) {
  ox = phase & 1u;
  oy = (phase >> 1u) & 1u;
  }

inline const char* modeName(Mode m) {
  switch(m) {
    case Mode::Auto:   return "auto";
    case Mode::Rt:     return "rt";
    case Mode::Ssr:    return "ssr";
    case Mode::Sky:    return "sky";
    case Mode::Hybrid: return "hybrid";
    }
  return "auto";
  }

inline bool parseMode(std::string_view raw, Mode& out) {
  while(!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front())))
    raw.remove_prefix(1);
  while(!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back())))
    raw.remove_suffix(1);
  if(raw.empty())
    return false;
  std::string s;
  s.reserve(raw.size());
  for(char c : raw)
    s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));

  if(s=="auto" || s=="default") {
    out = Mode::Auto;
    return true;
    }
  if(s=="rt" || s=="rt-only" || s=="rtonly" || s=="rt_only" || s=="1" || s=="on") {
    out = Mode::Rt;
    return true;
    }
  if(s=="hybrid") {
    out = Mode::Hybrid;
    return true;
    }
  if(s=="ssr") {
    out = Mode::Ssr;
    return true;
    }
  if(s=="sky" || s=="off" || s=="0" || s=="none") {
    out = Mode::Sky;
    return true;
    }
  return false;
  }

// Resolves the user/bench request against hardware capabilities and legacy zEnvMappingEnabled.
// Returns a concrete runtime mode (never Mode::Auto).
inline Mode resolveMode(Mode requested, bool hasRayQuery, bool envMappingEnabled) {
  switch(requested) {
    case Mode::Auto:
      if(hasRayQuery && envMappingEnabled)
        return Mode::Rt;
      return envMappingEnabled ? Mode::Ssr : Mode::Sky;
    case Mode::Rt:
      return hasRayQuery ? Mode::Rt : Mode::Ssr;
    case Mode::Hybrid:
      return hasRayQuery ? Mode::Hybrid : Mode::Ssr;
    case Mode::Ssr:
      return Mode::Ssr;
    case Mode::Sky:
      return Mode::Sky;
    }
  return envMappingEnabled ? Mode::Ssr : Mode::Sky;
  }

inline float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
  }

// CPU mirror of ssrEdgeFade(vec2 uv) in water_reflection.frag:
// smooth 4-edge attenuation over the outer 8% of the viewport.
inline float ssrEdgeFade(float u, float v) {
  const float ex = std::min(u, 1.0f - u);
  const float ey = std::min(v, 1.0f - v);
  return smoothstep(0.0f, 0.08f, ex) * smoothstep(0.0f, 0.08f, ey);
  }

// CPU mirror of materialSpecularWeight(roughness, metallic) in shader/lighting/material_brdf.glsl.
inline float materialSpecularWeight(float roughness, float metallic) {
  const float dielec = 1.0f - smoothstep(0.5f, 0.8f, roughness);
  return dielec + (1.0f - dielec) * std::clamp(metallic, 0.0f, 1.0f);
  }

// CPU mirror of surfaceReflWeight(roughness, metallic) in shader/lighting/material_brdf.glsl:
// 1.0 for smooth/glossy PBR (roughness <= 0.30: glass, wet stone, polished metal), smooth handoff to
// directional L2 GI probes over 0.30..0.45 (matches UE5 Lumen Reflections cutoff, avoiding 1-spp blotches
// on thin brushed metals), 0.0 for rough dielectrics excluded by materialSpecularWeight.
inline float surfaceReflWeight(float roughness, float metallic) {
  if(materialSpecularWeight(roughness, metallic) <= 0.0f)
    return 0.0f;
  return 1.0f - smoothstep(0.30f, 0.45f, roughness);
  }

} // namespace Reflections
