#include "worldobjects.h"

#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunkmanifest.h"
#include "game/bodyobservations.h"
#include "physics/terrainwindow.h"
#include "settings.h"
#include "frameprofile.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>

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
  ragdollPrepareOrderDirty = true;
  activeRagdollsOrderDirty = true;
  deadNpcOrderDirty = true;
  npcValidSet.invalidate();
  latePosesDirty = true;
  if(activeSaveNpcIndex!=nullptr)
    activeSaveNpcIndex->invalidate();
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

void WorldObjects::syncDeferredCell(NpcCell& cell) {
  if(cell.deferred!=0) {
    if(cell.deferredListIdx==size_t(-1)) {
      cell.deferredListIdx = deferredNpcCells.size();
      deferredNpcCells.push_back(&cell);
      }
    } else if(cell.deferredListIdx!=size_t(-1)) {
    const size_t idx = cell.deferredListIdx;
    auto* moved = deferredNpcCells.back();
    deferredNpcCells[idx] = moved;
    moved->deferredListIdx = idx;
    deferredNpcCells.pop_back();
    cell.deferredListIdx = size_t(-1);
    }
  }

void WorldObjects::noteNpcCellChange(Npc& npc) {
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
  const bool needsTierUpdate = npcPhysicsFocus && npc.npcCellPosition!=position &&
    (npc.logicalPhysics()!=(npc.simTier()==NpcSimTier::Simplified) ||
     NpcSimTiers::inPhysicsRange(*npcPhysicsFocus,position)==npc.logicalPhysics());
  if(!hasPrevious || prevKey!=key || npc.npcCellTierOverride!=override || needsTierUpdate)
    noteNpcTierChange(npc);
  if(hasPrevious && (npc.npcCellPosition!=position || npc.npcCellPolicy!=policy)) {
    const auto step=position-npc.npcCellPosition;
    // Ordinary movement cannot make an already far NPC near. Explicit policy
    // changes and any jump still request the exact distance re-evaluation.
    const bool farMove = npc.npcCellPolicy==NpcProcessPolicy::AiFar2 && policy==npc.npcCellPolicy &&
                         step.quadLength()<300.f*300.f && !npc.isPlayer();
    if(!farMove)
      noteNpcPolicyChange(npc);
    }
  if(combat!=npc.inNpcCombat) {
    if(combat)
      npcCombat.insert(&npc);
    else
      npcCombat.erase(&npc);
    npc.inNpcCombat = combat;
    }
  if(bodyCandidate!=npc.inNpcBodyCandidates) {
    if(bodyCandidate)
      npcBodyCandidates.insert(&npc);
    else
      npcBodyCandidates.erase(&npc);
    npc.inNpcBodyCandidates = bodyCandidate;
    npcBodyCandidatesDirty = true;
    bodyCheckDirty = true;
    } else if(npc.bodySuspended() && (!hasPrevious || npc.npcCellPosition!=position || npc.npcCellPolicy!=policy)) {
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
  if(wantDebt!=npc.inSocietyPoseDebts) {
    if(wantDebt)
      societyPoseDebts.insert(&npc);
    else
      societyPoseDebts.erase(&npc);
    npc.inSocietyPoseDebts = wantDebt;
    latePosesDirty = true;
    }

  if(hasPrevious) {
    auto* prevCell = static_cast<NpcCell*>(npc.npcCellPtr);
    if(prevKey==key) {
      if(prevDeferred!=deferred || (deferred && (prevLo!=lo || prevHi!=hi))) {
        prevCell->deferred -= size_t(prevDeferred);
        prevCell->deferred += size_t(deferred);
        syncDeferredCell(*prevCell);
        prevCell->dirtyBounds = true;
        latePosesDirty = true;
        }
      npc.npcCellPosition = position;
      npc.npcCellTierOverride = override;
      npc.npcCellPolicy = policy;
      return;
      }
    std::erase(prevCell->actors,&npc);
    prevCell->deferred -= size_t(prevDeferred);
    syncDeferredCell(*prevCell);
    prevCell->dirtyBounds = true;
    if(prevDeferred || deferred)
      latePosesDirty = true;
    if(prevCell->actors.empty())
      npcCells.erase(prevKey);
    }

  auto& cell = npcCells[key];
  cell.actors.push_back(&npc);
  cell.deferred += size_t(deferred);
  syncDeferredCell(cell);
  cell.dirtyBounds = true;
  if(deferred)
    latePosesDirty = true;
  npc.npcCellKeyX = key.first;
  npc.npcCellKeyZ = key.second;
  npc.npcCellPosition = position;
  npc.npcCellTierOverride = override;
  npc.npcCellPolicy = policy;
  npc.npcCellPtr = &cell;
  }

void WorldObjects::refreshNpcCells() {
  // The animation workers have joined and NPC list mutations are on this thread.
  if(npcCellsDirty) {
    npcCellChanges.clear();
    npcCells.clear();
    deferredNpcCells.clear();
    cachedLatePoses.clear();
    societyPoseDebts.clear();
    npcTierChanges.clear();
    npcPolicyChanges.clear();
    npcCombat.clear();
    npcBodyCandidates.clear();
    npcBodyCandidatesDirty = true;
    bodyCheckDirty = true;
    ++npcCellChangeSeq;
    npcTiersRebuild = true;
    npcPoliciesRebuild = true;
    latePosesDirty = true;
    for(auto& npc:npcArr) {
      npc->inNpcCellMembers = false;
      npc->cellDeferred = false;
      npc->inSocietyPoseDebts = false;
      npc->inNpcCombat = false;
      npc->inNpcBodyCandidates = false;
      npc->inNpcTierChanges = false;
      npc->inNpcPolicyChanges = false;
      npc->npcCellPtr = nullptr;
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
  for(auto* cellPtr:deferredNpcCells) {
    auto& cell = *cellPtr;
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

void WorldObjects::orderNpcCandidates(const std::unordered_set<Npc*>& candidates) {
  refreshSocietyDispatch();
  npcSpatialOrder.assign(candidates.begin(),candidates.end());
  std::sort(npcSpatialOrder.begin(),npcSpatialOrder.end(),[](const Npc* a,const Npc* b) {
    return a->societyDispatchIndex<b->societyDispatchIndex;
    });
  }

void WorldObjects::orderNpcCandidates(const std::vector<Npc*>& candidates) {
  refreshSocietyDispatch();
  npcSpatialOrder.assign(candidates.begin(),candidates.end());
  std::sort(npcSpatialOrder.begin(),npcSpatialOrder.end(),[](const Npc* a,const Npc* b) {
    return a->societyDispatchIndex<b->societyDispatchIndex;
    });
  }

void WorldObjects::updateSimTiers() {
  updateSimTiers(false);
  }

void WorldObjects::updateSimTiers(bool beforeTick) {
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
  const bool  physics   = owner.npcPhysicsStreaming();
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
  const bool all = recount || !beforeTick || fixture || npcTierFixture || npcTierHero!=pl;
  if(physics && pl) {
    const auto at=owner.physicsFocus();
    // Visit only the old and new neighbourhoods. A jump must not enumerate
    // the intervening world or instantiate anyone from ResidentDistrict.
    if(!all && npcPhysicsFocus && (at.x!=npcPhysicsFocus->x || at.z!=npcPhysicsFocus->z)) {
      const auto before=World::terrainDemand(*npcPhysicsFocus,NpcSimTiers::PhysicsRadius,0,0,0);
      const auto after=World::terrainDemand(at,NpcSimTiers::PhysicsRadius,0,0,0);
      const auto visit=[&](const TerrainDemand& demand,bool skipOverlap) {
        for(int64_t x=demand.requiredLo.x;x<=demand.requiredHi.x;++x)
          for(int64_t z=demand.requiredLo.z;z<=demand.requiredHi.z;++z) {
            if(skipOverlap && x>=before.requiredLo.x && x<=before.requiredHi.x &&
               z>=before.requiredLo.z && z<=before.requiredHi.z)
              continue;
            const auto cell=npcCells.find({int32_t(x),int32_t(z)});
            if(cell==npcCells.end()) continue;
            for(auto* actor:cell->second.actors)
              if(actor->logicalPhysics()==NpcSimTiers::inPhysicsRange(at,actor->position()))
                noteNpcTierChange(*actor);
            }
        };
      visit(before,false);
      visit(after,true);
      }
    npcPhysicsFocus=at;
    }
  else
    npcPhysicsFocus.reset();
  const auto actorTier=[&](const Npc& npc) {
    if(!pl || &npc==pl || npc.isPlayer())
      return NpcSimTier::Full;
    // The transition fixture can drop an actor's body early. An override
    // must never force a body into an unprepared cell.
    if(npc.simTierOverride()==NpcSimTier::Simplified)
      return NpcSimTier::Simplified;
    return (fixture && keepsFullSimulation(npc)) || NpcSimTiers::inPhysicsRange(*npcPhysicsFocus,npc.position()) ?
           NpcSimTier::Full : NpcSimTier::Simplified;
    };
  if(npcTierFocus!=focus || npcTierResidency!=residency) {
    // Only Near matters to simulation. Far and Outside can change within a
    // focus cell without changing either tier outcome.
    for(auto& [key,cell]:npcCells) {
      const auto next = cellTiers(key);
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
    for(auto* npc:npcBodyCandidates)
      noteNpcTierChange(*npc);
    orderNpcCandidates(npcTierChanges);
    }
  clearNpcTierChanges();
  npcTiersRebuild = false;

  size_t full = recount ? 0 : simTiers.full;
  uint64_t toFull = 0, toSimplified = 0;
  npcBodiesSuspended = false;
  std::optional<AnimationLod::View> bodyView;
  bool hasBodyView = false;
  for(auto* ptr:npcSpatialOrder) {
    auto& npc = *ptr;
    const NpcCellKey key{npc.npcCellKeyX,npc.npcCellKeyZ};
    auto& cell = *static_cast<NpcCell*>(npc.npcCellPtr);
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
    npc.publishSimTier(next,physics);
    full += size_t(next==NpcSimTier::Full);
    if(npc.farOpponent)
      continue;
    if(beforeTick && npc.target()!=nullptr)
      npc.refreshMeleeFighter();
    if(physics || !npc.inNpcBodyCandidates)
      continue;
    bool suspend = false;
    bool resting = false;
    const bool campfire = npc.hasCampfireActivity();
    const bool restActivity = AnimationLod::config().enabled && npc.hasRestingBodyActivity();
    if(!campfire && !restActivity)
      noteNpcCellChange(npc); // A timed wait can expire without another change to the cell.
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

void WorldObjects::updateNpcPolicies(const Npc* player, const Tempest::Vec3& position) {
  FrameProfile::Scope timing(FrameProfile::Zone::NpcPolicy);
  refreshNpcCells();
  const bool fixture = npcSimulationFixtureActive();
  bool nearChanged = npcPoliciesRebuild;
  if(npcPoliciesRebuild) {
    npcNearMembers.clear();
    for(auto& npc:npcArr)
      npc->inNpcNearMembers = false;
    }
  if(npcPoliciesRebuild || fixture || npcPolicyFixture || player!=npcPolicyHero) {
    npcSpatialOrder.clear();
    for(auto& npc:npcArr)
      npcSpatialOrder.push_back(npc.get());
    } else {
    if(npcPolicyPosition && *npcPolicyPosition!=position) {
      // Revisit the old and new rings so a teleport also demotes actors left
      // behind. Cells are only a broad phase; the policy still uses 3D distance.
      const auto collectBox = [&](ChunkId lo, ChunkId hi) {
        for(int32_t x=lo.x; x<=hi.x; ++x)
          for(int32_t z=lo.z; z<=hi.z; ++z) {
            const auto cell = npcCells.find({x,z});
            if(cell!=npcCells.end())
              for(auto* npc:cell->second.actors)
                noteNpcPolicyChange(*npc);
            }
        };
      const auto& prevPos = *npcPolicyPosition;
      const auto loOld = ChunkId::fromPosition(prevPos.x-6000.f,prevPos.z-6000.f);
      const auto hiOld = ChunkId::fromPosition(prevPos.x+6000.f,prevPos.z+6000.f);
      const auto loNew = ChunkId::fromPosition(position.x-6000.f,position.z-6000.f);
      const auto hiNew = ChunkId::fromPosition(position.x+6000.f,position.z+6000.f);
      collectBox(loNew,hiNew);
      if(loOld.x!=loNew.x || loOld.z!=loNew.z || hiOld.x!=hiNew.x || hiOld.z!=hiNew.z)
        collectBox(loOld,hiOld);
      }
    npcSpatialOrder.assign(npcPolicyChanges.begin(),npcPolicyChanges.end());
    }
  clearNpcPolicyChanges();
  npcPoliciesRebuild = false;
  npcPolicyHero = player;
  npcPolicyPosition = position;
  npcPolicyFixture = fixture;

  for(auto* npc:npcSpatialOrder) {
    const float dist = (npc->position()-position).quadLength();
    if(dist<NpcNearPolicyRadius*NpcNearPolicyRadius || (fixture && keepsNearPolicy(*npc))) {
      if(!npc->inNpcNearMembers) {
        npc->inNpcNearMembers = true;
        npcNearMembers.insert(npc);
        nearChanged = true;
        }
      if(npc!=player)
        npc->setProcessPolicy(NpcProcessPolicy::AiNormal);
      } else {
      if(npc->inNpcNearMembers) {
        npc->inNpcNearMembers = false;
        npcNearMembers.erase(npc);
        nearChanged = true;
        }
      npc->setProcessPolicy(dist<6000.f*6000.f ? NpcProcessPolicy::AiFar : NpcProcessPolicy::AiFar2);
      }
    }
  FrameProfile::add(FrameProfile::Amount::NpcPolicyCandidates,npcSpatialOrder.size());
  if(nearChanged) {
    orderNpcCandidates(npcNearMembers);
    npcNear.assign(npcSpatialOrder.begin(),npcSpatialOrder.end());
    }
#ifndef NDEBUG
  size_t near = 0;
  for(const auto& ptr:npcArr) {
    const auto dist = (ptr->position()-position).quadLength();
    if(dist<NpcNearPolicyRadius*NpcNearPolicyRadius || keepsNearPolicy(*ptr)) {
      assert(near<npcNear.size() && npcNear[near++]==ptr.get());
      assert(ptr.get()==player || ptr->processPolicy()==NpcProcessPolicy::AiNormal);
      } else {
      assert(ptr->processPolicy()==(dist<6000.f*6000.f ? NpcProcessPolicy::AiFar : NpcProcessPolicy::AiFar2));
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
  }

void WorldObjects::noteNpcCombat(Npc& npc) {
  if(npcCellsDirty)
    return;
  const bool combat = !npc.farOpponent && npc.target()!=nullptr;
  if(combat==npc.inNpcCombat)
    return;
  if(combat)
    npcCombat.insert(&npc);
  else
    npcCombat.erase(&npc);
  npc.inNpcCombat = combat;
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
    if(!npc->inNpcCombat)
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
      if(n.bodySuspended())
        bodyCheckDirty = true;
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
        auto it = npcCells.find({cx,cz});
        if(it==npcCells.end())
          continue;
        for(auto* npc:it->second.actors)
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
    std::vector<Npc*> hits;
    const auto c0 = ChunkId::fromPosition(x-reach,z-reach);
    const auto c1 = ChunkId::fromPosition(x+reach,z+reach);
    for(int32_t cx=c0.x; cx<=c1.x; ++cx)
      for(int32_t cz=c0.z; cz<=c1.z; ++cz) {
        const auto it = npcCells.find({cx,cz});
        if(it==npcCells.end())
          continue;
        for(auto* npc:it->second.actors) {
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
