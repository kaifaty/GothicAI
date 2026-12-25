#include "worldobjects.h"

#include "game/serialize.h"
#include "modkit/contentregistry.h"
#include "scenecomponents.h"
#include "world.h"
#include "world/npcactivityprobe.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/objects/placedobject.h"
#include "world/objects/staticobj.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

int32_t WorldObjects::MobStates::stateByTime(gtime t) const {
  t = t.timeInDay();
  for(size_t i=routines.size(); i>0; ) {
    --i;
    if(routines[i].time<=t) {
      return routines[i].state;
      }
    }
  if(routines.size()>0)
    return routines.back().state;
  return 0;
  }

void WorldObjects::MobStates::save(Serialize& fout) {
  fout.write(curState,scheme);
  fout.write(uint32_t(routines.size()));
  for(auto& i:routines) {
    fout.write(i.time,i.state);
    }
  }

void WorldObjects::MobStates::load(Serialize& fin) {
  fin.read(curState,scheme);
  uint32_t sz=0;
  fin.read(sz);
  routines.resize(sz);
  for(auto& i:routines) {
    fin.read(i.time,i.state);
    }
  }

void WorldObjects::noteInteractiveWake(Interactive& obj) {
  if(!obj.inActiveTick.exchange(true,std::memory_order_acq_rel)) {
    std::lock_guard guard(interactiveWakeLock);
    pendingWakeTick.push_back(&obj);
    hasPendingWakeTick.store(true,std::memory_order_release);
    }
  if(!obj.inActiveAnim.exchange(true,std::memory_order_acq_rel)) {
    std::lock_guard guard(interactiveWakeLock);
    pendingWakeAnim.push_back(&obj);
    hasPendingWakeAnim.store(true,std::memory_order_release);
    }
  }

void WorldObjects::noteInteractiveTickActive(Interactive& obj) {
  if(!obj.inActiveTick.exchange(true,std::memory_order_acq_rel)) {
    std::lock_guard guard(interactiveWakeLock);
    pendingWakeTick.push_back(&obj);
    hasPendingWakeTick.store(true,std::memory_order_release);
    }
  }

void WorldObjects::addInteractive(Interactive* obj) {
  if(!obj) return;
  if(activeSaveMobsiIndex!=nullptr)
    activeSaveMobsiIndex->invalidate();
  obj->interactiveOrderIndex=uint32_t(interactiveObj.size());
  if(!obj->chestPlacement.empty()) {
    for(auto* other:interactiveObj)
      if(other->chestPlacement==obj->chestPlacement) {
        other->sharedPlacement=true;
        obj->sharedPlacement=true;
        break;
        }
    }
  interactiveObj.push_back(obj);
  interactiveValidSet.invalidate();
  interactions.invalidate();
  registerInteractiveEntity(*obj);
  noteInteractiveWake(*obj);
  }

void WorldObjects::addStatic(StaticObj* obj) {
  objStatic.push_back(obj);
  }

void WorldObjects::invalidateMobStateIndex() {
  mobStateIndex.invalidate();
  }

void WorldObjects::rebuildMobStateIndex() {
  mobStateIndex.interactivesByScheme.clear();
  mobStateIndex.animatedStatics.clear();
  const uint64_t mobRev = owner.contentRegistry().mobRevision();

  std::vector<Interactive*> interactives;
  interactives.reserve(interactiveObj.size());
  for(auto& root : placedObjects)
    root->collectMobStateReceivers(interactives, mobStateIndex.animatedStatics);

  for(auto* inter : interactives) {
    if(inter->cachedSchemeRev != mobRev)
      inter->refreshSchemeCache();
    const std::string_view sc = inter->cachedSchemeNameQuiet();
    auto it = mobStateIndex.interactivesByScheme.find(sc);
    if(it == mobStateIndex.interactivesByScheme.end())
      it = mobStateIndex.interactivesByScheme.emplace(std::string(sc), std::vector<Interactive*>{}).first;
    it->second.push_back(inter);
    }

  std::stable_sort(mobStateIndex.animatedStatics.begin(), mobStateIndex.animatedStatics.end(),
                   [](const StaticObj* a, const StaticObj* b) {
                     return a->schemeName() < b->schemeName();
                     });

  mobStateIndex.registryRev = mobRev;
  mobStateIndex.dirty       = false;
  if(mobStateProbe != nullptr)
    ++mobStateProbe->indexBuilds;
  }

void WorldObjects::installScene(std::span<const std::shared_ptr<WorldEntities::SceneEntry>> rows,bool startup) {
  scene->install(rows,(startup ? PlacedObject::Startup : PlacedObject::None) | PlacedObject::Static,placedObjects);
  mobStateIndex.invalidate();
  }

std::vector<PlacedObject::AttachmentSnapshot> WorldObjects::vobAttachmentSnapshot(uint32_t handle) const {
  std::vector<PlacedObject::AttachmentSnapshot> result;
  for(const auto& object:placedObjects)
    if(object->handle()==handle) {
      scene->snapshot(*object,result);
      break;
      }
  return result;
  }

void WorldObjects::nearbyInteractions(const Tempest::Vec3& p,float radius,const std::function<void(Interactive&)>& visit) {
  if(!interactions.valid()) {
    std::vector<InteractionIndex::Bounds> bounds;
    bounds.reserve(interactiveObj.size());
    for(const auto* mob:interactiveObj)
      bounds.push_back({mob->entityId(),mob->position(),std::max(675.f,mob->extendedSearchRadius())});
    interactions.rebuild(std::move(bounds));
    }
  interactions.find(p,radius,[&](modkit::EntityId id) {
    if(auto* mob=findInteractiveByEntityId(id)) visit(*mob);
    });
  }

void WorldObjects::invalidateVobIndex() {
  items.invalidate();
  interactions.invalidate();
  }

Interactive* WorldObjects::availableMob(const Npc &pl, std::string_view dest) {
  if(auto* probe = NpcActivityProbe::instance)
    probe->mobLookup(pl,dest);

  const float  dist = MOBSI_SEARCH_DISTANCE;
  Interactive* ret  = nullptr;

  if(auto i = pl.interactive()){
    if(i->checkMobName(dest))
      return i;
    }
  // A routine activity walks to the object it reserved; others do not get it meanwhile.
  if(auto i = reservations.reserved(pl); i!=nullptr && i->checkMobName(dest) && i->isAvailable())
    return i;

  float curDist=dist*dist;
  nearbyInteractions(pl.position(),dist,[&](Interactive& i){
    if(i.checkMobName(dest) && reservations.isFree(i,pl)) {
      float d = pl.qDistTo(i);
      if(d<curDist){
        ret    = &i;
        curDist = d;
        }
      }
    return false;
    });

  if(ret==nullptr)
    return nullptr;
  return ret;
  }

void WorldObjects::tickMobRoutines() {
  if(routines.empty())
    return;
  const gtime now = owner.time();
  if(!mobRoutinesDirty && !(now<lastMobRoutineCheck) && now<nextMobRoutineAt)
    return;
  lastMobRoutineCheck = now;
  mobRoutinesDirty    = false;

  const gtime   tod        = now.timeInDay();
  const int64_t day        = now.day();
  gtime         nextChange = gtime::endOfTime();

  for(auto& i:routines) {
    const auto s = i.stateByTime(now);
    if(s!=i.curState) {
      setMobState(i.scheme,s);
      i.curState = s;
      }
    if(i.routines.empty())
      continue;
    gtime earliest = i.routines.front().time;
    bool  hasLater = false;
    gtime nextToday = gtime::endOfTime();
    for(const auto& r:i.routines) {
      if(r.time<earliest)
        earliest = r.time;
      if(tod<r.time && r.time<nextToday) {
        nextToday = r.time;
        hasLater  = true;
        }
      }
    gtime candidate(hasLater ? day : day+1, 0, 0);
    const int64_t offset = (hasLater ? nextToday : earliest).toInt();
    if(offset>0)
      candidate.addMilis(uint64_t(offset));
    if(candidate<nextChange)
      nextChange = candidate;
    }
  nextMobRoutineAt = nextChange;
  }

void WorldObjects::setMobRoutine(gtime time, std::string_view scheme, int32_t state) {
  MobRoutine r;
  r.time  = time;
  r.state = state;
  mobRoutinesDirty = true;

  for(auto& i:routines) {
    if(i.scheme==scheme) {
      i.routines.push_back(r);
      std::sort(i.routines.begin(),i.routines.end(),[](const MobRoutine& l, const MobRoutine& r){
        return l.time<r.time;
        });
      return;
      }
    }
  MobStates st;
  st.scheme = scheme;
  st.routines.push_back(r);
  routines.emplace_back(std::move(st));
  }

void WorldObjects::setMobState(std::string_view scheme, int32_t st) {
  if(mobStateIndexBypass) {
    for(auto& i:placedObjects)
      i->setMobState(scheme,st);
    return;
    }
  const uint64_t mobRev = owner.contentRegistry().mobRevision();
  if(mobStateIndex.dirty || mobStateIndex.registryRev != mobRev)
    rebuildMobStateIndex();

  if(auto it = mobStateIndex.interactivesByScheme.find(scheme);
     it != mobStateIndex.interactivesByScheme.end()) {
    for(auto* inter : it->second) {
      if(mobStateProbe != nullptr)
        ++mobStateProbe->interactiveVisits;
      inter->applyMobStateSelf(st);
      }
    }

  auto staticIt = std::lower_bound(
      mobStateIndex.animatedStatics.begin(), mobStateIndex.animatedStatics.end(), scheme,
      [](const StaticObj* obj, std::string_view prefix) {
        return obj->schemeName() < prefix;
        });
  for(; staticIt != mobStateIndex.animatedStatics.end(); ++staticIt) {
    if(!(*staticIt)->schemeName().starts_with(scheme))
      break;
    if(mobStateProbe != nullptr)
      ++mobStateProbe->staticVisits;
    (*staticIt)->applyMobStateSelf(st);
    }
  }

size_t WorldObjects::probeVobBytes() const {
  size_t bytes=placedObjects.capacity()*sizeof(placedObjects[0]);
  for(const auto& vob:placedObjects) bytes+=vob->probeBaseBytes();
  return bytes;
  }
