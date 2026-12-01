#pragma once

#include <Tempest/Vec>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string_view>

// Dynamic facial wrinkle maps in the skin G-buffer shader
// (reports/render-features/2026-12-01-skin-wrinkles/README.md).
// Paired with shader/materials/skin_wrinkle.glsl and FaceRig::wrinkleWeights().
// Switch: OPENGOTHIC_WRINKLE_MAPS=0 turns off dynamic wrinkle blending (default on).
namespace SkinWrinkle {

constexpr float DefaultStrength = 1.0f;
constexpr float MaxStrength     = 2.0f;
constexpr float DefaultCavity   = 0.15f;
constexpr float MaxCavity       = 0.5f;
constexpr uint32_t WeightBits   = 7u;
constexpr uint32_t WeightMask   = (1u << WeightBits) - 1u; // 127
constexpr uint32_t ReservedMask = 0xF0000000u; // bits 28..31 stay 0 (never collide with BoughJointTag/CanopyVertexNormal)

struct Params final {
  bool  on       = false;
  float strength = DefaultStrength; // (0..2]: normal blend scale
  float cavity   = DefaultCavity;   // [0..0.5]: crease micro-occlusion / subtle albedo darkening
  bool  operator==(const Params&) const = default;
  };

inline bool& enabledSwitch() {
  static bool on = [] {
    const char* env = std::getenv("OPENGOTHIC_WRINKLE_MAPS");
    if(env==nullptr || *env=='\0')
      return true;
    const std::string_view v(env);
    return !(v=="0" || v=="off" || v=="false" || v=="no");
    }();
  return on;
  }

inline bool enabled() { return enabledSwitch(); }
inline void setEnabled(bool on) { enabledSwitch() = on; }

// Strict parser for numeric parameters and unknown-key rejection inside materials.json "wrinkle": {...}.
// Texture paths ("mask", "normal", optional "orm") are validated and resolved by the caller via pathIn().
template<class Value>
bool parseParams(const Value& v, Params& out) {
  if(!v.IsObject())
    return false;
  if(!v.HasMember("mask") || !v.HasMember("normal"))
    return false;
  for(const auto& m : v.GetObject()) {
    const std::string_view key(m.name.GetString(), m.name.GetStringLength());
    if(key!="mask" && key!="normal" && key!="orm" && key!="strength" && key!="cavity")
      return false;
    }
  Params p;
  p.on = true;
  auto number = [&](const char* field, float& dst, double min, double max, bool strictMin) {
    const auto it = v.FindMember(field);
    if(it==v.MemberEnd())
      return true;
    if(!it->value.IsNumber())
      return false;
    const double x = it->value.GetDouble();
    if(!std::isfinite(x) || (strictMin ? !(x>min) : !(x>=min)) || !(x<=max))
      return false;
    dst = float(x);
    return true;
    };
  if(!number("strength", p.strength, 0.0, MaxStrength, true) ||
     !number("cavity",   p.cavity,   0.0, MaxCavity,   false))
    return false;
  out = p;
  return true;
  }

// Packs 4 wrinkle zone weights in [0..1] into bits 0..27 (4 x 7 bits, 0..127).
// Bits 28..31 are always zero so the word can safely ride in InstanceDesc::animPtr (T_OBJ)
// or InstanceDesc::deformPtr (T_SKINING) without colliding with BoughJointTag / CanopyVertexNormal.
inline uint32_t packWeights(const Tempest::Vec4& w) {
  auto q = [](float v) -> uint32_t {
    const float c = std::clamp(std::isfinite(v) ? v : 0.f, 0.f, 1.f);
    return uint32_t(std::lround(c * float(WeightMask))) & WeightMask;
    };
  return (q(w.x) << 0u) | (q(w.y) << 7u) | (q(w.z) << 14u) | (q(w.w) << 21u);
  }

inline Tempest::Vec4 unpackWeights(uint32_t bits) {
  constexpr float inv = 1.f / float(WeightMask);
  return Tempest::Vec4(
    float((bits >>  0u) & WeightMask) * inv,
    float((bits >>  7u) & WeightMask) * inv,
    float((bits >> 14u) & WeightMask) * inv,
    float((bits >> 21u) & WeightMask) * inv);
  }

// CPU mirrors of shader/materials/skin_wrinkle.glsl for deterministic unit testing.
inline float effectiveWeight(const Tempest::Vec4& mask, const Tempest::Vec4& weights, float strength) {
  const float d = mask.x*weights.x + mask.y*weights.y + mask.z*weights.z + mask.w*weights.w;
  return std::clamp(d * strength, 0.f, 1.f);
  }

inline Tempest::Vec3 normalizeSafe(const Tempest::Vec3& v) {
  const float len2 = v.x*v.x + v.y*v.y + v.z*v.z;
  if(len2<=1e-20f)
    return {0.f, 0.f, 1.f};
  const float inv = 1.f / std::sqrt(len2);
  return {v.x*inv, v.y*inv, v.z*inv};
  }

// Reoriented Normal Mapping (Barré-Brisebois & Hill 2012): preserves base pores while tilting them along the wrinkle fold.
inline Tempest::Vec3 blendNormalRnm(const Tempest::Vec3& baseN, const Tempest::Vec3& detailN) {
  const Tempest::Vec3 t(baseN.x, baseN.y, baseN.z + 1.f);
  const Tempest::Vec3 u(-detailN.x, -detailN.y, detailN.z);
  const float d = t.x*u.x + t.y*u.y + t.z*u.z;
  return normalizeSafe(Tempest::Vec3(t.x*d - u.x*t.z, t.y*d - u.y*t.z, t.z*d - u.z*t.z));
  }

inline Tempest::Vec3 blendWrinkleNormal(const Tempest::Vec3& baseN, const Tempest::Vec3& wrinkleN, float w) {
  if(w<=0.f)
    return normalizeSafe(baseN);
  const float cw = std::clamp(w, 0.f, 1.f);
  const Tempest::Vec3 detailN = normalizeSafe(Tempest::Vec3(wrinkleN.x*cw, wrinkleN.y*cw, 1.f + (wrinkleN.z - 1.f)*cw));
  return blendNormalRnm(baseN, detailN);
  }

struct CavityResult final {
  float ao        = 1.f;
  float roughness = 1.f;
  float albedoMul = 1.f;
  };

inline CavityResult applyCavity(float baseAo, float baseRough, const Tempest::Vec3& wrinkleN, float w, float cavity,
                                bool hasWrinkleOrm, float wrinkleAo = 1.f, float wrinkleRough = 1.f) {
  CavityResult r{baseAo, baseRough, 1.f};
  const float cw = std::clamp(w, 0.f, 1.f);
  if(cw<=0.f)
    return r;
  if(hasWrinkleOrm) {
    r.ao        = baseAo + (baseAo*wrinkleAo - baseAo) * cw;
    r.roughness = baseRough + (wrinkleRough - baseRough) * cw;
    const float dark = 1.f + (wrinkleAo - 1.f) * cavity;
    r.albedoMul = 1.f + (dark - 1.f) * cw;
    } else {
    const float slope  = std::sqrt(wrinkleN.x*wrinkleN.x + wrinkleN.y*wrinkleN.y);
    const float crease = std::clamp(slope * cw, 0.f, 1.f);
    r.ao        = baseAo * (1.f - cavity * crease);
    r.albedoMul = 1.f - (cavity * 0.5f) * crease;
    }
  return r;
  }

} // namespace SkinWrinkle
