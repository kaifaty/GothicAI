#include "pose_internal.h"

#include "skeleton.h"
#include "ikmath.h"

#include <cstddef>
#include <memory>

using namespace Tempest;

Pose::GroundIkPtr::~GroundIkPtr() = default;

Pose::GroundIkPtr::GroundIkPtr(const GroundIkPtr& other)
  :ptr(other.ptr ? std::make_unique<GroundIkState>(*other.ptr) : nullptr) {
  }

Pose::GroundIkPtr& Pose::GroundIkPtr::operator=(const GroundIkPtr& other) {
  if(this==&other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<GroundIkState>(*other.ptr);
    }
  return *this;
  }

Pose::GroundIkPtr::GroundIkPtr(GroundIkPtr&&) noexcept = default;
Pose::GroundIkPtr& Pose::GroundIkPtr::operator=(GroundIkPtr&&) noexcept = default;

void Pose::GroundIkPtr::reset() noexcept {
  ptr.reset();
  }

Pose::GroundIkState& Pose::GroundIkPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<GroundIkState>();
  return *ptr;
  }

Pose::ReactionIkPtr::~ReactionIkPtr() = default;

Pose::ReactionIkPtr::ReactionIkPtr(const ReactionIkPtr& other)
  :ptr(other.ptr ? std::make_unique<ReactionIkState>(*other.ptr) : nullptr) {
  }

Pose::ReactionIkPtr& Pose::ReactionIkPtr::operator=(const ReactionIkPtr& other) {
  if(this==&other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<ReactionIkState>(*other.ptr);
    }
  return *this;
  }

Pose::ReactionIkPtr::ReactionIkPtr(ReactionIkPtr&&) noexcept = default;
Pose::ReactionIkPtr& Pose::ReactionIkPtr::operator=(ReactionIkPtr&&) noexcept = default;

void Pose::ReactionIkPtr::reset() noexcept {
  ptr.reset();
  }

Pose::ReactionIkState& Pose::ReactionIkPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<ReactionIkState>();
  return *ptr;
  }

Pose::ArcheryIkPtr::~ArcheryIkPtr() = default;

Pose::ArcheryIkPtr::ArcheryIkPtr(const ArcheryIkPtr& other)
  :ptr(other.ptr ? std::make_unique<ArcheryIkState>(*other.ptr) : nullptr) {
  }

Pose::ArcheryIkPtr& Pose::ArcheryIkPtr::operator=(const ArcheryIkPtr& other) {
  if(this==&other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<ArcheryIkState>(*other.ptr);
    }
  return *this;
  }

Pose::ArcheryIkPtr::ArcheryIkPtr(ArcheryIkPtr&&) noexcept = default;
Pose::ArcheryIkPtr& Pose::ArcheryIkPtr::operator=(ArcheryIkPtr&&) noexcept = default;

void Pose::ArcheryIkPtr::reset() noexcept {
  ptr.reset();
  }

Pose::ArcheryIkState& Pose::ArcheryIkPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<ArcheryIkState>();
  return *ptr;
  }

Pose::GroundIkState& Pose::ensureGroundIk() {
  if(!groundIk) {
    auto& state = groundIk.ensure();
    state.ik.setCaptureAnkles(captureFootIkAnkles);
    state.ik.setSkeleton(skeleton);
    state.lean.setSkeleton(skeleton);
    if(state.ik.isValid() && !skeletonDirty && bones.count>=numBones && numBones>0)
      state.ik.apply(bones.tr, numBones, pos.at(3,1), Vec3(), nullptr);
    return state;
    }
  return *groundIk;
  }

Pose::ReactionIkState& Pose::ensureReactionIk() {
  if(!reactionIk) {
    auto& state = reactionIk.ensure();
    state.gaze.setSkeleton(skeleton);
    state.flinch.setSkeleton(skeleton);
    state.reach.setSkeleton(skeleton);
    return state;
    }
  return *reactionIk;
  }

const FootIk& Pose::footIk() const {
  if(groundIk)
    return groundIk->ik;
  static const FootIk emptyFootIk{};
  return emptyFootIk;
  }

bool Pose::isFootIkValid() const {
  return groundIk ? groundIk->ik.isValid() : FootIk::isValidFor(skeleton);
  }

bool Pose::isFootIkQuadruped() const {
  return groundIk ? groundIk->ik.isQuadruped() : FootIk::isQuadrupedFor(skeleton);
  }

void Pose::setFootIkCaptureAnkles(bool v) {
  captureFootIkAnkles = v;
  if(groundIk)
    groundIk->ik.setCaptureAnkles(v);
  }

void Pose::probeFootIk(FootIk::Probe& p, const FootIk::Input& in) const {
  if(groundIk)
    groundIk->ik.probe(p,in); else
    FootIk::probeDefault(skeleton,p,in);
  }

void Pose::debugLogFootIk(std::string_view name, const FootIk::Input& in, bool verbose) {
  if(groundIk)
    groundIk->ik.debugLog(name,in,verbose);
  else if(FootIk::isDebugLogging() && isFootIkValid())
    ensureGroundIk().ik.debugLog(name,in,verbose);
  }

const FootIk& Pose::ensureFootIk() {
  return ensureGroundIk().ik;
  }

const Lean& Pose::leanIk() const {
  if(groundIk)
    return groundIk->lean;
  static const Lean emptyLean{};
  return emptyLean;
  }

bool Pose::isLeanValid() const {
  return groundIk ? groundIk->lean.isValid() : Lean::isValidFor(skeleton);
  }

void Pose::probeLean(Lean::Probe& p) const {
  if(groundIk)
    groundIk->lean.probe(p); else
    Lean::probeDefault(skeleton,p);
  }

const Gaze& Pose::gazeIk() const {
  if(reactionIk)
    return reactionIk->gaze;
  static const Gaze emptyGaze{};
  return emptyGaze;
  }

bool Pose::isGazeValid() const {
  return reactionIk ? reactionIk->gaze.isValid() : Gaze::isValidFor(skeleton);
  }

void Pose::clearGaze() {
  if(reactionIk)
    reactionIk->gaze.clear();
  }

void Pose::probeGaze(Gaze::Probe& p) const {
  if(reactionIk)
    reactionIk->gaze.probe(p); else
    Gaze::probeDefault(skeleton,nullptr,0,Vec3(),p);
  }

void Pose::probeGaze(Gaze::Probe& p, const Tempest::Vec3& forward) const {
  if(reactionIk)
    reactionIk->gaze.probe(p); else {
    const Matrix4x4* tr = (skeleton!=nullptr && bones.count>=numBones) ? bones.tr : nullptr;
    Gaze::probeDefault(skeleton,tr,numBones,forward,p);
    }
  }

const Flinch& Pose::flinchIk() const {
  if(reactionIk)
    return reactionIk->flinch;
  static const Flinch emptyFlinch{};
  return emptyFlinch;
  }

bool Pose::isFlinchValid() const {
  return reactionIk ? reactionIk->flinch.isValid() : Flinch::isValidFor(skeleton);
  }

void Pose::flinchHit(const Flinch::Hit& hit, const Tempest::Vec3& forward) {
  if(!reactionIk && (!Flinch::isEnabled() || !isFlinchValid()))
    return;
  ensureReactionIk().flinch.hit(hit,forward);
  }

void Pose::flinchBump(const Flinch::Bump& hit, const Tempest::Vec3& forward) {
  if(!reactionIk) {
    const Vec3 n = IkMath::normalize(Vec3(hit.normal.x,0,hit.normal.z));
    if(hit.kind>=Flinch::Bump::KindCount || !(IkMath::length(n)>=0.5f) || !(hit.strength>0.f) || !isFlinchValid())
      return;
    }
  ensureReactionIk().flinch.bump(hit,forward);
  }

void Pose::probeFlinch(Flinch::Probe& p) const {
  if(reactionIk)
    reactionIk->flinch.probe(p); else
    Flinch::probeDefault(skeleton,p);
  }

const Reach& Pose::reachIk() const {
  if(reactionIk)
    return reactionIk->reach;
  static const Reach emptyReach{};
  return emptyReach;
  }

bool Pose::isReachValid() const {
  return reactionIk ? reactionIk->reach.isValid() : Reach::isValidFor(skeleton);
  }

Reach::RigMetrics Pose::reachMetrics() const {
  if(reactionIk) {
    Reach::RigMetrics m;
    const auto& rc = reactionIk->reach;
    m.armLength = rc.armLength();
    m.upper[0]  = rc.upperBone(0);
    m.upper[1]  = rc.upperBone(1);
    m.foot[0]   = rc.footBone(0);
    m.foot[1]   = rc.footBone(1);
    return m;
    }
  return Reach::rigMetricsFor(skeleton);
  }

void Pose::probeReach(Reach::Probe& p) const {
  if(reactionIk)
    reactionIk->reach.probe(p); else
    Reach::probeDefault(skeleton,p);
  }

bool Pose::updateGaze(const Gaze::Input& in) {
  if(!reactionIk) {
    const bool mayActivate =
      (Gaze::isEnabled() && (in.active || in.steady)) ||
      (in.talk.x!=0.f || in.talk.y!=0.f || in.talk.z!=0.f);
    if(!mayActivate || !isGazeValid())
      return false;
    }
  auto& g = ensureReactionIk().gaze;
  if(g.isIdle()) {
    if(skeletonDirty)
      flushSkeleton();
    g.syncFromSkeleton(bones.tr,numBones);
    }
  if(!g.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateReach(const Reach::Input& in) {
  if(!reactionIk) {
    const bool mayActivate =
      in.active ||
      (in.v2 && !in.external && in.stopping) ||
      (in.v2 && in.combatStance!=Reach::CombatStance::None && !in.combatBusy && in.combatWall>0.f);
    if(!mayActivate || !isReachValid())
      return false;
    }
  if(!ensureReactionIk().reach.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateFlinch(const Flinch::Input& in) {
  if(!reactionIk)
    return false;
  if(!reactionIk->flinch.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

Pose::ArcheryIkState& Pose::ensureArchery() {
  if(!archery) {
    auto& state = archery.ensure();
    state.aim.setSkeleton(skeleton);
    state.walk.setSkeleton(skeleton);
    state.bowDraw.setSkeleton(skeleton);
    state.qhand.setSkeleton(skeleton);
    state.aim.setTrackMetrics(trackAimMetrics);
    state.bowDraw.setTrackMetrics(trackBowDrawMetrics);
    return state;
    }
  return *archery;
  }

BowDraw& Pose::mutableBowDrawForContract() {
  return ensureArchery().bowDraw;
  }

const Aim& Pose::aimIk() const {
  if(archery)
    return archery->aim;
  static const Aim emptyAim{};
  return emptyAim;
  }

const AimWalk& Pose::aimWalk() const {
  if(archery)
    return archery->walk;
  static const AimWalk emptyWalk{};
  return emptyWalk;
  }

const BowDraw& Pose::bowDrawIk() const {
  if(archery)
    return archery->bowDraw;
  static const BowDraw emptyBowDraw{};
  return emptyBowDraw;
  }

const QuiverHand& Pose::quiverHandIk() const {
  if(archery)
    return archery->qhand;
  static const QuiverHand emptyQuiverHand{};
  return emptyQuiverHand;
  }

bool Pose::isAimValid() const {
  return archery ? archery->aim.isValid() : Aim::isValidFor(skeleton);
  }

bool Pose::isAimWalkValid() const {
  return archery ? archery->walk.isValid() : AimWalk::isValidFor(skeleton);
  }

bool Pose::isBowDrawValid() const {
  return archery ? archery->bowDraw.isValid() : BowDraw::isValidFor(skeleton);
  }

bool Pose::isQuiverHandValid() const {
  return archery ? archery->qhand.isValid() : QuiverHand::isValidFor(skeleton);
  }

void Pose::setAimTrackMetrics(bool v) {
  trackAimMetrics = v;
  if(archery)
    archery->aim.setTrackMetrics(v);
  }

void Pose::setBowDrawTrackMetrics(bool v) {
  trackBowDrawMetrics = v;
  if(archery)
    archery->bowDraw.setTrackMetrics(v);
  }

void Pose::probeAim(Aim::Probe& p) const {
  if(archery)
    archery->aim.probe(p); else
    Aim::probeDefault(skeleton,p);
  }

void Pose::probeAimWalk(AimWalk::Probe& p) const {
  if(archery)
    archery->walk.probe(p); else
    AimWalk::probeDefault(skeleton,p);
  }

void Pose::probeBowDraw(BowDraw::Probe& p) const {
  if(archery)
    archery->bowDraw.probe(p); else
    BowDraw::probeDefault(skeleton,p);
  }

Tempest::Vec3 Pose::aimHeadAt(const Tempest::Vec3& origin, const Tempest::Vec3& facing,
                              const Tempest::Vec3& dir, float angle) const {
  if(archery)
    return archery->aim.headAt(origin,facing,dir,angle);
  const Matrix4x4* tr = (skeleton!=nullptr && bones.count>=numBones) ? bones.tr : nullptr;
  return Aim::headAtDefault(skeleton,tr,numBones,
                            Vec3(pos.at(3,0),pos.at(3,1),pos.at(3,2)),
                            Vec3(pos.at(2,0),0,pos.at(2,2)),
                            origin,facing,dir,angle);
  }

Tempest::Vec3 Pose::aimArrowAt(const Tempest::Vec3& origin, const Tempest::Vec3& facing,
                               const Tempest::Vec3& dir, float angle) const {
  if(archery)
    return archery->aim.arrowAt(origin,facing,dir,angle);
  const Matrix4x4* tr = (skeleton!=nullptr && bones.count>=numBones) ? bones.tr : nullptr;
  return Aim::arrowAtDefault(skeleton,tr,numBones,
                             Vec3(pos.at(3,0),pos.at(3,1),pos.at(3,2)),
                             Vec3(pos.at(2,0),0,pos.at(2,2)),
                             origin,facing,dir,angle);
  }

Aim::LeanResult Pose::aimLeanNeeded(const DynamicWorld* physics, const Tempest::Vec3& origin, float rotation,
                                    const Tempest::Vec3& lookDirection, const Tempest::Vec3& shotDirection,
                                    float down, const Aim::LeanEdge& edge) const {
  if(archery)
    return archery->aim.leanNeeded(physics,origin,rotation,lookDirection,shotDirection,down,edge);
  const Matrix4x4* tr = (skeleton!=nullptr && bones.count>=numBones) ? bones.tr : nullptr;
  return Aim::leanNeededDefault(skeleton,tr,numBones,
                                Vec3(pos.at(3,0),pos.at(3,1),pos.at(3,2)),
                                Vec3(pos.at(2,0),0,pos.at(2,2)),
                                physics,origin,rotation,lookDirection,shotDirection,down,edge);
  }

bool Pose::updateAim(const Aim::Input& in) {
  if(!archery) {
    if(!in.active || !Aim::isEnabled())
      return false;
    const Vec3 f = IkMath::normalize(Vec3(in.forward.x,0,in.forward.z));
    const Vec3 d = IkMath::normalize(in.dir);
    if(!(IkMath::length(f)>0.5f) || !(IkMath::length(d)>0.5f) || !isAimValid())
      return false;
    auto& state = ensureArchery();
    if(trackAimMetrics && skeleton!=nullptr) {
      if(skeletonDirty)
        flushSkeleton();
      state.aim.apply(bones.tr,numBones,Vec3(pos.at(3,0),pos.at(3,1),pos.at(3,2)),
                      Vec3(pos.at(2,0),0,pos.at(2,2)));
      }
    if(!state.aim.update(in))
      return false;
    if(deferSkeleton)
      skeletonDirty = true; else
      mkSkeleton(pos);
    return true;
    }
  if(!archery->aim.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateAimWalk(const AimWalk::Input& in) {
  if(!archery) {
    if(!AimWalk::isEnabled() || !in.active || !(in.walk>0.f || in.walk<0.f) || in.blocked ||
       !AimWalk::isUsableSequence(skeleton,in.legs))
      return false;
    }
  if(!ensureArchery().walk.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateBowDraw(const BowDraw::Input& input) {
  if(!archery) {
    if(!input.active || !BowDraw::isEnabled() || !isBowDrawValid())
      return false;
    }
  auto& bd = ensureArchery().bowDraw;
  // the reload: where the drawing hand takes the arrow (the animation at that moment), relative to the chest
  BowDraw::Input in = input;
  size_t chest = size_t(-1), hand = size_t(-1), elbow = size_t(-1);
  if(in.reload>=0.f)
    in.reloadTime = animDuration(BowDraw::ReloadAnim);
  in.own = in.reload>=0.f && isOwnReload();
  if(in.own && skeleton!=nullptr) {
    // the own clip from the quiver: its hand and head at its first frame relative to the neck
    const size_t neck = skeleton->findNode("BIP01 NECK"), rh = skeleton->findNode("BIP01 R HAND"),
                 hd   = skeleton->findNode("BIP01 HEAD");
    in.ownKnown = neck!=size_t(-1) && rh!=size_t(-1) && hd!=size_t(-1) &&
                  animRelative(BowDraw::ReloadAnim,0,neck,rh,in.ownHand0) &&
                  animRelative(BowDraw::ReloadAnim,0,neck,hd,in.ownHead0);
    }
  else if(in.reload>=0.f && bd.grabNodes(chest,hand,elbow))
    in.grabKnown = animRelative(BowDraw::ReloadAnim,BowDraw::GrabAt,chest,hand,in.grabHand) &&
                   animRelative(BowDraw::ReloadAnim,BowDraw::GrabAt,chest,elbow,in.grabElbow);
  if(!bd.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateQuiverHand(const QuiverHand::Input& in) {
  if(!archery) {
    if(!(in.weight>0.f) || !isQuiverHandValid())
      return false;
    }
  if(!ensureArchery().qhand.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateLean(const Lean::Input& in) {
  if(!groundIk) {
    const float dt = float(in.dt)/1000.f;
    const Vec3  f  = IkMath::normalize(Vec3(in.forward.x,0,in.forward.z));
    const bool  track = (in.active || in.grounded) && Lean::isEnabled() && dt>0.f && IkMath::length(f)>0.5f;
    if(!track || !isLeanValid())
      return false;
    }
  if(!ensureGroundIk().lean.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateFootIk(const FootIk::Input& in) {
  if(!groundIk) {
    if(!in.enable || in.hardOff || in.dt==0 || !isFootIkValid())
      return false;
    bool anyGround = false;
    for(const auto& g : in.ground)
      anyGround |= g.hasCol;
    if(!anyGround)
      return false;
    }
  if(!ensureGroundIk().ik.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }
