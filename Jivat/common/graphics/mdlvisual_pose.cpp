#include "mdlvisual.h"
#include "mdlvisual_internal.h"

#include "game/reachsignal.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/protomesh.h"
#include "physics/dynamicworld.h"
#include "physics/ragdoll.h"
#include "settings.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "frameprofile.h"
#include "graphics/mesh/ikmath.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;
using namespace MdlVisualInternal;

namespace {

bool blendPhysicalBone(const Matrix4x4& animated, const Matrix4x4& physical, float weight, Matrix4x4& out) {
  if(weight>=1.f) {
    out=physical;
    return true;
    }
  double inverse[3][3];
  if(!inverseBasis(animated,inverse))
    return false;
  auto delta=Matrix4x4::mkIdentity();
  for(int c=0; c<3; ++c)
    for(int r=0; r<3; ++r) {
      double value=0;
      for(int k=0; k<3; ++k)
        value+=double(physical.at(k,r))*inverse[k][c];
      delta.set(c,r,float(value));
      }
  const auto rotation=IkMath::toMat3(IkMath::slerp({},IkMath::toQuat(IkMath::rotationOf(delta)),weight));
  out=animated;
  for(int c=0; c<3; ++c)
    for(int r=0; r<3; ++r) {
      float value=0;
      for(int k=0; k<3; ++k)
        value+=rotation.m[r][k]*animated.at(c,k);
      out.set(c,r,value);
      }
  for(int r=0; r<3; ++r)
    out.set(3,r,float(double(animated.at(3,r))+(double(physical.at(3,r))-animated.at(3,r))*weight));
  return true;
  }

bool followPhysicalParent(const Matrix4x4& animatedParent, const Matrix4x4& renderedParent,
                          const Matrix4x4& animated, Matrix4x4& out) {
  double inverse[3][3];
  if(!inverseBasis(animatedParent,inverse))
    return false;
  auto local=Matrix4x4::mkIdentity();
  for(int c=0; c<4; ++c)
    for(int r=0; r<3; ++r) {
      double value=0;
      for(int k=0; k<3; ++k) {
        const double v=c<3 ? double(animated.at(c,k)) : double(animated.at(3,k))-animatedParent.at(3,k);
        value+=inverse[r][k]*v;
        }
      local.set(c,r,float(value));
      }
  out=renderedParent*local;
  return true;
  }

} // namespace

XsomaPose* MdlVisual::xsomaPose() {
  return (bodyRig!=nullptr && groomRig) ? groomRig->xsomaPose.get() : nullptr;
  }

const XsomaPose* MdlVisual::xsomaPose() const {
  return (bodyRig!=nullptr && groomRig) ? groomRig->xsomaPose.get() : nullptr;
  }

XsomaPose* MdlVisual::ensureXsomaPose() {
  if(bodyRig==nullptr || bodyRig->bones()==0)
    return nullptr;
  auto& gr = ensureGroomRig();
  if(!gr.xsomaPose) {
    gr.xsomaPose = std::make_unique<XsomaPose>();
    gr.xsomaPose->bind(bodyRig, skeleton);
    } else if(!gr.xsomaPose->isBound() || gr.xsomaPose->sourceSkeleton()!=skeleton) {
    gr.xsomaPose->bind(bodyRig, skeleton);
    }
  return gr.xsomaPose->isBound() ? gr.xsomaPose.get() : nullptr;
  }

const Matrix4x4* MdlVisual::livingPose(size_t& count) {
  if(auto* xp = xsomaPose(); xp!=nullptr && xp->isActive()) {
    xp->flushSkeleton();
    skInst->applyShadowTransforms(xp->shadowTransform(),xp->shadowBoneCount());
    count = xp->shadowBoneCount();
    return xp->shadowTransform();
    }
  if(isHybridOverlayActive()) {
    syncXsomaShadowPose();
    const auto* xp = xsomaPose();
    count = xp->shadowBoneCount();
    return xp->shadowTransform();
    }
  count = skInst->boneCount();
  return skInst->transform();
  }

bool MdlVisual::setPhysicalPose(const std::vector<Matrix4x4>& physical,
                                const std::vector<size_t>& bones, float weight) {
  auto* xp = xsomaPose();
  const bool xpActive     = (xp!=nullptr && xp->isActive());
  const bool hybridActive = !xpActive && isHybridOverlayActive();
  const size_t count = (xpActive || hybridActive) ? xp->shadowBoneCount() : skInst->boneCount();
  if(skeleton==nullptr || skeleton->nodes.size()!=count || physical.size()!=count || bones.empty() ||
     !std::isfinite(weight) || weight<=0.f)
    return clearPhysicalPose();
  for(const auto i:bones)
    if(i>=count || !validRenderFrame(physical[i]))
      return clearPhysicalPose();

  if(xpActive)
    xp->flushSkeleton();
  else if(hybridActive)
    syncXsomaShadowPose();
  const auto* animated = (xpActive || hybridActive) ? xp->shadowTransform() : skInst->transform();
  auto& a = ensureAux();
  a.renderedPose.assign(animated,animated+count);
  a.renderedMask.assign(count,0);
  constexpr uint8_t Selected=1, Finished=2, Affected=4, Visiting=8;
  for(const auto i:bones)
    a.renderedMask[i]=Selected;
  weight=std::min(weight,1.f);
  auto bone=[&](auto&& self, size_t i) -> bool {
    if(a.renderedMask[i]&Finished)
      return true;
    if(a.renderedMask[i]&Visiting)
      return false;
    a.renderedMask[i]|=Visiting;
    const size_t parent=skeleton->nodes[i].parent;
    if(parent<count && !self(self,parent))
      return false;
    if(a.renderedMask[i]&Selected) {
      if(!blendPhysicalBone(animated[i],physical[i],weight,a.renderedPose[i]))
        return false;
      a.renderedMask[i]|=Affected;
      }
    else if(parent<count && (a.renderedMask[parent]&Affected)) {
      if(!followPhysicalParent(animated[parent],a.renderedPose[parent],animated[i],a.renderedPose[i]))
        return false;
      a.renderedMask[i]|=Affected;
      }
    a.renderedMask[i]=uint8_t((a.renderedMask[i]|Finished)&~Visiting);
    return true;
    };
  for(size_t i=0; i<count; ++i)
    if(!bone(bone,i))
      return clearPhysicalPose();
  if(xpActive || hybridActive)
    xp->applyPhysicalDelta(a.renderedPose.data(),a.renderedPose.size());
  pushBodyPose();
  return true;
  }

bool MdlVisual::clearPhysicalPose() {
  if(auto* xp = xsomaPose())
    xp->clearPhysicalDelta();
  if(!aux || aux->renderedPose.empty())
    return false;
  aux->renderedPose.clear();
  aux->renderedMask.clear();
  pruneAuxIfUnused();
  pushBodyPose();
  return true;
  }

const Matrix4x4& MdlVisual::renderedBone(size_t bone) const {
  if(aux && bone<aux->renderedPose.size())
    return aux->renderedPose[bone];
  if(const auto* xp = xsomaPose(); xp!=nullptr && (xp->isActive() || isHybridOverlayActive()) && bone<xp->shadowBoneCount())
    return xp->shadowBone(bone);
  return skInst->bone(bone);
  }

void MdlVisual::pushBodyPose() {
  if(deferBodyPose) {
    bodyPoseDirty = true;
    return;
    }
  const Matrix4x4* source = (!aux || aux->renderedPose.empty()) ? skInst->transform() : aux->renderedPose.data();
  if(bodyRig==nullptr) {
    if(!skeleton && view.protoMesh() && !view.protoMesh()->skined.empty()) return;
    view.setPose(pos,source);
    return;
    }
  auto& gr = ensureGroomRig();
  if(gr.rigPalette.size()!=bodyRig->bones())
    gr.rigPalette.resize(bodyRig->bones());
  auto submitRigPalette = [&] {
    const Matrix4x4* animBones = gr.rigPalette.data();
    if(RenderRig::dqsEnabled()) {
      thread_local std::vector<Matrix4x4> dqsScratch;
      const size_t n = gr.rigPalette.size();
      if(dqsScratch.size()<n)
        dqsScratch.resize(n);
      bodyRig->encodeDqsPalette(gr.rigPalette.data(),n,dqsScratch.data());
      animBones = dqsScratch.data();
      }
    view.setPose(pos,gr.rigPalette.data(),animBones);
    };
  if(gr.xsomaPose && gr.xsomaPose->isActive()) {
    gr.xsomaPose->flushSkeleton();
    skInst->applyShadowTransforms(gr.xsomaPose->shadowTransform(),gr.xsomaPose->shadowBoneCount());
    const auto rigHands = gr.xsomaPose->reachHands(rigHold,rigWorld);
    if(gr.xsomaPose->fillRenderPalette(gr.rigPalette.data(),gr.rigPalette.size(),rigHands)) {
      gr.rigGait = gr.rigGaitNow = RenderRig::Gait();
      gr.rigPaletteValid = true;
      submitRigPalette();
      return;
      }
    }
  if(gr.hybridOverlayActive && gr.xsomaPose && !gr.xsomaPose->isActive() && gr.xsomaPose->isBound()) {
    const auto& rc = skInst->reachIk();
    const RenderRig::Hands rigHands{
      rigHold,
      {std::max(rigWorld, rc.weight(0)), std::max(rigWorld, rc.weight(1))},
      rc.openHandWeight(0),
      rc.openHandWeight(1)
      };
    if(gr.xsomaPose->hasPhysicalDelta()) {
      if(gr.xsomaPose->fillRenderPalette(gr.rigPalette.data(),gr.rigPalette.size(),rigHands)) {
        gr.rigPaletteValid = true;
        submitRigPalette();
        return;
        }
      }
    if(gr.hybridLegacyBaseTr.empty() && skInst->boneCount()>0 && skInst->transform()!=nullptr) {
      gr.hybridLegacyBaseTr.assign(skInst->transform(),skInst->transform()+skInst->boneCount());
      gr.hybridLegacyBasePos = pos;
      }
    const Matrix4x4* baseSrc = !gr.hybridLegacyBaseTr.empty() ? gr.hybridLegacyBaseTr.data() : source;
    const size_t baseCount   = !gr.hybridLegacyBaseTr.empty() ? gr.hybridLegacyBaseTr.size() : skInst->boneCount();
    const Matrix4x4& basePos = !gr.hybridLegacyBaseTr.empty() ? gr.hybridLegacyBasePos : pos;
    RenderRig::Gait gait = gr.rigGait;
    const bool solved = bodyRig->solve(baseSrc,baseCount,gr.rigPalette.data(),rigHands,&gait,rigStep);
    if(solved) {
      gr.rigGaitNow = gait;
      if(gr.xsomaPose->isReturning())
        gr.xsomaPose->blendReturnPalette(basePos,gr.rigPalette.data(),gr.rigPalette.size(),gr.xsomaTickCount);
      gr.xsomaPose->importWorldPalette(basePos,gr.rigPalette.data(),gr.rigPalette.size(),gr.xsomaTickCount);
      gr.xsomaPose->syncShadowBasePose();
      skInst->applyShadowTransforms(gr.xsomaPose->shadowTransform(),gr.xsomaPose->shadowBoneCount());
      gr.xsomaPose->fillRenderPalette(gr.rigPalette.data(),gr.rigPalette.size(),rigHands);
      gr.rigPaletteValid = true;
      submitRigPalette();
      return;
      }
    }
  // the legs' memory: every push of a frame is one step from what the last frame left (rigGait), so pushing twice
  // in a frame - the place first, the pose after - does not step twice
  RenderRig::Gait gait = gr.rigGait;
  const auto& rc = skInst->reachIk();
  const RenderRig::Hands rigHands{
    rigHold,
    {std::max(rigWorld, rc.weight(0)), std::max(rigWorld, rc.weight(1))},
    rc.openHandWeight(0),
    rc.openHandWeight(1)
    };
  const bool solved = bodyRig->solve(source,skInst->boneCount(),gr.rigPalette.data(),rigHands,&gait,rigStep);
  if(solved)
    gr.rigGaitNow = gait;
  if(!solved) {
    // the Gothic pose is not there yet: the rig's bind pose where the body stands
    const auto& bind = bodyRig->skeleton().tr;
    for(size_t i=0; i<gr.rigPalette.size() && i<bind.size(); ++i)
      gr.rigPalette[i] = pos*bind[i];
    }
  if(gr.xsomaPose && gr.xsomaPose->isReturning())
    gr.xsomaPose->blendReturnPalette(pos,gr.rigPalette.data(),gr.rigPalette.size(),gr.xsomaTickCount);
  gr.rigPaletteValid = true;
  submitRigPalette();
  }

// The legs of one nobody sees up close, or that does not stand by itself, need no state yet
static bool mayStartFootIk(const Npc& npc, const World& world, const Matrix4x4& pos, bool alignedToGround) {
  if(FootIk::isProbing() || FootIk::isDebugLogging())
    return true;
  return FootIk::isEnabled() && !alignedToGround &&
         !npc.isDead() && !npc.isUnconscious() && npc.interactive()==nullptr &&
         world.isInPfxRange(Vec3(pos.at(3,0),pos.at(3,1),pos.at(3,2)));
  }

bool MdlVisual::updateFootIk(Npc& npc, World& world, uint64_t dt, bool alignedToGround) {
  if(auto* xp = xsomaPose(); xp!=nullptr && xp->isActive()) {
    if(!xp->isFootIkValid()) {
      if(npc.isPlayer())
        xp->probeFootIk(FootIk::playerProbe,FootIk::Input());
      return false;
      }
    if(!xp->hasGroundIkAllocated() && !mayStartFootIk(npc,world,pos,alignedToGround))
      return false;
    xp->prepareFootIkCapture();
    auto in = mkFootIkInput(xp->ensureFootIk(),npc,world,pos,alignedToGround,dt,nullptr);
    const bool changed = xp->updateFootIk(in,true);
    if(FootIk::isProbing() || FootIk::isDebugLogging())
      xp->flushSkeleton();
    xp->debugLogFootIk(npc.displayName(),in,npc.isPlayer());
    if(npc.isPlayer())
      xp->probeFootIk(FootIk::playerProbe,in);
    if(changed)
      pushBodyPose();
    return changed;
    }
  Pose& pose = *skInst;
  if(!pose.isFootIkValid()) {
    if(npc.isPlayer())
      pose.probeFootIk(FootIk::playerProbe,FootIk::Input());
    return false;
    }
  if(!pose.hasGroundIkAllocated() && !mayStartFootIk(npc,world,pos,alignedToGround))
    return false;

  pose.prepareFootIkCapture();
  auto       in      = mkFootIkInput(pose.ensureFootIk(),npc,world,pos,alignedToGround,dt,
                                     pose.hasArcheryIkAllocated() ? &pose.aimWalk() : nullptr);
  // crouched stepping with the bow drawn: the steps are low already (sneaking), as low as crouched standing
  in.crouch = std::max(0.f, in.crouch - pose.aimWalk().lowered());
  const bool changed = pose.updateFootIk(in);
  if(FootIk::isProbing() || FootIk::isDebugLogging())
    pose.flushSkeleton();
  pose.debugLogFootIk(npc.displayName(),in,npc.isPlayer());
  if(npc.isPlayer())
    pose.probeFootIk(FootIk::playerProbe,in);
  if(changed)
    pushBodyPose();
  return changed;
  }

bool MdlVisual::hasGaze() const {
  return Gaze::isEnabled() && gazeValid;
  }

bool MdlVisual::updateGaze(Npc& npc, uint64_t dt) {
  auto* xp = xsomaPose();
  const bool xpActive = (xp!=nullptr && xp->isActive());
  Pose& pose = *skInst;
  const bool gazeValidNow = xpActive ? xp->isGazeValid() : pose.isGazeValid();
  const bool quad = xpActive ? xp->isFootIkQuadruped() : pose.isFootIkQuadruped();
  if(!gazeValidNow) {
    if(faceState)
      faceState->lookSource = Gaze::Source::None;
    if(&npc==Gaze::probeNpc)
      Gaze::subjectProbe = Gaze::Probe();
    return false;
    }

  Gaze::Input in;
  in.dt      = dt;
  if(talkState) {
    in.talk   = {talkState->gestures.head().pitch, talkState->gestures.head().yaw, talkState->gestures.head().roll};
    // its hands gesture as it speaks: the head is not the gesture's (updateGestures)
    in.steady = Gaze::holdsGestureHead() && npc.world().tickCount()<talkState->gestureHead;
    }
  // a blow throws the head around and lying down / getting up (BS_LIE) flips the torso horizontally:
  // never apply upright gaze yaw on top of a lying body or during a stumble.
  const auto bodyState = npc.bodyStateMasked() & BS_MAX;
  if(npc.isDown() || bodyState==BS_LIE) {
    if(xpActive)
      xp->clearGaze(); else
      pose.clearGaze();
    }
  else if(bodyState!=BS_STUMBLE)
    in.source = npc.gazeTarget(in.target);
  // the eyes of an own head look there too (updateEyes)
  if(faceState) {
    faceState->lookSource = Gaze::isEnabled() ? in.source : Gaze::Source::None;
    faceState->lookAt     = in.target;
    }
  const bool gazeIdle = xpActive ? xp->gazeIk().isIdle() : pose.gazeIk().isIdle();
  if(!npc.isPlayer() && &npc!=Gaze::probeNpc && in.source==Gaze::Source::None &&
     !in.steady && in.talk.x==0.f && in.talk.y==0.f && in.talk.z==0.f && gazeIdle)
    return false;
  const float a = npc.rotationRad();
  in.forward = {std::cos(a), 0, std::sin(a)};
  // thinking of an answer: the eyes go aside and up from the one it talks to (TalkGestures); with eyes of its
  // own the head goes only a part of the way
  const bool eyesActive = faceState && faceState->eyes.isActive();
  if(talkState) {
    if(const auto& as = talkState->gestures.eyesAside(); as.weight>0.f && in.source==Gaze::Source::Talk) {
      if(xpActive)
        xp->flushSkeleton(); else
        pose.flushSkeleton();
      const float k = as.weight*(eyesActive ? EyeAsideHead : 1.f);
      in.target = asidePoint(npc.mapHeadBone(),in.target,as.yaw*k,as.pitch*k);
      }
    }
  // an own head with eyes turns so that its face points at the target from its eyes, not from the bone 11 cm below
  // them (a point above the eyes would raise the head past it); the heads of the original aim from the bone
  in.eyes = eyesActive && eyesInHead(in.eyesAt);
  if(in.source!=Gaze::Source::None) {
    in.active   = true;
    // the hero's body is the player's; one walking or busy at a bench, a book turns the head only;
    // a four-legged spine does not turn like a man's
    const auto bs = npc.bodyStateMasked() & BS_MAX;
    // aiming by hand the trunk is the aim's: a turn of it would throw the arrow off
    in.headOnly = in.source==Gaze::Source::Input || npc.isPlayer() || npc.hasManualAim() || npc.interactive()!=nullptr || quad ||
                  bs==(BS_WALK & BS_MAX) || bs==BS_RUN || bs==BS_SPRINT || bs==(BS_SNEAK & BS_MAX);
    }
  const bool changed = xpActive ? xp->updateGaze(in) : pose.updateGaze(in);
  if(!xpActive && !pose.hasReactionIkAllocated() && (npc.isPlayer() || &npc==Gaze::probeNpc))
    pose.flushSkeleton();
  if(npc.isPlayer()) {
    if(xpActive)
      xp->probeGaze(Gaze::playerProbe,in.forward); else
      pose.probeGaze(Gaze::playerProbe,in.forward);
    }
  if(&npc==Gaze::probeNpc) {
    if(xpActive)
      xp->probeGaze(Gaze::subjectProbe,in.forward); else
      pose.probeGaze(Gaze::subjectProbe,in.forward);
    }
  if(changed)
    pushBodyPose();
  return changed;
  }

bool MdlVisual::updateLean(Npc& npc, uint64_t dt) {
  if(groomRig)
    groomRig->hasCachedLeanInput = false;
  auto* xp = xsomaPose();
  const bool xpActive = (xp!=nullptr && xp->isActive());
  Pose& pose = *skInst;
  const bool leanValid = xpActive ? xp->isLeanValid() : pose.isLeanValid();
  const bool quad = xpActive ? xp->isFootIkQuadruped() : pose.isFootIkQuadruped();
  if(!leanValid) {
    if(npc.isPlayer())
      Lean::playerProbe = Lean::Probe();
    if(&npc==Lean::probeNpc)
      Lean::subjectProbe = Lean::Probe();
    return false;
    }

  // on the ground, going somewhere; four legs turn and climb their own way (FootIk)
  const auto  bs = npc.bodyStateMasked() & BS_MAX;
  Lean::Input in;
  in.dt       = dt;
  const bool ground = !npc.isDown() && !npc.isInAir() && !npc.isSwim() && !npc.isDive() && !npc.isSlide() &&
                      npc.interactive()==nullptr && !quad;
  in.active   = (bs==(BS_WALK & BS_MAX) || bs==BS_RUN || bs==BS_SPRINT || bs==(BS_SNEAK & BS_MAX)) && ground;
  in.grounded = in.active || (bs==(BS_STAND & BS_MAX) && ground);
  const bool canCacheForXsoma =
    !xpActive &&
    (xp!=nullptr
       ? (xp->isBound() && xp->isLeanValid() && (in.active || xp->leanIk().isActive()))
       : (in.active && bodyRig!=nullptr && Lean::isValidFor(xsomaSkeleton())));
  if(canCacheForXsoma) {
    auto& gr = ensureGroomRig();
    const float a = npc.rotationRad();
    in.position = npc.position();
    in.forward  = {std::cos(a), 0, std::sin(a)};
    gr.cachedLeanInput    = in;
    gr.hasCachedLeanInput = true;
    }
  const auto& lean = xpActive ? xp->leanIk() : pose.leanIk();
  if(!in.active && !in.grounded && !lean.isActive() && !npc.isPlayer() && &npc!=Lean::probeNpc)
    return false;
  const float a  = npc.rotationRad();
  in.position = npc.position();
  if(!in.active && in.grounded && Lean::isEnabled() && dt>0 &&
     hasLastLeanYaw && lastLeanYaw==a && lean.isSettledAt(in.position) &&
     !npc.isPlayer() && &npc!=Lean::probeNpc)
    return false;
  lastLeanYaw = a;
  hasLastLeanYaw = true;
  in.forward  = {std::cos(a), 0, std::sin(a)};
  const bool changed = xpActive ? xp->updateLean(in) : pose.updateLean(in);
  if(npc.isPlayer()) {
    if(xpActive)
      xp->probeLean(Lean::playerProbe); else
      pose.probeLean(Lean::playerProbe);
    }
  if(&npc==Lean::probeNpc) {
    if(xpActive)
      xp->probeLean(Lean::subjectProbe); else
      pose.probeLean(Lean::subjectProbe);
    }
  if(changed)
    pushBodyPose();
  return changed;
  }

bool MdlVisual::updateAim(Npc& npc, uint64_t dt) {
  Pose& pose = *skInst;
  // drawing the bow at the target (a crossbow, a spell): where the shot leaves to, as World shoots it.
  // From where the bow is held in the stance, not from the hand: the turn moves the hand, the aim would
  // chase itself (straight down most of all)
  const auto  ws = npc.weaponState();
  const Npc*  t  = npc.target();
  // aimed by hand (game/archery): at the crosshair, else at the target
  const bool  manual = npc.hasManualAim();
  const bool  mayAim = (manual || ((t!=nullptr && t!=&npc) &&
                                   (ws==WeaponState::Bow || ws==WeaponState::CBow || ws==WeaponState::Mage))) && !npc.isDown();
  if(!mayAim && !npc.isPlayer() && &npc!=Aim::probeNpc &&
     !pose.aimWalk().isActive() && !pose.aimIk().isActive() && !pose.bowDrawIk().isActive() &&
     pose.quiverHandIk().weight()<=0.f && (!quiverState || quiverState->hand<=0.f) && !stringByHand &&
     npc.archerStage()==Archer::Lowered)
    return false;
  if(!pose.isAimValid()) {
    if(npc.isPlayer())
      Aim::playerProbe = Aim::Probe();
    if(&npc==Aim::probeNpc)
      Aim::subjectProbe = Aim::Probe();
    return false;
    }
  const float a  = npc.rotationRad();
  const auto  bs = npc.bodyStateMasked() & BS_MAX;
  Aim::Input in;
  in.dt      = dt;
  in.forward = {std::cos(a), 0, std::sin(a)};
  if((manual || (t!=nullptr && t!=&npc)) && !npc.isDown()) {
    // only while aiming: the target may not be valid yet (a save loading)
    auto aimAt = [&]() { return manual ? npc.manualAimPoint() : t->collosionCenter(); };
    float shoulder = 145; // human, bind pose
    if(skeleton!=nullptr) {
      const size_t sh = skeleton->findNode("BIP01 R UPPERARM");
      if(sh<skeleton->tr.size())
        shoulder = skeleton->tr[sh].at(3,1);
      }
    const Tempest::Vec3 from = npc.position() + Tempest::Vec3(0,shoulder,0) + in.forward*35.f;
    // a shot is a frame of BS_HIT, the reload goes on aiming
    if((ws==WeaponState::Bow || ws==WeaponState::CBow) && (bs==BS_AIMNEAR || bs==BS_AIMFAR || bs==(BS_HIT & BS_MAX))) {
      in.active = true;
      in.arrow  = true;
      if(manual) {
        pose.flushSkeleton();
        // by hand: the arrow straight at the crosshair (the archer holds over by himself), from where
        // the arrow is (not too close: the turn moves it)
        in.dir    = npc.aimDirection(aimAt());
        in.referenceDir = aimAt()-from;
        in.sway   = npc.manualAimSway();
        in.tremor = npc.manualAimTremor();
        in.shake  = Tempest::Vec2(npc.manualAimShake().x,npc.manualAimShake().y);
        in.manual = true;
        in.follow = (1.f - CrouchSlow*npc.aimCrouch())*(1.f + CantQuick*(ws==WeaponState::Bow ? npc.aimCant() : 0.f));
        in.reload = pose.animProgress(ws==WeaponState::CBow ? Archery::CBowReload : Archery::BowReload,npc.world().tickCount())>=0.f;
        in.holdOrigin = npc.archerStage()==Archer::Reloading;
        // the shot leaves along the arrow (the bolt) as it lies: in the crossbow it is in the left hand
        in.slot   = aux ? aux->ammunition.boneId : size_t(-1);
        } else {
        in.dir  = World::bulletVelocity(from,aimAt());
        }
      }
    else if(ws==WeaponState::Mage && bs==BS_CASTING) {
      in.active = true;
      in.dir    = aimAt() - from;
      }
    if(in.active && manual && npc.aimPeek()!=0.f) {
      // round a corner: lean out sideways as far as there is room beside the head
      const float           peek  = npc.aimPeek();
      const Tempest::Vec3   right = Tempest::Vec3::normalize(Tempest::Vec3::crossProduct(Tempest::Vec3(0,1,0),in.forward));
      // from where the head is upright (not leaned: the room does not chase itself)
      const Tempest::Vec3   head  = npc.position() + Tempest::Vec3(0,shoulder+HeadOverShoulder,0);
      const Tempest::Vec3   dir   = right*(peek>0.f ? 1.f : -1.f);
      const float           reach = Aim::SideReach + PeekClear;
      auto                  r     = npc.world().physic()->ray(head,head+dir*reach);
      const float           room  = r.hasCol ? std::clamp(((r.v-head).length()-PeekClear)/Aim::SideReach,0.f,1.f) : 1.f;
      in.side = peek*room*Aim::SideMax*float(M_PI)/180.f;
      }
    if(in.active) {
      if(npc.isPlayer() && manual) {
        in.leanDirection = npc.aimLeanDirection(aimAt());
        in.lean = npc.aimLean(aimAt(),true).angle;
        if(Aim::playerLeanOverride>=0.f)
          in.lean = Aim::playerLeanOverride;
        } else {
        // Classic aiming and NPCs keep their original angular rule and room check.
        static constexpr float reach = 58.f, drop = 28.f;
        const Tempest::Vec3 d = in.dir;
        const float down = -std::atan2(d.y,std::sqrt(d.x*d.x+d.z*d.z));
        in.lean = Aim::leanForNpc(down);
        if(in.lean>0.f) {
          pose.flushSkeleton();
          const float k = in.lean/(Aim::NpcLeanMax*float(M_PI)/180.f);
          const auto dir = Tempest::Vec3::normalize(Tempest::Vec3::normalize(Tempest::Vec3(d.x,0,d.z)) + in.forward*0.25f);
          const auto head = mapHeadBone();
          const auto to = head + dir*(reach*k) - Tempest::Vec3(0,drop*k,0);
          if(npc.world().physic()->ray(head,to).hasCol)
            in.lean = 0;
          }
        }
      }
    }
  // steps with the bow drawn: the legs walk under the aim (graphics/mesh/aimwalk), sneaking with the bow
  // (the crossbow), slowly
  AimWalk::Input wk;
  wk.dt   = dt;
  wk.active = manual && in.active;
  const float requestedWalk = manual && in.active ? npc.aimWalk() : 0.f;
  Tempest::Vec3 walkDirection(0,0,requestedWalk);
  if(requestedWalk==0.f && pose.aimWalk().isActive())
    walkDirection = pose.aimWalk().move(dt);
  const bool edgeBlocked = manual && in.active && npc.isEdgeMoveBlocked(walkDirection);
  wk.blocked = edgeBlocked || npc.isAimWalkStopped();
  wk.walk = edgeBlocked ? 0.f : requestedWalk;
  // Keep the gait while the stopped legs ease back into the stance, without further root motion.
  if(wk.walk!=0.f || pose.aimWalk().isActive()) {
    const bool cbow = ws==WeaponState::CBow;
    wk.legs = solver.solveFrm(cbow ? "S_CBOWSNEAKL" : "S_BOWSNEAKL");
    if(wk.legs==nullptr)
      wk.legs = solver.solveFrm(cbow ? "S_CBOWWALKL" : "S_BOWWALKL");
    }
  bool changed = pose.updateAimWalk(wk);
  if(npc.isPlayer())
    pose.probeAimWalk(AimWalk::playerProbe);
  changed |= pose.updateAim(in);
  if(npc.isPlayer())
    pose.probeAim(Aim::playerProbe);
  if(&npc==Aim::probeNpc)
    pose.probeAim(Aim::subjectProbe);

  // a bow drawn by hand: the hand goes to the string as far as it is not drawn, the string with it (a
  // crossbow is not drawn). The bow of G2 is drawn by its morph: S_READY holds it as the animation does,
  // StringDrawn straight back as the bow is held by hand (graphics/mesh/bowdraw)
  const Archer*  ar = npc.archerPtr();
  const auto     arStage = ar!=nullptr ? ar->stage() : Archer::Lowered;
  BowDraw::Input bd;
  bd.dt     = dt;
  bd.active = manual && in.active && ws==WeaponState::Bow;
  bd.ready  = arStage==Archer::Nocked || arStage==Archer::Drawing || arStage==Archer::Held;
  bd.span   = bowSpan();
  // straining, the drawing hand loses ground along the arrow and wins it back (seen only: the arrow leaves
  // drawn as far as Archer says)
  const float arDraw = ar!=nullptr ? ar->draw() : 0.f;
  bd.draw   = std::max(0.f,arDraw - (arStage==Archer::Drawing || arStage==Archer::Held ?
                                     npc.manualAimShake().z/std::max(bd.span,1.f) : 0.f));
  bd.arrow  = aux && !aux->ammunition.isEmpty() && aux->ammunition.bone=="ZS_RIGHTHAND";
  bd.cant   = npc.aimCant();
  bd.kick   = ar!=nullptr ? ar->releaseKick() : 0.f;
  bd.settle = ar!=nullptr ? ar->releaseSettle() : 0.f;
  if(auto p = bow.view ? bow.view->protoMesh() : nullptr) {
    bool high = false, straight = false;
    for(auto& m:p->morph) {
      if(m.name==BowHeld) {
        high          = true;
        bd.stringHigh = m.peakMove;
        }
      if(m.name==BowDraw::StringDrawn) {
        straight      = true;
        bd.stringRest = m.peakAt;
        bd.stringPull = m.peakMove;
        }
      }
    // along the limbs: the longest way of the bow
    const Tempest::Vec3 ext = p->bboxMesh[1]-p->bboxMesh[0];
    bd.bowAxis   = ext.x>=ext.y && ext.x>=ext.z ? Tempest::Vec3(1,0,0) : (ext.y>=ext.z ? Tempest::Vec3(0,1,0) : Tempest::Vec3(0,0,1));
    bd.hasString = high && straight;
    }
  if(quiverState && quiverState->quiv.isShown() && skeleton!=nullptr && quiverState->quiv.bone()<skInst->boneCount()) {
    auto& quiv = quiverState->quiv;
    pose.flushSkeleton();
    // the quiver as it hung last (the reload's hand is led to it), relative to the pelvis
    const size_t sp = quiv.spineBone()<skInst->boneCount() ? quiv.spineBone() : quiv.bone();
    auto pelvisInv = renderedBone(quiv.bone());
    pelvisInv.inverse();
    bd.quiverKnown = true;
    bd.quiverNow   = pelvisInv*quiv.frameNow(renderedBone(quiv.bone()),renderedBone(sp));
    bd.quiverClip  = quiv.reloadFrame();
    }
  if(arStage==Archer::Reloading) {
    // how far the reload is: not begun (the shot), the animation, over (the bow comes to rest)
    const float p = pose.animProgress("T_BOWRELOAD",npc.world().tickCount());
    bd.reload = p>=0.f ? p : (ar!=nullptr && ar->isNocking() ? 1.f : 0.f);
    }
  changed  |= pose.updateBowDraw(bd);
  // the right hand on the quiver while it slides along the belt (reports/archery/2026-11-12-quiver-to-hand)
  {
    QuiverHand::Input qh;
    if(quiverState && quiverState->hand>0.f && quiverState->quiv.isShown() && skeleton!=nullptr && quiverState->quiv.bone()<skInst->boneCount()) {
      auto& quiv = quiverState->quiv;
      pose.flushSkeleton();
      const size_t sp = quiv.spineBone()<skInst->boneCount() ? quiv.spineBone() : quiv.bone();
      auto pelvisInv = renderedBone(quiv.bone());
      pelvisInv.inverse();
      Tempest::Matrix4x4 at;
      at.identity();
      at.translate(Tempest::Vec3(0,-Quiver::GripDown,Quiver::MouthRadius+Quiver::GripOff));
      qh.weight = quiverState->hand;
      qh.grip   = pelvisInv*quiv.frameNow(renderedBone(quiv.bone()),renderedBone(sp))*at;
      }
    changed |= pose.updateQuiverHand(qh);
  }
  // the string as drawn by hand: straight back as far as the bow is held so, else as G2 draws it
  const float string = pose.bowDrawIk().string();
  const float held   = pose.bowDrawIk().aligned();
  if(string>=0.f) {
    if(bow.view) {
      bow.view->view().setMMShape(BowHeld,0,0,0,string*(1.f-held));
      bow.view->view().setMMShape(BowDraw::StringDrawn,0,0,0,string*held);
      }
    stringByHand = true;
    }
  else if(stringByHand) {
    // let go: the string goes (the shot: it trembles at once, the animation's release is late), else the
    // animation's morphs from here
    if(bow.view) {
      bow.view->view().startMMAnim(BowHeld,0,0);
      bow.view->view().startMMAnim(BowDraw::StringDrawn,0,0);
      if(pose.bowDrawIk().loosed()) {
        // as hard as the shot: a heavy bow drawn fully rings, a light one drawn short less
        bow.view->view().startMMAnim(held>0.5f ? BowDraw::StringLoose : BowLoose,BowDraw::looseIntensity(bd.kick),uint64_t(-1));
        looseAt = npc.world().tickCount();
        }
      }
    stringByHand = false;
    }
  if(npc.isPlayer())
    pose.probeBowDraw(BowDraw::playerProbe);

  if(changed)
    pushBodyPose();
  return changed;
  }

bool MdlVisual::updateFlinch(Npc& npc, uint64_t dt) {
  auto* xp = xsomaPose();
  const bool xpActive = (xp!=nullptr && xp->isActive());
  Pose& pose = *skInst;
  const bool flValid = xpActive ? xp->isFlinchValid() : pose.isFlinchValid();
  if(!flValid) {
    if(npc.isPlayer())
      Flinch::playerProbe = Flinch::Probe();
    if(&npc==Flinch::probeNpc)
      Flinch::subjectProbe = Flinch::Probe();
    return false;
    }
  const bool flActive = xpActive ? xp->flinchIk().isActive() : pose.flinchIk().isActive();
  if(!flActive && !npc.isPlayer() && &npc!=Flinch::probeNpc)
    return false;
  const float a = npc.rotationRad();
  Flinch::Input in;
  in.dt       = dt;
  in.forward  = {std::cos(a), 0, std::sin(a)};
  in.headOnly = xpActive ? xp->isFootIkQuadruped() : pose.isFootIkQuadruped();
  const bool changed = xpActive ? xp->updateFlinch(in) : pose.updateFlinch(in);
  if(npc.isPlayer()) {
    if(xpActive)
      xp->probeFlinch(Flinch::playerProbe); else
      pose.probeFlinch(Flinch::playerProbe);
    }
  if(&npc==Flinch::probeNpc) {
    if(xpActive)
      xp->probeFlinch(Flinch::subjectProbe); else
      pose.probeFlinch(Flinch::subjectProbe);
    }
  if(changed)
    pushBodyPose();
  return changed;
  }

void MdlVisual::flinch(const Npc& npc, const Flinch::Hit& hit) {
  const float a = npc.rotationRad();
  const Vec3  f{std::cos(a), 0, std::sin(a)};
  skInst->flinchHit(hit,f);
  if(auto* xp = xsomaPose(); xp!=nullptr && xp->isActive())
    xp->flinchHit(hit,f);
  }

void MdlVisual::bump(const Npc& npc, const Flinch::Bump& hit) {
  const float a = npc.rotationRad();
  const Vec3  f{std::cos(a), 0, std::sin(a)};
  skInst->flinchBump(hit,f);
  if(auto* xp = xsomaPose(); xp!=nullptr && xp->isActive())
    xp->flinchBump(hit,f);
  }

bool MdlVisual::updateReach(Npc& npc, uint64_t dt) {
  if(!npc.world().physic()->terrainReady(npc.position(),npc.position(),300.f))
    return false;
  auto* xp = xsomaPose();
  const bool xpActive = (xp!=nullptr && xp->isActive());
  Pose& pose = *skInst;
  const bool rcValid = xpActive ? xp->isReachValid() : pose.isReachValid();
  if(!rcValid) {
    if(npc.isPlayer())
      Reach::playerProbe = Reach::Probe();
    if(&npc==Reach::probeNpc)
      Reach::subjectProbe = Reach::Probe();
    return false;
    }
  const auto trHands = npc.traversalHandTargets();
  if(trHands.active) {
    Reach::Input in;
    in.dt       = dt;
    in.active   = true;
    in.v2       = Ragdoll::activeRagdollV2();
    in.external = true;
    in.toward   = trHands.toward;
    const float yaw = npc.rotationRad();
    in.facing   = {std::cos(yaw), 0.f, std::sin(yaw)};
    for(size_t i = 0; i < 2; ++i) {
      in.free[i]   = trHands.has[i];
      in.target[i] = {trHands.has[i], true, trHands.point[i], trHands.normal[i]};
      }
    const bool changed = xpActive ? xp->updateReach(in) : pose.updateReach(in);
    if(npc.isPlayer()) {
      if(xpActive)
        xp->probeReach(Reach::playerProbe); else
        pose.probeReach(Reach::playerProbe);
      }
    if(&npc==Reach::probeNpc) {
      if(xpActive)
        xp->probeReach(Reach::subjectProbe); else
        pose.probeReach(Reach::subjectProbe);
      }
    if(changed)
      pushBodyPose();
    return changed;
    }

  const auto wall = npc.wallReach();
  const bool v2   = Ragdoll::activeRagdollV2();
  const auto ws   = npc.weaponState();
  const bool wallActive = wall.hands && !wall.person && wall.normal!=Vec3();
  const bool mayCombatClearance = v2 && Settings::physicsFlags().wallReach && npc.isHuman() &&
                                  (ws==WeaponState::W1H || ws==WeaponState::W2H ||
                                   ws==WeaponState::Bow || ws==WeaponState::CBow);
  const auto& rc = xpActive ? xp->reachIk() : pose.reachIk();
  if(!wallActive && !mayCombatClearance && !rc.isActive() && !npc.isPlayer() && &npc!=Reach::probeNpc)
    return false;

  const float yaw = npc.rotationRad();
  Reach::Input in;
  in.dt            = dt;
  in.active        = wallActive;
  in.v2            = v2;
  in.facing        = {std::cos(yaw), 0.f, std::sin(yaw)};
  in.approachSpeed = wall.avgSpeed;
  in.stopping      = wall.stop || wall.press>=0.5f;
  in.waist         = wall.waist;
  in.waistHeight   = wall.waistHeight;

  // Combat-stance wall clearance (1H/2H/Bow/CBow): pull weapon arm(s) back toward chest near walls,
  // releasing with 0 ms delay the moment an attack, parry or dodge begins.
  if(mayCombatClearance) {
    switch(ws) {
      case WeaponState::W1H:  in.combatStance = Reach::CombatStance::W1H;  break;
      case WeaponState::W2H:  in.combatStance = Reach::CombatStance::W2H;  break;
      case WeaponState::Bow:  in.combatStance = Reach::CombatStance::Bow;  break;
      case WeaponState::CBow: in.combatStance = Reach::CombatStance::CBow; break;
      default:                in.combatStance = Reach::CombatStance::None; break;
      }
    if(in.combatStance!=Reach::CombatStance::None) {
      const bool busy = npc.isAttackAnim() || npc.hasState(BS_HIT) || npc.hasState(BS_PARADE) ||
                        npc.isMeleeDodging() || npc.isMeleeDodgeRoll() ||
                        npc.isLie() || npc.isDown() || npc.isLiveRagdollFall() ||
                        npc.hasRagdoll() || npc.isInAir() || npc.isSwim() || npc.isDive() ||
                        npc.interactive()!=nullptr || npc.isTalk();
      in.combatBusy = busy;
      if(!busy) {
        using Hit = DynamicWorld::NavigationHit;
        float clearance = 80.f;
        if(in.combatStance==Reach::CombatStance::W2H)
          clearance = 105.f;
        else if(in.combatStance==Reach::CombatStance::Bow || in.combatStance==Reach::CombatStance::CBow)
          clearance = 85.f;
        float prox = 0.f;
        Vec3  wallInto = wall.normal!=Vec3() ? wall.normal*-1.f : in.facing;
        const Vec3 chestFrom = npc.position() + Vec3(0,125.f,0);
        const auto ray = npc.world().physic()->navigationRay(chestFrom,chestFrom+in.facing*clearance,npc.livingBody());
        if(ray.hasCol && std::abs(ray.normal.y)<=0.5f &&
           (ray.kind==Hit::World || ray.kind==Hit::StaticVob || ray.kind==Hit::MovableVob) &&
           Vec3::dotProduct(ray.normal,in.facing)<-0.25f) {
          const float dist = (ray.point-chestFrom).length();
          prox = std::clamp((clearance - dist)/(clearance*0.45f),0.f,1.f);
          if(wall.normal==Vec3())
            wallInto = Vec3::normalize(Vec3(-ray.normal.x,0,-ray.normal.z));
          }
        const float pressW = (!wall.person && wall.press>0.25f) ? std::clamp((wall.press-0.25f)/0.50f,0.f,1.f) : 0.f;
        in.combatWall = std::max(prox,pressW);
        if(in.combatWall>0.f && in.toward==Vec3())
          in.toward = wallInto;
        }
      }
    }

  if(!in.active && in.combatWall<=0.f && !rc.isActive() && !npc.isPlayer() && &npc!=Reach::probeNpc)
    return false;
  if(in.active) {
    // a hand is free when it holds nothing: a weapon drawn, a torch, a thing in use take theirs
    const bool none = ws==WeaponState::W2H || ws==WeaponState::Bow || ws==WeaponState::CBow || ws==WeaponState::Mage ||
                      npc.interactive()!=nullptr || npc.isTalk() || pose.isUsingItemInHand();
    in.free[0] = !none && !isUsingTorch();
    in.free[1] = !none && ws!=WeaponState::W1H;
    in.toward  = wall.normal*-1.f;

    using Hit = DynamicWorld::NavigationHit;
    const Reach::RigMetrics rm = xpActive ? xp->reachMetrics() : pose.reachMetrics();
    const float arm   = rm.armLength;
    const Vec3  down  = Vec3(0,-1,0);
    const Vec3  dirs[3] = {in.toward,
                           Vec3::normalize(in.toward*0.866f + down*0.5f),
                           Vec3::normalize(in.toward*0.574f + down*0.819f)};
    // straight on the wall may still be a run away; down, onto a table's top, only what is in reach
    const float warnFar = Reach::warnRayLength(wall.avgSpeed, wall.radius, arm, v2);
    const float far[3]  = {wall.warn ? warnFar : arm*1.15f, arm*1.15f, arm*1.15f};
    if(xpActive)
      xp->flushSkeleton(); else
      pose.flushSkeleton();
    const auto boneAt = [&](size_t b) -> const Matrix4x4& {
      return xpActive ? xp->bone(b) : pose.bone(b);
      };
    const size_t boneLimit = xpActive ? xp->boneCount() : pose.boneCount();
    const Vec3  sh[2]   = {IkMath::position(boneAt(rm.upper[0])),IkMath::position(boneAt(rm.upper[1]))};
    if(v2) {
      // Closer shoulder along `toward` (into wall) picks the wall-side arm for >15 deg approaches.
      in.nearArm = Vec3::dotProduct(sh[0]-sh[1], in.toward)>=0.f ? 0 : 1;
      // Leading hand opposite to the forward foot in the current stride.
      if(rm.foot[0]<boneLimit && rm.foot[1]<boneLimit) {
        const Vec3 f0 = IkMath::position(boneAt(rm.foot[0]));
        const Vec3 f1 = IkMath::position(boneAt(rm.foot[1]));
        in.leadArmHint = Vec3::dotProduct(f0-f1, in.facing)>=0.f ? 1 : 0;
        }
      }
    const int leadIdx = rc.activeLeadArm()>=0 ? rc.activeLeadArm() : (in.leadArmHint>=0 ? in.leadArmHint : 1);
    const float feetY = npc.position().y;
    for(size_t i=0; i<2; ++i) {
      if(!in.free[i])
        continue;
      Vec3 out = sh[i]-sh[1-i];
      out = Vec3::normalize(Vec3(out.x,0,out.z));
      const float side = v2 ? Reach::V2Side : Reach::form().side;
      // Waist obstacle (60..105 cm table/counter): probe downward onto the horizontal tabletop ahead of each shoulder.
      if(v2 && wall.waist) {
        const float edgeProbeY = feetY + std::clamp(wall.waistHeight - 8.f, ReachSignal::WaistMinY, ReachSignal::WaistMaxY - 5.f);
        const Vec3  edgeFrom(sh[i].x + out.x*side, edgeProbeY, sh[i].z + out.z*side);
        const float edgeFar = wall.warn ? warnFar : arm*1.15f;
        const auto  edgeRay = npc.world().physic()->navigationRay(edgeFrom,edgeFrom+in.toward*edgeFar,npc.livingBody());
        Vec3 topBase = edgeFrom + in.toward*(wall.radius + 16.f);
        if(edgeRay.hasCol && (edgeRay.kind==Hit::World || edgeRay.kind==Hit::StaticVob || edgeRay.kind==Hit::MovableVob))
          topBase = edgeRay.point + in.toward*14.f;
        const Vec3 topFrom(topBase.x, feetY + ReachSignal::WaistMaxY + 25.f, topBase.z);
        const Vec3 topTo  (topBase.x, feetY + ReachSignal::WaistMinY - 10.f, topBase.z);
        const auto topRay = npc.world().physic()->navigationRay(topFrom,topTo,npc.livingBody());
        if(topRay.hasCol && (topRay.kind==Hit::World || topRay.kind==Hit::StaticVob || topRay.kind==Hit::MovableVob) &&
           topRay.normal.y>=ReachSignal::WaistTopNy) {
          const float h = topRay.point.y - feetY;
          if(h>=ReachSignal::WaistMinY && h<=ReachSignal::WaistMaxY) {
            in.target[i].found  = true;
            in.target[i].fixed  = topRay.kind!=Hit::MovableVob && wall.plant;
            in.target[i].point  = topRay.point;
            in.target[i].normal = Vec3::normalize(topRay.normal);
            continue;
            }
          }
        }
      // v2 places palms at natural chest level (-14 cm) with +-4/-5 cm asymmetry between lead and trailing hand.
      const float rise = v2 ? (Reach::V2Rise + (int(i)==leadIdx ? 4.f : -5.f)) : Reach::form().rise;
      const Vec3  from = sh[i] + out*side + Vec3(0,rise,0);
      for(size_t r=0; r<3; ++r) {
        const auto ray = npc.world().physic()->navigationRay(from,from+dirs[r]*far[r],npc.livingBody());
        if(!ray.hasCol || (ray.kind!=Hit::World && ray.kind!=Hit::StaticVob && ray.kind!=Hit::MovableVob))
          continue;
        if(Vec3::dotProduct(ray.normal,dirs[r])>-0.3f)
          continue;
        if(!rc.isOut(i) && (ray.point-sh[i]).length()<arm*0.35f)
          break; // right at the shoulder: no room to put an arm out (one that is out folds)
        in.target[i].found  = true;
        // a body that slides on along the wall takes its palms with it
        in.target[i].fixed  = ray.kind!=Hit::MovableVob && wall.plant;
        in.target[i].point  = ray.point;
        in.target[i].normal = Vec3::normalize(ray.normal);
        break;
        }
      }
    }
  const bool changed = xpActive ? xp->updateReach(in) : pose.updateReach(in);
  if(npc.isPlayer()) {
    if(xpActive)
      xp->probeReach(Reach::playerProbe); else
      pose.probeReach(Reach::playerProbe);
    }
  if(&npc==Reach::probeNpc) {
    if(xpActive)
      xp->probeReach(Reach::subjectProbe); else
      pose.probeReach(Reach::subjectProbe);
    }
  if(changed)
    pushBodyPose();
  return changed;
  }

float MdlVisual::bowSpan() const {
  // how far the string goes from rest to held drawn: the string's middle moves the most
  if(auto p = bow.view ? bow.view->protoMesh() : nullptr)
    for(auto& m:p->morph)
      if(m.name==BowHeld)
        return m.peak;
  return 0;
  }

bool MdlVisual::arrowRay(Vec3& p, Vec3& d) const {
  // the arrow (the bolt) lies along -X of its slot, the nock at the string (graphics/mesh/aim)
  size_t id = aux ? aux->ammunition.boneId : size_t(-1);
  if(id==size_t(-1) && skeleton!=nullptr)
    id = skeleton->findNode("ZS_RIGHTHAND");
  if(id==size_t(-1) || id>=skInst->boneCount())
    return false;
  const auto& m = skInst->bone(id);
  // where the arrow is for the aim: the follow through after the shot moves the hand only to be seen
  // (graphics/mesh/bowdraw), the aim goes on from where the hand would be without it
  p = Vec3(m.at(3,0),m.at(3,1),m.at(3,2)) - skInst->bowDrawIk().seenOnly();
  d = Vec3::normalize(Vec3(-m.at(0,0),-m.at(0,1),-m.at(0,2)));
  return true;
  }

bool MdlVisual::aimAttachmentBounds(bool ammo, Matrix4x4& matrix, Vec3 (&bounds)[2]) const {
  const auto* itemView = ammo ? (aux ? aux->ammunition.view.get() : nullptr) : bow.view.get();
  if(itemView==nullptr)
    return false;
  const auto& mesh = itemView->view();
  const auto* proto = mesh.protoMesh();
  if(mesh.isEmpty() || proto==nullptr)
    return false;
  matrix = mesh.node(0).position();
  bounds[0] = proto->bboxMesh[0];
  bounds[1] = proto->bboxMesh[1];
  // Frame interpolation stays within each morph's component bounds. Sum the currently
  // shown morphs, as the vertex shader does; a string pulled along the arrow must not
  // expand the bow by its full draw length sideways as well.
  for(const auto& morph:proto->morph) {
    const float weight = mesh.morphWeight(morph.name);
    bounds[0] += morph.moveMin*weight;
    bounds[1] += morph.moveMax*weight;
    }
  return true;
  }

float MdlVisual::aimTrackError() const {
  return skInst->aimIk().trackError();
  }

bool MdlVisual::isAimSteady() const {
  return skInst->aimIk().isSteady();
  }

bool MdlVisual::isAimValid() const {
  return skInst->isAimValid() && Aim::isEnabled();
  }

namespace MdlVisualInternal {

Tempest::Matrix4x4 uniformHeadFrame(const Tempest::Matrix4x4& m) {
  const Vec3  c0{m.at(0,0), m.at(0,1), m.at(0,2)};
  const Vec3  c1{m.at(1,0), m.at(1,1), m.at(1,2)};
  const Vec3  c2{m.at(2,0), m.at(2,1), m.at(2,2)};
  const float l0 = c0.length();
  const float l1 = c1.length();
  const float l2 = c2.length();
  if(!(l0 > 1e-5f && l1 > 1e-5f && l2 > 1e-5f))
    return m;
  const float maxL = std::max({l0, l1, l2});
  const float minL = std::min({l0, l1, l2});
  const float shear = std::abs(Vec3::dotProduct(c0, c1)) +
                      std::abs(Vec3::dotProduct(c1, c2)) +
                      std::abs(Vec3::dotProduct(c2, c0));
  if(maxL - minL <= 1e-4f * maxL && shear <= 1e-4f * maxL * maxL)
    return m;
  const float det = Vec3::dotProduct(c0, Vec3::crossProduct(c1, c2));
  if(!std::isfinite(det) || std::abs(det) < 1e-12f)
    return m;
  const float s = std::cbrt(std::abs(det));
  const Vec3  ux = c0 / l0;
  Vec3        uz = c2 - ux * Vec3::dotProduct(ux, c2);
  const float lz = uz.length();
  if(!(lz > 1e-5f))
    return m;
  uz /= lz;
  Vec3 uy = Vec3::crossProduct(uz, ux);
  if(Vec3::dotProduct(uy, c1) < 0.f)
    uy = -uy;
  Matrix4x4  out = m;
  const Vec3 nx  = ux * s;
  const Vec3 ny  = uy * s;
  const Vec3 nz  = uz * s;
  out.set(0, 0, nx.x); out.set(0, 1, nx.y); out.set(0, 2, nx.z);
  out.set(1, 0, ny.x); out.set(1, 1, ny.y); out.set(1, 2, ny.z);
  out.set(2, 0, nz.x); out.set(2, 1, nz.y); out.set(2, 2, nz.z);
  return out;
  }

}
