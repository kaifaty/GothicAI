#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <cstdlib>
#include <stdexcept>

namespace VolumetricLights {

// Point lights in volumetric fog (Stage 2 / order-of-impact item 1;
// reports/render-features/2026-12-01-volumetric-lights/README.md).
// Shared compact grid with VSM and radial fog, otherwise instanced light volumes.

constexpr float DefaultDensity      = 0.0115f; // base night scattering sigma_s (1/m)
constexpr float DefaultMieG         = 0.74f;   // crisp forward Mie aureole around flames (0..0.85)
constexpr float DefaultKnee         = 0.32f;   // soft HDR luminance knee (rich warm core, zero milky buildup)
constexpr float DefaultMaxLum       = 0.75f;   // asymptotic HDR volumetric ceiling
constexpr float RefRadiusCm         = 600.f;   // physical 1/d^2 reference radius (prevents R^2 blowup on huge lights)
constexpr float MinActiveDensity    = 0.0005f;

// Only automatic selection can fall back when a prerequisite is missing.
inline unsigned gridWidth(bool available, const char* mode = std::getenv("JIVAT_FOG_GRID")) {
  const std::string_view value = mode ? mode : "";
  if(value.empty())
    return available ? 160u : 0u;
  if(value=="0")
    return 0u;
  if(value!="compact" && value!="quality")
    throw std::invalid_argument("JIVAT_FOG_GRID expects 0, quality or compact");
  if(!available)
    throw std::runtime_error("The fog grid requires VSM, radial fog, RGBA16F storage and 16 KiB shared memory");
  return value=="quality" ? 256u : 160u;
  }

struct MarchPush {
  Tempest::Vec3 originLwc = {};   // offset 0: matches light.vert Pbo.origin
  float         baseScale = 0.f;  // DefaultDensity * scaleMul (0 disables pass)
  float         mieG      = DefaultMieG;
  float         nightMix  = 0.f;  // 0: bright day, 1: night/dusk
  float         wetAir    = 0.f;  // 0..1 rain / wet-air mist boost
  uint32_t      flags     = 0;    // bit 0: has RT TLAS, bit 1: has VSM omni
  };

struct ApplyPush {
  float knee   = DefaultKnee;
  float maxLum = DefaultMaxLum;
  float gain   = 1.f;
  float pad0   = 0.f;
  };

static_assert(sizeof(MarchPush) == 32, "VolumetricLights::MarchPush must stay 32 bytes");
static_assert(sizeof(ApplyPush) == 16, "VolumetricLights::ApplyPush must stay 16 bytes");

constexpr uint32_t FlagHasRt  = 1u << 0;
constexpr uint32_t FlagHasVsm = 1u << 1;

inline float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

// Effective atmospheric scattering density sigma_s (1/m) from live world state:
// - Clear noon outdoors: near-zero (never washes out bright daylight).
// - Night / dusk outdoors: cool harbour mist gives warm street-lantern halos and shafts.
// - Indoors / caves (low fogSkyVis): medieval torch/hearth smoke & airborne dust motes.
// - Rain / wet air: mist density rises naturally (~2.1x in heavy rain).
inline float computeDensity(float sunDirY, float fogSkyVis, float rainIntensity, float wetness,
                            float scaleMul = 1.f) {
  const float night   = 1.f - smoothstep(-0.04f, 0.24f, sunDirY);
  const float indoor  = 1.f - smoothstep(0.10f, 0.58f, fogSkyVis);
  const float wetAir  = std::clamp(std::max(rainIntensity, wetness * 0.65f), 0.f, 1.f);

  // Clear noon open sky keeps a tiny 0.04x floor; night outdoors reaches 1.0x; interiors reach 0.72x
  // (safe and crisp because static invisible 2002 bounce-fill zCVobLights are filtered out by volScale = 0).
  const float baseEnv = std::max(0.04f, std::max(night * 1.00f, indoor * 0.72f));
  // Rain boosts outdoor mist strongly (~2.65x in downpour); indoor air barely changes when raining outside.
  const float outdoor = 1.f - indoor * 0.85f;
  const float mistMul = 1.f + wetAir * 1.65f * outdoor;

  return std::clamp(DefaultDensity * baseEnv * mistMul * std::clamp(scaleMul, 0.f, 6.f), 0.f, 0.12f);
  }

// Classifies a world zCVobLight for volumetric scattering (LightGroup::add):
// - Real flickering/animated fires, lanterns (cookie/flicker), hearths with PFX children -> 1.0
// - Vivid static magic crystals/portals (high saturation & luminance) -> 0.75
// - Invisible static 2002 room bounce-fill lights (e.g. DARKBLUE, [72,88,91], [244,236,208]) -> 0.0
inline float vobLightVolScale(bool isStatic, bool hasAni, bool hasCookie, bool hasFlicker, bool hasFireChild,
                              float r, float g, float b) {
  if(!isStatic || hasAni || hasCookie || hasFlicker || hasFireChild)
    return 1.f;
  const float maxC = std::max(r, std::max(g, b));
  const float minC = std::min(r, std::min(g, b));
  const float sat  = (maxC > 1e-4f) ? (maxC - minC) / maxC : 0.f;
  if(sat >= 0.58f && maxC >= 0.45f)
    return 0.75f;
  return 0.f;
  }

// Dual-lobe Henyey-Greenstein phase function (mirrors light_vol.frag).
// Integrates to 1.0 over the full 4*pi sphere (80% forward Mie aureole + 20% isotropic air haze).
inline float dualPhase(float cosTheta, float g = DefaultMieG) {
  constexpr float Inv4Pi = 1.f / (4.f * 3.14159265358979323846f);
  const float c = std::clamp(cosTheta, -1.f, 1.f);
  const float gc = std::clamp(g, -0.9f, 0.9f);
  const float g2 = gc * gc;
  const float denom = std::max(1.f + g2 - 2.f * gc * c, 1e-4f);
  const float hg = (1.f - g2) * Inv4Pi / (denom * std::sqrt(denom));
  return 0.80f * hg + 0.20f * Inv4Pi;
  }

// Equi-angular integral of 1 / (D^2 + (t - tClosest)^2) over [t0, t1] equals (thetaB - thetaA) / D.
// Used to verify the importance-sampling weight cancels the 1/d^2 point-light singularity.
inline float equiAngularIntegral(float t0, float t1, float tClosest, float D) {
  if(t1 <= t0 || D <= 1e-4f)
    return 0.f;
  const float thetaA = std::atan2(t0 - tClosest, D);
  const float thetaB = std::atan2(t1 - tClosest, D);
  return std::max(0.f, thetaB - thetaA) / D;
  }

// Soft hue-preserving HDR luminance knee (mirrors light_vol_apply.frag).
inline float compressLuminance(float lum, float knee = DefaultKnee, float maxLum = DefaultMaxLum) {
  if(lum <= knee || maxLum <= knee)
    return lum;
  const float span = maxLum - knee;
  return knee + span * (1.f - std::exp(-(lum - knee) / span));
  }

inline bool parseSwitch(std::string_view raw, bool& out) {
  if(raw == "1" || raw == "on" || raw == "true" || raw == "yes") {
    out = true;
    return true;
    }
  if(raw == "0" || raw == "off" || raw == "false" || raw == "no") {
    out = false;
    return true;
    }
  return false;
  }

} // namespace VolumetricLights
