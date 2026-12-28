// The dead of a world are kept in a list of their own: the body sweep, the blood and the traces read it in place of
// every NPC of the world. The list must always equal a scan of npcArr. Headless, without Gothic II files.

#include "commandline.h"
#include "game/gamerules.h"
#include "game/constants.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/bloodstains.h"
#include "world/bodytraces.h"
#include "world/nearnpcspatial.h"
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
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct WorldDeadNpcsContract final {
  using NearestQueryProbe = WorldObjects::NearestQueryProbe;

  static const std::vector<Npc*>& dead(const World& w) { return w.wobj().deadNpcs(); }
  static std::unique_ptr<Npc> takeNpc(World& w, const Npc& n) { return w.wobj().takeNpc(&n); }
  static void sortNpcs(World& w) { w.wobj().npcSortDirty = true; w.wobj().updateSimTiers(true); }
  static void sweepBodies(World& w, int64_t now) { w.sweepBodiesAt(now); }
  static void sweepBlood(World& w) { w.sweepBloodStains(); }
  static bool inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }
  static bool hasDeadNpcs(const World& w) noexcept { return w.hasDeadNpcs(); }
  static const NearNpcSpatial& nearNpcSpatial(const World& w) noexcept { return w.nearNpcSpatial(); }
  static const std::vector<Npc*>& npcNearList(const World& w) noexcept { return w.wobj().npcNearList(); }
  static void updateNpcPolicies(World& w, const Npc* pl, const Tempest::Vec3& pos) {
    w.wobj().updateNpcPolicies(pl, pos);
    }
  static void setNearestQueryProbe(World& w, NearestQueryProbe* p) noexcept {
    w.wobj().nearestQueryProbe = p;
    }
  static Npc* updateNearestBody(Npc& n) { return n.updateNearestBody(); }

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

Npc* baselineNearestBody(const World& world, const Npc& self, uint64_t* visitsOut = nullptr) {
  if(self.processPolicy() != NpcProcessPolicy::AiNormal)
    return nullptr;
  Npc*        ret          = nullptr;
  float       dist         = std::numeric_limits<float>::max();
  const float senseRange   = float(self.sensesRange());
  const float senseRangeSq = senseRange * senseRange;
  const auto  selfPos      = self.position();
  for(Npc* ptr : C::npcNearList(world)) {
    if(visitsOut != nullptr)
      ++(*visitsOut);
    Npc&        n    = *ptr;
    const auto  nPos = n.position();
    const float dx   = selfPos.x - nPos.x;
    const float dz   = selfPos.z - nPos.z;
    if(dx * dx + dz * dz > senseRangeSq)
      continue;
    const float d = self.qDistTo(n);
    if(d < dist && n.isDead() && self.canSenseNpc(n, true) != SensesBit::SENSE_NONE) {
      ret  = &n;
      dist = d;
      }
    }
  return ret;
  }

struct DeadNearestProbeGuard final {
  World&               world;
  C::NearestQueryProbe probe{};

  explicit DeadNearestProbeGuard(World& w) noexcept : world(w) {
    C::setNearestQueryProbe(world, &probe);
    }
  ~DeadNearestProbeGuard() noexcept {
    C::setNearestQueryProbe(world, nullptr);
    }
  DeadNearestProbeGuard(const DeadNearestProbeGuard&)            = delete;
  DeadNearestProbeGuard& operator=(const DeadNearestProbeGuard&) = delete;
  };

// Issue #2706: Npc::updateNearestBody bit-identical parity, dead-count & local-density pruning,
// living unconscious exclusion, AiFar dead-body isolation, lifecycle transitions & paired speedup.
void testNearestBodyParityAndScaling(Gothic& gothic) {
  auto  session = makeSession(gothic);
  auto& world   = *session->world();
  auto& hero    = *session->player();
  hero.setPosition(Tempest::Vec3{0.f, 50.f, 0.f});
  hero.updateTransform();

  // Spawn 529 AiNormal NPCs on a 23x23 grid (150 cm spacing, -1650..+1650 => max radius 2333 < 3000)
  // plus 12 AiFar NPCs outside 3000 cm.
  constexpr size_t kSide  = 23;
  constexpr size_t kNearN = kSide * kSide;
  std::vector<Npc*> nearNpcs;
  nearNpcs.reserve(kNearN);
  for(size_t i = 0; i < kNearN; ++i) {
    const float gx = float(i % kSide) * 150.f - 1650.f;
    const float gz = float(i / kSide) * 150.f - 1650.f;
    Npc* n = world.addNpc(hero.instanceSymbol(), Tempest::Vec3{gx, 50.f, gz});
    CHECK(n != nullptr);
    if(n != nullptr)
      nearNpcs.push_back(n);
    }

  std::vector<Npc*> farNpcs;
  for(size_t i = 0; i < 12; ++i) {
    const float angle = (float(i) / 12.f) * 6.2831853f;
    Npc* n = world.addNpc(hero.instanceSymbol(),
                          Tempest::Vec3{3150.f * std::cos(angle), 50.f, 3150.f * std::sin(angle)});
    CHECK(n != nullptr);
    if(n != nullptr)
      farNpcs.push_back(n);
    }

  session->tick(16);
  C::updateNpcPolicies(world, &hero, hero.position());
  CHECK(C::npcNearList(world).size() == kNearN + 1u);

  for(size_t i = 0; i < nearNpcs.size(); ++i) {
    nearNpcs[i]->setSensesRange((i % 3u) == 0u ? 450 : ((i % 3u) == 1u ? 900 : 1800));
    if((i % 7u) == 0u)
      nearNpcs[i]->mutableHandle().guild = int32_t(GIL_WOLF);
    }

  // 1. 0 dead NPCs in world: hasDeadNpcs() == false, 0 candidate visits, 0 spatial builds.
  {
    CHECK(!C::hasDeadNpcs(world));
    DeadNearestProbeGuard pg(world);
    for(Npc* n : nearNpcs) {
      CHECK(C::updateNearestBody(*n) == nullptr);
      CHECK(baselineNearestBody(world, *n) == nullptr);
      }
    CHECK(pg.probe.bodyCalls == nearNpcs.size());
    CHECK(pg.probe.bodyCandidateVisits == 0);
    CHECK(pg.probe.bodyNpcDerefs == 0);
    CHECK(pg.probe.spatialBuilds == 0);
  }

  // 2. Living unconscious NPCs (ZS_Unconscious) + AiFar dead NPCs only: still 0 dead in npcNear.
  const ScriptFn fnUnconscious = world.rules().findFunction("ZS_Unconscious");
  CHECK(fnUnconscious.isValid());
  for(size_t idx : {size_t(10), size_t(120), size_t(340), size_t(500)}) {
    CHECK(nearNpcs[idx]->startState(fnUnconscious, ""));
    CHECK(nearNpcs[idx]->isUnconscious() && !nearNpcs[idx]->isDead());
    }
  for(size_t i = 0; i < 4u; ++i)
    kill(*farNpcs[i]);
  CHECK(C::hasDeadNpcs(world));
  CHECK(C::listMatches(world));
  {
    (void)C::nearNpcSpatial(world); // warm spatial
    CHECK(C::nearNpcSpatial(world).deadEntries.empty());
    DeadNearestProbeGuard pg(world);
    for(Npc* n : nearNpcs) {
      Npc* act = C::updateNearestBody(*n);
      Npc* exp = baselineNearestBody(world, *n);
      CHECK(act == exp && act == nullptr);
      }
    CHECK(pg.probe.bodyCandidateVisits == 0);
    CHECK(pg.probe.bodyNpcDerefs == 0);
  }

  auto checkAllBodyParity = [&]() {
    for(Npc* n : nearNpcs) {
      if(n->processPolicy() != NpcProcessPolicy::AiNormal) {
        CHECK(C::updateNearestBody(*n) == nullptr);
        continue;
        }
      CHECK(C::updateNearestBody(*n) == baselineNearestBody(world, *n));
      }
    for(Npc* f : farNpcs) {
      if(f->processPolicy() != NpcProcessPolicy::AiNormal)
        CHECK(C::updateNearestBody(*f) == nullptr);
      else
        CHECK(C::updateNearestBody(*f) == baselineNearestBody(world, *f));
      }
    };

  // 3. Few (4) dead bodies in npcNear (via kill & startDead) -> bit-identical parity & visits <= 4 * calls.
  kill(*nearNpcs[15]);
  kill(*nearNpcs[180]);
  startDead(world, *nearNpcs[320]);
  kill(*nearNpcs[470]);
  CHECK(C::listMatches(world));
  {
    (void)C::nearNpcSpatial(world);
    CHECK(C::nearNpcSpatial(world).deadEntries.size() == 4u);
    DeadNearestProbeGuard pg(world);
    checkAllBodyParity();
    CHECK(pg.probe.bodyCandidateVisits <= pg.probe.bodyCalls * 4u);
  }

  // 4. Lifecycle transitions: rise (clearState), takeNpc, removeNpc, resetPositionToTA.
  nearNpcs[180]->clearState(true);
  CHECK(!nearNpcs[180]->isDead());
  CHECK(C::listMatches(world));
  checkAllBodyParity();

  {
    auto taken = C::takeNpc(world, *nearNpcs[320]);
    CHECK(taken != nullptr && taken->isDead());
    nearNpcs.erase(nearNpcs.begin() + 320);
    CHECK(C::listMatches(world));
    checkAllBodyParity();
    taken->clearState(true);
  }

  world.removeNpc(*nearNpcs[469]); // was 470 before erase(320)
  nearNpcs.erase(nearNpcs.begin() + 469);
  CHECK(C::listMatches(world));
  checkAllBodyParity();

  world.resetPositionToTA();
  C::updateNpcPolicies(world, &hero, hero.position());
  CHECK(C::listMatches(world));
  checkAllBodyParity();

  // 5. Many (64) dead bodies in npcNear (> DeadLinearLimit = 32) -> spatial grid pruning & paired speedup.
  for(size_t i = 0; i < nearNpcs.size(); ++i) {
    const float gx = float(i % kSide) * 150.f - 1650.f;
    const float gz = float(i / kSide) * 150.f - 1650.f;
    nearNpcs[i]->setPosition(Tempest::Vec3{gx, 50.f, gz});
    nearNpcs[i]->updateTransform();
    }
  for(size_t i = 0; i < farNpcs.size(); ++i) {
    const float angle = (float(i) / float(farNpcs.size())) * 6.2831853f;
    farNpcs[i]->setPosition(Tempest::Vec3{3150.f * std::cos(angle), 50.f, 3150.f * std::sin(angle)});
    farNpcs[i]->updateTransform();
    }
  C::updateNpcPolicies(world, &hero, hero.position());
  for(Npc* f : farNpcs)
    CHECK(f->processPolicy() != NpcProcessPolicy::AiNormal);

  size_t deadInNear = 0;
  for(Npc* n : nearNpcs)
    if(n->isDead())
      ++deadInNear;
  for(size_t i = 0; i < nearNpcs.size() && deadInNear < 64u; i += 7u) {
    if(!nearNpcs[i]->isDead()) {
      kill(*nearNpcs[i]);
      ++deadInNear;
      }
    }
  CHECK(deadInNear >= 64u);
  CHECK(C::listMatches(world));

  for(Npc* n : nearNpcs)
    n->setSensesRange(450);
  (void)C::nearNpcSpatial(world);
  {
    DeadNearestProbeGuard pg(world);
    checkAllBodyParity();
    // Local 450 cm query visits far fewer than all 64 dead bodies per NPC.
    CHECK(pg.probe.bodyCandidateVisits < pg.probe.bodyCalls * deadInNear);
  }

  // Paired A/B/B/A speedup telemetry on 500+ NPCs with 64 dead bodies.
  {
    constexpr size_t kWarmup = 3;
    constexpr size_t kRounds = 12;
    using Clock = std::chrono::steady_clock;
    std::vector<double> baseUs, optUs;
    baseUs.reserve(kRounds);
    optUs.reserve(kRounds);
    uint64_t  baseVisits = 0, optVisits = 0;
    uintptr_t baseHash = 0, optHash = 0;

    for(size_t r = 0; r < kWarmup + kRounds; ++r) {
      auto runBase = [&]() -> double {
        uintptr_t acc = 0;
        uint64_t  vis = 0;
        const auto t0 = Clock::now();
        for(Npc* n : nearNpcs) {
          if(!n->isDead())
            acc ^= reinterpret_cast<uintptr_t>(baselineNearestBody(world, *n, &vis));
          }
        const auto t1 = Clock::now();
        baseVisits = vis;
        baseHash   = acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runOpt = [&]() -> double {
        uintptr_t acc = 0;
        const auto t0 = Clock::now();
        for(Npc* n : nearNpcs) {
          if(!n->isDead())
            acc ^= reinterpret_cast<uintptr_t>(C::updateNearestBody(*n));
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
      DeadNearestProbeGuard pg(world);
      for(Npc* n : nearNpcs)
        if(!n->isDead())
          (void)C::updateNearestBody(*n);
      optVisits = pg.probe.bodyCandidateVisits;
    }
    std::sort(baseUs.begin(), baseUs.end());
    std::sort(optUs.begin(), optUs.end());
    const double baseMed = baseUs[baseUs.size() / 2u];
    const double optMed  = optUs[optUs.size() / 2u];
    const double speedup = optMed > 0.0 ? baseMed / optMed : 0.0;
    std::printf("BENCH nearest_body_dead_contract N=%zu dead_near=%zu base_visits=%llu opt_visits=%llu "
                "base_p50_us=%.1f opt_p50_us=%.1f speedup=%.2fx\n",
                nearNpcs.size(), deadInNear,
                static_cast<unsigned long long>(baseVisits),
                static_cast<unsigned long long>(optVisits),
                baseMed, optMed, speedup);
  }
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
    testNearestBodyParityAndScaling(gothic);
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
