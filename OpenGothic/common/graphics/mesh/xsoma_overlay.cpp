#include "xsoma_pose.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>

#include "animmath.h"
#include "animsample.h"
#include "skeleton.h"

namespace {

float overlayQuintic(float u) {
  u = std::clamp(u, 0.f, 1.f);
  return u * u * u * (10.f - 15.f * u + 6.f * u * u);
  }

bool buildSubtreeMask(const Skeleton& sk, size_t numBones, std::string_view rootName,
                      bool fallbackToSpine, uint8_t* outMask) {
  if(numBones == 0 || outMask == nullptr)
    return false;
  std::fill_n(outMask, numBones, uint8_t(0));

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

struct XsomaPose::OverlayState final {
  struct TransparentStringHash final {
    using is_transparent = void;

    size_t operator()(std::string_view sv) const noexcept {
      return std::hash<std::string_view>{}(sv);
      }

    size_t operator()(const std::string& s) const noexcept {
      return std::hash<std::string_view>{}(s);
      }
    };

  struct OverlaySlot final {
    bool                            active         = false;
    bool                            stopping       = false;
    uint32_t                        layer          = 0;
    const Animation::Sequence*      seq            = nullptr;
    const Animation::XsomaClipData* clip           = nullptr;
    uint64_t                        origin         = 0;
    uint64_t                        driveGen       = 1;
    uint64_t                        localTimeMs    = 0;
    uint64_t                        startTick      = 0;
    uint64_t                        stopStartTick  = 0;
    uint64_t                        lastTick       = 0;
    uint64_t                        blendInMs      = 150;
    uint64_t                        blendOutMs     = 250;
    float                           fadeFromWeight = 0.f;
    float                           fadeWeight     = 0.f;
    float                           stopFromWeight = 0.f;
    float                           extWeight      = 1.f;
    AnimBlend                       blend;
    std::array<asset::AnimationSample, MaxBones> raw{};
    std::array<asset::AnimationSample, MaxBones> shown{};
    std::array<uint8_t, MaxBones>                lastKeyed{};
    std::array<uint8_t, MaxBones>                outgoingMask{};
    std::array<asset::AnimationSample, MaxBones> outgoingPose{};
    uint64_t                                     outgoingStartTick  = 0;
    uint64_t                                     outgoingDurationMs = 0;
    float                                        outgoingFromWeight = 0.f;

    void resetSlot() {
      active             = false;
      stopping           = false;
      layer              = 0;
      seq                = nullptr;
      clip               = nullptr;
      origin             = 0;
      localTimeMs        = 0;
      startTick          = 0;
      stopStartTick      = 0;
      lastTick           = 0;
      blendInMs          = 150;
      blendOutMs         = 250;
      fadeFromWeight     = 0.f;
      fadeWeight         = 0.f;
      stopFromWeight     = 0.f;
      extWeight          = 1.f;
      outgoingStartTick  = 0;
      outgoingDurationMs = 0;
      outgoingFromWeight = 0.f;
      lastKeyed.fill(0);
      outgoingMask.fill(0);
      blend.reset(0);
      }
    };

  std::unordered_map<std::string, std::array<uint8_t, MaxBones>, TransparentStringHash, std::equal_to<>> customMasks;
  std::array<OverlaySlot, MaxOverlaySlots> slots{};
  };

XsomaPose::OverlayPtr::OverlayPtr() = default;
XsomaPose::OverlayPtr::~OverlayPtr() = default;

XsomaPose::OverlayPtr::OverlayPtr(const OverlayPtr& other)
  : ptr(other.ptr ? std::make_unique<OverlayState>(*other.ptr) : nullptr) {
  }

XsomaPose::OverlayPtr& XsomaPose::OverlayPtr::operator=(const OverlayPtr& other) {
  if(this == &other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<OverlayState>(*other.ptr);
    }
  return *this;
  }

XsomaPose::OverlayPtr::OverlayPtr(OverlayPtr&&) noexcept = default;
XsomaPose::OverlayPtr& XsomaPose::OverlayPtr::operator=(OverlayPtr&&) noexcept = default;

void XsomaPose::OverlayPtr::reset() noexcept {
  ptr.reset();
  }

XsomaPose::OverlayState& XsomaPose::OverlayPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<OverlayState>();
  return *ptr;
  }

size_t XsomaPose::overlayStateBytes() noexcept {
  return sizeof(OverlayState);
  }

void XsomaPose::buildUpperBodyMask(const Skeleton& sk, size_t count, uint8_t* out) {
  buildSubtreeMask(sk, count, "Spine1", true, out);
  }

const uint8_t* XsomaPose::boneMaskFor(std::string_view maskRootBone) {
  if(maskRootBone.empty() || maskRootBone == "Spine1" || !isBound() || !overlayState)
    return bindTable ? bindTable->upperBodyMask.data() : nullptr;
  auto& customMasks = overlayState->customMasks;
  auto it = customMasks.find(maskRootBone);
  if(it != customMasks.end())
    return it->second.data();
  std::array<uint8_t, MaxBones> mask{};
  if(!buildSubtreeMask(*skel, numBones, maskRootBone, false, mask.data()))
    return bindTable->upperBodyMask.data();
  auto [ins, ok] = customMasks.emplace(std::string(maskRootBone), mask);
  (void)ok;
  return ins->second.data();
  }

bool XsomaPose::hasActiveOverlays() const {
  if(!overlayState)
    return false;
  for(const auto& s : overlayState->slots) {
    if(s.active)
      return true;
    }
  return false;
  }

void XsomaPose::clearOverlays(bool immediate, uint64_t tickCount) {
  if(immediate) {
    if(overlayState) {
      for(auto& s : overlayState->slots)
        s.resetSlot();
      }
    if(isBound()) {
      std::copy_n(bones.base, numBones, bones.composedLocal);
      preIkBuilt = false;
      }
    return;
    }
  evaluateOverlays(nullptr, 0, tickCount);
  }

void XsomaPose::evaluateOverlays(const OverlayInput* overlays, size_t count, uint64_t tickCount) {
  if(!isBound())
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  const bool hadActive = hasActiveOverlays();
  if(count == 0 && !hadActive) {
    std::copy_n(bones.base, numBones, bones.composedLocal);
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

  if(validCount == 0 && !hadActive) {
    std::copy_n(bones.base, numBones, bones.composedLocal);
    if(active) {
      skeletonDirty = true;
      preIkBuilt    = false;
      rebuildPreIk(pos);
      } else {
      evalFk(*skel, numBones, pos, bones.composedLocal, bones.tr);
      skeletonDirty = false;
      shadowDirty   = true;
      preIkPos      = pos;
      preIkTick     = lastTick;
      preIkHasClamp = false;
      preIkBuilt    = !movesBeforeIk();
      }
    return;
    }

  auto& state = overlayState.ensure();
  auto& overlaySlots = state.slots;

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
      s.blendOutMs     = (s.clip != nullptr)
                             ? s.clip->blendOutMs
                             : (s.seq != nullptr ? s.seq->blendOut : 250);
      }
    }

  for(size_t v = 0; v < validCount; ++v) {
    const auto& in = valid[v];
    OverlayState::OverlaySlot* target = nullptr;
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
        target->blendInMs      = in.clip->blendInMs;
        }
      if(switched) {
        const float curW = std::clamp(target->fadeWeight * target->extWeight, 0.f, 1.f);
        if(curW > 1e-5f && target->blendOutMs > 0) {
          // Preserve outgoing keyed bones so tracks dropped by the incoming partial clip fade
          // smoothly back to the underlying pose instead of snapping on frame 0.
          const uint64_t outDur = target->blendOutMs;
          for(size_t b = 0; b < numBones; ++b) {
            if(target->lastKeyed[b]) {
              target->outgoingMask[b] = 1;
              target->outgoingPose[b] = target->shown[b];
              }
            }
          target->outgoingStartTick  = now;
          target->outgoingDurationMs = outDur;
          target->outgoingFromWeight = curW;
          } else {
          target->outgoingMask.fill(0);
          target->outgoingStartTick  = 0;
          target->outgoingDurationMs = 0;
          target->outgoingFromWeight = 0.f;
          }
        ++target->driveGen;
        }
      target->seq         = in.seq;
      target->clip        = in.clip;
      target->origin      = in.origin;
      target->localTimeMs = in.localTimeMs;
      target->extWeight   = in.weight;
      target->blendInMs   = in.clip->blendInMs;
      target->blendOutMs  = in.clip->blendOutMs;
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
      target->blendInMs      = in.clip->blendInMs;
      target->blendOutMs     = in.clip->blendOutMs;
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
      std::copy_n(bindTable->samples.data(), numBones, target->raw.data());
      std::copy_n(bindTable->samples.data(), numBones, target->shown.data());
      if(target->blendInMs > 0)
        target->blend.transitionFrom(bindTable->samples.data(), numBones, now);
      }
    }

  composeOverlays(now);
  if(active) {
    skeletonDirty = true;
    preIkBuilt    = false;
    rebuildPreIk(pos);
    } else {
    evalFk(*skel, numBones, pos, bones.composedLocal, bones.tr);
    skeletonDirty = false;
    shadowDirty   = true;
    preIkPos      = pos;
    preIkTick     = lastTick;
    preIkHasClamp = false;
    preIkBuilt    = !movesBeforeIk();
    }
  }

void XsomaPose::composeOverlays(uint64_t now) {
  if(!isBound())
    return;
  std::copy_n(bones.base, numBones, bones.composedLocal);
  if(!overlayState)
    return;

  auto& overlaySlots = overlayState->slots;
  std::array<size_t, MaxOverlaySlots> order{};
  size_t activeCount = 0;
  for(size_t i = 0; i < MaxOverlaySlots; ++i) {
    if(overlaySlots[i].active)
      order[activeCount++] = i;
    }
  if(activeCount == 0)
    return;

  auto before = [&](size_t a, size_t b) {
    if(overlaySlots[a].layer != overlaySlots[b].layer)
      return overlaySlots[a].layer < overlaySlots[b].layer;
    return overlaySlots[a].startTick < overlaySlots[b].startTick;
  };
  for(size_t i = 1; i < activeCount; ++i) {
    const size_t key = order[i];
    size_t j = i;
    while(j > 0 && before(key, order[j - 1])) {
      order[j] = order[j - 1];
      --j;
      }
    order[j] = key;
    }

  for(size_t oi = 0; oi < activeCount; ++oi) {
    OverlayState::OverlaySlot& s = overlaySlots[order[oi]];
    if(s.seq == nullptr || s.clip == nullptr) {
      s.resetSlot();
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
        s.resetSlot();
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

    const uint8_t* mask = boneMaskFor(s.clip->maskRootBone);
    std::array<uint8_t, MaxBones> maskedKeyed{};
    for(size_t b = 0; b < numBones; ++b)
      s.raw[b] = bindTable->samples[b];

    for(size_t i = 0; i < idSize; ++i) {
      const size_t idx = s.clip->xsomaNodeIndex[i];
      if(idx >= numBones || mask == nullptr || mask[idx] == 0)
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
        s.blend.drive(b, *s.seq, driveOrigin, bindTable->samples[b], bindTable->samples[b], fpsRate,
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
        bones.composedLocal[b] = (w >= 1.f - 1e-5f) ? s.shown[b] : mix(bones.composedLocal[b], s.shown[b], w);
      else if(s.outgoingMask[b] && outW > 0.f)
        bones.composedLocal[b] = (outW >= 1.f - 1e-5f) ? s.outgoingPose[b] : mix(bones.composedLocal[b], s.outgoingPose[b], outW);
      }
    }
  }
