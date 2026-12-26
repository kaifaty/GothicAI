#include "asset/modeltypes.h"
#include "graphics/mesh/aimwalk.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"

#include <Tempest/Log>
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
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<FootIk> && std::is_copy_assignable_v<FootIk>,
              "FootIk must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<FootIk> && std::is_nothrow_move_assignable_v<FootIk>,
              "FootIk must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must support nothrow move semantics");

struct FootIkDebugLazyContract final {
  static int setLogLevel(int level) {
    return FootIk::setLogLevelForContract(level);
    }
  static const void* debugPtr(const FootIk& f) noexcept {
    return f.debug.get();
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN 1
#endif
#if !defined(GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN)
#  define GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN == 0);

#if !GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN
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

#if !GOTHIC_FOOTIK_DEBUG_LAZY_HAS_ASAN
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

// ============================================================================
// Faithful pre-PR BaselineInlineFootIk snapshot (origin/main footik.h + footik.cpp)
// ============================================================================

class BaselineInlineFootIk final {
  public:
    static inline int s_logLevel = 0;

    static int setLogLevel(int level) noexcept {
      const int prev = s_logLevel;
      s_logLevel = level;
      return prev;
      }

    void setSkeleton(const Skeleton* sk) {
      rig.reset();
      skeleton     = sk;
      for(auto& c : legs)
        c = LegState();
      forward      = {};
      pelvis       = 0;
      crouch       = 0;
      chest        = 0;
      roll         = 0;
      pairWidth[0] = 0;
      pairWidth[1] = 0;
      lastFloor    = 0;
      lastDFloor   = 0;
      dbgTarget    = 0;
      dbgBad       = 0;
      dbgLimit     = 0;
      weight       = 0;
      logTimer     = 0;
      logTime      = 0;
      if(sk == nullptr)
        return;
      rig = buildRig(sk);
      }

    bool isValid() const { return rig != nullptr; }
    bool isQuadruped() const { return rig != nullptr && rig->quadruped; }
    void setCaptureAnkles(bool v) { captureAnkles = v; }
    float legScale() const { return rig != nullptr ? rig->scale : 1.f; }

    bool update(const FootIk::Input& in) {
      if(!rig)
        return false;

      const Rig&   r         = *rig;
      const size_t numLegs   = r.numLegs;
      const bool   quadruped = r.quadruped;
      const float  scale     = r.scale;
      const float  dt        = float(in.dt) / 1000.f;
      const size_t pairs     = numLegs / 2;
      bool         on        = in.enable;

      float plant[FootIk::MaxLegs] = {};
      for(size_t i = 0; i < numLegs; ++i) {
        if(in.ground[i].contactHint >= 0.f) {
          plant[i] = std::clamp(in.ground[i].contactHint, 0.f, 1.f);
          continue;
          }
        const float low = std::min(legs[i].animAnkle.y, legs[i ^ 1].animAnkle.y);
        plant[i] = std::clamp(1.f - (legs[i].animAnkle.y - low) / (kPlantLift * scale), 0.f, 1.f);
        }

      bool  has[FootIk::MaxLegs] = {};
      float gy[FootIk::MaxLegs]  = {};
      Tempest::Vec3 n[FootIk::MaxLegs] = {};
      for(size_t i = 0; i < numLegs; ++i) {
        gy[i] = in.floorY;
        n[i]  = IkMath::Up;
        if(!on || !in.ground[i].hasCol)
          continue;
        has[i] = true;
        gy[i]  = in.ground[i].y;
        n[i]   = footNormal(in.ground[i].n);
        }
      for(size_t p = 0; p < pairs; ++p) {
        const size_t l = 2 * p, rIdx = l + 1;
        float step = kMaxStep;
        if(quadruped) {
          const Tempest::Vec3 d = legs[l].animAnkle - legs[rIdx].animAnkle;
          step += std::sqrt(d.x * d.x + d.z * d.z) * kQuadSlope;
          }
        if(has[l] && has[rIdx] && std::abs(gy[l] - gy[rIdx]) > step) {
          const size_t low = gy[l] < gy[rIdx] ? l : rIdx;
          has[low] = false;
          gy[low]  = in.floorY;
          n[low]   = IkMath::Up;
          }
        }
      bool any = false;
      for(size_t i = 0; i < numLegs; ++i)
        any |= has[i];
      if(!any)
        on = false;
      for(size_t i = 0; i < numLegs; ++i) {
        if(has[i] && in.ground[i].toeCol && in.ground[i].toeY > gy[i] && in.ground[i].toeY - gy[i] < kMaxStep)
          gy[i] += (in.ground[i].toeY - gy[i]) * (1.f - plant[i]);
        }

      auto legHeight = [&](size_t i) {
        const size_t o = i ^ 1;
        float h = offset(legs[i], in.floorY);
        const Tempest::Vec3 g = in.ground[o].n;
        if(plant[o] > plant[i] && has[o] && g.y > 0.5f) {
          const Tempest::Vec3 f   = quadruped ? forward : legs[o].heading;
          const Tempest::Vec3 a   = legs[i].animAnkle;
          const Tempest::Vec3 hip = legs[i].animHip;
          const float along = (hip.x - a.x) * f.x + (hip.z - a.z) * f.z;
          const float lift  = std::clamp(-(g.x * f.x + g.z * f.z) / g.y * along,
                                         -kSwingAllowance * scale, kSwingAllowance * scale);
          h += (std::clamp(h + lift, -kMaxDrop - legs[i].reach, kMaxRaise + legs[i].reach) - h) * (1.f - plant[i]);
          }
        return h;
        };
      auto pairReach  = [&](size_t p) { return std::max(legs[2 * p].reach, legs[2 * p + 1].reach); };
      auto bodyTop    = [&](size_t p) { return quadruped ? kMaxRaise + pairReach(p) : 0.f; };
      auto crouchOf   = [&](size_t p) { return p == 0 && !quadruped ? in.crouch : 0.f; };
      auto bodyLow    = [&](size_t p) { return -kMaxDrop - pairReach(p) - crouchOf(p); };
      float rollTarget = 0;
      if(quadruped) {
        float sum = 0;
        int   cnt = 0;
        for(size_t p = 0; p < pairs; ++p)
          if(pairWidth[p] > 1.f) {
            sum += std::atan2(legHeight(2 * p) - legHeight(2 * p + 1), pairWidth[p]);
            ++cnt;
            }
        if(cnt > 0)
          rollTarget = std::clamp(sum / float(cnt), -kMaxBodyRoll, kMaxBodyRoll);
        }
      auto side = [&](size_t i) {
        const float s = std::tan(roll) * pairWidth[i / 2] * 0.5f;
        return (i % 2 == 0) ? s : -s;
        };
      auto bodyTarget = [&](size_t p) {
        float h = std::min(legHeight(2 * p) - side(2 * p), legHeight(2 * p + 1) - side(2 * p + 1)) - crouchOf(p);
        if(p == 0 && in.hasStanceFloor && !quadruped)
          h = in.stanceFloor - in.floorY - crouchOf(p);
        return std::clamp(h, bodyLow(p), bodyTop(p));
        };
      crouch = in.crouch;
      auto bodyLimit = [&](size_t p) {
        float h = bodyTop(p);
        for(size_t i = 2 * p; i < 2 * p + 2; ++i)
          h = std::min(h, offset(legs[i], in.floorY) - side(i) + legs[i].slack +
                          (1.f - legs[i].plant) * kSwingAllowance * scale +
                          legs[i].plant * legs[i].behind * kToeOff * scale);
        return std::max(h, bodyLow(p));
        };

      const float dFloor = in.floorY - lastFloor;
      const float jump   = dFloor - lastDFloor;
      lastFloor  = in.floorY;
      lastDFloor = std::abs(dFloor) < kMaxStep ? dFloor : 0.f;

      bool        changed = false;
      const float prevW   = weight;
      if(in.hardOff)
        weight = 0;
      else if(on)
        weight = std::min(1.f, weight + dt / kBlendTime);
      else
        weight = std::max(0.f, weight - dt / kBlendTime);
      if(weight != prevW)
        changed = true;

      float* body[2] = {&pelvis, &chest};
      if(prevW <= 0.f) {
        if(weight <= 0.f)
          return changed;
        for(size_t i = 0; i < numLegs; ++i) {
          legs[i].groundY = gy[i];
          legs[i].plant   = plant[i];
          legs[i].normal  = IkMath::normalize(IkMath::Up * (1.f - plant[i]) + footTilt(n[i], legs[i].heading) * plant[i]);
          legs[i].outward = has[i] && !quadruped ? outwardTarget(n[i], legs[i].heading) : 0.f;
          }
        roll = rollTarget;
        for(size_t p = 0; p < pairs; ++p)
          *body[p] = bodyTarget(p);
        return true;
        }

      {
        const float prevRoll = roll;
        approach(roll, rollTarget, 1.f - std::exp(-kPelvisRate * dt), changed);
        if(roll != prevRoll)
          changed = true;
      }

      const float kN = 1.f - std::exp(-kNormalRate * dt);
      for(size_t i = 0; i < numLegs; ++i) {
        auto&       c    = legs[i];
        const float rate = kSwingRate + (kPlantRate - kSwingRate) * plant[i];
        if(std::abs(gy[i] - c.groundY) > kMaxStep) {
          c.groundY = gy[i];
          changed   = true;
          }
        approach(c.groundY, gy[i], 1.f - std::exp(-rate * dt), changed);
        if(c.plant != plant[i])
          changed = true;
        c.plant = plant[i];

        const Tempest::Vec3 nt = IkMath::normalize(IkMath::Up * (1.f - plant[i]) + footTilt(n[i], c.heading) * plant[i]);
        Tempest::Vec3 nn = IkMath::normalize(c.normal + (nt - c.normal) * kN);
        if(IkMath::dot(nn, nt) > kSnapCos)
          nn = nt;
        if(nn != c.normal)
          changed = true;
        c.normal = nn;

        approach(c.outward, has[i] && !quadruped ? outwardTarget(n[i], c.heading) : 0.f, kN, changed);
        }

      for(size_t p = 0; p < pairs; ++p) {
        float&      b     = *body[p];
        const float bt    = bodyTarget(p);
        const float limit = bodyLimit(p);
        const float prev  = b;
        if(p == 0) {
          dbgTarget = bt;
          dbgLimit  = limit;
          }
        if(std::abs(dFloor) >= kMaxStep) {
          b = bt;
          } else {
          if(std::abs(jump) > kFloorJump)
            b = std::clamp(b - jump, bodyLow(p), bodyTop(p));
          approach(b, bt, 1.f - std::exp(-kPelvisRate * dt), changed);
          if(b > limit)
            b += (limit - b) * (1.f - std::exp(-kReachRate * dt));
          }
        if(b != prev)
          changed = true;
        }
      return changed;
      }

    void capture(const Tempest::Matrix4x4* tr, size_t numBones) {
      if(!rig)
        return;
      const Rig&   r         = *rig;
      const size_t numLegs   = r.numLegs;
      const bool   quadruped = r.quadruped;
      const float  scale     = r.scale;
      for(size_t i = 0; i < numLegs; ++i) {
        const auto thighTree = r.view(r.legs[i].thighTree);
        if(thighTree.empty() || thighTree.back() >= numBones)
          return;
        }
      Tempest::Vec3 middle = {};
      if(quadruped) {
        const Tempest::Vec3 v = (IkMath::position(tr[r.legs[FootIk::FrontLeft].thigh]) +
                                 IkMath::position(tr[r.legs[FootIk::FrontRight].thigh]) -
                                 IkMath::position(tr[r.legs[FootIk::Left].thigh]) -
                                 IkMath::position(tr[r.legs[FootIk::Right].thigh]));
        forward = IkMath::normalize(Tempest::Vec3(v.x, 0, v.z));
        for(size_t i = 0; i < numLegs; ++i)
          middle += IkMath::position(tr[r.legs[i].thigh]) * (1.f / float(numLegs));
        }
      for(size_t i = 0; i < numLegs; ++i) {
        auto&       c  = legs[i];
        const auto& rc = r.legs[i];
        c.animAnkle  = IkMath::position(tr[rc.foot]);
        c.animHip    = IkMath::position(tr[rc.thigh]);
        c.finalAnkle = c.animAnkle;

        const Tempest::Vec3 hip  = IkMath::position(tr[rc.thigh]);
        const float         lmax = (IkMath::length(IkMath::position(tr[rc.calf]) - hip) +
                                    IkMath::length(c.animAnkle - IkMath::position(tr[rc.calf]))) * kLegReach;
        const float         h    = hip.y - c.animAnkle.y;
        const float         x2   = (hip.x - c.animAnkle.x) * (hip.x - c.animAnkle.x) +
                                   (hip.z - c.animAnkle.z) * (hip.z - c.animAnkle.z);
        c.slack = std::max(0.f, std::sqrt(std::max(0.f, lmax * lmax - x2)) - h);

        if(rc.toe != size_t(-1)) {
          c.animToe = IkMath::position(tr[rc.toe]);
          const Tempest::Vec3 toe = c.animToe - c.animAnkle;
          const Tempest::Vec3 hd  = Tempest::Vec3(toe.x, 0, toe.z);
          if(IkMath::length(hd) > 1.f)
            c.heading = IkMath::normalize(hd);
          } else if(IkMath::length(forward) > 0.5f) {
          c.heading = forward;
          }
        c.behind = std::clamp(-IkMath::dot(Tempest::Vec3(c.animAnkle.x - hip.x, 0, c.animAnkle.z - hip.z), c.heading) /
                              (kToeOffDist * scale), 0.f, 1.f);
        if(quadruped)
          c.reach = std::min(std::abs(IkMath::dot(Tempest::Vec3(c.animAnkle.x - middle.x, 0, c.animAnkle.z - middle.z),
                                                  forward)) * kQuadSlope,
                             hip.y - c.animAnkle.y + std::max(0.f, c.slack));
        }
      for(size_t l = 0; l < numLegs; l += 2) {
        const Tempest::Vec3 hips = IkMath::position(tr[r.legs[l].thigh]) - IkMath::position(tr[r.legs[l + 1].thigh]);
        const Tempest::Vec3 side = IkMath::normalize(Tempest::Vec3(hips.x, 0, hips.z));
        legs[l    ].outDir = side;
        legs[l + 1].outDir = side * -1.f;
        pairWidth[l / 2]   = IkMath::length(Tempest::Vec3(hips.x, 0, hips.z));
        }
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones, float floorY,
               const Tempest::Vec3& bodyOffset = {}, AimWalk* walk = nullptr) {
      if(!rig)
        return;
      const bool probingNow = FootIk::isProbing();
      if(!captureAnkles && weight <= 0.f && IkMath::length(bodyOffset) <= 0.f && !probingNow && s_logLevel < 2)
        return;
      const Rig&   r         = *rig;
      const size_t numLegs   = r.numLegs;
      const bool   quadruped = r.quadruped;
      for(size_t i = 0; i < numLegs; ++i) {
        const auto thighTree = r.view(r.legs[i].thighTree);
        if(thighTree.empty() || thighTree.back() >= numBones)
          return;
        }
      capture(tr, numBones);
      const bool dbg = s_logLevel >= 2 || probingNow;
      if(dbg) {
        for(size_t i = 0; i < numLegs; ++i) {
          auto&        c     = legs[i];
          const auto&  rc    = r.legs[i];
          const size_t id[4] = {rc.thigh, rc.calf, rc.foot, rc.toe != size_t(-1) ? rc.toe : rc.foot};
          for(size_t k = 0; k < 4; ++k)
            c.dbgAnim[k] = c.dbgFinal[k] = IkMath::position(tr[id[k]]);
          }
        }
      if(weight <= 0.f && IkMath::length(bodyOffset) <= 0.f) {
        for(auto& c : legs)
          c.kneeDev = c.tilt = c.roll = c.yaw = 0;
        return;
        }

      const float dy = pelvis * weight;
      if(dy != 0.f || IkMath::length(bodyOffset) > 0.f) {
        for(size_t i = 0; i < numBones; ++i) {
          tr[i].set(3, 0, tr[i].at(3, 0) + bodyOffset.x);
          tr[i].set(3, 1, tr[i].at(3, 1) + dy + bodyOffset.y);
          tr[i].set(3, 2, tr[i].at(3, 2) + bodyOffset.z);
          }
        }
      if(quadruped) {
        const Tempest::Vec3 hips      = (IkMath::position(tr[r.legs[FootIk::Left].thigh]) +
                                         IkMath::position(tr[r.legs[FootIk::Right].thigh])) * 0.5f;
        const Tempest::Vec3 shoulders = (IkMath::position(tr[r.legs[FootIk::FrontLeft].thigh]) +
                                         IkMath::position(tr[r.legs[FootIk::FrontRight].thigh])) * 0.5f;
        const Tempest::Vec3 v         = shoulders - hips;
        const float         d         = (chest - pelvis) * weight;
        if(std::abs(d) > kSnap && IkMath::length(v) > 1.f)
          IkMath::rotateAll(tr, numBones,
                            IkMath::rotationBetween(IkMath::normalize(v), IkMath::normalize(v + IkMath::Up * d)),
                            hips);

        const float rRoll = roll * weight;
        if(std::abs(rRoll) > 1e-3f) {
          const Tempest::Vec3 left  = (IkMath::position(tr[r.legs[FootIk::Left].thigh]) +
                                       IkMath::position(tr[r.legs[FootIk::FrontLeft].thigh])) * 0.5f;
          const Tempest::Vec3 right = (IkMath::position(tr[r.legs[FootIk::Right].thigh]) +
                                       IkMath::position(tr[r.legs[FootIk::FrontRight].thigh])) * 0.5f;
          const Tempest::Vec3 sd    = Tempest::Vec3(left.x - right.x, 0, left.z - right.z);
          if(IkMath::length(sd) > 1.f) {
            const Tempest::Vec3 sn = IkMath::normalize(sd);
            IkMath::rotateAll(tr, numBones,
                              IkMath::rotationBetween(sn, IkMath::normalize(sn + IkMath::Up * std::tan(rRoll))),
                              (left + right) * 0.5f);
            }
          }
        }

      for(size_t i = 0; i < numLegs; ++i) {
        auto&       c   = legs[i];
        const auto& rc  = r.legs[i];
        const float low = std::min(c.animAnkle.y, legs[i ^ 1].animAnkle.y);
        Tempest::Vec3 target = c.animAnkle;
        float body = rc.front ? chest : pelvis;
        if(quadruped)
          body += std::tan(roll) * pairWidth[i / 2] * 0.5f * (i % 2 == 0 ? 1.f : -1.f);
        target.y += swingOffset(c, floorY, low, body) * weight;
        const Tempest::Vec3 normalTarget = target;
        if(walk != nullptr && !quadruped)
          walk->constrainFoot(i, target);
        const Tempest::Vec3 n = IkMath::normalize(IkMath::Up * (1.f - weight) + footTilt(c.normal, c.heading) * weight);
        Tempest::Vec3 animBend{};
        if(dbg)
          animBend = kneeBend(tr, rc.thigh, rc.calf, rc.foot);
        solve(tr, i, target, n, c.outward * weight, c.plant * c.behind * weight);
        c.finalAnkle = IkMath::position(tr[rc.foot]);
        if(walk != nullptr && !quadruped)
          walk->captureFootTarget(i, normalTarget, c.finalAnkle);
        if(dbg) {
          const size_t id[4] = {rc.thigh, rc.calf, rc.foot, rc.toe != size_t(-1) ? rc.toe : rc.foot};
          for(size_t k = 0; k < 4; ++k)
            c.dbgFinal[k] = IkMath::position(tr[id[k]]);
          const Tempest::Vec3 bend = kneeBend(tr, rc.thigh, rc.calf, rc.foot);
          c.kneeDev = IkMath::length(animBend) > 2.f && IkMath::length(bend) > 2.f ?
                        std::acos(std::clamp(IkMath::dot(IkMath::normalize(animBend), IkMath::normalize(bend)), -1.f, 1.f)) * 180.f / kPi : 0.f;
          c.tilt    = std::acos(std::clamp(n.y, -1.f, 1.f)) * 180.f / kPi;
          c.roll    = std::atan2(IkMath::dot(n, IkMath::cross(IkMath::Up, c.heading)), n.y) * 180.f / kPi;
          if(rc.toe != size_t(-1)) {
            const Tempest::Vec3 ha = IkMath::normalize(Tempest::Vec3(c.animToe.x - c.animAnkle.x, 0, c.animToe.z - c.animAnkle.z));
            const Tempest::Vec3 tf = IkMath::position(tr[rc.toe]) - c.finalAnkle;
            const Tempest::Vec3 hf = IkMath::normalize(Tempest::Vec3(tf.x, 0, tf.z));
            const float         a  = std::acos(std::clamp(IkMath::dot(ha, hf), -1.f, 1.f)) * 180.f / kPi;
            c.yaw = IkMath::dot(hf - ha, c.outDir) >= 0.f ? a : -a;
            }
          }
        }
      if(dbg) {
        dbgBad = 0;
        for(size_t i = 0; i < numBones; ++i)
          for(int k = 0; k < 16; ++k)
            if(!std::isfinite(tr[i].at(k / 4, k % 4))) {
              ++dbgBad;
              break;
              }
        }
      }

    void probe(FootIk::Probe& p, const FootIk::Input& in) const {
      if(!FootIk::isProbing())
        return;
      p.skeleton = skeleton;
      p.valid    = isValid();
      p.numLegs  = uint8_t(rig ? rig->numLegs : 0);
      p.badBones = dbgBad;
      if(!rig)
        return;
      const Rig& r = *rig;
      p.chest   = chest;
      p.enable  = in.enable;
      p.hardOff = in.hardOff;
      p.weight  = weight;
      p.pelvis  = pelvis;
      p.target  = dbgTarget;
      p.crouch  = crouch;
      p.limit   = dbgLimit;
      p.floorY  = in.floorY;
      for(size_t i = 0; i < r.numLegs; ++i) {
        auto&       l   = p.leg[i];
        const auto& c   = legs[i];
        const auto& g   = in.ground[i];
        const float off = g.hasCol ? g.y - in.floorY : 0.f;
        for(size_t k = 0; k < 4; ++k) {
          l.anim[k]  = c.dbgAnim[k];
          l.final[k] = c.dbgFinal[k];
          }
        l.hasCol  = g.hasCol;
        l.groundY = g.y;
        l.n       = g.n;
        l.toeCol  = g.toeCol;
        l.toeY    = g.toeY;
        l.smoothY = c.groundY;
        l.plant   = std::clamp(1.f - (c.animAnkle.y - std::min(c.animAnkle.y, legs[i ^ 1].animAnkle.y)) / (kPlantLift * r.scale), 0.f, 1.f);
        l.slack   = c.slack;
        l.err     = (c.finalAnkle.y - (in.floorY + off)) - (c.animAnkle.y - in.floorY);
        l.kneeDev = c.kneeDev;
        l.tilt    = c.tilt;
        l.roll    = c.roll;
        l.yaw     = c.yaw;
        l.outward = c.outward * 180.f / kPi;
        }
      }

    void debugLog(std::string_view name, const FootIk::Input& in, bool verbose) {
      if(s_logLevel <= 0)
        return;
      logTime += in.dt;

      float off[2] = {};
      float err[2] = {};
      bool  hit    = true;
      for(size_t i = 0; i < 2; ++i) {
        hit    = hit && in.ground[i].hasCol;
        off[i] = in.ground[i].hasCol ? in.ground[i].y - in.floorY : 0.f;
        err[i] = (legs[i].finalAnkle.y - (in.floorY + off[i])) - (legs[i].animAnkle.y - in.floorY);
        }

      char buf[320] = {};
      if(verbose && s_logLevel >= 2) {
        std::snprintf(buf, sizeof(buf),
                      "t=%llu on=%d w=%.2f floor=%.1f pelvis=%.1f | L lift=%.1f plant=%.2f off=%.1f err=%.1f knee=%.1f tilt=%.1f roll=%.1f out=%.1f"
                      " | R lift=%.1f plant=%.2f off=%.1f err=%.1f knee=%.1f tilt=%.1f roll=%.1f out=%.1f",
                      (unsigned long long)logTime, int(in.enable), weight, in.floorY, pelvis,
                      legs[0].animAnkle.y - in.floorY, legs[0].plant, off[0], err[0], legs[0].kneeDev, legs[0].tilt, legs[0].roll, legs[0].yaw,
                      legs[1].animAnkle.y - in.floorY, legs[1].plant, off[1], err[1], legs[1].kneeDev, legs[1].tilt, legs[1].roll, legs[1].yaw);
        Tempest::Log::i("[footik] ", buf);
        return;
        }

      if(!in.enable || !hit)
        return;
      logTimer += in.dt;
      if(logTimer < 1000)
        return;
      logTimer = 0;
      if(std::abs(off[0]) < 1.f && std::abs(off[1]) < 1.f)
        return;
      std::snprintf(buf, sizeof(buf), "offL=%.1f offR=%.1f pelvis=%.1f w=%.2f errL=%.1f errR=%.1f",
                    off[0], off[1], pelvis, weight, err[0], err[1]);
      Tempest::Log::i("[footik] ", name, " ", buf);
      }

  private:
    static constexpr float kMaxRaise       = 55.f;
    static constexpr float kMaxDrop        = 45.f;
    static constexpr float kMaxStep        = 50.f;
    static constexpr float kMaxTilt        = 0.61f;
    static constexpr float kMaxPitch       = 0.52f;
    static constexpr float kMaxRoll        = 0.17f;
    static constexpr float kOutwardFactor  = 0.35f;
    static constexpr float kMaxOutward     = 0.21f;
    static constexpr float kPlantLift      = 12.f;
    static constexpr float kSwingAllowance = 30.f;
    static constexpr float kSwingHeight    = 30.f;
    static constexpr float kToeOff         = 10.f;
    static constexpr float kMaxBodyRoll    = 0.35f;
    static constexpr float kMinPawFold     = 0.35f;
    static constexpr float kToeOffDist     = 30.f;
    static constexpr float kPlantRate      = 200.f;
    static constexpr float kSwingRate      = 25.f;
    static constexpr float kNormalRate     = 15.f;
    static constexpr float kPelvisRate     = 8.f;
    static constexpr float kReachRate      = 30.f;
    static constexpr float kFloorJump      = 8.f;
    static constexpr float kLegReach       = 0.98f;
    static constexpr float kBlendTime      = 0.25f;
    static constexpr float kQuadHandHeight = 0.35f;
    static constexpr float kQuadSlope      = 0.84f;
    static constexpr float kHumanLeg       = 87.f;
    static constexpr float kSnap           = 0.01f;
    static constexpr float kSnapCos        = 1.f - 1e-6f;

    struct Rig final {
      struct Span final {
        uint32_t offset = 0;
        uint32_t count  = 0;
        };

      struct ChainRig final {
        size_t thigh    = size_t(-1);
        size_t calf     = size_t(-1);
        size_t foot     = size_t(-1);
        size_t toe      = size_t(-1);
        Span   thighTree;
        Span   calfTree;
        Span   footTree;
        bool   front    = false;
        float  bendSign = 1.f;
        };

      std::array<ChainRig, FootIk::MaxLegs> legs;
      size_t                        numLegs           = 0;
      bool                          quadruped         = false;
      float                         scale             = 1.f;
      float                         footSpread        = 0.f;
      std::array<uint64_t, 2>       legMask           = {{0, 0}};
      bool                          legMaskSingleWord = false;
      std::vector<uint16_t>         treeData;

      std::span<const uint16_t> view(Span s) const noexcept {
        return std::span<const uint16_t>(treeData.data() + s.offset, s.count);
        }
      };

    struct LegState final {
      Tempest::Vec3 animAnkle  = {};
      Tempest::Vec3 animHip    = {};
      Tempest::Vec3 animToe    = {};
      Tempest::Vec3 finalAnkle = {};
      float         groundY    = 0;
      float         plant      = 1;
      float         slack      = 0;
      float         behind     = 0;
      float         reach      = 0;
      Tempest::Vec3 normal     = {0,1,0};
      Tempest::Vec3 heading    = {1,0,0};
      Tempest::Vec3 outDir     = {0,0,0};
      float         outward    = 0;
      float         kneeDev    = 0;
      float         tilt       = 0;
      float         roll       = 0;
      float         yaw        = 0;
      Tempest::Vec3 dbgAnim [4] = {};
      Tempest::Vec3 dbgFinal[4] = {};
      };

    static std::shared_ptr<const Rig> buildRig(const Skeleton* sk) {
      if(sk == nullptr || sk->nodes.empty() || sk->nodes.size() > size_t(std::numeric_limits<uint16_t>::max()))
        return nullptr;

      static constexpr BoneRole roles[FootIk::MaxLegs][4] = {
        {BoneRole::LeftThigh,       BoneRole::LeftCalf,        BoneRole::LeftFoot,     BoneRole::LeftToe      },
        {BoneRole::RightThigh,      BoneRole::RightCalf,       BoneRole::RightFoot,    BoneRole::RightToe     },
        {BoneRole::FrontLeftUpper,  BoneRole::FrontLeftLower,  BoneRole::FrontLeftPaw, BoneRole::FrontLeftToe },
        {BoneRole::FrontRightUpper, BoneRole::FrontRightLower, BoneRole::FrontRightPaw,BoneRole::FrontRightToe},
        };

      const auto& nodes = sk->nodes;
      auto isUnder = [&](size_t id, size_t root) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == root)
            return true;
        return false;
        };

      std::array<Rig::ChainRig, FootIk::MaxLegs> builtLegs{};
      auto mkChain = [&](size_t l) {
        auto& c    = builtLegs[l];
        c.front    = l >= FootIk::FrontLeft;
        c.bendSign = c.front ? -1.f : 1.f;
        c.thigh    = sk->findRole(roles[l][0]);
        c.calf     = sk->findRole(roles[l][1]);
        c.foot     = sk->findRole(roles[l][2]);
        c.toe      = sk->findRole(roles[l][3]);
        if(c.thigh == size_t(-1) || c.calf == size_t(-1) || c.foot == size_t(-1))
          return false;
        if(!isUnder(c.calf, c.thigh) || !isUnder(c.foot, c.calf))
          return false;
        if(c.toe != size_t(-1) && !isUnder(c.toe, c.foot))
          c.toe = size_t(-1);
        return true;
        };

      if(!mkChain(FootIk::Left) || !mkChain(FootIk::Right))
        return nullptr;

      size_t nLegs = 2;
      bool   quad  = false;
      if(mkChain(FootIk::FrontLeft) && mkChain(FootIk::FrontRight) && sk->tr.size() == nodes.size()) {
        const float foot = sk->tr[builtLegs[FootIk::Left].foot].at(3, 1);
        const float hip  = sk->tr[builtLegs[FootIk::Left].thigh].at(3, 1) - foot;
        const float hand = sk->tr[builtLegs[FootIk::FrontLeft].foot].at(3, 1) - foot;
        if(hip > IkMath::Eps && hand < kQuadHandHeight * hip) {
          quad  = true;
          nLegs = 4;
          }
        }
      if(!quad) {
        builtLegs[FootIk::FrontLeft]  = Rig::ChainRig{};
        builtLegs[FootIk::FrontRight] = Rig::ChainRig{};
        }

      size_t totalElems = 0;
      for(size_t l = 0; l < nLegs; ++l) {
        const auto& c = builtLegs[l];
        for(size_t i = 0; i < nodes.size(); ++i) {
          if(isUnder(i, c.thigh)) ++totalElems;
          if(isUnder(i, c.calf))  ++totalElems;
          if(isUnder(i, c.foot))  ++totalElems;
          }
        }

      auto built = std::make_shared<Rig>();
      built->legs      = builtLegs;
      built->numLegs   = nLegs;
      built->quadruped = quad;
      built->treeData.reserve(totalElems);

      auto appendTree = [&](size_t root) -> Rig::Span {
        const uint32_t offset = uint32_t(built->treeData.size());
        for(size_t i = 0; i < nodes.size(); ++i)
          if(isUnder(i, root))
            built->treeData.push_back(uint16_t(i));
        return {offset, uint32_t(built->treeData.size()) - offset};
        };
      for(size_t l = 0; l < nLegs; ++l) {
        auto& c = built->legs[l];
        c.thighTree = appendTree(c.thigh);
        c.calfTree  = appendTree(c.calf);
        c.footTree  = appendTree(c.foot);
        }

      if(sk->tr.size() == nodes.size()) {
        const float leg = sk->tr[built->legs[FootIk::Left].thigh].at(3, 1) -
                          sk->tr[built->legs[FootIk::Left].foot].at(3, 1);
        if(leg > IkMath::Eps)
          built->scale = std::clamp(leg / kHumanLeg, 0.3f, 3.f);
        for(size_t i = 0; i < built->numLegs; ++i) {
          const auto& t = sk->tr[built->legs[i].foot];
          built->footSpread = std::max(built->footSpread, 2.f * std::sqrt(t.at(3, 0) * t.at(3, 0) + t.at(3, 2) * t.at(3, 2)));
          }
        }

      if(nodes.size() <= 128) {
        std::array<uint64_t, 2> mask = {{0, 0}};
        auto markAncestors = [&](size_t b) {
          while(b < nodes.size()) {
            const size_t   word = b >> 6;
            const uint64_t bit  = uint64_t(1) << (b & 63);
            if((mask[word] & bit) != 0)
              break;
            mask[word] |= bit;
            b = nodes[b].parent;
            }
          };
        for(size_t i = 0; i < built->numLegs; ++i) {
          markAncestors(built->legs[i].thigh);
          markAncestors(built->legs[i].calf);
          markAncestors(built->legs[i].foot);
          if(built->legs[i].toe != size_t(-1))
            markAncestors(built->legs[i].toe);
          }
        built->legMask           = mask;
        built->legMaskSingleWord = (nodes.size() <= 64);
        }

      return built;
      }

    static Tempest::Vec3 footNormal(Tempest::Vec3 n) {
      n = IkMath::normalize(n);
      if(n.y < 0)
        n = n * -1.f;
      if(IkMath::length(n) < IkMath::Eps)
        return IkMath::Up;
      const float maxCos = std::cos(kMaxTilt);
      if(n.y >= maxCos)
        return n;
      const Tempest::Vec3 side   = IkMath::normalize(Tempest::Vec3(n.x, 0, n.z));
      const float         maxSin = std::sin(kMaxTilt);
      return {side.x * maxSin, maxCos, side.z * maxSin};
      }

    static Tempest::Vec3 kneeBend(const Tempest::Matrix4x4* tr, size_t thigh, size_t calf, size_t foot) {
      const Tempest::Vec3 hip  = IkMath::position(tr[thigh]);
      const Tempest::Vec3 leg  = IkMath::normalize(IkMath::position(tr[foot]) - hip);
      const Tempest::Vec3 knee = IkMath::position(tr[calf]) - hip;
      return knee - leg * IkMath::dot(knee, leg);
      }

    static Tempest::Vec3 footTilt(const Tempest::Vec3& n, const Tempest::Vec3& heading) {
      const Tempest::Vec3 side  = IkMath::cross(IkMath::Up, heading);
      const float         pitch = std::clamp(std::atan2(IkMath::dot(n, heading), n.y), -kMaxPitch, kMaxPitch);
      const float         rl    = std::clamp(std::atan2(IkMath::dot(n, side),    n.y), -kMaxRoll,  kMaxRoll);
      return IkMath::normalize(heading * std::tan(pitch) + side * std::tan(rl) + IkMath::Up);
      }

    static float outwardTarget(const Tempest::Vec3& n, const Tempest::Vec3& heading) {
      const float pitch = std::abs(std::atan2(IkMath::dot(n, heading), n.y));
      return std::min(pitch * kOutwardFactor, kMaxOutward);
      }

    static void approach(float& v, float target, float k, bool& changed) {
      float nv = v + (target - v) * k;
      if(std::abs(target - nv) < kSnap)
        nv = target;
      if(nv != v)
        changed = true;
      v = nv;
      }

    float offset(const LegState& c, float floorY) const {
      return std::clamp(c.groundY - floorY, -kMaxDrop - c.reach, kMaxRaise + c.reach);
      }

    float swingOffset(const LegState& c, float floorY, float lowAnkle, float body) const {
      const float scale  = legScale();
      const float o      = offset(c, floorY);
      const float h      = c.animAnkle.y - lowAnkle;
      const float lift   = std::max(body, o - h);
      const float follow = std::clamp(1.f - h / (kSwingHeight * scale), 0.f, 1.f);
      return lift + (o - lift) * follow;
      }

    void solve(Tempest::Matrix4x4* tr, size_t legIdx, const Tempest::Vec3& target,
               const Tempest::Vec3& normal, float outward, float toeOff) const {
      if(!rig || legIdx >= rig->numLegs)
        return;
      const Rig&           r   = *rig;
      const Rig::ChainRig& rc  = r.legs[legIdx];
      const LegState&      c   = legs[legIdx];
      const Tempest::Vec3  a   = IkMath::position(tr[rc.thigh]);
      const Tempest::Vec3  b   = IkMath::position(tr[rc.calf]);
      const Tempest::Vec3  f   = IkMath::position(tr[rc.foot]);
      const float          lab = IkMath::length(b - a);

      Tempest::Vec3 bend = b - a;
      if(rc.toe != size_t(-1)) {
        const Tempest::Vec3 toe     = IkMath::position(tr[rc.toe]) - f;
        const float         footLen = IkMath::length(toe);
        if(footLen > IkMath::Eps)
          bend += Tempest::Vec3(toe.x, 0, toe.z) * (0.05f * lab / footLen * rc.bendSign);
        }
      const auto thighTree = r.view(rc.thighTree);
      const auto calfTree  = r.view(rc.calfTree);
      const auto footTree  = r.view(rc.footTree);
      IkMath::TwoBone tb;
      if(!IkMath::twoBone(tr, rc.thigh, rc.calf, rc.foot, thighTree, calfTree, target, bend,
                          kLegReach, r.quadruped ? kMinPawFold : 0.f, tb))
        return;
      const Tempest::Vec3 ankle = tb.end;

      IkMath::Mat3  legRot = IkMath::mul(tb.r1, tb.r0);
      Tempest::Vec3 out    = {0, 0, 0};
      if(outward > 0.f && IkMath::length(c.outDir) > 0.5f) {
        const Tempest::Vec3 axis = IkMath::normalize(ankle - a);
        const Tempest::Vec3 move = IkMath::cross(axis, c.heading);
        if(IkMath::length(axis) > IkMath::Eps && std::abs(IkMath::dot(move, c.outDir)) > IkMath::Eps) {
          const IkMath::Mat3 twist = IkMath::axisAngle(axis, IkMath::dot(move, c.outDir) > 0 ? outward : -outward);
          IkMath::rotateAbout(tr, thighTree, twist, a);
          legRot = IkMath::mul(twist, legRot);
          }
        out = c.outDir;
        }

      const Tempest::Vec3 h0  = c.heading;
      const Tempest::Vec3 hd  = IkMath::normalize(h0 * std::cos(outward) + out * std::sin(outward));
      const Tempest::Vec3 fd  = IkMath::normalize(hd - normal * IkMath::dot(hd, normal));
      const IkMath::Mat3  to  = IkMath::fromColumns(fd, normal, IkMath::cross(fd, normal));
      const IkMath::Mat3  frm = IkMath::fromColumns(h0, IkMath::Up, IkMath::cross(h0, IkMath::Up));
      const IkMath::Mat3  fix = IkMath::mul(IkMath::mul(to, IkMath::transpose(frm)), IkMath::transpose(legRot));
      IkMath::rotateAbout(tr, footTree, fix, IkMath::position(tr[rc.foot]));

      const float gap = (ankle.y - target.y) * toeOff;
      if(gap > 0.5f && rc.toe != size_t(-1)) {
        const Tempest::Vec3 t  = IkMath::position(tr[rc.toe]) - ankle;
        const float         l  = IkMath::length(t);
        const float         ty = std::max(t.y - gap, -0.9f * l);
        const float         hl = std::sqrt(std::max(0.f, l * l - ty * ty));
        const Tempest::Vec3 th = IkMath::normalize(Tempest::Vec3(t.x, 0, t.z));
        if(l > IkMath::Eps && IkMath::length(th) > IkMath::Eps)
          IkMath::rotateAbout(tr, footTree,
                              IkMath::rotationBetween(t * (1.f / l), IkMath::normalize(th * hl + IkMath::Up * ty)),
                              ankle);
        }
      }

    // Exact pre-PR FootIk field order & layout (984 B on 64-bit)
    const Skeleton*            skeleton = nullptr;
    std::shared_ptr<const Rig> rig;
    LegState                   legs[FootIk::MaxLegs];
    Tempest::Vec3              forward       = {};
    float                      pelvis        = 0;
    float                      crouch        = 0;
    float                      chest         = 0;
    float                      roll          = 0;
    float                      pairWidth[2]  = {};
    float                      lastFloor     = 0;
    float                      lastDFloor    = 0;
    float                      dbgTarget     = 0;
    uint32_t                   dbgBad        = 0;
    float                      dbgLimit      = 0;
    float                      weight        = 0;
    bool                       captureAnkles = true;
    uint64_t                   logTimer      = 0;
    uint64_t                   logTime       = 0;
  };

// ============================================================================
// RAII Guards & Log Capture (0-alloc inside ScopedAllocCounter)
// ============================================================================

struct EnableFootIkGuard final {
  bool prev = true;
  explicit EnableFootIkGuard(bool enable) : prev(FootIk::isEnabled()) {
    if(prev != enable)
      FootIk::setEnabled(enable);
    }
  ~EnableFootIkGuard() {
    if(FootIk::isEnabled() != prev)
      FootIk::setEnabled(prev);
    }
  EnableFootIkGuard(const EnableFootIkGuard&)            = delete;
  EnableFootIkGuard& operator=(const EnableFootIkGuard&) = delete;
  };

struct ProbingGuard final {
  bool prev = false;
  explicit ProbingGuard(bool enable) : prev(FootIk::isProbing()) { FootIk::setProbing(enable); }
  ~ProbingGuard() { FootIk::setProbing(prev); }
  ProbingGuard(const ProbingGuard&)            = delete;
  ProbingGuard& operator=(const ProbingGuard&) = delete;
  };

struct LogLevelGuard final {
  int prevContract = 0;
  int prevBaseline = 0;
  explicit LogLevelGuard(int level)
    : prevContract(FootIkDebugLazyContract::setLogLevel(level)),
      prevBaseline(BaselineInlineFootIk::setLogLevel(level)) {}
  ~LogLevelGuard() {
    (void)FootIkDebugLazyContract::setLogLevel(prevContract);
    (void)BaselineInlineFootIk::setLogLevel(prevBaseline);
    }
  LogLevelGuard(const LogLevelGuard&)            = delete;
  LogLevelGuard& operator=(const LogLevelGuard&) = delete;
  };

struct LogCapture final {
  char   buf[1024] = {};
  size_t len       = 0;

  void reset() noexcept {
    len    = 0;
    buf[0] = '\0';
    }

  std::string_view view() const noexcept {
    return std::string_view(buf, len);
    }

  void append(const char* text) noexcept {
    if(text == nullptr)
      return;
    const size_t n     = std::strlen(text);
    const size_t avail = sizeof(buf) - 1u - len;
    const size_t copyN = std::min(n, avail);
    if(copyN > 0) {
      std::memcpy(buf + len, text, copyN);
      len += copyN;
      }
    buf[len] = '\0';
    }
  };

struct LogCallbackGuard final {
  explicit LogCallbackGuard(LogCapture& cap) {
    // Prime Tempest::Log once before any ScopedAllocCounter runs.
    Tempest::Log::i("[footik-debug-lazy-contract] log-prime");
    cap.reset();
    Tempest::Log::setOutputCallback([&cap](Tempest::Log::Mode, const char* text) {
      cap.append(text);
      });
    }
  ~LogCallbackGuard() {
    Tempest::Log::setOutputCallback({});
    }
  LogCallbackGuard(const LogCallbackGuard&)            = delete;
  LogCallbackGuard& operator=(const LogCallbackGuard&) = delete;
  };

// ============================================================================
// Synthetic Fixtures
// ============================================================================

Tempest::Matrix4x4 makeOffset(float x, float y, float z, float yawDeg = 0.f) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  if(yawDeg != 0.f)
    m.rotateOY(yawDeg);
  return m;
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

bool vec3Exact(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return std::memcmp(&a, &b, sizeof(Tempest::Vec3)) == 0;
  }

bool floatExact(float x, float y) {
  return std::memcmp(&x, &y, sizeof(float)) == 0;
  }

bool probesExact(const FootIk::Probe& a, const FootIk::Probe& b) {
  if(a.skeleton != b.skeleton || a.numLegs != b.numLegs || a.badBones != b.badBones ||
     a.valid != b.valid || a.enable != b.enable || a.hardOff != b.hardOff ||
     !floatExact(a.weight, b.weight) || !floatExact(a.pelvis, b.pelvis) ||
     !floatExact(a.chest, b.chest) || !floatExact(a.target, b.target) ||
     !floatExact(a.crouch, b.crouch) || !floatExact(a.limit, b.limit) ||
     !floatExact(a.floorY, b.floorY))
    return false;
  for(size_t i = 0; i < FootIk::MaxLegs; ++i) {
    const auto& la = a.leg[i];
    const auto& lb = b.leg[i];
    for(size_t k = 0; k < 4; ++k) {
      if(!vec3Exact(la.anim[k], lb.anim[k]) || !vec3Exact(la.final[k], lb.final[k]))
        return false;
      }
    if(la.hasCol != lb.hasCol || !floatExact(la.groundY, lb.groundY) || !vec3Exact(la.n, lb.n) ||
       la.toeCol != lb.toeCol || !floatExact(la.toeY, lb.toeY) || !floatExact(la.smoothY, lb.smoothY) ||
       !floatExact(la.plant, lb.plant) || !floatExact(la.slack, lb.slack) || !floatExact(la.err, lb.err) ||
       !floatExact(la.kneeDev, lb.kneeDev) || !floatExact(la.tilt, lb.tilt) ||
       !floatExact(la.roll, lb.roll) || !floatExact(la.yaw, lb.yaw) || !floatExact(la.outward, lb.outward))
      return false;
    }
  return true;
  }

Skeleton makeHumanoidSkeleton(size_t totalBones, std::string_view name, bool withLegs = true) {
  asset::ModelHierarchy src{};
  auto addNode = [&](int16_t parent, const char* nodeName, float x, float y, float z) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.parent_index = parent;
    nodeName       = nodeName ? nodeName : "";
    n.name         = nodeName;
    n.transform    = toAssetMat4(makeOffset(x, y, z));
    src.nodes.push_back(std::move(n));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = addNode(-1, "BIP01", 0.f, 0.f, 0.f);
  const int16_t pelvis = addNode(root, "BIP01 PELVIS", 0.f, 92.f, 0.f);
  const int16_t spine  = addNode(pelvis, "BIP01 SPINE", 0.f, 14.f, 0.f);
  const int16_t spine1 = addNode(spine, "BIP01 SPINE1", 0.f, 14.f, 0.f);
  const int16_t spine2 = addNode(spine1, "BIP01 SPINE2", 0.f, 16.f, 0.f);
  const int16_t neck   = addNode(spine2, "BIP01 NECK", 0.f, 14.f, 0.f);
  (void)addNode(neck, "BIP01 HEAD", 0.f, 14.f, 0.f);

  const int16_t lClav  = addNode(spine2, "BIP01 L CLAVICLE", -6.f, 10.f, 0.f);
  const int16_t lUpper = addNode(lClav,  "BIP01 L UPPERARM", -14.f, -4.f, 0.f);
  const int16_t lFore  = addNode(lUpper, "BIP01 L FOREARM",  -24.f, -4.f, 2.f);
  const int16_t lHand  = addNode(lFore,  "BIP01 L HAND",     -22.f, -4.f, 2.f);
  (void)addNode(lHand, "BIP01 L FINGER0", -6.f, 0.f, 0.f);

  const int16_t rClav  = addNode(spine2, "BIP01 R CLAVICLE", 6.f, 10.f, 0.f);
  const int16_t rUpper = addNode(rClav,  "BIP01 R UPPERARM", 14.f, -4.f, 0.f);
  const int16_t rFore  = addNode(rUpper, "BIP01 R FOREARM",  24.f, -4.f, 2.f);
  const int16_t rHand  = addNode(rFore,  "BIP01 R HAND",     22.f, -4.f, 2.f);
  (void)addNode(rHand, "BIP01 R FINGER0", 6.f, 0.f, 0.f);
  (void)addNode(rHand, "ZS_RIGHTHAND", 0.f, -2.f, 0.f);

  if(withLegs) {
    auto addLeg = [&](const char* side, float sgn) {
      const std::string pfx = std::string("BIP01 ") + side + " ";
      const std::string aux = std::string("AUX_") + side + "_";
      const int16_t th = addNode(pelvis, (pfx + "THIGH").c_str(), sgn * 10.f, -5.f, 0.f);
      (void)addNode(th, (aux + "THIGH_TWIST").c_str(), 0.f, -20.f, 0.f);
      const int16_t cf = addNode(th, (pfx + "CALF").c_str(), 0.f, -44.f, 4.f);
      (void)addNode(cf, (aux + "CALF_GREAVE").c_str(), 0.f, -20.f, 0.f);
      const int16_t ft = addNode(cf, (pfx + "FOOT").c_str(), 0.f, -43.f, -4.f);
      (void)addNode(ft, (aux + "FOOT_SPUR").c_str(), 0.f, 2.f, -6.f);
      (void)addNode(ft, (pfx + "TOE0").c_str(), 0.f, 0.f, 14.f);
      };
    addLeg("L", -1.f);
    addLeg("R",  1.f);
    }

  while(src.nodes.size() < totalBones) {
    asset::ModelHierarchyNode extra{};
    extra.parent_index = spine2;
    extra.name         = "EXTRA_BONE_" + std::to_string(src.nodes.size());
    extra.transform    = toAssetMat4(makeOffset(0.f, 1.f, 0.f));
    src.nodes.push_back(std::move(extra));
    }

  src.bbox.min       = {-35.f, 0.f, -35.f};
  src.bbox.max       = { 35.f, 180.f, 35.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

Skeleton makeQuadrupedSkeleton(size_t totalBones, std::string_view name) {
  asset::ModelHierarchy src{};
  auto addNode = [&](int16_t parent, const char* nodeName, float x, float y, float z) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.parent_index = parent;
    n.name         = nodeName;
    n.transform    = toAssetMat4(makeOffset(x, y, z));
    src.nodes.push_back(std::move(n));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = addNode(-1, "BIP01", 0.f, 0.f, 0.f);
  const int16_t pelvis = addNode(root, "BIP01 PELVIS", 0.f, 70.f, -35.f);
  const int16_t spine  = addNode(pelvis, "BIP01 SPINE", 0.f, 2.f, 22.f);
  const int16_t spine1 = addNode(spine, "BIP01 SPINE1", 0.f, 2.f, 22.f);
  const int16_t spine2 = addNode(spine1, "BIP01 SPINE2", 0.f, 2.f, 26.f);
  const int16_t neck   = addNode(spine2, "BIP01 NECK", 0.f, 8.f, 14.f);
  (void)addNode(neck, "BIP01 HEAD", 0.f, 6.f, 12.f);

  auto addHind = [&](const char* side, float sgn) {
    const std::string pfx = std::string("BIP01 ") + side + " ";
    const std::string aux = std::string("AUX_HIND_") + side + "_";
    const int16_t th = addNode(pelvis, (pfx + "THIGH").c_str(), sgn * 14.f, -4.f, 0.f);
    (void)addNode(th, (aux + "THIGH_MUSCLE").c_str(), 0.f, -14.f, 0.f);
    const int16_t cf = addNode(th, (pfx + "CALF").c_str(), 0.f, -33.f, -6.f);
    (void)addNode(cf, (aux + "CALF_TENDON").c_str(), 0.f, -14.f, 0.f);
    const int16_t ft = addNode(cf, (pfx + "FOOT").c_str(), 0.f, -33.f, 6.f);
    (void)addNode(ft, (aux + "PAW_PAD").c_str(), 0.f, 1.f, -3.f);
    (void)addNode(ft, (pfx + "TOE0").c_str(), 0.f, 0.f, 10.f);
    };
  addHind("L", -1.f);
  addHind("R",  1.f);

  auto addFront = [&](const char* side, float sgn) {
    const std::string pfx = std::string("BIP01 ") + side + " ";
    const std::string aux = std::string("AUX_FRONT_") + side + "_";
    const int16_t cl = addNode(spine2, (pfx + "CLAVICLE").c_str(), sgn * 14.f, -4.f, 0.f);
    const int16_t ua = addNode(cl, (pfx + "UPPERARM").c_str(), 0.f, -6.f, 0.f);
    (void)addNode(ua, (aux + "UPPER_MUSCLE").c_str(), 0.f, -14.f, 0.f);
    const int16_t fa = addNode(ua, (pfx + "FOREARM").c_str(), 0.f, -33.f, 5.f);
    (void)addNode(fa, (aux + "LOWER_TENDON").c_str(), 0.f, -14.f, 0.f);
    const int16_t ha = addNode(fa, (pfx + "HAND").c_str(), 0.f, -33.f, -5.f);
    (void)addNode(ha, (aux + "PAW_PAD").c_str(), 0.f, 1.f, -3.f);
    (void)addNode(ha, (pfx + "FINGER0").c_str(), 0.f, 0.f, 10.f);
    };
  addFront("L", -1.f);
  addFront("R",  1.f);

  while(src.nodes.size() < totalBones) {
    asset::ModelHierarchyNode extra{};
    extra.parent_index = spine2;
    extra.name         = "TAIL_OR_EXTRA_" + std::to_string(src.nodes.size());
    extra.transform    = toAssetMat4(makeOffset(0.f, 0.f, -5.f));
    src.nodes.push_back(std::move(extra));
    }

  src.bbox.min       = {-40.f, 0.f, -70.f};
  src.bbox.max       = { 40.f, 105.f, 70.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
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
  map("Hips",         "BIP01 PELVIS");
  map("Spine1",       "BIP01 SPINE");
  map("Spine2",       "BIP01 SPINE1");
  map("Chest",        "BIP01 SPINE2");
  map("Neck1",        "BIP01 NECK");
  map("Head",         "BIP01 HEAD");
  map("LeftShoulder", "BIP01 L CLAVICLE");
  map("LeftArm",      "BIP01 L UPPERARM");
  map("LeftForeArm",  "BIP01 L FOREARM");
  map("LeftHand",     "BIP01 L HAND");
  map("RightShoulder","BIP01 R CLAVICLE");
  map("RightArm",     "BIP01 R UPPERARM");
  map("RightForeArm", "BIP01 R FOREARM");
  map("RightHand",    "BIP01 R HAND");
  map("LeftLeg",      "BIP01 L THIGH");
  map("LeftShin",     "BIP01 L CALF");
  map("LeftFoot",     "BIP01 L FOOT");
  map("LeftToeBase",  "BIP01 L TOE0");
  map("RightLeg",     "BIP01 R THIGH");
  map("RightShin",    "BIP01 R CALF");
  map("RightFoot",    "BIP01 R FOOT");
  map("RightToeBase", "BIP01 R TOE0");
  return spec;
  }

Animation::Sequence makeWalkSequence(const Skeleton& skel) {
  Animation::Sequence seq{};
  seq.name    = "S_BOWWALKL";
  seq.animCls = Animation::Loop;
  seq.data    = std::make_shared<Animation::AnimData>();
  auto& d     = *seq.data;
  d.numFrames = 9;
  d.fpsRate   = 8.f;
  d.moveTr    = {0.f, 0.f, 100.f};
  d.hasMoveTr = true;

  const size_t n         = skel.nodes.size();
  const size_t rootIdx   = skel.findNode("BIP01");
  const size_t lThighIdx = skel.findNode("BIP01 L THIGH");
  const size_t rThighIdx = skel.findNode("BIP01 R THIGH");
  const size_t lCalfIdx  = skel.findNode("BIP01 L CALF");
  const size_t rCalfIdx  = skel.findNode("BIP01 R CALF");

  d.nodeIndex.reserve(n);
  for(size_t b = 0; b < n; ++b)
    d.nodeIndex.push_back(uint32_t(b));

  for(size_t f = 0; f < d.numFrames; ++f) {
    const float angle = 2.f * kPi * float(f) / float(d.numFrames - 1);
    for(size_t b = 0; b < n; ++b) {
      asset::AnimationSample sample{};
      sample.position = {skel.nodes[b].tr.at(3, 0), skel.nodes[b].tr.at(3, 1), skel.nodes[b].tr.at(3, 2)};
      float bend = 0.f;
      if(b == lThighIdx || b == rThighIdx)
        bend = 0.24f * std::sin(angle + (b == rThighIdx ? kPi : 0.f));
      if(b == lCalfIdx || b == rCalfIdx)
        bend = -0.18f * std::max(0.f, std::sin(angle + (b == rCalfIdx ? kPi : 0.f)));
      sample.rotation = {std::cos(bend * 0.5f), std::sin(bend * 0.5f), 0.f, 0.f};
      if(b == rootIdx)
        sample.position.y -= 2.f * (1.f - std::cos(2.f * angle));
      d.samples.push_back(sample);
      }
    if(f + 1 < d.numFrames)
      d.tr.push_back({0.f, 0.f, 100.f * float(f) / float(d.numFrames - 1)});
    }
  return seq;
  }

FootIk::Input makeUnevenInput(bool quadruped, float floorY, float crouch, uint64_t dt, bool enable = true) {
  FootIk::Input in{};
  in.enable    = enable;
  in.floorY    = floorY;
  in.crouch    = quadruped ? 0.f : crouch;
  in.dt        = dt;
  in.ground[0] = {true, floorY - 14.f, { 0.14f, 0.98f,  0.09f}, true,  floorY - 10.f, -1.f};
  in.ground[1] = {true, floorY + 5.f,  {-0.10f, 0.99f,  0.06f}, false, 0.f,           -1.f};
  if(quadruped) {
    in.ground[2] = {true, floorY + 11.f, {0.12f, 0.98f, -0.08f}, false, 0.f, -1.f};
    in.ground[3] = {true, floorY - 3.f,  {-0.08f, 0.99f, 0.04f}, false, 0.f, -1.f};
    }
  return in;
  }

void primeFootIkCache(const Skeleton* sk) {
  if(sk == nullptr)
    return;
  FootIk primer;
  primer.setSkeleton(sk);
  require(!primer.hasDebugStateAllocated(), "priming FootIk::Rig cache must not allocate DebugState");
  }

// ============================================================================
// 1. Layout & Footprint
// ============================================================================

void testLayoutAndFootprint() {
  const size_t baselineBytes = sizeof(BaselineInlineFootIk);
  const size_t footIkBytes   = sizeof(FootIk);
  const size_t savedBytes    = (baselineBytes > footIkBytes) ? (baselineBytes - footIkBytes) : 0;

  std::printf("FootIk lazy DebugState footprint: sizeof(BaselineInlineFootIk)=%zu B -> sizeof(FootIk)=%zu B "
              "(saved %zu B) | sizeof(Pose)=%zu B | sizeof(XsomaPose)=%zu B\n",
              baselineBytes, footIkBytes, savedBytes, sizeof(Pose), sizeof(XsomaPose));

  require(footIkBytes <= 528, "sizeof(FootIk) must be <= 528 B after lazy DebugState extraction");
  require(baselineBytes > footIkBytes && savedBytes >= 440,
          "FootIk must save >= 440 B compared to BaselineInlineFootIk");
  require(sizeof(Pose) < 2048, "sizeof(Pose) must be < 2048 B after lazy FootIk::DebugState extraction");
  require(sizeof(XsomaPose) > 0, "sizeof(XsomaPose) must remain valid");

  FootIk fDefault;
  require(!fDefault.hasDebugStateAllocated(), "default-constructed FootIk must not allocate DebugState");
  }

// ============================================================================
// 2. Normal Gameplay 0-Alloc Invariants (probing == false, logLevel == 0)
// ============================================================================

void testNormalGameplayZeroAlloc() {
  const ProbingGuard  pg(false);
  const LogLevelGuard lg(0);

  const Skeleton skel45   = makeHumanoidSkeleton(45, "FOOTIK_DBG_NORM_45.MDS", true);
  const Skeleton skelQ    = makeQuadrupedSkeleton(42, "FOOTIK_DBG_NORM_Q42.MDS");
  const Skeleton skel110  = Skeleton(buildXSomaHierarchy(), nullptr, "FOOTIK_DBG_NORM_SOMA110.MDH");
  const Skeleton skelBad  = makeHumanoidSkeleton(24, "FOOTIK_DBG_NORM_BAD.MDS", false);
  const Skeleton humBase  = makeHumanoidSkeleton(45, "FOOTIK_DBG_NORM_HUM_SHADOW.MDS", true);

  primeFootIkCache(&skel45);
  primeFootIkCache(&skelQ);
  primeFootIkCache(&skel110);
  primeFootIkCache(&skelBad);
  require(skelBad.footIkRigCache().cachedBytes() == 0,
          "incompatible skeleton must leave FootIk::Rig cache empty");

  struct RigCase final {
    const char*     label;
    const Skeleton* skel;
    bool            quad;
    bool            expectValid;
    };

  const std::array<RigCase, 5> cases{{
    {"humanoid_45",  &skel45,  false, true},
    {"quadruped_42", &skelQ,   true,  true},
    {"xsoma_110",    &skel110, false, true},
    {"incompatible", &skelBad, false, false},
    {"nullptr",      nullptr,  false, false},
    }};

  for(const auto& rc : cases) {
    const size_t nBones = (rc.skel != nullptr) ? rc.skel->tr.size() : 0;
    const FootIk::Input inActive  = makeUnevenInput(rc.quad, 0.f, 8.f, 33, true);
    const FootIk::Input inFadeOut = makeUnevenInput(rc.quad, 0.f, 0.f, 300, false);
    FootIk::Input inHardOff       = inActive;
    inHardOff.hardOff             = true;

    // 1) FootIk default ctor, warm setSkeleton, capture, update (fade-in, active, hardOff, fade-out),
    //    apply (weight>0, weight==0, bodyOffset!=0, captureAnkles=false/true), debugLog, probe, copy/move -> 0 allocs
    {
      FootIk f;
      FootIk fCopyDst;
      fCopyDst.setSkeleton(rc.skel);
      std::vector<Tempest::Matrix4x4> tr = (rc.skel != nullptr) ? rc.skel->tr : std::vector<Tempest::Matrix4x4>{};

      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        FootIk fTmp;
        require(!fTmp.hasDebugStateAllocated(), rc.label);
        f.setSkeleton(rc.skel);
        require(f.isValid() == rc.expectValid && !f.hasDebugStateAllocated(), rc.label);

        if(nBones > 0) {
          f.capture(tr.data(), tr.size());
          (void)f.update(inActive); // fade-in (prevW == 0)
          f.apply(tr.data(), tr.size(), 0.f);
          for(int step = 0; step < 5; ++step) {
            tr = rc.skel->tr;
            f.capture(tr.data(), tr.size());
            (void)f.update(inActive); // steady active (prevW > 0)
            f.apply(tr.data(), tr.size(), 0.f, Tempest::Vec3{1.f, -2.f, 0.5f});
            f.debugLog("npc_normal", inActive, false);
            f.debugLog("npc_normal", inActive, true);
            FootIk::Probe p{};
            f.probe(p, inActive);
            }
          (void)f.update(inHardOff);
          tr = rc.skel->tr;
          f.apply(tr.data(), tr.size(), 0.f);
          f.apply(tr.data(), tr.size(), 0.f, Tempest::Vec3{0.f, 2.f, 0.f});
          f.setCaptureAnkles(false);
          f.apply(tr.data(), tr.size(), 0.f);
          f.setCaptureAnkles(true);
          (void)f.update(inFadeOut);
          } else {
          (void)f.update(inActive);
          f.apply(nullptr, 0, 0.f);
          f.debugLog("null_normal", inActive, true);
          FootIk::Probe p{};
          f.probe(p, inActive);
          }

        FootIk fCopied(f);
        fCopyDst = f;
        FootIk fMoved(std::move(fCopied));
        FootIk fMoveDst;
        fMoveDst = std::move(fMoved);
        require(!f.hasDebugStateAllocated() && !fCopyDst.hasDebugStateAllocated() &&
                !fMoveDst.hasDebugStateAllocated(),
                "normal gameplay FootIk copy/move must keep DebugState unallocated");
        doNotOptimize(fMoveDst);
      }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0,
                "normal gameplay FootIk lifecycle/update/apply/copy/move must perform 0 heap allocs");
    }

    // 2) Pose normal gameplay (prepareFootIkCapture, updateFootIk, flushSkeleton, copy assign, move, OriginReplay) -> 0 allocs
    {
      Pose p;
      Pose pCopyDst;
      Pose pMoveAssign;
      p.setSkeleton(rc.skel);
      pCopyDst.setSkeleton(rc.skel);
      p.setObjectMatrix(makeOffset(120.f, 0.f, -80.f), true);
      // Warm lazy GroundIkState once outside the counter; this block verifies 0 DebugState allocs in normal gameplay.
      (void)p.ensureFootIk();
      (void)pCopyDst.ensureFootIk();

      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        p.beginSkeletonBatch();
        p.setObjectMatrix(makeOffset(125.f, 0.f, -82.f), false);
        p.update(1016, true);
        p.prepareFootIkCapture();
        (void)p.updateFootIk(inActive);
        p.endSkeletonBatch();

        p.prepareFootIkCapture();
        (void)p.updateFootIk(inActive);
        p.flushSkeleton();

        (void)p.updateFootIk(inHardOff);
        p.flushSkeleton();
        (void)p.updateFootIk(inFadeOut);
        p.flushSkeleton();

        pCopyDst = p;
        Pose pMoved(std::move(pCopyDst));
        pMoveAssign = std::move(pMoved);
        require(!p.footIk().hasDebugStateAllocated() && !pMoveAssign.footIk().hasDebugStateAllocated(),
                "normal gameplay Pose must keep FootIk DebugState unallocated");
        doNotOptimize(pMoveAssign);
      }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0,
                "normal gameplay Pose FootIk/copy/move sequence must perform 0 heap allocs");
    }

    // 3) Pose OriginReplay path under normal gameplay -> 0 steady-state allocs, !hasDebugStateAllocated()
    if(rc.skel != nullptr && rc.skel->nodes.size() >= 3) {
      Pose pRag;
      pRag.setSkeleton(rc.skel);
      pRag.setObjectMatrix(makeOffset(1200.f, 0.f, -800.f), true);
      pRag.update(1000, true);
      std::vector<Tempest::Matrix4x4> phys(pRag.boneCount(), Tempest::Matrix4x4::mkIdentity());
      for(size_t b = 0; b < phys.size(); ++b)
        phys[b] = pRag.bone(b);
      require(pRag.setRagdollPose(rc.skel, phys, {0, 1}), "OriginReplay test ragdoll must set");
      // Warmup 2 frames so originScratch, doneScratch, and ping-pong world buffers reach steady capacity
      pRag.update(1016, true);
      pRag.update(1032, true);
      pRag.updateFootIk(inActive);

      uint64_t ragAllocs = 0, ragBytes = 0;
      {
        ScopedAllocCounter c(ragAllocs, ragBytes);
        pRag.update(1048, true);
        (void)pRag.updateFootIk(inActive);
        pRag.update(1064, true);
      }
      if(kCanCountAllocs)
        require(ragAllocs == 0 && ragBytes == 0,
                "steady-state OriginReplay Pose update/FootIk under normal gameplay must do 0 allocs");
      require(!pRag.footIk().hasDebugStateAllocated(),
              "OriginReplay under normal gameplay must keep DebugState unallocated");
      pRag.clearRagdollPose(false);
      pRag.update(1080, true);
      require(!pRag.footIk().hasDebugStateAllocated(),
              "clearing OriginReplay under normal gameplay must keep DebugState unallocated");
      }
    }

  // 4) XsomaPose (110-bone X-SOMA RenderRig) under normal gameplay -> 0 allocs
  {
    const auto xh   = buildXSomaHierarchy();
    const auto hh   = humBase.nodes;
    asset::ModelHierarchy humSrc{};
    humSrc.nodes.reserve(hh.size());
    for(const auto& node : hh) {
      asset::ModelHierarchyNode hn{};
      hn.name         = node.name;
      hn.parent_index = (node.parent < hh.size()) ? int16_t(node.parent) : int16_t(-1);
      hn.transform    = toAssetMat4(node.tr);
      humSrc.nodes.push_back(std::move(hn));
      }
    const auto spec = buildSyntheticXSomaRigSpec();
    auto renderRig  = RenderRig::build(spec, xh, humSrc);
    require(renderRig != nullptr, "synthetic X-SOMA RenderRig must build");
    primeFootIkCache(&renderRig->skeleton());

    auto xp = std::make_unique<XsomaPose>();
    xp->bind(renderRig.get(), &humBase);
    require(xp->isBound() && xp->isFootIkValid() && !xp->hasGroundIkAllocated() &&
            !xp->footIk().hasDebugStateAllocated(),
            "XsomaPose bind must leave FootIk valid and GroundIkState/DebugState unallocated");

    const Tempest::Matrix4x4 worldPos = makeOffset(500.f, 0.f, -200.f);
    std::vector<Tempest::Matrix4x4> seedPal(renderRig->bones(), Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < seedPal.size(); ++i)
      seedPal[i] = worldPos * renderRig->skeleton().tr[i];
    xp->beginFromWorldPalette(worldPos, seedPal.data(), seedPal.size(), 1000);

    std::array<asset::AnimationSample, XsomaPose::MaxBones> samples{};
    for(size_t i = 0; i < xp->boneCount(); ++i)
      samples[i] = xp->baseSamples()[i];

    const FootIk::Input xIn = makeUnevenInput(false, 0.f, 4.f, 16, true);
    // Warmup 1 frame so AnimBlend::pend reaches steady capacity before ScopedAllocCounter
    xp->evaluateClipSamples(samples.data(), xp->boneCount(), false, uint64_t(1016), worldPos);
    xp->prepareFootIkCapture();
    (void)xp->updateFootIk(xIn, false);
    xp->flushSkeleton();

    uint64_t xAllocs = 0, xBytes = 0;
    {
      ScopedAllocCounter c(xAllocs, xBytes);
      for(int step = 0; step < 8; ++step) {
        xp->evaluateClipSamples(samples.data(), xp->boneCount(), false, uint64_t(1032 + step * 16), worldPos);
        xp->prepareFootIkCapture();
        (void)xp->updateFootIk(xIn, false);
        xp->flushSkeleton();
        }
      xp->bind(nullptr, nullptr);
      require(!xp->footIk().hasDebugStateAllocated(),
              "XsomaPose unbind must keep DebugState unallocated");
    }
    if(kCanCountAllocs)
      require(xAllocs == 0 && xBytes == 0,
              "normal gameplay XsomaPose FootIk cycle and unbind must perform 0 heap allocs");
  }
  }

// ============================================================================
// 3. Probing & Logging Lazy Allocation, Reuse (20 frames) & Clean Reset
// ============================================================================

void testLazyAllocReuseAndReset() {
  const Skeleton skel45  = makeHumanoidSkeleton(45, "FOOTIK_DBG_LAZY_45.MDS", true);
  const Skeleton skelQ   = makeQuadrupedSkeleton(42, "FOOTIK_DBG_LAZY_Q42.MDS");
  const Skeleton skel110 = Skeleton(buildXSomaHierarchy(), nullptr, "FOOTIK_DBG_LAZY_SOMA110.MDH");
  const Skeleton skelBad = makeHumanoidSkeleton(24, "FOOTIK_DBG_LAZY_BAD.MDS", false);

  primeFootIkCache(&skel45);
  primeFootIkCache(&skelQ);
  primeFootIkCache(&skel110);

  // A) probing == true, logLevel == 0
  for(const Skeleton* sk : {&skel45, &skelQ, &skel110}) {
    const ProbingGuard  pg(true);
    const LogLevelGuard lg(0);
    const bool quad = (sk == &skelQ);
    const FootIk::Input in = makeUnevenInput(quad, 0.f, 6.f, 33, true);

    FootIk f;
    {
      uint64_t bindAllocs = 0, bindBytes = 0;
      {
        ScopedAllocCounter c(bindAllocs, bindBytes);
        f.setSkeleton(sk);
      }
      if(kCanCountAllocs)
        require(bindAllocs == 0 && bindBytes == 0,
                "setSkeleton under probing==true must perform 0 heap allocs");
      require(!f.hasDebugStateAllocated(), "setSkeleton under probing==true must not allocate DebugState");
    }

    // const probe() before apply() must do 0 allocs and populate hot fields while defaulting cold fields
    {
      FootIk::Probe pPre{};
      uint64_t probeAllocs = 0, probeBytes = 0;
      {
        ScopedAllocCounter c(probeAllocs, probeBytes);
        f.probe(pPre, in);
      }
      if(kCanCountAllocs)
        require(probeAllocs == 0 && probeBytes == 0, "pre-apply probe() must perform 0 heap allocs");
      require(!f.hasDebugStateAllocated(), "pre-apply probe() must keep DebugState unallocated");
      require(pPre.valid && pPre.numLegs == (quad ? 4 : 2) && pPre.badBones == 0 &&
              pPre.target == 0.f && pPre.limit == 0.f &&
              pPre.leg[0].kneeDev == 0.f && pPre.leg[0].tilt == 0.f,
              "pre-apply probe() must report default cold debug fields");
    }

    // First apply() allocates DebugState exactly once
    auto tr = sk->tr;
    f.capture(tr.data(), tr.size());
    (void)f.update(in); // fade-in (prevW == 0)
    {
      uint64_t firstAllocs = 0, firstBytes = 0;
      {
        ScopedAllocCounter c(firstAllocs, firstBytes);
        f.apply(tr.data(), tr.size(), 0.f);
      }
      require(f.hasDebugStateAllocated(), "first apply() under probing==true must allocate DebugState");
      if(kCanCountAllocs)
        require(firstAllocs == 1 && firstBytes >= 440 && firstBytes <= 560,
                "first apply() under probing==true must perform exactly 1 DebugState alloc (~480 B)");
    }
    const void* const steadyPtr = FootIkDebugLazyContract::debugPtr(f);
    require(steadyPtr != nullptr, "allocated DebugState pointer must be non-null");

    // 20 subsequent frames of update + capture + apply + probe -> 0 allocs, exact pointer reuse
    {
      uint64_t repAllocs = 0, repBytes = 0;
      {
        ScopedAllocCounter c(repAllocs, repBytes);
        for(int frame = 0; frame < 20; ++frame) {
          tr = sk->tr;
          f.capture(tr.data(), tr.size());
          (void)f.update(in);
          tr = sk->tr;
          f.apply(tr.data(), tr.size(), 0.f);
          FootIk::Probe p{};
          f.probe(p, in);
          f.debugLog("probe_only", in, true); // logLevel == 0 -> no-op, 0 allocs
          require(FootIkDebugLazyContract::debugPtr(f) == steadyPtr,
                  "steady-state probing must reuse exact DebugState allocation");
          }
      }
      if(kCanCountAllocs)
        require(repAllocs == 0 && repBytes == 0,
                "20 steady-state frames under probing==true must perform 0 heap allocs");
    }

    // weight == 0 under probing==true preserves dbgAnim/dbgFinal and zeroes kneeDev/tilt/roll/yaw with 0 allocs
    {
      FootIk::Input inHard = in;
      inHard.hardOff = true;
      uint64_t zeroAllocs = 0, zeroBytes = 0;
      {
        ScopedAllocCounter c(zeroAllocs, zeroBytes);
        (void)f.update(inHard);
        tr = sk->tr;
        f.apply(tr.data(), tr.size(), 0.f);
      }
      if(kCanCountAllocs)
        require(zeroAllocs == 0 && zeroBytes == 0,
                "weight==0 apply() under probing==true must perform 0 heap allocs");
      require(f.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(f) == steadyPtr,
              "weight==0 under probing==true must retain DebugState");
      FootIk::Probe pZero{};
      f.probe(pZero, inHard);
      require(pZero.weight == 0.f && pZero.leg[0].kneeDev == 0.f && pZero.leg[0].tilt == 0.f &&
              pZero.leg[0].roll == 0.f && pZero.leg[0].yaw == 0.f &&
              !vec3Exact(pZero.leg[0].anim[2], Tempest::Vec3{}) &&
              vec3Exact(pZero.leg[0].final[2], pZero.leg[0].anim[2]),
              "weight==0 under probing==true must preserve dbgAnim/dbgFinal and zero solver angles");
    }
    }

  // Also verify update() with prevW > 0 allocates DebugState on first use when probing transitions false -> true
  {
    const LogLevelGuard lg(0);
    FootIk f;
    f.setSkeleton(&skel45);
    const FootIk::Input in = makeUnevenInput(false, 0.f, 4.f, 33, true);
    {
      const ProbingGuard pgOff(false);
      f.capture(skel45.tr.data(), skel45.tr.size());
      (void)f.update(in); // fade-in (weight > 0)
      require(!f.hasDebugStateAllocated(), "fade-in under probing==false must keep DebugState null");
    }
    {
      const ProbingGuard pgOn(true);
      uint64_t upAllocs = 0, upBytes = 0;
      {
        ScopedAllocCounter c(upAllocs, upBytes);
        (void)f.update(in); // prevW > 0 -> allocates DebugState to store dbgTarget/dbgLimit
      }
      require(f.hasDebugStateAllocated(), "update(prevW>0) under probing==true must allocate DebugState");
      if(kCanCountAllocs)
        require(upAllocs == 1 && upBytes >= 440 && upBytes <= 560,
                "update(prevW>0) under probing==true must perform exactly 1 DebugState alloc");
    }
  }

  // B) probing == false, logLevel == 1
  {
    const ProbingGuard  pg(false);
    const LogLevelGuard lg(1);
    LogCapture          cap;
    const LogCallbackGuard lcg(cap);

    const FootIk::Input in = makeUnevenInput(false, 0.f, 6.f, 600, true);
    FootIk f;
    f.setSkeleton(&skel45);
    auto tr = skel45.tr;

    // update() + apply() under logLevel == 1 must perform 0 allocs and leave DebugState null
    {
      uint64_t upApplyAllocs = 0, upApplyBytes = 0;
      {
        ScopedAllocCounter c(upApplyAllocs, upApplyBytes);
        for(int step = 0; step < 3; ++step) {
          tr = skel45.tr;
          f.capture(tr.data(), tr.size());
          (void)f.update(in);
          f.apply(tr.data(), tr.size(), 0.f);
          }
      }
      if(kCanCountAllocs)
        require(upApplyAllocs == 0 && upApplyBytes == 0,
                "update/apply under logLevel==1 must perform 0 heap allocs");
      require(!f.hasDebugStateAllocated(), "update/apply under logLevel==1 must not allocate DebugState");
    }

    // First debugLog() allocates DebugState once
    {
      uint64_t logFirstAllocs = 0, logFirstBytes = 0;
      {
        ScopedAllocCounter c(logFirstAllocs, logFirstBytes);
        f.debugLog("npc_slope", in, false);
      }
      require(f.hasDebugStateAllocated(), "first debugLog under logLevel==1 must allocate DebugState");
      if(kCanCountAllocs)
        require(logFirstAllocs == 1 && logFirstBytes >= 440 && logFirstBytes <= 560,
                "first debugLog under logLevel==1 must perform exactly 1 DebugState alloc");
    }
    const void* const logPtr1 = FootIkDebugLazyContract::debugPtr(f);

    // Subsequent debugLog() calls (including crossing 1000 ms logTimer) + update/apply -> 0 allocs, exact pointer reuse
    {
      cap.reset();
      uint64_t logSteadyAllocs = 0, logSteadyBytes = 0;
      {
        ScopedAllocCounter c(logSteadyAllocs, logSteadyBytes);
        for(int tick = 0; tick < 10; ++tick) {
          tr = skel45.tr;
          f.capture(tr.data(), tr.size());
          (void)f.update(in);
          f.apply(tr.data(), tr.size(), 0.f);
          f.debugLog("npc_slope", in, false);
          require(FootIkDebugLazyContract::debugPtr(f) == logPtr1,
                  "logLevel==1 must reuse single DebugState allocation");
          }
      }
      if(kCanCountAllocs)
        require(logSteadyAllocs == 0 && logSteadyBytes == 0,
                "steady-state logLevel==1 update/apply/debugLog must perform 0 heap allocs");
      require(cap.view().find("[footik] npc_slope ") != std::string_view::npos,
              "logLevel==1 debugLog must emit formatted output when crossing 1000 ms");
    }

    // weight==0 apply under logLevel==1 preserves DebugState (logTime/logTimer) with 0 allocs
    {
      FootIk::Input inHard = in;
      inHard.hardOff = true;
      (void)f.update(inHard);
      tr = skel45.tr;
      f.apply(tr.data(), tr.size(), 0.f);
      require(f.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(f) == logPtr1,
              "logLevel==1 must retain DebugState across weight==0 apply");
    }
  }

  // C) probing == false, logLevel == 2
  {
    const ProbingGuard  pg(false);
    const LogLevelGuard lg(2);
    LogCapture          cap;
    const LogCallbackGuard lcg(cap);

    const FootIk::Input in = makeUnevenInput(false, 0.f, 8.f, 33, true);
    FootIk f;
    f.setSkeleton(&skel45);
    auto tr = skel45.tr;
    f.capture(tr.data(), tr.size());
    (void)f.update(in);

    {
      uint64_t firstAllocs = 0, firstBytes = 0;
      {
        ScopedAllocCounter c(firstAllocs, firstBytes);
        f.apply(tr.data(), tr.size(), 0.f);
      }
      require(f.hasDebugStateAllocated(), "first apply() under logLevel==2 must allocate DebugState");
      if(kCanCountAllocs)
        require(firstAllocs == 1 && firstBytes >= 440 && firstBytes <= 560,
                "first apply() under logLevel==2 must perform exactly 1 DebugState alloc");
    }
    const void* const logPtr2 = FootIkDebugLazyContract::debugPtr(f);

    {
      cap.reset();
      uint64_t repAllocs = 0, repBytes = 0;
      {
        ScopedAllocCounter c(repAllocs, repBytes);
        for(int frame = 0; frame < 20; ++frame) {
          tr = skel45.tr;
          f.capture(tr.data(), tr.size());
          (void)f.update(in);
          f.apply(tr.data(), tr.size(), 0.f);
          f.debugLog("hero", in, true);
          require(FootIkDebugLazyContract::debugPtr(f) == logPtr2,
                  "logLevel==2 must reuse single DebugState allocation across 20 frames");
          }
      }
      if(kCanCountAllocs)
        require(repAllocs == 0 && repBytes == 0,
                "20 steady-state frames under logLevel==2 must perform 0 heap allocs");
      require(cap.view().find("[footik] t=") != std::string_view::npos,
              "logLevel==2 verbose debugLog must emit formatted output");
    }
  }

  // D) Clean reset tests: setSkeleton(same / other / bad / nullptr) and weight <= 0 when !probing && logLevel <= 0
  {
    auto allocateActiveDebug = [&](FootIk& f, const Skeleton& sk) {
      const ProbingGuard  pg(true);
      const LogLevelGuard lg(0);
      f.setSkeleton(&sk);
      auto tr = sk.tr;
      const FootIk::Input in = makeUnevenInput(&sk == &skelQ, 0.f, 5.f, 33, true);
      f.capture(tr.data(), tr.size());
      (void)f.update(in);
      f.apply(tr.data(), tr.size(), 0.f);
      require(f.hasDebugStateAllocated(), "fixture must hold allocated DebugState");
      };

    // 1. setSkeleton resets DebugState with 0 allocs even while probing==true
    {
      const ProbingGuard  pg(true);
      const LogLevelGuard lg(0);
      FootIk f;

      allocateActiveDebug(f, skel45);
      {
        uint64_t a = 0, b = 0;
        {
          ScopedAllocCounter c(a, b);
          f.setSkeleton(&skel45); // same
        }
        if(kCanCountAllocs)
          require(a == 0 && b == 0, "setSkeleton(same) resetting DebugState must do 0 allocs");
        require(!f.hasDebugStateAllocated(), "setSkeleton(same) must reset DebugState");
      }

      allocateActiveDebug(f, skel45);
      {
        uint64_t a = 0, b = 0;
        {
          ScopedAllocCounter c(a, b);
          f.setSkeleton(&skelQ); // different cached
        }
        if(kCanCountAllocs)
          require(a == 0 && b == 0, "setSkeleton(other) resetting DebugState must do 0 allocs");
        require(!f.hasDebugStateAllocated(), "setSkeleton(other) must reset DebugState");
      }

      allocateActiveDebug(f, skelQ);
      {
        uint64_t a = 0, b = 0;
        {
          ScopedAllocCounter c(a, b);
          f.setSkeleton(&skelBad); // incompatible
        }
        if(kCanCountAllocs)
          require(a == 0 && b == 0, "setSkeleton(incompatible) resetting DebugState must do 0 allocs");
        require(!f.hasDebugStateAllocated(), "setSkeleton(incompatible) must reset DebugState");
      }

      allocateActiveDebug(f, skel45);
      {
        uint64_t a = 0, b = 0;
        {
          ScopedAllocCounter c(a, b);
          f.setSkeleton(nullptr);
        }
        if(kCanCountAllocs)
          require(a == 0 && b == 0, "setSkeleton(nullptr) resetting DebugState must do 0 allocs");
        require(!f.hasDebugStateAllocated(), "setSkeleton(nullptr) must reset DebugState");
      }
    }

    // 2. weight <= 0 reset in update() and apply() when !probing && logLevel <= 0
    {
      FootIk f;
      allocateActiveDebug(f, skel45);
      {
        const ProbingGuard  pg(false);
        const LogLevelGuard lg(0);
        FootIk::Input inHard = makeUnevenInput(false, 0.f, 0.f, 33, true);
        inHard.hardOff = true;
        uint64_t a = 0, b = 0;
        {
          ScopedAllocCounter c(a, b);
          (void)f.update(inHard);
        }
        if(kCanCountAllocs)
          require(a == 0 && b == 0, "update() hardOff reset must do 0 allocs");
        require(!f.hasDebugStateAllocated(),
                "update() dropping weight to 0 under !probing && logLevel<=0 must free DebugState");
      }

      // Reset via apply() when weight == 0 and bodyOffset == 0 (both captureAnkles=true and false)
      for(const bool capAnkles : {true, false}) {
        allocateActiveDebug(f, skel45);
        // Set weight=0 while probing==true so DebugState stays alive into apply()
        {
          const ProbingGuard  pg(true);
          const LogLevelGuard lg(0);
          FootIk::Input inHard = makeUnevenInput(false, 0.f, 0.f, 33, true);
          inHard.hardOff = true;
          (void)f.update(inHard);
          require(f.hasDebugStateAllocated(), "DebugState must stay alive under probing==true before apply reset test");
        }
        {
          const ProbingGuard  pg(false);
          const LogLevelGuard lg(0);
          f.setCaptureAnkles(capAnkles);
          auto tr = skel45.tr;
          uint64_t a = 0, b = 0;
          {
            ScopedAllocCounter c(a, b);
            f.apply(tr.data(), tr.size(), 0.f, Tempest::Vec3{});
          }
          if(kCanCountAllocs)
            require(a == 0 && b == 0, "apply() weight==0 reset must do 0 allocs");
          require(!f.hasDebugStateAllocated(),
                  "apply() with weight==0, bodyOffset==0, !probing, logLevel<=0 must free DebugState");
        }
        }
    }
  }
  }

// ============================================================================
// 4. Copy/Move Isolation & Target-Buffer Reuse
// ============================================================================

void testCopyMoveIsolationAndReuse() {
  const ProbingGuard  pg(true);
  const LogLevelGuard lg(0);

  const Skeleton skel45 = makeHumanoidSkeleton(45, "FOOTIK_DBG_COPY_45.MDS", true);
  primeFootIkCache(&skel45);

  const FootIk::Input inA = makeUnevenInput(false, 0.f, 8.f, 1000, true);
  FootIk::Input inB       = makeUnevenInput(false, 0.f, 22.f, 1000, true);
  inB.ground[0].y         = 8.f;
  inB.ground[1].y         = -12.f;

  FootIk src;
  src.setSkeleton(&skel45);
  auto trSrc = skel45.tr;
  src.capture(trSrc.data(), trSrc.size());
  (void)src.update(inA);
  src.apply(trSrc.data(), trSrc.size(), 0.f);
  require(src.hasDebugStateAllocated(), "src must have DebugState allocated");
  const void* const srcPtr = FootIkDebugLazyContract::debugPtr(src);

  // 1) Active copy ctor allocates independent DebugState
  FootIk copyCtor(src);
  require(copyCtor.hasDebugStateAllocated(), "copy-constructed FootIk must own DebugState");
  require(FootIkDebugLazyContract::debugPtr(copyCtor) != srcPtr,
          "copy-constructed FootIk must have distinct DebugState buffer");
  FootIk::Probe pSrcBefore{}, pCopyInit{};
  src.probe(pSrcBefore, inA);
  copyCtor.probe(pCopyInit, inA);
  require(probesExact(pSrcBefore, pCopyInit), "copy-constructed FootIk must match source Probe bit-for-bit");

  // Mutating copyCtor isolates src
  auto trCopy = skel45.tr;
  copyCtor.capture(trCopy.data(), trCopy.size());
  (void)copyCtor.update(inB);
  copyCtor.apply(trCopy.data(), trCopy.size(), 0.f);
  FootIk::Probe pSrcAfter{}, pCopyAfter{};
  src.probe(pSrcAfter, inA);
  copyCtor.probe(pCopyAfter, inB);
  require(probesExact(pSrcBefore, pSrcAfter), "mutating copied FootIk must not affect source DebugState");
  require(pCopyAfter.crouch != pSrcAfter.crouch && pCopyAfter.pelvis != pSrcAfter.pelvis,
          "mutated copied FootIk must diverge");

  // 2) Copy-assign onto already-allocated dst reuses dst's DebugState buffer with 0 allocs
  FootIk dst;
  dst.setSkeleton(&skel45);
  auto trDst = skel45.tr;
  dst.capture(trDst.data(), trDst.size());
  (void)dst.update(inB);
  dst.apply(trDst.data(), trDst.size(), 0.f);
  require(dst.hasDebugStateAllocated(), "dst must hold pre-allocated DebugState");
  const void* const dstPtrBefore = FootIkDebugLazyContract::debugPtr(dst);

  {
    uint64_t reuseAllocs = 0, reuseBytes = 0;
    {
      ScopedAllocCounter c(reuseAllocs, reuseBytes);
      dst = src;
    }
    if(kCanCountAllocs)
      require(reuseAllocs == 0 && reuseBytes == 0,
              "copy-assign onto already-allocated FootIk must reuse DebugState with 0 allocs");
    require(dst.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(dst) == dstPtrBefore,
            "copy-assign must reuse exact target DebugState buffer pointer");
    FootIk::Probe pDst{};
    dst.probe(pDst, inA);
    require(probesExact(pDst, pSrcBefore), "reused copy-assign FootIk must match source Probe bit-for-bit");

    // Self-assign
    FootIk* dstAlias = &dst;
    uint64_t selfAllocs = 0, selfBytes = 0;
    {
      ScopedAllocCounter c(selfAllocs, selfBytes);
      dst = *dstAlias;
    }
    if(kCanCountAllocs)
      require(selfAllocs == 0 && selfBytes == 0, "self copy-assign must do 0 allocs");
    require(FootIkDebugLazyContract::debugPtr(dst) == dstPtrBefore,
            "self copy-assign must preserve DebugState pointer");
  }

  // 3) Idle-to-active copy-assign frees target DebugState with 0 allocs
  {
    FootIk idleSrc;
    idleSrc.setSkeleton(&skel45);
    require(!idleSrc.hasDebugStateAllocated(), "idleSrc must not hold DebugState");

    uint64_t freeAllocs = 0, freeBytes = 0;
    {
      ScopedAllocCounter c(freeAllocs, freeBytes);
      dst = idleSrc;
    }
    if(kCanCountAllocs)
      require(freeAllocs == 0 && freeBytes == 0,
              "idle-to-active copy-assign must free DebugState with 0 allocs");
    require(!dst.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(dst) == nullptr,
            "idle-to-active copy-assign must clear dst DebugState");
  }

  // 4) Move ctor & move assign transfer DebugState pointer with 0 allocs and null moved-from
  {
    const void* const movedPtr = FootIkDebugLazyContract::debugPtr(copyCtor);
    require(movedPtr != nullptr, "copyCtor must own DebugState before move");

    FootIk m2;
    uint64_t moveAllocs = 0, moveBytes = 0;
    {
      ScopedAllocCounter c(moveAllocs, moveBytes);
      FootIk m1(std::move(copyCtor));
      require(m1.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(m1) == movedPtr,
              "move ctor must transfer DebugState pointer");
      require(!copyCtor.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(copyCtor) == nullptr,
              "move-constructed-from FootIk must clear DebugState");
      m2 = std::move(m1);
      require(m2.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(m2) == movedPtr,
              "move assign must transfer DebugState pointer");
      require(!m1.hasDebugStateAllocated() && FootIkDebugLazyContract::debugPtr(m1) == nullptr,
              "move-assigned-from FootIk must clear DebugState");
    }
    if(kCanCountAllocs)
      require(moveAllocs == 0 && moveBytes == 0, "FootIk move ctor/assign must perform 0 heap allocs");
  }

  // 5) Pose copy-assign target buffer reuse (both BoneSlab & FootIk::DebugState)
  {
    Pose pSrc, pDst;
    pSrc.setSkeleton(&skel45);
    pDst.setSkeleton(&skel45);
    pSrc.updateFootIk(inA);
    pDst.updateFootIk(inB);
    require(pSrc.footIk().hasDebugStateAllocated() && pDst.footIk().hasDebugStateAllocated(),
            "both active Pose instances must have FootIk::DebugState allocated");
    const void* const pDstDbg = FootIkDebugLazyContract::debugPtr(pDst.footIk());

    uint64_t poseAllocs = 0, poseBytes = 0;
    {
      ScopedAllocCounter c(poseAllocs, poseBytes);
      pDst = pSrc;
    }
    if(kCanCountAllocs)
      require(poseAllocs == 0 && poseBytes == 0,
              "Pose copy-assign with pre-allocated DebugState must perform 0 heap allocs");
    require(FootIkDebugLazyContract::debugPtr(pDst.footIk()) == pDstDbg,
            "Pose copy-assign must reuse target FootIk::DebugState buffer");
  }
  }

// ============================================================================
// 5. Full Multi-Frame 1-to-1 Parity vs BaselineInlineFootIk
// ============================================================================

void testParityVsBaseline() {
  const Skeleton skel45  = makeHumanoidSkeleton(45, "FOOTIK_DBG_PAR_45.MDS", true);
  const Skeleton skelQ   = makeQuadrupedSkeleton(42, "FOOTIK_DBG_PAR_Q42.MDS");
  const Skeleton skel110 = Skeleton(buildXSomaHierarchy(), nullptr, "FOOTIK_DBG_PAR_SOMA110.MDH");
  const Animation::Sequence walkSeq45 = makeWalkSequence(skel45);

  primeFootIkCache(&skel45);
  primeFootIkCache(&skelQ);
  primeFootIkCache(&skel110);

  auto verifyRigParity = [&](const Skeleton& sk, bool isQuad, bool enableProbing, int logLevel, const char* label) {
    const ProbingGuard  pg(enableProbing);
    const LogLevelGuard lg(logLevel);
    LogCapture          cap;
    const LogCallbackGuard lcg(cap);

    FootIk               lazy;
    BaselineInlineFootIk base;
    lazy.setSkeleton(&sk);
    base.setSkeleton(&sk);

    // Pre-apply probe() parity
    if(enableProbing) {
      FootIk::Probe pL{}, pB{};
      const FootIk::Input emptyIn{};
      lazy.probe(pL, emptyIn);
      base.probe(pB, emptyIn);
      require(probesExact(pL, pB), "pre-apply probe() must match BaselineInlineFootIk bit-for-bit");
      }

    const size_t lFoot = sk.findRole(BoneRole::LeftFoot);
    const size_t rFoot = sk.findRole(BoneRole::RightFoot);

    for(int step = 0; step < 16; ++step) {
      auto trAnim = sk.tr;
      // Animate stride/toe-off so behind/swing/crouch/slope paths all exercise
      if(step >= 3 && step <= 9 && lFoot < trAnim.size() && rFoot < trAnim.size()) {
        const float shiftZ = -18.f * std::sin(float(step) * 0.5f);
        trAnim[lFoot].set(3, 2, trAnim[lFoot].at(3, 2) + shiftZ);
        trAnim[rFoot].set(3, 1, trAnim[rFoot].at(3, 1) + 6.f * std::abs(std::cos(float(step) * 0.5f)));
        }

      FootIk::Input in = makeUnevenInput(isQuad, float(step >= 8 ? 12.f : 0.f),
                                         (step >= 2 && step <= 6) ? 18.f : 0.f,
                                         step == 0 ? 500 : 250, step < 12);
      if(step == 10) {
        in.hasStanceFloor = true;
        in.stanceFloor    = 4.f;
        }
      if(step == 11)
        in.hardOff = true;
      if(step >= 12)
        in.enable = false;
      if(sk.nodes.size() == 110) {
        in.ground[0].contactHint = (step % 2 == 0) ? 1.f : 0.2f;
        in.ground[1].contactHint = (step % 2 == 0) ? 0.f : 0.9f;
        }

      auto trL = trAnim;
      auto trB = trAnim;
      lazy.capture(trL.data(), trL.size());
      base.capture(trB.data(), trB.size());
      const bool chL = lazy.update(in);
      const bool chB = base.update(in);
      require(chL == chB, label);

      trL = trAnim;
      trB = trAnim;
      const Tempest::Vec3 bodyOff = (!isQuad && step >= 2 && step <= 6) ? Tempest::Vec3{1.5f, -3.f, -1.f} : Tempest::Vec3{};
      lazy.apply(trL.data(), trL.size(), in.floorY, bodyOff);
      base.apply(trB.data(), trB.size(), in.floorY, bodyOff);

      for(size_t i = 0; i < trL.size(); ++i)
        require(matricesExact(trL[i], trB[i]), label);

      if(enableProbing) {
        FootIk::Probe pL{}, pB{};
        lazy.probe(pL, in);
        base.probe(pB, in);
        require(probesExact(pL, pB), label);
        }

      // debugLog parity (both verbose=false and verbose=true)
      for(const bool verbose : {false, true}) {
        std::array<char, 1024> lazyBuf{};
        size_t lazyLen = 0;
        cap.reset();
        lazy.debugLog("parity_rig", in, verbose);
        lazyLen = cap.len;
        if(lazyLen > 0)
          std::memcpy(lazyBuf.data(), cap.buf, lazyLen);

        cap.reset();
        base.debugLog("parity_rig", in, verbose);
        require(cap.view() == std::string_view(lazyBuf.data(), lazyLen),
                "FootIk::debugLog formatted text must match BaselineInlineFootIk byte-for-bit");
        }
      }
    };

  verifyRigParity(skel45,  false, false, 0, "humanoid_45 normal parity");
  verifyRigParity(skel45,  false, true,  2, "humanoid_45 probing+logLevel2 parity");
  verifyRigParity(skel45,  false, false, 1, "humanoid_45 logLevel1 parity");
  verifyRigParity(skelQ,   true,  true,  2, "quadruped_42 probing+logLevel2 parity");
  verifyRigParity(skelQ,   true,  false, 1, "quadruped_42 logLevel1 parity");
  verifyRigParity(skel110, false, true,  2, "xsoma_110 probing+logLevel2 parity");

  // Pose + AimWalk parity: normal gameplay (unallocated DebugState) vs probing+logLevel2 (allocated DebugState)
  {
    Pose pOff, pOn;
    pOff.setSkeleton(&skel45);
    pOn.setSkeleton(&skel45);
    const auto obj = makeOffset(100.f, 0.f, -50.f);
    pOff.setObjectMatrix(obj, true);
    pOn.setObjectMatrix(obj, true);

    AimWalk::Input win{};
    win.active = true;
    win.legs   = &walkSeq45;
    win.walk   = 1.f;
    win.dt     = 33;

    for(int step = 0; step < 6; ++step) {
      const FootIk::Input fin = makeUnevenInput(false, 0.f, 6.f, 33, true);
      {
        const ProbingGuard  pg(false);
        const LogLevelGuard lg(0);
        pOff.beginSkeletonBatch();
        pOff.update(1000u + uint64_t(step) * 33u, true);
        pOff.updateAimWalk(win);
        pOff.prepareFootIkCapture();
        pOff.updateFootIk(fin);
        pOff.endSkeletonBatch();
        require(!pOff.footIk().hasDebugStateAllocated(), "Pose normal mode must keep DebugState null");
      }
      {
        const ProbingGuard  pg(true);
        const LogLevelGuard lg(2);
        pOn.beginSkeletonBatch();
        pOn.update(1000u + uint64_t(step) * 33u, true);
        pOn.updateAimWalk(win);
        pOn.prepareFootIkCapture();
        pOn.updateFootIk(fin);
        pOn.endSkeletonBatch();
        require(pOn.footIk().hasDebugStateAllocated(), "Pose probing+logLevel2 mode must allocate DebugState");
      }
      require(pOff.boneCount() == pOn.boneCount(), "Pose+AimWalk bone count parity");
      for(size_t b = 0; b < pOff.boneCount(); ++b)
        require(matricesExact(pOff.bone(b), pOn.bone(b)),
                "Pose+AimWalk bone transforms must be bit-for-bit identical with and without DebugState");
      }
  }

  // XsomaPose parity: normal gameplay (unallocated DebugState) vs probing+logLevel2 (allocated DebugState)
  {
    const auto xh = buildXSomaHierarchy();
    asset::ModelHierarchy humSrc{};
    humSrc.nodes.reserve(skel45.nodes.size());
    for(const auto& node : skel45.nodes) {
      asset::ModelHierarchyNode hn{};
      hn.name         = node.name;
      hn.parent_index = (node.parent < skel45.nodes.size()) ? int16_t(node.parent) : int16_t(-1);
      hn.transform    = toAssetMat4(node.tr);
      humSrc.nodes.push_back(std::move(hn));
      }
    auto renderRig = RenderRig::build(buildSyntheticXSomaRigSpec(), xh, humSrc);
    require(renderRig != nullptr, "XsomaPose parity RenderRig must build");
    primeFootIkCache(&renderRig->skeleton());

    auto xpOff = std::make_unique<XsomaPose>();
    auto xpOn  = std::make_unique<XsomaPose>();
    xpOff->bind(renderRig.get(), &skel45);
    xpOn->bind(renderRig.get(), &skel45);

    const Tempest::Matrix4x4 worldPos = makeOffset(300.f, 0.f, -150.f);
    std::vector<Tempest::Matrix4x4> seedPal(renderRig->bones(), Tempest::Matrix4x4::mkIdentity());
    for(size_t i = 0; i < seedPal.size(); ++i)
      seedPal[i] = worldPos * renderRig->skeleton().tr[i];
    xpOff->beginFromWorldPalette(worldPos, seedPal.data(), seedPal.size(), 1000);
    xpOn->beginFromWorldPalette(worldPos, seedPal.data(), seedPal.size(), 1000);

    std::array<asset::AnimationSample, XsomaPose::MaxBones> samples{};
    for(size_t i = 0; i < xpOff->boneCount(); ++i)
      samples[i] = xpOff->baseSamples()[i];

    for(int step = 0; step < 6; ++step) {
      const FootIk::Input xin = makeUnevenInput(false, 0.f, 5.f, 33, true);
      {
        const ProbingGuard  pg(false);
        const LogLevelGuard lg(0);
        xpOff->evaluateClipSamples(samples.data(), xpOff->boneCount(), step == 0, 1033u + uint64_t(step) * 33u, worldPos);
        xpOff->prepareFootIkCapture();
        xpOff->updateFootIk(xin, false);
        xpOff->flushSkeleton();
        require(!xpOff->footIk().hasDebugStateAllocated(), "XsomaPose normal mode must keep DebugState null");
      }
      {
        const ProbingGuard  pg(true);
        const LogLevelGuard lg(2);
        xpOn->evaluateClipSamples(samples.data(), xpOn->boneCount(), step == 0, 1033u + uint64_t(step) * 33u, worldPos);
        xpOn->prepareFootIkCapture();
        xpOn->updateFootIk(xin, false);
        xpOn->flushSkeleton();
        require(xpOn->footIk().hasDebugStateAllocated(), "XsomaPose probing+logLevel2 mode must allocate DebugState");
      }
      for(size_t b = 0; b < xpOff->boneCount(); ++b)
        require(matricesExact(xpOff->bone(b), xpOn->bone(b)),
                "XsomaPose bone transforms must be bit-for-bit identical with and without DebugState");
      }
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

void benchRig(const Skeleton& skel, bool isQuad, const char* label) {
  constexpr size_t Rounds     = 25;
  constexpr size_t Batch      = 64;
  constexpr size_t FirstBatch = 32;

  primeFootIkCache(&skel);
  const FootIk::Input in = makeUnevenInput(isQuad, 0.f, 8.f, 33, true);
  std::vector<Tempest::Matrix4x4> workTr = skel.tr;

  // --- A) probing == false, logLevel == 0 ---
  {
    const ProbingGuard  pg(false);
    const LogLevelGuard lg(0);

    BaselineInlineFootIk bSrc, bDst;
    FootIk               fSrc, fDst;
    bSrc.setSkeleton(&skel);
    bDst.setSkeleton(&skel);
    fSrc.setSkeleton(&skel);
    fDst.setSkeleton(&skel);

    bSrc.capture(skel.tr.data(), skel.tr.size());
    fSrc.capture(skel.tr.data(), skel.tr.size());
    for(int w = 0; w < 4; ++w) {
      (void)bSrc.update(in);
      (void)fSrc.update(in);
      }

    uint64_t applyBeforeA = 0, applyBeforeB = 0, applyAfterA = 0, applyAfterB = 0;
    uint64_t fullBeforeA  = 0, fullBeforeB  = 0, fullAfterA  = 0, fullAfterB  = 0;
    {
      ScopedAllocCounter c(applyBeforeA, applyBeforeB);
      std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
      bSrc.apply(workTr.data(), workTr.size(), 0.f);
      bDst = bSrc;
      doNotOptimize(workTr);
      doNotOptimize(bDst);
    }
    {
      ScopedAllocCounter c(applyAfterA, applyAfterB);
      std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
      fSrc.apply(workTr.data(), workTr.size(), 0.f);
      fDst = fSrc;
      doNotOptimize(workTr);
      doNotOptimize(fDst);
    }
    {
      ScopedAllocCounter c(fullBeforeA, fullBeforeB);
      bSrc.capture(skel.tr.data(), skel.tr.size());
      (void)bSrc.update(in);
      std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
      bSrc.apply(workTr.data(), workTr.size(), 0.f);
      bDst = bSrc;
      doNotOptimize(workTr);
      doNotOptimize(bDst);
    }
    {
      ScopedAllocCounter c(fullAfterA, fullAfterB);
      fSrc.capture(skel.tr.data(), skel.tr.size());
      (void)fSrc.update(in);
      std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
      fSrc.apply(workTr.data(), workTr.size(), 0.f);
      fDst = fSrc;
      doNotOptimize(workTr);
      doNotOptimize(fDst);
    }

    auto runApplyBefore = [&]() -> double {
      return measureBatchNs(Batch, [&](size_t) {
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        bSrc.apply(workTr.data(), workTr.size(), 0.f);
        bDst = bSrc;
        doNotOptimize(workTr);
        doNotOptimize(bDst);
        });
      };
    auto runApplyAfter = [&]() -> double {
      return measureBatchNs(Batch, [&](size_t) {
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        fSrc.apply(workTr.data(), workTr.size(), 0.f);
        fDst = fSrc;
        doNotOptimize(workTr);
        doNotOptimize(fDst);
        });
      };
    auto runFullBefore = [&]() -> double {
      return measureBatchNs(Batch, [&](size_t) {
        bSrc.capture(skel.tr.data(), skel.tr.size());
        (void)bSrc.update(in);
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        bSrc.apply(workTr.data(), workTr.size(), 0.f);
        bDst = bSrc;
        doNotOptimize(workTr);
        doNotOptimize(bDst);
        });
      };
    auto runFullAfter = [&]() -> double {
      return measureBatchNs(Batch, [&](size_t) {
        fSrc.capture(skel.tr.data(), skel.tr.size());
        (void)fSrc.update(in);
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        fSrc.apply(workTr.data(), workTr.size(), 0.f);
        fDst = fSrc;
        doNotOptimize(workTr);
        doNotOptimize(fDst);
        });
      };

    std::vector<double> applyBefore(Rounds), applyAfter(Rounds);
    std::vector<double> fullBefore(Rounds),  fullAfter(Rounds);

    doNotOptimize(runApplyBefore());
    doNotOptimize(runApplyAfter());
    doNotOptimize(runFullBefore());
    doNotOptimize(runFullAfter());

    for(size_t r = 0; r < Rounds; ++r) {
      if((r % 2) == 0) {
        applyAfter[r]  = runApplyAfter();
        applyBefore[r] = runApplyBefore();
        fullAfter[r]   = runFullAfter();
        fullBefore[r]  = runFullBefore();
        } else {
        applyBefore[r] = runApplyBefore();
        applyAfter[r]  = runApplyAfter();
        fullBefore[r]  = runFullBefore();
        fullAfter[r]   = runFullAfter();
        }
      }

    const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                              uint64_t bA, uint64_t bB, uint64_t aA, uint64_t aB) {
      const Stats sb = computeStats(b);
      const Stats sa = computeStats(a);
      std::printf("  %-22s before p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B) | "
                  "after p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B)\n",
                  op, sb.p50Ns, sb.p95Ns,
                  static_cast<unsigned long long>(bA), static_cast<unsigned long long>(bB),
                  sa.p50Ns, sa.p95Ns,
                  static_cast<unsigned long long>(aA), static_cast<unsigned long long>(aB));
      };

    std::printf("[bench probing=false %s] (%zu interleaved rounds, batch=%zu):\n", label, Rounds, Batch);
    printRow("apply_and_copy",        applyBefore, applyAfter, applyBeforeA, applyBeforeB, applyAfterA, applyAfterB);
    printRow("update_apply_and_copy", fullBefore,  fullAfter,  fullBeforeA,  fullBeforeB,  fullAfterA,  fullAfterB);
  }

  // --- B) probing == true, logLevel == 0 ---
  {
    const ProbingGuard  pg(true);
    const LogLevelGuard lg(0);

    // 1. Alloc counts for first-use (apply + copy-ctor) and steady-state (apply + pre-allocated copy-assign)
    uint64_t firstBeforeA = 0, firstBeforeB = 0, firstAfterA = 0, firstAfterB = 0;
    uint64_t steadyBeforeA = 0, steadyBeforeB = 0, steadyAfterA = 0, steadyAfterB = 0;
    {
      BaselineInlineFootIk bFirst;
      FootIk               fFirst;
      bFirst.setSkeleton(&skel);
      fFirst.setSkeleton(&skel);
      bFirst.capture(skel.tr.data(), skel.tr.size());
      fFirst.capture(skel.tr.data(), skel.tr.size());
      // Fade in while probing is off? Wait: fade-in (prevW==0) does NOT allocate DebugState even with probing==true!
      (void)bFirst.update(in);
      (void)fFirst.update(in);
      require(!fFirst.hasDebugStateAllocated(), "fade-in before first apply must leave DebugState null");

      {
        ScopedAllocCounter c(firstBeforeA, firstBeforeB);
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        bFirst.apply(workTr.data(), workTr.size(), 0.f);
        BaselineInlineFootIk bCopy(bFirst);
        doNotOptimize(bCopy);
      }
      {
        ScopedAllocCounter c(firstAfterA, firstAfterB);
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        fFirst.apply(workTr.data(), workTr.size(), 0.f);
        FootIk fCopy(fFirst);
        doNotOptimize(fCopy);
      }

      BaselineInlineFootIk bSteadyDst = bFirst;
      FootIk               fSteadyDst = fFirst;
      {
        ScopedAllocCounter c(steadyBeforeA, steadyBeforeB);
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        bFirst.apply(workTr.data(), workTr.size(), 0.f);
        bSteadyDst = bFirst;
        doNotOptimize(bSteadyDst);
      }
      {
        ScopedAllocCounter c(steadyAfterA, steadyAfterB);
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        fFirst.apply(workTr.data(), workTr.size(), 0.f);
        fSteadyDst = fFirst;
        doNotOptimize(fSteadyDst);
      }
      if(kCanCountAllocs) {
        require(firstAfterA == 2 && steadyAfterA == 0 && steadyAfterB == 0,
                "probing==true first-use apply+copy must do 2 allocs and steady-state 0 allocs");
        }
    }

    // 2. Interleaved timing
    std::vector<BaselineInlineFootIk> poolBefore(FirstBatch);
    std::vector<FootIk>               poolAfter(FirstBatch);
    auto resetPools = [&]() {
      for(size_t i = 0; i < FirstBatch; ++i) {
        poolBefore[i].setSkeleton(&skel);
        poolBefore[i].capture(skel.tr.data(), skel.tr.size());
        (void)poolBefore[i].update(in);

        poolAfter[i].setSkeleton(&skel);
        poolAfter[i].capture(skel.tr.data(), skel.tr.size());
        (void)poolAfter[i].update(in);
        }
      };

    auto runFirstBefore = [&]() -> double {
      return measureBatchNs(FirstBatch, [&](size_t i) {
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        poolBefore[i].apply(workTr.data(), workTr.size(), 0.f);
        BaselineInlineFootIk copy(poolBefore[i]);
        doNotOptimize(workTr);
        doNotOptimize(copy);
        });
      };
    auto runFirstAfter = [&]() -> double {
      return measureBatchNs(FirstBatch, [&](size_t i) {
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        poolAfter[i].apply(workTr.data(), workTr.size(), 0.f);
        FootIk copy(poolAfter[i]);
        doNotOptimize(workTr);
        doNotOptimize(copy);
        });
      };

    BaselineInlineFootIk bSteadySrc, bSteadyDst;
    FootIk               fSteadySrc, fSteadyDst;
    bSteadySrc.setSkeleton(&skel);
    bSteadySrc.capture(skel.tr.data(), skel.tr.size());
    (void)bSteadySrc.update(in);
    bSteadySrc.apply(workTr.data(), workTr.size(), 0.f);
    bSteadyDst = bSteadySrc;

    fSteadySrc.setSkeleton(&skel);
    fSteadySrc.capture(skel.tr.data(), skel.tr.size());
    (void)fSteadySrc.update(in);
    fSteadySrc.apply(workTr.data(), workTr.size(), 0.f);
    fSteadyDst = fSteadySrc;

    auto runSteadyBefore = [&]() -> double {
      return measureBatchNs(Batch, [&](size_t) {
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        bSteadySrc.apply(workTr.data(), workTr.size(), 0.f);
        bSteadyDst = bSteadySrc;
        doNotOptimize(workTr);
        doNotOptimize(bSteadyDst);
        });
      };
    auto runSteadyAfter = [&]() -> double {
      return measureBatchNs(Batch, [&](size_t) {
        std::copy_n(skel.tr.data(), skel.tr.size(), workTr.data());
        fSteadySrc.apply(workTr.data(), workTr.size(), 0.f);
        fSteadyDst = fSteadySrc;
        doNotOptimize(workTr);
        doNotOptimize(fSteadyDst);
        });
      };

    std::vector<double> firstBefore(Rounds),  firstAfter(Rounds);
    std::vector<double> steadyBefore(Rounds), steadyAfter(Rounds);

    resetPools();
    doNotOptimize(runFirstBefore());
    doNotOptimize(runFirstAfter());
    doNotOptimize(runSteadyBefore());
    doNotOptimize(runSteadyAfter());

    for(size_t r = 0; r < Rounds; ++r) {
      resetPools();
      if((r % 2) == 0) {
        firstAfter[r]   = runFirstAfter();
        firstBefore[r]  = runFirstBefore();
        steadyAfter[r]  = runSteadyAfter();
        steadyBefore[r] = runSteadyBefore();
        } else {
        firstBefore[r]  = runFirstBefore();
        firstAfter[r]   = runFirstAfter();
        steadyBefore[r] = runSteadyBefore();
        steadyAfter[r]  = runSteadyAfter();
        }
      }

    const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                              uint64_t bA, uint64_t bB, uint64_t aA, uint64_t aB) {
      const Stats sb = computeStats(b);
      const Stats sa = computeStats(a);
      std::printf("  %-22s before p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B) | "
                  "after p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B)\n",
                  op, sb.p50Ns, sb.p95Ns,
                  static_cast<unsigned long long>(bA), static_cast<unsigned long long>(bB),
                  sa.p50Ns, sa.p95Ns,
                  static_cast<unsigned long long>(aA), static_cast<unsigned long long>(aB));
      };

    std::printf("[bench probing=true %s] (%zu interleaved rounds, first_batch=%zu, steady_batch=%zu):\n",
                label, Rounds, FirstBatch, Batch);
    printRow("first_apply_and_copy",  firstBefore,  firstAfter,  firstBeforeA,  firstBeforeB,  firstAfterA,  firstAfterB);
    printRow("steady_apply_and_copy", steadyBefore, steadyAfter, steadyBeforeA, steadyBeforeB, steadyAfterA, steadyAfterB);
  }
  }

void testPairedBeforeAfterBenchmark() {
  const Skeleton skel45 = makeHumanoidSkeleton(45, "FOOTIK_DBG_BENCH_45.MDS", true);
  const Skeleton skelQ  = makeQuadrupedSkeleton(42, "FOOTIK_DBG_BENCH_Q42.MDS");

  benchRig(skel45, false, "humanoid_45");
  benchRig(skelQ,  true,  "quadruped_42");

  std::printf("Scope note: metrics apply strictly to FootIk::DebugState lazy allocation, FootIk/Pose/XsomaPose "
              "footprint, and isolated synthetic-rig microbenchmarks; do not extrapolate to full-game FPS or "
              "total engine RSS.\n");
  }

} // namespace

int main() {
  const EnableFootIkGuard enableGuard(true);
  const ProbingGuard      probingGuard(false);
  const LogLevelGuard     logGuard(0);

  testLayoutAndFootprint();
  testNormalGameplayZeroAlloc();
  testLazyAllocReuseAndReset();
  testCopyMoveIsolationAndReuse();
  testParityVsBaseline();
  testPairedBeforeAfterBenchmark();
  std::printf("FootIk lazy DebugState contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
