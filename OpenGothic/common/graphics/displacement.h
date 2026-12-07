#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

// Nanite Geometric Displacement metadata & culling bounds helpers
// (docs/nanite-geometry-plan.md Phase 3; reports/engine/2026-12-07-nanite-phase3/README.md).
//
// Height map lives in ORM alpha (DXT5/BC3, mutually exclusive with emissive), optionally ORM red (AO),
// or a dedicated linear height texture ("height" path in materials.json, reusing Bucket::fringeTex).
// Runtime switch: [INTERNAL] displacement=0|1 (default 0 in Step 3.1); OPENGOTHIC_DISPLACEMENT=0|1 overrides INI.
namespace Displacement {

enum class Source : uint8_t {
  OrmAlpha  = 0, // height map packed in orm.a (DXT5/BC3 independent 8-bit channel)
  OrmAo     = 1, // optional AO-derived height from orm.r
  HeightMap = 2, // dedicated linear height texture (bound via fringeTex / BK2_DISPLACEMENT_TEX)
  };

constexpr float    DefaultScaleCm     = 4.0f;
constexpr float    MaxScaleCm         = 50.0f;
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

inline std::optional<bool>& enabledOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline bool envEnabledDefault() {
  bool on = false;
  if(const char* env = std::getenv("OPENGOTHIC_DISPLACEMENT"); env!=nullptr && *env!='\0')
    parseSwitch(env, on);
  return on;
  }

inline bool enabled() {
  if(const auto& ov = enabledOverride(); ov.has_value())
    return *ov;
  return envEnabledDefault();
  }

inline void setEnabled(std::optional<bool> ov) {
  enabledOverride() = ov;
  }

// Strict parser for materials.json "displacement":
//   - bool: true -> DefaultScaleCm (4 cm, orm.a), false -> off
//   - number: scale_cm in [0..MaxScaleCm] (orm.a)
//   - object: { "scale_cm", "center", "max_subdiv", "fade_start_cm", "fade_end_cm", "source", "height" }
// Separate "height" texture path is validated & resolved by caller via pathIn().
template<class Value>
bool parseParams(const Value& v, Params& out, bool& hasSeparateHeight) {
  hasSeparateHeight = false;
  Params p;
  if(v.IsBool()) {
    p.scaleCm = v.GetBool() ? DefaultScaleCm : 0.f;
    out = p;
    return true;
    }
  if(v.IsNumber()) {
    const double s = v.GetDouble();
    if(!std::isfinite(s) || s < 0.0 || s > double(MaxScaleCm))
      return false;
    p.scaleCm = float(s);
    out = p;
    return true;
    }
  if(!v.IsObject())
    return false;

  for(const auto& m : v.GetObject()) {
    const std::string_view key(m.name.GetString(), m.name.GetStringLength());
    if(key!="scale_cm" && key!="center" && key!="max_subdiv" &&
       key!="fade_start_cm" && key!="fade_end_cm" && key!="source" && key!="height")
      return false;
    }

  p.scaleCm = DefaultScaleCm;
  auto number = [&](const char* field, float& dst, double minVal, double maxVal) {
    const auto it = v.FindMember(field);
    if(it==v.MemberEnd())
      return true;
    if(!it->value.IsNumber())
      return false;
    const double x = it->value.GetDouble();
    if(!std::isfinite(x) || x < minVal || x > maxVal)
      return false;
    dst = float(x);
    return true;
    };

  if(!number("scale_cm",      p.scaleCm,     0.0, double(MaxScaleCm)) ||
     !number("center",        p.center,      0.0, 1.0) ||
     !number("fade_start_cm", p.fadeStartCm, 0.0, double(MaxFadeCm)) ||
     !number("fade_end_cm",   p.fadeEndCm,   0.0, double(MaxFadeCm)))
    return false;

  if(const auto sub = v.FindMember("max_subdiv"); sub!=v.MemberEnd()) {
    if(!sub->value.IsInt())
      return false;
    const int s = sub->value.GetInt();
    if(s < int(MinSubdiv) || s > int(MaxSubdiv))
      return false;
    p.maxSubdiv = uint8_t(s);
    }

  bool explicitSource = false;
  if(const auto src = v.FindMember("source"); src!=v.MemberEnd()) {
    if(!src->value.IsString())
      return false;
    const std::string_view sv(src->value.GetString(), src->value.GetStringLength());
    if(sv=="alpha" || sv=="orm_a")
      p.source = Source::OrmAlpha;
    else if(sv=="ao" || sv=="orm_r")
      p.source = Source::OrmAo;
    else if(sv=="height" || sv=="map")
      p.source = Source::HeightMap;
    else
      return false;
    explicitSource = true;
    }

  if(v.HasMember("height")) {
    if(explicitSource && p.source!=Source::HeightMap)
      return false;
    p.source = Source::HeightMap;
    hasSeparateHeight = true;
    }
  else if(p.source==Source::HeightMap) {
    return false; // source="height" requires a "height" texture path
    }

  if(p.scaleCm > 0.f && !(p.fadeEndCm > p.fadeStartCm))
    return false;

  out = p;
  return true;
  }

} // namespace Displacement
