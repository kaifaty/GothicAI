#pragma once

#include <Tempest/Vec>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

// Dynamic scene color grading evaluated smoothly on CPU from sun elevation, interior sky visibility,
// dialogue focus, and underwater state (reports/render-features/2026-11-30-grading-dof/README.md).
// [INTERNAL] grading=natural|gothic|vivid|off; OPENGOTHIC_GRADING overrides INI.
namespace Grading {

enum class Mode : uint32_t {
  Off     = 0,
  Natural = 1, // subtle filmic polish: cool daytime shadows, warm golden hour & interiors, clean night indigo
  Gothic  = 2, // deeper atmospheric contrast and stronger warm/cool split
  Vivid   = 3, // slightly warmer, richer RPG fantasy vibrance
  };

struct Params {
  Tempest::Vec4 balance    = {1.f, 1.f, 1.f, 0.f};   // rgb: linear white balance/gain, a: vibrance
  Tempest::Vec4 shadows    = {1.f, 1.f, 1.f, 0.22f}; // rgb: shadow tint multiplier, a: shadow pivot luma
  Tempest::Vec4 highlights = {1.f, 1.f, 1.f, 0.f};   // rgb: highlight tint multiplier, a: vignette strength
  };

inline const char* modeName(Mode m) {
  switch(m) {
    case Mode::Off:     return "off";
    case Mode::Natural: return "natural";
    case Mode::Gothic:  return "gothic";
    case Mode::Vivid:   return "vivid";
    }
  return "natural";
  }

inline bool parseMode(std::string_view s, Mode& out) {
  if(s=="off" || s=="none" || s=="0") {
    out = Mode::Off;
    return true;
    }
  if(s=="natural" || s=="subtle" || s=="1") {
    out = Mode::Natural;
    return true;
    }
  if(s=="gothic" || s=="moody" || s=="2") {
    out = Mode::Gothic;
    return true;
    }
  if(s=="vivid" || s=="warm" || s=="3") {
    out = Mode::Vivid;
    return true;
    }
  return false;
  }

inline float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

inline Tempest::Vec4 lerp4(Tempest::Vec4 a, Tempest::Vec4 b, float t) {
  return {
    a.x + (b.x - a.x) * t,
    a.y + (b.y - a.y) * t,
    a.z + (b.z - a.z) * t,
    a.w + (b.w - a.w) * t,
    };
  }

inline Params lerpParams(const Params& a, const Params& b, float t) {
  return {
    lerp4(a.balance,    b.balance,    t),
    lerp4(a.shadows,    b.shadows,    t),
    lerp4(a.highlights, b.highlights, t),
    };
  }

inline Params neutral() {
  return {};
  }

// Evaluate smooth grading coefficients for the current frame.
// `sunY`: normalized sunDir.y (day > 0.25, golden hour -0.04..0.25, night < -0.04).
// `skyVis`: camera sky visibility 0..1 (1 outdoors, 0 closed indoor room).
// `dialogBlend`: 0..1 dialogue focus factor (adds subtle vignette emphasis).
inline Params evaluate(Mode mode, float sunY, float skyVis, bool underWater, float dialogBlend) {
  if(mode==Mode::Off || underWater)
    return neutral();

  const float wNight  = 1.f - smoothstep(-0.08f, 0.06f, sunY);
  const float wGolden = smoothstep(-0.08f, 0.05f, sunY) * (1.f - smoothstep(0.14f, 0.34f, sunY));
  const float wDay    = std::max(0.f, 1.f - wNight - wGolden);
  const float wIndoor = 1.f - std::clamp(skyVis, 0.f, 1.f);
  const float dlg     = std::clamp(dialogBlend, 0.f, 1.f);

  Params day, golden, night, indoor;
  float  dlgVignette = 0.08f;

  if(mode==Mode::Natural) {
    // Clean filmic polish: cool slate daytime shadows, warm sunlit highlights, rich golden hour, cozy interiors.
    day    = {{1.01f, 1.00f, 0.98f, 0.10f}, {0.93f, 0.97f, 1.06f, 0.24f}, {1.04f, 1.01f, 0.96f, 0.13f}};
    golden = {{1.07f, 1.00f, 0.90f, 0.12f}, {0.91f, 0.95f, 1.08f, 0.24f}, {1.09f, 1.00f, 0.88f, 0.16f}};
    night  = {{0.94f, 0.98f, 1.07f, 0.05f}, {0.92f, 0.96f, 1.08f, 0.18f}, {1.03f, 1.00f, 0.96f, 0.16f}};
    indoor = {{1.05f, 1.00f, 0.93f, 0.07f}, {0.95f, 0.98f, 1.04f, 0.18f}, {1.06f, 1.00f, 0.92f, 0.15f}};
    dlgVignette = 0.08f;
    }
  else if(mode==Mode::Gothic) {
    // Moody dark-fantasy Khorinis palette: cooler deep shadows, warmer firelight & golden sun, stronger vignette.
    day    = {{0.97f, 0.99f, 1.02f, 0.04f}, {0.87f, 0.94f, 1.11f, 0.28f}, {1.07f, 1.01f, 0.93f, 0.21f}};
    golden = {{1.10f, 0.99f, 0.85f, 0.09f}, {0.86f, 0.92f, 1.12f, 0.26f}, {1.12f, 1.00f, 0.84f, 0.23f}};
    night  = {{0.89f, 0.96f, 1.13f, 0.02f}, {0.87f, 0.93f, 1.14f, 0.20f}, {1.08f, 1.00f, 0.90f, 0.23f}};
    indoor = {{1.08f, 0.99f, 0.88f, 0.05f}, {0.89f, 0.95f, 1.10f, 0.20f}, {1.10f, 1.00f, 0.86f, 0.21f}};
    dlgVignette = 0.09f;
    }
  else { // Mode::Vivid
    // Lush warm RPG fantasy palette with higher selective vibrance and bright sunlit stone/foliage.
    day    = {{1.04f, 1.01f, 0.94f, 0.22f}, {0.94f, 0.98f, 1.05f, 0.22f}, {1.06f, 1.02f, 0.93f, 0.09f}};
    golden = {{1.11f, 1.02f, 0.87f, 0.24f}, {0.92f, 0.96f, 1.08f, 0.22f}, {1.11f, 1.02f, 0.86f, 0.12f}};
    night  = {{0.95f, 0.99f, 1.07f, 0.14f}, {0.93f, 0.97f, 1.08f, 0.18f}, {1.04f, 1.00f, 0.95f, 0.12f}};
    indoor = {{1.07f, 1.02f, 0.91f, 0.18f}, {0.95f, 0.98f, 1.04f, 0.18f}, {1.08f, 1.02f, 0.90f, 0.11f}};
    dlgVignette = 0.07f;
    }

  const float sum = std::max(wDay + wGolden + wNight, 1e-5f);
  auto blend3 = [&](Tempest::Vec4 a, Tempest::Vec4 b, Tempest::Vec4 c) -> Tempest::Vec4 {
    return {
      (a.x*wDay + b.x*wGolden + c.x*wNight) / sum,
      (a.y*wDay + b.y*wGolden + c.y*wNight) / sum,
      (a.z*wDay + b.z*wGolden + c.z*wNight) / sum,
      (a.w*wDay + b.w*wGolden + c.w*wNight) / sum,
      };
    };

  Params outdoor;
  outdoor.balance    = blend3(day.balance,    golden.balance,    night.balance);
  outdoor.shadows    = blend3(day.shadows,    golden.shadows,    night.shadows);
  outdoor.highlights = blend3(day.highlights, golden.highlights, night.highlights);

  Params res = lerpParams(outdoor, indoor, wIndoor * 0.85f);
  res.highlights.w = std::clamp(res.highlights.w + dlgVignette * dlg, 0.f, 0.45f);
  return res;
  }

} // namespace Grading
