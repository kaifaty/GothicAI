#include "worldobjects.h"

#include "animationtail.h"
#include "camera.h"
#include "frameprofile.h"
#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "gameservices.h"
#include "graphics/mesh/aim.h"
#include "graphics/mesh/anim_coverage.h"
#include "graphics/mesh/eyeblink.h"
#include "graphics/mesh/flinch.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/lean.h"
#include "graphics/mesh/lipsync.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/talkgestures.h"
#include "graphics/worldview.h"
#include "physics/dynamicworld.h"
#include "settings.h"
#include "utils/workers.h"
#include "world.h"
#include "world/animationlod.h"
#include "world/objects/npc.h"
#include "world/simhooks.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string_view>
#include <vector>

static bool animationProbed(const Npc& npc) {
  // Test-bench probes sample this NPC's solved pose every frame.
  const void* p = &npc;
  return p==Pose::probeNpc || p==Gaze::probeNpc || p==Lean::probeNpc || p==Flinch::probeNpc ||
         p==Aim::probeNpc || p==TalkGestures::probeNpc || p==EyeBlink::probeNpc || p==LipSync::probeNpc;
  }

bool WorldObjects::makeAnimationLodView(AnimationLod::View& view) const {
  const auto* camera = GameHost::inst().sessionCamera(owner.gameSession());
  if(camera==nullptr)
    return false;
  const Tempest::Vec3* sun = nullptr;
  Tempest::Vec3 sunDir;
  if(auto* wview = owner.view()) {
    sunDir = wview->mainLight().dir();
    sun    = &sunDir;
    }
  view.make(camera->viewProj(),camera->originLwc(),sun);
  return true;
  }

bool WorldObjects::mustUpdateAnimation(const Npc& npc, const AnimationLod::View& view, bool allowSettledFurniture) const {
  return mustUpdateAnimation(npc,allowSettledFurniture) || view.nearCamera(npc);
  }

bool WorldObjects::mustUpdateAnimation(const Npc& npc, bool allowSettledFurniture) const {
  // Perceptions, living bodies, dialogs and combat read poses near any player.
  return npc.processPolicy()!=NpcProcessPolicy::AiFar && npc.processPolicy()!=NpcProcessPolicy::AiFar2 ? true :
         npc.animationLodPinned(allowSettledFurniture) || BodyObservations::watched(npc) ||
         SimHooks::arenaIsActor(npc) || SimHooks::navDemosFullSimulation(npc) || animationProbed(npc);
  }

bool WorldObjects::bodyNeedsSimulation(const Npc& npc, const AnimationLod::View& view, bool resting) const {
  // The hero can move before its process-policy ring is refreshed.
  const auto* hero = owner.player();
  if(resting && hero && npc.qDistTo(*hero)<NpcNearPolicyRadius*NpcNearPolicyRadius)
    return true;
  return mustUpdateAnimation(npc,view,resting && npc.settledFurniturePose()) || view.visible(npc);
  }

bool WorldObjects::animationPassSkips(const Npc& npc, const Npc* player, bool skipFar, bool frozen) {
  // Headless body training may skip NPCs beyond the far range (>60 m from the hero)
  // that are not arena actors: nobody sees them, and they are most of the world.
  if(npc.societyPoseSuspended ||
     (skipFar && npc.processPolicy()==NpcProcessPolicy::AiFar2 && !BodyObservations::watched(npc)))
    return true;
  return frozen && &npc!=player && !SimHooks::arenaIsActor(npc);
  }

void WorldObjects::updateAnimation(uint64_t dt) {
  FrameProfile::Scope timing(FrameProfile::Zone::ParallelAnimation);
  static bool doAnim=true;
  if(!doAnim)
    return;
  if(dt==0)
    return;
  static const bool skipFar = [] {
    const char* v = std::getenv("JIVAT_ANIM_SKIP_FAR");
    return v!=nullptr && v[0]=='1';
    }();
  const bool frozen = SimHooks::arenaFrozenWorld();
  const auto pl     = owner.player();
  const bool persistent = owner.persistentIdleEnabled();
  if(persistent)
    owner.updateSocietyInterest();
  bool animationProbe=FrameProfile::enabled();
  const auto& lodCfg = AnimationLod::config();
  const bool societyAnim = owner.societyAnimationEnabled() && !frozen && !skipFar;
  AnimationLod::View view;
  const bool hasView = (lodCfg.enabled || animationProbe || societyAnim) && makeAnimationLodView(view);
  // Coverage uses the active camera, which can differ from the session's.
  // Keep the projection shared, but sample each actor after its pose update.
  AnimationLod::View coverage;
  const AnimationLod::View* coverageView=nullptr;
  if(AnimCoverage::enabled()) {
    if(auto* gs=GameServices::tryInst(); gs && gs->camera()) {
      coverage.make(gs->camera()->viewProj(),gs->camera()->originLwc(),nullptr);
      coverageView=&coverage;
      }
    }
  const bool lod     = lodCfg.enabled && hasView && !frozen;
  const bool societyLod = societyAnim && hasView;
  const uint32_t rate  = lodCfg.rate;
  const uint64_t gestureLead = 4*rate*dt;
  const uint32_t frame = animationLodFrame++;
  const auto now = owner.tickCount();
  if(lod || societyLod || persistent || Settings::physicsFlags().meleeBladeShadow || Settings::physicsFlags().meleePhysicsHits)
    pinAnimationLodTargets();
  // Animation uses the step before the game-clock multiplier is applied.
  npcAnimationClock += dt;
  societyPoseWakePending = false;
  const bool keepShadow = animationTailKeepsShadow();
  // What the steps after the pass have to do for each NPC (world/animationtail.h); the pass
  // decides it at the end of its work on that NPC, the skipped ones included.
  const bool sparseTail = persistent && !AnimationTail::checking();
  if(persistent)
    refreshSocietyPoseDispatch();
  // Stagger predictions across frames, using only the active dispatch set.
  if(!frozen) {
    const auto count=persistent ? nativePoseIndices.size() : npcArr.size();
    for(size_t i=frame%8;i<count;i+=8)
      npcArr[persistent ? nativePoseIndices[i] : i]->prefetchAnimationSounds(now);
    }
  if(sparseTail) {
    if(tailPlan.size()!=npcArr.size())
      tailPlan.assign(npcArr.size(),0);
    } else {
    tailPlan.assign(npcArr.size(),0);
    }
  tailAnyStep.store(0,std::memory_order_relaxed);
  alignas(64) std::atomic<uint64_t> deferred{0};
  alignas(64) std::atomic<uint64_t> societyDeferred{0};
  FrameProfile::Scope npcPass(FrameProfile::Zone::AnimationNpcPass);
  AnimationLod::beginPass();
  const auto recordPlan = [&](uint8_t& slot, uint8_t value) {
    slot = value;
    if(value!=0 && (tailAnyStep.load(std::memory_order_relaxed)&value)!=value)
      tailAnyStep.fetch_or(value,std::memory_order_relaxed);
    };
  const auto updateNpc = [&](std::unique_ptr<Npc>& i){
    auto& plan = tailPlan[size_t(&i-npcArr.data())];
    plan = 0;
    if(i->farOpponent)
      return;
    if(animationPassSkips(*i,pl,skipFar,frozen)) {
      recordPlan(plan,i->animationTailPlan(true,keepShadow));
      return;
      }
    if(i->restingBodySuspended()) {
      i->deferDistantAnimation(dt,now);
      deferred.fetch_add(1,std::memory_order_relaxed);
      recordPlan(plan,uint8_t(i->animationTailPlan(true,keepShadow) | (i->npcPassCellChange ? AnimationTail::CellChange : 0)));
      return;
      }
    const bool society = societyLod && i->processPolicy()==NpcProcessPolicy::AiFar2 &&
                         !i->needsLayerPoseUpdate() && owner.societyHoldsAnimation(*i,gestureLead);
    // Once Society releases an actor, its next native pose bypasses the cadence gate.
    const bool nativeLod = lod && i.get()!=pl && !i->hasSocietyAnimationDebt();
    const bool deferNative = nativeLod && (frame+AnimationLod::phase(*i))%rate!=0;
    const bool farLod = nativeLod && i->processPolicy()==NpcProcessPolicy::AiFar2;
    const bool outside = (society || deferNative || farLod) && !view.visible(*i);
    const bool furniture = i->interactive()!=nullptr;
    const bool pauseFurniture = outside && farLod && furniture && i->settledFurniturePose() && i->canPauseDistantPose(gestureLead);
    const bool pauseFar = pauseFurniture || (outside && farLod && !deferNative && !furniture && i->canPauseDistantPose(gestureLead));
    if(outside && (society || deferNative || pauseFar) && !mustUpdateAnimation(*i,view,pauseFurniture)) {
      // Outside the frustum and its shadow: the next update applies this dt.
      if(society) {
        i->deferSocietyAnimation(dt);
        societyDeferred.fetch_add(1,std::memory_order_relaxed);
        } else {
        // At a skipped cadence slot the actor was outside earshot, so this
        // sound window would already have expired even without a pose pause.
        if(pauseFar)
          i->deferDistantAnimation(dt,now);
        else
          i->deferAnimation(dt);
        deferred.fetch_add(1,std::memory_order_relaxed);
        }
      // The same bones the shadow loop would pose this body from in place.
      i->prepareMeleeShadowBody();
      recordPlan(plan,uint8_t(i->animationTailPlan(false,keepShadow) | (i->npcPassCellChange ? AnimationTail::CellChange : 0)));
      return;
      }
    if(animationProbe) {
      // Conservative body sphere in world coordinates; no occlusion test.
      const bool visible=view.probeVisible(*i);
      if(visible && farLod) {
        const auto size=view.screenFraction(*i);
        using A=FrameProfile::Amount;
        FrameProfile::add(mustUpdateAnimation(*i,view,false) ? A::NpcFarPinned :
                          size<.01f ? A::NpcFarTiny : size<.025f ? A::NpcFarSmall : A::NpcFarLarge,1);
        }
      const auto started=std::chrono::steady_clock::now();
      i->updateAnimation(dt,false,coverageView);
      const auto stopped=std::chrono::steady_clock::now();
      FrameProfile::npcAnimation(size_t(i->simTier()),size_t(i->processPolicy()),visible,started,stopped);
      } else {
      i->updateAnimation(dt,false,coverageView);
      }
    // The melee shadow loop below publishes this body unless its bones move first.
    i->prepareMeleeShadowBody();
    recordPlan(plan,uint8_t(i->animationTailPlan(false,keepShadow) | (i->npcPassCellChange ? AnimationTail::CellChange : 0)));
    };
  static const bool meleeBenchActive = [] {
    const char* v = std::getenv("JIVAT_MELEE_BENCH");
    return v!=nullptr && v[0]!=0 && std::string_view(v)!="0";
    }();
  inAnimPass = true;
  anyPassCellChanges.store(false,std::memory_order_relaxed);
  {
    // Worker animation updates only issue read-only physics queries (ray/navigationRay/landRay/rayStatic);
    // Ragdoll::moveKinematic stages targets locally without mutating Jolt.
    // Use finer grain/step (24/4) than default (64/16): nativePoseIndices has ~400-520 NPCs with
    // heterogeneous cost (heavy full visible rigs vs fast deferred NPCs).
    DynamicWorld::ReadOnlyQueryScope readOnly(meleeBenchActive ? nullptr : owner.physic());
    FrameProfile::Scope dispatch(FrameProfile::Zone::AnimationDispatch);
    if(persistent) {
      Workers::parallelFor(nativePoseIndices,[&](size_t i) { updateNpc(npcArr[i]); },24,4);
      } else {
      Workers::parallelFor(npcArr,updateNpc,24,4);
      }
    }
  inAnimPass = false;
  drainDeferredAnimations();
  if(anyPassCellChanges.load(std::memory_order_relaxed)) {
    const auto drainPassCellChange = [&](size_t idx) {
      if(tailPlan[idx]&AnimationTail::CellChange) {
        auto* npc = npcArr[idx].get();
        npc->npcPassCellChange = false;
        noteNearSpatialMoved(*npc);
        if(!npcDispatchDirty && idx<npcSpatial.size())
          npcSpatial.updatePosition(idx,npc->position(),bool(npc->walkInterval));
        npcCellChanges.push_back(npc);
        }
      };
    if(persistent) {
      for(size_t idx:nativePoseIndices)
        drainPassCellChange(idx);
      } else {
      for(size_t idx=0; idx<tailPlan.size(); ++idx)
        drainPassCellChange(idx);
      }
    }
  AnimationLod::endPass();
  npcPass.finish();
  if(lod && hasView) {
    lastAnimPassView    = view;
    lastAnimPassCellSeq = npcCellChangeSeq;
    } else {
    lastAnimPassView.reset();
    }
  const auto deferredBySociety = societyDeferred.load(std::memory_order_relaxed);
  animationLodDeferred = deferred.load(std::memory_order_relaxed)+deferredBySociety;
  FrameProfile::add(FrameProfile::Amount::NpcAnimDeferred,animationLodDeferred);
  if(deferredBySociety!=0)
    FrameProfile::add(FrameProfile::Amount::SocietyAnimDeferred,deferredBySociety);
  updateAnimationTail(dt,pl,skipFar,frozen,sparseTail);
  }

void WorldObjects::catchUpAnimation() {
  if(!farStrikes.empty())
    updateFarFightInterest();
  // Runs after the camera has moved for this frame and before anything is
  // drawn: an NPC the turn has brought into view gets its pose now.
  FrameProfile::add(FrameProfile::Amount::NpcAnimSyncOnRead,AnimationLod::takeSyncs());
  const bool persistent = owner.persistentIdleEnabled();
  const bool hadSocietyWake = societyPoseWakePending;
  // A camera can see a fight owned by the logical scheduler. Collect
  // its poses through the existing cell index without waking the fighters.
  const bool farPoses=!npcPhysicsCenters.empty() && !farStrikes.empty();
  const bool catchUp = animationLodDeferred!=0 || hadSocietyWake || societyWalkOwnedCount!=0 || farPoses;
  societyPoseWakePending = false;
  if(!catchUp && !npcBodiesSuspended)
    return;
  FrameProfile::Scope timing(FrameProfile::Zone::NpcAnimationCatchUp);
  AnimationLod::View view;
  if(!makeAnimationLodView(view))
    return;
  const bool postPassCellChanges = npcCellsDirty || npcCellChangeSeq!=lastAnimPassCellSeq;
  if(npcBodiesSuspended) {
    // A camera turn can bring a suspended body into view in the same frame.
    // Restore the collision entry on this thread before the parallel pose pass.
    const auto* hero = owner.player();
    const bool heroChanged = bodyCheckHero!=hero || (hero!=nullptr && hero->position()!=bodyCheckHeroPos);
    const bool needBodyScan = bodyCheckDirty || npcBodyCandidatesDirty || npcDispatchDirty ||
                              postPassCellChanges || heroChanged ||
                              !bodyCheckView || !bodyCheckView->sameView(view) ||
                              BodyObservations::watchedCount()!=0 ||
                              SimHooks::arenaFrozenWorld() || npcSimulationFixtureActive();
    if(needBodyScan) {
      refreshNpcCells();
      if(npcBodyCandidatesDirty || npcDispatchDirty) {
        refreshSocietyDispatch();
        npcBodyCandidatesOrder.assign(npcBodyCandidates.begin(),npcBodyCandidates.end());
        std::sort(npcBodyCandidatesOrder.begin(),npcBodyCandidatesOrder.end(),[](const Npc* a,const Npc* b) {
          return a->societyDispatchIndex<b->societyDispatchIndex;
          });
        npcBodyCandidatesDirty = false;
        }
      bool resumedAny = false;
      for(auto* npc:npcBodyCandidatesOrder)
        if(!npc->farOpponent && npc->bodySuspended() && bodyNeedsSimulation(*npc,view,npc->restingBodySuspended())) {
          npc->resumeBody();
          resumedAny = true;
          }
      bodyCheckView    = view;
      bodyCheckHero    = hero;
      bodyCheckHeroPos = hero!=nullptr ? hero->position() : Tempest::Vec3{};
      bodyCheckDirty   = resumedAny;
      if(resumedAny)
        simTierBodyValid = false;
      }
    }
  if(!catchUp)
    return;
  if(!hadSocietyWake && !farPoses && societyWalkOwnedCount==0 && !postPassCellChanges &&
     lastAnimPassView && lastAnimPassView->sameView(view) && societyPoseDebts.empty()) {
    FrameProfile::add(FrameProfile::Amount::NpcLatePoseCandidates,cachedLatePoses.size());
    return;
    }
  const auto& candidates = collectLatePoses(view,persistent);
  FrameProfile::add(FrameProfile::Amount::NpcLatePoseCandidates,candidates.size());
  const auto needsPose = [&](const Npc& npc) {
    if(npc.farOpponent)
      return npc.logicalPhysics() && (view.visible(npc) || view.nearCamera(npc));
    if(npc.societyWalkOwned())
      return view.visible(npc) || view.nearCamera(npc) || mustUpdateAnimation(npc,view) ||
             !owner.societyHoldsAnimation(npc);
    if(!npc.hasDeferredAnimation())
      return false;
    const bool societyWake = npc.hasSocietyAnimationDebt() &&
                             (npc.needsLayerPoseUpdate() || !owner.societyHoldsAnimation(npc) || mustUpdateAnimation(npc,view));
    return societyWake || view.visible(npc) || view.nearCamera(npc);
    };
#ifndef NDEBUG
  for(const auto& npc:npcArr) {
    if(npc->societyWalkOwned())
      continue;
    if((!persistent || !npc->societyPoseSuspended) && needsPose(*npc))
      assert(std::binary_search(candidates.begin(),candidates.end(),npc.get(),[](const Npc* a,const Npc* b) {
        return a->societyDispatchIndex<b->societyDispatchIndex;
        }));
    }
#endif
  if(candidates.empty())
    return;
  latePoses.clear();
  for(auto* npc:candidates) {
    if(!needsPose(*npc))
      continue;
    if(npc->societyWalkOwned()) {
      npc->wakeSociety();
      if(!needsPose(*npc))
        continue;
      }
    latePoses.push_back(npc);
    }
  if(latePoses.empty())
    return;
  latePosesDirty = true;
  static const bool meleeBenchActive = [] {
    const char* v = std::getenv("JIVAT_MELEE_BENCH");
    return v!=nullptr && v[0]!=0 && std::string_view(v)!="0";
    }();
  AnimationLod::beginPass();
  inAnimPass = true;
  anyPassCellChanges.store(false,std::memory_order_relaxed);
  {
    DynamicWorld::ReadOnlyQueryScope readOnly(meleeBenchActive ? nullptr : owner.physic());
    Workers::parallelTasks(latePoses,[&](Npc* npc) {
      npc->updateAnimation(0,npc->farOpponent!=nullptr);
      });
    }
  inAnimPass = false;
  drainDeferredAnimations();
  if(anyPassCellChanges.load(std::memory_order_relaxed)) {
    for(auto* npc:latePoses) {
      if(npc->npcPassCellChange) {
        npc->npcPassCellChange = false;
        noteNearSpatialMoved(*npc);
        npcCellChanges.push_back(npc);
        }
      }
    }
  AnimationLod::endPass();
  FrameProfile::add(FrameProfile::Amount::NpcAnimCatchUp,latePoses.size());
  }

void WorldObjects::noteNpcDeferredAnimation(Npc& npc) {
  if(inAnimPass) {
    if(!npc.deferredAnimPendingChange.exchange(true,std::memory_order_acq_rel)) {
      std::lock_guard guard(deferredAnimLock);
      deferredAnimChanges.push_back(&npc);
      }
    return;
    }
  applyDeferredAnimationState(npc);
  }

void WorldObjects::applyDeferredAnimationState(Npc& npc) {
  const bool want = npc.inNpcArr && npc.hasDeferredAnimation();
  const bool have = npc.deferredAnimIdx!=uint32_t(-1);
  if(want==have)
    return;
  if(want) {
    npc.deferredAnimIdx = uint32_t(deferredAnimations.size());
    deferredAnimations.push_back(&npc);
    } else {
    const uint32_t idx = npc.deferredAnimIdx;
    Npc* moved = deferredAnimations.back();
    deferredAnimations[idx] = moved;
    moved->deferredAnimIdx = idx;
    deferredAnimations.pop_back();
    npc.deferredAnimIdx = uint32_t(-1);
    }
  }

void WorldObjects::removeDeferredAnimation(Npc& npc) {
  if(npc.deferredAnimPendingChange.exchange(false,std::memory_order_acq_rel))
    std::erase(deferredAnimChanges,&npc);
  if(npc.deferredAnimIdx!=uint32_t(-1)) {
    const uint32_t idx = npc.deferredAnimIdx;
    Npc* moved = deferredAnimations.back();
    deferredAnimations[idx] = moved;
    moved->deferredAnimIdx = idx;
    deferredAnimations.pop_back();
    npc.deferredAnimIdx = uint32_t(-1);
    }
  }

void WorldObjects::drainDeferredAnimations() {
  if(deferredAnimChanges.empty())
    return;
  for(Npc* npc:deferredAnimChanges) {
    npc->deferredAnimPendingChange.store(false,std::memory_order_relaxed);
    applyDeferredAnimationState(*npc);
    }
  deferredAnimChanges.clear();
  }

void WorldObjects::syncDeferredAnimation() {
  lastDeferredSyncVisitedCount = 0;
  drainDeferredAnimations();
  if(deferredAnimations.empty())
    return;
  if(deferredAnimations.size()>1) {
    std::sort(deferredAnimations.begin(),deferredAnimations.end(),[](const Npc* a,const Npc* b) {
      return a->npcOrderSeq<b->npcOrderSeq;
      });
    }
  deferredSyncScratch.clear();
  deferredSyncScratch.swap(deferredAnimations);
  for(Npc* npc:deferredSyncScratch)
    npc->deferredAnimIdx = uint32_t(-1);
  for(Npc* npc:deferredSyncScratch) {
    if(!npc->inNpcArr || !npc->hasDeferredAnimation())
      continue;
    ++lastDeferredSyncVisitedCount;
    if(deferredSyncOrderProbe!=nullptr)
      deferredSyncOrderProbe->push_back(npc->npcOrderSeq);
    npc->updateAnimation(0);
    if(npc->inNpcArr && npc->hasDeferredAnimation())
      applyDeferredAnimationState(*npc);
    }
  deferredSyncScratch.clear();
  }
