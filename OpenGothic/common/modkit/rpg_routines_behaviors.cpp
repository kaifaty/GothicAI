#include "rpg_routines.h"

#include "game/gamehost.h"
#include "game/gamerules.h"
#include "game/npcactivityhost.h"
#include "modkit/rpg_npc_util.h"
#include "world/aiqueue.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>

namespace modkit {
namespace {

constexpr int32_t kLoopContinue = 0;
constexpr int32_t kLoopEnd      = 1;
constexpr int32_t kPositionStageAivar = 19;
constexpr int32_t kInPose = 0, kNeedsPose = 1, kWalkingToPost = 2;
constexpr int32_t kApproachDistance = 500;
constexpr std::string_view kBedScheme = "BEDHIGH";

using Phase = ActivityDefinitions::Phase;

using detail::distBetween;
using detail::hasBodyState;
using detail::rollRng;

std::pair<std::string_view, Phase> splitPhaseName(std::string_view name) noexcept {
  if(name.ends_with("_LOOP"))
    return {name.substr(0, name.size() - 5), Phase::Loop};
  if(name.ends_with("_END"))
    return {name.substr(0, name.size() - 4), Phase::End};
  return {name, Phase::Init};
  }

std::optional<size_t> lookupItem(World& world, std::string_view sym, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.findItemId)
    return cb.findItemId(sym);
  return world.rules().findItemInstance(sym);
  }

Npc* resolveHero(World& world, const RpgRoutineRuntime::CallContext& ctx) {
  return ctx.heroActor != nullptr ? ctx.heroActor : world.player();
  }

void defaultResetRoutineNpc(Npc& npc, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.resetRoutineNpc) {
    cb.resetRoutineNpc(npc);
    return;
    }
  if(npc.lookAtTarget() != nullptr)
    npc.aiPush(AiQueue::aiStopLookAt());
  npc.aiPush(AiQueue::aiRemoveWeapon());
  }

void applyPerceptionPreset(World& world, Npc& npc, std::string_view preset, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.perceptionHelperNpc)
    cb.perceptionHelperNpc(world, npc, preset);
  else if(cb.perceptionHelper)
    cb.perceptionHelper(preset);
  }

void setRuleIntWithSuffix(const RpgRoutineRuntime::RunCallbacks& cb, std::string_view prefix,
                          std::string_view suffix, int32_t value) {
  if(!cb.setRuleInt)
    return;
  char buf[96];
  const size_t total = prefix.size() + suffix.size();
  if(total <= sizeof(buf)) {
    std::memcpy(buf, prefix.data(), prefix.size());
    std::memcpy(buf + prefix.size(), suffix.data(), suffix.size());
    cb.setRuleInt(std::string_view(buf, total), value);
    return;
    }
  std::string key;
  key.reserve(total);
  key.append(prefix);
  key.append(suffix);
  cb.setRuleInt(key, value);
  }

bool isMonsterExpired(World& world, Npc& npc, std::string_view stateName,
                      const RpgRoutineRuntime::RunCallbacks& cb, const RpgRoutineRuntime::CallContext& ctx) {
  if(cb.endMonsterRoutine)
    return cb.endMonsterRoutine(npc, stateName);
  if(ctx.endMonsterRoutine != nullptr)
    return ctx.endMonsterRoutine(ctx.endMonsterUser, world, npc, stateName);
  return false;
  }

RpgRoutineRuntime::CallContext makeContextFromCallbacks(const RpgRoutineRuntime::RunCallbacks& cb) noexcept {
  return RpgRoutineRuntime::CallContext{cb.otherActor, nullptr, cb.heroActor, nullptr, nullptr};
  }

void enablePerception(World& world, Npc& npc, PercType perc, std::string_view callback,
                      const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.enablePerc) {
    cb.enablePerc(npc, perc, callback);
    return;
    }
  if(const ScriptFn fn = world.rules().findFunction(callback); fn.isValid())
    npc.setPerceptionEnable(perc, fn.ptr);
  }

// --- Item routines table (10 states matching G2 gamescript_itemroutines.cpp) ---

enum class ItemKind : uint8_t { HoldItem, Brush, Eat, Drink, Joint, Spit, Wash, Hammer };

struct ItemRoutineSpec final {
  std::string_view state;
  std::string_view point;
  ItemKind         kind;
  int32_t          enterState;
  int32_t          timerSeconds = -1;
  };

constexpr ItemRoutineSpec kItemRoutines[] = {
  {"ZS_PLAY_LUTE",      "STAND", ItemKind::HoldItem, 1, -1},
  {"ZS_RAKE_FP",        "PICK",  ItemKind::HoldItem, 1, -1},
  {"ZS_SMOKE_JOINT",    "STAND", ItemKind::Joint,    0,  5},
  {"ZS_SPIT_FIRE",      "STAND", ItemKind::Spit,     0, 10},
  {"ZS_STAND_DRINKING", "STAND", ItemKind::Drink,    0,  7},
  {"ZS_STAND_EATING",   "STAND", ItemKind::Eat,      0,  5},
  {"ZS_STAND_SWEEPING", "SWEEP", ItemKind::HoldItem, 1, -1},
  {"ZS_SWEEP_FP",       "SWEEP", ItemKind::Brush,    1, -1},
  {"ZS_WASH_FP",        "WASH",  ItemKind::Wash,     0, -1},
  {"ZS_GUARD_HAMMER",   "STAND", ItemKind::Hammer,   0,  5},
  };

// --- Point routines table (9 states matching G2 gamescript_pointroutines.cpp) ---

enum class PointKind : uint8_t {
  GuardPassage, Pick, PracticeMagic, PracticeSword, Pray, PrayIdol, PraySleeper, Study, Bandit, Unknown
  };

PointKind classifyPointRoutine(std::string_view base) noexcept {
  if(base == "ZS_GUARD_PASSAGE")   return PointKind::GuardPassage;
  if(base == "ZS_PICK_FP")         return PointKind::Pick;
  if(base == "ZS_PRACTICE_MAGIC")  return PointKind::PracticeMagic;
  if(base == "ZS_PRACTICE_SWORD")  return PointKind::PracticeSword;
  if(base == "ZS_PRAY_INNOS_FP")   return PointKind::Pray;
  if(base == "ZS_PRAY_SLEEPER")    return PointKind::PrayIdol;
  if(base == "ZS_PRAY_SLEEPER_FP") return PointKind::PraySleeper;
  if(base == "ZS_STUDY_WP")        return PointKind::Study;
  if(base == "ZS_BANDIT")          return PointKind::Bandit;
  return PointKind::Unknown;
  }

} // namespace

bool RpgRoutineRuntime::runItemBehavior(World& world, Npc& npc, std::string_view phaseName,
                                        int& result, const RunCallbacks& cb) {
  return runItemBehavior(world, npc, phaseName, result, cb, makeContextFromCallbacks(cb));
  }

bool RpgRoutineRuntime::runItemBehavior(World& world, Npc& npc, std::string_view phaseName,
                                        int& result, const RunCallbacks& cb, const CallContext& ctx) {
  (void)ctx;
  const auto [base, phase] = splitPhaseName(phaseName);
  const auto it = std::ranges::find(kItemRoutines, base, &ItemRoutineSpec::state);
  if(it == std::end(kItemRoutines))
    return false;

  const auto& a = *it;
  const auto& rb = world.contentRegistry().rules().routineBehavior;
  const auto prop = rb.props.find(base);
  if((a.kind == ItemKind::Eat && rb.foods.empty()) ||
     (a.kind != ItemKind::Eat && a.kind != ItemKind::Wash && a.kind != ItemKind::Hammer && prop == rb.props.end()))
    return false;
  const auto& slots = world.contentRegistry().rules().aivarSlots;
  const size_t stageSlot      = AivarSlotsDef::clampSlot(slots.positionStage, size_t(kPositionStageAivar));
  const size_t foodChoiceSlot = AivarSlotsDef::clampSlot(slots.foodChoice, 18); // AIV_Food (saved in NPC record)
  int32_t stage               = npc.aivar(stageSlot);
  const auto setStage         = [&](int32_t v) {
    stage = v;
    npc.setAivar(stageSlot, v);
    };
  const int32_t foodChoice    = npc.handle().aivar[foodChoiceSlot];
  constexpr int32_t held = 0, enter = 1, walking = 2;

  // The saved index, not a new random draw, selects both the prop and its animation.
  const auto* food = a.kind == ItemKind::Eat && foodChoice >= 0 && size_t(foodChoice) < rb.foods.size()
                   ? &rb.foods[size_t(foodChoice)] : nullptr;
  const auto itemName = [&]() -> std::string_view {
    if(food)
      return food->item;
    return prop == rb.props.end() ? std::string_view{} : std::string_view(prop->second);
    };
  const auto use = [&](std::string_view sym, int32_t state) {
    if(const auto id = lookupItem(world, sym, cb))
      npc.aiPush(AiQueue::aiUseItemToState(int32_t(*id), state));
    };
  const auto animate = [&](std::string_view animation) {
    npc.aiPush(AiQueue::aiPlayAnimBs(animation, BS_ITEMINTERACT));
    };
  const auto roll = [&](uint32_t bound) -> uint32_t {
    const uint32_t value = rollRng(world, npc, bound, cb);
    setRuleIntWithSuffix(cb, phaseName, ".RANDOM", int32_t(value));
    return value;
    };

  result = kLoopContinue;
  if(phase == Phase::Init) {
    const auto ensureItem = [&](std::string_view sym) {
      if(const auto id = lookupItem(world, sym, cb); id && npc.itemCount(*id) == 0) {
        Item* added = npc.addItem(*id, 1);
        if(cb.storeItem)
          cb.storeItem(added);
        }
      };
    struct InitEnv final { World& w; Npc& n; const RunCallbacks& cb; } initEnv{world, npc, cb};
    NpcActivityHost host(world, npc, [p = &initEnv](std::string_view) {
      applyPerceptionPreset(p->w, p->n, "PERCEPTION_SET_NORMAL", p->cb);
      });
    ActivityDefinitions::resetForActivity(host, "PERCEPTION_SET_NORMAL");
    host.setWalkMode(1);
    const auto& wp = npc.waypointName();
    if(a.kind == ItemKind::Brush ? host.nearestWaypoint() != wp : host.distanceToWaypoint(wp) > kApproachDistance)
      host.gotoWaypoint(wp);
    if(a.kind == ItemKind::Eat) {
      setStage(enter);
      const auto choice = roll(uint32_t(rb.foods.size()));
      ensureItem(rb.foods[choice].item);
      npc.mutableHandle().aivar[foodChoiceSlot] = int32_t(choice);
      } else {
      if(prop != rb.props.end())
        ensureItem(prop->second);
      if(a.kind != ItemKind::Brush && a.kind != ItemKind::Spit)
        setStage(enter);
      }
    return true;
    }

  if(phase == Phase::End) {
    if(a.kind == ItemKind::Wash)
      npc.aiPush(AiQueue::aiPlayAnim("T_WASH_2_STAND"));
    else if(a.kind == ItemKind::Hammer)
      npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_2_STAND"));
    else {
      if(a.kind == ItemKind::Eat && !rb.foodEndGesture.empty())
        animate(rb.foodEndGesture);
      if(const auto item = itemName(); !item.empty())
        use(item, -1);
      }
    return true;
    }

  const bool onPoint = (a.kind != ItemKind::Spit) && npc.isOnFreePoint(a.point);
  if(onPoint) {
    npc.aiPush(AiQueue::aiAlignToFp());
    if(stage == walking)
      setStage(enter);
    } else if(const auto* point = world.findFreePoint(npc, a.point)) {
    npc.aiPush(AiQueue::aiGoToPoint(*point));
    if(a.kind != ItemKind::Spit)
      npc.aiPush(AiQueue::aiStandup());
    npc.aiPush(AiQueue::aiAlignToFp());
    if(a.kind != ItemKind::Spit)
      setStage(walking);
    } else {
    npc.aiPush(AiQueue::aiAlignToWp());
    if(a.kind != ItemKind::Spit && stage == walking)
      setStage(enter);
    }

  if(a.kind != ItemKind::Spit && stage == enter) {
    if(a.kind == ItemKind::Wash) {
      if(onPoint) {
        npc.aiPush(AiQueue::aiAlignToFp());
        npc.aiPush(AiQueue::aiStandup());
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_WASH"));
        setStage(held);
        }
      } else if(a.kind == ItemKind::Hammer) {
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
      setStage(held);
      } else if(const auto item = itemName(); !item.empty()) {
      use(item, a.enterState);
      if(food && !food->enterGesture.empty())
        animate(food->enterGesture);
      setStage(held);
      }
    }

  if(a.kind == ItemKind::Hammer) {
    const auto& sanctumWp = rb.sanctumWaypoint;
    const auto& sanctumItem = rb.sanctumItem;
    const auto& sanctumFp = rb.sanctumFreepoint;
    if(!sanctumWp.empty() && !sanctumItem.empty() && !sanctumFp.empty() &&
       NpcEngineCalls::distanceToWaypoint(world, npc, sanctumWp) <= kApproachDistance) {
      if(const auto hammer = lookupItem(world, sanctumItem, cb)) {
        if(npc.itemCount(*hammer) == 1) {
          npc.delItem(*hammer, 1);
          if(cb.insertItem)
            cb.insertItem(int32_t(*hammer), sanctumFp);
          else
            world.addItem(*hammer, sanctumFp);
          }
        }
      }
    }

  if(a.timerSeconds < 0 || (a.kind != ItemKind::Spit && stage != held) ||
     int32_t(npc.stateTime() / 1000) <= a.timerSeconds)
    return true;

  switch(a.kind) {
    case ItemKind::Eat:
      if(food)
        animate(food->gesture);
      break;
    case ItemKind::Drink: {
      const auto value = roll(10);
      if(value == 0)
        animate("T_POTION_RANDOM_3");
      animate("T_POTION_RANDOM_1");
      if(value == 1)
        animate("T_POTION_RANDOM_2");
      break;
      }
    case ItemKind::Joint:
      animate("T_JOINT_RANDOM_1");
      break;
    case ItemKind::Spit:
      use(itemName(), 5);
      use(itemName(), 0);
      break;
    case ItemKind::Hammer:
      if(roll(10) == 0)
        npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_LOOKAROUND"));
      break;
    default:
      break;
    }
  npc.setStateTime(0);
  return true;
  }

bool RpgRoutineRuntime::runPointBehavior(World& world, Npc& npc, std::string_view phaseName,
                                         int& result, const RunCallbacks& cb, bool imported) {
  return runPointBehavior(world, npc, phaseName, result, cb, makeContextFromCallbacks(cb), imported);
  }

bool RpgRoutineRuntime::runPointBehavior(World& world, Npc& npc, std::string_view phaseName,
                                         int& result, const RunCallbacks& cb, const CallContext& ctx, bool imported) {
  const auto [base, phase] = splitPhaseName(phaseName);
  const PointKind kind = classifyPointRoutine(base);
  if(kind == PointKind::Unknown)
    return false;

  result = kLoopContinue;
  const auto& slots = world.contentRegistry().rules().aivarSlots;
  const size_t stageSlot = AivarSlotsDef::clampSlot(slots.positionStage, size_t(kPositionStageAivar));
  int32_t stage = npc.aivar(stageSlot);
  const auto setStage = [&](int32_t v) {
    stage = v;
    npc.setAivar(stageSlot, v);
    };
  const auto gotoWaypoint = [&] {
    NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
    };
  const auto awayFromWaypoint = [&] {
    return NpcEngineCalls::distanceToWaypoint(world, npc, npc.waypointName()) > kApproachDistance;
    };
  const auto awayFromHero = [&] {
    return distBetween(npc, resolveHero(world, ctx)) > kApproachDistance;
    };
  const auto stopLookAt = [&] {
    if(npc.lookAtTarget() != nullptr)
      npc.aiPush(AiQueue::aiStopLookAt());
    };

  if(kind == PointKind::Bandit) {
    if(phase == Phase::Init) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
      defaultResetRoutineNpc(npc, cb);
      NpcEngineCalls::setWalkMode(npc, 1);
      if(awayFromWaypoint())
        gotoWaypoint();
      setStage(kNeedsPose);
      return true;
      }
    if(phase == Phase::Loop && stage == kNeedsPose) {
      if(const auto* fire = world.findFreePoint(npc, "CAMPFIRE"); fire != nullptr && !npc.isOnFreePoint("CAMPFIRE")) {
        npc.aiPush(AiQueue::aiGoToPoint(*fire));
        npc.aiPush(AiQueue::aiAlignToFp());
        npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_SIT", BS_SIT));
        } else if(const auto* stand = world.findFreePoint(npc, "STAND"); stand != nullptr && !npc.isOnFreePoint("STAND")) {
        npc.aiPush(AiQueue::aiGoToPoint(*stand));
        npc.aiPush(AiQueue::aiAlignToFp());
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
        } else {
        npc.aiPush(AiQueue::aiAlignToWp());
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
        }
      setStage(kInPose);
      }
    const bool seated = hasBodyState(npc, BS_SIT);
    if(phase == Phase::End) {
      if(seated)
        npc.aiPush(AiQueue::aiPlayAnimBs("T_SIT_2_STAND", BS_STAND));
      else
        npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_2_STAND"));
      return true;
      }
    if(!seated && stage == kInPose && int32_t(npc.stateTime() / 1000) > 5) {
      const auto roll = int32_t(rollRng(world, npc, 3, cb));
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_BANDIT_LOOP.RANDOM", roll);
      if(roll == 0)
        npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_LOOKAROUND"));
      npc.setStateTime(0);
      }
    return true;
    }

  if(phase == Phase::Init) {
    applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
    defaultResetRoutineNpc(npc, cb);
    if(kind == PointKind::GuardPassage) {
      npc.setPerceptionTime(100);
      npc.aiPush(AiQueue::aiStandup());
      }
    NpcEngineCalls::setWalkMode(npc, 1);
    const bool walk = (kind == PointKind::PrayIdol)
                        ? (NpcEngineCalls::nearestWaypoint(world, npc) != npc.waypointName())
                        : (kind == PointKind::GuardPassage || kind == PointKind::Study || awayFromWaypoint());
    if(walk)
      gotoWaypoint();
    if(kind == PointKind::Study || (kind == PointKind::PracticeSword && walk) ||
       (kind == PointKind::GuardPassage && awayFromHero()))
      npc.aiPush(AiQueue::aiAlignToWp());
    if(kind == PointKind::PracticeSword)
      npc.aiPush(AiQueue::aiEquipBestMeleeWeapon());
    // Imported magic routines inherit the previous stage, which affects RNG timing.
    if(kind == PointKind::PracticeSword || kind == PointKind::Study || (kind == PointKind::PracticeMagic && !imported))
      setStage(kNeedsPose);
    return true;
    }

  if(phase == Phase::End) {
    if(kind == PointKind::PracticeSword) {
      npc.aiPush(AiQueue::aiStandup());
      npc.aiPush(AiQueue::aiRemoveWeapon());
      } else if(kind == PointKind::Pray || kind == PointKind::PraySleeper) {
      if(kind == PointKind::Pray)
        npc.stopAnim("T_PRAY_RANDOM");
      npc.aiPush(AiQueue::aiPlayAnim("T_PRAY_2_STAND"));
      } else if(kind == PointKind::PrayIdol) {
      npc.aiPush(AiQueue::aiUseMob("IDOL", -1));
      } else if(kind == PointKind::Study) {
      if(const auto scroll = lookupItem(world, "FAKESCROLL_ADDON", cb)) {
        if(ctx.otherActor != nullptr) {
          const auto count = ctx.otherActor->itemCount(*scroll);
          if(count > 0)
            npc.delItem(*scroll, uint32_t(count));
          }
        }
      }
    return true;
    }

  const auto seconds = int32_t(npc.stateTime() / 1000);
  const auto gotoAndAlign = [&](const WayPoint& point) {
    npc.aiPush(AiQueue::aiGoToPoint(point));
    npc.aiPush(AiQueue::aiStandup());
    npc.aiPush(AiQueue::aiAlignToFp());
    };

  switch(kind) {
    case PointKind::GuardPassage:
      if(seconds >= 3 && awayFromHero()) {
        npc.aiPush(AiQueue::aiAlignToWp());
        npc.setStateTime(0);
        }
      break;
    case PointKind::Pick: {
      const bool move = rollRng(world, npc, 2, cb) != 0;
      const bool onPoint = npc.isOnFreePoint("PICK");
      if(seconds >= 7 && onPoint) {
        if(move && world.findFreePoint(npc, "PICK") != nullptr)
          npc.aiPush(AiQueue::aiGoToNextFp("PICK"));
        npc.aiPush(AiQueue::aiPlayAnim("T_PLUNDER"));
        if(move)
          npc.setStateTime(0);
        }
      if(seconds >= 7)
        NpcEngineCalls::setWalkMode(npc, 1);
      if(!onPoint) {
        if(const auto* point = world.findFreePoint(npc, "PICK"))
          npc.aiPush(AiQueue::aiGoToPoint(*point));
        }
      break;
      }
    case PointKind::PracticeMagic: {
      if(npc.isOnFreePoint("STAND")) {
        npc.aiPush(AiQueue::aiAlignToFp());
        if(stage == kWalkingToPost)
          setStage(kNeedsPose);
        } else if(const auto* point = world.findFreePoint(npc, "STAND")) {
        gotoAndAlign(*point);
        setStage(kWalkingToPost);
        } else {
        npc.aiPush(AiQueue::aiAlignToWp());
        if(stage == kWalkingToPost)
          setStage(kNeedsPose);
        }
      if(stage == kNeedsPose && seconds > 7) {
        const auto roll = int32_t(rollRng(world, npc, 100, cb));
        if(cb.setRuleInt)
          cb.setRuleInt("ZS_PRACTICE_MAGIC_LOOP.ZUFALL", roll);
        for(const auto& [max, animation] : world.contentRegistry().rules().routineBehavior.practiceGestures) {
          if(roll <= max) {
            npc.aiPush(AiQueue::aiPlayAnim(animation));
            break;
            }
          }
        npc.setStateTime(0);
        }
      break;
      }
    case PointKind::PracticeSword:
      if(stage == kNeedsPose) {
        const auto& props = world.contentRegistry().rules().routineBehavior.props;
        if(auto prop = props.find(base); prop != props.end() && npc.currentMeleeWeapon() == nullptr) {
          if(const auto weapon = lookupItem(world, prop->second, cb)) {
            Item* added = npc.addItem(*weapon, 1);
            if(cb.storeItem)
              cb.storeItem(added);
            npc.aiPush(AiQueue::aiEquipBestMeleeWeapon());
            }
          }
        npc.aiPush(AiQueue::aiReadyMeleeWeapon());
        setStage(kInPose);
        }
      npc.aiPush(AiQueue::aiPlayAnim("T_1HSFREE"));
      gotoWaypoint();
      npc.aiPush(AiQueue::aiAlignToWp());
      break;
    case PointKind::PrayIdol: {
      const bool available = world.availableMob(npc, "IDOL") != nullptr;
      const bool occupied  = hasBodyState(npc, BS_MOBINTERACT_INTERRUPT);
      if(available && !occupied)
        npc.aiPush(AiQueue::aiUseMob("IDOL", 1));
      break;
      }
    case PointKind::Pray:
    case PointKind::PraySleeper:
      if(npc.isOnFreePoint("PRAY")) {
        if(hasBodyState(npc, BS_SIT))
          npc.aiPush(AiQueue::aiPlayAnimBs("T_PRAY_RANDOM", BS_SIT));
        else {
          if(kind == PointKind::Pray)
            npc.aiPush(AiQueue::aiAlignToFp());
          npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_PRAY", BS_SIT));
          }
        } else if(const auto* point = world.findFreePoint(npc, "PRAY")) {
        gotoAndAlign(*point);
        }
      break;
    case PointKind::Study: {
      const int32_t prevRandy = cb.getRuleInt ? cb.getRuleInt("ZS_STUDY_WP_LOOP.RANDY") : 0;
      const int32_t deadline  = 25 + prevRandy;
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_STUDY_WP_LOOP.RANDYSTATETIME", deadline);
      const int32_t roll = int32_t(rollRng(world, npc, 10, cb));
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_STUDY_WP_LOOP.RANDY", roll);
      const int32_t eventRoll = int32_t(rollRng(world, npc, 100, cb));
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_STUDY_WP_LOOP.EVENTRANDY", eventRoll);
      const int32_t wait = 5 + roll;
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_STUDY_WP_LOOP.WAIT", wait);
      if(cb.setRuleFloat)
        cb.setRuleFloat("ZS_STUDY_WP_LOOP.WAITTIME", float(wait));
      if(awayFromWaypoint()) {
        gotoWaypoint();
        npc.aiPush(AiQueue::aiAlignToWp());
        }
      if(seconds >= deadline) {
        if(hasBodyState(npc, BS_SIT)) {
          npc.aiPush(AiQueue::aiStandup());
          if(Npc* hero = resolveHero(world, ctx))
            npc.aiPush(AiQueue::aiTurnToNpc(hero));
          }
        npc.aiPush(AiQueue::aiRemoveWeapon());
        constexpr std::array<std::string_view, 3> poses = {
          "T_LGUARD_SCRATCH", "T_LGUARD_STRETCH", "T_LGUARD_CHANGELEG",
          };
        if(roll < int32_t(poses.size())) {
          npc.aiPush(AiQueue::aiPlayAnim(poses[size_t(roll)]));
          } else if(roll > 3) {
          npc.aiPush(AiQueue::aiPlayAnim("T_LGUARD_2_STAND"));
          setStage(kNeedsPose);
          if(const auto scroll = lookupItem(world, "FAKESCROLL_ADDON", cb)) {
            if(npc.itemCount(*scroll) == 0) {
              Item* added = npc.addItem(*scroll, 1);
              if(cb.storeItem)
                cb.storeItem(added);
              }
            stopLookAt();
            npc.aiPush(AiQueue::aiUseItemToState(int32_t(*scroll), 1));
            npc.aiPush(AiQueue::aiWait(uint64_t(wait) * 1000u));
            npc.aiPush(AiQueue::aiUseItemToState(int32_t(*scroll), -1));
            }
          npc.setStateTime(0);
          const int32_t ravenDead = cb.getRuleInt ? cb.getRuleInt("RAVENISDEAD") : 1;
          constexpr int32_t kGilKdw = 14;
          if(ravenDead == 0 && npc.handle().guild == kGilKdw &&
             ((cb.currentWorldIndex == 4 && eventRoll == 1) ||
              (cb.currentWorldIndex == 1 && eventRoll < 5))) {
            if(cb.portalEarthquake)
              cb.portalEarthquake(npc);
            }
          }
        }
      if(stage == kNeedsPose) {
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_LGUARD"));
        setStage(kInPose);
        }
      break;
      }
    case PointKind::Bandit:
    case PointKind::Unknown:
      return false;
    }
  return true;
  }

bool RpgRoutineRuntime::runMovementBehavior(World& world, Npc& npc, std::string_view phaseName,
                                            int& result, const RunCallbacks& cb) {
  return runMovementBehavior(world, npc, phaseName, result, cb, makeContextFromCallbacks(cb));
  }

bool RpgRoutineRuntime::runMovementBehavior(World& world, Npc& npc, std::string_view phaseName,
                                            int& result, const RunCallbacks& cb, const CallContext& ctx) {
  auto resetWeaponLook = [&] {
    if(npc.lookAtTarget() != nullptr)
      npc.aiPush(AiQueue::aiStopLookAt());
    npc.aiPush(AiQueue::aiRemoveWeapon());
    };
  auto goToWaypoint = [&] {
    NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
    };

  if(phaseName == "ZS_GOTOBED" || phaseName == "ZS_GOTOBED_DEEP") {
    applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
    defaultResetRoutineNpc(npc, cb);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
    if(NpcEngineCalls::nearestWaypoint(world, npc) != npc.waypointName())
      goToWaypoint();
    const char* sleepName = (phaseName == "ZS_GOTOBED_DEEP") ? "ZS_SLEEP_DEEP" : "ZS_SLEEP";
    if(const ScriptFn sleepFn = world.rules().findFunction(sleepName); sleepFn.isValid())
      npc.aiPush(AiQueue::aiStartState(sleepFn, 0, ctx.otherActor, nullptr, ""));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_SLEEP" || phaseName == "ZS_SLEEP_DEEP") {
    if(phaseName == "ZS_SLEEP")
      enablePerception(world, npc, PERC_ASSESSQUIETSOUND, "B_ASSESSQUIETSOUND", cb);
    enablePerception(world, npc, PERC_ASSESSDAMAGE, "B_ASSESSDAMAGE", cb);
    enablePerception(world, npc, PERC_ASSESSTALK, "B_ASSESSSLEEPTALK", cb);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_SLEEP_END" || phaseName == "ZS_SLEEP_DEEP_END") {
    const bool inPlayerRoom = cb.isInPlayersRoom ? cb.isInPlayersRoom(npc) : false;
    if(!inPlayerRoom && cb.saySvm)
      cb.saySvm(npc, &npc, "$AWAKE");
    npc.aiPush(AiQueue::aiUseMob(kBedScheme, -1));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_SLEEP_LOOP" || phaseName == "ZS_SLEEP_DEEP_LOOP") {
    result = kLoopContinue;
    if(hasBodyState(npc, BS_LIE))
      return true;
    if(world.availableMob(npc, kBedScheme) != nullptr) {
      npc.aiPush(AiQueue::aiUseMob(kBedScheme, 1));
      return true;
      }
    Npc* hero = resolveHero(world, ctx);
    const int32_t dist = distBetween(npc, hero);
    const bool lyingHero = (hero != nullptr) && hasBodyState(*hero, BS_LIE);
    const int32_t commented = cb.getRuleInt ? cb.getRuleInt("PLAYER_GETOUTOFMYBEDCOMMENT") : 1;
    if(dist <= kApproachDistance && lyingHero && commented == 0) {
      if(hero != nullptr)
        npc.aiPush(AiQueue::aiTurnToNpc(hero));
      if(cb.saySvm)
        cb.saySvm(npc, ctx.otherActor, "$GETOUTOFMYBED");
      if(cb.setRuleInt)
        cb.setRuleInt("PLAYER_GETOUTOFMYBEDCOMMENT", 1);
      }
    return true;
    }

  if(phaseName == "ZS_FLEETOWP" || phaseName == "ZS_RUNTOWP") {
    applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
    resetWeaponLook();
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    if(phaseName == "ZS_FLEETOWP") {
      if(cb.applyOverlay)
        cb.applyOverlay(npc, "HUMANS_FLEE.MDS");
      else
        npc.addOverlay("HUMANS_FLEE.MDS", 0);
      }
    if(NpcEngineCalls::distanceToWaypoint(world, npc, npc.waypointName()) > kApproachDistance)
      goToWaypoint();
    npc.aiPush(AiQueue::aiAlignToWp());
    npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_FLEETOWP_LOOP" || phaseName == "ZS_RUNTOWP_LOOP") {
    if(npc.stateTime() / 1000 > 5) {
      const auto roll = int32_t(rollRng(world, npc, 2, cb));
      setRuleIntWithSuffix(cb, phaseName, ".RANDOM", roll);
      if(roll == 0)
        npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_LOOKAROUND"));
      npc.setStateTime(0);
      }
    result = kLoopContinue;
    return true;
    }

  if(phaseName == "ZS_FOLLOW_PLAYER" || phaseName == "ZS_GUIDE_PLAYER") {
    const bool following = (phaseName == "ZS_FOLLOW_PLAYER");
    if(!following) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_MINIMAL", cb);
      resetWeaponLook();
      }
    npc.setSenses(int32_t(SensesBit::SENSE_SEE) | int32_t(SensesBit::SENSE_HEAR) | int32_t(SensesBit::SENSE_SMELL));
    npc.setSensesRange(2000);
    npc.setPerceptionTime(following ? 300 : 1000);
    if(following)
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_MINIMAL", cb);
    enablePerception(world, npc, PERC_ASSESSPLAYER, following ? "B_ASSESSFOLLOWPLAYER" : "B_ASSESSGUIDEPLAYER", cb);
    enablePerception(world, npc, PERC_ASSESSENEMY, "B_ASSESSENEMY", cb);
    enablePerception(world, npc, PERC_ASSESSTALK, "B_ASSESSTALK", cb);
    enablePerception(world, npc, PERC_MOVEMOB, "B_MOVEMOB", cb);
    enablePerception(world, npc, PERC_ASSESSFIGHTSOUND, following ? "B_ASSESSFOLLOWFIGHTSOUND" : "B_ASSESSGUIDEFIGHTSOUND", cb);
    if(following) {
      resetWeaponLook();
      npc.aiPush(AiQueue::aiStandup());
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
      if(npc.handle().aivar[80] == 0)
        npc.mutableHandle().aivar[80] = 500;
      }
    result = 0;
    return true;
    }
  if(phaseName == "ZS_FOLLOW_PLAYER_LOOP") {
    Npc* hero = resolveHero(world, ctx);
    const auto turnWhenDue = [&] {
      if(hero != nullptr && npc.stateTime() / 1000 > 1) {
        npc.aiPush(AiQueue::aiTurnToNpc(hero));
        npc.setStateTime(0);
        }
      };
    if(distBetween(npc, hero) <= npc.handle().aivar[80]) {
      turnWhenDue();
      } else if(hero != nullptr) {
      if(!hasBodyState(npc, BS_SWIM))
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
      npc.aiPush(AiQueue::aiGoToNpc(hero));
      const auto& slots = world.contentRegistry().rules().aivarSlots;
      npc.setAivar(AivarSlotsDef::clampSlot(slots.positionStage, size_t(kPositionStageAivar)), 0);
      }
    result = kLoopContinue;
    return true;
    }
  if(phaseName == "ZS_GUIDE_PLAYER_LOOP") {
    Npc* hero = resolveHero(world, ctx);
    const int32_t selfDist = NpcEngineCalls::distanceToWaypoint(world, npc, npc.waypointName());
    const int32_t heroDist = (hero != nullptr)
                               ? NpcEngineCalls::distanceToWaypoint(world, *hero, npc.waypointName())
                               : std::numeric_limits<int32_t>::max();
    if(selfDist < heroDist && distBetween(npc, hero) > 800) {
      if(cb.guidePlayerAssessment)
        cb.guidePlayerAssessment();
      else if(hero != nullptr)
        npc.aiPush(AiQueue::aiTurnToNpc(hero));
      } else if(selfDist > 300) {
      if(!hasBodyState(npc, BS_SWIM))
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
      goToWaypoint();
      } else if(hero != nullptr) {
      npc.aiPush(AiQueue::aiTurnToNpc(hero));
      }
    result = kLoopContinue;
    return true;
    }
  if(phaseName == "ZS_FLEETOWP_END" || phaseName == "ZS_RUNTOWP_END" ||
     phaseName == "ZS_FOLLOW_PLAYER_END" || phaseName == "ZS_GUIDE_PLAYER_END") {
    result = 0;
    return true;
    }
  return false;
  }

bool RpgRoutineRuntime::runRoamBehavior(World& world, Npc& npc, std::string_view phaseName,
                                        int& result, const RunCallbacks& cb) {
  return runRoamBehavior(world, npc, phaseName, result, cb, makeContextFromCallbacks(cb));
  }

bool RpgRoutineRuntime::runRoamBehavior(World& world, Npc& npc, std::string_view phaseName,
                                        int& result, const RunCallbacks& cb, const CallContext& ctx) {
  constexpr std::string_view freePoint = "FP_ROAM";
  constexpr std::string_view campfire  = "FP_CAMPFIRE";
  constexpr int32_t inPosition = 0, outOfPosition = 1;
  constexpr std::array<std::string_view, 3> roamGestures = {"R_ROAM1", "R_ROAM2", "R_ROAM3"};

  const auto& slots = world.contentRegistry().rules().aivarSlots;
  const size_t stageSlot = AivarSlotsDef::clampSlot(slots.positionStage, size_t(kPositionStageAivar));
  int32_t stage = npc.aivar(stageSlot);
  const auto setStage = [&](int32_t v) {
    stage = v;
    npc.setAivar(stageSlot, v);
    };
  const auto goToPoint = [&](std::string_view pt) {
    if(const auto* point = world.findFreePoint(npc, pt))
      npc.aiPush(AiQueue::aiGoToPoint(*point));
    };
  const auto beginMonster = [&](bool desync, WalkBit mode) {
    if(cb.beginMonsterRoutine) {
      cb.beginMonsterRoutine(npc, desync, mode);
      return;
      }
    npc.aiPush(AiQueue::aiSetWalkMode(mode));
    if(desync) {
      const uint32_t delay = rollRng(world, npc, 1000, cb);
      if(cb.setRuleInt)
        cb.setRuleInt("B_MM_DESYNCHRONIZE.MSEC", int32_t(delay));
      npc.aiPush(AiQueue::aiWait(delay));
      }
    const auto& wp = npc.waypointName();
    if(!wp.empty() && NpcEngineCalls::nearestWaypoint(world, npc) != wp)
      NpcEngineCalls::gotoWaypoint(world, npc, wp);
    };

  result = kLoopContinue;
  if(phaseName == "ZS_GOLEMDOWN") {
    npc.setSenses(int32_t(SensesBit::SENSE_SMELL));
    npc.setSensesRange(2000);
    npc.setPerceptionTime(1000);
    enablePerception(world, npc, PERC_ASSESSPLAYER, "B_GOLEMRISE", cb);
    setStage(1);
    result = 0;
    return true;
    }
  if(phaseName == "ZS_GOLEMDOWN_LOOP") {
    if(stage == 1) {
      npc.aiPush(AiQueue::aiPlayAnim("T_DEAD"));
      setStage(0);
      }
    return true;
    }
  if(phaseName == "ZS_GOLEMDOWN_END") {
    result = 0;
    return true;
    }

  if(phaseName == "ZS_PAL_ZOMBIE") {
    npc.setSenses(int32_t(SensesBit::SENSE_SMELL));
    npc.setSensesRange(2000);
    npc.setPerceptionTime(1000);
    enablePerception(world, npc, PERC_ASSESSPLAYER, "B_PAL_ZOMBIE_RISE", cb);
    setStage(1);
    result = 0;
    return true;
    }
  if(phaseName == "ZS_PAL_ZOMBIE_LOOP") {
    if(stage == 1) {
      npc.aiPush(AiQueue::aiPlayAnim("T_DOWN"));
      setStage(0);
      }
    return true;
    }
  if(phaseName == "ZS_PAL_ZOMBIE_END") {
    result = 0;
    return true;
    }

  if(phaseName == "ZS_MM_RTN_SLEEP") {
    enablePerception(world, npc, PERC_ASSESSMAGIC,       "B_ASSESSMAGIC",                cb);
    enablePerception(world, npc, PERC_ASSESSDAMAGE,      "B_MM_ASSESSDAMAGE",            cb);
    enablePerception(world, npc, PERC_ASSESSOTHERSDAMAGE,"B_MM_ASSESSOTHERSDAMAGE",      cb);
    enablePerception(world, npc, PERC_ASSESSMURDER,      "B_MM_ASSESSOTHERSDAMAGE",      cb);
    enablePerception(world, npc, PERC_ASSESSWARN,        "B_MM_ASSESSWARN",              cb);
    enablePerception(world, npc, PERC_ASSESSQUIETSOUND,  "B_MM_ASSESSQUIETSOUND_SLEEP",  cb);
    beginMonster(true, WalkBit::WM_Walk);
    goToPoint(freePoint);
    npc.aiPush(AiQueue::aiPlayAnim("T_PERCEPTION"));
    npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_SLEEP", BS_LIE));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_EATGROUND" || phaseName == "ZS_MM_RTN_REST" || phaseName == "ZS_MM_RTN_ORCSIT") {
    if(cb.enableMonsterPerceptions)
      cb.enableMonsterPerceptions(npc);
    else
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_MONSTER_RTN", cb);
    beginMonster(true, WalkBit::WM_Walk);
    if(phaseName == "ZS_MM_RTN_EATGROUND") {
      goToPoint(freePoint);
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_EAT"));
      } else {
      setStage(1);
      }
    result = 0;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_SLEEP_LOOP" || phaseName == "ZS_MM_RTN_EATGROUND_LOOP") {
    const std::string_view stName = (phaseName == "ZS_MM_RTN_SLEEP_LOOP") ? "ZS_MM_RTN_SLEEP" : "ZS_MM_RTN_EATGROUND";
    if(isMonsterExpired(world, npc, stName, cb, ctx))
      result = kLoopEnd;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_REST_LOOP" || phaseName == "ZS_MM_RTN_ORCSIT_LOOP") {
    const bool rest = (phaseName == "ZS_MM_RTN_REST_LOOP");
    if(rest && cb.getRuleInt) {
      const int32_t sgGuild = cb.getRuleInt("GIL_STONEGUARDIAN") > 0 ? cb.getRuleInt("GIL_STONEGUARDIAN") : 51;
      if(int32_t(npc.guild()) == sgGuild && cb.getRuleInt("RAVENISDEAD") == 1) {
        if(npc.handle().flags != NpcFlag::NONE)
          npc.mutableHandle().flags = NpcFlag::NONE;
        if(const size_t oldCoin = world.rules().findSymbolIndex("ITMI_OLDCOIN"); oldCoin != size_t(-1))
          npc.addItem(oldCoin, 1);
        npc.changeAttribute(ATR_HITPOINTS, -npc.attribute(ATR_HITPOINTSMAX), false);
        if(const ScriptFn deadFn = world.rules().findFunction("ZS_DEAD"); deadFn.isValid())
          npc.startState(deadFn, {});
        result = kLoopEnd;
        return true;
        }
      }
    if(isMonsterExpired(world, npc, rest ? "ZS_MM_RTN_REST" : "ZS_MM_RTN_ORCSIT", cb, ctx)) {
      result = kLoopEnd;
      return true;
      }
    if(stage == 1) {
      const std::string_view pt = rest ? freePoint : campfire;
      goToPoint(pt);
      if(npc.isOnFreePoint(pt)) {
        if(!rest)
          npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_GUARDSLEEP", BS_SIT));
        setStage(0);
        }
      } else if(rest && rollRng(world, npc, 1000, cb) <= 5) {
      const auto choice = rollRng(world, npc, 3, cb);
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_MM_RTN_REST_LOOP.RANDOMMOVE", int32_t(choice));
      npc.aiPush(AiQueue::aiPlayAnim(roamGestures[choice]));
      }
    return true;
    }
  if(phaseName == "ZS_MM_RTN_SLEEP_END") {
    npc.aiPush(AiQueue::aiPlayAnimBs("T_SLEEP_2_STAND", BS_STAND));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_EATGROUND_END") {
    npc.aiPush(AiQueue::aiPlayAnim("T_EAT_2_STAND"));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_ORCSIT_END") {
    npc.aiPush(AiQueue::aiPlayAnimBs("T_GUARDSLEEP_2_STAND", BS_STAND));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_REST_END") {
    result = 0;
    return true;
    }

  if(phaseName == "ZS_MM_RTN_ROAM") {
    if(cb.enableMonsterPerceptions)
      cb.enableMonsterPerceptions(npc);
    else
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_MONSTER_RTN", cb);
    beginMonster(true, WalkBit::WM_Walk);
    setStage(outOfPosition);
    return true;
    }
  if(phaseName == "ZS_MM_RTN_WUSEL") {
    if(cb.enableMonsterPerceptions)
      cb.enableMonsterPerceptions(npc);
    else
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_MONSTER_RTN", cb);
    beginMonster(false, WalkBit::WM_Run);
    goToPoint(freePoint);
    return true;
    }
  if(phaseName == "ZS_MM_RTN_ROAM_END" || phaseName == "ZS_MM_RTN_WUSEL_END")
    return true;

  if(phaseName == "ZS_MM_RTN_ROAM_LOOP") {
    if(isMonsterExpired(world, npc, "ZS_MM_RTN_ROAM", cb, ctx)) {
      result = kLoopEnd;
      return true;
      }
    if(stage == outOfPosition) {
      const int32_t wt = int32_t(rollRng(world, npc, 5, cb));
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_MM_RTN_ROAM_LOOP.WANDERTIME", wt);
      npc.setStateTime(0);
      setStage(inPosition);
      }
    const int32_t wanderTime = cb.getRuleInt ? cb.getRuleInt("ZS_MM_RTN_ROAM_LOOP.WANDERTIME") : 3;
    if(int32_t(npc.stateTime() / 1000) > wanderTime) {
      if(world.findNextFreePoint(npc, freePoint) != nullptr)
        npc.aiPush(AiQueue::aiGoToNextFp(freePoint));
      setStage(outOfPosition);
      } else if(rollRng(world, npc, 1000, cb) <= 5) {
      const auto roll = rollRng(world, npc, 3, cb);
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_MM_RTN_ROAM_LOOP.RANDOMMOVE", int32_t(roll));
      npc.aiPush(AiQueue::aiPlayAnim(roamGestures[roll]));
      }
    return true;
    }

  if(phaseName == "ZS_MM_RTN_WUSEL_LOOP") {
    if(isMonsterExpired(world, npc, "ZS_MM_RTN_WUSEL", cb, ctx)) {
      result = kLoopEnd;
      return true;
      }
    if(int32_t(npc.stateTime() / 1000) >= 1) {
      if(npc.isOnFreePoint(freePoint)) {
        if(world.findNextFreePoint(npc, freePoint) != nullptr) {
          npc.clearAiQueue();
          npc.aiPush(AiQueue::aiGoToNextFp(freePoint));
          }
        } else {
        if(!hasBodyState(npc, BS_RUN) && !hasBodyState(npc, BS_WALK))
          goToPoint(freePoint);
        }
      npc.setStateTime(0);
      setStage(outOfPosition);
      }
    return true;
    }

  return false;
  }

bool RpgRoutineRuntime::runSocialBehavior(World& world, Npc& npc, std::string_view phaseName,
                                          int& result, const RunCallbacks& cb) {
  return runSocialBehavior(world, npc, phaseName, result, cb, makeContextFromCallbacks(cb));
  }

bool RpgRoutineRuntime::runSocialBehavior(World& world, Npc& npc, std::string_view phaseName,
                                          int& result, const RunCallbacks& cb, const CallContext& ctx) {
  const auto [base, phase] = splitPhaseName(phaseName);
  const bool init = (phase == Phase::Init);
  const bool loop = (phase == Phase::Loop);
  const bool end  = (phase == Phase::End);
  int32_t position = npc.aivar(kPositionStageAivar);
  const auto setPosition = [&](int32_t v) {
    position = v;
    npc.setAivar(kPositionStageAivar, v);
    };
  const int32_t seconds = int32_t(npc.stateTime() / 1000);

  auto numberedLine = [](std::string_view prefix, int32_t index) {
    std::string out(prefix);
    if(index < 10)
      out.push_back('0');
    out.append(std::to_string(index));
    return out;
    };
  auto goIfFar = [&](bool align) {
    if(NpcEngineCalls::distanceToWaypoint(world, npc, npc.waypointName()) > kApproachDistance) {
      NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
      if(align)
        npc.aiPush(AiQueue::aiAlignToWp());
      }
    };

  if(base == "ZS_SMALLTALK") {
    result = loop ? kLoopContinue : 0;
    if(init) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
      defaultResetRoutineNpc(npc, cb);
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      goIfFar(false);
      } else if(loop) {
      if(!npc.isOnFreePoint("SMALLTALK")) {
        if(const auto* pt = world.findFreePoint(npc, "SMALLTALK")) {
          npc.aiPush(AiQueue::aiGoToPoint(*pt));
          npc.aiPush(AiQueue::aiStandup());
          npc.aiPush(AiQueue::aiAlignToFp());
          }
        } else if(seconds >= 8) {
        const ScriptFn stFn = world.rules().findFunction("ZS_SMALLTALK");
        Npc* partner = nullptr;
        float bestDistSq = std::numeric_limits<float>::max();
        if(stFn.isValid()) {
          world.detectNpc(npc.position(), float(npc.sensesRange()), [&](Npc& other) {
            if(&other == &npc || other.isDead() || !other.isInState(stFn.ptr))
              return;
            const float d = other.qDistTo(npc);
            if(d < bestDistSq) {
              bestDistSq = d;
              partner = &other;
              }
            });
          }
        if(partner != nullptr && distBetween(npc, partner) < 500) {
          partner->setStateTime(4000);
          npc.aiPush(AiQueue::aiTurnToNpc(partner));
          const int32_t roll = int32_t(rollRng(world, npc, 120, cb));
          if(cb.setRuleInt)
            cb.setRuleInt("B_SAY_SMALLTALK.RANDOM", roll);
          (void)rollRng(world, npc, 1, cb);
          if(cb.setRuleInt)
            cb.setRuleInt("B_SAY_SMALLTALK.CHOICE", 0);
          const auto guild = npc.trueGuild();
          int32_t line = 1 + roll / 5;
          if(roll >= 105) {
            // G2: GIL_PAL=1, GIL_KDF=4, GIL_NOV=5; GIL_DJG=6, GIL_SLD=7, GIL_BDT=9, GIL_PIR=13
            if(guild == 4 || guild == 1 || guild == 5)
              line = roll < 110 ? 28 : roll < 115 ? 29 : 30;
            else if(guild == 13 || guild == 6 || guild == 7 || guild == 9)
              line = roll < 110 ? 25 : roll < 115 ? 26 : 27;
            else
              line = roll < 110 ? 22 : roll < 115 ? 23 : 24;
            }
          if(cb.saySvm)
            cb.saySvm(npc, &npc, numberedLine("$SMALLTALK", line));
          }
        npc.setStateTime(0);
        }
      }
    return true;
    }

  if(base == "ZS_DANCE") {
    result = loop ? kLoopContinue : 0;
    if(init) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
      defaultResetRoutineNpc(npc, cb);
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      goIfFar(true);
      } else if(loop) {
      const int32_t dance = int32_t(rollRng(world, npc, 9, cb));
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_DANCE_LOOP.DANCESTYLE", dance);
      npc.aiPush(AiQueue::aiPlayAnim(numberedLine("T_DANCE_", dance + 1)));
      NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
      npc.aiPush(AiQueue::aiAlignToWp());
      } else if(end) {
      npc.aiPush(AiQueue::aiStandup());
      }
    return true;
    }

  if(base == "ZS_ANNOUNCE_HEROLD" || base == "ZS_PREACH_VATRAS") {
    const bool herald = (base == "ZS_ANNOUNCE_HEROLD");
    result = loop ? kLoopContinue : 0;
    if(init) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
      npc.setPerceptionDisable(PERC_ASSESSQUIETSOUND);
      defaultResetRoutineNpc(npc, cb);
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
      npc.aiPush(AiQueue::aiAlignToWp());
      if(herald)
        setPosition(1);
      } else if(loop && herald) {
      Npc* hero = resolveHero(world, ctx);
      if(seconds >= 70 && (hero == nullptr || hero->handle().aivar[4] == 0)) {
        npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_2_STAND"));
        setPosition(1);
        if(hasBodyState(npc, BS_SIT)) {
          npc.aiPush(AiQueue::aiStandup());
          if(hero != nullptr)
            npc.aiPush(AiQueue::aiTurnToNpc(hero));
          }
        npc.aiPush(AiQueue::aiRemoveWeapon());
        const auto scroll = lookupItem(world, "FAKESCROLL", cb);
        if(scroll) {
          npc.addItem(*scroll, 1);
          npc.aiPush(AiQueue::aiUseItemToState(int32_t(*scroll), 1));
          }
        auto output = [&](int32_t n) {
          npc.aiPush(AiQueue::aiOutput(npc, numberedLine("DIA_Herold_Announce_04_", n), 0));
          };
        output(0);
        const int32_t chapter = world.rules().storyChapterValue();
        if(chapter <= 2) {
          static constexpr std::array<int32_t, 6> starts = {1, 3, 5, 7, 11, 13};
          const size_t choice = size_t(rollRng(world, npc, 5, cb));
          for(int32_t n = starts[choice]; n < starts[choice + 1]; ++n)
            output(n);
          } else if(chapter == 3) {
          const int32_t rescued = cb.getRuleInt ? cb.getRuleInt("MIS_RESCUEBENNET") : 0;
          if(rescued == 2)
            output(15);
          else {
            output(13);
            output(14);
            }
          } else if(chapter == 4) {
          output(16);
          output(17);
          output(18);
          } else {
          const int32_t choice = int32_t(rollRng(world, npc, 2, cb));
          output(19 + 2 * choice);
          output(20 + 2 * choice);
          }
        if(scroll)
          npc.aiPush(AiQueue::aiUseItemToState(int32_t(*scroll), -1));
        npc.setStateTime(0);
        }
      if(position == 1) {
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
        setPosition(0);
        }
      } else if(loop && seconds >= 13) {
      int32_t nextPos = position;
      if(nextPos > 20)
        nextPos = 0;
      if(cb.setRuleInt)
        cb.setRuleInt("B_PREACH_VATRAS.SATZ", nextPos);
      if(nextPos >= 0)
        npc.aiPush(AiQueue::aiOutput(npc, numberedLine("DIA_Vatras_PREACH_05_", nextPos), 0));
      setPosition(nextPos + 1);
      npc.setStateTime(0);
      }
    return true;
    }

  if(base == "ZS_CONCERT") {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 7> musicians = {{
      {"PIR_1394_ADDON_INEXTREMO_YELLOWPFEIFFER", "ITMI_IEDUDELGELB"},
      {"PIR_1390_ADDON_INEXTREMO_DRPYMONTE",      "ITMI_IEHARFE"},
      {"PIR_1391_ADDON_INEXTREMO_THEFLAIL",       "ITMI_IEDRUM"},
      {"PIR_1392_ADDON_INEXTREMO_THOMASTHEFORGER","ITMI_IECELLO"},
      {"PIR_1393_ADDON_INEXTREMO_UNICORN",        "ITMI_IELAUTE"},
      {"PIR_1395_ADDON_INEXTREMO_LUTTER",         "ITMI_IEDRUMSCHEIT"},
      {"PIR_1396_ADDON_INEXTREMO_FLEX",           "ITMI_IEDUDELBLAU"},
      }};
    result = loop ? kLoopContinue : 0;
    if(init) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
      defaultResetRoutineNpc(npc, cb);
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      goIfFar(false);
      setPosition(1);
      } else if(end || position == 1) {
      const std::string_view sym = world.rules().symbolName(npc.instanceSymbol());
      for(const auto& [musician, item] : musicians) {
        if(sym == musician && (!end || item != "ITMI_IEDUDELBLAU")) {
          if(const auto id = lookupItem(world, item, cb))
            npc.aiPush(AiQueue::aiUseItemToState(int32_t(*id), end ? -1 : 1));
          break;
          }
        }
      if(loop)
        setPosition(0);
      }
    return true;
    }

  if(base == "ZS_GHOST") {
    result = loop ? kLoopContinue : 0;
    if(init) {
      enablePerception(world, npc, PERC_ASSESSTALK, "B_ASSESSTALK", cb);
      enablePerception(world, npc, PERC_ASSESSDAMAGE, "B_ASSESSDAMAGE", cb);
      defaultResetRoutineNpc(npc, cb);
      npc.setPerceptionTime(100);
      npc.aiPush(AiQueue::aiStandup());
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
      npc.aiPush(AiQueue::aiAlignToWp());
      } else if(loop && seconds >= 5) {
      if(cb.getRuleInt && cb.setRuleInt) {
        auto removeGhost = [&](std::string_view npcSym) {
          const size_t sym = world.rules().findSymbolIndex(npcSym);
          if(sym == size_t(-1))
            return;
          Npc* target = world.findNpcByInstance(sym);
          if(target == nullptr || target->isDead())
            return;
          const auto* totWp = world.findPoint("TOT");
          if(totWp != nullptr)
            target->aiPush(AiQueue::aiTeleport(*totWp));
          if(target->handle().flags != NpcFlag::NONE)
            target->mutableHandle().flags = NpcFlag::NONE;
          world.rules().exchangeNpcRoutine(*target, "TOT");
          target->changeAttribute(ATR_HITPOINTS, -target->attribute(ATR_HITPOINTSMAX), false);
          if(totWp != nullptr)
            target->aiPush(AiQueue::aiTeleport(*totWp));
          };
        auto playRemoval = []() {
          GameHost::inst().emitGlobalSound("MFX_GHOSTVOICE");
          GameHost::inst().emitGlobalSound("MFX_FIRESTORM_CAST");
          };
        if(cb.getRuleInt("GHOST_SCKNOWSHOW2GETINADANOSTEMPEL") == 1 &&
           cb.getRuleInt("B_REMOVEQUARHODRON_ONETIME") == 0 &&
           cb.getRuleInt("SC_SUMMONEDANCIENTGHOST") == 1) {
          removeGhost("NONE_ADDON_111_QUARHODRON");
          playRemoval();
          cb.setRuleInt("B_REMOVEQUARHODRON_ONETIME", 1);
          cb.setRuleInt("GHOSTATTACKWARN", 0);
          }
        if(cb.getRuleInt("ADW_ADANOSTEMPEL_STONEGRD_TRIGG_FUNC_01_ONETIME") == 1 &&
           cb.getRuleInt("B_REMOVERHADEMES_ONETIME") == 0 &&
           cb.getRuleInt("SC_TOOKRHADEMESTRAP") == 1) {
          removeGhost("NONE_ADDON_112_RHADEMES");
          if(cb.getRuleInt("SC_TALKEDTORHADEMAFTER") == 1)
            playRemoval();
          cb.setRuleInt("B_REMOVERHADEMES_ONETIME", 1);
          cb.setRuleInt("GHOSTATTACKWARN", 0);
          }
        }
      if(distBetween(npc, resolveHero(world, ctx)) > 500) {
        npc.aiPush(AiQueue::aiAlignToWp());
        npc.setStateTime(0);
        }
      }
    return true;
    }

  if(base == "ZS_GHOSTWUSEL") {
    constexpr std::string_view roam = "FP_ROAM";
    result = loop ? kLoopContinue : 0;
    if(init) {
      enablePerception(world, npc, PERC_ASSESSTALK, "B_ASSESSTALK", cb);
      enablePerception(world, npc, PERC_ASSESSDAMAGE, "B_ASSESSDAMAGE", cb);
      defaultResetRoutineNpc(npc, cb);
      npc.aiPush(AiQueue::aiStandup());
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      if(NpcEngineCalls::nearestWaypoint(world, npc) != npc.waypointName())
        NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
      if(const auto* pt = world.findFreePoint(npc, roam))
        npc.aiPush(AiQueue::aiGoToPoint(*pt));
      } else if(loop && seconds >= 3) {
      if(npc.isOnFreePoint(roam)) {
        if(world.findNextFreePoint(npc, roam) != nullptr) {
          npc.clearAiQueue();
          npc.aiPush(AiQueue::aiGoToNextFp(roam));
          }
        } else if(!hasBodyState(npc, BS_RUN) && !hasBodyState(npc, BS_WALK)) {
        if(const auto* pt = world.findFreePoint(npc, roam))
          npc.aiPush(AiQueue::aiGoToPoint(*pt));
        }
      npc.setStateTime(0);
      }
    return true;
    }

  if(base == "ZS_CIRCLE") {
    result = loop ? kLoopContinue : 0;
    if(init) {
      applyPerceptionPreset(world, npc, "PERCEPTION_SET_NORMAL", cb);
      defaultResetRoutineNpc(npc, cb);
      npc.setPerceptionTime(300);
      npc.aiPush(AiQueue::aiStandup());
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
      NpcEngineCalls::gotoWaypoint(world, npc, npc.waypointName());
      npc.aiPush(AiQueue::aiAlignToWp());
      } else if(loop) {
      // GIL_DMT = 12, GIL_KDW = 14
      if(npc.handle().guild == 12) {
        if(seconds > int32_t(rollRng(world, npc, 3000, cb))) {
          npc.setStateTime(0);
          npc.aiPush(AiQueue::aiPlayAnim("T_PRACTICEMAGIC5"));
          }
        } else if(npc.handle().guild == 14) {
        const int32_t threshold = int32_t(rollRng(world, npc, 2500, cb));
        (void)rollRng(world, npc, 2, cb);
        if(seconds > threshold) {
          npc.aiPush(AiQueue::aiAlignToWp());
          npc.setStateTime(0);
          npc.aiPush(AiQueue::aiPlayAnim("T_PRACTICEMAGIC5"));
          }
        } else {
        const int32_t repair = cb.getRuleInt ? cb.getRuleInt("MIS_RITUALINNOSEYEREPAIR") : 0;
        if(repair != 2 && seconds > int32_t(rollRng(world, npc, 1000, cb))) {
          npc.setStateTime(0);
          npc.aiPush(AiQueue::aiPlayAnim("T_PRACTICEMAGIC5"));
          }
        }
      }
    return true;
    }

  return false;
  }

} // namespace modkit
