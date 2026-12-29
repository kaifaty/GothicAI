#include "npc.h"
#include "npc_melee_shadow.h"

#include <Tempest/Log>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

#include "world/simhooks.h"
#include "world/benchhooks.h"
#include "game/bodyimpact.h"
#include "game/gamerules.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "physics/dynamicworld.h"
#include "physics/collisionworld.h"
#include "physics/physics_handoff.h"
#include "physics/ragdoll.h"
#include "world/bullet.h"
#include "world/world.h"
#include "frameprofile.h"
#include "settings.h"

using namespace Tempest;

bool Npc::setRagdollDown(bool death) {
  mutableHandle().attribute[ATR_HITPOINTS] = death ? 0 : 1;
  onNoHealth(death,HS_NoSound);
  return isDown();
  }

void Npc::addRagdollImpulse(const Vec3& impulse) {
  if(ragdoll)
    ragdoll->addImpulse(impulse);
  }

float Npc::physicsMass() const {
  if(ragdoll)
    return ragdoll->mass();
  if(living)
    return living->mass();
  const auto* skeleton = visual.visualSkeleton();
  const float base = skeleton!=nullptr ? Ragdoll::speciesMass(skeleton->name()) : 75.f;
  return std::max(0.01f,base*std::abs(sz[0]*sz[1]*sz[2]));
  }

bool Npc::addSpellImpulse(const Vec3& impulseNs, bool reaction, Npc* culprit) {
  if(logicalPhysics() || !Settings::physicsFlags().spellPhysics || spellFrozen() ||
     !std::isfinite(impulseNs.x) || !std::isfinite(impulseNs.y) || !std::isfinite(impulseNs.z) ||
     impulseNs.quadLength()<=0.f)
    return false;
  // A spell's blow inside a dodge's window does not throw the dodger (its damage is refused in takeDamage)
  if(reaction && isMeleeDodgeInvulnerable())
    return false;
  if(ragdoll) {
    ragdoll->addImpulse(impulseNs,culprit);
    ensureRagdollState().bodyImpactLaunchCulprit = culprit!=nullptr ? culprit->handlePtr() : std::weak_ptr<NpcRecord>();
    return true;
    }
  if(!isDown() && isHuman() && isInParkourTraversal()) {
    if(interruptTraversalToRagdoll(culprit,nullptr,-1,nullptr,&impulseNs)) {
      ensureRagdollState().bodyImpactLaunchCulprit = culprit!=nullptr ? culprit->handlePtr() : std::weak_ptr<NpcRecord>();
      return true;
      }
    }
  if(!isDown() && isPlayer() && isHuman() &&
     !mvAlgo.isTraversalActive() && bodyStateMasked() != BS_CLIMB &&
     !mvAlgo.isInAir() && !mvAlgo.isFalling() &&
     !mvAlgo.isJumpUp() && !mvAlgo.isClimb() &&
     !isInWater() && !mvAlgo.isSwim() && !mvAlgo.isDive()) {
    const float horizNs = std::hypot(impulseNs.x, impulseNs.z);
    if(horizNs >= 90.f && horizNs <= 450.f && triggerParkourPushRecovery(impulseNs)) {
      ensureRagdollState().bodyImpactLaunchCulprit = culprit!=nullptr ? culprit->handlePtr() : std::weak_ptr<NpcRecord>();
      return true;
      }
    }
  if(isDown()) {
    auto& rs = ensureRagdollState();
    rs.pendingSpellImpulse += impulseNs;
    rs.spellImpulseCulprit = culprit!=nullptr ? culprit->handlePtr() : std::weak_ptr<NpcRecord>();
    return true;
    }
  updateRagdollQuestAnchor();
  if(!mvAlgo.addSpellImpulse(impulseNs,physicsMass(),reaction))
    return false;
  auto& rs = ensureRagdollState();
  rs.spellImpulseCulprit = culprit!=nullptr ? culprit->handlePtr() : std::weak_ptr<NpcRecord>();
  rs.bodyImpactLaunchCulprit = rs.spellImpulseCulprit;
  rs.bodyImpactSpellFlight = true;
  if(living)
    living->setNoiseCulprit(culprit);
  if(!isPlayer() && isHuman() && rs.questReturn.hasAnchor &&
     Settings::physicsFlags().questGuard) {
    if(!rs.questReturn.armed)
      rs.questReturn.hazards = 0;
    rs.questReturn.armed = true;
    rs.questSpellThrow = true;
    }
  owner.noteNpcRagdollPrepare(*this);
  return true;
  }

Npc::RagdollRuntimeState& Npc::ensureRagdollState() {
  if(!ragdollState)
    ragdollState = std::make_unique<RagdollRuntimeState>();
  return *ragdollState;
  }

// Commit once on the world thread. The routine, route, target, action and
// pending tick stay with the same entity, even when Jolt releases its body.
void Npc::publishSimTier(NpcSimTier next,bool streamPhysics) {
  if(streamPhysics)
    setLogicalPhysics(!WorldEntities::ActorSimulation::needsBody(next,inTransit()));
  applySimTier(next);
  if(streamPhysics && !logicalPhysics() && hasRagdollDormant() && Settings::physicsFlags().ragdoll)
    prepareRagdoll();
  }

void Npc::setLogicalPhysics(bool logical) {
  if(logical==physic.isLogical())
    return;
  if(walkInterval)
    wakeSociety();
  if(!logical) {
    if(farOpponent || farAttackers)
      owner.stopFarFight(*this);
    // Resolve the camera pose while foot contacts are still disabled.
    syncDeferredAnimation();
    physic.setLogical(false);
    meleeShadowSuspended=false;
    owner.noteNpcRagdollPrepare(*this);
    return;
    }

  // Resolve a live fall once, while the last support is still queryable.
  // A downed actor already owns a health outcome and retains its saved pose.
  if(!isDown() && (highFallRagdoll || isInAir()) && owner.physic()->terrainReady(position(),position())) {
    const auto at=position();
    const auto floor=owner.physic()->landRay(at+Vec3(0,30,0));
    const auto water=owner.physic()->waterRay(at,60.f);
    const bool swim=water.hasCol && hasSwimAnimations() &&
                    (!floor.hasCol || floor.v.y+mvAlgo.waterDepthChest()<=water.wdepth+.01f);
    const auto landY=swim ? water.wdepth-mvAlgo.waterDepthChest() : floor.hasCol ? floor.v.y : at.y;
    auto speed=mvAlgo.spellVelocity()*.001f;
    float from=at.y;
    bool landed=false;
    if(highFallRagdoll && ragdollState) {
      auto& fall=ragdollState->highFall;
      speed=fall.entrySpeed;
      from=fall.entryY;
      landed=fall.landed;
      fall.landed=true;
      }
    if(!landed && !swim && floor.hasCol && speed.y<0.f) {
      const auto impact=BodyImpact::highFallVanillaSpeed(speed.x,speed.y,speed.z,from,landY,DynamicWorld::gravity);
      takeFallDamage({0,-impact,0});
      }
    if(!landed && !isDown() && (floor.hasCol || swim)) {
      setViewPosition({at.x,landY,at.z});
      physic.setPosition(position());
      }
    }
  if(isLiveRagdollFall() && !isDown()) {
    releaseRagdoll(false);
    clearRagdollDormant();
    if(meleeCombat)
      meleeCombat->knockdown=false;
    highFallRagdoll=false;
    if(ragdollState)
      ragdollState->recovering=false;
    }
  if(meleeShadow && meleeShadow->window && !isDown()) {
    resolveMeleeContacts();
    if(meleeShadow->window) {
      auto& swing=*meleeShadow;
      swing.detached=true;
      swing.magnet={};
      // A contact already consumed this swing. Otherwise use the remaining
      // animation event and its ordinary range, guard and damage rules.
      swing.contactConsumed|=swing.physicsHits && swing.stopped;
      swing.physicsHits=swing.contactConsumed;
      }
    }
  physic.setLogical(true);
  restingBody=false;
  suspendRagdoll();
  mvAlgo.takeRagdollControl();
  }

void Npc::suspendRagdoll() {
  // Removed/invalid NPCs can survive until world unload and still receive a
  // transform update at deadPoint. Keep that update out of shadow physics.
  meleeShadowSuspended = true;
  if(meleeCombat)
    meleeCombat->fighter = {};
  clearMeleeShadow();
  if(ragdollState) {
    ragdollState->pendingSpellImpulse = {};
    ragdollState->spellImpulseCulprit.reset();
    ragdollState->arrowImpacts.clear();
    ragdollState->hasLastPosition = false;
    ragdollState->lastVelocity = {};
    }
  living.reset();
  const bool hadBody = ragdoll!=nullptr;
  if(hadBody)
    ensureRagdollState().dormant = ragdoll->state();
  releaseRagdoll(false);
  if(hadBody)
    physic.setEnable(false);
  }

bool Npc::createRagdoll(const Vec3* overrideVelocityCmS) {
  if(usesSimplifiedMovement())
    return false;
  const auto* skeleton = visual.visualSkeleton();
  if(skeleton==nullptr || !visual.hitZoneShape().isValid())
    return false;
  updateAnimation(0,true);
  Vec3 velocity;
  if(overrideVelocityCmS!=nullptr) {
    velocity = *overrideVelocityCmS;
    const float speed = velocity.length();
    if(!std::isfinite(speed))
      velocity = {};
    else if(speed>5000.f)
      velocity *= 5000.f/speed;
    } else {
    const auto now = owner.tickCount();
    if(ragdollState && ragdollState->hasLastPosition && now>=ragdollState->lastTick && now-ragdollState->lastTick<=250) {
      // A hit before this NPC's tick, or immediately after the world tick, leaves its root at
      // the last live sample. Carry that sample's velocity instead of treating it as a stop.
      velocity = ragdollState->lastVelocity;
      const auto delta = position()-ragdollState->lastPosition;
      if(now>ragdollState->lastTick && delta.length()>0.f)
        velocity = delta*(1000.f/float(now-ragdollState->lastTick));
      const float speed = velocity.length();
      if(!std::isfinite(speed))
        velocity = {}; else if(speed>3000.f)
        velocity *= 3000.f/speed;
      }
    }
  size_t ragBoneCount = 0;
  const auto* ragBones = visual.livingPose(ragBoneCount);
  auto body = owner.physic()->createRagdoll(*skeleton,visual.hitZoneShape(),ragBones,
                                          ragBoneCount,visual.transform(),velocity);
  if(!body || !body->valid())
    return false;
  if(hasRagdollDormant() && !body->restore(*ragdollState->dormant)) {
    clearRagdollDormant();
    return false;
    }
  clearRagdollDormant();
  ragdoll = std::move(body);
  owner.noteNpcRagdoll(*this,true);
  owner.noteNpcRagdollPrepare(*this);
  ragdoll->setNpc(this);
  auto& rs = ensureRagdollState();
  if(const auto culprit = rs.spellImpulseCulprit.lock())
    ragdoll->setNoiseCulprit(owner.rules().findNpc(culprit.get()));
  dispatchArrowPhysics(*ragdoll);
  if(Settings::physicsFlags().spellPhysics && rs.pendingSpellImpulse.quadLength()>0.f) {
    const auto culprit = rs.spellImpulseCulprit.lock();
    ragdoll->addImpulse(rs.pendingSpellImpulse,owner.rules().findNpc(culprit.get()));
    }
  rs.pendingSpellImpulse = {};
  rs.spellImpulseCulprit.reset();
  visual.pose().clearGaze();
  rs.startTick = owner.tickCount();
  rs.getupBlockedTick = 0;
  physic.setEnable(false);
  mvAlgo.takeRagdollControl();
  syncRagdoll();
  if(const auto* trace=std::getenv("JIVAT_RAGDOLL_TRACE");trace!=nullptr && trace[0]=='1')
    Log::i("[ragdoll] created actor=",displayName()," hero=",isPlayer()," parts=",ragdoll->partCount()," dead=",isDead());
  return true;
  }

void Npc::releaseRagdoll(bool blend) {
  finishRagdollBrace("release");
  const bool hadBody = ragdoll!=nullptr;
  if(hadBody)
    if(const auto* trace=std::getenv("JIVAT_RAGDOLL_TRACE");trace!=nullptr && trace[0]=='1')
      Log::i("[ragdoll] released actor=",displayName()," hero=",isPlayer()," parts=",ragdoll->partCount()," dead=",isDead());
  visual.pose().clearRagdollPose(blend,owner.tickCount());
  ragdoll.reset();
  owner.noteNpcRagdoll(*this,false);
  if(ragdollState)
    ragdollState->ragdollPose.clear();
  if(hadBody && hnpc)
    physic.setEnable(!isDead());
  }

// Up to the top of the head as the skeleton stands at rest, cm.
static float standingHeight(const Skeleton* sk) {
  constexpr float Skull = 20.f; // over the joint of the head
  const size_t head = sk!=nullptr ? sk->findRole(BoneRole::Head) : SkeletonProfile::Invalid;
  if(head==SkeletonProfile::Invalid)
    return 0;
  Matrix4x4 m;
  m.identity();
  for(size_t n=head; n<sk->nodes.size(); n=sk->nodes[n].parent)
    m = sk->nodes[n].tr*m;
  return m.at(3,1)+Skull;
  }

bool Npc::recoverRagdoll(bool force) {
  if(!ragdoll)
    return true;
  if(isDead())
    return false;
  checkRagdollQuestHazard();
  bool returnToAnchor = needsRagdollQuestReturn();
  const bool inPreGetup = ragdoll->preGetupActive();
  if(!force && !returnToAnchor && inPreGetup && !ragdoll->preGetupReady())
    return false;
  const uint64_t startTick = ragdollState ? ragdollState->startTick : 0;
  if(!force && !returnToAnchor && !inPreGetup &&
     !ragdoll->isSleeping() && (owner.tickCount()-startTick<500 || !ragdoll->settled()))
    return false;

  // Under a low roof or in a chink a person lies until there is room to stand near, but not for ever.
  constexpr uint64_t RoomWait = 3000, RoomCheck = 250;
  auto&      roomState  = ensureRagdollState();
  const auto now = owner.tickCount();
  if(!returnToAnchor && roomState.getupBlockedTick!=0 && now<roomState.getupCheckTick)
    return false;
  const bool onBack = ragdoll->onBack();
  const auto pelvis = ragdoll->pelvisTransform();
  const auto place  = physic.getupPlace({pelvis.at(3,0),pelvis.at(3,1),pelvis.at(3,2)},mvAlgo.stepHeight(),standingHeight(visual.visualSkeleton()));
  Vec3       at     = place.at;
  // A timed live get-up must not release the body into a ravine before the
  // usual ten-metre hazard has had time to arm the quest return.
  if(isLiveRagdollFall() && !place.floor && roomState.questReturn.armed &&
     roomState.questReturn.hasAnchor && Settings::physicsFlags().questGuard && !isPlayer()) {
    roomState.questReturn.hazards |= RagdollSave::QuestReturn::fell;
    returnToAnchor = true;
    }

  if(!returnToAnchor && !place.room) {
    if(roomState.getupBlockedTick==0)
      roomState.getupBlockedTick = now;
    if(now-roomState.getupBlockedTick<RoomWait) {
      roomState.getupCheckTick = now+RoomCheck;
      return false;
      }
    }

  if(returnToAnchor) {
    auto& rs = ensureRagdollState();
    rs.questFrom = position();
    at = rs.questReturn.anchor;
    ++rs.questReturns;
    }

  // Sample frame 0 of the get-up clip once (used for both Stage 5 Pre-Getup motor tuck and yaw alignment).
  // When Step 3 Layer 5 -> Layer 2A handoff is ready, drive Pre-Getup (0.18 s) toward a crouched/kneeling
  // ready pose (mid-rise of T_WOUNDED*_2_STAND) instead of flat prone S_WOUNDED* frame 0.
  const bool handoffLayer2A = !returnToAnchor && canHandoffPhysicsToMotionMatch();
  const char* wounded = onBack ? "S_WOUNDEDB" : "S_WOUNDED";
  const char* riseClip = onBack ? "T_WOUNDEDB_2_STAND" : "T_WOUNDED_2_STAND";
  Pose sampled;
  const Animation::Sequence* woundedSeq = nullptr;
  bool sampledOk = false;
  if(!returnToAnchor) {
    if(const auto* sk = visual.visualSkeleton()) {
      const auto* seq = sk->sequence(wounded);
      const auto* crouchSeq = handoffLayer2A ? sk->sequence(riseClip) : nullptr;
      if(crouchSeq != nullptr && crouchSeq->data != nullptr) {
        sampled.setSkeleton(sk);
        AnimationSolver solver;
        solver.setSkeleton(sk);
        if(sampled.startAnim(solver,crouchSeq,0,BS_NONE,Pose::Force,0)) {
          const uint64_t crouchT = uint64_t(std::round(float(crouchSeq->totalTime()) * 0.45f));
          sampled.update(0,crouchT);
          woundedSeq = seq != nullptr ? seq : crouchSeq;
          sampledOk  = true;
          }
        }
      if(!sampledOk && seq!=nullptr && seq->data!=nullptr) {
        sampled.setSkeleton(sk);
        AnimationSolver solver;
        solver.setSkeleton(sk);
        if(sampled.startAnim(solver,seq,0,BS_NONE,Pose::Force,0)) {
          sampled.update(0,0);
          woundedSeq = seq;
          sampledOk  = true;
          }
        }
      }
    }

  // Stage 5 Pre-Getup: softly drive sprawled limbs toward frame 0 of S_WOUNDED / S_WOUNDEDB
  // (6 Hz, zeta = 1.0, 0.18 s) before releasing the ragdoll into the animated get-up crossfade.
  if(!force && !returnToAnchor && !inPreGetup && Ragdoll::activeRagdollV2() && sampledOk) {
    if(ragdoll->startPreGetup(sampled.transform(),sampled.boneCount(),0.18f))
      return false;
    }

  // Rebase the animated frame while the physical overlay still holds the shown pose.
  if(returnToAnchor) {
    angle = ensureRagdollState().questReturn.angle;
    } else {
    Vec3 bodyAxisXZ;
    if(ragdoll->lyingAxisXZ(bodyAxisXZ)) {
      // Align the get-up clip's lying pelvis->chest axis with the physical body's real
      // horizontal orientation on the ground so the character never twists through the floor.
      Vec3 clipAxisXZ(0.f,0.f,onBack ? -1.f : 1.f);
      if(sampledOk && woundedSeq!=nullptr) {
        if(const auto* sk = visual.visualSkeleton()) {
          const size_t pelvisBone = sk->findRole(BoneRole::Pelvis);
          size_t upperBone = sk->findRole(BoneRole::Chest);
          if(upperBone==SkeletonProfile::Invalid) upperBone = sk->findRole(BoneRole::Spine1);
          if(upperBone==SkeletonProfile::Invalid) upperBone = sk->findRole(BoneRole::Spine);
          if(upperBone==SkeletonProfile::Invalid) upperBone = sk->findRole(BoneRole::Head);
          if(pelvisBone<sk->nodes.size() && upperBone<sk->nodes.size()) {
            Matrix4x4 pMat, uMat;
            if(sampled.animRelative(woundedSeq->name,0.f,size_t(-1),pelvisBone,pMat) &&
               sampled.animRelative(woundedSeq->name,0.f,size_t(-1),upperBone,uMat)) {
              const float cx = uMat.at(3,0)-pMat.at(3,0);
              const float cz = uMat.at(3,2)-pMat.at(3,2);
              const float clen = std::hypot(cx,cz);
              if(clen>5.f)
                clipAxisXZ = Vec3(cx/clen,0.f,cz/clen);
              }
            }
          }
        }
      angle = Ragdoll::recoveryYawDeg(bodyAxisXZ,clipAxisXZ);
      } else {
      const auto physicalRoot = ragdoll->rootTransform();
      const float fx = physicalRoot.at(2,0), fz = physicalRoot.at(2,2);
      if(fx*fx+fz*fz>1e-6f)
        angle = 90.f-std::atan2(fx,fz)*180.f/float(M_PI);
      }
    }
  setViewPosition(at);
  physic.setPosition(at);
  auto& objMat = ensureRagdollState().objectMatrix;
  objMat.identity();
  objMat.translate(x,y,z);
  objMat.rotateOY(90-angle);
  objMat.scale(sz[0],sz[1],sz[2]);
  visual.setObjMatrix(objMat,false);
  visual.pose().clearGaze();
  visual.pose().stopAllAnim();

  // Step 3: direct 1-pass Layer 5 Pre-Getup -> Layer 2A Motion Matching handoff (skips scripted S_WOUNDED*,
  // keeps Pose::saveRagdollRecovery 56-bone format completely invariant).
  PhysicsHandoffState handoff;
  if(handoffLayer2A) {
    if(const auto* sk = visual.visualSkeleton())
      handoff = PhysicsHandoffState::captureFromRagdoll(*ragdoll,*sk,at.y,rotationRad(),true);
    }
  bool usedLayer2A = false;
  if(handoff.valid) {
    visual.startAnimAndGet("S_RUN",owner.tickCount(),true);
    usedLayer2A = handoffPhysicsToMotionMatch(handoff,at.y);
    }
  if(!usedLayer2A) {
    if(visual.startAnimAndGet(*this,wounded,calcAniComb(),isLiveRagdollFall() ? BS_LIE : BS_UNCONSCIOUS)==nullptr) {
      // Creatures without wounded poses retain the standard idle fallback.
      visual.startAnimAndGet("S_RUN",owner.tickCount(),true);
      }
    }
  finishRagdollBrace("getup");
  // Do not interpolate a world-space corpse pose across the whole ravine (or override Layer 2A blend).
  releaseRagdoll(!returnToAnchor && !usedLayer2A);
  clearRagdollDormant();
  auto& rs = ensureRagdollState();
  if(!returnToAnchor)
    rs.questReturn.armed = false;
  rs.recovering = !usedLayer2A;
  rs.hasLastPosition = false;
  rs.lastVelocity = {};
  mvAlgo.clearSpeed();
  durtyTranform = TR_Pos|TR_Rot|TR_Scale;
  return true;
  }

void Npc::updateRagdollQuestAnchor(bool checkedNotSimplified) {
  const auto now = owner.tickCount();
  if(ragdollState && ragdollState->questSampleTick!=0 && now>=ragdollState->questSampleTick && now-ragdollState->questSampleTick<250)
    return;
  if(!checkedNotSimplified && usesSimplifiedMovement())
    return;
  // Training (JIVAT_FREEZE_WORLD): NPCs outside the arena stand still, so their anchors
  // keep the value sampled before the arena; resampling all of them costs two rays each.
  if(SimHooks::arenaFrozenWorld() && !SimHooks::arenaIsActor(*this))
    return;
  const auto& physFlags = Settings::physicsFlags();
  if(isPlayer() || !isHuman() || isDown() || ragdoll || interactive()!=nullptr ||
     isRagdollQuestArmed() ||
     !physFlags.questGuard ||
     (!physFlags.ragdoll && !physFlags.meleePosture) || mvAlgo.state()!=MoveAlgo::Run)
    return;
  auto& rs = ensureRagdollState();
  rs.questSampleTick = now;
  const auto at = position();
  if(rs.questHasSamplePos && (at-rs.questSamplePos).quadLength()<1.f) {
    if(rs.questReturn.hasAnchor)
      rs.questReturn.angle = angle;
    return;
    }
  rs.questSamplePos = at;
  rs.questHasSamplePos = true;
  const auto floor = owner.physic()->landRay(at+Vec3(0,15,0),45.f);
  if(!floor.hasCol || floor.n.y<0.7f || std::abs(floor.v.y-at.y)>30.f)
    return;
  const auto water = owner.physic()->waterRay(at,15.f);
  if(water.hasCol)
    return;
  rs.questReturn.anchor = {at.x,floor.v.y,at.z};
  rs.questReturn.angle = angle;
  rs.questReturn.hasAnchor = true;
  }

bool Npc::needsRagdollQuestReturn() const {
  return ragdollState && ragdollState->questReturn.armed && ragdollState->questReturn.hasAnchor &&
         ragdollState->questReturn.hazards!=0 &&
         !isPlayer() && isHuman() && !isDead() && Settings::physicsFlags().questGuard;
  }

void Npc::checkRagdollQuestHazard() {
  if(!ragdollState || !ragdollState->questReturn.armed || !Settings::physicsFlags().questGuard)
    return;
  auto& qr = ragdollState->questReturn;
  auto at = position();
  if(ragdoll) {
    const auto pelvis = ragdoll->pelvisTransform();
    at = Vec3(pelvis.at(3,0),pelvis.at(3,1),pelvis.at(3,2));
    }
  if(at.y<qr.anchor.y-RagdollSave::QuestReturn::maxFall)
    qr.hazards |= RagdollSave::QuestReturn::fell;
  if((qr.hazards & RagdollSave::QuestReturn::water)==0) {
    const auto water = owner.physic()->waterRay(at,60.f);
    if(water.hasCol) {
      // The padded water ray can start below a dry bank or bridge. A solid
      // support between the pelvis and that lower surface keeps the body dry.
      const auto support = water.wdepth<at.y ? owner.physic()->landRay(at,at.y-water.wdepth) : DynamicWorld::RayLandResult();
      if(!support.hasCol || support.v.y<=water.wdepth)
        qr.hazards |= RagdollSave::QuestReturn::water;
      }
    }
  }

bool Npc::recoverSpellThrow() {
  if(!ragdollState || !ragdollState->questSpellThrow || ragdoll || isDown() || !ragdollState->questReturn.armed)
    return false;
  checkRagdollQuestHazard();
  const bool returnToAnchor = needsRagdollQuestReturn();
  auto& rs = *ragdollState;
  rs.questReturn.armed = false;
  rs.questSpellThrow = false;
  if(!returnToAnchor)
    return false;
  rs.questFrom = position();
  ++rs.questReturns;
  angle = rs.questReturn.angle;
  const auto at = rs.questReturn.anchor;
  setViewPosition(at);
  physic.setPosition(at);
  living.reset();
  clearArrowImpacts();
  mvAlgo.takeRagdollControl();
  rs.hasLastPosition = false;
  rs.lastVelocity = {};
  setAnim(Anim::Idle);
  durtyTranform = TR_Pos|TR_Rot|TR_Scale;
  return true;
  }

void Npc::prepareRagdoll() {
  if(usesSimplifiedMovement())
    return;
  prepareRagdollImpl();
  }

void Npc::prepareRagdollAndLiving() {
  // An actor inserted mid-tick can be logical before its first tier assignment.
  if(usesSimplifiedMovement()) {
    living.reset();
    return;
    }
  prepareRagdollImpl();
  prepareLivingBodyImpl();
  }

bool Npc::canParkRagdollPrepare() const {
  if(!inNpcArr || societySleeping || walkInterval || farOpponent!=nullptr)
    return true;
  if(physic.isLogical())
    return !living;
  if(simTier()!=NpcSimTier::Simplified || isPlayer())
    return false;
  const auto benchMode = meleeBenchMode();
  const bool benchRig  = benchMode==MeleeBenchMode::Full || benchMode==MeleeBenchMode::Chain || benchMode==MeleeBenchMode::Blade;
  if(benchRig)
    return false;
  return !ragdoll && !hasRagdollDormant() && !isDown() && !isInAir() &&
         !isRagdollQuestArmed() && !isRagdollQuestSpellThrow() && !hasArrowImpacts() && !isLiveRagdollFall() &&
         !living && !spellFrozen() && !livingWasFrozen && !isMeleeFighter() &&
         !SimHooks::navDemosFullSimulation(*this);
  }

void Npc::prepareRagdollImpl() {
  if(simTier()==NpcSimTier::Simplified && !ragdoll && !hasRagdollDormant() && !isDown() && !isInAir() &&
     !isRagdollQuestArmed() && !isRagdollQuestSpellThrow() && !hasArrowImpacts() && !isLiveRagdollFall())
    return;
  const auto& physFlags = Settings::physicsFlags();
  if(ragdollState) {
    if(!isDown() || !physFlags.spellPhysics)
      ragdollState->pendingSpellImpulse = {};
    if(!physFlags.spellPhysics || (!isDown() && !isInAir()))
      ragdollState->spellImpulseCulprit.reset();
    }
  if(!physFlags.arrowSticking)
    visual.clearStuckArrows();
  if(!physFlags.arrowPhysics)
    clearArrowImpacts();
  if(ragdollState && !ragdollState->questSpellThrow && !ragdoll && !isDown() &&
     ragdollState->questReturn.armed && ragdollState->questReturn.hazards!=0) {
    if(!needsRagdollQuestReturn()) {
      ragdollState->questReturn.armed = false;
      }
    else if(visual.pose().isStanding()) {
      // Finish at the dry point too: get-up root motion must not carry a quest
      // NPC straight over the same edge again. 'armed' also survives a mid-rise save.
      const auto at = ragdollState->questReturn.anchor;
      setViewPosition(at);
      physic.setPosition(at);
      mvAlgo.clearSpeed();
      ragdollState->questReturn.armed = false;
      }
    }
  updateRagdollQuestAnchor(true);
  if(isLiveRagdollFall() || parkourActive)
    return;
  const bool enabled = physFlags.ragdoll;
  if(!enabled) {
    if(isDown())
      clearArrowImpacts();
    if(ragdollState && ragdollState->hasLastPosition) {
      ragdollState->hasLastPosition = false;
      ragdollState->lastVelocity = {};
      }
    if(ragdoll) {
      ensureRagdollState().dormant = ragdoll->state();
      // Legacy fall alignment expects the actor origin at the floor. Rebase while
      // the overlay still holds the shown world pose, keeping the dormant body fixed.
      const auto pelvis = ragdoll->pelvisTransform();
      const Vec3 at(x,pelvis.at(3,1),z);
      const auto floor = owner.physic()->landRay(at+Vec3(0,80,0),380.f);
      if(floor.hasCol && floor.n.y>0.25f)
        setViewPosition({x,floor.v.y,z});
      ragdoll.reset();
      physic.setPosition(position());
      visual.setObjMatrix(mkPositionMatrix(),false);
      releaseRagdoll(true);
      physic.setEnable(!isDead());
      mvAlgo.clearSpeed();
      durtyTranform = TR_Pos|TR_Rot|TR_Scale;
      }
    if(!isDown()) {
      if(hasRagdollDormant())
        physic.setEnable(true);
      clearRagdollDormant();
      if(ragdollState) {
        ragdollState->legacyDown = false;
        ragdollState->recovering = false;
        }
      }
    return;
    }
  if(!isDown()) {
    if(ragdollState)
      ragdollState->legacyDown = false;
    clearRagdollDormant();
    if(ragdoll)
      recoverRagdoll();
    else {
      if(ragdollState)
        ragdollState->recovering = false;
      if(!physic.isEnabled())
        physic.setEnable(true);
      }
    auto& rs = ensureRagdollState();
    const auto now = owner.tickCount();
    if(rs.hasLastPosition && now>rs.lastTick && now-rs.lastTick<=250) {
      rs.lastVelocity = (position()-rs.lastPosition)*(1000.f/float(now-rs.lastTick));
      const float speed = rs.lastVelocity.length();
      if(!std::isfinite(speed))
        rs.lastVelocity = {}; else if(speed>3000.f)
        rs.lastVelocity *= 3000.f/speed;
      } else if(!rs.hasLastPosition || now!=rs.lastTick) {
      rs.lastVelocity = {};
      }
    rs.lastPosition = position();
    rs.lastTick = now;
    rs.hasLastPosition = true;
    return;
    }
  if(ragdoll || isRagdollLegacyDown() || (isRagdollRecovering() && !hasRagdollDormant())) {
    if(ragdoll)
      dispatchArrowPhysics(*ragdoll);
    else
      clearArrowImpacts();
    return;
    }
  if(!createRagdoll()) {
    ensureRagdollState().legacyDown = true;
    clearArrowImpacts();
    Log::e("ragdoll: unsupported skeleton or body state for ",displayName());
    }
  }

void Npc::prepareLivingBody() {
  if(usesSimplifiedMovement()) {
    living.reset();
    return;
    }
  prepareLivingBodyImpl();
  }

void Npc::prepareLivingBodyImpl() {
  const auto benchMode = meleeBenchMode();
  const bool benchRig = benchMode==MeleeBenchMode::Full || benchMode==MeleeBenchMode::Chain || benchMode==MeleeBenchMode::Blade;
  if(!benchRig && simTier()==NpcSimTier::Simplified && !living && !spellFrozen() && !livingWasFrozen &&
     !hasArrowImpacts() && !isMeleeFighter() && !SimHooks::navDemosFullSimulation(*this))
    return;
  if(currentInteract!=nullptr)
    livingWasInteracting = true;
  else if(visual.pose().isStanding())
    livingWasInteracting = false;
  else if(visual.pose().hasState(BS_MOBINTERACT))
    livingWasInteracting = true;
  else if(livingWasInteracting && !visual.pose().hasState(BS_CLIMB))
    livingWasInteracting = false;
  // Mob clips align their bones independently of the walking root. Their short
  // pose changes are real animation, but are not contact velocities. Detach can
  // clear currentInteract before ToStand finishes; retain the suspension until
  // that clip ends or ordinary movement interrupts it. Idle successors can keep
  // the interaction body-state tag, so recognize their standing pose explicitly.
  const bool interacting = currentInteract!=nullptr || livingWasInteracting;
  const bool frozen = spellFrozen();
  if(frozen!=livingWasFrozen) {
    // Enter with a completely kinematic rig, discarding any active hit reaction.
    // On thaw the ordinary living-body policy decides whether this rig is still needed.
    living.reset();
    livingRetryTick = 0;
    livingNeedsRebuild = false;
    livingWasFrozen = frozen;
    clearArrowImpacts();
    }
  const auto* hero = owner.player();
  // Fighters and population actors retain the same rig as actors near the hero.
  const bool keep = MeleeFighter::keepPhysics(Settings::physicsFlags().livingBodies,!isPlayer() && hero!=nullptr,
                                             isMeleeFighter() || SimHooks::navDemosFullSimulation(*this),bool(living),
                                             hero!=nullptr ? qDistTo(*hero) : 0.f);
  if(benchMode==MeleeBenchMode::Base || isDown() || ragdoll || interacting || (!benchRig && !frozen && !keep)) {
    living.reset();
    livingRetryTick = 0;
    livingNeedsRebuild = false;
    clearArrowImpacts();
    return;
    }
  if(frozen)
    clearArrowImpacts();
  if(livingNeedsRebuild || (!benchRig && living && !living->isKinematic() &&
                            !Settings::physicsFlags().arrowPhysics && !Settings::physicsFlags().meleeReactions)) {
    living.reset();
    livingNeedsRebuild = false;
    }
  if(living) {
    if(!frozen)
      dispatchArrowPhysics(*living);
    return;
    }
  if(owner.tickCount()<livingRetryTick) {
    clearArrowImpacts();
    return;
    }
  const auto* skeleton = visual.visualSkeleton();
  if(skeleton==nullptr || !visual.hitZoneShape().isValid()) {
    if(benchRig) throw std::runtime_error("Melee benchmark requires a skeleton with fitted HitZones");
    clearArrowImpacts();
    return;
    }
  // Only birth needs a forced solve. Subsequent targets come from the normal
  // animation update, including IK/aim/flinch, without solving the pose twice.
  updateAnimation(0,true);
  living = owner.physic()->createKinematicBody(*skeleton,visual.hitZoneShape(),visual.pose().transform(),
                                             visual.pose().boneCount(),visual.transform());
  if(benchRig && !living)
    throw std::runtime_error("melee benchmark requires a valid 24-part living body");
  if(living) {
    living->setNpc(this);
    if(benchMode==MeleeBenchMode::Full || benchMode==MeleeBenchMode::Chain)
      if(!living->configureBench(benchMode==MeleeBenchMode::Full ? Ragdoll::BenchMode::Full : Ragdoll::BenchMode::Chain,
                                meleeBenchDynamicPelvis ? Ragdoll::BenchPelvis::Dynamic : Ragdoll::BenchPelvis::Kinematic))
        throw std::runtime_error("melee benchmark motor configuration failed");
    if(ragdollState)
      if(const auto culprit = ragdollState->spellImpulseCulprit.lock())
        living->setNoiseCulprit(owner.rules().findNpc(culprit.get()));
    }
  else
    livingRetryTick = owner.tickCount()+1000;
  if(living && !frozen)
    dispatchArrowPhysics(*living);
  else
    clearArrowImpacts();
  }

bool Npc::stickArrow(ItemView&& arrow, size_t bone, const Matrix4x4& worldMatrix,
                     std::string_view visualName, const Vec3* boneAt) {
  // A corpse hit is selected after the native step, before the usual pose export.
  // Bind against that same current pose so the first sync cannot move the pin twice.
  if(ragdoll)
    syncRagdoll();
  if(bone>=visual.pose().boneCount()) {
    const auto& transform = visual.transform();
    const float scale = Vec3(transform.at(0,0),transform.at(0,1),transform.at(0,2)).length();
    const Vec3 at = boneAt!=nullptr ? *boneAt : Vec3(worldMatrix.at(3,0),worldMatrix.at(3,1),worldMatrix.at(3,2));
    bone = visual.hitZoneShape().closestBone(visual.pose().transform(),visual.pose().boneCount(),scale,at);
    }
  return visual.stickArrow(std::move(arrow),bone,worldMatrix,visualName);
  }

void Npc::addCorpseArrowImpulse(const Bullet& bullet) {
  if(ragdoll && isDown())
    queueArrowPhysics(bullet);
  }

void Npc::queueArrowPhysics(const Bullet& bullet) {
  syncDeferredAnimation();
  if(bullet.isSpell() || !Settings::physicsFlags().arrowPhysics)
    return;
  const auto direction = bullet.direction(); // cm/ms, as used by the projectile integrator
  const float speed = direction.length();
  const auto point = bullet.impactPoint();
  if(!std::isfinite(speed) || speed<1.e-3f ||
     !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
    return;
  size_t bone = bullet.impactBone();
  if(bone>=visual.pose().boneCount()) {
    const auto& transform = visual.transform();
    const float scale = Vec3(transform.at(0,0),transform.at(0,1),transform.at(0,2)).length();
    bone = visual.hitZoneShape().closestBone(visual.pose().transform(),visual.pose().boneCount(),scale,point);
    }
  if(bone>=visual.pose().boneCount())
    return;
  // An 80 g projectile: cm/ms -> m/s gives momentum in N*s. Draw and weapon
  // strength already determine the actual projectile speed; damage dice do not.
  const float momentum = std::clamp(0.08f*speed*10.f,0.2f,12.f);
  const float strength = std::clamp(momentum/8.f,0.1f,1.f);
  const Vec3 impulse = direction*(momentum/speed);
  auto& rs = ensureRagdollState();
  rs.arrowImpacts.push_back({bone,point,impulse,strength,
                             bullet.origin()!=nullptr ? bullet.origin()->handlePtr() : std::weak_ptr<NpcRecord>()});
  rs.arrowPhysics.bone = bone;
  rs.arrowPhysics.point = point;
  rs.arrowPhysics.impulseNs = impulse;
  rs.arrowPhysics.strength = strength;
  ++rs.arrowPhysics.hits;
  owner.noteNpcRagdollPrepare(*this);
  }

void Npc::dispatchArrowPhysics(Ragdoll& body) {
  if(!ragdollState || ragdollState->arrowImpacts.empty())
    return;
  auto& rs = *ragdollState;
  for(const auto& hit:rs.arrowImpacts) {
    const auto culprit = hit.culprit.lock();
    if(body.queueHit(hit.bone,hit.point,hit.impulseNs,hit.strength,owner.rules().findNpc(culprit.get()),
                     hit.stiffness)) {
      auto& probe = hit.melee ? rs.meleeReaction : rs.arrowPhysics;
      ++probe.applied;
      if(&body==ragdoll.get())
        ++probe.corpseImpulses;
      }
    }
  rs.arrowImpacts.clear();
  }

void Npc::syncRagdoll() {
  if(!ragdoll)
    return;
  auto& rs = ensureRagdollState();
  const bool hasPose=[&] { FrameProfile::Scope timing(FrameProfile::Zone::NativeExport,FrameProfile::watchedActor(this));
    return ragdoll->getPose(rs.ragdollPose); }();
  if(!hasPose)
    return;
  rs.objectMatrix = ragdoll->rootTransform();
  setViewPosition({rs.objectMatrix.at(3,0),rs.objectMatrix.at(3,1),rs.objectMatrix.at(3,2)});
  checkRagdollQuestHazard();
  physic.setPosition(position());
  visual.pose().setRagdollPose(visual.visualSkeleton(),rs.ragdollPose,ragdoll->poseIndices());
  durtyTranform = TR_Pos|TR_Rot|TR_Scale;
  { FrameProfile::Scope timing(FrameProfile::Zone::ForcedSyncAnimation,FrameProfile::watchedActor(this)); updateAnimation(0,true); }
  }

bool Npc::tryStartHighFallRagdoll(const Vec3& fallSpeedCmMs, float heightCm) {
  const auto& flags = Settings::physicsFlags();
  if(!BodyImpact::highFallShouldEnter(flags.highFallRagdoll,flags.ragdoll,isHuman(),
                                      !isDead() && !isDown() && !isUnconscious(),
                                      physic.isEnabled(),!usesSimplifiedMovement(),
                                      heightCm,mvAlgo.falldownHeight()))
    return false;
  if(ragdoll || isMeleeKnockedDown() || highFallRagdoll || spellFrozen() || spellWhirling() || interactive()!=nullptr)
    return false;

  // Capture entry kinematics by value before any cleanup/createRagdoll zeroes mvAlgo.fallSpeed.
  const Vec3 entryPos   = position();
  const Vec3 entrySpeed = fallSpeedCmMs;
  const Vec3 velCmS     = entrySpeed * 1000.f;

  interruptItemUse("high_fall");
  setInteraction(nullptr,true);
  attachToPoint(nullptr);
  updateRagdollQuestAnchor();
  if(ragdollState) {
    auto& qr = ragdollState->questReturn;
    const auto hazards = qr.armed ? qr.hazards : uint8_t(0);
    qr.armed = !isPlayer() && flags.questGuard && qr.hasAnchor;
    qr.hazards = qr.armed ? hazards : 0;
    if(qr.armed)
      owner.noteNpcRagdollPrepare(*this);
    }
  living.reset();
  finishMeleeShadowSwing(true);

  if(!createRagdoll(&velCmS))
    return false;

  auto& hf        = ensureRagdollState().highFall;
  hf              = {};
  hf.entrySpeed   = entrySpeed;
  hf.entryY       = entryPos.y;
  hf.entryPelvisY = ragdoll->pelvisTransform().at(3,1);
  hf.savePosition = entryPos;
  hf.startTick    = owner.tickCount();
  highFallRagdoll = true;
  endMeleeStun("high_fall");
  if(meleeCombat)
    meleeCombat->paradeOrigin.reset();
  // Keep an ordinary live animation underneath so a save mid-fall loads cleanly.
  visual.pose().stopAllAnim();
  setAnim(Anim::Idle);

  Vec3 dir(entrySpeed.x,0.f,entrySpeed.z);
  if(dir.length()<0.05f) {
    const float yaw = rotationRad();
    dir = {std::cos(yaw),0.f,std::sin(yaw)};
    }
  startRagdollBrace(dir);

  if(Bench::isActive()) {
    const auto who = Bench::who(this);
    char buf[224];
    std::snprintf(buf,sizeof(buf),
                  "high_fall_start %.*s: entry_h_cm %.1f entry_y %.1f vy_cm_s %.1f",
                  int(who.size()),who.data(),double(heightCm),double(entryPos.y),double(velCmS.y));
    Bench::note(buf);
    }
  return true;
  }

bool Npc::tickHighFallRagdoll(uint64_t dt) {
  if(!highFallRagdoll)
    return false;
  if(isDead() || isUnconscious()) {
    highFallRagdoll = false;
    return false;
    }
  const auto now = owner.tickCount();
  lastEventTime = now;
  visual.processLayers(owner);
  auto& rs = ensureRagdollState();
  auto& hf = rs.highFall;
  const bool enabled = Settings::physicsFlags().highFallRagdoll && Settings::physicsFlags().ragdoll;

  if(ragdoll) {
    // Always drain impact speed while high-fall owns landing damage so body_impact_damage never double-fires.
    const float impactSpeed = ragdoll->takeImpactSpeed();
    const auto  pelvis      = ragdoll->pelvisTransform();
    const Vec3  pelvisPos(pelvis.at(3,0),pelvis.at(3,1),pelvis.at(3,2));
    const auto  water       = owner.physic()->waterRay(pelvisPos,120.f);
    const auto  floor       = owner.physic()->landRay(pelvisPos+Vec3(0,80,0),260.f);
    const float chest       = mvAlgo.waterDepthChest();
    const bool  deepWater   = water.hasCol && pelvisPos.y<=water.wdepth+20.f &&
                              (!floor.hasCol || floor.v.y+chest<=water.wdepth+0.01f);

    if(!hf.landed && deepWater && hasSwimAnimations()) {
      checkRagdollQuestHazard();
      if(needsRagdollQuestReturn()) {
        recoverRagdoll(true);
        } else {
        const float groundY = floor.hasCol ? floor.v.y : (water.wdepth-chest-50.f);
        const float swimY   = std::max(water.wdepth-chest,groundY);
        finishRagdollBrace("water");
        releaseRagdoll(false);
        highFallRagdoll   = false;
        rs.recovering = false;
        rs.bodyImpactSpellFlight = false;
        setViewPosition({pelvisPos.x,swimY,pelvisPos.z});
        physic.setPosition({pelvisPos.x,swimY,pelvisPos.z});
        visual.setObjMatrix(mkPositionMatrix(),false);
        mvAlgo.enterWaterSwim(water.wdepth);
        durtyTranform = TR_Pos|TR_Rot|TR_Scale;
        if(Bench::isActive()) {
          const auto who = Bench::who(this);
          char buf[192];
          std::snprintf(buf,sizeof(buf),"high_fall_water %.*s: water_y %.1f swim_y %.1f",
                        int(who.size()),who.data(),double(water.wdepth),double(swimY));
          Bench::note(buf);
          }
        return false;
        }
      }

    if(!hf.landed && ragdoll) {
      checkRagdollQuestHazard();
      if(needsRagdollQuestReturn()) {
        rs.bodyImpactSpellFlight = false;
        hf.landed   = true;
        hf.landTick = now;
        recoverRagdoll(true);
        } else {
        RagdollBrace::Report rep;
        const bool hasRep     = ragdoll->braceReport(rep);
        const bool braceTouch = hasRep && (rep.torsoMs>=0.f || rep.handMs[0]>=0.f || rep.handMs[1]>=0.f ||
                                           rep.armMs[0]>=0.f || rep.armMs[1]>=0.f);
        bool nearGroundArrested = false;
        if(now>=hf.startTick+120 && floor.hasCol && (pelvisPos.y-floor.v.y)<120.f) {
          const auto st = ragdoll->state();
          if(!st.parts.empty() && st.parts[0].linearVelocityMeters.y>-2.5f)
            nearGroundArrested = true;
          }
        if(impactSpeed>0.f || braceTouch || nearGroundArrested || ragdoll->settled() || ragdoll->isSleeping() ||
           now>=hf.startTick+5000) {
          hf.landed   = true;
          hf.landTick = now;
          const float landY = floor.hasCol
              ? floor.v.y
              : (hf.entryY - std::max(0.f,hf.entryPelvisY-pelvisPos.y-75.f));
          const float vanillaSpeed = BodyImpact::highFallVanillaSpeed(
              hf.entrySpeed.x,hf.entrySpeed.y,hf.entrySpeed.z,
              hf.entryY,landY,DynamicWorld::gravity);
          const auto    dmg      = owner.rules().damageFall(*this,vanillaSpeed);
          const int32_t hpBefore = attribute(ATR_HITPOINTS);
          if(rs.bodyImpactSpellFlight) {
            rs.bodyImpactSpellFlight = false;
            if(auto* culprit = bodyImpactCulprit(); culprit!=nullptr && dmg.hasHit && dmg.value>=hpBefore) {
              lastHit      = culprit;
              currentOther = culprit;
              }
            }
          if(dmg.hasHit && hpBefore>dmg.value) {
            emitSoundSVM("SVM_%d_AARGH");
            clearState(true);
            }
          if(dmg.hasHit)
            changeAttribute(ATR_HITPOINTS,-dmg.value,false);
          if(Bench::isActive()) {
            const auto who = Bench::who(this);
            char buf[256];
            std::snprintf(buf,sizeof(buf),
                          "high_fall_land %.*s: entry_y %.1f land_y %.1f speed_cm_s %.1f dmg %d hp %d->%d dead %d head_m_s %.2f",
                          int(who.size()),who.data(),double(hf.entryY),double(landY),
                          double(vanillaSpeed*1000.f),dmg.hasHit ? dmg.value : 0,
                          hpBefore,attribute(ATR_HITPOINTS),int(isDead()),
                          double(hasRep ? rep.headImpact : -1.f));
            Bench::note(buf);
            }
          if(isDead() || isUnconscious()) {
            highFallRagdoll = false;
            return false;
            }
          }
        }
      }

    if(ragdoll && hf.landed && (now>=hf.landTick+550 || !enabled)) {
      if(!recoverRagdoll()) {
        bool rested = false;
        if(enabled) {
          const auto state = ragdoll->state();
          const bool slow = std::all_of(state.parts.begin(),state.parts.end(),[](const auto& part) {
            return part.linearVelocityMeters.quadLength()<=.04f && part.angularVelocity.quadLength()<=.25f;
            });
          if(!slow)
            hf.slowSince = 0;
          else if(hf.slowSince==0)
            hf.slowSince = now;
          rested = hf.slowSince!=0 && now-hf.slowSince>=300;
          }
        if(rested || now>=hf.landTick+2500 || !enabled)
          hf.getupForced = recoverRagdoll(true) && enabled && !rested;
        }
      }
    }

  if(!ragdoll) {
    if(hf.riseTick==0 && setAnim(Anim::Idle))
      hf.riseTick = now;
    if(hf.riseTick!=0 && !visual.pose().hasAnim())
      setAnim(Anim::Idle);
    const bool getupTimedOut = hf.riseTick!=0 && now-hf.riseTick>=6000 && !visual.pose().isStanding();
    if(visual.pose().isStanding() || !enabled || getupTimedOut) {
      if(!visual.pose().isStanding()) {
        visual.pose().stopAllAnim();
        setAnim(Anim::Idle);
        }
      highFallRagdoll = false;
      rs.recovering   = false;
      return false;
      }
    mvAlgo.tick(dt,MoveAlgo::WaitMove);
    }
  return true;
  }
