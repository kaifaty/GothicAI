#pragma once

#include "asset/activitydefinitions.h"
#include "engineconstants.h"
#include "game/aistate.h"
#include "game/gametime.h"
#include "modkit/contentregistry.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "game/scripttypes.h"
#include "world/activityevents.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Item;
class Npc;
class World;

namespace modkit {

// Pure `rpg`-layer table-driven routine, state, and activity runtime (Phase M5c).
// Zero `gothic`/`daedalus`/`import` dependencies; keeps 1M NPC / Society hot paths in native C++
// while allowing mods to patch stock routines/activities, add new declarative states/routines,
// and attach optional discrete `routine.enter` / `routine.exit` Luau lifecycle hooks.
class RpgRoutineRuntime final {
  public:
    static constexpr uint32_t ModStateIdBase   = 0x40000000u; // stride 3: Init, Loop, End
    static constexpr uint32_t ModRoutineIdBase = 0x50000000u; // stride 1: RTN_*

    static constexpr const char* monsterScheduler = "ZS_MM_ALLSCHEDULER";
    struct MonsterRoutineWindow final {
      const char* state;
      const char* start;
      const char* end;
      size_t      stockStart;
      size_t      stockEnd;
      };
    static constexpr MonsterRoutineWindow monsterRoutineWindows[] = {
      {"ZS_MM_RTN_SLEEP",     "AIV_MM_SLEEPSTART",     "AIV_MM_SLEEPEND",     30, 31},
      {"ZS_MM_RTN_REST",      "AIV_MM_RESTSTART",      "AIV_MM_RESTEND",      32, 33},
      {"ZS_MM_RTN_ROAM",      "AIV_MM_ROAMSTART",      "AIV_MM_ROAMEND",      34, 35},
      {"ZS_MM_RTN_EATGROUND", "AIV_MM_EATGROUNDSTART", "AIV_MM_EATGROUNDEND", 36, 37},
      {"ZS_MM_RTN_WUSEL",     "AIV_MM_WUSELSTART",     "AIV_MM_WUSELEND",     38, 39},
      {"ZS_MM_RTN_ORCSIT",    "AIV_MM_ORCSITSTART",    "AIV_MM_ORCSITEND",    40, 41},
      };

    enum class WakeKind : uint8_t {
      None,
      Timer,
      Sleep,
      Smalltalk,
      Herald,
      Concert,
      };

    struct StockStateIds final {
      uint32_t init = 0;
      uint32_t loop = 0;
      uint32_t end  = 0;
      };

    struct StateEntry final {
      std::string canonicalId;
      std::string upperName;
      AiState     aiState;
      ActivityDef def;
      bool        isStock = false;
      WakeKind    wakeKind = WakeKind::None;
      int32_t     minStateTime = 0;
      int32_t     windowStartAivar = -1;
      int32_t     windowEndAivar   = -1;
      int32_t     requiredItemRuntimeId = 0;
      };

    struct RoutineRowCompiled final {
      gtime       start;
      gtime       end;
      ScriptFn    stateInit;
      std::string waypoint;
      };

    struct RoutineEntry final {
      std::string                     canonicalId;
      std::string                     upperName;
      std::string                     npcId;
      ScriptFn                        routineId;
      std::vector<RoutineRowCompiled> rows;
      };

    using StockStateResolverFn   = std::function<std::optional<StockStateIds>(std::string_view upperName)>;
    using StockRoutineResolverFn = std::function<std::optional<uint32_t>(std::string_view upperName)>;
    using PerceptionHelperFn     = std::function<void(std::string_view preset)>;
    using PerceptionHelperNpcFn  = std::function<void(World&, Npc&, std::string_view preset)>;
    using ItemCreatorFn          = std::function<void(int32_t itemId)>;
    using ItemCreatorNpcFn       = std::function<void(Npc&, int32_t itemId)>;
    using CombatFsmDispatchCtxFn = std::function<bool(World&, Npc&, Npc* other, Npc* victim, std::string_view, int&)>;
    using LifecycleHookFn      = std::function<RoutineLifecycleHookResult(const RoutineLifecycleHookInput&)>;
    using RngFn                = std::function<uint32_t(uint32_t max, const Npc* actor)>;
    using WakeQueryFn          = std::function<bool(const Npc&, WakeKind, int32_t minStateTime)>;
    using RuleIntFn            = std::function<int32_t(std::string_view name)>;
    using SetRuleIntFn         = std::function<void(std::string_view name, int32_t value)>;
    using SetRuleFloatFn       = std::function<void(std::string_view name, float value)>;
    using FindItemFn           = std::function<std::optional<size_t>(std::string_view symbol)>;
    using StoreItemFn          = std::function<void(Item*)>;
    using SaySvmFn             = std::function<void(Npc& speaker, Npc* listener, std::string_view line)>;
    using EnablePercFn         = std::function<void(Npc&, PercType, std::string_view callback)>;
    using ApplyOverlayFn       = std::function<void(Npc&, std::string_view mds)>;
    using ResetRoutineFn       = std::function<void(Npc&)>;
    using PortalEarthquakeFn   = std::function<void(Npc&)>;
    using GuideAssessFn        = std::function<void()>;
    using InsertItemFn         = std::function<void(int32_t itemId, std::string_view point)>;
    using MonsterPerceptionsFn = std::function<void(Npc&)>;
    using MonsterBeginFn       = std::function<void(Npc&, bool desync, WalkBit mode)>;
    using MonsterEndFn         = std::function<bool(Npc&, std::string_view stateName)>;
    using IsInPlayersRoomFn    = std::function<bool(Npc&)>;

    struct RunCallbacks final {
      PerceptionHelperFn     perceptionHelper;
      PerceptionHelperNpcFn  perceptionHelperNpc;
      ItemCreatorFn          createItem;
      ItemCreatorNpcFn       createItemNpc;
      LifecycleHookFn        onEnter;
      LifecycleHookFn        onExit;
      Npc*                   otherActor = nullptr;
      Npc*                   heroActor  = nullptr;
      RngFn                  randFn;
      RuleIntFn              getRuleInt;
      SetRuleIntFn           setRuleInt;
      SetRuleFloatFn         setRuleFloat;
      FindItemFn             findItemId;
      StoreItemFn            storeItem;
      SaySvmFn               saySvm;
      EnablePercFn           enablePerc;
      ApplyOverlayFn         applyOverlay;
      ResetRoutineFn         resetRoutineNpc;
      PortalEarthquakeFn     portalEarthquake;
      GuideAssessFn          guidePlayerAssessment;
      InsertItemFn           insertItem;
      MonsterPerceptionsFn   enableMonsterPerceptions;
      MonsterBeginFn         beginMonsterRoutine;
      MonsterEndFn           endMonsterRoutine;
      IsInPlayersRoomFn      isInPlayersRoom;
      std::function<bool(World&, Npc&, std::string_view, int&)>  combatFsmDispatch;
      CombatFsmDispatchCtxFn                                     combatFsmDispatchWithCtx;
      int32_t                                                    currentWorldIndex = 0;
      };

    struct CallContext final {
      Npc*        otherActor     = nullptr;
      Npc*        victimActor    = nullptr;
      Npc*        heroActor      = nullptr;
      const void* endMonsterUser = nullptr;
      bool      (*endMonsterRoutine)(const void* user, World& world, Npc& npc, std::string_view stateName) = nullptr;
      };

    struct GestureCallbacks final {
      std::function<void(Npc&, std::string_view rollVar, int32_t roll)>               onMobRoll;
      std::function<void(Npc&, ActivityDefinitions::PointActivity::Form, int32_t)>    onPointRoll;
      std::function<void(Npc&, const ActivityDefinitions::PointActivity::PortalEvent&, int32_t)> onPortal;
      };

    RpgRoutineRuntime() = default;

    void clear();

    // Rebuilds all state, activity, routine, wake, and scheme tables from ContentRegistry.
    // When `stockResolver` is provided (Gothic II mode), stock states keep their stock ScriptFn IDs
    // and only mod-added states allocate new deterministic IDs >= ModStateIdBase.
    void rebuild(const ContentRegistry* registry,
                 const StockStateResolverFn& stockResolver = {},
                 bool standaloneMode = true,
                 const StockRoutineResolverFn& stockRoutineResolver = {});
    uint32_t revision() const noexcept { return rebuildRevision; }

    static WakeKind parseWakeKind(std::string_view s) noexcept;
    static std::optional<ActivityDefinitions::PointActivity::Form> parsePointForm(std::string_view s) noexcept;

    // Converts a declarative ActivityDef into platform ActivityDefinitions structs (lossless).
    static ActivityDefinitions::MobActivity   toMobActivity(const ActivityDef& def, const ContentRegistry* reg);
    static ActivityDefinitions::PointActivity toPointActivity(const ActivityDef& def);

    // State & routine lookups (O(1) hash map lookups on hot paths).
    bool            hasState(ScriptFn id) const noexcept;
    bool            hasPhase(ScriptFn fn) const noexcept;
    bool            hasRoutine(ScriptFn id) const noexcept;
    const AiState*  findAiState(ScriptFn id) const noexcept;
    ScriptFn        findStateInit(std::string_view nameOrCanonicalId) const;
    ScriptFn        findPhaseFunction(std::string_view nameOrCanonicalId) const;
    ScriptFn        findRoutineId(std::string_view nameOrCanonicalId) const;
    const StateEntry* findStateByPhase(ScriptFn fn) const noexcept;
    std::string_view  canonicalStateIdForInit(ScriptFn init) const noexcept;

    // Hot-path 1M NPC / Society / ActivityEvents queries.
    const ActivityEvents::Record* eventActivity(ScriptFn init) const noexcept;
    std::vector<std::string_view> eventActivityNames() const;
    bool                          hasWakeOverride(ScriptFn loop) const noexcept;
    bool                          routineTimerDue(const Npc& npc, ScriptFn loop,
                                                  const WakeQueryFn& wakeQuery = {}) const;
    bool                                       hasMonsterWindowOverride(ScriptFn loop) const noexcept;
    std::optional<std::pair<int32_t, int32_t>> monsterWindowAivars(ScriptFn loop) const noexcept;
    std::optional<gtime>                       monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const;
    BodyState                     schemeToBodystate(std::string_view scheme) const noexcept;

    // Every known state by its init function: visit(ScriptFn init, std::string_view upperName).
    template<class F>
    void forEachState(F&& visit) const {
      for(const auto& [init, state] : aiStateByInit)
        visit(ScriptFn(init), std::string_view(state->mname));
      }

    // Executes a compiled routine schedule (populates Npc::addRoutine rows).
    bool applyRoutineToNpc(World& world, Npc& npc, ScriptFn routineId) const;
    // Applies either matching ContentRegistry routines for npcCanonicalId or inline NpcRoutineStep rows.
    bool applyNpcInitialRoutine(World& world, Npc& npc, std::string_view npcCanonicalId,
                                const std::vector<NpcRoutineStep>& inlineSteps) const;

    // Executes a state phase (Init / Loop / End) in pure C++ with optional discrete enter/exit hooks.
    bool tryRunPhase(World& world, Npc& npc, ScriptFn fn, const RunCallbacks& cb,
                     const CallContext& ctx, int& result) const;
    int  runPhase(World& world, Npc& npc, ScriptFn fn, const RunCallbacks& cb,
                  const CallContext& ctx) const;
    int  runPhase(World& world, Npc& npc, ScriptFn fn, const RunCallbacks& cb) const;
    // Executes a timed activity gesture for event-driven mob or point activities.
    void runActivityGesture(Npc& npc, const ActivityEvents::Record& activity,
                            const RngFn& randFn, const GestureCallbacks& cb = {}) const;

    // Table-driven native C++ routine state executors (0 Luau/tick; shared by ModGameRules & GameScript).
    static bool runItemBehavior(World& world, Npc& npc, std::string_view phaseName, int& result,
                                const RunCallbacks& cb, const CallContext& ctx);
    static bool runItemBehavior(World& world, Npc& npc, std::string_view phaseName, int& result, const RunCallbacks& cb);
    static bool runPointBehavior(World& world, Npc& npc, std::string_view phaseName, int& result,
                                 const RunCallbacks& cb, const CallContext& ctx, bool imported = false);
    static bool runPointBehavior(World& world, Npc& npc, std::string_view phaseName, int& result,
                                 const RunCallbacks& cb, bool imported = false);
    static bool runMovementBehavior(World& world, Npc& npc, std::string_view phaseName, int& result,
                                    const RunCallbacks& cb, const CallContext& ctx);
    static bool runMovementBehavior(World& world, Npc& npc, std::string_view phaseName, int& result, const RunCallbacks& cb);
    static bool runRoamBehavior(World& world, Npc& npc, std::string_view phaseName, int& result,
                                const RunCallbacks& cb, const CallContext& ctx);
    static bool runRoamBehavior(World& world, Npc& npc, std::string_view phaseName, int& result, const RunCallbacks& cb);
    static bool runSocialBehavior(World& world, Npc& npc, std::string_view phaseName, int& result,
                                  const RunCallbacks& cb, const CallContext& ctx);
    static bool runSocialBehavior(World& world, Npc& npc, std::string_view phaseName, int& result, const RunCallbacks& cb);

  private:
    struct PhaseSlot final {
      const StateEntry*          state = nullptr; // stable pointer into statesByKey
      std::string                phaseName;       // precomputed "ZS_...", "ZS_..._LOOP", "ZS_..._END"
      ActivityDefinitions::Phase phase = ActivityDefinitions::Phase::Init;
      ActivityEvents::Record     record{};
      bool                       eventEligible = false;
      };

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
      };

    template<class V>
    using StringMap = std::unordered_map<std::string, V, TransparentStringHash, std::equal_to<>>;

    static std::string toUpperAscii(std::string_view s);
    static std::string toLowerAscii(std::string_view s);
    static std::string upperSuffix(std::string_view canonicalOrSymbol);

    ScriptFn findStateInitWithUpper(std::string_view nameOrCanonicalId, std::string_view upper) const;
    ScriptFn findRoutineIdWithUpper(std::string_view nameOrCanonicalId, std::string_view upper) const;

    void registerCompiledState(StateEntry entry, const ContentRegistry* reg);
    void initDefaultSchemeBodystates();

    bool standalone = true;
    StringMap<StateEntry>                                               statesByKey;       // canonicalId -> StateEntry
    StringMap<std::string>                                              upperToKey;        // "ZS_..." -> canonicalId
    StringMap<ActivityDefinitions::MobActivity>                         mobActivities;     // canonicalId -> MobActivity
    StringMap<ActivityDefinitions::PointActivity>                       pointActivities;   // canonicalId -> PointActivity
    std::unordered_map<uint32_t, PhaseSlot>                             phasesByFn;        // ScriptFn.ptr -> PhaseSlot
    std::unordered_map<uint32_t, const AiState*>                        aiStateByInit;     // Init ptr -> AiState*
    std::unordered_map<uint32_t, const StateEntry*>                     wakeOverrideByLoop;// Loop ptr -> StateEntry*
    std::unordered_map<uint32_t, const StateEntry*>                     windowByLoop;      // Loop ptr -> StateEntry*
    std::vector<const StateEntry*>                                      monsterWindowStates;

    std::unordered_map<uint32_t, RoutineEntry>                          routinesById;      // Routine ScriptFn.ptr -> RoutineEntry
    StringMap<uint32_t>                                                 routineKeyToId;    // canonical or UPPER -> Routine ScriptFn.ptr
    StringMap<uint32_t>                                                 npcToRoutineId;    // npc canonicalId -> Routine ScriptFn.ptr

    StringMap<BodyState>                                                schemeBodystates;  // UPPER scheme -> BodyState

    uint32_t monsterSchedulerInitPtr  = 0;
    uint32_t monsterRestInitPtr       = 0;
    uint32_t rebuildRevision          = 0;

    // Retains previous rebuild storage so live Npc::activityEvents.activity and Npc::aiState.hint
    // references remain valid across hot `mod reload --data` until session teardown.
    struct RetiredStorage final {
      StringMap<StateEntry>                         statesByKey;
      StringMap<ActivityDefinitions::MobActivity>   mobActivities;
      StringMap<ActivityDefinitions::PointActivity> pointActivities;
      std::unordered_map<uint32_t, PhaseSlot>       phasesByFn;
      };
    std::vector<std::unique_ptr<RetiredStorage>> retiredStorage;
  };

} // namespace modkit
