#include "waterrain.h"

#include "graphics/watermap.h"
#include "physics/livewater.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

namespace {
// Offsets from the map's corner, those near its middle first.
const std::vector<std::pair<int32_t,int32_t>>& nearestFirst() {
  static const auto order = [] {
    std::vector<std::pair<int32_t,int32_t>> v;
    for(int32_t z = 0; z < WaterRain::Side; ++z)
      for(int32_t x = 0; x < WaterRain::Side; ++x)
        v.emplace_back(x, z);
    const auto far = [](const std::pair<int32_t,int32_t>& p) {
      const int32_t x = 2*p.first - WaterRain::Side + 1, z = 2*p.second - WaterRain::Side + 1;
      return x*x + z*z;
      };
    std::stable_sort(v.begin(), v.end(), [&](const auto& a, const auto& b) { return far(a) < far(b); });
    return v;
    }();
  return order;
  }
}

void WaterRain::setWater(std::shared_ptr<const WaterMap> m, std::shared_ptr<const LiveWater> l) {
  map  = std::move(m);
  live = std::move(l);
  cells.clear();
  bits.fill(0u);
  }

void WaterRain::update(const Vec3& camera, uint64_t tickCount, float rain, const Blocked& blocked) {
  const float passed = lastTick==0 || tickCount<lastTick ? 0.f : std::min(float(tickCount - lastTick)*0.001f, 0.25f);
  lastTick = tickCount;
  rays     = 0;
  drops.clear();
  const float goal = map!=nullptr ? std::clamp(rain, 0.f, 1.f) : 0.f;
  strong = goal>strong ? std::min(goal, strong + passed/FadeSec) : std::max(goal, strong - passed/FadeSec);
  if(strong<=0.f) {
    if(!cells.empty()) {
      cells = {};
      bits.fill(0u);
      }
    due = 0.f;
    return;
    }

  follow(camera);
  const auto& order = nearestFirst();
  if(unknown>0) {
    uint32_t looks = 0;
    for(const auto& [x,z] : order) {
      if(looks>=LooksAFrame || rays>=RaysAFrame)
        break;
      if(cells[slotOf(x0+x, z0+z)].known)
        continue;
      ++looks;
      if(look(x0+x, z0+z, camera.y, blocked))
        --unknown;
      }
    } else {
    for(uint32_t i = 0; i < AgainAFrame; ++i) {
      const auto& [x,z] = order[again++ % order.size()];
      look(x0+x, z0+z, camera.y, blocked);
      }
    }
  splash(camera, passed);
  }

void WaterRain::follow(const Vec3& camera) {
  const int32_t x = int32_t(std::floor(camera.x/CellCm)) - Side/2, z = int32_t(std::floor(camera.z/CellCm)) - Side/2;
  if(!cells.empty() && x==x0 && z==z0)
    return;
  cells.resize(size_t(Side)*size_t(Side));
  x0 = x;
  z0 = z;
  unknown = 0;
  for(int32_t cz = z; cz < z+Side; ++cz)
    for(int32_t cx = x; cx < x+Side; ++cx) {
      const size_t slot = slotOf(cx, cz);
      auto&        c    = cells[slot];
      if(c.known && (c.x!=cx || c.z!=cz)) {
        c.known = false;
        bits[slot/32u] &= ~(1u << (slot%32u));
        }
      if(!c.known)
        ++unknown;
      }
  }

// False while nothing can be told yet.
bool WaterRain::look(int32_t x, int32_t z, float cameraY, const Blocked& blocked) {
  const float px    = (float(x) + 0.5f)*CellCm, pz = (float(z) + 0.5f)*CellCm;
  const auto  water = map->ground(px, pz, cameraY);
  bool        roof  = false;
  if(water && water->shoreCm > -2.f*CellCm) {
    ++rays;
    const Vec3 from(px, water->level + OverCm, pz);
    const auto hit = blocked(from, from + Vec3(0.f, SkyCm, 0.f));
    if(!hit)
      return false;
    roof = *hit;
    }
  const size_t   slot = slotOf(x, z);
  const uint32_t bit  = 1u << (slot%32u);
  cells[slot] = {x, z, true};
  bits[slot/32u] = roof ? bits[slot/32u] | bit : bits[slot/32u] & ~bit;
  return true;
  }

bool WaterRain::roofAt(float x, float z) const {
  const int32_t cx = int32_t(std::floor(x/CellCm)), cz = int32_t(std::floor(z/CellCm));
  if(cells.empty() || cx<x0 || cz<z0 || cx>=x0+Side || cz>=z0+Side)
    return false;
  const size_t slot = slotOf(cx, cz);
  return (bits[slot/32u] >> (slot%32u) & 1u)!=0u;
  }

void WaterRain::splash(const Vec3& camera, float passed) {
  due = std::min(due + strong*SplashRate*passed, float(MaxSplashes));
  for(; due>=1.f; due -= 1.f) {
    const float r = SplashCm*std::sqrt(random()), a = 6.2831853f*random();
    const float x = camera.x + r*std::cos(a), z = camera.z + r*std::sin(a);
    const auto  water = map->ground(x, z, camera.y);
    if(!water || water->shoreCm<=0.f || roofAt(x, z))
      continue;
    float level = water->level;
    if(live!=nullptr) {
      live->ask(x, z);
      const auto s = live->at(x, z);
      if(!s || !s->covers(level))
        continue;
      level = s->rest + s->calm + s->wave;
      }
    if(std::abs(level - camera.y)<=SplashCm)
      drops.emplace_back(x, level, z);
    }
  }

float WaterRain::random() {
  seed ^= seed << 13u;
  seed ^= seed >> 17u;
  seed ^= seed << 5u;
  return float(seed >> 8u)/16777216.f;
  }
