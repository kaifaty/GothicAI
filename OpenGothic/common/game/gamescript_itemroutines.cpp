#include "gamescript.h"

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

  Npc* actorNpc = findNpc(actor);
  Npc* selfNpc  = findNpc(self);
  modkit::RpgTrophyRuntime::MatchContext trophyCtx;
  trophyCtx.selfActor       = selfNpc;
  trophyCtx.aivarSpeciesIdx = int32_t(species);
  trophyCtx.aivarGivenIdx   = int32_t(given);
  trophyCtx.intConstant     = [this](std::string_view k) { return intConstant(k); };
  trophyCtx.symbolNpcId     = [this](std::string_view k) { return storyNpcId(k); };
  trophyCtx.hasTalentIndex  = [&](size_t idx) { return idx < talent.values.size() && talent.values[idx] == yes; };
  trophyCtx.randomDrawRoll  = [&](size_t drawIdx) -> std::optional<int32_t> {
    if(drawIdx >= catalog.randomized.size())
      return std::nullopt;
    return std::get<ScriptVars::Array<int32_t>>(*runtimeState.find(catalog.randomized[drawIdx].result)).values[0];
    };
  const auto trophyRng = [this](uint32_t bound, const Npc*) -> uint32_t {
    return uint32_t(hlp_random(int32_t(bound)));
    };
  const auto trophyGrant = [this, &actor](Npc&, uint32_t itemRt, uint32_t amt) {
    createinvitems(actor, int32_t(itemRt), int32_t(amt));
    };

  auto canonicalTrophyKey = [](std::string_view id) {
    const std::string alias = modkit::ContentRegistry::canonicalAliasId(id);
    return alias.empty() ? std::string(id) : alias;
    };
  auto matchesDefTarget = [&](std::string_view targetStr) -> bool {
    return actorNpc != nullptr && modkit::RpgTrophyRuntime::matchesTarget(*actorNpc, targetStr, reg, trophyCtx);
    };
  auto matchesDefTalent = [&](const modkit::TrophyDef& def) -> bool {
    return modkit::RpgTrophyRuntime::matchesTalent(def, trophyCtx);
    };
  auto grantDef = [&](const modkit::TrophyDef& def) {
    if(actorNpc != nullptr)
      modkit::RpgTrophyRuntime::grantTrophy(*actorNpc, def, reg, trophyRng, trophyGrant);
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

int32_t GameScript::giveInventoryItems(const std::shared_ptr<daedalus::INpc>& giver,
                                       const std::shared_ptr<daedalus::INpc>& taker, int32_t item, int32_t amount) {
  inventoryTransferVariables.amount = amount;
  inventoryTransferVariables.item = item;
  storyActorSlot("B_GIVEINVITEMS.TAKER")=taker;
  storyActorSlot("B_GIVEINVITEMS.GIVER")=giver;
  const auto held=std::dynamic_pointer_cast<daedalus::IItem>(storyActorSlot("ITEM"));
  const auto transfer = modkit::RpgInventoryTransfer::run(findNpc(giver),findNpc(taker),uint32_t(item),amount,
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
  return modkit::RpgRoutineRuntime::runItemBehavior(world(), npc, name, result, makeRoutineCallbacks(npc));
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
