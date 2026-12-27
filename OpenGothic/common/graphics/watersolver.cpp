#include "watersolver.h"
#include "resources.h"

#include "graphics/shaders.h"
#include "graphics/watermap.h"

#include <Tempest/Device>
#include <Tempest/Pixmap>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using namespace Tempest;

namespace {

static_assert(sizeof(WaterMap::Column) == 5u * sizeof(float));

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

void WaterSolver::setMap(std::shared_ptr<const WaterMap> water) {
  release();
  dry = false;
  map = std::move(water);
  }

void WaterSolver::release() {
  running  = false;
  lastTick = 0;
  pending  = 0;
  steps    = 0;
  fills.clear();
  columns.clear();
  for(auto* i : {&depthImg[0], &depthImg[1], &velocityImg[0], &velocityImg[1], &bedImg, &restImg, &limitImg})
    if(!i->isEmpty())
      Resources::recycle(std::move(*i));
  for(size_t i = 0; i < Resources::MaxFramesInFlight; ++i) {
    if(!upload[i].isEmpty())
      Resources::recycle(std::move(upload[i]));
    uploadSize[i] = 0;
    }
  }

void WaterSolver::fill(int32_t x, int32_t z, int32_t w, int32_t h) {
  const size_t at = columns.size();
  columns.resize(at + size_t(w) * size_t(h) * 5u);
  map->columns(x, z, w, h, CellCm, reinterpret_cast<WaterMap::Column*>(columns.data() + at));
  fills.push_back({x, z, w, h, uint32_t(at / 5u)});
  }

void WaterSolver::update(const Vec3& camera, uint64_t tickCount, bool needed) {
  const int32_t nx = snapped(camera.x), nz = snapped(camera.z);
  if(!needed || map == nullptr) {
    if(running)
      release();
    return;
    }
  if(dry && nx == dryX && nz == dryZ)
    return;
  if(!running || nx != x0 || nz != z0) {
    dry = !map->hasWater(float(nx) * CellCm, float(nz) * CellCm, float(GridSize) * CellCm);
    if(dry) {
      dryX = nx;
      dryZ = nz;
      if(running)
        release();
      return;
      }
    const int32_t dx = nx - x0, dz = nz - z0;
    if(!running || std::abs(dx) >= GridSize || std::abs(dz) >= GridSize) {
      fills.clear();
      columns.clear();
      fill(nx, nz, GridSize, GridSize);
      pending = 0;
      }
    else {
      if(dx != 0)
        fill(dx > 0 ? x0 + GridSize : nx, nz, std::abs(dx), GridSize);
      if(dz != 0)
        fill(nx, dz > 0 ? z0 + GridSize : nz, GridSize, std::abs(dz));
      }
    x0 = nx;
    z0 = nz;
    if(!running) {
      auto& device = Resources::device();
      for(auto& i : depthImg)
        i = device.image2d(TextureFormat::R32F, uint32_t(GridSize), uint32_t(GridSize));
      for(auto& i : velocityImg)
        i = device.image2d(TextureFormat::RG16F, uint32_t(GridSize), uint32_t(GridSize));
      bedImg   = device.image2d(TextureFormat::R32F,    uint32_t(GridSize), uint32_t(GridSize));
      restImg  = device.image2d(TextureFormat::RGBA32F, uint32_t(GridSize), uint32_t(GridSize));
      limitImg = device.image2d(TextureFormat::R16,     uint32_t(GridSize), uint32_t(GridSize));
      running  = true;
      lastTick = tickCount;
      }
    }

  pending += double(tickCount > lastTick ? tickCount - lastTick : 0u) * 0.001;
  lastTick = tickCount;
  steps    = std::min(int(pending / double(StepSec)), MaxSteps);
  pending  = std::min(pending - double(steps) * double(StepSec), double(StepSec));
  }

void WaterSolver::record(Encoder<CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId) {
  if(!running || (fills.empty() && steps == 0))
    return;
  cmd.setFramebuffer({});
  cmd.setDebugMarker("WaterSolver");
  Push push;
  push.originX = x0;
  push.originZ = z0;
  push.drag    = tuning.manning * tuning.manning;
  push.guide   = 1.f - std::exp(-tuning.guide * StepSec);
  push.hold    = 1.f - std::exp(-tuning.hold * StepSec);
  push.level   = 1.f - std::exp(-tuning.level * StepSec);

  if(!fills.empty()) {
    const size_t bytes = columns.size() * sizeof(float);
    if(uploadSize[fId] < bytes) {
      if(!upload[fId].isEmpty())
        Resources::recycle(std::move(upload[fId]));
      upload[fId]     = Resources::device().ssbo(BufferHeap::Upload, Uninitialized, bytes);
      uploadSize[fId] = bytes;
      }
    upload[fId].update(columns.data(), 0, bytes);
    cmd.setBinding(0, upload[fId]);
    cmd.setBinding(1, depthImg[depthCur]);
    cmd.setBinding(2, velocityImg[velocityCur]);
    cmd.setBinding(3, bedImg);
    cmd.setBinding(4, restImg);
    cmd.setPipeline(shaders.waterSolverFill);
    for(const auto& f : fills) {
      push.originX = f.x;
      push.originZ = f.z;
      push.sizeX   = f.w;
      push.sizeZ   = f.h;
      push.offset  = f.offset;
      cmd.setPushData(push);
      cmd.dispatchThreads(size_t(f.w), size_t(f.h));
      }
    push.originX = x0;
    push.originZ = z0;
    fills.clear();
    columns.clear();
    }

  const auto nearest = Sampler::nearest();
  const auto bind = [&] {
    cmd.setBinding(0, depthImg[depthCur],       nearest);
    cmd.setBinding(1, velocityImg[velocityCur], nearest);
    cmd.setBinding(2, bedImg,                   nearest);
    cmd.setBinding(3, restImg,                  nearest);
    cmd.setPushData(push);
    };
  for(int i = 0; i < steps; ++i) {
    bind();
    cmd.setBinding(4, velocityImg[velocityCur ^ 1u]);
    cmd.setPipeline(shaders.waterSolverVelocity);
    cmd.dispatchThreads(GridSize, GridSize);
    velocityCur ^= 1u;

    bind();
    cmd.setBinding(4, limitImg);
    cmd.setPipeline(shaders.waterSolverLimit);
    cmd.dispatchThreads(GridSize, GridSize);

    bind();
    cmd.setBinding(4, limitImg, nearest);
    cmd.setBinding(5, depthImg[depthCur ^ 1u]);
    cmd.setPipeline(shaders.waterSolverDepth);
    cmd.dispatchThreads(GridSize, GridSize);
    depthCur ^= 1u;
    }
  steps = 0;
  }

float WaterSolver::share(float distanceCm) {
  const float t = std::clamp((5800.f - distanceCm) / 1600.f, 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

WaterSolver::Report WaterSolver::report() const {
  Report out;
  if(!running || !fills.empty())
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
      if(x == 0 || z == 0 || x == GridSize - 1 || z == GridSize - 1)
        out.edgeStep = std::max(out.edgeStep, std::abs(over));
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
