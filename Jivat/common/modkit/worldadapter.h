#pragma once

#include "contentregistry.h"
#include "entityid.h"
#include "modtransaction.h"
#include "physics/watervolumes.h"
#include "world/simeventbus.h"
#include "world/simscheduler.h"
#include "world/statuseffects.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Serialize;
class World;

namespace modkit {

class ModHost;

// Real engine adapter bridging IWorldAdapter to Jivat's World/Npc/Inventory/Item (RPG layer).
class RealWorldAdapter final : public IWorldAdapter {
  public:
    explicit RealWorldAdapter(World& world) : wrld(world) {}

    EntityId heroId() const override;
    EntityId solePlayerId() const override;
    bool     entityExists(EntityId id) const override;

    size_t   itemCount(EntityId entity, std::string_view canonicalItemId,
                       std::optional<float> minQuality = std::nullopt,
                       std::optional<float> minTemperature = std::nullopt) const override;
    int64_t  goldCount(EntityId entity) const override;
    int32_t  attribute(EntityId entity, std::string_view attrName) const override;
    std::optional<ItemInstanceProps> itemProps(EntityId entity, ItemUid uid) const override;
    std::string canonicalItemIdOf(EntityId entity, ItemUid uid) const override;

    EntityId    npcBySymbol(std::string_view symbol) const override;
    std::string npcSymbol(EntityId entity) const override;
    uint64_t    gameTimeMs() const override;
    std::optional<ActiveWeaponInfo> activeWeapon(EntityId entity) const override;
    std::optional<EntityPose> entityPos(EntityId entity) const override;
    std::vector<EntityId>     entitiesInRadius(Vec3f center, float radiusCm) const override;
    TimeOfDay                 timeOfDay() const override;
    std::string_view          worldId() const override;
    int32_t                   levelOf(EntityId entity) const override;
    bool                      setLevel(EntityId entity, int32_t newLevel, int32_t lpDelta, int32_t hpDelta) override;

    bool     consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                         std::optional<float> minQuality, std::optional<float> minTemperature) override;
    ItemUid  giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                      const std::optional<ItemInstanceProps>& props) override;
    bool     setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) override;
    bool     modifyGold(EntityId entity, int64_t delta) override;
    bool     addXp(EntityId entity, int32_t amount) override;
    bool     modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) override;
    void     showToast(std::string_view message) override;

    void     syncQuest(const QuestRuntimeState& quest, std::string_view newEntry) override;
    bool     setRoutine(EntityId entity, std::string_view routineName) override;
    void     playDialogLines(EntityId player, EntityId npc, const std::vector<DialogLineDef>& lines) override;
    void     notifyModFact(const ModFact& fact) override;
    void     notifyCatalogChanged() override;
    void     showPanel(const PanelSpec& spec) override;
    void     closePanel() override;
    void     setHudWidget(const HudWidgetSpec& spec) override;
    void     removeHudWidget(std::string_view id) override;
    void     clearModHud(std::string_view modId) override;
    EntityId spawnNpc(std::string_view archetypeId, std::optional<Vec3f> pos, std::string_view waypoint) override;
    bool     despawnNpc(EntityId entity) override;
    ItemUid  spawnItem(std::string_view canonicalItemId, Vec3f pos, uint32_t count) override;
    ItemUid  spawnItemAtPoint(std::string_view canonicalItemId, std::string_view waypoint, uint32_t count) override;
    bool     playVideo(std::string_view videoName, bool skippable) override;
    bool     callStoryIr(std::string_view fnName, EntityId self, EntityId other,
                         const std::vector<int32_t>& intArgs) override;
    bool     killNpc(EntityId entity) override;
    std::optional<int32_t> storyConst(std::string_view name) const override;
    bool     canTeleport(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint) const override;
    bool     teleportEntity(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint,
                            std::optional<float> yaw) override;
    bool     setTime(int32_t hour, int32_t minute) override;
    bool     setWeather(std::string_view weather) override;
    bool     setCameraMode(std::string_view mode) override;
    bool     playSound(std::string_view soundName, std::optional<Vec3f> pos) override;

    bool             registerStatusDef(const StatusSpec& spec) override;
    void             pruneStatusDefs(const std::unordered_set<std::string>& keepIds) override;
    uint8_t          applyStatus(EntityId target, std::string_view statusId,
                                 EntityId source = EntityId{},
                                 uint64_t durationOverrideMs = 0,
                                 float magnitudeOverride = -1.f) override;
    bool             removeStatus(EntityId target, std::string_view statusId) override;
    size_t           dispelStatusByTag(EntityId target, uint32_t tagMask) override;
    bool             hasStatus(EntityId target, std::string_view statusId) const override;
    bool             hasStatusTag(EntityId target, uint32_t tagMask) const override;
    uint16_t         statusStacks(EntityId target, std::string_view statusId) const override;
    StatusModSummary statusModifiers(EntityId target) const override;

    int32_t          guild(EntityId entity) const override;
    bool             isPlayer(EntityId entity) const override;
    bool             isDead(EntityId entity) const override;
    bool             isUnconscious(EntityId entity) const override;
    int32_t          talent(EntityId entity, int32_t talentId) const override;
    int32_t          npcFlag(EntityId entity) const override;
    bool             hasTransform(EntityId entity) const override;

    bool             modifyTalent(EntityId entity, int32_t talentId, int32_t delta) override;
    bool             playVfx(std::string_view fxName, EntityId origin, EntityId target,
                             int32_t level, int32_t damage, int32_t damageType,
                             bool isProjectile) override;
    bool             playAnim(EntityId entity, std::string_view animName) override;
    bool             standup(EntityId entity, bool forceQuick) override;
    bool             printScreen(std::string_view msg, int32_t posX, int32_t posY,
                                 std::string_view font, int32_t timeSec) override;
    bool             showDocument(const DocumentOpenSpec& spec) override;
    bool             transformNpc(EntityId entity, std::string_view npcSymbol) override;
    bool             transformBack(EntityId entity) override;

    IScriptSymbolBridge* symbolBridge() const override { return symBridge; }
    void             setSymbolBridge(IScriptSymbolBridge* bridge) override { symBridge = bridge; }

    std::optional<int32_t> currentChapter() const override;
    bool             knowsStockDialog(std::string_view dialogId) const override;
    void             onChapterChanged(int32_t chapter, const ChapterDef* def) override;
    bool             fireTrigger(std::string_view triggerFn) override;
    std::string_view resolveString(std::string_view id) const override;

    using DocumentHandler    = std::function<bool(const DocumentOpenSpec&)>;
    using PrintScreenHandler = std::function<bool(std::string_view, int32_t, int32_t, std::string_view, int32_t)>;
    using TriggerHandler     = std::function<bool(std::string_view)>;
    using ReloadDataHandler  = std::function<bool(std::string&)>;
    void             setDocumentHandler(DocumentHandler handler) { docHandler = std::move(handler); }
    void             setPrintScreenHandler(PrintScreenHandler handler) { screenHandler = std::move(handler); }
    void             setTriggerHandler(TriggerHandler handler) { triggerHandler = std::move(handler); }
    void             setReloadDataHandler(ReloadDataHandler handler) { reloadDataHandler = std::move(handler); }
    bool             reloadModData(std::string& report) override;

    WaterQuerySample              waterAt(float xCm, float yCm, float zCm) const override;
    std::optional<WaterBodyState> waterBody(std::string_view bodyId) const override;
    std::optional<WaterPortState> waterSource(std::string_view sourceId) const override;
    std::optional<WaterPortState> waterSink(std::string_view sinkId) const override;
    bool                          validateWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                                  std::string& error) const override;
    bool                          applyWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                               std::string& error) override;
    WaterRollbackSnapshot         snapshotWaterState() const override;
    void                          restoreWaterState(const WaterRollbackSnapshot& snapshot) override;

  private:
    World&                        wrld;
    IScriptSymbolBridge*          symBridge = nullptr;
    DocumentHandler               docHandler;
    PrintScreenHandler            screenHandler;
    TriggerHandler                triggerHandler;
    ReloadDataHandler             reloadDataHandler;
    std::unordered_set<uint64_t>  transformedEntities;
  };

// Lightweight headless in-memory world adapter for `gothic-mod-runner` and fast C++ contract tests.
class HeadlessWorldAdapter final : public IWorldAdapter {
  public:
    struct Stack final {
      ItemUid                          uid{};
      std::string                      canonicalId;
      uint32_t                         count = 1;
      std::optional<ItemInstanceProps> props;
      };

    struct Actor final {
      EntityId                    id{};
      std::string                 name;
      std::string                 routine;
      int64_t                     gold  = 0;
      int32_t                     xp    = 0;
      int32_t                     level = 1;
      int32_t                     lp    = 0;
      int32_t                     guild = 0;
      int32_t                     flags = 0;
      bool                        dead        = false;
      bool                        unconscious = false;
      std::string                 transformedInto;
      std::map<int32_t, int32_t>  talents;
      EntityPose                  pose{};
      std::map<std::string, int32_t> attrs{
        {"hp", 100}, {"hp_max", 100}, {"mana", 50}, {"mana_max", 50}, {"str", 30}, {"dex", 20}
        };
      std::vector<Stack>          inventory;
      ItemUid                     equippedWeaponUid{};
      };

    struct GroundItem final {
      ItemUid     uid{};
      std::string canonicalId;
      Vec3f       pos{};
      uint32_t    count = 1;
      };

    explicit HeadlessWorldAdapter(const ContentRegistry& reg);
    ~HeadlessWorldAdapter() override;

    EntityId addActor(std::string name, bool isHero = false);
    EntityId addStation(std::string scheme);
    void     setGameTimeMs(uint64_t ms) noexcept;
    void     setWorldId(std::string id);
    bool     setActiveWorld(std::string_view worldRef);
    std::string activeWorld() const { return currentWorldId; }
    void     saveWaterSnapshot(Serialize& fout) const;
    bool     loadWaterSnapshot(Serialize& fin);
    WaterVolumes&       waterVolumes() noexcept { return waterVolumes_; }
    const WaterVolumes& waterVolumes() const noexcept { return waterVolumes_; }
    const std::map<std::string, WaterOverrideState, std::less<>>& waterOverrides() const noexcept {
      return waterOverrides_;
      }
    void     addWaypoint(std::string name, Vec3f pos) { waypoints[std::move(name)] = pos; }
    bool     equipWeapon(EntityId entity, ItemUid uid);

    const Actor* findActor(EntityId id) const;
    Actor*       findActor(EntityId id);
    const std::vector<std::string>&   toasts() const noexcept { return toastLog; }
    const std::vector<DialogLineDef>& dialogLog() const noexcept { return spokenLines; }
    const std::vector<ModFact>&       emittedFacts() const noexcept { return factLog; }
    uint32_t                          catalogChangeCount() const noexcept { return catalogChanges; }
    const std::optional<PanelSpec>&   activePanel() const noexcept { return currentPanel; }
    uint32_t                          panelCloseCount() const noexcept { return panelCloses; }
    const std::map<std::string, HudWidgetSpec>& activeHuds() const noexcept { return hudWidgets; }
    const std::vector<GroundItem>&    groundItems() const noexcept { return spawnedItems; }
    const std::string&                weather() const noexcept { return currentWeather; }
    const std::string&                cameraMode() const noexcept { return currentCameraMode; }
    const std::vector<std::string>&   soundLog() const noexcept { return playedSounds; }
    const std::vector<std::string>&   vfxLog() const noexcept { return playedVfx; }
    const std::vector<std::string>&   animLog() const noexcept { return playedAnims; }
    const std::vector<std::string>&   screenPrintLog() const noexcept { return screenPrints; }
    const std::vector<DocumentOpenSpec>& documentLog() const noexcept { return openedDocuments; }
    const std::vector<int32_t>&       chapterChangeLog() const noexcept { return chapterChanges; }
    const std::vector<std::string>&   firedTriggerLog() const noexcept { return firedTriggers; }
    const std::vector<std::string>&   videoLog() const noexcept { return playedVideos; }
    const std::vector<std::string>&   storyIrCallLog() const noexcept { return storyIrCalls; }
    void                              setStoryConst(std::string name, int32_t val) { storyConsts[std::move(name)] = val; }

    EntityId heroId() const override { return heroEnt; }
    bool     entityExists(EntityId id) const override;

    size_t   itemCount(EntityId entity, std::string_view canonicalItemId,
                       std::optional<float> minQuality = std::nullopt,
                       std::optional<float> minTemperature = std::nullopt) const override;
    int64_t  goldCount(EntityId entity) const override;
    int32_t  attribute(EntityId entity, std::string_view attrName) const override;
    std::optional<ItemInstanceProps> itemProps(EntityId entity, ItemUid uid) const override;
    std::string canonicalItemIdOf(EntityId entity, ItemUid uid) const override;

    EntityId    npcBySymbol(std::string_view symbol) const override;
    std::string npcSymbol(EntityId entity) const override;
    uint64_t    gameTimeMs() const override { return currentTimeMs; }
    std::optional<ActiveWeaponInfo> activeWeapon(EntityId entity) const override;
    std::optional<EntityPose> entityPos(EntityId entity) const override;
    std::vector<EntityId>     entitiesInRadius(Vec3f center, float radiusCm) const override;
    TimeOfDay                 timeOfDay() const override { return currentTime; }
    std::string_view          worldId() const override { return currentWorldId; }
    int32_t                   levelOf(EntityId entity) const override;
    bool                      setLevel(EntityId entity, int32_t newLevel, int32_t lpDelta, int32_t hpDelta) override;

    bool     consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                         std::optional<float> minQuality, std::optional<float> minTemperature) override;
    ItemUid  giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                      const std::optional<ItemInstanceProps>& props) override;
    bool     setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) override;
    bool     modifyGold(EntityId entity, int64_t delta) override;
    bool     addXp(EntityId entity, int32_t amount) override;
    bool     modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) override;
    void     showToast(std::string_view message) override;

    void     syncQuest(const QuestRuntimeState& quest, std::string_view newEntry) override;
    bool     setRoutine(EntityId entity, std::string_view routineName) override;
    void     playDialogLines(EntityId player, EntityId npc, const std::vector<DialogLineDef>& lines) override;
    void     notifyModFact(const ModFact& fact) override;
    void     notifyCatalogChanged() override;
    void     showPanel(const PanelSpec& spec) override;
    void     closePanel() override;
    void     setHudWidget(const HudWidgetSpec& spec) override;
    void     removeHudWidget(std::string_view id) override;
    void     clearModHud(std::string_view modId) override;
    EntityId spawnNpc(std::string_view archetypeId, std::optional<Vec3f> pos, std::string_view waypoint) override;
    bool     despawnNpc(EntityId entity) override;
    ItemUid  spawnItem(std::string_view canonicalItemId, Vec3f pos, uint32_t count) override;
    ItemUid  spawnItemAtPoint(std::string_view canonicalItemId, std::string_view waypoint, uint32_t count) override;
    bool     playVideo(std::string_view videoName, bool skippable) override;
    bool     callStoryIr(std::string_view fnName, EntityId self, EntityId other,
                         const std::vector<int32_t>& intArgs) override;
    bool     killNpc(EntityId entity) override;
    std::optional<int32_t> storyConst(std::string_view name) const override;
    bool     teleportEntity(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint,
                            std::optional<float> yaw) override;
    bool     setTime(int32_t hour, int32_t minute) override;
    bool     setWeather(std::string_view weather) override;
    bool     setCameraMode(std::string_view mode) override;
    bool     playSound(std::string_view soundName, std::optional<Vec3f> pos) override;

    bool             registerStatusDef(const StatusSpec& spec) override;
    void             pruneStatusDefs(const std::unordered_set<std::string>& keepIds) override;
    uint8_t          applyStatus(EntityId target, std::string_view statusId,
                                 EntityId source = EntityId{},
                                 uint64_t durationOverrideMs = 0,
                                 float magnitudeOverride = -1.f) override;
    bool             removeStatus(EntityId target, std::string_view statusId) override;
    size_t           dispelStatusByTag(EntityId target, uint32_t tagMask) override;
    bool             hasStatus(EntityId target, std::string_view statusId) const override;
    bool             hasStatusTag(EntityId target, uint32_t tagMask) const override;
    uint16_t         statusStacks(EntityId target, std::string_view statusId) const override;
    StatusModSummary statusModifiers(EntityId target) const override;
    void             advanceWorldSim(uint64_t dtMs) override;

    int32_t          guild(EntityId entity) const override;
    bool             isPlayer(EntityId entity) const override;
    bool             isDead(EntityId entity) const override;
    bool             isUnconscious(EntityId entity) const override;
    int32_t          talent(EntityId entity, int32_t talentId) const override;
    int32_t          npcFlag(EntityId entity) const override;
    bool             hasTransform(EntityId entity) const override;

    bool             modifyTalent(EntityId entity, int32_t talentId, int32_t delta) override;
    bool             playVfx(std::string_view fxName, EntityId origin, EntityId target,
                             int32_t level, int32_t damage, int32_t damageType,
                             bool isProjectile) override;
    bool             playAnim(EntityId entity, std::string_view animName) override;
    bool             standup(EntityId entity, bool forceQuick) override;
    bool             printScreen(std::string_view msg, int32_t posX, int32_t posY,
                                 std::string_view font, int32_t timeSec) override;
    bool             showDocument(const DocumentOpenSpec& spec) override;
    bool             transformNpc(EntityId entity, std::string_view npcSymbol) override;
    bool             transformBack(EntityId entity) override;

    IScriptSymbolBridge* symbolBridge() const override { return symBridge; }
    void             setSymbolBridge(IScriptSymbolBridge* bridge) override { symBridge = bridge; }

    void             onChapterChanged(int32_t chapter, const ChapterDef* def) override;
    bool             fireTrigger(std::string_view triggerFn) override;
    std::string_view resolveString(std::string_view id) const override;
    using ReloadDataHandler = std::function<bool(std::string&)>;
    void             setReloadDataHandler(ReloadDataHandler handler) { reloadDataHandler = std::move(handler); }
    bool             reloadModData(std::string& report) override {
      return reloadDataHandler ? reloadDataHandler(report) : false;
      }

    WaterQuerySample              waterAt(float xCm, float yCm, float zCm) const override;
    std::optional<WaterBodyState> waterBody(std::string_view bodyId) const override;
    std::optional<WaterPortState> waterSource(std::string_view sourceId) const override;
    std::optional<WaterPortState> waterSink(std::string_view sinkId) const override;
    bool                          validateWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                                  std::string& error) const override;
    bool                          applyWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                               std::string& error) override;
    WaterRollbackSnapshot         snapshotWaterState() const override;
    void                          restoreWaterState(const WaterRollbackSnapshot& snapshot) override;

    SimEventBus&        simEventBus() noexcept { return simEvents; }
    WorldScheduler&     worldScheduler() noexcept { return simScheduler; }
    StatusEffectSystem& statusEffects() noexcept { return statusSystem; }
    Npc*                npcHandleFor(EntityId entity) const noexcept;
    EntityId            entityIdFor(const Npc* handle) const noexcept;
    void                bindModHost(ModHost& host);

  private:
    void initStatusRuntime();
    void forgetActorStatus(const Actor* actor);
    void hydrateWaterFromDef(const WorldWaterDef& def);
    void ensureWaterStepScheduled();
    void syncWaterToCurrentTime() const;
    static void onWaterStepTask(void* ctx, void* arg0, uint64_t arg1);
    bool setWaterBodyOverrideLocal(std::string_view worldRef, const WaterBodyOverride& ov);
    bool setWaterPortOverrideLocal(std::string_view worldRef, const WaterPortOverride& ov);
    bool resetWaterBodyOverrideLocal(std::string_view worldRef, std::string_view bodyId);
    bool clearWaterBodyOverrideLocal(std::string_view worldRef, std::string_view bodyId);

    const ContentRegistry&               registry;
    IdGenerator                          ids;
    EntityId                             heroEnt{};
    uint64_t                             currentTimeMs = 0;
    TimeOfDay                            currentTime{1, 8, 0};
    std::string                          currentWorldId    = "headless";
    std::string                          currentWeather    = "clear";
    std::string                          currentCameraMode = "normal";
    std::map<std::string, Vec3f>         waypoints;
    std::map<uint64_t, Actor>            actors;
    std::unordered_map<const Npc*, EntityId> npcPtrToEntity;
    std::map<uint64_t, std::string>      stations;
    std::vector<GroundItem>              spawnedItems;
    std::vector<std::string>             toastLog;
    std::vector<DialogLineDef>           spokenLines;
    std::vector<ModFact>                 factLog;
    std::vector<std::string>             playedSounds;
    std::vector<std::string>             playedVfx;
    std::vector<std::string>             playedAnims;
    std::vector<std::string>             screenPrints;
    std::vector<DocumentOpenSpec>        openedDocuments;
    std::vector<int32_t>                 chapterChanges;
    std::vector<std::string>             firedTriggers;
    std::vector<std::string>             playedVideos;
    std::vector<std::string>             storyIrCalls;
    std::map<std::string, int32_t>       storyConsts;
    mutable std::string                  lastResolvedString;
    ReloadDataHandler                    reloadDataHandler;
    IScriptSymbolBridge*                 symBridge = nullptr;
    uint32_t                             catalogChanges = 0;
    std::optional<PanelSpec>             currentPanel;
    uint32_t                             panelCloses    = 0;
    std::map<std::string, HudWidgetSpec> hudWidgets;
    // Destroyed before `actors` / `npcPtrToEntity` during teardown.
    SimEventBus                          simEvents;
    WorldScheduler                       simScheduler;
    StatusEffectSystem                   statusSystem{simScheduler, simEvents};
    SimEventBus::Subscription            modStatusSub{};
    SimEventBus::Subscription            modDamageSub{};
    SimEventBus::Subscription            modLifecycleSub{};
    mutable WaterVolumes                 waterVolumes_;
    mutable uint64_t                     lastWaterStepMs_ = 0;
    WorldScheduler::Handle               waterStepTask_{};
    std::string                          activeWorldKey_;
    std::map<std::string, std::pair<std::string, WaterOverrideState>, std::less<>> parkedWorldWater_;
    std::map<std::string, WaterOverrideState, std::less<>> waterOverrides_;
  };

// Instantiate standalone data/worlds.json interactive mobs (anvils, chests, hearths, signs) into World.
size_t spawnStandaloneWorldMobs(World& world, bool startup);

} // namespace modkit
