#include "game/bodyimpact.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

int main() {
  using BodyImpact::Decision;
  using BodyImpact::Perception;
  // Bits: nonlethal pair, human victim, player victim, culprit present, HP would reach <= 1.
  constexpr Decision none{};
  constexpr Decision murder{false,true,Perception::Murder};
  constexpr Decision defeat{true,false,Perception::Defeat};
  constexpr std::array<Decision,32> expected = {
    // No nonlethal pair.
    none,none,none,murder, none,none,none,murder,
    none,none,none,murder, none,none,none,murder,
    // A nonhuman in a nonlethal pair still dies with murder attribution.
    none,none,none,murder, none,none,none,murder,
    // Only the non-player human can be knocked out.
    none,none,none,defeat, none,none,none,murder,
    };
  for(size_t inputs=0;inputs<expected.size();++inputs) {
    const auto actual=BodyImpact::decide((inputs&16)!=0,(inputs&8)!=0,(inputs&4)!=0,(inputs&2)!=0,(inputs&1)!=0);
    const auto& want=expected[inputs];
    if(actual.knockOut!=want.knockOut || actual.captureMurder!=want.captureMurder || actual.perception!=want.perception) {
      std::fprintf(stderr,"FAIL: body impact inputs %zu\n",inputs);
      return EXIT_FAILURE;
      }
    }

  // Stage 2: High-fall (> 5 m) entry gate & exact undamped vanilla fall-speed reconstruction.
  if(BodyImpact::highFallShouldEnter(true, true, true, true, true, true, 300.f, 500.f)) {
    std::fprintf(stderr,"FAIL: 3 m fall must not enter high-fall ragdoll\n");
    return EXIT_FAILURE;
    }
  if(BodyImpact::highFallShouldEnter(true, true, true, true, true, true, 500.f, 500.f)) {
    std::fprintf(stderr,"FAIL: exact 5 m boundary must not enter high-fall ragdoll\n");
    return EXIT_FAILURE;
    }
  if(!BodyImpact::highFallShouldEnter(true, true, true, true, true, true, 505.f, 500.f)) {
    std::fprintf(stderr,"FAIL: > 5 m live human with collision must enter high-fall ragdoll\n");
    return EXIT_FAILURE;
    }
  if(BodyImpact::highFallShouldEnter(false, true,  true,  true,  true,  true,  700.f, 500.f) ||
     BodyImpact::highFallShouldEnter(true,  false, true,  true,  true,  true,  700.f, 500.f) ||
     BodyImpact::highFallShouldEnter(true,  true,  false, true,  true,  true,  700.f, 500.f) ||
     BodyImpact::highFallShouldEnter(true,  true,  true,  false, true,  true,  700.f, 500.f) ||
     BodyImpact::highFallShouldEnter(true,  true,  true,  true,  false, true,  700.f, 500.f) ||
     BodyImpact::highFallShouldEnter(true,  true,  true,  true,  true,  false, 700.f, 500.f)) {
    std::fprintf(stderr,"FAIL: high-fall entry gate failed to reject disabled/ragdoll-off/non-human/dead/no-collision/simplified\n");
    return EXIT_FAILURE;
    }

  const float g = 0.000981f; // cm/ms^2 (DynamicWorld::gravity)
  const float v5m = -std::sqrt(2.f * g * 500.f);
  const float s6m = BodyImpact::highFallVanillaSpeed(0.f, v5m, 0.f, 100.f, 0.f, g);
  const float h6m = (s6m * s6m) / (2.f * g);
  if(std::abs(h6m - 600.f) > 0.1f) {
    std::fprintf(stderr,"FAIL: 6 m vanilla fall speed mismatch: eqHeight=%.3f cm\n", double(h6m));
    return EXIT_FAILURE;
    }
  const float s6mHoriz = BodyImpact::highFallVanillaSpeed(0.18f, v5m, -0.12f, 100.f, 0.f, g);
  const float expHoriz = std::sqrt(0.18f * 0.18f + 0.12f * 0.12f + v5m * v5m + 2.f * g * 100.f);
  if(std::abs(s6mHoriz - expHoriz) > 1.e-5f) {
    std::fprintf(stderr,"FAIL: horizontal velocity contribution mismatch in highFallVanillaSpeed\n");
    return EXIT_FAILURE;
    }
  const float s15m = BodyImpact::highFallVanillaSpeed(0.f, v5m, 0.f, 1000.f, 0.f, g);
  const float h15m = (s15m * s15m) / (2.f * g);
  if(std::abs(h15m - 1500.f) > 0.2f) {
    std::fprintf(stderr,"FAIL: 15 m vanilla fall speed mismatch: eqHeight=%.3f cm\n", double(h15m));
    return EXIT_FAILURE;
    }
  const float sHigher = BodyImpact::highFallVanillaSpeed(0.f, v5m, 0.f, 100.f, 150.f, g);
  if(std::abs(sHigher - std::abs(v5m)) > 1.e-5f) {
    std::fprintf(stderr,"FAIL: upward clamp in highFallVanillaSpeed failed\n");
    return EXIT_FAILURE;
    }

  std::puts("body impact contract passed: 32 input combinations + high-fall gates/speed");
  }
