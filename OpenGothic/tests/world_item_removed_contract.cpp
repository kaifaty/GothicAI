// Headless contract test and small/10k+ CI before/after benchmark for
// WorldObjects::onItemRemoved() tracked-NPC optimization (zero Gothic II files, zero GPU/window).

#include "commandline.h"
#include "game/bodycontroller.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/skeleton.h"
#include "gothic.h"
#include "resources.h"
#include "world/activityevents.h"
#include "world/aiqueue.h"
#include "world/animationlod.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <miniz.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

struct WorldItemRemovedContract final {
  static WorldObjects& wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static GameRules* swapGameRules(World& w, GameRules* next) noexcept {
    GameRules* prev = w.gameRules;
    w.gameRules     = next;
    return prev;
    }

  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept {
    return wo.npcArr;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcInvalid(const WorldObjects& wo) noexcept {
    return wo.npcInvalid;
    }
  static const std::vector<std::unique_ptr<Npc>>& npcRemoved(const WorldObjects& wo) noexcept {
    return wo.npcRemoved;
    }
  static const std::vector<Npc*>& worldItemRefNpcs(const WorldObjects& wo) noexcept {
    return wo.worldItemRefNpcs;
    }
  static const std::vector<std::unique_ptr<Item>>& itemArr(const WorldObjects& wo) noexcept {
    return wo.itemArr;
    }

  static std::unique_ptr<Npc> takeNpc(WorldObjects& wo, const Npc* ptr) {
    return wo.takeNpc(ptr);
    }

  static void sleepFarIdle(WorldObjects& wo, Npc& npc) {
    wo.sleepFarIdle(npc);
    }
  static void wakeFarIdle(WorldObjects& wo, Npc& npc) {
    wo.wakeFarIdle(npc);
    }
  static bool makeAnimLodView(const WorldObjects& wo, AnimationLod::View& out) {
    return wo.makeAnimationLodView(out);
    }

  static bool inNpcArr(const Npc& n) noexcept { return n.inNpcArr; }
  static uint32_t worldItemRefIdx(const Npc& n) noexcept { return n.worldItemRefIdx; }
  static bool societySleeping(const Npc& n) noexcept { return n.societySleeping; }
  static Item* simpleNativeItem(const Npc& n) noexcept { return n.simpleMovement.nativeItem; }

  static void setSimpleNativeItem(Npc& n, Item* it) {
    n.simpleMovement.nativeItem = it;
    n.syncWorldItemRefTracking();
    }

  static AiQueue& npcAiQueue(Npc& n) noexcept { return n.aiQueue; }
  static AiQueue& npcAiQueueOverlay(Npc& n) { return n.ensureAiQueueOverlay(); }
  static const AiQueue& npcAiQueue(const Npc& n) noexcept { return n.aiQueue; }
  static const AiQueue& npcAiQueueOverlay(const Npc& n) noexcept {
    static const AiQueue empty;
    return n.aiQueueOverlay ? *n.aiQueueOverlay : empty;
    }

  static void pushOverlayAction(Npc& n, AiQueue::AiAction&& act) {
    n.ensureAiQueueOverlay().pushBack(std::move(act), &n);
    n.syncWorldItemRefTracking();
    }

  static void nextAiAction(Npc& n, AiQueue& q, uint64_t dt) {
    n.nextAiAction(q, dt);
    }
  static void dropActivityCommand(Npc& n) {
    n.dropActivityCommand();
    }
  static void clearAiQueuesForBodyControl(Npc& n, bool clearOverlay) {
    n.clearAiQueuesForBodyControl(clearOverlay);
    }
  static void pushPhysicsNoiseState(Npc& n, AiQueue::AiAction&& act) {
    auto& pn = n.ensurePhysicsNoise();
    struct Guard final {
      bool& flag;
      bool prev;
      ~Guard() { flag = prev; }
      } guard{pn.noiseCallback, pn.noiseCallback};
    pn.noiseCallback = true;
    n.aiPush(std::move(act));
    }
  static AiQueue::AiAction popPhysicsNoiseState(Npc& n) {
    auto act = n.aiQueue.popPhysicsNoiseState();
    n.syncWorldItemRefTracking();
    return act;
    }
  static bool equipBestMeleeWeapon(Npc& n) {
    n.invent.equipBestMeleeWeapon(n);
    return n.invent.currentMeleeWeapon() != nullptr;
    }
  static void setGotoItemState(Npc& n, Item* it) {
    n.go2.set(it);
    }
  static void setActivityFlag(Npc& n, bool v) noexcept {
    n.activityCommands = v;
    }
  static void setActivityRecord(Npc& n, const ActivityEvents::Record* rec) noexcept {
    n.activityEvents.activity = rec;
    }
  static const AiQueue::AiAction* pendingSimpleGoTo(const Npc& n) noexcept {
    return n.pendingSimpleGoTo();
    }
  static void setNpcStateRaw(Npc& n, bool started) noexcept {
    n.aiState.started = started;
    }

  static void restoreTakenItem(WorldObjects& wo, std::unique_ptr<Item> taken, modkit::EntityId savedEntId) {
    Item* ptr = taken.get();
    if(ptr == nullptr)
      return;
    wo.itemArr.emplace_back(std::move(taken));
    ptr->itemArrIdx   = uint32_t(wo.itemArr.size() - 1);
    ptr->inWorldItems = true;
    wo.items.add(ptr);
    wo.trackUnenabledNonPlacedItem(*ptr);
    ptr->setEntityId(savedEntId);
    wo.registerItemEntity(*ptr);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static size_t baselineOnItemRemoved(WorldObjects& wo, const Item& itm) {
    size_t visited = 0;
    for(auto& i : wo.npcArr) {
      ++visited;
      i->onWldItemRemoved(itm);
      }
    wo.owner.rules().onWldItemRemoved(itm);
    std::atomic_signal_fence(std::memory_order_acq_rel);
    volatile size_t sinkVisited = visited;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    return sinkVisited;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static std::pair<std::unique_ptr<Item>, size_t> baselineTakeItem(WorldObjects& wo, Item& it) {
    for(auto& i : wo.itemArr) {
      if(i.get() == &it) {
        auto ret = std::move(i);
        const size_t slot    = size_t(&i - wo.itemArr.data());
        const size_t lastIdx = wo.itemArr.size() - 1;
        if(slot != lastIdx) {
          i = std::move(wo.itemArr[lastIdx]);
          i->itemArrIdx = uint32_t(slot);
          }
        wo.itemArr.pop_back();
        ret->itemArrIdx = uint32_t(-1);
        wo.items.del(ret.get());
        ret->inWorldItems = false;
        wo.untrackUnenabledNonPlacedItem(*ret);
        wo.unregisterItemEntity(*ret);
        ret->setEntityId({});
        ret->setPhysicsDisable();
        if(ret->isPlacedItem()) {
          for(auto& source : wo.placedItems) {
            if(source.item == ret.get()) {
              source.item = nullptr;
              break;
              }
            }
          ret->placedZenId   = uint32_t(-1);
          ret->placedAllowed = true;
          wo.placedItemCellsDirty = true;
          }
        const size_t visited = baselineOnItemRemoved(wo, *ret);
        return {std::move(ret), visited};
        }
      }
    return {nullptr, 0};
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

bool queueContainsItem(const AiQueue& q, const Item& itm) {
  AiQueue copy = q;
  const uint32_t before = copy.itemRefCount();
  copy.onWldItemRemoved(itm);
  return copy.itemRefCount() != before;
  }

void assertTrackingInvariants(const WorldObjects& wo) {
  const auto& arr  = WorldItemRemovedContract::npcArr(wo);
  const auto& inv  = WorldItemRemovedContract::npcInvalid(wo);
  const auto& rem  = WorldItemRemovedContract::npcRemoved(wo);
  const auto& refs = WorldItemRemovedContract::worldItemRefNpcs(wo);

  size_t expectedTracked = 0;
  for(const auto& up : arr) {
    CHECK(up != nullptr);
    if(up == nullptr)
      continue;
    const Npc& n    = *up;
    const bool in   = WorldItemRemovedContract::inNpcArr(n);
    const bool want = in && n.hasWorldItemRefs();
    const uint32_t idx = WorldItemRemovedContract::worldItemRefIdx(n);
    CHECK(in);
    CHECK((idx != uint32_t(-1)) == want);
    if(want) {
      ++expectedTracked;
      CHECK(idx < refs.size());
      if(idx < refs.size())
        CHECK(refs[idx] == &n);
      }
    }

  CHECK(refs.size() == expectedTracked);
  for(size_t j = 0; j < refs.size(); ++j) {
    const Npc* p = refs[j];
    CHECK(p != nullptr);
    if(p == nullptr)
      continue;
    CHECK(WorldItemRemovedContract::inNpcArr(*p));
    CHECK(p->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefIdx(*p) == uint32_t(j));
    }

  for(const auto& up : inv) {
    if(up == nullptr)
      continue;
    CHECK(!WorldItemRemovedContract::inNpcArr(*up));
    CHECK(WorldItemRemovedContract::worldItemRefIdx(*up) == uint32_t(-1));
    }
  for(const auto& up : rem) {
    if(up == nullptr)
      continue;
    CHECK(!WorldItemRemovedContract::inNpcArr(*up));
    CHECK(WorldItemRemovedContract::worldItemRefIdx(*up) == uint32_t(-1));
    }
  }

class SpyGameRules final : public GameRules {
  public:
    SpyGameRules(GameRules& innerRules, World& w)
      : inner(innerRules), world(w) {}

    size_t removedCalls = 0;
    const Item* lastRemoved = nullptr;
    std::function<void(const Item&)> onRemovedHook;

    size_t findSymbolIndex(std::string_view name) override { return inner.findSymbolIndex(name); }
    std::optional<size_t> findNpcInstance(std::string_view name) override { return inner.findNpcInstance(name); }
    std::optional<size_t> findItemInstance(std::string_view name) override { return inner.findItemInstance(name); }
    std::string_view symbolName(size_t id) override { return inner.symbolName(id); }
    ScriptFn findFunction(std::string_view name) override { return inner.findFunction(name); }
    int32_t intSymbol(std::string_view name, int32_t fallback) override { return inner.intSymbol(name, fallback); }
    std::optional<int32_t> intConstant(std::string_view name) const override { return inner.intConstant(name); }
    std::string_view stringSymbol(std::string_view name) override { return inner.stringSymbol(name); }
    const OwnSymbols* ownSymbols() const override { return inner.ownSymbols(); }
    Npc* directorNpc(std::string_view name) override { return inner.directorNpc(name); }
    std::string_view menuMain() const override { return inner.menuMain(); }
    bool isNpcInstance(size_t id) override { return inner.isNpcInstance(id); }
    std::shared_ptr<NpcRecord> npcRecord(size_t id) override { return inner.npcRecord(id); }
    size_t goldItemId() const override { return inner.goldItemId(); }
    std::string_view currencyName() const override { return inner.currencyName(); }
    uint32_t lockPickId() const override { return inner.lockPickId(); }

    std::shared_ptr<NpcRecord> createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind) override {
      return inner.createNpc(owner, instance, waypoint, kind);
      }
    uint32_t initializeInstanceNpc(Npc& npc, size_t instance) override {
      return inner.initializeInstanceNpc(npc, instance);
      }
    std::shared_ptr<NpcRecord> loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) override {
      return inner.loadNpc(fin, owner, kind);
      }
    std::shared_ptr<NpcRecord> cloneNpc(const NpcRecord& src, Npc& owner, uint32_t kind) override {
      return inner.cloneNpc(src, owner, kind);
      }
    const NpcRecord* lastLoadedNpcScratch() const override {
      return inner.lastLoadedNpcScratch();
      }
    void bindNpc(const std::shared_ptr<NpcRecord>& npc) override { inner.bindNpc(npc); }
    std::shared_ptr<NpcRecord> copyNpc(const std::shared_ptr<NpcRecord>& npc) override { return inner.copyNpc(npc); }
    void restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) override {
      inner.restoreNpc(dst, src, owner);
      }
    void detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) override { inner.detachNpc(npc, owner); }
    Npc* findNpc(NpcRecord* npc) override { return inner.findNpc(npc); }
    std::shared_ptr<ItemRecord> createItem(Item& owner, size_t instance, uint32_t& kind) override {
      return inner.createItem(owner, instance, kind);
      }
    std::shared_ptr<ItemRecord> createItem(size_t instance) override { return inner.createItem(instance); }
    std::shared_ptr<ItemRecord> loadItem(Serialize& fin, Item& owner, uint32_t& kind) override {
      return inner.loadItem(fin, owner, kind);
      }
    std::shared_ptr<ItemRecord> cloneItem(const ItemRecord& src, Item& owner, uint32_t kind) override {
      return inner.cloneItem(src, owner, kind);
      }
    void attachItem(const std::shared_ptr<ItemRecord>& item, Item& owner) override { inner.attachItem(item, owner); }
    void setInstanceNPC(std::string_view name, Npc& npc) override { inner.setInstanceNPC(name, npc); }
    void setInstanceItem(Npc& holder, size_t itemId) override { inner.setInstanceItem(holder, itemId); }

    const AiState& aiState(ScriptFn id) override { return inner.aiState(id); }
    void invokeState(const std::shared_ptr<NpcRecord>& npc, const std::shared_ptr<NpcRecord>& other, const char* name) override {
      inner.invokeState(npc, other, name);
      }
    int invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) override {
      return inner.invokeState(npc, other, victim, fn);
      }
    const ActivityEvents::Record* eventActivity(ScriptFn init) override { return inner.eventActivity(init); }
    void runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) override {
      inner.runActivityGesture(npc, activity);
      }
    bool routineTimerDue(const Npc& npc, ScriptFn loop) const override { return inner.routineTimerDue(npc, loop); }
    std::optional<gtime> monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const override {
      return inner.monsterRoutineWindowEnd(npc, loop, now);
      }
    bool exchangeNpcRoutine(Npc& npc, std::string_view routineName) override {
      return inner.exchangeNpcRoutine(npc, routineName);
      }
    void invokeItem(Npc* npc, ScriptFn fn) override { inner.invokeItem(npc, fn); }
    void onUseItem(Npc& npc, Item& item) override { inner.onUseItem(npc, item); }
    void onEquipItem(Npc& npc, Item& item, bool equip) override { inner.onEquipItem(npc, item, equip); }
    int invokeCond(Npc& npc, std::string_view func) override { return inner.invokeCond(npc, func); }
    void invokePickLock(Npc& npc, int success, int brokenOpen) override { inner.invokePickLock(npc, success, brokenOpen); }
    void invokeRefreshAtInsert(Npc& npc) override { inner.invokeRefreshAtInsert(npc); }
    void invokeWorldTrigger(std::string_view fn) override { inner.invokeWorldTrigger(fn); }
    void useInteractive(const std::shared_ptr<NpcRecord>& npc, std::string_view func) override {
      inner.useInteractive(npc, func);
      }
    AiStateTraits aiStateTraits(ScriptFn init) const override { return inner.aiStateTraits(init); }
    ScriptFn playerPercAssessMagic() override { return inner.playerPercAssessMagic(); }
    const PerDist& percRanges() const override { return inner.percRanges(); }
    bool usesNativeQuietSound(ScriptFn fn) const override { return inner.usesNativeQuietSound(fn); }

    const GuildTraits& guildTraits() const override { return inner.guildTraits(); }
    const GuildRecord& guildVal() const override { return inner.guildVal(); }
    Attitude personAttitude(const Npc& a, const Npc& b) const override { return inner.personAttitude(a, b); }
    Attitude guildAttitude(const Npc& a, const Npc& b) const override { return inner.guildAttitude(a, b); }
    bool isFriendlyFire(const Npc& src, const Npc& dst) const override { return inner.isFriendlyFire(src, dst); }
    bool isGuildWolf(uint32_t guild) const override { return inner.isGuildWolf(guild); }
    bool isHumanGuild(uint32_t guild) const override { return inner.isHumanGuild(guild); }
    bool isBanditGuild(uint32_t guild) const override { return inner.isBanditGuild(guild); }
    std::string_view guildName(uint32_t guild) const override { return inner.guildName(guild); }

    DamageValue damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll = -1) override {
      return inner.damageValue(src, other, bullet, isSpell, spellDamage, mask, critRoll);
      }
    DamageValue damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) override {
      return inner.damageValueWithSpell(src, other, bullet, isSpell, spellDamage, mask, critRoll, spellId);
      }
    float meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) override {
      return inner.meleeMultiplier(speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
      }
    DamageValue damageFall(Npc& npc, float speed) override { return inner.damageFall(npc, speed); }
    int32_t vanillaChance(int32_t hitChance, float distance) override { return inner.vanillaChance(hitChance, distance); }
    Damage rangeDamageValue(Npc& npc) override { return inner.rangeDamageValue(npc); }
    int32_t damageTypeMask(Npc& npc) override { return inner.damageTypeMask(npc); }
    const FightTactic& fightAi(size_t tactic) override { return inner.fightAi(tactic); }
    float attackFinishDistance() override { return inner.attackFinishDistance(); }

    const SpellRecord& spellDesc(int32_t spellId) override { return inner.spellDesc(spellId); }
    const VisualFx* spellVfx(int32_t spellId) override { return inner.spellVfx(spellId); }
    PhysicalSpell physicalSpell(int32_t spellId) const override { return inner.physicalSpell(spellId); }
    std::string_view spellTag(int32_t spellId) const override { return inner.spellTag(spellId); }
    int32_t directRuneManaCost(int32_t spellId) override { return inner.directRuneManaCost(spellId); }
    int invokeMana(Npc& npc, Npc* target, int mana) override { return inner.invokeMana(npc, target, mana); }
    int invokeManaRelease(Npc& npc, Npc* target, int mana) override { return inner.invokeManaRelease(npc, target, mana); }
    void invokeSpell(Npc& npc, Npc* target, Item& item) override { inner.invokeSpell(npc, target, item); }
    CollideMask canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) override {
      return inner.canNpcCollideWithSpell(npc, shooter, spellId);
      }
    std::string_view spellCastAnim(Npc& npc, Item& item) override { return inner.spellCastAnim(npc, item); }
    int whirlwindDuration() override { return inner.whirlwindDuration(); }

    AiOuputPipe* openAiOuput() override { return inner.openAiOuput(); }
    AiOuputPipe* openDlgOuput(Npc& player, Npc& npc) override { return inner.openDlgOuput(player, npc); }
    std::vector<DlgChoice> dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc, const std::vector<uint32_t>& except, bool includeImp) override {
      return inner.dialogChoices(std::move(self), std::move(npc), except, includeImp);
      }
    void skipImportantInfos(Npc& npc, Npc& player) override { inner.skipImportantInfos(npc, player); }
    std::string_view messageFromSvm(std::string_view id, int voice) const override { return inner.messageFromSvm(id, voice); }
    std::string_view messageByName(std::string_view id) const override { return inner.messageByName(id); }
    uint32_t messageTime(std::string_view id) const override { return inner.messageTime(id); }
    std::string resolveOutputAudioCue(std::string_view id) const override { return inner.resolveOutputAudioCue(id); }
    void printCannotUseError(Npc& npc, int32_t attribute, int32_t value) override { inner.printCannotUseError(npc, attribute, value); }
    void printCannotCastError(Npc& npc, int32_t playerMagic, int32_t itemMagic) override { inner.printCannotCastError(npc, playerMagic, itemMagic); }
    void printCannotBuyError(Npc& npc) override { inner.printCannotBuyError(npc); }
    void printMobMissingItem(Npc& npc) override { inner.printMobMissingItem(npc); }
    void printMobAnotherIsUsing(Npc& npc) override { inner.printMobAnotherIsUsing(npc); }
    void printMobMissingKey(Npc& npc) override { inner.printMobMissingKey(npc); }
    void printMobMissingKeyOrLockpick(Npc& npc) override { inner.printMobMissingKeyOrLockpick(npc); }
    void printMobMissingLockpick(Npc& npc) override { inner.printMobMissingLockpick(npc); }
    void printMobTooFar(Npc& npc) override { inner.printMobTooFar(npc); }
    void printNothingToGet() override { inner.printNothingToGet(); }

    uint32_t rand(uint32_t max, const Npc* actor = nullptr) override { return inner.rand(max, actor); }
    std::string randomState(const Npc* actor) const override { return inner.randomState(actor); }
    void setSeed(uint32_t seed) override { inner.setSeed(seed); }
    void isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream) override { inner.isolateRandom(actor, seed, stream); }
    void clearIsolatedRandom() override { inner.clearIsolatedRandom(); }
    void releaseIsolatedRandom(const Npc* actor) override { inner.releaseIsolatedRandom(actor); }

    const FocusRecord& focusNorm() const override { return inner.focusNorm(); }
    const FocusRecord& focusMelee() const override { return inner.focusMelee(); }
    const FocusRecord& focusRange() const override { return inner.focusRange(); }
    const FocusRecord& focusMage() const override { return inner.focusMage(); }

    void tick(uint64_t dt) override { inner.tick(dt); }
    int npcDamDiveTime() override { return inner.npcDamDiveTime(); }
    float tradeValueMultiplier() const override { return inner.tradeValueMultiplier(); }
    float tradeBuyMultiplier() const override { return inner.tradeBuyMultiplier(); }
    BodyState schemeToBodystate(std::string_view scheme) override { return inner.schemeToBodystate(scheme); }
    int playerHotKeyScreenMap(Npc& player) override { return inner.playerHotKeyScreenMap(player); }
    void playerHotLamePotion(Npc& player) override { inner.playerHotLamePotion(player); }
    void playerHotLameHeal(Npc& player) override { inner.playerHotLameHeal(player); }

    void onWldItemRemoved(const Item& item) override {
      ++removedCalls;
      lastRemoved = &item;
      const auto& wo = WorldItemRemovedContract::wobj(world);
      assertTrackingInvariants(wo);
      for(const auto& up : WorldItemRemovedContract::npcArr(wo)) {
        CHECK(WorldItemRemovedContract::simpleNativeItem(*up) != &item);
        CHECK(!queueContainsItem(WorldItemRemovedContract::npcAiQueue(*up), item));
        CHECK(!queueContainsItem(WorldItemRemovedContract::npcAiQueueOverlay(*up), item));
        }
      for(const Npc* tracked : WorldItemRemovedContract::worldItemRefNpcs(wo)) {
        CHECK(WorldItemRemovedContract::simpleNativeItem(*tracked) != &item);
        CHECK(!queueContainsItem(WorldItemRemovedContract::npcAiQueue(*tracked), item));
        CHECK(!queueContainsItem(WorldItemRemovedContract::npcAiQueueOverlay(*tracked), item));
        }
      if(onRemovedHook)
        onRemovedHook(item);
      inner.onWldItemRemoved(item);
      }

    void fixNpcPosition(Npc& npc, float angle, float distanceBias) override {
      inner.fixNpcPosition(npc, angle, distanceBias);
      }
    void startupFloorForget(Npc& npc) override { inner.startupFloorForget(npc); }
    void startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) override {
      inner.startupFloorBeforeResetMove(npc, destination);
      }
    void startupFloorBeforeKeep(Npc& npc) override { inner.startupFloorBeforeKeep(npc); }
    std::array<int32_t, 3> storyNpcTypes() override { return inner.storyNpcTypes(); }
    size_t scriptStatePayloadSize() const override { return inner.scriptStatePayloadSize(); }
    IStoryScriptHost* storyHost() override { return inner.storyHost(); }
    const IStoryScriptHost* storyHost() const override { return inner.storyHost(); }
    const QuestLog* rulesQuestLog() const override { return inner.rulesQuestLog(); }
    void syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry) override {
      inner.syncModQuest(quest, newEntry);
      }
    int32_t storyChapterValue() const override { return inner.storyChapterValue(); }
    bool hasKnownDialog(std::string_view dialogId) const override { return inner.hasKnownDialog(dialogId); }
    bool openModDocument(Npc& actor, const modkit::DocumentOpenSpec& spec) override {
      return inner.openModDocument(actor, spec);
      }

  private:
    GameRules& inner;
    World&     world;
  };

struct SpyRulesGuard final {
  World&       world;
  SpyGameRules spy;
  GameRules*   prev = nullptr;

  explicit SpyRulesGuard(World& w)
    : world(w), spy(w.rules(), w) {
    prev = WorldItemRemovedContract::swapGameRules(world, &spy);
    }
  ~SpyRulesGuard() {
    WorldItemRemovedContract::swapGameRules(world, prev);
    }
  SpyRulesGuard(const SpyRulesGuard&)            = delete;
  SpyRulesGuard& operator=(const SpyRulesGuard&) = delete;
  };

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

std::vector<ZipEntry> extractZipEntries(const std::vector<uint8_t>& zipBytes, std::string_view prefixFilter) {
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
    if(!prefixFilter.empty() && entryName.find(prefixFilter) == std::string::npos)
      continue;
    if(st.m_uncomp_size > uint64_t(std::numeric_limits<size_t>::max()))
      throw std::runtime_error("ZIP entry exceeds size_t");

    ZipEntry entry;
    entry.name = std::move(entryName);
    entry.payload.resize(size_t(st.m_uncomp_size));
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

struct SyntheticTakeItemRig final {
  std::unique_ptr<Animation> anim;
  std::unique_ptr<Skeleton>  skel;

  SyntheticTakeItemRig() {
    asset::ModelScript script{};
    auto addClip = [&](const char* clipName) {
      asset::MdsAnimation ani{};
      ani.name        = clipName;
      ani.layer       = 1;
      ani.first_frame = 0;
      ani.last_frame  = 3;
      ani.fps         = 25.f;
      ani.direction   = asset::AnimationDirection::FORWARD;
      if(std::string_view(clipName) == "S_RUN")
        ani.next = clipName;
      script.animations.push_back(ani);
      };
    addClip("S_RUN");
    addClip("S_IGET");

    std::vector<asset::ModelAnimation> preloaded;
    for(const char* clipName : {"S_RUN", "S_IGET"}) {
      asset::ModelAnimation m{};
      m.name         = clipName;
      m.layer        = 1;
      m.fps          = 25.f;
      m.frame_count  = 4;
      m.node_count   = 1;
      m.node_indices = {0};
      m.samples.resize(4);
      for(auto& s : m.samples)
        s.rotation = asset::Quat{1.f, 0.f, 0.f, 0.f};
      preloaded.push_back(std::move(m));
      }

    anim = std::make_unique<Animation>(script, "SYNTH_ITEM_TAKE", true, preloaded);

    asset::ModelHierarchy hier{};
    asset::ModelHierarchyNode root{};
    root.parent_index = int16_t(-1);
    root.name         = "BIP01";
    root.transform.columns[0] = {1.f, 0.f, 0.f, 0.f};
    root.transform.columns[1] = {0.f, 1.f, 0.f, 0.f};
    root.transform.columns[2] = {0.f, 0.f, 1.f, 0.f};
    root.transform.columns[3] = {0.f, 0.f, 0.f, 1.f};
    hier.nodes.push_back(std::move(root));
    hier.bbox.min       = {-30.f, 0.f, -30.f};
    hier.bbox.max       = {30.f, 180.f, 30.f};
    hier.collision_bbox = hier.bbox;
    skel = std::make_unique<Skeleton>(hier, anim.get(), "SYNTH_ITEM_TAKE.MDS");
    }
  };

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

Tempest::Vec3 findFarOutsidePosition(WorldObjects& wobj, Npc& probeNpc, const Tempest::Vec3& camOrigin) {
  const Tempest::Vec3 savedPos = probeNpc.position();
  AnimationLod::View  view;
  CHECK(WorldItemRemovedContract::makeAnimLodView(wobj, view));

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

size_t resolveBladeSymbol(World& world) {
  const size_t sym = world.rules().findSymbolIndex("empty_game:traveler_blade");
  CHECK(sym != size_t(-1));
  return sym;
  }

size_t resolveHerbSymbol(World& world) {
  const size_t sym = world.rules().findSymbolIndex("empty_game:meadow_herb");
  CHECK(sym != size_t(-1));
  return sym;
  }

void testSparseMultiSlotAndNeighborSafety(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldItemRemovedContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

  const size_t bladeSym = resolveBladeSymbol(*world);
  const size_t herbSym  = resolveHerbSymbol(*world);

  std::vector<Npc*> npcs;
  for(size_t i = 0; i < 8; ++i) {
    Npc* n = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{150.f + float(i) * 25.f, 0.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  CHECK(npcs.size() == 8);
  if(npcs.size() < 8)
    return;

  SpyRulesGuard spyGuard(*world);
  assertTrackingInvariants(wobj);

  // Case 1: Zero references on small world -> lastItemRemovedVisited() == 0, GameRules called once.
  {
    Item* zeroItem = world->addItem(bladeSym, hero->position() + Tempest::Vec3{60.f, 0.f, 0.f});
    CHECK(zeroItem != nullptr);
    if(zeroItem != nullptr) {
      const size_t prevCalls = spyGuard.spy.removedCalls;
      auto taken = world->takeItem(*zeroItem);
      CHECK(taken != nullptr);
      CHECK(wobj.lastItemRemovedVisited() == 0);
      CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
      CHECK(spyGuard.spy.lastRemoved == taken.get());
      assertTrackingInvariants(wobj);
      }

    Item* zeroItem2 = world->addItem(herbSym, hero->position() + Tempest::Vec3{70.f, 0.f, 0.f});
    CHECK(zeroItem2 != nullptr);
    if(zeroItem2 != nullptr) {
      const size_t prevCalls = spyGuard.spy.removedCalls;
      world->removeItem(*zeroItem2);
      CHECK(wobj.lastItemRemovedVisited() == 0);
      CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
      assertTrackingInvariants(wobj);
      }
  }

  // Case 2: Sparse references across all 3 slots (simpleMovement.nativeItem, aiQueue, aiQueueOverlay).
  {
    Item* item1 = world->addItem(bladeSym, hero->position() + Tempest::Vec3{100.f, 0.f, 100.f});
    CHECK(item1 != nullptr);
    if(item1 == nullptr)
      return;

    Npc* npcA = npcs[0];
    Npc* npcB = npcs[1];
    Npc* npcC = npcs[2];

    // NPC A: simpleMovement.nativeItem only (via AI_GotoItem with point == nullptr -> popped from aiQueue).
    npcA->aiPush(AiQueue::aiGotoItem(*item1));
    WorldItemRemovedContract::nextAiAction(*npcA, WorldItemRemovedContract::npcAiQueue(*npcA), 16);
    CHECK(WorldItemRemovedContract::npcAiQueue(*npcA).size() == 0);
    CHECK(WorldItemRemovedContract::simpleNativeItem(*npcA) == item1);
    CHECK(npcA->hasWorldItemRefs());

    // NPC B: aiQueue (AI_GotoItem + AI_TakeItem + AI_Wait).
    npcB->aiPush(AiQueue::aiGotoItem(*item1));
    npcB->aiPush(AiQueue::aiTakeItem(*item1));
    npcB->aiPush(AiQueue::aiWait(25));
    CHECK(WorldItemRemovedContract::npcAiQueue(*npcB).itemRefCount() == 2);

    // NPC C: aiQueueOverlay (AI_OutputSvmOverlay carrying item1 via aiPush -> aiQueueOverlay).
    auto overlayAct = AiQueue::aiOutputSvmOverlay(*hero, "TEST_LINE", 1);
    overlayAct.item = item1;
    npcC->aiPush(std::move(overlayAct));
    CHECK(WorldItemRemovedContract::npcAiQueueOverlay(*npcC).itemRefCount() == 1);

    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 3);
    assertTrackingInvariants(wobj);

    const size_t prevCalls = spyGuard.spy.removedCalls;
    auto taken = world->takeItem(*item1);
    CHECK(taken != nullptr);
    CHECK(wobj.lastItemRemovedVisited() == 3);
    CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    CHECK(!npcA->hasWorldItemRefs() && !npcB->hasWorldItemRefs() && !npcC->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::npcAiQueue(*npcB).size() == 3); // Actions remain, item* nulled.
    assertTrackingInvariants(wobj);
    npcB->clearAiQueue();
    npcC->clearAiQueue();
  }

  // Case 3 & 4: Multiple references on a single NPC (item1 across all 3 slots + item2) and unrelated removal.
  {
    Item* item1         = world->addItem(bladeSym, hero->position() + Tempest::Vec3{120.f, 0.f, 0.f});
    Item* item2         = world->addItem(herbSym,  hero->position() + Tempest::Vec3{140.f, 0.f, 0.f});
    Item* itemUnrelated = world->addItem(bladeSym, hero->position() + Tempest::Vec3{160.f, 0.f, 0.f});
    CHECK(item1 != nullptr && item2 != nullptr && itemUnrelated != nullptr);
    if(item1 == nullptr || item2 == nullptr || itemUnrelated == nullptr)
      return;

    Npc* n = npcs[3];
    WorldItemRemovedContract::setSimpleNativeItem(*n, item1);
    n->aiPush(AiQueue::aiGotoItem(*item1));
    n->aiPush(AiQueue::aiTakeItem(*item1));
    n->aiPush(AiQueue::aiGotoItem(*item2));
    auto ov = AiQueue::aiOutputSvmOverlay(*hero, "OV_ITEM1", 2);
    ov.item = item1;
    n->aiPush(std::move(ov));

    CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 3);
    CHECK(WorldItemRemovedContract::npcAiQueueOverlay(*n).itemRefCount() == 1);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    assertTrackingInvariants(wobj);

    // Unrelated item removal: visits tracked NPC, preserves all refs & tracking.
    {
      const size_t prevCalls = spyGuard.spy.removedCalls;
      auto takenUnrelated = world->takeItem(*itemUnrelated);
      CHECK(takenUnrelated != nullptr);
      CHECK(wobj.lastItemRemovedVisited() == 1);
      CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
      CHECK(WorldItemRemovedContract::simpleNativeItem(*n) == item1);
      CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 3);
      CHECK(WorldItemRemovedContract::npcAiQueueOverlay(*n).itemRefCount() == 1);
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
      assertTrackingInvariants(wobj);
    }

    // Remove item1: clears all item1 refs across all 3 slots while keeping item2 and tracking.
    {
      const size_t prevCalls = spyGuard.spy.removedCalls;
      world->removeItem(*item1);
      CHECK(wobj.lastItemRemovedVisited() == 1);
      CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
      CHECK(WorldItemRemovedContract::simpleNativeItem(*n) == nullptr);
      CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 1);
      CHECK(WorldItemRemovedContract::npcAiQueueOverlay(*n).itemRefCount() == 0);
      CHECK(n->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
      CHECK(WorldItemRemovedContract::worldItemRefIdx(*n) == 0);
      assertTrackingInvariants(wobj);
    }

    // Remove item2: clears last ref and untracks NPC.
    {
      const size_t prevCalls = spyGuard.spy.removedCalls;
      world->removeItem(*item2);
      CHECK(wobj.lastItemRemovedVisited() == 1);
      CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
      CHECK(!n->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      CHECK(WorldItemRemovedContract::worldItemRefIdx(*n) == uint32_t(-1));
      assertTrackingInvariants(wobj);
    }
    n->clearAiQueue();
  }

  // Case 5: In-loop last-reference removal without skipping neighbors [N0..N4].
  {
    // 5a: All 5 hold only item1 (reverse swap-remove removes every single one without skipping).
    Item* item1 = world->addItem(bladeSym, hero->position() + Tempest::Vec3{180.f, 0.f, 0.f});
    CHECK(item1 != nullptr);
    if(item1 == nullptr)
      return;

    for(size_t i = 0; i < 5; ++i)
      npcs[i]->aiPush(AiQueue::aiGotoItem(*item1));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 5);
    assertTrackingInvariants(wobj);

    world->removeItem(*item1);
    CHECK(wobj.lastItemRemovedVisited() == 5);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    for(size_t i = 0; i < 5; ++i) {
      CHECK(!npcs[i]->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefIdx(*npcs[i]) == uint32_t(-1));
      npcs[i]->clearAiQueue();
      }
    assertTrackingInvariants(wobj);

    // 5b: Mixed: N0(item1), N1(item1+item2), N2(item1), N3(item1), N4(item1+item2).
    Item* itemA = world->addItem(bladeSym, hero->position() + Tempest::Vec3{190.f, 0.f, 0.f});
    Item* itemB = world->addItem(herbSym,  hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
    CHECK(itemA != nullptr && itemB != nullptr);
    if(itemA == nullptr || itemB == nullptr)
      return;

    npcs[0]->aiPush(AiQueue::aiGotoItem(*itemA));
    npcs[1]->aiPush(AiQueue::aiGotoItem(*itemA));
    npcs[1]->aiPush(AiQueue::aiTakeItem(*itemB));
    npcs[2]->aiPush(AiQueue::aiGotoItem(*itemA));
    npcs[3]->aiPush(AiQueue::aiGotoItem(*itemA));
    npcs[4]->aiPush(AiQueue::aiGotoItem(*itemA));
    npcs[4]->aiPush(AiQueue::aiTakeItem(*itemB));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 5);
    assertTrackingInvariants(wobj);

    world->removeItem(*itemA);
    CHECK(wobj.lastItemRemovedVisited() == 5);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 2);
    CHECK(!npcs[0]->hasWorldItemRefs() && !npcs[2]->hasWorldItemRefs() && !npcs[3]->hasWorldItemRefs());
    CHECK(npcs[1]->hasWorldItemRefs() && npcs[4]->hasWorldItemRefs());
    CHECK(!queueContainsItem(WorldItemRemovedContract::npcAiQueue(*npcs[1]), *itemA));
    CHECK(!queueContainsItem(WorldItemRemovedContract::npcAiQueue(*npcs[4]), *itemA));
    CHECK(queueContainsItem(WorldItemRemovedContract::npcAiQueue(*npcs[1]), *itemB));
    CHECK(queueContainsItem(WorldItemRemovedContract::npcAiQueue(*npcs[4]), *itemB));
    assertTrackingInvariants(wobj);

    world->removeItem(*itemB);
    CHECK(wobj.lastItemRemovedVisited() == 2);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    for(size_t i = 0; i < 5; ++i)
      npcs[i]->clearAiQueue();
    assertTrackingInvariants(wobj);
  }
  }

void testMutationClearAndReentrantPaths(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldItemRemovedContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

  const size_t bladeSym = resolveBladeSymbol(*world);
  const size_t herbSym  = resolveHerbSymbol(*world);

  Npc* n = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  Npc* m = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{350.f, 0.f, 0.f});
  CHECK(n != nullptr && m != nullptr);
  if(n == nullptr || m == nullptr)
    return;

  SpyRulesGuard spyGuard(*world);

  // 6a. clearAiQueue() & clearGoTo().
  {
    Item* it1 = world->addItem(bladeSym, hero->position() + Tempest::Vec3{210.f, 0.f, 0.f});
    Item* it2 = world->addItem(herbSym,  hero->position() + Tempest::Vec3{220.f, 0.f, 0.f});
    CHECK(it1 != nullptr && it2 != nullptr);
    if(it1 == nullptr || it2 == nullptr)
      return;

    WorldItemRemovedContract::setSimpleNativeItem(*n, it1);
    n->aiPush(AiQueue::aiGotoItem(*it2));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);

    // clearGoTo clears simpleMovement.nativeItem while aiQueue still holds it2 -> remains tracked.
    n->clearGoTo();
    CHECK(WorldItemRemovedContract::simpleNativeItem(*n) == nullptr);
    CHECK(n->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    assertTrackingInvariants(wobj);

    // clearAiQueue clears both queues + nativeItem -> untracked.
    n->clearAiQueue();
    CHECK(!n->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    assertTrackingInvariants(wobj);

    world->removeItem(*it1);
    world->removeItem(*it2);
    CHECK(wobj.lastItemRemovedVisited() == 0);
  }

  // 6b. dropActivityCommand() (removeActivity).
  {
    Item* itAct  = world->addItem(bladeSym, hero->position() + Tempest::Vec3{230.f, 0.f, 0.f});
    Item* itKeep = world->addItem(herbSym,  hero->position() + Tempest::Vec3{240.f, 0.f, 0.f});
    CHECK(itAct != nullptr && itKeep != nullptr);
    if(itAct == nullptr || itKeep == nullptr)
      return;

    WorldItemRemovedContract::setActivityFlag(*n, true);
    n->aiPush(AiQueue::aiGotoItem(*itAct));
    WorldItemRemovedContract::setActivityFlag(*n, false);
    n->aiPush(AiQueue::aiTakeItem(*itKeep));
    CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 2);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);

    const ActivityEvents::Record dummyActivity{};
    WorldItemRemovedContract::setActivityRecord(*n, &dummyActivity);
    WorldItemRemovedContract::dropActivityCommand(*n);
    CHECK(WorldItemRemovedContract::npcAiQueue(*n).size() == 1);
    CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 1);
    CHECK(n->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    assertTrackingInvariants(wobj);

    // Drop remaining item when marked as activity -> untracks NPC.
    n->clearAiQueue();
    WorldItemRemovedContract::setActivityFlag(*n, true);
    n->aiPush(AiQueue::aiGotoItem(*itAct));
    WorldItemRemovedContract::setActivityFlag(*n, false);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    WorldItemRemovedContract::dropActivityCommand(*n);
    WorldItemRemovedContract::setActivityRecord(*n, nullptr);
    CHECK(!n->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    assertTrackingInvariants(wobj);

    world->removeItem(*itAct);
    world->removeItem(*itKeep);
  }

  // 6c. AI_LookAtNpc coalescing through Npc::aiPush and popPhysicsNoiseState.
  {
    Item* it = world->addItem(bladeSym, hero->position() + Tempest::Vec3{250.f, 0.f, 0.f});
    CHECK(it != nullptr);
    if(it == nullptr)
      return;

    auto look1 = AiQueue::aiLookAtNpc(m);
    look1.item = it;
    n->aiPush(std::move(look1));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    assertTrackingInvariants(wobj);

    // Coalesce with null-item AI_LookAtNpc -> drops itemRefCount to 0 and untracks immediately!
    n->aiPush(AiQueue::aiLookAtNpc(hero));
    CHECK(!n->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    assertTrackingInvariants(wobj);
    n->clearAiQueue();

    // Physics noise state with non-null item.
    auto noiseState = AiQueue::aiStartState(ScriptFn{}, 0, m, nullptr, "");
    noiseState.item = it;
    WorldItemRemovedContract::pushPhysicsNoiseState(*n, std::move(noiseState));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    const auto popped = WorldItemRemovedContract::popPhysicsNoiseState(*n);
    CHECK(popped.act == AI_StartState && popped.item == it);
    CHECK(!n->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    assertTrackingInvariants(wobj);

    world->removeItem(*it);
  }

  // 6d. nextAiAction: AI_TakeItem failure (no skeleton -> re-pushed) AND AI_TakeItem re-entrant success.
  {
    Item* itFail = world->addItem(bladeSym, hero->position() + Tempest::Vec3{260.f, 0.f, 0.f});
    CHECK(itFail != nullptr);
    if(itFail == nullptr)
      return;

    // Failure path (no skeleton -> takeItem returns nullptr -> queue.pushFront(act), tracking kept).
    n->aiPush(AiQueue::aiTakeItem(*itFail));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    WorldItemRemovedContract::nextAiAction(*n, WorldItemRemovedContract::npcAiQueue(*n), 16);
    CHECK(WorldItemRemovedContract::npcAiQueue(*n).size() == 1);
    CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 1);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    assertTrackingInvariants(wobj);
    n->clearAiQueue();
    world->removeItem(*itFail);

    // Re-entrant AI_TakeItem success path using a synthetic Skeleton with S_RUN + S_IGET.
    SyntheticTakeItemRig rig;
    n->setVisual(rig.skel.get());
    n->setAnim(Npc::Anim::Idle);

    Item* itTake = world->addItem(herbSym, n->position() + Tempest::Vec3{10.f, 0.f, 0.f});
    CHECK(itTake != nullptr);
    if(itTake != nullptr) {
      // Also give m a reference to itTake and give n a second queued reference to itTake.
      m->aiPush(AiQueue::aiGotoItem(*itTake));
      n->aiPush(AiQueue::aiTakeItem(*itTake));
      n->aiPush(AiQueue::aiGotoItem(*itTake));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 2);

      const size_t prevCalls = spyGuard.spy.removedCalls;
      // Executes AI_TakeItem -> Npc::takeItem -> World::takeItem -> onItemRemoved re-entrantly!
      WorldItemRemovedContract::nextAiAction(*n, WorldItemRemovedContract::npcAiQueue(*n), 16);
      CHECK(spyGuard.spy.removedCalls == prevCalls + 1);
      CHECK(wobj.lastItemRemovedVisited() == 2);
      CHECK(!n->hasWorldItemRefs() && !m->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      assertTrackingInvariants(wobj);
      n->clearAiQueue();
      m->clearAiQueue();
      }
    n->setVisual(static_cast<const Skeleton*>(nullptr));
  }

  // 6e. nextAiAction AI_GotoItem (native and graph-fallback).
  {
    Item* itGo = world->addItem(bladeSym, hero->position() + Tempest::Vec3{270.f, 0.f, 0.f});
    CHECK(itGo != nullptr);
    if(itGo != nullptr) {
      n->aiPush(AiQueue::aiGotoItem(*itGo));
      WorldItemRemovedContract::nextAiAction(*n, WorldItemRemovedContract::npcAiQueue(*n), 16);
      CHECK(WorldItemRemovedContract::simpleNativeItem(*n) == itGo);
      CHECK(n->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
      assertTrackingInvariants(wobj);

      world->removeItem(*itGo);
      CHECK(wobj.lastItemRemovedVisited() == 1);
      CHECK(WorldItemRemovedContract::simpleNativeItem(*n) == nullptr);
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      assertTrackingInvariants(wobj);
      n->clearGoTo();
      }
  }

  // 6f. BodyController clearAiQueuesForBodyControl & BodyController::fixturePrepare.
  {
    Item* itBC = world->addItem(herbSym, hero->position() + Tempest::Vec3{280.f, 0.f, 0.f});
    CHECK(itBC != nullptr);
    if(itBC != nullptr) {
      n->aiPush(AiQueue::aiGotoItem(*itBC));
      m->aiPush(AiQueue::aiTakeItem(*itBC));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 2);

      // Direct BodyController queue clear path (without overlay, then with overlay).
      auto ov = AiQueue::aiOutputSvmOverlay(*hero, "BC_OV", 3);
      ov.item = itBC;
      n->aiPush(std::move(ov));
      WorldItemRemovedContract::clearAiQueuesForBodyControl(*n, false);
      CHECK(WorldItemRemovedContract::npcAiQueue(*n).itemRefCount() == 0);
      CHECK(WorldItemRemovedContract::npcAiQueueOverlay(*n).itemRefCount() == 1);
      CHECK(n->hasWorldItemRefs());
      assertTrackingInvariants(wobj);

      // Equip melee weapon on n so BodyController::fixturePrepare(n, m, ...) runs end-to-end.
      n->addItem(bladeSym, 1);
      CHECK(WorldItemRemovedContract::equipBestMeleeWeapon(*n));
      n->aiPush(AiQueue::aiGotoItem(*itBC));
      BodyController::fixturePrepare(*n, *m, 150.f, 0.f);
      CHECK(!n->hasWorldItemRefs() && !m->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      assertTrackingInvariants(wobj);

      BodyController::reset("world_item_removed_contract_cleanup");
      world->removeItem(*itBC);
      CHECK(wobj.lastItemRemovedVisited() == 0);
      }
  }
  }

void testSaveLoadAndPostValidate(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldItemRemovedContract::wobj(*world);
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

  const size_t     bladeSym = resolveBladeSymbol(*world);
  const WayPoint*  startWp  = world->findPoint("START", false);
  CHECK(startWp != nullptr);
  if(startWp == nullptr)
    return;

  Item* targetItem = world->addItem(bladeSym, hero->position() + Tempest::Vec3{90.f, 0.f, 0.f});
  CHECK(targetItem != nullptr);
  if(targetItem == nullptr)
    return;

  std::vector<Npc*> npcs;
  for(size_t i = 0; i < 6; ++i) {
    Npc* n = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{150.f + float(i) * 20.f, 0.f, 0.f});
    CHECK(n != nullptr);
    if(n != nullptr)
      npcs.push_back(n);
    }
  CHECK(npcs.size() == 6);
  if(npcs.size() < 6)
    return;

  // Save parity check on a peaceful NPC (tracking never alters save bytes).
  {
    Npc* parityNpc = npcs[5];
    std::vector<uint8_t> cleanBytes;
    {
      Tempest::MemWriter writer(cleanBytes);
      Serialize          fout(writer);
      fout.setContext(world);
      parityNpc->save(fout, 0, "/npc/");
    }

    parityNpc->aiPush(AiQueue::aiGotoItem(*targetItem));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    parityNpc->clearAiQueue();
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());

    std::vector<uint8_t> afterTrackUntrackBytes;
    {
      Tempest::MemWriter writer(afterTrackUntrackBytes);
      Serialize          fout(writer);
      fout.setContext(world);
      parityNpc->save(fout, 0, "/npc/");
    }

    const auto cleanEntries = extractZipEntries(cleanBytes, "/npc/0/");
    const auto afterEntries = extractZipEntries(afterTrackUntrackBytes, "/npc/0/");
    CHECK(cleanEntries.size() == afterEntries.size() && cleanEntries.size() >= 5);
    for(size_t i = 0; i < cleanEntries.size() && i < afterEntries.size(); ++i) {
      CHECK(cleanEntries[i].name == afterEntries[i].name);
      CHECK(cleanEntries[i].payload == afterEntries[i].payload);
      }
  }

  // Give npcs[1] and npcs[3] active AI_GotoItem with pendingSimpleGoTo (point = startWp, simpleMovement.nativeItem = targetItem).
  constexpr size_t kRefCount = 2;
  for(size_t idx : {size_t(1), size_t(3)}) {
    auto act  = AiQueue::aiGotoItem(*targetItem);
    act.point = startWp;
    npcs[idx]->aiPush(std::move(act));
    WorldItemRemovedContract::setGotoItemState(*npcs[idx], targetItem);
    WorldItemRemovedContract::setSimpleNativeItem(*npcs[idx], targetItem);
    CHECK(WorldItemRemovedContract::pendingSimpleGoTo(*npcs[idx]) != nullptr);
    }
  CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == kRefCount);
  assertTrackingInvariants(wobj);

  const uint32_t savedNpcCount = world->npcCount();
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "WorldItemRemoved SaveLoad", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  // HeroStorage-style Npc::load() on an existing inNpcArr NPC clears prior tracking.
  {
    std::vector<uint8_t> heroBytes;
    {
      Tempest::MemWriter writer(heroBytes);
      Serialize          fout(writer);
      fout.setContext(world);
      npcs[0]->save(fout, 0, "/npc/"); // clean NPC with 0 item refs
    }
    npcs[4]->aiPush(AiQueue::aiGotoItem(*targetItem));
    WorldItemRemovedContract::setSimpleNativeItem(*npcs[4], targetItem);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == kRefCount + 1);
    {
      Tempest::MemReader reader(heroBytes);
      Serialize          fin(reader);
      fin.setContext(world);
      npcs[4]->load(fin, 0, "/npc/");
    }
    CHECK(!npcs[4]->hasWorldItemRefs());
    CHECK(WorldItemRemovedContract::worldItemRefIdx(*npcs[4]) == uint32_t(-1));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == kRefCount);
    assertTrackingInvariants(wobj);
  }

  session.reset();

  // Reload into a fresh GameSession and verify postValidate() restores links & tracking.
  {
    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->world() != nullptr && reloaded->player() != nullptr);
    auto* rw = reloaded->world();
    if(rw == nullptr)
      return;

    auto& rwo = WorldItemRemovedContract::wobj(*rw);
    CHECK(rw->npcCount() == savedNpcCount);
    assertTrackingInvariants(rwo);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(rwo).size() == kRefCount);
    CHECK(WorldItemRemovedContract::itemArr(rwo).size() >= 1);

    Item* restoredItem = WorldItemRemovedContract::itemArr(rwo)[0].get();
    CHECK(restoredItem != nullptr);
    for(const Npc* tracked : WorldItemRemovedContract::worldItemRefNpcs(rwo)) {
      CHECK(WorldItemRemovedContract::simpleNativeItem(*tracked) == restoredItem);
      CHECK(queueContainsItem(WorldItemRemovedContract::npcAiQueue(*tracked), *restoredItem));
      }

    SpyRulesGuard spyGuard(*rw);
    auto taken = rw->takeItem(*restoredItem);
    CHECK(taken != nullptr);
    CHECK(rwo.lastItemRemovedVisited() == kRefCount);
    CHECK(spyGuard.spy.removedCalls == 1);
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(rwo).empty());
    assertTrackingInvariants(rwo);
  }
  }

void testNpcLifecycleWorldChangeAndFarIdle(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldItemRemovedContract::wobj(*world);
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);

  const size_t bladeSym = resolveBladeSymbol(*world);
  Item* item1 = world->addItem(bladeSym, hero->position() + Tempest::Vec3{100.f, 0.f, 0.f});
  Item* item2 = world->addItem(bladeSym, hero->position() + Tempest::Vec3{110.f, 0.f, 0.f});
  CHECK(item1 != nullptr && item2 != nullptr);
  if(item1 == nullptr || item2 == nullptr)
    return;

  // 8a. takeNpc & removeNpc immediately untrack and never appear in onItemRemoved.
  {
    Npc* nTake = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{150.f, 0.f, 0.f});
    Npc* nRem  = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{175.f, 0.f, 0.f});
    CHECK(nTake != nullptr && nRem != nullptr);
    if(nTake == nullptr || nRem == nullptr)
      return;

    nTake->aiPush(AiQueue::aiGotoItem(*item1));
    nRem->aiPush(AiQueue::aiGotoItem(*item1));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 2);

    auto taken = WorldItemRemovedContract::takeNpc(wobj, nTake);
    CHECK(taken != nullptr);
    CHECK(!WorldItemRemovedContract::inNpcArr(*taken));
    CHECK(WorldItemRemovedContract::worldItemRefIdx(*taken) == uint32_t(-1));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
    assertTrackingInvariants(wobj);
    taken.reset();

    world->removeNpc(*nRem);
    CHECK(!WorldItemRemovedContract::inNpcArr(*nRem));
    CHECK(WorldItemRemovedContract::worldItemRefIdx(*nRem) == uint32_t(-1));
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    assertTrackingInvariants(wobj);

    SpyRulesGuard spyGuard(*world);
    auto takenIt1 = world->takeItem(*item1);
    CHECK(takenIt1 != nullptr);
    CHECK(wobj.lastItemRemovedVisited() == 0);
    CHECK(spyGuard.spy.removedCalls == 1);
  }

  // 8b. npcInvalid <-> npcArr via resetPositionToTA.
  {
    Npc* invNpc = world->addNpc(hero->instanceSymbol(), "NONEXISTENT_WP_ITEM_REF_CONTRACT");
    CHECK(invNpc != nullptr);
    if(invNpc != nullptr) {
      auto keepAlive = invNpc->handlePtr();
      CHECK(!WorldItemRemovedContract::inNpcArr(*invNpc));
      invNpc->aiPush(AiQueue::aiGotoItem(*item2));
      CHECK(WorldItemRemovedContract::worldItemRefIdx(*invNpc) == uint32_t(-1));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      assertTrackingInvariants(wobj);

      // Move npcInvalid -> npcArr -> clearAiQueue inside resetPositionToTA.
      invNpc->setWaypointName("START");
      world->resetPositionToTA();
      CHECK(WorldItemRemovedContract::inNpcArr(*invNpc));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      assertTrackingInvariants(wobj);

      // Retire npcArr -> npcInvalid.
      invNpc->setWaypointName("NONEXISTENT_WP_ITEM_REF_CONTRACT_2");
      world->resetPositionToTA();
      CHECK(!WorldItemRemovedContract::inNpcArr(*invNpc));
      CHECK(WorldItemRemovedContract::worldItemRefIdx(*invNpc) == uint32_t(-1));
      assertTrackingInvariants(wobj);
      }
  }

  // 9. Sleeping NPCs (farIdle / societySleeping).
  {
    Npc* s0 = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
    Npc* s1 = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{220.f, 0.f, 0.f});
    CHECK(s0 != nullptr && s1 != nullptr);
    if(s0 != nullptr && s1 != nullptr) {
      const Tempest::Vec3 farPos = findFarOutsidePosition(wobj, *s0, camOrigin);
      s0->setPosition(farPos);
      s0->updateTransform();
      s0->setProcessPolicy(NpcProcessPolicy::AiFar2);
      s1->setPosition(farPos + Tempest::Vec3{20.f, 0.f, 0.f});
      s1->updateTransform();
      s1->setProcessPolicy(NpcProcessPolicy::AiFar2);

      // s0 sleeps with 0 refs, s1 sleeps with a retained item2 ref.
      WorldItemRemovedContract::setSimpleNativeItem(*s1, item2);
      s1->aiPush(AiQueue::aiGotoItem(*item2));
      WorldItemRemovedContract::sleepFarIdle(wobj, *s0);
      WorldItemRemovedContract::sleepFarIdle(wobj, *s1);
      CHECK(WorldItemRemovedContract::societySleeping(*s0));
      CHECK(WorldItemRemovedContract::societySleeping(*s1));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
      assertTrackingInvariants(wobj);

      SpyRulesGuard spyGuard(*world);
      auto takenIt2 = world->takeItem(*item2);
      CHECK(takenIt2 != nullptr);
      CHECK(wobj.lastItemRemovedVisited() == 1);
      CHECK(spyGuard.spy.removedCalls == 1);
      CHECK(!s1->hasWorldItemRefs());
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      CHECK(WorldItemRemovedContract::societySleeping(*s0));
      CHECK(WorldItemRemovedContract::societySleeping(*s1));
      assertTrackingInvariants(wobj);

      WorldItemRemovedContract::wakeFarIdle(wobj, *s0);
      WorldItemRemovedContract::wakeFarIdle(wobj, *s1);
      }
  }

  // 8c. GameSession world change & ~WorldObjects teardown with active tracked NPCs.
  {
    Item* itemOld = world->addItem(bladeSym, hero->position() + Tempest::Vec3{80.f, 0.f, 0.f});
    Npc*  nOld    = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{120.f, 0.f, 0.f});
    CHECK(itemOld != nullptr && nOld != nullptr);
    if(itemOld != nullptr && nOld != nullptr) {
      nOld->aiPush(AiQueue::aiGotoItem(*itemOld));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == 1);
      }

    const size_t playerSym = hero->instanceSymbol();
    // Replace world on GameSession (tears down previous World + WorldObjects cleanly).
    session->setWorld(std::make_unique<World>(*session, *session->rules(), "meadow.zen", true, [](int) {}));
    CHECK(session->world() != nullptr);
    if(session->world() != nullptr) {
      auto* newWorld = session->world();
      auto& newWobj  = WorldItemRemovedContract::wobj(*newWorld);
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(newWobj).empty());
      CHECK(newWobj.lastItemRemovedVisited() == 0);
      assertTrackingInvariants(newWobj);

      Item* itemNew = newWorld->addItem(resolveBladeSymbol(*newWorld), Tempest::Vec3{50.f, 0.f, 0.f});
      Npc*  nNew    = newWorld->addNpc(playerSym, Tempest::Vec3{100.f, 0.f, 0.f});
      CHECK(itemNew != nullptr && nNew != nullptr);
      if(itemNew != nullptr && nNew != nullptr) {
        nNew->aiPush(AiQueue::aiGotoItem(*itemNew));
        CHECK(WorldItemRemovedContract::worldItemRefNpcs(newWobj).size() == 1);
        newWorld->removeItem(*itemNew);
        CHECK(newWobj.lastItemRemovedVisited() == 1);
        CHECK(WorldItemRemovedContract::worldItemRefNpcs(newWobj).empty());
        // Leave an active tracked NPC on teardown to exercise ~WorldObjects().
        Item* itemTeardown = newWorld->addItem(resolveBladeSymbol(*newWorld), Tempest::Vec3{60.f, 0.f, 0.f});
        if(itemTeardown != nullptr)
          nNew->aiPush(AiQueue::aiGotoItem(*itemTeardown));
        }
      }
    session.reset();
  }
  }

void runPairedRemovalBench(const char* label,
                           World& world,
                           WorldObjects& wobj,
                           const std::vector<Npc*>& nonPlayerNpcs,
                           size_t targetK,
                           bool matchingRemoval,
                           size_t warmupRounds,
                           size_t benchRounds) {
  const size_t totalN    = wobj.npcCount();
  const size_t bladeSym  = resolveBladeSymbol(world);
  const size_t herbSym   = resolveHerbSymbol(world);

  // Add filler items so itemArr has realistic non-trivial size and targetItem sits at a fixed back slot.
  std::vector<Item*> fillers;
  fillers.reserve(16);
  for(size_t f = 0; f < 16; ++f)
    fillers.push_back(world.addItem(herbSym, Tempest::Vec3{float(f) * 10.f, 0.f, 0.f}));

  Item* keptItem   = world.addItem(herbSym, Tempest::Vec3{200.f, 0.f, 0.f});
  Item* targetItem = world.addItem(bladeSym, Tempest::Vec3{220.f, 0.f, 0.f});
  CHECK(keptItem != nullptr && targetItem != nullptr);
  if(keptItem == nullptr || targetItem == nullptr)
    return;

  const size_t           expectedItemArrSize = WorldItemRemovedContract::itemArr(wobj).size();
  const size_t           targetSlot          = expectedItemArrSize - 1;
  const modkit::EntityId savedTargetEntId    = targetItem->entityId();
  CHECK(WorldItemRemovedContract::itemArr(wobj)[targetSlot].get() == targetItem);

  std::vector<Npc*> targets;
  targets.reserve(targetK);
  if(targetK > 0) {
    const size_t stride = std::max<size_t>(1, nonPlayerNpcs.size() / targetK);
    for(size_t k = 0; k < targetK; ++k)
      targets.push_back(nonPlayerNpcs[(k * stride) % nonPlayerNpcs.size()]);
    }

  Item* refItem = matchingRemoval ? targetItem : keptItem;

  auto populateRefs = [&]() {
    for(Npc* p : targets) {
      if(p->aiQueueSize() == 0)
        p->aiPush(AiQueue::aiGotoItem(*refItem));
      else if(WorldItemRemovedContract::npcAiQueue(*p).itemRefCount() == 0) {
        p->clearAiQueue();
        p->aiPush(AiQueue::aiGotoItem(*refItem));
        }
      }
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == targetK);
    };

  auto clearRefs = [&]() {
    for(Npc* p : targets) {
      if(p->hasWorldItemRefs() || p->aiQueueSize() > 0)
        p->clearAiQueue();
      }
    CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
    };

  // Warmup (both callback-only and full takeItem).
  for(size_t r = 0; r < warmupRounds; ++r) {
    populateRefs();
    const size_t bv = WorldItemRemovedContract::baselineOnItemRemoved(wobj, *targetItem);
    CHECK(bv == totalN);
    populateRefs();
    wobj.onItemRemoved(*targetItem);
    CHECK(wobj.lastItemRemovedVisited() == targetK);

    populateRefs();
    auto [bTaken, bVisited] = WorldItemRemovedContract::baselineTakeItem(wobj, *targetItem);
    CHECK(bTaken != nullptr && bVisited == totalN);
    WorldItemRemovedContract::restoreTakenItem(wobj, std::move(bTaken), savedTargetEntId);
    CHECK(WorldItemRemovedContract::itemArr(wobj).size() == expectedItemArrSize);
    CHECK(WorldItemRemovedContract::itemArr(wobj)[targetSlot].get() == targetItem);

    populateRefs();
    auto aTaken = wobj.takeItem(*targetItem);
    CHECK(aTaken != nullptr && wobj.lastItemRemovedVisited() == targetK);
    WorldItemRemovedContract::restoreTakenItem(wobj, std::move(aTaken), savedTargetEntId);
    CHECK(WorldItemRemovedContract::itemArr(wobj).size() == expectedItemArrSize);
    CHECK(WorldItemRemovedContract::itemArr(wobj)[targetSlot].get() == targetItem);
    }

  std::vector<double> beforeCbUs, afterCbUs;
  std::vector<double> beforeTakeUs, afterTakeUs;
  beforeCbUs.reserve(benchRounds);
  afterCbUs.reserve(benchRounds);
  beforeTakeUs.reserve(benchRounds);
  afterTakeUs.reserve(benchRounds);

  for(size_t r = 0; r < benchRounds; ++r) {
    auto runBeforeCb = [&]() {
      populateRefs();
      const auto t0      = Clock::now();
      const size_t vis   = WorldItemRemovedContract::baselineOnItemRemoved(wobj, *targetItem);
      const auto t1      = Clock::now();
      CHECK(vis == totalN);
      beforeCbUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    auto runAfterCb = [&]() {
      populateRefs();
      const auto t0 = Clock::now();
      wobj.onItemRemoved(*targetItem);
      const auto t1 = Clock::now();
      CHECK(wobj.lastItemRemovedVisited() == targetK);
      afterCbUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };
    if((r & 1u) == 0u) {
      runBeforeCb();
      runAfterCb();
      } else {
      runAfterCb();
      runBeforeCb();
      }
    }

  for(size_t r = 0; r < benchRounds; ++r) {
    auto runBeforeTake = [&]() {
      populateRefs();
      CHECK(WorldItemRemovedContract::itemArr(wobj).size() == expectedItemArrSize);
      CHECK(WorldItemRemovedContract::itemArr(wobj)[targetSlot].get() == targetItem);
      const auto t0         = Clock::now();
      auto [taken, visited] = WorldItemRemovedContract::baselineTakeItem(wobj, *targetItem);
      const auto t1         = Clock::now();
      CHECK(taken != nullptr && visited == totalN);
      beforeTakeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      WorldItemRemovedContract::restoreTakenItem(wobj, std::move(taken), savedTargetEntId);
      };
    auto runAfterTake = [&]() {
      populateRefs();
      CHECK(WorldItemRemovedContract::itemArr(wobj).size() == expectedItemArrSize);
      CHECK(WorldItemRemovedContract::itemArr(wobj)[targetSlot].get() == targetItem);
      const auto t0 = Clock::now();
      auto taken    = wobj.takeItem(*targetItem);
      const auto t1 = Clock::now();
      CHECK(taken != nullptr && wobj.lastItemRemovedVisited() == targetK);
      afterTakeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      WorldItemRemovedContract::restoreTakenItem(wobj, std::move(taken), savedTargetEntId);
      };
    if((r & 1u) == 0u) {
      runBeforeTake();
      runAfterTake();
      } else {
      runAfterTake();
      runBeforeTake();
      }
    }

  clearRefs();

  const TimingStats beforeCbStats   = summarizeTimingsUs(beforeCbUs);
  const TimingStats afterCbStats    = summarizeTimingsUs(afterCbUs);
  const TimingStats beforeTakeStats = summarizeTimingsUs(beforeTakeUs);
  const TimingStats afterTakeStats  = summarizeTimingsUs(afterTakeUs);

  std::printf("BENCH %s N=%zu K=%zu rounds=%zu "
              "before_visited=%zu after_visited=%zu "
              "before_cb_median_us=%.3f before_cb_p95_us=%.3f "
              "after_cb_median_us=%.3f after_cb_p95_us=%.3f "
              "before_take_median_us=%.3f before_take_p95_us=%.3f "
              "after_take_median_us=%.3f after_take_p95_us=%.3f\n",
              label, totalN, targetK, benchRounds,
              totalN, targetK,
              beforeCbStats.medianUs, beforeCbStats.p95Us,
              afterCbStats.medianUs, afterCbStats.p95Us,
              beforeTakeStats.medianUs, beforeTakeStats.p95Us,
              afterTakeStats.medianUs, afterTakeStats.p95Us);

  world.removeItem(*targetItem);
  world.removeItem(*keptItem);
  for(Item* f : fillers)
    world.removeItem(*f);
  }

void testSmallScaleAndBenchmark(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldItemRemovedContract::wobj(*world);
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

  constexpr size_t kSmallTotal = 64;
  while(wobj.npcCount() < kSmallTotal) {
    Npc* n = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{float(wobj.npcCount() % 8), 0.f, float((wobj.npcCount() / 8) % 8)});
    CHECK(n != nullptr);
    if(n == nullptr)
      return;
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }

  std::vector<Npc*> nonPlayer;
  for(const auto& up : WorldItemRemovedContract::npcArr(wobj))
    if(!up->isPlayer())
      nonPlayer.push_back(up.get());

  runPairedRemovalBench("small_k0", *world, wobj, nonPlayer, 0, true, 10, 200);
  runPairedRemovalBench("small_k4_match", *world, wobj, nonPlayer, 4, true, 10, 200);
  std::fflush(stdout);
  }

void test10kScaleAndBenchmark(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldItemRemovedContract::wobj(*world);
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
    const float  dx  = float(idx % 16) * 10.f;
    const float  dz  = float((idx / 16) % 16) * 10.f;
    Npc*         n   = world->addNpc(hero->instanceSymbol(), farPos + Tempest::Vec3{dx, 0.f, dz});
    if(n == nullptr) {
      CHECK(n != nullptr);
      return;
      }
    n->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }

  const size_t totalNpcs = wobj.npcCount();
  CHECK(totalNpcs >= 10000);

  const auto& arr = WorldItemRemovedContract::npcArr(wobj);
  std::vector<Npc*> nonPlayer;
  nonPlayer.reserve(arr.size());
  for(const auto& up : arr) {
    if(!up->isPlayer()) {
      up->setProcessPolicy(NpcProcessPolicy::AiFar2);
      nonPlayer.push_back(up.get());
      }
    }
  CHECK(nonPlayer.size() >= 10000);
  assertTrackingInvariants(wobj);

  // Memory overhead at K = 0 (must be 0 bytes capacity in worldItemRefNpcs).
  const size_t capBytesK0 = WorldItemRemovedContract::worldItemRefNpcs(wobj).capacity() * sizeof(Npc*);
  CHECK(capBytesK0 == 0);

  // 10k+ correctness: zero refs + sparse K=64 removal.
  {
    const size_t bladeSym = resolveBladeSymbol(*world);
    Item* zeroIt = world->addItem(bladeSym, farPos);
    CHECK(zeroIt != nullptr);
    if(zeroIt != nullptr) {
      SpyRulesGuard spyGuard(*world);
      world->removeItem(*zeroIt);
      CHECK(wobj.lastItemRemovedVisited() == 0);
      CHECK(spyGuard.spy.removedCalls == 1);
      }

    Item* sparseIt = world->addItem(bladeSym, farPos);
    CHECK(sparseIt != nullptr);
    if(sparseIt != nullptr) {
      constexpr size_t k64 = 64;
      const size_t stride = nonPlayer.size() / k64;
      for(size_t k = 0; k < k64; ++k)
        nonPlayer[k * stride]->aiPush(AiQueue::aiGotoItem(*sparseIt));
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).size() == k64);
      const size_t capBytesK64 = WorldItemRemovedContract::worldItemRefNpcs(wobj).capacity() * sizeof(Npc*);

      std::printf("BENCH memory sizeof_aiqueue=%zu sizeof_npc=%zu sizeof_world_objects=%zu "
                  "ref_vec_cap_bytes_k0=%zu ref_vec_cap_bytes_k64=%zu\n",
                  sizeof(AiQueue), sizeof(Npc), sizeof(WorldObjects), capBytesK0, capBytesK64);

      SpyRulesGuard spyGuard(*world);
      world->removeItem(*sparseIt);
      CHECK(wobj.lastItemRemovedVisited() == k64);
      CHECK(spyGuard.spy.removedCalls == 1);
      CHECK(WorldItemRemovedContract::worldItemRefNpcs(wobj).empty());
      for(size_t k = 0; k < k64; ++k)
        nonPlayer[k * stride]->clearAiQueue();
      assertTrackingInvariants(wobj);
      }
  }

  // Paired before/after benchmarks at 10k+ scale (no SpyGameRules installed).
  runPairedRemovalBench("empty_refs_10k", *world, wobj, nonPlayer, 0, true, 10, 100);
  runPairedRemovalBench("sparse_match_10k_k8", *world, wobj, nonPlayer, 8, true, 10, 100);
  runPairedRemovalBench("sparse_unrelated_10k_k8", *world, wobj, nonPlayer, 8, false, 10, 100);
  runPairedRemovalBench("sparse_match_10k_k64", *world, wobj, nonPlayer, 64, true, 10, 100);
  runPairedRemovalBench("sparse_unrelated_10k_k64", *world, wobj, nonPlayer, 64, false, 10, 100);

  // Tracking maintenance cost benchmarks at N = 10k.
  {
    constexpr size_t kMaintWarmup = 10;
    constexpr size_t kMaintRounds = 200;
    Npc* actor = nonPlayer[nonPlayer.size() / 2];

    const size_t bladeSym = resolveBladeSymbol(*world);
    Item* benchItem = world->addItem(bladeSym, farPos);
    CHECK(benchItem != nullptr);
    if(benchItem != nullptr) {
      // K=0 no-op queue churn: aiPush(AI_Wait) + nextAiAction + clearAiQueue.
      for(size_t w = 0; w < kMaintWarmup; ++w) {
        actor->aiPush(AiQueue::aiWait(1));
        WorldItemRemovedContract::nextAiAction(*actor, WorldItemRemovedContract::npcAiQueue(*actor), 16);
        actor->clearAiQueue();
        }
      std::vector<double> noopUs;
      noopUs.reserve(kMaintRounds);
      for(size_t r = 0; r < kMaintRounds; ++r) {
        const auto t0 = Clock::now();
        actor->aiPush(AiQueue::aiWait(1));
        WorldItemRemovedContract::nextAiAction(*actor, WorldItemRemovedContract::npcAiQueue(*actor), 16);
        actor->clearAiQueue();
        const auto t1 = Clock::now();
        noopUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
      const TimingStats noopStats = summarizeTimingsUs(noopUs);
      std::printf("BENCH maint_k0_noop_queue N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                  totalNpcs, kMaintRounds, noopStats.medianUs, noopStats.p95Us, noopStats.totalMs);

      // 0 <-> 1 ref transition: aiPush(AI_GotoItem) + clearAiQueue.
      for(size_t w = 0; w < kMaintWarmup; ++w) {
        actor->aiPush(AiQueue::aiGotoItem(*benchItem));
        actor->clearAiQueue();
        }
      std::vector<double> refToggleUs;
      refToggleUs.reserve(kMaintRounds);
      for(size_t r = 0; r < kMaintRounds; ++r) {
        const auto t0 = Clock::now();
        actor->aiPush(AiQueue::aiGotoItem(*benchItem));
        actor->clearAiQueue();
        const auto t1 = Clock::now();
        refToggleUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
      const TimingStats toggleStats = summarizeTimingsUs(refToggleUs);
      std::printf("BENCH maint_0_to_1_to_0_ref N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                  totalNpcs, kMaintRounds, toggleStats.medianUs, toggleStats.p95Us, toggleStats.totalMs);

      world->removeItem(*benchItem);
      }

    // addNpc / takeNpc at N = 10k.
    constexpr size_t kNpcMaintRounds = 50;
    for(size_t w = 0; w < 5; ++w) {
      Npc* extra = world->addNpc(hero->instanceSymbol(), farPos);
      CHECK(extra != nullptr);
      auto taken = WorldItemRemovedContract::takeNpc(wobj, extra);
      CHECK(taken != nullptr);
      taken.reset();
      }
    std::vector<double> addUs, takeUs;
    addUs.reserve(kNpcMaintRounds);
    takeUs.reserve(kNpcMaintRounds);
    for(size_t r = 0; r < kNpcMaintRounds; ++r) {
      const auto a0 = Clock::now();
      Npc* extra    = world->addNpc(hero->instanceSymbol(), farPos);
      const auto a1 = Clock::now();
      CHECK(extra != nullptr);
      addUs.push_back(std::chrono::duration<double, std::micro>(a1 - a0).count());

      const auto t0 = Clock::now();
      auto taken    = WorldItemRemovedContract::takeNpc(wobj, extra);
      const auto t1 = Clock::now();
      CHECK(taken != nullptr);
      takeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      taken.reset();
      }
    const TimingStats addStats  = summarizeTimingsUs(addUs);
    const TimingStats takeStats = summarizeTimingsUs(takeUs);
    std::printf("BENCH maint_add_npc N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                totalNpcs, kNpcMaintRounds, addStats.medianUs, addStats.p95Us, addStats.totalMs);
    std::printf("BENCH maint_take_npc N=%zu rounds=%zu median_us=%.3f p95_us=%.3f total_ms=%.3f\n",
                totalNpcs, kNpcMaintRounds, takeStats.medianUs, takeStats.p95Us, takeStats.totalMs);
  }

  std::fflush(stdout);
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_item_removed_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-item-removed-contract",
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

    testSparseMultiSlotAndNeighborSafety(gothic);
    testMutationClearAndReentrantPaths(gothic);
    testSaveLoadAndPostValidate(gothic);
    testNpcLifecycleWorldChangeAndFarIdle(gothic);
    testSmallScaleAndBenchmark(gothic);
    test10kScaleAndBenchmark(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-item-removed-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-item-removed-contract: ALL PASSED\n");
  return 0;
  }
