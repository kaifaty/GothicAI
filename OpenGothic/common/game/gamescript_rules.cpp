#include "gamescript.h"

#include <Tempest/Log>

#include "basestore.h"
#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/gamesession.h"

#include "damagecalculator.h"
#include "definitions/fightaidefinitions.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "npcactivityhost.h"
#include "gothic.h"
#include "physics/dynamicworld.h"
#include "world/benchhooks.h"

#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <unordered_map>
#include <variant>
#include <array>

namespace {
constexpr std::string_view bartokOrcGreeting = "DIA_Bartok_Angekommen_04_02";
constexpr std::string_view cookCleaverGreeting = "Hackebeil_01_00";
}

std::string_view GameScript::symbolName(size_t id) {
  return id<=UINT32_MAX ? storySymbolName(uint32_t(id)) : std::string_view{};
  }

ScriptFn GameScript::findFunction(std::string_view name) {
  if(const auto id = storyScriptFunctionId(name))
    return ScriptFn(*id);
  return modRoutineRuntime.findPhaseFunction(name);
  }

bool GameScript::usesNativeQuietSound(ScriptFn callback) const {
  return callback.isValid() && callback==quietSound.callback && activityEvents && !floorDefer.active() &&
         ActivityDefinitionRuntime::mode()!=ActivityDefinitionRuntime::Mode::Off;
  }

bool GameScript::nativeRoomReactionsEnabled() const {
  return nativeRoutineProgram && activityEvents && !floorDefer.active() &&
         ActivityDefinitionRuntime::mode()!=ActivityDefinitionRuntime::Mode::Off;
  }

bool GameScript::invokeNativeRoomPerception(std::string_view name, NpcActivityProbe::Phase& phase) {
  if((name!="B_EXITIFROOMLEFT" && name!="B_ASSESSPORTALCOLLISION" && name!="B_CLEARROOMTALK") ||
     !nativeRoomReactionsEnabled())
    return false;
  phase.fromRecord();
  if(name=="B_EXITIFROOMLEFT")
    phase.result = runExitIfRoomLeft();
  else if(name=="B_ASSESSPORTALCOLLISION")
    runPortalCollisionReaction();
  else
    runClearRoomTalk();
  return true;
  }

void GameScript::loadNativeRoomReaction() {
  using Actor=std::shared_ptr<daedalus::INpc>;
  nativeExternals.insert_or_assign("B_ASSESSENTERROOM",storygraph::makeNativeInternal(std::function<int32_t()>{
    [this] { return runEnterRoomReaction(); }}));
  nativeExternals.insert_or_assign("C_NPCISBOTHEREDBYPLAYERROOMGUILD",
    storygraph::makeNativeInternal(std::function<int32_t(Actor)>{
      [this](Actor npc) { return int32_t(isBotheredByPlayerRoomGuild(npc)); }}));
  }

void GameScript::setPerceptionPreset(bool normal) {
  setPerceptionPreset(normal,nativeNpc("SELF"));
  }

void GameScript::setPerceptionPreset(bool normal,const std::shared_ptr<daedalus::INpc>& self) {
  if(self==nullptr)
    return;
  self->senses = int32_t(SensesBit::SENSE_SEE | SensesBit::SENSE_HEAR);
  self->senses_range = crimePercDistInt("PERC_DIST_ACTIVE_MAX");
  if(normal) {
    const bool gateGuard = isGateGuard(self);
    const bool knowsInfo = npc_knowsinfo(self,1);
    npc_setperctime(self,gateGuard || knowsInfo ? 0.3f : 1.f);
    }

  static constexpr struct {
    PercType perception;
    std::string_view callback;
    bool normalOnly;
    } callbacks[] = {
    {PERC_ASSESSPLAYER,    "B_ASSESSPLAYER",          true},
    {PERC_ASSESSENEMY,     "B_ASSESSENEMY",           true},
    {PERC_ASSESSMAGIC,     "B_ASSESSMAGIC",           false},
    {PERC_ASSESSDAMAGE,    "B_ASSESSDAMAGE",          false},
    {PERC_ASSESSMURDER,    "B_ASSESSMURDER",          false},
    {PERC_ASSESSTHEFT,     "B_ASSESSTHEFT",           false},
    {PERC_ASSESSUSEMOB,    "B_ASSESSUSEMOB",          false},
    {PERC_ASSESSENTERROOM, "B_ASSESSPORTALCOLLISION", false},
    {PERC_ASSESSTHREAT,    "B_ASSESSTHREAT",          true},
    {PERC_DRAWWEAPON,      "B_ASSESSDRAWWEAPON",      true},
    {PERC_ASSESSFIGHTSOUND,"B_ASSESSFIGHTSOUND",      true},
    {PERC_ASSESSQUIETSOUND,"B_ASSESSQUIETSOUND",      true},
    {PERC_ASSESSWARN,      "B_ASSESSWARN",            true},
    {PERC_ASSESSTALK,      "B_ASSESSTALK",            true},
    {PERC_MOVEMOB,         "B_MOVEMOB",               true},
    };
  for(const auto& entry : callbacks) {
    if(normal || !entry.normalOnly)
      npc_percenable(self,entry.perception,int(findFunction(entry.callback).ptr));
    }
  }

void GameScript::clearPerceptions(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("B_CLEARPERCEPTIONS.SLF") = self;
  static constexpr PercType clear[] = {
    PERC_ASSESSPLAYER, PERC_ASSESSENEMY, PERC_ASSESSBODY, PERC_ASSESSMAGIC, PERC_ASSESSDAMAGE, PERC_ASSESSMURDER,
    PERC_ASSESSTHEFT, PERC_ASSESSUSEMOB, PERC_ASSESSENTERROOM, PERC_ASSESSTHREAT, PERC_DRAWWEAPON,
    PERC_ASSESSFIGHTSOUND, PERC_ASSESSQUIETSOUND, PERC_ASSESSWARN, PERC_ASSESSTALK, PERC_MOVEMOB,
    PERC_ASSESSOTHERSDAMAGE, PERC_ASSESSSTOPMAGIC, PERC_ASSESSSURPRISE,
    };
  for(const auto perception : clear)
    npc_percdisable(self,perception);
  }

bool GameScript::isGateGuard(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("C_NPCISGATEGUARD.SLF") = self;
  return npc_isinstate(self,int(findFunction("ZS_GUARD_PASSAGE").ptr));
  }

bool GameScript::isBotheredByPlayerRoomGuild(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("C_NPCISBOTHEREDBYPLAYERROOMGUILD.SLF") = self;
  const auto portalGuild = wld_getplayerportalguild();
  setNpcRuleInt("C_NPCISBOTHEREDBYPLAYERROOMGUILD.PORTALGUILD",portalGuild);
  const auto npcGuild = self ? int32_t(self->guild) : int32_t(GIL_NONE);
  const bool allied = wld_getguildattitude(npcGuild,portalGuild)==ATT_FRIENDLY;
  return (allied || npcGuild==portalGuild) && portalGuild>int32_t(GIL_NONE);
  }

bool GameScript::isPlayerFakeBandit(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_PLAYERISFAKEBANDIT.OTH") = other;
  storyActorSlot("C_PLAYERISFAKEBANDIT.SLF") = self;
  constexpr size_t ignoresArmor = 73; // AIV_IGNORESARMOR in the verified program
  constexpr size_t ignoresFakeGuild = 70; // AIV_IGNORESFAKEGUILD
  const auto guild = self ? uint32_t(self->guild) : GIL_NONE;
  if(self && (self->aivar[ignoresArmor]==1 || self->aivar[ignoresFakeGuild]==1 || guild==GIL_PIR))
    return false;

  auto armorIdOrSymbol = [&](const std::shared_ptr<daedalus::IItem>& item) -> std::string_view {
    if(!item)
      return {};
    const auto sym = storySymbolName(item->symbol_index());
    if(!sym.empty())
      return sym;
    if(const auto* arch = owner.contentRegistry().findItemByRuntimeId(item->symbol_index()))
      return arch->id;
    return {};
    };
  const bool useModDisguises = owner.contentRegistry().isFrozen() && owner.contentRegistry().hasCustomRules();

  if(npc_hasequippedarmor(other)) {
    const auto armor = npc_getequippedarmor(other);
    storyActorSlot("C_PLAYERISFAKEBANDIT.ITM") = armor;
    if(useModDisguises && (activeRules().crime.disguises.hasBanditArmors || !activeRules().crime.disguises.banditArmors.empty()))
      return modkit::RpgCrimeRules::isFakeBanditArmor(activeRules(), armorIdOrSymbol(armor));
    const bool heavyBandit = hlp_isitem(armor,int(findSymbolIndex("ITAR_BDT_H")));
    const bool thorus = hlp_isitem(armor,int(findSymbolIndex("ITAR_THORUS_ADDON")));
    const bool mediumBandit = hlp_isitem(armor,int(findSymbolIndex("ITAR_BDT_M")));
    return heavyBandit || thorus || mediumBandit;
    }

  return npcRuleInt("PLAYER_HASTALKEDTOBANDITCAMP")==1 &&
         currentStoryWorld==npcRuleInt("ADDONWORLD_ZEN") && guild==GIL_BDT;
  }

bool GameScript::isPlayerFakePirate(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  constexpr size_t ignoresArmor = 73; // AIV_IGNORESARMOR
  constexpr size_t ignoresFakeGuild = 70; // AIV_IGNORESFAKEGUILD
  storyActorSlot("C_PLAYERISFAKEPIRATE.OTH") = other;
  storyActorSlot("C_PLAYERISFAKEPIRATE.SLF") = self;
  if(self && (self->aivar[ignoresArmor]==1 || self->aivar[ignoresFakeGuild]==1))
    return false;
  const auto currentOther = nativeNpc("OTHER");
  if(!npc_hasequippedarmor(currentOther))
    return false;
  const auto armor = npc_getequippedarmor(other);
  storyActorSlot("C_PLAYERISFAKEPIRATE.ITM") = armor;
  if(owner.contentRegistry().isFrozen() && owner.contentRegistry().hasCustomRules() &&
     (activeRules().crime.disguises.hasPirateArmors || !activeRules().crime.disguises.pirateArmors.empty())) {
    std::string_view armorSym = armor ? storySymbolName(armor->symbol_index()) : std::string_view{};
    if(armorSym.empty() && armor) {
      if(const auto* arch = owner.contentRegistry().findItemByRuntimeId(armor->symbol_index()))
        armorSym = arch->id;
      }
    return modkit::RpgCrimeRules::isFakePirateArmor(activeRules(), armorSym);
    }
  return hlp_isitem(armor,int(findSymbolIndex("ITAR_PIR_H_ADDON"))) ||
         hlp_isitem(armor,int(findSymbolIndex("ITAR_PIR_M_ADDON"))) ||
         hlp_isitem(armor,int(findSymbolIndex("ITAR_PIR_L_ADDON")));
  }

bool GameScript::hasFakeGuild(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_PLAYERHASFAKEGUILD.OTH") = other;
  storyActorSlot("C_PLAYERHASFAKEGUILD.SLF") = self;
  const auto armor = npc_getequippedarmor(other);
  storyActorSlot("C_PLAYERHASFAKEGUILD.ITM") = armor;
  setNpcRuleInt("C_PLAYERHASFAKEGUILD.NSC_COMMENTRANGERARMOR",1);
  constexpr size_t ignoresArmor = 73; // AIV_IGNORESARMOR
  constexpr size_t ignoresFakeGuild = 70; // AIV_IGNORESFAKEGUILD
  if(self && (self->aivar[ignoresArmor]==1 || self->aivar[ignoresFakeGuild]==1))
    return false;
  // This guard check reads global SELF. The rest of the rule uses SLF and OTH.
  if(isGateGuard(nativeNpc("SELF")))
    return false;
  const bool fakeBandit = isPlayerFakeBandit(self,other);
  const auto listenerGuild = self ? self->guild : int32_t(GIL_NONE);
  const bool hasArmor = npc_hasequippedarmor(other);
  if(fakeBandit && listenerGuild==GIL_BDT)
    return !hasArmor;
  if(!hasArmor || other->guild!=listenerGuild)
    return false;

  std::string_view armorSym = armor ? storySymbolName(armor->symbol_index()) : std::string_view{};
  if(armorSym.empty() && armor) {
    if(const auto* arch = owner.contentRegistry().findItemByRuntimeId(armor->symbol_index()))
      armorSym = arch->id;
    }
  const bool useModDisguises = owner.contentRegistry().isFrozen() && owner.contentRegistry().hasCustomRules();
  const auto& rulesRef = activeRules();

  if(useModDisguises && (rulesRef.crime.disguises.hasRangerArmors || !rulesRef.crime.disguises.rangerArmors.empty())) {
    if(modkit::RpgCrimeRules::isRangerArmor(rulesRef, armorSym))
      return npcRuleInt("C_PLAYERHASFAKEGUILD.NSC_COMMENTRANGERARMOR")==1;
    } else if(hlp_isitem(armor,int(findSymbolIndex("ITAR_RANGER_ADDON")))) {
    return npcRuleInt("C_PLAYERHASFAKEGUILD.NSC_COMMENTRANGERARMOR")==1;
    }

  if(useModDisguises && rulesRef.crime.disguises.guildArmors.contains(std::to_string(listenerGuild)))
    return !modkit::RpgCrimeRules::matchesGuildArmor(rulesRef, uint32_t(listenerGuild), armorSym);

  const auto wears = [&](std::initializer_list<std::string_view> items) {
    return std::ranges::any_of(items,[&](std::string_view item) {
      return hlp_isitem(armor,int(findSymbolIndex(item)));
      });
    };
  const auto mercenaryArmor = [&] { return wears({"ITAR_SLD_L","ITAR_SLD_M","ITAR_SLD_H"}); };
  switch(listenerGuild) {
    case GIL_NONE:
      return !wears({"ITAR_LEATHER_L","ITAR_BAU_M","ITAR_BAU_L","ITAR_VLK_H","ITAR_VLK_M","ITAR_VLK_L"});
    case GIL_MIL:
      return !wears({"ITAR_MIL_M","ITAR_MIL_L"});
    case GIL_PAL:
      return !wears({"ITAR_PAL_H","ITAR_PAL_M"});
    case GIL_SLD:
      return !mercenaryArmor();
    case GIL_DJG:
      return !mercenaryArmor() && !wears({"ITAR_DJG_CRAWLER","ITAR_DJG_H","ITAR_DJG_M","ITAR_DJG_L"});
    case GIL_NOV:
      return !wears({"ITAR_NOV_L"});
    case GIL_KDF:
      return !wears({"ITAR_KDF_H","ITAR_KDF_L"});
    default:
      return true;
    }
  }

void GameScript::desynchronizeNpc() {
  const auto delay = hlp_random(1000);
  setNpcRuleInt("B_MM_DESYNCHRONIZE.MSEC",delay);
  ai_waitms(nativeNpc("SELF"),delay);
  }

void GameScript::sayToNpc(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other,
                         std::string_view line, bool overlay) {
  const auto text = overlay ? "B_SAY_OVERLAY.TEXT" : "B_SAY.TEXT";
  setNpcRuleString(text,line);
  storyActorSlot(overlay ? "B_SAY_OVERLAY.OTH" : "B_SAY.OTH") = other;
  storyActorSlot(overlay ? "B_SAY_OVERLAY.SLF" : "B_SAY.SLF") = self;
  if(overlay)
    ai_outputsvm_overlay(self,other,npcRuleString(text));
  else
    ai_outputsvm(self,other,npcRuleString(text));
  }

void GameScript::turnToNpc(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("B_TURNTONPC.OTH") = other;
  storyActorSlot("B_TURNTONPC.SLF") = self;
  ai_turntonpc(self,other);
  }

void GameScript::lookAtNpc(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("B_LOOKATNPC.OTH") = other;
  storyActorSlot("B_LOOKATNPC.SLF") = self;
  stopLookAtNpc(self);
  ai_lookatnpc(self,other);
  }

void GameScript::stopLookAtNpc(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("B_STOPLOOKAT.SLF") = self;
  const auto target = npc_getlookattarget(self);
  storyActorSlot("B_STOPLOOKAT.TARGET") = target;
  if(hlp_isvalidnpc(target))
    ai_stoplookat(self);
  }

void GameScript::queueItemUse(const std::shared_ptr<daedalus::INpc>& self, int32_t item) {
  setNpcRuleInt("B_USEITEM.ITMINSTANCE",item);
  storyActorSlot("B_USEITEM.SLF") = self;
  if(npcBodyStateContains(self,BS_SIT))
    return;
  const auto target = npc_getlookattarget(self);
  storyActorSlot("B_USEITEM.TARGET") = target;
  const bool looking = hlp_isvalidnpc(target);
  if(looking)
    stopLookAtNpc(self);
  ai_useitem(self,item);
  if(looking)
    lookAtNpc(self,target);
  }

void GameScript::resetRoutineNpc(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("B_RESETALL.SLF") = self;
  stopLookAtNpc(self);
  ai_removeweapon(self);
  }

bool GameScript::npcBodyStateContains(const std::shared_ptr<daedalus::INpc>& self, int32_t state) {
  setNpcRuleInt("C_BODYSTATECONTAINS.BODYSTATE",state);
  storyActorSlot("C_BODYSTATECONTAINS.SLF") = self;
  return ActivityDefinitions::bodyStateContains(npc_getbodystate(self),state);
  }

int32_t GameScript::runEnterRoomReaction() {
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto inState = [&](std::string_view state) { return npc_isinstate(self,int(findFunction(state).ptr)); };
  const auto hasBodyState = [&](const std::shared_ptr<daedalus::INpc>& actor, int32_t state) {
    return ActivityDefinitions::bodyStateContains(npc_getbodystate(actor),state);
    };

  const auto guild = wld_getplayerportalguild();
  setNpcRuleInt("B_ASSESSENTERROOM.PORTALGUILD",guild);
  if(guild!=int32_t(GIL_PUBLIC) && guild>int32_t(GIL_NONE) && npcRuleInt("PLAYER_LEFTROOMCOMMENT")==1 && npc_isplayer(other()))
    setNpcRuleInt("PLAYER_LEFTROOMCOMMENT",0);

  if(npc_getdisttonpc(self,other())>1000)
    return 0;
  const bool listenerInRoom = npc_getportalguild(self)>=int32_t(GIL_NONE);
  if(listenerInRoom && !npc_isinplayersroom(self))
    return 0;
  if(npc_isinstate(self,int(ZS_Attack)) || isGateGuard(self) || !npc_isplayer(other()))
    return 0;
  if(int32_t(self->type)==npcRuleInt("NPCTYPE_FRIEND") || npc_getattitude(self,other())==ATT_FRIENDLY)
    return 0;

  const auto source = other();
  if(hasBodyState(source,BS_STAND) || hasBodyState(source,BS_SNEAK)) {
    const bool observing = inState("ZS_OBSERVEPLAYER");
    const bool canSee = npc_canseenpc(self,other());
    if(!observing && !canSee)
      return 0;
    }
  if(self->guild==GIL_NONE)
    return 0;
  const bool sleeping = inState("ZS_SLEEP");
  const bool sameRoom = npc_isinplayersroom(self);
  if(sleeping && !sameRoom)
    return 0;

  const bool publicRoom = sameRoom && npcRuleInt("B_ASSESSENTERROOM.PORTALGUILD")==int32_t(GIL_PUBLIC);
  if(publicRoom) {
    if(inState("ZS_OBSERVEPLAYER"))
      return 0;
    if(hasBodyState(self,BS_LIE))
      desynchronizeNpc();
    static constexpr std::string_view interruptible[] = {
      "ZS_STAND_WP", "ZS_STAND_GUARDING", "ZS_STAND_EATING", "ZS_STAND_DRINKING", "ZS_STAND_ARMSCROSSED",
      "ZS_SMOKE_JOINT", "ZS_SMALLTALK", "ZS_SLEEP", "ZS_SIT_THRONE", "ZS_SIT_CHAIR", "ZS_SIT_CAMPFIRE",
      "ZS_SIT_BENCH", "ZS_READ_BOOKSTAND", "ZS_POTION_ALCHEMY",
      };
    if(!std::ranges::any_of(interruptible,inState))
      return 0;
    }
  else if(!isBotheredByPlayerRoomGuild(self)) {
    return 0;
    }

  npc_clearaiqueue(self);
  clearPerceptions(self);
  if(publicRoom)
    ai_startstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr),hasBodyState(self,BS_SIT) ? 0 : 1,"");
  else
    ai_startstate(self,int(findFunction("ZS_CLEARROOM").ptr),1,"");
  return 1;
  }

void GameScript::runPortalCollisionReaction() {
  setNpcRuleInt("B_ASSESSPORTALCOLLISION.FORMERPORTALGUILD",wld_getformerplayerportalguild());
  if(runEnterRoomReaction()!=0)
    return;

  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  const auto body = npc_getbodystate(other);
  const bool onFeet = ActivityDefinitions::bodyStateContains(body,BS_STAND) ||
                      ActivityDefinitions::bodyStateContains(body,BS_SNEAK);
  const bool visible = npc_canseenpc(self,other);
  if(onFeet && !visible)
    return;

  npc_perceiveall(self);
  // On success the original query replaces OTHER with the NPC already clearing the room.
  if(wld_detectnpcex(self,-1,int(findFunction("ZS_CLEARROOM").ptr),-1,0))
    return;

  const int32_t guild = int32_t(self->guild);
  const int32_t formerGuild = npcRuleInt("B_ASSESSPORTALCOLLISION.FORMERPORTALGUILD");
  const bool alliedToFormerRoom = wld_getguildattitude(guild,formerGuild)==ATT_FRIENDLY;
  if(!alliedToFormerRoom && guild!=formerGuild)
    return;
  const bool friendOfPlayer = self->type==NpcType::G2_FRIEND && npc_isplayer(other);
  const int32_t otherGuild = other ? int32_t(other->guild) : int32_t(GIL_NONE);
  if(friendOfPlayer || wld_getguildattitude(guild,otherGuild)==ATT_FRIENDLY || guild==GIL_NONE)
    return;

  if(alliedToFormerRoom && (formerGuild==GIL_SLD || formerGuild==GIL_MIL)) {
    const auto reason = npcRuleInt("AR_LEFTPORTALROOM");
    startNpcAttack(self,other,reason,0);
    return;
    }

  constexpr size_t seenLeftRoom = 21; // AIV_SEENLEFTROOM in the verified program
  self->aivar[seenLeftRoom] = 1;
  npc_clearaiqueue(self);
  clearPerceptions(self);
  ai_startstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr),0,"");
  }

void GameScript::runClearRoomTalk() {
  const auto self = nativeNpc("SELF");
  const bool wantsAttack = wantsToAttackRoomIntruder(self);
  sayToNpc(self,nativeNpc("OTHER"),
           wantsAttack ? "$GETOUTOFHERE" : "$WHYAREYOUINHERE");
  }

void GameScript::runQuietSoundReaction(Npc& listener) {
  const auto* source = findNpc(nativeNpc("OTHER"));
  if(source==nullptr)
    return;
  const auto height = NpcEngineCalls::heightDifference(listener,*source);
  if(height>quietSound.heightLimit ||
     (height>quietSound.indoorHeightLimit && wld_getplayerportalguild()>=int32_t(GIL_NONE)))
    return;

  const bool roomReaction = runEnterRoomReaction()!=0;
  const auto self = std::static_pointer_cast<daedalus::INpc>(listener.handlePtr());
  const bool gateGuard = isGateGuard(self);
  if(roomReaction || gateGuard)
    return;

  const auto hostileToSource = [&] {
    const auto* other = findNpc(nativeNpc("OTHER"));
    return other!=nullptr && personAttitude(listener,*other)==ATT_HOSTILE;
    };
  const bool importantInfo = npc_checkinfo(self,1);
  const bool hostile = hostileToSource();
  if(!importantInfo && !hostile)
    return;

  constexpr size_t enemyOverride = 61; // AIV_ENEMYOVERRIDE in the verified program
  const bool bandit = listener.handle().guild==GIL_BDT;
  const auto currentSelf = nativeNpc("SELF");
  const bool fakeBandit = isPlayerFakeBandit(currentSelf,nativeNpc("OTHER"));
  const bool overrideEnemy = listener.handle().aivar[enemyOverride]==1;
  const bool stillHostile = hostileToSource();
  if(((bandit && fakeBandit) || overrideEnemy) && stillHostile)
    return;
  if(listener.canSeeSource())
    return;

  listener.clearAiQueue();
  clearPerceptions(nativeNpc("SELF"));
  ai_startstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr),1,"");
  }

bool GameScript::nativeHumanPerceptionsEnabled() const {
  return activityEvents && !floorDefer.active() && ActivityDefinitionRuntime::mode()!=ActivityDefinitionRuntime::Mode::Off;
  }

void GameScript::setCombatAttitude(const std::shared_ptr<daedalus::INpc>& npc,int32_t attitude) {
  setNpcRuleInt("B_SETATTITUDE.ATT",attitude);
  storyActorSlot("B_SETATTITUDE.SLF") = npc;
  npc_setattitude(npc,attitude);
  npc_settempattitude(npc,attitude);
  }

void GameScript::loadNativeHumanPerceptions() {
  if(!nativeRoutineProgram)
    return;
  bindCrimeGlobals();
  drawWeaponCallback = findFunction("B_ASSESSDRAWWEAPON");
  threatCallback = findFunction("B_ASSESSTHREAT");
  warnCallback = findFunction("B_ASSESSWARN");
  fightSoundCallback = findFunction("B_ASSESSFIGHTSOUND");
  fightDefeatCallback = findFunction("B_ASSESSDEFEAT");
  cheerFightCallback = findFunction("B_CHEERFIGHT");
  damageCallback = findFunction("B_ASSESSDAMAGE");
  enemyCallback = findFunction("B_ASSESSENEMY");
  playerCallback = findFunction("B_ASSESSPLAYER");
  followPlayerCallback = findFunction("B_ASSESSFOLLOWPLAYER");
  guidePlayerCallback = findFunction("B_ASSESSGUIDEPLAYER");
  followFightSoundCallback = findFunction("B_ASSESSFOLLOWFIGHTSOUND");
  guideFightSoundCallback = findFunction("B_ASSESSGUIDEFIGHTSOUND");
  theftCallback = findFunction("B_ASSESSTHEFT");
  useMobCallback = findFunction("B_ASSESSUSEMOB");
  moveMobCallback = findFunction("B_MOVEMOB");
  surpriseCallback = findFunction("B_ASSESSSURPRISE");
  murderCallback = findFunction("B_ASSESSMURDER");
  stopShortZapCallback = findFunction("B_STOPSHORTZAPPED");
  restartTentacleCallback = findFunction("B_RESTARTGREENTENTACLE");
  const auto bind = [this]<class R,class... P>(std::string_view name,const std::function<R(P...)>& callback) {
    nativeExternals.insert_or_assign(std::string(name),storygraph::makeNativeInternal(callback));
    };
  bind("PERCEPTION_SET_NORMAL",std::function<void()>{[this] { setPerceptionPreset(true); }});
  bind("PERCEPTION_SET_MINIMAL",std::function<void()>{[this] { setPerceptionPreset(false); }});
  bind("B_ASSESSDRAWWEAPON",std::function<int32_t()>{[this] { return runDrawWeaponReaction(); }});
  bind("B_ASSESSDAMAGE",std::function<void()>{[this] { runDamageReaction(); }});
  bind("B_ASSESSENEMY",std::function<int32_t()>{[this] { return runEnemyReaction(); }});
  bind("B_ASSESSPLAYER",std::function<void()>{[this] { runPlayerAssessment(); }});
  bind("B_ASSESSFIGHTSOUND",std::function<void()>{[this] { runFightSoundReaction(); }});
  bind("B_ASSESSGUIDEPLAYER",std::function<void()>{[this] { runGuidePlayerAssessment(); }});
  bind("C_DIEGOTOOFAR",std::function<int32_t(int32_t)>{[this](int32_t tolerance) {
    return diegoRouteBoundary(tolerance);
    }});
  bind("B_VALIDATEOTHER",std::function<void()>{[this] {
    validateCombatTarget(nativeNpc("SELF"));
    }});
  using Actor = std::shared_ptr<daedalus::INpc>;
  bind("B_ATTACK",std::function<void(Actor,Actor,int32_t,int32_t)>{
    [this](const Actor& self,const Actor& other,int32_t reason,int32_t wait) {
      startNpcAttack(self,other,reason,wait);
      }});
  bind("C_ISUSEDMOBMYPOSSESSION",std::function<int32_t(Actor,Actor)>{
    [this](const Actor& self,const Actor& other) { return usedMobIsPossession(self,other); }});
  bind("C_ISTAKENITEMMYPOSSESSION",std::function<int32_t(Actor,Actor,std::shared_ptr<daedalus::IItem>)>{
    [this](const Actor& self,const Actor& other,const auto& item) { return takenItemIsPossession(self,other,item); }});
  bind("C_WANTTOATTACKTHIEF",std::function<int32_t(Actor,Actor)>{
    [this](const Actor& self,const Actor& other) { return wantsToAttackThief(self,other); }});
  bind("B_GHOSTSPECIALDAMAGE",std::function<int32_t(Actor,Actor)>{[this](const Actor& attacker,const Actor& defender) {
    ghostSpecialDamage(attacker,defender);
    return 0;
    }});
  bind("B_BELIARSWEAPONSPECIALDAMAGE",std::function<void(Actor,Actor)>{[this](const Actor& attacker,const Actor& defender) {
    beliarWeaponSpecialDamage(attacker,defender);
    }});
  bind("C_SCHASREADIEDBELIARSWEAPON",std::function<int32_t()>{[this] { return hasReadiedBeliarWeapon(); }});
  bind("C_ISITEMBELIARSWEAPON",std::function<int32_t(std::shared_ptr<daedalus::IItem>)>{
    [this](const auto& weapon) { return isBeliarWeaponItem(weapon); }});
  bind("C_NPCISTOUGHGUY",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return isToughGuy(npc);
    }});
  bind("C_REFUSETALK",std::function<int32_t(Actor,Actor)>{[this](const Actor& npc,const Actor& other) {
    return refusesTalk(npc,other);
    }});
  bind("C_IAMCANYONRAZOR",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return isCanyonRazor(npc);
    }});
  bind("C_DROPUNCONSCIOUS",std::function<int32_t()>{[this] { return dropsUnconsciousNpc(); }});
  bind("B_COUNTCANYONRAZOR",std::function<void()>{[this] { showRemainingCanyonRazors(); }});
  bind("C_WANTTOCALLGUARDS",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return wantsToCallGuards(npc);
    }});
  bind("B_CALLGUARDS",std::function<void()>{[this] { callGuards(); }});
  bind("C_BEKLAUEN",std::function<int32_t(int32_t,int32_t)>{[this](int32_t dexterity, int32_t gold) {
    return canPickpocket(dexterity,gold);
    }});
  bind("B_BEKLAUEN",std::function<void()>{[this] { attemptPickpocket(); }});
  bind("B_GIVETHIEFXP",std::function<void()>{[this] { givePickpocketXp(); }});
  bind("B_RESETTHIEFLEVEL",std::function<void()>{[this] { decrementPickpocketVictimCount(); }});
  bind("C_WANTTOFLEE",std::function<int32_t(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    rememberFleeCheck(self,other);
    return 0;
    }});
  bind("C_NPCRANSACKSALWAYS",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return alwaysRansacks(npc);
    }});
  bind("C_WANTTORANSACK",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return wantsToRansack(npc);
    }});
  bind("B_FINISHINGMOVE",std::function<void(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    queueFinishingMove(self,other);
    }});
  bind("B_ENDPRODUCTIONDIALOG",std::function<void()>{[this] { endProductionDialog(); }});
  bind("B_USEITEM",std::function<void(Actor,int32_t)>{[this](const Actor& self, int32_t item) {
    queueItemUse(self,item);
    }});
  bind("B_TURNTONPC",std::function<void(Actor,Actor)>{[this](const Actor& self,const Actor& other) {
    turnToNpc(self,other);
    }});
  bind("B_LOOKATNPC",std::function<void(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    lookAtNpc(self,other);
    }});
  bind("B_STOPLOOKAT",std::function<void(Actor)>{[this](const Actor& self) { stopLookAtNpc(self); }});
  bind("C_NPCISGATEGUARD",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return isGateGuard(npc);
    }});
  bind("C_BODYSTATECONTAINS",std::function<int32_t(Actor,int32_t)>{[this](const Actor& npc, int32_t state) {
    return npcBodyStateContains(npc,state);
    }});
  bind("B_CLEARPERCEPTIONS",std::function<void(Actor)>{[this](const Actor& npc) {
    clearPerceptions(npc);
    }});
  bind("B_SETATTITUDE",std::function<void(Actor,int32_t)>{[this](const Actor& npc,int32_t attitude) {
    setCombatAttitude(npc,attitude);
    }});
  bind("B_SAY",std::function<void(Actor,Actor,std::string_view)>{[this](const Actor& self, const Actor& other, std::string_view line) {
    sayToNpc(self,other,line);
    }});
  bind("B_SAY_OVERLAY",std::function<void(Actor,Actor,std::string_view)>{[this](const Actor& self, const Actor& other, std::string_view line) {
    sayToNpc(self,other,line,true);
    }});
  bind("B_SAY_GUILDGREETINGS",std::function<void(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    sayGuildGreeting(self,other);
    }});
  bind("B_BARTOK_SHITANORC",std::function<void()>{[this] { sayAmbientGreeting(bartokOrcGreeting); }});
  bind("B_KOCH_HACKEBEIL",std::function<void()>{[this] { sayAmbientGreeting(cookCleaverGreeting); }});
  bind("B_SAY_ATTACKREASON",std::function<void()>{[this] { sayAttackReason(); }});
  bind("B_SAY_ATTACKEND",std::function<void()>{[this] { sayAttackEnd(); }});
  bind("C_PLAYERISFAKEPIRATE",std::function<int32_t(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    return isPlayerFakePirate(self,other);
    }});
  bind("B_ADDPETZCRIME",std::function<void(Actor,int32_t)>{[this](const Actor& witness, int32_t crime) {
    adjustPetzCrime(witness,crime);
    }});
  bind("B_DELETEPETZCRIME",std::function<void(Actor)>{[this](const Actor& witness) {
    adjustPetzCrime(witness,std::nullopt);
    }});
  loadNativeCrimeReports();
  bind("C_NPCISBOTHEREDBYWEAPON",std::function<int32_t(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    return botheredByWeapon(self,other);
    }});
  bind("C_WANTTOATTACKMURDER",std::function<int32_t(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    return wantsToAttackMurderer(self,other);
    }});
  bind("C_WANTTOREACTTOSNEAKER",std::function<int32_t(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    return wantsToReactToSneaker(self,other);
    }});
  bind("B_ASSIGNDEMENTORTALK",std::function<void(Actor)>{[this](const Actor& npc) {
    assignDementorTalk(npc);
    }});
  bind("C_NPCBELONGSTOBL",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return belongsToBanditCamp(npc);
    }});
  bind("C_NPCISDOWN",std::function<int32_t(Actor)>{[this](const Actor& npc) {
    return isNpcDownInScript(npc);
    }});
  bind("C_PLAYERHASFAKEGUILD",std::function<int32_t(Actor,Actor)>{[this](const Actor& self, const Actor& other) {
    return hasFakeGuild(self,other);
    }});
  }

bool GameScript::invokeNativeHumanPerception(ScriptFn fn, NpcActivityProbe::Phase& phase) {
  const bool stopShortZap = fn==stopShortZapCallback;
  const bool restartTentacle = fn==restartTentacleCallback;
  const bool propertyCrime = fn==theftCallback || fn==useMobCallback;
  const bool fightWitness = fn==fightDefeatCallback || fn==cheerFightCallback;
  const bool companionFight = fn==followFightSoundCallback || fn==guideFightSoundCallback;
  if((fn!=drawWeaponCallback && fn!=threatCallback && fn!=warnCallback && fn!=fightSoundCallback &&
      fn!=damageCallback && fn!=enemyCallback && fn!=playerCallback && fn!=murderCallback && fn!=followPlayerCallback &&
      fn!=guidePlayerCallback && !companionFight && !propertyCrime && !stopShortZap && !restartTentacle && !fightWitness &&
      fn!=moveMobCallback && fn!=surpriseCallback) ||
     !nativeHumanPerceptionsEnabled())
    return false;
  phase.fromRecord();
  if(fn==drawWeaponCallback)
    phase.result = runDrawWeaponReaction();
  else if(fn==threatCallback)
    runThreatReaction();
  else if(fn==enemyCallback)
    phase.result = runEnemyReaction();
  else if(fn==playerCallback)
    runPlayerAssessment();
  else if(fn==followPlayerCallback)
    runFollowerPlayerAssessment();
  else if(fn==guidePlayerCallback)
    runGuidePlayerAssessment();
  else if(companionFight)
    runCompanionFightSound(fn==followFightSoundCallback);
  else if(propertyCrime)
    runPropertyCrime(fn==useMobCallback);
  else if(fn==moveMobCallback)
    runMoveMobReaction();
  else if(fn==surpriseCallback)
    runSurpriseReaction();
  else if(fn==murderCallback)
    runMurderReaction();
  else if(fn==warnCallback)
    runWarnReaction();
  else if(fn==fightSoundCallback)
    runFightSoundReaction();
  else if(fn==fightDefeatCallback)
    runFightDefeat();
  else if(fn==cheerFightCallback)
    runCheerFight();
  else if(stopShortZap)
    stopControlSpell(nativeNpc("SELF"),true);
  else if(restartTentacle) {
    const auto self = nativeNpc("SELF");
    if(npc_getlasthitspellid(self)==npcRuleInt("SPL_GREENTENTACLE"))
      npc_setstatetime(self,0);
    }
  else
    runDamageReaction();
  return true;
  }

int32_t GameScript::botheredByWeapon(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_NPCISBOTHEREDBYWEAPON.OTH") = other;
  storyActorSlot("C_NPCISBOTHEREDBYWEAPON.SLF") = self;
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  if(self==nullptr || self->aivar[partyMember]==1)
    return 0;
  // The friend exemption reads global OTHER. The weapon, attitude and spell checks use the argument.
  if(npc_isplayer(nativeNpc("OTHER")) && self->type==NpcType::G2_FRIEND)
    return 0;
  const bool melee = npc_isinfightmode(other,int(FightMode::FMODE_MELEE));
  const bool toughGuy = isToughGuy(self);
  if(melee && toughGuy)
    return 0;
  if((activeRules().crime.botheredByWeaponIgnoreFriendly && npc_getattitude(self,other)==ATT_FRIENDLY) ||
     isGateGuard(self) || npc_isinfightmode(other,int(FightMode::FMODE_FIST)))
    return 0;
  const auto spellCategory = npc_getactivespellcat(other);
  if(npc_isinfightmode(other,int(FightMode::FMODE_MAGIC)) && spellCategory!=SPELL_BAD)
    return 0;
  if(!rpgGuildTable.isStandaloneDefaults())
    return modkit::RpgCrimeRules::isBotheredByWeapon(activeRules(),rpgGuildTable,
                                                     Attitude(npc_getattitude(self,other)),uint32_t(self->guild));
  return self->guild!=GIL_ORC && self->guild!=GIL_DMT;
  }

int32_t GameScript::runDrawWeaponReaction() {
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };
  if(npc_isinfightmode(other(),int(FightMode::FMODE_NONE)) ||
     npc_getdisttonpc(self,other())>crimePercDistInt("PERC_DIST_DIALOG") || botheredByWeapon(self,other())==0)
    return 0;
  const auto react = findFunction("ZS_REACTTOWEAPON");
  if(npc_isinstate(self,int(react.ptr)))
    return 0;
  const bool watchedFight = npc_wasinstate(self,int(findFunction("ZS_WATCHFIGHT").ptr));
  const bool observing = npc_isinstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr));
  if((watchedFight && observing) || !npc_canseenpc(self,other()))
    return 0;

  startHumanWarning(self,react);
  return 1;
  }

void GameScript::startHumanWarning(const std::shared_ptr<daedalus::INpc>& self, ScriptFn state) {
  npc_clearaiqueue(self);
  clearPerceptions(self);
  ai_startstate(self,int(state.ptr),0,"");
  }

void GameScript::runThreatReaction() {
  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  if(npc_getdisttonpc(self,other)>crimePercDistInt("PERC_DIST_INTERMEDIAT") ||
     !npc_canseenpc(self,other) || botheredByWeapon(self,other)==0)
    return;
  startHumanWarning(self,findFunction("ZS_REACTTOWEAPON"));
  }

void GameScript::runWarnReaction() {
  const auto self = nativeNpc("SELF");
  const auto source = nativeNpc("OTHER");
  const auto victim = storyActorSlot("VICTIM");
  if(hlp_getinstanceid(self)==hlp_getinstanceid(victim))
    return;
  const auto observe = findFunction("ZS_OBSERVEPLAYER");
  if(npc_isinstate(self,int(observe.ptr)) || npc_isinstate(self,int(findFunction("ZS_REACTTOWEAPON").ptr)))
    return;
  if((source!=nullptr && source->guild>int32_t(GIL_SEPERATOR_HUM)) || isGateGuard(self))
    return;
  startHumanWarning(self,observe);
  }

bool GameScript::hasAttackReasonToKill(const std::shared_ptr<daedalus::INpc>& npc) {
  storyActorSlot("C_NPCHASATTACKREASONTOKILL.SLF") = npc;
  const auto reason = npc!=nullptr ? npc->aivar[9] : 0; // AIV_ATTACKREASON
  return reason==npcRuleInt("AR_GUARDCALLEDTOKILL") || reason==npcRuleInt("AR_GUARDSTOPSINTRUDER") ||
         reason==npcRuleInt("AR_HUMANMURDEREDHUMAN") || reason==npcRuleInt("AR_GUILDENEMY") ||
         reason==npcRuleInt("AR_KILL");
  }

bool GameScript::wantsToAttackSheepKiller(const std::shared_ptr<daedalus::INpc>& self,
                                        const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_WANTTOATTACKSHEEPKILLER.OTH") = other;
  storyActorSlot("C_WANTTOATTACKSHEEPKILLER.SLF") = self;
  const auto guild = self->guild;
  constexpr size_t dontAttackSheepKiller = 56;
  if(guild==GIL_DJG || guild==GIL_BDT || guild==GIL_STRF || guild==GIL_DMT ||
     self->aivar[dontAttackSheepKiller]==1 || (self->type==NpcType::G2_FRIEND && npc_isplayer(other)))
    return false;
  if(hasAttackReasonToKill(other))
    return false;
  const auto source = nativeNpc("OTHER");
  if(source!=nullptr && source->aivar[9]!=0 && source->guild<int32_t(GIL_SEPERATOR_HUM))
    return false;
  return !isGateGuard(self);
  }

bool GameScript::wantsToAttackThief(const std::shared_ptr<daedalus::INpc>& self,
                                   const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_WANTTOATTACKTHIEF.OTH") = other;
  storyActorSlot("C_WANTTOATTACKTHIEF.SLF") = self;
  const auto guild = self ? self->guild : int32_t(GIL_NONE);
  constexpr size_t dontAttackThief = 55; // AIV_IGNORE_THEFT
  if(guild==GIL_DJG || guild==GIL_STRF || guild==GIL_DMT ||
     (self && (self->aivar[dontAttackThief]==1 || self->aivar[0]==npcRuleInt("FIGHT_LOST"))))
    return false;
  const bool player = npc_isplayer(other);
  if(self && self->type==NpcType::G2_FRIEND && player)
    return false;
  return !isGateGuard(self);
  }

bool GameScript::wantsToAttackMurderer(const std::shared_ptr<daedalus::INpc>& self,
                                      const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_WANTTOATTACKMURDER.OTH") = other;
  storyActorSlot("C_WANTTOATTACKMURDER.SLF") = self;
  constexpr size_t ignoreMurder = 54; // AIV_IGNORE_MURDER
  if(self) {
    const auto guild = self->guild;
    if(guild==GIL_BDT || guild==GIL_DJG || guild==GIL_STRF || guild==GIL_DMT ||
       self->aivar[ignoreMurder]==1 || (self->type==NpcType::G2_FRIEND && npc_isplayer(other)))
      return false;
    }
  return !hasAttackReasonToKill(other) && !isGateGuard(self);
  }

bool GameScript::belongsToBanditCamp(const std::shared_ptr<daedalus::INpc>& npc) {
  storyActorSlot("C_NPCBELONGSTOBL.SLF") = npc;
  return npc && (npc->type==NpcType::G2_BL_MAIN || npc->type==NpcType::G2_BL_AMBIENT);
  }

bool GameScript::isNpcDownInScript(const std::shared_ptr<daedalus::INpc>& npc) {
  storyActorSlot("C_NPCISDOWN.SLF") = npc;
  return npc_isdead(npc) || npc_isinstate(npc,int(findFunction("ZS_MAGICSLEEP").ptr)) ||
         npc_isinstate(npc,int(ZS_Unconscious));
  }

void GameScript::runFightSoundReaction() {
  using Actor = std::shared_ptr<daedalus::INpc>;
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto source = other();
  const auto victim = nativeNpc("VICTIM");
  if(self==nullptr || !hlp_isvalidnpc(victim))
    return;

  const auto value = [this](std::string_view name) { return npcRuleInt(name); };
  const auto guild = [](const Actor& actor) { return actor!=nullptr ? actor->guild : int32_t(GIL_NONE); };
  const auto aivar = [](const Actor& actor, size_t index) { return actor!=nullptr ? actor->aivar[index] : 0; };
  constexpr size_t followsInWater = 28, tough = 57, enemyOverride = 61, attackReason = 9;
  constexpr size_t storyBandit = 74, supportsEsteban = 75;
  const auto witnessGuild = guild(self);
  const auto sourceGuild = guild(source);
  const auto victimGuild = guild(victim);
  const auto range = crimePercDistInt("PERC_DIST_INTERMEDIAT");
  const bool outOfRange = npc_getdisttonpc(self,source)>range && npc_getdisttonpc(self,victim)>range;
  if(outOfRange && !((witnessGuild==GIL_BDT || witnessGuild==GIL_OUT) &&
                    (witnessGuild==sourceGuild || witnessGuild==victimGuild)))
    return;
  if(aivar(self,followsInWater)==0) {
    const bool victimDives = npcBodyStateContains(victim,BS_DIVE);
    const bool victimSwims = npcBodyStateContains(victim,BS_SWIM);
    const bool sourceDives = npcBodyStateContains(source,BS_DIVE);
    const bool sourceSwims = npcBodyStateContains(source,BS_SWIM);
    if(victimDives || victimSwims || sourceDives || sourceSwims)
      return;
    }
  const auto nailed = value("FAI_NAILED");
  if(victim->fight_tactic==nailed || (source!=nullptr && source->fight_tactic==nailed))
    return;
  const auto sourceHeight = npc_getheighttonpc(self,source);
  const auto victimHeight = npc_getheighttonpc(self,victim);
  const auto heightLimit = crimePercDistInt("PERC_DIST_HEIGHT");
  if((sourceHeight>heightLimit && victimHeight>heightLimit) ||
     (npc_getdisttowp(self,"NW_MONASTERY_PLACE_04")<=3000 && sourceHeight>500))
    return;
  const auto ownId = hlp_getinstanceid(self);
  if(ownId==hlp_getinstanceid(source) || ownId==hlp_getinstanceid(victim))
    return;

  const auto attack = [&](const Actor& target, std::string_view reason) {
    startNpcAttack(self,target,value(reason),0);
    };
  if(victimGuild==GIL_SHEEP && aivar(victim,tough)==0) {
    if(wantsToAttackSheepKiller(self,source))
      attack(source,"AR_SHEEPKILLER");
    else if(isGateGuard(self))
      memorizePlayerCrime(self,source,value("CRIME_SHEEPKILLER"));
    return;
    }
  if(isGateGuard(self))
    return;

  const bool monsterSource = sourceGuild>int32_t(GIL_SEPERATOR_HUM);
  const bool monsterVictim = victimGuild>int32_t(GIL_SEPERATOR_HUM);
  if(monsterSource && monsterVictim)
    return;
  if(npc_getattitude(self,victim)!=ATT_HOSTILE && monsterSource) {
    attack(source,"AR_MONSTERVSHUMAN");
    return;
    }
  if(!npc_isdead(victim) && npc_getattitude(self,source)!=ATT_HOSTILE && monsterVictim) {
    attack(victim,"AR_MONSTERVSHUMAN");
    return;
    }

  if(aivar(self,enemyOverride)==1) {
    self->aivar[enemyOverride] = 0;
    npc_perceiveall(self);
    npc_getnexttarget(self); // Updates OTHER before the validation and queued target use.
    const auto target = other();
    if(!isNpcDownInScript(target) && hlp_isvalidnpc(target))
      attack(target,"AR_GUILDENEMY");
    return;
    }

  const auto watch = [&] { startHumanWarning(self,findFunction("ZS_WATCHFIGHT")); };
  const bool disguisedVictim = isPlayerFakeBandit(self,victim);
  const bool disguisedSource = isPlayerFakeBandit(self,source);
  if(witnessGuild==GIL_BDT && (sourceGuild==GIL_BDT || victimGuild==GIL_BDT) && (disguisedVictim || disguisedSource)) {
    if(aivar(self,supportsEsteban)==1 && aivar(source,supportsEsteban)==1) {
      attack(victim,"AR_NONE");
      return;
      }
    if(aivar(self,supportsEsteban)==1 && aivar(victim,supportsEsteban)==1) {
      attack(source,"AR_NONE");
      return;
      }
    if((aivar(victim,attackReason)==0 && aivar(source,attackReason)==0) ||
       aivar(victim,storyBandit)==1 || aivar(source,storyBandit)==1) {
      watch();
      return;
      }
    }

  const auto hasReason = [&](const Actor& actor, std::initializer_list<std::string_view> reasons) {
    return std::ranges::any_of(reasons,[&](std::string_view reason) { return aivar(actor,attackReason)==value(reason); });
    };
  const auto cooperativeGuild = [](int32_t guild) { return guild==GIL_NONE || guild==GIL_DJG || guild==GIL_SLD; };
  const auto directions = std::array{std::pair{source,victim},std::pair{victim,source}};
  const auto friendly = [&](const Actor& actor) { return npc_getattitude(self,actor)==ATT_FRIENDLY; };
  for(const auto& [fighter,target] : directions) {
    if(friendly(fighter) && hasReason(fighter,{"AR_GUARDCALLEDTOKILL","AR_GUILDENEMY","AR_HUMANMURDEREDHUMAN",
                                             "AR_MONSTERCLOSETOGATE","AR_GUARDSTOPSINTRUDER"})) {
      attack(target,"AR_GUARDCALLEDTOKILL");
      return;
      }
    }
  if(!(cooperativeGuild(sourceGuild) && cooperativeGuild(victimGuild)) &&
     (npc_isplayer(source) || npc_isplayer(victim))) {
    for(const auto& [fighter,target] : directions) {
      if(friendly(fighter) && hasReason(fighter,{"AR_REACTTOWEAPON","AR_REACTTODAMAGE","AR_GUARDSTOPSFIGHT"})) {
        attack(target,"AR_GUARDSTOPSFIGHT");
        return;
        }
      }
    }
  if(witnessGuild==GIL_MIL && hasReason(victim,{"AR_KILL","AR_NONE"}) && hasReason(source,{"AR_KILL","AR_NONE"})) {
    const bool sourceFriendly = friendly(source);
    const bool victimFriendly = friendly(victim);
    const bool helpSource = sourceFriendly!=victimFriendly ? sourceFriendly : npc_isplayer(source);
    attack(helpSource ? victim : source,"AR_GUARDSTOPSFIGHT");
    return;
    }
  for(const auto& [fighter,target] : directions) {
    if(friendly(fighter) && hasReason(fighter,{"AR_LEFTPORTALROOM","AR_THEFT","AR_USEMOB"}) && wantsToAttackThief(self,target)) {
      attack(target,"AR_GUARDCALLEDTOTHIEF");
      return;
      }
    }
  for(const auto& [fighter,target] : directions) {
    if(friendly(fighter) && hasReason(fighter,{"AR_CLEARROOM"})) {
      attack(target,"AR_GUARDCALLEDTOROOM");
      return;
      }
    }
  if(outOfRange || (witnessGuild!=GIL_BDT &&
                    (npc_getattitude(self,victim)==ATT_HOSTILE || npc_getattitude(self,source)==ATT_HOSTILE)) ||
     !npc_canseenpcfreelos(self,victim))
    return;
  watch();
  }

void GameScript::runDamageReaction() {
  constexpr size_t lastTarget = 7; // AIV_LASTTARGET
  constexpr size_t attackReason = 9; // AIV_ATTACKREASON
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  constexpr size_t hitByOther = 22; // AIV_HITBYOTHERNPC
  constexpr size_t arenaFight = 45; // AIV_ARENAFIGHT
  constexpr size_t enemyOverride = 61; // AIV_ENEMYOVERRIDE
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };

  const auto quarhodron = hlp_getnpc(int(findSymbolIndex("NONE_ADDON_111_QUARHODRON")));
  storyActorSlot("B_ASSESSDAMAGE.QUARHO") = quarhodron;
  const auto rhademes = hlp_getnpc(int(findSymbolIndex("NONE_ADDON_112_RHADEMES")));
  storyActorSlot("B_ASSESSDAMAGE.RHADEM") = rhademes;
  if(self==nullptr)
    return;
  const auto selfId = hlp_getinstanceid(self);
  if(selfId==hlp_getinstanceid(rhademes) || selfId==hlp_getinstanceid(quarhodron)) {
    ghostSpecialDamage(other(),self);
    return;
    }
  beliarWeaponSpecialDamage(other(),self);

  auto& aivar = self->aivar;
  if(aivar[arenaFight]==npcRuleInt("AF_AFTER"))
    aivar[arenaFight] = npcRuleInt("AF_AFTER_PLUS_DAMAGE");
  if(aivar[enemyOverride]==1) {
    const auto raven = hlp_getnpc(int(findSymbolIndex("BDT_1090_ADDON_RAVEN")));
    storyActorSlot("B_ASSESSDAMAGE.RAV") = raven;
    if(hlp_getinstanceid(raven)==selfId)
      aivar[enemyOverride] = 0;
    }

  if(npc_isinstate(self,int(ZS_Attack))) {
    const bool player = npc_isplayer(other());
    if(player && (self->type==NpcType::G2_FRIEND || aivar[partyMember]==1))
      return;
    const auto sourceId = hlp_getinstanceid(other());
    if(aivar[lastTarget]!=sourceId) {
      if(sourceId!=hlp_getinstanceid(storyActorSlot("HERO")) || aivar[hitByOther]==sourceId)
        npc_settarget(self,other());
      else
        aivar[hitByOther] = sourceId;
      }
    return;
    }

  if(runEnemyReaction()!=0)
    return;
  const auto none = npcRuleInt("AR_NONE");
  const auto attacker = other();
  if((attacker==nullptr || attacker->aivar[attackReason]==none) && !npc_isplayer(attacker)) {
    startNpcAttack(self,attacker,none,0);
    return;
    }

  const auto closeCombat = npc_isinfightmode(attacker,int(FightMode::FMODE_NONE)) ||
                           npc_isinfightmode(attacker,int(FightMode::FMODE_FIST)) ||
                           npc_isinfightmode(attacker,int(FightMode::FMODE_MELEE));
  if(closeCombat) {
    const bool playerFriend = npc_isplayer(attacker) && self->type==NpcType::G2_FRIEND;
    const bool friendly = npc_getattitude(self,attacker)==ATT_FRIENDLY;
    const auto warn = findFunction("ZS_REACTTODAMAGE");
    if((playerFriend || friendly) && !npc_isinstate(self,int(warn.ptr))) {
      startHumanWarning(self,warn);
      return;
      }
    }
  startNpcAttack(self,attacker,npcRuleInt("AR_REACTTODAMAGE"),0);
  }

int32_t GameScript::runEnemyReaction() {
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  constexpr size_t followInWater = 28; // AIV_MM_FOLLOWINWATER
  constexpr size_t lastPlayerAttackReason = 47; // AIV_LASTPLAYERAR
  constexpr size_t enemyOverride = 61; // AIV_ENEMYOVERRIDE
  constexpr size_t noFightParker = 71; // AIV_NOFIGHTPARKER
  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  const auto actorId = [&](std::string_view instance, std::string_view scratch) {
    const auto actor = hlp_getnpc(int(findSymbolIndex(instance)));
    storyActorSlot(scratch) = actor;
    return hlp_getinstanceid(actor);
    };
  const auto inspector = actorId("PC_LEVELINSPEKTOR","B_ASSESSENEMY.PCL");
  const auto otherId = hlp_getinstanceid(other);
  if(otherId==inspector || self==nullptr)
    return 0;
  const auto otherGuild = other ? int32_t(other->guild) : 0;
  const auto humanSeparator = npcRuleInt("GIL_SEPERATOR_HUM");
  const bool otherParker = other && other->aivar[noFightParker]==1;
  if((otherParker && otherGuild>humanSeparator) ||
     ((otherParker || self->aivar[noFightParker]==1) && otherGuild<humanSeparator &&
      otherId!=hlp_getinstanceid(storyActorSlot("HERO"))))
    return 0;

  const bool diving = npcBodyStateContains(other,int32_t(BS_DIVE));
  const bool swimming = npcBodyStateContains(other,int32_t(BS_SWIM));
  if((self->aivar[followInWater]==0 && (diving || swimming)) ||
     npc_getheighttonpc(self,other)>crimePercDistInt("PERC_DIST_HEIGHT"))
    return 0;
  if(self->aivar[partyMember]==1 && (npc_getdisttonpc(self,other)>1500 || !npc_canseenpc(self,other)))
    return 0;
  const bool fakeBandit = isPlayerFakeBandit(self,other);
  if(self->guild==GIL_BDT && fakeBandit)
    return 0;

  const auto golem = actorId("MAGICGOLEM","B_ASSESSENEMY.MGO");
  const auto lares = actorId("VLK_449_LARES","B_ASSESSENEMY.LAR");
  if(otherId==golem && hlp_getinstanceid(self)==lares)
    return 0;
  const bool otherOverridesEnemy = other && other->aivar[enemyOverride]==1;
  if(otherGuild<humanSeparator && (otherOverridesEnemy || self->aivar[enemyOverride]==1))
    return 0;
  if(npc_getattitude(self,other)!=ATT_HOSTILE || isGateGuard(self) ||
     (self->type==NpcType::G2_FRIEND && npc_isplayer(other)))
    return 0;

  if(wld_getguildattitude(int32_t(self->guild),otherGuild)==ATT_HOSTILE) {
    startNpcAttack(self,other,npcRuleInt("AR_GUILDENEMY"),0);
    return 1;
    }
  const bool near = npc_getdisttonpc(self,other)<=crimePercDistInt("PERC_DIST_INTERMEDIAT");
  const bool observing = npc_isinstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr));
  const bool waited = npc_getstatetime(self)>2;
  if(near && (observing || waited) && npc_getattitude(self,other)==ATT_HOSTILE) {
    startNpcAttack(self,other,self->aivar[lastPlayerAttackReason],0);
    return 1;
    }
  return 0;
  }

void GameScript::runMoveMobReaction() {
  const auto self = nativeNpc("SELF");
  const auto scheme = npc_getdetectedmob(self);
  setNpcRuleString("B_MOVEMOB.DOOR",scheme);
  if(scheme!="DOOR")
    return;
  if(wld_getmobstate(self,scheme)==0) {
    npc_clearaiqueue(self);
    ai_usemob(self,scheme,1);
    ai_usemob(self,scheme,-1);
    }
  ai_continueroutine(self);
  }

void GameScript::runSurpriseReaction() {
  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  npc_settarget(self,other);
  if(self!=nullptr) {
    constexpr size_t attackReason = 9; // AIV_ATTACKREASON
    self->aivar[attackReason] = npcRuleInt("AR_GUILDENEMY");
    }
  }

void GameScript::runFightDefeat() {
  constexpr size_t attackReason = 9; // AIV_ATTACKREASON
  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  const auto victim = nativeNpc("VICTIM");
  npc_clearaiqueue(self);
  const bool playerFriend = self && self->type==NpcType::G2_FRIEND && npc_isplayer(other);
  const bool tough = isToughGuy(self);
  if(playerFriend || tough) {
    sayToNpc(self,other,npc_getattitude(self,other)==ATT_FRIENDLY ? "$GOODVICTORY" : "$NOTBAD");
    return;
    }
  if((victim ? victim->aivar[attackReason] : 0)!=npcRuleInt("AR_NONE")) {
    sayToNpc(self,other,"$OHMYGODHESDOWN");
    memorizePlayerCrime(self,other,npcRuleInt("CRIME_ATTACK"));
    } else {
    sayToNpc(self,other,"$NOTBAD");
    }
  }

void GameScript::runCheerFight() {
  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  const auto victim = nativeNpc("VICTIM");
  const auto separator = npcRuleInt("GIL_SEPERATOR_HUM");
  if(npc_getstatetime(self)<=2 || (other && int32_t(other->guild)>separator) || (victim && int32_t(victim->guild)>separator))
    return;
  npc_setstatetime(self,0);
  if(!isToughGuy(self))
    return;

  static constexpr std::string_view concern[] = {"$OOH01","$OOH02","$OOH03"};
  static constexpr std::string_view cheer[] = {"$CHEERFRIEND01","$CHEERFRIEND02","$CHEERFRIEND03"};
  const auto variation = hlp_random(3);
  setNpcRuleInt("B_CHEERFIGHT.ZUFALL",variation);
  const bool friendAttacker = npc_getattitude(self,other)==ATT_FRIENDLY;
  const bool friendVictim = npc_getattitude(self,victim)==ATT_FRIENDLY;
  const bool upset = !friendAttacker && friendVictim;
  sayToNpc(self,self,upset ? concern[size_t(variation)] : cheer[size_t(variation)],true);
  ai_playani(self,upset ? "T_WATCHFIGHT_OHNO" : "T_WATCHFIGHT_YEAH");
  }

bool GameScript::usedMobIsPossession(const std::shared_ptr<daedalus::INpc>& self,
                                     const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_ISUSEDMOBMYPOSSESSION.OTH") = other;
  storyActorSlot("C_ISUSEDMOBMYPOSSESSION.SLF") = self;
  const auto witness = nativeNpc("SELF");
  const auto user = nativeNpc("OTHER");
  if(npc_isdetectedmobownedbynpc(user,witness))
    return true;
  const bool publicRoom = wld_getplayerportalguild()==int32_t(GIL_PUBLIC);
  const bool bothered = isBotheredByPlayerRoomGuild(witness);
  return publicRoom || bothered;
  }

bool GameScript::takenItemIsPossession(const std::shared_ptr<daedalus::INpc>& self,
                                       const std::shared_ptr<daedalus::INpc>& other,
                                       const std::shared_ptr<daedalus::IItem>& item) {
  storyActorSlot("C_ISTAKENITEMMYPOSSESSION.ITM") = item;
  storyActorSlot("C_ISTAKENITEMMYPOSSESSION.OTH") = other;
  storyActorSlot("C_ISTAKENITEMMYPOSSESSION.SLF") = self;
  setNpcRuleInt("C_ISTAKENITEMMYPOSSESSION.PORTALGUILD",wld_getplayerportalguild());
  if(npc_ownedbynpc(item,self)) {
    if(hlp_isitem(item,int(findSymbolIndex("HOLY_HAMMER_MIS"))))
      setNpcRuleInt("HAMMER_TAKEN",1);
    return true;
    }
  const auto dropped = uint32_t(npcRuleInt("ITEM_DROPPED"));
  if(item && (uint32_t(item->flags)&dropped)==dropped)
    return false;
  const bool publicRoom = wld_getplayerportalguild()==int32_t(GIL_PUBLIC);
  const auto witness = nativeNpc("SELF");
  const bool bothered = isBotheredByPlayerRoomGuild(witness);
  if(publicRoom || bothered)
    return true;
  const auto guild = self ? int32_t(self->guild) : int32_t(GIL_NONE);
  return wld_getguildattitude(guild,item ? item->owner_guild : int32_t(GIL_NONE))==ATT_FRIENDLY;
  }

void GameScript::runPropertyCrime(bool usingMob) {
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto item = [&] { return std::dynamic_pointer_cast<daedalus::IItem>(storyActorSlot("ITEM")); };
  const auto culprit = other();
  if(!npc_isplayer(culprit) || self==nullptr)
    return;
  const bool indoors = wld_getplayerportalguild()>=int32_t(GIL_NONE);
  if(indoors && npc_getheighttonpc(self,culprit)>crimePercDistInt("PERC_DIST_INDOOR_HEIGHT"))
    return;
  if(wld_getguildattitude(int32_t(self->guild),int32_t(culprit->guild))==ATT_FRIENDLY) {
    const bool personallyOwned = usingMob ? npc_isdetectedmobownedbynpc(culprit,self)
                                          : npc_ownedbynpc(item(),self) && hlp_isvaliditem(item());
    if(!personallyOwned)
      return;
    }
  const bool possession = usingMob ? usedMobIsPossession(self,other()) : takenItemIsPossession(self,other(),item());
  if(!possession)
    return;
  if(!npc_canseenpc(self,other())) {
    const bool supervising = npc_isinstate(self,int(findFunction("ZS_CLEARROOM").ptr)) ||
                             npc_isinstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr));
    if(!supervising || !npc_isinplayersroom(self))
      return;
    }
  if(usingMob) {
    const auto scheme = npc_getdetectedmob(other());
    setNpcRuleString("B_ASSESSUSEMOB.DETMOB",scheme);
    if(scheme!="CHESTSMALL" && scheme!="CHESTBIG")
      return;
    }
  if(!wantsToAttackThief(self,other())) {
    if(isGateGuard(self))
      memorizePlayerCrime(self,other(),npcRuleInt("CRIME_THEFT"));
    return;
    }
  const auto reason = npcRuleInt(usingMob ? "AR_USEMOB" : "AR_THEFT");
  startNpcAttack(self,other(),reason,0);
  }

void GameScript::runMurderReaction() {
  constexpr size_t dropDeadAndKill = 52; // AIV_DROPDEADANDKILL
  constexpr size_t toughGuy = 57; // AIV_TOUGHGUY
  constexpr size_t enemyOverride = 61; // AIV_ENEMYOVERRIDE
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto victim = nativeNpc("VICTIM");
  const auto constant = [&](std::string_view name) { return npcRuleInt(name); };
  const auto attack = [&](std::string_view reason) { startNpcAttack(self,other(),constant(reason),0); };
  const auto report = [&](std::string_view crime) { memorizePlayerCrime(self,other(),constant(crime)); };
  const auto guild = [](const std::shared_ptr<daedalus::INpc>& actor) { return actor ? int32_t(actor->guild) : 0; };
  const auto killer = other();
  if(self==nullptr || hlp_getinstanceid(killer)==hlp_getinstanceid(self))
    return;
  const auto range = crimePercDistInt("PERC_DIST_INTERMEDIAT");
  const auto height = crimePercDistInt("PERC_DIST_HEIGHT");
  if((npc_getdisttonpc(self,victim)>range && npc_getdisttonpc(self,killer)>range) ||
     (npc_getheighttonpc(self,victim)>height && npc_getheighttonpc(self,killer)>height) ||
     (!npc_canseenpcfreelos(self,victim) && !npc_canseenpcfreelos(self,killer)))
    return;
  if(runEnemyReaction()!=0)
    return;

  const auto victimGuild = guild(victim);
  if(victim && victim->aivar[toughGuy]==0 && victimGuild==GIL_SHEEP) {
    if(wantsToAttackSheepKiller(self,other())) {
      attack("AR_SHEEPKILLER");
      return;
      }
    if(isGateGuard(self))
      report("CRIME_SHEEPKILLER");
    }
  const auto separator = constant("GIL_SEPERATOR_HUM");
  if(victimGuild>separator)
    return;
  if(guild(other())>separator) {
    attack("AR_MONSTERMURDEREDHUMAN");
    return;
    }
  if(self->aivar[enemyOverride]==1) {
    self->aivar[enemyOverride] = 0;
    npc_perceiveall(self);
    npc_getnexttarget(self);
    if(!isNpcDownInScript(other()) && hlp_isvalidnpc(other()))
      attack("AR_GUILDENEMY");
    return;
    }

  const auto attitudeToKiller = npc_getattitude(self,other());
  const auto attitudeToVictim = npc_getattitude(self,victim);
  if((attitudeToKiller==ATT_NEUTRAL || attitudeToKiller==ATT_FRIENDLY) &&
     (attitudeToVictim==ATT_ANGRY || attitudeToVictim==ATT_HOSTILE))
    return;
  if(self->type==NpcType::G2_FRIEND && npc_isplayer(other()))
    return;
  if(!wantsToAttackMurderer(self,other())) {
    if(isGateGuard(self))
      report("CRIME_MURDER");
    return;
    }
  const auto attacker = other();
  if((victim && victim->aivar[dropDeadAndKill]==1) || (attacker && attacker->aivar[dropDeadAndKill]==1))
    return;
  if((!belongsToBanditCamp(victim) && victimGuild==GIL_BDT) || victimGuild==GIL_DMT)
    return;
  attack("AR_HUMANMURDEREDHUMAN");
  }

bool GameScript::wantsToReactToSneaker(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("C_WANTTOREACTTOSNEAKER.OTH") = other;
  storyActorSlot("C_WANTTOREACTTOSNEAKER.SLF") = self;
  if(npc_getdisttonpc(self,other)>700)
    return false;
  const bool inBanditCamp = belongsToBanditCamp(self);
  const auto guild = self->guild;
  if((!inBanditCamp && guild==GIL_BDT) || guild==GIL_STRF || guild==GIL_DMT)
    return false;
  if(npc_isplayer(other) && self->type==NpcType::G2_FRIEND)
    return false;
  if(npc_getattitude(self,other)==ATT_FRIENDLY)
    return false;
  // The guard check uses the current script actor even if the caller passed a different NPC.
  return !isGateGuard(nativeNpc("SELF"));
  }

void GameScript::assignDementorTalk(const std::shared_ptr<daedalus::INpc>& npc) {
  storyActorSlot("B_ASSIGNDEMENTORTALK.SLF") = npc;
  if(npc==nullptr || npc->type!=NpcType::G2_AMBIENT || npc->guild!=GIL_DMT)
    return;
  const auto id = hlp_getinstanceid(npc);
  const auto& dialogs = baseNativeCatalog()->identities.dialogs;
  for(const auto name : {"DIA_AMBIENTDEMENTOR_EXIT", "DIA_AMBIENTDEMENTOR"}) {
    const auto* identity = NativeBaseCatalog::findIdentity(dialogs,name);
    if(identity==nullptr)
      throw std::runtime_error("missing ambient dialog: "+std::string(name));
    if(auto* info = findInfo(identity->id))
      info->npc = id;
    }
  }

void GameScript::runPlayerAssessment() {
  constexpr size_t startedTalk = 3; // AIV_NPCSTARTEDTALK
  constexpr size_t invincible = 4; // AIV_INVINCIBLE
  constexpr size_t guardPassageStatus = 12; // AIV_GUARDPASSAGE_STATUS
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  const auto self = nativeNpc("SELF");
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto constant = [&](std::string_view name) { return npcRuleInt(name); };
  const auto distance = [&] { return npc_getdisttonpc(self,other()); };
  const auto hasBodyState = [&](const std::shared_ptr<daedalus::INpc>& actor, int32_t state) {
    return npcBodyStateContains(actor,state);
    };
  const auto fakeGuild = [&] { return hasFakeGuild(self,other()); };
  const auto assessTalk = [&] {
    self->aivar[startedTalk] = 1;
    runAssessTalk();
    };

  const auto inspector = hlp_getnpc(int(findSymbolIndex("PC_LEVELINSPEKTOR")));
  storyActorSlot("B_ASSESSPLAYER.PCL") = inspector;
  const auto source = other();
  if(hlp_getinstanceid(source)==hlp_getinstanceid(inspector) || self==nullptr || (source && source->aivar[invincible]==1) ||
     isNpcDownInScript(source))
    return;

  const auto otherGuild = source ? int32_t(source->guild) : 0;
  if(otherGuild>constant("GIL_SEPERATOR_HUM")) {
    if(isGateGuard(self)) {
      ai_standupquick(self);
      startNpcAttack(self,other(),constant("AR_MONSTERCLOSETOGATE"),0);
      return;
      }
    if(wld_getguildattitude(int32_t(self->guild),otherGuild)==ATT_HOSTILE &&
       self->type!=NpcType::G2_FRIEND && self->aivar[partyMember]==0) {
      startNpcAttack(self,other(),constant("AR_GUILDENEMY"),0);
      return;
      }
    }
  if(runEnemyReaction()!=0)
    return;
  const bool fakeBandit = isPlayerFakeBandit(self,other());
  if(self->guild!=GIL_BDT && fakeBandit)
    startNpcAttack(self,other(),constant("AR_GUILDENEMY"),0);

  const bool near = distance()<=crimePercDistInt("PERC_DIST_INTERMEDIAT");
  const bool pursueMurderer = wantsToAttackMurderer(self,other());
  const bool murdered = playerCrime(self)==constant("CRIME_MURDER");
  if(near && pursueMurderer && murdered) {
    startNpcAttack(self,other(),constant("AR_HUMANMURDEREDHUMAN"),0);
    return;
    }
  if(runEnterRoomReaction()!=0 || runDrawWeaponReaction()!=0)
    return;
  setNpcRuleInt("PLAYER_DRAWWEAPONCOMMENT",0);

  if(hasBodyState(other(),BS_SNEAK)) {
    const bool react = wantsToReactToSneaker(self,other());
    const auto observe = findFunction("ZS_OBSERVEPLAYER");
    if(react && !npc_isinstate(self,int(observe.ptr))) {
      npc_clearaiqueue(self);
      clearPerceptions(self);
      ai_startstate(self,int(observe.ptr),1,"");
      return;
      }
    }
  else if(hasBodyState(other(),BS_STAND)) {
    setNpcRuleInt("PLAYER_SNEAKERCOMMENT",0);
    }
  if(!hasBodyState(other(),BS_LIE))
    setNpcRuleInt("PLAYER_GETOUTOFMYBEDCOMMENT",0);

  assignDementorTalk(self);
  const auto talkDistance = crimePercDistInt("PERC_DIST_DIALOG");
  if(npc_checkinfo(self,1) && distance()<=talkDistance) {
    if(isGateGuard(self)) {
      assessTalk();
      return;
      }
    const bool disguise = fakeGuild();
    const bool refuse = refusesTalk(self,other());
    const bool hasCrime = playerCrime(self)!=constant("CRIME_NONE");
    const bool diving = hasBodyState(other(),BS_DIVE);
    const bool swimming = hasBodyState(other(),BS_SWIM);
    const bool falling = hasBodyState(other(),BS_FALL);
    if(!disguise && !refuse && !hasCrime && !diving && !swimming && !falling) {
      assessTalk();
      return;
      }
    }
  const bool disguise = fakeGuild();
  const bool gateGuard = isGateGuard(self);
  const bool refuse = npc_refusetalk(other());
  const bool withinGreetingRange = distance()<=talkDistance;
  const bool walking = hasBodyState(self,BS_WALK);
  if(!disguise && !gateGuard && !refuse && withinGreetingRange && walking) {
    lookAtNpc(self,other());
    sayGuildGreeting(self,other());
    stopLookAtNpc(self);
    npc_setrefusetalk(other(),20);
    }
  const bool outsideTalkRange = distance()>talkDistance;
  if(isGateGuard(self) && outsideTalkRange)
    self->aivar[guardPassageStatus] = constant("GP_NONE");
  }

void GameScript::sayGuildGreeting(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("B_SAY_GUILDGREETINGS.OTH") = other;
  storyActorSlot("B_SAY_GUILDGREETINGS.SLF") = self;
  const auto selfGuild = self ? self->guild : int32_t(GIL_NONE);
  const auto otherGuild = other ? other->guild : int32_t(GIL_NONE);
  if(selfGuild==GIL_MIL && (otherGuild==GIL_PAL || otherGuild==GIL_MIL)) {
    sayToNpc(self,other,"$MILGREETINGS",true);
    return;
    }
  if((selfGuild==GIL_PAL && (otherGuild==GIL_PAL || otherGuild==GIL_MIL || otherGuild==GIL_KDF)) ||
     (selfGuild==GIL_KDF && (otherGuild==GIL_PAL || otherGuild==GIL_NOV || otherGuild==GIL_KDF))) {
    sayToNpc(self,other,"$PALGREETINGS",true);
    return;
    }

  const auto selfId = hlp_getinstanceid(self);
  if(npcRuleInt("BARTOK_ORKGESAGT")==1 && selfId==hlp_getinstanceid(storyActorSlot("BARTOK"))) {
    sayAmbientGreeting(bartokOrcGreeting);
    return;
    }
  if(selfId==hlp_getinstanceid(storyActorSlot("KOCH"))) {
    sayAmbientGreeting(cookCleaverGreeting);
    return;
    }
  const auto roll = hlp_random(100);
  setNpcRuleInt("B_SAY_GUILDGREETINGS.ZUFALL",roll);
  if(wld_israining() && roll<=10)
    sayToNpc(self,other,"$WEATHER",true);
  }

void GameScript::sayAmbientGreeting(std::string_view line) {
  // The story outputs use the current context, independently of the greeting parameters.
  ai_output(nativeNpc("SELF"),
            nativeNpc("OTHER"),line);
  }

bool GameScript::isNpcInstance(size_t id) {
  return id<=UINT32_MAX && npcTemplateId(uint32_t(id)).has_value();
  }

auto GameScript::npcRecord(size_t id) -> std::shared_ptr<NpcRecord> {
  if(auto* npc = findNpcById(id))
    return npc->handlePtr();
  return nullptr;
  }

size_t GameScript::goldItemId() const {
  return goldInstance;
  }

void GameScript::startupFloorForget(Npc& npc) {
  floorDefer.forget(npc);
  }

void GameScript::startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) {
  floorDefer.beforeResetMove(npc,destination);
  }

void GameScript::startupFloorBeforeKeep(Npc& npc) {
  floorDefer.beforeKeep(npc);
  }

size_t GameScript::scriptStatePayloadSize() const {
  size_t bytes = 0;
  for(const auto& [id,slot] : runtimeState.slots()) {
    (void)id;
    bytes += sizeof(slot);
    std::visit([&](const auto& value) {
      using Field = std::decay_t<decltype(value)>;
      if constexpr(!std::is_same_v<Field,ScriptVars::Object>) {
        using Element = typename decltype(value.values)::value_type;
        bytes += value.values.size()*sizeof(Element);
        if constexpr(std::is_same_v<Element,std::string>)
          for(const auto& text : value.values)
            bytes += text.size();
        }
      },slot);
    }
  return bytes;
  }

DamageValue GameScript::damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll) {
  return damageValueWithSpell(src,other,bullet,isSpell,spellDamage,mask,critRoll,-1);
  }

DamageValue GameScript::damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) {
  auto randFn = [this](uint32_t max, const Npc* actor) {
    return rand(max,actor);
    };
  return modkit::RpgDamageCalculator::damageValue(
    activeRules(),
    guildTraits(),
    randFn,
    src,
    other,
    bullet,
    isSpell,
    spellDamage,
    mask,
    critRoll,
    spellId,
    combatFormulaFn,
    symbolName(src.instanceSymbol()),
    symbolName(other.instanceSymbol()),
    Bench::isActive(),
    [](const char* msg) { Bench::note(msg); });
  }

float GameScript::meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  return DamageCalculator::meleeMultiplier(*this,speedCmS,typicalCmS,bladeFraction,surfaceAngleDeg,targetIndex);
  }

DamageValue GameScript::damageFall(Npc& npc, float speed) {
  return modkit::RpgDamageCalculator::damageFall(activeRules(),cGuildVal.get(),DynamicWorld::gravity,npc,speed);
  }

int32_t GameScript::vanillaChance(int32_t hitChance, float distance) {
  return modkit::RpgDamageCalculator::vanillaChance(activeRules(),hitChance,distance);
  }

Damage GameScript::rangeDamageValue(Npc& npc) {
  return modkit::RpgDamageCalculator::rangeDamageValue(activeRules(),npc);
  }

int32_t GameScript::damageTypeMask(Npc& npc) {
  return modkit::RpgDamageCalculator::damageTypeMask(npc);
  }

const FightTactic& GameScript::fightAi(size_t tactic) {
  return Gothic::fai()[tactic];
  }

float GameScript::attackFinishDistance() {
  if(owner.contentRegistry().isFrozen() && owner.contentRegistry().rulesPatched())
    return activeRules().combatFormula.attackFinishDistance;
  constexpr std::string_view distance = "NPC_ATTACK_FINISH_DISTANCE";
  if(const auto value = globalIntSymbol(distance))
    return float(*value);
  if(const auto* slot = std::get_if<ScriptVars::Array<float>>(runtimeState.find(distance)))
    return slot->values.front();
  if(const auto* constant = NativeBaseCatalog::findConstant(*baseNativeCatalog(),distance))
    if(const auto* values = std::get_if<std::vector<float>>(&constant->values))
      return values->front();
  return 180.f;
  }

void GameScript::initG2DefaultRules() {
  g2DefaultRules = modkit::RulesDef{};
  g2DefaultRules.combatFormula.mode                 = "gothic2";
  g2DefaultRules.combatFormula.minDamage            = 5;
  g2DefaultRules.combatFormula.nonCritDivisor       = 10;
  g2DefaultRules.combatFormula.monstersAlwaysCrit   = true;
  g2DefaultRules.combatFormula.useTalentCritRoll    = true;
  g2DefaultRules.combatFormula.rangedChanceMinDist  = rangedChanceMin;
  g2DefaultRules.combatFormula.rangedChanceMaxDist  = rangedChanceMax;
  g2DefaultRules.combatFormula.maxMagicRange        = 3500.f;
  g2DefaultRules.combatFormula.meleeMultMin         = 0.5f;
  g2DefaultRules.combatFormula.meleeMultMax         = 1.5f;
  g2DefaultRules.combatFormula.meleeMultCleaveDecay = 0.6f;
  g2DefaultRules.combatFormula.attackFinishDistance = 180.f;
  g2DefaultRules.combatFormula.defaultFallGravity   = 0.00098f;
  g2DefaultRules.progression.mode                   = "gothic2";
  g2DefaultRules.progression.allowLevelZero         = true;
  g2DefaultRules.progression.xpPerVictory           = 10;
  g2DefaultRules.progression.xpPerLevelStep         = 500;
  g2DefaultRules.progression.lpPerLevel             = 10;
  g2DefaultRules.progression.hpPerLevel             = 12;
  g2DefaultRules.progression.levelUpSfx             = "LEVELUP";
  g2DefaultRules.trade.sellMultiplier               = tradeValMult;
  g2DefaultRules.trade.buyMultiplier                = tradeBuyMult;
  g2DefaultRules.tradeMultiplier                    = tradeValMult;
  g2DefaultRules.fallDamageThreshold                = 1000.f;
  }

const modkit::RulesDef& GameScript::activeRules() const noexcept {
  const auto& reg = owner.contentRegistry();
  if(reg.isFrozen() && reg.hasCustomRules())
    return reg.rules();
  return g2DefaultRules;
  }

int32_t GameScript::crimePercDistInt(std::string_view name) {
  const auto& reg = owner.contentRegistry();
  if(!reg.isFrozen() || !reg.hasCustomRules())
    return npcRuleInt(name);
  const auto& pd = reg.rules().crime.perceptionDistances;
  if(name=="PERC_DIST_DIALOG")
    return int32_t(pd.dialog);
  if(name=="PERC_DIST_HEIGHT")
    return int32_t(pd.height);
  if(name=="PERC_DIST_INDOOR_HEIGHT")
    return int32_t(pd.indoorHeight);
  if(name=="PERC_DIST_INTERMEDIAT")
    return int32_t(pd.intermediate);
  if(name=="PERC_DIST_ACTIVE_MAX")
    return int32_t(pd.activeMax);
  if(name=="PERC_DIST_MONSTER_ACTIVE_MAX")
    return int32_t(pd.monsterActiveMax);
  return npcRuleInt(name);
  }

void GameScript::executeNativeGivePlayerXp(int32_t addXp) {
  setNpcRuleInt("B_GIVEPLAYERXP.ADD_XP",addXp);
  const auto concat = std::string(itemRuntimeText("PRINT_XPGAINED"))+std::to_string(addXp);
  setNpcRuleString("B_GIVEPLAYERXP.CONCATTEXT",concat);
  ai_printscreen(concat,-1,itemRuntimeInt("YPOS_XPGAINED"),itemRuntimeText("FONT_SCREENSMALL"),2);

  if(auto* hero = findNpc(dynamic_cast<NpcInstance*>(storyActorSlot("HERO").get()))) {
    const auto outcome = modkit::RpgProgression::applyLevelUpG2(activeRules(),*hero,addXp,levelUpFn);
    if(outcome.leveledUp) {
      ai_printscreen(itemRuntimeText("PRINT_LEVELUP"),-1,itemRuntimeInt("YPOS_LEVELUP"),
                     itemRuntimeText("FONT_SCREEN"),2);
      const auto& sfx = activeRules().progression.levelUpSfx;
      snd_play(sfx.empty() ? std::string_view("LevelUp") : std::string_view(sfx));
      if(owner.modHost().hasMods() && owner.world()!=nullptr) {
        modkit::RealWorldAdapter adapter(*owner.world());
        modkit::ModEvent ev;
        ev.name = "modkit:level_up";
        ev.payload.emplace("entity",    int64_t(hero->entityId().raw));
        ev.payload.emplace("old_level", int64_t(outcome.oldLevel));
        ev.payload.emplace("new_level", int64_t(outcome.newLevel));
        ev.payload.emplace("lp_gained", int64_t(outcome.lpGained));
        ev.payload.emplace("hp_gained", int64_t(outcome.hpGained));
        owner.modHost().emitEvent(adapter,ev,0);
        }
      }
    }

  const auto savedSelf  = storyActorSlot("SELF");
  const auto savedOther = storyActorSlot("OTHER");
  const auto [selfNpc, otherNpc] = storyActors();
  const auto result = callStoryFunction("B_CHECKLOG",selfNpc,otherNpc,{});
  storyActorSlot("SELF")  = savedSelf;
  storyActorSlot("OTHER") = savedOther;
  if(!result.ok)
    Tempest::Log::e("B_CHECKLOG failed in native B_GIVEPLAYERXP: ",result.error);
  }

int32_t GameScript::evalNativeLearnCostAttribute(const std::shared_ptr<daedalus::INpc>& oth, int32_t attribut) {
  storyActorSlot("B_GETLEARNCOSTATTRIBUTE.OTH") = oth;
  setNpcRuleInt("B_GETLEARNCOSTATTRIBUTE.ATTRIBUT",attribut);
  int32_t cost = 0;
  if(oth!=nullptr) {
    std::string_view attrKey;
    int32_t trainedVal = 0;
    switch(attribut) {
      case ATR_STRENGTH:
        attrKey    = "str";
        trainedVal = oth->aivar[81];
        break;
      case ATR_DEXTERITY:
        attrKey    = "dex";
        trainedVal = oth->aivar[82];
        break;
      case ATR_MANAMAX:
        attrKey    = "mana_max";
        trainedVal = oth->aivar[83];
        break;
      default:
        break;
      }
    if(!attrKey.empty())
      cost = modkit::RpgProgression::attributeLearnCost(activeRules(),attrKey,trainedVal);
    }
  setNpcRuleInt("B_GETLEARNCOSTATTRIBUTE.KOSTEN",cost);
  return cost;
  }

int32_t GameScript::evalNativeLearnCostTalent(const std::shared_ptr<daedalus::INpc>& oth, int32_t talent, int32_t skill) {
  storyActorSlot("B_GETLEARNCOSTTALENT.OTH") = oth;
  setNpcRuleInt("B_GETLEARNCOSTTALENT.TALENT",talent);
  setNpcRuleInt("B_GETLEARNCOSTTALENT.SKILL",skill);
  int32_t trainedPercent = 0;
  if(oth!=nullptr) {
    switch(talent) {
      case TALENT_1H:       trainedPercent = oth->aivar[84]; break;
      case TALENT_2H:       trainedPercent = oth->aivar[85]; break;
      case TALENT_BOW:      trainedPercent = oth->aivar[86]; break;
      case TALENT_CROSSBOW: trainedPercent = oth->aivar[87]; break;
      default: break;
      }
    }
  const int32_t cost = modkit::RpgProgression::talentLearnCost(activeRules(),talent,skill,trainedPercent);
  setNpcRuleInt("B_GETLEARNCOSTTALENT.KOSTEN",cost);
  return cost;
  }
