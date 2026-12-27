// Two rules of the per-NPC code, checked without Gothic II files, GPU or window:
//  1. What a state means is known by its id (game/aistatetraits.h), for the engine's own tables and for story programs.
//  2. The NPC tick and the pose update never search by name and never read the environment (utils/hotpath.h).
//     Both happened in December 2026 and cost half of the tick and half of the pose time on the market of Khorinis.

#include "commandline.h"
#include "game/aistatetraits.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_combat_fsm.h"
#include "modkit/rpg_perceptions.h"
#include "modkit/rpg_routines.h"
#include "modkit/rpg_story_programs.h"
#include "resources.h"
#include "sound/soundfx.h"
#include "utils/hotpath.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <malloc.h>
#include <windows.h>
#include <process.h>
#else
#include <unistd.h>
extern char** environ;
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_HOT_PATH_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_HOT_PATH_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_HOT_PATH_HAS_ASAN 1
#endif
#if !defined(GOTHIC_HOT_PATH_HAS_ASAN)
#  define GOTHIC_HOT_PATH_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_HOT_PATH_HAS_ASAN == 0);

#if !GOTHIC_HOT_PATH_HAS_ASAN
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

#if !GOTHIC_HOT_PATH_HAS_ASAN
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

// Every getenv of the program lands here. A setting may be read once inside the hot path, on its first use;
// the second read of the same name there is reported like any other slow lookup.
static std::atomic<uint64_t> g_hotGetenvCalls{0};

static void noteGetenv(const char* name) noexcept {
  if(!HotPath::active())
    return;
  g_hotGetenvCalls.fetch_add(1, std::memory_order_relaxed);
  static std::mutex sync;
  static char       seen[512][96] = {};
  std::lock_guard<std::mutex> guard(sync);
  for(auto& slot : seen) {
    if(slot[0] == '\0') {
      std::strncpy(slot, name, sizeof(slot) - 1);
      return;
      }
    if(std::strncmp(slot, name, sizeof(slot) - 1) == 0)
      break;
    }
  HotPath::slow("getenv");
  }

#if defined(_WIN32)
static char* __cdecl watchedGetenv(const char* name) {
  noteGetenv(name);
  using Fn = char*(__cdecl*)(const char*);
  static const Fn real = reinterpret_cast<Fn>(reinterpret_cast<void*>(
      GetProcAddress(GetModuleHandleA("ucrtbase.dll"), "getenv")));
  return real != nullptr ? real(name) : nullptr;
  }
extern "C" char*(__cdecl* __imp_getenv)(const char*) = watchedGetenv;
#else
extern "C" char* getenv(const char* name) noexcept {
  noteGetenv(name);
  const size_t len = std::strlen(name);
  for(char** e = environ; e != nullptr && *e != nullptr; ++e)
    if(std::strncmp(*e, name, len) == 0 && (*e)[len] == '=')
      return *e + len + 1;
  return nullptr;
  }
#endif

namespace {

namespace fs = std::filesystem;

int failures = 0;

void expect(bool ok, const char* text, int line) {
  if(ok)
    return;
  ++failures;
  std::fprintf(stderr, "FAIL line %d: %s\n", line, text);
  }
#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

struct TempDirGuard final {
  fs::path path;
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  };

uint64_t currentPid() noexcept {
#if defined(_WIN32)
  return uint64_t(_getpid());
#else
  return uint64_t(getpid());
#endif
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

void writeSyntheticWav16(const fs::path& path, uint32_t frames = 4800u, uint32_t sampleRate = 48000u) {
  const uint32_t dataSize = frames * 2u;
  const uint32_t riffSize = 36u + dataSize;
  const uint32_t byteRate = sampleRate * 2u;
  std::vector<uint8_t> buf;
  buf.reserve(44u + dataSize);
  auto putBytes = [&](const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    buf.insert(buf.end(), b, b + n);
    };
  auto put16 = [&](uint16_t v) {
    buf.push_back(uint8_t(v & 0xFFu));
    buf.push_back(uint8_t((v >> 8) & 0xFFu));
    };
  auto put32 = [&](uint32_t v) {
    buf.push_back(uint8_t(v & 0xFFu));
    buf.push_back(uint8_t((v >> 8) & 0xFFu));
    buf.push_back(uint8_t((v >> 16) & 0xFFu));
    buf.push_back(uint8_t((v >> 24) & 0xFFu));
    };
  putBytes("RIFF", 4);
  put32(riffSize);
  putBytes("WAVEfmt ", 8);
  put32(16u);
  put16(1u);
  put16(1u);
  put32(sampleRate);
  put32(byteRate);
  put16(2u);
  put16(16u);
  putBytes("data", 4);
  put32(dataSize);
  for(uint32_t i = 0; i < frames; ++i) {
    const int16_t s = static_cast<int16_t>((i * 19u) & 0x1FFFu);
    put16(static_cast<uint16_t>(s));
    }
  fs::create_directories(path.parent_path());
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  if(!f || !f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size())))
    throw std::runtime_error("failed to write synthetic WAV: " + path.string());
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

  const fs::path soundDir = outDir / "content" / "sounds";
  writeSyntheticWav16(soundDir / "LONG_HOT_PATH_SOUND_CACHE_OVER_SSO.WAV");
  writeSyntheticWav16(soundDir / "LONG_HOT_PATH_SFX_FALLBACK_OVER_SSO.WAV");
  }

struct StandaloneApp final {
  TempDirGuard              tmpGuard;
  std::unique_ptr<CommandLine> cmd;
  std::unique_ptr<Resources>   resources;
  std::unique_ptr<Gothic>      gothic;

  StandaloneApp(const char* argv0, const fs::path& repoRoot, const std::string& suffix) {
    tmpGuard.path = fs::temp_directory_path() /
                    ("gothic_hot_path_" + suffix + "_" + std::to_string(currentPid()));
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      argv0,
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };
    cmd = std::make_unique<CommandLine>(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd->isStandaloneGame());
    CHECK(cmd->rootPath().empty());

    resources = std::make_unique<Resources>();
    gothic    = std::make_unique<Gothic>();
    gothic->setupGlobalScripts();
    CHECK(gothic->isStandaloneGame());
    }
  };

// Story programs give states their own ids; the loaded game has them for every stock state.
constexpr uint32_t StoryStateId = 700000u;

void loadStoryStates(modkit::ModGameRules& rules) {
  NativeBaseCatalog::Selection catalog;
  catalog.directorFirstId = 900000u;
  uint32_t id = StoryStateId;
  for(const auto& row : AiStateTraits::stock()) {
    NativeBaseCatalog::State state;
    state.id   = id;
    state.name = std::string(row.name);
    catalog.states.push_back(std::move(state));
    id += 3;
    }
  rules.ensureStoryPrograms().initFromCatalog({}, std::move(catalog));
  rules.syncStockRoutineIds();
  }

void testTraitsById(modkit::ModGameRules& rules) {
  CHECK(rules.storyPrograms() != nullptr && rules.storyPrograms()->isLoaded());
  uint32_t id = StoryStateId;
  for(const auto& row : AiStateTraits::stock()) {
    CHECK(row.traits != AiStateTraits{});
    CHECK(rules.storyPrograms()->symbolName(id) == row.name);
    CHECK(rules.aiStateTraits(ScriptFn(id)) == row.traits);
    if(const ScriptFn fn = rules.findFunction(row.name); fn.isValid())
      CHECK(rules.aiStateTraits(fn) == row.traits);
    if(const ScriptFn fn = modkit::RpgCombatFsmRuntime::findFunction(row.name); fn.isValid())
      CHECK(rules.aiStateTraits(fn) == row.traits);
    id += 3;
    }
  CHECK(rules.aiStateTraits(ScriptFn()) == AiStateTraits{});
  CHECK(rules.aiStateTraits(ScriptFn(0)) == AiStateTraits{});
  CHECK(rules.aiStateTraits(ScriptFn(id + 100)) == AiStateTraits{});
  CHECK(AiStateTraits::named("ZS_DEAD_LOOP") == AiStateTraits{});
  }

bool readTestSetting() {
  return std::getenv("OPENGOTHIC_HOT_PATH_TEST")!=nullptr;
  }

void testGuard(modkit::ModGameRules& rules) {
  HotPath::resetCount();
  (void)rules.symbolName(StoryStateId);
  readTestSetting();
  CHECK(HotPath::slowCount() == 0);
  {
    HotPath::Scope hot;
    (void)rules.aiStateTraits(ScriptFn(StoryStateId));
    CHECK(HotPath::slowCount() == 0);
    {
      HotPath::Event event;
      (void)rules.symbolName(StoryStateId);
      CHECK(HotPath::slowCount() == 0);
    }
    (void)rules.storyPrograms()->symbolName(StoryStateId);
    CHECK(HotPath::slowCount() == 1);
    (void)rules.findFunction("ZS_TALK");
    CHECK(HotPath::slowCount() > 1);
    HotPath::resetCount();
    readTestSetting();
    CHECK(HotPath::slowCount() == 0);
    readTestSetting();
    CHECK(HotPath::slowCount() == 1 && HotPath::firstSlow() != nullptr &&
          std::string_view(HotPath::firstSlow()) == "getenv");
  }
  // The engine's own reads go through the same hook, and this setting is read once.
  {
    HotPath::Scope hot;
    XsomaSidecar::resetEnabled();
    (void)XsomaSidecar::enabled();
    XsomaSidecar::resetEnabled();
    (void)XsomaSidecar::enabled();
    CHECK(HotPath::slowCount() > 0);
    HotPath::resetCount();
    (void)XsomaSidecar::enabled();
    CHECK(HotPath::slowCount() == 0);
  }
  HotPath::resetCount();
  }

void testNpcFrames(GameSession& session, modkit::ModGameRules& rules) {
  auto* world = session.world();
  auto* hero  = session.player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;
  auto& cam = session.camera();
  cam.setViewport(1280, 720);
  cam.setMarvinMode(Camera::M_Free);
  cam.setPosition(Tempest::Vec3{0.f, 200.f, 0.f});
  cam.setAngles(Tempest::PointF{0.f, 0.f});

  const char* states[] = {"", "ZS_STAND_WP", "ZS_SLEEP", "ZS_MM_RTN_REST", "ZS_MM_RTN_SLEEP", "ZS_SMALLTALK",
                          "ZS_ATTACK", "ZS_FLEE", "ZS_WATCHFIGHT", "ZS_TALK", "ZS_UNCONSCIOUS", "ZS_DEAD"};
  std::vector<Npc*> npcs;
  for(size_t i = 0; i < 48; ++i) {
    const float x = 200.f + 150.f * float(i % 8), z = 150.f * float(i / 8);
    Npc* npc = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{x, 0.f, z});
    CHECK(npc != nullptr);
    if(npc == nullptr)
      return;
    npcs.push_back(npc);
    if(const std::string_view state = states[i % std::size(states)]; !state.empty()) {
      const ScriptFn fn = rules.findFunction(state);
      CHECK(fn.isValid());
      npc->startState(fn, "");
      const auto want = AiStateTraits::named(state);
      CHECK(npc->isDead() == want.has(AiStateTraits::Dead) && npc->isTalk() == want.has(AiStateTraits::Talk) &&
            npc->isAttack() == want.has(AiStateTraits::Attack) &&
            npc->isUnconscious() == want.has(AiStateTraits::Unconscious));
      }
    }

  const auto frames = [&](int n) {
    for(int i = 0; i < n; ++i) {
      session.tick(16);
      session.updateAnimation(16);
      }
    };
  frames(30);
  HotPath::resetCount();
  const uint64_t before = world->tickCount();
  frames(400);
  CHECK(world->tickCount() > before);
  if(HotPath::slowCount() != 0)
    std::fprintf(stderr, "slow lookups in 400 frames of %zu NPCs: %llu, the first one: %s\n", npcs.size(),
                 static_cast<unsigned long long>(HotPath::slowCount()), HotPath::firstSlow());
  CHECK(HotPath::slowCount() == 0);
  }

void testInvokeStateZeroAllocAndParity(GameSession& session, modkit::ModGameRules& rules) {
  auto* world = session.world();
  auto* hero  = session.player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  Npc* actor = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{700.f, 0.f, 0.f});
  CHECK(actor != nullptr);
  if(actor == nullptr)
    return;

  // Warm the AI queue ring buffer to capacity 512 (257 queued, 255 free slots) so steady-state pushes
  // inside checkZeroAlloc do not trigger AiQueue::ensureCapacity() reallocations.
  auto warmAiQueue = [&](size_t count) {
    actor->clearAiQueue();
    for(size_t i = 0; i < count; ++i)
      actor->aiPush(AiQueue::aiWait(0));
    };

  auto checkZeroAlloc = [](const char* label, auto&& fn) {
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter counter(allocs, bytes);
      fn();
    }
    if(kCanCountAllocs && allocs != 0) {
      std::fprintf(stderr, "FAIL: %s allocated %llu times (%llu bytes)\n",
                   label,
                   static_cast<unsigned long long>(allocs),
                   static_cast<unsigned long long>(bytes));
      ++failures;
      }
    };

  // 1. Routine phase lookup (direct StateEntry* in PhaseSlot) and 0-alloc steady-state ticks.
  const ScriptFn standInit = rules.routineRuntime().findStateInit("ZS_STAND_WP");
  const ScriptFn standLoop = rules.routineRuntime().findPhaseFunction("ZS_STAND_WP_LOOP");
  const ScriptFn sleepLoop = rules.routineRuntime().findPhaseFunction("ZS_SLEEP_LOOP");
  const ScriptFn roamLoop  = rules.routineRuntime().findPhaseFunction("ZS_MM_RTN_ROAM_LOOP");
  CHECK(standInit.isValid() && standLoop.isValid() && sleepLoop.isValid() && roamLoop.isValid());
  CHECK(rules.routineRuntime().findStateByPhase(standLoop) != nullptr);
  CHECK(!rules.routineRuntime().canonicalStateIdForInit(standInit).empty());

  actor->setStateTime(0);
  checkZeroAlloc("invokeState(routine loops)", [&] {
    for(int i = 0; i < 64; ++i) {
      CHECK(rules.invokeState(actor, hero, nullptr, standLoop) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, sleepLoop) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, roamLoop) == 0);
      }
    });

  // 2. Built-in RpgCombatFsmRuntime enum/switch dispatch (0 std::function copies, 0 allocs).
  const ScriptFn deadLoop    = modkit::RpgCombatFsmRuntime::findFunction("ZS_DEAD_LOOP");
  const ScriptFn talkLoop    = modkit::RpgCombatFsmRuntime::findFunction("ZS_TALK_LOOP");
  const ScriptFn uncLoop     = modkit::RpgCombatFsmRuntime::findFunction("ZS_UNCONSCIOUS_LOOP");
  const ScriptFn fleeLoop    = modkit::RpgCombatFsmRuntime::findFunction("ZS_FLEE_LOOP");
  const ScriptFn atkLoop     = modkit::RpgCombatFsmRuntime::findFunction("ZS_ATTACK_LOOP");
  const ScriptFn mmFleeLoop  = modkit::RpgCombatFsmRuntime::findFunction("ZS_MM_FLEE_LOOP");
  const ScriptFn mmHuntLoop  = modkit::RpgCombatFsmRuntime::findFunction("ZS_MM_HUNT_LOOP");
  const ScriptFn mmEatLoop   = modkit::RpgCombatFsmRuntime::findFunction("ZS_MM_EATBODY_LOOP");
  CHECK(deadLoop.isValid() && talkLoop.isValid() && uncLoop.isValid() && fleeLoop.isValid() &&
        atkLoop.isValid() && mmFleeLoop.isValid() && mmHuntLoop.isValid() && mmEatLoop.isValid());

  actor->setTarget(hero);
  actor->setStateTime(5000);
  warmAiQueue(257); // buf.size() == 512, 255 free slots (32 * 5 = 160 pushes)
  checkZeroAlloc("invokeState(builtin combat loops)", [&] {
    for(int i = 0; i < 32; ++i) {
      actor->setStateTime(5000);
      CHECK(rules.invokeState(actor, hero, nullptr, deadLoop) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, talkLoop) == 1);
      CHECK(rules.invokeState(actor, hero, nullptr, uncLoop) == 0);
      actor->setStateTime(25000);
      CHECK(rules.invokeState(actor, hero, nullptr, uncLoop) == 1);
      CHECK(rules.invokeState(actor, hero, nullptr, fleeLoop) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, atkLoop) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, mmFleeLoop) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, mmHuntLoop) == 0);
      actor->setStateTime(1000);
      CHECK(rules.invokeState(actor, hero, nullptr, mmEatLoop) == 0);
      actor->setStateTime(7000);
      CHECK(rules.invokeState(actor, hero, nullptr, mmEatLoop) == 1);
      }
    });
  actor->clearAiQueue();

  // 3. Built-in RpgPerceptionRuntime enum/switch dispatch + transparent perceptionRanges lookup.
  const ScriptFn pAssessPlayer  = modkit::RpgPerceptionRuntime::findFunction("B_ASSESSPLAYER");
  const ScriptFn pAssessEnemy   = modkit::RpgPerceptionRuntime::findFunction("B_ASSESSENEMY");
  const ScriptFn pAssessMagic   = modkit::RpgPerceptionRuntime::findFunction("B_ASSESSMAGIC");
  const ScriptFn pAssessDefeat  = modkit::RpgPerceptionRuntime::findFunction("B_ASSESSDEFEAT");
  const ScriptFn pDrawWeapon    = modkit::RpgPerceptionRuntime::findFunction("B_ASSESSDRAWWEAPON");
  const ScriptFn pFightSound    = modkit::RpgPerceptionRuntime::findFunction("B_ASSESSFIGHTSOUND");
  const ScriptFn pMmEnemy       = modkit::RpgPerceptionRuntime::findFunction("B_MM_ASSESSENEMY");
  const ScriptFn pRestartFreeze = modkit::RpgPerceptionRuntime::findFunction("B_RESTARTFREEZE");
  const ScriptFn pRestartInfl   = modkit::RpgPerceptionRuntime::findFunction("B_RESTARTINFLATE");
  const ScriptFn pRestartSuck   = modkit::RpgPerceptionRuntime::findFunction("B_RESTARTSUCKENERGY");
  const ScriptFn pRestartSwarm  = modkit::RpgPerceptionRuntime::findFunction("B_RESTARTSWARM");
  CHECK(pAssessPlayer.isValid() && pAssessEnemy.isValid() && pAssessMagic.isValid() && pAssessDefeat.isValid() &&
        pDrawWeapon.isValid() && pFightSound.isValid() && pMmEnemy.isValid() && pRestartFreeze.isValid() &&
        pRestartInfl.isValid() && pRestartSuck.isValid() && pRestartSwarm.isValid());

  actor->setStateTime(4000);
  checkZeroAlloc("invokeState(builtin perceptions)", [&] {
    for(int i = 0; i < 64; ++i) {
      CHECK(rules.invokeState(actor, hero, nullptr, pAssessPlayer) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pAssessEnemy) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pAssessMagic) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pAssessDefeat) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pDrawWeapon) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pFightSound) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pMmEnemy) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pRestartFreeze) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pRestartInfl) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pRestartSuck) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, pRestartSwarm) == 0);
      }
    });
  CHECK(actor->stateTime() == 4000u);

  modkit::RulesDef customRules;
  customRules.perceptionRanges["active_max"]  = 2750;
  customRules.perceptionRanges["assessenemy"] = 500; // < 700 cm distance so percRangeOr is exercised without triggering attack
  modkit::RpgPerceptionRuntime::applyPreset(*world, *actor, modkit::PerceptionPreset::Normal, &customRules);
  CHECK(actor->sensesRange() == 2750);
  actor->setAttitude(ATT_HOSTILE);
  actor->setTarget(nullptr);
  CHECK(rules.personAttitude(*actor, *hero) == ATT_HOSTILE);
  modkit::RpgPerceptionRuntime::Callbacks pcb;
  pcb.rules  = &customRules;
  pcb.guilds = &rules.guildTableRef();
  const modkit::RpgPerceptionRuntime::CallContext pctx{rules.symbolBridge(), 1};
  checkZeroAlloc("RpgPerceptionRuntime::dispatch(transparent perceptionRanges)", [&] {
    for(int i = 0; i < 64; ++i) {
      CHECK(modkit::RpgPerceptionRuntime::dispatch(*world, *actor, hero, nullptr,
                                                   modkit::RpgPerceptionRuntime::PerceptionFn::AssessEnemy, pcb, pctx));
      }
    });
  CHECK(actor->target() == nullptr);
  actor->setAttitude(ATT_NEUTRAL);
  actor->setTarget(hero);

  // 4. Stock storyProgramRunner ScriptFn.ptr -> {Kind, slotIndex} cache: 0 allocs & invalidation on syncStockRoutineIds.
  constexpr uint32_t kStockDeadLoop    = 800001u;
  constexpr uint32_t kStockTalkLoop    = 800002u;
  constexpr uint32_t kStockUncLoop     = 800003u;
  constexpr uint32_t kStockAtkLoop     = 800004u;
  constexpr uint32_t kStockAssessEnemy = 800005u;
  constexpr uint32_t kStockRestartInfl = 800006u;
  constexpr uint32_t kStockUnknownFn   = 800007u;

  auto loadCustomCatalog = [&](bool swapDeadAndTalk) {
    NativeBaseCatalog::Selection catalog;
    catalog.directorFirstId = 900000u;
    auto addState = [&](uint32_t id, std::string name) {
      NativeBaseCatalog::State st;
      st.id   = id;
      st.name = std::move(name);
      catalog.states.push_back(std::move(st));
      };
    addState(kStockDeadLoop, swapDeadAndTalk ? "ZS_TALK_LOOP" : "ZS_DEAD_LOOP");
    addState(kStockTalkLoop, swapDeadAndTalk ? "ZS_DEAD_LOOP" : "ZS_TALK_LOOP");
    addState(kStockUncLoop, "ZS_UNCONSCIOUS_LOOP");
    addState(kStockAtkLoop, "ZS_ATTACK_LOOP");
    addState(kStockAssessEnemy, "B_ASSESSENEMY");
    addState(kStockRestartInfl, "B_RESTARTINFLATE");
    addState(kStockUnknownFn, "B_UNKNOWN_STOCK_FN");
    rules.ensureStoryPrograms().initFromCatalog({}, std::move(catalog));
    rules.syncStockRoutineIds();
    };

  loadCustomCatalog(false);
  // Warm each stock ID once to populate stockDispatchCache.
  actor->setStateTime(5000);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockDeadLoop)) == 0);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockTalkLoop)) == 1);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockUncLoop)) == 0);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockAtkLoop)) == 0);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockAssessEnemy)) == 0);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockRestartInfl)) == 0);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockUnknownFn)) == 0);

  warmAiQueue(65); // buf.size() == 128, 63 free slots (20 * 2 = 40 pushes)
  checkZeroAlloc("invokeState(cached stock combat & perception IDs)", [&] {
    for(int i = 0; i < 20; ++i) {
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockDeadLoop)) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockTalkLoop)) == 1);
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockUncLoop)) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockAtkLoop)) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockAssessEnemy)) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockRestartInfl)) == 0);
      CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockUnknownFn)) == 0);
      }
    });
  actor->clearAiQueue();

  // Reloading catalog with swapped IDs must invalidate stockDispatchCache.
  loadCustomCatalog(true);
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockDeadLoop)) == 1); // now ZS_TALK_LOOP
  CHECK(rules.invokeState(actor, hero, nullptr, ScriptFn(kStockTalkLoop)) == 0); // now ZS_DEAD_LOOP
  }

void testSoundCacheHotPathAndZeroAlloc(Gothic& gothic) {
  // #2715: SoundFx::selectSample(), Gothic::prepareSoundFx/loadSoundFx/loadSoundWavFx/emitGlobalSoundWav,
  // and SoundFx::Cache::load must perform 0 getenv calls and 0 heap allocations on cache hits.
  constexpr std::string_view kLongWav = "LONG_HOT_PATH_SOUND_CACHE_OVER_SSO.WAV";
  constexpr std::string_view kLongSfx = "LONG_HOT_PATH_SFX_FALLBACK_OVER_SSO";

  SoundFx* fx  = gothic.loadSoundFx(kLongSfx);
  SoundFx* wav = gothic.loadSoundWavFx(kLongWav);
  CHECK(fx != nullptr && wav != nullptr);
  if(fx == nullptr || wav == nullptr)
    return;
  CHECK(fx->selectSample().sound != nullptr);
  CHECK(wav->selectSample().sound != nullptr);

  SoundFx::Cache localCache;
  const auto     cachedBuf = localCache.load(kLongWav);
  CHECK(cachedBuf != nullptr);

  // Non-null-terminated string_view slices verify true transparent lookup without std::string temporaries.
  const std::string paddedWav = std::string("xx") + std::string(kLongWav) + "yy";
  const std::string paddedSfx = std::string("xx") + std::string(kLongSfx) + "yy";
  const std::string_view wavSlice(paddedWav.data() + 2, kLongWav.size());
  const std::string_view sfxSlice(paddedSfx.data() + 2, kLongSfx.size());

  HotPath::resetCount();
  g_hotGetenvCalls.store(0, std::memory_order_relaxed);
  {
    HotPath::Scope hot;
    uint64_t       allocs = 0, bytes = 0;
    {
      ScopedAllocCounter counter(allocs, bytes);
      for(int i = 0; i < 32; ++i) {
        CHECK(gothic.prepareSoundFx(sfxSlice));
        CHECK(gothic.loadSoundFx(sfxSlice) == fx);
        CHECK(gothic.loadSoundWavFx(wavSlice) == wav);
        const auto s1 = fx->selectSample();
        const auto s2 = wav->selectSample();
        CHECK(s1.sound != nullptr && s2.sound != nullptr);
        const auto b = localCache.load(wavSlice);
        CHECK(b == cachedBuf);
        }
    }
    if(kCanCountAllocs && allocs != 0) {
      std::fprintf(stderr, "FAIL: sound cache hits allocated %llu times (%llu bytes)\n",
                   static_cast<unsigned long long>(allocs),
                   static_cast<unsigned long long>(bytes));
      ++failures;
      }
    CHECK(HotPath::slowCount() == 0);
    CHECK(g_hotGetenvCalls.load(std::memory_order_relaxed) == 0);

    // emitGlobalSoundWav must also avoid per-call std::getenv("OPENGOTHIC_SOUND_LOG").
    for(int i = 0; i < 4; ++i)
      gothic.emitGlobalSoundWav(wavSlice);
    CHECK(HotPath::slowCount() == 0);
    CHECK(g_hotGetenvCalls.load(std::memory_order_relaxed) == 0);
  }
  HotPath::resetCount();
  }

} // namespace

int main() {
  try {
    StandaloneApp app("gothic-hot-path-contract", fs::path(MODKIT_REPO_ROOT), "main");
    auto  owned = app.gothic->createStandaloneRules();
    auto* rules = dynamic_cast<modkit::ModGameRules*>(owned.get());
    if(rules == nullptr)
      throw std::runtime_error("standalone rules are not ModGameRules");
    loadStoryStates(*rules);
    auto session = std::make_unique<GameSession>("meadow.zen", std::move(owned));
    testTraitsById(*rules);
    testGuard(*rules);
    testNpcFrames(*session, *rules);
    testInvokeStateZeroAllocAndParity(*session, *rules);
    testSoundCacheHotPathAndZeroAlloc(*app.gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failures;
    }
  if(failures != 0) {
    std::fprintf(stderr, "gothic-hot-path-contract: %d failure(s)\n", failures);
    return 1;
    }
  std::printf("gothic-hot-path-contract: ALL PASSED\n");
  return 0;
  }
