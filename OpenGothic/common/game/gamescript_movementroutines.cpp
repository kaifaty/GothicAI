#include "gamescript.h"

#include "game/npcactivityhost.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <bit>

namespace {
constexpr std::string_view bed = "BEDHIGH";

bool inBodyState(const Npc& npc, BodyState state) {
  return ActivityDefinitions::bodyStateContains(int32_t(npc.bodyState()),int32_t(state));
}
}

bool GameScript::runMovementRoutine(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgRoutineRuntime::runMovementBehavior(world(), npc, name, result, makeRoutineCallbacks(npc));
  }

void GameScript::assessSleepTalk(Npc& npc) {
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  if(npcBodyStateContains(self,BS_LIE))
    npc.aiPush(AiQueue::aiUseMob(bed,-1));
  ai_startstate(self,int(findFunction("ZS_OBSERVEPLAYER").ptr),0,"");
  }

bool GameScript::runFearOrSleepSpell(Npc& npc, std::string_view name, int& result) {
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  result = LOOP_CONTINUE;
  if(name=="ZS_MAGICFLEE" || name=="ZS_MAGICSLEEP") {
    const bool fear = name=="ZS_MAGICFLEE";
    npc.setPerceptionEnable(PERC_ASSESSDAMAGE,findFunction(fear ? "B_STOPMAGICFLEE" : "B_STOPMAGICSLEEP").ptr);
    npc.setPerceptionEnable(PERC_ASSESSMAGIC,findFunction("B_ASSESSMAGIC").ptr);
    if(!fear)
      npc.setPerceptionEnable(PERC_ASSESSTALK,findFunction("B_ASSESSMAGICSLEEPTALK").ptr);

    npc.handle().aivar[12] = 0; // AIV_GUARDPOINT = GP_NONE
    npc_setrefusetalk(self,0);
    const auto hero = nativeNpc("HERO");
    npc_settempattitude(self,npc_getpermattitude(self,hero));
    storyActorSlot("B_STOPLOOKAT.SLF") = self;
    const auto lookTarget = npc_getlookattarget(self);
    storyActorSlot("B_STOPLOOKAT.TARGET") = lookTarget;
    if(hlp_isvalidnpc(lookTarget))
      ai_stoplookat(self);
    ai_stoppointat(self);
    if(npc_hasbodyflag(self,int32_t(BS_FLAG_INTERRUPTABLE)))
      ai_standupquick(self);
    else
      ai_standup(self);

    if(!fear) {
      npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_VICTIM_SLE",BS_LIE));
      }
    else if(npc.handle().guild<int32_t(GIL_SEPERATOR_HUM)) {
      static constexpr std::string_view gestures[] = {
        "T_STAND_2_FEAR_VICTIM1", "T_STAND_2_FEAR_VICTIM2", "T_STAND_2_FEAR_VICTIM3",
        };
      const auto roll = rollRandom(3,&npc,true);
      setNpcRuleInt("ZS_MAGICFLEE.RANDY",int32_t(roll));
      npc.aiPush(AiQueue::aiPlayAnimBs(gestures[roll],BS_STAND));
      }
    }
  else if(name=="ZS_MAGICFLEE_LOOP" && npc_getstatetime(self)>5) {
    npc.clearAiQueue();
    stopMagicFear(npc);
    }
  else if(name=="ZS_MAGICSLEEP_LOOP" && npc_getstatetime(self)>30) {
    npc.clearAiQueue();
    stopMagicSleep(npc);
    result = LOOP_END;
    }
  return true;
  }

void GameScript::stopMagicFear(Npc& npc) {
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  npc.setPerceptionDisable(PERC_ASSESSDAMAGE);
  const auto other = nativeNpc("OTHER");
  npc_settarget(self,other);
  ai_startstate(self,int(findFunction("ZS_FLEE").ptr),0,"");
  }

void GameScript::stopMagicSleep(Npc& npc) {
  npc.setPerceptionDisable(PERC_ASSESSDAMAGE);
  sayMagicReaction(npc,"$WHATWASSTHAT",true);
  npc.aiPush(AiQueue::aiPlayAnim("T_VICTIM_SLE_2_STAND"));
  }

void GameScript::sayMagicReaction(Npc& npc, std::string_view line, bool overlay) {
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = nativeNpc("OTHER");
  sayToNpc(self,other,line,overlay);
  }

bool GameScript::runFreezeOrWhirlwindSpell(Npc& npc, std::string_view name, int& result) {
  const bool freeze = name.starts_with("ZS_MAGICFREEZE");
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  constexpr size_t freezeSecond=53, whirlwindSecond=76; // AIV_FREEZESTATETIME and AIV_WHIRLWINDSTATETIME
  auto& lastSecond = npc.handle().aivar[freeze ? freezeSecond : whirlwindSecond];
  result = LOOP_CONTINUE;
  if(name=="ZS_MAGICFREEZE" || name=="ZS_WHIRLWIND") {
    npc.setPerceptionEnable(PERC_ASSESSMAGIC,findFunction(freeze ? "B_RESTARTFREEZE" : "B_RESTARTWHIRLWIND").ptr);
    npc.stopAnim(freeze ? "S_FIRE_VICTIM" : "S_WHIRLWIND_VICTIM");
    if(!freeze) {
      npc.clearAiQueue();
      npc.aiPush(AiQueue::aiStandup());
      }
    setNpcRuleInt("C_BODYSTATECONTAINS.BODYSTATE",int32_t(BS_UNCONSCIOUS));
    storyActorSlot("C_BODYSTATECONTAINS.SLF") = self;
    if(!inBodyState(npc,BS_UNCONSCIOUS)) {
      const auto pose = freeze ? "T_STAND_2_FREEZE_VICTIM" : "T_STAND_2_WHIRLWIND_VICTIM";
      npc.aiPush(AiQueue::aiPlayAnimBs(pose,BS_UNCONSCIOUS));
      }
    lastSecond = 0;
    }
  else if(name.ends_with("_LOOP")) {
    const auto seconds = npc_getstatetime(self);
    if(seconds>(freeze ? 19 : 10)) {
      stopInterruptedSpell(npc);
      result = LOOP_END;
      return true;
      }
    if(seconds==lastSecond)
      return true;
    lastSecond = seconds;

    int32_t damage = 0;
    if(freeze) {
      // The stock guard compares HP to HP minus the positive base damage.
      constexpr int32_t freezeDamage=2, fireDragon=38, fireLizard=12, iceDragon=39;
      const auto species = npc.handle().aivar[43]; // AIV_MM_REAL_ID
      const auto guild = npc.handle().guild;
      if(species==fireDragon || species==fireLizard || guild==GIL_FIREGOLEM)
        damage = freezeDamage*2;
      else if(species==iceDragon || guild==GIL_ICEGOLEM)
        damage = freezeDamage/2;
      else
        damage = freezeDamage;
      }
    else if(const auto hp = npc.attribute(ATR_HITPOINTS); hp<=0) {
      damage = hp-1;
      }
    // Whirlwind still invokes the damage helper when its damage is zero.
    magicHurtNpc(nativeNpc("OTHER"),self,damage);
    }
  return true;
  }

void GameScript::stopInterruptedSpell(Npc& npc, bool resumeRoutine) {
  npc.setPerceptionEnable(PERC_ASSESSMAGIC,findFunction("B_ASSESSMAGIC").ptr);
  npc.clearAiQueue();
  npc.aiPush(AiQueue::aiStandup());
  if(npc.handle().guild<int32_t(GIL_SEPERATOR_HUM))
    runDamageReaction();
  else
    npc_settempattitude(std::static_pointer_cast<daedalus::INpc>(npc.handlePtr()),int32_t(ATT_HOSTILE));
  if(resumeRoutine)
    ai_continueroutine(nativeNpc("SELF"));
  }

void GameScript::runFollowerPlayerAssessment() {
  const auto self = nativeNpc("SELF");
  if(self==nullptr)
    return;
  const auto hero = nativeNpc("HERO");
  constexpr size_t positionStage = 19, followDistance = 80;
  auto& stage = self->aivar[positionStage];
  const auto stand = [&] {
    npc_clearaiqueue(self);
    ai_standup(self);
    stage = 1;
    };
  if(stage==0 && npc_getdisttonpc(self,hero)<self->aivar[followDistance]) {
    stand();
    return;
    }
  if(hlp_getinstanceid(self)==hlp_getinstanceid(storyActorSlot("DIEGOOW"))) {
    const auto boundary = diegoRouteBoundary(0);
    if(stage==0 && boundary!=0) {
      stand();
      if(npc_getdisttonpc(self,hero)>npcRuleInt("PERC_DIST_DIALOG")) {
        const auto other = nativeNpc("OTHER");
        sayToNpc(self,other,"$SC_HEYWAITASECOND");
        }
      return;
      }
    }
  runPlayerAssessment();
  }

void GameScript::runGuidePlayerAssessment() {
  const auto self = nativeNpc("SELF");
  if(self==nullptr)
    return;
  const auto hero = nativeNpc("HERO");
  const auto distance = npc_getdisttonpc(self,hero);
  if(distance<=800) {
    runPlayerAssessment();
    return;
    }
  if(npc_getdisttowp(self,self->wp)<npc_getdisttowp(hero,self->wp)) {
    npc_clearaiqueue(self);
    ai_standup(self);
    turnToNpc(self,hero);
    }
  constexpr size_t enemyOverride = 61;
  if(npc_getattitude(self,hero)==ATT_HOSTILE && self->aivar[enemyOverride]==1 && distance>1200)
    self->aivar[enemyOverride] = 0;
  }

void GameScript::runCompanionFightSound(bool follower) {
  using Actor = std::shared_ptr<daedalus::INpc>;
  const auto source = nativeNpc("OTHER");
  const auto victim = nativeNpc("VICTIM");
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  const auto inParty = [](const Actor& actor) { return actor!=nullptr && actor->aivar[partyMember]==1; };
  if(npc_isplayer(victim) || npc_isplayer(source) || (follower && (inParty(victim) || inParty(source))))
    runFightSoundReaction();
  }

int32_t GameScript::diegoRouteBoundary(int32_t tolerance) {
  setNpcRuleInt("C_DIEGOTOOFAR.TOLERANCE",tolerance);
  const auto hero = nativeNpc("HERO");
  const auto near = [&](std::string_view point, int32_t radius) {
    return npc_getdisttowp(hero,point)<int64_t(radius)+tolerance;
    };
  struct Boundary {
    std::string_view point;
    int32_t radius;
    int32_t region;
    };
  static constexpr Boundary north[] = {
    {"SPAWN_OW_SHADOWBEAST_10_01",4000,1}, // Angar
    {"OW_ICEREGION_ENTRANCE_01",  3000,2},
    {"OW_PATH_046",              1800,4}, // Swamp
    {"CASTLE_5",                 1500,3}, // Fire dragon
    {"MT13",                     5500,5}, // Lake
    {"MT16",                     6500,5},
    };
  for(const auto& boundary : north)
    if(near(boundary.point,boundary.radius))
      return boundary.region;

  const auto self = nativeNpc("SELF");
  if((npc_getheighttonpc(self,hero)>1000 && npc_getdisttowp(hero,"DT_E3_03")<1000) ||
     wld_getplayerportalguild()==int32_t(GIL_DMT) || near("DT_MAINGATE",500))
    return 6;

  static constexpr Boundary minesAndCastle[] = {
    {"OW_NEWMINE_03_B",           2500,7},
    {"OW_NEWMINE_03",             2500,7},
    {"OW_MINE3_OUT",              1200,8},
    {"OW_PATH_266",               3000,9},
    {"OC_CENTER_05",             12000,10},
    {"OC_CENTER_02",             12000,10},
    {"PATH_OC_PSI_01",            5000,11},
    {"OC_ORCBARRIER_08",          5000,11},
    {"OW_PATH_BLOODFLY01_SPAWN01", 5000,12},
    };
  for(const auto& boundary : minesAndCastle)
    if(near(boundary.point,boundary.radius))
      return boundary.region;
  return 0;
  }
