#pragma once

#include "itemprops.h"
#include "manifest.h"
#include "modnarrative.h"
#include "modreload.h"
#include "modui_screens.h"
#include "modv2_domains.h"
#include "modv2schemas.h"
#include "world/records/itemrecord.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct InteractiveLoadContract;

namespace modkit {

struct ItemArchetype final {
  std::string                      id;        // canonical "namespace:name"
  uint32_t                         runtimeId = 0;
  ItemRecord                       record{};
  bool                             stackable = true;
  std::optional<ItemInstanceProps> defaultProps;
  std::vector<std::string>         aiTags;
  ItemEffectsDef                   effects{};
  std::array<std::string, ItemRecord::state_count> onStateNames{};
  bool                             disabled = false;
  std::string                      ownerMod;
  };

struct RecipeIngredient final {
  std::string          itemId;
  uint32_t             count = 1;
  std::optional<float> minQuality;
  std::optional<float> minTemperature;
  };

struct RecipeOutput final {
  std::string itemId;
  uint32_t    count = 1;
  };

struct RecipeDef final {
  std::string                   id;            // canonical "namespace:name"
  std::string                   title;
  std::string                   stationScheme; // e.g. "BSANVIL", "BSFIRE"
  std::string                   requiresTool;  // optional canonical item ID
  std::vector<RecipeIngredient> ingredients;
  std::vector<RecipeOutput>     outputs;
  std::string                   canCraftHook;
  std::string                   computePropsHook;
  bool                          disabled = false;
  std::string                   ownerMod;
  };

struct DataReloadResult final {
  bool                     ok                 = false;
  bool                     requiresFullReload = false;
  size_t                   preservedItems     = 0;
  size_t                   preservedNpcs      = 0;
  size_t                   preservedSpells    = 0;
  std::vector<std::string> warnings;
  std::vector<ReloadIssue> issues;             // every structural difference; `error` is the first one
  std::string              error;
  };

// Two-pass Data Stage content registry (RPG layer, immutable once frozen).
// Maps canonical string IDs ("namespace:name") to compact session runtime uint32_t IDs.
// Save files store `mods/manifest.json` with `registry_map` so saves survive mod load-order shifts.
class ContentRegistry final {
  public:
    static constexpr uint32_t ModItemIdBase  = 0x10000000u;
    static constexpr uint32_t ModNpcIdBase   = 0x20000000u;
    static constexpr int32_t  ModSpellIdBase = 1000;
    static constexpr int      ManifestFormat = 1;

    ContentRegistry() = default;
    ContentRegistry(const ContentRegistry&)            = delete;
    ContentRegistry& operator=(const ContentRegistry&) = delete;
    ContentRegistry(ContentRegistry&&) noexcept = default;
    ContentRegistry& operator=(ContentRegistry&&) noexcept = default;

    static bool isValidNamespace(std::string_view ns) noexcept;
    static bool isValidCanonicalId(std::string_view id) noexcept;
    static bool isCompatibleSdkApi(std::string_view sdkApi) noexcept;
    static std::string_view namespaceOf(std::string_view id) noexcept;
    static std::string canonicalAliasId(std::string_view id);
    std::string resolveCanonicalId(std::string_view id) const;
    void setActiveGameId(std::string id) { activeGameIdStr = std::move(id); }
    std::string_view activeGameNamespace() const noexcept {
      return activeGameIdStr.empty() ? std::string_view("base_gothic") : std::string_view(activeGameIdStr);
      }

    // Deterministic topological load-order resolution:
    // base_gothic first -> explicit dependencies -> loadAfter -> lexicographical by mod id.
    static bool resolveLoadOrder(const std::vector<ModManifest>& mods,
                                 std::vector<ModManifest>& outOrdered,
                                 std::string& error);

    static bool parseManifestJson(std::string_view jsonText, ModManifest& out, std::string& error);

    bool isFrozen() const noexcept { return frozen; }

    // Registers a stock Gothic II item/NPC/spell with its fixed catalog numeric ID.
    bool registerStockItem(std::string canonicalId, uint32_t fixedId, ItemRecord record, std::string& error);
    bool registerStockNpc(std::string canonicalId, uint32_t fixedId, NpcArchetypeDef def, std::string& error);
    bool registerStockSpell(std::string canonicalId, int32_t fixedId, SpellDef def, std::string& error);
    // Registers baseline stock Gothic II factions (`gothic:*` / `base_gothic:*`).
    void registerStockBase();

    // Data Stage Pass 1: register new mod-owned item/recipe/quest/dialog/faction in the mod's own namespace.
    bool registerItem(ItemArchetype def, std::string& error);
    bool registerRecipe(RecipeDef def, std::string& error);
    bool registerQuest(QuestDef def, std::string& error);
    bool registerDialog(DialogDef def, std::string& error);
    bool registerFaction(FactionDef def, std::string& error);
    bool registerChapter(ChapterDef def, std::string& error);
    bool registerTrigger(TriggerDef def, std::string& error);

    // SDK v2.0 Data Stage Pass 1: worlds, NPCs, interactive mobs, spells, and RPG rules.
    bool registerWorld(WorldDef def, std::string& error);
    bool registerNpc(NpcArchetypeDef def, std::string& error);
    bool registerMob(MobDef def, std::string& error);
    bool registerSpell(SpellDef def, std::string& error);
    bool registerStatusEffect(StatusEffectDef def, std::string& error);
    bool mergeRules(const RulesDef& def, std::string& error);
    bool mergeGuildRules(const GuildRulesConfig& cfg, std::string& error);

    // Phase M2 unified Data Stage Pass 1: trades, trophies, placements, routines, activities, strings.
    bool registerTrade(TradeDef def, std::string& error);
    bool registerTrophy(TrophyDef def, std::string& error);
    bool registerPlacement(PlacementDef def, std::string& error);
    bool registerRoutine(RoutineDef def, std::string& error);
    bool registerActivity(ActivityDef def, std::string& error);
    bool registerString(StringEntryDef def, std::string& error);

    // Phase M3 declarative UI Stage Pass 1: system screens & themes.
    bool registerUiScreen(UiScreenDef def, std::string& error, bool allowOverride = false);
    bool registerUiTheme(UiThemeDef def, std::string& error, bool allowOverride = false);
    bool loadUiJson(const std::string& modId, std::string_view jsonText, std::string& error,
                    bool allowOverride = false);
    bool loadUiDataStringsJson(const std::string& modId, std::string_view jsonText, std::string& error);

    // Data Stage Pass 1 JSON loader (`data/*.json`: {"items", "recipes", "quests", "dialogs", "factions"}).
    bool loadDataJson(const std::string& modId, std::string_view jsonText, std::string& error,
                      std::string_view filePath = {});

    // Data Stage Pass 2 JSON patches (`patches/*.json`: {"patches": [...]}).
    bool applyPatchesJson(const std::string& modId, std::string_view jsonText,
                          std::vector<std::string>& warnings, std::string& error,
                          std::string_view filePath = {});
    // UI-scoped Pass 2 patches (applies ui_screens, ui_themes, strings; skips unloaded RPG domains).
    bool applyUiPatchesJson(const std::string& modId, std::string_view jsonText,
                            std::vector<std::string>& warnings, std::string& error);

    // Validates cross-references (recipe ingredients/outputs/tools exist) and locks registry immutable.
    bool freeze(std::string& error);

    void clear();

    // Runtime read-only lookups.
    const ItemArchetype* findItem(std::string_view canonicalId) const;
    const ItemArchetype* findItemByRuntimeId(uint32_t runtimeId) const;
    const ItemArchetype* findItemBySymbolOrId(std::string_view idOrSymbol) const;
    std::optional<uint32_t> runtimeIdOfItem(std::string_view canonicalId) const;
    std::vector<const ItemArchetype*> hotkeyItems(std::string_view group) const;
    std::vector<const ItemArchetype*> mapPresetItems() const;
    bool isItemDisabled(uint32_t runtimeId) const;
    bool isItemDisabled(std::string_view idOrSymbol) const;
    bool hasRemovedItems() const noexcept { return !removedItemIds.empty() || hasRemovedItemPatch; }
    bool hasDisabledItems() const noexcept { return frozen ? frozenHasDisabledItem : !itemsById.empty(); }

    const RecipeDef* findRecipe(std::string_view canonicalId) const;
    std::vector<const RecipeDef*> recipesForStation(std::string_view stationScheme) const;

    const QuestDef*   findQuest(std::string_view canonicalId) const;
    const DialogDef*  findDialog(std::string_view canonicalId) const;
    const FactionDef* findFaction(std::string_view canonicalId) const;
    const ChapterDef* findChapter(std::string_view canonicalId) const;
    const ChapterDef* findChapterByNumber(int32_t chapter) const;
    const TriggerDef* findTrigger(std::string_view canonicalId) const;
    std::vector<const TriggerDef*> resolveTriggers(std::string_view key) const;

    std::vector<const DialogDef*> dialogsForNpc(std::string_view npcSymbol) const;

    // SDK v2.0 read-only lookups.
    const WorldDef*        findWorld(std::string_view canonicalId) const;
    const WorldDef*        findWorldByFile(std::string_view worldFile) const;
    const NpcArchetypeDef* findNpc(std::string_view canonicalId) const;
    const NpcArchetypeDef* findNpcByRuntimeId(uint32_t runtimeId) const;
    const NpcArchetypeDef* findNpcBySymbolOrId(std::string_view idOrSymbol) const;
    std::optional<uint32_t> runtimeIdOfNpc(std::string_view canonicalId) const;
    // The name the AI server knows this resident by (its memory key): `ai_persona` while one archetype has it,
    // the archetype id once several share the card, so that they never share memories. The view lives in `def`.
    std::string_view       npcAiKey(const NpcArchetypeDef& def) const;
    const MobDef*          findMob(std::string_view canonicalId) const;
    const SpellDef*        findSpell(std::string_view canonicalId) const;
    const SpellDef*        findSpellByRuntimeId(int32_t runtimeId) const;
    const SpellDef*        findSpellBySymbolOrId(std::string_view idOrSymbol) const;
    const StatusEffectDef* findStatusEffect(std::string_view canonicalId) const;
    const RulesDef&           rules() const noexcept { return activeRulesDef; }
    const VobPhysicsRulesDef& vobPhysics() const noexcept { return vobPhysicsRules; }
    bool                      hasCustomRules() const noexcept { return hasRulesDef; }
    bool                   rulesPatched() const noexcept { return rulesWasPatched; }
    bool                   rulesProgressionPatched() const noexcept { return rulesProgWasPatched; }
    const GuildRulesConfig& guildRules() const noexcept { return activeGuildRules; }
    bool                   hasGuildRules() const noexcept { return hasGuildRulesConfig; }
    bool                   monsterAttitudesPatched() const noexcept { return monsterAttitudesWerePatched; }
    const std::vector<GuildAttitudeOverride>& modAttitudeOverrides() const noexcept { return modAttitudeOverrideList; }

    // Phase M2 unified domain read-only lookups.
    const TradeDef*                  findTrade(std::string_view canonicalId) const;
    std::vector<const TradeDef*>     tradesForTrader(std::string_view traderIdOrSymbol) const;
    const TrophyDef*                 findTrophy(std::string_view canonicalId) const;
    std::vector<const TrophyDef*>    trophiesForTarget(std::string_view targetOrSpecies) const;
    const PlacementDef*              findPlacement(std::string_view canonicalId) const;
    const PlacementDef*              findMobPlacement(std::string_view worldName,
                                                      std::string_view placementKey,
                                                      std::string_view vobName,
                                                      float x, float y, float z) const;
    std::vector<const PlacementDef*> placementsForWorld(std::string_view worldIdOrName) const;
    const RoutineDef*                findRoutine(std::string_view canonicalId) const;
    std::vector<const RoutineDef*>   routinesForNpc(std::string_view npcIdOrSymbol) const;
    const ActivityDef*               findActivity(std::string_view canonicalId) const;
    const StringEntryDef*            findString(std::string_view canonicalId) const;
    std::string_view                 findStringText(std::string_view canonicalId,
                                                    std::string_view locale = "default") const;
    const UiScreenDef*               findUiScreen(std::string_view canonicalId) const;
    const UiThemeDef*                findUiTheme(std::string_view canonicalId) const;

    const std::map<std::string, ItemArchetype,   std::less<>>& items()    const noexcept { return itemsById; }
    const std::map<std::string, RecipeDef,       std::less<>>& recipes()  const noexcept { return recipesById; }
    const std::map<std::string, QuestDef,        std::less<>>& quests()   const noexcept { return questsById; }
    const std::map<std::string, DialogDef,       std::less<>>& dialogs()  const noexcept { return dialogsById; }
    const std::map<std::string, FactionDef,      std::less<>>& factions() const noexcept { return factionsById; }
    const std::map<std::string, WorldDef,        std::less<>>& worlds()   const noexcept { return worldsById; }
    const std::map<std::string, NpcArchetypeDef, std::less<>>& npcs()     const noexcept { return npcsById; }
    const std::map<std::string, MobDef,          std::less<>>& mobs()     const noexcept { return mobsById; }
    const std::map<std::string, SpellDef,        std::less<>>& spells()   const noexcept { return spellsById; }
    const std::map<std::string, StatusEffectDef, std::less<>>& statusEffects() const noexcept { return statusesById; }
    const std::map<std::string, TradeDef,        std::less<>>& trades()     const noexcept { return tradesById; }
    const std::map<std::string, TrophyDef,       std::less<>>& trophies()   const noexcept { return trophiesById; }
    const std::map<std::string, PlacementDef,    std::less<>>& placements() const noexcept { return placementsById; }
    const std::map<std::string, RoutineDef,      std::less<>>& routines()   const noexcept { return routinesById; }
    const std::map<std::string, ActivityDef,     std::less<>>& activities() const noexcept { return activitiesById; }
    const std::map<std::string, int32_t,         std::less<>>& schemeBodystates() const noexcept { return schemeBodystateMap; }
    const std::map<std::string, int32_t,         std::less<>>& perceptionRanges() const noexcept { return perceptionRangeMap; }
    const std::map<std::string, StringEntryDef,  std::less<>>& strings()    const noexcept { return stringsById; }
    const std::map<std::string, UiScreenDef,     std::less<>>& uiScreens()  const noexcept { return uiScreensById; }
    const std::map<std::string, UiThemeDef,      std::less<>>& uiThemes()   const noexcept { return uiThemesById; }
    const std::map<std::string, ChapterDef,      std::less<>>& chapters()   const noexcept { return chaptersById; }
    const std::map<std::string, TriggerDef,      std::less<>>& triggers()   const noexcept { return triggersById; }
    const std::vector<AmbientDialogDef>&                       ambientDialogs() const noexcept { return ambientDialogList; }

    size_t itemCount()    const noexcept { return itemsById.size(); }
    size_t recipeCount()  const noexcept { return recipesById.size(); }
    size_t questCount()   const noexcept { return questsById.size(); }
    size_t dialogCount()  const noexcept { return dialogsById.size(); }
    size_t factionCount() const noexcept { return factionsById.size(); }
    size_t worldCount()   const noexcept { return worldsById.size(); }
    size_t npcCount()     const noexcept { return npcsById.size(); }
    size_t mobCount()     const noexcept { return mobsById.size(); }
    size_t spellCount()        const noexcept { return spellsById.size(); }
    size_t statusEffectCount() const noexcept { return statusesById.size(); }
    size_t tradeCount()        const noexcept { return tradesById.size(); }
    size_t trophyCount()       const noexcept { return trophiesById.size(); }
    size_t placementCount()    const noexcept { return placementsById.size(); }
    size_t routineCount()      const noexcept { return routinesById.size(); }
    size_t activityCount()     const noexcept { return activitiesById.size(); }
    size_t stringCount()       const noexcept { return stringsById.size(); }
    size_t uiScreenCount()     const noexcept { return uiScreensById.size(); }
    size_t uiThemeCount()      const noexcept { return uiThemesById.size(); }
    size_t chapterCount()      const noexcept { return chaptersById.size(); }
    size_t triggerCount()      const noexcept { return triggersById.size(); }
    uint64_t mobRevision()     const noexcept { return mobDataRevision; }
    uint64_t worldRevision()   const noexcept { return worldDataRevision; }

    const std::vector<PatchProvenanceRecord>& patchHistory() const noexcept { return patchHistoryLog; }
    std::vector<PatchProvenanceRecord>        patchConflicts() const;
    bool                                      isFieldPatched(std::string_view domain,
                                                             std::string_view targetId,
                                                             std::string_view field) const;

    // Until reset, every registered world, item, NPC and spell is also written to `sink`.
    void setDefinitionSink(std::vector<ReloadDefinition>* sink) noexcept { definitionSink = sink; }

    // Validates staged data compatibility with live runtimeIds/worlds and assigns preserved runtimeIds into `staged`
    // without mutating *this.
    bool prepareReloadPreservingRuntimeIds(ContentRegistry& staged, DataReloadResult& out) const;
    // Hot-reloads content from a freshly built staged registry while preserving existing runtime IDs.
    // Fails without mutating *this if a structural change (new/removed/changed world or removed active
    // item/NPC/spell archetype) requires `mod reload --full`.
    bool reloadDataPreservingRuntimeIds(ContentRegistry&& staged, DataReloadResult& out);

    // Serializes active mod manifests and the canonical string->runtimeId map (`mods/manifest.json`).
    std::string serializeManifestJson(const std::vector<ModManifest>& activeMods,
                                      std::string_view gameId = {}) const;

    static bool manifestHasNpcRegistryMap(std::string_view savedManifestJson);

    // Builds an old_runtime_id -> new_runtime_id remap table from a saved `mods/manifest.json`.
    // Archetypes that were removed from the active mod set are reported in `missingArchetypes`
    // rather than failing the load.
    bool buildSaveRemap(std::string_view savedManifestJson,
                        std::unordered_map<uint32_t, uint32_t>& oldToNew,
                        std::vector<std::string>& missingArchetypes,
                        std::string& error) const;
    bool buildSaveRemap(std::string_view savedManifestJson,
                        std::unordered_map<uint32_t, uint32_t>& oldToNewItems,
                        std::unordered_map<uint32_t, uint32_t>& oldToNewNpcs,
                        std::vector<std::string>& missingArchetypes,
                        std::string& error) const;

  private:
    friend struct ::InteractiveLoadContract;

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
      };

    bool loadV2DataDoc(const std::string& modId, const void* docPtr, std::string& error,
                       std::string_view filePath = {});
    bool validateV2Freeze(std::string& error) const;
    void clearV2();

    bool loadDomainsDoc(const std::string& modId, const void* docPtr, std::string& error);
    bool validateDomainsFreeze(std::string& error) const;
    void clearDomains();

    bool loadStoryDoc(const std::string& modId, const void* docPtr, std::string& error);
    bool validateStoryFreeze(std::string& error) const;
    void clearStory();
    void buildFrozenIndices();
    void clearFrozenIndices();
    bool tryApplyStoryPatchEntry(const std::string& modId, std::string_view domainHint,
                                 std::string_view target, std::string_view op,
                                 const void* patchObjPtr,
                                 std::vector<std::string>& warnings, std::string& error, bool& handled);

    void recordPatchField(const std::string& modId, std::string_view domain, const std::string& targetId,
                          const std::string& field, std::string_view op, std::vector<std::string>& warnings);
    bool tryApplyUiPatchEntry(const std::string& modId, std::string_view domainHint,
                              std::string_view target, std::string_view op,
                              const void* patchObjPtr, bool uiScopeOnly,
                              std::vector<std::string>& warnings, std::string& error, bool& handled);
    bool validateUiFreeze(std::string& error) const;
    void clearUi();
    void normalizeGuildRules();

    void noteDefinition(ReloadDomain domain, const std::string& id, std::string place = {},
                        const ItemEffectsDef* effects = nullptr);

    bool frozen = false;
    std::vector<ReloadDefinition>* definitionSink = nullptr;
    uint32_t nextModItemId  = ModItemIdBase;
    uint32_t nextModNpcId   = ModNpcIdBase;
    int32_t  nextModSpellId = ModSpellIdBase;

    std::map<std::string, ItemArchetype,   std::less<>> itemsById;
    std::unordered_map<uint32_t, const ItemArchetype*>  itemByRuntime;
    std::unordered_set<std::string, TransparentStringHash, std::equal_to<>> removedItemIds;
    bool                                                                    hasRemovedItemPatch = false;
    std::map<std::string, RecipeDef,       std::less<>> recipesById;
    std::map<std::string, QuestDef,        std::less<>> questsById;
    std::map<std::string, DialogDef,       std::less<>> dialogsById;
    std::map<std::string, FactionDef,      std::less<>> factionsById;
    static uint64_t nextWorldRevision() noexcept;

    std::map<std::string, WorldDef,        std::less<>> worldsById;
    uint64_t                                            worldDataRevision = nextWorldRevision();
    std::map<std::string, NpcArchetypeDef, std::less<>> npcsById;
    std::unordered_map<uint32_t, const NpcArchetypeDef*> npcByRuntime;
    std::map<std::string, MobDef,          std::less<>> mobsById;
    uint64_t                                            mobDataRevision = 1;
    std::map<std::string, SpellDef,        std::less<>> spellsById;
    std::unordered_map<int32_t, const SpellDef*>        spellByRuntime;
    std::map<std::string, StatusEffectDef, std::less<>> statusesById;
    RulesDef                                            activeRulesDef{};
    VobPhysicsRulesDef                                  vobPhysicsRules{};
    bool                                                hasRulesDef = false;
    std::string                                         activeGameIdStr;
    bool                                                rulesWasPatched = false;
    bool                                                rulesProgWasPatched = false;
    GuildRulesConfig                                    activeGuildRules{};
    bool                                                hasGuildRulesConfig = false;
    bool                                                monsterAttitudesWerePatched = false;
    std::vector<GuildAttitudeOverride>                  modAttitudeOverrideList;
    std::map<std::string, TradeDef,       std::less<>>  tradesById;
    std::map<std::string, TrophyDef,      std::less<>>  trophiesById;
    std::map<std::string, PlacementDef,   std::less<>>  placementsById;
    std::map<std::string, RoutineDef,     std::less<>>  routinesById;
    std::map<std::string, ActivityDef,    std::less<>>  activitiesById;
    std::map<std::string, int32_t,        std::less<>>  schemeBodystateMap;
    std::map<std::string, int32_t,        std::less<>>  perceptionRangeMap;
    std::map<std::string, StringEntryDef, std::less<>>  stringsById;
    std::map<std::string, UiScreenDef,    std::less<>>  uiScreensById;
    std::map<std::string, UiThemeDef,     std::less<>>  uiThemesById;
    std::map<std::string, ChapterDef,     std::less<>>  chaptersById;
    std::map<std::string, TriggerDef,     std::less<>>  triggersById;
    std::vector<std::string>                           triggerOrder;
    std::vector<AmbientDialogDef>                       ambientDialogList;
    // Tracks last modifier per (targetId, field) to emit deterministic multi-mod conflict warnings.
    std::map<std::pair<std::string, std::string>, std::string> patchProvenance;
    std::vector<PatchProvenanceRecord>                         patchHistoryLog;
    std::unordered_map<std::string, std::vector<size_t>, TransparentStringHash, std::equal_to<>> patchHistoryByTarget;

    // Immutable post-freeze query indices (populated in freeze(), cleared in clear()).
    template<typename T>
    using FrozenLookupMap = std::unordered_map<std::string, const T*, TransparentStringHash, std::equal_to<>>;
    FrozenLookupMap<ItemArchetype>    frozenItemByLowerKey;
    FrozenLookupMap<NpcArchetypeDef>  frozenNpcByLowerKey;
    FrozenLookupMap<SpellDef>         frozenSpellByLowerKey;
    bool                              frozenHasDisabledItem = false;

    template<typename T>
    using FrozenIndex = std::unordered_map<std::string, std::vector<const T*>, TransparentStringHash, std::equal_to<>>;
    FrozenIndex<ItemArchetype>        frozenHotkeyItems;
    std::vector<const ItemArchetype*> frozenMapPresetItems;
    FrozenIndex<RecipeDef>            frozenRecipesByStation;
    FrozenIndex<DialogDef>            frozenDialogsByNpc;
    FrozenIndex<TriggerDef>           frozenTriggersByHandler;
    FrozenIndex<TradeDef>             frozenTradesByTrader;
    FrozenIndex<TrophyDef>            frozenTrophiesByTarget;
    FrozenIndex<NpcArchetypeDef>      frozenNpcsByPersona;
    FrozenIndex<PlacementDef>         frozenPlacementsByWorld;
    FrozenIndex<RoutineDef>           frozenRoutinesByNpc;

    struct MobPosFallbackEntry final {
      const PlacementDef* def = nullptr;
      float               x   = 0.f;
      float               y   = 0.f;
      float               z   = 0.f;
      };
    struct MobPlacementWorldBucket final {
      FrozenIndex<PlacementDef>        byLocalId;
      FrozenIndex<PlacementDef>        byArchetype;
      std::vector<MobPosFallbackEntry> posFallback;
      };
    FrozenIndex<PlacementDef> frozenMobPlacementsByKey;
    std::unordered_map<std::string, MobPlacementWorldBucket, TransparentStringHash, std::equal_to<>>
                              frozenMobPlacementsByWorld;
    MobPlacementWorldBucket   frozenMobPlacementsAnyWorld;
  };

std::string canonicalWorldKey(const ContentRegistry& reg, std::string_view worldRef);

namespace detail {
bool isValidWaterId(std::string_view id) noexcept;
bool parseWaterBodyShape(std::string_view raw, WaterBodyShape& out) noexcept;
std::string formatWaterError(std::string_view filePath, std::string_view fieldPath, std::string_view reason);
bool parseWaterBodyDef(const void* jsonValPtr, WaterBodyDef& out, std::string_view fieldPrefix,
                       std::string_view filePath, std::string& error);
bool parseWaterPortDef(const void* jsonValPtr, WaterPortDef& out, std::string_view fieldPrefix,
                       std::string_view filePath, std::string& error);
bool validateWaterBodyDef(const WaterBodyDef& b, std::string_view fieldPrefix,
                          std::string_view filePath, std::string& error);
bool validateWaterPortDef(const WaterPortDef& p, std::string_view fieldPrefix,
                          std::string_view filePath, std::string& error);
bool validateWorldWaterDef(const WorldWaterDef& w, size_t worldIdx,
                           std::string_view filePath, std::string& error);
bool applyItemEffectField(ItemArchetype& item, std::string_view fieldPath, std::string_view op,
                          const void* jsonValPtr, std::string& error);
bool applySpellField(SpellDef& sp, std::string_view fieldPath, std::string_view op,
                     const void* jsonValPtr, std::string& error);
bool applyStatusField(StatusEffectDef& st, std::string_view fieldPath, std::string_view op,
                      const void* jsonValPtr, std::string& error);
bool applyActivityExtendedField(ActivityDef& a, std::string_view fieldPath, std::string_view op,
                                const void* jsonValPtr, std::string& error);
bool parseQuestExtendedFields(QuestDef& q, const void* jsonObjPtr, std::string& error);
bool parseDialogExtendedFields(DialogDef& d, const void* jsonObjPtr, std::string& error);
bool applyQuestExtendedField(QuestDef& q, std::string_view fieldPath, std::string_view op,
                             const void* jsonValPtr, std::string& error);
bool applyDialogExtendedField(DialogDef& d, std::string_view fieldPath, std::string_view op,
                              const void* jsonValPtr, std::string& error);
} // namespace detail

} // namespace modkit
