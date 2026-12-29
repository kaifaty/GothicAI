#pragma once

#include <cstdint>

namespace Grass {

// The share of the short sward's broad blades left among the fine ones, where the record does not say: all of
// them. Chosen by the eye from the game's camera on a strip of 0.4, 0.7 and 1 (reports/engine/2026-11-14-meadow-ground,
// "Четвёртый круг"): at less, the broad blades that are left stand apart in the fine sward, and a blade apart is a wedge
constexpr float BroadShare = 1.f;

struct Params final {
  bool  on           = false;
  float density      = 1.f;   // 0..2 of BladesPerM2
  float height       = 20.f;  // 5..60 cm: the main grass; the short one and the clumps are counted from it
  uint8_t kind       = 0;     // KindEar: stalks with an ear (grassear.h), of a height of 5..160 cm
  float clumps       = 1.f;   // 0..1: how much of the tall clumps and of the gathering into tufts
  float slope        = 35.f;  // 0..60 degrees: none over it, thinner on the last 10
  float edge         = 150.f; // 0..400 cm: the band at an open edge where the grass is lower and thinner
  float wind         = 1.f;   // 0..4: the lean and the swing, as `foliage`'s
  float translucency = 0.6f;  // 0..1: the share of the sun through a blade
  bool  fine         = false; // the short sward's blades are fine ones (reports/engine/2026-11-14-meadow-ground)
  float broad        = BroadShare; // 0..1 of the short sward's broad blades stand among the fine ones
  // not of the record's field: the field sets them where the ground has its two layers (grassground.h)
  bool  cover        = false; // the sward lies by grasscover.h: its spots, its border with a verge
  float tile         = 0.f;   // cm: a blade takes its colour from the sward's map, laid by the world's x and z
  uint8_t flora      = 0;     // Grass::FloraStyle (grassflora.h): wildflowers, ferns & cattails for this biome
  bool  operator==(const Params&) const = default;
  };

}
