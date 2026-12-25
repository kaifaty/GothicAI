// Headless contract test and 10k+ before/after visit-count & timing comparison
// for WorldObjects::syncDeferredAnimation() (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "resources.h"
#include "settings.h"
#include "world/animationlod.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

struct WorldDeferredAnimContract final {
  static WorldObjects& wobj(World& w) noexcept { return w.wobj; }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj; }

  static size_t deferredCount(const WorldObjects& wo) noexcept {
    return wo.deferredAnimations.size();
    }
  static size_t pendingChangeCount(const WorldObjects& wo) noexcept {
    return wo.deferredAnimChanges.size();
    }
  static const std::vector<Npc*>& deferredList(const WorldObjects& wo) noexcept {
    return wo.deferredAnimations;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept {
    return wo.npcArr;
    }

  static uint64_t pendingDt(const Npc& n) noexcept { return n.actorAnimation.pending; }
  static bool     inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }
  static uint64_t orderSeq(const Npc& n) noexcept { return n.npcOrderSeq; }
  static uint32_t deferredIdx(const Npc& n) noexcept { return n.deferredAnimIdx; }
  static uint32_t nativePoseSlot(const Npc& n) noexcept { return n.nativePoseSlot; }
  static bool     societyPoseSuspended(const Npc& n) noexcept { return n.societyPoseSuspended; }
  static bool     societySleeping(const Npc& n) noexcept { return n.societySleeping; }
  static const Npc* farOpponent(const Npc& n) noexcept { return n.farOpponent; }
  static uint32_t ragdollPrepareIdx(const Npc& n) noexcept { return n.ragdollPrepareIdx; }
  static bool     canParkRagdollPrepare(const Npc& n) { return n.canParkRagdollPrepare(); }
  static uint32_t societyDispatchIndex(const Npc& n) noexcept { return n.societyDispatchIndex; }

  static const std::vector<size_t>& nativePoseIndices(const WorldObjects& wo) noexcept {
    return wo.nativePoseIndices;
    }
  static const std::vector<Npc*>& ragdollPrepareNpcs(const WorldObjects& wo) noexcept {
    return wo.ragdollPrepareNpcs;
    }
  static bool ragdollPrepareOrderDirty(const WorldObjects& wo) noexcept {
    return wo.ragdollPrepareOrderDirty;
    }
  static bool npcDispatchDirty(const WorldObjects& wo) noexcept { return wo.npcDispatchDirty; }
  static bool poseDispatchDirty(const WorldObjects& wo) noexcept { return wo.poseDispatchDirty; }
  static bool nativePoseOrderDirty(const WorldObjects& wo) noexcept { return wo.nativePoseOrderDirty; }
  static void setNativePoseIterDepth(WorldObjects& wo, uint32_t d) noexcept { wo.nativePoseIterDepth = d; }
  static void invalidateNpcOrder(WorldObjects& wo) { wo.invalidateNpcOrder(); }
  static void refreshSocietyDispatch(WorldObjects& wo) { wo.refreshSocietyDispatch(); }
  static void refreshSocietyPoseDispatch(WorldObjects& wo) { wo.refreshSocietyPoseDispatch(); }
  static void updateSocietyDispatch(WorldObjects& wo, Npc& npc) { wo.updateSocietyDispatch(npc); }
  static void setSocietySleeping(WorldObjects& wo, Npc& npc, bool sleeping) {
    npc.societySleeping = sleeping;
    wo.updateSocietyDispatch(npc);
    }
  static void setSocietyPoseSuspended(WorldObjects& wo, Npc& npc, bool suspended) {
    npc.societyPoseSuspended = suspended;
    wo.updateSocietyDispatch(npc);
    }
  static void setFarOpponent(WorldObjects& wo, Npc& npc, Npc* opponent) {
    npc.farOpponent = opponent;
    wo.updateSocietyDispatch(npc);
    }

  static void updateSimTiersBeforeTick(WorldObjects& wo) { wo.updateSimTiers(true); }

  static void setSyncOrderProbe(WorldObjects& wo, std::vector<uint64_t>* probe) noexcept {
    wo.deferredSyncOrderProbe = probe;
    }

  static bool makeAnimLodView(const WorldObjects& wo, AnimationLod::View& out) {
    return wo.makeAnimationLodView(out);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static size_t baselineFullPrepareRagdolls(WorldObjects& wo) {
    wo.refreshSocietyDispatch();
    size_t visited = 0;
    for(size_t word = 0; word < wo.nativeNpcMask.size(); ++word) {
      uint64_t bits = wo.nativeNpcMask[word];
      while(bits != 0) {
        const auto idx = word * 64 + size_t(std::countr_zero(bits));
        bits &= bits - 1;
        ++visited;
        wo.npcArr[idx]->prepareRagdollAndLiving();
        }
      }
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sink = visited;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    return sink;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineFullPoseScan(const WorldObjects& wo, std::vector<size_t>& out) {
    out.clear();
    for(size_t i = 0; i < wo.npcArr.size(); ++i)
      if(!wo.npcArr[i]->societyPoseSuspended && !wo.npcArr[i]->farOpponent)
        out.push_back(i);
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sink = out.size();
    (void)sink;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static std::pair<size_t, size_t> baselineFullScan(WorldObjects& wo) {
    size_t visited = 0;
    size_t updated = 0;
    for(auto& npc : wo.npcArr) {
      ++visited;
      if(npc->hasDeferredAnimation()) {
        ++updated;
        npc->updateAnimation(0);
        }
      }
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sinkVisited = visited;
    volatile size_t sinkUpdated = updated;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const size_t outVisited = sinkVisited;
    const size_t outUpdated = sinkUpdated;
    return {outVisited, outUpdated};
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

Tempest::Vec3 findFarOutsidePosition(WorldObjects& wobj, Npc& probeNpc, const Tempest::Vec3& camOrigin) {
  const Tempest::Vec3 savedPos = probeNpc.position();
  AnimationLod::View  view;
  CHECK(WorldDeferredAnimContract::makeAnimLodView(wobj, view));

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

void assertDeferredInvariants(const WorldObjects& wobj) {
  const auto& arr  = WorldDeferredAnimContract::npcArr(wobj);
  const auto& list = WorldDeferredAnimContract::deferredList(wobj);
  CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);

  for(size_t i = 0; i < arr.size(); ++i) {
    const Npc& n = *arr[i];
    CHECK(WorldDeferredAnimContract::inNpcArr(n));
    if(i > 0)
      CHECK(WorldDeferredAnimContract::orderSeq(*arr[i - 1]) < WorldDeferredAnimContract::orderSeq(n));
    if(n.hasDeferredAnimation()) {
      const uint32_t idx = WorldDeferredAnimContract::deferredIdx(n);
      CHECK(idx < list.size());
      if(idx < list.size())
        CHECK(list[idx] == &n);
      } else {
      CHECK(WorldDeferredAnimContract::deferredIdx(n) == uint32_t(-1));
      }
    }

  for(size_t j = 0; j < list.size(); ++j) {
    const Npc* p = list[j];
    CHECK(p != nullptr);
    if(p == nullptr)
      continue;
    CHECK(WorldDeferredAnimContract::inNpcArr(*p));
    CHECK(p->hasDeferredAnimation());
    CHECK(WorldDeferredAnimContract::deferredIdx(*p) == uint32_t(j));
    }
  }

std::vector<Npc*> expectedOrderFromArr(const WorldObjects& wobj) {
  const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
  std::vector<Npc*> out;
  for(const auto& up : arr) {
    if(up->hasDeferredAnimation())
      out.push_back(up.get());
    }
  return out;
  }

std::vector<uint64_t> expectedOrderSeqFromArr(const WorldObjects& wobj) {
  const auto&           arr = WorldDeferredAnimContract::npcArr(wobj);
  std::vector<uint64_t> out;
  for(const auto& up : arr) {
    if(up->hasDeferredAnimation())
      out.push_back(WorldDeferredAnimContract::orderSeq(*up));
    }
  return out;
  }

struct DeferredSyncOrderProbeGuard final {
  WorldObjects&         wobj;
  std::vector<uint64_t> actualOrder;

  explicit DeferredSyncOrderProbeGuard(WorldObjects& wo) : wobj(wo) {
    WorldDeferredAnimContract::setSyncOrderProbe(wobj, &actualOrder);
    }
  ~DeferredSyncOrderProbeGuard() {
    WorldDeferredAnimContract::setSyncOrderProbe(wobj, nullptr);
    }
  DeferredSyncOrderProbeGuard(const DeferredSyncOrderProbeGuard&)            = delete;
  DeferredSyncOrderProbeGuard& operator=(const DeferredSyncOrderProbeGuard&) = delete;
  };

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  double totalMs  = 0.0;
  };

TimingStats summarizeTimings(std::vector<double>& samplesUs) {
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

void testCorrectnessAndSaveLoad(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldDeferredAnimContract::wobj(*world);
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);

  constexpr size_t kInitialCount = 64;
  std::vector<Npc*> npcs;
  npcs.reserve(kInitialCount);
  for(size_t i = 0; i < kInitialCount; ++i) {
    auto* n = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f + float(i) * 10.f, 0.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  CHECK(npcs.size() == kInitialCount);
  if(npcs.size() != kInitialCount)
    return;

  const Tempest::Vec3 farPos = findFarOutsidePosition(wobj, *npcs[0], camOrigin);
  for(size_t i = 0; i < npcs.size(); ++i) {
    npcs[i]->setPosition(farPos + Tempest::Vec3{float(i % 8), 0.f, float(i / 8)});
    npcs[i]->updateTransform();
    }
  session->tick(16);
  for(Npc* n : npcs)
    CHECK(n->processPolicy() == NpcProcessPolicy::AiFar2);

  assertDeferredInvariants(wobj);

  // 1a. Order preservation with mixed deferral APIs in scrambled call order.
  {
    const size_t scramble[] = {44, 5, 62, 1, 29, 17};
    npcs[44]->deferAnimation(16);
    npcs[5]->deferDistantAnimation(24, world->tickCount());
    npcs[62]->deferSocietyAnimation(32);
    npcs[1]->deferAnimation(16);
    npcs[29]->deferAnimation(16);
    npcs[17]->deferDistantAnimation(16, world->tickCount());

    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == sizeof(scramble) / sizeof(scramble[0]));
    assertDeferredInvariants(wobj);

    const auto expected     = expectedOrderFromArr(wobj);
    const auto expectedSeqs = expectedOrderSeqFromArr(wobj);
    CHECK(expected.size() == 6);
    CHECK(expectedSeqs.size() == 6);

    {
      DeferredSyncOrderProbeGuard probeGuard(wobj);
      wobj.syncDeferredAnimation();
      CHECK(probeGuard.actualOrder == expectedSeqs);
      CHECK(std::is_sorted(probeGuard.actualOrder.begin(), probeGuard.actualOrder.end()));
    }
    CHECK(wobj.lastDeferredSyncVisited() == 6);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    assertDeferredInvariants(wobj);
    for(const auto& up : WorldDeferredAnimContract::npcArr(wobj)) {
      CHECK(!up->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*up) == 0);
      }
  }

  // 1b. Order preservation across addNpc, takeNpc, and updateSimTiers(true) sorting npcArr.
  {
    hero->handle().id = -1000000;
    for(size_t i = 0; i < npcs.size(); ++i)
      npcs[i]->handle().id = int32_t(10000 - i);

    auto takenMid = wobj.takeNpc(npcs[30]);
    CHECK(takenMid != nullptr);
    CHECK(!WorldDeferredAnimContract::inNpcArr(*takenMid));
    takenMid.reset();

    auto* addedHi = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{2.f, 0.f, 2.f});
    auto* addedLo = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{4.f, 0.f, 4.f});
    CHECK(addedHi != nullptr && addedLo != nullptr);
    if(addedHi != nullptr && addedLo != nullptr) {
      addedHi->setProcessPolicy(NpcProcessPolicy::AiFar2);
      addedLo->setProcessPolicy(NpcProcessPolicy::AiFar2);
      addedHi->handle().id = 15000;
      addedLo->handle().id = 50;
      }

    WorldDeferredAnimContract::updateSimTiersBeforeTick(wobj);
    assertDeferredInvariants(wobj);

    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    CHECK(arr.size() >= 65);
    for(size_t i = 1; i < arr.size(); ++i)
      CHECK(arr[i - 1]->handle().id <= arr[i]->handle().id);

    // Defer sparse indices in reverse npcArr order.
    const size_t picks[] = {arr.size() - 1, arr.size() - 11, arr.size() / 2, 12, 2};
    for(size_t idx : picks)
      arr[idx]->deferAnimation(16);

    const auto expected     = expectedOrderFromArr(wobj);
    const auto expectedSeqs = expectedOrderSeqFromArr(wobj);
    CHECK(expected.size() == 5);
    CHECK(expectedSeqs.size() == 5);

    {
      DeferredSyncOrderProbeGuard probeGuard(wobj);
      wobj.syncDeferredAnimation();
      CHECK(probeGuard.actualOrder == expectedSeqs);
      CHECK(std::is_sorted(probeGuard.actualOrder.begin(), probeGuard.actualOrder.end()));
    }
    CHECK(wobj.lastDeferredSyncVisited() == 5);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    assertDeferredInvariants(wobj);
  }

  // 1c. Parallel Workers::parallelFor deferral via wobj.updateAnimation(dt).
  {
    AnimationLod::View view;
    CHECK(WorldDeferredAnimContract::makeAnimLodView(wobj, view));
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    for(const auto& up : arr) {
      if(up->isPlayer())
        continue;
      up->setProcessPolicy(NpcProcessPolicy::AiFar2);
      CHECK(!view.visible(*up));
      CHECK(!view.nearCamera(*up));
      }

    for(int step = 0; step < 4 && WorldDeferredAnimContract::deferredCount(wobj) < 16; ++step)
      wobj.updateAnimation(16);

    const size_t parallelDeferred = WorldDeferredAnimContract::deferredCount(wobj);
    CHECK(parallelDeferred >= 16);
    CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
    assertDeferredInvariants(wobj);

    const auto expected     = expectedOrderFromArr(wobj);
    const auto expectedSeqs = expectedOrderSeqFromArr(wobj);
    CHECK(expected.size() == parallelDeferred);
    CHECK(expectedSeqs.size() == parallelDeferred);

    {
      DeferredSyncOrderProbeGuard probeGuard(wobj);
      wobj.syncDeferredAnimation();
      CHECK(probeGuard.actualOrder == expectedSeqs);
      CHECK(std::is_sorted(probeGuard.actualOrder.begin(), probeGuard.actualOrder.end()));
    }
    CHECK(wobj.lastDeferredSyncVisited() == parallelDeferred);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    assertDeferredInvariants(wobj);
    for(const auto& up : arr) {
      CHECK(!up->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*up) == 0);
      }
  }

  // 2. Re-queuing / multiple deferrals on the same NPC.
  {
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    Npc* target = arr[3].get();
    target->deferAnimation(16);
    target->deferAnimation(32);
    target->deferSocietyAnimation(16);

    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 1);
    CHECK(WorldDeferredAnimContract::deferredList(wobj)[0] == target);
    CHECK(WorldDeferredAnimContract::pendingDt(*target) == uint64_t(64));
    assertDeferredInvariants(wobj);

    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 1);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    CHECK(!target->hasDeferredAnimation());
    CHECK(WorldDeferredAnimContract::pendingDt(*target) == uint64_t(0));
    CHECK(WorldDeferredAnimContract::deferredIdx(*target) == uint32_t(-1));

    // Re-defer after sync.
    target->deferAnimation(20);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 1);
    CHECK(WorldDeferredAnimContract::pendingDt(*target) == uint64_t(20));
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 1);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    CHECK(!target->hasDeferredAnimation());
  }

  // 3. takeNpc & removeNpc safety on deferred NPCs.
  {
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    CHECK(arr.size() >= 20);
    Npc* a = arr[2].get();
    Npc* b = arr[4].get();
    Npc* c = arr[6].get();
    Npc* d = arr[8].get();
    Npc* e = arr[10].get();
    Npc* f = arr[12].get();
    Npc* x = arr[14].get();
    Npc* y = arr[16].get();

    for(Npc* p : {a, b, c, d, e, f})
      p->deferAnimation(16);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 6);

    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(WorldDeferredAnimContract::nativePoseSlot(*b) != uint32_t(-1));

    auto takenB = wobj.takeNpc(b);
    CHECK(takenB != nullptr);
    if(takenB != nullptr) {
      CHECK(!WorldDeferredAnimContract::inNpcArr(*takenB));
      CHECK(WorldDeferredAnimContract::deferredIdx(*takenB) == uint32_t(-1));
      CHECK(WorldDeferredAnimContract::nativePoseSlot(*takenB) == uint32_t(-1));
      CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*takenB) == uint32_t(-1));
      CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
      // Out-of-npcArr NPC passed to updateSocietyDispatch after rebuild must safely no-op.
      WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
      const auto poseCountBefore = WorldDeferredAnimContract::nativePoseIndices(wobj).size();
      WorldDeferredAnimContract::updateSocietyDispatch(wobj, *takenB);
      CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() == poseCountBefore);
      CHECK(WorldDeferredAnimContract::nativePoseSlot(*takenB) == uint32_t(-1));
      takenB.reset();
      }
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 5);

    wobj.removeNpc(*d);
    CHECK(!WorldDeferredAnimContract::inNpcArr(*d));
    CHECK(WorldDeferredAnimContract::deferredIdx(*d) == uint32_t(-1));
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 4);

    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 4);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    for(Npc* p : {a, c, e, f}) {
      CHECK(!p->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*p) == 0);
      }
    assertDeferredInvariants(wobj);

    // Removing all deferred NPCs leaves syncDeferredAnimation visiting 0.
    x->deferAnimation(16);
    y->deferSocietyAnimation(24);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 2);
    auto takenX = wobj.takeNpc(x);
    CHECK(takenX != nullptr);
    takenX.reset();
    wobj.removeNpc(*y);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 0);
    assertDeferredInvariants(wobj);
  }

  // 4. World save/load reset invariance.
  {
    const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
    CHECK(arr.size() >= 10);
    arr[1]->deferAnimation(16);
    arr[3]->deferDistantAnimation(20, world->tickCount());
    arr[5]->deferSocietyAnimation(24);
    arr[7]->deferAnimation(32);
    arr[9]->deferAnimation(16);
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 5);

    std::vector<modkit::EntityId> savedIds;
    savedIds.reserve(arr.size());
    for(const auto& up : arr)
      savedIds.push_back(up->entityId());

    std::vector<uint8_t> saveBytes;
    {
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "DeferredAnim Contract Save", emptyThumb);
    }
    CHECK(!saveBytes.empty());
    CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
    CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
    for(const auto& up : arr) {
      CHECK(!up->hasDeferredAnimation());
      CHECK(WorldDeferredAnimContract::pendingDt(*up) == 0);
      }

    const uint32_t savedNpcCount = world->npcCount();
    session.reset();

    {
      Tempest::MemReader reader(saveBytes);
      Serialize          fin(reader);
      auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
      CHECK(reloaded->world() != nullptr);
      CHECK(reloaded->player() != nullptr);
      if(reloaded->world() != nullptr) {
        auto* rw = reloaded->world();
        auto& rwo = WorldDeferredAnimContract::wobj(*rw);
        CHECK(rw->npcCount() == savedNpcCount);
        CHECK(WorldDeferredAnimContract::deferredCount(rwo) == 0);
        CHECK(WorldDeferredAnimContract::pendingChangeCount(rwo) == 0);
        CHECK(rwo.lastDeferredSyncVisited() == 0);
        assertDeferredInvariants(rwo);
        for(size_t i = 0; i < savedIds.size(); ++i) {
          if(savedIds[i].valid())
            CHECK(rw->findNpcByEntityId(savedIds[i]) != nullptr);
          }
        // Verify deferred tracking remains functional after load.
        const auto& rarr = WorldDeferredAnimContract::npcArr(rwo);
        CHECK(rarr.size() >= 2);
        if(rarr.size() >= 2) {
          rarr[1]->deferAnimation(16);
          CHECK(WorldDeferredAnimContract::deferredCount(rwo) == 1);
          rwo.syncDeferredAnimation();
          CHECK(rwo.lastDeferredSyncVisited() == 1);
          CHECK(WorldDeferredAnimContract::deferredCount(rwo) == 0);
          }
        }
    }
  }
  }

void test10kScaleAndBenchmark(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldDeferredAnimContract::wobj(*world);
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);

  Npc* probe = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  CHECK(probe != nullptr);
  if(probe == nullptr)
    return;
  const Tempest::Vec3 farPos = findFarOutsidePosition(wobj, *probe, camOrigin);
  probe->setPosition(farPos);
  probe->updateTransform();
  probe->setProcessPolicy(NpcProcessPolicy::AiFar2);

  constexpr size_t kTargetTotalNpcs = 10001;
  while(wobj.npcCount() < kTargetTotalNpcs) {
    const size_t idx = wobj.npcCount();
    const float  dx  = float(idx % 10);
    const float  dz  = float((idx / 10) % 10);
    Npc*         n   = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{dx, 0.f, dz});
    if(n == nullptr) {
      CHECK(n != nullptr);
      return;
      }
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }

  const size_t totalNpcs = wobj.npcCount();
  CHECK(totalNpcs >= 10000);
  WorldDeferredAnimContract::updateSimTiersBeforeTick(wobj);
  const auto& arr = WorldDeferredAnimContract::npcArr(wobj);
  std::vector<Npc*> nonPlayerNpcs;
  nonPlayerNpcs.reserve(arr.size());
  for(size_t i = 0; i < arr.size(); ++i) {
    if(!arr[i]->isPlayer()) {
      arr[i]->setProcessPolicy(NpcProcessPolicy::AiFar2);
      nonPlayerNpcs.push_back(arr[i].get());
      }
    }
  CHECK(nonPlayerNpcs.size() >= 10000);
  assertDeferredInvariants(wobj);

  // 1. Empty queue at 10k+ scale.
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);

  // 2. Clear via updateAnimation(), Npc::syncDeferredAnimation(), and catchUpAnimation() at 10k+ scale.
  for(Npc* p : nonPlayerNpcs)
    p->deferAnimation(16);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == nonPlayerNpcs.size());

  for(Npc* p : nonPlayerNpcs)
    p->updateAnimation(0);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);

  for(size_t i = 0; i < 16 && i < nonPlayerNpcs.size(); ++i)
    nonPlayerNpcs[i]->deferAnimation(16);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 16);
  for(size_t i = 0; i < 16 && i < nonPlayerNpcs.size(); ++i)
    nonPlayerNpcs[i]->syncDeferredAnimation();
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);

  // catchUpAnimation() clear when camera moves near all deferred 10k+ NPCs.
  wobj.updateAnimation(16);
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) > 0);
  configureHeadlessCamera(*session, farPos + Tempest::Vec3{0.f, 100.f, 0.f});
  wobj.catchUpAnimation();
  CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
  CHECK(WorldDeferredAnimContract::pendingChangeCount(wobj) == 0);
  wobj.syncDeferredAnimation();
  CHECK(wobj.lastDeferredSyncVisited() == 0);
  configureHeadlessCamera(*session, camOrigin);
  assertDeferredInvariants(wobj);

  // 3. 10k+ Before/After Visit-Count & Comparable Timing Comparison.
  using Clock = std::chrono::steady_clock;
  constexpr size_t kWarmupRounds = 10;
  constexpr size_t kBenchRounds  = 200;
  constexpr size_t kSparseK      = 64;

  std::vector<Npc*> sparseTargets;
  sparseTargets.reserve(kSparseK);
  const size_t stride = nonPlayerNpcs.size() / kSparseK;
  for(size_t k = 0; k < kSparseK; ++k)
    sparseTargets.push_back(nonPlayerNpcs[k * stride]);

  // Warmup.
  for(size_t r = 0; r < kWarmupRounds; ++r) {
    const auto [bv, bu] = WorldDeferredAnimContract::baselineFullScan(wobj);
    CHECK(bv == totalNpcs && bu == 0);
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == 0);

    for(Npc* p : sparseTargets)
      p->deferAnimation(16);
    const auto [sv, su] = WorldDeferredAnimContract::baselineFullScan(wobj);
    CHECK(sv == totalNpcs && su == kSparseK);
    for(Npc* p : sparseTargets)
      p->deferAnimation(16);
    wobj.syncDeferredAnimation();
    CHECK(wobj.lastDeferredSyncVisited() == kSparseK);
    }

  // Empty queue (N >= 10000, K = 0).
  std::vector<double> emptyBeforeUs;
  std::vector<double> emptyAfterUs;
  emptyBeforeUs.reserve(kBenchRounds);
  emptyAfterUs.reserve(kBenchRounds);

  for(size_t r = 0; r < kBenchRounds; ++r) {
    auto runBefore = [&]() {
      const auto t0       = Clock::now();
      const auto [bv, bu] = WorldDeferredAnimContract::baselineFullScan(wobj);
      const auto t1       = Clock::now();
      CHECK(bv == totalNpcs);
      CHECK(bu == 0);
      emptyBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    auto runAfter = [&]() {
      const auto t0 = Clock::now();
      wobj.syncDeferredAnimation();
      const auto t1 = Clock::now();
      CHECK(wobj.lastDeferredSyncVisited() == 0);
      emptyAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    if((r & 1u) == 0u) {
      runBefore();
      runAfter();
      } else {
      runAfter();
      runBefore();
      }
    }

  const TimingStats emptyBeforeStats = summarizeTimings(emptyBeforeUs);
  const TimingStats emptyAfterStats  = summarizeTimings(emptyAfterUs);
  std::printf("BENCH empty_queue N=%zu K=0 rounds=%zu "
              "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f before_total_ms=%.3f "
              "after_visited=0 after_median_us=%.3f after_p95_us=%.3f after_total_ms=%.3f\n",
              totalNpcs, kBenchRounds,
              totalNpcs, emptyBeforeStats.medianUs, emptyBeforeStats.p95Us, emptyBeforeStats.totalMs,
              emptyAfterStats.medianUs, emptyAfterStats.p95Us, emptyAfterStats.totalMs);

  // Non-empty sparse queue (N >= 10000, K = 64).
  std::vector<double> sparseBeforeUs;
  std::vector<double> sparseAfterUs;
  sparseBeforeUs.reserve(kBenchRounds);
  sparseAfterUs.reserve(kBenchRounds);

  for(size_t r = 0; r < kBenchRounds; ++r) {
    auto runBefore = [&]() {
      for(Npc* p : sparseTargets)
        p->deferAnimation(16);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == kSparseK);
      const auto t0       = Clock::now();
      const auto [sv, su] = WorldDeferredAnimContract::baselineFullScan(wobj);
      const auto t1       = Clock::now();
      CHECK(sv == totalNpcs);
      CHECK(su == kSparseK);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
      for(Npc* p : sparseTargets)
        CHECK(!p->hasDeferredAnimation());
      sparseBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    auto runAfter = [&]() {
      for(Npc* p : sparseTargets)
        p->deferAnimation(16);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == kSparseK);
      const auto t0 = Clock::now();
      wobj.syncDeferredAnimation();
      const auto t1 = Clock::now();
      CHECK(wobj.lastDeferredSyncVisited() == kSparseK);
      CHECK(WorldDeferredAnimContract::deferredCount(wobj) == 0);
      for(Npc* p : sparseTargets)
        CHECK(!p->hasDeferredAnimation());
      sparseAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    if((r & 1u) == 0u) {
      runBefore();
      runAfter();
      } else {
      runAfter();
      runBefore();
      }
    }

  const TimingStats sparseBeforeStats = summarizeTimings(sparseBeforeUs);
  const TimingStats sparseAfterStats  = summarizeTimings(sparseAfterUs);
  std::printf("BENCH sparse_queue N=%zu K=%zu rounds=%zu "
              "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f before_total_ms=%.3f "
              "after_visited=%zu after_median_us=%.3f after_p95_us=%.3f after_total_ms=%.3f\n",
              totalNpcs, kSparseK, kBenchRounds,
              totalNpcs, sparseBeforeStats.medianUs, sparseBeforeStats.p95Us, sparseBeforeStats.totalMs,
              kSparseK, sparseAfterStats.medianUs, sparseAfterStats.p95Us, sparseAfterStats.totalMs);

  // 4. Incremental WorldObjects::refreshSocietyPoseDispatch() correctness, re-entrancy & 10k+ A/B/B/A benchmark.
  auto assertNativePoseInvariants = [&](const WorldObjects& wo) {
    CHECK(!WorldDeferredAnimContract::npcDispatchDirty(wo));
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wo));
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wo));
    const auto& actual = WorldDeferredAnimContract::nativePoseIndices(wo);
    std::vector<size_t> expected;
    WorldDeferredAnimContract::baselineFullPoseScan(wo, expected);
    CHECK(actual == expected);
    for(size_t k = 1; k < actual.size(); ++k)
      CHECK(actual[k - 1] < actual[k]);
    const auto& npcs = WorldDeferredAnimContract::npcArr(wo);
    for(size_t i = 0; i < npcs.size(); ++i) {
      const Npc& n = *npcs[i];
      const bool want = !WorldDeferredAnimContract::societyPoseSuspended(n) &&
                        WorldDeferredAnimContract::farOpponent(n) == nullptr;
      const uint32_t slot = WorldDeferredAnimContract::nativePoseSlot(n);
      if(want) {
        CHECK(slot < actual.size() && actual[slot] == i);
        } else {
        CHECK(slot == uint32_t(-1));
        }
      }
    };

  // 4a. Inline build inside refreshSocietyDispatch() leaves nativePoseIndices ready without a second O(N) scan.
  WorldDeferredAnimContract::invalidateNpcOrder(wobj);
  CHECK(WorldDeferredAnimContract::npcDispatchDirty(wobj));
  CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
  WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
  assertNativePoseInvariants(wobj);

  // 4b. No-op updateSocietyDispatch() churn (e.g. walk-interval plan/finish) must not dirty pose dispatch.
  for(size_t i = 0; i < 32 && i < nonPlayerNpcs.size(); ++i)
    WorldDeferredAnimContract::updateSocietyDispatch(wobj, *nonPlayerNpcs[i]);
  CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
  CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));

  // 4c. Incremental suspend/resume (head, middle, tail, out-of-order, overlap with farOpponent, idempotency).
  {
    const size_t nCount = nonPlayerNpcs.size();
    Npc* nHead = nonPlayerNpcs[0];
    Npc* nMid  = nonPlayerNpcs[nCount / 2];
    const size_t actualTailIdx = WorldDeferredAnimContract::nativePoseIndices(wobj).back();
    Npc* nTail = arr[actualTailIdx].get();

    // Tail removal stays in order (no sort needed), and tail re-append also stays in order.
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nTail, true);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nTail, false);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    assertNativePoseInvariants(wobj);

    // Middle & head suspend + duplicate idempotent suspend.
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nMid, true);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, true);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, true);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    CHECK(WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    // Overlap: both societyPoseSuspended and farOpponent set; clearing only one keeps NPC excluded.
    WorldDeferredAnimContract::setFarOpponent(wobj, *nMid, nHead);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nMid, false);
    CHECK(WorldDeferredAnimContract::nativePoseSlot(*nMid) == uint32_t(-1));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    // Clearing farOpponent re-admits nMid; resume remaining in descending order.
    WorldDeferredAnimContract::setFarOpponent(wobj, *nMid, nullptr);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, false);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nHead, false);
    CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 4d. Re-entrancy protection during loopSparse (nativePoseIterDepth > 0):
  //     mutations must not alter nativePoseIndices mid-iteration and must recover cleanly afterwards.
  {
    const std::vector<size_t> frozenSnapshot = WorldDeferredAnimContract::nativePoseIndices(wobj);
    Npc* nA = nonPlayerNpcs[10];
    Npc* nB = nonPlayerNpcs[20];
    WorldDeferredAnimContract::setNativePoseIterDepth(wobj, 1);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nA, true);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);
    CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));

    WorldDeferredAnimContract::invalidateNpcOrder(wobj);
    WorldDeferredAnimContract::refreshSocietyDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);
    CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);
    CHECK(WorldDeferredAnimContract::poseDispatchDirty(wobj));
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nB, true);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj) == frozenSnapshot);

    WorldDeferredAnimContract::setNativePoseIterDepth(wobj, 0);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nA, false);
    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nB, false);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 4d2. Empty nativePoseIndices transition (all NPCs suspended -> empty -> resume 1 -> suspend 1 -> restore).
  {
    for(const auto& up : arr)
      WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *up, true);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).empty());
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nonPlayerNpcs[0], false);
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() == 1);
    assertNativePoseInvariants(wobj);

    WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nonPlayerNpcs[0], true);
    CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).empty());
    assertNativePoseInvariants(wobj);

    for(const auto& up : arr)
      WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *up, false);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 4e. 10k+ paired A/B/B/A microbenchmark: N >= 10000 NPCs with K = 256 active posed NPCs.
  {
    constexpr size_t kActivePoseK = 256;
    const size_t activeStride = std::max<size_t>(1, nonPlayerNpcs.size() / kActivePoseK);
    std::vector<Npc*> activePosed;
    std::vector<Npc*> suspendedPool;
    activePosed.reserve(kActivePoseK);
    suspendedPool.reserve(nonPlayerNpcs.size());
    for(size_t i = 0; i < nonPlayerNpcs.size(); ++i) {
      if((i % activeStride) == 0 && activePosed.size() < kActivePoseK) {
        activePosed.push_back(nonPlayerNpcs[i]);
        } else {
        WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *nonPlayerNpcs[i], true);
        suspendedPool.push_back(nonPlayerNpcs[i]);
        }
      }
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() >= kActivePoseK);
    CHECK(WorldDeferredAnimContract::nativePoseIndices(wobj).size() <= kActivePoseK + 4);

    std::vector<size_t> baselineOut;
    baselineOut.reserve(totalNpcs);
    std::vector<double> noopBeforeUs, noopAfterUs;
    std::vector<double> churnBeforeUs, churnAfterUs;
    noopBeforeUs.reserve(kBenchRounds);
    noopAfterUs.reserve(kBenchRounds);
    churnBeforeUs.reserve(kBenchRounds);
    churnAfterUs.reserve(kBenchRounds);

    // Scenario A: walk-interval / position churn (16 updateSocietyDispatch calls with unchanged pose flags).
    for(size_t r = 0; r < kBenchRounds; ++r) {
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        for(size_t u = 0; u < 16; ++u)
          WorldDeferredAnimContract::updateSocietyDispatch(wobj, *suspendedPool[(r * 16 + u) % suspendedPool.size()]);
        WorldDeferredAnimContract::baselineFullPoseScan(wobj, baselineOut);
        const auto t1 = Clock::now();
        CHECK(baselineOut == WorldDeferredAnimContract::nativePoseIndices(wobj));
        noopBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        for(size_t u = 0; u < 16; ++u)
          WorldDeferredAnimContract::updateSocietyDispatch(wobj, *suspendedPool[(r * 16 + u) % suspendedPool.size()]);
        WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
        const auto t1 = Clock::now();
        CHECK(!WorldDeferredAnimContract::poseDispatchDirty(wobj));
        CHECK(!WorldDeferredAnimContract::nativePoseOrderDirty(wobj));
        noopAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    // Scenario B: 8 pose-suspension transitions per frame (4 suspend + 4 resume, out of order).
    for(size_t r = 0; r < kBenchRounds; ++r) {
      const size_t aOff = (r * 4) % (activePosed.size() - 4);
      const size_t sOff = (r * 4) % (suspendedPool.size() - 4);
      auto toggleDownUp = [&]() {
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *activePosed[aOff + u], true);
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *suspendedPool[sOff + u], false);
        };
      auto restoreToggle = [&]() {
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *suspendedPool[sOff + u], true);
        for(size_t u = 0; u < 4; ++u)
          WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *activePosed[aOff + u], false);
        WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
        };
      auto runBefore = [&]() {
        toggleDownUp();
        const auto t0 = Clock::now();
        WorldDeferredAnimContract::baselineFullPoseScan(wobj, baselineOut);
        const auto t1 = Clock::now();
        churnBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        restoreToggle();
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        toggleDownUp();
        WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
        const auto t1 = Clock::now();
        churnAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        WorldDeferredAnimContract::baselineFullPoseScan(wobj, baselineOut);
        CHECK(baselineOut == WorldDeferredAnimContract::nativePoseIndices(wobj));
        restoreToggle();
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    const TimingStats noopBeforeStats  = summarizeTimings(noopBeforeUs);
    const TimingStats noopAfterStats   = summarizeTimings(noopAfterUs);
    const TimingStats churnBeforeStats = summarizeTimings(churnBeforeUs);
    const TimingStats churnAfterStats  = summarizeTimings(churnAfterUs);
    std::printf("BENCH pose_dispatch_noop_churn N=%zu K=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                totalNpcs, WorldDeferredAnimContract::nativePoseIndices(wobj).size(), kBenchRounds,
                noopBeforeStats.medianUs, noopBeforeStats.p95Us, noopAfterStats.medianUs, noopAfterStats.p95Us);
    std::printf("BENCH pose_dispatch_toggle_8 N=%zu K=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                totalNpcs, WorldDeferredAnimContract::nativePoseIndices(wobj).size(), kBenchRounds,
                churnBeforeStats.medianUs, churnBeforeStats.p95Us, churnAfterStats.medianUs, churnAfterStats.p95Us);

    // Restore suspended NPCs cleanly.
    for(Npc* p : suspendedPool)
      WorldDeferredAnimContract::setSocietyPoseSuspended(wobj, *p, false);
    WorldDeferredAnimContract::refreshSocietyPoseDispatch(wobj);
    assertNativePoseInvariants(wobj);
    }

  // 5. Active-set WorldObjects::prepareRagdolls() invariants, transitions & 10k+ paired A/B/B/A benchmark.
  {
    auto assertRagdollPrepareInvariants = [&](const WorldObjects& wo, bool requireSorted = true) {
      if(requireSorted)
        CHECK(!WorldDeferredAnimContract::ragdollPrepareOrderDirty(wo));
      const auto& list = WorldDeferredAnimContract::ragdollPrepareNpcs(wo);
      const bool checkOrder = !WorldDeferredAnimContract::ragdollPrepareOrderDirty(wo);
      for(size_t k = 0; k < list.size(); ++k) {
        CHECK(list[k] != nullptr);
        CHECK(WorldDeferredAnimContract::inNpcArr(*list[k]));
        CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*list[k]) == uint32_t(k));
        if(checkOrder && k > 0) {
          CHECK(WorldDeferredAnimContract::societyDispatchIndex(*list[k - 1]) <
                WorldDeferredAnimContract::societyDispatchIndex(*list[k]));
          }
        }
      const auto& npcs = WorldDeferredAnimContract::npcArr(wo);
      for(const auto& up : npcs) {
        const Npc& n = *up;
        const uint32_t idx = WorldDeferredAnimContract::ragdollPrepareIdx(n);
        if(!WorldDeferredAnimContract::canParkRagdollPrepare(n)) {
          CHECK(idx < list.size() && list[idx] == &n);
          }
        if(idx != uint32_t(-1)) {
          CHECK(idx < list.size() && list[idx] == &n);
          }
        }
      };

    // 5a. Ensure all non-player NPCs are Simplified so they self-park on prepareRagdolls().
    for(Npc* p : nonPlayerNpcs)
      p->setSimTier(NpcSimTier::Simplified);
    wobj.prepareRagdolls(); // first pass parks all eligible Simplified NPCs
    wobj.prepareRagdolls(); // second pass visits only non-parkable active NPCs (player)
    assertRagdollPrepareInvariants(wobj);
    const size_t baseActiveVisited = wobj.lastRagdollPrepareVisited();
    CHECK(baseActiveVisited <= 4);
    CHECK(WorldDeferredAnimContract::ragdollPrepareNpcs(wobj).size() == baseActiveVisited);

    // 5b. Tier promotion (Simplified -> Full -> Simplified) & logicalPhysics transitions.
    Npc* nFirst = nonPlayerNpcs[0];
    Npc* nMid   = nonPlayerNpcs[nonPlayerNpcs.size() / 2];
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nFirst) == uint32_t(-1));
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));

    // Promote out of order to verify deterministic ascending societyDispatchIndex sort.
    nMid->setSimTier(NpcSimTier::Full);
    nFirst->setSimTier(NpcSimTier::Full);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nFirst) != uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited + 2);
    CHECK(WorldDeferredAnimContract::ragdollPrepareNpcs(wobj).size() == baseActiveVisited + 2);

    // Logical physics parks even a Full-tier NPC on next prepareRagdolls(), and clearing logicalPhysics wakes it.
    nMid->setLogicalPhysics(true);
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj, false);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj, true);
    nMid->setLogicalPhysics(false);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj, true);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));

    // 5c. Sleep/wake via updateSocietyDispatch removes on sleep and re-admits on wake.
    WorldDeferredAnimContract::setSocietySleeping(wobj, *nMid, true);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited + 1);
    WorldDeferredAnimContract::setSocietySleeping(wobj, *nMid, false);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) != uint32_t(-1));
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited + 2);

    // Demote back to Simplified -> self-parks cleanly.
    nFirst->setSimTier(NpcSimTier::Simplified);
    nMid->setSimTier(NpcSimTier::Simplified);
    wobj.prepareRagdolls(); // runs once and self-parks both
    wobj.prepareRagdolls(); // steady-state visits only baseActiveVisited
    assertRagdollPrepareInvariants(wobj);
    CHECK(wobj.lastRagdollPrepareVisited() == baseActiveVisited);
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nFirst) == uint32_t(-1));
    CHECK(WorldDeferredAnimContract::ragdollPrepareIdx(*nMid) == uint32_t(-1));

    // 5d. Global physics-flag toggle triggers policy-stamp resync cleanly.
    {
      auto& physFlags = const_cast<Settings::PhysicsFlags&>(Settings::physicsFlags());
      const bool prevRagdoll = physFlags.ragdoll;
      physFlags.ragdoll = !prevRagdoll;
      wobj.prepareRagdolls();
      assertRagdollPrepareInvariants(wobj);
      physFlags.ragdoll = prevRagdoll;
      wobj.prepareRagdolls();
      assertRagdollPrepareInvariants(wobj);
      }

    // 5e. 10k+ paired A/B/B/A microbenchmark: N >= 10000 NPCs, K = 64 Full + rest Simplified parked.
    constexpr size_t kActiveRagdollK = 64;
    const size_t ragStride = std::max<size_t>(1, nonPlayerNpcs.size() / kActiveRagdollK);
    std::vector<Npc*> fullNpcs;
    fullNpcs.reserve(kActiveRagdollK);
    for(size_t k = 0; k < kActiveRagdollK; ++k) {
      Npc* p = nonPlayerNpcs[k * ragStride];
      p->setSimTier(NpcSimTier::Full);
      fullNpcs.push_back(p);
      }
    wobj.prepareRagdolls();
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    const size_t expectedActiveK = baseActiveVisited + kActiveRagdollK;
    CHECK(wobj.lastRagdollPrepareVisited() == expectedActiveK);

    std::vector<double> prepBeforeUs, prepAfterUs;
    prepBeforeUs.reserve(kBenchRounds);
    prepAfterUs.reserve(kBenchRounds);
    for(size_t r = 0; r < kBenchRounds; ++r) {
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        const size_t v = WorldDeferredAnimContract::baselineFullPrepareRagdolls(wobj);
        const auto t1 = Clock::now();
        CHECK(v == totalNpcs);
        prepBeforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        wobj.prepareRagdolls();
        const auto t1 = Clock::now();
        CHECK(wobj.lastRagdollPrepareVisited() == expectedActiveK);
        prepAfterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    const TimingStats prepBeforeStats = summarizeTimings(prepBeforeUs);
    const TimingStats prepAfterStats  = summarizeTimings(prepAfterUs);
    std::printf("BENCH prepare_ragdolls N=%zu K=%zu rounds=%zu "
                "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f "
                "after_visited=%zu after_median_us=%.3f after_p95_us=%.3f\n",
                totalNpcs, expectedActiveK, kBenchRounds,
                totalNpcs, prepBeforeStats.medianUs, prepBeforeStats.p95Us,
                expectedActiveK, prepAfterStats.medianUs, prepAfterStats.p95Us);

    for(Npc* p : fullNpcs)
      p->setSimTier(NpcSimTier::Simplified);
    wobj.prepareRagdolls();
    wobj.prepareRagdolls();
    assertRagdollPrepareInvariants(wobj);
    }
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_deferred_anim_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-deferred-anim-contract",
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

    testCorrectnessAndSaveLoad(gothic);
    test10kScaleAndBenchmark(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-deferred-anim-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-deferred-anim-contract: ALL PASSED\n");
  return 0;
  }
