#include "game/gamerules.h"
#include "game/worldstatestorage.h"
#include "worldobjects.h"

#include "world/bullet.h"
#include "camera.h"
#include "entitysimulation.h"
#include "frameprofile.h"
#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "game/herodeed.h"
#include "game/serialize.h"
#include "gameservices.h"
#include "loadprobe.h"
#include "modkit/contentregistry.h"
#include "physics/dynamicworld.h"
#include "physics/physicsnoise.h"
#include "residentdistrict.h"
#include "scenecomponents.h"
#include "settings.h"
#include "world.h"
#include "world/collisionzone.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/itemtorchburning.h"
#include "world/objects/npc.h"
#include "world/objects/placedobject.h"
#include "world/simhooks.h"
#include "world/triggers/abstracttrigger.h"
#include "world/triggers/movetrigger.h"
#include "world/triggers/triggerworldstart.h"

#include <Tempest/Log>
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Tempest;

WorldObjects::WorldObjects(World& owner):owner(owner),scene(std::make_unique<SceneComponents>(owner)){
  npcNear.reserve(512);
  statusEffects.setFlagSink([](Npc* npc, bool hasAny) {
    if(npc!=nullptr)
      npc->setHasStatusEffects(hasAny);
    });
  statusEffects.setTickSink([](Npc* npc, int32_t hpDelta, int32_t manaDelta, Npc*) {
    if(npc==nullptr || npc->isDead())
      return;
    if(hpDelta!=0) {
      if(hpDelta>0) {
        const int32_t cur = npc->attribute(ATR_HITPOINTS);
        const int32_t max = npc->attribute(ATR_HITPOINTSMAX);
        if(cur<max)
          npc->changeAttribute(ATR_HITPOINTS,std::min(hpDelta,max-cur),false);
        } else {
        npc->changeAttribute(ATR_HITPOINTS,hpDelta,false);
        }
      }
    if(manaDelta!=0) {
      if(manaDelta>0) {
        const int32_t cur = npc->attribute(ATR_MANA);
        const int32_t max = npc->attribute(ATR_MANAMAX);
        if(cur<max)
          npc->changeAttribute(ATR_MANA,std::min(manaDelta,max-cur),false);
        } else {
        npc->changeAttribute(ATR_MANA,manaDelta,false);
        }
      }
    });
  }

WorldObjects::~WorldObjects() {
  assert(activeSaveMobsiIndex==nullptr);
  activeSaveMobsiIndex = nullptr;
  assert(activeSaveItemRecordIndex==nullptr);
  activeSaveItemRecordIndex = nullptr;
  for(auto& i:npcArr) {
    if(i) {
      i->inNpcArr = false;
      i->nativePoseSlot = uint32_t(-1);
      i->ragdollPrepareIdx = uint32_t(-1);
      i->worldItemRefIdx = uint32_t(-1);
      i->deadNpcIdx = uint32_t(-1);
      i->deferredAnimIdx = uint32_t(-1);
      i->deferredAnimPendingChange.store(false,std::memory_order_relaxed);
      }
    }
  nativePoseIndices.clear();
  poseDispatchDirty = true;
  nativePoseOrderDirty = false;
  ragdollPrepareNpcs.clear();
  ragdollPrepareScratch.clear();
  ragdollSyncScratch.clear();
  ragdollPrepareOrderDirty = false;
  activeRagdollsOrderDirty = false;
  ragdollPreparePolicyStamp = ~uint32_t(0);
  lastRagdollPrepareVisitedCount = 0;
  npcValidSet.clear();
  npcInstanceIndex.clear();
  itemInstanceIndex.clear();
  interactiveValidSet.clear();
  chestPlacementIndex.clear();
  interactivesByTag.clear();
  containerIndex.clear();
  containerQueryProbe = nullptr;
  for(Item* it:unenabledNonPlacedItems) {
    if(it!=nullptr)
      it->unenabledSlot = uint32_t(-1);
    }
  unenabledNonPlacedItems.clear();
  worldItemRefNpcs.clear();
  deadNpcArr.clear();
  deferredAnimations.clear();
  deferredAnimChanges.clear();
  deferredSyncScratch.clear();
  deferredSyncOrderProbe = nullptr;
  nearSpatial.clear();
  nearSpatialDirty = true;
  nearestQueryProbe = nullptr;
  clearNpcTrackingSets();
  statusEffects.clear();
  simScheduler.clear();
  eventBus.clear();
  destroyFarIdle();
  for(const auto& entry:farStrikes.entries()) {
    Npc* npc = entry.payload;
    if(npc->farOpponent)
      npc->farOpponent->farAttackers = 0;
    npc->farOpponent=nullptr; // NPC destructors can wake their activity during world teardown.
    npc->farStrikeHandle=IndexedDeadlineHeap<uint64_t,Npc*,uint64_t>::InvalidHandle;
    }
  }

void WorldObjects::load(Serialize &fin) {
  // The item array and interactive indices describe the complete loaded tree.
  // The number and order of installed regions must match the saved tree.
  if(fin.setEntry("worlds/",fin.worldName(),"/regional-vobs")!=hasNeighbourObjects)
    throw std::runtime_error("Saved object layout does not match the loaded regions");
  if(hasNeighbourObjects) {
    uint8_t layout=0;
    fin.read(layout);
    if(layout!=owner.regionalSave().layout())
      throw std::runtime_error("Regional save requires the same navigation, NPC and story layout");
    }
  bullets.clear();
  statusEffects.clear();
  simScheduler.clear();
  wakeAllFarIdle();
  destroyFarIdle();
  while(!farStrikes.empty())
    stopFarFight(*farStrikes.top().payload);
  farFightView.reset();
  {
  uint16_t v = 0;
  if(!fin.setEntry("worlds/",fin.worldName(),"/version"))
    throw std::runtime_error("Missing world save version");
  fin.read(v);
  if(v!=Serialize::Current)
    throw std::runtime_error("Unsupported world save version");
  }
  for(auto& source:placedItems) {
    source.item=nullptr;
    source.cellSlot=uint32_t(-1);
    source.dynamicSlot=uint32_t(-1);
    }
  placedDynamicItems.clear();
  placedItemCells.clear();
  placedItemCellsDirty = true;
  itemArr.clear();
  itemInstanceIndex.clear();
  invalidateSaveItemRecordIndex();
  unenabledNonPlacedItems.clear();
  interactivesByTag.invalidate();
  items.clear();
  interactions.invalidate();
  npcByEntityId.clear();
  itemByEntityId.clear();

  uint32_t sz = fin.directorySize("worlds/",fin.worldName(),"/npc/");
  invalidateNpcOrder();
  for(auto& i:npcArr) {
    if(i) {
      i->inNpcArr = false;
      i->nativePoseSlot = uint32_t(-1);
      i->ragdollPrepareIdx = uint32_t(-1);
      i->worldItemRefIdx = uint32_t(-1);
      i->deadNpcIdx = uint32_t(-1);
      i->deferredAnimIdx = uint32_t(-1);
      i->deferredAnimPendingChange.store(false,std::memory_order_relaxed);
      }
    }
  nativePoseIndices.clear();
  poseDispatchDirty = true;
  nativePoseOrderDirty = false;
  ragdollPrepareNpcs.clear();
  ragdollPrepareScratch.clear();
  ragdollSyncScratch.clear();
  ragdollPrepareOrderDirty = false;
  activeRagdollsOrderDirty = false;
  ragdollPreparePolicyStamp = ~uint32_t(0);
  lastRagdollPrepareVisitedCount = 0;
  npcValidSet.clear();
  npcInstanceIndex.clear();
  worldItemRefNpcs.clear();
  deadNpcArr.clear();
  lastItemRemovedVisitedCount = 0;
  deferredAnimations.clear();
  deferredAnimChanges.clear();
  deferredSyncScratch.clear();
  clearNpcTrackingSets();
  nextNpcOrderSeq = 0;
  npcArr.resize(sz);
  for(size_t i=0; i<sz; ++i) {
    npcArr[i] = std::make_unique<Npc>(owner,size_t(-1),"");
    npcArr[i]->inNpcArr = true;
    npcArr[i]->npcOrderSeq = uint64_t(i);
    }
  nextNpcOrderSeq = uint64_t(sz);
  for(size_t i=0; i<npcArr.size(); ++i) {
    npcArr[i]->load(fin,i,"/npc/");
    }
  npcValidSet.invalidate();
  npcInstanceIndex.invalidate();

  sz = fin.directorySize("worlds/",fin.worldName(),"/npc_invalid/");
  npcInvalid.resize(sz);
  for(size_t i=0; i<npcInvalid.size(); ++i)
    npcInvalid[i] = std::make_unique<Npc>(owner,size_t(-1),"");
  for(size_t i=0; i<npcInvalid.size(); ++i) {
    npcInvalid[i]->load(fin,i,"/npc_invalid/");
    npcInvalid[i]->suspendRagdoll();
    npcInvalid[i]->suspendLogicalBodyState();
    }

  fin.setEntry("worlds/",fin.worldName(),"/items");
  fin.read(sz);
  const auto burningTorch=owner.rules().findSymbolIndex("ItLsTorchburning");
  for(size_t i=0; i<sz; ++i) {
    auto it = std::make_unique<Item>(owner,fin,Item::T_World);
    if(burningTorch!=size_t(-1) && it->clsId()==burningTorch)
      it=std::make_unique<ItemTorchBurning>(std::move(*it));
    assert(itemArr.size() < size_t(uint32_t(-1)));
    itemArr.emplace_back(std::move(it));
    itemArr.back()->itemArrIdx = uint32_t(itemArr.size()-1);
    itemArr.back()->inWorldItems = true;
    items.add(itemArr.back().get());
    }
  itemInstanceIndex.invalidate();
  invalidateSaveItemRecordIndex();

  loadEntityIds(fin);
  loadActorComponents(fin);
  loadPlacedItems(fin);
  unenabledNonPlacedItems.clear();
  for(auto& it:itemArr) {
    it->unenabledSlot = uint32_t(-1);
    if(!it->isPlacedItem() && !it->isDynamic())
      trackUnenabledNonPlacedItem(*it);
    }

  WorldEntities::loadMechanisms(fin,owner.components().mechanisms());
  for(auto& i:placedObjects)
    if(i->persistent()) i->load(fin);
  scene->load(fin);
  loadItemPhysics(fin);
  mobStateIndex.invalidate();
  interactions.invalidate();
  containerIndex.invalidate();

  routines.clear();
  const auto loadRoutines=[&](bool neighbour,bool addon=false) {
    fin.read(sz);
    for(uint32_t j=0;j<sz;++j) {
      auto& routine=routines.emplace_back();
      routine.neighbour=neighbour;
      routine.addon=addon;
      routine.load(fin);
      }
    };
  fin.setEntry("worlds/",fin.worldName(),"/routines");
  loadRoutines(false);
  if(hasNeighbourObjects) {
    if(!fin.setEntry("worlds/",fin.worldName(),"/regional-routines"))
      throw std::runtime_error("Missing regional object routines");
    loadRoutines(true);
    }
  if(owner.hasJoinedAddon()) {
    if(!fin.setEntry("worlds/",fin.worldName(),"/addon-routines"))
      throw std::runtime_error("Missing addon object routines");
    loadRoutines(true,true);
    }
  mobRoutinesDirty = true;

  for(auto& i:interactiveObj)
    i->postValidate();
  for(auto& i:npcArr) {
    i->postValidate();
    if(i->hasDeferredAnimation())
      applyDeferredAnimationState(*i);
    }
  loadFarFights(fin);
  if(fin.setEntry("worlds/",fin.worldName(),"/projectiles")) {
    uint16_t version=0;
    uint32_t count=0;
    fin.read(version,count);
    if(version!=2 || count>65536)
      throw std::runtime_error("Invalid projectile header");
    for(uint32_t i=0;i<count;++i) {
      if(bullets.emplace_back(owner,fin).isFinished())
        bullets.pop_back();
      }
    }
  loadStatusEffects(fin);
  }

void WorldObjects::save(Serialize &fout) {
  SaveMobsiIndexScope saveMobsiIndex(*this);
  SaveItemRecordIndexScope saveItemRecordIndex(*this);
  if(hasNeighbourObjects) {
    fout.setEntry("worlds/",fout.worldName(),"/regional-vobs");
    fout.write(owner.regionalSave().layout());
    }
  saveFarFights(fout);
  if(owner.npcPhysicsStreaming() && !bullets.empty()) {
    fout.setEntry("worlds/",fout.worldName(),"/projectiles");
    const auto count=std::count_if(bullets.begin(),bullets.end(),[](const Bullet& b){return !b.isFinished();});
    fout.write(uint16_t(2),uint32_t(count));
    for(auto& bullet:bullets)
      if(!bullet.isFinished())
        bullet.save(fout);
    }
  fout.setEntry("worlds/",fout.worldName(),"/version");
  fout.write(Serialize::Current);

  for(size_t i=0; i<npcArr.size(); ++i)
    npcArr[i]->save(fout,i,"/npc/");
  for(size_t i=0; i<npcInvalid.size(); ++i)
    npcInvalid[i]->save(fout,i,"/npc_invalid/");

  fout.setEntry("worlds/",fout.worldName(),"/items");
  fout.write(uint32_t(itemArr.size()));
  for(auto& i:itemArr)
    i->save(fout);
  saveItemPhysics(fout);

  WorldEntities::saveMechanisms(fout,owner.components().mechanisms());
  fout.setEntry("worlds/",fout.worldName(),"/mobsi");
  for(auto& i:placedObjects)
    if(i->persistent()) i->save(fout);

  scene->save(fout);
  owner.components().saveSession(fout);

  // Keep the original routine format and give each region its own entry.
  const auto saveRoutines=[&](bool neighbour,bool addon=false) {
    const auto belongs=[&](const MobStates& r) { return r.neighbour==neighbour && r.addon==addon; };
    fout.write(uint32_t(std::count_if(routines.begin(),routines.end(),belongs)));
    for(auto& i:routines)
      if(belongs(i)) i.save(fout);
    };
  fout.setEntry("worlds/",fout.worldName(),"/routines");
  saveRoutines(false);
  if(hasNeighbourObjects) {
    fout.setEntry("worlds/",fout.worldName(),"/regional-routines");
    saveRoutines(true);
    }
  if(owner.hasJoinedAddon()) {
    fout.setEntry("worlds/",fout.worldName(),"/addon-routines");
    saveRoutines(true,true);
    }

  saveEntityIds(fout);
  saveActorComponents(fout);
  saveStatusEffects(fout);
  }

// Keep the training/arena dependencies in this translation unit, as for the animation tail.
bool WorldObjects::keepsFullSimulation(const Npc& npc) {
  return SimHooks::navDemosFullSimulation(npc) || SimHooks::arenaIsActor(npc);
  }

bool WorldObjects::npcSimulationFixtureActive() {
  return SimHooks::navDemosHasFullSimulationActors() || SimHooks::arenaEnabled();
  }

bool WorldObjects::isFrozenWorld() {
  return SimHooks::arenaFrozenWorld();
  }

bool WorldObjects::keepsNearPolicy(const Npc& npc) {
  return SimHooks::navDemosFullSimulation(npc);
  }

void WorldObjects::tick(uint64_t dt, uint64_t dtPlayer) {
  owner.prepareSocietyTick(dt);
  updateSimTiers(true);
  reservations.tick();
  const auto& logic = NpcLogicAudit::stats();
  const uint64_t logicBefore[] = {logic.ticks,logic.bodyMismatch,logic.weaponMismatch,
                                 logic.early,logic.late,logic.events,logic.eventMismatch,
                                 logic.waitEarly,logic.waitLate,logic.reanchoredCount(),logic.bodySamples,logic.weaponSamples};
  tickPlacedItems();
  auto& passive=passivePerc;
  passive.clear();
  passive.swap(sndPerc);

  auto       camera  = GameHost::inst().sessionCamera(owner.gameSession());
  const bool freeCam = (camera!=nullptr && camera->isFree());
  const auto pl      = owner.player();
  // Body training with a frozen world: other NPCs (but the hero) and interactive objects stand still.
  const bool frozen  = SimHooks::arenaFrozenWorld();
  tickFarFights(frozen);
  tickNpcs(dt,dtPlayer,pl,freeCam,frozen);
  FrameProfile::add(FrameProfile::Amount::NpcLogicSamples,logic.ticks-logicBefore[0]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicBodyMismatch,logic.bodyMismatch-logicBefore[1]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWeaponMismatch,logic.weaponMismatch-logicBefore[2]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicEarly,logic.early-logicBefore[3]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicLate,logic.late-logicBefore[4]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicEvents,logic.events-logicBefore[5]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicEventMismatch,logic.eventMismatch-logicBefore[6]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWaitEarly,logic.waitEarly-logicBefore[7]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWaitLate,logic.waitLate-logicBefore[8]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicReanchored,logic.reanchoredCount()-logicBefore[9]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicBodySamples,logic.bodySamples-logicBefore[10]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWeaponSamples,logic.weaponSamples-logicBefore[11]);

  tickMobRoutines();
  simScheduler.advanceSim(owner.tickCount());
  simScheduler.advanceGameTime(owner.time().toInt());

  {
  FrameProfile::Scope timing(FrameProfile::Zone::CollisionZones);
  collisionZn.erase(std::remove_if(collisionZn.begin(), collisionZn.end(), [](CollisionZone* b){
    return b==nullptr;
    }), collisionZn.end());

  for(CollisionZone* z:collisionZn)
    z->tick(dt);
  }

  {
  FrameProfile::Scope timing(FrameProfile::Zone::InteractiveTick);
  if(!frozen) {
    bool added = false;
    if(hasPendingWakeTick.load(std::memory_order_acquire)) {
      std::lock_guard guard(interactiveWakeLock);
      if(!pendingWakeTick.empty()) {
        activeTickInteractives.insert(activeTickInteractives.end(),pendingWakeTick.begin(),pendingWakeTick.end());
        pendingWakeTick.clear();
        added = true;
        }
      hasPendingWakeTick.store(false,std::memory_order_release);
      }
    if(added && activeTickInteractives.size()>1) {
      std::sort(activeTickInteractives.begin(),activeTickInteractives.end(),[](const Interactive* a,const Interactive* b){
        return a->interactiveOrderIndex<b->interactiveOrderIndex;
        });
      }
    uint64_t ticked = 0;
    const size_t n = activeTickInteractives.size();
    for(size_t idx=0; idx<n; ++idx) {
      auto* i = activeTickInteractives[idx];
      if(i->isParked()) {
        i->tick(dt);
        continue;
        }
      ++ticked;
      i->tick(dt);
      }
    size_t write = 0;
    for(size_t idx=0; idx<activeTickInteractives.size(); ++idx) {
      auto* i = activeTickInteractives[idx];
      if(i->isParked()) {
        i->inActiveTick.store(false,std::memory_order_release);
        if(!i->isParked() && !i->inActiveTick.exchange(true,std::memory_order_acq_rel))
          activeTickInteractives[write++] = i;
        continue;
        }
      activeTickInteractives[write++] = i;
      }
    activeTickInteractives.resize(write);
    const uint64_t parked = interactiveObj.size()>ticked ? uint64_t(interactiveObj.size())-ticked : 0;
    FrameProfile::add(FrameProfile::Amount::InteractiveParked,parked);
    }
  }

  {
  FrameProfile::Scope timing(FrameProfile::Zone::TriggersTick);
  // A tick can stop its own mover. Freeze membership before any callback.
  tickingTriggers=triggersTk;
  for(auto id:tickingTriggers)
    if(triggers[id]->hasTicksEnabled()) triggers[id]->tick(dt);

  tickTriggers(dt);
  }

  if(!frozen)
    for(auto& b:bullets)
      if(!b.isFinished())
        b.updateStreaming(npcPhysicsCenters,dt);
  bullets.remove_if([](Bullet& b){
    return b.isFinished();
    });

  for(size_t i=0; i<effects.size();) {
    if(effects[i].timeUntil<owner.tickCount()) {
      effects[i].eff.setActive(false);
      effects[i] = std::move(effects.back());
      effects.pop_back();
      } else {
      effects[i].eff.tick(dt);
      ++i;
      }
    }

  const auto cpos = camera!=nullptr ? camera->originLwc() : Vec3();
  updateNpcPolicies(pl,pl!=nullptr ? pl->position() : cpos);
  { FrameProfile::Scope timing(FrameProfile::Zone::NpcTickNear); tickNear(dt); }

  if(!owner.hasPlayers() && camera)
    return;

  FrameProfile::Scope perception(FrameProfile::Zone::NpcPerception);
  {
    NpcNearIterGuard nearGuard(*this);
    for(Npc* ptr:npcNear) {
      if(isPendingNpcNearErase(ptr))
        continue;
      Npc& i = *ptr;
      if(i.isPlayer() || i.isDead())
        continue;

      const uint64_t percNextTime = i.percNextTime();
      if(percNextTime<=owner.tickCount()) {
        periodicPerceptionProcess(i);
        if(isPendingNpcNearErase(ptr))
          continue;
        }

      if(i.processPolicy()==NpcProcessPolicy::AiNormal) {
        for(auto& r:passive) {
          passivePerceptionProcess(r, i);
          if(isPendingNpcNearErase(ptr))
            break;
          }
        }
      }
  }
  for(auto& r:passive)
    if(r.deed!=nullptr)
      GameHost::inst().emitHeroDeed(*r.deed);
  passive.clear();
  }

void WorldObjects::registerNpcEntity(Npc& npc) {
  if(!npc.entityId().valid())
    npc.setEntityId(owner.allocEntityId()); else
    owner.observeEntityId(npc.entityId());
  auto [it,inserted]=npcByEntityId.emplace(npc.entityId().raw,&npc);
  if(!inserted && it->second!=&npc)
    throw std::invalid_argument("duplicate NPC entity");
  }

void WorldObjects::unregisterNpcEntity(const Npc& npc) {
  if(!npc.entityId().valid())
    return;
  auto it = npcByEntityId.find(npc.entityId().raw);
  if(it!=npcByEntityId.end() && it->second==&npc)
    npcByEntityId.erase(it);
  }

void WorldObjects::registerInteractiveEntity(Interactive& obj) {
  if(!obj.entityId().valid())
    obj.setEntityId(owner.allocEntityId()); else
    owner.observeEntityId(obj.entityId());
  mobsiByEntityId[obj.entityId().raw] = &obj;
  if(obj.logic && (obj.isDoor() || obj.logic->interaction->type==WorldEntities::Interaction::Switch))
    owner.components().bindInteraction(owner.regionalTarget(obj.vobNameStr(),obj.fromNeighbour(),obj.fromAddon()),obj.entityId());
  }

void WorldObjects::registerItemEntity(Item& item) {
  if(!item.entityId().valid())
    item.setEntityId(owner.allocEntityId()); else
    owner.observeEntityId(item.entityId());
  if(!itemByEntityId.emplace(item.entityId().raw,&item).second)
    throw std::runtime_error("Duplicate world item entity");
  item.bindPhysicsEntity();
  }

void WorldObjects::unregisterItemEntity(const Item& item) {
  if(!item.entityId().valid())
    return;
  auto it = itemByEntityId.find(item.entityId().raw);
  if(it!=itemByEntityId.end() && it->second==&item)
    itemByEntityId.erase(it);
  }

Npc* WorldObjects::findNpcByEntityId(modkit::EntityId id) const {
  if(!id.valid())
    return nullptr;
  auto it = npcByEntityId.find(id.raw);
  return it==npcByEntityId.end() ? nullptr : it->second;
  }

Interactive* WorldObjects::findInteractiveByEntityId(modkit::EntityId id) const {
  if(!id.valid())
    return nullptr;
  auto it = mobsiByEntityId.find(id.raw);
  return it==mobsiByEntityId.end() ? nullptr : it->second;
  }

Item* WorldObjects::findItemByEntityId(modkit::EntityId id) const {
  if(!id.valid())
    return nullptr;
  auto it = itemByEntityId.find(id.raw);
  return it==itemByEntityId.end() ? nullptr : it->second;
  }

static constexpr uint32_t EntityIdsMagic  = 0x31444945u; // "EID1"
static constexpr uint16_t EntityIdsSchema = 1;

std::vector<std::string> WorldObjects::savedInteractives(SaveArchive& archive, const std::string& entry) {
  if(!archive.setEntry(entry))
    throw std::runtime_error("Missing world entity ids");
  uint32_t magic=0, count=0;
  uint16_t schema=0;
  archive.read(magic,schema);
  if(magic!=EntityIdsMagic || schema!=EntityIdsSchema)
    throw std::runtime_error("Invalid world entity id header");
  modkit::EntityId id;
  for(int list=0;list<3;++list) { // npcArr, npcInvalid, itemArr
    archive.read(count);
    for(;count>0;--count)
      archive.read(id.raw);
    }
  std::vector<std::string> keys;
  archive.read(count);
  for(;count>0;--count)
    archive.read(keys.emplace_back(),id.raw);
  return keys;
  }

void WorldObjects::saveEntityIds(Serialize& fout) const {
  fout.setEntry("worlds/",fout.worldName(),"/entity-ids");
  fout.write(EntityIdsMagic,EntityIdsSchema);
  fout.write(uint32_t(npcArr.size()));
  for(const auto& n:npcArr)
    fout.write(n->entityId().raw);
  fout.write(uint32_t(npcInvalid.size()));
  for(const auto& n:npcInvalid)
    fout.write(n->entityId().raw);
  fout.write(uint32_t(itemArr.size()));
  for(const auto& it:itemArr)
    fout.write(it->entityId().raw);
  fout.write(uint32_t(interactiveObj.size()));
  for(const auto* m:interactiveObj)
    fout.write(m->placementKey().path,m->entityId().raw);
  }

void WorldObjects::loadEntityIds(Serialize& fin) {
  npcByEntityId.clear();
  itemByEntityId.clear();
  mobsiByEntityId.clear();
  owner.components().resetInteractions();

  if(!fin.setEntry("worlds/",fin.worldName(),"/entity-ids"))
    throw std::runtime_error("Missing world entity ids");
  uint32_t magic=0;
  uint16_t schema=0;
  fin.read(magic,schema);
  if(magic!=EntityIdsMagic || schema!=EntityIdsSchema)
    throw std::runtime_error("Invalid world entity id header");

  const auto checkCount=[&](size_t expected) {
    uint32_t count=0;
    fin.read(count);
    if(count!=expected)
      throw std::runtime_error("World entity count mismatch");
    };
  const auto readId=[&]() {
    modkit::EntityId id;
    fin.read(id.raw);
    if(!id.valid())
      throw std::runtime_error("Invalid world entity id");
    return id;
    };
  const auto loadIds=[&](auto& entities) {
    checkCount(entities.size());
    for(auto& entity:entities)
      entity->setEntityId(readId());
    };
  loadIds(npcArr);
  loadIds(npcInvalid);
  loadIds(itemArr);
  checkCount(interactiveObj.size());
  for(auto* obj:interactiveObj) {
    std::string key;
    fin.read(key);
    if(key!=obj->placementKey().path)
      throw std::runtime_error("Interactive placement mismatch");
    obj->setEntityId(readId());
    }

  for(auto& n:npcArr)
    registerNpcEntity(*n);
  for(auto& n:npcInvalid)
    registerNpcEntity(*n);
  for(auto& it:itemArr)
    registerItemEntity(*it);
  for(auto* m:interactiveObj)
    registerInteractiveEntity(*m);
  interactions.invalidate();
  containerIndex.invalidate();
  }

void WorldObjects::appendNpcToArr(std::unique_ptr<Npc>&& owned) {
  Npc* npc = owned.get();
  const size_t idx = npcArr.size();
  assert(idx < size_t(uint32_t(-1)));
  const bool preservesSort = (idx==0) || (npcArr.back()->handle().id <= npc->handle().id);
  npc->inNpcArr = true;
  npc->npcOrderSeq = nextNpcOrderSeq++;
  npcArr.emplace_back(std::move(owned));
  ++npcOrderGeneration;
  ++npcCellChangeSeq;
  if(npc->processPolicy()==NpcProcessPolicy::Player)
    heroCache = nullptr;
  if(!preservesSort)
    npcSortDirty = true;
  if(npc->hasSimTier())
    npcTiersRebuild = true;
  npcValidSet.insert(npc,uint32_t(idx),npcArr.size());
  npcInstanceIndex.onAppend(npc->instanceSymbol(),npc);

  const size_t words = (npcArr.size()+63u)/64u;
  if(!npcDispatchDirty) {
    npc->societyDispatchIndex = uint32_t(idx);
    npcSpatial.push_back(npc->position(),npc->instanceSymbol(),bool(npc->walkInterval));
    if(words>nativeNpcMask.size()) {
      nativeNpcMask.resize(words,0);
      walkIntervalMask.resize(words,0);
      walkFrozenMask.resize(words,0);
      }
    if(idlePeriod!=0 && !idleCadenceInvalid && words>idleParked.size())
      idleCadenceInvalid = true;
    const size_t   word = idx/64u;
    const uint64_t bit  = uint64_t(1)<<(idx%64u);
    if(!npc->societySleeping && !npc->walkInterval && !npc->farOpponent)
      nativeNpcMask[word] |= bit;
    if(npc->walkInterval) {
      walkIntervalMask[word] |= bit;
      if(npc->physic.isWalkFrozen())
        walkFrozenMask[word] |= bit;
      }
    if(!poseDispatchDirty) {
      if(nativePoseIterDepth>0) {
        poseDispatchDirty = true;
        nativePoseOrderDirty = false;
        } else if(!npc->societyPoseSuspended && !npc->farOpponent) {
        npc->nativePoseSlot = uint32_t(nativePoseIndices.size());
        nativePoseIndices.push_back(idx);
        } else {
        npc->nativePoseSlot = uint32_t(-1);
        }
      }
    } else if(idlePeriod!=0 && !idleCadenceInvalid && words>idleParked.size()) {
    idleCadenceInvalid = true;
    }

  if(!npcCellsDirty) {
    updateNpcCell(*npc);
    noteNpcPolicyChange(*npc);
    }

  noteNpcRagdollPrepare(*npc);
  npc->syncWorldItemRefTracking();
  syncDeadNpc(*npc);
  if(npc->hasDeferredAnimation())
    applyDeferredAnimationState(*npc);
  }

Npc* WorldObjects::addNpc(size_t npcInstance, std::string_view at) {
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Npc);
  LoadProbe::Startup::Scope::bytes(LoadProbe::Startup::Npc,sizeof(Npc));
  Npc* npc = new Npc(owner,npcInstance,at);
  if(auto pos = npc->currentTaPoint()) {
    if(pos->isLocked()) {
      auto p = owner.findNextPoint(*pos);
      if(p!=nullptr)
        pos = p;
      }
    npc->setPosition  (pos->position() );
    npc->setDirection (pos->direction());
    npc->attachToPoint(pos);
    npc->updateTransform();
    owner.rules().invokeRefreshAtInsert(*npc);
    appendNpcToArr(std::unique_ptr<Npc>(npc));
    } else {
    const auto sym = owner.rules().symbolName(npcInstance);
    Log::e("addNpc: ", npcInstance, " (", (sym.empty() ? std::string_view("nullptr") : sym ), ") has invalid spawnpoint (", at, ")");
    auto& point = owner.deadPoint();
    npc->attachToPoint(nullptr);
    npc->setPosition(point.position());
    npc->updateTransform();
    npc->suspendLogicalBodyState();
    npcInvalid.emplace_back(npc);
    }

  registerNpcEntity(*npc);
  return npc;
  }

Npc* WorldObjects::addNpc(size_t npcInstance, const Vec3& pos) {
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Npc);
  LoadProbe::Startup::Scope::bytes(LoadProbe::Startup::Npc,sizeof(Npc));
  auto point = owner.findWayPoint(pos);
  if(point==nullptr) {
    point = owner.findFreePoint(pos, "");
    }

  auto pstr  = point==nullptr ? "" : point->name; // vanilla assign some point to all npc's
  Npc* npc   = new Npc(owner,npcInstance,pstr);
  npc->setPosition  (pos.x,pos.y,pos.z);
  npc->updateTransform();
  owner.rules().invokeRefreshAtInsert(*npc);

  appendNpcToArr(std::unique_ptr<Npc>(npc));
  registerNpcEntity(*npc);
  return npc;
  }

Npc* WorldObjects::insertPlayer(std::unique_ptr<Npc> &&npc, std::string_view at) {
  auto pos = owner.findPoint(at);
  if(pos==nullptr) {
    Log::e("insertPlayer: invalid waypoint, using fallback");
    // freemine.zen
    pos = &owner.startPoint();
    }

  if(pos->isLocked()) {
    auto p = owner.findNextPoint(*pos);
    if(p)
      pos=p;
    }
  npc->setPosition  (pos->groundPos  );
  npc->setDirection (pos->direction());
  npc->attachToPoint(pos);
  npc->updateTransform();
  invalidateNpcOrder();
  npc->inNpcArr = true;
  npc->npcOrderSeq = nextNpcOrderSeq++;
  npcArr.emplace_back(std::move(npc));
  Npc* raw = npcArr.back().get();
  noteNpcRagdollPrepare(*raw);
  raw->syncWorldItemRefTracking();
  syncDeadNpc(*raw);
  if(raw->hasDeferredAnimation())
    applyDeferredAnimationState(*raw);
  registerNpcEntity(*raw);
  return raw;
  }

std::unique_ptr<Npc> WorldObjects::takeNpc(const Npc* ptr) {
  if(ptr==nullptr)
    return nullptr;
  size_t idx = size_t(-1);
  if(!npcValidSet.dirty && !npcValidSet.slots.empty()) {
    const uint32_t slot = npcValidSet.find(ptr);
    if(slot==NpcPtrIndex::EmptySlot)
      return nullptr;
    assert(size_t(slot)<npcArr.size() && npcArr[slot].get()==ptr);
    idx = size_t(slot);
    } else {
    for(size_t i=0; i<npcArr.size(); ++i) {
      if(npcArr[i].get()==ptr) {
        idx = i;
        break;
        }
      }
    if(idx==size_t(-1))
      return nullptr;
    }

  auto& npc = *npcArr[idx];
  if(owner.player()==ptr && owner.transfer.phase!=World::Transfer::Idle)
    return nullptr;
  if(auto* district=owner.residentDistrict())
    district->forget(npc);
  npc.wakeSociety();
  if(npc.walkInterval)
    finishWalkInterval(npc);
  npc.suspendRagdoll();

  if(idx>=npcArr.size() || npcArr[idx].get()!=ptr) {
    idx = size_t(-1);
    for(size_t i=0; i<npcArr.size(); ++i) {
      if(npcArr[i].get()==ptr) {
        idx = i;
        break;
        }
      }
    if(idx==size_t(-1))
      return nullptr;
    }

  const bool isLast = (idx+1u == npcArr.size());
  if(isLast && idlePeriod!=0 && !idleCadenceInvalid && !npcDispatchDirty &&
     npc.societyDispatchIndex==idx && (idx/64u)<idleParked.size()) {
    if(npc.simTick().idleParked)
      unparkIdleNpc(npc,simTickClock);
    const size_t   word = idx/64u;
    const uint64_t bit  = uint64_t(1)<<(idx%64u);
    idleReady[word] &= ~bit;
    idleUrgent[word].fetch_and(~bit,std::memory_order_relaxed);
    } else {
    npc.simTick().pending = npc.pendingSimTick();
    npc.simTick().idleParked = false;
    if(idlePeriod!=0)
      idleCadenceInvalid = true;
    }

  removeNpcFromTrackingSets(npc);
  npc.setAnimationLodTargeted(false);
  std::erase(animLodPinned,&npc);
  noteNpcRagdoll(npc,false);
  noteNpcMeleeWindow(npc,false);
  if(heroCache==&npc)
    heroCache = nullptr;
  if(npcTierHero==&npc) {
    npcTierHero = nullptr;
    npcTiersRebuild = true;
    }
  if(npcPolicyHero==&npc) {
    npcPolicyHero = nullptr;
    npcPoliciesRebuild = true;
    }
  if(bodyCheckHero==&npc) {
    bodyCheckHero = nullptr;
    bodyCheckDirty = true;
    }
  if(simTierBodyHero==&npc) {
    simTierBodyHero = nullptr;
    simTierBodyValid = false;
    }
  if(!npcTiersRebuild && npc.hasSimTier()) {
    if(npc.simTier()==NpcSimTier::Full && simTiers.full>0)
      --simTiers.full;
    else if(npc.simTier()==NpcSimTier::Simplified && simTiers.simplified>0)
      --simTiers.simplified;
    }
  owner.forgetPlayer(npc);
  npc.inNpcArr = false;
  removeNpcRagdollPrepare(npc);
  npc.syncWorldItemRefTracking();
  syncDeadNpc(npc);
  removeDeferredAnimation(npc);
  ++npcOrderGeneration;
  ++npcCellChangeSeq;
  cachedLatePoses.clear();
  latePosesDirty = true;

  std::unique_ptr<Npc> ret;
  if(isLast) {
    if(!npcDispatchDirty) {
      if(!poseDispatchDirty) {
        if(nativePoseIterDepth>0) {
          poseDispatchDirty = true;
          nativePoseOrderDirty = false;
          } else if(npc.nativePoseSlot!=uint32_t(-1)) {
          const size_t slot = size_t(npc.nativePoseSlot);
          if(slot<nativePoseIndices.size() && nativePoseIndices[slot]==idx) {
            const size_t last = nativePoseIndices.size()-1u;
            if(slot!=last) {
              const size_t movedIdx = nativePoseIndices[last];
              nativePoseIndices[slot] = movedIdx;
              npcArr[movedIdx]->nativePoseSlot = uint32_t(slot);
              nativePoseOrderDirty = true;
              }
            nativePoseIndices.pop_back();
            } else {
            poseDispatchDirty = true;
            nativePoseOrderDirty = false;
            }
          }
        }
      const size_t   word     = idx/64u;
      const uint64_t bit      = uint64_t(1)<<(idx%64u);
      const size_t   newWords = (idx+63u)/64u;
      nativeNpcMask[word] &= ~bit;
      walkIntervalMask[word] &= ~bit;
      walkFrozenMask[word] &= ~bit;
      nativeNpcMask.resize(newWords);
      walkIntervalMask.resize(newWords);
      walkFrozenMask.resize(newWords);
      npcSpatial.pop_back();
      }
    npc.societyDispatchIndex = uint32_t(-1);
    npc.nativePoseSlot = uint32_t(-1);
    ret = std::move(npcArr.back());
    npcArr.pop_back();
    npcValidSet.erase(ptr,npcArr.size());
    npcInstanceIndex.onPopTail(ret->instanceSymbol(),ptr);
    } else {
    clearWalkIntervals();
    npcDispatchDirty = true;
    poseDispatchDirty = true;
    nativePoseOrderDirty = false;
    idleCadenceInvalid = true;
    npc.societyDispatchIndex = uint32_t(-1);
    npc.nativePoseSlot = uint32_t(-1);
    ret = std::move(npcArr[idx]);
    npcArr.erase(npcArr.begin() + static_cast<std::ptrdiff_t>(idx));
    npcInstanceIndex.onErase(ret->instanceSymbol(),ptr);
    constexpr size_t MaxIncrementalShift = 64;
    if(!npcValidSet.dirty && !npcValidSet.slots.empty()) {
      if(npcArr.size()-idx <= MaxIncrementalShift) {
        npcValidSet.erase(ptr,npcArr.size());
        if(!npcValidSet.slots.empty()) {
          for(size_t k=idx; k<npcArr.size(); ++k)
            npcValidSet.updateSlot(npcArr[k].get(),uint32_t(k));
          }
        } else {
        npcValidSet.invalidate();
        }
      }
    }
  unregisterNpcEntity(*ret);
  return ret;
  }

void WorldObjects::removeNpc(Npc& npc) {
  if(npc.farOpponent || npc.farAttackers>0)
    stopFarFight(npc);
  if(npc.societySleeping)
    npc.wakeSociety();
  auto ptr = takeNpc(&npc);
  if(ptr==nullptr)
    return;
  npc.stopActivityEvents(ActivityEvents::Interrupted);
  // The removed NPC is kept for dangling references, not destroyed: its object is free for others now.
  npc.setInteraction(nullptr,true);
  npc.endMeleeAiSpecial();
  BodyObservations::forget(&npc);
  auto& point = owner.deadPoint();
  npc.attachToPoint(nullptr);
  npc.setPosition(point.position());
  npc.updateTransform();
  npc.suspendLogicalBodyState();
  npcRemoved.emplace_back(std::move(ptr));
  }

void WorldObjects::tickNear(uint64_t /*dt*/) {
  if(npcNear.empty() || collisionZn.empty())
    return;
  nearNpcBoundsScratch.clear();
  nearNpcBoundsScratch.reserve(npcNear.size());
  Vec3 nearMin( std::numeric_limits<float>::infinity());
  Vec3 nearMax(-std::numeric_limits<float>::infinity());
  for(Npc* i:npcNear) {
    const auto* bbox = i->bBox();
    const auto  cpos = i->centerPosition();
    Vec3 p = cpos;
    Vec3 sz(0);
    if(bbox!=nullptr) {
      sz = (bbox[1]-bbox[0])*0.5f;
      p += (bbox[1]+bbox[0])*0.5f;
      }
    nearNpcBoundsScratch.push_back({i,p,sz});
    nearMin.x = std::min(nearMin.x,p.x-sz.x);
    nearMin.y = std::min(nearMin.y,p.y-sz.y);
    nearMin.z = std::min(nearMin.z,p.z-sz.z);
    nearMax.x = std::max(nearMax.x,p.x+sz.x);
    nearMax.y = std::max(nearMax.y,p.y+sz.y);
    nearMax.z = std::max(nearMax.z,p.z+sz.z);
    }
  const size_t initialZones = collisionZn.size();
  activeNearZonesScratch.clear();
  for(size_t r=0; r<initialZones; ++r) {
    CollisionZone* z = collisionZn[r];
    if(z!=nullptr && z->overlapsAabb(nearMin,nearMax))
      activeNearZonesScratch.push_back(r);
    }
  if(activeNearZonesScratch.empty())
    return;
  for(const auto& nb:nearNpcBoundsScratch) {
    // note collisionZn might be changed by callbacks - need to be careful
    for(const size_t r:activeNearZonesScratch) {
      if(r>=collisionZn.size())
        continue;
      CollisionZone* z = collisionZn[r];
      if(z!=nullptr && z->checkPos(nb.pos,nb.size))
        z->onIntersect(*nb.npc);
      }
    for(size_t r=initialZones; r<collisionZn.size(); ++r) {
      CollisionZone* z = collisionZn[r];
      if(z!=nullptr && z->checkPos(nb.pos,nb.size))
        z->onIntersect(*nb.npc);
      }
    }
  }

void WorldObjects::tickTriggers(uint64_t /*dt*/) {
  execDelayedEvents();

  owner.components().tickSession(owner.tickCount(),[this](const TriggerEvent& e) { owner.execTriggerEvent(e); });
  }

void WorldObjects::execDelayedEvents() {
  triggersDefRun.clear();
  triggersDefRun.swap(triggersDef);
  for(auto id:triggersDefRun) {
    auto& t=*triggers[id];
    t.processDelayedEvents();
    if(t.hasDelayedEvents()) enableDefTrigger(t);
    }
  }

bool WorldObjects::execTriggerEvent(const TriggerEvent& e) {
  auto& runtime=owner.components();
  const auto& targets=runtime.receivers(e.target);
  if(targets.empty()) {
    if(e.type!=TriggerEvent::T_Trigger && e.type!=TriggerEvent::T_Untrigger) return false;
    if(runtime.triggerComponent(e,{})) return true;
    const auto ids=runtime.interactions(e.target);
    for(auto id:ids) {
      if(runtime.triggerComponent(e,id)) continue;
      auto* target=findInteractiveByEntityId(id);
      if(!target || target->isLocked() || target->userCount()!=0) continue;
      target->setMobState(target->schemeName(),e.type==TriggerEvent::T_Trigger ? std::max(1,target->stateCount()) : 0);
      }
    return !ids.empty();
    }
  // Registration order is significant for duplicate names. A script may
  // register another recipient while processing this event.
  const auto size=targets.size();
  for(size_t i=0;i<size;++i) triggers[targets[i]]->processEvent(e);
  return size!=0;
  }

void WorldObjects::applyWorldItemRefState(Npc& npc, bool want) {
  const bool have = npc.worldItemRefIdx!=uint32_t(-1);
  if(want==have)
    return;
  if(want) {
    npc.worldItemRefIdx = uint32_t(worldItemRefNpcs.size());
    worldItemRefNpcs.push_back(&npc);
    } else {
    const uint32_t idx = npc.worldItemRefIdx;
    Npc* moved = worldItemRefNpcs.back();
    worldItemRefNpcs[idx] = moved;
    moved->worldItemRefIdx = idx;
    worldItemRefNpcs.pop_back();
    npc.worldItemRefIdx = uint32_t(-1);
    }
  }

void WorldObjects::syncDeadNpc(Npc& npc) {
  const bool want = npc.inNpcArr && npc.isDead();
  if(want==(npc.deadNpcIdx!=uint32_t(-1)))
    return;
  if(npc.inNpcNearMembers())
    nearSpatialDirty = true;
  deadNpcOrderDirty = true;
  if(want) {
    npc.deadNpcIdx = uint32_t(deadNpcArr.size());
    deadNpcArr.push_back(&npc);
    return;
    }
  Npc* moved = deadNpcArr.back();
  deadNpcArr[npc.deadNpcIdx] = moved;
  moved->deadNpcIdx = npc.deadNpcIdx;
  deadNpcArr.pop_back();
  npc.deadNpcIdx = uint32_t(-1);
  }

const std::vector<Npc*>& WorldObjects::deadNpcs() const {
  if(deadNpcOrderDirty) {
    std::sort(deadNpcArr.begin(),deadNpcArr.end(),[](const Npc* a,const Npc* b) {
      return a->npcOrderSeq<b->npcOrderSeq;
      });
    for(size_t i=0;i<deadNpcArr.size();++i)
      deadNpcArr[i]->deadNpcIdx = uint32_t(i);
    deadNpcOrderDirty = false;
    }
  return deadNpcArr;
  }

void WorldObjects::detectMover(const std::function<void(MoveTrigger&)>& f) {
  for(auto id:moverIds) f(*static_cast<MoveTrigger*>(triggers[id]));
  }

void WorldObjects::addTrigger(SignalReceiver* tg) {
  tg->registration=uint32_t(triggers.size());
  triggers.emplace_back(tg);
  owner.components().bindReceiver(tg->name(),tg->registration);
  if(tg->isMover()) moverIds.push_back(tg->registration);
  }

void WorldObjects::enableDefTrigger(SignalReceiver& t) {
  for(auto& i:triggersDef)
    if(i==t.registration)
      return;
  triggersDef.push_back(t.registration);
  }

bool WorldObjects::triggerOnStart(bool firstTime) {
  bool ret = false;
  TriggerEvent evt("","",firstTime ? TriggerEvent::T_StartupFirstTime : TriggerEvent::T_Startup);
  for(auto& i:triggers) {
    if(auto ts = dynamic_cast<TriggerWorldStart*>(i)) {
      if(ts->fromNeighbour()!=owner.inNeighbour() || ts->fromAddon()!=owner.inAddon())
        continue;
      ts->processEvent(evt);
      ret = true;
      }
    }
  return ret;
  }

void WorldObjects::enableTicks(SignalReceiver& t) {
  for(auto& i:triggersTk)
    if(i==t.registration)
      return;
  triggersTk.push_back(t.registration);
  }

void WorldObjects::disableTicks(SignalReceiver& t) {
  for(auto& i:triggersTk)
    if(i==t.registration) {
      i = triggersTk.back();
      triggersTk.pop_back();
      return;
      }
  }

void WorldObjects::setCurrentCs(CsCamera* cs) {
  currentCsCamera = cs;
  }

CsCamera* WorldObjects::currentCs() const {
  return currentCsCamera;
  }

void WorldObjects::enableCollizionZone(CollisionZone& z) {
  collisionZn.push_back(&z);
  }

void WorldObjects::disableCollizionZone(CollisionZone& z) {
  for(auto& i:collisionZn)
    if(i==&z) {
      i = nullptr;
      return;
      }
  }

void WorldObjects::runEffect(Effect&& ex) {
  ex.setBullet(nullptr,owner);

  EffectState e;
  e.eff       = std::move(ex);
  e.timeUntil = owner.tickCount()+e.eff.effectPrefferedTime();
  effects.push_back(std::move(e));
  }

void WorldObjects::stopEffect(const VisualFx& vfx) {
  for(auto& i:npcArr)
    i->stopEffect(vfx);
  }

Item* WorldObjects::addItem(const WorldEntities::SceneEntry& vob,const WorldEntities::Pickup& pickup) {
  if(owner.contentRegistry().isItemDisabled(pickup.instance)) return nullptr;
  const auto inst=owner.rules().findSymbolIndex(pickup.instance);
  Item*  it   = addItem(inst,"");
  if(it==nullptr)
    return nullptr;
  auto m = Tempest::Matrix4x4(vob.rotation.columns[0].x, vob.rotation.columns[1].x, vob.rotation.columns[2].x, vob.position.x,
                              vob.rotation.columns[0].y, vob.rotation.columns[1].y, vob.rotation.columns[2].y, vob.position.y,
                              vob.rotation.columns[0].z, vob.rotation.columns[1].z, vob.rotation.columns[2].z, vob.position.z,
                              0, 0, 0, 1);
  it->setObjMatrix(m);
  PlacedItem source;
  source.placement=vob.placement.path;
  source.zenId=vob.handle;
  source.instance=inst;
  source.visual=it->handle().visual;
  source.origin=m;
  source.item=it;
  it->placement.path=source.placement;
  it->placedZenId=vob.handle;
  untrackUnenabledNonPlacedItem(*it);
  it->placedItemIdx=uint32_t(placedItems.size());
  placedItems.push_back(std::move(source));
  onPlacedItemMoved(*it);
  return it;
  }

std::unique_ptr<Item> WorldObjects::takeItem(Item &it) {
  const uint32_t idx = it.itemArrIdx;
  if(idx==uint32_t(-1) || size_t(idx)>=itemArr.size() || itemArr[idx].get()!=&it)
    return nullptr;

  auto ret = std::move(itemArr[idx]);
  const size_t lastIdx = itemArr.size()-1;
  Item* swapped = nullptr;
  if(size_t(idx)!=lastIdx) {
    itemArr[idx] = std::move(itemArr[lastIdx]);
    itemArr[idx]->itemArrIdx = idx;
    swapped = itemArr[idx].get();
    }
  itemArr.pop_back();
  ret->itemArrIdx = uint32_t(-1);
  itemInstanceIndex.onSwapPop(ret->clsId(),ret.get(),swapped!=nullptr ? swapped->clsId() : size_t(-1),swapped);
  invalidateSaveItemRecordIndex();

  items.del(ret.get());
  ret->inWorldItems = false;
  untrackUnenabledNonPlacedItem(*ret);
  if(ret->isPlacedItem() && owner.components().find(ret->entityId()))
    owner.components().remove(ret->entityId());
  unregisterItemEntity(*ret);
  ret->setEntityId({});
  ret->setPhysicsDisable();
  if(ret->isPlacedItem()) {
    unlinkPlacedItem(*ret);
    ret->placement.path.clear();
    ret->placedZenId=uint32_t(-1);
    ret->placedAllowed=true;
    }
  onItemRemoved(*ret);
  return ret;
  }

void WorldObjects::removeItem(Item &it) {
  if(auto ptr=takeItem(it)){
    (void)ptr;
    }
  }

size_t WorldObjects::hasItems(std::string_view tag, size_t itemCls) {
  if(hasItemsProbe!=nullptr)
    ++hasItemsProbe->calls;
  if(hasItemsIndexBypass || interactiveObj.size()<=InteractivesByTagIndex::SmallThreshold) {
    if(!hasItemsIndexBypass && interactiveObj.size()<=InteractivesByTagIndex::SmallThreshold &&
       !interactivesByTag.byTag.empty()) {
      interactivesByTag.clear();
      }
    for(auto& i:interactiveObj) {
      if(hasItemsProbe!=nullptr)
        ++hasItemsProbe->visited;
      if(i!=nullptr && i->tag()==tag) {
        return std::as_const(*i).inventory().itemCount(itemCls);
        }
      }
    return 0;
    }

  if(interactivesByTag.dirty || interactivesByTag.indexedCount!=interactiveObj.size()) {
    interactivesByTag.rebuild(interactiveObj);
    if(hasItemsProbe!=nullptr)
      ++hasItemsProbe->indexBuilds;
    }
  if(hasItemsProbe!=nullptr)
    ++hasItemsProbe->visited;
  if(const auto it = interactivesByTag.byTag.find(tag);
     it!=interactivesByTag.byTag.end() && it->second.rep!=nullptr) {
    return std::as_const(*it->second.rep).inventory().itemCount(itemCls);
    }
  return 0;
  }

void WorldObjects::onItemRemoved(const Item& itm) {
  lastItemRemovedVisitedCount = 0;
  for(size_t i = worldItemRefNpcs.size(); i > 0; ) {
    --i;
    if(i>=worldItemRefNpcs.size())
      continue;
    ++lastItemRemovedVisitedCount;
    worldItemRefNpcs[i]->onWldItemRemoved(itm);
    }
  owner.rules().onWldItemRemoved(itm);
  }

Bullet& WorldObjects::shootBullet(const Item& itmId, const Vec3& pos, const Vec3& dir, float tgRange, float speed) {
  bullets.emplace_back(owner,itmId,pos);
  auto& b = bullets.back();

  const float rgnBias = 0.f;
  const float l = dir.length();
  b.setDirection(dir*speed/l);
  b.setTargetRange(tgRange + rgnBias);
  return b;
  }

bool WorldObjects::hasActiveProjectileFrom(const Npc& npc) const {
  return std::any_of(bullets.begin(),bullets.end(),[&npc](const Bullet& bullet) {
    return bullet.origin()==&npc && !bullet.isFinished();
    });
  }

Item *WorldObjects::addItem(size_t itemInstance, std::string_view at) {
  Item* item = nullptr;
  Tempest::Vec3 pos;
  Tempest::Vec3 dir;
  const WayPoint* waypoint = owner.findPoint(at);

  if(waypoint != nullptr) {
    pos = waypoint->position();
    dir = waypoint->direction();
    }

  item = addItem(itemInstance, pos, dir);
  return item;
  }

Item* WorldObjects::addItem(size_t itemInstance, const Tempest::Vec3& pos) {
  return addItem(itemInstance, pos, {0,0,0});
  }

Item* WorldObjects::addItem(size_t itemInstance, const Tempest::Vec3& pos, const Tempest::Vec3& dir) {
  if(itemInstance==size_t(-1))
    return nullptr;

  std::unique_ptr<Item> ptr{new Item(owner,itemInstance,Item::T_World)};
  auto* it=ptr.get();
  assert(itemArr.size() < size_t(uint32_t(-1)));
  itemArr.emplace_back(std::move(ptr));
  it->itemArrIdx = uint32_t(itemArr.size()-1);
  itemInstanceIndex.onAppend(it->clsId(),it);
  invalidateSaveItemRecordIndex();
  it->setPosition(pos.x,pos.y,pos.z);
  it->setDirection(dir.x,dir.y,dir.z);
  it->inWorldItems = true;
  items.insert(it);
  trackUnenabledNonPlacedItem(*it);
  registerItemEntity(*it);

  return it;
  }

Item* WorldObjects::addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t ownerNpc) {
  //size_t ItLsTorchburned  = owner.rules().findSymbolIndex("ItLsTorchburned");
  size_t ItLsTorchburning = owner.rules().findSymbolIndex("ItLsTorchburning");

  if(itemInstance==size_t(-1))
    return nullptr;

  std::unique_ptr<Item> ptr;
  if(itemInstance==ItLsTorchburning)
    ptr.reset(new ItemTorchBurning(owner,itemInstance,Item::T_WorldDyn,pos)); else
    ptr.reset(new Item(owner,itemInstance,Item::T_WorldDyn,pos));

  auto* it=ptr.get();
  const int32_t newOwner = ownerNpc==size_t(-1) ? 0 : int32_t(ownerNpc);
  if(it->handle().owner!=newOwner)
    it->mutableHandle().owner = newOwner;
  assert(itemArr.size() < size_t(uint32_t(-1)));
  itemArr.emplace_back(std::move(ptr));
  it->itemArrIdx = uint32_t(itemArr.size()-1);
  itemInstanceIndex.onAppend(it->clsId(),it);
  invalidateSaveItemRecordIndex();
  it->setObjMatrix(pos);
  it->inWorldItems = true;
  items.insert(it);
  if(!it->isDynamic())
    trackUnenabledNonPlacedItem(*it);
  registerItemEntity(*it);

  return it;
  }

void WorldObjects::sendPassivePerc(Npc &self, Npc &other, Npc* victim, Item* itm, int32_t perc, std::shared_ptr<HeroDeed> deed) {
  // Vanilla use-mob handlers assume OTHER is the hero. A server-command theft
  // snapshots its own witnesses instead; opening and closing its chest must
  // never feed the NPC culprit to those scripts.
  if(perc==PERC_ASSESSUSEMOB && !other.isPlayer() && other.isServerDeed("take_item"))
    return;
  PerceptionMsg m;
  m.deed = std::move(deed);
  if(m.deed==nullptr && other.isPlayer()) {
    if(perc==PERC_ASSESSTHEFT)
      m.deed = HeroDeed::capture(other,"take_item",nullptr,itm);
    if(perc==PERC_ASSESSMURDER)
      m.deed = HeroDeed::capture(other,"murder",victim);
    if(perc==PERC_ASSESSUSEMOB) {
      auto* mob = other.interactive();
      if(mob!=nullptr && mob->isContainer() && mob->heroUseDeed()==nullptr) {
        m.deed = HeroDeed::capture(other,"use_mob",nullptr,nullptr,mob);
        mob->setHeroUseDeed(m.deed);
        }
      }
    }
  m.what   = perc;
  m.pos    = self.position();
  m.self   = &self;
  m.other  = &other;
  m.victim = victim;
  if(itm!=nullptr)
    m.item   = itm->clsId();
  sndPerc.push_back(m);
  }

void WorldObjects::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item* itm, int32_t perc) {
  if(!owner.hasPlayers() && GameHost::inst().sessionCamera(owner.gameSession()))
    return;

  PerceptionMsg r;
  r.what   = perc;
  r.pos    = self.position();
  r.self   = &self;
  r.other  = &other;
  r.victim = &victim;
  if(itm!=nullptr)
    r.item   = itm->clsId();

  NpcNearIterGuard nearGuard(*this);
  for(Npc* ptr:npcNear) {
    if(isPendingNpcNearErase(ptr))
      continue;
    passivePerceptionProcess(r, *ptr);
    }
  }

void WorldObjects::periodicPerceptionProcess(Npc& npc) {
  // One pass per observer. A closer player behind a wall must not mask
  // a visible one, and equal distances must not depend on map iteration.
  auto* local = owner.player();
  const bool assess = npc.hasPerc(PERC_ASSESSPLAYER);
  if(!assess || owner.otherPlayers.empty()) {
    const auto sensed = local && assess ? npc.canSenseNpc(*local,false) : SensesBit::SENSE_NONE;
    npc.perceptionProcess(local,sensed);
    return;
    }
  Npc* target = nullptr;
  SensesBit sensed = SensesBit::SENSE_NONE;
  PlayerId selected{};
  const float range = npc.perceptionRange(PERC_ASSESSPLAYER);
  float best = range*range;
  const auto consider = [&](PlayerId id,Npc* actor) {
    const auto d = npc.qDistTo(*actor);
    if(d>best || (d==best && target && id>=selected))
      return;
    const auto sense = npc.canSenseNpc(*actor,false);
    if(sense==SensesBit::SENSE_NONE)
      return;
    target = actor;
    selected = id;
    best = d;
    sensed = sense;
    };
  if(local)
    consider(PlayerId::Local,local);
  for(const auto& [id,actor]:owner.otherPlayers)
    consider(id,actor);
  npc.perceptionProcess(target,sensed);
  }

void WorldObjects::passivePerceptionProcess(PerceptionMsg& msg, Npc& npc) {
  if(npc.isPlayer() || npc.isDown())
    return;

  if(npc.processPolicy()!=NpcProcessPolicy::AiNormal)
    return;

  if(msg.self==&npc)
    return;

  const float distance = npc.qDistTo(msg.pos);
  const float range    = npc.perceptionRange(PercType(msg.what));

  if(distance > range*range)
    return;

  if(msg.other==nullptr)
    return;

  //NOTE: in vanilla "passive perceptions" are ignoring INpc::senses
  if((msg.what==PERC_ASSESSENTERROOM || msg.what==PERC_ASSESSQUIETSOUND) &&
     ((SensesBit(npc.senses()) & SensesBit::SENSE_HEAR)==SensesBit::SENSE_NONE)) {
    //return;
    }

  if(msg.item!=size_t(-1) && msg.other!=nullptr)
    owner.rules().setInstanceItem(*msg.other,msg.item);
  npc.perceptionProcess(*msg.other,msg.victim,distance,PercType(msg.what),msg.deed);
  }

void WorldObjects::emitPhysicsNoise(const PhysicsNoise& noise) {
  // Only fully simulated NPCs can respond; the cheap radius/gate checks precede rays.
  NpcNearIterGuard nearGuard(*this);
  for(Npc* npc:npcNear) {
    if(isPendingNpcNearErase(npc))
      continue;
    if(npc==noise.culprit || !npc->canHearPhysicsNoise())
      continue;
    const float distance = npc->qDistTo(noise.position);
    if(distance>noise.radius*noise.radius)
      continue;
    const float occlusion = owner.physic()->soundOclusion(npc->mapHeadBone(),noise.position);
    const float audibleRadius = noise.radius*std::max(0.f,1.f-occlusion);
    if(distance>audibleRadius*audibleRadius)
      continue;
    npc->hearPhysicsNoise(noise);
    }
  }

void WorldObjects::updateItemIndex(Item& item) {
  if(item.inWorldItems)
    items.update(&item);
  }

void WorldObjects::resetPositionToTA(bool restoringWorld) {
  invalidateNpcOrder();
  for(auto& r:routines)
    r.curState = 0;

  // [GAME] body_traces: a clock leap (sleep, Wld_SetTime, world re-entry) neither retires
  // the dead nor carries them to their routine point. Bodies lie where they fell and
  // leave by the three-day rule (World::sweepBodies). Off: vanilla OpenGothic.
  const bool keepBodies = Settings::physicsFlags().bodyTraces;
  std::vector<std::unique_ptr<Npc>> retired;
  for(auto& i:npcInvalid) {
    if(!i->hasExternalRecordRefs()) {
      unregisterNpcEntity(*i);
      npcRemoved.push_back(std::move(i));
      }
    else if(keepBodies && i->isDead())
      retired.push_back(std::move(i)); // retired earlier: it would only be retired again
    else {
      Npc* raw = i.get();
      raw->inNpcArr = true;
      raw->npcOrderSeq = nextNpcOrderSeq++;
      npcArr.push_back(std::move(i));
      npcValidSet.invalidate();
      npcInstanceIndex.invalidate();
      noteNpcRagdollPrepare(*raw);
      raw->syncWorldItemRefTracking();
      syncDeadNpc(*raw);
      if(raw->hasDeferredAnimation())
        applyDeferredAnimationState(*raw);
      }
    }
  npcInvalid = std::move(retired);

  for(auto& i : npcArr) {
    i->attachToPoint(nullptr);
    }

  for(size_t i=0;i<npcArr.size();) {
    auto& n = *npcArr[i];
    LoadProbe::Startup::Detail::Scope detail("placement_npc",[&]{
      const auto symbol=owner.rules().symbolName(n.instanceSymbol());
      return symbol.empty() ? std::to_string(n.instanceSymbol()) : std::string(symbol);
      });
    // A dead player's body still belongs to the controller until release.
    if(n.isPlayer() && n.isDead()) {
      ++i;
      continue;
      }
    if(keepBodies && n.isDead()) {
      owner.rules().startupFloorBeforeKeep(n);
      ++i;
      continue;
      }
    if(n.resetPositionToTA()){
      LoadProbe::Startup::Detail::Scope sync("logical_sync");
      n.syncLogicalBodyState(true);
      sync.stop();
      if(LoadProbe::enabled()) {
        const auto pos=n.position();
        detail.position(pos.x,pos.y,pos.z,n.isPlayer());
        }
      ++i;
      } else {
      owner.forgetPlayer(n);
      npcArr[i]->inNpcArr = false;
      npcArr[i]->nativePoseSlot = uint32_t(-1);
      removeNpcRagdollPrepare(*npcArr[i]);
      npcArr[i]->syncWorldItemRefTracking();
      syncDeadNpc(*npcArr[i]);
      removeDeferredAnimation(*npcArr[i]);
      npcInvalid.emplace_back(std::move(npcArr[i]));
      npcArr.erase(npcArr.begin()+int(i));
      npcValidSet.invalidate();
      npcInstanceIndex.onErase(npcInvalid.back()->instanceSymbol(),npcInvalid.back().get());

      auto& point = owner.deadPoint();
      auto& npc   = *npcInvalid.back();
      owner.rules().startupFloorBeforeResetMove(npc,point.position());
      npc.suspendRagdoll();
      npc.attachToPoint(nullptr);
      npc.setPosition(point.position());
      npc.updateTransform();
      npc.suspendLogicalBodyState();
      }
    }
  npcValidSet.invalidate();
  LoadProbe::Startup::Detail::Scope mobs("placement_mobs");
  for(auto& i:routines) {
    auto s = i.stateByTime(owner.time());
    i.curState = s;
    }
  // On re-entry only a matching time routine may override the saved mechanism state.
  if(routines.empty()) {
    if(restoringWorld)
      return;
    for(auto& i:interactiveObj)
      i->resetPositionToTA(-1);
    } else if(resetRoutineLookupBypass) {
    for(auto& i:interactiveObj) {
      int32_t state = -1;
      bool matched = false;
      for(auto& r:routines) {
        if(mobStateProbe != nullptr)
          ++mobStateProbe->resetRoutineComparisons;
        if(r.matches(*i) && i->schemeName()==r.scheme) {
          state = r.curState;
          matched = true;
          }
        }
      if(!restoringWorld || matched)
        i->resetPositionToTA(state);
      }
    } else {
    struct RoutineSlot final {
      const MobStates* routine = nullptr;
      size_t           hash    = 0;
      };
    const size_t rCount = routines.size();
    size_t cap = 16;
    while(cap / 2 < rCount)
      cap <<= 1;
    std::array<RoutineSlot, 16> stackSlots{};
    std::vector<RoutineSlot>    heapSlots;
    RoutineSlot*                slots = stackSlots.data();
    if(cap > stackSlots.size()) {
      heapSlots.resize(cap);
      slots = heapSlots.data();
      }
    const size_t mask = cap - 1;
    for(const auto& r : routines) {
      const size_t h = std::hash<std::string_view>{}(r.scheme);
      size_t idx = h & mask;
      while(slots[idx].routine != nullptr) {
        if(slots[idx].hash == h && slots[idx].routine->neighbour == r.neighbour &&
           slots[idx].routine->addon == r.addon && slots[idx].routine->scheme == r.scheme)
          break;
        idx = (idx + 1) & mask;
        }
      slots[idx] = {&r,h};
      }
    for(auto& i:interactiveObj) {
      const std::string_view sc = i->schemeName();
      const size_t h = std::hash<std::string_view>{}(sc);
      size_t idx = h & mask;
      int32_t state = -1;
      bool matched = false;
      while(slots[idx].routine != nullptr) {
        if(mobStateProbe != nullptr)
          ++mobStateProbe->resetRoutineComparisons;
        if(slots[idx].hash == h && slots[idx].routine->matches(*i) && slots[idx].routine->scheme == sc) {
          state = slots[idx].routine->curState;
          matched = true;
          break;
          }
        idx = (idx + 1) & mask;
        }
      if(!restoringWorld || matched)
        i->resetPositionToTA(state);
      }
    }
  }
