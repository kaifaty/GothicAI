#pragma once

#include "graphics/wetness.h"

#include <Tempest/Point>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

// Per-NPC hair wetness state machine: combines global rain (Wetness::State), overhead shelter exposure
// (roof / overhang / indoor occlusion), and water immersion (swimming / diving) with physical soaking and
// drying time constants. Header-only and GPU-free so CPU contracts can verify every transition directly.
// Costs 0.000 ms in dry weather: when world rain/wetness is zero and the NPC is dry and out of water,
// no shelter queries or updates run.
namespace HairWetness {

constexpr float SoakRatePerSec     = 1.f / 18.f; // 0 -> 1 in ~18 s of full open-sky downpour
constexpr float SwimSoakRatePerSec = 1.f / 1.5f; // splashing while swimming soaks hair rapidly to ~0.9
constexpr float DiveSoakRatePerSec = 1.f / 0.25f; // submerging head soaks hair to 1.0 almost instantly
constexpr float DryRateShadePerSec = 1.f / 75.f; // 1 -> 0 in ~75 s indoors / shade / night
constexpr float DryRateSunPerSec   = 1.f / 45.f; // 1 -> 0 in ~45 s in direct sunlight

constexpr float ShelterCacheSec    = 0.25f; // re-query overhead shelter at most every 0.25 s
constexpr float ShelterMoveCm      = 25.f;  // or immediately when the head moves > 25 cm

struct State final {
  float         wetness          = 0.f;    // 0..1 effective hair wetness
  float         shelterExposure  = 1.f;    // 0 = fully sheltered under roof, 1 = open sky
  float         shelterAgeSec    = 100.f;  // elapsed seconds since last shelter query
  Tempest::Vec3 lastShelterPos   = {};
  bool          hasShelterSample = false;
  };

inline bool enabled() {
  static const bool on = [] {
    const char* e = std::getenv("OPENGOTHIC_HAIR_WETNESS");
    return e == nullptr || std::atoi(e) != 0;
    }();
  return on;
  }

// Returns true when an overhead shelter query is actually needed (strictly false in dry weather).
inline bool needsShelterQuery(const State& st, const Wetness::State& worldWet, bool instantOverride,
                              const Tempest::Vec3& headPosCm) {
  const bool weatherWet = worldWet.rainIntensity > 0.001f || (instantOverride && worldWet.wetness > 0.001f);
  if(!weatherWet)
    return false;
  if(!st.hasShelterSample || instantOverride)
    return true;
  if(st.shelterAgeSec >= ShelterCacheSec)
    return true;
  const Tempest::Vec3 d = headPosCm - st.lastShelterPos;
  return (d.x * d.x + d.y * d.y + d.z * d.z) >= (ShelterMoveCm * ShelterMoveCm);
  }

inline void recordShelter(State& st, float exposure, const Tempest::Vec3& headPosCm) {
  st.shelterExposure  = std::clamp(exposure, 0.f, 1.f);
  st.shelterAgeSec    = 0.f;
  st.lastShelterPos   = headPosCm;
  st.hasShelterSample = true;
  }

// Advance per-NPC hair wetness by dtSec.
//   worldWet:        global rain/wetness state from Renderer::wet
//   instantOverride: true when bench `rain`/`wet` command forces immediate steady-state
//   waterImmersion:  0 = dry, 0.9 = swimming, 1.0 = diving (head submerged)
//   sunY:            sun direction Y in [-1, 1] (accelerates drying under open sun)
inline float step(State& st, float dtSec, const Wetness::State& worldWet, bool instantOverride,
                  float waterImmersion, float sunY = 0.f) {
  const float dt    = std::clamp(dtSec, 0.f, 10.f);
  const float water = std::clamp(waterImmersion, 0.f, 1.f);
  const float rain  = std::clamp(worldWet.rainIntensity, 0.f, 1.f);
  const float exp   = st.hasShelterSample ? std::clamp(st.shelterExposure, 0.f, 1.f) : 1.f;
  st.shelterAgeSec  = std::min(st.shelterAgeSec + dt, 100.f);

  // Fast exit in dry weather when hair is already completely dry and out of water.
  if(st.wetness <= 0.0005f && rain <= 0.001f && water <= 0.001f &&
     (!instantOverride || worldWet.wetness <= 0.001f)) {
    st.wetness = 0.f;
    return 0.f;
    }

  // Instant bench override (`rain`/`wet`): snap directly to steady-state for reproducible A/B stills,
  // still respecting roof shelter (`exp == 0` under a roof -> dry hair unless in water!).
  if(instantOverride) {
    const float rainTarget = std::clamp(worldWet.wetness, 0.f, 1.f) * exp;
    st.wetness             = std::max(rainTarget, water);
    return st.wetness;
    }

  // 1. Water immersion (diving / swimming) dominates rain and soaks very fast.
  if(water > 0.001f) {
    const float rate = water >= 0.95f ? DiveSoakRatePerSec : SwimSoakRatePerSec;
    if(st.wetness < water)
      st.wetness = std::min(water, st.wetness + rate * dt);
    return st.wetness;
    }

  // 2. Active rainfall under open sky / partial overhang.
  const float effRain = rain * exp;
  if(effRain > 0.001f) {
    const float targetWet = std::clamp(0.35f + 0.65f * std::sqrt(effRain), 0.f, 1.f) *
                            std::clamp(0.25f + 0.75f * exp, 0.f, 1.f);
    if(st.wetness < targetWet) {
      st.wetness = std::min(targetWet, st.wetness + SoakRatePerSec * (0.35f + 0.65f * effRain) * dt);
      } else {
      st.wetness = std::max(targetWet, st.wetness - DryRateShadePerSec * 0.5f * dt);
      }
    return st.wetness;
    }

  // 3. Dry weather or sheltered under roof: dry gradually (faster in direct sunlight under open sky).
  const float sunFactor = std::clamp(sunY * 2.f, 0.f, 1.f) * exp;
  const float dryRate   = DryRateShadePerSec + (DryRateSunPerSec - DryRateShadePerSec) * sunFactor;
  st.wetness            = std::max(0.f, st.wetness - dryRate * dt);
  return st.wetness;
  }

} // namespace HairWetness
