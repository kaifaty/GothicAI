#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string_view>

// Rain-driven wet surfaces, puddles, ripples, and roof shelter parameters
// (docs/graphics-plan.md Stage 3; reports/render-features/2026-12-01-wet-pom/README.md).
// [INTERNAL] rainWetness=1 (0 turns off); JIVAT_RAIN_WETNESS=0|1 overrides INI;
// bench `rain <0..1|off|default>` and `wet <0..1|off|default>`; Marvin `zstartrain`/`zstoprain`.
namespace Wetness {

constexpr uint32_t FlagHasOrm   = 1u << 0;
constexpr uint32_t FlagHasRt    = 1u << 1;
constexpr uint32_t FlagHasShore = 1u << 2;
constexpr uint32_t FlagHasTrace = 1u << 3;

// Physical time constants for rain soaking and post-rain drying (seconds).
constexpr float AccumRatePerSec     = 1.f / 25.f; // 0 -> 1 in ~25 s of full rain
constexpr float DryRateShadePerSec  = 1.f / 90.f; // 1 -> 0 in ~90 s in shade/night
constexpr float DryRateSunPerSec    = 1.f / 60.f; // 1 -> 0 in ~60 s in direct sunlight

struct State {
  float rainIntensity   = 0.f; // 0..1 active rainfall (drives live raindrop ripples & accumulation)
  float wetness         = 0.f; // 0..1 surface dampness (porous darkening & roughness drop)
  float puddleLevel     = 0.f; // 0..1 standing puddle coverage (forms after initial dampness)
  float rippleIntensity = 0.f; // 0..1 animated concentric ripple amplitude on puddles
  };

// Push constant layout shared verbatim with shader/lighting/wet_surface.frag (80 bytes, std140/std430).
struct Push {
  float    wetness         = 0.f;
  float    puddleLevel     = 0.f;
  float    rippleIntensity = 0.f;
  float    timeSec         = 0.f;
  uint32_t flags           = 0u;
  float    shoreOriginX    = 0.f;
  float    shoreOriginZ    = 0.f;
  float    shoreInvExtent  = 0.f;
  float    sprayBottom[4]  = {}; // xyz: nearest waterfall plunge base (cm), w: spray radius (cm; 0 = none)
  float    sprayTop[4]     = {}; // xyz: nearest waterfall crest top (cm), w: spray wetness strength [0..1]
  float    trace[4]        = {}; // x: the water solver's time (s), with FlagHasTrace
  };
static_assert(sizeof(Push)==80, "Wetness::Push must be 80 bytes to match GLSL push constant layout");

inline float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

inline float puddleFromWetness(float wetness) {
  return smoothstep(0.22f, 0.92f, std::clamp(wetness, 0.f, 1.f));
  }

// Standing puddle distance fade (mirrors wetPuddleDistanceFade in shader/lighting/wetness.glsl):
// keeps crisp puddles in the near/mid field (0..18 m) and fades them smoothly into wet stone by 42 m
// so distant piers/streets don't turn into bright sky sheets behind sub-pixel ATEST grass tufts.
constexpr float PuddleFadeStartCm = 1800.f;
constexpr float PuddleFadeEndCm   = 4200.f;
constexpr float PuddleBaseRough   = 0.022f;

inline float puddleDistanceFade(float camDistCm) {
  return 1.f - smoothstep(PuddleFadeStartCm, PuddleFadeEndCm, camDistCm);
  }

// Grazing-angle roughness softening for mid/far standing puddles (mirrors wetPuddleRoughness in wetness.glsl):
// close/steep puddles stay sharp 0.022 mirrors; shallow distant angles lift slightly to avoid flat chrome slabs.
inline float puddleRoughness(float camDistCm, float viewUp) {
  const float grazing = 1.f - smoothstep(0.06f, 0.24f, std::max(viewUp, 0.f));
  const float distW   = smoothstep(800.f, 2200.f, camDistCm);
  return PuddleBaseRough + 0.075f * grazing * distW;
  }

// Advance wetness state by dtSec toward targetRain in [0, 1].
inline void step(State& st, float dtSec, float targetRain, float sunY = 0.f) {
  const float dt   = std::clamp(dtSec, 0.f, 10.f);
  const float rain = std::clamp(targetRain, 0.f, 1.f);
  st.rainIntensity = rain;

  if(rain > 0.001f) {
    // Soak toward full saturation proportional to rain rate; light drizzle saturates lower than heavy downpour.
    const float targetWet = std::clamp(0.35f + 0.65f * std::sqrt(rain), 0.f, 1.f);
    if(st.wetness < targetWet)
      st.wetness = std::min(targetWet, st.wetness + AccumRatePerSec * (0.35f + 0.65f * rain) * dt);
    else
      st.wetness = std::max(targetWet, st.wetness - DryRateShadePerSec * 0.5f * dt);
    } else {
    const float sunFactor = std::clamp(sunY * 2.f, 0.f, 1.f);
    const float dryRate   = DryRateShadePerSec + (DryRateSunPerSec - DryRateShadePerSec) * sunFactor;
    st.wetness = std::max(0.f, st.wetness - dryRate * dt);
    }

  st.puddleLevel     = puddleFromWetness(st.wetness);
  st.rippleIntensity = rain * smoothstep(0.05f, 0.35f, st.puddleLevel);
  }

// Immediate state for bench overrides or instant rain jump (rain in [0,1], optional explicit wetness >= 0).
inline State makeInstant(float rain, float wetOverride = -1.f) {
  State st;
  st.rainIntensity = std::clamp(rain, 0.f, 1.f);
  if(wetOverride >= 0.f) {
    st.wetness = std::clamp(wetOverride, 0.f, 1.f);
    } else if(st.rainIntensity > 0.001f) {
    st.wetness = std::clamp(0.35f + 0.65f * std::sqrt(st.rainIntensity), 0.f, 1.f);
    } else {
    st.wetness = 0.f;
    }
  st.puddleLevel     = puddleFromWetness(st.wetness);
  st.rippleIntensity = st.rainIntensity * smoothstep(0.05f, 0.35f, st.puddleLevel);
  return st;
  }

inline Push makePush(const State& st, uint64_t tickMs, bool hasOrm, bool hasRt,
                     bool hasShore = false, float shoreOriginX = 0.f, float shoreOriginZ = 0.f,
                     float shoreInvExtent = 0.f,
                     const float* sprayBottom4 = nullptr, const float* sprayTop4 = nullptr) {
  Push p;
  p.wetness         = std::clamp(st.wetness, 0.f, 1.f);
  p.puddleLevel     = std::clamp(st.puddleLevel, 0.f, 1.f);
  p.rippleIntensity = std::clamp(st.rippleIntensity, 0.f, 1.f);
  // Wrap cleanly every 3600 s so sin/cos ripple phase stays crisp in float32.
  p.timeSec         = float(tickMs % 3600000ull) * 0.001f;
  p.flags           = (hasOrm ? FlagHasOrm : 0u) | (hasRt ? FlagHasRt : 0u) | (hasShore ? FlagHasShore : 0u);
  p.shoreOriginX    = shoreOriginX;
  p.shoreOriginZ    = shoreOriginZ;
  p.shoreInvExtent  = shoreInvExtent;
  if(sprayBottom4!=nullptr && sprayTop4!=nullptr) {
    for(int i=0; i<4; ++i) {
      p.sprayBottom[i] = sprayBottom4[i];
      p.sprayTop[i]    = sprayTop4[i];
      }
    }
  return p;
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

inline bool parseLevel(std::string_view s, float& out) {
  if(s=="off" || s=="dry" || s=="none") {
    out = 0.f;
    return true;
    }
  if(s=="on" || s=="heavy" || s=="full") {
    out = 1.f;
    return true;
    }
  if(s=="light" || s=="damp" || s=="drizzle") {
    out = 0.45f;
    return true;
    }
  if(s.empty())
    return false;
  char buf[64] = {};
  if(s.size() >= sizeof(buf))
    return false;
  for(size_t i=0; i<s.size(); ++i)
    buf[i] = s[i];
  char* end = nullptr;
  const float val = std::strtof(buf, &end);
  if(end==buf || *end!='\0' || !std::isfinite(val))
    return false;
  out = std::clamp(val, 0.f, 1.f);
  return true;
  }

} // namespace Wetness
