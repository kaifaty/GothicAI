#include "npc.h"
#include "npc_transformback.h"
#include "npc_melee_shadow.h"

#include <Tempest/Log>
#include <climits>
#include <exception>
#include <memory>

#include "game/gamerules.h"
#include "game/serialize.h"
#include "settings.h"
#include "physics/dynamicworld.h"
#include "physics/ragdoll.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/world.h"
#include "world/worldobjects.h"

using namespace Tempest;

namespace {

constexpr uint32_t BodyTraceMagic = 0x31544442; // "BDT1": /body-trace of a dead NPC
// Init resets the inactive Loop clock. Its spare high bit records a point activity still
// draining its commands, separately from the last ZS (also set by an interruption).
constexpr uint64_t PointHandover = uint64_t(1)<<63;

}

void Npc::save(Serialize &fout, size_t id, std::string_view directory) {
  tickFoodPool();
  fout.setEntry("worlds/",fout.worldName(),directory,id,"/data");
  if(isSharedRecord() && hasAnyRecordOverride()) {
    NpcRecord materialized = *hnpc;
    materializeRecordOverrides(materialized);
    fout.write(npcInstanceSymbol,materialized);
    } else {
    fout.write(npcInstanceSymbol,*hnpc);
    }
  fout.write(body,head,vHead,vTeeth,bdColor,vColor,bdFatness);
  const bool transientFall = isLiveRagdollFall();
  const Vec3 transientPos  = highFallRagdoll && ragdollState ? ragdollState->highFall.savePosition
                                                             : (meleeCombat ? meleeCombat->savePosition : Vec3{});
  if(transientFall)
    fout.write(transientPos.x,transientPos.y,transientPos.z,angle,sz);
  else
    fout.write(x,y,z,angle,sz);
  const auto& tal = owner.npcTalentTables().get(talentTableId);
  fout.write(wlkMode,trGuild,tal.sk,tal.vl,refuseTalkMilis);
  fout.write(permAttitude,tmpAttitude);
  fout.write(perceptionTime,perceptionNextTime);
  const auto& perc = owner.npcPerceptionTables().get(perceptionTableId);
  for(const auto& fn:perc)
    fout.write(fn);

  // extra state
  fout.write(lastHitType,lastHitSpell);
  if(currentSpellCast<uint32_t(-1))
    fout.write(uint32_t(currentSpellCast)); else
    fout.write(uint32_t(-1));
  fout.write(uint8_t(castLevel),castNextTime,manaInvested,aiExpectedInvest);
  fout.write(spellInfo);

  saveTrState(fout);
  saveAiState(fout);

  fout.write(currentInteract,currentLookAt);

  go2.save(fout);
  fout.write(currentFp,currentFpLock);
  wayPath.save(fout);

  mvAlgo.save(fout);
  fightAlgo().save(fout);
  fout.write(lastEventTime,angleY,runAng);
  fout.write(invTorch);
  fout.write(isUsingTorch());

  Vec3 phyPos = transientFall ? transientPos : physic.position();
  fout.write(phyPos);

  fout.setEntry("worlds/",fout.worldName(),directory,id,"/visual");
  visual.save(fout,*this);

  fout.setEntry("worlds/",fout.worldName(),directory,id,"/inventory");
  if(!invent.isEmpty() || id==size_t(-1))
    invent.save(fout);

  // Optional independent entry: the old NPC/visual byte layouts remain readable.
  fout.setEntry("worlds/",fout.worldName(),directory,id,"/ragdoll");
  RagdollSave::Snapshot state;
  state.legacyDown = !transientFall && (isRagdollLegacyDown() || isRagdollRecovering());
  if(!transientFall)
    state.body = ragdoll ? std::optional<Ragdoll::State>(ragdoll->state())
                         : (ragdollState ? ragdollState->dormant : std::optional<Ragdoll::State>());
  RagdollSave::save(fout,state);
  if(!transientFall) {
    fout.setEntry("worlds/",fout.worldName(),directory,id,"/ragdoll-recovery");
    visual.pose().saveRagdollRecovery(fout);
    }
  fout.setEntry("worlds/",fout.worldName(),directory,id,"/ragdoll-quest-return");
  auto savedReturn = ragdollQuestReturnState();
  if(transientFall) {
    savedReturn.armed = false;
    savedReturn.hazards = 0;
    }
  RagdollSave::saveQuestReturn(fout,savedReturn);
  if(visual.stuckArrowCount()>0) {
    fout.setEntry("worlds/",fout.worldName(),directory,id,"/stuck-arrows");
    visual.saveStuckArrows(fout);
    }
  // Optional independent entry: older builds skip it, and a body without it is a legacy one.
  if(isDead() && bodyBlood && bodyBlood->trace.id!=0) {
    const auto& tr = bodyBlood->trace;
    fout.setEntry("worlds/",fout.worldName(),directory,id,"/body-trace");
    fout.write(BodyTraceMagic,uint16_t(1),tr.id,uint64_t(tr.diedAt+1),
               uint64_t(tr.clockFrom+1),tr.culprit);
    }
  if(itemUseFood && itemUseFood->foodPool.remaining>0) {
    fout.setEntry("worlds/",fout.worldName(),directory,id,"/food-pool");
    Healing::save(fout,itemUseFood->foodPool);
    }
  if(itemUseFood && itemUseFood->itemUse.item!=0) {
    const auto& iu = itemUseFood->itemUse;
    fout.setEntry("worlds/",fout.worldName(),directory,id,"/item-use");
    fout.write(uint32_t(iu.item),iu.started,iu.food);
    }
  if(meleeShadow && meleeShadow->detached && isAttackAnim()) {
    fout.setEntry("worlds/",fout.worldName(),directory,id,"/logical-swing");
    fout.write(meleeShadow->contactConsumed,meleeShadow->visibleTarget.raw,
               meleeShadow->sightFrom,meleeShadow->sightTo);
    }
  }

void Npc::load(Serialize &fin, size_t id, std::string_view directory) {
  struct SyncGuard final {
    Npc& self;
    ~SyncGuard() { self.syncWorldItemRefTracking(); }
    } syncGuard{*this};
  stopActivityEvents(0);
  simpleMovement = {};
  syncWorldItemRefTracking();
  endMeleeAiSpecial();
  endMeleeStun("reset");
  releaseRagdoll(false);
  meleeCombat.reset();
  ragdollState.reset();
  itemUseFood.reset();
  highFallRagdoll = false;
  fin.setEntry("worlds/",fin.worldName(),directory,id,"/data");

  clearRecordOverrides();
  if(hnpc != nullptr)
    owner.rules().detachNpc(hnpc,*this);
  hnpc = owner.rules().loadNpc(fin,this,npcInstanceSymbol);
  if(isSharedRecord()) {
    if(const auto* loaded = owner.rules().lastLoadedNpcScratch())
      applyLoadedRecordOverrides(*loaded);
    }
  fin.read(body,head,vHead,vTeeth,bdColor,vColor,bdFatness);

  owner.rules().bindNpc(hnpc);

  fin.read(x,y,z,angle,sz);
  owner.noteNpcCellChange(*this);
  owner.noteNpcInstanceChange(*this);
  loadedFpPosition = position();
  loadedFpReferences = true;
  resetCharacterVisualHeight();
  lieVisualYOffset=0;
  NpcTalentTables::Table loadedTalents;
  fin.read(wlkMode,trGuild,loadedTalents.sk,loadedTalents.vl,refuseTalkMilis);
  talentTableId = owner.npcTalentTables().intern(loadedTalents);
  durtyTranform = TR_Pos|TR_Rot|TR_Scale;

  fin.read(permAttitude,tmpAttitude);
  fin.read(perceptionTime,perceptionNextTime);
  NpcPerceptionTables::Table loadedPerc;
  for(auto& fn:loadedPerc)
    fin.read(fn);
  perceptionTableId = owner.npcPerceptionTables().intern(loadedPerc);

  // extra state
  fin.read(lastHitType,lastHitSpell);
  {
  uint32_t currentSpellCastU32 = uint32_t(-1);
  fin.read(currentSpellCastU32);
  currentSpellCast = (currentSpellCastU32==uint32_t(-1) ? size_t(-1) : currentSpellCastU32);
  }
  fin.read(reinterpret_cast<uint8_t&>(castLevel),castNextTime);
  fin.read(manaInvested,aiExpectedInvest);
  fin.read(spellInfo);
  loadTrState(fin);
  loadAiState(fin);

  fin.read(currentInteract,currentLookAt);
  // Cross-world hero storage has no local actor links. A complete world
  // rebinds these after all NPC entity IDs have been registered.
  currentOther=currentVictim=currentLookAtNpc=currentTarget=nearestEnemy=nullptr;

  go2.load(fin);
  fin.read(currentFp,currentFpLock);
  // A saved command can end a point activity before the next routine tick. Bind its restored lock now,
  // while the Loaded event still waits for the saved walk and commands.
  const bool handover = !aiState.started && (aiState.loopNextTime & PointHandover);
  if(handover)
    aiState.loopNextTime &= ~PointHandover;
  if(aiState.started || handover) {
    const auto pointState=aiState.funcIni.isValid() ? aiState.funcIni : aiPrevState;
    const auto* record=owner.rules().eventActivity(pointState);
    if(record && record->point) {
      restoreActivityEvents(record);
      activityEvents.init=pointState.ptr; // the last row can still own its point during End's queue
      if(isActivityPoint(currentFpLock.point()))
        currentFpLock=FpLock(currentFpLock.point(),true);
      }
    }
  wayPath.load(fin);

  mvAlgo.load(fin);
  {
    FightAlgo loadedFight;
    loadedFight.load(fin);
    if(!loadedFight.isDefault())
      ensureFightAlgo() = loadedFight;
  }
  fin.read(lastEventTime,angleY,runAng);

  bool isUsingTorch = false;
  fin.read(invTorch,isUsingTorch);

  Vec3 phyPos = {};
  fin.read(phyPos);

  fin.setEntry("worlds/",fin.worldName(),directory,id,"/visual");
  visual.load(fin,*this);
  if(isAttackAnim() && fin.setEntry("worlds/",fin.worldName(),directory,id,"/logical-swing")) {
    // The animation's clock is already restored. No blade or physical
    // contacts are replayed for the remaining part of this swing.
    const auto& pose=visual.pose();
    for(size_t i=0;i<pose.logicalLayerCount();++i) {
      const auto layer=pose.logicalLayer(i);
      if(!layer.sequence->isAttackAnim())
        continue;
      meleeShadow=std::make_unique<MeleeShadow>();
      meleeShadow->detached=true;
      meleeShadow->origin=layer.origin;
      fin.read(meleeShadow->contactConsumed,meleeShadow->visibleTarget.raw,
               meleeShadow->sightFrom,meleeShadow->sightTo);
      break;
      }
    }
  if(visual.visualSkeleton()==nullptr && !physic.hasBody() && owner.physic()!=nullptr)
    setPhysic(owner.physic()->addGhostObj(nullptr,createLogicalBody()));
  physic.setPosition(phyPos);

  setVisualBody(vHead,vTeeth,vColor,bdColor,body,head);

  if(fin.setEntry("worlds/",fin.worldName(),directory,id,"/inventory"))
    invent.load(fin,*this);
  if(fin.setEntry("worlds/",fin.worldName(),directory,id,"/item-use")) {
    uint32_t item = 0;
    uint64_t started = 0;
    bool food = false;
    fin.read(item,started,food);
    if(item!=0) {
      auto& st = ensureItemUseFood();
      st.itemUse = {item,started,food};
      }
    }
  if(fin.setEntry("worlds/",fin.worldName(),directory,id,"/food-pool")) {
    Healing::Pool loadedPool;
    Healing::load(fin,loadedPool);
    if(!isDown() && Settings::physicsFlags().foodOverTime && loadedPool.remaining>0) {
      auto& st = ensureItemUseFood();
      st.foodPool = loadedPool;
      st.foodPoolTick = owner.tickCount();
      }
    }

  // post-alignment
  updateTransform();
  if(isUsingTorch)
    visual.setTorch(true,owner);
  if(isDead())
    physic.setEnable(false);

  if(fin.setEntry("worlds/",fin.worldName(),directory,id,"/ragdoll-quest-return")) {
    RagdollSave::QuestReturn loadedReturn;
    if(!RagdollSave::loadQuestReturn(fin,loadedReturn))
      Log::e("ragdoll: invalid quest NPC return point");
    else if(loadedReturn.hasAnchor || loadedReturn.armed || loadedReturn.hazards!=0 ||
            loadedReturn.angle!=0.f || loadedReturn.anchor!=Vec3{})
      ensureRagdollState().questReturn = loadedReturn;
    }

  // Absence denotes an old save: existing dead/KO poses stay animated until a new down event.
  bool loadedRagdoll = false;
  if(fin.setEntry("worlds/",fin.worldName(),directory,id,"/ragdoll")) {
    RagdollSave::Snapshot state;
    if(RagdollSave::load(fin,state)) {
      loadedRagdoll = true;
      if(state.legacyDown)
        ensureRagdollState().legacyDown = true;
      if(state.body && isDown())
        ensureRagdollState().dormant = std::move(state.body);
      if(fin.setEntry("worlds/",fin.worldName(),directory,id,"/ragdoll-recovery")) {
        try {
          visual.pose().loadRagdollRecovery(fin);
          if(!hasRagdollDormant() && visual.pose().isRagdollBlending())
            ensureRagdollState().recovering = true;
          } catch(const std::exception& e) {
          visual.pose().clearRagdollPose();
          Log::e("ragdoll recovery load: ",e.what());
          }
        }
      if(hasRagdollDormant() && Settings::physicsFlags().ragdoll)
        prepareRagdoll();
      else if(visual.pose().isRagdollBlending())
        updateAnimation(0,true); // Optional recovery must be visible before the first loaded frame.
      } else {
      Log::e("ragdoll: invalid saved body, keeping the animated pose");
      }
    }
  if(!loadedRagdoll && isDown())
    ensureRagdollState().legacyDown = true;
  // A live posture fall has no saved body. Wounded loops resume the ordinary
  // get-up transition without entering the script's unconscious state.
  if(Settings::physicsFlags().meleePosture && !isDown() &&
     (visual.pose().isInAnim("S_WOUNDED") || visual.pose().isInAnim("S_WOUNDEDB"))) {
    setAnim(Anim::Idle);
    }
  // Existing save entries distinguish a live airborne throw from KO recovery.
  const auto movement = mvAlgo.state();
  if(ragdollState && ragdollState->questReturn.armed && !isDown() &&
     !ragdollState->legacyDown && !ragdollState->recovering &&
     (movement==MoveAlgo::InAir || movement==MoveAlgo::Falling ||
      movement==MoveAlgo::Swim || movement==MoveAlgo::Dive))
    ragdollState->questSpellThrow = true;
  if(Settings::physicsFlags().arrowSticking &&
     fin.setEntry("worlds/",fin.worldName(),directory,id,"/stuck-arrows") &&
     !visual.loadStuckArrows(fin,owner))
    Log::e("arrows: invalid saved NPC attachments, keeping the body without arrows");
  bodyBlood.reset();
  if(isDead() && fin.setEntry("worlds/",fin.worldName(),directory,id,"/body-trace")) {
    try {
      uint32_t magic=0, traceId=0;
      uint16_t schema=0;
      uint64_t died=0, clock=0;
      BodyTrace trace;
      fin.read(magic,schema,traceId,died,clock,trace.culprit);
      const auto minute = [](uint64_t v) { return v>0 && v<=uint64_t(INT64_MAX) ? int64_t(v-1) : int64_t(-1); };
      trace.id        = traceId;
      trace.diedAt    = minute(died);
      trace.clockFrom = minute(clock);
      if(magic==BodyTraceMagic && schema==1 && traceId!=0 && traceId!=uint32_t(-1) && trace.culprit.size()<=512)
        setBodyTrace(std::move(trace)); else
        Log::e("body trace: invalid saved record, the body counts as one from an older save");
      }
    catch(const std::exception& e) {
      bodyBlood.reset();
      Log::e("body trace load: ",e.what());
      }
    }
  syncLogicalBodyState(true);
  }

void Npc::postValidate() {
  if(currentInteract!=nullptr && !currentInteract->isAttached(*this))
    currentInteract = nullptr;
  if(const auto* pending=pendingSimpleGoTo(); pending!=nullptr && pending->act==AI_GotoItem && pending->i1>0) {
    auto action=aiQueue.pop();
    action.item=owner.itmById(uint32_t(action.i1-1));
    action.i1=0;
    simpleMovement.nativeItem=action.item;
    aiQueue.pushFront(std::move(action));
    }
  syncLogicalBodyState(true);
  syncWorldItemRefTracking();
  }

void Npc::saveAiState(Serialize& fout) const {
  fout.write(aniWaitTime,waitTime,faiWaitTime,outWaitTime);
  // Only a local hero may be rediscovered as Player by World::findHero.
  fout.write(uint8_t(isPlayer() && owner.player()!=this ? NpcProcessPolicy::AiNormal : aiPolicy));
  const bool handover = !aiState.started && activityEvents.activity && activityEvents.activity->point;
  const auto nextLoop = aiState.loopNextTime | (handover ? PointHandover : 0);
  fout.write(aiState.funcIni,aiState.funcLoop,aiState.funcEnd,aiState.sTime,aiState.eTime,aiState.started,nextLoop);
  fout.write(aiPrevState);

  const auto* pending=pendingSimpleGoTo();
  const uint32_t pendingItem = (pending!=nullptr && pending->act==AI_GotoItem && pending->item!=nullptr) ?
                               owner.itmId(pending->item) : uint32_t(-1);
  if(pendingItem!=uint32_t(-1)) {
    // Item pointers were never part of AiQueue's layout. Its unused i1 carries
    // the world-item index for a retained graph terminal, without adding bytes.
    auto saved=aiQueue;
    auto action=saved.pop();
    action.i1=int(pendingItem)+1;
    saved.pushFront(std::move(action));
    saved.save(fout,owner);
    } else {
    // A vanished item must not fail the save: the action loads as a plain GotoItem.
    if(pending!=nullptr && pending->act==AI_GotoItem && pending->item!=nullptr)
      Log::e("npc_graph: ",displayName()," GotoItem target is no longer in the world; saved without it");
    aiQueue.save(fout,owner);
    }
  AiQueue::saveLazy(aiQueueOverlay,fout,owner);

  const auto& rows = routineRows();
  fout.write(uint32_t(rows.size()));
  for(const auto& i : rows) {
    fout.write(i.start,i.end,i.callback,i.point,i.fallbackName);
    }
  }

void Npc::loadAiState(Serialize& fin) {
  fin.read(aniWaitTime);
  fin.read(waitTime,faiWaitTime);
  fin.read(outWaitTime);
  fin.read(reinterpret_cast<uint8_t&>(aiPolicy));
  fin.read(aiState.funcIni,aiState.funcLoop,aiState.funcEnd,aiState.sTime,aiState.eTime,aiState.started,aiState.loopNextTime);
  fin.read(aiPrevState);

  aiState.hint = aiState.funcIni.isValid() ? owner.rules().aiState(aiState.funcIni).name() : "";
  refreshAiStateStatus();

  aiQueue.load(fin,owner);
  AiQueue::loadLazy(aiQueueOverlay,fin,owner);

  uint32_t size=0;
  fin.read(size);
  if(size==0) {
    routines.reset();
    } else {
    std::vector<Routine> loaded(size);
    for(auto& i:loaded) {
      fin.read(i.start,i.end,i.callback,i.point);
      fin.read(i.fallbackName);
      }
    routines = owner.npcRoutineTables().intern(std::move(loaded));
    }
  }

void Npc::saveTrState(Serialize& fout) const {
  if(transformSpl!=nullptr) {
    fout.write(true);
    transformSpl->save(fout);
    } else {
    fout.write(false);
    }
  }

void Npc::loadTrState(Serialize& fin) {
  bool hasTr = false;
  fin.read(hasTr);
  if(hasTr)
    transformSpl.reset(new TransformBack(*this, fin));
  }

// Snapshot the time still owed by the scheduler, not its transient queues,
// animation buffers or Jolt handles. Retired NPCs cannot own live actions.
void WorldObjects::saveActorComponents(Serialize& out) const {
  out.setEntry("worlds/",out.worldName(),"/actors");
  out.write(uint16_t(1),simTickClock,uint32_t(npcArr.size()));
  const auto link=[&](const Npc* target) {
    // The save-scope index validates borrowed references before dereference.
    const auto slot=npcId(target);
    return slot<npcArr.size() ? npcArr[slot]->entityId().raw : uint64_t(0);
    };
  for(const auto& actor:npcArr)
    out.write(actor->entityId().raw,actor->pendingSimTick(),link(actor->currentOther),
              link(actor->currentVictim),link(actor->currentLookAtNpc),link(actor->currentTarget),
              link(actor->nearestEnemy));
  }

void WorldObjects::loadActorComponents(Serialize& in) {
  if(!in.setEntry("worlds/",in.worldName(),"/actors"))
    throw std::runtime_error("missing actor components");
  uint16_t version=0;
  uint32_t count=0;
  uint64_t clock=0;
  in.read(version,clock,count);
  if(version!=1 || count!=npcArr.size() || clock==UINT64_MAX)
    throw std::runtime_error("invalid actor component header");
  std::unordered_set<modkit::EntityId> seen;
  seen.reserve(count);
  const auto resolve=[&](modkit::EntityId id) {
    auto* actor=owner.activeActor(id);
    if(id && !actor)
      throw std::runtime_error("invalid actor link");
    return actor;
    };
  for(uint32_t i=0;i<count;++i) {
    modkit::EntityId id,other,victim,look,target,enemy;
    uint64_t pending=0;
    in.read(id.raw,pending,other.raw,victim.raw,look.raw,target.raw,enemy.raw);
    if(!id || !seen.insert(id).second || pending>clock)
      throw std::runtime_error("invalid actor state");
    auto& npc=*resolve(id);
    npc.simTick().pending=pending;
    npc.currentOther=resolve(other);
    npc.currentVictim=resolve(victim);
    npc.currentLookAtNpc=resolve(look);
    npc.currentTarget=resolve(target);
    npc.nearestEnemy=resolve(enemy);
    }
  simTickClock=clock;
  }
