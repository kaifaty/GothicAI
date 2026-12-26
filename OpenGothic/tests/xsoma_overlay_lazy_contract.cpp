#include "asset/modeltypes.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animblend.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/animsample.h"
#include "graphics/mesh/flinch.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/lean.h"
#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/reach.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"
#include "graphics/mesh/xsoma_sidecar.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#else
#include <unistd.h>
#endif

static_assert(std::is_copy_constructible_v<XsomaPose> && std::is_copy_assignable_v<XsomaPose>,
              "XsomaPose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<XsomaPose> && std::is_nothrow_move_assignable_v<XsomaPose>,
              "XsomaPose must preserve nothrow move semantics");

struct XsomaOverlayLazyContract final {
  static const void* overlayPtr(const XsomaPose& pose) noexcept {
    return pose.overlayState.get();
    }
  static size_t overlayStateBytes() noexcept {
    return XsomaPose::overlayStateBytes();
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN 1
#endif
#if !defined(GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN)
#  define GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN == 0);

#if !GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_XSOMA_OVERLAY_LAZY_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

namespace {

constexpr float kPi = 3.14159265358979323846f;

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

// ============================================================================
// Faithful pre-PR BaselineInlineXsomaPose snapshot (origin/main xsoma_pose.h + xsoma_overlay.cpp + xsoma_pose.cpp)
// ============================================================================

asset::AnimationSample sampleFromLocalMatrixBaseline(const Tempest::Matrix4x4& local) {
  asset::AnimationSample out{};
  const Tempest::Vec3 p = IkMath::position(local);
  if(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))
    out.position = asset::Vec3(p.x, p.y, p.z);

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

float baselineQuinticEase(float u) {
  u = std::clamp(u, 0.f, 1.f);
  return u * u * u * (10.f - 15.f * u + 6.f * u * u);
  }

bool baselineBuildSubtreeMask(const Skeleton& sk, size_t numBones, std::string_view rootName,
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

class BaselineInlineXsomaPose final {
  public:
    static constexpr size_t MaxBones        = XsomaPose::MaxBones;
    static constexpr size_t MaxShadowBones  = XsomaPose::MaxShadowBones;
    static constexpr size_t MaxOverlaySlots = XsomaPose::MaxOverlaySlots;

    using OverlayInput = XsomaPose::OverlayInput;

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
      };

    void bind(const RenderRig* renderRig, const Skeleton* sourceSkeleton) {
      rig         = renderRig;
      srcSkel     = sourceSkeleton;
      skel        = (rig != nullptr) ? &rig->skeleton() : nullptr;
      numBones    = (skel != nullptr) ? std::min(skel->nodes.size(), MaxBones) : 0;
      shadowCount = (srcSkel != nullptr) ? std::min(srcSkel->nodes.size(), MaxShadowBones) : 0;

      active               = false;
      returning            = false;
      skeletonDirty        = false;
      preIkBuilt           = false;
      hasContacts          = false;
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
      pos                 = Tempest::Matrix4x4::mkIdentity();
      floorY              = 0.f;

      blend.reset(numBones);
      blend.setWeaponBody(hasWeaponBody);
      returnBlend.reset(numBones);

      if(skel != nullptr && numBones > 0) {
        for(size_t i = 0; i < numBones; ++i) {
          bindSamples[i]   = sampleFromLocalMatrixBaseline(skel->nodes[i].tr);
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
          shadowTr[i] = Tempest::Matrix4x4::mkIdentity();
        syncShadowBasePose();
        }
      }

    bool isBound() const { return rig != nullptr && skel != nullptr && numBones > 0; }
    bool isActive() const { return active && isBound(); }
    bool isReturning() const { return returning && isBound(); }
    size_t boneCount() const { return numBones; }

    void beginFromWorldPalette(const Tempest::Matrix4x4& worldPos,
                               const Tempest::Matrix4x4* prevPalette, size_t count,
                               uint64_t tickCount) {
      if(!isBound())
        return;
      pos    = worldPos;
      floorY = worldPos.at(3, 1);
      const uint64_t now = std::max<uint64_t>(tickCount, 1);

      std::array<asset::AnimationSample, MaxBones> seed{};
      if(prevPalette != nullptr && count >= numBones)
        XsomaPose::decomposeWorldToLocal(*skel, worldPos, prevPalette, numBones, seed.data());
      else if(hasShownFrame)
        seed = base;
      else
        seed = bindSamples;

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

    void beginReturnToLayer2B(uint64_t tickCount, bool immediate = false, uint64_t blendInMs = 180,
                              bool keepOverlays = false) {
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
      XsomaPose::decomposeWorldToLocal(*skel, pos, tr.data(), numBones, returnShown.data());
      returnDurationMs   = std::clamp<uint64_t>(blendInMs > 0 ? blendInMs : 180, 120, 300);
      returnSeq.blendIn  = returnDurationMs;
      returnSeq.blendOut = 0;
      returnBlend.reset(numBones);
      returnBlend.transitionFrom(returnShown.data(), numBones, now,
                                 (hasPrevPostIkFrame && prevPostIkTick < now) ? prevPostIk.data() : nullptr,
                                 prevPostIkTick);
      returning       = true;
      returnStartTick = now;
      }

    void evaluateMotionMatch(const MotionMatcher& matcher,
                             const MotionMatcher::StepResult& step,
                             uint64_t tickCount,
                             const Tempest::Matrix4x4& worldPos) {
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

    void evaluateClipSamples(const asset::AnimationSample* samples, size_t count,
                             bool switched, uint64_t tickCount,
                             const Tempest::Matrix4x4& worldPos,
                             const MotionMatchBank::FootContacts& contacts = {}) {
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

    void evaluateXsomaClip(const Animation::Sequence& seq,
                           const Animation::XsomaClipData& clip,
                           uint64_t localTimeMs,
                           bool switched,
                           uint64_t tickCount,
                           const Tempest::Matrix4x4& worldPos,
                           uint64_t seqOrigin = 0,
                           const Animation::Sequence* haltSeq = nullptr,
                           float haltWeight = 0.f,
                           bool cancelVerticalRootMotion = false) {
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

      size_t      cancelBoneIdx = size_t(-1);
      asset::Vec3 cancelOrig{};
      const bool cancelXZ = d.hasMoveTr;
      const bool cancelY  = cancelVerticalRootMotion;
      if(cancelXZ || cancelY) {
        size_t rootCol = size_t(-1);
        size_t hipsCol = size_t(-1);
        for(size_t i = 0; i < idSize; ++i) {
          const size_t idx = clip.xsomaNodeIndex[i];
          if(idx == rootBoneIdx)
            rootCol = i;
          if(idx == hipsBoneIdx)
            hipsCol = i;
          }
        bool rootMoves = false;
        if(rootCol != size_t(-1) && rootBoneIdx < numBones) {
          const auto& p0 = clip.xsomaSamples[rootCol].position;
          for(size_t f = 1; f < numFrames; ++f) {
            const auto& pf = clip.xsomaSamples[f * idSize + rootCol].position;
            if(std::fabs(pf.x - p0.x) > 1e-4f || std::fabs(pf.y - p0.y) > 1e-4f || std::fabs(pf.z - p0.z) > 1e-4f) {
              rootMoves = true;
              break;
              }
            }
          }
        if(rootMoves) {
          cancelBoneIdx = rootBoneIdx;
          cancelOrig    = bindSamples[rootBoneIdx].position;
          } else if(hipsCol != size_t(-1) && hipsBoneIdx < numBones) {
          cancelBoneIdx = hipsBoneIdx;
          cancelOrig    = clip.xsomaSamples[hipsCol].position;
          }
        }

      auto stripConsumedRoot = [&](asset::AnimationSample s) {
        if(cancelXZ) {
          s.position.x = cancelOrig.x;
          s.position.z = cancelOrig.z;
          }
        if(cancelY)
          s.position.y = cancelOrig.y;
        return s;
        };

      asset::AnimationSample strippedA{}, strippedB{}, strippedBefore{}, strippedAfter{};

      for(size_t i = 0; i < idSize; ++i) {
        const size_t idx = clip.xsomaNodeIndex[i];
        if(idx >= numBones)
          continue;
        keyed[idx] = 1;
        const asset::AnimationSample* pA      = &sampleA[i];
        const asset::AnimationSample* pB      = &sampleB[i];
        const asset::AnimationSample* pBefore = (before != nullptr) ? (before + i) : nullptr;
        const asset::AnimationSample* pAfter  = (after  != nullptr) ? (after  + i) : nullptr;
        if(idx == cancelBoneIdx) {
          strippedA = stripConsumedRoot(sampleA[i]);
          strippedB = stripConsumedRoot(sampleB[i]);
          pA        = &strippedA;
          pB        = &strippedB;
          if(before != nullptr) {
            strippedBefore = stripConsumedRoot(before[i]);
            pBefore        = &strippedBefore;
            }
          if(after != nullptr) {
            strippedAfter = stripConsumedRoot(after[i]);
            pAfter        = &strippedAfter;
            }
          }
        if(smooth)
          raw[idx] = AnimSample::mixWeighted(pBefore, *pA, *pB, pAfter, w);
        else
          raw[idx] = mix(*pA, *pB, k.t);
        blend.drive(idx, seq, effectiveOrigin, *pA, *pB, fpsRate,
                    pBefore, pAfter,
                    k.t, smooth, clip.blendInMs, clip.blendOutMs);
        }

      for(size_t b = 0; b < numBones; ++b) {
        if(!keyed[b])
          blend.drive(b, seq, effectiveOrigin, bindSamples[b], bindSamples[b], fpsRate,
                      nullptr, nullptr, 0.f, false, clip.blendInMs, clip.blendOutMs);
        }

      blend.apply(raw.data(), base.data(), numBones, now);

      if(haltSeq != nullptr && haltSeq->xsoma != nullptr && haltWeight > 0.f) {
        const auto&  hc    = *haltSeq->xsoma;
        const auto&  hd    = hc.timing;
        const size_t hIdSz = hc.xsomaNodeIndex.size();
        const size_t hFrms = hd.numFrames;
        if(hFrms > 0 && hIdSz > 0 && hc.xsomaSamples.size() >= hFrms * hIdSz) {
          const bool  hLoop = hc.loop;
          const float hFps  = hd.fpsRate > 0.f ? hd.fpsRate : 60.f;
          const auto  hk    = AnimSample::keys(now, hFps, hLoop ? hd.loopFrames() : hFrms, hLoop, false);
          const auto* ha    = &hc.xsomaSamples[hk.a * hIdSz];
          const auto* hb    = &hc.xsomaSamples[hk.b * hIdSz];
          const float hw    = baselineQuinticEase(haltWeight);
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

      lastTick      = now;
      hasShownFrame = true;
      footContacts  = {};
      hasContacts   = false;
      composeOverlays(now);
      skeletonDirty = true;
      preIkBuilt    = false;
      rebuildPreIk(pos);
      }

    void importWorldPalette(const Tempest::Matrix4x4& worldPos,
                            const Tempest::Matrix4x4* rigPalette, size_t count,
                            uint64_t tickCount = 0) {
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

      XsomaPose::decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, base.data());
      raw = base;
      if(tickCount > 0)
        lastTick = now;
      hasShownFrame = true;
      composeOverlays(now);
      evalFk(*skel, numBones, pos, composedLocal.data(), tr.data());
      skeletonDirty = false;
      preIkBuilt    = true;
      }

    void evaluateOverlays(const OverlayInput* overlays, size_t count, uint64_t tickCount) {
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
          norm.clip         = clip;
          norm.weight       = std::clamp(in.weight, 0.f, 1.f);
          bool replaced     = false;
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
          s.blendOutMs     = (s.clip != nullptr)
                                 ? s.clip->blendOutMs
                                 : (s.seq != nullptr ? s.seq->blendOut : 250);
          }
        }

      for(size_t v = 0; v < validCount; ++v) {
        const auto&  in     = valid[v];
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
            target->blendInMs      = in.clip->blendInMs;
            }
          if(switched) {
            const float curW = std::clamp(target->fadeWeight * target->extWeight, 0.f, 1.f);
            if(curW > 1e-5f && target->blendOutMs > 0) {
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
          target->active             = true;
          target->stopping           = false;
          target->layer              = in.seq->layer;
          target->seq                = in.seq;
          target->clip               = in.clip;
          target->origin             = in.origin;
          target->driveGen           = target->driveGen + 1;
          target->localTimeMs        = in.localTimeMs;
          target->startTick          = now;
          target->stopStartTick      = 0;
          target->lastTick           = now;
          target->blendInMs          = in.clip->blendInMs;
          target->blendOutMs         = in.clip->blendOutMs;
          target->fadeFromWeight     = 0.f;
          target->fadeWeight         = 0.f;
          target->stopFromWeight     = 0.f;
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
          if(target->blendInMs > 0)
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

    void clearOverlays(bool immediate = false, uint64_t tickCount = 0) {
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

    bool hasActiveOverlays() const {
      for(const auto& s : overlaySlots) {
        if(s.active)
          return true;
        }
      return false;
      }

    bool isUpperBodyBone(size_t bone) const { return bone < numBones && upperBodyMask[bone] != 0; }
    const asset::AnimationSample* baseSamples() const { return base.data(); }
    const asset::AnimationSample* composedSamples() const { return composedLocal.data(); }

    const Tempest::Matrix4x4& bone(size_t i) const {
      static const Tempest::Matrix4x4 kIdent = Tempest::Matrix4x4::mkIdentity();
      if(!isBound() || i >= numBones)
        return kIdent;
      return tr[i];
      }

    bool syncShadowBasePose() {
      if(!isBound() || srcSkel == nullptr || shadowCount == 0)
        return false;
      return rig->syncSourceFromRig(pos, tr.data(), numBones, *srcSkel, shadowTr.data(), shadowCount);
      }

    bool blendReturnPalette(const Tempest::Matrix4x4& worldPos,
                            Tempest::Matrix4x4* rigPalette, size_t count,
                            uint64_t tickCount) {
      if(!returning || !isBound() || rigPalette == nullptr || count < numBones)
        return false;
      const uint64_t now = std::max<uint64_t>(tickCount, 1);
      if(now >= returnStartTick + returnDurationMs) {
        returning = false;
        returnBlend.reset(numBones);
        return false;
        }
      XsomaPose::decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, returnRaw.data());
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

  private:
    static void evalFk(const Skeleton& sk, size_t numBones,
                       const Tempest::Matrix4x4& worldPos,
                       const asset::AnimationSample* samples,
                       Tempest::Matrix4x4* outTr) {
      const bool affine = isAffineMat(worldPos);
      if(sk.ordered) {
        if(affine) {
          for(size_t i = 0; i < numBones; ++i) {
            const size_t parent = sk.nodes[i].parent;
            const Tempest::Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
            mulSampleDirect(outTr[i], pMat, samples[i]);
            }
          } else {
          for(size_t i = 0; i < numBones; ++i) {
            const size_t parent = sk.nodes[i].parent;
            const Tempest::Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
            mulSample(outTr[i], pMat, samples[i]);
            }
          }
        return;
        }

      bool done[MaxBones] = {};
      auto solveBone = [&](auto&& self, size_t i) -> void {
        if(done[i])
          return;
        const size_t parent = sk.nodes[i].parent;
        if(parent < numBones)
          self(self, parent);
        const Tempest::Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
        if(affine)
          mulSampleDirect(outTr[i], pMat, samples[i]);
        else
          mulSample(outTr[i], pMat, samples[i]);
        done[i]  = true;
        };
      for(size_t i = 0; i < numBones; ++i)
        solveBone(solveBone, i);
      }

    void capturePrevFrame(uint64_t now) {
      if(hasShownFrame && lastTick < now) {
        prevShown         = base;
        prevShownTick     = lastTick;
        hasPrevShownFrame = true;
        if(isBound()) {
          XsomaPose::decomposeWorldToLocal(*skel, pos, tr.data(), numBones, prevPostIk.data());
          prevPostIkTick     = lastTick;
          hasPrevPostIkFrame = true;
          }
        }
      }

    void rebuildPreIk(const Tempest::Matrix4x4& worldPos) {
      if(!isBound())
        return;
      Tempest::Matrix4x4 fkWorld = worldPos;
      if(clipRootCancelActive && clipMotionBoneIdx < numBones) {
        const float cx = clipRootCancelXZ ? (composedLocal[clipMotionBoneIdx].position.x - clipMotionOrigX) : 0.f;
        const float cy = clipRootCancelY  ? (composedLocal[clipMotionBoneIdx].position.y - clipMotionOrigY) : 0.f;
        const float cz = clipRootCancelXZ ? (composedLocal[clipMotionBoneIdx].position.z - clipMotionOrigZ) : 0.f;
        if(std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz) &&
           (std::abs(cx) > 1e-5f || std::abs(cy) > 1e-5f || std::abs(cz) > 1e-5f))
          fkWorld.translate(Tempest::Vec3(-cx, -cy, -cz));
        }
      evalFk(*skel, numBones, fkWorld, composedLocal.data(), tr.data());
      if(pelvisClampActive && hipsBoneIdx < numBones) {
        const float elapsedMs = (lastTick >= pelvisClampStart) ? float(lastTick - pelvisClampStart) : 0.f;
        if(elapsedMs >= pelvisClampDurMs) {
          pelvisClampActive = false;
          } else {
          const float u    = std::clamp(elapsedMs / std::max(pelvisClampDurMs, 1.f), 0.f, 1.f);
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
        lean.apply(tr.data(), numBones, Tempest::Vec3(worldPos.at(3, 0), worldPos.at(3, 1), worldPos.at(3, 2)));
      preIkBuilt = true;
      }

    void rebuildSkeleton(const Tempest::Matrix4x4& worldPos, float ikFloorY) {
      if(!isBound())
        return;
      rebuildPreIk(worldPos);
      if(ik.isValid())
        ik.apply(tr.data(), numBones, ikFloorY, Tempest::Vec3{}, nullptr);
      if(!gaze.isIdle())
        gaze.apply(tr.data(), numBones);
      if(flinch.isActive())
        flinch.apply(tr.data(), numBones);
      if(reach.needsApply())
        reach.apply(tr.data(), numBones);
      skeletonDirty = false;
      }

    void initUpperBodyMask() {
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
        baselineBuildSubtreeMask(*skel, numBones, "Spine1", true, upperBodyMask);
      else
        upperBodyMask.fill(0);
      }

    const std::array<uint8_t, MaxBones>& boneMaskFor(std::string_view maskRootBone) {
      if(maskRootBone.empty() || maskRootBone == "Spine1" || !isBound())
        return upperBodyMask;
      auto it = customMasks.find(std::string(maskRootBone));
      if(it != customMasks.end())
        return it->second;
      std::array<uint8_t, MaxBones> mask{};
      if(!baselineBuildSubtreeMask(*skel, numBones, maskRootBone, false, mask))
        return upperBodyMask;
      auto [ins, ok] = customMasks.emplace(std::string(maskRootBone), mask);
      (void)ok;
      return ins->second;
      }

    void composeOverlays(uint64_t now) {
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

      auto before = [&](size_t a, size_t b) {
        if(overlaySlots[a].layer != overlaySlots[b].layer)
          return overlaySlots[a].layer < overlaySlots[b].layer;
        return overlaySlots[a].startTick < overlaySlots[b].startTick;
        };
      for(size_t i = 1; i < activeCount; ++i) {
        const size_t key = order[i];
        size_t j         = i;
        while(j > 0 && before(key, order[j - 1])) {
          order[j] = order[j - 1];
          --j;
          }
        order[j] = key;
        }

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
          s.fadeWeight = s.stopFromWeight * (1.f - baselineQuinticEase(u));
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
          s.fadeWeight = s.fadeFromWeight + (1.f - s.fadeFromWeight) * baselineQuinticEase(u);
          }
        s.lastTick = now;

        const auto&  cd        = s.clip->timing;
        const size_t idSize    = s.clip->xsomaNodeIndex.size();
        const size_t numFrames = cd.numFrames;
        if(numFrames == 0 || idSize == 0 || s.clip->xsomaSamples.size() < numFrames * idSize)
          continue;

        const bool     loop    = s.clip->loop;
        const float    fpsRate = cd.fpsRate > 0.f ? cd.fpsRate : 60.f;
        const auto     k       = AnimSample::keys(s.localTimeMs, fpsRate, loop ? cd.loopFrames() : numFrames, loop, s.seq->reverse);
        const bool     smooth  = cd.sparse && AnimSample::enabled();
        const auto*    sampleA = &s.clip->xsomaSamples[k.a * idSize];
        const auto*    sampleB = &s.clip->xsomaSamples[k.b * idSize];
        const auto*    before  = (smooth && k.hasBefore) ? &s.clip->xsomaSamples[k.before * idSize] : nullptr;
        const auto*    after   = (smooth && k.hasAfter)  ? &s.clip->xsomaSamples[k.after  * idSize] : nullptr;
        const auto     wt      = smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};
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

        for(size_t b = 0; b < numBones; ++b) {
          if(maskedKeyed[b])
            s.outgoingMask[b] = 0;
          }

        float outW = 0.f;
        if(s.outgoingDurationMs > 0 && s.outgoingFromWeight > 1e-5f) {
          const float uOut = std::clamp(float(now - s.outgoingStartTick) / float(s.outgoingDurationMs), 0.f, 1.f);
          outW = s.outgoingFromWeight * (1.f - baselineQuinticEase(uOut));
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

    // Exact pre-PR XsomaPose field order & layout
    const RenderRig* rig     = nullptr;
    const Skeleton*  skel    = nullptr;
    const Skeleton*  srcSkel = nullptr;
    size_t           numBones    = 0;
    size_t           shadowCount = 0;

    bool             active               = false;
    bool             returning            = false;
    bool             skeletonDirty        = false;
    bool             preIkBuilt           = false;
    bool             hasContacts          = false;
    bool             hasShownFrame        = false;
    bool             hasPrevShownFrame    = false;
    bool             hasPrevPostIkFrame   = false;
    bool             hasWeaponBody        = false;
    bool             activeClipDriven     = false;
    bool             clipRootCancelActive = false;
    bool             clipRootCancelXZ     = false;
    bool             clipRootCancelY      = false;
    bool             physicalDeltaActive  = false;
    bool             pelvisClampActive    = false;
    size_t           rootBoneIdx          = size_t(-1);
    size_t           hipsBoneIdx          = size_t(-1);
    size_t           clipMotionBoneIdx    = size_t(-1);
    float            clipMotionOrigX      = 0.f;
    float            clipMotionOrigY      = 0.f;
    float            clipMotionOrigZ      = 0.f;
    float            pelvisClampMinY      = 0.f;
    float            pelvisClampNomY      = 0.f;
    float            pelvisClampDurMs     = 0.f;
    uint64_t         pelvisClampStart     = 0;

    Tempest::Matrix4x4 pos                = Tempest::Matrix4x4::mkIdentity();
    float              floorY             = 0.f;
    uint64_t           lastTick           = 0;
    uint64_t           prevShownTick      = 0;
    uint64_t           prevPostIkTick     = 0;
    uint64_t           returnStartTick    = 0;
    uint64_t           returnDurationMs   = 180;
    uint64_t           activeClipDriveGen = 1;
    uint64_t           activeClipOrigin   = 0;
    const Animation::Sequence* activeClipSeq = nullptr;
    Animation::Sequence        returnSeq;

    AnimBlend blend;
    AnimBlend returnBlend;

    std::array<uint8_t, MaxBones>                                  upperBodyMask{};
    std::unordered_map<std::string, std::array<uint8_t, MaxBones>> customMasks;
    std::array<OverlaySlot, MaxOverlaySlots>                       overlaySlots{};

    std::array<asset::AnimationSample, MaxBones> bindSamples{};
    std::array<asset::AnimationSample, MaxBones> raw{};
    std::array<asset::AnimationSample, MaxBones> base{};
    std::array<asset::AnimationSample, MaxBones> composedLocal{};
    std::array<asset::AnimationSample, MaxBones> prevShown{};
    std::array<asset::AnimationSample, MaxBones> prevPostIk{};
    std::array<asset::AnimationSample, MaxBones> returnRaw{};
    std::array<asset::AnimationSample, MaxBones> returnShown{};
    std::array<Tempest::Matrix4x4, MaxBones>     tr{};
    std::array<Tempest::Matrix4x4, MaxBones>     physicalTr{};

    std::array<Tempest::Matrix4x4, MaxShadowBones> shadowTr{};

    FootIk                        ik;
    Lean                          lean;
    Reach                         reach;
    Gaze                          gaze;
    Flinch                        flinch;
    MotionMatchBank::FootContacts footContacts{};
  };

struct BaselineOverlayState final {
  std::unordered_map<std::string, std::array<uint8_t, XsomaPose::MaxBones>> customMasks;
  std::array<BaselineInlineXsomaPose::OverlaySlot, XsomaPose::MaxOverlaySlots> slots{};
  };

// ============================================================================
// Synthetic 110-node X-SOMA RenderRig + 31-node HUMANS.MDH Fixtures
// ============================================================================

Tempest::Matrix4x4 makeOffset(float x, float y, float z, float yawDeg = 0.f) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  if(yawDeg != 0.f)
    m.rotateOY(yawDeg);
  return m;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4  out{};
  const float* d = m.data();
  for(unsigned col = 0; col < 4; ++col)
    out.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
  return out;
  }

bool floatExact(float x, float y) {
  return std::memcmp(&x, &y, sizeof(float)) == 0;
  }

bool sampleExact(const asset::AnimationSample& a, const asset::AnimationSample& b) {
  return floatExact(a.position.x, b.position.x) &&
         floatExact(a.position.y, b.position.y) &&
         floatExact(a.position.z, b.position.z) &&
         floatExact(a.rotation.w, b.rotation.w) &&
         floatExact(a.rotation.x, b.rotation.x) &&
         floatExact(a.rotation.y, b.rotation.y) &&
         floatExact(a.rotation.z, b.rotation.z);
  }

bool matricesExact(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  return std::memcmp(a.data(), b.data(), 16 * sizeof(float)) == 0;
  }

asset::ModelHierarchy buildXSomaHierarchy(bool headUnderHips = false) {
  asset::ModelHierarchy src{};
  auto addNode = [&](const char* nodeName, int16_t parent, float x, float y, float z) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.parent_index = parent;
    n.name         = nodeName;
    n.transform    = toAssetMat4(makeOffset(x, y, z));
    src.nodes.push_back(std::move(n));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root  = addNode("Root", -1, 0.f, 0.f, 0.f);
  const int16_t hips  = addNode("Hips", root, 0.f, 100.f, 0.f);
  const int16_t s1    = addNode("Spine1", hips, 0.f, 6.f, 0.f);
  const int16_t s2    = addNode("Spine2", s1, 0.f, 8.f, 0.f);
  const int16_t chest = addNode("Chest", s2, 0.f, 8.f, 0.f);
  const int16_t neck1 = addNode("Neck1", chest, 0.f, 28.f, 0.f);
  (void)addNode("Neck2", neck1, 0.f, 8.f, 0.f);
  const int16_t head  = addNode("Head", headUnderHips ? hips : neck1, 0.f, 15.f, 0.f);
  (void)addNode("HeadEnd", head, 0.f, 17.f, 0.f);
  (void)addNode("Jaw", head, 0.f, 3.f, 0.f);
  (void)addNode("LeftEye", head, -3.5f, 8.5f, 4.6f);
  (void)addNode("RightEye", head, 3.5f, 8.5f, 4.6f);

  auto addArm = [&](const char* side, float sgn) {
    const int16_t sh = addNode((std::string(side) + "Shoulder").c_str(), chest, sgn * 5.f, 25.f, 0.f);
    const int16_t ar = addNode((std::string(side) + "Arm").c_str(), sh, sgn * 17.5f, 0.f, 0.f);
    const int16_t fa = addNode((std::string(side) + "ForeArm").c_str(), ar, sgn * 28.5f, 0.f, 0.f);
    const int16_t ha = addNode((std::string(side) + "Hand").c_str(), fa, sgn * 26.8f, 0.f, 0.f);

    const int16_t t1 = addNode((std::string(side) + "HandThumb1").c_str(), ha, sgn * 2.f, 0.f, 2.f);
    const int16_t t2 = addNode((std::string(side) + "HandThumb2").c_str(), t1, sgn * 4.f, 0.f, 0.f);
    const int16_t t3 = addNode((std::string(side) + "HandThumb3").c_str(), t2, sgn * 3.f, 0.f, 0.f);
    (void)addNode((std::string(side) + "HandThumbEnd").c_str(), t3, sgn * 3.f, 0.f, 0.f);

    for(const char* fn : {"Index", "Middle", "Ring", "Pinky"}) {
      int16_t p = ha;
      for(int k = 1; k <= 4; ++k)
        p = addNode((std::string(side) + "Hand" + fn + std::to_string(k)).c_str(), p, sgn * 3.f, 0.f, 0.f);
      (void)addNode((std::string(side) + "Hand" + fn + "End").c_str(), p, sgn * 2.f, 0.f, 0.f);
      }

    for(int k = 1; k <= 4; ++k)
      (void)addNode((std::string(side) + "ForeArmTwist" + std::to_string(k)).c_str(), fa, sgn * float(k) * 5.f, 0.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      (void)addNode((std::string(side) + "ArmTwist" + std::to_string(k)).c_str(), ar, sgn * float(k) * 5.f, 0.f, 0.f);
    };
  addArm("Left", -1.f);
  addArm("Right", 1.f);

  auto addLeg = [&](const char* side, float sgn) {
    const int16_t lg = addNode((std::string(side) + "Leg").c_str(), hips, sgn * 11.f, -8.f, 0.f);
    const int16_t sh = addNode((std::string(side) + "Shin").c_str(), lg, 0.f, -46.f, 4.f);
    const int16_t ft = addNode((std::string(side) + "Foot").c_str(), sh, 0.f, -46.f, -4.f);
    const int16_t tb = addNode((std::string(side) + "ToeBase").c_str(), ft, 0.f, 0.f, 13.f);
    (void)addNode((std::string(side) + "ToeEnd").c_str(), tb, 0.f, 0.f, 7.f);
    for(int k = 1; k <= 4; ++k)
      (void)addNode((std::string(side) + "ShinTwist" + std::to_string(k)).c_str(), sh, 0.f, -float(k) * 9.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      (void)addNode((std::string(side) + "LegTwist" + std::to_string(k)).c_str(), lg, 0.f, -float(k) * 9.f, 0.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);

  require(src.nodes.size() == 110, "synthetic X-SOMA hierarchy must have exact 110 nodes");
  src.bbox.min       = {-40.f, 0.f, -40.f};
  src.bbox.max       = { 40.f, 190.f, 40.f};
  src.collision_bbox = src.bbox;
  return src;
  }

asset::ModelHierarchy buildHumansHierarchy() {
  asset::ModelHierarchy h{};
  h.bbox           = {{-60.f, 0.f, -60.f}, {60.f, 190.f, 60.f}};
  h.collision_bbox = h.bbox;

  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.name         = name;
    n.parent_index = parent;
    n.transform    = toAssetMat4(makeOffset(tx, ty, tz));
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root   = add("BIP01", -1, 0.f, 0.f, 0.f);
  const int16_t pelvis = add("BIP01 PELVIS", root, 0.f, 100.f, 0.f);
  const int16_t spine  = add("BIP01 SPINE", pelvis, 0.f, 8.f, 0.f);
  const int16_t spine1 = add("BIP01 SPINE1", spine, 0.f, 10.f, 0.f);
  const int16_t spine2 = add("BIP01 SPINE2", spine1, 0.f, 12.f, 0.f);
  const int16_t neck   = add("BIP01 NECK", spine2, 0.f, 24.f, 0.f);
  add("BIP01 HEAD", neck, 0.f, 15.f, 0.f);

  const int16_t lClav = add("BIP01 L CLAVICLE", spine2, -5.f, 20.f, 0.f);
  const int16_t lUp   = add("BIP01 L UPPERARM", lClav, -15.f, 0.f, 0.f);
  const int16_t lFa   = add("BIP01 L FOREARM", lUp, -28.f, 0.f, 0.f);
  const int16_t lHand = add("BIP01 L HAND", lFa, -26.f, 0.f, 0.f);
  add("BIP01 L FINGER0", lHand, -4.f, 0.f, 0.f);
  add("ZS_LEFTHAND", lHand, 0.f, 0.f, 0.f);
  add("ZS_LEFTARM", lFa, 0.f, 0.f, 0.f);

  const int16_t rClav = add("BIP01 R CLAVICLE", spine2, 5.f, 20.f, 0.f);
  const int16_t rUp   = add("BIP01 R UPPERARM", rClav, 15.f, 0.f, 0.f);
  const int16_t rFa   = add("BIP01 R FOREARM", rUp, 28.f, 0.f, 0.f);
  const int16_t rHand = add("BIP01 R HAND", rFa, 26.f, 0.f, 0.f);
  add("BIP01 R FINGER0", rHand, 4.f, 0.f, 0.f);
  add("ZS_RIGHTHAND", rHand, 0.f, 0.f, 0.f);

  const int16_t lTh = add("BIP01 L THIGH", pelvis, -11.f, -8.f, 0.f);
  const int16_t lCa = add("BIP01 L CALF", lTh, 0.f, -45.f, 0.f);
  const int16_t lFt = add("BIP01 L FOOT", lCa, 0.f, -43.f, 0.f);
  add("BIP01 L TOE0", lFt, 0.f, -4.f, 13.f);

  const int16_t rTh = add("BIP01 R THIGH", pelvis, 11.f, -8.f, 0.f);
  const int16_t rCa = add("BIP01 R CALF", rTh, 0.f, -45.f, 0.f);
  const int16_t rFt = add("BIP01 R FOOT", rCa, 0.f, -43.f, 0.f);
  add("BIP01 R TOE0", rFt, 0.f, -4.f, 13.f);

  add("ZS_SWORD", pelvis, -15.f, 0.f, 0.f);
  add("ZS_BOW", spine2, 0.f, 5.f, -15.f);
  add("ZS_SHIELD", spine2, 0.f, 0.f, -15.f);

  require(h.nodes.size() == 31, "synthetic HUMANS.MDH hierarchy must have exact 31 nodes");
  return h;
  }

RenderRigSpec buildSyntheticXSomaRigSpec() {
  RenderRigSpec spec;
  spec.name       = "HUM_RIG_SOMA";
  spec.skeleton   = "HUM_RIG_SOMA.MDH";
  spec.source     = "HUMANS.MDH";
  spec.rootBone   = "Hips";
  spec.rootSource = "BIP01 PELVIS";
  spec.rootKnees  = true;

  auto map = [&](const char* rigBone, const char* srcBone) {
    RenderRigSpec::Bone b;
    b.name   = rigBone;
    b.source = srcBone;
    b.align  = IkMath::Quat{1.f, 0.f, 0.f, 0.f};
    spec.bones.push_back(std::move(b));
    };
  map("Root",          "BIP01");
  map("Hips",          "BIP01 PELVIS");
  map("Spine1",        "BIP01 SPINE");
  map("Spine2",        "BIP01 SPINE1");
  map("Chest",         "BIP01 SPINE2");
  map("Neck1",         "BIP01 NECK");
  map("Head",          "BIP01 HEAD");
  map("LeftShoulder",  "BIP01 L CLAVICLE");
  map("LeftArm",       "BIP01 L UPPERARM");
  map("LeftForeArm",   "BIP01 L FOREARM");
  map("LeftHand",      "BIP01 L HAND");
  map("RightShoulder", "BIP01 R CLAVICLE");
  map("RightArm",      "BIP01 R UPPERARM");
  map("RightForeArm",  "BIP01 R FOREARM");
  map("RightHand",     "BIP01 R HAND");
  map("LeftLeg",       "BIP01 L THIGH");
  map("LeftShin",      "BIP01 L CALF");
  map("LeftFoot",      "BIP01 L FOOT");
  map("LeftToeBase",   "BIP01 L TOE0");
  map("RightLeg",      "BIP01 R THIGH");
  map("RightShin",     "BIP01 R CALF");
  map("RightFoot",     "BIP01 R FOOT");
  map("RightToeBase",  "BIP01 R TOE0");

  auto addLeg = [&](const char* thigh, const char* calf, const char* foot, const char* ball,
                    const char* srcFoot, const char* srcKnee) {
    RenderRigSpec::Leg l;
    l.thigh      = thigh;
    l.calf       = calf;
    l.foot       = foot;
    l.ball       = ball;
    l.sourceFoot = srcFoot;
    l.sourceKnee = srcKnee;
    spec.legs.push_back(std::move(l));
    };
  addLeg("LeftLeg",  "LeftShin",  "LeftFoot",  "LeftToeBase",  "BIP01 L FOOT", "BIP01 L CALF");
  addLeg("RightLeg", "RightShin", "RightFoot", "RightToeBase", "BIP01 R FOOT", "BIP01 R CALF");

  auto addArm = [&](const char* upper, const char* lower, const char* hand, const char* srcHand) {
    RenderRigSpec::Arm a;
    a.upper      = upper;
    a.lower      = lower;
    a.hand       = hand;
    a.sourceHand = srcHand;
    spec.arms.push_back(std::move(a));
    };
  addArm("LeftArm",  "LeftForeArm",  "LeftHand",  "BIP01 L HAND");
  addArm("RightArm", "RightForeArm", "RightHand", "BIP01 R HAND");

  auto addSocket = [&](const char* source, const char* bone) {
    RenderRigSpec::Socket s;
    s.source = source;
    s.bone   = bone;
    s.offset = Tempest::Matrix4x4::mkIdentity();
    spec.sockets.push_back(std::move(s));
    };
  addSocket("ZS_RIGHTHAND", "RightHand");
  addSocket("ZS_LEFTHAND",  "LeftHand");
  return spec;
  }

struct ClipBundle final {
  Animation::Sequence             seq;
  std::shared_ptr<Animation::XsomaClipData> clip;
  };

ClipBundle makeXsomaClip(const Skeleton& skel,
                         std::string_view name,
                         uint32_t layer,
                         std::vector<std::string_view> targetBones,
                         std::string_view maskRootBone,
                         uint64_t blendInMs,
                         uint64_t blendOutMs,
                         uint32_t numFrames,
                         float fpsRate,
                         bool loop,
                         float baseAngleRad,
                         bool rootMotion = false) {
  ClipBundle b{};
  b.seq.name     = std::string(name);
  b.seq.layer    = layer;
  b.seq.animCls  = loop ? Animation::Loop : Animation::Transition;
  b.seq.blendIn  = blendInMs;
  b.seq.blendOut = blendOutMs;

  auto c = std::make_shared<Animation::XsomaClipData>();
  c->key              = "HUM_RIG_SOMA:" + b.seq.name;
  c->skeletonName     = "HUM_RIG_SOMA.MDH";
  c->layerMask        = layer > 1 ? Animation::XsomaClipData::LayerMask::UpperBody
                                  : Animation::XsomaClipData::LayerMask::FullBody;
  c->maskRootBone     = std::string(maskRootBone);
  c->loop             = loop;
  c->blendInMs        = blendInMs;
  c->blendOutMs       = blendOutMs;
  c->timing.numFrames = numFrames;
  c->timing.fpsRate   = fpsRate;
  c->timing.sparse    = (fpsRate < AnimSample::SparseRate && numFrames >= 3);
  c->timing.hasMoveTr = rootMotion;
  if(rootMotion)
    c->timing.moveTr = {0.f, 0.f, 80.f};

  for(std::string_view bn : targetBones) {
    const size_t idx = skel.findNode(bn);
    if(idx < skel.nodes.size())
      c->xsomaNodeIndex.push_back(uint32_t(idx));
    }

  const size_t idSize = c->xsomaNodeIndex.size();
  c->xsomaSamples.resize(size_t(numFrames) * idSize);
  for(uint32_t f = 0; f < numFrames; ++f) {
    const float u = numFrames > 1 ? float(f) / float(numFrames - 1) : 0.f;
    for(size_t ci = 0; ci < idSize; ++ci) {
      const size_t boneIdx = c->xsomaNodeIndex[ci];
      asset::AnimationSample s = sampleFromLocalMatrixBaseline(skel.nodes[boneIdx].tr);
      const float ang = baseAngleRad * (0.35f + 0.65f * std::sin(u * kPi + float(ci) * 0.4f));
      s.rotation      = asset::Quat(std::cos(ang * 0.5f), std::sin(ang * 0.5f), 0.f, 0.f);
      if(rootMotion && boneIdx == skel.findNode("Root"))
        s.position.z += 80.f * u;
      c->xsomaSamples[size_t(f) * idSize + ci] = s;
      }
    }

  b.clip      = c;
  b.seq.xsoma = c;
  return b;
  }

struct TempFileGuard final {
  std::filesystem::path path;
  explicit TempFileGuard(std::filesystem::path p) : path(std::move(p)) {}
  ~TempFileGuard() {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    }
  TempFileGuard(const TempFileGuard&)            = delete;
  TempFileGuard& operator=(const TempFileGuard&) = delete;
  };

void writeSyntheticParkourBank(const std::filesystem::path& outPath, size_t framesPerClip = 16) {
  constexpr size_t J = 65;
  constexpr size_t D = MotionMatchBank::FeatDim;
  const size_t numClips  = 2;
  const size_t numFrames = framesPerClip * numClips;
  const size_t numBlocks = (numFrames + MotionMatchBank::BlockSize - 1) / MotionMatchBank::BlockSize;

  static const char* kBones[J] = {
    "Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "HeadEnd", "Jaw",
    "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
    "LeftHandThumb1", "LeftHandThumb2", "LeftHandThumb3",
    "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3", "LeftHandIndex4",
    "LeftHandMiddle1", "LeftHandMiddle2", "LeftHandMiddle3", "LeftHandMiddle4",
    "LeftHandRing1", "LeftHandRing2", "LeftHandRing3", "LeftHandRing4",
    "LeftHandPinky1", "LeftHandPinky2", "LeftHandPinky3", "LeftHandPinky4",
    "RightShoulder", "RightArm", "RightForeArm", "RightHand",
    "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
    "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandIndex4",
    "RightHandMiddle1", "RightHandMiddle2", "RightHandMiddle3", "RightHandMiddle4",
    "RightHandRing1", "RightHandRing2", "RightHandRing3", "RightHandRing4",
    "RightHandPinky1", "RightHandPinky2", "RightHandPinky3", "RightHandPinky4",
    "LeftLeg", "LeftShin", "LeftFoot", "LeftToeBase", "LeftToeEnd",
    "RightLeg", "RightShin", "RightFoot", "RightToeBase", "RightToeEnd",
    };

  std::vector<float> metaFps    = {60.f};
  std::vector<float> clipRanges = {0.f, float(framesPerClip), float(framesPerClip), float(framesPerClip)};
  std::vector<float> clipFlags  = {
    float(MotionMatchBank::Loop | MotionMatchBank::Idle),
    float(MotionMatchBank::Loop | MotionMatchBank::Walk)
    };
  std::vector<float> rd(numFrames * 4, 0.f);
  std::vector<float> hips(numFrames * 3, 0.f);
  std::vector<float> quats(numFrames * J * 4, 0.f);
  std::vector<float> contacts(numFrames * 4, 0.f);
  std::vector<float> feats(numFrames * D, 0.f);
  std::vector<float> fmean(D, 0.f);
  std::vector<float> fstd(D, 1.f);
  std::vector<float> bmin(numBlocks * D, std::numeric_limits<float>::max());
  std::vector<float> bmax(numBlocks * D, std::numeric_limits<float>::lowest());

  for(size_t f = 0; f < numFrames; ++f) {
    const bool isWalk = f >= framesPerClip;
    const size_t localF = f % framesPerClip;
    const float phase = float(localF) / float(std::max<size_t>(framesPerClip - 1, 1));
    rd[f * 4 + 2]   = isWalk ? 2.5f : 0.f;
    hips[f * 3 + 1] = 100.f;
    for(size_t j = 0; j < J; ++j)
      quats[(f * J + j) * 4 + 0] = 1.f;
    if(isWalk) {
      const float ang = 0.5f * phase;
      quats[(f * J + 55) * 4 + 0] = std::cos(ang * 0.5f);
      quats[(f * J + 55) * 4 + 1] = std::sin(ang * 0.5f);
      }
    contacts[f * 4 + 0] = 1.f;
    contacts[f * 4 + 2] = 1.f;
    for(size_t d = 0; d < D; ++d) {
      const float v = isWalk ? (1.0f + 0.05f * float(d)) : 0.f;
      feats[f * D + d] = v;
      const size_t b = f / MotionMatchBank::BlockSize;
      bmin[b * D + d] = std::min(bmin[b * D + d], v);
      bmax[b * D + d] = std::max(bmax[b * D + d], v);
      }
    }

  struct TSpec { const char* name; std::vector<size_t> shape; const std::vector<float>* data; };
  const std::vector<TSpec> specs = {
    {"meta_fps", {1}, &metaFps},
    {"clip_ranges", {numClips, 2}, &clipRanges},
    {"clip_flags", {numClips}, &clipFlags},
    {"root_delta", {numFrames, 4}, &rd},
    {"hips_local_pos", {numFrames, 3}, &hips},
    {"joint_quats", {numFrames, J, 4}, &quats},
    {"foot_contacts", {numFrames, 4}, &contacts},
    {"features", {numFrames, D}, &feats},
    {"feat_mean", {D}, &fmean},
    {"feat_std", {D}, &fstd},
    {"block_min", {numBlocks, D}, &bmin},
    {"block_max", {numBlocks, D}, &bmax},
    };

  size_t offset = 0;
  std::string hdr = "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"fps\":60.0,"
                    "\"num_clips\":2,\"num_frames\":" + std::to_string(numFrames) +
                    ",\"num_joints\":65,\"block_size\":16,\"bone_names\":[";
  for(size_t j = 0; j < J; ++j) {
    if(j > 0)
      hdr += ",";
    hdr += std::string("\"") + kBones[j] + "\"";
    }
  hdr += "],\"clip_names\":[\"MM_IDLE\",\"MM_WALK\"],\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"tensors\":[";
  for(size_t i = 0; i < specs.size(); ++i) {
    if(i > 0)
      hdr += ",";
    const size_t nbytes = specs[i].data->size() * sizeof(float);
    hdr += "{\"name\":\"" + std::string(specs[i].name) + "\",\"dtype\":\"float32\",\"shape\":[";
    for(size_t s = 0; s < specs[i].shape.size(); ++s) {
      if(s > 0)
        hdr += ",";
      hdr += std::to_string(specs[i].shape[s]);
      }
    hdr += "],\"offset\":" + std::to_string(offset) + ",\"nbytes\":" + std::to_string(nbytes) + "}";
    offset += nbytes;
    }
  hdr += "],\"data_nbytes\":" + std::to_string(offset) + "}\n";

  std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
  require(bool(out), "cannot write synthetic locomatch bank");
  out.write(hdr.data(), std::streamsize(hdr.size()));
  for(const auto& sp : specs)
    out.write(reinterpret_cast<const char*>(sp.data->data()), std::streamsize(sp.data->size() * sizeof(float)));
  require(bool(out), "failed writing synthetic locomatch bank");
  }

struct RigContext final {
  Skeleton                   humSkel;
  std::unique_ptr<RenderRig> renderRig;

  explicit RigContext(bool headUnderHips = false)
    : humSkel(buildHumansHierarchy(), nullptr, "HUMANS.MDH") {
    const auto xh = buildXSomaHierarchy(headUnderHips);
    asset::ModelHierarchy humSrc{};
    humSrc.nodes.reserve(humSkel.nodes.size());
    for(const auto& node : humSkel.nodes) {
      asset::ModelHierarchyNode hn{};
      hn.name         = node.name;
      hn.parent_index = (node.parent < humSkel.nodes.size()) ? int16_t(node.parent) : int16_t(-1);
      hn.transform    = toAssetMat4(node.tr);
      humSrc.nodes.push_back(std::move(hn));
      }
    renderRig = RenderRig::build(buildSyntheticXSomaRigSpec(), xh, humSrc);
    require(renderRig != nullptr, "synthetic 110-node X-SOMA RenderRig must build");
    }

  const Skeleton& xsomaSkel() const { return renderRig->skeleton(); }
  };

void primeSkeletonCaches(const RigContext& ctx) {
  auto primer = std::make_unique<XsomaPose>();
  primer->bind(ctx.renderRig.get(), &ctx.humSkel);
  require(!primer->hasOverlayStateAllocated(),
          "priming Skeleton RigCacheSlots via XsomaPose::bind must not allocate OverlayState");
  }

// Warms XsomaPose::blend and XsomaPose::returnBlend vector capacities without touching OverlayState.
void warmXsomaPoseBlendCapacities(XsomaPose& xp, const RigContext& ctx, const ClipBundle& locoClip,
                                  const Tempest::Matrix4x4& worldPos) {
  xp.bind(ctx.renderRig.get(), &ctx.humSkel);
  std::vector<Tempest::Matrix4x4> pal(xp.boneCount(), Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < pal.size(); ++i)
    pal[i] = worldPos * ctx.xsomaSkel().tr[i];
  xp.beginFromWorldPalette(worldPos, pal.data(), pal.size(), 100);
  xp.evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 116, worldPos);
  xp.evaluateXsomaClip(locoClip.seq, *locoClip.clip, 16, false, 132, worldPos);
  xp.evaluateClipSamples(xp.baseSamples(), xp.boneCount(), true, 140, worldPos);
  xp.beginReturnToLayer2B(156, false, 180, false);
  (void)xp.blendReturnPalette(worldPos, pal.data(), pal.size(), 172);
  xp.bind(ctx.renderRig.get(), &ctx.humSkel);
  require(!xp.hasOverlayStateAllocated(), "warming blend/returnBlend must leave OverlayState unallocated");
  }

// ============================================================================
// 1. Static Traits, Layout & Footprint
// ============================================================================

void testLayoutAndFootprint() {
  const size_t baselineBytes     = sizeof(BaselineInlineXsomaPose);
  const size_t xsomaPoseBytes    = sizeof(XsomaPose);
  const size_t overlayBytes      = XsomaOverlayLazyContract::overlayStateBytes();
  const size_t baseOverlayBytes  = sizeof(BaselineOverlayState);
  const size_t savedBytes        = (baselineBytes > xsomaPoseBytes) ? (baselineBytes - xsomaPoseBytes) : 0;

  std::printf("XsomaPose lazy OverlayState footprint: sizeof(BaselineInlineXsomaPose)=%zu B -> "
              "sizeof(XsomaPose)=%zu B (saved %zu B) | sizeof(OverlayState)=%zu B "
              "(BaselineOverlayState=%zu B)\n",
              baselineBytes, xsomaPoseBytes, savedBytes, overlayBytes, baseOverlayBytes);

  require(xsomaPoseBytes <= 60000, "sizeof(XsomaPose) must be <= 60000 B after lazy OverlayState extraction");
  require(xsomaPoseBytes + 40000 < baselineBytes,
          "XsomaPose must save > 40000 B vs BaselineInlineXsomaPose");
  require(overlayBytes >= 44000, "sizeof(XsomaPose::OverlayState) must be >= 44000 B");
  require(baseOverlayBytes >= 44000, "sizeof(BaselineOverlayState) must be >= 44000 B");

  auto xpDefault = std::make_unique<XsomaPose>();
  require(!xpDefault->hasOverlayStateAllocated() &&
          XsomaOverlayLazyContract::overlayPtr(*xpDefault) == nullptr,
          "default-constructed XsomaPose must have OverlayState unallocated");
  }

// ============================================================================
// 2. Zero-Alloc Idle & Locomotion Invariants
// ============================================================================

void testZeroAllocIdleAndLocomotionInvariants() {
  const RigContext ctx;
  primeSkeletonCaches(ctx);

  const ClipBundle locoClip = makeXsomaClip(
      ctx.xsomaSkel(), "LOCO_WALK", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 150, 150, 9, 25.f, true, 0.25f, true);
  const ClipBundle ovClipValid = makeXsomaClip(
      ctx.xsomaSkel(), "T_OV_VALID", 2,
      {"Spine1", "Chest", "RightArm", "RightForeArm", "RightHand"},
      "Spine1", 150, 250, 5, 25.f, false, 0.6f, false);

  // Invalid overlay variants
  Animation::Sequence seqNoClip{};
  seqNoClip.name  = "NO_CLIP";
  seqNoClip.layer = 2;

  Animation::XsomaClipData clipZeroFrames = *ovClipValid.clip;
  clipZeroFrames.timing.numFrames         = 0;

  Animation::XsomaClipData clipEmptyNodes = *ovClipValid.clip;
  clipEmptyNodes.xsomaNodeIndex.clear();

  Animation::XsomaClipData clipTruncated = *ovClipValid.clip;
  clipTruncated.xsomaSamples.resize(1);

  const Tempest::Matrix4x4 worldPos = makeOffset(250.f, 0.f, -140.f, 20.f);
  std::vector<Tempest::Matrix4x4> pal(ctx.renderRig->bones(), Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < pal.size(); ++i)
    pal[i] = worldPos * ctx.xsomaSkel().tr[i];
  std::vector<Tempest::Matrix4x4> shadowSrc = ctx.humSkel.tr;

  // A) Unconditionally 0-alloc ops (brand-new XsomaPose, no blend warmup)
  {
    auto xp = std::make_unique<XsomaPose>();
    const XsomaPose::OverlayInput validOv{&ovClipValid.seq, ovClipValid.clip.get(), 10, 0, 1.f};
    const XsomaPose::OverlayInput invalidInputs[5] = {
      {nullptr,           ovClipValid.clip.get(), 1, 0, 1.f},
      {&seqNoClip,        nullptr,                2, 0, 1.f},
      {&ovClipValid.seq,  &clipZeroFrames,        3, 0, 1.f},
      {&ovClipValid.seq,  &clipEmptyNodes,        4, 0, 1.f},
      {&ovClipValid.seq,  &clipTruncated,         5, 0, 1.f},
      };

    uint64_t unboundAllocs = 0, unboundBytes = 0;
    {
      ScopedAllocCounter c(unboundAllocs, unboundBytes);
      XsomaPose stackXp;
      require(!stackXp.hasOverlayStateAllocated(), "stack XsomaPose must not allocate OverlayState");
      stackXp.bind(nullptr, nullptr);
      require(!stackXp.hasActiveOverlays(), "unbound hasActiveOverlays must be false");
      stackXp.clearOverlays(false, 100);
      stackXp.clearOverlays(true, 116);
      stackXp.evaluateOverlays(nullptr, 0, 132);
      stackXp.evaluateOverlays(&validOv, 1, 148);
      stackXp.flushSkeleton();
      (void)stackXp.syncShadowBasePose();
      (void)stackXp.applyPhysicalDelta(shadowSrc.data(), shadowSrc.size());
      (void)stackXp.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
      require(!stackXp.isUpperBodyBone(0), "unbound isUpperBodyBone must be false");
      stackXp.beginReturnToLayer2B(164, false, 180, false);
      (void)stackXp.blendReturnPalette(worldPos, pal.data(), pal.size(), 180);
      require(!stackXp.hasOverlayStateAllocated(), "unbound ops must leave OverlayState null");
    }
    if(kCanCountAllocs)
      require(unboundAllocs == 0 && unboundBytes == 0,
              "unbound XsomaPose ops must perform 0 heap allocs");

    // Cold bind -> cold beginFromWorldPalette -> cold beginReturnToLayer2B must leave OverlayState unallocated
    xp->bind(ctx.renderRig.get(), &ctx.humSkel);
    require(!xp->hasOverlayStateAllocated(), "cold bind(rig, skel) must not allocate OverlayState");
    xp->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 200);
    require(!xp->hasOverlayStateAllocated(), "cold beginFromWorldPalette must not allocate OverlayState");
    xp->beginReturnToLayer2B(216, false, 180, false);
    require(!xp->hasOverlayStateAllocated(), "cold beginReturnToLayer2B must not allocate OverlayState");

    // Now test unconditionally 0-alloc bound ops while OverlayState is unallocated
    uint64_t boundAllocs = 0, boundBytes = 0;
    {
      ScopedAllocCounter c(boundAllocs, boundBytes);
      require(!xp->hasActiveOverlays(), "idle bound hasActiveOverlays must be false");
      xp->evaluateOverlays(nullptr, 0, 232);
      xp->evaluateOverlays(&validOv, 0, 248);
      xp->evaluateOverlays(nullptr, 3, 264);
      xp->evaluateOverlays(invalidInputs, 5, 280);
      xp->clearOverlays(false, 296);
      xp->clearOverlays(true, 312);
      for(size_t i = 0; i <= xp->boneCount(); ++i)
        (void)xp->isUpperBodyBone(i);
      xp->flushSkeleton();
      (void)xp->syncShadowBasePose();
      (void)xp->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size());
      (void)xp->fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
      xp->bind(nullptr, nullptr);
      require(!xp->hasOverlayStateAllocated(), "bound 0-alloc ops + unbind must leave OverlayState null");
    }
    if(kCanCountAllocs)
      require(boundAllocs == 0 && boundBytes == 0,
              "bound invalid/empty/no-overlay XsomaPose ops and bind(nullptr, nullptr) must perform 0 heap allocs");
  }

  // B) Warm 0-alloc locomotion & return invariants (including MotionMatcher, clip samples, xsoma clip, return)
  {
    const std::filesystem::path tmpBankPath =
        std::filesystem::temp_directory_path() /
        ("gothic_xsoma_ov_lazy_mm_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx))) + ".parkourclips");
    TempFileGuard bankGuard(tmpBankPath);
    writeSyntheticParkourBank(tmpBankPath, 16);

    MotionMatchBank bank;
    require(bank.load(tmpBankPath), "synthetic MotionMatchBank must load");
    MotionMatcher matcher;
    require(matcher.bind(&bank, ctx.xsomaSkel()), "MotionMatcher must bind to 110-node X-SOMA skeleton");

    MotionMatchQuery mmQuery{};
    mmQuery.desiredVelCmS = {0.f, 145.f};
    mmQuery.futurePosCm   = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};

    auto xp = std::make_unique<XsomaPose>();
    warmXsomaPoseBlendCapacities(*xp, ctx, locoClip, worldPos);

    std::array<asset::AnimationSample, XsomaPose::MaxBones> rawSamples{};
    for(size_t i = 0; i < xp->boneCount(); ++i)
      rawSamples[i] = xp->baseSamples()[i];

    // Prime MotionMatcher once so any internal step state is settled
    const auto warmStep0 = matcher.step(1.f / 60.f, mmQuery, true);
    require(warmStep0.valid, "MotionMatcher step must succeed");

    uint64_t warmAllocs = 0, warmBytes = 0;
    {
      ScopedAllocCounter c(warmAllocs, warmBytes);
      // Warm re-bind
      xp->bind(ctx.renderRig.get(), &ctx.humSkel);
      require(!xp->hasOverlayStateAllocated(), "warm re-bind must keep OverlayState null");

      // Warm beginFromWorldPalette
      xp->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 1000);
      require(!xp->hasOverlayStateAllocated(), "warm beginFromWorldPalette must keep OverlayState null");

      // Warm MotionMatch + evaluateOverlays(nullptr, 0)
      for(int f = 0; f < 6; ++f) {
        const auto step = matcher.step(1.f / 60.f, mmQuery, false);
        xp->evaluateMotionMatch(matcher, step, uint64_t(1016 + f * 16), worldPos);
        xp->evaluateOverlays(nullptr, 0, uint64_t(1016 + f * 16));
        xp->flushSkeleton();
        require(!xp->hasOverlayStateAllocated(), "MotionMatch locomotion must keep OverlayState null");
        }

      // Warm evaluateClipSamples
      for(int f = 0; f < 4; ++f) {
        xp->evaluateClipSamples(rawSamples.data(), xp->boneCount(), f == 0, uint64_t(1120 + f * 16), worldPos);
        xp->clearOverlays(false, uint64_t(1120 + f * 16));
        require(!xp->hasOverlayStateAllocated(), "evaluateClipSamples locomotion must keep OverlayState null");
        }

      // Warm evaluateXsomaClip
      for(int f = 0; f < 6; ++f) {
        xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, uint64_t(f * 16), f == 0,
                              uint64_t(1200 + f * 16), worldPos, 77);
        require(!xp->hasActiveOverlays(), "locomotion hasActiveOverlays must be false");
        require(!xp->hasOverlayStateAllocated(), "evaluateXsomaClip locomotion must keep OverlayState null");
        }

      // Warm beginReturnToLayer2B + blendReturnPalette
      xp->beginReturnToLayer2B(1312, false, 180, false);
      require(!xp->hasOverlayStateAllocated(), "warm beginReturnToLayer2B must keep OverlayState null");
      for(int f = 1; f <= 4; ++f) {
        (void)xp->blendReturnPalette(worldPos, pal.data(), pal.size(), uint64_t(1312 + f * 16));
        require(!xp->hasOverlayStateAllocated(), "blendReturnPalette must keep OverlayState null");
        }
    }
    if(kCanCountAllocs)
      require(warmAllocs == 0 && warmBytes == 0,
              "warm locomotion, MotionMatch, clip eval, and Layer 2B return must perform 0 heap allocs");
  }
  }

// ============================================================================
// 3. Cold First-Overlay Allocation & Zero-Alloc Steady/Repeated Reuse
// ============================================================================

void testColdFirstOverlayAndSteadyReuse() {
  const RigContext ctx;
  primeSkeletonCaches(ctx);

  const ClipBundle locoClip = makeXsomaClip(
      ctx.xsomaSkel(), "LOCO_WALK", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 150, 150, 9, 25.f, true, 0.25f, true);
  const ClipBundle ovDefault = makeXsomaClip(
      ctx.xsomaSkel(), "T_OV_SPINE1", 2,
      {"Spine1", "Chest", "RightShoulder", "RightArm", "RightForeArm", "RightHand"},
      "Spine1", 120, 160, 7, 25.f, false, 0.7f, false);
  const ClipBundle ovShortCustom = makeXsomaClip(
      ctx.xsomaSkel(), "T_OV_CHEST", 2,
      {"Chest", "Neck1", "Head", "RightArm", "RightHand"},
      "Chest", 120, 160, 7, 25.f, false, 0.5f, false);
  const ClipBundle ovLongCustom = makeXsomaClip(
      ctx.xsomaSkel(), "T_OV_LONG_TWIST", 2,
      {"LeftForeArmTwist1", "LeftForeArmTwist2"},
      "LeftForeArmTwist1", 120, 160, 7, 25.f, false, 0.4f, false);
  const ClipBundle ovMissingLong = makeXsomaClip(
      ctx.xsomaSkel(), "T_OV_MISSING_LONG", 2,
      {"Chest", "RightArm"},
      "NonExistentLongBoneNameOver15Chars", 120, 160, 7, 25.f, false, 0.4f, false);
  const ClipBundle ovEmptyMask = makeXsomaClip(
      ctx.xsomaSkel(), "T_OV_EMPTY_MASK", 2,
      {"Chest", "RightArm"},
      "", 120, 160, 7, 25.f, false, 0.4f, false);

  const Tempest::Matrix4x4 worldPos = makeOffset(300.f, 0.f, -200.f);
  std::vector<Tempest::Matrix4x4> pal(ctx.renderRig->bones(), Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < pal.size(); ++i)
    pal[i] = worldPos * ctx.xsomaSkel().tr[i];

  auto xp = std::make_unique<XsomaPose>();
  warmXsomaPoseBlendCapacities(*xp, ctx, locoClip, worldPos);
  xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 1000, worldPos, 1);
  require(!xp->hasOverlayStateAllocated(), "pre-overlay locomotion must leave OverlayState unallocated");

  // 1) Cold first active overlay -> allocates OverlayState (>= overlayStateBytes)
  const XsomaPose::OverlayInput ovDefIn{&ovDefault.seq, ovDefault.clip.get(), 100, 0, 1.f};
  {
    uint64_t firstAllocs = 0, firstBytes = 0;
    {
      ScopedAllocCounter c(firstAllocs, firstBytes);
      xp->evaluateOverlays(&ovDefIn, 1, 1016);
    }
    require(xp->hasOverlayStateAllocated() && xp->hasActiveOverlays(),
            "first valid overlay must allocate OverlayState and activate slot");
    if(kCanCountAllocs)
      require(firstAllocs >= 1 && firstBytes >= XsomaOverlayLazyContract::overlayStateBytes(),
              "cold first overlay must allocate >= sizeof(OverlayState) bytes");
  }
  const void* const steadyPtr = XsomaOverlayLazyContract::overlayPtr(*xp);
  require(steadyPtr != nullptr, "allocated OverlayState pointer must be non-null");

  // 2) 20+ steady-state ticks across blend-in, steady, blend-out, evaluateXsomaClip, and hybrid importWorldPalette -> 0 allocs
  {
    uint64_t steadyAllocs = 0, steadyBytes = 0;
    {
      ScopedAllocCounter c(steadyAllocs, steadyBytes);
      for(int f = 1; f <= 12; ++f) {
        const uint64_t t = uint64_t(1016 + f * 20);
        const XsomaPose::OverlayInput in{&ovDefault.seq, ovDefault.clip.get(), 100, uint64_t(f * 20), 1.f};
        xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, uint64_t(f * 20), false, t, worldPos, 1);
        xp->evaluateOverlays(&in, 1, t);
        xp->flushSkeleton();
        require(XsomaOverlayLazyContract::overlayPtr(*xp) == steadyPtr,
                "steady overlay frames must reuse exact OverlayState allocation");
        }
      // Hybrid importWorldPalette + active overlay
      xp->importWorldPalette(worldPos, pal.data(), pal.size(), 1280);
      const XsomaPose::OverlayInput inHybrid{&ovDefault.seq, ovDefault.clip.get(), 100, 260, 0.8f};
      xp->evaluateOverlays(&inHybrid, 1, 1300);

      // Natural blend-out over 10 ticks
      for(int f = 0; f < 10; ++f) {
        const uint64_t t = uint64_t(1320 + f * 30);
        xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, uint64_t(300 + f * 30), false, t, worldPos, 1);
        xp->evaluateOverlays(nullptr, 0, t);
        }
      require(!xp->hasActiveOverlays() && xp->hasOverlayStateAllocated() &&
              XsomaOverlayLazyContract::overlayPtr(*xp) == steadyPtr,
              "natural blend-out must deactivate slots while retaining warmed OverlayState");
    }
    if(kCanCountAllocs)
      require(steadyAllocs == 0 && steadyBytes == 0,
              "20+ steady-state overlay ticks (blend-in, steady, hybrid, blend-out) must perform 0 heap allocs");
  }

  // 3) Repeated overlay after natural blend-out AND after clearOverlays(true) -> 0 allocs
  {
    uint64_t repeatAllocs = 0, repeatBytes = 0;
    {
      ScopedAllocCounter c(repeatAllocs, repeatBytes);
      // Re-trigger after natural blend-out
      const XsomaPose::OverlayInput ovRep1{&ovDefault.seq, ovDefault.clip.get(), 200, 0, 1.f};
      xp->evaluateOverlays(&ovRep1, 1, 1700);
      xp->evaluateOverlays(&ovRep1, 1, 1720);
      require(xp->hasActiveOverlays() && XsomaOverlayLazyContract::overlayPtr(*xp) == steadyPtr,
              "re-activated overlay must reuse OverlayState");

      // clearOverlays(true) preserves warmed OverlayState & slot capacity
      xp->clearOverlays(true, 1740);
      require(!xp->hasActiveOverlays() && xp->hasOverlayStateAllocated() &&
              XsomaOverlayLazyContract::overlayPtr(*xp) == steadyPtr,
              "clearOverlays(true) must preserve OverlayState buffer");

      // Re-trigger after clearOverlays(true)
      const XsomaPose::OverlayInput ovRep2{&ovDefault.seq, ovDefault.clip.get(), 300, 0, 1.f};
      xp->evaluateOverlays(&ovRep2, 1, 1760);
      xp->evaluateOverlays(&ovRep2, 1, 1780);
      require(xp->hasActiveOverlays() && XsomaOverlayLazyContract::overlayPtr(*xp) == steadyPtr,
              "repeated overlay after clearOverlays(true) must reuse OverlayState");
    }
    if(kCanCountAllocs)
      require(repeatAllocs == 0 && repeatBytes == 0,
              "repeated overlays after blend-out and clearOverlays(true) must perform 0 heap allocs");
  }

  // 4) MotionMatcher + active overlay steady-state 0 allocs
  {
    const std::filesystem::path tmpBankPath =
        std::filesystem::temp_directory_path() /
        ("gothic_xsoma_ov_lazy_mm_steady_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx))) + ".parkourclips");
    TempFileGuard bankGuard(tmpBankPath);
    writeSyntheticParkourBank(tmpBankPath, 16);

    MotionMatchBank bank;
    require(bank.load(tmpBankPath), "MotionMatchBank must load for steady overlay test");
    MotionMatcher matcher;
    require(matcher.bind(&bank, ctx.xsomaSkel()), "MotionMatcher must bind");

    MotionMatchQuery q{};
    q.desiredVelCmS = {0.f, 145.f};
    const auto s0 = matcher.step(1.f / 60.f, q, true);
    xp->evaluateMotionMatch(matcher, s0, 1800, worldPos);
    const XsomaPose::OverlayInput ovMm{&ovDefault.seq, ovDefault.clip.get(), 400, 0, 1.f};
    xp->evaluateOverlays(&ovMm, 1, 1800);
    // Step past blendInMs so external buffer is drained
    for(int w = 1; w <= 8; ++w) {
      const auto st = matcher.step(1.f / 60.f, q, false);
      xp->evaluateMotionMatch(matcher, st, uint64_t(1800 + w * 20), worldPos);
      xp->evaluateOverlays(&ovMm, 1, uint64_t(1800 + w * 20));
      }

    uint64_t mmAllocs = 0, mmBytes = 0;
    {
      ScopedAllocCounter c(mmAllocs, mmBytes);
      for(int f = 0; f < 6; ++f) {
        const uint64_t t = uint64_t(2000 + f * 20);
        const auto st = matcher.step(1.f / 60.f, q, false);
        xp->evaluateMotionMatch(matcher, st, t, worldPos);
        xp->evaluateOverlays(&ovMm, 1, t);
        }
    }
    if(kCanCountAllocs)
      require(mmAllocs == 0 && mmBytes == 0,
              "steady MotionMatcher + active overlay must perform 0 heap allocs");
  }

  // 5) customMasks: "", "Spine1", non-existent (>15 chars) -> 0 allocs;
  //    short "Chest" & >15-char "LeftForeArmTwist1" -> alloc on 1st use, 0 allocs on subsequent lookups
  {
    // Empty and "Spine1" must perform 0 allocs
    const XsomaPose::OverlayInput ovEmp{&ovEmptyMask.seq, ovEmptyMask.clip.get(), 500, 0, 1.f};
    const XsomaPose::OverlayInput ovSp1{&ovDefault.seq, ovDefault.clip.get(), 501, 0, 1.f};
    const XsomaPose::OverlayInput ovMiss{&ovMissingLong.seq, ovMissingLong.clip.get(), 502, 0, 1.f};

    uint64_t noInsertAllocs = 0, noInsertBytes = 0;
    {
      ScopedAllocCounter c(noInsertAllocs, noInsertBytes);
      xp->evaluateOverlays(&ovEmp, 1, 2200);
      xp->evaluateOverlays(&ovSp1, 1, 2220);
      xp->evaluateOverlays(&ovMiss, 1, 2240);
      xp->evaluateOverlays(&ovMiss, 1, 2260);
    }
    if(kCanCountAllocs)
      require(noInsertAllocs == 0 && noInsertBytes == 0,
              "empty, Spine1, and missing (>15 char) maskRootBone must perform 0 customMasks allocs");

    // First use of short custom bone "Chest" allocates map entry once, then 0 allocs
    const XsomaPose::OverlayInput ovChest{&ovShortCustom.seq, ovShortCustom.clip.get(), 503, 0, 1.f};
    uint64_t chestFirstA = 0, chestFirstB = 0;
    {
      ScopedAllocCounter c(chestFirstA, chestFirstB);
      xp->evaluateOverlays(&ovChest, 1, 2280);
    }
    if(kCanCountAllocs)
      require(chestFirstA >= 1 && chestFirstB > 0,
              "first custom maskRootBone=\"Chest\" must insert into customMasks");

    uint64_t chestWarmA = 0, chestWarmB = 0;
    {
      ScopedAllocCounter c(chestWarmA, chestWarmB);
      for(int f = 0; f < 5; ++f)
        xp->evaluateOverlays(&ovChest, 1, uint64_t(2300 + f * 20));
    }
    if(kCanCountAllocs)
      require(chestWarmA == 0 && chestWarmB == 0,
              "subsequent frames with maskRootBone=\"Chest\" must perform 0 allocs");

    // First use of >15-char custom bone "LeftForeArmTwist1" allocates once, then 0 allocs via transparent lookup
    const XsomaPose::OverlayInput ovLong{&ovLongCustom.seq, ovLongCustom.clip.get(), 504, 0, 1.f};
    uint64_t longFirstA = 0, longFirstB = 0;
    {
      ScopedAllocCounter c(longFirstA, longFirstB);
      xp->evaluateOverlays(&ovLong, 1, 2420);
    }
    if(kCanCountAllocs)
      require(longFirstA >= 1 && longFirstB > 0,
              "first custom maskRootBone=\"LeftForeArmTwist1\" (>15 chars) must insert into customMasks");

    uint64_t longWarmA = 0, longWarmB = 0;
    {
      ScopedAllocCounter c(longWarmA, longWarmB);
      for(int f = 0; f < 5; ++f)
        xp->evaluateOverlays(&ovLong, 1, uint64_t(2440 + f * 20));
    }
    if(kCanCountAllocs)
      require(longWarmA == 0 && longWarmB == 0,
              "subsequent frames with >15-char maskRootBone=\"LeftForeArmTwist1\" must perform 0 allocs (transparent string_view lookup)");
  }
  }

// ============================================================================
// 4. Lifecycle, Rebind, Copy/Move & Dangling-Pointer Safety
// ============================================================================

void testLifecycleRebindCopyMoveAndDanglingSafety() {
  const RigContext ctxA(false); // Head under Neck1 -> Chest -> Spine1
  const RigContext ctxB(true);  // Head under Hips (NOT under Chest/Spine1!)
  primeSkeletonCaches(ctxA);
  primeSkeletonCaches(ctxB);

  const ClipBundle locoA = makeXsomaClip(
      ctxA.xsomaSkel(), "LOCO_A", 1,
      {"Root", "Hips", "Spine1", "Chest", "Head"},
      "Spine1", 100, 100, 5, 25.f, true, 0.2f, false);
  const ClipBundle ovChestA = makeXsomaClip(
      ctxA.xsomaSkel(), "T_CHEST_A", 2,
      {"Chest", "Head", "RightArm"},
      "Chest", 100, 150, 5, 25.f, false, 0.8f, false);
  const ClipBundle ovChestB = makeXsomaClip(
      ctxB.xsomaSkel(), "T_CHEST_B", 2,
      {"Chest", "Head", "RightArm"},
      "Chest", 100, 150, 5, 25.f, false, 0.8f, false);

  const size_t headIdxA = ctxA.xsomaSkel().findNode("Head");
  const size_t headIdxB = ctxB.xsomaSkel().findNode("Head");
  require(headIdxA < ctxA.xsomaSkel().nodes.size() && headIdxB < ctxB.xsomaSkel().nodes.size(),
          "both synthetic skeletons must contain Head");

  const Tempest::Matrix4x4 worldPos = makeOffset(0.f, 0.f, 0.f);

  // 1) Rebind to new skeleton releases OverlayState & clears customMasks (recomputing fresh masks);
  //    bind(nullptr, nullptr) releases OverlayState with 0 allocs
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctxA.renderRig.get(), &ctxA.humSkel);
    require(xp->isUpperBodyBone(headIdxA), "in ctxA Head must be under Spine1 upperBodyMask");

    xp->evaluateXsomaClip(locoA.seq, *locoA.clip, 0, true, 1000, worldPos, 1);
    const XsomaPose::OverlayInput inA{&ovChestA.seq, ovChestA.clip.get(), 10, 0, 1.f};
    xp->evaluateOverlays(&inA, 1, 1020);
    xp->evaluateOverlays(&inA, 1, 1200);
    require(xp->hasOverlayStateAllocated() && xp->hasActiveOverlays(),
            "overlay must allocate OverlayState on ctxA");

    // In ctxA, Head is a child of Chest, so Chest-masked overlay affects Head
    const asset::AnimationSample baseHeadA     = xp->baseSamples()[headIdxA];
    const asset::AnimationSample composedHeadA = xp->composedSamples()[headIdxA];
    require(!sampleExact(baseHeadA, composedHeadA),
            "in ctxA Chest-masked overlay must affect Head");

    // Rebind to ctxB (Head is under Hips, NOT under Chest/Spine1)
    xp->bind(ctxB.renderRig.get(), &ctxB.humSkel);
    require(!xp->hasOverlayStateAllocated() && !xp->hasActiveOverlays(),
            "rebind to new rig/skeleton must release OverlayState");
    require(!xp->isUpperBodyBone(headIdxB),
            "in ctxB Head must NOT be in Spine1 upperBodyMask");

    const ClipBundle locoB = makeXsomaClip(
        ctxB.xsomaSkel(), "LOCO_B", 1,
        {"Root", "Hips", "Spine1", "Chest", "Head"},
        "Spine1", 100, 100, 5, 25.f, true, 0.2f, false);
    xp->evaluateXsomaClip(locoB.seq, *locoB.clip, 0, true, 1300, worldPos, 2);
    const XsomaPose::OverlayInput inB{&ovChestB.seq, ovChestB.clip.get(), 20, 0, 1.f};
    xp->evaluateOverlays(&inB, 1, 1320);
    xp->evaluateOverlays(&inB, 1, 1500);

    // Must have computed fresh "Chest" mask for ctxB where Head is NOT under Chest!
    require(sampleExact(xp->baseSamples()[headIdxB], xp->composedSamples()[headIdxB]),
            "after rebind to ctxB fresh customMasks[\"Chest\"] must exclude Head");

    // bind(nullptr, nullptr) releases OverlayState with 0 allocs
    uint64_t unbindAllocs = 0, unbindBytes = 0;
    {
      ScopedAllocCounter c(unbindAllocs, unbindBytes);
      xp->bind(nullptr, nullptr);
    }
    if(kCanCountAllocs)
      require(unbindAllocs == 0 && unbindBytes == 0,
              "bind(nullptr, nullptr) releasing OverlayState must perform 0 allocs");
    require(!xp->hasOverlayStateAllocated() && !xp->hasActiveOverlays() && !xp->isBound(),
            "bind(nullptr, nullptr) must release OverlayState and unbind");
  }

  // 2) clearOverlays(true) before destroying temporary Sequence/XsomaClipData (no dangling pointers)
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctxA.renderRig.get(), &ctxA.humSkel);
    xp->evaluateXsomaClip(locoA.seq, *locoA.clip, 0, true, 2000, worldPos, 1);

    {
      auto tmpBundle = std::make_unique<ClipBundle>(makeXsomaClip(
          ctxA.xsomaSkel(), "TEMP_OV", 2,
          {"Spine1", "Chest", "RightArm"},
          "Spine1", 80, 120, 5, 25.f, false, 0.9f, false));
      const XsomaPose::OverlayInput inTmp{&tmpBundle->seq, tmpBundle->clip.get(), 777, 0, 1.f};
      xp->evaluateOverlays(&inTmp, 1, 2020);
      xp->evaluateOverlays(&inTmp, 1, 2120);
      require(xp->hasActiveOverlays(), "temporary overlay must be active");

      xp->clearOverlays(true, 2140);
      require(!xp->hasActiveOverlays(), "clearOverlays(true) must deactivate overlays");
      for(size_t b = 0; b < xp->boneCount(); ++b)
        require(sampleExact(xp->composedSamples()[b], xp->baseSamples()[b]),
                "clearOverlays(true) must restore composedLocal == base");
    } // tmpBundle destroyed here

    // Subsequent ticks must never touch destroyed tmpBundle pointers
    xp->evaluateXsomaClip(locoA.seq, *locoA.clip, 20, false, 2160, worldPos, 1);
    xp->evaluateOverlays(nullptr, 0, 2180);
    xp->flushSkeleton();
    require(!xp->hasActiveOverlays(), "no dangling overlay must remain active after temp clip destruction");

    // Also verify natural blend-out via clearOverlays(false, ...) clears pointers before temp clip destruction
    {
      auto tmpFade = std::make_unique<ClipBundle>(makeXsomaClip(
          ctxA.xsomaSkel(), "TEMP_OV_FADE", 2,
          {"Spine1", "Chest", "RightArm"},
          "Spine1", 80, 120, 5, 25.f, false, 0.9f, false));
      const XsomaPose::OverlayInput inTmp{&tmpFade->seq, tmpFade->clip.get(), 778, 0, 1.f};
      xp->evaluateOverlays(&inTmp, 1, 2200);
      xp->evaluateOverlays(&inTmp, 1, 2300);
      xp->clearOverlays(false, 2320);
      for(int f = 1; f <= 8; ++f)
        xp->evaluateOverlays(nullptr, 0, uint64_t(2320 + f * 30));
      require(!xp->hasActiveOverlays(), "natural blend-out must deactivate temporary overlay");
    } // tmpFade destroyed here
    xp->evaluateXsomaClip(locoA.seq, *locoA.clip, 40, false, 2600, worldPos, 1);
    xp->evaluateOverlays(nullptr, 0, 2620);
    xp->flushSkeleton();
  }

  // 3) Copy/Move semantics (idle->idle, active->active isolation, active->preallocated reuse, idle->active, moves)
  {
    // Idle -> Idle copy ctor & assign (0 allocs)
    {
      auto idleSrc = std::make_unique<XsomaPose>();
      auto idleDst = std::make_unique<XsomaPose>();
      warmXsomaPoseBlendCapacities(*idleSrc, ctxA, locoA, worldPos);
      warmXsomaPoseBlendCapacities(*idleDst, ctxA, locoA, worldPos);
      idleSrc->evaluateXsomaClip(locoA.seq, *locoA.clip, 0, true, 3000, worldPos, 1);

      uint64_t idleCopyAssignA = 0, idleCopyAssignB = 0;
      {
        ScopedAllocCounter c(idleCopyAssignA, idleCopyAssignB);
        *idleDst = *idleSrc;
        require(!idleDst->hasOverlayStateAllocated(), "idle->idle copy-assign must keep OverlayState null");
      }
      if(kCanCountAllocs)
        require(idleCopyAssignA == 0 && idleCopyAssignB == 0,
                "idle->idle copy-assign on warmed XsomaPose must perform 0 heap allocs");

      // Note: copy ctor allocates blend/returnBlend vectors in the new XsomaPose, never OverlayState
      XsomaPose idleCopied(*idleSrc);
      require(!idleCopied.hasOverlayStateAllocated(),
              "idle->idle copy-ctor must keep OverlayState null");
    }

    // Active -> Active copy-ctor (deep isolation), active->preallocated reuse (0 allocs),
    // idle->active free (0 allocs), and move ctor/assign (0 allocs)
    {
      auto src = std::make_unique<XsomaPose>();
      auto dst = std::make_unique<XsomaPose>();
      warmXsomaPoseBlendCapacities(*src, ctxA, locoA, worldPos);
      warmXsomaPoseBlendCapacities(*dst, ctxA, locoA, worldPos);

      src->evaluateXsomaClip(locoA.seq, *locoA.clip, 0, true, 4000, worldPos, 1);
      dst->evaluateXsomaClip(locoA.seq, *locoA.clip, 0, true, 4000, worldPos, 1);

      const XsomaPose::OverlayInput ovA{&ovChestA.seq, ovChestA.clip.get(), 10, 0, 1.f};
      const XsomaPose::OverlayInput ovB{&ovChestA.seq, ovChestA.clip.get(), 20, 0, 0.5f};

      // Warm both src and dst past blendInMs with matching slot 0 and matching customMasks["Chest"]
      for(int f = 0; f < 10; ++f) {
        const uint64_t t = uint64_t(4020 + f * 20);
        src->evaluateXsomaClip(locoA.seq, *locoA.clip, uint64_t(f * 20), false, t, worldPos, 1);
        src->evaluateOverlays(&ovA, 1, t);
        dst->evaluateXsomaClip(locoA.seq, *locoA.clip, uint64_t(f * 20), false, t, worldPos, 1);
        dst->evaluateOverlays(&ovB, 1, t);
        }
      require(src->hasOverlayStateAllocated() && dst->hasOverlayStateAllocated(),
              "both src and dst must hold allocated OverlayState");
      const void* const srcPtr       = XsomaOverlayLazyContract::overlayPtr(*src);
      const void* const dstPtrBefore = XsomaOverlayLazyContract::overlayPtr(*dst);
      require(srcPtr != nullptr && dstPtrBefore != nullptr && srcPtr != dstPtrBefore,
              "src and dst must own distinct OverlayState buffers");

      // Active -> Idle copy-ctor allocates distinct OverlayState & isolates
      auto copyCtor = std::make_unique<XsomaPose>(*src);
      require(copyCtor->hasOverlayStateAllocated(), "copy-ctor of active XsomaPose must own OverlayState");
      require(XsomaOverlayLazyContract::overlayPtr(*copyCtor) != srcPtr,
              "copy-ctor must allocate distinct OverlayState");
      for(size_t b = 0; b < src->boneCount(); ++b)
        require(sampleExact(copyCtor->composedSamples()[b], src->composedSamples()[b]),
                "copy-ctor composedSamples must match source");

      // Mutate copyCtor and verify src is unaffected
      const asset::AnimationSample srcHeadBefore = src->composedSamples()[headIdxA];
      copyCtor->clearOverlays(true, 4300);
      require(!copyCtor->hasActiveOverlays() && src->hasActiveOverlays(),
              "clearing copyCtor must not affect source active overlays");
      require(sampleExact(src->composedSamples()[headIdxA], srcHeadBefore),
              "clearing copyCtor must not mutate source composedSamples");

      // Active -> Preallocated active reuse (matching slot 0 & customMasks["Chest"] warmed) -> 0 allocs!
      {
        uint64_t reuseA = 0, reuseB = 0;
        {
          ScopedAllocCounter c(reuseA, reuseB);
          *dst = *src;
        }
        if(kCanCountAllocs)
          require(reuseA == 0 && reuseB == 0,
                  "active->preallocated-active copy-assign with matching warmed slot & customMasks must do 0 allocs");
        require(dst->hasOverlayStateAllocated() &&
                XsomaOverlayLazyContract::overlayPtr(*dst) == dstPtrBefore,
                "active->active copy-assign must reuse target OverlayState buffer");
        for(size_t b = 0; b < src->boneCount(); ++b)
          require(sampleExact(dst->composedSamples()[b], src->composedSamples()[b]),
                  "reused copy-assign must match source composedSamples");
      }

      // Self-assign -> 0 allocs
      {
        XsomaPose* alias = dst.get();
        uint64_t selfA = 0, selfB = 0;
        {
          ScopedAllocCounter c(selfA, selfB);
          *dst = *alias;
        }
        if(kCanCountAllocs)
          require(selfA == 0 && selfB == 0, "self copy-assign must do 0 allocs");
        require(XsomaOverlayLazyContract::overlayPtr(*dst) == dstPtrBefore,
                "self copy-assign must preserve OverlayState buffer");
      }

      // Idle -> Active copy-assign frees target OverlayState with 0 allocs
      {
        auto idleSrc = std::make_unique<XsomaPose>();
        warmXsomaPoseBlendCapacities(*idleSrc, ctxA, locoA, worldPos);
        idleSrc->evaluateXsomaClip(locoA.seq, *locoA.clip, 0, true, 4400, worldPos, 1);
        require(!idleSrc->hasOverlayStateAllocated(), "idleSrc must not hold OverlayState");

        uint64_t freeA = 0, freeB = 0;
        {
          ScopedAllocCounter c(freeA, freeB);
          *dst = *idleSrc;
        }
        if(kCanCountAllocs)
          require(freeA == 0 && freeB == 0, "idle->active copy-assign must do 0 allocs");
        require(!dst->hasOverlayStateAllocated() && XsomaOverlayLazyContract::overlayPtr(*dst) == nullptr,
                "idle->active copy-assign must free target OverlayState");
      }

      // Move-ctor & Move-assign -> 0 allocs, transfers pointer, clears moved-from
      {
        auto mSrc = std::make_unique<XsomaPose>(*src);
        const void* const movedPtr = XsomaOverlayLazyContract::overlayPtr(*mSrc);
        require(movedPtr != nullptr, "mSrc must own OverlayState");

        uint64_t moveA = 0, moveB = 0;
        {
          ScopedAllocCounter c(moveA, moveB);
          XsomaPose m1(std::move(*mSrc));
          require(m1.hasOverlayStateAllocated() && XsomaOverlayLazyContract::overlayPtr(m1) == movedPtr,
                  "move-ctor must transfer OverlayState pointer");
          require(!mSrc->hasOverlayStateAllocated() && XsomaOverlayLazyContract::overlayPtr(*mSrc) == nullptr,
                  "moved-from XsomaPose after move-ctor must have unallocated OverlayState");

          *dst = std::move(m1);
          require(dst->hasOverlayStateAllocated() && XsomaOverlayLazyContract::overlayPtr(*dst) == movedPtr,
                  "move-assign must transfer OverlayState pointer");
          require(!m1.hasOverlayStateAllocated() && XsomaOverlayLazyContract::overlayPtr(m1) == nullptr,
                  "moved-from XsomaPose after move-assign must have unallocated OverlayState");
        }
        if(kCanCountAllocs)
          require(moveA == 0 && moveB == 0, "XsomaPose move-ctor and move-assign must perform 0 heap allocs");
      }
    }
  }
  }

// ============================================================================
// 5. Full 1-to-1 Parity vs BaselineInlineXsomaPose Oracle
// ============================================================================

void verifyPoseParity(const XsomaPose& lazy, const BaselineInlineXsomaPose& base, const char* label) {
  require(lazy.isBound() == base.isBound(), label);
  require(lazy.isActive() == base.isActive(), label);
  require(lazy.isReturning() == base.isReturning(), label);
  require(lazy.boneCount() == base.boneCount(), label);
  require(lazy.hasActiveOverlays() == base.hasActiveOverlays(), label);
  for(size_t b = 0; b < lazy.boneCount(); ++b) {
    require(lazy.isUpperBodyBone(b) == base.isUpperBodyBone(b), label);
    require(sampleExact(lazy.baseSamples()[b], base.baseSamples()[b]), label);
    require(sampleExact(lazy.composedSamples()[b], base.composedSamples()[b]), label);
    require(matricesExact(lazy.bone(b), base.bone(b)), label);
    }
  }

void testParityVsBaseline() {
  const RigContext ctx;
  primeSkeletonCaches(ctx);

  const ClipBundle loco = makeXsomaClip(
      ctx.xsomaSkel(), "LOCO", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 120, 120, 9, 25.f, true, 0.25f, true);

  // Clips covering: default "Spine1", custom "Chest", >15-char "LeftForeArmTwist1", missing mask fallback,
  // 0ms blendIn/blendOut, partial switch outgoing handoff
  const ClipBundle ovL2Full = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L2_FULL", 2,
      {"Spine1", "Chest", "Head", "LeftArm", "LeftForeArm", "RightArm", "RightForeArm", "RightHand"},
      "Spine1", 120, 240, 7, 25.f, true, 0.7f, false);
  const ClipBundle ovL2Partial = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L2_PARTIAL", 2,
      {"RightArm", "RightForeArm", "RightHand"},
      "Spine1", 120, 240, 7, 12.f, false, -0.8f, false); // sparse <16 fps + drops Spine1/Chest/Head/LeftArm!
  const ClipBundle ovL3Chest = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L3_CHEST", 3,
      {"Chest", "Neck1", "Head", "RightArm"},
      "Chest", 0, 0, 5, 25.f, false, 0.55f, false);
  const ClipBundle ovL4Zero = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L4_LONG", 4,
      {"LeftForeArmTwist1", "LeftForeArmTwist2"},
      "LeftForeArmTwist1", 100, 180, 5, 25.f, false, 0.45f, false);
  const ClipBundle ovL5Missing = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L5_MISSING", 5,
      {"Spine1", "LeftShoulder", "LeftArm"},
      "MissingBoneMaskFallback", 80, 140, 5, 25.f, false, 0.35f, false);
  const ClipBundle ovL6Evict1 = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L6_EVICT1", 6,
      {"RightShoulder", "RightArm"},
      "", 80, 140, 5, 25.f, false, 0.5f, false);
  const ClipBundle ovL7Evict2 = makeXsomaClip(
      ctx.xsomaSkel(), "OV_L7_EVICT2", 7,
      {"Head", "HeadEnd"},
      "Head", 80, 140, 5, 25.f, false, -0.4f, false);

  auto lazy = std::make_unique<XsomaPose>();
  auto base = std::make_unique<BaselineInlineXsomaPose>();

  verifyPoseParity(*lazy, *base, "unbound parity");

  lazy->bind(ctx.renderRig.get(), &ctx.humSkel);
  base->bind(ctx.renderRig.get(), &ctx.humSkel);
  verifyPoseParity(*lazy, *base, "initial bind parity");

  const Tempest::Matrix4x4 worldPos = makeOffset(100.f, 0.f, -50.f, 15.f);
  std::vector<Tempest::Matrix4x4> palLazy(ctx.renderRig->bones(), Tempest::Matrix4x4::mkIdentity());
  std::vector<Tempest::Matrix4x4> palBase(ctx.renderRig->bones(), Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < palLazy.size(); ++i)
    palLazy[i] = palBase[i] = worldPos * ctx.xsomaSkel().tr[i];

  lazy->beginFromWorldPalette(worldPos, palLazy.data(), palLazy.size(), 1000);
  base->beginFromWorldPalette(worldPos, palBase.data(), palBase.size(), 1000);
  verifyPoseParity(*lazy, *base, "beginFromWorldPalette parity");

  // Phase A: Locomotion + same-layer switch outgoing pose handoff + extWeight 0.f / 0.5f / 1.f
  for(int step = 0; step < 14; ++step) {
    const uint64_t t = uint64_t(1020 + step * 20);
    lazy->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(step * 20), step == 0, t, worldPos, 1);
    base->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(step * 20), step == 0, t, worldPos, 1);

    XsomaPose::OverlayInput ov{};
    if(step < 5) {
      const float w = (step == 0) ? 0.f : (step == 1 ? 0.5f : 1.f);
      ov = {&ovL2Full.seq, ovL2Full.clip.get(), 100, uint64_t(step * 20), w};
      } else {
      // Switch on same layer=2 -> triggers outgoingPose / outgoingMask handoff for dropped bones!
      ov = {&ovL2Partial.seq, ovL2Partial.clip.get(), 200, uint64_t((step - 5) * 20), 0.75f};
      }
    lazy->evaluateOverlays(&ov, 1, t);
    base->evaluateOverlays(&ov, 1, t);
    verifyPoseParity(*lazy, *base, "same-layer switch & extWeight parity");
    }

  // Phase B: Multi-slot concurrent (layer 2 + 3 + 4 + 5) & MaxOverlaySlots=4 eviction (stopping vs lowest layer)
  {
    const std::array<XsomaPose::OverlayInput, 4> fourSlots = {{
      {&ovL2Full.seq,    ovL2Full.clip.get(),    301, 20,  1.f},
      {&ovL3Chest.seq,   ovL3Chest.clip.get(),   302, 40,  0.8f},
      {&ovL4Zero.seq,    ovL4Zero.clip.get(),    303, 60,  0.9f},
      {&ovL5Missing.seq, ovL5Missing.clip.get(), 304, 80,  0.7f},
      }};
    for(int step = 0; step < 5; ++step) {
      const uint64_t t = uint64_t(1320 + step * 20);
      lazy->evaluateOverlays(fourSlots.data(), fourSlots.size(), t);
      base->evaluateOverlays(fourSlots.data(), fourSlots.size(), t);
      verifyPoseParity(*lazy, *base, "4-slot concurrent parity");
      }

    // Stop layer 4 while keeping 2, 3, 5 active; then introduce layer 6 -> must evict stopping layer 4
    const std::array<XsomaPose::OverlayInput, 3> stopL4 = {{
      {&ovL2Full.seq,    ovL2Full.clip.get(),    301, 140, 1.f},
      {&ovL3Chest.seq,   ovL3Chest.clip.get(),   302, 160, 0.8f},
      {&ovL5Missing.seq, ovL5Missing.clip.get(), 304, 200, 0.7f},
      }};
    lazy->evaluateOverlays(stopL4.data(), stopL4.size(), 1440);
    base->evaluateOverlays(stopL4.data(), stopL4.size(), 1440);
    verifyPoseParity(*lazy, *base, "stop layer 4 parity");

    const std::array<XsomaPose::OverlayInput, 4> addL6 = {{
      {&ovL2Full.seq,    ovL2Full.clip.get(),    301, 160, 1.f},
      {&ovL3Chest.seq,   ovL3Chest.clip.get(),   302, 180, 0.8f},
      {&ovL5Missing.seq, ovL5Missing.clip.get(), 304, 220, 0.7f},
      {&ovL6Evict1.seq,  ovL6Evict1.clip.get(),  306, 0,   1.f},
      }};
    lazy->evaluateOverlays(addL6.data(), addL6.size(), 1460);
    base->evaluateOverlays(addL6.data(), addL6.size(), 1460);
    verifyPoseParity(*lazy, *base, "evict stopping slot parity");

    // Now all 4 slots (2, 3, 5, 6) are active non-stopping; introduce layer 7 -> must evict lowest layer (2)
    const std::array<XsomaPose::OverlayInput, 4> addL7 = {{
      {&ovL3Chest.seq,   ovL3Chest.clip.get(),   302, 200, 0.8f},
      {&ovL5Missing.seq, ovL5Missing.clip.get(), 304, 240, 0.7f},
      {&ovL6Evict1.seq,  ovL6Evict1.clip.get(),  306, 20,  1.f},
      {&ovL7Evict2.seq,  ovL7Evict2.clip.get(),  307, 0,   0.9f},
      }};
    lazy->evaluateOverlays(addL7.data(), addL7.size(), 1480);
    base->evaluateOverlays(addL7.data(), addL7.size(), 1480);
    verifyPoseParity(*lazy, *base, "evict lowest layer parity");
  }

  // Phase C: beginReturnToLayer2B(keepOverlays=true) + hybrid importWorldPalette + beginReturnToLayer2B(keepOverlays=false)
  {
    lazy->beginReturnToLayer2B(1500, false, 180, true);
    base->beginReturnToLayer2B(1500, false, 180, true);
    verifyPoseParity(*lazy, *base, "beginReturnToLayer2B(keepOverlays=true) parity");

    for(int f = 1; f <= 3; ++f) {
      const uint64_t t = uint64_t(1500 + f * 30);
      for(size_t i = 0; i < palLazy.size(); ++i)
        palLazy[i] = palBase[i] = worldPos * ctx.xsomaSkel().tr[i];
      const bool rL = lazy->blendReturnPalette(worldPos, palLazy.data(), palLazy.size(), t);
      const bool rB = base->blendReturnPalette(worldPos, palBase.data(), palBase.size(), t);
      require(rL == rB, "blendReturnPalette return value parity");
      for(size_t i = 0; i < palLazy.size(); ++i)
        require(matricesExact(palLazy[i], palBase[i]), "blendReturnPalette matrix parity");
      }

    // Hybrid importWorldPalette + active overlay while active == false
    lazy->importWorldPalette(worldPos, palLazy.data(), palLazy.size(), 1620);
    base->importWorldPalette(worldPos, palBase.data(), palBase.size(), 1620);
    verifyPoseParity(*lazy, *base, "importWorldPalette parity");

    const XsomaPose::OverlayInput ovHybrid{&ovL3Chest.seq, ovL3Chest.clip.get(), 400, 40, 0.6f};
    lazy->evaluateOverlays(&ovHybrid, 1, 1640);
    base->evaluateOverlays(&ovHybrid, 1, 1640);
    verifyPoseParity(*lazy, *base, "hybrid importWorldPalette + evaluateOverlays parity");

    // Re-enter active clip, then beginReturnToLayer2B(keepOverlays=false)
    lazy->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1660, worldPos, 2);
    base->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1660, worldPos, 2);
    lazy->beginReturnToLayer2B(1680, false, 180, false);
    base->beginReturnToLayer2B(1680, false, 180, false);
    verifyPoseParity(*lazy, *base, "beginReturnToLayer2B(keepOverlays=false) parity");
  }
  }

// ============================================================================
// 6. Paired Interleaved Before/After Microbenchmark
// ============================================================================

struct Stats final {
  double p50Ns = 0.0;
  double p95Ns = 0.0;
  };

Stats computeStats(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  Stats s{};
  if(n == 0)
    return s;
  s.p50Ns = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
  const size_t idx95 = std::min(n - 1, size_t(double(n - 1) * 0.95));
  s.p95Ns = samples[idx95];
  return s;
  }

template <class Fn>
double measureBatchNs(size_t batch, Fn&& fn) {
  using Clock = std::chrono::steady_clock;
  const auto t0 = Clock::now();
  for(size_t i = 0; i < batch; ++i)
    fn(i);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  const auto t1 = Clock::now();
  return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(batch);
  }

void testPairedBeforeAfterBenchmark() {
  constexpr size_t Rounds     = 21;
  constexpr size_t CreateBatch = 8;
  constexpr size_t SteadyBatch = 32;
  constexpr size_t ColdBatch   = 16;

  const RigContext ctx;
  primeSkeletonCaches(ctx);

  const ClipBundle loco = makeXsomaClip(
      ctx.xsomaSkel(), "BENCH_LOCO", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 120, 120, 9, 25.f, true, 0.25f, true);
  const ClipBundle ov = makeXsomaClip(
      ctx.xsomaSkel(), "BENCH_OV", 2,
      {"Spine1", "Chest", "RightShoulder", "RightArm", "RightForeArm", "RightHand"},
      "Spine1", 120, 200, 7, 25.f, true, 0.65f, false);
  const Tempest::Matrix4x4 worldPos = makeOffset(100.f, 0.f, -50.f);

  // --- Allocation counts for the 4 paired benchmark operations ---
  uint64_t createBeforeA = 0, createBeforeB = 0, createAfterA = 0, createAfterB = 0;
  uint64_t noOvBeforeA   = 0, noOvBeforeB   = 0, noOvAfterA   = 0, noOvAfterB   = 0;
  uint64_t coldBeforeA   = 0, coldBeforeB   = 0, coldAfterA   = 0, coldAfterB   = 0;
  uint64_t steadyBeforeA = 0, steadyBeforeB = 0, steadyAfterA = 0, steadyAfterB = 0;

  // 1) no_overlay_create_bind_locomotion_16 alloc count
  {
    ScopedAllocCounter c(createBeforeA, createBeforeB);
    auto xp = std::make_unique<BaselineInlineXsomaPose>();
    xp->bind(ctx.renderRig.get(), &ctx.humSkel);
    for(int f = 0; f < 16; ++f)
      xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
    doNotOptimize(xp->bone(0));
  }
  {
    ScopedAllocCounter c(createAfterA, createAfterB);
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx.renderRig.get(), &ctx.humSkel);
    for(int f = 0; f < 16; ++f)
      xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
    doNotOptimize(xp->bone(0));
  }

  // 2) no_overlay_steady_tick alloc count
  auto bNoOv = std::make_unique<BaselineInlineXsomaPose>();
  auto aNoOv = std::make_unique<XsomaPose>();
  bNoOv->bind(ctx.renderRig.get(), &ctx.humSkel);
  warmXsomaPoseBlendCapacities(*aNoOv, ctx, loco, worldPos);
  for(int w = 0; w < 4; ++w) {
    bNoOv->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(w * 16), w == 0, uint64_t(1000 + w * 16), worldPos, 1);
    aNoOv->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(w * 16), w == 0, uint64_t(1000 + w * 16), worldPos, 1);
    }
  {
    ScopedAllocCounter c(noOvBeforeA, noOvBeforeB);
    bNoOv->evaluateXsomaClip(loco.seq, *loco.clip, 64, false, 1080, worldPos, 1);
    bNoOv->evaluateOverlays(nullptr, 0, 1080);
    doNotOptimize(bNoOv->bone(0));
  }
  {
    ScopedAllocCounter c(noOvAfterA, noOvAfterB);
    aNoOv->evaluateXsomaClip(loco.seq, *loco.clip, 64, false, 1080, worldPos, 1);
    aNoOv->evaluateOverlays(nullptr, 0, 1080);
    doNotOptimize(aNoOv->bone(0));
  }

  // 3) cold_first_overlay alloc count
  {
    auto bCold = std::make_unique<BaselineInlineXsomaPose>();
    auto aCold = std::make_unique<XsomaPose>();
    bCold->bind(ctx.renderRig.get(), &ctx.humSkel);
    warmXsomaPoseBlendCapacities(*aCold, ctx, loco, worldPos);
    bCold->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
    aCold->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);

    const XsomaPose::OverlayInput ovIn{&ov.seq, ov.clip.get(), 55, 0, 1.f};
    {
      ScopedAllocCounter c(coldBeforeA, coldBeforeB);
      bCold->evaluateOverlays(&ovIn, 1, 1016);
    }
    {
      ScopedAllocCounter c(coldAfterA, coldAfterB);
      aCold->evaluateOverlays(&ovIn, 1, 1016);
    }
  }

  // 4) steady_overlay_tick alloc count
  auto bSteady = std::make_unique<BaselineInlineXsomaPose>();
  auto aSteady = std::make_unique<XsomaPose>();
  bSteady->bind(ctx.renderRig.get(), &ctx.humSkel);
  warmXsomaPoseBlendCapacities(*aSteady, ctx, loco, worldPos);
  for(int w = 0; w < 10; ++w) {
    const uint64_t t = uint64_t(1000 + w * 20);
    const XsomaPose::OverlayInput ovIn{&ov.seq, ov.clip.get(), 88, uint64_t(w * 20), 1.f};
    bSteady->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(w * 20), w == 0, t, worldPos, 1);
    bSteady->evaluateOverlays(&ovIn, 1, t);
    aSteady->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(w * 20), w == 0, t, worldPos, 1);
    aSteady->evaluateOverlays(&ovIn, 1, t);
    }
  {
    const XsomaPose::OverlayInput ovIn{&ov.seq, ov.clip.get(), 88, 220, 1.f};
    {
      ScopedAllocCounter c(steadyBeforeA, steadyBeforeB);
      bSteady->evaluateXsomaClip(loco.seq, *loco.clip, 220, false, 1220, worldPos, 1);
      bSteady->evaluateOverlays(&ovIn, 1, 1220);
      doNotOptimize(bSteady->bone(0));
    }
    {
      ScopedAllocCounter c(steadyAfterA, steadyAfterB);
      aSteady->evaluateXsomaClip(loco.seq, *loco.clip, 220, false, 1220, worldPos, 1);
      aSteady->evaluateOverlays(&ovIn, 1, 1220);
      doNotOptimize(aSteady->bone(0));
    }
  }
  if(kCanCountAllocs) {
    require(noOvAfterA == 0 && noOvAfterB == 0, "no_overlay_steady_tick must do 0 allocs");
    require(coldAfterA >= 1 && coldAfterB >= XsomaOverlayLazyContract::overlayStateBytes(),
            "cold_first_overlay must allocate >= sizeof(OverlayState)");
    require(steadyAfterA == 0 && steadyAfterB == 0, "steady_overlay_tick must do 0 allocs");
    }

  // --- Interleaved timing loops ---
  std::vector<BaselineInlineXsomaPose> poolBefore(ColdBatch);
  std::vector<XsomaPose>               poolAfter(ColdBatch);
  auto resetColdPools = [&]() {
    poolBefore.clear();
    poolBefore.resize(ColdBatch);
    poolAfter.clear();
    poolAfter.resize(ColdBatch);
    for(size_t i = 0; i < ColdBatch; ++i) {
      poolBefore[i].bind(ctx.renderRig.get(), &ctx.humSkel);
      poolBefore[i].evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
      poolAfter[i].bind(ctx.renderRig.get(), &ctx.humSkel);
      poolAfter[i].evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
      }
    };

  auto runCreateBefore = [&]() -> double {
    return measureBatchNs(CreateBatch, [&](size_t) {
      auto xp = std::make_unique<BaselineInlineXsomaPose>();
      xp->bind(ctx.renderRig.get(), &ctx.humSkel);
      for(int f = 0; f < 16; ++f)
        xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
      doNotOptimize(xp->bone(0));
      });
    };
  auto runCreateAfter = [&]() -> double {
    return measureBatchNs(CreateBatch, [&](size_t) {
      auto xp = std::make_unique<XsomaPose>();
      xp->bind(ctx.renderRig.get(), &ctx.humSkel);
      for(int f = 0; f < 16; ++f)
        xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
      doNotOptimize(xp->bone(0));
      });
    };

  uint64_t tickNoOv = 2000;
  auto runNoOvBefore = [&]() -> double {
    return measureBatchNs(SteadyBatch, [&](size_t) {
      tickNoOv += 16;
      bNoOv->evaluateXsomaClip(loco.seq, *loco.clip, tickNoOv - 2000, false, tickNoOv, worldPos, 1);
      bNoOv->evaluateOverlays(nullptr, 0, tickNoOv);
      doNotOptimize(bNoOv->bone(0));
      });
    };
  auto runNoOvAfter = [&]() -> double {
    return measureBatchNs(SteadyBatch, [&](size_t) {
      tickNoOv += 16;
      aNoOv->evaluateXsomaClip(loco.seq, *loco.clip, tickNoOv - 2000, false, tickNoOv, worldPos, 1);
      aNoOv->evaluateOverlays(nullptr, 0, tickNoOv);
      doNotOptimize(aNoOv->bone(0));
      });
    };

  const XsomaPose::OverlayInput coldOvIn{&ov.seq, ov.clip.get(), 55, 0, 1.f};
  auto runColdBefore = [&]() -> double {
    return measureBatchNs(ColdBatch, [&](size_t i) {
      poolBefore[i].evaluateOverlays(&coldOvIn, 1, 1016);
      doNotOptimize(poolBefore[i].bone(0));
      });
    };
  auto runColdAfter = [&]() -> double {
    return measureBatchNs(ColdBatch, [&](size_t i) {
      poolAfter[i].evaluateOverlays(&coldOvIn, 1, 1016);
      doNotOptimize(poolAfter[i].bone(0));
      });
    };

  uint64_t tickSteady = 3000;
  auto runSteadyBefore = [&]() -> double {
    return measureBatchNs(SteadyBatch, [&](size_t) {
      tickSteady += 16;
      const XsomaPose::OverlayInput ovIn{&ov.seq, ov.clip.get(), 88, tickSteady - 3000, 1.f};
      bSteady->evaluateXsomaClip(loco.seq, *loco.clip, tickSteady - 3000, false, tickSteady, worldPos, 1);
      bSteady->evaluateOverlays(&ovIn, 1, tickSteady);
      doNotOptimize(bSteady->bone(0));
      });
    };
  auto runSteadyAfter = [&]() -> double {
    return measureBatchNs(SteadyBatch, [&](size_t) {
      tickSteady += 16;
      const XsomaPose::OverlayInput ovIn{&ov.seq, ov.clip.get(), 88, tickSteady - 3000, 1.f};
      aSteady->evaluateXsomaClip(loco.seq, *loco.clip, tickSteady - 3000, false, tickSteady, worldPos, 1);
      aSteady->evaluateOverlays(&ovIn, 1, tickSteady);
      doNotOptimize(aSteady->bone(0));
      });
    };

  std::vector<double> createBefore(Rounds), createAfter(Rounds);
  std::vector<double> noOvBefore(Rounds),   noOvAfter(Rounds);
  std::vector<double> coldBefore(Rounds),   coldAfter(Rounds);
  std::vector<double> steadyBefore(Rounds), steadyAfter(Rounds);

  resetColdPools();
  doNotOptimize(runCreateBefore());
  doNotOptimize(runCreateAfter());
  doNotOptimize(runNoOvBefore());
  doNotOptimize(runNoOvAfter());
  doNotOptimize(runColdBefore());
  doNotOptimize(runColdAfter());
  doNotOptimize(runSteadyBefore());
  doNotOptimize(runSteadyAfter());

  for(size_t r = 0; r < Rounds; ++r) {
    resetColdPools();
    if((r % 2) == 0) {
      createAfter[r]  = runCreateAfter();
      createBefore[r] = runCreateBefore();
      noOvAfter[r]    = runNoOvAfter();
      noOvBefore[r]   = runNoOvBefore();
      coldAfter[r]    = runColdAfter();
      coldBefore[r]   = runColdBefore();
      steadyAfter[r]  = runSteadyAfter();
      steadyBefore[r] = runSteadyBefore();
      } else {
      createBefore[r] = runCreateBefore();
      createAfter[r]  = runCreateAfter();
      noOvBefore[r]   = runNoOvBefore();
      noOvAfter[r]    = runNoOvAfter();
      coldBefore[r]   = runColdBefore();
      coldAfter[r]    = runColdAfter();
      steadyBefore[r] = runSteadyBefore();
      steadyAfter[r]  = runSteadyAfter();
      }
    }

  const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                            uint64_t bA, uint64_t bB, uint64_t aA, uint64_t aB) {
    const Stats sb = computeStats(b);
    const Stats sa = computeStats(a);
    std::printf("  %-34s before median(p50)=%9.1f ns (p95=%9.1f ns, %llu/%llu B) | "
                "after median(p50)=%9.1f ns (p95=%9.1f ns, %llu/%llu B)\n",
                op, sb.p50Ns, sb.p95Ns,
                static_cast<unsigned long long>(bA), static_cast<unsigned long long>(bB),
                sa.p50Ns, sa.p95Ns,
                static_cast<unsigned long long>(aA), static_cast<unsigned long long>(aB));
    };

  std::printf("[bench xsoma_overlay_lazy 110-node X-SOMA] (%zu interleaved rounds):\n", Rounds);
  printRow("no_overlay_create_bind_locomotion_16", createBefore, createAfter, createBeforeA, createBeforeB, createAfterA, createAfterB);
  printRow("no_overlay_steady_tick",               noOvBefore,   noOvAfter,   noOvBeforeA,   noOvBeforeB,   noOvAfterA,   noOvAfterB);
  printRow("cold_first_overlay",                   coldBefore,   coldAfter,   coldBeforeA,   coldBeforeB,   coldAfterA,   coldAfterB);
  printRow("steady_overlay_tick",                  steadyBefore, steadyAfter, steadyBeforeA, steadyBeforeB, steadyAfterA, steadyAfterB);
  std::printf("Scope note: metrics apply strictly to XsomaPose::OverlayState lazy allocation, XsomaPose footprint, "
              "and isolated synthetic 110-node X-SOMA microbenchmarks; do not extrapolate to full-game FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  testLayoutAndFootprint();
  testZeroAllocIdleAndLocomotionInvariants();
  testColdFirstOverlayAndSteadyReuse();
  testLifecycleRebindCopyMoveAndDanglingSafety();
  testParityVsBaseline();
  testPairedBeforeAfterBenchmark();
  std::printf("XsomaPose lazy OverlayState contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
