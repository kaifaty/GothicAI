#include "rpg_routines.h"

#include "game/gamerules.h"
#include "game/npcactivityhost.h"
#include "world/aiqueue.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <cmath>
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

std::pair<std::string_view, Phase> splitPhaseName(std::string_view name) noexcept {
  if(name.ends_with("_LOOP"))
    return {name.substr(0, name.size() - 5), Phase::Loop};
  if(name.ends_with("_END"))
    return {name.substr(0, name.size() - 4), Phase::End};
  return {name, Phase::Init};
  }

bool hasBodyState(const Npc& npc, BodyState bs) noexcept {
  return ActivityDefinitions::bodyStateContains(int32_t(npc.bodyState()), int32_t(bs));
  }

uint32_t rollRng(World& world, const Npc& npc, uint32_t bound, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(bound == 0)
    return 0;
  if(cb.randFn)
    return cb.randFn(bound, &npc);
  return world.rules().rand(bound, &npc);
  }

std::optional<size_t> lookupItem(World& world, std::string_view sym, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.findItemId)
    return cb.findItemId(sym);
  const size_t id = world.rules().findSymbolIndex(sym);
  if(id != size_t(-1))
    return id;
  std::string cid = "base_gothic:";
  cid.reserve(cid.size() + sym.size());
  for(char c : sym)
    cid.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  const size_t cidId = world.rules().findSymbolIndex(cid);
  return cidId != size_t(-1) ? std::optional<size_t>(cidId) : std::nullopt;
  }

Npc* resolveHero(World& world, const RpgRoutineRuntime::RunCallbacks& cb) {
  return cb.heroActor != nullptr ? cb.heroActor : world.player();
  }

int32_t distBetween(const Npc& a, const Npc* b) {
  if(b == nullptr)
    return std::numeric_limits<int32_t>::max();
  return int32_t((a.position() - b->position()).length());
  }

void defaultResetRoutineNpc(Npc& npc, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.resetRoutineNpc) {
    cb.resetRoutineNpc(npc);
    return;
    }
  if(npc.lookAtTarget() != nullptr)
    npc.aiPush(AiQueue::aiStopLookAt());
  npc.aiPush(AiQueue::aiRemoveWeapon());
  npc.aiPush(AiQueue::aiStandup());
  }

void applyPerceptionPreset(std::string_view preset, const RpgRoutineRuntime::RunCallbacks& cb) {
  if(cb.perceptionHelper)
    cb.perceptionHelper(preset);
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
  std::string_view item;
  ItemKind         kind;
  int32_t          enterState;
  int32_t          timerSeconds = -1;
  };

constexpr ItemRoutineSpec kItemRoutines[] = {
  {"ZS_PLAY_LUTE",      "STAND", "ITMI_LUTE",         ItemKind::HoldItem, 1, -1},
  {"ZS_RAKE_FP",        "PICK",  "ITMI_RAKE",         ItemKind::HoldItem, 1, -1},
  {"ZS_SMOKE_JOINT",    "STAND", "ITMI_JOINT",        ItemKind::Joint,    0,  5},
  {"ZS_SPIT_FIRE",      "STAND", "ITLSTORCHFIRESPIT", ItemKind::Spit,     0, 10},
  {"ZS_STAND_DRINKING", "STAND", "ITFO_BOOZE",        ItemKind::Drink,    0,  7},
  {"ZS_STAND_EATING",   "STAND", {},                  ItemKind::Eat,      0,  5},
  {"ZS_STAND_SWEEPING", "SWEEP", "ITMI_BROOM",        ItemKind::HoldItem, 1, -1},
  {"ZS_SWEEP_FP",       "SWEEP", "ITMI_BRUSH",        ItemKind::Brush,    1, -1},
  {"ZS_WASH_FP",        "WASH",  {},                  ItemKind::Wash,     0, -1},
  {"ZS_GUARD_HAMMER",   "STAND", {},                  ItemKind::Hammer,   0,  5},
  };

constexpr std::array<std::string_view, 4> kEatFoods = {
  "ITFO_APPLE", "ITFO_CHEESE", "ITFO_BACON", "ITFOMUTTON"
  };
constexpr std::array<std::string_view, 4> kEatGestures = {
  "T_FOOD_RANDOM_1", "T_FOODHUGE_RANDOM_1", "T_MEAT_RANDOM_1", "T_MEAT_RANDOM_1"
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
  const auto [base, phase] = splitPhaseName(phaseName);
  const auto it = std::ranges::find(kItemRoutines, base, &ItemRoutineSpec::state);
  if(it == std::end(kItemRoutines))
    return false;

  const auto& a = *it;
  auto& stage      = npc.handle().aivar[kPositionStageAivar];
  auto& foodChoice = npc.handle().aivar[18]; // AIV_Food (saved in NPC record)
  constexpr int32_t held = 0, enter = 1, walking = 2;

  const auto itemName = [&]() -> std::string_view {
    if(a.kind != ItemKind::Eat)
      return a.item;
    return foodChoice >= 0 && size_t(foodChoice) < kEatFoods.size() ? kEatFoods[size_t(foodChoice)] : std::string_view{};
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
    if(cb.setRuleInt)
      cb.setRuleInt(std::string(phaseName) + ".RANDOM", int32_t(value));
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
    NpcActivityHost host(world, npc, [&](std::string_view) {
      applyPerceptionPreset("PERCEPTION_SET_NORMAL", cb);
      });
    ActivityDefinitions::resetForActivity(host, "PERCEPTION_SET_NORMAL");
    host.setWalkMode(1);
    const auto& wp = npc.handle().wp;
    if(a.kind == ItemKind::Brush ? host.nearestWaypoint() != wp : host.distanceToWaypoint(wp) > kApproachDistance)
      host.gotoWaypoint(wp);
    if(a.kind == ItemKind::Eat) {
      stage = enter;
      const auto choice = roll(uint32_t(kEatFoods.size()));
      ensureItem(kEatFoods[choice]);
      foodChoice = int32_t(choice);
      } else {
      if(!a.item.empty())
        ensureItem(a.item);
      if(a.kind != ItemKind::Brush && a.kind != ItemKind::Spit)
        stage = enter;
      }
    return true;
    }

  if(phase == Phase::End) {
    if(a.kind == ItemKind::Wash)
      npc.aiPush(AiQueue::aiPlayAnim("T_WASH_2_STAND"));
    else if(a.kind == ItemKind::Hammer)
      npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_2_STAND"));
    else {
      if(a.kind == ItemKind::Eat)
        animate("T_POTION_RANDOM_2");
      if(const auto item = itemName(); !item.empty())
        use(item, -1);
      }
    return true;
    }

  const bool onPoint = (a.kind != ItemKind::Spit) && npc.isOnFreePoint(a.point);
  if(onPoint) {
    npc.aiPush(AiQueue::aiAlignToFp());
    if(stage == walking)
      stage = enter;
    } else if(const auto* point = world.findFreePoint(npc, a.point)) {
    npc.aiPush(AiQueue::aiGoToPoint(*point));
    if(a.kind != ItemKind::Spit)
      npc.aiPush(AiQueue::aiStandup());
    npc.aiPush(AiQueue::aiAlignToFp());
    if(a.kind != ItemKind::Spit)
      stage = walking;
    } else {
    npc.aiPush(AiQueue::aiAlignToWp());
    if(a.kind != ItemKind::Spit && stage == walking)
      stage = enter;
    }

  if(a.kind != ItemKind::Spit && stage == enter) {
    if(a.kind == ItemKind::Wash) {
      if(onPoint) {
        npc.aiPush(AiQueue::aiAlignToFp());
        npc.aiPush(AiQueue::aiStandup());
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_WASH"));
        stage = held;
        }
      } else if(a.kind == ItemKind::Hammer) {
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
      stage = held;
      } else if(const auto item = itemName(); !item.empty()) {
      use(item, a.enterState);
      if(a.kind == ItemKind::Eat && foodChoice == 0)
        animate("T_FOOD_RANDOM_2");
      stage = held;
      }
    }

  if(a.kind == ItemKind::Hammer &&
     NpcEngineCalls::distanceToWaypoint(world, npc, "NW_MONASTERY_SANCTUM_01") <= kApproachDistance) {
    if(const auto hammer = lookupItem(world, "HOLY_HAMMER_MIS", cb)) {
      if(npc.itemCount(*hammer) == 1) {
        npc.delItem(*hammer, 1);
        if(cb.insertItem)
          cb.insertItem(int32_t(*hammer), "FP_HAMMER");
        else
          world.addItem(*hammer, "FP_HAMMER");
        }
      }
    }

  if(a.timerSeconds < 0 || (a.kind != ItemKind::Spit && stage != held) ||
     int32_t(npc.stateTime() / 1000) <= a.timerSeconds)
    return true;

  switch(a.kind) {
    case ItemKind::Eat:
      animate(foodChoice >= 0 && size_t(foodChoice) < kEatGestures.size()
                ? kEatGestures[size_t(foodChoice)] : kEatGestures[1]);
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
      use(a.item, 5);
      use(a.item, 0);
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
                                         int& result, const RunCallbacks& cb) {
  const auto [base, phase] = splitPhaseName(phaseName);
  const PointKind kind = classifyPointRoutine(base);
  if(kind == PointKind::Unknown)
    return false;

  result = kLoopContinue;
  auto& stage = npc.handle().aivar[kPositionStageAivar];
  const auto gotoWaypoint = [&] {
    NpcEngineCalls::gotoWaypoint(world, npc, npc.handle().wp);
    };
  const auto awayFromWaypoint = [&] {
    return NpcEngineCalls::distanceToWaypoint(world, npc, npc.handle().wp) > kApproachDistance;
    };
  const auto awayFromHero = [&] {
    return distBetween(npc, resolveHero(world, cb)) > kApproachDistance;
    };
  const auto stopLookAt = [&] {
    if(npc.lookAtTarget() != nullptr)
      npc.aiPush(AiQueue::aiStopLookAt());
    };

  if(kind == PointKind::Bandit) {
    if(phase == Phase::Init) {
      applyPerceptionPreset("PERCEPTION_SET_NORMAL", cb);
      defaultResetRoutineNpc(npc, cb);
      NpcEngineCalls::setWalkMode(npc, 1);
      if(awayFromWaypoint())
        gotoWaypoint();
      stage = kNeedsPose;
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
      stage = kInPose;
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
    applyPerceptionPreset("PERCEPTION_SET_NORMAL", cb);
    defaultResetRoutineNpc(npc, cb);
    if(kind == PointKind::GuardPassage) {
      npc.setPerceptionTime(100);
      npc.aiPush(AiQueue::aiStandup());
      }
    NpcEngineCalls::setWalkMode(npc, 1);
    const bool walk = (kind == PointKind::PrayIdol)
                        ? (NpcEngineCalls::nearestWaypoint(world, npc) != npc.handle().wp)
                        : (kind == PointKind::GuardPassage || kind == PointKind::Study || awayFromWaypoint());
    if(walk)
      gotoWaypoint();
    if(kind == PointKind::Study || (kind == PointKind::PracticeSword && walk) ||
       (kind == PointKind::GuardPassage && awayFromHero()))
      npc.aiPush(AiQueue::aiAlignToWp());
    if(kind == PointKind::PracticeSword)
      npc.aiPush(AiQueue::aiEquipBestMeleeWeapon());
    if(kind == PointKind::PracticeSword || kind == PointKind::Study)
      stage = kNeedsPose;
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
        if(cb.otherActor != nullptr) {
          const auto count = cb.otherActor->itemCount(*scroll);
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
          stage = kNeedsPose;
        } else if(const auto* point = world.findFreePoint(npc, "STAND")) {
        gotoAndAlign(*point);
        stage = kWalkingToPost;
        } else {
        npc.aiPush(AiQueue::aiAlignToWp());
        if(stage == kWalkingToPost)
          stage = kNeedsPose;
        }
      if(stage == kNeedsPose && seconds > 7) {
        const auto roll = int32_t(rollRng(world, npc, 100, cb));
        if(cb.setRuleInt)
          cb.setRuleInt("ZS_PRACTICE_MAGIC_LOOP.ZUFALL", roll);
        constexpr std::array gestures{
          std::pair{25, "T_PRACTICEMAGIC"}, std::pair{50, "T_PRACTICEMAGIC2"},
          std::pair{70, "T_PRACTICEMAGIC3"}, std::pair{90, "T_PRACTICEMAGIC4"},
          std::pair{99, "R_SCRATCHHEAD"},
          };
        for(const auto& [max, animation] : gestures) {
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
        if(npc.currentMeleeWeapon() == nullptr) {
          if(const auto mace = lookupItem(world, "ITMW_1H_BAU_MACE", cb)) {
            Item* added = npc.addItem(*mace, 1);
            if(cb.storeItem)
              cb.storeItem(added);
            npc.aiPush(AiQueue::aiEquipBestMeleeWeapon());
            }
          }
        npc.aiPush(AiQueue::aiReadyMeleeWeapon());
        stage = kInPose;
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
          if(Npc* hero = resolveHero(world, cb))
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
          stage = kNeedsPose;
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
        stage = kInPose;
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
  auto& properties = npc.handle();
  auto resetWeaponLook = [&] {
    if(npc.lookAtTarget() != nullptr)
      npc.aiPush(AiQueue::aiStopLookAt());
    npc.aiPush(AiQueue::aiRemoveWeapon());
    };
  auto goToWaypoint = [&] {
    NpcEngineCalls::gotoWaypoint(world, npc, properties.wp);
    };

  if(phaseName == "ZS_GOTOBED" || phaseName == "ZS_GOTOBED_DEEP") {
    applyPerceptionPreset("PERCEPTION_SET_NORMAL", cb);
    defaultResetRoutineNpc(npc, cb);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Walk));
    if(NpcEngineCalls::nearestWaypoint(world, npc) != properties.wp)
      goToWaypoint();
    const char* sleepName = (phaseName == "ZS_GOTOBED_DEEP") ? "ZS_SLEEP_DEEP" : "ZS_SLEEP";
    if(const ScriptFn sleepFn = world.rules().findFunction(sleepName); sleepFn.isValid())
      npc.aiPush(AiQueue::aiStartState(sleepFn, 0, cb.otherActor, nullptr, ""));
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
    Npc* hero = resolveHero(world, cb);
    const int32_t dist = distBetween(npc, hero);
    const bool lyingHero = (hero != nullptr) && hasBodyState(*hero, BS_LIE);
    const int32_t commented = cb.getRuleInt ? cb.getRuleInt("PLAYER_GETOUTOFMYBEDCOMMENT") : 1;
    if(dist <= kApproachDistance && lyingHero && commented == 0) {
      if(hero != nullptr)
        npc.aiPush(AiQueue::aiTurnToNpc(hero));
      if(cb.saySvm)
        cb.saySvm(npc, cb.otherActor, "$GETOUTOFMYBED");
      if(cb.setRuleInt)
        cb.setRuleInt("PLAYER_GETOUTOFMYBEDCOMMENT", 1);
      }
    return true;
    }

  if(phaseName == "ZS_FLEETOWP" || phaseName == "ZS_RUNTOWP") {
    applyPerceptionPreset("PERCEPTION_SET_NORMAL", cb);
    resetWeaponLook();
    if(phaseName == "ZS_FLEETOWP" && cb.isNamedActor && cb.isNamedActor(npc, "CORNELIUS"))
      npc.setPerceptionDisable(PERC_ASSESSENTERROOM);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    if(phaseName == "ZS_FLEETOWP") {
      if(cb.applyOverlay)
        cb.applyOverlay(npc, "HUMANS_FLEE.MDS");
      else
        npc.addOverlay("HUMANS_FLEE.MDS", 0);
      }
    if(NpcEngineCalls::distanceToWaypoint(world, npc, properties.wp) > kApproachDistance)
      goToWaypoint();
    npc.aiPush(AiQueue::aiAlignToWp());
    npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
    result = 0;
    return true;
    }
  if(phaseName == "ZS_FLEETOWP_LOOP" || phaseName == "ZS_RUNTOWP_LOOP") {
    if(npc.stateTime() / 1000 > 5) {
      const auto roll = int32_t(rollRng(world, npc, 2, cb));
      if(cb.setRuleInt)
        cb.setRuleInt(std::string(phaseName) + ".RANDOM", roll);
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
      applyPerceptionPreset("PERCEPTION_SET_MINIMAL", cb);
      resetWeaponLook();
      }
    properties.senses       = int32_t(SensesBit::SENSE_SEE) | int32_t(SensesBit::SENSE_HEAR) | int32_t(SensesBit::SENSE_SMELL);
    properties.senses_range = 2000;
    npc.setPerceptionTime(following ? 300 : 1000);
    if(following)
      applyPerceptionPreset("PERCEPTION_SET_MINIMAL", cb);
    enablePerception(world, npc, PERC_ASSESSPLAYER, following ? "B_ASSESSFOLLOWPLAYER" : "B_ASSESSGUIDEPLAYER", cb);
    enablePerception(world, npc, PERC_ASSESSENEMY, "B_ASSESSENEMY", cb);
    enablePerception(world, npc, PERC_ASSESSTALK, "B_ASSESSTALK", cb);
    enablePerception(world, npc, PERC_MOVEMOB, "B_MOVEMOB", cb);
    enablePerception(world, npc, PERC_ASSESSFIGHTSOUND, following ? "B_ASSESSFOLLOWFIGHTSOUND" : "B_ASSESSGUIDEFIGHTSOUND", cb);
    if(following) {
      resetWeaponLook();
      npc.aiPush(AiQueue::aiStandup());
      npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
      if(properties.aivar[80] == 0)
        properties.aivar[80] = 500;
      }
    result = 0;
    return true;
    }
  if(phaseName == "ZS_FOLLOW_PLAYER_LOOP") {
    Npc* hero = resolveHero(world, cb);
    const auto turnWhenDue = [&] {
      if(hero != nullptr && npc.stateTime() / 1000 > 1) {
        npc.aiPush(AiQueue::aiTurnToNpc(hero));
        npc.setStateTime(0);
        }
      };
    if(distBetween(npc, hero) <= properties.aivar[80]) {
      turnWhenDue();
      } else if(cb.isNamedActor && cb.isNamedActor(npc, "DIEGOOW") &&
                cb.diegoRouteBoundary && cb.diegoRouteBoundary(0) != 0) {
      turnWhenDue();
      } else if(hero != nullptr) {
      if(!hasBodyState(npc, BS_SWIM))
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
      npc.aiPush(AiQueue::aiGoToNpc(hero));
      properties.aivar[kPositionStageAivar] = 0;
      }
    result = kLoopContinue;
    return true;
    }
  if(phaseName == "ZS_GUIDE_PLAYER_LOOP") {
    Npc* hero = resolveHero(world, cb);
    const int32_t selfDist = NpcEngineCalls::distanceToWaypoint(world, npc, properties.wp);
    const int32_t heroDist = (hero != nullptr)
                               ? NpcEngineCalls::distanceToWaypoint(world, *hero, properties.wp)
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
  constexpr std::string_view freePoint = "FP_ROAM";
  constexpr int32_t inPosition = 0, outOfPosition = 1;

  auto& stage = npc.handle().aivar[kPositionStageAivar];
  const auto goToFreePoint = [&] {
    if(const auto* point = world.findFreePoint(npc, freePoint))
      npc.aiPush(AiQueue::aiGoToPoint(*point));
    };
  const auto beginMonster = [&](bool desync, WalkBit mode) {
    if(cb.beginMonsterRoutine) {
      cb.beginMonsterRoutine(npc, desync, mode);
      return;
      }
    npc.aiPush(AiQueue::aiSetWalkMode(mode));
    if(!npc.handle().wp.empty() && NpcEngineCalls::distanceToWaypoint(world, npc, npc.handle().wp) > kApproachDistance)
      NpcEngineCalls::gotoWaypoint(world, npc, npc.handle().wp);
    };

  result = kLoopContinue;
  if(phaseName == "ZS_MM_RTN_ROAM") {
    if(cb.enableMonsterPerceptions)
      cb.enableMonsterPerceptions(npc);
    else
      applyPerceptionPreset("PERCEPTION_SET_MONSTER_RTN", cb);
    beginMonster(true, WalkBit::WM_Walk);
    stage = outOfPosition;
    return true;
    }
  if(phaseName == "ZS_MM_RTN_WUSEL") {
    if(cb.enableMonsterPerceptions)
      cb.enableMonsterPerceptions(npc);
    else
      applyPerceptionPreset("PERCEPTION_SET_MONSTER_RTN", cb);
    beginMonster(false, WalkBit::WM_Run);
    goToFreePoint();
    return true;
    }
  if(phaseName == "ZS_MM_RTN_ROAM_END" || phaseName == "ZS_MM_RTN_WUSEL_END")
    return true;

  if(phaseName == "ZS_MM_RTN_ROAM_LOOP") {
    if(cb.endMonsterRoutine && cb.endMonsterRoutine(npc, "ZS_MM_RTN_ROAM")) {
      result = kLoopEnd;
      return true;
      }
    if(stage == outOfPosition) {
      const int32_t wt = int32_t(rollRng(world, npc, 5, cb));
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_MM_RTN_ROAM_LOOP.WANDERTIME", wt);
      npc.setStateTime(0);
      stage = inPosition;
      }
    const int32_t wanderTime = cb.getRuleInt ? cb.getRuleInt("ZS_MM_RTN_ROAM_LOOP.WANDERTIME") : 3;
    if(int32_t(npc.stateTime() / 1000) > wanderTime) {
      if(world.findNextFreePoint(npc, freePoint) != nullptr)
        npc.aiPush(AiQueue::aiGoToNextFp(freePoint));
      stage = outOfPosition;
      } else if(rollRng(world, npc, 1000, cb) <= 5) {
      constexpr std::array animations = {"R_ROAM1", "R_ROAM2", "R_ROAM3"};
      const auto roll = rollRng(world, npc, 3, cb);
      if(cb.setRuleInt)
        cb.setRuleInt("ZS_MM_RTN_ROAM_LOOP.RANDOMMOVE", int32_t(roll));
      npc.aiPush(AiQueue::aiPlayAnim(animations[roll]));
      }
    return true;
    }

  if(phaseName == "ZS_MM_RTN_WUSEL_LOOP") {
    if(cb.endMonsterRoutine && cb.endMonsterRoutine(npc, "ZS_MM_RTN_WUSEL")) {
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
          goToFreePoint();
        }
      npc.setStateTime(0);
      stage = outOfPosition;
      }
    return true;
    }

  return false;
  }

} // namespace modkit
