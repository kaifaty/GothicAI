#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace VolumetricClouds {

// Volumetric 3D cloudscapes, ground cloud shadows and rain/storm sky
// (docs/graphics-plan.md Stage 6 / B8; reports/render-features/2026-12-01-volumetric-clouds/README.md).
// [INTERNAL] volumetricClouds=1 (0 falls back to legacy 2D sky textures);
// OPENGOTHIC_VOLUMETRIC_CLOUDS=0|1 overrides INI; bench `clouds off|on|default [coverage]`.

constexpr float ClearBaseHeightM = 1400.f;  // cumulus cloud base in fair weather (meters)
constexpr float StormBaseHeightM = 1050.f;  // lowered nimbostratus base in heavy rain (meters)
constexpr float TopHeightM       = 3800.f;  // cloud shell top (meters)

constexpr float ClearCoverage    = 0.50f;   // picturesque cumulus banks with generous blue-sky windows
constexpr float StormCoverage    = 0.88f;   // dense dramatic storm deck in heavy rain

constexpr float ClearDensity     = 0.044f;  // base extinction sigma_t (1/m)
constexpr float StormDensity     = 0.086f;  // heavier rain-cloud optical thickness (1/m)

constexpr float WindSpeedXM      = 18.f;    // horizontal wind drift X (m/s)
constexpr float WindSpeedZM      = 7.f;     // horizontal wind drift Z (m/s)
constexpr float WeatherTileM     = 18000.f; // world-space period of the 2D weather map (meters)
constexpr float WindWrapM        = WeatherTileM * 64.f; // exact tile-multiple wrap for float32 precision

constexpr float DefaultHgFwd     = 0.78f;   // forward Mie silver-lining lobe
constexpr float DefaultHgBack    = -0.25f;  // soft back-scattering lobe
constexpr float DefaultHgBlend   = 0.72f;   // forward/back lobe blend weight

struct Params {
  // x: coverage [0..1], y: extinction density (1/m), z: stormFactor [0..1], w: enabled (1 or 0)
  Tempest::Vec4 cloudParams = {ClearCoverage, ClearDensity, 0.f, 0.f};
  // xy: world-space wind scroll offset (meters), z: baseHeightM, w: topHeightM
  Tempest::Vec4 cloudWind   = {0.f, 0.f, ClearBaseHeightM, TopHeightM};
  };

inline float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

inline float computeStormFactor(float rainIntensity, float wetness, float coverageOverride = -1.f) {
  const float rain  = std::clamp(rainIntensity, 0.f, 1.f);
  const float wet   = std::clamp(wetness, 0.f, 1.f);
  float storm = std::clamp(std::max(rain, wet * 0.45f), 0.f, 1.f);
  if(coverageOverride >= 0.f) {
    const float covStorm = smoothstep(0.72f, 0.95f, std::clamp(coverageOverride, 0.f, 1.f)) * 0.65f;
    storm = std::max(storm, covStorm);
    }
  return std::clamp(storm, 0.f, 1.f);
  }

inline float computeCoverage(float stormFactor, float coverageOverride = -1.f) {
  if(coverageOverride >= 0.f)
    return std::clamp(coverageOverride, 0.f, 1.f);
  const float s = std::clamp(stormFactor, 0.f, 1.f);
  return ClearCoverage + (StormCoverage - ClearCoverage) * s;
  }

inline float computeDensity(float stormFactor) {
  const float s = std::clamp(stormFactor, 0.f, 1.f);
  return ClearDensity + (StormDensity - ClearDensity) * s;
  }

inline float computeBaseHeightM(float stormFactor) {
  const float s = std::clamp(stormFactor, 0.f, 1.f);
  return ClearBaseHeightM + (StormBaseHeightM - ClearBaseHeightM) * s;
  }

inline Params evaluate(bool enabled, float rainIntensity, float wetness,
                       float coverageOverride, uint64_t tickMs) {
  Params p;
  if(!enabled) {
    p.cloudParams = {ClearCoverage, ClearDensity, 0.f, 0.f};
    p.cloudWind   = {0.f, 0.f, ClearBaseHeightM, TopHeightM};
    return p;
    }

  const float storm = computeStormFactor(rainIntensity, wetness, coverageOverride);
  const float cov   = computeCoverage(storm, coverageOverride);
  const float dens  = computeDensity(storm);
  const float baseH = computeBaseHeightM(storm);

  // Subtle acceleration in storm winds; deterministic wrap on an exact multiple of WeatherTileM.
  const float timeSec = float(tickMs) * 0.001f;
  const float windX   = std::fmod(timeSec * WindSpeedXM, WindWrapM);
  const float windZ   = std::fmod(timeSec * WindSpeedZM, WindWrapM);

  p.cloudParams = {cov, dens, storm, 1.f};
  p.cloudWind   = {windX, windZ, baseH, TopHeightM};
  return p;
  }

// Henyey-Greenstein phase function (normalised over the 4*pi sphere).
inline float henyeyGreenstein(float cosTheta, float g) {
  constexpr float Inv4Pi = 1.f / (4.f * 3.14159265358979323846f);
  const float c     = std::clamp(cosTheta, -1.f, 1.f);
  const float gc    = std::clamp(g, -0.95f, 0.95f);
  const float g2    = gc * gc;
  const float denom = std::max(1.f + g2 - 2.f * gc * c, 1e-4f);
  return (1.f - g2) * Inv4Pi / (denom * std::sqrt(denom));
  }

// Dual-lobe HG phase function: crisp forward silver lining + soft back scattering.
inline float dualPhase(float cosTheta, float gFwd = DefaultHgFwd, float gBack = DefaultHgBack,
                       float blend = DefaultHgBlend) {
  const float fwd  = henyeyGreenstein(cosTheta, gFwd);
  const float back = henyeyGreenstein(cosTheta, gBack);
  return back + (fwd - back) * std::clamp(blend, 0.f, 1.f);
  }

// 3-octave Wrenninge/Schneider multi-scattering approximation (mirrors clouds_volumetric.glsl).
inline float multiScatterLight(float opticalDepth, float cosTheta) {
  const float tau = std::max(opticalDepth, 0.f);
  float sum = 0.f;
  float a   = 1.f;
  float b   = 1.f;
  float c   = 1.f;
  for(int octave = 0; octave < 3; ++octave) {
    const float ph = dualPhase(cosTheta, DefaultHgFwd * c, DefaultHgBack * c, DefaultHgBlend);
    sum += a * std::exp(-tau * b) * ph;
    a *= 0.52f;
    b *= 0.48f;
    c *= 0.50f;
    }
  return sum;
  }

// Ground cloud shadow attenuation in [floor, 1.0] (mirrors evalCloudShadow in clouds_volumetric.glsl).
inline float cloudShadowAttenuation(float cloudColumnDensity, float stormFactor, float sunDirY) {
  if(sunDirY <= 0.01f)
    return 1.f;
  const float d        = std::clamp(cloudColumnDensity, 0.f, 4.f);
  const float s        = std::clamp(stormFactor, 0.f, 1.f);
  const float lowFade  = smoothstep(0.02f, 0.16f, sunDirY);
  const float minTrans = 0.30f + (0.16f - 0.30f) * s;
  const float rawTrans = minTrans + (1.f - minTrans) * std::exp(-d * 1.45f);
  return 1.f + (rawTrans - 1.f) * lowFade;
  }

// Volumetric cloud god-ray (crepuscular shaft) multiplier (mirrors evalCloudShaftFactor in fog.frag).
inline float cloudShaftFactor(float cosTheta, float sunDirY, float cloudVis) {
  if(sunDirY <= 0.01f)
    return 1.f;
  const float vis        = std::clamp(cloudVis, 0.f, 1.f);
  const float c          = std::max(std::clamp(cosTheta, -1.f, 1.f), 0.f);
  const float sunAlign   = (c * c) * (c * c) * smoothstep(0.01f, 0.18f, sunDirY);
  const float shaftBoost = 1.f + sunAlign * 0.55f * smoothstep(0.45f, 0.95f, vis);
  return vis * shaftBoost;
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

} // namespace VolumetricClouds
