#pragma once

namespace SkinWrinkle {

constexpr float DefaultStrength = 1.0f;
constexpr float DefaultCavity   = 0.15f;

struct Params final {
  bool  on       = false;
  float strength = DefaultStrength; // (0..2]: normal blend scale
  float cavity   = DefaultCavity;   // [0..0.5]: crease micro-occlusion / subtle albedo darkening
  bool  operator==(const Params&) const = default;
  };

} // namespace SkinWrinkle
