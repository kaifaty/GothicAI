#pragma once

#include <cmath>

namespace BodyImpact {

enum class Perception { None, Defeat, Murder };

struct Decision final {
  bool knockOut = false;
  bool captureMurder = false;
  Perception perception = Perception::None;
  };

constexpr Decision decide(bool nonlethalPair, bool humanVictim, bool playerVictim, bool hasCulprit, bool reachesOneHp) {
  if(!hasCulprit || !reachesOneHp)
    return {};
  if(nonlethalPair && humanVictim && !playerVictim)
    return {true,false,Perception::Defeat};
  // Murder still requires death: an unprotected impact may leave exactly one HP.
  return {false,true,Perception::Murder};
  }

// Undamped vanilla impact speed (cm/ms) for a high fall that entered RagdollFall at entryYCm with
// entrySpeed (cm/ms) and landed on solid ground at landYCm, avoiding underestimate from ragdoll air drag.
inline float highFallVanillaSpeed(float entryVx, float entryVy, float entryVz,
                                  float entryYCm, float landYCm, float gravityCmMs2) {
  const float dropCm = entryYCm > landYCm ? (entryYCm - landYCm) : 0.f;
  const float g      = gravityCmMs2 >= 0.f ? gravityCmMs2 : -gravityCmMs2;
  const float v2     = entryVx * entryVx + entryVy * entryVy + entryVz * entryVz + 2.f * g * dropCm;
  return v2 > 0.f ? std::sqrt(v2) : 0.f;
  }

constexpr bool highFallShouldEnter(bool flagEnabled, bool ragdollEnabled, bool human,
                                   bool alive, bool hasCollision, bool canCollide,
                                   float fallHeightCm, float falldownHeightCm) {
  return flagEnabled && ragdollEnabled && human && alive && hasCollision && canCollide &&
         falldownHeightCm > 0.f && fallHeightCm > falldownHeightCm;
  }

}
