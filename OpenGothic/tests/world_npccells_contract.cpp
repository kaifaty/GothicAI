// Headless C++ contract & zero-allocation verification for WorldObjects flat npcCells,
// intrusive DenseNpcSet tracking sets, updateSimTiers npcBodyCandidates gating,
// updateNpcPolicies, and detectNpc scratch reuse (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/animationlod.h"
#include "world/npcsimtier.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <atomic>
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
  using NpcCellMap  = WorldObjects::NpcCellMap;
  using DenseNpcSet = WorldObjects::DenseNpcSet;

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
  for(const auto& hp : heroPositions) {
    hero->setPosition(hp);
    hero->updateTransform();
    WorldNpcCellsContract::updateNpcPolicies(wobj, hero, hp);
    assertAllWorldCellAndSetInvariants(wobj);

    std::vector<Npc*> expectedNear;
    for(const auto& up : WorldNpcCellsContract::npcArr(wobj)) {
      const float d2 = (up->position() - hp).quadLength();
      if(d2 < 3000.f * 3000.f) {
        expectedNear.push_back(up.get());
        if(up.get() != hero)
          CHECK(up->processPolicy() == NpcProcessPolicy::AiNormal);
        } else {
        CHECK(up->processPolicy() == (d2 < 6000.f * 6000.f ? NpcProcessPolicy::AiFar : NpcProcessPolicy::AiFar2));
        }
      }
    CHECK(wobj.npcNearList() == expectedNear);
    }

  // Zero-alloc steady-state cell boundary crossing across two lone cells (exercises cell erase + freeList reuse).
  Npc& walker = *npcs[6];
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

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_npccells_contract"};

  try {
    testNpcCellMapUnitAndParity();

    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-npccells-contract",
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

    testCellsPoliciesAndTrackingSets(gothic);
    testSimTiersBodyCandidateGating(gothic);
    testDetectNpcParityReentrancyAndZeroAlloc(gothic);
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
