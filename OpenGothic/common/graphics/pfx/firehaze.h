#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <vector>

#include "graphics/pfx/gpuparticles.h"

// Automatic engine-level refractive heat shimmer (`Renderer::drawHaze` / `mainGhost`) for all active open fires
// (campfires, wall/hand torches, braziers, hearths, forges, and ElementalField fire clusters) without requiring
// an external particles.d content pack (reports/render-features/2026-12-03-world-cloth-fire/README.md).
//
// Switches:
//   [INTERNAL] fireHaze=1 (default)
//   OPENGOTHIC_FIRE_HAZE=0|1|off|on
//   bench `firehaze on|off|default|stats`
namespace FireHaze {

enum class Scale : uint8_t {
  None  = 0,
  Small = 1, // wall/hand torches and small flames (~32 cm plume, 2.1 cm shift)
  Large = 2, // campfires, braziers, hearths, forges & ElementalField clusters (~64 cm plume, 2.9 cm shift)
  };

struct Source final {
  Tempest::Vec3 pos   = {};
  Scale         scale = Scale::None;
  };

struct Stats final {
  bool     enabled        = true;
  uint32_t activeSlots    = 0u;
  uint32_t candidates     = 0u;
  uint32_t explicitHazes  = 0u;
  bool     hasHaze        = false;
  };

constexpr uint32_t MaxSlots            = 16u;
constexpr float    MaxDistanceCm       = 1600.f; // 16 m: beyond ~12-16 m refraction < 1 px
constexpr float    ExplicitSkipDistCm  = 140.f;  // never double-haze an emitter that already has particles.d "haze"
constexpr float    MergeDistCm         = 55.f;   // merge co-located flames (e.g. stacked campfire tongues)

constexpr std::string_view AutoHazePrefix    = "__AUTO_FIRE_HAZE";
constexpr std::string_view AutoHazeSmallName = "__AUTO_FIRE_HAZE_SMALL";
constexpr std::string_view AutoHazeLargeName = "__AUTO_FIRE_HAZE_LARGE";

inline bool isAutoHazeName(std::string_view name) {
  return name.size() >= AutoHazePrefix.size() && name.substr(0, AutoHazePrefix.size()) == AutoHazePrefix;
  }

inline bool containsUpper(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || needle.size() > haystack.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool ok = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      char a = haystack[i + j];
      if(a >= 'a' && a <= 'z')
        a = char(a - ('a' - 'A'));
      if(a != needle[j]) {
        ok = false;
        break;
        }
      }
    if(ok)
      return true;
    }
  return false;
  }

inline Scale classifyFireScale(std::string_view name, float sizeCm = 0.f) {
  if(!GpuPfx::isFireEmitterName(name))
    return Scale::None;
  if(containsUpper(name, "TORCH") || containsUpper(name, "SMALL"))
    return Scale::Small;
  if(containsUpper(name, "CAMP") || containsUpper(name, "HOT") || containsUpper(name, "BIG") ||
     containsUpper(name, "HEARTH") || containsUpper(name, "BRAZIER") || containsUpper(name, "FORGE") ||
     containsUpper(name, "MEDIUM") || containsUpper(name, "LAVA") || containsUpper(name, "MAGMA"))
    return Scale::Large;
  if(sizeCm > 0.f && sizeCm <= 28.f)
    return Scale::Small;
  return Scale::Large;
  }

// Deduplicates nearby fire sources, skips fires already covered by an explicit particles.d "haze",
// and selects up to maxSlots closest active fires within MaxDistanceCm of viewerPos.
inline void selectClosestSources(const std::vector<Source>& candidates,
                                 const std::vector<Tempest::Vec3>& explicitHazePositions,
                                 const Tempest::Vec3& viewerPos,
                                 std::vector<Source>& out,
                                 uint32_t maxSlots = MaxSlots) {
  out.clear();
  if(candidates.empty() || maxSlots == 0u)
    return;

  const float maxD2  = MaxDistanceCm * MaxDistanceCm;
  const float skipD2 = ExplicitSkipDistCm * ExplicitSkipDistCm;
  const float mrgD2  = MergeDistCm * MergeDistCm;

  struct Ranked final {
    Source src;
    float  d2 = 0.f;
    };
  std::vector<Ranked> ranked;
  ranked.reserve(candidates.size());

  for(const auto& c : candidates) {
    if(c.scale == Scale::None)
      continue;
    const auto dp = c.pos - viewerPos;
    const float d2 = dp.quadLength();
    if(d2 > maxD2)
      continue;

    bool covered = false;
    for(const auto& eh : explicitHazePositions) {
      if((c.pos - eh).quadLength() <= skipD2) {
        covered = true;
        break;
        }
      }
    if(covered)
      continue;

    bool merged = false;
    for(auto& r : ranked) {
      if((c.pos - r.src.pos).quadLength() <= mrgD2) {
        if(uint8_t(c.scale) > uint8_t(r.src.scale))
          r.src.scale = c.scale;
        if(d2 < r.d2) {
          r.src.pos = c.pos;
          r.d2      = d2;
          }
        merged = true;
        break;
        }
      }
    if(!merged)
      ranked.push_back({c, d2});
    }

  std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
    return a.d2 < b.d2;
    });

  const size_t n = std::min<size_t>(ranked.size(), maxSlots);
  out.reserve(n);
  for(size_t i = 0; i < n; ++i)
    out.push_back(ranked[i].src);
  }

struct SwitchState final {
  bool ini   = true;
  int  bench = -1; // -1 = default, 0 = off, 1 = on
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline bool envSwitch(bool& out) {
  const char* e = std::getenv("OPENGOTHIC_FIRE_HAZE");
  if(e == nullptr || e[0] == '\0')
    return false;
  const std::string_view v = e;
  if(v == "0" || v == "off" || v == "false") {
    out = false;
    return true;
    }
  if(v == "1" || v == "on" || v == "true") {
    out = true;
    return true;
    }
  return false;
  }

inline void setSwitch(bool ini) {
  switchState().ini = ini;
  }

inline void setBenchSwitch(int mode) {
  switchState().bench = mode;
  }

inline bool enabled() {
  const auto& s = switchState();
  if(s.bench >= 0)
    return s.bench != 0;
  bool envVal = s.ini;
  if(envSwitch(envVal))
    return envVal;
  return s.ini;
  }

} // namespace FireHaze
