#include "asset/modeltypes.h"
#include "game/serialize.h"
#include "graphics/mesh/aim.h"
#include "graphics/mesh/aimframe.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/flinch.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/lean.h"
#include "graphics/mesh/leanaccel.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/quiverhand.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/skeletonprofile.h"
#include "graphics/mesh/xsoma_pose.h"
#include "physics/dynamicworld.h"

#include <Tempest/Matrix4x4>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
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
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<Gaze> && std::is_copy_assignable_v<Gaze>,
              "Gaze must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Gaze> && std::is_nothrow_move_assignable_v<Gaze>,
              "Gaze must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Flinch> && std::is_copy_assignable_v<Flinch>,
              "Flinch must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Flinch> && std::is_nothrow_move_assignable_v<Flinch>,
              "Flinch must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Lean> && std::is_copy_assignable_v<Lean>,
              "Lean must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Lean> && std::is_nothrow_move_assignable_v<Lean>,
              "Lean must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Aim> && std::is_copy_assignable_v<Aim>,
              "Aim must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Aim> && std::is_nothrow_move_assignable_v<Aim>,
              "Aim must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<QuiverHand> && std::is_copy_assignable_v<QuiverHand>,
              "QuiverHand must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<QuiverHand> && std::is_nothrow_move_assignable_v<QuiverHand>,
              "QuiverHand must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must support nothrow move semantics");

struct SmallRigsContract final {
  static const void* rigPtr(const Gaze& g)       { return g.rig.get(); }
  static const void* rigPtr(const Flinch& f)     { return f.rig.get(); }
  static const void* rigPtr(const Lean& l)       { return l.rig.get(); }
  static const void* rigPtr(const Aim& a)        { return a.rig.get(); }
  static const void* rigPtr(const QuiverHand& q) { return q.rig.get(); }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_SMALL_RIGS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_SMALL_RIGS_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_SMALL_RIGS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_SMALL_RIGS_HAS_ASAN)
#  define GOTHIC_SMALL_RIGS_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_SMALL_RIGS_HAS_ASAN == 0);

#if !GOTHIC_SMALL_RIGS_HAS_ASAN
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

#if !GOTHIC_SMALL_RIGS_HAS_ASAN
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
constexpr double kED  = 2.7182818284590452354;
constexpr float  kDeg = float(kPiD) / 180.f;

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

struct EnableAllRigsGuard final {
  bool gPrev, fPrev, lPrev, aPrev;
  EnableAllRigsGuard()
    : gPrev(Gaze::isEnabled()), fPrev(Flinch::isEnabled()),
      lPrev(Lean::isEnabled()), aPrev(Aim::isEnabled()) {
    Gaze::setEnabled(true);
    Flinch::setEnabled(true);
    Lean::setEnabled(true);
    Aim::setEnabled(true);
    }
  ~EnableAllRigsGuard() {
    Gaze::setEnabled(gPrev);
    Flinch::setEnabled(fPrev);
    Lean::setEnabled(lPrev);
    Aim::setEnabled(aPrev);
    }
  EnableAllRigsGuard(const EnableAllRigsGuard&)            = delete;
  EnableAllRigsGuard& operator=(const EnableAllRigsGuard&) = delete;
  };

// ============================================================================
// Exact pre-change baseline oracles from HEAD (419e5e865)
// ============================================================================

class BaselineGaze final {
  public:
    void setSkeleton(const Skeleton* sk) {
      *this = BaselineGaze();
      if(sk == nullptr)
        return;

      auto& nodes = sk->nodes;
      auto isUnder = [&](size_t id, size_t root) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == root)
            return true;
        return false;
        };
      auto tree = [&](size_t root, std::vector<size_t>& out) {
        for(size_t i = 0; root != size_t(-1) && i < nodes.size(); ++i)
          if(isUnder(i, root))
            out.push_back(i);
        };

      lthigh = sk->findRole(BoneRole::LeftThigh);
      rthigh = sk->findRole(BoneRole::RightThigh);
      head   = sk->findRole(BoneRole::Head);
      chest  = sk->findRole(BoneRole::Chest);
      waist  = sk->findRole(BoneRole::Spine1);
      if(waist == chest)
        waist = size_t(-1);
      if(head == size_t(-1))
        return;
      if(chest != size_t(-1) && !isUnder(head, chest))
        chest = size_t(-1);
      if(waist != size_t(-1) && (chest == size_t(-1) || !isUnder(chest, waist)))
        waist = size_t(-1);
      tree(head, headTree);
      tree(chest, chestTree);
      tree(waist, waistTree);

      if(lthigh != size_t(-1) && rthigh != size_t(-1) && sk->tr.size() == nodes.size()) {
        const Tempest::Vec3 f = hipsForward(IkMath::position(sk->tr[lthigh]), IkMath::position(sk->tr[rthigh]));
        if(IkMath::length(f) > 1.f) {
          const Tempest::Vec3 fn = IkMath::normalize(Tempest::Vec3(f.x, 0, f.z));
          float best = 0;
          for(int k = 0; k < 3; ++k) {
            const float c = IkMath::dot(axis(sk->tr[head], k), fn);
            if(std::abs(c) > std::abs(best)) {
              best     = c;
              faceAxis = k;
              faceSign = c > 0 ? 1.f : -1.f;
              }
            }
          faceFixed = std::abs(best) > FaceAxisCos;
          if(!faceFixed)
            faceAxis = -1;
          }
        float up = 0;
        for(int k = 0; faceFixed && k < 3; ++k) {
          const float c = axis(sk->tr[head], k).y;
          if(k != faceAxis && std::abs(c) > std::abs(up)) {
            up     = c;
            upAxis = k;
            upSign = c > 0 ? 1.f : -1.f;
            }
          }
        if(std::abs(up) <= FaceAxisCos)
          upAxis = -1;
        }
      valid = true;
      }

    bool     isValid() const { return valid; }
    bool     isActive() const { return weight > 0.f; }
    bool     isIdle() const { return weight <= 0.f && steadyW <= 0.f && talk.x == 0.f && talk.y == 0.f && talk.z == 0.f && !tracking; }
    uint32_t shiftCount() const { return shifts; }

    void clear() {
      source    = Gaze::Source::None;
      tracking  = false;
      weight    = 0.f;
      yaw       = 0.f;
      pitch     = 0.f;
      yawGoal   = 0.f;
      pitchGoal = 0.f;
      lastGoal  = 0.f;
      steadyW   = 0.f;
      talk      = {};
      for(float& p : parts)
        p = 0.f;
      }

    bool update(const Gaze::Input& in) {
      if(!valid)
        return false;

      const float dt      = float(in.dt) / 1000.f;
      bool        changed = false;
      bool        on      = in.active && Gaze::isEnabled();
      const bool  hold    = in.steady && Gaze::isEnabled();
      headOnly = in.headOnly;
      if(in.talk.x != talk.x || in.talk.y != talk.y || in.talk.z != talk.z) {
        talk    = in.talk;
        changed = true;
        }
      if(on)
        source = in.source;

      npcForward = IkMath::normalize(Tempest::Vec3(in.forward.x, 0, in.forward.z));
      eyes       = in.eyes;
      eyesAt     = in.eyesAt;
      if(!on && (hold || steadyW > 0.f)) {
        const Tempest::Vec3 f = IkMath::length(hips) > 0.5f ? hips : npcForward;
        if(IkMath::length(f) > 0.5f)
          forward = f;
        }
      if(on) {
        const Tempest::Vec3 f = IkMath::length(hips) > 0.5f ? hips : npcForward;
        if(tracking && weight > 0.f && IkMath::length(f) > 0.5f && IkMath::length(forward) > 0.5f) {
          const float turn = yawBetween(forward, f);
          if(turn != 0.f) {
            yaw    -= turn;
            changed = true;
            }
          }
        forward = f;
        target  = in.target;
        const Tempest::Vec3 d  = target - (eyes && eyesKnown ? eyesPos : headPos);
        const Tempest::Vec3 dh = Tempest::Vec3(d.x, 0, d.z);
        const float         y  = IkMath::length(dh) > 1.f ? yawBetween(forward, IkMath::normalize(dh)) : 0.f;
        if(IkMath::length(dh) <= 1.f || IkMath::length(forward) < 0.5f || std::abs(y) > GiveUp) {
          on = false;
          } else {
          const float maxYaw = headOnly ? MaxHeadYaw : MaxHeadYaw + MaxChestYaw + MaxWaistYaw;
          yawGoal   = std::clamp(y, -maxYaw, maxYaw);
          pitchGoal = std::clamp(std::atan2(d.y, IkMath::length(dh)), -MaxPitchDown, MaxPitchUp);
          yaw       = std::clamp(yaw, -maxYaw, maxYaw);
          }
        }
      if(on != tracking || (on && std::abs(yawGoal - lastGoal) > ShiftJump))
        ++shifts;
      lastGoal = yawGoal;
      tracking = on;

      const float prevAp = animPitchLp;
      animPitchLp += (animPitch - animPitchLp) * (1.f - std::exp(-dt / AnimLag));
      if((weight > 0.f || steadyW > 0.f) && std::abs(animPitchLp - prevAp) > Snap * 0.1f)
        changed = true;

      const float prevS = steadyW;
      steadyW = hold ? std::min(1.f, steadyW + dt / SteadyIn) : std::max(0.f, steadyW - dt / SteadyOut);
      if(hold && std::abs(animRoll) < SteadyNone && std::abs(animPitch - animPitchLp) < SteadyNone &&
         (weight >= 1.f || (std::abs(animYaw) < SteadyNone && std::abs(animPitch) < SteadyNone)))
        steadyW = 1.f;
      if(steadyW != prevS)
        changed = true;

      const float prevW = weight;
      const float angle = std::max(std::abs(on && prevW <= 0.f ? yawGoal : yaw), Snap);
      const float dw    = std::min(dt / BlendTime, MaxTurnSpeed * dt / angle);
      if(on)
        weight = std::min(1.f, weight + dw);
      else
        weight = std::max(0.f, weight - dw);
      if(weight != prevW)
        changed = true;
      if(weight <= 0.f) {
        yaw    = 0;
        pitch  = 0;
        source = Gaze::Source::None;
        return changed;
        }
      if(prevW <= 0.f) {
        yaw   = yawGoal;
        pitch = pitchGoal;
        return true;
        }
      if(on) {
        const float k = 1.f - std::exp(-TurnRate * dt);
        approach(yaw,   yawGoal,   k, MaxTrackSpeed * dt, changed);
        approach(pitch, pitchGoal, k, MaxTrackSpeed * dt, changed);
        }
      return changed;
      }

    void syncFromSkeleton(const Tempest::Matrix4x4* tr, size_t numBones) {
      if(!valid || head >= numBones || (!headTree.empty() && headTree.back() >= numBones) ||
         (!chestTree.empty() && chestTree.back() >= numBones) || (!waistTree.empty() && waistTree.back() >= numBones))
        return;
      headPos = IkMath::position(tr[head]);
      hips    = {};
      if(lthigh < numBones && rthigh < numBones) {
        const Tempest::Vec3 f = hipsForward(IkMath::position(tr[lthigh]), IkMath::position(tr[rthigh]));
        if(IkMath::length(f) > 1.f)
          hips = IkMath::normalize(f);
        }
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones) {
      if(!valid || head >= numBones || (!headTree.empty() && headTree.back() >= numBones) ||
         (!chestTree.empty() && chestTree.back() >= numBones) || (!waistTree.empty() && waistTree.back() >= numBones))
        return;
      headPos = IkMath::position(tr[head]);
      hips    = {};
      if(lthigh < numBones && rthigh < numBones) {
        const Tempest::Vec3 f = hipsForward(IkMath::position(tr[lthigh]), IkMath::position(tr[rthigh]));
        if(IkMath::length(f) > 1.f)
          hips = IkMath::normalize(f);
        }

      if(weight <= 0.f && steadyW <= 0.f && !tracking && talk.x == 0.f && talk.y == 0.f && talk.z == 0.f) {
        parts[0] = parts[1] = parts[2] = 0;
        error    = -1;
        return;
        }

      if(!faceFixed && IkMath::length(forward) > 0.5f) {
        float best = 0;
        int   ax   = -1;
        for(int k = 0; k < 3; ++k) {
          const float c = IkMath::dot(axis(tr[head], k), forward);
          if(std::abs(c) > std::abs(best)) {
            best = c;
            ax   = k;
            }
          }
        if(faceAxis < 0 || std::abs(best) > FaceAxisCos) {
          faceAxis = ax;
          faceSign = best > 0 ? 1.f : -1.f;
          }
        }

      if(faceAxis >= 0 && IkMath::length(forward) > 0.5f) {
        const Tempest::Vec3 fa = axis(tr[head], faceAxis) * faceSign;
        const Tempest::Vec3 fh = Tempest::Vec3(fa.x, 0, fa.z);
        animYaw   = std::abs(fa.y) < MaxFaceDown ? yawBetween(forward, IkMath::normalize(fh)) : 0.f;
        animPitch = std::asin(std::clamp(fa.y, -1.f, 1.f));
        animRoll  = upAxis >= 0 ? tiltOf(fa, axis(tr[head], upAxis) * upSign) : 0.f;
        }

      parts[0] = parts[1] = parts[2] = 0;
      error    = -1;
      const float steady = smooth(steadyW);
      const float take   = std::max(weight, steady);
      if(take > 0.f) {
        const float y     = yaw * weight;
        const float p     = pitch * weight;
        const float maxAp = MaxAnimPitch + (MaxSteadyPitch - MaxAnimPitch) * steady;
        const float ay    = std::clamp(animYaw, -MaxAnimYaw, MaxAnimYaw) * take;
        const float ap    = std::clamp(animPitchLp + (animPitch - animPitchLp) * steady, -maxAp, maxAp) * take;
        float hy = std::clamp(y * (headOnly || chest == size_t(-1) ? 1.f : HeadShare), -MaxHeadYaw, MaxHeadYaw);
        float cy = 0, wy = 0;
        if(!headOnly && chest != size_t(-1)) {
          const float rest = y - hy;
          cy = std::clamp(rest * (waist == size_t(-1) ? 1.f : 0.55f), -MaxChestYaw, MaxChestYaw);
          wy = waist == size_t(-1) ? 0.f : std::clamp(rest - cy, -MaxWaistYaw, MaxWaistYaw);
          hy = std::clamp(y - cy - wy, -MaxHeadYaw, MaxHeadYaw);
          }
        if(wy != 0.f)
          IkMath::rotateAbout(tr, waistTree, IkMath::axisAngle(IkMath::Up, wy), IkMath::position(tr[waist]));
        if(cy != 0.f)
          IkMath::rotateAbout(tr, chestTree, IkMath::axisAngle(IkMath::Up, cy), IkMath::position(tr[chest]));
        hy -= ay;
        if(hy != 0.f)
          IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(IkMath::Up, hy), IkMath::position(tr[head]));

        const Tempest::Vec3 f   = IkMath::mul(IkMath::axisAngle(IkMath::Up, y), forward);
        const Tempest::Vec3 lat = IkMath::normalize(IkMath::cross(f, IkMath::Up));
        const float         cp  = (headOnly || chest == size_t(-1)) ? 0.f : p * ChestPitch;
        const float         hp  = p - cp - ap;
        if(cp != 0.f)
          IkMath::rotateAbout(tr, chestTree, IkMath::axisAngle(lat, cp), IkMath::position(tr[chest]));
        if(hp != 0.f)
          IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(lat, hp), IkMath::position(tr[head]));

        parts[0] = hy;
        parts[1] = cy;
        parts[2] = wy;
        }

      if(steady > 0.f && upAxis >= 0 && faceAxis >= 0) {
        const Tempest::Vec3 fa = axis(tr[head], faceAxis) * faceSign;
        const float         r  = std::clamp(tiltOf(fa, axis(tr[head], upAxis) * upSign), -MaxSteadyRoll, MaxSteadyRoll) * steady;
        if(r != 0.f)
          IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(fa, -r), IkMath::position(tr[head]));
        }

      if(talk.x != 0.f || talk.y != 0.f || talk.z != 0.f) {
        const Tempest::Vec3 body = IkMath::length(forward) > 0.5f ? forward : npcForward;
        if(IkMath::length(body) > 0.5f) {
          const Tempest::Vec3 f   = IkMath::mul(IkMath::axisAngle(IkMath::Up, yaw * weight), body);
          const Tempest::Vec3 lat = IkMath::normalize(IkMath::cross(f, IkMath::Up));
          const Tempest::Vec3 at  = IkMath::position(tr[head]);
          if(talk.y != 0.f)
            IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(IkMath::Up, talk.y), at);
          if(talk.x != 0.f)
            IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(lat, talk.x), at);
          if(talk.z != 0.f)
            IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(f, talk.z), at);
          }
        }

      eyesKnown = eyes;
      if(eyes) {
        eyesPos = eyesAt;
        tr[head].project(eyesPos);
        }
      if(faceAxis >= 0) {
        facing = axis(tr[head], faceAxis) * faceSign;
        roll   = upAxis >= 0 ? tiltOf(facing, axis(tr[head], upAxis) * upSign) : 0.f;
        const Tempest::Vec3 d = IkMath::normalize(target - (eyesKnown ? eyesPos : IkMath::position(tr[head])));
        if(weight > 0.f && IkMath::length(d) > 0.5f)
          error = std::acos(std::clamp(IkMath::dot(facing, d), -1.f, 1.f)) / kDeg;
        }
      }

    void probe(Gaze::Probe& p) const {
      p.valid     = valid;
      p.active    = weight > 0.f;
      p.source    = source;
      p.weight    = weight;
      p.yaw       = yaw / kDeg;
      p.pitch     = pitch / kDeg;
      p.yawGoal   = yawGoal / kDeg;
      p.pitchGoal = pitchGoal / kDeg;
      p.error     = error;
      p.headYaw   = parts[0] / kDeg;
      p.chestYaw  = parts[1] / kDeg;
      p.waistYaw  = parts[2] / kDeg;
      p.animYaw   = animYaw / kDeg;
      p.animPitch = animPitch / kDeg;
      p.animRoll  = animRoll / kDeg;
      p.roll      = roll / kDeg;
      p.steady    = steadyW;
      p.hipsYaw   = IkMath::length(hips) > 0.5f && IkMath::length(npcForward) > 0.5f
                      ? yawBetween(npcForward, hips) / kDeg
                      : 0.f;
      p.head   = headPos;
      p.facing = facing;
      p.target = target;
      }

  private:
    static constexpr float MaxHeadYaw     = 65.f * kDeg;
    static constexpr float MaxChestYaw    = 25.f * kDeg;
    static constexpr float MaxWaistYaw    = 20.f * kDeg;
    static constexpr float HeadShare      = 0.7f;
    static constexpr float GiveUp         = 150.f * kDeg;
    static constexpr float MaxPitchUp     = 30.f * kDeg;
    static constexpr float MaxPitchDown   = 35.f * kDeg;
    static constexpr float ChestPitch     = 0.25f;
    static constexpr float TurnRate       = 6.f;
    static constexpr float BlendTime      = 0.4f;
    static constexpr float MaxTurnSpeed   = 180.f * kDeg;
    static constexpr float MaxTrackSpeed  = 270.f * kDeg;
    static constexpr float MaxAnimYaw     = 50.f * kDeg;
    static constexpr float AnimLag        = 0.12f;
    static constexpr float MaxAnimPitch   = 30.f * kDeg;
    static constexpr float MaxSteadyPitch = 45.f * kDeg;
    static constexpr float MaxSteadyRoll  = 45.f * kDeg;
    static constexpr float SteadyIn       = 0.15f;
    static constexpr float SteadyNone     = 0.3f * kDeg;
    static constexpr float SteadyOut      = 0.25f;
    static constexpr float FaceAxisCos    = 0.85f;
    static constexpr float MaxFaceDown    = 0.8f;
    static constexpr float Snap           = 0.002f;
    static constexpr float ShiftJump      = 15.f * kDeg;

    static void approach(float& v, float tgt, float k, float maxStep, bool& changed) {
      float nv = v + std::clamp((tgt - v) * k, -maxStep, maxStep);
      if(std::abs(tgt - nv) < Snap)
        nv = tgt;
      if(nv != v)
        changed = true;
      v = nv;
      }

    static Tempest::Vec3 axis(const Tempest::Matrix4x4& m, int k) {
      return IkMath::normalize(Tempest::Vec3(m.at(k, 0), m.at(k, 1), m.at(k, 2)));
      }

    static float smooth(float w) { return w * w * (3.f - 2.f * w); }

    static float tiltOf(const Tempest::Vec3& face, const Tempest::Vec3& up) {
      const Tempest::Vec3 fh = Tempest::Vec3(face.x, 0, face.z);
      if(IkMath::length(fh) < 0.2f)
        return 0.f;
      const Tempest::Vec3 side    = IkMath::cross(IkMath::Up, IkMath::normalize(fh));
      const Tempest::Vec3 upright = IkMath::normalize(IkMath::cross(face, side));
      return std::atan2(-IkMath::dot(up, side), IkMath::dot(up, upright));
      }

    static Tempest::Vec3 hipsForward(const Tempest::Vec3& left, const Tempest::Vec3& right) {
      const Tempest::Vec3 f = IkMath::cross(IkMath::Up, left - right);
      return Tempest::Vec3(f.x, 0, f.z);
      }

    static float yawBetween(const Tempest::Vec3& a, const Tempest::Vec3& b) {
      return std::atan2(IkMath::dot(IkMath::cross(IkMath::Up, a), b), IkMath::dot(a, b));
      }

    size_t              waist = size_t(-1), chest = size_t(-1), head = size_t(-1);
    size_t              lthigh = size_t(-1), rthigh = size_t(-1);
    std::vector<size_t> waistTree, chestTree, headTree;
    bool                valid    = false;
    bool                headOnly = false;
    Gaze::Source        source   = Gaze::Source::None;
    bool                tracking = false;
    uint32_t            shifts   = 0;
    float               lastGoal = 0;

    float               weight    = 0;
    float               yaw       = 0;
    float               pitch     = 0;
    float               yawGoal   = 0;
    float               pitchGoal = 0;
    Tempest::Vec3       target    = {};
    Tempest::Vec3       forward   = {1, 0, 0};
    Tempest::Vec3       npcForward = {};

    Tempest::Vec3       hips      = {};
    Tempest::Vec3       headPos   = {};
    bool                eyes      = false;
    Tempest::Vec3       eyesAt    = {};
    Tempest::Vec3       eyesPos   = {};
    bool                eyesKnown = false;
    int                 faceAxis  = -1;
    float               faceSign  = 1;
    bool                faceFixed = false;
    int                 upAxis    = -1;
    float               upSign    = 1;
    float               steadyW   = 0;
    float               animRoll  = 0;
    float               roll      = 0;
    float               animYaw   = 0;
    float               animPitch = 0;
    float               animPitchLp = 0;
    float               parts[3]  = {};
    float               error     = -1;
    Tempest::Vec3       facing    = {};
    Tempest::Vec3       talk      = {};
  };

class BaselineFlinch final {
  public:
    void setSkeleton(const Skeleton* sk) {
      *this = BaselineFlinch();
      if(sk == nullptr)
        return;

      auto& nodes = sk->nodes;
      auto find = [&](std::string_view name) {
        for(size_t i = 0; i < nodes.size(); ++i)
          if(nodes[i].name == name)
            return i;
        return size_t(-1);
        };
      auto isUnder = [&](size_t id, size_t root) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == root)
            return true;
        return false;
        };
      auto tree = [&](size_t root, std::vector<size_t>& out) {
        for(size_t i = 0; root != size_t(-1) && i < nodes.size(); ++i)
          if(isUnder(i, root))
            out.push_back(i);
        };
      auto findBone = [&](BoneRole role, std::string_view fallback) {
        const size_t byRole = sk->findRole(role);
        if(byRole < nodes.size())
          return byRole;
        return fallback.empty() ? size_t(-1) : find(fallback);
        };

      waist = findBone(BoneRole::Spine1, "BIP01 SPINE1");
      if(waist == size_t(-1))
        waist = findBone(BoneRole::Spine, "BIP01 SPINE");
      chest = findBone(BoneRole::Chest, "BIP01 SPINE2");
      if(chest == size_t(-1))
        chest = findBone(BoneRole::UpperChest, "");
      head = findBone(BoneRole::Head, "BIP01 HEAD");
      if(head == size_t(-1))
        return;
      if(waist == size_t(-1) || chest == size_t(-1) || !isUnder(chest, waist) || !isUnder(head, chest)) {
        waist = size_t(-1);
        chest = size_t(-1);
        } else {
        tree(waist, waistTree);
        tree(chest, chestTree);
        }
      tree(head, headTree);
      valid = true;
      }

    bool isValid() const { return valid; }
    bool isActive() const { return active(); }

    void bump(const Flinch::Bump& b, const Tempest::Vec3& fwd) {
      if(!valid || b.kind >= Flinch::Bump::KindCount)
        return;
      const Tempest::Vec3 f = IkMath::normalize(Tempest::Vec3(fwd.x, 0, fwd.z));
      if(IkMath::length(f) > 0.5f)
        forward = f;
      const Tempest::Vec3 n = IkMath::normalize(Tempest::Vec3(b.normal.x, 0, b.normal.z));
      const float         s = std::clamp(b.strength, 0.f, 1.f);
      if(IkMath::length(n) < 0.5f || s <= 0.f)
        return;
      const auto& form = Flinch::bumpForm(b.kind);
      const float a    = form.floor + (1.f - form.floor) * s;
      bFreq     = std::max(form.freq, 1.f);
      bDamp     = std::clamp(form.damp, 0.1f, 1.f);
      bHeadFreq = std::max(form.headFreq, 1.f);
      bHeadDamp = std::clamp(form.headDamp, 0.1f, 1.f);

      const Tempest::Vec3 thrown   = (b.kind == Flinch::Bump::Waist || b.kind == Flinch::Bump::Braced) ? n * -1.f : n;
      const Tempest::Vec3 obstacle = b.kind == Flinch::Bump::Pushed ? Tempest::Vec3() : n * -1.f;
      const Tempest::Vec3 axis     = toBody(IkMath::cross(IkMath::Up, thrown), forward);
      bTrunkV += axis * (kickFor(form.trunk * kDeg, bFreq, bDamp) * a);
      float side = toBody(obstacle, forward).z;
      if(b.kind == Flinch::Bump::ShoulderDip && std::abs(side) < 0.35f)
        side = side >= 0.f ? 0.55f : -0.55f;
      bTrunkV += Tempest::Vec3(0, 1, 0) * (-kickFor(form.twist * kDeg, bFreq, bDamp) * a * std::clamp(side, -1.f, 1.f));
      bNeckV  += axis * (-kickFor(form.head * kDeg, bHeadFreq, bHeadDamp) * a);
      bumps++;
      }

    void hit(const Flinch::Hit& h, const Tempest::Vec3& fwd) {
      if(!valid || !Flinch::isEnabled())
        return;
      const Tempest::Vec3 f = IkMath::normalize(Tempest::Vec3(fwd.x, 0, fwd.z));
      if(IkMath::length(f) > 0.5f)
        forward = f;

      Tempest::Vec3 d = IkMath::normalize(Tempest::Vec3(h.dir.x, 0, h.dir.z));
      if(IkMath::length(d) < 0.5f)
        d = forward * -1.f;
      const float s  = std::clamp(h.strength, 0.f, 1.f);
      const float ht = std::clamp(h.height, 0.f, 1.f);

      const Tempest::Vec3 axis = toBody(IkMath::cross(IkMath::Up, d), forward);
      trunkV += axis * (BendKick * s * (0.6f + 0.4f * ht));
      trunkV += Tempest::Vec3(0, 1, 0) * (TwistKick * s * std::clamp(h.twist, -1.f, 1.f));
      neckV  += axis * (HeadKick * s * std::clamp((ht - 0.75f) / 0.25f, 0.f, 1.f));

      hits++;
      lastStrength = s;
      lastHeight   = ht;
      }

    bool update(const Flinch::Input& in) {
      if(!valid)
        return false;
      const Tempest::Vec3 f = IkMath::normalize(Tempest::Vec3(in.forward.x, 0, in.forward.z));
      if(IkMath::length(f) > 0.5f)
        forward = f;
      headOnly = in.headOnly || waist == size_t(-1);
      if(!active())
        return false;
      if(!Flinch::isEnabled()) {
        trunk = trunkV = neck = neckV = Tempest::Vec3();
        if(!bumpActive())
          return true;
        }

      const float dt = float(in.dt) / 1000.f;
      if(dt <= 0.f)
        return false;
      const int   n = std::max(1, int(std::ceil(dt / MaxStep)));
      const float h = dt / float(n);
      for(int i = 0; i < n; ++i) {
        const Tempest::Vec3 at = trunk * (-TrunkFreq * TrunkFreq) - trunkV * (2.f * TrunkDamp * TrunkFreq);
        trunkV += at * h;
        trunk  += trunkV * h;
        const Tempest::Vec3 an = neck * (-NeckFreq * NeckFreq) - neckV * (2.f * NeckDamp * NeckFreq) - at * Inertia;
        neckV  += an * h;
        neck   += neckV * h;
        bTrunkV += (bTrunk * (-bFreq * bFreq) - bTrunkV * (2.f * bDamp * bFreq)) * h;
        bTrunk  += bTrunkV * h;
        bNeckV  += (bNeck * (-bHeadFreq * bHeadFreq) - bNeckV * (2.f * bHeadDamp * bHeadFreq)) * h;
        bNeck   += bNeckV * h;
        }
      clampLength(trunk, MaxTrunk);
      clampLength(neck, MaxNeck);
      clampLength(bTrunk, MaxBumpTrunk);
      clampLength(bNeck, MaxBumpNeck);
      if(IkMath::length(bTrunk) < RestAngle && IkMath::length(bTrunkV) < RestSpeed &&
         IkMath::length(bNeck) < RestAngle && IkMath::length(bNeckV) < RestSpeed)
        bTrunk = bTrunkV = bNeck = bNeckV = Tempest::Vec3();

      if(IkMath::length(trunk) < RestAngle && IkMath::length(trunkV) < RestSpeed &&
         IkMath::length(neck) < RestAngle && IkMath::length(neckV) < RestSpeed)
        trunk = trunkV = neck = neckV = Tempest::Vec3();
      return true;
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones) {
      if(!valid || !active() || headTree.back() >= numBones)
        return;
      const Tempest::Vec3 t  = fromBody(trunk + bTrunk, forward);
      const float         at = IkMath::length(t);
      Tempest::Vec3       n  = fromBody(neck + bNeck, forward);
      if(!headOnly && chestTree.back() < numBones && waistTree.back() < numBones) {
        if(at > 0.f) {
          const Tempest::Vec3 axis = t * (1.f / at);
          IkMath::rotateAbout(tr, waistTree, IkMath::axisAngle(axis, at * WaistShare), IkMath::position(tr[waist]));
          IkMath::rotateAbout(tr, chestTree, IkMath::axisAngle(axis, at * (1.f - WaistShare)), IkMath::position(tr[chest]));
          }
        } else {
        n += t;
        }
      const float an = IkMath::length(n);
      if(an > 0.f)
        IkMath::rotateAbout(tr, headTree, IkMath::axisAngle(n * (1.f / an), an), IkMath::position(tr[head]));
      }

    void probe(Flinch::Probe& p) const {
      p.valid    = valid;
      p.active   = active();
      const Tempest::Vec3 bendB = Tempest::Vec3(trunk.x, 0, trunk.z);
      p.bend     = IkMath::length(bendB) / kDeg;
      const Tempest::Vec3 top = IkMath::cross(fromBody(bendB, forward), IkMath::Up);
      p.bendYaw  = IkMath::length(top) > 1e-5f ? yawBetween(forward, IkMath::normalize(top)) / kDeg : 0.f;
      p.twist    = trunk.y / kDeg;
      p.head     = IkMath::length(neck) / kDeg;
      p.hits     = hits;
      p.strength = lastStrength;
      p.height   = lastHeight;
      p.bumpPitch = bTrunk.z / kDeg;
      p.bumpRoll  = bTrunk.x / kDeg;
      p.bumpTwist = bTrunk.y / kDeg;
      p.bumpHead  = bNeck.z / kDeg;
      p.bumps     = bumps;
      }

  private:
    static constexpr float TrunkFreq    = 11.f;
    static constexpr float TrunkDamp    = 0.85f;
    static constexpr float NeckFreq     = 15.f;
    static constexpr float NeckDamp     = 0.5f;
    static constexpr float Inertia      = 0.9f;
    static constexpr float BendKick     = 8.f;
    static constexpr float TwistKick    = 6.f;
    static constexpr float HeadKick     = 7.f;
    static constexpr float MaxTrunk     = 28.f * kDeg;
    static constexpr float MaxNeck      = 35.f * kDeg;
    static constexpr float WaistShare   = 0.4f;
    static constexpr float MaxStep      = 1.f / 240.f;
    static constexpr float RestAngle    = 0.05f * kDeg;
    static constexpr float RestSpeed    = 0.5f * kDeg;
    static constexpr float MaxBumpTrunk = 25.f * kDeg;
    static constexpr float MaxBumpNeck  = 30.f * kDeg;

    static float kickFor(float peak, float freq, float damp) {
      if(damp >= 1.f)
        return peak * freq * float(kED);
      const float w = std::sqrt(1.f - damp * damp);
      return peak * freq * std::exp(damp * std::atan2(w, damp) / w);
      }

    static float yawBetween(const Tempest::Vec3& a, const Tempest::Vec3& b) {
      return std::atan2(IkMath::dot(IkMath::cross(IkMath::Up, a), b), IkMath::dot(a, b));
      }

    static Tempest::Vec3 toBody(const Tempest::Vec3& v, const Tempest::Vec3& f) {
      return Tempest::Vec3(IkMath::dot(v, f), v.y, IkMath::dot(v, IkMath::cross(IkMath::Up, f)));
      }

    static Tempest::Vec3 fromBody(const Tempest::Vec3& v, const Tempest::Vec3& f) {
      return f * v.x + IkMath::Up * v.y + IkMath::cross(IkMath::Up, f) * v.z;
      }

    static void clampLength(Tempest::Vec3& v, float max) {
      const float l = IkMath::length(v);
      if(l > max)
        v = v * (max / l);
      }

    bool active() const {
      return trunk != Tempest::Vec3() || trunkV != Tempest::Vec3() ||
             neck != Tempest::Vec3() || neckV != Tempest::Vec3() || bumpActive();
      }

    bool bumpActive() const {
      return bTrunk != Tempest::Vec3() || bTrunkV != Tempest::Vec3() ||
             bNeck != Tempest::Vec3() || bNeckV != Tempest::Vec3();
      }

    size_t              waist = size_t(-1), chest = size_t(-1), head = size_t(-1);
    std::vector<size_t> waistTree, chestTree, headTree;
    bool                valid    = false;
    bool                headOnly = false;

    Tempest::Vec3       trunk   = {}, trunkV = {};
    Tempest::Vec3       neck    = {}, neckV  = {};
    Tempest::Vec3       forward = {1, 0, 0};

    Tempest::Vec3       bTrunk = {}, bTrunkV = {};
    Tempest::Vec3       bNeck  = {}, bNeckV  = {};
    float               bFreq = 14, bDamp = 0.75f, bHeadFreq = 18, bHeadDamp = 0.55f;
    uint32_t            bumps = 0;

    uint32_t            hits = 0;
    float               lastStrength = 0;
    float               lastHeight   = 0;
  };

class BaselineLean final {
  public:
    void setSkeleton(const Skeleton* sk) {
      *this = BaselineLean();
      if(sk == nullptr)
        return;

      auto& nodes = sk->nodes;
      auto isUnder = [&](size_t id, size_t root) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == root)
            return true;
        return false;
        };
      auto tree = [&](size_t root, std::vector<size_t>& out) {
        for(size_t i = 0; root != size_t(-1) && i < nodes.size(); ++i)
          if(isUnder(i, root))
            out.push_back(i);
        };

      spine = sk->findRole(BoneRole::Spine);
      if(spine == size_t(-1))
        spine = sk->findRole(BoneRole::Spine1);
      lfoot = sk->findRole(BoneRole::LeftFoot);
      rfoot = sk->findRole(BoneRole::RightFoot);
      if(spine == size_t(-1) || lfoot == size_t(-1) || rfoot == size_t(-1))
        return;
      tree(spine, spineTree);
      tree(lfoot, lfootTree);
      tree(rfoot, rfootTree);
      valid = true;
      }

    bool isValid() const { return valid; }
    bool isActive() const { return moving || roll != 0.f || pitch != 0.f || speed != 0.f || turn != 0.f || slope != 0.f; }
    bool hasOffset() const { return valid && (roll != 0.f || pitch != 0.f); }
    bool isSettledAt(const Tempest::Vec3& pos) const {
      return moving && prevPos == pos && roll == 0.f && pitch == 0.f && speed == 0.f && turn == 0.f && slope == 0.f &&
             accel.speed == 0.f && accel.accel == 0.f;
      }

    bool update(const Lean::Input& in) {
      if(!valid)
        return false;

      if(!in.active && in.grounded && Lean::isEnabled() && in.dt > 0 && isSettledAt(in.position)) {
        const Tempest::Vec3 f = IkMath::normalize(Tempest::Vec3(in.forward.x, 0, in.forward.z));
        if(IkMath::length(f) > 0.5f) {
          forward = f;
          return false;
          }
        }

      const float         dt      = float(in.dt) / 1000.f;
      const Tempest::Vec3 f       = IkMath::normalize(Tempest::Vec3(in.forward.x, 0, in.forward.z));
      const bool          track   = (in.active || in.grounded) && Lean::isEnabled() && dt > 0.f && IkMath::length(f) > 0.5f;
      const bool          on      = in.active && track;
      bool                changed = false;

      if(track) {
        const Tempest::Vec3 d    = in.position - prevPos;
        const float         dh   = std::sqrt(d.x * d.x + d.z * d.z);
        const bool          jump = !moving || dh > MaxSpeed * dt;
        if(jump) {
          speed = 0;
          turn  = 0;
          LeanAccel::reset(accel);
          } else {
          speed += (dh / dt - speed) * lag(dt, SpeedLag);
          if(dh == 0.f && speed < 1e-3f)
            speed = 0.f;
          LeanAccel::step(accel, IkMath::dot(Tempest::Vec3(d.x, 0, d.z), f) / dt, dt);
          if(on) {
            const Tempest::Vec3 left = IkMath::normalize(IkMath::cross(forward, IkMath::Up));
            const float         w    = IkMath::dot(f - forward, left) / dt;
            turn += (w - turn) * lag(dt, TurnLag);
            if(dh > MinMove * dt) {
              const float s = d.y / dh * (IkMath::dot(Tempest::Vec3(d.x, 0, d.z), f) < 0 ? -1.f : 1.f);
              slope += (std::clamp(s, -1.5f, 1.5f) - slope) * lag(dt, SlopeLag);
              }
            } else {
            turn  = 0;
            slope = 0;
            }
          }
        prevPos = in.position;
        forward = f;
        moving  = true;
        } else {
        moving = false;
        speed  = 0;
        turn   = 0;
        slope  = 0;
        LeanAccel::reset(accel);
        }

      float rollGoal = 0, pitchGoal = 0;
      if(on) {
        const float v     = speed;
        const float share = std::clamp((v - RollFrom) / (RollFull - RollFrom), 0.f, 1.f) * RollShare;
        rollGoal  = std::clamp(std::atan(v * std::abs(turn) / Gravity) * share, 0.f, MaxRoll) * (turn < 0 ? -1.f : 1.f);
        const float k = std::clamp(v / PitchFull, 0.f, 1.f);
        pitchGoal = slope > 0 ? std::min(slope * PitchUp, MaxPitchUp) * k : std::max(slope * PitchDown, -MaxPitchDown) * k;
        }
      if(track && LeanAccel::enabled())
        pitchGoal += LeanAccel::pitch(accel);
      approach(roll, rollGoal, dt, changed);
      approach(pitch, pitchGoal, dt, changed);
      return changed;
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& ground) {
      if(!valid || (roll == 0.f && pitch == 0.f) || spineTree.back() >= numBones ||
         lfootTree.back() >= numBones || rfootTree.back() >= numBones)
        return;
      if(pitch != 0.f)
        IkMath::rotateAbout(tr, spineTree,
                            IkMath::axisAngle(IkMath::normalize(IkMath::cross(IkMath::Up, forward)), pitch),
                            IkMath::position(tr[spine]));
      if(roll != 0.f) {
        const Tempest::Vec3 axis = IkMath::normalize(IkMath::cross(IkMath::Up, IkMath::cross(forward, IkMath::Up)));
        IkMath::rotateAll(tr, numBones, IkMath::axisAngle(axis, roll), ground);
        IkMath::rotateAbout(tr, lfootTree, IkMath::axisAngle(axis, -roll), IkMath::position(tr[lfoot]));
        IkMath::rotateAbout(tr, rfootTree, IkMath::axisAngle(axis, -roll), IkMath::position(tr[rfoot]));
        }
      }

    void probe(Lean::Probe& p) const {
      p.valid  = valid;
      p.active = roll != 0.f || pitch != 0.f;
      p.roll   = roll / kDeg;
      p.pitch  = pitch / kDeg;
      p.speed  = speed;
      p.turn   = turn / kDeg;
      p.slope  = std::atan(slope) / kDeg;
      p.accel  = accel.accel;
      }

  private:
    static constexpr float Gravity      = 981.f;
    static constexpr float RollShare    = 0.6f;
    static constexpr float MaxRoll      = 14.f * kDeg;
    static constexpr float RollFrom     = 150.f;
    static constexpr float RollFull     = 260.f;
    static constexpr float PitchUp      = 25.f * kDeg;
    static constexpr float PitchDown    = 12.f * kDeg;
    static constexpr float MaxPitchUp   = 14.f * kDeg;
    static constexpr float MaxPitchDown = 6.f * kDeg;
    static constexpr float PitchFull    = 300.f;
    static constexpr float SpeedLag     = 0.15f;
    static constexpr float TurnLag      = 0.05f;
    static constexpr float SlopeLag     = 0.35f;
    static constexpr float LeanLag      = 0.15f;
    static constexpr float MaxLeanSpeed = 60.f * kDeg;
    static constexpr float MaxSpeed     = 1500.f;
    static constexpr float MinMove      = 20.f;
    static constexpr float Snap         = 0.0005f;

    static float lag(float dt, float tau) { return 1.f - std::exp(-dt / tau); }

    static void approach(float& v, float target, float dt, bool& changed) {
      float nv = v + std::clamp((target - v) * lag(dt, LeanLag), -MaxLeanSpeed * dt, MaxLeanSpeed * dt);
      if(std::abs(target - nv) < Snap)
        nv = target;
      if(nv != v)
        changed = true;
      v = nv;
      }

    size_t              spine = size_t(-1), lfoot = size_t(-1), rfoot = size_t(-1);
    std::vector<size_t> spineTree, lfootTree, rfootTree;
    bool                valid  = false;

    bool                moving = false;
    Tempest::Vec3       prevPos = {};
    Tempest::Vec3       forward = {1, 0, 0};
    float               speed  = 0;
    float               turn   = 0;
    float               slope  = 0;
    LeanAccel::State    accel;
    float               roll   = 0;
    float               pitch  = 0;
  };

class BaselineAim final {
  public:
    Tempest::Vec3 pelvisOffset() const {
      if(!manualMode)
        return {};
      return counterweight(leanForward, forward, leanAmt * weight);
      }

    Tempest::Vec3 headAt(const Tempest::Vec3& origin, const Tempest::Vec3& facing,
                         const Tempest::Vec3& dir, float angle) const {
      return pointAt(baseHead, origin, facing, dir, angle, false);
      }

    Tempest::Vec3 arrowAt(const Tempest::Vec3& origin, const Tempest::Vec3& facing,
                          const Tempest::Vec3& dir, float angle) const {
      return pointAt(baseSlot, origin, facing, dir, angle, true);
      }

    Tempest::Vec3 appliedDirection() const { return poseLeanDirection; }
    float         appliedLean() const { return poseLean; }

    Aim::LeanResult leanNeeded(const DynamicWorld* physics, const Tempest::Vec3& origin, float rotation,
                               const Tempest::Vec3& lookDirection, const Tempest::Vec3& shotDirection,
                               float down, const Aim::LeanEdge& edge) const {
      Aim::LeanResult out;
      out.edgeDistance = edge.distance;
      out.edgeDrop     = edge.drop;
      out.edgeHeight   = edge.supportY;
      if(!valid || !Aim::isEnabled())
        return out;
      const float         a = rotation;
      const Tempest::Vec3 facing(std::cos(a), 0, std::sin(a));
      const Tempest::Vec3 look = IkMath::length(lookDirection) > 0.5f ? IkMath::normalize(lookDirection) : facing;
      const Tempest::Vec3 shot = IkMath::length(shotDirection) > 0.5f ? IkMath::normalize(shotDirection) : look;
      const auto*         world = physics;
      out.edge = edge.found && edge.distance <= 100.f && edge.drop > 100.f && down > Aim::LeanStart * kDeg;

      struct Clearance final {
        bool  head = false, shot = false;
        float headHit = -1.f, shotHit = -1.f;
        };
      auto rayClear = [&](const Tempest::Vec3& from, const Tempest::Vec3& direction, float& hitDistance) {
        const auto r = world->ray(from, from + direction * 200.f);
        hitDistance = r.hasCol ? IkMath::length(r.v - from) : -1.f;
        return !r.hasCol || hitDistance >= 200.f || (out.edge && r.v.y < edge.supportY - 100.f);
        };
      auto clearance = [&](float angle) {
        Clearance c;
        c.head = rayClear(headAt(origin, facing, look, angle), look, c.headHit);
        c.shot = rayClear(arrowAt(origin, facing, look, angle), shot, c.shotHit);
        return c;
        };
      auto record = [&](const Clearance& c) {
        out.headClear       = c.head;
        out.shotClear       = c.shot;
        out.visible         = c.head && c.shot;
        out.headHitDistance = c.headHit;
        out.shotHitDistance = c.shotHit;
        };
      auto blockingLine = [](const Clearance& c) {
        return !c.shot ? Aim::LeanLine::Shot : (!c.head ? Aim::LeanLine::Head : Aim::LeanLine::None);
        };

      Clearance current = clearance(0.f);
      out.hitDistance   = current.headHit;
      record(current);
      if(out.edge && out.visible)
        return out;

      const float limit = out.edge ? Aim::LeanMax * kDeg : Aim::leanForNpc(down);
      if(limit <= 0.f)
        return out;
      Tempest::Vec3 previous = headAt(origin, facing, look, 0.f);
      float         safe     = 0.f;
      Aim::LeanLine limiter  = blockingLine(current);
      for(float angle = std::min(kDeg, limit);; angle = std::min(angle + kDeg, limit)) {
        const Tempest::Vec3 next = headAt(origin, facing, look, angle);
        if(world->ray(previous, next).hasCol) {
          out.room        = false;
          out.roomLimited = true;
          break;
          }
        current = clearance(angle);
        if(out.edge && current.head && current.shot) {
          float lo = safe, hi = angle;
          for(int i = 0; i < 5; ++i) {
            const float     mid = (lo + hi) * 0.5f;
            const Clearance c   = clearance(mid);
            if(c.head && c.shot && !world->ray(previous, headAt(origin, facing, look, mid)).hasCol)
              hi = mid;
            else {
              lo      = mid;
              limiter = blockingLine(c);
              }
            }
          const float     margin = std::min(hi + 0.5f * kDeg, limit);
          const Clearance c      = clearance(margin);
          if(c.head && c.shot &&
             !world->ray(headAt(origin, facing, look, hi), headAt(origin, facing, look, margin)).hasCol)
            hi = margin;
          out.angle = hi;
          out.line  = limiter;
          record(clearance(hi));
          return out;
          }
        safe     = angle;
        previous = next;
        if(out.edge)
          limiter = blockingLine(current);
        if(angle >= limit)
          break;
        }
      out.angle   = safe;
      record(clearance(safe));
      out.limited = out.roomLimited || (out.edge && !out.visible);
      out.line    = out.edge && !out.roomLimited ? limiter : Aim::LeanLine::None;
      return out;
      }

    void setSkeleton(const Skeleton* sk) {
      *this = BaselineAim();
      if(sk == nullptr)
        return;

      auto& nodes = sk->nodes;
      auto find = [&](std::string_view name) {
        for(size_t i = 0; i < nodes.size(); ++i)
          if(nodes[i].name == name)
            return i;
        return size_t(-1);
        };
      auto isUnder = [&](size_t id, size_t root) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == root)
            return true;
        return false;
        };
      auto tree = [&](size_t root, std::vector<size_t>& out) {
        for(size_t i = 0; root != size_t(-1) && i < nodes.size(); ++i)
          if(isUnder(i, root))
            out.push_back(i);
        };

      spine = find("BIP01 SPINE");
      waist = find("BIP01 SPINE1");
      chest = find("BIP01 SPINE2");
      slot  = find("ZS_RIGHTHAND");
      head  = find("BIP01 HEAD");
      if(waist == size_t(-1) || chest == size_t(-1) || slot == size_t(-1) || !isUnder(chest, waist) || !isUnder(slot, chest))
        return;
      if(spine == size_t(-1) || !isUnder(waist, spine))
        spine = waist;
      if(head == size_t(-1) || !isUnder(head, chest))
        return;
      const Tempest::Vec3 modelForward(0, 0, 1);
      baseSpine = toBody(IkMath::position(sk->tr[spine]), modelForward);
      baseWaist = toBody(IkMath::position(sk->tr[waist]), modelForward);
      baseChest = toBody(IkMath::position(sk->tr[chest]), modelForward);
      baseHead  = toBody(IkMath::position(sk->tr[head]),  modelForward);
      baseSlot  = toBody(IkMath::position(sk->tr[slot]),  modelForward);
      tree(spine, spineTree);
      tree(waist, waistTree);
      tree(chest, chestTree);
      for(auto side : {"BIP01 L", "BIP01 R"}) {
        size_t arm = find(std::string(side) + " CLAVICLE");
        if(arm == size_t(-1))
          arm = find(std::string(side) + " UPPERARM");
        if(arm != size_t(-1) && isUnder(arm, chest))
          tree(arm, armsTree);
        }
      slotInArms = std::find(armsTree.begin(), armsTree.end(), slot) != armsTree.end();
      valid      = true;
      }

    bool isValid() const { return valid; }
    bool isActive() const {
      return aiming || weight > 0.f || ready || steady || leanAmt != 0.f || sideAmt != 0.f ||
             sway.x != 0.f || sway.y != 0.f || tremor.x != 0.f || tremor.y != 0.f || shake.x != 0.f || shake.y != 0.f;
      }
    bool  needsApply() const { return valid && (trackMetrics || aiming || weight > 0.f || ready || measured || error >= 0.f); }
    bool  needsFinish() const { return valid && (trackMetrics || aiming || weight > 0.f || ready); }
    void  setTrackMetrics(bool v) { trackMetrics = v; }
    bool  isSteady() const { return steady && ready && weight >= 1.f; }
    float trackError() const { return weight >= 1.f ? error : -1.f; }

    bool update(const Aim::Input& in) {
      if(!valid)
        return false;

      const float         dt        = float(in.dt) / 1000.f;
      bool                changed   = false;
      const Tempest::Vec3 f         = IkMath::normalize(Tempest::Vec3(in.forward.x, 0, in.forward.z));
      Tempest::Vec3       direction = in.dir;
      if(in.manual && in.active && IkMath::length(in.referenceDir) > 0.5f) {
        if(!in.reload && !in.holdOrigin) {
          nockedOffsetB = toBody(in.referenceDir - in.dir, f);
          nockedOrigin  = true;
          } else if(nockedOrigin) {
          const Tempest::Vec3 held = in.referenceDir - fromBody(nockedOffsetB, f);
          const float         k    = AimFrame::poleWeight(IkMath::normalize(held));
          direction += (held - direction) * k;
          }
        } else {
        nockedOrigin = false;
        }
      const Tempest::Vec3 d    = IkMath::normalize(direction);
      const bool          on   = in.active && Aim::isEnabled() && IkMath::length(f) > 0.5f && IkMath::length(d) > 0.5f;
      aiming                   = on;
      const float         fast = (in.manual ? HandRate : 1.f) * in.follow;
      if(manualMode != in.manual)
        changed = true;
      manualMode = in.manual;
      if(IkMath::length(f) > 0.5f)
        forward = f;
      const Tempest::Vec3 hipDirection = manualMode
                                           ? (on ? (IkMath::length(in.leanDirection) > 0.5f
                                                      ? IkMath::normalize(in.leanDirection)
                                                      : d)
                                                 : forward)
                                           : fromBody(wantB, forward);
      if(hipDirection != leanForward)
        changed = true;
      leanForward = hipDirection;

      if(on) {
        forward = f;
        arrow   = in.arrow;
        if(arrowSlot != (in.slot != size_t(-1) ? in.slot : slot)) {
          arrowSlot = in.slot != size_t(-1) ? in.slot : slot;
          measured  = false;
          }
        const Tempest::Vec3 db = toBody(d, forward);
        if(!ready) {
          wantB = db;
          } else {
          approach(wantB, db, 1.f - std::exp(-TrackRate * fast * dt), MaxTrack * fast * dt, changed);
          wantB = IkMath::normalize(wantB);
          }
        if(!manualMode)
          leanForward = fromBody(wantB, forward);

        const Tempest::Vec3 a     = arrow ? animArrow : forward;
        const bool          still = !arrow || (!in.reload && measured &&
                                               std::acos(std::clamp(IkMath::dot(a, prevArrow), -1.f, 1.f)) < SteadyAngle);
        steadyFrames = still ? uint8_t(std::min(steadyFrames + 1, 255)) : 0;
        steady       = steadyFrames >= SteadyFrames || !arrow;
        if(steady)
          rest = toBody(a, forward);
        approach(leanAmt, in.lean, 1.f - std::exp(-LeanRate * dt), MaxLeanRate * dt, changed);
        approach(sideAmt, in.side, 1.f - std::exp(-LeanRate * dt), MaxLeanRate * dt, changed);
        if(steady || ready) {
          const Tempest::Vec3 want = fromBody(wantB, forward);
          goal = toBody(bodyTurn(fromBody(rest, forward), want, leanForward, forward, leanAmt, sideAmt, manualMode), forward);
          if(!ready)
            rot = goal;
          ready = true;
          }
        } else {
        steady       = false;
        steadyFrames = 0;
        }
      prevArrow = animArrow;

      if(!on) {
        approach(leanAmt, 0.f, 1.f - std::exp(-LeanRate * dt), MaxLeanRate * dt, changed);
        approach(sideAmt, 0.f, 1.f - std::exp(-LeanRate * dt), MaxLeanRate * dt, changed);
        }
      const Tempest::Vec2 sw = on ? in.sway : Tempest::Vec2();
      if(sw.x != sway.x || sw.y != sway.y)
        changed = true;
      sway = sw;
      const Tempest::Vec2 tm = on ? in.tremor : Tempest::Vec2();
      if(tm.x != tremor.x || tm.y != tremor.y)
        changed = true;
      tremor = tm;
      const Tempest::Vec2 sk = on ? in.shake : Tempest::Vec2();
      if(sk.x != shake.x || sk.y != shake.y)
        changed = true;
      shake = sk;
      if(ready)
        approach(rot, goal, 1.f - std::exp(-BodyRate * fast * dt), MaxBody * fast * dt, changed);

      const float prevW = weight;
      if(on && ready)
        weight = std::min(1.f, weight + dt / BlendIn);
      else if(!on)
        weight = std::max(0.f, weight - dt / BlendOut);
      if(weight != prevW)
        changed = true;
      if(weight <= 0.f)
        ready = false;
      return changed;
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& origin, const Tempest::Vec3& facing) {
      error = -1;
      if(!valid || spineTree.back() >= numBones || waistTree.back() >= numBones || chestTree.back() >= numBones ||
         slot >= numBones || head >= numBones)
        return;
      if(!trackMetrics && !aiming && weight <= 0.f && !ready) {
        measured = false;
        return;
        }
      const Tempest::Vec3 f              = IkMath::normalize(Tempest::Vec3(facing.x, 0, facing.z));
      const Tempest::Vec3 captureForward = IkMath::length(f) > 0.5f ? f : forward;
      const Tempest::Vec3 baseline       = origin + pelvisOffset();
      baseSpine = toBody(IkMath::position(tr[spine]) - baseline, captureForward);
      baseWaist = toBody(IkMath::position(tr[waist]) - baseline, captureForward);
      baseChest = toBody(IkMath::position(tr[chest]) - baseline, captureForward);
      baseHead  = toBody(IkMath::position(tr[head])  - baseline, captureForward);
      if(arrowSlot != size_t(-1) && arrowSlot >= numBones)
        arrowSlot = size_t(-1);
      const size_t s = arrowSlot != size_t(-1) ? arrowSlot : slot;
      baseSlot       = toBody(IkMath::position(tr[s]) - baseline, captureForward);
      slotInArms     = std::find(armsTree.begin(), armsTree.end(), s) != armsTree.end();
      poseRotation   = toBody(fromBody(rot * weight, forward), captureForward);
      poseManual     = manualMode;
      poseLeanDirection = IkMath::normalize(leanForward);
      if(IkMath::length(poseLeanDirection) < 0.5f)
        poseLeanDirection = captureForward;
      poseShotDirectionB = toBody(IkMath::normalize(fromBody(wantB, forward)), captureForward);
      if(IkMath::length(poseShotDirectionB) < 0.5f)
        poseShotDirectionB = {1, 0, 0};
      poseLean   = leanAmt * weight;
      poseSide   = sideAmt * weight;
      poseSway   = sway * weight;
      poseTremor = tremor * weight;
      animArrow  = arrowOf(tr);
      measured   = true;
      if(!ready)
        rest = toBody(animArrow, captureForward);
      if(weight <= 0.f)
        return;

      const Tempest::Vec3 want = fromBody(wantB, forward);
      const float         l    = leanAmt * weight;
      if(l > 0.f)
        IkMath::rotateAbout(tr, spineTree, leanRotation(leanForward, forward, l, poseManual), IkMath::position(tr[spine]));
      const float sd = sideAmt * weight;
      if(sd != 0.f)
        IkMath::rotateAbout(tr, spineTree, sideRotation(forward, sd), IkMath::position(tr[spine]));

      const Tempest::Vec3 r  = fromBody(torsoTurn(poseRotation, l, poseManual && !armsTree.empty()), captureForward);
      const float         an = IkMath::length(r);
      if(an > 0.f) {
        const Tempest::Vec3 axis = IkMath::normalize(r);
        IkMath::rotateAbout(tr, waistTree, IkMath::axisAngle(axis, an * WaistShare), IkMath::position(tr[waist]));
        IkMath::rotateAbout(tr, chestTree, IkMath::axisAngle(axis, an * (1.f - WaistShare)), IkMath::position(tr[chest]));
        }

      const IkMath::Mat3 fullTurn = turnRotation(fromBody(poseRotation, captureForward));
      const IkMath::Mat3 armTurn  = IkMath::mul(fullTurn, IkMath::transpose(turnRotation(r)));
      if(poseManual && !armsTree.empty())
        IkMath::rotateAbout(tr, armsTree, armTurn, IkMath::position(tr[chest]));

      const Tempest::Vec3 now = arrow ? arrowOf(tr) : IkMath::mul(fullTurn, forward);
      error = std::acos(std::clamp(IkMath::dot(now, want), -1.f, 1.f)) / kDeg;

      Tempest::Vec3 side = IkMath::cross(want, IkMath::Up);
      side = IkMath::length(side) > 1e-3f ? IkMath::normalize(side) : IkMath::normalize(IkMath::cross(forward, IkMath::Up));
      if(sway.x != 0.f || sway.y != 0.f) {
        const IkMath::Mat3 rs = IkMath::mul(IkMath::axisAngle(IkMath::Up, sway.x * weight),
                                            IkMath::axisAngle(side, sway.y * weight));
        IkMath::rotateAbout(tr, chestTree, rs, IkMath::position(tr[chest]));
        }
      if(tremor.x != 0.f || tremor.y != 0.f) {
        const IkMath::Mat3 rt = IkMath::mul(IkMath::axisAngle(IkMath::Up, tremor.x * weight),
                                            IkMath::axisAngle(side, tremor.y * weight));
        IkMath::rotateAbout(tr, armsTree.empty() ? chestTree : armsTree, rt, IkMath::position(tr[chest]));
        }
      if((shake.x != 0.f || shake.y != 0.f) && !armsTree.empty()) {
        const Tempest::Vec3 up = IkMath::normalize(IkMath::cross(side, want));
        const Tempest::Vec3 d  = (side * shake.x + up * shake.y) * weight;
        for(auto i : armsTree) {
          tr[i].set(3, 0, tr[i].at(3, 0) + d.x);
          tr[i].set(3, 1, tr[i].at(3, 1) + d.y);
          tr[i].set(3, 2, tr[i].at(3, 2) + d.z);
          }
        }
      }

    void finish(const Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& origin,
                const Tempest::Vec3& facing, const Tempest::Vec3& seen = {}) {
      if(!trackMetrics && !aiming && weight <= 0.f && !ready)
        return;
      const size_t s = arrowSlot != size_t(-1) ? arrowSlot : slot;
      if(!valid || head >= numBones || s >= numBones)
        return;
      baseHead = pointAt(IkMath::position(tr[head]), origin, facing, poseLeanDirection, poseLean, false, true);
      baseSlot = pointAt(IkMath::position(tr[s]) - seen, origin, facing, poseLeanDirection, poseLean, true, true);
      }

    void probe(Aim::Probe& p) const {
      const Tempest::Vec3 a  = arrow ? animArrow : forward;
      const Tempest::Vec3 ah = Tempest::Vec3(a.x, 0, a.z);
      p.valid     = valid;
      p.active    = weight > 0.f;
      p.steady    = steady;
      p.weight    = weight;
      const Tempest::Vec3 w  = fromBody(wantB, forward);
      const Tempest::Vec3 wh = Tempest::Vec3(w.x, 0, w.z);
      p.yaw       = IkMath::length(wh) > 1e-3f ? yawBetween(forward, IkMath::normalize(wh)) / kDeg : 0.f;
      p.pitch     = std::asin(std::clamp(w.y, -1.f, 1.f)) / kDeg;
      p.animYaw   = IkMath::length(ah) > 0.05f ? yawBetween(forward, IkMath::normalize(ah)) / kDeg : 0.f;
      p.animPitch = std::asin(std::clamp(a.y, -1.f, 1.f)) / kDeg;
      p.turn      = rot.y * weight / kDeg;
      p.bend      = -rot.z * weight / kDeg;
      p.lean      = leanAmt * weight / kDeg;
      p.side      = sideAmt * weight / kDeg;
      p.error     = error;
      }

  private:
    static constexpr float MaxTurn      = 60.f * kDeg;
    static constexpr float WaistShare   = 0.45f;
    static constexpr float TrackRate    = 16.f;
    static constexpr float MaxTrack     = 240.f * kDeg;
    static constexpr float BodyRate     = 16.f;
    static constexpr float MaxBody      = 180.f * kDeg;
    static constexpr float HandRate     = 3.f;
    static constexpr float SteadyAngle  = 1.5f * kDeg;
    static constexpr int   SteadyFrames = 4;
    static constexpr float LeanRate     = 6.f;
    static constexpr float MaxLeanRate  = 90.f * kDeg;
    static constexpr float BlendIn      = 0.2f;
    static constexpr float BlendOut     = 0.25f;
    static constexpr float Snap         = 0.0005f;

    static float yawBetween(const Tempest::Vec3& a, const Tempest::Vec3& b) {
      return std::atan2(IkMath::dot(IkMath::cross(IkMath::Up, a), b), IkMath::dot(a, b));
      }

    static float wrap(float a) { return std::remainder(a, 2.f * float(kPiD)); }

    static Tempest::Vec3 toBody(const Tempest::Vec3& v, const Tempest::Vec3& f) {
      return Tempest::Vec3(IkMath::dot(v, f), v.y, IkMath::dot(v, IkMath::cross(IkMath::Up, f)));
      }

    static Tempest::Vec3 fromBody(const Tempest::Vec3& v, const Tempest::Vec3& f) {
      return f * v.x + IkMath::Up * v.y + IkMath::cross(IkMath::Up, f) * v.z;
      }

    static Tempest::Vec3 leanDir(const Tempest::Vec3& want, const Tempest::Vec3& fwd, bool manual) {
      const Tempest::Vec3 horizontal(want.x, 0, want.z);
      return IkMath::normalize((manual ? IkMath::normalize(horizontal) : horizontal) + fwd * 0.25f);
      }

    static IkMath::Mat3 sideRotation(const Tempest::Vec3& fwd, float angle) {
      return IkMath::axisAngle(fwd, -angle);
      }

    static IkMath::Mat3 leanRotation(const Tempest::Vec3& want, const Tempest::Vec3& fwd, float angle, bool manual) {
      if(angle == 0.f)
        return IkMath::axisAngle(IkMath::Up, 0.f);
      return IkMath::axisAngle(IkMath::normalize(IkMath::cross(IkMath::Up, leanDir(want, fwd, manual))), angle);
      }

    static IkMath::Mat3 turnRotation(const Tempest::Vec3& turn, float share = 1.f) {
      const float angle = IkMath::length(turn);
      return angle > 1e-6f ? IkMath::axisAngle(turn * (1.f / angle), angle * share) : IkMath::axisAngle(IkMath::Up, 0.f);
      }

    static Tempest::Vec3 torsoTurn(Tempest::Vec3 turn, float lean, bool arms) {
      if(arms && turn.z < 0.f)
        turn.z *= 1.f - std::clamp(lean / (20.f * kDeg), 0.f, 1.f);
      return turn;
      }

    static Tempest::Vec3 counterweight(const Tempest::Vec3& want, const Tempest::Vec3& fwd, float angle) {
      return leanDir(want, fwd, true) * (-Aim::PelvisBack * std::clamp(angle / (Aim::LeanMax * kDeg), 0.f, 1.f));
      }

    static Tempest::Vec3 bodyTurn(const Tempest::Vec3& r, const Tempest::Vec3& want, const Tempest::Vec3& hipDirection,
                                  const Tempest::Vec3& fwd, float lean, float side, bool manual) {
      const Tempest::Vec3 ar   = IkMath::mul(sideRotation(fwd, side), IkMath::mul(leanRotation(hipDirection, fwd, lean, manual), r));
      const Tempest::Vec3 axis = IkMath::cross(ar, want);
      const float         s    = IkMath::length(axis);
      const float         an   = std::min(std::atan2(s, IkMath::dot(ar, want)), MaxTurn);
      return s > 1e-4f ? axis * (an / s) : Tempest::Vec3();
      }

    static Tempest::Vec3 rotatedPoint(const Tempest::Vec3& p, const IkMath::Mat3& r, const Tempest::Vec3& pivot) {
      return pivot + IkMath::mul(r, p - pivot);
      }

    static void approach(Tempest::Vec3& v, const Tempest::Vec3& target, float k, float maxStep, bool& changed) {
      Tempest::Vec3 d = (target - v) * k;
      if(IkMath::length(d) > maxStep)
        d = d * (maxStep / IkMath::length(d));
      if(IkMath::length(target - v - d) < Snap)
        d = target - v;
      if(IkMath::length(d) > 0.f)
        changed = true;
      v += d;
      }

    static void approach(float& v, float target, float k, float maxStep, bool& changed) {
      float nv = v + std::clamp(wrap(target - v) * k, -maxStep, maxStep);
      if(std::abs(wrap(target - nv)) < Snap)
        nv = target;
      if(nv != v)
        changed = true;
      v = nv;
      }

    Tempest::Vec3 arrowOf(const Tempest::Matrix4x4* tr) const {
      const size_t s = arrowSlot != size_t(-1) ? arrowSlot : slot;
      return IkMath::normalize(Tempest::Vec3(-tr[s].at(0, 0), -tr[s].at(0, 1), -tr[s].at(0, 2)));
      }

    Tempest::Vec3 pointAt(const Tempest::Vec3& point, const Tempest::Vec3& origin,
                          const Tempest::Vec3& facing, const Tempest::Vec3& dir, float angle,
                          bool shot, bool inverse = false) const {
      Tempest::Vec3 f = IkMath::normalize(Tempest::Vec3(facing.x, 0, facing.z));
      if(IkMath::length(f) < 0.5f)
        f = forward;
      Tempest::Vec3 want = IkMath::normalize(dir);
      if(IkMath::length(want) < 0.5f)
        want = f;
      angle = std::clamp(angle, 0.f, Aim::LeanMax * kDeg);
      const Tempest::Vec3 offset = origin + (poseManual ? counterweight(want, f, angle) : Tempest::Vec3());
      const Tempest::Vec3 sp     = offset + fromBody(baseSpine, f);
      Tempest::Vec3       wa     = offset + fromBody(baseWaist, f);
      Tempest::Vec3       ch     = offset + fromBody(baseChest, f);
      const IkMath::Mat3  hip    = IkMath::mul(sideRotation(f, poseSide), leanRotation(want, f, angle, poseManual));
      wa = rotatedPoint(wa, hip, sp);
      ch = rotatedPoint(ch, hip, sp);
      const Tempest::Vec3 turn = fromBody(torsoTurn(poseRotation, angle, poseManual && !armsTree.empty()), f);
      const IkMath::Mat3  wr   = turnRotation(turn, WaistShare);
      const IkMath::Mat3  cr   = turnRotation(turn, 1.f - WaistShare);
      ch = rotatedPoint(ch, wr, wa);
      const IkMath::Mat3 arms = IkMath::mul(turnRotation(fromBody(poseRotation, f)), IkMath::transpose(turnRotation(turn)));
      Tempest::Vec3      right = IkMath::cross(fromBody(poseShotDirectionB, f), IkMath::Up);
      right = IkMath::length(right) > 1e-3f ? IkMath::normalize(right) : IkMath::normalize(IkMath::cross(f, IkMath::Up));
      const IkMath::Mat3 sw       = IkMath::mul(IkMath::axisAngle(IkMath::Up, poseSway.x), IkMath::axisAngle(right, poseSway.y));
      const IkMath::Mat3 tm       = IkMath::mul(IkMath::axisAngle(IkMath::Up, poseTremor.x), IkMath::axisAngle(right, poseTremor.y));
      const bool         armPoint = shot && slotInArms;
      if(inverse) {
        Tempest::Vec3 p = point;
        if(armPoint)
          p = rotatedPoint(p, IkMath::transpose(tm), ch);
        p = rotatedPoint(p, IkMath::transpose(sw), ch);
        if(armPoint)
          p = rotatedPoint(p, IkMath::transpose(arms), ch);
        p = rotatedPoint(p, IkMath::transpose(cr), ch);
        p = rotatedPoint(p, IkMath::transpose(wr), wa);
        p = rotatedPoint(p, IkMath::transpose(hip), sp);
        return toBody(p - offset, f);
        }
      Tempest::Vec3 p = offset + fromBody(point, f);
      p = rotatedPoint(p, hip, sp);
      p = rotatedPoint(p, wr, wa);
      p = rotatedPoint(p, cr, ch);
      if(armPoint)
        p = rotatedPoint(p, arms, ch);
      p = rotatedPoint(p, sw, ch);
      if(armPoint)
        p = rotatedPoint(p, tm, ch);
      return p;
      }

    size_t              spine = size_t(-1), waist = size_t(-1), chest = size_t(-1), slot = size_t(-1), head = size_t(-1);
    size_t              arrowSlot = size_t(-1);
    std::vector<size_t> spineTree, waistTree, chestTree;
    std::vector<size_t> armsTree;
    bool                valid = false;

    bool                arrow      = false;
    bool                manualMode = false;
    bool                ready      = false;
    bool                steady     = false;
    float               weight     = 0;
    float               leanAmt    = 0;
    float               sideAmt    = 0;
    Tempest::Vec2       sway       = {};
    Tempest::Vec2       tremor     = {};
    Tempest::Vec2       shake      = {};
    Tempest::Vec3       wantB      = {};
    Tempest::Vec3       nockedOffsetB = {};
    bool                nockedOrigin = false;
    uint8_t             steadyFrames = 0;
    Tempest::Vec3       rest       = {};
    Tempest::Vec3       goal       = {};
    Tempest::Vec3       rot        = {};
    Tempest::Vec3       forward    = {1, 0, 0};
    Tempest::Vec3       leanForward = {1, 0, 0};

    Tempest::Vec3       baseSpine = {}, baseWaist = {}, baseChest = {}, baseHead = {}, baseSlot = {};
    Tempest::Vec3       poseRotation = {}, poseLeanDirection = {1, 0, 0}, poseShotDirectionB = {1, 0, 0};
    Tempest::Vec2       poseSway = {}, poseTremor = {};
    float               poseSide = 0, poseLean = 0;
    bool                slotInArms = false;
    bool                poseManual = false;

    bool                measured     = false;
    bool                aiming       = false;
    bool                trackMetrics = true;
    Tempest::Vec3       animArrow    = {};
    Tempest::Vec3       prevArrow    = {};
    float               error        = -1;
  };

class BaselineQuiverHand final {
  public:
    void setSkeleton(const Skeleton* sk) {
      *this = BaselineQuiverHand();
      if(sk == nullptr)
        return;
      auto& nodes = sk->nodes;
      auto find = [&](std::string_view name) {
        for(size_t i = 0; i < nodes.size(); ++i)
          if(nodes[i].name == name)
            return i;
        return size_t(-1);
        };
      auto isUnder = [&](size_t id, size_t root) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == root)
            return true;
        return false;
        };
      auto tree = [&](size_t root, std::vector<size_t>& out) {
        for(size_t i = 0; i < nodes.size(); ++i)
          if(isUnder(i, root))
            out.push_back(i);
        };
      pelvis = find("BIP01 PELVIS");
      upper  = find("BIP01 R UPPERARM");
      fore   = find("BIP01 R FOREARM");
      hand   = find("BIP01 R HAND");
      finger = find("BIP01 R FINGER0");
      if(pelvis == size_t(-1) || upper == size_t(-1) || fore == size_t(-1) || hand == size_t(-1))
        return;
      if(!isUnder(fore, upper) || !isUnder(hand, fore))
        return;
      tree(upper, upperTree);
      tree(fore, foreTree);
      tree(hand, handTree);
      valid = true;
      }

    bool isValid() const { return valid; }

    bool update(const QuiverHand::Input& i) {
      const bool was = in.weight > 0.f;
      in = i;
      if(!(in.weight > 0.f))
        missNow = -1;
      return was || in.weight > 0.f;
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones) {
      if(!valid || !(in.weight > 0.f) || pelvis >= numBones || upper >= numBones || fore >= numBones || hand >= numBones)
        return;
      const float         w    = std::min(in.weight, 1.f);
      const Tempest::Vec3 grip = IkMath::position(tr[pelvis] * in.grip);
      Tempest::Vec3       fingers = finger < numBones ? IkMath::position(tr[finger]) - IkMath::position(tr[hand]) : Tempest::Vec3();
      if(IkMath::length(fingers) < 1e-3f)
        fingers = Tempest::Vec3(0, -1, 0);
      fingers = IkMath::normalize(fingers);
      const Tempest::Vec3 from = IkMath::position(tr[hand]);
      const Tempest::Vec3 to   = from + (grip - fingers * QuiverHand::Palm - from) * w;
      const Tempest::Vec3 sh   = IkMath::position(tr[upper]);
      const Tempest::Vec3 bend = IkMath::position(tr[fore]) - (sh + from) * 0.5f;
      IkMath::TwoBone     tb;
      if(!IkMath::twoBone(tr, upper, fore, hand, upperTree, foreTree, to, bend, QuiverHand::Reach, 0.f, tb))
        return;
      IkMath::rotateAbout(tr, handTree, IkMath::transpose(IkMath::mul(tb.r1, tb.r0)), IkMath::position(tr[hand]));
      missNow = IkMath::length(IkMath::position(tr[hand]) + fingers * QuiverHand::Palm - grip);
      }

    float weight() const { return in.weight; }
    float miss()   const { return missNow; }

  private:
    bool                valid  = false;
    size_t              pelvis = size_t(-1), upper = size_t(-1), fore = size_t(-1), hand = size_t(-1), finger = size_t(-1);
    std::vector<size_t> upperTree, foreTree, handTree;
    QuiverHand::Input   in;
    float               missNow = -1;
  };

// ============================================================================
// Common math / comparison / fixture helpers
// ============================================================================

Tempest::Matrix4x4 makeOffset(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

Tempest::Matrix4x4 objectAt(const Tempest::Vec3& origin, float yaw) {
  auto result = Tempest::Matrix4x4::mkIdentity();
  const float c = std::cos(yaw), s = std::sin(yaw);
  result.set(0, 0, c);
  result.set(0, 2, -s);
  result.set(2, 0, s);
  result.set(2, 2, c);
  result.set(3, 0, origin.x);
  result.set(3, 1, origin.y);
  result.set(3, 2, origin.z);
  return result;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4 out{};
  const float* d = m.data();
  for(unsigned col = 0; col < 4; ++col)
    out.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
  return out;
  }

bool matricesExact(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  return std::memcmp(a.data(), b.data(), 16 * sizeof(float)) == 0;
  }

bool vecMatricesExact(const std::vector<Tempest::Matrix4x4>& a, const std::vector<Tempest::Matrix4x4>& b) {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i)
    if(!matricesExact(a[i], b[i]))
      return false;
  return true;
  }

bool matrixFinite(const Tempest::Matrix4x4& m) {
  for(size_t i = 0; i < 16; ++i)
    if(!std::isfinite(m.data()[i]))
      return false;
  return true;
  }

bool floatBitsExact(float a, float b) {
  if(std::isnan(a) && std::isnan(b))
    return std::memcmp(&a, &b, sizeof(float)) == 0;
  return a == b;
  }

bool vec3Exact(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return floatBitsExact(a.x, b.x) && floatBitsExact(a.y, b.y) && floatBitsExact(a.z, b.z);
  }

bool probesExact(const Gaze::Probe& a, const Gaze::Probe& b) {
  return a.valid == b.valid && a.active == b.active && a.source == b.source &&
         floatBitsExact(a.weight, b.weight) && floatBitsExact(a.yaw, b.yaw) &&
         floatBitsExact(a.pitch, b.pitch) && floatBitsExact(a.yawGoal, b.yawGoal) &&
         floatBitsExact(a.pitchGoal, b.pitchGoal) && floatBitsExact(a.error, b.error) &&
         floatBitsExact(a.headYaw, b.headYaw) && floatBitsExact(a.chestYaw, b.chestYaw) &&
         floatBitsExact(a.waistYaw, b.waistYaw) && floatBitsExact(a.animYaw, b.animYaw) &&
         floatBitsExact(a.animPitch, b.animPitch) && floatBitsExact(a.animRoll, b.animRoll) &&
         floatBitsExact(a.roll, b.roll) && floatBitsExact(a.steady, b.steady) &&
         floatBitsExact(a.hipsYaw, b.hipsYaw) &&
         vec3Exact(a.head, b.head) && vec3Exact(a.facing, b.facing) && vec3Exact(a.target, b.target);
  }

bool probesExact(const Flinch::Probe& a, const Flinch::Probe& b) {
  return a.valid == b.valid && a.active == b.active &&
         floatBitsExact(a.bend, b.bend) && floatBitsExact(a.bendYaw, b.bendYaw) &&
         floatBitsExact(a.twist, b.twist) && floatBitsExact(a.head, b.head) &&
         a.hits == b.hits && floatBitsExact(a.strength, b.strength) && floatBitsExact(a.height, b.height) &&
         floatBitsExact(a.bumpPitch, b.bumpPitch) && floatBitsExact(a.bumpRoll, b.bumpRoll) &&
         floatBitsExact(a.bumpTwist, b.bumpTwist) && floatBitsExact(a.bumpHead, b.bumpHead) &&
         a.bumps == b.bumps;
  }

bool probesExact(const Lean::Probe& a, const Lean::Probe& b) {
  return a.valid == b.valid && a.active == b.active &&
         floatBitsExact(a.roll, b.roll) && floatBitsExact(a.pitch, b.pitch) &&
         floatBitsExact(a.speed, b.speed) && floatBitsExact(a.turn, b.turn) &&
         floatBitsExact(a.slope, b.slope) && floatBitsExact(a.accel, b.accel);
  }

bool probesExact(const Aim::Probe& a, const Aim::Probe& b) {
  return a.valid == b.valid && a.active == b.active && a.steady == b.steady &&
         floatBitsExact(a.weight, b.weight) && floatBitsExact(a.yaw, b.yaw) &&
         floatBitsExact(a.pitch, b.pitch) && floatBitsExact(a.animYaw, b.animYaw) &&
         floatBitsExact(a.animPitch, b.animPitch) && floatBitsExact(a.turn, b.turn) &&
         floatBitsExact(a.bend, b.bend) && floatBitsExact(a.lean, b.lean) &&
         floatBitsExact(a.side, b.side) && floatBitsExact(a.error, b.error);
  }

bool leanResultsExact(const Aim::LeanResult& a, const Aim::LeanResult& b) {
  return floatBitsExact(a.angle, b.angle) && a.visible == b.visible && a.room == b.room &&
         a.shotClear == b.shotClear && a.headClear == b.headClear && a.edge == b.edge &&
         a.limited == b.limited && a.roomLimited == b.roomLimited &&
         floatBitsExact(a.hitDistance, b.hitDistance) &&
         floatBitsExact(a.headHitDistance, b.headHitDistance) &&
         floatBitsExact(a.shotHitDistance, b.shotHitDistance) &&
         floatBitsExact(a.edgeDistance, b.edgeDistance) &&
         floatBitsExact(a.edgeDrop, b.edgeDrop) &&
         floatBitsExact(a.edgeHeight, b.edgeHeight) &&
         a.line == b.line;
  }

struct HumanoidOpts final {
  bool withSpine            = true;
  bool withSpine1           = true;
  bool withChest            = true;
  bool withHead             = true;
  bool withClavicles        = true;
  bool withArms             = true;
  bool withLeftArm          = true;
  bool withFinger           = true;
  bool withLegs             = true;
  bool withFeet             = true;
  bool withToes             = true;
  bool withExtraDescendants = false;
  };

Skeleton makeHumanoidSkeleton(size_t totalBones, std::string_view name, HumanoidOpts opts = {}) {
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
  int16_t       torso  = pelvis;
  if(opts.withSpine)
    torso = add("BIP01 SPINE", torso, makeOffset(0.f, 12.f, 0.f));
  if(opts.withSpine1)
    torso = add("BIP01 SPINE1", torso, makeOffset(0.f, 14.f, 0.f));
  const int16_t chest = opts.withChest ? add("BIP01 SPINE2", torso, makeOffset(0.f, 16.f, 0.f)) : torso;
  const int16_t neck  = add("BIP01 NECK", chest, makeOffset(0.f, 15.f, 0.f));
  int16_t       head  = -1;
  if(opts.withHead) {
    head = add("BIP01 HEAD", neck, makeOffset(0.f, 12.f, 0.f));
    (void)add("ZS_HELMET", head, makeOffset(0.f, 16.f, 0.f));
    if(opts.withExtraDescendants)
      (void)add("AUX_HEAD_PLUME", head, makeOffset(0.f, 18.f, -2.f));
    }
  if(opts.withExtraDescendants) {
    (void)add("AUX_SPINE_BELT", torso, makeOffset(0.f, 2.f, 4.f));
    (void)add("AUX_CHEST_PLATE", chest, makeOffset(0.f, 4.f, 4.f));
    }

  if(opts.withArms) {
    const int16_t rParent = opts.withClavicles ? add("BIP01 R CLAVICLE", neck, makeOffset(-6.f, -2.f, 0.f)) : chest;
    const int16_t rUpper  = add("BIP01 R UPPERARM", rParent, makeOffset(-14.f, 0.f, 0.f));
    const int16_t rFore   = add("BIP01 R FOREARM", rUpper, makeOffset(-25.f, 0.f, 0.f));
    const int16_t rHand   = add("BIP01 R HAND", rFore, makeOffset(-23.f, 0.f, 0.f));
    if(opts.withFinger)
      (void)add("BIP01 R FINGER0", rHand, makeOffset(-6.f, 0.f, 0.f));
    auto arrowSlot = makeOffset(0.f, 2.f, 0.f);
    arrowSlot.rotateOY(180.f);
    (void)add("ZS_RIGHTHAND", rHand, arrowSlot);
    if(opts.withExtraDescendants) {
      (void)add("AUX_R_UPPER_PAD", rUpper, makeOffset(-10.f, 2.f, 0.f));
      (void)add("AUX_R_FORE_BRACER", rFore, makeOffset(-12.f, 1.f, 0.f));
      }

    if(opts.withLeftArm) {
      const int16_t lParent = opts.withClavicles ? add("BIP01 L CLAVICLE", neck, makeOffset(6.f, -2.f, 0.f)) : chest;
      const int16_t lUpper  = add("BIP01 L UPPERARM", lParent, makeOffset(14.f, 0.f, 0.f));
      const int16_t lFore   = add("BIP01 L FOREARM", lUpper, makeOffset(25.f, 0.f, 0.f));
      const int16_t lHand   = add("BIP01 L HAND", lFore, makeOffset(23.f, 0.f, 0.f));
      if(opts.withFinger)
        (void)add("BIP01 L FINGER0", lHand, makeOffset(6.f, 0.f, 0.f));
      (void)add("ZS_LEFTHAND", lHand, makeOffset(0.f, 1.f, 0.f));
      }
    }

  // Non-arm chest attachment slot to test Aim::Input::slot outside armsTree.
  (void)add("ZS_CHEST_SLOT", chest, makeOffset(0.f, 8.f, 10.f));

  if(opts.withLegs) {
    const int16_t lThigh = add("BIP01 L THIGH", pelvis, makeOffset(-11.f, -8.f, 0.f));
    const int16_t lCalf  = add("BIP01 L CALF", lThigh, makeOffset(0.f, -42.f, 0.f));
    if(opts.withFeet) {
      const int16_t lFoot = add("BIP01 L FOOT", lCalf, makeOffset(0.f, -40.f, 0.f));
      if(opts.withToes)
        (void)add("BIP01 L TOE0", lFoot, makeOffset(0.f, 0.f, 14.f));
      }
    const int16_t rThigh = add("BIP01 R THIGH", pelvis, makeOffset(11.f, -8.f, 0.f));
    const int16_t rCalf  = add("BIP01 R CALF", rThigh, makeOffset(0.f, -42.f, 0.f));
    if(opts.withFeet) {
      const int16_t rFoot = add("BIP01 R FOOT", rCalf, makeOffset(0.f, -40.f, 0.f));
      if(opts.withToes)
        (void)add("BIP01 R TOE0", rFoot, makeOffset(0.f, 0.f, 14.f));
      }
    }

  const size_t initialBones = std::min(totalBones, MaxSkeletalNodes);
  while(src.nodes.size() < initialBones) {
    const std::string extraName = "BIP01_EXTRA_" + std::to_string(src.nodes.size());
    const float off = float(src.nodes.size() % 7) * 0.5f;
    (void)add(extraName.c_str(), chest, makeOffset(off, 1.f, -off));
    }

  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = { 80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  Skeleton sk(src, nullptr, name);

  if(totalBones > sk.nodes.size()) {
    const size_t padIdx = size_t(chest);
    sk.nodes.reserve(totalBones);
    sk.tr.reserve(totalBones);
    while(sk.nodes.size() < totalBones) {
      Skeleton::Node extra{};
      extra.parent = padIdx;
      extra.tr     = makeOffset(0.f, 1.f, 0.f);
      extra.name   = "EXTRA_BONE_" + std::to_string(sk.nodes.size());
      sk.tr.push_back(sk.tr[padIdx] * extra.tr);
      sk.nodes.push_back(std::move(extra));
      }
    }
  return sk;
  }

// Valid humanoid skeleton where children precede parents (ordered == false), compatible with all 5 rigs.
Skeleton makeUnorderedHumanoidSkeleton(std::string_view name) {
  struct RawNode final {
    const char*        name;
    int                logicalParent;
    Tempest::Matrix4x4 local;
    };

  auto arrowSlot = makeOffset(0.f, 2.f, 0.f);
  arrowSlot.rotateOY(180.f);

  const RawNode raw[] = {
    {"BIP01 R TOE0",      2,  makeOffset(0.f, 0.f, 14.f)},    // 0
    {"BIP01 L TOE0",      3,  makeOffset(0.f, 0.f, 14.f)},    // 1
    {"BIP01 R FOOT",      4,  makeOffset(0.f, -40.f, 0.f)},   // 2
    {"BIP01 L FOOT",      5,  makeOffset(0.f, -40.f, 0.f)},   // 3
    {"BIP01 R CALF",      6,  makeOffset(0.f, -42.f, 0.f)},   // 4
    {"BIP01 L CALF",      7,  makeOffset(0.f, -42.f, 0.f)},   // 5
    {"BIP01 R THIGH",    27,  makeOffset(11.f, -8.f, 0.f)},   // 6
    {"BIP01 L THIGH",    27,  makeOffset(-11.f, -8.f, 0.f)},  // 7
    {"ZS_RIGHTHAND",     10,  arrowSlot},                     // 8
    {"BIP01 R FINGER0",  10,  makeOffset(-6.f, 0.f, 0.f)},    // 9
    {"BIP01 R HAND",     11,  makeOffset(-23.f, 0.f, 0.f)},   // 10
    {"BIP01 R FOREARM",  12,  makeOffset(-25.f, 0.f, 0.f)},   // 11
    {"BIP01 R UPPERARM", 13,  makeOffset(-14.f, 0.f, 0.f)},   // 12
    {"BIP01 R CLAVICLE", 23,  makeOffset(-6.f, -2.f, 0.f)},   // 13
    {"ZS_LEFTHAND",      16,  makeOffset(0.f, 1.f, 0.f)},     // 14
    {"BIP01 L FINGER0",  16,  makeOffset(6.f, 0.f, 0.f)},     // 15
    {"BIP01 L HAND",     17,  makeOffset(23.f, 0.f, 0.f)},    // 16
    {"BIP01 L FOREARM",  18,  makeOffset(25.f, 0.f, 0.f)},    // 17
    {"BIP01 L UPPERARM", 19,  makeOffset(14.f, 0.f, 0.f)},    // 18
    {"BIP01 L CLAVICLE", 23,  makeOffset(6.f, -2.f, 0.f)},    // 19
    {"ZS_HELMET",        21,  makeOffset(0.f, 16.f, 0.f)},    // 20
    {"BIP01 HEAD",       22,  makeOffset(0.f, 12.f, 0.f)},    // 21
    {"BIP01 NECK",       23,  makeOffset(0.f, 15.f, 0.f)},    // 22
    {"BIP01 SPINE2",     24,  makeOffset(0.f, 16.f, 0.f)},    // 23
    {"BIP01 SPINE1",     25,  makeOffset(0.f, 14.f, 0.f)},    // 24
    {"BIP01 SPINE",      26,  makeOffset(0.f, 12.f, 0.f)},    // 25
    {"BIP01 PELVIS",     27,  makeOffset(0.f, 95.f, 0.f)},    // 26 (note: logicalParent fixed below)
    {"BIP01",            -1,  makeOffset(0.f, 0.f, 0.f)},     // 27
    };

  asset::ModelHierarchy src{};
  src.nodes.reserve(sizeof(raw) / sizeof(raw[0]));
  for(size_t i = 0; i < sizeof(raw) / sizeof(raw[0]); ++i) {
    asset::ModelHierarchyNode n{};
    n.name         = raw[i].name;
    // Note: thighs (6, 7) hang from pelvis (26).
    int parent = raw[i].logicalParent;
    if(i == 6 || i == 7)
      parent = 26;
    n.parent_index = int16_t(parent);
    n.transform    = toAssetMat4(raw[i].local);
    src.nodes.push_back(std::move(n));
    }
  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = { 80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  Skeleton sk(src, nullptr, name);
  require(!sk.ordered, "unordered humanoid skeleton fixture must set ordered == false");
  return sk;
  }

// 110-node X-SOMA-like skeleton for BoneRole resolution (Gaze, Flinch, Lean).
Skeleton makeXSoma110Skeleton(std::string_view name) {
  asset::ModelHierarchy src{};
  auto addNode = [&](int16_t parent, const char* nodeName, float x, float y, float z) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.parent_index = parent;
    n.name         = nodeName;
    n.transform    = toAssetMat4(makeOffset(x, y, z));
    src.nodes.push_back(std::move(n));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root  = addNode(-1, "Root", 0.f, 0.f, 0.f);
  const int16_t hips  = addNode(root, "Hips", 0.f, 100.f, 0.f);
  const int16_t s1    = addNode(hips, "Spine1", 0.f, 6.f, 0.f);
  const int16_t s2    = addNode(s1, "Spine2", 0.f, 8.f, 0.f);
  const int16_t chest = addNode(s2, "Chest", 0.f, 8.f, 0.f);
  const int16_t neck1 = addNode(chest, "Neck1", 0.f, 28.f, 0.f);
  (void)addNode(neck1, "Neck2", 0.f, 8.f, 0.f);
  const int16_t head  = addNode(neck1, "Head", 0.f, 15.f, 0.f);
  (void)addNode(head, "HeadEnd", 0.f, 17.f, 0.f);
  (void)addNode(head, "Jaw", 0.f, 3.f, 0.f);
  (void)addNode(head, "LeftEye", -3.5f, 8.5f, 4.6f);
  (void)addNode(head, "RightEye", 3.5f, 8.5f, 4.6f);

  auto addArm = [&](const char* side, float sgn) {
    const int16_t sh = addNode(chest, (std::string(side) + "Shoulder").c_str(), sgn * 5.f, 25.f, 0.f);
    const int16_t ar = addNode(sh, (std::string(side) + "Arm").c_str(), sgn * 17.5f, 0.f, 0.f);
    const int16_t fa = addNode(ar, (std::string(side) + "ForeArm").c_str(), sgn * 28.5f, 0.f, 0.f);
    const int16_t ha = addNode(fa, (std::string(side) + "Hand").c_str(), sgn * 26.8f, 0.f, 0.f);

    const int16_t t1 = addNode(ha, (std::string(side) + "HandThumb1").c_str(), sgn * 2.f, 0.f, 2.f);
    const int16_t t2 = addNode(t1, (std::string(side) + "HandThumb2").c_str(), sgn * 4.f, 0.f, 0.f);
    const int16_t t3 = addNode(t2, (std::string(side) + "HandThumb3").c_str(), sgn * 3.f, 0.f, 0.f);
    (void)addNode(t3, (std::string(side) + "HandThumbEnd").c_str(), sgn * 3.f, 0.f, 0.f);

    for(const char* fn : {"Index", "Middle", "Ring", "Pinky"}) {
      int16_t p = ha;
      for(int k = 1; k <= 4; ++k)
        p = addNode(p, (std::string(side) + "Hand" + fn + std::to_string(k)).c_str(), sgn * 3.f, 0.f, 0.f);
      (void)addNode(p, (std::string(side) + "Hand" + fn + "End").c_str(), sgn * 2.f, 0.f, 0.f);
      }

    for(int k = 1; k <= 4; ++k)
      (void)addNode(fa, (std::string(side) + "ForeArmTwist" + std::to_string(k)).c_str(), sgn * float(k) * 5.f, 0.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      (void)addNode(ar, (std::string(side) + "ArmTwist" + std::to_string(k)).c_str(), sgn * float(k) * 5.f, 0.f, 0.f);
    };
  addArm("Left", -1.f);
  addArm("Right", 1.f);

  auto addLeg = [&](const char* side, float sgn) {
    const int16_t lg = addNode(hips, (std::string(side) + "Leg").c_str(), sgn * 11.f, -8.f, 0.f);
    const int16_t sh = addNode(lg, (std::string(side) + "Shin").c_str(), 0.f, -46.f, 4.f);
    const int16_t ft = addNode(sh, (std::string(side) + "Foot").c_str(), 0.f, -46.f, -4.f);
    const int16_t tb = addNode(ft, (std::string(side) + "ToeBase").c_str(), 0.f, 0.f, 13.f);
    (void)addNode(tb, (std::string(side) + "ToeEnd").c_str(), 0.f, 0.f, 7.f);
    for(int k = 1; k <= 4; ++k)
      (void)addNode(sh, (std::string(side) + "ShinTwist" + std::to_string(k)).c_str(), 0.f, -float(k) * 9.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      (void)addNode(lg, (std::string(side) + "LegTwist" + std::to_string(k)).c_str(), 0.f, -float(k) * 9.f, 0.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);

  require(src.nodes.size() == 110, "synthetic X-SOMA hierarchy must have exact 110 nodes");
  src.bbox.min       = {-40.f, 0.f, -40.f};
  src.bbox.max       = { 40.f, 190.f, 40.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

std::vector<Tempest::Matrix4x4> makeWorldPose(const Skeleton& skel, const Tempest::Matrix4x4& object,
                                              float headYawDeg = 0.f, float chestPitchDeg = 0.f,
                                              float pelvisYawDeg = 0.f) {
  const size_t n      = skel.nodes.size();
  const size_t pelvis = skel.findRole(BoneRole::Pelvis);
  const size_t chest  = skel.findRole(BoneRole::Chest);
  const size_t head   = skel.findRole(BoneRole::Head);

  std::vector<Tempest::Matrix4x4> local(n);
  for(size_t i = 0; i < n; ++i) {
    local[i] = skel.nodes[i].tr;
    if(pelvisYawDeg != 0.f && i == pelvis)
      local[i].rotateOY(pelvisYawDeg);
    if(chestPitchDeg != 0.f && i == chest)
      local[i].rotateOX(chestPitchDeg);
    if(headYawDeg != 0.f && i == head)
      local[i].rotateOY(headYawDeg);
    }

  std::vector<Tempest::Matrix4x4> tr(n);
  if(skel.ordered) {
    for(size_t i = 0; i < n; ++i) {
      const size_t p = skel.nodes[i].parent;
      tr[i] = (p < n ? tr[p] : object) * local[i];
      }
    } else {
    std::vector<uint8_t> done(n, 0);
    auto eval = [&](auto& self, size_t i) -> void {
      if(done[i])
        return;
      const size_t p = skel.nodes[i].parent;
      if(p < n) {
        self(self, p);
        tr[i] = tr[p] * local[i];
        } else {
        tr[i] = object * local[i];
        }
      done[i] = 1;
      };
    for(size_t i = 0; i < n; ++i)
      eval(eval, i);
    }
  return tr;
  }

asset::WorldMesh makeFlatFloorMesh() {
  asset::WorldMesh mesh;
  mesh.vertices = {{-4000.f, 0.f, -4000.f}, {-4000.f, 0.f, 4000.f}, {4000.f, 0.f, 4000.f}, {4000.f, 0.f, -4000.f}};
  mesh.materials.resize(1);
  mesh.materials[0].group        = asset::MaterialGroup::STONE;
  mesh.polygons.vertex_indices   = {0, 2, 1, 0, 3, 2};
  mesh.polygons.material_indices = {0, 0};
  return mesh;
  }

// ============================================================================
// Moved-from / unbound safety checks
// ============================================================================

void checkGazeUnboundSafe(Gaze& g, const std::vector<Tempest::Matrix4x4>& refPose, const char* label) {
  require(!g.isValid() && SmallRigsContract::rigPtr(g) == nullptr, label);
  require(!g.isActive() && g.isIdle(), label);
  Gaze::Input in{};
  in.active = true;
  in.target = {100.f, 150.f, 200.f};
  in.dt     = 16;
  in.talk   = {0.1f, 0.2f, 0.05f};
  in.steady = true;
  require(!g.update(in), label);
  require(!g.isActive() && g.isIdle(), label);
  g.clear();
  auto tr = refPose;
  g.syncFromSkeleton(tr.data(), tr.size());
  g.apply(tr.data(), tr.size());
  require(vecMatricesExact(tr, refPose), label);
  Gaze::Probe p{};
  p.valid  = true;
  p.active = true;
  p.weight = 1.f;
  p.yaw    = 12.f;
  p.error  = 3.f;
  g.probe(p);
  require(!p.valid && !p.active && p.weight == 0.f && p.yaw == 0.f && p.error == -1.f, label);
  }

void checkFlinchUnboundSafe(Flinch& f, const std::vector<Tempest::Matrix4x4>& refPose, const char* label) {
  require(!f.isValid() && SmallRigsContract::rigPtr(f) == nullptr, label);
  require(!f.isActive(), label);
  Flinch::Hit h{};
  h.dir      = {1.f, 0.f, 0.f};
  h.strength = 1.f;
  f.hit(h, {0.f, 0.f, 1.f});
  Flinch::Bump b{};
  b.kind     = Flinch::Bump::Wall;
  b.normal   = {0.f, 0.f, 1.f};
  b.strength = 1.f;
  f.bump(b, {0.f, 0.f, 1.f});
  Flinch::Input in{};
  in.dt = 16;
  require(!f.update(in) && !f.isActive(), label);
  auto tr = refPose;
  f.apply(tr.data(), tr.size());
  require(vecMatricesExact(tr, refPose), label);
  Flinch::Probe p{};
  p.valid  = true;
  p.active = true;
  p.bend   = 5.f;
  p.hits   = 4;
  p.bumps  = 3;
  f.probe(p);
  require(!p.valid && !p.active && p.bend == 0.f && p.hits == 0 && p.bumps == 0, label);
  }

void checkLeanUnboundSafe(Lean& l, const std::vector<Tempest::Matrix4x4>& refPose, const char* label) {
  require(!l.isValid() && SmallRigsContract::rigPtr(l) == nullptr, label);
  require(!l.isActive() && !l.hasOffset() && !l.isSettledAt({0.f, 0.f, 0.f}), label);
  Lean::Input in{};
  in.active   = true;
  in.grounded = true;
  in.position = {100.f, 0.f, 50.f};
  in.dt       = 16;
  require(!l.update(in) && !l.isActive() && !l.hasOffset(), label);
  auto tr = refPose;
  l.apply(tr.data(), tr.size(), {0.f, 0.f, 0.f});
  require(vecMatricesExact(tr, refPose), label);
  Lean::Probe p{};
  p.valid  = true;
  p.active = true;
  p.roll   = 7.f;
  p.pitch  = 4.f;
  l.probe(p);
  require(!p.valid && !p.active && p.roll == 0.f && p.pitch == 0.f, label);
  }

void checkAimUnboundSafe(Aim& a, const std::vector<Tempest::Matrix4x4>& refPose, const char* label) {
  require(!a.isValid() && SmallRigsContract::rigPtr(a) == nullptr, label);
  require(!a.isActive() && !a.needsApply() && !a.needsFinish() && !a.isSteady(), label);
  require(a.trackError() == -1.f && a.appliedLean() == 0.f, label);
  require(vec3Exact(a.appliedDirection(), {1.f, 0.f, 0.f}), label);
  require(vec3Exact(a.pelvisOffset(), Tempest::Vec3{}), label);
  const auto lr = a.leanNeeded(nullptr, {0.f, 0.f, 0.f}, 0.f, {1.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, 1.f, {});
  require(lr.angle == 0.f && !lr.visible && !lr.edge, label);
  Aim::Input in{};
  in.active = true;
  in.arrow  = true;
  in.manual = true;
  in.dir    = {0.f, 0.f, 1.f};
  in.forward = {0.f, 0.f, 1.f};
  in.lean   = 0.5f;
  in.dt     = 16;
  require(!a.update(in) && !a.isActive() && !a.needsApply() && !a.needsFinish(), label);
  auto tr = refPose;
  a.apply(tr.data(), tr.size(), {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
  a.finish(tr.data(), tr.size(), {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
  require(vecMatricesExact(tr, refPose), label);
  Aim::Probe p{};
  p.valid  = true;
  p.active = true;
  p.steady = true;
  p.weight = 1.f;
  p.error  = 4.f;
  a.probe(p);
  require(!p.valid && !p.active && !p.steady && p.weight == 0.f && p.error == -1.f, label);
  }

void checkQuiverHandUnboundSafe(QuiverHand& q, const std::vector<Tempest::Matrix4x4>& refPose, const char* label) {
  require(!q.isValid() && SmallRigsContract::rigPtr(q) == nullptr, label);
  require(q.weight() == 0.f && q.miss() == -1.f, label);
  QuiverHand::Input in{};
  in.weight = 1.f;
  in.grip   = makeOffset(-15.f, -20.f, -15.f);
  require(!q.update(in), label);
  require(q.weight() == 0.f && q.miss() == -1.f, label);
  auto tr = refPose;
  q.apply(tr.data(), tr.size());
  require(vecMatricesExact(tr, refPose), label);
  }

// ============================================================================
// 1 & 2. Footprint, RigCacheSlot sharing, probeCpuBytes(), 0-alloc invariants
// ============================================================================

void testFootprintAndAllocationSharing() {
  require(sizeof(Gaze) < sizeof(BaselineGaze) && (sizeof(BaselineGaze) - sizeof(Gaze)) >= 96,
          "Gaze must shed 3 vectors, 5 size_t indices, valid, faceFixed, upAxis, upSign");
  require(sizeof(Flinch) < sizeof(BaselineFlinch) && (sizeof(BaselineFlinch) - sizeof(Flinch)) >= 72,
          "Flinch must shed 3 vectors, 3 size_t indices, valid");
  require(sizeof(Lean) < sizeof(BaselineLean) && (sizeof(BaselineLean) - sizeof(Lean)) >= 72,
          "Lean must shed 3 vectors, 3 size_t indices, valid");
  require(sizeof(Aim) < sizeof(BaselineAim) && (sizeof(BaselineAim) - sizeof(Aim)) >= 112,
          "Aim must shed 4 vectors, 5 size_t indices, valid");
  require(sizeof(QuiverHand) < sizeof(BaselineQuiverHand) && (sizeof(BaselineQuiverHand) - sizeof(QuiverHand)) >= 96,
          "QuiverHand must shed 3 vectors, 5 size_t indices, valid");
  require(sizeof(Pose) < 8192, "sizeof(Pose) must stay compact (< 8 KiB)");

  const Skeleton skel45_a = makeHumanoidSkeleton(45, "SMALL_RIGS_45A.MDS");
  const Skeleton skel45_b = makeHumanoidSkeleton(45, "SMALL_RIGS_45B.MDS");
  const Skeleton skel65   = makeHumanoidSkeleton(65, "SMALL_RIGS_65.MDS");

  for(const Skeleton* sk : {&skel45_a, &skel45_b, &skel65}) {
    require(sk->gazeRigCache().cachedBytes() == 0, "fresh Skeleton gazeRigCache must be 0");
    require(sk->flinchRigCache().cachedBytes() == 0, "fresh Skeleton flinchRigCache must be 0");
    require(sk->leanRigCache().cachedBytes() == 0, "fresh Skeleton leanRigCache must be 0");
    require(sk->aimRigCache().cachedBytes() == 0, "fresh Skeleton aimRigCache must be 0");
    require(sk->quiverHandRigCache().cachedBytes() == 0, "fresh Skeleton quiverHandRigCache must be 0");
    }

  const size_t baseCpu45 = skel45_a.probeCpuBytes();
  const size_t baseCpu65 = skel65.probeCpuBytes();

  // Cold first bind on 45-bone humanoid
  Gaze       g45_1;
  Flinch     f45_1;
  Lean       l45_1;
  Aim        a45_1;
  QuiverHand q45_1;
  uint64_t cg45 = 0, cf45 = 0, cl45 = 0, ca45 = 0, cq45 = 0;
  uint64_t cg45B = 0, cf45B = 0, cl45B = 0, ca45B = 0, cq45B = 0;
  { ScopedAllocCounter c(cg45, cg45B); g45_1.setSkeleton(&skel45_a); }
  require(g45_1.isValid() && SmallRigsContract::rigPtr(g45_1) != nullptr, "45-bone Gaze bind must succeed");
  if(kCanCountAllocs)
    require(cg45 >= 1 && cg45 <= 2 && cg45B > 0, "45-bone Gaze cold bind must do 1..2 heap allocations");
  require(skel45_a.gazeRigCache().cachedBytes() > 0 && skel45_a.gazeRigCache().cachedBytes() < 2048,
          "45-bone Gaze::Rig must fit in (0, 2048) B");
  require(skel45_a.probeCpuBytes() == baseCpu45 + skel45_a.gazeRigCache().cachedBytes(),
          "probeCpuBytes() must include gazeRigCache");

  { ScopedAllocCounter c(cf45, cf45B); f45_1.setSkeleton(&skel45_a); }
  require(f45_1.isValid() && SmallRigsContract::rigPtr(f45_1) != nullptr, "45-bone Flinch bind must succeed");
  if(kCanCountAllocs)
    require(cf45 >= 1 && cf45 <= 2 && cf45B > 0, "45-bone Flinch cold bind must do 1..2 heap allocations");
  require(skel45_a.flinchRigCache().cachedBytes() > 0 && skel45_a.flinchRigCache().cachedBytes() < 2048,
          "45-bone Flinch::Rig must fit in (0, 2048) B");

  { ScopedAllocCounter c(cl45, cl45B); l45_1.setSkeleton(&skel45_a); }
  require(l45_1.isValid() && SmallRigsContract::rigPtr(l45_1) != nullptr, "45-bone Lean bind must succeed");
  if(kCanCountAllocs)
    require(cl45 >= 1 && cl45 <= 2 && cl45B > 0, "45-bone Lean cold bind must do 1..2 heap allocations");
  require(skel45_a.leanRigCache().cachedBytes() > 0 && skel45_a.leanRigCache().cachedBytes() < 2048,
          "45-bone Lean::Rig must fit in (0, 2048) B");

  { ScopedAllocCounter c(ca45, ca45B); a45_1.setSkeleton(&skel45_a); }
  require(a45_1.isValid() && SmallRigsContract::rigPtr(a45_1) != nullptr, "45-bone Aim bind must succeed");
  if(kCanCountAllocs)
    require(ca45 >= 1 && ca45 <= 2 && ca45B > 0, "45-bone Aim cold bind must do 1..2 heap allocations");
  require(skel45_a.aimRigCache().cachedBytes() > 0 && skel45_a.aimRigCache().cachedBytes() < 2048,
          "45-bone Aim::Rig must fit in (0, 2048) B");

  { ScopedAllocCounter c(cq45, cq45B); q45_1.setSkeleton(&skel45_a); }
  require(q45_1.isValid() && SmallRigsContract::rigPtr(q45_1) != nullptr, "45-bone QuiverHand bind must succeed");
  if(kCanCountAllocs)
    require(cq45 >= 1 && cq45 <= 2 && cq45B > 0, "45-bone QuiverHand cold bind must do 1..2 heap allocations");
  require(skel45_a.quiverHandRigCache().cachedBytes() > 0 && skel45_a.quiverHandRigCache().cachedBytes() < 2048,
          "45-bone QuiverHand::Rig must fit in (0, 2048) B");

  const size_t sum45 = skel45_a.gazeRigCache().cachedBytes() + skel45_a.flinchRigCache().cachedBytes() +
                       skel45_a.leanRigCache().cachedBytes() + skel45_a.aimRigCache().cachedBytes() +
                       skel45_a.quiverHandRigCache().cachedBytes();
  require(skel45_a.probeCpuBytes() == baseCpu45 + sum45,
          "45-bone Skeleton::probeCpuBytes() must equal baseline + exact sum of all 5 cachedBytes()");

  // Warm bind on 45-bone skeleton -> 0 allocs, exact Rig* sharing
  Gaze       g45_2;
  Flinch     f45_2;
  Lean       l45_2;
  Aim        a45_2;
  QuiverHand q45_2;
  uint64_t   wAllocs = 0, wBytes = 0;
  {
    ScopedAllocCounter c(wAllocs, wBytes);
    g45_2.setSkeleton(&skel45_a);
    f45_2.setSkeleton(&skel45_a);
    l45_2.setSkeleton(&skel45_a);
    a45_2.setSkeleton(&skel45_a);
    q45_2.setSkeleton(&skel45_a);
  }
  if(kCanCountAllocs)
    require(wAllocs == 0 && wBytes == 0, "warm 45-bone binds across all 5 classes must perform 0 heap allocations");
  require(SmallRigsContract::rigPtr(g45_2) == SmallRigsContract::rigPtr(g45_1) &&
          SmallRigsContract::rigPtr(f45_2) == SmallRigsContract::rigPtr(f45_1) &&
          SmallRigsContract::rigPtr(l45_2) == SmallRigsContract::rigPtr(l45_1) &&
          SmallRigsContract::rigPtr(a45_2) == SmallRigsContract::rigPtr(a45_1) &&
          SmallRigsContract::rigPtr(q45_2) == SmallRigsContract::rigPtr(q45_1),
          "warm 45-bone binds must share exact Rig*");
  require(skel45_a.probeCpuBytes() == baseCpu45 + sum45, "repeated warm binds must not change probeCpuBytes()");

  // Cold & warm 65-bone binds
  Gaze       g65_1, g65_2;
  Flinch     f65_1, f65_2;
  Lean       l65_1, l65_2;
  Aim        a65_1, a65_2;
  QuiverHand q65_1, q65_2;
  uint64_t   c65Allocs = 0, c65Bytes = 0, w65Allocs = 0, w65Bytes = 0;
  {
    ScopedAllocCounter c(c65Allocs, c65Bytes);
    g65_1.setSkeleton(&skel65);
    f65_1.setSkeleton(&skel65);
    l65_1.setSkeleton(&skel65);
    a65_1.setSkeleton(&skel65);
    q65_1.setSkeleton(&skel65);
  }
  require(g65_1.isValid() && f65_1.isValid() && l65_1.isValid() && a65_1.isValid() && q65_1.isValid(),
          "65-bone humanoid cold binds must all succeed");
  if(kCanCountAllocs)
    require(c65Allocs >= 5 && c65Allocs <= 10 && c65Bytes > 0, "65-bone cold binds must do 5..10 heap allocations total");
  for(size_t b : {skel65.gazeRigCache().cachedBytes(), skel65.flinchRigCache().cachedBytes(),
                  skel65.leanRigCache().cachedBytes(), skel65.aimRigCache().cachedBytes(),
                  skel65.quiverHandRigCache().cachedBytes()}) {
    require(b > 0 && b < 2560, "65-bone Rig cachedBytes() must fit in (0, 2560) B");
    }
  const size_t sum65 = skel65.gazeRigCache().cachedBytes() + skel65.flinchRigCache().cachedBytes() +
                       skel65.leanRigCache().cachedBytes() + skel65.aimRigCache().cachedBytes() +
                       skel65.quiverHandRigCache().cachedBytes();
  require(skel65.probeCpuBytes() == baseCpu65 + sum65,
          "65-bone Skeleton::probeCpuBytes() must equal baseline + exact sum of all 5 cachedBytes()");
  {
    ScopedAllocCounter c(w65Allocs, w65Bytes);
    g65_2.setSkeleton(&skel65);
    f65_2.setSkeleton(&skel65);
    l65_2.setSkeleton(&skel65);
    a65_2.setSkeleton(&skel65);
    q65_2.setSkeleton(&skel65);
  }
  if(kCanCountAllocs)
    require(w65Allocs == 0 && w65Bytes == 0, "warm 65-bone binds across all 5 classes must perform 0 heap allocations");
  require(SmallRigsContract::rigPtr(g65_2) == SmallRigsContract::rigPtr(g65_1) &&
          SmallRigsContract::rigPtr(f65_2) == SmallRigsContract::rigPtr(f65_1) &&
          SmallRigsContract::rigPtr(l65_2) == SmallRigsContract::rigPtr(l65_1) &&
          SmallRigsContract::rigPtr(a65_2) == SmallRigsContract::rigPtr(a65_1) &&
          SmallRigsContract::rigPtr(q65_2) == SmallRigsContract::rigPtr(q65_1),
          "warm 65-bone binds must share exact Rig*");

  // Bound value copy ctor & copy assignment -> 0 heap allocations
  uint64_t valCopyAllocs = 0, valCopyBytes = 0;
  {
    Gaze gDst; Flinch fDst; Lean lDst; Aim aDst; QuiverHand qDst;
    {
      ScopedAllocCounter c(valCopyAllocs, valCopyBytes);
      Gaze       gC(g45_1);
      Flinch     fC(f45_1);
      Lean       lC(l45_1);
      Aim        aC(a45_1);
      QuiverHand qC(q45_1);
      gDst = gC;
      fDst = fC;
      lDst = lC;
      aDst = aC;
      qDst = qC;
    }
    if(kCanCountAllocs)
      require(valCopyAllocs == 0 && valCopyBytes == 0,
              "bound value copy ctor & assignment across all 5 classes must perform 0 heap allocations");
    require(SmallRigsContract::rigPtr(gDst) == SmallRigsContract::rigPtr(g45_1) &&
            SmallRigsContract::rigPtr(fDst) == SmallRigsContract::rigPtr(f45_1) &&
            SmallRigsContract::rigPtr(lDst) == SmallRigsContract::rigPtr(l45_1) &&
            SmallRigsContract::rigPtr(aDst) == SmallRigsContract::rigPtr(a45_1) &&
            SmallRigsContract::rigPtr(qDst) == SmallRigsContract::rigPtr(q45_1),
            "bound value copies must share exact Rig*");
  }

  // Pose sharing, same-skeleton Pose::setSkeleton(), cross-skeleton warm Pose::setSkeleton(), and Pose copy 0-allocs
  {
    Pose p1, p2, pPrimerB;
    p1.setSkeleton(&skel45_a);
    p2.setSkeleton(&skel45_a);
    // Prime all 9 IK rig caches on skel45_b without allocating lazy IK states.
    pPrimerB.setSkeleton(&skel45_b);
    require(pPrimerB.isGazeValid() && pPrimerB.isFlinchValid() && pPrimerB.isLeanValid() &&
            pPrimerB.isAimValid() && pPrimerB.isQuiverHandValid() &&
            !pPrimerB.hasGroundIkAllocated() && !pPrimerB.hasReactionIkAllocated() && !pPrimerB.hasArcheryIkAllocated(),
            "priming IK validity on skel45_b must not allocate GroundIk/ReactionIk/ArcheryIk state");

    require(p1.isGazeValid() && p1.isFlinchValid() && p1.isLeanValid() &&
            p1.isAimValid() && p1.isQuiverHandValid() &&
            !p1.hasGroundIkAllocated() && !p1.hasReactionIkAllocated() && !p1.hasArcheryIkAllocated(),
            "idle Pose must validate all 5 small rigs without allocating lazy IK states");
    require(p2.isGazeValid() && p2.isFlinchValid() && p2.isLeanValid() &&
            p2.isAimValid() && p2.isQuiverHandValid() &&
            !p2.hasGroundIkAllocated() && !p2.hasReactionIkAllocated() && !p2.hasArcheryIkAllocated(),
            "second idle Pose must validate all 5 small rigs without allocating lazy IK states");

    uint64_t samePoseAllocs = 0, samePoseBytes = 0;
    {
      ScopedAllocCounter c(samePoseAllocs, samePoseBytes);
      p1.setSkeleton(&skel45_a);
    }
    if(kCanCountAllocs)
      require(samePoseAllocs == 0 && samePoseBytes == 0,
              "same-skeleton Pose::setSkeleton() must perform 0 heap allocations");

    uint64_t crossPoseAllocs = 0, crossPoseBytes = 0;
    {
      ScopedAllocCounter c(crossPoseAllocs, crossPoseBytes);
      p1.setSkeleton(&skel45_b);
    }
    if(kCanCountAllocs)
      require(crossPoseAllocs == 0 && crossPoseBytes == 0,
              "cross-skeleton warm Pose::setSkeleton(skel45_a -> skel45_b) must perform 0 total heap allocations");
    require(p1.isGazeValid() && p1.isFlinchValid() && p1.isLeanValid() &&
            p1.isAimValid() && p1.isQuiverHandValid() &&
            !p1.hasGroundIkAllocated() && !p1.hasReactionIkAllocated() && !p1.hasArcheryIkAllocated(),
            "cross-skeleton warm Pose::setSkeleton() must validate skel45_b without allocating lazy IK states");

    // Bound-idle Pose copy assignment (p2 on skel45_a = p1 on skel45_b, matching 45 bones) -> 0 total allocs
    uint64_t poseAssignAllocs = 0, poseAssignBytes = 0;
    {
      ScopedAllocCounter c(poseAssignAllocs, poseAssignBytes);
      p2 = p1;
    }
    if(kCanCountAllocs)
      require(poseAssignAllocs == 0 && poseAssignBytes == 0,
              "bound-idle Pose copy assignment with matching bone count must perform 0 total heap allocations");
    require(p2.isGazeValid() && p2.isFlinchValid() && p2.isLeanValid() &&
            p2.isAimValid() && p2.isQuiverHandValid() &&
            !p2.hasGroundIkAllocated() && !p2.hasReactionIkAllocated() && !p2.hasArcheryIkAllocated(),
            "idle Pose copy assignment must keep lazy IK states unallocated");

    // Bound-idle Pose copy ctor -> 0 IK-subtree allocations (only 1 BoneSlab + 4 AnimBlend vectors)
    uint64_t poseCopyCtorAllocs = 0, poseCopyCtorBytes = 0;
    {
      ScopedAllocCounter c(poseCopyCtorAllocs, poseCopyCtorBytes);
      Pose localCopy(p1);
      doNotOptimize(localCopy);
      require(localCopy.isGazeValid() && localCopy.isFlinchValid() && localCopy.isLeanValid() &&
              localCopy.isAimValid() && localCopy.isQuiverHandValid() &&
              !localCopy.hasGroundIkAllocated() && !localCopy.hasReactionIkAllocated() && !localCopy.hasArcheryIkAllocated(),
              "idle Pose copy ctor must keep lazy IK states unallocated");
    }
    if(kCanCountAllocs)
      require(poseCopyCtorAllocs <= 5 && poseCopyCtorBytes > 0,
              "bound-idle Pose copy ctor must allocate only BoneSlab + AnimBlend (0 IK-subtree allocs)");

    // Active Pose Gaze/Flinch/Lean/Aim/QuiverHand Rig* sharing across instances and copies
    Gaze::Input gIn{};
    gIn.active = true; gIn.forward = {0.f, 0.f, 1.f}; gIn.target = {260.f, 170.f, 40.f};
    gIn.source = Gaze::Source::Talk; gIn.dt = 100;
    Aim::Input aIn{};
    aIn.active = true; aIn.arrow = false; aIn.manual = true;
    aIn.forward = {0.f, 0.f, 1.f}; aIn.dir = {0.3f, -0.4f, 0.85f};
    aIn.lean = 0.4f; aIn.dt = 100;
    QuiverHand::Input qIn{};
    qIn.weight = 0.9f;
    qIn.grip   = makeOffset(-15.f, -12.f, -14.f);

    Pose pActiveA;
    pActiveA.setSkeleton(&skel45_a);
    require(pActiveA.updateGaze(gIn) && pActiveA.hasReactionIkAllocated(),
            "active Gaze update on skel45_a must allocate ReactionIkState");
    pActiveA.flinchHit({{1.f, 0.f, 0.f}, 0.8f, 0.5f, 1.f}, {0.f, 0.f, 1.f});
    require(pActiveA.updateFlinch({{0.f, 0.f, 1.f}, false, 16}),
            "active Flinch update on skel45_a must succeed");
    require(!pActiveA.updateLean({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80}) &&
            pActiveA.updateLean({true, true, {0.f, 4.f, 40.f}, {0.2f, 0.f, 0.98f}, 80}) &&
            pActiveA.hasGroundIkAllocated(),
            "active Lean update on skel45_a must allocate GroundIkState");
    require(pActiveA.updateAim(aIn) && pActiveA.updateQuiverHand(qIn) && pActiveA.hasArcheryIkAllocated(),
            "active Aim/QuiverHand updates on skel45_a must allocate ArcheryIkState");
    require(SmallRigsContract::rigPtr(pActiveA.gazeIk()) == SmallRigsContract::rigPtr(g45_1) &&
            SmallRigsContract::rigPtr(pActiveA.flinchIk()) == SmallRigsContract::rigPtr(f45_1) &&
            SmallRigsContract::rigPtr(pActiveA.leanIk()) == SmallRigsContract::rigPtr(l45_1) &&
            SmallRigsContract::rigPtr(pActiveA.aimIk()) == SmallRigsContract::rigPtr(a45_1) &&
            SmallRigsContract::rigPtr(pActiveA.quiverHandIk()) == SmallRigsContract::rigPtr(q45_1),
            "active Pose must share skel45_a's cached Rig*s across all 5 small rigs");

    require(p1.updateGaze(gIn) && pPrimerB.updateGaze(gIn) &&
            !p1.updateLean({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80}) &&
            !pPrimerB.updateLean({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80}) &&
            p1.updateAim(aIn) && p1.updateQuiverHand(qIn) &&
            pPrimerB.updateAim(aIn) && pPrimerB.updateQuiverHand(qIn) &&
            p1.hasGroundIkAllocated() && pPrimerB.hasGroundIkAllocated() &&
            p1.hasReactionIkAllocated() && pPrimerB.hasReactionIkAllocated(),
            "active IK updates on skel45_b must succeed and allocate lazy IK states");
    require(SmallRigsContract::rigPtr(p1.gazeIk()) == SmallRigsContract::rigPtr(pPrimerB.gazeIk()) &&
            SmallRigsContract::rigPtr(p1.flinchIk()) == SmallRigsContract::rigPtr(pPrimerB.flinchIk()) &&
            SmallRigsContract::rigPtr(p1.leanIk()) == SmallRigsContract::rigPtr(pPrimerB.leanIk()) &&
            SmallRigsContract::rigPtr(p1.aimIk()) == SmallRigsContract::rigPtr(pPrimerB.aimIk()) &&
            SmallRigsContract::rigPtr(p1.quiverHandIk()) == SmallRigsContract::rigPtr(pPrimerB.quiverHandIk()),
            "cross-skeleton warm Pose::setSkeleton() must switch active Pose to skel45_b's cached Rig*s");
    Pose activeCopy(p1);
    require(activeCopy.hasGroundIkAllocated() && activeCopy.hasReactionIkAllocated() && activeCopy.hasArcheryIkAllocated() &&
            SmallRigsContract::rigPtr(activeCopy.gazeIk()) == SmallRigsContract::rigPtr(p1.gazeIk()) &&
            SmallRigsContract::rigPtr(activeCopy.flinchIk()) == SmallRigsContract::rigPtr(p1.flinchIk()) &&
            SmallRigsContract::rigPtr(activeCopy.leanIk()) == SmallRigsContract::rigPtr(p1.leanIk()) &&
            SmallRigsContract::rigPtr(activeCopy.aimIk()) == SmallRigsContract::rigPtr(p1.aimIk()) &&
            SmallRigsContract::rigPtr(activeCopy.quiverHandIk()) == SmallRigsContract::rigPtr(p1.quiverHandIk()),
            "active Pose copy ctor must share all 5 small Rig*s");
  }

  // 0-alloc rejection: nullptr, empty, 1-node, 65536-node, empty tr (Aim), missing/broken/self-parent/2-node cycle
  {
    const auto refPose = makeWorldPose(skel45_a, Tempest::Matrix4x4::mkIdentity());
    Gaze       gNull;
    Flinch     fNull;
    Lean       lNull;
    Aim        aNull;
    QuiverHand qNull;
    uint64_t   nullAllocs = 0, nullBytes = 0;
    {
      ScopedAllocCounter c(nullAllocs, nullBytes);
      gNull.setSkeleton(nullptr);
      fNull.setSkeleton(nullptr);
      lNull.setSkeleton(nullptr);
      aNull.setSkeleton(nullptr);
      qNull.setSkeleton(nullptr);
    }
    if(kCanCountAllocs)
      require(nullAllocs == 0 && nullBytes == 0, "nullptr setSkeleton must perform 0 heap allocations");
    checkGazeUnboundSafe(gNull, refPose, "nullptr Gaze must be invalid and safe");
    checkFlinchUnboundSafe(fNull, refPose, "nullptr Flinch must be invalid and safe");
    checkLeanUnboundSafe(lNull, refPose, "nullptr Lean must be invalid and safe");
    checkAimUnboundSafe(aNull, refPose, "nullptr Aim must be invalid and safe");
    checkQuiverHandUnboundSafe(qNull, refPose, "nullptr QuiverHand must be invalid and safe");
  }

  {
    Skeleton sk0 = makeHumanoidSkeleton(45, "SMALL_EMPTY.MDS");
    sk0.nodes.clear();
    sk0.tr.clear();

    asset::ModelHierarchy src1{};
    asset::ModelHierarchyNode n1{};
    n1.parent_index = -1;
    n1.name         = "BIP01";
    n1.transform    = toAssetMat4(makeOffset(0.f, 0.f, 0.f));
    src1.nodes.push_back(std::move(n1));
    src1.bbox.min = {-10.f, 0.f, -10.f};
    src1.bbox.max = { 10.f, 10.f, 10.f};
    src1.collision_bbox = src1.bbox;
    const Skeleton sk1(src1, nullptr, "SMALL_ONE.MDS");

    // 65535-node boundary must succeed for all 5 classes
    Skeleton sk65535 = makeHumanoidSkeleton(45, "SMALL_65535.MDS");
    const size_t chestIdx = sk65535.findNode("BIP01 SPINE2");
    sk65535.nodes.reserve(65535);
    while(sk65535.nodes.size() < 65535) {
      Skeleton::Node extra{};
      extra.parent = chestIdx;
      extra.tr     = Tempest::Matrix4x4::mkIdentity();
      extra.name   = "EXTRA_MAX_BONE";
      sk65535.nodes.push_back(std::move(extra));
      }
    sk65535.tr.resize(65535, Tempest::Matrix4x4::mkIdentity());
    {
      Gaze gMax; Flinch fMax; Lean lMax; Aim aMax; QuiverHand qMax;
      gMax.setSkeleton(&sk65535);
      fMax.setSkeleton(&sk65535);
      lMax.setSkeleton(&sk65535);
      aMax.setSkeleton(&sk65535);
      qMax.setSkeleton(&sk65535);
      require(gMax.isValid() && fMax.isValid() && lMax.isValid() && aMax.isValid() && qMax.isValid() &&
              SmallRigsContract::rigPtr(gMax) != nullptr && SmallRigsContract::rigPtr(fMax) != nullptr &&
              SmallRigsContract::rigPtr(lMax) != nullptr && SmallRigsContract::rigPtr(aMax) != nullptr &&
              SmallRigsContract::rigPtr(qMax) != nullptr &&
              sk65535.gazeRigCache().cachedBytes() > 0 && sk65535.flinchRigCache().cachedBytes() > 0 &&
              sk65535.leanRigCache().cachedBytes() > 0 && sk65535.aimRigCache().cachedBytes() > 0 &&
              sk65535.quiverHandRigCache().cachedBytes() > 0,
              "65535-node (UINT16_MAX) skeleton must succeed and cache valid Rigs for all 5 classes");
    }

    Skeleton sk65536 = makeHumanoidSkeleton(45, "SMALL_65536.MDS");
    sk65536.nodes.resize(65536);

    for(const Skeleton* sk : std::array<const Skeleton*, 3>{&sk0, &sk1, &sk65536}) {
      for(int pass = 0; pass < 2; ++pass) {
        Gaze g; Flinch f; Lean l; Aim a; QuiverHand q;
        uint64_t allocs = 0, bytes = 0;
        {
          ScopedAllocCounter c(allocs, bytes);
          g.setSkeleton(sk);
          f.setSkeleton(sk);
          l.setSkeleton(sk);
          a.setSkeleton(sk);
          q.setSkeleton(sk);
        }
        if(kCanCountAllocs)
          require(allocs == 0 && bytes == 0,
                  "0/1/65536-node rejected skeletons must perform 0 allocs on first & repeated binds");
        require(!g.isValid() && !f.isValid() && !l.isValid() && !a.isValid() && !q.isValid() &&
                SmallRigsContract::rigPtr(g) == nullptr && SmallRigsContract::rigPtr(f) == nullptr &&
                SmallRigsContract::rigPtr(l) == nullptr && SmallRigsContract::rigPtr(a) == nullptr &&
                SmallRigsContract::rigPtr(q) == nullptr &&
                sk->gazeRigCache().cachedBytes() == 0 && sk->flinchRigCache().cachedBytes() == 0 &&
                sk->leanRigCache().cachedBytes() == 0 && sk->aimRigCache().cachedBytes() == 0 &&
                sk->quiverHandRigCache().cachedBytes() == 0,
                "0/1/65536-node skeletons must leave all 5 rigs invalid and cachedBytes()==0");
        }
      }

    // Empty tr for Aim -> 0 allocs on first and repeated binds
    Skeleton skEmptyTr = makeHumanoidSkeleton(45, "SMALL_AIM_EMPTY_TR.MDS");
    skEmptyTr.tr.clear();
    for(int pass = 0; pass < 2; ++pass) {
      Aim a;
      uint64_t allocs = 0, bytes = 0;
      { ScopedAllocCounter c(allocs, bytes); a.setSkeleton(&skEmptyTr); }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0, "empty tr must reject Aim with 0 heap allocations");
      require(!a.isValid() && SmallRigsContract::rigPtr(a) == nullptr &&
              skEmptyTr.aimRigCache().cachedBytes() == 0,
              "empty tr must leave Aim invalid and cachedBytes()==0");
      }

    auto verifyZeroAllocReject = [](auto&& makeInstance, const Skeleton& sk, auto&& cacheFn, const char* label) {
      for(int pass = 0; pass < 2; ++pass) {
        auto inst = makeInstance();
        uint64_t allocs = 0, bytes = 0;
        { ScopedAllocCounter c(allocs, bytes); inst.setSkeleton(&sk); }
        if(kCanCountAllocs)
          require(allocs == 0 && bytes == 0, label);
        require(!inst.isValid() && SmallRigsContract::rigPtr(inst) == nullptr && cacheFn(sk).cachedBytes() == 0, label);
        }
      };

    // Gaze rejections: missing head, self-parent, 2-node cycles on required & optional bones
    {
      HumanoidOpts noHead{};
      noHead.withHead = false;
      const Skeleton skNoHead = makeHumanoidSkeleton(32, "GAZE_NOHEAD.MDS", noHead);
      verifyZeroAllocReject([] { return Gaze(); }, skNoHead,
                            [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.gazeRigCache(); },
                            "Gaze missing head must reject with 0 allocs");

      for(int mode = 0; mode < 6; ++mode) {
        Skeleton skCyc = makeHumanoidSkeleton(36, "GAZE_CYCLE.MDS");
        const size_t head   = skCyc.findRole(BoneRole::Head);
        const size_t neck   = skCyc.findRole(BoneRole::Neck);
        const size_t chest  = skCyc.findRole(BoneRole::Chest);
        const size_t waist  = skCyc.findRole(BoneRole::Spine1);
        const size_t spine  = skCyc.findRole(BoneRole::Spine);
        const size_t lthigh = skCyc.findRole(BoneRole::LeftThigh);
        const size_t rthigh = skCyc.findRole(BoneRole::RightThigh);
        const size_t pelvis = skCyc.findRole(BoneRole::Pelvis);
        switch(mode) {
          case 0: skCyc.nodes[head].parent = head; break; // self-parent on required head
          case 1: skCyc.nodes[head].parent = neck; skCyc.nodes[neck].parent = head; break; // 2-node cycle on head
          case 2: skCyc.nodes[chest].parent = waist; skCyc.nodes[waist].parent = chest; break; // cycle on optional chest/waist
          case 3: skCyc.nodes[waist].parent = spine; skCyc.nodes[spine].parent = waist; break; // cycle on optional waist
          case 4: skCyc.nodes[lthigh].parent = pelvis; skCyc.nodes[pelvis].parent = lthigh; break; // cycle on optional lthigh
          case 5: skCyc.nodes[rthigh].parent = rthigh; break; // self-parent on optional rthigh
          default: break;
          }
        verifyZeroAllocReject([] { return Gaze(); }, skCyc,
                              [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.gazeRigCache(); },
                              "Gaze cyclic/self-parent skeleton must reject with 0 allocs");
        }
    }

    // Flinch rejections: missing head, self-parent, 2-node cycles on required & optional bones
    {
      HumanoidOpts noHead{};
      noHead.withHead = false;
      const Skeleton skNoHead = makeHumanoidSkeleton(32, "FLINCH_NOHEAD.MDS", noHead);
      verifyZeroAllocReject([] { return Flinch(); }, skNoHead,
                            [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.flinchRigCache(); },
                            "Flinch missing head must reject with 0 allocs");

      for(int mode = 0; mode < 4; ++mode) {
        Skeleton skCyc = makeHumanoidSkeleton(36, "FLINCH_CYCLE.MDS");
        const size_t head  = skCyc.findNode("BIP01 HEAD");
        const size_t neck  = skCyc.findNode("BIP01 NECK");
        const size_t chest = skCyc.findNode("BIP01 SPINE2");
        const size_t waist = skCyc.findNode("BIP01 SPINE1");
        switch(mode) {
          case 0: skCyc.nodes[head].parent = head; break;
          case 1: skCyc.nodes[head].parent = neck; skCyc.nodes[neck].parent = head; break;
          case 2: skCyc.nodes[waist].parent = chest; skCyc.nodes[chest].parent = waist; break;
          case 3: skCyc.nodes[chest].parent = chest; break;
          default: break;
          }
        verifyZeroAllocReject([] { return Flinch(); }, skCyc,
                              [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.flinchRigCache(); },
                              "Flinch cyclic/self-parent skeleton must reject with 0 allocs");
        }
    }

    // Lean rejections: missing spine/lfoot/rfoot, self-parent, 2-node cycles
    {
      HumanoidOpts noLegs{}; noLegs.withLegs = false;
      HumanoidOpts noFeet{}; noFeet.withFeet = false;
      HumanoidOpts noSpines{}; noSpines.withSpine = false; noSpines.withSpine1 = false;
      for(const auto& skBad : {makeHumanoidSkeleton(24, "LEAN_NOLEGS.MDS", noLegs),
                               makeHumanoidSkeleton(24, "LEAN_NOFEET.MDS", noFeet),
                               makeHumanoidSkeleton(24, "LEAN_NOSPINE.MDS", noSpines)}) {
        verifyZeroAllocReject([] { return Lean(); }, skBad,
                              [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.leanRigCache(); },
                              "Lean missing required bone must reject with 0 allocs");
        }
      for(int mode = 0; mode < 4; ++mode) {
        Skeleton skCyc = makeHumanoidSkeleton(36, "LEAN_CYCLE.MDS");
        const size_t spine  = skCyc.findRole(BoneRole::Spine);
        const size_t pelvis = skCyc.findRole(BoneRole::Pelvis);
        const size_t lfoot  = skCyc.findRole(BoneRole::LeftFoot);
        const size_t lcalf  = skCyc.findRole(BoneRole::LeftCalf);
        const size_t rfoot  = skCyc.findRole(BoneRole::RightFoot);
        switch(mode) {
          case 0: skCyc.nodes[spine].parent = spine; break;
          case 1: skCyc.nodes[spine].parent = pelvis; skCyc.nodes[pelvis].parent = spine; break;
          case 2: skCyc.nodes[lfoot].parent = lcalf; skCyc.nodes[lcalf].parent = lfoot; break;
          case 3: skCyc.nodes[rfoot].parent = rfoot; break;
          default: break;
          }
        verifyZeroAllocReject([] { return Lean(); }, skCyc,
                              [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.leanRigCache(); },
                              "Lean cyclic/self-parent skeleton must reject with 0 allocs");
        }
    }

    // Aim rejections: missing waist/chest/slot/head, broken hierarchy, self-parent, 2-node cycles on required & optional
    {
      for(int mode = 0; mode < 13; ++mode) {
        Skeleton skBad = makeHumanoidSkeleton(45, "AIM_BAD.MDS");
        const size_t root   = skBad.findNode("BIP01");
        const size_t spine  = skBad.findNode("BIP01 SPINE");
        const size_t waist  = skBad.findNode("BIP01 SPINE1");
        const size_t chest  = skBad.findNode("BIP01 SPINE2");
        const size_t neck   = skBad.findNode("BIP01 NECK");
        const size_t head   = skBad.findNode("BIP01 HEAD");
        const size_t slot   = skBad.findNode("ZS_RIGHTHAND");
        const size_t lClav  = skBad.findNode("BIP01 L CLAVICLE");
        const size_t rUpper = skBad.findNode("BIP01 R UPPERARM");
        switch(mode) {
          case 0:  skBad.setNodeName(waist, "MISSING"); break;
          case 1:  skBad.setNodeName(chest, "MISSING"); break;
          case 2:  skBad.setNodeName(slot,  "MISSING"); break;
          case 3:  skBad.setNodeName(head,  "MISSING"); break;
          case 4:  skBad.nodes[chest].parent = root; break; // !isUnder(chest, waist)
          case 5:  skBad.nodes[slot].parent  = root; break; // !isUnder(slot, chest)
          case 6:  skBad.nodes[head].parent  = root; break; // !isUnder(head, chest)
          case 7:  skBad.nodes[waist].parent = waist; break; // self-parent
          case 8:  skBad.nodes[chest].parent = neck; skBad.nodes[neck].parent = chest; break; // 2-node cycle
          case 9:  skBad.nodes[slot].parent = slot; break;
          case 10: skBad.nodes[spine].parent = spine; break; // cycle on optional spine
          case 11: skBad.nodes[lClav].parent = neck; skBad.nodes[neck].parent = lClav; break; // cycle on optional arm
          case 12: skBad.nodes[rUpper].parent = rUpper; break; // self-parent on optional arm
          default: break;
          }
        verifyZeroAllocReject([] { return Aim(); }, skBad,
                              [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.aimRigCache(); },
                              "Aim broken/missing/cyclic skeleton must reject with 0 allocs");
        }
    }

    // QuiverHand rejections: missing pelvis/upper/fore/hand, broken hierarchy, self-parent, 2-node cycles
    {
      for(int mode = 0; mode < 11; ++mode) {
        Skeleton skBad = makeHumanoidSkeleton(45, "QHAND_BAD.MDS");
        const size_t root   = skBad.findNode("BIP01");
        const size_t pelvis = skBad.findNode("BIP01 PELVIS");
        const size_t upper  = skBad.findNode("BIP01 R UPPERARM");
        const size_t fore   = skBad.findNode("BIP01 R FOREARM");
        const size_t hand   = skBad.findNode("BIP01 R HAND");
        const size_t finger = skBad.findNode("BIP01 R FINGER0");
        switch(mode) {
          case 0:  skBad.setNodeName(pelvis, "MISSING"); break;
          case 1:  skBad.setNodeName(upper,  "MISSING"); break;
          case 2:  skBad.setNodeName(fore,   "MISSING"); break;
          case 3:  skBad.setNodeName(hand,   "MISSING"); break;
          case 4:  skBad.nodes[fore].parent = root; break; // !isUnder(fore, upper)
          case 5:  skBad.nodes[hand].parent = upper; break; // !isUnder(hand, fore)
          case 6:  skBad.nodes[pelvis].parent = pelvis; break;
          case 7:  skBad.nodes[upper].parent = fore; skBad.nodes[fore].parent = upper; break;
          case 8:  skBad.nodes[hand].parent = hand; break;
          case 9:  skBad.nodes[finger].parent = hand; skBad.nodes[hand].parent = finger; break; // cycle on optional finger
          case 10: skBad.nodes[finger].parent = finger; break; // self-parent on optional finger
          default: break;
          }
        verifyZeroAllocReject([] { return QuiverHand(); }, skBad,
                              [](const Skeleton& s) -> const Skeleton::RigCacheSlot& { return s.quiverHandRigCache(); },
                              "QuiverHand broken/missing/cyclic skeleton must reject with 0 allocs");
        }
    }
  }

  std::printf("SmallRigs footprint: Gaze %zu->%zu B | Flinch %zu->%zu B | Lean %zu->%zu B | "
              "Aim %zu->%zu B | QuiverHand %zu->%zu B | Pose=%zu B | XsomaPose=%zu B\n",
              sizeof(BaselineGaze), sizeof(Gaze),
              sizeof(BaselineFlinch), sizeof(Flinch),
              sizeof(BaselineLean), sizeof(Lean),
              sizeof(BaselineAim), sizeof(Aim),
              sizeof(BaselineQuiverHand), sizeof(QuiverHand),
              sizeof(Pose), sizeof(XsomaPose));
  std::printf("SmallRigs Rig cachedBytes [45/65]: Gaze=%zu/%zu B | Flinch=%zu/%zu B | Lean=%zu/%zu B | "
              "Aim=%zu/%zu B | QuiverHand=%zu/%zu B\n",
              skel45_a.gazeRigCache().cachedBytes(),       skel65.gazeRigCache().cachedBytes(),
              skel45_a.flinchRigCache().cachedBytes(),     skel65.flinchRigCache().cachedBytes(),
              skel45_a.leanRigCache().cachedBytes(),       skel65.leanRigCache().cachedBytes(),
              skel45_a.aimRigCache().cachedBytes(),        skel65.aimRigCache().cachedBytes(),
              skel45_a.quiverHandRigCache().cachedBytes(), skel65.quiverHandRigCache().cachedBytes());
  }

// ============================================================================
// 3. Functional & Numerical Regression Parity vs Baseline Oracles
// ============================================================================

void runGazeParity(const Skeleton& sk, const char* label) {
  Gaze         after;
  BaselineGaze before;
  after.setSkeleton(&sk);
  before.setSkeleton(&sk);
  require(after.isValid() && before.isValid(), label);

  const Tempest::Matrix4x4 obj = objectAt({150.f, 10.f, -80.f}, 0.4f);

  auto stepBoth = [&](const Gaze::Input& in, float headYawDeg, float chestPitchDeg, float pelvisYawDeg, bool syncFirst) {
    if(syncFirst) {
      const auto trSync = makeWorldPose(sk, obj, headYawDeg, chestPitchDeg, pelvisYawDeg);
      after.syncFromSkeleton(trSync.data(), trSync.size());
      before.syncFromSkeleton(trSync.data(), trSync.size());
      }
    const bool chA = after.update(in);
    const bool chB = before.update(in);
    require(chA == chB, label);
    require(after.isActive() == before.isActive() && after.isIdle() == before.isIdle() &&
            after.shiftCount() == before.shiftCount(), label);

    auto trA = makeWorldPose(sk, obj, headYawDeg, chestPitchDeg, pelvisYawDeg);
    auto trB = trA;
    after.apply(trA.data(), trA.size());
    before.apply(trB.data(), trB.size());
    for(const auto& m : trA)
      require(matrixFinite(m), label);
    require(vecMatricesExact(trA, trB), label);

    Gaze::Probe pa{}, pb{};
    after.probe(pa);
    before.probe(pb);
    require(probesExact(pa, pb), label);
    };

  Gaze::Input in{};
  in.active  = true;
  in.forward = {0.f, 0.f, 1.f};
  in.target  = {240.f, 175.f, 20.f};
  in.source  = Gaze::Source::Talk;
  in.dt      = 16;
  in.eyes    = true;
  in.eyesAt  = {0.f, 6.f, 8.f};
  in.talk    = {0.06f, -0.04f, 0.03f};
  in.steady  = true;
  for(int f = 0; f < 8; ++f)
    stepBoth(in, float(f) * 3.f, float(f) * 1.5f, 6.f, f == 0);

  // Partner switch (ShiftJump) + headOnly=true
  in.target   = {60.f, 165.f, 40.f};
  in.headOnly = true;
  in.source   = Gaze::Source::Focus;
  for(int f = 0; f < 5; ++f)
    stepBoth(in, 15.f, -8.f, -10.f, false);

  // clear() preserves Rig and faceAxis/faceSign while clearing look state
  after.clear();
  before.clear();
  require(after.isValid() && after.isIdle() && !after.isActive(), label);
  Gaze::Probe paClr{}, pbClr{};
  after.probe(paClr);
  before.probe(pbClr);
  require(probesExact(paClr, pbClr), label);

  // Re-engage after clear()
  in.active   = true;
  in.headOnly = false;
  in.steady   = false;
  in.talk     = {};
  in.target   = {200.f, 170.f, 120.f};
  for(int f = 0; f < 4; ++f)
    stepBoth(in, 4.f, 2.f, 0.f, true);
  }

void runFlinchParity(const Skeleton& sk, bool headOnlyFlag, const char* label) {
  Flinch         after;
  BaselineFlinch before;
  after.setSkeleton(&sk);
  before.setSkeleton(&sk);
  require(after.isValid() && before.isValid(), label);

  const Tempest::Matrix4x4 obj = objectAt({80.f, 0.f, -40.f}, -0.25f);
  const Tempest::Vec3      fwd = {0.f, 0.f, 1.f};

  Flinch::Hit h1{{1.f, 0.f, -0.5f}, 0.85f, 0.6f, 0.9f};
  after.hit(h1, fwd);
  before.hit(h1, fwd);

  for(const auto kind : {Flinch::Bump::Wall, Flinch::Bump::Waist, Flinch::Bump::Person,
                         Flinch::Bump::Pushed, Flinch::Bump::Braced, Flinch::Bump::ShoulderDip}) {
    Flinch::Bump b{kind, {0.7f, 0.f, 0.7f}, 0.8f};
    after.bump(b, fwd);
    before.bump(b, fwd);

    Flinch::Input in{fwd, headOnlyFlag, 16};
    for(int step = 0; step < 3; ++step) {
      const bool chA = after.update(in);
      const bool chB = before.update(in);
      require(chA == chB && after.isActive() == before.isActive(), label);
      auto trA = makeWorldPose(sk, obj, 0.f, 0.f, 0.f);
      auto trB = trA;
      after.apply(trA.data(), trA.size());
      before.apply(trB.data(), trB.size());
      for(const auto& m : trA)
        require(matrixFinite(m), label);
      require(vecMatricesExact(trA, trB), label);
      Flinch::Probe pa{}, pb{};
      after.probe(pa);
      before.probe(pb);
      require(probesExact(pa, pb), label);
      }
    }
  }

void runLeanParity(const Skeleton& sk, const char* label) {
  Lean         after;
  BaselineLean before;
  after.setSkeleton(&sk);
  before.setSkeleton(&sk);
  require(after.isValid() && before.isValid(), label);

  const Tempest::Matrix4x4 obj = objectAt({0.f, 0.f, 0.f}, 0.f);

  auto stepBoth = [&](const Lean::Input& in, const Tempest::Vec3& ground) {
    const bool chA = after.update(in);
    const bool chB = before.update(in);
    require(chA == chB && after.isActive() == before.isActive() &&
            after.hasOffset() == before.hasOffset() &&
            after.isSettledAt(in.position) == before.isSettledAt(in.position), label);
    auto trA = makeWorldPose(sk, obj);
    auto trB = trA;
    after.apply(trA.data(), trA.size(), ground);
    before.apply(trB.data(), trB.size(), ground);
    for(const auto& m : trA)
      require(matrixFinite(m), label);
    require(vecMatricesExact(trA, trB), label);
    Lean::Probe pa{}, pb{};
    after.probe(pa);
    before.probe(pb);
    require(probesExact(pa, pb), label);
    };

  // Acceleration, turning + uphill slope, then braking/settling (exercises LeanAccel + roll + pitch)
  Tempest::Vec3 pos{0.f, 0.f, 0.f};
  for(int f = 0; f < 18; ++f) {
    const float yaw = float(f) * 0.04f;
    const Tempest::Vec3 fwd{std::sin(yaw), 0.f, std::cos(yaw)};
    const float speed = std::min(340.f, float(f) * 30.f);
    pos += fwd * (speed * 0.016f);
    pos.y += (speed * 0.016f) * 0.25f;
    stepBoth({true, true, pos, fwd, 16}, pos);
    }
  for(int f = 0; f < 30; ++f) {
    const Tempest::Vec3 fwd{std::sin(0.68f), 0.f, std::cos(0.68f)};
    stepBoth({false, true, pos, fwd, 33}, pos);
    }
  }

void runAimParity(const Skeleton& sk, const DynamicWorld& world, size_t customSlot, const char* label) {
  Aim         after;
  BaselineAim before;
  after.setSkeleton(&sk);
  before.setSkeleton(&sk);
  require(after.isValid() && before.isValid(), label);

  const Tempest::Vec3      origin{200.f, 20.f, -120.f};
  const Tempest::Matrix4x4 obj = objectAt(origin, 0.2f);

  for(const bool manual : {false, true}) {
    for(const bool track : {true, false}) {
      after.setTrackMetrics(track);
      before.setTrackMetrics(track);

      auto stepBoth = [&](const Aim::Input& in, float chestPitchDeg, const Tempest::Vec3& seen) {
        const bool chA = after.update(in);
        const bool chB = before.update(in);
        require(chA == chB && after.isActive() == before.isActive() &&
                after.needsApply() == before.needsApply() &&
                after.needsFinish() == before.needsFinish() &&
                after.isSteady() == before.isSteady() &&
                floatBitsExact(after.trackError(), before.trackError()) &&
                floatBitsExact(after.appliedLean(), before.appliedLean()) &&
                vec3Exact(after.appliedDirection(), before.appliedDirection()) &&
                vec3Exact(after.pelvisOffset(), before.pelvisOffset()),
                label);

        auto trA = makeWorldPose(sk, obj, 0.f, chestPitchDeg, 0.f);
        auto trB = trA;
        after.apply(trA.data(), trA.size(), origin, in.forward);
        before.apply(trB.data(), trB.size(), origin, in.forward);
        for(const auto& m : trA)
          require(matrixFinite(m), label);
        require(vecMatricesExact(trA, trB), label);

        after.finish(trA.data(), trA.size(), origin, in.forward, seen);
        before.finish(trB.data(), trB.size(), origin, in.forward, seen);

        require(vec3Exact(after.headAt(origin, in.forward, in.dir, in.lean),
                          before.headAt(origin, in.forward, in.dir, in.lean)), label);
        require(vec3Exact(after.arrowAt(origin, in.forward, in.dir, in.lean),
                          before.arrowAt(origin, in.forward, in.dir, in.lean)), label);

        Aim::Probe pa{}, pb{};
        after.probe(pa);
        before.probe(pb);
        require(probesExact(pa, pb), label);

        const Aim::LeanEdge edge{true, 60.f, 180.f, origin.y};
        const auto la = after.leanNeeded(&world, origin, 0.2f, in.forward, in.dir, 65.f * kDeg, edge);
        const auto lb = before.leanNeeded(&world, origin, 0.2f, in.forward, in.dir, 65.f * kDeg, edge);
        require(leanResultsExact(la, lb), label);
        };

      Aim::Input in{};
      in.active       = true;
      in.arrow        = true;
      in.manual       = manual;
      in.forward      = {0.f, 0.f, 1.f};
      in.leanDirection = {0.2f, 0.f, 0.98f};
      in.dir          = {0.35f, -0.6f, 0.7f};
      in.referenceDir = {0.3f, -0.55f, 0.75f};
      in.lean         = 0.8f;
      in.side         = 0.15f;
      in.follow       = 1.f;
      in.sway         = {0.03f, -0.02f};
      in.tremor       = {0.015f, 0.02f};
      in.shake        = {0.4f, -0.3f};
      in.dt           = 16;

      for(int f = 0; f < 8; ++f)
        stepBoth(in, 0.f, {0.5f, 0.f, -2.f});

      // Reload with holdOrigin + custom slot
      in.reload     = true;
      in.holdOrigin = true;
      in.slot       = customSlot;
      in.dir        = {0.4f, -0.65f, 0.65f};
      for(int f = 0; f < 3; ++f)
        stepBoth(in, 5.f, {});

      // Exit aim
      Aim::Input off{};
      off.forward = in.forward;
      off.dt      = 100;
      for(int f = 0; f < 4; ++f)
        stepBoth(off, 0.f, {});
      }
    }
  }

void runQuiverHandParity(const Skeleton& sk, const char* label) {
  QuiverHand         after;
  BaselineQuiverHand before;
  after.setSkeleton(&sk);
  before.setSkeleton(&sk);
  require(after.isValid() && before.isValid(), label);

  const Tempest::Matrix4x4 obj = objectAt({50.f, 0.f, 30.f}, 0.5f);
  for(const float w : {0.f, 0.35f, 0.85f, 1.f, 0.f}) {
    QuiverHand::Input in{};
    in.weight = w;
    in.grip   = makeOffset(-16.f, -12.f, -14.f);
    const bool chA = after.update(in);
    const bool chB = before.update(in);
    require(chA == chB && floatBitsExact(after.weight(), before.weight()), label);

    auto trA = makeWorldPose(sk, obj);
    auto trB = trA;
    after.apply(trA.data(), trA.size());
    before.apply(trB.data(), trB.size());
    for(const auto& m : trA)
      require(matrixFinite(m), label);
    require(vecMatricesExact(trA, trB), label);
    require(floatBitsExact(after.miss(), before.miss()), label);
    }
  }

void testSubtreeAndFunctionalParity() {
  const DynamicWorld world(nullptr, makeFlatFloorMesh());

  const Skeleton sk45        = makeHumanoidSkeleton(45, "PARITY_45.MDS");
  const Skeleton sk65        = makeHumanoidSkeleton(65, "PARITY_65.MDS");
  const Skeleton skUnordered = makeUnorderedHumanoidSkeleton("PARITY_UNORDERED.MDS");
  const Skeleton skXSoma     = makeXSoma110Skeleton("PARITY_XSOMA_110.MDH");

  // 1. Ordered 45/65 & Unordered full humanoid parity across all 5 rigs
  for(const auto& [sk, tag] : std::array<std::pair<const Skeleton*, const char*>, 3>{{
        {&sk45, "45-bone"}, {&sk65, "65-bone"}, {&skUnordered, "unordered"}}}) {
    runGazeParity(*sk, tag);
    runFlinchParity(*sk, false, tag);
    runFlinchParity(*sk, true, tag);
    runLeanParity(*sk, tag);
    runAimParity(*sk, world, sk->findNode("ZS_LEFTHAND"), tag);
    runAimParity(*sk, world, sk->findNode("ZS_CHEST_SLOT"), tag);
    runQuiverHandParity(*sk, tag);
    }

  // 2. Partial / fallback topologies
  {
    // Gaze: without chest/waist and without thighs (!faceFixed animated faceAxis fallback)
    HumanoidOpts gazeNoTrunkNoThighs{};
    gazeNoTrunkNoThighs.withSpine  = false;
    gazeNoTrunkNoThighs.withSpine1 = false;
    gazeNoTrunkNoThighs.withChest  = false;
    gazeNoTrunkNoThighs.withLegs   = false;
    const Skeleton skGazeFallback = makeHumanoidSkeleton(24, "GAZE_FALLBACK.MDS", gazeNoTrunkNoThighs);
    runGazeParity(skGazeFallback, "Gaze head-only & !faceFixed fallback");

    // Verify per-instance mutable faceAxis/faceSign independence when sharing !faceFixed Rig
    Gaze gInstA, gInstB;
    gInstA.setSkeleton(&skGazeFallback);
    gInstB.setSkeleton(&skGazeFallback);
    require(SmallRigsContract::rigPtr(gInstA) == SmallRigsContract::rigPtr(gInstB),
            "!faceFixed Gaze instances must share Rig*");
    Gaze::Input gInA{};
    gInA.active = true; gInA.forward = {0.f, 0.f, 1.f}; gInA.target = {100.f, 170.f, 100.f}; gInA.dt = 50;
    Gaze::Input gInB = gInA;
    gInB.forward = {1.f, 0.f, 0.f};
    gInstA.update(gInA);
    gInstB.update(gInB);
    auto trA = makeWorldPose(skGazeFallback, Tempest::Matrix4x4::mkIdentity(), 0.f, 0.f, 0.f);
    auto trB = makeWorldPose(skGazeFallback, Tempest::Matrix4x4::mkIdentity(), 90.f, 0.f, 0.f);
    gInstA.apply(trA.data(), trA.size());
    gInstB.apply(trB.data(), trB.size());
    Gaze::Probe pA{}, pB{};
    gInstA.probe(pA);
    gInstB.probe(pB);
    require(pA.valid && pB.valid && std::abs(pA.facing.z) > 0.5f && std::abs(pB.facing.x) > 0.5f,
            "!faceFixed Gaze instances must maintain independent per-instance faceAxis/faceSign");

    // Flinch: head-only fallback (no spine/chest) + calling apply() before update() safely
    HumanoidOpts flinchHeadOnlyOpts{};
    flinchHeadOnlyOpts.withSpine  = false;
    flinchHeadOnlyOpts.withSpine1 = false;
    flinchHeadOnlyOpts.withChest  = false;
    const Skeleton skFlinchHeadOnly = makeHumanoidSkeleton(24, "FLINCH_HEADONLY.MDS", flinchHeadOnlyOpts);
    runFlinchParity(skFlinchHeadOnly, false, "Flinch head-only structural fallback");
    {
      Flinch fPreUpdate;
      fPreUpdate.setSkeleton(&skFlinchHeadOnly);
      require(fPreUpdate.isValid(), "head-only Flinch must be valid");
      fPreUpdate.hit({{1.f, 0.f, 0.f}, 0.9f, 0.f, 1.f}, {0.f, 0.f, 1.f});
      auto trPre = makeWorldPose(skFlinchHeadOnly, Tempest::Matrix4x4::mkIdentity());
      fPreUpdate.apply(trPre.data(), trPre.size()); // must not UB on empty chestTree/waistTree
      for(const auto& m : trPre)
        require(matrixFinite(m), "head-only Flinch apply before update must stay finite");
    }

    // Lean: Spine1 fallback (no BIP01 SPINE)
    HumanoidOpts leanSpine1Opts{};
    leanSpine1Opts.withSpine = false;
    const Skeleton skLeanSpine1 = makeHumanoidSkeleton(32, "LEAN_SPINE1.MDS", leanSpine1Opts);
    runLeanParity(skLeanSpine1, "Lean Spine1 fallback");

    // Aim: without clavicles, without arms, and spine=waist fallback
    HumanoidOpts aimNoClav{};
    aimNoClav.withClavicles = false;
    const Skeleton skAimNoClav = makeHumanoidSkeleton(36, "AIM_NOCLAV.MDS", aimNoClav);
    runAimParity(skAimNoClav, world, skAimNoClav.findNode("ZS_RIGHTHAND"), "Aim no-clavicle fallback");

    HumanoidOpts aimSpineWaist{};
    aimSpineWaist.withSpine = false;
    const Skeleton skAimSpineWaist = makeHumanoidSkeleton(36, "AIM_SPINEWAIST.MDS", aimSpineWaist);
    runAimParity(skAimSpineWaist, world, skAimSpineWaist.findNode("ZS_RIGHTHAND"), "Aim spine=waist fallback");

    // Aim with no arms tree (only chest + ZS_CHEST_SLOT renamed to ZS_RIGHTHAND)
    Skeleton skAimNoArms = makeHumanoidSkeleton(24, "AIM_NOARMS.MDS", [&] {
      HumanoidOpts o{};
      o.withArms = false;
      return o;
      }());
    const size_t chestSlotIdx = skAimNoArms.findNode("ZS_CHEST_SLOT");
    skAimNoArms.setNodeName(chestSlotIdx, "ZS_RIGHTHAND");
    runAimParity(skAimNoArms, world, size_t(-1), "Aim empty armsTree fallback");

    // QuiverHand without BIP01 R FINGER0
    HumanoidOpts qhNoFinger{};
    qhNoFinger.withFinger = false;
    const Skeleton skQhNoFinger = makeHumanoidSkeleton(36, "QHAND_NOFINGER.MDS", qhNoFinger);
    runQuiverHandParity(skQhNoFinger, "QuiverHand without finger fallback");
  }

  // 3. 110-bone X-SOMA BoneRole parity for Gaze, Flinch, Lean
  {
    runGazeParity(skXSoma, "110-bone X-SOMA Gaze parity");
    runFlinchParity(skXSoma, false, "110-bone X-SOMA Flinch parity");
    runLeanParity(skXSoma, "110-bone X-SOMA Lean parity");
    Aim aSoma;
    QuiverHand qSoma;
    aSoma.setSkeleton(&skXSoma);
    qSoma.setSkeleton(&skXSoma);
    require(!aSoma.isValid() && !qSoma.isValid(),
            "Aim and QuiverHand require Gothic BIP01/ZS_RIGHTHAND bones and must reject X-SOMA");
  }

  // 4. Pose::save / Pose::load uncompressed entry size invariance & round-trip parity
  {
    AnimationSolver solver;
    solver.setSkeleton(&sk45);
    const auto obj = objectAt({180.f, 15.f, -90.f}, 0.5f);

    Pose pIdle;
    pIdle.setSkeleton(&sk45);
    pIdle.setObjectMatrix(obj, true);
    pIdle.update(1000, true);
    std::vector<uint8_t> idleBytes;
    {
      Tempest::MemWriter w(idleBytes);
      Serialize out(w);
      out.setEntry("pose");
      pIdle.save(out);
    }

    Pose pActive;
    pActive.setSkeleton(&sk45);
    pActive.setObjectMatrix(obj, true);
    pActive.update(1000, true);

    Gaze::Input gIn{};
    gIn.active = true; gIn.forward = {0.f, 0.f, 1.f}; gIn.target = {260.f, 170.f, 40.f};
    gIn.source = Gaze::Source::Talk; gIn.dt = 100;
    require(pActive.updateGaze(gIn), "Pose::updateGaze must update active Pose");

    pActive.flinchHit({{1.f, 0.f, 0.f}, 0.8f, 0.5f, 1.f}, {0.f, 0.f, 1.f});
    require(pActive.updateFlinch({{0.f, 0.f, 1.f}, false, 16}), "Pose::updateFlinch must update active Pose");

    require(!pActive.updateLean({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80}),
            "Pose::updateLean step 1 must seed moving state cleanly");
    require(pActive.updateLean({true, true, {0.f, 4.f, 40.f}, {0.2f, 0.f, 0.98f}, 80}),
            "Pose::updateLean step 2 must update active Pose");
    require(pActive.leanIk().isActive() && pActive.leanIk().hasOffset(),
            "Pose::updateLean step 2 must leave leanIk active with offset");

    Aim::Input aIn{};
    aIn.active = true; aIn.arrow = false; aIn.manual = true;
    aIn.forward = {0.f, 0.f, 1.f}; aIn.dir = {0.3f, -0.4f, 0.85f};
    aIn.lean = 0.4f; aIn.dt = 100;
    require(pActive.updateAim(aIn), "Pose::updateAim must update active Pose");

    QuiverHand::Input qIn{};
    qIn.weight = 0.9f;
    qIn.grip   = makeOffset(-15.f, -12.f, -14.f);
    require(pActive.updateQuiverHand(qIn), "Pose::updateQuiverHand must update active Pose");
    pActive.update(1016, true);

    std::vector<uint8_t> activeBytes;
    {
      Tempest::MemWriter w(activeBytes);
      Serialize out(w);
      out.setEntry("pose");
      pActive.save(out);
    }
    {
      Tempest::MemReader idleR(idleBytes), activeR(activeBytes);
      Serialize          idleIn(idleR),    activeIn(activeR);
      const auto         idleSz   = idleIn.entrySize("pose");
      const auto         activeSz = activeIn.entrySize("pose");
      require(idleSz.has_value() && activeSz.has_value() && *idleSz == *activeSz,
              "migrated 5 small rigs must have zero impact on uncompressed Pose::save entry size");
    }

    Pose pLoaded;
    pLoaded.setSkeleton(&sk45);
    pLoaded.setObjectMatrix(obj, true);
    {
      Tempest::MemReader r(activeBytes);
      Serialize in(r);
      require(in.setEntry("pose"), "saved pose entry must exist");
      pLoaded.load(in, solver);
    }
    require(pLoaded.boneCount() == pActive.boneCount(), "loaded Pose must preserve boneCount");
    for(size_t i = 0; i < pActive.boneCount(); ++i)
      require(matricesExact(pLoaded.bone(i), pActive.bone(i)),
              "loaded Pose must restore saved bone transforms bit-for-bit");
    require(!pLoaded.hasGroundIkAllocated() && !pLoaded.hasReactionIkAllocated() && !pLoaded.hasArcheryIkAllocated() &&
            pLoaded.isGazeValid() && !pLoaded.gazeIk().isActive() &&
            pLoaded.isFlinchValid() && !pLoaded.flinchIk().isActive() &&
            pLoaded.isLeanValid() && !pLoaded.leanIk().isActive() &&
            pLoaded.isAimValid() && !pLoaded.aimIk().isActive() &&
            pLoaded.isQuiverHandValid() && pLoaded.quiverHandIk().weight() == 0.f,
            "loaded Pose must reset lazy IK states while preserving cached Rig validity");
    pLoaded.flinchHit({{1.f, 0.f, 0.f}, 0.8f, 0.5f, 1.f}, {0.f, 0.f, 1.f});
    require(pLoaded.updateGaze(gIn) && pLoaded.updateFlinch({{0.f, 0.f, 1.f}, false, 16}) &&
            !pLoaded.updateLean({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80}) &&
            pLoaded.updateAim(aIn) && pLoaded.updateQuiverHand(qIn) &&
            pLoaded.hasGroundIkAllocated() && pLoaded.hasReactionIkAllocated() && pLoaded.hasArcheryIkAllocated() &&
            SmallRigsContract::rigPtr(pLoaded.gazeIk()) == SmallRigsContract::rigPtr(pActive.gazeIk()) &&
            SmallRigsContract::rigPtr(pLoaded.flinchIk()) == SmallRigsContract::rigPtr(pActive.flinchIk()) &&
            SmallRigsContract::rigPtr(pLoaded.leanIk()) == SmallRigsContract::rigPtr(pActive.leanIk()) &&
            SmallRigsContract::rigPtr(pLoaded.aimIk()) == SmallRigsContract::rigPtr(pActive.aimIk()) &&
            SmallRigsContract::rigPtr(pLoaded.quiverHandIk()) == SmallRigsContract::rigPtr(pActive.quiverHandIk()),
            "reactivated loaded Pose must share Skeleton's cached Rigs across all 5 small rigs");
  }
  }

// ============================================================================
// 4. Lifecycle, Rebind Chains, Moved-From Safety, Skeleton Cache, Concurrency
// ============================================================================

void testLifecycleEdgeCasesAndConcurrency() {
  const Skeleton skel45 = makeHumanoidSkeleton(45, "LIFE_45.MDS");
  const Skeleton skel65 = makeHumanoidSkeleton(65, "LIFE_65.MDS");
  HumanoidOpts noHeadNoLegs{};
  noHeadNoLegs.withHead = false;
  noHeadNoLegs.withLegs = false;
  noHeadNoLegs.withArms = false;
  const Skeleton skelBad = makeHumanoidSkeleton(12, "LIFE_BAD.MDS", noHeadNoLegs);
  const auto     refPose = makeWorldPose(skel45, Tempest::Matrix4x4::mkIdentity());
  const auto     obj     = makeOffset(20.f, 0.f, -30.f);

  // 1. Rebind chains (valid1 -> valid2 -> same -> incompatible -> valid1 -> nullptr) + 0-alloc move + moved-from safety
  {
    Gaze g; Flinch f; Lean l; Aim a; QuiverHand q;
    g.setSkeleton(&skel45); f.setSkeleton(&skel45); l.setSkeleton(&skel45); a.setSkeleton(&skel45); q.setSkeleton(&skel45);
    const void* rg45 = SmallRigsContract::rigPtr(g);
    const void* rf45 = SmallRigsContract::rigPtr(f);
    const void* rl45 = SmallRigsContract::rigPtr(l);
    const void* ra45 = SmallRigsContract::rigPtr(a);
    const void* rq45 = SmallRigsContract::rigPtr(q);

    auto driveDirty = [&](const Skeleton& sk) {
      auto tr = makeWorldPose(sk, obj);
      g.syncFromSkeleton(tr.data(), tr.size());
      g.update({true, {120.f, 170.f, 80.f}, {0.f, 0.f, 1.f}, false, Gaze::Source::Talk, 200,
                {0.05f, 0.05f, 0.02f}, false, {}, true});
      g.apply(tr.data(), tr.size());

      f.hit({{1.f, 0.f, 0.f}, 0.9f, 0.5f, 1.f}, {0.f, 0.f, 1.f});
      f.bump({Flinch::Bump::Wall, {0.f, 0.f, 1.f}, 1.f}, {0.f, 0.f, 1.f});
      f.update({{0.f, 0.f, 1.f}, false, 16});

      l.update({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80});
      l.update({true, true, {0.f, 4.f, 40.f}, {0.2f, 0.f, 0.98f}, 80});

      Aim::Input aIn{};
      aIn.active = true; aIn.arrow = false; aIn.manual = true;
      aIn.forward = {0.f, 0.f, 1.f}; aIn.dir = {0.4f, -0.5f, 0.7f};
      aIn.lean = 0.6f; aIn.side = 0.2f; aIn.sway = {0.02f, 0.01f};
      aIn.tremor = {0.01f, 0.01f}; aIn.shake = {0.3f, 0.2f}; aIn.dt = 100;
      a.update(aIn);
      a.apply(tr.data(), tr.size(), {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
      a.finish(tr.data(), tr.size(), {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f});

      q.update({0.9f, makeOffset(-15.f, -12.f, -14.f)});
      q.apply(tr.data(), tr.size());

      require(g.isActive() && !g.isIdle() && f.isActive() && l.isActive() && l.hasOffset() &&
              a.isActive() && a.needsApply() && a.needsFinish() && q.weight() > 0.f && q.miss() >= 0.f,
              "dirty fixtures must be active before rebind/move checks");
      };

    driveDirty(skel45);

    // valid1 -> valid2
    g.setSkeleton(&skel65); f.setSkeleton(&skel65); l.setSkeleton(&skel65); a.setSkeleton(&skel65); q.setSkeleton(&skel65);
    require(g.isValid() && SmallRigsContract::rigPtr(g) != rg45 && g.isIdle() && !g.isActive(), "Gaze rebind to skel65 must reset");
    require(f.isValid() && SmallRigsContract::rigPtr(f) != rf45 && !f.isActive(), "Flinch rebind to skel65 must reset");
    require(l.isValid() && SmallRigsContract::rigPtr(l) != rl45 && !l.isActive() && !l.hasOffset(), "Lean rebind to skel65 must reset");
    require(a.isValid() && SmallRigsContract::rigPtr(a) != ra45 && !a.isActive() && a.appliedLean() == 0.f, "Aim rebind to skel65 must reset");
    require(q.isValid() && SmallRigsContract::rigPtr(q) != rq45 && q.weight() == 0.f && q.miss() == -1.f, "QuiverHand rebind to skel65 must reset");

    // dirty -> same-skeleton rebind (0 allocs)
    const void* rg65 = SmallRigsContract::rigPtr(g);
    const void* rf65 = SmallRigsContract::rigPtr(f);
    const void* rl65 = SmallRigsContract::rigPtr(l);
    const void* ra65 = SmallRigsContract::rigPtr(a);
    const void* rq65 = SmallRigsContract::rigPtr(q);
    driveDirty(skel65);
    uint64_t sameAllocs = 0, sameBytes = 0;
    {
      ScopedAllocCounter c(sameAllocs, sameBytes);
      g.setSkeleton(&skel65); f.setSkeleton(&skel65); l.setSkeleton(&skel65); a.setSkeleton(&skel65); q.setSkeleton(&skel65);
    }
    if(kCanCountAllocs)
      require(sameAllocs == 0 && sameBytes == 0, "same-skeleton rebinds must perform 0 heap allocations");
    require(SmallRigsContract::rigPtr(g) == rg65 && g.isIdle() &&
            SmallRigsContract::rigPtr(f) == rf65 && !f.isActive() &&
            SmallRigsContract::rigPtr(l) == rl65 && !l.isActive() &&
            SmallRigsContract::rigPtr(a) == ra65 && !a.isActive() &&
            SmallRigsContract::rigPtr(q) == rq65 && q.weight() == 0.f,
            "same-skeleton rebinds must share Rig* and reset dirty state");

    // incompatible -> 0 allocs
    driveDirty(skel65);
    uint64_t badAllocs = 0, badBytes = 0;
    {
      ScopedAllocCounter c(badAllocs, badBytes);
      g.setSkeleton(&skelBad); f.setSkeleton(&skelBad); l.setSkeleton(&skelBad); a.setSkeleton(&skelBad); q.setSkeleton(&skelBad);
    }
    if(kCanCountAllocs)
      require(badAllocs == 0 && badBytes == 0, "rebind to incompatible skeleton must perform 0 heap allocations");
    checkGazeUnboundSafe(g, refPose, "Gaze incompatible rebind");
    checkFlinchUnboundSafe(f, refPose, "Flinch incompatible rebind");
    checkLeanUnboundSafe(l, refPose, "Lean incompatible rebind");
    checkAimUnboundSafe(a, refPose, "Aim incompatible rebind");
    checkQuiverHandUnboundSafe(q, refPose, "QuiverHand incompatible rebind");

    // valid1 -> dirty -> 0-alloc move ctor & move assignment + moved-from safety
    g.setSkeleton(&skel45); f.setSkeleton(&skel45); l.setSkeleton(&skel45); a.setSkeleton(&skel45); q.setSkeleton(&skel45);
    driveDirty(skel45);

    Gaze gDst; Flinch fDst; Lean lDst; Aim aDst; QuiverHand qDst;
    uint64_t moveAllocs = 0, moveBytes = 0;
    {
      ScopedAllocCounter c(moveAllocs, moveBytes);
      Gaze       gTmp(std::move(g)); gDst = std::move(gTmp);
      Flinch     fTmp(std::move(f)); fDst = std::move(fTmp);
      Lean       lTmp(std::move(l)); lDst = std::move(lTmp);
      Aim        aTmp(std::move(a)); aDst = std::move(aTmp);
      QuiverHand qTmp(std::move(q)); qDst = std::move(qTmp);
    }
    if(kCanCountAllocs)
      require(moveAllocs == 0 && moveBytes == 0, "move ctor & assignment across all 5 rigs must perform 0 heap allocations");
    require(gDst.isValid() && SmallRigsContract::rigPtr(gDst) == rg45 && gDst.isActive() &&
            fDst.isValid() && SmallRigsContract::rigPtr(fDst) == rf45 && fDst.isActive() &&
            lDst.isValid() && SmallRigsContract::rigPtr(lDst) == rl45 && lDst.isActive() &&
            aDst.isValid() && SmallRigsContract::rigPtr(aDst) == ra45 && aDst.isActive() &&
            qDst.isValid() && SmallRigsContract::rigPtr(qDst) == rq45 && qDst.weight() > 0.f,
            "move destinations must retain Rig* and active state");
    checkGazeUnboundSafe(g, refPose, "moved-from Gaze safety");
    checkFlinchUnboundSafe(f, refPose, "moved-from Flinch safety");
    checkLeanUnboundSafe(l, refPose, "moved-from Lean safety");
    checkAimUnboundSafe(a, refPose, "moved-from Aim safety");
    checkQuiverHandUnboundSafe(q, refPose, "moved-from QuiverHand safety");

    // Rebind moved-from instances back to valid1 -> dirty -> nullptr
    g.setSkeleton(&skel45); f.setSkeleton(&skel45); l.setSkeleton(&skel45); a.setSkeleton(&skel45); q.setSkeleton(&skel45);
    require(SmallRigsContract::rigPtr(g) == rg45 && SmallRigsContract::rigPtr(f) == rf45 &&
            SmallRigsContract::rigPtr(l) == rl45 && SmallRigsContract::rigPtr(a) == ra45 &&
            SmallRigsContract::rigPtr(q) == rq45,
            "re-attaching moved-from instances to cached skeleton must reuse Rig*");
    uint64_t nullAllocs = 0, nullBytes = 0;
    {
      ScopedAllocCounter c(nullAllocs, nullBytes);
      g.setSkeleton(nullptr); f.setSkeleton(nullptr); l.setSkeleton(nullptr); a.setSkeleton(nullptr); q.setSkeleton(nullptr);
    }
    if(kCanCountAllocs)
      require(nullAllocs == 0 && nullBytes == 0, "rebind to nullptr must perform 0 heap allocations");
    checkGazeUnboundSafe(g, refPose, "nullptr rebind Gaze");
    checkFlinchUnboundSafe(f, refPose, "nullptr rebind Flinch");
    checkLeanUnboundSafe(l, refPose, "nullptr rebind Lean");
    checkAimUnboundSafe(a, refPose, "nullptr rebind Aim");
    checkQuiverHandUnboundSafe(q, refPose, "nullptr rebind QuiverHand");
  }

  // 2. Rig survives temporary Skeleton destruction
  {
    Gaze gSurv; Flinch fSurv; Lean lSurv; Aim aSurv; QuiverHand qSurv;
    std::vector<Tempest::Matrix4x4> tmpWorld;
    {
      const Skeleton tmpSkel = makeHumanoidSkeleton(45, "TEMP_SURVIVOR.MDS");
      gSurv.setSkeleton(&tmpSkel);
      fSurv.setSkeleton(&tmpSkel);
      lSurv.setSkeleton(&tmpSkel);
      aSurv.setSkeleton(&tmpSkel);
      qSurv.setSkeleton(&tmpSkel);
      tmpWorld = makeWorldPose(tmpSkel, obj);
    }
    require(gSurv.isValid() && fSurv.isValid() && lSurv.isValid() && aSurv.isValid() && qSurv.isValid(),
            "all 5 Rigs must survive temporary Skeleton destruction");

    auto tr = tmpWorld;
    gSurv.syncFromSkeleton(tr.data(), tr.size());
    gSurv.update({true, {120.f, 170.f, 80.f}, {0.f, 0.f, 1.f}, false, Gaze::Source::Talk, 200, {}, false, {}, false});
    gSurv.apply(tr.data(), tr.size());
    fSurv.hit({{1.f, 0.f, 0.f}, 0.8f, 0.3f, 1.f}, {0.f, 0.f, 1.f});
    fSurv.update({{0.f, 0.f, 1.f}, false, 16});
    fSurv.apply(tr.data(), tr.size());
    lSurv.update({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80});
    lSurv.update({true, true, {0.f, 4.f, 40.f}, {0.2f, 0.f, 0.98f}, 80});
    lSurv.apply(tr.data(), tr.size(), {0.f, 0.f, 0.f});
    Aim::Input aIn{};
    aIn.active = true; aIn.manual = true; aIn.forward = {0.f, 0.f, 1.f}; aIn.dir = {0.3f, -0.4f, 0.85f};
    aIn.lean = 0.5f; aIn.dt = 100;
    aSurv.update(aIn);
    aSurv.apply(tr.data(), tr.size(), {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
    aSurv.finish(tr.data(), tr.size(), {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
    qSurv.update({0.9f, makeOffset(-15.f, -12.f, -14.f)});
    qSurv.apply(tr.data(), tr.size());
    for(const auto& m : tr)
      require(matrixFinite(m), "survivor applies after Skeleton destruction must produce finite matrices");
  }

  // 3. Skeleton copy ctor / move ctor / copy assignment cache lifecycle
  {
    Skeleton skCopy = skel45;
    require(skCopy.gazeRigCache().cachedBytes() == 0 && skCopy.flinchRigCache().cachedBytes() == 0 &&
            skCopy.leanRigCache().cachedBytes() == 0 && skCopy.aimRigCache().cachedBytes() == 0 &&
            skCopy.quiverHandRigCache().cachedBytes() == 0,
            "copied Skeleton must start with all 5 rig caches uninitialized");

    Gaze gC; Flinch fC; Lean lC; Aim aC; QuiverHand qC;
    gC.setSkeleton(&skCopy); fC.setSkeleton(&skCopy); lC.setSkeleton(&skCopy); aC.setSkeleton(&skCopy); qC.setSkeleton(&skCopy);
    const void* pg = SmallRigsContract::rigPtr(gC);
    const void* pf = SmallRigsContract::rigPtr(fC);
    const void* pl = SmallRigsContract::rigPtr(lC);
    const void* pa = SmallRigsContract::rigPtr(aC);
    const void* pq = SmallRigsContract::rigPtr(qC);

    Gaze gO; gO.setSkeleton(&skel45);
    require(pg != SmallRigsContract::rigPtr(gO), "copied Skeleton must build independent Rig");

    Skeleton skMoved = std::move(skCopy);
    require(skCopy.gazeRigCache().cachedBytes() == 0 && skCopy.flinchRigCache().cachedBytes() == 0 &&
            skCopy.leanRigCache().cachedBytes() == 0 && skCopy.aimRigCache().cachedBytes() == 0 &&
            skCopy.quiverHandRigCache().cachedBytes() == 0,
            "moved-from Skeleton must reset all 5 rig caches");

    Gaze gM; Flinch fM; Lean lM; Aim aM; QuiverHand qM;
    gM.setSkeleton(&skMoved); fM.setSkeleton(&skMoved); lM.setSkeleton(&skMoved); aM.setSkeleton(&skMoved); qM.setSkeleton(&skMoved);
    require(SmallRigsContract::rigPtr(gM) == pg && SmallRigsContract::rigPtr(fM) == pf &&
            SmallRigsContract::rigPtr(lM) == pl && SmallRigsContract::rigPtr(aM) == pa &&
            SmallRigsContract::rigPtr(qM) == pq,
            "moved Skeleton must retain all 5 cached Rigs");

    Skeleton skAssigned = skel65;
    Gaze gA; Flinch fA; Lean lA; Aim aA; QuiverHand qA;
    gA.setSkeleton(&skAssigned); fA.setSkeleton(&skAssigned); lA.setSkeleton(&skAssigned); aA.setSkeleton(&skAssigned); qA.setSkeleton(&skAssigned);
    const Gaze keptG = gA; const Flinch keptF = fA; const Lean keptL = lA; const Aim keptA = aA; const QuiverHand keptQ = qA;

    skAssigned = skel45;
    require(skAssigned.gazeRigCache().cachedBytes() == 0 && skAssigned.flinchRigCache().cachedBytes() == 0 &&
            skAssigned.leanRigCache().cachedBytes() == 0 && skAssigned.aimRigCache().cachedBytes() == 0 &&
            skAssigned.quiverHandRigCache().cachedBytes() == 0,
            "Skeleton copy assignment must invalidate all 5 destination rig caches");

    gA.setSkeleton(&skAssigned); fA.setSkeleton(&skAssigned); lA.setSkeleton(&skAssigned); aA.setSkeleton(&skAssigned); qA.setSkeleton(&skAssigned);
    require(SmallRigsContract::rigPtr(gA) != SmallRigsContract::rigPtr(keptG) &&
            SmallRigsContract::rigPtr(fA) != SmallRigsContract::rigPtr(keptF) &&
            SmallRigsContract::rigPtr(lA) != SmallRigsContract::rigPtr(keptL) &&
            SmallRigsContract::rigPtr(aA) != SmallRigsContract::rigPtr(keptA) &&
            SmallRigsContract::rigPtr(qA) != SmallRigsContract::rigPtr(keptQ) &&
            keptG.isValid() && keptF.isValid() && keptL.isValid() && keptA.isValid() && keptQ.isValid(),
            "re-binding after Skeleton overwrite must build new Rigs while keeping old Rigs alive");
  }

  // 4. 8-thread concurrent first bind on fresh ordered & unordered Skeletons
  {
    auto runConcurrent = [](const Skeleton& freshSkel, const char* label) {
      constexpr size_t NumThreads = 8;
      std::atomic<bool>        go{false};
      std::vector<Gaze>        gs(NumThreads);
      std::vector<Flinch>      fs(NumThreads);
      std::vector<Lean>        ls(NumThreads);
      std::vector<Aim>         as(NumThreads);
      std::vector<QuiverHand>  qs(NumThreads);
      std::vector<std::thread> threads;
      threads.reserve(NumThreads);
      for(size_t t = 0; t < NumThreads; ++t) {
        threads.emplace_back([&, t]() {
          while(!go.load(std::memory_order_acquire)) {}
          gs[t].setSkeleton(&freshSkel);
          fs[t].setSkeleton(&freshSkel);
          ls[t].setSkeleton(&freshSkel);
          as[t].setSkeleton(&freshSkel);
          qs[t].setSkeleton(&freshSkel);
          });
        }
      go.store(true, std::memory_order_release);
      for(auto& th : threads)
        th.join();

      const void* eg = SmallRigsContract::rigPtr(gs[0]);
      const void* ef = SmallRigsContract::rigPtr(fs[0]);
      const void* el = SmallRigsContract::rigPtr(ls[0]);
      const void* ea = SmallRigsContract::rigPtr(as[0]);
      const void* eq = SmallRigsContract::rigPtr(qs[0]);
      require(eg != nullptr && ef != nullptr && el != nullptr && ea != nullptr && eq != nullptr, label);
      for(size_t t = 0; t < NumThreads; ++t) {
        require(gs[t].isValid() && SmallRigsContract::rigPtr(gs[t]) == eg &&
                fs[t].isValid() && SmallRigsContract::rigPtr(fs[t]) == ef &&
                ls[t].isValid() && SmallRigsContract::rigPtr(ls[t]) == el &&
                as[t].isValid() && SmallRigsContract::rigPtr(as[t]) == ea &&
                qs[t].isValid() && SmallRigsContract::rigPtr(qs[t]) == eq,
                label);
        }
      };

    const Skeleton fresh45        = makeHumanoidSkeleton(45, "CONC_45.MDS");
    const Skeleton freshUnordered = makeUnorderedHumanoidSkeleton("CONC_UNORDERED.MDS");
    runConcurrent(fresh45,        "8-thread concurrent first bind on 45-bone humanoid must converge");
    runConcurrent(freshUnordered, "8-thread concurrent first bind on unordered humanoid must converge");
  }
  }

// ============================================================================
// 5. Paired Before/After Benchmark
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

template <class BaselineT, class AfterT>
void benchSingleRig(const char* rigName, const char* skelLabel, size_t boneCount) {
  using Clock = std::chrono::steady_clock;
  constexpr size_t Rounds = 25;
  constexpr size_t Batch  = 200;

  const Skeleton warmSkel = makeHumanoidSkeleton(boneCount, "BENCH_WARM.MDS");
  AfterT primer;
  primer.setSkeleton(&warmSkel);
  require(primer.isValid(), "benchmark primer bind must succeed");

  BaselineT baseBound;
  baseBound.setSkeleton(&warmSkel);
  AfterT afterBound;
  afterBound.setSkeleton(&warmSkel);

  uint64_t coldBaseA = 0, coldBaseB = 0, coldAfterA = 0, coldAfterB = 0;
  uint64_t warmBaseA = 0, warmBaseB = 0, warmAfterA = 0, warmAfterB = 0;
  uint64_t copyBaseA = 0, copyBaseB = 0, copyAfterA = 0, copyAfterB = 0;
  {
    const Skeleton skA = makeHumanoidSkeleton(boneCount, "BENCH_ALLOC_A.MDS");
    const Skeleton skB = makeHumanoidSkeleton(boneCount, "BENCH_ALLOC_B.MDS");
    BaselineT b1, b2; AfterT a1, a2;
    { ScopedAllocCounter c(coldBaseA, coldBaseB);   b1.setSkeleton(&skA); }
    { ScopedAllocCounter c(coldAfterA, coldAfterB); a1.setSkeleton(&skB); }
    { ScopedAllocCounter c(warmBaseA, warmBaseB);   b2.setSkeleton(&warmSkel); }
    { ScopedAllocCounter c(warmAfterA, warmAfterB); a2.setSkeleton(&warmSkel); }
    BaselineT bCopy; AfterT aCopy;
    { ScopedAllocCounter c(copyBaseA, copyBaseB);   bCopy = baseBound; }
    { ScopedAllocCounter c(copyAfterA, copyAfterB); aCopy = afterBound; }
    doNotOptimize(bCopy);
    doNotOptimize(aCopy);
  }

  std::vector<double> coldBefore(Rounds), coldAfter(Rounds);
  std::vector<double> warmBefore(Rounds), warmAfter(Rounds);
  std::vector<double> copyBefore(Rounds), copyAfter(Rounds);

  auto measureColdBefore = [&]() -> double {
    const Skeleton sk = makeHumanoidSkeleton(boneCount, "BENCH_COLD_B.MDS");
    BaselineT b;
    const auto t0 = Clock::now();
    b.setSkeleton(&sk);
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    require(b.isValid(), "cold baseline bind must succeed");
    doNotOptimize(b);
    return std::chrono::duration<double, std::nano>(t1 - t0).count();
    };

  auto measureColdAfter = [&]() -> double {
    const Skeleton sk = makeHumanoidSkeleton(boneCount, "BENCH_COLD_A.MDS");
    AfterT a;
    const auto t0 = Clock::now();
    a.setSkeleton(&sk);
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    require(a.isValid(), "cold after bind must succeed");
    doNotOptimize(a);
    return std::chrono::duration<double, std::nano>(t1 - t0).count();
    };

  auto measureWarmBefore = [&]() -> double {
    BaselineT b;
    const auto t0 = Clock::now();
    for(size_t i = 0; i < Batch; ++i) {
      b.setSkeleton(&warmSkel);
      doNotOptimize(b);
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
    };

  auto measureWarmAfter = [&]() -> double {
    AfterT a;
    const auto t0 = Clock::now();
    for(size_t i = 0; i < Batch; ++i) {
      a.setSkeleton(&warmSkel);
      doNotOptimize(a);
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
    };

  auto measureCopyBefore = [&]() -> double {
    BaselineT dst;
    const auto t0 = Clock::now();
    for(size_t i = 0; i < Batch; ++i) {
      dst = baseBound;
      doNotOptimize(dst);
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
    };

  auto measureCopyAfter = [&]() -> double {
    AfterT dst;
    const auto t0 = Clock::now();
    for(size_t i = 0; i < Batch; ++i) {
      dst = afterBound;
      doNotOptimize(dst);
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
    };

  doNotOptimize(measureColdBefore());
  doNotOptimize(measureColdAfter());
  doNotOptimize(measureWarmBefore());
  doNotOptimize(measureWarmAfter());
  doNotOptimize(measureCopyBefore());
  doNotOptimize(measureCopyAfter());

  for(size_t r = 0; r < Rounds; ++r) {
    if((r % 2) == 0) {
      coldAfter[r]  = measureColdAfter();
      coldBefore[r] = measureColdBefore();
      warmAfter[r]  = measureWarmAfter();
      warmBefore[r] = measureWarmBefore();
      copyAfter[r]  = measureCopyAfter();
      copyBefore[r] = measureCopyBefore();
      } else {
      coldBefore[r] = measureColdBefore();
      coldAfter[r]  = measureColdAfter();
      warmBefore[r] = measureWarmBefore();
      warmAfter[r]  = measureWarmAfter();
      copyBefore[r] = measureCopyBefore();
      copyAfter[r]  = measureCopyAfter();
      }
    }

  const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                            uint64_t bAllocs, uint64_t bBytes, uint64_t aAllocs, uint64_t aBytes) {
    const Stats sb = computeStats(b);
    const Stats sa = computeStats(a);
    std::printf("  %-18s before p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B) | "
                "after p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B)\n",
                op, sb.p50Ns, sb.p95Ns,
                static_cast<unsigned long long>(bAllocs), static_cast<unsigned long long>(bBytes),
                sa.p50Ns, sa.p95Ns,
                static_cast<unsigned long long>(aAllocs), static_cast<unsigned long long>(aBytes));
    };

  std::printf("[bench %s %s] (%zu rounds, batch=%zu):\n", rigName, skelLabel, Rounds, Batch);
  printRow("cold_first_bind",  coldBefore, coldAfter, coldBaseA, coldBaseB, coldAfterA, coldAfterB);
  printRow("warm_cached_bind", warmBefore, warmAfter, warmBaseA, warmBaseB, warmAfterA, warmAfterB);
  printRow("bound_value_copy", copyBefore, copyAfter, copyBaseA, copyBaseB, copyAfterA, copyAfterB);
  }

void benchPoseWarmRebindAndCopy(size_t boneCount, const char* skelLabel) {
  using Clock = std::chrono::steady_clock;
  constexpr size_t Rounds = 25;
  constexpr size_t Batch  = 200;

  const Skeleton skelA = makeHumanoidSkeleton(boneCount, "POSE_BENCH_A.MDS");
  const Skeleton skelB = makeHumanoidSkeleton(boneCount, "POSE_BENCH_B.MDS");
  Pose primerA, primerB;
  primerA.setSkeleton(&skelA);
  primerB.setSkeleton(&skelB);

  Pose pWork, pSrc, pDst;
  pWork.setSkeleton(&skelA);
  pSrc.setSkeleton(&skelA);
  pDst.setSkeleton(&skelB);

  uint64_t rebindAllocs = 0, rebindBytes = 0;
  uint64_t copyAllocs   = 0, copyBytes   = 0;
  {
    ScopedAllocCounter c(rebindAllocs, rebindBytes);
    pWork.setSkeleton(&skelB);
  }
  {
    ScopedAllocCounter c(copyAllocs, copyBytes);
    pDst = pSrc;
  }
  if(kCanCountAllocs) {
    require(rebindAllocs == 0 && rebindBytes == 0,
            "benchmark Pose warm rebind (skelA -> skelB) must perform 0 heap allocations");
    require(copyAllocs == 0 && copyBytes == 0,
            "benchmark bound-idle Pose copy assignment must perform 0 heap allocations");
    }

  std::vector<double> rebindSamples(Rounds), copySamples(Rounds);

  auto measureRebind = [&]() -> double {
    const auto t0 = Clock::now();
    for(size_t i = 0; i < Batch; ++i) {
      pWork.setSkeleton((i % 2) == 0 ? &skelA : &skelB);
      doNotOptimize(pWork);
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
    };

  auto measureCopy = [&]() -> double {
    const auto t0 = Clock::now();
    for(size_t i = 0; i < Batch; ++i) {
      pDst = pSrc;
      doNotOptimize(pDst);
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
    };

  doNotOptimize(measureRebind());
  doNotOptimize(measureCopy());

  for(size_t r = 0; r < Rounds; ++r) {
    rebindSamples[r] = measureRebind();
    copySamples[r]   = measureCopy();
    }

  const Stats sr = computeStats(rebindSamples);
  const Stats sc = computeStats(copySamples);
  std::printf("[bench Pose %s] (%zu rounds, batch=%zu):\n", skelLabel, Rounds, Batch);
  std::printf("  %-18s after p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B)\n",
              "warm_rebind_AB", sr.p50Ns, sr.p95Ns,
              static_cast<unsigned long long>(rebindAllocs), static_cast<unsigned long long>(rebindBytes));
  std::printf("  %-18s after p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B)\n",
              "bound_copy_assign", sc.p50Ns, sc.p95Ns,
              static_cast<unsigned long long>(copyAllocs), static_cast<unsigned long long>(copyBytes));
  }

void testPairedBindAndCopyLatencyBenchmark() {
  for(const auto& [bones, label] : std::array<std::pair<size_t, const char*>, 2>{
        {{45, "humanoid_45"}, {65, "humanoid_65"}}}) {
    benchSingleRig<BaselineGaze, Gaze>("Gaze", label, bones);
    benchSingleRig<BaselineFlinch, Flinch>("Flinch", label, bones);
    benchSingleRig<BaselineLean, Lean>("Lean", label, bones);
    benchSingleRig<BaselineAim, Aim>("Aim", label, bones);
    benchSingleRig<BaselineQuiverHand, QuiverHand>("QuiverHand", label, bones);
    benchPoseWarmRebindAndCopy(bones, label);
    }
  }

} // namespace

int main() {
  const EnableAllRigsGuard enableGuard;
  testFootprintAndAllocationSharing();
  testSubtreeAndFunctionalParity();
  testLifecycleEdgeCasesAndConcurrency();
  testPairedBindAndCopyLatencyBenchmark();
  std::printf("Small rigs contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
