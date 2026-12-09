#include "xsoma_pose.h"

#include <algorithm>
#include <cmath>

#include "animmath.h"
#include "animsample.h"
#include "skeleton.h"

namespace {

float overlayQuintic(float u) {
  u = std::clamp(u, 0.f, 1.f);
  return u * u * u * (10.f - 15.f * u + 6.f * u * u);
  }

bool buildSubtreeMask(const Skeleton& sk, size_t numBones, std::string_view rootName,
                      bool fallbackToSpine, std::array<uint8_t, XsomaPose::MaxBones>& outMask) {
  outMask.fill(0);
  if(numBones == 0)
    return false;

  size_t maskRoot = sk.findNode(rootName);
  if(maskRoot >= numBones && fallbackToSpine) {
    maskRoot = sk.findNode("Spine1");
    if(maskRoot >= numBones)
      maskRoot = sk.findNode("Spine");
    if(maskRoot >= numBones)
      maskRoot = sk.findNode("Spine2");
    if(maskRoot >= numBones)
      maskRoot = sk.findRole(BoneRole::Spine1);
    if(maskRoot >= numBones)
      maskRoot = sk.findRole(BoneRole::Spine);
    if(maskRoot >= numBones)
      maskRoot = sk.findRole(BoneRole::Chest);
    }
  if(maskRoot >= numBones)
    return false;

  for(size_t b = 0; b < numBones; ++b) {
    size_t cur = b;
    for(size_t step = 0; step < numBones && cur < numBones; ++step) {
      if(cur == maskRoot) {
        outMask[b] = 1;
        break;
        }
      cur = sk.nodes[cur].parent;
      }
    }
  return true;
  }

} // namespace

void XsomaPose::initUpperBodyMask() {
  customMasks.clear();
  for(auto& slot : overlaySlots) {
    slot.active             = false;
    slot.stopping           = false;
    slot.fadeWeight         = 0.f;
    slot.outgoingStartTick  = 0;
    slot.outgoingDurationMs = 0;
    slot.outgoingFromWeight = 0.f;
    slot.lastKeyed.fill(0);
    slot.outgoingMask.fill(0);
    slot.blend.reset(0);
    }
  if(skel != nullptr && numBones > 0)
    buildSubtreeMask(*skel, numBones, "Spine1", true, upperBodyMask);
  else
    upperBodyMask.fill(0);
  }

const std::array<uint8_t, XsomaPose::MaxBones>& XsomaPose::boneMaskFor(std::string_view maskRootBone) {
  if(maskRootBone.empty() || maskRootBone == "Spine1" || !isBound())
    return upperBodyMask;
  auto it = customMasks.find(std::string(maskRootBone));
  if(it != customMasks.end())
    return it->second;
  std::array<uint8_t, MaxBones> mask{};
  if(!buildSubtreeMask(*skel, numBones, maskRootBone, false, mask))
    return upperBodyMask;
  auto [ins, ok] = customMasks.emplace(std::string(maskRootBone), mask);
  (void)ok;
  return ins->second;
  }

bool XsomaPose::hasActiveOverlays() const {
  for(const auto& s : overlaySlots) {
    if(s.active)
      return true;
    }
  return false;
  }

void XsomaPose::clearOverlays(bool immediate, uint64_t tickCount) {
  if(immediate) {
    for(auto& s : overlaySlots) {
      s.active             = false;
      s.stopping           = false;
      s.fadeWeight         = 0.f;
      s.outgoingStartTick  = 0;
      s.outgoingDurationMs = 0;
      s.outgoingFromWeight = 0.f;
      s.lastKeyed.fill(0);
      s.outgoingMask.fill(0);
      s.blend.reset(0);
      }
    if(isBound())
      composedLocal = base;
    return;
    }
  evaluateOverlays(nullptr, 0, tickCount);
  }

void XsomaPose::evaluateOverlays(const OverlayInput* overlays, size_t count, uint64_t tickCount) {
  if(!isBound())
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(count == 0 && !hasActiveOverlays()) {
    composedLocal = base;
    return;
    }

  std::array<OverlayInput, MaxOverlaySlots> valid{};
  size_t validCount = 0;
  if(overlays != nullptr) {
    for(size_t i = 0; i < count; ++i) {
      const auto& in = overlays[i];
      if(in.seq == nullptr)
        continue;
      const Animation::XsomaClipData* clip = in.clip != nullptr ? in.clip : in.seq->xsoma.get();
      if(clip == nullptr || clip->timing.numFrames == 0 || clip->xsomaNodeIndex.empty() ||
         clip->xsomaSamples.size() < size_t(clip->timing.numFrames) * clip->xsomaNodeIndex.size())
        continue;
      OverlayInput norm = in;
      norm.clip = clip;
      norm.weight = std::clamp(in.weight, 0.f, 1.f);
      bool replaced = false;
      for(size_t v = 0; v < validCount; ++v) {
        if(valid[v].seq->layer == norm.seq->layer) {
          valid[v] = norm;
          replaced = true;
          break;
          }
        }
      if(!replaced && validCount < MaxOverlaySlots)
        valid[validCount++] = norm;
      }
    }

  for(auto& s : overlaySlots) {
    if(!s.active)
      continue;
    bool matched = false;
    for(size_t v = 0; v < validCount; ++v) {
      if(valid[v].seq->layer == s.layer) {
        matched = true;
        break;
        }
      }
    if(!matched && !s.stopping) {
      s.stopping       = true;
      s.stopStartTick  = now;
      s.stopFromWeight = s.fadeWeight;
      s.blendOutMs     = (s.clip != nullptr && s.clip->blendOutMs > 0)
                             ? s.clip->blendOutMs
                             : (s.seq != nullptr && s.seq->blendOut > 0 ? s.seq->blendOut : 250);
      }
    }

  for(size_t v = 0; v < validCount; ++v) {
    const auto& in = valid[v];
    OverlaySlot* target = nullptr;
    for(auto& s : overlaySlots) {
      if(s.active && s.layer == in.seq->layer) {
        target = &s;
        break;
        }
      }
    if(target != nullptr) {
      const bool switched = (target->seq != in.seq || target->origin != in.origin);
      if(target->stopping) {
        target->stopping       = false;
        target->startTick      = now;
        target->fadeFromWeight = target->fadeWeight;
        target->blendInMs      = (in.clip->blendInMs > 0) ? in.clip->blendInMs
                                                          : (in.seq->blendIn > 0 ? in.seq->blendIn : 150);
        }
      if(switched) {
        const float curW = std::clamp(target->fadeWeight * target->extWeight, 0.f, 1.f);
        if(curW > 1e-5f) {
          // Preserve outgoing keyed bones so tracks dropped by the incoming partial clip fade
          // smoothly back to the underlying pose instead of snapping on frame 0.
          const uint64_t outDur = (target->blendOutMs > 0) ? target->blendOutMs : 250;
          for(size_t b = 0; b < numBones; ++b) {
            if(target->lastKeyed[b]) {
              target->outgoingMask[b] = 1;
              target->outgoingPose[b] = target->shown[b];
              }
            }
          target->outgoingStartTick  = now;
          target->outgoingDurationMs = outDur;
          target->outgoingFromWeight = curW;
          }
        ++target->driveGen;
        }
      target->seq         = in.seq;
      target->clip        = in.clip;
      target->origin      = in.origin;
      target->localTimeMs = in.localTimeMs;
      target->extWeight   = in.weight;
      target->blendOutMs  = (in.clip->blendOutMs > 0) ? in.clip->blendOutMs
                                                      : (in.seq->blendOut > 0 ? in.seq->blendOut : 250);
      } else {
      for(auto& s : overlaySlots) {
        if(!s.active) {
          target = &s;
          break;
          }
        }
      if(target == nullptr) {
        target = &overlaySlots[0];
        for(size_t i = 1; i < MaxOverlaySlots; ++i) {
          if(overlaySlots[i].stopping && (!target->stopping || overlaySlots[i].fadeWeight < target->fadeWeight))
            target = &overlaySlots[i];
          else if(!target->stopping && overlaySlots[i].layer < target->layer)
            target = &overlaySlots[i];
          }
        }
      target->active         = true;
      target->stopping       = false;
      target->layer          = in.seq->layer;
      target->seq            = in.seq;
      target->clip           = in.clip;
      target->origin         = in.origin;
      target->driveGen       = target->driveGen + 1;
      target->localTimeMs    = in.localTimeMs;
      target->startTick      = now;
      target->stopStartTick  = 0;
      target->lastTick       = now;
      target->blendInMs      = (in.clip->blendInMs > 0) ? in.clip->blendInMs
                                                        : (in.seq->blendIn > 0 ? in.seq->blendIn : 150);
      target->blendOutMs     = (in.clip->blendOutMs > 0) ? in.clip->blendOutMs
                                                         : (in.seq->blendOut > 0 ? in.seq->blendOut : 250);
      target->fadeFromWeight = 0.f;
      target->fadeWeight     = 0.f;
      target->stopFromWeight = 0.f;
      target->extWeight          = in.weight;
      target->outgoingStartTick  = 0;
      target->outgoingDurationMs = 0;
      target->outgoingFromWeight = 0.f;
      target->lastKeyed.fill(0);
      target->outgoingMask.fill(0);
      target->blend.reset(numBones);
      target->blend.setWeaponBody(hasWeaponBody);
      target->raw   = bindSamples;
      target->shown = bindSamples;
      target->blend.transitionFrom(bindSamples.data(), numBones, now);
      }
    }

  composeOverlays(now);
  if(active) {
    skeletonDirty = true;
    preIkBuilt    = false;
    rebuildPreIk(pos);
    } else {
    evalFk(*skel, numBones, pos, composedLocal.data(), tr.data());
    skeletonDirty = false;
    preIkBuilt    = true;
    }
  }

void XsomaPose::composeOverlays(uint64_t now) {
  composedLocal = base;
  if(!isBound())
    return;

  std::array<size_t, MaxOverlaySlots> order{};
  size_t activeCount = 0;
  for(size_t i = 0; i < MaxOverlaySlots; ++i) {
    if(overlaySlots[i].active)
      order[activeCount++] = i;
    }
  if(activeCount == 0)
    return;

  std::sort(order.begin(), order.begin() + std::ptrdiff_t(activeCount),
            [&](size_t a, size_t b) {
              if(overlaySlots[a].layer != overlaySlots[b].layer)
                return overlaySlots[a].layer < overlaySlots[b].layer;
              return overlaySlots[a].startTick < overlaySlots[b].startTick;
              });

  for(size_t oi = 0; oi < activeCount; ++oi) {
    OverlaySlot& s = overlaySlots[order[oi]];
    if(s.seq == nullptr || s.clip == nullptr) {
      s.active = false;
      continue;
      }
    if(s.stopping) {
      if(now > s.lastTick)
        s.localTimeMs += (now - s.lastTick);
      const float u = s.blendOutMs > 0
                          ? std::clamp(float(now - s.stopStartTick) / float(s.blendOutMs), 0.f, 1.f)
                          : 1.f;
      s.fadeWeight = s.stopFromWeight * (1.f - overlayQuintic(u));
      if(u >= 1.f || s.fadeWeight <= 1e-5f) {
        s.active             = false;
        s.stopping           = false;
        s.fadeWeight         = 0.f;
        s.outgoingStartTick  = 0;
        s.outgoingDurationMs = 0;
        s.outgoingFromWeight = 0.f;
        s.lastKeyed.fill(0);
        s.outgoingMask.fill(0);
        s.blend.reset(0);
        continue;
        }
      } else {
      const float u = s.blendInMs > 0
                          ? std::clamp(float(now - s.startTick) / float(s.blendInMs), 0.f, 1.f)
                          : 1.f;
      s.fadeWeight = s.fadeFromWeight + (1.f - s.fadeFromWeight) * overlayQuintic(u);
      }
    s.lastTick = now;

    const auto&  cd        = s.clip->timing;
    const size_t idSize    = s.clip->xsomaNodeIndex.size();
    const size_t numFrames = cd.numFrames;
    if(numFrames == 0 || idSize == 0 || s.clip->xsomaSamples.size() < numFrames * idSize)
      continue;

    const bool  loop    = s.clip->loop;
    const float fpsRate = cd.fpsRate > 0.f ? cd.fpsRate : 60.f;
    const auto  k       = AnimSample::keys(s.localTimeMs, fpsRate, loop ? cd.loopFrames() : numFrames, loop, s.seq->reverse);
    const bool  smooth  = cd.sparse && AnimSample::enabled();
    const auto* sampleA = &s.clip->xsomaSamples[k.a * idSize];
    const auto* sampleB = &s.clip->xsomaSamples[k.b * idSize];
    const auto* before  = (smooth && k.hasBefore) ? &s.clip->xsomaSamples[k.before * idSize] : nullptr;
    const auto* after   = (smooth && k.hasAfter)  ? &s.clip->xsomaSamples[k.after  * idSize] : nullptr;
    const auto  wt      = smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};
    const uint64_t driveOrigin = s.origin != 0 ? s.origin : s.driveGen;

    const auto& mask = boneMaskFor(s.clip->maskRootBone);
    std::array<uint8_t, MaxBones> maskedKeyed{};
    for(size_t b = 0; b < numBones; ++b)
      s.raw[b] = bindSamples[b];

    for(size_t i = 0; i < idSize; ++i) {
      const size_t idx = s.clip->xsomaNodeIndex[i];
      if(idx >= numBones || mask[idx] == 0)
        continue;
      maskedKeyed[idx] = 1;
      if(smooth) {
        s.raw[idx] = AnimSample::mixWeighted(before != nullptr ? before + i : nullptr,
                                             sampleA[i], sampleB[i],
                                             after != nullptr ? after + i : nullptr, wt);
        } else {
        s.raw[idx] = mix(sampleA[i], sampleB[i], k.t);
        }
      s.blend.drive(idx, *s.seq, driveOrigin, sampleA[i], sampleB[i], fpsRate,
                    before != nullptr ? before + i : nullptr,
                    after != nullptr ? after + i : nullptr,
                    k.t, smooth, s.blendInMs, s.blendOutMs);
      }
    for(size_t b = 0; b < numBones; ++b) {
      if(!maskedKeyed[b])
        s.blend.drive(b, *s.seq, driveOrigin, bindSamples[b], bindSamples[b], fpsRate,
                      nullptr, nullptr, 0.f, false, s.blendInMs, s.blendOutMs);
      }
    s.blend.apply(s.raw.data(), s.shown.data(), numBones, now);

    // Clear outgoing fade for bones that the incoming clip now keys (handled by s.blend).
    for(size_t b = 0; b < numBones; ++b) {
      if(maskedKeyed[b])
        s.outgoingMask[b] = 0;
      }

    float outW = 0.f;
    if(s.outgoingDurationMs > 0 && s.outgoingFromWeight > 1e-5f) {
      const float uOut = std::clamp(float(now - s.outgoingStartTick) / float(s.outgoingDurationMs), 0.f, 1.f);
      outW = s.outgoingFromWeight * (1.f - overlayQuintic(uOut));
      if(uOut >= 1.f || outW <= 1e-5f) {
        s.outgoingMask.fill(0);
        s.outgoingDurationMs = 0;
        s.outgoingFromWeight = 0.f;
        outW = 0.f;
        }
      }

    s.lastKeyed = maskedKeyed;

    const float w = std::clamp(s.fadeWeight * s.extWeight, 0.f, 1.f);
    if(w <= 0.f && outW <= 0.f)
      continue;
    for(size_t b = 0; b < numBones; ++b) {
      if(maskedKeyed[b] && w > 0.f)
        composedLocal[b] = (w >= 1.f - 1e-5f) ? s.shown[b] : mix(composedLocal[b], s.shown[b], w);
      else if(s.outgoingMask[b] && outW > 0.f)
        composedLocal[b] = (outW >= 1.f - 1e-5f) ? s.outgoingPose[b] : mix(composedLocal[b], s.outgoingPose[b], outW);
      }
    }
  }
