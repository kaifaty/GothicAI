// Headless C++ contract & zero-allocation verification for WorldObjects flat npcCells,
// intrusive DenseNpcSet tracking sets, updateSimTiers npcBodyCandidates gating,
// updateNpcPolicies, and detectNpc scratch reuse (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/constants.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "world/animationlod.h"
#include "world/nearnpcspatial.h"
#include "world/npcsimtier.h"
#include "world/objects/npc.h"
#include "world/simhooks.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"
#include "worldchunkcook.h"
#include "physics/dynamicworld.h"
#include "physics/terrainwindow.h"
#include "physics/worldcollisionbuild.h"
#include <fstream>
#include <thread>

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_WORLD_NPCCELLS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_WORLD_NPCCELLS_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_WORLD_NPCCELLS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_WORLD_NPCCELLS_HAS_ASAN)
#  define GOTHIC_WORLD_NPCCELLS_HAS_ASAN 0
#endif

namespace fs = std::filesystem;

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_WORLD_NPCCELLS_HAS_ASAN == 0);

#if !GOTHIC_WORLD_NPCCELLS_HAS_ASAN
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
    g_allocTracker.bytes += uint64_t(size);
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
    g_allocTracker.bytes += uint64_t(size);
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
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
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
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_WORLD_NPCCELLS_HAS_ASAN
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
#endif

struct WorldNpcCellsContract final {
  using NpcCellMap        = WorldObjects::NpcCellMap;
  using DenseNpcSet       = WorldObjects::DenseNpcSet;
  using NearestQueryProbe = WorldObjects::NearestQueryProbe;
  using NpcNearIterGuard  = WorldObjects::NpcNearIterGuard;

  static WorldObjects&       wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static const NpcCellMap&  npcCells(const WorldObjects& wo) noexcept { return wo.npcCells; }
  static const std::vector<uint32_t>& deferredNpcCells(const WorldObjects& wo) noexcept { return wo.deferredNpcCells; }
  static const DenseNpcSet& societyPoseDebts(const WorldObjects& wo) noexcept { return wo.societyPoseDebts; }
  static const DenseNpcSet& npcCombat(const WorldObjects& wo) noexcept { return wo.npcCombat; }
  static const DenseNpcSet& npcBodyCandidates(const WorldObjects& wo) noexcept { return wo.npcBodyCandidates; }
  static const DenseNpcSet& npcNearMembers(const WorldObjects& wo) noexcept { return wo.npcNearMembers; }
  static const std::vector<Npc*>& npcSpatialOrder(const WorldObjects& wo) noexcept { return wo.npcSpatialOrder; }
  static const std::vector<Npc*>& npcBodyCandidatesOrder(const WorldObjects& wo) noexcept { return wo.npcBodyCandidatesOrder; }
  static const std::vector<Npc*>& npcTierChanges(const WorldObjects& wo) noexcept { return wo.npcTierChanges; }
  static const std::vector<Npc*>& npcPolicyChanges(const WorldObjects& wo) noexcept { return wo.npcPolicyChanges; }
  static bool npcBodyCandidatesDirty(const WorldObjects& wo) noexcept { return wo.npcBodyCandidatesDirty; }
  static bool simTierBodyValid(const WorldObjects& wo) noexcept { return wo.simTierBodyValid; }
  static uint64_t simTierBodyTick(const WorldObjects& wo) noexcept { return wo.simTierBodyTick; }
  static bool npcBodiesSuspended(const WorldObjects& wo) noexcept { return wo.npcBodiesSuspended; }
  static bool detectNpcHitsInUse(const WorldObjects& wo) noexcept { return wo.detectNpcHitsInUse; }
  static const std::vector<Npc*>& detectNpcHitsScratch(const WorldObjects& wo) noexcept { return wo.detectNpcHitsScratch; }
  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept { return wo.npcArr; }
  static bool npcCellsDirty(const WorldObjects& wo) noexcept { return wo.npcCellsDirty; }
  static const NearNpcSpatial& nearNpcSpatial(const WorldObjects& wo) noexcept { return wo.nearNpcSpatial(); }
  static bool nearSpatialDirty(const WorldObjects& wo) noexcept { return wo.nearSpatialDirty; }
  static bool hasDeadNpcs(const WorldObjects& wo) noexcept { return wo.hasDeadNpcs(); }
  static bool isPendingNpcNearErase(const WorldObjects& wo, const Npc* p) noexcept {
    return wo.isPendingNpcNearErase(p);
    }
  static const std::vector<Npc*>& npcNearPendingErase(const WorldObjects& wo) noexcept {
    return wo.npcNearPendingErase;
    }
  static void setNearestQueryProbe(const WorldObjects& wo, NearestQueryProbe* probe) noexcept {
    wo.nearestQueryProbe = probe;
    }
  static void syncDeadNpc(WorldObjects& wo, Npc& npc) { wo.syncDeadNpc(npc); }
  static void tick(WorldObjects& wo, uint64_t dt, uint64_t dtPlayer) { wo.tick(dt, dtPlayer); }

  static void refreshNpcCells(WorldObjects& wo) { wo.refreshNpcCells(); }
  static void refreshSocietyDispatch(WorldObjects& wo) { wo.refreshSocietyDispatch(); }
  static void invalidateNpcOrder(WorldObjects& wo) { wo.invalidateNpcOrder(); }
  static void noteNpcCellChange(WorldObjects& wo, Npc& npc) { wo.noteNpcCellChange(npc); }
  static void updateSimTiersBeforeTick(WorldObjects& wo) { wo.updateSimTiers(true); }
  static void updateSimTiersWithPhysics(WorldObjects& wo, bool beforeTick, bool physics) {
    wo.updateSimTiers(beforeTick, physics);
    }
  static void updateNpcPolicies(WorldObjects& wo, const Npc* pl, const Tempest::Vec3& pos) { wo.updateNpcPolicies(pl, pos); }
  static void pinAnimationLodTargets(WorldObjects& wo) { wo.pinAnimationLodTargets(); }
  static const std::vector<Npc*>& collectLatePoses(WorldObjects& wo, const AnimationLod::View& view, bool persistent) {
    return wo.collectLatePoses(view, persistent);
    }
  static bool makeAnimLodView(const WorldObjects& wo, AnimationLod::View& out) {
    return wo.makeAnimationLodView(out);
    }

  static bool     inNpcCellMembers(const Npc& n) noexcept { return n.inNpcCellMembers; }
  static int32_t  npcCellKeyX(const Npc& n) noexcept { return n.npcCellKeyX; }
  static int32_t  npcCellKeyZ(const Npc& n) noexcept { return n.npcCellKeyZ; }
  static uint32_t npcCellPoolIdx(const Npc& n) noexcept { return n.npcCellPoolIdx; }
  static uint32_t npcCellActorSlot(const Npc& n) noexcept { return n.npcCellActorSlot; }
  static uint32_t societyPoseDebtSlot(const Npc& n) noexcept { return n.societyPoseDebtSlot; }
  static uint32_t npcCombatSlot(const Npc& n) noexcept { return n.npcCombatSlot; }
  static uint32_t npcBodyCandidateSlot(const Npc& n) noexcept { return n.npcBodyCandidateSlot; }
  static uint32_t npcNearMemberSlot(const Npc& n) noexcept { return n.npcNearMemberSlot; }
  static uint32_t societyDispatchIndex(const Npc& n) noexcept { return n.societyDispatchIndex; }
  static bool     cellDeferred(const Npc& n) noexcept { return n.cellDeferred; }
  static Npc*     updateNearestEnemy(Npc& n) { return n.updateNearestEnemy(); }
  static Npc*     updateNearestBody(Npc& n) { return n.updateNearestBody(); }
  static Npc*     nearestEnemyPtr(const Npc& n) noexcept { return n.nearestEnemy; }
  static void     setNearestEnemyPtr(Npc& n, Npc* target) noexcept { n.nearestEnemy = target; }
  static void     setPerceptionNextTime(Npc& n, uint64_t t) noexcept { n.perceptionNextTime = t; }

  static void setWaitTime(Npc& n, uint64_t t) noexcept { n.waitTime = t; }
  static void setSimTierOverride(Npc& n, std::optional<NpcSimTier> ov) noexcept {
    n.actorSimulation.overrideTier = ov;
    }
  };

namespace {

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
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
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

  // Keep the 4 m grid and support two disjoint 128 m interaction disks.
  constexpr int   N    = 96;
  constexpr float Half = 19200.f;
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
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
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

void assertAllWorldCellAndSetInvariants(const WorldObjects& wobj, bool checkNearMembers = true) {
  const auto& cells    = WorldNpcCellsContract::npcCells(wobj);
  const auto& deferred = WorldNpcCellsContract::deferredNpcCells(wobj);
  const auto& arr      = WorldNpcCellsContract::npcArr(wobj);

  // 1. NpcCellMap internal invariants: activeCells bijection and hash lookup consistency.
  CHECK(cells.size() == cells.active().size());
  size_t totalActorsInCells = 0;
  size_t deferredCellsSeen  = 0;
  for(size_t i = 0; i < cells.active().size(); ++i) {
    const uint32_t poolIdx = cells.active()[i];
    const auto&    cell    = cells.at(poolIdx);
    CHECK(cell.activeIdx == uint32_t(i));
    CHECK(cells.findIndex(cell.cx, cell.cz) == poolIdx);
    CHECK(!cell.actors.empty());
    totalActorsInCells += cell.actors.size();

    size_t cellDeferredCount = 0;
    for(size_t s = 0; s < cell.actors.size(); ++s) {
      const Npc* a = cell.actors[s];
      CHECK(a != nullptr);
      if(a == nullptr)
        continue;
      CHECK(WorldNpcCellsContract::inNpcCellMembers(*a));
      CHECK(WorldNpcCellsContract::npcCellKeyX(*a) == cell.cx);
      CHECK(WorldNpcCellsContract::npcCellKeyZ(*a) == cell.cz);
      CHECK(WorldNpcCellsContract::npcCellPoolIdx(*a) == poolIdx);
      CHECK(WorldNpcCellsContract::npcCellActorSlot(*a) == uint32_t(s));
      cellDeferredCount += size_t(WorldNpcCellsContract::cellDeferred(*a));
      }
    CHECK(cell.deferred == cellDeferredCount);
    if(cell.deferred != 0) {
      CHECK(cell.deferredListIdx < deferred.size());
      if(cell.deferredListIdx < deferred.size())
        CHECK(deferred[cell.deferredListIdx] == poolIdx);
      ++deferredCellsSeen;
      } else {
      CHECK(cell.deferredListIdx == size_t(-1));
      }
    }
  CHECK(deferredCellsSeen == deferred.size());
  CHECK(totalActorsInCells == arr.size());

  // 2. Every Npc in npcArr is mapped to the exact cell matching its position.
  for(const auto& up : arr) {
    const Npc& n     = *up;
    const auto pos   = n.position();
    const auto chunk = ChunkId::fromPosition(pos.x, pos.z);
    CHECK(WorldNpcCellsContract::inNpcCellMembers(n));
    CHECK(WorldNpcCellsContract::npcCellKeyX(n) == chunk.x);
    CHECK(WorldNpcCellsContract::npcCellKeyZ(n) == chunk.z);
    const uint32_t poolIdx = WorldNpcCellsContract::npcCellPoolIdx(n);
    const uint32_t slot    = WorldNpcCellsContract::npcCellActorSlot(n);
    CHECK(cells.findIndex(chunk.x, chunk.z) == poolIdx);
    if(poolIdx != WorldNpcCellsContract::NpcCellMap::Empty) {
      const auto& cell = cells.at(poolIdx);
      CHECK(slot < cell.actors.size());
      if(slot < cell.actors.size())
        CHECK(cell.actors[slot] == &n);
      }
    }

  // 3. DenseNpcSet bijection invariants across all 4 intrusive sets.
  auto checkDenseSet = [&](const WorldNpcCellsContract::DenseNpcSet& set, auto slotFn) {
    for(size_t i = 0; i < set.size(); ++i) {
      const Npc* n = set.vector()[i];
      CHECK(n != nullptr);
      if(n != nullptr)
        CHECK(slotFn(*n) == uint32_t(i));
      }
    size_t memberCount = 0;
    for(const auto& up : arr) {
      const uint32_t s = slotFn(*up);
      if(s != uint32_t(-1)) {
        CHECK(s < set.size());
        if(s < set.size())
          CHECK(set.vector()[s] == up.get());
        ++memberCount;
        }
      }
    CHECK(memberCount == set.size());
    };

  checkDenseSet(WorldNpcCellsContract::societyPoseDebts(wobj),
                [](const Npc& n) { return WorldNpcCellsContract::societyPoseDebtSlot(n); });
  checkDenseSet(WorldNpcCellsContract::npcCombat(wobj),
                [](const Npc& n) { return WorldNpcCellsContract::npcCombatSlot(n); });
  checkDenseSet(WorldNpcCellsContract::npcBodyCandidates(wobj),
                [](const Npc& n) { return WorldNpcCellsContract::npcBodyCandidateSlot(n); });
  if(checkNearMembers) {
    checkDenseSet(WorldNpcCellsContract::npcNearMembers(wobj),
                  [](const Npc& n) { return WorldNpcCellsContract::npcNearMemberSlot(n); });
    }
  }

// 1. Unit differential test for NpcCellMap: signed key packing, backward-shift erase,
//    rehash, free-list reuse, and zero-alloc churn via ScopedAllocCounter.
void testNpcCellMapUnitAndParity() {
  using CellMap = WorldNpcCellsContract::NpcCellMap;
  CellMap cellMap;

  // Boundary signed 32-bit coordinates including (0,0), (-1,-1), INT32_MIN, INT32_MAX.
  const std::pair<int32_t, int32_t> edgeKeys[] = {
    {0, 0},
    {-1, -1},
    {-1, 0},
    {0, -1},
    {INT32_MIN, INT32_MIN},
    {INT32_MAX, INT32_MAX},
    {INT32_MIN, INT32_MAX},
    {INT32_MAX, INT32_MIN},
    {1, -1},
    {-1, 1},
    };
  std::unordered_set<uint64_t> packedSet;
  for(const auto& [cx, cz] : edgeKeys) {
    const uint64_t pk = CellMap::packKey(cx, cz);
    CHECK(packedSet.insert(pk).second);
    const uint32_t idx = cellMap.getOrCreate(cx, cz);
    CHECK(idx != CellMap::Empty);
    CHECK(cellMap.at(idx).cx == cx && cellMap.at(idx).cz == cz);
    CHECK(cellMap.getOrCreate(cx, cz) == idx); // idempotent hit
    }
  CHECK(cellMap.size() == sizeof(edgeKeys) / sizeof(edgeKeys[0]));
  for(const auto& [cx, cz] : edgeKeys) {
    auto* c = cellMap.find(cx, cz);
    CHECK(c != nullptr);
    if(c != nullptr)
      CHECK(c->cx == cx && c->cz == cz);
    }
  for(const auto& [cx, cz] : edgeKeys)
    CHECK(cellMap.erase(cx, cz));
  CHECK(cellMap.empty());
  CHECK(cellMap.active().empty());
  CHECK(!cellMap.erase(0, 0));

  // Differential fuzz vs std::map across 5,000 randomized insert/find/erase/clear ops.
  std::map<std::pair<int32_t, int32_t>, uint64_t> oracle;
  uint64_t rng = 0x9E3779B97F4A7C15ull;
  auto nextRng = [&]() -> uint64_t {
    rng ^= rng >> 12;
    rng ^= rng << 25;
    rng ^= rng >> 27;
    return rng * 0x2545F4914F6CDD1Dull;
    };

  for(int step = 0; step < 5000; ++step) {
    const uint64_t r  = nextRng();
    const int32_t  cx = int32_t(r & 31u) - 16;
    const int32_t  cz = int32_t((r >> 5) & 31u) - 16;
    const uint32_t op = uint32_t((r >> 10) % 100u);

    if(op < 55u) {
      const uint64_t tag = uint64_t(step + 1);
      const uint32_t idx = cellMap.getOrCreate(cx, cz);
      cellMap.at(idx).viewRevision = tag;
      oracle[{cx, cz}] = tag;
      } else if(op < 96u) {
      const bool erasedMap    = cellMap.erase(cx, cz);
      const bool erasedOracle = oracle.erase({cx, cz}) > 0;
      CHECK(erasedMap == erasedOracle);
      } else {
      cellMap.clear();
      oracle.clear();
      }

    CHECK(cellMap.size() == oracle.size());
    CHECK(cellMap.active().size() == oracle.size());
    if((step & 63) == 0) {
      for(const auto& [k, v] : oracle) {
        const auto* c = cellMap.find(k.first, k.second);
        CHECK(c != nullptr && c->viewRevision == v && c->cx == k.first && c->cz == k.second);
        }
      for(size_t i = 0; i < cellMap.active().size(); ++i) {
        const uint32_t poolIdx = cellMap.active()[i];
        const auto&    c       = cellMap.at(poolIdx);
        CHECK(c.activeIdx == uint32_t(i));
        auto it = oracle.find({c.cx, c.cz});
        CHECK(it != oracle.end() && it->second == c.viewRevision);
        }
      }
    }

  // Zero-allocation steady-state churn (free-list + backward-shift deletion + clear reuse).
  cellMap.clear();
  for(int32_t x = -8; x < 8; ++x)
    for(int32_t z = -8; z < 8; ++z)
      (void)cellMap.getOrCreate(x, z);
  for(int32_t x = -8; x < 8; ++x)
    for(int32_t z = -8; z < 8; ++z)
      CHECK(cellMap.erase(x, z));
  CHECK(cellMap.empty());

  uint64_t churnAllocs = 0, churnBytes = 0;
  {
    ScopedAllocCounter c(churnAllocs, churnBytes);
    for(int round = 0; round < 10; ++round) {
      for(int32_t x = -8; x < 8; ++x)
        for(int32_t z = -8; z < 8; ++z)
          (void)cellMap.getOrCreate(x, z);
      for(int32_t x = -8; x < 8; ++x)
        for(int32_t z = -8; z < 8; ++z)
          (void)cellMap.erase(x, z);
      }
    for(int32_t x = -8; x < 8; ++x)
      for(int32_t z = -8; z < 8; ++z)
        (void)cellMap.getOrCreate(x, z);
    cellMap.clear();
  }
  if(kCanCountAllocs)
    CHECK(churnAllocs == 0);
  CHECK(cellMap.empty());
  }

// 2. Live WorldObjects contract: updateNpcCell swap-and-pop, cell eviction & free-list reuse,
//    dense tracking sets (societyPoseDebts, npcCombat, npcBodyCandidates, npcNearMembers),
//    takeNpc cleanup, updateNpcPolicies parity, and save/load invariance.
void testCellsPoliciesAndTrackingSets(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcCellsContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});
  hero->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
  hero->updateTransform();

  // Spawn 24 NPCs: first 8 share cell (0,0), rest spread across positive & negative cells.
  constexpr size_t kN = 24;
  std::vector<Npc*> npcs;
  npcs.reserve(kN);
  for(size_t i = 0; i < kN; ++i) {
    Tempest::Vec3 pos;
    if(i < 8) {
      pos = Tempest::Vec3{100.f + float(i) * 20.f, 50.f, 100.f};
      } else {
      const int32_t cx = int32_t(i % 5) - 2;
      const int32_t cz = int32_t((i / 5) % 5) - 2;
      pos = Tempest::Vec3{float(cx) * 6400.f + 500.f, 50.f, float(cz) * 6400.f + 500.f};
      }
    auto* n = world->addNpc(hero->instanceSymbol(), pos);
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  CHECK(npcs.size() == kN);
  if(npcs.size() != kN)
    return;

  session->tick(16);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
  assertAllWorldCellAndSetInvariants(wobj);

  // Swap-and-pop slot invariant test: move head (0), middle (3), and tail (7) out of shared cell (0,0).
  const uint32_t sharedPoolBefore = WorldNpcCellsContract::npcCellPoolIdx(*npcs[0]);
  CHECK(WorldNpcCellsContract::npcCellPoolIdx(*npcs[7]) == sharedPoolBefore);

  auto moveNpc = [&](Npc& n, const Tempest::Vec3& p) {
    n.setPosition(p);
    n.updateTransform();
    WorldNpcCellsContract::refreshNpcCells(wobj);
    assertAllWorldCellAndSetInvariants(wobj);
    };

  moveNpc(*npcs[0], Tempest::Vec3{-13000.f, 50.f, -13000.f}); // remove near head of cell.actors
  moveNpc(*npcs[3], Tempest::Vec3{ 13000.f, 50.f, -13000.f}); // remove middle of cell.actors
  moveNpc(*npcs[7], Tempest::Vec3{ 13000.f, 50.f,  13000.f}); // remove tail of cell.actors

  // Move npcs[0] to a brand-new lone cell, then away to verify cell erasure + deferred removal.
  npcs[0]->deferSocietyAnimation(16);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  CHECK(WorldNpcCellsContract::societyPoseDebts(wobj).size() >= 1);
  CHECK(!WorldNpcCellsContract::deferredNpcCells(wobj).empty());
  assertAllWorldCellAndSetInvariants(wobj);

  moveNpc(*npcs[0], Tempest::Vec3{-19500.f, 50.f, -19500.f});
  // Old lone cell (-13000, -13000) must have been erased cleanly.
  const auto oldChunk = ChunkId::fromPosition(-13000.f, -13000.f);
  CHECK(WorldNpcCellsContract::npcCells(wobj).find(oldChunk.x, oldChunk.z) == nullptr);

  // Exercise dense npcCombat insert/erase (head, middle, tail) and pinAnimationLodTargets.
  npcs[1]->setTarget(npcs[2]);
  npcs[2]->setTarget(npcs[1]);
  npcs[4]->setTarget(npcs[5]);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  CHECK(WorldNpcCellsContract::npcCombat(wobj).size() == 3);
  assertAllWorldCellAndSetInvariants(wobj);

  WorldNpcCellsContract::pinAnimationLodTargets(wobj);
  assertAllWorldCellAndSetInvariants(wobj);

  npcs[1]->setTarget(nullptr); // erase head -> swap with tail
  CHECK(WorldNpcCellsContract::npcCombat(wobj).size() == 2);
  assertAllWorldCellAndSetInvariants(wobj);
  npcs[4]->setTarget(nullptr); // erase tail
  CHECK(WorldNpcCellsContract::npcCombat(wobj).size() == 1);
  assertAllWorldCellAndSetInvariants(wobj);

  // Exercise npcBodyCandidates via waitTime (resting body activity).
  WorldNpcCellsContract::setWaitTime(*npcs[5], world->tickCount() + 5000);
  WorldNpcCellsContract::noteNpcCellChange(wobj, *npcs[5]);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  assertAllWorldCellAndSetInvariants(wobj);

  // Exercise takeNpc cleanup: actor in npcCombat, societyPoseDebts, npcNearMembers, npcBodyCandidates,
  // AND queued in npcTierChanges/npcPolicyChanges (verifies no UAF on subsequent refreshNpcCells).
  npcs[5]->setPosition(hero->position() + Tempest::Vec3{100.f, 0.f, 100.f});
  npcs[5]->updateTransform();
  npcs[5]->deferSocietyAnimation(16);
  npcs[5]->setTarget(npcs[2]);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
  CHECK(WorldNpcCellsContract::npcCombatSlot(*npcs[5]) != uint32_t(-1));
  CHECK(WorldNpcCellsContract::societyPoseDebtSlot(*npcs[5]) != uint32_t(-1));
  CHECK(WorldNpcCellsContract::npcBodyCandidateSlot(*npcs[5]) != uint32_t(-1));
  CHECK(WorldNpcCellsContract::npcNearMemberSlot(*npcs[5]) != uint32_t(-1));
  assertAllWorldCellAndSetInvariants(wobj);

  // Move npcs[5] across a cell boundary so it enters both npcTierChanges and npcPolicyChanges before takeNpc.
  npcs[5]->setPosition(hero->position() + Tempest::Vec3{6500.f, 0.f, 100.f});
  npcs[5]->updateTransform();
  WorldNpcCellsContract::refreshNpcCells(wobj);
  CHECK(!WorldNpcCellsContract::npcTierChanges(wobj).empty());
  CHECK(!WorldNpcCellsContract::npcPolicyChanges(wobj).empty());

  auto taken = wobj.takeNpc(npcs[5]);
  CHECK(taken != nullptr);
  if(taken != nullptr) {
    CHECK(WorldNpcCellsContract::npcCellPoolIdx(*taken) == uint32_t(-1));
    CHECK(WorldNpcCellsContract::npcCellActorSlot(*taken) == uint32_t(-1));
    CHECK(WorldNpcCellsContract::npcCombatSlot(*taken) == uint32_t(-1));
    CHECK(WorldNpcCellsContract::societyPoseDebtSlot(*taken) == uint32_t(-1));
    CHECK(WorldNpcCellsContract::npcBodyCandidateSlot(*taken) == uint32_t(-1));
    CHECK(WorldNpcCellsContract::npcNearMemberSlot(*taken) == uint32_t(-1));
    // Verify removed pointer does NOT remain in any dense set or pending queue even before refreshNpcCells().
    auto notPresent = [&](const WorldNpcCellsContract::DenseNpcSet& s) {
      return std::find(s.begin(), s.end(), taken.get()) == s.end();
      };
    CHECK(notPresent(WorldNpcCellsContract::npcCombat(wobj)));
    CHECK(notPresent(WorldNpcCellsContract::societyPoseDebts(wobj)));
    CHECK(notPresent(WorldNpcCellsContract::npcBodyCandidates(wobj)));
    CHECK(notPresent(WorldNpcCellsContract::npcNearMembers(wobj)));
    CHECK(std::find(WorldNpcCellsContract::npcTierChanges(wobj).begin(),
                    WorldNpcCellsContract::npcTierChanges(wobj).end(), taken.get()) ==
          WorldNpcCellsContract::npcTierChanges(wobj).end());
    CHECK(std::find(WorldNpcCellsContract::npcPolicyChanges(wobj).begin(),
                    WorldNpcCellsContract::npcPolicyChanges(wobj).end(), taken.get()) ==
          WorldNpcCellsContract::npcPolicyChanges(wobj).end());
    taken.reset();
    }

  WorldNpcCellsContract::refreshNpcCells(wobj);
  WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
  assertAllWorldCellAndSetInvariants(wobj);

  // Verify updateNpcPolicies parity across hero teleports vs brute-force oracle.
  const Tempest::Vec3 heroPositions[] = {
    {    0.f, 50.f,     0.f},
    {13000.f, 50.f, 13000.f},
    {-6400.f, 50.f,  6400.f},
    {    0.f, 50.f,     0.f},
    };
  const auto checkPolicies = [&](const Npc* guest) {
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
    assertAllWorldCellAndSetInvariants(wobj);

    std::vector<Npc*> expectedNear;
    for(const auto& up : WorldNpcCellsContract::npcArr(wobj)) {
      float d2 = (up->position() - hero->position()).quadLength();
      if(guest)
        d2 = std::min(d2, (up->position() - guest->position()).quadLength());
      if(d2 < 3000.f * 3000.f) {
        expectedNear.push_back(up.get());
        if(up.get() == hero || up.get() == guest)
          CHECK(up->processPolicy() == NpcProcessPolicy::Player);
        else
          CHECK(up->processPolicy() == NpcProcessPolicy::AiNormal);
        } else {
        CHECK(up->processPolicy() == (d2 < 6000.f * 6000.f ? NpcProcessPolicy::AiFar : NpcProcessPolicy::AiFar2));
        }
      }
    CHECK(wobj.npcNearList() == expectedNear);
    };
  for(const auto& hp : heroPositions) {
    hero->setPosition(hp);
    hero->updateTransform();
    checkPolicies(nullptr);
    }

  // Overlap, cross a cell boundary, then disconnect and rejoin without moving either body.
  Npc& walker = *npcs[6];
  const auto guestId = PlayerId(2);
  CHECK(world->assignPlayer(guestId, walker));
  checkPolicies(&walker);
  for(float x : {6390.f, 6410.f, -6400.f}) {
    moveNpc(walker, Tempest::Vec3{x, 50.f, 500.f});
    checkPolicies(&walker);
    }
  // Small steps across the guest's outer ring while both players stand still.
  for(float x : {-12500.f, -12300.f}) {
    moveNpc(*npcs[7], Tempest::Vec3{x, 50.f, 500.f});
    checkPolicies(&walker);
    }
  CHECK(world->releasePlayer(guestId));
  checkPolicies(nullptr);
  CHECK(world->assignPlayer(guestId, walker));
  checkPolicies(&walker);
  CHECK(world->releasePlayer(guestId));
  checkPolicies(nullptr);

  // Zero-alloc steady-state cell boundary crossing across two lone cells (exercises cell erase + freeList reuse).
  const Tempest::Vec3 loneCellA{19500.f, 50.f, 500.f}; // cell (3, 0)
  const Tempest::Vec3 loneCellB{26000.f, 50.f, 500.f}; // cell (4, 0)
  walker.setPosition(loneCellA);
  walker.updateTransform();
  WorldNpcCellsContract::refreshNpcCells(wobj);
  walker.setPosition(loneCellB);
  walker.updateTransform();
  WorldNpcCellsContract::refreshNpcCells(wobj);
  // Confirm loneCellA was erased when walker moved to loneCellB.
  const auto loneChunkA = ChunkId::fromPosition(loneCellA.x, loneCellA.z);
  const auto loneChunkB = ChunkId::fromPosition(loneCellB.x, loneCellB.z);
  CHECK(WorldNpcCellsContract::npcCells(wobj).find(loneChunkA.x, loneChunkA.z) == nullptr);
  CHECK(WorldNpcCellsContract::npcCells(wobj).find(loneChunkB.x, loneChunkB.z) != nullptr);

  uint64_t walkAllocsTotal = 0;
  for(int step = 0; step < 16; ++step) {
    walker.setPosition((step & 1) ? loneCellB : loneCellA);
    walker.updateTransform();
    uint64_t stepAllocs = 0, stepBytes = 0;
    {
      ScopedAllocCounter c(stepAllocs, stepBytes);
      WorldNpcCellsContract::refreshNpcCells(wobj);
    }
    walkAllocsTotal += stepAllocs;
    }
  if(kCanCountAllocs)
    CHECK(walkAllocsTotal == 0);
  assertAllWorldCellAndSetInvariants(wobj);

  // Full rebuild via invalidateNpcOrder() + refreshNpcCells() preserves all invariants.
  WorldNpcCellsContract::invalidateNpcOrder(wobj);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
  assertAllWorldCellAndSetInvariants(wobj);

  // Save/load round-trip via GameSession(Serialize&, GameRules) preserves clean tracking set & cell state.
  const uint32_t savedNpcCount = world->npcCount();
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter wr(saveBytes);
    Serialize          sout(wr);
    session->save(sout, "npccells-test", Tempest::Pixmap());
  }
  session.reset();
  {
    Tempest::MemReader rd(saveBytes);
    Serialize          sin(rd);
    session = std::make_unique<GameSession>(sin, gothic.createStandaloneRules());
  }
  auto* loadedWorld = session->world();
  auto* loadedHero  = session->player();
  CHECK(loadedWorld != nullptr && loadedHero != nullptr);
  if(loadedWorld != nullptr && loadedHero != nullptr) {
    CHECK(loadedWorld->npcCount() == savedNpcCount);
    auto& loadedWobj = WorldNpcCellsContract::wobj(*loadedWorld);
    WorldNpcCellsContract::refreshNpcCells(loadedWobj);
    WorldNpcCellsContract::updateNpcPolicies(loadedWobj, loadedHero, loadedHero->position());
    assertAllWorldCellAndSetInvariants(loadedWobj);
    }
  }

// 3. updateSimTiers npcBodyCandidates gating in both physics==true and physics==false modes.
void testSimTiersBodyCandidateGating(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcCellsContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});
  hero->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
  hero->updateTransform();

  std::vector<Npc*> candidates;
  for(size_t i = 0; i < 16; ++i) {
    auto* n = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{300.f + float(i) * 40.f, 50.f, 200.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      candidates.push_back(n);
    }
  CHECK(candidates.size() == 16);
  if(candidates.size() != 16)
    return;

  // Mark all 16 near NPCs with an active resting-body waitTime so they enter npcBodyCandidates.
  session->tick(16);
  for(Npc* n : candidates) {
    WorldNpcCellsContract::setWaitTime(*n, world->tickCount() + 50000);
    WorldNpcCellsContract::noteNpcCellChange(wobj, *n);
    }
  WorldNpcCellsContract::refreshNpcCells(wobj);
  CHECK(WorldNpcCellsContract::npcBodyCandidates(wobj).size() == 16);

  // Case A: physics == true. Warmup tick publishes Full tier (all within PhysicsRadius).
  WorldNpcCellsContract::invalidateNpcOrder(wobj);
  WorldNpcCellsContract::updateSimTiersWithPhysics(wobj, true, true);
  CHECK(WorldNpcCellsContract::npcBodyCandidates(wobj).size() == 16);

  // Steady tick with physics == true: MUST skip enqueuing npcBodyCandidates -> 0 candidates, 0 allocs.
  uint64_t physAllocs = 0, physBytes = 0;
  {
    ScopedAllocCounter c(physAllocs, physBytes);
    WorldNpcCellsContract::updateSimTiersWithPhysics(wobj, true, true);
  }
  CHECK(WorldNpcCellsContract::npcSpatialOrder(wobj).empty());
  CHECK(!WorldNpcCellsContract::npcBodiesSuspended(wobj));
  if(kCanCountAllocs)
    CHECK(physAllocs == 0);
  assertAllWorldCellAndSetInvariants(wobj, false);

  // Case B: physics == false. Switch cleanly via invalidateNpcOrder().
  WorldNpcCellsContract::invalidateNpcOrder(wobj);
  WorldNpcCellsContract::updateSimTiersWithPhysics(wobj, true, false);
  CHECK(WorldNpcCellsContract::simTierBodyValid(wobj));
  CHECK(!WorldNpcCellsContract::npcBodyCandidatesDirty(wobj));
  CHECK(WorldNpcCellsContract::npcBodyCandidatesOrder(wobj).size() == 16);
  // Verify npcBodyCandidatesOrder is sorted by ascending societyDispatchIndex.
  {
    const auto& ord = WorldNpcCellsContract::npcBodyCandidatesOrder(wobj);
    for(size_t i = 1; i < ord.size(); ++i)
      CHECK(WorldNpcCellsContract::societyDispatchIndex(*ord[i - 1]) <
            WorldNpcCellsContract::societyDispatchIndex(*ord[i]));
  }

  // Steady same-tick call when physics == false: npcSpatialOrder must be empty, body scan skipped, 0 allocs.
  const uint64_t scanTickBefore = WorldNpcCellsContract::simTierBodyTick(wobj);
  uint64_t nonPhysAllocs = 0, nonPhysBytes = 0;
  {
    ScopedAllocCounter c(nonPhysAllocs, nonPhysBytes);
    WorldNpcCellsContract::updateSimTiersWithPhysics(wobj, true, false);
  }
  CHECK(WorldNpcCellsContract::npcSpatialOrder(wobj).empty());
  CHECK(WorldNpcCellsContract::simTierBodyValid(wobj));
  CHECK(WorldNpcCellsContract::simTierBodyTick(wobj) == scanTickBefore);
  if(kCanCountAllocs)
    CHECK(nonPhysAllocs == 0);

  // Timed-wait expiration: set candidate[0] waitTime to expire on the next tick, advance time via session->tick(16),
  // and verify updateSimTiers detects the expiry and removes candidate[0] from npcBodyCandidates.
  WorldNpcCellsContract::setWaitTime(*candidates[0], world->tickCount() + 1);
  WorldNpcCellsContract::noteNpcCellChange(wobj, *candidates[0]);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  session->tick(16); // advances tickCount past waitTime and runs updateSimTiers(true)
  WorldNpcCellsContract::refreshNpcCells(wobj);
  CHECK(WorldNpcCellsContract::npcBodyCandidates(wobj).size() == 15);
  CHECK(WorldNpcCellsContract::npcBodyCandidateSlot(*candidates[0]) == uint32_t(-1));

  // Transition candidate[1] to Simplified via override -> updateSimTiers processes it cleanly with 0 allocs after warmup.
  WorldNpcCellsContract::setSimTierOverride(*candidates[1], NpcSimTier::Simplified);
  WorldNpcCellsContract::noteNpcCellChange(wobj, *candidates[1]);
  WorldNpcCellsContract::updateSimTiersWithPhysics(wobj, true, false);
  CHECK(candidates[1]->simTier() == NpcSimTier::Simplified);
  uint64_t simpAllocs = 0, simpBytes = 0;
  {
    ScopedAllocCounter c(simpAllocs, simpBytes);
    WorldNpcCellsContract::updateSimTiersWithPhysics(wobj, true, false);
  }
  if(kCanCountAllocs)
    CHECK(simpAllocs == 0);
  }

void checkRegionalGraph(const WorldRegionLayout::Layout* graph) {
  CHECK(graph != nullptr);
  if(graph) {
    const auto* meadow = graph->find("empty_game:meadow");
    const auto* ridge = graph->find("empty_game:ridge");
    const auto* isle = graph->find("empty_game:isle");
    CHECK(graph->regions.size() == 3 && graph->links.size() == 2);
    CHECK(meadow && ridge && isle);
    if(!meadow || !ridge || !isle || graph->links.size() != 2)
      return;
    const auto& seam = graph->links[0];
    const auto& gate = graph->links[1];
    CHECK(seam.kind == "seam" && seam.from.region == meadow->id && seam.to.region == ridge->id);
    CHECK(meadow->toGlobal(seam.from.position).z == -1);
    CHECK(ridge->toGlobal(seam.to.position).z == 0);
    CHECK(gate.kind == "portal" && gate.from.region == ridge->id && gate.to.region == isle->id);
    CHECK(isle->toGlobal(gate.to.position).x == -76800);
    }
  }

void checkSeamRoundTrip(GameSession& session, PlayerId id, uint32_t guestRoute = 0, bool opposite = false) {
  auto* world = session.world();
  const auto* graph = world->regionalGraph();
  auto* actor = world->player(id);
  CHECK(actor && graph);
  if(!actor || !graph)
    return;
  // The prediction uses the entry map frame, even when the target is
  // in the third region. Reversing must drop the previous destination.
  const auto predict=[&](float x,float z,float dz) {
    return world->predictArrival({x,0,z},{0,0,dz},16);
    };
  CHECK(!predict(0,0,0));
  CHECK(predict(0,0,10).value().z == 500.f);
  CHECK(predict(0,0,20).value().z == 1000.f);
  CHECK(!predict(0,0,10000));
  CHECK(predict(0,18905,10).value().z == 19905.f);
  CHECK(predict(0,18905,2).value().z == 19005.f);
  CHECK(predict(500,18905,10).value().x == 500.f);
  CHECK(predict(0,18905,200).value().z == 25305.f);
  CHECK(predict(0,18905,-10).value().z < 18905.f);
  CHECK(predict(0,19405,-10).value().z == 18405.f);
  CHECK(predict(0,38000,10).value().x == -76800.f);
  CHECK(predict(0,38000,-10).value().x == 0.f);
  CHECK(predict(-76800,19200,0).value().z == 38400.f);
  CHECK(world->packageRegionAt({0,0,19200}) == graph->find("empty_game:ridge"));
  CHECK(world->packageRegionAt({0,0,-19200.5f}) == nullptr);
  const auto entity = actor->entityId();
  const bool local = id == PlayerId::Local;
  const auto guestSlot = PlayerId(3);
  auto* guest = guestRoute ? world->player(guestSlot) : nullptr;
  if((guestRoute || opposite) && !guest)
    throw std::runtime_error("Missing guest for regional traversal");
  const auto actorXp = actor->experience();
  const auto guestXp = guest ? guest->experience() : 0;
  auto& state = session.modHost().stateStore();
  const auto population = world->npcCount();
  state.startQuest("empty_game:trip", "Trip", modkit::QuestSection::Mission, "empty_game", session.tickCount());
  CHECK(state.addQuestEntry("empty_game:trip", "Departed", session.tickCount()));
  const auto checkEvents = [&](std::string_view key, std::string_view expected) {
    const auto trace = state.get("empty_game", key);
    CHECK(expected.empty() ? !trace : trace == modkit::ItemPropValue(std::string(expected)));
    };
  const auto step = [&] {
    const auto before = session.tickCount();
    const auto time = session.time().toInt();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while(local ? !session.tick(16) : session.advanceServer(16, {}) == 0) {
      CHECK(session.tickCount() == before);
      if(std::chrono::steady_clock::now() >= deadline)
        throw std::runtime_error("Terrain not ready on the Meadow-Ridge seam");
      std::this_thread::yield();
      }
    if(session.world() != world || &world->gameSession() != &session || world->regionalGraph() != graph ||
       world->player(id) != actor || actor->entityId() != entity)
      throw std::runtime_error("Session, world, graph or player replaced while crossing the seam");
    CHECK(session.tickCount() == before + 16);
    CHECK(session.time().toInt() == time + int64_t(16 * GameSession::clockRate()));
    CHECK(world->npcCount() == population);
    CHECK(!actor->logicalPhysics());
    const auto p = actor->position();
    const auto floor = world->physic()->floorRay(p + Tempest::Vec3{0,100,0}, 500);
    CHECK(floor.hasCol && std::abs(floor.v.y - p.y) < 10.f);
    CHECK(world->packageRegionAt(p) == graph->find(p.z < 19200.f ? "empty_game:meadow" : "empty_game:ridge"));
    if(guest) {
      if(world->player(guestSlot) != guest)
        throw std::runtime_error("Guest replaced during host traversal");
      CHECK(!guest->logicalPhysics());
      CHECK(world->packageRegionAt(guest->position()) ==
            graph->find(opposite && p.z < 19200.f ? "empty_game:ridge" : "empty_game:meadow"));
      CHECK(world->physic()->floorRay(guest->position() + Tempest::Vec3{0,100,0}, 500).hasCol);
      }
    };
  const auto probe = [&](int64_t expected) {
    modkit::RealWorldAdapter adapter(*world);
    session.modHost().dispatchInteract(adapter, entity, "empty_game:seam", "TEST", false);
    const auto visits = session.modHost().stateStore().get("empty_game", "seam_visits");
    CHECK(visits && std::get<int64_t>(*visits) == expected);
    };

  // Place the player once, then cross the join between two consecutive physical steps.
  if(local)
    configureHeadlessCamera(session, Tempest::Vec3{0,200,18905});
  actor->setPosition(Tempest::Vec3{2,1,18905});
  actor->updateTransform();
  step();
  CHECK(actor->position().z < 19000.f);
  const auto actorKey = local ? "route_0" : "route_1";
  checkEvents(actorKey, "");
  checkEvents("route_2", "");
  probe(1);
  for(float dz : {10.f, -10.f}) {
    for(int i = 0; i < 60; ++i) {
      const auto z = actor->position().z;
      CHECK(actor->tryMove(Tempest::Vec3{0,0,dz}));
      if(opposite)
        CHECK(guest->tryMove(Tempest::Vec3{0,0,-dz}));
      step();
      CHECK(std::abs(actor->position().z - z - dz) < 1.f);
      const bool onRidge = actor->position().z >= 19200.f;
      checkEvents(actorKey, onRidge ? "-M+R" : dz > 0 ? "" : "-M+R-R+M");
      if(opposite)
        checkEvents("route_2", onRidge ? "-R+M" : dz > 0 ? "" : "-R+M-M+R");
      }
    CHECK(dz > 0 ? actor->position().z > 19400.f : actor->position().z < 19000.f);
    // Both get the crossing reward. Only the first arrival discovers Ridge for the party.
    const auto* quest = state.questState("empty_game:trip");
    CHECK(quest && quest->status == modkit::QuestStatus::Running && quest->entries == std::vector<std::string>{"Departed"});
    CHECK(actor->experience() == actorXp + 30);
    if(guest)
      CHECK(guest->experience() == guestXp + (opposite ? 10 : 0));
    probe(dz > 0 ? 2 : 3);
    if(guest && dz > 0) {
      const auto body = guest->entityId();
      CHECK(session.disconnectInput(guestRoute));
      CHECK(world->player(guestSlot) == nullptr);
      CHECK(session.reconnectInput(guestSlot, 2) != 0);
      CHECK(world->player(guestSlot) == guest && guest->entityId() == body);
      }
    std::printf("PROBE seam mode=%s z_cm=%.1f tick=%llu\n", local ? "local" : opposite ? "opposite" : guest ? "host" : "server",
                double(actor->position().z), static_cast<unsigned long long>(session.tickCount()));
    }
  if(!opposite)
    checkEvents("route_2", "");
  }

void testHostSeam(Gothic& gothic, bool opposite) {
  // CoopWorld::join maps participants 1 and 2 to slots 2 and 3. Slot 1 is camera-only.
  GameSession session("meadow.zen", gothic.createStandaloneRules(), GameSession::Mode::Server);
  auto* world = session.world();
  checkRegionalGraph(world->regionalGraph());
  CHECK(!session.hasAudioDevice() && !world->player(PlayerId::Local));
  const auto symbol = session.rules()->findSymbolIndex(gothic.defaultPlayer());
  const auto join = [&](uint32_t participant, float x) {
    const auto slot = PlayerId(participant + 1);
    // Bind on the correct side so both players cross on the same step.
    auto* npc = world->addNpc(symbol, Tempest::Vec3{x, 160.f, 0.f});
    if(opposite && participant == 2 && npc) {
      npc->setPosition(Tempest::Vec3{-200,0,19495});
      npc->updateTransform();
      }
    if(!npc || !world->assignPlayer(slot, *npc))
      throw std::runtime_error("Cannot join regional host");
    return session.bindInput(slot, participant, 1);
    };
  const auto host = join(1, -300.f);
  const auto guest = join(2, 300.f);
  CHECK(host && guest && host != guest);
  checkSeamRoundTrip(session, PlayerId(2), guest, opposite);
  CHECK(session.disconnectInput(host));
  }

void testServerPlayerTiers(Gothic& gothic, bool stream, bool regional = false) {
  GameSession session("meadow.zen", gothic.createStandaloneRules(), GameSession::Mode::Server);
  auto* world = session.world();
  const auto* graph = world->regionalGraph();
  if(regional)
    checkRegionalGraph(graph);
  else
    CHECK(graph == nullptr);
  const auto symbol = session.rules()->findSymbolIndex("PC_HERO");
  const auto spawn = [&](float x) { return world->addNpc(symbol, Tempest::Vec3{x, 160.f, 0.f}); };
  auto* first = spawn(-14500.f);
  auto* second = spawn(14500.f);
  auto* left = spawn(-14300.f);
  auto* middle = spawn(0.f);
  auto* right = spawn(14300.f);
  CHECK(first && second && left && middle && right);
  if(!first || !second || !left || !middle || !right)
    return;
  CHECK(world->assignPlayer(PlayerId(2), *first));
  CHECK(world->assignPlayer(PlayerId(3), *second));
  CHECK(world->physic()->movingTerrain() == stream);
  if(world->physic()->movingTerrain() != stream)
    return;
  const auto step = [&](const char* phase, size_t full) {
    const auto before = world->npcSimTierStats().fullNpcTicks;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while(session.advanceServer(16, {}) == 0) {
      if(std::chrono::steady_clock::now() >= deadline)
        throw std::runtime_error(std::string("Terrain not ready at ") + phase);
      std::this_thread::yield();
      }
    const auto& stats = world->npcSimTierStats();
    std::printf("PROBE player_tiers phase=%s blocks=%zu full=%zu simplified=%zu near=%zu full_ticks=%llu\n",
                phase, stream ? world->physic()->terrainWindow().stats().active : size_t(0), stats.full, stats.simplified, world->npcNearList().size(),
                static_cast<unsigned long long>(stats.fullNpcTicks - before));
    CHECK(stats.full == full && stats.simplified == 5 - full);
    CHECK(stats.fullNpcTicks - before == full);
    CHECK(left->logicalPhysics() == (full == 0) && first->logicalPhysics() == (full == 0));
    if(stream) {
      for(auto id : {PlayerId(2),PlayerId(3)}) {
        if(auto* actor = world->player(id))
          CHECK(world->physic()->floorRay(actor->position() + Tempest::Vec3{0,100,0},500).hasCol);
        }
      }
    };
  step("split", 4);
  const auto both = stream ? world->physic()->terrainWindow().stats().active : 0;
  // Covered steps may run while the smaller replacement surface is being built.
  const auto awaitRelease = [&] {
    if(!stream)
      return;
    auto& window = world->physic()->terrainWindow();
    const auto away = ChunkId::fromPosition(right->position().x,right->position().z);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while(window.covers(away,away)) {
      if(std::chrono::steady_clock::now() >= deadline)
        throw std::runtime_error("Unoccupied terrain remained published");
      session.advanceServer(16, {});
      std::this_thread::yield();
      }
    CHECK(window.stats().active > 0 && window.stats().active < both);
    CHECK(window.coversStep(World::terrainDemand(first->position(),NpcSimTiers::PhysicsRadius,0,0,0)));
    };
  CHECK(middle->logicalPhysics() && !right->logicalPhysics());
  // One step crosses both a 64 m cell boundary and the interaction radius.
  second->setPosition(Tempest::Vec3{12700.f, 160.f, 0.f});
  step("boundary", 5);
  CHECK(!middle->logicalPhysics());
  second->setPosition(Tempest::Vec3{-14100.f, 160.f, 0.f});
  step("overlap", 3);
  awaitRelease();
  if(stream)
    step("merged", 3);
  CHECK(middle->logicalPhysics() && right->logicalPhysics());
  second->setPosition(Tempest::Vec3{14500.f, 160.f, 0.f});
  step("return", 4);
  CHECK(!right->logicalPhysics());
  CHECK(world->releasePlayer(PlayerId(3)));
  step("disconnect", 2);
  awaitRelease();
  if(stream)
    step("released", 2);
  CHECK(second->logicalPhysics() && right->logicalPhysics());
  CHECK(world->assignPlayer(PlayerId(3), *second));
  step("rejoin", 4);
  if(stream)
    CHECK(world->physic()->terrainWindow().stats().active == both);
  CHECK(!second->logicalPhysics() && !right->logicalPhysics());
  CHECK(world->releasePlayer(PlayerId(3)));
  CHECK(world->releasePlayer(PlayerId(2)));
  step("no_players", stream ? 0 : 5);
  CHECK(middle->logicalPhysics() == stream && right->logicalPhysics() == stream);
  if(stream) {
    CHECK(world->physic()->terrainWindow().stats().active == 0);
    CHECK(world->npcNearList().empty());
    CHECK(world->assignPlayer(PlayerId(2), *first));
    step("restart", 2);
    CHECK(world->physic()->terrainWindow().stats().active > 0);

    // Measure completed server quanta with both disjoint windows already installed.
    CHECK(world->assignPlayer(PlayerId(3), *second));
    step("split_again", 4);
    if(regional) {
      CHECK(session.bindInput(PlayerId(2), 1, 1) != 0);
      checkSeamRoundTrip(session, PlayerId(2));
      return;
      }

    constexpr size_t warmup = 64;
    constexpr size_t count = 1001; // Exact p95 and p99 ranks under linear interpolation.
    std::vector<double> samples(count);
    using Clock = std::chrono::steady_clock;
    for(size_t i = 0; i < warmup + count; ++i) {
      const auto before = world->npcSimTierStats().fullNpcTicks;
      const auto start = Clock::now();
      const auto done = session.advanceServer(16, {});
      const auto elapsed = Clock::now() - start;
      CHECK(done == 1);
      CHECK(world->npcSimTierStats().fullNpcTicks - before == 4);
      if(i >= warmup)
        samples[i - warmup] = std::chrono::duration<double, std::milli>(elapsed).count();
      }
    CHECK(world->physic()->terrainWindow().stats().active == both);
    CHECK(session.world() == world && session.world()->regionalGraph() == graph);
    std::sort(samples.begin(), samples.end());
    std::printf("PROBE server_step players=2 streamed=1 warmup=%zu samples=%zu p95_ms=%.6f p99_ms=%.6f max_ms=%.6f\n",
                warmup, count, samples[(count - 1) * 95 / 100], samples[(count - 1) * 99 / 100], samples.back());
    }
  }

// 4. detectNpc cell-query branch (> 4096 NPCs): exact order parity, re-entrancy safety,
//    exception safety, and zero-alloc steady state via ScopedAllocCounter.
void testDetectNpcParityReentrancyAndZeroAlloc(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcCellsContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});
  hero->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
  hero->updateTransform();

  // Spawn 4200 NPCs (> 4096 threshold) across a 6x6 grid of 6400 cm cells (including negative coords).
  constexpr size_t kTotalExtra = 4200;
  for(size_t i = 0; i < kTotalExtra; ++i) {
    const int32_t gx = int32_t(i % 6) - 3;
    const int32_t gz = int32_t((i / 6) % 6) - 3;
    const float   ox = float((i * 73) % 6000) + 200.f;
    const float   oz = float((i * 137) % 6000) + 200.f;
    const Tempest::Vec3 pos{float(gx) * 6400.f + ox, 50.f, float(gz) * 6400.f + oz};
    auto* n = world->addNpc(hero->instanceSymbol(), pos);
    CHECK(n != nullptr);
    }
  CHECK(wobj.npcCount() > 4096);

  WorldNpcCellsContract::refreshSocietyDispatch(wobj);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  assertAllWorldCellAndSetInvariants(wobj, false);

  auto bruteForceDetect = [&](float x, float y, float z, float r) {
    std::vector<Npc*> out;
    const float maxDist = r * r;
    const Tempest::Vec3 center(x, y, z);
    for(const auto& up : WorldNpcCellsContract::npcArr(wobj)) {
      if(!up->inTransit() && (up->position() - center).quadLength() < maxDist)
        out.push_back(up.get());
      }
    std::sort(out.begin(), out.end(), [](const Npc* a, const Npc* b) {
      return WorldNpcCellsContract::societyDispatchIndex(*a) <
             WorldNpcCellsContract::societyDispatchIndex(*b);
      });
    return out;
    };

  struct Query {
    float x, y, z, r;
    };
  const Query queries[] = {
    {    0.f, 50.f,     0.f, 3500.f},
    {-6400.f, 50.f, -6400.f, 5000.f},
    {12000.f, 50.f, -3000.f, 2500.f},
    {99000.f, 50.f, 99000.f, 2000.f}, // empty cells
    };

  std::vector<Npc*> actual;
  actual.reserve(1024);
  for(const auto& q : queries) {
    actual.clear();
    wobj.detectNpc(q.x, q.y, q.z, q.r, [&](Npc& n) { actual.push_back(&n); });
    const auto expected = bruteForceDetect(q.x, q.y, q.z, q.r);
    CHECK(actual == expected);
    CHECK(!WorldNpcCellsContract::detectNpcHitsInUse(wobj));
    CHECK(WorldNpcCellsContract::detectNpcHitsScratch(wobj).empty());
    }

  // Re-entrancy test: callback invokes nested detectNpc with a different center/radius.
  {
    const auto expectedOuter = bruteForceDetect(0.f, 50.f, 0.f, 3500.f);
    const auto expectedInner = bruteForceDetect(-6400.f, 50.f, -6400.f, 4000.f);
    CHECK(!expectedOuter.empty());
    CHECK(!expectedInner.empty());

    std::vector<Npc*> outerSeen;
    std::vector<Npc*> innerSeen;
    bool ranInner = false;
    wobj.detectNpc(0.f, 50.f, 0.f, 3500.f, [&](Npc& n) {
      outerSeen.push_back(&n);
      if(!ranInner) {
        ranInner = true;
        CHECK(WorldNpcCellsContract::detectNpcHitsInUse(wobj));
        wobj.detectNpc(-6400.f, 50.f, -6400.f, 4000.f, [&](Npc& inner) {
          innerSeen.push_back(&inner);
          });
        CHECK(WorldNpcCellsContract::detectNpcHitsInUse(wobj));
        }
      });
    CHECK(ranInner);
    CHECK(outerSeen == expectedOuter);
    CHECK(innerSeen == expectedInner);
    CHECK(!WorldNpcCellsContract::detectNpcHitsInUse(wobj));
    CHECK(WorldNpcCellsContract::detectNpcHitsScratch(wobj).empty());
  }

  // Exception-safety test: throwing inside visit() must release scratch guard cleanly.
  {
    bool caught = false;
    try {
      wobj.detectNpc(0.f, 50.f, 0.f, 3500.f, [](Npc&) {
        throw std::runtime_error("abort detectNpc");
        });
      }
    catch(const std::runtime_error&) {
      caught = true;
      }
    CHECK(caught);
    CHECK(!WorldNpcCellsContract::detectNpcHitsInUse(wobj));
    CHECK(WorldNpcCellsContract::detectNpcHitsScratch(wobj).empty());
  }

  // Zero-alloc steady-state check on warm detectNpc (> 4096 NPCs cell-query branch).
  {
    size_t hitCount = 0;
    const std::function<void(Npc&)> cb = [&](Npc&) { ++hitCount; };
    // Warm up scratch buffer capacity across both query centers.
    wobj.detectNpc(0.f, 50.f, 0.f, 4500.f, cb);
    wobj.detectNpc(-6400.f, 50.f, -6400.f, 4500.f, cb);
    CHECK(hitCount > 0);

    uint64_t detAllocs = 0, detBytes = 0;
    size_t   steadyHits = 0;
    const std::function<void(Npc&)> steadyCb = [&](Npc&) { ++steadyHits; };
    {
      ScopedAllocCounter c(detAllocs, detBytes);
      for(int round = 0; round < 10; ++round) {
        wobj.detectNpc(0.f, 50.f, 0.f, 3500.f, steadyCb);
        wobj.detectNpc(-6400.f, 50.f, -6400.f, 3500.f, steadyCb);
        }
    }
    CHECK(steadyHits > 0);
    if(kCanCountAllocs)
      CHECK(detAllocs == 0);
    CHECK(!WorldNpcCellsContract::detectNpcHitsInUse(wobj));
  }
  }

struct NearestTimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  };

NearestTimingStats summarizeNearestUs(std::vector<double> samples) {
  NearestTimingStats out;
  if(samples.empty())
    return out;
  std::sort(samples.begin(), samples.end());
  out.medianUs = samples[samples.size() / 2u];
  const size_t p95Idx = std::min(samples.size() - 1u, (samples.size() * 95u) / 100u);
  out.p95Us = samples[p95Idx];
  return out;
  }

// Verbatim pre-#2706 baseline oracle for Npc::updateNearestEnemy (does not mutate self.nearestEnemy).
Npc* baselineUpdateNearestEnemy(const WorldObjects& wobj, const Npc& self, uint64_t* visitsOut = nullptr) {
  if(self.processPolicy() != NpcProcessPolicy::AiNormal)
    return nullptr;

  Npc*  ret  = nullptr;
  float dist = std::numeric_limits<float>::max();
  Npc*  sticky = WorldNpcCellsContract::nearestEnemyPtr(self);
  if(sticky != nullptr &&
     (!sticky->isDown() && self.canSenseNpc(*sticky, true) != SensesBit::SENSE_NONE)) {
    ret  = sticky;
    dist = self.qDistTo(*ret);
    }

  const float senseRange   = float(self.sensesRange());
  const float senseRangeSq = senseRange * senseRange;
  const auto  selfPos      = self.position();
  for(Npc* ptr : wobj.npcNearList()) {
    if(WorldNpcCellsContract::isPendingNpcNearErase(wobj, ptr))
      continue;
    if(visitsOut != nullptr)
      ++(*visitsOut);
    Npc& n = *ptr;
    if(&n == &self)
      continue;
    const auto  nPos = n.position();
    const float dx   = selfPos.x - nPos.x;
    const float dz   = selfPos.z - nPos.z;
    if(dx * dx + dz * dz > senseRangeSq)
      continue;
    const float d = self.qDistTo(n);
    if(d < dist && !n.isDown() && self.isEnemy(n) &&
       self.canSenseNpc(n, true) != SensesBit::SENSE_NONE) {
      ret  = &n;
      dist = d;
      }
    }
  return ret;
  }

// Verbatim pre-#2706 baseline oracle for Npc::updateNearestBody.
Npc* baselineUpdateNearestBody(const WorldObjects& wobj, const Npc& self, uint64_t* visitsOut = nullptr) {
  if(self.processPolicy() != NpcProcessPolicy::AiNormal)
    return nullptr;

  Npc*        ret          = nullptr;
  float       dist         = std::numeric_limits<float>::max();
  const float senseRange   = float(self.sensesRange());
  const float senseRangeSq = senseRange * senseRange;
  const auto  selfPos      = self.position();
  for(Npc* ptr : wobj.npcNearList()) {
    if(WorldNpcCellsContract::isPendingNpcNearErase(wobj, ptr))
      continue;
    if(visitsOut != nullptr)
      ++(*visitsOut);
    Npc& n = *ptr;
    const auto  nPos = n.position();
    const float dx   = selfPos.x - nPos.x;
    const float dz   = selfPos.z - nPos.z;
    if(dx * dx + dz * dz > senseRangeSq)
      continue;
    const float d = self.qDistTo(n);
    if(d < dist && n.isDead() &&
       self.canSenseNpc(n, true) != SensesBit::SENSE_NONE) {
      ret  = &n;
      dist = d;
      }
    }
  return ret;
  }

struct ScopedNearestProbeGuard final {
  const WorldObjects&             wobj;
  WorldNpcCellsContract::NearestQueryProbe probe{};

  explicit ScopedNearestProbeGuard(const WorldObjects& wo) noexcept : wobj(wo) {
    WorldNpcCellsContract::setNearestQueryProbe(wobj, &probe);
    }
  ~ScopedNearestProbeGuard() noexcept {
    WorldNpcCellsContract::setNearestQueryProbe(wobj, nullptr);
    }
  ScopedNearestProbeGuard(const ScopedNearestProbeGuard&)            = delete;
  ScopedNearestProbeGuard& operator=(const ScopedNearestProbeGuard&) = delete;
  };

struct ScopedNavDemosGuard final {
  SimHooks::NavDemosCallbacks prev;
  explicit ScopedNavDemosGuard(const SimHooks::NavDemosCallbacks& next) noexcept
    : prev(SimHooks::navDemos()) {
    SimHooks::setNavDemos(next);
    }
  ~ScopedNavDemosGuard() noexcept {
    SimHooks::setNavDemos(prev);
    }
  ScopedNavDemosGuard(const ScopedNavDemosGuard&)            = delete;
  ScopedNavDemosGuard& operator=(const ScopedNavDemosGuard&) = delete;
  };

const Npc* g_keptNearTargetA = nullptr;
const Npc* g_keptNearTargetB = nullptr;

// 5. Issue #2706: Npc::updateNearestEnemy & Npc::updateNearestBody bit-identical parity vs
//    baseline npcNearList() scan, candidate-visit scaling, 0-alloc steady state & paired A/B/B/A speedup.
void testNearestEnemyAndBodyParityAndScaling(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcCellsContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});
  hero->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
  hero->updateTransform();

  const ScriptFn fnDead        = world->rules().findFunction("ZS_Dead");
  const ScriptFn fnUnconscious = world->rules().findFunction("ZS_Unconscious");
  const ScriptFn fnAssessEnemy = world->rules().findFunction("B_MM_ASSESSENEMY");
  const ScriptFn fnAssessBody  = world->rules().findFunction("B_MM_ASSESSBODY");
  CHECK(fnDead.isValid());
  CHECK(fnUnconscious.isValid());
  CHECK(fnAssessEnemy.isValid());
  CHECK(fnAssessBody.isValid());

  auto killNpc = [&](Npc& n) {
    n.changeAttribute(ATR_HITPOINTS, -n.attribute(ATR_HITPOINTS), false);
    CHECK(n.isDead());
    };

  // Spawn 620 AiNormal NPCs inside NpcNearPolicyRadius (< 3000 cm) and 30 AiFar/AiFar2 rim NPCs (> 3000 cm).
  constexpr size_t kNearCount = 620;
  constexpr size_t kRimCount  = 30;
  std::vector<Npc*> nearNpcs;
  std::vector<Npc*> rimNpcs;
  nearNpcs.reserve(kNearCount);
  rimNpcs.reserve(kRimCount);

  std::mt19937_64 rng(0x2706BEEFCAFEULL);
  auto randFloat = [&](float lo, float hi) -> float {
    const double u = double(rng() & 0xFFFFFFFFull) / double(0x100000000ull);
    return lo + float(u) * (hi - lo);
    };

  for(size_t i = 0; i < kNearCount; ++i) {
    const float angle = randFloat(0.f, 6.2831853f);
    const float rad   = std::sqrt(randFloat(0.f, 1.f)) * 2700.f;
    const float x     = rad * std::cos(angle);
    const float z     = rad * std::sin(angle);
    Npc* n = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{x, 50.f, z});
    CHECK(n != nullptr);
    if(n != nullptr)
      nearNpcs.push_back(n);
    }
  for(size_t i = 0; i < kRimCount; ++i) {
    const float angle = (float(i) / float(kRimCount)) * 6.2831853f;
    const float rad   = (i & 1u) ? 3050.f : 6300.f; // AiFar just outside 3000 rim, and AiFar2 > 6000
    Npc* n = world->addNpc(hero->instanceSymbol(),
                           Tempest::Vec3{rad * std::cos(angle), 50.f, rad * std::sin(angle)});
    CHECK(n != nullptr);
    if(n != nullptr)
      rimNpcs.push_back(n);
    }
  CHECK(nearNpcs.size() == kNearCount);
  CHECK(rimNpcs.size() == kRimCount);
  if(nearNpcs.size() != kNearCount || rimNpcs.size() != kRimCount)
    return;

  // Initialize landscape/physics once while all NPCs are neutral.
  session->tick(16);
  WorldNpcCellsContract::refreshNpcCells(wobj);
  WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());

  // Configure mixed guilds (human vs monster GIL_WOLF), attitudes to player, senses, and senses_range.
  const int32_t senseRanges[] = {0, -400, 350, 700, 1200, 2000, 4500, 120000};
  for(size_t i = 0; i < nearNpcs.size(); ++i) {
    Npc& n = *nearNpcs[i];
    if((i % 7u) == 0u)
      n.mutableHandle().guild = int32_t(GIL_WOLF); // hostile to humans & player
    else if((i % 11u) == 0u)
      n.setAttitude(ATT_HOSTILE); // human hostile to player
    n.setSensesRange(senseRanges[i % (sizeof(senseRanges) / sizeof(senseRanges[0]))]);
    if((i % 13u) == 0u)
      n.setSenses(int32_t(SensesBit::SENSE_SEE)); // ray-tested only
    else if((i % 17u) == 0u)
      n.setSenses(0); // blind/deaf/nosmell
    }
  for(size_t i = 0; i < rimNpcs.size(); ++i) {
    Npc& r = *rimNpcs[i];
    r.mutableHandle().guild = int32_t(GIL_WOLF); // hostile rim monster just outside 3000 cm
    r.setSensesRange(2000);
    if(i < 4u)
      killNpc(r); // dead rim NPC outside npcNear
    }

  // Zero dead bodies in npcNear (only AiFar rim dead bodies exist!): bodyCandidateVisits must be 0.
  {
    CHECK(WorldNpcCellsContract::hasDeadNpcs(wobj));
    ScopedNearestProbeGuard probeGuard(wobj);
    CHECK(WorldNpcCellsContract::nearNpcSpatial(wobj).deadEntries.empty());
    for(Npc* n : nearNpcs) {
      Npc* expectedBody = baselineUpdateNearestBody(wobj, *n);
      Npc* actualBody   = WorldNpcCellsContract::updateNearestBody(*n);
      CHECK(actualBody == expectedBody);
      CHECK(actualBody == nullptr);
      }
    CHECK(probeGuard.probe.bodyCalls == nearNpcs.size());
    CHECK(probeGuard.probe.bodyCandidateVisits == 0);
    CHECK(probeGuard.probe.bodyNpcDerefs == 0);
  }

  // Living unconscious NPCs (isUnconscious && !isDead) must be skipped by both updateNearestEnemy and updateNearestBody.
  for(size_t idx : {size_t(5), size_t(14), size_t(28), size_t(35)}) {
    CHECK(nearNpcs[idx]->startState(fnUnconscious, ""));
    CHECK(nearNpcs[idx]->isUnconscious());
    CHECK(nearNpcs[idx]->isDown());
    CHECK(!nearNpcs[idx]->isDead());
    }

  // Few dead bodies in npcNear (4 dead bodies: monster + humans, scattered).
  for(size_t idx : {size_t(3), size_t(77), size_t(210), size_t(490)})
    killNpc(*nearNpcs[idx]);

  auto verifyFullParity = [&](const char* /*label*/, bool checkPolicyGate) {
    for(const auto& up : WorldNpcCellsContract::npcArr(wobj)) {
      Npc& n = *up;
      if(checkPolicyGate && n.processPolicy() != NpcProcessPolicy::AiNormal) {
        Npc* sentinel = nearNpcs[1];
        WorldNpcCellsContract::setNearestEnemyPtr(n, sentinel);
        CHECK(WorldNpcCellsContract::updateNearestEnemy(n) == nullptr);
        CHECK(WorldNpcCellsContract::nearestEnemyPtr(n) == sentinel); // not cleared on non-AiNormal early exit
        CHECK(WorldNpcCellsContract::updateNearestBody(n) == nullptr);
        WorldNpcCellsContract::setNearestEnemyPtr(n, nullptr);
        continue;
        }
      Npc* expectedEnemy = baselineUpdateNearestEnemy(wobj, n);
      Npc* actualEnemy   = WorldNpcCellsContract::updateNearestEnemy(n);
      CHECK(actualEnemy == expectedEnemy);
      CHECK(WorldNpcCellsContract::nearestEnemyPtr(n) == expectedEnemy);

      Npc* expectedBody = baselineUpdateNearestBody(wobj, n);
      Npc* actualBody   = WorldNpcCellsContract::updateNearestBody(n);
      CHECK(actualBody == expectedBody);
      }
    };

  verifyFullParity("initial_mixed_4dead", true);

  // Randomized multi-step parity: positions, senses_range, sticky nearestEnemy, mid-sweep mutations.
  for(int round = 0; round < 4; ++round) {
    for(size_t i = 0; i < nearNpcs.size(); ++i) {
      if((i % 5u) == 0u && !nearNpcs[i]->isDead()) {
        const float angle = randFloat(0.f, 6.2831853f);
        const float rad   = std::sqrt(randFloat(0.f, 1.f)) * 2700.f;
        const float y     = 50.f + randFloat(-60.f, 60.f);
        nearNpcs[i]->setPosition(Tempest::Vec3{rad * std::cos(angle), y, rad * std::sin(angle)});
        nearNpcs[i]->updateTransform();
        }
      if((i % 9u) == 0u)
        nearNpcs[i]->setSensesRange(senseRanges[(size_t(round) + i) % (sizeof(senseRanges) / sizeof(senseRanges[0]))]);
      }
    WorldNpcCellsContract::refreshNpcCells(wobj);
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());

    // Pre-seed sticky nearestEnemy on half of the crowd (including dead/unconscious/out-of-range/valid).
    for(size_t i = 0; i < nearNpcs.size(); ++i) {
      if((i % 2u) == 0u)
        WorldNpcCellsContract::setNearestEnemyPtr(*nearNpcs[i], nearNpcs[(i * 7u + 7u) % nearNpcs.size()]);
      else
        WorldNpcCellsContract::setNearestEnemyPtr(*nearNpcs[i], nullptr);
      }
    verifyFullParity("randomized_round", false);
    }

  // Exact equal-distance ties (coincident and symmetric across 4 cells) + zero/negative senses_range + sticky tie wins.
  {
    Npc* probeSelf = nearNpcs[100];
    Npc* foeA      = nearNpcs[7];   // smaller nearIdx
    Npc* foeB      = nearNpcs[140]; // middle nearIdx
    Npc* foeC      = nearNpcs[350]; // larger nearIdx
    Npc* bodyA     = nearNpcs[3];
    Npc* bodyB     = nearNpcs[210];
    CHECK(foeA != nullptr && foeB != nullptr && foeC != nullptr);
    foeA->mutableHandle().guild = int32_t(GIL_WOLF);
    foeB->mutableHandle().guild = int32_t(GIL_WOLF);
    foeC->mutableHandle().guild = int32_t(GIL_WOLF);
    probeSelf->mutableHandle().guild = int32_t(GIL_NONE);
    probeSelf->setSenses(int32_t(SensesBit::SENSE_SEE | SensesBit::SENSE_HEAR | SensesBit::SENSE_SMELL));
    WorldNpcCellsContract::setNearestEnemyPtr(*probeSelf, nullptr);

    // Clear any random crowd neighbors within 500 cm of (512, 50, 512) so tie-breaking is deterministic.
    for(Npc* n : nearNpcs) {
      if(n == probeSelf || n == foeA || n == foeB || n == foeC || n == bodyA || n == bodyB)
        continue;
      const auto dp = n->position() - Tempest::Vec3{512.f, 50.f, 512.f};
      if(dp.x * dp.x + dp.z * dp.z < 500.f * 500.f) {
        n->setPosition(Tempest::Vec3{-2000.f, 50.f, -2000.f});
        n->updateTransform();
        }
      }

    // Place probeSelf right on a 512 cm cell boundary (512, 50, 512) and test coincident zero senses_range.
    probeSelf->setPosition(Tempest::Vec3{512.f, 50.f, 512.f});
    probeSelf->updateTransform();
    foeA->setPosition(Tempest::Vec3{512.f, 50.f, 512.f});
    foeA->updateTransform();
    foeB->setPosition(Tempest::Vec3{512.f, 50.f, 512.f});
    foeB->updateTransform();
    foeC->setPosition(Tempest::Vec3{512.f, 50.f, 512.f});
    foeC->updateTransform();
    probeSelf->setSensesRange(0);
    WorldNpcCellsContract::refreshNpcCells(wobj);
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());

    Npc* expZero = baselineUpdateNearestEnemy(wobj, *probeSelf);
    Npc* actZero = WorldNpcCellsContract::updateNearestEnemy(*probeSelf);
    CHECK(actZero == expZero && actZero == foeA);

    // Symmetric (+/-100, 0, +/-100) across 4 different 512-cm cells around (512, 50, 512): smallest nearIdx must win.
    probeSelf->setSensesRange(400);
    WorldNpcCellsContract::setNearestEnemyPtr(*probeSelf, nullptr);
    foeC->setPosition(Tempest::Vec3{412.f, 50.f, 412.f}); // cell (0,0) - visited first in (cx,cz) loop!
    foeC->updateTransform();
    foeB->setPosition(Tempest::Vec3{612.f, 50.f, 412.f}); // cell (1,0)
    foeB->updateTransform();
    foeA->setPosition(Tempest::Vec3{612.f, 50.f, 612.f}); // cell (1,1) - visited last in (cx,cz) loop, smallest nearIdx!
    foeA->updateTransform();
    Npc* expSym = baselineUpdateNearestEnemy(wobj, *probeSelf);
    Npc* actSym = WorldNpcCellsContract::updateNearestEnemy(*probeSelf);
    CHECK(actSym == expSym && actSym == foeA);

    // Sticky tie-break: set sticky nearestEnemy to foeC (largest nearIdx, equal distance) -> sticky must win!
    WorldNpcCellsContract::setNearestEnemyPtr(*probeSelf, foeC);
    Npc* expStickyTie = baselineUpdateNearestEnemy(wobj, *probeSelf);
    Npc* actStickyTie = WorldNpcCellsContract::updateNearestEnemy(*probeSelf);
    CHECK(actStickyTie == expStickyTie && actStickyTie == foeC);

    // Body symmetric tie-break across 4 cells.
    bodyB->setPosition(Tempest::Vec3{412.f, 50.f, 412.f});
    bodyB->updateTransform();
    bodyA->setPosition(Tempest::Vec3{612.f, 50.f, 612.f});
    bodyA->updateTransform();
    Npc* expBodySym = baselineUpdateNearestBody(wobj, *probeSelf);
    Npc* actBodySym = WorldNpcCellsContract::updateNearestBody(*probeSelf);
    CHECK(actBodySym == expBodySym && actBodySym == bodyA);

    // Negative senses_range (-400 => sq = 160000) matches symmetric foes at distance sqrt(100^2+100^2)=141.4.
    probeSelf->setSensesRange(-400);
    WorldNpcCellsContract::setNearestEnemyPtr(*probeSelf, nullptr);
    CHECK(WorldNpcCellsContract::updateNearestEnemy(*probeSelf) == baselineUpdateNearestEnemy(wobj, *probeSelf));
    CHECK(WorldNpcCellsContract::updateNearestBody(*probeSelf) == baselineUpdateNearestBody(wobj, *probeSelf));
  }

  // Mid-sweep mutation invalidation (setPosition, kill, clearState without calling updateNpcPolicies in between).
  {
    Npc* obs  = nearNpcs[101];
    Npc* foe  = nearNpcs[21];
    Npc* body = nearNpcs[77];
    obs->mutableHandle().guild = int32_t(GIL_NONE);
    obs->setSensesRange(1000);
    obs->setSenses(int32_t(SensesBit::SENSE_SEE | SensesBit::SENSE_HEAR | SensesBit::SENSE_SMELL));
    obs->setPosition(Tempest::Vec3{1000.f, 50.f, 1000.f});
    obs->updateTransform();
    foe->mutableHandle().guild = int32_t(GIL_WOLF);
    foe->setPosition(Tempest::Vec3{1200.f, 50.f, 1000.f});
    foe->updateTransform();
    body->setPosition(Tempest::Vec3{1150.f, 50.f, 1000.f});
    body->updateTransform();
    // Clear any random crowd neighbors within 250 cm of (1000, 50, 1000) for deterministic mid-sweep checks.
    Npc* freshVictim = nearNpcs[102];
    for(Npc* n : nearNpcs) {
      if(n == obs || n == foe || n == body || n == freshVictim)
        continue;
      const auto dp = n->position() - Tempest::Vec3{1000.f, 50.f, 1000.f};
      if(dp.x * dp.x + dp.z * dp.z < 250.f * 250.f) {
        n->setPosition(Tempest::Vec3{-2100.f, 50.f, -2100.f});
        n->updateTransform();
        }
      }
    WorldNpcCellsContract::refreshNpcCells(wobj);
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());

    // Build spatial cache once.
    WorldNpcCellsContract::setNearestEnemyPtr(*obs, nullptr);
    CHECK(WorldNpcCellsContract::updateNearestEnemy(*obs) == baselineUpdateNearestEnemy(wobj, *obs));
    CHECK(WorldNpcCellsContract::updateNearestBody(*obs) == baselineUpdateNearestBody(wobj, *obs));
    CHECK(!WorldNpcCellsContract::nearSpatialDirty(wobj));

    // Move foe closer via setPosition -> must mark nearSpatialDirty and match baseline on immediate query.
    foe->setPosition(Tempest::Vec3{1020.f, 50.f, 1000.f});
    foe->updateTransform();
    CHECK(WorldNpcCellsContract::nearSpatialDirty(wobj));
    WorldNpcCellsContract::setNearestEnemyPtr(*obs, nullptr);
    CHECK(WorldNpcCellsContract::updateNearestEnemy(*obs) == baselineUpdateNearestEnemy(wobj, *obs));

    // Kill an NPC mid-sweep -> must mark nearSpatialDirty / update deadEntries.
    freshVictim->setPosition(Tempest::Vec3{1010.f, 50.f, 1000.f});
    freshVictim->updateTransform();
    killNpc(*freshVictim);
    CHECK(WorldNpcCellsContract::nearSpatialDirty(wobj));
    CHECK(WorldNpcCellsContract::updateNearestBody(*obs) == baselineUpdateNearestBody(wobj, *obs));
    CHECK(WorldNpcCellsContract::updateNearestBody(*obs) == freshVictim);

    // Revive freshVictim mid-sweep via clearState(true) -> must invalidate and revert to previous body.
    freshVictim->clearState(true);
    CHECK(!freshVictim->isDead());
    CHECK(WorldNpcCellsContract::nearSpatialDirty(wobj));
    CHECK(WorldNpcCellsContract::updateNearestBody(*obs) == baselineUpdateNearestBody(wobj, *obs));
  }

  // keepsNearPolicy + non-npcNear rim boundary + extreme coordinate (> CoordLimit = 1e7f) fallback parity.
  {
    Npc* keptFoe  = rimNpcs[10];
    Npc* keptBody = rimNpcs[11];
    Npc* rimPlain = rimNpcs[12];
    keptFoe->clearState(true);
    keptFoe->mutableHandle().guild = int32_t(GIL_WOLF);
    keptFoe->setPosition(Tempest::Vec3{3060.f, 50.f, 0.f}); // kept in npcNear outside 3000 rim
    keptFoe->updateTransform();

    killNpc(*keptBody);
    keptBody->setPosition(Tempest::Vec3{3070.f, 50.f, 0.f}); // kept in npcNear outside 3000 rim
    keptBody->updateTransform();

    rimPlain->clearState(true);
    rimPlain->mutableHandle().guild = int32_t(GIL_WOLF);
    rimPlain->setPosition(Tempest::Vec3{3040.f, 50.f, 0.f}); // closer to observer, but NOT in npcNear!
    rimPlain->updateTransform();

    Npc* observer = nearNpcs[103];
    observer->mutableHandle().guild = int32_t(GIL_NONE);
    observer->setSensesRange(2500);
    observer->setPosition(Tempest::Vec3{2950.f, 50.f, 0.f}); // inside 3000 rim, >=250 cm from crowd
    observer->updateTransform();

    g_keptNearTargetA = keptFoe;
    g_keptNearTargetB = keptBody;
    SimHooks::NavDemosCallbacks hookCb = SimHooks::navDemos();
    hookCb.hasFullSimulationActors = []() -> bool { return true; };
    hookCb.fullSimulation          = [](const Npc& n) -> bool {
      return &n == g_keptNearTargetA || &n == g_keptNearTargetB;
      };
    {
      ScopedNavDemosGuard navGuard(hookCb);
      WorldNpcCellsContract::refreshNpcCells(wobj);
      WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());

      WorldNpcCellsContract::setNearestEnemyPtr(*observer, nullptr);
      Npc* expEnem = baselineUpdateNearestEnemy(wobj, *observer);
      Npc* actEnem = WorldNpcCellsContract::updateNearestEnemy(*observer);
      CHECK(actEnem == expEnem && actEnem == keptFoe);
      CHECK(actEnem != rimPlain); // AiFar non-npcNear excluded even though closer

      Npc* expBod = baselineUpdateNearestBody(wobj, *observer);
      Npc* actBod = WorldNpcCellsContract::updateNearestBody(*observer);
      CHECK(actBod == expBod && actBod == keptBody);

      // Extreme coordinate (> CoordLimit = 1e7f) on keptFoe triggers safe linear fallback without UB.
      keptFoe->setPosition(Tempest::Vec3{1.5e7f, 50.f, 1.5e7f});
      keptFoe->updateTransform();
      WorldNpcCellsContract::refreshNpcCells(wobj);
      WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
      CHECK(!WorldNpcCellsContract::nearNpcSpatial(wobj).useGrid);
      WorldNpcCellsContract::setNearestEnemyPtr(*observer, nullptr);
      CHECK(WorldNpcCellsContract::updateNearestEnemy(*observer) == baselineUpdateNearestEnemy(wobj, *observer));
      CHECK(WorldNpcCellsContract::updateNearestBody(*observer) == baselineUpdateNearestBody(wobj, *observer));
    }
    g_keptNearTargetA = nullptr;
    g_keptNearTargetB = nullptr;
    keptFoe->setPosition(Tempest::Vec3{3500.f, 50.f, 0.f});
    keptFoe->updateTransform();
    keptBody->setPosition(Tempest::Vec3{3600.f, 50.f, 0.f});
    keptBody->updateTransform();
    WorldNpcCellsContract::refreshNpcCells(wobj);
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
  }

  // takeNpc during active NpcNearIterGuard (UAF safety on NearNpcSpatial::rebuild).
  {
    Npc* victim = nearNpcs.back();
    nearNpcs.pop_back();
    for(const auto& up : WorldNpcCellsContract::npcArr(wobj)) {
      if(WorldNpcCellsContract::nearestEnemyPtr(*up) == victim)
        WorldNpcCellsContract::setNearestEnemyPtr(*up, nullptr);
      }
    {
      WorldNpcCellsContract::NpcNearIterGuard iterGuard(wobj);
      auto taken = wobj.takeNpc(victim);
      CHECK(taken != nullptr);
      taken.reset(); // destroyed while pointer still resides in npcNear & npcNearPendingErase!
      CHECK(!WorldNpcCellsContract::npcNearPendingErase(wobj).empty());
      CHECK(WorldNpcCellsContract::nearSpatialDirty(wobj));

      for(size_t i = 0; i < 32u && i < nearNpcs.size(); ++i) {
        Npc& n = *nearNpcs[i];
        WorldNpcCellsContract::setNearestEnemyPtr(n, nullptr);
        CHECK(WorldNpcCellsContract::updateNearestEnemy(n) == baselineUpdateNearestEnemy(wobj, n));
        CHECK(WorldNpcCellsContract::updateNearestBody(n) == baselineUpdateNearestBody(wobj, n));
        }
    }
    CHECK(WorldNpcCellsContract::npcNearPendingErase(wobj).empty());
    verifyFullParity("post_iter_guard_flush", false);
  }

  // Many dead bodies (> DeadLinearLimit = 32) parity & local-density pruning.
  {
    size_t deadInNear = 0;
    for(Npc* n : nearNpcs)
      if(n->isDead())
        ++deadInNear;
    for(size_t i = 0; i < nearNpcs.size() && deadInNear < 64u; ++i) {
      if(!nearNpcs[i]->isDead()) {
        killNpc(*nearNpcs[i]);
        ++deadInNear;
        }
      }
    CHECK(deadInNear >= 64u);
    WorldNpcCellsContract::refreshNpcCells(wobj);
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hero->position());
    for(Npc* n : nearNpcs)
      WorldNpcCellsContract::setNearestEnemyPtr(*n, nullptr);
    verifyFullParity("many_dead_64", false);
  }

  // Zero-allocation steady state via ScopedAllocCounter (both cached query sweep and warmed dirty rebuild).
  {
    for(Npc* n : nearNpcs) {
      n->setSensesRange(500);
      WorldNpcCellsContract::setNearestEnemyPtr(*n, nullptr);
      }
    // Warm up spatial buffers and one dirty rebuild.
    (void)WorldNpcCellsContract::nearNpcSpatial(wobj);
    nearNpcs[10]->setPosition(nearNpcs[10]->position() + Tempest::Vec3{10.f, 0.f, 0.f});
    nearNpcs[10]->updateTransform();
    (void)WorldNpcCellsContract::nearNpcSpatial(wobj);

    uint64_t steadyAllocs = 0, steadyBytes = 0;
    {
      ScopedAllocCounter c(steadyAllocs, steadyBytes);
      for(Npc* n : nearNpcs) {
        (void)WorldNpcCellsContract::updateNearestEnemy(*n);
        (void)WorldNpcCellsContract::updateNearestBody(*n);
        }
    }
    if(kCanCountAllocs)
      CHECK(steadyAllocs == 0 && steadyBytes == 0);

    // Dirty rebuild after position change with unchanged npcNear size must also reuse capacities (0 allocs).
    nearNpcs[10]->setPosition(nearNpcs[10]->position() - Tempest::Vec3{10.f, 0.f, 0.f});
    nearNpcs[10]->updateTransform();
    uint64_t rebuildAllocs = 0, rebuildBytes = 0;
    {
      ScopedAllocCounter c(rebuildAllocs, rebuildBytes);
      for(Npc* n : nearNpcs) {
        (void)WorldNpcCellsContract::updateNearestEnemy(*n);
        (void)WorldNpcCellsContract::updateNearestBody(*n);
        }
    }
    if(kCanCountAllocs)
      CHECK(rebuildAllocs == 0 && rebuildBytes == 0);
  }

  // Candidate-visit scaling proof at constant local density (120 cm spacing, senses_range=450, N=200, 600, 1200).
  {
    double avgEnemyVisits200  = 0.0;
    double avgEnemyVisits600  = 0.0;
    double avgEnemyVisits1200 = 0.0;

    for(size_t nTotal : {size_t(200), size_t(600), size_t(1200)}) {
      auto scaleSess = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
      auto* sw       = scaleSess->world();
      auto* sh       = scaleSess->player();
      CHECK(sw != nullptr && sh != nullptr);
      if(sw == nullptr || sh == nullptr)
        continue;
      auto& swo = WorldNpcCellsContract::wobj(*sw);
      configureHeadlessCamera(*scaleSess, Tempest::Vec3{0.f, 200.f, 0.f});
      sh->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
      sh->updateTransform();

      const size_t side = static_cast<size_t>(std::ceil(std::sqrt(double(nTotal))));
      const float  half = float(side - 1u) * 60.f;
      std::vector<Npc*> crowd;
      crowd.reserve(nTotal);
      for(size_t i = 0; i < nTotal; ++i) {
        const float gx = float(i % side) * 120.f - half;
        const float gz = float(i / side) * 120.f - half;
        Npc* n = sw->addNpc(sh->instanceSymbol(), Tempest::Vec3{gx, 50.f, gz});
        CHECK(n != nullptr);
        if(n != nullptr)
          crowd.push_back(n);
        }
      scaleSess->tick(16);
      WorldNpcCellsContract::refreshNpcCells(swo);
      WorldNpcCellsContract::updateNpcPolicies(swo, sh, sh->position());
      CHECK(swo.npcNearList().size() == nTotal + 1u); // all NPCs + hero within 3000 cm

      for(size_t i = 0; i < crowd.size(); ++i) {
        crowd[i]->setSensesRange(450);
        if((i % 10u) == 0u)
          crowd[i]->mutableHandle().guild = int32_t(GIL_WOLF);
        }
      for(size_t i = 0; i < 4u && i < crowd.size(); ++i)
        killNpc(*crowd[i * 37u % crowd.size()]);

      (void)WorldNpcCellsContract::nearNpcSpatial(swo); // warmup build outside probe
      ScopedNearestProbeGuard probeGuard(swo);
      for(Npc* n : crowd) {
        if(n->isDead())
          continue;
        (void)WorldNpcCellsContract::updateNearestEnemy(*n);
        (void)WorldNpcCellsContract::updateNearestBody(*n);
        }
      const double avgEnemy = probeGuard.probe.enemyCalls > 0
          ? double(probeGuard.probe.enemyCandidateVisits) / double(probeGuard.probe.enemyCalls)
          : 0.0;
      const double avgBody  = probeGuard.probe.bodyCalls > 0
          ? double(probeGuard.probe.bodyCandidateVisits) / double(probeGuard.probe.bodyCalls)
          : 0.0;
      CHECK(probeGuard.probe.spatialBuilds == 0);
      CHECK(probeGuard.probe.bodyCandidateVisits <= probeGuard.probe.bodyCalls * 4u);
      CHECK(avgEnemy < double(nTotal) * 0.9);
      if(nTotal == 200) avgEnemyVisits200   = avgEnemy;
      if(nTotal == 600) avgEnemyVisits600   = avgEnemy;
      if(nTotal == 1200) avgEnemyVisits1200 = avgEnemy;
      std::printf("PROBE nearest_scaling N=%zu enemy_calls=%llu enemy_visits=%llu avg_enemy_visits=%.1f "
                  "enemy_derefs=%llu body_calls=%llu body_visits=%llu avg_body_visits=%.1f\n",
                  nTotal,
                  static_cast<unsigned long long>(probeGuard.probe.enemyCalls),
                  static_cast<unsigned long long>(probeGuard.probe.enemyCandidateVisits),
                  avgEnemy,
                  static_cast<unsigned long long>(probeGuard.probe.enemyNpcDerefs),
                  static_cast<unsigned long long>(probeGuard.probe.bodyCalls),
                  static_cast<unsigned long long>(probeGuard.probe.bodyCandidateVisits),
                  avgBody);
      }
    // Constant local density: 6x larger N (200 -> 1200) keeps per-query enemy visits bounded (< 2.5x of N=200),
    // rather than scaling linearly with N (6x) or N^2 (36x total).
    CHECK(avgEnemyVisits1200 <= avgEnemyVisits200 * 2.5 + 1.0);
    CHECK(avgEnemyVisits600  <= avgEnemyVisits200 * 2.5 + 1.0);
  }

  // End-to-end Npc::perceptionProcess(*hero) & WorldObjects::tick parity/probe check.
  {
    auto tickSess = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* tw      = tickSess->world();
    auto* th      = tickSess->player();
    CHECK(tw != nullptr && th != nullptr);
    if(tw != nullptr && th != nullptr) {
      auto& two = WorldNpcCellsContract::wobj(*tw);
      configureHeadlessCamera(*tickSess, Tempest::Vec3{0.f, 200.f, 0.f});
      th->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
      th->updateTransform();

      std::vector<Npc*> actors;
      for(size_t i = 0; i < 240; ++i) {
        const float angle = (float(i) / 240.f) * 6.2831853f;
        const float rad   = 400.f + float(i % 12u) * 180.f;
        Npc* n = tw->addNpc(th->instanceSymbol(), Tempest::Vec3{rad * std::cos(angle), 50.f, rad * std::sin(angle)});
        CHECK(n != nullptr);
        if(n != nullptr)
          actors.push_back(n);
        }
      tickSess->tick(16);
      for(size_t i = 0; i < actors.size(); ++i) {
        actors[i]->setSensesRange(600);
        actors[i]->setPerceptionEnable(PERC_ASSESSENEMY, fnAssessEnemy.ptr);
        actors[i]->setPerceptionEnable(PERC_ASSESSBODY,  fnAssessBody.ptr);
        WorldNpcCellsContract::setPerceptionNextTime(*actors[i], 0);
        if((i % 8u) == 0u)
          actors[i]->mutableHandle().guild = int32_t(GIL_WOLF);
        }
      for(size_t i : {size_t(3), size_t(45), size_t(120)})
        killNpc(*actors[i]);

      // Non-positional noteNpcCellChange (e.g. group aggro setTarget) must NOT invalidate nearSpatial.
      (void)WorldNpcCellsContract::nearNpcSpatial(two);
      CHECK(!WorldNpcCellsContract::nearSpatialDirty(two));
      {
        ScopedNearestProbeGuard aggroProbe(two);
        Npc*                    aggroTarget = actors[0];
        for(Npc* a : actors) {
          if(!a->isDead() && a != aggroTarget)
            a->setTarget(aggroTarget);
          }
        CHECK(!WorldNpcCellsContract::nearSpatialDirty(two));
        for(Npc* a : actors) {
          if(!a->isDead()) {
            (void)WorldNpcCellsContract::updateNearestEnemy(*a);
            (void)WorldNpcCellsContract::updateNearestBody(*a);
            }
          }
        CHECK(aggroProbe.probe.spatialBuilds == 0u);
        for(Npc* a : actors) {
          if(a->target() != nullptr)
            a->setTarget(nullptr);
          }
        CHECK(!WorldNpcCellsContract::nearSpatialDirty(two));
      }

      ScopedNearestProbeGuard probeGuard(two);
      WorldNpcCellsContract::tick(two, 16, 16);
      CHECK(probeGuard.probe.enemyCalls >= 200u);
      CHECK(probeGuard.probe.bodyCalls >= 200u);
      CHECK(probeGuard.probe.spatialBuilds <= 1u);
      CHECK(probeGuard.probe.enemyCandidateVisits < two.npcNearList().size() * two.npcNearList().size() / 2u);
      CHECK(probeGuard.probe.bodyCandidateVisits <= probeGuard.probe.bodyCalls * 3u);
      }
  }

  // Paired A/B/B/A speedup telemetry on 600+ AiNormal NPCs (updateNearestEnemy & updateNearestBody).
  {
    auto benchSess = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* bw       = benchSess->world();
    auto* bh       = benchSess->player();
    CHECK(bw != nullptr && bh != nullptr);
    if(bw != nullptr && bh != nullptr) {
      auto& bwo = WorldNpcCellsContract::wobj(*bw);
      configureHeadlessCamera(*benchSess, Tempest::Vec3{0.f, 200.f, 0.f});
      bh->setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
      bh->updateTransform();

      constexpr size_t kBenchN = 625;
      std::vector<Npc*> crowd;
      crowd.reserve(kBenchN);
      for(size_t i = 0; i < kBenchN; ++i) {
        const float gx = float(i % 25u) * 150.f - 1800.f;
        const float gz = float(i / 25u) * 150.f - 1800.f;
        Npc* n = bw->addNpc(bh->instanceSymbol(), Tempest::Vec3{gx, 50.f, gz});
        CHECK(n != nullptr);
        if(n != nullptr)
          crowd.push_back(n);
        }
      benchSess->tick(16);
      WorldNpcCellsContract::refreshNpcCells(bwo);
      WorldNpcCellsContract::updateNpcPolicies(bwo, bh, bh->position());

      for(size_t i = 0; i < crowd.size(); ++i) {
        crowd[i]->setSensesRange(600);
        if((i % 9u) == 0u)
          crowd[i]->mutableHandle().guild = int32_t(GIL_WOLF);
        }
      for(size_t i = 0; i < 4u; ++i)
        killNpc(*crowd[(i * 137u) % crowd.size()]);

      (void)WorldNpcCellsContract::nearNpcSpatial(bwo);

      constexpr size_t kWarmup = 3;
      constexpr size_t kRounds = 12;
      using Clock = std::chrono::steady_clock;

      auto runPairedEnemy = [&]() {
        std::vector<double> baseUs, optUs;
        baseUs.reserve(kRounds);
        optUs.reserve(kRounds);
        uint64_t baseVisits = 0, optVisits = 0, optDerefs = 0;
        uintptr_t baseHash = 0, optHash = 0;

        for(size_t r = 0; r < kWarmup + kRounds; ++r) {
          auto runBase = [&]() -> double {
            uintptr_t acc = 0;
            uint64_t  vis = 0;
            for(Npc* n : crowd)
              WorldNpcCellsContract::setNearestEnemyPtr(*n, nullptr);
            const auto t0 = Clock::now();
            for(Npc* n : crowd) {
              if(!n->isDead())
                acc ^= reinterpret_cast<uintptr_t>(baselineUpdateNearestEnemy(bwo, *n, &vis));
              }
            const auto t1 = Clock::now();
            baseVisits = vis;
            baseHash   = acc;
            return std::chrono::duration<double, std::micro>(t1 - t0).count();
            };
          auto runOpt = [&]() -> double {
            uintptr_t acc = 0;
            for(Npc* n : crowd)
              WorldNpcCellsContract::setNearestEnemyPtr(*n, nullptr);
            const auto t0 = Clock::now();
            for(Npc* n : crowd) {
              if(!n->isDead())
                acc ^= reinterpret_cast<uintptr_t>(WorldNpcCellsContract::updateNearestEnemy(*n));
              }
            const auto t1 = Clock::now();
            optHash = acc;
            return std::chrono::duration<double, std::micro>(t1 - t0).count();
            };

          double b = 0.0, a = 0.0;
          if((r & 1u) == 0u) {
            b = runBase();
            a = runOpt();
            } else {
            a = runOpt();
            b = runBase();
            }
          CHECK(baseHash == optHash);
          if(r >= kWarmup) {
            baseUs.push_back(b);
            optUs.push_back(a);
            }
          }
        {
          ScopedNearestProbeGuard pg(bwo);
          for(Npc* n : crowd) {
            if(!n->isDead()) {
              WorldNpcCellsContract::setNearestEnemyPtr(*n, nullptr);
              (void)WorldNpcCellsContract::updateNearestEnemy(*n);
              }
            }
          optVisits = pg.probe.enemyCandidateVisits;
          optDerefs = pg.probe.enemyNpcDerefs;
        }
        const auto bs = summarizeNearestUs(baseUs);
        const auto os = summarizeNearestUs(optUs);
        const double speedup = (os.medianUs > 0.0) ? (bs.medianUs / os.medianUs) : 0.0;
        std::printf("BENCH nearest_enemy_625 N=%zu rounds=%zu base_visits=%llu opt_visits=%llu opt_derefs=%llu "
                    "base_p50_us=%.1f base_p95_us=%.1f opt_p50_us=%.1f opt_p95_us=%.1f speedup=%.2fx\n",
                    kBenchN, kRounds,
                    static_cast<unsigned long long>(baseVisits),
                    static_cast<unsigned long long>(optVisits),
                    static_cast<unsigned long long>(optDerefs),
                    bs.medianUs, bs.p95Us, os.medianUs, os.p95Us, speedup);
        };

      auto runPairedBody = [&](const char* label) {
        std::vector<double> baseUs, optUs;
        baseUs.reserve(kRounds);
        optUs.reserve(kRounds);
        uint64_t baseVisits = 0, optVisits = 0, optDerefs = 0;
        uintptr_t baseHash = 0, optHash = 0;

        for(size_t r = 0; r < kWarmup + kRounds; ++r) {
          auto runBase = [&]() -> double {
            uintptr_t acc = 0;
            uint64_t  vis = 0;
            const auto t0 = Clock::now();
            for(Npc* n : crowd) {
              if(!n->isDead())
                acc ^= reinterpret_cast<uintptr_t>(baselineUpdateNearestBody(bwo, *n, &vis));
              }
            const auto t1 = Clock::now();
            baseVisits = vis;
            baseHash   = acc;
            return std::chrono::duration<double, std::micro>(t1 - t0).count();
            };
          auto runOpt = [&]() -> double {
            uintptr_t acc = 0;
            const auto t0 = Clock::now();
            for(Npc* n : crowd) {
              if(!n->isDead())
                acc ^= reinterpret_cast<uintptr_t>(WorldNpcCellsContract::updateNearestBody(*n));
              }
            const auto t1 = Clock::now();
            optHash = acc;
            return std::chrono::duration<double, std::micro>(t1 - t0).count();
            };

          double b = 0.0, a = 0.0;
          if((r & 1u) == 0u) {
            b = runBase();
            a = runOpt();
            } else {
            a = runOpt();
            b = runBase();
            }
          CHECK(baseHash == optHash);
          if(r >= kWarmup) {
            baseUs.push_back(b);
            optUs.push_back(a);
            }
          }
        {
          ScopedNearestProbeGuard pg(bwo);
          for(Npc* n : crowd) {
            if(!n->isDead())
              (void)WorldNpcCellsContract::updateNearestBody(*n);
            }
          optVisits = pg.probe.bodyCandidateVisits;
          optDerefs = pg.probe.bodyNpcDerefs;
        }
        const auto bs = summarizeNearestUs(baseUs);
        const auto os = summarizeNearestUs(optUs);
        const double speedup = (os.medianUs > 0.0) ? (bs.medianUs / os.medianUs) : 0.0;
        std::printf("BENCH %s N=%zu rounds=%zu base_visits=%llu opt_visits=%llu opt_derefs=%llu "
                    "base_p50_us=%.1f base_p95_us=%.1f opt_p50_us=%.1f opt_p95_us=%.1f speedup=%.2fx\n",
                    label, kBenchN, kRounds,
                    static_cast<unsigned long long>(baseVisits),
                    static_cast<unsigned long long>(optVisits),
                    static_cast<unsigned long long>(optDerefs),
                    bs.medianUs, bs.p95Us, os.medianUs, os.p95Us, speedup);
        };

      runPairedEnemy();
      runPairedBody("nearest_body_625_4dead");

      // Expand to 64 dead bodies to exercise grid-partitioned dead bucket queries.
      size_t deadCnt = 0;
      for(Npc* n : crowd)
        if(n->isDead())
          ++deadCnt;
      for(size_t i = 0; i < crowd.size() && deadCnt < 64u; ++i) {
        if(!crowd[i]->isDead()) {
          killNpc(*crowd[i]);
          ++deadCnt;
          }
        }
      (void)WorldNpcCellsContract::nearNpcSpatial(bwo);
      runPairedBody("nearest_body_625_64dead");
      }
  }
  }

} // namespace

int main(int argc, char** argv) {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_npccells_contract"};

  try {
    testNpcCellMapUnitAndParity();

    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       gameArgs[]  = {
      "gothic-world-npccells-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(gameArgs) / sizeof(gameArgs[0])), gameArgs);
    CHECK(cmd.isStandaloneGame());
    CHECK(cmd.rootPath().empty());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testCellsPoliciesAndTrackingSets(gothic);
    testSimTiersBodyCandidateGating(gothic);
    testServerPlayerTiers(gothic, false);
    testDetectNpcParityReentrancyAndZeroAlloc(gothic);
    testNearestEnemyAndBodyParityAndScaling(gothic);

    // Repeat the same route on actual cooked terrain, after all resident cases.
    const auto worlds = tmpGuard.path / "content" / "worlds";
    auto mesh = buildMeadowMesh();
    for(const auto* name : {"meadow", "ridge", "isle"}) {
      const auto dir = worlds / name;
      if(dir != worlds / "meadow") {
        mesh.name = dir == worlds / "ridge" ? "RIDGE.ZEN" : "ISLE.ZEN";
        writeWorldChunks(mesh, WorldChunkSource{mesh.name, 0, 0}, dir);
        }
      cookWorldChunks(dir);
      CHECK(cookCollisionBundle(dir).written);
      }
    // Keep the single-map automatic path separate from mandatory regional streaming.
    const auto preparation = worlds / "meadow" / "world-preparation.json";
    std::ofstream(preparation)
        << R"({"source_crc":0,"physics_streaming":true,"rotations_per_second":{},"landscape":[[0,100]]})";
    testServerPlayerTiers(gothic, true);
    fs::remove(preparation);

    // The height field is even in Z, so the two 384 m grids meet at equal heights.
    std::ofstream(worlds / "regions.json") << R"({
      "version":1,
      "regions":[
        {"id":"empty_game:ridge","world":"ridge","origin":[0,0,19200]},
        {"id":"empty_game:meadow","world":"meadow","origin":[0,0,-19200]},
        {"id":"empty_game:isle","world":"isle","origin":[-76800,0,0]}],
      "links":[
        {"id":"empty_game:road","kind":"seam","from":{"region":"empty_game:meadow","position":[0,0,19199]},
                                               "to":{"region":"empty_game:ridge","position":[0,0,-19200]}},
        {"id":"empty_game:gate","kind":"portal","from":{"region":"empty_game:ridge","position":[0,0,0]},
                                                 "to":{"region":"empty_game:isle","position":[0,0,0]}}]})";
    // A closure survives a crossing only if the package's live Luau runtime survives.
    std::ofstream(tmpGuard.path / "scripts" / "main.luau", std::ios::app) << R"(
local seamVisits = 0
local regions = {["empty_game:meadow"] = "M", ["empty_game:ridge"] = "R"}
local function crossed(ev, entering)
  local c = query.participant()
  if c then
    assert(c.player > 0 and c.actor == ev.entity and c.party == 1)
  else
    assert(ev.entity == query.hero_id())
  end
  local from, to = regions[ev.prev_region], regions[ev.next_region]
  assert(from and to and from ~= to)
  local key = "route_" .. (c and c.player or 0)
  local trace = (state.get(key) or "") .. (entering and "+" .. to or "-" .. from)
  world.transaction(function(tx)
    tx:set_state(key, trace)
    if entering then
      tx:once("first_crossing_" .. key, function() tx:add_xp(ev.entity, 10) end)
      if to == "R" then
        tx:once("discover_ridge", function() tx:add_xp(ev.entity, 20) end)
      end
    end
  end)
end
events.on("modkit:region_exit", function(ev) crossed(ev, false) end)
events.on("modkit:region_enter", function(ev) crossed(ev, true) end)
events.on("modkit:interact", function(ev)
  if ev.mob_id == "empty_game:seam" then
    seamVisits += 1
    world.transaction(function(tx) tx:set_state("seam_visits", seamVisits) end)
  end
end)
)";
    {
      GameSession local("meadow.zen", gothic.createStandaloneRules());
      checkRegionalGraph(local.world()->regionalGraph());
      CHECK(local.world()->physic()->movingTerrain());
      checkSeamRoundTrip(local, PlayerId::Local);
      auto& world=*local.world();
      auto& window=world.physic()->terrainWindow();
      const Tempest::Vec3 gate{2,1,38000};
      const auto area=[](const Tempest::Vec3& p) {
        return World::terrainDemand(p,NpcSimTiers::PhysicsRadius,0,0,0);
        };
      window.prime(area(gate));
      world.player()->setPosition(gate);
      uint64_t installed=0;
      CHECK(world.preparePhysicsStep(16,installed));
      const auto island=area({-76800,0,19200});
      CHECK(window.stats().prefetched>0 && !window.coversStep(island));
      world.player()->setPosition(gate-Tempest::Vec3{0,0,10});
      CHECK(world.preparePhysicsStep(16,installed));
      CHECK(window.stats().prefetched==0 && window.coversStep(area(gate)));
    }
    testServerPlayerTiers(gothic, true, true);
    testHostSeam(gothic, false);
    testHostSeam(gothic, true);
    if(argc == 3 && std::string_view(argv[1]) == "--write-regions") {
      const fs::path out(argv[2]);
      if(!fs::create_directory(out))
        throw std::runtime_error("Expected a new regional fixture directory");
      fs::copy(tmpGuard.path, out, fs::copy_options::recursive);
      }
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-npccells-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-npccells-contract: ALL PASSED\n");
  return 0;
  }
