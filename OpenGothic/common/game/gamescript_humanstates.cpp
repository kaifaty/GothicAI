#include "gamescript.h"

#include "gothic.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <array>

namespace {
// AR_* values used by the announcement helpers in the verified stock program.
enum class AttackAnnouncementReason : int32_t {
  LeftPortalRoom = 1,
  ClearRoom = 2,
  GuardCalledToRoom = 3,
  MonsterVsHuman = 4,
  MonsterMurderedHuman = 5,
  SheepKiller = 6,
  Theft = 7,
  UseMob = 8,
  GuardCalledToThief = 9,
  ReactToWeapon = 10,
  ReactToDamage = 11,
  GuardStopsFight = 12,
  GuildEnemy = 14,
  HumanMurderedHuman = 15,
  MonsterCloseToGate = 16,
  GuardStopsIntruder = 17,
  Kill = 19,
  };
}

void GameScript::stopControlSpell(const std::shared_ptr<daedalus::INpc>& self, bool continueRoutine) {
  npc_percenable(self,PERC_ASSESSMAGIC,int(findFunction("B_ASSESSMAGIC").ptr));
  npc_clearaiqueue(self);
  ai_standup(self);
  if(int32_t(self->guild)<npcRuleInt("GIL_SEPERATOR_HUM"))
    runDamageReaction();
  else
    npc_settempattitude(self,ATT_HOSTILE);
  if(continueRoutine)
    ai_continueroutine(self);
  }

bool GameScript::runControlSpell(Npc& npc, std::string_view name, int& result) {
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  result = 0;
  if(name=="ZS_GREENTENTACLE") {
    npc_percenable(self,PERC_ASSESSMAGIC,int(restartTentacleCallback.ptr));
    npc_percenable(self,PERC_ASSESSDAMAGE,int(damageCallback.ptr));
    npc_stopani(self,"s_GreententacleA_Victim");
    npc_stopani(self,"s_GreententacleB_Victim");
    npc_stopani(self,"s_GreententacleC_Victim");
    npc_clearaiqueue(self);
    ai_standup(self);
    if(npcBodyStateContains(self,int32_t(BS_UNCONSCIOUS)))
      return true;
    if(int32_t(self->guild)<npcRuleInt("GIL_SEPERATOR_HUM")) {
      static constexpr std::string_view humanPoses[] = {
        "T_STAND_2_GREENTENTACLEA_VICTIM", "T_STAND_2_GREENTENTACLEB_VICTIM", "T_STAND_2_GREENTENTACLEC_VICTIM",
        };
      const auto pose = npcRuleInt("ZS_GREENTENTACLE.RANDY");
      if(size_t(pose)<std::size(humanPoses))
        ai_playanibs(self,humanPoses[size_t(pose)],BS_UNCONSCIOUS);
      } else {
      ai_playanibs(self,"T_STAND_2_FREEZE_VICTIM",BS_UNCONSCIOUS);
      }
    return true;
    }
  if(name=="ZS_GREENTENTACLE_LOOP") {
    result = LOOP_CONTINUE;
    if(npc_getstatetime(self)>npcRuleInt("SPL_TIME_GREENTENTACLE")) {
      stopControlSpell(self,false);
      result = LOOP_END;
      }
    return true;
    }
  if(name=="ZS_SHORTZAPPED") {
    npc_percenable(self,PERC_ASSESSSTOPMAGIC,int(stopShortZapCallback.ptr));
    if(npc_hasbodyflag(self,npcRuleInt("BS_FLAG_INTERRUPTABLE")))
      ai_standupquick(self);
    else
      ai_standup(self);
    if(int32_t(self->guild)<npcRuleInt("GIL_SEPERATOR_HUM"))
      ai_playani(self,"T_STAND_2_LIGHTNING_VICTIM");
    return true;
    }
  if(name=="ZS_SHORTZAPPED_LOOP") {
    if(npc_getstatetime(self)>npcRuleInt("SPL_TIME_SHORTZAPPED"))
      stopControlSpell(self,true);
    return true;
    }
  return name=="ZS_GREENTENTACLE_END" || name=="ZS_SHORTZAPPED_END";
  }

void GameScript::validateCombatTarget(const std::shared_ptr<daedalus::INpc>& self) {
  constexpr size_t lastTarget = 7; // AIV_LASTTARGET
  constexpr size_t loadedGame = 65; // AIV_LOADGAME
  if(self==nullptr)
    return;
  if(!hlp_isvalidnpc(nativeNpc("OTHER"))) {
    const auto savedTarget = hlp_getnpc(self->aivar[lastTarget]);
    storyActorSlot("OTHER") = savedTarget;
    npc_settarget(self,savedTarget);
    self->aivar[loadedGame] = 1;
    } else {
    npc_gettarget(self);
    self->aivar[lastTarget] = hlp_getinstanceid(storyActorSlot("OTHER"));
    self->aivar[loadedGame] = 0;
    }
  }

bool GameScript::runHumanFlee(Npc& npc, std::string_view name, int& result) {
  constexpr size_t loadedGame = 65; // AIV_LOADGAME
  constexpr std::string_view fleeOverlay = "HUMANS_FLEE.MDS";
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  if(name=="ZS_FLEE") {
    npc_percenable(self,PERC_ASSESSMAGIC,int(findFunction("B_ASSESSMAGIC").ptr));
    validateCombatTarget(self);
    if(self->aivar[loadedGame]==0)
      sayToNpc(self,nativeNpc("OTHER"),"$RUNAWAY",true);
    ai_removeweapon(self);
    ai_setwalkmode(self,npcRuleInt("NPC_RUN"));
    mdl_applyoverlaymds(self,fleeOverlay);
    result = 0;
    return true;
    }
  if(name=="ZS_FLEE_LOOP") {
    npc_gettarget(self);
    const auto target = nativeNpc("OTHER");
    if(npc_getdisttonpc(self,target)>npcRuleInt("FIGHT_DIST_CANCEL") ||
       isNpcDownInScript(target)) {
      npc_clearaiqueue(self);
      result = LOOP_END;
      } else {
      ai_flee(self);
      result = LOOP_CONTINUE;
      }
    return true;
    }
  if(name=="ZS_FLEE_END") {
    mdl_removeoverlaymds(self,fleeOverlay);
    ai_standup(self);
    ai_startstate(self,int(findFunction("ZS_HEALSELF").ptr),1,"");
    result = 0;
    return true;
    }
  return false;
  }

bool GameScript::runWatchFight(Npc& npc, std::string_view name, int& result) {
  constexpr size_t inPosition = 19; // AIV_TAPOSITION
  constexpr size_t lastTurn = 68; // AIV_STATETIME
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto victim = [&] { return nativeNpc("VICTIM"); };
  const auto constant = [&](std::string_view name) { return npcRuleInt(name); };
  const auto guild = [](const std::shared_ptr<daedalus::INpc>& actor) { return actor ? int32_t(actor->guild) : 0; };
  const auto turn = [&](const std::shared_ptr<daedalus::INpc>& actor) {
    turnToNpc(self,actor);
    };
  auto& aivar = self->aivar;
  if(name=="ZS_WATCHFIGHT") {
    npc_percenable(self,PERC_ASSESSDEFEAT,int(findFunction("B_ASSESSDEFEAT").ptr));
    npc_percenable(self,PERC_ASSESSOTHERSDAMAGE,int(findFunction("B_CHEERFIGHT").ptr));
    setPerceptionPreset(false);
    ai_standup(self);
    turn(victim());
    ai_removeweapon(self);
    const auto separator = constant("GIL_SEPERATOR_HUM");
    const auto distance = constant("PERC_DIST_INTERMEDIAT");
    if(guild(victim())<separator && guild(other())<separator &&
       !npc_isinstate(victim(),int(ZS_Unconscious)) && !npc_isinstate(other(),int(ZS_Unconscious)) &&
       (npc_getdisttonpc(self,victim())<distance || npc_getdisttonpc(self,other())<distance)) {
      const bool tough = isToughGuy(self);
      const std::string_view line = tough ? "$THERESAFIGHT" : "$OHMYGODITSAFIGHT";
      sayToNpc(self,other(),line);
      }
    aivar[inPosition] = constant("NOTINPOS");
    aivar[lastTurn] = 0;
    result = 0;
    return true;
    }
  if(name=="ZS_WATCHFIGHT_LOOP") {
    const auto outerRange = constant("WATCHFIGHT_DIST_MAX");
    if(npc_getdisttonpc(self,victim())>outerRange && npc_getdisttonpc(self,other())>outerRange) {
      npc_clearaiqueue(self);
      result = LOOP_END;
      return true;
      }
    const auto react = int(findFunction("ZS_REACTTODAMAGE").ptr);
    const auto stillFighting = [&](const std::shared_ptr<daedalus::INpc>& actor) {
      return npc_isinstate(actor,react) || npc_isinstate(actor,int(ZS_Attack));
      };
    if(npc_getstatetime(self)>0 && !stillFighting(victim()) && !stillFighting(other())) {
      const auto down = [&](const std::shared_ptr<daedalus::INpc>& actor) {
        return npc_isinstate(actor,int(ZS_Dead)) || npc_isinstate(actor,int(ZS_Unconscious));
        };
      if((down(victim()) || down(other())) && aivar[inPosition]==constant("NOTINPOS")) {
        aivar[inPosition] = constant("ISINPOS");
        result = LOOP_CONTINUE;
        } else {
        npc_clearaiqueue(self);
        result = LOOP_END;
        }
      return true;
      }
    // The stock loop still evaluates this policy on the continuing path.
    isToughGuy(self);
    const auto innerRange = constant("WATCHFIGHT_DIST_MIN");
    if(npc_getdisttonpc(self,victim())<=innerRange || npc_getdisttonpc(self,other())<=innerRange) {
      npc_clearaiqueue(self);
      const bool otherIsCloser = npc_getdisttonpc(self,other())<=npc_getdisttonpc(self,victim());
      turn(otherIsCloser ? victim() : other());
      ai_dodge(self);
      }
    else if(npc_getstatetime(self)!=aivar[lastTurn]) {
      const bool otherIsCloser = npc_getdisttonpc(self,other())<=npc_getdisttonpc(self,victim());
      turn(otherIsCloser ? other() : victim());
      aivar[lastTurn] = npc_getstatetime(self);
      }
    result = LOOP_CONTINUE;
    return true;
    }
  if(name=="ZS_WATCHFIGHT_END") {
    result = 0;
    return true;
    }
  return false;
  }

bool GameScript::runFakeGuildComment(Npc& npc, std::string_view functionName, int& result) {
  if(functionName!="ZS_COMMENTFAKEGUILD")
    return false;
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto seated = [&](const std::shared_ptr<daedalus::INpc>& actor) {
    return npcBodyStateContains(actor,int32_t(BS_SIT));
    };
  setPerceptionPreset(false);
  ai_standup(self);
  if(!seated(self))
    turnToNpc(self,other());
  if(!seated(other())) {
    turnToNpc(other(),self);
    if(npc_getdisttonpc(other(),self)<80)
      ai_dodge(other());
    }

  std::string_view line;
  if(npc_hasequippedarmor(other())) {
    storyActorSlot("ZS_COMMENTFAKEGUILD.ITM") = npc_getequippedarmor(other());
    switch(self->guild) {
      case GIL_PAL: case GIL_MIL: line = "$ADDON_WRONGARMOR_MIL"; break;
      case GIL_KDF: case GIL_NOV: line = "$ADDON_WRONGARMOR_KDF"; break;
      case GIL_DJG: case GIL_SLD: line = "$ADDON_WRONGARMOR_SLD"; break;
      default: line = "$ADDON_WRONGARMOR"; break;
      }
    } else if(self->guild==GIL_BDT) {
    line = "$ADDON_NOARMOR_BDT";
    }
  if(!line.empty())
    sayToNpc(self,other(),line);
  result = 0;
  return true;
  }

bool GameScript::runHumanPlunder(Npc& npc, std::string_view name, int& result) {
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto transfer = [&](int item, int amount) {
    createinvitems(self,item,amount);
    npc_removeinvitems(other(),item,amount);
    };
  const auto heal = [&] {
    if(self->attribute[NpcAttribute::HITPOINTS]<self->attribute[NpcAttribute::HITPOINTS_MAX]/2)
      ai_startstate(self,int(findFunction("ZS_HEALSELF").ptr),0,"");
    };
  if(name=="ZS_GETMEAT") {
    setPerceptionPreset(false);
    ai_standup(self);
    ai_gotonpc(self,other());
    ai_turntonpc(self,other());
    ai_playani(self,"T_PLUNDER");
    const auto meat = int(findSymbolIndex("ITFOMUTTONRAW"));
    const auto amount = npc_hasitems(other(),meat);
    setNpcRuleInt("ZS_GETMEAT.X",amount);
    transfer(meat,amount);
    heal();
    result = 0;
    return true;
    }
  if(name=="ZS_RANSACKBODY") {
    setPerceptionPreset(true);
    ai_standup(self);
    ai_gotonpc(self,other());
    result = 0;
    return true;
    }
  if(name=="ZS_RANSACKBODY_LOOP") {
    result = LOOP_END;
    return true;
    }
  if(name!="ZS_RANSACKBODY_END")
    return false;

  turnToNpc(self,other());
  ai_playani(self,"T_PLUNDER");
  const auto questStock = [&](std::string_view owner, int item) {
    const auto ownerId = hlp_getinstanceid(storyActorSlot(owner));
    const auto amount = npc_hasitems(other(),item);
    return ownerId==hlp_getinstanceid(self) ? amount : 0;
    };
  const auto hammer = int(findSymbolIndex("HOLY_HAMMER_MIS"));
  const auto sword = int(findSymbolIndex("ITMW_2H_ROD"));
  const auto key = int(findSymbolIndex("ITKE_GREG_ADDON_MIS"));
  if(questStock("GARWIG",hammer)>0)
    transfer(hammer,1);
  if(questStock("ROD",sword)>0) {
    transfer(sword,1);
    ai_equipbestmeleeweapon(self);
    }
  if(questStock("FRANCIS",key)!=0)
    transfer(key,1);

  const auto gold = int(findSymbolIndex("ITMI_GOLD"));
  const auto amount = npc_hasitems(other(),gold);
  if(amount>0) {
    setNpcRuleInt("ZS_RANSACKBODY_END.X",amount);
    transfer(gold,amount);
    }
  const std::string_view line = amount>0 ? "$ITOOKYOURGOLD" : "$SHITNOGOLD";
  sayToNpc(self,other(),line);

  npc_perceiveall(self);
  // Both scans can update ITEM. Melee weapons take precedence when both find a candidate.
  const bool foundRanged = wld_detectitem(self,npcRuleInt("ITEM_KAT_FF"));
  const bool foundMelee = wld_detectitem(self,npcRuleInt("ITEM_KAT_NF"));
  if(foundRanged || foundMelee) {
    const auto item = std::dynamic_pointer_cast<daedalus::IItem>(storyActorSlot("ITEM"));
    if(hlp_isvaliditem(item) && npc_getdisttoitem(self,item)<500) {
      ai_takeitem(self,item);
      sayToNpc(self,self,"$ITAKEYOURWEAPON");
      ai_equipbestmeleeweapon(self);
      ai_equipbestrangedweapon(self);
      }
    }
  heal();
  result = 0;
  return true;
  }

void GameScript::sayAttackReason() {
  constexpr size_t attackReason = 9; // AIV_ATTACKREASON
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  using Reason = AttackAnnouncementReason;

  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  if(self==nullptr)
    return;
  const auto reason = Reason(self->aivar[attackReason]);
  const auto guild = other ? int32_t(other->guild) : int32_t(GIL_NONE);
  const auto say = [&](std::string_view line) { sayToNpc(self,other,line,true); };
  const auto fightSound = [&] { npc_sendpassiveperc(self,PERC_ASSESSFIGHTSOUND,self,other); };

  const bool personalHostility = npc_getattitude(self,other)==ATT_HOSTILE;
  const bool guildHostility = wld_getguildattitude(int32_t(self->guild),guild)==ATT_HOSTILE;
  if(personalHostility && !guildHostility) {
    if(reason!=Reason::Kill)
      say("$IGETYOUSTILL");
    return;
    }
  if(reason==Reason::GuildEnemy) {
    if(self->aivar[partyMember]==1) {
      const auto roll = hlp_random(100);
      setNpcRuleInt("B_SAY_ATTACKREASON.RND",roll);
      if(roll>15)
        return;
      }
    if(guild<int32_t(GIL_SEPERATOR_HUM)) {
      if(isPlayerFakeBandit(self,other))
        say("$ADDON_DIEBANDIT");
      else if(isPlayerFakePirate(self,other))
        say("$ADDON_DIRTYPIRATE");
      else
        say("$DIEENEMY");
      } else if(self->voice==9) {
      const auto roll = hlp_random(3);
      setNpcRuleInt("B_SAY_ATTACKREASON.RANDOM",roll);
      static constexpr std::string_view lines[] = {"$DIEMONSTER","$ADDON_DIEMONSTER","$ADDON_DIEMONSTER2"};
      say(lines[size_t(roll)]);
      } else {
      say("$DIEMONSTER");
      }
    fightSound();
    return;
    }

  switch(reason) {
    case Reason::Theft:                 say("$DIRTYTHIEF"); break;
    case Reason::UseMob:                say("$HANDSOFF"); break;
    case Reason::SheepKiller:           say(guild<int32_t(GIL_SEPERATOR_HUM) ? "$SHEEPKILLER" : "$SHEEPKILLERMONSTER"); break;
    case Reason::HumanMurderedHuman:    say("$YOUMURDERER"); fightSound(); break;
    case Reason::MonsterVsHuman:        say("$DIEMONSTER"); fightSound(); break;
    case Reason::MonsterCloseToGate:    say("$DIESTUPIDBEAST"); break;
    case Reason::ReactToDamage:         say(guild>int32_t(GIL_SEPERATOR_HUM) ? "$YOUASKEDFORIT" : "$YOUDAREHITME"); break;
    case Reason::ReactToWeapon:         say("$YOUASKEDFORIT"); break;
    case Reason::ClearRoom:             say("$THENIBEATYOUOUTOFHERE"); break;
    case Reason::LeftPortalRoom:        say("$WHATDIDYOUDOINTHERE"); break;
    case Reason::GuardStopsFight:       say("$WILLYOUSTOPFIGHTING"); break;
    default: break;
    }
  }

void GameScript::sayAttackEnd() {
  constexpr size_t lastTarget = 7; // AIV_LASTTARGET
  constexpr size_t attackReason = 9; // AIV_ATTACKREASON
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  constexpr size_t killedByPlayer = 67; // AIV_KILLEDBYPLAYER
  using Reason = AttackAnnouncementReason;

  const auto self = nativeNpc("SELF");
  const auto other = nativeNpc("OTHER");
  if(self==nullptr)
    return;
  const auto reason = Reason(self->aivar[attackReason]);
  const auto guild = other ? int32_t(other->guild) : int32_t(GIL_NONE);
  const auto say = [&](std::string_view line) { sayToNpc(self,other,line); };
  const auto sayHumanEnd = [&](std::string_view ownTarget) {
    if(npc_isdead(other))
      say("$ENEMYKILLED");
    else if(self->aivar[lastTarget]==hlp_getinstanceid(other))
      say(ownTarget);
    else
      say("$GOODKILL");
    };
  if(reason==Reason::GuildEnemy || reason==Reason::MonsterMurderedHuman) {
    if(guild<int32_t(GIL_SEPERATOR_HUM)) {
      sayHumanEnd("$KILLENEMY");
      return;
      }
    if(self->aivar[partyMember]==1) {
      const auto roll = hlp_random(100);
      setNpcRuleInt("B_SAY_ATTACKEND.RND",roll);
      if(guild!=GIL_DRAGON && roll>15)
        return;
      }
    if(other && other->aivar[killedByPlayer]!=0) {
      say("$GOODMONSTERKILL");
      } else if(self->voice==9) {
      const auto roll = hlp_random(2);
      setNpcRuleInt("B_SAY_ATTACKEND.RANDOM",roll);
      say(roll==0 ? "$ADDON_MONSTERKILLED" : "$ADDON_MONSTERKILLED2");
      } else if(self->voice==12) {
      static constexpr std::string_view gorn[] = {"GORN_DI","GORNNW_NACH_DJG","GORNNW_VOR_DJG","GORNDJG","GORNOW"};
      const auto selfId = hlp_getinstanceid(self);
      if(std::ranges::any_of(gorn,[&](std::string_view name) { return selfId==hlp_getinstanceid(storyActorSlot(name)); })) {
        const auto roll = hlp_random(2);
        setNpcRuleInt("B_SAY_ATTACKEND.RANDY",roll);
        say(roll==0 ? "$ADDON_MONSTERKILLED" : "$MONSTERKILLED");
        } else {
        say("$ADDON_MONSTERKILLED");
        }
      } else {
      say("$MONSTERKILLED");
      }
    return;
    }

  switch(reason) {
    case Reason::Theft:                 say("$THIEFDOWN"); break;
    case Reason::UseMob:
    case Reason::GuardCalledToThief:    say("$RUMFUMMLERDOWN"); break;
    case Reason::SheepKiller:           say(guild<int32_t(GIL_SEPERATOR_HUM) ? "$SHEEPATTACKERDOWN" : "$MONSTERKILLED"); break;
    case Reason::HumanMurderedHuman:    sayHumanEnd("$KILLMURDERER"); break;
    case Reason::MonsterVsHuman:        say(self->voice==12 || self->voice==9 ? "$ADDON_MONSTERKILLED" : "$MONSTERKILLED"); break;
    case Reason::MonsterCloseToGate:    say("$STUPIDBEASTKILLED"); break;
    case Reason::ReactToDamage:         say("$NEVERHITMEAGAIN"); break;
    case Reason::ReactToWeapon:         say("$YOUBETTERSHOULDHAVELISTENED"); break;
    case Reason::GuardCalledToRoom:
    case Reason::ClearRoom:             say(isBotheredByPlayerRoomGuild(self) ? "$GETUPANDBEGONE" : "$NEVERENTERROOMAGAIN"); break;
    case Reason::LeftPortalRoom:        say("$NEVERENTERROOMAGAIN"); break;
    case Reason::GuardStopsIntruder:    say("$KILLENEMY"); break;
    case Reason::GuardStopsFight:       if(guild!=GIL_DJG && guild!=GIL_SLD) say("$THEREISNOFIGHTINGHERE"); break;
    default: break;
    }
  }

void GameScript::rememberFleeCheck(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  // The verified program always returns FALSE after assigning the parameters.
  storyActorSlot("C_WANTTOFLEE.OTH") = other;
  storyActorSlot("C_WANTTOFLEE.SLF") = self;
  }

bool GameScript::alwaysRansacks(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("C_NPCRANSACKSALWAYS.SLF") = self;
  const auto other = nativeNpc("OTHER");
  const auto id = hlp_getinstanceid(self);
  const auto carriesItemFor = [&](std::string_view owner, std::string_view item) {
    return npc_hasitems(other,int(findSymbolIndex(item)))>0 && hlp_getinstanceid(storyActorSlot(owner))==id;
    };
  return carriesItemFor("GARWIG","HOLY_HAMMER_MIS") || carriesItemFor("ROD","ITMW_2H_ROD");
  }

bool GameScript::wantsToRansack(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("C_WANTTORANSACK.SLF") = self;
  const auto other = nativeNpc("OTHER");
  if(self==nullptr || (npc_isplayer(other) && self->type==NpcType::G2_FRIEND) ||
     hlp_getinstanceid(self)==hlp_getinstanceid(storyActorSlot("RAVEN")))
    return false;
  const auto guild = self->guild;
  return guild!=GIL_KDW && guild!=GIL_NOV && guild!=GIL_KDF && guild!=GIL_PAL && guild!=GIL_ORC && guild!=GIL_DMT;
  }

void GameScript::queueFinishingMove(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("B_FINISHINGMOVE.OTH") = other;
  storyActorSlot("B_FINISHINGMOVE.SLF") = self;
  if(!npc_isinfightmode(self,int(FightMode::FMODE_MELEE)))
    npc_settofightmode(self,int(findSymbolIndex("ITMW_1H_MISC_SWORD")));
  ai_finishingmove(self,other);
  }

bool GameScript::runHumanAttack(Npc& npc, std::string_view name, int& result) {
  constexpr size_t lastFightAgainstPlayer = 0; // AIV_LASTFIGHTAGAINSTPLAYER
  constexpr size_t invincible = 4; // AIV_INVINCIBLE
  constexpr size_t lastTarget = 7; // AIV_LASTTARGET
  constexpr size_t pursuitEnded = 8; // AIV_PURSUITEND
  constexpr size_t attackReason = 9; // AIV_ATTACKREASON
  constexpr size_t ransacked = 10; // AIV_RANSACKED
  constexpr size_t guardPassageStatus = 12; // AIV_GUARDPASSAGE_STATUS
  constexpr size_t guardCalls = 19; // AIV_TAPOSITION
  constexpr size_t selectedSpell = 20; // AIV_SELECTSPELL
  constexpr size_t hitByOther = 22; // AIV_HITBYOTHERNPC
  constexpr size_t waitBeforeAttack = 23; // AIV_WAITBEFOREATTACK
  constexpr size_t lastAbsolution = 24; // AIV_LASTABSOLUTIONLEVEL
  constexpr size_t followTime = 27; // AIV_MM_FOLLOWTIME
  constexpr size_t followInWater = 28; // AIV_MM_FOLLOWINWATER
  constexpr size_t arenaFight = 45; // AIV_ARENAFIGHT
  constexpr size_t lastPlayerAttackReason = 47; // AIV_LASTPLAYERAR
  constexpr size_t maxDistanceToWayPoint = 59; // AIV_MAXDISTTOWP
  constexpr size_t originalTactic = 60; // AIV_ORIGINALFIGHTTACTIC
  constexpr size_t fightDistanceCancel = 63; // AIV_FIGHTDISTCANCEL
  constexpr size_t lastFightComment = 64; // AIV_LASTFIGHTCOMMENT
  constexpr size_t loadedGame = 65; // AIV_LOADGAME
  constexpr size_t killedByPlayer = 67; // AIV_KILLEDBYPLAYER
  constexpr size_t stateTime = 68; // AIV_STATETIME
  constexpr size_t pursuitDistance = 69; // AIV_DIST

  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto hero = [&] { return nativeNpc("HERO"); };
  const auto constant = [&](std::string_view name) { return npcRuleInt(name); };
  const auto absolution = [&] { return currentAbsolutionLevel(self); };
  const auto bodyState = [&](int32_t body) { return npcBodyStateContains(other(),body); };
  const auto targetDown = [&] { return isNpcDownInScript(other()); };
  const auto stopPursuit = [&] {
    npc_clearaiqueue(self);
    ai_standup(self);
    };
  const auto turnToTarget = [&] { turnToNpc(self,other()); };
  const auto say = [&](std::string_view line) { sayToNpc(self,other(),line); };
  const auto start = [&](std::string_view state) { ai_startstate(self,int(findFunction(state).ptr),0,""); };
  const auto targetValue = [&](size_t slot) { const auto target = other(); return target ? target->aivar[slot] : 0; };
  const auto guild = [](const std::shared_ptr<daedalus::INpc>& actor) { return actor ? int32_t(actor->guild) : 0; };
  auto& aivar = self->aivar;
  if(name=="ZS_ATTACK") {
    result = 0;
    setPerceptionPreset(false);
    npc_percenable(self,PERC_ASSESSSURPRISE,int(findFunction("B_ASSESSSURPRISE").ptr));
    validateCombatTarget(self);
    aivar[lastTarget] = hlp_getinstanceid(other());
    rememberFleeCheck(self,other());
    if(aivar[loadedGame]==0)
      sayAttackReason();
    if(npc_isinfightmode(self,int(FightMode::FMODE_NONE))) {
      ai_equipbestrangedweapon(self);
      ai_equipbestmeleeweapon(self);
      }
    ai_standup(self);
    stopLookAtNpc(self);
    turnToTarget();
    ai_setwalkmode(self,constant("NPC_RUN"));
    aivar[guardPassageStatus] = constant("GP_NONE");
    aivar[lastAbsolution] = absolution();
    aivar[pursuitEnded] = 0;
    aivar[stateTime] = 0;
    aivar[guardCalls] = 0;
    aivar[hitByOther] = 0;
    aivar[selectedSpell] = 0;
    return true;
    }

  if(name=="ZS_ATTACK_LOOP") {
    result = LOOP_CONTINUE;
    runGregRoutineTransition(*self);
    npc_gettarget(self);
    if(npc_getdisttonpc(self,other())>aivar[fightDistanceCancel]) {
      stopPursuit();
      aivar[pursuitEnded] = 1;
      result = LOOP_END;
      return true;
      }
    if(aivar[pursuitEnded]==0 && npc_getstatetime(self)>aivar[followTime]) {
      stopPursuit();
      aivar[pursuitEnded] = 1;
      aivar[pursuitDistance] = npc_getdisttonpc(self,other());
      aivar[stateTime] = npc_getstatetime(self);
      if(guild(other())<constant("GIL_SEPERATOR_HUM"))
        say("$RUNCOWARD");
      }
    if(aivar[pursuitEnded]==1) {
      if(npc_getdisttonpc(self,other())>self->senses_range) {
        result = LOOP_END;
        return true;
        }
      if(npc_getstatetime(self)>aivar[stateTime]) {
        const bool jumping = bodyState(BS_JUMP);
        const bool running = bodyState(BS_RUN);
        if((!jumping && !running) || npc_getdisttonpc(self,other())<aivar[pursuitDistance]) {
          aivar[pursuitEnded] = 0;
          npc_setstatetime(self,0);
          aivar[stateTime] = 0;
          } else {
          turnToTarget();
          aivar[pursuitDistance] = npc_getdisttonpc(self,other());
          aivar[stateTime] = npc_getstatetime(self);
          }
        }
      return true;
      }
    if(absolution()>aivar[lastAbsolution]) {
      stopPursuit();
      result = LOOP_END;
      return true;
      }
    const bool diving = bodyState(BS_DIVE);
    const bool swimming = bodyState(BS_SWIM);
    if(aivar[followInWater]==0 && (diving || swimming)) {
      stopPursuit();
      aivar[pursuitEnded] = 1;
      result = LOOP_END;
      return true;
      }
    if(aivar[waitBeforeAttack]>=1) {
      ai_wait(self,0.8f);
      aivar[waitBeforeAttack] = 0;
      }
    if(aivar[maxDistanceToWayPoint]>0) {
      const bool targetOutside = npc_getdisttowp(other(),self->wp)>aivar[maxDistanceToWayPoint];
      const bool selfOutside = npc_getdisttowp(self,self->wp)>aivar[maxDistanceToWayPoint];
      self->fight_tactic = targetOutside && selfOutside ? constant("FAI_NAILED") : aivar[originalTactic];
      }
    const bool jumping = bodyState(BS_JUMP);
    const bool running = bodyState(BS_RUN);
    if(!jumping && !running)
      npc_setstatetime(self,0);
    if(aivar[guardCalls]==0 && npc_getstatetime(self)>2) {
      callGuards();
      aivar[guardCalls] = 1;
      }
    if(aivar[guardCalls]==1 && npc_getstatetime(self)>8) {
      callGuards();
      aivar[guardCalls] = 2;
      }
    createAmmo(self);
    selectWeapon(self,other());
    if(!targetDown() && hlp_isvalidnpc(other())) {
      if(targetValue(invincible)==0)
        ai_attack(self);
      else
        npc_clearaiqueue(self);
      aivar[lastTarget] = hlp_getinstanceid(other());
      return true;
      }
    npc_clearaiqueue(self);
    if(targetDown() && npc_isplayer(other()) && hlp_isvalidnpc(other()))
      npc_settempattitude(self,npc_getpermattitude(self,hero()));
    if(aivar[attackReason]!=constant("AR_KILL")) {
      npc_perceiveall(self);
      npc_getnexttarget(self);
      }
    const bool fakeBandit = isPlayerFakeBandit(self,other());
    const bool vulnerable = targetValue(invincible)==0;
    const bool nearHeight = npc_getheighttonpc(self,other())<constant("PERC_DIST_HEIGHT");
    const bool nearDistance = npc_getdisttonpc(self,other())<constant("PERC_DIST_INTERMEDIAT");
    const bool player = npc_isplayer(other());
    const bool down = targetDown();
    if(!(self->guild==GIL_BDT && fakeBandit) && vulnerable && nearHeight && (player || nearDistance) &&
       !down && hlp_isvalidnpc(other())) {
      if(wld_getguildattitude(int(self->guild),guild(other()))==ATT_HOSTILE) {
        const auto reason = constant("AR_GUILDENEMY");
        aivar[attackReason] = reason;
        if(player) {
          aivar[lastPlayerAttackReason] = reason;
          aivar[lastFightAgainstPlayer] = constant("FIGHT_CANCEL");
          aivar[lastFightComment] = 0;
          }
        } else if(npc_getattitude(self,other())==ATT_HOSTILE) {
        aivar[attackReason] = aivar[lastPlayerAttackReason];
        }
      return true;
      }
    npc_clearaiqueue(self);
    if(aivar[lastTarget]!=hlp_getinstanceid(hero()) && aivar[lastFightAgainstPlayer]==constant("FIGHT_CANCEL"))
      aivar[lastFightComment] = 1;
    result = LOOP_END;
    return true;
    }

  if(name!="ZS_ATTACK_END")
    return false;
  result = 0;
  storyActorSlot("OTHER") = hlp_getnpc(aivar[lastTarget]);
  if(aivar[pursuitEnded]==1) {
    if(self->type!=NpcType::G2_FRIEND && npc_isplayer(other()) && hlp_isvalidnpc(other()))
      npc_settempattitude(self,ATT_HOSTILE);
    if(aivar[arenaFight]==constant("AF_RUNNING"))
      aivar[arenaFight] = constant("AF_AFTER");
    }
  if(aivar[pursuitEnded]==0) {
    if(absolution()>aivar[lastAbsolution])
      say("$WISEMOVE");
    else
      sayAttackEnd();
    }
  if(wld_getguildattitude(int(self->guild),guild(hero()))!=ATT_HOSTILE && targetValue(killedByPlayer)==1)
    setCombatAttitude(self,ATT_FRIENDLY);
  if(hasAttackReasonToKill(self) && npc_isinstate(other(),int(ZS_Unconscious)))
    queueFinishingMove(self,other());
  ai_removeweapon(self);
  const bool near = npc_getdisttonpc(self,other())<constant("PERC_DIST_INTERMEDIAT");
  const bool alwaysRansack = alwaysRansacks(self);
  const bool robbed = targetValue(ransacked)!=0;
  const bool wantToRansack = wantsToRansack(self);
  const bool down = targetDown();
  if(near && (alwaysRansack || !robbed) && wantToRansack && down) {
    if(const auto target = other())
      target->aivar[ransacked] = 1;
    if(guild(other())<constant("GIL_SEPERATOR_HUM")) {
      start("ZS_RANSACKBODY");
      return true;
      }
    if(npc_hasitems(other(),int(findSymbolIndex("ITFOMUTTONRAW")))>0 &&
       hlp_getinstanceid(storyActorSlot("ALLIGATORJACK"))==hlp_getinstanceid(self)) {
      start("ZS_GETMEAT");
      return true;
      }
    }
  if(self->attribute[NpcAttribute::HITPOINTS]<self->attribute[NpcAttribute::HITPOINTS_MAX]/2)
    start("ZS_HEALSELF");
  return true;
  }

bool GameScript::runHumanReaction(Npc& npc, std::string_view name, int& result) {
  constexpr size_t lastFightAgainstPlayer = 0; // AIV_LASTFIGHTAGAINSTPLAYER
  constexpr size_t repeatedWarning = 19; // AIV_TAPOSITION
  constexpr size_t lastPlayerAttackReason = 47; // AIV_LASTPLAYERAR
  constexpr size_t turnTime = 68; // AIV_STATETIME
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return storyActorSlot("OTHER"); };
  const auto otherNpc = [&] { return std::dynamic_pointer_cast<daedalus::INpc>(other()); };
  const auto say = [&](std::string_view line) {
    sayToNpc(self,otherNpc(),line);
    };
  const auto turnToOther = [&] {
    turnToNpc(self,otherNpc());
    };
  const auto stopLook = [&] {
    stopLookAtNpc(self);
    };
  const auto inFightMode = [&](FightMode mode) {
    return npc_isinfightmode(otherNpc(),int(mode));
    };

  const bool weapon = name.starts_with("ZS_REACTTOWEAPON");
  auto& aivar = self->aivar;
  if(name=="ZS_REACTTODAMAGE" || name=="ZS_REACTTOWEAPON") {
    result = 0;
    if(weapon) {
      setPerceptionPreset(false);
      npc_percenable(self,PERC_ASSESSFIGHTSOUND,int(findFunction("B_ASSESSFIGHTSOUND").ptr));
      if(runEnemyReaction()!=0)
        return true;
      ai_standup(self);
      } else {
      setPerceptionPreset(true);
      }
    lookAtNpc(self,otherNpc());
    selectWeapon(self,otherNpc());
    turnToOther();
    if(weapon) {
      if(npc_isplayer(otherNpc()) && aivar[lastPlayerAttackReason]!=npcRuleInt("AR_NONE") &&
         aivar[lastFightAgainstPlayer]==npcRuleInt("FIGHT_WON")) {
        say("$LOOKINGFORTROUBLEAGAIN");
        }
      else if(npcRuleInt("PLAYER_DRAWWEAPONCOMMENT")==0) {
        say(inFightMode(FightMode::FMODE_MAGIC) ? "$STOPMAGIC" : "$WEAPONDOWN");
        setNpcRuleInt("PLAYER_DRAWWEAPONCOMMENT",1);
        }
      npc_sendpassiveperc(self,PERC_ASSESSWARN,self,otherNpc());
      aivar[repeatedWarning] = 0;
      } else {
      say("$WHATAREYOUDOING");
      }
    aivar[turnTime] = 0;
    return true;
    }

  if(name=="ZS_REACTTODAMAGE_LOOP" || name=="ZS_REACTTOWEAPON_LOOP") {
    if(weapon) {
      const bool farAway = npc_getdisttonpc(self,otherNpc())>npcRuleInt("PERC_DIST_INTERMEDIAT");
      if(farAway || inFightMode(FightMode::FMODE_NONE)) {
        npc_clearaiqueue(self);
        if(!farAway)
          say("$WISEMOVE");
        ai_removeweapon(self);
        stopLook();
        result = LOOP_END;
        return true;
        }
      }
    if(npc_getstatetime(self)>aivar[turnTime]) {
      if(!npc_canseenpc(self,otherNpc())) {
        if(weapon)
          turnToOther();
        else
          ai_turntonpc(self,otherNpc());
        }
      ++aivar[turnTime];
      }
    if(weapon) {
      if(npc_getstatetime(self)>5 && aivar[repeatedWarning]==0) {
        say(inFightMode(FightMode::FMODE_MAGIC) ? "$ISAIDSTOPMAGIC" : "$ISAIDWEAPONDOWN");
        aivar[repeatedWarning] = 1;
        }
      if(npc_getstatetime(self)>10)
        startNpcAttack(self,otherNpc(),npcRuleInt("AR_REACTTOWEAPON"),0);
      result = LOOP_CONTINUE;
      } else {
      result = npc_getstatetime(self)>10 ? LOOP_END : LOOP_CONTINUE;
      }
    return true;
    }

  if(name=="ZS_REACTTODAMAGE_END" || name=="ZS_REACTTOWEAPON_END") {
    if(!weapon)
      ai_removeweapon(self);
    stopLook();
    if(weapon)
      ai_startstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr),1,"");
    result = 0;
    return true;
    }
  return false;
  }

bool GameScript::runObservePlayer(Npc& npc, std::string_view name, int& result) {
  constexpr size_t seenLeftRoom = 21; // AIV_SEENLEFTROOM in the verified program
  constexpr size_t turnInterval = 68; // AIV_STATETIME in the verified program
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  // Read OTHER from the live script context after each shared helper.
  const auto otherNpc = [&] { return nativeNpc("OTHER"); };
  const auto hasBodyState = [&](const std::shared_ptr<daedalus::INpc>& actor, int32_t state) {
    return ActivityDefinitions::bodyStateContains(npc_getbodystate(actor),state);
    };
  const auto say = [&](std::string_view line) {
    sayToNpc(self,otherNpc(),line);
    };
  const auto turnToOther = [&] {
    turnToNpc(self,otherNpc());
    };

  if(name=="ZS_OBSERVEPLAYER") {
    setPerceptionPreset(true);
    const bool seated = hasBodyState(self,BS_SIT);
    if(!seated)
      ai_standup(self);
    lookAtNpc(self,otherNpc());
    if(!seated)
      turnToOther();
    if(npc_wasinstate(self,int(findFunction("ZS_SLEEP").ptr)))
      say("$YOUDISTURBEDMYSLUMBER");
    const bool watchingPlayer = npc_isplayer(otherNpc());
    const bool sawExit = self->aivar[seenLeftRoom]==1;
    if(watchingPlayer && sawExit) {
      self->aivar[seenLeftRoom] = 0;
      if(npcRuleInt("PLAYER_LEFTROOMCOMMENT")==0) {
        say("$WHATDIDYOUDOINTHERE");
        setNpcRuleInt("PLAYER_LEFTROOMCOMMENT",1);
        }
      }
    self->aivar[turnInterval] = 1+hlp_random(2);
    result = 0;
    return true;
    }

  if(name=="ZS_OBSERVEPLAYER_LOOP") {
    const bool commentPending = npcRuleInt("PLAYER_SNEAKERCOMMENT")==0;
    const bool sneaking = hasBodyState(otherNpc(),BS_SNEAK);
    if(commentPending && sneaking) {
      setNpcRuleInt("PLAYER_SNEAKERCOMMENT",1);
      ai_pointatnpc(self,otherNpc());
      say("$WHATSTHISSUPPOSEDTOBE");
      ai_stoppointat(self);
      npc_sendpassiveperc(self,PERC_ASSESSWARN,self,otherNpc());
      }
    if(npc_getstatetime(self)>self->aivar[turnInterval]) {
      if(!hasBodyState(self,BS_SIT))
        turnToOther();
      self->aivar[turnInterval] = 1+hlp_random(2);
      npc_setstatetime(self,0);
      }
    const auto distance = npc_getdisttonpc(self,otherNpc());
    if(distance>npcRuleInt("PERC_DIST_INTERMEDIAT")) {
      npc_clearaiqueue(self);
      result = LOOP_END;
      } else {
      result = LOOP_CONTINUE;
      }
    return true;
    }

  if(name=="ZS_OBSERVEPLAYER_END") {
    stopLookAtNpc(self);
    result = 0;
    return true;
    }
  return false;
  }

int32_t GameScript::runExitIfRoomLeft() {
  const auto self = nativeNpc("SELF");
  const auto guild = wld_getplayerportalguild();
  setNpcRuleInt("B_EXITIFROOMLEFT.PORTALGUILD",guild);
  const bool bothered = isBotheredByPlayerRoomGuild(self);
  if(guild!=int32_t(GIL_PUBLIC) && bothered)
    return 0;

  npc_clearaiqueue(self);
  ai_standup(self);
  stopLookAtNpc(self);
  const bool wantsAttack = wantsToAttackRoomIntruder(self);
  sayToNpc(self,nativeNpc("OTHER"),
           wantsAttack ? "$YESGOOUTOFHERE" : "$WISEMOVE");
  ai_continueroutine(self);
  return 1;
  }

bool GameScript::runClearRoom(Npc& npc, std::string_view name, int& result) {
  if(!nativeRoomReactionsEnabled())
    return false;
  constexpr size_t routinePosition = 19; // AIV_TAPOSITION in the verified program
  constexpr int32_t notInPosition = 1;
  constexpr int32_t inPosition = 0;
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return storyActorSlot("OTHER"); };
  const auto otherNpc = [&] { return std::dynamic_pointer_cast<daedalus::INpc>(other()); };
  const auto gotoOther = [&] { ai_gotowp(self,npc_getnearestwp(otherNpc())); };
  const auto turnToOther = [&] { turnToNpc(self,otherNpc()); };
  const auto say = [&](std::string_view line) { sayToNpc(self,otherNpc(),line); };
  const auto wantsAttack = [&] { return wantsToAttackRoomIntruder(self); };

  if(name=="ZS_CLEARROOM") {
    setPerceptionPreset(false);
    npc_percenable(self,PERC_ASSESSENTERROOM,int(findFunction("B_EXITIFROOMLEFT").ptr));
    npc_percenable(self,PERC_MOVEMOB,int(findFunction("B_MOVEMOB").ptr));
    npc_percenable(self,PERC_ASSESSTALK,int(findFunction("B_CLEARROOMTALK").ptr));
    ai_standup(self);
    lookAtNpc(self,otherNpc());
    ai_setwalkmode(self,int(WalkBit::WM_Run));
    if(!npc_isinplayersroom(self))
      gotoOther();
    self->aivar[routinePosition] = notInPosition;
    result = 0;
    return true;
    }

  if(name=="ZS_CLEARROOM_LOOP") {
    if(self->aivar[routinePosition]==notInPosition) {
      turnToOther();
      if(wantsAttack()) {
        selectWeapon(self,otherNpc());
        say("$GETOUTOFHERE");
        } else if(npc_getattitude(otherNpc(),self)!=ATT_FRIENDLY) {
        say("$WHYAREYOUINHERE");
        }
      npc_setstatetime(self,0);
      self->aivar[routinePosition] = inPosition;
      }
    if(runExitIfRoomLeft()!=0) {
      result = LOOP_END;
      return true;
      }
    if(wantsAttack()) {
      if(npc_getstatetime(self)>5) {
        const auto reason = npcRuleInt("AR_CLEARROOM");
        startNpcAttack(self,otherNpc(),reason,0);
        result = LOOP_END;
        return true;
        }
      } else if(npc_getstatetime(self)>=2) {
      if(!npc_canseenpcfreelos(self,otherNpc())) {
        gotoOther();
        turnToOther();
        } else if(!npc_canseenpc(self,otherNpc())) {
        turnToOther();
        }
      npc_setstatetime(self,0);
      }
    result = LOOP_CONTINUE;
    return true;
    }

  if(name=="ZS_CLEARROOM_END") {
    stopLookAtNpc(self);
    result = 0;
    return true;
    }
  return false;
  }

bool GameScript::wantsToAttackRoomIntruder(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("C_WANTTOATTACKROOMINTRUDER.SLF") = self;
  const auto owner = nativeNpc("SELF");
  const auto crime = playerCrime(owner);
  const auto guild = owner ? uint32_t(owner->guild) : GIL_NONE;
  return crime!=npcRuleInt("CRIME_NONE") || guild==GIL_DJG || guild==GIL_SLD || guild==GIL_PAL || guild==GIL_MIL;
  }

