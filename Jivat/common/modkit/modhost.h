#pragma once

#include "contentregistry.h"
#include "entityid.h"
#include "itemprops.h"
#include "modcombat.h"
#include "modstate.h"
#include "modtransaction.h"
#include "scriptvm.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class SaveArchive;
struct lua_State;

namespace modkit {

struct ComponentType;
struct ComponentCall;
struct ComponentUpdate;

struct ModHostConfig final {
  size_t   memoryLimitBytes       = ScriptVm::MemoryLimitBytes;
  uint32_t cpuBudgetUs            = ScriptVm::CpuBudgetUs;
  uint32_t initBudgetUs           = ScriptVm::InitBudgetUs; // init, hot reload and save migrations
  uint32_t syncHookBudgetUs       = 250u;               // <= 0.25 ms for synchronous combat/spell/tooltip hooks
  uint32_t maxEventDepth          = 8u;
  uint32_t quarantineFaultLimit   = 5u;                 // consecutive faults before auto-disable (0 = never)
  };

struct ModStatus final {
  std::string id;
  std::string version;
  uint32_t    stateSchema = 1;
  bool        enabled     = true;
  uint32_t    faultCount  = 0;
  size_t      liveBytes   = 0;
  size_t      peakBytes   = 0;
  std::string lastError;
  };

struct CraftResult final {
  bool                 ok = false;
  std::string          error;
  std::vector<ItemUid> createdUids;
  };

struct ItemUseHookInput;
struct ItemEquipHookInput;
struct SpellManaHookInput;
struct SpellManaHookResult;
struct SpellExecuteHookInput;
struct RoutineLifecycleHookInput;
struct RoutineLifecycleHookResult;
struct DialogCanShowHookInput;
struct DialogCanShowHookResult;
struct DialogChoicesHookInput;
struct DialogExecHookInput;
struct DialogExecHookResult;
struct ChapterEnterHookInput;
struct ChapterEnterHookResult;
struct TriggerFireHookInput;
struct TriggerFireHookResult;
struct WorldEnterHookInput;
struct WorldEnterHookResult;
struct WorldLeaveHookInput;
struct PerceptionAssessHookInput;
struct PerceptionAssessHookResult;
struct AiStateHookInput;
struct AiStateHookResult;
struct CrimeReportHookInput;
struct CrimeReportHookResult;
struct CombatDodgeHookInput;
struct CombatDodgeHookResult;
struct AiToolCallHookInput;
struct AiToolCallHookResult;

// Sandboxed Luau mod runtime (1 isolated lua_State per mod, external watchdog CPU budget,
// bounded allocator, atomic world.transaction, persistent ModState + schema migrations, hot reload).
class ModHost final {
  public:
    explicit ModHost(ModHostConfig cfg = {});
    ~ModHost();

    ModHost(const ModHost&)            = delete;
    ModHost& operator=(const ModHost&) = delete;

    // Discovers `*/mod.json` under `modsRoot`, resolves deterministic load order,
    // runs Data Stage Pass 1 + Pass 2 into `registry`, freezes `registry`, and loads Luau scripts.
    // The slot preflight and runtime share both data passes. No script is initialized here.
    static bool populateRegistryFromManifests(const std::vector<ModManifest>& manifests,
                                       const std::map<std::string, std::filesystem::path>& dirByMod,
                                       ContentRegistry& registry,
                                       bool registerGothicStockBase,
                                       std::vector<std::string>& warnings,
                                       std::string& error,
                                       ReloadRecord* record = nullptr);

    // Callers may pre-populate `registry` with stock items (`registerStockItem`) before calling.
    bool loadFromDirectory(const std::filesystem::path& modsRoot,
                           ContentRegistry& registry,
                           std::vector<std::string>& warnings,
                           std::string& error);

    // Loads a root game package (`base_gothic` or standalone `ashvale_demo`) at position 0
    // followed by optional addon mods from `extraModsRoot`, tagging saves with `game_id`.
    bool loadGamePackage(const std::filesystem::path& gameDir,
                         const std::filesystem::path& extraModsRoot,
                         ContentRegistry& registry,
                         bool registerGothicStockBaseFallback,
                         std::vector<std::string>& warnings,
                         std::string& error);

    // Loads a standalone game package (`kind == "game"`) plus optional addon mods from `extraModsRoot`,
    // without calling `registerStockBase()`, and tags v58 saves with `game_id`.
    bool loadStandaloneGame(const std::filesystem::path& gameDir,
                            const std::filesystem::path& extraModsRoot,
                            ContentRegistry& registry,
                            std::vector<std::string>& warnings,
                            std::string& error);

    // Loads a single mod or game package directory (for `--validate-package`).
    bool loadSinglePackage(const std::filesystem::path& pkgDir,
                           ContentRegistry& registry,
                           std::vector<std::string>& warnings,
                           std::string& error);

    std::string_view             activeGameId() const noexcept { return gameId; }
    const std::filesystem::path& activeGameDir() const noexcept { return activeGamePath; }
    std::filesystem::path        activeAiPackDir() const;

    std::vector<std::shared_ptr<const ComponentType>> componentTypes() const;
    bool invokeComponent(const ComponentCall& call, ComponentUpdate& update, std::string& error);

    bool hasMods() const noexcept { return !mods.empty(); }
    bool hasSavedNpcRemap() const noexcept { return savedNpcRemapPresent; }
    bool hasDamageHook()        const noexcept { return (fastFlags & FlagDamageHook)        != 0; }
    bool hasSpellCastHook()     const noexcept { return (fastFlags & FlagSpellCastHook)     != 0; }
    bool hasLootRollHook()      const noexcept { return (fastFlags & FlagLootRollHook)      != 0; }
    bool hasTooltipHook()       const noexcept { return (fastFlags & FlagTooltipHook)       != 0; }
    bool hasCombatHitListener() const noexcept { return (fastFlags & FlagCombatHitListener) != 0; }
    bool hasSpellCastListener() const noexcept { return (fastFlags & FlagSpellCastListener) != 0; }
    bool hasCombatFormulaHook()    const noexcept { return (fastFlags & FlagCombatFormulaHook)    != 0; }
    bool hasLevelUpHook()          const noexcept { return (fastFlags & FlagLevelUpHook)          != 0; }
    bool hasStatusChangedListener() const noexcept { return (fastFlags & FlagStatusChangedListener) != 0; }
    bool hasSimDamageListener()    const noexcept { return (fastFlags & FlagSimDamageListener)    != 0; }
    bool hasNpcLifecycleListener() const noexcept { return (fastFlags & FlagNpcLifecycleListener) != 0; }
    bool hasTradeQuoteHook()       const noexcept { return (fastFlags & FlagTradeQuoteHook)       != 0; }
    bool hasRoutineEnterHook()     const noexcept { return (fastFlags & FlagRoutineEnterHook)     != 0; }
    bool hasRoutineExitHook()      const noexcept { return (fastFlags & FlagRoutineExitHook)      != 0; }
    bool hasDialogCanShowHook()    const noexcept { return (fastFlags & FlagDialogCanShowHook)    != 0; }
    bool hasDialogExecHook()       const noexcept { return (fastFlags & FlagDialogExecHook)       != 0; }
    bool hasDialogChoicesHook()    const noexcept { return (fastFlags & FlagDialogChoicesHook)    != 0; }
    bool hasChapterEnterHook()     const noexcept { return (fastFlags & FlagChapterEnterHook)     != 0; }
    bool hasTriggerFireHook()      const noexcept { return (fastFlags & FlagTriggerFireHook)      != 0; }
    bool hasQuestChangedListener() const noexcept { return (fastFlags & FlagQuestChangedListener) != 0; }
    bool hasWorldEnterHook()       const noexcept { return (fastFlags & FlagWorldEnterHook)       != 0; }
    bool hasWorldLeaveHook()       const noexcept { return (fastFlags & FlagWorldLeaveHook)       != 0; }
    bool hasPerceptionAssessHook() const noexcept { return (fastFlags & FlagPerceptionAssessHook) != 0; }
    bool hasAiStateEnterHook()     const noexcept { return (fastFlags & FlagAiStateEnterHook)     != 0; }
    bool hasAiStateExitHook()      const noexcept { return (fastFlags & FlagAiStateExitHook)      != 0; }
    bool hasCrimeReportHook()      const noexcept { return (fastFlags & FlagCrimeReportHook)      != 0; }
    bool hasCombatDodgeHook()      const noexcept { return (fastFlags & FlagCombatDodgeHook)      != 0; }
    bool hasAiToolCallHook()       const noexcept { return (fastFlags & FlagAiToolCallHook)       != 0; }
    bool hasRoutineEnterHookFor(std::string_view stateId) const;
    bool hasRoutineExitHookFor(std::string_view stateId) const;
    RoutineLifecycleHookResult evaluateRoutineEnter(IWorldAdapter& world, const RoutineLifecycleHookInput& in);
    RoutineLifecycleHookResult evaluateRoutineExit(IWorldAdapter& world, const RoutineLifecycleHookInput& in);

    // M5d story hooks (read-only <= 0.25 ms for can_show/choices; full budget for exec/chapter/trigger).
    DialogCanShowHookResult      evaluateDialogCanShow(IWorldAdapter& world, const DialogCanShowHookInput& in);
    std::vector<ModDialogChoice> evaluateDialogChoices(IWorldAdapter& world, const DialogChoicesHookInput& in);
    DialogExecHookResult         evaluateDialogExec(IWorldAdapter& world, const DialogExecHookInput& in);
    ChapterEnterHookResult       evaluateChapterEnter(IWorldAdapter& world, const ChapterEnterHookInput& in);
    TriggerFireHookResult        evaluateTriggerFire(IWorldAdapter& world, const TriggerFireHookInput& in);
    WorldEnterHookResult         evaluateWorldEnter(IWorldAdapter& world, const WorldEnterHookInput& in);
    void                         evaluateWorldLeave(IWorldAdapter& world, const WorldLeaveHookInput& in);
    PerceptionAssessHookResult   evaluatePerceptionAssess(IWorldAdapter& world, const PerceptionAssessHookInput& in);
    AiStateHookResult            evaluateAiStateEnter(IWorldAdapter& world, const AiStateHookInput& in);
    void                         evaluateAiStateExit(IWorldAdapter& world, const AiStateHookInput& in);
    CrimeReportHookResult        evaluateCrimeReport(IWorldAdapter& world, const CrimeReportHookInput& in);
    CombatDodgeHookResult        evaluateCombatDodge(IWorldAdapter& world, const CombatDodgeHookInput& in);
    AiToolCallHookResult         evaluateAiToolCall(IWorldAdapter& world, const AiToolCallHookInput& in);
    void                         dispatchQuestChanged(IWorldAdapter& world, const QuestRuntimeState& quest,
                                                      std::string_view newEntry = {});
    uint64_t bindingsRevision()    const noexcept { return bindingsVersion; }
    bool hasHook(std::string_view hookName) const;
    bool hasEventListener(std::string_view eventName) const;
    const ContentRegistry*          registry() const noexcept { return activeRegistry; }
    const std::vector<ModManifest>& manifests() const noexcept { return orderedManifests; }
    std::vector<std::filesystem::path> aiOverlayDirs() const;
    std::vector<ModStatus>          statuses() const;
    const std::vector<std::string>& logs() const noexcept { return logLines; }
    void                            clearLogs() { logLines.clear(); }

    bool setModEnabled(std::string_view modId, bool enabled);
    bool reloadScripts(std::string& report);
    bool reloadData(ContentRegistry& registry,
                    const std::filesystem::path& modsRoot,
                    std::vector<std::string>& warnings,
                    std::string& report,
                    bool* requiresFullReload = nullptr);
    // Runs the same steps as reloadData() up to the point of applying them, then drops the result.
    // Data, runtime ids, scripts and ModState of the session stay as they were.
    ReloadPreview previewReload(const ContentRegistry& registry, const std::filesystem::path& modsRoot);
    void setOnScriptsReloaded(std::function<void()> cb) { scriptsReloadedCb = std::move(cb); }

    // Runtime entry points.
    void        tick(IWorldAdapter& world, uint64_t dtMs);
    // Built by the server, never decoded from an event payload.
    struct Participant {
      uint32_t player, party;
      EntityId actor, object;
      std::map<uint32_t,uint32_t> routes; // player -> live input source
      std::function<void(uint32_t,const ModEvent&)> deliver;
      };
    void        emitEvent(IWorldAdapter& world, const ModEvent& evt, uint32_t depth = 0,
                          const Participant* participant = nullptr);

    bool        canCraftRecipe(IWorldAdapter& world, EntityId crafter, EntityId station,
                               std::string_view recipeId, std::string& reason);
    CraftResult craftRecipe(IWorldAdapter& world, EntityId crafter, EntityId station,
                            std::string_view recipeId);

    int32_t     evaluateTradeQuote(IWorldAdapter& world, EntityId buyer, EntityId seller,
                                   ItemUid itemUid, int32_t basePrice, bool isBuying);
    bool        dispatchItemUse(IWorldAdapter& world, EntityId actor, ItemUid itemUid);

    // Phase 3 / M5d: native mod dialogs & nested sub-choices (work with or without ai_bridge / GOTHIC_AI=0).
    void                 collectDialogChoices(IWorldAdapter& world, EntityId npc, std::string_view npcSymbol,
                                              bool important, std::vector<ModDialogChoice>& out);
    void                 collectDialogSubChoices(IWorldAdapter& world, std::string_view dialogId,
                                                 EntityId player, EntityId npc, std::string_view npcSymbol,
                                                 std::vector<ModDialogChoice>& out);
    bool                 enterChapter(IWorldAdapter& world, int32_t previous, int32_t next,
                                           const std::function<bool()>& apply, std::vector<ModEvent>* events = nullptr);
    bool                 presentChapter(IWorldAdapter& world, int32_t previous, int32_t next,
                                         const std::function<void()>& banner);
    bool                 advanceStoryChapter(IWorldAdapter& world, int32_t newChapter,
                                              std::vector<ModEvent>* events = nullptr);
    bool                 execDialog(IWorldAdapter& world, std::string_view dialogId,
                                    EntityId player, EntityId npc, std::string_view npcSymbol);
    DialogExecHookResult execDialogResult(IWorldAdapter& world, std::string_view dialogId,
                                          EntityId player, EntityId npc, std::string_view npcSymbol);
    DialogExecHookResult execDialogChoice(IWorldAdapter& world, std::string_view dialogId,
                                          std::string_view choiceId, EntityId player, EntityId npc,
                                          std::string_view npcSymbol);

    // Phase 4: synchronous combat/spell/loot/tooltip hooks (<= 0.25 ms read-only) & declarative panels.
    DamageHookResult           evaluateDamageCalculate(IWorldAdapter& world, const DamageHookInput& in);
    SpellCastHookResult        evaluateSpellCast(IWorldAdapter& world, const SpellCastHookInput& in);
    std::vector<LootDropEntry> evaluateLootRoll(IWorldAdapter& world, const LootRollInput& in);
    std::vector<TooltipRow>    evaluateItemTooltip(IWorldAdapter& world, EntityId actor, ItemUid itemUid);

    void        dispatchCombatHit(IWorldAdapter& world, const DamageHookInput& in,
                                  int32_t appliedDamage, bool critical, bool killed, bool unconscious);
    void        dispatchSpellCast(IWorldAdapter& world, const SpellCastHookInput& in, bool cancelled);
    void        dispatchPanelAction(IWorldAdapter& world, std::string_view panelId, std::string_view actionId);
    void        dispatchPanelChange(IWorldAdapter& world, std::string_view panelId,
                                    std::string_view controlId, std::string_view kind,
                                    const ItemPropValue& value);
    void        dispatchOpenPanel(IWorldAdapter& world, std::string_view panelId, EntityId player);

    // SDK v2.0 synchronous hooks (<= 0.25 ms read-only) & lifecycle/zone/level-up dispatchers.
    CombatFormulaResult evaluateCombatFormula(IWorldAdapter& world, const CombatFormulaInput& in);
    LevelUpHookResult   evaluateLevelUp(IWorldAdapter& world, const LevelUpHookInput& in);
    void                dispatchWorldLoaded(IWorldAdapter& world);
    size_t              populateWorldSpawns(IWorldAdapter& world);
    void                dispatchNpcDeath(IWorldAdapter& world, EntityId victim, std::string_view victimSymbol,
                                         EntityId killer, std::string_view killerSymbol);
    void                dispatchInteract(IWorldAdapter& world, EntityId actor, std::string_view mobId,
                                         std::string_view scheme, bool locked);
    void                checkLevelUp(IWorldAdapter& world, EntityId entity);

    // M5a per-canonical-ID item & spell hooks (zero Watchdog wakeups on unhooked IDs).
    bool                hasItemUseEffectHook(std::string_view canonicalItemId) const;
    bool                hasExternalItemUseEffectHook(std::string_view canonicalItemId) const;
    bool                hasItemEquipHook(std::string_view canonicalItemId) const;
    bool                hasItemUnequipHook(std::string_view canonicalItemId) const;
    bool                hasSpellManaHook(std::string_view canonicalSpellId) const;
    bool                hasSpellExecuteHook(std::string_view canonicalSpellId) const;

    bool                dispatchItemUseEffect(IWorldAdapter& world, const ItemUseHookInput& in);
    bool                dispatchItemEquip(IWorldAdapter& world, const ItemEquipHookInput& in);
    SpellManaHookResult evaluateSpellMana(IWorldAdapter& world, const SpellManaHookInput& in);
    bool                dispatchSpellExecute(IWorldAdapter& world, const SpellExecuteHookInput& in);

    // StatusEffectSystem + SimEventBus bridge.
    void                syncStatusDefs(IWorldAdapter& world) const;
    void                dispatchStatusChanged(IWorldAdapter& world, EntityId target, EntityId source,
                                              std::string_view statusId, uint32_t tagMask,
                                              uint16_t stacks, uint8_t kind, uint64_t tick);
    void                dispatchSimDamage(IWorldAdapter& world, EntityId victim, EntityId attacker,
                                          int32_t amount, int32_t spellId,
                                          bool critical, bool killed, bool unconscious, uint64_t tick);
    void                dispatchNpcLifecycle(IWorldAdapter& world, EntityId npc, uint8_t kind, uint64_t tick);

    // Mod-UI v1.3/v1.4: panel/setting/hotkey registries (`ui.*`) & built-in In-Game Mod Hub (`gothic:mod_hub`).
    std::vector<RegisteredPanelDef>   registeredPanels(bool onlyEnabled = true) const;
    std::vector<RegisteredSettingDef> registeredSettings(bool onlyEnabled = true) const;
    std::vector<RegisteredHotkeyDef>  registeredHotkeys(bool onlyEnabled = true) const;
    std::optional<ItemPropValue>      settingValue(std::string_view modId, std::string_view shortId) const;
    std::string                       hotkeyBinding(std::string_view modId, std::string_view shortId) const;
    bool                              dispatchHotkey(IWorldAdapter& world, std::string_view keyName,
                                                     std::string_view activePanelId = {});
    void                              openModHub(IWorldAdapter& world);

    // Persistence & state_schema migrations (v58 saves).
    ModStateStore&       stateStore() noexcept { return state; }
    const ModStateStore& stateStore() const noexcept { return state; }

    void save(SaveArchive& fout) const;
    bool load(SaveArchive& fin,
              std::unordered_map<uint32_t, uint32_t>& outSaveRemap,
              std::vector<std::string>& outMissingArchetypes,
              std::string& error);
    bool load(SaveArchive& fin,
              std::unordered_map<uint32_t, uint32_t>& outSaveRemap,
              std::unordered_map<uint32_t, uint32_t>& outNpcSaveRemap,
              std::vector<std::string>& outMissingArchetypes,
              std::string& error);

    // Public helpers for C->Luau callbacks (accessed via lightuserdata upvalues).
    struct ModRuntime;
    struct CallScope;
    struct TimerRecord;
    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
        }
      size_t operator()(const std::string& s) const noexcept {
        return std::hash<std::string_view>{}(s);
        }
      size_t operator()(const char* s) const noexcept {
        return std::hash<std::string_view>{}(s != nullptr ? std::string_view(s) : std::string_view{});
        }
      };
    struct TransparentStringEqual final {
      using is_transparent = void;
      bool operator()(std::string_view a, std::string_view b) const noexcept {
        return a == b;
        }
      };
    template<class V>
    using StringMap = std::unordered_map<std::string, V, TransparentStringHash, TransparentStringEqual>;

    struct IndexedHookRef final {
      ModRuntime* mod   = nullptr;
      int         fnRef = -1;
      };
    struct SmallHookList final {
      static constexpr size_t InlineCap = 8;

      void clear() noexcept {
        inlineCount = 0;
        heap.clear();
        }
      bool empty() const noexcept {
        return heap.empty() ? (inlineCount == 0) : false;
        }
      size_t size() const noexcept {
        return heap.empty() ? inlineCount : heap.size();
        }
      void push_back(const IndexedHookRef& ref) {
        if(!heap.empty()) {
          heap.push_back(ref);
          return;
          }
        if(inlineCount < InlineCap) {
          inlineBuf[inlineCount++] = ref;
          return;
          }
        heap.reserve(InlineCap * 2);
        heap.assign(inlineBuf.begin(), inlineBuf.end());
        inlineCount = 0;
        heap.push_back(ref);
        }
      const IndexedHookRef* data() const noexcept {
        return heap.empty() ? inlineBuf.data() : heap.data();
        }
      const IndexedHookRef* begin() const noexcept { return data(); }
      const IndexedHookRef* end() const noexcept { return data() + size(); }
      const IndexedHookRef& operator[](size_t i) const noexcept { return data()[i]; }

      private:
        std::array<IndexedHookRef, InlineCap> inlineBuf{};
        size_t                                inlineCount = 0;
        std::vector<IndexedHookRef>           heap;
      };
    struct EffectsHookIndex final {
      StringMap<StringMap<std::vector<IndexedHookRef>>> byId;
      StringMap<std::vector<IndexedHookRef>>            catchAll;
      };

  private:
    bool loadResolvedMods(const std::map<std::string, std::filesystem::path>& dirByMod,
                          ContentRegistry& registry,
                          bool registerGothicStockBase,
                          std::vector<std::string>& warnings,
                          std::string& error);
    void closeModLua(ModRuntime& mod);
    struct ReloadPlan;
    // `collectAll` goes on after the first rejection, to name every edit that stands in the way.
    bool prepareReload(const ContentRegistry& registry, const std::filesystem::path& modsRoot,
                       std::vector<std::string>& warnings, ReloadPlan& plan, bool collectAll);
    std::vector<ReloadFile> explainReload(const std::filesystem::path& modsRoot, const ReloadPlan& plan) const;
    struct ComponentFrame;
    ComponentFrame* componentFrame = nullptr;
    void bindComponents(ModRuntime& mod, lua_State* L);
    static int componentTransaction(lua_State* L);
    void bindSdkGlobals(ModRuntime& mod, lua_State* L);
    void bindPhase4QueryGlobals(ModRuntime& mod, lua_State* L);
    void bindV2QueryGlobals(ModRuntime& mod, lua_State* L);
    void bindStatusGlobals(ModRuntime& mod, lua_State* L);
    void bindTimerGlobals(ModRuntime& mod, lua_State* L);
    void bindUiGlobals(ModRuntime& mod, lua_State* L);
    void bindPhase4TxMethods(ModRuntime& mod, lua_State* L);
    void bindV2TxMethods(ModRuntime& mod, lua_State* L);
    void bindStatusTxMethods(ModRuntime& mod, lua_State* L);
    void registerModHook(ModRuntime& mod, lua_State* L);
    bool loadModScripts(ModRuntime& mod, const std::filesystem::path& modRoot, std::string& error);
    void clearModEffectsHooks(ModRuntime& mod);
    void clearModEventIndex(ModRuntime& mod);
    void invalidateZoneCache() noexcept;
    void collectHooksForKeys(std::string_view hookName,
                             std::initializer_list<std::string_view> targetKeys,
                             SmallHookList& out,
                             bool filterCatchAllByOwner = false,
                             std::string_view ownerMod = {}) const;
    void bindEffectsQueryGlobals(ModRuntime& mod, lua_State* L);
    void bindEffectsGlobals(ModRuntime& mod, lua_State* L);
    void bindEffectsTxMethods(ModRuntime& mod, lua_State* L);
    void bindStoryQueryGlobals(ModRuntime& mod, lua_State* L);
    void bindStoryTxMethods(ModRuntime& mod, lua_State* L);
    void tickTimers(IWorldAdapter& world);
    void clearModTimers(ModRuntime& mod);
    void tickV2(IWorldAdapter& world, uint64_t dtMs);
    PanelSpec buildModHubPanel() const;
    void      handleModHubAction(IWorldAdapter& world, std::string_view actionId);
    void      handleModHubChange(IWorldAdapter& world, std::string_view controlId, const ItemPropValue& value);
    bool runMigrationIfNeeded(ModRuntime& mod, uint32_t savedSchema, std::string& error);
    bool invokeProtected(ModRuntime& mod,
                         int fnRef,
                         int nresults,
                         uint32_t budgetUs,
                         int (*pushArgs)(lua_State*, void*) = nullptr,
                         void (*readResult)(lua_State*, void*, int) = nullptr,
                         void* userData = nullptr);
    void recordFault(ModRuntime& mod, std::string_view err);
    void rebuildFastFlags();

    enum FastFlag : uint32_t {
      FlagDamageHook        = 1u << 0,
      FlagSpellCastHook     = 1u << 1,
      FlagLootRollHook      = 1u << 2,
      FlagTooltipHook       = 1u << 3,
      FlagCombatHitListener = 1u << 4,
      FlagSpellCastListener = 1u << 5,
      FlagCombatFormulaHook     = 1u << 6,
      FlagLevelUpHook           = 1u << 7,
      FlagStatusChangedListener = 1u << 8,
      FlagSimDamageListener     = 1u << 9,
      FlagNpcLifecycleListener  = 1u << 10,
      FlagRoutineEnterHook      = 1u << 11,
      FlagTradeQuoteHook        = 1u << 12,
      FlagRoutineExitHook       = 1u << 13,
      FlagDialogCanShowHook     = 1u << 14,
      FlagDialogExecHook        = 1u << 15,
      FlagDialogChoicesHook     = 1u << 16,
      FlagChapterEnterHook      = 1u << 17,
      FlagTriggerFireHook       = 1u << 18,
      FlagQuestChangedListener  = 1u << 19,
      FlagWorldEnterHook        = 1u << 20,
      FlagWorldLeaveHook        = 1u << 21,
      FlagPerceptionAssessHook  = 1u << 22,
      FlagAiStateEnterHook      = 1u << 23,
      FlagAiStateExitHook       = 1u << 24,
      FlagCrimeReportHook       = 1u << 25,
      FlagCombatDodgeHook       = 1u << 26,
      FlagAiToolCallHook        = 1u << 27,
      FlagTickListener          = 1u << 28,
      };

    EffectsHookIndex                          effectsIndex;
    StringMap<std::vector<IndexedHookRef>>    eventIndex;

    ModHostConfig                             config;
    ContentRegistry*                          activeRegistry = nullptr;
    std::string                               gameId;
    std::filesystem::path                     activeGamePath;
    std::string                               activeAiPackRel;
    std::vector<ModManifest>                  orderedManifests;
    std::vector<std::unique_ptr<ModRuntime>>  mods;
    std::vector<ReloadSource>                 loadedSources;  // manifests, data, ui and patches of the live registry
    std::filesystem::file_time_type           dataLoadedAt{};
    std::filesystem::file_time_type           assetsLoadedAt{};
    ModStateStore                             state;
    ScriptWatchdog                            watchdog;
    uint32_t                                  fastFlags       = 0;
    uint64_t                                  bindingsVersion = 0;
    uint64_t                                  runtimeEpoch    = 0;
    uint32_t                                  activeEventDepth = 0;
    uint64_t                                  simTimeMs       = 0;
    uint64_t                                  nextTimerId = 1;
    std::vector<std::string>                  logLines;
    std::set<std::string>                     activeHeroZones;
    const ContentRegistry*                    cachedZoneRegistry      = nullptr;
    size_t                                    cachedZoneWorldCount    = 0;
    uint64_t                                  cachedZoneWorldRevision = 0;
    uint64_t                                  zoneCacheEpoch          = 0;
    std::string                               cachedZoneWorldId;
    const WorldDef*                           cachedZoneWorldDef      = nullptr;
    std::vector<uint8_t>                      cachedZoneInside;
    bool                                      cachedZoneDuplicateIds  = false;

    // Built-in In-Game Mod Hub (`gothic:mod_hub`) view state (non-persistent session state).
    struct ModHubState final {
      std::string activeTab          = "panels";
      std::string panelSearch;
      std::string selectedPanel;
      std::string selectedSettingsMod;
      std::string selectedMod;
      std::string patchDomainFilter  = "all";
      std::string patchModFilter;
      bool        patchOnlyConflicts = false;
      size_t      selectedPatchIndex = 0;
      std::string statusNote;
      } hubState;

    // Active call context (main simulation thread only).
    const Participant*                        participant    = nullptr;
    std::string scopeKey(lua_State* s, int index) const;
    IWorldAdapter*                            currentWorld   = nullptr;
    ModRuntime*                               currentMod     = nullptr;
    TxPlan*                                   currentTx      = nullptr;
    bool                                      inReadOnlyHook       = false;
    bool                                      loadingModScripts    = false;
    bool                                      inChapterEnterHook   = false;
    int32_t                                   enteringChapter      = 0;
    bool                                      chapterPresented    = false;
    bool                                      savedNpcRemapPresent = false;
    std::function<void()>                     scriptsReloadedCb;
  };

} // namespace modkit
