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

  const float energy = 0.5f * impact.mass * speed * speed;                 // J: a step 50, a stone 100, a jump 3000
  const float up     = std::min(90.f + 62.f * down + 30.f * along, 620.f); // cm/s
  const float heavy  = ramp(300.f, 3000.f, energy) * ramp(4.f, 8.f, down + 1.5f) * ramp(40.f, 120.f, depthCm);
  const float ground = std::min(impact.radius, 90.f);
  const float all    = std::min(5.f * std::pow(energy, 0.4f), float(most));
  if(all < 1.f)
    return out;

  auto drops = GpuPfx::preset(GpuPfx::Kind::Water, impact.pos + Vec3(0.f, 2.f, 0.f), 0u);
  drops.radius   = ground;
  drops.dir      = Vec3(impact.speed.x * 0.12f, 1.f, impact.speed.z * 0.12f);
  drops.spread   = 0.35f;
  drops.speedMin = up * 0.35f;
  drops.speedMax = up;
  drops.lifeMin  = 0.20f;
  drops.lifeMax  = std::clamp(2.f * up / 981.f, 0.30f, 1.20f);             // until they are down again
  drops.sizeMin  = 0.7f;
  drops.sizeMax  = std::clamp(1.4f + 0.03f * ground + 0.15f * down, 1.4f, 4.5f);

  // White water in lumps, which gives the splash its body. The lumps are slower and tear into shreds.
  auto lumps = drops;
  lumps.flags    = GpuPfx::FlagLit | GpuPfx::FlagSpin | GpuPfx::FlagSoft;
  lumps.speedMin = up * 0.25f;
  lumps.speedMax = up * 0.75f;
  lumps.lifeMin  = 0.25f;
  lumps.lifeMax  = std::max(0.35f, drops.lifeMax * 0.75f);
  lumps.sizeMin  = std::max(3.f, ground * 0.35f);
  lumps.sizeMax  = std::max(6.f, ground * (0.6f + 0.05f * down));
  lumps.color    = {0.70f, 0.76f, 0.80f, 0.75f};

  const auto add = [&out](GpuPfx::SpawnParams p, float count) {
    p.count = uint32_t(count);
    if(p.count > 0u)
      out.drops[out.kinds++] = p;
    };

  // The water of a small splash rises together, that of a fall flies apart from the rim.
  const float ring  = all * (1.f - 0.3f * heavy);
  const float apart = ramp(1.5f, 5.f, down);
  if(ring < 6.f * float(Petals) || apart <= 0.f) {
    add(drops, std::max(1.f, ring * 0.65f));
    add(lumps, ring * 0.35f);
    } else {
    for(uint32_t i = 0; i < Petals; ++i) {
      const float a = 6.2831853f * float(i) / float(Petals);
      const Vec3  outwards(std::cos(a), 0.f, std::sin(a));
      for(const auto* from : {&drops, &lumps}) {
        auto part    = *from;
        part.pos    += outwards * (ground * 0.6f);
        part.radius  = ground * 0.45f;
        part.dir    += outwards * (0.6f * apart);
        part.spread  = 0.22f;
        add(part, ring * (from == &drops ? 0.65f : 0.35f) / float(Petals));
        }
      }
    }

  for(auto jet : {drops, lumps}) {
    jet.radius    = ground * 0.3f;
    jet.dir       = Vec3(0.f, 1.f, 0.f);
    jet.spread    = 0.10f;
    jet.speedMin *= 1.7f;
    jet.speedMax *= 1.3f;
    jet.lifeMax   = std::min(jet.lifeMax * 1.3f, 1.5f);
    add(jet, all * 0.15f * heavy);
    }

  out.foam.x        = impact.pos.x * 0.01f;
  out.foam.z        = impact.pos.z * 0.01f;
  out.foam.radius   = std::clamp(ground * 0.01f * (1.2f + 0.16f * down), 0.3f, 2.f);
  out.foam.strength = 0.8f * ramp(20.f, 1500.f, energy);
  return out;
  }
