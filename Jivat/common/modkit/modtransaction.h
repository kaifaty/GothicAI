#pragma once

#include "entityid.h"
#include "itemprops.h"
#include "modcombat.h"
#include "modnarrative.h"
#include "modstate.h"
#include "packagecommand.h"
#include "modv2schemas.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace modkit {

class ContentRegistry;
struct ComponentType;
struct ComponentUpdate;

struct ModEvent final {
  std::string                          name;
  std::map<std::string, ItemPropValue> payload;
  };

// Optional read/write bridge for legacy Daedalus globals & localized text symbols
// (implemented by GameSession / GameScript in gothic layer; nullptr in headless tests).
class IScriptSymbolBridge {
  public:
    virtual ~IScriptSymbolBridge() = default;
    virtual bool isChapterGlobal(std::string_view) const { return false; }
    virtual bool isProgramDialog(std::string_view) const { return false; }
    virtual std::optional<int32_t>     getInt(std::string_view symbol) const = 0;
    virtual bool                       setInt(std::string_view symbol, int32_t value) = 0;
    virtual std::optional<std::string> getText(std::string_view symbol) const = 0;
  };

struct DocumentPageSpec final {
  std::string              texture;
  std::string              font;
  std::vector<std::string> lines;
  std::array<int32_t, 4>   margins = {50, 50, 50, 50};
  int32_t                  scale   = 0;
  };

struct DocumentOpenSpec final {
  bool                          isMap = false;
  std::string                   level;
  std::array<int32_t, 4>        levelCoords = {};
  std::vector<DocumentPageSpec> pages;
  };

struct WaterQuerySample final {
  bool        submerged   = false;
  bool        hasSurfaceY = false;
  float       surfaceY    = 0.f;
  float       depth       = 0.f;
  Vec3f       flow{};
  float       viscosity   = 1.f;
  std::string bodyId;
  };

struct WaterBodyState final {
  std::string    id;
  WaterBodyShape shape        = WaterBodyShape::Box;
  float          level        = 0.f;
  float          defaultLevel = 0.f;
  float          minLevel     = 0.f;
  float          maxLevel     = 0.f;
  float          viscosity    = 1.f;
  float          recoveryRate = 25.f;
  Vec3f          flow{};
  bool           persistent   = false;
  uint32_t       ownerTag     = 0;
  };

struct WaterPortState final {
  std::string id;
  std::string bodyId;
  Vec3f       pos{};
  float       radius     = 0.f;
  float       rate       = 0.f;
  Vec3f       flow{};
  bool        enabled    = true;
  bool        persistent = false;
  uint32_t    ownerTag   = 0;
  };

struct TxWaterOp final {
  enum class Kind : uint8_t {
    SetLevel,
    SetFlow,
    SetViscosity,
    SetSource,
    SetSink,
    ResetBody,
    };

  Kind                       kind = Kind::SetLevel;
  std::string                id;
  std::optional<std::string> world;
  bool                       hasLevel      = false;
  float                      level         = 0.f;
  bool                       hasFlow       = false;
  Vec3f                      flow{};
  bool                       hasViscosity  = false;
  float                      viscosity     = 1.f;
  bool                       hasEnabled    = false;
  bool                       enabled       = true;
  bool                       hasRate       = false;
  float                      rate          = 0.f;
  bool                       hasRadius     = false;
  float                      radius        = 0.f;
  bool                       hasPersistent = false;
  bool                       persistent    = false;
  };

struct WaterRollbackSnapshot final {
  std::vector<WaterBodyState>                            bodies;
  std::vector<WaterPortState>                            sources;
  std::vector<WaterPortState>                            sinks;
  std::map<std::string, WaterOverrideState, std::less<>> overrides;
  std::map<std::string, WaterOverrideState, std::less<>> parked;
  bool                                                   valid = false;
  };

// Abstract world interface implemented by both RealWorldAdapter (Gothic2Notr)
// and HeadlessWorldAdapter (gothic-mod-runner / unit tests).
class IWorldAdapter {
  public:
    virtual ~IWorldAdapter() = default;

    virtual EntityId heroId() const = 0;
    // Public hero query must not pick a local view when several actors are controlled.
    virtual EntityId solePlayerId() const { return heroId(); }
    virtual bool     entityExists(EntityId id) const = 0;

    virtual size_t   itemCount(EntityId entity, std::string_view canonicalItemId,
                               std::optional<float> minQuality = std::nullopt,
                               std::optional<float> minTemperature = std::nullopt) const = 0;
    virtual int64_t  goldCount(EntityId entity) const = 0;
    virtual int32_t  attribute(EntityId entity, std::string_view attrName) const = 0;
    virtual std::optional<ItemInstanceProps> itemProps(EntityId entity, ItemUid uid) const = 0;
    virtual std::string canonicalItemIdOf(EntityId entity, ItemUid uid) const = 0;

    // Phase 3 narrative / NPC queries.
    virtual EntityId    npcBySymbol(std::string_view symbol) const { (void)symbol; return EntityId{}; }
    virtual std::string npcSymbol(EntityId entity) const { (void)entity; return {}; }
    virtual uint64_t    gameTimeMs() const { return 0; }
    // Phase 4 combat / equipment queries.
    virtual std::optional<ActiveWeaponInfo> activeWeapon(EntityId entity) const { (void)entity; return std::nullopt; }
    // SDK v2.0 spatial / world queries.
    virtual std::optional<EntityPose> entityPos(EntityId entity) const { (void)entity; return std::nullopt; }
    virtual std::vector<EntityId>     entitiesInRadius(Vec3f center, float radiusCm) const {
      (void)center; (void)radiusCm; return {};
      }
    virtual TimeOfDay                 timeOfDay() const { return TimeOfDay{}; }
    // The view lives as long as the world keeps its name.
    virtual std::string_view          worldId() const { return {}; }
    virtual int32_t                   levelOf(EntityId entity) const { (void)entity; return 1; }
    virtual bool                      setLevel(EntityId entity, int32_t newLevel, int32_t lpDelta, int32_t hpDelta) {
      (void)entity; (void)newLevel; (void)lpDelta; (void)hpDelta; return false;
      }

    // Mutations invoked exclusively during TxPlan::commit after full validation.
    virtual bool     consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                                 std::optional<float> minQuality, std::optional<float> minTemperature) = 0;
    virtual ItemUid  giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                              const std::optional<ItemInstanceProps>& props) = 0;
    virtual bool     setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) = 0;
    virtual bool     modifyGold(EntityId entity, int64_t delta) = 0;
    virtual bool     addXp(EntityId entity, int32_t amount) = 0;
    virtual bool     modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) = 0;
    virtual void     showToast(std::string_view message) = 0;

    // Phase 3 narrative / routine / AI-bridge mutations.
    virtual void     syncQuest(const QuestRuntimeState& quest, std::string_view newEntry) { (void)quest; (void)newEntry; }
    virtual bool     setRoutine(EntityId entity, std::string_view routineName) { (void)entity; (void)routineName; return false; }
    virtual void     playDialogLines(EntityId player, EntityId npc, const std::vector<DialogLineDef>& lines) {
      (void)player; (void)npc; (void)lines;
      }
    virtual void     notifyModFact(const ModFact& fact) { (void)fact; }
    virtual void     notifyCatalogChanged() {}
    // Phase 4 / Mod-UI v1.1 declarative UI panel & persistent HUD mutations.
    virtual void     showPanel(const PanelSpec& spec) { (void)spec; }
    virtual void     closePanel() {}
    virtual void     setHudWidget(const HudWidgetSpec& spec) { (void)spec; }
    virtual void     removeHudWidget(std::string_view id) { (void)id; }
    virtual void     clearModHud(std::string_view modId) { (void)modId; }
    // SDK v2.0 world / actor / environment mutations.
    virtual EntityId spawnNpc(std::string_view archetypeId, std::optional<Vec3f> pos, std::string_view waypoint) {
      (void)archetypeId; (void)pos; (void)waypoint; return EntityId{};
      }
    virtual bool     despawnNpc(EntityId entity) { (void)entity; return false; }
    virtual ItemUid  spawnItem(std::string_view canonicalItemId, Vec3f pos, uint32_t count) {
      (void)canonicalItemId; (void)pos; (void)count; return ItemUid{};
      }
    virtual ItemUid  spawnItemAtPoint(std::string_view canonicalItemId, std::string_view waypoint, uint32_t count) {
      (void)canonicalItemId; (void)waypoint; (void)count; return ItemUid{};
      }
    virtual bool     playVideo(std::string_view videoName, bool skippable) {
      (void)videoName; (void)skippable; return false;
      }
    virtual bool     callStoryIr(std::string_view fnName, EntityId self, EntityId other,
                                 const std::vector<int32_t>& intArgs) {
      (void)fnName; (void)self; (void)other; (void)intArgs; return false;
      }
    virtual bool     killNpc(EntityId entity) {
      (void)entity; return false;
      }
    virtual std::optional<int32_t> storyConst(std::string_view name) const {
      (void)name; return std::nullopt;
      }
    virtual bool     canTeleport(EntityId, std::optional<Vec3f>, std::string_view) const { return true; }
    virtual bool     teleportEntity(EntityId entity, std::optional<Vec3f> pos, std::string_view waypoint,
                                    std::optional<float> yaw) {
      (void)entity; (void)pos; (void)waypoint; (void)yaw; return false;
      }
    virtual bool     setTime(int32_t hour, int32_t minute) { (void)hour; (void)minute; return false; }
    virtual bool     setWeather(std::string_view weather) { (void)weather; return false; }
    virtual bool     setCameraMode(std::string_view mode) { (void)mode; return false; }
    virtual bool     playSound(std::string_view soundName, std::optional<Vec3f> pos) {
      (void)soundName; (void)pos; return false;
      }

    // Event-driven status effect system queries & mutations (backed by WorldScheduler + SimEventBus).
    virtual bool             registerStatusDef(const StatusSpec& spec) { (void)spec; return false; }
    virtual void             pruneStatusDefs(const std::unordered_set<std::string>& keepIds) { (void)keepIds; }
    virtual uint8_t          applyStatus(EntityId target, std::string_view statusId,
                                         EntityId source = EntityId{},
                                         uint64_t durationOverrideMs = 0,
                                         float magnitudeOverride = -1.f) {
      (void)target; (void)statusId; (void)source; (void)durationOverrideMs; (void)magnitudeOverride;
      return 6; // StatusEffectSystem::ApplyResult::InvalidTarget
      }
    virtual bool             removeStatus(EntityId target, std::string_view statusId) {
      (void)target; (void)statusId; return false;
      }
    virtual size_t           dispelStatusByTag(EntityId target, uint32_t tagMask) {
      (void)target; (void)tagMask; return 0;
      }
    virtual bool             hasStatus(EntityId target, std::string_view statusId) const {
      (void)target; (void)statusId; return false;
      }
    virtual bool             hasStatusTag(EntityId target, uint32_t tagMask) const {
      (void)target; (void)tagMask; return false;
      }
    virtual uint16_t         statusStacks(EntityId target, std::string_view statusId) const {
      (void)target; (void)statusId; return 0;
      }
    virtual StatusModSummary statusModifiers(EntityId target) const {
      (void)target; return StatusModSummary{};
      }
    virtual void             advanceWorldSim(uint64_t dtMs) { (void)dtMs; }

    // M5a item/spell parity queries, mutations, and legacy symbol bridge hooks.
    virtual int32_t              guild(EntityId entity) const { (void)entity; return 0; }
    virtual bool                 isPlayer(EntityId entity) const { (void)entity; return false; }
    virtual bool                 isDead(EntityId entity) const { (void)entity; return false; }
    virtual bool                 isUnconscious(EntityId entity) const { (void)entity; return false; }
    virtual int32_t              talent(EntityId entity, int32_t talentId) const {
      (void)entity; (void)talentId; return 0;
      }
    virtual int32_t              npcFlag(EntityId entity) const { (void)entity; return 0; }
    virtual bool                 hasTransform(EntityId entity) const { (void)entity; return false; }

    virtual bool                 modifyTalent(EntityId entity, int32_t talentId, int32_t delta) {
      (void)entity; (void)talentId; (void)delta; return false;
      }
    virtual bool                 playVfx(std::string_view fxName, EntityId origin, EntityId target,
                                         int32_t level, int32_t damage, int32_t damageType,
                                         bool isProjectile) {
      (void)fxName; (void)origin; (void)target; (void)level; (void)damage;
      (void)damageType; (void)isProjectile; return false;
      }
    virtual bool                 playAnim(EntityId entity, std::string_view animName) {
      (void)entity; (void)animName; return false;
      }
    virtual bool                 standup(EntityId entity, bool forceQuick) {
      (void)entity; (void)forceQuick; return false;
      }
    virtual bool                 printScreen(std::string_view msg, int32_t posX, int32_t posY,
                                             std::string_view font, int32_t timeSec) {
      (void)msg; (void)posX; (void)posY; (void)font; (void)timeSec; return false;
      }
    virtual bool                 showDocument(const DocumentOpenSpec& spec) {
      (void)spec; return false;
      }
    virtual bool                 transformNpc(EntityId entity, std::string_view npcSymbol) {
      (void)entity; (void)npcSymbol; return false;
      }
    virtual bool                 transformBack(EntityId entity) { (void)entity; return false; }

    virtual IScriptSymbolBridge* symbolBridge() const { return nullptr; }
    virtual void                 setSymbolBridge(IScriptSymbolBridge* bridge) { (void)bridge; }

    // M5d story/chapter/trigger/string callbacks.
    virtual std::optional<int32_t> currentChapter() const {
      return std::nullopt;
      }
    virtual bool                 knowsStockDialog(std::string_view dialogId) const {
      (void)dialogId; return false;
      }
    virtual void                 onChapterChanged(int32_t chapter, const ChapterDef* def) {
      (void)chapter; (void)def;
      }
    virtual bool                 fireTrigger(std::string_view triggerFn) {
      (void)triggerFn; return false;
      }
    virtual std::string_view     resolveString(std::string_view id) const {
      (void)id; return {};
      }

    // M6c hot data + script reload hook (returns false when unavailable on this adapter).
    virtual bool                 reloadModData(std::string& report) {
      (void)report; return false;
      }

    // Water volume queries & transactional mutation helpers (SDK v4).
    virtual WaterQuerySample              waterAt(float xCm, float yCm, float zCm) const {
      (void)xCm; (void)yCm; (void)zCm; return {};
      }
    virtual std::optional<WaterBodyState> waterBody(std::string_view bodyId) const {
      (void)bodyId; return std::nullopt;
      }
    virtual std::optional<WaterPortState> waterSource(std::string_view sourceId) const {
      (void)sourceId; return std::nullopt;
      }
    virtual std::optional<WaterPortState> waterSink(std::string_view sinkId) const {
      (void)sinkId; return std::nullopt;
      }
    virtual bool                          validateWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                                          std::string& error) const {
      (void)op; (void)registry;
      error = "water operations are not supported on this world adapter";
      return false;
      }
    virtual bool                          applyWaterOp(const TxWaterOp& op, const ContentRegistry& registry,
                                                       std::string& error) {
      (void)op; (void)registry;
      error = "water operations are not supported on this world adapter";
      return false;
      }
    virtual WaterRollbackSnapshot         snapshotWaterState() const { return {}; }
    virtual void                          restoreWaterState(const WaterRollbackSnapshot& snapshot) {
      (void)snapshot;
      }
  };

// Atomic transaction plan collected during `world.transaction(function(tx) ... end)`.
// Validates all preconditions before mutating the world or ModState.
class TxPlan final {
  public:
    explicit TxPlan(std::string modId) : ownerMod(std::move(modId)) {}

    void addConsumeItem(EntityId entity, std::string itemId, uint32_t count,
                        std::optional<float> minQuality = std::nullopt,
                        std::optional<float> minTemperature = std::nullopt);
    void addGiveItem(EntityId entity, std::string itemId, uint32_t count,
                     std::optional<ItemInstanceProps> props = std::nullopt);
    void addSetItemProps(EntityId entity, ItemUid uid, ItemInstanceProps props);
    void addModifyGold(EntityId entity, int64_t delta);
    void addXp(EntityId entity, int32_t amount);
    void addModifyAttr(EntityId entity, std::string attrName, int32_t delta);
    void addSetState(std::string key, ItemPropValue value, std::string scope = {});
    std::vector<std::pair<uint32_t,ModEvent>> notifications;
    void addOpenDoor();
    void addComponentTimer(std::string event, uint32_t delay, std::string value);
    bool stageComponent(const ComponentType& type, ComponentUpdate& result, std::string& error) const;
    void addOnceKey(std::string key);
    void addEmitEvent(std::string eventName, std::map<std::string, ItemPropValue> payload);
    void addToast(std::string message);

    // Phase 3 transactional narrative & AI-fact operations.
    void addQuestStart(std::string questId, std::string title, QuestSection section = QuestSection::Mission);
    void addQuestEntry(std::string questId, std::string entry);
    void addQuestStatus(std::string questId, QuestStatus status);
    void addModifyReputation(std::string factionId, int32_t delta);
    void addSetRoutine(EntityId entity, std::string routineName);
    void addEmitFact(ModFact fact);

    // Phase 4 / Mod-UI v1.1 declarative UI panel & HUD operations.
    void addShowPanel(PanelSpec spec);
    void addClosePanel();
    void addSetHud(HudWidgetSpec spec);
    void addRemoveHud(std::string hudId);

    // SDK v2.0 world / actor / environment operations.
    void addSpawnNpc(std::string archetypeId, std::optional<Vec3f> pos, std::string waypoint = {});
    void addDespawnNpc(EntityId entity);
    void addSpawnItem(std::string itemId, Vec3f pos, uint32_t count = 1);
    void addTeleport(EntityId entity, std::optional<Vec3f> pos, std::string waypoint = {},
                     std::optional<float> yaw = std::nullopt);
    void addSetTime(int32_t hour, int32_t minute);
    void addSetWeather(std::string weather);
    void addSetCameraMode(std::string mode);
    void addPlaySound(std::string soundName, std::optional<Vec3f> pos = std::nullopt);

    // Event-driven status effect operations.
    void addApplyStatus(EntityId target, std::string statusId, EntityId source = EntityId{},
                        uint64_t durationMs = 0, float magnitude = -1.f);
    void addRemoveStatus(EntityId target, std::string statusId);
    void addDispelStatus(EntityId target, uint32_t tagMask);

    // M5a item/spell parity transactional operations.
    void addModifyTalent(EntityId entity, int32_t talentId, int32_t delta);
    void addPlayVfx(std::string fxName, EntityId origin, EntityId target,
                    int32_t level = 0, int32_t damage = 0, int32_t damageType = 0,
                    bool isProjectile = false);
    void addPlayAnim(EntityId entity, std::string animName);
    void addStandup(EntityId entity, bool forceQuick = false);
    void addPrintScreen(std::string message, int32_t posX = -1, int32_t posY = -1,
                        std::string font = {}, int32_t timeSec = 2);
    void addShowDocument(DocumentOpenSpec spec);
    void addTransformNpc(EntityId entity, std::string npcSymbol);
    void addTransformBack(EntityId entity);

    // M5d/M8a story & world-transition transactional operations.
    void addSetStoryFlag(std::string flagName, int32_t value);
    void addAddStoryFlag(std::string flagName, int32_t delta);
    void addSetChapter(int32_t chapter);
    void addMarkDialogKnown(std::string npcSymbol, std::string dialogId);
    void addFireTrigger(std::string triggerFn);
    void addPlayDialogLine(EntityId player, EntityId npc, DialogLineDef line);
    void addSpawnItemAtPoint(std::string itemId, std::string waypoint, uint32_t count = 1);
    void addPlayVideo(std::string videoName, bool skippable = false);
    void addCallStoryIr(std::string fnOrStepsJson, EntityId self = EntityId{}, EntityId other = EntityId{},
                        std::vector<int32_t> intArgs = {}, std::string npcSymbol = {});
    void addKillNpc(EntityId entity);

    // SDK v4 water mutations.
    void addSetWaterLevel(std::string bodyId, float level,
                          std::optional<bool> persistent = std::nullopt,
                          std::optional<std::string> world = std::nullopt);
    void addSetWaterFlow(std::string bodyId, Vec3f flow,
                         std::optional<bool> persistent = std::nullopt,
                         std::optional<std::string> world = std::nullopt);
    void addSetWaterViscosity(std::string bodyId, float viscosity,
                              std::optional<bool> persistent = std::nullopt,
                              std::optional<std::string> world = std::nullopt);
    void addSetWaterSource(std::string sourceId,
                           std::optional<bool> enabled,
                           std::optional<float> rate,
                           std::optional<Vec3f> flow,
                           std::optional<float> radius,
                           std::optional<bool> persistent,
                           std::optional<std::string> world);
    void addSetWaterSink(std::string sinkId,
                         std::optional<bool> enabled,
                         std::optional<float> rate,
                         std::optional<Vec3f> flow,
                         std::optional<float> radius,
                         std::optional<bool> persistent,
                         std::optional<std::string> world);
    void addResetWaterBody(std::string bodyId, std::optional<std::string> world = std::nullopt);

    std::vector<TxWaterOp> waterOps;

    bool hasPendingOnceKey(std::string_view key) const;
    std::vector<EntityId> xpTargets() const;
    const std::string& modId() const noexcept { return ownerMod; }

    bool validate(const IWorldAdapter& world, const ContentRegistry& registry,
                  const ModStateStore& state, std::string& error) const;

    struct StoryHooks final {
      std::function<bool(int32_t)> advanceChapter;
      };

    bool commit(IWorldAdapter& world, const ContentRegistry& registry, ModStateStore& state,
                std::vector<ModEvent>& outEvents, std::vector<ItemUid>& outGivenUids,
                std::string& error, const StoryHooks& storyHooks = {}) const;

  private:
    enum class OpKind : uint8_t {
      ConsumeItem,
      GiveItem,
      SetItemProps,
      ModifyGold,
      AddXp,
      ModifyAttr,
      Package,
      MarkOnce,
      EmitEvent,
      Toast,
      QuestStart,
      QuestEntry,
      QuestStatusOp,
      ModifyReputation,
      SetRoutine,
      EmitFact,
      ShowPanel,
      ClosePanel,
      SetHud,
      RemoveHud,
      SpawnNpc,
      DespawnNpc,
      SpawnItem,
      Teleport,
      SetWeather,
      SetCameraMode,
      PlaySound,
      ApplyStatus,
      RemoveStatus,
      DispelStatus,
      ModifyTalent,
      PlayVfx,
      PlayAnim,
      Standup,
      PrintScreen,
      ShowDocument,
      TransformNpc,
      TransformBack,
      SetStoryFlag,
      AddStoryFlag,
      SetChapter,
      MarkDialogKnown,
      OpenDoor,
      ComponentTimer,
      FireTrigger,
      PlayDialogLine,
      SpawnItemAtPoint,
      PlayVideo,
      CallStoryIr,
      KillNpc,
      WaterOp,
      };

    struct Op final {
      OpKind                           kind = OpKind::Toast;
      EntityId                         entity{};
      EntityId                         sourceEntity{};
      ItemUid                          itemUid{};
      std::string                      strA;
      std::string                      strB;
      uint32_t                         count   = 0;
      uint32_t                         tagMask = 0;
      uint64_t                         uint64A = 0;
      float                            floatA  = -1.f;
      int64_t                          delta   = 0;
      int32_t                          intA  = 0;
      int32_t                          intB  = 0;
      int32_t                          intC  = 0;
      bool                             boolA = false;
      std::optional<Vec3f>             pos;
      std::optional<float>             yaw;
      QuestSection                     questSection = QuestSection::Mission;
      QuestStatus                      questStatus  = QuestStatus::None;
      std::optional<float>             minQuality;
      std::optional<float>             minTemperature;
      std::optional<ItemInstanceProps> props;
      std::optional<ModFact>           fact;
      std::optional<PanelSpec>         panel;
      std::optional<HudWidgetSpec>     hud;
      std::optional<DocumentOpenSpec>  document;
      std::optional<DialogLineDef>     dialogLine;
      PackageCommand                   command;
      std::map<std::string, ItemPropValue> payload;
      std::vector<int32_t>             intArgs;
      };

    std::string     ownerMod;
    std::vector<Op> ops;
  };

} // namespace modkit
