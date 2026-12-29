#pragma once

#include "displacementparams.h"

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
// Runtime switch: [INTERNAL] displacement=0|1 (default 0 in Step 3.1); JIVAT_DISPLACEMENT=0|1 overrides INI.
namespace Displacement {

constexpr float    DefaultScaleCm     = 4.0f;
constexpr float    MaxScaleCm         = 50.0f;
constexpr float    DefaultTargetPx    = 1.75f;    // micro-triangle target edge size in pixels (1.5-2.0 px)
constexpr float    MinTargetPx        = 0.5f;
constexpr float    MaxTargetPx        = 16.0f;
constexpr uint32_t VisIdDisplacedBit  = 0x80000000u;

struct HandoffWeights final {
  float disp = 0.f; // geometric displacement weight [0..1]
  float pom  = 0.f; // parallax occlusion mapping weight [0..1]
  };

// Coordinated relief handoff curve (Step 3.3):
//   0..fadeStartCm (0..8 m):         100% geometric displacement, 0% POM (no double relief)
//   fadeStartCm..fadeEndCm (8..16m): smooth crossfade from geometric displacement into POM
//   fadeEndCm..1.25*fadeEnd (16..20m): POM fades smoothly into normal map (C1 continuous at fadeEndCm)
inline HandoffWeights handoffWeights(float distCm, const Params& p) {
  if(!p.enabled())
    return {0.f, 1.f};
  const float dispW = p.fadeWeight(distCm);
  const float pomRamp = std::clamp(1.f - dispW, 0.f, 1.f);
  const float pomStart = p.fadeEndCm * 0.75f;
  const float pomEnd   = p.fadeEndCm * 1.25f;
  const float span     = pomEnd - pomStart;
  float pomOuter = 0.f;
  if(span > 0.f) {
    const float t = std::clamp((distCm - pomStart) / span, 0.f, 1.f);
    pomOuter = 1.f - (t * t * (3.f - 2.f * t));
    } else {
    pomOuter = (distCm < pomStart) ? 1.f : 0.f;
    }
  return {dispW, pomRamp * pomOuter};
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

inline std::optional<bool>& enabledOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline bool envEnabledDefault() {
  bool on = false;
  if(const char* env = std::getenv("JIVAT_DISPLACEMENT"); env!=nullptr && *env!='\0')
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

inline std::optional<float>& targetPxOverride() {
  static std::optional<float> ov;
  return ov;
  }

inline float clampTargetPx(float px) {
  if(!std::isfinite(px))
    return DefaultTargetPx;
  return std::clamp(px, MinTargetPx, MaxTargetPx);
  }

inline float targetPx() {
  if(const auto& ov = targetPxOverride(); ov.has_value())
    return clampTargetPx(*ov);
  if(const char* env = std::getenv("JIVAT_DISPLACEMENT_PX"); env!=nullptr && *env!='\0') {
    char* end = nullptr;
    const float parsed = std::strtof(env, &end);
    if(end!=env && *end=='\0')
      return clampTargetPx(parsed);
    }
  return DefaultTargetPx;
  }

inline void setTargetPx(std::optional<float> ov) {
  targetPxOverride() = ov.has_value() ? std::optional<float>(clampTargetPx(*ov)) : std::nullopt;
  }

inline std::optional<bool>& multiPatchOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline bool multiPatchEnabled() {
  if(const auto& ov = multiPatchOverride(); ov.has_value())
    return *ov;
  bool on = true;
  if(const char* env = std::getenv("JIVAT_DISP_MULTIPATCH"); env!=nullptr && *env!='\0')
    parseSwitch(env, on);
  return on;
  }

inline void setMultiPatchEnabled(std::optional<bool> ov) {
  multiPatchOverride() = ov;
  }

// Watertight micro-tessellation math matching Jivat/shader/materials/vis_displacement.glsl 1-to-1.
// Snapped-perimeter triangular grid of side N = max(e01, e12, e20) in [1..8]:
//   - Max vertices:        (N+1)*(N+2)/2 <= 45 (fits in 64-lane SW / Mesh Shader workgroup)
//   - Max micro-triangles: N*N <= 64 (fits in 6-bit microTriId in VisBuffer)
//   - Consistent CCW perimeter snapping (up on e01 & e12, down on e20 = up on v2->v0) is
//     proven manifold and T-junction-free across all 512 (e01, e12, e20) in [1..8]^3 tuples.
namespace Tess {

constexpr uint32_t rowStart(uint32_t j, uint32_t n) {
  return (j * (2u * n + 3u - j)) / 2u;
  }

constexpr uint32_t vertCount(uint32_t n) {
  return ((n + 1u) * (n + 2u)) / 2u;
  }

constexpr uint32_t microTriCount(uint32_t n) {
  return n * n;
  }

constexpr uint32_t snapEdgeUp(uint32_t idx, uint32_t e, uint32_t n) {
  return (2u * idx * e + n) / (2u * n);
  }

constexpr uint32_t snapEdgeDown(uint32_t idx, uint32_t e, uint32_t n) {
  return (2u * idx * e + n - 1u) / (2u * n);
  }

struct GridCoord { uint32_t i = 0, j = 0; };
struct MicroTri  { uint32_t a = 0, b = 0, c = 0; };

inline GridCoord vertToGrid(uint32_t vIdx, uint32_t n) {
  const uint32_t total = vertCount(n);
  const uint32_t r = total - 1u - vIdx;
  uint32_t m = uint32_t((std::sqrt(float(8u * r + 1u)) - 1.0f) * 0.5f);
  while(((m + 1u) * (m + 2u)) / 2u <= r)
    ++m;
  while((m * (m + 1u)) / 2u > r)
    --m;
  const uint32_t j = n - m;
  const uint32_t i = vIdx - rowStart(j, n);
  return {i, j};
  }

inline MicroTri microTriVerts(uint32_t microIdx, uint32_t n) {
  const uint32_t total = n * n;
  const uint32_t rem = total - 1u - microIdx;
  uint32_t k = uint32_t(std::sqrt(float(rem)));
  while((k + 1u) * (k + 1u) <= rem)
    ++k;
  while(k * k > rem)
    --k;
  const uint32_t j = n - 1u - k;
  const uint32_t rowBase = total - (k + 1u) * (k + 1u);
  const uint32_t loc = microIdx - rowBase;
  const uint32_t i = loc >> 1u;
  const bool isDown = (loc & 1u) != 0u;
  const uint32_t r0 = rowStart(j, n);
  const uint32_t r1 = rowStart(j + 1u, n);
  if(isDown)
    return {r0 + i + 1u, r1 + i + 1u, r1 + i};
  return {r0 + i, r0 + i + 1u, r1 + i};
  }

} // namespace Tess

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
