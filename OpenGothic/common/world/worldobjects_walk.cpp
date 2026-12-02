#include "worldobjects.h"

#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunkmanifest.h"
#include "frameprofile.h"

#include <algorithm>
#include <cassert>

void WorldObjects::invalidateNpcOrder() {
  clearWalkIntervals();
  npcDispatchDirty = true;
  npcCellsDirty = true;
  npcSortDirty = true;
  idleCadenceInvalid = true;
  npcBodyCandidatesDirty = true;
  }

void WorldObjects::noteNpcCellChange(Npc& npc) {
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
  const bool bodyCandidate = !npc.farOpponent && (npc.hasCampfireActivity() || npc.bodySuspended() ||
      (AnimationLod::config().enabled && NpcSimTiers::mode()==NpcSimTiers::Mode::Auto && npc.hasRestingBodyActivity()));
  if(!hasPrevious || prevKey!=key || npc.npcCellTierOverride!=override)
    npcTierChanges.insert(&npc);
  if(hasPrevious && (npc.npcCellPosition!=position || npc.npcCellPolicy!=policy)) {
    const auto step=position-npc.npcCellPosition;
    // Ordinary movement cannot make an already far NPC near. Explicit policy
    // changes and any jump still request the exact distance re-evaluation.
    const bool farMove = npc.npcCellPolicy==NpcProcessPolicy::AiFar2 && policy==npc.npcCellPolicy &&
                         step.quadLength()<300.f*300.f && !npc.isPlayer();
    if(!farMove)
      npcPolicyChanges.insert(&npc);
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
    }
  const bool deferred = npc.hasDeferredAnimation() || npc.societyWalkOwned();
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
    }

  if(hasPrevious) {
    auto* prevCell = static_cast<NpcCell*>(npc.npcCellPtr);
    if(prevKey==key) {
      if(prevDeferred!=deferred || (deferred && (prevLo!=lo || prevHi!=hi))) {
        prevCell->deferred -= size_t(prevDeferred);
        prevCell->deferred += size_t(deferred);
        prevCell->dirtyBounds = true;
        }
      npc.npcCellPosition = position;
      npc.npcCellTierOverride = override;
      npc.npcCellPolicy = policy;
      return;
      }
    std::erase(prevCell->actors,&npc);
    prevCell->deferred -= size_t(prevDeferred);
    prevCell->dirtyBounds = true;
    if(prevCell->actors.empty())
      npcCells.erase(prevKey);
    }

  auto& cell = npcCells[key];
  cell.actors.push_back(&npc);
  cell.deferred += size_t(deferred);
  cell.dirtyBounds = true;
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
    societyPoseDebts.clear();
    npcTierChanges.clear();
    npcPolicyChanges.clear();
    npcCombat.clear();
    npcBodyCandidates.clear();
    npcBodyCandidatesDirty = true;
    npcTiersRebuild = true;
    npcPoliciesRebuild = true;
    for(auto& npc:npcArr) {
      npc->inNpcCellMembers = false;
      npc->cellDeferred = false;
      npc->inSocietyPoseDebts = false;
      npc->inNpcCombat = false;
      npc->inNpcBodyCandidates = false;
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

void WorldObjects::collectLatePoses(const AnimationLod::View& view, bool persistent) {
  refreshSocietyDispatch();
  refreshNpcCells();
  if(!latePoseView || !latePoseView->sameView(view)) {
    latePoseView = view;
    ++latePoseViewRevision;
    }
  latePoses.clear();
  for(auto& [key,cell]:npcCells) {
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
      if(npc->societyWalkOwned() || (npc->hasDeferredAnimation() && !npc->hasSocietyAnimationDebt()))
        latePoses.push_back(npc);
    }
  // Society can resume a pose for an interaction outside the view.
  for(auto* npc:societyPoseDebts)
    if(!npc->societyWalkOwned() && (!persistent || !npc->societyPoseSuspended))
      latePoses.push_back(npc);
  std::sort(latePoses.begin(),latePoses.end(),[](const Npc* a,const Npc* b) {
    return a->societyDispatchIndex<b->societyDispatchIndex;
    });
  }

void WorldObjects::orderNpcCandidates(const std::unordered_set<Npc*>& candidates) {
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
      }
    npcSortDirty = false;
    }
  refreshNpcCells();
  const auto  mode      = NpcSimTiers::mode();
  const auto* residency = owner.chunkResidency();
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
  if(npcTierFocus!=focus || npcTierResidency!=residency) {
    // Only Near matters to simulation. Far and Outside can change within a
    // focus cell without changing either tier outcome.
    for(auto& [key,cell]:npcCells) {
      const auto next = cellTiers(key);
      if(cell.tiers!=next && !all)
        npcTierChanges.insert(cell.actors.begin(),cell.actors.end());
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
      npcTierChanges.insert(npcCombat.begin(),npcCombat.end());
    npcTierChanges.insert(npcBodyCandidates.begin(),npcBodyCandidates.end());
    orderNpcCandidates(npcTierChanges);
    }
  npcTierChanges.clear();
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
    const auto next = hero || keep ? NpcSimTier::Full :
                      npc.simTierOverride().value_or((*cell.tiers)[size_t(prev)]);
    if(npc.hasSimTier() && next!=prev) {
      if(next==NpcSimTier::Full)
        ++toFull;
      else
        ++toSimplified;
      }
    if(!recount && npc.hasSimTier())
      full -= size_t(prev==NpcSimTier::Full);
    npc.applySimTier(next);
    full += size_t(next==NpcSimTier::Full);
    if(npc.farOpponent)
      continue;
    if(beforeTick && npc.target()!=nullptr)
      npc.refreshMeleeFighter();
    if(!npc.inNpcBodyCandidates)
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
    const auto expected = !hero && !keep && npc.simTierOverride() ? *npc.simTierOverride() :
                          NpcSimTiers::desired(mode,hero,keep,residency,ChunkId::fromPosition(pos.x,pos.z),npc.simTier());
    assert(npc.simTier()==expected);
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
      const auto collect = [&](const Tempest::Vec3& center) {
        const auto lo = ChunkId::fromPosition(center.x-6000.f,center.z-6000.f);
        const auto hi = ChunkId::fromPosition(center.x+6000.f,center.z+6000.f);
        for(int32_t x=lo.x; x<=hi.x; ++x)
          for(int32_t z=lo.z; z<=hi.z; ++z) {
            const auto cell = npcCells.find({x,z});
            if(cell!=npcCells.end())
              npcPolicyChanges.insert(cell->second.actors.begin(),cell->second.actors.end());
            }
        };
      collect(*npcPolicyPosition);
      collect(position);
      }
    orderNpcCandidates(npcPolicyChanges);
    }
  npcPolicyChanges.clear();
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
