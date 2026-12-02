#pragma once

#include "entityid.h"
#include "itemprops.h"
#include "modcombat.h"
#include "modnarrative.h"
#include "modstate.h"
#include "modv2schemas.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

class ContentRegistry;

struct ModEvent final {
  std::string                          name;
  std::map<std::string, ItemPropValue> payload;
  };

// Data-only status effect specification bridged between Luau mods (`status.register`)
// and World's sparse event-driven StatusEffectSystem.
struct StatusSpec final {
  std::string id;
  uint32_t    tags                = 0;
  uint32_t    dispelsTags         = 0;
  uint32_t    blockedByTags       = 0;
  uint8_t     stackPolicy         = 0; // 0=Refresh, 1=Stack, 2=ReplaceStrongest, 3=Independent
  uint16_t    maxStacks           = 1;
  uint64_t    durationMs          = 0; // 0 = permanent until removed/dispelled
  uint64_t    tickIntervalMs      = 0; // 0 = no periodic tick
  float       magnitude           = 1.f;
  float       damageOutgoingScale = 1.f;
  float       damageIncomingScale = 1.f;
  float       moveSpeedScale      = 1.f;
  float       staminaRegenScale   = 1.f;
  int32_t     armorFlat           = 0;
  int32_t     hpTickDelta         = 0;
  int32_t     manaTickDelta       = 0;
  };

struct StatusModSummary final {
  float   damageOutgoingScale = 1.f;
  float   damageIncomingScale = 1.f;
  float   moveSpeedScale      = 1.f;
  float   staminaRegenScale   = 1.f;
  int32_t armorFlat           = 0;
  };

// Abstract world interface implemented by both RealWorldAdapter (Gothic2Notr)
// and HeadlessWorldAdapter (gothic-mod-runner / unit tests).
class IWorldAdapter {
  public:
    virtual ~IWorldAdapter() = default;

    virtual EntityId heroId() const = 0;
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
    virtual std::string               worldId() const { return {}; }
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
    void addSetState(std::string key, ItemPropValue value);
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

    bool hasPendingOnceKey(std::string_view key) const;
    std::vector<EntityId> xpTargets() const;
    const std::string& modId() const noexcept { return ownerMod; }

    bool validate(const IWorldAdapter& world, const ContentRegistry& registry,
                  const ModStateStore& state, std::string& error) const;

    bool commit(IWorldAdapter& world, const ContentRegistry& registry, ModStateStore& state,
                std::vector<ModEvent>& outEvents, std::vector<ItemUid>& outGivenUids,
                std::string& error) const;

  private:
    enum class OpKind : uint8_t {
      ConsumeItem,
      GiveItem,
      SetItemProps,
      ModifyGold,
      AddXp,
      ModifyAttr,
      SetState,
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
      SetTime,
      SetWeather,
      SetCameraMode,
      PlaySound,
      };

    struct Op final {
      OpKind                           kind = OpKind::Toast;
      EntityId                         entity{};
      ItemUid                          itemUid{};
      std::string                      strA;
      std::string                      strB;
      uint32_t                         count = 0;
      int64_t                          delta = 0;
      int32_t                          intA  = 0;
      int32_t                          intB  = 0;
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
      ItemPropValue                    stateVal;
      std::map<std::string, ItemPropValue> payload;
      };

    std::string     ownerMod;
    std::vector<Op> ops;
  };

} // namespace modkit
