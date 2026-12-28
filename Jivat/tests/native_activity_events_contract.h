// Native contract for the D4.2a / E1 activity-by-events gaps (#1591):
// 1. All seven D4.2a MOB activities receive real quiet-sound perceptions through world ticks and return.
// 2. Approach walks (far from point and waterpipe 500/501 cm) are checked via AiQueue contents, not observer events.
// 3. availableMob lookup counts stay zero during quiet Hold and Wait ticks (catches per-tick polling regressions).
// 4. Waterpipe Hold after a real v57 save/load (before useState, not busy) queues no AI_UseMob and calls no availableMob.
// 5. After a real v57 save/load, an NPC attached to a foreign-scheme object does NOT enter Hold and runs seekActivityPlace.
// 6. A saved route + queued walk surviving past WatchdogMs keeps ActivityEvents::stats().watchdog unchanged.

struct NativeMobActivitySpec {
  const char* state;
  const char* scheme;
  int32_t     approachDistance;
  const char* fixedActor;
  };

constexpr NativeMobActivitySpec nativeMobActivities[] = {
  {"ZS_SMITH_ANVIL",    "BSANVIL", 0,   "VLK_412_HARAD"},
  {"ZS_SMITH_COOL",     "BSCOOL",  0,   nullptr},
  {"ZS_SMITH_FIRE",     "BSFIRE",  0,   nullptr},
  {"ZS_SMITH_SHARP",    "BSSHARP", 0,   nullptr},
  {"ZS_READ_BOOKSTAND", "BOOK",    0,   nullptr},
  {"ZS_STOMP_HERB",     "HERB",    0,   nullptr},
  {"ZS_SMOKE_WATERPIPE","SMOKE",   500, nullptr},
  };

struct NativeMobActor {
  const NativeMobActivitySpec* spec = nullptr;
  ScriptFn                     init;
  Npc*                         npc = nullptr;
  std::string                  actorName;
  const WayPoint*              point = nullptr;
  std::string                  pointName;
  };

const WayPoint* activityAwayFrom(const WayPoint& point, float cm) {
  std::vector<const WayPoint*> queue = {&point};
  std::set<const WayPoint*>    seen  = {&point};
  for(size_t i=0; i<queue.size() && i<256; ++i) {
    if(queue[i]->qDistTo(point.position())>cm*cm)
      return queue[i];
    for(const auto& c : queue[i]->connections())
      if(c.point!=nullptr && seen.insert(c.point).second)
        queue.push_back(c.point);
    }
  throw std::runtime_error("activity events: no waypoint "+std::to_string(int(cm))+" cm from "+point.name);
  }

const WayPoint* activityNearMob(World& world, const WayPoint& origin, std::string_view scheme,
                                Npc& probe, Interactive& mob, const WayPoint* skip = nullptr) {
  std::vector<const WayPoint*> queue = {&origin};
  std::set<const WayPoint*>    seen  = {&origin};
  for(size_t i=0; i<queue.size() && i<256; ++i) {
    probe.setPosition(queue[i]->position());
    const float d = std::sqrt(probe.qDistTo(mob));
    if(queue[i]!=&origin && queue[i]!=skip && d>300.f && d<900.f && world.availableMob(probe,scheme)==&mob)
      return queue[i];
    for(const auto& c : queue[i]->connections())
      if(c.point!=nullptr && seen.insert(c.point).second)
        queue.push_back(c.point);
    }
  throw std::runtime_error("activity events: no waypoint 3-9 m from "+std::string(scheme));
  }

size_t queuedGoToCount(Npc& npc, std::string_view pointName) {
  auto queue = NpcDefinitionContract::queue(npc);
  size_t count = 0;
  while(queue.size()>0) {
    const auto action = queue.pop();
    if(action.act==AI_GoToPoint && action.point!=nullptr && action.point->name==pointName)
      ++count;
    }
  return count;
  }

bool activityStatsQuiet(const ActivityEvents::StateStats& before, const ActivityEvents::StateStats& after) {
  if(before.steps!=after.steps)
    return false;
  for(size_t i=0; i<ActivityEvents::WakeCount; ++i)
    if(before.wakes[i]!=after.wakes[i])
      return false;
  return true;
  }

void activityDrainQueue(Npc& npc) {
  for(int i=0; i<16 && NpcDefinitionContract::queue(npc).size()>0; ++i)
    NpcDefinitionContract::nextAiAction(npc);
  require(NpcDefinitionContract::queue(npc).size()==0,"activity events: Init queue must drain cleanly");
  }

void nativeActivityEventsContract(Gothic& gothic, const std::filesystem::path& caseDir) {
  using Contract = NpcDefinitionContract;
  using ActivityEvents::Stage;

  auto& world   = *gothic.world();
  auto& script  = world.script();
  auto& session = *gothic.gameSession();
  const auto savedTime = world.time();

  constexpr std::string_view portal = "S:FARM01_NW_CITY_BODENDIELEN_01";
  const auto* post = world.findWayPoint("NW_FARM1_INHOUSE_02");
  require(post!=nullptr,"activity events: Lobart's house needs NW_FARM1_INHOUSE_02");
  const std::string roomPost = post->name;
  const Tempest::Vec3 roomAt = post->groundPos;
  std::optional<Tempest::Vec3> foundInside;
  for(const auto offset : {Tempest::Vec3(-180,0,0),Tempest::Vec3(180,0,0),Tempest::Vec3(0,0,180),Tempest::Vec3(0,0,-180),
                           Tempest::Vec3(-180,0,180),Tempest::Vec3(-180,0,-180),Tempest::Vec3(180,0,180),Tempest::Vec3(180,0,-180)}) {
    const auto floor = world.physic()->landRay(roomAt+offset+Tempest::Vec3(0,40,0),120);
    const Tempest::Vec3 eyes(0,160,0);
    if(floor.sector && std::string_view(floor.sector)==portal && !world.physic()->ray(roomAt+eyes,floor.v+eyes).hasCol) {
      foundInside = floor.v;
      break;
      }
    }
  require(foundInside.has_value(),"activity events: room quiet-sound test needs a guest spot in sight");
  const Tempest::Vec3 roomInside = *foundInside;

  auto farEnd = [&]() {
    auto end = gothic.world()->time();
    end.addMilis(6*60*60*1000);
    return end;
    };

  const auto startFresh = [&](Npc& npc, ScriptFn state, std::string_view wpName, const Tempest::Vec3& pos) {
    npc.setProcessPolicy(NpcProcessPolicy::AiNormal);
    npc.setSimTier(NpcSimTier::Full);
    npc.setInteraction(nullptr,true);
    npc.clearAiQueue();
    npc.clearGoTo();
    npc.setTarget(nullptr);
    npc.clearState(true);
    Contract::aiState(npc) = {};
    npc.setPosition(pos);
    npc.setWaypointName(wpName);
    npc.updateTransform();
    require(npc.startState(state,wpName,farEnd(),false),"activity events: NPC must enter state");
    };

  // Discover one real NEWWORLD actor and routine point for each of the seven D4.2a MOB activities.
  std::vector<NativeMobActor> actors;
  std::set<Npc*> reserved;
  for(const auto& spec : nativeMobActivities) {
    NativeMobActor item;
    item.spec = &spec;
    item.init = script.findFunction(spec.state);
    require(item.init.isValid() && script.eventActivity(item.init)!=nullptr,
            (std::string("activity events: missing event-driven state ")+spec.state).c_str());
    auto findPoint = [&](Npc& candidate) -> bool {
      const WayPoint* found = nullptr;
      std::string name;
      candidate.forEachRoutine([&](const Npc::RoutineInfo& row) {
        if(found==nullptr && row.state==item.init && row.waypoint!=nullptr) {
          found = row.waypoint;
          name  = std::string(row.point);
          }
        });
      if(found==nullptr)
        return false;
      item.npc       = &candidate;
      item.point     = found;
      item.pointName = std::move(name);
      return true;
      };
    if(spec.fixedActor!=nullptr) {
      auto* fixed = liveNpc(world,spec.fixedActor);
      require(fixed!=nullptr && findPoint(*fixed),"activity events: fixed stock actor must exist with its row");
      } else {
      for(uint32_t i=0; i<world.npcCount() && item.npc==nullptr; ++i) {
        auto* candidate = world.npcById(i);
        if(candidate==nullptr || reserved.contains(candidate) ||
           candidate->isPlayer() || !candidate->isHuman() || candidate->isDead())
          continue;
        findPoint(*candidate);
        }
      }
    require(item.npc!=nullptr && item.point!=nullptr,
            (std::string("activity events: NEWWORLD must have an actor for ")+spec.state).c_str());
    item.actorName = std::string(script.storyNpcName(uint32_t(item.npc->instanceSymbol())));
    require(!item.actorName.empty(),"activity events: actor must have a stock symbol name");
    reserved.insert(item.npc);
    actors.push_back(std::move(item));
    }

  auto* hilda = liveNpc(world,"BAU_951_HILDA");
  require(hilda!=nullptr,"activity events: Hilda must exist for room quiet-sound delivery");
  reserved.insert(hilda);

  auto pickExtra = [&]() -> Npc* {
    for(uint32_t i=0; i<world.npcCount(); ++i) {
      auto* candidate = world.npcById(i);
      if(candidate==nullptr || reserved.contains(candidate) ||
         candidate->isPlayer() || !candidate->isHuman() || candidate->isDead())
        continue;
      reserved.insert(candidate);
      return candidate;
      }
    throw std::runtime_error("activity events: not enough extra human NPCs in NEWWORLD");
    };
  Npc* blocker = pickExtra();
  Npc* foreign = pickExtra();
  const std::string foreignName = std::string(script.storyNpcName(uint32_t(foreign->instanceSymbol())));
  require(!foreignName.empty(),"activity events: foreign actor must have a stock symbol name");

  // 1) D4.2a: approach walks are verified from actual AiQueue contents (not observer notifications),
  //    for all seven activities far/at point and for the waterpipe 500 vs 501 cm distance threshold.
  for(auto& item : actors) {
    auto& npc = *item.npc;
    startFresh(npc,item.init,item.pointName,item.point->position()+Tempest::Vec3(4000,0,0));
    Contract::tickRoutine(npc);
    require(queuedGoToCount(npc,item.pointName)==1,
            (std::string(item.spec->state)+": far from point must leave one GoToPoint in AiQueue").c_str());
    startFresh(npc,item.init,item.pointName,item.point->position());
    Contract::tickRoutine(npc);
    require(queuedGoToCount(npc,item.pointName)==0,
            (std::string(item.spec->state)+": at point must leave zero GoToPoint actions in AiQueue").c_str());
    npc.clearState(true);
    npc.clearAiQueue();
    }
  {
    auto& pipe   = actors[6];
    auto& smoker = *pipe.npc;
    require(std::string_view(pipe.spec->state)=="ZS_SMOKE_WATERPIPE","activity events: seventh entry must be waterpipe");
    for(const int32_t targetDist : {500,501}) {
      std::optional<float> dx;
      for(float x=0.f; x<2000.f && !dx; x+=0.25f) {
        smoker.setPosition(pipe.point->position()+Tempest::Vec3(x,0,0));
        if(int32_t((pipe.point->position()-smoker.centerPosition()).length())==targetDist)
          dx = x;
        }
      require(dx.has_value(),"activity events: waterpipe 500/501 cm offsets must be reachable");
      startFresh(smoker,pipe.init,pipe.pointName,pipe.point->position()+Tempest::Vec3(*dx,0,0));
      Contract::tickRoutine(smoker);
      require(queuedGoToCount(smoker,pipe.pointName)==(targetDist==500 ? 0u : 1u),
              "activity events: waterpipe must queue GoToPoint in AiQueue at 501 cm and not at 500 cm");
      smoker.clearState(true);
      smoker.clearAiQueue();
      }
  }
  std::puts("Native activity events: AiQueue approach checks passed for all 7 D4.2a states and waterpipe 500/501");

  // 2) D4.2a: real PERC_ASSESSQUIETSOUND delivery through world ticks interrupts every one of the 7
  //    MOB activities via B_ASSESSQUIETSOUND -> AI_StartState(ZS_OBSERVEPLAYER), runs <STATE>_END,
  //    and returns to the activity once the hero leaves.
  {
    const auto observe = script.findFunction("ZS_OBSERVEPLAYER");
    const auto* outside = world.findWayPoint("NW_FARM1_OUT_01");
    const auto obsRange = script.intConstant("PERC_DIST_INTERMEDIAT");
    require(observe.isValid() && outside!=nullptr && obsRange.has_value(),
            "activity events: need ZS_OBSERVEPLAYER, outdoor point and observation range");
    auto& hero = *world.player();
    for(const auto& item : actors) {
      onlyBehaviorActors(world,nullptr);
      hilda->setInteraction(nullptr,true);
      hilda->clearState(true);
      hilda->clearAiQueue();
      hilda->clearGoTo();
      hilda->setTarget(nullptr);
      hilda->clearRoutine();
      hilda->addRoutine(gtime(0,0),gtime(23,59),uint32_t(item.init.ptr),roomPost);
      hilda->addRoutine(gtime(23,59),gtime(0,0),uint32_t(item.init.ptr),roomPost);
      hilda->setAttitude(ATT_NEUTRAL);
      world.assignRoomToGuild("FARM01",int32_t(GIL_PUBLIC));
      moveBehaviorHero(gothic,roomInside);
      hilda->setPosition(roomAt);
      hilda->updateTransform();
      Contract::tickRoutine(*hilda);
      for(size_t i=0; i<PERC_Count; ++i)
        if(i!=PERC_ASSESSQUIETSOUND)
          hilda->setPerceptionDisable(PercType(i));
      onlyBehaviorActors(world,hilda,&hero);
      stepBehaviorUntil(gothic,120,[&] {
        return world.guildOfRoom(hilda->portalName())==int32_t(GIL_PUBLIC) &&
               hilda->portalName()==hero.portalName() && hilda->isAiQueueEmpty();
        },"activity events: room listener must settle before quiet-sound delivery");
      hilda->setDirection(hero.position()-hilda->position());
      hilda->updateTransform();
      require(hilda->isInState(item.init) && hilda->isStateStarted() && hilda->hasPerc(PERC_ASSESSQUIETSOUND),
              (std::string(item.spec->state)+": Init must enable PERC_ASSESSQUIETSOUND").c_str());

      ActivityCalls phases;
      world.sendPassivePerc(hero,hero,hero,PERC_ASSESSQUIETSOUND);
      stepBehaviorUntil(gothic,30,[&] { return phases.phase(*hilda,"B_ASSESSQUIETSOUND")!=0; },
                        (std::string(item.spec->state)+": world tick must deliver quiet sound").c_str());
      const auto* queued = hilda->aiQueueFront();
      require(hilda->isInState(item.init) && queued && queued->act==AI_StartState &&
              queued->func==observe && queued->target==&hero,
              (std::string(item.spec->state)+": quiet sound must queue ZS_OBSERVEPLAYER").c_str());
      moveBehaviorHero(gothic,outside->groundPos);
      require(hilda->qDistTo(hero)>float(*obsRange)*float(*obsRange),
              "activity events: hero must leave observation range");
      stepBehaviorUntil(gothic,120,[&] {
        return hilda->isInState(observe) && hilda->isStateStarted() && hilda->stateOther()==&hero;
        },(std::string(item.spec->state)+": queued observation must start").c_str());
      require(phases.phase(*hilda,std::string(item.spec->state)+"_END")==1,
              (std::string(item.spec->state)+": interruption must run End phase once").c_str());
      stepBehaviorUntil(gothic,240,[&] { return hilda->isInState(item.init) && hilda->isStateStarted(); },
                        (std::string(item.spec->state)+": routine must resume after observation").c_str());
      require(phases.phase(*hilda,"ZS_OBSERVEPLAYER_END")==1,
              (std::string(item.spec->state)+": observation must end once before resumption").c_str());
      }
    hilda->clearState(true);
    hilda->clearAiQueue();
  }
  std::puts("Native activity events: real quiet-sound perception interrupted and resumed all 7 D4.2a states");

  // 3) E1: availableMob lookup counter stays 0 across 100 quiet ticks in Hold and 100 quiet ticks in Wait,
  //    then increments when the blocked object frees and wakes the waiter via Freed (not watchdog).
  auto& anvil = actors[0];
  auto& harad = *anvil.npc;
  moveBehaviorHero(gothic,anvil.point->position()+Tempest::Vec3(650,0,0));
  harad.setInteraction(nullptr,true);
  harad.setPosition(anvil.point->position());
  auto* anvilMob = world.availableMob(harad,anvil.spec->scheme);
  require(anvilMob!=nullptr,"activity events: Harad's point must reach a free anvil");
  {
    ActivityEvents::reset();
    ActivityCalls calls;
    onlyBehaviorActors(world,&harad);
    startFresh(harad,anvil.init,anvil.pointName,anvil.point->position());
    stepBehaviorUntil(gothic,600,[&] {
      return harad.activityStage()==Stage::Hold && harad.interactive()==anvilMob;
      },"activity events: Harad must attach and hold his anvil");
    const auto holdLookups = calls.mobLookups(harad);
    require(holdLookups>=1,"activity events: attaching must have performed at least one availableMob lookup");
    const auto holdStats = ActivityEvents::stats().states[anvil.spec->state];
    for(int i=0; i<100; ++i) {
      session.tick(33);
      session.updateAnimation(33);
      }
    require(calls.mobLookups(harad)==holdLookups &&
            activityStatsQuiet(holdStats,ActivityEvents::stats().states[anvil.spec->state]) &&
            harad.activityStage()==Stage::Hold && harad.interactive()==anvilMob,
            "activity events: 100 Hold ticks must not call availableMob or wake the activity");

    // Occupy the anvil with blocker so Harad transitions to quiet Wait.
    harad.clearState(true);
    harad.setInteraction(nullptr,true);
    harad.clearAiQueue();
    blocker->setProcessPolicy(NpcProcessPolicy::AiNormal);
    blocker->setSimTier(NpcSimTier::Full);
    blocker->clearState(true);
    blocker->setInteraction(nullptr,true);
    blocker->clearAiQueue();
    blocker->setPosition(anvil.point->position());
    blocker->aiPush(AiQueue::aiUseMob(anvil.spec->scheme,1));
    onlyBehaviorActors(world,blocker);
    stepBehaviorUntil(gothic,900,[&] { return blocker->interactive()==anvilMob && blocker->isAiQueueEmpty(); },
                      "activity events: blocker must occupy Harad's anvil");
    onlyBehaviorActors(world,&harad);
    startFresh(harad,anvil.init,anvil.pointName,anvil.point->position());
    stepBehaviorUntil(gothic,600,[&] { return harad.activityStage()==Stage::Wait; },
                      "activity events: Harad must wait while his anvil is occupied");
    const auto waitLookups   = calls.mobLookups(harad);
    const auto waitStats     = ActivityEvents::stats().states[anvil.spec->state];
    const auto waitWatchdogs = ActivityEvents::stats().watchdog;
    for(int i=0; i<100; ++i) {
      session.tick(33);
      session.updateAnimation(33);
      }
    require(calls.mobLookups(harad)==waitLookups &&
            activityStatsQuiet(waitStats,ActivityEvents::stats().states[anvil.spec->state]) &&
            harad.activityStage()==Stage::Wait && harad.interactive()==nullptr,
            "activity events: 100 Wait ticks must not call availableMob or wake the activity");

    blocker->setInteraction(nullptr,true);
    blocker->setPosition(activityAwayFrom(*anvil.point,800.f)->position());
    stepBehaviorUntil(gothic,600,[&] {
      return harad.activityStage()==Stage::Hold && harad.interactive()==anvilMob;
      },"activity events: freeing the anvil must wake Harad and attach");
    require(calls.mobLookups(harad)>waitLookups && ActivityEvents::stats().watchdog==waitWatchdogs,
            "activity events: Freed wake must look up availableMob without firing the watchdog");
    harad.clearState(true);
    harad.setInteraction(nullptr,true);
    harad.clearAiQueue();
  }
  std::puts("Native activity events: 0 availableMob lookups in 100 Hold and 100 Wait ticks; Freed woke cleanly");

  // 4+5+6) Real v57 save & load covering:
  //   - smoker attached to SMOKE before useState (not busy): must Hold with 0 queued uses and 0 availableMob lookups;
  //   - foreign NPC in ZS_SMOKE_WATERPIPE attached to BSANVIL: must NOT Hold, must call availableMob via seekActivityPlace;
  //   - walker in ZS_SMITH_COOL mid-approach with a second AI_GoToPoint queued behind: advancing the clock past
  //     WatchdogMs during the saved route must NOT increment ActivityEvents::stats().watchdog.
  auto& cool = actors[1];
  auto& pipe = actors[6];
  auto& smoker = *pipe.npc;
  auto& walker = *cool.npc;
  const auto* smokeRecord = script.eventActivity(pipe.init);
  require(smokeRecord!=nullptr && smokeRecord->mob!=nullptr,"activity events: waterpipe must have mob record");
  const int32_t pipeUseState  = smokeRecord->mob->useState;
  const int32_t pipeBusyState = smokeRecord->mob->busyBodyState;

  // Prepare walker FIRST (its setup ticks the world, which would advance interactive states of smoker/foreign).
  moveBehaviorHero(gothic,cool.point->position()+Tempest::Vec3(650,0,0));
  walker.setInteraction(nullptr,true);
  walker.setPosition(cool.point->position());
  auto* coolMob = world.availableMob(walker,cool.spec->scheme);
  require(coolMob!=nullptr,"activity events: cool point must reach a BSCOOL object");
  const auto* coolAway = activityAwayFrom(*cool.point,1200.f);
  const auto* walkerTo = activityNearMob(world,*cool.point,cool.spec->scheme,walker,*coolMob,coolAway);
  const std::string coolPointName = cool.pointName;
  const std::string walkerToName  = walkerTo->name;
  startFresh(walker,cool.init,cool.pointName,coolAway->position());
  onlyBehaviorActors(world,&walker);
  stepBehaviorUntil(gothic,300,[&] {
    return walker.activityStage()==Stage::Approach && Contract::queue(walker).size()==0 && Contract::walking(walker);
    },"activity events: walker must start its Approach route before save");
  walker.aiPush(AiQueue::aiGoToPoint(*walkerTo));
  require(Contract::queue(walker).size()==1,"activity events: walker must have its second walk queued before save");

  // Prepare smoker attached to a free SMOKE object before useState (no world ticks before save).
  onlyBehaviorActors(world,nullptr);
  startFresh(smoker,pipe.init,pipe.pointName,pipe.point->position());
  Contract::tickRoutine(smoker);
  activityDrainQueue(smoker);
  auto* pipeMob = world.availableMob(smoker,pipe.spec->scheme);
  require(pipeMob!=nullptr && smoker.setInteraction(pipeMob,true) &&
          pipeMob->stateId()!=pipeUseState &&
          !ActivityDefinitions::bodyStateContains(int32_t(smoker.bodyState()),pipeBusyState),
          "activity events: smoker must attach to SMOKE before useState and not busy");
  const uint32_t pipeZenId = pipeMob->zenId();

  // Prepare foreign NPC in ZS_SMOKE_WATERPIPE attached to Harad's BSANVIL (foreign scheme).
  startFresh(*foreign,pipe.init,anvil.pointName,anvil.point->position());
  Contract::tickRoutine(*foreign);
  activityDrainQueue(*foreign);
  require(!anvilMob->checkMobName(pipe.spec->scheme) && foreign->setInteraction(anvilMob,true),
          "activity events: foreign NPC must attach to a non-SMOKE object before save");
  const uint32_t foreignAnvilZenId = anvilMob->zenId();

  reloadNativeWorld(gothic,caseDir/"activity-events.sav");

  auto& loaded        = *gothic.world();
  auto& loadedSession = *gothic.gameSession();
  auto* lSmoker  = liveNpc(loaded,pipe.actorName);
  auto* lForeign = liveNpc(loaded,foreignName);
  auto* lWalker  = liveNpc(loaded,cool.actorName);
  require(lSmoker && lForeign && lWalker,"activity events: reloaded world must contain smoker, foreign and walker");

  ActivityEvents::reset();
  ActivityCalls calls;

  // Check 4: real-load waterpipe Hold without queuing AI_UseMob or calling availableMob.
  {
    onlyBehaviorActors(loaded,lSmoker);
    moveBehaviorHero(gothic,lSmoker->position()+Tempest::Vec3(650,0,0));
    lSmoker->setProcessPolicy(NpcProcessPolicy::AiNormal);
    lSmoker->setSimTier(NpcSimTier::Full);
    require(lSmoker->isInState(pipe.init) && lSmoker->isStateStarted() &&
            lSmoker->activityStage()==Stage::Off && lSmoker->interactive()!=nullptr &&
            lSmoker->interactive()->zenId()==pipeZenId && lSmoker->interactive()->stateId()!=pipeUseState &&
            !ActivityDefinitions::bodyStateContains(int32_t(lSmoker->bodyState()),pipeBusyState),
            "activity events: v57 reload must preserve smoker's pre-useState SMOKE attachment");
    const auto usesBefore    = calls.uses(*lSmoker);
    const auto lookupsBefore = calls.mobLookups(*lSmoker);
    Contract::tickRoutine(*lSmoker);
    require(lSmoker->activityStage()==Stage::Hold && lSmoker->interactive()!=nullptr &&
            lSmoker->interactive()->zenId()==pipeZenId && activityQueue(*lSmoker).empty() &&
            calls.uses(*lSmoker)==usesBefore && calls.mobLookups(*lSmoker)==lookupsBefore,
            "activity events: after real load, smoker at SMOKE must Hold with no queued use and no availableMob lookup");
    const auto holdStats = ActivityEvents::stats().states[pipe.spec->state];
    for(int i=0; i<60; ++i) {
      loadedSession.tick(33);
      loadedSession.updateAnimation(33);
      }
    require(lSmoker->activityStage()==Stage::Hold && lSmoker->interactive()!=nullptr &&
            lSmoker->interactive()->zenId()==pipeZenId && calls.uses(*lSmoker)==usesBefore &&
            calls.mobLookups(*lSmoker)==lookupsBefore &&
            activityStatsQuiet(holdStats,ActivityEvents::stats().states[pipe.spec->state]),
            "activity events: reloaded smoker must keep Hold quietly without waking or calling availableMob");
  }

  // Check 6: real-load attachment to a foreign-scheme object must NOT enter Hold and must run seekActivityPlace.
  {
    onlyBehaviorActors(loaded,lForeign);
    moveBehaviorHero(gothic,lForeign->position()+Tempest::Vec3(650,0,0));
    lForeign->setProcessPolicy(NpcProcessPolicy::AiNormal);
    lForeign->setSimTier(NpcSimTier::Full);
    require(lForeign->isInState(pipe.init) && lForeign->isStateStarted() &&
            lForeign->activityStage()==Stage::Off && lForeign->interactive()!=nullptr &&
            lForeign->interactive()->zenId()==foreignAnvilZenId &&
            !lForeign->interactive()->checkMobName(pipe.spec->scheme),
            "activity events: v57 reload must preserve foreign-scheme attachment");
    const auto lookupsBefore = calls.mobLookups(*lForeign);
    Contract::tickRoutine(*lForeign);
    require(lForeign->activityStage()!=Stage::Hold && calls.mobLookups(*lForeign)==lookupsBefore+1,
            "activity events: after real load, foreign-scheme attachment must not enter Hold and must call availableMob");
  }

  // Check 5: real-load saved route + queued second walk surviving past WatchdogMs keeps watchdog count unchanged.
  {
    onlyBehaviorActors(loaded,lWalker);
    const auto* savedCoolPoint = loaded.findWayPoint(coolPointName);
    const auto* savedWalkerTo  = loaded.findWayPoint(walkerToName);
    require(savedCoolPoint!=nullptr && savedWalkerTo!=nullptr,
            "activity events: reloaded world must contain the saved route waypoints");
    moveBehaviorHero(gothic,savedCoolPoint->position()+Tempest::Vec3(650,0,0));
    lWalker->setProcessPolicy(NpcProcessPolicy::AiNormal);
    lWalker->setSimTier(NpcSimTier::Full);
    require(lWalker->isInState(cool.init) && lWalker->isStateStarted() &&
            lWalker->activityStage()==Stage::Off && Contract::walking(*lWalker) &&
            Contract::queue(*lWalker).size()==1,
            "activity events: v57 reload must preserve active route and second queued walk");

    const auto watchdogsBefore = ActivityEvents::stats().watchdog;
    const auto initBefore      = calls.phase(*lWalker,cool.spec->state);
    const auto stepsBefore     = ActivityEvents::stats().states[cool.spec->state].steps;
    const auto lookupsBefore   = calls.mobLookups(*lWalker);
    bool queuedBefore = true;
    bool startedSecondWalk = false;
    bool wokeAfterRoute = false;
    size_t tick = 0;
    for(; tick<1500; ++tick) {
      if(tick==10) {
        auto late = loaded.time();
        late.addMilis(ActivityEvents::WatchdogMs+60*1000);
        loadedSession.setTime(late);
        }
      loadedSession.tick(33);
      loadedSession.updateAnimation(33);
      const size_t qSize = Contract::queue(*lWalker).size();
      if(queuedBefore && qSize==0) {
        const float arrive = savedCoolPoint->useCounter()>0 ? float(MAX_AI_USE_DISTANCE)
                                                            : MoveAlgo::closeToPointThreshold*1.5f;
        require(MoveAlgo::isClose(*lWalker,*savedCoolPoint,arrive+15.f),
                "activity events: second saved walk must start at the first waypoint");
        startedSecondWalk = true;
        }
      queuedBefore = qSize>0;
      if(lWalker->activityStage()!=Stage::Off) {
        wokeAfterRoute = true;
        break;
        }
      require(calls.mobLookups(*lWalker)==lookupsBefore,
              "activity events: saved route must not call availableMob before the saved queue finishes");
      }
    require(tick>10 && startedSecondWalk && wokeAfterRoute,
            "activity events: saved route and second walk must run to completion past WatchdogMs");
    require(MoveAlgo::isClose(*lWalker,*savedWalkerTo,MoveAlgo::closeToPointThreshold*1.5f+15.f),
            "activity events: activity must wake only after reaching the second waypoint");
    require(ActivityEvents::stats().watchdog==watchdogsBefore,
            "activity events: saved route past WatchdogMs must not increment the watchdog counter");
    const auto lookupsAfter = calls.mobLookups(*lWalker);
    require(calls.phase(*lWalker,cool.spec->state)==initBefore &&
            ActivityEvents::stats().states[cool.spec->state].steps==stepsBefore+1 &&
            lookupsAfter>=lookupsBefore+1 && lookupsAfter<=lookupsBefore+2,
            "activity events: after saved route completes, Loaded must check the place once without rerunning Init");
  }

  loadedSession.setTime(savedTime);
  std::puts("Native activity events: real v57 load verified waterpipe Hold, foreign-scheme refusal, and saved-route watchdog count");
  }
