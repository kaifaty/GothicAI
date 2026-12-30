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
#include <cmath>
#include <cstddef>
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

void WorldObjects::ChestPlacementIndex::clear() noexcept {
  byPlacement.clear();
  indexedCount = 0;
  dirty        = false;
  }

void WorldObjects::ChestPlacementIndex::onAdd(Interactive* obj) {
  if(obj == nullptr)
    return;
  if(auto* lock = obj->containerLock.get(); lock != nullptr && !lock->chestPlacement.empty()) {
    auto [it, inserted] = byPlacement.try_emplace(lock->chestPlacement, Bucket{obj, 1});
    if(!inserted) {
      if(it->second.rep != nullptr && it->second.rep->containerLock != nullptr)
        it->second.rep->containerLock->sharedPlacement = true;
      lock->sharedPlacement = true;
      ++it->second.count;
      } else {
      lock->sharedPlacement = false;
      }
    }
  ++indexedCount;
  }

void WorldObjects::ChestPlacementIndex::rebuild(const std::vector<Interactive*>& mobs) {
  byPlacement.clear();
  dirty        = false;
  indexedCount = 0;
  for(auto* m : mobs) {
    if(m != nullptr) {
      if(m->containerLock != nullptr)
        m->containerLock->sharedPlacement = false;
      onAdd(m);
      } else {
      ++indexedCount;
      }
    }
  }

void WorldObjects::InteractivesByTagIndex::clear() noexcept {
  byTag.clear();
  indexedCount = 0;
  dirty        = true;
  }

void WorldObjects::InteractivesByTagIndex::onAdd(Interactive* obj) {
  ++indexedCount;
  if(obj == nullptr)
    return;
  auto [it, inserted] = byTag.try_emplace(std::string(obj->tag()), Bucket{obj, 1});
  if(!inserted)
    ++it->second.count;
  }

void WorldObjects::InteractivesByTagIndex::onRemove(Interactive* obj, const std::vector<Interactive*>& mobs) {
  if(indexedCount == 0) {
    invalidate();
    return;
    }
  --indexedCount;
  if(obj == nullptr)
    return;
  auto it = byTag.find(obj->tag());
  if(it == byTag.end()) {
    invalidate();
    return;
    }
  if(it->second.count <= 1) {
    if(it->second.rep != obj)
      invalidate();
    else
      byTag.erase(it);
    return;
    }
  --it->second.count;
  if(it->second.rep == obj) {
    it->second.rep = nullptr;
    for(Interactive* rem : mobs) {
      if(rem != nullptr && rem->tag() == obj->tag()) {
        it->second.rep = rem;
        break;
        }
      }
    if(it->second.rep == nullptr)
      invalidate();
    }
  }

void WorldObjects::InteractivesByTagIndex::rebuild(const std::vector<Interactive*>& mobs) {
  byTag.clear();
  byTag.reserve(mobs.size());
  indexedCount = 0;
  dirty        = false;
  for(auto* m : mobs)
    onAdd(m);
  }

void WorldObjects::addInteractive(Interactive* obj) {
  if(!obj) return;
  if(activeSaveMobsiIndex!=nullptr)
    activeSaveMobsiIndex->invalidate();
  if(chestPlacementIndex.dirty || chestPlacementIndex.indexedCount != interactiveObj.size())
    chestPlacementIndex.rebuild(interactiveObj);
  if(!interactivesByTag.dirty) {
    if(interactivesByTag.indexedCount != interactiveObj.size())
      interactivesByTag.invalidate();
    else
      interactivesByTag.onAdd(obj);
    }
  obj->interactiveOrderIndex=uint32_t(interactiveObj.size());
  chestPlacementIndex.onAdd(obj);
  interactiveObj.push_back(obj);
  interactiveValidSet.invalidate();
  interactions.invalidate();
  containerIndex.invalidate();
  registerInteractiveEntity(*obj);
  noteInteractiveWake(*obj);
  }

void WorldObjects::removeInteractive(Interactive* obj) {
  if(!obj)
    return;
  size_t idx = size_t(-1);
  if(obj->interactiveOrderIndex < interactiveObj.size() &&
     interactiveObj[obj->interactiveOrderIndex] == obj) {
    idx = obj->interactiveOrderIndex;
    } else {
    auto it = std::find(interactiveObj.begin(), interactiveObj.end(), obj);
    if(it == interactiveObj.end())
      return;
    idx = static_cast<size_t>(it - interactiveObj.begin());
    }

  interactiveObj.erase(interactiveObj.begin() + static_cast<std::ptrdiff_t>(idx));
  for(size_t i = idx; i < interactiveObj.size(); ++i) {
    if(interactiveObj[i] != nullptr)
      interactiveObj[i]->interactiveOrderIndex = static_cast<uint32_t>(i);
    }

  if(activeSaveMobsiIndex != nullptr)
    activeSaveMobsiIndex->invalidate();
  interactiveValidSet.invalidate();
  interactions.invalidate();
  mobStateIndex.invalidate();
  containerIndex.invalidate();
  if(obj->entityId().valid()) {
    auto eidIt = mobsiByEntityId.find(obj->entityId().raw);
    if(eidIt != mobsiByEntityId.end() && eidIt->second == obj)
      mobsiByEntityId.erase(eidIt);
    }

  {
    std::lock_guard guard(interactiveWakeLock);
    pendingWakeTick.erase(std::remove(pendingWakeTick.begin(), pendingWakeTick.end(), obj), pendingWakeTick.end());
    if(pendingWakeTick.empty())
      hasPendingWakeTick.store(false, std::memory_order_release);
    pendingWakeAnim.erase(std::remove(pendingWakeAnim.begin(), pendingWakeAnim.end(), obj), pendingWakeAnim.end());
    if(pendingWakeAnim.empty())
      hasPendingWakeAnim.store(false, std::memory_order_release);
  }
  activeTickInteractives.erase(std::remove(activeTickInteractives.begin(), activeTickInteractives.end(), obj), activeTickInteractives.end());
  activeAnimInteractives.erase(std::remove(activeAnimInteractives.begin(), activeAnimInteractives.end(), obj), activeAnimInteractives.end());
  obj->inActiveTick.store(false, std::memory_order_relaxed);
  obj->inActiveAnim.store(false, std::memory_order_relaxed);

  if(chestPlacementIndex.dirty || chestPlacementIndex.indexedCount != interactiveObj.size() + 1) {
    chestPlacementIndex.rebuild(interactiveObj);
    } else {
    --chestPlacementIndex.indexedCount;
    if(auto* lock = obj->containerLock.get(); lock != nullptr && !lock->chestPlacement.empty()) {
      auto it = chestPlacementIndex.byPlacement.find(lock->chestPlacement);
      if(it == chestPlacementIndex.byPlacement.end()) {
        chestPlacementIndex.rebuild(interactiveObj);
        } else if(it->second.count <= 1) {
        chestPlacementIndex.byPlacement.erase(it);
        } else {
        --it->second.count;
        if(it->second.rep == obj) {
          it->second.rep = nullptr;
          for(Interactive* rem : interactiveObj) {
            if(rem != nullptr && rem->containerLock != nullptr &&
               rem->containerLock->chestPlacement == lock->chestPlacement) {
              it->second.rep = rem;
              break;
              }
            }
          if(it->second.rep == nullptr) {
            chestPlacementIndex.rebuild(interactiveObj);
            } else if(it->second.count == 1 && it->second.rep->containerLock != nullptr) {
            it->second.rep->containerLock->sharedPlacement = false;
            }
          } else if(it->second.count == 1 && it->second.rep != nullptr && it->second.rep->containerLock != nullptr) {
          it->second.rep->containerLock->sharedPlacement = false;
          }
        }
      }
    }
  if(obj->containerLock != nullptr)
    obj->containerLock->sharedPlacement = false;

  if(!interactivesByTag.dirty) {
    if(interactivesByTag.indexedCount != interactiveObj.size() + 1)
      interactivesByTag.invalidate();
    else
      interactivesByTag.onRemove(obj, interactiveObj);
    }
  }

void WorldObjects::addStatic(StaticObj* obj) {
  objStatic.push_back(obj);
  }

void WorldObjects::invalidateMobStateIndex() {
  mobStateIndex.invalidate();
  }

namespace {

std::string asciiUpperCopy(std::string_view sv) {
  std::string out(sv);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

template<class KdNode>
void buildContainerKd(KdNode* nodes, size_t cnt, uint8_t depth) {
  if(cnt <= 1)
    return;
  const size_t  mid  = cnt / 2;
  const uint8_t axis = uint8_t(depth % 3u);
  std::nth_element(nodes, nodes + mid, nodes + cnt, [axis](const KdNode& a, const KdNode& b) {
    switch(axis) {
      case 0:  return a.x < b.x;
      case 1:  return a.y < b.y;
      default: return a.z < b.z;
      }
    });
  buildContainerKd(nodes, mid, uint8_t(depth + 1u));
  buildContainerKd(nodes + mid + 1, cnt - mid - 1, uint8_t(depth + 1u));
  }

} // namespace

void WorldObjects::ContainerIndex::clear() noexcept {
  byAddress.clear();
  byOwner.clear();
  orderByPtr.clear();
  withKey.clear();
  unowned.clear();
  unownedKd.clear();
  indexedCount = 0;
  dirty        = true;
  }

void WorldObjects::ContainerIndex::rebuild(const std::vector<Interactive*>& mobs) {
  byAddress.clear();
  byOwner.clear();
  orderByPtr.clear();
  withKey.clear();
  unowned.clear();
  unownedKd.clear();
  indexedCount = mobs.size();
  dirty        = false;

  bool allFinite = true;
  for(size_t i = 0; i < mobs.size(); ++i) {
    Interactive* m = mobs[i];
    if(m == nullptr || !m->isContainer())
      continue;
    orderByPtr.emplace(m, uint32_t(i));
    std::string addr = asciiUpperCopy(m->chestAddress());
    byAddress.try_emplace(std::move(addr), m);

    const std::string_view rawOwner = m->ownerName();
    if(!rawOwner.empty()) {
      std::string upOwner = asciiUpperCopy(rawOwner);
      byOwner[std::move(upOwner)].push_back(m);
      } else {
      const uint32_t uIdx = uint32_t(unowned.size());
      unowned.push_back(m);
      const auto p = m->position();
      if(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))
        unownedKd.push_back(UnownedKdNode{p.x, p.y, p.z, uIdx});
      else
        allFinite = false;
      }

    if(!m->keyName().empty())
      withKey.push_back(m);
    }

  if(!allFinite || unownedKd.size() != unowned.size())
    unownedKd.clear();
  else if(unownedKd.size() > 1)
    buildContainerKd(unownedKd.data(), unownedKd.size(), 0);
  }

void WorldObjects::ensureContainerIndex() {
  if(!containerIndex.dirty && containerIndex.indexedCount == interactiveObj.size())
    return;
  containerIndex.rebuild(interactiveObj);
  if(containerQueryProbe != nullptr) [[unlikely]]
    ++containerQueryProbe->indexBuilds;
  }

Interactive* WorldObjects::findContainerByAddress(std::string_view address) {
  ensureContainerIndex();
  if(containerQueryProbe != nullptr) [[unlikely]]
    ++containerQueryProbe->findCalls;
  const auto it = containerIndex.byAddress.find(address);
  return it != containerIndex.byAddress.end() ? it->second : nullptr;
  }

const std::vector<Interactive*>& WorldObjects::containersByOwner(std::string_view ownerExactUpper) {
  static const std::vector<Interactive*> empty;
  if(ownerExactUpper.empty())
    return empty;
  ensureContainerIndex();
  if(containerQueryProbe != nullptr) [[unlikely]]
    ++containerQueryProbe->ownerLookups;
  const auto it = containerIndex.byOwner.find(ownerExactUpper);
  return it != containerIndex.byOwner.end() ? it->second : empty;
  }

const std::vector<Interactive*>& WorldObjects::keyedContainers() {
  ensureContainerIndex();
  if(containerQueryProbe != nullptr) [[unlikely]]
    containerQueryProbe->keyedScans += containerIndex.withKey.size();
  return containerIndex.withKey;
  }

void WorldObjects::forEachUnownedContainerInRadius(const Tempest::Vec3& at, float radius,
                                                   const std::function<void(Interactive&)>& visit) {
  if(!(radius >= 0.f) || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
    return;
  ensureContainerIndex();
  const auto& unowned = containerIndex.unowned;
  if(unowned.empty())
    return;

  if(containerIndex.unownedKd.size() != unowned.size()) {
    for(Interactive* m : unowned) {
      if(containerQueryProbe != nullptr) [[unlikely]]
        ++containerQueryProbe->unownedKdVisits;
      const auto d = m->position() - at;
      if(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) <= radius) {
        if(containerQueryProbe != nullptr) [[unlikely]]
          ++containerQueryProbe->unownedHits;
        visit(*m);
        }
      }
    return;
    }

  struct KdStackEntry final {
    size_t  lo       = 0;
    size_t  cnt      = 0;
    uint8_t depth    = 0;
    float   minDist2 = 0.f;
    };

  const float maxQDistPad = (radius + 1.e-3f) * (radius + 1.e-3f);
  KdStackEntry stk[64];
  int sp = 0;
  stk[sp++] = KdStackEntry{0, containerIndex.unownedKd.size(), 0, 0.f};

  while(sp > 0) {
    const KdStackEntry entry = stk[--sp];
    if(entry.cnt == 0 || entry.minDist2 > maxQDistPad)
      continue;
    if(containerQueryProbe != nullptr) [[unlikely]]
      ++containerQueryProbe->unownedKdVisits;

    const size_t mid = entry.cnt / 2;
    const auto   nd  = containerIndex.unownedKd[entry.lo + mid];
    const float  dx  = nd.x - at.x;
    const float  dy  = nd.y - at.y;
    const float  dz  = nd.z - at.z;
    if(std::sqrt(dx * dx + dy * dy + dz * dz) <= radius) {
      if(containerQueryProbe != nullptr) [[unlikely]]
        ++containerQueryProbe->unownedHits;
      visit(*unowned[nd.idx]);
      }

    const uint8_t axis = uint8_t(entry.depth % 3u);
    float diff = 0.f;
    switch(axis) {
      case 0:  diff = at.x - nd.x; break;
      case 1:  diff = at.y - nd.y; break;
      default: diff = at.z - nd.z; break;
      }
    const float planeDist2  = diff * diff;
    const float farMinDist2 = std::max(entry.minDist2, planeDist2);

    const size_t leftLo   = entry.lo;
    const size_t leftCnt  = mid;
    const size_t rightLo  = entry.lo + mid + 1;
    const size_t rightCnt = entry.cnt - mid - 1;

    const bool   leftIsNear = (diff < 0.f);
    const size_t nearLo     = leftIsNear ? leftLo   : rightLo;
    const size_t nearCnt    = leftIsNear ? leftCnt  : rightCnt;
    const size_t farLo      = leftIsNear ? rightLo  : leftLo;
    const size_t farCnt     = leftIsNear ? rightCnt : leftCnt;

    const uint8_t nextDepth = uint8_t(entry.depth + 1u);
    if(farCnt > 0 && farMinDist2 <= maxQDistPad && sp < 64)
      stk[sp++] = KdStackEntry{farLo, farCnt, nextDepth, farMinDist2};
    if(nearCnt > 0 && entry.minDist2 <= maxQDistPad && sp < 64)
      stk[sp++] = KdStackEntry{nearLo, nearCnt, nextDepth, entry.minDist2};
    }
  }

uint32_t WorldObjects::containerOrder(const Interactive* ptr) {
  if(ptr == nullptr)
    return uint32_t(-1);
  ensureContainerIndex();
  const auto it = containerIndex.orderByPtr.find(ptr);
  return it != containerIndex.orderByPtr.end() ? it->second : uint32_t(-1);
  }

void WorldObjects::invalidateContainerIndex() {
  containerIndex.invalidate();
  }

void WorldObjects::setContainerQueryProbe(ContainerQueryProbe* probe) noexcept {
  containerQueryProbe = probe;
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

void WorldObjects::installScene(std::span<const std::shared_ptr<WorldEntities::SceneEntry>> rows,bool startup,PlacedObject::Flags flags) {
  hasNeighbourObjects |= (flags&PlacedObject::Neighbour)!=PlacedObject::None;
  scene->install(rows,(startup ? PlacedObject::Startup : PlacedObject::None) | PlacedObject::Static | flags,placedObjects);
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

std::vector<PlacedObject::AttachmentSnapshot> WorldObjects::vobAttachmentSnapshot(const WorldEntities::Key& key) const {
  std::vector<PlacedObject::AttachmentSnapshot> result;
  for(const auto& object:placedObjects)
    if(object->placementKey()==key) {
      scene->snapshot(*object,result);
      break;
      }
  return result;
  }

void WorldObjects::ensureInteractionsIndex() {
  if(!interactions.valid()) {
    std::vector<InteractionIndex::Bounds> bounds;
    bounds.reserve(interactiveObj.size());
    for(auto* mob:interactiveObj)
      bounds.push_back({mob->entityId(),mob->position(),std::max(675.f,mob->extendedSearchRadius()),mob});
    interactions.rebuild(std::move(bounds));
    }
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
      setMobState(i.scheme,s,i.neighbour,i.addon);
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

void WorldObjects::setMobRoutine(gtime time, std::string_view scheme, int32_t state, bool neighbour, bool addon) {
  MobRoutine r;
  r.time  = time;
  r.state = state;
  mobRoutinesDirty = true;

  for(auto& i:routines) {
    if(i.neighbour==neighbour && i.addon==addon && i.scheme==scheme) {
      // INIT may register the saved schedule again after a visit to another world.
      for(const auto& entry:i.routines)
        if(entry.time.toInt()==time.toInt() && entry.state==state)
          return;
      i.routines.push_back(r);
      std::sort(i.routines.begin(),i.routines.end(),[](const MobRoutine& l, const MobRoutine& r){
        return l.time<r.time;
        });
      return;
      }
    }
  MobStates st;
  st.scheme = scheme;
  st.neighbour = neighbour;
  st.addon = addon;
  // Old paired saves have no recorded state for the neighbouring schedule.
  if(neighbour) st.curState = -1;
  st.routines.push_back(r);
  routines.emplace_back(std::move(st));
  }

void WorldObjects::setMobState(std::string_view scheme, int32_t st, bool neighbour, bool addon) {
  const auto matches=[=](const PlacedObject& obj) {
    return obj.fromNeighbour()==neighbour && obj.fromAddon()==addon;
    };
  if(mobStateIndexBypass) {
    for(auto& i:placedObjects)
      if(matches(*i))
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
      if(matches(*inter))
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
    if(matches(**staticIt))
      (*staticIt)->applyMobStateSelf(st);
    }
  }

size_t WorldObjects::probeVobBytes() const {
  size_t bytes=placedObjects.capacity()*sizeof(placedObjects[0]);
  for(const auto& vob:placedObjects) bytes+=vob->probeBaseBytes();
  return bytes;
  }
