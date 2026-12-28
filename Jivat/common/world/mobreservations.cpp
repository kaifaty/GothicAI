#include "mobreservations.h"

#include "game/rpgvocabulary.h"
#include "world/activityevents.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <unordered_set>

MobReservations::MobReservations(World& world)
  :world(world) {
  }

bool MobReservations::isFree(const Interactive& mob, const Npc& npc) const {
  if(!mob.isAvailable())
    return false;
  if(reservations.empty())
    return true;
  if(const auto it = byMob.find(&mob); it != byMob.end())
    return reservations[it->second].owner == &npc;
  return true;
  }

Interactive* MobReservations::reserved(const Npc& npc) const {
  if(reservations.empty())
    return nullptr;
  if(const auto it = byOwner.find(&npc); it != byOwner.end())
    return reservations[it->second].mob;
  return nullptr;
  }

bool MobReservations::reserve(Npc& npc, Interactive& mob) {
  if(!isFree(mob,npc))
    return false;
  auto until = world.time();
  until.addMilis(ActivityEvents::ReservationMs);
  if(const auto it = byOwner.find(&npc); it != byOwner.end()) {
    auto& r = reservations[it->second];
    if(r.mob == &mob) {
      r.until = until;
      return true;
      }
    drop(it->second);
    }
  const size_t idx = reservations.size();
  reservations.push_back({&npc,&mob,until});
  byOwner.emplace(&npc,idx);
  byMob.emplace(&mob,idx);
  return true;
  }

void MobReservations::release(const Npc& npc) {
  if(reservations.empty())
    return;
  if(const auto it = byOwner.find(&npc); it != byOwner.end())
    drop(it->second);
  }

void MobReservations::eraseAt(size_t i) {
  const auto removed = reservations[i];
  byOwner.erase(removed.owner);
  byMob.erase(removed.mob);
  const size_t last = reservations.size() - 1;
  if(i != last) {
    reservations[i] = reservations[last];
    if(const auto oit = byOwner.find(reservations[i].owner); oit != byOwner.end())
      oit->second = i;
    if(const auto mit = byMob.find(reservations[i].mob); mit != byMob.end())
      mit->second = i;
    }
  reservations.pop_back();
  }

void MobReservations::drop(size_t i) {
  const auto* mob = reservations[i].mob;
  eraseAt(i);
  freed(*mob);
  }

void MobReservations::attached(Npc& npc, Interactive& mob) {
  auto& st = ActivityEvents::stats();
  if(mob.userCount()>1)
    ++st.doubled;

  if(!reservations.empty()) {
    const auto mobIt    = byMob.find(&mob);
    const auto ownerIt  = byOwner.find(&npc);
    const bool hasMob   = (mobIt != byMob.end());
    const bool hasOwner = (ownerIt != byOwner.end());

    if(hasMob && hasOwner && mobIt->second == ownerIt->second) {
      // reserved -> occupied: the attachment is the place's state now
      eraseAt(mobIt->second);
      } else {
      Npc*               displacedOwner = nullptr;
      const Interactive* freedMob       = nullptr;
      const bool         mobBeforeOwner = (hasMob && hasOwner) ? (mobIt->second < ownerIt->second) : hasMob;

      if(hasMob) {
        // taken past the reservation (a script's AI_UseMob, the hero): the owner looks again
        displacedOwner = reservations[mobIt->second].owner;
        eraseAt(mobIt->second);
        }
      if(hasOwner) {
        if(const auto it = byOwner.find(&npc); it != byOwner.end()) {
          freedMob = reservations[it->second].mob;
          eraseAt(it->second);
          }
        }

      if(mobBeforeOwner) {
        if(displacedOwner != nullptr)
          displacedOwner->loseActivityReservation();
        if(freedMob != nullptr)
          freed(*freedMob);
        } else {
        if(freedMob != nullptr)
          freed(*freedMob);
        if(displacedOwner != nullptr)
          displacedOwner->loseActivityReservation();
        }
      }
    }
  npc.wakeActivity(ActivityEvents::Attached);
  }

void MobReservations::detached(Npc& npc, Interactive& mob) {
  freed(mob);
  npc.wakeActivity(ActivityEvents::Detached);
  }

void MobReservations::wait(Npc& npc, std::string_view scheme) {
  if(const auto existing = waiterByNpc.find(&npc); existing != waiterByNpc.end()) {
    if(existing->second.schemeKey != nullptr && *existing->second.schemeKey == scheme)
      return;
    unwait(npc);
    }

  auto bucketIt = waitersByScheme.find(scheme);
  if(bucketIt == waitersByScheme.end())
    bucketIt = waitersByScheme.emplace(std::string(scheme), std::vector<Npc*>{}).first;
  auto& bucket = bucketIt->second;
  const size_t slot = bucket.size();
  bucket.push_back(&npc);
  waiterByNpc.emplace(&npc, WaiterLoc{&bucketIt->first, &bucket, slot});
  }

void MobReservations::unwait(const Npc& npc) {
  if(waiterByNpc.empty())
    return;
  const auto it = waiterByNpc.find(&npc);
  if(it == waiterByNpc.end())
    return;
  auto&        bucket = *it->second.bucket;
  const size_t slot   = it->second.slot;
  const size_t last   = bucket.size() - 1;
  if(slot != last) {
    Npc* moved = bucket[last];
    bucket[slot] = moved;
    if(const auto mit = waiterByNpc.find(moved); mit != waiterByNpc.end())
      mit->second.slot = slot;
    }
  bucket.pop_back();
  const std::string* key = it->second.schemeKey;
  waiterByNpc.erase(it);
  if(bucket.empty() && waitersByScheme.size() > MaxRetainedEmptyWaiterBuckets && key != nullptr) {
    if(const auto bit = waitersByScheme.find(std::string_view(*key)); bit != waitersByScheme.end())
      waitersByScheme.erase(bit);
    }
  }

void MobReservations::freed(const Interactive& mob) {
  // A waiter checks the place itself when it wakes: an object that finishes its quit is free by then.
  if(waiterByNpc.empty())
    return;
  const std::string_view scheme = mob.schemeName();
  const auto it = waitersByScheme.find(scheme);
  if(it == waitersByScheme.end() || it->second.empty())
    return;
  const float dist   = MOBSI_SEARCH_DISTANCE;
  const float distSq = dist * dist;
  for(Npc* npc : it->second)
    if(npc->qDistTo(mob) < distSq)
      npc->wakeActivity(ActivityEvents::Freed);
  }

void MobReservations::tick() {
  if(reservations.empty())
    return;
  audit(false);
  const auto now = world.time();
  for(size_t i=0; i<reservations.size();) {
    if(now<reservations[i].until) {
      ++i;
      continue;
      }
    ++ActivityEvents::stats().expired;
    auto* owner = reservations[i].owner;
    drop(i);
    owner->loseActivityReservation();
    }
  }

void MobReservations::audit(bool final) {
  if(reservations.empty())
    return;
  std::unordered_set<const Npc*> present;
  if(final) {
    present.reserve(world.npcCount());
    for(uint32_t i=0; i<world.npcCount(); ++i)
      present.insert(world.npcById(i));
    }
  auto& st = ActivityEvents::stats();
  for(size_t i=0; i<reservations.size();) {
    const auto& r = reservations[i];
    if(final && !present.contains(r.owner)) {
      // the owner is gone from the world, and its memory with it: read nothing of it
      ++st.ownerless;
      ++i;
      continue;
      }
    // a reservation lives only while its owner walks to the object to use it
    const bool held = !r.owner->isDead() && r.owner->activityStage()==ActivityEvents::Stage::Attach;
    if(r.mob->userCount()>0 && !r.mob->isAttached(*r.owner))
      ++st.doubled;
    if(!held)
      ++st.ownerless;
    if(held || final) {
      ++i;
      continue;
      }
    drop(i);
    }
  }
