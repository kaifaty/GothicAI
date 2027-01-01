#include "rpg_routines.h"
#include "modkit/modhooks.h"
#include "modkit_text.h"

#include "game/gamerules.h"
#include "game/npcactivityhost.h"
#include "world/aiqueue.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace modkit {

namespace {

constexpr int32_t kLoopContinue   = 0;
constexpr int32_t kLoopEnd        = 1;
constexpr size_t  kStackFoldLimit = 128;

std::string_view suffixAfterColon(std::string_view canonicalOrSymbol) noexcept {
  const size_t colon = canonicalOrSymbol.find(':');
  return (colon != std::string_view::npos) ? canonicalOrSymbol.substr(colon + 1) : canonicalOrSymbol;
  }

bool hasUpperAscii(std::string_view s) noexcept {
  for(const char c : s) {
    if(c >= 'A' && c <= 'Z')
      return true;
    }
  return false;
  }

template<class Fn>
auto withLowerAscii(std::string_view s, Fn&& fn) {
  char buf[kStackFoldLimit];
  if(s.size() <= kStackFoldLimit) {
    for(size_t i = 0; i < s.size(); ++i)
      buf[i] = GothicText::asciiLower(s[i]);
    return fn(std::string_view(buf, s.size()));
    }
  const std::string heap = detail::toLowerAscii(s);
  return fn(std::string_view(heap));
  }

template<class Fn>
auto withUpperAscii(std::string_view s, Fn&& fn) {
  char buf[kStackFoldLimit];
  if(s.size() <= kStackFoldLimit) {
    for(size_t i = 0; i < s.size(); ++i)
      buf[i] = GothicText::asciiUpper(s[i]);
    return fn(std::string_view(buf, s.size()));
    }
  const std::string heap = detail::toUpperAscii(s);
  return fn(std::string_view(heap));
  }

bool isTimeInWindow(gtime cur, int32_t startHour, int32_t endHour) noexcept {
  const gtime begin(startHour, 0);
  const gtime stop(endHour, 0);
  return begin <= stop ? (begin <= cur && cur < stop) : (cur < stop || begin <= cur);
  }

ActivityDef makeBuiltinStateDef(std::string_view id, std::string_view kind,
                                std::string_view scheme = {}, std::string_view pointForm = {}) {
  ActivityDef def;
  def.id        = std::string(id);
  def.kind      = std::string(kind);
  def.scheme    = std::string(scheme);
  def.pointForm = std::string(pointForm);
  def.ownerMod  = "engine";
  if(kind == "point") {
    def.approach         = "distance";
    def.approachDistance = 500;
    def.walkMode         = 1;
    def.timerSeconds     = 5;
    }
  return def;
  }

} // namespace

std::string RpgRoutineRuntime::toUpperAscii(std::string_view s) {
  return detail::toUpperAscii(s);
  }

std::string RpgRoutineRuntime::toLowerAscii(std::string_view s) {
  return detail::toLowerAscii(s);
  }

std::string RpgRoutineRuntime::upperSuffix(std::string_view canonicalOrSymbol) {
  const size_t colon = canonicalOrSymbol.find(':');
  const std::string_view suf = (colon != std::string_view::npos) ? canonicalOrSymbol.substr(colon + 1) : canonicalOrSymbol;
  return toUpperAscii(suf);
  }

RpgRoutineRuntime::WakeKind RpgRoutineRuntime::parseWakeKind(std::string_view s) noexcept {
  if(s == "timer")     return WakeKind::Timer;
  if(s == "sleep")     return WakeKind::Sleep;
  if(s == "smalltalk") return WakeKind::Smalltalk;
  if(s == "herald")    return WakeKind::Herald;
  if(s == "concert")   return WakeKind::Concert;
  return WakeKind::None;
  }

std::optional<ActivityDefinitions::PointActivity::Form>
RpgRoutineRuntime::parsePointForm(std::string_view s) noexcept {
  using Form = ActivityDefinitions::PointActivity::Form;
  if(s == "guard")        return Form::Guard;
  if(s == "campfire")     return Form::Campfire;
  if(s == "arms_crossed") return Form::ArmsCrossed;
  if(s == "waypoint")     return Form::Waypoint;
  if(s == "pee")          return Form::Pee;
  return std::nullopt;
  }

ActivityDefinitions::MobActivity RpgRoutineRuntime::toMobActivity(const ActivityDef& def, const ContentRegistry* reg) {
  ActivityDefinitions::MobActivity mob;
  mob.perceptions          = def.perceptionsHook;
  mob.walkMode             = def.walkMode;
  mob.approach             = (def.approach == "distance")
                               ? ActivityDefinitions::Approach::Distance
                               : ActivityDefinitions::Approach::NearestWaypoint;
  mob.approachDistance     = def.approachDistance;
  mob.scheme               = def.scheme;
  mob.busyBodyState        = def.busyBodyState;
  mob.useState             = def.useState;
  mob.leaveState           = def.leaveState;
  mob.loopResult           = def.loopResult;
  mob.skipApproachWhenBusy = def.skipApproachWhenBusy;

  if(!def.requiredItem.empty() && reg != nullptr) {
    if(const auto* arch = reg->findItemBySymbolOrId(def.requiredItem); arch != nullptr && arch->runtimeId != 0) {
      ActivityDefinitions::MobActivity::Item item;
      item.required = int32_t(arch->runtimeId);
      item.equip    = def.equipItem;
      if(def.itemEndAction == "use")
        item.endAction = ActivityDefinitions::MobActivity::Item::End::Use;
      else if(def.itemEndAction == "remove")
        item.endAction = ActivityDefinitions::MobActivity::Item::End::Remove;
      else
        item.endAction = ActivityDefinitions::MobActivity::Item::End::None;
      if(!def.endItem.empty()) {
        if(const auto* endArch = reg->findItemBySymbolOrId(def.endItem); endArch != nullptr && endArch->runtimeId != 0)
          item.endItem = int32_t(endArch->runtimeId);
        }
      mob.item = std::move(item);
      }
    }

  if(def.timerSeconds > 0 || !def.gestures.empty() || def.rollRange > 0) {
    ActivityDefinitions::MobActivity::Timer timer;
    timer.timerSeconds = std::max(0, def.timerSeconds);
    timer.rollRange    = std::max(0, def.rollRange);
    timer.rollVariable = def.rollVariable;
    timer.gestures.reserve(def.gestures.size());
    for(size_t i = 0; i < def.gestures.size(); ++i) {
      ActivityDefinitions::MobActivity::Timer::Gesture g;
      g.animation   = def.gestures[i];
      g.throughRoll = (i < def.gestureThresholds.size()) ? def.gestureThresholds[i] : int32_t(i);
      timer.gestures.push_back(std::move(g));
      }
    if(timer.rollRange == 0 && !timer.gestures.empty())
      timer.rollRange = int32_t(timer.gestures.size());
    mob.timer = std::move(timer);
    }

  return mob;
  }

ActivityDefinitions::PointActivity RpgRoutineRuntime::toPointActivity(const ActivityDef& def) {
  ActivityDefinitions::PointActivity pt;
  if(const auto form = parsePointForm(def.pointForm))
    pt.form = *form;
  else
    pt.form = ActivityDefinitions::PointActivity::Form::Waypoint;
  pt.perceptions      = def.perceptionsHook;
  pt.walkMode         = def.walkMode;
  pt.approachDistance = def.approachDistance > 0 ? def.approachDistance : 500;
  pt.point            = def.scheme;
  pt.enterAnimation   = def.enterAnimation;
  pt.leaveAnimation   = def.leaveAnimation;
  pt.enterBodyState   = def.busyBodyState;
  pt.leaveBodyState   = def.leaveBodyState;
  pt.timerSeconds     = def.timerSeconds > 0 ? def.timerSeconds : 5;
  pt.initialStage     = def.initialStage;
  pt.walkingStage     = def.walkingStage;
  pt.arrivedStage     = def.arrivedStage;
  pt.poseStage        = def.poseStage;
  pt.loopResult       = def.loopResult;
  pt.gestures.reserve(def.gestures.size());
  for(size_t i = 0; i < def.gestures.size(); ++i) {
    ActivityDefinitions::PointActivity::Gesture g;
    g.animation  = def.gestures[i];
    g.resetTimer = (i < def.gestureResetTimers.size()) ? def.gestureResetTimers[i] : pt.timed();
    pt.gestures.push_back(std::move(g));
    }
  pt.rollRange = def.rollRange > 0 ? def.rollRange : int32_t(pt.gestures.size());
  if(!pt.gestures.empty() && pt.rollRange > int32_t(pt.gestures.size()))
    pt.rollRange = int32_t(pt.gestures.size());
  if(!def.portalEventFunction.empty() && def.portalRollRange > 0) {
    ActivityDefinitions::PointActivity::PortalEvent pe;
    pe.function      = def.portalEventFunction;
    pe.rollRange     = def.portalRollRange;
    pe.triggerRoll   = def.portalTriggerRoll;
    pe.world         = def.portalWorld;
    pe.ravenDead     = def.portalRavenDead;
    pe.excludedGuild = def.portalExcludedGuild;
    pt.portal        = std::move(pe);
    }
  return pt;
  }

void RpgRoutineRuntime::clear() {
  statesByKey.clear();
  upperToKey.clear();
  mobActivities.clear();
  pointActivities.clear();
  phasesByFn.clear();
  aiStateByInit.clear();
  wakeOverrideByLoop.clear();
  windowByLoop.clear();
  monsterWindowStates.clear();
  routinesById.clear();
  routineKeyToId.clear();
  npcToRoutineId.clear();
  schemeBodystates.clear();
  monsterSchedulerInitPtr = 0;
  monsterRestInitPtr      = 0;
  ++rebuildRevision;
  }

void RpgRoutineRuntime::initDefaultSchemeBodystates() {
  schemeBodystates.clear();
  static constexpr const char* kSitSchemes[] = {
    "BENCH", "CHAIR", "THRONE", "SMOKE", "STOOL",
    };
  for(const char* s : kSitSchemes)
    schemeBodystates[s] = BS_SIT;
  static constexpr const char* kLieSchemes[] = {
    "BED", "BEDHIGH", "BEDLOW",
    };
  for(const char* s : kLieSchemes)
    schemeBodystates[s] = BS_LIE;
  schemeBodystates["LADDER"] = BS_CLIMB;
  }

void RpgRoutineRuntime::registerCompiledState(StateEntry entry, const ContentRegistry* reg) {
  const std::string key = entry.canonicalId;
  const std::string upper = entry.upperName;
  const uint32_t initPtr = uint32_t(entry.aiState.funcIni);
  const uint32_t loopPtr = uint32_t(entry.aiState.funcLoop);
  const uint32_t endPtr  = uint32_t(entry.aiState.funcEnd);

  auto [it, inserted] = statesByKey.emplace(key, std::move(entry));
  if(!inserted)
    it->second = std::move(entry);
  StateEntry& stored = it->second;

  if(stored.isStock || !upperToKey.contains(upper))
    upperToKey[upper] = key;
  if(!stored.isStock || standalone)
    aiStateByInit[initPtr] = &stored.aiState;

  if(stored.def.kind == "monster_scheduler") {
    if(monsterSchedulerInitPtr == 0 || stored.isStock)
      monsterSchedulerInitPtr = initPtr;
    }
  if(stored.upperName == "ZS_MM_RTN_REST") {
    if(monsterRestInitPtr == 0 || stored.isStock)
      monsterRestInitPtr = initPtr;
    }

  // Wake & monster window indices (both stock overrides and standalone/mod states)
  if(loopPtr != 0)
    wakeOverrideByLoop[loopPtr] = &stored;
  if(stored.windowStartAivar >= 0 && stored.windowStartAivar < 100 &&
     stored.windowEndAivar >= 0 && stored.windowEndAivar < 100) {
    windowByLoop[loopPtr] = &stored;
    monsterWindowStates.push_back(&stored);
    }

  // For stock states in G2 mode, stock GameScript handles phase execution; only register mod/standalone phases.
  if(stored.isStock && !standalone)
    return;

  ActivityEvents::Record rec{};
  bool eventEligible = false;
  if(stored.def.kind == "mob" && !stored.def.scheme.empty()) {
    auto mob = toMobActivity(stored.def, reg);
    auto [mIt, mIns] = mobActivities.emplace(key, std::move(mob));
    if(!mIns)
      mIt->second = toMobActivity(stored.def, reg);
    rec.mob       = &mIt->second;
    eventEligible = (mIt->second.loopResult == kLoopContinue);
    } else if(stored.def.kind == "point" && parsePointForm(stored.def.pointForm).has_value()) {
    auto pt = toPointActivity(stored.def);
    auto [pIt, pIns] = pointActivities.emplace(key, std::move(pt));
    if(!pIns)
      pIt->second = toPointActivity(stored.def);
    rec.point     = &pIt->second;
    eventEligible = (pIt->second.loopResult == kLoopContinue);
    }

  if(initPtr != 0)
    phasesByFn[initPtr] = PhaseSlot{&stored, stored.upperName, ActivityDefinitions::Phase::Init, rec, eventEligible};
  if(loopPtr != 0)
    phasesByFn[loopPtr] = PhaseSlot{&stored, stored.upperName + "_LOOP", ActivityDefinitions::Phase::Loop, rec, eventEligible};
  if(endPtr != 0)
    phasesByFn[endPtr]  = PhaseSlot{&stored, stored.upperName + "_END", ActivityDefinitions::Phase::End, rec, eventEligible};
  }

void RpgRoutineRuntime::rebuild(const ContentRegistry* registry,
                                const StockStateResolverFn& stockResolver,
                                bool standaloneMode,
                                const StockRoutineResolverFn& stockRoutineResolver) {
  if(!statesByKey.empty() || !mobActivities.empty() || !pointActivities.empty() || !phasesByFn.empty()) {
    auto retired = std::make_unique<RetiredStorage>();
    retired->statesByKey     = std::move(statesByKey);
    retired->mobActivities   = std::move(mobActivities);
    retired->pointActivities = std::move(pointActivities);
    retired->phasesByFn      = std::move(phasesByFn);
    retiredStorage.push_back(std::move(retired));
    }
  clear();
  standalone = standaloneMode;
  initDefaultSchemeBodystates();

  auto fnv1a64 = [](std::string_view s) noexcept -> uint64_t {
    uint64_t h = 14695981039346656037ull;
    for(char c : s) {
      h ^= uint64_t(static_cast<unsigned char>(c));
      h *= 1099511628211ull;
      }
    return h;
    };

  constexpr uint32_t kStateSlots   = (ModRoutineIdBase - ModStateIdBase) / 3u;
  constexpr uint32_t kRoutineSlots = 0x10000000u;
  std::unordered_set<uint32_t> usedStateBases;
  std::unordered_set<uint32_t> usedRoutineIds;

  auto allocModIds = [&](std::string_view canonicalId) -> StockStateIds {
    uint32_t slot = uint32_t(fnv1a64(canonicalId) % uint64_t(kStateSlots));
    uint32_t base = ModStateIdBase + slot * 3u;
    while(!usedStateBases.insert(base).second) {
      slot = (slot + 1u) % kStateSlots;
      base = ModStateIdBase + slot * 3u;
      }
    return StockStateIds{base, base + 1u, base + 2u};
    };

  auto allocRoutineId = [&](std::string_view canonicalId) -> uint32_t {
    uint32_t slot = uint32_t(fnv1a64(canonicalId) % uint64_t(kRoutineSlots));
    uint32_t id   = ModRoutineIdBase + slot;
    while(!usedRoutineIds.insert(id).second) {
      slot = (slot + 1u) % kRoutineSlots;
      id   = ModRoutineIdBase + slot;
      }
    return id;
    };

  if(registry != nullptr) {
    for(const auto& [scheme, bs] : registry->schemeBodystates())
      schemeBodystates[toUpperAscii(scheme)] = BodyState(bs);

    for(const auto& [id, act] : registry->activities()) {
      if(act.disabled)
        continue;
      const std::string upper = upperSuffix(id);
      const bool isBaseNamespace = (act.ownerMod == "base_gothic" || act.ownerMod == "gothic" ||
                                    id.starts_with("base_gothic:") || id.starts_with("gothic:"));
      std::optional<StockStateIds> stockIds;
      if(stockResolver && isBaseNamespace)
        stockIds = stockResolver(upper);

      StateEntry entry;
      entry.canonicalId      = id;
      entry.upperName        = upper;
      entry.def              = act;
      entry.isStock          = stockIds.has_value();
      entry.wakeKind         = parseWakeKind(act.wakeKind);
      entry.minStateTime     = std::max(0, act.minStateTime);
      entry.windowStartAivar = act.monsterWindowStartAivar;
      entry.windowEndAivar   = act.monsterWindowEndAivar;
      if(!act.requiredItem.empty()) {
        if(const auto* itemArch = registry->findItemBySymbolOrId(act.requiredItem))
          entry.requiredItemRuntimeId = int32_t(itemArch->runtimeId);
        }

      const StockStateIds ids = stockIds ? *stockIds : allocModIds(id);
      entry.aiState.funcIni   = ids.init;
      entry.aiState.funcLoop  = ids.loop;
      entry.aiState.funcEnd   = ids.end;
      entry.aiState.mname     = upper;

      registerCompiledState(std::move(entry), registry);
      }
    }

  // In standalone mode, ensure core states exist even if the game package omitted them.
  if(standalone) {
    static constexpr struct {
      const char* id;
      const char* upper;
      const char* kind;
      const char* scheme;
      const char* form;
      } kDefaults[] = {
      {"engine:zs_stand_wp",     "ZS_STAND_WP",     "point",  "",        "waypoint"},
      {"engine:zs_sleep",        "ZS_SLEEP",        "sleep",  "BED",     ""},
      {"engine:zs_mm_rtn_roam",  "ZS_MM_RTN_ROAM",  "roam",   "FP_ROAM", ""},
      {"engine:zs_dead",         "ZS_DEAD",         "combat", "",        ""},
      {"engine:zs_unconscious",  "ZS_UNCONSCIOUS",  "combat", "",        ""},
      {"engine:zs_talk",         "ZS_TALK",         "social", "",        ""},
      {"engine:zs_attack",       "ZS_ATTACK",       "combat", "",        ""},
      {"engine:zs_flee",         "ZS_FLEE",         "combat", "",        ""},
      };
    for(const auto& d : kDefaults) {
      if(upperToKey.contains(d.upper))
        continue;
      StateEntry entry;
      entry.canonicalId = d.id;
      entry.upperName   = d.upper;
      entry.def         = makeBuiltinStateDef(d.id, d.kind, d.scheme, d.form);
      entry.isStock     = false;
      const auto ids    = allocModIds(d.id);
      entry.aiState.funcIni  = ids.init;
      entry.aiState.funcLoop = ids.loop;
      entry.aiState.funcEnd  = ids.end;
      entry.aiState.mname    = d.upper;
      registerCompiledState(std::move(entry), registry);
      }
    }

  auto monsterWindowRank = [](std::string_view upperName) -> int {
    if(upperName == "ZS_MM_RTN_SLEEP")     return 0;
    if(upperName == "ZS_MM_RTN_REST")      return 1;
    if(upperName == "ZS_MM_RTN_ROAM")      return 2;
    if(upperName == "ZS_MM_RTN_EATGROUND") return 3;
    if(upperName == "ZS_MM_RTN_WUSEL")     return 4;
    if(upperName == "ZS_MM_RTN_ORCSIT")    return 5;
    return 6;
    };
  std::sort(monsterWindowStates.begin(), monsterWindowStates.end(),
            [&](const StateEntry* a, const StateEntry* b) {
              const int ra = monsterWindowRank(a->upperName);
              const int rb = monsterWindowRank(b->upperName);
              if(ra != rb)
                return ra < rb;
              if(a->windowStartAivar != b->windowStartAivar)
                return a->windowStartAivar < b->windowStartAivar;
              return a->canonicalId < b->canonicalId;
              });

  // Compile declarative routines (`data/routines.json`) into stock IDs (when available) or hash-derived ScriptFn IDs.
  if(registry != nullptr) {
    for(const auto& [id, rtn] : registry->routines()) {
      if(rtn.disabled)
        continue;
      const std::string upperRtn = upperSuffix(id);
      const bool isBaseRtn = (rtn.ownerMod == "base_gothic" || rtn.ownerMod == "gothic" ||
                              id.starts_with("base_gothic:") || id.starts_with("gothic:"));
      uint32_t rtnPtr = 0;
      if(stockRoutineResolver && isBaseRtn) {
        if(const auto stockId = stockRoutineResolver(upperRtn); stockId && *stockId != 0)
          rtnPtr = *stockId;
        }
      if(rtnPtr == 0)
        rtnPtr = allocRoutineId(id);

      RoutineEntry entry;
      entry.canonicalId = id;
      entry.upperName   = upperRtn;
      entry.npcId       = rtn.npcId;
      entry.routineId   = ScriptFn(rtnPtr);
      entry.rows.reserve(rtn.rows.size());
      for(const auto& r : rtn.rows) {
        ScriptFn stInit = findStateInit(r.stateId);
        if(!stInit.isValid() && stockResolver) {
          if(const auto stock = stockResolver(upperSuffix(r.stateId)))
            stInit = ScriptFn(stock->init);
          }
        if(!stInit.isValid() && standalone)
          stInit = findStateInit("ZS_STAND_WP");
        if(!stInit.isValid())
          continue;
        RoutineRowCompiled row;
        row.start     = gtime(r.startHour, r.startMinute);
        row.end       = gtime(r.endHour, r.endMinute);
        row.stateInit = stInit;
        row.waypoint  = r.waypoint;
        entry.rows.push_back(std::move(row));
        }

      routineKeyToId[id]              = rtnPtr;
      routineKeyToId[entry.upperName] = rtnPtr;
      if(!rtn.npcId.empty() && rtn.npcId != id) {
        npcToRoutineId[rtn.npcId]                 = rtnPtr;
        npcToRoutineId[toLowerAscii(rtn.npcId)]   = rtnPtr;
        npcToRoutineId[upperSuffix(rtn.npcId)]    = rtnPtr;
        }
      routinesById.emplace(rtnPtr, std::move(entry));
      }
    }
  }

bool RpgRoutineRuntime::hasState(ScriptFn id) const noexcept {
  return id.isValid() && aiStateByInit.contains(uint32_t(id.ptr));
  }

bool RpgRoutineRuntime::hasPhase(ScriptFn fn) const noexcept {
  return fn.isValid() && phasesByFn.contains(uint32_t(fn.ptr));
  }

bool RpgRoutineRuntime::hasRoutine(ScriptFn id) const noexcept {
  return id.isValid() && routinesById.contains(uint32_t(id.ptr));
  }

const AiState* RpgRoutineRuntime::findAiState(ScriptFn id) const noexcept {
  if(!id.isValid())
    return nullptr;
  const auto it = aiStateByInit.find(uint32_t(id.ptr));
  return it == aiStateByInit.end() ? nullptr : it->second;
  }

ScriptFn RpgRoutineRuntime::findStateInitWithUpper(std::string_view nameOrCanonicalId, std::string_view upper) const {
  if(const auto it = statesByKey.find(nameOrCanonicalId); it != statesByKey.end())
    return ScriptFn(it->second.aiState.funcIni);
  if(hasUpperAscii(nameOrCanonicalId)) {
    const ScriptFn found = withLowerAscii(nameOrCanonicalId, [&](std::string_view lower) {
      if(const auto it = statesByKey.find(lower); it != statesByKey.end())
        return ScriptFn(it->second.aiState.funcIni);
      return ScriptFn();
      });
    if(found.isValid())
      return found;
    }
  if(const auto it = upperToKey.find(upper); it != upperToKey.end()) {
    if(const auto sIt = statesByKey.find(it->second); sIt != statesByKey.end())
      return ScriptFn(sIt->second.aiState.funcIni);
    }
  // Support short activity names from NpcRoutineStep ("stand" -> "ZS_STAND_WP", "sleep" -> "ZS_SLEEP", "roam" -> "ZS_MM_RTN_ROAM")
  if(upper == "STAND" || upper == "IDLE")
    return findStateInit("ZS_STAND_WP");
  if(upper == "SLEEP")
    return findStateInit("ZS_SLEEP");
  if(upper == "ROAM")
    return findStateInit("ZS_MM_RTN_ROAM");
  if(!upper.starts_with("ZS_")) {
    char zsBuf[kStackFoldLimit + 3];
    if(upper.size() <= kStackFoldLimit) {
      zsBuf[0] = 'Z';
      zsBuf[1] = 'S';
      zsBuf[2] = '_';
      std::copy(upper.begin(), upper.end(), zsBuf + 3);
      if(const auto it = upperToKey.find(std::string_view(zsBuf, upper.size() + 3u)); it != upperToKey.end()) {
        if(const auto sIt = statesByKey.find(it->second); sIt != statesByKey.end())
          return ScriptFn(sIt->second.aiState.funcIni);
        }
      } else {
      std::string zsKey;
      zsKey.reserve(upper.size() + 3u);
      zsKey.append("ZS_");
      zsKey.append(upper);
      if(const auto it = upperToKey.find(zsKey); it != upperToKey.end()) {
        if(const auto sIt = statesByKey.find(it->second); sIt != statesByKey.end())
          return ScriptFn(sIt->second.aiState.funcIni);
        }
      }
    }
  return ScriptFn();
  }

ScriptFn RpgRoutineRuntime::findRoutineIdWithUpper(std::string_view nameOrCanonicalId, std::string_view upper) const {
  if(const auto it = routineKeyToId.find(nameOrCanonicalId); it != routineKeyToId.end())
    return ScriptFn(it->second);
  if(hasUpperAscii(nameOrCanonicalId)) {
    const ScriptFn found = withLowerAscii(nameOrCanonicalId, [&](std::string_view lower) {
      if(const auto it = routineKeyToId.find(lower); it != routineKeyToId.end())
        return ScriptFn(it->second);
      return ScriptFn();
      });
    if(found.isValid())
      return found;
    }
  if(const auto it = routineKeyToId.find(upper); it != routineKeyToId.end())
    return ScriptFn(it->second);
  return ScriptFn();
  }

ScriptFn RpgRoutineRuntime::findStateInit(std::string_view nameOrCanonicalId) const {
  if(nameOrCanonicalId.empty())
    return ScriptFn();
  return withUpperAscii(suffixAfterColon(nameOrCanonicalId), [&](std::string_view upper) {
    return findStateInitWithUpper(nameOrCanonicalId, upper);
    });
  }

ScriptFn RpgRoutineRuntime::findPhaseFunction(std::string_view nameOrCanonicalId) const {
  if(nameOrCanonicalId.empty())
    return ScriptFn();
  return withUpperAscii(suffixAfterColon(nameOrCanonicalId), [&](std::string_view upper) {
    if(upper.ends_with("_LOOP") && upper.size() > 5) {
      const std::string_view base = upper.substr(0, upper.size() - 5);
      if(const auto it = upperToKey.find(base); it != upperToKey.end()) {
        if(const auto sIt = statesByKey.find(it->second); sIt != statesByKey.end())
          return ScriptFn(sIt->second.aiState.funcLoop);
        }
      }
    if(upper.ends_with("_END") && upper.size() > 4) {
      const std::string_view base = upper.substr(0, upper.size() - 4);
      if(const auto it = upperToKey.find(base); it != upperToKey.end()) {
        if(const auto sIt = statesByKey.find(it->second); sIt != statesByKey.end())
          return ScriptFn(sIt->second.aiState.funcEnd);
        }
      }
    if(const auto st = findStateInitWithUpper(nameOrCanonicalId, upper); st.isValid())
      return st;
    return findRoutineIdWithUpper(nameOrCanonicalId, upper);
    });
  }

ScriptFn RpgRoutineRuntime::findRoutineId(std::string_view nameOrCanonicalId) const {
  if(nameOrCanonicalId.empty())
    return ScriptFn();
  return withUpperAscii(suffixAfterColon(nameOrCanonicalId), [&](std::string_view upper) {
    return findRoutineIdWithUpper(nameOrCanonicalId, upper);
    });
  }

const RpgRoutineRuntime::StateEntry* RpgRoutineRuntime::findStateByPhase(ScriptFn fn) const noexcept {
  if(!fn.isValid())
    return nullptr;
  const auto pIt = phasesByFn.find(uint32_t(fn.ptr));
  if(pIt == phasesByFn.end())
    return nullptr;
  return pIt->second.state;
  }

std::string_view RpgRoutineRuntime::canonicalStateIdForInit(ScriptFn init) const noexcept {
  if(!init.isValid())
    return {};
  const auto pIt = phasesByFn.find(uint32_t(init.ptr));
  if(pIt == phasesByFn.end() || pIt->second.state == nullptr)
    return {};
  return pIt->second.state->canonicalId;
  }

const ActivityEvents::Record* RpgRoutineRuntime::eventActivity(ScriptFn init) const noexcept {
  if(!init.isValid())
    return nullptr;
  const auto pIt = phasesByFn.find(uint32_t(init.ptr));
  if(pIt == phasesByFn.end() || pIt->second.phase != ActivityDefinitions::Phase::Init)
    return nullptr;
  if(!pIt->second.eventEligible || (!pIt->second.record.mob && !pIt->second.record.point))
    return nullptr;
  return &pIt->second.record;
  }

std::vector<std::string_view> RpgRoutineRuntime::eventActivityNames() const {
  std::vector<std::string_view> out;
  for(const auto& [fn, slot] : phasesByFn) {
    (void)fn;
    if(slot.phase != ActivityDefinitions::Phase::Init)
      continue;
    if(!slot.eventEligible || (!slot.record.mob && !slot.record.point))
      continue;
    if(slot.state != nullptr)
      out.push_back(slot.state->upperName);
    }
  return out;
  }

bool RpgRoutineRuntime::hasWakeOverride(ScriptFn loop) const noexcept {
  return loop.isValid() && wakeOverrideByLoop.contains(uint32_t(loop.ptr));
  }

bool RpgRoutineRuntime::routineTimerDue(const Npc& npc, ScriptFn loop, const WakeQueryFn& wakeQuery) const {
  if(!loop.isValid())
    return true;
  const auto it = wakeOverrideByLoop.find(uint32_t(loop.ptr));
  if(it == wakeOverrideByLoop.end() || it->second == nullptr)
    return true;
  const StateEntry& st = *it->second;
  if(wakeQuery)
    return wakeQuery(npc, st.wakeKind, st.minStateTime);
  switch(st.wakeKind) {
    case WakeKind::None:
      return st.minStateTime <= 0 || npc.stateTime() >= uint64_t(st.minStateTime) * 1000u;
    case WakeKind::Timer:
      return npc.stateTime() >= uint64_t(std::max<int32_t>(0, st.minStateTime)) * 1000u;
    case WakeKind::Smalltalk:
      return npc.stateTime() >= uint64_t(std::max<int32_t>(0, st.minStateTime)) * 1000u ||
             !npc.isOnFreePoint("SMALLTALK");
    case WakeKind::Herald:
      return npc.stateTime() >= uint64_t(std::max<int32_t>(0, st.minStateTime)) * 1000u ||
             npc.aivar(19) == 1;
    case WakeKind::Sleep:
      return !ActivityDefinitions::bodyStateContains(int32_t(npc.bodyState()), BS_LIE);
    case WakeKind::Concert:
      return npc.aivar(19) == 1;
    }
  return true;
  }

bool RpgRoutineRuntime::hasMonsterWindowOverride(ScriptFn loop) const noexcept {
  return loop.isValid() && windowByLoop.contains(uint32_t(loop.ptr));
  }

std::optional<std::pair<int32_t, int32_t>> RpgRoutineRuntime::monsterWindowAivars(ScriptFn loop) const noexcept {
  if(!loop.isValid())
    return std::nullopt;
  const auto it = windowByLoop.find(uint32_t(loop.ptr));
  if(it == windowByLoop.end() || it->second == nullptr)
    return std::nullopt;
  const StateEntry& st = *it->second;
  if(st.windowStartAivar < 0 || st.windowStartAivar >= 100 ||
     st.windowEndAivar < 0   || st.windowEndAivar >= 100)
    return std::nullopt;
  return std::pair<int32_t, int32_t>{st.windowStartAivar, st.windowEndAivar};
  }

std::optional<gtime> RpgRoutineRuntime::monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const {
  if(!loop.isValid())
    return {};
  const auto it = windowByLoop.find(uint32_t(loop.ptr));
  if(it == windowByLoop.end() || it->second == nullptr)
    return {};
  const StateEntry& st = *it->second;
  if(st.windowStartAivar < 0 || st.windowStartAivar >= 100 ||
     st.windowEndAivar < 0   || st.windowEndAivar >= 100)
    return {};
  const auto& aivar = npc.handle().aivar;
  const int32_t start = aivar[size_t(st.windowStartAivar)];
  const int32_t end   = aivar[size_t(st.windowEndAivar)];
  if(start == -1)
    return gtime::endOfTime();
  if(start < 0 || start > 24 || end < 0 || end > 24)
    return {};
  const gtime cur(0, now.hour(), now.minute());
  if(!isTimeInWindow(cur, start, end))
    return {};
  const gtime stop(end, 0);
  if(cur < stop)
    return gtime(now.day(), end, 0);
  return gtime(now.day() + 1, end, 0);
  }

BodyState RpgRoutineRuntime::schemeToBodystate(std::string_view scheme) const noexcept {
  if(scheme.empty())
    return BS_MOBINTERACT_INTERRUPT;
  return withUpperAscii(scheme, [&](std::string_view upper) {
    const auto it = schemeBodystates.find(upper);
    return it != schemeBodystates.end() ? it->second : BS_MOBINTERACT_INTERRUPT;
    });
  }

bool RpgRoutineRuntime::applyRoutineToNpc(World& world, Npc& npc, ScriptFn routineId) const {
  if(!routineId.isValid() || routinesById.empty())
    return false;
  const uint32_t rtnId = uint32_t(routineId.ptr);
  auto& tables = world.npcRoutineTables();
  tables.syncRevision(rebuildRevision);
  if(const auto* cached = tables.findRoutine(rtnId)) {
    npc.setRoutines(*cached);
    return true;
    }
  const auto it = routinesById.find(rtnId);
  if(it == routinesById.end())
    return false;
  std::vector<NpcRoutineTable::Row> rows;
  rows.reserve(it->second.rows.size());
  for(const auto& row : it->second.rows) {
    auto wp = world.findPoint(row.waypoint, false);
    NpcRoutineTable::add(rows, row.start, row.end, uint32_t(row.stateInit.ptr), wp, row.waypoint);
    }
  auto shared = tables.intern(std::move(rows));
  tables.cacheRoutine(rtnId, shared);
  npc.setRoutines(std::move(shared));
  return true;
  }

bool RpgRoutineRuntime::applyNpcInitialRoutine(World& world, Npc& npc, std::string_view npcCanonicalId,
                                               const std::vector<NpcRoutineStep>& inlineSteps) const {
  if(!npcCanonicalId.empty()) {
    if(const auto it = npcToRoutineId.find(npcCanonicalId); it != npcToRoutineId.end())
      return applyRoutineToNpc(world, npc, ScriptFn(it->second));
    if(hasUpperAscii(npcCanonicalId)) {
      const ScriptFn lowerFn = withLowerAscii(npcCanonicalId, [&](std::string_view lower) {
        if(const auto it = npcToRoutineId.find(lower); it != npcToRoutineId.end())
          return ScriptFn(it->second);
        return ScriptFn();
        });
      if(lowerFn.isValid())
        return applyRoutineToNpc(world, npc, lowerFn);
      }
    if(npcCanonicalId.find(':') == std::string_view::npos) {
      const ScriptFn upperFn = withUpperAscii(npcCanonicalId, [&](std::string_view upper) {
        if(const auto it = npcToRoutineId.find(upper); it != npcToRoutineId.end())
          return ScriptFn(it->second);
        return ScriptFn();
        });
      if(upperFn.isValid())
        return applyRoutineToNpc(world, npc, upperFn);
      }
    }
  if(inlineSteps.empty())
    return false;

  auto& tables = world.npcRoutineTables();
  tables.syncRevision(rebuildRevision);
  if(!npcCanonicalId.empty()) {
    if(const auto* cached = tables.findNpcKey(npcCanonicalId)) {
      npc.setRoutines(*cached);
      return true;
      }
    }

  // Sort inline steps by (hour, minute) and turn them into continuous 24h routine slices.
  std::vector<NpcRoutineStep> sorted = inlineSteps;
  std::sort(sorted.begin(), sorted.end(), [](const NpcRoutineStep& a, const NpcRoutineStep& b) {
    return (a.hour * 60 + a.minute) < (b.hour * 60 + b.minute);
    });
  std::vector<NpcRoutineTable::Row> rows;
  rows.reserve(sorted.size());
  for(size_t i = 0; i < sorted.size(); ++i) {
    const auto& cur  = sorted[i];
    const auto& next = sorted[(i + 1) % sorted.size()];
    ScriptFn stInit  = findStateInit(cur.activity);
    if(!stInit.isValid())
      stInit = findStateInit("ZS_STAND_WP");
    if(!stInit.isValid())
      continue;
    auto wp = world.findPoint(cur.waypoint, false);
    NpcRoutineTable::add(rows, gtime(cur.hour, cur.minute), gtime(next.hour, next.minute),
                         uint32_t(stInit.ptr), wp, cur.waypoint);
    }
  if(rows.empty())
    return false;
  auto shared = tables.intern(std::move(rows));
  if(!npcCanonicalId.empty())
    tables.cacheNpcKey(std::string(npcCanonicalId), shared);
  npc.setRoutines(std::move(shared));
  return true;
  }

int RpgRoutineRuntime::runPhase(World& world, Npc& npc, ScriptFn fn, const RunCallbacks& cb) const {
  const CallContext ctx{cb.otherActor, nullptr, cb.heroActor, nullptr, nullptr};
  int res = 0;
  (void)tryRunPhase(world, npc, fn, cb, ctx, res);
  return res;
  }

int RpgRoutineRuntime::runPhase(World& world, Npc& npc, ScriptFn fn, const RunCallbacks& cb,
                                const CallContext& ctx) const {
  int res = 0;
  (void)tryRunPhase(world, npc, fn, cb, ctx, res);
  return res;
  }

bool RpgRoutineRuntime::tryRunPhase(World& world, Npc& npc, ScriptFn fn, const RunCallbacks& cb,
                                    const CallContext& ctx, int& result) const {
  if(!fn.isValid())
    return false;
  const auto pIt = phasesByFn.find(uint32_t(fn.ptr));
  if(pIt == phasesByFn.end())
    return false;
  const PhaseSlot& slot = pIt->second;
  if(slot.state == nullptr)
    return false;
  const StateEntry& st = *slot.state;

  auto buildHookInput = [&]() {
    RoutineLifecycleHookInput in;
    in.entity    = npc.entityId();
    in.npcSymbol = std::string(world.npcSymbolName(&npc));
    in.stateId   = st.canonicalId;
    in.waypoint  = std::string(npc.waypointName());
    const auto t = world.time();
    in.hour      = int32_t(t.hour());
    in.minute    = int32_t(t.minute());
    return in;
    };

  if(slot.phase == ActivityDefinitions::Phase::Init && cb.onEnter) {
    const auto res = cb.onEnter(buildHookInput());
    if(!res.nextState.empty()) {
      if(const auto nextInit = findStateInit(res.nextState); nextInit.isValid() && nextInit != ScriptFn(st.aiState.funcIni)) {
        npc.startState(nextInit, npc.waypointName(), npc.aiState.eTime, false);
        result = 0;
        return true;
        }
      }
    if(res.cancel) {
      result = -1;
      return true;
      }
    }

  struct ExitNextGuard final {
    Npc&     npc;
    ScriptFn nextFn;
    ~ExitNextGuard() {
      if(nextFn.isValid())
        npc.aiPush(AiQueue::aiStartState(nextFn, 0, nullptr, nullptr, npc.waypointName()));
      }
    } exitNextGuard{npc, ScriptFn{}};

  if(slot.phase == ActivityDefinitions::Phase::End && cb.onExit) {
    const auto res = cb.onExit(buildHookInput());
    if(!res.nextState.empty())
      exitNextGuard.nextFn = findStateInit(res.nextState);
    }

  auto invokePerceptionHelper = [&](std::string_view name) {
    if(cb.perceptionHelperNpc)
      cb.perceptionHelperNpc(world, npc, name);
    else if(cb.perceptionHelper)
      cb.perceptionHelper(name);
    };
  auto invokeCreateItem = [&](int32_t itemId) {
    if(cb.createItemNpc)
      cb.createItemNpc(npc, itemId);
    else if(cb.createItem)
      cb.createItem(itemId);
    };

  struct HostCallbackEnv final {
    World&              world;
    Npc&                npc;
    const RunCallbacks& cb;
    };

  // 1. MobActivity template (identical semantics to ActivityDefinitionRuntime::run)
  if(const auto* mob = slot.record.mob) {
    if(slot.phase == ActivityDefinitions::Phase::Loop) {
      NpcActivityHost host(world, npc, {}, {});
      result = ActivityDefinitions::run(*mob, slot.phase, host);
      return true;
      }
    HostCallbackEnv env{world, npc, cb};
    NpcActivityHost host(
        world, npc,
        [envPtr = &env](std::string_view name) {
          if(envPtr->cb.perceptionHelperNpc)
            envPtr->cb.perceptionHelperNpc(envPtr->world, envPtr->npc, name);
          else if(envPtr->cb.perceptionHelper)
            envPtr->cb.perceptionHelper(name);
          },
        [envPtr = &env](int32_t itemId) {
          if(envPtr->cb.createItemNpc)
            envPtr->cb.createItemNpc(envPtr->npc, itemId);
          else if(envPtr->cb.createItem)
            envPtr->cb.createItem(itemId);
          });
    result = ActivityDefinitions::run(*mob, slot.phase, host);
    return true;
    }

  // 2. PointActivity template (exact 5 forms from ActivityDefinitions)
  if(const auto* point = slot.record.point) {
    if(slot.phase == ActivityDefinitions::Phase::Loop) {
      result = point->loopResult;
      return true;
      }
    using Form = ActivityDefinitions::PointActivity::Form;
    if(slot.phase == ActivityDefinitions::Phase::End) {
      if(!point->leaveAnimation.empty()) {
        if(point->form == Form::Campfire)
          npc.aiPush(AiQueue::aiPlayAnimBs(point->leaveAnimation, BodyState(point->leaveBodyState)));
        else
          npc.aiPush(AiQueue::aiPlayAnim(point->leaveAnimation));
        }
      result = 0;
      return true;
      }
    HostCallbackEnv env{world, npc, cb};
    NpcActivityHost host(
        world, npc,
        [envPtr = &env](std::string_view name) {
          if(envPtr->cb.perceptionHelperNpc)
            envPtr->cb.perceptionHelperNpc(envPtr->world, envPtr->npc, name);
          else if(envPtr->cb.perceptionHelper)
            envPtr->cb.perceptionHelper(name);
          },
        [envPtr = &env](int32_t itemId) {
          if(envPtr->cb.createItemNpc)
            envPtr->cb.createItemNpc(envPtr->npc, itemId);
          else if(envPtr->cb.createItem)
            envPtr->cb.createItem(itemId);
          });
    ActivityDefinitions::resetForActivity(host, point->perceptions);
    if(point->form == Form::Campfire && ActivityDefinitions::bodyStateContains(host.bodyState(), point->enterBodyState)) {
      result = 0;
      return true;
      }
    host.setWalkMode(point->walkMode);
    const auto wp = host.waypoint();
    if(point->form == Form::Waypoint) {
      host.gotoWaypoint(wp);
      npc.aiPush(AiQueue::aiAlignToWp());
      } else if(host.distanceToWaypoint(wp) > point->approachDistance) {
      host.gotoWaypoint(wp);
      }
    if(point->form != Form::Campfire)
      npc.setAivar(19, point->initialStage);
    result = 0;
    return true;
    }

  struct WindowExpiryEnv final {
    uint32_t                   schedulerInitPtr;
    const StateEntry*          state;
    ActivityDefinitions::Phase phase;
    static bool check(const void* user, World& w, Npc& actor, std::string_view) {
      const auto& env = *static_cast<const WindowExpiryEnv*>(user);
      if(env.phase != ActivityDefinitions::Phase::Loop || env.schedulerInitPtr == 0)
        return false;
      if(env.state->windowStartAivar < 0 || env.state->windowStartAivar >= 100 ||
         env.state->windowEndAivar < 0 || env.state->windowEndAivar >= 100)
        return false;
      const auto& aivar = actor.handle().aivar;
      const int32_t start = aivar[size_t(env.state->windowStartAivar)];
      const int32_t end   = aivar[size_t(env.state->windowEndAivar)];
      if(start == -1)
        return false;
      if(start < 0 || start > 24 || end < 0 || end > 24)
        return false;
      const auto now = w.time();
      const gtime cur(0, now.hour(), now.minute());
      if(isTimeInWindow(cur, start, end))
        return false;
      actor.aiPush(AiQueue::aiStartState(ScriptFn(env.schedulerInitPtr), 1, nullptr, nullptr, actor.waypointName()));
      return true;
      }
    };
  const WindowExpiryEnv expiryEnv{monsterSchedulerInitPtr, &st, slot.phase};
  auto checkMonsterWindowExpiry = [&]() -> bool {
    return WindowExpiryEnv::check(&expiryEnv, world, npc, {});
    };

  // 3. Built-in table-driven G2/RPG behaviors (zero Luau/tick for 1M NPC; shared with GameScript).
  // Restrict item/point/movement/roam behaviors to base_gothic states; also route engine:* default
  // combat/lifecycle states (ZS_DEAD, ZS_UNCONSCIOUS, ZS_ATTACK, ZS_FLEE, ZS_TALK) to combatFsmDispatch.
  const bool isBaseGothic    = st.isStock || st.def.ownerMod == "base_gothic";
  const bool isEngineDefault = st.canonicalId.starts_with("engine:");
  const auto& behavior = world.contentRegistry().rules().routineBehavior;
  const bool gameActivity = !isBaseGothic && st.def.ownerMod == world.contentRegistry().activeGameNamespace();
  const bool item = gameActivity && ((st.upperName == "ZS_STAND_EATING" && !behavior.foods.empty()) ||
                                     behavior.props.contains(st.upperName));
  const bool practice = (item && st.upperName == "ZS_PRACTICE_SWORD") ||
                        (gameActivity && st.upperName == "ZS_PRACTICE_MAGIC" && !behavior.practiceGestures.empty());
  if(isBaseGothic || isEngineDefault || item || practice) {
    const std::string_view phaseName = slot.phaseName;
    CallContext localCtx = ctx;
    if(!cb.endMonsterRoutine && localCtx.endMonsterRoutine == nullptr) {
      localCtx.endMonsterUser    = &expiryEnv;
      localCtx.endMonsterRoutine = &WindowExpiryEnv::check;
      }
    int behaviorResult = 0;
    if((isBaseGothic || item) && runItemBehavior(world, npc, phaseName, behaviorResult, cb, localCtx)) {
      result = behaviorResult;
      return true;
      }
    if((isBaseGothic || practice) && runPointBehavior(world, npc, phaseName, behaviorResult, cb, localCtx, isBaseGothic)) {
      result = behaviorResult;
      return true;
      }
    if(isBaseGothic &&
       (runMovementBehavior(world, npc, phaseName, behaviorResult, cb, localCtx) ||
        runRoamBehavior(world, npc, phaseName, behaviorResult, cb, localCtx) ||
        runSocialBehavior(world, npc, phaseName, behaviorResult, cb, localCtx))) {
      result = behaviorResult;
      return true;
      }
    if(isBaseGothic || isEngineDefault) {
      if(cb.combatFsmDispatchWithCtx &&
         cb.combatFsmDispatchWithCtx(world, npc, localCtx.otherActor, localCtx.victimActor, phaseName, behaviorResult)) {
        result = behaviorResult;
        return true;
        }
      if(!cb.combatFsmDispatchWithCtx && cb.combatFsmDispatch &&
         cb.combatFsmDispatch(world, npc, phaseName, behaviorResult)) {
        result = behaviorResult;
        return true;
        }
      }
    }

  // 4. Generic table-driven state kinds (point, item, sleep, roam, monster_scheduler, movement, social, combat, custom)
  const auto& def = st.def;
  const std::string& kind = def.kind;

  if(kind == "monster_scheduler") {
    if(slot.phase == ActivityDefinitions::Phase::End) {
      result = 0;
      return true;
      }
    if(cb.getRuleInt) {
      const int32_t sgGuild = cb.getRuleInt("GIL_STONEGUARDIAN") > 0 ? cb.getRuleInt("GIL_STONEGUARDIAN") : 51;
      if(int32_t(npc.guild()) == sgGuild && cb.getRuleInt("RAVENISDEAD") == 1) {
        if(npc.handle().flags != NpcFlag::NONE)
          npc.mutableHandle().flags = NpcFlag::NONE;
        if(const size_t oldCoin = world.rules().findSymbolIndex("ITMI_OLDCOIN"); oldCoin != size_t(-1))
          npc.addItem(oldCoin, 1);
        npc.changeAttribute(ATR_HITPOINTS, -npc.attribute(ATR_HITPOINTSMAX), false);
        if(const ScriptFn deadFn = world.rules().findFunction("ZS_DEAD"); deadFn.isValid())
          npc.startState(deadFn, {});
        result = slot.phase == ActivityDefinitions::Phase::Loop ? kLoopEnd : 0;
        return true;
        }
      }
    const auto now = world.time();
    const gtime cur(0, now.hour(), now.minute());
    if(npc.handle().aivar[29] != 1)
      npc.mutableHandle().aivar[29] = 1; // AIV_MM_PRIORITY = PRIO_EAT
    const auto& aivar = npc.handle().aivar;
    for(const StateEntry* win : monsterWindowStates) {
      if(win == nullptr ||
         win->windowStartAivar < 0 || win->windowStartAivar >= 100 ||
         win->windowEndAivar < 0 || win->windowEndAivar >= 100)
        continue;
      const int32_t start = aivar[size_t(win->windowStartAivar)];
      const int32_t end   = aivar[size_t(win->windowEndAivar)];
      if(start != -1 && (start < 0 || start > 24 || end < 0 || end > 24))
        continue;
      if(start == -1 || isTimeInWindow(cur, start, end)) {
        npc.aiPush(AiQueue::aiStartState(ScriptFn(win->aiState.funcIni), 1, nullptr, nullptr, ""));
        result = slot.phase == ActivityDefinitions::Phase::Loop ? kLoopEnd : 0;
        return true;
        }
      }
    const ScriptFn restFn = monsterRestInitPtr != 0 ? ScriptFn(monsterRestInitPtr) : findStateInit("ZS_MM_RTN_REST");
    if(restFn.isValid()) {
      npc.aiPush(AiQueue::aiStartState(restFn, 1, nullptr, nullptr, ""));
      result = slot.phase == ActivityDefinitions::Phase::Loop ? kLoopEnd : 0;
      return true;
      }
    result = slot.phase == ActivityDefinitions::Phase::Loop ? kLoopContinue : 0;
    return true;
    }

  if(kind == "sleep") {
    const std::string_view mobScheme = def.scheme.empty() ? std::string_view("BED") : std::string_view(def.scheme);
    if(slot.phase == ActivityDefinitions::Phase::Init) {
      if(!def.perceptionsHook.empty())
        invokePerceptionHelper(def.perceptionsHook);
      NpcEngineCalls::setWalkMode(npc, def.walkMode);
      const std::string_view wp = npc.waypointName();
      if(!wp.empty() && NpcEngineCalls::distanceToWaypoint(world, npc, wp) > 500)
        NpcEngineCalls::gotoWaypoint(world, npc, wp);
      npc.aiPush(AiQueue::aiUseMob(mobScheme, 1));
      result = 0;
      return true;
      }
    if(slot.phase == ActivityDefinitions::Phase::End) {
      npc.aiPush(AiQueue::aiUseMob(mobScheme, -1));
      result = 0;
      return true;
      }
    result = checkMonsterWindowExpiry() ? kLoopEnd : kLoopContinue;
    return true;
    }

  if(kind == "roam") {
    const std::string_view fp = def.scheme.empty() ? std::string_view("FP_ROAM") : std::string_view(def.scheme);
    if(slot.phase == ActivityDefinitions::Phase::Init) {
      if(!def.perceptionsHook.empty())
        invokePerceptionHelper(def.perceptionsHook);
      NpcEngineCalls::setWalkMode(npc, def.walkMode);
      const std::string_view wp = npc.waypointName();
      if(!wp.empty() && NpcEngineCalls::distanceToWaypoint(world, npc, wp) > 500)
        NpcEngineCalls::gotoWaypoint(world, npc, wp);
      result = 0;
      return true;
      }
    if(slot.phase == ActivityDefinitions::Phase::Loop) {
      if(checkMonsterWindowExpiry()) {
        result = kLoopEnd;
        return true;
        }
      const uint64_t waitMs = uint64_t(std::max<int32_t>(3, def.timerSeconds > 0 ? def.timerSeconds : 5)) * 1000u;
      if(npc.stateTime() >= waitMs) {
        npc.aiPush(AiQueue::aiGoToNextFp(fp));
        npc.setStateTime(0);
        }
      result = kLoopContinue;
      return true;
      }
    result = 0;
    return true;
    }

  if(kind == "item") {
    if(slot.phase == ActivityDefinitions::Phase::Init) {
      if(!def.perceptionsHook.empty())
        invokePerceptionHelper(def.perceptionsHook);
      NpcEngineCalls::setWalkMode(npc, def.walkMode);
      const std::string_view wp = npc.waypointName();
      if(!wp.empty() && NpcEngineCalls::distanceToWaypoint(world, npc, wp) > 500)
        NpcEngineCalls::gotoWaypoint(world, npc, wp);
      if(st.requiredItemRuntimeId > 0) {
        if(npc.itemCount(uint32_t(st.requiredItemRuntimeId)) == 0)
          invokeCreateItem(st.requiredItemRuntimeId);
        npc.aiPush(AiQueue::aiUseItemToState(st.requiredItemRuntimeId, 1));
        }
      result = 0;
      return true;
      }
    if(slot.phase == ActivityDefinitions::Phase::End) {
      if(st.requiredItemRuntimeId > 0)
        npc.aiPush(AiQueue::aiUseItemToState(st.requiredItemRuntimeId, -1));
      result = 0;
      return true;
      }
    result = kLoopContinue;
    return true;
    }

  if(kind == "point" || kind == "movement" || kind == "social" || kind == "custom") {
    if(slot.phase == ActivityDefinitions::Phase::Init) {
      if(!def.perceptionsHook.empty())
        invokePerceptionHelper(def.perceptionsHook);
      NpcEngineCalls::setWalkMode(npc, def.walkMode);
      const int32_t distLim = def.approachDistance > 0 ? def.approachDistance : 500;
      const std::string_view wp = npc.waypointName();
      if(!wp.empty() && NpcEngineCalls::distanceToWaypoint(world, npc, wp) > distLim)
        NpcEngineCalls::gotoWaypoint(world, npc, wp);
      if(!def.enterAnimation.empty())
        npc.aiPush(AiQueue::aiPlayAnim(def.enterAnimation));
      else if(kind == "point" || kind == "social")
        npc.aiPush(AiQueue::aiAlignToWp());
      result = 0;
      return true;
      }
    if(slot.phase == ActivityDefinitions::Phase::End) {
      if(!def.leaveAnimation.empty())
        npc.aiPush(AiQueue::aiPlayAnim(def.leaveAnimation));
      result = 0;
      return true;
      }
    if(slot.phase == ActivityDefinitions::Phase::Loop && !def.gestures.empty() && def.timerSeconds > 0) {
      if(npc.stateTime() >= uint64_t(def.timerSeconds) * 1000u) {
        npc.aiPush(AiQueue::aiPlayAnim(def.gestures.front()));
        npc.setStateTime(0);
        }
      }
    result = def.loopResult;
    return true;
    }

  if(kind == "combat") {
    if(slot.phase == ActivityDefinitions::Phase::Loop) {
      if(st.upperName == "ZS_ATTACK" || st.upperName == "ZS_MM_ATTACK")
        npc.aiPush(AiQueue::aiAttack());
      else if(st.upperName == "ZS_FLEE" || st.upperName == "ZS_MM_FLEE")
        npc.aiPush(AiQueue::aiFlee());
      result = kLoopContinue;
      return true;
      }
    result = 0;
    return true;
    }

  result = 0;
  return true;
  }

void RpgRoutineRuntime::runActivityGesture(Npc& npc, const ActivityEvents::Record& activity,
                                           const RngFn& randFn, const GestureCallbacks& cb) const {
  auto draw = [&](int32_t range) -> int32_t {
    if(range <= 0)
      return 0;
    if(randFn)
      return int32_t(randFn(uint32_t(range), &npc) % uint32_t(range));
    return 0;
    };

  if(const auto* mob = activity.mob) {
    if(!mob->timer)
      return;
    const auto& timer = *mob->timer;
    if(timer.rollRange > 0) {
      const int32_t roll = draw(timer.rollRange);
      if(cb.onMobRoll)
        cb.onMobRoll(npc, timer.rollVariable, roll);
      for(const auto& gesture : timer.gestures) {
        if(roll <= gesture.throughRoll && !gesture.animation.empty())
          npc.pushActivityCommand(AiQueue::aiPlayAnimBs(gesture.animation, BodyState(mob->busyBodyState)));
        }
      }
    npc.setStateTime(0);
    return;
    }

  if(const auto* point = activity.point) {
    bool resetTimer = point->timed();
    if(!point->gestures.empty()) {
      const int32_t range = point->rollRange > 0 ? point->rollRange : int32_t(point->gestures.size());
      const int32_t roll  = draw(range);
      if(cb.onPointRoll)
        cb.onPointRoll(npc, point->form, roll);
      const size_t idx = size_t(std::clamp<int32_t>(roll, 0, int32_t(point->gestures.size()) - 1));
      const auto& gesture = point->gestures[idx];
      if(!gesture.animation.empty())
        npc.pushActivityCommand(AiQueue::aiPlayAnim(gesture.animation));
      resetTimer = gesture.resetTimer;
      }
    if(point->portal && point->portal->rollRange > 0) {
      const int32_t pRoll = draw(point->portal->rollRange);
      if(cb.onPortal)
        cb.onPortal(npc, *point->portal, pRoll);
      }
    if(resetTimer || point->gestures.empty())
      npc.setStateTime(0);
    }
  }

} // namespace modkit
