// Two rules of the per-NPC code and one of the world behind the menu, checked without Gothic II files, GPU or window:
//  1. What a state means is known by its id (game/aistatetraits.h), for the engine's own tables and for story programs.
//  2. The NPC tick and the pose update never search by name and never read the environment (utils/hotpath.h).
//     Both happened in December 2026 and cost half of the tick and half of the pose time on the market of Khorinis.
//  3. A world that is only looked at has no zones, and nobody in it loses health.

#include "commandline.h"
#include "game/aistatetraits.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_combat_fsm.h"
#include "modkit/rpg_story_programs.h"
#include "resources.h"
#include "utils/hotpath.h"
#include "world/collisionzone.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#else
#include <unistd.h>
extern char** environ;
#endif

// Every getenv of the program lands here. A setting may be read once inside the hot path, on its first use;
// the second read of the same name there is reported like any other slow lookup.
static void noteGetenv(const char* name) noexcept {
  if(!HotPath::active())
    return;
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

// The same small world as a game and as the world behind the menu (GameSession::Scenery): there a zone never notices its
// character and nothing takes its health.
void testScenery(const Gothic& gothic) {
  for(const bool scenery : {false, true}) {
    GameSession::Scenery scene;
    scene.character = std::string(gothic.defaultPlayer());
    auto session = scenery ? std::make_unique<GameSession>("meadow.zen", scene)
                           : std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    World* world = session->world();
    Npc*   hero  = world != nullptr ? world->player() : nullptr;
    CHECK(hero != nullptr && world->isScenery() == scenery);
    if(hero == nullptr)
      return;
    int           entered = 0;
    CollisionZone zone(*world, hero->position(), Tempest::Vec3{500.f, 500.f, 500.f});
    zone.setCallback([&](Npc&) { ++entered; });
    for(int i = 0; i < 60; ++i)
      scenery ? session->tickScenery(16) : session->tick(16);
    CHECK((entered == 0) == scenery);
    const int health = hero->attribute(ATR_HITPOINTS);
    CHECK(health > 1);
    hero->changeAttribute(ATR_HITPOINTS, -1, false);
    CHECK(hero->attribute(ATR_HITPOINTS) == (scenery ? health : health - 1));
    }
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
    session.reset();
    testScenery(*app.gothic);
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
