// The shallow water solver (graphics/watersolver.h) on a real GPU, over a water map built from synthetic basins:
//   - a lake at rest stays at rest without the pull to the map's level
//   - closed basins, one of them 22 m deep, slosh for ten minutes: no water is lost, no depth is negative or not finite
//   - a window that flies along a river, and one that jumps, show neither a step on the rim nor a leap of the level
//   - a fast river carries foam, more of it behind a rock; it does not notice the window; still water has none
//   - the ground remembers how high the water was and for how long it has been gone
//   - what goes over the edge of a fall leaves the water, and comes back where the fall lands
//   - nothing runs away from water
//   - with the state of the rivers (graphics/riverstate.h) a window starts as fast and as foamy as it goes on
//
//   gothic-water-solver-gpu-test

#include "platform_services.h"

#include "asset/worldmesh.h"
#include "graphics/farriver.h"
#include "graphics/riverstate.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/watermap.h"
#include "graphics/watersolver.h"
#include "physics/livewater.h"
#include "resources.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Pixmap>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

namespace {

size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

struct Fixture {
  std::filesystem::path root;

  Fixture() {
    std::string pattern = (std::filesystem::temp_directory_path() / "gothic-water-solver-XXXXXX").string();
    if(mkdtemp(pattern.data()) == nullptr)
      throw std::runtime_error("mkdtemp failed");
    root = pattern;
    for(const char* sub : {"game/Data", "game/System", "base", "base-cache", "base-store", "content", "textures"})
      std::filesystem::create_directories(root / sub);
    for(const char* name : {"GOTHIC_DIR", "JIVAT_BASE_FINGERPRINT", "JIVAT_VIDEOS_FINGERPRINT", "JIVAT_CENSUS"})
      unsetenv(name);
    const std::array<std::pair<const char*, const char*>, 5> places = {{
      {"JIVAT_BASE", "base"}, {"JIVAT_BASE_CACHE", "base-cache"}, {"JIVAT_BASE_STORE", "base-store"},
      {"JIVAT_CONTENT", "content"}, {"JIVAT_TEXTURES", "textures"}}};
    for(const auto& [name, sub] : places)
      setenv(name, (root / sub).c_str(), 1);
    }

  ~Fixture() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
    }
  };

// Metres.
using Height = std::function<float(float, float)>;

struct Ground {
  std::array<asset::WorldMesh, 2> mesh;

  Ground() {
    for(auto& m : mesh)
      m.materials.resize(2);
    for(auto& m : mesh) {
      m.materials[0].group = asset::MaterialGroup::WATER;
      m.materials[0].name  = "NW_MISC_SWAMPWATER_SEA_01";
      m.materials[1].group = asset::MaterialGroup::STONE;
      }
    }

  void add(float x0, float x1, float z0, float z1, float step, const Height& height, bool water) {
    auto& m = mesh[water ? 0 : 1];
    const auto nx = uint32_t(std::lround((x1 - x0) / step)), nz = uint32_t(std::lround((z1 - z0) / step));
    const auto first = uint32_t(m.vertices.size());
    for(uint32_t z = 0; z <= nz; ++z)
      for(uint32_t x = 0; x <= nx; ++x) {
        const float px = x0 + float(x) * step, pz = z0 + float(z) * step;
        m.vertices.push_back({px * 100.f, height(px, pz) * 100.f, pz * 100.f});
        }
    for(uint32_t z = 0; z < nz; ++z)
      for(uint32_t x = 0; x < nx; ++x) {
        const uint32_t a = first + z * (nx + 1u) + x, b = a + 1u, c = b + nx + 1u, d = a + nx + 1u;
        for(uint32_t i : {a, b, c, a, c, d})
          m.polygons.vertex_indices.push_back(i);
        m.polygons.material_indices.insert(m.polygons.material_indices.end(), 2, water ? 0u : 1u);
        }
    }

  std::shared_ptr<const WaterMap> bake() const {
    std::array<WaterMap::Cell, 2> cells;
    cells[0].add(mesh[0]);
    cells[1].add(mesh[1]);
    return WaterMap::build(cells);
    }
  };

// A square bowl with uneven ground: depth in the middle, banks 3 m over the water.
Height bowl(float cx, float cz, float half, float level, float depth) {
  return [=](float x, float z) {
    const float r = std::max(std::abs(x - cx), std::abs(z - cz)) / half;
    const float bumps = 0.25f * std::sin(x * 0.9f) * std::cos(z * 0.7f);
    return level + (r < 0.6f ? -depth + bumps : -depth + bumps + (r - 0.6f) / 0.4f * (depth + 3.f));
    };
  }

struct Bench {
  Tempest::Device&                device;
  const Shaders&                  shaders;
  WaterSolver&                    solver;
  std::shared_ptr<const WaterMap> map;
  uint32_t                        frame = 0;
  const Tempest::StorageBuffer&   scene;       // zeros: a frustum that holds everything
  double                          time = 1000; // ms

  void draw(float x, float z) {
    const auto fId = uint8_t(frame++ % Resources::MaxFramesInFlight);
    Resources::resetRecycled(fId);
    solver.update(Tempest::Vec3(x * 100.f, 0.f, z * 100.f), uint64_t(time), true);
    Tempest::CommandBuffer cmd;
    {
      auto enc = cmd.startEncoding(device);
      solver.record(enc, shaders, fId, scene);
    }
    device.submit(cmd).wait();
    }
  // One frame, after as many without time as the map's cells there need to arrive.
  void run(float x, float z, double ms) {
    do
      draw(x, z);
      while(!solver.settled());
    time += ms;
    draw(x, z);
    }
  void stay(float x, float z, double seconds) {
    for(double left = seconds * 1000; left > 0; left -= 50)
      run(x, z, 50);
    }

  // The drawn surface: on the water where there is any, the map's at the rim, and some way under the banks.
  void surface(float x, float z) const {
    constexpr int32_t n = WaterSolver::GridSize;
    constexpr size_t  N = size_t(n) * size_t(n);
    const auto level = levels(x, z);
    const auto image = device.readPixels(solver.surface());
    std::vector<std::array<float,4>> cells(N);
    std::memcpy(cells.data(), image.data(), N * sizeof(cells[0]));
    size_t wet = 0, bare = 0;
    float  off = 0.f, rim = 0.f;
    for(int32_t iz = WaterSolver::EdgeCells; iz < n - WaterSolver::EdgeCells; ++iz)
      for(int32_t ix = WaterSolver::EdgeCells; ix < n - WaterSolver::EdgeCells; ++ix) {
        const int32_t wx = solver.originX() + ix, wz = solver.originZ() + iz;
        const auto    at = [&](int32_t dx, int32_t dz) { return size_t((wz + dz) & (n - 1)) * size_t(n) + size_t((wx + dx) & (n - 1)); };
        const auto&   c  = cells[at(0, 0)];
        if(std::isnan(level[at(0, 0)]))
          continue;
        ++wet;
        off = std::max(off, std::abs(c[0] * 0.01f - level[at(0, 0)]));
        for(const auto& [dx, dz] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)})
          bare += cells[at(dx, dz)][0] < -1e5f || cells[at(dx, dz)][1] < -1e5f ? 1u : 0u;
        if(ix == WaterSolver::EdgeCells || ix == n - WaterSolver::EdgeCells - 1)
          rim = std::max(rim, std::abs(c[0] - c[1]) * 0.01f);
        }
    std::printf("surface over %zu cells: %.4f m off the water, %.4f m off the map at the rim, %zu bare edges\n", wet, double(off), double(rim), bare);
    require(wet > 1000 && off < 0.02f, "the surface lies on the water");
    require(rim < 0.002f, "at its rim it meets the map");
    require(bare == 0, "it reaches under the banks");
    }

  // Visible level by world cell: the solver near the camera, the map towards the rim, a hole where the cell is dry.
  std::vector<float> levels(float x, float z) const {
    constexpr int32_t n = WaterSolver::GridSize;
    constexpr size_t  N = size_t(n) * size_t(n);
    const auto d = device.readPixels(solver.depth()), b = device.readPixels(solver.bed());
    std::vector<float> depth(N), bed(N), out(N);
    std::memcpy(depth.data(), d.data(), N * sizeof(float));
    std::memcpy(bed.data(),   b.data(), N * sizeof(float));
    std::vector<WaterMap::Column> rest(N);
    map->columns(solver.originX(), solver.originZ(), n, n, WaterSolver::CellCm, rest.data());
    for(int32_t iz = 0; iz < n; ++iz)
      for(int32_t ix = 0; ix < n; ++ix) {
        const int32_t wx = solver.originX() + ix, wz = solver.originZ() + iz;
        const size_t  i  = size_t(wz & (n - 1)) * size_t(n) + size_t(wx & (n - 1));
        const auto&   r  = rest[size_t(iz) * size_t(n) + size_t(ix)];
        const float   share = WaterSolver::share(std::max(std::abs((float(wx) + 0.5f) * WaterSolver::CellCm - x * 100.f),
                                                          std::abs((float(wz) + 0.5f) * WaterSolver::CellCm - z * 100.f)));
        out[i] = depth[i] > 0.05f && r.depth > 0.05f ? bed[i] + r.depth + (depth[i] - r.depth) * share : std::nanf("");
        }
    return out;
    }

  std::vector<float> foam() const {
    const auto image = device.readPixels(solver.foam());
    std::vector<float> out(size_t(WaterSolver::GridSize) * size_t(WaterSolver::GridSize));
    std::memcpy(out.data(), image.data(), out.size() * sizeof(float));
    return out;
    }
  static size_t at(float x, float z) {
    constexpr int32_t mask = WaterSolver::GridSize - 1;
    return size_t(int32_t(std::floor(z * 4.f)) & mask) * size_t(WaterSolver::GridSize) + size_t(int32_t(std::floor(x * 4.f)) & mask);
    }
  static float mean(const std::vector<float>& cells, float x0, float x1, float z0, float z1) {
    float  sum = 0.f;
    size_t n   = 0;
    for(float z = z0; z < z1; z += 0.25f)
      for(float x = x0; x < x1; x += 0.25f, ++n)
        sum += cells[at(x, z)];
    return sum / float(n);
    }

  // Largest change of the level between two states of the cells both windows hold.
  static float leap(const std::vector<float>& a, int32_t ax, int32_t az, const std::vector<float>& b, int32_t bx, int32_t bz) {
    constexpr int32_t n = WaterSolver::GridSize;
    float out = 0.f;
    for(int32_t z = std::max(az, bz); z < std::min(az, bz) + n; ++z)
      for(int32_t x = std::max(ax, bx); x < std::min(ax, bx) + n; ++x) {
        const size_t i = size_t(z & (n - 1)) * size_t(n) + size_t(x & (n - 1));
        if(!std::isnan(a[i]) && !std::isnan(b[i]))
          out = std::max(out, std::abs(a[i] - b[i]));
        }
    return out;
    }
  };

void print(const char* name, const WaterSolver::Report& r) {
  std::printf("%-14s wet %zu, volume %.3f m3, lowest %.2g m, fastest %.3f m/s, rim %.4f m, river %.3f/%.3f/%.3f m over the map, "
              "%.2f/%.2f m/s, not finite %zu, spilled %zu, dried %zu\n",
              name, r.wet, r.volume, double(r.lowest), double(r.fastest), double(r.edgeStep), double(r.river[0]), double(r.river[1]),
              double(r.river[2]), double(r.riverSpeed[0]), double(r.riverSpeed[1]), r.notFinite, r.spilled, r.dried);
  }

void sound(const WaterSolver::Report& r, const char* name) {
  require(r.wet > 1000, std::string(name) + ": the window has water");
  require(r.notFinite == 0, std::string(name) + ": every cell is finite");
  require(r.lowest >= 0.f, std::string(name) + ": no negative depth");
  }

// Bodies in the lake at (30,30), 10 m high, and what the physics hears of the water.
void testLive(Bench& bench) {
  auto&      solver = bench.solver;
  const auto live   = std::make_shared<LiveWater>();
  solver.setLive(live);
  const auto frame = [&](std::vector<LiveWater::Body> bodies, double ms) {
    for(float x:{30.f, 33.f})
      live->ask(x*100.f, 3000.f);
    live->advance({3000.f, 0, 3000.f}, uint64_t(bench.time), std::move(bodies));
    bench.run(30.f, 30.f, ms);
    };
  const auto level = [&](float x) {
    const auto s = live->at(x*100.f, 3000.f);
    require(s && s->covers(1000.f), "the physics knows the lake's level");
    return s->calm+s->wave;
    };
  bench.run(30.f, 30.f, 0);
  for(int i=0; i<30; ++i)
    frame({}, 1000.0/60);
  require(std::abs(level(33.f))<0.05f, "still water stands where the map has it");
  const auto still = solver.report();

  // A swimmer in a cave pool 5 m under the lake.
  for(int i=0; i<60; ++i)
    frame({LiveWater::body({3000.f, 400.f, 3000.f}, 500.f, 38.f, 0.08f, {1.5f, 0, 0}, LiveWater::SwimDrag)}, 1000.0/60);
  require(std::abs(level(33.f))<0.05f && live->at(3000.f, 3000.f)->speed.length()<0.01f &&
          std::abs(solver.report().volume-still.volume)<0.001, "who swims in the water below leaves the lake alone");

  // A barrel of 100 litres falls in 3 m away and floats.
  const std::vector<LiveWater::Body> barrel{LiveWater::body({3000.f, 990.f, 3000.f}, 1000.f, 35.f, 0.1f, {})};
  float highest = 0.f, lowest = 0.f;
  for(int i=0; i<240; ++i) {
    frame(barrel, 1000.0/60);
    highest = std::max(highest, level(33.f));
    lowest  = std::min(lowest,  level(33.f));
    }
  auto r = solver.report();
  std::printf("a body falls in: %+.2f..%+.2f cm 3 m away, volume %+.4f m3\n", double(lowest), double(highest), r.volume-still.volume);
  sound(r, "a body falls in");
  require(highest>0.5f && highest<15.f, "its wave reaches the neighbour");
  require(std::abs(r.volume-still.volume-0.1)<0.02, "the water rises by what it displaces");
  for(int i=0; i<1800; ++i)
    frame(barrel, 1000.0/60);
  require(std::abs(level(33.f))<0.3f, "a floating body leaves the water at rest");
  for(int i=0; i<240; ++i)
    frame({}, 1000.0/60);
  r = solver.report();
  require(std::abs(r.volume-still.volume)<0.02, "and takes nothing with it");

  // A crate of 0.84 m2 let go 30 cm too high at 30 FPS. It hears of its own waves late and must not feed them: in the
  // end it only rides what is left of them in the closed bowl.
  float held = 0.f, y = 30.f, speed = 0.f, low = 100.f, high = -100.f;
  for(int i=0; i<1200; ++i) {
    const float at = level(30.f);
    float share = 0.f;
    for(int k=0; k<2; ++k) {
      share = std::clamp(0.46f+(at-y)/142.f, 0.f, 1.f);
      speed = speed*std::exp(-2.f*std::min(share/0.46f, 1.f)/60.f)+981.f*(share/0.46f-1.f)/60.f;
      y    += speed/60.f;
      }
    if(i>=1050) {
      low  = std::min(low,  y);
      high = std::max(high, y);
      }
    held = LiveWater::held(held, 1.19f*share);
    frame({LiveWater::body({3000.f, y, 3000.f}, 1000.f, 46.f, held, {})}, 1000.0/30);
    }
  std::printf("a crate bobs by %.2f cm after 35 seconds\n", double(high-low));
  require(high-low<0.7f, "a bobbing body comes to rest");
  for(int i=0; i<240; ++i)
    frame({}, 1000.0/60);

  // A swimmer drags the water along.
  float dragged = 0.f;
  for(int i=0; i<120; ++i) {
    const float x = 28.f+float(i)*0.025f;
    frame({LiveWater::body({x*100.f, 900.f, 3000.f}, 1000.f, 38.f, 0.08f, {1.5f, 0, 0}, LiveWater::SwimDrag)}, 1000.0/60);
    if(const auto s = live->at(3000.f, 3000.f))
      dragged = std::max(dragged, s->speed.x);
    }
  r = solver.report();
  std::printf("a swimmer at 1.5 m/s moves the water at %.2f m/s\n", double(dragged));
  sound(r, "a swimmer");
  require(dragged>0.05f && dragged<1.5f, "a swimmer drags the water along");

  // Who already stands in the water when the window comes makes no wave.
  bench.run(430.f, 30.f, 0);
  for(int i=0; i<30; ++i)
    frame(barrel, i==0 ? 0 : 1000.0/60);
  std::printf("after a jump beside a floating body: %+.2f cm\n", double(level(33.f)));
  require(std::abs(level(33.f))<0.2f, "a new window starts without waves");
  solver.setLive(nullptr);
  }

// What the river carries must not dam it: a barrel goes as far as a mote without volume, however many frames there are.
void testDrift(Bench& bench) {
  const auto live = std::make_shared<LiveWater>();
  bench.solver.setLive(live);
  const auto drift = [&](float volume, int fps) {
    bench.run(30.f, 30.f, 0);
    bench.run(2200.f, 0.f, 0);
    bench.stay(2200.f, 0.f, 120);
    Tempest::Vec3 at = {218000.f, 0, 0}, speed;
    for(int i=0; i<20*fps; ++i) {
      live->ask(at.x, at.z);
      std::vector<LiveWater::Body> bodies;
      if(volume>0.f)
        bodies.push_back(LiveWater::body({at.x, 3600.f, at.z}, bench.map->height(at.x, at.z), 35.f, volume, speed));
      live->advance({220000.f, 0, 0}, uint64_t(bench.time), std::move(bodies));
      bench.run(2200.f, 0.f, 1000.0/fps);
      if(const auto s = live->at(at.x, at.z))
        speed += (s->speed-speed)*(1.f-std::exp(-2.f/float(fps)));
      at += speed*(100.f/float(fps));
      }
    return (at.x-218000.f)*0.01f;
    };
  for(int fps:{30, 60, 120}) {
    const float mote = drift(0.f, fps), barrel = drift(0.1f, fps);
    std::printf("in 20 s at %d FPS the river carries a mote %.2f m, a barrel %.2f m\n", fps, double(mote), double(barrel));
    require(mote>10.f, "the river carries");
    require(std::abs(barrel/mote-1.f)<0.05f, "a floating body does not dam the river");
    }
  bench.solver.setLive(nullptr);
  }

// A rock in the middle of a river at x = 3100.
void testFoam(Bench& bench) {
  bench.run(3100.f, 0.f, 0);
  bench.stay(3100.f, 0.f, 60);
  // A stream this fast carries rafts of foam of its own, so what the rock adds shows in the mean of ten seconds. Right
  // behind the rock the water stands, its foam runs past on both sides and closes a few metres on.
  auto  last   = bench.foam();
  float before = 0.f, behind = 0.f, far = 0.f;
  for(int i = 0; i < 40; ++i) {
    for(int k = 0; k < 15; ++k)
      bench.run(3100.f, 0.f, 1000.0 / 60);
    last = bench.foam();
    before += Bench::mean(last, 3088.f, 3096.f, -1.f, 1.f) / 40.f;
    behind += Bench::mean(last, 3104.f, 3112.f, -1.f, 1.f) / 40.f;
    far    += Bench::mean(last, 3130.f, 3138.f, -1.f, 1.f) / 40.f;
    }
  std::printf("foam: %.3f before a rock, %.3f behind it, %.3f 30 m on\n", double(before), double(behind), double(far));
  require(before > 0.05f && far > 0.05f, "a fast stream carries foam");
  require(behind > 1.4f * before && behind > 1.4f * far, "more foam is born at the rock, and it fades");
  for(float f : last)
    require(f >= 0.f && f <= 1.f, "foam stays within its range");

  // The same cells from frame to frame, in a window that stands and in one that moves on every other frame.
  const auto change = [&](float speed) {
    float worst = 0.f;
    for(int i = 0; i < 120; ++i) {
      bench.run(3100.f + speed * float(i) / 60.f, 0.f, 1000.0 / 60);
      const auto now = bench.foam();
      for(float z = -5.f; z < 5.f; z += 0.25f)
        for(float x = 3090.f; x < 3120.f; x += 0.25f)
          worst = std::max(worst, std::abs(now[Bench::at(x, z)] - last[Bench::at(x, z)]));
      last = now;
      }
    return worst;
    };
  const float still = change(0.f), moving = change(15.f);
  std::printf("foam per frame: %.4f, with a moving window %.4f\n", double(still), double(moving));
  require(moving < still + 0.02f, "foam does not notice the window");
  }

// The water of the bowl at (1230,30) leaves its bank, which stays wet for a minute or so.
void testTrace(Bench& bench) {
  constexpr size_t N = size_t(WaterSolver::GridSize) * size_t(WaterSolver::GridSize);
  std::vector<std::array<float, 2>> trace(N);
  std::vector<float> depth(N), bed(N);
  const auto read = [&]() {
    bench.device.readBytes(bench.solver.trace(), trace.data(), N * sizeof(trace[0]));
    const auto d = bench.device.readPixels(bench.solver.depth()), b = bench.device.readPixels(bench.solver.bed());
    std::memcpy(depth.data(), d.data(), N * sizeof(float));
    std::memcpy(bed.data(), b.data(), N * sizeof(float));
    };
  // As lighting/wet_surface.frag sees it: under the height the water reached, and not yet dried in 70 s.
  const auto wet = [&](size_t i) {
    return trace[i][1] > bench.solver.now() - 70.f && trace[i][0] > bed[i] * 100.f;
    };

  bench.run(1230.f, 30.f, 0);
  std::vector<uint8_t> reached(N);
  size_t under = 0, stale = 0, low = 0;
  for(int t = 0; t < 20; ++t) {
    bench.stay(1230.f, 30.f, 1);
    read();
    for(size_t i = 0; i < N; ++i)
      if(depth[i] > 0.05f) {
        ++under;
        stale += trace[i][1] < bench.solver.now() - 0.1f;
        low   += trace[i][0] < (bed[i] + depth[i]) * 100.f - 1.f;
        reached[i] = 1;
        }
    }
  require(under > 1000 && stale == 0 && low == 0, "under water the ground is wet up to the level");

  // Of the bank farther from the water that remains than its damp creeps.
  const auto count = [&]() {
    constexpr int Side = int(WaterSolver::GridSize), Creep = 3;
    std::vector<uint8_t> damp(N);
    for(int z = 0; z < Side; ++z)
      for(int x = 0; x < Side; ++x)
        if(depth[size_t(z * Side + x)] > 1e-3f)
          for(int dz = -Creep; dz <= Creep; ++dz)
            for(int dx = -Creep; dx <= Creep; ++dx)
              damp[size_t(((z + dz) & (Side - 1)) * Side + ((x + dx) & (Side - 1)))] = 1;
    std::array<size_t, 3> r = {};
    for(size_t i = 0; i < N; ++i) {
      if(reached[i] != 0 && damp[i] == 0) {
        ++r[0];
        r[1] += wet(i);
        }
      r[2] += reached[i] == 0 && trace[i][1] < 0.f;
      }
    return r;
    };
  bench.stay(1230.f, 30.f, 5);
  read();
  const auto soon = count();
  bench.stay(1230.f, 30.f, 240);
  read();
  const auto late = count();
  std::printf("trace: of %zu cells the water has left %zu are wet, after 4 min %zu of %zu; %zu it never reached\n",
              soon[0], soon[1], late[1], late[0], soon[2]);
  require(soon[0] > 20 && soon[1] * 10 > soon[0] * 9, "it stays wet where the water has gone");
  require(late[1] * 20 < late[0], "and dries with time");
  require(soon[2] > 1000, "it is dry where none was");
  }

// A pond that empties over a cliff at x=4020 into a bowl 10 m below.
void testFalls(Bench& bench) {
  auto& solver = bench.solver;
  constexpr WaterCascade::Fall edge{4014.f, -8.f, 4028.f, 8.f, 14.f};
  solver.setFalls({&edge, 1});
  bench.run(4030.f, 0.f, 0);
  const auto before = solver.report();
  double gone = 0;
  const auto stay = [&](double seconds) {
    for(double left = seconds; left > 0; left -= 0.05) {
      bench.run(4030.f, 0.f, 50);
      gone += solver.takeFallen()[0];
      }
    };
  const auto settle = [&] {
    for(uint32_t i = 0; i <= Resources::MaxFramesInFlight; ++i) {
      bench.run(4030.f, 0.f, 0);
      gone += solver.takeFallen()[0];
      }
    };
  stay(10);
  settle();
  const auto  dry   = solver.report();
  const float below = Bench::mean(bench.levels(4030.f, 0.f), 4025.f, 4050.f, -5.f, 5.f);
  std::printf("%-14s %.3f m3 before, %.3f over the edge, %.3f left; the bowl stands at %.3f m\n", "fall", before.volume, gone, dry.volume, double(below));
  sound(dry, "fall");
  require(gone > 20., "the pond empties over the edge");
  require(std::abs(dry.volume + gone - before.volume) < 0.005 * gone, "what leaves the water is counted");
  // It would lift the bowl by 20 cm. The bowl still sways from the start.
  require(std::abs(below - 10.f) < 0.08f, "and does not reach the bowl by itself");

  const double had = gone, share = had / 200;
  for(int i = 0; i < 200; ++i) {
    const WaterCascade::Arrival a{4030.f + float(i % 7), float(i % 5) - 2.f, 10.f, float(share), 0.05f};
    solver.land({&a, 1});
    bench.run(4030.f, 0.f, 1000.0 / 60);
    gone += solver.takeFallen()[0];
    }
  settle();
  const auto after = solver.report();
  std::printf("%-14s %.3f m3 after the landing\n", "", after.volume);
  sound(after, "landing");
  require(std::abs(after.volume + (gone - had) - before.volume) < 0.01 * had, "what lands is there again");
  solver.setFalls({});
  }

// A river of 60 m between two lakes that hold their level.
void testRivers(Tempest::Device& device, const Shaders& shaders) {
  const Height level = [](float x, float) { return 40.f - std::clamp(x - 40.f, 0.f, 60.f) * 0.02f; };
  const auto   lake  = [&](float x, float z) {
    const float out = std::max(std::abs(z), 20.f - std::min(x, 140.f - x));
    return level(x, z) - 2.f + 5.f * std::clamp((out - 14.f) / 6.f, 0.f, 1.f);
    };
  Ground ground;
  ground.add(  0.f,  40.f, -20.f, 20.f, 1.f, lake, false);
  ground.add(100.f, 140.f, -20.f, 20.f, 1.f, lake, false);
  ground.add( 40.f, 100.f, -20.f, 20.f, 0.5f, [&](float x, float z) {
    const float r = std::hypot(x - 70.f, z) / 1.6f;
    return level(x, z) - 0.8f + 0.02f * z * z + 1.8f * std::exp(-r * r * r * r);
    }, false);
  ground.add(  1.f,  40.f, -19.f, 19.f, 1.f, level, true);
  ground.add( 40.f, 100.f, -9.f, 9.f, 1.f, level, true);
  ground.add(100.f, 139.f, -19.f, 19.f, 1.f, level, true);
  const auto map    = ground.bake();
  const auto rivers = std::make_shared<const RiverStateLoad>(map, WaterMap::Cache{});
  for(int i = 0; i < 6000 && rivers->get() == nullptr; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  require(rivers->get() != nullptr && rivers->get()->stats().tiles > 0, "the state is found");

  std::vector<uint8_t> zeros(sizeof(SceneGlobals::UboGlobal), 0u);
  const auto  scene = device.ssbo(zeros.data(), zeros.size());
  WaterSolver solver;
  Bench       bench{device, shaders, solver, map, 0, scene};
  solver.setMap(map, WaterSolver::looksOf(*map));
  solver.setRivers(rivers);
  bench.run(70.f, 0.f, 0);
  const auto  start = solver.report();
  const float foam  = Bench::mean(bench.foam(), 71.f, 80.f, -3.f, 3.f);
  print("river, start", start);
  bench.stay(70.f, 0.f, 60);
  const auto  after = solver.report();
  const float later = Bench::mean(bench.foam(), 71.f, 80.f, -3.f, 3.f);
  print("a minute later", after);
  std::printf("%-14s foam %.3f, then %.3f\n", "", double(foam), double(later));
  sound(after, "river between lakes");
  require(start.riverSpeed[0] > 0.3f && std::abs(start.riverSpeed[0] / after.riverSpeed[0] - 1.f) < 0.1f, "a window starts as fast as it goes on");
  require(std::abs(start.river[1] - after.river[1]) < 0.02f, "and at the same level");
  require(foam > 0.f && std::abs(foam - later) < 0.1f, "and with its foam");

  // Where the window ends in the middle of the river, its surface and that of the river beyond it are one.
  bench.run(10.f, 0.f, 0);
  bench.stay(10.f, 0.f, 10);
  const auto baked = FarRiver::bake(*map, *WaterSolver::looksOf(*map), *rivers->get());
  FarRiver::Header head;
  std::memcpy(&head, baked.bytes.data(), sizeof(head));
  const auto cellOf = [&](int32_t x, int32_t z, float& base) {
    const auto down = [](int32_t a) { return a >= 0 ? a / FarRiver::TileCells : -((FarRiver::TileCells - 1 - a) / FarRiver::TileCells); };
    const int32_t tx = down(x) - head.x, tz = down(z) - head.z;
    uint32_t number = 0;
    if(tx >= 0 && tz >= 0 && tx < head.w && tz < head.h)
      std::memcpy(&number, baked.bytes.data() + sizeof(head) + size_t(tz * head.w + tx) * 4u, 4);
    FarRiver::Cell out;
    if(number == 0)
      return out;
    FarRiver::Tile tile;
    std::memcpy(&tile, baked.bytes.data() + size_t(head.first) * 4u + size_t(number - 1u) * sizeof(tile), sizeof(tile));
    base = tile.base;
    return tile.cells[size_t(z - tile.z * FarRiver::TileCells + 1) * size_t(FarRiver::Row) + size_t(x - tile.x * FarRiver::TileCells + 1)];
    };
  const auto half = [](uint16_t v) { // no speed here is below the normal ones that count
    const int exponent = (v >> 10u) & 0x1f;
    return exponent == 0 ? 0.f : std::ldexp((v & 0x8000u) != 0 ? -1.f - float(v & 0x3ffu) / 1024.f : 1.f + float(v & 0x3ffu) / 1024.f, exponent - 15);
    };
  constexpr int32_t n = WaterSolver::GridSize;
  std::vector<std::array<float,4>>    own(size_t(n) * size_t(n));
  std::vector<std::array<uint16_t,4>> flow(own.size());
  const auto nearPm = device.readPixels(solver.surface()), flowPm = device.readPixels(solver.flow());
  std::memcpy(own.data(), nearPm.data(), own.size() * sizeof(own[0]));
  std::memcpy(flow.data(), flowPm.data(), flow.size() * sizeof(flow[0]));
  const auto foams = bench.foam();
  float  offLevel = 0.f, offMap = 0.f, offSpeed = 0.f, offFoam = 0.f;
  size_t seam = 0, bare = 0;
  const int32_t x = solver.originX() + n - WaterSolver::EdgeCells;
  for(int32_t z = -36; z < 36; ++z) {
    float        base = 0.f;
    const auto   c = cellOf(x, z, base);
    const size_t i = size_t(z & (n - 1)) * size_t(n) + size_t(x & (n - 1));
    if((c.height == FarRiver::NoLevel) != (own[i][0] < -1e5f))
      ++bare;
    if(c.height == FarRiver::NoLevel || c.depth < 50 || own[i][0] < -1e5f)
      continue;
    ++seam;
    offLevel = std::max(offLevel, std::abs(base + float(c.height) * FarRiver::LevelCm - own[i][0]));
    offMap   = std::max(offMap,   std::abs(base + float(c.map) * FarRiver::LevelCm - own[i][1]));
    offSpeed = std::max(offSpeed, std::abs(float(c.speedX) / 32767.f * FarRiver::Range - half(flow[i][2])));
    offFoam  = std::max(offFoam,  std::abs(float(c.foam) / 255.f - foams[i]));
    }
  std::printf("%-14s %zu tiles, %zu bytes; at the window's end %zu cells: level off %.2f cm, map %.2f cm, speed %.3f m/s, foam %.3f, %zu without a pair\n", "far river",
              baked.tiles.size(), baked.bytes.size(), seam, double(offLevel), double(offMap), double(offSpeed), double(offFoam), bare);
  require(seam > 20 && bare == 0, "the far river has the same water");
  require(offLevel < 0.5f && offMap < 0.5f, "at the same level");
  require(offSpeed < 0.05f && offFoam < 0.05f, "with the same current and foam");
  }

void testSolver(Tempest::Device& device, const Shaders& shaders) {
  Ground ground;
  // Three closed bowls: flat water, water that starts 40 cm out of level over 60 m, and the same 22 m deep.
  ground.add(  0.f,  60.f, 0.f, 60.f, 2.f, bowl( 30.f, 30.f, 30.f, 10.f,  2.5f), false);
  ground.add(  2.f,  58.f, 2.f, 58.f, 56.f, [](float, float) { return 10.f; }, true);
  ground.add(400.f, 460.f, 0.f, 60.f, 2.f, bowl(430.f, 30.f, 30.f, 10.f,  2.5f), false);
  ground.add(402.f, 458.f, 2.f, 58.f, 56.f, [](float x, float) { return 10.f + (x - 430.f) / 150.f; }, true);
  ground.add(800.f, 860.f, 0.f, 60.f, 2.f, bowl(830.f, 30.f, 30.f, 10.f, 22.f), false);
  ground.add(802.f, 858.f, 2.f, 58.f, 56.f, [](float x, float) { return 10.f + (x - 830.f) / 150.f; }, true);
  // A bowl with water in one half of it, which runs into the other and leaves its bank.
  ground.add(1200.f, 1260.f, 0.f, 60.f, 2.f, bowl(1230.f, 30.f, 30.f, 10.f, 2.5f), false);
  ground.add(1202.f, 1230.f, 2.f, 58.f, 28.f, [](float, float) { return 10.f; }, true);
  // A river 700 m long that falls 2 cm in a metre.
  const Height slope = [](float x, float) { return 40.f - (x - 2000.f) * 0.02f; };
  ground.add(2000.f, 2700.f, -12.f, 12.f, 1.f, [&](float x, float z) {
    return slope(x, z) - 0.8f + 0.02f * z * z + 0.1f * std::sin(x * 0.8f);
    }, false);
  ground.add(2000.f, 2700.f, -9.f, 9.f, 1.f, slope, true);
  ground.add(3000.f, 3200.f, -12.f, 12.f, 0.5f, [](float x, float z) {
    const float r = std::hypot(x - 3100.f, z) / 1.6f;
    return 40.f - (x - 3000.f) * 0.02f - 0.8f + 0.02f * z * z + 1.8f * std::exp(-r * r * r * r);
    }, false);
  ground.add(3000.f, 3200.f, -9.f, 9.f, 1.f, [](float x, float) { return 40.f - (x - 3000.f) * 0.02f; }, true);
  ground.add(4000.f, 4060.f, -10.f, 10.f, 0.5f, [](float x, float z) {
    const float wall = 8.f * std::clamp(std::max(std::abs(z) - 6.f, std::max(4002.f - x, x - 4056.f)), 0.f, 1.f);
    return (x < 4020.f ? 20.f : 8.f) + wall;
    }, false);
  ground.add(4001.f, 4020.f, -7.f, 7.f, 1.f, [](float, float) { return 20.6f; }, true);
  ground.add(4020.5f, 4058.5f, -7.f, 7.f, 1.f, [](float, float) { return 10.f; }, true);
  const auto map = ground.bake();
  for(const auto& b : map->waterBodies())
    std::printf("body %.0f m2, %.2f-%.2f m, %.2f m deep\n", double(b.area), double(b.lowest) / 100, double(b.highest) / 100, double(b.depth) / 100);

  WaterSolver solver;
  solver.setMap(map, WaterSolver::looksOf(*map));
  solver.tuning.hold = 0.f;
  std::vector<uint8_t> zeros(sizeof(SceneGlobals::UboGlobal), 0u);
  const auto scene = device.ssbo(zeros.data(), zeros.size());
  Bench bench{device, shaders, solver, map, 0, scene};

  bench.run(30.f, 30.f, 0);
  auto before = solver.report();
  auto start  = bench.levels(30.f, 30.f);
  bench.stay(30.f, 30.f, 600);
  auto after = solver.report();
  print("lake at rest", after);
  sound(after, "lake at rest");
  const float moved = Bench::leap(start, solver.originX(), solver.originZ(), bench.levels(30.f, 30.f), solver.originX(), solver.originZ());
  std::printf("%-14s level moved %.5f m, volume %+.5f%%\n", "", double(moved), (after.volume / before.volume - 1) * 100);
  const float foam = Bench::mean(bench.foam(), 20.f, 40.f, 20.f, 40.f);
  require(foam == 0.f, "a lake at rest has no foam");
  require(moved < 0.002f && after.fastest < 0.005f, "a lake at rest stays at rest");
  require(std::abs(after.volume / before.volume - 1) < 1e-3, "a lake at rest keeps its water");
  {
    // Something falls in: its torn foam lies there at once, only there, and is gone half a minute later.
    solver.addFoam({30.f, 30.f, 1.5f, 0.9f});
    bench.stay(30.f, 30.f, 1);
    const float at     = Bench::mean(bench.foam(), 29.f, 31.f, 29.f, 31.f);
    const float beside = Bench::mean(bench.foam(), 33.f, 40.f, 20.f, 40.f);
    bench.stay(30.f, 30.f, 1800);
    const float later  = Bench::mean(bench.foam(), 29.f, 31.f, 29.f, 31.f);
    std::printf("%-14s foam of a splash %.3f, beside it %.3f, after 30 s %.3f\n", "", double(at), double(beside), double(later));
    require(at > 0.25f && beside == 0.f && later < 0.02f, "a splash leaves foam where it was, for a while");
    }

  for(const auto& [name, x] : {std::pair("sloshing", 430.f), std::pair("sloshing, 22 m", 830.f)}) {
    bench.run(x, 30.f, 0);
    before = solver.report();
    sound(before, name);
    float fastest = 0.f;
    for(int i = 0; i < 20; ++i) {
      bench.stay(x, 30.f, 30);
      after = solver.report();
      sound(after, name);
      fastest = std::max(fastest, after.fastest);
      require(std::abs(after.volume / before.volume - 1) < 1e-3, std::string(name) + ": no water is lost");
      }
    print(name, after);
    std::printf("%-14s fastest seen %.3f m/s, volume %+.5f%%\n", "", double(fastest), (after.volume / before.volume - 1) * 100);
    require(fastest < 1.5f && after.fastest < 0.05f, std::string(name) + ": the waves die down");
    }

  // The window along the river at 60 m/s, frame by frame, against a window that stands still.
  bench.run(2200.f, 0.f, 0);
  bench.stay(2200.f, 0.f, 60);
  auto r = solver.report();
  print("river", r);
  sound(r, "river");
  bench.surface(2200.f, 0.f);
  auto    last = bench.levels(2200.f, 0.f);
  int32_t lx = solver.originX(), lz = solver.originZ();
  float   still = 0.f, flying = 0.f, rim = r.edgeStep;
  const auto follow = [&](float& worst, float x) {
    const auto now = bench.levels(x, 0.f);
    worst = std::max(worst, Bench::leap(last, lx, lz, now, solver.originX(), solver.originZ()));
    last  = now;
    lx    = solver.originX();
    lz    = solver.originZ();
    };
  for(int i = 0; i < 120; ++i) {
    bench.run(2200.f, 0.f, 1000.0 / 60);
    follow(still, 2200.f);
    }
  for(int i = 0; i < 300; ++i) {
    bench.run(2200.f + float(i + 1), 0.f, 1000.0 / 60);
    follow(flying, 2200.f + float(i + 1));
    if(i % 10 == 0) {
      r = solver.report();
      sound(r, "flight");
      rim = std::max(rim, r.edgeStep);
      }
    }
  print("after flight", r);

  // A jump: the first frame shows the map, and the level then moves without a leap.
  float jump = 0.f;
  bench.run(2350.f + 200.f, 0.f, 0);
  bench.run(30.f, 30.f, 0);
  bench.run(2350.f, 0.f, 0);
  r = solver.report();
  require(std::max(std::abs(r.river[0]), std::abs(r.river[2])) < 1e-4f && r.spilled == 0 && r.dried == 0, "a jump starts from the map");
  last = bench.levels(2350.f, 0.f);
  lx   = solver.originX();
  lz   = solver.originZ();
  for(int i = 0; i < 300; ++i) {
    bench.run(2350.f, 0.f, 1000.0 / 60);
    follow(jump, 2350.f);
    }
  r   = solver.report();
  rim = std::max(rim, r.edgeStep);
  print("after a jump", r);
  std::printf("level per frame: still %.4f m, at 60 m/s %.4f m, after a jump %.4f m; rim %.4f m\n", double(still), double(flying), double(jump), double(rim));
  require(flying < 0.05f, "a flight does not make the level leap");
  require(jump < 0.05f, "nor does a jump");
  require(rim < 0.001f, "no step on the rim of the window");

  testFoam(bench);
  testTrace(bench);
  testLive(bench);
  testDrift(bench);
  testFalls(bench);

  bench.run(9000.f, 9000.f, 1000.0 / 60);
  require(!solver.active(), "nothing runs away from water");
  }

} // namespace

int main() {
  try {
    Fixture             fixture;
    platform::Arguments arguments(fixture.root / "game");
#if defined(__APPLE__)
    Tempest::MetalApi  api;
#else
    Tempest::VulkanApi api;
#endif
    Tempest::Device device(api);
    {
      Resources          resources(device, Resources::Audio::Off);
      platform::Services services(fixture.root / "game");
      testRivers(device, Shaders::inst());
      testSolver(device, Shaders::inst());
      device.waitIdle();
    }
    std::cout << "{\"test\":\"water_solver_gpu\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "water solver test failed: " << error.what() << '\n';
    return 1;
    }
  }
