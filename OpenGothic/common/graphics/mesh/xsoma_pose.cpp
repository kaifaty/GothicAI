#include "xsoma_pose.h"

#include <algorithm>
#include <cmath>

#include "animmath.h"
#include "ikmath.h"
#include "resources.h"
#include "skeleton.h"

using namespace Tempest;

namespace {

asset::AnimationSample sampleFromLocalMatrix(const Matrix4x4& local) {
  asset::AnimationSample out{};
  const Vec3 p = IkMath::position(local);
  if(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))
    out.position = asset::Vec3(p.x, p.y, p.z);

  // OpenGothic AnimSample stores the conjugate quaternion relative to column-vector rotation matrices.
  IkMath::Quat q = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(local)));
  const float len2 = q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z;
  if(std::isfinite(len2) && len2 > 1e-12f) {
    const float invLen = 1.f / std::sqrt(len2);
    out.rotation = asset::Quat(q.w * invLen, q.x * invLen, q.y * invLen, q.z * invLen);
    } else {
    out.rotation = asset::Quat(1.f, 0.f, 0.f, 0.f);
    }
  return out;
  }

void evalFk(const Skeleton& sk, size_t numBones,
            const Tempest::Matrix4x4& worldPos,
            const asset::AnimationSample* samples,
            Tempest::Matrix4x4* outTr) {
  if(sk.ordered) {
    for(size_t i = 0; i < numBones; ++i) {
      const size_t parent = sk.nodes[i].parent;
      const Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
      outTr[i] = pMat * mkMatrix(samples[i]);
      }
    return;
    }

  bool done[XsomaPose::MaxBones] = {};
  auto solveBone = [&](auto&& self, size_t i) -> void {
    if(done[i])
      return;
    const size_t parent = sk.nodes[i].parent;
    if(parent < numBones)
      self(self, parent);
    const Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
    outTr[i] = pMat * mkMatrix(samples[i]);
    done[i] = true;
    };
  for(size_t i = 0; i < numBones; ++i)
    solveBone(solveBone, i);
  }

} // namespace

void XsomaPose::bind(const RenderRig* renderRig, const Skeleton* sourceSkeleton) {
  rig         = renderRig;
  srcSkel     = sourceSkeleton;
  skel        = (rig != nullptr) ? &rig->skeleton() : nullptr;
  numBones    = (skel != nullptr) ? std::min(skel->nodes.size(), MaxBones) : 0;
  shadowCount = (srcSkel != nullptr) ? std::min(srcSkel->nodes.size(), MaxShadowBones) : 0;

  active              = false;
  returning           = false;
  skeletonDirty       = false;
  preIkBuilt          = false;
  hasContacts         = false;
  hasShownFrame       = false;
  hasPrevShownFrame   = false;
  physicalDeltaActive = false;
  pelvisClampActive   = false;
  hipsBoneIdx         = size_t(-1);
  if(skel != nullptr && numBones > 0) {
    hipsBoneIdx = skel->findNode("Hips");
    if(hipsBoneIdx >= numBones)
      hipsBoneIdx = skel->findRole(BoneRole::Pelvis);
    }
  lastTick            = 0;
  prevShownTick       = 0;
  returnStartTick     = 0;
  footContacts        = {};
  pos                 = Matrix4x4::mkIdentity();
  floorY              = 0.f;

  blend.reset(numBones);
  returnBlend.reset(numBones);

  if(skel != nullptr && numBones > 0) {
    for(size_t i = 0; i < numBones; ++i) {
      bindSamples[i] = sampleFromLocalMatrix(skel->nodes[i].tr);
      raw[i]         = bindSamples[i];
      base[i]        = bindSamples[i];
      }
    evalFk(*skel, numBones, pos, base.data(), tr.data());
    ik.setSkeleton(skel);
    lean.setSkeleton(skel);
    reach.setSkeleton(skel);
    gaze.setSkeleton(skel);
    flinch.setSkeleton(skel);
    } else {
    ik.setSkeleton(nullptr);
    lean.setSkeleton(nullptr);
    reach.setSkeleton(nullptr);
    gaze.setSkeleton(nullptr);
    flinch.setSkeleton(nullptr);
    }

  if(srcSkel != nullptr && shadowCount > 0) {
    for(size_t i = 0; i < shadowCount; ++i)
      shadowTr[i] = Matrix4x4::mkIdentity();
    syncShadowBasePose();
    }
  }

void XsomaPose::decomposeWorldToLocal(const Skeleton& sk,
                                      const Matrix4x4& worldPos,
                                      const Matrix4x4* worldTr, size_t count,
                                      asset::AnimationSample* outSamples) {
  const size_t n = std::min(sk.nodes.size(), count);
  for(size_t i = 0; i < n; ++i) {
    const size_t parent = sk.nodes[i].parent;
    Matrix4x4 invParent = (parent < n) ? worldTr[parent] : worldPos;
    invParent.inverse();
    const Matrix4x4 local = invParent * worldTr[i];
    bool finite = true;
    const float* d = local.data();
    for(int k = 0; k < 16; ++k)
      finite &= std::isfinite(d[k]);
    outSamples[i] = finite ? sampleFromLocalMatrix(local) : sampleFromLocalMatrix(sk.nodes[i].tr);
    }
  }

void XsomaPose::setObjectMatrix(const Matrix4x4& worldPos, bool sync) {
  if(pos == worldPos)
    return;
  pos    = worldPos;
  floorY = worldPos.at(3, 1);
  if(sync && isActive()) {
    rebuildSkeleton(pos, floorY);
    syncShadowBasePose();
    } else if(isActive()) {
    skeletonDirty = true;
    preIkBuilt    = false;
    }
  }

void XsomaPose::beginFromWorldPalette(const Matrix4x4& worldPos,
                                      const Matrix4x4* prevPalette, size_t count,
                                      uint64_t tickCount) {
  if(!isBound())
    return;
  pos    = worldPos;
  floorY = worldPos.at(3, 1);
  const uint64_t now = std::max<uint64_t>(tickCount, 1);

  std::array<asset::AnimationSample, MaxBones> seed{};
  if(prevPalette != nullptr && count >= numBones) {
    decomposeWorldToLocal(*skel, worldPos, prevPalette, numBones, seed.data());
    } else if(hasShownFrame) {
    seed = base;
    } else {
    seed = bindSamples;
    }

  base = seed;
  raw  = seed;
  blend.reset(numBones);
  blend.transitionFrom(seed.data(), numBones, now);

  active              = true;
  returning           = false;
  hasShownFrame       = true;
  hasPrevShownFrame   = false;
  lastTick            = now;
  prevShownTick       = 0;
  physicalDeltaActive = false;
  skeletonDirty       = true;
  preIkBuilt          = false;
  rebuildSkeleton(pos, floorY);
  syncShadowBasePose();
  }

void XsomaPose::beginReturnToLayer2B(uint64_t tickCount, bool immediate) {
  if(!active)
    return;
  active              = false;
  physicalDeltaActive = false;
  if(immediate || !isBound() || !hasShownFrame) {
    returning = false;
    returnBlend.reset(numBones);
    return;
    }

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  returnShown = base;
  returnBlend.reset(numBones);
  returnBlend.transitionFrom(base.data(), numBones, now,
                             hasPrevShownFrame ? prevShown.data() : nullptr,
                             prevShownTick);
  returning       = true;
  returnStartTick = now;
  }

void XsomaPose::evaluateMotionMatch(const MotionMatcher& matcher,
                                    const MotionMatcher::StepResult& step,
                                    uint64_t tickCount,
                                    const Matrix4x4& worldPos) {
  if(!isBound() || !matcher.isBound())
    return;

  pos    = worldPos;
  floorY = worldPos.at(3, 1);
  active = true;
  returning = false;
  physicalDeltaActive = false;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(hasShownFrame && lastTick < now) {
    prevShown         = base;
    prevShownTick     = lastTick;
    hasPrevShownFrame = true;
    }

  if(hasShownFrame && step.switched) {
    blend.transitionFrom(base.data(), numBones, now,
                         hasPrevShownFrame ? prevShown.data() : nullptr,
                         prevShownTick);
    } else if(!hasShownFrame) {
    base = bindSamples;
    blend.reset(numBones);
    blend.transitionFrom(base.data(), numBones, now);
    }

  matcher.samplePose(raw.data(), numBones);

  if(step.switched && step.clipIndex >= 0 && matcher.bank() != nullptr) {
    const auto& bank = *matcher.bank();
    const auto& clip = bank.clip(size_t(step.clipIndex));
    if(clip.frameCount > 1) {
      const uint32_t f1 = std::min(step.frameIndex + 1, clip.frameCount - 1);
      if(f1 > step.frameIndex) {
        std::array<asset::AnimationSample, MaxBones> nextRaw{};
        bank.sampleFramePair(matcher.skeletonMap(), size_t(step.clipIndex), f1, f1, 0.f,
                             nextRaw.data(), numBones);
        blend.setExternalTarget(raw.data(), nextRaw.data(), numBones, bank.fps());
        }
      }
    }

  blend.apply(raw.data(), base.data(), numBones, now);
  lastTick      = now;
  hasShownFrame = true;
  footContacts  = step.footContacts;
  hasContacts   = step.valid;
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

void XsomaPose::evaluateClipSamples(const asset::AnimationSample* samples, size_t count,
                                    bool switched, uint64_t tickCount,
                                    const Matrix4x4& worldPos,
                                    const MotionMatchBank::FootContacts& contacts) {
  if(!isBound() || samples == nullptr || count == 0)
    return;

  pos    = worldPos;
  floorY = worldPos.at(3, 1);
  active = true;
  returning = false;
  physicalDeltaActive = false;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(hasShownFrame && lastTick < now) {
    prevShown         = base;
    prevShownTick     = lastTick;
    hasPrevShownFrame = true;
    }

  if(hasShownFrame && switched) {
    blend.transitionFrom(base.data(), numBones, now,
                         hasPrevShownFrame ? prevShown.data() : nullptr,
                         prevShownTick);
    } else if(!hasShownFrame) {
    base = bindSamples;
    blend.reset(numBones);
    blend.transitionFrom(base.data(), numBones, now);
    }

  const size_t copyCount = std::min(count, numBones);
  for(size_t i = 0; i < copyCount; ++i)
    raw[i] = samples[i];
  for(size_t i = copyCount; i < numBones; ++i)
    raw[i] = bindSamples[i];

  blend.apply(raw.data(), base.data(), numBones, now);
  lastTick      = now;
  hasShownFrame = true;
  footContacts  = contacts;
  hasContacts   = false;
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

bool XsomaPose::updateLean(const Lean::Input& in) {
  if(!isBound() || !lean.isValid())
    return false;
  const bool changed = lean.update(in);
  if(changed) {
    skeletonDirty = true;
    preIkBuilt    = false;
    }
  return changed;
  }

void XsomaPose::prepareFootIkCapture() {
  if(!isBound() || !ik.isValid())
    return;
  if(!preIkBuilt)
    rebuildPreIk(pos);
  ik.capture(tr.data(), numBones);
  }

bool XsomaPose::updateFootIk(FootIk::Input in, bool useContactHints) {
  if(!isBound() || !ik.isValid())
    return false;
  if(useContactHints && hasContacts) {
    in.ground[0].contactHint = std::max(footContacts.leftHeel, footContacts.leftToe);
    in.ground[1].contactHint = std::max(footContacts.rightHeel, footContacts.rightToe);
    }
  const bool changed = ik.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

bool XsomaPose::updateGaze(const Gaze::Input& in) {
  if(!isBound() || !gaze.isValid())
    return false;
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  const bool changed = gaze.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

bool XsomaPose::updateFlinch(const Flinch::Input& in) {
  if(!isBound() || !flinch.isValid())
    return false;
  const bool changed = flinch.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

bool XsomaPose::updateReach(const Reach::Input& in) {
  if(!isBound() || !reach.isValid())
    return false;
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  const bool changed = reach.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

void XsomaPose::flushSkeleton() {
  if(!isBound())
    return;
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  syncShadowBasePose();
  }

void XsomaPose::setPelvisFloorClamp(float minHipsWorldYCm, float nominalHipsWorldYCm,
                                    float durationSec, uint64_t startTick) {
  if(!std::isfinite(minHipsWorldYCm) || !std::isfinite(nominalHipsWorldYCm) || !(durationSec > 0.f)) {
    pelvisClampActive = false;
    return;
    }
  pelvisClampMinY   = minHipsWorldYCm;
  pelvisClampNomY   = std::max(minHipsWorldYCm, nominalHipsWorldYCm);
  pelvisClampDurMs  = durationSec * 1000.f;
  pelvisClampStart  = std::max<uint64_t>(startTick, 1);
  pelvisClampActive = true;
  skeletonDirty     = true;
  preIkBuilt        = false;
  }

void XsomaPose::clearPelvisFloorClamp() {
  pelvisClampActive = false;
  }

void XsomaPose::rebuildPreIk(const Matrix4x4& worldPos) {
  if(!isBound())
    return;
  evalFk(*skel, numBones, worldPos, base.data(), tr.data());
  if(pelvisClampActive && hipsBoneIdx < numBones) {
    const float elapsedMs = (lastTick >= pelvisClampStart) ? float(lastTick - pelvisClampStart) : 0.f;
    if(elapsedMs >= pelvisClampDurMs) {
      pelvisClampActive = false;
      } else {
      const float u = std::clamp(elapsedMs / std::max(pelvisClampDurMs, 1.f), 0.f, 1.f);
      const float minY = pelvisClampMinY + (pelvisClampNomY - pelvisClampMinY) * u;
      const float curY = tr[hipsBoneIdx].at(3, 1);
      if(std::isfinite(curY) && curY < minY) {
        const float lift = minY - curY;
        for(size_t i = 0; i < numBones; ++i)
          tr[i].set(3, 1, tr[i].at(3, 1) + lift);
        }
      }
    }
  if(lean.hasOffset())
    lean.apply(tr.data(), numBones, Vec3(worldPos.at(3, 0), worldPos.at(3, 1), worldPos.at(3, 2)));
  preIkBuilt = true;
  }

void XsomaPose::rebuildSkeleton(const Matrix4x4& worldPos, float ikFloorY) {
  if(!isBound())
    return;
  rebuildPreIk(worldPos);
  if(ik.isValid())
    ik.apply(tr.data(), numBones, ikFloorY, Vec3{}, nullptr);
  if(!gaze.isIdle())
    gaze.apply(tr.data(), numBones);
  if(flinch.isActive())
    flinch.apply(tr.data(), numBones);
  if(reach.needsApply())
    reach.apply(tr.data(), numBones);
  skeletonDirty = false;
  }

const Matrix4x4& XsomaPose::bone(size_t i) const {
  static const Matrix4x4 kIdent = Matrix4x4::mkIdentity();
  if(!isBound() || i >= numBones)
    return kIdent;
  return tr[i];
  }

const Matrix4x4& XsomaPose::shadowBone(size_t i) const {
  static const Matrix4x4 kIdent = Matrix4x4::mkIdentity();
  if(srcSkel == nullptr || i >= shadowCount)
    return kIdent;
  return shadowTr[i];
  }

bool XsomaPose::syncShadowBasePose() {
  if(!isBound() || srcSkel == nullptr || shadowCount == 0)
    return false;
  return rig->syncSourceFromRig(pos, tr.data(), numBones, *srcSkel, shadowTr.data(), shadowCount);
  }

bool XsomaPose::applyPhysicalDelta(const Matrix4x4* srcAfter, size_t srcCount) {
  if(!isActive() || srcAfter == nullptr || srcCount < shadowCount) {
    physicalDeltaActive = false;
    return false;
    }
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  syncShadowBasePose();
  std::copy_n(tr.data(), numBones, physicalTr.data());
  physicalDeltaActive = rig->transferSourceDeltaToRig(shadowTr.data(), srcAfter, shadowCount,
                                                      physicalTr.data(), numBones);
  return physicalDeltaActive;
  }

void XsomaPose::clearPhysicalDelta() {
  physicalDeltaActive = false;
  }

bool XsomaPose::fillRenderPalette(Matrix4x4* rigPalette, size_t count,
                                  const RenderRig::Hands& hands) const {
  if(!isBound() || rigPalette == nullptr || count < numBones)
    return false;
  const Matrix4x4* src = physicalDeltaActive ? physicalTr.data() : tr.data();
  std::copy_n(src, numBones, rigPalette);
  rig->applyOpenHandsOnly(rigPalette, count, hands.openLeft, hands.openRight);
  rig->applyTwistsOnly(rigPalette, count);
  return true;
  }

bool XsomaPose::blendReturnPalette(const Matrix4x4& worldPos,
                                     Matrix4x4* rigPalette, size_t count,
                                     uint64_t tickCount) {
  if(!returning || !isBound() || rigPalette == nullptr || count < numBones)
    return false;
  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(now >= returnStartTick + 350) {
    returning = false;
    returnBlend.reset(numBones);
    return false;
    }

  decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, returnRaw.data());
  const bool stillBlending = returnBlend.apply(returnRaw.data(), returnShown.data(), numBones, now);
  evalFk(*skel, numBones, worldPos, returnShown.data(), rigPalette);
  rig->applyTwistsOnly(rigPalette, count);
  if(!stillBlending) {
    returning = false;
    returnBlend.reset(numBones);
    }
  return true;
  }

RenderRig::Hands XsomaPose::reachHands(float rigHold, float rigWorld) const {
  return RenderRig::Hands{
    rigHold,
    {std::max(rigWorld, reach.weight(0)), std::max(rigWorld, reach.weight(1))},
    reach.openHandWeight(0),
    reach.openHandWeight(1)
    };
  }
