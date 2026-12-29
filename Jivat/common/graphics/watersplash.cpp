#include "watersplash.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

namespace {

float ramp(float from, float to, float v) {
  const float k = std::clamp((v - from) / (to - from), 0.f, 1.f);
  return k * k * (3.f - 2.f * k);
  }

}

uint32_t WaterSplash::Splash::count() const {
  uint32_t n = 0;
  for(const auto& d : all())
    n += d.count;
  return n;
  }

WaterSplash::Splash WaterSplash::of(const WaterImpact& impact, float depthCm, uint32_t most) {
  Splash out;
  const float down  = std::max(-impact.speed.y, 0.f);
  const float along = std::hypot(impact.speed.x, impact.speed.z);
  // Water thrown aside by legs flies less than that from under a fall.
  const float speed = std::hypot(down, along * 0.5f);
  if(!(speed > SlowestMs) || !(impact.radius > 0.f) || !(impact.mass > 0.f))
    return out;
  most = std::min(most, MostDrops);

  const float energy = 0.5f * impact.mass * speed * speed;               // J: a step 50, a stone 100, a jump 3000
  const float drops  = 5.f * std::pow(energy, 0.4f);
  const float up     = std::min(90.f + 62.f * down + 30.f * along, 620.f); // cm/s
  const float heavy  = ramp(300.f, 3000.f, energy) * ramp(4.f, 8.f, down + 1.5f) * ramp(40.f, 120.f, depthCm);
  const float ground = std::min(impact.radius, 90.f);

  auto ring = GpuPfx::preset(GpuPfx::Kind::Water, impact.pos + Vec3(0.f, 2.f, 0.f), uint32_t(std::min(drops, float(most))));
  ring.radius   = ground;
  ring.dir      = Vec3(impact.speed.x * 0.12f, 1.f, impact.speed.z * 0.12f);
  ring.spread   = 0.35f;
  ring.speedMin = up * 0.35f;
  ring.speedMax = up;
  ring.lifeMin  = 0.20f;
  ring.lifeMax  = std::clamp(2.f * up / 981.f, 0.30f, 1.20f);            // until they are down again
  ring.sizeMin  = 0.5f;
  ring.sizeMax  = std::clamp(1.0f + 0.022f * ground + 0.12f * down, 1.0f, 3.4f);
  if(ring.count == 0u)
    return out;

  // The drops of a small splash rise together, those of a fall fly apart from the rim.
  const float apart = ramp(1.5f, 5.f, down);
  if(ring.count < 3u * Petals || apart <= 0.f) {
    out.drops[out.kinds++] = ring;
    } else {
    const uint32_t each = ring.count / Petals;
    for(uint32_t i = 0; i < Petals; ++i) {
      const float a = 6.2831853f * float(i) / float(Petals);
      const Vec3  outwards(std::cos(a), 0.f, std::sin(a));
      auto& part  = out.drops[out.kinds++];
      part        = ring;
      part.count  = each;
      part.pos   += outwards * (ground * 0.6f);
      part.radius = ground * 0.45f;
      part.dir   += outwards * (0.75f * apart);
      part.spread = 0.22f;
      }
    }

  const uint32_t left = most - std::min(most, out.count());
  if(const uint32_t n = std::min(uint32_t(60.f * heavy), left); n > 0u) {
    auto& jet = out.drops[out.kinds++];
    jet = ring;
    jet.count    = n;
    jet.radius   = ground * 0.3f;
    jet.dir      = Vec3(0.f, 1.f, 0.f);
    jet.spread   = 0.10f;
    jet.speedMin = up * 0.6f;
    jet.speedMax = up * 1.3f;
    jet.lifeMax  = std::min(2.6f * up / 981.f, 1.5f);
    }

  out.foam.x        = impact.pos.x * 0.01f;
  out.foam.z        = impact.pos.z * 0.01f;
  out.foam.radius   = std::clamp(ground * 0.01f * (1.3f + 0.25f * down), 0.3f, 2.5f);
  out.foam.strength = 0.95f * ramp(20.f, 1500.f, energy);
  return out;
  }
