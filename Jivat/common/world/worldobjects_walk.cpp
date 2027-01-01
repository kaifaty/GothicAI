#include "worldobjects.h"

#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunkmanifest.h"
#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "physics/terrainwindow.h"
#include "settings.h"
#include "frameprofile.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <limits>

void WorldObjects::invalidateNpcOrder() {
  clearWalkIntervals();
  ++npcOrderGeneration;
  heroCache = nullptr;
  npcDispatchDirty = true;
  poseDispatchDirty = true;
  nativePoseOrderDirty = false;
  npcCellsDirty = true;
  npcSortDirty = true;
  idleCadenceInvalid = true;
  npcBodyCandidatesDirty = true;
  simTierBodyValid = false;
  ragdollPrepareOrderDirty = true;
  activeRagdollsOrderDirty = true;
  deadNpcOrderDirty = true;
  nearSpatialDirty = true;
  npcValidSet.invalidate();
  npcInstanceIndex.invalidate();
  latePosesDirty = true;
  }

void WorldObjects::noteNpcTierChange(Npc& npc) {
  if(!npc.inNpcTierChanges) {
    npc.inNpcTierChanges = true;
    npcTierChanges.push_back(&npc);
    }
  }

void WorldObjects::noteNpcPolicyChange(Npc& npc) {
  if(!npc.inNpcPolicyChanges) {
    npc.inNpcPolicyChanges = true;
    npcPolicyChanges.push_back(&npc);
    }
  }

void WorldObjects::clearNpcTierChanges() {
  for(auto* npc:npcTierChanges)
    npc->inNpcTierChanges = false;
  npcTierChanges.clear();
  }

void WorldObjects::clearNpcPolicyChanges() {
  for(auto* npc:npcPolicyChanges)
    npc->inNpcPolicyChanges = false;
  npcPolicyChanges.clear();
  }

void WorldObjects::clearNpcTrackingSets() {
  npcCells.clear();
  deferredNpcCells.clear();
  npcCellChanges.clear();
  cachedLatePoses.clear();
  societyPoseDebts.clear([](Npc& n) -> uint32_t& { return n.societyPoseDebtSlot; });
  npcCombat.clear([](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
  npcBodyCandidates.clear([](Npc& n) -> uint32_t& { return n.npcBodyCandidateSlot; });
  npcNearMembers.clear([](Npc& n) -> uint32_t& { return n.npcNearMemberSlot; });
  npcNearPendingErase.clear();
  nearSpatial.clear();
  nearSpatialDirty = true;
  npcBodyCandidatesOrder.clear();
  npcBodyCandidatesDirty = true;
  bodyCheckDirty = true;
  simTierBodyValid = false;
  npcBodiesSuspended = false;
  clearNpcTierChanges();
  clearNpcPolicyChanges();
  for(auto& npc:npcArr) {
    if(!npc)
      continue;
    npc->inNpcCellMembers = false;
    npc->cellDeferred = false;
    npc->npcCellPoolIdx = uint32_t(-1);
    npc->npcCellActorSlot = uint32_t(-1);
    npc->societyPoseDebtSlot = uint32_t(-1);
    npc->npcCombatSlot = uint32_t(-1);
    npc->npcBodyCandidateSlot = uint32_t(-1);
    npc->npcNearMemberSlot = uint32_t(-1);
    npc->npcPassCellChange = false;
    npc->npcCellChangePending.store(false,std::memory_order_relaxed);
    }
  }

void WorldObjects::removeNpcFromTrackingSets(Npc& npc) {
  if(!npcCellsDirty && npc.inNpcCellMembers) {
    const uint32_t poolIdx = npc.npcCellPoolIdx;
    if(poolIdx!=NpcCellMap::Empty) {
      auto& cell = npcCells.at(poolIdx);
      const uint32_t actorSlot = npc.npcCellActorSlot;
      assert(actorSlot<cell.actors.size() && cell.actors[actorSlot]==&npc);
      const size_t last = cell.actors.size()-1u;
      if(actorSlot!=last) {
        Npc* moved = cell.actors[last];
        cell.actors[actorSlot] = moved;
        moved->npcCellActorSlot = actorSlot;
        }
      cell.actors.pop_back();
      const bool prevDeferred = npc.cellDeferred;
      cell.deferred -= size_t(prevDeferred);
      syncDeferredCell(poolIdx);
      cell.dirtyBounds = true;
      if(prevDeferred)
        latePosesDirty = true;
      if(cell.actors.empty())
        npcCells.erase(npc.npcCellKeyX,npc.npcCellKeyZ);
      }
    }
  npc.inNpcCellMembers = false;
  npc.cellDeferred = false;
  npc.npcCellPoolIdx = uint32_t(-1);
  npc.npcCellActorSlot = uint32_t(-1);
  if(societyPoseDebts.erase(npc,[](Npc& n) -> uint32_t& { return n.societyPoseDebtSlot; }))
    latePosesDirty = true;
  npcCombat.erase(npc,[](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
  if(npcBodyCandidates.erase(npc,[](Npc& n) -> uint32_t& { return n.npcBodyCandidateSlot; })) {
    npcBodyCandidatesDirty = true;
    bodyCheckDirty = true;
    simTierBodyValid = false;
    }
  const bool wasNearMember = npcNearMembers.erase(npc,[](Npc& n) -> uint32_t& { return n.npcNearMemberSlot; });
  if(wasNearMember || npcPoliciesRebuild) {
    nearSpatialDirty = true;
    if(npcNearIterDepth>0)
      npcNearPendingErase.push_back(&npc);
    else
      std::erase(npcNear,&npc);
    }
  if(npc.inNpcTierChanges) {
    std::erase(npcTierChanges,&npc);
    npc.inNpcTierChanges = false;
    }
  if(npc.inNpcPolicyChanges) {
    std::erase(npcPolicyChanges,&npc);
    npc.inNpcPolicyChanges = false;
    }
  if(npc.npcCellChangePending.exchange(false,std::memory_order_relaxed)) {
    std::lock_guard guard(npcCellChangeLock);
    std::erase(npcCellChanges,&npc);
    }
  npc.npcPassCellChange = false;
  }

void WorldObjects::flushPendingNpcNearErase() noexcept {
  if(npcNearPendingErase.empty())
    return;
  nearSpatialDirty = true;
  for(Npc* removed:npcNearPendingErase)
    std::erase(npcNear,removed);
  npcNearPendingErase.clear();
  }

void WorldObjects::syncDeferredCell(uint32_t poolIdx) {
  auto& cell = npcCells.at(poolIdx);
  if(cell.deferred!=0) {
    if(cell.deferredListIdx==size_t(-1)) {
      cell.deferredListIdx = deferredNpcCells.size();
      deferredNpcCells.push_back(poolIdx);
      }
    } else if(cell.deferredListIdx!=size_t(-1)) {
    const size_t idx = cell.deferredListIdx;
    const uint32_t movedPoolIdx = deferredNpcCells.back();
    deferredNpcCells[idx] = movedPoolIdx;
    npcCells.at(movedPoolIdx).deferredListIdx = idx;
    deferredNpcCells.pop_back();
    cell.deferredListIdx = size_t(-1);
    }
  }

void WorldObjects::noteNpcCellChange(Npc& npc) {
  if(!inAnimPass)
    noteNearSpatialMoved(npc);
  if(!inAnimPass && !npcDispatchDirty && npc.societyDispatchIndex<npcSpatial.size())
    npcSpatial.updatePosition(npc.societyDispatchIndex,npc.position(),bool(npc.walkInterval));
  if(npcCellsDirty || !npc.inNpcCellMembers)
    return;
  if(npc.npcCellChangePending.exchange(true,std::memory_order_acq_rel))
    return;
  if(inAnimPass) {
    npc.npcPassCellChange = true;
    anyPassCellChanges.store(true,std::memory_order_relaxed);
    return;
    }
  std::lock_guard guard(npcCellChangeLock);
  npcCellChanges.push_back(&npc);
  ++npcCellChangeSeq;
  }

void WorldObjects::updateNpcCell(Npc& npc) {
  npc.npcCellChangePending.store(false,std::memory_order_relaxed);
  const bool hasPrevious = npc.inNpcCellMembers;
  npc.inNpcCellMembers = true;
  const auto position = npc.position();
  const auto chunk = ChunkId::fromPosition(position.x,position.z);
  const NpcCellKey key{chunk.x,chunk.z};
  const NpcCellKey prevKey{npc.npcCellKeyX,npc.npcCellKeyZ};
  const auto override = npc.simTierOverride();
  const auto policy = npc.processPolicy();
  const bool combat = !npc.farOpponent && npc.target()!=nullptr;
  const bool bodyCandidate = !npc.farOpponent && !npc.logicalPhysics() && (npc.hasCampfireActivity() || npc.bodySuspended() ||
      (AnimationLod::config().enabled && NpcSimTiers::mode()==NpcSimTiers::Mode::Auto && npc.hasRestingBodyActivity()));
  const bool needsTierUpdate = !npcPhysicsCenters.empty() && npc.npcCellPosition!=position &&
    (npc.logicalPhysics()!=(npc.simTier()==NpcSimTier::Simplified) ||
     inNpcPhysicsRange(position)==npc.logicalPhysics());
  const bool playerChanged = (npc.npcCellPolicy==NpcProcessPolicy::Player)!=npc.isPlayer();
  if(!hasPrevious || prevKey!=key || npc.npcCellTierOverride!=override || needsTierUpdate || playerChanged)
    noteNpcTierChange(npc);
  if(hasPrevious && (npc.npcCellPosition!=position || npc.npcCellPolicy!=policy)) {
    // Even a small step can cross the outer ring of a stationary player.
    const bool farMove = npc.npcCellPolicy==NpcProcessPolicy::AiFar2 && policy==npc.npcCellPolicy &&
                         npcPolicyDistance2(position)>=6000.f*6000.f;
    if(!farMove)
      noteNpcPolicyChange(npc);
    }
  if(combat!=npc.inNpcCombat()) {
    if(combat)
      npcCombat.insert(npc,[](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
    else
      npcCombat.erase(npc,[](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
    }
  if(bodyCandidate!=npc.inNpcBodyCandidates()) {
    if(bodyCandidate)
      npcBodyCandidates.insert(npc,[](Npc& n) -> uint32_t& { return n.npcBodyCandidateSlot; });
    else
      npcBodyCandidates.erase(npc,[](Npc& n) -> uint32_t& { return n.npcBodyCandidateSlot; });
    npcBodyCandidatesDirty = true;
    bodyCheckDirty = true;
    simTierBodyValid = false;
    } else if(bodyCandidate) {
    simTierBodyValid = false;
    if(npc.bodySuspended() && (!hasPrevious || npc.npcCellPosition!=position || npc.npcCellPolicy!=policy))
      bodyCheckDirty = true;
    }
  const bool deferred = npc.hasDeferredAnimation() || npc.societyWalkOwned() ||
                        (npc.farOpponent && npc.logicalPhysics());
  Tempest::Vec3 lo = position, hi = position;
  if(deferred) {
    AnimationLod::View::bodyBounds(npc,lo,hi);
    if(npc.walkInterval) {
      lo += npc.walkInterval->lo-position;
      hi += npc.walkInterval->hi-position;
      }
    lo = {std::min(lo.x,position.x),std::min(lo.y,position.y),std::min(lo.z,position.z)};
    hi = {std::max(hi.x,position.x),std::max(hi.y,position.y),std::max(hi.z,position.z)};
    }
  const bool prevDeferred = npc.cellDeferred;
  const auto prevLo = npc.cellLo;
  const auto prevHi = npc.cellHi;
  npc.cellDeferred = deferred;
  npc.cellLo = lo;
  npc.cellHi = hi;
  const bool wantDebt = deferred && npc.hasSocietyAnimationDebt();
  if(wantDebt!=npc.inSocietyPoseDebts()) {
    if(wantDebt)
      societyPoseDebts.insert(npc,[](Npc& n) -> uint32_t& { return n.societyPoseDebtSlot; });
    else
      societyPoseDebts.erase(npc,[](Npc& n) -> uint32_t& { return n.societyPoseDebtSlot; });
    latePosesDirty = true;
    }

  if(hasPrevious) {
    const uint32_t prevPoolIdx = npc.npcCellPoolIdx;
    auto& prevCell = npcCells.at(prevPoolIdx);
    if(prevKey==key) {
      if(prevDeferred!=deferred || (deferred && (prevLo!=lo || prevHi!=hi))) {
        prevCell.deferred -= size_t(prevDeferred);
        prevCell.deferred += size_t(deferred);
        syncDeferredCell(prevPoolIdx);
        prevCell.dirtyBounds = true;
        latePosesDirty = true;
        }
      npc.npcCellPosition = position;
      npc.npcCellTierOverride = override;
      npc.npcCellPolicy = policy;
      return;
      }
    const uint32_t actorSlot = npc.npcCellActorSlot;
    assert(actorSlot<prevCell.actors.size() && prevCell.actors[actorSlot]==&npc);
    const size_t last = prevCell.actors.size()-1u;
    if(actorSlot!=last) {
      Npc* moved = prevCell.actors[last];
      prevCell.actors[actorSlot] = moved;
      moved->npcCellActorSlot = actorSlot;
      }
    prevCell.actors.pop_back();
    prevCell.deferred -= size_t(prevDeferred);
    syncDeferredCell(prevPoolIdx);
    prevCell.dirtyBounds = true;
    if(prevDeferred || deferred)
      latePosesDirty = true;
    if(prevCell.actors.empty())
      npcCells.erase(prevKey.first,prevKey.second);
    npc.npcCellPoolIdx = uint32_t(-1);
    npc.npcCellActorSlot = uint32_t(-1);
    }

  const uint32_t poolIdx = npcCells.getOrCreate(key.first,key.second);
  auto& cell = npcCells.at(poolIdx);
  const uint32_t actorSlot = uint32_t(cell.actors.size());
  cell.actors.push_back(&npc);
  cell.deferred += size_t(deferred);
  syncDeferredCell(poolIdx);
  cell.dirtyBounds = true;
  if(deferred)
    latePosesDirty = true;
  npc.npcCellKeyX = key.first;
  npc.npcCellKeyZ = key.second;
  npc.npcCellPosition = position;
  npc.npcCellTierOverride = override;
  npc.npcCellPolicy = policy;
  npc.npcCellPoolIdx = poolIdx;
  npc.npcCellActorSlot = actorSlot;
  }

void WorldObjects::refreshNpcCells() {
  // The animation workers have joined and NPC list mutations are on this thread.
  if(npcCellsDirty) {
    npcCellChanges.clear();
    npcCells.clear();
    deferredNpcCells.clear();
    cachedLatePoses.clear();
    societyPoseDebts.clear([](Npc& n) -> uint32_t& { return n.societyPoseDebtSlot; });
    clearNpcTierChanges();
    clearNpcPolicyChanges();
    npcCombat.clear([](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
    npcBodyCandidates.clear([](Npc& n) -> uint32_t& { return n.npcBodyCandidateSlot; });
    npcBodyCandidatesDirty = true;
    bodyCheckDirty = true;
    simTierBodyValid = false;
    ++npcCellChangeSeq;
    npcTiersRebuild = true;
    npcPoliciesRebuild = true;
    latePosesDirty = true;
    for(auto& npc:npcArr) {
      npc->inNpcCellMembers = false;
      npc->cellDeferred = false;
      npc->societyPoseDebtSlot = uint32_t(-1);
      npc->npcCombatSlot = uint32_t(-1);
      npc->npcBodyCandidateSlot = uint32_t(-1);
      npc->inNpcTierChanges = false;
      npc->inNpcPolicyChanges = false;
      npc->npcCellPoolIdx = uint32_t(-1);
      npc->npcCellActorSlot = uint32_t(-1);
      npc->npcPassCellChange = false;
      npc->npcCellChangePending.store(false,std::memory_order_relaxed);
      }
    for(auto& npc:npcArr)
      updateNpcCell(*npc);
    npcCellsDirty = false;
    return;
    }
  for(auto* npc:npcCellChanges)
    updateNpcCell(*npc);
  npcCellChanges.clear();
  }

const std::vector<Npc*>& WorldObjects::collectLatePoses(const AnimationLod::View& view, bool persistent) {
  refreshSocietyDispatch();
  refreshNpcCells();
  const bool viewChanged = !latePoseView || !latePoseView->sameView(view);
  if(viewChanged) {
    latePoseView = view;
    ++latePoseViewRevision;
    latePosesDirty = true;
    }
  if(!latePosesDirty && cachedLatePosesPersistent==persistent)
    return cachedLatePoses;
  cachedLatePoses.clear();
  for(uint32_t poolIdx:deferredNpcCells) {
    auto& cell = npcCells.at(poolIdx);
    if(cell.deferred==0)
      continue;
    if(cell.dirtyBounds) {
      bool first = true;
      for(auto* npc:cell.actors) {
        if(!npc->cellDeferred)
          continue;
        if(first) {
          cell.lo = npc->cellLo;
          cell.hi = npc->cellHi;
          first = false;
          } else {
          cell.lo = {std::min(cell.lo.x,npc->cellLo.x),std::min(cell.lo.y,npc->cellLo.y),std::min(cell.lo.z,npc->cellLo.z)};
          cell.hi = {std::max(cell.hi.x,npc->cellHi.x),std::max(cell.hi.y,npc->cellHi.y),std::max(cell.hi.z,npc->cellHi.z)};
          }
        }
      }
    if(cell.dirtyBounds || cell.viewRevision!=latePoseViewRevision) {
      cell.couldSee     = view.couldSee(cell.lo,cell.hi);
      cell.viewRevision = latePoseViewRevision;
      cell.dirtyBounds  = false;
      }
    if(!cell.couldSee)
      continue;
    for(auto* npc:cell.actors)
      if(npc->societyWalkOwned() || (npc->farOpponent && npc->logicalPhysics()) ||
         (npc->hasDeferredAnimation() && !npc->hasSocietyAnimationDebt()))
        cachedLatePoses.push_back(npc);
    }
  // Society can resume a pose for an interaction outside the view.
  for(auto* npc:societyPoseDebts)
    if(!npc->societyWalkOwned() && (!persistent || !npc->societyPoseSuspended))
      cachedLatePoses.push_back(npc);
  std::sort(cachedLatePoses.begin(),cachedLatePoses.end(),[](const Npc* a,const Npc* b) {
    return a->societyDispatchIndex<b->societyDispatchIndex;
    });
  cachedLatePosesPersistent = persistent;
  latePosesDirty = false;
  return cachedLatePoses;
  }

void WorldObjects::orderNpcCandidates(const std::vector<Npc*>& candidates) {
  refreshSocietyDispatch();
  npcSpatialOrder.assign(candidates.begin(),candidates.end());
  std::sort(npcSpatialOrder.begin(),npcSpatialOrder.end(),[](const Npc* a,const Npc* b) {
    return a->societyDispatchIndex<b->societyDispatchIndex;
    });
  }

bool WorldObjects::inNpcPhysicsRange(const Tempest::Vec3& position) const {
  for(const auto& center:npcPhysicsCenters)
    if(NpcSimTiers::inPhysicsRange(center,position))
      return true;
  return false;
  }

void WorldObjects::updateSimTiers() {
  updateSimTiers(false);
  }

void WorldObjects::updateSimTiers(bool beforeTick) {
  updateSimTiers(beforeTick, owner.npcPhysicsStreaming());
  }

void WorldObjects::updateSimTiers(bool beforeTick, bool physics) {
  FrameProfile::Scope timing(FrameProfile::Zone::NpcPreTick);
  if(beforeTick && npcSortDirty) {
    const auto less = [](const auto& a,const auto& b) { return a->handle().id<b->handle().id; };
    if(!std::is_sorted(npcArr.begin(),npcArr.end(),less)) {
      FrameProfile::Scope sorting(FrameProfile::Zone::NpcSort);
      invalidateNpcOrder();
      std::sort(npcArr.begin(),npcArr.end(),less);
      for(size_t i=0; i<npcArr.size(); ++i)
        npcArr[i]->npcOrderSeq = uint64_t(i);
      nextNpcOrderSeq = uint64_t(npcArr.size());
      }
    npcSortDirty = false;
    }
  refreshNpcCells();
  const auto  mode      = physics ? NpcSimTiers::Mode::Physics : NpcSimTiers::mode();
  const auto* residency = physics ? nullptr : owner.chunkResidency();
  const auto* pl        = owner.player();
  const bool  fixture   = npcSimulationFixtureActive();
  std::optional<std::pair<ChunkId,ChunkId>> focus;
  if(residency && residency->viewKnown()) {
    const auto& h = residency->viewHero();
    const auto& c = residency->viewCamera();
    focus = std::pair{ChunkId::fromPosition(h.x,h.z),ChunkId::fromPosition(c.x,c.z)};
    }
  const auto cellTiers = [&](NpcCellKey key) {
    return std::array{
      NpcSimTiers::desired(mode,false,false,residency,{key.first,key.second},NpcSimTier::Full),
      NpcSimTiers::desired(mode,false,false,residency,{key.first,key.second},NpcSimTier::Simplified)};
    };
  const bool recount = npcTiersRebuild;
  const bool empty = physics && owner.emptyPhysicsWindow();
  const bool active = physics && owner.hasPlayers();
  const bool wasActive = !npcPhysicsCenters.empty();
  const bool all = recount || !beforeTick || fixture || npcTierFixture || npcTierHero!=pl ||
                   mode!=simTiers.mode || empty!=npcPhysicsEmpty || active!=wasActive;
  if(empty!=npcPhysicsEmpty)
    npcPoliciesRebuild = true;
  npcPhysicsEmpty = empty;
  // Visit only old and new neighbourhoods. A jump never scans intervening
  // cells. Overlap and reordered participants share the same candidate set.
  const auto visit = [&](const TerrainDemand& area,const TerrainDemand* skip,const Tempest::Vec3* next) {
    for(int64_t x=area.requiredLo.x;x<=area.requiredHi.x;++x)
      for(int64_t z=area.requiredLo.z;z<=area.requiredHi.z;++z) {
        if(skip && x>=skip->requiredLo.x && x<=skip->requiredHi.x &&
           z>=skip->requiredLo.z && z<=skip->requiredHi.z)
          continue;
        const auto* cell=npcCells.find(int32_t(x),int32_t(z));
        if(cell==nullptr) continue;
        for(auto* actor:cell->actors)
          if(actor->logicalPhysics()==(next && NpcSimTiers::inPhysicsRange(*next,actor->position())))
            noteNpcTierChange(*actor);
        }
    };
  const auto area = [](const Tempest::Vec3& p) {
    return World::terrainDemand(p,NpcSimTiers::PhysicsRadius,0,0,0);
    };
  size_t count = 0;
  const auto addCenter = [&](const Tempest::Vec3& at) {
    if(count==npcPhysicsCenters.size()) {
      if(!all)
        visit(area(at),nullptr,&at);
      npcPhysicsCenters.push_back(at);
      } else {
      auto& old=npcPhysicsCenters[count];
      if(!all && (at.x!=old.x || at.z!=old.z)) {
        const auto before=area(old);
        visit(before,nullptr,&at);
        visit(area(at),&before,&at);
        }
      old=at;
      }
    ++count;
    };
  if(physics) {
    if(pl)
      addCenter(owner.physicsFocus());
    for(const auto& entry:owner.otherPlayers)
      addCenter(entry.second->position());
    }
  if(!all)
    for(size_t i=count;i<npcPhysicsCenters.size();++i)
      visit(area(npcPhysicsCenters[i]),nullptr,nullptr);
  npcPhysicsCenters.resize(count);
  const auto actorTier=[&](const Npc& npc) {
    if(empty)
      return NpcSimTier::Simplified;
    if(!active || &npc==pl || npc.isPlayer())
      return NpcSimTier::Full;
    // The transition fixture can drop an actor's body early. An override
    // must never force a body into an unprepared cell.
    if(npc.simTierOverride()==NpcSimTier::Simplified)
      return NpcSimTier::Simplified;
    return (fixture && keepsFullSimulation(npc)) || inNpcPhysicsRange(npc.position()) ?
           NpcSimTier::Full : NpcSimTier::Simplified;
    };
  const bool focusChanged = npcTierFocus!=focus || npcTierResidency!=residency;
  if(focusChanged) {
    // Only Near matters to simulation. Far and Outside can change within a
    // focus cell without changing either tier outcome.
    for(uint32_t poolIdx:npcCells.active()) {
      auto& cell = npcCells.at(poolIdx);
      const auto next = cellTiers({cell.cx,cell.cz});
      if(cell.tiers!=next && !all)
        for(auto* npc:cell.actors)
          noteNpcTierChange(*npc);
      cell.tiers = next;
      }
    }
  npcTierFocus = focus;
  npcTierResidency = residency;
  npcTierHero = pl;
  npcTierFixture = fixture;

  if(all) {
    npcSpatialOrder.clear();
    for(auto& npc:npcArr)
      npcSpatialOrder.push_back(npc.get());
    } else {
    if(beforeTick)
      for(auto* npc:npcCombat)
        noteNpcTierChange(*npc);
    if(npcTierChanges.size()>1)
      orderNpcCandidates(npcTierChanges);
    else
      npcSpatialOrder.assign(npcTierChanges.begin(),npcTierChanges.end());
    }
  clearNpcTierChanges();
  npcTiersRebuild = false;

  size_t full = recount ? 0 : simTiers.full;
  uint64_t toFull = 0, toSimplified = 0;
  for(auto* ptr:npcSpatialOrder) {
    auto& npc = *ptr;
    const NpcCellKey key{npc.npcCellKeyX,npc.npcCellKeyZ};
    auto& cell = npcCells.at(npc.npcCellPoolIdx);
    if(!cell.tiers)
      cell.tiers = cellTiers(key);
    const bool hero = (&npc==pl || npc.isPlayer());
    const bool keep = fixture && keepsFullSimulation(npc);
    const auto prev = npc.simTier();
    const auto next = physics ? actorTier(npc) : hero || keep ? NpcSimTier::Full :
                      npc.simTierOverride().value_or((*cell.tiers)[size_t(prev)]);
    if(npc.hasSimTier() && next!=prev) {
      if(next==NpcSimTier::Full)
        ++toFull;
      else
        ++toSimplified;
      }
    if(!recount && npc.hasSimTier())
      full -= size_t(prev==NpcSimTier::Full);
    // The last remote player left a world with permanently resident terrain.
    if(!physics && simTiers.mode==NpcSimTiers::Mode::Physics && !npc.inTransit())
      npc.setLogicalPhysics(false);
    npc.publishSimTier(next,physics);
    full += size_t(next==NpcSimTier::Full);
    if(npc.farOpponent)
      continue;
    if(beforeTick && npc.target()!=nullptr)
      npc.refreshMeleeFighter();
    }

  if(physics || npcBodyCandidates.empty()) {
    npcBodiesSuspended = false;
    simTierBodyValid = false;
    } else {
    const bool animLodEnabled = AnimationLod::config().enabled;
    const bool heroMoved = simTierBodyHero!=pl || (pl!=nullptr && pl->position()!=simTierBodyHeroPos);
    const bool baseDirty = all || focusChanged || toFull!=0 || toSimplified!=0 || !simTierBodyValid ||
                           npcBodyCandidatesDirty || npcDispatchDirty ||
                           simTierBodyMode!=mode || simTierBodyResidency!=residency ||
                           simTierBodyAnimLodEnabled!=animLodEnabled || heroMoved ||
                           BodyObservations::watchedCount()!=0 || isFrozenWorld();
    bool needBodyScan = baseDirty;
    std::optional<AnimationLod::View> bodyView;
    bool hasBodyView = false;
    if(!needBodyScan) {
      if(mode!=NpcSimTiers::Mode::Auto || residency==nullptr) {
        needBodyScan = npcBodiesSuspended || (simTierBodyHasTimedWait && simTierBodyTick!=owner.tickCount());
        } else if(!simTierBodyHasSimplified && !npcBodiesSuspended) {
        needBodyScan = simTierBodyHasTimedWait && simTierBodyTick!=owner.tickCount();
        } else if(simTierBodyTick!=owner.tickCount() || simTierBodyWorldTime!=owner.time()) {
        needBodyScan = true;
        } else {
        bodyView.emplace();
        hasBodyView = makeAnimationLodView(*bodyView);
        needBodyScan = !hasBodyView || !simTierBodyView || !simTierBodyView->sameView(*bodyView);
        }
      }
    if(needBodyScan) {
      if(npcBodyCandidatesDirty || npcDispatchDirty) {
        refreshSocietyDispatch();
        npcBodyCandidatesOrder.assign(npcBodyCandidates.begin(),npcBodyCandidates.end());
        std::sort(npcBodyCandidatesOrder.begin(),npcBodyCandidatesOrder.end(),[](const Npc* a,const Npc* b) {
          return a->societyDispatchIndex<b->societyDispatchIndex;
          });
        npcBodyCandidatesDirty = false;
        }
      npcBodiesSuspended       = false;
      simTierBodyHasSimplified = false;
      simTierBodyHasTimedWait  = false;
      for(auto* ptr:npcBodyCandidatesOrder) {
        auto& npc = *ptr;
        if(npc.farOpponent)
          continue;
        bool suspend = false;
        bool resting = false;
        const bool campfire = npc.hasCampfireActivity();
        const bool restActivity = animLodEnabled && npc.hasRestingBodyActivity();
        if(!campfire && !restActivity)
          noteNpcCellChange(npc); // A timed wait can expire without another change to the cell.
        if(npc.waitTime>owner.tickCount())
          simTierBodyHasTimedWait = true;
        const auto next = npc.simTier();
        if(next==NpcSimTier::Simplified)
          simTierBodyHasSimplified = true;
        if(mode==NpcSimTiers::Mode::Auto && residency && next==NpcSimTier::Simplified) {
          resting = !campfire && restActivity && npc.canSuspendRestingBody() && npc.canPauseDistantPose(0);
          if(resting || (campfire && npc.canSuspendCampfireBody())) {
            if(!bodyView) {
              bodyView.emplace();
              hasBodyView = makeAnimationLodView(*bodyView);
              }
            suspend = hasBodyView && !bodyNeedsSimulation(npc,*bodyView,resting);
            }
          }
        if(suspend)
          npcBodiesSuspended |= npc.suspendDistantBody(resting);
        else if(npc.bodySuspended())
          npc.resumeBody();
        }
      if(hasBodyView)
        simTierBodyView = *bodyView;
      else
        simTierBodyView.reset();
      simTierBodyHero           = pl;
      simTierBodyHeroPos        = pl!=nullptr ? pl->position() : Tempest::Vec3{};
      simTierBodyMode           = mode;
      simTierBodyResidency      = residency;
      simTierBodyAnimLodEnabled = animLodEnabled;
      simTierBodyTick           = owner.tickCount();
      simTierBodyWorldTime      = owner.time();
      simTierBodyValid          = true;
      }
    }
#ifndef NDEBUG
  for(const auto& ptr:npcArr) {
    const auto& npc = *ptr;
    const auto pos  = npc.position();
    const bool hero = &npc==pl || npc.isPlayer();
    const bool keep = keepsFullSimulation(npc);
    const auto expected = physics ? actorTier(npc) : !hero && !keep && npc.simTierOverride() ? *npc.simTierOverride() :
                          NpcSimTiers::desired(mode,hero,keep,residency,ChunkId::fromPosition(pos.x,pos.z),npc.simTier());
    assert(npc.simTier()==expected);
    assert(!physics || (npc.logicalPhysics()==(expected==NpcSimTier::Simplified || npc.inTransit()) &&
                        (!npc.logicalPhysics() || (npc.bodySuspended() && !npc.ragdoll && !npc.living))));
    }
#endif
  simTiers.mode                = mode;
  simTiers.full                = full;
  simTiers.simplified          = npcArr.size()-full;
  simTiers.toFull             += toFull;
  simTiers.toSimplified       += toSimplified;
  simTiers.transitionsLastTick = toFull+toSimplified;
  FrameProfile::add(FrameProfile::Amount::NpcFull,full);
  FrameProfile::add(FrameProfile::Amount::NpcSimplified,npcArr.size()-full);
  FrameProfile::add(FrameProfile::Amount::NpcTierTransitions,toFull+toSimplified);
  FrameProfile::add(FrameProfile::Amount::NpcTierCandidates,npcSpatialOrder.size());
  }

float WorldObjects::npcPolicyDistance2(const Tempest::Vec3& pos) const {
  // Keep server startup and permanent terrain active. Once the last
  // streamed area is evicted, no actor has a nearby participant.
  if(npcPolicyCenters.empty())
    return npcPhysicsEmpty ? std::numeric_limits<float>::infinity() : 0.f;
  float d = (pos-npcPolicyCenters.front()).quadLength();
  for(size_t i=1; i<npcPolicyCenters.size(); ++i)
    d = std::min(d,(pos-npcPolicyCenters[i]).quadLength());
  return d;
  }

void WorldObjects::updateNpcPolicies(const Npc* player, const Tempest::Vec3& position) {
  FrameProfile::Scope timing(FrameProfile::Zone::NpcPolicy);
  refreshNpcCells();
  const bool fixture = npcSimulationFixtureActive();
  // A camera is only a fallback for a client without participants.
  const bool primary = player || (owner.otherPlayers.empty() && GameHost::inst().sessionCamera(owner.gameSession()));
  const bool unbounded = !primary && owner.otherPlayers.empty();
  const bool full = npcPoliciesRebuild || fixture || npcPolicyFixture || player!=npcPolicyHero ||
                    unbounded!=npcPolicyCenters.empty();
  bool nearChanged = npcPoliciesRebuild;
  if(npcPoliciesRebuild)
    npcNearMembers.clear([](Npc& n) -> uint32_t& { return n.npcNearMemberSlot; });

  // Revisit both ends of a move, including a teleport or a departing player.
  // Overlapping cells feed the same deduplicated change list.
  const auto collect = [&](const Tempest::Vec3& pos, const Tempest::Vec3* previous) {
    const auto lo = ChunkId::fromPosition(pos.x-6000.f,pos.z-6000.f);
    const auto hi = ChunkId::fromPosition(pos.x+6000.f,pos.z+6000.f);
    if(previous) {
      const auto a = ChunkId::fromPosition(previous->x-6000.f,previous->z-6000.f);
      const auto b = ChunkId::fromPosition(previous->x+6000.f,previous->z+6000.f);
      if(a.x==lo.x && a.z==lo.z && b.x==hi.x && b.z==hi.z)
        return;
      }
    for(int32_t x=lo.x; x<=hi.x; ++x)
      for(int32_t z=lo.z; z<=hi.z; ++z)
        if(const auto* cell = npcCells.find(x,z))
          for(auto* npc:cell->actors)
            noteNpcPolicyChange(*npc);
    };
  size_t count = 0;
  const auto addCenter = [&](const Tempest::Vec3& pos) {
    if(count==npcPolicyCenters.size()) {
      if(!full)
        collect(pos,nullptr);
      npcPolicyCenters.push_back(pos);
      } else {
      auto& old = npcPolicyCenters[count];
      if(!full && old!=pos) {
        collect(pos,nullptr);
        collect(old,&pos);
        }
      old = pos;
      }
    ++count;
    };
  if(primary)
    addCenter(position);
  for(auto& entry:owner.otherPlayers)
    addCenter(entry.second->position());
  if(full) {
    npcSpatialOrder.clear();
    for(auto& npc:npcArr)
      npcSpatialOrder.push_back(npc.get());
    } else {
    for(size_t i=count; i<npcPolicyCenters.size(); ++i)
      collect(npcPolicyCenters[i],nullptr);
    npcSpatialOrder.assign(npcPolicyChanges.begin(),npcPolicyChanges.end());
    }
  npcPolicyCenters.resize(count);
  clearNpcPolicyChanges();
  npcPoliciesRebuild = false;
  npcPolicyHero = player;
  npcPolicyFixture = fixture;

  for(auto* npc:npcSpatialOrder) {
    const float dist = npcPolicyDistance2(npc->position());
    if(dist<NpcNearPolicyRadius*NpcNearPolicyRadius || (fixture && keepsNearPolicy(*npc))) {
      if(npcNearMembers.insert(*npc,[](Npc& n) -> uint32_t& { return n.npcNearMemberSlot; }))
        nearChanged = true;
      if(!npc->isPlayer())
        npc->setProcessPolicy(NpcProcessPolicy::AiNormal);
      } else {
      if(npcNearMembers.erase(*npc,[](Npc& n) -> uint32_t& { return n.npcNearMemberSlot; }))
        nearChanged = true;
      if(!npc->isPlayer())
        npc->setProcessPolicy(dist<6000.f*6000.f ? NpcProcessPolicy::AiFar : NpcProcessPolicy::AiFar2);
      }
    }
  FrameProfile::add(FrameProfile::Amount::NpcPolicyCandidates,npcSpatialOrder.size());
  if(nearChanged) {
    orderNpcCandidates(npcNearMembers.vector());
    npcNear.assign(npcSpatialOrder.begin(),npcSpatialOrder.end());
    npcNearPendingErase.clear();
    nearSpatialDirty = true;
    }
#ifndef NDEBUG
  size_t near = 0;
  for(const auto& ptr:npcArr) {
    const auto dist = npcPolicyDistance2(ptr->position());
    if(dist<NpcNearPolicyRadius*NpcNearPolicyRadius || keepsNearPolicy(*ptr)) {
      assert(near<npcNear.size() && npcNear[near++]==ptr.get());
      assert(ptr->isPlayer() || ptr->processPolicy()==NpcProcessPolicy::AiNormal);
      } else {
      assert(ptr->isPlayer() || ptr->processPolicy()==(dist<6000.f*6000.f ? NpcProcessPolicy::AiFar : NpcProcessPolicy::AiFar2));
      }
    }
  assert(near==npcNear.size());
#endif
  }

void WorldObjects::noteNpcRagdoll(Npc& npc, bool active) {
  if(active==npc.inActiveRagdolls)
    return;
  npc.inActiveRagdolls = active;
  if(active) {
    activeRagdolls.push_back(&npc);
    activeRagdollsOrderDirty = true;
    } else {
    std::erase(activeRagdolls,&npc);
    }
  }

Npc* WorldObjects::npcForRagdoll(const Ragdoll& body) const {
  for(auto* npc:activeRagdolls)
    if(npc->ragdollBody()==&body)
      return npc;
  return nullptr;
  }

void WorldObjects::noteNearSpatialMoved(const Npc& npc) noexcept {
  if(nearSpatialDirty || !npc.inNpcNearMembers())
    return;
  const auto pos = npc.position();
  if(!nearSpatial.matchesSlotPosition(npc.npcNearMemberSlot,pos.x,pos.y,pos.z))
    nearSpatialDirty = true;
  }

const NearNpcSpatial& WorldObjects::nearNpcSpatial() const {
  const bool walkStale = nearSpatial.hasWalkInterval &&
                         (nearSpatial.walkFrame != walkEpoch.frame ||
                          nearSpatial.walkPassed != walkEpoch.passed);
  if(nearSpatialDirty || walkStale) {
    nearSpatial.rebuild(
        npcNear.size(),
        npcNearMembers.size(),
        [this](size_t i, float& outX, float& outY, float& outZ,
               bool& outDead, bool& outWalk, uint32_t& outSlot) noexcept -> bool {
          const Npc* ptr = npcNear[i];
          if(ptr == nullptr || isPendingNpcNearErase(ptr) || !ptr->inNpcNearMembers())
            return false;
          const auto pos = ptr->position();
          outX    = pos.x;
          outY    = pos.y;
          outZ    = pos.z;
          outDead = ptr->isDead();
          outWalk = bool(ptr->walkInterval);
          outSlot = ptr->npcNearMemberSlot;
          return true;
          },
        walkEpoch.frame,
        walkEpoch.passed);
    nearSpatialDirty = false;
    if(nearestQueryProbe != nullptr)
      ++nearestQueryProbe->spatialBuilds;
    }
  return nearSpatial;
  }

void WorldObjects::noteNpcRagdollPrepare(Npc& npc) {
  if(!npc.inNpcArr || npc.societySleeping || npc.walkInterval || npc.farOpponent!=nullptr ||
     npc.ragdollPrepareIdx!=uint32_t(-1))
    return;
  npc.ragdollPrepareIdx = uint32_t(ragdollPrepareNpcs.size());
  ragdollPrepareNpcs.push_back(&npc);
  ragdollPrepareOrderDirty = true;
  }

void WorldObjects::removeNpcRagdollPrepare(Npc& npc) {
  const uint32_t idx = npc.ragdollPrepareIdx;
  if(idx==uint32_t(-1))
    return;
  if(idx<ragdollPrepareNpcs.size() && ragdollPrepareNpcs[idx]==&npc) {
    const size_t last = ragdollPrepareNpcs.size()-1;
    if(idx!=last) {
      Npc* moved = ragdollPrepareNpcs[last];
      ragdollPrepareNpcs[idx] = moved;
      moved->ragdollPrepareIdx = idx;
      ragdollPrepareOrderDirty = true;
      }
    ragdollPrepareNpcs.pop_back();
    }
  npc.ragdollPrepareIdx = uint32_t(-1);
  }

uint32_t WorldObjects::currentRagdollPreparePolicyStamp() const {
  const auto& flags = Settings::physicsFlags();
  uint32_t stamp = 0;
  if(flags.ragdoll)                      stamp |= 1u << 0;
  if(flags.livingBodies)                 stamp |= 1u << 1;
  if(flags.spellPhysics)                 stamp |= 1u << 2;
  if(flags.arrowPhysics)                 stamp |= 1u << 3;
  if(flags.arrowSticking)                stamp |= 1u << 4;
  if(flags.questGuard)                   stamp |= 1u << 5;
  if(flags.meleeReactions)               stamp |= 1u << 6;
  if(Npc::simplifiedMovementEnabled())   stamp |= 1u << 7;
  if(BodyObservations::watchedCount()!=0) stamp |= 1u << 8;
  if(npcSimulationFixtureActive())       stamp |= 1u << 9;
  if(flags.highFallRagdoll)              stamp |= 1u << 10;
  return stamp;
  }

void WorldObjects::resyncRagdollPrepareCandidates() {
  for(Npc* npc : ragdollPrepareNpcs)
    if(npc!=nullptr)
      npc->ragdollPrepareIdx = uint32_t(-1);
  ragdollPrepareNpcs.clear();
  for(size_t word=0; word<nativeNpcMask.size(); ++word) {
    uint64_t bits = nativeNpcMask[word];
    while(bits!=0) {
      const auto idx = word*64 + size_t(std::countr_zero(bits));
      bits &= bits-1;
      auto& npc = *npcArr[idx];
      if(!npc.canParkRagdollPrepare()) {
        npc.ragdollPrepareIdx = uint32_t(ragdollPrepareNpcs.size());
        ragdollPrepareNpcs.push_back(&npc);
        }
      }
    }
  ragdollPrepareOrderDirty = false;
  }

void WorldObjects::noteNpcMeleeWindow(Npc& npc, bool active) {
  if(active==npc.inActiveMeleeWindows)
    return;
  npc.inActiveMeleeWindows = active;
  if(active)
    activeMeleeWindows.push_back(&npc);
  else
    std::erase(activeMeleeWindows,&npc);
  }

void WorldObjects::noteNpcInstanceChange(Npc& npc) {
  if(!npcDispatchDirty && npc.societyDispatchIndex<npcSpatial.size())
    npcSpatial.updateInstance(npc.societyDispatchIndex,npc.instanceSymbol());
  npcInstanceIndex.invalidate();
  }

void WorldObjects::noteNpcCombat(Npc& npc) {
  if(npcCellsDirty)
    return;
  const bool combat = !npc.farOpponent && npc.target()!=nullptr;
  if(combat==npc.inNpcCombat())
    return;
  if(combat)
    npcCombat.insert(npc,[](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
  else
    npcCombat.erase(npc,[](Npc& n) -> uint32_t& { return n.npcCombatSlot; });
  }

void WorldObjects::prepareRagdolls() {
  refreshSocietyDispatch();
  const uint32_t stamp = currentRagdollPreparePolicyStamp();
  if(stamp!=ragdollPreparePolicyStamp) {
    ragdollPreparePolicyStamp = stamp;
    resyncRagdollPrepareCandidates();
    }
  if(ragdollPrepareNpcs.empty()) {
    lastRagdollPrepareVisitedCount = 0;
    return;
    }
  if(ragdollPrepareOrderDirty && ragdollPrepareNpcs.size()>1) {
    std::sort(ragdollPrepareNpcs.begin(),ragdollPrepareNpcs.end(),[](const Npc* a,const Npc* b) {
      return a->societyDispatchIndex<b->societyDispatchIndex;
      });
    for(size_t k=0; k<ragdollPrepareNpcs.size(); ++k)
      ragdollPrepareNpcs[k]->ragdollPrepareIdx = uint32_t(k);
    }
  ragdollPrepareOrderDirty = false;
  ragdollPrepareScratch.assign(ragdollPrepareNpcs.begin(),ragdollPrepareNpcs.end());
  size_t visited = 0;
  for(Npc* npc : ragdollPrepareScratch) {
    if(!npc->inNpcArr || npc->societySleeping || npc->walkInterval || npc->farOpponent!=nullptr) {
      removeNpcRagdollPrepare(*npc);
      continue;
      }
    ++visited;
    npc->prepareRagdollAndLiving();
    if(npc->canParkRagdollPrepare())
      removeNpcRagdollPrepare(*npc);
    }
  ragdollPrepareScratch.clear();
  lastRagdollPrepareVisitedCount = visited;
  }

void WorldObjects::syncRagdolls() {
  if(activeRagdolls.empty())
    return;
  refreshSocietyDispatch();
  if(activeRagdollsOrderDirty && activeRagdolls.size()>1) {
    std::sort(activeRagdolls.begin(),activeRagdolls.end(),[](const Npc* a,const Npc* b) {
      return a->societyDispatchIndex<b->societyDispatchIndex;
      });
    }
  activeRagdollsOrderDirty = false;
  ragdollSyncScratch.assign(activeRagdolls.begin(),activeRagdolls.end());
  for(auto* npc:ragdollSyncScratch)
    if(!npc->farOpponent && npc->hasRagdoll())
      npc->syncRagdoll();
  ragdollSyncScratch.clear();
  }

void WorldObjects::pinAnimationLodTargets() {
  // A blade's victims and bystanders: their melee shadow bodies are queried
  // against every swing, and hit reactions read their bones. Only NPCs with a
  // drawn weapon and a target swing; there are few of them.
  constexpr float BladeReach = 400.f;
  for(auto* npc:animLodPinned)
    npc->setAnimationLodTargeted(false);
  animLodPinned.clear();
  if(npcCellsDirty)
    refreshNpcCells();
  Npc* pl = owner.player();
  const bool playerArmed = pl!=nullptr && !pl->inTransit() && !pl->isDead() && pl->weaponState()!=WeaponState::NoWeapon;
  if(npcCombat.empty() && activeMeleeWindows.empty() && !playerArmed)
    return;
  refreshSocietyDispatch();
  npcSpatialOrder.assign(npcCombat.begin(),npcCombat.end());
  for(auto* npc:activeMeleeWindows)
    if(!npc->inNpcCombat())
      npcSpatialOrder.push_back(npc);
  if(npcSpatialOrder.size()>1) {
    std::sort(npcSpatialOrder.begin(),npcSpatialOrder.end(),[](const Npc* a,const Npc* b) {
      return a->societyDispatchIndex<b->societyDispatchIndex;
      });
    }
  auto markPinned = [&](Npc& n) {
    if(!n.animLodTargeted) {
      n.setAnimationLodTargeted(true);
      animLodPinned.push_back(&n);
      if(n.bodySuspended()) {
        bodyCheckDirty = true;
        simTierBodyValid = false;
        }
      }
    };
  fighters.clear();
  for(auto* npc:npcSpatialOrder) {
    if(npc->farOpponent || npc->weaponState()==WeaponState::NoWeapon || npc->isDead())
      continue;
    if(auto* t = npc->target()) {
      t->wakeSociety();
      markPinned(*npc);
      markPinned(*t);
      fighters.push_back(npc->position());
      } else if(npc->hasMeleeWindow()) {
      markPinned(*npc);
      fighters.push_back(npc->position());
      }
    }
  if(playerArmed) {
    markPinned(*pl);
    fighters.push_back(pl->position());
    }
  if(fighters.empty())
    return;
  refreshNpcCells();
  refreshSocietyDispatch();
  const size_t bystandersStart = animLodPinned.size();
  for(const auto& f:fighters) {
    const auto c0 = ChunkId::fromPosition(f.x-BladeReach,f.z-BladeReach);
    const auto c1 = ChunkId::fromPosition(f.x+BladeReach,f.z+BladeReach);
    for(int32_t cx=c0.x; cx<=c1.x; ++cx)
      for(int32_t cz=c0.z; cz<=c1.z; ++cz) {
        const auto* cell = npcCells.find(cx,cz);
        if(cell==nullptr)
          continue;
        for(auto* npc:cell->actors)
          if((npc->position()-f).quadLength()<BladeReach*BladeReach)
            markPinned(*npc);
        }
    }
  if(animLodPinned.size()>bystandersStart+1) {
    std::sort(animLodPinned.begin()+ptrdiff_t(bystandersStart),animLodPinned.end(),[](const Npc* a,const Npc* b){
      return a->societyDispatchIndex<b->societyDispatchIndex;
      });
    }
  for(size_t i=bystandersStart; i<animLodPinned.size(); ++i)
    animLodPinned[i]->wakeSociety();
  }

void WorldObjects::detectNpc(const float x, const float y, const float z,
                             const float r, const std::function<void(Npc&)>& visit) {
  const auto f=[&](Npc& npc) { if(!npc.inTransit()) visit(npc); };
  const float maxDist = r*r;
  if(!(maxDist>0.f) || npcArr.empty())
    return;
  const Tempest::Vec3 center(x,y,z);
  const float reach = std::abs(r)+1.f; // Outward allowance for the float distance test.
  if(!npcDispatchDirty && npcSpatial.size()==npcArr.size()) {
    // Up to 4K NPCs, a flat 16-byte-per-NPC scan stays in L1/L2 cache with zero
    // cell-map lookups, heap allocations, or sorting, and preserves npcArr order.
    if(npcArr.size()<=4096 || reach>=25600.f || inAnimPass) {
      const size_t n = npcSpatial.size();
      const auto* pos = npcSpatial.pos.data();
      for(size_t i=0; i<n; ++i) {
        const auto& e = pos[i];
        if(e.walkInterval==0) {
          if((Tempest::Vec3{e.x,e.y,e.z}-center).quadLength()<maxDist)
            f(*npcArr[i]);
          continue;
          }
        auto& npc = *npcArr[i];
        if(const auto* walk=npc.walkInterval ? &*npc.walkInterval : nullptr) {
          if(x+reach<walk->lo.x || x-reach>walk->hi.x || z+reach<walk->lo.z || z-reach>walk->hi.z ||
             y+reach<walk->lo.y || y-reach>walk->hi.y)
            continue;
          }
        if((npc.position()-center).quadLength()<maxDist)
          f(npc);
        }
      return;
      }
    refreshNpcCells();
    std::vector<Npc*> localHits;
    struct DetectHitsScratchGuard final {
      WorldObjects& self;
      bool          owns;
      ~DetectHitsScratchGuard() noexcept {
        if(owns) {
          self.detectNpcHitsScratch.clear();
          self.detectNpcHitsInUse = false;
          }
        }
      };
    const bool useMemberScratch = !detectNpcHitsInUse;
    if(useMemberScratch) {
      detectNpcHitsInUse = true;
      detectNpcHitsScratch.clear();
      }
    DetectHitsScratchGuard scratchGuard{*this,useMemberScratch};
    auto& hits = useMemberScratch ? detectNpcHitsScratch : localHits;
    const auto c0 = ChunkId::fromPosition(x-reach,z-reach);
    const auto c1 = ChunkId::fromPosition(x+reach,z+reach);
    for(int32_t cx=c0.x; cx<=c1.x; ++cx)
      for(int32_t cz=c0.z; cz<=c1.z; ++cz) {
        const auto* cell = npcCells.find(cx,cz);
        if(cell==nullptr)
          continue;
        for(auto* npc:cell->actors) {
          if(const auto* walk=npc->walkInterval ? &*npc->walkInterval : nullptr) {
            if(x+reach<walk->lo.x || x-reach>walk->hi.x || z+reach<walk->lo.z || z-reach>walk->hi.z ||
               y+reach<walk->lo.y || y-reach>walk->hi.y)
              continue;
            }
          if((npc->position()-center).quadLength()<maxDist)
            hits.push_back(npc);
          }
        }
    if(hits.size()>1) {
      std::sort(hits.begin(),hits.end(),[](const Npc* a,const Npc* b) {
        return a->societyDispatchIndex<b->societyDispatchIndex;
        });
      }
    for(auto* npc:hits)
      f(*npc);
    return;
    }
  for(auto& i:npcArr) {
    if(const auto* walk=i->walkInterval ? &*i->walkInterval : nullptr) {
      if(x+reach<walk->lo.x || x-reach>walk->hi.x || z+reach<walk->lo.z || z-reach>walk->hi.z ||
         y+reach<walk->lo.y || y-reach>walk->hi.y)
        continue;
      }
    if((i->position()-center).quadLength()<maxDist)
      f(*i);
    }
  }
