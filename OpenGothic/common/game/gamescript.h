#pragma once

#include "game/definitions/nativeworldplacement.h"
#include "daedalus/vm.h"
#include "daedalus/classes.h"

#include <array>
#include <memory>
#include <map>
#include <optional>
#include <set>
#include <random>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <variant>

#include <Tempest/Matrix4x4>
#include <Tempest/Painter>

#include "game/definitions/svmdefinitions.h"
#include "game/definitions/deathtrophydefinitions.h"
#include "game/definitions/symbolcatalog.h"
#include "game/definitions/spelldefinitions.h"
#include "game/aiouputpipe.h"
#include "game/constants.h"
#include "game/scripttypes.h"
#include "game/storyscripthost.h"
#include "game/gamerules.h"
#include "game/gothicguildtraits.h"
#include "game/questlog.h"
#include "game/ownsymbols.h"
#include "game/gamescript_startupfloor.h"
#include "game/gamescript_inventorytransfer.h"
#include "game/gamescript_nativecall.h"
#include "game/itemdefinitionruntime.h"
#include "game/routinedefinitionruntime.h"
#include "game/npcdefinitionruntime.h"
#include "game/activitydefinitionruntime.h"
#include "modkit/rpg_effects.h"
#include "modkit/rpg_routines.h"
#include "modkit/rpg_rules.h"
#include "world/npcactivityprobe.h"
#include "asset/worldtypes.h"
#include "storygraph/nativeexec.h"

namespace storygraph { struct Program; struct Value; }
namespace modkit { class ContentRegistry; struct QuestRuntimeState; struct StringEntryDef; struct TradeDef; }

class GameSession;
class GameStoryExternals;
class World;
class Npc;
class Item;
class VisualFx;
class ParticleFx;
class Serialize;
class Gothic;

class GameScript final : public GameRules, public IStoryScriptHost {
  public:
    GameScript(GameSession &owner);
    ~GameScript() override;

    using DlgChoice = ::DlgChoice;
    using PerDist = ::PerDist;
    using PhysicalSpell = ::PhysicalSpell;

    using SymbolKind = ::StorySymbolKind;

    IStoryScriptHost*       storyHost() override { return this; }
    const IStoryScriptHost* storyHost() const override { return this; }

    std::optional<int32_t>    globalIntSymbol(std::string_view name) const override;
    std::string_view          stringSymbol(std::string_view name, std::string_view fallback) const override;
    bool                      isPartyMember(const Npc& npc) override;
    std::optional<bool>       queryNpcKnowsInfo(const Npc& npc, std::string_view name) override;
    std::optional<std::string> itemNameForQuery(size_t instance) override;
    std::optional<int32_t>     itemValueForQuery(size_t instance) const override;
    std::optional<int32_t>     intConstant(std::string_view name) const override;
    std::optional<uint32_t>    findItemInstance(std::string_view name) const override;
    bool                      setGlobalIntSymbol(std::string_view name, int32_t value) override;
    void                      setPartyMember(Npc& npc, bool active) override;
    bool                      markNpcInfoKnown(const Npc& npc, std::string_view name) override;
    void                      endDirectorDialog(Npc& npc) override;
    void                      applyStartupPlacementOverrides(World& wrld);

    std::string_view symbolName(size_t id) override;
    ScriptFn         findFunction(std::string_view name) override;
    int32_t          intSymbol(std::string_view name, int32_t fallback) override;
    std::string_view stringSymbol(std::string_view name) override;
    bool             isNpcInstance(size_t id) override;
    auto             npcRecord(size_t id) -> std::shared_ptr<NpcRecord> override;
    size_t           goldItemId() const override;
    int              whirlwindDuration() override;
    void             startupFloorForget(Npc& npc) override;
    void             startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) override;
    void             startupFloorBeforeKeep(Npc& npc) override;
    std::array<int32_t,3> storyNpcTypes() override;
    size_t           scriptStatePayloadSize() const override;

    DamageValue damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll=-1) override;
    DamageValue damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) override;
    float meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) override;
    DamageValue damageFall(Npc& npc, float speed) override;
    int32_t vanillaChance(int32_t hitChance, float distance) override;
    Damage rangeDamageValue(Npc& npc) override;
    int32_t damageTypeMask(Npc& npc) override;
    const FightTactic& fightAi(size_t tactic) override;
    float attackFinishDistance() override;

    bool         hasSymbolName(std::string_view fn);
    void         runStartup(std::string_view fn);
    void         runWorldInit(std::string_view fn);
    void         invokeWorldTrigger(std::string_view fn) override;

    auto         createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind) -> std::shared_ptr<NpcRecord> override;
    uint32_t     initializeInstanceNpc(const std::shared_ptr<NpcRecord>& npc, size_t instance) override;
    auto         loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> override;
    void         bindNpc(const std::shared_ptr<NpcRecord>& npc) override;
    auto         copyNpc(const std::shared_ptr<NpcRecord>& npc) -> std::shared_ptr<NpcRecord> override;
    void         restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) override;
    void         detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) override;
    Npc*         findNpc(NpcRecord* npc) override;
    auto         createItem(Item& owner, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> override;
    auto         createItem(size_t instance) -> std::shared_ptr<ItemRecord> override;
    auto         createItemForQuery(size_t instance) -> std::shared_ptr<ItemRecord> override;
    void         registerStockItems(modkit::ContentRegistry& registry) const;
    void         registerStockSpells(modkit::ContentRegistry& registry) const;
    void         registerStockStatuses(modkit::ContentRegistry& registry) const;
    auto         loadItem(Serialize& fin, Item& owner, uint32_t& kind) -> std::shared_ptr<ItemRecord> override;
    void         attachItem(const std::shared_ptr<ItemRecord>& item, Item& owner) override;
    void         initializeInstanceItem(const std::shared_ptr<daedalus::IItem>& item, size_t instance);
    bool         exchangeNpcRoutine(Npc& npc, std::string_view name) override;
    void         resetVarPointers();

    void         initDialogs();
    void         refreshPatchedContent(const modkit::ContentRegistry& registry);
    void         refreshPatchedDialogs(const modkit::ContentRegistry& registry);
    void         setCombatFormulaCallback(std::function<modkit::CombatFormulaResult(const modkit::CombatFormulaInput&)> fn) {
      combatFormulaFn = std::move(fn);
      }
    void         setLevelUpCallback(std::function<modkit::LevelUpHookResult(const modkit::LevelUpHookInput&)> fn);
    void         setRoutineEnterCallback(modkit::RpgRoutineRuntime::LifecycleHookFn fn) {
      routineEnterFn = std::move(fn);
      }
    void         setRoutineExitCallback(modkit::RpgRoutineRuntime::LifecycleHookFn fn) {
      routineExitFn = std::move(fn);
      }
    const modkit::RpgRoutineRuntime& modRoutines() const noexcept { return modRoutineRuntime; }
    const modkit::RulesDef&      activeRules() const noexcept;
    const modkit::RpgGuildTable& guildTable() const noexcept { return rpgGuildTable; }
    const std::function<modkit::CombatFormulaResult(const modkit::CombatFormulaInput&)>& combatFormulaCallback() const noexcept {
      return combatFormulaFn;
      }
    bool         hasPatchedOutputUnit(std::string_view key) const override;
    bool         hasPatchedTradeFunction(std::string_view upperFn) const;
    void         saveQuests(Serialize& fout);
    void         loadQuests(Serialize& fin);
    void         saveBennetProgress(Serialize& fout) const;
    void         loadBennetProgress(Serialize& fin);
    void         saveVar(Serialize& fout);
    void         loadVar(Serialize& fin);
    void         initPerceptions();
    void         savePerc(Serialize& fout);
    void         loadPerc(Serialize& fin);

    bool         usesVerifiedNpcProgram() const override { return nativeRoutineProgram; }
    std::string_view stockGameSha256() const override;
    bool         ownsNativeBennetProgram(uint32_t function) const;
    // The caller binds the ambient NPC context for stock dialogs.
    bool         invokeStockProgram(uint32_t id, int32_t& result, bool* failed = nullptr) override;
    const storygraph::Program* preparedStockProgram(uint32_t id) override;
    std::string_view storyProgramName(uint32_t id) override;
    std::string_view storySymbolName(uint32_t id) override;
    std::optional<int32_t> storySymbolIndex(std::string_view name) override;
    std::optional<SymbolKind> storySymbolKind(std::string_view name) override;
    std::optional<uint32_t> storyScriptFunctionId(std::string_view name) override;
    bool storySlotWritable(std::string_view name) override;
    std::string addStoryVariable(std::string_view name, int32_t first) override;
    Npc* directorNpc(std::string_view name) override;
    std::optional<uint32_t> storyNpcId(std::string_view name) override;
    std::string_view storyNpcName(uint32_t id) override;
    std::string_view storyItemName(uint32_t id) override;
    std::vector<std::string_view> storyRoutineVariants(int32_t npcId) const override;
    std::optional<storygraph::NativeFunction> storyFunction(std::string_view name) override;
    std::unique_ptr<storygraph::NativeExecutionHost> makeStoryHost(Npc* self, Npc* other, bool effects = false) override;
    std::string checkStoryProgram(const storygraph::Program& program, size_t arguments = 0, bool choices = false,
                                  bool effects = true) override;
    storygraph::NativeInterpreter::Result runStoryProgram(const storygraph::Program& program, Npc* self, Npc* other,
      bool effects = true, std::function<std::string(const std::string&,const std::string&)> ownLine = {},
      std::function<bool(const storygraph::Step&)> choices = {}, const std::vector<storygraph::NativeValue>& args = {}) override;
    storygraph::NativeInterpreter::Result callStoryFunction(std::string_view name, Npc* self, Npc* other,
      const std::vector<storygraph::StoryArgument>& args = {}) override;
    // symbols of ours: the AI director's story variables and npc's
    inline auto& ownSymbols() { return own; }
    std::optional<DirectorSymbolInfo> findDirectorSymbol(std::string_view name) const override;
    std::optional<int32_t>            directorIntValue(std::string_view name) const override;
    bool                              setDirectorIntValue(std::string_view name, int32_t value) override;
    bool loadDirectorState(Serialize& fin);
    std::optional<uint32_t> addDirectorNpcSymbol(std::string_view name, std::string_view like, std::string& why) override;

    using DirectorNpcLook = ::DirectorNpcLook;
    bool hasDirectorNpcVisual() const override;
    void setupDirectorNpcEquipment(Npc& npc, const DirectorNpcLook* look,
                                   std::span<const std::pair<uint32_t,int32_t>> items) override;

    auto         questLog() const -> const QuestLog& override;
    const QuestLog* rulesQuestLog() const override { return &quests; }
    void         syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry) override;
    void         log_createtopic   (std::string_view topicName, int section);
    void         log_settopicstatus(std::string_view topicName, int status);
    void         log_addentry      (std::string_view topicName, std::string_view entry);
    int32_t      storyChapterValue() const override { return storyChapter > 0 ? storyChapter : 1; }
    bool         hasKnownDialog(std::string_view dialogId) const override;
    modkit::IScriptSymbolBridge& scriptBridge() { return symbolBridge; }
    bool         openModDocument(const modkit::DocumentOpenSpec& spec);
    bool         openModDocument(Npc&, const modkit::DocumentOpenSpec& spec) override { return openModDocument(spec); }

    const World& world() const;
    World&       world();
    uint64_t     tickCount() const;
    void         tick(uint64_t dt) override;

    // Draws for `actor` come from its own stream when the test bench isolated it; everything
    // else (and every NPC by default) shares randGen in tick order.
    uint32_t     rand(uint32_t max, const Npc* actor = nullptr) override;
    // the random numbers start over (the test bench)
    void         setSeed(uint32_t s) { randGen.seed(s); }
    // Body arena opt-in: the actor's native choices, damage rolls and own scripts no longer
    // depend on how many draws the rest of the world made before it.
    void         isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream);
    void         clearIsolatedRandom() { isolatedRandom.clear(); }
    // Drops one actor's private stream; only the pointer value is used, the NPC may be gone.
    void         releaseIsolatedRandom(const Npc* actor) { isolatedRandom.erase(actor); }
    std::string  randomState(const Npc* actor) const override;
    void         removeItem(Item& it);

    void         setInstanceNPC (std::string_view name, Npc& npc) override;
    void         setInstanceItem(Npc& holder, size_t itemId) override;

    AiOuputPipe* openAiOuput() override;
    AiOuputPipe* openDlgOuput(Npc &player, Npc &npc) override;

    ScriptFn         playerPercAssessMagic() override;
    std::string_view currencyName() const { return goldTxt; }
    int              npcDamDiveTime() override;
    // cm: G2's dice for arrows - the talent's chance at the first, none at the second (AI_Constants.d)
    float            rangedChanceMinDist() const { return rangedChanceMin; }
    float            rangedChanceMaxDist() const { return rangedChanceMax; }
    uint32_t         lockPickId() const override;

    const FocusRecord&           focusNorm()  const override { return cFocusNorm;  }
    const FocusRecord&           focusMelee() const override { return cFocusMelee; }
    const FocusRecord&           focusRange() const override { return cFocusRange; }
    const FocusRecord&           focusMage()  const override { return cFocusMage;  }
    const GuildRecord&           guildVal()   const override { return *cGuildVal;  }
    const GuildTraits&           guildTraits() const override { return guildsPatched ? rpgGuildTable.guildTraits() : gothicGuildTraits(); }

    std::string_view            menuMain() const;

    // the hero has heard this dialog of the npc's, as when it is played (Npc_KnowsInfo)
    void                        setNpcInfoKnown(const NpcRecord& npc, const daedalus::IInfo& info);
    bool                        doesNpcKnowInfo(const NpcRecord& npc, size_t infoInstance) const override;
    std::pair<Npc*,Npc*>         storyActors() override;
    std::string_view            storyDialogName(uint32_t info) const override;
    std::optional<uint32_t>      storyDialogFunction(std::string_view name, bool condition = false) const override;
    size_t                      findSymbolIndex(std::string_view s) override;

    const AiState&              aiState  (ScriptFn id) override;
    const SpellRecord&          spellDesc(int32_t splId) override;
    const VisualFx*             spellVfx (int32_t splId) override;
    PhysicalSpell              physicalSpell(int32_t splId) const override;
    std::string_view           spellTag(int32_t splId) const override;
    int32_t                     directRuneManaCost(int32_t splId) override;

    auto dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc, const std::vector<uint32_t> &except, bool includeImp) -> std::vector<DlgChoice> override;
    auto updateDialog (const GameScript::DlgChoice &dlg, Npc &player, Npc &npc) -> std::vector<GameScript::DlgChoice> override;
    DlgExecResult exec(const DlgChoice &dlg, Npc &player, Npc &npc);
    void execDialog(const DlgChoice &dlg, Npc &player, Npc &npc) override { (void)exec(dlg, player, npc); }

    void  printCannotUseError         (Npc &npc, int32_t atr, int32_t nValue) override;
    void  printCannotCastError        (Npc &npc, int32_t plM, int32_t itM) override;
    void  printCannotBuyError         (Npc &npc) override;
    void  printMobMissingItem         (Npc &npc) override;
    void  printMobAnotherIsUsing      (Npc &npc) override;
    void  printMobMissingKey          (Npc &npc) override;
    void  printMobMissingKeyOrLockpick(Npc &npc) override;
    void  printMobMissingLockpick     (Npc &npc) override;
    void  printMobTooFar              (Npc &npc) override;

    void invokeState(const std::shared_ptr<NpcRecord>& hnpc, const std::shared_ptr<NpcRecord>& hother, const char* name) override;
    int  invokeState(Npc* npc, Npc* other, Npc *victim, ScriptFn fn) override;
    void invokeItem (Npc* npc, ScriptFn fn) override;
    void onUseItem  (Npc& npc, Item& it) override;
    void onEquipItem(Npc& npc, Item& it, bool equip) override;
    int  invokeMana (Npc& npc, Npc* target, int mana) override;
    int  invokeManaRelease (Npc& npc, Npc* target, int mana) override;
    void invokeSpell(Npc& npc, Npc *target, Item&  fn) override;
    int  invokeCond (Npc& npc, std::string_view func) override;
    void invokePickLock(Npc& npc, int bSuccess, int bBrokenOpen) override;
    void invokeRefreshAtInsert(Npc& npc) override;
    auto canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) -> CollideMask override;

    int  playerHotKeyScreenMap(Npc& pl) override;
    void playerHotLamePotion(Npc& pl) override;
    void playerHotLameHeal(Npc& pl) override;

    const PerDist& percRanges() const override { return perceptionRanges; }
    bool usesNativeQuietSound(ScriptFn callback) const override;

    bool isDead       (const Npc &pl) override;
    bool isUnconscious(const Npc &pl) override;
    bool isTalk       (const Npc &pl) override;
    bool isAttack     (const Npc &pl) const override;
    bool usesAiStateStatus() const override { return true; }
    // the npc's important dialogs count as told to the player: it will not stop him to talk (test helper)
    void skipImportantInfos(Npc& npc, Npc& pl) override;

    std::string_view spellCastAnim(Npc& npc, Item&  fn) override;
    std::string_view messageFromSvm(std::string_view id,int voice) const override;
    std::string_view originalMessageName(std::string_view id) const override;
    std::string_view messageByName (std::string_view id) const override;
    std::string      resolveOutputAudioCue(std::string_view outputname) const;
    uint32_t         messageTime   (std::string_view id) const override;

    void     printNothingToGet() override;
    float    tradeValueMultiplier() const override { return tradeValMult; }
    float    tradeBuyMultiplier() const override { return tradeBuyMult; }
    void     useInteractive(const std::shared_ptr<NpcRecord>& hnpc, std::string_view func) override;
    Attitude guildAttitude(const Npc& p0,const Npc& p1) const override;
    Attitude personAttitude(const Npc& p0,const Npc& p1) const override;
    bool     isFriendlyFire(const Npc& src, const Npc& dst) const override;
    bool     isGuildWolf(uint32_t guild) const override;
    bool     isHumanGuild(uint32_t guild) const override;
    bool     isBanditGuild(uint32_t guild) const override;
    std::string_view guildName(uint32_t guild) const override;

    BodyState schemeToBodystate(std::string_view sc) override;

    void      onWldItemRemoved(const Item& itm) override;
    void      fixNpcPosition(Npc& npc, float angle0, float distBias) override;
    StartupFloor& startupFloor() { return floorDefer; }

    const ActivityEvents::Record* eventActivity(ScriptFn init) override;
    std::vector<std::string_view> eventActivityNames() override;
    void         runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) override;
    bool         routineTimerDue(const Npc& npc, ScriptFn loop) const override;
    std::optional<gtime> monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const override;

    // The scheduler checks these windows in order; the society export preserves that order.
    static constexpr const char* monsterScheduler = "ZS_MM_ALLSCHEDULER";
    struct MonsterRoutineWindow {
      const char* state;
      const char* start;
      const char* end;
      size_t      stockStart;
      size_t      stockEnd;
      };
    // Native phases use verified stock slots. Society export resolves the field names from the loaded program.
    static constexpr MonsterRoutineWindow monsterRoutineWindows[] = {
      {"ZS_MM_RTN_SLEEP",     "AIV_MM_SLEEPSTART",     "AIV_MM_SLEEPEND",     30, 31},
      {"ZS_MM_RTN_REST",      "AIV_MM_RESTSTART",      "AIV_MM_RESTEND",      32, 33},
      {"ZS_MM_RTN_ROAM",      "AIV_MM_ROAMSTART",      "AIV_MM_ROAMEND",      34, 35},
      {"ZS_MM_RTN_EATGROUND", "AIV_MM_EATGROUNDSTART", "AIV_MM_EATGROUNDEND", 36, 37},
      {"ZS_MM_RTN_WUSEL",     "AIV_MM_WUSELSTART",     "AIV_MM_WUSELEND",     38, 39},
      {"ZS_MM_RTN_ORCSIT",    "AIV_MM_ORCSITSTART",    "AIV_MM_ORCSITEND",    40, 41},
      };

  private:
    enum MonsterRoutine { MonsterSleep, MonsterRest, MonsterRoam, MonsterEatGround, MonsterWusel, MonsterOrcSit };
    friend struct NpcDefinitionContract;
    friend class Marvin;
    friend class StoryRuntime;
    friend class GameStoryExternals;
    class StockPrograms;
    StockPrograms& storyPrograms();
    struct BennetOre;
    struct BennetOreDialog;
    bool invokeActivity(Npc& npc, uint32_t function, NpcActivityProbe::Phase& probe);
    bool invokeNativeRoutine(Npc& npc, uint32_t function, std::string_view name, NpcActivityProbe::Phase& probe);
    bool invokeNativeRoutine(Npc& npc, const daedalus::DaedalusSymbol& symbol, NpcActivityProbe::Phase& probe) {
      return invokeNativeRoutine(npc, symbol.index(), symbol.name(), probe);
      }
    bool runMovementRoutine(Npc& npc, std::string_view name, int& result);
    bool runFearOrSleepSpell(Npc& npc, std::string_view name, int& result);
    bool runFreezeOrWhirlwindSpell(Npc& npc, std::string_view name, int& result);
    void stopInterruptedSpell(Npc& npc, bool resumeRoutine = false);
    bool invokeNativeStatusPerception(Npc& npc, std::string_view name, NpcActivityProbe::Phase& phase);
    bool invokeNativeStatusPerception(Npc& npc, const daedalus::DaedalusSymbol& symbol, NpcActivityProbe::Phase& phase) {
      return invokeNativeStatusPerception(npc, symbol.name(), phase);
      }
    void stopMagicFear(Npc& npc);
    void stopMagicSleep(Npc& npc);
    void sayMagicReaction(Npc& npc, std::string_view line, bool overlay);
    void raisePaladinZombie(Npc& npc);
    bool runItemRoutine(Npc& npc, std::string_view name, int& result);
    int32_t giveInventoryItems(const std::shared_ptr<daedalus::INpc>& giver,
                               const std::shared_ptr<daedalus::INpc>& taker, int32_t item, int32_t amount);
    bool runPointRoutine(Npc& npc, std::string_view name, int& result);
    bool runBanditCamp(Npc& npc, std::string_view name, int& result);
    bool runDormantGolem(Npc& npc, std::string_view name, int& result);
    bool invokeNativeRoutineReaction(Npc& npc, std::string_view name, NpcActivityProbe::Phase& phase);
    bool invokeNativeRoutineReaction(Npc& npc, const daedalus::DaedalusSymbol& symbol, NpcActivityProbe::Phase& phase) {
      return invokeNativeRoutineReaction(npc, symbol.name(), phase);
      }
    void wakeDormantGolem(Npc& npc);
    void assessSleepTalk(Npc& npc);
    void runPortalEarthquake(Npc& npc);
    void resetRoutineNpc(const std::shared_ptr<daedalus::INpc>& self);
    bool npcBodyStateContains(const std::shared_ptr<daedalus::INpc>& self, int32_t state);
    bool runSocialRoutine(Npc& npc, std::string_view name, int& result);
    bool runTalk(Npc& npc, std::string_view name, int& result);
    bool runObservePlayer(Npc& npc, std::string_view name, int& result);
    bool runClearRoom(Npc& npc, std::string_view name, int& result);
    bool runHumanReaction(Npc& npc, std::string_view name, int& result);
    bool runHumanAttack(Npc& npc, std::string_view name, int& result);
    void sayAttackReason();
    void sayAttackEnd();
    bool runHumanFlee(Npc& npc, std::string_view name, int& result);
    bool runWatchFight(Npc& npc, std::string_view name, int& result);
    bool runFakeGuildComment(Npc& npc, std::string_view name, int& result);
    bool runHumanPlunder(Npc& npc, std::string_view name, int& result);
    bool runControlSpell(Npc& npc, std::string_view name, int& result);
    void stopControlSpell(const std::shared_ptr<daedalus::INpc>& self, bool continueRoutine);
    void validateCombatTarget(const std::shared_ptr<daedalus::INpc>& self);
    void settleNpcInventory(Npc& npc,bool death);
    bool runDeadState(Npc& npc, std::string_view name, int& result);
    bool isCanyonRazor(const std::shared_ptr<daedalus::INpc>& actor);
    bool dropsUnconsciousNpc();
    void showRemainingCanyonRazors();
    bool runUnconsciousState(Npc& npc, std::string_view name, int& result);
    bool runHealSelf(Npc& npc, std::string_view name, int& result);
    bool runSpellVictimState(Npc& npc, std::string_view name, int& result);
    bool runMonsterScheduler(Npc& npc, std::string_view name, int& result);
    bool runMonsterRoutine(Npc& npc, std::string_view name, int& result);
    bool runMonsterAttack(Npc& npc, std::string_view name, int& result);
    bool runMonsterThreat(Npc& npc, std::string_view name, int& result);
    bool runMonsterFlee(Npc& npc, std::string_view name, int& result);
    bool runMonsterHunt(Npc& npc, std::string_view name, int& result);
    bool runMonsterEatBody(Npc& npc, std::string_view name, int& result);
    bool runMonsterDragonRest(Npc& npc, std::string_view name, int& result);
    bool runMonsterSheepFollow(Npc& npc, std::string_view name, int& result);
    bool runMonsterSummoned(Npc& npc, std::string_view name, int& result);
    int32_t detectWisp();
    int32_t detectWispItem();
    void approachWispItem();
    bool nativeMonsterPerceptionsEnabled();
    bool invokeNativeMonsterPerception(std::string_view name, NpcActivityProbe::Phase& probe);
    bool invokeNativeMonsterPerception(const daedalus::DaedalusSymbol& symbol, NpcActivityProbe::Phase& probe) {
      return invokeNativeMonsterPerception(symbol.name(), probe);
      }
    void runMonsterAssessBody();
    void runMonsterAssessDamage();
    void runMonsterAssessEnemy();
    void runMonsterAssessOthersDamage();
    void runMonsterAssessPlayer();
    void assignDragonTalk(const std::shared_ptr<daedalus::INpc>& dragon);
    void runMonsterAssessWarn();
    void runMonsterAssessSurprise();
    void runMonsterAssessQuietSoundSleep();
    void runMonsterSummonedAssessTalk();
    void awakenStoneGuardian(const std::shared_ptr<daedalus::INpc>& actor);
    bool monsterWantsToEat(const std::shared_ptr<daedalus::INpc>& monster, const std::shared_ptr<daedalus::INpc>& body);
    bool monsterPredatorFoundPrey(const std::shared_ptr<daedalus::INpc>& predator, const std::shared_ptr<daedalus::INpc>& prey);
    bool runRoamingRoutine(Npc& npc, std::string_view name, int& result);
    bool runShrinkState(Npc& npc, std::string_view name, int& result);
    bool runMagicHurtState(Npc& npc, std::string_view name, int& result);
    void magicHurtNpc(const std::shared_ptr<daedalus::INpc>& attacker, const std::shared_ptr<daedalus::INpc>& target,
                      int32_t damage);
    void ghostSpecialDamage(const std::shared_ptr<daedalus::INpc>& attacker, const std::shared_ptr<daedalus::INpc>& defender);
    void beliarWeaponSpecialDamage(const std::shared_ptr<daedalus::INpc>& attacker, const std::shared_ptr<daedalus::INpc>& defender);
    bool hasReadiedBeliarWeapon();
    bool isBeliarWeaponItem(const std::shared_ptr<daedalus::IItem>& weapon);
    void assessMagic(Npc& npc);
    static bool hasScriptedMagicState(int32_t spellId) noexcept;
    void givePlayerXp(int32_t amount);
    bool monsterRoutineWindowActive(const Npc& npc, const MonsterRoutineWindow& window);
    void enableMonsterRoutinePerceptions(Npc& npc);
    bool isMonsterMage(const std::shared_ptr<daedalus::INpc>& npc);
    void beginMonsterRoutine(Npc& npc, bool desynchronize = true, WalkBit mode = WalkBit::WM_Walk);
    bool endMonsterRoutine(Npc& npc, MonsterRoutine routine);
    void removeRavensStoneGuardians(Npc& npc);
    std::shared_ptr<daedalus::INpc> nativeNpc(std::string_view name);
    int32_t npcRuleInt(std::string_view name, uint16_t index = 0);
    void setNpcRuleInt(std::string_view name, int32_t value, uint16_t index = 0);
    std::string_view npcRuleString(std::string_view name) const;
    void setNpcRuleString(std::string_view name, std::string_view value);
    void loadNativeRoutines();
    void loadNativeRoutineExchange();
    void startOtherRoutine(const std::shared_ptr<daedalus::INpc>& actor,std::string_view routine);
    void runGregRoutineTransition(const daedalus::INpc& self);

    using NativeRoutineCallback = bool (GameScript::*)(Npc&, std::string_view, int&);
    enum class RoutineWake : uint8_t { Timer, Sleep, Smalltalk, Herald, Concert };
    struct NativeRoutinePhase {
      std::string_view state;
      NativeRoutineCallback callback;
      uint32_t minStateTime = 0;
      RoutineWake wake = RoutineWake::Timer;
      bool enters = false;
      const MonsterRoutineWindow* monsterWindow = nullptr;
      };
    void refreshNpcAtInsert(Npc& npc);
    void loadNativeNpcDeath();
    void loadNativeDeathTrophies();
    void giveDeathTrophies(const std::shared_ptr<daedalus::INpc>& actor);
    void loadNativeNpcGlobals();
    void loadNativeMonsterAttitudes();
    void loadNativeWorldEntry();
    void runNativeWorldRooms(std::string_view name);
    void runNativeAddonChapterEntry();
    static storygraph::NativeValue nativeWorldActor(const ScriptVars::Object& actor);
    storygraph::NativeValue nativeWorldOperation(std::string_view name,
      std::initializer_list<storygraph::NativeValue> args = {},const ScriptVars::Object& actor = {});
    void nativeWorldFunction(std::string_view name,const std::vector<storygraph::StoryArgument>& args = {});
    void nativeWorldSpawn(const NativeWorldPlacement::Spawn& row);
    int32_t nativeWorldNumber(std::string_view name) const;
    void nativeWorldFlag(std::string_view name,int32_t value);
    int32_t nativeWorldActorId(std::string_view name,bool npc);
    void runWorldFirstEntryTrigger(bool oldWorld);
    void removeFinishedGhosts();
    void invokeKillNpc(int32_t symbol);
    void killNpc(int32_t symbol);
    void removeNpc(int32_t symbol);
    int32_t countDragonDeaths(const std::shared_ptr<daedalus::INpc>& actor);
    void initializeInstanceNpc(const std::shared_ptr<daedalus::INpc>& npc, size_t instance);
    std::optional<uint32_t> npcTemplateId(uint32_t instance) const;
    void initializeNpcDefinition(const std::shared_ptr<daedalus::INpc>& npc, uint32_t templateId);
    static void applyNpcConstructorField(NpcRecord& npc, const NpcDefinitionRuntime::Field& field);
    bool applyNpcConstructorCall(const std::shared_ptr<daedalus::INpc>& npc,const NpcDefinitionRuntime::Call& call);
    int32_t callNpcHelperOperation(const std::shared_ptr<daedalus::INpc>& npc,std::string_view name,
                                   std::span<const NpcHelperDefinitions::Value> arguments,bool returns);
    bool invokeNpcHelper(const std::shared_ptr<daedalus::INpc>& npc,uint32_t function,
                         std::span<const NpcHelperDefinitions::Value> args);
    bool startHotkeyPotion(Npc& pl, bool mana);
    bool useInstantHotkeyPotion(Npc& pl, bool mana, std::string_view emptyMsg, std::string_view fullMsg);

    struct GlobalOutput : AiOuputPipe {
      explicit GlobalOutput(GameScript& owner):owner(owner){}

      bool output   (Npc &npc, std::string_view text) override;
      bool outputSvm(Npc& npc, std::string_view text, std::string_view svm, Npc* target) override;
      bool outputOv (Npc& npc, std::string_view text, std::string_view svm, Npc* target) override;
      bool printScr (Npc& npc, int time, std::string_view msg, int x,int y, std::string_view font) override;
      bool isFinished() override;

      bool close() override { return true; }

      GameScript& owner;
      };

    template<class R, class... P>
    void bindExternal(const std::string& name, R(GameScript::*function)(P...));

    // StartupFloor: the NPC arguments of an external about to run.
    template <class ... A>
    void floorBarrier(size_t id, const A& ... v) {
      Npc*   args[sizeof...(A)+1] = {};
      size_t count = 0;
      (floorArg(args,count,v), ...);
      floorDefer.external(id,args,count);
      }
    template <class T>
    void floorArg(Npc**, size_t&, const T&) {}
    void floorArg(Npc** args, size_t& count, const std::shared_ptr<daedalus::INpc>& v);
    void floorArg(Npc** args, size_t& count, const std::shared_ptr<daedalus::DaedalusInstance>& v);

    void  initCommon();
    void  initSettings();
    void  loadDialogOU();
    void  loadNativeAmbientInfos();
    void  loadNativeAiStates();
    void  bindRuntimeVariable(std::string_view name, int32_t& value);
    void  bindRuntimeVariable(std::string_view name, std::string& value);
    void  readDialogInfos();
    void  refreshLessonCaptions(const std::unordered_set<uint32_t>& overriddenDescIds);
    void  initG2DefaultRules();
    void  executeNativeGivePlayerXp(int32_t amount);
    int32_t evalNativeLearnCostAttribute(const std::shared_ptr<daedalus::INpc>& oth, int32_t attribut);
    int32_t evalNativeLearnCostTalent(const std::shared_ptr<daedalus::INpc>& oth, int32_t talent, int32_t skill);
    int32_t crimePercDistInt(std::string_view name);

    Item* findItem(daedalus::IItem* handle);
    Item* findItemById(size_t id);
    Item* findItemById(const std::shared_ptr<daedalus::DaedalusInstance>& handle);
    Npc*  findNpc(daedalus::INpc*           handle);
    Npc*  findNpc(const std::shared_ptr<daedalus::INpc>& handle);
    Npc*  findNpcById (const std::shared_ptr<daedalus::DaedalusInstance>& handle);
    Npc*  findNpcById (size_t id);
    auto  findInfo    (size_t id) -> daedalus::IInfo*;

    void storeItem(Item* it);
    bool invokeNativeMobState(uint32_t id, std::string_view name);
    void runStockPickLock(int32_t success, int32_t brokenOrOpen);
    void runStockHeroFeedback(std::string_view message, std::string_view line={}, bool gesture=false);
    void runStockHeroMissingLockpick();
    void runStockHeroEmptyLoot();
    void runStockHeroEquipDenial(bool player, int32_t attribute, int32_t required);
    void runStockHeroCastDenial(bool player, int32_t requiredCircle, int32_t actualCircle);
    void runStockHeroWeaponPenalty();

    bool aiOutput   (Npc &from, std::string_view name, bool overlay);
    bool aiOutputSvm(Npc &from, std::string_view name, std::string_view svm, Npc* target, bool overlay);

    bool searchScheme(std::string_view sc, std::string_view listName);
    struct QuietSoundReaction {
      ScriptFn callback;
      int32_t heightLimit = 0;
      int32_t indoorHeightLimit = 0;
      };
    bool nativeRoomReactionsEnabled() const;
    bool invokeNativeRoomPerception(std::string_view name, NpcActivityProbe::Phase& phase);
    bool invokeNativeRoomPerception(const daedalus::DaedalusSymbol& symbol, NpcActivityProbe::Phase& phase) {
      return invokeNativeRoomPerception(symbol.name(), phase);
      }
    void loadNativeRoomReaction();
    void loadNativeHumanPerceptions();
    void bindCrimeGlobals();
    void loadNativeCrimeReports();
    bool nativeHumanPerceptionsEnabled() const;
    bool invokeNativeHumanPerception(ScriptFn fn, NpcActivityProbe::Phase& phase);
    int32_t runDrawWeaponReaction();
    void runThreatReaction();
    void runWarnReaction();
    void runFightSoundReaction();
    void runFightDefeat();
    void runCheerFight();
    bool hasAttackReasonToKill(const std::shared_ptr<daedalus::INpc>& npc);
    void rememberFleeCheck(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool alwaysRansacks(const std::shared_ptr<daedalus::INpc>& self);
    bool wantsToRansack(const std::shared_ptr<daedalus::INpc>& self);
    void queueFinishingMove(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool wantsToAttackSheepKiller(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool wantsToAttackThief(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool wantsToAttackMurderer(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool belongsToBanditCamp(const std::shared_ptr<daedalus::INpc>& npc);
    bool isNpcDownInScript(const std::shared_ptr<daedalus::INpc>& npc);
    void runDamageReaction();
    int32_t runEnemyReaction();
    void runPlayerAssessment();
    bool wantsToReactToSneaker(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void assignDementorTalk(const std::shared_ptr<daedalus::INpc>& npc);
    void setCombatAttitude(const std::shared_ptr<daedalus::INpc>& npc, int32_t attitude);
    void sayGuildGreeting(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void sayAmbientGreeting(std::string_view line);
    void runFollowerPlayerAssessment();
    void runGuidePlayerAssessment();
    void runCompanionFightSound(bool follower);
    int32_t diegoRouteBoundary(int32_t tolerance);
    void runPropertyCrime(bool usingMob);
    bool usedMobIsPossession(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool takenItemIsPossession(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other,
                               const std::shared_ptr<daedalus::IItem>& item);
    void runMoveMobReaction();
    void runSurpriseReaction();
    void runMurderReaction();
    void startHumanWarning(const std::shared_ptr<daedalus::INpc>& self, ScriptFn state);
    int32_t botheredByWeapon(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void loadNativeEquipment();
    bool invokeStockItemProgram(uint32_t function);
    int32_t itemRuntimeInt(std::string_view name) const;
    void setItemRuntimeInt(std::string_view name, int32_t value);
    std::string_view itemRuntimeText(std::string_view name) const;
    std::optional<std::string_view> tryItemRuntimeText(std::string_view name) const;
    void setItemRuntimeText(std::string_view name, std::string_view value);
    void applyWispEquipmentEffect(bool equip);
    void createAmmo(const std::shared_ptr<daedalus::INpc>& self);
    void selectWeapon(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool chooseCombatSpell(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool isUndeadNpc(const std::shared_ptr<daedalus::INpc>& npc);
    bool isEvilNpc(const std::shared_ptr<daedalus::INpc>& npc);
    void loadNativeTalkReaction();
    void endProductionDialog();
    bool canPickpocket(int32_t dexterity, int32_t gold);
    void attemptPickpocket();
    void givePickpocketXp();
    void decrementPickpocketVictimCount();
    bool canRunNativeTalkReaction();
    bool invokeNativeTalkPerception(std::string_view name, NpcActivityProbe::Phase& phase);
    bool invokeNativeTalkPerception(const daedalus::DaedalusSymbol& symbol, NpcActivityProbe::Phase& phase) {
      return invokeNativeTalkPerception(symbol.name(), phase);
      }
    void runAssessTalk();
    bool refusesTalk(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void readySpell(const std::shared_ptr<daedalus::INpc>& self, int32_t spell, int32_t mana);
    int32_t runEnterRoomReaction();
    int32_t runExitIfRoomLeft();
    void runPortalCollisionReaction();
    void runClearRoomTalk();
    bool wantsToAttackRoomIntruder(const std::shared_ptr<daedalus::INpc>& self);
    int32_t playerCrime(const std::shared_ptr<daedalus::INpc>& self);
    void memorizePlayerCrime(const std::shared_ptr<daedalus::INpc>& witness, const std::shared_ptr<daedalus::INpc>& offender, int32_t crime);
    int32_t currentAbsolutionLevel(const std::shared_ptr<daedalus::INpc>& self);
    void adjustPetzCrime(const std::shared_ptr<daedalus::INpc>& witness, std::optional<int32_t> newCrime);
    bool belongsToCity(const std::shared_ptr<daedalus::INpc>& npc);
    bool isToughGuy(const std::shared_ptr<daedalus::INpc>& self);
    bool wantsToCallGuards(const std::shared_ptr<daedalus::INpc>& npc);
    void callGuards();
    void startNpcAttack(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other,
                        int32_t reason, int32_t wait);
    void runQuietSoundReaction(Npc& listener);

    void setPerceptionPreset(bool normal);
    void setPerceptionPreset(bool normal,const std::shared_ptr<daedalus::INpc>& self);
    void clearPerceptions(const std::shared_ptr<daedalus::INpc>& self);
    bool isGateGuard(const std::shared_ptr<daedalus::INpc>& self);
    bool isBotheredByPlayerRoomGuild(const std::shared_ptr<daedalus::INpc>& self);
    bool isPlayerFakeBandit(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool isPlayerFakePirate(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    bool hasFakeGuild(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void desynchronizeNpc();
    void sayToNpc(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other,
                  std::string_view line, bool overlay = false);
    void turnToNpc(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void lookAtNpc(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other);
    void stopLookAtNpc(const std::shared_ptr<daedalus::INpc>& self);
    void queueItemUse(const std::shared_ptr<daedalus::INpc>& self, int32_t item);
    void loadNativeDefinitions(const NativeBaseCatalog::Selection& catalog);
    static void addPreparedRoutine(Npc* npc, const RoutineDefinitionRuntime::Routine& routine);
    bool game_initgerman     ();
    bool game_initenglish    ();
    int  hlp_random          (int bound);
    uint32_t rollRandom(uint32_t bound, const Npc* actor, bool script);
    bool hlp_isvalidnpc      (std::shared_ptr<daedalus::INpc> npcRef);
    bool hlp_isitem          (std::shared_ptr<daedalus::IItem> itemRef, int instanceSymbol);
    bool hlp_isvaliditem     (std::shared_ptr<daedalus::IItem> itemRef);
    int  hlp_getinstanceid   (std::shared_ptr<daedalus::DaedalusInstance> instance);
    auto hlp_getnpc          (int instanceSymbol) -> std::shared_ptr<daedalus::INpc>;

    void wld_insertitem      (int itemInstance, std::string_view spawnpoint);
    void wld_insertnpc       (int npcInstance, std::string_view spawnpoint);
    void wld_removenpc       (int npcInstance);
    void wld_settime         (int hour, int minute);
    int  wld_getday          ();
    void wld_playeffect      (std::string_view visual, std::shared_ptr<daedalus::DaedalusInstance> sourceId, std::shared_ptr<daedalus::DaedalusInstance> targetId, int effectLevel, int damage, int damageType, int isProjectile);
    void wld_stopeffect      (std::string_view visual);
    int  wld_getplayerportalguild();
    int  wld_getformerplayerportalguild();
    void wld_setguildattitude (int gil1, int att, int gil2);
    int  wld_getguildattitude (int g1, int g0);
    void wld_exchangeguildattitudes (std::string_view name);
    bool wld_istime           (int hour0, int min0, int hour1, int min1);
    bool wld_isfpavailable    (std::shared_ptr<daedalus::INpc> self, std::string_view name);
    bool wld_isnextfpavailable(std::shared_ptr<daedalus::INpc> self, std::string_view name);
    bool wld_ismobavailable   (std::shared_ptr<daedalus::INpc> self, std::string_view name);
    void wld_setmobroutine    (int h, int m, std::string_view name, int st);
    int  wld_getmobstate      (std::shared_ptr<daedalus::INpc> npc, std::string_view scheme);
    void wld_assignroomtoguild(std::string_view name, int g);
    bool wld_detectnpc        (std::shared_ptr<daedalus::INpc> npcRef, int inst, int state, int guild);
    bool wld_detectnpcex      (std::shared_ptr<daedalus::INpc> npcRef, int inst, int state, int guild, int player);
    bool wld_detectitem       (std::shared_ptr<daedalus::INpc> npcRef, int flags);
    void wld_spawnnpcrange    (std::shared_ptr<daedalus::INpc> npcRef, int clsId, int count, float lifeTime);
    void wld_sendtrigger      (std::string_view triggerTarget);
    void wld_senduntrigger    (std::string_view triggerTarget);
    bool wld_israining        ();

    void mdl_setvisual       (std::shared_ptr<daedalus::INpc> npcRef, std::string_view visual);
    void mdl_setvisualbody   (std::shared_ptr<daedalus::INpc> npcRef, std::string_view body, int bodyTexNr, int bodyTexColor, std::string_view head, int headTexNr, int teethTexNr, int armor);
    void mdl_setmodelfatness (std::shared_ptr<daedalus::INpc> npcRef, float fat);
    void mdl_applyoverlaymds (std::shared_ptr<daedalus::INpc> npcRef, std::string_view overlayname);
    void mdl_applyoverlaymdstimed(std::shared_ptr<daedalus::INpc> npcRef, std::string_view overlayname, int ticks);
    void mdl_removeoverlaymds(std::shared_ptr<daedalus::INpc> npcRef, std::string_view overlayname);
    void mdl_setmodelscale   (std::shared_ptr<daedalus::INpc> npcRef, float x, float y, float z);
    void mdl_startfaceani    (std::shared_ptr<daedalus::INpc> npcRef, std::string_view ani, float intensity, float time);
    void mdl_applyrandomani  (std::shared_ptr<daedalus::INpc> npcRef, std::string_view s1, std::string_view s0);
    void mdl_applyrandomanifreq(std::shared_ptr<daedalus::INpc> npcRef, std::string_view s1, float f0);
    void mdl_applyrandomfaceani(std::shared_ptr<daedalus::INpc> npcRef, std::string_view name, float timeMin, float timeMinVar, float timeMax, float timeMaxVar, float probMin);

    void npc_settofightmode  (std::shared_ptr<daedalus::INpc> npcRef, int weaponSymbol);
    void npc_settofistmode   (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_isinstate       (std::shared_ptr<daedalus::INpc> npcRef, int stateFn);
    bool npc_isinroutine     (std::shared_ptr<daedalus::INpc> npcRef, int stateFn);
    bool npc_wasinstate      (std::shared_ptr<daedalus::INpc> npcRef, int stateFn);
    int  npc_getdisttowp     (std::shared_ptr<daedalus::INpc> npcRef, std::string_view wpname);
    void npc_exchangeroutine (std::shared_ptr<daedalus::INpc> npcRef, std::string_view rname);
    bool npc_isdead          (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_knowsinfo       (std::shared_ptr<daedalus::INpc> npcRef, int infoinstance);
    void npc_settalentskill  (std::shared_ptr<daedalus::INpc> npcRef, int t, int lvl);
    int  npc_gettalentskill  (std::shared_ptr<daedalus::INpc> npcRef, int skillId);
    void npc_settalentvalue  (std::shared_ptr<daedalus::INpc> npcRef, int t, int lvl);
    int  npc_gettalentvalue  (std::shared_ptr<daedalus::INpc> npcRef, int skillId);
    void npc_setrefusetalk   (std::shared_ptr<daedalus::INpc> npcRef, int timeSec);
    bool npc_refusetalk      (std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_hasitems        (std::shared_ptr<daedalus::INpc> npcRef, int itemId);
    bool npc_hasspell        (std::shared_ptr<daedalus::INpc> npcRef, int splId);
    int  npc_getinvitem      (std::shared_ptr<daedalus::INpc> npcRef, int itemId);
    int  npc_getinvitembyslot(std::shared_ptr<daedalus::INpc> npcRef, int cat, int slotnr);
    int  npc_removeinvitem   (std::shared_ptr<daedalus::INpc> npcRef, int itemId);
    int  npc_removeinvitems  (std::shared_ptr<daedalus::INpc> npcRef, int itemId, int amount);
    int  npc_getbodystate    (std::shared_ptr<daedalus::INpc> npcRef);
    std::shared_ptr<daedalus::INpc> npc_getlookattarget (std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_getdisttonpc    (std::shared_ptr<daedalus::INpc> aRef, std::shared_ptr<daedalus::INpc> bRef);
    bool npc_hasequippedarmor(std::shared_ptr<daedalus::INpc> npcRef);
    void npc_setperctime     (std::shared_ptr<daedalus::INpc> npcRef, float sec);
    void npc_percenable      (std::shared_ptr<daedalus::INpc> npcRef, int pr, int fn);
    void npc_percdisable     (std::shared_ptr<daedalus::INpc> npcRef, int pr);
    std::string npc_getnearestwp    (std::shared_ptr<daedalus::INpc> npcRef);
    std::string npc_getnextwp(std::shared_ptr<daedalus::INpc> npcRef);
    void npc_clearaiqueue    (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_isplayer        (std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_getstatetime    (std::shared_ptr<daedalus::INpc> npcRef);
    void npc_setstatetime    (std::shared_ptr<daedalus::INpc> npcRef, int val);
    void npc_changeattribute (std::shared_ptr<daedalus::INpc> npcRef, int atr, int val);
    bool npc_isonfp          (std::shared_ptr<daedalus::INpc> npcRef, std::string_view val);
    int  npc_getheighttonpc  (std::shared_ptr<daedalus::INpc> aRef, std::shared_ptr<daedalus::INpc> bRef);
    std::shared_ptr<daedalus::IItem> npc_getequippedmeleeweapon (std::shared_ptr<daedalus::INpc> npcRef);
    std::shared_ptr<daedalus::IItem> npc_getequippedrangedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    std::shared_ptr<daedalus::IItem> npc_getequippedarmor(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_canseenpc       (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> otherRef);
    bool npc_canseenpcfreelos(std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> otherRef);
    bool npc_canseeitem      (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::IItem> itemRef);
    bool npc_hasequippedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_hasequippedmeleeweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_hasequippedrangedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_getactivespell  (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_getactivespellisscroll(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_isinfightmode   (std::shared_ptr<daedalus::INpc> npcRef, int modeI);
    int  npc_getactivespellcat(std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_setactivespellinfo(std::shared_ptr<daedalus::INpc> npcRef, int v);
    int  npc_getactivespelllevel(std::shared_ptr<daedalus::INpc> npcRef);
    void npc_settarget       (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> otherRef);
    bool npc_gettarget       (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_getnexttarget   (std::shared_ptr<daedalus::INpc> npcRef);
    void npc_sendpassiveperc (std::shared_ptr<daedalus::INpc> npcRef, int id, std::shared_ptr<daedalus::INpc> victimRef, std::shared_ptr<daedalus::INpc> otherRef);
    void npc_sendsingleperc  (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> otherRef, int id);
    bool npc_checkinfo       (std::shared_ptr<daedalus::INpc> npcRef, int imp);
    int  npc_getportalguild  (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_isinplayersroom (std::shared_ptr<daedalus::INpc> npcRef);
    std::shared_ptr<daedalus::IItem> npc_getreadiedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_hasreadiedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_hasreadiedmeleeweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_hasreadiedrangedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_hasrangedweaponwithammo(std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_isdrawingspell  (std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_isdrawingweapon (std::shared_ptr<daedalus::INpc> npcRef);
    void npc_perceiveall     (std::shared_ptr<daedalus::INpc> npcRef);
    void npc_stopani         (std::shared_ptr<daedalus::INpc> npcRef, std::string_view name);
    int  npc_settrueguild    (std::shared_ptr<daedalus::INpc> npcRef, int gil);
    int  npc_gettrueguild    (std::shared_ptr<daedalus::INpc> npcRef);
    void npc_clearinventory  (std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_getattitude     (std::shared_ptr<daedalus::INpc> aRef, std::shared_ptr<daedalus::INpc> bRef);
    int  npc_getpermattitude (std::shared_ptr<daedalus::INpc> aRef, std::shared_ptr<daedalus::INpc> bRef);
    void npc_setattitude     (std::shared_ptr<daedalus::INpc> npcRef, int att);
    void npc_settempattitude (std::shared_ptr<daedalus::INpc> npcRef, int att);
    bool npc_hasbodyflag     (std::shared_ptr<daedalus::INpc> npcRef, int bodyflag);
    int  npc_getlasthitspellid(std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_getlasthitspellcat(std::shared_ptr<daedalus::INpc> npcRef);
    void npc_playani         (std::shared_ptr<daedalus::INpc> npcRef, std::string_view name);
    bool npc_isdetectedmobownedbynpc(std::shared_ptr<daedalus::INpc> usrRef, std::shared_ptr<daedalus::INpc> npcRef);
    std::string npc_getdetectedmob  (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_ownedbynpc      (std::shared_ptr<daedalus::IItem> itmRef, std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_canseesource    (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_isincutscene    (std::shared_ptr<daedalus::INpc> npcRef);
    int  npc_getdisttoitem   (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::IItem> itmRef);
    int  npc_getheighttoitem (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::IItem> itmRef);
    int  npc_getdisttoplayer (std::shared_ptr<daedalus::INpc> npcRef);
    bool npc_isdetectedmobownedbyguild(std::shared_ptr<daedalus::INpc> npcRef, int guild);

    void ai_output           (std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> targetRef, std::string_view outputname);
    void ai_stopprocessinfos (std::shared_ptr<daedalus::INpc> selfRef);
    void ai_processinfos     (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_standup          (std::shared_ptr<daedalus::INpc> selfRef);
    void ai_standupquick     (std::shared_ptr<daedalus::INpc> selfRef);
    void ai_continueroutine  (std::shared_ptr<daedalus::INpc> selfRef);
    void ai_stoplookat       (std::shared_ptr<daedalus::INpc> selfRef);
    void ai_lookat           (std::shared_ptr<daedalus::INpc> selfRef, std::string_view waypoint);
    void ai_lookatnpc        (std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> npcRef);
    void ai_removeweapon     (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_unreadyspell     (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_turnaway         (std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> npcRef);
    void ai_turntonpc        (std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> npcRef);
    void ai_whirlaround      (std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> npcRef);
    void ai_outputsvm        (std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> targetRef, std::string_view name);
    void ai_outputsvm_overlay(std::shared_ptr<daedalus::INpc> selfRef, std::shared_ptr<daedalus::INpc> targetRef, std::string_view name);
    void ai_startstate       (std::shared_ptr<daedalus::INpc> selfRef, int func, int state, std::string_view wp);
    void ai_playani          (std::shared_ptr<daedalus::INpc> npcRef, std::string_view name);
    void ai_stopfx           (std::shared_ptr<daedalus::INpc> npcRef, std::string_view name);
    void ai_setwalkmode      (std::shared_ptr<daedalus::INpc> npcRef, int modeBits);
    void ai_wait             (std::shared_ptr<daedalus::INpc> npcRef, float ms);
    void ai_waitms           (std::shared_ptr<daedalus::INpc> npcRef, int ms);
    void ai_aligntowp        (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_gotowp           (std::shared_ptr<daedalus::INpc> npcRef, std::string_view waypoint);
    void ai_gotofp           (std::shared_ptr<daedalus::INpc> npcRef, std::string_view waypoint);
    void ai_playanibs        (std::shared_ptr<daedalus::INpc> npcRef, std::string_view ani, int bs);
    void ai_equiparmor       (std::shared_ptr<daedalus::INpc> npcRef, int id);
    void ai_equipbestarmor   (std::shared_ptr<daedalus::INpc> npcRef);
    int  ai_equipbestmeleeweapon (std::shared_ptr<daedalus::INpc> npcRef);
    int  ai_equipbestrangedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    bool ai_usemob           (std::shared_ptr<daedalus::INpc> npcRef, std::string_view tg, int state);
    void ai_teleport         (std::shared_ptr<daedalus::INpc> npcRef, std::string_view tg);
    void ai_stoppointat      (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_drawweapon       (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_readymeleeweapon (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_readyrangedweapon(std::shared_ptr<daedalus::INpc> npcRef);
    void ai_readyspell       (std::shared_ptr<daedalus::INpc> npcRef, int spell, int mana);
    void ai_attack            (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_flee             (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_dodge            (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_unequipweapons   (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_unequiparmor     (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_gotonpc          (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> toRef);
    void ai_gotonextfp       (std::shared_ptr<daedalus::INpc> npcRef, std::string_view to);
    void ai_aligntofp        (std::shared_ptr<daedalus::INpc> npcRef);
    void ai_useitem          (std::shared_ptr<daedalus::INpc> npcRef, int item);
    void ai_useitemtostate   (std::shared_ptr<daedalus::INpc> npcRef, int item, int state);
    void ai_setnpcstostate   (std::shared_ptr<daedalus::INpc> npcRef, int state, int radius);
    void ai_finishingmove    (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> othRef);
    void ai_takeitem         (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::IItem> itmRef);
    void ai_gotoitem         (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::IItem> itmRef);
    void ai_pointat          (std::shared_ptr<daedalus::INpc> npcRef, std::string_view waypoint);
    void ai_pointatnpc       (std::shared_ptr<daedalus::INpc> npcRef, std::shared_ptr<daedalus::INpc> otherRef);
    int  ai_printscreen      (std::string_view msg, int posx, int posy, std::string_view font, int timesec);
    void printScreenFor(Npc* npc, std::string_view msg, int posx, int posy, std::string_view font, int timesec);

    int  mob_hasitems        (std::string_view tag, int item);

    void ta_min              (std::shared_ptr<daedalus::INpc> npcRef, int start_h, int start_m, int stop_h, int stop_m, int action, std::string_view waypoint);

    void equipitem           (std::shared_ptr<daedalus::INpc> npcRef, int cls);
    void createinvitem       (std::shared_ptr<daedalus::INpc> npcRef, int itemInstance);
    void createinvitems      (std::shared_ptr<daedalus::INpc> npcRef, int itemInstance, int amount);

    void perc_setrange       (int perc, int dist);

    void info_addchoice      (int infoInstance, std::string_view text, int func);
    void info_clearchoices   (int infoInstance);
    bool infomanager_hasfinished();

    void snd_play            (std::string_view fileS);
    void snd_play3d          (std::shared_ptr<daedalus::INpc> npcRef, std::string_view fileS);

    void exitsession         ();

    void sort(std::vector<DlgChoice>& dlg);
    // Run a dialog condition, answer or choice through the native story executor.
    int32_t dialogFunction(uint32_t function);
    const daedalus::IInfo* storyDialog(std::string_view name) const;

    void initBennetOre();
    void bindPreparedInventory();
    bool bindPreparedItem(const std::shared_ptr<daedalus::IItem>& item, uint32_t instance);
    const BennetOreDialog* bennetOreDialog(const daedalus::IInfo& info) const;
    bool bennetOffer(const BennetOreDialog& dialog, Npc& player, Npc& npc);
    bool bennetExecute(const BennetOreDialog& dialog, Npc& player, Npc& npc);

    ScriptVars::Object* ownedInstance(uint32_t id);
    ScriptVars::Object* storyOwnedInstance(std::string_view name);
    ScriptVars::Object& storyActorSlot(std::string_view name);
    ScriptVars::Value stateValue(const ScriptVars::Slot& slot);
    ScriptVars::Reference stateReference(const ScriptVars::Object& object);

    void onWldInstanceRemoved(const daedalus::DaedalusInstance* obj);
    void makeCurrent(Item* w);
    std::string_view activeLocaleCode() const noexcept;
    std::string_view resolvePatchedStringText(const modkit::StringEntryDef& entry) const noexcept;
    std::optional<std::string_view> patchedUiStringText(std::string_view name) const;
    int32_t stockSpellManaCost(int32_t spellId, std::string_view fallbackCostSymbol) const;
    struct ScriptSymbolBridge final : modkit::IScriptSymbolBridge {
      explicit ScriptSymbolBridge(GameScript& owner) : owner(owner) {}
      std::optional<int32_t>     getInt(std::string_view symbol) const override;
      bool                       setInt(std::string_view symbol, int32_t value) override;
      std::optional<std::string> getText(std::string_view symbol) const override;
      GameScript& owner;
      };
    modkit::RpgEffectEnv makeEffectEnv(bool withDocumentSink = true);
    struct ActorScope final {
      ActorScope(ScriptVars::Object& slot, const std::shared_ptr<daedalus::INpc>& actor)
        : slot(slot), previous(std::exchange(slot, actor)) {}
      ActorScope(ScriptVars::Object& slot, Npc* actor);
      ActorScope(const ActorScope&) = delete;
      ~ActorScope() { slot = std::move(previous); }
      ScriptVars::Object& slot;
      ScriptVars::Object previous;
      };
    const modkit::ItemArchetype* resolveItemArchetype(uint32_t runtimeId);
    const modkit::ItemArchetype* fallbackStockItemArchetype(uint32_t runtimeId);
    const modkit::SpellDef*      fallbackStockSpellDef(int32_t spellId);
    const modkit::ContentRegistry* activeSpellRegistry() const;
    std::optional<uint32_t>      uniqueStockItemByUseFn(uint32_t fnId) const;
    bool                         executeItemUseEffects(Npc& npc, Item& it, const modkit::ItemArchetype& arch);
    void                         applyArmorSetParity(const modkit::ItemArchetype& arch, modkit::ItemArchetype& effective, bool equip) const;
    bool                         applyTalentEquipParity(Npc& npc, modkit::ItemArchetype& effective, bool equip);
    int32_t                      evaluateG2SpellMana(Npc& npc, Npc* target, int32_t manaInvested, bool release);
    void                         executeG2SpellCast(Npc& npc, Npc* target, Item& item);
    CollideMask                  checkG2SpellCollide(Npc& npc, Npc* shooter, int32_t spellId);
    ScriptSymbolBridge                                          symbolBridge{*this};
    modkit::ItemEffectRuntime                                   itemEffectRuntime;
    mutable modkit::SpellRuntime                                spellRuntime;
    mutable std::unordered_map<uint32_t, modkit::ItemArchetype> fallbackItemArchetypes;
    mutable std::unordered_map<int32_t, modkit::SpellDef>       fallbackSpellDefs;
    mutable std::unordered_map<int32_t, SpellRecord>            patchedSpellRecords;
    std::pair<const Npc*, uint32_t>                             handledUseInvoke{nullptr, 0};
    std::unordered_set<const Npc*>                              manaPaidInEvalForNpc;
    bool isNpcDisabledRuntime(uint32_t id) const;
    bool applyPatchedTradesForTrader(const std::shared_ptr<daedalus::INpc>& actor, std::string_view functionName);
    bool applyPatchedTrade(const std::shared_ptr<daedalus::INpc>& actor, const modkit::TradeDef& tradeDef);
    bool applyModAddedTrades(const std::shared_ptr<daedalus::INpc>& actor);
    void spawnModAddedPlacements(std::string_view startupKey);
    bool shouldSpawnStockPlacement(std::string_view canonicalPlacementId,
                                   std::string_view currentWorldTag,
                                   const NativeWorldPlacement::Spawn& fallbackRow,
                                   NativeWorldPlacement::Spawn& outRow,
                                   std::optional<Tempest::Vec3>& outPos,
                                   std::optional<float>& outYaw);

    GameSession&                                                owner;
    std::unordered_set<uint32_t>                                patchedItemRuntimeIds;
    std::unordered_map<uint32_t, ItemRecord>                    baselineStockItems;
    std::unordered_map<uint32_t, RoutineDefinitionRuntime::Routine> baselineStockRoutines;
    std::unordered_map<std::string, ActivityDefinitions::MobActivity> baselineStockMobActivities;
    std::unordered_map<std::string, ActivityDefinitions::PointActivity> baselineStockPointActivities;
    std::unordered_map<uint32_t, ActivityDefinitionRuntime::Phase> baselineStockActivityPhases;
    std::unordered_map<std::string, SpellRecord>                baselineStockSpells;
    std::unordered_map<int32_t, int32_t>                        patchedSpellManaByRuntimeId;
    std::unordered_set<int32_t>                                 disabledSpellRuntimeIds;
    std::unordered_set<uint32_t>                                disabledItemRuntimeIds;
    std::unordered_set<uint32_t>                                disabledNpcRuntimeIds;
    std::unordered_map<uint32_t, std::vector<std::pair<std::string, std::string>>> patchedNpcFields;
    std::unordered_set<uint32_t>                                disabledDialogInfoIds;
    std::unordered_map<std::string, std::string>                patchedOuKeys;
    std::unordered_set<std::string>                             removedOuKeys;
    std::unordered_map<std::string, std::string>                patchedUiStringKeys;
    std::unordered_set<std::string>                             removedUiStringKeys;
    std::unordered_map<std::string, std::string>                patchedTradeFns;
    std::unordered_set<std::string>                             relocatedTradeIds;
    std::pair<const daedalus::INpc*, std::string>               lastAppliedPatchedTrade;
    bool                                                        hasModAddedTrades = false;
    std::unordered_set<const DeathTrophyDefinitions::Trophy*>   suppressedStockTrophies;
    std::vector<std::string>                                    patchedTrophyIds;
    bool                                                        hasModAddedTrophies = false;
    std::unordered_set<std::string>                             patchedPlacementIds;
    std::unordered_set<std::string>                             patchedPlacementYawIds;
    std::unordered_set<std::string>                             relocatedPlacementIds;
    std::unordered_set<std::string>                             spawnedStockPlacementIds;
    std::unordered_set<std::string>                             removedPlacementIds;
    bool                                                        hasModAddedPlacements = false;
    struct StartupPlacementOverride {
      uint64_t                     entityRaw = 0;
      std::optional<Tempest::Vec3> pos;
      std::optional<float>         yaw;
      };
    std::vector<StartupPlacementOverride>                       startupPlacementOverrides;
    ItemDefinitionRuntime::Definitions                          itemDefinitions;
    RoutineDefinitionRuntime::Definitions                       routineDefinitions;
    NpcDefinitionRuntime::Definitions                           npcDefinitions;
    NativeWorldPlacement::Definitions                           nativeWorldPlacement;
    ActivityDefinitionRuntime::Definitions                      activityDefinitions;
    bool                                                        activityEvents = ActivityDefinitionRuntime::events();
    QuietSoundReaction                                          quietSound;
    bool                                                        nativeRoutineProgram = false;
    ScriptFn                                                    drawWeaponCallback;
    ScriptFn                                                    threatCallback;
    ScriptFn                                                    warnCallback;
    ScriptFn                                                    fightSoundCallback;
    ScriptFn                                                    fightDefeatCallback;
    ScriptFn                                                    cheerFightCallback;
    ScriptFn                                                    damageCallback;
    ScriptFn                                                    enemyCallback;
    ScriptFn                                                    playerCallback;
    ScriptFn                                                    followPlayerCallback, guidePlayerCallback;
    ScriptFn                                                    followFightSoundCallback, guideFightSoundCallback;
    ScriptFn                                                    theftCallback;
    ScriptFn                                                    useMobCallback;
    ScriptFn                                                    moveMobCallback;
    ScriptFn                                                    surpriseCallback;
    ScriptFn                                                    murderCallback;
    ScriptFn                                                    stopShortZapCallback;
    ScriptFn                                                    restartTentacleCallback;
    std::unordered_map<uint32_t,NativeRoutinePhase>              nativeRoutinePhases;
    // The stock VM aliases this storage and is destroyed before it.
    int32_t                                                     storyChapter = 0, currentStoryWorld = 0;
    std::array<int32_t,5>                                       crimeAbsolutionLevels{};
    std::array<int32_t,19>                                      petzCrimeCounters{};
    struct DeathProgress {
      int32_t canyonRazors=0, madKills=0, festerBugs=0, jackCrocodiles=0, minecrawlers=0, bloodwynSpawned=0;
      int32_t ravenDead=0, dragonsKilled=0, allDragonsDead=0, undeadDragonDead=0, biffSurvived=0;
      std::array<int32_t,4> dragonDeaths{};
      } deathProgress;
    struct GhostProgress {
      int32_t knowsTempleEntrance=0, summonedAncientGhost=0, removedQuarhodron=0;
      int32_t stoneGuardianTrigger=0, tookRhademesTrap=0, talkedToRhademesAfter=0, removedRhademes=0;
      int32_t attackWarn=0;
      } ghostProgress;
    std::optional<DeathTrophyDefinitions::Catalog>                 nativeDeathTrophies;
    std::unordered_map<uint32_t,int32_t>                          deathTrophySpecies;
    InventoryTransfer::Variables                                inventoryTransferVariables;
    InventoryTransfer::Text                                     inventoryTransferText;
    std::string_view                                            inventoryTransferFont;
    const ItemRecord* itemRecordForQuery(size_t instance) const;
    ItemRecord                                                  brokenEyePrepared;
    int32_t                                                     bennetOreMission = 0, bennetOreTeaching = 0;
    struct PointGestureRolls {
      int32_t guard = 0, crossedArms = 0, waypoint = 0, portal = 0, earthquake = 0;
      } pointGestureRolls;
    ScriptVars::State                                           runtimeState;
    OwnSymbols                                                  own{runtimeState};
    std::unique_ptr<StockPrograms>                                stockPrograms;
    storygraph::NativeExternals                                  nativeExternals;
    std::unique_ptr<BennetOre>                                    bennetOre;
    std::function<void(bool)>                                    bennetLookupScope;
    std::function<void(Npc&,Npc&)>                               bennetTransferObserver;
    StartupFloor                                                floorDefer{*this};
    int32_t                                                     vmLang = -1;
    std::mt19937                                                randGen;
    std::unordered_map<const Npc*,std::mt19937>                 isolatedRandom;
    NpcProcessPolicy                                            aiProcessPolicy = NpcProcessPolicy::AiNormal;

    std::unique_ptr<SpellDefinitions>                           spells;
    std::unique_ptr<SvmDefinitions>                             svm;
    uint64_t                                                    svmBarrier=0;

    std::set<std::pair<size_t,size_t>>                          dlgKnownInfos;
    std::vector<std::shared_ptr<daedalus::IInfo>>                 dialogsInfo;
    std::vector<std::shared_ptr<asset::CutsceneBlock>>           dialogs;
    std::unordered_map<std::string,const asset::CutsceneBlock*>  dialogNames;
    std::unordered_map<size_t,AiState>                          aiStates;
    std::unique_ptr<AiOuputPipe>                                aiDefaultPipe;

    QuestLog                                                    quests;
    uint32_t                                                    goldInstance = 0;
    uint32_t                                                    lockPickInstance = 0;
    float                                                       tradeValMult = 0.3f;
    float                                                       tradeBuyMult = 1.0f;
    bool                                                        guildsPatched = false;
    modkit::RulesDef                                            g2DefaultRules{};
    modkit::RpgGuildTable                                       rpgGuildTable;
    modkit::RpgRoutineRuntime                                   modRoutineRuntime;
    std::unordered_set<uint32_t>                                patchedActivityLoopIds;
    std::unordered_set<uint32_t>                                patchedMonsterWindowLoopIds;
    GuildRecord                                                 baselineGuildVal{};
    std::function<modkit::CombatFormulaResult(const modkit::CombatFormulaInput&)> combatFormulaFn;
    std::function<modkit::LevelUpHookResult(const modkit::LevelUpHookInput&)>     levelUpFn;
    modkit::RpgRoutineRuntime::LifecycleHookFn                  routineEnterFn;
    modkit::RpgRoutineRuntime::LifecycleHookFn                  routineExitFn;
    std::vector<std::string>                                    spellFxInstanceNames;
    std::vector<std::string>                                    spellFxAniLetters;
    std::string                                                 goldTxt;
    float                                                       viewTimePerChar = 0.5;
    float                                                       rangedChanceMin = 1500;
    float                                                       rangedChanceMax = 4500;
    mutable std::unordered_map<std::string,uint32_t>            msgTimings;
    std::string                                                 mobSitSchemes;
    std::string                                                 mobLieSchemes;
    std::string                                                 mobClimbSchemes;
    std::string                                                 mobNotInterruptableSchemes;
    size_t                                                      gilTblSize=0;
    size_t                                                      gilCount=0;
    std::vector<int32_t>                                        gilAttitudes;
    int                                                         aiOutOrderId=0;

    PerDist                                                     perceptionRanges;

    size_t                                                      ZS_Dead=0;
    size_t                                                      ZS_Unconscious=0;
    size_t                                                      ZS_Talk=0;
    size_t                                                      ZS_Attack=0;
    size_t                                                      ZS_MM_Attack=0;

    FocusRecord                                                 cFocusNorm,cFocusMelee,cFocusRange,cFocusMage;
    std::shared_ptr<GuildRecord>                                 cGuildVal;

  friend struct ScopeCtx;
  friend class BodyController;
  };
