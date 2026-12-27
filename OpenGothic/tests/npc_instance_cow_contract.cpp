// Headless asset-free contract test and 1k-NPC ScopedAllocCounter footprint proof for
// Copy-on-Write NpcInstance templates & shared Npc::routines tables (zero Gothic II data, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/objects/npcroutinetable.h"
#include "world/objects/npc_tables.h"
#include "world/records/liveinstances.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <miniz.h>

#include <algorithm>
#include <atomic>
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
#include <malloc.h>
#include <random>
#endif
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_NPC_COW_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_NPC_COW_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_NPC_COW_HAS_ASAN 1
#endif
#if !defined(GOTHIC_NPC_COW_HAS_ASAN)
#  define GOTHIC_NPC_COW_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_NPC_COW_HAS_ASAN == 0);

#if !GOTHIC_NPC_COW_HAS_ASAN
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

#if !GOTHIC_NPC_COW_HAS_ASAN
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

namespace {

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
  ++failCount;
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
    std::string       tmpl = (base / "gothic_npc_cow_contract_XXXXXX").string();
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
      fs::path        cand   = base / ("gothic_npc_cow_contract_" + std::to_string(suffix));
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

void writeTextFile(const fs::path& p, std::string_view text) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + p.string());
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  }

struct ZipEntry final {
  std::string          name;
  std::vector<uint8_t> payload;
  };

struct ZipReaderGuard final {
  mz_zip_archive zip{};
  bool           active = false;
  ~ZipReaderGuard() {
    if(active)
      mz_zip_reader_end(&zip);
    }
  };

std::vector<ZipEntry> extractZipEntries(const std::vector<uint8_t>& zipBytes, std::string_view filter) {
  ZipReaderGuard guard;
  if(!mz_zip_reader_init_mem(&guard.zip, zipBytes.data(), zipBytes.size(), 0))
    throw std::runtime_error("mz_zip_reader_init_mem failed");
  guard.active = true;

  const mz_uint         numFiles = mz_zip_reader_get_num_files(&guard.zip);
  std::vector<ZipEntry> entries;
  entries.reserve(numFiles);

  for(mz_uint i = 0; i < numFiles; ++i) {
    if(mz_zip_reader_is_file_a_directory(&guard.zip, i))
      continue;
    mz_zip_archive_file_stat st{};
    if(!mz_zip_reader_file_stat(&guard.zip, i, &st))
      throw std::runtime_error("mz_zip_reader_file_stat failed");
    std::string entryName(st.m_filename);
    if(!filter.empty() && entryName.find(filter) == std::string::npos)
      continue;
    if(st.m_uncomp_size > uint64_t(std::numeric_limits<size_t>::max()))
      throw std::runtime_error("ZIP entry exceeds size_t");

    ZipEntry entry;
    entry.name = std::move(entryName);
    entry.payload.resize(static_cast<size_t>(st.m_uncomp_size));
    if(!entry.payload.empty() &&
       !mz_zip_reader_extract_to_mem(&guard.zip, i, entry.payload.data(), entry.payload.size(), 0))
      throw std::runtime_error("mz_zip_reader_extract_to_mem failed");
    entries.push_back(std::move(entry));
    }

  std::sort(entries.begin(), entries.end(), [](const ZipEntry& a, const ZipEntry& b) {
    return a.name < b.name;
    });
  return entries;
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

  constexpr int   N    = 8;
  constexpr float Half = 3200.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(static_cast<size_t>((N + 1) * (N + 1)));
  mesh.features.reserve(static_cast<size_t>((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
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

void writeNpcsJson(const fs::path& path, int32_t guardHp, int32_t guardLevel, std::string_view guardRoutine) {
  std::string body = R"({
  "npcs": [
    {
      "id": "empty_game:hero",
      "name": "Hero",
      "guild": 1,
      "level": 1
    },
    {
      "id": "empty_game:guard_shared",
      "name": "City Guard",
      "npc_id": 4101,
      "guild": 1,
      "level": )";
  body += std::to_string(guardLevel);
  body += R"(,
      "flags": 0,
      "senses": 7,
      "senses_range": 2000,
      "daily_routine": ")";
  body += guardRoutine;
  body += R"(",
      "start_aistate": "empty_game:zs_patrol",
      "attrs": { "hp": )";
  body += std::to_string(guardHp);
  body += R"(, "hp_max": )";
  body += std::to_string(guardHp);
  body += R"(, "mana": 20, "mana_max": 20, "str": 35, "dex": 20 },
      "protections": { "edge": 5, "blunt": 5 },
      "equipment": ["empty_game:guard_armor"],
      "inventory": [{ "item_id": "empty_game:guard_sword", "count": 1 }]
    },
    {
      "id": "empty_game:citizen_shared",
      "name": "Town Citizen",
      "npc_id": 4102,
      "guild": 1,
      "level": 5,
      "flags": 0,
      "senses": 7,
      "senses_range": 1800,
      "daily_routine": "empty_game:rtn_citizen",
      "start_aistate": "empty_game:zs_citizen_work",
      "attrs": { "hp": 90, "hp_max": 90, "mana": 10, "mana_max": 10, "str": 15, "dex": 15 },
      "protections": { "blunt": 2 }
    },
    {
      "id": "empty_game:wolf_beast",
      "name": "Wolf",
      "npc_id": 4103,
      "guild": 8,
      "is_monster": true,
      "level": 6,
      "attrs": { "hp": 80, "hp_max": 80, "str": 20, "dex": 20 }
    },
    {
      "id": "empty_game:story_owned_npc",
      "name": "Story Slot NPC",
      "npc_id": 4104,
      "guild": 1,
      "level": 8,
      "daily_routine": "empty_game:rtn_guard"
    }
  ]
}
)";
  writeTextFile(path, body);
  }

void writeRoutinesJson(const fs::path& path, std::string_view patrolSecondWp) {
  std::string body = R"({
  "routines": [
    {
      "id": "empty_game:rtn_guard",
      "npc_id": "empty_game:guard_shared",
      "rows": [
        { "start_hour": 0, "start_minute": 0, "end_hour": 12, "end_minute": 0, "state_id": "empty_game:zs_patrol", "waypoint": "WP_PATROL_A" },
        { "start_hour": 12, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "empty_game:zs_patrol", "waypoint": ")";
  body += patrolSecondWp;
  body += R"(" }
      ]
    },
    {
      "id": "empty_game:rtn_citizen",
      "npc_id": "empty_game:citizen_shared",
      "rows": [
        { "start_hour": 0, "start_minute": 0, "end_hour": 10, "end_minute": 0, "state_id": "empty_game:zs_citizen_work", "waypoint": "WP_CITIZEN_A" },
        { "start_hour": 10, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "empty_game:zs_citizen_work", "waypoint": "WP_CITIZEN_B" }
      ]
    },
    {
      "id": "empty_game:rtn_alt",
      "rows": [
        { "start_hour": 0, "start_minute": 0, "end_hour": 24, "end_minute": 0, "state_id": "empty_game:zs_patrol", "waypoint": "WP_ALT_A" }
      ]
    }
  ]
}
)";
  writeTextFile(path, body);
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

  {
    const fs::path wjsonPath = worldDir / "world.json";
    std::ifstream  wIn(wjsonPath, std::ios::binary);
    std::string    wJson{std::istreambuf_iterator<char>(wIn), std::istreambuf_iterator<char>()};
    const size_t   closePos = wJson.rfind('}');
    if(closePos == std::string::npos)
      throw std::runtime_error("malformed meadow world.json");
    wJson.insert(closePos,
                 R"(,"waypoints":[)"
                 R"({"name":"START","pos":[0,20,0]},)"
                 R"({"name":"WP_PATROL_A","pos":[200,20,0]},)"
                 R"({"name":"WP_PATROL_B","pos":[400,20,0]},)"
                 R"({"name":"WP_CITIZEN_A","pos":[-200,20,0]},)"
                 R"({"name":"WP_CITIZEN_B","pos":[-400,20,0]},)"
                 R"({"name":"WP_ALT_A","pos":[0,20,300]})"
                 R"(])");
    writeTextFile(wjsonPath, wJson);
  }

  writeTextFile(outDir / "data" / "items.json", R"({
  "items": [
    {
      "id": "empty_game:guard_armor",
      "name": "Guard Armor",
      "category": "armor",
      "value": 120,
      "protection": { "edge": 20, "blunt": 15, "point": 10 }
    },
    {
      "id": "empty_game:guard_sword",
      "name": "Guard Sword",
      "category": "weapon_1h",
      "value": 80,
      "damage_total": 30,
      "damage_type": "edge",
      "range": 95,
      "stackable": false
    }
  ]
}
)");

  writeTextFile(outDir / "data" / "activities.json", R"({
  "activities": [
    {
      "id": "empty_game:zs_patrol",
      "kind": "point",
      "point_form": "guard",
      "scheme": "FP_GUARD",
      "approach": "distance",
      "approach_distance": 450,
      "walk_mode": 1,
      "timer_seconds": 5,
      "perceptions_hook": "PERCEPTION_SET_NORMAL"
    },
    {
      "id": "empty_game:zs_citizen_work",
      "kind": "point",
      "point_form": "waypoint",
      "approach": "distance",
      "approach_distance": 450,
      "walk_mode": 1,
      "timer_seconds": 5,
      "perceptions_hook": "PERCEPTION_SET_NORMAL"
    }
  ]
}
)");

  writeRoutinesJson(outDir / "data" / "routines.json", "WP_PATROL_B");
  writeNpcsJson(outDir / "data" / "npcs.json", 180, 12, "empty_game:rtn_guard");

  writeTextFile(outDir / "data" / "dialogs.json", R"({
  "dialogs": [
    {
      "id": "empty_game:dlg_guard_hello",
      "npc": "empty_game:guard_shared",
      "title": "Report status.",
      "nr": 1,
      "permanent": true,
      "lines": [
        { "hero": false, "text": "All quiet on the perimeter." }
      ]
    }
  ]
}
)");

  writeTextFile(outDir / "mod.json", R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG CoW Contract",
  "description": "Standalone package for npc_instance_cow_contract.",
  "author": "GothicAI",
  "sdk_api": "^4.0",
  "state_schema": 1,
  "game": {
    "title": "Empty RPG CoW Contract",
    "entry_world": "meadow.zen",
    "start_waypoint": "START",
    "player_archetype": "empty_game:hero"
  },
  "data": [
    "data/items.json",
    "data/activities.json",
    "data/routines.json",
    "data/npcs.json",
    "data/dialogs.json"
  ]
}
)");
  }

struct Symbols final {
  size_t guard   = size_t(-1);
  size_t citizen = size_t(-1);
  size_t wolf    = size_t(-1);
  size_t story   = size_t(-1);
  size_t sword   = size_t(-1);
  };

Symbols resolveSymbols(GameRules& rules) {
  Symbols s;
  if(auto v = rules.findNpcInstance("empty_game:guard_shared"))
    s.guard = *v;
  if(auto v = rules.findNpcInstance("empty_game:citizen_shared"))
    s.citizen = *v;
  if(auto v = rules.findNpcInstance("empty_game:wolf_beast"))
    s.wolf = *v;
  if(auto v = rules.findNpcInstance("empty_game:story_owned_npc"))
    s.story = *v;
  if(auto v = rules.findItemInstance("empty_game:guard_sword"))
    s.sword = *v;
  return s;
  }

std::unique_ptr<GameSession> makeSession(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  if(session->world() == nullptr || session->player() == nullptr)
    throw std::runtime_error("makeSession failed: missing world or player");
  auto& cam = session->camera();
  cam.setViewport(1280, 720);
  cam.setMarvinMode(Camera::M_Free);
  cam.setPosition(Tempest::Vec3{0.f, 200.f, 0.f});
  cam.setAngles(Tempest::PointF{0.f, 0.f});
  return session;
  }

struct RoutineSnapshot final {
  gtime       start;
  gtime       end;
  ScriptFn    state;
  std::string point;

  bool operator==(const RoutineSnapshot& o) const {
    return start == o.start && end == o.end && state == o.state && point == o.point;
    }
  };

std::vector<RoutineSnapshot> snapshotRoutines(const Npc& npc) {
  std::vector<RoutineSnapshot> out;
  npc.forEachRoutine([&](const Npc::RoutineInfo& info) {
    out.push_back(RoutineSnapshot{info.start, info.end, info.state, std::string(info.point)});
    });
  return out;
  }

// ============================================================================
// 1. Template & Routine Pointer Reuse + 2. Non-Detaching Hot Paths
// ============================================================================

void testTemplateSharingAndNonDetachingHotPaths(Gothic& gothic) {
  std::printf("[CoW 1-2] Template/routine pointer reuse across 1,050 NPCs & non-detaching hot paths...\n");
  auto session = makeSession(gothic);
  auto& world  = *session->world();
  auto* hero   = session->player();
  CHECK(hero != nullptr);
  if(hero == nullptr)
    return;

  // Player always spawns detached.
  CHECK(!hero->isSharedRecord());

  const Symbols syms = resolveSymbols(world.rules());
  CHECK(syms.guard != size_t(-1) && syms.citizen != size_t(-1) && syms.sword != size_t(-1));

  constexpr size_t kPerArchetype = 525; // 1,050 total shared NPCs
  std::vector<Npc*> guards;
  std::vector<Npc*> citizens;
  guards.reserve(kPerArchetype);
  citizens.reserve(kPerArchetype);

  for(size_t i = 0; i < kPerArchetype; ++i) {
    const float dx = static_cast<float>(i % 25) * 35.f;
    const float dz = static_cast<float>(i / 25) * 35.f;
    Npc* g = world.addNpc(syms.guard, Tempest::Vec3{200.f + dx, 20.f, dz});
    Npc* c = world.addNpc(syms.citizen, Tempest::Vec3{-200.f - dx, 20.f, dz});
    CHECK(g != nullptr && c != nullptr);
    if(g != nullptr)
      guards.push_back(g);
    if(c != nullptr)
      citizens.push_back(c);
    }

  CHECK(guards.size() == kPerArchetype && citizens.size() == kPerArchetype);
  const NpcRecord* guardTmplAddr      = &guards[0]->handle();
  const NpcRecord* citizenTmplAddr    = &citizens[0]->handle();
  const auto*      guardRoutinesPtr   = &guards[0]->routineRows();
  const auto*      citizenRoutinesPtr = &citizens[0]->routineRows();

  CHECK(guardTmplAddr != citizenTmplAddr);
  CHECK(guardRoutinesPtr != citizenRoutinesPtr);

  for(size_t i = 0; i < kPerArchetype; ++i) {
    CHECK(guards[i]->isSharedRecord());
    CHECK(guards[i]->isSharedRoutines());
    CHECK(&guards[i]->handle() == guardTmplAddr);
    CHECK(&guards[i]->routineRows() == guardRoutinesPtr);
    CHECK(guards[i]->handle().id == 4101);
    CHECK(guards[i]->protection(PROT_EDGE) == 25); // base 5 + guard_armor 20, interned without detaching
    CHECK(guards[i]->protection(PROT_BLUNT) == 20);
    CHECK(guards[i]->protectionTableIdForContract() != NpcProtectionTables::InvalidId);

    CHECK(citizens[i]->isSharedRecord());
    CHECK(citizens[i]->isSharedRoutines());
    CHECK(&citizens[i]->handle() == citizenTmplAddr);
    CHECK(&citizens[i]->routineRows() == citizenRoutinesPtr);
    CHECK(citizens[i]->handle().id == 4102);
    CHECK(citizens[i]->protection(PROT_BLUNT) == 2);
    }

  // Hot-path mutations that must NOT detach NpcInstance or allocate new SharedTable entries.
  const size_t routineTablesBefore = world.npcRoutineTables().tableCount();

  for(size_t i = 0; i < 16; ++i) {
    Npc& g = *guards[i];
    g.setWaypointName("WP_PATROL_B");
    g.setAivar(19, 3);
    g.setSenses(1 | 2);
    g.setSensesRange(1500);
    g.changeProtection(PROT_FIRE, 42);
    g.setWeaponFlags(3);
    CHECK(g.isSharedRecord());
    CHECK(g.weaponFlags() == 3);
    g.setWeaponFlags(0);

    CHECK(g.isSharedRecord());
    CHECK(g.isSharedRoutines());
    CHECK(&g.handle() == guardTmplAddr);
    CHECK(&g.routineRows() == guardRoutinesPtr);
    CHECK(g.waypointName() == "WP_PATROL_B");
    CHECK(g.aivar(19) == 3);
    CHECK(g.senses() == (1 | 2));
    CHECK(g.sensesRange() == 1500);
    CHECK(g.protection(PROT_FIRE) == 42);
    CHECK(g.weaponFlags() == 0);

    Npc& c = *citizens[i];
    c.setToFistMode();
    CHECK(c.isSharedRecord());
    CHECK(c.weaponFlags() == 1);
    c.closeWeapon(true);
    CHECK(c.isSharedRecord());
    CHECK(&c.handle() == citizenTmplAddr);
    CHECK(c.weaponFlags() == 0);
    }

  // Steady-state routine and perception ticks: 0 detaches and 0 extra routine table allocations.
  for(int tick = 0; tick < 10; ++tick)
    CHECK(session->tick(34));

  CHECK(world.npcRoutineTables().tableCount() == routineTablesBefore);
  for(size_t i = 0; i < kPerArchetype; ++i) {
    CHECK(guards[i]->isSharedRecord());
    CHECK(guards[i]->isSharedRoutines());
    CHECK(&guards[i]->handle() == guardTmplAddr);
    CHECK(&guards[i]->routineRows() == guardRoutinesPtr);

    CHECK(citizens[i]->isSharedRecord());
    CHECK(citizens[i]->isSharedRoutines());
    CHECK(&citizens[i]->handle() == citizenTmplAddr);
    CHECK(&citizens[i]->routineRows() == citizenRoutinesPtr);
    }
  }

// ============================================================================
// 1b & 3b. StoryGraph-Owned Slot Detach & Npc::dialogChoices Parity
// ============================================================================

void testStoryGraphSlotAndDialogChoices(Gothic& gothic) {
  std::printf("[CoW 1b/3b] StoryGraph-owned slot detach & Npc::dialogChoices parity...\n");
  auto session = makeSession(gothic);
  auto& world  = *session->world();
  auto* hero   = session->player();
  auto* mr     = dynamic_cast<modkit::ModGameRules*>(&world.rules());
  CHECK(hero != nullptr && mr != nullptr);
  if(hero == nullptr || mr == nullptr)
    return;

  const Symbols syms = resolveSymbols(world.rules());
  CHECK(syms.guard != size_t(-1) && syms.story != size_t(-1));

  // Part 1: Declarative dialogs.json on a shared NPC (Npc::dialogChoices must resolve self/other).
  {
    Npc* sharedGuard = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(sharedGuard != nullptr);
    if(sharedGuard != nullptr) {
      CHECK(sharedGuard->isSharedRecord());
      const auto choices = sharedGuard->dialogChoices(*hero, {}, false);
      CHECK(!choices.empty());
      bool foundGuardDlg = false;
      for(const auto& ch : choices) {
        if(ch.title == "Report status.")
          foundGuardDlg = true;
        }
      CHECK(foundGuardDlg);
      // dialogChoices passes handlePtr() -> detached once for StoryGraph / callback safety.
      CHECK(!sharedGuard->isSharedRecord());
      }
  }

  // Part 2: In-memory StoryProgramRunner with StoryGraph-owned NPC slot & stock DialogInstance.
  {
    StockStoryPrograms::Catalog cat;
    constexpr uint32_t kCondProgId = 7001u;
    constexpr uint32_t kInfoProgId = 7002u;
    constexpr uint32_t kDlgId      = 7003u;

    {
      StockStoryPrograms::Entry cond;
      cond.id          = kCondProgId;
      cond.name        = "DIA_GUARD_COW_COND";
      cond.returnType  = 2u; // NativeValue::Int
      cond.program.returns = true;
      storygraph::Step ret;
      ret.kind  = storygraph::Step::Return;
      ret.value = storygraph::ex::op(
        "==",
        {storygraph::ex::field(storygraph::ex::inst("SELF"), "ID"),
         storygraph::ex::integer(4101)});
      cond.program.steps.push_back(std::move(ret));
      cat.programs.emplace(kCondProgId, std::move(cond));
      cat.symbols.emplace("DIA_GUARD_COW_COND", kCondProgId);
    }
    {
      StockStoryPrograms::Entry info;
      info.id   = kInfoProgId;
      info.name = "DIA_GUARD_COW_INFO";
      cat.programs.emplace(kInfoProgId, std::move(info));
      cat.symbols.emplace("DIA_GUARD_COW_INFO", kInfoProgId);
    }

    NativeBaseCatalog::Selection nativeCat;
    nativeCat.identities.npcs.push_back(NativeBaseCatalog::Identity{
      static_cast<uint32_t>(syms.story), "STORY_OWNED_NPC"});
    nativeCat.identities.dialogs.push_back(NativeBaseCatalog::Identity{
      kDlgId, "DIA_GUARD_COW"});

    auto dlg = std::make_shared<DialogInstance>();
    dlg->setRecordIdentity(kDlgId);
    dlg->npc         = static_cast<int32_t>(syms.guard);
    dlg->nr          = 1;
    dlg->important   = 0;
    dlg->condition   = static_cast<int32_t>(kCondProgId);
    dlg->information = static_cast<int32_t>(kInfoProgId);
    dlg->description = "StoryGraph Guard CoW Check";
    dlg->permanent   = 1;

    mr->ensureStoryPrograms().initFromCatalog(
      std::move(cat), std::move(nativeCat), {dlg}, {});
    mr->storyPrograms()->setWorld(&world);

    // StoryGraph-owned slot spawns detached immediately.
    Npc* ownedNpc = world.addNpc(syms.story, "START");
    CHECK(ownedNpc != nullptr);
    if(ownedNpc != nullptr) {
      CHECK(!ownedNpc->isSharedRecord());
      CHECK(mr->findNpc(ownedNpc->handlePtr().get()) == ownedNpc);
      }

    // Unowned archetype still spawns shared, and dialogChoices resolves self.id == 4101.
    Npc* sharedGuard2 = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(sharedGuard2 != nullptr);
    if(sharedGuard2 != nullptr) {
      CHECK(sharedGuard2->isSharedRecord());
      const auto choices = sharedGuard2->dialogChoices(*hero, {}, false);
      bool foundStoryDlg = false;
      for(const auto& ch : choices) {
        if(ch.title == "StoryGraph Guard CoW Check")
          foundStoryDlg = true;
        }
      CHECK(foundStoryDlg);
      }
  }
  }

// ============================================================================
// 3. CoW Isolation, Zero-Shadowing, TransformBack & Routine CoW
// ============================================================================

void testCowIsolationTransformAndRoutines(Gothic& gothic) {
  std::printf("[CoW 3] CoW isolation, zero-shadowing, TransformBack & routine CoW...\n");
  auto session = makeSession(gothic);
  auto& world  = *session->world();
  const Symbols syms = resolveSymbols(world.rules());
  CHECK(syms.guard != size_t(-1) && syms.wolf != size_t(-1));

  Npc* npcA = world.addNpc(syms.guard, "WP_PATROL_A");
  Npc* npcB = world.addNpc(syms.guard, "WP_PATROL_A");
  CHECK(npcA != nullptr && npcB != nullptr);
  if(npcA == nullptr || npcB == nullptr)
    return;

  const NpcRecord* tmplAddr = &npcB->handle();
  CHECK(&npcA->handle() == tmplAddr);
  CHECK(npcA->isSharedRecord() && npcB->isSharedRecord());

  // Apply all 6 compact overrides on npcA without detaching.
  npcA->setWaypointName("WP_PATROL_B");
  npcA->setAivar(19, 11);
  npcA->setSenses(1 | 4);
  npcA->setSensesRange(1234);
  npcA->changeProtection(PROT_EDGE, 77);
  npcA->changeProtection(PROT_FIRE, 33);
  npcA->setWeaponFlags(3);
  CHECK(npcA->isSharedRecord());
  CHECK(npcA->protectionTableIdForContract() != NpcProtectionTables::InvalidId);

  // Mutate npcA via changeAttribute / setAivar(5) / mutableHandle() -> only npcA detaches.
  const int32_t origHp    = npcB->attribute(ATR_HITPOINTS);
  const int32_t origLevel = npcB->level();
  const NpcFlag origFlags = npcB->handle().flags;

  npcA->changeAttribute(ATR_HITPOINTS, -25, false);
  CHECK(!npcA->isSharedRecord());
  CHECK(npcB->isSharedRecord());
  CHECK(&npcB->handle() == tmplAddr);

  npcA->setAivar(5, 99);
  npcA->mutableHandle().level = 44;
  npcA->mutableHandle().flags = NpcFlag::IMMORTAL;

  // Prior 6 overrides preserved on detached record, and override state cleared (no shadowing).
  CHECK(npcA->attribute(ATR_HITPOINTS) == origHp - 25);
  CHECK(npcA->aivar(5) == 99);
  CHECK(npcA->level() == 44);
  CHECK(npcA->handle().flags == NpcFlag::IMMORTAL);
  CHECK(npcA->waypointName() == "WP_PATROL_B");
  CHECK(npcA->aivar(19) == 11);
  CHECK(npcA->senses() == (1 | 4));
  CHECK(npcA->sensesRange() == 1234);
  CHECK(npcA->protection(PROT_EDGE) == 77);
  CHECK(npcA->protection(PROT_FIRE) == 33);
  CHECK(npcA->weaponFlags() == 3);
  CHECK(npcA->protectionTableIdForContract() == NpcProtectionTables::InvalidId);

  // Zero-shadowing check: direct handlePtr() writes must be visible through Npc getters,
  // and Npc setters must write directly into *hnpc without reactivating overrides.
  auto ptrA = npcA->handlePtr();
  ptrA->wp               = "WP_DIRECT_WRITE";
  ptrA->aivar[19]        = 777;
  ptrA->senses           = 2;
  ptrA->senses_range     = 888;
  ptrA->weapon           = 5;
  ptrA->protection[PROT_FIRE] = 99;
  CHECK(npcA->waypointName() == "WP_DIRECT_WRITE");
  CHECK(npcA->aivar(19) == 777);
  CHECK(npcA->senses() == 2);
  CHECK(npcA->sensesRange() == 888);
  CHECK(npcA->weaponFlags() == 5);
  CHECK(npcA->protection(PROT_FIRE) == 99);

  npcA->setWaypointName("WP_SETTER_WRITE");
  npcA->setAivar(19, 654);
  npcA->setSenses(7);
  npcA->setSensesRange(1900);
  npcA->setWeaponFlags(1);
  npcA->changeProtection(PROT_FIRE, 55);
  CHECK(npcA->handle().wp == "WP_SETTER_WRITE");
  CHECK(npcA->handle().aivar[19] == 654);
  CHECK(npcA->handle().senses == 7);
  CHECK(npcA->handle().senses_range == 1900);
  CHECK(npcA->handle().weapon == 1);
  CHECK(npcA->handle().protection[PROT_FIRE] == 55);
  CHECK(npcA->protectionTableIdForContract() == NpcProtectionTables::InvalidId);

  // Sibling npcB & template completely untouched.
  CHECK(npcB->attribute(ATR_HITPOINTS) == origHp);
  CHECK(npcB->aivar(5) == 0);
  CHECK(npcB->aivar(19) == 0);
  CHECK(npcB->level() == origLevel);
  CHECK(npcB->handle().flags == origFlags);
  CHECK(npcB->waypointName() == "WP_PATROL_A");
  CHECK(npcB->protection(PROT_EDGE) == 25);
  CHECK(npcB->protection(PROT_FIRE) == 0);
  CHECK(npcB->weaponFlags() == 0);

  // Drawing a weapon with non-zero damage stats detaches via Inventory::applyWeaponStats without affecting siblings.
  if(syms.sword != size_t(-1)) {
    Npc* npcWpn = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(npcWpn != nullptr);
    if(npcWpn != nullptr) {
      CHECK(npcWpn->isSharedRecord());
      npcWpn->setToFightMode(syms.sword);
      CHECK(!npcWpn->isSharedRecord());
      CHECK(npcWpn->handle().damage[PROT_EDGE] == 30);
      CHECK(npcWpn->weaponFlags() == 3);
      npcWpn->closeWeapon(true);
      CHECK(npcWpn->handle().damage[PROT_EDGE] == 0);
      CHECK(npcWpn->weaponFlags() == 0);
      CHECK(npcB->isSharedRecord());
      CHECK(npcB->handle().damage[PROT_EDGE] == 0);
      }
    }

  // Npc::startState / exchangeNpcRoutine regression: ensureUniqueRecord() inside _End callback must not corrupt wpOverride mid-startState.
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(&world.rules())) {
    const ScriptFn patrolFn  = world.rules().findFunction("empty_game:zs_patrol");
    const ScriptFn citizenFn = world.rules().findFunction("empty_game:zs_citizen_work");
    CHECK(patrolFn.isValid() && citizenFn.isValid());

    Npc* stNpc1 = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* stNpc2 = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(stNpc1 != nullptr && stNpc2 != nullptr);
    if(stNpc1 != nullptr && stNpc2 != nullptr) {
      CHECK(stNpc1->startState(patrolFn, "WP_POST"));
      CHECK(stNpc2->startState(patrolFn, "WP_POST_LONG_OVERRIDDEN_WAYPOINT"));
      for(int t = 0; t < 8 && (!stNpc1->isStateStarted() || !stNpc2->isStateStarted()); ++t)
        CHECK(session->tick(34));
      CHECK(stNpc1->isStateStarted() && stNpc2->isStateStarted());

      stNpc1->setWaypointName("WP_POST");
      stNpc2->setWaypointName("WP_POST_LONG_OVERRIDDEN_WAYPOINT");
      CHECK(stNpc1->isSharedRecord() && stNpc2->isSharedRecord());

      int exitHookCalls = 0;
      mr->setRoutineExitCallback([&](const modkit::RoutineLifecycleHookInput& in) -> modkit::RoutineLifecycleHookResult {
        if(in.entity == stNpc1->entityId()) {
          ++exitHookCalls;
          stNpc1->setAivar(5, 88); // triggers ensureUniqueRecord() -> clears wpOverride during clearState()
          } else if(in.entity == stNpc2->entityId()) {
          ++exitHookCalls;
          stNpc2->setAivar(5, 89); // triggers ensureUniqueRecord() -> swaps & frees heap wpOverride during clearState()
          }
        return {};
        });

      CHECK(stNpc1->startState(citizenFn, stNpc1->waypointName()));
      CHECK(mr->exchangeNpcRoutine(*stNpc2, "empty_game:zs_citizen_work"));
      mr->setRoutineExitCallback({});

      CHECK(exitHookCalls == 2);
      CHECK(!stNpc1->isSharedRecord() && !stNpc2->isSharedRecord());
      CHECK(stNpc1->aivar(5) == 88 && stNpc2->aivar(5) == 89);
      CHECK(stNpc1->waypointName() == "WP_POST");
      CHECK(stNpc1->handle().wp == "WP_POST");
      CHECK(stNpc2->waypointName() == "WP_POST_LONG_OVERRIDDEN_WAYPOINT");
      CHECK(stNpc2->handle().wp == "WP_POST_LONG_OVERRIDDEN_WAYPOINT");
      }
    }

  // TransformBack parity on shared NPC with all 6 overrides (both immediate & across save/load).
  {
    Npc* tfNpc = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(tfNpc != nullptr);
    if(tfNpc != nullptr) {
      tfNpc->setWaypointName("WP_PATROL_B");
      tfNpc->setAivar(19, 21);
      tfNpc->setSenses(3);
      tfNpc->setSensesRange(1600);
      tfNpc->changeProtection(PROT_EDGE, 88);
      tfNpc->setWeaponFlags(3);
      CHECK(tfNpc->isSharedRecord());

      CHECK(tfNpc->transformInto(syms.wolf));
      CHECK(tfNpc->isTransformed());
      CHECK(!tfNpc->isSharedRecord());
      CHECK(tfNpc->instanceSymbol() == syms.wolf);
      tfNpc->setWaypointName("WP_CITIZEN_A");
      tfNpc->setAivar(19, 77);

      tfNpc->transformBack();
      CHECK(!tfNpc->isTransformed());
      CHECK(!tfNpc->isSharedRecord());
      CHECK(tfNpc->instanceSymbol() == syms.guard);
      CHECK(tfNpc->waypointName() == "WP_PATROL_B");
      CHECK(tfNpc->senses() == 3);
      CHECK(tfNpc->sensesRange() == 1600);
      CHECK(tfNpc->protection(PROT_EDGE) == 88);
      CHECK(tfNpc->weaponFlags() == 3);
      CHECK(tfNpc->aivar(19) == 77); // TransformBack preserves transformed-form aivars
      CHECK(tfNpc->protectionTableIdForContract() == NpcProtectionTables::InvalidId);
      tfNpc->handlePtr()->wp = "WP_POST_TF_DIRECT";
      CHECK(tfNpc->waypointName() == "WP_POST_TF_DIRECT");

      // TransformInto -> save -> load -> transformBack
      CHECK(tfNpc->transformInto(syms.wolf));
      std::vector<uint8_t> tfBytes;
      Tempest::Pixmap      thumb;
      {
        Tempest::MemWriter writer(tfBytes);
        Serialize          fout(writer);
        session->save(fout, "TfSave", thumb);
      }
      const uint32_t tfId = world.npcId(tfNpc);
      CHECK(tfId != uint32_t(-1));

      Tempest::MemReader reader(tfBytes);
      Serialize          fin(reader);
      GameSession        loadedTf(fin, gothic.createStandaloneRules());
      CHECK(loadedTf.world() != nullptr);
      if(loadedTf.world() != nullptr) {
        Npc* reloadedTf = loadedTf.world()->npcById(tfId);
        CHECK(reloadedTf != nullptr);
        if(reloadedTf != nullptr) {
          CHECK(reloadedTf->isTransformed());
          reloadedTf->transformBack();
          CHECK(!reloadedTf->isTransformed());
          CHECK(reloadedTf->instanceSymbol() == syms.guard);
          CHECK(reloadedTf->waypointName() == "WP_POST_TF_DIRECT");
          CHECK(reloadedTf->protection(PROT_EDGE) == 88);
          }
        }
      }
  }

  // Routine CoW: addRoutine / clearRoutine / exchangeNpcRoutine.
  {
    Npc* rA = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* rB = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* rC = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(rA != nullptr && rB != nullptr && rC != nullptr);
    if(rA != nullptr && rB != nullptr && rC != nullptr) {
      const auto* sharedPtr = &rB->routineRows();
      CHECK(rA->isSharedRoutines() && rB->isSharedRoutines() && rC->isSharedRoutines());
      CHECK(&rA->routineRows() == sharedPtr && &rC->routineRows() == sharedPtr);

      const ScriptFn patrolFn = world.rules().findFunction("empty_game:zs_patrol");
      CHECK(patrolFn.isValid());
      rA->addRoutine(gtime(8, 0), gtime(14, 0), static_cast<uint32_t>(patrolFn.ptr), "WP_ALT_A");
      CHECK(!rA->isSharedRoutines());
      CHECK(rA->routineRows().size() == 3u);
      CHECK(rB->isSharedRoutines());
      CHECK(&rB->routineRows() == sharedPtr);
      CHECK(rB->routineRows().size() == 2u);

      rA->clearRoutine();
      CHECK(rA->routineRows().empty());
      CHECK(!rA->isSharedRoutines());
      CHECK(rB->routineRows().size() == 2u);

      CHECK(world.setModNpcRoutine(*rA, "empty_game:rtn_alt"));
      CHECK(world.setModNpcRoutine(*rC, "empty_game:rtn_alt"));
      CHECK(rA->isSharedRoutines() && rC->isSharedRoutines());
      CHECK(&rA->routineRows() == &rC->routineRows());
      CHECK(rA->routineRows().size() == 1u);
      CHECK(rA->routineRows()[0].wayPointName() == "WP_ALT_A");
      CHECK(rB->isSharedRoutines() && &rB->routineRows() == sharedPtr);
      }
  }
  }

// ============================================================================
// 4. Bit-Exact Save/Load, WorldObjects::resetPositionToTA() & syncPatchCaches()
// ============================================================================

void testSaveLoadResetTAAndSyncPatchCaches(Gothic& gothic, const fs::path& gameDir) {
  std::printf("[CoW 4] Bit-exact Npc::save parity, full save/load, resetPositionToTA & syncPatchCaches...\n");
  auto session = makeSession(gothic);
  auto& world  = *session->world();
  const Symbols syms = resolveSymbols(world.rules());
  CHECK(syms.guard != size_t(-1) && syms.citizen != size_t(-1));

  // 4a. Bit-exact Npc::save /data ZIP entry parity between compact-overridden shared NPC and detached NPC.
  {
    Npc* sharedCmp   = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* detachedCmp = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(sharedCmp != nullptr && detachedCmp != nullptr);
    if(sharedCmp != nullptr && detachedCmp != nullptr) {
      for(Npc* n : {sharedCmp, detachedCmp}) {
        n->setWaypointName("WP_PATROL_B");
        n->setAivar(19, 5);
        n->setSenses(1 | 2);
        n->setSensesRange(1555);
        n->changeProtection(PROT_FIRE, 47);
        n->setWeaponFlags(3);
        n->setPerceptionTime(5000);
        }
      (void)detachedCmp->mutableHandle();
      CHECK(sharedCmp->isSharedRecord());
      CHECK(!detachedCmp->isSharedRecord());

      std::vector<uint8_t> sharedBuf, detachedBuf;
      {
        Tempest::MemWriter w(sharedBuf);
        Serialize          out(w);
        out.setContext(&world);
        sharedCmp->save(out, 0, "/cmp/");
      }
      {
        Tempest::MemWriter w(detachedBuf);
        Serialize          out(w);
        out.setContext(&world);
        detachedCmp->save(out, 0, "/cmp/");
      }
      const auto sharedEntries   = extractZipEntries(sharedBuf, "/data");
      const auto detachedEntries = extractZipEntries(detachedBuf, "/data");
      CHECK(sharedEntries.size() == 1u && detachedEntries.size() == 1u);
      if(sharedEntries.size() == 1u && detachedEntries.size() == 1u) {
        CHECK(sharedEntries[0].name == detachedEntries[0].name);
        CHECK(sharedEntries[0].payload == detachedEntries[0].payload);
        }
      }
  }

  // 4b. Full GameSession save/load across shared, override-only, mutated-detached, and routine-exchanged NPCs.
  {
    Npc* plainShared1    = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* plainShared2    = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* overrideShared1 = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* overrideShared2 = world.addNpc(syms.citizen, "WP_CITIZEN_A");
    Npc* detachedNpc     = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* exchangedNpc1   = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* exchangedNpc2   = world.addNpc(syms.citizen, "WP_CITIZEN_A");
    CHECK(plainShared1 && plainShared2 && overrideShared1 && overrideShared2 &&
          detachedNpc && exchangedNpc1 && exchangedNpc2);

    overrideShared1->setWaypointName("WP_PATROL_B");
    overrideShared1->setAivar(19, 9);
    overrideShared1->setSenses(1 | 4);
    overrideShared1->setSensesRange(1337);
    overrideShared1->changeProtection(PROT_MAGIC, 66);
    overrideShared1->setWeaponFlags(2);

    overrideShared2->setWaypointName("WP_CITIZEN_B");
    overrideShared2->setAivar(19, 4);
    overrideShared2->changeProtection(PROT_EDGE, 19);

    detachedNpc->setWaypointName("WP_ALT_A");
    detachedNpc->setAivar(5, 123);
    detachedNpc->mutableHandle().level = 33;
    const ScriptFn patrolFn  = world.rules().findFunction("empty_game:zs_patrol");
    const ScriptFn citizenFn = world.rules().findFunction("empty_game:zs_citizen_work");
    CHECK(patrolFn.isValid() && citizenFn.isValid());
    // Add two rows with identical start hour (8:00) to verify forEachRoutine order preservation.
    detachedNpc->addRoutine(gtime(8, 0), gtime(10, 0), static_cast<uint32_t>(patrolFn.ptr), "WP_PATROL_B");
    detachedNpc->addRoutine(gtime(8, 0), gtime(11, 0), static_cast<uint32_t>(citizenFn.ptr), "WP_CITIZEN_B");

    CHECK(world.setModNpcRoutine(*exchangedNpc1, "empty_game:rtn_alt"));
    CHECK(world.setModNpcRoutine(*exchangedNpc2, "empty_game:rtn_alt"));

    const uint32_t idPlain1   = world.npcId(plainShared1);
    const uint32_t idPlain2   = world.npcId(plainShared2);
    const uint32_t idOvr1     = world.npcId(overrideShared1);
    const uint32_t idOvr2     = world.npcId(overrideShared2);
    const uint32_t idDetached = world.npcId(detachedNpc);
    const uint32_t idExch1    = world.npcId(exchangedNpc1);
    const uint32_t idExch2    = world.npcId(exchangedNpc2);

    const auto expectedDetachedRoutines = snapshotRoutines(*detachedNpc);
    const auto expectedExchRoutines     = snapshotRoutines(*exchangedNpc1);

    std::vector<uint8_t> saveBytes;
    Tempest::Pixmap      thumb;
    {
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      session->save(fout, "CoWFull", thumb);
    }

    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    GameSession        loaded(fin, gothic.createStandaloneRules());
    CHECK(loaded.world() != nullptr);
    if(loaded.world() != nullptr) {
      World& lw = *loaded.world();
      Npc* lp1  = lw.npcById(idPlain1);
      Npc* lp2  = lw.npcById(idPlain2);
      Npc* lo1  = lw.npcById(idOvr1);
      Npc* lo2  = lw.npcById(idOvr2);
      Npc* ld   = lw.npcById(idDetached);
      Npc* le1  = lw.npcById(idExch1);
      Npc* le2  = lw.npcById(idExch2);
      CHECK(lp1 && lp2 && lo1 && lo2 && ld && le1 && le2);
      if(lp1 && lp2 && lo1 && lo2 && ld && le1 && le2) {
        // Unmodified & override-only NPCs reload shared.
        CHECK(lp1->isSharedRecord() && lp2->isSharedRecord() && lo1->isSharedRecord() && lo2->isSharedRecord());
        CHECK(lp1->isSharedRoutines() && lp2->isSharedRoutines() && lo1->isSharedRoutines() && lo2->isSharedRoutines());
        CHECK(&lp1->handle() == &lp2->handle());
        CHECK(&lp1->handle() == &lo1->handle());
        CHECK(&lp1->routineRows() == &lp2->routineRows());
        CHECK(&lp1->routineRows() == &lo1->routineRows());

        CHECK(lo1->waypointName() == "WP_PATROL_B");
        CHECK(lo1->aivar(19) == 9);
        CHECK(lo1->senses() == (1 | 4));
        CHECK(lo1->sensesRange() == 1337);
        CHECK(lo1->protection(PROT_MAGIC) == 66);
        CHECK(lo1->protection(PROT_EDGE) == 25);
        CHECK(lo1->weaponFlags() == 2);

        CHECK(lo2->waypointName() == "WP_CITIZEN_B");
        CHECK(lo2->aivar(19) == 4);
        CHECK(lo2->protection(PROT_EDGE) == 19);

        // Mutated-detached NPC reloads detached record & shared interned routines in exact order.
        CHECK(!ld->isSharedRecord());
        CHECK(ld->isSharedRoutines());
        CHECK(ld->waypointName() == "WP_ALT_A");
        CHECK(ld->aivar(5) == 123);
        CHECK(ld->level() == 33);
        CHECK(snapshotRoutines(*ld) == expectedDetachedRoutines);

        // Routine-exchanged NPCs reload with shared exchanged routines.
        CHECK(le1->isSharedRecord());
        CHECK(le1->isSharedRoutines() && le2->isSharedRoutines());
        CHECK(&le1->routineRows() == &le2->routineRows());
        CHECK(snapshotRoutines(*le1) == expectedExchRoutines);
        }
      }
  }

  // 4c. WorldObjects::resetPositionToTA() retires shared npcInvalid NPCs without detaching
  //     while keeping handlePtr()-retained npcInvalid NPCs alive and revivable.
  {
    Npc* sharedInvalid   = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* retainedInvalid = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(sharedInvalid != nullptr && retainedInvalid != nullptr);
    if(sharedInvalid != nullptr && retainedInvalid != nullptr) {
      const NpcRecord* tmplBefore = &sharedInvalid->handle();
      auto retainedPtr = retainedInvalid->handlePtr();
      CHECK(sharedInvalid->isSharedRecord());
      CHECK(!sharedInvalid->hasExternalRecordRefs());
      CHECK(!retainedInvalid->isSharedRecord());
      CHECK(retainedInvalid->hasExternalRecordRefs());

      sharedInvalid->clearRoutine();
      sharedInvalid->setWaypointName("__COW_INVALID_WP");
      retainedInvalid->clearRoutine();
      retainedInvalid->setWaypointName("__COW_INVALID_WP");

      world.resetPositionToTA();
      // Both moved into npcInvalid on first reset.
      CHECK(world.npcId(sharedInvalid) == uint32_t(-1));
      CHECK(world.npcId(retainedInvalid) == uint32_t(-1));
      CHECK(sharedInvalid->isSharedRecord());
      CHECK(&sharedInvalid->handle() == tmplBefore);

      // Give both a valid waypoint and reset again: sharedInvalid retires (remains shared!),
      // while retainedInvalid revives back into npcArr.
      sharedInvalid->setWaypointName("START");
      retainedInvalid->setWaypointName("START");
      world.resetPositionToTA();
      CHECK(world.npcId(sharedInvalid) == uint32_t(-1));
      CHECK(sharedInvalid->isSharedRecord());
      CHECK(&sharedInvalid->handle() == tmplBefore);
      CHECK(world.npcId(retainedInvalid) != uint32_t(-1));
      }
  }

  // 4d. syncPatchCaches() via reloadModData() invalidates caches safely without dangling older NPCs.
  {
    Npc* preReload1 = world.addNpc(syms.guard, "WP_PATROL_A");
    Npc* preReload2 = world.addNpc(syms.guard, "WP_PATROL_A");
    CHECK(preReload1 != nullptr && preReload2 != nullptr);
    if(preReload1 != nullptr && preReload2 != nullptr) {
      const NpcRecord* oldTmplPtr = &preReload1->handle();
      const auto*      oldRtnPtr  = &preReload1->routineRows();
      CHECK(preReload1->level() == 12);
      CHECK(preReload1->attribute(ATR_HITPOINTSMAX) == 180);
      CHECK(oldRtnPtr->size() == 2u && (*oldRtnPtr)[1].wayPointName() == "WP_PATROL_B");

      const fs::path npcsPath = gameDir / "data" / "npcs.json";
      const fs::path rtnsPath = gameDir / "data" / "routines.json";
      struct RestoreGuard final {
        const fs::path& npcs;
        const fs::path& rtns;
        ~RestoreGuard() {
          try {
            writeNpcsJson(npcs, 180, 12, "empty_game:rtn_guard");
            writeRoutinesJson(rtns, "WP_PATROL_B");
            }
          catch(...) {}
          }
        } restoreGuard{npcsPath, rtnsPath};

      writeNpcsJson(npcsPath, 240, 22, "empty_game:rtn_guard");
      writeRoutinesJson(rtnsPath, "WP_ALT_A");

      std::string report;
      const bool  reloaded = session->reloadModData(report);
      if(!reloaded)
        std::fprintf(stderr, "reloadModData failed: %s\n", report.c_str());
      CHECK(reloaded);

      // Existing live NPCs keep their old shared_ptr templates/routines safely (no dangling).
      CHECK(preReload1->isSharedRecord() && preReload2->isSharedRecord());
      CHECK(&preReload1->handle() == oldTmplPtr && &preReload2->handle() == oldTmplPtr);
      CHECK(&preReload1->routineRows() == oldRtnPtr && &preReload2->routineRows() == oldRtnPtr);
      CHECK(preReload1->level() == 12);
      CHECK(preReload1->attribute(ATR_HITPOINTSMAX) == 180);
      CHECK((*oldRtnPtr)[1].wayPointName() == "WP_PATROL_B");

      // New spawns after reload get fresh shared templates and routine tables.
      Npc* postReload1 = world.addNpc(syms.guard, "WP_PATROL_A");
      Npc* postReload2 = world.addNpc(syms.guard, "WP_PATROL_A");
      CHECK(postReload1 != nullptr && postReload2 != nullptr);
      if(postReload1 != nullptr && postReload2 != nullptr) {
        CHECK(postReload1->isSharedRecord() && postReload2->isSharedRecord());
        CHECK(postReload1->isSharedRoutines() && postReload2->isSharedRoutines());
        CHECK(&postReload1->handle() == &postReload2->handle());
        CHECK(&postReload1->handle() != oldTmplPtr);
        CHECK(&postReload1->routineRows() == &postReload2->routineRows());
        CHECK(&postReload1->routineRows() != oldRtnPtr);
        CHECK(postReload1->level() == 22);
        CHECK(postReload1->attribute(ATR_HITPOINTSMAX) == 240);
        CHECK(postReload1->routineRows().size() == 2u);
        CHECK(postReload1->routineRows()[1].wayPointName() == "WP_ALT_A");
        }
      }
  }
  }

// ============================================================================
// 5. ScopedAllocCounter Footprint Proof (1,000 Shared vs 1,000 Detached NPCs)
// ============================================================================

void testFootprintProof1000Npcs(Gothic& gothic) {
  std::printf("[CoW 5] ScopedAllocCounter 1,000 shared vs 1,000 detached NPC footprint proof...\n");
  constexpr size_t kNpcsPerMode = 1000;

  auto measureSpawn = [&](bool detachAndCloneRoutines, uint64_t& outCount, uint64_t& outBytes) {
    auto session = makeSession(gothic);
    auto& world  = *session->world();
    const Symbols syms = resolveSymbols(world.rules());
    CHECK(syms.guard != size_t(-1) && syms.citizen != size_t(-1));

    // Warm templates & World routine tables once per archetype before measuring 1,000 spawns.
    CHECK(world.addNpc(syms.guard, "WP_PATROL_A") != nullptr);
    CHECK(world.addNpc(syms.citizen, "WP_CITIZEN_A") != nullptr);

    const ScriptFn patrolFn  = world.rules().findFunction("empty_game:zs_patrol");
    const ScriptFn citizenFn = world.rules().findFunction("empty_game:zs_citizen_work");
    CHECK(patrolFn.isValid() && citizenFn.isValid());

    ScopedAllocCounter alloc(outCount, outBytes);
    for(size_t i = 0; i < kNpcsPerMode; ++i) {
      const bool   isGuard = (i & 1u) == 0u;
      const size_t sym     = isGuard ? syms.guard : syms.citizen;
      const float  dx      = static_cast<float>(i % 40) * 30.f;
      const float  dz      = static_cast<float>(i / 40) * 30.f;
      Npc* n = world.addNpc(sym, Tempest::Vec3{dx, 20.f, dz});
      if(n == nullptr)
        continue;
      if(detachAndCloneRoutines) {
        (void)n->mutableHandle();
        n->clearRoutine();
        if(isGuard) {
          n->addRoutine(gtime(0, 0), gtime(12, 0), static_cast<uint32_t>(patrolFn.ptr), "WP_PATROL_A");
          n->addRoutine(gtime(12, 0), gtime(24, 0), static_cast<uint32_t>(patrolFn.ptr), "WP_PATROL_B");
          } else {
          n->addRoutine(gtime(0, 0), gtime(10, 0), static_cast<uint32_t>(citizenFn.ptr), "WP_CITIZEN_A");
          n->addRoutine(gtime(10, 0), gtime(24, 0), static_cast<uint32_t>(citizenFn.ptr), "WP_CITIZEN_B");
          }
        }
      }
    };

  uint64_t sharedAllocs   = 0, sharedBytes   = 0;
  uint64_t detachedAllocs = 0, detachedBytes = 0;
  measureSpawn(false, sharedAllocs, sharedBytes);
  measureSpawn(true, detachedAllocs, detachedBytes);

  std::printf("BENCH npc_cow_1000: shared_allocs=%llu shared_bytes=%llu | detached_allocs=%llu detached_bytes=%llu",
              static_cast<unsigned long long>(sharedAllocs),
              static_cast<unsigned long long>(sharedBytes),
              static_cast<unsigned long long>(detachedAllocs),
              static_cast<unsigned long long>(detachedBytes));
  if constexpr(kCanCountAllocs) {
    const uint64_t savedBytes  = detachedBytes > sharedBytes ? (detachedBytes - sharedBytes) : 0u;
    const uint64_t savedAllocs = detachedAllocs > sharedAllocs ? (detachedAllocs - sharedAllocs) : 0u;
    std::printf(" | saved_bytes=%llu (%.1f KB) saved_allocs=%llu\n",
                static_cast<unsigned long long>(savedBytes),
                static_cast<double>(savedBytes) / 1024.0,
                static_cast<unsigned long long>(savedAllocs));
    CHECK(savedBytes >= 850ull * 1024ull);
    CHECK(savedAllocs >= 2000ull);
    } else {
    std::printf(" | ASan build (allocation counter skipped)\n");
    }
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard = TempDirGuard::create();

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-npc-instance-cow-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(static_cast<int>(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testTemplateSharingAndNonDetachingHotPaths(gothic);
    testStoryGraphSlotAndDialogChoices(gothic);
    testCowIsolationTransformAndRoutines(gothic);
    testSaveLoadResetTAAndSyncPatchCaches(gothic, tmpGuard.path);
    testFootprintProof1000Npcs(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-npc-instance-cow-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-npc-instance-cow-contract: ALL PASSED\n");
  return 0;
  }
