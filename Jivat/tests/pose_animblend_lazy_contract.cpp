#include "asset/modeltypes.h"
#include "graphics/mesh/animblend.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/animsample.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "savearchive.h"

#include <Tempest/Matrix4x4>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<AnimBlend> && std::is_copy_assignable_v<AnimBlend>,
              "AnimBlend must preserve copy semantics");
static_assert(std::is_nothrow_move_constructible_v<AnimBlend> && std::is_nothrow_move_assignable_v<AnimBlend>,
              "AnimBlend must preserve nothrow move semantics");
static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must preserve nothrow move semantics");
static_assert(sizeof(Pose) <= 2048, "sizeof(Pose) must stay <= 2048 B with BlendPtr");
static_assert(sizeof(AnimBlend) <= 312, "sizeof(AnimBlend) must stay <= 312 B with BlendSlab");
static_assert(sizeof(XsomaPose) <= 3072, "sizeof(XsomaPose) must stay <= 3072 B");

struct AnimBlendLazyContract final {
  static size_t driverSize() noexcept { return sizeof(AnimBlend::Driver); }
  static size_t prevDriverSize() noexcept { return sizeof(AnimBlend::PrevDriver); }
  static size_t sampleSize() noexcept { return sizeof(AnimBlend::Sample); }
  static size_t offsetSize() noexcept { return sizeof(AnimBlend::Offset); }
  static size_t switchSize() noexcept { return sizeof(AnimBlend::Switch); }
  static size_t curveSize() noexcept { return sizeof(AnimBlend::Curve); }
  static size_t blendSlabSize() noexcept { return sizeof(AnimBlend::BlendSlab); }
  static size_t blendSlabAlign() noexcept { return AnimBlend::BlendSlab::Align; }
  static const void* storagePtr(const AnimBlend& b) noexcept { return b.slab.storage; }
  static const void* curPtr(const AnimBlend& b) noexcept { return b.slab.cur; }
  static const void* drvPtr(const AnimBlend& b) noexcept { return b.slab.drv; }
  static const void* lastPtr(const AnimBlend& b) noexcept { return b.slab.last; }
  static size_t slabCapacity(const AnimBlend& b) noexcept { return b.slab.capacity; }
  static bool logFlag(const AnimBlend& b) noexcept { return b.log; }
  static bool weaponBodyFlag(const AnimBlend& b) noexcept { return b.weaponBody; }
  static const Animation::Sequence* steadySeq(const AnimBlend& b) noexcept { return b.steadySeq; }
  static const Animation::Sequence* easeSeq(const AnimBlend& b) noexcept { return b.easeSeq; }
  };

class PoseAnimBlendLazyContract final {
  public:
    static size_t blendPtrBytes() noexcept { return sizeof(Pose::BlendPtr); }
    static Pose makeOriginReplay(const Pose& src) { return Pose(src, Pose::OriginReplayTag{}); }
    static void copyOriginReplay(Pose& dst, const Pose& src) { dst.copyOriginReplayFrom(src); }
    static bool blendFlagLog(const Pose& p) noexcept { return p.blend.log; }
    static bool blendFlagWeaponBody(const Pose& p) noexcept { return p.blend.weaponBody; }
    static const AnimBlend* rawBlendPtr(const Pose& p) noexcept { return p.blend.get(); }
    static void forcePrepareBlend(Pose& p) { (void)p.ensureBlend(); }
    static const asset::AnimationSample* rawSamples(const Pose& p) noexcept { return p.bones.raw; }
    static asset::AnimationSample* baseSamplesMutable(Pose& p) noexcept { return p.bones.base; }
    static bool updateFrameNoBlend(Pose& p, const Animation::Sequence& s, uint64_t sOrigin, uint64_t now) {
      return p.updateFrame(s, BS_NONE, sOrigin, sOrigin, now, true);
      }
    static void buildSkeleton(Pose& p) { p.mkSkeleton(p.pos); }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN 1
#endif
#if !defined(GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN)
#  define GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN == 0);

#if !GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN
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

#if !GOTHIC_POSE_ANIMBLEND_LAZY_HAS_ASAN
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

constexpr double kPiD = 3.14159265358979323846;
constexpr float  kPi  = float(kPiD);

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

struct AnimBlendModeGuard final {
  bool prevEnabled;

  explicit AnimBlendModeGuard(bool enable) noexcept
    : prevEnabled(AnimBlend::isEnabled()) {
    AnimBlend::setEnabled(enable);
    }

  ~AnimBlendModeGuard() {
    AnimBlend::setEnabled(prevEnabled);
    }

  AnimBlendModeGuard(const AnimBlendModeGuard&)            = delete;
  AnimBlendModeGuard& operator=(const AnimBlendModeGuard&) = delete;
  };

// ============================================================================
// Faithful pre-PR BaselineInlineAnimBlend oracle (origin/main fb9f10a3cd)
// ============================================================================

namespace baseline_math {

using Quat = asset::Quat;

constexpr uint64_t MaxGap        = 250;
constexpr float    MaxSpeed      = 3000.f;
constexpr float    MaxTurn       = 40.f;
constexpr float    MinAngle      = 1e-4f;
constexpr float    MinMove       = 0.01f;
constexpr float    MaxTurnOffset = 170.f * 3.14159265358979323846f / 180.f;
constexpr float    OutPerSpeed   = 0.135f;
constexpr float    SidePeak      = 0.197f;

inline Tempest::Vec3 vec(const asset::Vec3& v) {
  return Tempest::Vec3(v.x, v.y, v.z);
  }

inline asset::Vec3 vec(const Tempest::Vec3& v) {
  return asset::Vec3(v.x, v.y, v.z);
  }

inline float dot(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
  }

inline Tempest::Vec3 clampLength(const Tempest::Vec3& v, float max) {
  const float l = v.length();
  return l > max ? v * (max / l) : v;
  }

inline Quat mul(const Quat& a, const Quat& b) {
  return Quat(a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
              a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
              a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
              a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w);
  }

inline Quat conj(const Quat& q) {
  return Quat(q.w, -q.x, -q.y, -q.z);
  }

inline Quat normalize(const Quat& q) {
  const float l = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  return l > 0 ? Quat(q.w / l, q.x / l, q.y / l, q.z / l) : Quat(1, 0, 0, 0);
  }

inline Tempest::Vec3 rotVec(Quat q) {
  if(q.w < 0)
    q = Quat(-q.w, -q.x, -q.y, -q.z);
  const float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
  if(s < 1e-6f)
    return Tempest::Vec3(q.x, q.y, q.z) * 2.f;
  const float angle = 2.f * std::atan2(s, q.w);
  return Tempest::Vec3(q.x, q.y, q.z) * (angle / s);
  }

inline Quat fromRotVec(const Tempest::Vec3& v) {
  const float angle = v.length();
  if(angle < 1e-6f)
    return normalize(Quat(1.f, v.x * 0.5f, v.y * 0.5f, v.z * 0.5f));
  const float s = std::sin(angle * 0.5f) / angle;
  return Quat(std::cos(angle * 0.5f), v.x * s, v.y * s, v.z * s);
  }

inline Tempest::Vec3 rotate(const Quat& q, const Tempest::Vec3& v) {
  const Quat r = mul(mul(q, Quat(0, v.x, v.y, v.z)), conj(q));
  return Tempest::Vec3(r.x, r.y, r.z);
  }

} // namespace baseline_math

class BaselineInlineAnimBlend final {
  public:
    using Sample = asset::AnimationSample;
    static constexpr uint64_t UseSeqBlend = std::numeric_limits<uint64_t>::max();

    void setLog(bool l) { log = l; }
    void setWeaponBody(bool w) { weaponBody = w; }
    void easeOut(const Animation::Sequence* seq) { easeSeq = seq; steadySeq = nullptr; }

    bool isSteadySingleLayer(const Animation::Sequence* seq, uint64_t sAnim, uint64_t now) const {
      return steadySeq != nullptr && steadySeq == seq && steadyOrigin == sAnim &&
             !dirtyDrivers && activeOffsets == 0 && external.empty() && !externalDriven &&
             easeSeq == nullptr && now >= outTime;
      }

    void markSteadySingleLayer(const Animation::Sequence* seq, uint64_t sAnim) {
      if(seq != nullptr && !dirtyDrivers && activeOffsets == 0 && external.empty() &&
         !externalDriven && easeSeq == nullptr) {
        steadySeq    = seq;
        steadyOrigin = sAnim;
        } else {
        steadySeq    = nullptr;
        }
      }

    void clearSteadySingleLayer() { steadySeq = nullptr; }

    void rebindSequence(const Animation::Sequence* from, const Animation::Sequence* to) noexcept {
      if(from == nullptr || from == to)
        return;
      for(auto& c : cur)
        if(c.seq == from)
          c.seq = to;
      for(auto& d : drv)
        if(d.seq == from)
          d.seq = to;
      if(steadySeq == from)
        steadySeq = to;
      if(easeSeq == from)
        easeSeq = to;
      }

    void reset(size_t numBones) {
      cur.assign(numBones, Driver());
      drv.assign(numBones, PrevDriver());
      off.assign(numBones, Offset());
      last.assign(numBones, Sample());
      pend.clear();
      outTime  = 0;
      lastTime = 0;
      activeOffsets = 0;
      drivenCount   = 0;
      for(auto& w : drivenMask)
        w = 0;
      steadySeq     = nullptr;
      steadyOrigin  = 0;
      dirtyDrivers  = false;
      easeSeq  = nullptr;
      external.clear();
      externalPrevious.clear();
      externalPreviousTime = 0;
      externalDriven = false;
      externalFade = Curve();
      externalStart = 0;
      externalClockPending = false;
      }

    void drive(size_t bone, const Animation::Sequence& seq, uint64_t sAnim,
               const Sample& a, const Sample& b, float fpsRate,
               const Sample* before = nullptr, const Sample* after = nullptr, float t = 0, bool smooth = false,
               uint64_t blendInOverrideMs = UseSeqBlend, uint64_t blendOutOverrideMs = UseSeqBlend) {
      auto& d = cur[bone];
      const auto& p = drv[bone];
      if(d.seq == &seq && d.sAnim == sAnim && p.seq == &seq && p.sAnim == sAnim && !externalDriven)
        return;
      if(d.seq == nullptr) {
        ++drivenCount;
        if(bone < 256)
          drivenMask[bone >> 6] |= (uint64_t(1) << (bone & 63));
        }
      if(p.seq != &seq || p.sAnim != sAnim)
        dirtyDrivers = true;
      steadySeq = nullptr;
      d.seq    = &seq;
      d.sAnim  = sAnim;
      d.in     = (blendInOverrideMs  != UseSeqBlend) ? blendInOverrideMs  : seq.blendIn;
      d.out    = (blendOutOverrideMs != UseSeqBlend) ? blendOutOverrideMs : seq.blendOut;
      d.a      = &a;
      d.b      = &b;
      d.rate   = fpsRate;
      d.before = before;
      d.after  = after;
      d.t      = t;
      d.smooth = smooth;
      }

    void transitionFrom(const Sample* shown, size_t numBones, uint64_t now,
                        const Sample* previous = nullptr, uint64_t previousTime = 0) {
      numBones = std::min(numBones, cur.size());
      external.assign(shown, shown + numBones);
      externalPrevious.clear();
      externalPreviousTime = 0;
      if(previous != nullptr && previousTime < now && now - previousTime <= baseline_math::MaxGap) {
        externalPrevious.assign(previous, previous + numBones);
        externalPreviousTime = previousTime;
        }
      for(auto& o : off)
        o = Offset();
      activeOffsets = 0;
      steadySeq = nullptr;
      pend.clear();
      outTime = now;
      lastTime = 0;
      externalDriven = true;
      externalFade = Curve();
      externalStart = now;
      externalClockPending = true;
      }

    void setExternalTarget(const Sample* current, const Sample* next, size_t numBones, float rate) {
      if(current == nullptr || next == nullptr || !std::isfinite(rate) || rate <= 0)
        return;
      for(size_t i = 0; i < std::min(numBones, cur.size()); ++i) {
        cur[i].a      = current + i;
        cur[i].b      = next + i;
        cur[i].rate   = rate;
        cur[i].smooth = false;
        }
      }

    float externalWeight(uint64_t now) const {
      if(!externalDriven)
        return 0.f;
      if(externalClockPending || now <= externalStart)
        return 1.f;
      return std::clamp(externalFade.at(float(now - externalStart) * 0.001f), 0.f, 1.f);
      }

    void saveExternal(SaveArchive& fout) const {
      fout.write(uint32_t(off.size()), outTime, lastTime, externalStart, externalClockPending);
      auto curve = [&](const Curve& c) {
        fout.write(c.t1, c.x0, c.v0, c.a0, c.A, c.B, c.C);
        };
      curve(externalFade);
      for(size_t i = 0; i < off.size(); ++i) {
        const auto& o = off[i];
        fout.write(o.active, o.start, o.end, o.fade, o.from, o.fadeTime);
        curve(o.rot); curve(o.rotSide); curve(o.pos); curve(o.posSide);
        fout.write(o.axis, o.axisSide, o.dir, o.dirSide, last[i]);
        }
      fout.write(uint32_t(external.size()));
      for(const auto& i : external)
        fout.write(i);
      fout.write(externalPreviousTime, uint32_t(externalPrevious.size()));
      for(const auto& i : externalPrevious)
        fout.write(i);
      }

    void loadExternal(SaveArchive& fin, size_t expectedBones, bool hasVelocityState = true) {
      uint32_t count = 0;
      fin.read(count);
      if(count != expectedBones || count == 0)
        throw std::runtime_error("Ragdoll blend skeleton mismatch");
      reset(count);
      fin.read(outTime, lastTime, externalStart, externalClockPending);
      auto finite = [](const auto& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        };
      auto sample = [&](const Sample& s, bool unused = false) {
        const double q = double(s.rotation.w) * s.rotation.w + double(s.rotation.x) * s.rotation.x +
                         double(s.rotation.y) * s.rotation.y + double(s.rotation.z) * s.rotation.z;
        return finite(s.position) && std::abs(s.position.x) <= 1.e8f && std::abs(s.position.y) <= 1.e8f &&
               std::abs(s.position.z) <= 1.e8f && std::isfinite(s.rotation.w) && finite(s.rotation) &&
               (std::abs(q - 1.) <= .001 || (unused && q == 0.));
        };
      auto curve = [&](Curve& c, float maxOffset, float maxVelocity, double intervalBound) {
        fin.read(c.t1, c.x0, c.v0, c.a0, c.A, c.B, c.C);
        if(!std::isfinite(c.t1) || c.t1 < 0 || c.t1 > 600 || !std::isfinite(c.x0) ||
           !std::isfinite(c.v0) || !std::isfinite(c.a0) || !std::isfinite(c.A) ||
           !std::isfinite(c.B) || !std::isfinite(c.C) || c.x0 < 0 || c.x0 > maxOffset ||
           std::abs(c.v0) > maxVelocity || (c.t1 > 0 && c.t1 <= 1.e-4f))
          throw std::runtime_error("Invalid ragdoll blend curve");
        Curve expected;
        expected.init(c.x0, c.v0, c.t1, std::max(c.v0, 0.f));
        auto equal = [](float a, float b) {
          return std::abs(double(a) - b) <= 32. * std::numeric_limits<float>::epsilon() *
                 std::max({1.e-12, std::abs(double(a)), std::abs(double(b))});
          };
        if(!equal(c.t1, expected.t1) || !equal(c.a0, expected.a0) || !equal(c.A, expected.A) ||
           !equal(c.B, expected.B) || !equal(c.C, expected.C))
          throw std::runtime_error("Noncanonical ragdoll blend curve");
        const double t = c.t1, t2 = t * t, t3 = t2 * t, t4 = t3 * t, t5 = t4 * t;
        const double bound = std::abs(double(c.x0)) + std::abs(double(c.v0)) * t +
                             .5 * std::abs(double(c.a0)) * t2 + std::abs(double(c.C)) * t3 +
                             std::abs(double(c.B)) * t4 + std::abs(double(c.A)) * t5;
        if(!std::isfinite(bound) || bound > intervalBound)
          throw std::runtime_error("Unbounded ragdoll blend curve");
        };
      curve(externalFade, 1.f, 0.f, 100.);
      if(lastTime > outTime || (!externalClockPending && externalStart > outTime) ||
         (externalClockPending && (externalFade.t1 != 0 || externalFade.x0 != 0)) ||
         (!externalClockPending && externalFade.t1 > 0 && externalFade.x0 != 1.f))
        throw std::runtime_error("Invalid ragdoll blend clock");
      auto direction = [&](const Tempest::Vec3& v, const Curve& c) {
        const double n = double(v.x) * v.x + double(v.y) * v.y + double(v.z) * v.z;
        return finite(v) && (std::abs(n - 1.) <= .001 || (c.t1 == 0 && n == 0.));
        };
      for(size_t i = 0; i < count; ++i) {
        auto& o = off[i];
        fin.read(o.active, o.start, o.end, o.fade, o.from, o.fadeTime);
        curve(o.rot, kPi + .001f, 2.f * baseline_math::MaxTurn + .01f, 1024.);
        curve(o.rotSide, 0.f, 2.f * baseline_math::MaxTurn + .01f, 1024.);
        curve(o.pos, 2.e8f, 2.f * baseline_math::MaxSpeed + 1.f, 1.e12);
        curve(o.posSide, 0.f, 2.f * baseline_math::MaxSpeed + 1.f, 1.e12);
        fin.read(o.axis, o.axisSide, o.dir, o.dirSide, last[i]);
        if(!std::isfinite(o.end) || o.end < 0 || o.end > 600 || !std::isfinite(o.fadeTime) ||
           o.fadeTime != 0 || o.fade || !sample(o.from, true) || !sample(last[i], externalClockPending) ||
           !direction(o.axis, o.rot) || !direction(o.axisSide, o.rotSide) ||
           !direction(o.dir, o.pos) || !direction(o.dirSide, o.posSide) || o.start > outTime ||
           o.end != std::max({o.rot.t1, o.rotSide.t1, o.pos.t1, o.posSide.t1}) || (o.active && o.end == 0))
          throw std::runtime_error("Invalid ragdoll blend offset");
        if(o.active)
          ++activeOffsets;
        }
      uint32_t pending = 0;
      fin.read(pending);
      if(pending != 0 && pending != count)
        throw std::runtime_error("Invalid pending ragdoll blend pose");
      if(externalClockPending != (pending != 0))
        throw std::runtime_error("Inconsistent pending ragdoll blend clock");
      external.resize(pending);
      for(auto& i : external) {
        fin.read(i);
        if(!sample(i))
          throw std::runtime_error("Invalid ragdoll blend sample");
        }
      if(hasVelocityState) {
        uint32_t previousCount = 0;
        fin.read(externalPreviousTime, previousCount);
        if(previousCount != 0 && (previousCount != count || pending != count || externalPreviousTime >= outTime ||
                                  outTime - externalPreviousTime > baseline_math::MaxGap))
          throw std::runtime_error("Invalid previous ragdoll blend pose");
        if(previousCount == 0 && externalPreviousTime != 0)
          throw std::runtime_error("Invalid previous ragdoll blend time");
        externalPrevious.resize(previousCount);
        for(auto& i : externalPrevious) {
          fin.read(i);
          if(!sample(i))
            throw std::runtime_error("Invalid previous ragdoll blend sample");
          }
        }
      externalDriven = true;
      }

    bool apply(const Sample* raw, Sample* out, size_t numBones, uint64_t now) {
      using namespace baseline_math;
      numBones = std::min(numBones, cur.size());
      if(!dirtyDrivers && activeOffsets == 0 && external.empty() && !externalDriven && now >= outTime) {
        const bool next = (now != outTime);
        if(next)
          easeSeq = nullptr;
        if(drivenCount == cur.size() && numBones == cur.size()) {
          if(next)
            std::copy_n(out, numBones, last.data());
          std::copy_n(raw, numBones, out);
          } else if(numBones <= 256) {
          const size_t words = (numBones + 63) >> 6;
          for(size_t w = 0; w < words; ++w) {
            uint64_t bits = drivenMask[w];
            if(w + 1 == words && (numBones & 63) != 0)
              bits &= (uint64_t(1) << (numBones & 63)) - 1;
            while(bits != 0) {
              const size_t i = (w << 6) + size_t(std::countr_zero(bits));
              bits &= bits - 1;
              if(next)
                last[i] = out[i];
              out[i] = raw[i];
              }
            }
          } else {
          for(size_t i = 0; i < numBones; ++i) {
            if(cur[i].seq == nullptr)
              continue;
            if(next)
              last[i] = out[i];
            out[i] = raw[i];
            }
          }
        if(next) {
          lastTime = outTime;
          outTime  = now;
          }
        return false;
        }

      if(now < outTime) {
        for(auto& o : off)
          o.active = false;
        activeOffsets = 0;
        outTime  = 0;
        lastTime = 0;
        }

      const bool  next    = (now != outTime);
      const float dtShown = (lastTime > 0 && outTime > lastTime && outTime - lastTime <= MaxGap)
                            ? float(outTime - lastTime) * 0.001f : 0.f;
      const float dtNow   = (outTime > 0 && next) ? float(std::min(now - outTime, MaxGap)) * 0.001f : 0.f;

      if(!external.empty()) {
        for(size_t i = 0; i < std::min(numBones, external.size()); ++i) {
          out[i] = external[i];
          const bool known = externalPrevious.size() == external.size() && externalPreviousTime < outTime &&
                             outTime - externalPreviousTime <= MaxGap;
          last[i] = known ? externalPrevious[i] : external[i];
          const float dt = known ? float(outTime - externalPreviousTime) * .001f : 0.f;
          prepare(i, raw[i], external[i], dt, 0.f);
          started++;
          }
        external.clear();
        externalPrevious.clear();
        externalPreviousTime = 0;
        }

      const bool enabled = AnimBlend::isEnabled();
      for(size_t i = 0; i < numBones; ++i) {
        const Driver&     c = cur[i];
        const PrevDriver& d = drv[i];
        if(c.seq == nullptr || d.seq == nullptr || (c.seq == d.seq && c.sAnim == d.sAnim))
          continue;
        started++;
        if(enabled) {
          prepare(i, raw[i], out[i], dtShown, dtNow);
          continue;
          }
        Offset& o  = off[i];
        if(o.active)
          --activeOffsets;
        o          = Offset();
        o.fade     = true;
        o.from     = out[i];
        o.start    = now;
        o.fadeTime = float(std::max(c.in, c.out)) * 0.001f;
        o.active   = o.fadeTime > 0;
        if(o.active)
          ++activeOffsets;
        lastBlend  = std::max(lastBlend, o.fadeTime);
        }
      if(!pend.empty())
        begin(now);
      if(next)
        easeSeq = nullptr;

      bool blending = externalDriven && externalWeight(now) > 0.f;
      for(size_t i = 0; i < numBones; ++i) {
        const Driver& c = cur[i];
        if(c.seq == nullptr && !externalDriven)
          continue;
        PrevDriver& d    = drv[i];
        const bool fresh = (d.seq == nullptr);
        d.seq   = c.seq;
        d.sAnim = c.sAnim;
        d.out   = c.out;

        Sample  res = raw[i];
        Offset& o   = off[i];
        if(o.active && o.fade) {
          const float t = float(now - o.start) * 0.001f;
          if(t >= o.fadeTime) {
            o.active = false;
            --activeOffsets;
            } else {
            res      = mix(o.from, raw[i], t / o.fadeTime);
            blending = true;
            }
          }
        else if(o.active) {
          const float t = float(now - o.start) * 0.001f;
          if(t >= o.end) {
            o.active = false;
            --activeOffsets;
            } else {
            if(t < o.rot.t1 || t < o.rotSide.t1)
              res.rotation = normalize(mul(fromRotVec(o.axis * o.rot.at(t) + o.axisSide * o.rotSide.at(t)), raw[i].rotation));
            if(t < o.pos.t1 || t < o.posSide.t1)
              res.position = vec(vec(raw[i].position) + o.dir * o.pos.at(t) + o.dirSide * o.posSide.at(t));
            blending = true;
            }
          }
        if(next)
          last[i] = fresh ? res : out[i];
        out[i] = res;
        }

      if(numBones == cur.size())
        dirtyDrivers = false;
      if(next) {
        lastTime = outTime;
        outTime  = now;
        }
      return blending;
      }

    void probe(AnimBlend::Probe& p) {
      p.valid   = !cur.empty();
      p.active  = 0;
      p.angle   = 0;
      p.started = started;
      p.time    = lastBlend;
      started   = 0;
      lastBlend = 0;
      const float t = float(outTime) * 0.001f;
      for(auto& o : off) {
        if(!o.active || o.fade)
          continue;
        p.active++;
        p.angle = std::max(p.angle, o.rot.at(t - float(o.start) * 0.001f) * 180.f / kPi);
        }
      }

  private:
    struct Driver final {
      const Animation::Sequence* seq   = nullptr;
      uint64_t                   sAnim = 0;
      uint64_t                   in    = 0;
      uint64_t                   out   = 0;
      const Sample*              a     = nullptr;
      const Sample*              b     = nullptr;
      float                      rate  = 0;
      const Sample*              before = nullptr;
      const Sample*              after  = nullptr;
      float                      t      = 0;
      bool                       smooth = false;
      };

    struct PrevDriver final {
      const Animation::Sequence* seq   = nullptr;
      uint64_t                   sAnim = 0;
      uint64_t                   out   = 0;
      };

    struct Curve final {
      float t1 = 0, x0 = 0, v0 = 0, a0 = 0, A = 0, B = 0, C = 0;
      void init(float x, float v, float t, float vMax) {
        x0 = x;
        t1 = t;
        v0 = std::min(v, vMax);
        if(v0 < -1e-4f)
          t1 = std::min(t1, -5.f * x0 / v0);
        if(t1 <= 1e-4f || (x0 <= 0 && v0 <= 0)) {
          t1 = 0;
          return;
          }
        const float t2 = t1 * t1, t3 = t2 * t1, t4 = t3 * t1, t5 = t4 * t1;
        a0 = std::max((-8.f * v0 * t1 - 20.f * x0) / t2, 0.f);
        A  = -(a0 * t2 + 6.f * v0 * t1 + 12.f * x0) / (2.f * t5);
        B  =  (3.f * a0 * t2 + 16.f * v0 * t1 + 30.f * x0) / (2.f * t4);
        C  = -(3.f * a0 * t2 + 12.f * v0 * t1 + 20.f * x0) / (2.f * t3);
        }
      float at(float t) const {
        if(t >= t1)
          return 0;
        return ((((A * t + B) * t + C) * t + 0.5f * a0) * t + v0) * t + x0;
        }
      };

    struct Offset final {
      bool          active = false;
      uint64_t      start  = 0;
      float         end    = 0;
      Curve         rot, rotSide, pos, posSide;
      Tempest::Vec3 axis, axisSide, dir, dirSide;
      bool          fade   = false;
      Sample        from;
      float         fadeTime = 0;
      };

    struct Switch final {
      size_t        bone  = 0;
      Tempest::Vec3 turn, dturn, move, dmove;
      float         angle = 0, len = 0;
      float         time  = 0;
      bool          ease  = false;
      };

    void prepare(size_t i, const Sample& target, const Sample& shown, float dtShown, float dtNow) {
      using namespace baseline_math;
      const Driver&     c = cur[i];
      const PrevDriver& d = drv[i];

      Tempest::Vec3 vel, turn;
      if(dtShown > 0) {
        vel  = clampLength((vec(shown.position) - vec(last[i].position)) * (1.f / dtShown), MaxSpeed);
        turn = clampLength(rotVec(mul(shown.rotation, conj(last[i].rotation))) * (1.f / dtShown), MaxTurn);
        }
      const Tempest::Vec3 pos = vec(shown.position) + vel * dtNow;
      const Quat          rot = normalize(mul(fromRotVec(turn * dtNow), shown.rotation));

      Tempest::Vec3 tvel, tturn;
      if(c.a != nullptr && c.b != nullptr && c.rate > 0 && c.smooth) {
        static const float Step = 1.f / 32.f;
        const float  t0 = c.t + Step <= 1.f ? c.t : 1.f - Step;
        const Sample s0 = AnimSample::mix(c.before, *c.a, *c.b, c.after, t0);
        const Sample s1 = AnimSample::mix(c.before, *c.a, *c.b, c.after, t0 + Step);
        tvel  = (vec(s1.position) - vec(s0.position)) * (c.rate / Step);
        tturn = rotVec(mul(s1.rotation, conj(s0.rotation))) * (c.rate / Step);
        }
      else if(c.a != nullptr && c.b != nullptr && c.rate > 0) {
        tvel  = (vec(c.b->position) - vec(c.a->position)) * c.rate;
        tturn = rotVec(mul(c.b->rotation, conj(c.a->rotation))) * c.rate;
        if(externalDriven) {
          tvel  = clampLength(tvel, MaxSpeed);
          tturn = clampLength(tturn, MaxTurn);
          }
        }

      Quat q = normalize(mul(rot, conj(target.rotation)));
      if(q.w < 0)
        q = Quat(-q.w, -q.x, -q.y, -q.z);

      const auto& prm = AnimBlend::params();
      Switch sw;
      sw.bone  = i;
      sw.turn  = rotVec(q);
      sw.angle = sw.turn.length();
      sw.dturn = turn - rotate(q, tturn);
      sw.move  = pos - vec(target.position);
      sw.len   = sw.move.length();
      sw.dmove = vel - tvel;
      sw.time  = float(std::max(c.in, d.out)) * 0.001f * prm.scale;
      sw.ease  = easeSeq != nullptr && d.seq == easeSeq && prm.easeScale > 0;
      if(sw.ease)
        sw.time = std::max(sw.time, float(d.out) * 0.001f * prm.scale * prm.easeScale);
      pend.push_back(sw);
      }

    void begin(uint64_t now) {
      using namespace baseline_math;
      const auto& prm = AnimBlend::params();
      float time = prm.minTime, ease = prm.minTime;
      bool  blow = false, eased = false, usual = false;
      for(auto& sw : pend) {
        float& t = sw.ease ? ease : time;
        (sw.ease ? eased : usual) = true;
        t = std::max(t, sw.time);
        if(prm.turnSpeed > 0)
          t = std::max(t, 1.875f * sw.angle / prm.turnSpeed);
        if(prm.moveSpeed > 0)
          t = std::max(t, 1.875f * sw.len / prm.moveSpeed);
        const auto* seq = cur[sw.bone].seq;
        blow = blow || (weaponBody && seq != nullptr && seq->data != nullptr && seq->isAttackAnim());
        }
      time      = std::min(time, std::max(prm.maxTime, prm.minTime));
      ease      = std::min(ease, std::max(prm.easeMax, prm.minTime));
      if(weaponBody && blow) {
        time = std::min(time, prm.blowTime);
        ease = time;
        }
      lastBlend = std::max(lastBlend, std::max(usual ? time : 0.f, eased ? ease : 0.f));
      if(externalDriven && externalClockPending) {
        externalFade.init(1.f, 0.f, time, 0.f);
        externalStart = now;
        externalClockPending = false;
        }

      auto init = [&](Curve& along, Curve& across, const Tempest::Vec3& dir, Tempest::Vec3& side,
                      const Tempest::Vec3& v, float x0, float limit, float over) {
        const float va    = dot(dir, v);
        float       out   = prm.outSpeed * x0 / over;
        float       aside = prm.sideSpeed * x0 / over;
        if(limit > 0) {
          out   = std::min(out,   std::max(limit - x0, 0.f) / OutPerSpeed / over);
          aside = std::min(aside, std::sqrt(std::max(limit * limit - x0 * x0, 0.f)) / (SidePeak * over));
          }
        along.init(x0, va, over, out);
        const Tempest::Vec3 vs = v - dir * va;
        const float         s  = vs.length();
        if(s > 1e-3f * std::max(x0, 1.f)) {
          side = vs * (1.f / s);
          across.init(0, s, over, aside);
          }
        };

      for(auto& sw : pend) {
        Offset& o = off[sw.bone];
        if(o.active)
          --activeOffsets;
        o = Offset();
        o.start = now;
        const float t = sw.ease ? ease : time;
        if(sw.angle > MinAngle) {
          o.axis = sw.turn * (1.f / sw.angle);
          init(o.rot, o.rotSide, o.axis, o.axisSide, sw.dturn, sw.angle, MaxTurnOffset, t);
          }
        if(sw.len > MinMove) {
          o.dir = sw.move * (1.f / sw.len);
          init(o.pos, o.posSide, o.dir, o.dirSide, sw.dmove, sw.len, 0, t);
          }
        o.end    = std::max(std::max(o.rot.t1, o.rotSide.t1), std::max(o.pos.t1, o.posSide.t1));
        o.active = o.end > 0;
        if(o.active)
          ++activeOffsets;
        }
      pend.clear();
      }

    std::vector<Driver>     cur;
    std::vector<PrevDriver> drv;
    std::vector<Offset>     off;
    std::vector<Sample>     last;
    std::vector<Switch>     pend;
    std::vector<Sample>     external;
    std::vector<Sample>     externalPrevious;
    uint64_t                externalPreviousTime = 0;
    uint64_t                outTime  = 0;
    uint64_t                lastTime = 0;
    uint32_t                started  = 0;
    uint32_t                activeOffsets = 0;
    uint32_t                drivenCount   = 0;
    uint64_t                drivenMask[4] = {};
    const Animation::Sequence* steadySeq  = nullptr;
    uint64_t                steadyOrigin  = 0;
    bool                    dirtyDrivers  = false;
    bool                    log      = false;
    bool                    weaponBody = false;
    const Animation::Sequence* easeSeq = nullptr;
    float                   lastBlend = 0;
    bool                    externalDriven = false;
    Curve                   externalFade;
    uint64_t                externalStart = 0;
    bool                    externalClockPending = false;
  };

// Faithful proxy for pre-PR Pose with inline eager BaselineInlineAnimBlend (used for paired
// before/after benchmarks where Pose::setSkeleton eagerly reset all 4 AnimBlend vectors).
struct BaselineEagerPoseProxy final {
  Pose                    pose;
  BaselineInlineAnimBlend eagerBlend;

  void setSkeleton(const Skeleton* sk) {
    pose.setSkeleton(sk);
    const size_t n = sk != nullptr ? sk->tr.size() : 0;
    eagerBlend.setWeaponBody(sk != nullptr && sk->findNode("ZS_RIGHTHAND") < sk->nodes.size());
    eagerBlend.reset(n);
    }

  void setObjectMatrix(const Tempest::Matrix4x4& m, bool sync) {
    pose.setObjectMatrix(m, sync);
    }

  bool startAnim(const AnimationSolver& solver, const Animation::Sequence* sq,
                 uint8_t comb, BodyState bs, Pose::StartHint hint, uint64_t tickCount) {
    return pose.startAnim(solver, sq, comb, bs, hint, tickCount);
    }

  void update(uint64_t tickCount, bool /*force*/, const Animation::Sequence* seq = nullptr, uint64_t sOrigin = 0) {
    if(seq != nullptr && seq->data != nullptr && pose.boneCount() > 0) {
      const size_t n = pose.boneCount();
      const auto&  d = *seq->data;
      if(d.numFrames > 0 && !d.nodeIndex.empty()) {
        PoseAnimBlendLazyContract::updateFrameNoBlend(pose, *seq, sOrigin, tickCount);
        const auto* raw  = PoseAnimBlendLazyContract::rawSamples(pose);
        auto*       base = PoseAnimBlendLazyContract::baseSamplesMutable(pose);
        const auto* sA   = d.samples.data();
        const auto* sB   = d.samples.data() + (d.numFrames > 1 ? d.nodeIndex.size() : 0);
        for(size_t i = 0; i < std::min(n, d.nodeIndex.size()); ++i) {
          const size_t idx = d.nodeIndex[i];
          if(idx < n)
            eagerBlend.drive(idx, *seq, sOrigin, sA[i], sB[i], d.fpsRate);
          }
        if(raw != nullptr && base != nullptr)
          eagerBlend.apply(raw, base, n, tickCount);
        PoseAnimBlendLazyContract::buildSkeleton(pose);
        }
      }
    }
  };

// ============================================================================
// Synthetic Skeleton & Animation Builders
// ============================================================================

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4  out{};
  const float* d = m.data();
  for(unsigned col = 0; col < 4; ++col)
    out.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
  return out;
  }

Tempest::Matrix4x4 makeOffset(float x, float y, float z, float yawDeg = 0.f) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  if(yawDeg != 0.f)
    m.rotateOY(yawDeg);
  return m;
  }

bool samplesExact(const asset::AnimationSample& a, const asset::AnimationSample& b) {
  return std::memcmp(&a.position, &b.position, sizeof(a.position)) == 0 &&
         std::memcmp(&a.rotation, &b.rotation, sizeof(a.rotation)) == 0;
  }

bool matricesExact(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  return std::memcmp(a.data(), b.data(), 16 * sizeof(float)) == 0;
  }

bool poseTransformsExact(const Pose& a, const Pose& b) {
  if(a.boneCount() != b.boneCount())
    return false;
  for(size_t i = 0; i < a.boneCount(); ++i)
    if(!matricesExact(a.bone(i), b.bone(i)))
      return false;
  return matricesExact(a.rootNode(), b.rootNode()) && matricesExact(a.rootBone(), b.rootBone());
  }

bool blendProbesExact(const AnimBlend::Probe& a, const AnimBlend::Probe& b) {
  return a.valid == b.valid &&
         a.active == b.active &&
         a.started == b.started &&
         std::memcmp(&a.angle, &b.angle, sizeof(float)) == 0 &&
         std::memcmp(&a.time, &b.time, sizeof(float)) == 0;
  }

bool poseProbesExact(const Pose::Probe& a, const Pose::Probe& b) {
  if(a.valid != b.valid || a.skeleton != b.skeleton || a.numBones != b.numBones ||
     a.layers != b.layers || !blendProbesExact(a.blend, b.blend))
    return false;
  for(size_t i = 0; i < a.numBones; ++i)
    if(std::memcmp(&a.joint[i], &b.joint[i], sizeof(Tempest::Vec3)) != 0)
      return false;
  return true;
  }

Skeleton makeHumanoidSkeleton(size_t totalBones, std::string_view name, bool withTwist = false, bool withWeaponSlot = true) {
  asset::ModelHierarchy src{};
  auto add = [&](const char* boneName, int16_t parent, const Tempest::Matrix4x4& local) -> int16_t {
    asset::ModelHierarchyNode node{};
    node.name         = boneName;
    node.parent_index = parent;
    node.transform    = toAssetMat4(local);
    src.nodes.push_back(std::move(node));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = add("BIP01", -1, makeOffset(0.f, 0.f, 0.f));
  const int16_t pelvis = add("BIP01 PELVIS", root, makeOffset(0.f, 95.f, 0.f));
  const int16_t spine  = add("BIP01 SPINE", pelvis, makeOffset(0.f, 12.f, 0.f));
  const int16_t spine1 = add("BIP01 SPINE1", spine, makeOffset(0.f, 14.f, 0.f));
  const int16_t chest  = add("BIP01 SPINE2", spine1, makeOffset(0.f, 16.f, 0.f));
  const int16_t neck   = add("BIP01 NECK", chest, makeOffset(0.f, 15.f, 0.f));
  const int16_t head   = add("BIP01 HEAD", neck, makeOffset(0.f, 12.f, 0.f));
  (void)add("ZS_HELMET", head, makeOffset(0.f, 16.f, 0.f));

  const int16_t rClav  = add("BIP01 R CLAVICLE", neck, makeOffset(-6.f, -2.f, 0.f));
  const int16_t rUpper = add("BIP01 R UPPERARM", rClav, makeOffset(-14.f, 0.f, 0.f));
  const int16_t rFore  = add("BIP01 R FOREARM", rUpper, makeOffset(-25.f, 0.f, 0.f));
  const int16_t rHand  = add("BIP01 R HAND", rFore, makeOffset(-23.f, 0.f, 0.f));
  (void)add("BIP01 R FINGER0", rHand, makeOffset(-6.f, 0.f, 0.f));
  if(withWeaponSlot)
    (void)add("ZS_RIGHTHAND", rHand, makeOffset(0.f, 2.f, 0.f, 180.f));

  const int16_t lClav  = add("BIP01 L CLAVICLE", neck, makeOffset(6.f, -2.f, 0.f));
  const int16_t lUpper = add("BIP01 L UPPERARM", lClav, makeOffset(14.f, 0.f, 0.f));
  const int16_t lFore  = add("BIP01 L FOREARM", lUpper, makeOffset(25.f, 0.f, 0.f));
  const int16_t lHand  = add("BIP01 L HAND", lFore, makeOffset(23.f, 0.f, 0.f));
  (void)add("BIP01 L FINGER0", lHand, makeOffset(6.f, 0.f, 0.f));
  (void)add("ZS_LEFTHAND", lHand, makeOffset(0.f, 1.f, 0.f));

  if(withTwist) {
    (void)add("BIP01 R UPPERARM TWIST", rUpper, makeOffset(-7.f, 0.f, 0.f));
    (void)add("BIP01 R FOREARM TWIST", rFore, makeOffset(-12.f, 0.f, 0.f));
    (void)add("BIP01 L UPPERARM TWIST", lUpper, makeOffset(7.f, 0.f, 0.f));
    (void)add("BIP01 L FOREARM TWIST", lFore, makeOffset(12.f, 0.f, 0.f));
    }

  const int16_t lThigh = add("BIP01 L THIGH", pelvis, makeOffset(-11.f, -8.f, 0.f));
  const int16_t lCalf  = add("BIP01 L CALF", lThigh, makeOffset(0.f, -42.f, 0.f));
  const int16_t lFoot  = add("BIP01 L FOOT", lCalf, makeOffset(0.f, -40.f, 0.f));
  (void)add("BIP01 L TOE0", lFoot, makeOffset(0.f, 0.f, 14.f));

  const int16_t rThigh = add("BIP01 R THIGH", pelvis, makeOffset(11.f, -8.f, 0.f));
  const int16_t rCalf  = add("BIP01 R CALF", rThigh, makeOffset(0.f, -42.f, 0.f));
  const int16_t rFoot  = add("BIP01 R FOOT", rCalf, makeOffset(0.f, -40.f, 0.f));
  (void)add("BIP01 R TOE0", rFoot, makeOffset(0.f, 0.f, 14.f));

  while(src.nodes.size() < totalBones) {
    const std::string extraName = "BIP01_EXTRA_" + std::to_string(src.nodes.size());
    const float off = float(src.nodes.size() % 7) * 0.5f;
    (void)add(extraName.c_str(), chest, makeOffset(off, 1.f, -off));
    }

  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = { 80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

Skeleton makeMonsterSkeleton(std::string_view name) {
  asset::ModelHierarchy src{};
  auto add = [&](const char* boneName, int16_t parent, const Tempest::Matrix4x4& local) -> int16_t {
    asset::ModelHierarchyNode node{};
    node.name         = boneName;
    node.parent_index = parent;
    node.transform    = toAssetMat4(local);
    src.nodes.push_back(std::move(node));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = add("BIP01", -1, makeOffset(0.f, 0.f, 0.f));
  const int16_t pelvis = add("BIP01 PELVIS", root, makeOffset(0.f, 65.f, -20.f));
  const int16_t spine  = add("BIP01 SPINE", pelvis, makeOffset(0.f, 4.f, 22.f));
  const int16_t spine1 = add("BIP01 SPINE1", spine, makeOffset(0.f, 4.f, 22.f));
  const int16_t neck   = add("BIP01 NECK", spine1, makeOffset(0.f, 8.f, 16.f));
  (void)add("BIP01 HEAD", neck, makeOffset(0.f, 6.f, 18.f));

  const int16_t fl0 = add("BIP01 L FORELEG", spine1, makeOffset(-14.f, -12.f, 4.f));
  const int16_t fl1 = add("BIP01 L FORESHIN", fl0, makeOffset(0.f, -26.f, 0.f));
  (void)add("BIP01 L FOREPAW", fl1, makeOffset(0.f, -26.f, 6.f));

  const int16_t fr0 = add("BIP01 R FORELEG", spine1, makeOffset(14.f, -12.f, 4.f));
  const int16_t fr1 = add("BIP01 R FORESHIN", fr0, makeOffset(0.f, -26.f, 0.f));
  (void)add("BIP01 R FOREPAW", fr1, makeOffset(0.f, -26.f, 6.f));

  const int16_t bl0 = add("BIP01 L THIGH", pelvis, makeOffset(-14.f, -6.f, -4.f));
  const int16_t bl1 = add("BIP01 L CALF", bl0, makeOffset(0.f, -28.f, 0.f));
  (void)add("BIP01 L FOOT", bl1, makeOffset(0.f, -28.f, 6.f));

  const int16_t br0 = add("BIP01 R THIGH", pelvis, makeOffset(14.f, -6.f, -4.f));
  const int16_t br1 = add("BIP01 R CALF", br0, makeOffset(0.f, -28.f, 0.f));
  (void)add("BIP01 R FOOT", br1, makeOffset(0.f, -28.f, 6.f));

  const int16_t t0 = add("TAIL_0", pelvis, makeOffset(0.f, 2.f, -18.f));
  (void)add("TAIL_1", t0, makeOffset(0.f, -2.f, -18.f));

  src.bbox.min       = {-50.f, 0.f, -80.f};
  src.bbox.max       = { 50.f, 110.f, 80.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

Animation::Sequence makeSyntheticSequence(const Skeleton& skel,
                                          std::string name,
                                          Animation::AnimClass cls,
                                          uint32_t numFrames,
                                          float fpsRate,
                                          float phaseBias,
                                          uint64_t blendInMs = 150,
                                          uint64_t blendOutMs = 200,
                                          bool attack = false,
                                          size_t maxDrivenBones = size_t(-1)) {
  Animation::Sequence seq{};
  seq.name     = std::move(name);
  seq.animCls  = cls;
  seq.blendIn  = blendInMs;
  seq.blendOut = blendOutMs;
  if(attack)
    seq.attackAnim = 1;
  seq.data     = std::make_shared<Animation::AnimData>();
  auto& d      = *seq.data;
  d.numFrames  = numFrames;
  d.fpsRate    = fpsRate;
  d.sparse     = AnimSample::sparse(fpsRate, numFrames);

  const size_t n = std::min(skel.nodes.size(), maxDrivenBones);
  d.nodeIndex.reserve(n);
  for(size_t b = 0; b < n; ++b)
    d.nodeIndex.push_back(uint32_t(b));

  d.samples.reserve(size_t(numFrames) * n);
  for(uint32_t f = 0; f < numFrames; ++f) {
    const float u = numFrames > 1 ? float(f) / float(numFrames - 1) : 0.f;
    for(size_t b = 0; b < n; ++b) {
      asset::AnimationSample smp{};
      smp.position = {
        skel.nodes[b].tr.at(3, 0) + 2.5f * std::sin(2.f * kPi * u + phaseBias + float(b) * 0.17f),
        skel.nodes[b].tr.at(3, 1) + 1.5f * std::cos(2.f * kPi * u + phaseBias),
        skel.nodes[b].tr.at(3, 2) + 3.0f * std::sin(kPi * u + phaseBias * 0.5f)
        };
      const float ax = 0.22f * std::sin(2.f * kPi * u + phaseBias + float(b) * 0.11f);
      const float ay = 0.18f * std::cos(2.f * kPi * u + phaseBias * 0.7f);
      const asset::Quat q{std::cos(ax * 0.5f) * std::cos(ay * 0.5f),
                          std::sin(ax * 0.5f) * std::cos(ay * 0.5f),
                          std::cos(ax * 0.5f) * std::sin(ay * 0.5f),
                          std::sin(ax * 0.5f) * std::sin(ay * 0.5f)};
      const float qlen = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
      smp.rotation = {q.w / qlen, q.x / qlen, q.y / qlen, q.z / qlen};
      d.samples.push_back(smp);
      }
    }
  if(cls == Animation::Loop && numFrames > 1) {
    d.moveTr    = {0.f, 0.f, 40.f};
    d.hasMoveTr = true;
    for(uint32_t f = 0; f + 1 < numFrames; ++f)
      d.tr.push_back({0.f, 0.f, 40.f * float(f) / float(numFrames - 1)});
    } else {
    d.setupMoveTr();
    }
  return seq;
  }

Animation::Sequence makeXsomaOnlySequence(std::string name, uint32_t numFrames = 8, float fpsRate = 25.f) {
  Animation::Sequence seq{};
  seq.name     = std::move(name);
  seq.animCls  = Animation::Loop;
  auto clip    = std::make_shared<Animation::XsomaClipData>();
  clip->key          = "TEST:" + seq.name;
  clip->skeletonName = "HUM_RIG_SOMA.MDH";
  clip->layerMask    = Animation::XsomaClipData::LayerMask::FullBody;
  clip->loop         = true;
  clip->timing.numFrames = numFrames;
  clip->timing.fpsRate   = fpsRate;
  clip->timing.hasMoveTr = true;
  clip->timing.moveTr    = {0.f, 0.f, 80.f};
  for(uint32_t f = 0; f + 1 < numFrames; ++f)
    clip->timing.tr.push_back({0.f, 0.f, 80.f * float(f) / float(numFrames - 1)});
  seq.xsoma = std::move(clip);
  return seq;
  }

void primeSkeletonCaches(const Skeleton* sk) {
  if(sk == nullptr)
    return;
  Pose p;
  p.setSkeleton(sk);
  (void)p.isAimValid();
  (void)p.isAimWalkValid();
  (void)p.isBowDrawValid();
  (void)p.isQuiverHandValid();
  }

std::vector<uint8_t> readArchiveEntryPayload(const std::vector<uint8_t>& zipBytes, const char* entryName) {
  Tempest::MemReader reader(zipBytes);
  SaveArchive in(reader);
  const auto szOpt = in.entrySize(entryName);
  require(szOpt.has_value(), "expected SaveArchive entry must exist");
  require(in.setEntry(entryName), "SaveArchive::setEntry must succeed");
  std::vector<uint8_t> payload(size_t(*szOpt), 0);
  if(!payload.empty())
    in.readBytes(payload.data(), payload.size());
  return payload;
  }

// ============================================================================
// 1. Layout & Footprint
// ============================================================================

void testLayoutAndFootprint() {
  const size_t baselineBlendBytes = sizeof(BaselineInlineAnimBlend);
  const size_t blendPtrBytes      = PoseAnimBlendLazyContract::blendPtrBytes();
  const size_t baselinePoseBytes  = sizeof(Pose) - blendPtrBytes + baselineBlendBytes;
  const size_t poseSavedBytes     = baselinePoseBytes - sizeof(Pose);

  std::printf("AnimBlend lazy footprint: sizeof(Pose)=%zu B (baseline ~%zu B, saved %zu B) | "
              "sizeof(AnimBlend)=%zu B (baseline %zu B) | sizeof(XsomaPose)=%zu B\n",
              sizeof(Pose), baselinePoseBytes, poseSavedBytes,
              sizeof(AnimBlend), baselineBlendBytes, sizeof(XsomaPose));

  require(sizeof(Pose) <= 2048, "sizeof(Pose) must be <= 2048 B");
  require(sizeof(Pose) <= 1950, "sizeof(Pose) must be <= 1950 B after extracting BlendPtr");
  require(sizeof(Pose) < baselinePoseBytes && poseSavedBytes >= 280,
          "Pose must save >= 280 B compared to inline AnimBlend baseline");
  require(sizeof(AnimBlend) <= 312, "sizeof(AnimBlend) must be <= 312 B");
  require(sizeof(AnimBlend) < baselineBlendBytes, "sizeof(AnimBlend) must shrink vs BaselineInlineAnimBlend");
  require(sizeof(XsomaPose) <= 3072, "sizeof(XsomaPose) must be <= 3072 B");

  const size_t align = AnimBlendLazyContract::blendSlabAlign();
  require(align >= 16, "BlendSlab alignment must be >= 16 B");

  struct SlabCase final {
    size_t bones;
    size_t maxSlabBytes;
    size_t lp64ExactSlabBytes;
    size_t baselineBytes;
    };
  const std::array<SlabCase, 3> cases{{
    {45,  6144,  5952,  15660},
    {65,  8960,  8592,  22620},
    {110, 15360, 14528, 38280},
    }};

  for(const auto& sc : cases) {
    AnimBlend ab;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      ab.reset(sc.bones);
    }
    if(kCanCountAllocs)
      require(allocs == 1, "AnimBlend::reset(N) must perform exactly 1 heap allocation (BlendSlab)");
    require(ab.boneCount() == sc.bones, "AnimBlend::boneCount() must match reset(N)");
    require(ab.slabBytes() > 0 && ab.slabBytes() <= sc.maxSlabBytes,
            "AnimBlend::BlendSlab byte size exceeded threshold");
    require(!ab.hasOffsetsAllocated() && ab.offsetCapacity() == 0,
            "AnimBlend::reset(N) must keep off unallocated");

    if(sizeof(void*) == 8 &&
       AnimBlendLazyContract::driverSize() == 80 &&
       AnimBlendLazyContract::prevDriverSize() == 24 &&
       AnimBlendLazyContract::sampleSize() == 28) {
      require(ab.slabBytes() == sc.lp64ExactSlabBytes,
              "AnimBlend::BlendSlab exact LP64 byte size mismatch");
      require(ab.slabBytes() * 100 <= sc.baselineBytes * 40,
              "BlendSlab without off must save >= 60% heap bytes vs baseline");
      }

    const auto base = reinterpret_cast<uintptr_t>(AnimBlendLazyContract::storagePtr(ab));
    const auto curP = reinterpret_cast<uintptr_t>(AnimBlendLazyContract::curPtr(ab));
    const auto drvP = reinterpret_cast<uintptr_t>(AnimBlendLazyContract::drvPtr(ab));
    const auto lstP = reinterpret_cast<uintptr_t>(AnimBlendLazyContract::lastPtr(ab));
    require(base != 0 && (base % align) == 0, "BlendSlab storage must be 16-byte aligned");
    require((curP % 16u) == 0u, "BlendSlab::cur must be 16-byte aligned");
    require((drvP % 8u)  == 0u, "BlendSlab::drv must be 8-byte aligned");
    require((lstP % 4u)  == 0u, "BlendSlab::last must be 4-byte aligned");
    require(curP >= base && drvP >= curP + sc.bones * AnimBlendLazyContract::driverSize() &&
            lstP >= drvP + sc.bones * AnimBlendLazyContract::prevDriverSize() &&
            lstP + sc.bones * AnimBlendLazyContract::sampleSize() <= base + ab.slabBytes(),
            "BlendSlab subarrays must be packed without overlap inside storage");
    }
  }

// ============================================================================
// 2. Zero-Alloc Idle / Non-Switching / Deferred-Reset Invariants
// ============================================================================

void testZeroAllocIdleAndDeferredResetInvariants() {
  const Skeleton skel45      = makeHumanoidSkeleton(45, "BLEND_LAZY_45.MDS", false, true);
  const Skeleton skel45Alt   = makeHumanoidSkeleton(45, "BLEND_LAZY_45_ALT.MDS", false, false);
  const Skeleton skel65      = makeHumanoidSkeleton(65, "BLEND_LAZY_65.MDS", true, true);
  const Skeleton skel110     = makeHumanoidSkeleton(110, "BLEND_LAZY_110.MDS", true, true);
  const Skeleton skelMonster = makeMonsterSkeleton("BLEND_LAZY_MON.MDS");

  primeSkeletonCaches(&skel45);
  primeSkeletonCaches(&skel45Alt);
  primeSkeletonCaches(&skel65);
  primeSkeletonCaches(&skel110);
  primeSkeletonCaches(&skelMonster);

  const Animation::Sequence seq45     = makeSyntheticSequence(skel45, "S_IDLE45", Animation::Loop, 10, 10.f, 0.2f);
  const Animation::Sequence mobsi45   = makeSyntheticSequence(skel45, "S_MOBSI1", Animation::Loop, 1, 25.f, 0.5f);
  const Animation::Sequence xsomaOnly = makeXsomaOnlySequence("S_XSOMA_ONLY", 8, 25.f);

  // 1) Default Pose + cold setSkeleton + idle ops -> 0 AnimBlend allocs, !hasBlendAllocated()
  {
    Pose pUnbound;
    require(!pUnbound.hasBlendAllocated() && !pUnbound.isBlendPrepared() && pUnbound.blendSlabBytes() == 0,
            "default Pose must not allocate AnimBlend");
    Pose::Probe pr{};
    uint64_t a = 0, b = 0;
    {
      ScopedAllocCounter c(a, b);
      pUnbound.setBlendLog(true);
      pUnbound.setBlendLog(false);
      pUnbound.probe(pr);
      pUnbound.stopAnim("S_IDLE45", true);
      (void)pUnbound.update(1000, true);
    }
    if(kCanCountAllocs)
      require(a == 0 && b == 0, "unbound idle Pose operations must do 0 heap allocs");
    require(!pr.valid && !pr.blend.valid && !pUnbound.hasBlendAllocated(),
            "unbound Pose::probe must report blend.valid==false without allocating AnimBlend");
  }

  for(const Skeleton* sk : {&skel45, &skel65, &skel110, &skelMonster, static_cast<const Skeleton*>(nullptr)}) {
    Pose p;
    uint64_t skAllocs = 0, skBytes = 0;
    {
      ScopedAllocCounter c(skAllocs, skBytes);
      p.setSkeleton(sk);
    }
    require(!p.hasBlendAllocated() && !p.isBlendPrepared() && p.blendSlabBytes() == 0,
            "Pose::setSkeleton(&skel) must not allocate AnimBlend");
    if(kCanCountAllocs)
      require(skAllocs <= (sk != nullptr ? 1u : 0u),
              "cold Pose::setSkeleton must allocate at most 1 BoneSlab (0 AnimBlend)");

    uint64_t idleAllocs = 0, idleBytes = 0;
    Pose::Probe pr{};
    {
      ScopedAllocCounter c(idleAllocs, idleBytes);
      p.setObjectMatrix(makeOffset(10.f, 0.f, -20.f, 30.f), true);
      (void)p.update(1000, true);
      p.setBlendLog(true);
      p.probe(pr);
      p.stopAnim("S_NONEXISTENT", true);
      (void)p.update(1016, false);
    }
    if(kCanCountAllocs)
      require(idleAllocs == 0 && idleBytes == 0,
              "idle Pose update/setObjectMatrix/probe/setBlendLog/stopAnim must do 0 allocs");
    require(!p.hasBlendAllocated() && !p.isBlendPrepared(),
            "idle Pose operations must keep AnimBlend unallocated");
    require(pr.valid == (sk != nullptr) && pr.blend.valid == (sk != nullptr && sk->tr.size() > 0),
            "idle Pose::probe must match baseline blend.valid invariant");

    // Idle copy ctor: 1 alloc (BoneSlab only) when sk!=nullptr, 0 when nullptr
    {
      uint64_t copyAllocs = 0, copyBytes = 0;
      {
        ScopedAllocCounter c(copyAllocs, copyBytes);
        Pose pCopy(p);
        require(!pCopy.hasBlendAllocated() && !pCopy.isBlendPrepared(),
                "idle Pose copy ctor must keep AnimBlend unallocated");
        doNotOptimize(pCopy);
      }
      if(kCanCountAllocs)
        require(copyAllocs == (sk != nullptr ? 1u : 0u),
                "idle Pose copy ctor must allocate only BoneSlab (1 alloc)");
    }

    // OriginReplayTag + copyOriginReplayFrom: 0 AnimBlend allocs
    {
      Pose replay = PoseAnimBlendLazyContract::makeOriginReplay(p);
      require(!replay.hasBlendAllocated() && !replay.isBlendPrepared(),
              "OriginReplayTag ctor must keep AnimBlend unallocated");
      uint64_t repAllocs = 0, repBytes = 0;
      {
        ScopedAllocCounter c(repAllocs, repBytes);
        PoseAnimBlendLazyContract::copyOriginReplay(replay, p);
      }
      if(kCanCountAllocs)
        require(repAllocs == 0 && repBytes == 0,
                "copyOriginReplayFrom on matching-capacity Pose must do 0 allocs");
      require(!replay.hasBlendAllocated() && !replay.isBlendPrepared(),
              "copyOriginReplayFrom must keep AnimBlend unallocated");
    }
    }

  // 2) Save/load, clearRagdollPose(true), loadRagdollRecovery(), idle applyRagdollReturn(),
  //    warm same/cross-skeleton setSkeleton, warm copy-assign, move ctor/assign -> 0 AnimBlend / total allocs
  {
    AnimationSolver solver;
    solver.setSkeleton(&skel45);

    Pose pIdle;
    pIdle.setSkeleton(&skel45);
    pIdle.setObjectMatrix(makeOffset(100.f, 5.f, -50.f, 15.f), true);
    pIdle.update(1000, true);

    std::vector<uint8_t> poseBytes;
    {
      Tempest::MemWriter w(poseBytes);
      SaveArchive out(w);
      out.setEntry("pose");
      pIdle.save(out);
      out.setEntry("ragdoll");
      pIdle.saveRagdollRecovery(out);
    }

    // Warm Pose::load into same-size Pose -> 0 heap allocs for AnimBlend (0 total!)
    {
      Pose pLoad;
      pLoad.setSkeleton(&skel45);
      pLoad.setObjectMatrix(makeOffset(100.f, 5.f, -50.f, 15.f), true);
      Tempest::MemReader r(poseBytes);
      SaveArchive in(r);
      require(in.setEntry("pose"), "saved pose entry must exist");
      uint64_t loadAllocs = 0, loadBytes = 0;
      {
        ScopedAllocCounter c(loadAllocs, loadBytes);
        pLoad.load(in, solver);
      }
      if(kCanCountAllocs)
        require(loadAllocs == 0 && loadBytes == 0,
                "warm Pose::load on idle Pose must do 0 heap allocs");
      require(!pLoad.hasBlendAllocated() && !pLoad.isBlendPrepared(),
              "Pose::load must not allocate AnimBlend");

      require(in.setEntry("ragdoll"), "saved ragdoll entry must exist");
      uint64_t recAllocs = 0, recBytesCount = 0;
      {
        ScopedAllocCounter c(recAllocs, recBytesCount);
        pLoad.loadRagdollRecovery(in);
      }
      if(kCanCountAllocs)
        require(recAllocs == 0 && recBytesCount == 0,
                "idle loadRagdollRecovery must do 0 heap allocs");
      require(!pLoad.hasBlendAllocated() && !pLoad.isBlendPrepared(),
              "loadRagdollRecovery must not allocate Pose::blend");
    }

    // Ragdoll clearRagdollPose(true) + applyRagdollReturn on idle Pose keeps Pose::blend unallocated
    {
      Pose pRag;
      pRag.setSkeleton(&skel45);
      pRag.setObjectMatrix(makeOffset(0.f, 0.f, 0.f), true);
      pRag.update(1000, true);
      std::vector<Tempest::Matrix4x4> phys(pRag.transform(), pRag.transform() + pRag.boneCount());
      phys[0].translate(0.f, -10.f, 0.f);
      require(pRag.setRagdollPose(&skel45, phys, {0, 1}), "ragdoll pose must set");
      pRag.update(1016, true);
      require(!pRag.hasBlendAllocated(), "ragdoll update must not allocate Pose::blend");
      pRag.clearRagdollPose(true, 1032);
      require(!pRag.hasBlendAllocated(), "clearRagdollPose(true) must not allocate Pose::blend");
      for(uint64_t t = 1048; t <= 1600 && pRag.isRagdollBlending(); t += 16)
        pRag.update(t, true);
      require(!pRag.hasBlendAllocated(),
              "idle ragdoll return completion must not allocate Pose::blend");
    }

    // Warm same/cross-skeleton setSkeleton + warm copy-assign (idle->idle, active->idle,
    // warmed-idle->active, active->active) + move ctor/assign -> 0 total heap allocs
    {
      Pose pA, pB, pC;
      pA.setSkeleton(&skel45);
      pB.setSkeleton(&skel45);
      pC.setSkeleton(&skel45);

      uint64_t warmAllocs = 0, warmBytes = 0;
      {
        ScopedAllocCounter c(warmAllocs, warmBytes);
        pA.setSkeleton(&skel45);
        pA.setSkeleton(&skel45Alt);
        pB = pA; // idle -> idle
        Pose pMoved(std::move(pB));
        pC = std::move(pMoved);
        doNotOptimize(pC);
      }
      if(kCanCountAllocs)
        require(warmAllocs == 0 && warmBytes == 0,
                "warm idle setSkeleton / copy-assign / move must do 0 total allocs");
      require(!pA.hasBlendAllocated() && !pC.hasBlendAllocated(),
              "warm idle setSkeleton and copy/move must keep blend unallocated");

      // Now activate pActSrc and pActDst (single anim, no off)
      Pose pActSrc, pActDst;
      pActSrc.setSkeleton(&skel45);
      pActDst.setSkeleton(&skel45);
      require(pActSrc.startAnim(solver, &seq45, 0, BS_NONE, Pose::Force, 1000), "startAnim src");
      require(pActDst.startAnim(solver, &seq45, 0, BS_NONE, Pose::Force, 1000), "startAnim dst");
      pActSrc.update(1000, true);
      pActDst.update(1000, true);
      const size_t dstSlabBytesBefore = pActDst.blendSlabBytes();
      require(pActSrc.hasBlendAllocated() && pActDst.hasBlendAllocated(), "active fixtures must have blend");

      Pose pMoveAssigned;
      uint64_t actAllocs = 0, actBytes = 0;
      {
        ScopedAllocCounter c(actAllocs, actBytes);
        pActDst = pActSrc; // active -> active same-size
        pActDst = pIdle;   // active -> idle (keeps dst's BlendSlab warm!)
        require(!pActDst.isBlendPrepared() && pActDst.blendSlabBytes() == dstSlabBytesBefore,
                "active->idle assign must reset blendPrepared while keeping BlendSlab warm");
        pActDst = pActSrc; // warmed-idle -> active
        Pose pMovedAct(std::move(pActDst));
        pMoveAssigned = std::move(pMovedAct);
        doNotOptimize(pMoveAssigned);
      }
      if(kCanCountAllocs)
        require(actAllocs == 0 && actBytes == 0,
                "warm active copy-assign (active->active, active->idle, warmed-idle->active) & move must do 0 allocs");
    }
  }

  // 3) Steady single-animation drive() + apply() -> 0 additional allocs, !hasOffsetsAllocated()
  {
    // Standalone AnimBlend: 20 frames
    AnimBlend ab;
    ab.reset(45);
    std::vector<AnimBlend::Sample> raw(45), out(45);
    for(size_t i = 0; i < 45; ++i) {
      raw[i].position = {float(i), 1.f, -2.f};
      raw[i].rotation = {1.f, 0.f, 0.f, 0.f};
      }
    uint64_t steadyAllocs = 0, steadyBytes = 0;
    {
      ScopedAllocCounter c(steadyAllocs, steadyBytes);
      for(uint64_t f = 0; f < 20; ++f) {
        const uint64_t t = 1000u + f * 16u;
        for(size_t i = 0; i < 45; ++i)
          ab.drive(i, seq45, 1000u, raw[i], raw[i], 10.f);
        require(!ab.apply(raw.data(), out.data(), 45, t),
                "steady single-anim apply must return false");
        }
    }
    if(kCanCountAllocs)
      require(steadyAllocs == 0 && steadyBytes == 0,
              "standalone AnimBlend 20-frame steady drive+apply must do 0 additional allocs");
    require(!ab.hasOffsetsAllocated() && ab.offsetCapacity() == 0,
            "steady single-anim must keep off unallocated");

    // Pose steady single-animation (20 frames)
    AnimationSolver solver;
    solver.setSkeleton(&skel45);
    Pose pSteady;
    pSteady.setSkeleton(&skel45);
    require(pSteady.startAnim(solver, &seq45, 0, BS_NONE, Pose::Force, 1000), "startAnim steady");
    pSteady.update(1000, true);
    require(pSteady.hasBlendAllocated() && pSteady.isBlendPrepared() &&
            pSteady.blendOffsetCapacity() == 0,
            "first animated Pose frame must allocate BlendSlab without off");
    {
      uint64_t poseSteadyA = 0, poseSteadyB = 0;
      {
        ScopedAllocCounter c(poseSteadyA, poseSteadyB);
        for(uint64_t f = 1; f <= 20; ++f)
          pSteady.update(1000u + f * 16u, false);
      }
      if(kCanCountAllocs)
        require(poseSteadyA == 0 && poseSteadyB == 0,
                "Pose 20-frame steady single-anim update must do 0 allocs");
      require(pSteady.blendOffsetCapacity() == 0,
              "Pose steady single-anim must keep off unallocated");
    }

    // 1-frame mobsi: frame 0 prepares blend (no off), subsequent 16 updates do 0 allocs
    Pose pMobsi;
    pMobsi.setSkeleton(&skel45);
    require(pMobsi.startAnim(solver, &mobsi45, 0, BS_MOBINTERACT, Pose::Force, 1000), "startAnim mobsi");
    pMobsi.update(1000, true);
    require(pMobsi.blendOffsetCapacity() == 0, "1-frame mobsi must keep off unallocated");
    {
      uint64_t mAllocs = 0, mBytes = 0;
      {
        ScopedAllocCounter c(mAllocs, mBytes);
        for(uint64_t f = 1; f <= 16; ++f)
          pMobsi.update(1000u + f * 16u, false);
      }
      if(kCanCountAllocs)
        require(mAllocs == 0 && mBytes == 0, "1-frame mobsi steady updates must do 0 allocs");
    }

    // X-SOMA sidecar-only Pose: 0 AnimBlend allocs across 16+ frames
    Pose pXsoma;
    pXsoma.setSkeleton(&skel45);
    pXsoma.setUseXsomaSidecars(true);
    require(pXsoma.startAnim(solver, &xsomaOnly, 0, BS_NONE, Pose::Force, 1000), "startAnim xsomaOnly");
    {
      uint64_t xAllocs = 0, xBytes = 0;
      {
        ScopedAllocCounter c(xAllocs, xBytes);
        for(uint64_t f = 0; f < 18; ++f)
          pXsoma.update(1000u + f * 16u, true);
      }
      if(kCanCountAllocs)
        require(xAllocs == 0 && xBytes == 0,
                "X-SOMA sidecar-only Pose updates must do 0 allocs");
      require(!pXsoma.hasBlendAllocated() && !pXsoma.isBlendPrepared(),
              "X-SOMA sidecar-only Pose must never allocate AnimBlend");
    }
  }

  // 4) AnimBlend::transitionFrom() and saveExternal() before apply() -> 0 off allocs & wire parity
  {
    AnimBlend ab;
    BaselineInlineAnimBlend baseAb;
    ab.reset(45);
    baseAb.reset(45);

    std::vector<AnimBlend::Sample> shown(45), prev(45);
    for(size_t i = 0; i < 45; ++i) {
      shown[i].position = {float(i) * 0.5f, 10.f, -3.f};
      shown[i].rotation = {1.f, 0.f, 0.f, 0.f};
      prev[i].position  = {float(i) * 0.5f, 9.8f, -2.9f};
      prev[i].rotation  = {1.f, 0.f, 0.f, 0.f};
      }
    ab.transitionFrom(shown.data(), 45, 1000, prev.data(), 984);
    baseAb.transitionFrom(shown.data(), 45, 1000, prev.data(), 984);
    require(!ab.hasOffsetsAllocated() && ab.offsetCapacity() == 0,
            "transitionFrom before apply() must keep off unallocated");

    std::vector<uint8_t> lazyZip, baseZip;
    {
      Tempest::MemWriter w(lazyZip);
      SaveArchive out(w);
      out.setEntry("ext");
      uint64_t saveA = 0, saveB = 0;
      {
        ScopedAllocCounter c(saveA, saveB);
        ab.saveExternal(out);
      }
      if(kCanCountAllocs)
        require(saveA == 0 && saveB == 0, "saveExternal before apply() must do 0 heap allocs");
      require(!ab.hasOffsetsAllocated(), "saveExternal before apply() must keep off unallocated");
    }
    {
      Tempest::MemWriter w(baseZip);
      SaveArchive out(w);
      out.setEntry("ext");
      baseAb.saveExternal(out);
    }
    const auto lazyPayload = readArchiveEntryPayload(lazyZip, "ext");
    const auto basePayload = readArchiveEntryPayload(baseZip, "ext");
    require(lazyPayload == basePayload,
            "saveExternal before apply() must produce bit-for-bit identical payload to baseline");
  }
  }

// ============================================================================
// 3. Lazy off Activation, Reuse, reset(0) & clear()
// ============================================================================

void testLazyOffsetsReuseResetAndClear() {
  const Skeleton skel45 = makeHumanoidSkeleton(45, "BLEND_OFF_45.MDS", false, true);
  const Animation::Sequence seqA = makeSyntheticSequence(skel45, "S_A", Animation::Loop, 10, 10.f, 0.1f);
  const Animation::Sequence seqB = makeSyntheticSequence(skel45, "S_B", Animation::Loop, 10, 10.f, 1.3f);
  const Animation::Sequence seqC = makeSyntheticSequence(skel45, "S_C", Animation::Loop, 10, 10.f, 2.4f);

  std::vector<AnimBlend::Sample> rawA(45), rawB(45), rawC(45), out(45);
  for(size_t i = 0; i < 45; ++i) {
    rawA[i] = seqA.data->samples[i];
    rawB[i] = seqB.data->samples[45 + i];
    rawC[i] = seqC.data->samples[90 + i];
    }

  // 1) enabled == true: first switch allocates off once; repeat switches & reset(0)->reset(N)->switch do 0 allocs
  {
    const AnimBlendModeGuard guard(true);
    AnimBlend ab;
    ab.reset(45);
    // Drive seqA on frame 0
    for(size_t i = 0; i < 45; ++i)
      ab.drive(i, seqA, 1000, rawA[i], seqA.data->samples[45 + i], 10.f);
    ab.apply(rawA.data(), out.data(), 45, 1000);
    require(!ab.hasOffsetsAllocated(), "frame 0 initial drive must keep off unallocated");

    // First switch -> allocates off (and pend); then after reset(0)->reset(45) pend is already warm
    for(size_t i = 0; i < 45; ++i)
      ab.drive(i, seqB, 1016, rawB[i], seqB.data->samples[90 + i], 10.f);
    require(ab.apply(rawB.data(), out.data(), 45, 1016), "first switch must start blending");
    require(ab.hasOffsetsAllocated() && ab.offsetCapacity() >= 45,
            "first switch under enabled==true must allocate off");
    const size_t warmedOffCap = ab.offsetCapacity();

    // Subsequent switches -> 0 allocs
    {
      uint64_t swA = 0, swB = 0;
      {
        ScopedAllocCounter c(swA, swB);
        for(size_t i = 0; i < 45; ++i)
          ab.drive(i, seqC, 1032, rawC[i], seqC.data->samples[135 + i], 10.f);
        ab.apply(rawC.data(), out.data(), 45, 1032);
        for(size_t i = 0; i < 45; ++i)
          ab.drive(i, seqA, 1048, rawA[i], seqA.data->samples[45 + i], 10.f);
        ab.apply(rawA.data(), out.data(), 45, 1048);
      }
      if(kCanCountAllocs)
        require(swA == 0 && swB == 0, "subsequent switches must perform 0 heap allocs");
    }

    // reset(0) keeps BlendSlab & off warm; reset(45) -> switch -> 0 allocs
    const size_t slabB = ab.slabBytes();
    {
      uint64_t cycA = 0, cycB = 0;
      {
        ScopedAllocCounter c(cycA, cycB);
        ab.reset(0);
        require(ab.boneCount() == 0 && ab.slabBytes() == slabB && ab.offsetCapacity() == warmedOffCap,
                "AnimBlend::reset(0) must retain BlendSlab and off capacities warm");
        ab.reset(45);
        require(ab.hasOffsetsAllocated() && ab.offsetCapacity() == warmedOffCap,
                "AnimBlend::reset(45) after reset(0) must keep off capacity warm");
        for(size_t i = 0; i < 45; ++i)
          ab.drive(i, seqA, 2000, rawA[i], seqA.data->samples[45 + i], 10.f);
        ab.apply(rawA.data(), out.data(), 45, 2000);
        for(size_t i = 0; i < 45; ++i)
          ab.drive(i, seqB, 2016, rawB[i], seqB.data->samples[90 + i], 10.f);
        ab.apply(rawB.data(), out.data(), 45, 2016);
      }
      if(kCanCountAllocs)
        require(cycA == 0 && cycB == 0,
                "reset(0) -> reset(N) -> switch reuse cycle must perform 0 heap allocs");
    }

    // Verify AnimBlend::clear() and move-from-default AnimBlend{} free all heap storage
    ab.clear();
    require(ab.boneCount() == 0 && ab.slabBytes() == 0 &&
            ab.offsetCapacity() == 0 && !ab.hasOffsetsAllocated(),
            "AnimBlend::clear() must release BlendSlab and off capacities completely");
    ab.reset(45);
    ab = AnimBlend{};
    require(ab.boneCount() == 0 && ab.slabBytes() == 0 &&
            ab.offsetCapacity() == 0 && !ab.hasOffsetsAllocated(),
            "assigning AnimBlend{} must release BlendSlab and off capacities completely");
  }

  // 2) Legacy cross-fade (enabled == false): first switch allocates off in exactly 1 alloc; repeat switches 0 allocs
  {
    const AnimBlendModeGuard guard(false);
    AnimBlend ab;
    ab.reset(45);
    for(size_t i = 0; i < 45; ++i)
      ab.drive(i, seqA, 1000, rawA[i], rawA[i], 10.f);
    ab.apply(rawA.data(), out.data(), 45, 1000);
    require(!ab.hasOffsetsAllocated(), "legacy frame 0 must keep off unallocated");

    uint64_t legFirstA = 0, legFirstB = 0;
    {
      ScopedAllocCounter c(legFirstA, legFirstB);
      for(size_t i = 0; i < 45; ++i)
        ab.drive(i, seqB, 1016, rawB[i], rawB[i], 10.f);
      require(ab.apply(rawB.data(), out.data(), 45, 1016), "legacy cross-fade must blend");
    }
    require(ab.hasOffsetsAllocated(), "legacy cross-fade switch must allocate off");
    if(kCanCountAllocs)
      require(legFirstA == 1, "legacy cross-fade first switch must perform exactly 1 heap alloc (off)");

    uint64_t legRepA = 0, legRepB = 0;
    {
      ScopedAllocCounter c(legRepA, legRepB);
      for(size_t i = 0; i < 45; ++i)
        ab.drive(i, seqC, 1032, rawC[i], rawC[i], 10.f);
      ab.apply(rawC.data(), out.data(), 45, 1032);
    }
    if(kCanCountAllocs)
      require(legRepA == 0 && legRepB == 0, "subsequent legacy cross-fade switches must do 0 allocs");
  }

  // 3) loadExternal() allocates off and restores cleanly
  {
    AnimBlend src;
    src.reset(45);
    src.transitionFrom(rawA.data(), 45, 1000);
    std::vector<uint8_t> zipBytes;
    {
      Tempest::MemWriter w(zipBytes);
      SaveArchive outArc(w);
      outArc.setEntry("ext");
      src.saveExternal(outArc);
    }
    AnimBlend dst;
    Tempest::MemReader r(zipBytes);
    SaveArchive inArc(r);
    require(inArc.setEntry("ext"), "saved ext entry must exist");
    dst.loadExternal(inArc, 45, true);
    require(dst.hasOffsetsAllocated() && dst.offsetCapacity() >= 45 && dst.hasExternalSeed(),
            "loadExternal() must allocate off and restore external state");
  }

  // 4) Pose::setSkeleton(nullptr) frees BlendPtr + BlendSlab + off
  {
    AnimationSolver solver;
    solver.setSkeleton(&skel45);
    Pose p;
    p.setSkeleton(&skel45);
    require(p.startAnim(solver, &seqA, 0, BS_NONE, Pose::Force, 1000), "startAnim seqA");
    p.update(1000, true);
    require(p.startAnim(solver, &seqB, 0, BS_NONE, Pose::Force, 1016), "startAnim seqB");
    p.update(1016, true);
    require(p.hasBlendAllocated() && p.blendSlabBytes() > 0 && p.blendOffsetCapacity() >= 45,
            "active switched Pose must hold BlendSlab and off");
    p.setSkeleton(nullptr);
    require(!p.hasBlendAllocated() && !p.isBlendPrepared() &&
            p.blendSlabBytes() == 0 && p.blendOffsetCapacity() == 0,
            "Pose::setSkeleton(nullptr) must release BlendPtr, BlendSlab, and off");
  }

  // 5) Overflow guard on BlendSlab::allocate throws std::bad_alloc cleanly without leaking
  {
    AnimBlend ab;
    ab.reset(45);
    bool threw = false;
    try {
      ab.reset(std::numeric_limits<size_t>::max());
    } catch(const std::bad_alloc&) {
      threw = true;
    }
    require(threw, "AnimBlend::reset(SIZE_MAX) must throw std::bad_alloc on overflow guard");
    require(ab.boneCount() == 0 && ab.slabBytes() == 0,
            "failed overflow reset must leave BlendSlab empty without leaking");
    ab.reset(45);
    require(ab.boneCount() == 45 && ab.slabBytes() > 0,
            "AnimBlend must remain reusable after std::bad_alloc overflow guard");
  }
  }

// ============================================================================
// 4. 1-to-1 Bit-for-Bit Parity vs Faithful Baseline
// ============================================================================

void testBitForBitParityVsBaseline() {
  const Skeleton skel45     = makeHumanoidSkeleton(45, "BLEND_PAR_45.MDS", false, true);
  const Skeleton skelNoWep  = makeHumanoidSkeleton(45, "BLEND_PAR_NOWEP.MDS", false, false);
  const Skeleton skel280    = makeHumanoidSkeleton(280, "BLEND_PAR_280.MDS", true, true);

  primeSkeletonCaches(&skel45);
  primeSkeletonCaches(&skelNoWep);

  const Animation::Sequence seqLinearA = makeSyntheticSequence(skel45, "S_LINA", Animation::Loop, 12, 24.f, 0.1f, 150, 200);
  const Animation::Sequence seqLinearB = makeSyntheticSequence(skel45, "S_LINB", Animation::Loop, 12, 24.f, 1.4f, 180, 220);
  const Animation::Sequence seqSmoothA = makeSyntheticSequence(skel45, "S_SMTA", Animation::Loop, 10, 10.f, 0.3f, 200, 300);
  const Animation::Sequence seqSmoothB = makeSyntheticSequence(skel45, "S_SMTB", Animation::Transition, 8, 10.f, 1.8f, 250, 350);
  const Animation::Sequence seqAttack  = makeSyntheticSequence(skel45, "S_1HATTACK", Animation::Transition, 8, 25.f, 2.2f, 250, 250, true);
  const Animation::Sequence seqPartial = makeSyntheticSequence(skel45, "S_PARTIAL", Animation::Loop, 10, 25.f, 0.7f, 150, 150, false, 20);
  const Animation::Sequence seq280A    = makeSyntheticSequence(skel280, "S_280A", Animation::Loop, 6, 25.f, 0.2f);
  const Animation::Sequence seq280B    = makeSyntheticSequence(skel280, "S_280B", Animation::Loop, 6, 25.f, 1.5f);

  // A) Standalone AnimBlend vs BaselineInlineAnimBlend (inertialization, smooth, easeOut, weaponBody,
  //    partial mask, >256 bones, rebindSequence, rewind, legacy cross-fade, external transition + save/load)
  for(const bool enableInertial : {true, false}) {
    const AnimBlendModeGuard modeGuard(enableInertial);

    for(const bool wep : {false, true}) {
      AnimBlend ab;
      BaselineInlineAnimBlend base;
      ab.reset(45);
      base.reset(45);
      ab.setWeaponBody(wep);
      base.setWeaponBody(wep);

      std::vector<AnimBlend::Sample> outA(45), outB(45);
      auto driveFromSeq = [&](const Animation::Sequence& s, uint64_t sOrigin, size_t frame, float tFrac, bool smooth) {
        const size_t n = s.data->nodeIndex.size();
        const size_t fa = frame % s.data->numFrames;
        const size_t fb = (fa + 1) % s.data->numFrames;
        const size_t fbef = (fa > 0) ? (fa - 1) : fa;
        const size_t faft = (fb + 1 < s.data->numFrames) ? (fb + 1) : fb;
        for(size_t i = 0; i < n; ++i) {
          const size_t bone = s.data->nodeIndex[i];
          const auto& a = s.data->samples[fa * n + i];
          const auto& b = s.data->samples[fb * n + i];
          const auto* bef = smooth ? &s.data->samples[fbef * n + i] : nullptr;
          const auto* aft = smooth ? &s.data->samples[faft * n + i] : nullptr;
          ab.drive(bone, s, sOrigin, a, b, s.data->fpsRate, bef, aft, tFrac, smooth);
          base.drive(bone, s, sOrigin, a, b, s.data->fpsRate, bef, aft, tFrac, smooth);
          }
        };
      auto buildRaw = [&](const Animation::Sequence& s, size_t frame, float tFrac, bool smooth) {
        std::vector<AnimBlend::Sample> raw(45);
        const size_t n = s.data->nodeIndex.size();
        const size_t fa = frame % s.data->numFrames;
        const size_t fb = (fa + 1) % s.data->numFrames;
        const size_t fbef = (fa > 0) ? (fa - 1) : fa;
        const size_t faft = (fb + 1 < s.data->numFrames) ? (fb + 1) : fb;
        for(size_t i = 0; i < n; ++i) {
          const size_t bone = s.data->nodeIndex[i];
          if(smooth)
            raw[bone] = AnimSample::mix(&s.data->samples[fbef * n + i],
                                        s.data->samples[fa * n + i],
                                        s.data->samples[fb * n + i],
                                        &s.data->samples[faft * n + i], tFrac);
          else
            raw[bone] = mix(s.data->samples[fa * n + i], s.data->samples[fb * n + i], tFrac);
          }
        return raw;
        };
      auto checkProbeAndOut = [&](const char* msg) {
        for(size_t i = 0; i < 45; ++i)
          require(samplesExact(outA[i], outB[i]), msg);
        AnimBlend::Probe pA{}, pB{};
        ab.probe(pA);
        base.probe(pB);
        require(blendProbesExact(pA, pB), msg);
        };

      // Step 1: initial linear sequence (steady for 3 frames)
      for(uint64_t f = 0; f < 3; ++f) {
        driveFromSeq(seqLinearA, 1000, size_t(f), 0.25f, false);
        const auto raw = buildRaw(seqLinearA, size_t(f), 0.25f, false);
        require(ab.apply(raw.data(), outA.data(), 45, 1000u + f * 16u) ==
                base.apply(raw.data(), outB.data(), 45, 1000u + f * 16u), "steady apply bool parity");
        checkProbeAndOut("steady parity");
        }

      // Step 2: rebindSequence must not trigger switch
      Animation::Sequence seqLinearARebound = seqLinearA;
      ab.rebindSequence(&seqLinearA, &seqLinearARebound);
      base.rebindSequence(&seqLinearA, &seqLinearARebound);
      driveFromSeq(seqLinearARebound, 1000, 3, 0.25f, false);
      {
        const auto raw = buildRaw(seqLinearARebound, 3, 0.25f, false);
        require(ab.apply(raw.data(), outA.data(), 45, 1048u) ==
                base.apply(raw.data(), outB.data(), 45, 1048u), "rebind apply bool parity");
        checkProbeAndOut("rebindSequence parity");
      }

      // Step 3: switch to smooth sequence (exercises AnimSample velocity path)
      for(uint64_t f = 0; f < 5; ++f) {
        driveFromSeq(seqSmoothA, 1064, size_t(f), 0.4f, true);
        const auto raw = buildRaw(seqSmoothA, size_t(f), 0.4f, true);
        require(ab.apply(raw.data(), outA.data(), 45, 1064u + f * 16u) ==
                base.apply(raw.data(), outB.data(), 45, 1064u + f * 16u), "smooth switch bool parity");
        checkProbeAndOut("smooth switch parity");
        }

      // Step 4: easeOut -> switch to seqSmoothB
      ab.easeOut(&seqSmoothA);
      base.easeOut(&seqSmoothA);
      for(uint64_t f = 0; f < 4; ++f) {
        driveFromSeq(seqSmoothB, 1144, size_t(f), 0.5f, true);
        const auto raw = buildRaw(seqSmoothB, size_t(f), 0.5f, true);
        require(ab.apply(raw.data(), outA.data(), 45, 1144u + f * 16u) ==
                base.apply(raw.data(), outB.data(), 45, 1144u + f * 16u), "easeOut bool parity");
        checkProbeAndOut("easeOut parity");
        }

      // Step 5: switch into attack animation (tests weaponBody blowTime <= 0.08s)
      driveFromSeq(seqAttack, 1208, 0, 0.3f, false);
      {
        const auto raw = buildRaw(seqAttack, 0, 0.3f, false);
        require(ab.apply(raw.data(), outA.data(), 45, 1208u) ==
                base.apply(raw.data(), outB.data(), 45, 1208u), "attack switch bool parity");
        for(size_t i = 0; i < 45; ++i)
          require(samplesExact(outA[i], outB[i]), "attack switch sample parity");
        AnimBlend::Probe pA{}, pB{};
        ab.probe(pA);
        base.probe(pB);
        require(blendProbesExact(pA, pB), "attack switch probe parity");
        if(enableInertial && wep)
          require(pA.time <= AnimBlend::params().blowTime + 1e-6f,
                  "weaponBody switch into attack anim must cap blend time at blowTime (<= 0.08s)");
      }

      // Step 6: partial driven mask (20 of 45 bones)
      driveFromSeq(seqPartial, 1224, 1, 0.5f, false);
      {
        const auto raw = buildRaw(seqPartial, 1, 0.5f, false);
        require(ab.apply(raw.data(), outA.data(), 45, 1224u) ==
                base.apply(raw.data(), outB.data(), 45, 1224u), "partial mask bool parity");
        checkProbeAndOut("partial mask parity");
      }

      // Step 7: time rewind (now < outTime)
      driveFromSeq(seqLinearB, 900, 0, 0.1f, false);
      {
        const auto raw = buildRaw(seqLinearB, 0, 0.1f, false);
        require(ab.apply(raw.data(), outA.data(), 45, 900u) ==
                base.apply(raw.data(), outB.data(), 45, 900u), "time rewind bool parity");
        checkProbeAndOut("time rewind parity");
      }

      // Step 8: external transition + setExternalTarget + saveExternal/loadExternal + externalWeight parity
      const auto extShown = buildRaw(seqLinearA, 2, 0.3f, false);
      const auto extPrev  = buildRaw(seqLinearA, 1, 0.3f, false);
      ab.transitionFrom(extShown.data(), 45, 2000, extPrev.data(), 1984);
      base.transitionFrom(extShown.data(), 45, 2000, extPrev.data(), 1984);
      const auto extTarget0 = buildRaw(seqLinearB, 0, 0.f, false);
      const auto extTarget1 = buildRaw(seqLinearB, 1, 0.f, false);
      ab.setExternalTarget(extTarget0.data(), extTarget1.data(), 45, 24.f);
      base.setExternalTarget(extTarget0.data(), extTarget1.data(), 45, 24.f);
      require(ab.apply(extTarget0.data(), outA.data(), 45, 2016u) ==
              base.apply(extTarget0.data(), outB.data(), 45, 2016u), "external apply bool parity");
      checkProbeAndOut("external apply parity");

      std::vector<uint8_t> lazyZip, baseZip;
      {
        Tempest::MemWriter w(lazyZip);
        SaveArchive arc(w);
        arc.setEntry("ext");
        ab.saveExternal(arc);
      }
      {
        Tempest::MemWriter w(baseZip);
        SaveArchive arc(w);
        arc.setEntry("ext");
        base.saveExternal(arc);
      }
      require(readArchiveEntryPayload(lazyZip, "ext") == readArchiveEntryPayload(baseZip, "ext"),
              "active external saveExternal wire format parity");

      AnimBlend abLoaded;
      BaselineInlineAnimBlend baseLoaded;
      {
        Tempest::MemReader r1(lazyZip), r2(baseZip);
        SaveArchive in1(r1), in2(r2);
        require(in1.setEntry("ext") && in2.setEntry("ext"), "ext entries must open");
        abLoaded.loadExternal(in1, 45, true);
        baseLoaded.loadExternal(in2, 45, true);
      }
      abLoaded.setExternalTarget(extTarget0.data(), extTarget1.data(), 45, 24.f);
      baseLoaded.setExternalTarget(extTarget0.data(), extTarget1.data(), 45, 24.f);
      require(abLoaded.apply(extTarget0.data(), outA.data(), 45, 2048u) ==
              baseLoaded.apply(extTarget0.data(), outB.data(), 45, 2048u), "loaded external bool parity");
      for(size_t i = 0; i < 45; ++i)
        require(samplesExact(outA[i], outB[i]), "loaded external samples parity");
      const float ewA = abLoaded.externalWeight(2048u);
      const float ewB = baseLoaded.externalWeight(2048u);
      require(std::memcmp(&ewA, &ewB, sizeof(float)) == 0, "externalWeight bit-for-bit parity");
      }

    // >256 bone fallback path (280 bones)
    {
      AnimBlend ab280;
      BaselineInlineAnimBlend base280;
      ab280.reset(280);
      base280.reset(280);
      std::vector<AnimBlend::Sample> outA(280), outB(280);
      for(size_t i = 0; i < 280; ++i) {
        ab280.drive(i, seq280A, 1000, seq280A.data->samples[i], seq280A.data->samples[280 + i], 25.f);
        base280.drive(i, seq280A, 1000, seq280A.data->samples[i], seq280A.data->samples[280 + i], 25.f);
        }
      require(ab280.apply(seq280A.data->samples.data(), outA.data(), 280, 1000) ==
              base280.apply(seq280A.data->samples.data(), outB.data(), 280, 1000), ">256 apply 0 parity");
      for(size_t i = 0; i < 280; ++i) {
        ab280.drive(i, seq280B, 1016, seq280B.data->samples[i], seq280B.data->samples[280 + i], 25.f);
        base280.drive(i, seq280B, 1016, seq280B.data->samples[i], seq280B.data->samples[280 + i], 25.f);
        }
      require(ab280.apply(seq280B.data->samples.data(), outA.data(), 280, 1016) ==
              base280.apply(seq280B.data->samples.data(), outB.data(), 280, 1016), ">256 switch parity");
      for(size_t i = 0; i < 280; ++i)
        require(samplesExact(outA[i], outB[i]), ">256 bone sample parity");
    }
    }

  // Also verify Pose without ZS_RIGHTHAND keeps weaponBody == false and does not cap blowTime at 0.08s
  {
    const AnimBlendModeGuard modeGuard(true);
    AnimationSolver noWepSolver;
    noWepSolver.setSkeleton(&skelNoWep);
    Pose pNoWep;
    pNoWep.setSkeleton(&skelNoWep);
    require(!PoseAnimBlendLazyContract::blendFlagWeaponBody(pNoWep),
            "skeleton without ZS_RIGHTHAND must keep weaponBody == false");
    require(pNoWep.startAnim(noWepSolver, &seqSmoothA, 0, BS_NONE, Pose::Force, 1000), "noWep start seqSmoothA");
    pNoWep.update(1000, true);
    require(pNoWep.startAnim(noWepSolver, &seqAttack, 0, BS_NONE, Pose::Force, 1016), "noWep start seqAttack");
    pNoWep.update(1016, true);
    Pose::Probe pr{};
    pNoWep.probe(pr);
    require(!AnimBlendLazyContract::weaponBodyFlag(*PoseAnimBlendLazyContract::rawBlendPtr(pNoWep)),
            "weaponBody == false must propagate to AnimBlend");
    require(pr.blend.time > AnimBlend::params().blowTime + 1e-4f,
            "Pose without ZS_RIGHTHAND must not cap attack switch blend time at blowTime");
  }

  // B) Full Pose vs eager-blend oracle Pose parity
  for(const bool enableInertial : {true, false}) {
    const AnimBlendModeGuard modeGuard(enableInertial);
    AnimationSolver solver;
    solver.setSkeleton(&skel45);

    Pose lazyP, eagerOracle;
    lazyP.setSkeleton(&skel45);
    eagerOracle.setSkeleton(&skel45);
    PoseAnimBlendLazyContract::forcePrepareBlend(eagerOracle);
    require(!lazyP.hasBlendAllocated() && eagerOracle.hasBlendAllocated(),
            "lazy vs eager oracle setup mismatch");

    // Pre-first-anim setBlendLog & probe parity
    lazyP.setBlendLog(true);
    eagerOracle.setBlendLog(true);
    require(PoseAnimBlendLazyContract::blendFlagLog(lazyP), "setBlendLog(true) must latch before blend alloc");
    require(PoseAnimBlendLazyContract::blendFlagWeaponBody(lazyP),
            "weaponBody (ZS_RIGHTHAND) must latch on setSkeleton");

    auto checkPoseParity = [&](const char* step) {
      require(poseTransformsExact(lazyP, eagerOracle), step);
      Pose::Probe prL{}, prE{};
      lazyP.probe(prL);
      eagerOracle.probe(prE);
      require(poseProbesExact(prL, prE), step);
      };

    const auto obj = makeOffset(320.f, 12.f, -180.f, 45.f);
    lazyP.setObjectMatrix(obj, true);
    eagerOracle.setObjectMatrix(obj, true);
    lazyP.update(1000, true);
    eagerOracle.update(1000, true);
    checkPoseParity("idle Pose parity");

    // Start seqSmoothA -> update -> hitStop + setLayerSpeed (must preserve sOrigin, no spurious switch)
    require(lazyP.startAnim(solver, &seqSmoothA, 0, BS_NONE, Pose::Force, 1000) &&
            eagerOracle.startAnim(solver, &seqSmoothA, 0, BS_NONE, Pose::Force, 1000), "start seqSmoothA");
    lazyP.update(1000, true);
    eagerOracle.update(1000, true);
    require(lazyP.hasBlendAllocated() && lazyP.isBlendPrepared(), "first anim must prepare blend");
    require(AnimBlendLazyContract::logFlag(*PoseAnimBlendLazyContract::rawBlendPtr(lazyP)),
            "pre-anim setBlendLog(true) must propagate on ensureBlend()");
    require(AnimBlendLazyContract::weaponBodyFlag(*PoseAnimBlendLazyContract::rawBlendPtr(lazyP)),
            "weaponBody must propagate on ensureBlend()");
    checkPoseParity("frame 0 seqSmoothA parity");

    lazyP.update(1016, false);
    eagerOracle.update(1016, false);
    checkPoseParity("steady frame 1 parity");

    lazyP.setLayerSpeed(&seqSmoothA, 1.5f, 1032);
    eagerOracle.setLayerSpeed(&seqSmoothA, 1.5f, 1032);
    lazyP.hitStop(1080, 0.25f);
    eagerOracle.hitStop(1080, 0.25f);
    for(uint64_t t = 1032; t <= 1100; t += 16) {
      lazyP.update(t, true);
      eagerOracle.update(t, true);
      checkPoseParity("hitStop + setLayerSpeed parity");
      }

    // Switch into attack anim (ZS_RIGHTHAND blowTime cap <= 0.08s)
    require(lazyP.startAnim(solver, &seqAttack, 0, BS_NONE, Pose::Force, 1116) &&
            eagerOracle.startAnim(solver, &seqAttack, 0, BS_NONE, Pose::Force, 1116), "start seqAttack");
    lazyP.update(1116, true);
    eagerOracle.update(1116, true);
    {
      Pose::Probe prL{}, prE{};
      lazyP.probe(prL);
      eagerOracle.probe(prE);
      require(poseProbesExact(prL, prE), "attack switch probe parity");
      if(enableInertial)
        require(prL.blend.time <= AnimBlend::params().blowTime + 1e-6f,
                "Pose with ZS_RIGHTHAND switching to attack anim must cap blowTime <= 0.08s");
    }
    lazyP.update(1132, true);
    eagerOracle.update(1132, true);
    checkPoseParity("attack switch frame 1 parity");

    // stopAnim(..., atEase=true) + switch to seqSmoothB
    require(lazyP.stopAnim("S_1HATTACK", true) && eagerOracle.stopAnim("S_1HATTACK", true), "stopAnim atEase");
    require(lazyP.startAnim(solver, &seqSmoothB, 0, BS_NONE, Pose::Force, 1148) &&
            eagerOracle.startAnim(solver, &seqSmoothB, 0, BS_NONE, Pose::Force, 1148), "start seqSmoothB");
    for(uint64_t t = 1148; t <= 1228; t += 16) {
      lazyP.update(t, true);
      eagerOracle.update(t, true);
      checkPoseParity("stopAnim atEase parity");
      }

    // OriginReplay parity
    {
      Pose repL = PoseAnimBlendLazyContract::makeOriginReplay(lazyP);
      Pose repE = PoseAnimBlendLazyContract::makeOriginReplay(eagerOracle);
      require(poseTransformsExact(repL, repE), "OriginReplay ctor parity");
      PoseAnimBlendLazyContract::copyOriginReplay(repL, lazyP);
      PoseAnimBlendLazyContract::copyOriginReplay(repE, eagerOracle);
      require(poseTransformsExact(repL, repE), "copyOriginReplayFrom parity");
    }

    // Save/load parity + ragdoll clearRagdollPose(true) + applyRagdollReturn() + saveRagdollRecovery/loadRagdollRecovery
    std::vector<uint8_t> lazySaveBytes, eagerSaveBytes;
    {
      Tempest::MemWriter w(lazySaveBytes);
      SaveArchive out(w);
      out.setEntry("pose");
      lazyP.save(out);
    }
    {
      Tempest::MemWriter w(eagerSaveBytes);
      SaveArchive out(w);
      out.setEntry("pose");
      eagerOracle.save(out);
    }
    require(readArchiveEntryPayload(lazySaveBytes, "pose") ==
            readArchiveEntryPayload(eagerSaveBytes, "pose"),
            "Pose::save payload parity");

    // Ragdoll return parity
    std::vector<Tempest::Matrix4x4> phys(lazyP.transform(), lazyP.transform() + lazyP.boneCount());
    phys[0].translate(0.f, -15.f, 0.f);
    phys[1].rotateOY(18.f);
    require(lazyP.setRagdollPose(&skel45, phys, {0, 1}) &&
            eagerOracle.setRagdollPose(&skel45, phys, {0, 1}), "setRagdollPose parity");
    lazyP.update(1244, true);
    eagerOracle.update(1244, true);
    checkPoseParity("ragdoll active parity");

    lazyP.clearRagdollPose(true, 1260);
    eagerOracle.clearRagdollPose(true, 1260);
    for(uint64_t t = 1276; t <= 1800 && (lazyP.isRagdollBlending() || eagerOracle.isRagdollBlending()); t += 16) {
      lazyP.update(t, true);
      eagerOracle.update(t, true);
      checkPoseParity("ragdoll return parity");
      if(t == 1308) {
        std::vector<uint8_t> rZipL, rZipE;
        {
          Tempest::MemWriter w(rZipL);
          SaveArchive out(w);
          out.setEntry("rec");
          lazyP.saveRagdollRecovery(out);
        }
        {
          Tempest::MemWriter w(rZipE);
          SaveArchive out(w);
          out.setEntry("rec");
          eagerOracle.saveRagdollRecovery(out);
        }
        require(readArchiveEntryPayload(rZipL, "rec") == readArchiveEntryPayload(rZipE, "rec"),
                "saveRagdollRecovery payload parity");
        }
      }
    }
  }

// ============================================================================
// 5. Paired Before/After Interleaved Microbenchmarks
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

void benchRig(size_t boneCount, const char* label) {
  constexpr size_t Rounds = 21;
  constexpr size_t Batch  = 16;

  const Skeleton skelA = makeHumanoidSkeleton(boneCount, std::string("BENCH_A_") + label, boneCount >= 65, true);
  const Skeleton skelB = makeHumanoidSkeleton(boneCount, std::string("BENCH_B_") + label, boneCount >= 65, true);
  primeSkeletonCaches(&skelA);
  primeSkeletonCaches(&skelB);

  const Animation::Sequence seqA = makeSyntheticSequence(skelA, "S_BENCH_A", Animation::Loop, 10, 25.f, 0.2f);
  const Animation::Sequence seqB = makeSyntheticSequence(skelA, "S_BENCH_B", Animation::Loop, 10, 25.f, 1.3f);
  AnimationSolver solver;
  solver.setSkeleton(&skelA);

  std::vector<AnimBlend::Sample> rawA(boneCount), rawB(boneCount), outBuf(boneCount);
  for(size_t i = 0; i < boneCount; ++i) {
    rawA[i] = seqA.data->samples[i];
    rawB[i] = seqB.data->samples[boneCount + i];
    }

  // --- Allocation & Heap Byte Measurements ---
  uint64_t createBA = 0, createBB = 0, createAA = 0, createAB = 0;
  {
    BaselineEagerPoseProxy bp;
    {
      ScopedAllocCounter c(createBA, createBB);
      bp.setSkeleton(&skelA);
    }
    Pose ap;
    {
      ScopedAllocCounter c(createAA, createAB);
      ap.setSkeleton(&skelA);
    }
    doNotOptimize(bp.pose.bone(0));
    doNotOptimize(ap.bone(0));
  }

  uint64_t copyBA = 0, copyBB = 0, copyAA = 0, copyAB = 0;
  {
    BaselineEagerPoseProxy bSrc;
    bSrc.setSkeleton(&skelA);
    Pose aSrc;
    aSrc.setSkeleton(&skelA);
    {
      ScopedAllocCounter c(copyBA, copyBB);
      BaselineEagerPoseProxy bCopy(bSrc);
      doNotOptimize(bCopy.pose.bone(0));
    }
    {
      ScopedAllocCounter c(copyAA, copyAB);
      Pose aCopy(aSrc);
      doNotOptimize(aCopy.bone(0));
    }
  }

  uint64_t steadyBA = 0, steadyBB = 0, steadyAA = 0, steadyAB = 0;
  {
    BaselineEagerPoseProxy bp;
    {
      ScopedAllocCounter c(steadyBA, steadyBB);
      bp.setSkeleton(&skelA);
      bp.startAnim(solver, &seqA, 0, BS_NONE, Pose::Force, 1000);
      for(uint64_t f = 0; f < 16; ++f)
        bp.update(1000u + f * 16u, f == 0, &seqA, 1000u);
    }
    Pose ap;
    {
      ScopedAllocCounter c(steadyAA, steadyAB);
      ap.setSkeleton(&skelA);
      ap.startAnim(solver, &seqA, 0, BS_NONE, Pose::Force, 1000);
      for(uint64_t f = 0; f < 16; ++f)
        ap.update(1000u + f * 16u, f == 0);
    }
    doNotOptimize(bp.pose.bone(0));
    doNotOptimize(ap.bone(0));
  }

  uint64_t warmBA = 0, warmBB = 0, warmAA = 0, warmAB = 0;
  {
    BaselineEagerPoseProxy bp;
    bp.setSkeleton(&skelA);
    Pose ap;
    ap.setSkeleton(&skelA);
    {
      ScopedAllocCounter c(warmBA, warmBB);
      bp.setSkeleton(&skelB);
    }
    {
      ScopedAllocCounter c(warmAA, warmAB);
      ap.setSkeleton(&skelB);
    }
    doNotOptimize(bp.pose.bone(0));
    doNotOptimize(ap.bone(0));
  }

  uint64_t switchBA = 0, switchBB = 0, switchAA = 0, switchAB = 0;
  {
    // Measure cold reset(N) + drive + apply + switch (alloc counts for BlendSlab + off vs cur+drv+off+last)
    {
      BaselineInlineAnimBlend bTmp;
      ScopedAllocCounter c(switchBA, switchBB);
      bTmp.reset(boneCount);
      for(size_t i = 0; i < boneCount; ++i)
        bTmp.drive(i, seqA, 1000, rawA[i], rawA[i], 25.f);
      bTmp.apply(rawA.data(), outBuf.data(), boneCount, 1000);
      for(size_t i = 0; i < boneCount; ++i)
        bTmp.drive(i, seqB, 1016, rawB[i], rawB[i], 25.f);
      bTmp.apply(rawB.data(), outBuf.data(), boneCount, 1016);
      doNotOptimize(outBuf[0]);
    }
    {
      AnimBlend aTmp;
      ScopedAllocCounter c(switchAA, switchAB);
      aTmp.reset(boneCount);
      for(size_t i = 0; i < boneCount; ++i)
        aTmp.drive(i, seqA, 1000, rawA[i], rawA[i], 25.f);
      aTmp.apply(rawA.data(), outBuf.data(), boneCount, 1000);
      for(size_t i = 0; i < boneCount; ++i)
        aTmp.drive(i, seqB, 1016, rawB[i], rawB[i], 25.f);
      aTmp.apply(rawB.data(), outBuf.data(), boneCount, 1016);
      doNotOptimize(outBuf[0]);
    }
  }

  if(kCanCountAllocs) {
    require(createBA == 5 && createAA == 1, "create_bind_idle must reduce allocs from 5 to 1");
    require(createAB * 100 <= createBB * 27, "create_bind_idle must save >= 73% total heap bytes (~74.2% actual)");
    require(copyBA == 5 && copyAA == 1, "idle_pose_copy must reduce allocs from 5 to 1");
    require(warmBA == 0 && warmAA == 0,
            "same-size warm_rebind must do 0 allocs in both baseline and after (deferred reset skips 4x assign)");
    require(steadyBA == 5 && steadyAA == 3 && steadyAB < steadyBB,
            "steady_single_anim must reduce allocs (5 -> 3) and heap bytes");
    require(switchAA + 2 == switchBA && switchAB <= switchBB + 16,
            "cold_switch_blend must reduce AnimBlend allocs by 2 (cur/drv/last -> single BlendSlab)");
    }

  // --- Interleaved A/B/B/A Timing Loops ---
  std::vector<double> createB(Rounds), createA(Rounds);
  std::vector<double> copyB(Rounds),   copyA(Rounds);
  std::vector<double> steadyB(Rounds), steadyA(Rounds);
  std::vector<double> warmB(Rounds),   warmA(Rounds);
  std::vector<double> switchB(Rounds), switchA(Rounds);

  std::vector<BaselineEagerPoseProxy> poolCreateB(Batch), poolWarmB(Batch);
  std::vector<Pose>                   poolCreateA(Batch), poolWarmA(Batch);
  for(size_t i = 0; i < Batch; ++i) {
    poolWarmB[i].setSkeleton(&skelA);
    poolWarmA[i].setSkeleton(&skelA);
    }

  BaselineEagerPoseProxy idleSrcB;
  idleSrcB.setSkeleton(&skelA);
  Pose idleSrcA;
  idleSrcA.setSkeleton(&skelA);

  auto runCreateB = [&]() {
    return measureBatchNs(Batch, [&](size_t i) {
      poolCreateB[i].setSkeleton(nullptr);
      poolCreateB[i].setSkeleton(&skelA);
      doNotOptimize(poolCreateB[i].pose.bone(0));
      });
    };
  auto runCreateA = [&]() {
    return measureBatchNs(Batch, [&](size_t i) {
      poolCreateA[i].setSkeleton(nullptr);
      poolCreateA[i].setSkeleton(&skelA);
      doNotOptimize(poolCreateA[i].bone(0));
      });
    };

  auto runCopyB = [&]() {
    return measureBatchNs(Batch, [&](size_t) {
      BaselineEagerPoseProxy cp(idleSrcB);
      doNotOptimize(cp.pose.bone(0));
      });
    };
  auto runCopyA = [&]() {
    return measureBatchNs(Batch, [&](size_t) {
      Pose cp(idleSrcA);
      doNotOptimize(cp.bone(0));
      });
    };

  auto runSteadyB = [&]() {
    return measureBatchNs(Batch, [&](size_t) {
      BaselineEagerPoseProxy bp;
      bp.setSkeleton(&skelA);
      bp.startAnim(solver, &seqA, 0, BS_NONE, Pose::Force, 1000);
      for(uint64_t f = 0; f < 16; ++f)
        bp.update(1000u + f * 16u, f == 0, &seqA, 1000u);
      doNotOptimize(bp.pose.bone(0));
      });
    };
  auto runSteadyA = [&]() {
    return measureBatchNs(Batch, [&](size_t) {
      Pose ap;
      ap.setSkeleton(&skelA);
      ap.startAnim(solver, &seqA, 0, BS_NONE, Pose::Force, 1000);
      for(uint64_t f = 0; f < 16; ++f)
        ap.update(1000u + f * 16u, f == 0);
      doNotOptimize(ap.bone(0));
      });
    };

  auto runWarmB = [&]() {
    return measureBatchNs(Batch, [&](size_t i) {
      poolWarmB[i].setSkeleton((i & 1u) ? &skelA : &skelB);
      doNotOptimize(poolWarmB[i].pose.bone(0));
      });
    };
  auto runWarmA = [&]() {
    return measureBatchNs(Batch, [&](size_t i) {
      poolWarmA[i].setSkeleton((i & 1u) ? &skelA : &skelB);
      doNotOptimize(poolWarmA[i].bone(0));
      });
    };

  auto runSwitchB = [&]() {
    return measureBatchNs(Batch, [&](size_t) {
      BaselineInlineAnimBlend bb;
      bb.reset(boneCount);
      for(size_t i = 0; i < boneCount; ++i)
        bb.drive(i, seqA, 1000, rawA[i], rawA[i], 25.f);
      bb.apply(rawA.data(), outBuf.data(), boneCount, 1000);
      for(size_t i = 0; i < boneCount; ++i)
        bb.drive(i, seqB, 1016, rawB[i], rawB[i], 25.f);
      bb.apply(rawB.data(), outBuf.data(), boneCount, 1016);
      doNotOptimize(outBuf[0]);
      });
    };
  auto runSwitchA = [&]() {
    return measureBatchNs(Batch, [&](size_t) {
      AnimBlend ab;
      ab.reset(boneCount);
      for(size_t i = 0; i < boneCount; ++i)
        ab.drive(i, seqA, 1000, rawA[i], rawA[i], 25.f);
      ab.apply(rawA.data(), outBuf.data(), boneCount, 1000);
      for(size_t i = 0; i < boneCount; ++i)
        ab.drive(i, seqB, 1016, rawB[i], rawB[i], 25.f);
      ab.apply(rawB.data(), outBuf.data(), boneCount, 1016);
      doNotOptimize(outBuf[0]);
      });
    };

  // Warmup
  doNotOptimize(runCreateB()); doNotOptimize(runCreateA());
  doNotOptimize(runCopyB());   doNotOptimize(runCopyA());
  doNotOptimize(runSteadyB()); doNotOptimize(runSteadyA());
  doNotOptimize(runWarmB());   doNotOptimize(runWarmA());
  doNotOptimize(runSwitchB()); doNotOptimize(runSwitchA());

  for(size_t r = 0; r < Rounds; ++r) {
    if((r % 2) == 0) {
      createA[r] = runCreateA(); createB[r] = runCreateB();
      copyA[r]   = runCopyA();   copyB[r]   = runCopyB();
      steadyA[r] = runSteadyA(); steadyB[r] = runSteadyB();
      warmA[r]   = runWarmA();   warmB[r]   = runWarmB();
      switchA[r] = runSwitchA(); switchB[r] = runSwitchB();
      } else {
      createB[r] = runCreateB(); createA[r] = runCreateA();
      copyB[r]   = runCopyB();   copyA[r]   = runCopyA();
      steadyB[r] = runSteadyB(); steadyA[r] = runSteadyA();
      warmB[r]   = runWarmB();   warmA[r]   = runWarmA();
      switchB[r] = runSwitchB(); switchA[r] = runSwitchA();
      }
    }

  const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                            uint64_t bA, uint64_t bB, uint64_t aA, uint64_t aB) {
    const Stats sb = computeStats(b);
    const Stats sa = computeStats(a);
    std::printf("  %-22s before p50=%9.1f ns (p95=%9.1f ns, %llu allocs/%llu B) | "
                "after p50=%9.1f ns (p95=%9.1f ns, %llu allocs/%llu B)\n",
                op, sb.p50Ns, sb.p95Ns,
                static_cast<unsigned long long>(bA), static_cast<unsigned long long>(bB),
                sa.p50Ns, sa.p95Ns,
                static_cast<unsigned long long>(aA), static_cast<unsigned long long>(aB));
    };

  std::printf("[bench pose_animblend_lazy %s (%zu bones)] (%zu interleaved rounds, batch=%zu):\n",
              label, boneCount, Rounds, Batch);
  printRow("create_bind_idle",   createB, createA, createBA, createBB, createAA, createAB);
  printRow("idle_pose_copy",     copyB,   copyA,   copyBA,   copyBB,   copyAA,   copyAB);
  printRow("steady_single_anim", steadyB, steadyA, steadyBA, steadyBB, steadyAA, steadyAB);
  printRow("warm_rebind",        warmB,   warmA,   warmBA,   warmBB,   warmAA,   warmAB);
  printRow("cold_switch_blend",  switchB, switchA, switchBA, switchBB, switchAA, switchAB);
  }

void testPairedBeforeAfterBenchmark() {
  benchRig(45,  "humanoid_45");
  benchRig(65,  "humanoid_65");
  benchRig(110, "xsoma_110");
  std::printf("Scope note: metrics apply strictly to isolated Pose/AnimBlend footprint, heap allocations, "
              "and synthetic-rig microbenchmarks; do not extrapolate to full-game FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  testLayoutAndFootprint();
  testZeroAllocIdleAndDeferredResetInvariants();
  testLazyOffsetsReuseResetAndClear();
  testBitForBitParityVsBaseline();
  testPairedBeforeAfterBenchmark();
  std::printf("Pose lazy AnimBlend & compact BlendSlab contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
