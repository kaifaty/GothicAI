// Headless contract test, allocation/visit audit, ContentRegistry reload check,
// save/load parity check, and paired A/B/B/A microbenchmarks for:
//   - Interactive::schemeName() caching & ContentRegistry::mobRevision() invalidation
//   - WorldObjects::setMobState() indexed dispatch over Interactives & animated StaticObjs
//   - WorldObjects::resetPositionToTA() O(R + I) routine state lookup
// (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/objects/staticobj.h"
#include "world_placement_fixture.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>
#include <Tempest/Vec>

#include <algorithm>
#include <atomic>
#include <cerrno>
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
#include <list>
#include <memory>
#include <new>
#if defined(_WIN32)
#include <random>
#else
#include <unistd.h>
#endif
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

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
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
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

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };

} // namespace

void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }

struct WorldMobStateContract final {
  using MobStateProbe = WorldObjects::MobStateProbe;
  using MobStates     = WorldObjects::MobStates;
  using MobRoutine    = WorldObjects::MobRoutine;

  static_assert(sizeof(Interactive) <= 1064,
                "Interactive footprint must stay <= 1064 B after lazy-boxing ContainerLockState");
  static_assert(sizeof(Interactive::ContainerLockState) <= 176,
                "Interactive::ContainerLockState footprint must stay <= 176 B");
  static_assert(!std::is_copy_constructible_v<Interactive> && !std::is_move_constructible_v<Interactive>,
                "Interactive must remain non-copyable and non-movable");

  static WorldObjects&       wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static constexpr size_t containerLockStateBytes() noexcept {
    return sizeof(Interactive::ContainerLockState);
    }

  static bool hasContainerLock(const Interactive& mob) noexcept {
    return mob.containerLock != nullptr;
    }

  static bool hasSharedPlacement(const Interactive& mob) noexcept {
    return mob.containerLock != nullptr && mob.containerLock->sharedPlacement;
    }

  static void setProbe(WorldObjects& wo, MobStateProbe* p) noexcept { wo.mobStateProbe = p; }
  static void setMobStateBypass(WorldObjects& wo, bool b) noexcept { wo.mobStateIndexBypass = b; }
  static void setResetRoutineBypass(WorldObjects& wo, bool b) noexcept { wo.resetRoutineLookupBypass = b; }

  static void callSetMobState(WorldObjects& wo, std::string_view scheme, int32_t st) {
    wo.setMobState(scheme, st, false);
    }

  static bool isMobStateIndexDirty(const WorldObjects& wo) noexcept {
    return wo.mobStateIndex.dirty;
    }

  static size_t indexedInteractiveSchemeCount(const WorldObjects& wo) noexcept {
    return wo.mobStateIndex.interactivesByScheme.size();
    }

  static size_t indexedAnimatedStaticCount(const WorldObjects& wo) noexcept {
    return wo.mobStateIndex.animatedStatics.size();
    }

  static std::list<MobStates>& routines(WorldObjects& wo) noexcept {
    return wo.routines;
    }

  static void setParked(Interactive& mob, bool p) noexcept {
    mob.parked.store(p, std::memory_order_relaxed);
    mob.animStatic.store(p, std::memory_order_relaxed);
    mob.animChanged = false;
    }

  static uint64_t cachedSchemeRev(const Interactive& mob) noexcept {
    return mob.cachedSchemeRev;
    }

  static void seedStaleMask(Interactive& mob, uint32_t mask) {
    mob.cachedStateMask.store(mask, std::memory_order_relaxed);
    }

  static void poisonScheme(Interactive& mob) {
    mob.cachedScheme = "BENCH";
    }

  static void markNeighbour(Interactive& mob) { mob.neighbourObject = true; }
  static void tickRoutines(WorldObjects& wo) { wo.tickMobRoutines(); }

  static void setStateRaw(Interactive& mob, int32_t st) noexcept {
    mob.use.state = st;
    }
  };

namespace {

using Clock = std::chrono::steady_clock;

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

struct TempDirGuard final {
  fs::path path;

  TempDirGuard() = default;
  explicit TempDirGuard(fs::path p) noexcept : path(std::move(p)) {}
  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  ~TempDirGuard() { cleanup(); }

  void cleanup() noexcept {
    if(path.empty())
      return;
    std::error_code       ec;
    const fs::file_status st = fs::symlink_status(path, ec);
    if(!ec && fs::is_directory(st) && !fs::is_symlink(st))
      fs::remove_all(path, ec);
    path.clear();
    }

  static TempDirGuard create() {
    const fs::path base = fs::temp_directory_path();
#if !defined(_WIN32)
    std::string       tmpl = (base / "gothic_world_mobstate_contract_XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char* created = ::mkdtemp(buf.data());
    if(created == nullptr)
      throw std::runtime_error(std::string("mkdtemp failed: ") + std::strerror(errno));
    fs::path p(created);
#else
    std::random_device rd;
    fs::path           p;
    bool               ok = false;
    for(int attempt = 0; attempt < 64; ++attempt) {
      const uint64_t  suffix = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
      fs::path        cand   = base / ("gothic_world_mobstate_contract_" + std::to_string(suffix));
      std::error_code ec;
      if(fs::create_directory(cand, ec)) {
        p  = std::move(cand);
        ok = true;
        break;
        }
      }
    if(!ok)
      throw std::runtime_error("Failed to create unique temporary test directory");
#endif
    return TempDirGuard(std::move(p));
    }
  };

struct ProbeGuard final {
  WorldObjects&                        wobj;
  WorldMobStateContract::MobStateProbe probe;

  explicit ProbeGuard(WorldObjects& wo) noexcept : wobj(wo) {
    WorldMobStateContract::setProbe(wobj, &probe);
    }
  ~ProbeGuard() noexcept {
    WorldMobStateContract::setProbe(wobj, nullptr);
    }
  };

struct BypassGuard final {
  WorldObjects& wobj;
  bool          mobState;
  bool          resetRoutine;

  BypassGuard(WorldObjects& wo, bool bypassMobState, bool bypassReset) noexcept
    : wobj(wo), mobState(bypassMobState), resetRoutine(bypassReset) {
    WorldMobStateContract::setMobStateBypass(wobj, mobState);
    WorldMobStateContract::setResetRoutineBypass(wobj, resetRoutine);
    }
  ~BypassGuard() noexcept {
    WorldMobStateContract::setMobStateBypass(wobj, false);
    WorldMobStateContract::setResetRoutineBypass(wobj, false);
    }
  };

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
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

void writeMobsJson(const fs::path& mobsPath, std::string_view anvilScheme) {
  std::ofstream mobsOut(mobsPath, std::ios::binary | std::ios::trunc);
  mobsOut << "{\n  \"mobs\": [\n";
  mobsOut << "    { \"id\": \"empty_game:test_anvil\", \"name\": \"Anvil\", \"scheme\": \"" << anvilScheme << "\" },\n";
  mobsOut << "    { \"id\": \"empty_game:test_lamp\", \"name\": \"Lamp\", \"scheme\": \"LAMP\" },\n";
  mobsOut << "    { \"id\": \"empty_game:test_bench\", \"name\": \"Bench\", \"scheme\": \"BENCH\" },\n";
  mobsOut << "    { \"id\": \"empty_game:test_long_scheme\", \"name\": \"LongScheme\", \"scheme\": \"LONG_CUSTOM_MOB_SCHEME_OVER_SSO_16\" }";
  for(int i = 0; i < 32; ++i) {
    mobsOut << ",\n    { \"id\": \"empty_game:bench_mob_" << i
            << "\", \"name\": \"BenchMob" << i
            << "\", \"scheme\": \"SCHEME_" << i << "\" }";
    }
  mobsOut << "\n  ]\n}\n";
  if(!mobsOut.good())
    throw std::runtime_error("Failed to write synthetic mobs.json");
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  const fs::path srcDir = repoRoot / "mods" / "examples" / "empty_game";
  std::error_code ec;
  fs::copy(srcDir, outDir, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if(ec)
    throw std::runtime_error("Failed to copy empty_game template: " + ec.message());

  const fs::path dataDir = outDir / "data";
  fs::create_directories(dataDir, ec);
  if(ec)
    throw std::runtime_error("Failed to create data directory: " + ec.message());

  {
    std::ofstream itemsOut(dataDir / "items.json", std::ios::binary | std::ios::trunc);
    itemsOut << R"({
  "items": [
    {
      "id": "empty_game:traveler_blade",
      "name": "Traveler's Blade",
      "description": "A simple iron blade.",
      "category": "weapon_1h",
      "value": 60,
      "damage_total": 25,
      "damage_type": "edge",
      "range": 95,
      "stackable": false
    },
    {
      "id": "empty_game:gold_coin",
      "name": "Gold Coin",
      "description": "Standard currency.",
      "category": "misc",
      "value": 1,
      "stackable": true
    },
    {
      "id": "empty_game:test_key",
      "name": "Chest Key",
      "description": "Opens a locked chest or door.",
      "category": "misc",
      "value": 5,
      "stackable": false
    }
  ]
}
)";
  }

  writeMobsJson(dataDir / "mobs.json", "BSANVIL");

  {
    std::ofstream modOut(outDir / "mod.json", std::ios::binary | std::ios::trunc);
    modOut << R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG Template",
  "description": "Minimal standalone package for world_mobstate_contract.",
  "author": "GothicAI",
  "sdk_api": "^4.0",
  "state_schema": 1,
  "game": {
    "title": "Empty RPG Template",
    "entry_world": "meadow.zen",
    "start_waypoint": "START",
    "player_archetype": "PC_HERO"
  },
  "data": [
    "data/items.json",
    "data/mobs.json"
  ],
  "patches": []
}
)";
  }

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

std::shared_ptr<WorldEntities::SceneEntry> makeStatic(World& world, uint32_t handle, std::string_view name,
                                                      float x, float y, float z) {
  auto row = std::make_shared<WorldEntities::SceneEntry>();
  row->handle = handle;
  row->placement = WorldEntities::Key::placed(world.name(), "fixture", std::to_string(handle));
  row->position = {x, y, z};
  row->visual = std::make_shared<asset::Visual>();
  row->visual->type = asset::VisualType::UNKNOWN;
  row->visual->name = name;
  return row;
  }

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  };

TimingStats summarizeTimingsUs(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  stats.p95Us    = samplesUs[std::min((n * 95) / 100, n - 1)];
  return stats;
  }

// 1. ContentRegistry::mobRevision() monotonicity across register/patch/disable/remove/clear/reload.
void testContentRegistryMobRevision() {
  modkit::ContentRegistry reg;
  const uint64_t r0 = reg.mobRevision();
  CHECK(r0 >= 1u);

  std::string err;
  modkit::MobDef m1;
  m1.id       = "testmod:lamp_a";
  m1.name     = "Lamp A";
  m1.scheme   = "LAMP";
  m1.ownerMod = "testmod";
  CHECK(reg.registerMob(m1, err));
  const uint64_t r1 = reg.mobRevision();
  CHECK(r1 > r0);

  std::vector<std::string> warnings;
  CHECK(reg.applyPatchesJson("testmod",
      R"({"patches":[{"domain":"mobs","target":"testmod:lamp_a","op":"set","field":"scheme","value":"TORCH"}]})",
      warnings, err));
  const uint64_t r2 = reg.mobRevision();
  CHECK(r2 > r1);
  CHECK(reg.findMob("testmod:lamp_a") != nullptr);
  CHECK(reg.findMob("testmod:lamp_a")->scheme == "TORCH");

  CHECK(reg.applyPatchesJson("testmod",
      R"({"patches":[{"domain":"mobs","target":"testmod:lamp_a","op":"disable"}]})",
      warnings, err));
  const uint64_t r3 = reg.mobRevision();
  CHECK(r3 > r2);

  CHECK(reg.applyPatchesJson("testmod",
      R"({"patches":[{"domain":"mobs","target":"testmod:lamp_a","op":"remove"}]})",
      warnings, err));
  const uint64_t r4 = reg.mobRevision();
  CHECK(r4 > r3);
  CHECK(reg.findMob("testmod:lamp_a") == nullptr);

  // Hot-reload from a freshly constructed staged registry with a lower revision must still advance mobRevision().
  modkit::ContentRegistry staged;
  modkit::MobDef m2;
  m2.id       = "testmod:lamp_a";
  m2.name     = "Lamp A Reloaded";
  m2.scheme   = "BRAZIER";
  m2.ownerMod = "testmod";
  CHECK(staged.registerMob(m2, err));
  CHECK(staged.freeze(err));
  CHECK(staged.mobRevision() < r4);

  modkit::DataReloadResult reloadRes;
  CHECK(reg.reloadDataPreservingRuntimeIds(std::move(staged), reloadRes));
  const uint64_t r5 = reg.mobRevision();
  CHECK(r5 > r4);
  CHECK(reg.findMob("testmod:lamp_a") != nullptr);
  CHECK(reg.findMob("testmod:lamp_a")->scheme == "BRAZIER");

  reg.clear();
  CHECK(reg.mobRevision() > r5);
  }

// 2. Interactive::schemeName() caching, zero-alloc steady state, & live fallback on ContentRegistry reload.
void testSchemeNameCachingAndReload(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobStateContract::wobj(*world);

  world->addPlacement(WorldFixture::makeMob(*world, 20001u, "empty_game:test_anvil", 0.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 20002u, "empty_game:test_long_scheme", 50.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 20003u, "", 100.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 20004u, "unknown:missing_mob", 150.f, 100.f, 0.f), true);
  CHECK(wobj.mobsiCount() == 4u);

  Interactive& anvil   = wobj.mobsi(0);
  Interactive& longMob = wobj.mobsi(1);
  Interactive& emptyVb = wobj.mobsi(2);
  Interactive& unknown = wobj.mobsi(3);

  CHECK(anvil.schemeName() == "BSANVIL");
  CHECK(anvil.checkMobName("BSANVIL"));
  CHECK(!anvil.checkMobName("BENCH"));
  CHECK(longMob.schemeName() == "LONG_CUSTOM_MOB_SCHEME_OVER_SSO_16");
  CHECK(emptyVb.cachedSchemeNameQuiet().empty());
  CHECK(unknown.cachedSchemeNameQuiet().empty());

  // Steady-state cached schemeName() / checkMobName() must perform 0 heap allocations.
  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;
  size_t   sink       = 0;
  {
    ScopedAllocCounter alloc(allocCount, allocBytes);
    for(int i = 0; i < 4000; ++i) {
      sink += anvil.schemeName().size();
      sink += longMob.schemeName().size();
      sink += static_cast<size_t>(anvil.checkMobName("BSANVIL"));
      sink += static_cast<size_t>(longMob.checkMobName("LONG_CUSTOM_MOB_SCHEME_OVER_SSO_16"));
      sink += emptyVb.cachedSchemeNameQuiet().size();
      sink += unknown.cachedSchemeNameQuiet().size();
      }
  }
  CHECK(sink > 0u);
  CHECK(allocCount == 0u);
  CHECK(allocBytes == 0u);

  // Hot-reload ContentRegistry changing empty_game:test_anvil's scheme from BSANVIL -> FORGE.
  // Verify live fallback works immediately BEFORE syncModBindings(), and returns to 0-alloc AFTER syncModBindings().
  const uint64_t revBefore = session->contentRegistry().mobRevision();
  CHECK(WorldMobStateContract::cachedSchemeRev(anvil) == revBefore);

  modkit::ContentRegistry staged;
  std::string             err;
  modkit::MobDef          patchedAnvil;
  patchedAnvil.id       = "empty_game:test_anvil";
  patchedAnvil.name     = "Patched Anvil";
  patchedAnvil.scheme   = "FORGE";
  patchedAnvil.ownerMod = "empty_game";
  CHECK(staged.registerMob(patchedAnvil, err));

  // Preserve required factions/statuses/worlds/items/npcs/spells from current registry
  // so reloadDataPreservingRuntimeIds succeeds cleanly.
  for(const auto& [id, fdef] : session->contentRegistry().factions()) {
    modkit::FactionDef copy = fdef;
    CHECK(staged.registerFaction(std::move(copy), err));
    }
  for(const auto& [id, sdef] : session->contentRegistry().statusEffects()) {
    modkit::StatusEffectDef copy = sdef;
    CHECK(staged.registerStatusEffect(std::move(copy), err));
    }
  for(const auto& [id, wdef] : session->contentRegistry().worlds())
    CHECK(staged.registerWorld(wdef, err));
  for(const auto& [id, idef] : session->contentRegistry().items()) {
    modkit::ItemArchetype copy = idef;
    CHECK(staged.registerItem(std::move(copy), err));
    }
  for(const auto& [id, ndef] : session->contentRegistry().npcs()) {
    modkit::NpcArchetypeDef copy = ndef;
    CHECK(staged.registerNpc(std::move(copy), err));
    }
  for(const auto& [id, spdef] : session->contentRegistry().spells()) {
    modkit::SpellDef copy = spdef;
    CHECK(staged.registerSpell(std::move(copy), err));
    }
  CHECK(staged.freeze(err));

  modkit::DataReloadResult reloadRes;
  CHECK(session->contentRegistry().reloadDataPreservingRuntimeIds(std::move(staged), reloadRes));
  CHECK(session->contentRegistry().mobRevision() > revBefore);

  // Immediate live fallback before syncModBindings():
  const uint32_t expectedMask = world->rules().schemeToBodystate("FORGE");
  WorldMobStateContract::seedStaleMask(anvil, expectedMask ^ 1u);
  CHECK(anvil.stateMask() == expectedMask);
  CHECK(anvil.schemeName() == "FORGE");
  CHECK(anvil.checkMobName("FORGE"));
  CHECK(!anvil.checkMobName("BSANVIL"));

  // syncModBindings() refreshes every Interactive's scheme cache and invalidates mobStateIndex.
  world->syncModBindings();
  CHECK(anvil.stateMask() == expectedMask);
  CHECK(WorldMobStateContract::cachedSchemeRev(anvil) == session->contentRegistry().mobRevision());
  CHECK(WorldMobStateContract::isMobStateIndexDirty(wobj));

  {
    ScopedAllocCounter alloc(allocCount, allocBytes);
    for(int i = 0; i < 1000; ++i)
      sink += anvil.schemeName().size();
  }
  CHECK(allocCount == 0u);
  CHECK(allocBytes == 0u);

  // Verify setMobState automatically dispatches to the new scheme "FORGE" and NOT stale "BSANVIL".
  WorldMobStateContract::callSetMobState(wobj, "BSANVIL", 1);
  CHECK(anvil.stateId() == -1);
  WorldMobStateContract::callSetMobState(wobj, "FORGE", 1);
  CHECK(anvil.stateId() == 1);
  }

// 2b. Production GameSession::reloadModData() -> ModHost::reloadData() -> prepareReloadPreservingRuntimeIds()
//     when editing a mob scheme with identical mob/patch counts.
void testGameSessionHotReloadData(Gothic& gothic, const fs::path& gameDir) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobStateContract::wobj(*world);

  world->addPlacement(WorldFixture::makeMob(*world, 25001u, "empty_game:test_anvil", 0.f, 100.f, 0.f), true);
  CHECK(wobj.mobsiCount() == 1u);
  Interactive& anvil = wobj.mobsi(0);

  CHECK(anvil.schemeName() == "BSANVIL");
  WorldMobStateContract::callSetMobState(wobj, "BSANVIL", 1);
  CHECK(anvil.stateId() == 1);
  CHECK(!WorldMobStateContract::isMobStateIndexDirty(wobj));

  CHECK(session->contentRegistry().factions().empty());
  const uint64_t revBefore = session->contentRegistry().mobRevision();
  const fs::path mobsPath  = gameDir / "data" / "mobs.json";

  // Edit empty_game:test_anvil's scheme in-place without changing the number of mobs or patches.
  writeMobsJson(mobsPath, "HOTRELOAD_FORGE");
  struct RestoreGuard final {
    const fs::path& path;
    ~RestoreGuard() {
      try { writeMobsJson(path, "BSANVIL"); } catch(...) {}
      }
    } restoreGuard{mobsPath};

  std::string report;
  const bool  reloaded = session->reloadModData(report);
  if(!reloaded)
    std::fprintf(stderr, "reloadModData failed: %s\n", report.c_str());
  CHECK(reloaded);
  CHECK(session->contentRegistry().factions().empty());
  CHECK(session->contentRegistry().mobRevision() > revBefore);
  CHECK(WorldMobStateContract::cachedSchemeRev(anvil) == session->contentRegistry().mobRevision());
  CHECK(WorldMobStateContract::isMobStateIndexDirty(wobj));

  // Verify zero-alloc cached schemeName() returns the reloaded scheme.
  CHECK(anvil.schemeName() == "HOTRELOAD_FORGE");
  CHECK(anvil.checkMobName("HOTRELOAD_FORGE"));
  CHECK(!anvil.checkMobName("BSANVIL"));

  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;
  size_t   sink       = 0;
  {
    ScopedAllocCounter alloc(allocCount, allocBytes);
    for(int i = 0; i < 1000; ++i)
      sink += anvil.schemeName().size();
  }
  CHECK(sink > 0u);
  CHECK(allocCount == 0u);
  CHECK(allocBytes == 0u);

  // Verify setMobState dispatches only to HOTRELOAD_FORGE and not stale BSANVIL.
  WorldMobStateContract::callSetMobState(wobj, "BSANVIL", 2);
  CHECK(anvil.stateId() == 1);
  WorldMobStateContract::callSetMobState(wobj, "HOTRELOAD_FORGE", 2);
  CHECK(anvil.stateId() == 2);
  }

// 3. WorldObjects::setMobState scene parity, lazy build, parking preservation & zero-alloc dispatch.
void testSetMobStateParityAndIndexing(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobStateContract::wobj(*world);

  world->addPlacement(makeStatic(*world, 30001u, "STATIC_WALL.3DS", 10.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 30002u, "empty_game:test_lamp", 20.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 30003u, "empty_game:test_bench", 30.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 30005u, "empty_game:test_anvil", 50.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 30006u, "", 60.f, 100.f, 0.f), true);

  for(uint32_t i = 0; i < 100u; ++i)
    world->addPlacement(makeStatic(*world, 31000u + i, "PROP_CRATE.3DS", float(i) * 10.f, 100.f, 100.f), true);

  CHECK(wobj.mobsiCount() == 4u);

  // Locate each interactive by handle.
  Interactive* iLamp  = nullptr;
  Interactive* iBench = nullptr;
  Interactive* iAnvil = nullptr;
  Interactive* iEmpty = nullptr;
  for(size_t i = 0; i < wobj.mobsiCount(); ++i) {
    Interactive& m = wobj.mobsi(i);
    if(m.handle() == 30002u) iLamp  = &m;
    if(m.handle() == 30003u) iBench = &m;
    if(m.handle() == 30005u) iAnvil = &m;
    if(m.handle() == 30006u) iEmpty = &m;
    }
  CHECK(iLamp != nullptr && iBench != nullptr && iAnvil != nullptr && iEmpty != nullptr);
  if(iLamp == nullptr || iBench == nullptr || iAnvil == nullptr || iEmpty == nullptr)
    return;

  // Park all 4 interactives to verify non-matching interactives stay parked.
  WorldMobStateContract::setParked(*iLamp, true);
  WorldMobStateContract::setParked(*iBench, true);
  WorldMobStateContract::setParked(*iAnvil, true);
  WorldMobStateContract::setParked(*iEmpty, true);

  ProbeGuard probeGuard(wobj);
  CHECK(WorldMobStateContract::isMobStateIndexDirty(wobj));
  CHECK(probeGuard.probe.indexBuilds == 0u);

  // First setMobState builds the index once and visits ONLY iLamp.
  WorldMobStateContract::callSetMobState(wobj, "LAMP", 1);
  CHECK(probeGuard.probe.indexBuilds == 1u);
  CHECK(probeGuard.probe.interactiveVisits == 1u);
  CHECK(probeGuard.probe.staticVisits == 0u);
  CHECK(WorldMobStateContract::indexedAnimatedStaticCount(wobj) == 0u);
  CHECK(iLamp->stateId() == 1);
  CHECK(!iLamp->isParked());
  CHECK(iBench->stateId() == -1 && iBench->isParked());
  CHECK(iAnvil->stateId() == -1 && iAnvil->isParked());
  CHECK(iEmpty->stateId() == -1 && iEmpty->isParked());

  // Warm steady-state setMobState calls must do 0 index rebuilds and 0 heap allocations.
  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;
  {
    ScopedAllocCounter alloc(allocCount, allocBytes);
    WorldMobStateContract::callSetMobState(wobj, "BENCH", 2);
    WorldMobStateContract::callSetMobState(wobj, "MISSING_SCHEME", 1);
    WorldMobStateContract::callSetMobState(wobj, "LAMP", 1); // same state
  }
  CHECK(probeGuard.probe.indexBuilds == 1u);
  CHECK(allocCount == 0u);
  CHECK(allocBytes == 0u);
  CHECK(iBench->stateId() == 2);
  CHECK(iAnvil->stateId() == -1 && iAnvil->isParked());

  // Empty scheme dispatches to unrecognized interactive(s) only, matching baseline.
  WorldMobStateContract::callSetMobState(wobj, "", 1);
  CHECK(iEmpty->stateId() == 1);
  CHECK(iAnvil->stateId() == -1);

  // Adding a new placement invalidates the index so the next setMobState discovers it.
  world->addPlacement(WorldFixture::makeMob(*world, 30007u, "empty_game:test_lamp", 70.f, 100.f, 0.f), true);
  CHECK(WorldMobStateContract::isMobStateIndexDirty(wobj));
  Interactive& iLamp2 = wobj.mobsi(wobj.mobsiCount() - 1u);
  CHECK(iLamp2.handle() == 30007u);
  WorldMobStateContract::callSetMobState(wobj, "LAMP", 2);
  CHECK(probeGuard.probe.indexBuilds == 2u);
  CHECK(iLamp->stateId() == 2);
  CHECK(iLamp2.stateId() == 2);

  // Compare full state vector against bypassed placedObjects traversal across a sequence of calls.
  struct Call final {
    const char* scheme;
    int32_t     st;
    };
  const Call seq[] = {
    {"LAMP", 0}, {"BENCH", 1}, {"BSANVIL", 2}, {"", 0},
    {"LAMP", 1}, {"NOPE", 3}, {"BSANVIL", 0}, {"BENCH", 0}, {"", 2},
    };

  auto runSequence = [&](bool bypass) {
    for(size_t i = 0; i < wobj.mobsiCount(); ++i)
      WorldMobStateContract::setStateRaw(wobj.mobsi(i), -1);
    BypassGuard bg(wobj, bypass, false);
    for(const auto& c : seq)
      WorldMobStateContract::callSetMobState(wobj, c.scheme, c.st);
    std::vector<int32_t> states;
    states.reserve(wobj.mobsiCount());
    for(size_t i = 0; i < wobj.mobsiCount(); ++i)
      states.push_back(wobj.mobsi(i).stateId());
    return states;
    };

  const auto indexedStates  = runSequence(false);
  const auto bypassedStates = runSequence(true);
  CHECK(indexedStates == bypassedStates);

  // Direct calls affect only the addressed placement.
  WorldMobStateContract::setStateRaw(*iLamp, 0);
  WorldMobStateContract::setStateRaw(*iBench, 0);
  CHECK(iLamp->setMobState("BENCH", 1) == true);
  CHECK(iLamp->stateId() == 0);
  CHECK(iBench->stateId() == 0);
  CHECK(iLamp->setMobState("LAMP", 0) == true); // already at state 0
  CHECK(iLamp->stateId() == 0);

  // The same scheme on opposite sides of a pass has independent schedules.
  WorldMobStateContract::markNeighbour(iLamp2);
  world->setMobRoutine(gtime(0, 0), "LAMP", 1, false);
  world->setMobRoutine(gtime(0, 0), "LAMP", 2, true);
  WorldMobStateContract::tickRoutines(wobj);
  CHECK(iLamp->stateId() == 1 && iLamp2.stateId() == 2);
  for(bool bypass : {false,true}) {
    BypassGuard bg(wobj, bypass, bypass);
    WorldMobStateContract::setStateRaw(*iLamp, 0);
    WorldMobStateContract::setStateRaw(iLamp2, 0);
    world->resetPositionToTA();
    CHECK(iLamp->stateId() == 1 && iLamp2.stateId() == 2);
    }
  }

// 4. WorldObjects::resetPositionToTA() O(R + I) routine lookup parity (empty, small, large, duplicate, empty-key) + save/load.
void testResetPositionToTAParityAndSaveLoad(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobStateContract::wobj(*world);

  // Add 32 distinct scheme interactives + 2 unrecognized interactives.
  for(int i = 0; i < 32; ++i) {
    const std::string mobId = "empty_game:bench_mob_" + std::to_string(i);
    world->addPlacement(WorldFixture::makeMob(*world, 40000u + static_cast<uint32_t>(i), mobId, float(i) * 20.f, 100.f, 0.f), true);
    }
  world->addPlacement(WorldFixture::makeMob(*world, 40100u, "", 700.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 40101u, "empty_game:test_lamp", 720.f, 100.f, 0.f), true);

  auto captureStates = [&]() {
    std::vector<int32_t> out;
    out.reserve(wobj.mobsiCount());
    for(size_t i = 0; i < wobj.mobsiCount(); ++i)
      out.push_back(wobj.mobsi(i).stateId());
    return out;
    };

  auto resetAndCapture = [&](bool bypassReset, uint64_t& outComps) {
    for(size_t i = 0; i < wobj.mobsiCount(); ++i)
      WorldMobStateContract::setStateRaw(wobj.mobsi(i), 99);
    ProbeGuard  pg(wobj);
    BypassGuard bg(wobj, false, bypassReset);
    world->resetPositionToTA();
    outComps = pg.probe.resetRoutineComparisons;
    return captureStates();
    };

  // Case A: empty routines -> every interactive gets -1, 0 comparisons.
  {
    WorldMobStateContract::routines(wobj).clear();
    uint64_t cIdx = 0, cLin = 0;
    const auto sIdx = resetAndCapture(false, cIdx);
    const auto sLin = resetAndCapture(true, cLin);
    CHECK(sIdx == sLin);
    CHECK(cIdx == 0u && cLin == 0u);
    for(int32_t st : sIdx)
      CHECK(st == -1);
  }

  // Case B: small routines (<= 8, stack buffer path) including duplicate scheme (last match wins) & empty scheme "".
  {
    auto& rt = WorldMobStateContract::routines(wobj);
    rt.clear();
    world->setMobRoutine(gtime(0, 0), "SCHEME_0", 1);
    world->setMobRoutine(gtime(0, 0), "SCHEME_5", 2);
    world->setMobRoutine(gtime(0, 0), "LAMP", 1);
    world->setMobRoutine(gtime(0, 0), "", 3);

    // Manually append duplicate "SCHEME_5" with state=7 to verify last-match precedence.
    WorldMobStateContract::MobStates dup;
    dup.scheme = "SCHEME_5";
    WorldMobStateContract::MobRoutine dupR;
    dupR.time  = gtime(0, 0);
    dupR.state = 7;
    dup.routines.push_back(dupR);
    rt.push_back(std::move(dup));

    uint64_t cIdx = 0, cLin = 0;
    const auto sIdx = resetAndCapture(false, cIdx);
    const auto sLin = resetAndCapture(true, cLin);
    CHECK(sIdx == sLin);
    CHECK(sIdx[0] == 1);
    CHECK(sIdx[5] == 7); // last-match wins
    CHECK(sIdx[32] == 3); // empty scheme matched
    CHECK(sIdx[33] == 1); // LAMP matched
    CHECK(sIdx[1] == -1); // unmatched
    CHECK(cIdx < cLin);
  }

  // Case C: large routines (> 8, heap flat hash table path) with 24 routines.
  {
    WorldMobStateContract::routines(wobj).clear();
    for(int i = 0; i < 24; ++i)
      world->setMobRoutine(gtime(0, 0), "SCHEME_" + std::to_string(i), (i % 3) + 1);
    uint64_t cIdx = 0, cLin = 0;
    const auto sIdx = resetAndCapture(false, cIdx);
    const auto sLin = resetAndCapture(true, cLin);
    CHECK(sIdx == sLin);
    CHECK(cLin == wobj.mobsiCount() * 24u);
    CHECK(cIdx < cLin / 4u);
  }

  // Case D: Save -> Load round-trip verifies Interactive::load refreshes cachedScheme and invalidates mobStateIndex.
  {
    WorldMobStateContract::callSetMobState(wobj, "LAMP", 2);
    CHECK(!WorldMobStateContract::isMobStateIndexDirty(wobj));

    std::vector<uint8_t> saveBytes;
    {
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "MobState SaveLoad Parity", emptyThumb);
    }

    Interactive& lamp = wobj.mobsi(33);
    WorldMobStateContract::setStateRaw(lamp, 0);
    WorldMobStateContract::poisonScheme(lamp);
    CHECK(lamp.schemeName() == "BENCH");
    WorldMobStateContract::callSetMobState(wobj, "BENCH", 0);
    CHECK(!WorldMobStateContract::isMobStateIndexDirty(wobj));

    {
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      const auto         hdr = SaveGameHeader::load(fin, nullptr);
      CHECK(hdr.isCompatible());
      world->load(fin);
    }

    CHECK(WorldMobStateContract::isMobStateIndexDirty(wobj));
    CHECK(lamp.schemeName() == "LAMP");
    CHECK(lamp.stateId() == 2);
    WorldMobStateContract::callSetMobState(wobj, "LAMP", 1);
    CHECK(lamp.stateId() == 1);
  }
  }

// 5. Lazy ContainerLockState in Interactive: 0 allocations for non-containers & unlocked doors,
//    full inventory / lock / picklock / chest-sharing / save-load parity for chests & locked doors.
void testInteractiveLazyContainerLock(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;
  auto& wobj = WorldMobStateContract::wobj(*world);

  const size_t bladeSym = world->rules().findSymbolIndex("empty_game:traveler_blade");
  const size_t goldSym  = world->rules().findSymbolIndex("empty_game:gold_coin");
  const size_t keySym   = world->rules().findSymbolIndex("empty_game:test_key");
  CHECK(bladeSym != size_t(-1) && goldSym != size_t(-1) && keySym != size_t(-1));

  auto addConfiguredMob = [&](uint32_t handle, std::string_view name,
                              WorldEntities::Role role, WorldEntities::Interaction::Type itype,
                              float x, float y, float z,
                              bool locked = false, std::string_view key = {},
                              std::string_view combo = {}, std::string_view contents = {},
                              std::string_view visName = {}, bool startup = true) -> Interactive& {
    auto row = WorldFixture::makeMob(*world, handle, name, x, y, z, role == WorldEntities::Role::Container);
    row->role = role;
    auto& inter = *world->mechanism(*row)->interaction;
    inter.type        = itype;
    inter.locked      = locked;
    inter.key         = std::string(key);
    inter.combination = std::string(combo);
    row->use->contents = std::string(contents);
    if(!visName.empty())
      row->visual->name = std::string(visName);
    const size_t before = wobj.mobsiCount();
    world->addPlacement(std::move(row), startup);
    CHECK(wobj.mobsiCount() == before + 1u);
    return wobj.mobsi(before);
    };

  // Non-container interactives + unlocked plain door: must allocate 0 ContainerLockState instances.
  Interactive& bench   = addConfiguredMob(60001u, "empty_game:test_bench", WorldEntities::Role::Use, WorldEntities::Interaction::Generic, 10.f, 100.f, 10.f);
  Interactive& chair   = addConfiguredMob(60002u, "CHAIR_SIMPLE",          WorldEntities::Role::Use, WorldEntities::Interaction::Generic, 20.f, 100.f, 10.f);
  Interactive& anvil   = addConfiguredMob(60003u, "empty_game:test_anvil", WorldEntities::Role::Use, WorldEntities::Interaction::Generic, 30.f, 100.f, 10.f);
  Interactive& bed     = addConfiguredMob(60004u, "BED_WOOD",              WorldEntities::Role::Bed, WorldEntities::Interaction::Bed,     40.f, 100.f, 10.f);
  Interactive& ladder  = addConfiguredMob(60005u, "LADDER_SHORT",          WorldEntities::Role::Ladder, WorldEntities::Interaction::Ladder, 50.f, 100.f, 10.f, false, {}, {}, {}, "LADDER_4.ASC");
  Interactive& unnamed = addConfiguredMob(60006u, "",                      WorldEntities::Role::Use, WorldEntities::Interaction::Generic, 60.f, 100.f, 10.f);
  Interactive& plainDoor = addConfiguredMob(60007u, "DOOR_PLAIN",          WorldEntities::Role::Door, WorldEntities::Interaction::Door,   70.f, 100.f, 10.f);

  Interactive* dormantMobs[] = {&bench, &chair, &anvil, &bed, &ladder, &unnamed, &plainDoor};
  for(Interactive* m : dormantMobs) {
    CHECK(!WorldMobStateContract::hasContainerLock(*m));
    CHECK(m->pickLockCode().empty());
    CHECK(m->keyName().empty());
    CHECK(m->startItems().empty());
    CHECK(!m->isLocked());
    CHECK(m->isCracked() == m->isDoor());
    CHECK(!m->needToLockpick(*hero));
    }
  CHECK(unnamed.chestAddress().empty());
  CHECK(plainDoor.isDoor() && plainDoor.chestAddress() == "DOOR_PLAIN");

  // Warm the function-local static empty Inventory once, then assert 0 heap allocations on all const reads.
  CHECK(std::as_const(bench).inventory().isEmpty());
  {
    uint64_t allocCount = 0;
    uint64_t allocBytes = 0;
    size_t   sink       = 0;
    {
      ScopedAllocCounter alloc(allocCount, allocBytes);
      for(Interactive* m : dormantMobs) {
        sink += m->pickLockCode().size();
        sink += m->keyName().size();
        sink += m->startItems().size();
        sink += static_cast<size_t>(m->isLocked());
        sink += static_cast<size_t>(m->isCracked());
        sink += static_cast<size_t>(m->needToLockpick(*hero));
        const Inventory& cinv = std::as_const(*m).inventory();
        sink += static_cast<size_t>(cinv.isEmpty());
        sink += cinv.itemCount(bladeSym);
        sink += static_cast<size_t>(cinv.iterator(Inventory::T_Inventory).isValid());
        sink += wobj.hasItems(m->tag(), bladeSym);
        }
      sink += unnamed.chestAddress().size();
    }
    CHECK(sink > 0u);
    CHECK(allocCount == 0u);
    CHECK(allocBytes == 0u);
    for(Interactive* m : dormantMobs)
      CHECK(!WorldMobStateContract::hasContainerLock(*m));
  }

  // Named locked chest with ZEN contents, key, and picklock combination.
  Interactive& lockedChest = addConfiguredMob(
    60010u, "CHEST_LOCKED_A", WorldEntities::Role::Container, WorldEntities::Interaction::Container,
    100.f, 100.f, 100.f, true, "empty_game:test_key", "RLR",
    "gold_coin:7,traveler_blade");
  CHECK(WorldMobStateContract::hasContainerLock(lockedChest));
  CHECK(lockedChest.isContainer() && lockedChest.isLocked() && !lockedChest.isCracked());
  CHECK(lockedChest.keyName() == "empty_game:test_key");
  CHECK(lockedChest.pickLockCode() == "RLR");
  CHECK(lockedChest.startItems() == "gold_coin:7,traveler_blade");
  CHECK(std::as_const(lockedChest).inventory().itemCount(goldSym) == 7u);
  CHECK(std::as_const(lockedChest).inventory().itemCount(bladeSym) == 1u);
  CHECK(wobj.hasItems(lockedChest.tag(), goldSym) == 7u);
  CHECK(lockedChest.needToLockpick(*hero));
  hero->addItem(keySym, 1);
  CHECK(!lockedChest.needToLockpick(*hero));
  hero->delItem(keySym, 1u);
  CHECK(lockedChest.needToLockpick(*hero));
  lockedChest.setAsCracked(true);
  CHECK(!lockedChest.isLocked() && lockedChest.isCracked() && !lockedChest.needToLockpick(*hero));

  // Locked door with key + picklock combination.
  Interactive& lockedDoor = addConfiguredMob(
    60011u, "DOOR_LOCKED_A", WorldEntities::Role::Door, WorldEntities::Interaction::Door,
    120.f, 100.f, 100.f, true, "empty_game:test_key", "LR");
  CHECK(WorldMobStateContract::hasContainerLock(lockedDoor));
  CHECK(lockedDoor.isDoor() && lockedDoor.isLocked() && !lockedDoor.isCracked());
  CHECK(lockedDoor.keyName() == "empty_game:test_key");
  CHECK(lockedDoor.pickLockCode() == "LR");
  CHECK(lockedDoor.needToLockpick(*hero));
  hero->addItem(keySym, 1);
  CHECK(!lockedDoor.needToLockpick(*hero));
  hero->delItem(keySym, 1u);
  lockedDoor.setAsCracked(true);
  CHECK(!lockedDoor.isLocked() && lockedDoor.isCracked() && !lockedDoor.needToLockpick(*hero));

  // Empty named unlocked chests stay dormant until first inventory mutation.
  Interactive& emptyChest = addConfiguredMob(
    60012u, "CHEST_EMPTY_A", WorldEntities::Role::Container, WorldEntities::Interaction::Container,
    140.f, 100.f, 100.f);
  Interactive& emptySavedChest = addConfiguredMob(
    60013u, "CHEST_EMPTY_B", WorldEntities::Role::Container, WorldEntities::Interaction::Container,
    160.f, 100.f, 100.f);
  CHECK(!WorldMobStateContract::hasContainerLock(emptyChest));
  CHECK(!WorldMobStateContract::hasContainerLock(emptySavedChest));
  {
    uint64_t allocCount = 0, allocBytes = 0;
    size_t   cnt = 0;
    {
      ScopedAllocCounter alloc(allocCount, allocBytes);
      cnt += static_cast<size_t>(std::as_const(emptyChest).inventory().isEmpty());
      cnt += wobj.hasItems(emptyChest.tag(), goldSym);
    }
    CHECK(cnt == 1u && allocCount == 0u);
    CHECK(!WorldMobStateContract::hasContainerLock(emptyChest));
  }
  emptyChest.inventory().addItem(goldSym, 3, *world);
  CHECK(WorldMobStateContract::hasContainerLock(emptyChest));
  CHECK(std::as_const(emptyChest).inventory().itemCount(goldSym) == 3u);

  // Non-Startup chest construction preserves startItems() without populating live inventory.
  Interactive& reloadChest = addConfiguredMob(
    60016u, "CHEST_RELOAD_A", WorldEntities::Role::Container, WorldEntities::Interaction::Container,
    180.f, 100.f, 100.f, false, {}, {}, "empty_game:gold_coin:4", {}, false);
  CHECK(WorldMobStateContract::hasContainerLock(reloadChest));
  CHECK(reloadChest.startItems() == "empty_game:gold_coin:4");
  CHECK(std::as_const(reloadChest).inventory().isEmpty());

  // Coincident unnamed chest pair: sharedPlacement transitions cleanly on add & removeInteractive.
  Interactive& coincA = addConfiguredMob(
    60014u, "", WorldEntities::Role::Container, WorldEntities::Interaction::Container,
    300.f, 100.f, 300.f);
  Interactive& coincB = addConfiguredMob(
    60015u, "", WorldEntities::Role::Container, WorldEntities::Interaction::Container,
    300.f, 100.f, 300.f);
  CHECK(WorldMobStateContract::hasContainerLock(coincA) && WorldMobStateContract::hasContainerLock(coincB));
  CHECK(WorldMobStateContract::hasSharedPlacement(coincA) && WorldMobStateContract::hasSharedPlacement(coincB));
  CHECK(coincA.chestAddress() == "CHEST_ENTITY_" + std::to_string(coincA.entityId().raw));
  CHECK(coincB.chestAddress() == "CHEST_ENTITY_" + std::to_string(coincB.entityId().raw));
  CHECK(coincA.chestAddress() != coincB.chestAddress());

  // Save -> mutate in-memory (including non-container lazy inventory write) -> reload round-trip.
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "Interactive Lazy ContainerLock RoundTrip", emptyThumb);
  }

  lockedChest.setAsCracked(false);
  lockedChest.inventory().clear(world->rules(), lockedChest, true);
  CHECK(lockedChest.isLocked() && std::as_const(lockedChest).inventory().isEmpty());

  lockedDoor.setAsCracked(false);
  CHECK(lockedDoor.isLocked());

  emptySavedChest.inventory().addItem(goldSym, 5, *world);
  CHECK(WorldMobStateContract::hasContainerLock(emptySavedChest));
  CHECK(std::as_const(emptySavedChest).inventory().itemCount(goldSym) == 5u);

  bench.inventory().addItem(goldSym, 2, *world);
  CHECK(WorldMobStateContract::hasContainerLock(bench));
  CHECK(std::as_const(bench).inventory().itemCount(goldSym) == 2u);

  {
    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    const auto         hdr = SaveGameHeader::load(fin, nullptr);
    CHECK(hdr.isCompatible());
    world->load(fin);
  }
  hero = session->player();
  CHECK(hero != nullptr);
  if(hero == nullptr)
    return;

  // Non-containers and unlocked plain door that were untouched remain 0-alloc after save/load.
  CHECK(!WorldMobStateContract::hasContainerLock(chair));
  CHECK(!WorldMobStateContract::hasContainerLock(anvil));
  CHECK(!WorldMobStateContract::hasContainerLock(bed));
  CHECK(!WorldMobStateContract::hasContainerLock(ladder));
  CHECK(!WorldMobStateContract::hasContainerLock(unnamed));
  CHECK(!WorldMobStateContract::hasContainerLock(plainDoor));

  // Previously mutated empty chests / non-containers are cleared back to empty by load().
  CHECK(std::as_const(bench).inventory().isEmpty());
  CHECK(std::as_const(emptySavedChest).inventory().isEmpty());

  // Chest and locked door state & contents restored identically.
  CHECK(WorldMobStateContract::hasContainerLock(lockedChest));
  CHECK(!lockedChest.isLocked() && lockedChest.isCracked() && !lockedChest.needToLockpick(*hero));
  CHECK(lockedChest.keyName() == "empty_game:test_key" && lockedChest.pickLockCode() == "RLR");
  CHECK(lockedChest.startItems() == "gold_coin:7,traveler_blade");
  CHECK(std::as_const(lockedChest).inventory().itemCount(goldSym) == 7u);
  CHECK(std::as_const(lockedChest).inventory().itemCount(bladeSym) == 1u);

  CHECK(WorldMobStateContract::hasContainerLock(lockedDoor));
  CHECK(!lockedDoor.isLocked() && lockedDoor.isCracked() && !lockedDoor.needToLockpick(*hero));
  CHECK(lockedDoor.keyName() == "empty_game:test_key" && lockedDoor.pickLockCode() == "LR");

  CHECK(WorldMobStateContract::hasContainerLock(emptyChest));
  CHECK(std::as_const(emptyChest).inventory().itemCount(goldSym) == 3u);

  // Removing one coincident unnamed chest after save/load clears sharedPlacement on the survivor.
  wobj.removeInteractive(&coincB);
  CHECK(!WorldMobStateContract::hasSharedPlacement(coincA));
  CHECK(coincA.chestAddress() == "MOB_300_100_300");

  std::printf("Interactive lazy ContainerLockState: sizeof(Interactive)=%zu B, sizeof(ContainerLockState)=%zu B\n",
              sizeof(Interactive), WorldMobStateContract::containerLockStateBytes());
  }

// 6. Paired A/B/B/A microbenchmarks on dense world (2,000 static Vobs + 1,000 Interactives + 32 routines).
void runPairedBenchmarks(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobStateContract::wobj(*world);

  constexpr size_t kStatics      = 2000;
  constexpr size_t kInteractives = 1000;
  constexpr size_t kSchemes      = 32;

  for(size_t i = 0; i < kStatics; ++i) {
    world->addPlacement(makeStatic(*world, 50000u + static_cast<uint32_t>(i), "PROP_ROCK.3DS",
                                  float(i % 100) * 40.f, 100.f, float(i / 100) * 40.f), true);
    }
  for(size_t i = 0; i < kInteractives; ++i) {
    const std::string mobId = "empty_game:bench_mob_" + std::to_string(i % kSchemes);
    world->addPlacement(WorldFixture::makeMob(*world, 60000u + static_cast<uint32_t>(i), mobId,
                               float(i % 50) * 40.f, 100.f, float(i / 50) * 40.f), true);
    }
  for(size_t i = 0; i < kSchemes; ++i)
    world->setMobRoutine(gtime(0, 0), "SCHEME_" + std::to_string(i), int32_t((i % 2) + 1));

  // Warm up index once before timing steady-state setMobState.
  WorldMobStateContract::callSetMobState(wobj, "SCHEME_0", 0);

  // Benchmark 1: setMobState (indexed vs bypassed placedObjects traversal), A/B/B/A.
  {
    std::vector<double> optUs, baseUs;
    auto runOnce = [&](bool bypass) {
      BypassGuard bg(wobj, bypass, false);
      const auto t0 = Clock::now();
      for(int iter = 0; iter < 32; ++iter) {
        const std::string sc = "SCHEME_" + std::to_string(static_cast<size_t>(iter) % kSchemes);
        WorldMobStateContract::callSetMobState(wobj, sc, iter & 1);
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runOnce(true));
      optUs.push_back(runOnce(false));
      optUs.push_back(runOnce(false));
      baseUs.push_back(runOnce(true));
      }
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH setMobState(vobs=%zu,mobs=%zu,32calls) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                kStatics + kInteractives, kInteractives, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
  }

  // Benchmark 2: resetPositionToTA (indexed O(R+I) vs bypassed O(I*R)), A/B/B/A.
  {
    std::vector<double> optUs, baseUs;
    uint64_t optComps = 0, baseComps = 0;
    auto runOnce = [&](bool bypass, uint64_t& compsOut) {
      ProbeGuard  pg(wobj);
      BypassGuard bg(wobj, false, bypass);
      const auto t0 = Clock::now();
      world->resetPositionToTA();
      const auto t1 = Clock::now();
      compsOut = pg.probe.resetRoutineComparisons;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runOnce(true, baseComps));
      optUs.push_back(runOnce(false, optComps));
      optUs.push_back(runOnce(false, optComps));
      baseUs.push_back(runOnce(true, baseComps));
      }
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    CHECK(baseComps == kInteractives * kSchemes);
    CHECK(optComps < baseComps / 8u);
    std::printf("BENCH resetPositionToTA(mobs=%zu,routines=%zu) baseline_p50=%.1fus comps=%llu | opt_p50=%.1fus comps=%llu | speedup=%.2fx\n",
                kInteractives, kSchemes,
                b.medianUs, static_cast<unsigned long long>(baseComps),
                o.medianUs, static_cast<unsigned long long>(optComps),
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
  }

  // Benchmark 3: Interactive::schemeName() cached vs uncached ContentRegistry::findMob, A/B/B/A.
  {
    std::vector<double> optUs, baseUs;
    size_t sink = 0;
    const auto& reg = world->contentRegistry();
    auto runCached = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 20; ++rep) {
        for(size_t i = 0; i < wobj.mobsiCount(); ++i)
          sink += wobj.mobsi(i).schemeName().size();
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runUncached = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 20; ++rep) {
        for(size_t i = 0; i < wobj.mobsiCount(); ++i) {
          const auto vn = wobj.mobsi(i).vobNameStr();
          if(!vn.empty()) {
            if(const auto* mdef = reg.findMob(vn); mdef != nullptr && !mdef->scheme.empty())
              sink += mdef->scheme.size();
            }
          }
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runUncached());
      optUs.push_back(runCached());
      optUs.push_back(runCached());
      baseUs.push_back(runUncached());
      }
    CHECK(sink > 0u);
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH schemeName(20x%zu) uncached_p50=%.1fus | cached_p50=%.1fus | speedup=%.2fx\n",
                kInteractives, b.medianUs, o.medianUs,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
  }
  std::fflush(stdout);
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  try {
    testContentRegistryMobRevision();

    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-mobstate-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());
    CHECK(cmd.rootPath().empty());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testSchemeNameCachingAndReload(gothic);
    testSetMobStateParityAndIndexing(gothic);
    testResetPositionToTAParityAndSaveLoad(gothic);
    testInteractiveLazyContainerLock(gothic);
    runPairedBenchmarks(gothic);
    testGameSessionHotReloadData(gothic, tmpGuard.path);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-mobstate-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-mobstate-contract: ALL PASSED\n");
  return 0;
  }
