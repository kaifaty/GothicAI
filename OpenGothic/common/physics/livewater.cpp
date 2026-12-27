#include "livewater.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float SplashReachCm = 800.f;
constexpr float SplashSpeedCm = 200.f; // a second
constexpr uint64_t SplashMs   = 5000;

// Coordinates of a block with a bit that tells it from an empty slot.
uint64_t packed(LiveWater::Block b) {
  return (uint64_t(uint32_t(b.x) & 0x7fffffffu) << 32u) | uint64_t(uint32_t(b.z)) | (uint64_t(1) << 63u);
  }

LiveWater::Block unpacked(uint64_t v) {
  return {int32_t(uint32_t(v >> 32u) << 1u) >> 1, int32_t(uint32_t(v))};
  }

}

LiveWater::Block LiveWater::blockOf(float x, float z) {
  return {int32_t(std::floor(x / BlockCm)), int32_t(std::floor(z / BlockCm))};
  }

const LiveWater::Held* LiveWater::find(Block b) const {
  const int32_t i = slots[slotOf(b)];
  return i >= 0 && blocks[size_t(i)]->at == b ? blocks[size_t(i)].get() : nullptr;
  }

void LiveWater::ask(float x, float z) const {
  const Block b = blockOf(x, z);
  auto& slot = requests[slotOf(b)];
  const uint64_t v = packed(b);
  if(slot.load(std::memory_order_relaxed) != v)
    slot.store(v, std::memory_order_relaxed);
  }

uint32_t LiveWater::revision(float x, float z) const {
  return find(blockOf(x, z)) != nullptr ? frame : 0u;
  }

std::optional<LiveWater::Sample> LiveWater::at(float x, float z) const {
  // Between the centres of four cells.
  const float   fx = x / CellCm - 0.5f, fz = z / CellCm - 0.5f;
  const int32_t x0 = int32_t(std::floor(fx)), z0 = int32_t(std::floor(fz));
  const float   tx = fx - float(x0), tz = fz - float(z0);
  Sample out;
  float  sum = 0.f, most = 0.f;
  for(int32_t i = 0; i < 4; ++i) {
    const int32_t cx = x0 + (i & 1), cz = z0 + (i >> 1);
    const float   w  = ((i & 1) != 0 ? tx : 1.f - tx) * ((i >> 1) != 0 ? tz : 1.f - tz);
    const auto*   h  = find({cx >> 3, cz >> 3});
    if(h == nullptr || w <= 0.f)
      continue;
    const size_t c = size_t(cz & (BlockCells - 1)) * size_t(BlockCells) + size_t(cx & (BlockCells - 1));
    const auto&  t = h->target[c];
    if(t.rest < NoWater)
      continue;
    sum      += w;
    out.calm += w * h->calm[c];
    out.wave += w * (h->offset[c] - h->calm[c]);
    out.speed += Tempest::Vec3(t.speedX, 0.f, t.speedZ) * w;
    if(w > most) {
      most     = w;
      out.rest = t.rest;
      }
    }
  if(sum <= 0.f)
    return std::nullopt;
  out.calm /= sum;
  out.wave /= sum;
  out.speed *= 1.f / sum;
  return out;
  }

LiveWater::Body LiveWater::body(const Tempest::Vec3& centerCm, float radiusCm, float volume, const Tempest::Vec3& speedMs) {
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
  return b;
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

void LiveWater::answer(std::vector<Block>&& at, std::vector<Cell>&& cells) {
  answeredBlocks = std::move(at);
  answeredCells  = std::move(cells);
  }

void LiveWater::advance(const Tempest::Vec3& cameraCm, uint64_t tickCount, std::vector<Body>&& displacedNow) {
  bodies = std::move(displacedNow);
  const auto away = [&](const Body& b) {
    return std::max(std::abs(b.x * 100.f - cameraCm.x), std::abs(b.z * 100.f - cameraCm.z));
    };
  std::erase_if(bodies, [&](const Body& b) { return away(b) > float(Slots) * 0.5f * BlockCm; });
  std::stable_sort(bodies.begin(), bodies.end(), [&](const Body& a, const Body& b) { return away(a) < away(b); });
  if(bodies.size() > MaxBodies)
    bodies.resize(MaxBodies);
  const float seconds = tickCount > now ? std::min(float(tickCount - now) * 0.001f, 0.25f) : 0.f;
  now = tickCount;
  ++frame;
  if(frame == 0u)
    frame = 1u;
  std::erase_if(splashes, [&](const Splash& s) { return s.time > now || now - s.time > SplashMs; });

  for(size_t i = 0; i < answeredBlocks.size() && (i + 1u) * BlockSize <= answeredCells.size(); ++i) {
    const Block b = answeredBlocks[i];
    if(find(b) == nullptr)
      continue; // forgotten since
    auto& h = *blocks[size_t(slots[slotOf(b)])];
    h.answeredOn = frame;
    for(size_t c = 0; c < BlockSize; ++c) {
      auto cell = answeredCells[i * BlockSize + c];
      if(!std::isfinite(cell.offset) || !std::isfinite(cell.rest) || !std::isfinite(cell.speedX) || !std::isfinite(cell.speedZ))
        cell = {};
      if(cell.rest < NoWater) { // no water of the solver: a level on its way back keeps the rest it belongs to
        cell      = h.target[c];
        cell.offset = cell.speedX = cell.speedZ = 0.f;
        }
      h.target[c] = cell;
      }
    }
  answeredBlocks.clear();
  answeredCells.clear();

  // Everyone's block and those around it, so that the water ahead is there in time.
  std::vector<Block> wantedNow;
  for(auto& r : requests) {
    const uint64_t v = r.load(std::memory_order_relaxed);
    if(v == 0u)
      continue;
    r.store(0u, std::memory_order_relaxed);
    const Block b = unpacked(v);
    for(int32_t z = -1; z <= 1; ++z)
      for(int32_t x = -1; x <= 1; ++x)
        wantedNow.push_back({b.x + x, b.z + z});
    }
  const auto order = [](const Block& a, const Block& b) { return std::pair(a.z, a.x) < std::pair(b.z, b.x); };
  std::sort(wantedNow.begin(), wantedNow.end(), order);
  wantedNow.erase(std::unique(wantedNow.begin(), wantedNow.end()), wantedNow.end());
  for(const auto& b : wantedNow)
    if(find(b) != nullptr)
      blocks[size_t(slots[slotOf(b)])]->askedOn = frame;
  const auto far = [&](const Block& b) {
    return std::max(std::abs((float(b.x) + 0.5f) * BlockCm - cameraCm.x), std::abs((float(b.z) + 0.5f) * BlockCm - cameraCm.z));
    };
  // Addresses repeat beyond the solver's window, where there is nothing to ask for.
  std::erase_if(wantedNow, [&](const Block& b) { return far(b) > float(Slots) * 0.5f * BlockCm - BlockCm; });
  if(wantedNow.size() > MaxBlocks) {
    std::nth_element(wantedNow.begin(), wantedNow.begin() + std::ptrdiff_t(MaxBlocks), wantedNow.end(),
                     [&](const Block& a, const Block& b) { return far(a) < far(b); });
    wantedNow.resize(MaxBlocks);
    }

  for(auto& h : blocks) {
    if(frame - h->answeredOn > LostAfter)
      for(auto& c : h->target)
        c.offset = c.speedX = c.speedZ = 0.f;
    const float step = MaxRise * seconds, calm = 1.f - std::exp(-seconds / CalmSec);
    for(size_t c = 0; c < BlockSize; ++c) {
      h->offset[c] += std::clamp(h->target[c].offset - h->offset[c], -step, step);
      h->calm[c]   += (h->offset[c] - h->calm[c]) * calm;
      }
    }

  for(const auto& b : wantedNow) {
    if(find(b) != nullptr)
      continue;
    const int32_t i = slots[slotOf(b)];
    if(i < 0 && blocks.size() >= MaxBlocks)
      continue; // until an old one is forgotten
    auto h = std::make_unique<Held>();
    h->at         = b;
    h->askedOn    = frame;
    h->answeredOn = frame;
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
    slots[slotOf(blocks[i]->at)] = -1;
    if(i + 1u != blocks.size()) {
      blocks[i] = std::move(blocks.back());
      slots[slotOf(blocks[i]->at)] = int32_t(i);
      }
    blocks.pop_back();
    }

  asked.clear();
  for(const auto& h : blocks)
    asked.push_back(h->at);
  }
