#pragma once

#include "contentregistry.h"
#include "game/gamerules.h"
#include "rpg_combat_fsm.h"
#include "rpg_effects.h"
#include "rpg_perceptions.h"
#include "rpg_routines.h"
#include "rpg_rules.h"
#include "rpg_story.h"
#include "world/startupfloor.h"

#include <bitset>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace modkit {

class RpgStoryProgramRunner;
std::string_view dialogNpcSymbol(Npc& npc);

// Pure data + Luau implementation of GameRules for standalone `--game` RPG packages.
// Lives in the `rpg` layer with zero dependency on Daedalus, GameScript, or JIVAT_BASE.
class ModGameRules final : public GameRules {
  public:
    struct Config final {
      std::string gameId;
      std::string playerArchetype = "PC_HERO";
      uint32_t    rngSeed         = 0x52504731u; // "RPG1"
      std::function<uint32_t(uint32_t)> remapSavedItemId;
      std::function<uint32_t(uint32_t)> remapSavedNpcId;
      };

    ModGameRules();
    explicit ModGameRules(Config cfg);
    ~ModGameRules() override;

    void setContentRegistry(const ContentRegistry* reg);
    void applyWorldNavTolerances(std::string_view worldName);
    void setRemapCallback(std::function<uint32_t(uint32_t)> fn)    { config.remapSavedItemId = std::move(fn); }
    void setNpcRemapCallback(std::function<uint32_t(uint32_t)> fn) { config.remapSavedNpcId = std::move(fn); }
    void setCombatFormulaCallback(std::function<CombatFormulaResult(const CombatFormulaInput&)> fn) {
      combatFormulaFn = std::move(fn);
      }
    void setLevelUpCallback(RpgProgression::LevelUpFn fn) {
      levelUpFn = std::move(fn);
      combatCbTemplate.levelUpFn = levelUpFn;
      }
    const RpgProgression::LevelUpFn& levelUpCallback() const noexcept { return levelUpFn; }
    StartupFloor& startupFloor() noexcept { return floorDefer; }
    void setIsolatedRandom(const Npc* actor, uint32_t seed) {
      if(actor != nullptr)
        isolatedRandom[actor] = std::mt19937(seed);
      }
    void clearIsolatedRandom(const Npc* actor) { isolatedRandom.erase(actor); }
    void clearAllIsolatedRandom() { isolatedRandom.clear(); }
    void setRoutineEnterCallback(RpgRoutineRuntime::LifecycleHookFn fn) {
      routineEnterFn = std::move(fn);
      routineCbTemplate.onEnter = routineEnterFn;
      }
    void setRoutineExitCallback(RpgRoutineRuntime::LifecycleHookFn fn) {
      routineExitFn = std::move(fn);
      routineCbTemplate.onExit = routineExitFn;
      }
    void setDialogChoicesCallback(std::function<std::vector<DlgChoice>(Npc&, Npc&, bool)> fn) {
      dialogChoicesFn = std::move(fn);
      }
    void setWorldTriggerCallback(std::function<void(std::string_view)> fn) {
      worldTriggerFn = std::move(fn);
      }
    void setWorldTriggerHandledCallback(std::function<bool(std::string_view)> fn) {
      worldTriggerHandledFn = std::move(fn);
      }
    void setMobsiCondCallback(std::function<std::optional<int>(Npc&, std::string_view)> fn) {
      mobsiCondFn = std::move(fn);
      }
    void setMobsiUseCallback(std::function<bool(Npc&, std::string_view)> fn) {
      mobsiUseFn = std::move(fn);
      }
    RpgStoryProgramRunner*       storyPrograms() noexcept { return storyProgramRunner.get(); }
    const RpgStoryProgramRunner* storyPrograms() const noexcept { return storyProgramRunner.get(); }
    RpgStoryProgramRunner&       ensureStoryPrograms();
    void                         syncStockRoutineIds();
    void                         setModStateStore(ModStateStore* store)      { stateStorePtr = store; storyRuntime.setStateStore(store); }
    ModStateStore*         modStateStore() const noexcept { return stateStorePtr; }
    IScriptSymbolBridge*   symbolBridge() noexcept;
    const ContentRegistry* contentRegistry() const noexcept { return registry; }
    void setDocumentSink(DocumentSink sink)          { documentSink = std::move(sink); }
    void setMapSink(MapSink sink)                    { mapSink = std::move(sink); }
    void setPrintScreenHandler(PrintScreenHandler h) { printScreenHandler = std::move(h); }
    void setModHost(const ModHost* mh)               { modHostPtr = mh; }
    ItemEffectRuntime& itemEffectRuntime() noexcept  { return itemRuntime; }
    SpellRuntime&      spellEffectRuntime() noexcept { return spellRuntime; }
    const RpgRoutineRuntime& routineRuntime() const noexcept { return routineTable; }
    RpgStoryRuntime&         story() noexcept        { return storyRuntime; }
    const RpgStoryRuntime&   story() const noexcept  { return storyRuntime; }

    // Symbols and kinds.
    size_t           findSymbolIndex(std::string_view name) override;
    std::optional<size_t> findNpcInstance(std::string_view name) override;
    std::optional<size_t> findItemInstance(std::string_view name) override;
    std::string_view symbolName(size_t id) override;
    ScriptFn         findFunction(std::string_view name) override;
    int32_t          intSymbol(std::string_view name, int32_t fallback) override;
    std::optional<int32_t> intConstant(std::string_view name) const override;
    std::string_view stringSymbol(std::string_view name) override;
    const OwnSymbols* ownSymbols() const override;
    Npc*             directorNpc(std::string_view name) override;
    bool             isNpcInstance(size_t id) override;
    auto             npcRecord(size_t id) -> std::shared_ptr<NpcRecord> override;
    size_t           goldItemId() const override;
    std::string_view currencyName() const override;
    uint32_t         lockPickId() const override;

    // Creating, loading and binding NPC and item instances.
    auto     createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind) -> std::shared_ptr<NpcRecord> override;
    uint32_t initializeInstanceNpc(Npc& npc, size_t instance) override;
    auto     loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> override;
    auto     cloneNpc(const NpcRecord& src, Npc& owner, uint32_t kind) -> std::shared_ptr<NpcRecord> override;
    const NpcRecord* lastLoadedNpcScratch() const override;
    void     bindNpc(const std::shared_ptr<NpcRecord>& npc) override;
    auto     copyNpc(const std::shared_ptr<NpcRecord>& npc) -> std::shared_ptr<NpcRecord> override;
    void     restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) override;
    void     detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) override;
    Npc*     findNpc(NpcRecord* npc) override;
    auto     createItem(Item& owner, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> override;
    auto     createItem(size_t instance) -> std::shared_ptr<ItemRecord> override;
    auto     loadItem(Serialize& fin, Item& owner, uint32_t& kind) -> std::shared_ptr<ItemRecord> override;
    auto     cloneItem(const ItemRecord& src, Item& owner, uint32_t kind) -> std::shared_ptr<ItemRecord> override;
    void     attachItem(const std::shared_ptr<ItemRecord>& item, Item& owner) override;
    void     setInstanceNPC(std::string_view name, Npc& npc) override;
    void     setInstanceItem(Npc& holder, size_t itemId) override;

    // AI states and script calls.
    const AiState& aiState(ScriptFn id) override;
    void invokeState(const std::shared_ptr<NpcRecord>& npc, const std::shared_ptr<NpcRecord>& other, const char* name) override;
    int  invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) override;
    const ActivityEvents::Record* eventActivity(ScriptFn init) override;
    void runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) override;
    bool routineTimerDue(const Npc& npc, ScriptFn loop) const override;
    std::optional<gtime> monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const override;
    bool exchangeNpcRoutine(Npc& npc, std::string_view routineName) override;
    void invokeItem(Npc* npc, ScriptFn fn) override;
    void onUseItem(Npc& npc, Item& item) override;
    void onEquipItem(Npc& npc, Item& item, bool equip) override;
    int  invokeCond(Npc& npc, std::string_view func) override;
    void invokePickLock(Npc& npc, int success, int brokenOpen) override;
    void invokeRefreshAtInsert(Npc& npc) override;
    void invokeWorldTrigger(std::string_view fn) override;
    void useInteractive(const std::shared_ptr<NpcRecord>& npc, std::string_view func) override;
    AiStateTraits aiStateTraits(ScriptFn init) const override;
    ScriptFn playerPercAssessMagic() override;
    const PerDist& percRanges() const override;
    PerDist&       percRangesMut() noexcept { return perRanges; }
    const RpgPerceptionRuntime::PerceptionFnTable& perceptionFnTable() const;

    // Guilds and attitudes.
    const GuildTraits& guildTraits() const override { return guildTable.guildTraits(); }
    const GuildRecord& guildVal() const override    { return guildTable.guildValues(); }
    const RpgGuildTable& guildTableRef() const noexcept { return guildTable; }
    RpgGuildTable&       guildTableMut() noexcept       { return guildTable; }
    Attitude personAttitude(const Npc& a, const Npc& b) const override;
    Attitude guildAttitude(const Npc& a, const Npc& b) const override;
    bool isFriendlyFire(const Npc& src, const Npc& dst) const override;
    bool isGuildWolf(uint32_t guild) const override;
    bool isHumanGuild(uint32_t guild) const override;
    bool isBanditGuild(uint32_t guild) const override;
    std::string_view guildName(uint32_t guild) const override;

    // Damage and native combat tactics.
    DamageValue damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll = -1) override;
    DamageValue damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) override;
    float meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) override;
    DamageValue damageFall(Npc& npc, float speed) override;
    int32_t vanillaChance(int32_t hitChance, float distance) override;
    Damage rangeDamageValue(Npc& npc) override;
    int32_t damageTypeMask(Npc& npc) override;
    const FightTactic& fightAi(size_t tactic) override;
    float attackFinishDistance() override;

    // Spells.
    const SpellRecord& spellDesc(int32_t spellId) override;
    const VisualFx* spellVfx(int32_t spellId) override;
    PhysicalSpell physicalSpell(int32_t spellId) const override;
    std::string_view spellTag(int32_t spellId) const override;
    int32_t directRuneManaCost(int32_t spellId) override;
    int  invokeMana(Npc& npc, Npc* target, int mana) override;
    int  invokeManaRelease(Npc& npc, Npc* target, int mana) override;
    void invokeSpell(Npc& npc, Npc* target, Item& item) override;
    CollideMask canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) override;
    std::string_view spellCastAnim(Npc& npc, Item& item) override;
    int whirlwindDuration() override;

    // Messages and dialogue.
    AiOuputPipe* openAiOuput() override;
    AiOuputPipe* openDlgOuput(Npc& player, Npc& npc) override;
    auto dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc, const std::vector<uint32_t>& except, bool includeImp) -> std::vector<DlgChoice> override;
    void skipImportantInfos(Npc& npc, Npc& player) override;
    std::string_view messageFromSvm(std::string_view id, int voice) const override;
    std::string_view messageByName(std::string_view id) const override;
    uint32_t messageTime(std::string_view id) const override;
    std::string resolveOutputAudioCue(std::string_view id) const override;
    void printCannotUseError(Npc& npc, int32_t attribute, int32_t value) override;
    void printCannotCastError(Npc& npc, int32_t playerMagic, int32_t itemMagic) override;
    void printCannotBuyError(Npc& npc) override;
    void printMobMissingItem(Npc& npc) override;
    void printMobAnotherIsUsing(Npc& npc) override;
    void printMobMissingKey(Npc& npc) override;
    void printMobMissingKeyOrLockpick(Npc& npc) override;
    void printMobMissingLockpick(Npc& npc) override;
    void printMobTooFar(Npc& npc) override;
    void printNothingToGet() override;

    // Random numbers.
    uint32_t rand(uint32_t max, const Npc* actor = nullptr) override;
    std::string randomState(const Npc* actor) const override;
    void setSeed(uint32_t seed) override { rng.seed(seed); }
    void isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream) override;
    void clearIsolatedRandom() override { isolatedRandom.clear(); }
    void releaseIsolatedRandom(const Npc* actor) override { isolatedRandom.erase(actor); }

    // Focus.
    const FocusRecord& focusNorm() const override  { return fNorm;  }
    const FocusRecord& focusMelee() const override { return fMelee; }
    const FocusRecord& focusRange() const override { return fRange; }
    const FocusRecord& focusMage() const override  { return fMage;  }

    // Other game rules and startup placement.
    void tick(uint64_t dt) override;
    int  npcDamDiveTime() override;
    float tradeValueMultiplier() const override;
    float tradeBuyMultiplier() const override;
    BodyState schemeToBodystate(std::string_view scheme) override;
    int  playerHotKeyScreenMap(Npc& player) override;
    void playerHotLamePotion(Npc& player) override;
    void playerHotLameHeal(Npc& player) override;
    void onWldItemRemoved(const Item& item) override;
    void fixNpcPosition(Npc& npc, float angle, float distanceBias) override;
    void startupFloorForget(Npc& npc) override;
    void startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) override;
    void startupFloorBeforeKeep(Npc& npc) override;
    std::array<int32_t, 3> storyNpcTypes() override;
    size_t scriptStatePayloadSize() const override;
    IStoryScriptHost* storyHost() override { return declarativeStoryHost(); }
    const IStoryScriptHost* storyHost() const override { return declarativeStoryHost(); }
    IStoryScriptHost* declarativeStoryHost();
    const IStoryScriptHost* declarativeStoryHost() const;
    const QuestLog* rulesQuestLog() const override { return &storyRuntime.questLog(); }
    void syncModQuest(const QuestRuntimeState& quest, std::string_view newEntry) override {
      storyRuntime.syncQuest(quest, newEntry);
      }
    int32_t storyChapterValue() const override;
    bool hasKnownDialog(std::string_view dialogId) const override;
    void markKnownDialog(std::string_view dialogId);
    void setDialogOwner(uint32_t resident, uint32_t variant);
    uint32_t dialogOwner(uint32_t resident) const;
    bool isItemDisabledOrRemoved(uint32_t runtimeId) const;
    bool isNpcDisabledOrRemoved(uint32_t runtimeId) const;
    bool openModDocument(Npc& actor, const DocumentOpenSpec& spec) override {
      return documentSink ? documentSink(actor, spec) : false;
      }
    void savePerc(Serialize& fout) const;
    void loadPerc(Serialize& fin);
    void saveQuests(Serialize& fout);
    void loadQuests(Serialize& fin);
    void saveEffectState(Serialize& fout) const;
    void loadEffectState(Serialize& fin);
    void saveRulesState(Serialize& fout) const;
    void loadRulesState(Serialize& fin);

  private:
    static constexpr uint32_t kPlayerSymbolId = 1u;

    bool isPlayerInstanceId(size_t instance) const noexcept;
    const NpcArchetypeDef* resolveNpcArchetype(size_t instance) const;
    void applyArchetypeRecordFields(NpcRecord& rec, size_t instance, const NpcArchetypeDef* arch,
                                    bool preserveProgression) const;
    void initDefaults();
    void syncPatchCaches();
    void rebuildStateTraits();
    void rebuildPerceptionFnCache() const;
    void refreshInsertSymbolCache();
    ScriptFn resolveFunctionNoSlow(std::string_view name) const;
    RpgEffectEnv makeEffectEnv(World& wrld) const;
    void populateDefaultNpcRecord(NpcRecord& rec, size_t instance) const;
    std::shared_ptr<NpcInstance> makeDefaultNpcInstance(size_t instance) const;
    std::shared_ptr<NpcRecord> makeDefaultNpcRecord(size_t instance) const;
    std::string normalizeSymbol(std::string_view name) const;
    std::string_view uiText(std::string_view key, std::string_view fallback) const;
    void emitHeroFeedback(Npc* actor, std::string_view msgKey, std::string_view fallbackMsg,
                          std::string_view svmKey = {}, bool gesture = false);
    bool startHotkeyPotion(Npc& player, bool mana);
    bool useInstantHotkeyPotion(Npc& player, bool mana, std::string_view emptyKey, std::string_view fullKey);

    Config                 config;
    const ContentRegistry* registry      = nullptr;
    const ModHost*         modHostPtr    = nullptr;
    ModStateStore*         stateStorePtr = nullptr;

    RpgGuildTable      guildTable;
    RpgRoutineRuntime  routineTable;
    RpgStoryRuntime    storyRuntime;
    StartupFloor       floorDefer;
    std::unique_ptr<RpgStoryProgramRunner> storyProgramRunner;
    mutable std::unique_ptr<IStoryScriptHost> standaloneStoryHost;
    RulesDef           defaultRules{};
    FocusRecord   fNorm{}, fMelee{}, fRange{}, fMage{};
    PerDist     perRanges{};
    AiState     emptyState{};
    FightTactic defaultTactic{};
    ItemEffectRuntime  itemRuntime;
    SpellRuntime       spellRuntime;
    DocumentSink       documentSink;
    MapSink            mapSink;
    PrintScreenHandler printScreenHandler;
    std::unique_ptr<AiOuputPipe> nullPipe;
    mutable std::unique_ptr<IScriptSymbolBridge> stateSymbolBridge;
    std::function<CombatFormulaResult(const CombatFormulaInput&)> combatFormulaFn;
    RpgProgression::LevelUpFn                                     levelUpFn;
    RpgRoutineRuntime::LifecycleHookFn                            routineEnterFn;
    RpgRoutineRuntime::LifecycleHookFn                            routineExitFn;
    std::function<std::vector<DlgChoice>(Npc&, Npc&, bool)>       dialogChoicesFn;
    std::function<void(std::string_view)>                         worldTriggerFn;
    std::function<bool(std::string_view)>                         worldTriggerHandledFn;
    std::function<std::optional<int>(Npc&, std::string_view)>     mobsiCondFn;
    std::function<bool(Npc&, std::string_view)>                   mobsiUseFn;

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
      };

    std::mt19937 rng;
    std::unordered_map<const Npc*, std::mt19937> isolatedRandom;
    mutable std::unordered_map<std::string, uint32_t> msgTimings;
    std::unordered_set<std::string, TransparentStringHash, std::equal_to<>> knownDialogs;
    std::map<uint32_t, uint32_t> regionalDialogOwners;
    std::unordered_set<std::string, TransparentStringHash, std::equal_to<>> knownDialogsBareLower;
    int32_t                                     playerMapInstance = 0;
    float                                       viewTimePerChar   = 550.f;
    std::unordered_map<std::string, size_t>     symbolToId;
    std::unordered_map<size_t, std::string>     idToSymbol;
    std::unordered_map<const NpcRecord*, Npc*>  npcOwners;
    std::unordered_map<std::string, Npc*>       namedNpcs;
    struct StockDispatchTarget final {
      enum class Kind : uint8_t {
        None = 0,
        Combat,
        Perception,
        };
      Kind     kind      = Kind::None;
      uint16_t slotIndex = 0;
      };

    std::unordered_map<size_t, AiState>             stockCombatStates;
    std::unordered_map<size_t, StockDispatchTarget> stockDispatchCache;
    std::unordered_map<std::string, std::string> patchedUiStringKeys;
    std::unordered_map<std::string, std::string> patchedOuStringKeys;
    std::unordered_set<std::string>             removedStringKeys;
    std::unordered_set<uint32_t>                disabledItemRuntimeIds;
    std::unordered_set<uint32_t>                disabledNpcRuntimeIds;
    std::unordered_set<std::string>             npcInventoryReplacedIds;
    std::string                                 activeWorldName;

    // Hot-path caches refreshed in initDefaults() and syncPatchCaches().
    ScriptFn                                    cachedFnZsTalk{};
    mutable RpgPerceptionRuntime::PerceptionFnTable cachedPerceptionFns{};
    mutable uint64_t                            cachedPerceptionCatalogRev     = 0;
    mutable uint32_t                            cachedPerceptionRoutineRev     = 0;
    mutable bool                                cachedPerceptionFnsValid       = false;
    std::unordered_map<size_t, AiStateTraits>   stateTraits; // by init function, see rebuildStateTraits()
    size_t                                      cachedGoldItemId               = size_t(-1);
    size_t                                      cachedPlayerSymbolId           = size_t(-1);
    size_t                                      cachedRefreshClubId            = size_t(-1);
    uint64_t                                    cachedInsertSymCatalogRev      = 0;
    bool                                        cachedInsertSymValid           = false;
    std::optional<uint32_t>                     cachedPlayerRuntimeId;
    bool                                        cachedHasNpcAtPlayerFallbackId = false;
    std::bitset<GuildRecord::count>             wolfGuildMask;
    std::bitset<GuildRecord::count>             banditGuildMask;
    std::shared_ptr<NpcInstance>                getOrCreateNpcTemplate(uint32_t key);
    std::unordered_map<uint32_t, std::shared_ptr<NpcInstance>> npcTemplateCache;
    std::shared_ptr<NpcInstance>                emptyNpcTemplate;
    std::shared_ptr<NpcInstance>                loadNpcScratch;
    std::shared_ptr<ItemInstance>               getOrCreateItemTemplate(uint32_t key);
    std::unordered_map<uint32_t, std::shared_ptr<ItemInstance>> itemTemplateCache;
    std::shared_ptr<ItemInstance>               emptyItemTemplate;
    ItemRecord                                  loadItemScratch{};
    RpgCombatFsmRuntime::Callbacks              combatCbTemplate;
    RpgRoutineRuntime::RunCallbacks             routineCbTemplate;
    RpgPerceptionRuntime::Callbacks             perceptionCbTemplate;
  };

std::unique_ptr<IStoryScriptHost> makeStandaloneStoryHost(ModGameRules& rules);

} // namespace modkit
