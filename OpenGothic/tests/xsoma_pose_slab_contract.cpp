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
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

static_assert(std::is_copy_constructible_v<XsomaPose> && std::is_copy_assignable_v<XsomaPose>,
              "XsomaPose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<XsomaPose> && std::is_nothrow_move_assignable_v<XsomaPose>,
              "XsomaPose must preserve nothrow move semantics");
static_assert(sizeof(XsomaPose) <= 1024,
              "sizeof(XsomaPose) must stay <= 1024 B with BoneSlab and lazy ReturnState/physicalTr/IK/AnimBlend");

struct XsomaPoseSlabContract final {
  static size_t returnStateBytes() noexcept {
    return XsomaPose::returnStateBytes();
    }
  static const void* returnPtr(const XsomaPose& pose) noexcept {
    return pose.returnPtr();
    }
  static const void* overlayPtr(const XsomaPose& pose) noexcept {
    return pose.overlayState.get();
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_XSOMA_SLAB_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_XSOMA_SLAB_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_XSOMA_SLAB_HAS_ASAN 1
#endif
#if !defined(GOTHIC_XSOMA_SLAB_HAS_ASAN)
#  define GOTHIC_XSOMA_SLAB_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_XSOMA_SLAB_HAS_ASAN == 0);

#if !GOTHIC_XSOMA_SLAB_HAS_ASAN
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

#if !GOTHIC_XSOMA_SLAB_HAS_ASAN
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

struct EnableIkGuard final {
  bool footPrev;
  bool leanPrev;
  bool gazePrev;
  bool flinchPrev;

  EnableIkGuard()
    : footPrev(FootIk::isEnabled()),
      leanPrev(Lean::isEnabled()),
      gazePrev(Gaze::isEnabled()),
      flinchPrev(Flinch::isEnabled()) {
    FootIk::setEnabled(true);
    Lean::setEnabled(true);
    Gaze::setEnabled(true);
    Flinch::setEnabled(true);
    }

  ~EnableIkGuard() {
    FootIk::setEnabled(footPrev);
    Lean::setEnabled(leanPrev);
    Gaze::setEnabled(gazePrev);
    Flinch::setEnabled(flinchPrev);
    }

  EnableIkGuard(const EnableIkGuard&)            = delete;
  EnableIkGuard& operator=(const EnableIkGuard&) = delete;
  };

// ============================================================================
// Faithful pre-PR BaselineInlineXsomaPose oracle (origin/main 75d1f5712)
// ============================================================================

asset::AnimationSample baselineSampleFromLocalMatrix(const Tempest::Matrix4x4& local) {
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

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      };

    struct OverlayState final {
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

    struct OverlayPtr final {
      std::unique_ptr<OverlayState> ptr;

      OverlayPtr()  = default;
      ~OverlayPtr() = default;
      OverlayPtr(const OverlayPtr& other)
        : ptr(other.ptr ? std::make_unique<OverlayState>(*other.ptr) : nullptr) {}
      OverlayPtr& operator=(const OverlayPtr& other) {
        if(this == &other)
          return *this;
        if(!other.ptr)
          ptr.reset();
        else if(ptr)
          *ptr = *other.ptr;
        else
          ptr = std::make_unique<OverlayState>(*other.ptr);
        return *this;
        }
      OverlayPtr(OverlayPtr&&) noexcept            = default;
      OverlayPtr& operator=(OverlayPtr&&) noexcept = default;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      OverlayState* operator->() const noexcept { return ptr.get(); }
      void reset() noexcept { ptr.reset(); }
      OverlayState& ensure() {
        if(!ptr)
          ptr = std::make_unique<OverlayState>();
        return *ptr;
        }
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
      clipRootCancelXZ     = false;
      clipRootCancelY      = false;
      physicalDeltaActive  = false;
      pelvisClampActive    = false;
      rootBoneIdx          = size_t(-1);
      hipsBoneIdx          = size_t(-1);
      clipMotionBoneIdx    = size_t(-1);
      clipMotionOrigX      = 0.f;
      clipMotionOrigY      = 0.f;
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
      lastTick           = 0;
      prevShownTick      = 0;
      prevPostIkTick     = 0;
      returnStartTick    = 0;
      returnDurationMs   = 180;
      activeClipDriveGen = 1;
      activeClipOrigin   = 0;
      activeClipSeq      = nullptr;
      footContacts       = {};
      pos                = Tempest::Matrix4x4::mkIdentity();
      floorY             = 0.f;

      blend.reset(numBones);
      blend.setWeaponBody(hasWeaponBody);
      returnBlend.reset(numBones);

      if(skel != nullptr && numBones > 0) {
        for(size_t i = 0; i < numBones; ++i) {
          bindSamples[i]   = baselineSampleFromLocalMatrix(skel->nodes[i].tr);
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
    size_t shadowBoneCount() const { return shadowCount; }

    void setObjectMatrix(const Tempest::Matrix4x4& worldPos, bool sync = true) {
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

      const uint64_t now       = std::max<uint64_t>(tickCount, 1);
      const bool     hadActive = hasActiveOverlays();
      if(count == 0 && !hadActive) {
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

      if(validCount == 0 && !hadActive) {
        composedLocal = base;
        if(active) {
          skeletonDirty = true;
          preIkBuilt    = false;
          rebuildPreIk(pos);
          } else {
          evalFk(*skel, numBones, pos, composedLocal.data(), tr.data());
          skeletonDirty = false;
          preIkBuilt    = true;
          }
        return;
        }

      auto& state        = overlayState.ensure();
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
        const auto&                in     = valid[v];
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
        if(overlayState) {
          for(auto& s : overlayState->slots)
            s.resetSlot();
          }
        if(isBound())
          composedLocal = base;
        return;
        }
      evaluateOverlays(nullptr, 0, tickCount);
      }

    bool hasActiveOverlays() const {
      if(!overlayState)
        return false;
      for(const auto& s : overlayState->slots) {
        if(s.active)
          return true;
        }
      return false;
      }

    bool isUpperBodyBone(size_t bone) const { return bone < numBones && upperBodyMask[bone] != 0; }
    const asset::AnimationSample* baseSamples() const { return base.data(); }
    const asset::AnimationSample* composedSamples() const { return composedLocal.data(); }

    void setPelvisFloorClamp(float minHipsWorldYCm, float nominalHipsWorldYCm,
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

    void clearPelvisFloorClamp() { pelvisClampActive = false; }
    bool isPelvisFloorClampActive() const { return pelvisClampActive; }

    FootIk&       footIk() { return ik; }
    const FootIk& footIk() const { return ik; }
    Lean&         leanIk() { return lean; }
    const Lean&   leanIk() const { return lean; }
    Reach&        reachIk() { return reach; }
    const Reach&  reachIk() const { return reach; }
    Gaze&         gazeIk() { return gaze; }
    const Gaze&   gazeIk() const { return gaze; }
    Flinch&       flinchIk() { return flinch; }
    const Flinch& flinchIk() const { return flinch; }

    bool updateLean(const Lean::Input& in) {
      if(!isBound() || !lean.isValid())
        return false;
      const bool changed = lean.update(in);
      if(changed) {
        skeletonDirty = true;
        preIkBuilt    = false;
        }
      return changed;
      }

    void prepareFootIkCapture() {
      if(!isBound() || !ik.isValid())
        return;
      if(!preIkBuilt)
        rebuildPreIk(pos);
      ik.capture(tr.data(), numBones);
      }

    bool updateFootIk(FootIk::Input in, bool useContactHints = true) {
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

    bool updateGaze(const Gaze::Input& in) {
      if(!isBound() || !gaze.isValid())
        return false;
      if(skeletonDirty)
        rebuildSkeleton(pos, floorY);
      if(gaze.isIdle())
        gaze.syncFromSkeleton(tr.data(), numBones);
      const bool changed = gaze.update(in);
      if(changed)
        skeletonDirty = true;
      return changed;
      }

    bool updateFlinch(const Flinch::Input& in) {
      if(!isBound() || !flinch.isValid())
        return false;
      const bool changed = flinch.update(in);
      if(changed)
        skeletonDirty = true;
      return changed;
      }

    bool updateReach(const Reach::Input& in) {
      if(!isBound() || !reach.isValid())
        return false;
      if(skeletonDirty)
        rebuildSkeleton(pos, floorY);
      const bool changed = reach.update(in);
      if(changed)
        skeletonDirty = true;
      return changed;
      }

    void flushSkeleton() {
      if(!isBound())
        return;
      if(skeletonDirty)
        rebuildSkeleton(pos, floorY);
      syncShadowBasePose();
      }

    const Tempest::Matrix4x4* transform() const { return tr.data(); }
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

    const Tempest::Matrix4x4* shadowTransform() const { return shadowTr.data(); }
    const Tempest::Matrix4x4& shadowBone(size_t i) const {
      static const Tempest::Matrix4x4 kIdent = Tempest::Matrix4x4::mkIdentity();
      if(srcSkel == nullptr || i >= shadowCount)
        return kIdent;
      return shadowTr[i];
      }

    bool applyPhysicalDelta(const Tempest::Matrix4x4* srcAfter, size_t srcCount) {
      if((!isActive() && !hasActiveOverlays()) || !isBound() || srcAfter == nullptr || srcCount < shadowCount) {
        physicalDeltaActive = false;
        return false;
        }
      if(isActive() && skeletonDirty)
        rebuildSkeleton(pos, floorY);
      syncShadowBasePose();
      for(size_t i = 0; i < numBones; ++i)
        physicalTr[i] = tr[i];
      physicalDeltaActive = rig->transferSourceDeltaToRig(shadowTr.data(), srcAfter, shadowCount,
                                                          physicalTr.data(), numBones);
      return physicalDeltaActive;
      }

    void clearPhysicalDelta() { physicalDeltaActive = false; }
    bool hasPhysicalDelta() const { return physicalDeltaActive; }

    bool fillRenderPalette(Tempest::Matrix4x4* rigPalette, size_t count,
                           const RenderRig::Hands& hands) const {
      if(!isBound() || rigPalette == nullptr || count < numBones)
        return false;
      const Tempest::Matrix4x4* src = physicalDeltaActive ? physicalTr.data() : tr.data();
      for(size_t i = 0; i < numBones; ++i)
        rigPalette[i] = src[i];
      rig->applyOpenHandsOnly(rigPalette, count, hands.openLeft, hands.openRight);
      rig->applyTwistsOnly(rigPalette, count);
      return true;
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

    RenderRig::Hands reachHands(float rigHold = 0.f, float rigWorld = 0.f) const {
      return RenderRig::Hands{
        rigHold,
        {std::max(rigWorld, reach.weight(0)), std::max(rigWorld, reach.weight(1))},
        reach.openHandWeight(0),
        reach.openHandWeight(1)
        };
      }

    const MotionMatchBank::FootContacts& currentFootContacts() const { return footContacts; }
    bool                                 hasFootContacts() const { return hasContacts; }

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
      overlayState.reset();
      if(skel != nullptr && numBones > 0)
        baselineBuildSubtreeMask(*skel, numBones, "Spine1", true, upperBodyMask);
      else
        upperBodyMask.fill(0);
      }

    const std::array<uint8_t, MaxBones>& boneMaskFor(std::string_view maskRootBone) {
      if(maskRootBone.empty() || maskRootBone == "Spine1" || !isBound() || !overlayState)
        return upperBodyMask;
      auto& customMasks = overlayState->customMasks;
      auto it = customMasks.find(maskRootBone);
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
      if(!isBound())
        return;
      composedLocal = base;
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
        size_t j         = i;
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
          s.fadeWeight = s.stopFromWeight * (1.f - baselineQuinticEase(u));
          if(u >= 1.f || s.fadeWeight <= 1e-5f) {
            s.resetSlot();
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

    Tempest::Matrix4x4         pos                = Tempest::Matrix4x4::mkIdentity();
    float                      floorY             = 0.f;
    uint64_t                   lastTick           = 0;
    uint64_t                   prevShownTick      = 0;
    uint64_t                   prevPostIkTick     = 0;
    uint64_t                   returnStartTick    = 0;
    uint64_t                   returnDurationMs   = 180;
    uint64_t                   activeClipDriveGen = 1;
    uint64_t                   activeClipOrigin   = 0;
    const Animation::Sequence* activeClipSeq      = nullptr;
    Animation::Sequence        returnSeq;

    AnimBlend blend;
    AnimBlend returnBlend;

    OverlayPtr overlayState;

    std::array<uint8_t, MaxBones>                upperBodyMask{};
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

// ============================================================================
// Synthetic 110-node X-SOMA + 31-node HUMANS.MDH AND 23-node + 12-node Fixtures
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

bool isAligned16(const void* p) noexcept {
  return p != nullptr && (reinterpret_cast<uintptr_t>(p) % 16u) == 0u;
  }

asset::ModelHierarchy buildXSomaHierarchy() {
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
  const int16_t head  = addNode("Head", neck1, 0.f, 15.f, 0.f);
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

  auto addTwist = [&](const char* bone, const char* of, const char* against, const char* axis, float share) {
    RenderRigSpec::Twist t;
    t.bone    = bone;
    t.of      = of;
    t.against = against;
    t.axis    = axis;
    t.share   = share;
    spec.twists.push_back(std::move(t));
    };
  addTwist("LeftForeArmTwist1",  "LeftHand",  "LeftForeArm",  "LeftHand",  0.5f);
  addTwist("RightForeArmTwist1", "RightHand", "RightForeArm", "RightHand", 0.5f);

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

asset::ModelHierarchy buildSmallRigHierarchy() {
  asset::ModelHierarchy src{};
  auto addNode = [&](const char* nodeName, int16_t parent, float x, float y, float z) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.parent_index = parent;
    n.name         = nodeName;
    n.transform    = toAssetMat4(makeOffset(x, y, z));
    src.nodes.push_back(std::move(n));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = addNode("Root", -1, 0.f, 0.f, 0.f);
  const int16_t hips   = addNode("Hips", root, 0.f, 95.f, 0.f);
  const int16_t s1     = addNode("Spine1", hips, 0.f, 8.f, 0.f);
  const int16_t s2     = addNode("Spine2", s1, 0.f, 10.f, 0.f);
  const int16_t chest  = addNode("Chest", s2, 0.f, 12.f, 0.f);
  const int16_t neck1  = addNode("Neck1", chest, 0.f, 22.f, 0.f);
  (void)addNode("Head", neck1, 0.f, 14.f, 0.f);

  const int16_t lSh    = addNode("LeftShoulder", chest, -5.f, 20.f, 0.f);
  const int16_t lAr    = addNode("LeftArm", lSh, -15.f, 0.f, 0.f);
  const int16_t lFa    = addNode("LeftForeArm", lAr, -26.f, 0.f, 0.f);
  (void)addNode("LeftHand", lFa, -24.f, 0.f, 0.f);

  const int16_t rSh    = addNode("RightShoulder", chest, 5.f, 20.f, 0.f);
  const int16_t rAr    = addNode("RightArm", rSh, 15.f, 0.f, 0.f);
  const int16_t rFa    = addNode("RightForeArm", rAr, 26.f, 0.f, 0.f);
  (void)addNode("RightHand", rFa, 24.f, 0.f, 0.f);

  const int16_t lLg    = addNode("LeftLeg", hips, -11.f, -8.f, 0.f);
  const int16_t lSn    = addNode("LeftShin", lLg, 0.f, -44.f, 0.f);
  const int16_t lFt    = addNode("LeftFoot", lSn, 0.f, -44.f, 0.f);
  (void)addNode("LeftToeBase", lFt, 0.f, 0.f, 12.f);

  const int16_t rLg    = addNode("RightLeg", hips, 11.f, -8.f, 0.f);
  const int16_t rSn    = addNode("RightShin", rLg, 0.f, -44.f, 0.f);
  const int16_t rFt    = addNode("RightFoot", rSn, 0.f, -44.f, 0.f);
  (void)addNode("RightToeBase", rFt, 0.f, 0.f, 12.f);

  require(src.nodes.size() == 23, "small synthetic rig hierarchy must have exact 23 nodes");
  src.bbox.min       = {-40.f, 0.f, -40.f};
  src.bbox.max       = { 40.f, 185.f, 40.f};
  src.collision_bbox = src.bbox;
  return src;
  }

asset::ModelHierarchy buildSmallSourceHierarchy() {
  asset::ModelHierarchy h{};
  h.bbox           = {{-50.f, 0.f, -50.f}, {50.f, 185.f, 50.f}};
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
  const int16_t pelvis = add("BIP01 PELVIS", root, 0.f, 95.f, 0.f);
  const int16_t spine1 = add("BIP01 SPINE1", pelvis, 0.f, 18.f, 0.f);
  const int16_t head   = add("BIP01 HEAD", spine1, 0.f, 48.f, 0.f);
  (void)head;
  const int16_t lUp = add("BIP01 L UPPERARM", spine1, -18.f, 22.f, 0.f);
  add("BIP01 L HAND", lUp, -48.f, 0.f, 0.f);
  const int16_t rUp = add("BIP01 R UPPERARM", spine1, 18.f, 22.f, 0.f);
  add("BIP01 R HAND", rUp, 48.f, 0.f, 0.f);
  const int16_t lTh = add("BIP01 L THIGH", pelvis, -11.f, -8.f, 0.f);
  add("BIP01 L FOOT", lTh, 0.f, -88.f, 0.f);
  const int16_t rTh = add("BIP01 R THIGH", pelvis, 11.f, -8.f, 0.f);
  add("BIP01 R FOOT", rTh, 0.f, -88.f, 0.f);

  require(h.nodes.size() == 12, "small synthetic source hierarchy must have exact 12 nodes");
  return h;
  }

RenderRigSpec buildSmallRigSpec() {
  RenderRigSpec spec;
  spec.name       = "SMALL_RIG_23";
  spec.skeleton   = "SMALL_RIG_23.MDH";
  spec.source     = "SMALL_SRC_12.MDH";
  spec.rootBone   = "Hips";
  spec.rootSource = "BIP01 PELVIS";
  spec.rootKnees  = false;

  auto map = [&](const char* rigBone, const char* srcBone) {
    RenderRigSpec::Bone b;
    b.name   = rigBone;
    b.source = srcBone;
    b.align  = IkMath::Quat{1.f, 0.f, 0.f, 0.f};
    spec.bones.push_back(std::move(b));
    };
  map("Root",      "BIP01");
  map("Hips",      "BIP01 PELVIS");
  map("Spine1",    "BIP01 SPINE1");
  map("Head",      "BIP01 HEAD");
  map("LeftArm",   "BIP01 L UPPERARM");
  map("LeftHand",  "BIP01 L HAND");
  map("RightArm",  "BIP01 R UPPERARM");
  map("RightHand", "BIP01 R HAND");
  map("LeftLeg",   "BIP01 L THIGH");
  map("LeftFoot",  "BIP01 L FOOT");
  map("RightLeg",  "BIP01 R THIGH");
  map("RightFoot", "BIP01 R FOOT");
  return spec;
  }

struct RigContext final {
  Skeleton                   srcSkel;
  std::unique_ptr<RenderRig> renderRig;

  explicit RigContext(bool smallRig = false)
    : srcSkel(smallRig ? buildSmallSourceHierarchy() : buildHumansHierarchy(),
              nullptr,
              smallRig ? "SMALL_SRC_12.MDH" : "HUMANS.MDH") {
    const auto rh = smallRig ? buildSmallRigHierarchy() : buildXSomaHierarchy();
    asset::ModelHierarchy srcH{};
    srcH.nodes.reserve(srcSkel.nodes.size());
    for(const auto& node : srcSkel.nodes) {
      asset::ModelHierarchyNode hn{};
      hn.name         = node.name;
      hn.parent_index = (node.parent < srcSkel.nodes.size()) ? int16_t(node.parent) : int16_t(-1);
      hn.transform    = toAssetMat4(node.tr);
      srcH.nodes.push_back(std::move(hn));
      }
    renderRig = RenderRig::build(smallRig ? buildSmallRigSpec() : buildSyntheticXSomaRigSpec(), rh, srcH);
    require(renderRig != nullptr, "synthetic RenderRig must build");
    }

  const Skeleton& rigSkel() const { return renderRig->skeleton(); }
  };

struct ClipBundle final {
  Animation::Sequence                       seq;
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
                         bool rootMotion = false,
                         bool hipsOnlyMotion = false) {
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
  c->timing.hasMoveTr = rootMotion || hipsOnlyMotion;
  if(rootMotion || hipsOnlyMotion)
    c->timing.moveTr = {0.f, 0.f, 80.f};

  for(std::string_view bn : targetBones) {
    const size_t idx = skel.findNode(bn);
    if(idx < skel.nodes.size())
      c->xsomaNodeIndex.push_back(uint32_t(idx));
    }

  const size_t idSize  = c->xsomaNodeIndex.size();
  const size_t rootIdx = skel.findNode("Root");
  const size_t hipsIdx = skel.findNode("Hips");
  c->xsomaSamples.resize(size_t(numFrames) * idSize);
  for(uint32_t f = 0; f < numFrames; ++f) {
    const float u = numFrames > 1 ? float(f) / float(numFrames - 1) : 0.f;
    for(size_t ci = 0; ci < idSize; ++ci) {
      const size_t boneIdx     = c->xsomaNodeIndex[ci];
      asset::AnimationSample s = baselineSampleFromLocalMatrix(skel.nodes[boneIdx].tr);
      const float ang          = baseAngleRad * (0.35f + 0.65f * std::sin(u * kPi + float(ci) * 0.4f));
      s.rotation               = asset::Quat(std::cos(ang * 0.5f), std::sin(ang * 0.5f), 0.f, 0.f);
      if(rootMotion && boneIdx == rootIdx)
        s.position.z += 80.f * u;
      if(hipsOnlyMotion && boneIdx == hipsIdx) {
        s.position.z += 40.f * u;
        s.position.y -= 6.f * std::sin(u * kPi);
        }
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
    const bool   isWalk = f >= framesPerClip;
    const size_t localF = f % framesPerClip;
    const float  phase  = float(localF) / float(std::max<size_t>(framesPerClip - 1, 1));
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
      const float  v = isWalk ? (1.0f + 0.05f * float(d)) : 0.f;
      const size_t b = f / MotionMatchBank::BlockSize;
      feats[f * D + d] = v;
      bmin[b * D + d]  = std::min(bmin[b * D + d], v);
      bmax[b * D + d]  = std::max(bmax[b * D + d], v);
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

void primeSkeletonCaches(const RigContext& ctx) {
  auto primer = std::make_unique<XsomaPose>();
  primer->bind(ctx.renderRig.get(), &ctx.srcSkel);
  (void)primer->isFootIkValid();
  (void)primer->isLeanValid();
  (void)primer->isGazeValid();
  (void)primer->isFlinchValid();
  (void)primer->isReachValid();
  require(!primer->hasOverlayStateAllocated() && !primer->hasReturnStateAllocated() &&
          !primer->hasPhysicalDeltaAllocated() && !primer->hasGroundIkAllocated() &&
          !primer->hasReactionIkAllocated() && !primer->hasBlendAllocated(),
          "priming Skeleton RigCacheSlots must not allocate lazy states");
  }

// ============================================================================
// 1. Layout & Footprint
// ============================================================================

void testLayoutAndFootprint() {
  const size_t baselineBytes = sizeof(BaselineInlineXsomaPose);
  const size_t slabBytes     = sizeof(XsomaPose);
  const size_t savedBytes    = (baselineBytes > slabBytes) ? (baselineBytes - slabBytes) : 0;
  const size_t retStateBytes = XsomaPoseSlabContract::returnStateBytes();

  std::printf("XsomaPose BoneSlab footprint: sizeof(BaselineInlineXsomaPose)=%zu B -> "
              "sizeof(XsomaPose)=%zu B (saved %zu B) | sizeof(ReturnState)=%zu B\n",
              baselineBytes, slabBytes, savedBytes, retStateBytes);

  require(slabBytes <= 1024, "sizeof(XsomaPose) must be <= 1024 B");
  require(savedBytes > 52000, "XsomaPose must save > 52,000 B vs BaselineInlineXsomaPose");
  require(retStateBytes > 0, "sizeof(ReturnState) must be > 0");

  auto xp = std::make_unique<XsomaPose>();
  require(!xp->isBound() && !xp->isActive() && !xp->isReturning(),
          "default-constructed XsomaPose must be unbound and inactive");
  require(xp->boneCount() == 0 && xp->shadowBoneCount() == 0,
          "default-constructed XsomaPose must have 0 bone and shadow counts");
  require(xp->boneSlabBytes() == 0 && xp->physicalBufferBytes() == 0,
          "default-constructed XsomaPose must have 0 slab and physical buffer bytes");
  require(xp->transform() == nullptr && xp->shadowTransform() == nullptr &&
          xp->baseSamples() == nullptr && xp->composedSamples() == nullptr,
          "default-constructed XsomaPose pointers must be null");
  require(!xp->hasOverlayStateAllocated() && !xp->hasReturnStateAllocated() &&
          !xp->hasPhysicalDeltaAllocated() && !xp->hasPhysicalDelta() &&
          !xp->hasActiveOverlays() && !xp->isPelvisFloorClampActive(),
          "default-constructed XsomaPose lazy flags must all be false");
  require(XsomaPoseSlabContract::returnPtr(*xp) == nullptr &&
          XsomaPoseSlabContract::overlayPtr(*xp) == nullptr,
          "default-constructed XsomaPose lazy pointers must be null");
  }

// ============================================================================
// 2. Unbound Zero-Alloc Safety
// ============================================================================

void testUnboundZeroAllocSafety() {
  const RigContext ctx(false);
  primeSkeletonCaches(ctx);

  const ClipBundle clip = makeXsomaClip(
      ctx.rigSkel(), "UNBOUND_CLIP", 1,
      {"Root", "Hips", "Spine1", "Chest"},
      "Spine1", 100, 100, 5, 25.f, true, 0.2f, false);
  const XsomaPose::OverlayInput ovIn{&clip.seq, clip.clip.get(), 1, 0, 1.f};

  const Tempest::Matrix4x4 worldPos = makeOffset(10.f, 20.f, -30.f, 15.f);
  std::vector<Tempest::Matrix4x4> pal(110, Tempest::Matrix4x4::mkIdentity());
  std::vector<Tempest::Matrix4x4> src(31, Tempest::Matrix4x4::mkIdentity());
  std::vector<asset::AnimationSample> samples(110);

  const std::filesystem::path tmpBankPath =
      std::filesystem::temp_directory_path() /
      ("gothic_xsoma_slab_unbound_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx))) + ".parkourclips");
  TempFileGuard bankGuard(tmpBankPath);
  writeSyntheticParkourBank(tmpBankPath, 16);
  MotionMatchBank bank;
  require(bank.load(tmpBankPath), "synthetic MotionMatchBank must load");
  MotionMatcher matcher;
  require(matcher.bind(&bank, ctx.rigSkel()), "MotionMatcher must bind");
  MotionMatchQuery q{};
  q.desiredVelCmS = {0.f, 120.f};
  const auto step = matcher.step(1.f / 60.f, q, true);

  auto verifyUnboundOps = [&](XsomaPose& xp, const char* phaseLabel) {
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp.bind(nullptr, nullptr);
      require(matricesExact(xp.bone(0), Tempest::Matrix4x4::mkIdentity()), phaseLabel);
      require(matricesExact(xp.bone(127), Tempest::Matrix4x4::mkIdentity()), phaseLabel);
      require(matricesExact(xp.shadowBone(0), Tempest::Matrix4x4::mkIdentity()), phaseLabel);
      require(matricesExact(xp.shadowBone(127), Tempest::Matrix4x4::mkIdentity()), phaseLabel);
      require(!xp.isUpperBodyBone(0) && !xp.isUpperBodyBone(127), phaseLabel);
      xp.flushSkeleton();
      require(!xp.syncShadowBasePose(), phaseLabel);
      require(!xp.applyPhysicalDelta(src.data(), src.size()), phaseLabel);
      xp.clearPhysicalDelta();
      require(!xp.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{}), phaseLabel);
      xp.beginReturnToLayer2B(100, false, 180, false);
      xp.beginReturnToLayer2B(100, true, 180, false);
      require(!xp.blendReturnPalette(worldPos, pal.data(), pal.size(), 116), phaseLabel);
      xp.beginFromWorldPalette(worldPos, pal.data(), pal.size(), 120);
      xp.evaluateMotionMatch(matcher, step, 136, worldPos);
      xp.evaluateClipSamples(samples.data(), samples.size(), true, 152, worldPos);
      xp.evaluateXsomaClip(clip.seq, *clip.clip, 0, true, 168, worldPos, 1);
      xp.importWorldPalette(worldPos, pal.data(), pal.size(), 184);
      xp.evaluateOverlays(&ovIn, 1, 200);
      xp.clearOverlays(false, 216);
      xp.clearOverlays(true, 232);
      xp.setObjectMatrix(worldPos, true);
      xp.setObjectMatrix(makeOffset(1.f, 2.f, 3.f), false);
      xp.setPelvisFloorClamp(80.f, 100.f, 0.25f, 240);
      xp.clearPelvisFloorClamp();
      require(!xp.updateLean(Lean::Input{true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 16}), phaseLabel);
      xp.prepareFootIkCapture();
      require(!xp.updateFootIk(FootIk::Input{}), phaseLabel);
      require(!xp.updateGaze(Gaze::Input{}), phaseLabel);
      require(!xp.updateFlinch(Flinch::Input{}), phaseLabel);
      require(!xp.updateReach(Reach::Input{}), phaseLabel);
    }
    if(kCanCountAllocs)
      require(allocs == 0 && bytes == 0, "unbound XsomaPose operations must perform 0 heap allocs");
    require(!xp.isBound() && xp.boneCount() == 0 && xp.shadowBoneCount() == 0 &&
            xp.boneSlabBytes() == 0 && xp.physicalBufferBytes() == 0 &&
            !xp.hasReturnStateAllocated() && !xp.hasPhysicalDeltaAllocated() &&
            !xp.hasOverlayStateAllocated(),
            "unbound ops must preserve empty/unallocated state");
    };

  XsomaPose defaultXp;
  verifyUnboundOps(defaultXp, "default-constructed unbound ops");

  defaultXp.bind(ctx.renderRig.get(), &ctx.srcSkel);
  defaultXp.bind(nullptr, nullptr);
  verifyUnboundOps(defaultXp, "post-unbind unbound ops");
  }

// ============================================================================
// 3. Cold bind(rig, skel) Footprint & Laziness
// ============================================================================

void testColdBindFootprintAndLaziness() {
  const RigContext ctx110(false);
  const RigContext ctxSmall(true);
  primeSkeletonCaches(ctx110);
  primeSkeletonCaches(ctxSmall);

  // 1) Cold bind on 110-node X-SOMA + 31-node HUMANS.MDH
  {
    auto xp = std::make_unique<XsomaPose>();
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    }
    require(xp->isBound() && xp->boneCount() == 110 && xp->shadowBoneCount() == 31,
            "cold 110/31 bind must report 110 rig and 31 shadow bones");
    require(xp->boneSlabBytes() > 0 && xp->boneSlabBytes() <= 21504,
            "110/31 BoneSlab without shared bindSamples/upperBodyMask must be <= 21,504 B");
    require(isAligned16(xp->transform()) && isAligned16(xp->shadowTransform()),
            "110/31 BoneSlab transform() and shadowTransform() must be 16-byte aligned");
    require(xp->baseSamples() != nullptr && xp->composedSamples() != nullptr,
            "bound XsomaPose sample pointers must be non-null");
    require(!xp->hasOverlayStateAllocated() && !xp->hasReturnStateAllocated() &&
            !xp->hasPhysicalDeltaAllocated() && !xp->hasGroundIkAllocated() &&
            !xp->hasReactionIkAllocated() && !xp->hasBlendAllocated() && xp->physicalBufferBytes() == 0,
            "cold 110/31 bind must leave all lazy states unallocated");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xp->boneSlabBytes(),
              "cold 110/31 bind must perform exactly 1 contiguous BoneSlab allocation");
  }

  // 2) Cold bind on smaller 23-bone rig / 12-bone shadow
  {
    auto xp = std::make_unique<XsomaPose>();
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    }
    require(xp->isBound() && xp->boneCount() == 23 && xp->shadowBoneCount() == 12,
            "cold 23/12 bind must report 23 rig and 12 shadow bones");
    require(xp->boneSlabBytes() > 0 && xp->boneSlabBytes() <= 4992,
            "23/12 BoneSlab must scale proportionally (<= 4,992 B)");
    require(isAligned16(xp->transform()) && isAligned16(xp->shadowTransform()),
            "23/12 BoneSlab transform() and shadowTransform() must be 16-byte aligned");
    require(!xp->hasOverlayStateAllocated() && !xp->hasReturnStateAllocated() &&
            !xp->hasPhysicalDeltaAllocated() && !xp->hasGroundIkAllocated() &&
            !xp->hasReactionIkAllocated() && !xp->hasBlendAllocated(),
            "cold 23/12 bind must leave all lazy states unallocated");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xp->boneSlabBytes(),
              "cold 23/12 bind must perform exactly 1 contiguous BoneSlab allocation");
  }

  // 3) Cold bind(rig, nullptr) -> shadowCount == 0, shadowTransform() == nullptr
  {
    auto xp = std::make_unique<XsomaPose>();
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp->bind(ctx110.renderRig.get(), nullptr);
    }
    require(xp->isBound() && xp->boneCount() == 110 && xp->shadowBoneCount() == 0,
            "bind(rig, nullptr) must bind rig bones with 0 shadow bones");
    require(xp->shadowTransform() == nullptr && !xp->syncShadowBasePose(),
            "bind(rig, nullptr) must have null shadowTransform() and syncShadowBasePose() == false");
    require(matricesExact(xp->shadowBone(0), Tempest::Matrix4x4::mkIdentity()),
            "bind(rig, nullptr) shadowBone(0) must return identity");
    require(isAligned16(xp->transform()) && xp->boneSlabBytes() > 0 && xp->boneSlabBytes() <= 28672,
            "bind(rig, nullptr) must allocate aligned rig-only BoneSlab");
    require(!xp->hasOverlayStateAllocated() && !xp->hasReturnStateAllocated() &&
            !xp->hasPhysicalDeltaAllocated(),
            "bind(rig, nullptr) must leave lazy states unallocated");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xp->boneSlabBytes(),
              "bind(rig, nullptr) must perform exactly 1 BoneSlab allocation");
  }

  // 3b) Cold bind(nullptr, &srcSkel) -> numBones == 0, shadowCount > 0 (shadow-only slab)
  {
    auto xp = std::make_unique<XsomaPose>();
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp->bind(nullptr, &ctx110.srcSkel);
    }
    require(!xp->isBound() && xp->boneCount() == 0 && xp->shadowBoneCount() == 31,
            "bind(nullptr, skel) must have !isBound(), boneCount==0, shadowBoneCount==31");
    require(xp->transform() == nullptr && isAligned16(xp->shadowTransform()) &&
            xp->baseSamples() == nullptr && xp->composedSamples() == nullptr &&
            xp->boneSlabBytes() > 0 && !xp->syncShadowBasePose(),
            "bind(nullptr, skel) must have null transform, aligned shadowTransform, and syncShadowBasePose()==false");
    require(matricesExact(xp->shadowBone(0), Tempest::Matrix4x4::mkIdentity()),
            "bind(nullptr, skel) shadowBone(0) must return identity");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xp->boneSlabBytes(),
              "bind(nullptr, skel) must perform 1 shadow-only BoneSlab allocation");

    // Copy & move in shadow-only state
    XsomaPose shadowCopy(*xp);
    require(!shadowCopy.isBound() && shadowCopy.boneCount() == 0 && shadowCopy.shadowBoneCount() == 31 &&
            shadowCopy.shadowTransform() != nullptr && shadowCopy.shadowTransform() != xp->shadowTransform() &&
            shadowCopy.boneSlabBytes() == xp->boneSlabBytes(),
            "shadow-only copy ctor must clone BoneSlab cleanly");
    const Tempest::Matrix4x4* const movedShadowPtr = shadowCopy.shadowTransform();
    XsomaPose shadowMoved(std::move(shadowCopy));
    require(shadowMoved.shadowTransform() == movedShadowPtr && shadowMoved.shadowBoneCount() == 31,
            "shadow-only move ctor must transfer shadowTransform");
    require(!shadowCopy.isBound() && shadowCopy.shadowBoneCount() == 0 &&
            shadowCopy.shadowTransform() == nullptr && shadowCopy.boneSlabBytes() == 0,
            "shadow-only moved-from pose must be cleanly empty");

    // Rebind shadow-only pose to smallRig+smallSkel, then unbind
    xp->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    require(xp->isBound() && xp->boneCount() == 23 && xp->shadowBoneCount() == 12 &&
            xp->boneSlabBytes() <= 8192,
            "shadow-only pose rebind to smallRig+smallSkel must succeed cleanly");
    xp->bind(nullptr, nullptr);
    require(!xp->isBound() && xp->boneCount() == 0 && xp->shadowBoneCount() == 0 &&
            xp->boneSlabBytes() == 0 && xp->shadowTransform() == nullptr,
            "unbind from shadow-only/rebound pose must free slab cleanly");
  }

  // 4) Hybrid mode: importWorldPalette + evaluateOverlays without Layer 2A activation
  {
    const ClipBundle ovClip = makeXsomaClip(
        ctx110.rigSkel(), "HYBRID_OV", 2,
        {"Spine1", "Chest", "RightArm", "RightForeArm", "RightHand"},
        "Spine1", 100, 150, 5, 25.f, false, 0.5f, false);
    const Tempest::Matrix4x4 worldPos = makeOffset(50.f, 0.f, 80.f, 10.f);
    std::vector<Tempest::Matrix4x4> pal(110, Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < pal.size(); ++i)
      pal[i] = worldPos * ctx110.rigSkel().tr[i];

    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);

    uint64_t importAllocs = 0, importBytes = 0;
    {
      ScopedAllocCounter c(importAllocs, importBytes);
      xp->importWorldPalette(worldPos, pal.data(), pal.size(), 100);
    }
    if(kCanCountAllocs)
      require(importAllocs == 0 && importBytes == 0,
              "importWorldPalette without overlays must perform 0 heap allocs");
    require(!xp->hasOverlayStateAllocated() && !xp->hasReturnStateAllocated() &&
            !xp->hasPhysicalDeltaAllocated(),
            "importWorldPalette must leave OverlayState, ReturnState, and physicalTr unallocated");

    const XsomaPose::OverlayInput ovIn{&ovClip.seq, ovClip.clip.get(), 10, 0, 1.f};
    xp->evaluateOverlays(&ovIn, 1, 116);
    require(xp->hasOverlayStateAllocated() && xp->hasActiveOverlays(),
            "hybrid evaluateOverlays must allocate OverlayState");
    require(!xp->hasReturnStateAllocated() && !xp->hasPhysicalDeltaAllocated(),
            "hybrid evaluateOverlays must leave ReturnState and physicalTr unallocated");
  }
  }

// ============================================================================
// 4. First-Use & Warm Zero-Alloc Invariants
// ============================================================================

void testFirstUseAndWarmZeroAllocInvariants() {
  const RigContext ctx110(false);
  const RigContext ctxSmall(true);
  primeSkeletonCaches(ctx110);
  primeSkeletonCaches(ctxSmall);

  const ClipBundle locoClip = makeXsomaClip(
      ctx110.rigSkel(), "WARM_LOCO", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 120, 120, 9, 25.f, true, 0.25f, true);
  const ClipBundle ovClip = makeXsomaClip(
      ctx110.rigSkel(), "WARM_OV", 2,
      {"Spine1", "Chest", "RightArm", "RightForeArm", "RightHand"},
      "Spine1", 100, 150, 5, 25.f, false, 0.55f, false);

  const std::filesystem::path tmpBankPath =
      std::filesystem::temp_directory_path() /
      ("gothic_xsoma_slab_mm_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx110))) + ".parkourclips");
  TempFileGuard bankGuard(tmpBankPath);
  writeSyntheticParkourBank(tmpBankPath, 16);
  MotionMatchBank bank;
  require(bank.load(tmpBankPath), "MotionMatchBank must load");
  MotionMatcher matcher;
  require(matcher.bind(&bank, ctx110.rigSkel()), "MotionMatcher must bind");
  MotionMatchQuery mmQuery{};
  mmQuery.desiredVelCmS = {0.f, 145.f};
  const auto warmStep0 = matcher.step(1.f / 60.f, mmQuery, true);
  require(warmStep0.valid, "MotionMatcher warm step must succeed");

  const Tempest::Matrix4x4 worldPos = makeOffset(180.f, 0.f, -90.f, 25.f);
  std::vector<Tempest::Matrix4x4> pal(110, Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < pal.size(); ++i)
    pal[i] = worldPos * ctx110.rigSkel().tr[i];
  std::vector<asset::AnimationSample> clipSamples(110);

  // A) Layer 2A first-use blend prep -> 0-alloc steady locomotion (including after hybrid importWorldPalette)
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    for(size_t i = 0; i < xp->boneCount(); ++i)
      clipSamples[i] = xp->baseSamples()[i];

    // Hybrid importWorldPalette sets hasShownFrame=true while blendPrepared=false;
    // transitioning to Layer 2A must lazily prepare blend without error, then run at 0 allocs.
    xp->importWorldPalette(worldPos, pal.data(), pal.size(), 900);
    {
      uint64_t firstA = 0, firstB = 0;
      {
        ScopedAllocCounter c(firstA, firstB);
        xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 916, worldPos, 1);
      }
      if(kCanCountAllocs)
        require(firstA >= 1 && firstB > 0, "first Layer 2A activation must prepare blend vectors");
    }
    require(!xp->hasReturnStateAllocated() && !xp->hasPhysicalDeltaAllocated() &&
            !xp->hasOverlayStateAllocated(),
            "Layer 2A activation must leave ReturnState, physicalTr, and OverlayState unallocated");

    uint64_t steadyA = 0, steadyB = 0;
    {
      ScopedAllocCounter c(steadyA, steadyB);
      for(int f = 1; f <= 8; ++f) {
        const uint64_t t = uint64_t(916 + f * 16);
        xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, uint64_t(f * 16), false, t, worldPos, 1);
        xp->flushSkeleton();
        (void)xp->fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
        }
      for(int f = 0; f < 4; ++f) {
        const uint64_t t = uint64_t(1100 + f * 16);
        xp->evaluateClipSamples(clipSamples.data(), clipSamples.size(), f == 0, t, worldPos);
        }
      for(int f = 0; f < 4; ++f) {
        const uint64_t t = uint64_t(1200 + f * 16);
        const auto st = matcher.step(1.f / 60.f, mmQuery, false);
        xp->evaluateMotionMatch(matcher, st, t, worldPos);
        }
      xp->setObjectMatrix(makeOffset(182.f, 0.f, -88.f, 25.f), true);
    }
    if(kCanCountAllocs)
      require(steadyA == 0 && steadyB == 0, "steady Layer 2A locomotion frames must perform 0 heap allocs");
    require(!xp->hasReturnStateAllocated() && !xp->hasPhysicalDeltaAllocated() &&
            !xp->hasOverlayStateAllocated(),
            "steady Layer 2A frames must not allocate lazy states");
  }

  // B) ReturnState lazy allocation, immediate no-alloc guard, and warm repeat cycles
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    xp->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 100);
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 116, worldPos, 1);
    require(!xp->hasReturnStateAllocated(), "pre-return locomotion must leave ReturnState null");

    // Immediate beginReturnToLayer2B must do 0 allocs and not allocate ReturnState
    {
      uint64_t immA = 0, immB = 0;
      {
        ScopedAllocCounter c(immA, immB);
        xp->beginReturnToLayer2B(132, true, 180, false);
        // Inactive smooth return must also do 0 allocs
        xp->beginReturnToLayer2B(148, false, 180, false);
      }
      if(kCanCountAllocs)
        require(immA == 0 && immB == 0, "immediate/inactive beginReturnToLayer2B must do 0 allocs");
      require(!xp->hasReturnStateAllocated() && !xp->isReturning(),
              "immediate beginReturnToLayer2B must leave ReturnState null");
    }

    // Re-enter Layer 2A, then first non-immediate return allocates ReturnState once
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 32, true, 164, worldPos, 1);
    for(size_t i = 0; i < pal.size(); ++i)
      pal[i] = worldPos * ctx110.rigSkel().tr[i];
    uint64_t coldRetA = 0, coldRetB = 0;
    {
      ScopedAllocCounter c(coldRetA, coldRetB);
      xp->beginReturnToLayer2B(180, false, 180, false);
      (void)xp->blendReturnPalette(worldPos, pal.data(), pal.size(), uint64_t(180 + 16));
    }
    require(xp->hasReturnStateAllocated() && xp->isReturning() &&
            XsomaPoseSlabContract::returnPtr(*xp) != nullptr,
            "first non-immediate beginReturnToLayer2B must allocate ReturnState");
    if(kCanCountAllocs)
      require(coldRetA >= 1 && coldRetB >= XsomaPoseSlabContract::returnStateBytes(),
              "cold first return must allocate >= sizeof(ReturnState) bytes");

    const void* const retPtr = XsomaPoseSlabContract::returnPtr(*xp);

    // Steady blendReturnPalette ticks through completion + repeat return cycles -> 0 allocs
    uint64_t warmRetA = 0, warmRetB = 0;
    {
      ScopedAllocCounter c(warmRetA, warmRetB);
      for(int f = 2; f <= 14; ++f) {
        for(size_t i = 0; i < pal.size(); ++i)
          pal[i] = worldPos * ctx110.rigSkel().tr[i];
        (void)xp->blendReturnPalette(worldPos, pal.data(), pal.size(), uint64_t(180 + f * 16));
        }
      require(!xp->isReturning() && xp->hasReturnStateAllocated() &&
              XsomaPoseSlabContract::returnPtr(*xp) == retPtr,
              "completed return must keep ReturnState warm");

      // Re-enter Layer 2A and do a second return cycle
      xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 64, true, 500, worldPos, 1);
      xp->beginReturnToLayer2B(516, false, 180, false);
      for(int f = 1; f <= 14; ++f) {
        for(size_t i = 0; i < pal.size(); ++i)
          pal[i] = worldPos * ctx110.rigSkel().tr[i];
        (void)xp->blendReturnPalette(worldPos, pal.data(), pal.size(), uint64_t(516 + f * 16));
        }
      require(XsomaPoseSlabContract::returnPtr(*xp) == retPtr,
              "repeat return cycles must reuse exact ReturnState pointer");
    }
    if(kCanCountAllocs)
      require(warmRetA == 0 && warmRetB == 0,
              "blendReturnPalette and repeat return cycles must perform 0 heap allocs");
  }

  // C) physicalTr lazy allocation, rejected calls, and repeat apply/clear cycles
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);

    std::vector<Tempest::Matrix4x4> shadowSrc(31, Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < shadowSrc.size(); ++i)
      shadowSrc[i] = xp->shadowBone(i);
    shadowSrc[4].rotateOY(12.f);

    // Rejected calls when idle -> 0 allocs & unallocated
    {
      uint64_t rejA = 0, rejB = 0;
      {
        ScopedAllocCounter c(rejA, rejB);
        require(!xp->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()),
                "idle applyPhysicalDelta must return false");
        xp->clearPhysicalDelta();
      }
      if(kCanCountAllocs)
        require(rejA == 0 && rejB == 0, "idle rejected applyPhysicalDelta must do 0 allocs");
      require(!xp->hasPhysicalDeltaAllocated() && xp->physicalBufferBytes() == 0,
              "idle rejected applyPhysicalDelta must leave physicalTr unallocated");
    }

    // Activate Layer 2A, then test invalid nullptr / short srcCount rejections -> 0 allocs & unallocated
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 1000, worldPos, 1);
    {
      uint64_t rejA = 0, rejB = 0;
      {
        ScopedAllocCounter c(rejA, rejB);
        require(!xp->applyPhysicalDelta(nullptr, 31), "nullptr srcAfter must return false");
        require(!xp->applyPhysicalDelta(shadowSrc.data(), 30), "short srcCount must return false");
      }
      if(kCanCountAllocs)
        require(rejA == 0 && rejB == 0, "bad-arg applyPhysicalDelta must do 0 allocs");
      require(!xp->hasPhysicalDeltaAllocated() && xp->physicalBufferBytes() == 0,
              "bad-arg applyPhysicalDelta must leave physicalTr unallocated");
    }

    // First valid applyPhysicalDelta allocates physicalTr
    {
      uint64_t pdA = 0, pdB = 0;
      {
        ScopedAllocCounter c(pdA, pdB);
        require(xp->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()),
                "valid applyPhysicalDelta must succeed");
      }
      require(xp->hasPhysicalDelta() && xp->hasPhysicalDeltaAllocated() &&
              xp->physicalBufferBytes() >= 110 * sizeof(Tempest::Matrix4x4),
              "valid applyPhysicalDelta must allocate physicalTr");
      if(kCanCountAllocs)
        require(pdA == 1 && pdB >= 110 * sizeof(Tempest::Matrix4x4),
                "first valid applyPhysicalDelta must perform 1 physicalTr allocation");
    }
    const size_t capBytes = xp->physicalBufferBytes();

    // Repeated apply/clear/fillRenderPalette cycles -> 0 allocs
    {
      uint64_t repA = 0, repB = 0;
      {
        ScopedAllocCounter c(repA, repB);
        for(int i = 0; i < 6; ++i) {
          shadowSrc[4].rotateOX(1.5f);
          require(xp->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()),
                  "warm repeat applyPhysicalDelta must succeed");
          require(xp->fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{}),
                  "fillRenderPalette with physical delta must succeed");
          xp->clearPhysicalDelta();
          require(!xp->hasPhysicalDelta(), "clearPhysicalDelta must deactivate physical delta");
          }
      }
      if(kCanCountAllocs)
        require(repA == 0 && repB == 0,
                "repeated applyPhysicalDelta/clearPhysicalDelta cycles must perform 0 heap allocs");
      require(xp->physicalBufferBytes() == capBytes,
              "repeated clearPhysicalDelta must preserve warmed physicalTr capacity");
    }

    // Also verify hybrid overlay-only active state enables applyPhysicalDelta
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    xp->importWorldPalette(worldPos, pal.data(), pal.size(), 1200);
    const XsomaPose::OverlayInput ovIn{&ovClip.seq, ovClip.clip.get(), 5, 0, 1.f};
    xp->evaluateOverlays(&ovIn, 1, 1216);
    require(xp->hasActiveOverlays() && !xp->isActive(), "hybrid mode must have active overlays only");
    require(xp->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()),
            "hybrid overlay-active applyPhysicalDelta must succeed");
    require(xp->hasPhysicalDelta() && xp->hasPhysicalDeltaAllocated(),
            "hybrid overlay-active applyPhysicalDelta must allocate physicalTr");

    // applyPhysicalDelta on bind(rig, nullptr) (shadowCount == 0) after Layer 2A & overlay activation
    // must return false, perform 0 heap allocs, and leave !hasPhysicalDeltaAllocated().
    {
      auto noShadow = std::make_unique<XsomaPose>();
      noShadow->bind(ctx110.renderRig.get(), nullptr);
      noShadow->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 1300, worldPos, 1);
      uint64_t nsA = 0, nsB = 0;
      {
        ScopedAllocCounter c(nsA, nsB);
        require(!noShadow->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()),
                "shadowless Layer 2A applyPhysicalDelta must return false");
        require(!noShadow->applyPhysicalDelta(shadowSrc.data(), 0),
                "shadowless Layer 2A applyPhysicalDelta(count=0) must return false");
      }
      if(kCanCountAllocs)
        require(nsA == 0 && nsB == 0, "shadowless Layer 2A applyPhysicalDelta must perform 0 allocs");
      require(!noShadow->hasPhysicalDeltaAllocated() && noShadow->physicalBufferBytes() == 0,
              "shadowless Layer 2A applyPhysicalDelta must leave physicalTr unallocated");

      noShadow->bind(ctx110.renderRig.get(), nullptr);
      noShadow->importWorldPalette(worldPos, pal.data(), pal.size(), 1320);
      noShadow->evaluateOverlays(&ovIn, 1, 1336);
      require(noShadow->hasActiveOverlays(), "shadowless hybrid overlay must activate");
      uint64_t nsOvA = 0, nsOvB = 0;
      {
        ScopedAllocCounter c(nsOvA, nsOvB);
        require(!noShadow->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()),
                "shadowless overlay-active applyPhysicalDelta must return false");
      }
      if(kCanCountAllocs)
        require(nsOvA == 0 && nsOvB == 0, "shadowless overlay-active applyPhysicalDelta must perform 0 allocs");
      require(!noShadow->hasPhysicalDeltaAllocated() && noShadow->physicalBufferBytes() == 0,
              "shadowless overlay-active applyPhysicalDelta must leave physicalTr unallocated");
    }
  }

  // D) Warm re-bind (same size, shrink to smaller rig, grow from small rig to 110-node, unbind)
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 100, worldPos, 1);
    std::vector<Tempest::Matrix4x4> shadowSrc(31, Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < shadowSrc.size(); ++i)
      shadowSrc[i] = xp->shadowBone(i);
    require(xp->applyPhysicalDelta(shadowSrc.data(), shadowSrc.size()), "warm prep applyPhysicalDelta");
    xp->beginReturnToLayer2B(116, false, 180, false);
    for(size_t i = 0; i < pal.size(); ++i)
      pal[i] = worldPos * ctx110.rigSkel().tr[i];
    (void)xp->blendReturnPalette(worldPos, pal.data(), pal.size(), 132);

    const Tempest::Matrix4x4* const slabTrPtr     = xp->transform();
    const Tempest::Matrix4x4* const slabShadowPtr = xp->shadowTransform();
    const void* const               retPtr        = XsomaPoseSlabContract::returnPtr(*xp);
    const size_t                    physCapBytes  = xp->physicalBufferBytes();
    require(retPtr != nullptr && physCapBytes > 0, "ReturnState and physicalTr must be warmed");

    // Re-bind same 110/31 rig -> 0 allocs, reuses BoneSlab, ReturnState, physicalTr
    uint64_t rebindA = 0, rebindB = 0;
    {
      ScopedAllocCounter c(rebindA, rebindB);
      xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
      require(xp->transform() == slabTrPtr && xp->shadowTransform() == slabShadowPtr,
              "warm rebind same rig must reuse BoneSlab storage");
      require(XsomaPoseSlabContract::returnPtr(*xp) == retPtr && xp->physicalBufferBytes() == physCapBytes,
              "warm rebind must preserve ReturnState and physicalTr capacities");

      // Shrink rebind onto 23/12 rig -> 0 allocs, reuses existing 110/31 BoneSlab
      xp->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
      require(xp->boneCount() == 23 && xp->shadowBoneCount() == 12,
              "shrink rebind must update boneCount and shadowBoneCount");
      require(xp->transform() == slabTrPtr && xp->shadowTransform() == slabShadowPtr,
              "shrink rebind must reuse BoneSlab storage");
      xp->bind(ctxSmall.renderRig.get(), nullptr);
      require(xp->boneCount() == 23 && xp->shadowBoneCount() == 0 && xp->shadowTransform() == nullptr,
              "shrink rebind with null shadow must expose 0 shadow bones and null shadowTransform");

      // Back up to 110/31 (still <= slab capacity) -> 0 allocs
      xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
      require(xp->transform() == slabTrPtr && xp->shadowTransform() == slabShadowPtr,
              "rebind back to capacity must reuse BoneSlab storage");
    }
    if(kCanCountAllocs)
      require(rebindA == 0 && rebindB == 0,
              "warm rebinds within capacity must perform 0 heap allocs");

    // bind(nullptr, nullptr) frees BoneSlab, ReturnState, OverlayState, physicalTr with 0 allocs
    const XsomaPose::OverlayInput ovIn{&ovClip.seq, ovClip.clip.get(), 12, 0, 1.f};
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 200, worldPos, 1);
    xp->evaluateOverlays(&ovIn, 1, 216);
    require(xp->hasOverlayStateAllocated(), "OverlayState must be allocated before unbind check");

    uint64_t unbindA = 0, unbindB = 0;
    {
      ScopedAllocCounter c(unbindA, unbindB);
      xp->bind(nullptr, nullptr);
    }
    if(kCanCountAllocs)
      require(unbindA == 0 && unbindB == 0, "bind(nullptr, nullptr) must perform 0 heap allocs");
    require(!xp->isBound() && xp->boneCount() == 0 && xp->shadowBoneCount() == 0 &&
            xp->boneSlabBytes() == 0 && xp->physicalBufferBytes() == 0 &&
            !xp->hasReturnStateAllocated() && !xp->hasPhysicalDeltaAllocated() &&
            !xp->hasOverlayStateAllocated() && xp->transform() == nullptr &&
            xp->shadowTransform() == nullptr && xp->baseSamples() == nullptr &&
            xp->composedSamples() == nullptr,
            "bind(nullptr, nullptr) must free all slab and lazy buffers");
  }

  // E) Growth from small 23/12 rig to 110/31 rig reallocates cleanly
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    const size_t smallBytes = xp->boneSlabBytes();
    require(xp->boneCount() == 23 && xp->shadowBoneCount() == 12 && smallBytes <= 6144,
            "small rig slab must be <= 6144 B");

    uint64_t growA = 0, growB = 0;
    {
      ScopedAllocCounter c(growA, growB);
      xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    }
    require(xp->boneCount() == 110 && xp->shadowBoneCount() == 31 &&
            xp->boneSlabBytes() > smallBytes && xp->boneSlabBytes() <= 28672 &&
            isAligned16(xp->transform()) && isAligned16(xp->shadowTransform()),
            "growing from small rig to 110/31 rig must reallocate aligned BoneSlab cleanly");
    if(kCanCountAllocs)
      require(growA == 1 && growB == xp->boneSlabBytes(),
              "growing BoneSlab must perform 1 allocation of new slab size");
  }

  // F) Asymmetric BoneSlab growth/shrink: (23/12) -> (23/31) -> (110/12) -> (110/31 with 0 allocs)
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    require(xp->boneCount() == 23 && xp->shadowBoneCount() == 12, "asymmetric step 1: 23/12");

    uint64_t gShA = 0, gShB = 0;
    {
      ScopedAllocCounter c(gShA, gShB);
      xp->bind(ctxSmall.renderRig.get(), &ctx110.srcSkel);
    }
    require(xp->boneCount() == 23 && xp->shadowBoneCount() == 31 &&
            isAligned16(xp->transform()) && isAligned16(xp->shadowTransform()),
            "asymmetric step 2: 23/31 must grow shadow capacity");
    if(kCanCountAllocs)
      require(gShA == 1 && gShB == xp->boneSlabBytes(), "asymmetric step 2 must perform 1 slab alloc");

    uint64_t gBnA = 0, gBnB = 0;
    {
      ScopedAllocCounter c(gBnA, gBnB);
      xp->bind(ctx110.renderRig.get(), &ctxSmall.srcSkel);
    }
    require(xp->boneCount() == 110 && xp->shadowBoneCount() == 12 &&
            isAligned16(xp->transform()) && isAligned16(xp->shadowTransform()),
            "asymmetric step 3: 110/12 must grow bone capacity while preserving shadowCapacity>=31");
    if(kCanCountAllocs)
      require(gBnA == 1 && gBnB == xp->boneSlabBytes(), "asymmetric step 3 must perform 1 slab alloc");

    const Tempest::Matrix4x4* const slabTrPtr = xp->transform();
    const Tempest::Matrix4x4* const slabShPtr = xp->shadowTransform();
    uint64_t fitA = 0, fitB = 0;
    {
      ScopedAllocCounter c(fitA, fitB);
      xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    }
    require(xp->boneCount() == 110 && xp->shadowBoneCount() == 31 &&
            xp->transform() == slabTrPtr && xp->shadowTransform() == slabShPtr,
            "asymmetric step 4: 110/31 must reuse slab since shadowCapacity stayed 31");
    if(kCanCountAllocs)
      require(fitA == 0 && fitB == 0, "asymmetric step 4: 110/31 must perform 0 heap allocs");
  }

  // G) evaluateOverlays() hasActiveOverlays() true -> false -> true across clearOverlays(true) and bind()
  {
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 2000, worldPos, 1);

    const XsomaPose::OverlayInput ov1{&ovClip.seq, ovClip.clip.get(), 10, 0, 1.f};
    xp->evaluateOverlays(&ov1, 1, 2016);
    require(xp->hasActiveOverlays() && xp->hasOverlayStateAllocated(),
            "overlay cycle 1 must activate overlays");

    uint64_t ovCycleA = 0, ovCycleB = 0;
    {
      ScopedAllocCounter c(ovCycleA, ovCycleB);
      xp->clearOverlays(true, 2032);
      require(!xp->hasActiveOverlays() && xp->hasOverlayStateAllocated(),
              "clearOverlays(true) must deactivate overlays while keeping OverlayState warm");
      const XsomaPose::OverlayInput ov2{&ovClip.seq, ovClip.clip.get(), 20, 0, 1.f};
      xp->evaluateOverlays(&ov2, 1, 2048);
      require(xp->hasActiveOverlays(),
              "re-evaluating overlays after clearOverlays(true) must reactivate cleanly");
    }
    if(kCanCountAllocs)
      require(ovCycleA == 0 && ovCycleB == 0,
              "hasActiveOverlays true->false->true across clearOverlays(true) must do 0 allocs");

    xp->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    require(!xp->hasActiveOverlays() && !xp->hasOverlayStateAllocated(),
            "bind() must clear active overlays and release OverlayState");
    const XsomaPose::OverlayInput ov3{&ovClip.seq, ovClip.clip.get(), 30, 0, 1.f};
    xp->evaluateXsomaClip(locoClip.seq, *locoClip.clip, 0, true, 2100, worldPos, 2);
    xp->evaluateOverlays(&ov3, 1, 2116);
    require(xp->hasActiveOverlays() && xp->hasOverlayStateAllocated(),
            "evaluateOverlays after bind() must reactivate and reallocate OverlayState cleanly");
  }
  }

// ============================================================================
// 5. Value Copy & Nothrow Move Isolation + Moved-From Invariants
// ============================================================================

void verifyMovedFromEmpty(const XsomaPose& m, const char* label) {
  require(!m.isBound() && !m.isActive() && !m.isReturning(), label);
  require(!m.hasActiveOverlays() && !m.hasPhysicalDelta() && !m.isPelvisFloorClampActive(), label);
  require(m.boneCount() == 0 && m.shadowBoneCount() == 0, label);
  require(m.boneSlabBytes() == 0 && m.physicalBufferBytes() == 0, label);
  require(!m.hasOverlayStateAllocated() && !m.hasReturnStateAllocated() && !m.hasPhysicalDeltaAllocated() &&
          !m.hasGroundIkAllocated() && !m.hasReactionIkAllocated() && !m.hasBlendAllocated(), label);
  require(m.transform() == nullptr && m.shadowTransform() == nullptr &&
          m.baseSamples() == nullptr && m.composedSamples() == nullptr, label);
  require(XsomaPoseSlabContract::returnPtr(m) == nullptr &&
          XsomaPoseSlabContract::overlayPtr(m) == nullptr, label);
  require(matricesExact(m.bone(0), Tempest::Matrix4x4::mkIdentity()), label);
  require(matricesExact(m.shadowBone(0), Tempest::Matrix4x4::mkIdentity()), label);
  require(!m.isUpperBodyBone(0), label);
  }

void testCopyMoveIsolationAndMovedFrom() {
  const RigContext ctx(false);
  primeSkeletonCaches(ctx);

  const ClipBundle loco = makeXsomaClip(
      ctx.rigSkel(), "CM_LOCO", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 120, 120, 9, 25.f, true, 0.25f, true);
  const ClipBundle ov = makeXsomaClip(
      ctx.rigSkel(), "CM_OV", 2,
      {"Chest", "Neck1", "Head", "RightArm", "RightForeArm", "RightHand"},
      "Chest", 100, 150, 5, 25.f, false, 0.65f, false);

  const Tempest::Matrix4x4 worldPos = makeOffset(100.f, 0.f, -50.f, 30.f);
  std::vector<Tempest::Matrix4x4> pal(110, Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < pal.size(); ++i)
    pal[i] = worldPos * ctx.rigSkel().tr[i];

  // 1) Idle copy ctor & warm idle copy assign (0 allocs)
  {
    auto idleSrc = std::make_unique<XsomaPose>();
    auto idleDst = std::make_unique<XsomaPose>();
    idleSrc->bind(ctx.renderRig.get(), &ctx.srcSkel);
    idleDst->bind(ctx.renderRig.get(), &ctx.srcSkel);

    XsomaPose idleCopy(*idleSrc);
    require(idleCopy.isBound() && idleCopy.boneCount() == 110 && idleCopy.shadowBoneCount() == 31 &&
            idleCopy.transform() != idleSrc->transform() &&
            !idleCopy.hasReturnStateAllocated() && !idleCopy.hasOverlayStateAllocated() &&
            !idleCopy.hasPhysicalDeltaAllocated(),
            "idle copy ctor must allocate independent BoneSlab with lazy states null");

    const Tempest::Matrix4x4* dstTrPtr = idleDst->transform();
    uint64_t idleAssignA = 0, idleAssignB = 0;
    {
      ScopedAllocCounter c(idleAssignA, idleAssignB);
      *idleDst = *idleSrc;
    }
    if(kCanCountAllocs)
      require(idleAssignA == 0 && idleAssignB == 0,
              "warm idle->idle copy assign must perform 0 heap allocs");
    require(idleDst->transform() == dstTrPtr, "warm idle copy assign must reuse BoneSlab");
  }

  // 2) Active + ReturnState + OverlayState + physicalTr copy ctor & warm copy assign
  auto buildPopulated = [&](XsomaPose& xp, uint64_t t0, uint64_t ovOrigin) {
    xp.bind(ctx.renderRig.get(), &ctx.srcSkel);
    xp.evaluateXsomaClip(loco.seq, *loco.clip, 0, true, t0, worldPos, 1);
    const XsomaPose::OverlayInput ovIn{&ov.seq, ov.clip.get(), ovOrigin, 0, 1.f};
    xp.evaluateOverlays(&ovIn, 1, t0 + 16);
    xp.evaluateOverlays(&ovIn, 1, t0 + 120);
    std::vector<Tempest::Matrix4x4> shadowAfter(31, Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < 31; ++i)
      shadowAfter[i] = xp.shadowBone(i);
    shadowAfter[4].rotateOY(18.f);
    require(xp.applyPhysicalDelta(shadowAfter.data(), shadowAfter.size()),
            "populated applyPhysicalDelta must succeed");
    // Also populate ReturnState while keeping overlays (keepOverlays=true)
    xp.beginReturnToLayer2B(t0 + 140, false, 180, true);
    std::vector<Tempest::Matrix4x4> retPal = pal;
    (void)xp.blendReturnPalette(worldPos, retPal.data(), retPal.size(), t0 + 160);
    // Re-enter active & physical delta while ReturnState stays warmed
    xp.evaluateXsomaClip(loco.seq, *loco.clip, 48, true, t0 + 180, worldPos, 2);
    xp.evaluateOverlays(&ovIn, 1, t0 + 196);
    xp.flushSkeleton();
    for(size_t i = 0; i < 31; ++i)
      shadowAfter[i] = xp.shadowBone(i);
    shadowAfter[4].rotateOY(15.f);
    require(xp.applyPhysicalDelta(shadowAfter.data(), shadowAfter.size()),
            "populated second applyPhysicalDelta must succeed");
    };

  auto src = std::make_unique<XsomaPose>();
  auto dst = std::make_unique<XsomaPose>();
  buildPopulated(*src, 1000, 10);
  buildPopulated(*dst, 2000, 20);

  require(src->hasOverlayStateAllocated() && src->hasReturnStateAllocated() &&
          src->hasPhysicalDeltaAllocated() && src->hasPhysicalDelta(),
          "src must hold all lazy states");

  // Copy ctor deep isolation
  auto copied = std::make_unique<XsomaPose>(*src);
  require(copied->transform() != src->transform() &&
          copied->shadowTransform() != src->shadowTransform() &&
          XsomaPoseSlabContract::returnPtr(*copied) != XsomaPoseSlabContract::returnPtr(*src) &&
          XsomaPoseSlabContract::overlayPtr(*copied) != XsomaPoseSlabContract::overlayPtr(*src),
          "copy ctor must own distinct BoneSlab, ReturnState, and OverlayState");

  std::vector<Tempest::Matrix4x4> palSrc(110), palCopy(110);
  require(src->fillRenderPalette(palSrc.data(), palSrc.size(), RenderRig::Hands{}), "src fillRenderPalette");
  require(copied->fillRenderPalette(palCopy.data(), palCopy.size(), RenderRig::Hands{}), "copy fillRenderPalette");
  for(size_t i = 0; i < 110; ++i)
    require(matricesExact(palSrc[i], palCopy[i]), "copy ctor palette must match src bit-for-bit");

  // Mutate src heavily -> copied must be unaffected
  const Tempest::Matrix4x4 savedBone4   = copied->bone(4);
  const Tempest::Matrix4x4 savedShadow4 = copied->shadowBone(4);
  src->clearPhysicalDelta();
  src->clearOverlays(true, 1500);
  src->evaluateXsomaClip(loco.seq, *loco.clip, 80, false, 1520, makeOffset(500.f, 0.f, 500.f), 2);
  require(copied->hasPhysicalDelta() && copied->hasActiveOverlays(),
          "mutating src must not affect copied pose lazy flags");
  require(matricesExact(copied->bone(4), savedBone4) &&
          matricesExact(copied->shadowBone(4), savedShadow4),
          "mutating src must not mutate copied transforms");
  require(copied->fillRenderPalette(palCopy.data(), palCopy.size(), RenderRig::Hands{}), "copied palette still valid");
  for(size_t i = 0; i < 110; ++i)
    require(matricesExact(palSrc[i], palCopy[i]), "mutating src must not affect copied physicalTr palette");

  // Warm copy-assign from populated src (re-populate src first) -> 0 allocs!
  buildPopulated(*src, 3000, 30);
  const Tempest::Matrix4x4* const dstTrBefore  = dst->transform();
  const void* const               dstRetBefore = XsomaPoseSlabContract::returnPtr(*dst);
  const void* const               dstOvBefore  = XsomaPoseSlabContract::overlayPtr(*dst);
  {
    uint64_t warmCopyA = 0, warmCopyB = 0;
    {
      ScopedAllocCounter c(warmCopyA, warmCopyB);
      *dst = *src;
    }
    if(kCanCountAllocs)
      require(warmCopyA == 0 && warmCopyB == 0,
              "warm populated->populated copy-assign with matching warmed capacities must do 0 allocs");
    require(dst->transform() == dstTrBefore &&
            XsomaPoseSlabContract::returnPtr(*dst) == dstRetBefore &&
            XsomaPoseSlabContract::overlayPtr(*dst) == dstOvBefore,
            "warm copy-assign must reuse target BoneSlab, ReturnState, and OverlayState");
  }

  // Self copy-assign -> 0 allocs
  {
    XsomaPose* alias = dst.get();
    uint64_t selfA = 0, selfB = 0;
    {
      ScopedAllocCounter c(selfA, selfB);
      *dst = *alias;
    }
    if(kCanCountAllocs)
      require(selfA == 0 && selfB == 0, "self copy-assign must do 0 allocs");
    require(dst->transform() == dstTrBefore &&
            XsomaPoseSlabContract::returnPtr(*dst) == dstRetBefore,
            "self copy-assign must preserve buffers");
  }

  // Move ctor, move assign, self-move-assign -> 0 allocs + moved-from invariants
  {
    auto mSrc = std::make_unique<XsomaPose>(*src);
    const Tempest::Matrix4x4* const trPtr  = mSrc->transform();
    const Tempest::Matrix4x4* const shPtr  = mSrc->shadowTransform();
    const void* const               retPtr = XsomaPoseSlabContract::returnPtr(*mSrc);
    const void* const               ovPtr  = XsomaPoseSlabContract::overlayPtr(*mSrc);
    const size_t                    slabB  = mSrc->boneSlabBytes();
    const size_t                    physB  = mSrc->physicalBufferBytes();

    uint64_t moveA = 0, moveB = 0;
    {
      ScopedAllocCounter c(moveA, moveB);
      XsomaPose m1(std::move(*mSrc));
      require(m1.transform() == trPtr && m1.shadowTransform() == shPtr &&
              XsomaPoseSlabContract::returnPtr(m1) == retPtr &&
              XsomaPoseSlabContract::overlayPtr(m1) == ovPtr &&
              m1.boneSlabBytes() == slabB && m1.physicalBufferBytes() == physB,
              "move-ctor must transfer all slab and lazy buffers");
      verifyMovedFromEmpty(*mSrc, "moved-from after move-ctor must be cleanly empty");

      *dst = std::move(m1);
      require(dst->transform() == trPtr && dst->shadowTransform() == shPtr &&
              XsomaPoseSlabContract::returnPtr(*dst) == retPtr &&
              XsomaPoseSlabContract::overlayPtr(*dst) == ovPtr &&
              dst->boneSlabBytes() == slabB && dst->physicalBufferBytes() == physB,
              "move-assign must transfer all slab and lazy buffers");
      verifyMovedFromEmpty(m1, "moved-from after move-assign must be cleanly empty");

      XsomaPose* alias = dst.get();
#if defined(__clang__)
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wself-move"
#elif defined(__GNUC__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wself-move"
#endif
      *dst = std::move(*alias);
#if defined(__clang__)
#  pragma clang diagnostic pop
#elif defined(__GNUC__)
#  pragma GCC diagnostic pop
#endif
      require(dst->transform() == trPtr && XsomaPoseSlabContract::returnPtr(*dst) == retPtr,
              "self move-assign must preserve state");
    }
    if(kCanCountAllocs)
      require(moveA == 0 && moveB == 0, "move-ctor, move-assign, and self-move-assign must do 0 allocs");

    // Re-bind a moved-from XsomaPose and verify it works cleanly
    mSrc->bind(ctx.renderRig.get(), &ctx.srcSkel);
    require(mSrc->isBound() && mSrc->boneCount() == 110 && mSrc->shadowBoneCount() == 31,
            "moved-from XsomaPose must support re-bind");
    mSrc->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 4000, worldPos, 1);
    require(mSrc->isActive(), "re-bound moved-from XsomaPose must evaluate cleanly");
  }

  // Copy-assign from empty XsomaPose frees target buffers with 0 allocs
  {
    XsomaPose emptySrc;
    uint64_t clearA = 0, clearB = 0;
    {
      ScopedAllocCounter c(clearA, clearB);
      *dst = emptySrc;
    }
    if(kCanCountAllocs)
      require(clearA == 0 && clearB == 0, "empty->populated copy-assign must do 0 allocs");
    verifyMovedFromEmpty(*dst, "empty->populated copy-assign must clear target");
  }

  // applyPhysicalDelta() -> clearPhysicalDelta() -> copy-assign into cold dst (0 physicalTr allocs)
  {
    auto pdSrc = std::make_unique<XsomaPose>();
    auto pdDst = std::make_unique<XsomaPose>();
    pdSrc->bind(ctx.renderRig.get(), &ctx.srcSkel);
    pdDst->bind(ctx.renderRig.get(), &ctx.srcSkel);
    pdSrc->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 5000, worldPos, 1);
    std::vector<Tempest::Matrix4x4> shadowAfter(31, Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < 31; ++i)
      shadowAfter[i] = pdSrc->shadowBone(i);
    shadowAfter[4].rotateOY(18.f);
    require(pdSrc->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size()),
            "pdSrc applyPhysicalDelta must succeed");
    pdSrc->clearPhysicalDelta();
    require(!pdSrc->hasPhysicalDelta() && pdSrc->hasPhysicalDeltaAllocated(),
            "cleared pdSrc still retains warmed physicalTr capacity");
    require(!pdDst->hasPhysicalDeltaAllocated() && pdDst->physicalBufferBytes() == 0,
            "cold pdDst must start without physicalTr");

    *pdDst = *pdSrc;
    require(!pdDst->hasPhysicalDeltaAllocated() && pdDst->physicalBufferBytes() == 0 &&
            !pdDst->hasPhysicalDelta(),
            "copy-assign from cleared physicalDelta into cold dst must leave physicalTr unallocated");
    // Also check with pdDst blend already prepared so total copy-assign allocs == 0
    pdDst->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 5000, worldPos, 1);
    pdDst->bind(ctx.renderRig.get(), &ctx.srcSkel);
    uint64_t pdWarmCopyA = 0, pdWarmCopyB = 0;
    {
      ScopedAllocCounter c(pdWarmCopyA, pdWarmCopyB);
      *pdDst = *pdSrc;
    }
    if(kCanCountAllocs)
      require(pdWarmCopyA == 0 && pdWarmCopyB == 0,
              "cleared physicalDelta copy-assign into cold-physicalTr dst must do 0 allocs");
    require(!pdDst->hasPhysicalDeltaAllocated() && pdDst->physicalBufferBytes() == 0,
            "warmed blend dst must still have 0 physicalBufferBytes");
  }

  // Mid-return copy/move while isReturning() == true and continuing blendReturnPalette
  {
    auto retSrc = std::make_unique<XsomaPose>();
    retSrc->bind(ctx.renderRig.get(), &ctx.srcSkel);
    retSrc->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 6000, worldPos, 1);
    retSrc->beginReturnToLayer2B(6016, false, 180, false);
    std::vector<Tempest::Matrix4x4> p0 = pal;
    require(retSrc->blendReturnPalette(worldPos, p0.data(), p0.size(), 6032) && retSrc->isReturning(),
            "retSrc must be mid-return after first blendReturnPalette tick");

    XsomaPose retCopy(*retSrc);
    require(retCopy.isReturning() && retCopy.hasReturnStateAllocated() &&
            XsomaPoseSlabContract::returnPtr(retCopy) != XsomaPoseSlabContract::returnPtr(*retSrc),
            "mid-return copy ctor must preserve isReturning() with independent ReturnState");

    std::vector<Tempest::Matrix4x4> pC = pal;
    std::vector<Tempest::Matrix4x4> pM = pal;
    uint64_t retContA = 0, retContB = 0;
    {
      ScopedAllocCounter c(retContA, retContB);
      XsomaPose retMoved(std::move(*retSrc));
      verifyMovedFromEmpty(*retSrc, "mid-return move-from must be empty");
      retSrc.reset();
      require(retMoved.isReturning() && retMoved.hasReturnStateAllocated(),
              "mid-return move-ctor must preserve isReturning()");
      require(retCopy.blendReturnPalette(worldPos, pC.data(), pC.size(), 6048),
              "copied pose must continue blendReturnPalette cleanly after source destruction");
      require(retMoved.blendReturnPalette(worldPos, pM.data(), pM.size(), 6048),
              "moved pose must continue blendReturnPalette cleanly");
      for(size_t i = 0; i < 110; ++i)
        require(matricesExact(pC[i], pM[i]), "mid-return copy vs moved blendReturnPalette must match");
    }
    if(kCanCountAllocs)
      require(retContA == 0 && retContB == 0,
              "continuing blendReturnPalette after mid-return copy/move must do 0 allocs");
  }
  }

// ============================================================================
// 6. 1-to-1 Bitwise Parity vs BaselineInlineXsomaPose Oracle
// ============================================================================

void verifyFullParity(const XsomaPose& slab, const BaselineInlineXsomaPose& base,
                      const RenderRig::Hands& hands, const char* label) {
  require(slab.isBound() == base.isBound(), label);
  require(slab.isActive() == base.isActive(), label);
  require(slab.isReturning() == base.isReturning(), label);
  require(slab.boneCount() == base.boneCount(), label);
  require(slab.shadowBoneCount() == base.shadowBoneCount(), label);
  require(slab.hasActiveOverlays() == base.hasActiveOverlays(), label);
  require(slab.hasPhysicalDelta() == base.hasPhysicalDelta(), label);
  require(slab.isPelvisFloorClampActive() == base.isPelvisFloorClampActive(), label);
  require(slab.hasFootContacts() == base.hasFootContacts(), label);
  require(std::memcmp(&slab.currentFootContacts(), &base.currentFootContacts(),
                      sizeof(MotionMatchBank::FootContacts)) == 0, label);

  for(size_t b = 0; b < slab.boneCount(); ++b) {
    require(slab.isUpperBodyBone(b) == base.isUpperBodyBone(b), label);
    require(sampleExact(slab.baseSamples()[b], base.baseSamples()[b]), label);
    require(sampleExact(slab.composedSamples()[b], base.composedSamples()[b]), label);
    require(matricesExact(slab.bone(b), base.bone(b)), label);
    require(matricesExact(slab.transform()[b], base.transform()[b]), label);
    }
  for(size_t s = 0; s < slab.shadowBoneCount(); ++s) {
    require(matricesExact(slab.shadowBone(s), base.shadowBone(s)), label);
    require(matricesExact(slab.shadowTransform()[s], base.shadowTransform()[s]), label);
    }
  if(slab.isBound()) {
    std::vector<Tempest::Matrix4x4> palS(slab.boneCount(), Tempest::Matrix4x4::mkIdentity());
    std::vector<Tempest::Matrix4x4> palB(base.boneCount(), Tempest::Matrix4x4::mkIdentity());
    const bool okS = slab.fillRenderPalette(palS.data(), palS.size(), hands);
    const bool okB = base.fillRenderPalette(palB.data(), palB.size(), hands);
    require(okS == okB, label);
    if(okS) {
      for(size_t i = 0; i < palS.size(); ++i)
        require(matricesExact(palS[i], palB[i]), label);
      }
    }
  }

void testParityVsBaseline() {
  EnableIkGuard ikGuard;
  const RigContext ctx110(false);
  const RigContext ctxSmall(true);
  primeSkeletonCaches(ctx110);
  primeSkeletonCaches(ctxSmall);

  const ClipBundle locoMove = makeXsomaClip(
      ctx110.rigSkel(), "PAR_LOCO", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 120, 120, 9, 25.f, true, 0.25f, true, false);
  const ClipBundle locoHips = makeXsomaClip(
      ctx110.rigSkel(), "PAR_HIPS", 1,
      {"Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "RightLeg", "RightShin"},
      "Spine1", 120, 120, 7, 12.f, true, 0.35f, false, true);
  const ClipBundle haltClip = makeXsomaClip(
      ctx110.rigSkel(), "PAR_HALT", 1,
      {"Hips", "Spine1", "Chest", "LeftLeg", "RightLeg"},
      "Spine1", 100, 100, 5, 25.f, true, 0.1f, false, false);
  const ClipBundle ovClip = makeXsomaClip(
      ctx110.rigSkel(), "PAR_OV", 2,
      {"Spine1", "Chest", "LeftArm", "LeftHand", "RightArm", "RightForeArm", "RightHand"},
      "Chest", 100, 160, 7, 25.f, false, 0.65f, false, false);

  const std::filesystem::path tmpBankPath =
      std::filesystem::temp_directory_path() /
      ("gothic_xsoma_slab_par_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx110))) + ".parkourclips");
  TempFileGuard bankGuard(tmpBankPath);
  writeSyntheticParkourBank(tmpBankPath, 16);
  MotionMatchBank bank;
  require(bank.load(tmpBankPath), "MotionMatchBank must load");
  MotionMatcher matcher;
  require(matcher.bind(&bank, ctx110.rigSkel()), "MotionMatcher must bind");
  MotionMatchQuery mmQuery{};
  mmQuery.desiredVelCmS = {0.f, 145.f};
  mmQuery.futurePosCm   = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};

  auto slab = std::make_unique<XsomaPose>();
  auto base = std::make_unique<BaselineInlineXsomaPose>();
  const RenderRig::Hands hands{0.4f, {0.2f, 0.6f}, 0.5f, 0.8f};

  verifyFullParity(*slab, *base, hands, "unbound parity");

  // Bind 110/31
  slab->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
  base->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
  verifyFullParity(*slab, *base, hands, "initial 110/31 bind parity");

  const Tempest::Matrix4x4 worldPos0 = makeOffset(100.f, 0.f, -50.f, 15.f);
  std::vector<Tempest::Matrix4x4> palS(110, Tempest::Matrix4x4::mkIdentity());
  std::vector<Tempest::Matrix4x4> palB(110, Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < 110; ++i)
    palS[i] = palB[i] = worldPos0 * ctx110.rigSkel().tr[i];

  // beginFromWorldPalette with prevPalette == nullptr and with prevPalette != nullptr
  slab->beginFromWorldPalette(worldPos0, nullptr, 0, 1000);
  base->beginFromWorldPalette(worldPos0, nullptr, 0, 1000);
  verifyFullParity(*slab, *base, hands, "beginFromWorldPalette(null) parity");

  slab->beginFromWorldPalette(worldPos0, palS.data(), palS.size(), 1020);
  base->beginFromWorldPalette(worldPos0, palB.data(), palB.size(), 1020);
  verifyFullParity(*slab, *base, hands, "beginFromWorldPalette(palette) parity");

  // evaluateMotionMatch (switched + steady)
  for(int f = 0; f < 4; ++f) {
    const auto st = matcher.step(1.f / 60.f, mmQuery, f == 0);
    const uint64_t t = uint64_t(1040 + f * 16);
    slab->evaluateMotionMatch(matcher, st, t, worldPos0);
    base->evaluateMotionMatch(matcher, st, t, worldPos0);
    verifyFullParity(*slab, *base, hands, "evaluateMotionMatch parity");
    }

  // evaluateClipSamples (partial + full)
  std::vector<asset::AnimationSample> customSamples(60);
  for(size_t i = 0; i < customSamples.size(); ++i) {
    customSamples[i] = slab->baseSamples()[i];
    customSamples[i].rotation.x += 0.05f;
    }
  slab->evaluateClipSamples(customSamples.data(), customSamples.size(), true, 1120, worldPos0,
                            MotionMatchBank::FootContacts{true, false, false, true});
  base->evaluateClipSamples(customSamples.data(), customSamples.size(), true, 1120, worldPos0,
                            MotionMatchBank::FootContacts{true, false, false, true});
  verifyFullParity(*slab, *base, hands, "evaluateClipSamples parity");

  // evaluateXsomaClip with Root cancellation + haltSeq + cancelVerticalRootMotion + seqOrigin==0 & !=0
  for(int f = 0; f < 5; ++f) {
    const uint64_t t = uint64_t(1160 + f * 20);
    slab->evaluateXsomaClip(locoMove.seq, *locoMove.clip, uint64_t(f * 20), f == 0, t, worldPos0, 0,
                            &haltClip.seq, 0.35f, true);
    base->evaluateXsomaClip(locoMove.seq, *locoMove.clip, uint64_t(f * 20), f == 0, t, worldPos0, 0,
                            &haltClip.seq, 0.35f, true);
    verifyFullParity(*slab, *base, hands, "evaluateXsomaClip(rootCancel+halt+origin0) parity");
    }
  for(int f = 0; f < 4; ++f) {
    const uint64_t t = uint64_t(1280 + f * 20);
    slab->evaluateXsomaClip(locoHips.seq, *locoHips.clip, uint64_t(f * 20), f == 0, t, worldPos0, 77,
                            nullptr, 0.f, true);
    base->evaluateXsomaClip(locoHips.seq, *locoHips.clip, uint64_t(f * 20), f == 0, t, worldPos0, 77,
                            nullptr, 0.f, true);
    verifyFullParity(*slab, *base, hands, "evaluateXsomaClip(hipsCancel+sparse+origin77) parity");
    }

  // setObjectMatrix(sync=false) + flushSkeleton() parity, then setPelvisFloorClamp
  const Tempest::Matrix4x4 worldPos1 = makeOffset(135.f, 4.f, -20.f, 35.f);
  slab->setObjectMatrix(worldPos1, false);
  base->setObjectMatrix(worldPos1, false);
  slab->flushSkeleton();
  base->flushSkeleton();
  verifyFullParity(*slab, *base, hands, "setObjectMatrix(sync=false)+flushSkeleton parity");

  slab->setPelvisFloorClamp(115.f, 125.f, 0.4f, 1360);
  base->setPelvisFloorClamp(115.f, 125.f, 0.4f, 1360);
  slab->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 80, false, 1380, worldPos1, 55);
  base->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 80, false, 1380, worldPos1, 55);
  verifyFullParity(*slab, *base, hands, "pelvisFloorClamp parity");
  slab->clearPelvisFloorClamp();
  base->clearPelvisFloorClamp();

  const Lean::Input leanIn1{true, true, {100.f, 0.f, -50.f}, {0.f, 0.f, 1.f}, 16};
  const Lean::Input leanIn2{true, true, {135.f, 4.f, -20.f}, {0.2f, 0.f, 0.98f}, 16};
  require(slab->updateLean(leanIn1) == base->updateLean(leanIn1), "lean1 parity");
  require(slab->updateLean(leanIn2) == base->updateLean(leanIn2), "lean2 parity");

  slab->prepareFootIkCapture();
  base->prepareFootIkCapture();
  FootIk::Input footIn{};
  footIn.enable    = true;
  footIn.floorY    = 4.f;
  footIn.dt        = 16;
  footIn.ground[0] = {true, 8.f, {0.f, 1.f, 0.f}, true, 8.f, -1.f};
  footIn.ground[1] = {true, 2.f, {0.f, 1.f, 0.f}, true, 2.f, -1.f};
  require(slab->updateFootIk(footIn, true) == base->updateFootIk(footIn, true), "footIk parity");

  Gaze::Input gazeIn{};
  gazeIn.active  = true;
  gazeIn.target  = {190.f, 165.f, 40.f};
  gazeIn.forward = {0.2f, 0.f, 0.98f};
  gazeIn.source  = Gaze::Source::Talk;
  gazeIn.dt      = 80;
  require(slab->updateGaze(gazeIn) == base->updateGaze(gazeIn), "gaze parity");

  slab->flinchHit({{0.f, 0.f, -1.f}, 0.7f, 0.35f, 0.8f}, {0.f, 0.f, 1.f});
  base->flinchIk().hit({{0.f, 0.f, -1.f}, 0.7f, 0.35f, 0.8f}, {0.f, 0.f, 1.f});
  const Flinch::Input flinchIn{{0.f, 0.f, 1.f}, false, 16};
  require(slab->updateFlinch(flinchIn) == base->updateFlinch(flinchIn), "flinch parity");

  Reach::Input reachIn{};
  reachIn.dt            = 16;
  reachIn.active        = true;
  reachIn.v2            = true;
  reachIn.toward        = {0.f, 0.f, 1.f};
  reachIn.facing        = {0.f, 0.f, 1.f};
  reachIn.approachSpeed = 250.f;
  reachIn.free          = {true, true};
  reachIn.target[0]     = {true, true, {118.f, 120.f, 25.f}, {0.f, 0.f, -1.f}};
  reachIn.target[1]     = {true, true, {152.f, 120.f, 25.f}, {0.f, 0.f, -1.f}};
  require(slab->updateReach(reachIn) == base->updateReach(reachIn), "reach parity");

  const XsomaPose::OverlayInput ovIn{&ovClip.seq, ovClip.clip.get(), 99, 40, 0.85f};
  slab->evaluateOverlays(&ovIn, 1, 1400);
  base->evaluateOverlays(&ovIn, 1, 1400);
  slab->setObjectMatrix(makeOffset(140.f, 4.f, -15.f, 38.f), true);
  base->setObjectMatrix(makeOffset(140.f, 4.f, -15.f, 38.f), true);
  slab->flushSkeleton();
  base->flushSkeleton();
  verifyFullParity(*slab, *base, slab->reachHands(0.3f, 0.1f), "full IK + overlay + flushSkeleton parity");

  // LivePD applyPhysicalDelta & clearPhysicalDelta parity
  std::vector<Tempest::Matrix4x4> shadowAfter(31, Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < 31; ++i)
    shadowAfter[i] = slab->shadowBone(i);
  shadowAfter[4].rotateOY(22.f);
  shadowAfter[16].rotateOX(-15.f);
  require(slab->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size()) &&
          base->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size()),
          "applyPhysicalDelta must succeed on both");
  verifyFullParity(*slab, *base, hands, "applyPhysicalDelta parity");

  slab->clearPhysicalDelta();
  base->clearPhysicalDelta();
  verifyFullParity(*slab, *base, hands, "clearPhysicalDelta parity");

  // Immediate beginReturnToLayer2B(immediate=true, keepOverlays=false) parity, then re-enter for smooth return
  slab->beginReturnToLayer2B(1420, true, 180, false);
  base->beginReturnToLayer2B(1420, true, 180, false);
  verifyFullParity(*slab, *base, hands, "beginReturnToLayer2B(immediate=true) parity");

  slab->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 100, true, 1430, worldPos1, 56);
  base->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 100, true, 1430, worldPos1, 56);
  slab->evaluateOverlays(&ovIn, 1, 1435);
  base->evaluateOverlays(&ovIn, 1, 1435);
  slab->clearOverlays(false, 1438);
  base->clearOverlays(false, 1438);
  verifyFullParity(*slab, *base, hands, "clearOverlays(false) parity");

  // Smooth return & blendReturnPalette through completion
  slab->beginReturnToLayer2B(1440, false, 180, false);
  base->beginReturnToLayer2B(1440, false, 180, false);
  verifyFullParity(*slab, *base, hands, "beginReturnToLayer2B parity");
  for(int f = 1; f <= 13; ++f) {
    const uint64_t t = uint64_t(1440 + f * 16);
    for(size_t i = 0; i < 110; ++i)
      palS[i] = palB[i] = worldPos1 * ctx110.rigSkel().tr[i];
    const bool rS = slab->blendReturnPalette(worldPos1, palS.data(), palS.size(), t);
    const bool rB = base->blendReturnPalette(worldPos1, palB.data(), palB.size(), t);
    require(rS == rB, "blendReturnPalette bool parity");
    for(size_t i = 0; i < 110; ++i)
      require(matricesExact(palS[i], palB[i]), "blendReturnPalette matrix parity");
    }
  verifyFullParity(*slab, *base, hands, "post-return parity");

  // Copy/move/rebind parity (hybrid importWorldPalette + smaller rig + bind(rig, nullptr))
  slab->importWorldPalette(worldPos1, palS.data(), palS.size(), 1700);
  base->importWorldPalette(worldPos1, palB.data(), palB.size(), 1700);
  verifyFullParity(*slab, *base, hands, "importWorldPalette parity");

  XsomaPose slabCopy(*slab);
  BaselineInlineXsomaPose baseCopy(*base);
  verifyFullParity(slabCopy, baseCopy, hands, "copy ctor parity");

  XsomaPose slabMoved(std::move(slabCopy));
  BaselineInlineXsomaPose baseMoved(std::move(baseCopy));
  verifyFullParity(slabMoved, baseMoved, hands, "move ctor parity");

  slab->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
  base->bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
  verifyFullParity(*slab, *base, RenderRig::Hands{}, "rebind small 23/12 parity");

  slab->bind(ctx110.renderRig.get(), nullptr);
  base->bind(ctx110.renderRig.get(), nullptr);
  verifyFullParity(*slab, *base, hands, "rebind null shadow parity");

  // importWorldPalette() -> evaluateMotionMatch(switched true/false) & evaluateClipSamples(switched true/false)
  for(bool sw : {false, true}) {
    auto sMm = std::make_unique<XsomaPose>();
    auto bMm = std::make_unique<BaselineInlineXsomaPose>();
    sMm->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    bMm->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    sMm->importWorldPalette(worldPos0, palS.data(), palS.size(), 2000);
    bMm->importWorldPalette(worldPos0, palB.data(), palB.size(), 2000);
    auto st = matcher.step(1.f / 60.f, mmQuery, sw);
    st.switched = sw;
    sMm->evaluateMotionMatch(matcher, st, 2016, worldPos0);
    bMm->evaluateMotionMatch(matcher, st, 2016, worldPos0);
    verifyFullParity(*sMm, *bMm, hands, "importWorldPalette->evaluateMotionMatch parity");

    auto sCs = std::make_unique<XsomaPose>();
    auto bCs = std::make_unique<BaselineInlineXsomaPose>();
    sCs->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    bCs->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    sCs->importWorldPalette(worldPos0, palS.data(), palS.size(), 2000);
    bCs->importWorldPalette(worldPos0, palB.data(), palB.size(), 2000);
    sCs->evaluateClipSamples(customSamples.data(), customSamples.size(), sw, 2016, worldPos0,
                             MotionMatchBank::FootContacts{false, true, true, false});
    bCs->evaluateClipSamples(customSamples.data(), customSamples.size(), sw, 2016, worldPos0,
                             MotionMatchBank::FootContacts{false, true, true, false});
    verifyFullParity(*sCs, *bCs, hands, "importWorldPalette->evaluateClipSamples parity");
    }

  // Mid-return copy/move blendReturnPalette parity & mid-return interruption with evaluateXsomaClip
  {
    auto sRet = std::make_unique<XsomaPose>();
    auto bRet = std::make_unique<BaselineInlineXsomaPose>();
    sRet->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    bRet->bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    sRet->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 0, true, 3000, worldPos0, 1);
    bRet->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 0, true, 3000, worldPos0, 1);
    sRet->beginReturnToLayer2B(3016, false, 180, false);
    bRet->beginReturnToLayer2B(3016, false, 180, false);

    std::vector<Tempest::Matrix4x4> pS = palS, pB = palB;
    require(sRet->blendReturnPalette(worldPos0, pS.data(), pS.size(), 3032) ==
            bRet->blendReturnPalette(worldPos0, pB.data(), pB.size(), 3032),
            "mid-return step 1 bool parity");

    XsomaPose sRetCopy(*sRet);
    std::vector<Tempest::Matrix4x4> pSCopy(110), pSOrig(110);
    for(size_t i = 0; i < 110; ++i)
      pSCopy[i] = pSOrig[i] = pB[i] = worldPos0 * ctx110.rigSkel().tr[i];
    const bool okB3048 = bRet->blendReturnPalette(worldPos0, pB.data(), pB.size(), 3048);
    require(sRetCopy.blendReturnPalette(worldPos0, pSCopy.data(), pSCopy.size(), 3048) == okB3048,
            "mid-return copy blendReturnPalette bool parity");
    for(size_t i = 0; i < 110; ++i)
      require(matricesExact(pSCopy[i], pB[i]), "mid-return copy blendReturnPalette matrix parity");
    require(sRet->blendReturnPalette(worldPos0, pSOrig.data(), pSOrig.size(), 3048) == okB3048,
            "mid-return step 2 bool parity");
    for(size_t i = 0; i < 110; ++i)
      require(matricesExact(pSOrig[i], pB[i]), "mid-return step 2 matrix parity");

    XsomaPose sRetMoved(std::move(*sRet));
    for(size_t i = 0; i < 110; ++i)
      pS[i] = pB[i] = worldPos0 * ctx110.rigSkel().tr[i];
    require(sRetMoved.blendReturnPalette(worldPos0, pS.data(), pS.size(), 3064) ==
            bRet->blendReturnPalette(worldPos0, pB.data(), pB.size(), 3064),
            "mid-return move blendReturnPalette bool parity");
    for(size_t i = 0; i < 110; ++i)
      require(matricesExact(pS[i], pB[i]), "mid-return move blendReturnPalette matrix parity");

    // Interrupt mid-return with evaluateXsomaClip
    sRetMoved.evaluateXsomaClip(locoMove.seq, *locoMove.clip, 40, true, 3080, worldPos0, 2);
    bRet->evaluateXsomaClip(locoMove.seq, *locoMove.clip, 40, true, 3080, worldPos0, 2);
    verifyFullParity(sRetMoved, *bRet, hands, "mid-return interrupt with evaluateXsomaClip parity");
  }
  }

// ============================================================================
// 7. Paired Before/After Benchmarks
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
  constexpr size_t Rounds      = 21;
  constexpr size_t CreateBatch = 8;
  constexpr size_t WarmBatch   = 16;
  constexpr size_t ColdBatch   = 16;

  const RigContext ctx(false);
  primeSkeletonCaches(ctx);

  const ClipBundle loco = makeXsomaClip(
      ctx.rigSkel(), "BENCH_LOCO", 1,
      {"Root", "Hips", "Spine1", "Chest", "LeftLeg", "LeftShin", "LeftFoot", "RightLeg", "RightShin", "RightFoot"},
      "Spine1", 120, 120, 9, 25.f, true, 0.25f, true);
  const Tempest::Matrix4x4 worldPos = makeOffset(100.f, 0.f, -50.f);

  std::vector<Tempest::Matrix4x4> pal(110, Tempest::Matrix4x4::mkIdentity());
  for(size_t i = 0; i < 110; ++i)
    pal[i] = worldPos * ctx.rigSkel().tr[i];

  std::vector<Tempest::Matrix4x4> shadowAfter(31, Tempest::Matrix4x4::mkIdentity());
  {
    XsomaPose probe;
    probe.bind(ctx.renderRig.get(), &ctx.srcSkel);
    for(size_t i = 0; i < 31; ++i)
      shadowAfter[i] = probe.shadowBone(i);
    shadowAfter[4].rotateOY(18.f);
  }

  uint64_t cIdleBA = 0, cIdleBB = 0, cIdleAA = 0, cIdleAB = 0;
  uint64_t cLocoBA = 0, cLocoBB = 0, cLocoAA = 0, cLocoAB = 0;
  uint64_t wRebBA  = 0, wRebBB  = 0, wRebAA  = 0, wRebAB  = 0;
  uint64_t cRetBA  = 0, cRetBB  = 0, cRetAA  = 0, cRetAB  = 0;
  uint64_t wRetBA  = 0, wRetBB  = 0, wRetAA  = 0, wRetAB  = 0;
  uint64_t cPdBA   = 0, cPdBB   = 0, cPdAA   = 0, cPdAB   = 0;
  uint64_t wPdBA   = 0, wPdBB   = 0, wPdAA   = 0, wPdAB   = 0;

  // 1) create_bind_idle allocs
  {
    ScopedAllocCounter c(cIdleBA, cIdleBB);
    auto xp = std::make_unique<BaselineInlineXsomaPose>();
    xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
    doNotOptimize(xp->bone(0));
  }
  {
    ScopedAllocCounter c(cIdleAA, cIdleAB);
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
    doNotOptimize(xp->bone(0));
  }

  // 2) create_bind_locomotion_16 allocs
  {
    ScopedAllocCounter c(cLocoBA, cLocoBB);
    auto xp = std::make_unique<BaselineInlineXsomaPose>();
    xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
    for(int f = 0; f < 16; ++f)
      xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
    doNotOptimize(xp->bone(0));
  }
  {
    ScopedAllocCounter c(cLocoAA, cLocoAB);
    auto xp = std::make_unique<XsomaPose>();
    xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
    for(int f = 0; f < 16; ++f)
      xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
    doNotOptimize(xp->bone(0));
  }

  // 3) warm_rebind_and_loco_tick allocs
  auto bWarm = std::make_unique<BaselineInlineXsomaPose>();
  auto aWarm = std::make_unique<XsomaPose>();
  bWarm->bind(ctx.renderRig.get(), &ctx.srcSkel);
  bWarm->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
  aWarm->bind(ctx.renderRig.get(), &ctx.srcSkel);
  aWarm->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
  {
    ScopedAllocCounter c(wRebBA, wRebBB);
    bWarm->bind(ctx.renderRig.get(), &ctx.srcSkel);
    bWarm->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 1016);
    bWarm->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1032, worldPos, 1);
    bWarm->flushSkeleton();
    doNotOptimize(bWarm->bone(0));
  }
  {
    ScopedAllocCounter c(wRebAA, wRebAB);
    aWarm->bind(ctx.renderRig.get(), &ctx.srcSkel);
    aWarm->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 1016);
    aWarm->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1032, worldPos, 1);
    aWarm->flushSkeleton();
    doNotOptimize(aWarm->bone(0));
  }

  // 4) cold_first_return allocs
  {
    auto bRet = std::make_unique<BaselineInlineXsomaPose>();
    auto aRet = std::make_unique<XsomaPose>();
    bRet->bind(ctx.renderRig.get(), &ctx.srcSkel);
    bRet->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
    aRet->bind(ctx.renderRig.get(), &ctx.srcSkel);
    aRet->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
    std::vector<Tempest::Matrix4x4> pB = pal, pA = pal;
    {
      ScopedAllocCounter c(cRetBA, cRetBB);
      bRet->beginReturnToLayer2B(1016, false, 180, false);
      (void)bRet->blendReturnPalette(worldPos, pB.data(), pB.size(), 1032);
    }
    {
      ScopedAllocCounter c(cRetAA, cRetAB);
      aRet->beginReturnToLayer2B(1016, false, 180, false);
      (void)aRet->blendReturnPalette(worldPos, pA.data(), pA.size(), 1032);
    }
  }

  // 5) warm_repeat_return allocs
  auto bWRet = std::make_unique<BaselineInlineXsomaPose>();
  auto aWRet = std::make_unique<XsomaPose>();
  bWRet->bind(ctx.renderRig.get(), &ctx.srcSkel);
  bWRet->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
  bWRet->evaluateXsomaClip(loco.seq, *loco.clip, 16, false, 1016, worldPos, 1);
  bWRet->beginReturnToLayer2B(1032, false, 180, false);
  {
    std::vector<Tempest::Matrix4x4> pWarm = pal;
    (void)bWRet->blendReturnPalette(worldPos, pWarm.data(), pWarm.size(), 1048);
  }
  bWRet->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1064, worldPos, 2);

  aWRet->bind(ctx.renderRig.get(), &ctx.srcSkel);
  aWRet->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
  aWRet->evaluateXsomaClip(loco.seq, *loco.clip, 16, false, 1016, worldPos, 1);
  aWRet->beginReturnToLayer2B(1032, false, 180, false);
  {
    std::vector<Tempest::Matrix4x4> pWarm = pal;
    (void)aWRet->blendReturnPalette(worldPos, pWarm.data(), pWarm.size(), 1048);
  }
  aWRet->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1064, worldPos, 2);
  {
    std::vector<Tempest::Matrix4x4> pB = pal, pA = pal;
    {
      ScopedAllocCounter c(wRetBA, wRetBB);
      bWRet->beginReturnToLayer2B(1080, false, 180, false);
      (void)bWRet->blendReturnPalette(worldPos, pB.data(), pB.size(), 1096);
    }
    {
      ScopedAllocCounter c(wRetAA, wRetAB);
      aWRet->beginReturnToLayer2B(1080, false, 180, false);
      (void)aWRet->blendReturnPalette(worldPos, pA.data(), pA.size(), 1096);
    }
  }

  // 6) cold_first_physical_delta allocs
  {
    auto bPd = std::make_unique<BaselineInlineXsomaPose>();
    auto aPd = std::make_unique<XsomaPose>();
    bPd->bind(ctx.renderRig.get(), &ctx.srcSkel);
    bPd->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
    aPd->bind(ctx.renderRig.get(), &ctx.srcSkel);
    aPd->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
    {
      ScopedAllocCounter c(cPdBA, cPdBB);
      (void)bPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
    }
    {
      ScopedAllocCounter c(cPdAA, cPdAB);
      (void)aPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
    }
  }

  // 7) warm_repeat_physical_delta allocs
  auto bWPd = std::make_unique<BaselineInlineXsomaPose>();
  auto aWPd = std::make_unique<XsomaPose>();
  bWPd->bind(ctx.renderRig.get(), &ctx.srcSkel);
  bWPd->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
  (void)bWPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
  bWPd->clearPhysicalDelta();
  aWPd->bind(ctx.renderRig.get(), &ctx.srcSkel);
  aWPd->evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
  (void)aWPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
  aWPd->clearPhysicalDelta();
  {
    ScopedAllocCounter c(wPdBA, wPdBB);
    (void)bWPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
    bWPd->clearPhysicalDelta();
  }
  {
    ScopedAllocCounter c(wPdAA, wPdAB);
    (void)aWPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
    aWPd->clearPhysicalDelta();
  }

  if(kCanCountAllocs) {
    require(wRebAA == 0 && wRebAB == 0, "warm_rebind_and_loco_tick must do 0 allocs");
    require(wRetAA == 0 && wRetAB == 0, "warm_repeat_return must do 0 allocs");
    require(wPdAA == 0 && wPdAB == 0, "warm_repeat_physical_delta must do 0 allocs");
    }

  // --- Interleaved timing loops ---
  std::vector<BaselineInlineXsomaPose> poolRetB(ColdBatch), poolPdB(ColdBatch);
  std::vector<XsomaPose>               poolRetA(ColdBatch), poolPdA(ColdBatch);
  auto resetColdPools = [&]() {
    poolRetB.clear(); poolRetB.resize(ColdBatch);
    poolRetA.clear(); poolRetA.resize(ColdBatch);
    poolPdB.clear();  poolPdB.resize(ColdBatch);
    poolPdA.clear();  poolPdA.resize(ColdBatch);
    for(size_t i = 0; i < ColdBatch; ++i) {
      poolRetB[i].bind(ctx.renderRig.get(), &ctx.srcSkel);
      poolRetB[i].evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
      poolRetA[i].bind(ctx.renderRig.get(), &ctx.srcSkel);
      poolRetA[i].evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);

      poolPdB[i].bind(ctx.renderRig.get(), &ctx.srcSkel);
      poolPdB[i].evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
      poolPdA[i].bind(ctx.renderRig.get(), &ctx.srcSkel);
      poolPdA[i].evaluateXsomaClip(loco.seq, *loco.clip, 0, true, 1000, worldPos, 1);
      }
    };

  auto runCreateIdleB = [&]() {
    return measureBatchNs(CreateBatch, [&](size_t) {
      auto xp = std::make_unique<BaselineInlineXsomaPose>();
      xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
      doNotOptimize(xp->bone(0));
      });
    };
  auto runCreateIdleA = [&]() {
    return measureBatchNs(CreateBatch, [&](size_t) {
      auto xp = std::make_unique<XsomaPose>();
      xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
      doNotOptimize(xp->bone(0));
      });
    };

  auto runCreateLocoB = [&]() {
    return measureBatchNs(CreateBatch, [&](size_t) {
      auto xp = std::make_unique<BaselineInlineXsomaPose>();
      xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
      for(int f = 0; f < 16; ++f)
        xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
      doNotOptimize(xp->bone(0));
      });
    };
  auto runCreateLocoA = [&]() {
    return measureBatchNs(CreateBatch, [&](size_t) {
      auto xp = std::make_unique<XsomaPose>();
      xp->bind(ctx.renderRig.get(), &ctx.srcSkel);
      for(int f = 0; f < 16; ++f)
        xp->evaluateXsomaClip(loco.seq, *loco.clip, uint64_t(f * 16), f == 0, uint64_t(1000 + f * 16), worldPos, 1);
      doNotOptimize(xp->bone(0));
      });
    };

  auto runWarmRebindB = [&]() {
    return measureBatchNs(WarmBatch, [&](size_t) {
      bWarm->bind(ctx.renderRig.get(), &ctx.srcSkel);
      bWarm->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 1016);
      bWarm->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1032, worldPos, 1);
      bWarm->flushSkeleton();
      doNotOptimize(bWarm->bone(0));
      });
    };
  auto runWarmRebindA = [&]() {
    return measureBatchNs(WarmBatch, [&](size_t) {
      aWarm->bind(ctx.renderRig.get(), &ctx.srcSkel);
      aWarm->beginFromWorldPalette(worldPos, pal.data(), pal.size(), 1016);
      aWarm->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1032, worldPos, 1);
      aWarm->flushSkeleton();
      doNotOptimize(aWarm->bone(0));
      });
    };

  std::vector<Tempest::Matrix4x4> tmpPal = pal;
  auto runColdRetB = [&]() {
    return measureBatchNs(ColdBatch, [&](size_t i) {
      std::copy_n(pal.data(), 110, tmpPal.data());
      poolRetB[i].beginReturnToLayer2B(1016, false, 180, false);
      (void)poolRetB[i].blendReturnPalette(worldPos, tmpPal.data(), tmpPal.size(), 1032);
      doNotOptimize(tmpPal[0]);
      });
    };
  auto runColdRetA = [&]() {
    return measureBatchNs(ColdBatch, [&](size_t i) {
      std::copy_n(pal.data(), 110, tmpPal.data());
      poolRetA[i].beginReturnToLayer2B(1016, false, 180, false);
      (void)poolRetA[i].blendReturnPalette(worldPos, tmpPal.data(), tmpPal.size(), 1032);
      doNotOptimize(tmpPal[0]);
      });
    };

  auto runWarmRetB = [&]() {
    return measureBatchNs(WarmBatch, [&](size_t) {
      std::copy_n(pal.data(), 110, tmpPal.data());
      bWRet->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1050, worldPos, 2);
      bWRet->beginReturnToLayer2B(1066, false, 180, false);
      (void)bWRet->blendReturnPalette(worldPos, tmpPal.data(), tmpPal.size(), 1082);
      doNotOptimize(tmpPal[0]);
      });
    };
  auto runWarmRetA = [&]() {
    return measureBatchNs(WarmBatch, [&](size_t) {
      std::copy_n(pal.data(), 110, tmpPal.data());
      aWRet->evaluateXsomaClip(loco.seq, *loco.clip, 16, true, 1050, worldPos, 2);
      aWRet->beginReturnToLayer2B(1066, false, 180, false);
      (void)aWRet->blendReturnPalette(worldPos, tmpPal.data(), tmpPal.size(), 1082);
      doNotOptimize(tmpPal[0]);
      });
    };

  auto runColdPdB = [&]() {
    return measureBatchNs(ColdBatch, [&](size_t i) {
      (void)poolPdB[i].applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
      doNotOptimize(poolPdB[i].hasPhysicalDelta());
      });
    };
  auto runColdPdA = [&]() {
    return measureBatchNs(ColdBatch, [&](size_t i) {
      (void)poolPdA[i].applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
      doNotOptimize(poolPdA[i].hasPhysicalDelta());
      });
    };

  auto runWarmPdB = [&]() {
    return measureBatchNs(WarmBatch, [&](size_t) {
      (void)bWPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
      bWPd->clearPhysicalDelta();
      doNotOptimize(bWPd->hasPhysicalDelta());
      });
    };
  auto runWarmPdA = [&]() {
    return measureBatchNs(WarmBatch, [&](size_t) {
      (void)aWPd->applyPhysicalDelta(shadowAfter.data(), shadowAfter.size());
      aWPd->clearPhysicalDelta();
      doNotOptimize(aWPd->hasPhysicalDelta());
      });
    };

  std::vector<double> cIdleB(Rounds), cIdleA(Rounds);
  std::vector<double> cLocoB(Rounds), cLocoA(Rounds);
  std::vector<double> wRebB(Rounds),  wRebA(Rounds);
  std::vector<double> cRetB(Rounds),  cRetA(Rounds);
  std::vector<double> wRetB(Rounds),  wRetA(Rounds);
  std::vector<double> cPdB(Rounds),   cPdA(Rounds);
  std::vector<double> wPdB(Rounds),   wPdA(Rounds);

  resetColdPools();
  doNotOptimize(runCreateIdleB());
  doNotOptimize(runCreateIdleA());
  doNotOptimize(runCreateLocoB());
  doNotOptimize(runCreateLocoA());
  doNotOptimize(runWarmRebindB());
  doNotOptimize(runWarmRebindA());
  doNotOptimize(runColdRetB());
  doNotOptimize(runColdRetA());
  doNotOptimize(runWarmRetB());
  doNotOptimize(runWarmRetA());
  doNotOptimize(runColdPdB());
  doNotOptimize(runColdPdA());
  doNotOptimize(runWarmPdB());
  doNotOptimize(runWarmPdA());

  for(size_t r = 0; r < Rounds; ++r) {
    resetColdPools();
    if((r % 2) == 0) {
      cIdleA[r] = runCreateIdleA(); cIdleB[r] = runCreateIdleB();
      cLocoA[r] = runCreateLocoA(); cLocoB[r] = runCreateLocoB();
      wRebA[r]  = runWarmRebindA(); wRebB[r]  = runWarmRebindB();
      cRetA[r]  = runColdRetA();    cRetB[r]  = runColdRetB();
      wRetA[r]  = runWarmRetA();    wRetB[r]  = runWarmRetB();
      cPdA[r]   = runColdPdA();     cPdB[r]   = runColdPdB();
      wPdA[r]   = runWarmPdA();     wPdB[r]   = runWarmPdB();
      } else {
      cIdleB[r] = runCreateIdleB(); cIdleA[r] = runCreateIdleA();
      cLocoB[r] = runCreateLocoB(); cLocoA[r] = runCreateLocoA();
      wRebB[r]  = runWarmRebindB(); wRebA[r]  = runWarmRebindA();
      cRetB[r]  = runColdRetB();    cRetA[r]  = runColdRetA();
      wRetB[r]  = runWarmRetB();    wRetA[r]  = runWarmRetA();
      cPdB[r]   = runColdPdB();     cPdA[r]   = runColdPdA();
      wPdB[r]   = runWarmPdB();     wPdA[r]   = runWarmPdA();
      }
    }

  const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                            uint64_t bA, uint64_t bB, uint64_t aA, uint64_t aB) {
    const Stats sb = computeStats(b);
    const Stats sa = computeStats(a);
    std::printf("  %-30s before median(p50)=%9.1f ns (p95=%9.1f ns, %llu/%llu B) | "
                "after median(p50)=%9.1f ns (p95=%9.1f ns, %llu/%llu B)\n",
                op, sb.p50Ns, sb.p95Ns,
                static_cast<unsigned long long>(bA), static_cast<unsigned long long>(bB),
                sa.p50Ns, sa.p95Ns,
                static_cast<unsigned long long>(aA), static_cast<unsigned long long>(aB));
    };

  std::printf("[bench xsoma_pose_slab 110-node X-SOMA] (%zu interleaved rounds):\n", Rounds);
  printRow("create_bind_idle",           cIdleB, cIdleA, cIdleBA, cIdleBB, cIdleAA, cIdleAB);
  printRow("create_bind_locomotion_16",  cLocoB, cLocoA, cLocoBA, cLocoBB, cLocoAA, cLocoAB);
  printRow("warm_rebind_and_loco_tick",  wRebB,  wRebA,  wRebBA,  wRebBB,  wRebAA,  wRebAB);
  printRow("cold_first_return",          cRetB,  cRetA,  cRetBA,  cRetBB,  cRetAA,  cRetAB);
  printRow("warm_repeat_return",         wRetB,  wRetA,  wRetBA,  wRetBB,  wRetAA,  wRetAB);
  printRow("cold_first_physical_delta",  cPdB,   cPdA,   cPdBA,   cPdBB,   cPdAA,   cPdAB);
  printRow("warm_repeat_physical_delta", wPdB,   wPdA,   wPdBA,   wPdBB,   wPdAA,   wPdAB);
  std::printf("Scope note: metrics apply strictly to XsomaPose BoneSlab/lazy ReturnState/physicalTr/AnimBlend, "
              "XsomaPose footprint, and isolated synthetic 110-node X-SOMA microbenchmarks; "
              "do not extrapolate to full-game FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  testLayoutAndFootprint();
  testUnboundZeroAllocSafety();
  testColdBindFootprintAndLaziness();
  testFirstUseAndWarmZeroAllocInvariants();
  testCopyMoveIsolationAndMovedFrom();
  testParityVsBaseline();
  testPairedBeforeAfterBenchmark();
  std::printf("XsomaPose BoneSlab & lazy state contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
