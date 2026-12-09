#include "xsoma_pose.h"

#include <algorithm>
#include <cmath>

#include "animmath.h"
#include "animsample.h"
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

float quinticEase(float u) {
  u = std::clamp(u, 0.f, 1.f);
  return u * u * u * (10.f - 15.f * u + 6.f * u * u);
  }

} // namespace

void XsomaPose::evalFk(const Skeleton& sk, size_t numBones,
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
  hasShownFrame        = false;
  hasPrevShownFrame    = false;
  hasPrevPostIkFrame   = false;
  hasWeaponBody        = false;
  activeClipDriven     = false;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  pelvisClampActive    = false;
  rootBoneIdx          = size_t(-1);
  hipsBoneIdx          = size_t(-1);
  clipMotionBoneIdx    = size_t(-1);
  clipMotionOrigX      = 0.f;
  clipMotionOrigZ      = 0.f;
  if(skel != nullptr && numBones > 0) {
    hipsBoneIdx = skel->findNode("Hips");
    if(hipsBoneIdx >= numBones)
      hipsBoneIdx = skel->findRole(BoneRole::Pelvis);
    rootBoneIdx = skel->findRole(BoneRole::Root);
    if(rootBoneIdx >= numBones)
      rootBoneIdx = skel->findNode("Root");
    if(rootBoneIdx >= numBones && !skel->rootNodes.empty())
      rootBoneIdx = skel->rootNodes[0];
    hasWeaponBody = (srcSkel != nullptr && srcSkel->findNode("ZS_RIGHTHAND") < srcSkel->nodes.size()) ||
                    (skel->findNode("ZS_RIGHTHAND") < skel->nodes.size());
    }
  initUpperBodyMask();
  lastTick            = 0;
  prevShownTick       = 0;
  prevPostIkTick      = 0;
  returnStartTick     = 0;
  returnDurationMs    = 180;
  activeClipDriveGen  = 1;
  activeClipOrigin    = 0;
  activeClipSeq       = nullptr;
  footContacts        = {};
  pos                 = Matrix4x4::mkIdentity();
  floorY              = 0.f;

  blend.reset(numBones);
  blend.setWeaponBody(hasWeaponBody);
  returnBlend.reset(numBones);

  if(skel != nullptr && numBones > 0) {
    for(size_t i = 0; i < numBones; ++i) {
      bindSamples[i]   = sampleFromLocalMatrix(skel->nodes[i].tr);
      raw[i]           = bindSamples[i];
      base[i]          = bindSamples[i];
      composedLocal[i] = bindSamples[i];
      }
    evalFk(*skel, numBones, pos, composedLocal.data(), tr.data());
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

  base          = seed;
  raw           = seed;
  composedLocal = seed;
  blend.reset(numBones);
  blend.setWeaponBody(hasWeaponBody);
  blend.transitionFrom(seed.data(), numBones, now);
  returnBlend.reset(numBones);
  clearOverlays(true, now);

  active               = true;
  returning            = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  hasShownFrame        = true;
  hasPrevShownFrame    = false;
  hasPrevPostIkFrame   = false;
  lastTick             = now;
  prevShownTick        = 0;
  prevPostIkTick       = 0;
  physicalDeltaActive  = false;
  skeletonDirty        = true;
  preIkBuilt           = false;
  rebuildSkeleton(pos, floorY);
  syncShadowBasePose();
  }

void XsomaPose::capturePrevFrame(uint64_t now) {
  if(hasShownFrame && lastTick < now) {
    prevShown         = base;
    prevShownTick     = lastTick;
    hasPrevShownFrame = true;
    if(isBound()) {
      decomposeWorldToLocal(*skel, pos, tr.data(), numBones, prevPostIk.data());
      prevPostIkTick     = lastTick;
      hasPrevPostIkFrame = true;
      }
    }
  }

void XsomaPose::beginReturnToLayer2B(uint64_t tickCount, bool immediate, uint64_t blendInMs, bool keepOverlays) {
  if(!active)
    return;
  if(!immediate && isBound() && hasShownFrame && skeletonDirty)
    rebuildSkeleton(pos, floorY);

  active               = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  if(immediate || !keepOverlays)
    clearOverlays(true, tickCount);

  if(immediate || !isBound() || !hasShownFrame) {
    returning = false;
    returnBlend.reset(numBones);
    return;
    }

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  decomposeWorldToLocal(*skel, pos, tr.data(), numBones, returnShown.data());
  returnDurationMs  = std::clamp<uint64_t>(blendInMs > 0 ? blendInMs : 180, 120, 300);
  returnSeq.blendIn = returnDurationMs;
  returnSeq.blendOut = 0;
  returnBlend.reset(numBones);
  returnBlend.transitionFrom(returnShown.data(), numBones, now,
                             (hasPrevPostIkFrame && prevPostIkTick < now) ? prevPostIk.data() : nullptr,
                             prevPostIkTick);
  returning       = true;
  returnStartTick = now;
  }

void XsomaPose::evaluateMotionMatch(const MotionMatcher& matcher,
                                    const MotionMatcher::StepResult& step,
                                    uint64_t tickCount,
                                    const Matrix4x4& worldPos) {
  if(!isBound() || !matcher.isBound())
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  capturePrevFrame(now);
  const bool modeSwitched = activeClipDriven;

  pos                  = worldPos;
  floorY               = worldPos.at(3, 1);
  active               = true;
  returning            = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  returnBlend.reset(numBones);

  if(hasShownFrame && (step.switched || modeSwitched)) {
    if(modeSwitched) {
      blend.reset(numBones);
      blend.setWeaponBody(hasWeaponBody);
      }
    blend.transitionFrom(base.data(), numBones, now,
                         hasPrevShownFrame ? prevShown.data() : nullptr,
                         prevShownTick);
    } else if(!hasShownFrame) {
    base = bindSamples;
    blend.reset(numBones);
    blend.setWeaponBody(hasWeaponBody);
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
  composeOverlays(now);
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

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  capturePrevFrame(now);
  const bool modeSwitched = activeClipDriven;

  pos                  = worldPos;
  floorY               = worldPos.at(3, 1);
  active               = true;
  returning            = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  returnBlend.reset(numBones);

  if(hasShownFrame && (switched || modeSwitched)) {
    if(modeSwitched) {
      blend.reset(numBones);
      blend.setWeaponBody(hasWeaponBody);
      }
    blend.transitionFrom(base.data(), numBones, now,
                         hasPrevShownFrame ? prevShown.data() : nullptr,
                         prevShownTick);
    } else if(!hasShownFrame) {
    base = bindSamples;
    blend.reset(numBones);
    blend.setWeaponBody(hasWeaponBody);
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
  composeOverlays(now);
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

void XsomaPose::evaluateXsomaClip(const Animation::Sequence& seq,
                                  const Animation::XsomaClipData& clip,
                                  uint64_t localTimeMs,
                                  bool switched,
                                  uint64_t tickCount,
                                  const Matrix4x4& worldPos,
                                  uint64_t seqOrigin,
                                  const Animation::Sequence* haltSeq,
                                  float haltWeight,
                                  bool cancelVerticalRootMotion) {
  if(!isBound())
    return;
  const auto&  d         = clip.timing;
  const size_t idSize    = clip.xsomaNodeIndex.size();
  const size_t numFrames = d.numFrames;
  if(numFrames == 0 || idSize == 0 || clip.xsomaSamples.size() < numFrames * idSize)
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  capturePrevFrame(now);

  pos                 = worldPos;
  floorY              = worldPos.at(3, 1);
  active              = true;
  returning           = false;
  physicalDeltaActive = false;
  returnBlend.reset(numBones);

  if(!hasShownFrame) {
    base = bindSamples;
    blend.reset(numBones);
    blend.setWeaponBody(hasWeaponBody);
    blend.transitionFrom(base.data(), numBones, now);
    } else if(!activeClipDriven && !blend.hasExternalSeed()) {
    blend.transitionFrom(base.data(), numBones, now,
                         hasPrevShownFrame ? prevShown.data() : nullptr,
                         prevShownTick);
    }

  if(seqOrigin != 0) {
    if(switched && activeClipDriven && activeClipSeq == &seq && activeClipOrigin == seqOrigin)
      ++activeClipDriveGen;
    else if(!activeClipDriven || activeClipSeq != &seq || activeClipOrigin != seqOrigin)
      activeClipDriveGen = seqOrigin;
    activeClipOrigin = seqOrigin;
    } else {
    if(switched || !activeClipDriven || activeClipSeq != &seq)
      ++activeClipDriveGen;
    activeClipOrigin = activeClipDriveGen;
    }
  const uint64_t effectiveOrigin = activeClipDriveGen;
  activeClipSeq    = &seq;
  activeClipDriven = true;

  const bool  loop    = clip.loop;
  const float fpsRate = d.fpsRate > 0.f ? d.fpsRate : 60.f;
  const auto  k       = AnimSample::keys(localTimeMs, fpsRate, loop ? d.loopFrames() : numFrames, loop, seq.reverse);
  const bool  smooth  = d.sparse && AnimSample::enabled();

  const auto* sampleA = &clip.xsomaSamples[k.a * idSize];
  const auto* sampleB = &clip.xsomaSamples[k.b * idSize];
  const auto* before  = (smooth && k.hasBefore) ? &clip.xsomaSamples[k.before * idSize] : nullptr;
  const auto* after   = (smooth && k.hasAfter)  ? &clip.xsomaSamples[k.after  * idSize] : nullptr;
  const auto  w       = smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};

  std::array<uint8_t, MaxBones> keyed{};
  for(size_t b = 0; b < numBones; ++b)
    raw[b] = bindSamples[b];

  for(size_t i = 0; i < idSize; ++i) {
    const size_t idx = clip.xsomaNodeIndex[i];
    if(idx >= numBones)
      continue;
    keyed[idx] = 1;
    if(smooth) {
      raw[idx] = AnimSample::mixWeighted(before != nullptr ? before + i : nullptr,
                                         sampleA[i], sampleB[i],
                                         after != nullptr ? after + i : nullptr, w);
      } else {
      raw[idx] = mix(sampleA[i], sampleB[i], k.t);
      }
    blend.drive(idx, seq, effectiveOrigin, sampleA[i], sampleB[i], fpsRate,
                before != nullptr ? before + i : nullptr,
                after != nullptr ? after + i : nullptr,
                k.t, smooth, clip.blendInMs, clip.blendOutMs);
    }

  for(size_t b = 0; b < numBones; ++b) {
    if(!keyed[b])
      blend.drive(b, seq, effectiveOrigin, bindSamples[b], bindSamples[b], fpsRate,
                  nullptr, nullptr, 0.f, false, clip.blendInMs, clip.blendOutMs);
    }

  blend.apply(raw.data(), base.data(), numBones, now);

  if(haltSeq != nullptr && haltSeq->xsoma != nullptr && haltWeight > 0.f) {
    const auto&  hc     = *haltSeq->xsoma;
    const auto&  hd     = hc.timing;
    const size_t hIdSz  = hc.xsomaNodeIndex.size();
    const size_t hFrms  = hd.numFrames;
    if(hFrms > 0 && hIdSz > 0 && hc.xsomaSamples.size() >= hFrms * hIdSz) {
      const bool  hLoop = hc.loop;
      const float hFps  = hd.fpsRate > 0.f ? hd.fpsRate : 60.f;
      const auto  hk    = AnimSample::keys(now, hFps, hLoop ? hd.loopFrames() : hFrms, hLoop, false);
      const auto* ha    = &hc.xsomaSamples[hk.a * hIdSz];
      const auto* hb    = &hc.xsomaSamples[hk.b * hIdSz];
      const float hw    = quinticEase(haltWeight);
      for(size_t i = 0; i < hIdSz; ++i) {
        const size_t idx = hc.xsomaNodeIndex[i];
        if(idx >= numBones)
          continue;
        base[idx] = mix(base[idx], mix(ha[i], hb[i], hk.t), hw);
        }
      }
    }

  clipRootCancelActive = false;
  clipRootCancelXZ     = false;
  clipRootCancelY      = false;
  clipMotionBoneIdx    = size_t(-1);
  if(d.hasMoveTr || cancelVerticalRootMotion) {
    bool rootMoves = false;
    if(rootBoneIdx < numBones && keyed[rootBoneIdx]) {
      size_t rootCol = size_t(-1);
      for(size_t i = 0; i < idSize; ++i) {
        if(clip.xsomaNodeIndex[i] == rootBoneIdx) {
          rootCol = i;
          break;
          }
        }
      if(rootCol != size_t(-1)) {
        const auto& p0 = clip.xsomaSamples[rootCol].position;
        for(size_t f = 1; f < numFrames; ++f) {
          const auto& pf = clip.xsomaSamples[f * idSize + rootCol].position;
          if(std::fabs(pf.x - p0.x) > 1e-4f || std::fabs(pf.y - p0.y) > 1e-4f || std::fabs(pf.z - p0.z) > 1e-4f) {
            rootMoves = true;
            break;
            }
          }
        }
      }
    if(rootMoves) {
      clipMotionBoneIdx    = rootBoneIdx;
      clipMotionOrigX      = bindSamples[rootBoneIdx].position.x;
      clipMotionOrigY      = bindSamples[rootBoneIdx].position.y;
      clipMotionOrigZ      = bindSamples[rootBoneIdx].position.z;
      clipRootCancelXZ     = d.hasMoveTr;
      clipRootCancelY      = cancelVerticalRootMotion;
      clipRootCancelActive = clipRootCancelXZ || clipRootCancelY;
      } else if(hipsBoneIdx < numBones && keyed[hipsBoneIdx]) {
      size_t hipsCol = size_t(-1);
      for(size_t i = 0; i < idSize; ++i) {
        if(clip.xsomaNodeIndex[i] == hipsBoneIdx) {
          hipsCol = i;
          break;
          }
        }
      const auto& p0 = (hipsCol != size_t(-1))
          ? clip.xsomaSamples[hipsCol].position
          : bindSamples[hipsBoneIdx].position;
      clipMotionBoneIdx    = hipsBoneIdx;
      clipMotionOrigX      = p0.x;
      clipMotionOrigY      = p0.y;
      clipMotionOrigZ      = p0.z;
      clipRootCancelXZ     = d.hasMoveTr;
      clipRootCancelY      = cancelVerticalRootMotion;
      clipRootCancelActive = clipRootCancelXZ || clipRootCancelY;
      }
    }

  lastTick      = now;
  hasShownFrame = true;
  footContacts  = {};
  hasContacts   = false;
  composeOverlays(now);
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

void XsomaPose::importWorldPalette(const Matrix4x4& worldPos,
                                   const Matrix4x4* rigPalette, size_t count,
                                   uint64_t tickCount) {
  if(!isBound() || rigPalette == nullptr || count < numBones)
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(tickCount > 0)
    capturePrevFrame(now);

  pos                  = worldPos;
  floorY               = worldPos.at(3, 1);
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;

  decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, base.data());
  raw = base;
  if(tickCount > 0)
    lastTick = now;
  hasShownFrame = true;
  composeOverlays(now);
  evalFk(*skel, numBones, pos, composedLocal.data(), tr.data());
  skeletonDirty = false;
  preIkBuilt    = true;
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
  Matrix4x4 fkWorld = worldPos;
  if(clipRootCancelActive && clipMotionBoneIdx < numBones) {
    const float cx = clipRootCancelXZ ? (composedLocal[clipMotionBoneIdx].position.x - clipMotionOrigX) : 0.f;
    const float cy = clipRootCancelY  ? (composedLocal[clipMotionBoneIdx].position.y - clipMotionOrigY) : 0.f;
    const float cz = clipRootCancelXZ ? (composedLocal[clipMotionBoneIdx].position.z - clipMotionOrigZ) : 0.f;
    if(std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz) &&
       (std::abs(cx) > 1e-5f || std::abs(cy) > 1e-5f || std::abs(cz) > 1e-5f))
      fkWorld.translate(Vec3(-cx, -cy, -cz));
    }
  evalFk(*skel, numBones, fkWorld, composedLocal.data(), tr.data());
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
  if((!isActive() && !hasActiveOverlays()) || !isBound() || srcAfter == nullptr || srcCount < shadowCount) {
    physicalDeltaActive = false;
    return false;
    }
  if(isActive() && skeletonDirty)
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
  if(now >= returnStartTick + returnDurationMs) {
    returning = false;
    returnBlend.reset(numBones);
    return false;
    }

  decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, returnRaw.data());
  for(size_t b = 0; b < numBones; ++b)
    returnBlend.drive(b, returnSeq, returnStartTick, returnRaw[b], returnRaw[b], 60.f);
  const bool stillBlending = returnBlend.apply(returnRaw.data(), returnShown.data(), numBones, now);
  evalFk(*skel, numBones, worldPos, returnShown.data(), rigPalette);
  rig->applyTwistsOnly(rigPalette, count);
  if(!stillBlending) {
    returning = false;
    returnBlend.reset(numBones);
    }
  return true;
  }

bool XsomaPose::sampleShadowPose(const RenderRig& rig,
                                 const Skeleton& xsomaSkel,
                                 const Skeleton& shadowSkel,
                                 const Animation::XsomaClipData& clip,
                                 float at, bool cancelRootMotion,
                                 Matrix4x4* outShadowTr, size_t outCount) {
  const size_t rigCount = std::min(xsomaSkel.nodes.size(), MaxBones);
  const size_t srcCount = std::min(shadowSkel.nodes.size(), MaxShadowBones);
  if(rigCount == 0 || srcCount == 0 || rig.bones() > rigCount || outShadowTr == nullptr || outCount < srcCount)
    return false;

  const auto&  d      = clip.timing;
  const size_t idSize = clip.xsomaNodeIndex.size();
  if(d.numFrames == 0 || idSize == 0 || clip.xsomaSamples.size() < size_t(d.numFrames) * idSize)
    return false;

  std::array<asset::AnimationSample, MaxBones> localSamples{};
  for(size_t b = 0; b < rigCount; ++b)
    localSamples[b] = sampleFromLocalMatrix(xsomaSkel.nodes[b].tr);

  const float  f  = std::clamp(at, 0.f, 1.f) * float(d.numFrames - 1);
  const size_t fa = std::min(size_t(f), size_t(d.numFrames - 1));
  const size_t fb = std::min(fa + 1, size_t(d.numFrames - 1));
  const float  a  = f - float(fa);
  for(size_t c = 0; c < idSize; ++c) {
    const size_t idx = clip.xsomaNodeIndex[c];
    if(idx < rigCount)
      localSamples[idx] = mix(clip.xsomaSamples[fa * idSize + c], clip.xsomaSamples[fb * idSize + c], a);
    }

  Matrix4x4 fkWorld = Matrix4x4::mkIdentity();
  if(cancelRootMotion) {
    size_t rootIdx = xsomaSkel.findRole(BoneRole::Root);
    if(rootIdx >= rigCount)
      rootIdx = xsomaSkel.findNode("Root");
    if(rootIdx >= rigCount && !xsomaSkel.rootNodes.empty())
      rootIdx = xsomaSkel.rootNodes[0];
    size_t hipsIdx = xsomaSkel.findNode("Hips");
    if(hipsIdx >= rigCount)
      hipsIdx = xsomaSkel.findRole(BoneRole::Pelvis);

    size_t rootCol = size_t(-1);
    size_t hipsCol = size_t(-1);
    for(size_t c = 0; c < idSize; ++c) {
      if(clip.xsomaNodeIndex[c] == rootIdx)
        rootCol = c;
      if(clip.xsomaNodeIndex[c] == hipsIdx)
        hipsCol = c;
      }

    bool rootMoves = false;
    if(rootCol != size_t(-1)) {
      const auto& p0 = clip.xsomaSamples[rootCol].position;
      for(size_t fr = 1; fr < d.numFrames; ++fr) {
        const auto& pf = clip.xsomaSamples[fr * idSize + rootCol].position;
        if(std::fabs(pf.x - p0.x) > 1e-4f || std::fabs(pf.y - p0.y) > 1e-4f || std::fabs(pf.z - p0.z) > 1e-4f) {
          rootMoves = true;
          break;
          }
        }
      }

    if(rootMoves && rootIdx < rigCount) {
      const auto& p0 = clip.xsomaSamples[rootCol].position;
      fkWorld.translate(Vec3(-(localSamples[rootIdx].position.x - p0.x), 0.f, -(localSamples[rootIdx].position.z - p0.z)));
      } else if(d.hasMoveTr && hipsCol != size_t(-1) && hipsIdx < rigCount) {
      const auto& p0 = clip.xsomaSamples[hipsCol].position;
      fkWorld.translate(Vec3(-(localSamples[hipsIdx].position.x - p0.x), 0.f, -(localSamples[hipsIdx].position.z - p0.z)));
      }
    }

  std::array<Matrix4x4, MaxBones> rigWorld{};
  evalFk(xsomaSkel, rigCount, fkWorld, localSamples.data(), rigWorld.data());
  rig.applyTwistsOnly(rigWorld.data(), rigCount);

  return rig.syncSourceFromRig(Matrix4x4::mkIdentity(), rigWorld.data(), rigCount,
                               shadowSkel, outShadowTr, srcCount);
  }

bool XsomaPose::sampleRelative(const RenderRig& rig,
                               const Skeleton& xsomaSkel,
                               const Skeleton& shadowSkel,
                               const Animation::XsomaClipData& clip,
                               float at, size_t from, size_t to,
                               Matrix4x4& out,
                               bool cancelRootMotion) {
  const size_t srcCount = std::min(shadowSkel.nodes.size(), MaxShadowBones);
  if(srcCount == 0 || (from >= srcCount && from != size_t(-1)) || to >= srcCount)
    return false;

  bool isAncestorOrModel = (from == size_t(-1));
  if(!isAncestorOrModel) {
    for(size_t n = to; n < srcCount; n = shadowSkel.nodes[n].parent) {
      if(n == from) {
        isAncestorOrModel = true;
        break;
        }
      if(shadowSkel.nodes[n].parent >= srcCount)
        break;
      }
    }
  if(!isAncestorOrModel)
    return false;

  std::array<Matrix4x4, MaxShadowBones> srcWorld{};
  if(!sampleShadowPose(rig, xsomaSkel, shadowSkel, clip, at, cancelRootMotion, srcWorld.data(), srcCount))
    return false;

  if(from == size_t(-1)) {
    out = srcWorld[to];
    } else {
    Matrix4x4 invFrom = srcWorld[from];
    invFrom.inverse();
    out = invFrom * srcWorld[to];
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
