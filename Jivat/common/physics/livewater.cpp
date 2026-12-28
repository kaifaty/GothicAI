#include "livewater.h"

#include "graphics/riverstate.h"

#include <Jolt/Jolt.h>
#include <Jolt/Math/Float4.h>
#include <Jolt/Math/Vec4.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float SplashReachCm = 800.f;
constexpr float SplashSpeedCm = 550.f; // a second, as fast as the solver carries waves over deep water
constexpr uint64_t SplashMs   = 5000;
constexpr float YieldCm       = 800.f; // a held block goes to one this much nearer to the camera, so that they do not take turns

// Coordinates of a block with a bit that tells it from an empty slot.
uint64_t packed(LiveWater::Block b) {
  return (uint64_t(uint32_t(b.x) & 0x7fffffffu) << 32u) | uint64_t(uint32_t(b.z)) | (uint64_t(1) << 63u);
  }

LiveWater::Block unpacked(uint64_t v) {
  return {int32_t(uint32_t(v >> 32u) << 1u) >> 1, int32_t(uint32_t(v))};
  }

using Plane = std::array<float, LiveWater::BlockSize>;
JPH::Vec4 load(const Plane& p, size_t at) {
  return JPH::Vec4::sLoadFloat4(reinterpret_cast<const JPH::Float4*>(p.data() + at));
  }
void store(Plane& p, size_t at, JPH::Vec4 v) {
  v.StoreFloat4(reinterpret_cast<JPH::Float4*>(p.data() + at));
  }

}

LiveWater::Block LiveWater::blockOf(float x, float z) {
  return {int32_t(std::floor(x / BlockCm)), int32_t(std::floor(z / BlockCm))};
  }

const LiveWater::Held* LiveWater::find(Block b) const {
  const int32_t i = slots[slotOf(b)];
  return i >= 0 && blocks[size_t(i)]->at == b ? blocks[size_t(i)].get() : nullptr;
  }

void LiveWater::drop(size_t i) {
  slots[slotOf(blocks[i]->at)] = -1;
  if(i + 1u != blocks.size()) {
    blocks[i] = std::move(blocks.back());
    slots[slotOf(blocks[i]->at)] = int32_t(i);
    }
  blocks.pop_back();
  }

void LiveWater::setRivers(std::shared_ptr<const RiverStateLoad> state) {
  rivers  = std::move(state);
  running = rivers != nullptr ? rivers->get() : nullptr;
  }

void LiveWater::takeRivers(Held& h) const {
  h.river = false;
  if(running == nullptr)
    return;
  for(int32_t c = 0; c < int32_t(BlockSize); ++c) {
    RiverState::Water w;
    if(!running->water(h.at.x * BlockCells + c % BlockCells, h.at.z * BlockCells + c / BlockCells, w))
      continue;
    h.river = true;
    h.calmly.rest[size_t(c)]   = w.rest;
    h.calmly.offset[size_t(c)] = w.over;
    h.calmly.speedX[size_t(c)] = w.speedX;
    h.calmly.speedZ[size_t(c)] = w.speedZ;
    }
  }

void LiveWater::ask(float x, float z) const {
  const Block b = blockOf(x, z);
  auto& slot = requests[slotOf(b)];
  const uint64_t v = packed(b);
  if(slot.load(std::memory_order_relaxed) != v)
    slot.store(v, std::memory_order_relaxed);
  }

uint32_t LiveWater::revision(float x, float z) const {
  return find(blockOf(x, z)) != nullptr ? frame : running != nullptr ? 1u : 0u;
  }

std::optional<LiveWater::Sample> LiveWater::at(float x, float z) const {
  // Between the centres of four cells.
  const float   fx = x / CellCm - 0.5f, fz = z / CellCm - 0.5f;
  const int32_t x0 = int32_t(std::floor(fx)), z0 = int32_t(std::floor(fz));
  const float   tx = fx - float(x0), tz = fz - float(z0);
  Sample out;
  float  sum = 0.f, known = 0.f, most = 0.f;
  for(int32_t i = 0; i < 4; ++i) {
    const int32_t cx = x0 + (i & 1), cz = z0 + (i >> 1);
    const float   w  = ((i & 1) != 0 ? tx : 1.f - tx) * ((i >> 1) != 0 ? tz : 1.f - tz);
    const auto*   h  = find({cx >> 3, cz >> 3});
    if(w <= 0.f)
      continue;
    if(h == nullptr) {
      RiverState::Water r;
      if(running == nullptr || !running->water(cx, cz, r) || r.rest < NoWater)
        continue;
      sum       += w;
      known     += w;
      out.calm  += w * r.over;
      out.speed += Tempest::Vec3(r.speedX, 0.f, r.speedZ) * w;
      if(w > most) {
        most     = w;
        out.rest = r.rest;
        }
      continue;
      }
    const size_t c = size_t(cz & (BlockCells - 1)) * size_t(BlockCells) + size_t(cx & (BlockCells - 1));
    const auto&  t = h->target;
    if(t.rest[c] < NoWater)
      continue;
    sum      += w;
    out.calm += w * h->calm[c];
    out.wave += w * (h->offset[c] - h->calm[c]);
    if(!h->lost || h->river) {
      known     += w;
      out.speed += Tempest::Vec3(t.speedX[c], 0.f, t.speedZ[c]) * w;
      }
    if(w > most) {
      most     = w;
      out.rest = t.rest[c];
      }
    }
  if(sum <= 0.f)
    return std::nullopt;
  out.calm /= sum;
  out.wave /= sum;
  out.wave = std::copysign(std::max(std::abs(out.wave) - Ripple, 0.f), out.wave);
  out.flows = known > 0.f;
  if(!out.flows)
    return out;
  out.speed *= 1.f / known;
  out.speed *= std::clamp(out.speed.length() / Creep - 1.f, 0.f, 1.f);
  return out;
  }

LiveWater::Body LiveWater::body(const Tempest::Vec3& centerCm, float levelCm, float radiusCm, float volume, const Tempest::Vec3& speedMs, float drag) {
  // (1-(d/R)^2)^2 over a circle holds a third of its column.
  constexpr float Pi = 3.14159265f, Widest = 2.f, Tallest = 1.f;
  Body b;
  b.x      = centerCm.x * 0.01f;
  b.z      = centerCm.z * 0.01f;
  b.radius = std::clamp(radiusCm * 0.015f, 0.5f, Widest);
  volume   = std::max(volume, 0.f);
  b.radius = std::min(std::max(b.radius, std::sqrt(3.f * volume / (Pi * Tallest))), Widest);
  b.height = std::min(3.f * volume / (Pi * b.radius * b.radius), Tallest);
  b.speedX = speedMs.x;
  b.speedZ = speedMs.z;
  b.drag   = drag;
  b.level  = levelCm * 0.01f;
  return b;
  }

float LiveWater::held(float before, float volume) {
  return before <= 0.f ? volume : std::clamp(before, volume * 0.5f, volume * 1.5f);
  }

void LiveWater::splash(const Tempest::Vec3& posCm) {
  splashes.push_back({posCm, now});
  }

bool LiveWater::stirred(const Tempest::Vec3& posCm) const {
  for(const auto& s : splashes) {
    const float far = (s.pos - posCm).length();
    if(far < SplashReachCm && float(now - s.time) * 0.001f * SplashSpeedCm >= far)
      return true;
    }
  return false;
  }

void LiveWater::answer(std::vector<Block>& at, std::vector<Cells>& cells) {
  answeredBlocks.swap(at);
  answeredCells.swap(cells);
  at.clear();
  }

void LiveWater::advance(const Tempest::Vec3& cameraCm, uint64_t tickCount, std::vector<Body>&& displacedNow) {
  bodies = std::move(displacedNow);
  const auto away = [&](const Body& b) {
    return std::max(std::abs(b.x * 100.f - cameraCm.x), std::abs(b.z * 100.f - cameraCm.z));
    };
  std::erase_if(bodies, [&](const Body& b) { return away(b) > ReachCm; });
  std::stable_sort(bodies.begin(), bodies.end(), [&](const Body& a, const Body& b) { return away(a) < away(b); });
  if(bodies.size() > MaxBodies)
    bodies.resize(MaxBodies);
  const float seconds = tickCount > now ? std::min(float(tickCount - now) * 0.001f, 0.25f) : 0.f;
  now = tickCount;
  ++frame;
  if(frame == 0u)
    frame = 1u;
  std::erase_if(splashes, [&](const Splash& s) { return s.time > now || now - s.time > SplashMs; });

  if(running == nullptr && rivers != nullptr && (running = rivers->get()) != nullptr)
    for(auto& h : blocks) {
      takeRivers(*h);
      if(h->lost)
        h->answeredAt = 0; // goes there now
      h->lost = false;
      }

  const float step = MaxRise * seconds, calm = 1.f - std::exp(-seconds / CalmSec);
  for(size_t i = 0; i < std::min(answeredBlocks.size(), answeredCells.size()); ++i) {
    const int32_t slot = slots[slotOf(answeredBlocks[i])];
    if(slot < 0 || !(blocks[size_t(slot)]->at == answeredBlocks[i]))
      continue; // forgotten since
    auto& h = *blocks[size_t(slot)];
    h.answeredAt = now;
    const Cells& cells = answeredCells[i];
    auto&        to    = h.target;
    JPH::UVec4   moving = JPH::UVec4::sZero(); // cells not where they go
    for(size_t c = 0; c < BlockSize; c += 4) {
      // No water of the solver, or not a number: a level on its way back keeps the rest it belongs to.
      const auto rest = load(cells.rest, c), offset = load(cells.offset, c), speedX = load(cells.speedX, c), speedZ = load(cells.speedZ, c);
      const auto sum  = offset + speedX + speedZ + rest;
      const auto wet  = JPH::UVec4::sAnd(JPH::Vec4::sGreaterOrEqual(rest, JPH::Vec4::sReplicate(NoWater)),
                                         JPH::Vec4::sEquals(sum - sum, JPH::Vec4::sZero()));
      const auto level = JPH::Vec4::sSelect(JPH::Vec4::sZero(), offset, wet);
      store(to.offset, c, level);
      store(to.speedX, c, JPH::Vec4::sSelect(JPH::Vec4::sZero(), speedX, wet));
      store(to.speedZ, c, JPH::Vec4::sSelect(JPH::Vec4::sZero(), speedZ, wet));
      store(to.rest,   c, JPH::Vec4::sSelect(load(to.rest, c), rest, wet));
      moving = JPH::UVec4::sOr(moving, JPH::Vec4::sGreaterOrEqual((level - load(h.offset, c)).Abs(), JPH::Vec4::sReplicate(Settled)));
      }
    h.settled = h.settled && !moving.TestAnyTrue();
    }
  answeredBlocks.clear();

  // Everyone's block and those around it, so that the water ahead is there in time. What is held already is only marked.
  const auto far = [&](const Block& b) {
    return std::max(std::abs((float(b.x) + 0.5f) * BlockCm - cameraCm.x), std::abs((float(b.z) + 0.5f) * BlockCm - cameraCm.z));
    };
  missing.clear();
  for(auto& r : requests) {
    const uint64_t v = r.load(std::memory_order_relaxed);
    if(v == 0u)
      continue;
    r.store(0u, std::memory_order_relaxed);
    const Block at = unpacked(v);
    for(int32_t z = -1; z <= 1; ++z)
      for(int32_t x = -1; x <= 1; ++x) {
        const Block   b = {at.x + x, at.z + z};
        const int32_t i = slots[slotOf(b)];
        if(i >= 0 && blocks[size_t(i)]->at == b)
          blocks[size_t(i)]->askedOn = frame;
        else if(far(b) <= ReachCm - BlockCm) // addresses repeat beyond the solver's window, where there is nothing to ask for
          missing.push_back(b);
        }
    }
  std::sort(missing.begin(), missing.end(), [&](const Block& a, const Block& b) { return far(a) < far(b); });

  for(auto& h : blocks) {
    if(now - h->answeredAt > LostAfterMs && !h->lost) {
      h->target.offset = h->calmly.offset;
      h->target.speedX = h->calmly.speedX;
      h->target.speedZ = h->calmly.speedZ;
      if(h->river)
        h->target.rest = h->calmly.rest;
      h->lost    = true;
      h->settled = false;
      }
    else if(now - h->answeredAt <= LostAfterMs)
      h->lost = false;
    if(h->settled)
      continue;
    JPH::UVec4 moving = JPH::UVec4::sZero();
    for(size_t c = 0; c < BlockSize; c += 4) {
      const auto to     = load(h->target.offset, c), was = load(h->offset, c), level = load(h->calm, c);
      const auto offset = was + JPH::Vec4::sMax(JPH::Vec4::sMin(to - was, JPH::Vec4::sReplicate(step)), JPH::Vec4::sReplicate(-step));
      const auto still  = level + (offset - level) * calm;
      store(h->offset, c, offset);
      store(h->calm,   c, still);
      moving = JPH::UVec4::sOr(moving, JPH::Vec4::sGreaterOrEqual((to - offset).Abs() + (offset - still).Abs(), JPH::Vec4::sReplicate(Settled)));
      }
    h->settled = !moving.TestAnyTrue();
    }

  bool yields = true;
  for(const auto& b : missing) {
    if(find(b) != nullptr)
      continue; // asked for twice
    const int32_t i = slots[slotOf(b)];
    if(i < 0 && blocks.size() >= MaxBlocks) {
      if(!yields)
        continue;
      const auto last = std::max_element(blocks.begin(), blocks.end(), [&](const auto& a, const auto& b) { return far(a->at) < far(b->at); });
      yields = far((*last)->at) > far(b) + YieldCm;
      if(!yields)
        continue; // nor to those after it, who are farther
      drop(size_t(last - blocks.begin()));
      }
    auto h = std::make_unique<Held>();
    h->at         = b;
    h->calmly.rest.fill(2.f * NoWater);
    takeRivers(*h);
    h->target = h->calmly;
    h->offset = h->calm = h->calmly.offset;
    h->askedOn    = frame;
    h->answeredAt = now;
    if(i >= 0) {
      blocks[size_t(i)] = std::move(h); // the camera is far from the old one
      continue;
      }
    slots[slotOf(b)] = int32_t(blocks.size());
    blocks.push_back(std::move(h));
    }
  for(size_t i = blocks.size(); i-- > 0;) {
    if(frame - blocks[i]->askedOn <= ForgetAfter)
      continue;
    drop(i);
    }

  asked.clear();
  for(const auto& h : blocks)
    asked.push_back(h->at);
  }
