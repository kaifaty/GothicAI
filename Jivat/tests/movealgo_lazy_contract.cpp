// Headless asset-free contract test, footprint audit, global operator new zero-alloc
// invariants, save/load transient reset checks, live empty_game/MEADOW.ZEN Npc integration,
// and isolated MoveAlgo hot-path timing telemetry for:
//   - Lazy MoveAlgo::TraversalState (player-only, removes 208 B inline -> 8 B pointer;
//     eliminates unconditional 2x/tick inline zeroing in cancelTraversal() on Simplified NPCs)
//   - Unified MoveAlgo::BumpReachState (folds ReachSignal::State + WallReach into existing
//     bump pointer, plus wallStopping packing into jmp tail padding)
// (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/movealgo.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "settings.h"
#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MOVEALGO_LAZY_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MOVEALGO_LAZY_HAS_ASAN 1
#  else
#    define GOTHIC_MOVEALGO_LAZY_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_MOVEALGO_LAZY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_MOVEALGO_LAZY_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_MOVEALGO_LAZY_HAS_ASAN
void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  void* p = nullptr;
#if defined(_WIN32)
  p = _aligned_malloc(size, align);
#else
  const std::size_t rounded = ((size + align - 1u) / align) * align;
  p = std::aligned_alloc(align, rounded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* p) noexcept { std::free(p); }

void trackedAlignedFree(void* p) noexcept {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
  }
#endif

struct ScopedAllocCounter final {
  bool     prevActive = false;
  uint64_t prevCount  = 0;
  uint64_t prevBytes  = 0;

  ScopedAllocCounter() noexcept {
    prevActive = g_allocTracker.active;
    prevCount  = g_allocTracker.count;
    prevBytes  = g_allocTracker.bytes;
    g_allocTracker.active = true;
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = prevActive;
    g_allocTracker.count  = prevCount;
    g_allocTracker.bytes  = prevBytes;
    }

  uint64_t count() const noexcept { return g_allocTracker.count; }
  uint64_t bytes() const noexcept { return g_allocTracker.bytes; }
  };

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

using Clock = std::chrono::steady_clock;

} // namespace

#if !GOTHIC_MOVEALGO_LAZY_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }

void operator delete(void* p) noexcept { trackedFree(p); }
void operator delete[](void* p) noexcept { trackedFree(p); }
void operator delete(void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete[](void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
#endif

// White-box contract access via `friend struct MoveAlgoLazyContractAccess;`.
struct MoveAlgoLazyContractAccess final {
  using BumpReachState = MoveAlgo::BumpReachState;
  using TraversalState = MoveAlgo::TraversalState;

  static_assert(sizeof(TraversalState) >= 200,
                "MoveAlgo::TraversalState expected >= 200 bytes (208 B on 64-bit)");
  static_assert(sizeof(BumpReachState) >= sizeof(BumpSignal::State) + sizeof(ReachSignal::State) + sizeof(MoveAlgo::WallReach),
                "MoveAlgo::BumpReachState must unify BumpSignal + ReachSignal + WallReach");
#if defined(__LP64__) || defined(_WIN64)
  static_assert(sizeof(MoveAlgo) <= 448,
                "MoveAlgo inline footprint must stay <= 448 B on 64-bit after lazy extraction");
#endif

  static bool hasBumpReach(const MoveAlgo& mv) noexcept { return mv.bumpReach != nullptr; }
  static bool hasTraversal(const MoveAlgo& mv) noexcept { return mv.traversal != nullptr; }
  static bool wallStopping(const MoveAlgo& mv) noexcept { return mv.wallStopping; }
  static const BumpReachState* bumpReachPtr(const MoveAlgo& mv) noexcept { return mv.bumpReach.get(); }
  static const TraversalState* traversalPtr(const MoveAlgo& mv) noexcept { return mv.traversal.get(); }

  static void callTickBumpSignal(MoveAlgo& mv, uint64_t dt, const Tempest::Vec3& origin,
                                 const Tempest::Vec3& disp,
                                 const DynamicWorld::NpcItem::VirtualMoveResult& moved,
                                 bool meleeStep) {
    mv.tickBumpSignal(dt, origin, disp, moved, meleeStep);
    }

  static void setFlatWallReach(MoveAlgo& mv, uint64_t tick, const Tempest::Vec3& normal, bool flat) {
    auto& br = mv.ensureBumpReach();
    br.reach.tick   = tick;
    br.reach.normal = normal;
    br.reach.flat   = flat;
    }

  static void setWallStopping(MoveAlgo& mv, bool v) noexcept { mv.wallStopping = v; }
  static void setMulSpeed(MoveAlgo& mv, float s) noexcept { mv.mulSpeed = s; }
  static float mulSpeed(const MoveAlgo& mv) noexcept { return mv.mulSpeed; }

  static constexpr size_t expectedInlineSavingsBytes() noexcept {
    // Structural estimate of inline fields extracted from MoveAlgo:
    // ReachSignal::State (16 B) + WallReach (56 B) + TraversalState (208 B)
    // - unique_ptr<TraversalState> (8 B) = 272 B (+8 B wallStopping packing on LP64).
    return sizeof(ReachSignal::State) + sizeof(MoveAlgo::WallReach) +
           sizeof(TraversalState) - sizeof(std::unique_ptr<TraversalState>);
    }
  };

namespace {

struct TempDirGuard final {
  fs::path path;
  explicit TempDirGuard(fs::path p) : path(std::move(p)) {}
  static TempDirGuard create() {
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(_getpid());
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path p = fs::temp_directory_path() /
                 ("gothic_movealgo_lazy_" + std::to_string(pid) + "_" + std::to_string(stamp));
    fs::create_directories(p);
    return TempDirGuard(std::move(p));
    }
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  TempDirGuard(TempDirGuard&&)                 = default;
  TempDirGuard& operator=(TempDirGuard&&)      = default;
  };

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  asset::Material mat{};
  mat.name    = "MEADOW_GRASS";
  mat.group   = asset::MaterialGroup::EARTH;
  mat.texture = "DEFAULT.TGA";
  mesh.materials.push_back(mat);

  constexpr int   N    = 8;
  constexpr float Step = 800.f;
  asset::Vec3 bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = (float(ix) - float(N) * 0.5f) * Step;
      const float z = (float(iz) - float(N) * 0.5f) * Step;
      const float y = 0.f;
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);
      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }
  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);
      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }
  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  const fs::path srcDir = repoRoot / "mods" / "examples" / "empty_game";
  std::error_code ec;
  fs::copy(srcDir, outDir, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if(ec)
    throw std::runtime_error("Failed to copy empty_game template: " + ec.message());

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

struct alignas(MoveAlgo) MoveAlgoSlot final {
  std::byte raw[sizeof(MoveAlgo)];
  };

void testNonPlayerZeroAllocAndInvariants(Npc& npc) {
  CHECK(!npc.isPlayer());

  // 1. Constructing 256 MoveAlgo instances for non-player NPCs must allocate 0 heap bytes.
  if(kCanCountAllocs) {
    // Allocate raw storage outside the counter so we measure ONLY MoveAlgo::MoveAlgo().
    std::vector<MoveAlgoSlot> storage(256u);
    {
      ScopedAllocCounter ac;
      for(size_t i = 0; i < storage.size(); ++i)
        new (storage[i].raw) MoveAlgo(npc);
      CHECK(ac.count() == 0u);
      CHECK(ac.bytes() == 0u);
    }
    for(size_t i = 0; i < storage.size(); ++i) {
      auto* mv = std::launder(reinterpret_cast<MoveAlgo*>(storage[i].raw));
      CHECK(!MoveAlgoLazyContractAccess::hasBumpReach(*mv));
      CHECK(!MoveAlgoLazyContractAccess::hasTraversal(*mv));
      CHECK(!MoveAlgoLazyContractAccess::wallStopping(*mv));
      mv->~MoveAlgo();
      }
    }

  // 2. Hot Simplified-tick and query operations on a non-player MoveAlgo must do 0 allocs
  //    and keep both bumpReach and traversal strictly nullptr.
  MoveAlgo mv(npc);
  CHECK(!MoveAlgoLazyContractAccess::hasBumpReach(mv));
  CHECK(!MoveAlgoLazyContractAccess::hasTraversal(mv));

  const uint64_t now = npc.world().tickCount();
  {
    ScopedAllocCounter ac;
    for(int i = 0; i < 2000; ++i) {
      mv.cancelTraversal();
      mv.takeRagdollControl();
      mv.bufferTraversalJump();
      mv.bufferTraversalRoll();
      CHECK(!mv.hasBufferedTraversalJump());
      CHECK(!mv.hasBufferedTraversalRoll());
      CHECK(!mv.tryStartTraversal(true));
      CHECK(!mv.tryStartTraversalRoll(true));
      CHECK(!mv.isTraversalActive());
      CHECK(!mv.isTraversalRoll());
      CHECK(!mv.traversalPlan().active());
      CHECK(mv.traversalPhase() == 0.f);
      const auto ht = mv.traversalHandTargets();
      CHECK(!ht.active && !ht.has[0] && !ht.has[1]);
      const auto wr0 = mv.wallReach(0);
      const auto wr1 = mv.wallReach(now);
      const auto wr2 = mv.wallReach(now + 500);
      CHECK(wr0.tick == 0 && !wr0.hands && wr0.press == 0.f);
      CHECK(wr1.tick == 0 && !wr1.hands && wr1.press == 0.f);
      CHECK(wr2.tick == 0 && !wr2.hands && wr2.press == 0.f);
      const Tempest::Vec3 disp{10.f, 0.f, 5.f};
      const Tempest::Vec3 out = mv.wallStop(disp);
      CHECK(out.x == disp.x && out.y == disp.y && out.z == disp.z);
      }
    if(kCanCountAllocs) {
      CHECK(ac.count() == 0u);
      CHECK(ac.bytes() == 0u);
      }
  }
  CHECK(!MoveAlgoLazyContractAccess::hasBumpReach(mv));
  CHECK(!MoveAlgoLazyContractAccess::hasTraversal(mv));
  }

void testPlayerLazyActivationAndSaveLoad(Npc& hero, World& world) {
  CHECK(hero.isPlayer());
  CHECK(Settings::physicsFlags().traversal);
  CHECK(Settings::physicsFlags().wallStop);

  MoveAlgo mv(hero);
  CHECK(!MoveAlgoLazyContractAccess::hasBumpReach(mv));
  CHECK(!MoveAlgoLazyContractAccess::hasTraversal(mv));

  // Idle player queries before first jump/roll press or CV bump must allocate 0 bytes.
  {
    ScopedAllocCounter ac;
    CHECK(!mv.hasBufferedTraversalJump());
    CHECK(!mv.hasBufferedTraversalRoll());
    CHECK(!mv.isTraversalActive());
    CHECK(!mv.isTraversalRoll());
    CHECK(!mv.traversalPlan().active());
    CHECK(mv.traversalPhase() == 0.f);
    const auto ht = mv.traversalHandTargets();
    CHECK(!ht.active && !ht.has[0] && !ht.has[1]);
    CHECK(!mv.tryStartTraversal(true));
    CHECK(!mv.tryStartTraversalRoll(true));
    mv.cancelTraversal();
    const auto wr = mv.wallReach(world.tickCount());
    CHECK(wr.tick == 0 && !wr.hands && !wr.flat);
    const Tempest::Vec3 d{12.f, 0.f, -4.f};
    const auto ws = mv.wallStop(d);
    CHECK(ws.x == d.x && ws.y == d.y && ws.z == d.z);
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(!MoveAlgoLazyContractAccess::hasBumpReach(mv));
  CHECK(!MoveAlgoLazyContractAccess::hasTraversal(mv));

  // First bufferTraversalJump() allocates TraversalState ONCE.
  {
    ScopedAllocCounter ac;
    mv.bufferTraversalJump();
    if(kCanCountAllocs)
      CHECK(ac.count() == 1u);
  }
  CHECK(MoveAlgoLazyContractAccess::hasTraversal(mv));
  CHECK(mv.hasBufferedTraversalJump());
  const auto* firstTraversalPtr = MoveAlgoLazyContractAccess::traversalPtr(mv);

  // Repeated buffer/cancel/roll cycles reuse the same TraversalState with 0 allocations.
  {
    ScopedAllocCounter ac;
    for(int i = 0; i < 20; ++i) {
      mv.cancelTraversal();
      CHECK(!mv.hasBufferedTraversalJump());
      CHECK(!mv.hasBufferedTraversalRoll());
      mv.bufferTraversalRoll();
      CHECK(mv.hasBufferedTraversalRoll());
      mv.bufferTraversalJump();
      CHECK(mv.hasBufferedTraversalJump());
      }
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(MoveAlgoLazyContractAccess::traversalPtr(mv) == firstTraversalPtr);

  // First CV tickBumpSignal() allocates unified BumpReachState ONCE.
  DynamicWorld::NpcItem::VirtualMoveResult moved{};
  moved.position = hero.position();
  moved.grounded = true;
  {
    ScopedAllocCounter ac;
    MoveAlgoLazyContractAccess::callTickBumpSignal(mv, 16, hero.position(), {0.f, 0.f, 0.f}, moved, false);
    if(kCanCountAllocs)
      CHECK(ac.count() == 1u);
  }
  CHECK(MoveAlgoLazyContractAccess::hasBumpReach(mv));
  const auto* firstBumpPtr = MoveAlgoLazyContractAccess::bumpReachPtr(mv);
  const uint64_t tNow = world.tickCount();
  CHECK(tNow > 0u);
  CHECK(mv.wallReach(tNow).tick == tNow);
  CHECK(mv.wallReach(tNow + 201).tick == 0);
  CHECK(mv.wallReach(tNow - 1).tick == 0);

  // Stationary fast path + wallReach + wallStop do 0 heap allocations in steady state.
  {
    ScopedAllocCounter ac;
    for(int i = 0; i < 200; ++i) {
      MoveAlgoLazyContractAccess::callTickBumpSignal(mv, 16, hero.position(), {0.f, 0.f, 0.f}, moved, false);
      const auto wr = mv.wallReach(tNow);
      CHECK(wr.tick == tNow && wr.avgSpeed == 0.f);
      const Tempest::Vec3 ws = mv.wallStop({0.f, 0.f, 10.f});
      CHECK(ws.z == 10.f);
      }
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(MoveAlgoLazyContractAccess::bumpReachPtr(mv) == firstBumpPtr);

  // wallStop parity when held against a flat wall (normal = (0,0,-1), displacement nearly into wall).
  {
    MoveAlgoLazyContractAccess::setFlatWallReach(mv, tNow, {0.f, 0.f, -1.f}, true);
    const Tempest::Vec3 disp{1.f, 0.f, 10.f}; // ~5.7 deg off normal -> held by wallStop!
    const Tempest::Vec3 clamped = mv.wallStop(disp);
    CHECK(MoveAlgoLazyContractAccess::wallStopping(mv));
    CHECK(std::abs(clamped.x) < 1.e-4f && clamped.z > 9.9f);

    // Turning > 25 deg off releases wallStopping.
    const Tempest::Vec3 wide{10.f, 0.f, 1.f};
    const Tempest::Vec3 freed = mv.wallStop(wide);
    CHECK(!MoveAlgoLazyContractAccess::wallStopping(mv));
    CHECK(freed.x == wide.x && freed.z == wide.z);
  }

  // Save/Load round-trip must preserve persisted fields and cleanly reset transient lazy pointers & wallStopping.
  {
    MoveAlgoLazyContractAccess::setMulSpeed(mv, 1.375f);
    MoveAlgoLazyContractAccess::setWallStopping(mv, true);
    CHECK(MoveAlgoLazyContractAccess::hasBumpReach(mv));
    CHECK(MoveAlgoLazyContractAccess::hasTraversal(mv));

    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter wr(bytes);
      Serialize fout(wr);
      fout.setContext(&world);
      fout.setEntry("movealgo");
      mv.save(fout);
    }
    MoveAlgo loaded(hero);
    MoveAlgoLazyContractAccess::setFlatWallReach(loaded, tNow, {0.f, 0.f, -1.f}, true);
    loaded.bufferTraversalJump();
    MoveAlgoLazyContractAccess::setWallStopping(loaded, true);
    {
      Tempest::MemReader rd(bytes.data(), bytes.size());
      Serialize fin(rd);
      fin.setContext(&world);
      CHECK(fin.setEntry("movealgo"));
      loaded.load(fin);
    }
    CHECK(!MoveAlgoLazyContractAccess::hasBumpReach(loaded));
    CHECK(!MoveAlgoLazyContractAccess::hasTraversal(loaded));
    CHECK(!MoveAlgoLazyContractAccess::wallStopping(loaded));
    CHECK(std::abs(MoveAlgoLazyContractAccess::mulSpeed(loaded) - 1.375f) < 1.e-6f);
    CHECK(loaded.state() == mv.state());
  }
  }

void testLiveWorldNpcIntegration(GameSession& session, World& world, Npc& hero) {
  std::vector<Npc*> npcs;
  npcs.reserve(32u);
  for(int i = 0; i < 32; ++i) {
    Npc* n = world.addNpc(hero.instanceSymbol(), Tempest::Vec3{float(i + 1) * 120.f, 50.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  for(int f = 0; f < 10; ++f)
    session.tick(16);

  hero.bufferTraversalJump();
  CHECK(hero.hasBufferedTraversalJump());
  hero.bufferTraversalRoll();
  CHECK(hero.hasBufferedTraversalRoll());
  for(Npc* n : npcs) {
    n->bufferTraversalJump();
    n->bufferTraversalRoll();
    CHECK(!n->hasBufferedTraversalJump());
    CHECK(!n->hasBufferedTraversalRoll());
    CHECK(!n->isTraversalActive());
    }
  }

struct BenchStats final {
  double p50 = 0.0;
  double p95 = 0.0;
  };

BenchStats summarize(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  return {samples[n / 2u], samples[(n * 95u) / 100u]};
  }

volatile uint64_t g_sink = 0;

inline void mixSink(uint64_t v) noexcept {
  g_sink = g_sink ^ v;
  }

template <class Fn>
void runTimingTelemetry(const char* label, int rounds, Fn&& runOpt) {
  mixSink(runOpt());

  std::vector<double> optUs;
  optUs.reserve(static_cast<size_t>(rounds));

  for(int r = 0; r < rounds; ++r) {
    const auto t0 = Clock::now();
    const uint64_t acc = runOpt();
    const auto t1 = Clock::now();
    mixSink(acc);
    optUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }

  const auto fs = summarize(std::move(optUs));
  std::printf("TIMING %-34s opt p50=%8.1f us (p95=%8.1f us)\n",
              label, fs.p50, fs.p95);
  }

void runBenchmarks(Npc& nonPlayerNpc) {
  const size_t optSize    = sizeof(MoveAlgo);
  const size_t estRemoved = MoveAlgoLazyContractAccess::expectedInlineSavingsBytes();
  std::puts("=== Footprint audit & isolated MoveAlgo timing telemetry (not full-frame; inline savings are structural estimates) ===");
  std::printf("FOOTPRINT sizeof(MoveAlgo)=%zu B | sizeof(TraversalState)=%zu B | sizeof(BumpReachState)=%zu B | "
              "sizeof(WallReach)=%zu B | sizeof(ReachSignal::State)=%zu B | est_inline_removed>=%zu B/NPC\n",
              optSize,
              sizeof(MoveAlgoLazyContractAccess::TraversalState),
              sizeof(MoveAlgoLazyContractAccess::BumpReachState),
              sizeof(MoveAlgo::WallReach),
              sizeof(ReachSignal::State),
              estRemoved);

  constexpr size_t kN = 10000u;
  std::vector<MoveAlgoSlot> optStorage(kN);
  std::vector<MoveAlgo*> optArr;
  optArr.reserve(kN);
  for(size_t i = 0; i < kN; ++i)
    optArr.push_back(new (optStorage[i].raw) MoveAlgo(nonPlayerNpc));

  // Telemetry 1: 2x/tick cancelTraversal() across 10,000 non-player MoveAlgo instances.
  runTimingTelemetry("opt_cancelTraversal_2x_10k", 16,
    [&]() -> uint64_t {
      for(size_t i = 0; i < kN; ++i) {
        optArr[i]->cancelTraversal();
        optArr[i]->cancelTraversal();
        }
      return uint64_t(MoveAlgoLazyContractAccess::hasTraversal(*optArr[kN - 1u]));
      });

  // Telemetry 2: wallReach(now) + wallStop(disp) across 10,000 non-player MoveAlgo instances.
  const uint64_t now = nonPlayerNpc.world().tickCount() + 500u;
  const Tempest::Vec3 disp{10.f, 0.f, 5.f};
  runTimingTelemetry("opt_wallReach_wallStop_10k", 16,
    [&]() -> uint64_t {
      uint64_t acc = 0;
      for(size_t i = 0; i < kN; ++i) {
        const auto wr = optArr[i]->wallReach(now);
        const auto ws = optArr[i]->wallStop(disp);
        acc += uint64_t(wr.hands) + uint64_t(ws.x > 0.f);
        }
      return acc;
      });

  for(MoveAlgo* mv : optArr)
    mv->~MoveAlgo();
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  try {
    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-movealgo-lazy-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world != nullptr && hero != nullptr) {
      // Advance GameSession tick clock so world->tickCount() > 0 for wallReach/traversal buffer checks.
      session->tick(16);
      Npc* npc = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{300.f, 50.f, 0.f});
      CHECK(npc != nullptr);
      if(npc != nullptr) {
        testNonPlayerZeroAllocAndInvariants(*npc);
        testPlayerLazyActivationAndSaveLoad(*hero, *world);
        testLiveWorldNpcIntegration(*session, *world, *hero);
        runBenchmarks(*npc);
        }
      }
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++g_failCount;
    }

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-movealgo-lazy-contract: %d failure(s)\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("PASS gothic-movealgo-lazy-contract");
  return EXIT_SUCCESS;
  }
