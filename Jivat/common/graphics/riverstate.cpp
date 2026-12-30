#include "riverstate.h"

#include "graphics/watersolver.h"
#include "physics/collisioncache.h"
#include "physics/livewater.h"
#include "utils/workers.h"

#include <Tempest/Log>

#include <algorithm>
#include <barrier>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;

namespace {

constexpr std::string_view Magic = "GOTHIC-RIVERS-1\n";
constexpr size_t IdentityAt = 24, ChecksumAt = 88, CountAt = 96, HeaderSize = 104;

constexpr int32_t N    = RiverState::TileSize;
constexpr int32_t Halo = 2;            // cells the transport of the velocity reads beyond its own
constexpr int32_t S    = N + 2 * Halo; // a row
constexpr size_t  Area = size_t(S) * size_t(S);

// As in water_solver.comp.
constexpr float Cell      = RiverState::CellCm * 0.01f;
constexpr float Dt        = WaterSolver::StepSec;
constexpr float G         = 9.81f;
constexpr float Dry       = 1e-3f;
constexpr float FlowDepth = 3.06f;
constexpr float MaxSpeed  = 0.5f * Cell / Dt;

constexpr float PeriodSec = 10.f;  // the mean is taken over one, and compared with the one before
constexpr float MinSec    = 40.f, MaxSec = 300.f;
constexpr float DriftCm   = 0.5f, SpeedDrift = 0.02f; // 99 % of the water and the mean speed have settled, of a tile or of all
constexpr float WetDepth  = 0.03f; // m, of water that counts
constexpr int   FoamSteps = 2;     // of the solver, between two of the foam
constexpr float FoamSec   = 16.f, FoamMeanSec = 8.f; // the foam forgets within 5 s

using Field = std::array<float, Area>;

size_t at(int32_t x, int32_t z) { return size_t(z + Halo) * size_t(S) + size_t(x + Halo); }

struct Work {
  int32_t x = 0, z = 0;
  std::array<Work*, 9> near = {}; // by row, itself in the middle
  Field bed, rest, hold, river;   // m; depth at rest; WaterMap::Column::hold; 1 where the map has a current
  Field springX, springZ;         // m/s, the current of springs
  Field depth[2], vx[2], vz[2], foam[2];
  Field sumDepth, sumX, sumZ, sumFoam, lastDepth;
  Field midX, midZ, addX, addZ, gives; // of a step: speed in the middle, its change by transport, what a cell may give
  int32_t x0 = 0, x1 = 0, z0 = 0, z1 = 0; // the cells that may have water now, x1 and z1 not among them
  float   lastSpeed = 0.f;
  bool    settled = false, resting = false; // its water stands still in the mean; it is not calculated any more
  };

// The loops over a row have no branches, for the compiler to take several cells at once.
#if defined(__clang__)
#define RIVER_ROW _Pragma("clang loop vectorize(assume_safety)")
#elif defined(__GNUC__)
#define RIVER_ROW _Pragma("GCC ivdep")
#else
#define RIVER_ROW __pragma(loop(ivdep))
#endif

inline float lower (float a, float b) { return a < b ? a : b; }
inline float higher(float a, float b) { return a > b ? a : b; }

// x^(4/3) for x>0. The library's pow is slow and differs from system to system.
inline float pow43(float x) {
  float r = std::bit_cast<float>(std::bit_cast<uint32_t>(x) / 3u + 709921077u); // the cube root, roughly
  r = (2.f * r + x / (r * r)) * (1.f / 3.f);
  r = (2.f * r + x / (r * r)) * (1.f / 3.f);
  return x * r;
  }

float smoothstep(float a, float b, float x) {
  const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

// Copies a field's border from the tiles around. Nothing flows beyond the last ones.
void takeHalo(Work& w, Field Work::* field) {
  auto& f = w.*field;
  for(int32_t n = 0; n < 9; ++n) {
    if(n == 4 || w.near[size_t(n)] == nullptr)
      continue;
    const auto&   from = w.near[size_t(n)]->*field;
    const int32_t dx = n % 3 - 1, dz = n / 3 - 1;
    const int32_t x0 = dx < 0 ? -Halo : dx > 0 ? N : 0, x1 = dx < 0 ? 0 : dx > 0 ? N + Halo : N;
    const int32_t z0 = dz < 0 ? -Halo : dz > 0 ? N : 0, z1 = dz < 0 ? 0 : dz > 0 ? N + Halo : N;
    for(int32_t z = z0; z < z1; ++z)
      std::copy_n(&from[at(x0 - dx * N, z - dz * N)], size_t(x1 - x0), &f[at(x0, z)]);
    }
  }

template<class F>
void takeHalo(Work& w, F Work::* field, size_t side) {
  for(int32_t n = 0; n < 9; ++n) {
    if(n == 4 || w.near[size_t(n)] == nullptr)
      continue;
    auto&         f    = (w.*field)[side];
    const auto&   from = (w.near[size_t(n)]->*field)[side];
    const int32_t dx = n % 3 - 1, dz = n / 3 - 1;
    const int32_t x0 = dx < 0 ? -Halo : dx > 0 ? N : 0, x1 = dx < 0 ? 0 : dx > 0 ? N + Halo : N;
    const int32_t z0 = dz < 0 ? -Halo : dz > 0 ? N : 0, z1 = dz < 0 ? 0 : dz > 0 ? N + Halo : N;
    for(int32_t z = z0; z < z1; ++z)
      std::copy_n(&from[at(x0 - dx * N, z - dz * N)], size_t(x1 - x0), &f[at(x0, z)]);
    }
  }

struct Rates {
  float drag = 0.f, haste = 0.f, hold = 0.f, level = 0.f, feed = 0.f;
  };

// The box a step has to look at: with water now or at rest, and the cells beside it.
void findWater(Work& w, size_t side) {
  int32_t x0 = S, x1 = -1, z0 = S, z1 = -1;
  for(int32_t z = 0; z < S; ++z) {
    const float* row = &w.depth[side][size_t(z) * size_t(S)];
    const float* rst = &w.rest[size_t(z) * size_t(S)];
    for(int32_t x = 0; x < S; ++x)
      if(row[x] > 0.f || rst[x] > Dry) {
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        z0 = std::min(z0, z); z1 = z;
        }
    }
  w.x0 = std::max(x0 - Halo - 1, 0); w.x1 = std::min(x1 - Halo + 2, N);
  w.z0 = std::max(z0 - Halo - 1, 0); w.z1 = std::min(z1 - Halo + 2, N);
  }

// The new speed through a face, from the one before with its transport. lean: the drop of the water at rest that moves
// nothing, pull: share of the way to the current, both in springs.
inline float face(float speed, float haste, float depthA, float depthB, float bedA, float bedB, float drag, float lean,
                  float current, float pull) {
  const float topA = bedA + depthA, topB = bedB + depthB;
  speed += G * Dt / Cell * (topA - topB - lean) * lower(higher(FlowDepth / higher(higher(depthA, depthB), Dry), 1.f), haste);
  const float donor = speed > 0.f ? depthA : depthB;
  const bool  shut  = (donor <= Dry) | ((depthA <= Dry) & (bedA > topB)) | ((depthB <= Dry) & (bedB > topA));
  speed /= 1.f + Dt * G * drag * (speed > 0.f ? speed : -speed) / pow43(higher(donor, 0.02f));
  speed = lower(higher(speed + (current - speed) * pull, -MaxSpeed), MaxSpeed);
  return shut ? 0.f : speed;
  }

// The halos of the speeds are those stepDepth has taken.
void stepVelocity(Work& w, size_t d, size_t v, const Rates& rates) {
  takeHalo(w, &Work::depth, d);
  findWater(w, d);
  auto &nextX = w.vx[v ^ 1u], &nextZ = w.vz[v ^ 1u];
  nextX.fill(0.f);
  nextZ.fill(0.f);
  if(w.x0 >= w.x1)
    return;
  constexpr float K = Dt / Cell;
  for(int32_t z = w.z0 - 2; z <= w.z1; ++z) {
    const float *ux = &w.vx[v][at(0, z)], *uz = &w.vz[v][at(0, z)];
    float       *mx = &w.midX[at(0, z)],  *mz = &w.midZ[at(0, z)];
    RIVER_ROW
    for(int32_t x = w.x0 - 2; x <= w.x1; ++x) {
      mx[x] = 0.5f * (ux[x] + ux[x + 1]);
      mz[x] = 0.5f * (uz[x] + uz[x + S]);
      }
    }
  // Upwind transport of the velocity in one step.
  for(int32_t z = w.z0 - 1; z < w.z1; ++z) {
    const float *mx = &w.midX[at(0, z)], *mz = &w.midZ[at(0, z)];
    float       *ax = &w.addX[at(0, z)], *az = &w.addZ[at(0, z)];
    RIVER_ROW
    for(int32_t x = w.x0 - 1; x < w.x1; ++x) {
      const float a = mx[x], aLeft = mx[x - 1], aRight = mx[x + 1], aBack = mx[x - S], aFront = mx[x + S];
      const float b = mz[x], bLeft = mz[x - 1], bRight = mz[x + 1], bBack = mz[x - S], bFront = mz[x + S];
      ax[x] = -(a * (a > 0.f ? a - aLeft : aRight - a) + b * (b > 0.f ? a - aBack : aFront - a)) * K;
      az[x] = -(a * (a > 0.f ? b - bLeft : bRight - b) + b * (b > 0.f ? b - bBack : bFront - b)) * K;
      }
    }
  for(int32_t z = w.z0; z < w.z1; ++z) {
    const float *ux = &w.vx[v][at(0, z)], *uz = &w.vz[v][at(0, z)], *ax = &w.addX[at(0, z)], *az = &w.addZ[at(0, z)];
    const float *h = &w.depth[d][at(0, z)], *bed = &w.bed[at(0, z)], *hold = &w.hold[at(0, z)], *rst = &w.rest[at(0, z)];
    const float *cx = &w.springX[at(0, z)], *cz = &w.springZ[at(0, z)];
    float       *nx = &nextX[at(0, z)], *nz = &nextZ[at(0, z)];
    RIVER_ROW
    for(int32_t x = w.x0; x < w.x1; ++x) {
      const float haste = hold[x] != 0.f ? 1.f : rates.haste;
      const float rest  = bed[x] + rst[x], left = bed[x - 1] + rst[x - 1], back = bed[x - S] + rst[x - S];
      const float leanX = (hold[x] < 0.f) & (hold[x - 1] < 0.f) ? left - rest : 0.f;
      const float leanZ = (hold[x] < 0.f) & (hold[x - S] < 0.f) ? back - rest : 0.f;
      const float pull  = hold[x] < 0.f ? rates.hold : 0.f;
      nx[x] = face(ux[x] + 0.5f * (ax[x] + ax[x - 1]), haste, h[x - 1], h[x], bed[x - 1], bed[x], rates.drag, leanX, cx[x], pull);
      nz[x] = face(uz[x] + 0.5f * (az[x] + az[x - S]), haste, h[x - S], h[x], bed[x - S], bed[x], rates.drag, leanZ, cz[x], pull);
      }
    }
  }

void stepDepth(Work& w, size_t d, size_t v, const Rates& rates) {
  takeHalo(w, &Work::vx, v);
  takeHalo(w, &Work::vz, v);
  auto& next = w.depth[d ^ 1u];
  next.fill(0.f);
  if(w.x0 >= w.x1)
    return;
  constexpr float K = Dt / Cell;
  // What a metre a second takes out of a cell, no more than its water allows.
  for(int32_t z = w.z0 - 1; z <= w.z1; ++z) {
    const float *h = &w.depth[d][at(0, z)], *ux = &w.vx[v][at(0, z)], *uz = &w.vz[v][at(0, z)];
    float       *q = &w.gives[at(0, z)];
    RIVER_ROW
    for(int32_t x = w.x0 - 1; x <= w.x1; ++x) {
      const float flows  = lower(h[x], FlowDepth);
      const float leaves = (higher(ux[x + 1], 0.f) + higher(uz[x + S], 0.f) - lower(ux[x], 0.f) - lower(uz[x], 0.f)) * flows * K;
      const float share  = h[x] / higher(leaves, 1e-12f) * 0.999f;
      q[x] = leaves > h[x] ? flows * share : flows;
      }
    }
  for(int32_t z = w.z0; z < w.z1; ++z) {
    const float *h = &w.depth[d][at(0, z)], *ux = &w.vx[v][at(0, z)], *uz = &w.vz[v][at(0, z)], *q = &w.gives[at(0, z)];
    const float *rst = &w.rest[at(0, z)], *hold = &w.hold[at(0, z)], *river = &w.river[at(0, z)];
    float       *out = &next[at(0, z)];
    RIVER_ROW
    for(int32_t x = w.x0; x < w.x1; ++x) {
      const float left = ux[x], right = ux[x + 1], back = uz[x], front = uz[x + S];
      const float here = q[x], qLeft = q[x - 1], qRight = q[x + 1], qBack = q[x - S], qFront = q[x + S];
      const float in   = left  * (left  > 0.f ? qLeft : here) + back  * (back  > 0.f ? qBack : here);
      const float away = right * (right > 0.f ? here : qRight) + front * (front > 0.f ? here : qFront);
      const float now  = higher(h[x] + K * (in - away), 0.f), rest = rst[x], held = hold[x], runsHere = river[x];
      const float feed = rates.feed * lower(higher((rest - now - 0.4f) / 0.4f, 0.f), 1.f);
      const float runs = runsHere > 0.f ? (now > rest ? rates.level : feed) : 0.f;
      const float pull = held != 0.f ? (held > 0.f ? held : -held) * rates.hold : runs;
      out[x] = now + (rest - now) * pull;
      }
    }
  }

// A function of its own: MSVC takes no loop pragma inside a lambda.
void addToMean(Work& w, size_t d, size_t v, float share) {
  const float *h = w.depth[d].data(), *ux = w.vx[v].data(), *uz = w.vz[v].data();
  float       *sh = w.sumDepth.data(), *sx = w.sumX.data(), *sz = w.sumZ.data();
  RIVER_ROW
  for(size_t c = 0; c < Area; ++c) {
    sh[c] += h[c] * share;
    sx[c] += ux[c] * share;
    sz[c] += uz[c] * share;
    }
  }

// 0..1 of a place and a time.
float hash(uint32_t x, uint32_t y, uint32_t z) {
  x = x * 1664525u + 1013904223u; y = y * 1664525u + 1013904223u; z = z * 1664525u + 1013904223u;
  x += y * z; y += z * x; z += x * y;
  x ^= x >> 16u; y ^= y >> 16u; z ^= z >> 16u;
  x += y * z;
  return float(x & 0xffffffu) / 16777216.f;
  }

// Where a stream boils up now, as in water_foam.comp.
float boils(int32_t cellX, int32_t cellZ, uint32_t step) {
  constexpr float    Cells = 6.f;
  constexpr uint32_t Steps = 72u;
  const float   x = (float(cellX) + 0.5f) / Cells, z = (float(cellZ) + 0.5f) / Cells;
  const int32_t ix = int32_t(std::floor(x)), iz = int32_t(std::floor(z));
  const auto    fade = [](float f) { return f * f * (3.f - 2.f * f); };
  const float   fx = fade(x - float(ix)), fz = fade(z - float(iz)), ft = fade(float(step % Steps) / float(Steps));
  float k[2];
  for(uint32_t n = 0; n < 2u; ++n) {
    const uint32_t t = step / Steps + n;
    const auto     h = [&](int32_t a, int32_t b) { return hash(uint32_t(ix + a), uint32_t(iz + b), t); };
    k[n] = std::lerp(std::lerp(h(0, 0), h(1, 0), fx), std::lerp(h(0, 1), h(1, 1), fx), fz);
    }
  return smoothstep(0.55f, 0.8f, std::lerp(k[0], k[1], ft));
  }

// The births and the fading of water_foam.comp, but for the wind's waves, the falls and the spray. Constants are its own.
// The halos of the water are taken.
void stepFoam(Work& w, size_t d, size_t v, size_t f, uint32_t step, float seconds) {
  takeHalo(w, &Work::foam, f);
  const auto &depth = w.depth[d], &ux = w.vx[v], &uz = w.vz[v], &foam = w.foam[f];
  auto       &next  = w.foam[f ^ 1u];
  const auto centre = [&](size_t i) { return std::pair(0.5f * (ux[i] + ux[i + 1]), 0.5f * (uz[i] + uz[i + size_t(S)])); };
  // Bilinear; the way back of one step stays within a cell of the tile's border.
  const auto sample = [&](float x, float z, auto&& of) {
    x = std::clamp(x - 0.5f, -1.f, float(N) - 0.001f);
    z = std::clamp(z - 0.5f, -1.f, float(N) - 0.001f);
    const int32_t ix = int32_t(std::floor(x)), iz = int32_t(std::floor(z));
    const float   fx = x - float(ix), fz = z - float(iz);
    const size_t  i  = at(ix, iz);
    return std::lerp(std::lerp(of(i), of(i + 1), fx), std::lerp(of(i + size_t(S)), of(i + size_t(S) + 1), fx), fz);
    };
  const auto speedOf = [&](size_t i) {
    const auto [a, b] = centre(i);
    return std::sqrt(a * a + b * b);
    };
  next.fill(0.f);
  for(int32_t z = w.z0; z < w.z1; ++z) {
    for(int32_t x = w.x0; x < w.x1; ++x) {
      const size_t i = at(x, z);
      if(depth[i] <= Dry)
        continue;
      const auto  [a, b] = centre(i);
      const float speed  = std::sqrt(a * a + b * b), px = float(x) + 0.5f, pz = float(z) + 0.5f;
      float born = 0.f;
      if(speed > 0.1f && depth[i] > 0.02f) {
        const float  bx = px - a / speed, bz = pz - b / speed;
        const size_t j  = at(int32_t(std::floor(bx)), int32_t(std::floor(bz)));
        if(depth[j] > Dry) {
          const float before = sample(bx, bz, speedOf);
          const float lean   = w.hold[i] < 0.f && w.hold[j] < 0.f ? w.bed[j] + w.rest[j] - w.bed[i] - w.rest[i] : 0.f;
          const float loss   = speed * std::max(w.bed[j] + depth[j] - w.bed[i] - depth[i] - lean + (before * before - speed * speed) / 19.62f, 0.f) / Cell;
          born = 2.6f * smoothstep(0.04f, 0.26f, loss);
          }
        }
      if(speed > 0.6f && depth[i] > 0.02f && w.hold[i] >= 0.f) {
        const auto beside = [&](float sx, float sz) {
          const size_t j = at(int32_t(std::floor(sx)), int32_t(std::floor(sz)));
          return depth[j] > 0.02f ? speedOf(j) : speed;
          };
        const float rub = std::abs(beside(px - b / speed, pz + a / speed) - beside(px + b / speed, pz - a / speed)) / (2.f * Cell);
        born += 0.7f * smoothstep(0.6f, 2.4f, rub) * smoothstep(0.7f, 1.8f, speed);
        born += 0.6f * smoothstep(0.6f, 1.7f, speed) * boils(w.x * N + x, w.z * N + z, step);
        }
      float k = sample(px - a * (seconds / Cell), pz - b * (seconds / Cell), [&](size_t j) { return foam[j]; });
      k *= std::exp(-seconds / std::lerp(5.f, 2.6f, smoothstep(0.2f, 1.5f, speed)));
      next[i] = 1.f - (1.f - k) * std::exp(-born * seconds);
      }
    }
  }

// Threads of its own: the pool belongs to the frame, and this goes on for many of them.
class Crew final {
  public:
    explicit Crew(uint32_t count) : meet(std::ptrdiff_t(count) + 1) {
      for(uint32_t i = 0; i < count; ++i)
        threads.emplace_back([this] {
          Workers::setThreadName("River state");
          for(;;) {
            meet.arrive_and_wait();
            if(task == nullptr)
              return;
            work();
            meet.arrive_and_wait();
            }
          });
      }
    ~Crew() {
      task = nullptr;
      meet.arrive_and_wait();
      for(auto& t : threads)
        t.join();
      }
    // task(i) for every i below count. It must not throw.
    void run(size_t count, const std::function<void(size_t)>& f) {
      task = &f;
      last = count;
      next.store(0, std::memory_order_relaxed);
      meet.arrive_and_wait();
      work();
      meet.arrive_and_wait();
      }

  private:
    void work() {
      for(size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < last;)
        (*task)(i);
      }

    std::barrier<>                     meet;
    std::vector<std::thread>           threads;
    const std::function<void(size_t)>* task = nullptr;
    size_t                             last = 0;
    std::atomic<size_t>                next = 0;
  };

} // namespace

std::shared_ptr<const RiverState> RiverState::solve(const WaterMap& map, uint32_t threads, const std::atomic_bool& stop) {
  const auto started = std::chrono::steady_clock::now();
  // The river's own tiles, then the ones around them.
  std::set<std::pair<int32_t,int32_t>> keys; // z, x
  for(const auto& [x, z] : map.flowing(float(N) * CellCm))
    for(int32_t dz = -1; dz <= 1; ++dz)
      for(int32_t dx = -1; dx <= 1; ++dx)
        keys.emplace(z + dz, x + dx);
  auto  out = std::make_shared<RiverState>();
  auto& info = out->info;
  if(keys.empty())
    return out;

  std::vector<std::unique_ptr<Work>>            work;
  std::map<std::pair<int32_t,int32_t>, Work*>   byKey;
  for(const auto& [z, x] : keys) {
    auto w = std::make_unique<Work>();
    w->x = x;
    w->z = z;
    w->bed.fill(WaterMap::Wall);
    for(auto* f : {&w->rest, &w->hold, &w->river, &w->springX, &w->springZ, &w->depth[0], &w->depth[1], &w->vx[0], &w->vx[1], &w->vz[0], &w->vz[1],
                   &w->foam[0], &w->foam[1], &w->sumDepth, &w->sumX, &w->sumZ, &w->sumFoam, &w->lastDepth,
                   &w->midX, &w->midZ, &w->addX, &w->addZ, &w->gives})
      f->fill(0.f);
    byKey.emplace(std::pair(z, x), w.get());
    work.push_back(std::move(w));
    }
  Crew crew(threads > 1u ? threads - 1u : 0u);
  const auto each = [&](const auto& f) { crew.run(work.size(), [&](size_t i) { f(*work[i]); }); };
  each([&](Work& w) {
    for(int32_t n = 0; n < 9; ++n)
      if(const auto it = byKey.find({w.z + n / 3 - 1, w.x + n % 3 - 1}); it != byKey.end())
        w.near[size_t(n)] = it->second;
    std::vector<WaterMap::Column> columns(size_t(N) * size_t(N));
    map.columns(w.x * N, w.z * N, N, N, CellCm, columns.data());
    for(int32_t z = 0; z < N; ++z)
      for(int32_t x = 0; x < N; ++x) {
        const auto&  c = columns[size_t(z) * size_t(N) + size_t(x)];
        const size_t i = at(x, z);
        w.bed[i]   = c.bed;
        w.rest[i]  = w.depth[0][i] = c.depth;
        w.hold[i]  = c.hold;
        w.river[i] = c.hold == 0.f && c.currentX * c.currentX + c.currentZ * c.currentZ > 0.0025f ? 1.f : 0.f;
        w.vx[0][i] = c.currentX;
        w.vz[0][i] = c.currentZ;
        if(c.hold < 0.f) {
          w.springX[i] = c.currentX;
          w.springZ[i] = c.currentZ;
          }
        }
    });
  each([](Work& w) {
    takeHalo(w, &Work::bed);
    takeHalo(w, &Work::rest);
    takeHalo(w, &Work::hold);
    takeHalo(w, &Work::vx, 0);
    takeHalo(w, &Work::vz, 0);
    });

  const WaterSolver::Tuning tuning;
  Rates rates;
  rates.drag  = tuning.manning * tuning.manning;
  rates.haste = tuning.haste;
  rates.hold  = 1.f - std::exp(-tuning.hold * Dt);
  rates.level = 1.f - std::exp(-tuning.level * Dt);
  rates.feed  = 1.f - std::exp(-tuning.feed * Dt);

  info.solved = work.size();
  const uint32_t period = uint32_t(std::lround(PeriodSec / Dt));
  uint32_t step = 0;
  size_t   d = 0, v = 0;
  float    before = 0.f;
  std::vector<Work*> runs;
  for(auto& w : work)
    runs.push_back(w.get());
  const auto eachRunning = [&](const auto& f) { crew.run(runs.size(), [&](size_t i) { f(*runs[i]); }); };
  while(!runs.empty()) {
    eachRunning([](Work& w) {
      w.sumDepth.fill(0.f);
      w.sumX.fill(0.f);
      w.sumZ.fill(0.f);
      });
    for(uint32_t i = 0; i < period; ++i) {
      if(stop.load(std::memory_order_relaxed))
        return nullptr;
      eachRunning([&](Work& w) { stepVelocity(w, d, v, rates); });
      v ^= 1u;
      eachRunning([&](Work& w) { stepDepth(w, d, v, rates); });
      d ^= 1u;
      if(++step % 2u != 0u)
        continue;
      eachRunning([&](Work& w) { addToMean(w, d, v, 2.f / float(period)); });
      }
    info.seconds = float(step) * Dt;
    eachRunning([](Work& w) {
      uint32_t wet = 0, moved = 0;
      float    speed = 0.f;
      for(int32_t z = 0; z < N; ++z)
        for(int32_t x = 0; x < N; ++x) {
          const size_t i = at(x, z);
          if(w.sumDepth[i] <= WetDepth && w.lastDepth[i] <= WetDepth)
            continue;
          ++wet;
          moved += std::abs(w.sumDepth[i] - w.lastDepth[i]) * 100.f > DriftCm ? 1u : 0u;
          speed += std::hypot(w.sumX[i], w.sumZ[i]);
          }
      speed /= float(std::max(wet, 1u));
      w.settled   = moved * 100u <= wet && std::abs(speed - w.lastSpeed) <= std::max(speed * SpeedDrift, 0.005f);
      w.lastSpeed = speed;
      });
    std::vector<float> change, speeds;
    for(auto& w : work)
      for(int32_t z = 0; z < N; ++z)
        for(int32_t x = 0; x < N; ++x) {
          const size_t i = at(x, z);
          if(w->river[i] <= 0.f)
            continue;
          change.push_back(w->resting ? 0.f : std::abs(w->sumDepth[i] - w->lastDepth[i]) * 100.f);
          if(w->sumDepth[i] > WetDepth)
            speeds.push_back(std::hypot(w->sumX[i], w->sumZ[i]));
          }
    eachRunning([](Work& w) { w.lastDepth = w.sumDepth; });
    const auto part = [](std::vector<float>& all, double share) {
      if(all.empty())
        return 0.f;
      const auto n = std::ptrdiff_t(double(all.size() - 1u) * share);
      std::nth_element(all.begin(), all.begin() + n, all.end());
      return all[size_t(n)];
      };
    info.drift      = part(change, 0.99);
    info.speed      = part(speeds, 0.5);
    info.speedDrift = info.speed > 0.f ? std::abs(info.speed - before) / info.speed : 0.f;
    before          = info.speed;
    Tempest::Log::d("[river-state] ", info.seconds, " s: ", runs.size(), " tiles, level p99 ", info.drift, " cm, median ", part(change, 0.5),
                    " cm, speed ", info.speed, " m/s, p90 ", part(speeds, 0.9), " m/s");
    // A backwater goes on filling for minutes when all else has long settled.
    if(info.seconds >= MaxSec || (info.seconds >= MinSec && info.drift < DriftCm && info.speedDrift < SpeedDrift))
      break;
    if(info.seconds < MinSec)
      continue;
    // A tile rests once it and those around it have settled, and wakes when one of them moves again.
    runs.clear();
    for(auto& w : work) {
      const bool rests = std::all_of(w->near.begin(), w->near.end(), [](const Work* n) { return n == nullptr || n->settled; });
      if(rests && !w->resting) { // both sides of the step, the ones around go on reading them
        w->depth[d ^ 1u] = w->depth[d];
        w->vx[v ^ 1u]    = w->vx[v];
        w->vz[v ^ 1u]    = w->vz[v];
        }
      w->resting = rests;
      if(!rests)
        runs.push_back(w.get());
      }
    }

  // The foam of the mean flow.
  each([](Work& w) {
    w.depth[0] = w.sumDepth;
    w.vx[0]    = w.sumX;
    w.vz[0]    = w.sumZ;
    });
  each([](Work& w) {
    takeHalo(w, &Work::depth, 0);
    takeHalo(w, &Work::vx, 0);
    takeHalo(w, &Work::vz, 0);
    findWater(w, 0);
    });
  const uint32_t foamSteps = uint32_t(std::lround(FoamSec / Dt)) / uint32_t(FoamSteps);
  const uint32_t foamMean  = uint32_t(std::lround(FoamMeanSec / Dt)) / uint32_t(FoamSteps);
  for(uint32_t i = 0; i < foamSteps; ++i) {
    if(stop.load(std::memory_order_relaxed))
      return nullptr;
    each([&](Work& w) { stepFoam(w, 0, 0, i & 1u, i * uint32_t(FoamSteps), float(FoamSteps) * Dt); });
    if(i >= foamSteps - foamMean)
      each([&](Work& w) {
        for(size_t c = 0; c < Area; ++c)
          w.sumFoam[c] += w.foam[(i & 1u) ^ 1u][c] / float(foamMean);
        });
    }

  // Tiles whose water stands as the map has it say nothing new.
  for(const auto& w : work) {
    bool  moves = false;
    float low = 1e9f;
    for(int32_t z = 0; z < N; ++z)
      for(int32_t x = 0; x < N; ++x) {
        const size_t i = at(x, z);
        if(w->bed[i] < WaterMap::Wall)
          low = std::min(low, w->bed[i]);
        moves = moves || std::abs(w->sumDepth[i] - w->rest[i]) > 0.01f || std::hypot(w->sumX[i], w->sumZ[i]) > 0.02f;
        }
    if(!moves)
      continue;
    Tile t;
    t.x    = w->x;
    t.z    = w->z;
    t.base = std::floor(low * 100.f) + 8000.f; // the deepest ground lies at the bottom of what a level can hold
    for(int32_t z = 0; z < N; ++z)
      for(int32_t x = 0; x < N; ++x) {
        const size_t i = at(x, z);
        auto&        c = t.cells[size_t(z) * size_t(N) + size_t(x)];
        const auto   whole = [](float value, float limit) { return std::lround(std::clamp(value, -limit, limit)); };
        c.depth  = w->sumDepth[i] > Dry ? uint16_t(whole(w->sumDepth[i] * 1000.f, 65535.f)) : uint16_t(0);
        c.level  = int16_t(whole(((w->bed[i] + w->sumDepth[i]) * 100.f - t.base) / LevelCm, 32767.f));
        c.speedX = int16_t(whole(w->sumX[i] * 1000.f, 32767.f));
        c.speedZ = int16_t(whole(w->sumZ[i] * 1000.f, 32767.f));
        c.foam   = uint16_t(whole(w->sumFoam[i] * 65535.f, 65535.f));
        if(w->rest[i] > Dry)
          c.over = int16_t(whole((w->sumDepth[i] - w->rest[i]) * 100.f / LevelCm, 32767.f));
        }
    out->all.push_back(t);
    }
  info.tiles = out->all.size();
  info.ms    = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now() - started).count();
  return out;
  }

const RiverState::Tile* RiverState::tile(int32_t cellX, int32_t cellZ) const {
  const auto down = [](int32_t a) { return a >= 0 ? a / N : -((N - 1 - a) / N); };
  const auto key  = std::pair(down(cellZ), down(cellX));
  const auto it   = std::lower_bound(all.begin(), all.end(), key, [](const Tile& t, const auto& k) { return std::pair(t.z, t.x) < k; });
  return it != all.end() && it->z == key.first && it->x == key.second ? &*it : nullptr;
  }

const RiverState::Cell* RiverState::cell(int32_t cellX, int32_t cellZ) const {
  const auto* t = tile(cellX, cellZ);
  return t != nullptr ? &t->cells[size_t(cellZ - t->z * N) * size_t(N) + size_t(cellX - t->x * N)] : nullptr;
  }

bool RiverState::water(int32_t cellX, int32_t cellZ, Water& out) const {
  const auto* here = cell(cellX, cellZ);
  if(here == nullptr)
    return false;
  if(here->over == NoMap) {
    out = {2.f * LiveWater::NoWater};
    return true;
    }
  const auto*   right = cell(cellX + 1, cellZ);
  const auto*   front = cell(cellX, cellZ + 1);
  const int32_t vx = right != nullptr ? right->speedX : 0, vz = front != nullptr ? front->speedZ : 0;
  out.over   = float(here->over) * LevelCm;
  out.rest   = tile(cellX, cellZ)->base + float(here->level) * LevelCm - out.over;
  out.speedX = float(here->speedX + vx) * 0.0005f;
  out.speedZ = float(here->speedZ + vz) * 0.0005f;
  return true;
  }

std::shared_ptr<const RiverState> RiverState::read(const WaterMap::Cache& cache) {
  const auto file = WaterMap::cachePath(cache, ".rivers");
  std::error_code error;
  if(file.empty() || !fs::is_regular_file(file, error))
    return nullptr;
  try {
    const auto fail = [](const char* reason) { throw std::runtime_error(reason); };
    std::vector<uint8_t> bytes(size_t(fs::file_size(file)));
    std::ifstream in(file, std::ios::binary);
    if(bytes.size() < HeaderSize || !in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
      fail("truncated");
    if(std::memcmp(bytes.data(), Magic.data(), Magic.size()) != 0)
      fail("another format");
    const auto id = WaterMap::identity(cache, Version);
    if(std::memcmp(bytes.data() + IdentityAt, id.data(), 64) != 0)
      fail("another key");
    uint64_t checksum = 0, count = 0;
    std::memcpy(&checksum, bytes.data() + ChecksumAt, 8);
    std::memcpy(&count, bytes.data() + CountAt, 8);
    if(count > bytes.size() / sizeof(Tile) || HeaderSize + count * sizeof(Tile) != bytes.size())
      fail("damaged sizes");
    if(CollisionCache::checksum(bytes.data() + HeaderSize, bytes.size() - HeaderSize) != checksum)
      fail("checksum mismatch");
    auto out = std::make_shared<RiverState>();
    out->all.resize(size_t(count));
    if(count > 0)
      std::memcpy(out->all.data(), bytes.data() + HeaderSize, bytes.size() - HeaderSize);
    if(!std::is_sorted(out->all.begin(), out->all.end(), [](const Tile& a, const Tile& b) { return std::pair(a.z, a.x) < std::pair(b.z, b.x); }))
      fail("tiles out of order");
    out->info.tiles    = out->all.size();
    out->info.cacheHit = true;
    return out;
    }
  catch(const std::exception& e) {
    Tempest::Log::i("[river-state] ", file.filename().string(), ": ", e.what(), "; calculating anew");
    }
  return nullptr;
  }

void RiverState::save(const WaterMap::Cache& cache) const {
  const auto file = WaterMap::cachePath(cache, ".rivers");
  if(file.empty())
    return;
  fs::path temporary = file;
  temporary += ".tmp-" + std::to_string(std::random_device{}());
  try {
    std::array<uint8_t, HeaderSize> header = {};
    const auto     id       = WaterMap::identity(cache, Version);
    const uint64_t count    = all.size();
    const uint64_t checksum = CollisionCache::checksum(all.data(), all.size() * sizeof(Tile));
    std::memcpy(header.data(), Magic.data(), Magic.size());
    std::memcpy(header.data() + IdentityAt, id.data(), 64);
    std::memcpy(header.data() + ChecksumAt, &checksum, 8);
    std::memcpy(header.data() + CountAt, &count, 8);
    fs::create_directories(file.parent_path());
    {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(header.data()), std::streamsize(header.size()));
    out.write(reinterpret_cast<const char*>(all.data()), std::streamsize(all.size() * sizeof(Tile)));
    out.close();
    if(!out)
      throw std::runtime_error("cannot write the file");
    }
    fs::rename(temporary, file);
    }
  catch(const std::exception& e) {
    std::error_code ignored;
    fs::remove(temporary, ignored);
    Tempest::Log::e("[river-state] cache write failed: ", e.what());
    }
  }

RiverStateLoad::RiverStateLoad(std::shared_ptr<const WaterMap> map, const WaterMap::Cache& cache, bool wait) {
  state = RiverState::read(cache);
  if(state != nullptr) {
    ready.store(state.get(), std::memory_order_release);
    Tempest::Log::i("[river-state] cache: ", state->stats().tiles, " tiles");
    return;
    }
  const uint32_t all = Workers::serialExecution() ? 1u : uint32_t(Workers::maxThreads());
  if(wait)
    calculate(*map, cache, all);
  else
    thread = std::thread([this, map = std::move(map), cache, all] {
      Workers::setThreadName("River state");
      calculate(*map, cache, std::clamp(all / 4u, 1u, 4u));
      });
  }

void RiverStateLoad::calculate(const WaterMap& map, const WaterMap::Cache& cache, uint32_t threads) {
  try {
    state = RiverState::solve(map, threads, stop);
    if(state == nullptr)
      return;
    const auto& s = state->stats();
    Tempest::Log::i("[river-state] calculated: ", s.tiles, " tiles of ", s.solved, ", ", s.seconds, " s of water in ", int(s.ms),
                    " ms on ", threads, " threads; level still moves ", s.drift, " cm, speed ", s.speed, " m/s by ", s.speedDrift);
    state->save(cache);
    ready.store(state.get(), std::memory_order_release);
    }
  catch(const std::exception& e) {
    Tempest::Log::e("[river-state] ", e.what());
    }
  }

RiverStateLoad::~RiverStateLoad() {
  stop.store(true, std::memory_order_relaxed);
  if(thread.joinable())
    thread.join();
  }
