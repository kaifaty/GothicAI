// Headless contract test, allocation/bijection audit, differential fuzz parity vs
// pre-edit linear oracle, and paired A/B/B/A microbenchmarks for:
//   - MobReservations O(1) reservation & scheme-bucketed waiter indexes
//   - Interactive::isAvailable() single-pass attPos scan
// (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/rpgvocabulary.h"
#include "gothic.h"
#include "resources.h"
#include "world/activityevents.h"
#include "world/mobreservations.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world_placement_fixture.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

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
#include <unordered_set>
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

// Static trait checks.
static_assert(!std::is_copy_constructible_v<MobReservations>);
static_assert(!std::is_copy_assignable_v<MobReservations>);
static_assert(!std::is_move_constructible_v<MobReservations>);
static_assert(!std::is_move_assignable_v<MobReservations>);

struct MobReservationsContract final {
  static WorldObjects&       wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static size_t reservationCount(const MobReservations& mr) noexcept { return mr.reservations.size(); }
  static size_t byOwnerCount(const MobReservations& mr) noexcept { return mr.byOwner.size(); }
  static size_t byMobCount(const MobReservations& mr) noexcept { return mr.byMob.size(); }
  static size_t waiterCount(const MobReservations& mr) noexcept { return mr.waiterByNpc.size(); }
  static size_t waiterBucketCount(const MobReservations& mr) noexcept { return mr.waitersByScheme.size(); }

  static bool checkInvariants(const MobReservations& mr) {
    if(mr.reservations.size() != mr.byOwner.size() || mr.reservations.size() != mr.byMob.size())
      return false;
    for(size_t i = 0; i < mr.reservations.size(); ++i) {
      const auto& r = mr.reservations[i];
      if(r.owner == nullptr || r.mob == nullptr)
        return false;
      const auto oit = mr.byOwner.find(r.owner);
      const auto mit = mr.byMob.find(r.mob);
      if(oit == mr.byOwner.end() || oit->second != i)
        return false;
      if(mit == mr.byMob.end() || mit->second != i)
        return false;
      }

    size_t bucketSum = 0;
    for(const auto& [scheme, npcs] : mr.waitersByScheme) {
      bucketSum += npcs.size();
      for(size_t slot = 0; slot < npcs.size(); ++slot) {
        const Npc* npc = npcs[slot];
        if(npc == nullptr)
          return false;
        const auto wit = mr.waiterByNpc.find(npc);
        if(wit == mr.waiterByNpc.end())
          return false;
        if(wit->second.schemeKey != &scheme || wit->second.bucket != &npcs || wit->second.slot != slot)
          return false;
        }
      }
    return bucketSum == mr.waiterByNpc.size();
    }

  static void callFreed(MobReservations& mr, const Interactive& mob) {
    mr.freed(mob);
    }

  static void setupNpcActivity(Npc& npc, const ActivityEvents::Record* rec, ActivityEvents::Stage stage) noexcept {
    npc.activityEvents.activity = rec;
    npc.activityEvents.stage    = stage;
    npc.activityEvents.pending  = 0;
    }

  static uint16_t pendingWakes(const Npc& npc) noexcept {
    return npc.activityEvents.pending;
    }

  static void clearPendingWakes(Npc& npc) noexcept {
    npc.activityEvents.pending = 0;
    }

  static void setAttPosSlots(Interactive& mob, const std::vector<std::pair<std::string, Npc*>>& slots) {
    mob.attPos.clear();
    mob.attPos.reserve(slots.size());
    for(const auto& [name, user] : slots) {
      Interactive::Pos p;
      p.name       = name;
      p.user       = user;
      p.nodeId     = size_t(-1);
      p.attachMode = (user != nullptr);
      p.started    = (user != nullptr) ? Interactive::Started : Interactive::NotStarted;
      mob.attPos.push_back(std::move(p));
      }
    }

  static bool baselineIsAvailable(const Interactive& mob) noexcept {
    for(const auto& i : mob.attPos)
      if(i.user != nullptr)
        return false;
    return mob.findFreePos() != nullptr;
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

// Exact pre-optimization linear MobReservations reference oracle for differential parity & benchmarks.
class BaselineMobReservations final {
  public:
    explicit BaselineMobReservations(World& w) : world(w) {}

    bool isFree(const Interactive& mob, const Npc& npc) const {
      if(!mob.isAvailable())
        return false;
      for(const auto& r : reservations)
        if(r.mob == &mob)
          return r.owner == &npc;
      return true;
      }

    Interactive* reserved(const Npc& npc) const {
      for(const auto& r : reservations)
        if(r.owner == &npc)
          return r.mob;
      return nullptr;
      }

    bool reserve(Npc& npc, Interactive& mob) {
      if(!isFree(mob, npc))
        return false;
      auto until = world.time();
      until.addMilis(ActivityEvents::ReservationMs);
      for(auto& r : reservations)
        if(r.owner == &npc && r.mob == &mob) {
          r.until = until;
          return true;
          }
      release(npc);
      reservations.push_back({&npc, &mob, until});
      return true;
      }

    void release(const Npc& npc) {
      for(size_t i = 0; i < reservations.size(); ++i)
        if(reservations[i].owner == &npc) {
          drop(i);
          return;
          }
      }

    void attached(Npc& npc, Interactive& mob) {
      auto& st = ActivityEvents::stats();
      if(mob.userCount() > 1)
        ++st.doubled;
      for(size_t i = 0; i < reservations.size();) {
        auto& r = reservations[i];
        if(r.mob == &mob && r.owner == &npc) {
          reservations.erase(reservations.begin() + int(i));
          continue;
          }
        if(r.mob == &mob) {
          auto* owner = r.owner;
          reservations.erase(reservations.begin() + int(i));
          owner->loseActivityReservation();
          continue;
          }
        if(r.owner == &npc) {
          drop(i);
          continue;
          }
        ++i;
        }
      npc.wakeActivity(ActivityEvents::Attached);
      }

    void detached(Npc& npc, Interactive& mob) {
      freed(mob);
      npc.wakeActivity(ActivityEvents::Detached);
      }

    void wait(Npc& npc, std::string_view scheme) {
      unwait(npc);
      waiters.push_back({&npc, std::string(scheme)});
      }

    void unwait(const Npc& npc) {
      waiters.erase(std::remove_if(waiters.begin(), waiters.end(),
                                   [&npc](const Waiter& w) { return w.npc == &npc; }),
                    waiters.end());
      }

    void freed(const Interactive& mob) {
      const float dist = MOBSI_SEARCH_DISTANCE;
      for(auto& w : waiters)
        if(mob.checkMobName(w.scheme) && w.npc->qDistTo(mob) < dist * dist)
          w.npc->wakeActivity(ActivityEvents::Freed);
      }

    void tick() {
      if(reservations.empty())
        return;
      audit(false);
      const auto now = world.time();
      for(size_t i = 0; i < reservations.size();) {
        if(now < reservations[i].until) {
          ++i;
          continue;
          }
        ++ActivityEvents::stats().expired;
        auto* owner = reservations[i].owner;
        drop(i);
        owner->loseActivityReservation();
        }
      }

    void audit(bool final) {
      std::unordered_set<const Npc*> present;
      if(final)
        for(uint32_t i = 0; i < world.npcCount(); ++i)
          present.insert(world.npcById(i));
      auto& st = ActivityEvents::stats();
      for(size_t i = 0; i < reservations.size();) {
        const auto& r = reservations[i];
        if(final && !present.contains(r.owner)) {
          ++st.ownerless;
          ++i;
          continue;
          }
        const bool held = !r.owner->isDead() && r.owner->activityStage() == ActivityEvents::Stage::Attach;
        if(r.mob->userCount() > 0 && !r.mob->isAttached(*r.owner))
          ++st.doubled;
        if(!held)
          ++st.ownerless;
        if(held || final) {
          ++i;
          continue;
          }
        drop(i);
        }
      }

    size_t reservationCount() const noexcept { return reservations.size(); }
    size_t waiterCount() const noexcept { return waiters.size(); }

  private:
    struct Reservation {
      Npc*         owner = nullptr;
      Interactive* mob   = nullptr;
      gtime        until;
      };
    struct Waiter {
      Npc*        npc = nullptr;
      std::string scheme;
      };
    void drop(size_t i) {
      const auto* mob = reservations[i].mob;
      reservations.erase(reservations.begin() + int(i));
      freed(*mob);
      }

    World&                   world;
    std::vector<Reservation> reservations;
    std::vector<Waiter>      waiters;
  };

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
    std::string       tmpl = (base / "gothic_world_mobreservations_contract_XXXXXX").string();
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
      fs::path        cand   = base / ("gothic_world_mobreservations_contract_" + std::to_string(suffix));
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
    }
  ]
}
)";
  }

  {
    std::ofstream mobsOut(dataDir / "mobs.json", std::ios::binary | std::ios::trunc);
    mobsOut << "{\n  \"mobs\": [\n";
    for(int i = 0; i < 32; ++i) {
      if(i > 0)
        mobsOut << ",\n";
      mobsOut << "    { \"id\": \"empty_game:mob_s" << i
              << "\", \"name\": \"Mob" << i
              << "\", \"scheme\": \"SCHEME_" << i << "\" }";
      }
    mobsOut << "\n  ]\n}\n";
  }

  {
    std::ofstream modOut(outDir / "mod.json", std::ios::binary | std::ios::trunc);
    modOut << R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG Template",
  "description": "Minimal standalone package for world_mobreservations_contract.",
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

// 1. Exhaustive single-pass Interactive::isAvailable() parity & 0-alloc check.
void testInteractiveIsAvailable(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  world->addPlacement(WorldFixture::makeMob(*world, 10001u, "empty_game:mob_s0", 0.f, 100.f, 0.f), true);
  Interactive& mob = MobReservationsContract::wobj(*world).mobsi(0);

  const std::vector<std::vector<std::pair<std::string, Npc*>>> cases = {
    {},
    {{"ZS_RIGHTHAND", nullptr}},
    {{"ZS_RIGHTHAND", nullptr}, {"ZS_OTHER", nullptr}},
    {{"ZS_POS0", nullptr}},
    {{"ZS_POS0_FRONT", nullptr}},
    {{"ZS_POS0_DIST", nullptr}},
    {{"ZS_RIGHTHAND", nullptr}, {"ZS_POS1_BACK", nullptr}},
    {{"ZS_POS0", nullptr}, {"ZS_POS1", nullptr}, {"ZS_POS2", nullptr}},
    {{"ZS_POS0", hero}},
    {{"ZS_POS0", nullptr}, {"ZS_POS1", hero}},
    {{"ZS_POS0", hero}, {"ZS_POS1", nullptr}},
    {{"ZS_RIGHTHAND", hero}, {"ZS_POS0", nullptr}},
    {{"ZS_POS0", nullptr}, {"ZS_RIGHTHAND", hero}, {"ZS_POS1", nullptr}},
    {{"ZS_RIGHTHAND", nullptr}, {"ZS_POS0", nullptr}, {"ZS_POS1", nullptr}, {"ZS_POS2", hero}},
    };

  for(const auto& slots : cases) {
    MobReservationsContract::setAttPosSlots(mob, slots);
    const bool got  = mob.isAvailable();
    const bool want = MobReservationsContract::baselineIsAvailable(mob);
    CHECK(got == want);
    }

  // Zero-alloc check across 10k calls.
  MobReservationsContract::setAttPosSlots(mob, {
    {"ZS_RIGHTHAND", nullptr}, {"ZS_POS0_FRONT", nullptr}, {"ZS_POS1_BACK", nullptr}, {"ZS_POS2", nullptr}
    });
  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;
  size_t   availHits  = 0;
  {
    ScopedAllocCounter alloc(allocCount, allocBytes);
    for(int i = 0; i < 10000; ++i)
      availHits += static_cast<size_t>(mob.isAvailable());
  }
  CHECK(availHits == 10000u);
  CHECK(allocCount == 0u);
  CHECK(allocBytes == 0u);
  }

// 2. Unit & edge-case tests for MobReservations state transitions, bijection invariants, and 0-alloc steady state.
void testMobReservationsCoreAndEdgeCases(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  // Create 6 NPCs (4 near origin, 1 far beyond MOBSI_SEARCH_DISTANCE, plus hero) and 4 Interactives.
  std::vector<Npc*> npcs;
  for(int i = 0; i < 4; ++i) {
    Npc* n = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{float(i) * 50.f, 100.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  Npc* farNpc = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{float(MOBSI_SEARCH_DISTANCE) + 500.f, 100.f, 0.f});
  CHECK(farNpc != nullptr);
  if(npcs.size() < 4 || farNpc == nullptr)
    return;

  world->addPlacement(WorldFixture::makeMob(*world, 20001u, "empty_game:mob_s0", 0.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 20002u, "empty_game:mob_s0", 20.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 20003u, "empty_game:mob_s1", 40.f, 100.f, 0.f), true);
  world->addPlacement(WorldFixture::makeMob(*world, 20004u, "empty_game:mob_s2", 60.f, 100.f, 0.f), true);

  auto&        wobj = MobReservationsContract::wobj(*world);
  Interactive& m0a  = wobj.mobsi(0); // SCHEME_0
  Interactive& m0b  = wobj.mobsi(1); // SCHEME_0
  Interactive& m1   = wobj.mobsi(2); // SCHEME_1
  Interactive& m2   = wobj.mobsi(3); // SCHEME_2

  ActivityEvents::Record dummyRec{};
  for(Npc* n : npcs)
    MobReservationsContract::setupNpcActivity(*n, &dummyRec, ActivityEvents::Stage::Attach);
  MobReservationsContract::setupNpcActivity(*farNpc, &dummyRec, ActivityEvents::Stage::Wait);

  MobReservations& mr = world->mobReservations();
  CHECK(MobReservationsContract::checkInvariants(mr));

  // Empty fast paths: 0 allocations.
  {
    uint64_t allocCount = 0;
    uint64_t allocBytes = 0;
    {
      ScopedAllocCounter alloc(allocCount, allocBytes);
      CHECK(mr.isFree(m0a, *npcs[0]));
      CHECK(mr.reserved(*npcs[0]) == nullptr);
      mr.release(*npcs[0]);
      mr.unwait(*npcs[0]);
      mr.tick();
      mr.audit(false);
      mr.audit(true);
      MobReservationsContract::callFreed(mr, m0a);
    }
    CHECK(allocCount == 0u);
    CHECK(allocBytes == 0u);
  }

  // Reserve, re-reserve same mob (0 allocs, no Freed wake), conflict, replace (fires Freed wake).
  session->setTime(gtime(8, 0));
  CHECK(mr.reserve(*npcs[0], m0a));
  CHECK(MobReservationsContract::checkInvariants(mr));
  CHECK(mr.reserved(*npcs[0]) == &m0a);
  CHECK(mr.isFree(m0a, *npcs[0]));
  CHECK(!mr.isFree(m0a, *npcs[1]));
  CHECK(!mr.reserve(*npcs[1], m0a));

  // Add waiters: npcs[2] waits SCHEME_0 (near), farNpc waits SCHEME_0 (far), npcs[3] waits SCHEME_1 (near).
  mr.wait(*npcs[2], "SCHEME_0");
  mr.wait(*farNpc, "SCHEME_0");
  mr.wait(*npcs[3], "SCHEME_1");
  CHECK(MobReservationsContract::checkInvariants(mr));
  CHECK(MobReservationsContract::waiterCount(mr) == 3u);

  // Re-waiting same scheme is a 0-alloc no-op; re-reserving same mob is 0-alloc and does not wake waiters.
  {
    uint64_t allocCount = 0;
    uint64_t allocBytes = 0;
    {
      ScopedAllocCounter alloc(allocCount, allocBytes);
      mr.wait(*npcs[2], "SCHEME_0");
      CHECK(mr.reserve(*npcs[0], m0a));
      CHECK(mr.isFree(m0a, *npcs[0]));
      CHECK(!mr.isFree(m0a, *npcs[1]));
      CHECK(mr.reserved(*npcs[0]) == &m0a);
    }
    CHECK(allocCount == 0u);
    CHECK(allocBytes == 0u);
  }
  CHECK((MobReservationsContract::pendingWakes(*npcs[2]) & ActivityEvents::Freed) == 0u);
  CHECK((MobReservationsContract::pendingWakes(*farNpc) & ActivityEvents::Freed) == 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[3]) & ActivityEvents::Freed) == 0u);

  // Replacing npcs[0]'s reservation m0a -> m1 frees m0a: wakes near SCHEME_0 waiter (npcs[2]),
  // NOT farNpc (out of range) and NOT npcs[3] (different scheme).
  CHECK(mr.reserve(*npcs[0], m1));
  CHECK(MobReservationsContract::checkInvariants(mr));
  CHECK(mr.reserved(*npcs[0]) == &m1);
  CHECK(mr.isFree(m0a, *npcs[1]));
  CHECK((MobReservationsContract::pendingWakes(*npcs[2]) & ActivityEvents::Freed) != 0u);
  CHECK((MobReservationsContract::pendingWakes(*farNpc) & ActivityEvents::Freed) == 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[3]) & ActivityEvents::Freed) == 0u);

  // Test attached() when BOTH displaced owner AND attaching npc hold separate reservations (both orderings).
  for(int order = 0; order < 2; ++order) {
    mr.release(*npcs[0]);
    mr.release(*npcs[1]);
    MobReservationsContract::clearPendingWakes(*npcs[0]);
    MobReservationsContract::clearPendingWakes(*npcs[1]);
    MobReservationsContract::clearPendingWakes(*npcs[2]);
    MobReservationsContract::clearPendingWakes(*npcs[3]);

    if(order == 0) {
      CHECK(mr.reserve(*npcs[0], m0a)); // mobIdx < ownerIdx
      CHECK(mr.reserve(*npcs[1], m1));
      } else {
      CHECK(mr.reserve(*npcs[1], m1));  // ownerIdx < mobIdx
      CHECK(mr.reserve(*npcs[0], m0a));
      }
    // npcs[1] (which reserved m1) attaches to m0a (reserved by npcs[0]).
    mr.attached(*npcs[1], m0a);
    CHECK(MobReservationsContract::checkInvariants(mr));
    CHECK(MobReservationsContract::reservationCount(mr) == 0u);
    CHECK((MobReservationsContract::pendingWakes(*npcs[0]) & ActivityEvents::AttachFailed) != 0u);
    CHECK((MobReservationsContract::pendingWakes(*npcs[1]) & ActivityEvents::Attached) != 0u);
    CHECK((MobReservationsContract::pendingWakes(*npcs[3]) & ActivityEvents::Freed) != 0u); // m1 freed
    CHECK((MobReservationsContract::pendingWakes(*npcs[2]) & ActivityEvents::Freed) == 0u); // m0a occupied, not freed
    }

  // Test attached() when npc reserved THIS mob -> clears reservation without Freed or AttachFailed.
  MobReservationsContract::clearPendingWakes(*npcs[0]);
  MobReservationsContract::clearPendingWakes(*npcs[2]);
  CHECK(mr.reserve(*npcs[0], m0a));
  mr.attached(*npcs[0], m0a);
  CHECK(MobReservationsContract::checkInvariants(mr));
  CHECK(MobReservationsContract::reservationCount(mr) == 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[0]) & ActivityEvents::Attached) != 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[0]) & ActivityEvents::AttachFailed) == 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[2]) & ActivityEvents::Freed) == 0u);

  // Test detached() fires Freed for SCHEME_0 waiter and Detached for npc.
  MobReservationsContract::clearPendingWakes(*npcs[0]);
  MobReservationsContract::clearPendingWakes(*npcs[2]);
  mr.detached(*npcs[0], m0a);
  CHECK((MobReservationsContract::pendingWakes(*npcs[0]) & ActivityEvents::Detached) != 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[2]) & ActivityEvents::Freed) != 0u);

  // Test wait() scheme switch & empty-bucket bound (> 64 unique schemes).
  mr.wait(*npcs[2], "SCHEME_1");
  CHECK(MobReservationsContract::checkInvariants(mr));
  mr.unwait(*npcs[2]);
  mr.unwait(*farNpc);
  mr.unwait(*npcs[3]);
  CHECK(MobReservationsContract::waiterCount(mr) == 0u);

  for(int i = 0; i < 90; ++i) {
    mr.wait(*npcs[2], "TEMP_SCHEME_" + std::to_string(i));
    CHECK(MobReservationsContract::checkInvariants(mr));
    }
  mr.unwait(*npcs[2]);
  CHECK(MobReservationsContract::checkInvariants(mr));
  CHECK(MobReservationsContract::waiterCount(mr) == 0u);
  CHECK(MobReservationsContract::waiterBucketCount(mr) <= 64u);

  // Test tick() expiry & audit(false) ownerless eviction & audit(true) non-destructive count.
  ActivityEvents::reset();
  session->setTime(gtime(10, 0));
  MobReservationsContract::setupNpcActivity(*npcs[0], &dummyRec, ActivityEvents::Stage::Attach);
  MobReservationsContract::setupNpcActivity(*npcs[1], &dummyRec, ActivityEvents::Stage::Off);
  CHECK(mr.reserve(*npcs[0], m0a));
  CHECK(mr.reserve(*npcs[1], m0b));
  CHECK(mr.reserve(*npcs[2], m2));
  MobReservationsContract::setupNpcActivity(*npcs[2], &dummyRec, ActivityEvents::Stage::Attach);

  // audit(true) counts ownerless (npcs[1]) without removing it.
  mr.audit(true);
  CHECK(ActivityEvents::stats().ownerless == 1u);
  CHECK(MobReservationsContract::reservationCount(mr) == 3u);
  CHECK(MobReservationsContract::checkInvariants(mr));

  // tick() before expiry drops ownerless npcs[1] via audit(false), keeps npcs[0] and npcs[2].
  mr.tick();
  CHECK(MobReservationsContract::reservationCount(mr) == 2u);
  CHECK(mr.reserved(*npcs[1]) == nullptr);
  CHECK(mr.reserved(*npcs[0]) == &m0a);
  CHECK(mr.reserved(*npcs[2]) == &m2);
  CHECK(MobReservationsContract::checkInvariants(mr));

  // Advance world clock past ReservationMs -> tick() expires remaining 2 reservations.
  gtime later = world->time();
  later.addMilis(ActivityEvents::ReservationMs + 1000u);
  session->setTime(later);
  mr.tick();
  CHECK(MobReservationsContract::reservationCount(mr) == 0u);
  CHECK(ActivityEvents::stats().expired == 2u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[0]) & ActivityEvents::AttachFailed) != 0u);
  CHECK((MobReservationsContract::pendingWakes(*npcs[2]) & ActivityEvents::AttachFailed) != 0u);
  CHECK(MobReservationsContract::checkInvariants(mr));
  }

// 3. Deterministic randomized differential fuzz vs BaselineMobReservations (2,000 ops).
void testDifferentialFuzzVsBaseline(Gothic& gothic) {
  auto sessionA = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto sessionB = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* worldA  = sessionA->world();
  auto* worldB  = sessionB->world();
  auto* heroA   = sessionA->player();
  auto* heroB   = sessionB->player();
  CHECK(worldA != nullptr && worldB != nullptr && heroA != nullptr && heroB != nullptr);
  if(worldA == nullptr || worldB == nullptr || heroA == nullptr || heroB == nullptr)
    return;

  constexpr size_t kNpcs    = 48;
  constexpr size_t kMobs    = 36;
  constexpr size_t kSchemes = 8;

  std::vector<Npc*> npcsA, npcsB;
  std::vector<Interactive*> mobsA, mobsB;
  ActivityEvents::Record dummyRec{};

  for(size_t i = 0; i < kNpcs; ++i) {
    const float x = (i % 7 == 0) ? (float(MOBSI_SEARCH_DISTANCE) + 300.f) : (float(i % 12) * 80.f);
    const float z = float(i / 12) * 80.f;
    Npc* na = worldA->addNpc(heroA->instanceSymbol(), Tempest::Vec3{x, 100.f, z});
    Npc* nb = worldB->addNpc(heroB->instanceSymbol(), Tempest::Vec3{x, 100.f, z});
    CHECK(na != nullptr && nb != nullptr);
    if(na == nullptr || nb == nullptr)
      return;
    MobReservationsContract::setupNpcActivity(*na, &dummyRec, ActivityEvents::Stage::Attach);
    MobReservationsContract::setupNpcActivity(*nb, &dummyRec, ActivityEvents::Stage::Attach);
    npcsA.push_back(na);
    npcsB.push_back(nb);
    }

  for(size_t i = 0; i < kMobs; ++i) {
    const std::string mobId = "empty_game:mob_s" + std::to_string(i % kSchemes);
    const float x = float(i % 9) * 80.f;
    const float z = float(i / 9) * 80.f;
    worldA->addPlacement(WorldFixture::makeMob(*worldA, 30000u + static_cast<uint32_t>(i), mobId, x, 100.f, z), true);
    worldB->addPlacement(WorldFixture::makeMob(*worldB, 30000u + static_cast<uint32_t>(i), mobId, x, 100.f, z), true);
    mobsA.push_back(&MobReservationsContract::wobj(*worldA).mobsi(i));
    mobsB.push_back(&MobReservationsContract::wobj(*worldB).mobsi(i));
    }

  MobReservations&        opt  = worldA->mobReservations();
  BaselineMobReservations base(*worldB);

  uint64_t rng = 0x9E3779B97F4A7C15ULL;
  auto nextU32 = [&]() -> uint32_t {
    rng ^= rng >> 12;
    rng ^= rng << 25;
    rng ^= rng >> 27;
    return static_cast<uint32_t>((rng * 0x2545F4914F6CDD1DULL) >> 32);
    };

  gtime curTime(6, 0);
  sessionA->setTime(curTime);
  sessionB->setTime(curTime);

  for(int step = 0; step < 2000; ++step) {
    const uint32_t op   = nextU32() % 100u;
    const size_t   ni   = nextU32() % kNpcs;
    const size_t   mi   = nextU32() % kMobs;
    const size_t   si   = nextU32() % kSchemes;
    const std::string sc = "SCHEME_" + std::to_string(si);

    ActivityEvents::reset();
    uint64_t expA = 0, ownA = 0, dblA = 0;
    uint64_t expB = 0, ownB = 0, dblB = 0;

    if(op < 28u) {
      const bool ra = opt.reserve(*npcsA[ni], *mobsA[mi]);
      const bool rb = base.reserve(*npcsB[ni], *mobsB[mi]);
      CHECK(ra == rb);
      } else if(op < 42u) {
      opt.release(*npcsA[ni]);
      base.release(*npcsB[ni]);
      } else if(op < 54u) {
      opt.attached(*npcsA[ni], *mobsA[mi]);
      expA = ActivityEvents::stats().expired; ownA = ActivityEvents::stats().ownerless; dblA = ActivityEvents::stats().doubled;
      ActivityEvents::reset();
      base.attached(*npcsB[ni], *mobsB[mi]);
      expB = ActivityEvents::stats().expired; ownB = ActivityEvents::stats().ownerless; dblB = ActivityEvents::stats().doubled;
      CHECK(expA == expB && ownA == ownB && dblA == dblB);
      } else if(op < 62u) {
      opt.detached(*npcsA[ni], *mobsA[mi]);
      base.detached(*npcsB[ni], *mobsB[mi]);
      } else if(op < 76u) {
      opt.wait(*npcsA[ni], sc);
      base.wait(*npcsB[ni], sc);
      } else if(op < 86u) {
      opt.unwait(*npcsA[ni]);
      base.unwait(*npcsB[ni]);
      } else if(op < 92u) {
      // Toggle an NPC's stage between Attach and Off to exercise audit().
      const auto nextStage = (nextU32() & 1u) ? ActivityEvents::Stage::Attach : ActivityEvents::Stage::Off;
      MobReservationsContract::setupNpcActivity(*npcsA[ni], &dummyRec, nextStage);
      MobReservationsContract::setupNpcActivity(*npcsB[ni], &dummyRec, nextStage);
      } else if(op < 97u) {
      // Advance clock by 2-12 minutes and tick().
      curTime.addMilis(uint64_t(120000u + (nextU32() % 600000u)));
      sessionA->setTime(curTime);
      sessionB->setTime(curTime);
      opt.tick();
      expA = ActivityEvents::stats().expired; ownA = ActivityEvents::stats().ownerless; dblA = ActivityEvents::stats().doubled;
      ActivityEvents::reset();
      base.tick();
      expB = ActivityEvents::stats().expired; ownB = ActivityEvents::stats().ownerless; dblB = ActivityEvents::stats().doubled;
      CHECK(expA == expB && ownA == ownB && dblA == dblB);
      } else {
      opt.audit(true);
      ownA = ActivityEvents::stats().ownerless; dblA = ActivityEvents::stats().doubled;
      ActivityEvents::reset();
      base.audit(true);
      ownB = ActivityEvents::stats().ownerless; dblB = ActivityEvents::stats().doubled;
      CHECK(ownA == ownB && dblA == dblB);
      }

    CHECK(MobReservationsContract::checkInvariants(opt));
    CHECK(MobReservationsContract::reservationCount(opt) == base.reservationCount());
    CHECK(MobReservationsContract::waiterCount(opt) == base.waiterCount());

    // Verify full reservation & wake parity every 25 steps and on final step.
    if(step % 25 == 0 || step == 1999) {
      for(size_t i = 0; i < kNpcs; ++i) {
        Interactive* ra = opt.reserved(*npcsA[i]);
        Interactive* rb = base.reserved(*npcsB[i]);
        CHECK((ra == nullptr) == (rb == nullptr));
        if(ra != nullptr && rb != nullptr)
          CHECK(ra->handle() == rb->handle());
        CHECK(MobReservationsContract::pendingWakes(*npcsA[i]) == MobReservationsContract::pendingWakes(*npcsB[i]));
        MobReservationsContract::clearPendingWakes(*npcsA[i]);
        MobReservationsContract::clearPendingWakes(*npcsB[i]);
        }
      for(size_t m = 0; m < kMobs; ++m) {
        for(size_t n = 0; n < 8; ++n)
          CHECK(opt.isFree(*mobsA[m], *npcsA[n]) == base.isFree(*mobsB[m], *npcsB[n]));
        }
      }
    }
  }

// 4. Paired A/B/B/A microbenchmarks on dense NPC/mob/waiter workload.
void runPairedBenchmarks(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  constexpr size_t kNpcs    = 512;
  constexpr size_t kMobs    = 512;
  constexpr size_t kSchemes = 32;

  std::vector<Npc*>         npcs;
  std::vector<Interactive*> mobs;
  npcs.reserve(kNpcs);
  mobs.reserve(kMobs);

  ActivityEvents::Record dummyRec{};
  for(size_t i = 0; i < kNpcs; ++i) {
    Npc* n = world->addNpc(hero->instanceSymbol(),
                           Tempest::Vec3{float(i % 32) * 30.f, 100.f, float(i / 32) * 30.f});
    CHECK(n != nullptr);
    if(n == nullptr)
      return;
    MobReservationsContract::setupNpcActivity(*n, &dummyRec, ActivityEvents::Stage::Attach);
    npcs.push_back(n);
    }

  for(size_t i = 0; i < kMobs; ++i) {
    const std::string mobId = "empty_game:mob_s" + std::to_string(i % kSchemes);
    world->addPlacement(WorldFixture::makeMob(*world, 50000u + static_cast<uint32_t>(i), mobId,
                               float(i % 32) * 30.f, 100.f, float(i / 32) * 30.f), true);
    mobs.push_back(&MobReservationsContract::wobj(*world).mobsi(i));
    }

  MobReservations&        opt = world->mobReservations();
  BaselineMobReservations base(*world);

  session->setTime(gtime(8, 0));
  for(size_t i = 0; i < kNpcs; ++i) {
    CHECK(opt.reserve(*npcs[i], *mobs[i]));
    CHECK(base.reserve(*npcs[i], *mobs[i]));
    const std::string sc = "SCHEME_" + std::to_string(i % kSchemes);
    opt.wait(*npcs[i], sc);
    base.wait(*npcs[i], sc);
    }

  // Bench 1: isFree() + reserved() hot queries (512 active reservations).
  {
    std::vector<double> optUs, baseUs;
    size_t sink = 0;
    auto runOpt = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 4; ++rep) {
        for(size_t i = 0; i < kNpcs; ++i) {
          sink += static_cast<size_t>(opt.reserved(*npcs[i]) != nullptr);
          sink += static_cast<size_t>(opt.isFree(*mobs[i], *npcs[i]));
          sink += static_cast<size_t>(opt.isFree(*mobs[(i + 1) % kMobs], *npcs[i]));
          }
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runBase = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 4; ++rep) {
        for(size_t i = 0; i < kNpcs; ++i) {
          sink += static_cast<size_t>(base.reserved(*npcs[i]) != nullptr);
          sink += static_cast<size_t>(base.isFree(*mobs[i], *npcs[i]));
          sink += static_cast<size_t>(base.isFree(*mobs[(i + 1) % kMobs], *npcs[i]));
          }
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    CHECK(sink > 0u);
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH mobres_queries(R=%zu,4x3xR) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                kNpcs, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
  }

  // Bench 2: freed() scheme-bucketed waiter wakeup (512 waiters across 32 schemes).
  {
    std::vector<double> optUs, baseUs;
    auto runOpt = [&]() {
      const auto t0 = Clock::now();
      for(size_t i = 0; i < 64; ++i)
        MobReservationsContract::callFreed(opt, *mobs[i]);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runBase = [&]() {
      const auto t0 = Clock::now();
      for(size_t i = 0; i < 64; ++i)
        base.freed(*mobs[i]);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH mobres_freed(W=%zu,S=%zu,64calls) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                kNpcs, kSchemes, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
  }

  // Bench 3: tick() mass expiry (512 reservations expiring simultaneously).
  {
    std::vector<double> optUs, baseUs;
    for(size_t i = 0; i < kNpcs; ++i) {
      opt.unwait(*npcs[i]);
      base.unwait(*npcs[i]);
      }
    auto runExpiry = [&](bool useOpt) {
      session->setTime(gtime(8, 0));
      for(size_t i = 0; i < kNpcs; ++i) {
        if(useOpt)
          opt.reserve(*npcs[i], *mobs[i]);
        else
          base.reserve(*npcs[i], *mobs[i]);
        }
      gtime expTime(8, 0);
      expTime.addMilis(ActivityEvents::ReservationMs + 1000u);
      session->setTime(expTime);
      const auto t0 = Clock::now();
      if(useOpt)
        opt.tick();
      else
        base.tick();
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runExpiry(false));
      optUs.push_back(runExpiry(true));
      optUs.push_back(runExpiry(true));
      baseUs.push_back(runExpiry(false));
      }
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH mobres_mass_expiry(R=%zu) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                kNpcs, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
  }

  // Bench 4: Interactive::isAvailable() single-pass vs two-pass baseline.
  {
    for(size_t i = 0; i < kMobs; ++i) {
      MobReservationsContract::setAttPosSlots(*mobs[i], {
        {"ZS_OTHER_0", nullptr}, {"ZS_OTHER_1", nullptr}, {"ZS_POS0_FRONT", nullptr}, {"ZS_POS1_BACK", nullptr}
        });
      }
    std::vector<double> optUs, baseUs;
    size_t sink = 0;
    auto runOpt = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 40; ++rep)
        for(size_t i = 0; i < kMobs; ++i)
          sink += static_cast<size_t>(mobs[i]->isAvailable());
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runBase = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 40; ++rep)
        for(size_t i = 0; i < kMobs; ++i)
          sink += static_cast<size_t>(MobReservationsContract::baselineIsAvailable(*mobs[i]));
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    CHECK(sink > 0u);
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH isAvailable(40x%zu) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                kMobs, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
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
      "gothic-world-mobreservations-contract",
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

    testInteractiveIsAvailable(gothic);
    testMobReservationsCoreAndEdgeCases(gothic);
    testDifferentialFuzzVsBaseline(gothic);
    runPairedBenchmarks(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-mobreservations-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-mobreservations-contract: ALL PASSED\n");
  return 0;
  }
