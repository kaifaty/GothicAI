// Headless contract test, allocation/probe audit, save/load parity check, and
// paired 64/1k/10k before/after benchmarks for WorldObjects::mobsiId,
// WorldObjects::itmId, and SaveMobsiIndex (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/spaceindex.h"
#include "world/world.h"
#include "world_placement_fixture.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/ODevice>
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

struct WorldMobsiIdContract final {
  using MobsiIdProbe        = WorldObjects::MobsiIdProbe;
  using SaveMobsiIndex      = WorldObjects::SaveMobsiIndex;
  using SaveMobsiIndexScope = WorldObjects::SaveMobsiIndexScope;

  static WorldObjects&       wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static std::vector<Interactive*>& interactiveObj(WorldObjects& wo) noexcept {
    return wo.interactiveObj;
    }
  static const std::vector<Interactive*>& interactiveObj(const WorldObjects& wo) noexcept {
    return wo.interactiveObj;
    }

  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept {
    return wo.npcArr;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcInvalid(const WorldObjects& wo) noexcept {
    return wo.npcInvalid;
    }

  static void setMobsiIdProbe(const WorldObjects& wo, MobsiIdProbe* probe) noexcept {
    wo.mobsiIdProbe = probe;
    }
  static const SaveMobsiIndex* activeSaveMobsiIndex(const WorldObjects& wo) noexcept {
    return wo.activeSaveMobsiIndex;
    }
  static bool saveMobsiIndexBypass(const WorldObjects& wo) noexcept {
    return wo.saveMobsiIndexBypass;
    }
  static void setSaveMobsiIndexBypass(const WorldObjects& wo, bool bypass) noexcept {
    wo.saveMobsiIndexBypass = bypass;
    }

  static void setCurrentInteract(Npc& npc, Interactive* mob) noexcept {
    npc.currentInteract = mob;
    }
  static Interactive* currentInteract(const Npc& npc) noexcept {
    return npc.currentInteract;
    }

  static bool bindExistingPos0(Interactive& mob, Npc& npc) noexcept {
    for(auto& pos : mob.attPos) {
      if(pos.name == "ZS_POS0") {
        pos.user       = &npc;
        pos.started    = Interactive::Started;
        pos.attachMode = true;
        return true;
        }
      }
    return false;
    }

  static size_t attPosCount(const Interactive& mob) noexcept {
    return mob.attPos.size();
    }
  static Npc* pos0User(const Interactive& mob) noexcept {
    for(const auto& pos : mob.attPos) {
      if(pos.name == "ZS_POS0")
        return pos.user;
      }
    return nullptr;
    }

  static bool interactiveValidSetDirty(const WorldObjects& wo) noexcept {
    return wo.interactiveValidSet.dirty;
    }
  static size_t interactiveValidSetSlots(const WorldObjects& wo) noexcept {
    return wo.interactiveValidSet.slots.size();
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Interactive* baselineValidateInteractive(const WorldObjects& wo, Interactive* def) noexcept {
    return (def != nullptr &&
            std::find(wo.interactiveObj.begin(), wo.interactiveObj.end(), def) != wo.interactiveObj.end())
               ? def
               : nullptr;
    }

  static void addInteractive(WorldObjects& wo, Interactive* obj) {
    wo.addInteractive(obj);
    }
  };

// Static & layout contract checks.
static_assert(!std::is_copy_constructible_v<WorldMobsiIdContract::SaveMobsiIndexScope>);
static_assert(!std::is_copy_assignable_v<WorldMobsiIdContract::SaveMobsiIndexScope>);
static_assert(!std::is_move_constructible_v<WorldMobsiIdContract::SaveMobsiIndexScope>);
static_assert(!std::is_move_assignable_v<WorldMobsiIdContract::SaveMobsiIndexScope>);
static_assert(!std::is_constructible_v<WorldMobsiIdContract::SaveMobsiIndexScope, const WorldObjects&&>);
static_assert(!std::is_constructible_v<WorldMobsiIdContract::SaveMobsiIndexScope, WorldObjects&&>);
#if INTPTR_MAX == INT64_MAX
static_assert(sizeof(WorldMobsiIdContract::SaveMobsiIndex::Entry) == 16);
#if !defined(_MSC_VER) || !defined(_DEBUG)
static_assert(sizeof(WorldMobsiIdContract::SaveMobsiIndex) <= 48);
#endif
#endif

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
  TempDirGuard(TempDirGuard&& other) noexcept : path(std::move(other.path)) {
    other.path.clear();
    }
  TempDirGuard& operator=(TempDirGuard&& other) noexcept {
    if(this != &other) {
      cleanup();
      path = std::move(other.path);
      other.path.clear();
      }
    return *this;
    }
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
    std::string       tmpl = (base / "gothic_world_mobsiid_contract_XXXXXX").string();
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
      fs::path        cand   = base / ("gothic_world_mobsiid_contract_" + std::to_string(suffix));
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
    std::error_code       ec;
    const fs::file_status st = fs::symlink_status(p, ec);
    if(ec || !fs::is_directory(st) || fs::is_symlink(st)) {
      if(!ec && fs::is_directory(st) && !fs::is_symlink(st))
        fs::remove_all(p, ec);
      throw std::runtime_error("Created temp workspace is not a real directory");
      }
    return TempDirGuard(std::move(p));
    }
  };

struct MobsiIdProbeGuard final {
  const WorldObjects&                wobj;
  WorldMobsiIdContract::MobsiIdProbe probe;

  explicit MobsiIdProbeGuard(const WorldObjects& wo) noexcept : wobj(wo) {
    WorldMobsiIdContract::setMobsiIdProbe(wobj, &probe);
    }
  ~MobsiIdProbeGuard() noexcept {
    WorldMobsiIdContract::setMobsiIdProbe(wobj, nullptr);
    }
  MobsiIdProbeGuard(const MobsiIdProbeGuard&)            = delete;
  MobsiIdProbeGuard& operator=(const MobsiIdProbeGuard&) = delete;
  };

struct SaveMobsiIndexBypassGuard final {
  const WorldObjects& wobj;
  bool                prev = false;

  SaveMobsiIndexBypassGuard(const WorldObjects& wo, bool bypass) noexcept
    : wobj(wo), prev(WorldMobsiIdContract::saveMobsiIndexBypass(wo)) {
    WorldMobsiIdContract::setSaveMobsiIndexBypass(wobj, bypass);
    }
  ~SaveMobsiIndexBypassGuard() noexcept {
    WorldMobsiIdContract::setSaveMobsiIndexBypass(wobj, prev);
    }
  SaveMobsiIndexBypassGuard(const SaveMobsiIndexBypassGuard&)            = delete;
  SaveMobsiIndexBypassGuard& operator=(const SaveMobsiIndexBypassGuard&) = delete;
  };

// Fails ODevice::write() once SaveMobsiIndex has been built (or after failAfterBytes)
// so SaveArchive::closeEntry() throws std::runtime_error mid-save without unwinding
// through miniz C frames.
class ThrowingODevice final : public Tempest::ODevice {
  public:
    ThrowingODevice(const WorldMobsiIdContract::MobsiIdProbe& p, size_t failAfter) noexcept
      : probe(p), failAfterBytes(failAfter) {}

    size_t write(const void*, size_t sz) override {
      if(probe.indexBuilds > 0 || bytesWritten >= failAfterBytes) {
        triggered = true;
        return 0;
        }
      bytesWritten += sz;
      return sz;
      }

    bool flush() override { return true; }

    bool didTrigger() const noexcept { return triggered; }

  private:
    const WorldMobsiIdContract::MobsiIdProbe& probe;
    size_t                                    bytesWritten   = 0;
    size_t                                    failAfterBytes = 0;
    bool                                      triggered      = false;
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

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code       ec;
  const fs::file_status outSt = fs::symlink_status(outDir, ec);
  if(ec || !fs::is_directory(outSt) || fs::is_symlink(outSt))
    throw std::runtime_error("Invalid temporary workspace directory: " + outDir.string());

  auto ensureNotSymlink = [](const fs::path& p) {
    std::error_code       stEc;
    const fs::file_status st = fs::symlink_status(p, stEc);
    if(!stEc && fs::is_symlink(st))
      throw std::runtime_error("Refusing symlink path in test workspace: " + p.string());
    };

  const fs::path srcDir = repoRoot / "mods" / "examples" / "empty_game";
  ensureNotSymlink(srcDir);
  for(const auto& entry : fs::recursive_directory_iterator(srcDir, fs::directory_options::skip_permission_denied)) {
    if(entry.is_symlink())
      throw std::runtime_error("Refusing symlink in empty_game template: " + entry.path().string());
    }

  fs::copy(srcDir, outDir, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if(ec)
    throw std::runtime_error("Failed to copy empty_game template: " + ec.message());

  const fs::path dataDir = outDir / "data";
  ensureNotSymlink(dataDir);
  if(!fs::exists(dataDir, ec)) {
    if(ec)
      throw std::runtime_error("Failed to inspect data directory: " + ec.message());
    if(!fs::create_directories(dataDir, ec) || ec)
      throw std::runtime_error("Failed to create data directory: " + ec.message());
    }
  const fs::file_status dataSt = fs::symlink_status(dataDir, ec);
  if(ec || !fs::is_directory(dataSt) || fs::is_symlink(dataSt))
    throw std::runtime_error("Invalid data directory in test workspace: " + dataDir.string());

  const fs::path itemsPath = dataDir / "items.json";
  const fs::path mobsPath  = dataDir / "mobs.json";
  const fs::path modPath   = outDir / "mod.json";
  ensureNotSymlink(itemsPath);
  ensureNotSymlink(mobsPath);
  ensureNotSymlink(modPath);

  {
    std::ofstream itemsOut(itemsPath, std::ios::binary | std::ios::trunc);
    itemsOut << R"({
  "items": [
    {
      "id": "empty_game:traveler_blade",
      "name": "Traveler's Blade",
      "description": "A simple iron blade forged for testing standalone RPG worlds.",
      "category": "weapon_1h",
      "value": 60,
      "damage_total": 25,
      "damage_type": "edge",
      "range": 95,
      "stackable": false
    },
    {
      "id": "empty_game:meadow_herb",
      "name": "Meadow Herb",
      "description": "Restores vitality on the road.",
      "category": "food",
      "value": 12,
      "stackable": true
    }
  ]
}
)";
    if(!itemsOut.good())
      throw std::runtime_error("Failed to write synthetic items.json");
  }

  {
    std::ofstream mobsOut(mobsPath, std::ios::binary | std::ios::trunc);
    mobsOut << R"({
  "mobs": [
    {
      "id": "empty_game:test_anvil",
      "name": "Test Anvil",
      "scheme": "BSANVIL"
    }
  ]
}
)";
    if(!mobsOut.good())
      throw std::runtime_error("Failed to write synthetic mobs.json");
  }

  {
    std::ofstream modOut(modPath, std::ios::binary | std::ios::trunc);
    modOut << R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG Template",
  "description": "Minimal standalone Action-RPG package running on engine-core + engine-rpg with zero Gothic II files.",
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
    if(!modOut.good())
      throw std::runtime_error("Failed to write synthetic mod.json");
  }

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  ensureNotSymlink(outDir / "content");
  ensureNotSymlink(outDir / "content" / "worlds");
  ensureNotSymlink(worldDir);
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

void configureHeadlessCamera(GameSession& session, const Tempest::Vec3& pos) {
  auto& cam = session.camera();
  cam.setViewport(1280, 720);
  cam.setMarvinMode(Camera::M_Free);
  cam.setPosition(pos);
  cam.setAngles(Tempest::PointF{0.f, 0.f});
  }

void populateInteractives(World& world, size_t targetM, uint32_t zenIdBase = 10000u) {
  auto&        wobj     = WorldMobsiIdContract::wobj(world);
  const size_t existing = wobj.mobsiCount();
  for(size_t i = existing; i < targetM; ++i) {
    const float x = -4000.f + float(i % 100) * 80.f;
    const float z = -4000.f + float(i / 100) * 80.f;
    world.addPlacement(WorldFixture::makeMob(world, zenIdBase + static_cast<uint32_t>(i), "empty_game:test_anvil", x, 100.f, z), true);
    }
  CHECK(wobj.mobsiCount() == targetM);
  }

std::unique_ptr<GameSession> createPopulatedSession(Gothic& gothic, size_t targetNpcs, size_t targetMobs,
                                                    uint32_t zenIdBase = 10000u) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return session;

  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});
  populateInteractives(*world, targetMobs, zenIdBase);

  auto& wobj = WorldMobsiIdContract::wobj(*world);
  while(wobj.npcCount() < targetNpcs) {
    const size_t idx = wobj.npcCount();
    const float  dx  = 200.f + float(idx % 64) * 20.f;
    const float  dz  = float(idx / 64) * 20.f;
    Npc*         n   = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{dx, 0.f, dz});
    if(n == nullptr) {
      CHECK(n != nullptr);
      return session;
      }
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }
  CHECK(wobj.npcCount() == targetNpcs);
  return session;
  }

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  double totalMs  = 0.0;
  };

TimingStats summarizeTimingsUs(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  double sumUs = 0.0;
  for(double x : samplesUs)
    sumUs += x;
  stats.totalMs = sumUs * 0.001;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n      = samplesUs.size();
  stats.medianUs      = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

// 1. Thread-local ScopedAllocCounter + MobsiIdProbe zero-build checks.
void testAllocAndProbeZeroBuild(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldMobsiIdContract::wobj(*world);
  CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);

  // Add one world item to verify itmId(nullptr) and real itmId() zero-alloc behavior.
  const size_t bladeSym = world->rules().findSymbolIndex("empty_game:traveler_blade");
  CHECK(bladeSym != size_t(-1));
  Item* testItem = (bladeSym != size_t(-1)) ? world->addItem(bladeSym, Tempest::Vec3{100.f, 100.f, 100.f}) : nullptr;
  CHECK(testItem != nullptr);

  auto verifyNullAndItemZeroAlloc = [&](size_t m) {
    CHECK(wobj.mobsiCount() == m);
    uint64_t count = 0;
    uint64_t bytes = 0;
    {
      ScopedAllocCounter alloc(count, bytes);
      CHECK(wobj.mobsiId(nullptr) == uint32_t(-1));
      CHECK(wobj.itmId(nullptr) == uint32_t(-1));
      if(testItem != nullptr)
        CHECK(wobj.itmId(&testItem->handle()) == 0u);
    }
    CHECK(count == 0);
    CHECK(bytes == 0);

    {
      WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
      ScopedAllocCounter                        alloc(count, bytes);
      for(int i = 0; i < 1000; ++i) {
        CHECK(wobj.mobsiId(nullptr) == uint32_t(-1));
        CHECK(wobj.itmId(nullptr) == uint32_t(-1));
        }
    }
    CHECK(count == 0);
    CHECK(bytes == 0);
    };

  // M = 0
  verifyNullAndItemZeroAlloc(0);

  // M = 1 (<= SmallSaveThreshold)
  populateInteractives(*world, 1);
  {
    uint64_t count = 0;
    uint64_t bytes = 0;
    WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
    ScopedAllocCounter                        alloc(count, bytes);
    CHECK(wobj.mobsiId(nullptr) == uint32_t(-1));
    CHECK(wobj.mobsiId(&wobj.mobsi(0)) == 0u);
    CHECK(count == 0);
    CHECK(bytes == 0);
  }

  // M = 64 (<= SmallSaveThreshold): scope construction + all lookups do 0 allocations.
  populateInteractives(*world, 64);
  verifyNullAndItemZeroAlloc(64);
  {
    uint64_t count = 0;
    uint64_t bytes = 0;
    {
      ScopedAllocCounter                        alloc(count, bytes);
      WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
      for(size_t i = 0; i < 64; ++i)
        CHECK(wobj.mobsiId(&wobj.mobsi(i)) == static_cast<uint32_t>(i));
      CHECK(wobj.mobsiId(nullptr) == uint32_t(-1));
      int stackDummy = 0;
      CHECK(wobj.mobsiId(&stackDummy) == uint32_t(-1));
    }
    CHECK(count == 0);
    CHECK(bytes == 0);
  }

  // M = 1,000 and M = 10,000:
  // - 1,000 nullptr lookups inside SaveMobsiIndexScope -> 0 allocations.
  // - First non-null lookup -> 1 allocation (single vector buffer).
  // - Next 10,000 non-null / nullptr / foreign lookups -> 0 allocations.
  for(const size_t targetM : {size_t(1000), size_t(10000)}) {
    populateInteractives(*world, targetM);
    verifyNullAndItemZeroAlloc(targetM);

    uint64_t buildCount  = 0;
    uint64_t buildBytes  = 0;
    uint64_t steadyCount = 0;
    uint64_t steadyBytes = 0;
    int      dummy       = 0;

    {
      WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
      {
        ScopedAllocCounter alloc(buildCount, buildBytes);
        CHECK(wobj.mobsiId(&wobj.mobsi(targetM - 1)) == static_cast<uint32_t>(targetM - 1));
      }
      {
        ScopedAllocCounter alloc(steadyCount, steadyBytes);
        for(size_t q = 0; q < 10000; ++q) {
          const size_t idx = (q * 131u) % targetM;
          CHECK(wobj.mobsiId(&wobj.mobsi(idx)) == static_cast<uint32_t>(idx));
          }
        CHECK(wobj.mobsiId(nullptr) == uint32_t(-1));
        CHECK(wobj.mobsiId(&dummy) == uint32_t(-1));
      }
    }
    CHECK(buildCount == 1);
    CHECK(buildBytes >= targetM * sizeof(WorldMobsiIdContract::SaveMobsiIndex::Entry));
    CHECK(steadyCount == 0);
    CHECK(steadyBytes == 0);
    }

  // Full WorldObjects::save of 1,000 all-nullptr NPCs (M = 1,000) under MobsiIdProbe:
  // indexBuilds == 0, indexBytes == 0, indexCapacity == 0, visited == 0.
  {
    auto saveSess = createPopulatedSession(gothic, 1000, 1000, 30000u);
    auto* sw      = saveSess->world();
    CHECK(sw != nullptr);
    if(sw != nullptr) {
      auto& swobj = WorldMobsiIdContract::wobj(*sw);
      CHECK(swobj.npcCount() == 1000);
      CHECK(swobj.mobsiCount() == 1000);
      std::vector<uint8_t> bytes;
      {
        MobsiIdProbeGuard  probeGuard(swobj);
        Tempest::MemWriter writer(bytes);
        Serialize          fout(writer);
        fout.setContext(sw);
        swobj.save(fout);
        CHECK(probeGuard.probe.calls >= 1000);
        CHECK(probeGuard.probe.indexBuilds == 0);
        CHECK(probeGuard.probe.indexBytes == 0);
        CHECK(probeGuard.probe.indexCapacity == 0);
        CHECK(probeGuard.probe.visited == 0);
        CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(swobj) == nullptr);
      }
      CHECK(!bytes.empty());
      }
  }
  }

// 2. Edge cases, non-dereferencing sentinels, duplicate-slot first-match, and mid-scope mutation.
void testEdgeCasesAndSentinelParity(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobsiIdContract::wobj(*world);

  // Foreign-world Interactive* sentinel (must never be dereferenced).
  auto foreignSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* foreignWorld  = foreignSession->world();
  CHECK(foreignWorld != nullptr);
  if(foreignWorld == nullptr)
    return;
  populateInteractives(*foreignWorld, 1, 90000u);
  Interactive* foreignMob = &WorldMobsiIdContract::wobj(*foreignWorld).mobsi(0);

  int                   stackDummy   = 123;
  auto                  heapDummy    = std::make_unique<int>(456);
  const void* const     arbitraryPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(0x12345678ULL));

  auto checkAllSentinels = [&](WorldObjects& targetWobj, bool expectBuiltOnLookup) {
    const size_t m = targetWobj.mobsiCount();
    std::vector<uint32_t> indexedIds;
    std::vector<uint32_t> linearIds;

    {
      MobsiIdProbeGuard                         probeGuard(targetWobj);
      probeGuard.probe.recordedIds = &indexedIds;
      WorldMobsiIdContract::SaveMobsiIndexScope scope(targetWobj);
      CHECK(targetWobj.mobsiId(nullptr) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(&stackDummy) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(heapDummy.get()) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(foreignMob) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(arbitraryPtr) == uint32_t(-1));
      for(size_t i = 0; i < m; ++i)
        CHECK(targetWobj.mobsiId(&targetWobj.mobsi(i)) == static_cast<uint32_t>(i));

      if(expectBuiltOnLookup) {
        CHECK(probeGuard.probe.indexBuilds == 1);
        CHECK(probeGuard.probe.indexBytes > 0);
        } else {
        CHECK(probeGuard.probe.indexBuilds == 0);
        CHECK(probeGuard.probe.indexBytes == 0);
        }
    }

    {
      SaveMobsiIndexBypassGuard bypassGuard(targetWobj, true);
      MobsiIdProbeGuard         probeGuard(targetWobj);
      probeGuard.probe.bypassNullFastPath = true;
      probeGuard.probe.recordedIds        = &linearIds;
      WorldMobsiIdContract::SaveMobsiIndexScope scope(targetWobj);
      CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(targetWobj) == nullptr);
      CHECK(targetWobj.mobsiId(nullptr) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(&stackDummy) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(heapDummy.get()) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(foreignMob) == uint32_t(-1));
      CHECK(targetWobj.mobsiId(arbitraryPtr) == uint32_t(-1));
      for(size_t i = 0; i < m; ++i)
        CHECK(targetWobj.mobsiId(&targetWobj.mobsi(i)) == static_cast<uint32_t>(i));
      CHECK(probeGuard.probe.indexBuilds == 0);
    }

    CHECK(indexedIds == linearIds);
    };

  // M = 0, 1, 64 (linear), 65 (hash table built).
  checkAllSentinels(wobj, false);
  populateInteractives(*world, 1);
  checkAllSentinels(wobj, false);
  populateInteractives(*world, 64);
  checkAllSentinels(wobj, false);
  populateInteractives(*world, 65);
  checkAllSentinels(wobj, true);

  // Destroy foreignSession before lookup to ensure mobsiId never dereferences foreignMob.
  foreignSession.reset();
  {
    WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
    CHECK(wobj.mobsiId(foreignMob) == uint32_t(-1));
    CHECK(wobj.mobsiId(arbitraryPtr) == uint32_t(-1));
  }

  // Defensive duplicate pointer test and mid-scope addInteractive invalidation in standalone WorldObjects.
  populateInteractives(*world, 100);
  {
    WorldObjects probeWobj(*world);
    auto&        idx = WorldMobsiIdContract::interactiveObj(probeWobj);
    for(size_t i = 0; i < 80; ++i)
      idx.push_back(&wobj.mobsi(i));
    Interactive* dupPtr = &wobj.mobsi(17);
    idx.push_back(dupPtr); // slot 80 is a synthetic duplicate of slot 17
    for(size_t i = 81; i < 99; ++i)
      idx.push_back(&wobj.mobsi(i));
    CHECK(probeWobj.mobsiCount() == 99);

    uint32_t bypassDupId = uint32_t(-1);
    {
      SaveMobsiIndexBypassGuard bypassGuard(probeWobj, true);
      bypassDupId = probeWobj.mobsiId(dupPtr);
    }
    CHECK(bypassDupId == 17u);

    MobsiIdProbeGuard probeGuard(probeWobj);
    {
      WorldMobsiIdContract::SaveMobsiIndexScope scope(probeWobj);
      CHECK(probeWobj.mobsiId(dupPtr) == 17u);
      CHECK(probeGuard.probe.indexBuilds == 1);

      // Unprobed lookup check for duplicate parity too.
      WorldMobsiIdContract::setMobsiIdProbe(probeWobj, nullptr);
      CHECK(probeWobj.mobsiId(dupPtr) == 17u);
      WorldMobsiIdContract::setMobsiIdProbe(probeWobj, &probeGuard.probe);

      // Mid-scope mutation via addInteractive must invalidate & trigger rebuild on next lookup.
      Interactive* extraMob = &wobj.mobsi(99);
      WorldMobsiIdContract::addInteractive(probeWobj, extraMob);
      CHECK(probeWobj.mobsiCount() == 100);
      const uint32_t extraId = probeWobj.mobsiId(extraMob);
      CHECK(extraId == 99u);
      CHECK(probeGuard.probe.indexBuilds == 2);
    }
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(probeWobj) == nullptr);

    // Verify post-rebuild matches bypassed linear scan outside the active scope.
    {
      SaveMobsiIndexBypassGuard                 bypassGuard(probeWobj, true);
      WorldMobsiIdContract::SaveMobsiIndexScope bypassedScope(probeWobj);
      CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(probeWobj) == nullptr);
      CHECK(probeWobj.mobsiId(&wobj.mobsi(99)) == 99u);
    }
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(probeWobj) == nullptr);
  }
  }

// 3. RAII scope, nesting, bypass, and ThrowingODevice exception unwind.
void testRaiiNestingAndExceptionUnwind(Gothic& gothic) {
  auto session = createPopulatedSession(gothic, 8, 128, 40000u);
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = WorldMobsiIdContract::wobj(*world);
  CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);

  // Nested SaveMobsiIndexScope does not clobber outer scope or leak on exit.
  {
    MobsiIdProbeGuard                         probeGuard(wobj);
    WorldMobsiIdContract::SaveMobsiIndexScope outer(wobj);
    const auto*                               outerPtr = WorldMobsiIdContract::activeSaveMobsiIndex(wobj);
    CHECK(outerPtr != nullptr);
    CHECK(wobj.mobsiId(&wobj.mobsi(0)) == 0u);
    CHECK(probeGuard.probe.indexBuilds == 1);
    {
      WorldMobsiIdContract::SaveMobsiIndexScope inner(wobj);
      CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == outerPtr);
      CHECK(wobj.mobsiId(&wobj.mobsi(127)) == 127u);
      CHECK(probeGuard.probe.indexBuilds == 1);
    }
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == outerPtr);
    CHECK(wobj.mobsiId(&wobj.mobsi(64)) == 64u);
    CHECK(probeGuard.probe.indexBuilds == 1);
  }
  CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);

  // saveMobsiIndexBypass = true prevents scope installation.
  {
    SaveMobsiIndexBypassGuard                 bypassGuard(wobj, true);
    WorldMobsiIdContract::SaveMobsiIndexScope skipped(wobj);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
  }
  CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);

  // Throwing from failing ODevice::write() mid-save unwinds SaveMobsiIndexScope cleanly.
  const auto& arr = WorldMobsiIdContract::npcArr(wobj);
  CHECK(arr.size() >= 2);
  if(arr.size() >= 2) {
    Npc*         npc1 = arr[1].get();
    Interactive* mob0 = &wobj.mobsi(100);
    CHECK(WorldMobsiIdContract::bindExistingPos0(*mob0, *npc1));
    WorldMobsiIdContract::setCurrentInteract(*npc1, mob0);
    }

  {
    MobsiIdProbeGuard probeGuard(wobj);
    ThrowingODevice   dev(probeGuard.probe, 1024 * 1024);
    bool              caught = false;
    try {
      Serialize       fout(dev);
      Tempest::Pixmap emptyThumb;
      session->save(fout, "MobsiId Exception Safety", emptyThumb);
      }
    catch(const std::runtime_error&) {
      caught = true;
      }
    CHECK(caught);
    CHECK(dev.didTrigger());
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
  }

  // Subsequent normal save succeeds cleanly.
  {
    std::vector<uint8_t> bytes;
    Tempest::MemWriter   writer(bytes);
    Serialize            fout(writer);
    Tempest::Pixmap      emptyThumb;
    session->save(fout, "MobsiId Post-Throw Save", emptyThumb);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
    CHECK(!bytes.empty());
  }
  }

// 4. End-to-end GameSession::save / World::load bit-for-bit parity.
void testSaveLoadBitForBitParity(Gothic& gothic) {
  constexpr size_t kMobs       = 100;
  constexpr size_t kValidNpcs  = 24;
  constexpr size_t kInvalidNpc = 6;

  auto session = createPopulatedSession(gothic, kValidNpcs, kMobs, 50000u);
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;
  auto& wobj = WorldMobsiIdContract::wobj(*world);

  // Add npcInvalid entries (which bypass Npc::postValidate() on load).
  for(size_t i = 0; i < kInvalidNpc; ++i) {
    Npc* inv = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_MOBSIID_TEST");
    CHECK(inv != nullptr);
    }
  const auto& arr    = WorldMobsiIdContract::npcArr(wobj);
  const auto& invArr = WorldMobsiIdContract::npcInvalid(wobj);
  CHECK(arr.size() == kValidNpcs);
  CHECK(invArr.size() == kInvalidNpc);

  // Verify every interactive starts with exactly 1 "ZS_POS0" slot in attPos.
  for(size_t m = 0; m < kMobs; ++m)
    CHECK(WorldMobsiIdContract::attPosCount(wobj.mobsi(m)) == 1);

  std::vector<uint32_t> expectedArrMobIds(arr.size(), uint32_t(-1));
  // Mix of nullptr, first (0), middle (kMobs/2), last (kMobs-1), and spread slots for npcArr.
  const size_t assignedArrSlots[] = {
    size_t(-1), // slot 0 (hero): nullptr
    0,          // first interactive
    kMobs - 1,  // last interactive
    kMobs / 2,  // middle interactive
    size_t(-1),
    1,
    17,
    63,
    64,
    65,
    88,
    size_t(-1),
    };
  for(size_t i = 0; i < arr.size(); ++i) {
    size_t mobSlot = size_t(-1);
    if(i < sizeof(assignedArrSlots) / sizeof(assignedArrSlots[0]))
      mobSlot = assignedArrSlots[i];
    else if(i % 2 == 0)
      mobSlot = (i * 3 + 7) % (kMobs - 2) + 2;

    if(mobSlot != size_t(-1)) {
      // Ensure 1 npcArr NPC per interactive slot so ZS_POS0 is unique.
      Interactive* mob = &wobj.mobsi(mobSlot);
      if(WorldMobsiIdContract::pos0User(*mob) == nullptr) {
        CHECK(WorldMobsiIdContract::bindExistingPos0(*mob, *arr[i]));
        CHECK(WorldMobsiIdContract::attPosCount(*mob) == 1);
        WorldMobsiIdContract::setCurrentInteract(*arr[i], mob);
        expectedArrMobIds[i] = static_cast<uint32_t>(mobSlot);
        }
      }
    }

  std::vector<uint32_t> expectedInvMobIds(invArr.size(), uint32_t(-1));
  const size_t assignedInvSlots[] = {
    size_t(-1),
    0,         // shared with npcArr[1]
    kMobs - 1, // shared with npcArr[2]
    kMobs / 2, // shared with npcArr[3]
    kMobs / 2, // shared between two npcInvalid NPCs
    42,
    };
  for(size_t i = 0; i < invArr.size(); ++i) {
    const size_t mobSlot = assignedInvSlots[i];
    if(mobSlot != size_t(-1)) {
      WorldMobsiIdContract::setCurrentInteract(*invArr[i], &wobj.mobsi(mobSlot));
      expectedInvMobIds[i] = static_cast<uint32_t>(mobSlot);
      }
    }

  auto verifyWorldArchivesByteEqual = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    mz_zip_archive za{};
    mz_zip_archive zb{};
    CHECK(mz_zip_reader_init_mem(&za, a.data(), a.size(), 0) != 0);
    CHECK(mz_zip_reader_init_mem(&zb, b.data(), b.size(), 0) != 0);
    const mz_uint numA = mz_zip_reader_get_num_files(&za);
    const mz_uint numB = mz_zip_reader_get_num_files(&zb);
    CHECK(numA > 0);
    CHECK(numA == numB);
    std::string          nameA;
    std::string          nameB;
    std::vector<uint8_t> bufA;
    std::vector<uint8_t> bufB;
    for(mz_uint i = 0; i < std::min(numA, numB); ++i) {
      mz_zip_archive_file_stat stA{};
      mz_zip_archive_file_stat stB{};
      CHECK(mz_zip_reader_file_stat(&za, i, &stA) != 0);
      CHECK(mz_zip_reader_file_stat(&zb, i, &stB) != 0);
      const mz_uint lenA = mz_zip_reader_get_filename(&za, i, nullptr, 0);
      const mz_uint lenB = mz_zip_reader_get_filename(&zb, i, nullptr, 0);
      nameA.assign(lenA, '\0');
      nameB.assign(lenB, '\0');
      if(lenA > 0)
        mz_zip_reader_get_filename(&za, i, nameA.data(), lenA);
      if(lenB > 0)
        mz_zip_reader_get_filename(&zb, i, nameB.data(), lenB);
      CHECK(nameA == nameB);
      CHECK(stA.m_uncomp_size == stB.m_uncomp_size);
      CHECK(stA.m_crc32 == stB.m_crc32);
      bufA.resize(static_cast<size_t>(stA.m_uncomp_size));
      bufB.resize(static_cast<size_t>(stB.m_uncomp_size));
      if(stA.m_uncomp_size > 0) {
        CHECK(mz_zip_reader_extract_to_mem(&za, i, bufA.data(), bufA.size(), 0) != 0);
        CHECK(mz_zip_reader_extract_to_mem(&zb, i, bufB.data(), bufB.size(), 0) != 0);
        CHECK(bufA == bufB);
        }
      }
    mz_zip_reader_end(&za);
    mz_zip_reader_end(&zb);
    };

  // Save #1 (GameSession::save): SaveMobsiIndex active + nullptr fast-path active.
  std::vector<uint8_t>  indexedBytes;
  std::vector<uint32_t> indexedIds;
  {
    MobsiIdProbeGuard probeGuard(wobj);
    probeGuard.probe.recordedIds = &indexedIds;
    Tempest::MemWriter writer(indexedBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "MobsiId Parity Indexed", emptyThumb);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(probeGuard.probe.indexBytes > 0);
    CHECK(probeGuard.probe.indexCapacity > kMobs);
  }

  uint64_t expectedBaselineVisits = 0;
  for(uint32_t id : expectedArrMobIds)
    expectedBaselineVisits += (id == uint32_t(-1)) ? kMobs : (static_cast<uint64_t>(id) + 1u);
  for(uint32_t id : expectedInvMobIds)
    expectedBaselineVisits += (id == uint32_t(-1)) ? kMobs : (static_cast<uint64_t>(id) + 1u);

  // Save #2 (GameSession::save): identical state with saveMobsiIndexBypass = true + bypassNullFastPath = true.
  std::vector<uint8_t>  linearBytes;
  std::vector<uint32_t> linearIds;
  {
    SaveMobsiIndexBypassGuard bypassGuard(wobj, true);
    MobsiIdProbeGuard         probeGuard(wobj);
    probeGuard.probe.bypassNullFastPath = true;
    probeGuard.probe.recordedIds        = &linearIds;
    Tempest::MemWriter writer(linearBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "MobsiId Parity Linear", emptyThumb);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(probeGuard.probe.indexBytes == 0);
    CHECK(linearIds.size() == arr.size() + invArr.size());
    CHECK(probeGuard.probe.visited == expectedBaselineVisits);
  }

  CHECK(!indexedIds.empty());
  CHECK(indexedIds == linearIds);

  // Deterministic World::save byte-for-byte parity (SaveMobsiIndex active vs bypassed linear scan,
  // comparing every ZIP entry payload to avoid wall-clock header/DOS-timestamp variance).
  std::vector<uint8_t>  indexedWorldBytes;
  std::vector<uint32_t> indexedWorldIds;
  {
    MobsiIdProbeGuard probeGuard(wobj);
    probeGuard.probe.recordedIds = &indexedWorldIds;
    Tempest::MemWriter writer(indexedWorldBytes);
    Serialize          fout(writer);
    world->save(fout);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
    CHECK(probeGuard.probe.indexBuilds == 1);
  }

  std::vector<uint8_t>  linearWorldBytes;
  std::vector<uint32_t> linearWorldIds;
  {
    SaveMobsiIndexBypassGuard bypassGuard(wobj, true);
    MobsiIdProbeGuard         probeGuard(wobj);
    probeGuard.probe.bypassNullFastPath = true;
    probeGuard.probe.recordedIds        = &linearWorldIds;
    Tempest::MemWriter writer(linearWorldBytes);
    Serialize          fout(writer);
    world->save(fout);
    CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(wobj) == nullptr);
    CHECK(probeGuard.probe.indexBuilds == 0);
  }

  CHECK(indexedWorldIds == indexedIds);
  CHECK(indexedWorldIds == linearWorldIds);
  verifyWorldArchivesByteEqual(indexedWorldBytes, linearWorldBytes);
  session.reset();

  // Reload into a pre-populated target GameSession that has the exact same M interactive placements.
  auto targetSession = createPopulatedSession(gothic, 1, kMobs, 50000u);
  auto* targetWorld  = targetSession->world();
  CHECK(targetWorld != nullptr);
  if(targetWorld == nullptr)
    return;
  auto& twobj = WorldMobsiIdContract::wobj(*targetWorld);
  for(size_t m = 0; m < kMobs; ++m) {
    CHECK(WorldMobsiIdContract::attPosCount(twobj.mobsi(m)) == 1);
    CHECK(WorldMobsiIdContract::pos0User(twobj.mobsi(m)) == nullptr);
    }

  {
    Tempest::MemReader reader(indexedBytes);
    Serialize          fin(reader);
    const auto         hdr = SaveGameHeader::load(fin, nullptr);
    CHECK(hdr.isCompatible());
    targetWorld->load(fin);
  }

  CHECK(WorldMobsiIdContract::activeSaveMobsiIndex(twobj) == nullptr);
  CHECK(twobj.mobsiCount() == kMobs);
  const auto& rArr = WorldMobsiIdContract::npcArr(twobj);
  const auto& rInv = WorldMobsiIdContract::npcInvalid(twobj);
  CHECK(rArr.size() == expectedArrMobIds.size());
  CHECK(rInv.size() == expectedInvMobIds.size());

  for(size_t i = 0; i < std::min(rArr.size(), expectedArrMobIds.size()); ++i) {
    Interactive* restoredMob = WorldMobsiIdContract::currentInteract(*rArr[i]);
    const uint32_t gotId     = targetWorld->mobsiId(restoredMob);
    CHECK(gotId == expectedArrMobIds[i]);
    if(expectedArrMobIds[i] != uint32_t(-1)) {
      CHECK(restoredMob != nullptr);
      if(restoredMob != nullptr) {
        CHECK(restoredMob->isAttached(*rArr[i]));
        CHECK(WorldMobsiIdContract::attPosCount(*restoredMob) == 1);
        }
      } else {
      CHECK(restoredMob == nullptr);
      }
    }

  for(size_t i = 0; i < std::min(rInv.size(), expectedInvMobIds.size()); ++i) {
    Interactive* restoredMob = WorldMobsiIdContract::currentInteract(*rInv[i]);
    CHECK(targetWorld->mobsiId(restoredMob) == expectedInvMobIds[i]);
    }
  }

// 5. Paired before/after microbenchmarks (N = 64, 1k, 10k).
void runPairedBenchmarks(Gothic& gothic, size_t targetN) {
  auto session = createPopulatedSession(gothic, targetN, targetN, 100000u);
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto&       wobj = WorldMobsiIdContract::wobj(*world);
  const auto& arr  = WorldMobsiIdContract::npcArr(wobj);
  CHECK(arr.size() == targetN);
  CHECK(wobj.mobsiCount() == targetN);

  constexpr size_t kSaveWarmup   = 1;
  const size_t     saveRounds    = (targetN <= 64) ? 10 : ((targetN <= 1000) ? 5 : 2);
  constexpr size_t kLookupWarmup = 3;
  const size_t     lookupRounds  = (targetN <= 1000) ? 20 : 5;

  std::vector<const void*> queries(targetN, nullptr);
  std::vector<uint8_t>     saveBytes;
  saveBytes.reserve(targetN * 512);

  auto configureActiveFraction = [&](size_t activePct) {
    for(size_t i = 0; i < targetN; ++i) {
      const bool active = (activePct == 100) ? true : (activePct > 0 && (i % 10u) == 0u);
      if(active) {
        Interactive* mob = &wobj.mobsi(i);
        queries[i]       = mob;
        WorldMobsiIdContract::setCurrentInteract(*arr[i], mob);
        } else {
        queries[i] = nullptr;
        WorldMobsiIdContract::setCurrentInteract(*arr[i], nullptr);
        }
      }
    };

  auto runMode = [&](const char* caseLabel, size_t activePct, bool baseline) {
    SaveMobsiIndexBypassGuard bypassGuard(wobj, baseline);

    // (a) Probed lookup pass (measures visited, indexBuilds, indexBytes, and baseline bypassNullFastPath timing).
    uint64_t            lookupVisited = 0;
    uint64_t            lookupBuilds  = 0;
    uint64_t            lookupBytes   = 0;
    uint32_t            lookupSinkAcc = 0;
    std::vector<double> lookupProbedSamplesUs;
    lookupProbedSamplesUs.reserve(lookupRounds);
    for(size_t r = 0; r < kLookupWarmup + lookupRounds; ++r) {
      MobsiIdProbeGuard probeGuard(wobj);
      probeGuard.probe.bypassNullFastPath = baseline;
      const auto t0                       = Clock::now();
      {
        WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
        for(const void* q : queries)
          lookupSinkAcc ^= wobj.mobsiId(q);
      }
      const auto t1 = Clock::now();
      if(r >= kLookupWarmup) {
        lookupProbedSamplesUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        lookupVisited = probeGuard.probe.visited;
        lookupBuilds  = probeGuard.probe.indexBuilds;
        lookupBytes   = probeGuard.probe.indexBytes;
        }
      }
    const TimingStats lookupProbedStats = summarizeTimingsUs(lookupProbedSamplesUs);

    // (b) Clean unprobed lookup pass (measures median/p95 us + ScopedAllocCounter allocCount).
    uint64_t            lookupAllocCount = 0;
    std::vector<double> lookupCleanSamplesUs;
    lookupCleanSamplesUs.reserve(lookupRounds);
    for(size_t r = 0; r < kLookupWarmup + lookupRounds; ++r) {
      uint64_t   allocCount = 0;
      uint64_t   allocBytes = 0;
      const auto t0         = Clock::now();
      {
        ScopedAllocCounter                        alloc(allocCount, allocBytes);
        WorldMobsiIdContract::SaveMobsiIndexScope scope(wobj);
        for(const void* q : queries)
          lookupSinkAcc ^= wobj.mobsiId(q);
      }
      const auto t1 = Clock::now();
      if(r >= kLookupWarmup) {
        lookupCleanSamplesUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        lookupAllocCount = std::max(lookupAllocCount, allocCount);
        }
      }
    volatile uint32_t sink = lookupSinkAcc;
    (void)sink;
    const TimingStats lookupCleanStats = summarizeTimingsUs(lookupCleanSamplesUs);

    // (c) Probed WorldObjects::save pass (measures visited, indexBuilds, indexBytes, and baseline bypassNullFastPath timing).
    uint64_t            saveVisited  = 0;
    uint64_t            saveBuilds   = 0;
    uint64_t            saveIdxBytes = 0;
    std::vector<double> saveProbedSamplesUs;
    std::vector<double> saveMobsiIdSamplesUs;
    saveProbedSamplesUs.reserve(saveRounds);
    saveMobsiIdSamplesUs.reserve(saveRounds);
    for(size_t r = 0; r < kSaveWarmup + saveRounds; ++r) {
      saveBytes.clear();
      MobsiIdProbeGuard probeGuard(wobj);
      probeGuard.probe.bypassNullFastPath = baseline;
      const auto t0                       = Clock::now();
      {
        Tempest::MemWriter writer(saveBytes);
        Serialize          fout(writer);
        fout.setContext(world);
        wobj.save(fout);
      }
      const auto t1 = Clock::now();
      if(r >= kSaveWarmup) {
        saveProbedSamplesUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        saveMobsiIdSamplesUs.push_back(static_cast<double>(probeGuard.probe.elapsedNs) * 0.001);
        saveVisited  = probeGuard.probe.visited;
        saveBuilds   = probeGuard.probe.indexBuilds;
        saveIdxBytes = probeGuard.probe.indexBytes;
        }
      }
    const TimingStats saveProbedStats  = summarizeTimingsUs(saveProbedSamplesUs);
    const TimingStats saveMobsiIdStats = summarizeTimingsUs(saveMobsiIdSamplesUs);

    if(!baseline && activePct == 0) {
      CHECK(lookupVisited == 0);
      CHECK(lookupBuilds == 0);
      CHECK(lookupAllocCount == 0);
      CHECK(saveVisited == 0);
      CHECK(saveBuilds == 0);
      CHECK(saveIdxBytes == 0);
      }
    if(baseline && activePct == 0) {
      CHECK(lookupVisited == static_cast<uint64_t>(targetN) * targetN);
      CHECK(saveVisited == static_cast<uint64_t>(targetN) * targetN);
      }

    // (d) Clean unprobed WorldObjects::save pass (measures median/p95 us without probe overhead).
    std::vector<double> saveCleanSamplesUs;
    saveCleanSamplesUs.reserve(saveRounds);
    for(size_t r = 0; r < kSaveWarmup + saveRounds; ++r) {
      saveBytes.clear();
      const auto t0 = Clock::now();
      {
        Tempest::MemWriter writer(saveBytes);
        Serialize          fout(writer);
        fout.setContext(world);
        wobj.save(fout);
      }
      const auto t1 = Clock::now();
      if(r >= kSaveWarmup)
        saveCleanSamplesUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      }
    const TimingStats saveCleanStats = summarizeTimingsUs(saveCleanSamplesUs);

    std::printf("BENCH %s variant=%s N=%zu active_pct=%zu "
                "lookup_probed_us_median=%.3f lookup_probed_us_p95=%.3f "
                "lookup_clean_us_median=%.3f lookup_clean_us_p95=%.3f "
                "lookup_visited=%llu lookup_builds=%llu lookup_bytes=%llu lookup_alloc=%llu "
                "save_mobsiid_us_median=%.3f save_probed_us_median=%.3f save_probed_us_p95=%.3f "
                "save_clean_us_median=%.3f save_clean_us_p95=%.3f "
                "save_visited=%llu save_builds=%llu save_bytes=%llu\n",
                caseLabel,
                baseline ? "baseline" : "optimized",
                targetN,
                activePct,
                lookupProbedStats.medianUs,
                lookupProbedStats.p95Us,
                lookupCleanStats.medianUs,
                lookupCleanStats.p95Us,
                static_cast<unsigned long long>(lookupVisited),
                static_cast<unsigned long long>(lookupBuilds),
                static_cast<unsigned long long>(lookupBytes),
                static_cast<unsigned long long>(lookupAllocCount),
                saveMobsiIdStats.medianUs,
                saveProbedStats.medianUs,
                saveProbedStats.p95Us,
                saveCleanStats.medianUs,
                saveCleanStats.p95Us,
                static_cast<unsigned long long>(saveVisited),
                static_cast<unsigned long long>(saveBuilds),
                static_cast<unsigned long long>(saveIdxBytes));
    };

  struct BenchCase final {
    const char* label;
    size_t      activePct;
    };
  const BenchCase cases[] = {
    {"mobsiid_all_null", 0},
    {"mobsiid_10pct_active", 10},
    {"mobsiid_100pct_active", 100},
    };
  for(const auto& c : cases) {
    configureActiveFraction(c.activePct);
    runMode(c.label, c.activePct, true);
    runMode(c.label, c.activePct, false);
    }

  // O(1) WorldObjects::validateInteractive contract (<= 64 linear vs > 64 hash, 0-alloc steady state,
  // addInteractive invalidation, dangling/bogus safety) + paired A/B/B/A benchmark.
  {
    auto& mobs = WorldMobsiIdContract::interactiveObj(wobj);
    CHECK(!mobs.empty());
    Interactive* bogusMob = reinterpret_cast<Interactive*>(uintptr_t(0xDEADBEE0u));
    CHECK(wobj.validateInteractive(nullptr) == nullptr);
    CHECK(wobj.validateInteractive(bogusMob) == nullptr);
    CHECK(wobj.validateInteractive(mobs.front()) == mobs.front());
    CHECK(wobj.validateInteractive(mobs.back()) == mobs.back());

    if(mobs.size() <= 64) {
      CHECK(WorldMobsiIdContract::interactiveValidSetSlots(wobj) == 0);
      } else {
      CHECK(!WorldMobsiIdContract::interactiveValidSetDirty(wobj));
      CHECK(WorldMobsiIdContract::interactiveValidSetSlots(wobj) > mobs.size());
      }

    // Steady-state 0-alloc verification.
    uint64_t valAllocCnt = 0, valAllocByt = 0;
    {
      ScopedAllocCounter ac(valAllocCnt, valAllocByt);
      CHECK(wobj.validateInteractive(mobs.front()) == mobs.front());
      CHECK(wobj.validateInteractive(mobs[mobs.size() / 2]) == mobs[mobs.size() / 2]);
      CHECK(wobj.validateInteractive(mobs.back()) == mobs.back());
      CHECK(wobj.validateInteractive(nullptr) == nullptr);
      CHECK(wobj.validateInteractive(bogusMob) == nullptr);
      }
    CHECK(valAllocCnt == 0 && valAllocByt == 0);

    // Mid-session addInteractive must invalidate warm interactiveValidSet and expose the newly added mob.
    if(mobs.size() > 64) {
      const size_t beforeCount = mobs.size();
      world->addPlacement(
        WorldFixture::makeMob(*world, 900000u + static_cast<uint32_t>(beforeCount), "empty_game:test_anvil", 10.f, 100.f, 10.f),
        true);
      CHECK(mobs.size() == beforeCount + 1);
      CHECK(WorldMobsiIdContract::interactiveValidSetDirty(wobj));
      Interactive* addedMob = mobs.back();
      CHECK(wobj.validateInteractive(addedMob) == addedMob);
      CHECK(!WorldMobsiIdContract::interactiveValidSetDirty(wobj));
      }

    // Paired A/B/B/A benchmark for N > 64.
    if(mobs.size() > 64) {
      constexpr size_t QBatch = 256;
      const size_t valRounds = (targetN <= 1000) ? 80 : 40;
      std::vector<Interactive*> queries;
      queries.reserve(QBatch);
      for(size_t q = 0; q < QBatch; ++q) {
        if((q & 3u) == 3u)
          queries.push_back(bogusMob);
        else
          queries.push_back(mobs[(mobs.size() - 1u) - (q * 17u) % mobs.size()]);
        }

      volatile uint64_t valSink = 0;
      std::vector<double> beforeUs, afterUs;
      beforeUs.reserve(valRounds);
      afterUs.reserve(valRounds);
      for(size_t r = 0; r < valRounds; ++r) {
        auto runBefore = [&]() {
          const auto t0 = Clock::now();
          uint64_t hits = 0;
          for(Interactive* q : queries)
            hits += (WorldMobsiIdContract::baselineValidateInteractive(wobj, q) != nullptr) ? 1u : 0u;
          const auto t1 = Clock::now();
          valSink = hits;
          beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
          };
        auto runAfter = [&]() {
          const auto t0 = Clock::now();
          uint64_t hits = 0;
          for(Interactive* q : queries)
            hits += (wobj.validateInteractive(q) != nullptr) ? 1u : 0u;
          const auto t1 = Clock::now();
          valSink = hits;
          afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
          };
        if((r & 1u) == 0u) {
          runBefore();
          runAfter();
          } else {
          runAfter();
          runBefore();
          }
        }
      (void)valSink;
      const TimingStats bStats = summarizeTimingsUs(beforeUs);
      const TimingStats aStats = summarizeTimingsUs(afterUs);
      std::printf("BENCH validate_interactive_256q N=%zu rounds=%zu "
                  "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                  mobs.size(), valRounds, bStats.medianUs, bStats.p95Us, aStats.medianUs, aStats.p95Us);
      }
    }
  std::fflush(stdout);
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
      "gothic-world-mobsiid-contract",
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

    testAllocAndProbeZeroBuild(gothic);
    testEdgeCasesAndSentinelParity(gothic);
    testRaiiNestingAndExceptionUnwind(gothic);
    testSaveLoadBitForBitParity(gothic);

    std::printf("BENCH memory sizeof_entry=%zu sizeof_save_mobsi_index=%zu sizeof_world_objects=%zu\n",
                sizeof(WorldMobsiIdContract::SaveMobsiIndex::Entry),
                sizeof(WorldMobsiIdContract::SaveMobsiIndex),
                sizeof(WorldObjects));
    std::fflush(stdout);

    for(const size_t targetN : {size_t(64), size_t(1000), size_t(10000)})
      runPairedBenchmarks(gothic, targetN);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-mobsiid-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-mobsiid-contract: ALL PASSED\n");
  return 0;
  }
