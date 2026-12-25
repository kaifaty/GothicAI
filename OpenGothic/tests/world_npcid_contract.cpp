// Headless contract test, caller audit verification, equivalence test, and
// small/1k/10k benchmarks for WorldObjects::npcId(const Npc*) and SaveNpcIndex
// (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "world/aiqueue.h"
#include "world/animationlod.h"
#include "world/objects/npc.h"
#include "world/statuseffects.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/ODevice>
#include <Tempest/Pixmap>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

struct WorldNpcIdContract final {
  using NpcIdProbe        = WorldObjects::NpcIdProbe;
  using SaveNpcIndex      = WorldObjects::SaveNpcIndex;
  using SaveNpcIndexScope = WorldObjects::SaveNpcIndexScope;

  static WorldObjects& wobj(World& w) noexcept { return w.wobj; }
  static void setClock(WorldObjects& wo, uint64_t clock) { wo.simTickClock=clock; }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj; }

  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept {
    return wo.npcArr;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcInvalid(const WorldObjects& wo) noexcept {
    return wo.npcInvalid;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcRemoved(const WorldObjects& wo) noexcept {
    return wo.npcRemoved;
    }

  static void setNpcIdProbe(const WorldObjects& wo, NpcIdProbe* probe) noexcept {
    wo.npcIdProbe = probe;
    }

  static const SaveNpcIndex* activeSaveNpcIndex(const WorldObjects& wo) noexcept {
    return wo.activeSaveNpcIndex;
    }

  static bool saveNpcIndexBypass(const WorldObjects& wo) noexcept {
    return wo.saveNpcIndexBypass;
    }
  static void setSaveNpcIndexBypass(const WorldObjects& wo, bool bypass) noexcept {
    wo.saveNpcIndexBypass = bypass;
    }

  static std::unique_ptr<Npc> takeNpc(WorldObjects& wo, const Npc* ptr) {
    return wo.takeNpc(ptr);
    }

  static void updateSimTiersBeforeTick(WorldObjects& wo) {
    wo.updateSimTiers(true);
    }

  static void setNpcSortDirty(WorldObjects& wo, bool dirty) noexcept {
    wo.npcSortDirty = dirty;
    }

  static bool inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }

  static void setTarget(Npc& n, Npc* t) { n.setTarget(t); }
  static Npc* currentTarget(const Npc& n) noexcept { return n.currentTarget; }
  static void setCurrentTargetDirect(Npc& n, Npc* t) noexcept { n.currentTarget = t; }

  static void setCurrentOther(Npc& n, Npc* t) noexcept { n.currentOther = t; }
  static Npc* currentOther(const Npc& n) noexcept { return n.currentOther; }

  static void setCurrentVictim(Npc& n, Npc* t) noexcept { n.currentVictim = t; }
  static Npc* currentVictim(const Npc& n) noexcept { return n.currentVictim; }

  static void setCurrentLookAtNpc(Npc& n, Npc* t) noexcept { n.currentLookAtNpc = t; }
  static Npc* currentLookAtNpc(const Npc& n) noexcept { return n.currentLookAtNpc; }

  static void setNearestEnemy(Npc& n, Npc* t) noexcept { n.nearestEnemy = t; }
  static Npc* nearestEnemy(const Npc& n) noexcept { return n.nearestEnemy; }

  static void setGoToNpc(Npc& n, Npc* t, Npc::GoToHint hint = Npc::GT_Way) noexcept {
    n.go2.set(t, hint);
    }
  static Npc* goToNpc(const Npc& n) noexcept { return n.go2.npc; }

  static AiQueue::AiAction popAiAction(Npc& n) { return n.aiQueue.pop(); }

  static bool makeAnimLodView(const WorldObjects& wo, AnimationLod::View& out) {
    return wo.makeAnimationLodView(out);
    }

  static bool npcValidSetDirty(const WorldObjects& wo) noexcept { return wo.npcValidSet.dirty; }
  static size_t npcValidSetSlots(const WorldObjects& wo) noexcept { return wo.npcValidSet.slots.size(); }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Npc* baselineValidateNpc(const WorldObjects& wo, Npc* def) noexcept {
    if(def == nullptr)
      return nullptr;
    for(const auto& i : wo.npcArr)
      if(i.get() == def)
        return def;
    return nullptr;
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

struct TempDirGuard final {
  fs::path path;
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  };

struct NpcIdProbeGuard final {
  const WorldObjects&            wobj;
  WorldNpcIdContract::NpcIdProbe probe;

  explicit NpcIdProbeGuard(const WorldObjects& wo) : wobj(wo) {
    WorldNpcIdContract::setNpcIdProbe(wobj, &probe);
    }
  ~NpcIdProbeGuard() {
    WorldNpcIdContract::setNpcIdProbe(wobj, nullptr);
    }
  NpcIdProbeGuard(const NpcIdProbeGuard&)            = delete;
  NpcIdProbeGuard& operator=(const NpcIdProbeGuard&) = delete;
  };

struct SaveNpcIndexBypassGuard final {
  const WorldObjects& wobj;
  bool                prev = false;

  SaveNpcIndexBypassGuard(const WorldObjects& wo, bool bypass) noexcept
    : wobj(wo), prev(WorldNpcIdContract::saveNpcIndexBypass(wo)) {
    WorldNpcIdContract::setSaveNpcIndexBypass(wobj, bypass);
    }
  ~SaveNpcIndexBypassGuard() noexcept {
    WorldNpcIdContract::setSaveNpcIndexBypass(wobj, prev);
    }
  SaveNpcIndexBypassGuard(const SaveNpcIndexBypassGuard&)            = delete;
  SaveNpcIndexBypassGuard& operator=(const SaveNpcIndexBypassGuard&) = delete;
  };

// Fails ODevice::write() once SaveNpcIndex has been built (or after failAfterBytes)
// so SaveArchive::closeEntry() throws std::runtime_error cleanly in C++ without
// unwinding exceptions through miniz C frames or leaking compressor state.
class ThrowingODevice final : public Tempest::ODevice {
  public:
    ThrowingODevice(const WorldNpcIdContract::NpcIdProbe& p, size_t failAfter) noexcept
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
    const WorldNpcIdContract::NpcIdProbe& probe;
    size_t                                bytesWritten   = 0;
    size_t                                failAfterBytes = 0;
    bool                                  triggered      = false;
  };

struct TargetExpectation final {
  uint32_t         slot     = uint32_t(-1);
  modkit::EntityId entityId = {};
  uint32_t         symbol   = uint32_t(-1);
  };

TargetExpectation recordExpectation(const World& world, const Npc* target) {
  TargetExpectation exp;
  if(target == nullptr)
    return exp;
  exp.slot     = world.npcId(target);
  exp.entityId = target->entityId();
  exp.symbol   = target->instanceSymbol();
  return exp;
  }

void checkRestoredTarget(const World& world, const Npc* ptr, const TargetExpectation& exp) {
  CHECK(ptr != nullptr);
  if(ptr == nullptr)
    return;
  CHECK(world.npcId(ptr) == exp.slot);
  CHECK(ptr->entityId() == exp.entityId);
  CHECK(ptr->instanceSymbol() == exp.symbol);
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

Tempest::Vec3 findFarOutsidePosition(WorldObjects& wobj, Npc& probeNpc, const Tempest::Vec3& camOrigin) {
  const Tempest::Vec3 savedPos = probeNpc.position();
  AnimationLod::View  view;
  CHECK(WorldNpcIdContract::makeAnimLodView(wobj, view));

  const Tempest::Vec3 candidates[] = {
    camOrigin + Tempest::Vec3{-20000.f, -200.f, -20000.f},
    camOrigin + Tempest::Vec3{ 20000.f, -200.f,  20000.f},
    camOrigin + Tempest::Vec3{-20000.f, -200.f,  20000.f},
    camOrigin + Tempest::Vec3{ 20000.f, -200.f, -20000.f},
    };
  Tempest::Vec3 chosen = candidates[0];
  bool          found  = false;
  for(const auto& cand : candidates) {
    probeNpc.setPosition(cand);
    probeNpc.updateTransform();
    if(!view.visible(probeNpc) && !view.nearCamera(probeNpc)) {
      chosen = cand;
      found  = true;
      break;
      }
    }
  probeNpc.setPosition(savedPos);
  probeNpc.updateTransform();
  CHECK(found);
  return chosen;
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
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

TimingStats summarizeTimingsMs(std::vector<double>& samplesMs) {
  std::vector<double> us;
  us.reserve(samplesMs.size());
  for(double ms : samplesMs)
    us.push_back(ms * 1000.0);
  return summarizeTimingsUs(us);
  }

void assertNpcArrParity(const World& world) {
  const auto& wobj = WorldNpcIdContract::wobj(world);
  const auto& arr  = WorldNpcIdContract::npcArr(wobj);
  CHECK(world.npcCount() == uint32_t(arr.size()));
  for(size_t i = 0; i < arr.size(); ++i) {
    const Npc* ptr = arr[i].get();
    CHECK(ptr != nullptr);
    if(ptr == nullptr)
      continue;
    CHECK(WorldNpcIdContract::inNpcArr(*ptr));
    CHECK(world.npcId(ptr) == uint32_t(i));
    }
  }

std::unique_ptr<GameSession> createPopulatedSession(Gothic& gothic, size_t targetTotalNpcs,
                                                    Tempest::Vec3& outCamOrigin, Tempest::Vec3& outFarPos) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return session;

  auto& wobj = WorldNpcIdContract::wobj(*world);
  outCamOrigin = Tempest::Vec3{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, outCamOrigin);

  Npc* probe = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  CHECK(probe != nullptr);
  if(probe == nullptr)
    return session;
  outFarPos = findFarOutsidePosition(wobj, *probe, outCamOrigin);
  probe->setPosition(outFarPos);
  probe->updateTransform();
  probe->setProcessPolicy(NpcProcessPolicy::AiFar2);

  while(wobj.npcCount() < targetTotalNpcs) {
    const size_t idx = wobj.npcCount();
    const float  dx  = float(idx % 16) * 10.f;
    const float  dz  = float((idx / 16) % 16) * 10.f;
    Npc*         n   = world->addNpc(hero->instanceSymbol(), outFarPos + Tempest::Vec3{dx, 0.f, dz});
    if(n == nullptr) {
      CHECK(n != nullptr);
      return session;
      }
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }

  CHECK(wobj.npcCount() == targetTotalNpcs);
  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  return session;
  }

void testBaselineSanity(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcIdContract::wobj(*world);
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);

  CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
  CHECK(world->npcId(nullptr) == uint32_t(-1));
  CHECK(WorldNpcIdContract::takeNpc(wobj, nullptr) == nullptr);

  constexpr size_t kSpawned = 32;
  std::vector<Npc*> added;
  added.reserve(kSpawned);
  for(size_t i = 0; i < kSpawned; ++i) {
    Npc* n = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{150.f + float(i) * 15.f, 0.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      added.push_back(n);
    }
  CHECK(added.size() == kSpawned);
  assertNpcArrParity(*world);

  // Invalid spawnpoint goes to npcInvalid, not npcArr.
  Npc* invNpc = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_NPCID_TEST");
  CHECK(invNpc != nullptr);
  if(invNpc != nullptr) {
    CHECK(!WorldNpcIdContract::inNpcArr(*invNpc));
    CHECK(world->npcId(invNpc) == uint32_t(-1));
    CHECK(WorldNpcIdContract::takeNpc(wobj, invNpc) == nullptr);
    const auto& invArr = WorldNpcIdContract::npcInvalid(wobj);
    const bool  inInv  = std::any_of(invArr.begin(), invArr.end(),
                                     [invNpc](const std::unique_ptr<Npc>& p) { return p.get() == invNpc; });
    CHECK(inInv);
    }

  // Foreign-world NPC returns sentinel -1.
  {
    auto otherSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    if(otherSession->player() != nullptr) {
      CHECK(world->npcId(otherSession->player()) == uint32_t(-1));
      CHECK(WorldNpcIdContract::takeNpc(wobj, otherSession->player()) == nullptr);
      }
  }

  // takeNpc from middle shifts tail indices and returns sentinel -1 for detached pointer.
  {
    const auto&  arr        = WorldNpcIdContract::npcArr(wobj);
    const size_t beforeSize = arr.size();
    const size_t midIdx     = beforeSize / 2;
    const Npc*   midPtr     = arr[midIdx].get();
    const Npc*   nextPtr    = (midIdx + 1 < beforeSize) ? arr[midIdx + 1].get() : nullptr;

    auto taken = WorldNpcIdContract::takeNpc(wobj, midPtr);
    CHECK(taken != nullptr);
    if(taken != nullptr) {
      CHECK(!WorldNpcIdContract::inNpcArr(*taken));
      CHECK(world->npcId(taken.get()) == uint32_t(-1));
      CHECK(WorldNpcIdContract::takeNpc(wobj, taken.get()) == nullptr);
      taken.reset();
      }
    CHECK(arr.size() == beforeSize - 1);
    if(nextPtr != nullptr)
      CHECK(world->npcId(nextPtr) == uint32_t(midIdx));
    assertNpcArrParity(*world);
  }

  // removeNpc from middle moves NPC to npcRemoved and shifts tail indices.
  {
    const auto&  arr        = WorldNpcIdContract::npcArr(wobj);
    const size_t beforeSize = arr.size();
    const size_t midIdx     = beforeSize / 2;
    Npc*         midPtr     = arr[midIdx].get();
    const Npc*   nextPtr    = (midIdx + 1 < beforeSize) ? arr[midIdx + 1].get() : nullptr;

    world->removeNpc(*midPtr);
    CHECK(!WorldNpcIdContract::inNpcArr(*midPtr));
    CHECK(world->npcId(midPtr) == uint32_t(-1));
    CHECK(WorldNpcIdContract::takeNpc(wobj, midPtr) == nullptr);
    const auto& remArr = WorldNpcIdContract::npcRemoved(wobj);
    const bool  inRem  = std::any_of(remArr.begin(), remArr.end(),
                                     [midPtr](const std::unique_ptr<Npc>& p) { return p.get() == midPtr; });
    CHECK(inRem);
    CHECK(arr.size() == beforeSize - 1);
    if(nextPtr != nullptr)
      CHECK(world->npcId(nextPtr) == uint32_t(midIdx));
    assertNpcArrParity(*world);
  }

  // updateSimTiers(true) sort preserves exact npcId parity.
  {
    const auto& arr = WorldNpcIdContract::npcArr(wobj);
    hero->handle().id = -1000000;
    for(size_t i = 0; i < arr.size(); ++i) {
      if(!arr[i]->isPlayer())
        arr[i]->handle().id = int32_t(10000 - int32_t(i));
      }
    WorldNpcIdContract::setNpcSortDirty(wobj, true);
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    for(size_t i = 1; i < arr.size(); ++i)
      CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);
    assertNpcArrParity(*world);
  }

  // Save/load parity with active Npc* references (N <= SmallSaveThreshold uses linear scan).
  {
    const auto& arr = WorldNpcIdContract::npcArr(wobj);
    CHECK(arr.size() >= 10);
    CHECK(arr.size() <= WorldNpcIdContract::SaveNpcIndexScope::SmallSaveThreshold);
    Npc* srcA = arr[1].get();
    Npc* dstA = arr[arr.size() - 1].get();
    Npc* dstB = arr[arr.size() - 2].get();
    Npc* dstC = arr[arr.size() - 3].get();
    Npc* dstD = arr[arr.size() - 4].get();
    Npc* dstE = arr[arr.size() - 5].get();

    WorldNpcIdContract::setCurrentOther(*srcA, dstA);
    WorldNpcIdContract::setCurrentVictim(*srcA, dstB);
    WorldNpcIdContract::setCurrentLookAtNpc(*srcA, dstC);
    WorldNpcIdContract::setNearestEnemy(*srcA, dstD);
    WorldNpcIdContract::setTarget(*srcA, dstE);

    const auto actorId=srcA->entityId();
    const auto targetId=dstE->entityId();
    constexpr uint64_t cadence=1234, owed=13;
    WorldNpcIdContract::setClock(wobj,cadence);
    srcA->simTick().pending=owed;
    const uint32_t expectedA  = world->npcId(dstA);
    const uint32_t expectedB  = world->npcId(dstB);
    const uint32_t expectedC  = world->npcId(dstC);
    const uint32_t expectedD  = world->npcId(dstD);
    const uint32_t expectedE  = world->npcId(dstE);
    const uint32_t savedCount = world->npcCount();

    std::vector<uint8_t> saveBytes;
    {
      NpcIdProbeGuard    probeGuard(wobj);
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "NpcId Sanity Save", emptyThumb);
      CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
      CHECK(probeGuard.probe.calls >= 5);
      CHECK(probeGuard.probe.visited > 0);
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.indexBytes == 0);
    }
    session.reset();

    {
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
      auto*              rw       = reloaded->world();
      CHECK(rw != nullptr);
      if(rw != nullptr) {
        CHECK(rw->npcCount() == savedCount);
        assertNpcArrParity(*rw);
        const auto& rarr = WorldNpcIdContract::npcArr(WorldNpcIdContract::wobj(*rw));
        if(rarr.size() > 1) {
          const Npc& rSrc = *rarr[1];
          CHECK(rw->activeActor(actorId)==&rSrc);
          CHECK(rw->activeActor(targetId)==WorldNpcIdContract::currentTarget(rSrc));
          CHECK(rw->npcCadenceClock()==cadence && rSrc.pendingSimTick()==owed);
          CHECK(rw->npcId(WorldNpcIdContract::currentOther(rSrc)) == expectedA);
          CHECK(rw->npcId(WorldNpcIdContract::currentVictim(rSrc)) == expectedB);
          CHECK(rw->npcId(WorldNpcIdContract::currentLookAtNpc(rSrc)) == expectedC);
          CHECK(rw->npcId(WorldNpcIdContract::nearestEnemy(rSrc)) == expectedD);
          CHECK(rw->npcId(WorldNpcIdContract::currentTarget(rSrc)) == expectedE);
          }
        }
    }
  }

  // validateNpc <= 64 linear fallback, > 64 lazy hash, shrink <= 64 cleanup, and re-grow > 64 rebuild.
  {
    auto  valSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* valWorld   = valSession->world();
    auto* valHero    = valSession->player();
    CHECK(valWorld != nullptr && valHero != nullptr);
    if(valWorld != nullptr && valHero != nullptr) {
      auto&       valWobj = WorldNpcIdContract::wobj(*valWorld);
      const auto& arr     = WorldNpcIdContract::npcArr(valWobj);
      Npc*        valInv  = valWorld->addNpc(valHero->instanceSymbol(), "NONEXISTENT_WP_VALIDATE_TEST");
      CHECK(valInv != nullptr);
      CHECK(arr.size() <= 64);
      CHECK(valWobj.validateNpc(arr.front().get()) == arr.front().get());
      CHECK(valWobj.validateNpc(arr.back().get()) == arr.back().get());
      if(valInv != nullptr)
        CHECK(valWobj.validateNpc(valInv) == nullptr);
      CHECK(WorldNpcIdContract::npcValidSetSlots(valWobj) == 0);

      // Grow above threshold (64): builds ptr set on validateNpc.
      std::vector<Npc*> grown;
      while(arr.size() < 72) {
        Npc* n = valWorld->addNpc(valHero->instanceSymbol(), valHero->position() + Tempest::Vec3{300.f + float(arr.size()) * 5.f, 0.f, 100.f});
        CHECK(n != nullptr);
        if(n == nullptr)
          break;
        grown.push_back(n);
        }
      CHECK(arr.size() == 72);
      CHECK(valWobj.validateNpc(grown.back()) == grown.back());
      CHECK(!WorldNpcIdContract::npcValidSetDirty(valWobj));
      CHECK(WorldNpcIdContract::npcValidSetSlots(valWobj) > arr.size());

      // Shrink back <= 64: validateNpc clears stale slots and stays accurate.
      while(arr.size() > 48 && !grown.empty()) {
        Npc* victim = grown.back();
        grown.pop_back();
        auto taken = WorldNpcIdContract::takeNpc(valWobj, victim);
        CHECK(taken != nullptr);
        taken.reset();
        CHECK(valWobj.validateNpc(victim) == nullptr);
        }
      CHECK(arr.size() == 48);
      CHECK(valWobj.validateNpc(arr.back().get()) == arr.back().get());
      CHECK(WorldNpcIdContract::npcValidSetSlots(valWobj) == 0);

      // Re-grow > 64: validateNpc rebuilds cleanly and finds newly added NPC.
      Npc* lastRegrown = nullptr;
      while(arr.size() < 70) {
        lastRegrown = valWorld->addNpc(valHero->instanceSymbol(), valHero->position() + Tempest::Vec3{400.f + float(arr.size()) * 5.f, 0.f, 150.f});
        CHECK(lastRegrown != nullptr);
        if(lastRegrown == nullptr)
          break;
        }
      CHECK(arr.size() == 70);
      if(lastRegrown != nullptr) {
        CHECK(valWobj.validateNpc(lastRegrown) == lastRegrown);
        CHECK(!WorldNpcIdContract::npcValidSetDirty(valWobj));
        CHECK(WorldNpcIdContract::npcValidSetSlots(valWobj) > arr.size());
        }
      }
  }
  }

void runSaveAfterDeleteAndSortCase(Gothic& gothic, size_t spawnCount, bool expectIndexBuilt) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcIdContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

  for(size_t i = 0; i < spawnCount; ++i) {
    const float dx = 150.f + float(i % 16) * 15.f;
    const float dz = float(i / 16) * 15.f;
    Npc*        n  = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{dx, 0.f, dz});
    CHECK(n != nullptr);
    if(n == nullptr)
      return;
    }

  // Prepare sentinel NPCs: npcInvalid, npcRemoved, and foreign-world Npc*.
  Npc* invNpc = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_NPCID_SORT_TEST");
  CHECK(invNpc != nullptr);
  if(invNpc == nullptr)
    return;
  CHECK(!WorldNpcIdContract::inNpcArr(*invNpc));
  CHECK(world->npcId(invNpc) == uint32_t(-1));

  auto otherSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  Npc* foreignNpc   = otherSession->player();
  CHECK(foreignNpc != nullptr);
  if(foreignNpc == nullptr)
    return;
  CHECK(world->npcId(foreignNpc) == uint32_t(-1));

  const auto& arr = WorldNpcIdContract::npcArr(wobj);
  CHECK(arr.size() >= 12);

  // Delete from middle via takeNpc and removeNpc (keep removed NPC as remNpc sentinel).
  {
    const size_t midIdx = arr.size() / 2;
    auto         taken  = WorldNpcIdContract::takeNpc(wobj, arr[midIdx].get());
    CHECK(taken != nullptr);
    taken.reset();
  }
  Npc* remNpc = arr[arr.size() / 2].get();
  world->removeNpc(*remNpc);
  CHECK(!WorldNpcIdContract::inNpcArr(*remNpc));
  CHECK(world->npcId(remNpc) == uint32_t(-1));

  if(expectIndexBuilt)
    CHECK(arr.size() > WorldNpcIdContract::SaveNpcIndexScope::SmallSaveThreshold);
  else
    CHECK(arr.size() <= WorldNpcIdContract::SaveNpcIndexScope::SmallSaveThreshold);

  // Mutate handle().id and force updateSimTiers(true) to re-sort npcArr.
  hero->handle().id = -1000000;
  for(size_t i = 0; i < arr.size(); ++i) {
    if(!arr[i]->isPlayer())
      arr[i]->handle().id = int32_t(20000 - int32_t(i));
    }
  WorldNpcIdContract::setNpcSortDirty(wobj, true);
  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  for(size_t i = 1; i < arr.size(); ++i)
    CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);
  assertNpcArrParity(*world);

  // Select source NPCs in early slots and targets in late slots.
  CHECK(arr.size() >= 10);
  Npc* srcA = arr[1].get();
  Npc* srcB = arr[2].get();
  Npc* dst0 = arr[arr.size() - 1].get();
  Npc* dst1 = arr[arr.size() - 2].get();
  Npc* dst2 = arr[arr.size() - 3].get();
  Npc* dst3 = arr[arr.size() - 4].get();
  Npc* dst4 = arr[arr.size() - 5].get();
  Npc* dst5 = arr[arr.size() - 6].get();
  Npc* dst6 = arr[arr.size() - 7].get();

  const TargetExpectation exp0 = recordExpectation(*world, dst0);
  const TargetExpectation exp1 = recordExpectation(*world, dst1);
  const TargetExpectation exp2 = recordExpectation(*world, dst2);
  const TargetExpectation exp3 = recordExpectation(*world, dst3);
  const TargetExpectation exp4 = recordExpectation(*world, dst4);
  const TargetExpectation exp5 = recordExpectation(*world, dst5);
  const TargetExpectation exp6 = recordExpectation(*world, dst6);
  CHECK(exp0.slot == uint32_t(arr.size() - 1));
  CHECK(exp0.entityId.valid());
  CHECK(exp5.entityId.valid());
  CHECK(exp6.entityId.valid());

  // Wire late-slot targets and sentinels across Npc fields, go2.npc, aiQueue, and StatusEffectSystem.
  WorldNpcIdContract::setCurrentOther(*srcA, dst0);
  WorldNpcIdContract::setCurrentVictim(*srcA, dst1);
  WorldNpcIdContract::setCurrentLookAtNpc(*srcA, dst2);
  WorldNpcIdContract::setNearestEnemy(*srcA, dst3);
  WorldNpcIdContract::setTarget(*srcA, dst4);
  WorldNpcIdContract::setGoToNpc(*srcA, dst0, Npc::GT_Way);
  srcA->aiPush(AiQueue::aiGoToNpc(dst1, 150));
  srcA->aiPush(AiQueue::aiStartState(ScriptFn{}, 0, dst2, dst3, ""));
  srcA->aiPush(AiQueue::aiStartState(ScriptFn{}, 0, invNpc, remNpc, ""));

  WorldNpcIdContract::setCurrentOther(*srcB, invNpc);
  WorldNpcIdContract::setCurrentVictim(*srcB, remNpc);
  WorldNpcIdContract::setCurrentLookAtNpc(*srcB, foreignNpc);
  WorldNpcIdContract::setNearestEnemy(*srcB, nullptr);
  WorldNpcIdContract::setCurrentTargetDirect(*srcB, foreignNpc);
  WorldNpcIdContract::setGoToNpc(*srcB, invNpc, Npc::GT_Way);
  srcB->aiPush(AiQueue::aiGoToNpc(foreignNpc, 100));
  srcB->aiPush(AiQueue::aiStartState(ScriptFn{}, 0, dst5, nullptr, ""));

  World::registerElementalStatusDefs(world->statuses());
  const uint64_t nowMs = world->tickCount();
  CHECK(world->statuses().apply(dst5, "elemental.chill", nowMs, dst6, 60000u) ==
        StatusEffectSystem::ApplyResult::Applied);
  CHECK(world->statuses().apply(dst6, "elemental.wet", nowMs, foreignNpc, 60000u) ==
        StatusEffectSystem::ApplyResult::Applied);
  CHECK(world->statuses().apply(invNpc, "elemental.burn", nowMs, remNpc, 60000u) ==
        StatusEffectSystem::ApplyResult::Applied);

  assertNpcArrParity(*world);
  const uint32_t savedCount = world->npcCount();

  // Save #1: normal SaveNpcIndex path.
  std::vector<uint8_t>  indexedBytes;
  std::vector<uint32_t> indexedIds;
  {
    NpcIdProbeGuard probeGuard(wobj);
    probeGuard.probe.recordedIds = &indexedIds;
    Tempest::MemWriter writer(indexedBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "NpcId Late-Slot Indexed Save", emptyThumb);
    CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
    CHECK(!indexedIds.empty());
    if(expectIndexBuilt) {
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(probeGuard.probe.indexBytes > 0);
      CHECK(probeGuard.probe.indexCapacity > arr.size());
      } else {
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.indexBytes == 0);
      CHECK(probeGuard.probe.indexCapacity == 0);
      }
  }

  // Save #2: identical state with saveNpcIndexBypass = true (linear scan).
  std::vector<uint8_t>  linearBytes;
  std::vector<uint32_t> linearIds;
  {
    SaveNpcIndexBypassGuard bypassGuard(wobj, true);
    NpcIdProbeGuard         probeGuard(wobj);
    probeGuard.probe.recordedIds = &linearIds;
    Tempest::MemWriter      writer(linearBytes);
    Serialize               fout(writer);
    Tempest::Pixmap         emptyThumb;
    session->save(fout, "NpcId Late-Slot Linear Save", emptyThumb);
    CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(probeGuard.probe.indexBytes == 0);
  }

  CHECK(indexedIds.size() == linearIds.size());
  CHECK(indexedIds == linearIds);
  CHECK(std::find(indexedIds.begin(), indexedIds.end(), exp0.slot) != indexedIds.end());
  CHECK(std::find(indexedIds.begin(), indexedIds.end(), exp5.slot) != indexedIds.end());
  CHECK(std::find(indexedIds.begin(), indexedIds.end(), uint32_t(-1)) != indexedIds.end());

  session.reset();
  otherSession.reset();

  // Reload from SaveNpcIndex-produced bytes and verify exact identity & sentinels.
  Tempest::MemReader reader(indexedBytes);
  Serialize          fin(reader);
  auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
  auto*              rw       = reloaded->world();
  CHECK(rw != nullptr);
  if(rw == nullptr)
    return;

  auto& rwobj = WorldNpcIdContract::wobj(*rw);
  CHECK(WorldNpcIdContract::activeSaveNpcIndex(rwobj) == nullptr);
  CHECK(rw->npcCount() == savedCount);
  assertNpcArrParity(*rw);

  const auto& rarr = WorldNpcIdContract::npcArr(rwobj);
  CHECK(rarr.size() > 2);
  if(rarr.size() > 2) {
    Npc& rSrcA = *rarr[1];
    checkRestoredTarget(*rw, WorldNpcIdContract::currentOther(rSrcA), exp0);
    checkRestoredTarget(*rw, WorldNpcIdContract::currentVictim(rSrcA), exp1);
    checkRestoredTarget(*rw, WorldNpcIdContract::currentLookAtNpc(rSrcA), exp2);
    checkRestoredTarget(*rw, WorldNpcIdContract::nearestEnemy(rSrcA), exp3);
    checkRestoredTarget(*rw, WorldNpcIdContract::currentTarget(rSrcA), exp4);
    checkRestoredTarget(*rw, WorldNpcIdContract::goToNpc(rSrcA), exp0);

    CHECK(rSrcA.aiQueueSize() == 3);
    if(rSrcA.aiQueueSize() == 3) {
      const auto a0 = WorldNpcIdContract::popAiAction(rSrcA);
      CHECK(a0.act == AI_GoToNpc);
      checkRestoredTarget(*rw, a0.target, exp1);
      CHECK(a0.victim == nullptr);

      const auto a1 = WorldNpcIdContract::popAiAction(rSrcA);
      CHECK(a1.act == AI_StartState);
      checkRestoredTarget(*rw, a1.target, exp2);
      checkRestoredTarget(*rw, a1.victim, exp3);

      const auto a2 = WorldNpcIdContract::popAiAction(rSrcA);
      CHECK(a2.act == AI_StartState);
      CHECK(a2.target == nullptr);
      CHECK(a2.victim == nullptr);
      }

    Npc& rSrcB = *rarr[2];
    CHECK(WorldNpcIdContract::currentOther(rSrcB) == nullptr);
    CHECK(WorldNpcIdContract::currentVictim(rSrcB) == nullptr);
    CHECK(WorldNpcIdContract::currentLookAtNpc(rSrcB) == nullptr);
    CHECK(WorldNpcIdContract::nearestEnemy(rSrcB) == nullptr);
    CHECK(WorldNpcIdContract::currentTarget(rSrcB) == nullptr);
    CHECK(WorldNpcIdContract::goToNpc(rSrcB) == nullptr);

    CHECK(rSrcB.aiQueueSize() == 2);
    if(rSrcB.aiQueueSize() == 2) {
      const auto b0 = WorldNpcIdContract::popAiAction(rSrcB);
      CHECK(b0.act == AI_GoToNpc);
      CHECK(b0.target == nullptr);
      CHECK(b0.victim == nullptr);

      const auto b1 = WorldNpcIdContract::popAiAction(rSrcB);
      CHECK(b1.act == AI_StartState);
      checkRestoredTarget(*rw, b1.target, exp5);
      CHECK(b1.victim == nullptr);
      }
    }

  const auto restoredStatuses = rw->statuses().snapshot(rw->tickCount());
  CHECK(restoredStatuses.size() == 2);
  bool foundChill = false;
  bool foundWet   = false;
  for(const auto& rec : restoredStatuses) {
    if(rec.statusId == "elemental.chill") {
      foundChill = true;
      checkRestoredTarget(*rw, rec.target, exp5);
      checkRestoredTarget(*rw, rec.source, exp6);
      } else if(rec.statusId == "elemental.wet") {
      foundWet = true;
      checkRestoredTarget(*rw, rec.target, exp6);
      CHECK(rec.source == nullptr);
      }
    }
  CHECK(foundChill);
  CHECK(foundWet);
  }

void testSaveAfterDeleteAndSortLateSlot(Gothic& gothic) {
  runSaveAfterDeleteAndSortCase(gothic, 128, true);
  runSaveAfterDeleteAndSortCase(gothic, 32, false);
  }

void testIndexLifecycleAndZeroOverhead(Gothic& gothic) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, 256, camOrigin, farPos);
  auto*         world   = session->world();
  auto*         hero    = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcIdContract::wobj(*world);
  CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);

  // 1. Peaceful save (N = 256, 0 non-null Npc* refs): 0 builds, 0 bytes, 0 visited.
  std::vector<uint8_t> peacefulBytes;
  {
    NpcIdProbeGuard    probeGuard(wobj);
    Tempest::MemWriter writer(peacefulBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "NpcId Peaceful Lifecycle", emptyThumb);
    CHECK(probeGuard.probe.calls > 0);
    CHECK(probeGuard.probe.visited == 0);
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(probeGuard.probe.indexBuildNs == 0);
    CHECK(probeGuard.probe.indexBytes == 0);
    CHECK(probeGuard.probe.indexCapacity == 0);
    CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
  }

  // 2. Tick overhead: 0 npcId calls, 0 index builds, 0 index bytes.
  {
    NpcIdProbeGuard probeGuard(wobj);
    for(int i = 0; i < 4; ++i)
      session->tick(16);
    CHECK(probeGuard.probe.calls == 0);
    CHECK(probeGuard.probe.visited == 0);
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(probeGuard.probe.indexBytes == 0);
    CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
  }

  // 3. Load overhead: 0 npcId calls, 0 index builds, 0 index bytes.
  {
    Tempest::Vec3 probeCamOrigin;
    Tempest::Vec3 probeFarPos;
    auto          probeSession = createPopulatedSession(gothic, 4, probeCamOrigin, probeFarPos);
    auto*         pw           = probeSession->world();
    CHECK(pw != nullptr);
    if(pw != nullptr) {
      auto&              pwo = WorldNpcIdContract::wobj(*pw);
      Tempest::MemReader reader(peacefulBytes);
      Serialize          fin(reader);
      const auto         hdr = SaveGameHeader::load(fin, nullptr);
      CHECK(hdr.isCompatible());
      NpcIdProbeGuard probeGuard(pwo);
      pw->load(fin);
      CHECK(probeGuard.probe.calls == 0);
      CHECK(probeGuard.probe.visited == 0);
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.indexBytes == 0);
      CHECK(WorldNpcIdContract::activeSaveNpcIndex(pwo) == nullptr);
      CHECK(pw->npcCount() == world->npcCount());
      }
  }

  // 4. Exception safety during active save: SaveNpcIndexScope unwinds cleanly.
  {
    const auto& arr = WorldNpcIdContract::npcArr(wobj);
    CHECK(arr.size() >= 10);
    Npc* srcA = arr[1].get();
    Npc* dst0 = arr[arr.size() - 1].get();
    Npc* dst1 = arr[arr.size() - 2].get();
    WorldNpcIdContract::setCurrentOther(*srcA, dst0);
    WorldNpcIdContract::setCurrentVictim(*srcA, dst1);
    WorldNpcIdContract::setGoToNpc(*srcA, dst0, Npc::GT_Way);

    NpcIdProbeGuard probeGuard(wobj);
    ThrowingODevice dev(probeGuard.probe, 1024 * 1024);
    bool            caught = false;
    try {
      Serialize       fout(dev);
      Tempest::Pixmap emptyThumb;
      session->save(fout, "NpcId Exception Safety", emptyThumb);
      }
    catch(const std::runtime_error&) {
      caught = true;
      }
    CHECK(caught);
    CHECK(dev.didTrigger());
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
  }

  // 5. Consecutive saves after takeNpc + addNpc + updateSimTiers(true) sort (no stale index).
  {
    std::vector<uint8_t> firstSaveBytes;
    {
      NpcIdProbeGuard    probeGuard(wobj);
      Tempest::MemWriter writer(firstSaveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "NpcId Consecutive Save 1", emptyThumb);
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
    }

    const auto& arr = WorldNpcIdContract::npcArr(wobj);
    {
      auto taken = WorldNpcIdContract::takeNpc(wobj, arr[arr.size() / 2].get());
      CHECK(taken != nullptr);
      taken.reset();
    }
    Npc* addedNpc = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{40.f, 0.f, 40.f});
    CHECK(addedNpc != nullptr);
    if(addedNpc == nullptr)
      return;
    addedNpc->setProcessPolicy(NpcProcessPolicy::AiFar2);

    hero->handle().id = -1000000;
    for(size_t i = 0; i < arr.size(); ++i) {
      if(!arr[i]->isPlayer())
        arr[i]->handle().id = int32_t(30000 - int32_t(i));
      }
    addedNpc->handle().id = 999999; // Place newly added NPC into the final slot after sort.
    WorldNpcIdContract::setNpcSortDirty(wobj, true);
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    assertNpcArrParity(*world);
    CHECK(arr.back().get() == addedNpc);

    Npc* srcA = arr[1].get();
    Npc* dst0 = arr[arr.size() - 1].get();
    Npc* dst1 = arr[arr.size() - 2].get();
    WorldNpcIdContract::setCurrentOther(*srcA, dst0);
    WorldNpcIdContract::setCurrentVictim(*srcA, dst1);
    WorldNpcIdContract::setGoToNpc(*srcA, dst0, Npc::GT_Way);

    const TargetExpectation exp0       = recordExpectation(*world, dst0);
    const TargetExpectation exp1       = recordExpectation(*world, dst1);
    const uint32_t          savedCount = world->npcCount();

    std::vector<uint8_t> secondSaveBytes;
    {
      NpcIdProbeGuard    probeGuard(wobj);
      Tempest::MemWriter writer(secondSaveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "NpcId Consecutive Save 2", emptyThumb);
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(WorldNpcIdContract::activeSaveNpcIndex(wobj) == nullptr);
    }
    session.reset();

    Tempest::MemReader reader(secondSaveBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    auto*              rw       = reloaded->world();
    CHECK(rw != nullptr);
    if(rw != nullptr) {
      CHECK(rw->npcCount() == savedCount);
      assertNpcArrParity(*rw);
      const auto& rarr = WorldNpcIdContract::npcArr(WorldNpcIdContract::wobj(*rw));
      if(rarr.size() > 1) {
        const Npc& rSrcA = *rarr[1];
        checkRestoredTarget(*rw, WorldNpcIdContract::currentOther(rSrcA), exp0);
        checkRestoredTarget(*rw, WorldNpcIdContract::currentVictim(rSrcA), exp1);
        checkRestoredTarget(*rw, WorldNpcIdContract::goToNpc(rSrcA), exp0);
        }
      }
  }
  }

void runTickBench(Gothic& gothic, size_t targetN) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, targetN, camOrigin, farPos);
  auto*         world   = session->world();
  auto*         hero    = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto&       wobj = WorldNpcIdContract::wobj(*world);
  const auto& arr  = WorldNpcIdContract::npcArr(wobj);

  constexpr size_t kNearTarget  = 16;
  constexpr size_t kWarmupTicks = 5;
  constexpr size_t kBenchTicks  = 60;

  std::vector<Npc*> nearNpcs;
  nearNpcs.reserve(kNearTarget);
  for(size_t i = 0; i < arr.size() && nearNpcs.size() < kNearTarget; ++i) {
    Npc* n = arr[i].get();
    if(n->isPlayer())
      continue;
    nearNpcs.push_back(n);
    }

  auto measureTickMode = [&](const char* label, size_t nearCount) {
    for(size_t r = 0; r < kWarmupTicks; ++r)
      session->tick(16);

    std::vector<double> totalMs;
    std::vector<double> npcIdUs;
    totalMs.reserve(kBenchTicks);
    npcIdUs.reserve(kBenchTicks);
    uint64_t totalCalls   = 0;
    uint64_t totalVisited = 0;

    for(size_t r = 0; r < kBenchTicks; ++r) {
      NpcIdProbeGuard probeGuard(wobj);
      const auto      t0 = Clock::now();
      session->tick(16);
      const auto      t1 = Clock::now();
      totalMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      npcIdUs.push_back(static_cast<double>(probeGuard.probe.elapsedNs) * 0.001);
      totalCalls   += probeGuard.probe.calls;
      totalVisited += probeGuard.probe.visited;
      }

    const TimingStats totalStats = summarizeTimingsMs(totalMs);
    const TimingStats idStats    = summarizeTimingsUs(npcIdUs);
    const size_t      farCount   = (arr.size() > nearCount) ? (arr.size() - nearCount) : 0;
    std::printf("BENCH %s N=%zu near=%zu far=%zu rounds=%zu "
                "tick_calls=%llu tick_visited=%llu "
                "tick_npcid_us_median=%.3f tick_npcid_us_p95=%.3f tick_npcid_total_ms=%.3f "
                "tick_total_ms_median=%.3f tick_total_ms_p95=%.3f tick_total_ms=%.3f\n",
                label, arr.size(), nearCount, farCount, kBenchTicks,
                static_cast<unsigned long long>(totalCalls),
                static_cast<unsigned long long>(totalVisited),
                idStats.medianUs, idStats.p95Us, idStats.totalMs,
                totalStats.medianUs * 0.001, totalStats.p95Us * 0.001, totalStats.totalMs);
    };

  // (a1) Mixed near-hero (16 near) + rest AiFar2.
  for(size_t i = 0; i < nearNpcs.size(); ++i) {
    const float dx = 150.f + float(i % 4) * 50.f;
    const float dz = float(i / 4) * 50.f;
    nearNpcs[i]->setPosition(hero->position() + Tempest::Vec3{dx, 0.f, dz});
    nearNpcs[i]->updateTransform();
    nearNpcs[i]->setProcessPolicy(NpcProcessPolicy::AiNormal);
    }
  measureTickMode("tick_mixed", nearNpcs.size());

  // (a2) All non-player NPCs AiFar2.
  for(size_t i = 0; i < nearNpcs.size(); ++i) {
    const float dx = float(i % 16) * 10.f;
    const float dz = float(i / 16) * 10.f;
    nearNpcs[i]->setPosition(farPos + Tempest::Vec3{dx, 0.f, dz});
    nearNpcs[i]->updateTransform();
    nearNpcs[i]->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }
  measureTickMode("tick_all_far", 0);
  std::fflush(stdout);
  }

void populateActiveRefs(WorldObjects& wobj, size_t activeK) {
  const auto&  arr      = WorldNpcIdContract::npcArr(wobj);
  const size_t n        = arr.size();
  const size_t count    = std::min(activeK, n);
  const size_t tailBase = n / 2;
  const size_t tailSpan = std::max<size_t>(1, n - tailBase);

  auto pickTarget = [&](size_t srcIdx, size_t salt) -> Npc* {
    size_t tIdx = tailBase + ((srcIdx * 7 + salt * 13) % tailSpan);
    if(tIdx == srcIdx && n > 1)
      tIdx = (tIdx + 1) % n;
    return arr[tIdx].get();
    };

  for(size_t i = 0; i < count; ++i) {
    Npc* src = arr[i].get();
    Npc* t0  = pickTarget(i, 1);
    Npc* t1  = pickTarget(i, 2);
    Npc* t2  = pickTarget(i, 3);
    Npc* t3  = pickTarget(i, 4);
    Npc* t4  = pickTarget(i, 5);
    WorldNpcIdContract::setCurrentOther(*src, t0);
    WorldNpcIdContract::setCurrentVictim(*src, t1);
    WorldNpcIdContract::setCurrentLookAtNpc(*src, t2);
    WorldNpcIdContract::setNearestEnemy(*src, t3);
    WorldNpcIdContract::setTarget(*src, t4);
    }
  if(count > 0)
    CHECK(WorldNpcIdContract::currentTarget(*arr[0]) != nullptr);
  }

void runSaveLoadBench(Gothic& gothic, size_t targetN, bool includePartial) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, targetN, camOrigin, farPos);
  auto*         world   = session->world();
  if(world == nullptr)
    return;

  auto&        wobj     = WorldNpcIdContract::wobj(*world);
  const size_t totalN   = wobj.npcCount();
  const size_t warmup   = (targetN <= 1000) ? 2 : 1;
  const size_t rounds   = (targetN <= 1000) ? 10 : 3;
  const size_t b2Rounds = (targetN <= 1000) ? 10 : 3;

  std::vector<uint8_t> saveBytes;
  saveBytes.reserve(totalN * 1024);

  // Separate session used purely to probe World::load() with NpcIdProbe attached.
  Tempest::Vec3 probeCamOrigin;
  Tempest::Vec3 probeFarPos;
  auto          probeSession = createPopulatedSession(gothic, 4, probeCamOrigin, probeFarPos);

  auto measureSaveLoad = [&](const char* label, size_t activeK, size_t numRounds) {
    Tempest::Pixmap emptyThumb;

    for(size_t w = 0; w < warmup; ++w) {
      saveBytes.clear();
      {
        Tempest::MemWriter writer(saveBytes);
        Serialize          fout(writer);
        session->save(fout, "NpcId Bench Warmup", emptyThumb);
      }
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
      CHECK(reloaded->world() != nullptr);
      }

    // Probed pass (recordedIds == nullptr).
    std::vector<double> saveTotalMs;
    std::vector<double> saveNpcIdMs;
    std::vector<double> loadTotalMs;
    std::vector<double> indexBuildUs;
    saveTotalMs.reserve(numRounds);
    saveNpcIdMs.reserve(numRounds);
    loadTotalMs.reserve(numRounds);
    indexBuildUs.reserve(numRounds);
    uint64_t saveCalls     = 0;
    uint64_t saveVisited   = 0;
    uint64_t indexBuilds   = 0;
    uint64_t indexBytes    = 0;
    uint64_t indexCapacity = 0;

    for(size_t r = 0; r < numRounds; ++r) {
      saveBytes.clear();
      {
        NpcIdProbeGuard    probeGuard(wobj);
        Tempest::MemWriter writer(saveBytes);
        Serialize          fout(writer);
        const auto         t0 = Clock::now();
        session->save(fout, "NpcId Bench Save", emptyThumb);
        const auto         t1 = Clock::now();
        saveTotalMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        saveNpcIdMs.push_back(static_cast<double>(probeGuard.probe.elapsedNs) * 1e-6);
        indexBuildUs.push_back(static_cast<double>(probeGuard.probe.indexBuildNs) * 0.001);
        saveCalls     += probeGuard.probe.calls;
        saveVisited   += probeGuard.probe.visited;
        indexBuilds   += probeGuard.probe.indexBuilds;
        indexBytes     = std::max(indexBytes, probeGuard.probe.indexBytes);
        indexCapacity  = std::max(indexCapacity, probeGuard.probe.indexCapacity);
      }

      {
        Tempest::MemReader reader(saveBytes);
        Serialize          fin(reader);
        const auto         t0       = Clock::now();
        auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
        const auto         t1       = Clock::now();
        loadTotalMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        CHECK(reloaded->world() != nullptr);
        if(reloaded->world() != nullptr)
          CHECK(reloaded->world()->npcCount() == uint32_t(totalN));
      }
      }

    // Unprobed clean pass: indexed (saveNpcIndexBypass = false).
    WorldNpcIdContract::setNpcIdProbe(wobj, nullptr);
    std::vector<double> saveCleanMs;
    saveCleanMs.reserve(numRounds);
    for(size_t r = 0; r < numRounds; ++r) {
      saveBytes.clear();
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      const auto         t0 = Clock::now();
      session->save(fout, "NpcId Bench Clean Indexed", emptyThumb);
      const auto         t1 = Clock::now();
      saveCleanMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      }

    // Unprobed clean pass: linear-bypassed (saveNpcIndexBypass = true).
    std::vector<double> saveLinearCleanMs;
    saveLinearCleanMs.reserve(numRounds);
    {
      SaveNpcIndexBypassGuard bypassGuard(wobj, true);
      for(size_t r = 0; r < numRounds; ++r) {
        saveBytes.clear();
        Tempest::MemWriter writer(saveBytes);
        Serialize          fout(writer);
        const auto         t0 = Clock::now();
        session->save(fout, "NpcId Bench Clean Linear", emptyThumb);
        const auto         t1 = Clock::now();
        saveLinearCleanMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
    }

    // Probe World::load() directly with NpcIdProbe attached to measure load_calls/load_visited/load_npcid_ms.
    uint64_t loadCalls   = 0;
    uint64_t loadVisited = 0;
    double   loadNpcIdMs = 0.0;
    if(probeSession->world() != nullptr) {
      auto*              pw  = probeSession->world();
      auto&              pwo = WorldNpcIdContract::wobj(*pw);
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      const auto         hdr = SaveGameHeader::load(fin, nullptr);
      CHECK(hdr.isCompatible());
      NpcIdProbeGuard probeGuard(pwo);
      pw->load(fin);
      loadCalls   = probeGuard.probe.calls;
      loadVisited = probeGuard.probe.visited;
      loadNpcIdMs = static_cast<double>(probeGuard.probe.elapsedNs) * 1e-6;
      CHECK(pw->npcCount() == uint32_t(totalN));
      }

    const TimingStats saveTotalStats       = summarizeTimingsMs(saveTotalMs);
    const TimingStats saveCleanStats       = summarizeTimingsMs(saveCleanMs);
    const TimingStats saveLinearCleanStats = summarizeTimingsMs(saveLinearCleanMs);
    const TimingStats saveIdStats          = summarizeTimingsMs(saveNpcIdMs);
    const TimingStats buildStats           = summarizeTimingsUs(indexBuildUs);
    const TimingStats loadTotalStats       = summarizeTimingsMs(loadTotalMs);
    const double      sharePct             = (saveTotalStats.totalMs > 0.0)
                                                 ? (100.0 * saveIdStats.totalMs / saveTotalStats.totalMs)
                                                 : 0.0;

    std::printf("BENCH %s N=%zu K=%zu rounds=%zu "
                "save_calls=%llu save_visited=%llu "
                "save_npcid_ms_median=%.3f save_npcid_ms_p95=%.3f save_npcid_ms=%.3f "
                "save_total_ms_median=%.3f save_total_ms_p95=%.3f save_total_ms=%.3f "
                "save_total_clean_ms_median=%.3f save_total_clean_ms_p95=%.3f "
                "save_total_linear_clean_ms_median=%.3f save_total_linear_clean_ms_p95=%.3f "
                "save_npcid_share_pct=%.2f "
                "index_builds=%llu index_build_us_median=%.3f index_build_us_p95=%.3f "
                "index_bytes=%llu index_capacity=%llu "
                "load_calls=%llu load_visited=%llu load_npcid_ms=%.3f "
                "load_total_ms_median=%.3f load_total_ms_p95=%.3f load_total_ms=%.3f\n",
                label, totalN, activeK, numRounds,
                static_cast<unsigned long long>(saveCalls),
                static_cast<unsigned long long>(saveVisited),
                saveIdStats.medianUs * 0.001, saveIdStats.p95Us * 0.001, saveIdStats.totalMs,
                saveTotalStats.medianUs * 0.001, saveTotalStats.p95Us * 0.001, saveTotalStats.totalMs,
                saveCleanStats.medianUs * 0.001, saveCleanStats.p95Us * 0.001,
                saveLinearCleanStats.medianUs * 0.001, saveLinearCleanStats.p95Us * 0.001,
                sharePct,
                static_cast<unsigned long long>(indexBuilds),
                buildStats.medianUs, buildStats.p95Us,
                static_cast<unsigned long long>(indexBytes),
                static_cast<unsigned long long>(indexCapacity),
                static_cast<unsigned long long>(loadCalls),
                static_cast<unsigned long long>(loadVisited),
                loadNpcIdMs,
                loadTotalStats.medianUs * 0.001, loadTotalStats.p95Us * 0.001, loadTotalStats.totalMs);
    };

  // B1: Peaceful / null-pointer NPCs.
  measureSaveLoad("save_load_b1_null", 0, rounds);

  // B2a: Partial active Npc* refs (K = N / 4).
  if(includePartial) {
    const size_t kPartial = totalN / 4;
    populateActiveRefs(wobj, kPartial);
    measureSaveLoad("save_load_b2a_partial", kPartial, b2Rounds);
    }

  // B2b: Dense active Npc* refs (K = N).
  populateActiveRefs(wobj, totalN);
  measureSaveLoad("save_load_b2b_dense", totalN, b2Rounds);

  std::fflush(stdout);
  }

void runSyntheticAndMaintenanceBench(Gothic& gothic, size_t targetN) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, targetN, camOrigin, farPos);
  auto*         world   = session->world();
  auto*         hero    = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldNpcIdContract::wobj(*world);
  WorldNpcIdContract::setNpcIdProbe(wobj, nullptr);

  // Prepare one npcInvalid and one npcRemoved entry without altering npcArr size targetN.
  Npc* invNpc = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_NPCID_TEST");
  CHECK(invNpc != nullptr);
  if(invNpc != nullptr)
    CHECK(!WorldNpcIdContract::inNpcArr(*invNpc));

  Npc* tempForRemove = world->addNpc(hero->instanceSymbol(), farPos);
  CHECK(tempForRemove != nullptr);
  if(tempForRemove != nullptr) {
    world->removeNpc(*tempForRemove);
    CHECK(!WorldNpcIdContract::inNpcArr(*tempForRemove));
    }
  CHECK(wobj.npcCount() == targetN);

  const auto& arr    = WorldNpcIdContract::npcArr(wobj);
  const Npc*  tail   = arr[arr.size() - 1].get();
  const Npc*  middle = arr[arr.size() / 2].get();

  constexpr size_t kSynthWarmup = 20;
  constexpr size_t kSynthRounds = 200;
  constexpr size_t kSynthBatch  = 32;

  auto benchLookup = [&](const char* label, const Npc* ptr, uint32_t expected) {
    CHECK(world->npcId(ptr) == expected);
    uint32_t acc = 0;

    for(size_t r = 0; r < kSynthWarmup; ++r) {
      for(size_t b = 0; b < kSynthBatch; ++b)
        acc ^= world->npcId(ptr);
      }

    std::vector<double> perCallUs;
    perCallUs.reserve(kSynthRounds);
    for(size_t r = 0; r < kSynthRounds; ++r) {
      const auto t0 = Clock::now();
      for(size_t b = 0; b < kSynthBatch; ++b)
        acc ^= world->npcId(ptr);
      const auto t1 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      perCallUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kSynthBatch));
      }
    volatile uint32_t sink = acc;
    (void)sink;

    const TimingStats stats = summarizeTimingsUs(perCallUs);
    std::printf("BENCH %s N=%zu rounds=%zu batch=%zu median_us=%.4f p95_us=%.4f total_ms=%.3f\n",
                label, arr.size(), kSynthRounds, kSynthBatch,
                stats.medianUs, stats.p95Us, stats.totalMs * double(kSynthBatch));
    };

  benchLookup("synth_npcid_tail_hit", tail, uint32_t(arr.size() - 1));
  benchLookup("synth_npcid_middle_hit", middle, uint32_t(arr.size() / 2));
  benchLookup("synth_npcid_miss_invalid", invNpc, uint32_t(-1));
  benchLookup("synth_npcid_miss_removed", tempForRemove, uint32_t(-1));
  benchLookup("synth_npcid_miss_nullptr", nullptr, uint32_t(-1));

  // Maintenance ops: addNpc + takeNpc(middle) + removeNpc(middle).
  {
    const size_t maintWarmup = 5;
    const size_t maintRounds = (targetN <= 1000) ? 100 : 50;

    for(size_t w = 0; w < maintWarmup; ++w) {
      Npc* a = world->addNpc(hero->instanceSymbol(), farPos);
      CHECK(a != nullptr);
      auto t = WorldNpcIdContract::takeNpc(wobj, arr[arr.size() / 2].get());
      CHECK(t != nullptr);
      t.reset();
      Npc* e = world->addNpc(hero->instanceSymbol(), farPos);
      CHECK(e != nullptr);
      world->removeNpc(*arr[arr.size() / 2]);
      }
    CHECK(arr.size() == targetN);

    std::vector<double> addUs;
    std::vector<double> takeUs;
    std::vector<double> removeUs;
    addUs.reserve(maintRounds);
    takeUs.reserve(maintRounds);
    removeUs.reserve(maintRounds);

    for(size_t r = 0; r < maintRounds; ++r) {
      const auto a0 = Clock::now();
      Npc*       a  = world->addNpc(hero->instanceSymbol(), farPos);
      const auto a1 = Clock::now();
      CHECK(a != nullptr);
      addUs.push_back(std::chrono::duration<double, std::micro>(a1 - a0).count());

      const Npc* midTake = arr[arr.size() / 2].get();
      const auto t0      = Clock::now();
      auto       taken   = WorldNpcIdContract::takeNpc(wobj, midTake);
      const auto t1      = Clock::now();
      CHECK(taken != nullptr);
      takeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      taken.reset();

      Npc* extra = world->addNpc(hero->instanceSymbol(), farPos);
      CHECK(extra != nullptr);

      Npc*       midRem = arr[arr.size() / 2].get();
      const auto m0     = Clock::now();
      world->removeNpc(*midRem);
      const auto m1     = Clock::now();
      removeUs.push_back(std::chrono::duration<double, std::micro>(m1 - m0).count());
      }
    CHECK(arr.size() == targetN);

    const TimingStats addStats    = summarizeTimingsUs(addUs);
    const TimingStats takeStats   = summarizeTimingsUs(takeUs);
    const TimingStats removeStats = summarizeTimingsUs(removeUs);
    std::printf("BENCH maint_add_npc N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                targetN, maintRounds, addStats.medianUs, addStats.p95Us, addStats.totalMs);
    std::printf("BENCH maint_take_npc_mid N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                targetN, maintRounds, takeStats.medianUs, takeStats.p95Us, takeStats.totalMs);
    std::printf("BENCH maint_remove_npc_mid N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                targetN, maintRounds, removeStats.medianUs, removeStats.p95Us, removeStats.totalMs);
  }

  // Maintenance ops: updateSimTiers(true) sort (already sorted vs reversed handle().id).
  {
    const size_t sortWarmup = 2;
    const size_t sortRounds = (targetN <= 1000) ? 20 : 10;

    for(size_t i = 0; i < arr.size(); ++i)
      arr[i]->handle().id = int32_t(i);
    for(size_t w = 0; w < sortWarmup; ++w) {
      WorldNpcIdContract::setNpcSortDirty(wobj, true);
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      }

    std::vector<double> sortedUs;
    sortedUs.reserve(sortRounds);
    for(size_t r = 0; r < sortRounds; ++r) {
      WorldNpcIdContract::setNpcSortDirty(wobj, true);
      const auto t0 = Clock::now();
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      const auto t1 = Clock::now();
      sortedUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      }
    const TimingStats sortedStats = summarizeTimingsUs(sortedUs);
    std::printf("BENCH maint_sort_already_sorted N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                targetN, sortRounds, sortedStats.medianUs, sortedStats.p95Us, sortedStats.totalMs);

    for(size_t w = 0; w < sortWarmup; ++w) {
      for(size_t i = 0; i < arr.size(); ++i)
        arr[i]->handle().id = int32_t(arr.size() - i);
      WorldNpcIdContract::setNpcSortDirty(wobj, true);
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      }

    std::vector<double> reversedUs;
    reversedUs.reserve(sortRounds);
    for(size_t r = 0; r < sortRounds; ++r) {
      for(size_t i = 0; i < arr.size(); ++i)
        arr[i]->handle().id = int32_t(arr.size() - i);
      WorldNpcIdContract::setNpcSortDirty(wobj, true);
      const auto t0 = Clock::now();
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      const auto t1 = Clock::now();
      reversedUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      for(size_t i = 1; i < arr.size(); ++i)
        CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);
      }
    const TimingStats reversedStats = summarizeTimingsUs(reversedUs);
    std::printf("BENCH maint_sort_reversed N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                targetN, sortRounds, reversedStats.medianUs, reversedStats.p95Us, reversedStats.totalMs);
  }

  // O(1) validateNpc contract (hits, misses, npcInvalid, npcRemoved, freed/dangling, invalidation) + paired A/B/B/A benchmark.
  {
    CHECK(wobj.validateNpc(nullptr) == nullptr);
    CHECK(wobj.validateInteractive(nullptr) == nullptr);
    CHECK(wobj.validateNpc(arr.front().get()) == arr.front().get());
    CHECK(wobj.validateNpc(arr[arr.size() / 2].get()) == arr[arr.size() / 2].get());
    CHECK(wobj.validateNpc(arr.back().get()) == arr.back().get());
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    CHECK(WorldNpcIdContract::npcValidSetSlots(wobj) > arr.size());

    Npc* bogusPtr = reinterpret_cast<Npc*>(uintptr_t(0xDEADBEE0u));
    CHECK(wobj.validateNpc(bogusPtr) == nullptr);
    if(invNpc != nullptr)
      CHECK(wobj.validateNpc(invNpc) == nullptr);

    // Invalidated on takeNpc & destroyed/dangling pointer must return nullptr without dereference.
    Npc* victimPtr = arr[arr.size() / 2].get();
    {
      auto taken = WorldNpcIdContract::takeNpc(wobj, victimPtr);
      CHECK(taken != nullptr);
      CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
      taken.reset();
      }
    CHECK(wobj.validateNpc(victimPtr) == nullptr);
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));

    // Invalidated on addNpc and finds newly added NPC immediately.
    Npc* added = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{10.f, 0.f, 10.f});
    CHECK(added != nullptr);
    if(added != nullptr) {
      CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
      CHECK(wobj.validateNpc(added) == added);
      CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));

      // Removed NPC (in npcRemoved) must return nullptr.
      world->removeNpc(*added);
      CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
      CHECK(wobj.validateNpc(added) == nullptr);
      }

    // Invalidated on updateSimTiers(true) real sort (perturb order first so std::is_sorted is false).
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    if(arr.size() >= 3) {
      std::swap(arr[1]->handle().id, arr.back()->handle().id);
      if(arr[1]->handle().id == arr.back()->handle().id)
        arr[1]->handle().id = arr.back()->handle().id + 1;
      WorldNpcIdContract::setNpcSortDirty(wobj, true);
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
      }
    CHECK(wobj.validateNpc(arr.front().get()) == arr.front().get());
    CHECK(wobj.validateNpc(arr.back().get()) == arr.back().get());
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));

    // Paired A/B/B/A benchmark (256 queries: 75% late-slot hits + 25% misses).
    constexpr size_t QBatch = 256;
    const size_t valRounds = (targetN <= 1000) ? 80 : 40;
    std::vector<Npc*> queries;
    queries.reserve(QBatch);
    for(size_t q = 0; q < QBatch; ++q) {
      if((q & 3u) == 3u)
        queries.push_back((q & 4u) ? added : bogusPtr);
      else
        queries.push_back(arr[(arr.size() - 1u) - (q * 17u) % arr.size()].get());
      }

    volatile uint64_t valSink = 0;
    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(valRounds);
    afterUs.reserve(valRounds);
    for(size_t r = 0; r < valRounds; ++r) {
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        uint64_t hits = 0;
        for(Npc* q : queries)
          hits += (WorldNpcIdContract::baselineValidateNpc(wobj, q) != nullptr) ? 1u : 0u;
        const auto t1 = Clock::now();
        valSink = hits;
        beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        uint64_t hits = 0;
        for(Npc* q : queries)
          hits += (wobj.validateNpc(q) != nullptr) ? 1u : 0u;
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
    std::printf("BENCH validate_npc_256q N=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                arr.size(), valRounds, bStats.medianUs, bStats.p95Us, aStats.medianUs, aStats.p95Us);
  }

  std::fflush(stdout);
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_npcid_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-npcid-contract",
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

    testBaselineSanity(gothic);
    testSaveAfterDeleteAndSortLateSlot(gothic);
    testIndexLifecycleAndZeroOverhead(gothic);

    std::printf("BENCH memory sizeof_npc=%zu sizeof_world_objects=%zu\n",
                sizeof(Npc), sizeof(WorldObjects));
    std::printf("NOTE headless_limitation: ArcherAi::tick, Npc::meleeStep, and Npc::syncMeleeShadowSwing "
                "require HUMANS.MDS/bow/weapon assets unavailable in empty_game "
                "(ArcherAi::begin calls npcId at most 1x per archer lifetime).\n");
    std::fflush(stdout);

    runSaveLoadBench(gothic, 64, false);
    for(const size_t targetN : {size_t(1000), size_t(10000)}) {
      runTickBench(gothic, targetN);
      runSaveLoadBench(gothic, targetN, true);
      runSyntheticAndMaintenanceBench(gothic, targetN);
      }
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-npcid-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-npcid-contract: ALL PASSED\n");
  return 0;
  }
