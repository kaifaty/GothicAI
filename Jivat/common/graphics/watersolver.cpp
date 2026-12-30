#include "watersolver.h"
#include "resources.h"

#include "graphics/shaders.h"
#include "graphics/watermap.h"

#include <Tempest/Device>
#include <Tempest/Pixmap>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

using namespace Tempest;

namespace {

constexpr int32_t UploadRows = 64; // of a whole window in one frame

struct SprayList { // water_foam.comp
  uint32_t           count = 0, pad[3] = {};
  WaterSolver::Spray at[WaterSolver::MaxSprays];
  };

int32_t snapped(float cameraCm) {
  const float block = WaterSolver::CellCm * float(WaterSolver::SnapCells);
  return int32_t(std::lround(cameraCm / block)) * WaterSolver::SnapCells - WaterSolver::GridSize / 2;
  }

size_t address(int32_t x, int32_t z) {
  constexpr int32_t mask = WaterSolver::GridSize - 1;
  return size_t(z & mask) * size_t(WaterSolver::GridSize) + size_t(x & mask);
  }

float percentile(std::vector<float>& values, double share) {
  if(values.empty())
    return 0.f;
  const auto at = values.begin() + std::ptrdiff_t(double(values.size() - 1u) * share);
  std::nth_element(values.begin(), at, values.end());
  return *at;
  }

float half(uint16_t v) {
  const float mantissa = float(v & 0x3ffu) / 1024.f;
  const int   exponent = (v >> 10u) & 0x1f;
  const float sign     = (v & 0x8000u) != 0 ? -1.f : 1.f;
  if(exponent == 31)
    return std::numeric_limits<float>::quiet_NaN();
  return sign * (exponent == 0 ? std::ldexp(mantissa, -14) : std::ldexp(1.f + mantissa, exponent - 15));
  }

} // namespace

WaterSolver::WaterSolver() = default;

WaterSolver::~WaterSolver() {
  release();
  }

std::shared_ptr<const std::vector<float>> WaterSolver::looksOf(const WaterMap& map) {
  auto list = std::make_shared<std::vector<float>>();
  for(const auto& look : map.looks())
    list->push_back(Resources::hasWaterMaterial(look.texture.data()) ? KeepsSheet : std::clamp(look.waveCm + 1.f, 1.f, KeepsSheet - 1.f));
  return list;
  }

void WaterSolver::setMap(std::shared_ptr<const WaterMap> water, std::shared_ptr<const std::vector<float>> l) {
  if(job.valid())
    (void)job.get(); // Discard the result for the old map.
  release();
  dry   = false;
  map   = std::move(water);
  looks = std::move(l);
  }

void WaterSolver::allocate() {
  auto& device = Resources::device();
  const auto image = [&](TextureFormat format) { return device.image2d(format, uint32_t(GridSize), uint32_t(GridSize)); };
  for(auto& i : depthImg)
    i = image(TextureFormat::R32F);
  for(auto& i : velocityImg)
    i = image(TextureFormat::RG16F);
  bedImg     = image(TextureFormat::R32F);
  restImg    = image(TextureFormat::RGBA32F);
  steadyImg  = image(TextureFormat::RGBA16F);
  lookImg    = image(TextureFormat::R8);
  surfaceImg = image(TextureFormat::RGBA32F);
  flowImg    = image(TextureFormat::RGBA16F);
  for(auto& i : foamImg)
    i = image(TextureFormat::R32F);
  traceBuf   = device.ssbo(Uninitialized, size_t(GridSize) * size_t(GridSize) * 2u * sizeof(float)); // filled with the cells
  sprays     = device.ssbo(Uninitialized, sizeof(SprayList));
  tiles      = device.ssbo(Uninitialized, size_t(Densities) * size_t(TileCount) * size_t(TileCount) * sizeof(uint32_t));
  draws      = device.ssbo(Uninitialized, size_t(Densities) * 4u * sizeof(uint32_t));
  bounds     = device.ssbo(std::vector<int32_t>(size_t(GridSize / 8) * size_t(GridSize / 8) * 4u, 2)); // HasLevel: every group is cleared once
  wet        = device.ssbo(nullptr, size_t(GridSize / 8) * size_t(GridSize / 8) * sizeof(uint32_t));
  groups     = device.ssbo(Uninitialized, (4u + size_t(GridSize / 8) * size_t(GridSize / 8)) * sizeof(uint32_t));
  for(auto& f : liveFrames) {
    f.bodies = device.ssbo(BufferHeap::Upload,   Uninitialized, 2u * LiveWater::MaxBodies * sizeof(LiveWater::Body));
    f.reach  = device.ssbo(BufferHeap::Upload,   Uninitialized, MaxPushed * sizeof(LiveWater::Block));
    f.asked  = device.ssbo(BufferHeap::Upload,   Uninitialized, LiveWater::MaxBlocks * sizeof(LiveWater::Block));
    f.cells  = device.ssbo(BufferHeap::Readback, Uninitialized, LiveWater::MaxBlocks * sizeof(LiveWater::Cells));
    f.spray  = device.ssbo(BufferHeap::Readback, Uninitialized, sizeof(SprayList));
    f.splashes = device.ssbo(BufferHeap::Upload, Uninitialized, MaxSplashed * sizeof(WaterSplash::Foam));
    f.arrivals = device.ssbo(BufferHeap::Upload,   Uninitialized, LandingBlocks * WaterCascade::MaxArrivals * sizeof(WaterCascade::Arrival));
    f.landing  = device.ssbo(BufferHeap::Upload,   Uninitialized, LandingBlocks * WaterCascade::MaxArrivals * sizeof(Landing));
    f.taken    = device.ssbo(BufferHeap::Readback, Uninitialized, sizeof(takenBefore));
    }
  std::vector<WaterCascade::Fall> list(falls);
  list.resize(WaterCascade::MaxFalls);
  fallList    = device.ssbo(list);
  takenBefore = {};
  taken       = device.ssbo(std::vector<uint32_t>(takenBefore.begin(), takenBefore.end()));
  listed     = false;
  stepId     = 16; // more than water_surface.glsl waits, so that zero is long ago
  running    = true;
  }

void WaterSolver::release() {
  running  = false;
  whole    = false;
  shown    = false;
  lastTick = 0;
  pending  = 0;
  steps    = 0;
  fills.clear();
  cells.clear();
  pushed.clear();
  pushedKnown = false;
  for(auto& f : liveFrames) {
    for(auto* b : {&f.bodies, &f.reach, &f.asked, &f.cells, &f.spray, &f.splashes, &f.arrivals, &f.landing, &f.taken})
      if(!b->isEmpty())
        Resources::recycle(std::move(*b));
    f.blocks.clear();
    f.hasSpray = false;
    f.hasTaken = false;
    }
  landed.clear();
  fallen = {};
  sprayed.clear();
  splashed.clear();
  for(auto* i : {&depthImg[0], &depthImg[1], &velocityImg[0], &velocityImg[1], &bedImg, &restImg, &steadyImg, &lookImg,
                 &surfaceImg, &flowImg, &foamImg[0], &foamImg[1]})
    if(!i->isEmpty())
      Resources::recycle(std::move(*i));
  for(auto* b : {&tiles, &draws, &wet, &bounds, &groups, &traceBuf, &sprays, &fallList, &taken})
    if(!b->isEmpty())
      Resources::recycle(std::move(*b));
  for(size_t i = 0; i < Resources::MaxFramesInFlight; ++i) {
    if(!uploads[i].isEmpty())
      Resources::recycle(std::move(uploads[i]));
    uploadSize[i] = 0;
    }
  }

// On another thread.
WaterSolver::Job WaterSolver::read(const WaterMap& map, const std::vector<float>& looks, Job job) {
  job.dry = !map.hasWater(float(job.x) * CellCm, float(job.z) * CellCm, float(GridSize) * CellCm);
  if(job.dry)
    return job;
  std::vector<WaterMap::Column> columns;
  const auto fill = [&](int32_t x, int32_t z, int32_t w, int32_t h) {
    columns.resize(size_t(w) * size_t(h));
    map.columns(x, z, w, h, CellCm, columns.data());
    job.fills.push_back({x, z, w, h, uint32_t(job.cells.size())});
    for(size_t i = 0; i < columns.size(); ++i) {
      const auto& c = columns[i];
      Cell cell = {c.bed, c.depth, c.currentX, c.currentZ, c.hold, c.look < 0 ? 0.f : looks[size_t(c.look)], c.depth, c.currentX, c.currentZ};
      if(const auto* r = job.state != nullptr ? job.state->cell(x + int32_t(i) % w, z + int32_t(i) / w) : nullptr) {
        cell.now  = float(r->depth) * 0.001f;
        cell.nowX = float(r->speedX) * 0.001f;
        cell.nowZ = float(r->speedZ) * 0.001f;
        cell.foam = float(r->foam) / 65535.f;
        }
      job.cells.push_back(cell);
      }
    };
  const int32_t dx = job.x - job.fromX, dz = job.z - job.fromZ;
  if(job.whole) {
    job.cells.reserve(size_t(GridSize) * size_t(GridSize));
    for(int32_t z = 0; z < GridSize; z += UploadRows)
      fill(job.x, job.z + z, GridSize, UploadRows);
    return job;
    }
  if(dx != 0)
    fill(dx > 0 ? job.fromX + GridSize : job.x, job.z, std::abs(dx), GridSize);
  if(dz != 0)
    fill(job.x, dz > 0 ? job.fromZ + GridSize : job.z, GridSize, std::abs(dz));
  return job;
  }

void WaterSolver::take(Job&& done, uint64_t tickCount) {
  if(!done.whole && (!whole || done.fromX != x0 || done.fromZ != z0))
    return; // the window it continues is gone
  dry = done.dry;
  if(dry) {
    dryX = done.x;
    dryZ = done.z;
    release();
    return;
    }
  x0    = done.x;
  z0    = done.z;
  fills = std::move(done.fills);
  cells = std::move(done.cells);
  if(!done.whole)
    return;
  state = done.state;
  if(!running)
    allocate();
  whole    = false;
  pushedKnown = false;
  pending  = 0;
  lastTick = tickCount;
  }

void WaterSolver::update(const Vec3& camera, uint64_t tickCount, bool needed) {
  shown = false;
  steps = 0;
  if(!needed || map == nullptr) {
    if(running)
      release();
    return;
    }
  focus = camera;
  // What came before has to be on the GPU first: a strip continues it.
  if(fills.empty() && job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    take(job.get(), tickCount);

  const int32_t nx = snapped(camera.x), nz = snapped(camera.z);
  const auto*   now   = rivers != nullptr ? rivers->get() : nullptr;
  const bool    known = whole ? nx == x0 && nz == z0 && state == now : !fills.empty() || (dry && nx == dryX && nz == dryZ);
  if(!job.valid() && !known) {
    Job next;
    next.fromX = x0;
    next.fromZ = z0;
    next.x     = nx;
    next.z     = nz;
    next.state = now;
    next.whole = !whole || state != now || std::abs(nx - x0) >= GridSize || std::abs(nz - z0) >= GridSize;
    job = std::async(std::launch::async, [map = map, rivers = rivers, looks = looks, next] { return read(*map, *looks, next); });
    }
  if(!whole)
    return;

  shown    = true;
  pending += double(tickCount > lastTick ? tickCount - lastTick : 0u) * 0.001;
  lastTick = tickCount;
  steps    = std::min(int(pending / double(StepSec)), MaxSteps);
  pending  = std::min(pending - double(steps) * double(StepSec), double(StepSec));
  }

void WaterSolver::upload(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId) {
  // A strip has to be there before the next step, a whole window can wait.
  const size_t   count = whole ? fills.size() : 1u;
  const uint32_t first = fills.front().offset;
  const auto&    last  = fills[count - 1u];
  const size_t   bytes = (size_t(last.offset - first) + size_t(last.w) * size_t(last.h)) * sizeof(Cell);
  if(uploadSize[fId] < bytes) {
    if(!uploads[fId].isEmpty())
      Resources::recycle(std::move(uploads[fId]));
    uploads[fId]    = Resources::device().ssbo(BufferHeap::Upload, Uninitialized, bytes);
    uploadSize[fId] = bytes;
    }
  uploads[fId].update(cells.data() + first, 0, bytes);
  cmd.setBinding(0, uploads[fId]);
  cmd.setBinding(1, depthImg[depthCur]);
  cmd.setBinding(2, velocityImg[velocityCur]);
  cmd.setBinding(3, bedImg);
  cmd.setBinding(4, restImg);
  cmd.setBinding(5, depthImg[depthCur ^ 1u]);
  cmd.setBinding(6, lookImg);
  cmd.setBinding(7, wet);
  cmd.setBinding(8, velocityImg[velocityCur ^ 1u]);
  cmd.setBinding(9, foamImg[foamCur]);
  cmd.setBinding(10, foamImg[foamCur ^ 1u]);
  cmd.setBinding(11, traceBuf);
  cmd.setBinding(12, steadyImg);
  cmd.setPipeline(shaders.waterSolverFill);
  for(size_t i = 0; i < count; ++i) {
    const auto& f = fills[i];
    Push push;
    push.originX = f.x;
    push.originZ = f.z;
    push.sizeX   = f.w;
    push.sizeZ   = f.h;
    push.offset  = f.offset - first;
    push.stepId  = stepId;
    cmd.setPushData(push);
    cmd.dispatchThreads(size_t(f.w), size_t(f.h));
    }
  fills.erase(fills.begin(), fills.begin() + std::ptrdiff_t(count));
  if(fills.empty()) {
    cells = {};
    whole = true;
    }
  }

void WaterSolver::step(Encoder<CommandBuffer>& cmd, const Shaders& shaders) {
  Push push;
  push.originX = x0;
  push.originZ = z0;
  push.drag    = tuning.manning * tuning.manning;
  push.haste   = tuning.haste;
  push.hold    = 1.f - std::exp(-tuning.hold * StepSec);
  push.level   = 1.f - std::exp(-tuning.level * StepSec);
  push.feed    = 1.f - std::exp(-tuning.feed * StepSec);
  push.stepId  = ++stepId;
  push.offset  = fallsHere() ? uint32_t(falls.size()) : 0u;

  const auto nearest = Sampler::nearest();
  const auto bind = [&] {
    cmd.setBinding(0, depthImg[depthCur],       nearest);
    cmd.setBinding(1, velocityImg[velocityCur], nearest);
    cmd.setBinding(2, bedImg,                   nearest);
    cmd.setBinding(3, restImg,                  nearest);
    cmd.setBinding(6, groups);
    cmd.setBinding(8, steadyImg,                nearest);
    cmd.setPushData(push);
    };
  bind();
  cmd.setBinding(4, velocityImg[velocityCur ^ 1u]);
  cmd.setPipeline(shaders.waterSolverVelocity);
  cmd.dispatchIndirect(groups, 0);
  velocityCur ^= 1u;

  bind();
  cmd.setBinding(5, depthImg[depthCur ^ 1u]);
  cmd.setBinding(7, wet);
  cmd.setBinding(9, fallList);
  cmd.setBinding(10, taken);
  cmd.setPipeline(shaders.waterSolverDepth);
  cmd.dispatchIndirect(groups, 0);
  depthCur ^= 1u;
  }

bool WaterSolver::fallsHere() const {
  constexpr float cell = CellCm * 0.01f;
  const float left = float(x0) * cell, front = float(z0) * cell, side = float(GridSize) * cell;
  return std::any_of(falls.begin(), falls.end(), [&](const WaterCascade::Fall& f) {
    return f.x1 > left && f.x0 < left + side && f.z1 > front && f.z0 < front + side;
    });
  }

bool WaterSolver::inWindow(LiveWater::Block b) const {
  constexpr int32_t cells = LiveWater::BlockCells;
  return b.x * cells >= x0 && b.z * cells >= z0 && (b.x + 1) * cells <= x0 + GridSize && (b.z + 1) * cells <= z0 + GridSize;
  }

void WaterSolver::pushWater(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId) {
  std::vector<LiveWater::Body> bodies(live->displaced().begin(), live->displaced().end());
  for(auto& b : bodies)
    b.height *= share(std::max(std::abs(b.x * 100.f - focus.x), std::abs(b.z * 100.f - focus.z)));
  if(!pushedKnown) { // who already stands in the water makes no wave
    pushed      = bodies;
    pushedKnown = true;
    }
  const bool drags = std::any_of(bodies.begin(), bodies.end(), [](const LiveWater::Body& b) { return b.drag > 0.f; });
  if(!drags && bodies == pushed)
    return; // at rest
  std::vector<LiveWater::Block> reach;
  constexpr float block = LiveWater::BlockCm * 0.01f;
  for(const auto* list : {&bodies, &pushed})
    for(const auto& b : *list)
      for(int32_t z = int32_t(std::floor((b.z - b.radius) / block)); float(z) * block < b.z + b.radius + 0.25f; ++z)
        for(int32_t x = int32_t(std::floor((b.x - b.radius) / block)); float(x) * block < b.x + b.radius + 0.25f; ++x)
          if(const LiveWater::Block at{x, z}; b.height > 0.f && inWindow(at) && std::find(reach.begin(), reach.end(), at) == reach.end())
            reach.push_back(at);
  if(!reach.empty()) {
    auto& f = liveFrames[fId];
    const uint32_t now = uint32_t(bodies.size());
    f.reach.update(reach.data(), 0, reach.size() * sizeof(reach[0]));
    if(!bodies.empty())
      f.bodies.update(bodies.data(), 0, bodies.size() * sizeof(bodies[0]));
    if(!pushed.empty())
      f.bodies.update(pushed.data(), size_t(now) * sizeof(bodies[0]), pushed.size() * sizeof(pushed[0]));
    const struct { uint32_t bodies, before; float seconds; } push = {now, uint32_t(pushed.size()), float(steps) * StepSec};
    cmd.setDebugMarker("WaterSolver-bodies");
    cmd.setBinding(0, velocityImg[velocityCur], Sampler::nearest());
    cmd.setBinding(1, velocityImg[velocityCur ^ 1u]);
    cmd.setBinding(2, f.reach);
    cmd.setBinding(3, f.bodies);
    cmd.setBinding(4, depthImg[depthCur]);
    cmd.setBinding(5, bedImg,  Sampler::nearest());
    cmd.setBinding(6, restImg, Sampler::nearest());
    cmd.setPushData(push);
    cmd.setPipeline(shaders.waterBodies);
    cmd.dispatch(reach.size());
    if(drags) { // else the velocity is what it was
      cmd.setBinding(0, velocityImg[velocityCur ^ 1u], Sampler::nearest());
      cmd.setBinding(1, velocityImg[velocityCur]);
      cmd.setBinding(2, f.reach);
      cmd.setPushData(push);
      cmd.setPipeline(shaders.waterBodiesCopy);
      cmd.dispatch(reach.size());
      }
    }
  pushed = std::move(bodies);
  }

void WaterSolver::setFalls(std::span<const WaterCascade::Fall> list) {
  release();
  falls.assign(list.begin(), list.begin() + std::ptrdiff_t(std::min(list.size(), WaterCascade::MaxFalls)));
  }

void WaterSolver::land(std::span<const WaterCascade::Arrival> list) {
  if(shown)
    landed.insert(landed.end(), list.begin(), list.end());
  }

void WaterSolver::landWater(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId) {
  constexpr float   radius = WaterCascade::Arrival::Radius, cell = CellCm * 0.01f, block = LiveWater::BlockCm * 0.01f;
  constexpr int32_t around = int32_t(radius / cell) + 1, fine = 8, side = GridSize / LiveWater::BlockCells;
  // Sums of the kernel over whole cells by the place in a cell, so that no water is lost.
  struct Kernel { float all = 0.f, ring = 0.f; };
  static const auto kernels = [] {
    std::array<Kernel, size_t(fine * fine)> out;
    for(int32_t i = 0; i < fine * fine; ++i)
      for(int32_t z = -around; z <= around; ++z)
        for(int32_t x = -around; x <= around; ++x) {
          const float dx = (float(x) + 0.5f - (float(i % fine) + 0.5f) / float(fine)) * cell;
          const float dz = (float(z) + 0.5f - (float(i / fine) + 0.5f) / float(fine)) * cell;
          const float u  = (dx * dx + dz * dz) / (radius * radius);
          if(u >= 1.f)
            continue;
          out[size_t(i)].all  += (1.f - u) * (1.f - u);
          out[size_t(i)].ring += (1.f - u) * (1.f - u) * (1.f - 4.f * u);
          }
    return out;
    }();
  // After a long frame more has landed than a frame takes: the rest comes down with its neighbours.
  for(size_t i = WaterCascade::MaxArrivals; i < landed.size(); ++i) {
    const auto last = landed.begin() + std::ptrdiff_t(WaterCascade::MaxArrivals);
    const auto beside = std::find_if(landed.begin(), last, [&](const auto& a) { return std::hypot(a.x - landed[i].x, a.z - landed[i].z) < 2.f * radius; });
    (beside != last ? *beside : landed.front()).volume += landed[i].volume;
    }
  landed.resize(std::min(landed.size(), WaterCascade::MaxArrivals));

  std::vector<Landing> reach;
  std::array<uint16_t, size_t(side * side)> slots = {}; // of a block of the window in reach, from 1
  const auto visit = [&](const WaterCascade::Arrival& a, auto&& f) {
    for(int32_t z = int32_t(std::floor((a.z - radius) / block)); float(z) * block < a.z + radius; ++z)
      for(int32_t x = int32_t(std::floor((a.x - radius) / block)); float(x) * block < a.x + radius; ++x)
        if(inWindow({x, z}))
          f(x, z, slots[size_t(z & (side - 1)) * size_t(side) + size_t(x & (side - 1))]);
    };
  for(auto& a : landed) {
    const int32_t fx = int32_t(std::floor(a.x / cell * float(fine))), fz = int32_t(std::floor(a.z / cell * float(fine)));
    const auto&   k  = kernels[size_t((fz & (fine - 1)) * fine + (fx & (fine - 1)))];
    a.x      = (float(fx) + 0.5f) * cell / float(fine);
    a.z      = (float(fz) + 0.5f) * cell / float(fine);
    a.volume = (a.volume / (cell * cell) + a.crater * k.ring) / k.all; // from here on a height
    visit(a, [&](int32_t x, int32_t z, uint16_t& slot) {
      if(slot == 0) {
        reach.push_back({x, z});
        slot = uint16_t(reach.size());
        }
      ++reach[slot - 1u].count;
      });
    }
  uint32_t total = 0;
  for(auto& r : reach) {
    r.first = total;
    total  += std::exchange(r.count, 0u);
    }
  std::vector<WaterCascade::Arrival> list(total);
  for(const auto& a : landed)
    visit(a, [&](int32_t, int32_t, uint16_t& slot) {
      auto& r = reach[slot - 1u];
      list[r.first + r.count++] = a;
      });
  landed.clear();
  if(reach.empty())
    return;
  auto& f = liveFrames[fId];
  f.arrivals.update(list.data(), 0, list.size() * sizeof(list[0]));
  f.landing.update(reach.data(), 0, reach.size() * sizeof(reach[0]));
  cmd.setDebugMarker("WaterSolver-falls");
  cmd.setBinding(0, depthImg[depthCur]);
  cmd.setBinding(1, bedImg,  Sampler::nearest());
  cmd.setBinding(2, restImg, Sampler::nearest());
  cmd.setBinding(3, f.landing);
  cmd.setBinding(4, f.arrivals);
  cmd.setPipeline(shaders.waterFalls);
  cmd.dispatch(reach.size());
  }

void WaterSolver::readFalls(uint8_t fId) {
  auto& f = liveFrames[fId];
  if(!f.hasTaken)
    return;
  f.hasTaken = false;
  decltype(takenBefore) now;
  Resources::device().readBytes(f.taken, now.data(), sizeof(now));
  for(size_t i = 0; i < now.size(); ++i)
    fallen[i] += double(now[i] - takenBefore[i]) / 1048576.0;
  takenBefore = now;
  }

// The frame that asked with this fId is over.
void WaterSolver::readLive(uint8_t fId) {
  auto& f = liveFrames[fId];
  if(live == nullptr || f.blocks.empty())
    return;
  answer.resize(f.blocks.size());
  Resources::device().readBytes(f.cells, answer.data(), answer.size() * sizeof(answer[0]));
  live->answer(f.blocks, answer);
  }

void WaterSolver::readSpray(uint8_t fId) {
  auto& f = liveFrames[fId];
  if(!f.hasSpray)
    return;
  f.hasSpray = false;
  SprayList list;
  Resources::device().readBytes(f.spray, &list, sizeof(list));
  sprayed.assign(list.at, list.at + std::min(list.count, MaxSprays));
  }

void WaterSolver::addFoam(const WaterSplash::Foam& foam) {
  if(shown && foam.strength > 0.f && splashed.size() < MaxSplashed)
    splashed.push_back(foam);
  }

void WaterSolver::moveFoam(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId, const StorageBuffer& scene, float passed) {
  const struct { int32_t originX, originZ; float seconds; uint32_t stepId, splashes; } push = {x0, z0, passed, stepId, uint32_t(splashed.size())};
  if(!splashed.empty())
    liveFrames[fId].splashes.update(splashed.data(), 0, splashed.size() * sizeof(splashed[0]));
  splashed.clear();
  cmd.setDebugMarker("WaterSolver-foam");
  cmd.setBinding(0, foamImg[foamCur], Sampler::bilinear(ClampMode::Repeat));
  cmd.setBinding(1, foamImg[foamCur ^ 1u]);
  cmd.setBinding(2, surfaceImg, Sampler::nearest());
  cmd.setBinding(3, flowImg,    Sampler::bilinear(ClampMode::Repeat));
  cmd.setBinding(4, groups);
  cmd.setBinding(5, sprays);
  cmd.setBinding(6, scene);
  cmd.setBinding(7, steadyImg, Sampler::nearest());
  cmd.setBinding(8, liveFrames[fId].splashes);
  cmd.setBinding(9, restImg, Sampler::nearest());
  cmd.setPushData(push);
  cmd.setPipeline(shaders.waterFoam);
  cmd.dispatchIndirect(groups, 0);
  foamCur ^= 1u;

  cmd.setBinding(0, sprays);
  cmd.setBinding(1, liveFrames[fId].spray);
  cmd.setPipeline(shaders.waterSpray);
  cmd.dispatch(1);
  liveFrames[fId].hasSpray = true;
  }

void WaterSolver::askLive(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId) {
  auto& f = liveFrames[fId];
  for(const auto& b : live->wanted())
    if(inWindow(b) && f.blocks.size() < LiveWater::MaxBlocks)
      f.blocks.push_back(b);
  if(f.blocks.empty())
    return;
  f.asked.update(f.blocks.data(), 0, f.blocks.size() * sizeof(f.blocks[0]));
  cmd.setDebugMarker("WaterSolver-live");
  cmd.setBinding(0, surfaceImg, Sampler::nearest());
  cmd.setBinding(1, flowImg,    Sampler::nearest());
  cmd.setBinding(2, bedImg,     Sampler::nearest());
  cmd.setBinding(3, f.asked);
  cmd.setBinding(4, f.cells);
  cmd.setPipeline(shaders.waterLive);
  cmd.dispatch(f.blocks.size());
  }

void WaterSolver::record(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId, const StorageBuffer& scene) {
  if(!running)
    return;
  readLive(fId);
  readSpray(fId);
  readFalls(fId);
  cmd.setFramebuffer({});
  cmd.setDebugMarker("WaterSolver");
  if(!fills.empty()) {
    upload(cmd, shaders, fId);
    listed = false;
    }
  if(!shown)
    return;
  // Water crosses less than half a cell in a step and a group is 8 cells wide, so a list with the neighbours of the
  // water serves many steps.
  if(!listed || stepId >= listStep + ListSteps) {
    const struct { int32_t originX, originZ; uint32_t stepId; } list = {x0, z0, stepId};
    cmd.setBinding(0, wet);
    cmd.setBinding(1, bounds);
    cmd.setBinding(2, groups);
    cmd.setPushData(list);
    cmd.setPipeline(shaders.waterGroupsClear);
    cmd.dispatch(1);
    cmd.setPipeline(shaders.waterGroups);
    cmd.dispatchThreads(GridSize / 8, GridSize / 8);
    listed   = true;
    listStep = stepId;
    }
  const bool  stepped = steps > 0;
  const float passed  = float(steps) * StepSec;
  if(stepped && live != nullptr)
    pushWater(cmd, shaders, fId);
  if(stepped && !landed.empty())
    landWater(cmd, shaders, fId);
  if(stepped)
    cmd.setDebugMarker("WaterSolver-steps");
  for(; steps > 0; --steps)
    step(cmd, shaders);
  // The counter only grows and its water waits a quarter of a second over the edge, so a few frames make no difference.
  if(stepped && fallsHere() && ++takenAge >= TakenFrames) {
    takenAge = 0;
    cmd.setDebugMarker("WaterSolver-taken");
    cmd.setBinding(0, taken);
    cmd.setBinding(1, liveFrames[fId].taken);
    cmd.setPipeline(shaders.waterFallsCopy);
    cmd.dispatch(1);
    liveFrames[fId].hasTaken = true;
    }

  cmd.setDebugMarker("WaterSurface-prepare");
  cmd.setBinding(0, draws);
  cmd.setBinding(1, sprays);
  cmd.setPipeline(shaders.waterDrawsClear);
  cmd.dispatch(1);
  struct {
    int32_t originX, originZ;
    float   focusX, focusZ; // m
    float   time;           // from the step before the last one to the last one
    float   now, passed;    // s
    } push = {x0, z0, focus.x * 0.01f, focus.z * 0.01f, float(std::min(pending / double(StepSec), 1.0)), now(), passed};
  const auto nearest = Sampler::nearest();
  cmd.setBinding(0, depthImg[depthCur],       nearest);
  cmd.setBinding(1, depthImg[depthCur ^ 1u],  nearest);
  cmd.setBinding(2, velocityImg[velocityCur], nearest);
  cmd.setBinding(3, bedImg,                   nearest);
  cmd.setBinding(4, restImg,                  nearest);
  cmd.setBinding(5, lookImg,                  nearest);
  cmd.setBinding(6, surfaceImg);
  cmd.setBinding(7, flowImg);
  cmd.setBinding(8, groups);
  cmd.setBinding(9, bounds);
  cmd.setBinding(10, traceBuf);
  cmd.setBinding(11, steadyImg,               nearest);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.waterSurfacePrepare);
  cmd.dispatchIndirect(groups, 0);

  if(stepped)
    moveFoam(cmd, shaders, fId, scene, passed);

  // Once for a step, in a frame without one where there is such.
  if(live != nullptr && liveDue)
    askLive(cmd, shaders, fId);
  liveDue = stepped;

  cmd.setDebugMarker("WaterSurface-tiles");
  cmd.setBinding(0, scene);
  cmd.setBinding(1, bounds);
  cmd.setBinding(2, tiles);
  cmd.setBinding(3, draws);
  cmd.setPushData(push);
  cmd.setPipeline(shaders.waterSurfaceTiles);
  cmd.dispatchThreads(TileCount, TileCount);
  }

void WaterSolver::drawSurface(Encoder<CommandBuffer>& cmd, const Shaders& shaders) const {
  if(!shown)
    return;
  struct {
    int32_t  originX, originZ;
    float    focusX, focusZ;
    uint32_t density;
    } push = {x0, z0, focus.x * 0.01f, focus.z * 0.01f, 0};
  cmd.setBinding(1, tiles);
  cmd.setPipeline(shaders.waterSurface);
  for(uint32_t i = 0; i < Densities; ++i) {
    push.density = i;
    cmd.setPushData(push);
    cmd.drawIndirect(draws, i * 4u * sizeof(uint32_t));
    }
  }

float WaterSolver::share(float distanceCm) {
  const float t = std::clamp((5800.f - distanceCm) / 1600.f, 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

WaterSolver::Report WaterSolver::report() const {
  Report out;
  if(!whole || !fills.empty())
    return out;
  constexpr size_t N = size_t(GridSize) * size_t(GridSize);
  auto& device = Resources::device();
  const auto depthPm = device.readPixels(depth()), velocityPm = device.readPixels(velocity()), bedPm = device.readPixels(bed());
  std::vector<float>    d(N), b(N);
  std::vector<uint16_t> v(N * 2u);
  std::memcpy(d.data(), depthPm.data(),    N * sizeof(float));
  std::memcpy(b.data(), bedPm.data(),      N * sizeof(float));
  std::memcpy(v.data(), velocityPm.data(), N * 2u * sizeof(uint16_t));
  std::vector<WaterMap::Column> rest(N);
  map->columns(x0, z0, GridSize, GridSize, CellCm, rest.data());

  constexpr float Wet = 0.03f; // m, thinner films do not count
  std::vector<float> lake, river, lakeSpeed, riverSpeed, mapSpeed;
  out.lowest = std::numeric_limits<float>::infinity();
  for(int32_t z = 0; z < GridSize; ++z)
    for(int32_t x = 0; x < GridSize; ++x) {
      const size_t at = address(x0 + x, z0 + z);
      const auto&  r  = rest[size_t(z) * size_t(GridSize) + size_t(x)];
      const float  h  = d[at];
      const float  vx = half(v[at * 2u]), vz = half(v[at * 2u + 1u]);
      if(!std::isfinite(h) || !std::isfinite(vx) || !std::isfinite(vz)) {
        ++out.notFinite;
        continue;
        }
      out.lowest  = std::min(out.lowest, h);
      out.volume += double(h) * double(CellCm * CellCm) * 1e-4;
      const float right = x + 1 < GridSize ? half(v[address(x0 + x + 1, z0 + z) * 2u]) : 0.f;
      const float front = z + 1 < GridSize ? half(v[address(x0 + x, z0 + z + 1) * 2u + 1u]) : 0.f;
      const float speed = std::hypot(0.5f * (vx + right), 0.5f * (vz + front));
      const bool  wet = h > Wet, mapped = r.depth > Wet;
      out.wet += wet;
      out.spilled += wet && !mapped;
      out.dried   += !wet && mapped;
      if(!wet || !mapped)
        continue;
      out.fastest = std::max(out.fastest, speed);
      const float over = b[at] + h - r.bed - r.depth;
      if(x == 0 || z == 0 || x == GridSize - 1 || z == GridSize - 1) {
        const auto* s = state != nullptr ? state->cell(x0 + x, z0 + z) : nullptr;
        out.edgeStep  = std::max(out.edgeStep, std::abs(s != nullptr ? h - float(s->depth) * 0.001f : over));
        }
      const float current = std::hypot(r.currentX, r.currentZ);
      if(r.hold > 0.f) {
        lake.push_back(over);
        lakeSpeed.push_back(speed);
        }
      else if(current > 0.05f) {
        river.push_back(over);
        riverSpeed.push_back(speed);
        mapSpeed.push_back(current);
        }
      }
  out.lakeCells  = lake.size();
  out.riverCells = river.size();
  out.lake       = {percentile(lake, 0.05),  percentile(lake, 0.5),  percentile(lake, 0.95)};
  out.river      = {percentile(river, 0.05), percentile(river, 0.5), percentile(river, 0.95)};
  out.lakeSpeed  = percentile(lakeSpeed, 0.95);
  out.riverSpeed = {percentile(riverSpeed, 0.5), percentile(riverSpeed, 0.9)};
  out.mapSpeed   = {percentile(mapSpeed, 0.5),   percentile(mapSpeed, 0.9)};
  return out;
  }
