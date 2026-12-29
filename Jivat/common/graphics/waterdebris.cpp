#include "waterdebris.h"

#include "graphics/riverstate.h"
#include "physics/livewater.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

float WaterDebris::random() {
  seed = seed*1664525u + 1013904223u;
  return float(seed >> 8u)/16777216.f;
  }

std::span<const WaterDebris::Piece> WaterDebris::update(const Vec3& camera, uint64_t tickCount, bool on) {
  pieces.clear();
  const RiverState* state = on && rivers!=nullptr ? rivers->get() : nullptr;
  if(state==nullptr) {
    lastTick = 0;
    return pieces;
    }
  const bool  fresh  = lastTick==0 || tickCount<lastTick || (camera-last).length()>ReachCm;
  const float passed = fresh ? LifeSec : std::min(float(tickCount - lastTick)*0.001f, 0.25f);
  lastTick = std::max<uint64_t>(tickCount, 1);
  last     = camera;

  constexpr float side = 2.f*ReachCm*0.01f; // m
  due += side*side*PerM2/LifeSec*passed;
  for(; due>=1.f; due -= 1.f) {
    const float x = camera.x + (2.f*random()-1.f)*ReachCm, z = camera.z + (2.f*random()-1.f)*ReachCm;
    const float age = random(), kind = random();
    RiverState::Water water;
    if(!state->water(int32_t(std::floor(x/RiverState::CellCm)), int32_t(std::floor(z/RiverState::CellCm)), water) ||
       water.rest<LiveWater::NoWater || water.speedX*water.speedX + water.speedZ*water.speedZ<SlowestMs*SlowestMs)
      continue;
    const float y = water.rest + water.over;
    if(std::abs(y-camera.y)>LevelCm)
      continue;
    pieces.push_back({Vec3(x, y, z), LifeSec*(fresh ? 0.1f+0.9f*age : 0.7f+0.6f*age), kind<0.2f});
    }
  return pieces;
  }
