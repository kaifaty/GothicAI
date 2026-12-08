#pragma once

#include <Tempest/Vec>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string_view>

// Screen-space Separable Subsurface Scattering (Jimenez SIGGRAPH 2015 / d'Eon 3-Gaussian human skin profile)
// + skin material tagging (reports/render-features/2026-12-01-skin-sss/README.md).
// [INTERNAL] skinSss=1 (0 turns off); OPENGOTHIC_SKIN_SSS=0|1 overrides INI; bench `sss off|on [widthCm] [strength]`.
namespace SkinSss {

struct Tap {
  float         offset; // normalized offset in [0, 1] of halfWidthCm (symmetrically sampled at +/-offset)
  Tempest::Vec3 weight; // RGB diffusion weight; w[0] + 2*sum(w[1..5]) == (1, 1, 1)
  };

// Tighter default diffusion span (1.0 cm full span, 0.55 blend) preserves 4K pore/wrinkle relief and specular
// micro-glint on weathered faces while keeping warm dermal translucency across smooth cheeks.
inline constexpr float DefaultWidthCm  = 1.0f;
inline constexpr float DefaultStrength = 0.55f;

// Exact Gaussian-CDF-integrated 11-tap (center + 5 symmetric pairs) 3-Gaussian human skin diffusion profile
// (normalized offsets over [0, 1] of halfWidthCm): epidermis 0.45 mm, upper dermis 1.60 mm, deep hemoglobin 4.60 mm.
inline const std::array<Tap, 6> Kernel = {{
  {0.00f, {0.31126f, 0.51081f, 0.70239f}},
  {0.12f, {0.15992f, 0.16044f, 0.10972f}},
  {0.27f, {0.09642f, 0.05325f, 0.02658f}},
  {0.46f, {0.05875f, 0.02081f, 0.00847f}},
  {0.70f, {0.02462f, 0.00849f, 0.00340f}},
  {1.00f, {0.00466f, 0.00161f, 0.00064f}},
  }};

// Push constant layout shared verbatim with shader/sss/sss_blur.frag (32 bytes, std140/std430).
struct Push {
  float    pxHalfPerInvZ = 0.f;    // pixel half-span at linZ = 1 cm (identical on Pass 0 & Pass 1 -> bit-exact early-out)
  float    depthFalloff  = 0.3125f;// cm^-1 bilateral depth rejection (1 / 3.2 cm across nose/chin silhouettes)
  float    strength      = 1.f;    // 0..1.5 visual scatter strength
  float    maxRadiusPx   = 28.f;   // max screen-space half-span in pixels (prevents undersampling at <20 cm)
  float    minStepPx     = 0.35f;  // early-out threshold in pixels (skips distant NPCs > ~20 m)
  uint32_t passIndex     = 0;      // 0 = horizontal demodulated irradiance blur, 1 = vertical + albedo remodulate
  uint32_t pad0          = 0;
  uint32_t pad1          = 0;
  };
static_assert(sizeof(Push)==32, "SkinSss::Push must be 32 bytes to match GLSL push constant layout");

inline Push makePush(uint32_t passIndex,
                     uint32_t widthPx,
                     uint32_t heightPx,
                     float    projY,
                     float    widthCm = DefaultWidthCm,
                     float    strength = DefaultStrength) {
  (void)widthPx;
  Push p;
  const float h            = std::max(float(heightPx), 1.f);
  const float clampedWidth = std::clamp(widthCm, 0.2f, 6.0f);
  // Half-span in NDC is (0.5 * widthCm * projY / linZ); in pixels it is 0.5 * h * NDC = 0.25 * widthCm * projY * h / linZ.
  p.pxHalfPerInvZ = 0.25f * clampedWidth * std::abs(projY) * h;
  p.depthFalloff  = 1.f / 3.2f;
  p.strength      = std::clamp(strength, 0.f, 2.f);
  p.maxRadiusPx   = 28.f * std::clamp(h / 1080.f, 0.5f, 2.5f);
  p.minStepPx     = 0.35f;
  p.passIndex     = passIndex;
  return p;
  }

// Auto-detect original Gothic human skin textures (faces & bare bodies/arms/hands) so every NPC in Khorinis
// benefits from Separable SSS without tagging armor cloth/metal/leather. Custom PBR skin materials may also
// explicitly set `"skin": true` in materials.json.
inline bool isGothicSkinTexture(std::string_view name) {
  if(name.empty())
    return false;
  // Strip any directory prefix.
  const size_t slash = name.find_last_of("/\\");
  if(slash!=std::string_view::npos)
    name.remove_prefix(slash + 1);
  // Strip extension if present.
  const size_t dot = name.rfind('.');
  if(dot!=std::string_view::npos)
    name = name.substr(0, dot);

  auto startsWithIgnoreCase = [](std::string_view s, std::string_view prefix) {
    if(s.size()<prefix.size())
      return false;
    for(size_t i=0; i<prefix.size(); ++i) {
      const unsigned char a = static_cast<unsigned char>(s[i]);
      const unsigned char b = static_cast<unsigned char>(prefix[i]);
      if(std::toupper(a)!=std::toupper(b))
        return false;
      }
    return true;
    };

  if(startsWithIgnoreCase(name, "HUM_HEAD_"))
    return true;
  if(startsWithIgnoreCase(name, "HUM_BODY_NAKED"))
    return true;
  return false;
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

} // namespace SkinSss
