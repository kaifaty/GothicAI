#include "gamescript.h"

#include "game/npcactivityhost.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <stdexcept>

void GameScript::loadNativeRoutines() {
  if(!nativeRoutineProgram)
    return;

  static constexpr std::pair<std::string_view,int32_t PointGestureRolls::*> pointRolls[] = {
    {"ZS_STAND_GUARDING_LOOP.RANDOM",       &PointGestureRolls::guard},
    {"ZS_STAND_ARMSCROSSED_LOOP.RANDOM",    &PointGestureRolls::crossedArms},
    {"ZS_STAND_WP_LOOP.RANDOM",             &PointGestureRolls::waypoint},
    {"ZS_STAND_ARMSCROSSED_LOOP.EVENTRANDY",&PointGestureRolls::portal},
    {"B_EVENT_PORTAL_EARTHQUAKE.RANDY",     &PointGestureRolls::earthquake},
    };
  for(const auto& [name,field] : pointRolls)
    bindRuntimeVariable(name,pointGestureRolls.*field);

  if(!activityEvents || ActivityDefinitionRuntime::mode()==ActivityDefinitionRuntime::Mode::Off)
    return;

  static constexpr NativeRoutinePhase routines[] = {
    {"ZS_GOTOBED",            &GameScript::runMovementRoutine},
    {"ZS_GOTOBED_DEEP",       &GameScript::runMovementRoutine},
    {"ZS_SLEEP",              &GameScript::runMovementRoutine, 0, RoutineWake::Sleep},
    {"ZS_SLEEP_DEEP",         &GameScript::runMovementRoutine, 0, RoutineWake::Sleep},
    {"ZS_FLEETOWP",           &GameScript::runMovementRoutine, 6000},
    {"ZS_RUNTOWP",            &GameScript::runMovementRoutine, 6000},
    {"ZS_FOLLOW_PLAYER",      &GameScript::runMovementRoutine},
    {"ZS_GUIDE_PLAYER",       &GameScript::runMovementRoutine},
    {"ZS_PLAY_LUTE",          &GameScript::runItemRoutine},
    {"ZS_RAKE_FP",            &GameScript::runItemRoutine},
    {"ZS_SMOKE_JOINT",        &GameScript::runItemRoutine},
    {"ZS_SPIT_FIRE",          &GameScript::runItemRoutine},
    {"ZS_STAND_DRINKING",     &GameScript::runItemRoutine},
    {"ZS_STAND_EATING",       &GameScript::runItemRoutine},
    {"ZS_STAND_SWEEPING",     &GameScript::runItemRoutine},
    {"ZS_SWEEP_FP",           &GameScript::runItemRoutine},
    {"ZS_WASH_FP",            &GameScript::runItemRoutine},
    {"ZS_GUARD_HAMMER",       &GameScript::runItemRoutine},
    {"ZS_GUARD_PASSAGE",      &GameScript::runPointRoutine, 3000},
    {"ZS_PICK_FP",            &GameScript::runPointRoutine},
    {"ZS_PRACTICE_MAGIC",     &GameScript::runPointRoutine},
    {"ZS_PRACTICE_SWORD",     &GameScript::runPointRoutine},
    {"ZS_PRAY_INNOS_FP",      &GameScript::runPointRoutine},
    {"ZS_PRAY_SLEEPER",       &GameScript::runPointRoutine},
    {"ZS_PRAY_SLEEPER_FP",    &GameScript::runPointRoutine},
    {"ZS_STUDY_WP",           &GameScript::runPointRoutine},
    {"ZS_ANNOUNCE_HEROLD",    &GameScript::runSocialRoutine, 70000, RoutineWake::Herald},
    {"ZS_CIRCLE",             &GameScript::runSocialRoutine},
    {"ZS_CONCERT",            &GameScript::runSocialRoutine, 0, RoutineWake::Concert},
    {"ZS_DANCE",              &GameScript::runSocialRoutine},
    {"ZS_GHOST",              &GameScript::runSocialRoutine, 5000},
    {"ZS_GHOSTWUSEL",         &GameScript::runSocialRoutine, 3000},
    {"ZS_PREACH_VATRAS",      &GameScript::runSocialRoutine, 13000},
    {"ZS_SMALLTALK",          &GameScript::runSocialRoutine, 8000, RoutineWake::Smalltalk},
    {"ZS_STAND_DEMENTOR",     &GameScript::runSocialRoutine},
    {"ZS_STAND_RANGERMEETING",&GameScript::runSocialRoutine},
    {"ZS_OBSERVEPLAYER",      &GameScript::runObservePlayer},
    {"ZS_CLEARROOM",          &GameScript::runClearRoom},
    {"ZS_REACTTODAMAGE",       &GameScript::runHumanReaction},
    {"ZS_REACTTOWEAPON",       &GameScript::runHumanReaction},
    {"ZS_ATTACK",              &GameScript::runHumanAttack},
    {"ZS_FLEE",                &GameScript::runHumanFlee},
    {"ZS_WATCHFIGHT",          &GameScript::runWatchFight},
    {"ZS_COMMENTFAKEGUILD",    &GameScript::runFakeGuildComment},
    {"ZS_GETMEAT",             &GameScript::runHumanPlunder},
    {"ZS_RANSACKBODY",         &GameScript::runHumanPlunder},
    {"ZS_GREENTENTACLE",       &GameScript::runControlSpell},
    {"ZS_SHORTZAPPED",         &GameScript::runControlSpell},
    {"ZS_DEAD",               &GameScript::runDeadState},
    {"ZS_UNCONSCIOUS",        &GameScript::runUnconsciousState},
    {"ZS_HEALSELF",           &GameScript::runHealSelf},
    {"ZS_BANDIT",             &GameScript::runBanditCamp},
    {"ZS_GOLEMDOWN",          &GameScript::runDormantGolem},
    {"ZS_TALK",               &GameScript::runTalk},
    {"ZS_MAGICFLEE",          &GameScript::runFearOrSleepSpell},
    {"ZS_MAGICSLEEP",         &GameScript::runFearOrSleepSpell},
    {"ZS_MAGICFREEZE",        &GameScript::runFreezeOrWhirlwindSpell},
    {"ZS_WHIRLWIND",          &GameScript::runFreezeOrWhirlwindSpell},
    {"ZS_PAL_ZOMBIE",         &GameScript::runMonsterRoutine},
    {"ZS_INFLATE",            &GameScript::runSpellVictimState},
    {"ZS_SUCKENERGY",         &GameScript::runSpellVictimState},
    {"ZS_SWARM",              &GameScript::runSpellVictimState},
    {"B_RESTARTINFLATE",      &GameScript::runSpellVictimState},
    {"B_RESTARTSUCKENERGY",   &GameScript::runSpellVictimState},
    {"B_RESTARTSWARM",        &GameScript::runSpellVictimState},
    {monsterScheduler,       &GameScript::runMonsterScheduler},
    {"ZS_MM_ATTACK",         &GameScript::runMonsterAttack},
    {"ZS_MM_THREATENENEMY",   &GameScript::runMonsterThreat},
    {"ZS_MM_FLEE",            &GameScript::runMonsterFlee},
    {"ZS_MM_HUNT",            &GameScript::runMonsterHunt},
    {"ZS_MM_EATBODY",         &GameScript::runMonsterEatBody},
    {"ZS_MM_RTN_DRAGONREST",  &GameScript::runMonsterDragonRest},
    {"ZS_MM_RTN_FOLLOW_SHEEP", &GameScript::runMonsterSheepFollow},
    {"ZS_MM_RTN_FOLLOW_SHEEP_BALTHASAR", &GameScript::runMonsterSheepFollow},
    {"ZS_MM_RTN_SUMMONED",    &GameScript::runMonsterSummoned},
    {"ZS_MM_RTN_SLEEP",       &GameScript::runMonsterRoutine},
    {"ZS_MM_RTN_REST",        &GameScript::runMonsterRoutine},
    {"ZS_MM_RTN_ROAM",        &GameScript::runRoamingRoutine},
    {"ZS_MM_RTN_EATGROUND",   &GameScript::runMonsterRoutine},
    {"ZS_MM_RTN_WUSEL",       &GameScript::runRoamingRoutine},
    {"ZS_MM_RTN_ORCSIT",      &GameScript::runMonsterRoutine},
    {"ZS_MAGICSHRINK",        &GameScript::runShrinkState},
    {"ZS_MAGICSHRUNK",        &GameScript::runShrinkState},
    {"ZS_MAGICBURN",          &GameScript::runMagicHurtState},
    {"ZS_MAGICBURNSHORT",     &GameScript::runMagicHurtState},
    {"ZS_PYRO",               &GameScript::runMagicHurtState},
    {"ZS_ZAPPED",             &GameScript::runMagicHurtState},
    };
  for(const auto& routine : routines) {
    const MonsterRoutineWindow* window = nullptr;
    for(const auto& candidate : monsterRoutineWindows)
      if(routine.state==candidate.state) {
        window = &candidate;
        break;
        }
    for(const std::string_view suffix : {"", "_LOOP", "_END"}) {
      const auto function = findFunction(std::string(routine.state).append(suffix));
      if(!function.isValid())
        continue; // Some stock states have only Init or Init and Loop.
      auto phase = routine;
      phase.enters = suffix.empty();
      phase.monsterWindow = window;
      nativeRoutinePhases.emplace(uint32_t(function.ptr),phase);
      }
    }

  using Actor = std::shared_ptr<daedalus::INpc>;
  const auto bind = [this]<class R,class... P>(std::string_view name,const std::function<R(P...)>& callback) {
    nativeExternals.insert_or_assign(std::string(name),storygraph::makeNativeInternal(callback));
    };
  bind("B_MM_ASSESSENEMY",std::function<void()>{[this] { runMonsterAssessEnemy(); }});
  bind("B_GIVEINVITEMS",std::function<int32_t(Actor,Actor,int32_t,int32_t)>{
    [this](Actor giver,Actor taker,int32_t item,int32_t amount) { return giveInventoryItems(giver,taker,item,amount); }});
  bind("B_MM_WISPDETECT",std::function<int32_t()>{[this] { return detectWisp(); }});
  bind("B_WISPDETECTEDITEM",std::function<int32_t()>{[this] { return detectWispItem(); }});
  bind("B_GETWISPDETECTEDITEM",std::function<void()>{[this] { approachWispItem(); }});
  bind("B_ASSIGNDRAGONTALK",std::function<void(Actor)>{[this](const Actor& dragon) { assignDragonTalk(dragon); }});
  bind("C_WANTTOEAT",std::function<int32_t(Actor,Actor)>{
    [this](Actor monster,Actor body) { return int32_t(monsterWantsToEat(monster,body)); }});
  bind("C_NPCISMONSTERMAGE",std::function<int32_t(Actor)>{[this](Actor npc) { return int32_t(isMonsterMage(npc)); }});
  bind("PERCEPTION_SET_MONSTER_RTN",std::function<void()>{[this] {
    if(auto* npc = findNpc(nativeNpc("SELF")))
      enableMonsterRoutinePerceptions(*npc);
    }});
  bind("B_MAGICHURTNPC",std::function<void(Actor,Actor,int32_t)>{
    [this](Actor attacker,Actor target,int32_t damage) { magicHurtNpc(attacker,target,damage); }});
  bind("B_AWAKE_STONEGUARDIAN",std::function<void(Actor)>{[this](Actor actor) { awakenStoneGuardian(actor); }});
  bind("B_REMOVEGHOST",std::function<int32_t()>{[this] {
    removeFinishedGhosts();
    return 0; // The stock function declares an integer and returns without a value.
    }});
  }

bool GameScript::runMonsterScheduler(Npc& npc, std::string_view, int& result) {
  auto& aivar = npc.handle().aivar;
  aivar[size_t(npcRuleInt("AIV_MM_PRIORITY"))] = npcRuleInt("PRIO_EAT");
  removeRavensStoneGuardians(npc);

  // Overlapping windows keep the priority of the original scheduler. With no match it starts REST.
  std::string_view next = "ZS_MM_RTN_REST";
  for(const auto& window : monsterRoutineWindows) {
    if(monsterRoutineWindowActive(npc,window)) {
      next = window.state;
      break;
      }
    }
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  ai_startstate(self,int(findFunction(next).ptr),1,"");
  result = 0;
  return true;
  }

bool GameScript::monsterRoutineWindowActive(const Npc& npc, const MonsterRoutineWindow& window) {
  size_t startIdx = window.stockStart;
  size_t endIdx   = window.stockEnd;
  if(!patchedMonsterWindowLoopIds.empty()) {
    std::string loopName(window.state);
    loopName += "_LOOP";
    if(const ScriptFn lp = modRoutineRuntime.findPhaseFunction(loopName);
       lp.isValid() && patchedMonsterWindowLoopIds.contains(uint32_t(lp.ptr))) {
      if(const auto ov = modRoutineRuntime.monsterWindowAivars(lp)) {
        startIdx = size_t(ov->first);
        endIdx   = size_t(ov->second);
        }
      }
    }
  const auto& aivar = npc.handlePtr()->aivar;
  const auto start = aivar[startIdx];
  const auto end = aivar[endIdx];
  return start==-1 || wld_istime(start,0,end,0); // ONLYROUTINE
  }

void GameScript::enableMonsterRoutinePerceptions(Npc& npc) {
  npc.setPerceptionTime(1000);
  npc.setPerceptionEnable(PERC_ASSESSENEMY,findFunction("B_MM_ASSESSENEMY").ptr);
  npc.setPerceptionEnable(PERC_ASSESSBODY,findFunction("B_MM_ASSESSBODY").ptr);
  npc.setPerceptionEnable(PERC_ASSESSMAGIC,findFunction("B_ASSESSMAGIC").ptr);
  npc.setPerceptionEnable(PERC_ASSESSDAMAGE,findFunction("B_MM_ASSESSDAMAGE").ptr);
  const auto othersDamage = findFunction("B_MM_ASSESSOTHERSDAMAGE").ptr;
  npc.setPerceptionEnable(PERC_ASSESSOTHERSDAMAGE,othersDamage);
  npc.setPerceptionEnable(PERC_ASSESSMURDER,othersDamage);
  npc.setPerceptionEnable(PERC_ASSESSWARN,findFunction("B_MM_ASSESSWARN").ptr);
  }

void GameScript::beginMonsterRoutine(Npc& npc, bool desynchronize, WalkBit mode) {
  npc.aiPush(AiQueue::aiSetWalkMode(mode));
  if(desynchronize)
    desynchronizeNpc();
  const auto& waypoint = npc.handle().wp;
  if(NpcEngineCalls::nearestWaypoint(world(),npc)!=waypoint)
    NpcEngineCalls::gotoWaypoint(world(),npc,waypoint);
  }

bool GameScript::endMonsterRoutine(Npc& npc, MonsterRoutine routine) {
  if(monsterRoutineWindowActive(npc,monsterRoutineWindows[routine]))
    return false;
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  ai_startstate(self,int(findFunction(monsterScheduler).ptr),1,"");
  return true;
  }

void GameScript::removeRavensStoneGuardians(Npc& npc) {
  // The stock rule resolves the live guardian through the SELF alias.
  if(npc.handle().guild==GIL_Stoneguardian && deathProgress.ravenDead==1)
    invokeKillNpc(int32_t(runtimeState.id("SELF").value()));
  }

bool GameScript::invokeNativeRoutine(Npc& npc, uint32_t function, std::string_view name, NpcActivityProbe::Phase& probe) {
  if(!activityEvents || floorDefer.active())
    return false;
  const auto it = nativeRoutinePhases.find(function);
  if(it==nativeRoutinePhases.end() || !(this->*it->second.callback)(npc,name,probe.result))
    return false;
  const auto& phase = it->second;
  probe.fromRecord();
  ActivityEvents::countWakes(phase.state,phase.enters ? ActivityEvents::Entered : 0,true);
  return true;
  }

bool GameScript::invokeNativeRoutineReaction(Npc& npc, std::string_view name,
                                               NpcActivityProbe::Phase& phase) {
  if((name!="B_GOLEMRISE" && name!="B_ASSESSSLEEPTALK" && name!="B_EVENT_PORTAL_EARTHQUAKE") ||
     !nativeRoomReactionsEnabled())
    return false;
  phase.fromRecord();
  if(name=="B_GOLEMRISE")
    wakeDormantGolem(npc);
  else if(name=="B_ASSESSSLEEPTALK")
    assessSleepTalk(npc);
  else
    runPortalEarthquake(npc);
  return true;
  }

bool GameScript::invokeNativeStatusPerception(Npc& npc, std::string_view name,
                                              NpcActivityProbe::Phase& phase) {
  const bool stopDamage = name=="B_STOPMAGICBURN" || name=="B_STOPMAGICBURNSHORT" || name=="B_STOPPYRO" || name=="B_STOPZAPPED";
  const bool restartBurn = name=="B_RESTARTBURN" || name=="B_RESTARTBURNSHORT";
  if((name!="B_ASSESSMAGIC" && name!="B_STOPMAGICFLEE" && name!="B_STOPMAGICSLEEP" && name!="B_ASSESSMAGICSLEEPTALK" &&
      name!="B_PAL_ZOMBIE_RISE" && name!="B_RESTARTFREEZE" && name!="B_RESTARTWHIRLWIND" && !stopDamage && !restartBurn) ||
     !nativeRoomReactionsEnabled())
    return false;
  phase.fromRecord();
  if(name=="B_ASSESSMAGIC")
    assessMagic(npc);
  else if(name=="B_STOPMAGICFLEE")
    stopMagicFear(npc);
  else if(name=="B_STOPMAGICSLEEP")
    stopMagicSleep(npc);
  else if(name=="B_ASSESSMAGICSLEEPTALK") {
    sayMagicReaction(npc,"$YOUDISTURBEDMYSLUMBER",false);
    ai_startstate(std::static_pointer_cast<daedalus::INpc>(npc.handlePtr()),int(findFunction("ZS_OBSERVEPLAYER").ptr),1,"");
    }
  else if(name=="B_PAL_ZOMBIE_RISE") {
    raisePaladinZombie(npc);
    }
  else if(stopDamage) {
    stopInterruptedSpell(npc,true);
    }
  else if(restartBurn) {
    const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
    const auto spell = npc.lastHitSpellId();
    const auto id = [this](std::string_view symbol) { return npcRuleInt(symbol); };
    const bool shortBurn = name=="B_RESTARTBURNSHORT";
    const bool sameEffect = spell==id("SPL_CHARGEFIREBALL") || (shortBurn
      ? spell==id("SPL_FIRESTORM")
      : spell==id("SPL_FIREBOLT") || spell==id("SPL_INSTANTFIREBALL") || spell==id("SPL_FIRERAIN"));
    if(sameEffect) {
      npc.setStateTime(0);
      }
    else if(spell==id("SPL_ICECUBE") || spell==id("SPL_ICEWAVE")) {
      npc.clearAiQueue();
      clearPerceptions(self);
      ai_startstate(self,int(findFunction("ZS_MAGICFREEZE").ptr),0,"");
      }
    }
  else {
    constexpr int32_t iceCube=33, iceWave=39, whirlwind=71; // Spell IDs in the verified program.
    const auto spell = npc.lastHitSpellId();
    const bool matches = name=="B_RESTARTFREEZE" ? spell==iceCube || spell==iceWave : spell==whirlwind;
    if(matches)
      npc.setStateTime(0);
    }
  return true;
  }

bool GameScript::routineTimerDue(const Npc& npc, ScriptFn loop) const {
  if(!activityEvents || floorDefer.active() || !loop.isValid())
    return true;
  if(loop.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase || patchedActivityLoopIds.contains(uint32_t(loop.ptr))) {
    if(modRoutineRuntime.hasWakeOverride(loop))
      return modRoutineRuntime.routineTimerDue(npc, loop);
    }
  if(nativeRoutinePhases.empty())
    return true;
  const auto it = nativeRoutinePhases.find(uint32_t(loop.ptr));
  if(it==nativeRoutinePhases.end())
    return true;
  const auto& phase = it->second;
  switch(phase.wake) {
    case RoutineWake::Sleep:
      return !ActivityDefinitions::bodyStateContains(int32_t(npc.bodyState()),BS_LIE);
    case RoutineWake::Smalltalk:
      return npc.stateTime()>=phase.minStateTime || !npc.isOnFreePoint("SMALLTALK");
    case RoutineWake::Herald:
      return npc.stateTime()>=phase.minStateTime || npc.handlePtr()->aivar[19]==1;
    case RoutineWake::Concert:
      return npc.handlePtr()->aivar[19]==1;
    case RoutineWake::Timer:
      return npc.stateTime()>=phase.minStateTime;
    }
  return true;
  }

std::optional<gtime> GameScript::monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const {
  if(!activityEvents || floorDefer.active() || !loop.isValid())
    return {};
  const auto guild = npc.handlePtr()->guild;
  if(guild==GIL_Stoneguardian || guild==GIL_DRAGON)
    return {};
  if(loop.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase || patchedMonsterWindowLoopIds.contains(uint32_t(loop.ptr))) {
    if(modRoutineRuntime.hasMonsterWindowOverride(loop))
      return modRoutineRuntime.monsterRoutineWindowEnd(npc, loop, now);
    }
  if(nativeRoutinePhases.empty())
    return {};
  const auto it = nativeRoutinePhases.find(uint32_t(loop.ptr));
  if(it==nativeRoutinePhases.end())
    return {};
  const MonsterRoutineWindow* found = it->second.monsterWindow;
  if(found==nullptr)
    return {};
  const auto& aivar = npc.handlePtr()->aivar;
  const int32_t start = aivar[found->stockStart];
  const int32_t end   = aivar[found->stockEnd];
  if(start==-1)
    return gtime::endOfTime();
  if(start<0 || start>24 || end<0 || end>24)
    return {};
  const gtime cur   = gtime(0,now.hour(),now.minute());
  const gtime begin = gtime(start,0);
  const gtime stop  = gtime(end,0);
  const bool active = begin<=stop ? (begin<=cur && cur<stop) : (cur<stop || begin<=cur);
  if(!active)
    return {};
  if(cur<stop)
    return gtime(now.day(),end,0);
  return gtime(now.day()+1,end,0);
  }

void GameScript::runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) {
  if(npc.aiState.funcIni.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase) {
    auto randFn = [this](uint32_t max, const Npc* actor) {
      return rollRandom(max, actor, true);
      };
    modkit::RpgRoutineRuntime::GestureCallbacks cb;
    cb.onPortal = [this](Npc& actor, const ActivityDefinitions::PointActivity::PortalEvent& portal, int32_t roll) {
      pointGestureRolls.portal = roll;
      const auto guild = actor.handle().guild;
      if(roll == portal.triggerRoll && guild != portal.excludedGuild &&
         deathProgress.ravenDead == portal.ravenDead && currentStoryWorld == portal.world)
        actor.invokeRoutine(findFunction(portal.function));
      };
    modRoutineRuntime.runActivityGesture(npc, activity, randFn, cb);
    return;
    }
  const auto storeLoopRoll = [&](std::string_view variable, int32_t roll) {
    const auto loop = storyProgramName(uint32_t(npc.aiState.funcLoop.ptr));
    setNpcRuleInt(std::string(loop).append(variable),roll);
    };
  if(const auto* mob=activity.mob) {
    const auto& timer=*mob->timer;
    if(timer.rollRange>0) {
      const auto roll = int32_t(rollRandom(uint32_t(timer.rollRange),&npc,true));
      storeLoopRoll(timer.rollVariable,roll);
      for(const auto& gesture:timer.gestures)
        if(roll<=gesture.throughRoll)
          npc.pushActivityCommand(AiQueue::aiPlayAnimBs(gesture.animation,BodyState(mob->busyBodyState)));
      }
    npc.setStateTime(0);
    return;
    }
  const auto& point = *activity.point;
  const int32_t gestureRoll = (point.rollRange > 0)
                                ? int32_t(rollRandom(uint32_t(point.rollRange),&npc,true))
                                : 0;
  using Form = ActivityDefinitions::PointActivity::Form;
  switch(point.form) {
    case Form::Guard:       pointGestureRolls.guard = gestureRoll; break;
    case Form::ArmsCrossed: pointGestureRolls.crossedArms = gestureRoll; break;
    case Form::Waypoint:    pointGestureRolls.waypoint = gestureRoll; break;
    default: break;
    }
  bool resetTimer = point.timed();
  if(gestureRoll >= 0 && size_t(gestureRoll) < point.gestures.size()) {
    const auto& gesture = point.gestures[size_t(gestureRoll)];
    if(!gesture.animation.empty())
      npc.pushActivityCommand(AiQueue::aiPlayAnim(gesture.animation));
    resetTimer = gesture.resetTimer;
    }
  if(point.portal && point.portal->rollRange > 0) {
    const auto& portal = *point.portal;
    const auto roll = int32_t(rollRandom(uint32_t(portal.rollRange),&npc,true));
    pointGestureRolls.portal = roll;
    const auto guild = npc.handle().guild;
    if(roll==portal.triggerRoll && guild!=portal.excludedGuild && deathProgress.ravenDead==portal.ravenDead &&
       currentStoryWorld==portal.world)
      npc.invokeRoutine(findFunction(portal.function));
    }
  if(resetTimer)
    npc.setStateTime(0);
  }

bool GameScript::invokeActivity(Npc& npc, uint32_t function, NpcActivityProbe::Phase& probe) {
  const auto* phase = ActivityDefinitionRuntime::find(activityDefinitions,function);
  if(phase==nullptr || (!activityEvents && (phase->record.point || phase->record.mob->timer ||
                                             phase->record.mob->skipApproachWhenBusy)))
    return false;
  probe.fromRecord();
  probe.result = ActivityDefinitionRuntime::run(world(),npc,*phase,[this,&npc](std::string_view) {
    setPerceptionPreset(true,std::static_pointer_cast<daedalus::INpc>(npc.handlePtr()));
    },[this,&npc](int32_t item) { storeItem(npc.addItem(uint32_t(item),1)); });
  return true;
  }

const ActivityEvents::Record* GameScript::eventActivity(ScriptFn init) {
  // Only the accepted states (also under OPENGOTHIC_ACTIVITY_RECORDS=all, a measuring mode). A Loop that ends
  // the state is not an activity to hold: such a record keeps the polled Loop.
  if(!activityEvents || !init.isValid() || floorDefer.active())
    return nullptr;
  if(init.ptr >= modkit::RpgRoutineRuntime::ModStateIdBase)
    return modRoutineRuntime.eventActivity(init);
  const auto* phase = ActivityDefinitionRuntime::find(activityDefinitions,uint32_t(init.ptr));
  if(phase==nullptr || phase->phase!=ActivityDefinitions::Phase::Init)
    return nullptr;
  if(phase->record.mob && (phase->record.mob->loopResult!=LOOP_CONTINUE ||
     !ActivityDefinitionRuntime::accepted(phase->name)))
    return nullptr;
  return &phase->record;
  }

std::vector<std::string_view> GameScript::eventActivityNames() {
  std::vector<std::string_view> names;
  for(const auto& [id,phase]:activityDefinitions.phases)
    if(phase.phase==ActivityDefinitions::Phase::Init && eventActivity(ScriptFn(id)))
      names.push_back(phase.name);
  std::sort(names.begin(),names.end());
  return names;
  }

modkit::RpgRoutineRuntime::RunCallbacks GameScript::makeRoutineCallbacks(Npc& npc) {
  modkit::RpgRoutineRuntime::RunCallbacks cb;
  cb.otherActor        = findNpc(nativeNpc("OTHER"));
  cb.heroActor         = findNpc(nativeNpc("HERO"));
  cb.currentWorldIndex = currentStoryWorld;
  cb.perceptionHelper  = [this, &npc](std::string_view preset) {
    if(preset == "PERCEPTION_SET_MONSTER_RTN")
      enableMonsterRoutinePerceptions(npc);
    else if(preset == "PERCEPTION_SET_MINIMAL")
      setPerceptionPreset(false);
    else
      setPerceptionPreset(true);
    };
  cb.randFn = [this](uint32_t max, const Npc* actor) {
    return rollRandom(max, actor, true);
    };
  cb.getRuleInt = [this](std::string_view key) { return npcRuleInt(key); };
  cb.setRuleInt = [this](std::string_view key, int32_t val) { setNpcRuleInt(key, val); };
  cb.setRuleFloat = [this](std::string_view key, float val) {
    auto* slot = std::get_if<ScriptVars::Array<float>>(runtimeState.find(key));
    if(slot == nullptr)
      throw std::runtime_error("missing saved routine float " + std::string(key));
    slot->values.front() = val;
    };
  cb.findItemId = [this](std::string_view sym) -> std::optional<size_t> {
    if(const auto id = findItemInstance(sym))
      return size_t(*id);
    return std::nullopt;
    };
  cb.storeItem = [this](Item* it) { storeItem(it); };
  cb.saySvm = [this](Npc& speaker, Npc* listener, std::string_view line) {
    const auto spk = std::static_pointer_cast<daedalus::INpc>(speaker.handlePtr());
    const auto lst = listener != nullptr ? std::static_pointer_cast<daedalus::INpc>(listener->handlePtr())
                                         : nativeNpc("OTHER");
    sayToNpc(spk, lst, line);
    };
  cb.enablePerc = [this](Npc& target, PercType p, std::string_view callback) {
    target.setPerceptionEnable(p, findFunction(callback).ptr);
    };
  cb.applyOverlay = [this](Npc& target, std::string_view mds) {
    mdl_applyoverlaymds(std::static_pointer_cast<daedalus::INpc>(target.handlePtr()), mds);
    };
  cb.resetRoutineNpc = [this](Npc& target) {
    resetRoutineNpc(std::static_pointer_cast<daedalus::INpc>(target.handlePtr()));
    };
  cb.portalEarthquake = [this](Npc& target) { runPortalEarthquake(target); };
  cb.diegoRouteBoundary = [this](int32_t tol) { return diegoRouteBoundary(tol); };
  cb.guidePlayerAssessment = [this]() { runGuidePlayerAssessment(); };
  cb.insertItem = [this](int32_t itemId, std::string_view pt) { wld_insertitem(itemId, pt); };
  cb.enableMonsterPerceptions = [this](Npc& target) { enableMonsterRoutinePerceptions(target); };
  cb.beginMonsterRoutine = [this](Npc& target, bool desync, WalkBit mode) { beginMonsterRoutine(target, desync, mode); };
  cb.endMonsterRoutine = [this](Npc& target, std::string_view st) {
    return endMonsterRoutine(target, st == "ZS_MM_RTN_WUSEL" ? MonsterWusel : MonsterRoam);
    };
  cb.isInPlayersRoom = [this](Npc& target) {
    return npc_isinplayersroom(std::static_pointer_cast<daedalus::INpc>(target.handlePtr()));
    };
  cb.isNamedActor = [this](const Npc& target, std::string_view slotName) {
    const auto selfRef = std::static_pointer_cast<daedalus::INpc>(const_cast<Npc&>(target).handlePtr());
    return hlp_getinstanceid(storyActorSlot(slotName)) == hlp_getinstanceid(selfRef);
    };
  return cb;
  }

bool GameScript::runRoamingRoutine(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgRoutineRuntime::runRoamBehavior(world(), npc, name, result, makeRoutineCallbacks(npc));
  }

bool GameScript::runPointRoutine(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgRoutineRuntime::runPointBehavior(world(), npc, name, result, makeRoutineCallbacks(npc));
  }

bool GameScript::runBanditCamp(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgRoutineRuntime::runPointBehavior(world(), npc, name, result, makeRoutineCallbacks(npc));
  }

void GameScript::runPortalEarthquake(Npc& npc) {
  const auto hero = storyActorSlot("HERO");
  wld_playeffect("FX_EarthQuake", hero, hero, 0, 0, 0, 0);
  const auto roll = rollRandom(4, &npc, true);
  pointGestureRolls.earthquake = int32_t(roll);
  static constexpr std::string_view cues[4][2] = {
    {"Ravens_Earthquake4", {}},
    {"Ravens_Earthquake4", "Ravens_Earthquake2"},
    {"Ravens_Earthquake3", "Ravens_Earthquake1"},
    {"Ravens_Earthquake3", {}},
    };
  for(const auto cue : cues[roll]) {
    if(!cue.empty())
      snd_play(cue);
    }
  }

modkit::RpgCombatFsmRuntime::Callbacks GameScript::makeCombatCallbacks(Npc& npc) {
  modkit::RpgCombatFsmRuntime::Callbacks cb;
  cb.rules       = &activeRules();
  cb.guilds      = &rpgGuildTable;
  cb.otherActor  = findNpc(nativeNpc("OTHER"));
  cb.victimActor = findNpc(nativeNpc("VICTIM"));
  cb.heroActor   = findNpc(nativeNpc("HERO"));
  cb.randFn      = [this](uint32_t max, const Npc* actor) { return rollRandom(max, actor, true); };
  cb.getRuleInt  = [this](std::string_view key) { return npcRuleInt(key); };
  cb.setRuleInt  = [this](std::string_view key, int32_t val) { setNpcRuleInt(key, val); };
  cb.findItemId  = [this](std::string_view sym) -> std::optional<size_t> {
    if(const auto id = findItemInstance(sym))
      return size_t(*id);
    return std::nullopt;
    };
  cb.enablePerc = [this](Npc& target, PercType p, std::string_view callback) {
    if(callback == "B_RESTARTGREENTENTACLE" && restartTentacleCallback.isValid()) {
      target.setPerceptionEnable(p, restartTentacleCallback.ptr);
      return;
      }
    if(callback == "B_STOPSHORTZAPPED" && stopShortZapCallback.isValid()) {
      target.setPerceptionEnable(p, stopShortZapCallback.ptr);
      return;
      }
    target.setPerceptionEnable(p, findFunction(callback).ptr);
    };
  cb.saySvm = [this](Npc& speaker, Npc* listener, std::string_view line, bool overlay) {
    const auto spk = std::static_pointer_cast<daedalus::INpc>(speaker.handlePtr());
    const auto lst = listener != nullptr ? std::static_pointer_cast<daedalus::INpc>(listener->handlePtr())
                                         : nativeNpc("OTHER");
    sayToNpc(spk, lst, line, overlay);
    };
  cb.applyOverlay = [this](Npc& target, std::string_view mds) {
    mdl_applyoverlaymds(std::static_pointer_cast<daedalus::INpc>(target.handlePtr()), mds);
    };
  cb.removeOverlay = [this](Npc& target, std::string_view mds) {
    mdl_removeoverlaymds(std::static_pointer_cast<daedalus::INpc>(target.handlePtr()), mds);
    };
  cb.magicHurt = [this](Npc& victim, Npc* attacker, int32_t damage) {
    const auto vicRef = std::static_pointer_cast<daedalus::INpc>(victim.handlePtr());
    const auto atkRef = attacker != nullptr ? std::static_pointer_cast<daedalus::INpc>(attacker->handlePtr())
                                            : nativeNpc("OTHER");
    magicHurtNpc(atkRef, vicRef, damage);
    };
  cb.onDamageReaction = [this](Npc&) { runDamageReaction(); };
  cb.validateTarget = [this](Npc& target) {
    validateCombatTarget(std::static_pointer_cast<daedalus::INpc>(target.handlePtr()));
    };
  cb.isDownInScript = [this](const Npc* target) {
    if(target == nullptr)
      return true;
    return isNpcDownInScript(std::static_pointer_cast<daedalus::INpc>(const_cast<Npc*>(target)->handlePtr()));
    };
  cb.isToughGuy = [this](const Npc& target) {
    return isToughGuy(std::static_pointer_cast<daedalus::INpc>(const_cast<Npc&>(target).handlePtr()));
    };
  cb.setPerceptionPreset = [this](Npc&, bool normal) { setPerceptionPreset(normal); };
  cb.playEffect = [this](std::string_view fx, Npc& src, Npc* dst) {
    const auto srcRef = std::static_pointer_cast<daedalus::INpc>(src.handlePtr());
    const auto dstRef = dst != nullptr ? std::static_pointer_cast<daedalus::INpc>(dst->handlePtr())
                                       : storyActorSlot("HERO");
    wld_playeffect(fx, srcRef, dstRef, 0, 0, 0, 0);
    };
  cb.logActorSlot = [this](Npc& target, std::string_view slot) {
    const auto selfRef = std::static_pointer_cast<daedalus::INpc>(target.handlePtr());
    if(slot == "B_STOPLOOKAT") {
      storyActorSlot("B_STOPLOOKAT.SLF")    = selfRef;
      storyActorSlot("B_STOPLOOKAT.TARGET") = npc_getlookattarget(selfRef);
      } else {
      storyActorSlot(slot) = selfRef;
      }
    };
  (void)npc;
  return cb;
  }

bool GameScript::runMovementRoutine(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgRoutineRuntime::runMovementBehavior(world(), npc, name, result, makeRoutineCallbacks(npc));
  }

void GameScript::assessSleepTalk(Npc& npc) {
  modkit::RpgCombatFsmRuntime::assessSleepTalk(world(), npc, makeCombatCallbacks(npc));
  }

bool GameScript::runFearOrSleepSpell(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgCombatFsmRuntime::runFearOrSleepSpell(world(), npc, name, result, makeCombatCallbacks(npc));
  }

void GameScript::stopMagicFear(Npc& npc) {
  modkit::RpgCombatFsmRuntime::stopMagicFear(world(), npc, makeCombatCallbacks(npc));
  }

void GameScript::stopMagicSleep(Npc& npc) {
  modkit::RpgCombatFsmRuntime::stopMagicSleep(npc, makeCombatCallbacks(npc));
  }

void GameScript::sayMagicReaction(Npc& npc, std::string_view line, bool overlay) {
  const auto self  = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = nativeNpc("OTHER");
  sayToNpc(self, other, line, overlay);
  }

bool GameScript::runFreezeOrWhirlwindSpell(Npc& npc, std::string_view name, int& result) {
  return modkit::RpgCombatFsmRuntime::runFreezeOrWhirlwindSpell(world(), npc, name, result, makeCombatCallbacks(npc));
  }

void GameScript::stopInterruptedSpell(Npc& npc, bool resumeRoutine) {
  modkit::RpgCombatFsmRuntime::stopInterruptedSpell(world(), npc, resumeRoutine, makeCombatCallbacks(npc));
  }

void GameScript::runFollowerPlayerAssessment() {
  const auto self = nativeNpc("SELF");
  if(self == nullptr)
    return;
  const auto hero = nativeNpc("HERO");
  constexpr size_t positionStage = 19, followDistance = 80;
  auto& stage = self->aivar[positionStage];
  const auto stand = [&] {
    npc_clearaiqueue(self);
    ai_standup(self);
    stage = 1;
    };
  if(stage == 0 && npc_getdisttonpc(self, hero) < self->aivar[followDistance]) {
    stand();
    return;
    }
  if(hlp_getinstanceid(self) == hlp_getinstanceid(storyActorSlot("DIEGOOW"))) {
    const auto boundary = diegoRouteBoundary(0);
    if(stage == 0 && boundary != 0) {
      stand();
      if(npc_getdisttonpc(self, hero) > npcRuleInt("PERC_DIST_DIALOG")) {
        const auto other = nativeNpc("OTHER");
        sayToNpc(self, other, "$SC_HEYWAITASECOND");
        }
      return;
      }
    }
  runPlayerAssessment();
  }

void GameScript::runGuidePlayerAssessment() {
  const auto self = nativeNpc("SELF");
  if(self == nullptr)
    return;
  const auto hero = nativeNpc("HERO");
  const auto distance = npc_getdisttonpc(self, hero);
  if(distance <= 800) {
    runPlayerAssessment();
    return;
    }
  if(npc_getdisttowp(self, self->wp) < npc_getdisttowp(hero, self->wp)) {
    npc_clearaiqueue(self);
    ai_standup(self);
    turnToNpc(self, hero);
    }
  constexpr size_t enemyOverride = 61;
  if(npc_getattitude(self, hero) == ATT_HOSTILE && self->aivar[enemyOverride] == 1 && distance > 1200)
    self->aivar[enemyOverride] = 0;
  }

void GameScript::runCompanionFightSound(bool follower) {
  using Actor = std::shared_ptr<daedalus::INpc>;
  const auto source = nativeNpc("OTHER");
  const auto victim = nativeNpc("VICTIM");
  constexpr size_t partyMember = 15;
  const auto inParty = [](const Actor& actor) { return actor != nullptr && actor->aivar[partyMember] == 1; };
  if(npc_isplayer(victim) || npc_isplayer(source) || (follower && (inParty(victim) || inParty(source))))
    runFightSoundReaction();
  }

int32_t GameScript::diegoRouteBoundary(int32_t tolerance) {
  setNpcRuleInt("C_DIEGOTOOFAR.TOLERANCE", tolerance);
  const auto hero = nativeNpc("HERO");
  const auto near = [&](std::string_view point, int32_t radius) {
    return npc_getdisttowp(hero, point) < int64_t(radius) + tolerance;
    };
  struct Boundary {
    std::string_view point;
    int32_t radius;
    int32_t region;
    };
  static constexpr Boundary north[] = {
    {"SPAWN_OW_SHADOWBEAST_10_01", 4000, 1},
    {"OW_ICEREGION_ENTRANCE_01",   3000, 2},
    {"OW_PATH_046",                1800, 4},
    {"CASTLE_5",                   1500, 3},
    {"MT13",                       5500, 5},
    {"MT16",                       6500, 5},
    };
  for(const auto& boundary : north)
    if(near(boundary.point, boundary.radius))
      return boundary.region;

  const auto self = nativeNpc("SELF");
  if((npc_getheighttonpc(self, hero) > 1000 && npc_getdisttowp(hero, "DT_E3_03") < 1000) ||
     wld_getplayerportalguild() == int32_t(GIL_DMT) || near("DT_MAINGATE", 500))
    return 6;

  static constexpr Boundary minesAndCastle[] = {
    {"OW_NEWMINE_03_B",             2500, 7},
    {"OW_NEWMINE_03",               2500, 7},
    {"OW_MINE3_OUT",                1200, 8},
    {"OW_PATH_266",                 3000, 9},
    {"OC_CENTER_05",               12000, 10},
    {"OC_CENTER_02",               12000, 10},
    {"PATH_OC_PSI_01",              5000, 11},
    {"OC_ORCBARRIER_08",            5000, 11},
    {"OW_PATH_BLOODFLY01_SPAWN01",  5000, 12},
    };
  for(const auto& boundary : minesAndCastle)
    if(near(boundary.point, boundary.radius))
      return boundary.region;
  return 0;
  }
