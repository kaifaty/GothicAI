#pragma once

#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/nativeworldplacement.h"
#include "game/definitions/npcworlddata.h"
#include "game/definitions/scriptvars.h"
#include "game/definitions/stockstoryprograms.h"
#include "game/gamescript_nativecall.h"
#include "game/ownsymbols.h"
#include "game/scripttypes.h"
#include "game/storyscripthost.h"
#include "storygraph/nativeexec.h"
#include "world/records/liveinstances.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class Item;
class Npc;
class Serialize;
class World;

namespace modkit {

class ModGameRules;
struct TradeDef;

struct AmbientDialogSelector final {
  int32_t               guild  = 0;
  uint32_t              types  = 0;
  int32_t               voice  = -1; // -1 = any voice
  std::string           suffix;
  std::vector<uint32_t> topics;
  };

// Optional RPG-layer StoryGraph program runner for ModGameRules (Phase M7f, Option A).
// Executes prepared `story-programs.json` dialogs, MOBSI conditions/actions, world triggers,
// and Director StoryGraph scripts over ScriptVars::State + StoryRecordFields + ModGameRules,
// with zero dependency on GameScript or Daedalus VM.
// Pure standalone games without `story-programs.json` do not instantiate or pay for this runner.
class RpgStoryProgramRunner final {
  public:
    explicit RpgStoryProgramRunner(ModGameRules& rules);
    ~RpgStoryProgramRunner();

    RpgStoryProgramRunner(const RpgStoryProgramRunner&)            = delete;
    RpgStoryProgramRunner& operator=(const RpgStoryProgramRunner&) = delete;

    // Load `story-programs.json`, `dialog-infos.json`, and ambient bindings from a v3 base directory.
    bool initFromBase(const std::filesystem::path& baseDir,
                      const NativeBaseCatalog::Selection& nativeCatalog,
                      std::string* errorOut = nullptr);

    // Initialize directly from an in-memory catalog (standalone games and unit contracts).
    void initFromCatalog(StockStoryPrograms::Catalog programCatalog,
                         NativeBaseCatalog::Selection nativeCatalog = {},
                         std::vector<std::shared_ptr<DialogInstance>> dialogs = {},
                         std::vector<AmbientDialogSelector> ambient = {});

    bool isLoaded() const noexcept { return loaded; }

    // World binding (falls back to GameHost::inst().activeWorld() when unbound).
    void   setWorld(World* w) noexcept { boundWorld = w; }
    World* activeWorld() const;

    // Catalog, program, and symbol lookups.
    const StockStoryPrograms::Entry*           program(uint32_t id) const;
    const StockStoryPrograms::Entry*           program(std::string_view name) const;
    std::optional<storygraph::NativeFunction>  function(std::string_view name) const;
    std::optional<int32_t>                     symbolIndex(std::string_view name) const;
    std::string_view                           symbolName(uint32_t id) const;
    std::string_view                           programName(uint32_t id) const;
    std::optional<StorySymbolKind>             symbolKind(std::string_view name) const;
    std::optional<uint32_t>                    scriptFunctionId(std::string_view name) const;
    bool                                       slotWritable(std::string_view name) const;
    std::vector<std::string_view>              routineVariants(int32_t npcId) const;
    std::string_view                           stockGameSha256() const noexcept;
    const NativeBaseCatalog::Selection&        nativeCatalog() const noexcept { return catalog; }
    const StockStoryPrograms::Catalog&         preparedCatalog() const noexcept { return prepared; }

    // Runtime variables, constants, and actor slots (ScriptVars::State + OwnSymbols).
    ScriptVars::State&             runtimeState() noexcept { return state; }
    const ScriptVars::State&       runtimeState() const noexcept { return state; }
    OwnSymbols&                    ownSymbols() noexcept { return own; }
    const OwnSymbols&              ownSymbols() const noexcept { return own; }
    ScriptVars::Object*            ownedInstance(uint32_t id);
    ScriptVars::Object*            storyOwnedInstance(std::string_view name);
    ScriptVars::Object&            actorSlot(std::string_view name);
    void                           setActor(std::string_view name, Npc* npc);
    void                           setItemSlot(Item* item);
    std::pair<Npc*, Npc*>          storyActors();
    std::optional<int32_t>         globalInt(std::string_view name) const;
    bool                           setGlobalInt(std::string_view name, int32_t value);
    std::optional<int32_t>         intConstant(std::string_view name) const;
    std::string_view               stringSymbol(std::string_view name, std::string_view fallback = {}) const;
    Npc*                           directorNpc(std::string_view name);

    // Native externals registry (pre-populated with RPG-layer externals; extensible by host/mods).
    storygraph::NativeExternals&       externals() noexcept { return nativeExternals; }
    const storygraph::NativeExternals& externals() const noexcept { return nativeExternals; }

    // Execution API.
    bool runProgram(uint32_t id, int32_t& result, bool* failed = nullptr);
    bool runProgram(uint32_t id, Npc* self, Npc* other, int32_t& result, bool* failed = nullptr);
    bool runProgramByName(std::string_view name, Npc* self, Npc* other, int32_t& result, bool* failed = nullptr);

    std::unique_ptr<storygraph::NativeExecutionHost> makeHost(Npc* self, Npc* other, bool effects = false);
    std::string checkProgram(const storygraph::Program& prog, size_t arguments = 0,
                             bool choices = false, bool effects = true);
    storygraph::NativeInterpreter::Result runStoryProgram(
      const storygraph::Program& prog, Npc* self, Npc* other, bool effects = true,
      std::function<std::string(const std::string&, const std::string&)> ownLine = {},
      std::function<bool(const storygraph::Step&)> choices = {},
      const std::vector<storygraph::NativeValue>& args = {});
    storygraph::NativeInterpreter::Result callStoryFunction(
      std::string_view name, Npc* self, Npc* other,
      const std::vector<storygraph::StoryArgument>& args = {});

    // Dialog instances, choices, and execution.
    DialogInstance*         findInfo(uint32_t id) const;
    std::string_view        dialogName(uint32_t id) const;
    std::optional<uint32_t> dialogFunction(std::string_view name, bool condition = false) const;
    bool                    doesNpcKnowInfo(const NpcRecord& npc, size_t infoInstance) const;
    bool                    doesNpcKnowInfo(uint32_t npcSym, uint32_t infoId) const;
    void                    setNpcInfoKnown(uint32_t npcSym, uint32_t infoId);
    void                    skipImportantInfos(Npc& npc, Npc& player);
    std::vector<DlgChoice>  collectStockDialogChoices(const std::shared_ptr<NpcRecord>& player,
                                                      const std::shared_ptr<NpcRecord>& npc,
                                                      const std::vector<uint32_t>& except,
                                                      bool important);
    std::vector<DlgChoice>  updateDialog(const DlgChoice& dlg, Npc& player, Npc& npc);
    DlgExecResult           execDialog(const DlgChoice& dlg, Npc& player, Npc& npc);

    // Ambient dialogs (`B_ASSIGNAMBIENTINFOS` + declarative `ambient_dialogs.json`).
    void assignAmbientInfos(const std::shared_ptr<NpcRecord>& actor);
    void setAmbientSelectors(std::vector<AmbientDialogSelector> selectors) { ambientSelectors = std::move(selectors); }
    const std::vector<AmbientDialogSelector>& ambientDialogSelectors() const noexcept { return ambientSelectors; }
    static std::vector<AmbientDialogSelector> defaultG2AmbientSelectors();

    // Registry patch sync (dialogs, progression hooks, trades) & inventory/trophy settlement.
    void syncRegistryPatches();
    void settleNpcInventory(Npc& npc, Npc* other, bool death);
    void giveDeathTrophies(Npc& npc);
    bool applyPatchedTrade(const std::shared_ptr<RecordInstance>& actor, const TradeDef& tradeDef);
    bool applyPatchedTradesForTrader(const std::shared_ptr<RecordInstance>& actor, std::string_view functionName);
    bool applyModAddedTrades(const std::shared_ptr<RecordInstance>& actor);

    // Named NPC global aliases (`B_INITNPCGLOBALS`) and world-startup / world-entry story transitions.
    void initNpcGlobals();
    void runWorldStartup(std::string_view worldStem);
    void runWorldEntry(std::string_view worldStem);

    // v59 save/load helpers.
    void saveRuntimeState(Serialize& fout) const;
    void loadRuntimeState(Serialize& fin);
    void saveKnownDialogs(Serialize& fout) const;
    void loadKnownDialogs(Serialize& fin);
    void saveDirectorSymbols(Serialize& fout) const;
    bool loadDirectorSymbols(Serialize& fin);
    void saveBennetProgress(Serialize& fout) const;
    void loadBennetProgress(Serialize& fin);
    void resetVarPointers();

    // Internal helpers exposed to `rpg_story_externals.cpp`.
    ModGameRules& rulesRef() noexcept { return rules; }
    const ModGameRules& rulesRef() const noexcept { return rules; }
    Npc*          resolveNpc(const std::shared_ptr<RecordInstance>& inst) const;
    Npc*          resolveNpc(NpcRecord* rec) const;
    Npc*          findNpcById(uint32_t symbolId) const;
    Item*         resolveItem(const std::shared_ptr<RecordInstance>& inst) const;
    int           nextAiOutOrderId() noexcept { return aiOutOrderId++; }
    void          resetAiOutOrderId() noexcept { aiOutOrderId = 0; }
    int32_t       runDialogFunction(uint32_t id);

  private:
    class Host;

    void registerBuiltinExternals();
    void indexDialogs();
    void syncAmbientFromRegistry();
    ScriptVars::Value serializeSlotValue(const ScriptVars::Slot& slot) const;

    ModGameRules&                                 rules;
    World*                                        boundWorld = nullptr;
    bool                                          loaded     = false;
    StockStoryPrograms::Catalog                   prepared;
    NativeBaseCatalog::Selection                  catalog;
    ScriptVars::State                             state;
    OwnSymbols                                    own;
    storygraph::NativeExternals                   nativeExternals;
    std::vector<std::shared_ptr<DialogInstance>>  dialogsInfo;
    std::unordered_map<uint32_t, DialogInstance*> dialogsById;
    std::unordered_map<uint32_t, DialogInstance>  baselineDialogs;
    std::unordered_set<uint32_t>                  disabledDialogInfoIds;
    std::unordered_map<std::string, std::string>  patchedTradeFns;
    std::unordered_set<std::string>               relocatedTradeIds;
    bool                                          hasModAddedTrades = false;
    std::pair<const RecordInstance*, std::string> lastAppliedPatchedTrade;
    std::set<std::pair<uint32_t, uint32_t>>       dlgKnownInfos;
    std::vector<AmbientDialogSelector>            ambientSelectors;
    std::optional<NpcWorldData::Globals>          npcGlobals;
    std::optional<NativeWorldPlacement::Definitions> worldPlacement;
    int32_t                                       bennetOreMission  = 0;
    int32_t                                       bennetOreTeaching = 0;
    int                                           aiOutOrderId = 0;
  };

} // namespace modkit
