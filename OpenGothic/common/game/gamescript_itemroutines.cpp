#include "gamescript.h"

#include "gamescript_inventorytransfer.h"

#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "game/npcactivityhost.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

void GameScript::loadNativeDeathTrophies() {
  using namespace DeathTrophyDefinitions;
  const auto& catalog=*baseNativeCatalog();
  nativeDeathTrophies=load(Resources::baseDir(),catalog.profile->gameSha256);
  if(!nativeDeathTrophies)
    throw std::runtime_error("missing native death trophy definitions");

  const auto* talent=std::get_if<ScriptVars::Array<int32_t>>(runtimeState.find("PLAYER_TALENT_TAKEANIMALTROPHY"));
  if(talent==nullptr)
    throw std::runtime_error("missing trophy talent state");
  const auto check=[&](const Trophies& trophies) {
    for(const auto& trophy : trophies) {
      if(trophy.match==Match::Instance) {
        if(ownedInstance(trophy.symbol)==nullptr)
          throw std::runtime_error("invalid trophy NPC identity "+std::to_string(trophy.symbol));
        continue;
        }
      const auto entry=std::ranges::find_if(catalog.constants,[&](const auto& row) { return row.second.id==trophy.symbol; });
      const auto* values=entry==catalog.constants.end() ? nullptr : std::get_if<std::vector<int32_t>>(&entry->second.values);
      if(values==nullptr || values->size()!=1)
        throw std::runtime_error("invalid trophy species "+std::to_string(trophy.symbol));
      deathTrophySpecies.try_emplace(trophy.symbol,values->front());
      }
    };
  for(const auto& taught : nativeDeathTrophies->taught) {
    if(taught.index>=talent->values.size())
      throw std::runtime_error("invalid trophy talent index "+std::to_string(taught.index));
    check(taught.trophies);
    }
  check(nativeDeathTrophies->unconditional);
  for(const auto& draw : nativeDeathTrophies->randomized) {
    const auto* result=std::get_if<ScriptVars::Array<int32_t>>(runtimeState.find(draw.result));
    if(result==nullptr || result->values.size()!=1)
      throw std::runtime_error("invalid trophy draw destination "+std::to_string(draw.result));
    for(const auto& choices : draw.choices)
      check(choices);
    }
  using Actor=std::shared_ptr<daedalus::INpc>;
  nativeExternals.insert_or_assign("B_GIVEDEATHINV",storygraph::makeNativeExternal(std::function<void(Actor)>{
    [this](Actor actor) { giveDeathTrophies(actor); }
    }));
  }

void GameScript::giveDeathTrophies(const std::shared_ptr<daedalus::INpc>& actor) {
  using namespace DeathTrophyDefinitions;
  storyActorSlot("B_GIVEDEATHINV.SLF")=actor;
  const auto yes=itemRuntimeInt("TRUE");
  if(actor && actor->aivar[given]==yes)
    return;

  const auto self=std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF"));
  const auto& reg = owner.contentRegistry();
  const auto& catalog=*nativeDeathTrophies;
  const auto& talent=std::get<ScriptVars::Array<int32_t>>(*runtimeState.find("PLAYER_TALENT_TAKEANIMALTROPHY"));

  auto toUpper = [](std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for(char c : s)
      out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    return out;
    };
  auto canonicalTrophyKey = [](std::string_view id) {
    const std::string alias = modkit::ContentRegistry::canonicalAliasId(id);
    return alias.empty() ? std::string(id) : alias;
    };
  auto matchesDefTarget = [&](std::string_view targetStr) -> bool {
    if(targetStr.starts_with("species:")) {
      const std::string_view specSuffix = targetStr.substr(8);
      const std::string upperSpec = toUpper(specSuffix);
      std::optional<int32_t> speciesVal = intConstant(upperSpec);
      if(!speciesVal.has_value() && !upperSpec.starts_with("ID_"))
        speciesVal = intConstant("ID_" + upperSpec);
      if(!speciesVal.has_value() && !upperSpec.empty() &&
         std::all_of(upperSpec.begin(), upperSpec.end(), [](char c) { return c >= '0' && c <= '9'; }))
        speciesVal = int32_t(std::atoi(upperSpec.c_str()));
      if(!speciesVal.has_value())
        return false;
      const int32_t actorSpecies = actor ? actor->aivar[species] : 0;
      const int32_t selfSpecies  = self  ? self->aivar[species]  : 0;
      return actorSpecies == *speciesVal || selfSpecies == *speciesVal;
      }
    if(const auto npcRt = reg.runtimeIdOfNpc(targetStr)) {
      const uint32_t actorId = uint32_t(hlp_getinstanceid(actor));
      return actorId == *npcRt || (actor && actor->symbol_index() == *npcRt);
      }
    const size_t colon = targetStr.find(':');
    const std::string_view sym = (colon != std::string_view::npos) ? targetStr.substr(colon + 1) : targetStr;
    const auto symId = storyNpcId(toUpper(sym));
    return symId.has_value() && uint32_t(hlp_getinstanceid(actor)) == *symId;
    };
  auto matchesDefTalent = [&](const modkit::TrophyDef& def) -> bool {
    if(def.talent.empty() || def.talent == "unconditional")
      return true;
    if(def.talent.starts_with("random_")) {
      const size_t drawIdx = size_t(std::atoi(def.talent.substr(7).c_str()));
      if(drawIdx >= catalog.randomized.size())
        return false;
      const int32_t roll = std::get<ScriptVars::Array<int32_t>>(*runtimeState.find(catalog.randomized[drawIdx].result)).values[0];
      if(def.chanceThreshold < 0)
        return true;
      return def.chanceExact ? (roll == def.chanceThreshold) : (roll <= def.chanceThreshold);
      }
    if(std::all_of(def.talent.begin(), def.talent.end(), [](char c) { return c >= '0' && c <= '9'; })) {
      const size_t idx = size_t(std::atoi(def.talent.c_str()));
      return idx < talent.values.size() && talent.values[idx] == yes;
      }
    if(const auto talConst = intConstant(toUpper(def.talent))) {
      const size_t idx = size_t(*talConst);
      return idx < talent.values.size() && talent.values[idx] == yes;
      }
    return false;
    };
  auto grantDef = [&](const modkit::TrophyDef& def) {
    for(const auto& g : def.grants) {
      if(g.amount == 0 || g.chance <= 0.f)
        continue;
      if(g.chance < 1.f) {
        const int32_t threshold = int32_t(g.chance * 1000.f);
        if(hlp_random(1000) >= threshold)
          continue;
        }
      const auto* itemArch = reg.findItem(g.itemId);
      if(itemArch == nullptr || itemArch->disabled)
        continue;
      createinvitems(actor, int32_t(itemArch->runtimeId), int32_t(g.amount));
      }
    };

  const auto matches=[&](const Trophy& trophy) {
    if(trophy.match==Match::Instance)
      return hlp_getinstanceid(*ownedInstance(trophy.symbol))==hlp_getinstanceid(actor);
    const auto& npc=trophy.match==Match::ActorSpecies ? actor : self;
    return (npc ? npc->aivar[species] : 0)==deathTrophySpecies.at(trophy.symbol);
    };
  const auto grant=[&](const Trophy& trophy) {
    for(const auto& item : trophy.grants)
      createinvitems(actor,item.item,item.amount);
    };

  std::unordered_set<std::string> evaluatedTrophyIds;
  const auto choose=[&](const Trophies& choices,std::optional<int32_t> roll,std::string_view idPrefix) {
    auto markRemainingChoiceGroupEvaluated = [&](size_t fromIdx) {
      for(size_t i = fromIdx; i < choices.size(); ++i) {
        if(suppressedStockTrophies.contains(&choices[i])) {
          const std::string cid = std::string(idPrefix) + std::to_string(i);
          evaluatedTrophyIds.insert(canonicalTrophyKey(cid));
          }
        }
      };
    for(size_t rowIdx = 0; rowIdx < choices.size(); ++rowIdx) {
      const auto& trophy = choices[rowIdx];
      if(suppressedStockTrophies.contains(&trophy)) {
        const std::string cid = std::string(idPrefix) + std::to_string(rowIdx);
        evaluatedTrophyIds.insert(canonicalTrophyKey(cid));
        if(const auto* def = reg.findTrophy(cid); def != nullptr && !def->disabled) {
          if(matchesDefTalent(*def) && matchesDefTarget(def->target)) {
            grantDef(*def);
            markRemainingChoiceGroupEvaluated(rowIdx + 1);
            return;
            }
          }
        continue;
        }
      const bool chance=!trophy.chance || (trophy.chance->exact ? roll.value()==trophy.chance->threshold
                                                                : roll.value()<=trophy.chance->threshold);
      if(chance && matches(trophy)) {
        grant(trophy);
        markRemainingChoiceGroupEvaluated(rowIdx + 1);
        return;
        }
      }
    };

  for(const auto& taught : catalog.taught) {
    if(talent.values[taught.index]!=yes)
      continue;
    for(size_t rowIdx = 0; rowIdx < taught.trophies.size(); ++rowIdx) {
      const auto& trophy = taught.trophies[rowIdx];
      if(suppressedStockTrophies.contains(&trophy)) {
        const std::string cid = "base_gothic:trophy_taught_" + std::to_string(taught.index) + "_" + std::to_string(rowIdx);
        evaluatedTrophyIds.insert(canonicalTrophyKey(cid));
        if(const auto* def = reg.findTrophy(cid); def != nullptr && !def->disabled) {
          if(matchesDefTalent(*def) && matchesDefTarget(def->target))
            grantDef(*def);
          }
        continue;
        }
      if(matches(trophy))
        grant(trophy);
      }
    }
  choose(catalog.unconditional, std::nullopt, "base_gothic:trophy_unconditional_");
  // These draws advance the session RNG even for NPCs without any matching trophy.
  for(size_t drawIdx = 0; drawIdx < catalog.randomized.size(); ++drawIdx) {
    const auto& draw = catalog.randomized[drawIdx];
    const auto roll=hlp_random(draw.bound);
    std::get<ScriptVars::Array<int32_t>>(*runtimeState.find(draw.result)).values[0]=roll;
    for(size_t choiceIdx = 0; choiceIdx < draw.choices.size(); ++choiceIdx) {
      const std::string prefix = "base_gothic:trophy_rand_" + std::to_string(drawIdx) + "_" + std::to_string(choiceIdx) + "_";
      choose(draw.choices[choiceIdx], roll, prefix);
      }
    }

  if(!patchedTrophyIds.empty() || hasModAddedTrophies) {
    auto evalDef = [&](const modkit::TrophyDef& def) {
      if(def.disabled || !matchesDefTarget(def.target) || !matchesDefTalent(def))
        return;
      grantDef(def);
      };

    for(const auto& id : patchedTrophyIds) {
      if(const auto* def = reg.findTrophy(id)) {
        const std::string key = canonicalTrophyKey(def->id);
        if(!evaluatedTrophyIds.insert(key).second)
          continue;
        evalDef(*def);
        }
      }
    if(hasModAddedTrophies) {
      for(const auto& [id, def] : reg.trophies()) {
        if(def.ownerMod != "base_gothic" && def.ownerMod != "gothic") {
          if(evaluatedTrophyIds.contains(canonicalTrophyKey(id)))
            continue;
          evalDef(def);
          }
        }
      }
    }
  if(actor)
    actor->aivar[given]=yes;
  }

namespace {
enum class Kind { HoldItem, Brush, Eat, Drink, Joint, Spit, Wash, Hammer };

struct ItemRoutine {
  std::string_view state, point, item;
  Kind             kind;
  int32_t          enterState;
  int32_t          timerSeconds = -1;
  };

constexpr ItemRoutine itemRoutines[] = {
  {"ZS_PLAY_LUTE",      "STAND", "ITMI_LUTE",       Kind::HoldItem, 1},
  {"ZS_RAKE_FP",        "PICK",  "ITMI_RAKE",       Kind::HoldItem, 1},
  {"ZS_SMOKE_JOINT",    "STAND", "ITMI_JOINT",      Kind::Joint,    0, 5},
  {"ZS_SPIT_FIRE",      "STAND", "ITLSTORCHFIRESPIT", Kind::Spit,   0, 10},
  {"ZS_STAND_DRINKING", "STAND", "ITFO_BOOZE",      Kind::Drink,    0, 7},
  {"ZS_STAND_EATING",   "STAND", {},                Kind::Eat,      0, 5},
  {"ZS_STAND_SWEEPING", "SWEEP", "ITMI_BROOM",      Kind::HoldItem, 1},
  {"ZS_SWEEP_FP",       "SWEEP", "ITMI_BRUSH",      Kind::Brush,    1},
  {"ZS_WASH_FP",        "WASH",  {},                Kind::Wash,     0},
  {"ZS_GUARD_HAMMER",   "STAND", {},                Kind::Hammer,   0, 5},
  };

constexpr std::array<std::string_view,4> food={"ITFO_APPLE","ITFO_CHEESE","ITFO_BACON","ITFOMUTTON"};
constexpr std::array<std::string_view,4> eatingGesture={
  "T_FOOD_RANDOM_1","T_FOODHUGE_RANDOM_1","T_MEAT_RANDOM_1","T_MEAT_RANDOM_1"
  };
}

int32_t GameScript::giveInventoryItems(const std::shared_ptr<daedalus::INpc>& giver,
                                       const std::shared_ptr<daedalus::INpc>& taker, int32_t item, int32_t amount) {
  inventoryTransferVariables.amount = amount;
  inventoryTransferVariables.item = item;
  storyActorSlot("B_GIVEINVITEMS.TAKER")=taker;
  storyActorSlot("B_GIVEINVITEMS.GIVER")=giver;
  const auto held=std::dynamic_pointer_cast<daedalus::IItem>(storyActorSlot("ITEM"));
  const auto transfer = InventoryTransfer::run(findNpc(giver),findNpc(taker),uint32_t(item),amount,
                                              held ? std::string_view(held->name) : std::string_view{},inventoryTransferText);
  if(transfer.itemChanged)
    storeItem(transfer.item);
  if(transfer.itemName)
    inventoryTransferVariables.itemName = *transfer.itemName;
  if(transfer.notice) {
    inventoryTransferVariables.notice = transfer.notice->text;
    ai_printscreen(transfer.notice->text,-1,transfer.notice->y,inventoryTransferFont,2);
    }
  return transfer.value;
  }

bool GameScript::runItemRoutine(Npc& npc, std::string_view name, int& result) {
  using Phase=ActivityDefinitions::Phase;
  auto phase=Phase::Init;
  const auto callback=name;
  if(name.ends_with("_LOOP")) {
    phase=Phase::Loop;
    name.remove_suffix(5);
    }
  else if(name.ends_with("_END")) {
    phase=Phase::End;
    name.remove_suffix(4);
    }
  const auto it=std::find_if(std::begin(itemRoutines),std::end(itemRoutines),[name](const auto& activity) {
    return activity.state==name;
    });
  if(it==std::end(itemRoutines))
    return false;
  const auto& a=*it;
  result=LOOP_CONTINUE;
  // The position and meal choice are already saved in the NPC record.
  auto& foodChoice=npc.handle().aivar[18];
  auto& stage=npc.handle().aivar[19];
  constexpr auto held=0, enter=1, walking=2;
  const auto itemName=[&]() -> std::string_view {
    if(a.kind!=Kind::Eat)
      return a.item;
    return foodChoice>=0 && size_t(foodChoice)<food.size() ? food[size_t(foodChoice)] : std::string_view{};
    };
  const auto roll=[&](uint32_t bound) {
    const auto value=rollRandom(bound,&npc,true);
    setItemRuntimeInt(std::string(callback)+".RANDOM",int32_t(value));
    return value;
    };
  const auto animate=[&](std::string_view animation) {
    npc.aiPush(AiQueue::aiPlayAnimBs(animation,BS_ITEMINTERACT));
    };
  const auto use=[&](std::string_view item, int32_t state) {
    npc.aiPush(AiQueue::aiUseItemToState(int32_t(findItemInstance(item).value()),state));
    };
  if(phase==Phase::Init) {
    const auto ensureItem=[&](std::string_view item) {
      const auto id=uint32_t(findItemInstance(item).value());
      if(npc.itemCount(id)==0)
        storeItem(npc.addItem(id,1));
      };
    NpcActivityHost host(world(),npc,[this](std::string_view) {
      setPerceptionPreset(true);
      });
    ActivityDefinitions::resetForActivity(host,"PERCEPTION_SET_NORMAL");
    host.setWalkMode(1);
    const auto& wp=npc.handle().wp;
    if(a.kind==Kind::Brush ? host.nearestWaypoint()!=wp : host.distanceToWaypoint(wp)>500)
      host.gotoWaypoint(wp);
    if(a.kind==Kind::Eat) {
      stage=enter;
      const auto choice=roll(uint32_t(food.size()));
      ensureItem(food[choice]);
      foodChoice=int32_t(choice);
      }
    else {
      if(!a.item.empty())
        ensureItem(a.item);
      if(a.kind!=Kind::Brush && a.kind!=Kind::Spit)
        stage=enter;
      }
    return true;
    }
  if(phase==Phase::End) {
    if(a.kind==Kind::Wash)
      npc.aiPush(AiQueue::aiPlayAnim("T_WASH_2_STAND"));
    else if(a.kind==Kind::Hammer)
      npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_2_STAND"));
    else {
      if(a.kind==Kind::Eat)
        animate("T_POTION_RANDOM_2");
      if(const auto item=itemName(); !item.empty())
        use(item,-1);
      }
    return true;
    }
  const bool onPoint=a.kind!=Kind::Spit && npc.isOnFreePoint(a.point);
  if(onPoint) {
    npc.aiPush(AiQueue::aiAlignToFp());
    if(stage==walking)
      stage=enter;
    }
  else if(const auto* point=world().findFreePoint(npc,a.point)) {
    npc.aiPush(AiQueue::aiGoToPoint(*point));
    if(a.kind!=Kind::Spit)
      npc.aiPush(AiQueue::aiStandup());
    npc.aiPush(AiQueue::aiAlignToFp());
    if(a.kind!=Kind::Spit)
      stage=walking;
    }
  else {
    npc.aiPush(AiQueue::aiAlignToWp());
    if(a.kind!=Kind::Spit && stage==walking)
      stage=enter;
    }

  if(a.kind!=Kind::Spit && stage==enter) {
    if(a.kind==Kind::Wash) {
      if(onPoint) {
        npc.aiPush(AiQueue::aiAlignToFp());
        npc.aiPush(AiQueue::aiStandup());
        npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_WASH"));
        stage=held;
        }
      }
    else if(a.kind==Kind::Hammer) {
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_HGUARD"));
      stage=held;
      }
    else if(const auto item=itemName(); !item.empty()) {
      use(item,a.enterState);
      if(a.kind==Kind::Eat && foodChoice==0)
        animate("T_FOOD_RANDOM_2");
      stage=held;
      }
    }
  if(a.kind==Kind::Hammer && NpcEngineCalls::distanceToWaypoint(world(),npc,"NW_MONASTERY_SANCTUM_01")<=500) {
    const auto hammer=int32_t(findItemInstance("HOLY_HAMMER_MIS").value());
    if(npc.itemCount(uint32_t(hammer))==1) {
      npc.delItem(uint32_t(hammer),1);
      wld_insertitem(hammer,"FP_HAMMER");
      }
    }
  if(a.timerSeconds<0 || (a.kind!=Kind::Spit && stage!=held) || int32_t(npc.stateTime()/1000)<=a.timerSeconds)
    return true;

  switch(a.kind) {
    case Kind::Eat:
      animate(foodChoice>=0 && size_t(foodChoice)<eatingGesture.size() ? eatingGesture[size_t(foodChoice)] : eatingGesture[1]);
      break;
    case Kind::Drink: {
      const auto value=roll(10);
      if(value==0)
        animate("T_POTION_RANDOM_3");
      animate("T_POTION_RANDOM_1");
      if(value==1)
        animate("T_POTION_RANDOM_2");
      break;
      }
    case Kind::Joint:
      animate("T_JOINT_RANDOM_1");
      break;
    case Kind::Spit:
      use(a.item,5);
      use(a.item,0);
      break;
    case Kind::Hammer:
      if(roll(10)==0)
        npc.aiPush(AiQueue::aiPlayAnim("T_HGUARD_LOOKAROUND"));
      break;
    default:
      break;
    }
  npc.setStateTime(0);
  return true;
  }

void GameScript::runStockPickLock(int32_t success, int32_t brokenOrOpen) {
  setItemRuntimeInt("G_PICKLOCK.BBROKENOPEN",brokenOrOpen);
  setItemRuntimeInt("G_PICKLOCK.BSUCCESS",success);
  static constexpr std::pair<std::string_view,std::string_view> feedback[] = {
    {"HERO_LOCK_FAILURE_SOUND", "PRINT_PICKLOCK_FAILURE"},
    {"HERO_LOCK_BROKEN_SOUND", "PRINT_PICKLOCK_BROKEN"},
    {"HERO_LOCK_SUCCESS_SOUND", "PRINT_PICKLOCK_SUCCESS"},
    {"HERO_LOCK_UNLOCK_SOUND", "PRINT_PICKLOCK_UNLOCK"},
    };
  const auto& [sound,message]=feedback[2*size_t(success!=0)+size_t(brokenOrOpen!=0)];
  snd_play3d(std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF")),itemRuntimeText(sound));
  Gothic::inst().onPrint(itemRuntimeText(message));
  if(!success && brokenOrOpen) {
    const auto roll=hlp_random(100);
    setItemRuntimeInt("G_PICKLOCK.RND",roll);
    if(roll<=25) {
      const auto hero=std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
      npc_sendpassiveperc(hero,PERC_ASSESSQUIETSOUND,hero,hero);
      }
    }
  }

bool GameScript::invokeNativeMobState(uint32_t id, std::string_view name) {
  int32_t result=0;
  bool failed=false;
  if(!invokeStockProgram(id,result,&failed))
    return false;
  if(failed)
    throw std::runtime_error("prepared MOBSI action failed "+std::string(name));
  return true;
  }
