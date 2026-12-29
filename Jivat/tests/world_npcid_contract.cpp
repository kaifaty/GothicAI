// Headless contract test, caller audit verification, equivalence test, and
// small/1k/10k benchmarks for O(1) WorldObjects::npcId(const Npc*) / validateNpc
// and incremental addNpc / takeNpc maintenance (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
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
#include "worldchunkmanifest.h"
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
  using NpcIdProbe = WorldObjects::NpcIdProbe;
  static constexpr size_t   SmallIndexThreshold = WorldObjects::NpcPtrIndex::SmallThreshold;
  static constexpr uint32_t NpcCellEmpty        = WorldObjects::NpcCellMap::Empty;

  static WorldObjects& wobj(World& w) noexcept { return w.wobj(); }
  static void setClock(WorldObjects& wo, uint64_t clock) { wo.simTickClock=clock; }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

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

  static bool npcIdIndexBypass(const WorldObjects& wo) noexcept {
    return wo.npcIdIndexBypass;
    }
  static void setNpcIdIndexBypass(const WorldObjects& wo, bool bypass) noexcept {
    wo.npcIdIndexBypass = bypass;
    }

  static void invalidateNpcValidSet(const WorldObjects& wo) noexcept {
    wo.npcValidSet.invalidate();
    }

  static std::unique_ptr<Npc> takeNpc(WorldObjects& wo, const Npc* ptr) {
    return wo.takeNpc(ptr);
    }

  static void updateSimTiersBeforeTick(WorldObjects& wo) {
    wo.updateSimTiers(true);
    }

  static void updateNpcPolicies(WorldObjects& wo, const Npc* pl, const Tempest::Vec3& pos) {
    wo.updateNpcPolicies(pl, pos);
    }

  static void refreshNpcCells(WorldObjects& wo) { wo.refreshNpcCells(); }
  static void refreshSocietyDispatch(WorldObjects& wo) { wo.refreshSocietyDispatch(); }
  static void refreshSocietyPoseDispatch(WorldObjects& wo) { wo.refreshSocietyPoseDispatch(); }
  static void invalidateNpcOrder(WorldObjects& wo) { wo.invalidateNpcOrder(); }
  static void pinAnimationLodTargets(WorldObjects& wo) { wo.pinAnimationLodTargets(); }
  static void prepareIdleNpcCadence(WorldObjects& wo, uint64_t dt, uint64_t period) {
    wo.prepareIdleNpcCadence(dt, period);
    }
  static void parkIdleNpc(WorldObjects& wo, Npc& n, bool nativeCombat) {
    wo.parkIdleNpc(n, nativeCombat);
    }
  static size_t idleParkedCount(const WorldObjects& wo) noexcept { return wo.idleParkedCount; }
  static uint64_t idlePeriod(const WorldObjects& wo) noexcept { return wo.idlePeriod; }

  static void setNpcSortDirty(WorldObjects& wo, bool dirty) noexcept {
    wo.npcSortDirty = dirty;
    }

  static bool npcCellsDirty(const WorldObjects& wo) noexcept { return wo.npcCellsDirty; }
  static bool npcDispatchDirty(const WorldObjects& wo) noexcept { return wo.npcDispatchDirty; }
  static bool poseDispatchDirty(const WorldObjects& wo) noexcept { return wo.poseDispatchDirty; }
  static bool npcSortDirty(const WorldObjects& wo) noexcept { return wo.npcSortDirty; }
  static bool idleCadenceInvalid(const WorldObjects& wo) noexcept { return wo.idleCadenceInvalid; }
  static bool npcTiersRebuild(const WorldObjects& wo) noexcept { return wo.npcTiersRebuild; }
  static bool npcPoliciesRebuild(const WorldObjects& wo) noexcept { return wo.npcPoliciesRebuild; }
  static const NpcSpatialTable& npcSpatial(const WorldObjects& wo) noexcept { return wo.npcSpatial; }
  static const std::vector<uint64_t>& nativeNpcMask(const WorldObjects& wo) noexcept { return wo.nativeNpcMask; }
  static const std::vector<size_t>& nativePoseIndices(const WorldObjects& wo) noexcept { return wo.nativePoseIndices; }
  static const WorldObjects::NpcCellMap& npcCells(const WorldObjects& wo) noexcept { return wo.npcCells; }
  static const std::vector<Npc*>& animLodPinned(const WorldObjects& wo) noexcept { return wo.animLodPinned; }
  static const std::vector<Npc*>& deadNpcs(const WorldObjects& wo) { return wo.deadNpcs(); }
  using NpcNearIterGuard = WorldObjects::NpcNearIterGuard;
  static bool isPendingNpcNearErase(const WorldObjects& wo, const Npc* ptr) noexcept {
    return wo.isPendingNpcNearErase(ptr);
    }
  static size_t npcNearPendingEraseSize(const WorldObjects& wo) noexcept {
    return wo.npcNearPendingErase.size();
    }

  static bool inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }
  static uint32_t societyDispatchIndex(const Npc& n) noexcept { return n.societyDispatchIndex; }
  static uint32_t nativePoseSlot(const Npc& n) noexcept { return n.nativePoseSlot; }
  static bool inNpcCellMembers(const Npc& n) noexcept { return n.inNpcCellMembers; }
  static uint32_t npcCellPoolIdx(const Npc& n) noexcept { return n.npcCellPoolIdx; }
  static uint32_t npcCellActorSlot(const Npc& n) noexcept { return n.npcCellActorSlot; }
  static int32_t npcCellKeyX(const Npc& n) noexcept { return n.npcCellKeyX; }
  static int32_t npcCellKeyZ(const Npc& n) noexcept { return n.npcCellKeyZ; }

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

struct NpcIdIndexBypassGuard final {
  const WorldObjects& wobj;
  bool                prev = false;

  NpcIdIndexBypassGuard(const WorldObjects& wo, bool bypass) noexcept
    : wobj(wo), prev(WorldNpcIdContract::npcIdIndexBypass(wo)) {
    WorldNpcIdContract::setNpcIdIndexBypass(wobj, bypass);
    }
  ~NpcIdIndexBypassGuard() noexcept {
    WorldNpcIdContract::setNpcIdIndexBypass(wobj, prev);
    }
  NpcIdIndexBypassGuard(const NpcIdIndexBypassGuard&)            = delete;
  NpcIdIndexBypassGuard& operator=(const NpcIdIndexBypassGuard&) = delete;
  };

// Fails ODevice::write() once npcValidSet index has been built (or after failAfterBytes)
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

  constexpr auto guest = PlayerId(2);
  if(added.size()>=2) {
    auto& first = *added[0];
    auto& second = *added[1];
    CHECK(world->assignPlayer(guest,first));
    CHECK(!world->assignPlayer(guest,*hero));
    CHECK(!world->assignPlayer(PlayerId::Local,first));
    CHECK(session->controlledNpc(guest)==&first);
    CHECK(session->controlledNpc(PlayerId::Local)==hero);
    CHECK(session->player()==hero);
    if(auto* local = session->controlledNpc(PlayerId::Local))
      local->setDirection(30.f);
    if(auto* remote = session->controlledNpc(guest))
      remote->setDirection(90.f);
    CHECK(hero->rotation()==30.f && first.rotation()==90.f);
    bool refused = false;
    try {
      world->requireSinglePlayer();
      }
    catch(const std::runtime_error&) {
      refused = true;
      }
    CHECK(refused);
    WorldNpcIdContract::updateNpcPolicies(wobj,hero,hero->position());
    CHECK(first.isPlayer());
    CHECK(world->assignPlayer(guest,second));
    CHECK(!first.isPlayer() && second.isPlayer());
    second.changeAttribute(ATR_HITPOINTS,-second.attribute(ATR_HITPOINTS),false);
    CHECK(second.isDead() && world->player(guest)==&second);
    CHECK(session->controlledNpc(guest)==nullptr);
    CHECK(world->releasePlayer(guest));
    CHECK(!second.isPlayer() && second.isDead() && world->player(guest)==nullptr);
    world->requireSinglePlayer();
    CHECK(hero->isPlayer() && session->player()==hero);
    }

  // Invalid spawnpoint goes to npcInvalid, not npcArr.
  Npc* invNpc = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_NPCID_TEST");
  CHECK(invNpc != nullptr);
  if(invNpc != nullptr) {
    CHECK(!WorldNpcIdContract::inNpcArr(*invNpc));
    CHECK(!world->assignPlayer(guest,*invNpc));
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
      CHECK(!world->assignPlayer(guest,*otherSession->player()));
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

    CHECK(world->assignPlayer(guest,*midPtr));
    world->removeNpc(*midPtr);
    CHECK(world->player(guest)==nullptr);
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

  auto* replacement = world->addNpc(hero->instanceSymbol(), hero->position());
  CHECK(replacement!=nullptr && !replacement->isPlayer());
  CHECK(world->player(guest)==nullptr);

  // updateSimTiers(true) sort preserves exact npcId parity.
  {
    const auto& arr = WorldNpcIdContract::npcArr(wobj);
    hero->mutableHandle().id = -1000000;
    for(size_t i = 0; i < arr.size(); ++i) {
      if(!arr[i]->isPlayer())
        arr[i]->mutableHandle().id = int32_t(10000 - int32_t(i));
      }
    WorldNpcIdContract::setNpcSortDirty(wobj, true);
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    for(size_t i = 1; i < arr.size(); ++i)
      CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);
    assertNpcArrParity(*world);
  }

  // Save/load parity with active Npc* references (N <= SmallIndexThreshold uses linear scan).
  {
    const auto& arr = WorldNpcIdContract::npcArr(wobj);
    CHECK(arr.size() >= 10);
    CHECK(arr.size() <= WorldNpcIdContract::SmallIndexThreshold);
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
    CHECK(arr.size() > WorldNpcIdContract::SmallIndexThreshold);
  else
    CHECK(arr.size() <= WorldNpcIdContract::SmallIndexThreshold);

  // Mutate handle().id and force updateSimTiers(true) to re-sort npcArr.
  hero->mutableHandle().id = -1000000;
  for(size_t i = 0; i < arr.size(); ++i) {
    if(!arr[i]->isPlayer())
      arr[i]->mutableHandle().id = int32_t(20000 - int32_t(i));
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

  // Save #1: normal indexed path (invalidate first to exercise lazy build during save).
  WorldNpcIdContract::invalidateNpcValidSet(wobj);
  std::vector<uint8_t>  indexedBytes;
  std::vector<uint32_t> indexedIds;
  {
    NpcIdProbeGuard probeGuard(wobj);
    probeGuard.probe.recordedIds = &indexedIds;
    Tempest::MemWriter writer(indexedBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "NpcId Late-Slot Indexed Save", emptyThumb);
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

  // Save #2: identical state with npcIdIndexBypass = true (linear scan).
  std::vector<uint8_t>  linearBytes;
  std::vector<uint32_t> linearIds;
  {
    NpcIdIndexBypassGuard   bypassGuard(wobj, true);
    NpcIdProbeGuard         probeGuard(wobj);
    probeGuard.probe.recordedIds = &linearIds;
    Tempest::MemWriter      writer(linearBytes);
    Serialize               fout(writer);
    Tempest::Pixmap         emptyThumb;
    session->save(fout, "NpcId Late-Slot Linear Save", emptyThumb);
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

  // Reload from indexed save bytes and verify exact identity & sentinels.
  Tempest::MemReader reader(indexedBytes);
  Serialize          fin(reader);
  auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
  auto*              rw       = reloaded->world();
  CHECK(rw != nullptr);
  if(rw == nullptr)
    return;

  auto& rwobj = WorldNpcIdContract::wobj(*rw);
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
  CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));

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
    CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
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
      CHECK(pw->npcCount() == world->npcCount());
      }
  }

  // 4. Exception safety during active save: persistent index stays clean and valid.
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
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
  }

  // 5. Consecutive saves reuse clean index (0 rebuilds), then invalidate cleanly after sort.
  {
    std::vector<uint8_t> firstSaveBytes;
    {
      NpcIdProbeGuard    probeGuard(wobj);
      Tempest::MemWriter writer(firstSaveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "NpcId Consecutive Save 1", emptyThumb);
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.visited <= probeGuard.probe.calls * 4);
      CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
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

    hero->mutableHandle().id = -1000000;
    for(size_t i = 0; i < arr.size(); ++i) {
      if(!arr[i]->isPlayer())
        arr[i]->mutableHandle().id = int32_t(30000 - int32_t(i));
      }
    addedNpc->mutableHandle().id = 999999; // Place newly added NPC into the final slot after sort.
    WorldNpcIdContract::setNpcSortDirty(wobj, true);
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
    assertNpcArrParity(*world);
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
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
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.visited <= probeGuard.probe.calls * 4);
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

    // Unprobed clean pass: indexed (npcIdIndexBypass = false).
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

    // Unprobed clean pass: linear-bypassed (npcIdIndexBypass = true).
    std::vector<double> saveLinearCleanMs;
    saveLinearCleanMs.reserve(numRounds);
    {
      NpcIdIndexBypassGuard bypassGuard(wobj, true);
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
      arr[i]->mutableHandle().id = int32_t(i);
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
        arr[i]->mutableHandle().id = int32_t(arr.size() - i);
      WorldNpcIdContract::setNpcSortDirty(wobj, true);
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      }

    std::vector<double> reversedUs;
    reversedUs.reserve(sortRounds);
    for(size_t r = 0; r < sortRounds; ++r) {
      for(size_t i = 0; i < arr.size(); ++i)
        arr[i]->mutableHandle().id = int32_t(arr.size() - i);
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

    // Middle takeNpc (> 64 tail) invalidates & freed/dangling pointer returns nullptr without dereference.
    Npc* victimPtr = arr[arr.size() / 2].get();
    {
      auto taken = WorldNpcIdContract::takeNpc(wobj, victimPtr);
      CHECK(taken != nullptr);
      CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
      taken.reset();
      }
    CHECK(wobj.validateNpc(victimPtr) == nullptr);
    CHECK(world->npcId(victimPtr) == uint32_t(-1));
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));

    // Incremental addNpc updates npcValidSet in O(1) without dirtying and finds new NPC immediately.
    Npc* added = world->addNpc(hero->instanceSymbol(), Tempest::Vec3{10.f, 0.f, 10.f});
    CHECK(added != nullptr);
    if(added != nullptr) {
      CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
      CHECK(wobj.validateNpc(added) == added);
      CHECK(world->npcId(added) == uint32_t(arr.size() - 1));
      CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));

      // Back removeNpc erases from npcValidSet in O(1) without dirtying and returns nullptr/-1.
      world->removeNpc(*added);
      CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
      CHECK(wobj.validateNpc(added) == nullptr);
      CHECK(world->npcId(added) == uint32_t(-1));
      }

    // Invalidated on updateSimTiers(true) real sort (perturb order first so std::is_sorted is false).
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    if(arr.size() >= 3) {
      std::swap(arr[1]->mutableHandle().id, arr.back()->mutableHandle().id);
      if(arr[1]->handle().id == arr.back()->handle().id)
        arr[1]->mutableHandle().id = arr.back()->handle().id + 1;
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

void assertCellsAndDispatchParity(World& world, bool expectDispatchClean) {
  auto&       wobj  = WorldNpcIdContract::wobj(world);
  const auto& arr   = WorldNpcIdContract::npcArr(wobj);
  const auto& cells = WorldNpcIdContract::npcCells(wobj);

  // 1. npcId & validateNpc exact parity for every element.
  for(size_t i = 0; i < arr.size(); ++i) {
    Npc* p = arr[i].get();
    CHECK(p != nullptr);
    if(p == nullptr)
      continue;
    CHECK(WorldNpcIdContract::inNpcArr(*p));
    CHECK(world.npcId(p) == uint32_t(i));
    CHECK(wobj.validateNpc(p) == p);
    }

  // 2. NpcCellMap exact bijection with npcArr (when !npcCellsDirty).
  CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
  CHECK(cells.size() == cells.active().size());
  size_t totalCellActors = 0;
  for(size_t a = 0; a < cells.active().size(); ++a) {
    const uint32_t poolIdx = cells.active()[a];
    const auto&    cell    = cells.at(poolIdx);
    CHECK(cell.activeIdx == uint32_t(a));
    CHECK(cells.findIndex(cell.cx, cell.cz) == poolIdx);
    CHECK(!cell.actors.empty());
    totalCellActors += cell.actors.size();
    for(size_t s = 0; s < cell.actors.size(); ++s) {
      const Npc* n = cell.actors[s];
      CHECK(n != nullptr);
      if(n == nullptr)
        continue;
      CHECK(WorldNpcIdContract::inNpcArr(*n));
      CHECK(WorldNpcIdContract::inNpcCellMembers(*n));
      CHECK(WorldNpcIdContract::npcCellKeyX(*n) == cell.cx);
      CHECK(WorldNpcIdContract::npcCellKeyZ(*n) == cell.cz);
      CHECK(WorldNpcIdContract::npcCellPoolIdx(*n) == poolIdx);
      CHECK(WorldNpcIdContract::npcCellActorSlot(*n) == uint32_t(s));
      }
    }
  CHECK(totalCellActors == arr.size());

  // 3. deadNpcs exact parity with full npcArr scan.
  std::vector<Npc*> expectedDead;
  for(const auto& up : arr)
    if(up->isDead())
      expectedDead.push_back(up.get());
  CHECK(WorldNpcIdContract::deadNpcs(wobj) == expectedDead);

  // 4. Dispatch structures (npcSpatial, nativeNpcMask, nativePoseIndices, societyDispatchIndex).
  if(expectDispatchClean) {
    CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
    const auto& sp   = WorldNpcIdContract::npcSpatial(wobj);
    const auto& mask = WorldNpcIdContract::nativeNpcMask(wobj);
    CHECK(sp.size() == arr.size());
    CHECK(mask.size() == (arr.size() + 63u) / 64u);
    for(size_t i = 0; i < arr.size(); ++i) {
      const Npc& n = *arr[i];
      CHECK(WorldNpcIdContract::societyDispatchIndex(n) == uint32_t(i));
      const auto p = n.position();
      CHECK(sp.pos[i].x == p.x && sp.pos[i].y == p.y && sp.pos[i].z == p.z);
      CHECK(sp.instanceSymbol[i] == uint32_t(n.instanceSymbol()));
      }
    if(!WorldNpcIdContract::poseDispatchDirty(wobj)) {
      const auto& poses = WorldNpcIdContract::nativePoseIndices(wobj);
      for(size_t k = 0; k < poses.size(); ++k) {
        const size_t idx = poses[k];
        CHECK(idx < arr.size());
        if(idx < arr.size())
          CHECK(WorldNpcIdContract::nativePoseSlot(*arr[idx]) == uint32_t(k));
        }
      }
    }
  }

void testRuntimeNpcIdO1OutsideSave(Gothic& gothic) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, 200, camOrigin, farPos);
  auto*         world   = session->world();
  auto*         hero    = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  auto&       wobj = WorldNpcIdContract::wobj(*world);
  const auto& arr  = WorldNpcIdContract::npcArr(wobj);
  CHECK(arr.size() == 200);

  Npc* invNpc = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_RUNTIME_NPCID");
  CHECK(invNpc != nullptr);
  auto otherSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  Npc* foreignNpc   = otherSession->player();
  CHECK(foreignNpc != nullptr);

  // Create a removed NPC and a destroyed/dangling pointer (never dereferenced!).
  Npc* remNpc = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{10.f, 0.f, 10.f});
  CHECK(remNpc != nullptr);
  if(remNpc != nullptr)
    world->removeNpc(*remNpc);

  Npc* danglingPtr = nullptr;
  {
    Npc* temp = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{20.f, 0.f, 20.f});
    CHECK(temp != nullptr);
    danglingPtr = temp;
    auto taken = WorldNpcIdContract::takeNpc(wobj, temp);
    CHECK(taken != nullptr);
    taken.reset();
  }
  Npc* bogusPtr = reinterpret_cast<Npc*>(uintptr_t(0xDEADBEE0u));

  // Force dirty state, then probe O(1) runtime npcId OUTSIDE any save!
  WorldNpcIdContract::invalidateNpcValidSet(wobj);
  CHECK(WorldNpcIdContract::npcValidSetDirty(wobj));
  {
    NpcIdProbeGuard probeGuard(wobj);
    CHECK(world->npcId(nullptr) == uint32_t(-1));
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(probeGuard.probe.visited == 0);

    for(size_t i = 0; i < arr.size(); ++i)
      CHECK(world->npcId(arr[i].get()) == uint32_t(i));
    CHECK(world->npcId(invNpc) == uint32_t(-1));
    CHECK(world->npcId(remNpc) == uint32_t(-1));
    CHECK(world->npcId(foreignNpc) == uint32_t(-1));
    CHECK(world->npcId(danglingPtr) == uint32_t(-1));
    CHECK(world->npcId(bogusPtr) == uint32_t(-1));

    // Built lazily exactly once, and every lookup was O(1) (NOT O(N) linear scan).
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    CHECK(probeGuard.probe.calls == arr.size() + 6u);
    CHECK(probeGuard.probe.visited <= probeGuard.probe.calls * 4u);
  }

  // Exercise exact 64 <-> 65 threshold transitions for npcId().
  {
    auto  smallSess = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* sw        = smallSess->world();
    auto* sh        = smallSess->player();
    CHECK(sw != nullptr && sh != nullptr);
    if(sw != nullptr && sh != nullptr) {
      auto&       swo  = WorldNpcIdContract::wobj(*sw);
      const auto& sarr = WorldNpcIdContract::npcArr(swo);
      while(sarr.size() < WorldNpcIdContract::SmallIndexThreshold)
        CHECK(sw->addNpc(sh->instanceSymbol(), sh->position() + Tempest::Vec3{100.f, 0.f, 0.f}) != nullptr);
      CHECK(sarr.size() == 64);
      CHECK(sw->npcId(sarr.back().get()) == 63u);
      CHECK(WorldNpcIdContract::npcValidSetSlots(swo) == 0);

      // Cross 64 -> 65: marks dirty, next npcId builds table.
      Npc* n65 = sw->addNpc(sh->instanceSymbol(), sh->position() + Tempest::Vec3{110.f, 0.f, 0.f});
      CHECK(n65 != nullptr && sarr.size() == 65);
      CHECK(WorldNpcIdContract::npcValidSetDirty(swo));
      CHECK(sw->npcId(n65) == 64u);
      CHECK(!WorldNpcIdContract::npcValidSetDirty(swo));
      CHECK(WorldNpcIdContract::npcValidSetSlots(swo) > 65u);

      // Shrink 65 -> 64: clears table, stays clean, linear scan accurate.
      auto t65 = WorldNpcIdContract::takeNpc(swo, n65);
      CHECK(t65 != nullptr);
      t65.reset();
      CHECK(sarr.size() == 64);
      CHECK(WorldNpcIdContract::npcValidSetSlots(swo) == 0);
      CHECK(sw->npcId(n65) == uint32_t(-1));
      CHECK(sw->npcId(sarr.back().get()) == 63u);
      }
  }
  }

void testIncrementalAddNpcContract(Gothic& gothic) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, 120, camOrigin, farPos);
  auto*         world   = session->world();
  auto*         hero    = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  auto&       wobj = WorldNpcIdContract::wobj(*world);
  const auto& arr  = WorldNpcIdContract::npcArr(wobj);

  // Establish a completely clean steady state with sorted handle().id.
  hero->mutableHandle().id = -1000000;
  for(size_t i = 0; i < arr.size(); ++i)
    if(!arr[i]->isPlayer())
      arr[i]->mutableHandle().id = 0;
  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  WorldNpcIdContract::refreshSocietyPoseDispatch(wobj);
  WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
  CHECK(world->npcId(arr.back().get()) == uint32_t(arr.size() - 1));

  CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
  CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
  CHECK(!WorldNpcIdContract::poseDispatchDirty(wobj));
  CHECK(!WorldNpcIdContract::npcSortDirty(wobj));
  CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));

  // Spawn 12 NPCs across multiple cells (crossing the 128-NPC bitmask word boundary!).
  // Because default handle().id == 0 >= back()->handle().id (0), every spawn takes the O(1) incremental path.
  std::vector<Npc*> spawned;
  {
    NpcIdProbeGuard probeGuard(wobj);
    for(size_t k = 0; k < 12; ++k) {
      const Tempest::Vec3 pos = (k == 0)
                                    ? (hero->position() + Tempest::Vec3{180.f, 0.f, 120.f})
                                    : (farPos + Tempest::Vec3{float(k) * 700.f, 0.f, float(k) * 500.f});
      Npc* n = world->addNpc(hero->instanceSymbol(), pos);
      CHECK(n != nullptr);
      if(n == nullptr)
        return;
      spawned.push_back(n);

      CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
      CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
      CHECK(!WorldNpcIdContract::poseDispatchDirty(wobj));
      CHECK(!WorldNpcIdContract::npcSortDirty(wobj));
      CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
      CHECK(!WorldNpcIdContract::npcTiersRebuild(wobj));
      CHECK(!WorldNpcIdContract::npcPoliciesRebuild(wobj));
      CHECK(world->npcId(n) == uint32_t(arr.size() - 1));
      CHECK(wobj.validateNpc(n) == n);
      }
    CHECK(probeGuard.probe.indexBuilds == 0);
  }
  CHECK(arr.size() == 132);
  assertCellsAndDispatchParity(*world, true);

  // Verify detectNpc and findNpcByInstance immediately see the newly added NPCs without rebuild.
  {
    bool foundNear = false;
    const auto p0  = spawned[0]->position();
    wobj.detectNpc(p0.x, p0.y, p0.z, 50.f, [&](Npc& hit) {
      if(&hit == spawned[0])
        foundNear = true;
      });
    CHECK(foundNear);
    CHECK(wobj.findNpcByInstance(hero->instanceSymbol(), arr.size() - 1) == arr.back().get());
  }

  // Next updateSimTiers + updateNpcPolicies keep exact parity with a full rebuild.
  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
  CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
  CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
  const size_t fullBefore = wobj.simTierStats().full;
  const auto   nearBefore = wobj.npcNearList();
  CHECK(std::find(nearBefore.begin(), nearBefore.end(), spawned[0]) != nearBefore.end());

  WorldNpcIdContract::invalidateNpcOrder(wobj);
  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
  CHECK(wobj.simTierStats().full == fullBefore);
  CHECK(wobj.npcNearList() == nearBefore);
  assertCellsAndDispatchParity(*world, false);

  // Out-of-order handle().id (< back()->handle().id) sets npcSortDirty and sorts cleanly on next updateSimTiers.
  arr.back()->mutableHandle().id = 500;
  WorldNpcIdContract::refreshSocietyPoseDispatch(wobj);
  WorldNpcIdContract::setNpcSortDirty(wobj, false);
  Npc* outOfOrder = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{900.f, 0.f, 900.f});
  CHECK(outOfOrder != nullptr);
  if(outOfOrder != nullptr) {
    CHECK(outOfOrder->handle().id < 500);
    CHECK(WorldNpcIdContract::npcSortDirty(wobj));
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    CHECK(world->npcId(outOfOrder) == uint32_t(arr.size() - 1));
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    CHECK(!WorldNpcIdContract::npcSortDirty(wobj));
    for(size_t i = 1; i < arr.size(); ++i)
      CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);
    assertNpcArrParity(*world);
    }
  }

void testIncrementalTakeNpcAndChurnContract(Gothic& gothic) {
  Tempest::Vec3 camOrigin;
  Tempest::Vec3 farPos;
  auto          session = createPopulatedSession(gothic, 140, camOrigin, farPos);
  auto*         world   = session->world();
  auto*         hero    = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  auto&       wobj = WorldNpcIdContract::wobj(*world);
  const auto& arr  = WorldNpcIdContract::npcArr(wobj);

  hero->mutableHandle().id = -1000000;
  for(size_t i = 0; i < arr.size(); ++i)
    if(!arr[i]->isPlayer())
      arr[i]->mutableHandle().id = 0;

  // Move last 3 NPCs into distinct test roles: near+dead, lone cell, idle-parked.
  Npc* backA = arr[arr.size() - 1].get();
  Npc* backB = arr[arr.size() - 2].get();
  Npc* backC = arr[arr.size() - 3].get();
  backA->setPosition(farPos + Tempest::Vec3{13000.f, 0.f, 13000.f});
  backA->updateTransform();
  backB->setPosition(hero->position() + Tempest::Vec3{200.f, 0.f, 50.f});
  backB->updateTransform();
  backB->changeAttribute(ATR_HITPOINTS, -backB->attribute(ATR_HITPOINTS), false);
  CHECK(backB->isDead());
  backC->setPosition(hero->position() + Tempest::Vec3{220.f, 0.f, 80.f});
  backC->updateTransform();
  backC->setTarget(arr[1].get());

  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  WorldNpcIdContract::refreshSocietyPoseDispatch(wobj);
  WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
  WorldNpcIdContract::pinAnimationLodTargets(wobj);
  WorldNpcIdContract::setClock(wobj, 1000);
  WorldNpcIdContract::prepareIdleNpcCadence(wobj, 16, 33);
  WorldNpcIdContract::parkIdleNpc(wobj, *backA, false);
  CHECK(WorldNpcIdContract::idleParkedCount(wobj) == 1);
  CHECK(world->npcId(backA) == uint32_t(arr.size() - 1));
  assertCellsAndDispatchParity(*world, true);

  // Case A: Back erase (last element) — idle-parked in a lone cell. Zero dirty flags!
  {
    const auto loneChunk = ChunkId::fromPosition(backA->position().x, backA->position().z);
    CHECK(WorldNpcIdContract::npcCells(wobj).find(loneChunk.x, loneChunk.z) != nullptr);
    auto taken = WorldNpcIdContract::takeNpc(wobj, backA);
    CHECK(taken != nullptr);
    CHECK(!taken->simTick().idleParked);
    CHECK(WorldNpcIdContract::idleParkedCount(wobj) == 0);
    CHECK(!WorldNpcIdContract::idleCadenceInvalid(wobj));
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
    CHECK(!WorldNpcIdContract::poseDispatchDirty(wobj));
    CHECK(!WorldNpcIdContract::npcSortDirty(wobj));
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    CHECK(WorldNpcIdContract::npcCells(wobj).find(loneChunk.x, loneChunk.z) == nullptr);
    taken.reset();
    CHECK(world->npcId(backA) == uint32_t(-1));
    CHECK(wobj.validateNpc(backA) == nullptr);
    assertCellsAndDispatchParity(*world, true);
  }

  // Case A2: Back erase of near + dead NPC (now arr.back()).
  {
    CHECK(arr.back().get() == backB);
    auto taken = WorldNpcIdContract::takeNpc(wobj, backB);
    CHECK(taken != nullptr);
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
    CHECK(!WorldNpcIdContract::poseDispatchDirty(wobj));
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    CHECK(std::find(wobj.npcNearList().begin(), wobj.npcNearList().end(), backB) == wobj.npcNearList().end());
    taken.reset();
    CHECK(world->npcId(backB) == uint32_t(-1));
    assertCellsAndDispatchParity(*world, true);
  }

  // Case A3: Back erase of pinned combat NPC (now arr.back()).
  {
    CHECK(arr.back().get() == backC);
    auto taken = WorldNpcIdContract::takeNpc(wobj, backC);
    CHECK(taken != nullptr);
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    CHECK(!WorldNpcIdContract::npcDispatchDirty(wobj));
    CHECK(std::find(WorldNpcIdContract::animLodPinned(wobj).begin(),
                    WorldNpcIdContract::animLodPinned(wobj).end(), backC) ==
          WorldNpcIdContract::animLodPinned(wobj).end());
    taken.reset();
    assertCellsAndDispatchParity(*world, true);
  }

  // Case B: Near-tail erase (tail <= 64) — npcCellsDirty stays false AND npcValidSet updates slots in O(tail)!
  {
    const size_t removeIdx = arr.size() - 10;
    Npc*         victim    = arr[removeIdx].get();
    Npc*         nextAfter = arr[removeIdx + 1].get();
    auto         taken     = WorldNpcIdContract::takeNpc(wobj, victim);
    CHECK(taken != nullptr);
    taken.reset();
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    CHECK(!WorldNpcIdContract::npcTiersRebuild(wobj));
    CHECK(!WorldNpcIdContract::npcPoliciesRebuild(wobj));
    CHECK(!WorldNpcIdContract::npcSortDirty(wobj));
    CHECK(!WorldNpcIdContract::npcValidSetDirty(wobj));
    {
      NpcIdProbeGuard probeGuard(wobj);
      CHECK(world->npcId(victim) == uint32_t(-1));
      CHECK(world->npcId(nextAfter) == uint32_t(removeIdx));
      CHECK(probeGuard.probe.indexBuilds == 0);
    }
    assertCellsAndDispatchParity(*world, false);
    WorldNpcIdContract::refreshSocietyPoseDispatch(wobj);
    assertCellsAndDispatchParity(*world, true);
  }

  // Case C: Middle & head (idx = 1) erase (tail > 64) — npcCellsDirty STILL stays false!
  for(const size_t pick : {arr.size() / 2, size_t(1)}) {
    Npc* victim    = arr[pick].get();
    Npc* nextAfter = arr[pick + 1].get();
    auto taken     = WorldNpcIdContract::takeNpc(wobj, victim);
    CHECK(taken != nullptr);
    taken.reset();
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    CHECK(!WorldNpcIdContract::npcTiersRebuild(wobj));
    CHECK(!WorldNpcIdContract::npcPoliciesRebuild(wobj));
    CHECK(!WorldNpcIdContract::npcSortDirty(wobj));
    CHECK(world->npcId(victim) == uint32_t(-1));
    CHECK(world->npcId(nextAfter) == uint32_t(pick));
    assertCellsAndDispatchParity(*world, false);
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    WorldNpcIdContract::refreshSocietyPoseDispatch(wobj);
    WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
    assertCellsAndDispatchParity(*world, true);
    }

  // Case D: Repeated ResidentDistrict-style materialize/dematerialize churn across ticks.
  for(int round = 0; round < 16; ++round) {
    std::vector<Npc*> batch;
    for(int j = 0; j < 4; ++j) {
      const Tempest::Vec3 pos = (j == 0)
                                    ? (hero->position() + Tempest::Vec3{150.f + float(round) * 10.f, 0.f, 90.f})
                                    : (farPos + Tempest::Vec3{float(round * 4 + j) * 400.f, 0.f, float(j) * 700.f});
      Npc* n = world->addNpc(hero->instanceSymbol(), pos);
      CHECK(n != nullptr);
      if(n != nullptr)
        batch.push_back(n);
      CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
      }
    if(batch.size() == 4) {
      batch[1]->changeAttribute(ATR_HITPOINTS, -batch[1]->attribute(ATR_HITPOINTS), false);
      batch[2]->setPosition(batch[2]->position() + Tempest::Vec3{6600.f, 0.f, 0.f});
      batch[2]->updateTransform();
      }
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));

    // Dematerialize in alternating orders: back-to-front on even rounds, front-to-back on odd rounds.
    if((round & 1) == 0) {
      for(auto it = batch.rbegin(); it != batch.rend(); ++it) {
        world->removeNpc(**it);
        CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
        }
      } else {
      for(Npc* n : batch) {
        world->removeNpc(*n);
        CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
        }
      }
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    WorldNpcIdContract::refreshSocietyPoseDispatch(wobj);
    WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    assertCellsAndDispatchParity(*world, true);
    }

  // Final full-rebuild parity check for simTiers.full and npcNear.
  const size_t fullIncremental = wobj.simTierStats().full;
  const auto   nearIncremental = wobj.npcNearList();
  WorldNpcIdContract::invalidateNpcOrder(wobj);
  WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
  WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
  CHECK(wobj.simTierStats().full == fullIncremental);
  CHECK(wobj.npcNearList() == nearIncremental);

  // Case E: Removing nearby NPCs while iterating npcNear (e.g. perception callback -> removeNpc)
  // defers npcNear erasure until the outermost NpcNearIterGuard exits, preserving iterators & order.
  {
    std::vector<Npc*> nearby;
    for(int j = 0; j < 4; ++j) {
      Npc* n = world->addNpc(hero->instanceSymbol(),
                             hero->position() + Tempest::Vec3{120.f + float(j) * 40.f, 0.f, 60.f});
      CHECK(n != nullptr);
      if(n != nullptr)
        nearby.push_back(n);
      }
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
    CHECK(nearby.size() == 4);
    if(nearby.size() == 4) {
      const size_t sizeBefore = wobj.npcNearList().size();
      const auto*  dataBefore = wobj.npcNearList().data();
      std::vector<Npc*> visited;
      {
        WorldNpcIdContract::NpcNearIterGuard outerGuard(wobj);
        for(Npc* ptr : wobj.npcNearList()) {
          if(WorldNpcIdContract::isPendingNpcNearErase(wobj, ptr))
            continue;
          visited.push_back(ptr);
          if(ptr == nearby[0]) {
            // Nested callback removes both a later NPC (nearby[1]) and self (nearby[0]).
            WorldNpcIdContract::NpcNearIterGuard innerGuard(wobj);
            world->removeNpc(*nearby[1]);
            world->removeNpc(*nearby[0]);
            CHECK(wobj.npcNearList().size() == sizeBefore);
            CHECK(wobj.npcNearList().data() == dataBefore);
            CHECK(WorldNpcIdContract::isPendingNpcNearErase(wobj, nearby[0]));
            CHECK(WorldNpcIdContract::isPendingNpcNearErase(wobj, nearby[1]));
            CHECK(!WorldNpcIdContract::isPendingNpcNearErase(wobj, nearby[2]));
            }
          // Inner guard exited, outer still active: npcNear must still remain untouched.
          CHECK(wobj.npcNearList().size() == sizeBefore);
          }
      }
      CHECK(WorldNpcIdContract::npcNearPendingEraseSize(wobj) == 0);
      CHECK(wobj.npcNearList().size() + 2 == sizeBefore);
      CHECK(std::find(visited.begin(), visited.end(), nearby[0]) != visited.end());
      CHECK(std::find(visited.begin(), visited.end(), nearby[1]) == visited.end());
      CHECK(std::find(visited.begin(), visited.end(), nearby[2]) != visited.end());
      CHECK(std::find(visited.begin(), visited.end(), nearby[3]) != visited.end());
      CHECK(std::find(wobj.npcNearList().begin(), wobj.npcNearList().end(), nearby[0]) == wobj.npcNearList().end());
      CHECK(std::find(wobj.npcNearList().begin(), wobj.npcNearList().end(), nearby[1]) == wobj.npcNearList().end());
      CHECK(std::find(wobj.npcNearList().begin(), wobj.npcNearList().end(), nearby[2]) != wobj.npcNearList().end());
      CHECK(std::find(wobj.npcNearList().begin(), wobj.npcNearList().end(), nearby[3]) != wobj.npcNearList().end());
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
      assertCellsAndDispatchParity(*world, false);
      world->removeNpc(*nearby[2]);
      world->removeNpc(*nearby[3]);
      WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
      WorldNpcIdContract::updateNpcPolicies(wobj, hero, hero->position());
      assertCellsAndDispatchParity(*world, false);
      }
  }

  // Case F: takeNpc(hero) forces npcTiersRebuild & npcPoliciesRebuild so pl==nullptr transitions cleanly.
  {
    auto takenHero = WorldNpcIdContract::takeNpc(wobj, hero);
    CHECK(world->player()==nullptr);
    CHECK(takenHero != nullptr);
    CHECK(WorldNpcIdContract::npcTiersRebuild(wobj));
    CHECK(WorldNpcIdContract::npcPoliciesRebuild(wobj));
    CHECK(!WorldNpcIdContract::npcCellsDirty(wobj));
    WorldNpcIdContract::updateSimTiersBeforeTick(wobj);
    WorldNpcIdContract::updateNpcPolicies(wobj, nullptr, camOrigin);
    CHECK(!WorldNpcIdContract::npcTiersRebuild(wobj));
    CHECK(!WorldNpcIdContract::npcPoliciesRebuild(wobj));
    assertCellsAndDispatchParity(*world, false);
    takenHero.reset();
  }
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
    testRuntimeNpcIdO1OutsideSave(gothic);
    testIncrementalAddNpcContract(gothic);
    testIncrementalTakeNpcAndChurnContract(gothic);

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
