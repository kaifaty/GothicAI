#include "pose_internal.h"

#include "skeleton.h"
#include "animationsolver.h"
#include "animmath.h"
#include "animsample.h"
#include "ikmath.h"
#include "xsoma_sidecar.h"

#include <algorithm>
#include <bit>
#include <cstddef>

#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

using namespace Tempest;

void Pose::flushSkeleton() {
  if(!skeletonDirty)
    return;
  skeletonDirty = false;
  mkSkeleton(pos);
  }

void Pose::endSkeletonBatch() {
  deferSkeleton = false;
  if(!skeletonDirty)
    return;
  skeletonDirty = false;
  mkSkeleton(pos);
  }

void Pose::releaseSamples() {
  if(samplePins && !samplePins->empty() && blend)
    blend->clearSampleReferences();
  samplePins.reset();
  }

Pose::SampleState Pose::prepareSamples(const AnimationSolver* solver) {
  // Only a pose being evaluated keeps tracks alive. Logical layers need just the index.
  size_t kept = 0;
  auto retain = [&](const Animation::Sequence* seq) {
    if(seq==nullptr || (useXsomaSidecars && seq->xsoma) || !seq->data || !seq->data->streamed())
      return true;
    auto& pins = samplePins.ensure();
    const auto* data = seq->data.get();
    for(size_t i=0; i<pins.size(); ++i) {
      if(pins[i].data!=data)
        continue;
      if(i>kept)
        std::swap(pins[i],pins[kept]);
      if(i>=kept)
        ++kept;
      return true;
      }
    auto lease = data->acquire();
    if(!lease)
      return false;
    pins.push_back({data,std::move(lease)});
    if(kept+1<pins.size())
      std::swap(pins.back(),pins[kept]);
    ++kept;
    return true;
    };
  SampleState state;
  for(auto& layer:lay) {
    const auto* seq = layer.sampleSequence();
    if(retain(seq))
      continue;
    const bool failed = seq->data->failed();
    state.retry |= !failed;
    state.fallback |= failed || seq->data->budgetBlocked();
    }
  if(!state.retry) {
    retain(haltSeq);
    for(auto& layer:lay)
      if(isTransitionSeq(layer.seq))
        retain(solver ? solver->solveNext(*layer.seq) : layer.seq->nextPtr);
    }
  if(samplePins && kept<samplePins->size()) {
    if(blend)
      blend->clearSampleReferences();
    samplePins->resize(kept);
    }
  return state;
  }

const Animation::SampleLease* Pose::pinnedSamples(const Animation::AnimData& data) const {
  if(samplePins)
    for(const auto& pin:*samplePins)
      if(pin.data==&data)
        return &pin.lease;
  return nullptr;
  }

Animation::SampleLease Pose::samplesFor(const Animation::AnimData& data) const {
  if(const auto* pin = pinnedSamples(data))
    return *pin;
  return data.acquire();
  }

bool Pose::update(uint64_t tickCount, bool force, const AnimationSolver* solver) {
  sampledLayers = false;
  if(stopUntil!=0 && tickCount>=stopUntil)
    endHitStop();
  const bool physActive = hasRagdollPose();
  const bool physRet    = isRagdollBlending();
  if(lay.size()==0) {
    const bool ret = needToUpdate || physActive || physRet;
    const bool make = ret || skeletonDirty || lastUpdate==0;
    if(physRet)
      lastUpdate = tickCount;
    if(make) {
      if(deferSkeleton && !physActive && !physRet) {
        skeletonDirty = true;
        } else {
        skeletonDirty = false;
        mkSkeleton(pos);
        }
      }
    needToUpdate = false;
    pendingLayerPose = false;
    blendingLayerPose = false;
    lastUpdate   = tickCount;
    return ret;
    }

  bool needMkSkeleton = false;
  const bool sample = lastUpdate!=tickCount || force;
  const auto tracks = sample ? prepareSamples(solver) : SampleState{};
  if(tracks.retry && !tracks.fallback) {
    // SFX and PFX already consumed this interval. Keep the whole previous pose and
    // evaluate all layers at their live phase once the missing tracks arrive.
    lastUpdate = tickCount;
    needMkSkeleton = needToUpdate; // move the held local bones with the actor
    needToUpdate = pendingLayerPose = true;
    } else if(sample) {
    bool hasDynamicFrame = false;
    bool complete = !tracks.retry && !tracks.fallback;
    bool sampled = false;
    rootNow = RootDriver();
    if(tracks.fallback) {
      // An unavailable track must not freeze other layers or mask a lower layer.
      // Invalidate it first, then let every available driver reclaim its bones.
      for(const auto& layer:lay) {
        const auto& d = seqData(layer.sampleSequence());
        if(!d.streamed() || pinnedSamples(d))
          continue;
        for(const auto idx:d.nodeIndex)
          if(idx<numBones && bones.hasSamples[idx]!=S_None) {
            bones.hasSamples[idx] = S_None;
            needMkSkeleton = true;
            }
        }
      }
    const bool sampleStill = needToUpdate || needMkSkeleton;
    const bool singleLayer = lay.size()==1 && !physRet;
    if(!singleLayer && blend && blend.prepared)
      blend->clearSteadySingleLayer();
    const Animation::Sequence* singleSeq    = nullptr;
    uint64_t                   singleOrigin = 0;
    bool                       singleSampled = false;
    for(auto& i:lay) {
      const auto* seq = i.sampleSequence();

      auto&        d         = seqData(seq);
      const size_t numFrames = d.numFrames;
      if(tracks.fallback && d.streamed() && !pinnedSamples(d))
        continue;
      if(numFrames==1 && !sampleStill)
        continue; //mobsi

      const bool isXsoma = useXsomaSidecars && seq->xsoma!=nullptr;
      const bool skipBlendDrive = singleLayer && !isXsoma && blend && blend.prepared && blend->isSteadySingleLayer(seq,i.sOrigin,tickCount);
      const bool frameChanged = updateFrame(*seq,i.bs,i.sAnim,i.sOrigin,layerTime(i,tickCount),skipBlendDrive);
      // A timing update alone or a track outside this skeleton writes no bones.
      complete &= frameChanged && !isXsoma &&
                  std::any_of(d.nodeIndex.begin(),d.nodeIndex.end(),[this](auto idx) { return idx<numBones; });
      sampled |= frameChanged;
      needMkSkeleton |= frameChanged;
      if(numFrames>1 && frameChanged)
        hasDynamicFrame = true;
      if(singleLayer && frameChanged && !isXsoma) {
        singleSeq     = seq;
        singleOrigin  = i.sOrigin;
        singleSampled = true;
        }
      }
    if(tracks.fallback && skeleton && !skeleton->rootNodes.empty()) {
      const auto root = skeleton->rootNodes.front();
      if(root<numBones && bones.hasSamples[root]==S_None) {
        rootShown = RootDriver();
        rootShift = rootCarry = Vec3();
        }
      }
    const bool rootChanged = settleRootShift(tickCount);
    needMkSkeleton |= rootChanged;
    // The physical return already owns the transition from the shown pose. A second ordinary
    // offset underneath it would change its target, and is not part of the legacy pose save.
    blendingLayerPose = false;
    if(physRet) {
      if(numBones>0)
        std::copy_n(bones.raw,numBones,bones.base);
      } else {
      if(blend && blend.prepared)
        blendingLayerPose = blend->apply(bones.raw,bones.base,numBones,tickCount);
      }
    if(singleSampled && !blendingLayerPose && blend && blend.prepared)
      blend->markSteadySingleLayer(singleSeq,singleOrigin);
    needMkSkeleton |= blendingLayerPose;
    const bool haltChanged = applyHalt(tickCount);
    sampledLayers = sampled && complete && (!haltSeq || haltK<=0.f || haltChanged);
    needMkSkeleton |= haltChanged;
    lastUpdate   = tickCount;
    needToUpdate = tracks.retry || hasDynamicFrame || rootChanged || blendingLayerPose || haltChanged;
    pendingLayerPose = tracks.retry;
    }

  if(needMkSkeleton || skeletonDirty || force || physActive || physRet) {
    if(deferSkeleton && !physActive && !physRet) {
      skeletonDirty = true;
      return true;
      }
    skeletonDirty = false;
    mkSkeleton(pos);
    return true;
    }
  return false;
  }

bool Pose::updateFrame(const Animation::Sequence &s, BodyState bs, uint64_t sTime, uint64_t sOrigin, uint64_t now,
                       bool skipBlendDrive) {
  if(useXsomaSidecars && s.xsoma!=nullptr) {
    const auto& d = s.xsoma->timing;
    if(d.numFrames==0)
      return false;
    if(s.xsoma->layerMask==Animation::XsomaClipData::LayerMask::FullBody) {
      const uint64_t localMs = now-sTime;
      const bool     loop    = s.xsoma->loop;
      const auto     k       = AnimSample::keys(localMs,d.fpsRate,loop ? d.loopFrames() : d.numFrames,loop,s.reverse);
      rootNow.seq    = &s;
      rootNow.origin = sOrigin;
      rootNow.shift  = Vec3();
      if(d.sparse && AnimSample::enabled() && !d.tr.empty()) {
        auto key = [&](size_t frame, int cycles) {
          const auto p = frame<d.tr.size() ? d.tr[frame] : d.moveTr;
          return asset::Vec3(d.translate.x+p.x+d.moveTr.x*float(cycles),
                             d.translate.y+p.y,
                             d.translate.z+p.z+d.moveTr.z*float(cycles));
          };
        const auto p0 = key(k.before,k.cycBefore), p3 = key(k.after,k.cycAfter);
        const auto off = AnimSample::offLine(k.hasBefore ? &p0 : nullptr,key(k.a,0),key(k.b,k.cycB),
                                             k.hasAfter ? &p3 : nullptr,k.t);
        rootNow.shift = Vec3(off.x,0,off.z);
        }
      }
    return true;
    }
  auto&        d         = *s.data;
  const size_t idSize    = d.nodeIndex.size();
  const size_t numFrames = d.numFrames;
  const auto lease = samplesFor(d);
  const auto samples = lease.samples;
  if(!lease || numFrames==0 || idSize==0 || samples.size()!=numFrames*idSize)
    return false; // error

  now = now-sTime;

  // a loop that carries the body ends on its next cycle's first frame: that frame is not played twice
  const bool  loop    = s.animCls==Animation::Loop;
  const float fpsRate = d.fpsRate;
  const auto  k       = AnimSample::keys(now,fpsRate,loop ? d.loopFrames() : numFrames,loop,s.reverse);
  // a clip with fewer keys than its source goes on a curve through them (animsample.h), the others on a line
  const bool  smooth  = d.sparse && AnimSample::enabled();

  auto* sampleA = &samples[k.a*idSize];
  auto* sampleB = &samples[k.b*idSize];
  auto* before  = smooth && k.hasBefore ? &samples[k.before*idSize] : nullptr;
  auto* after   = smooth && k.hasAfter  ? &samples[k.after *idSize] : nullptr;

  const size_t root = (skeleton!=nullptr && !skeleton->rootNodes.empty()) ? skeleton->rootNodes[0] : 0;
  const auto   w    = smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};

  auto applyRoot = [&](size_t i, size_t idx, asset::AnimationSample& smp) {
    if(i==0) {
      if(bs==BS_CLIMB || bs==BS_SWIM || bs==BS_DIVE || bs==BS_JUMP)
        smp.position.y = trY;
      }
    if(idx==root) {
      rootNow.seq    = &s;
      rootNow.origin = sOrigin;
      rootNow.shift  = Vec3();
      if(s.reloadAnim && i==0) {
        const float sway = 1.f-(archery ? archery->walk.blendWeight() : 0.f);
        rootNow.shift = Vec3((smp.position.x-d.translate.x)*sway,0,(smp.position.z-d.translate.z)*sway);
        }
      else if(smooth && i==0) {
        // The body travels along the straight line between the root's keys (Animation::Sequence::translateXZ),
        // the legs are on the curve: the root of the pose is as far off the body as its curve is off that line,
        // or a planted foot would slide by it. A loop's keys of the next cycle are one travel further on
        auto key = [&](size_t frame, int cycles) {
          auto p = samples[frame*idSize].position;
          p.x += d.moveTr.x*float(cycles);
          p.z += d.moveTr.z*float(cycles);
          return p;
          };
        const auto pb = key(k.b,k.cycB);
        const auto p0 = key(k.before,k.cycBefore), p3 = key(k.after,k.cycAfter);
        const auto off = AnimSample::offLine(k.hasBefore ? &p0 : nullptr,sampleA[0].position,pb,
                                             k.hasAfter ? &p3 : nullptr,k.t);
        rootNow.shift = Vec3(off.x,0,off.z);
        }
      }
    };

  // Process bone 0 once (handles BS_* trY override and i==0 root shift).
  {
    const size_t idx0 = d.nodeIndex[0];
    if(idx0 < numBones) {
      auto smp = smooth ? AnimSample::mixWeighted(before,sampleA[0],sampleB[0],after,w)
                        : mix(sampleA[0],sampleB[0],k.t);
      applyRoot(0, idx0, smp);
      bones.hasSamples[idx0] = S_Valid;
      bones.raw       [idx0] = smp;
      if(!skipBlendDrive)
        ensureBlend().drive(idx0,s,sOrigin,sampleA[0],sampleB[0],fpsRate,before,after,k.t,smooth);
      }
  }

  const auto* nodeIdx = d.nodeIndex.data();
  auto storeTail = [&](auto&& sampleAt) {
    if(skipBlendDrive) {
      for(size_t i=1; i<idSize; ++i) {
        const size_t idx = nodeIdx[i];
        if(idx>=numBones)
          continue;
        auto smp = sampleAt(i);
        if(idx==root) {
          rootNow.seq    = &s;
          rootNow.origin = sOrigin;
          rootNow.shift  = Vec3();
          }
        bones.hasSamples[idx] = S_Valid;
        bones.raw       [idx] = smp;
        }
      } else {
      AnimBlend* b = (blend && blend.prepared) ? blend.get() : nullptr;
      for(size_t i=1; i<idSize; ++i) {
        const size_t idx = nodeIdx[i];
        if(idx>=numBones)
          continue;
        auto smp = sampleAt(i);
        if(idx==root) {
          rootNow.seq    = &s;
          rootNow.origin = sOrigin;
          rootNow.shift  = Vec3();
          }
        bones.hasSamples[idx] = S_Valid;
        bones.raw       [idx] = smp;
        if(!b)
          b = &ensureBlend();
        b->drive(idx,s,sOrigin,sampleA[i],sampleB[i],fpsRate,
                 before!=nullptr ? before+i : nullptr,after!=nullptr ? after+i : nullptr,k.t,smooth);
        }
      }
    };

  if(smooth) {
    if(w.isZero) {
      storeTail([&](size_t i) {
        asset::AnimationSample r;
        r.position = sampleA[i].position;
        const auto& q = sampleA[i].rotation;
        r.rotation = AnimSample::detail::normalizeQuat(q.w,q.x,q.y,q.z,q);
        return r;
        });
      } else if(before!=nullptr && after!=nullptr) {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<true,true>(before+i,sampleA[i],sampleB[i],after+i,w);
        });
      } else if(before!=nullptr) {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<true,false>(before+i,sampleA[i],sampleB[i],nullptr,w);
        });
      } else if(after!=nullptr) {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<false,true>(nullptr,sampleA[i],sampleB[i],after+i,w);
        });
      } else {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<false,false>(nullptr,sampleA[i],sampleB[i],nullptr,w);
        });
      }
    } else if(k.t==0.f) {
    storeTail([&](size_t i) { return sampleA[i]; });
    } else {
    const float t = k.t;
    storeTail([&](size_t i) { return mix(sampleA[i],sampleB[i],t); });
    }
  return true;
  }

bool Pose::settleRootShift(uint64_t now) {
  if(rootNow.seq==nullptr)
    return false; // nothing sampled the root this frame: what is shown stays
  if(rootNow.seq!=rootShown.seq || rootNow.origin!=rootShown.origin) {
    // another animation has the root: the shift shown goes over to the new one's without a jump
    rootCarry      = rootShift-rootNow.shift;
    rootCarryStart = now;
    }
  rootShown = rootNow;
  Vec3 shift = rootNow.shift;
  if(rootCarry!=Vec3()) {
    static const float CarryTime = 150.f; // ms: AnimBlend's shortest switch
    const float t = now>rootCarryStart ? float(now-rootCarryStart)/CarryTime : 0.f;
    if(t>=1.f)
      rootCarry = Vec3(); else
      shift += rootCarry*(1.f-t*t*(3.f-2.f*t));
    }
  const bool changed = shift!=rootShift;
  rootShift = shift;
  return changed;
  }

void Pose::mkSkeleton(const Tempest::Matrix4x4& mt) {
  mkSkeleton(mt,mt.at(3,1));
  }

void Pose::mkSkeleton(const Tempest::Matrix4x4& mt, float ikFloorY) {
  if(skeleton==nullptr)
    return;
  ++trRevision;
  Matrix4x4 m = mt;
  m.translate(mkBaseTranslation());
  if(skeleton->ordered)
    implMkSkeleton(m); else
    implMkSkeleton(m,size_t(-1));
  if(archery) {
    auto& a = *archery;
    if(a.walk.needsApply())
      a.walk.apply(bones.tr,numBones,bones.base,m);
    if(groundIk && groundIk->lean.hasOffset())
      groundIk->lean.apply(bones.tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)));
    const Vec3 aimPelvisOff = a.aim.pelvisOffset();
    if(groundIk && groundIk->ik.isValid())
      groundIk->ik.apply(bones.tr,numBones,ikFloorY,aimPelvisOff,&a.walk);
    else if(IkMath::length(aimPelvisOff)>0.f)
      FootIk::applyBodyOffsetOnly(skeleton,bones.tr,numBones,ikFloorY,aimPelvisOff,&a.walk);
    if(a.walk.needsApply())
      a.walk.captureFeet(bones.tr,numBones);
    if(a.bowDraw.needsHold())
      a.bowDraw.hold(bones.tr,numBones,mt);
    if(a.aim.needsApply())
      a.aim.apply(bones.tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)),
                  Vec3(mt.at(2,0),0,mt.at(2,2)));
    if(a.bowDraw.needsApply())
      a.bowDraw.apply(bones.tr,numBones);
    if(a.qhand.weight()>0.f)
      a.qhand.apply(bones.tr,numBones);
    if(reactionIk) {
      if(!reactionIk->gaze.isIdle())
        reactionIk->gaze.apply(bones.tr,numBones);
      if(reactionIk->flinch.isActive())
        reactionIk->flinch.apply(bones.tr,numBones);
      if(reactionIk->reach.needsApply())
        reactionIk->reach.apply(bones.tr,numBones);
      }
    if(ragdoll) {
      if(!ragdoll->physical.empty())
        applyRagdollPose();
      else if(ragdoll->physicalReturning)
        applyRagdollReturn();
      }
    if(a.aim.needsFinish())
      a.aim.finish(bones.tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)),
                   Vec3(mt.at(2,0),0,mt.at(2,2)),a.bowDraw.seenOnly());
    } else {
    if(groundIk) {
      if(groundIk->lean.hasOffset())
        groundIk->lean.apply(bones.tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)));
      if(groundIk->ik.isValid())
        groundIk->ik.apply(bones.tr,numBones,ikFloorY,Vec3(),nullptr);
      }
    if(reactionIk) {
      if(!reactionIk->gaze.isIdle())
        reactionIk->gaze.apply(bones.tr,numBones);
      if(reactionIk->flinch.isActive())
        reactionIk->flinch.apply(bones.tr,numBones);
      if(reactionIk->reach.needsApply())
        reactionIk->reach.apply(bones.tr,numBones);
      }
    if(ragdoll) {
      if(!ragdoll->physical.empty())
        applyRagdollPose();
      else if(ragdoll->physicalReturning)
        applyRagdollReturn();
      }
    }
  }

static inline void mulAffineDirect(Matrix4x4& dst, const Matrix4x4& a, const Matrix4x4& b) {
  const float* ap = a.data();
  const float* bp = b.data();
#if defined(__SSE2__)
  const __m128 a0 = _mm_loadu_ps(ap + 0);
  const __m128 a1 = _mm_loadu_ps(ap + 4);
  const __m128 a2 = _mm_loadu_ps(ap + 8);
  const __m128 a3 = _mm_loadu_ps(ap + 12);
  const __m128 maskXYZ = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
  auto mulCol = [&](float b0, float b1, float b2) -> __m128 {
    __m128 r = _mm_add_ps(_mm_mul_ps(a0, _mm_set1_ps(b0)), _mm_mul_ps(a1, _mm_set1_ps(b1)));
    r = _mm_add_ps(r, _mm_mul_ps(a2, _mm_set1_ps(b2)));
    return _mm_and_ps(r, maskXYZ);
    };
  const __m128 c0 = mulCol(bp[0],  bp[1],  bp[2]);
  const __m128 c1 = mulCol(bp[4],  bp[5],  bp[6]);
  const __m128 c2 = mulCol(bp[8],  bp[9],  bp[10]);
  const __m128 c3 = _mm_add_ps(mulCol(bp[12], bp[13], bp[14]), a3);
  _mm_storeu_ps(dst[0], c0);
  _mm_storeu_ps(dst[1], c1);
  _mm_storeu_ps(dst[2], c2);
  _mm_storeu_ps(dst[3], c3);
#elif defined(__ARM_NEON)
  const float32x4_t a0 = vld1q_f32(ap + 0);
  const float32x4_t a1 = vld1q_f32(ap + 4);
  const float32x4_t a2 = vld1q_f32(ap + 8);
  const float32x4_t a3 = vld1q_f32(ap + 12);
  const uint32x4_t  maskXYZ = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u};
  auto mulCol = [&](float b0, float b1, float b2) -> float32x4_t {
    float32x4_t r = vaddq_f32(vmulq_f32(a0, vdupq_n_f32(b0)), vmulq_f32(a1, vdupq_n_f32(b1)));
    r = vaddq_f32(r, vmulq_f32(a2, vdupq_n_f32(b2)));
    return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(r), maskXYZ));
    };
  const float32x4_t c0 = mulCol(bp[0],  bp[1],  bp[2]);
  const float32x4_t c1 = mulCol(bp[4],  bp[5],  bp[6]);
  const float32x4_t c2 = mulCol(bp[8],  bp[9],  bp[10]);
  const float32x4_t c3 = vaddq_f32(mulCol(bp[12], bp[13], bp[14]), a3);
  vst1q_f32(dst[0], c0);
  vst1q_f32(dst[1], c1);
  vst1q_f32(dst[2], c2);
  vst1q_f32(dst[3], c3);
#else
  for(size_t col=0; col<3; ++col) {
    float* out = dst[col];
    const float b0 = bp[col*4+0], b1 = bp[col*4+1], b2 = bp[col*4+2];
    out[0] = (ap[0]*b0 + ap[4]*b1) + ap[8]*b2;
    out[1] = (ap[1]*b0 + ap[5]*b1) + ap[9]*b2;
    out[2] = (ap[2]*b0 + ap[6]*b1) + ap[10]*b2;
    out[3] = 0.f;
    }
  float* out3 = dst[3];
  const float bx = bp[12], by = bp[13], bz = bp[14];
  out3[0] = ((ap[0]*bx + ap[4]*by) + ap[8]*bz)  + ap[12];
  out3[1] = ((ap[1]*bx + ap[5]*by) + ap[9]*bz)  + ap[13];
  out3[2] = ((ap[2]*bx + ap[6]*by) + ap[10]*bz) + ap[14];
  out3[3] = 1.f;
#endif
  }

static void mulAffine(Matrix4x4& dst, const Matrix4x4& a, const Matrix4x4& b) {
  if(!isAffineMat(a) || !isAffineMat(b)) {
    dst = a*b;
    return;
    }
  mulAffineDirect(dst,a,b);
  }

void Pose::implMkSkeleton(const Matrix4x4 &mt) {
  if(skeleton==nullptr)
    return;
  auto& nodes      = skeleton->nodes;
  auto  BIP01_HEAD = skeleton->BIP01_HEAD;
  const bool hasHeadRot = (headRotX!=0 || headRotY!=0);
  const bool affine     = skeleton->nodesAffine && isAffineMat(mt);
  const size_t nNodes   = nodes.size();
  const size_t trLimit  = bones.count;
  if(affine) {
    for(size_t i=0; i<nNodes; ++i) {
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<trLimit ? bones.tr[parent] : mt;
      if(bones.hasSamples[i])
        mulSampleDirect(bones.tr[i],parentMat,bones.base[i]); else
        mulAffineDirect(bones.tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& m = bones.tr[i];
        m.rotateOY(headRotY);
        m.rotateOX(headRotX);
        }
      }
    } else {
    for(size_t i=0; i<nNodes; ++i) {
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<trLimit ? bones.tr[parent] : mt;
      if(bones.hasSamples[i])
        mulSample(bones.tr[i],parentMat,bones.base[i]); else
        mulAffine(bones.tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& m = bones.tr[i];
        m.rotateOY(headRotY);
        m.rotateOX(headRotX);
        }
      }
    }
  }

void Pose::implMkSkeleton(const Tempest::Matrix4x4 &mt, size_t parent) {
  if(skeleton==nullptr)
    return;
  auto& nodes = skeleton->nodes;
  for(size_t i=0;i<nodes.size();++i){
    if(nodes[i].parent!=parent)
      continue;
    if(bones.hasSamples[i])
      mulSample(bones.tr[i],mt,bones.base[i]); else
      mulAffine(bones.tr[i],mt,nodes[i].tr);
    implMkSkeleton(bones.tr[i],i);
    }
  }

void Pose::prepareFootIkCapture() {
  if(!skeletonDirty || skeleton==nullptr)
    return;
  if(!groundIk) {
    if(!isFootIkValid())
      return;
    ensureGroundIk();
    }
  auto& ik = groundIk->ik;
  if(!ik.isValid())
    return;
  const uint64_t mask = ik.legAncestorMask();
  if(mask==0 || numBones>64 || !skeleton->ordered ||
     (archery && archery->walk.needsApply()) || groundIk->lean.hasOffset() || hasRagdollPose() || isRagdollBlending()) {
    flushSkeleton();
    return;
    }
  Matrix4x4 m = pos;
  m.translate(mkBaseTranslation());
  const auto& nodes      = skeleton->nodes;
  const auto  BIP01_HEAD = skeleton->BIP01_HEAD;
  const bool  hasHeadRot = (headRotX!=0 || headRotY!=0);
  const bool  affine     = skeleton->nodesAffine && isAffineMat(m);
  const size_t trLimit   = bones.count;
  uint64_t    bits       = mask;
  if(affine) {
    while(bits!=0) {
      const size_t i = size_t(std::countr_zero(bits));
      bits &= bits - 1;
      if(i>=nodes.size())
        break;
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<trLimit ? bones.tr[parent] : m;
      if(bones.hasSamples[i])
        mulSampleDirect(bones.tr[i],parentMat,bones.base[i]); else
        mulAffineDirect(bones.tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& hm = bones.tr[i];
        hm.rotateOY(headRotY);
        hm.rotateOX(headRotX);
        }
      }
    } else {
    while(bits!=0) {
      const size_t i = size_t(std::countr_zero(bits));
      bits &= bits - 1;
      if(i>=nodes.size())
        break;
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<trLimit ? bones.tr[parent] : m;
      if(bones.hasSamples[i])
        mulSample(bones.tr[i],parentMat,bones.base[i]); else
        mulAffine(bones.tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& hm = bones.tr[i];
        hm.rotateOY(headRotY);
        hm.rotateOX(headRotX);
        }
      }
    }
  ik.capture(bones.tr, numBones);
  }

void Pose::setObjectMatrix(const Tempest::Matrix4x4& obj, bool sync) {
  if(pos==obj)
    return;
  pos = obj;
  if(sync)
    mkSkeleton(pos); else
    needToUpdate = true;
  }

const Tempest::Matrix4x4 Pose::rootNode() const {
  if(skeleton==nullptr)
    return Matrix4x4::mkIdentity();
  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];

  const auto& nodes = skeleton->nodes;
  if(id>=nodes.size())
    return Matrix4x4::mkIdentity();

  auto ret = (id<bones.count && bones.hasSamples[id]) ? mkMatrix(bones.base[id]) : nodes[id].tr;
  return ret;
  }

const Matrix4x4 Pose::rootBone() const {
  if(skeleton==nullptr)
    return Matrix4x4::mkIdentity();
  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];
  if(id>=bones.count)
    return Matrix4x4::mkIdentity();
  return bones.tr[id];
  }

const Tempest::Matrix4x4& Pose::bone(size_t id) const {
  if(id>=bones.count) {
    static const Matrix4x4 identity = Matrix4x4::mkIdentity();
    return identity;
    }
  return bones.tr[id];
  }

size_t Pose::boneCount() const {
  return std::min(numBones,bones.count);
  }

size_t Pose::findNode(std::string_view b) const {
  if(skeleton!=nullptr)
    return skeleton->findNode(b);
  return size_t(-1);
  }

void Pose::setHeadRotation(float dx, float dz) {
  headRotX = dx;
  headRotY = dz;
  }

void Pose::setHalt(const Animation::Sequence* stand, float weight) {
  haltSeq = weight>0.f ? stand : nullptr;
  haltK   = haltSeq!=nullptr ? std::min(weight,1.f) : 0.f;
  }

bool Pose::applyHalt(uint64_t now) {
  if(haltSeq==nullptr || (useXsomaSidecars && haltSeq->xsoma!=nullptr) || haltSeq->data==nullptr || !(haltK>0.f))
    return false;
  auto&        d      = *haltSeq->data;
  const size_t idSize = d.nodeIndex.size();
  const auto lease = samplesFor(d);
  if(!lease || d.numFrames==0 || idSize==0 || lease.samples.size()<size_t(d.numFrames)*idSize)
    return false;
  // the stand plays its own time under the weight: the body breathes
  const bool  loop = haltSeq->animCls==Animation::Loop;
  const auto  k    = AnimSample::keys(now,d.fpsRate,loop ? d.loopFrames() : d.numFrames,loop,false);
  const auto* a    = &lease.samples[k.a*idSize];
  const auto* b    = &lease.samples[k.b*idSize];
  const float w    = haltK*haltK*(3.f-2.f*haltK);
  for(size_t i=0; i<idSize; ++i) {
    const size_t idx = d.nodeIndex[i];
    if(idx>=numBones || idx>=bones.count || bones.hasSamples[idx]!=S_Valid)
      continue;
    bones.base[idx] = mix(bones.base[idx],mix(a[i],b[i],k.t),w);
    }
  return true;
  }

Vec3 Pose::mkBaseTranslation() {
  if(numBones==0)
    return Vec3();

  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];

  float bx = 0.f, by = 0.f, bz = 0.f;
  const auto& nodes = skeleton->nodes;
  if(id<nodes.size()) {
    if(id<bones.count && bones.hasSamples[id]) {
      bx = bones.base[id].position.x;
      by = bones.base[id].position.y;
      bz = bones.base[id].position.z;
      } else {
      bx = nodes[id].tr.at(3,0);
      by = nodes[id].tr.at(3,1);
      bz = nodes[id].tr.at(3,2);
      }
    }

  // rootShift: the root of a clip on a curve is that far off the body, which travels on a straight line
  // (a body that stands pressed into a wall is not carried by the loop under the stand)
  const float carried = 1.f-haltWeight()*haltWeight()*(3.f-2.f*haltWeight());
  float dx = bx-rootShift.x*carried;
  float dy = 0;
  float dz = bz-rootShift.z*carried;

  if((flag&NoTranslation)==NoTranslation) {
    dy = by;
    // dy = b0.at(3,1) - translateY();
    }

  return Vec3(-dx,-dy,-dz);
  }
