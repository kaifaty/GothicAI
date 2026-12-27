// Headless contract test, zero-allocation audit, baseline oracle parity,
// end-to-end Interactive loading & chestPlacement deduplication/removal checks
// for:
//   - ContentRegistry::isFieldPatched() zero-alloc target-indexed lookup
//   - ContentRegistry::findMobPlacement() frozen 4-tier index + unfrozen fallback
//   - WorldObjects::ChestPlacementIndex O(1) chestPlacement deduplication & removal
// (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/inventory.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "utils/ascii.h"
#include "world/objects/interactive.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "world_placement_fixture.h"
#include "worldchunks.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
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

struct InteractiveLoadContract final {
  using ChestPlacementIndex = WorldObjects::ChestPlacementIndex;

  static WorldObjects&       wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static const std::string& chestPlacement(const Interactive& mob) noexcept {
    static const std::string empty;
    return mob.containerLock ? mob.containerLock->chestPlacement : empty;
    }

  static bool sharedPlacement(const Interactive& mob) noexcept {
    return mob.containerLock ? mob.containerLock->sharedPlacement : false;
    }

  static uint32_t interactiveOrderIndex(const Interactive& mob) noexcept {
    return mob.interactiveOrderIndex;
    }

  static std::vector<Interactive*>& interactiveObj(WorldObjects& wo) noexcept {
    return wo.interactiveObj;
    }

  static const std::vector<Interactive*>& interactiveObj(const WorldObjects& wo) noexcept {
    return wo.interactiveObj;
    }

  static ChestPlacementIndex& chestIndex(WorldObjects& wo) noexcept {
    return wo.chestPlacementIndex;
    }

  static const ChestPlacementIndex& chestIndex(const WorldObjects& wo) noexcept {
    return wo.chestPlacementIndex;
    }

  static void chestIndexAdd(ChestPlacementIndex& idx, Interactive* obj) {
    idx.onAdd(obj);
    }

  static void chestIndexRebuild(ChestPlacementIndex& idx, const std::vector<Interactive*>& mobs) {
    idx.rebuild(mobs);
    }

  static void chestIndexClear(ChestPlacementIndex& idx) noexcept {
    idx.clear();
    }

  static size_t chestIndexIndexedCount(const ChestPlacementIndex& idx) noexcept {
    return idx.indexedCount;
    }

  static bool chestIndexDirty(const ChestPlacementIndex& idx) noexcept {
    return idx.dirty;
    }

  static size_t chestIndexBucketCount(const ChestPlacementIndex& idx) noexcept {
    return idx.byPlacement.size();
    }

  static std::pair<Interactive*, uint32_t> chestIndexBucket(const ChestPlacementIndex& idx,
                                                          std::string_view key) {
    const auto it = idx.byPlacement.find(key);
    if(it == idx.byPlacement.end())
      return {nullptr, 0u};
    return {it->second.rep, it->second.count};
    }

  static void reserveChestIndex(ChestPlacementIndex& idx, size_t n) {
    idx.byPlacement.reserve(n);
    }

  static size_t frozenMobPlacementKeyBuckets(const modkit::ContentRegistry& reg) noexcept {
    return reg.frozenMobPlacementsByKey.size();
    }

  static size_t frozenMobPlacementWorldBuckets(const modkit::ContentRegistry& reg) noexcept {
    return reg.frozenMobPlacementsByWorld.size();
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
    std::string       tmpl = (base / "gothic_interactive_load_contract_XXXXXX").string();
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
      fs::path        cand   = base / ("gothic_interactive_load_contract_" + std::to_string(suffix));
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

void writeTextFile(const fs::path& path, std::string_view text) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("Failed to write " + path.string());
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  if(!out.good())
    throw std::runtime_error("Failed to flush " + path.string());
  }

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
  constexpr float Step = (2.f * Half) / static_cast<float>(N);

  mesh.vertices.reserve(static_cast<size_t>((N + 1) * (N + 1)));
  mesh.features.reserve(static_cast<size_t>((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + static_cast<float>(ix) * Step;
      const float z = -Half + static_cast<float>(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{static_cast<float>(ix) * 0.5f, static_cast<float>(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }

  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = static_cast<uint32_t>(iz * stride + ix);
      const uint32_t v10 = static_cast<uint32_t>(iz * stride + ix + 1);
      const uint32_t v01 = static_cast<uint32_t>((iz + 1) * stride + ix);
      const uint32_t v11 = static_cast<uint32_t>((iz + 1) * stride + ix + 1);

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

  writeTextFile(dataDir / "items.json", R"({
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
      "category": "misc",
      "value": 1,
      "stackable": true
    },
    {
      "id": "empty_game:rusty_key",
      "name": "Rusty Key",
      "category": "misc",
      "value": 10,
      "stackable": false
    }
  ]
})");

  writeTextFile(dataDir / "mobs.json", R"({
  "mobs": [
    { "id": "empty_game:test_anvil", "name": "Anvil", "scheme": "BSANVIL" },
    { "id": "empty_game:test_chest", "name": "Iron Chest", "scheme": "CHESTBIG" },
    { "id": "empty_game:test_door",  "name": "Oak Door", "scheme": "DOOR" }
  ]
})");

  writeTextFile(dataDir / "worlds.json", R"({
  "worlds": [
    {
      "id": "empty_game:meadow",
      "world_file": "MEADOW.ZEN",
      "start_waypoint": "START"
    }
  ]
})");

  writeTextFile(dataDir / "placements.json", R"({
  "placements": [
    {
      "id": "empty_game:chest_patched_pk",
      "world_id": "empty_game:meadow",
      "kind": "mob",
      "placement_key": "meadow.zen/fixture/1001",
      "pos": [120.0, 40.0, 220.0],
      "yaw": 45.0,
      "locked": false,
      "key_item": "",
      "pick_lock_combo": "LL",
      "loot": [
        { "item_id": "empty_game:gold_coin", "count": 5 }
      ]
    },
    {
      "id": "empty_game:meadow_pos_300_50_400",
      "world_id": "empty_game:meadow",
      "kind": "mob",
      "pos": [300.0, 50.0, 400.0],
      "yaw": 90.0,
      "locked": true,
      "key_item": "empty_game:rusty_key",
      "pick_lock_combo": "RLR",
      "loot": [
        { "item_id": "empty_game:traveler_blade", "count": 1 }
      ]
    },
    {
      "id": "empty_game:chest_arch_unlock",
      "world_id": "MEADOW.ZEN",
      "kind": "mob",
      "archetype_id": "empty_game:test_chest",
      "yaw": 15.0,
      "locked": true,
      "key_item": "empty_game:rusty_key",
      "pick_lock_combo": "LR"
    },
    {
      "id": "empty_game:chest_pos_fallback",
      "world_id": "empty_game:meadow",
      "kind": "mob",
      "pos": [700.0, 60.0, 800.0],
      "yaw": 30.0,
      "locked": true,
      "pick_lock_combo": "RRLL",
      "loot": [
        { "item_id": "empty_game:gold_coin", "count": 9 }
      ]
    },
    {
      "id": "empty_game:chest_disabled_pk",
      "world_id": "empty_game:meadow",
      "kind": "mob",
      "placement_key": "meadow.zen/fixture/1005",
      "pos": [950.0, 95.0, 950.0],
      "yaw": 180.0,
      "locked": true,
      "key_item": "empty_game:rusty_key",
      "pick_lock_combo": "LLRR",
      "loot": [
        { "item_id": "empty_game:gold_coin", "count": 50 }
      ]
    }
  ]
})");

  writeTextFile(outDir / "patches" / "m4_placements.json", R"({
  "patches": [
    {
      "domain": "placements",
      "target": "empty_game:chest_patched_pk",
      "op": "merge",
      "set": {
        "pos.y": 85.0,
        "yaw": 0.0,
        "locked": true,
        "key_item": "empty_game:rusty_key",
        "pick_lock_combo": "RLLR"
      }
    },
    {
      "domain": "placements",
      "target": "empty_game:chest_patched_pk",
      "op": "set",
      "field": "loot[0].count",
      "value": 17
    },
    {
      "domain": "placements",
      "target": "empty_game:meadow_pos_300_50_400",
      "op": "set",
      "field": "pos.y",
      "value": 55.0
    },
    {
      "domain": "placements",
      "target": "empty_game:chest_arch_unlock",
      "op": "merge",
      "set": {
        "locked": false,
        "key_item": "",
        "pick_lock_combo": ""
      }
    },
    {
      "domain": "placements",
      "target": "empty_game:chest_disabled_pk",
      "op": "disable"
    }
  ]
})");

  writeTextFile(outDir / "mod.json", R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG Template",
  "description": "Minimal standalone package for interactive_load_contract.",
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
    "data/mobs.json",
    "data/worlds.json",
    "data/placements.json"
  ],
  "patches": [
    "patches/m4_placements.json"
  ]
})");

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

// Verbatim pre-M2 baseline oracle for findInteractivePlacement (from interactive.cpp).
bool baselineEqIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
      return false;
    }
  return true;
  }

std::string_view baselineStripWorldExt(std::string_view name) noexcept {
  const size_t slash = name.find_last_of("\\/");
  if(slash != std::string_view::npos)
    name = name.substr(slash + 1);
  const size_t dot = name.rfind('.');
  return dot == std::string_view::npos ? name : name.substr(0, dot);
  }

bool baselinePlacementMatchesWorld(std::string_view defWorldId, std::string_view worldName) noexcept {
  if(defWorldId.empty())
    return true;
  if(baselineEqIgnoreCaseAscii(defWorldId, worldName))
    return true;
  const std::string_view worldStem = baselineStripWorldExt(worldName);
  if(baselineEqIgnoreCaseAscii(baselineStripWorldExt(defWorldId), worldStem))
    return true;
  const size_t colon = defWorldId.find(':');
  if(colon != std::string_view::npos) {
    const std::string_view suffix = defWorldId.substr(colon + 1);
    if(baselineEqIgnoreCaseAscii(baselineStripWorldExt(suffix), worldStem))
      return true;
    }
  return false;
  }

const modkit::PlacementDef* baselineFindMobPlacement(const modkit::ContentRegistry& reg,
                                                     std::string_view worldName,
                                                     std::string_view placementKey,
                                                     std::string_view vobName,
                                                     float x, float y, float z) {
  if(reg.placements().empty())
    return nullptr;

  const std::string_view worldStem = baselineStripWorldExt(worldName);
  const long             ix        = std::lround(x);
  const long             iy        = std::lround(y);
  const long             iz        = std::lround(z);
  const std::string      posSuffix = "pos_" + std::to_string(ix) + "_" + std::to_string(iy) + "_" + std::to_string(iz);

  const modkit::PlacementDef* fallback = nullptr;
  for(const auto& [id, def] : reg.placements()) {
    if(def.kind != "mob" && !def.kind.empty())
      continue;
    if(!baselinePlacementMatchesWorld(def.worldId, worldName))
      continue;
    if(!def.placementKey.empty()) {
      if(def.placementKey == placementKey)
        return &def;
      continue;
      }
    const size_t colon = id.find(':');
    const std::string_view localId = (colon != std::string_view::npos)
      ? std::string_view(id).substr(colon + 1)
      : std::string_view(id);
    auto matchesWorldPrefixed = [&](std::string_view suffix) noexcept {
      return baselineEqIgnoreCaseAscii(localId, suffix) ||
             (localId.size() == worldStem.size() + 1 + suffix.size() &&
              baselineEqIgnoreCaseAscii(localId.substr(0, worldStem.size()), worldStem) &&
              localId[worldStem.size()] == '_' &&
              baselineEqIgnoreCaseAscii(localId.substr(worldStem.size() + 1), suffix));
      };
    if(matchesWorldPrefixed(posSuffix) ||
       (!vobName.empty() && matchesWorldPrefixed(vobName))) {
      return &def;
      }
    if(!def.archetypeId.empty() && !vobName.empty() && baselineEqIgnoreCaseAscii(def.archetypeId, vobName)) {
      fallback = &def;
      continue;
      }
    if(fallback == nullptr && vobName.empty() && def.pos.has_value()) {
      const float dx = def.pos->x - x;
      const float dy = def.pos->y - y;
      const float dz = def.pos->z - z;
      if(dx*dx + dy*dy + dz*dz <= 2500.f)
        fallback = &def;
      }
    }
  return fallback;
  }

bool baselineIsFieldPatched(const modkit::ContentRegistry& reg,
                            std::string_view domain,
                            std::string_view targetId,
                            std::string_view field) {
  for(const auto& rec : reg.patchHistory()) {
    if(rec.domain != domain || rec.targetId != targetId)
      continue;
    if(rec.field == field ||
       rec.field.starts_with(std::string(field) + ".") ||
       rec.field.starts_with(std::string(field) + "["))
      return true;
    }
  return false;
  }

// 1. Zero heap allocations in ContentRegistry::isFieldPatched across hits and misses.
void testZeroAllocIsFieldPatched() {
  modkit::ContentRegistry reg;
  std::string err;

  modkit::WorldDef w;
  w.id        = "testmod:meadow";
  w.worldFile = "MEADOW.ZEN";
  CHECK(reg.registerWorld(w, err));

  modkit::ItemArchetype item;
  item.id           = "testmod:chest_a";
  item.runtimeId    = modkit::ContentRegistry::ModItemIdBase + 1u;
  item.record.name  = "Shadow Item";
  item.record.value = 10;
  CHECK(reg.registerItem(item, err));

  modkit::ItemArchetype lootItem;
  lootItem.id          = "testmod:gold";
  lootItem.runtimeId   = modkit::ContentRegistry::ModItemIdBase + 2u;
  lootItem.record.name = "Gold";
  CHECK(reg.registerItem(lootItem, err));

  modkit::PlacementDef pA;
  pA.id            = "testmod:chest_a";
  pA.worldId       = "testmod:meadow";
  pA.kind          = "mob";
  pA.pos           = modkit::Vec3f{10.f, 20.f, 30.f};
  pA.loot.push_back(modkit::NpcInventoryEntry{"testmod:gold", 3u});
  CHECK(reg.registerPlacement(pA, err));

  modkit::PlacementDef pB;
  pB.id      = "testmod:chest_b";
  pB.worldId = "testmod:meadow";
  pB.kind    = "mob";
  CHECK(reg.registerPlacement(pB, err));

  std::vector<std::string> warnings;
  CHECK(reg.applyPatchesJson("patchmod", R"({
    "patches": [
      { "domain": "placements", "target": "testmod:chest_a", "op": "set", "field": "yaw", "value": 45.0 },
      { "domain": "placements", "target": "testmod:chest_a", "op": "set", "field": "pos.y", "value": 99.0 },
      { "domain": "placements", "target": "testmod:chest_a", "op": "set", "field": "loot[0].count", "value": 11 },
      { "domain": "placements", "target": "testmod:chest_b", "op": "set", "field": "loot", "value": [] },
      { "domain": "items",      "target": "testmod:chest_a", "op": "set", "field": "base_value", "value": 25 }
    ]
  })", warnings, err));
  CHECK(err.empty());

  auto verifyQueries = [&]() {
    const std::string_view domPlace = "placements";
    const std::string_view domItems = "items";
    const std::string_view tgtA     = "testmod:chest_a";
    const std::string_view tgtB     = "testmod:chest_b";
    const std::string_view tgtMiss  = "testmod:missing_target";

    uint64_t allocCount = 0;
    uint64_t allocBytes = 0;
    bool hExact = false, hDot = false, hBrack = false, hExactB = false, hItem = false;
    bool mDom1 = true, mDom2 = true, mTgt = true;
    bool mYaw2 = true, mLootExtra = true, mPo = true, mLoo = true, mBaseVal = true;
    {
      ScopedAllocCounter alloc(allocCount, allocBytes);
      hExact     = reg.isFieldPatched(domPlace, tgtA, "yaw");
      hDot       = reg.isFieldPatched(domPlace, tgtA, "pos");
      hBrack     = reg.isFieldPatched(domPlace, tgtA, "loot");
      hExactB    = reg.isFieldPatched(domPlace, tgtB, "loot");
      hItem      = reg.isFieldPatched(domItems, tgtA, "base_value");

      mDom1      = reg.isFieldPatched(domItems, tgtA, "yaw");
      mDom2      = reg.isFieldPatched(domPlace, tgtA, "base_value");
      mTgt       = reg.isFieldPatched(domPlace, tgtMiss, "yaw");
      mYaw2      = reg.isFieldPatched(domPlace, tgtA, "yaw2");
      mLootExtra = reg.isFieldPatched(domPlace, tgtB, "loot_extra");
      mPo        = reg.isFieldPatched(domPlace, tgtA, "po");
      mLoo       = reg.isFieldPatched(domPlace, tgtA, "loo");
      mBaseVal   = reg.isFieldPatched(domItems, tgtA, "base");
    }
    CHECK(allocCount == 0u);
    CHECK(allocBytes == 0u);
    CHECK(hExact && hDot && hBrack && hExactB && hItem);
    CHECK(!mDom1 && !mDom2 && !mTgt && !mYaw2 && !mLootExtra && !mPo && !mLoo && !mBaseVal);
    };

  verifyQueries();
  CHECK(reg.freeze(err));
  verifyQueries();
  }

// 2. Zero heap allocations in frozen ContentRegistry::findMobPlacement across all 4 tiers + miss.
void testZeroAllocFindMobPlacement() {
  modkit::ContentRegistry reg;
  std::string err;

  modkit::WorldDef w;
  w.id        = "testmod:meadow";
  w.worldFile = "MEADOW.ZEN";
  CHECK(reg.registerWorld(w, err));

  modkit::PlacementDef pkDef;
  pkDef.id           = "testmod:pk_entry";
  pkDef.worldId      = "testmod:meadow";
  pkDef.kind         = "mob";
  pkDef.placementKey = "MEADOW.ZEN/fixture/pk_99";
  CHECK(reg.registerPlacement(pkDef, err));

  modkit::PlacementDef lidPosDef;
  lidPosDef.id      = "testmod:meadow_pos_100_20_300";
  lidPosDef.worldId = "testmod:meadow";
  lidPosDef.kind    = "mob";
  CHECK(reg.registerPlacement(lidPosDef, err));

  modkit::PlacementDef lidVobDef;
  lidVobDef.id      = "testmod:named_vob_alpha";
  lidVobDef.worldId = "";
  lidVobDef.kind    = "mob";
  CHECK(reg.registerPlacement(lidVobDef, err));

  modkit::PlacementDef archDef;
  archDef.id          = "testmod:arch_entry";
  archDef.worldId     = "testmod:meadow";
  archDef.kind        = "mob";
  archDef.archetypeId = "CHESTBIG_TEST";
  CHECK(reg.registerPlacement(archDef, err));

  modkit::PlacementDef posDef;
  posDef.id      = "testmod:pos_fb_entry";
  posDef.worldId = "testmod:meadow";
  posDef.kind    = "mob";
  posDef.pos     = modkit::Vec3f{500.f, 10.f, 600.f};
  CHECK(reg.registerPlacement(posDef, err));

  CHECK(reg.freeze(err));

  const modkit::PlacementDef* expPk   = reg.findPlacement("testmod:pk_entry");
  const modkit::PlacementDef* expLidP = reg.findPlacement("testmod:meadow_pos_100_20_300");
  const modkit::PlacementDef* expLidV = reg.findPlacement("testmod:named_vob_alpha");
  const modkit::PlacementDef* expArch = reg.findPlacement("testmod:arch_entry");
  const modkit::PlacementDef* expPos  = reg.findPlacement("testmod:pos_fb_entry");
  CHECK(expPk && expLidP && expLidV && expArch && expPos);

  const std::string_view worldMeadow = "worlds/Meadow.zen";
  const std::string_view pkStr       = "MEADOW.ZEN/fixture/pk_99";
  const std::string_view noPk        = "MEADOW.ZEN/fixture/other";
  const std::string_view vobNamed    = "NAMED_VOB_ALPHA";
  const std::string_view vobArch     = "chestbig_test";
  const std::string_view vobMiss     = "UNKNOWN_VOB";

  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;
  const modkit::PlacementDef* gotPk   = nullptr;
  const modkit::PlacementDef* gotLidP = nullptr;
  const modkit::PlacementDef* gotLidV = nullptr;
  const modkit::PlacementDef* gotArch = nullptr;
  const modkit::PlacementDef* gotPos  = nullptr;
  const modkit::PlacementDef* gotMiss = expPk;
  {
    ScopedAllocCounter alloc(allocCount, allocBytes);
    gotPk   = reg.findMobPlacement(worldMeadow, pkStr, "", 0.f, 0.f, 0.f);
    gotLidP = reg.findMobPlacement(worldMeadow, noPk, "", 100.f, 20.f, 300.f);
    gotLidV = reg.findMobPlacement(worldMeadow, noPk, vobNamed, 0.f, 0.f, 0.f);
    gotArch = reg.findMobPlacement(worldMeadow, noPk, vobArch, 0.f, 0.f, 0.f);
    gotPos  = reg.findMobPlacement(worldMeadow, noPk, "", 510.f, 10.f, 600.f);
    gotMiss = reg.findMobPlacement(worldMeadow, noPk, vobMiss, 9999.f, 0.f, 9999.f);
  }
  CHECK(allocCount == 0u);
  CHECK(allocBytes == 0u);
  CHECK(gotPk   == expPk);
  CHECK(gotLidP == expLidP);
  CHECK(gotLidV == expLidV);
  CHECK(gotArch == expArch);
  CHECK(gotPos  == expPos);
  CHECK(gotMiss == nullptr);
  }

// 3. Scale & exact baseline parity: P = 5000 placements, H = 1000 patches, >2000 queries (unfrozen + frozen + moved).
void testScaleAndBaselineOracleParity() {
  modkit::ContentRegistry reg;
  std::string err;

  const char* const worldIds[]   = {"testmod:meadow", "testmod:newworld", "testmod:oldworld", ""};
  const char* const worldNames[] = {"MEADOW.ZEN", "newworld.zen", "worlds/OldWorld.zen", "ADDONWORLD.ZEN"};
  for(const char* wid : {"testmod:meadow", "testmod:newworld", "testmod:oldworld"}) {
    modkit::WorldDef w;
    w.id        = wid;
    w.worldFile = std::string(wid) + ".zen";
    CHECK(reg.registerWorld(w, err));
    }

  modkit::ItemArchetype gold;
  gold.id        = "testmod:gold";
  gold.runtimeId = modkit::ContentRegistry::ModItemIdBase + 1u;
  CHECK(reg.registerItem(gold, err));

  modkit::ItemArchetype key;
  key.id        = "testmod:rusty_key";
  key.runtimeId = modkit::ContentRegistry::ModItemIdBase + 2u;
  CHECK(reg.registerItem(key, err));

  struct QuerySpec final {
    std::string worldName;
    std::string placementKey;
    std::string vobName;
    float       x = 0.f;
    float       y = 0.f;
    float       z = 0.f;
    };
  std::vector<QuerySpec> queries;
  queries.reserve(2600);

  auto formatIndex = [](size_t idx) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04zu", idx);
    return std::string(buf);
    };

  size_t totalPlacements = 0;

  // A. Carefully crafted edge-case & tie-breaker placements (~80 placements).
  auto addPlacement = [&](modkit::PlacementDef def) {
    CHECK(reg.registerPlacement(std::move(def), err));
    ++totalPlacements;
    };

  // Case 1: Tier 1 tie-breaking where placementKey ID < localId ID (pk wins).
  {
    modkit::PlacementDef a;
    a.id           = "testmod:aa_tie1_pk";
    a.worldId      = "testmod:meadow";
    a.kind         = "mob";
    a.placementKey = "MEADOW.ZEN/fixture/tie1";
    addPlacement(std::move(a));

    modkit::PlacementDef b;
    b.id      = "testmod:zz_tie1_vob";
    b.worldId = "testmod:meadow";
    b.kind    = "mob";
    addPlacement(std::move(b));
    queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/fixture/tie1", "zz_tie1_vob", 0.f, 0.f, 0.f});
  }

  // Case 2: Tier 1 tie-breaking where localId ID < placementKey ID (localId wins!).
  {
    modkit::PlacementDef a;
    a.id      = "testmod:aa_tie2_vob";
    a.worldId = "testmod:meadow";
    a.kind    = "mob";
    addPlacement(std::move(a));

    modkit::PlacementDef b;
    b.id           = "testmod:zz_tie2_pk";
    b.worldId      = "testmod:meadow";
    b.kind         = "mob";
    b.placementKey = "MEADOW.ZEN/fixture/tie2";
    addPlacement(std::move(b));
    queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/fixture/tie2", "AA_TIE2_VOB", 0.f, 0.f, 0.f});
  }

  // Case 3: Tier 1 cross-bucket tie-breaking: any-world localId ID < world-specific placementKey ID.
  {
    modkit::PlacementDef a;
    a.id      = "testmod:aa_tie3_any";
    a.worldId = "";
    a.kind    = ""; // empty kind must match as mob
    addPlacement(std::move(a));

    modkit::PlacementDef b;
    b.id           = "testmod:zz_tie3_pk";
    b.worldId      = "testmod:newworld";
    b.kind         = "mob";
    b.placementKey = "NEWWORLD.ZEN/fixture/tie3";
    addPlacement(std::move(b));
    queries.push_back({"newworld.zen", "NEWWORLD.ZEN/fixture/tie3", "aa_tie3_any", 0.f, 0.f, 0.f});
  }

  // Case 4: Tier 2a archetypeId -> LAST match (max id) wins across world-specific and any-world.
  {
    modkit::PlacementDef a1;
    a1.id          = "testmod:arch_01_low";
    a1.worldId     = "testmod:meadow";
    a1.kind        = "mob";
    a1.archetypeId = "ARCH_SHARED_MULTI";
    addPlacement(std::move(a1));

    modkit::PlacementDef a2;
    a2.id          = "testmod:arch_02_mid_any";
    a2.worldId     = "";
    a2.kind        = "";
    a2.archetypeId = "arch_shared_multi";
    addPlacement(std::move(a2));

    modkit::PlacementDef a3;
    a3.id          = "testmod:arch_03_high_other_world";
    a3.worldId     = "testmod:oldworld";
    a3.kind        = "mob";
    a3.archetypeId = "ARCH_SHARED_MULTI";
    addPlacement(std::move(a3));

    queries.push_back({"MEADOW.ZEN", "none", "ARCH_SHARED_MULTI", 0.f, 0.f, 0.f});
    queries.push_back({"OLDWORLD.ZEN", "none", "arch_shared_multi", 0.f, 0.f, 0.f});
  }

  // Case 5: Tier 2b pos fallback (vobName empty) -> FIRST match (min id) wins & 50cm (2500.f) boundary.
  {
    modkit::PlacementDef p1;
    p1.id      = "testmod:posfb_01_first";
    p1.worldId = "testmod:meadow";
    p1.kind    = "mob";
    p1.pos     = modkit::Vec3f{12000.f, 100.f, 12000.f};
    addPlacement(std::move(p1));

    modkit::PlacementDef p2;
    p2.id      = "testmod:posfb_02_second_any";
    p2.worldId = "";
    p2.kind    = "mob";
    p2.pos     = modkit::Vec3f{12010.f, 100.f, 12000.f};
    addPlacement(std::move(p2));

    modkit::PlacementDef p3;
    p3.id      = "testmod:posfb_03_boundary";
    p3.worldId = "testmod:oldworld";
    p3.kind    = "mob";
    p3.pos     = modkit::Vec3f{15000.f, 0.f, 15000.f};
    addPlacement(std::move(p3));

    queries.push_back({"MEADOW.ZEN", "none", "", 12005.f, 100.f, 12000.f});
    queries.push_back({"OLDWORLD.ZEN", "none", "", 15050.f, 0.f, 15000.f});  // dx=50 -> 2500.f <= 2500.f (hit)
    queries.push_back({"OLDWORLD.ZEN", "none", "", 15051.f, 0.f, 15000.f});  // dx=51 -> 2601.f > 2500.f (miss)
  }

  // Case 6: Disabled mob placement MUST still be returned; non-mob kinds MUST be skipped; "ns:" worldId edge case.
  {
    modkit::PlacementDef dis;
    dis.id           = "testmod:disabled_mob_01";
    dis.worldId      = "testmod:meadow";
    dis.kind         = "mob";
    dis.placementKey = "MEADOW.ZEN/fixture/disabled_mob";
    dis.disabled     = true;
    addPlacement(std::move(dis));

    modkit::PlacementDef npcP;
    npcP.id           = "testmod:npc_skip_01";
    npcP.worldId      = "testmod:meadow";
    npcP.kind         = "npc";
    npcP.placementKey = "MEADOW.ZEN/fixture/npc_pk";
    addPlacement(std::move(npcP));

    modkit::PlacementDef itemP;
    itemP.id           = "testmod:item_skip_01";
    itemP.worldId      = "testmod:meadow";
    itemP.kind         = "item";
    itemP.placementKey = "MEADOW.ZEN/fixture/item_pk";
    addPlacement(std::move(itemP));

    modkit::PlacementDef entP;
    entP.id           = "testmod:entity_skip_01";
    entP.worldId      = "MEADOW.ZEN";
    entP.kind         = "entity";
    entP.model        = "BOX.3DS";
    entP.pos          = modkit::Vec3f{1.f, 2.f, 3.f};
    entP.placementKey = "MEADOW.ZEN/fixture/entity_pk";
    addPlacement(std::move(entP));

    modkit::PlacementDef nsColon;
    nsColon.id      = "testmod:nscolon_vob";
    nsColon.worldId = "ns:";
    nsColon.kind    = "mob";
    addPlacement(std::move(nsColon));

    queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/fixture/disabled_mob", "", 0.f, 0.f, 0.f});
    queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/fixture/npc_pk", "", 0.f, 0.f, 0.f});
    queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/fixture/item_pk", "", 0.f, 0.f, 0.f});
    queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/fixture/entity_pk", "", 0.f, 0.f, 0.f});
    // Empty worldName stem "" vs "ns:" (stem "") vs anyWorld ""
    queries.push_back({"", "none", "nscolon_vob", 0.f, 0.f, 0.f});
    queries.push_back({"MEADOW.ZEN", "none", "nscolon_vob", 0.f, 0.f, 0.f});
  }

  // Case 7: > 512 byte combined key fallback path.
  {
    const std::string longStem(540, 'x');
    modkit::PlacementDef longDef;
    longDef.id      = "testmod:long_world_target";
    longDef.worldId = longStem + ".zen";
    longDef.kind    = "mob";
    addPlacement(std::move(longDef));
    queries.push_back({longStem + ".zen", "none", "LONG_WORLD_TARGET", 0.f, 0.f, 0.f});
    queries.push_back({"MEADOW.ZEN", "none", longStem, 0.f, 0.f, 0.f});
  }

  // B. Fill up to P = 5000 total placements across worlds, kinds, and tiers.
  std::vector<std::string> patchableIds;
  patchableIds.reserve(1000);
  const size_t startBulk = totalPlacements;
  for(size_t i = startBulk; i < 5000; ++i) {
    modkit::PlacementDef def;
    const size_t wIdx = i % 4u;
    const std::string tag = formatIndex(i);
    def.worldId = worldIds[wIdx];

    const size_t bucket = i % 10u;
    if(bucket == 0u || bucket == 1u) {
      def.id           = "testmod:bulk_pk_" + tag;
      def.kind         = "mob";
      def.placementKey = std::string(worldNames[wIdx]) + "/vob/pk_" + tag;
      def.pos          = modkit::Vec3f{static_cast<float>(i) * 100.f, 10.f, static_cast<float>(i % 7u) * 100.f};
      if(i % 13u == 0u)
        def.disabled = true;
      } else if(bucket == 2u) {
      def.id   = "testmod:meadow_pos_" + std::to_string(static_cast<long>(i) * 100L) + "_10_0";
      def.kind = (i % 20u == 2u) ? "" : "mob";
      } else if(bucket == 3u) {
      def.id   = "testmod:pos_" + std::to_string(static_cast<long>(i) * 100L) + "_20_5";
      def.kind = "mob";
      } else if(bucket == 4u) {
      def.id   = "testmod:vobmixed_" + tag;
      def.kind = "mob";
      } else if(bucket == 5u) {
      def.id      = "testmod:newworld_vobworld_" + tag;
      def.worldId = "testmod:newworld";
      def.kind    = "mob";
      } else if(bucket == 6u) {
      def.id          = "testmod:bulk_arch_" + tag;
      def.kind        = "mob";
      def.archetypeId = "BULK_ARCH_" + std::to_string(i % 40u);
      } else if(bucket == 7u) {
      def.id   = "testmod:bulk_posfb_" + tag;
      def.kind = "mob";
      def.pos  = modkit::Vec3f{50000.f + static_cast<float>(i) * 80.f, 0.f, 50000.f};
      } else if(bucket == 8u) {
      def.id          = "testmod:bulk_nonmob_npc_" + tag;
      def.kind        = "npc";
      def.archetypeId = "BULK_ARCH_0";
      def.pos         = modkit::Vec3f{50000.f, 0.f, 50000.f};
      } else {
      def.id           = "testmod:bulk_nonmob_item_" + tag;
      def.kind         = "item";
      def.placementKey = "MEADOW.ZEN/vob/item_" + tag;
      }

    if(patchableIds.size() < 1000 && def.kind == "mob" && !def.disabled) {
      def.loot.push_back(modkit::NpcInventoryEntry{"testmod:gold", 1u});
      if(!def.pos.has_value())
        def.pos = modkit::Vec3f{1.f, 2.f, 3.f};
      patchableIds.push_back(def.id);
      }
    addPlacement(std::move(def));
    }
  CHECK(reg.placementCount() == 5000u);
  CHECK(patchableIds.size() == 1000u);

  // C. Apply H = 1000 patches across yaw, pos.y, loot, loot[0].count, locked, key_item, pick_lock_combo, disabled.
  {
    std::string patchJson = "{\"patches\":[";
    for(size_t i = 0; i < patchableIds.size(); ++i) {
      if(i > 0)
        patchJson += ',';
      const std::string& id = patchableIds[i];
      switch(i % 8u) {
        case 0:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"yaw\",\"value\":45.0}";
          break;
        case 1:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"pos.y\",\"value\":77.5}";
          break;
        case 2:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"loot\",\"value\":[{\"item_id\":\"testmod:gold\",\"count\":4}]}";
          break;
        case 3:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"loot[0].count\",\"value\":9}";
          break;
        case 4:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"locked\",\"value\":true}";
          break;
        case 5:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"key_item\",\"value\":\"testmod:rusty_key\"}";
          break;
        case 6:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"set\",\"field\":\"pick_lock_combo\",\"value\":\"LRRL\"}";
          break;
        default:
          patchJson += "{\"domain\":\"placements\",\"target\":\"" + id +
                       "\",\"op\":\"disable\"}";
          break;
        }
      }
    patchJson += "]}";
    std::vector<std::string> warnings;
    CHECK(reg.applyPatchesJson("patchmod", patchJson, warnings, err));
    if(!err.empty())
      std::fprintf(stderr, "applyPatchesJson err: %s\n", err.c_str());
    CHECK(err.empty());
  }

  // Verify all H = 1000 patched fields match baselineIsFieldPatched().
  for(size_t i = 0; i < patchableIds.size(); ++i) {
    const std::string& id = patchableIds[i];
    static constexpr const char* kFields[] = {
      "yaw", "pos", "loot", "loot", "locked", "key_item", "pick_lock_combo", "disabled"
      };
    const char* f = kFields[i % 8u];
    CHECK(reg.isFieldPatched("placements", id, f) == baselineIsFieldPatched(reg, "placements", id, f));
    CHECK(reg.isFieldPatched("placements", id, f));
    CHECK(!reg.isFieldPatched("placements", id, "yaw2"));
    CHECK(!reg.isFieldPatched("placements", id, "loot_extra"));
    }

  // D. Generate >2000 diverse queries spanning all worlds, buckets, hits, misses, and boundary cases.
  for(size_t i = startBulk; i < 5000 && queries.size() < 2500; ++i) {
    const size_t wIdx = i % 4u;
    const std::string tag = formatIndex(i);
    const size_t bucket = i % 10u;
    if(bucket == 0u || bucket == 1u) {
      // Half matching world, half mismatched world
      const char* qWorld = (i % 4u == 0u) ? worldNames[(wIdx + 1u) % 4u] : worldNames[wIdx];
      queries.push_back({qWorld, std::string(worldNames[wIdx]) + "/vob/pk_" + tag, "", 0.f, 0.f, 0.f});
      } else if(bucket == 2u) {
      queries.push_back({"MEADOW.ZEN", "none", "", static_cast<float>(i) * 100.f, 10.f, 0.f});
      } else if(bucket == 3u) {
      queries.push_back({worldNames[wIdx], "none", "", static_cast<float>(i) * 100.f, 20.f, 5.f});
      } else if(bucket == 4u) {
      queries.push_back({worldNames[wIdx], "none", "VobMixed_" + tag, 0.f, 0.f, 0.f});
      } else if(bucket == 5u) {
      queries.push_back({"newworld.zen", "none", "VOBWORLD_" + tag, 0.f, 0.f, 0.f});
      } else if(bucket == 6u) {
      queries.push_back({worldNames[wIdx], "none", "bulk_arch_" + std::to_string(i % 40u), 0.f, 0.f, 0.f});
      } else if(bucket == 7u) {
      queries.push_back({worldNames[wIdx], "none", "", 50000.f + static_cast<float>(i) * 80.f + 15.f, 0.f, 50000.f});
      } else if(bucket == 8u) {
      queries.push_back({worldNames[wIdx], "none", "BULK_ARCH_0", 50000.f, 0.f, 50000.f});
      } else {
      queries.push_back({"MEADOW.ZEN", "MEADOW.ZEN/vob/item_" + tag, "", 0.f, 0.f, 0.f});
      }
    }
  CHECK(queries.size() > 2000u);

  // Verify unfrozen exact pointer parity.
  for(size_t qi = 0; qi < queries.size(); ++qi) {
    const auto& q   = queries[qi];
    const auto* got = reg.findMobPlacement(q.worldName, q.placementKey, q.vobName, q.x, q.y, q.z);
    const auto* exp = baselineFindMobPlacement(reg, q.worldName, q.placementKey, q.vobName, q.x, q.y, q.z);
    if(got != exp) {
      std::fprintf(stderr, "Unfrozen parity mismatch at query %zu (world=%s pk=%s vob=%s)\n",
                   qi, q.worldName.c_str(), q.placementKey.c_str(), q.vobName.c_str());
      CHECK(got == exp);
      break;
      }
    }

  // Freeze & verify exact pointer parity.
  CHECK(reg.freeze(err));
  CHECK(InteractiveLoadContract::frozenMobPlacementKeyBuckets(reg) > 0u);
  CHECK(InteractiveLoadContract::frozenMobPlacementWorldBuckets(reg) > 0u);

  for(size_t qi = 0; qi < queries.size(); ++qi) {
    const auto& q   = queries[qi];
    const auto* got = reg.findMobPlacement(q.worldName, q.placementKey, q.vobName, q.x, q.y, q.z);
    const auto* exp = baselineFindMobPlacement(reg, q.worldName, q.placementKey, q.vobName, q.x, q.y, q.z);
    if(got != exp) {
      std::fprintf(stderr, "Frozen parity mismatch at query %zu (world=%s pk=%s vob=%s)\n",
                   qi, q.worldName.c_str(), q.placementKey.c_str(), q.vobName.c_str());
      CHECK(got == exp);
      break;
      }
    }

  // Move-construct ContentRegistry and verify pointer validity and parity survive std::move.
  modkit::ContentRegistry movedReg(std::move(reg));
  for(size_t qi = 0; qi < 200u && qi < queries.size(); ++qi) {
    const auto& q   = queries[qi];
    const auto* got = movedReg.findMobPlacement(q.worldName, q.placementKey, q.vobName, q.x, q.y, q.z);
    const auto* exp = baselineFindMobPlacement(movedReg, q.worldName, q.placementKey, q.vobName, q.x, q.y, q.z);
    CHECK(got == exp);
    }
  }

// 4. Headless empty_game + MEADOW.ZEN: M = 2000 interactives, patched attributes,
//    0-alloc ChestPlacementIndex::onAdd, and 100% baseline parity on sharedPlacement & chestAddress().
void testHeadlessWorldLoadAndChestDeduplication(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = InteractiveLoadContract::wobj(*world);
  CHECK(wobj.mobsiCount() == 0u);

  const size_t goldSym  = world->rules().findSymbolIndex("empty_game:gold_coin");
  const size_t bladeSym = world->rules().findSymbolIndex("empty_game:traveler_blade");
  CHECK(goldSym != size_t(-1));
  CHECK(bladeSym != size_t(-1));

  // 4A. Install the 5 patched placement targets first (handles 1001..1005).
  {
    // 1001: placementKey match, pos.y=85, yaw=0 (patched from 45), locked=true, key_item=rusty_key, combo=RLLR, loot[0].count=17
    auto v1001 = WorldFixture::makeMob(*world, 1001u, "empty_game:test_chest", 120.f, 40.f, 220.f, /*chest=*/true);
    world->addPlacement(v1001, true);

    // 1002: localId meadow_pos_300_50_400 match, pos.y=55, yaw=90, locked=true, key_item=rusty_key, combo=RLR, loot=blade:1
    auto v1002 = WorldFixture::makeMob(*world, 1002u, "", 300.f, 50.f, 400.f, /*chest=*/true);
    world->addPlacement(v1002, true);

    // 1003: archetypeId match (empty_game:test_chest), locked=false (overwrites stock locked=true!), key_item="" (cleared!), combo="" (cleared!)
    auto v1003 = WorldFixture::makeMob(*world, 1003u, "empty_game:test_chest", 500.f, 50.f, 600.f, /*chest=*/true);
    world->mechanism(*v1003)->interaction->locked      = true;
    world->mechanism(*v1003)->interaction->key         = "empty_game:rusty_key";
    world->mechanism(*v1003)->interaction->combination = "LR";
    world->addPlacement(v1003, true);

    // 1004: pos fallback match (within 50cm of [700, 60, 800], vobName=""), yaw=30, locked=true, combo=RRLL, loot=gold_coin:9
    auto v1004 = WorldFixture::makeMob(*world, 1004u, "", 712.f, 60.f, 800.f, /*chest=*/true);
    world->addPlacement(v1004, true);

    // 1005: disabled=true placement MUST clear startItems(), unlock, clear keyName/pickLockCode, and leave inventory empty.
    auto v1005 = WorldFixture::makeMob(*world, 1005u, "empty_game:test_chest", 950.f, 95.f, 950.f, /*chest=*/true);
    world->mechanism(*v1005)->interaction->locked      = true;
    world->mechanism(*v1005)->interaction->key         = "empty_game:rusty_key";
    world->mechanism(*v1005)->interaction->combination = "LLRR";
    v1005->use->contents = "empty_game:gold_coin:5";
    world->addPlacement(v1005, true);
  }

  CHECK(wobj.mobsiCount() == 5u);

  auto checkMatrixNear = [&](const Tempest::Matrix4x4& actual, float x, float y, float z, float yawDeg) {
    Tempest::Matrix4x4 expected;
    expected.identity();
    expected.translate(x, y, z);
    expected.rotateOY(yawDeg);
    for(int c = 0; c < 4; ++c) {
      for(int r = 0; r < 4; ++r)
        CHECK(std::fabs(actual.at(c, r) - expected.at(c, r)) < 1e-3f);
      }
    };

  {
    Interactive& m1 = wobj.mobsi(0);
    CHECK(m1.handle() == 1001u);
    CHECK(std::fabs(m1.position().x - 120.f) < 1e-3f);
    CHECK(std::fabs(m1.position().y - 85.f)  < 1e-3f);
    CHECK(std::fabs(m1.position().z - 220.f) < 1e-3f);
    checkMatrixNear(m1.transform(), 120.f, 85.f, 220.f, 0.f);
    CHECK(m1.isLocked());
    CHECK(m1.keyName() == "empty_game:rusty_key");
    CHECK(m1.pickLockCode() == "RLLR");
    CHECK(m1.inventory().itemCount(goldSym) == 17u);

    Interactive& m2 = wobj.mobsi(1);
    CHECK(m2.handle() == 1002u);
    CHECK(std::fabs(m2.position().y - 55.f) < 1e-3f);
    checkMatrixNear(m2.transform(), 300.f, 55.f, 400.f, 90.f);
    CHECK(m2.isLocked());
    CHECK(m2.keyName() == "empty_game:rusty_key");
    CHECK(m2.pickLockCode() == "RLR");
    CHECK(m2.inventory().itemCount(bladeSym) == 1u);
    CHECK(InteractiveLoadContract::chestPlacement(m2) == "MOB_300_55_400");

    Interactive& m3 = wobj.mobsi(2);
    CHECK(m3.handle() == 1003u);
    checkMatrixNear(m3.transform(), 500.f, 50.f, 600.f, 15.f);
    CHECK(!m3.isLocked());
    CHECK(m3.keyName().empty());
    CHECK(m3.pickLockCode().empty());

    Interactive& m4 = wobj.mobsi(3);
    CHECK(m4.handle() == 1004u);
    checkMatrixNear(m4.transform(), 700.f, 60.f, 800.f, 30.f);
    CHECK(m4.isLocked());
    CHECK(m4.pickLockCode() == "RRLL");
    CHECK(m4.inventory().itemCount(goldSym) == 9u);

    Interactive& m5 = wobj.mobsi(4);
    CHECK(m5.handle() == 1005u);
    // Disabled placement preserves original vob transform (pos=[950,95,950], no yaw), unlocks & clears loot.
    CHECK(std::fabs(m5.position().x - 950.f) < 1e-3f);
    CHECK(!m5.isLocked());
    CHECK(m5.keyName().empty());
    CHECK(m5.pickLockCode().empty());
    CHECK(m5.startItems().empty());
    CHECK(m5.inventory().isEmpty());
  }

  // 4B. Add remaining M - 5 = 1995 interactives (total M = 2000):
  // mix of named mobs, unique unnamed chests, and coincident unnamed chests in pairs and triples.
  constexpr size_t kTotalMobs = 2000;
  size_t seq = 0;
  while(wobj.mobsiCount() < kTotalMobs) {
    const size_t   rem    = kTotalMobs - wobj.mobsiCount();
    const uint32_t handle = static_cast<uint32_t>(2000u + seq);
    const size_t   kind   = seq % 5u;
    if(kind == 0u) {
      // Named non-chest mob (empty chestPlacement)
      world->addPlacement(WorldFixture::makeMob(*world, handle, "empty_game:test_anvil",
                                                2000.f + static_cast<float>(seq) * 5.f, 10.f, 100.f, false), true);
      } else if(kind == 1u) {
      // Named chest (empty chestPlacement)
      world->addPlacement(WorldFixture::makeMob(*world, handle, "empty_game:test_chest",
                                                2000.f + static_cast<float>(seq) * 5.f, 10.f, 200.f, true), true);
      } else if(kind == 2u) {
      // Unique unnamed chest (unique chestPlacement)
      world->addPlacement(WorldFixture::makeMob(*world, handle, "",
                                                2000.f + static_cast<float>(seq) * 10.f, 20.f, 300.f, true), true);
      } else if(kind == 3u && rem >= 2u) {
      // Coincident pair (two unnamed chests rounding to the same MOB_x_y_z)
      const float groupX = 100000.f + static_cast<float>(seq) * 20.f;
      world->addPlacement(WorldFixture::makeMob(*world, handle, "", groupX + 0.1f, 30.f, 400.f, true), true);
      world->addPlacement(WorldFixture::makeMob(*world, handle + 50000u, "", groupX - 0.1f, 30.f, 400.f, true), true);
      } else if(kind == 4u && rem >= 3u) {
      // Coincident triple (three unnamed chests rounding to the same MOB_x_y_z)
      const float groupX = 200000.f + static_cast<float>(seq) * 20.f;
      world->addPlacement(WorldFixture::makeMob(*world, handle, "", groupX, 40.f, 500.f, true), true);
      world->addPlacement(WorldFixture::makeMob(*world, handle + 60000u, "", groupX + 0.2f, 40.f, 500.f, true), true);
      world->addPlacement(WorldFixture::makeMob(*world, handle + 70000u, "", groupX - 0.2f, 40.f, 500.f, true), true);
      } else {
      world->addPlacement(WorldFixture::makeMob(*world, handle, "",
                                                300000.f + static_cast<float>(seq) * 10.f, 40.f, 600.f, true), true);
      }
    ++seq;
    }
  CHECK(wobj.mobsiCount() == kTotalMobs);

  // 4C. Verify 100% O(M^2) baseline oracle parity for sharedPlacement and chestAddress() across all M = 2000 interactives.
  const auto& idx = InteractiveLoadContract::chestIndex(wobj);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == kTotalMobs);
  CHECK(!InteractiveLoadContract::chestIndexDirty(idx));

  for(size_t i = 0; i < kTotalMobs; ++i) {
    const Interactive& mob = wobj.mobsi(i);
    CHECK(InteractiveLoadContract::interactiveOrderIndex(mob) == static_cast<uint32_t>(i));

    const std::string& cp = InteractiveLoadContract::chestPlacement(mob);
    if(!mob.vobNameStr().empty()) {
      CHECK(cp.empty());
      CHECK(!InteractiveLoadContract::sharedPlacement(mob));
      CHECK(mob.chestAddress() == mob.vobNameStr());
      continue;
      }

    size_t matches = 0;
    for(size_t j = 0; j < kTotalMobs; ++j) {
      const Interactive& other = wobj.mobsi(j);
      if(other.isContainer() && other.vobNameStr().empty() &&
         InteractiveLoadContract::chestPlacement(other) == cp) {
        ++matches;
        }
      }
    const bool expectedShared = (matches > 1u);
    CHECK(InteractiveLoadContract::sharedPlacement(mob) == expectedShared);
    const std::string expectedAddr = expectedShared
      ? ("CHEST_ENTITY_" + std::to_string(mob.entityId().raw))
      : cp;
    CHECK(mob.chestAddress() == expectedAddr);
    }

  // 4D. Zero-allocation check on ChestPlacementIndex::onAdd for colliding chestPlacement and empty-chestPlacement skip.
  {
    // Pick an existing colliding chest (one from a pair/triple) and a named mob (empty chestPlacement).
    Interactive* collidingMob = nullptr;
    Interactive* emptyMob     = nullptr;
    for(size_t i = 0; i < kTotalMobs; ++i) {
      Interactive& m = wobj.mobsi(i);
      if(collidingMob == nullptr && !InteractiveLoadContract::chestPlacement(m).empty())
        collidingMob = &m;
      if(emptyMob == nullptr && InteractiveLoadContract::chestPlacement(m).empty())
        emptyMob = &m;
      if(collidingMob != nullptr && emptyMob != nullptr)
        break;
      }
    CHECK(collidingMob != nullptr && emptyMob != nullptr);
    if(collidingMob != nullptr && emptyMob != nullptr) {
      auto& mutIdx = InteractiveLoadContract::chestIndex(wobj);
      const size_t beforeIndexed = InteractiveLoadContract::chestIndexIndexedCount(mutIdx);
      const auto   beforeBucket  = InteractiveLoadContract::chestIndexBucket(
        mutIdx, InteractiveLoadContract::chestPlacement(*collidingMob));
      CHECK(beforeBucket.second >= 1u);

      uint64_t allocCount = 0;
      uint64_t allocBytes = 0;
      {
        ScopedAllocCounter alloc(allocCount, allocBytes);
        InteractiveLoadContract::chestIndexAdd(mutIdx, collidingMob);
        InteractiveLoadContract::chestIndexAdd(mutIdx, emptyMob);
      }
      CHECK(allocCount == 0u);
      CHECK(allocBytes == 0u);
      CHECK(InteractiveLoadContract::chestIndexIndexedCount(mutIdx) == beforeIndexed + 2u);

      // Restore clean index state matching interactiveObj.
      InteractiveLoadContract::chestIndexRebuild(mutIdx, InteractiveLoadContract::interactiveObj(wobj));
      CHECK(InteractiveLoadContract::chestIndexIndexedCount(mutIdx) == kTotalMobs);
      }
    }
  }

// 5. WorldObjects::removeInteractive: 3-way shared (3->2->1->0), non-shared, empty-chestPlacement,
//    missing/nullptr no-op, and clear/rebuild recovery when interactiveObj is reset.
void testRemoveInteractiveAndChestIndexRebuild(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  auto& wobj = InteractiveLoadContract::wobj(*world);
  auto& idx  = InteractiveLoadContract::chestIndex(wobj);

  // Add 3 coincident unnamed chests (A, B, C) at (500, 100, 500),
  // 1 unique unnamed chest (D) at (600, 100, 600),
  // 1 named mob (E) with empty chestPlacement.
  world->addPlacement(WorldFixture::makeMob(*world, 8001u, "", 500.0f, 100.f, 500.f, true), true);
  world->addPlacement(WorldFixture::makeMob(*world, 8002u, "", 500.1f, 100.f, 500.f, true), true);
  world->addPlacement(WorldFixture::makeMob(*world, 8003u, "", 499.9f, 100.f, 500.f, true), true);
  world->addPlacement(WorldFixture::makeMob(*world, 8004u, "", 600.0f, 100.f, 600.f, true), true);
  world->addPlacement(WorldFixture::makeMob(*world, 8005u, "empty_game:test_anvil", 700.f, 100.f, 700.f, false), true);
  CHECK(wobj.mobsiCount() == 5u);

  Interactive* a = &wobj.mobsi(0);
  Interactive* b = &wobj.mobsi(1);
  Interactive* c = &wobj.mobsi(2);
  Interactive* d = &wobj.mobsi(3);
  Interactive* e = &wobj.mobsi(4);

  const std::string sharedKey = "MOB_500_100_500";
  const std::string uniqueKey = "MOB_600_100_600";
  CHECK(InteractiveLoadContract::chestPlacement(*a) == sharedKey);
  CHECK(InteractiveLoadContract::chestPlacement(*b) == sharedKey);
  CHECK(InteractiveLoadContract::chestPlacement(*c) == sharedKey);
  CHECK(InteractiveLoadContract::chestPlacement(*d) == uniqueKey);
  CHECK(InteractiveLoadContract::chestPlacement(*e).empty());

  CHECK(InteractiveLoadContract::sharedPlacement(*a));
  CHECK(InteractiveLoadContract::sharedPlacement(*b));
  CHECK(InteractiveLoadContract::sharedPlacement(*c));
  CHECK(!InteractiveLoadContract::sharedPlacement(*d));
  CHECK(!InteractiveLoadContract::sharedPlacement(*e));
  CHECK(InteractiveLoadContract::chestIndexBucketCount(idx) == 2u);
  CHECK(InteractiveLoadContract::chestIndexBucket(idx, sharedKey).second == 3u);
  CHECK(InteractiveLoadContract::chestIndexBucket(idx, uniqueKey).second == 1u);

  // 3 -> 2: remove A (the initial rep!). Remaining B and C MUST both stay sharedPlacement=true.
  wobj.removeInteractive(a);
  CHECK(wobj.mobsiCount() == 4u);
  CHECK(!InteractiveLoadContract::sharedPlacement(*a));
  CHECK(InteractiveLoadContract::sharedPlacement(*b));
  CHECK(InteractiveLoadContract::sharedPlacement(*c));
  CHECK(b->chestAddress() == "CHEST_ENTITY_" + std::to_string(b->entityId().raw));
  CHECK(c->chestAddress() == "CHEST_ENTITY_" + std::to_string(c->entityId().raw));
  {
    const auto [rep, cnt] = InteractiveLoadContract::chestIndexBucket(idx, sharedKey);
    CHECK(cnt == 2u);
    CHECK(rep == b || rep == c);
  }
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 4u);

  // Missing / already-removed / nullptr no-ops must not disturb state or counts.
  wobj.removeInteractive(nullptr);
  wobj.removeInteractive(a);
  CHECK(wobj.mobsiCount() == 4u);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 4u);
  CHECK(InteractiveLoadContract::chestIndexBucket(idx, sharedKey).second == 2u);

  // 2 -> 1: remove B. Remaining C MUST become sharedPlacement=false and use MOB_500_100_500!
  wobj.removeInteractive(b);
  CHECK(wobj.mobsiCount() == 3u);
  CHECK(!InteractiveLoadContract::sharedPlacement(*b));
  CHECK(!InteractiveLoadContract::sharedPlacement(*c));
  CHECK(c->chestAddress() == sharedKey);
  {
    const auto [rep, cnt] = InteractiveLoadContract::chestIndexBucket(idx, sharedKey);
    CHECK(cnt == 1u);
    CHECK(rep == c);
  }

  // 1 -> 0: remove C. Bucket must be erased.
  wobj.removeInteractive(c);
  CHECK(wobj.mobsiCount() == 2u);
  CHECK(InteractiveLoadContract::chestIndexBucket(idx, sharedKey).second == 0u);
  CHECK(InteractiveLoadContract::chestIndexBucketCount(idx) == 1u);

  // Remove empty-chestPlacement interactive E, then non-shared unique chest D.
  wobj.removeInteractive(e);
  CHECK(wobj.mobsiCount() == 1u);
  CHECK(InteractiveLoadContract::interactiveOrderIndex(*d) == 0u);
  CHECK(InteractiveLoadContract::chestIndexBucket(idx, uniqueKey).second == 1u);

  wobj.removeInteractive(d);
  CHECK(wobj.mobsiCount() == 0u);
  CHECK(InteractiveLoadContract::chestIndexBucketCount(idx) == 0u);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 0u);

  // Clear/rebuild recovery when interactiveObj is directly mutated or reset.
  world->addPlacement(WorldFixture::makeMob(*world, 8010u, "", 900.f, 100.f, 900.f, true), true);
  world->addPlacement(WorldFixture::makeMob(*world, 8011u, "", 900.1f, 100.f, 900.f, true), true);
  CHECK(wobj.mobsiCount() == 2u);
  CHECK(InteractiveLoadContract::sharedPlacement(wobj.mobsi(0)));
  CHECK(InteractiveLoadContract::sharedPlacement(wobj.mobsi(1)));

  // Simulate direct vector pop without going through removeInteractive -> indexedCount mismatches size().
  InteractiveLoadContract::interactiveObj(wobj).pop_back();
  CHECK(wobj.mobsiCount() == 1u);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 2u);

  // Adding a new placement at a different location must trigger rebuild() and clear stale sharedPlacement on mobsi(0)!
  world->addPlacement(WorldFixture::makeMob(*world, 8012u, "", 950.f, 100.f, 950.f, true), true);
  CHECK(wobj.mobsiCount() == 2u);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 2u);
  CHECK(!InteractiveLoadContract::chestIndexDirty(idx));
  CHECK(!InteractiveLoadContract::sharedPlacement(wobj.mobsi(0)));
  CHECK(wobj.mobsi(0).chestAddress() == "MOB_900_100_900");
  CHECK(!InteractiveLoadContract::sharedPlacement(wobj.mobsi(1)));

  // Full interactiveObj + chestIndex clear recovery.
  InteractiveLoadContract::interactiveObj(wobj).clear();
  InteractiveLoadContract::chestIndexClear(idx);
  CHECK(wobj.mobsiCount() == 0u);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 0u);
  world->addPlacement(WorldFixture::makeMob(*world, 8013u, "", 980.f, 100.f, 980.f, true), true);
  CHECK(wobj.mobsiCount() == 1u);
  CHECK(InteractiveLoadContract::chestIndexIndexedCount(idx) == 1u);
  CHECK(!InteractiveLoadContract::sharedPlacement(wobj.mobsi(0)));
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  try {
    testZeroAllocIsFieldPatched();
    testZeroAllocFindMobPlacement();
    testScaleAndBaselineOracleParity();

    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-interactive-load-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(static_cast<int>(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());
    CHECK(cmd.rootPath().empty());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testHeadlessWorldLoadAndChestDeduplication(gothic);
    testRemoveInteractiveAndChestIndexRebuild(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-interactive-load-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-interactive-load-contract: ALL PASSED\n");
  return 0;
  }
