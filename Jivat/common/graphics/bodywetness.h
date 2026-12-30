#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// How wet a character's skin, clothes and armour are from the water it stood in (shader/materials/body_wetness.glsl).
//   - the edge is a height on the body in its rest pose, so it stays there on the bank and in a run
//   - swimming and diving wet everything, the head too
//   - the water starts the state (MoveAlgo::waterRay), a dry character has none and the word 0; rain on bodies is WetSurfaces'
namespace BodyWetness {

constexpr float SoakSec   = 0.4f;
constexpr float DrySec    = 60.f;
constexpr float DrainCmS  = 2.5f;  // the edge comes down to shallower water
constexpr float WholeBody = 255.f; // cm, over any head
constexpr float MinDepthCm = 2.f;  // of the feet under the water, from here on they get wet

struct State final {
  float line   = 0; // cm over the soles in the rest pose
  float amount = 0; // 0..1 below it
  };

// reached: how high the water stands on the body now, cm; 0 - out of it.
inline void step(State& st, float dtSec, float reached) {
  const float dt = std::max(dtSec,0.f);
  if(reached>0.f) {
    st.line   = std::clamp(std::max(reached,st.line-DrainCmS*dt),0.f,WholeBody);
    st.amount = std::min(1.f,st.amount+dt/SoakSec);
    return;
    }
  st.amount = std::max(0.f,st.amount-dt/DrySec);
  if(st.amount<=0.f)
    st.line = 0.f;
  }

// The head has no height of its own: it is wet when the edge is over the neck.
inline float head(const State& st) {
  return st.amount*std::clamp((st.line-150.f)/20.f,0.f,1.f);
  }

// 16 bits: the amount in the top byte, the edge in the low one (cm). 0 - dry. They ride in the low half of the
// instance's fatness (VisualObjects::updateInstance), whose error stays under 1%.
inline uint16_t pack(float amount, float line) {
  const auto a = uint32_t(std::lround(std::clamp(amount,0.f,1.f)*255.f));
  return a==0 ? uint16_t(0) : uint16_t((a << 8u) | uint32_t(std::lround(std::clamp(line,0.f,WholeBody))));
  }

} // namespace BodyWetness
