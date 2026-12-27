// The dead of a world are kept in a list of their own: the body sweep, the blood and the traces read it in place of
// every NPC of the world. The list must always equal a scan of npcArr. Headless, without Gothic II files.

#include "commandline.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/bloodstains.h"
#include "world/bodytraces.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct WorldDeadNpcsContract final {
  static const std::vector<Npc*>& dead(const World& w) { return w.wobj().deadNpcs(); }
  static std::unique_ptr<Npc> takeNpc(World& w, const Npc& n) { return w.wobj().takeNpc(&n); }
  static void sortNpcs(World& w) { w.wobj().npcSortDirty = true; w.wobj().updateSimTiers(true); }
  static void sweepBodies(World& w, int64_t now) { w.sweepBodiesAt(now); }
  static void sweepBlood(World& w) { w.sweepBloodStains(); }
  static bool inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }

  // The scans the list replaced.
  static std::vector<Npc*> scanDead(World& w) {
    std::vector<Npc*> ret;
    for(size_t i = 0; i < w.wobj().npcCount(); ++i)
      if(w.wobj().npc(i).isDead())
        ret.push_back(&w.wobj().npc(i));
    return ret;
    }
  static bool scanBody(World& w, uint32_t id) {
    for(size_t i = 0; i < w.wobj().npcCount(); ++i)
      if(id != 0 && w.wobj().npc(i).bodyTrace().id == id && w.wobj().npc(i).isDead())
        return true;
    return false;
    }

  static bool listMatches(World& w) {
    const auto& dead = w.wobj().deadNpcs();
    for(size_t i = 0; i < dead.size(); ++i)
      if(dead[i]->deadNpcIdx != i)
        return false;
    return dead == scanDead(w);
    }
  };

namespace {

using C = WorldDeadNpcsContract;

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

std::unique_ptr<GameSession> makeSession(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  if(session->world() == nullptr || session->player() == nullptr)
    throw std::runtime_error("no world or no hero");
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});
  return session;
  }

std::vector<Npc*> addNpcs(World& world, Npc& hero, size_t count, float distance) {
  std::vector<Npc*> ret;
  for(size_t i = 0; i < count; ++i) {
    Npc* n = world.addNpc(hero.instanceSymbol(), hero.position() + Tempest::Vec3{distance + float(i % 32) * 40.f, 0.f, float(i / 32) * 40.f});
    if(n == nullptr)
      throw std::runtime_error("addNpc failed");
    ret.push_back(n);
    }
  return ret;
  }

void kill(Npc& npc) {
  npc.changeAttribute(ATR_HITPOINTS, -npc.attribute(ATR_HITPOINTS), false);
  CHECK(npc.isDead());
  }

// A death of a script: the state alone, past Npc::onNoHealth.
void startDead(World& world, Npc& npc) {
  CHECK(npc.startState(world.rules().findFunction("ZS_Dead"), ""));
  CHECK(npc.isDead());
  CHECK(npc.bodyTrace().id == 0);
  }

bool bodiesMatch(World& world, uint32_t lastId) {
  for(uint32_t id = 0; id <= lastId; ++id)
    if(world.bodyInWorld(id) != C::scanBody(world, id))
      return false;
  return true;
  }

void testListFollowsNpcs(Gothic& gothic) {
  auto  session = makeSession(gothic);
  auto& world   = *session->world();
  auto& hero    = *session->player();
  auto  npcs    = addNpcs(world, hero, 24, 200.f);
  CHECK(C::dead(world).empty());

  // Deaths out of order come back in the order of the world.
  for(size_t i : {size_t(17), size_t(3), size_t(9), size_t(21), size_t(0)}) {
    kill(*npcs[i]);
    CHECK(C::listMatches(world));
    }
  startDead(world, *npcs[12]);
  CHECK(C::listMatches(world));
  CHECK(C::dead(world).size() == 6);
  CHECK(bodiesMatch(world, 8));

  // One that rises leaves the list and keeps its record; it is no body of the world any more.
  const uint32_t risen = npcs[9]->bodyTrace().id;
  CHECK(risen != 0 && world.bodyInWorld(risen));
  npcs[9]->clearState(true);
  CHECK(!npcs[9]->isDead());
  CHECK(C::listMatches(world));
  CHECK(!world.bodyInWorld(risen) && !world.bodyTraceInWorld(risen));

  // Taken out of the world and removed.
  const uint32_t takenId = npcs[3]->bodyTrace().id;
  auto taken = C::takeNpc(world, *npcs[3]);
  CHECK(taken != nullptr && taken->isDead());
  CHECK(C::listMatches(world));
  CHECK(!world.bodyInWorld(takenId));
  taken->clearState(true); // no list knows it now
  CHECK(C::listMatches(world));
  taken.reset();
  world.removeNpc(*npcs[21]);
  CHECK(C::listMatches(world));
  world.removeNpc(*npcs[5]); // a living one
  CHECK(C::listMatches(world));

  // A full sort of the world keeps the list in step with it.
  C::sortNpcs(world);
  CHECK(C::listMatches(world));
  kill(*npcs[1]);
  C::sortNpcs(world);
  CHECK(C::listMatches(world));

  // The day's reset keeps the dead where they lie.
  world.resetPositionToTA();
  CHECK(C::listMatches(world));
  CHECK(bodiesMatch(world, 8));

  // The hero is in the list like everyone else.
  kill(hero);
  CHECK(C::listMatches(world));
  CHECK(std::ranges::count(C::dead(world), &hero) == 1);
  }

void testSweeps(Gothic& gothic) {
  auto  session = makeSession(gothic);
  auto& world   = *session->world();
  auto& hero    = *session->player();
  auto  nearby    = addNpcs(world, hero, 4, 200.f);
  auto  distant     = addNpcs(world, hero, 6, 4000.f);

  // Scripted deaths get their records at the sweep, numbered in the order of the world.
  for(size_t i : {size_t(4), size_t(0), size_t(2)})
    startDead(world, *distant[i]);
  kill(*nearby[1]);
  C::sweepBodies(world, world.gameMinute());
  CHECK(distant[0]->bodyTrace().id != 0);
  CHECK(distant[0]->bodyTrace().id < distant[2]->bodyTrace().id && distant[2]->bodyTrace().id < distant[4]->bodyTrace().id);
  CHECK(distant[1]->bodyTrace().id == 0);
  CHECK(C::listMatches(world));

  // Traces name the bodies in the order of the world.
  std::vector<std::string> want, got;
  for(const Npc* n : C::scanDead(world))
    if(n->isHuman())
      want.push_back(world.bodyTraceId(*n));
  for(const auto& t : world.physicsTraces())
    if(t.kind == "body")
      got.push_back(t.id);
  CHECK(!want.empty());
  CHECK(want == got);

  // A pool stays with its body; another one without a body goes.
  const uint32_t body = nearby[1]->bodyTrace().id;
  BloodStains::Stain pool;
  pool.kind   = BloodStains::Kind::Pool;
  pool.pos    = nearby[1]->position();
  pool.bodyId = body;
  CHECK(world.addBloodStain(pool) != 0);
  pool.bodyId = 1000;
  CHECK(world.addBloodStain(pool) != 0);
  C::sweepBlood(world);
  CHECK(world.bloodStains().size() == 1 && world.bloodStains().front().bodyId == body);

  // Three days later the bodies the hero cannot see go, unless the rule keeps them. distant[4] stays a story person.
  for(size_t i : {size_t(0), size_t(2)})
    distant[i]->mutableHandle().type = NpcType(100); // none of GameRules::storyNpcTypes()
  distant[2]->setPosition(distant[2]->position() - Tempest::Vec3{0.f, 1500.f, 0.f}); // under the ground, out of sight
  distant[2]->updateTransform();
  session->setTime(gtime(int32_t(session->time().day()) + 4, 12, 0));
  const uint32_t before = world.npcCount();
  C::sweepBodies(world, world.gameMinute());
  CHECK(!C::inNpcArr(*distant[2]));
  CHECK(C::inNpcArr(*distant[0]) && C::inNpcArr(*distant[4]) && C::inNpcArr(*nearby[1]));
  CHECK(world.npcCount() == before - 1);
  CHECK(C::listMatches(world));
  CHECK(C::dead(world).size() == 3);
  }

void testSaveAndLoad(Gothic& gothic) {
  auto  session = makeSession(gothic);
  auto& world   = *session->world();
  auto  npcs    = addNpcs(world, *session->player(), 12, 200.f);
  for(size_t i : {size_t(8), size_t(2), size_t(5)})
    kill(*npcs[i]);
  std::vector<uint32_t> ids;
  for(const Npc* n : C::dead(world))
    ids.push_back(n->bodyTrace().id);

  std::vector<uint8_t> bytes;
  Tempest::Pixmap      thumb;
  {
    Tempest::MemWriter writer(bytes);
    Serialize          fout(writer);
    session->save(fout, "Dead NPCs", thumb);
  }
  session.reset(); // a world with dead in its list is torn down here

  Tempest::MemReader reader(bytes);
  Serialize          fin(reader);
  GameSession        loaded(fin, gothic.createStandaloneRules());
  CHECK(loaded.world() != nullptr);
  if(loaded.world() == nullptr)
    return;
  CHECK(C::listMatches(*loaded.world()));
  std::vector<uint32_t> back;
  for(const Npc* n : C::dead(*loaded.world()))
    back.push_back(n->bodyTrace().id);
  CHECK(back == ids);
  }

void bench(Gothic& gothic, size_t count) {
  auto  session = makeSession(gothic);
  auto& world   = *session->world();
  auto  npcs    = addNpcs(world, *session->player(), count, 200.f);
  for(size_t i = 0; i < 16; ++i)
    kill(*npcs[count - 1 - i]);
  const uint32_t id = npcs[count - 1]->bodyTrace().id;
  auto time = [&](auto&& f) {
    size_t hits = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for(int i = 0; i < 200; ++i)
      hits += f(id) ? 1 : 0;
    const auto t1 = std::chrono::steady_clock::now();
    CHECK(hits == 200);
    return std::chrono::duration<double, std::micro>(t1 - t0).count() / 200.0;
    };
  const double before = time([&](uint32_t v) { return C::scanBody(world, v); });
  const double after  = time([&](uint32_t v) { return world.bodyInWorld(v); });
  std::printf("BENCH body_in_world npcs=%zu dead=16 scan_us=%.3f list_us=%.3f\n", count, before, after);
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_dead_npcs_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-dead-npcs-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    Resources   resources;
    Gothic      gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testListFollowsNpcs(gothic);
    testSweeps(gothic);
    testSaveAndLoad(gothic);
    for(size_t n : {size_t(1000), size_t(10000)})
      bench(gothic, n);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-dead-npcs-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-dead-npcs-contract: ALL PASSED\n");
  return 0;
  }
