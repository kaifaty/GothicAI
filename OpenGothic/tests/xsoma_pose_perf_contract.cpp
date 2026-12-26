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
#include <utility>
#include <vector>

#if defined(_WIN32)
#  include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<XsomaPose> && std::is_copy_assignable_v<XsomaPose>,
              "XsomaPose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<XsomaPose> && std::is_nothrow_move_assignable_v<XsomaPose>,
              "XsomaPose must preserve nothrow move semantics");
static_assert(sizeof(XsomaPose) <= 1024,
              "sizeof(XsomaPose) must stay <= 1024 B");

struct XsomaPosePerfContract final {
  static bool preIkBuilt(const XsomaPose& p) noexcept { return p.preIkBuilt; }
  static bool hasPrevPostIkFrame(const XsomaPose& p) noexcept { return p.hasPrevPostIkFrame; }
  static const Animation::XsomaClipData* cachedRootClip(const XsomaPose& p) noexcept {
    return p.rootCancelCache.clip;
    }
  static bool isSteadySingleLayer(const XsomaPose& p, const Animation::Sequence& seq,
                                  uint64_t origin, uint64_t now) {
    return p.blend && p.blend.prepared && p.blend->isSteadySingleLayer(&seq, origin, now);
    }
  static const void* sharedDataPtr(const XsomaPose& p) noexcept {
    return p.sharedDataPtr();
    }
  static size_t sharedSkeletonDataBytes() noexcept {
    return XsomaPose::sharedSkeletonDataBytes();
    }
  static size_t groundIkStateBytes() noexcept {
    return XsomaPose::groundIkStateBytes();
    }
  static size_t reactionIkStateBytes() noexcept {
    return XsomaPose::reactionIkStateBytes();
    }
  static std::shared_ptr<const void> retainSharedSkeletonData(const Skeleton* sk) {
    return XsomaPose::retainSharedSkeletonData(sk);
    }
  static XsomaPose::SharedSkeletonProbe probeSharedSkeletonData(const Skeleton* sk) {
    return XsomaPose::probeSharedSkeletonData(sk);
    }
  static void evalFk(const Skeleton& sk, size_t numBones,
                     const Tempest::Matrix4x4& worldPos,
                     const asset::AnimationSample* samples,
                     Tempest::Matrix4x4* outTr) {
    XsomaPose::evalFk(sk, numBones, worldPos, samples, outTr);
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_XSOMA_PERF_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_XSOMA_PERF_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_XSOMA_PERF_HAS_ASAN 1
#endif
#if !defined(GOTHIC_XSOMA_PERF_HAS_ASAN)
#  define GOTHIC_XSOMA_PERF_HAS_ASAN 0
#endif

namespace {

constexpr bool  kCanCountAllocs = (GOTHIC_XSOMA_PERF_HAS_ASAN == 0);
constexpr float kPi             = 3.14159265358979323846f;

#if !GOTHIC_XSOMA_PERF_HAS_ASAN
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

void trackedFree(void* ptr) noexcept { std::free(ptr); }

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

#if !GOTHIC_XSOMA_PERF_HAS_ASAN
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

bool floatExact(float a, float b) {
  uint32_t ua = 0, ub = 0;
  std::memcpy(&ua, &a, sizeof(ua));
  std::memcpy(&ub, &b, sizeof(ub));
  return ua == ub;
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

bool matricesNear(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b, float eps = 1e-4f) {
  const float* ad = a.data();
  const float* bd = b.data();
  for(int k = 0; k < 16; ++k) {
    if(!std::isfinite(ad[k]) || !std::isfinite(bd[k]) || std::fabs(ad[k] - bd[k]) > eps)
      return false;
    }
  return true;
  }

Tempest::Matrix4x4 makeOffset(float x, float y, float z, float yawDeg = 0.f) {
  Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  if(yawDeg != 0.f)
    m.rotateOY(yawDeg);
  return m;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4 out{};
  std::memcpy(reinterpret_cast<void*>(&out), m.data(), sizeof(out));
  return out;
  }

asset::AnimationSample refSampleFromLocalMatrix(const Tempest::Matrix4x4& local) {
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

void baselineDecomposeWorldToLocal(const Skeleton& sk,
                                   const Tempest::Matrix4x4& worldPos,
                                   const Tempest::Matrix4x4* worldTr, size_t count,
                                   asset::AnimationSample* outSamples) {
  const size_t n = std::min(sk.nodes.size(), count);
  for(size_t i = 0; i < n; ++i) {
    const size_t parent = sk.nodes[i].parent;
    Tempest::Matrix4x4 invParent = (parent < n) ? worldTr[parent] : worldPos;
    invParent.inverse();
    const Tempest::Matrix4x4 local = invParent * worldTr[i];
    bool finite = true;
    const float* d = local.data();
    for(int k = 0; k < 16; ++k)
      finite &= std::isfinite(d[k]);
    outSamples[i] = finite ? refSampleFromLocalMatrix(local) : refSampleFromLocalMatrix(sk.nodes[i].tr);
    }
  }

float refQuinticEase(float u) {
  u = std::clamp(u, 0.f, 1.f);
  return u * u * u * (10.f - 15.f * u + 6.f * u * u);
  }

// ============================================================================
// Faithful pre-PR BaselinePreHotpathXsomaPose oracle (origin/main a9a9f67a1)
// ============================================================================
class BaselinePreHotpathXsomaPose final {
  public:
    static constexpr size_t MaxBones       = XsomaPose::MaxBones;
    static constexpr size_t MaxShadowBones = XsomaPose::MaxShadowBones;

    void bind(const RenderRig* renderRig, const Skeleton* sourceSkeleton) {
      rig         = renderRig;
      srcSkel     = sourceSkeleton;
      skel        = (rig != nullptr) ? &rig->skeleton() : nullptr;
      numBones    = (skel != nullptr) ? std::min(skel->nodes.size(), MaxBones) : 0;
      shadowCount = (srcSkel != nullptr) ? std::min(srcSkel->nodes.size(), MaxShadowBones) : 0;

      active             = false;
      returning          = false;
      skeletonDirty      = false;
      preIkBuilt         = false;
      hasContacts        = false;
      hasShownFrame      = false;
      hasPrevShownFrame  = false;
      hasPrevPostIkFrame = false;
      hasWeaponBody      = false;
      activeClipDriven   = false;
      pelvisClampActive  = false;
      blendPrepared      = false;
      rootBoneIdx        = size_t(-1);
      hipsBoneIdx        = size_t(-1);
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

      tr.assign(numBones, Tempest::Matrix4x4::mkIdentity());
      shadowTr.assign(shadowCount, Tempest::Matrix4x4::mkIdentity());
      bindSamples.assign(numBones, {});
      raw.assign(numBones, {});
      base.assign(numBones, {});
      composedLocal.assign(numBones, {});
      prevShown.assign(numBones, {});
      prevPostIk.assign(numBones, {});
      retRaw.assign(numBones, {});
      retShown.assign(numBones, {});

      blend.reset(0);
      blend.setWeaponBody(hasWeaponBody);
      retBlend.reset(0);

      if(skel != nullptr && numBones > 0) {
        for(size_t i = 0; i < numBones; ++i) {
          bindSamples[i]   = refSampleFromLocalMatrix(skel->nodes[i].tr);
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

      if(srcSkel != nullptr && shadowCount > 0)
        syncShadowBasePose();
      }

    bool isBound() const { return rig != nullptr && skel != nullptr && numBones > 0; }
    bool isActive() const { return active && isBound(); }
    bool isReturning() const { return returning && isBound(); }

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
      if(prevPalette != nullptr && count >= numBones)
        baselineDecomposeWorldToLocal(*skel, worldPos, prevPalette, numBones, base.data());
      else if(!hasShownFrame)
        std::copy_n(bindSamples.data(), numBones, base.data());
      std::copy_n(base.data(), numBones, raw.data());
      std::copy_n(base.data(), numBones, composedLocal.data());
      blend.reset(numBones);
      blend.setWeaponBody(hasWeaponBody);
      blendPrepared = true;
      blend.transitionFrom(base.data(), numBones, now);
      if(returning)
        retBlend.reset(0);
      active             = true;
      returning          = false;
      activeClipDriven   = false;
      activeClipOrigin   = 0;
      activeClipSeq      = nullptr;
      hasShownFrame      = true;
      hasPrevShownFrame  = false;
      hasPrevPostIkFrame = false;
      lastTick           = now;
      prevShownTick      = 0;
      prevPostIkTick     = 0;
      skeletonDirty      = true;
      preIkBuilt         = false;
      rebuildSkeleton(pos, floorY);
      syncShadowBasePose();
      }

    void capturePrevFrame(uint64_t now) {
      if(hasShownFrame && lastTick < now) {
        std::copy_n(base.data(), numBones, prevShown.data());
        prevShownTick     = lastTick;
        hasPrevShownFrame = true;
        if(isBound()) {
          baselineDecomposeWorldToLocal(*skel, pos, tr.data(), numBones, prevPostIk.data());
          prevPostIkTick     = lastTick;
          hasPrevPostIkFrame = true;
          }
        }
      }

    void beginReturnToLayer2B(uint64_t tickCount, bool immediate = false, uint64_t blendInMs = 180) {
      if(!active)
        return;
      if(!immediate && isBound() && hasShownFrame && skeletonDirty)
        rebuildSkeleton(pos, floorY);
      active           = false;
      activeClipDriven = false;
      activeClipOrigin = 0;
      activeClipSeq    = nullptr;
      if(immediate || !isBound() || !hasShownFrame) {
        if(returning)
          retBlend.reset(0);
        returning = false;
        return;
        }
      const uint64_t now = std::max<uint64_t>(tickCount, 1);
      retRaw.resize(numBones);
      retShown.resize(numBones);
      baselineDecomposeWorldToLocal(*skel, pos, tr.data(), numBones, retShown.data());
      returnDurationMs = std::clamp<uint64_t>(blendInMs > 0 ? blendInMs : 180, 120, 300);
      retSeq.blendIn   = returnDurationMs;
      retSeq.blendOut  = 0;
      retBlend.reset(numBones);
      retBlend.transitionFrom(retShown.data(), numBones, now,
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

      pos              = worldPos;
      floorY           = worldPos.at(3, 1);
      active           = true;
      if(returning)
        retBlend.reset(0);
      returning        = false;
      activeClipDriven = false;
      activeClipOrigin = 0;
      activeClipSeq    = nullptr;

      if(!hasShownFrame) {
        std::copy_n(bindSamples.data(), numBones, base.data());
        blend.reset(numBones);
        blend.setWeaponBody(hasWeaponBody);
        blendPrepared = true;
        blend.transitionFrom(base.data(), numBones, now);
        } else {
        if(!blendPrepared) {
          blend.reset(numBones);
          blend.setWeaponBody(hasWeaponBody);
          blendPrepared = true;
          }
        if(step.switched || modeSwitched) {
          if(modeSwitched) {
            blend.reset(numBones);
            blend.setWeaponBody(hasWeaponBody);
            }
          blend.transitionFrom(base.data(), numBones, now,
                               hasPrevShownFrame ? prevShown.data() : nullptr,
                               prevShownTick);
          }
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
      std::copy_n(base.data(), numBones, composedLocal.data());
      skeletonDirty = true;
      preIkBuilt    = false;
      rebuildPreIk(pos);
      }

    void evaluateClipSamples(const asset::AnimationSample* samples, size_t count,
                             bool switched, uint64_t tickCount,
                             const Tempest::Matrix4x4& worldPos) {
      if(!isBound() || samples == nullptr || count == 0)
        return;
      const uint64_t now = std::max<uint64_t>(tickCount, 1);
      capturePrevFrame(now);
      const bool modeSwitched = activeClipDriven;

      pos              = worldPos;
      floorY           = worldPos.at(3, 1);
      active           = true;
      if(returning)
        retBlend.reset(0);
      returning        = false;
      activeClipDriven = false;
      activeClipOrigin = 0;
      activeClipSeq    = nullptr;

      if(!hasShownFrame) {
        std::copy_n(bindSamples.data(), numBones, base.data());
        blend.reset(numBones);
        blend.setWeaponBody(hasWeaponBody);
        blendPrepared = true;
        blend.transitionFrom(base.data(), numBones, now);
        } else {
        if(!blendPrepared) {
          blend.reset(numBones);
          blend.setWeaponBody(hasWeaponBody);
          blendPrepared = true;
          }
        if(switched || modeSwitched) {
          if(modeSwitched) {
            blend.reset(numBones);
            blend.setWeaponBody(hasWeaponBody);
            }
          blend.transitionFrom(base.data(), numBones, now,
                               hasPrevShownFrame ? prevShown.data() : nullptr,
                               prevShownTick);
          }
        }

      const size_t copyCount = std::min(count, numBones);
      for(size_t i = 0; i < copyCount; ++i)
        raw[i] = samples[i];
      for(size_t i = copyCount; i < numBones; ++i)
        raw[i] = bindSamples[i];

      blend.apply(raw.data(), base.data(), numBones, now);
      lastTick      = now;
      hasShownFrame = true;
      footContacts  = {};
      hasContacts   = false;
      std::copy_n(base.data(), numBones, composedLocal.data());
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

      pos       = worldPos;
      floorY    = worldPos.at(3, 1);
      active    = true;
      if(returning)
        retBlend.reset(0);
      returning = false;

      if(!hasShownFrame) {
        std::copy_n(bindSamples.data(), numBones, base.data());
        blend.reset(numBones);
        blend.setWeaponBody(hasWeaponBody);
        blendPrepared = true;
        blend.transitionFrom(base.data(), numBones, now);
        } else {
        if(!blendPrepared) {
          blend.reset(numBones);
          blend.setWeaponBody(hasWeaponBody);
          blendPrepared = true;
          }
        if(!activeClipDriven && !blend.hasExternalSeed()) {
          blend.transitionFrom(base.data(), numBones, now,
                               hasPrevShownFrame ? prevShown.data() : nullptr,
                               prevShownTick);
          }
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
        const asset::AnimationSample* pA = &sampleA[i];
        const asset::AnimationSample* pB = &sampleB[i];
        const asset::AnimationSample* pBefore = (before != nullptr) ? (before + i) : nullptr;
        const asset::AnimationSample* pAfter  = (after  != nullptr) ? (after  + i) : nullptr;
        if(idx == cancelBoneIdx) {
          strippedA = stripConsumedRoot(sampleA[i]);
          strippedB = stripConsumedRoot(sampleB[i]);
          pA = &strippedA;
          pB = &strippedB;
          if(before != nullptr) {
            strippedBefore = stripConsumedRoot(before[i]);
            pBefore = &strippedBefore;
            }
          if(after != nullptr) {
            strippedAfter = stripConsumedRoot(after[i]);
            pAfter = &strippedAfter;
            }
          }
        if(smooth)
          raw[idx] = AnimSample::mixWeighted(pBefore, *pA, *pB, pAfter, w);
        else
          raw[idx] = mix(*pA, *pB, k.t);
        blend.drive(idx, seq, effectiveOrigin, *pA, *pB, fpsRate,
                    pBefore, pAfter, k.t, smooth, clip.blendInMs, clip.blendOutMs);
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
          const float hw    = refQuinticEase(haltWeight);
          for(size_t i = 0; i < hIdSz; ++i) {
            const size_t idx = hc.xsomaNodeIndex[i];
            if(idx >= numBones)
              continue;
            base[idx] = mix(base[idx], mix(ha[i], hb[i], hk.t), hw);
            }
          }
        }

      lastTick      = now;
      hasShownFrame = true;
      footContacts  = {};
      hasContacts   = false;
      std::copy_n(base.data(), numBones, composedLocal.data());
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
      pos              = worldPos;
      floorY           = worldPos.at(3, 1);
      activeClipDriven = false;
      activeClipOrigin = 0;
      activeClipSeq    = nullptr;
      baselineDecomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, base.data());
      std::copy_n(base.data(), numBones, raw.data());
      if(tickCount > 0)
        lastTick = now;
      hasShownFrame = true;
      std::copy_n(base.data(), numBones, composedLocal.data());
      evalFk(*skel, numBones, pos, composedLocal.data(), tr.data());
      skeletonDirty = false;
      preIkBuilt    = true;
      }

    void setPelvisFloorClamp(float minY, float nomY, float durSec, uint64_t startTick) {
      if(!std::isfinite(minY) || !std::isfinite(nomY) || !(durSec > 0.f)) {
        pelvisClampActive = false;
        return;
        }
      pelvisClampMinY   = minY;
      pelvisClampNomY   = std::max(minY, nomY);
      pelvisClampDurMs  = durSec * 1000.f;
      pelvisClampStart  = std::max<uint64_t>(startTick, 1);
      pelvisClampActive = true;
      skeletonDirty     = true;
      preIkBuilt        = false;
      }

    void clearPelvisFloorClamp() { pelvisClampActive = false; }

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

    bool syncShadowBasePose() {
      if(!isBound() || srcSkel == nullptr || shadowCount == 0)
        return false;
      return rig->syncSourceFromRig(pos, tr.data(), numBones, *srcSkel, shadowTr.data(), shadowCount);
      }

    bool fillRenderPalette(Tempest::Matrix4x4* rigPalette, size_t count, const RenderRig::Hands& hands) const {
      if(!isBound() || rigPalette == nullptr || count < numBones)
        return false;
      std::copy_n(tr.data(), numBones, rigPalette);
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
        retBlend.reset(0);
        return false;
        }
      baselineDecomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, retRaw.data());
      for(size_t b = 0; b < numBones; ++b)
        retBlend.drive(b, retSeq, returnStartTick, retRaw[b], retRaw[b], 60.f);
      const bool stillBlending = retBlend.apply(retRaw.data(), retShown.data(), numBones, now);
      evalFk(*skel, numBones, worldPos, retShown.data(), rigPalette);
      rig->applyTwistsOnly(rigPalette, count);
      if(!stillBlending) {
        returning = false;
        retBlend.reset(0);
        }
      return true;
      }

    Flinch& flinchIk() { return flinch; }
    const Tempest::Matrix4x4& bone(size_t i) const { return tr[i]; }
    const Tempest::Matrix4x4& shadowBone(size_t i) const { return shadowTr[i]; }
    const asset::AnimationSample* baseSamples() const { return base.data(); }
    const asset::AnimationSample* composedSamples() const { return composedLocal.data(); }

  private:
    static void evalFk(const Skeleton& sk, size_t n,
                       const Tempest::Matrix4x4& worldPos,
                       const asset::AnimationSample* samples,
                       Tempest::Matrix4x4* outTr) {
      if(sk.ordered) {
        for(size_t i = 0; i < n; ++i) {
          const size_t parent = sk.nodes[i].parent;
          const Tempest::Matrix4x4& pMat = (parent < n) ? outTr[parent] : worldPos;
          outTr[i] = pMat * mkMatrix(samples[i]);
          }
        return;
        }
      bool done[MaxBones] = {};
      auto solveBone = [&](auto&& self, size_t i) -> void {
        if(done[i])
          return;
        const size_t parent = sk.nodes[i].parent;
        if(parent < n)
          self(self, parent);
        const Tempest::Matrix4x4& pMat = (parent < n) ? outTr[parent] : worldPos;
        outTr[i] = pMat * mkMatrix(samples[i]);
        done[i]  = true;
        };
      for(size_t i = 0; i < n; ++i)
        solveBone(solveBone, i);
      }

    void rebuildPreIk(const Tempest::Matrix4x4& worldPos) {
      if(!isBound())
        return;
      evalFk(*skel, numBones, worldPos, composedLocal.data(), tr.data());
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

    const RenderRig* rig     = nullptr;
    const Skeleton*  skel    = nullptr;
    const Skeleton*  srcSkel = nullptr;
    size_t           numBones    = 0;
    size_t           shadowCount = 0;

    bool active             = false;
    bool returning          = false;
    bool skeletonDirty      = false;
    bool preIkBuilt         = false;
    bool hasContacts        = false;
    bool hasShownFrame      = false;
    bool hasPrevShownFrame  = false;
    bool hasPrevPostIkFrame = false;
    bool hasWeaponBody      = false;
    bool activeClipDriven   = false;
    bool pelvisClampActive  = false;
    bool blendPrepared      = false;
    size_t rootBoneIdx      = size_t(-1);
    size_t hipsBoneIdx      = size_t(-1);
    float pelvisClampMinY   = 0.f;
    float pelvisClampNomY   = 0.f;
    float pelvisClampDurMs  = 0.f;
    uint64_t pelvisClampStart = 0;

    Tempest::Matrix4x4 pos = Tempest::Matrix4x4::mkIdentity();
    float              floorY = 0.f;
    uint64_t           lastTick = 0;
    uint64_t           prevShownTick = 0;
    uint64_t           prevPostIkTick = 0;
    uint64_t           returnStartTick = 0;
    uint64_t           returnDurationMs = 180;
    uint64_t           activeClipDriveGen = 1;
    uint64_t           activeClipOrigin = 0;
    const Animation::Sequence* activeClipSeq = nullptr;

    AnimBlend blend;
    Animation::Sequence retSeq;
    AnimBlend retBlend;
    std::vector<Tempest::Matrix4x4>     tr;
    std::vector<Tempest::Matrix4x4>     shadowTr;
    std::vector<asset::AnimationSample> bindSamples;
    std::vector<asset::AnimationSample> raw;
    std::vector<asset::AnimationSample> base;
    std::vector<asset::AnimationSample> composedLocal;
    std::vector<asset::AnimationSample> prevShown;
    std::vector<asset::AnimationSample> prevPostIk;
    std::vector<asset::AnimationSample> retRaw;
    std::vector<asset::AnimationSample> retShown;

    FootIk ik;
    Lean   lean;
    Reach  reach;
    Gaze   gaze;
    Flinch flinch;
    MotionMatchBank::FootContacts footContacts{};
  };

// ============================================================================
// Synthetic 110-node X-SOMA + 31-node HUMANS & 23/12 rigs (zero game assets)
// ============================================================================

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

  require(src.nodes.size() == 110, "synthetic X-SOMA hierarchy must have 110 nodes");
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

  require(h.nodes.size() == 31, "synthetic HUMANS.MDH hierarchy must have 31 nodes");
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
  require(src.nodes.size() == 23, "small rig hierarchy must have 23 nodes");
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
  (void)add("BIP01 HEAD", spine1, 0.f, 48.f, 0.f);
  const int16_t lUp = add("BIP01 L UPPERARM", spine1, -18.f, 22.f, 0.f);
  add("BIP01 L HAND", lUp, -48.f, 0.f, 0.f);
  const int16_t rUp = add("BIP01 R UPPERARM", spine1, 18.f, 22.f, 0.f);
  add("BIP01 R HAND", rUp, 48.f, 0.f, 0.f);
  const int16_t lTh = add("BIP01 L THIGH", pelvis, -11.f, -8.f, 0.f);
  add("BIP01 L FOOT", lTh, 0.f, -88.f, 0.f);
  const int16_t rTh = add("BIP01 R THIGH", pelvis, 11.f, -8.f, 0.f);
  add("BIP01 R FOOT", rTh, 0.f, -88.f, 0.f);
  require(h.nodes.size() == 12, "small source hierarchy must have 12 nodes");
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

void primeSkeletonCaches(const RigContext& ctx) {
  XsomaPose tmp;
  tmp.bind(ctx.renderRig.get(), &ctx.srcSkel);
  (void)tmp.isFootIkValid();
  (void)tmp.isLeanValid();
  (void)tmp.isGazeValid();
  (void)tmp.isFlinchValid();
  (void)tmp.isReachValid();
  }

struct ClipBundle final {
  Animation::Sequence                       seq;
  std::shared_ptr<Animation::XsomaClipData> clip;
  };

ClipBundle makeXsomaClipAllBones(const Skeleton& skel,
                                 std::string_view name,
                                 uint32_t numFrames,
                                 float fpsRate,
                                 bool loop,
                                 float baseAngleRad,
                                 bool rootMotion,
                                 bool hipsOnlyMotion,
                                 size_t maxBonesToKey = XsomaPose::MaxBones) {
  ClipBundle b{};
  b.seq.name     = std::string(name);
  b.seq.layer    = 1;
  b.seq.animCls  = loop ? Animation::Loop : Animation::Transition;
  b.seq.blendIn  = 120;
  b.seq.blendOut = 120;

  auto c = std::make_shared<Animation::XsomaClipData>();
  c->key              = "HUM_RIG_SOMA:" + b.seq.name;
  c->skeletonName     = "HUM_RIG_SOMA.MDH";
  c->layerMask        = Animation::XsomaClipData::LayerMask::FullBody;
  c->maskRootBone     = "Spine1";
  c->loop             = loop;
  c->blendInMs        = 120;
  c->blendOutMs       = 120;
  c->timing.numFrames = numFrames;
  c->timing.fpsRate   = fpsRate;
  c->timing.sparse    = (fpsRate < AnimSample::SparseRate && numFrames >= 3);
  c->timing.hasMoveTr = rootMotion || hipsOnlyMotion;
  if(rootMotion || hipsOnlyMotion)
    c->timing.moveTr = {0.f, 0.f, 120.f};

  const size_t keyCount = std::min(skel.nodes.size(), maxBonesToKey);
  c->xsomaNodeIndex.reserve(keyCount);
  for(size_t i = 0; i < keyCount; ++i)
    c->xsomaNodeIndex.push_back(uint32_t(i));

  const size_t idSize  = c->xsomaNodeIndex.size();
  const size_t rootIdx = skel.findNode("Root");
  const size_t hipsIdx = skel.findNode("Hips");
  c->xsomaSamples.resize(size_t(numFrames) * idSize);
  for(uint32_t f = 0; f < numFrames; ++f) {
    const float u = numFrames > 1 ? float(f) / float(numFrames - 1) : 0.f;
    for(size_t ci = 0; ci < idSize; ++ci) {
      const size_t boneIdx     = c->xsomaNodeIndex[ci];
      asset::AnimationSample s = refSampleFromLocalMatrix(skel.nodes[boneIdx].tr);
      const float ang          = baseAngleRad * (0.3f + 0.7f * std::sin(u * 2.f * kPi + float(ci) * 0.25f));
      s.rotation               = asset::Quat(std::cos(ang * 0.5f), std::sin(ang * 0.5f), 0.f, 0.f);
      if(rootMotion && boneIdx == rootIdx) {
        s.position.z += 120.f * u;
        s.position.y += 4.f * std::sin(u * kPi);
        }
      if(hipsOnlyMotion && boneIdx == hipsIdx) {
        s.position.z += 60.f * u;
        s.position.y -= 5.f * std::sin(u * kPi);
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

void writeSyntheticParkourBank(const std::filesystem::path& outPath, size_t framesPerClip = 24) {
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
      const float ang = 0.45f * std::sin(phase * 2.f * kPi);
      quats[(f * J + 55) * 4 + 0] = std::cos(ang * 0.5f);
      quats[(f * J + 55) * 4 + 1] = std::sin(ang * 0.5f);
      quats[(f * J + 60) * 4 + 0] = std::cos(-ang * 0.5f);
      quats[(f * J + 60) * 4 + 1] = std::sin(-ang * 0.5f);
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

  std::ofstream fout(outPath, std::ios::binary | std::ios::trunc);
  require(fout.is_open(), "unable to open synthetic parkourclips temp file");
  fout.write(hdr.data(), std::streamsize(hdr.size()));
  for(const auto& s : specs)
    fout.write(reinterpret_cast<const char*>(s.data->data()), std::streamsize(s.data->size() * sizeof(float)));
  fout.flush();
  require(bool(fout), "failed writing synthetic parkourclips temp file");
  }

struct EnableIkGuard final {
  bool footPrev, leanPrev, gazePrev, flinchPrev;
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

void assertParity(const XsomaPose& opt, const BaselinePreHotpathXsomaPose& base, const char* label) {
  require(opt.isBound() == base.isBound(), label);
  require(opt.isActive() == base.isActive(), label);
  require(opt.isReturning() == base.isReturning(), label);
  for(size_t b = 0; b < opt.boneCount(); ++b) {
    require(sampleExact(opt.baseSamples()[b], base.baseSamples()[b]), label);
    require(sampleExact(opt.composedSamples()[b], base.composedSamples()[b]), label);
    require(matricesNear(opt.bone(b), base.bone(b)), label);
    }
  for(size_t s = 0; s < opt.shadowBoneCount(); ++s)
    require(matricesNear(opt.shadowBone(s), base.shadowBone(s)), label);
  }

FootIk::Input makeFootIkInput(float floorY, uint64_t dtMs = 16) {
  FootIk::Input in{};
  in.enable    = true;
  in.floorY    = floorY;
  in.dt        = dtMs;
  in.ground[0] = FootIk::Ground{true, floorY + 3.5f, Tempest::Vec3{0.f, 1.f, 0.f}, true, floorY + 3.5f, 0.8f};
  in.ground[1] = FootIk::Ground{true, floorY - 2.0f, Tempest::Vec3{0.f, 1.f, 0.f}, true, floorY - 2.0f, 0.3f};
  return in;
  }

// ============================================================================
// 1. Cold BoneSlab Trim & Lazy prevPostIkTr Allocation Invariants
// ============================================================================
void testBoneSlabTrimAndLazyPrevPostIk() {
  const RigContext ctx110(false);
  const RigContext ctxSmall(true);
  primeSkeletonCaches(ctx110);
  primeSkeletonCaches(ctxSmall);

  // Cold 110/31 bind trims shared bindSamples/upperBodyMask off BoneSlab (<= 21,504 B) and leaves lazy boxes null
  {
    XsomaPose xp;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp.bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    }
    require(xp.boneSlabBytes() > 0 && xp.boneSlabBytes() <= 21504,
            "cold 110/31 BoneSlab without prevPostIk/bindSamples/upperBodyMask must be <= 21504 B");
    require(!xp.hasPrevPostIkBufferAllocated() && xp.prevPostIkBufferBytes() == 0,
            "cold bind must leave prevPostIkTr unallocated");
    require(!xp.hasReturnStateAllocated() && !xp.hasOverlayStateAllocated() && !xp.hasPhysicalDeltaAllocated() &&
            !xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated() && !xp.hasBlendAllocated(),
            "cold bind must leave all lazy states unallocated");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xp.boneSlabBytes(),
              "cold 110/31 bind must perform exactly 1 BoneSlab allocation");

    // Repeated hybrid importWorldPalette -> 0 allocs and prevPostIkTr stays unallocated
    const Tempest::Matrix4x4 worldPos = makeOffset(40.f, 0.f, 70.f, 15.f);
    std::vector<Tempest::Matrix4x4> pal(110);
    for(size_t i = 0; i < 110; ++i)
      pal[i] = worldPos * ctx110.rigSkel().tr[i];
    uint64_t impA = 0, impB = 0;
    {
      ScopedAllocCounter c(impA, impB);
      xp.importWorldPalette(worldPos, pal.data(), pal.size(), 100);
      xp.importWorldPalette(makeOffset(45.f, 0.f, 75.f, 20.f), pal.data(), pal.size(), 116);
    }
    if(kCanCountAllocs)
      require(impA == 0 && impB == 0, "repeated hybrid importWorldPalette must do 0 allocs");
    require(!xp.hasPrevPostIkBufferAllocated(), "hybrid importWorldPalette must not allocate prevPostIkTr");

    // Unbind frees everything cleanly
    xp.bind(nullptr, nullptr);
    require(xp.boneSlabBytes() == 0 && !xp.hasPrevPostIkBufferAllocated() && xp.prevPostIkBufferBytes() == 0,
            "unbind must free BoneSlab and prevPostIkTr");
  }

  // Cold 23/12 bind trims BoneSlab to <= 4992 B
  {
    XsomaPose xp;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xp.bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    }
    require(xp.boneSlabBytes() > 0 && xp.boneSlabBytes() <= 4992,
            "cold 23/12 BoneSlab without prevPostIk/bindSamples/upperBodyMask must be <= 4992 B");
    require(!xp.hasPrevPostIkBufferAllocated(), "cold 23/12 bind must leave prevPostIkTr unallocated");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xp.boneSlabBytes(), "cold 23/12 bind must do 1 slab alloc");
  }
  }

// The first turn of the head is aimed from the head, wherever in the world the body stands.
void testGazeStartsFromTheHead() {
  const RigContext ctx(false);
  primeSkeletonCaches(ctx);
  const ClipBundle clip = makeXsomaClipAllBones(ctx.rigSkel(), "IDLE_GAZE", 8, 25.f, true, 0.12f, false, false);

  const Tempest::Vec3 places[] = {{0.f, 0.f, 0.f}, {0.f, 0.f, -40000.f}, {-25000.f, 800.f, 100.f}, {30000.f, -300.f, 20000.f}};
  Gaze::Probe first{};
  for(size_t n = 0; n < std::size(places); ++n) {
    const auto& at = places[n];
    XsomaPose   pose;
    pose.bind(ctx.renderRig.get(), &ctx.srcSkel);
    Gaze::Probe start{};
    for(int f = 0; f < 60; ++f) {
      const uint64_t t = uint64_t(1000 + f * 16);
      pose.evaluateXsomaClip(clip.seq, *clip.clip, uint64_t(f * 16), f == 0, t, makeOffset(at.x, at.y, at.z), 1);
      Gaze::Input in{};
      in.dt      = 16;
      in.active  = f >= 10;
      in.source  = in.active ? Gaze::Source::Talk : Gaze::Source::None;
      in.forward = {0.f, 0.f, 1.f};
      in.target  = {at.x + 60.f, at.y + 170.f, at.z + 150.f};
      pose.updateGaze(in);
      if(f == 10)
        pose.gazeIk().probe(start);
      pose.flushSkeleton();
      }
    if(n == 0)
      first = start;
    const std::string where = " at place " + std::to_string(n);
    require(pose.gazeIk().isActive(), ("the gaze must start" + where).c_str());
    require(std::fabs(start.yawGoal - first.yawGoal) < 0.1f && std::fabs(start.pitchGoal - first.pitchGoal) < 0.1f,
            ("the first goal must not depend on the place" + where + ": " + std::to_string(start.yawGoal) + " " +
            std::to_string(start.pitchGoal) + " not " + std::to_string(first.yawGoal) + " " + std::to_string(first.pitchGoal)).c_str());
    Gaze::Probe end{};
    pose.gazeIk().probe(end);
    require(std::fabs(start.yawGoal - end.yawGoal) < 5.f && std::fabs(start.pitchGoal - end.pitchGoal) < 5.f,
            ("the first goal must be the one of the drawn head" + where + ": " + std::to_string(start.yawGoal) + " " +
            std::to_string(start.pitchGoal) + ", later " + std::to_string(end.yawGoal) + " " + std::to_string(end.pitchGoal)).c_str());
    }
  }

// ============================================================================
// 2. decomposeWorldToLocal Parent-Inverse Cache Parity & 0-Alloc Invariant
// ============================================================================
void testDecomposeWorldToLocalParity() {
  const RigContext ctx110(false);
  const Skeleton& sk = ctx110.rigSkel();

  const Tempest::Matrix4x4 worldPos = makeOffset(125.f, 18.f, -210.f, 47.f);
  std::vector<Tempest::Matrix4x4> worldTr(sk.nodes.size());
  for(size_t i = 0; i < sk.nodes.size(); ++i) {
    Tempest::Matrix4x4 local = sk.nodes[i].tr;
    local.rotateOX(float(i % 7) * 4.5f - 12.f);
    local.rotateOZ(float(i % 5) * 3.0f - 6.f);
    const size_t p = sk.nodes[i].parent;
    worldTr[i] = (p < sk.nodes.size() ? worldTr[p] : worldPos) * local;
    }

  std::vector<asset::AnimationSample> got(sk.nodes.size()), ref(sk.nodes.size());
  uint64_t allocs = 0, bytes = 0;
  {
    ScopedAllocCounter c(allocs, bytes);
    XsomaPose::decomposeWorldToLocal(sk, worldPos, worldTr.data(), worldTr.size(), got.data());
  }
  if(kCanCountAllocs)
    require(allocs == 0 && bytes == 0, "decomposeWorldToLocal(110) must perform 0 heap allocs");

  baselineDecomposeWorldToLocal(sk, worldPos, worldTr.data(), worldTr.size(), ref.data());
  for(size_t i = 0; i < sk.nodes.size(); ++i)
    require(sampleExact(got[i], ref[i]), "decomposeWorldToLocal must match uncached baseline bit-for-bit");

  // Singular / non-finite bone fallback parity
  worldTr[5] = Tempest::Matrix4x4(0.f, 0.f, 0.f, 0.f,
                                  0.f, 0.f, 0.f, 0.f,
                                  0.f, 0.f, 0.f, 0.f,
                                  0.f, 0.f, 0.f, 0.f);
  XsomaPose::decomposeWorldToLocal(sk, worldPos, worldTr.data(), worldTr.size(), got.data());
  baselineDecomposeWorldToLocal(sk, worldPos, worldTr.data(), worldTr.size(), ref.data());
  for(size_t i = 0; i < sk.nodes.size(); ++i)
    require(sampleExact(got[i], ref[i]), "decomposeWorldToLocal singular fallback must match bit-for-bit");

  // > MaxBones (140-node) skeleton safety & parity
  asset::ModelHierarchy bigH{};
  bigH.bbox = {{-50.f, 0.f, -50.f}, {50.f, 200.f, 50.f}};
  bigH.collision_bbox = bigH.bbox;
  for(int i = 0; i < 140; ++i) {
    asset::ModelHierarchyNode n{};
    n.name         = "B" + std::to_string(i);
    n.parent_index = (i == 0) ? int16_t(-1) : int16_t(i - 1);
    n.transform    = toAssetMat4(makeOffset(0.f, 1.5f, 0.f, float(i % 11)));
    bigH.nodes.push_back(std::move(n));
    }
  Skeleton bigSk(bigH, nullptr, "BIG140.MDH");
  std::vector<Tempest::Matrix4x4> bigTr(140);
  for(size_t i = 0; i < 140; ++i)
    bigTr[i] = (i == 0 ? worldPos : bigTr[i - 1]) * bigSk.nodes[i].tr;
  std::vector<asset::AnimationSample> bigGot(140), bigRef(140);
  XsomaPose::decomposeWorldToLocal(bigSk, worldPos, bigTr.data(), 140, bigGot.data());
  baselineDecomposeWorldToLocal(bigSk, worldPos, bigTr.data(), 140, bigRef.data());
  for(size_t i = 0; i < 140; ++i)
    require(sampleExact(bigGot[i], bigRef[i]), "decomposeWorldToLocal(>MaxBones) must match bit-for-bit");
  }

// ============================================================================
// 3. Lazy prevPostIk, Rebuild-PreIk Skip, Multi-Pass IK & Return Continuity
// ============================================================================
void testLazyPrevPostIkAndRebuildSkipParity() {
  EnableIkGuard ikGuard;
  const RigContext ctx(false);
  primeSkeletonCaches(ctx);

  const ClipBundle clipMoveRoot = makeXsomaClipAllBones(
      ctx.rigSkel(), "LOCO_ROOT_MOVE", 120, 25.f, true, 0.35f, true, false);
  const ClipBundle clipHipsOnly = makeXsomaClipAllBones(
      ctx.rigSkel(), "LOCO_HIPS_MOVE", 48, 25.f, true, 0.28f, false, true);
  const ClipBundle clipSparse = makeXsomaClipAllBones(
      ctx.rigSkel(), "GESTURE_SPARSE", 10, 10.f, false, 0.42f, true, false);
  const ClipBundle clipPartial = makeXsomaClipAllBones(
      ctx.rigSkel(), "PARTIAL_20", 16, 25.f, true, 0.30f, false, false, 20);
  const ClipBundle clipHalt = makeXsomaClipAllBones(
      ctx.rigSkel(), "HALT_IDLE", 8, 25.f, true, 0.12f, false, false, 30);

  const std::filesystem::path tmpBankPath =
      std::filesystem::temp_directory_path() /
      ("gothic_xsoma_perf_mm_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx))) + ".parkourclips");
  TempFileGuard bankGuard(tmpBankPath);
  writeSyntheticParkourBank(tmpBankPath, 24);
  MotionMatchBank bank;
  require(bank.load(tmpBankPath), "MotionMatchBank must load");
  MotionMatcher matcherOpt, matcherBase;
  require(matcherOpt.bind(&bank, ctx.rigSkel()) && matcherBase.bind(&bank, ctx.rigSkel()),
          "MotionMatcher must bind");
  MotionMatchQuery mmQuery{};
  mmQuery.desiredVelCmS = {0.f, 150.f};

  XsomaPose                   opt;
  BaselinePreHotpathXsomaPose base;
  opt.bind(ctx.renderRig.get(), &ctx.srcSkel);
  base.bind(ctx.renderRig.get(), &ctx.srcSkel);

  // A) Full-clip dense locomotion with moving worldPos, FootIk + Lean + Gaze + Flinch + Reach + PelvisClamp
  for(int f = 0; f < 40; ++f) {
    const uint64_t t       = uint64_t(1000 + f * 16);
    const uint64_t localMs = uint64_t(f * 16);
    const Tempest::Matrix4x4 wPos = makeOffset(100.f + float(f) * 3.5f, 0.f, -50.f + float(f) * 2.2f, 20.f + float(f) * 0.5f);

    if(f == 5) {
      opt.setPelvisFloorClamp(108.f, 112.f, 0.25f, t);
      base.setPelvisFloorClamp(108.f, 112.f, 0.25f, t);
      }
    if(f == 9) {
      // Invalid-duration clamp cancellation must invalidate preIkBuilt cleanly
      opt.setPelvisFloorClamp(108.f, 112.f, 0.f, t);
      base.setPelvisFloorClamp(108.f, 112.f, 0.f, t);
      }
    if(f == 10) {
      opt.setPelvisFloorClamp(108.f, 112.f, 0.25f, t);
      base.setPelvisFloorClamp(108.f, 112.f, 0.25f, t);
      }
    if(f == 12) {
      opt.clearPelvisFloorClamp();
      base.clearPelvisFloorClamp();
      }

    // Exercise exact-keyframe (k.t == 0 at f%5==0 for 25fps: 16ms*5=80ms=2.0 frames) and fractional frames
    const bool useHalt = (f >= 28 && f < 34);
    opt.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, localMs, f == 0, t, wPos, 1,
                          useHalt ? &clipHalt.seq : nullptr, useHalt ? 0.45f : 0.f, f >= 20);
    base.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, localMs, f == 0, t, wPos, 1,
                           useHalt ? &clipHalt.seq : nullptr, useHalt ? 0.45f : 0.f, f >= 20);

    require(XsomaPosePerfContract::cachedRootClip(opt) == clipMoveRoot.clip.get(),
            "RootCancelCache must populate on moving clip");

    const Lean::Input leanIn{true, true, {wPos.at(3, 0), wPos.at(3, 1), wPos.at(3, 2)}, {0.2f, 0.f, 0.98f}, 16};
    opt.updateLean(leanIn);
    base.updateLean(leanIn);

    opt.prepareFootIkCapture();
    base.prepareFootIkCapture();
    const auto fi = makeFootIkInput(0.f);
    opt.updateFootIk(fi);
    base.updateFootIk(fi);

    if(f == 18 || f == 25) {
      Gaze::Input gIn{};
      gIn.active  = true;
      gIn.target  = {wPos.at(3, 0) + 120.f, 165.f, wPos.at(3, 2) + 80.f};
      gIn.forward = {0.2f, 0.f, 0.98f};
      gIn.source  = Gaze::Source::Talk;
      gIn.dt      = 80;
      opt.updateGaze(gIn);
      base.updateGaze(gIn);

      if(f == 18) {
        opt.flinchHit({{0.f, 0.f, -1.f}, 0.7f, 0.35f, 0.8f}, {0.f, 0.f, 1.f});
        base.flinchIk().hit({{0.f, 0.f, -1.f}, 0.7f, 0.35f, 0.8f}, {0.f, 0.f, 1.f});
        }
      const Flinch::Input flIn{{0.f, 0.f, 1.f}, false, 16};
      opt.updateFlinch(flIn);
      base.updateFlinch(flIn);

      Reach::Input rIn{};
      rIn.dt            = 16;
      rIn.active        = true;
      rIn.v2            = true;
      rIn.toward        = {0.f, 0.f, 1.f};
      rIn.facing        = {0.f, 0.f, 1.f};
      rIn.approachSpeed = 250.f;
      rIn.free          = {true, true};
      rIn.target[0]     = {true, true, {wPos.at(3, 0) - 18.f, 120.f, wPos.at(3, 2) + 45.f}, {0.f, 0.f, -1.f}};
      rIn.target[1]     = {true, true, {wPos.at(3, 0) + 18.f, 120.f, wPos.at(3, 2) + 45.f}, {0.f, 0.f, -1.f}};
      opt.updateReach(rIn);
      base.updateReach(rIn);
      }

    if(f == 30) {
      // Explicit invalidateSkeleton() must also clear preIkBuilt
      opt.invalidateSkeleton();
      require(!XsomaPosePerfContract::preIkBuilt(opt), "invalidateSkeleton must clear preIkBuilt");
      }

    opt.flushSkeleton();
    base.flushSkeleton();
    assertParity(opt, base, "dense root-move locomotion + IK + flush parity");

    std::vector<Tempest::Matrix4x4> pOpt(110), pBase(110);
    require(opt.fillRenderPalette(pOpt.data(), pOpt.size(), RenderRig::Hands{}), "opt fillRenderPalette");
    require(base.fillRenderPalette(pBase.data(), pBase.size(), RenderRig::Hands{}), "base fillRenderPalette");
    for(size_t i = 0; i < 110; ++i)
      require(matricesNear(pOpt[i], pBase[i]), "render palette parity");
    }

  // Verify steady single-layer fast path is genuinely active once initial transition finishes!
  require(XsomaPosePerfContract::isSteadySingleLayer(opt, clipMoveRoot.seq, 1, uint64_t(1000 + 40 * 16)),
          "steady single-layer fast path must activate after initial transition completes");

  // Zero steady-state allocations on steady single-layer locomotion + FootIk + flush + render palette
  // (use a dedicated steady-locomotion pose without stuck Reach::apply, which allocates a scratch vector)
  {
    XsomaPose                   steadyOpt;
    BaselinePreHotpathXsomaPose steadyBase;
    steadyOpt.bind(ctx.renderRig.get(), &ctx.srcSkel);
    steadyBase.bind(ctx.renderRig.get(), &ctx.srcSkel);
    const Tempest::Matrix4x4 wPos0 = makeOffset(240.f, 0.f, 40.f, 30.f);
    for(int w = 0; w < 25; ++w) {
      const uint64_t t = uint64_t(1000 + w * 16);
      steadyOpt.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, uint64_t(w * 16), w == 0, t, wPos0, 1);
      steadyOpt.prepareFootIkCapture();
      steadyOpt.updateFootIk(makeFootIkInput(0.f));
      steadyOpt.flushSkeleton();
      steadyBase.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, uint64_t(w * 16), w == 0, t, wPos0, 1);
      steadyBase.prepareFootIkCapture();
      steadyBase.updateFootIk(makeFootIkInput(0.f));
      steadyBase.flushSkeleton();
      }
    require(XsomaPosePerfContract::isSteadySingleLayer(steadyOpt, clipMoveRoot.seq, 1, uint64_t(1000 + 25 * 16)),
            "steadyOpt must enter steady single-layer fast path");

    std::vector<Tempest::Matrix4x4> pal(110);
    uint64_t steadyA = 0, steadyB = 0;
    {
      ScopedAllocCounter c(steadyA, steadyB);
      for(int f = 25; f < 50; ++f) {
        const uint64_t t = uint64_t(1000 + f * 16);
        const Tempest::Matrix4x4 wPos = makeOffset(240.f + float(f - 25) * 3.f, 0.f, 40.f, 30.f);
        steadyOpt.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, uint64_t(f * 16), false, t, wPos, 1);
        steadyOpt.prepareFootIkCapture();
        steadyOpt.updateFootIk(makeFootIkInput(0.f));
        steadyOpt.flushSkeleton();
        (void)steadyOpt.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
        }
    }
    if(kCanCountAllocs)
      require(steadyA == 0 && steadyB == 0, "steady XsomaClip + FootIk + flush must do 0 heap allocs");

    for(int f = 25; f < 50; ++f) {
      const uint64_t t = uint64_t(1000 + f * 16);
      const Tempest::Matrix4x4 wPos = makeOffset(240.f + float(f - 25) * 3.f, 0.f, 40.f, 30.f);
      steadyBase.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, uint64_t(f * 16), false, t, wPos, 1);
      steadyBase.prepareFootIkCapture();
      steadyBase.updateFootIk(makeFootIkInput(0.f));
      steadyBase.flushSkeleton();
      }
    assertParity(steadyOpt, steadyBase, "steady 25-frame XsomaClip + FootIk parity");
  }

  // B) Switch to hipsOnlyMotion, sparse smooth clip (all before/after & w.isZero combos), partial clip, backwards time
  {
    const Tempest::Matrix4x4 wPos = makeOffset(320.f, 0.f, 60.f, -15.f);
    for(int f = 0; f < 20; ++f) {
      const uint64_t t = uint64_t(2500 + f * 16);
      opt.evaluateXsomaClip(clipHipsOnly.seq, *clipHipsOnly.clip, uint64_t(f * 16), f == 0, t, wPos, 2, nullptr, 0.f, true);
      base.evaluateXsomaClip(clipHipsOnly.seq, *clipHipsOnly.clip, uint64_t(f * 16), f == 0, t, wPos, 2, nullptr, 0.f, true);
      opt.flushSkeleton();
      base.flushSkeleton();
      assertParity(opt, base, "hipsOnlyMotion + vertical cancel parity");
      }

    // Sparse smooth clip across frame 0 (no before, w.isZero), early (no before, after), mid (both), tail (before, no after), end
    const uint64_t sparseTimes[] = {0, 40, 100, 150, 260, 450, 750, 820, 900, 960};
    for(size_t i = 0; i < sizeof(sparseTimes) / sizeof(sparseTimes[0]); ++i) {
      const uint64_t t = uint64_t(3200 + i * 25);
      opt.evaluateXsomaClip(clipSparse.seq, *clipSparse.clip, sparseTimes[i], i == 0, t, wPos, 3);
      base.evaluateXsomaClip(clipSparse.seq, *clipSparse.clip, sparseTimes[i], i == 0, t, wPos, 3);
      opt.flushSkeleton();
      base.flushSkeleton();
      assertParity(opt, base, "sparse smooth clip steady & non-steady parity");
      }

    // Partial clip (20/110 bones) + switch back + backwards tick
    for(int f = 0; f < 16; ++f) {
      const uint64_t t = uint64_t(3800 + f * 16);
      opt.evaluateXsomaClip(clipPartial.seq, *clipPartial.clip, uint64_t(f * 16), f == 0 || f == 12, t, wPos, 4);
      base.evaluateXsomaClip(clipPartial.seq, *clipPartial.clip, uint64_t(f * 16), f == 0 || f == 12, t, wPos, 4);
      opt.flushSkeleton();
      base.flushSkeleton();
      assertParity(opt, base, "partial clip + switch parity");
      }
    // Backwards time (save load simulation) must break steady single layer cleanly
    opt.evaluateXsomaClip(clipPartial.seq, *clipPartial.clip, 32, false, 3500, wPos, 4);
    base.evaluateXsomaClip(clipPartial.seq, *clipPartial.clip, 32, false, 3500, wPos, 4);
    opt.flushSkeleton();
    base.flushSkeleton();
    assertParity(opt, base, "backwards time parity");
  }

  // C) Layer 2A -> 2B return velocity continuity when NPC moved between prev frame and return frame
  {
    const Tempest::Matrix4x4 posA = makeOffset(400.f, 0.f, 100.f, 10.f);
    const Tempest::Matrix4x4 posB = makeOffset(412.f, 0.f, 115.f, 22.f);
    opt.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 200, true, 5000, posA, 10);
    base.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 200, true, 5000, posA, 10);
    opt.prepareFootIkCapture();
    base.prepareFootIkCapture();
    opt.updateFootIk(makeFootIkInput(0.f));
    base.updateFootIk(makeFootIkInput(0.f));
    opt.flushSkeleton();
    base.flushSkeleton();

    opt.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 216, false, 5016, posB, 10);
    base.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 216, false, 5016, posB, 10);
    opt.prepareFootIkCapture();
    base.prepareFootIkCapture();
    opt.updateFootIk(makeFootIkInput(0.f));
    base.updateFootIk(makeFootIkInput(0.f));
    opt.flushSkeleton();
    base.flushSkeleton();

    // Copy & move mid-flight right before beginReturnToLayer2B to verify prevPostIkTr & prevPostIkPos transfer
    XsomaPose optCopy(opt);
    XsomaPose optMoved(std::move(optCopy));
    require(!optCopy.hasPrevPostIkBufferAllocated() && optCopy.prevPostIkBufferBytes() == 0,
            "moved-from XsomaPose must have empty prevPostIkTr");

    opt.beginReturnToLayer2B(5032, false, 180, false);
    optMoved.beginReturnToLayer2B(5032, false, 180, false);
    base.beginReturnToLayer2B(5032, false, 180);

    for(int f = 1; f <= 12; ++f) {
      const uint64_t t = uint64_t(5032 + f * 16);
      std::vector<Tempest::Matrix4x4> pOpt(110), pMov(110), pBase(110);
      for(size_t i = 0; i < 110; ++i) {
        pOpt[i]  = posB * ctx.rigSkel().tr[i];
        pMov[i]  = pOpt[i];
        pBase[i] = pOpt[i];
        }
      const bool rO = opt.blendReturnPalette(posB, pOpt.data(), pOpt.size(), t);
      const bool rM = optMoved.blendReturnPalette(posB, pMov.data(), pMov.size(), t);
      const bool rB = base.blendReturnPalette(posB, pBase.data(), pBase.size(), t);
      require(rO == rB && rM == rB, "blendReturnPalette bool parity");
      for(size_t i = 0; i < 110; ++i) {
        require(matricesNear(pOpt[i], pBase[i]), "lazy prevPostIk blendReturnPalette matrix parity");
        require(matricesExact(pMov[i], pOpt[i]), "moved pose blendReturnPalette matrix parity");
        }
      }
  }

  // D) Hybrid importWorldPalette -> evaluateXsomaClip -> beginReturnToLayer2B parity
  {
    XsomaPose                   hOpt;
    BaselinePreHotpathXsomaPose hBase;
    hOpt.bind(ctx.renderRig.get(), &ctx.srcSkel);
    hBase.bind(ctx.renderRig.get(), &ctx.srcSkel);

    const Tempest::Matrix4x4 pos1 = makeOffset(10.f, 0.f, 20.f, 5.f);
    const Tempest::Matrix4x4 pos2 = makeOffset(16.f, 0.f, 24.f, 9.f);
    std::vector<Tempest::Matrix4x4> pal(110);
    for(size_t i = 0; i < 110; ++i)
      pal[i] = pos1 * ctx.rigSkel().tr[i];

    hOpt.importWorldPalette(pos1, pal.data(), pal.size(), 7000);
    hBase.importWorldPalette(pos1, pal.data(), pal.size(), 7000);
    hOpt.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 0, true, 7016, pos2, 1);
    hBase.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 0, true, 7016, pos2, 1);
    hOpt.flushSkeleton();
    hBase.flushSkeleton();
    assertParity(hOpt, hBase, "hybrid->Layer2A transition parity");

    hOpt.beginReturnToLayer2B(7032, false, 180, false);
    hBase.beginReturnToLayer2B(7032, false, 180);
    std::vector<Tempest::Matrix4x4> pOpt(110), pBase(110);
    for(size_t i = 0; i < 110; ++i)
      pOpt[i] = pBase[i] = pos2 * ctx.rigSkel().tr[i];
    require(hOpt.blendReturnPalette(pos2, pOpt.data(), pOpt.size(), 7048) ==
            hBase.blendReturnPalette(pos2, pBase.data(), pBase.size(), 7048),
            "hybrid->Layer2A->return parity bool");
    for(size_t i = 0; i < 110; ++i)
      require(matricesNear(pOpt[i], pBase[i]), "hybrid->Layer2A->return velocity parity");
  }

  // E) Cold frame-1 return (hasPrevPostIkFrame==false) -> repeat 2-frame return (hasPrevPostIkFrame==true) must do 0 allocs!
  {
    XsomaPose xp;
    xp.bind(ctx.renderRig.get(), &ctx.srcSkel);
    const Tempest::Matrix4x4 wPos = makeOffset(80.f, 0.f, 80.f, 0.f);
    xp.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 0, true, 8000, wPos, 1);
    require(!XsomaPosePerfContract::hasPrevPostIkFrame(xp), "frame-1 must not have prevPostIkFrame yet");
    xp.beginReturnToLayer2B(8016, false, 180, false);
    std::vector<Tempest::Matrix4x4> pal(110);
    for(size_t i = 0; i < 110; ++i)
      pal[i] = wPos * ctx.rigSkel().tr[i];
    for(int f = 1; f <= 14; ++f) {
      for(size_t i = 0; i < 110; ++i)
        pal[i] = wPos * ctx.rigSkel().tr[i];
      (void)xp.blendReturnPalette(wPos, pal.data(), pal.size(), uint64_t(8016 + f * 16));
      }

    // Second cycle transitions hasPrevPostIkFrame false->true: verify beginReturnToLayer2B itself
    // does NOT reallocate ReturnState::prevPostIk (already pre-sized on cycle 1); only the one-time
    // rs.blend.externalPrevious buffer (1 alloc, == 110 * sizeof(Sample)) allocates inside transitionFrom.
    xp.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 16, true, 8500, wPos, 2);
    xp.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 32, false, 8516, wPos, 2);
    require(XsomaPosePerfContract::hasPrevPostIkFrame(xp), "frame-2 must set hasPrevPostIkFrame");
    uint64_t ret2A = 0, ret2B = 0;
    {
      ScopedAllocCounter c(ret2A, ret2B);
      xp.beginReturnToLayer2B(8532, false, 180, false);
    }
    if(kCanCountAllocs) {
      if(!(ret2A == 1 && ret2B == 110u * sizeof(asset::AnimationSample))) {
        std::fprintf(stderr, "FAIL: cycle-2 beginReturnToLayer2B allocs=%llu bytes=%llu (expected 1 / %zu)\n",
                     (unsigned long long)ret2A, (unsigned long long)ret2B,
                     size_t(110u * sizeof(asset::AnimationSample)));
        std::exit(EXIT_FAILURE);
        }
      }
    for(int f = 1; f <= 14; ++f) {
      for(size_t i = 0; i < 110; ++i)
        pal[i] = wPos * ctx.rigSkel().tr[i];
      (void)xp.blendReturnPalette(wPos, pal.data(), pal.size(), uint64_t(8532 + f * 16));
      }

    // Third cycle (ReturnState::prevPostIk + both AnimBlend::externalPrevious + pend warm) -> strictly 0 allocs!
    uint64_t rep3A = 0, rep3B = 0;
    {
      ScopedAllocCounter c(rep3A, rep3B);
      xp.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 48, true, 9000, wPos, 3);
      xp.evaluateXsomaClip(clipMoveRoot.seq, *clipMoveRoot.clip, 64, false, 9016, wPos, 3);
      require(XsomaPosePerfContract::hasPrevPostIkFrame(xp), "cycle-3 frame-2 must set hasPrevPostIkFrame");
      xp.beginReturnToLayer2B(9032, false, 180, false);
      for(int f = 1; f <= 14; ++f) {
        for(size_t i = 0; i < 110; ++i)
          pal[i] = wPos * ctx.rigSkel().tr[i];
        (void)xp.blendReturnPalette(wPos, pal.data(), pal.size(), uint64_t(9032 + f * 16));
        }
    }
    if(kCanCountAllocs) {
      if(!(rep3A == 0 && rep3B == 0)) {
        std::fprintf(stderr, "FAIL: warm repeat cycle-3 allocs=%llu bytes=%llu (expected 0 / 0)\n",
                     (unsigned long long)rep3A, (unsigned long long)rep3B);
        std::exit(EXIT_FAILURE);
        }
      }
  }

  // F) MotionMatch + FootIk + flush parity
  {
    XsomaPose                   mmOpt;
    BaselinePreHotpathXsomaPose mmBase;
    mmOpt.bind(ctx.renderRig.get(), &ctx.srcSkel);
    mmBase.bind(ctx.renderRig.get(), &ctx.srcSkel);
    for(int f = 0; f < 24; ++f) {
      const uint64_t t = uint64_t(9000 + f * 16);
      const Tempest::Matrix4x4 wPos = makeOffset(float(f) * 2.5f, 0.f, float(f) * 4.f, float(f));
      const auto stOpt  = matcherOpt.step(1.f / 60.f, mmQuery, f == 0);
      const auto stBase = matcherBase.step(1.f / 60.f, mmQuery, f == 0);
      mmOpt.evaluateMotionMatch(matcherOpt, stOpt, t, wPos);
      mmBase.evaluateMotionMatch(matcherBase, stBase, t, wPos);
      mmOpt.prepareFootIkCapture();
      mmBase.prepareFootIkCapture();
      mmOpt.updateFootIk(makeFootIkInput(0.f));
      mmBase.updateFootIk(makeFootIkInput(0.f));
      mmOpt.flushSkeleton();
      mmBase.flushSkeleton();
      assertParity(mmOpt, mmBase, "MotionMatch + FootIk + flush parity");
      }
  }

  // G) Rebind to small rig invalidates RootCancelCache cleanly
  {
    const RigContext ctxSmall(true);
    opt.bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    require(XsomaPosePerfContract::cachedRootClip(opt) == nullptr,
            "bind() must invalidate RootCancelCache");
  }
  }

// ============================================================================
// 4. Shared Skeleton Data, ABA Safety, Lazy IK/Blend 0-Alloc & Re-Bind Parity
// ============================================================================
void testSharedSkeletonDataAndLazyBoxes() {
  EnableIkGuard ikGuard;

  // A) Footprint savings: sizeof(XsomaPose) + BoneSlab savings >= 4,700 B/NPC vs pre-hotpath inline layout
  const size_t sizeofSaved = (sizeof(BaselinePreHotpathXsomaPose) > sizeof(XsomaPose))
                                 ? (sizeof(BaselinePreHotpathXsomaPose) - sizeof(XsomaPose))
                                 : 0;
  require(sizeof(XsomaPose) <= 1024, "sizeof(XsomaPose) with lazy IK/AnimBlend must be <= 1024 B");
  require(sizeofSaved >= 1500, "lazy-boxing IK & AnimBlend must save >= 1500 B in sizeof(XsomaPose)");
  require(XsomaPosePerfContract::sharedSkeletonDataBytes() > 0 &&
          XsomaPosePerfContract::groundIkStateBytes() > 0 &&
          XsomaPosePerfContract::reactionIkStateBytes() > 0,
          "shared/lazy boxed state sizes must be positive");

  // B) SharedSkeletonData pointer identity across multiple XsomaPose instances & probeCpuBytes accounting
  {
    const RigContext ctx(false);
    const Skeleton&  sk      = ctx.rigSkel();
    const size_t     baseCpu = sk.probeCpuBytes();
    require(sk.xsomaSharedCache().cachedBytes() == 0, "fresh Skeleton must start with unpopulated xsomaSharedCache");

    XsomaPose xpA;
    xpA.bind(ctx.renderRig.get(), &ctx.srcSkel);
    const size_t sharedBytes = sk.xsomaSharedCache().cachedBytes();
    require(sharedBytes == XsomaPosePerfContract::sharedSkeletonDataBytes(),
            "xsomaSharedCache().cachedBytes() must equal sizeof(SharedSkeletonData)");
    require(sk.probeCpuBytes() == baseCpu + sharedBytes,
            "Skeleton::probeCpuBytes() must include xsomaSharedCache().cachedBytes()");
    require(XsomaPosePerfContract::sharedDataPtr(xpA) != nullptr,
            "bound XsomaPose must hold SharedSkeletonData");

    XsomaPose xpB;
    uint64_t  allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      xpB.bind(ctx.renderRig.get(), &ctx.srcSkel);
    }
    require(XsomaPosePerfContract::sharedDataPtr(xpB) == XsomaPosePerfContract::sharedDataPtr(xpA),
            "two XsomaPose instances on the same Skeleton must share the exact SharedSkeletonData pointer");
    if(kCanCountAllocs)
      require(allocs == 1 && bytes == xpB.boneSlabBytes(),
              "second XsomaPose bind on cached Skeleton must only allocate its BoneSlab (0 shared-data allocs)");

    const size_t slabSaved = (24544u > xpA.boneSlabBytes()) ? (24544u - xpA.boneSlabBytes()) : 0u;
    require(slabSaved >= 3100u && (sizeofSaved + slabSaved) >= 4700u,
            "combined sizeof(XsomaPose) + BoneSlab reduction must save >= 4700 B/NPC");
  }

  // C) ABA safety: destroying and recreating a Skeleton at the exact same address must never hit stale cache
  {
    auto makeTwoBoneHierarchy = [](const char* bone1Name, float bone1Y) {
      asset::ModelHierarchy h{};
      h.bbox           = {{-50.f, 0.f, -50.f}, {50.f, 200.f, 50.f}};
      h.collision_bbox = h.bbox;
      asset::ModelHierarchyNode n0{};
      n0.name         = "Root";
      n0.parent_index = int16_t(-1);
      n0.transform    = toAssetMat4(Tempest::Matrix4x4::mkIdentity());
      asset::ModelHierarchyNode n1{};
      n1.name         = bone1Name;
      n1.parent_index = int16_t(0);
      n1.transform    = toAssetMat4(makeOffset(0.f, bone1Y, 0.f));
      h.nodes.push_back(std::move(n0));
      h.nodes.push_back(std::move(n1));
      return h;
      };

    alignas(Skeleton) std::byte skStorage[sizeof(Skeleton)];
    Skeleton* sk = new (skStorage) Skeleton(makeTwoBoneHierarchy("Spine1", 100.f), nullptr, "ABA_A.MDH");
    const auto holdA  = XsomaPosePerfContract::retainSharedSkeletonData(sk);
    const auto probeA = XsomaPosePerfContract::probeSharedSkeletonData(sk);
    require(holdA != nullptr && probeA.ptr == holdA.get() && probeA.numBones == 2,
            "ABA skeleton A must populate SharedSkeletonData");
    require(std::fabs(probeA.sample1.position.y - 100.f) < 1e-4f && probeA.upperMask1 == 1,
            "ABA skeleton A must record y=100 and Spine1 upperBodyMask=1");
    sk->~Skeleton();

    sk = new (skStorage) Skeleton(makeTwoBoneHierarchy("LeftLeg", 125.f), nullptr, "ABA_B.MDH");
    const auto probeB = XsomaPosePerfContract::probeSharedSkeletonData(sk);
    require(probeB.ptr != nullptr && probeB.ptr != probeA.ptr && probeB.numBones == 2,
            "ABA skeleton B at same address must build a fresh SharedSkeletonData");
    require(std::fabs(probeB.sample1.position.y - 125.f) < 1e-4f && probeB.upperMask1 == 0,
            "ABA skeleton B must reflect new bindSamples (y=125) and upperBodyMask (0), never stale A data");
    sk->~Skeleton();
  }

  // D) 0-alloc idle/inactive ticks across all procedural controllers & probes + lazy activation parity + re-bind
  {
    const RigContext ctx110(false);
    const RigContext ctxSmall(true);
    primeSkeletonCaches(ctx110);
    primeSkeletonCaches(ctxSmall);

    const ClipBundle clip110 = makeXsomaClipAllBones(ctx110.rigSkel(), "LAZY_110", 16, 25.f, true, 0.2f, false, false);
    const Tempest::Matrix4x4 wPos = makeOffset(100.f, 0.f, -50.f, 20.f);
    std::vector<Tempest::Matrix4x4> pal110(110);
    for(size_t i = 0; i < 110; ++i)
      pal110[i] = wPos * ctx110.rigSkel().tr[i];

    XsomaPose                   xp;
    BaselinePreHotpathXsomaPose base;
    xp.bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    base.bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    require(!xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated() && !xp.hasBlendAllocated(),
            "bind must keep GroundIkState, ReactionIkState, and AnimBlend unallocated");

    uint64_t idleA = 0, idleB = 0;
    {
      ScopedAllocCounter c(idleA, idleB);
      for(int step = 0; step < 4; ++step) {
        xp.importWorldPalette(wPos, pal110.data(), pal110.size(), uint64_t(1000 + step * 16));
        require(xp.isFootIkValid() && !xp.isFootIkQuadruped() && xp.isLeanValid() &&
                xp.isGazeValid() && xp.isFlinchValid() && xp.isReachValid(),
                "idle validity queries must succeed without allocating boxes");
        const auto rm = xp.reachMetrics();
        require(rm.armLength > 0.f, "idle reachMetrics() must resolve from cached Reach::Rig");
        const auto rh = xp.reachHands(0.2f, 0.1f);
        require(rh.hold == 0.2f && rh.world[0] == 0.1f && rh.world[1] == 0.1f &&
                rh.openLeft == 0.f && rh.openRight == 0.f,
                "idle reachHands() must match default inactive Reach");

        FootIk::Input fiOff{};
        fiOff.enable = false;
        fiOff.dt     = 16;
        require(!xp.updateFootIk(fiOff), "disabled FootIk must return false");
        FootIk::Input fiNoGround{};
        fiNoGround.enable = true;
        fiNoGround.dt     = 16;
        require(!xp.updateFootIk(fiNoGround), "FootIk without ground contact must return false");
        FootIk::Input fiHardOff = makeFootIkInput(0.f);
        fiHardOff.hardOff       = true;
        require(!xp.updateFootIk(fiHardOff), "hardOff FootIk must return false when idle");

        Lean::Input liOff{};
        liOff.dt = 16;
        require(!xp.updateLean(liOff), "inactive/ungrounded Lean must return false");
        Gaze::Input giOff{};
        giOff.dt = 16;
        require(!xp.updateGaze(giOff), "inactive Gaze must return false");
        xp.clearGaze();
        Flinch::Input fliOff{{0.f, 0.f, 1.f}, false, 16};
        require(!xp.updateFlinch(fliOff), "idle Flinch must return false");
        Reach::Input riOff{};
        riOff.dt = 16;
        require(!xp.updateReach(riOff), "inactive Reach must return false");

        FootIk::Probe fp{};
        Lean::Probe   lp{};
        Gaze::Probe   gp{};
        Flinch::Probe flp{};
        Reach::Probe  rp{};
        {
          struct FootIkProbingGuard final {
            bool prev = FootIk::isProbing();
            FootIkProbingGuard()  { FootIk::setProbing(true); }
            ~FootIkProbingGuard() { FootIk::setProbing(prev); }
            } probingGuard;
          xp.probeFootIk(fp, fiOff);
        }
        xp.probeLean(lp);
        xp.probeGaze(gp);
        xp.probeGaze(gp, {0.f, 0.f, 1.f});
        xp.probeFlinch(flp);
        xp.probeReach(rp);
        require(fp.valid && lp.valid && gp.valid && flp.valid && rp.valid,
                "idle probe* calls must report valid=true");
        xp.flushSkeleton();
        }
    }
    if(kCanCountAllocs)
      require(idleA == 0 && idleB == 0, "idle XsomaPose ticks across all inactive IK/probes must do 0 heap allocs");
    require(!xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated() && !xp.hasBlendAllocated(),
            "idle ticks must leave GroundIkState, ReactionIkState, and AnimBlend unallocated");

    // Re-bind fresh so xp and base start from identical post-bind state for lazy activation parity
    xp.bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    base.bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    require(!xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated() && !xp.hasBlendAllocated(),
            "fresh bind must keep GroundIkState, ReactionIkState, and AnimBlend unallocated");

    // Lazy activation of AnimBlend, GroundIk (Lean + FootIk), and ReactionIk (Gaze + Flinch hit/bump + Reach)
    xp.evaluateXsomaClip(clip110.seq, *clip110.clip, 0, true, 2000, wPos, 1);
    base.evaluateXsomaClip(clip110.seq, *clip110.clip, 0, true, 2000, wPos, 1);
    require(xp.hasBlendAllocated() && xp.isBlendPrepared(), "evaluateXsomaClip must lazily allocate & prepare AnimBlend");
    require(!xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated(),
            "evaluateXsomaClip alone must not allocate IK boxes");

    const Lean::Input leanIn{true, true, {wPos.at(3, 0), wPos.at(3, 1), wPos.at(3, 2)}, {0.f, 0.f, 1.f}, 16};
    require(xp.updateLean(leanIn) == base.updateLean(leanIn), "lazy Lean activation parity");
    require(xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated(), "Lean must lazily allocate GroundIkState only");

    xp.prepareFootIkCapture();
    base.prepareFootIkCapture();
    const auto fi = makeFootIkInput(0.f);
    require(xp.updateFootIk(fi) == base.updateFootIk(fi), "lazy FootIk parity");

    Gaze::Input gIn{};
    gIn.active  = true;
    gIn.target  = {wPos.at(3, 0) + 100.f, 165.f, wPos.at(3, 2) + 80.f};
    gIn.forward = {0.f, 0.f, 1.f};
    gIn.source  = Gaze::Source::Talk;
    gIn.dt      = 80;
    require(xp.updateGaze(gIn) == base.updateGaze(gIn), "lazy Gaze activation parity");
    require(xp.hasReactionIkAllocated(), "Gaze must lazily allocate ReactionIkState");

    const Flinch::Bump bumpIn{Flinch::Bump::Wall, {0.f, 0.f, -1.f}, 0.75f};
    xp.flinchBump(bumpIn, {0.f, 0.f, 1.f});
    base.flinchIk().bump(bumpIn, {0.f, 0.f, 1.f});
    require(xp.updateFlinch(Flinch::Input{{0.f, 0.f, 1.f}, false, 16}) ==
            base.updateFlinch(Flinch::Input{{0.f, 0.f, 1.f}, false, 16}),
            "lazy Flinch bump parity");

    Reach::Input rIn{};
    rIn.dt            = 16;
    rIn.active        = true;
    rIn.v2            = true;
    rIn.toward        = {0.f, 0.f, 1.f};
    rIn.facing        = {0.f, 0.f, 1.f};
    rIn.approachSpeed = 240.f;
    rIn.free          = {true, true};
    rIn.target[0]     = {true, true, {wPos.at(3, 0) - 18.f, 120.f, wPos.at(3, 2) + 45.f}, {0.f, 0.f, -1.f}};
    rIn.target[1]     = {true, true, {wPos.at(3, 0) + 18.f, 120.f, wPos.at(3, 2) + 45.f}, {0.f, 0.f, -1.f}};
    require(xp.updateReach(rIn) == base.updateReach(rIn), "lazy Reach parity");

    xp.flushSkeleton();
    base.flushSkeleton();
    assertParity(xp, base, "lazy activation full IK parity");

    // Re-bind with already-allocated GroundIkState/ReactionIkState/AnimBlend onto a DIFFERENT skeleton (23/12)
    xp.bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    require(xp.isBound() && xp.boneCount() == 23 && xp.shadowBoneCount() == 12 &&
            !xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated() && !xp.isBlendPrepared(),
            "re-binding to a different skeleton must reset IK boxes and blend preparation");
    // Re-activate Lean/FootIk/Gaze on the new 23-bone skeleton -> must use new skeleton's indices cleanly
    const ClipBundle clipSmall = makeXsomaClipAllBones(ctxSmall.rigSkel(), "LAZY_23", 8, 25.f, true, 0.15f, false, false);
    BaselinePreHotpathXsomaPose baseSmall;
    baseSmall.bind(ctxSmall.renderRig.get(), &ctxSmall.srcSkel);
    xp.evaluateXsomaClip(clipSmall.seq, *clipSmall.clip, 0, true, 3000, wPos, 7);
    baseSmall.evaluateXsomaClip(clipSmall.seq, *clipSmall.clip, 0, true, 3000, wPos, 7);
    (void)xp.updateLean(leanIn);
    (void)baseSmall.updateLean(leanIn);
    xp.prepareFootIkCapture();
    baseSmall.prepareFootIkCapture();
    (void)xp.updateFootIk(fi);
    (void)baseSmall.updateFootIk(fi);
    (void)xp.updateGaze(gIn);
    (void)baseSmall.updateGaze(gIn);
    xp.flushSkeleton();
    baseSmall.flushSkeleton();
    assertParity(xp, baseSmall, "re-bound 23-bone skeleton lazy IK parity");

    // Re-bind back to 110/31 and then unbind -> 0 allocs on unbind, all boxes freed
    xp.bind(ctx110.renderRig.get(), &ctx110.srcSkel);
    require(!xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated(), "re-bind back to 110/31 must reset IK boxes");
    uint64_t unbindA = 0, unbindB = 0;
    {
      ScopedAllocCounter c(unbindA, unbindB);
      xp.bind(nullptr, nullptr);
    }
    if(kCanCountAllocs)
      require(unbindA == 0 && unbindB == 0, "unbind must perform 0 heap allocs");
    require(!xp.hasGroundIkAllocated() && !xp.hasReactionIkAllocated() && !xp.hasBlendAllocated() &&
            XsomaPosePerfContract::sharedDataPtr(xp) == nullptr,
            "unbind must release all lazy boxes and shared skeleton data");
  }
  }

// ============================================================================
// 5. SIMD mulSampleDirect in XsomaPose::evalFk() Numerical Parity
// ============================================================================
void testSimdEvalFkNumericalParity() {
  const RigContext ctx(false);
  const Skeleton&  sk = ctx.rigSkel();
  const size_t     n  = sk.nodes.size();
  require(n == 110 && sk.ordered, "110-node X-SOMA rig must be ordered");

  std::vector<asset::AnimationSample> samples(n);
  for(size_t i = 0; i < n; ++i) {
    const float a  = 0.17f * float(i % 13) - 0.9f;
    const float b  = 0.11f * float(i % 7) - 0.3f;
    const float c  = 0.09f * float(i % 11) - 0.45f;
    const float ca = std::cos(a * 0.5f), sa = std::sin(a * 0.5f);
    const float cb = std::cos(b * 0.5f), sb = std::sin(b * 0.5f);
    const float cc = std::cos(c * 0.5f), sc = std::sin(c * 0.5f);
    const float qw = ca * cb * cc + sa * sb * sc;
    const float qx = sa * cb * cc - ca * sb * sc;
    const float qy = ca * sb * cc + sa * cb * sc;
    const float qz = ca * cb * sc - sa * sb * cc;
    const float invL = 1.f / std::sqrt(qw * qw + qx * qx + qy * qy + qz * qz);
    samples[i].rotation = asset::Quat(qw * invL, qx * invL, qy * invL, qz * invL);
    samples[i].position = asset::Vec3(float(int(i % 9) - 4) * 2.75f,
                                      float(int(i % 5) + 1) * 4.25f,
                                      float(int(i % 7) - 3) * 1.85f);
    }

  auto scalarEvalFk = [](const Skeleton& s, size_t count, const Tempest::Matrix4x4& worldPos,
                         const asset::AnimationSample* smp, Tempest::Matrix4x4* out) {
    bool done[XsomaPose::MaxBones] = {};
    auto solve = [&](auto&& self, size_t idx) -> void {
      if(done[idx])
        return;
      const size_t p = s.nodes[idx].parent;
      if(p < count)
        self(self, p);
      const Tempest::Matrix4x4& pMat = (p < count) ? out[p] : worldPos;
      out[idx] = pMat * mkMatrix(smp[idx]);
      done[idx] = true;
      };
    for(size_t i = 0; i < count; ++i)
      solve(solve, i);
    };

  auto checkMatricesNear = [](const Tempest::Matrix4x4& got, const Tempest::Matrix4x4& ref, float eps, const char* msg) {
    const float* gd = got.data();
    const float* rd = ref.data();
    for(int k = 0; k < 16; ++k) {
      if(!std::isfinite(gd[k]) || std::fabs(gd[k] - rd[k]) > eps) {
        std::fprintf(stderr, "FAIL: %s (elem %d got=%g ref=%g diff=%g)\n",
                     msg, k, double(gd[k]), double(rd[k]), double(std::fabs(gd[k] - rd[k])));
        std::exit(EXIT_FAILURE);
        }
      }
    };

  // A) Ordered 110-bone skeleton with affine root (translate + rotate + non-uniform scale)
  {
    Tempest::Matrix4x4 root = makeOffset(325.5f, -42.25f, 810.75f, 37.5f);
    root.rotateOX(12.5f);
    root.scale(1.05f, 0.97f, 1.03f);

    std::vector<Tempest::Matrix4x4> got(n), ref(n);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      XsomaPosePerfContract::evalFk(sk, n, root, samples.data(), got.data());
    }
    if(kCanCountAllocs)
      require(allocs == 0 && bytes == 0, "SIMD evalFk(ordered) must perform 0 heap allocs");
    scalarEvalFk(sk, n, root, samples.data(), ref.data());
    for(size_t i = 0; i < n; ++i)
      checkMatricesNear(got[i], ref[i], 1e-4f, "SIMD evalFk(ordered, scaled affine root) parity");
  }

  // B) Unordered skeleton (children before parents) with affine root
  {
    asset::ModelHierarchy h{};
    h.bbox           = {{-50.f, 0.f, -50.f}, {50.f, 200.f, 50.f}};
    h.collision_bbox = h.bbox;
    constexpr int UnorderedN = 16;
    for(int i = 0; i < UnorderedN; ++i) {
      asset::ModelHierarchyNode node{};
      node.name         = "U" + std::to_string(i);
      node.parent_index = (i == UnorderedN - 1) ? int16_t(-1) : int16_t(i + 1);
      node.transform    = toAssetMat4(makeOffset(1.f, 6.f, -0.5f, float(i * 5)));
      h.nodes.push_back(std::move(node));
      }
    Skeleton uSkel(h, nullptr, "UNORDERED16.MDH");
    require(!uSkel.ordered, "reversed chain skeleton must have ordered==false");

    const Tempest::Matrix4x4 root = makeOffset(-50.f, 12.f, 90.f, -63.f);
    std::vector<Tempest::Matrix4x4> got(UnorderedN), ref(UnorderedN);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      XsomaPosePerfContract::evalFk(uSkel, UnorderedN, root, samples.data(), got.data());
    }
    if(kCanCountAllocs)
      require(allocs == 0 && bytes == 0, "SIMD evalFk(unordered) must perform 0 heap allocs");
    scalarEvalFk(uSkel, UnorderedN, root, samples.data(), ref.data());
    for(size_t i = 0; i < UnorderedN; ++i)
      checkMatricesNear(got[i], ref[i], 1e-4f, "SIMD evalFk(unordered) parity");
  }

  // C) Non-affine worldPos must fall back cleanly to full matrix multiplication
  {
    Tempest::Matrix4x4 nonAffine = makeOffset(10.f, 20.f, 30.f, 15.f);
    nonAffine.set(0, 3, 0.002f);
    nonAffine.set(3, 3, 1.25f);
    require(!isAffineMat(nonAffine), "test matrix must be non-affine");

    std::vector<Tempest::Matrix4x4> got(n), ref(n);
    XsomaPosePerfContract::evalFk(sk, n, nonAffine, samples.data(), got.data());
    scalarEvalFk(sk, n, nonAffine, samples.data(), ref.data());
    for(size_t i = 0; i < n; ++i)
      require(matricesExact(got[i], ref[i]), "evalFk(non-affine worldPos) must match scalar fallback bit-for-bit");
  }
  }

// ============================================================================
// 6. Paired A/B/B/A Microbenchmarks (synthetic 110-bone X-SOMA rig)
// ============================================================================
struct BenchStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  };

BenchStats summarizeUs(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  const size_t p50 = n / 2;
  const size_t p95 = std::min(n - 1, (n * 95) / 100);
  return BenchStats{samples[p50], samples[p95]};
  }

template <class FnA, class FnB>
void runAbbaBench(const char* name, int trials, int itersPerTrial, FnA&& runBefore, FnB&& runAfter) {
  // Warmup
  runBefore(itersPerTrial / 4);
  runAfter(itersPerTrial / 4);

  std::vector<double> beforeUs, afterUs;
  beforeUs.reserve(size_t(trials));
  afterUs.reserve(size_t(trials));

  using Clock = std::chrono::steady_clock;
  for(int t = 0; t < trials; ++t) {
    const bool aFirst = ((t & 1) == 0);
    auto measure = [&](auto&& fn, std::vector<double>& dst) {
      const auto t0 = Clock::now();
      fn(itersPerTrial);
      const auto t1 = Clock::now();
      const double totalUs = std::chrono::duration<double, std::micro>(t1 - t0).count();
      dst.push_back(totalUs / double(itersPerTrial));
      };
    if(aFirst) {
      measure(runBefore, beforeUs);
      measure(runAfter, afterUs);
      } else {
      measure(runAfter, afterUs);
      measure(runBefore, beforeUs);
      }
    }

  const BenchStats b = summarizeUs(beforeUs);
  const BenchStats a = summarizeUs(afterUs);
  const double speedup = (a.medianUs > 1e-9) ? (b.medianUs / a.medianUs) : 0.0;
  std::printf("BENCH %-34s | before p50=%7.2f us p95=%7.2f us | after p50=%7.2f us p95=%7.2f us | speedup=%5.2fx\n",
              name, b.medianUs, b.p95Us, a.medianUs, a.p95Us, speedup);
  }

void runBenchmarks() {
  EnableIkGuard ikGuard;
  const RigContext ctx(false);
  primeSkeletonCaches(ctx);

  const ClipBundle denseMove = makeXsomaClipAllBones(
      ctx.rigSkel(), "BENCH_DENSE_MOVE", 120, 25.f, true, 0.35f, true, false);
  const ClipBundle sparseMove = makeXsomaClipAllBones(
      ctx.rigSkel(), "BENCH_SPARSE_MOVE", 20, 10.f, true, 0.35f, true, false);

  const std::filesystem::path tmpBankPath =
      std::filesystem::temp_directory_path() /
      ("gothic_xsoma_perf_bench_" + std::to_string(uint64_t(reinterpret_cast<uintptr_t>(&ctx))) + ".parkourclips");
  TempFileGuard bankGuard(tmpBankPath);
  writeSyntheticParkourBank(tmpBankPath, 24);
  MotionMatchBank bank;
  require(bank.load(tmpBankPath), "bench bank load");
  MotionMatcher matcherB, matcherA;
  require(matcherB.bind(&bank, ctx.rigSkel()) && matcherA.bind(&bank, ctx.rigSkel()), "bench matcher bind");
  MotionMatchQuery q{};
  q.desiredVelCmS = {0.f, 150.f};
  const auto stepSteady = matcherB.step(1.f / 60.f, q, true);
  (void)matcherA.step(1.f / 60.f, q, true);

  const Tempest::Matrix4x4 wPos = makeOffset(150.f, 0.f, -80.f, 25.f);
  std::vector<Tempest::Matrix4x4> pal(110);

  // 1) Steady dense moving clip (120 frames, 110 bones) + FootIk + flush + render palette
  {
    BaselinePreHotpathXsomaPose b;
    XsomaPose                   a;
    b.bind(ctx.renderRig.get(), &ctx.srcSkel);
    a.bind(ctx.renderRig.get(), &ctx.srcSkel);
    uint64_t tickB = 1000, tickA = 1000;
    for(int w = 0; w < 20; ++w) {
      b.evaluateXsomaClip(denseMove.seq, *denseMove.clip, uint64_t(w * 16), w == 0, tickB += 16, wPos, 1);
      b.flushSkeleton();
      a.evaluateXsomaClip(denseMove.seq, *denseMove.clip, uint64_t(w * 16), w == 0, tickA += 16, wPos, 1);
      a.flushSkeleton();
      }
    const auto fi = makeFootIkInput(0.f);
    runAbbaBench(
        "steady_clip_120f_ik_flush_110", 12, 200,
        [&](int n) {
          for(int i = 0; i < n; ++i) {
            tickB += 16;
            b.evaluateXsomaClip(denseMove.seq, *denseMove.clip, uint64_t((i * 16) % 4800), false, tickB, wPos, 1);
            b.prepareFootIkCapture();
            b.updateFootIk(fi);
            b.flushSkeleton();
            (void)b.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
            }
          doNotOptimize(pal[0]);
          },
        [&](int n) {
          for(int i = 0; i < n; ++i) {
            tickA += 16;
            a.evaluateXsomaClip(denseMove.seq, *denseMove.clip, uint64_t((i * 16) % 4800), false, tickA, wPos, 1);
            a.prepareFootIkCapture();
            a.updateFootIk(fi);
            a.flushSkeleton();
            (void)a.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
            }
          doNotOptimize(pal[0]);
          });
  }

  // 2) Steady MotionMatch + FootIk + flush + render palette (110 bones)
  {
    BaselinePreHotpathXsomaPose b;
    XsomaPose                   a;
    b.bind(ctx.renderRig.get(), &ctx.srcSkel);
    a.bind(ctx.renderRig.get(), &ctx.srcSkel);
    uint64_t tickB = 1000, tickA = 1000;
    MotionMatcher::StepResult st = stepSteady;
    st.switched = false;
    for(int w = 0; w < 20; ++w) {
      b.evaluateMotionMatch(matcherB, w == 0 ? stepSteady : st, tickB += 16, wPos);
      b.flushSkeleton();
      a.evaluateMotionMatch(matcherA, w == 0 ? stepSteady : st, tickA += 16, wPos);
      a.flushSkeleton();
      }
    const auto fi = makeFootIkInput(0.f);
    runAbbaBench(
        "steady_motionmatch_ik_flush_110", 12, 200,
        [&](int n) {
          for(int i = 0; i < n; ++i) {
            tickB += 16;
            b.evaluateMotionMatch(matcherB, st, tickB, wPos);
            b.prepareFootIkCapture();
            b.updateFootIk(fi);
            b.flushSkeleton();
            (void)b.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
            }
          doNotOptimize(pal[0]);
          },
        [&](int n) {
          for(int i = 0; i < n; ++i) {
            tickA += 16;
            a.evaluateMotionMatch(matcherA, st, tickA, wPos);
            a.prepareFootIkCapture();
            a.updateFootIk(fi);
            a.flushSkeleton();
            (void)a.fillRenderPalette(pal.data(), pal.size(), RenderRig::Hands{});
            }
          doNotOptimize(pal[0]);
          });
  }

  // 3) Steady sparse smooth clip + flush (110 bones)
  {
    BaselinePreHotpathXsomaPose b;
    XsomaPose                   a;
    b.bind(ctx.renderRig.get(), &ctx.srcSkel);
    a.bind(ctx.renderRig.get(), &ctx.srcSkel);
    uint64_t tickB = 1000, tickA = 1000;
    for(int w = 0; w < 20; ++w) {
      b.evaluateXsomaClip(sparseMove.seq, *sparseMove.clip, uint64_t(w * 25), w == 0, tickB += 16, wPos, 1);
      b.flushSkeleton();
      a.evaluateXsomaClip(sparseMove.seq, *sparseMove.clip, uint64_t(w * 25), w == 0, tickA += 16, wPos, 1);
      a.flushSkeleton();
      }
    runAbbaBench(
        "steady_sparse_smooth_flush_110", 12, 200,
        [&](int n) {
          for(int i = 0; i < n; ++i) {
            tickB += 16;
            b.evaluateXsomaClip(sparseMove.seq, *sparseMove.clip, uint64_t((i * 23) % 1900), false, tickB, wPos, 1);
            b.flushSkeleton();
            }
          doNotOptimize(b.bone(0));
          },
        [&](int n) {
          for(int i = 0; i < n; ++i) {
            tickA += 16;
            a.evaluateXsomaClip(sparseMove.seq, *sparseMove.clip, uint64_t((i * 23) % 1900), false, tickA, wPos, 1);
            a.flushSkeleton();
            }
          doNotOptimize(a.bone(0));
          });
  }

  // 4) decomposeWorldToLocal (110 bones)
  {
    const Skeleton& sk = ctx.rigSkel();
    std::vector<Tempest::Matrix4x4> worldTr(sk.nodes.size());
    for(size_t i = 0; i < sk.nodes.size(); ++i) {
      const size_t p = sk.nodes[i].parent;
      worldTr[i] = (p < sk.nodes.size() ? worldTr[p] : wPos) * sk.nodes[i].tr;
      }
    std::vector<asset::AnimationSample> out(sk.nodes.size());
    runAbbaBench(
        "decompose_world_to_local_110", 12, 300,
        [&](int n) {
          for(int i = 0; i < n; ++i)
            baselineDecomposeWorldToLocal(sk, wPos, worldTr.data(), worldTr.size(), out.data());
          doNotOptimize(out[0]);
          },
        [&](int n) {
          for(int i = 0; i < n; ++i)
            XsomaPose::decomposeWorldToLocal(sk, wPos, worldTr.data(), worldTr.size(), out.data());
          doNotOptimize(out[0]);
          });
  }

  XsomaPose cold;
  cold.bind(ctx.renderRig.get(), &ctx.srcSkel);
  std::printf("MEMORY sizeof(XsomaPose)=%zu B (was %zu B, delta=%+zd B) | cold 110/31 BoneSlab=%zu B (was 24544 B, delta=%+zd B)\n",
              sizeof(XsomaPose), sizeof(BaselinePreHotpathXsomaPose),
              ptrdiff_t(sizeof(XsomaPose)) - ptrdiff_t(sizeof(BaselinePreHotpathXsomaPose)),
              cold.boneSlabBytes(), ptrdiff_t(cold.boneSlabBytes()) - ptrdiff_t(24544));
  std::printf("Scope note: timings measure synthetic 110-node X-SOMA + 31-node HUMANS headless CPU paths only "
              "(not full renderer/world frame time).\n");
  }

} // namespace

int main() {
  testBoneSlabTrimAndLazyPrevPostIk();
  testDecomposeWorldToLocalParity();
  testGazeStartsFromTheHead();
  testLazyPrevPostIkAndRebuildSkipParity();
  testSharedSkeletonDataAndLazyBoxes();
  testSimdEvalFkNumericalParity();
  runBenchmarks();
  std::printf("PASS: gothic-xsoma-pose-perf-contract\n");
  return 0;
  }
