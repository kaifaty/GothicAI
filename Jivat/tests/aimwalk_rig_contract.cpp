#include "asset/modeltypes.h"
#include "engineconstants.h"
#include "game/serialize.h"
#include "graphics/mesh/aimwalk.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"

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

static_assert(std::is_copy_constructible_v<AimWalk> && std::is_copy_assignable_v<AimWalk>,
              "AimWalk must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<AimWalk> && std::is_nothrow_move_assignable_v<AimWalk>,
              "AimWalk must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must support nothrow move semantics");

struct AimWalkRigContract final {
  static const void* rigPtr(const AimWalk& w) { return w.rig.get(); }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_AIMWALK_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_AIMWALK_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_AIMWALK_HAS_ASAN 1
#endif
#if !defined(GOTHIC_AIMWALK_HAS_ASAN)
#  define GOTHIC_AIMWALK_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_AIMWALK_HAS_ASAN == 0);

#if !GOTHIC_AIMWALK_HAS_ASAN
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

#if !GOTHIC_AIMWALK_HAS_ASAN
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

// Exact pre-change AimWalk layout & logic mirror for paired before/after verification.
class BaselineAimWalk final {
  public:
    void setSkeleton(const Skeleton* sk) {
      *this = BaselineAimWalk();
      skeleton = sk;
      if(sk == nullptr)
        return;

      const auto& nodes = sk->nodes;
      auto find = [&](std::string_view name) {
        for(size_t i = 0; i < nodes.size(); ++i)
          if(nodes[i].name == name)
            return i;
        return size_t(-1);
        };
      auto isUnder = [&](size_t id, size_t rootNode) {
        for(size_t i = id; i < nodes.size(); i = nodes[i].parent)
          if(i == rootNode)
            return true;
        return false;
        };
      auto depth = [&](size_t id) {
        size_t d = 0;
        for(size_t i = nodes[id].parent; i < nodes.size(); i = nodes[i].parent)
          ++d;
        return d;
        };
      auto tree = [&](size_t rootNode, std::vector<size_t>& out) {
        for(size_t i = 0; i < nodes.size(); ++i)
          if(isUnder(i, rootNode))
            out.push_back(i);
        std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) { return depth(a) < depth(b); });
        };

      root   = find("BIP01");
      pelvis = find("BIP01 PELVIS");
      spine  = find("BIP01 SPINE");
      spine1 = find("BIP01 SPINE1");
      spine2 = find("BIP01 SPINE2");
      lThigh = find("BIP01 L THIGH");
      rThigh = find("BIP01 R THIGH");
      lArm   = find("BIP01 L UPPERARM");
      rArm   = find("BIP01 R UPPERARM");
      lFoot  = find("BIP01 L FOOT");
      rFoot  = find("BIP01 R FOOT");
      for(auto i : {root, pelvis, spine, spine1, spine2, lThigh, rThigh, lArm, rArm, lFoot, rFoot})
        if(i >= nodes.size())
          return;
      if(nodes[pelvis].parent != root || nodes[spine].parent != pelvis || nodes[spine1].parent != spine ||
         nodes[spine2].parent != spine1 || nodes[lThigh].parent != pelvis || nodes[rThigh].parent != pelvis ||
         !isUnder(lFoot, lThigh) || !isUnder(rFoot, rThigh))
        return;

      const char* calfNames[] = {"BIP01 L CALF", "BIP01 R CALF"};
      const char* toeNames [] = {"BIP01 L TOE0", "BIP01 R TOE0"};
      for(size_t i = 0; i < feet.size(); ++i) {
        auto& f = feet[i];
        f.thigh = i == 0 ? lThigh : rThigh;
        f.foot  = i == 0 ? lFoot  : rFoot;
        f.calf  = find(calfNames[i]);
        f.toe   = find(toeNames[i]);
        if(f.calf >= nodes.size() || !isUnder(f.calf, f.thigh) || !isUnder(f.foot, f.calf))
          return;
        tree(f.thigh, f.thighTree);
        tree(f.calf,  f.calfTree);
        tree(f.foot,  f.footTree);
        }
      tree(lThigh, legsTree);
      tree(rThigh, legsTree);
      std::stable_sort(legsTree.begin(), legsTree.end(), [&](size_t a, size_t b) { return depth(a) < depth(b); });
      tree(spine,  spineTree);
      tree(spine1, spine1Tree);
      tree(spine2, spine2Tree);
      valid = true;
      }

    bool  isValid() const { return valid; }
    bool  isActive() const { return (weight > 0.f || stopping) && seq != nullptr; }
    bool  isStopping() const { return stopping; }
    bool  needsApply() const { return armed; }
    float blendWeight() const { return weight; }
    float lowered() const { return std::max(drop, 0.f); }

    bool update(const AimWalk::Input& in) {
      static constexpr float BlendIn      = 0.25f;
      static constexpr float BlendOut     = 0.3f;
      static constexpr float StopDuration = 0.36f;

      if(!valid)
        return false;
      if(in.legs != seq) {
        seq = in.legs;
        seqNode.assign(skeleton->nodes.size(), -1);
        if(seq != nullptr && seq->data != nullptr) {
          auto& d = *seq->data;
          for(size_t i = 0; i < d.nodeIndex.size(); ++i)
            if(d.nodeIndex[i] < seqNode.size())
              seqNode[d.nodeIndex[i]] = int(i);
          if(d.numFrames < 2 || d.samples.size() < size_t(d.numFrames) * d.nodeIndex.size() ||
             seqNode[root] < 0 || seqNode[pelvis] < 0)
            seq = nullptr;
          }
        }

      const float dt         = float(in.dt) / 1000.f;
      const float prev       = weight;
      const bool  wasStopping = stopping;
      const bool  wasStanding = !standing.empty();
      finishPose = false;
      for(auto& f : feet) {
        f.speed = IkMath::length(IkMath::position(f.final) - IkMath::position(f.previousFinal));
        f.previousRaw   = f.raw;
        f.previousFinal = f.final;
        }
      walk    = std::clamp(in.walk, -1.f, 1.f);
      blocked = in.blocked;
      const bool enabled = AimWalk::isEnabled();
      const bool on      = enabled && in.active && seq != nullptr && cycle() > 0.f;
      if(on && walk != 0.f && !blocked) {
        if(resumeFade) {
          weight     = resumeWeight;
          phase      = resumePhase;
          resumeFade = false;
          }
        stopping = contacts = false;
        if(weight <= 0.f)
          phase = 0;
        dir    = walk > 0.f ? 1.f : -1.f;
        weight = std::min(1.f, weight + dt / BlendIn);
        } else if(on && (weight > 0.f || stopping) && haveFeet) {
        if(!stopping) {
          stopping     = true;
          contacts     = false;
          stopTime     = 0;
          stopWeight   = weight;
          resumeWeight = weight;
          resumePhase  = phase;
          resumeFade   = true;
          } else {
          stopTime = std::min(StopDuration, stopTime + dt);
          }
        weight       = stopWeight * (1.f - smooth(stopTime / StopDuration));
        resumeWeight = std::max(0.f, resumeWeight - dt / BlendOut);
        if(resumeWeight > 0.f && !blocked) {
          resumePhase = std::fmod(resumePhase + dir * rate() * float(in.dt), cycle());
          if(resumePhase < 0.f)
            resumePhase += cycle();
          }
        if(stopTime >= StopDuration) {
          stopping   = false;
          finishPose = true;
          }
        } else {
        stopping = contacts = false;
        weight   = std::max(0.f, weight - dt / BlendOut);
        }
      if(!in.active || !enabled) {
        standing.clear();
        resumeFade = false;
        }
      if(weight >= 1.f && !stopping)
        standing.clear();
      if(seq == nullptr)
        weight = 0;
      if(weight > 0.f && !stopping && !finishPose) {
        const float c = cycle();
        phase = std::fmod(phase + dir * rate() * float(in.dt), c);
        if(phase < 0.f)
          phase += c;
        }
      armed = (enabled && in.active) || weight > 0.f || stopping || finishPose || !standing.empty();
      return isActive() || prev > 0.f || wasStopping || (wasStanding && standing.empty());
      }

    Tempest::Vec3 move(uint64_t dt) const {
      if(!isActive() || stopping || blocked)
        return Tempest::Vec3();
      const auto& d = *seq->data;
      const float c = cycle();
      if(c <= 0.f || d.tr.empty())
        return Tempest::Vec3();
      auto at = [&](float ms) {
        const float  fr = ms * d.fpsRate / 1000.f;
        const size_t n  = d.tr.size();
        const size_t fa = size_t(fr);
        const float  k  = fr - float(fa);
        Tempest::Vec3 a = d.tr[fa % n]       + d.moveTr * float(fa / n);
        Tempest::Vec3 b = d.tr[(fa + 1) % n] + d.moveTr * float((fa + 1) / n);
        return a + (b - a) * k;
        };
      const float span = rate() * float(dt);
      Tempest::Vec3 r;
      if(dir > 0.f) {
        r = at(phase + span) - at(phase);
        } else {
        float from = phase - span;
        while(from < 0.f)
          from += c;
        r = at(from) - at(from + span);
        }
      return Tempest::Vec3(r.x * weight, 0, r.z * weight);
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones, const asset::AnimationSample* base,
               const Tempest::Matrix4x4& m) {
      static constexpr float StopDuration = 0.36f;
      static constexpr float StopLift     = 6.f;
      static constexpr float StopStride   = 32.f;

      twist = chest = drop = 0;
      if(!valid || base == nullptr || numBones != skeleton->nodes.size())
        return;
      model = m;
      for(size_t i = 0; i < feet.size(); ++i)
        stancePoints[i] = IkMath::position(tr[feet[i].foot]);
      if(!isActive() && !finishPose) {
        if(standing.size() == numBones) {
          for(auto i : legsTree) {
            const size_t p = skeleton->nodes[i].parent;
            tr[i] = (p < numBones ? tr[p] : m) * standing[i];
            }
          }
        for(auto& f : feet)
          f.raw = tr[f.foot];
        return;
        }
      const auto& nodes = skeleton->nodes;

      stance.assign(tr, tr + numBones);
      const float hipsA  = hipsYaw(tr);
      const float chestA = chestYaw(tr);

      auto local = [&](size_t i) {
        asset::AnimationSample s;
        if(!sample(phase, i, s))
          return Tempest::Matrix4x4();
        if(standing.size() == numBones && !stopping && !finishPose && i != root && i != pelvis)
          return IkMath::blend(standing[i], mkMatrix(s), weight);
        s = mix(base[i], s, weight);
        if(i == root) {
          s.position.x = base[i].position.x;
          s.position.z = base[i].position.z;
          }
        return mkMatrix(s);
        };
      auto set = [&](size_t i) {
        const size_t p = nodes[i].parent;
        if(i < seqNode.size() && seqNode[i] >= 0) {
          tr[i] = (p < numBones ? tr[p] : m) * local(i);
          } else {
          Tempest::Matrix4x4 inv = p < numBones ? stance[p] : m;
          inv.inverse();
          Tempest::Matrix4x4 loc = inv * stance[i];
          if(standing.size() == numBones && !stopping && !finishPose)
            loc = IkMath::blend(standing[i], loc, weight);
          tr[i] = (p < numBones ? tr[p] : m) * loc;
          }
        };
      set(root);
      set(pelvis);
      for(auto i : legsTree)
        set(i);

      if(stopping || finishPose) {
        if(!contacts) {
          const float dy = IkMath::position(feet[0].previousRaw).y - IkMath::position(feet[1].previousRaw).y;
          support = std::abs(dy) > 1.f ? (dy < 0.f ? size_t(0) : size_t(1))
                                       : (feet[0].speed < feet[1].speed ? size_t(0) : size_t(1));
          const Tempest::Vec3 forward = IkMath::normalize(Tempest::Vec3(m.at(2, 0), 0, m.at(2, 2))) * dir;
          for(size_t i = 0; i < feet.size(); ++i) {
            auto& f = feet[i];
            f.from   = f.previousRaw;
            f.anchor = f.previousFinal;
            f.goal   = IkMath::position(stance[f.foot]);
            if(i == support) {
              f.goal = IkMath::position(f.from);
              continue;
              }
            Tempest::Vec3 delta = f.goal - IkMath::position(f.from);
            const float distance = std::sqrt(delta.x * delta.x + delta.z * delta.z);
            if(distance > StopStride) {
              f.goal.x = f.from.at(3, 0) + delta.x * StopStride / distance;
              f.goal.z = f.from.at(3, 2) + delta.z * StopStride / distance;
              }
            if(blocked) {
              const Tempest::Vec3 toe = f.toe < numBones ? IkMath::position(stance[f.toe]) - IkMath::position(stance[f.foot])
                                                         : Tempest::Vec3();
              const float ahead = IkMath::dot(f.goal - IkMath::position(m), forward) +
                                  std::max(0.f, IkMath::dot(toe, forward));
              if(ahead > 0.f)
                f.goal -= forward * ahead;
              }
            }
          contacts = true;
          }
        const float t = std::clamp(stopTime / StopDuration, 0.f, 1.f);
        const float k = smooth(t);
        for(size_t i = 0; i < feet.size(); ++i) {
          auto& f = feet[i];
          Tempest::Vec3 target = IkMath::position(f.from) + (f.goal - IkMath::position(f.from)) * k;
          if(i != support)
            target.y += StopLift * std::pow(std::sin(kPi * t), 2.f);
          const IkMath::Mat3 orientation = i == support
                                           ? IkMath::rotationOf(f.from)
                                           : IkMath::rotationOf(IkMath::blend(f.from, stance[f.foot], k));
          Tempest::Vec3 bend = IkMath::position(tr[f.calf]) - IkMath::position(tr[f.thigh]);
          const Tempest::Vec3 toe = f.toe < numBones ? IkMath::position(tr[f.toe]) - IkMath::position(tr[f.foot])
                                                     : Tempest::Vec3();
          bend += IkMath::normalize(Tempest::Vec3(toe.x, 0, toe.z)) * 2.f;
          IkMath::TwoBone solved;
          if(IkMath::twoBone(tr, f.thigh, f.calf, f.foot, f.thighTree, f.calfTree, target, bend, 0.999f, 0.f, solved))
            IkMath::rotateAbout(tr, f.footTree, IkMath::mul(orientation, IkMath::transpose(IkMath::rotationOf(tr[f.foot]))),
                                IkMath::position(tr[f.foot]));
          }
        }
      for(auto& f : feet)
        f.raw = tr[f.foot];
      if(finishPose) {
        standing.resize(numBones);
        for(auto i : legsTree) {
          const size_t p = nodes[i].parent;
          Tempest::Matrix4x4 inv = p < numBones ? tr[p] : m;
          inv.inverse();
          standing[i] = inv * tr[i];
          }
        }

      const Tempest::Vec3 shift = IkMath::position(tr[pelvis]) - IkMath::position(stance[pelvis]);
      for(auto i : spineTree) {
        tr[i].set(3, 0, tr[i].at(3, 0) + shift.x);
        tr[i].set(3, 1, tr[i].at(3, 1) + shift.y);
        tr[i].set(3, 2, tr[i].at(3, 2) + shift.z);
        }
      const float d = wrapAngle(hipsYaw(tr) - hipsA);
      IkMath::rotateAbout(tr, spineTree,  turnY(d * 2.f / 3.f), IkMath::position(tr[spine]));
      IkMath::rotateAbout(tr, spine1Tree, turnY(-d / 3.f),      IkMath::position(tr[spine1]));
      IkMath::rotateAbout(tr, spine2Tree, turnY(-d / 3.f),      IkMath::position(tr[spine2]));

      twist = d * 180.f / kPi;
      chest = wrapAngle(chestYaw(tr) - chestA) * 180.f / kPi;
      drop  = -shift.y;
      }

    void probe(AimWalk::Probe& p) const {
      p.valid  = valid;
      p.weight = weight;
      p.walk   = walk;
      const float c = cycle();
      p.phase  = c > 0.f ? phase / c : 0.f;
      p.speed  = 0;
      if(isActive()) {
        const Tempest::Vec3 v = move(100);
        p.speed = std::sqrt(v.x * v.x + v.z * v.z) * 10.f * dir;
        }
      p.twist = twist;
      p.chest = chest;
      p.drop  = drop;
      }

    void captureFeet(const Tempest::Matrix4x4* tr, size_t numBones) {
      if(!valid || numBones != skeleton->nodes.size())
        return;
      for(auto& f : feet)
        f.final = tr[f.foot];
      haveFeet = true;
      }

    void constrainFoot(size_t leg, Tempest::Vec3& target) const {
      if(leg >= feet.size())
        return;
      const auto& f = feet[leg];
      if(!stopping && !finishPose) {
        if(!standing.empty())
          target += vectorMul(model, f.correction) * (1.f - weight);
        return;
        }
      if(!contacts)
        return;
      if(leg == support) {
        target = IkMath::position(f.anchor);
        } else {
        const Tempest::Vec3 from     = IkMath::position(f.previousFinal);
        const Tempest::Vec3 delta    = target - from;
        const float         distance = IkMath::length(delta);
        if(distance > 5.5f && distance < 100.f)
          target = from + delta * (5.5f / distance);
        }
      }

    void captureFootTarget(size_t leg, const Tempest::Vec3& normal, const Tempest::Vec3& shown) {
      if(!finishPose || leg >= feet.size())
        return;
      Tempest::Matrix4x4 inv = model;
      inv.inverse();
      feet[leg].correction = vectorMul(inv, shown - normal);
      }

    bool stanceFoot(size_t leg, Tempest::Vec3& point) const {
      if(leg >= feet.size() || (!stopping && !finishPose && (standing.empty() || isActive())))
        return false;
      point = stancePoints[leg];
      return true;
      }

  private:
    static float smooth(float t) {
      t = std::clamp(t, 0.f, 1.f);
      return t * t * (3.f - 2.f * t);
      }

    static float wrapAngle(float a) {
      return std::remainder(a, 2.f * kPi);
      }

    static IkMath::Mat3 turnY(float a) {
      return IkMath::axisAngle(IkMath::Up, -a);
      }

    static Tempest::Vec3 vectorMul(const Tempest::Matrix4x4& m, const Tempest::Vec3& v) {
      return {m.at(0, 0) * v.x + m.at(1, 0) * v.y + m.at(2, 0) * v.z,
              m.at(0, 1) * v.x + m.at(1, 1) * v.y + m.at(2, 1) * v.z,
              m.at(0, 2) * v.x + m.at(1, 2) * v.y + m.at(2, 2) * v.z};
      }

    float cycle() const {
      if(seq == nullptr || seq->data == nullptr || seq->data->numFrames < 2 || seq->data->fpsRate <= 0.f)
        return 0;
      return float(seq->data->numFrames - 1) * 1000.f / seq->data->fpsRate;
      }

    float rate() const {
      const float c = cycle();
      if(c <= 0.f)
        return 0;
      const float v = std::sqrt(seq->data->moveTr.x * seq->data->moveTr.x +
                                seq->data->moveTr.z * seq->data->moveTr.z) / c;
      if(v <= 0.f)
        return 0;
      return (dir > 0.f ? AimWalk::Forward : AimWalk::Back) / 1000.f / v;
      }

    bool sample(float at, size_t node, asset::AnimationSample& out) const {
      if(node >= seqNode.size() || seqNode[node] < 0)
        return false;
      const auto&    d  = *seq->data;
      const size_t   n  = d.nodeIndex.size();
      const float    fr = at * d.fpsRate / 1000.f;
      uint32_t       a  = uint32_t(fr);
      const float    k  = fr - float(a);
      a                 = std::min(a, d.numFrames - 2);
      const uint32_t b  = a + 1;
      out = mix(d.samples[size_t(a) * n + size_t(seqNode[node])],
                d.samples[size_t(b) * n + size_t(seqNode[node])], k);
      return true;
      }

    float hipsYaw(const Tempest::Matrix4x4* tr) const {
      const Tempest::Vec3 d = IkMath::position(tr[lThigh]) - IkMath::position(tr[rThigh]);
      return std::atan2(d.z, d.x);
      }

    float chestYaw(const Tempest::Matrix4x4* tr) const {
      const Tempest::Vec3 d = IkMath::position(tr[lArm]) - IkMath::position(tr[rArm]);
      return std::atan2(d.z, d.x);
      }

    const Skeleton*            skeleton = nullptr;
    bool                       valid    = false;
    size_t                     root = size_t(-1), pelvis = size_t(-1), spine = size_t(-1), spine1 = size_t(-1), spine2 = size_t(-1);
    size_t                     lThigh = size_t(-1), rThigh = size_t(-1), lArm = size_t(-1), rArm = size_t(-1);
    size_t                     lFoot = size_t(-1), rFoot = size_t(-1);
    std::vector<size_t>        legsTree;
    std::vector<size_t>        spineTree, spine1Tree, spine2Tree;
    std::vector<int>           seqNode;

    const Animation::Sequence* seq    = nullptr;
    float                      weight = 0;
    float                      walk   = 0;
    float                      dir    = 1;
    float                      phase  = 0;
    float                      twist  = 0, chest = 0, drop = 0;
    bool                       blocked = false, stopping = false, contacts = false, haveFeet = false;
    bool                       finishPose = false, resumeFade = false, armed = false;
    float                      stopTime = 0, stopWeight = 0;
    float                      resumeWeight = 0, resumePhase = 0;
    size_t                     support = 0;
    struct Leg final {
      size_t thigh = size_t(-1), calf = size_t(-1), foot = size_t(-1), toe = size_t(-1);
      std::vector<size_t> thighTree, calfTree, footTree;
      Tempest::Matrix4x4 raw, final, previousRaw, previousFinal, from, anchor;
      Tempest::Vec3 goal;
      Tempest::Vec3 correction;
      float speed = 0;
      };
    std::array<Leg, 2>              feet;
    std::vector<Tempest::Matrix4x4> stance;
    std::vector<Tempest::Matrix4x4> standing;
    Tempest::Matrix4x4              model;
    std::array<Tempest::Vec3, 2>    stancePoints;
  };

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

Tempest::Vec3 rotated(const Tempest::Vec3& point, float yaw) {
  const float c = std::cos(yaw), s = std::sin(yaw);
  return {c * point.x + s * point.z, point.y, -s * point.x + c * point.z};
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

bool matrixFinite(const Tempest::Matrix4x4& m) {
  for(size_t i = 0; i < 16; ++i)
    if(!std::isfinite(m.data()[i]))
      return false;
  return true;
  }

bool vec3Exact(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return a.x == b.x && a.y == b.y && a.z == b.z;
  }

bool probesExact(const AimWalk::Probe& a, const AimWalk::Probe& b) {
  return a.valid == b.valid && a.weight == b.weight && a.walk == b.walk &&
         a.phase == b.phase && a.speed == b.speed && a.twist == b.twist &&
         a.chest == b.chest && a.drop == b.drop;
  }

void near(float actual, float expected, float tolerance, const char* message) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tolerance)
    return;
  std::fprintf(stderr, "FAIL: %s: %.9g versus %.9g (+/- %.9g)\n",
               message, double(actual), double(expected), double(tolerance));
  std::exit(EXIT_FAILURE);
  }

void near(const Tempest::Vec3& actual, const Tempest::Vec3& expected, float tolerance, const char* message) {
  near(IkMath::length(actual - expected), 0.f, tolerance, message);
  }

Skeleton makeHumanoidSkeleton(size_t totalBones, std::string_view name,
                              bool withToes = true, bool withExtraDescendants = true,
                              bool withLegs = true) {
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
  const int16_t pelvis = addNode(root, "BIP01 PELVIS", 0.f, 86.f, 0.f);
  const int16_t spine  = addNode(pelvis, "BIP01 SPINE", 0.f, 8.f, 0.f);
  if(withExtraDescendants) {
    const int16_t belt = addNode(spine, "AUX_SPINE_BELT", 0.f, 2.f, 4.f);
    (void)addNode(belt, "AUX_SPINE_POUCH", -4.f, -2.f, 2.f);
    }
  const int16_t spine1 = addNode(spine, "BIP01 SPINE1", 0.f, 16.f, 0.f);
  if(withExtraDescendants)
    (void)addNode(spine1, "AUX_SPINE1_QUIVER", 6.f, 4.f, -8.f);
  const int16_t spine2 = addNode(spine1, "BIP01 SPINE2", 0.f, 18.f, 0.f);
  const int16_t neck   = addNode(spine2, "BIP01 NECK", 0.f, 14.f, 0.f);
  (void)addNode(neck, "BIP01 HEAD", 0.f, 14.f, 0.f);

  const int16_t lClav  = addNode(spine2, "BIP01 L CLAVICLE", 6.f, 0.f, 0.f);
  const int16_t lUpper = addNode(lClav,  "BIP01 L UPPERARM", 14.f, 0.f, 0.f);
  const int16_t lFore  = addNode(lUpper, "BIP01 L FOREARM",  24.f, -4.f, 2.f);
  const int16_t lHand  = addNode(lFore,  "BIP01 L HAND",     22.f, -4.f, 2.f);
  (void)addNode(lHand, "ZS_LEFTHAND", 2.f, 0.f, 0.f);

  const int16_t rClav  = addNode(spine2, "BIP01 R CLAVICLE", -6.f, 0.f, 0.f);
  const int16_t rUpper = addNode(rClav,  "BIP01 R UPPERARM", -14.f, 0.f, 0.f);
  const int16_t rFore  = addNode(rUpper, "BIP01 R FOREARM",  -24.f, -4.f, 2.f);
  const int16_t rHand  = addNode(rFore,  "BIP01 R HAND",     -22.f, -4.f, 2.f);
  (void)addNode(rHand, "ZS_RIGHTHAND", -2.f, 0.f, 0.f);

  if(withLegs) {
    auto addLeg = [&](const char* side, float sgn) {
      const std::string pfx = std::string("BIP01 ") + side + " ";
      const std::string aux = std::string("AUX_") + side + "_";
      const int16_t th = addNode(pelvis, (pfx + "THIGH").c_str(), sgn * 10.f, 0.f, 0.f);
      if(withExtraDescendants)
        (void)addNode(th, (aux + "THIGH_TWIST").c_str(), 0.f, -18.f, 0.f);
      const int16_t cf = addNode(th, (pfx + "CALF").c_str(), 0.f, -37.f, 10.f);
      if(withExtraDescendants) {
        const int16_t greave = addNode(cf, (aux + "CALF_GREAVE").c_str(), 0.f, -18.f, 2.f);
        (void)addNode(greave, (aux + "CALF_BUCKLE").c_str(), sgn * 2.f, -4.f, 1.f);
        }
      const int16_t ft = addNode(cf, (pfx + "FOOT").c_str(), 0.f, -37.f, -10.f);
      if(withExtraDescendants)
        (void)addNode(ft, (aux + "FOOT_SPUR").c_str(), 0.f, 2.f, -6.f);
      if(withToes) {
        const int16_t toe = addNode(ft, (pfx + "TOE0").c_str(), 0.f, -12.f, 15.f);
        if(withExtraDescendants)
          (void)addNode(toe, (aux + "TOE_CAP").c_str(), 0.f, 0.f, 4.f);
        }
      };
    addLeg("L",  1.f);
    addLeg("R", -1.f);
    }

  const size_t initialBones = std::min(totalBones, MaxSkeletalNodes);
  while(src.nodes.size() < initialBones) {
    asset::ModelHierarchyNode extra{};
    extra.parent_index = spine2;
    extra.name         = "EXTRA_BONE_" + std::to_string(src.nodes.size());
    extra.transform    = toAssetMat4(makeOffset(0.f, 1.f, 0.f));
    src.nodes.push_back(std::move(extra));
    }

  src.bbox.min       = {-40.f, 0.f, -40.f};
  src.bbox.max       = { 40.f, 160.f, 40.f};
  src.collision_bbox = src.bbox;
  Skeleton sk(src, nullptr, name);

  if(totalBones > sk.nodes.size()) {
    const size_t spine2Idx = size_t(spine2);
    sk.nodes.reserve(totalBones);
    sk.tr.reserve(totalBones);
    while(sk.nodes.size() < totalBones) {
      Skeleton::Node extra{};
      extra.parent = spine2Idx;
      extra.tr     = makeOffset(0.f, 1.f, 0.f);
      extra.name   = "EXTRA_BONE_" + std::to_string(sk.nodes.size());
      sk.tr.push_back(sk.tr[spine2Idx] * extra.tr);
      sk.nodes.push_back(std::move(extra));
      }
    }
  return sk;
  }

// Valid humanoid skeleton where children precede parents (ordered == false) and right-leg indices precede left-leg indices.
Skeleton makeUnorderedHumanoidSkeleton(std::string_view name) {
  struct RawNode final {
    const char*        name;
    int                logicalParent;
    Tempest::Vec3      offset;
    };
  // Logical indices 0..22 in unordered storage order:
  // Right leg (children first), left leg (children first), upper body (children first), root last.
  const RawNode raw[] = {
    {"AUX_R_FOOT_SPUR",     3, {0.f,  2.f, -6.f}},   // 0
    {"BIP01 R TOE0",        3, {0.f, -12.f, 15.f}},  // 1
    {"AUX_R_CALF_GREAVE",   4, {0.f, -18.f,  2.f}},  // 2
    {"BIP01 R FOOT",        4, {0.f, -37.f, -10.f}}, // 3
    {"BIP01 R CALF",        6, {0.f, -37.f, 10.f}},  // 4
    {"AUX_R_THIGH_TWIST",   6, {0.f, -18.f,  0.f}},  // 5
    {"BIP01 R THIGH",      19, {-10.f, 0.f,  0.f}},  // 6
    {"AUX_L_FOOT_SPUR",    10, {0.f,  2.f, -6.f}},   // 7
    {"BIP01 L TOE0",       10, {0.f, -12.f, 15.f}},  // 8
    {"AUX_L_CALF_GREAVE",  11, {0.f, -18.f,  2.f}},  // 9
    {"BIP01 L FOOT",       11, {0.f, -37.f, -10.f}}, // 10
    {"BIP01 L CALF",       13, {0.f, -37.f, 10.f}},  // 11
    {"AUX_L_THIGH_TWIST",  13, {0.f, -18.f,  0.f}},  // 12
    {"BIP01 L THIGH",      19, {10.f,  0.f,  0.f}},  // 13
    {"BIP01 R UPPERARM",   16, {-20.f, 0.f,  0.f}},  // 14
    {"BIP01 L UPPERARM",   16, {20.f,  0.f,  0.f}},  // 15
    {"BIP01 SPINE2",       17, {0.f, 18.f,  0.f}},   // 16
    {"BIP01 SPINE1",       18, {0.f, 16.f,  0.f}},   // 17
    {"BIP01 SPINE",        19, {0.f,  8.f,  0.f}},   // 18
    {"BIP01 PELVIS",       20, {0.f, 86.f,  0.f}},   // 19
    {"BIP01",              -1, {0.f,  0.f,  0.f}},   // 20
    {"AUX_SPINE_BELT",     18, {0.f,  2.f,  4.f}},   // 21
    {"AUX_SPINE1_QUIVER",  17, {6.f,  4.f, -8.f}},   // 22
    };

  asset::ModelHierarchy src{};
  src.nodes.reserve(sizeof(raw) / sizeof(raw[0]));
  for(const auto& r : raw) {
    asset::ModelHierarchyNode n{};
    n.name         = r.name;
    n.parent_index = int16_t(r.logicalParent);
    n.transform    = toAssetMat4(makeOffset(r.offset.x, r.offset.y, r.offset.z));
    src.nodes.push_back(std::move(n));
    }
  src.bbox.min       = {-40.f, 0.f, -40.f};
  src.bbox.max       = { 40.f, 160.f, 40.f};
  src.collision_bbox = src.bbox;
  Skeleton sk(src, nullptr, name);
  require(!sk.ordered, "unordered humanoid fixture must set ordered == false");
  return sk;
  }

struct WalkFixture final {
  Skeleton                             skeleton;
  std::vector<asset::AnimationSample>  base;
  Animation::Sequence                  sequence;
  size_t                               rootIdx   = size_t(-1);
  size_t                               lThighIdx = size_t(-1);
  size_t                               lCalfIdx  = size_t(-1);
  size_t                               lFootIdx  = size_t(-1);
  size_t                               lToeIdx   = size_t(-1);
  size_t                               rThighIdx = size_t(-1);
  size_t                               rCalfIdx  = size_t(-1);
  size_t                               rFootIdx  = size_t(-1);
  size_t                               rToeIdx   = size_t(-1);

  explicit WalkFixture(Skeleton sk, bool includeAllNodes = true)
    : skeleton(std::move(sk)) {
    rootIdx   = skeleton.findNode("BIP01");
    lThighIdx = skeleton.findNode("BIP01 L THIGH");
    lCalfIdx  = skeleton.findNode("BIP01 L CALF");
    lFootIdx  = skeleton.findNode("BIP01 L FOOT");
    lToeIdx   = skeleton.findNode("BIP01 L TOE0");
    rThighIdx = skeleton.findNode("BIP01 R THIGH");
    rCalfIdx  = skeleton.findNode("BIP01 R CALF");
    rFootIdx  = skeleton.findNode("BIP01 R FOOT");
    rToeIdx   = skeleton.findNode("BIP01 R TOE0");

    for(const auto& node : skeleton.nodes) {
      asset::AnimationSample sample;
      sample.position = {node.tr.at(3, 0), node.tr.at(3, 1), node.tr.at(3, 2)};
      sample.rotation = {1.f, 0.f, 0.f, 0.f};
      base.push_back(sample);
      }

    sequence.data = std::make_shared<Animation::AnimData>();
    auto& data     = *sequence.data;
    data.numFrames = 9;
    data.fpsRate   = 8.f;
    data.moveTr    = {0.f, 0.f, 100.f};
    data.hasMoveTr = true;

    for(size_t bone = 0; bone < base.size(); ++bone) {
      // Optionally leave AUX_* descendants out of seqNode to exercise the non-stepped stance-retention branch.
      if(!includeAllNodes && skeleton.nodes[bone].name.rfind("AUX_", 0) == 0)
        continue;
      data.nodeIndex.push_back(uint32_t(bone));
      }

    for(size_t frame = 0; frame < data.numFrames; ++frame) {
      const float angle = 2.f * kPi * float(frame) / float(data.numFrames - 1);
      for(const uint32_t boneIdx : data.nodeIndex) {
        const size_t bone = size_t(boneIdx);
        auto sample = base[bone];
        float bend = 0.f;
        if(bone == lThighIdx || bone == rThighIdx)
          bend = 0.24f * std::sin(angle + (bone == rThighIdx ? kPi : 0.f));
        if(bone == lCalfIdx || bone == rCalfIdx)
          bend = -0.18f * std::max(0.f, std::sin(angle + (bone == rCalfIdx ? kPi : 0.f)));
        sample.rotation = {std::cos(bend * 0.5f), std::sin(bend * 0.5f), 0.f, 0.f};
        if(bone == rootIdx)
          sample.position.y -= 2.f * (1.f - std::cos(2.f * angle));
        data.samples.push_back(sample);
        }
      if(frame + 1 < data.numFrames)
        data.tr.push_back({0.f, 0.f, 100.f * float(frame) / float(data.numFrames - 1)});
      }
    }

  std::vector<Tempest::Matrix4x4> pose(const Tempest::Matrix4x4& object) const {
    std::vector<Tempest::Matrix4x4> result(base.size());
    if(skeleton.ordered) {
      for(size_t i = 0; i < base.size(); ++i) {
        const auto parent = skeleton.nodes[i].parent;
        result[i] = (parent < result.size() ? result[parent] : object) * mkMatrix(base[i]);
        }
      } else {
      std::vector<uint8_t> done(base.size(), 0);
      auto eval = [&](auto& self, size_t i) -> void {
        if(done[i])
          return;
        const size_t p = skeleton.nodes[i].parent;
        if(p < base.size()) {
          self(self, p);
          result[i] = result[p] * mkMatrix(base[i]);
          } else {
          result[i] = object * mkMatrix(base[i]);
          }
        done[i] = 1;
        };
      for(size_t i = 0; i < base.size(); ++i)
        eval(eval, i);
      }
    return result;
    }
  };

void testFootprintAndAllocationSharing() {
  require(sizeof(AimWalk) < sizeof(BaselineAimWalk),
          "sizeof(AimWalk) must be strictly smaller than pre-change BaselineAimWalk");
  require(sizeof(BaselineAimWalk) - sizeof(AimWalk) >= 384,
          "AimWalk must shed 10 inline std::vector<size_t> headers plus 19 bone indices and raw Skeleton*");

  const Skeleton skel45  = makeHumanoidSkeleton(45, "AIMWALK_HUM_45.MDS");
  const Skeleton skel65  = makeHumanoidSkeleton(65, "AIMWALK_HUM_65.MDS");
  const Skeleton skelBad = makeHumanoidSkeleton(24, "AIMWALK_NOLEGS.MDS", false, false, false);

  require(skel45.aimWalkRigCache().cachedBytes() == 0,
          "fresh 45-bone Skeleton must start with 0 cached AimWalk bytes");
  require(skel65.aimWalkRigCache().cachedBytes() == 0,
          "fresh 65-bone Skeleton must start with 0 cached AimWalk bytes");
  require(skelBad.aimWalkRigCache().cachedBytes() == 0,
          "fresh incompatible Skeleton must start with 0 cached AimWalk bytes");

  const size_t baseCpu45 = skel45.probeCpuBytes();
  const size_t baseCpu65 = skel65.probeCpuBytes();

  // Unbound defaults
  AimWalk wUnbound;
  require(!wUnbound.isValid() && !wUnbound.isActive() && !wUnbound.isStopping() &&
          !wUnbound.needsApply() && AimWalkRigContract::rigPtr(wUnbound) == nullptr,
          "default AimWalk must be unbound and invalid");
  require(wUnbound.blendWeight() == 0.f && wUnbound.lowered() == 0.f,
          "default AimWalk getters must be zero");
  require(vec3Exact(wUnbound.move(33), Tempest::Vec3{}),
          "default AimWalk::move() must return zero");
  Tempest::Vec3 pt{1.f, 2.f, 3.f};
  require(!wUnbound.stanceFoot(0, pt) && !wUnbound.stanceFoot(1, pt),
          "default AimWalk::stanceFoot() must return false");

  // Cold first bind on 45-bone humanoid
  AimWalk w45_1;
  uint64_t cold45Allocs = 0, cold45Bytes = 0;
  {
    ScopedAllocCounter counter(cold45Allocs, cold45Bytes);
    w45_1.setSkeleton(&skel45);
  }
  require(w45_1.isValid() && AimWalkRigContract::rigPtr(w45_1) != nullptr,
          "45-bone humanoid must build valid AimWalk::Rig");
  const size_t rigBytes45 = skel45.aimWalkRigCache().cachedBytes();
  require(rigBytes45 > 0 && rigBytes45 < 2048,
          "compact AimWalk::Rig for 45 bones must stay < 2 KiB");
  require(skel45.probeCpuBytes() == baseCpu45 + rigBytes45,
          "Skeleton::probeCpuBytes() must account for aimWalkRigCache().cachedBytes()");

  // Warm bind on 45-bone humanoid -> 0 heap allocations, exact Rig* sharing
  AimWalk w45_2;
  uint64_t warm45Allocs = 0, warm45Bytes = 0;
  {
    ScopedAllocCounter counter(warm45Allocs, warm45Bytes);
    w45_2.setSkeleton(&skel45);
  }
  if(kCanCountAllocs) {
    require(warm45Allocs == 0 && warm45Bytes == 0,
            "warm AimWalk::setSkeleton on cached 45-bone skeleton must perform 0 heap allocations");
    }
  require(AimWalkRigContract::rigPtr(w45_2) == AimWalkRigContract::rigPtr(w45_1),
          "second AimWalk bound to same Skeleton must share exact Rig pointer");
  require(skel45.aimWalkRigCache().cachedBytes() == rigBytes45,
          "repeated binds must not grow cached Rig memory");

  // Multiple Pose instances keep ArcheryIkState unallocated while idle, share Skeleton's cached AimWalk::Rig*
  // once active, and same-skeleton Pose::setSkeleton() does 0 allocs
  Pose p1, p2;
  p1.setSkeleton(&skel45);
  p2.setSkeleton(&skel45);
  require(!p1.hasArcheryIkAllocated() && !p2.hasArcheryIkAllocated(),
          "Pose::setSkeleton must keep ArcheryIkState unallocated");
  require(p1.isAimWalkValid() && p2.isAimWalkValid(),
          "Pose bound to 45-bone rig must report isAimWalkValid()");
  require(!p1.hasArcheryIkAllocated() && !p2.hasArcheryIkAllocated(),
          "Pose::isAimWalkValid() must not allocate ArcheryIkState");
  uint64_t poseSameAllocs = 0, poseSameBytes = 0;
  {
    ScopedAllocCounter counter(poseSameAllocs, poseSameBytes);
    p1.setSkeleton(&skel45);
  }
  if(kCanCountAllocs) {
    require(poseSameAllocs == 0 && poseSameBytes == 0,
            "same-skeleton Pose::setSkeleton fast path must perform 0 total heap allocations");
    }

  // Bound-idle AimWalk copy ctor & copy assignment -> 0 total heap allocations
  AimWalk wCopyCtor(w45_1);
  require(AimWalkRigContract::rigPtr(wCopyCtor) == AimWalkRigContract::rigPtr(w45_1),
          "AimWalk copy ctor must share Rig pointer");
  AimWalk wCopyAssign;
  uint64_t after45CopyAllocs = 0, after45CopyBytes = 0;
  {
    ScopedAllocCounter counter(after45CopyAllocs, after45CopyBytes);
    wCopyAssign = w45_1;
  }
  if(kCanCountAllocs) {
    require(after45CopyAllocs == 0 && after45CopyBytes == 0,
            "bound-idle AimWalk value copy must perform 0 heap allocations");
    }
  require(AimWalkRigContract::rigPtr(wCopyAssign) == AimWalkRigContract::rigPtr(w45_1),
          "AimWalk copy assignment must share Rig pointer");

  // Pose copy ctor & bound-idle Pose copy assignment with reused BoneSlab
  Pose pCopyCtor(p1);
  require(!pCopyCtor.hasArcheryIkAllocated() && pCopyCtor.isAimWalkValid(),
          "bound-idle Pose copy ctor must keep ArcheryIkState unallocated and valid");
  uint64_t poseAssignAllocs = 0, poseAssignBytes = 0;
  {
    ScopedAllocCounter counter(poseAssignAllocs, poseAssignBytes);
    p2 = p1;
  }
  if(kCanCountAllocs) {
    require(poseAssignAllocs == 0 && poseAssignBytes == 0,
            "bound-idle Pose copy assignment with reused BoneSlab must perform 0 total heap allocations");
    }
  require(!p2.hasArcheryIkAllocated() && p2.isAimWalkValid(),
          "bound-idle Pose copy assignment must keep ArcheryIkState unallocated and valid");

  // Active Pose instances & copies share Skeleton's cached AimWalk::Rig*
  {
    const WalkFixture fxShare(makeHumanoidSkeleton(45, "AIMWALK_SHARE_45.MDS"), true);
    AimWalk wRef;
    wRef.setSkeleton(&fxShare.skeleton);
    Pose pActive1, pActive2;
    pActive1.setSkeleton(&fxShare.skeleton);
    pActive2.setSkeleton(&fxShare.skeleton);
    AimWalk::Input win{};
    win.active = true;
    win.legs   = &fxShare.sequence;
    win.walk   = 1.f;
    win.dt     = 33;
    require(pActive1.updateAimWalk(win) && pActive2.updateAimWalk(win),
            "active Pose::updateAimWalk must allocate and activate AimWalk");
    require(pActive1.hasArcheryIkAllocated() && pActive2.hasArcheryIkAllocated(),
            "active Pose::updateAimWalk must allocate ArcheryIkState");
    require(AimWalkRigContract::rigPtr(pActive1.aimWalk()) == AimWalkRigContract::rigPtr(wRef) &&
            AimWalkRigContract::rigPtr(pActive2.aimWalk()) == AimWalkRigContract::rigPtr(wRef),
            "active Pose::aimWalk() must share Skeleton's cached AimWalk::Rig across instances");
    Pose pActiveCopy(pActive1);
    require(pActiveCopy.hasArcheryIkAllocated() &&
            AimWalkRigContract::rigPtr(pActiveCopy.aimWalk()) == AimWalkRigContract::rigPtr(pActive1.aimWalk()),
            "active Pose copy ctor must share AimWalk::Rig pointer");
    Pose pActiveAssign;
    pActiveAssign = pActive1;
    require(pActiveAssign.hasArcheryIkAllocated() &&
            AimWalkRigContract::rigPtr(pActiveAssign.aimWalk()) == AimWalkRigContract::rigPtr(pActive1.aimWalk()),
            "active Pose copy assignment must share AimWalk::Rig pointer");
  }

  // Cold & warm 65-bone bind
  AimWalk w65_1, w65_2;
  uint64_t cold65Allocs = 0, cold65Bytes = 0;
  {
    ScopedAllocCounter counter(cold65Allocs, cold65Bytes);
    w65_1.setSkeleton(&skel65);
  }
  require(w65_1.isValid() && AimWalkRigContract::rigPtr(w65_1) != nullptr,
          "65-bone humanoid must build valid AimWalk::Rig");
  const size_t rigBytes65 = skel65.aimWalkRigCache().cachedBytes();
  require(rigBytes65 > 0 && rigBytes65 < 2560, "compact 65-bone AimWalk::Rig must stay < 2.5 KiB");
  require(skel65.probeCpuBytes() == baseCpu65 + rigBytes65,
          "65-bone Skeleton::probeCpuBytes() must account for aimWalkRigCache().cachedBytes()");

  uint64_t warm65Allocs = 0, warm65Bytes = 0;
  {
    ScopedAllocCounter counter(warm65Allocs, warm65Bytes);
    w65_2.setSkeleton(&skel65);
  }
  if(kCanCountAllocs) {
    require(warm65Allocs == 0 && warm65Bytes == 0,
            "warm AimWalk::setSkeleton on cached 65-bone skeleton must perform 0 heap allocations");
    }
  require(AimWalkRigContract::rigPtr(w65_2) == AimWalkRigContract::rigPtr(w65_1),
          "second AimWalk bound to same 65-bone Skeleton must share exact Rig pointer");

  // Incompatible skeleton: 0 heap allocations on 1st AND repeated calls
  AimWalk wBad1, wBad2;
  uint64_t badFirstAllocs = 0, badFirstBytes = 0;
  {
    ScopedAllocCounter counter(badFirstAllocs, badFirstBytes);
    wBad1.setSkeleton(&skelBad);
  }
  uint64_t badWarmAllocs = 0, badWarmBytes = 0;
  {
    ScopedAllocCounter counter(badWarmAllocs, badWarmBytes);
    wBad2.setSkeleton(&skelBad);
  }
  if(kCanCountAllocs) {
    require(badFirstAllocs == 0 && badFirstBytes == 0,
            "first setSkeleton on incompatible skeleton must perform 0 heap allocations");
    require(badWarmAllocs == 0 && badWarmBytes == 0,
            "repeated setSkeleton on incompatible skeleton must perform 0 heap allocations");
    }
  require(!wBad1.isValid() && AimWalkRigContract::rigPtr(wBad1) == nullptr,
          "incompatible skeleton must keep AimWalk invalid with null rig");
  require(skelBad.aimWalkRigCache().cachedBytes() == 0,
          "incompatible skeleton must leave aimWalkRigCache().cachedBytes() == 0");

  // Paired before/after allocation counts comparing BaselineAimWalk vs AimWalk
  BaselineAimWalk base45_1, base45_2;
  uint64_t base45BindAllocs = 0, base45BindBytes = 0;
  {
    ScopedAllocCounter counter(base45BindAllocs, base45BindBytes);
    base45_1.setSkeleton(&skel45);
  }
  uint64_t base45CopyAllocs = 0, base45CopyBytes = 0;
  {
    ScopedAllocCounter counter(base45CopyAllocs, base45CopyBytes);
    base45_2 = base45_1;
  }

  BaselineAimWalk base65_1, base65_2;
  uint64_t base65BindAllocs = 0, base65BindBytes = 0;
  {
    ScopedAllocCounter counter(base65BindAllocs, base65BindBytes);
    base65_1.setSkeleton(&skel65);
  }
  uint64_t base65CopyAllocs = 0, base65CopyBytes = 0;
  {
    ScopedAllocCounter counter(base65CopyAllocs, base65CopyBytes);
    base65_2 = base65_1;
  }

  AimWalk after65Copy;
  uint64_t after65CopyAllocs = 0, after65CopyBytes = 0;
  {
    ScopedAllocCounter counter(after65CopyAllocs, after65CopyBytes);
    after65Copy = w65_1;
  }

  if(kCanCountAllocs) {
    require(base45BindAllocs >= 10 && base45CopyAllocs >= 10,
            "BaselineAimWalk 45-bone bind and copy must allocate >= 10 vector buffers");
    require(base65BindAllocs >= 10 && base65CopyAllocs >= 10,
            "BaselineAimWalk 65-bone bind and copy must allocate >= 10 vector buffers");
    require(after65CopyAllocs == 0 && after65CopyBytes == 0,
            "AimWalk 65-bone value copy must perform 0 heap allocations");
    }

  std::printf("AimWalk footprint: sizeof(BaselineAimWalk)=%zu B -> sizeof(AimWalk)=%zu B | "
              "sizeof(Pose)=%zu B | sizeof(XsomaPose)=%zu B | Rig45=%zu B | Rig65=%zu B\n",
              sizeof(BaselineAimWalk), sizeof(AimWalk), sizeof(Pose), sizeof(XsomaPose), rigBytes45, rigBytes65);
  std::printf("AimWalk allocs [humanoid45] before(bind=%llu/%llu B, copy=%llu/%llu B) | "
              "after(cold=%llu/%llu B, warm=%llu/%llu B, copy=%llu/%llu B)\n",
              static_cast<unsigned long long>(base45BindAllocs), static_cast<unsigned long long>(base45BindBytes),
              static_cast<unsigned long long>(base45CopyAllocs), static_cast<unsigned long long>(base45CopyBytes),
              static_cast<unsigned long long>(cold45Allocs),     static_cast<unsigned long long>(cold45Bytes),
              static_cast<unsigned long long>(warm45Allocs),     static_cast<unsigned long long>(warm45Bytes),
              static_cast<unsigned long long>(after45CopyAllocs),static_cast<unsigned long long>(after45CopyBytes));
  std::printf("AimWalk allocs [humanoid65] before(bind=%llu/%llu B, copy=%llu/%llu B) | "
              "after(cold=%llu/%llu B, warm=%llu/%llu B, copy=%llu/%llu B)\n",
              static_cast<unsigned long long>(base65BindAllocs), static_cast<unsigned long long>(base65BindBytes),
              static_cast<unsigned long long>(base65CopyAllocs), static_cast<unsigned long long>(base65CopyBytes),
              static_cast<unsigned long long>(cold65Allocs),     static_cast<unsigned long long>(cold65Bytes),
              static_cast<unsigned long long>(warm65Allocs),     static_cast<unsigned long long>(warm65Bytes),
              static_cast<unsigned long long>(after65CopyAllocs),static_cast<unsigned long long>(after65CopyBytes));
  }

void runPairedAimWalkScenario(const WalkFixture& fx, const char* label) {
  constexpr uint64_t FrameMs = 33;

  for(float dir : {1.f, -1.f}) {
    for(bool blocked : {false, true}) {
      AimWalk         after;
      BaselineAimWalk before;
      after.setSkeleton(&fx.skeleton);
      before.setSkeleton(&fx.skeleton);
      require(after.isValid() && before.isValid(), label);

      auto stepBoth = [&](float walkDir, bool isBlocked, bool active,
                          const Tempest::Matrix4x4& obj, int rebuilds) {
        AimWalk::Input in{};
        in.active  = active;
        in.legs    = &fx.sequence;
        in.walk    = walkDir;
        in.blocked = isBlocked;
        in.dt      = FrameMs;

        const bool chAfter  = after.update(in);
        const bool chBefore = before.update(in);
        require(chAfter == chBefore, label);
        require(after.isActive() == before.isActive() &&
                after.isStopping() == before.isStopping() &&
                after.needsApply() == before.needsApply() &&
                after.blendWeight() == before.blendWeight(),
                label);
        require(vec3Exact(after.move(FrameMs), before.move(FrameMs)), label);

        for(int r = 0; r < rebuilds; ++r) {
          auto trA = fx.pose(obj);
          auto trB = trA;

          after.apply(trA.data(), trA.size(), fx.base.data(), obj);
          before.apply(trB.data(), trB.size(), fx.base.data(), obj);

          for(size_t i = 0; i < trA.size(); ++i) {
            require(matrixFinite(trA[i]), label);
            require(matricesExact(trA[i], trB[i]), label);
            }

          // Exercise stanceFoot, constrainFoot, and captureFootTarget symmetrically
          for(size_t leg = 0; leg < 2; ++leg) {
            Tempest::Vec3 stA{}, stB{};
            const bool hasStA = after.stanceFoot(leg, stA);
            const bool hasStB = before.stanceFoot(leg, stB);
            require(hasStA == hasStB && vec3Exact(stA, stB), label);

            const size_t footIdx = leg == 0 ? fx.lFootIdx : fx.rFootIdx;
            Tempest::Vec3 targetA = IkMath::position(trA[footIdx]) + Tempest::Vec3(0.f, -3.f, 0.f);
            Tempest::Vec3 targetB = targetA;
            after.constrainFoot(leg, targetA);
            before.constrainFoot(leg, targetB);
            require(vec3Exact(targetA, targetB), label);

            const Tempest::Vec3 shown = targetA + Tempest::Vec3(0.f, 1.5f, 0.f);
            after.captureFootTarget(leg, targetA, shown);
            before.captureFootTarget(leg, targetB, shown);
            }

          after.captureFeet(trA.data(), trA.size());
          before.captureFeet(trB.data(), trB.size());

          AimWalk::Probe pa{}, pb{};
          after.probe(pa);
          before.probe(pb);
          require(probesExact(pa, pb), label);
          require(after.lowered() == before.lowered(), label);
          }
        };

      const auto obj0 = objectAt({120.f, 15.f, -80.f}, 0.45f);
      // Warm-up walk (exercise repeated rebuilds)
      for(int f = 0; f < 36; ++f)
        stepBoth(dir, false, true, obj0, (f % 7 == 0) ? 2 : 1);
      // Stop phase
      for(int f = 0; f < 24; ++f)
        stepBoth(blocked ? dir : 0.f, blocked, true, obj0, 1);
      // Settled stance turn
      const auto objTurned = objectAt({120.f, 15.f, -80.f}, 0.45f + kPi * 0.5f);
      for(int f = 0; f < 6; ++f)
        stepBoth(0.f, false, true, objTurned, 1);
      // Resume opposite direction then leave manual aim
      for(int f = 0; f < 8; ++f)
        stepBoth(-dir, false, true, objTurned, 1);
      for(int f = 0; f < 16; ++f)
        stepBoth(0.f, false, false, objTurned, 1);
      }
    }
  }

void testSubtreeAndFunctionalParity() {
  // 1. Bit-for-bit parity against BaselineAimWalk across ordered, unordered, no-toe, extra-bone, and 110-bone skeletons
  {
    const WalkFixture ordered45(makeHumanoidSkeleton(45, "AIMWALK_PARITY_45.MDS", true, true), true);
    runPairedAimWalkScenario(ordered45, "45-bone ordered humanoid bit-for-bit parity");

    const WalkFixture partialNodes(makeHumanoidSkeleton(45, "AIMWALK_PARITY_PARTIAL.MDS", true, true), false);
    runPairedAimWalkScenario(partialNodes, "45-bone partial seqNode descendant parity");

    const WalkFixture unordered(makeUnorderedHumanoidSkeleton("AIMWALK_PARITY_UNORDERED.MDS"), true);
    runPairedAimWalkScenario(unordered, "unordered (ordered == false, R-before-L) humanoid parity");

    const WalkFixture noToes(makeHumanoidSkeleton(45, "AIMWALK_PARITY_NOTOE.MDS", false, true), true);
    runPairedAimWalkScenario(noToes, "no-toe humanoid parity");

    const WalkFixture extra110(makeHumanoidSkeleton(110, "AIMWALK_PARITY_110.MDS", true, true), true);
    runPairedAimWalkScenario(extra110, "110-bone humanoid parity");

    const WalkFixture stackBoundary256(makeHumanoidSkeleton(256, "AIMWALK_PARITY_256.MDS", true, true), true);
    runPairedAimWalkScenario(stackBoundary256, "256-bone stackDepths boundary parity");

    const WalkFixture heapFallback257(makeHumanoidSkeleton(257, "AIMWALK_PARITY_257.MDS", true, true), true);
    runPairedAimWalkScenario(heapFallback257, "257-bone heapDepths fallback parity");
  }

  // 2. Full AimWalk + FootIk integration (walk -> stop -> settled 90-degree turn)
  {
    const WalkFixture fx(makeHumanoidSkeleton(45, "AIMWALK_FOOTIK_INT.MDS", true, true), true);
    AimWalk walk;
    FootIk  ik;
    walk.setSkeleton(&fx.skeleton);
    ik.setSkeleton(&fx.skeleton);
    require(walk.isValid() && ik.isValid(), "AimWalk + FootIk integration bind must succeed");

    constexpr uint64_t FrameMs = 33;
    Tempest::Matrix4x4 obj     = objectAt({0.f, 0.f, 0.f}, 0.f);
    Tempest::Vec3      bodyOff = {0.f, 0.f, 0.f};
    std::vector<Tempest::Matrix4x4> palette;

    auto stepActor = [&](float dir, bool blocked, bool active, int rebuilds = 1) {
      AimWalk::Input win{};
      win.active  = active;
      win.legs    = &fx.sequence;
      win.walk    = dir;
      win.blocked = blocked;
      win.dt      = FrameMs;
      const bool changed = walk.update(win);

      FootIk::Input fin{};
      fin.enable = true;
      fin.floorY = obj.at(3, 1);
      fin.crouch = 8.f;
      fin.dt     = FrameMs;
      for(size_t leg = 0; leg < 2; ++leg) {
        fin.ground[leg].hasCol = true;
        fin.ground[leg].toeCol = true;
        fin.ground[leg].y      = fin.floorY;
        fin.ground[leg].toeY   = fin.floorY;
        }
      ik.update(fin);

      for(int r = 0; r < rebuilds; ++r) {
        palette = fx.pose(obj);
        walk.apply(palette.data(), palette.size(), fx.base.data(), obj);
        ik.apply(palette.data(), palette.size(), obj.at(3, 1), bodyOff, &walk);
        walk.captureFeet(palette.data(), palette.size());
        }
      return changed;
      };

    for(int f = 0; f < 40; ++f)
      stepActor(1.f, false, true);
    near(walk.blendWeight(), 1.f, 1e-4f, "walk must reach full blend weight before stop");

    for(int f = 0; f < 24; ++f) {
      stepActor(0.f, false, true);
      near(walk.move(FrameMs), Tempest::Vec3{}, 1e-4f, "stopping must not emit root motion");
      }
    require(!walk.isStopping() && !walk.isActive(),
            "settled stop must release AimWalk to ordinary stance");

    const Tempest::Vec3 lBefore = IkMath::position(palette[fx.lFootIdx]);
    const Tempest::Vec3 rBefore = IkMath::position(palette[fx.rFootIdx]);
    obj     = objectAt({}, kPi * 0.5f);
    bodyOff = rotated({0.f, 0.f, 0.f}, kPi * 0.5f);
    for(int f = 0; f < 10; ++f)
      require(!stepActor(0.f, false, true), "turning in settled manual aim must not reactivate AimWalk");
    const Tempest::Vec3 lAfter = IkMath::position(palette[fx.lFootIdx]);
    const Tempest::Vec3 rAfter = IkMath::position(palette[fx.rFootIdx]);
    const Tempest::Vec3 lExp   = rotated(lBefore, kPi * 0.5f);
    const Tempest::Vec3 rExp   = rotated(rBefore, kPi * 0.5f);
    near({lAfter.x, 0.f, lAfter.z}, {lExp.x, 0.f, lExp.z}, 0.1f,
         "settled left foot must turn with model and FootIk");
    near({rAfter.x, 0.f, rAfter.z}, {rExp.x, 0.f, rExp.z}, 0.1f,
         "settled right foot must turn with model and FootIk");
  }

  // 3. Pose::updateAimWalk, Pose::animMoveSpeed, and Pose::save / Pose::load zero-impact round-trip
  {
    const WalkFixture fx(makeHumanoidSkeleton(45, "AIMWALK_POSE_SAVE.MDS", true, true), true);
    AnimationSolver solver;
    solver.setSkeleton(&fx.skeleton);

    const Tempest::Matrix4x4 obj = objectAt({300.f, 20.f, -150.f}, 0.7f);

    Pose pIdle;
    pIdle.setSkeleton(&fx.skeleton);
    pIdle.setObjectMatrix(obj, true);
    pIdle.update(1000, true);

    std::vector<uint8_t> idleBytes;
    {
      Tempest::MemWriter writer(idleBytes);
      Serialize out(writer);
      out.setEntry("pose");
      pIdle.save(out);
    }

    Pose pActive;
    pActive.setSkeleton(&fx.skeleton);
    pActive.setObjectMatrix(obj, true);
    pActive.update(1000, true);

    AimWalk::Input win{};
    win.active = true;
    win.legs   = &fx.sequence;
    win.walk   = 1.f;
    win.dt     = 33;
    for(int step = 0; step < 12; ++step) {
      require(pActive.updateAimWalk(win), "Pose::updateAimWalk must advance active walk");
      const Tempest::Vec3 expectedMove = pActive.aimWalk().move(33);
      require(expectedMove.z > 0.f, "active Pose::aimWalk() must produce forward root motion");
      near(pActive.animMoveSpeed(uint64_t(1000 + step * 33), 33), expectedMove, 1e-4f,
           "Pose::animMoveSpeed must match AimWalk::move during manual aim walk");
      }

    // Save active Pose and verify Pose::load preserves bone transforms without persisting transient AimWalk state
    std::vector<uint8_t> activeBytes;
    {
      Tempest::MemWriter writer(activeBytes);
      Serialize out(writer);
      out.setEntry("pose");
      pActive.save(out);
    }
    {
      Tempest::MemReader idleReader(idleBytes);
      Serialize          idleIn(idleReader);
      Tempest::MemReader activeReader(activeBytes);
      Serialize          activeIn(activeReader);
      const auto idleSize   = idleIn.entrySize("pose");
      const auto activeSize = activeIn.entrySize("pose");
      require(idleSize.has_value() && activeSize.has_value() && *idleSize == *activeSize,
              "AimWalk must have zero impact on uncompressed Pose::save entry size");
    }

    Pose pLoaded;
    pLoaded.setSkeleton(&fx.skeleton);
    pLoaded.setObjectMatrix(obj, true);
    {
      Tempest::MemReader reader(activeBytes);
      Serialize in(reader);
      require(in.setEntry("pose"), "saved pose entry must exist");
      pLoaded.load(in, solver);
    }
    require(pLoaded.boneCount() == pActive.boneCount(), "loaded Pose must preserve boneCount");
    for(size_t i = 0; i < pActive.boneCount(); ++i)
      require(matricesExact(pLoaded.bone(i), pActive.bone(i)),
              "loaded Pose must restore saved bone transforms bit-for-bit");
    require(!pLoaded.hasArcheryIkAllocated() &&
            pLoaded.isAimWalkValid() && !pLoaded.aimWalk().isActive() &&
            !pLoaded.aimWalk().isStopping() && pLoaded.aimWalk().blendWeight() == 0.f,
            "loaded Pose must not persist transient AimWalk runtime state");
    require(vec3Exact(pLoaded.animMoveSpeed(1000, 33), Tempest::Vec3{}),
            "loaded idle Pose must report zero animMoveSpeed");
    require(pLoaded.updateAimWalk(win) &&
            AimWalkRigContract::rigPtr(pLoaded.aimWalk()) == AimWalkRigContract::rigPtr(pActive.aimWalk()),
            "reactivated loaded Pose must share Skeleton's cached AimWalk::Rig");

    // Rebinding Pose::aimWalk via setSkeleton(nullptr) -> setSkeleton(&skel) produces exact idle save bytes
    pActive.setSkeleton(nullptr);
    pActive.setSkeleton(&fx.skeleton);
    pActive.setObjectMatrix(obj, true);
    pActive.update(1000, true);
    std::vector<uint8_t> resetBytes;
    {
      Tempest::MemWriter writer(resetBytes);
      Serialize out(writer);
      out.setEntry("pose");
      pActive.save(out);
    }
    require(resetBytes == idleBytes, "reset Pose after AimWalk must serialize identically to fresh idle Pose");
  }
  }

void testLifecycleEdgeCasesAndConcurrency() {
  const Skeleton skel45  = makeHumanoidSkeleton(45, "AIMWALK_LIFE_45.MDS");
  const Skeleton skel65  = makeHumanoidSkeleton(65, "AIMWALK_LIFE_65.MDS");
  const Skeleton skelBad = makeHumanoidSkeleton(24, "AIMWALK_LIFE_BAD.MDS", false, false, false);
  const WalkFixture fx45(skel45, true);

  // 1. Rebinding chain: valid1 -> valid2 -> same -> incompatible -> nullptr clears stale mutable state
  {
    AimWalk w;
    w.setSkeleton(&skel45);
    const void* rig45Ptr = AimWalkRigContract::rigPtr(w);
    require(rig45Ptr != nullptr && w.isValid(), "initial bind must succeed");

    AimWalk::Input in{};
    in.active = true;
    in.legs   = &fx45.sequence;
    in.walk   = 1.f;
    in.dt     = 33;
    for(int i = 0; i < 10; ++i) {
      w.update(in);
      auto tr = fx45.pose(Tempest::Matrix4x4::mkIdentity());
      w.apply(tr.data(), tr.size(), fx45.base.data(), Tempest::Matrix4x4::mkIdentity());
      w.captureFeet(tr.data(), tr.size());
      }
    require(w.isActive() && w.blendWeight() > 0.f && w.needsApply(), "AimWalk must be active before rebind");

    // Same-skeleton rebind: 0 heap allocations, reuses Rig*, clears mutable state
    uint64_t rebindAllocs = 0, rebindBytes = 0;
    {
      ScopedAllocCounter counter(rebindAllocs, rebindBytes);
      w.setSkeleton(&skel45);
    }
    if(kCanCountAllocs)
      require(rebindAllocs == 0 && rebindBytes == 0,
              "same-skeleton AimWalk::setSkeleton must perform 0 heap allocations");
    require(AimWalkRigContract::rigPtr(w) == rig45Ptr, "same-skeleton rebind must reuse Rig pointer");
    require(w.isValid() && !w.isActive() && !w.isStopping() && !w.needsApply() &&
            w.blendWeight() == 0.f && w.lowered() == 0.f && vec3Exact(w.move(33), Tempest::Vec3{}),
            "same-skeleton rebind must clear stale mutable state");

    // Rebind to second valid skeleton
    w.setSkeleton(&skel65);
    require(w.isValid() && AimWalkRigContract::rigPtr(w) != rig45Ptr && !w.isActive(),
            "rebind to second valid skeleton must switch Rig pointer");

    // Rebind to incompatible skeleton
    w.setSkeleton(&skelBad);
    require(!w.isValid() && AimWalkRigContract::rigPtr(w) == nullptr &&
            !w.isActive() && !w.isStopping() && !w.needsApply(),
            "rebind to incompatible skeleton must clear Rig and state");

    // Rebind back to valid then nullptr
    w.setSkeleton(&skel45);
    require(w.isValid(), "rebind back to valid skeleton must succeed");
    w.setSkeleton(nullptr);
    require(!w.isValid() && AimWalkRigContract::rigPtr(w) == nullptr &&
            !w.isActive() && !w.isStopping() && !w.needsApply() && w.blendWeight() == 0.f,
            "rebind to nullptr must reset Rig and state");
  }

  // 2. Active copy & move state isolation (AimWalk and Pose)
  {
    AimWalk wOrig;
    wOrig.setSkeleton(&skel45);
    const void* rigPtr = AimWalkRigContract::rigPtr(wOrig);

    AimWalk::Input inWalk{};
    inWalk.active = true;
    inWalk.legs   = &fx45.sequence;
    inWalk.walk   = 1.f;
    inWalk.dt     = 33;
    for(int i = 0; i < 12; ++i) {
      wOrig.update(inWalk);
      auto tr = fx45.pose(Tempest::Matrix4x4::mkIdentity());
      wOrig.apply(tr.data(), tr.size(), fx45.base.data(), Tempest::Matrix4x4::mkIdentity());
      wOrig.captureFeet(tr.data(), tr.size());
      }

    AimWalk wCopy(wOrig);
    require(AimWalkRigContract::rigPtr(wCopy) == rigPtr, "active AimWalk copy must share Rig pointer");
    AimWalk::Probe pOrigBefore{}, pCopyBefore{};
    wOrig.probe(pOrigBefore);
    wCopy.probe(pCopyBefore);
    require(probesExact(pOrigBefore, pCopyBefore), "active AimWalk copy must preserve Probe state");

    // Mutate copy in reverse; original must stay unaffected
    AimWalk::Input inBack = inWalk;
    inBack.walk = -1.f;
    for(int i = 0; i < 6; ++i)
      wCopy.update(inBack);
    AimWalk::Probe pOrigAfter{}, pCopyAfter{};
    wOrig.probe(pOrigAfter);
    wCopy.probe(pCopyAfter);
    require(probesExact(pOrigBefore, pOrigAfter), "mutating copied AimWalk must not affect original");
    require(pCopyAfter.walk < 0.f && pOrigAfter.walk > 0.f, "copied AimWalk must diverge independently");

    wCopy.setSkeleton(nullptr);
    require(!wCopy.isValid() && wOrig.isValid() && wOrig.isActive(),
            "clearing copied AimWalk must not affect original");

    // Move ctor & move assignment: 0 heap allocations, nulls moved-from rig
    uint64_t moveAllocs = 0, moveBytes = 0;
    AimWalk wMoveSrc = wOrig;
    AimWalk wMoveDst;
    {
      ScopedAllocCounter counter(moveAllocs, moveBytes);
      AimWalk tmp(std::move(wMoveSrc));
      wMoveDst = std::move(tmp);
    }
    if(kCanCountAllocs)
      require(moveAllocs == 0 && moveBytes == 0,
              "AimWalk move ctor & move assignment must perform 0 heap allocations");
    require(AimWalkRigContract::rigPtr(wMoveDst) == rigPtr && wMoveDst.isValid() && wMoveDst.isActive(),
            "moved AimWalk must retain Rig pointer and active state");
    require(!wMoveSrc.isValid() && AimWalkRigContract::rigPtr(wMoveSrc) == nullptr,
            "moved-from AimWalk must null rig");

    // Moved-from AimWalk guard checks after moving from stopping & finishPose states (and after Sequence destruction)
    {
      AimWalk wStopping;
      AimWalk wFinished;
      wStopping.setSkeleton(&skel45);
      wFinished.setSkeleton(&skel45);
      {
        const WalkFixture scopedFx(skel45, true);
        AimWalk::Input inScoped{};
        inScoped.active = true;
        inScoped.legs   = &scopedFx.sequence;
        inScoped.walk   = 1.f;
        inScoped.dt     = 33;

        for(int i = 0; i < 12; ++i) {
          wStopping.update(inScoped);
          wFinished.update(inScoped);
          auto trS = scopedFx.pose(Tempest::Matrix4x4::mkIdentity());
          auto trF = trS;
          wStopping.apply(trS.data(), trS.size(), scopedFx.base.data(), Tempest::Matrix4x4::mkIdentity());
          wFinished.apply(trF.data(), trF.size(), scopedFx.base.data(), Tempest::Matrix4x4::mkIdentity());
          wStopping.captureFeet(trS.data(), trS.size());
          wFinished.captureFeet(trF.data(), trF.size());
          }

        inScoped.walk = 0.f;
        // Advance wStopping into stopping state
        wStopping.update(inScoped);
        auto trS = scopedFx.pose(Tempest::Matrix4x4::mkIdentity());
        wStopping.apply(trS.data(), trS.size(), scopedFx.base.data(), Tempest::Matrix4x4::mkIdentity());
        wStopping.captureFeet(trS.data(), trS.size());
        require(wStopping.isStopping() && wStopping.isActive() && wStopping.blendWeight() > 0.f,
                "fixture must enter stopping state before move");

        // Advance wFinished into finishPose / standing state
        for(int i = 0; i < 15; ++i) {
          wFinished.update(inScoped);
          auto trF = scopedFx.pose(Tempest::Matrix4x4::mkIdentity());
          wFinished.apply(trF.data(), trF.size(), scopedFx.base.data(), Tempest::Matrix4x4::mkIdentity());
          wFinished.captureFeet(trF.data(), trF.size());
          }
        require(!wFinished.isStopping() && wFinished.needsApply(),
                "fixture must enter settled finishPose/standing state before move");

        AimWalk movedFromStop(std::move(wStopping));
        AimWalk movedFromFin;
        movedFromFin = std::move(wFinished);
        require(movedFromStop.isValid() && movedFromStop.isStopping(),
                "move destination must preserve stopping state while Sequence is alive");
        require(movedFromFin.isValid() && movedFromFin.needsApply(),
                "move destination must preserve settled state while Sequence is alive");
      }
      // scopedFx.sequence is now destroyed; moved-from objects must never touch dangling seq or stale scalars.
      const AimWalk* const movedFromList[] = {&wStopping, &wFinished};
      for(const AimWalk* mw : movedFromList) {
        require(!mw->isValid() && AimWalkRigContract::rigPtr(*mw) == nullptr,
                "moved-from AimWalk must be invalid with null rig");
        require(!mw->isActive() && !mw->isStopping() && !mw->needsApply(),
                "moved-from AimWalk must report inactive, non-stopping, and !needsApply");
        require(mw->blendWeight() == 0.f && mw->lowered() == 0.f,
                "moved-from AimWalk blendWeight() and lowered() must be zero");
        require(vec3Exact(mw->move(33), Tempest::Vec3{}),
                "moved-from AimWalk move() must return zero");
        Tempest::Vec3 stancePt{9.f, 8.f, 7.f};
        require(!mw->stanceFoot(0, stancePt) && !mw->stanceFoot(1, stancePt) &&
                vec3Exact(stancePt, Tempest::Vec3{9.f, 8.f, 7.f}),
                "moved-from AimWalk stanceFoot() must return false and leave point unchanged");
        Tempest::Vec3 target{1.f, 2.f, 3.f};
        mw->constrainFoot(0, target);
        mw->constrainFoot(1, target);
        require(vec3Exact(target, Tempest::Vec3{1.f, 2.f, 3.f}),
                "moved-from AimWalk constrainFoot() must leave target unchanged");
        AimWalk::Probe pMoved{};
        pMoved.valid  = true;
        pMoved.weight = 9.f;
        pMoved.walk   = 9.f;
        pMoved.phase  = 9.f;
        pMoved.speed  = 9.f;
        pMoved.twist  = 9.f;
        pMoved.chest  = 9.f;
        pMoved.drop   = 9.f;
        mw->probe(pMoved);
        require(!pMoved.valid && pMoved.weight == 0.f && pMoved.walk == 0.f &&
                pMoved.phase == 0.f && pMoved.speed == 0.f &&
                pMoved.twist == 0.f && pMoved.chest == 0.f && pMoved.drop == 0.f,
                "moved-from AimWalk probe() must reset valid=false and zero all fields");
        }
      AimWalk* const mutableMovedFrom[] = {&wStopping, &wFinished};
      for(AimWalk* mw : mutableMovedFrom) {
        mw->captureFootTarget(0, {0.f, 1.f, 0.f}, {5.f, 6.f, 7.f});
        Tempest::Vec3 target{1.f, 2.f, 3.f};
        mw->constrainFoot(0, target);
        require(vec3Exact(target, Tempest::Vec3{1.f, 2.f, 3.f}),
                "moved-from AimWalk captureFootTarget() must leave state unchanged");
        }
    }

    // Pose copy isolation with active AimWalk
    Pose pA;
    pA.setSkeleton(&skel45);
    pA.update(1000, true);
    pA.updateAimWalk(inWalk);
    const Tempest::Vec3 moveA = pA.aimWalk().move(33);
    Pose pB(pA);
    require(AimWalkRigContract::rigPtr(pB.aimWalk()) == AimWalkRigContract::rigPtr(pA.aimWalk()),
            "active Pose copy must share AimWalk::Rig pointer");
    pB.updateAimWalk(inBack);
    require(vec3Exact(pA.aimWalk().move(33), moveA),
            "mutating copied Pose::aimWalk() must not affect original Pose");
    require(pB.aimWalk().move(33).z < 0.f && pA.aimWalk().move(33).z > 0.f,
            "copied Pose::aimWalk() must evolve independently");
  }

  // 3. Temporary Skeleton destruction safety while AimWalk stays alive
  {
    AimWalk survivor;
    std::vector<asset::AnimationSample> tmpBase;
    std::vector<Tempest::Matrix4x4>     tmpPose;
    Animation::Sequence                 tmpSeq;
    {
      const Skeleton tmpSkel = makeHumanoidSkeleton(45, "AIMWALK_TEMP_SKEL.MDS");
      const WalkFixture tmpFx(tmpSkel, true);
      tmpBase = tmpFx.base;
      tmpPose = tmpFx.pose(Tempest::Matrix4x4::mkIdentity());
      tmpSeq  = tmpFx.sequence;
      survivor.setSkeleton(&tmpSkel);
      require(survivor.isValid(), "survivor must bind to temporary Skeleton");
    }
    require(survivor.isValid() && AimWalkRigContract::rigPtr(survivor) != nullptr,
            "AimWalk::Rig must survive temporary Skeleton destruction");

    AimWalk::Input in{};
    in.active = true;
    in.legs   = &tmpSeq;
    in.walk   = 1.f;
    in.dt     = 33;
    std::vector<Tempest::Matrix4x4> tr;
    for(int step = 0; step < 30; ++step) {
      if(step == 15)
        in.walk = 0.f;
      survivor.update(in);
      tr = tmpPose;
      survivor.apply(tr.data(), tr.size(), tmpBase.data(), Tempest::Matrix4x4::mkIdentity());
      for(const auto& m : tr)
        require(matrixFinite(m), "survivor apply must produce finite matrices after Skeleton destruction");
      survivor.captureFeet(tr.data(), tr.size());
      Tempest::Vec3 pt{0.f, 0.f, 0.f};
      survivor.constrainFoot(0, pt);
      survivor.captureFootTarget(0, pt, pt);
      (void)survivor.stanceFoot(0, pt);
      }
    AimWalk::Probe pSurv{};
    survivor.probe(pSurv);
    require(pSurv.valid, "survivor probe must succeed after Skeleton destruction");
  }

  // 4. Skeleton copy ctor / move ctor / copy assignment cache lifecycle
  {
    Skeleton skelCopy = skel45;
    require(skelCopy.aimWalkRigCache().cachedBytes() == 0,
            "copied Skeleton must start with uninitialized AimWalk::Rig cache");
    AimWalk wFromCopy;
    wFromCopy.setSkeleton(&skelCopy);
    require(wFromCopy.isValid() && AimWalkRigContract::rigPtr(wFromCopy) != AimWalkRigContract::rigPtr(AimWalk{}),
            "copied Skeleton must build valid Rig");
    AimWalk wOrigRef;
    wOrigRef.setSkeleton(&skel45);
    require(AimWalkRigContract::rigPtr(wFromCopy) != AimWalkRigContract::rigPtr(wOrigRef),
            "copied Skeleton must build its own independent cached Rig");
    const void* copyRigPtr = AimWalkRigContract::rigPtr(wFromCopy);

    Skeleton skelMoved = std::move(skelCopy);
    require(skelCopy.aimWalkRigCache().cachedBytes() == 0,
            "moved-from Skeleton must reset AimWalk cache");
    AimWalk wFromMoved;
    wFromMoved.setSkeleton(&skelMoved);
    require(AimWalkRigContract::rigPtr(wFromMoved) == copyRigPtr,
            "moved Skeleton must retain cached AimWalk::Rig");

    Skeleton skelAssigned = skelBad;
    AimWalk wAssigned;
    wAssigned.setSkeleton(&skelAssigned);
    require(!wAssigned.isValid(), "initially assigned incompatible Skeleton must leave AimWalk invalid");

    skelAssigned = skel65;
    require(skelAssigned.aimWalkRigCache().cachedBytes() == 0,
            "copy assignment must clear destination AimWalk cache");
    wAssigned.setSkeleton(&skelAssigned);
    require(wAssigned.isValid(), "re-binding after Skeleton copy assignment must build valid Rig");

    const AimWalk kept65 = wAssigned;
    const void* ptr65    = AimWalkRigContract::rigPtr(kept65);
    skelAssigned         = skel45;
    require(skelAssigned.aimWalkRigCache().cachedBytes() == 0,
            "copy assignment over valid cached Rig must invalidate destination cache");
    wAssigned.setSkeleton(&skelAssigned);
    require(wAssigned.isValid() && AimWalkRigContract::rigPtr(wAssigned) != ptr65 && kept65.isValid(),
            "re-binding after overwriting valid Skeleton must build new Rig while keeping old Rig alive");
  }

  // 5. Node count early-rejects: 0, 1, and > uint16_t::max() (65536) with 0 heap allocations
  {
    Skeleton sk0 = makeHumanoidSkeleton(24, "AIMWALK_EMPTY.MDS", false, false, false);
    sk0.nodes.clear();
    sk0.tr.clear();

    asset::ModelHierarchy src1{};
    asset::ModelHierarchyNode n1{};
    n1.parent_index = -1;
    n1.name         = "BIP01";
    n1.transform    = toAssetMat4(makeOffset(0.f, 0.f, 0.f));
    src1.nodes.push_back(std::move(n1));
    src1.bbox.min       = {-10.f, 0.f, -10.f};
    src1.bbox.max       = { 10.f, 10.f, 10.f};
    src1.collision_bbox = src1.bbox;
    const Skeleton sk1(src1, nullptr, "AIMWALK_ONE.MDS");

    Skeleton sk65535 = makeHumanoidSkeleton(45, "AIMWALK_65535.MDS");
    const size_t spine2Idx = sk65535.findNode("BIP01 SPINE2");
    sk65535.nodes.reserve(65535);
    while(sk65535.nodes.size() < 65535) {
      Skeleton::Node extra{};
      extra.parent = spine2Idx;
      extra.tr     = Tempest::Matrix4x4::mkIdentity();
      extra.name   = "EXTRA_MAX_BONE";
      sk65535.nodes.push_back(std::move(extra));
      }
    sk65535.tr.resize(65535, Tempest::Matrix4x4::mkIdentity());
    {
      AimWalk wMax;
      wMax.setSkeleton(&sk65535);
      require(wMax.isValid() && AimWalkRigContract::rigPtr(wMax) != nullptr &&
              sk65535.aimWalkRigCache().cachedBytes() > 0,
              "65535-node (UINT16_MAX) skeleton must succeed and cache valid AimWalk::Rig");
    }

    Skeleton sk65536 = makeHumanoidSkeleton(45, "AIMWALK_65536.MDS");
    sk65536.nodes.resize(65536);

    const Skeleton* const rejected[] = {&sk0, &sk1, &sk65536};
    for(const Skeleton* sk : rejected) {
      AimWalk w;
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter counter(allocs, bytes);
        w.setSkeleton(sk);
      }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0,
                "0/1/65536-node rejected skeletons must perform 0 heap allocations");
      require(!w.isValid() && AimWalkRigContract::rigPtr(w) == nullptr,
              "0/1/65536-node skeletons must fail Rig build cleanly");
      require(sk->aimWalkRigCache().cachedBytes() == 0,
              "0/1/65536-node skeletons must leave cachedBytes() == 0");
      }

    // Malformed cyclic parent chains must early-reject with 0 heap allocations and no infinite loop
    for(int cycleMode : {0, 1}) {
      Skeleton skCycle = makeHumanoidSkeleton(24, "AIMWALK_CYCLE.MDS", true, false, true);
      if(cycleMode == 0) {
        const size_t lCalf = skCycle.findNode("BIP01 L CALF");
        const size_t lFoot = skCycle.findNode("BIP01 L FOOT");
        skCycle.nodes[lFoot].parent = lCalf;
        skCycle.nodes[lCalf].parent = lFoot;
        } else {
        const size_t root   = skCycle.findNode("BIP01");
        const size_t pelvis = skCycle.findNode("BIP01 PELVIS");
        skCycle.nodes[pelvis].parent = root;
        skCycle.nodes[root].parent   = pelvis;
        }
      AimWalk w1, w2;
      uint64_t allocs1 = 0, bytes1 = 0, allocs2 = 0, bytes2 = 0;
      {
        ScopedAllocCounter counter(allocs1, bytes1);
        w1.setSkeleton(&skCycle);
      }
      {
        ScopedAllocCounter counter(allocs2, bytes2);
        w2.setSkeleton(&skCycle);
      }
      if(kCanCountAllocs)
        require(allocs1 == 0 && bytes1 == 0 && allocs2 == 0 && bytes2 == 0,
                "cyclic parent chain skeleton must perform 0 heap allocations");
      require(!w1.isValid() && !w2.isValid() &&
              AimWalkRigContract::rigPtr(w1) == nullptr &&
              skCycle.aimWalkRigCache().cachedBytes() == 0,
              "cyclic parent chain skeleton must fail Rig build cleanly");
      }
  }

  // 6. Missing bones & broken hierarchy constraints -> 0 heap allocations on first & repeated calls
  {
    auto makeBroken = [](int mode) -> Skeleton {
      Skeleton sk = makeHumanoidSkeleton(24, "AIMWALK_BROKEN.MDS", true, false, true);
      const size_t root   = sk.findNode("BIP01");
      const size_t pelvis = sk.findNode("BIP01 PELVIS");
      const size_t spine  = sk.findNode("BIP01 SPINE");
      const size_t spine1 = sk.findNode("BIP01 SPINE1");
      const size_t spine2 = sk.findNode("BIP01 SPINE2");
      const size_t lThigh = sk.findNode("BIP01 L THIGH");
      const size_t rThigh = sk.findNode("BIP01 R THIGH");
      const size_t lCalf  = sk.findNode("BIP01 L CALF");
      const size_t rCalf  = sk.findNode("BIP01 R CALF");
      const size_t lFoot  = sk.findNode("BIP01 L FOOT");
      const size_t rFoot  = sk.findNode("BIP01 R FOOT");
      const size_t lArm   = sk.findNode("BIP01 L UPPERARM");
      const size_t rArm   = sk.findNode("BIP01 R UPPERARM");

      switch(mode) {
        case 0:  sk.setNodeName(root,   "MISSING"); break;
        case 1:  sk.setNodeName(pelvis, "MISSING"); break;
        case 2:  sk.setNodeName(spine,  "MISSING"); break;
        case 3:  sk.setNodeName(spine1, "MISSING"); break;
        case 4:  sk.setNodeName(spine2, "MISSING"); break;
        case 5:  sk.setNodeName(lThigh, "MISSING"); break;
        case 6:  sk.setNodeName(rThigh, "MISSING"); break;
        case 7:  sk.setNodeName(lArm,   "MISSING"); break;
        case 8:  sk.setNodeName(rArm,   "MISSING"); break;
        case 9:  sk.setNodeName(lFoot,  "MISSING"); break;
        case 10: sk.setNodeName(rFoot,  "MISSING"); break;
        case 11: sk.setNodeName(lCalf,  "MISSING"); break;
        case 12: sk.setNodeName(rCalf,  "MISSING"); break;
        case 13: sk.nodes[pelvis].parent = size_t(-1); break;
        case 14: sk.nodes[spine].parent = root; break;
        case 15: sk.nodes[spine1].parent = pelvis; break;
        case 16: sk.nodes[spine2].parent = spine; break;
        case 17: sk.nodes[lThigh].parent = root; break;
        case 18: sk.nodes[rThigh].parent = root; break;
        case 19: sk.nodes[lCalf].parent = pelvis; break;
        case 20: sk.nodes[rCalf].parent = pelvis; break;
        case 21: sk.nodes[lFoot].parent = lThigh; break;
        case 22: sk.nodes[rFoot].parent = rThigh; break;
        default: break;
        }
      return sk;
      };

    for(int mode = 0; mode <= 22; ++mode) {
      const Skeleton sk = makeBroken(mode);
      AimWalk w1, w2;
      uint64_t allocs1 = 0, bytes1 = 0, allocs2 = 0, bytes2 = 0;
      {
        ScopedAllocCounter counter(allocs1, bytes1);
        w1.setSkeleton(&sk);
      }
      {
        ScopedAllocCounter counter(allocs2, bytes2);
        w2.setSkeleton(&sk);
      }
      if(kCanCountAllocs) {
        require(allocs1 == 0 && bytes1 == 0 && allocs2 == 0 && bytes2 == 0,
                "broken/missing-bone skeleton must perform 0 heap allocations on first and repeated binds");
        }
      require(!w1.isValid() && !w2.isValid() &&
              AimWalkRigContract::rigPtr(w1) == nullptr &&
              sk.aimWalkRigCache().cachedBytes() == 0,
              "broken/missing-bone skeleton must fail Rig build cleanly");
      }
  }

  // 7. Concurrent first bind across 8 threads
  {
    auto runConcurrent = [](const Skeleton& freshSkel, const char* label) {
      constexpr size_t NumThreads = 8;
      std::atomic<bool> go{false};
      std::vector<AimWalk> results(NumThreads);
      std::vector<std::thread> threads;
      threads.reserve(NumThreads);
      for(size_t t = 0; t < NumThreads; ++t) {
        threads.emplace_back([&, t]() {
          while(!go.load(std::memory_order_acquire)) {}
          results[t].setSkeleton(&freshSkel);
          });
        }
      go.store(true, std::memory_order_release);
      for(auto& th : threads)
        th.join();

      const void* expected = AimWalkRigContract::rigPtr(results[0]);
      require(expected != nullptr, label);
      for(size_t t = 0; t < NumThreads; ++t) {
        require(results[t].isValid(), "concurrent thread must observe valid AimWalk");
        require(AimWalkRigContract::rigPtr(results[t]) == expected,
                "all 8 threads must converge to exact same shared AimWalk::Rig pointer");
        }
      };

    const Skeleton fresh45        = makeHumanoidSkeleton(45, "AIMWALK_CONC_45.MDS");
    const Skeleton freshUnordered = makeUnorderedHumanoidSkeleton("AIMWALK_CONC_UNORDERED.MDS");
    runConcurrent(fresh45,        "8-thread concurrent first bind on 45-bone humanoid must succeed");
    runConcurrent(freshUnordered, "8-thread concurrent first bind on unordered humanoid must succeed");
  }
  }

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

void testPairedBindAndCopyLatencyBenchmark() {
  using Clock = std::chrono::steady_clock;

  auto runRigBench = [&](size_t boneCount, const char* label) {
    constexpr size_t Rounds = 25;
    constexpr size_t Batch  = 200;

    auto makeSkel = [&](const char* skName) -> Skeleton {
      return makeHumanoidSkeleton(boneCount, skName);
      };

    const Skeleton warmSkel = makeSkel("AIMWALK_BENCH_WARM.MDS");
    AimWalk primer;
    primer.setSkeleton(&warmSkel);
    require(primer.isValid(), "benchmark primer bind must succeed");

    BaselineAimWalk baseBound;
    baseBound.setSkeleton(&warmSkel);
    AimWalk afterBound;
    afterBound.setSkeleton(&warmSkel);

    std::vector<double> coldBefore(Rounds), coldAfter(Rounds);
    std::vector<double> warmBefore(Rounds), warmAfter(Rounds);
    std::vector<double> copyBefore(Rounds), copyAfter(Rounds);

    auto measureColdBefore = [&]() -> double {
      const Skeleton sk = makeSkel("AIMWALK_BENCH_COLD_B.MDS");
      BaselineAimWalk b;
      const auto t0 = Clock::now();
      b.setSkeleton(&sk);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(b.isValid(), "cold BaselineAimWalk bind must succeed");
      doNotOptimize(b);
      return std::chrono::duration<double, std::nano>(t1 - t0).count();
      };

    auto measureColdAfter = [&]() -> double {
      const Skeleton sk = makeSkel("AIMWALK_BENCH_COLD_A.MDS");
      AimWalk w;
      const auto t0 = Clock::now();
      w.setSkeleton(&sk);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(w.isValid(), "cold AimWalk bind must succeed");
      doNotOptimize(w);
      return std::chrono::duration<double, std::nano>(t1 - t0).count();
      };

    auto measureWarmBefore = [&]() -> double {
      BaselineAimWalk b;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        b.setSkeleton(&warmSkel);
        doNotOptimize(b);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(b.isValid(), "warm BaselineAimWalk bind must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureWarmAfter = [&]() -> double {
      AimWalk w;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        w.setSkeleton(&warmSkel);
        doNotOptimize(w);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(w.isValid(), "warm AimWalk bind must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureCopyBefore = [&]() -> double {
      BaselineAimWalk dst;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        dst = baseBound;
        doNotOptimize(dst);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(dst.isValid(), "BaselineAimWalk copy must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureCopyAfter = [&]() -> double {
      AimWalk dst;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        dst = afterBound;
        doNotOptimize(dst);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(dst.isValid(), "AimWalk copy must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    // Warm-up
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

    const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a) {
      const Stats sb = computeStats(b);
      const Stats sa = computeStats(a);
      std::printf("  %-18s before p50=%8.1f ns (p95=%8.1f ns) | after p50=%8.1f ns (p95=%8.1f ns)\n",
                  op, sb.p50Ns, sb.p95Ns, sa.p50Ns, sa.p95Ns);
      };

    std::printf("[bench %s] Paired AimWalk latency (%zu interleaved rounds, batch=%zu):\n",
                label, Rounds, Batch);
    printRow("cold_first_bind",  coldBefore, coldAfter);
    printRow("warm_cached_bind", warmBefore, warmAfter);
    printRow("bound_value_copy", copyBefore, copyAfter);
    };

  runRigBench(45, "humanoid_45");
  runRigBench(65, "humanoid_65");
  }

} // namespace

int main() {
  AimWalk::setEnabled(true);
  FootIk::setEnabled(true);
  testFootprintAndAllocationSharing();
  testSubtreeAndFunctionalParity();
  testLifecycleEdgeCasesAndConcurrency();
  testPairedBindAndCopyLatencyBenchmark();
  std::printf("AimWalk rig contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
