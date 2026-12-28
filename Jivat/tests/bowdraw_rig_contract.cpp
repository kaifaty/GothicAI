#include "asset/modeltypes.h"
#include "game/serialize.h"
#include "graphics/mesh/aimframe.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/bowdraw.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/quiver.h"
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

static_assert(std::is_copy_constructible_v<BowDraw> && std::is_copy_assignable_v<BowDraw>,
              "BowDraw must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<BowDraw> && std::is_nothrow_move_assignable_v<BowDraw>,
              "BowDraw must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must support nothrow move semantics");

struct BowDrawRigContract final {
  static const void*               rigPtr(const BowDraw& bd) { return bd.rig.get(); }
  static size_t                    heldCap(const BowDraw& bd) { return bd.heldRel.capacity(); }
  static size_t                    ownCap(const BowDraw& bd) { return bd.ownRel.capacity(); }
  static size_t                    heldSize(const BowDraw& bd) { return bd.heldRel.size(); }
  static size_t                    ownSize(const BowDraw& bd) { return bd.ownRel.size(); }
  static const Tempest::Matrix4x4* heldPtr(const BowDraw& bd) { return bd.heldRel.data(); }
  static const Tempest::Matrix4x4* ownPtr(const BowDraw& bd) { return bd.ownRel.data(); }
  static size_t                    rigNodeCount(const BowDraw& bd) { return bd.rigNodeCount(); }
  static bool                      hasBodyTree(const BowDraw& bd) { return bd.hasBodyTree(); }
  static bool                      hasArmTree(const BowDraw& bd) { return bd.hasArmTree(); }
  static bool                      hasHeadTree(const BowDraw& bd) { return bd.hasHeadTree(); }
  static bool                      held(const BowDraw& bd) { return bd.held; }
  static bool                      ownHeld(const BowDraw& bd) { return bd.ownHeld; }
  static bool                      ownStarted(const BowDraw& bd) { return bd.ownStarted; }
  static bool                      leadFrozen(const BowDraw& bd) { return bd.leadFrozen; }
  static bool                      activeFlag(const BowDraw& bd) { return bd.active; }
  static float                     weight(const BowDraw& bd) { return bd.weight; }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_BOWDRAW_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_BOWDRAW_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_BOWDRAW_HAS_ASAN 1
#endif
#if !defined(GOTHIC_BOWDRAW_HAS_ASAN)
#  define GOTHIC_BOWDRAW_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_BOWDRAW_HAS_ASAN == 0);

#if !GOTHIC_BOWDRAW_HAS_ASAN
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

#if !GOTHIC_BOWDRAW_HAS_ASAN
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

// Exact pre-change BowDraw layout & logic oracle for paired before/after verification.
class BaselineBowDraw final {
  public:
    void setSkeleton(const Skeleton* sk) {
      *this = BaselineBowDraw();
      if(sk == nullptr)
        return;

      const auto& nodes = sk->nodes;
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

      upper   = find("BIP01 R UPPERARM");
      fore    = find("BIP01 R FOREARM");
      hand    = find("BIP01 R HAND");
      finger  = find("BIP01 R FINGER0");
      slot    = find("ZS_RIGHTHAND");
      head    = find("BIP01 HEAD");
      crown   = find("ZS_HELMET");
      chest   = find("BIP01 SPINE2");
      neck    = find("BIP01 NECK");
      clav    = find("BIP01 R CLAVICLE");
      pelvis  = find("BIP01 PELVIS");
      bowHand = find("ZS_LEFTHAND");
      if(bowHand == size_t(-1))
        bowHand = find("BIP01 L HAND");
      if(upper == size_t(-1) || fore == size_t(-1) || hand == size_t(-1) ||
         slot == size_t(-1) || bowHand == size_t(-1))
        return;
      if(!isUnder(fore, upper) || !isUnder(hand, fore) || !isUnder(slot, hand))
        return;
      tree(upper, upperTree);
      tree(fore, foreTree);
      tree(hand, handTree);
      valid = true;

      lUpper = find("BIP01 L UPPERARM");
      lFore  = find("BIP01 L FOREARM");
      lHand  = find("BIP01 L HAND");
      if(lUpper != size_t(-1) && lFore != size_t(-1) && lHand != size_t(-1) &&
         isUnder(lFore, lUpper) && isUnder(lHand, lFore) && isUnder(bowHand, lHand)) {
        tree(lUpper, lUpperTree);
        tree(lFore, lForeTree);
        tree(lHand, lHandTree);
        }

      const size_t spine = find("BIP01 SPINE");
      if(spine == size_t(-1) || chest == size_t(-1) || head == size_t(-1) || crown == size_t(-1) ||
         !isUnder(hand, chest) || !isUnder(bowHand, spine) || !isUnder(chest, spine))
        return;
      bodyRoot = nodes[spine].parent;
      if(bodyRoot >= nodes.size())
        return;
      tree(spine, bodyTree);
      nodeCount = nodes.size();
      spine0    = spine;
      if(neck != size_t(-1) && clav != size_t(-1) && pelvis != size_t(-1) && nodes[clav].parent == neck &&
         isUnder(upper, clav) && isUnder(head, neck)) {
        tree(clav, armTree);
        tree(head, headTree);
        }
      }

    bool isValid() const { return valid; }
    bool grabNodes(size_t& c, size_t& h, size_t& e) const {
      if(bodyTree.empty())
        return false;
      c = chest;
      h = hand;
      e = fore;
      return true;
      }
    float         string() const { return weight <= 0.f || follow > 0.f ? -1.f : shown; }
    float         aligned() const { return align; }
    bool          loosed() const { return followT < BowDraw::FollowTime; }
    Tempest::Vec3 seenOnly() const { return seen; }
    float         drawOut() const { return drawn; }
    bool          arrowInHand() const { return inHand; }
    bool          isActive() const {
      return active || holding || align > 0.f || weight > 0.f || relBack * relFade > 0.f ||
             followT < BowDraw::FollowTime || kickK > 0.f || settleK < 1.f;
      }
    bool needsHold() const {
      return valid && (trackMetrics || holding || capture || active || align > 0.f ||
                       weight > 0.f || relBack * relFade > 0.f);
      }
    bool needsApply() const {
      return valid && (trackMetrics || active || holding || align > 0.f || weight > 0.f ||
                       relBack * relFade > 0.f || ownStarted || seen != Tempest::Vec3());
      }
    void setTrackMetrics(bool v) { trackMetrics = v; }

    bool update(const BowDraw::Input& in) {
      if(!valid)
        return false;
      const float dt       = float(in.dt) / 1000.f;
      const bool  enabled  = BowDraw::isEnabled();
      const bool  relOn    = BowDraw::isReleaseEnabled();
      const bool  on       = in.active && in.ready && enabled;
      const float prev     = weight;
      const float prevDraw = draw;
      const float prevBack = follow;
      const float prevTurn = align;
      const float prevCant = cantK;
      active     = in.active;
      cantK      = std::clamp(in.cant, 0.f, 1.f);
      inHand     = in.arrow;
      given      = in.span;
      hasString  = in.hasString;
      stringRest = in.stringRest;
      stringPull = in.stringPull;
      stringHigh = in.stringHigh;
      bowAxis    = in.bowAxis;
      if(in.grabKnown) {
        grabKnown = true;
        grabHand  = in.grabHand;
        grabElbow = in.grabElbow;
        }
      own         = in.own && in.reload >= 0.f && !armTree.empty();
      ownKnown    = own && in.ownKnown;
      ownHand0    = in.ownHand0;
      ownHead0    = in.ownHead0;
      quiverKnown = in.quiverKnown;
      quiverNow   = in.quiverNow;
      quiverClip  = in.quiverClip;
      reloadP     = in.reload;
      capture     = in.active && in.ready && enabled && !bodyTree.empty();
      holding     = in.active && in.reload >= 0.f && enabled && held && !bodyTree.empty();
      const float grab = in.reloadTime > 0.f ? std::clamp(BowDraw::MinReach / in.reloadTime, BowDraw::GrabAt, 0.4f)
                                             : BowDraw::GrabAt;
      const float nock = std::max(BowDraw::NockAt, grab + 0.3f);
      toQuiver = holding ? smooth(in.reload / grab) : 0.f;
      toString = holding ? smooth((in.reload - grab) / (nock - grab)) : 0.f;
      if(holding && own) {
        toQuiver = smooth(in.reload / BowDraw::OwnGrab);
        toString = smooth((in.reload - BowDraw::StringFrom) / (BowDraw::StringAt - BowDraw::StringFrom));
        }
      if(in.active && wasReady && !in.ready && draw >= MinShot && weight > 0.f) {
        followT = 0;
        shotAt  = travel;
        kickK   = std::clamp(in.kick, 0.f, 1.f);
        settleK = in.settle;
        }
      wasReady = in.active && in.ready;
      const float prevKick = bowKick, prevTurn2 = bowTurn, prevOut = relOut, prevFade = relFade;
      if(relOn) {
        followT = std::min(RelT, followT + dt);
        const float t  = followT;
        const bool  rn = t < RelT;
        relBack = rn ? Snap * easeOut(t / SnapT) + (BackMin + BackKick * kickK) * easeOut((t - SnapT) / (BackT - SnapT))
                     : 0.f;
        relOut  = rn ? (OutMin + OutKick * kickK) * easeOut(t / SnapT) : 0.f;
        relFade = rn ? 1.f - smooth((t - FadeAt) / FadeT) : 0.f;
        follow  = relBack * relFade;
        const float kick  = BowKickMin + BowKickK * kickK;
        bowKick = t < BowKickT ? kick * easeOut(t / BowKickT) : kick * (1.f - smooth((t - BowKickT) / BowBackT));
        const float tau   = ShakeTau * settleK;
        const float turn  = TurnMin + TurnKick * kickK;
        const float shape = t < TurnT ? easeOut(t / TurnT) : 1.f - smooth((t - TurnT) / TurnBack);
        const float shake = ShakeDeg * kickK * std::exp(-t / std::max(tau, 1e-3f)) *
                            std::sin(2.f * kPi * ShakeHz * t);
        bowTurn = rn ? turn * shape + shake : 0.f;
        } else {
        followT = std::min(FollowT, followT + dt);
        const float bump = std::sin(kPi * followT / FollowT);
        follow  = followT < FollowT ? Follow * bump * bump : 0.f;
        relBack = follow;
        relOut  = 0;
        relFade = 1;
        bowKick = 0;
        bowTurn = 0;
        }
      if(on) {
        weight = std::min(1.f, weight + dt / BlendIn);
        draw   = in.draw >= draw ? in.draw : std::max(in.draw, draw - dt * LetDown);
        } else if(holding) {
        weight = toString;
        draw   = 0;
        } else {
        weight = std::max(0.f, weight - dt / BlendOut);
        }
      if(on || holding)
        alignT = std::min(1.f, alignT + dt / HoldIn);
      else
        alignT = std::max(0.f, alignT - dt / BlendOut);
      align = smooth(alignT);
      return weight != prev || (weight > 0.f && draw != prevDraw) || follow != prevBack || holding ||
             align != prevTurn || bowKick != prevKick || bowTurn != prevTurn2 || relOut != prevOut ||
             relFade != prevFade || (align > 0.f && cantK != prevCant);
      }

    void hold(Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Matrix4x4& object) {
      if(!trackMetrics && !holding && !capture && !active && !(align > 0.f) && !(weight > 0.f) &&
         !(relBack * relFade > 0.f))
        return;
      if(!valid || bodyTree.empty() || bodyTree.back() >= numBones || bodyRoot >= numBones)
        return;
      const Tempest::Matrix4x4 frame = IkMath::compose(IkMath::rotationOf(object), IkMath::position(tr[bodyRoot]));
      frameNow = frame;
      if(holding) {
        ownHeld = false;
        if(!held || heldRel.size() < nodeCount || bodyTree.back() >= heldRel.size())
          return;
        if(own && !armTree.empty() && !headTree.empty() &&
           armTree.back() < numBones && headTree.back() < numBones && neck < numBones &&
           pelvis < numBones && clav < numBones && nodeCount > 0 &&
           armTree.back() < nodeCount && headTree.back() < nodeCount) {
          if(ownRel.size() < nodeCount)
            ownRel.resize(nodeCount);
          Tempest::Matrix4x4 inv = tr[neck];
          inv.inverse();
          for(auto i : armTree)
            ownRel[i] = inv * tr[i];
          for(auto i : headTree)
            ownRel[i] = inv * tr[i];
          quiverOfNeck = inv * tr[pelvis] * quiverClip;
          ownHeld      = true;
          }
        for(auto i : bodyTree)
          tr[i] = frame * heldRel[i];
        if(ownHeld) {
          Tempest::Matrix4x4 inv = tr[neck];
          inv.inverse();
          clavHeld = inv * tr[clav];
          }
        return;
        }
      if(capture) {
        if(nodeCount == 0 || bodyTree.back() >= nodeCount)
          return;
        if(heldRel.size() < nodeCount)
          heldRel.resize(nodeCount);
        Tempest::Matrix4x4 inv = frame;
        inv.inverse();
        for(auto i : bodyTree)
          heldRel[i] = inv * tr[i];
        held = true;
        }
      }

    void apply(Tempest::Matrix4x4* tr, size_t numBones) {
      if(!trackMetrics && !active && !holding && !(align > 0.f) && !(weight > 0.f) &&
         !(relBack * relFade > 0.f)) {
        ownStarted = false;
        seen       = Tempest::Vec3();
        return;
        }
      implApply(tr, numBones);
      measureHead(tr, numBones);
      measureReload(tr, numBones);
      if(hand < numBones) {
        Tempest::Matrix4x4 inv = frameNow;
        inv.inverse();
        handAt = IkMath::position(inv * tr[hand]);
        }
      }

    void probe(BowDraw::Probe& p) const {
      p.valid      = valid;
      p.weight     = weight;
      p.draw       = draw;
      p.span       = span;
      p.travel     = travel;
      p.miss       = miss;
      p.follow     = follow;
      p.back       = relShown;
      p.kick       = bowKick;
      p.turn       = bowTurn;
      p.fit        = fit;
      p.offset     = offset;
      p.angle      = angle;
      p.overGrip   = overGrip;
      p.atMiddle   = atMiddle;
      p.nockGap    = nockGap;
      p.square     = square;
      p.cant       = cant;
      p.bowMove    = bowMove;
      p.bowMiss    = bowMiss;
      p.aligned    = align;
      p.holding    = holding;
      p.nock       = toString > 0.f ? 1.f + toString : (holding && own ? smooth(reloadP / BowDraw::OwnTake) : toQuiver);
      p.handAt     = handAt;
      p.head       = gapHand;
      p.fore       = gapFore;
      p.arrow      = gapArrow;
      p.own        = rq.own;
      p.reload     = rq.reload;
      p.quiver     = rq.quiver;
      p.qMouth     = rq.qMouth;
      p.qAxis      = rq.qAxis;
      p.headAt     = rq.headAt;
      p.crownAt    = rq.crownAt;
      p.shoulderAt = rq.shoulderAt;
      p.gripAt     = rq.gripAt;
      p.nockAt     = rq.nockAt;
      p.slotAt     = rq.slotAt;
      p.arrowNock  = rq.arrowNock;
      p.arrowTip   = rq.arrowTip;
      p.foreAt     = rq.foreAt;
      p.torsoHand  = rq.torsoHand;
      p.torsoFore  = rq.torsoFore;
      p.torsoArrow = rq.torsoArrow;
      p.tubeHand   = rq.tubeHand;
      p.tubeFore   = rq.tubeFore;
      p.tipIn      = rq.tipIn;
      p.offAxis    = rq.offAxis;
      p.led        = rq.led;
      p.wrist      = rq.wrist;
      p.elbow      = rq.elbow;
      }

  private:
    static constexpr float Brace      = 17.f;
    static constexpr float MaxSpan    = 80.f;
    static constexpr float Reach      = 0.98f;
    static constexpr float Comfort    = 0.92f;
    static constexpr float BlendIn    = 0.15f;
    static constexpr float BlendOut   = 0.15f;
    static constexpr float HoldIn     = 0.3f;
    static constexpr float LetDown    = 3.f;
    static constexpr float MinShot    = 0.3f;
    static constexpr float HeadR      = 10.f;
    static constexpr float RoundOut   = 15.f;
    static constexpr float NockBack   = 36.f;
    static constexpr float TipAhead   = 40.f;
    static constexpr float Shelf      = 10.f;
    static constexpr float Follow     = 4.f;
    static constexpr float FollowT    = BowDraw::FollowTime;
    static constexpr float Snap       = 3.f;
    static constexpr float SnapT      = 0.06f;
    static constexpr float BackMin    = 3.f;
    static constexpr float BackKick   = 6.f;
    static constexpr float BackT      = 0.3f;
    static constexpr float OutMin     = 1.5f;
    static constexpr float OutKick    = 1.f;
    static constexpr float FadeAt     = 0.6f;
    static constexpr float FadeT      = 0.3f;
    static constexpr float BowKickMin = 0.5f;
    static constexpr float BowKickK   = 1.f;
    static constexpr float BowKickT   = 0.03f;
    static constexpr float BowBackT   = 0.09f;
    static constexpr float TurnMin    = 2.f;
    static constexpr float TurnKick   = 6.f;
    static constexpr float TurnT      = 0.03f;
    static constexpr float TurnBack   = 0.2f;
    static constexpr float ShakeDeg   = 1.5f;
    static constexpr float ShakeHz    = 16.f;
    static constexpr float ShakeTau   = 0.1f;
    static constexpr float RelT       = FadeAt + FadeT;
    static constexpr float HeadIn     = 1.5f;
    static constexpr float ArrowNock  = 23.f;
    static constexpr float ArrowTip   = 71.f;
    static constexpr float TrunkWide  = 15.f;
    static constexpr float TrunkDeep  = 11.f;
    static constexpr float TrunkTop   = 15.f;

    static float easeOut(float x) {
      x = std::clamp(x, 0.f, 1.f);
      const float y = 1.f - x;
      return 1.f - y * y * y;
      }

    static float smooth(float x) {
      x = std::clamp(x, 0.f, 1.f);
      return x * x * (3.f - 2.f * x);
      }

    static Tempest::Vec3 roundAxis(const Tempest::Vec3& a, const Tempest::Vec3& b, const Tempest::Vec3& c,
                                   const Tempest::Vec3& u, const Tempest::Vec3& e1, const Tempest::Vec3& e2,
                                   float r, float s) {
      auto polar = [&](const Tempest::Vec3& p, float& h, float& d, float& an) {
        const Tempest::Vec3 rel = p - c;
        h  = IkMath::dot(rel, u);
        const Tempest::Vec3 rho = rel - u * h;
        d  = IkMath::length(rho);
        an = std::atan2(IkMath::dot(rho, e2), IkMath::dot(rho, e1));
        };
      float ha, da, aa, hb, db, ab;
      polar(a, ha, da, aa);
      polar(b, hb, db, ab);
      const float h  = ha + (hb - ha) * s;
      const float an = aa + (ab - aa) * s;
      float       d  = da + (db - da) * s;
      d = d + std::max(0.f, r - d) * std::sin(kPi * s);
      return c + u * h + e1 * (d * std::cos(an)) + e2 * (d * std::sin(an));
      }

    static float segDist(const Tempest::Vec3& a, const Tempest::Vec3& b,
                         const Tempest::Vec3& c, const Tempest::Vec3& d) {
      float best = 1e9f;
      for(int i = 0; i <= 16; ++i) {
        const Tempest::Vec3 p  = a + (b - a) * (float(i) / 16.f);
        const Tempest::Vec3 cd = d - c;
        const float         l  = IkMath::dot(cd, cd);
        const float         t  = l > 0.f ? std::clamp(IkMath::dot(p - c, cd) / l, 0.f, 1.f) : 0.f;
        best = std::min(best, IkMath::length(c + cd * t - p));
        }
      return best;
      }

    static Tempest::Vec3 turnOf(const Tempest::Matrix4x4& m, const Tempest::Vec3& d) {
      return Tempest::Vec3(m.at(0, 0) * d.x + m.at(1, 0) * d.y + m.at(2, 0) * d.z,
                           m.at(0, 1) * d.x + m.at(1, 1) * d.y + m.at(2, 1) * d.z,
                           m.at(0, 2) * d.x + m.at(1, 2) * d.y + m.at(2, 2) * d.z);
      }

    static Tempest::Vec3 arrowAxis(const Tempest::Matrix4x4& s) {
      return IkMath::normalize(Tempest::Vec3(-s.at(0, 0), -s.at(0, 1), -s.at(0, 2)));
      }

    void measureHead(const Tempest::Matrix4x4* tr, size_t numBones) {
      gapHand = gapFore = gapArrow = 99;
      if(head >= numBones || hand >= numBones || fore >= numBones || slot >= numBones)
        return;
      const Tempest::Vec3 h0 = IkMath::position(tr[head]);
      const Tempest::Vec3 h1 = crown < numBones ? IkMath::position(tr[crown]) : h0 + Tempest::Vec3(0.f, 20.f, 0.f);
      const Tempest::Vec3 ax = arrowAxis(tr[slot]);
      const Tempest::Vec3 sl = IkMath::position(tr[slot]);
      gapHand  = segDist(IkMath::position(tr[hand]), IkMath::position(tr[hand]), h0, h1) - HeadR;
      gapFore  = segDist(IkMath::position(tr[fore]) * 0.5f + IkMath::position(tr[hand]) * 0.5f,
                         IkMath::position(tr[hand]), h0, h1) - HeadR;
      gapArrow = inHand ? segDist(sl - ax * NockBack, sl + ax * TipAhead, h0, h1) - HeadR : 99.f;
      }

    bool moveHand(Tempest::Matrix4x4* tr, const Tempest::Vec3& target, const Tempest::Vec3* bendTo = nullptr) {
      const Tempest::Vec3 bend = bendTo != nullptr ? *bendTo : IkMath::position(tr[fore]) - IkMath::position(tr[upper]);
      IkMath::TwoBone tb;
      if(!IkMath::twoBone(tr, upper, fore, hand, upperTree, foreTree, target, bend, Reach, 0.f, tb))
        return false;
      IkMath::rotateAbout(tr, handTree, IkMath::transpose(IkMath::mul(tb.r1, tb.r0)), IkMath::position(tr[hand]));
      return true;
      }

    void stringNow(const Tempest::Matrix4x4* tr, Tempest::Vec3& rest, Tempest::Vec3& pull) const {
      rest = stringRest;
      tr[bowHand].project(rest);
      pull = turnOf(tr[bowHand], stringHigh + (stringPull - stringHigh) * align);
      }

    void alignBow(Tempest::Matrix4x4* tr, const Tempest::Vec3& up, const Tempest::Vec3& nock,
                  const Tempest::Vec3& axis, float lean) {
      const Tempest::Vec3 slide = up * (Shelf * align);
      slid = slide;
      tr[bowHand].set(3, 0, tr[bowHand].at(3, 0) + slide.x);
      tr[bowHand].set(3, 1, tr[bowHand].at(3, 1) + slide.y);
      tr[bowHand].set(3, 2, tr[bowHand].at(3, 2) + slide.z);
      Tempest::Vec3 rest, pull;
      stringNow(tr, rest, pull);
      const Tempest::Vec3 from = IkMath::position(tr[lHand]);
      Tempest::Vec3       to   = from + (nock - (rest + pull)) * align - axis * bowKick;
      IkMath::Mat3        turn = IkMath::rotationOf(tr[lHand]);
      if(lean != 0.f) {
        const IkMath::Mat3 r = IkMath::axisAngle(axis, lean);
        to   = nock + IkMath::mul(r, to - nock);
        turn = IkMath::mul(r, turn);
        slid = IkMath::mul(r, slid);
        }
      bowMove = IkMath::length(to - from);
      if(bowMove < 0.01f)
        return;
      IkMath::TwoBone tb;
      const Tempest::Vec3 bend = IkMath::position(tr[lFore]) - IkMath::position(tr[lUpper]);
      if(!IkMath::twoBone(tr, lUpper, lFore, lHand, lUpperTree, lForeTree, to, bend, Reach, 0.f, tb))
        return;
      IkMath::rotateAbout(tr, lHandTree, IkMath::mul(turn, IkMath::transpose(IkMath::rotationOf(tr[lHand]))),
                          IkMath::position(tr[lHand]));
      bowMiss = IkMath::length(IkMath::position(tr[lHand]) - to);
      }

    Tempest::Vec3 releaseOffset(const Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& axis) const {
      if(!BowDraw::isReleaseEnabled())
        return axis * (-follow);
      const float back = relBack * relFade;
      const float out  = relOut * relFade;
      if(back <= 0.f && out <= 0.f)
        return Tempest::Vec3();
      Tempest::Vec3 side = IkMath::cross(IkMath::Up, axis);
      if(IkMath::length(side) < 1e-3f)
        return axis * (-back);
      side = IkMath::normalize(side);
      if(head < numBones && hand < numBones &&
         IkMath::dot(side, IkMath::position(tr[hand]) - IkMath::position(tr[head])) < 0.f)
        side = side * -1.f;
      return axis * (-back) + side * out;
      }

    float followBefore() const {
      if(followT >= FollowT)
        return 0.f;
      const float bump = std::sin(kPi * followT / FollowT);
      return Follow * bump * bump;
      }

    Tempest::Vec3 clearHead(const Tempest::Matrix4x4* tr, size_t numBones,
                            const Tempest::Vec3& base, const Tempest::Vec3& off) const {
      if(head >= numBones || off == Tempest::Vec3())
        return off;
      const Tempest::Vec3 h0 = IkMath::position(tr[head]);
      const Tempest::Vec3 h1 = crown < numBones ? IkMath::position(tr[crown]) : h0 + Tempest::Vec3(0.f, 20.f, 0.f);
      const Tempest::Vec3 hd = h1 - h0;
      const float         hl = IkMath::dot(hd, hd);
      auto on = [&](const Tempest::Vec3& p) {
        return h0 + hd * (hl > 0.f ? std::clamp(IkMath::dot(p - h0, hd) / hl, 0.f, 1.f) : 0.f);
        };
      const float         limit = std::min(IkMath::length(base - on(base)) - HeadR, -HeadIn);
      const Tempest::Vec3 p     = base + off;
      const Tempest::Vec3 c     = on(p);
      const Tempest::Vec3 r     = p - c;
      const float         gap   = IkMath::length(r) - HeadR;
      if(gap >= limit || IkMath::length(r) < 1e-3f)
        return off;
      return off + IkMath::normalize(r) * (limit - gap);
      }

    void turnBow(Tempest::Matrix4x4* tr, const Tempest::Vec3& up, const Tempest::Vec3& axis) {
      if(bowTurn == 0.f || bowHand == size_t(-1))
        return;
      const Tempest::Vec3 n = IkMath::cross(up, axis);
      if(IkMath::length(n) < 1e-3f)
        return;
      const IkMath::Mat3  r    = IkMath::axisAngle(IkMath::normalize(n), bowTurn * kPi / 180.f);
      const Tempest::Vec3 at   = IkMath::position(tr[bowHand]);
      const Tempest::Vec3 grip = at - slid;
      slid        = IkMath::mul(r, slid);
      tr[bowHand] = IkMath::compose(IkMath::mul(r, IkMath::rotationOf(tr[bowHand])), grip + slid);
      }

    void cantHand(Tempest::Matrix4x4* tr, const Tempest::Vec3& at, const Tempest::Vec3& axis, float lean) {
      const IkMath::Mat3 r = IkMath::axisAngle(axis, lean);
      if(!moveHand(tr, at + IkMath::mul(r, IkMath::position(tr[hand]) - at)))
        return;
      IkMath::rotateAbout(tr, handTree, r, IkMath::position(tr[hand]));
      }

    void measurePose(const Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& slotAt,
                     const Tempest::Vec3& axis, const Tempest::Vec3& up,
                     const Tempest::Vec3& nock, const Tempest::Vec3& handAnim) {
      auto over = [&](const Tempest::Vec3& p) {
        const Tempest::Vec3 d = slotAt - p;
        return IkMath::dot(d - axis * IkMath::dot(d, axis), up);
        };
      Tempest::Vec3 rest, pull;
      stringNow(tr, rest, pull);
      overGrip = over(IkMath::position(tr[bowHand]) - slid);
      atMiddle = over(rest);
      square   = std::acos(std::clamp(std::abs(IkMath::dot(up, axis)), 0.f, 1.f)) * 180.f / kPi;
      const Tempest::Vec3 forward = IkMath::normalize(Tempest::Vec3(frameNow.at(2, 0), 0.f, frameNow.at(2, 2)));
      const Tempest::Vec3 vert    = IkMath::normalize(active ? AimFrame::up(axis, forward) : IkMath::Up - axis * axis.y);
      const Tempest::Vec3 lean    = IkMath::normalize(up - axis * IkMath::dot(up, axis));
      cant = std::acos(std::clamp(IkMath::dot(vert, lean), -1.f, 1.f)) * 180.f / kPi;
      const Tempest::Vec3 at = nock + (hand < numBones ? IkMath::position(tr[hand]) - handAnim : Tempest::Vec3());
      nockGap = holding && toString < 1.f ? -1.f : IkMath::length(at - (rest + pull * shown));
      }

    void reload(Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& nock, const Tempest::Vec3& axis) {
      if(chest >= numBones || head >= numBones || crown >= numBones)
        return;
      const Tempest::Vec3 hA = IkMath::position(tr[hand]);
      const IkMath::Mat3  rA = IkMath::rotationOf(tr[hand]);
      const Tempest::Vec3 eA = IkMath::position(tr[fore]) - IkMath::position(tr[upper]);
      Tempest::Vec3       hB = hA, eB = eA;
      IkMath::Mat3        rB = rA;
      if(grabKnown) {
        const Tempest::Matrix4x4 g = tr[chest] * grabHand;
        hB = IkMath::position(g);
        rB = IkMath::rotationOf(g);
        eB = IkMath::position(tr[chest] * grabElbow) - IkMath::position(tr[upper]);
        }
      const Tempest::Vec3 h0 = IkMath::position(tr[head]);
      const Tempest::Vec3 hx = IkMath::position(tr[crown]) - h0;
      const float         hl = IkMath::dot(hx, hx);
      if(hl <= 0.f)
        return;
      const Tempest::Vec3 u  = hx * (1.f / std::sqrt(hl));
      const Tempest::Vec3 c  = h0 + hx * 0.5f;
      const Tempest::Vec3 sh = IkMath::position(tr[upper]) - c;
      const Tempest::Vec3 e1 = IkMath::normalize(sh - u * IkMath::dot(sh, u));
      const Tempest::Vec3 e2 = IkMath::cross(u, e1);
      if(IkMath::length(e1) < 0.5f)
        return;

      Tempest::Vec3 at;
      IkMath::Mat3  turn;
      Tempest::Vec3 elbow;
      float         s;
      if(toString <= 0.f) {
        s     = toQuiver;
        at    = roundAxis(hA, hB, c, u, e1, e2, RoundOut, s);
        turn  = IkMath::toMat3(IkMath::slerp(IkMath::toQuat(rA), IkMath::toQuat(rB), s));
        elbow = eA + (eB - eA) * s;
        at   += (nock - hA) * (shotAt / std::max(IkMath::length(nock - hA), 1.f)) * (1.f - s);
        } else {
        s     = toString;
        at    = roundAxis(hB, nock, c, u, e1, e2, RoundOut, s);
        turn  = IkMath::toMat3(IkMath::slerp(IkMath::toQuat(rB), IkMath::toQuat(rA), s));
        elbow = eB + (eA - eB) * s;
        }
      if(toString <= 0.f) {
        const Tempest::Vec3 off = clearHead(tr, numBones, at,
                                            releaseOffset(tr, numBones, axis) * (1.f - toQuiver * toQuiver));
        relShown = IkMath::length(off);
        seen     = off + axis * followBefore();
        at      += off;
        } else {
        seen = axis * followBefore();
        }
      if(!moveHand(tr, at, &elbow))
        return;
      IkMath::rotateAbout(tr, handTree, IkMath::mul(turn, IkMath::transpose(IkMath::rotationOf(tr[hand]))),
                          IkMath::position(tr[hand]));
      miss = IkMath::length(IkMath::position(tr[hand]) - at);
      }

    void ownReload(Tempest::Matrix4x4* tr, size_t numBones, const Tempest::Vec3& nock, const Tempest::Vec3& axis) {
      if(chest >= numBones || head >= numBones || neck >= numBones || clav >= numBones || pelvis >= numBones)
        return;
      if(!ownHeld || armTree.empty() || headTree.empty() ||
         armTree.back() >= numBones || armTree.back() >= ownRel.size() ||
         head >= ownRel.size() || headTree.back() >= numBones)
        return;
      const float         p  = std::clamp(reloadP, 0.f, 1.f);
      const Tempest::Vec3 hA = IkMath::position(tr[hand]);
      const IkMath::Mat3  rA = IkMath::rotationOf(tr[hand]);
      const Tempest::Vec3 eA = IkMath::position(tr[fore]) - IkMath::position(tr[upper]);
      const Tempest::Matrix4x4 nk = tr[neck];
      Tempest::Matrix4x4 nkInv = nk;
      nkInv.inverse();
      Tempest::Matrix4x4 heldInv = clavHeld;
      heldInv.inverse();
      Tempest::Matrix4x4 none;
      none.identity();
      const Tempest::Matrix4x4 turnFull = nkInv * tr[clav] * heldInv;
      const float wArm = p < BowDraw::OwnOut
                           ? 1.f - smooth((p - BowDraw::OwnLeave) / (BowDraw::OwnGrab - BowDraw::OwnLeave))
                           : smooth((p - BowDraw::OwnOut) / (BowDraw::OwnShelf - BowDraw::OwnOut));
      const Tempest::Matrix4x4 base = nk * IkMath::blend(none, turnFull, wArm);
      for(auto i : armTree)
        tr[i] = base * ownRel[i];
      if(ownKnown) {
        Tempest::Matrix4x4 h0 = ownHead0;
        h0.inverse();
        const Tempest::Matrix4x4 look = h0 * ownRel[head];
        const Tempest::Matrix4x4 hm   = tr[head];
        Tempest::Matrix4x4 hmInv = hm;
        hmInv.inverse();
        const Tempest::Matrix4x4 m = hm * look * hmInv;
        for(auto i : headTree)
          tr[i] = m * tr[i];
        }

      Tempest::Vec3 at   = IkMath::position(tr[hand]);
      IkMath::Mat3  turn = IkMath::rotationOf(tr[hand]);
      Tempest::Vec3 bend = IkMath::position(tr[fore]) - IkMath::position(tr[upper]);
      seen = axis * followBefore();
      if(ownKnown && toQuiver < 1.f) {
        const Tempest::Matrix4x4 k0  = nk * turnFull * ownHand0;
        const Tempest::Vec3      off = clearHead(tr, numBones, hA, releaseOffset(tr, numBones, axis));
        if(!ownStarted) {
          ownStart   = handAt;
          ownStarted = true;
          }
        Tempest::Vec3 start = ownStart;
        frameNow.project(start);
        const float k = 1.f - toQuiver * toQuiver;
        at      += (start - IkMath::position(k0)) * k;
        turn     = IkMath::mul(IkMath::toMat3(IkMath::slerp(IkMath::Quat(),
                                                            IkMath::toQuat(IkMath::mul(rA, IkMath::transpose(IkMath::rotationOf(k0)))),
                                                            k)),
                               turn);
        relShown = IkMath::length(off) * k;
        seen    += off * k;
        }
      if(!ownKnown)
        ownStarted = false;
      qFollow = p < BowDraw::OwnOut
                  ? smooth((p - BowDraw::OwnLeave) / (BowDraw::OwnGrab - BowDraw::OwnLeave))
                  : 1.f - smooth((p - BowDraw::OwnOut) / (BowDraw::OwnShelf - BowDraw::OwnOut));
      if(p < BowDraw::OwnTake)
        leadFrozen = false;
      else if(p >= BowDraw::OwnOut - 0.1f && rq.own && rq.tipIn <= 0.f && !leadFrozen && quiverKnown) {
        leadFrozen = true;
        lead       = quiverNow;
        }
      if(quiverKnown && qFollow > 0.f) {
        Tempest::Matrix4x4 clip = nk * IkMath::blend(none, turnFull, wArm) * quiverOfNeck;
        clip.inverse();
        const Tempest::Matrix4x4 ld  = tr[pelvis] * (leadFrozen ? this->lead : quiverNow) * clip;
        const Tempest::Matrix4x4 led = IkMath::blend(IkMath::compose(turn, at), ld * IkMath::compose(turn, at), qFollow);
        at   = IkMath::position(led);
        turn = IkMath::rotationOf(led);
        bend = bend + (IkMath::mul(IkMath::rotationOf(ld), bend) - bend) * qFollow;
        }
      if(toString > 0.f) {
        at   = at + (nock - at) * toString;
        turn = IkMath::toMat3(IkMath::slerp(IkMath::toQuat(turn), IkMath::toQuat(rA), toString));
        bend = bend + (eA - bend) * toString;
        }
      if(!moveHand(tr, at, &bend))
        return;
      IkMath::rotateAbout(tr, handTree, IkMath::mul(turn, IkMath::transpose(IkMath::rotationOf(tr[hand]))),
                          IkMath::position(tr[hand]));
      miss = IkMath::length(IkMath::position(tr[hand]) - at);
      }

    void measureReload(const Tempest::Matrix4x4* tr, size_t numBones) {
      rq        = BowDraw::Probe();
      drawn     = -1;
      rq.own    = holding && own && ownHeld;
      rq.reload = holding ? reloadP : -1.f;
      rq.led    = rq.own ? qFollow : 0.f;
      if(!valid || chest >= numBones || head >= numBones || hand >= numBones || fore >= numBones || slot >= numBones)
        return;
      Tempest::Matrix4x4 inv = tr[chest];
      inv.inverse();
      auto in = [&](const Tempest::Vec3& w) { Tempest::Vec3 v = w; inv.project(v); return v; };
      rq.headAt     = in(IkMath::position(tr[head]));
      rq.crownAt    = crown < numBones ? in(IkMath::position(tr[crown])) : rq.headAt;
      rq.shoulderAt = in(IkMath::position(tr[upper]));
      rq.gripAt     = bowHand < numBones ? in(IkMath::position(tr[bowHand]) - slid) : Tempest::Vec3();
      rq.slotAt     = in(IkMath::position(tr[slot]));
      rq.foreAt     = in(IkMath::position(tr[fore]));
      {
        auto bend = [](Tempest::Vec3 a, Tempest::Vec3 b) {
          const float la = a.length(), lb = b.length();
          if(la < 1e-4f || lb < 1e-4f)
            return -1.f;
          return std::acos(std::clamp(Tempest::Vec3::dotProduct(a, b) / (la * lb), -1.f, 1.f)) * 180.f / kPi;
          };
        const Tempest::Vec3 sh = IkMath::position(tr[upper]);
        const Tempest::Vec3 el = IkMath::position(tr[fore]);
        const Tempest::Vec3 wr = IkMath::position(tr[hand]);
        rq.elbow = bend(el - sh, wr - el);
        if(finger < numBones)
          rq.wrist = bend(wr - el, IkMath::position(tr[finger]) - wr);
      }
      const Tempest::Vec3 ax = arrowAxis(tr[slot]);
      const Tempest::Vec3 sl = IkMath::position(tr[slot]);
      rq.arrowNock = in(sl - ax * ArrowNock);
      rq.arrowTip  = in(sl + ax * ArrowTip);
      if(hasString && bowHand < numBones) {
        Tempest::Vec3 rest, pull;
        stringNow(tr, rest, pull);
        rq.nockAt = in(rest);
        }
      const Tempest::Vec3 pv = pelvis < numBones ? in(IkMath::position(tr[pelvis])) : Tempest::Vec3(-25.f, 0.f, 0.f);
      auto trunk = [&](const Tempest::Vec3& q) {
        if(q.x > TrunkTop || q.x < pv.x)
          return 99.f;
        const float t  = (q.x - pv.x) / std::max(-pv.x, 1.f);
        const float cy = pv.y * (1.f - std::clamp(t, 0.f, 1.f));
        const float cz = pv.z * (1.f - std::clamp(t, 0.f, 1.f));
        const float y  = q.y - cy, z = q.z - cz;
        const float r  = std::sqrt(y * y + z * z);
        const float k  = std::sqrt((y / TrunkWide) * (y / TrunkWide) + (z / TrunkDeep) * (z / TrunkDeep));
        return k > 1e-4f ? r * (1.f - 1.f / k) : -std::min(TrunkWide, TrunkDeep);
        };
      auto along = [&](const Tempest::Vec3& a, const Tempest::Vec3& b, auto f) {
        float best = 99.f;
        for(int i = 0; i <= 8; ++i)
          best = std::min(best, f(a + (b - a) * (float(i) / 8.f)));
        return best;
        };
      const Tempest::Vec3 hd = in(IkMath::position(tr[hand]));
      const Tempest::Vec3 fm = (rq.foreAt + hd) * 0.5f;
      rq.torsoHand  = trunk(hd);
      rq.torsoFore  = along(fm, hd, trunk);
      rq.torsoArrow = inHand ? along(rq.arrowNock, rq.arrowTip, trunk) : 99.f;
      if(!quiverKnown || pelvis >= numBones)
        return;
      const Tempest::Matrix4x4 q     = tr[pelvis] * quiverNow;
      const Tempest::Vec3      mouth = IkMath::position(q);
      const Tempest::Vec3      down  = IkMath::normalize(Tempest::Vec3(-q.at(1, 0), -q.at(1, 1), -q.at(1, 2)));
      rq.quiver = true;
      rq.qMouth = in(mouth);
      rq.qAxis  = in(mouth + down) - rq.qMouth;
      auto tube = [&](const Tempest::Vec3& w) {
        const float t = IkMath::dot(w - mouth, down);
        if(t < 0.f || t > Quiver::Length)
          return 99.f;
        const float r = Quiver::MouthRadius + (Quiver::BottomRadius - Quiver::MouthRadius) * t / Quiver::Length;
        return IkMath::length(w - mouth - down * t) - r;
        };
      const Tempest::Vec3 hw = IkMath::position(tr[hand]);
      const Tempest::Vec3 fw = (IkMath::position(tr[fore]) + hw) * 0.5f;
      rq.tubeHand = tube(hw);
      rq.tubeFore = along(fw, hw, tube);
      if(inHand) {
        const Tempest::Vec3 tip = sl + ax * ArrowTip, nk = sl - ax * ArrowNock;
        rq.tipIn = IkMath::dot(tip - mouth, down);
        if(rq.tipIn > 0.f) {
          float off = 0;
          for(int i = 0; i <= 16; ++i) {
            const Tempest::Vec3 w = nk + (tip - nk) * (float(i) / 16.f);
            const float         t = IkMath::dot(w - mouth, down);
            if(t >= 0.f)
              off = std::max(off, IkMath::length(w - mouth - down * t));
            }
          rq.offAxis = off;
          }
        if(rq.own && rq.tipIn > 0.f && reloadP >= BowDraw::OwnTake - 0.02f && reloadP < BowDraw::OwnShelf)
          drawn = std::max(0.f, BowDraw::TipDepth - rq.tipIn);
        }
      }

    void implApply(Tempest::Matrix4x4* tr, size_t numBones) {
      relShown = 0;
      seen     = Tempest::Vec3();
      travel   = 0;
      miss     = 0;
      shown    = 1;
      bowMove  = 0;
      bowMiss  = 0;
      overGrip = atMiddle = nockGap = square = cant = 0;
      slid     = Tempest::Vec3();
      if(!holding)
        ownStarted = false;
      if(!valid || upperTree.back() >= numBones || foreTree.back() >= numBones || handTree.back() >= numBones ||
         slot >= numBones || bowHand >= numBones)
        return;

      const Tempest::Vec3 slotAt = IkMath::position(tr[slot]);
      const Tempest::Vec3 axis   = arrowAxis(tr[slot]);
      const Tempest::Vec3 grip   = IkMath::position(tr[bowHand]);
      const float         ahead  = IkMath::dot(grip - slotAt, axis);
      Tempest::Vec3 way = axis;
      Tempest::Vec3 rest, pull;
      fit = offset = angle = -1;
      if(hasString) {
        stringNow(tr, rest, pull);
        span = IkMath::length(pull);
        } else {
        span = given > 0.f ? given : ahead - Brace;
        }
      if(ahead <= 0.f || span <= 0.f || span > MaxSpan) {
        span = 0;
        return;
        }

      Tempest::Vec3 shift = {};
      Tempest::Vec3 up    = {};
      bool          bowHeld = false;
      Tempest::Vec3 nock    = slotAt;
      if(hasString) {
        const Tempest::Vec3 high = turnOf(tr[bowHand], stringHigh);
        up = IkMath::normalize(turnOf(tr[bowHand], bowAxis));
        const Tempest::Vec3 forward = IkMath::normalize(Tempest::Vec3(frameNow.at(2, 0), 0.f, frameNow.at(2, 2)));
        const Tempest::Vec3 vert    = active ? AimFrame::up(axis, forward) : IkMath::Up - axis * axis.y;
        if(IkMath::dot(up, vert) < 0.f)
          up = up * -1.f;
        nock = slotAt + axis * IkMath::dot(rest + high - slotAt, axis);
        if(align > 0.f && IkMath::length(up) > 0.5f && (active || IkMath::length(vert) > 0.1f) &&
           !lHandTree.empty() && lHandTree.back() < numBones) {
          float lean = 0;
          if(lUpper < numBones) {
            const Tempest::Vec3 v    = IkMath::normalize(vert);
            const Tempest::Vec3 u    = IkMath::normalize(up - axis * IkMath::dot(up, axis));
            const float         roll = std::atan2(IkMath::dot(axis, IkMath::cross(v, u)), IkMath::dot(v, u));
            const float         side = IkMath::dot(IkMath::cross(axis, v),
                                                   IkMath::position(tr[upper]) - IkMath::position(tr[lUpper]));
            const float         want = cantK * BowDraw::CantAngle * kPi / 180.f * (side >= 0.f ? 1.f : -1.f);
            lean = align * (want - roll);
            if(std::abs(lean) > 1e-4f)
              cantHand(tr, slotAt, axis, lean);
            else
              lean = 0;
            }
          alignBow(tr, up, nock, axis, lean);
          bowHeld = true;
          stringNow(tr, rest, pull);
          if(lean != 0.f)
            up = IkMath::mul(IkMath::axisAngle(axis, lean), up);
          shift = rest + pull - nock;
          }
        fit    = IkMath::length(IkMath::cross(rest + pull - slotAt, axis));
        offset = IkMath::length(IkMath::cross(rest - slotAt, axis));
        angle  = std::acos(std::clamp(IkMath::dot(IkMath::normalize(pull) * -1.f, axis), -1.f, 1.f)) * 180.f / kPi;
        const Tempest::Vec3 side = IkMath::normalize(IkMath::cross(up, axis));
        const Tempest::Vec3 back = pull - side * (IkMath::dot(pull, side) * align);
        span = IkMath::length(back);
        way  = back * (-1.f / span);
        }

      const Tempest::Vec3 handAnim = IkMath::position(tr[hand]);
      const Tempest::Vec3 h0       = handAnim + shift;
      const Tempest::Vec3 p        = h0 - IkMath::position(tr[upper]);
      const float         arm      = Comfort * (IkMath::length(IkMath::position(tr[fore]) - IkMath::position(tr[upper])) +
                                                IkMath::length(h0 - IkMath::position(tr[fore])));
      const float         pw       = IkMath::dot(p, way);
      const float         disc     = pw * pw - IkMath::dot(p, p) + arm * arm;
      const float         reach    = disc > 0.f ? std::max(0.f, -pw + std::sqrt(disc)) : 0.f;
      const float         full     = std::min(span, reach);

      if(holding) {
        shown = (1.f - full / span) * smooth((toString - 0.8f) / 0.2f);
        if(own && ownHeld)
          ownReload(tr, numBones, h0 + way * full, axis);
        else {
          ownStarted = false;
          reload(tr, numBones, h0 + way * full, axis);
          }
        if(bowHeld)
          turnBow(tr, up, axis);
        if(hasString)
          measurePose(tr, numBones, slotAt, axis, up, nock, handAnim);
        return;
        }
      if(bowHeld)
        turnBow(tr, up, axis);
      if(hasString)
        measurePose(tr, numBones, slotAt, axis, up, nock, handAnim);
      if(weight <= 0.f && relBack * relFade <= 0.f)
        return;

      travel = full * (1.f - draw) * weight;
      shown  = 1.f - travel / span;
      const Tempest::Vec3 off = clearHead(tr, numBones, IkMath::position(tr[hand]) + shift + way * travel,
                                          releaseOffset(tr, numBones, axis));
      relShown = IkMath::length(off);
      seen     = off + axis * followBefore();
      const Tempest::Vec3 move = shift + way * travel + off;
      if(IkMath::length(move) < 0.01f)
        return;
      const Tempest::Vec3 target = IkMath::position(tr[hand]) + move;
      if(!moveHand(tr, target))
        return;
      miss = IkMath::length(IkMath::position(tr[hand]) - target);
      if(hasString)
        measurePose(tr, numBones, slotAt, axis, up, nock, handAnim);
      }

    size_t                         upper = size_t(-1), fore = size_t(-1), hand = size_t(-1);
    size_t                         slot = size_t(-1), bowHand = size_t(-1);
    size_t                         head = size_t(-1), crown = size_t(-1), chest = size_t(-1);
    size_t                         neck = size_t(-1), clav = size_t(-1), pelvis = size_t(-1);
    [[maybe_unused]] size_t        spine0 = size_t(-1);
    size_t                         finger = size_t(-1);
    std::vector<size_t>            armTree, headTree;
    size_t                         lUpper = size_t(-1), lFore = size_t(-1), lHand = size_t(-1);
    std::vector<size_t>            upperTree, foreTree, handTree;
    std::vector<size_t>            lUpperTree, lForeTree, lHandTree;
    bool                           valid = false;

    float                          weight = 0;
    float                          draw   = 1;
    float                          given  = 0;
    bool                           hasString  = false;
    Tempest::Vec3                  stringRest = {};
    Tempest::Vec3                  stringPull = {};
    Tempest::Vec3                  stringHigh = {};
    Tempest::Vec3                  bowAxis    = {};
    float                          fit = -1, offset = -1, angle = -1;
    float                          cantK = 0;
    float                          align = 0;
    float                          alignT = 0;
    float                          bowMove = 0, bowMiss = 0;
    float                          overGrip = 0, atMiddle = 0, nockGap = 0, square = 0, cant = 0;
    Tempest::Vec3                  slid = {};
    float                          gapHand = 99, gapFore = 99, gapArrow = 99;
    bool                           active  = false;
    bool                           inHand  = false;
    bool                           wasReady = false;
    float                          followT  = 1;
    float                          follow   = 0;
    float                          shotAt   = 0;
    float                          kickK    = 0;
    float                          settleK  = 1;
    float                          relBack  = 0;
    float                          relOut   = 0;
    float                          relFade  = 1;
    float                          bowKick  = 0;
    float                          bowTurn  = 0;
    Tempest::Vec3                  seen     = {};
    float                          relShown = 0;

    size_t                         nodeCount = 0;
    size_t                         bodyRoot  = size_t(-1);
    std::vector<size_t>            bodyTree;
    std::vector<Tempest::Matrix4x4> heldRel;
    bool                           held     = false;
    bool                           capture  = false;
    bool                           holding  = false;
    float                          toQuiver = 0;
    float                          toString = 0;
    bool                           grabKnown = false;
    Tempest::Matrix4x4             grabHand, grabElbow;
    Tempest::Matrix4x4             frameNow;
    Tempest::Vec3                  handAt;
    bool                           own = false, ownKnown = false;
    float                          reloadP = -1;
    Tempest::Matrix4x4             ownHand0, ownHead0;
    bool                           quiverKnown = false;
    Tempest::Matrix4x4             quiverNow, quiverClip;
    std::vector<Tempest::Matrix4x4> ownRel;
    Tempest::Matrix4x4             clavHeld, quiverOfNeck;
    bool                           ownHeld = false;
    float                          qFollow = 0;
    BowDraw::Probe                 rq;
    float                          drawn = -1;
    Tempest::Vec3                  ownStart;
    bool                           ownStarted = false;
    bool                           leadFrozen = false;
    Tempest::Matrix4x4             lead;

    float                          span   = 0;
    float                          travel = 0;
    float                          miss   = 0;
    float                          shown  = 1;
    bool                           trackMetrics = true;
  };

struct BowReleaseGuard final {
  bool prevEnabled = true;
  bool prevRelease = true;
  BowReleaseGuard(bool en, bool rel)
    : prevEnabled(BowDraw::isEnabled()), prevRelease(BowDraw::isReleaseEnabled()) {
    BowDraw::setEnabled(en);
    BowDraw::setReleaseEnabled(rel);
    }
  ~BowReleaseGuard() {
    BowDraw::setEnabled(prevEnabled);
    BowDraw::setReleaseEnabled(prevRelease);
    }
  BowReleaseGuard(const BowReleaseGuard&)            = delete;
  BowReleaseGuard& operator=(const BowReleaseGuard&) = delete;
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

bool probesExact(const BowDraw::Probe& a, const BowDraw::Probe& b) {
  return a.valid == b.valid &&
         floatBitsExact(a.weight, b.weight) && floatBitsExact(a.draw, b.draw) && floatBitsExact(a.span, b.span) &&
         floatBitsExact(a.travel, b.travel) && floatBitsExact(a.miss, b.miss) && floatBitsExact(a.follow, b.follow) &&
         floatBitsExact(a.back, b.back) && floatBitsExact(a.kick, b.kick) && floatBitsExact(a.turn, b.turn) &&
         floatBitsExact(a.fit, b.fit) && floatBitsExact(a.offset, b.offset) && floatBitsExact(a.angle, b.angle) &&
         floatBitsExact(a.overGrip, b.overGrip) && floatBitsExact(a.atMiddle, b.atMiddle) &&
         floatBitsExact(a.nockGap, b.nockGap) && floatBitsExact(a.square, b.square) && floatBitsExact(a.cant, b.cant) &&
         floatBitsExact(a.bowMove, b.bowMove) && floatBitsExact(a.bowMiss, b.bowMiss) &&
         floatBitsExact(a.aligned, b.aligned) &&
         floatBitsExact(a.head, b.head) && floatBitsExact(a.fore, b.fore) && floatBitsExact(a.arrow, b.arrow) &&
         a.holding == b.holding && floatBitsExact(a.nock, b.nock) && vec3Exact(a.handAt, b.handAt) &&
         a.own == b.own && floatBitsExact(a.reload, b.reload) && a.quiver == b.quiver &&
         vec3Exact(a.qMouth, b.qMouth) && vec3Exact(a.qAxis, b.qAxis) &&
         vec3Exact(a.headAt, b.headAt) && vec3Exact(a.crownAt, b.crownAt) &&
         vec3Exact(a.shoulderAt, b.shoulderAt) && vec3Exact(a.gripAt, b.gripAt) &&
         vec3Exact(a.nockAt, b.nockAt) && vec3Exact(a.slotAt, b.slotAt) &&
         vec3Exact(a.arrowNock, b.arrowNock) && vec3Exact(a.arrowTip, b.arrowTip) &&
         vec3Exact(a.foreAt, b.foreAt) &&
         floatBitsExact(a.torsoHand, b.torsoHand) && floatBitsExact(a.torsoFore, b.torsoFore) &&
         floatBitsExact(a.torsoArrow, b.torsoArrow) &&
         floatBitsExact(a.tubeHand, b.tubeHand) && floatBitsExact(a.tubeFore, b.tubeFore) &&
         floatBitsExact(a.bowHandGap, b.bowHandGap) && floatBitsExact(a.bowArrowGap, b.bowArrowGap) &&
         floatBitsExact(a.tipIn, b.tipIn) && floatBitsExact(a.offAxis, b.offAxis) &&
         floatBitsExact(a.led, b.led) && floatBitsExact(a.wrist, b.wrist) && floatBitsExact(a.elbow, b.elbow);
  }

struct BowSkelOpts final {
  bool withClavicle         = true;
  bool withSpine            = true;
  bool withArms             = true;
  bool withLeftArm          = true;
  bool withHelmet           = true;
  bool withExtraDescendants = false;
  };

Skeleton makeBowHumanoidSkeleton(size_t totalBones, std::string_view name, BowSkelOpts opts = {}) {
  asset::ModelHierarchy src{};
  auto add = [&](const char* boneName, int16_t parent, const Tempest::Matrix4x4& local) -> int16_t {
    asset::ModelHierarchyNode node{};
    node.name         = boneName;
    node.parent_index = parent;
    node.transform    = toAssetMat4(local);
    src.nodes.push_back(std::move(node));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root = add("BIP01", -1, makeOffset(0.f, 0.f, 0.f));
  int16_t padParent = root;
  if(opts.withSpine) {
    const int16_t pelvis = add("BIP01 PELVIS", root, makeOffset(0.f, 95.f, 0.f));
    const int16_t spine  = add("BIP01 SPINE", pelvis, makeOffset(0.f, 12.f, 0.f));
    const int16_t spine1 = add("BIP01 SPINE1", spine, makeOffset(0.f, 14.f, 0.f));
    const int16_t chest  = add("BIP01 SPINE2", spine1, makeOffset(0.f, 16.f, 0.f));
    padParent = chest;
    const int16_t neck   = add("BIP01 NECK", chest, makeOffset(0.f, 15.f, 0.f));
    const int16_t head   = add("BIP01 HEAD", neck, makeOffset(0.f, 12.f, 0.f));
    if(opts.withHelmet)
      (void)add("ZS_HELMET", head, makeOffset(0.f, 16.f, 0.f));
    if(opts.withExtraDescendants) {
      (void)add("AUX_HEAD_PLUME", head, makeOffset(0.f, 18.f, -2.f));
      (void)add("AUX_SPINE_BELT", spine, makeOffset(0.f, 2.f, 4.f));
      (void)add("AUX_SPINE1_STRAP", spine1, makeOffset(4.f, 2.f, -4.f));
      }

    if(opts.withArms) {
      const int16_t rParent = opts.withClavicle ? add("BIP01 R CLAVICLE", neck, makeOffset(-6.f, -2.f, 0.f)) : chest;
      const int16_t rUpper  = add("BIP01 R UPPERARM", rParent, makeOffset(-14.f, 0.f, 0.f));
      const int16_t rFore   = add("BIP01 R FOREARM", rUpper, makeOffset(-25.f, 0.f, 0.f));
      const int16_t rHand   = add("BIP01 R HAND", rFore, makeOffset(-23.f, 0.f, 0.f));
      (void)add("BIP01 R FINGER0", rHand, makeOffset(-6.f, 0.f, 0.f));
      auto arrowSlot = makeOffset(0.f, 2.f, 0.f);
      arrowSlot.rotateOY(180.f);
      (void)add("ZS_RIGHTHAND", rHand, arrowSlot);
      if(opts.withExtraDescendants) {
        (void)add("AUX_R_CLAV_PLATE", rParent, makeOffset(-4.f, 2.f, 0.f));
        (void)add("AUX_R_UPPER_PAD", rUpper, makeOffset(-10.f, 2.f, 0.f));
        (void)add("AUX_R_FORE_BRACER", rFore, makeOffset(-12.f, 1.f, 0.f));
        (void)add("AUX_R_HAND_RING", rHand, makeOffset(-3.f, 0.f, 1.f));
        }

      if(opts.withLeftArm) {
        const int16_t lClav  = add("BIP01 L CLAVICLE", neck, makeOffset(6.f, -2.f, 0.f));
        const int16_t lUpper = add("BIP01 L UPPERARM", lClav, makeOffset(14.f, 0.f, 0.f));
        const int16_t lFore  = add("BIP01 L FOREARM", lUpper, makeOffset(25.f, 0.f, 0.f));
        const int16_t lHand  = add("BIP01 L HAND", lFore, makeOffset(23.f, 0.f, 0.f));
        (void)add("BIP01 L FINGER0", lHand, makeOffset(6.f, 0.f, 0.f));
        (void)add("ZS_LEFTHAND", lHand, makeOffset(0.f, 1.f, 0.f));
        if(opts.withExtraDescendants) {
          (void)add("AUX_L_UPPER_PAD", lUpper, makeOffset(10.f, 2.f, 0.f));
          (void)add("AUX_L_FORE_GUARD", lFore, makeOffset(12.f, 1.f, 0.f));
          (void)add("AUX_L_HAND_GLOVE", lHand, makeOffset(3.f, 0.f, 1.f));
          }
        } else {
        (void)add("ZS_LEFTHAND", chest, makeOffset(45.f, 10.f, 12.f));
        }
      }

    const int16_t lThigh = add("BIP01 L THIGH", pelvis, makeOffset(11.f, -8.f, 0.f));
    const int16_t lCalf  = add("BIP01 L CALF", lThigh, makeOffset(0.f, -42.f, 0.f));
    const int16_t lFoot  = add("BIP01 L FOOT", lCalf, makeOffset(0.f, -40.f, 0.f));
    (void)add("BIP01 L TOE", lFoot, makeOffset(0.f, 0.f, 14.f));

    const int16_t rThigh = add("BIP01 R THIGH", pelvis, makeOffset(-11.f, -8.f, 0.f));
    const int16_t rCalf  = add("BIP01 R CALF", rThigh, makeOffset(0.f, -42.f, 0.f));
    const int16_t rFoot  = add("BIP01 R FOOT", rCalf, makeOffset(0.f, -40.f, 0.f));
    (void)add("BIP01 R TOE", rFoot, makeOffset(0.f, 0.f, 14.f));
    } else if(opts.withArms) {
    const int16_t rUpper = add("BIP01 R UPPERARM", root, makeOffset(-20.f, 140.f, 0.f));
    const int16_t rFore  = add("BIP01 R FOREARM", rUpper, makeOffset(-25.f, 0.f, 0.f));
    const int16_t rHand  = add("BIP01 R HAND", rFore, makeOffset(-23.f, 0.f, 0.f));
    auto arrowSlot = makeOffset(0.f, 2.f, 0.f);
    arrowSlot.rotateOY(180.f);
    (void)add("ZS_RIGHTHAND", rHand, arrowSlot);

    const int16_t lUpper = add("BIP01 L UPPERARM", root, makeOffset(20.f, 140.f, 0.f));
    const int16_t lFore  = add("BIP01 L FOREARM", lUpper, makeOffset(25.f, 0.f, 0.f));
    const int16_t lHand  = add("BIP01 L HAND", lFore, makeOffset(23.f, 0.f, 0.f));
    (void)add("ZS_LEFTHAND", lHand, makeOffset(0.f, 1.f, 0.f));
    }

  const size_t initialBones = std::min(totalBones, MaxSkeletalNodes);
  while(src.nodes.size() < initialBones) {
    const std::string extraName = "BIP01_EXTRA_" + std::to_string(src.nodes.size());
    const float off = float(src.nodes.size() % 7) * 0.5f;
    (void)add(extraName.c_str(), padParent, makeOffset(off, 1.f, -off));
    }

  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = { 80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  Skeleton sk(src, nullptr, name);

  if(totalBones > sk.nodes.size()) {
    const size_t padIdx = size_t(padParent);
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

// Valid full-bow humanoid skeleton where children precede parents (ordered == false).
Skeleton makeUnorderedBowSkeleton(std::string_view name) {
  struct RawNode final {
    const char*        name;
    int                logicalParent;
    Tempest::Matrix4x4 local;
    };

  auto arrowSlot = makeOffset(0.f, 2.f, 0.f);
  arrowSlot.rotateOY(180.f);

  const RawNode raw[] = {
    {"AUX_R_HAND_RING",   4,  makeOffset(-3.f, 0.f, 1.f)},    // 0
    {"ZS_RIGHTHAND",      4,  arrowSlot},                      // 1
    {"BIP01 R FINGER0",   4,  makeOffset(-6.f, 0.f, 0.f)},    // 2
    {"AUX_R_FORE_BRACER", 5,  makeOffset(-12.f, 1.f, 0.f)},   // 3
    {"BIP01 R HAND",      5,  makeOffset(-23.f, 0.f, 0.f)},   // 4
    {"BIP01 R FOREARM",   6,  makeOffset(-25.f, 0.f, 0.f)},   // 5
    {"BIP01 R UPPERARM",  7,  makeOffset(-14.f, 0.f, 0.f)},   // 6
    {"BIP01 R CLAVICLE", 16,  makeOffset(-6.f, -2.f, 0.f)},   // 7
    {"ZS_LEFTHAND",      10,  makeOffset(0.f, 1.f, 0.f)},     // 8
    {"BIP01 L FINGER0",  10,  makeOffset(6.f, 0.f, 0.f)},     // 9
    {"BIP01 L HAND",     11,  makeOffset(23.f, 0.f, 0.f)},    // 10
    {"BIP01 L FOREARM",  12,  makeOffset(25.f, 0.f, 0.f)},    // 11
    {"BIP01 L UPPERARM", 13,  makeOffset(14.f, 0.f, 0.f)},    // 12
    {"BIP01 L CLAVICLE", 16,  makeOffset(6.f, -2.f, 0.f)},    // 13
    {"ZS_HELMET",        15,  makeOffset(0.f, 16.f, 0.f)},    // 14
    {"BIP01 HEAD",       16,  makeOffset(0.f, 12.f, 0.f)},    // 15
    {"BIP01 NECK",       17,  makeOffset(0.f, 15.f, 0.f)},    // 16
    {"BIP01 SPINE2",     18,  makeOffset(0.f, 16.f, 0.f)},    // 17
    {"BIP01 SPINE1",     19,  makeOffset(0.f, 14.f, 0.f)},    // 18
    {"BIP01 SPINE",      20,  makeOffset(0.f, 12.f, 0.f)},    // 19
    {"BIP01 PELVIS",     21,  makeOffset(0.f, 95.f, 0.f)},    // 20
    {"BIP01",            -1,  makeOffset(0.f, 0.f, 0.f)},     // 21
    {"AUX_SPINE_BELT",   19,  makeOffset(0.f, 2.f, 4.f)},     // 22
    };

  asset::ModelHierarchy src{};
  src.nodes.reserve(sizeof(raw) / sizeof(raw[0]));
  for(const auto& r : raw) {
    asset::ModelHierarchyNode n{};
    n.name         = r.name;
    n.parent_index = int16_t(r.logicalParent);
    n.transform    = toAssetMat4(r.local);
    src.nodes.push_back(std::move(n));
    }
  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = { 80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  Skeleton sk(src, nullptr, name);
  require(!sk.ordered, "unordered BowDraw skeleton fixture must set ordered == false");
  return sk;
  }

std::vector<Tempest::Matrix4x4> makeWorldPose(const Skeleton& skel, const Tempest::Matrix4x4& object,
                                              float pelvisYawDeg = 0.f, float chestShiftZ = 0.f) {
  const size_t n      = skel.nodes.size();
  const size_t pelvis = skel.findNode("BIP01 PELVIS");
  const size_t chest  = skel.findNode("BIP01 SPINE2");

  std::vector<Tempest::Matrix4x4> local(n);
  for(size_t i = 0; i < n; ++i) {
    local[i] = skel.nodes[i].tr;
    if(pelvisYawDeg != 0.f && i == pelvis)
      local[i].rotateOY(pelvisYawDeg);
    if(chestShiftZ != 0.f && i == chest)
      local[i].translate(0.f, 0.f, chestShiftZ);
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

Animation::Sequence makeReloadSequence(const Skeleton& skel, bool ownReload) {
  Animation::Sequence seq;
  seq.name       = BowDraw::ReloadAnim;
  seq.layer      = 1;
  seq.animCls    = Animation::Loop;
  seq.ownReload  = ownReload;
  seq.reloadAnim = true;
  seq.data       = std::make_shared<Animation::AnimData>();
  auto& data     = *seq.data;
  data.numFrames = 32;
  data.fpsRate   = 30.f;
  const size_t n = skel.nodes.size();
  data.nodeIndex.reserve(n);
  for(size_t b = 0; b < n; ++b)
    data.nodeIndex.push_back(uint32_t(b));

  const size_t chest = skel.findNode("BIP01 SPINE2");
  const size_t rHand = skel.findNode("BIP01 R HAND");
  const size_t head  = skel.findNode("BIP01 HEAD");

  data.samples.reserve(size_t(data.numFrames) * n);
  for(size_t f = 0; f < data.numFrames; ++f) {
    const float s = float(f) / float(data.numFrames - 1);
    for(size_t b = 0; b < n; ++b) {
      auto local = skel.nodes[b].tr;
      if(b == chest)
        local.rotateOY(12.f * std::sin(s * kPi));
      if(b == head)
        local.rotateOY(-8.f * s);
      if(b == rHand)
        local.translate(0.f, -3.f * s, -4.f * s);
      asset::AnimationSample sample{};
      const auto q    = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(local)));
      sample.rotation = {q.w, q.x, q.y, q.z};
      sample.position = {local.at(3, 0), local.at(3, 1), local.at(3, 2)};
      data.samples.push_back(sample);
      }
    }
  data.setupMoveTr();
  return seq;
  }

BowDraw::Input makeDrawInput(uint64_t dtMs = 200, float draw = 0.75f,
                             bool hasString = true, float cant = 0.f) {
  BowDraw::Input in{};
  in.active     = true;
  in.ready      = true;
  in.draw       = draw;
  in.span       = 40.f;
  in.reload     = -1.f;
  in.arrow      = true;
  in.hasString  = hasString;
  in.stringRest = {0.f, 0.f, 0.f};
  in.stringPull = {-40.f, 0.f, 0.f};
  in.stringHigh = {0.f, 2.f, 0.f};
  in.bowAxis    = {0.f, 1.f, 0.f};
  in.cant       = cant;
  in.dt         = dtMs;
  return in;
  }

BowDraw::Input makeReloadInput(float reloadP, bool own, bool ownKnown,
                               const Tempest::Matrix4x4& ownHand0,
                               const Tempest::Matrix4x4& ownHead0,
                               bool withQuiver, bool hasString = true) {
  BowDraw::Input in{};
  in.active      = true;
  in.ready       = false;
  in.draw        = 0.f;
  in.span        = 40.f;
  in.reload      = reloadP;
  in.reloadTime  = 1.f;
  in.arrow       = true;
  in.hasString   = hasString;
  in.stringRest  = {0.f, 0.f, 0.f};
  in.stringPull  = {-40.f, 0.f, 0.f};
  in.stringHigh  = {0.f, 2.f, 0.f};
  in.bowAxis     = {0.f, 1.f, 0.f};
  in.grabKnown   = !own;
  in.grabHand    = makeOffset(-22.f, -20.f, -15.f);
  in.grabElbow   = makeOffset(-18.f, -5.f, -10.f);
  in.own         = own;
  in.ownKnown    = ownKnown;
  in.ownHand0    = ownHand0;
  in.ownHead0    = ownHead0;
  in.quiverKnown = withQuiver;
  in.quiverNow   = makeOffset(-20.f, -40.f, -15.f);
  in.quiverClip  = makeOffset(-18.f, -35.f, -12.f);
  in.dt          = 16;
  return in;
  }

void computeOwnBases(const Skeleton& skel, Tempest::Matrix4x4& ownHand0, Tempest::Matrix4x4& ownHead0) {
  const size_t neck = skel.findNode("BIP01 NECK");
  const size_t hand = skel.findNode("BIP01 R HAND");
  const size_t head = skel.findNode("BIP01 HEAD");
  if(neck >= skel.tr.size() || hand >= skel.tr.size() || head >= skel.tr.size()) {
    ownHand0.identity();
    ownHead0.identity();
    return;
    }
  Tempest::Matrix4x4 neckInv = skel.tr[neck];
  neckInv.inverse();
  ownHand0 = neckInv * skel.tr[hand];
  ownHead0 = neckInv * skel.tr[head];
  }

void checkBowDrawGettersParity(const BowDraw& a, const BaselineBowDraw& b, const char* label) {
  require(a.isValid() == b.isValid(), label);
  require(a.isActive() == b.isActive(), label);
  require(a.needsHold() == b.needsHold(), label);
  require(a.needsApply() == b.needsApply(), label);
  require(a.string() == b.string(), label);
  require(a.aligned() == b.aligned(), label);
  require(a.loosed() == b.loosed(), label);
  require(vec3Exact(a.seenOnly(), b.seenOnly()), label);
  require(a.drawOut() == b.drawOut(), label);
  require(a.arrowInHand() == b.arrowInHand(), label);
  size_t ca = 123, ha = 123, ea = 123;
  size_t cb = 123, hb = 123, eb = 123;
  const bool ga = a.grabNodes(ca, ha, ea);
  const bool gb = b.grabNodes(cb, hb, eb);
  require(ga == gb && ca == cb && ha == hb && ea == eb, label);
  }

void checkMovedOrUnboundGettersSafe(const BowDraw& bd, const char* label) {
  require(!bd.isValid() && BowDrawRigContract::rigPtr(bd) == nullptr, label);
  require(BowDrawRigContract::rigNodeCount(bd) == 0 &&
          !BowDrawRigContract::hasBodyTree(bd) &&
          !BowDrawRigContract::hasArmTree(bd) &&
          !BowDrawRigContract::hasHeadTree(bd),
          label);
  require(!bd.isActive() && !bd.needsHold() && !bd.needsApply(), label);
  require(bd.string() == -1.f && bd.aligned() == 0.f && !bd.loosed(), label);
  require(vec3Exact(bd.seenOnly(), Tempest::Vec3{}) && bd.drawOut() == -1.f && !bd.arrowInHand(), label);
  size_t c = 77, h = 77, e = 77;
  require(!bd.grabNodes(c, h, e) && c == 77 && h == 77 && e == 77, label);
  BowDraw::Probe p{};
  p.valid   = true;
  p.weight  = 5.f;
  p.draw    = 0.5f;
  p.head    = 1.f;
  p.holding = true;
  p.own     = true;
  p.quiver  = true;
  bd.probe(p);
  require(!p.valid && p.weight == 0.f && p.draw == 0.f && p.head == 99.f &&
          !p.holding && !p.own && !p.quiver && vec3Exact(p.handAt, Tempest::Vec3{}),
          label);
  }

void testFootprintAndAllocationSharing() {
  require(sizeof(BowDraw) < sizeof(BaselineBowDraw),
          "sizeof(BowDraw) must be strictly smaller than pre-change BaselineBowDraw");
  require(sizeof(BaselineBowDraw) - sizeof(BowDraw) >= 320,
          "BowDraw must shed 9 inline std::vector<size_t> headers plus 18 size_t indices and bool valid");

  const Skeleton skel45  = makeBowHumanoidSkeleton(45, "BOWDRAW_RIG_45.MDS");
  const Skeleton skel65  = makeBowHumanoidSkeleton(65, "BOWDRAW_RIG_65.MDS");
  BowSkelOpts noArmsOpts{};
  noArmsOpts.withArms = false;
  const Skeleton skelBad = makeBowHumanoidSkeleton(20, "BOWDRAW_RIG_NOARMS.MDS", noArmsOpts);

  require(skel45.bowDrawRigCache().cachedBytes() == 0,
          "fresh 45-bone Skeleton must start with 0 cached BowDraw bytes");
  require(skel65.bowDrawRigCache().cachedBytes() == 0,
          "fresh 65-bone Skeleton must start with 0 cached BowDraw bytes");
  require(skelBad.bowDrawRigCache().cachedBytes() == 0,
          "fresh incompatible Skeleton must start with 0 cached BowDraw bytes");

  const size_t baseCpu45 = skel45.probeCpuBytes();
  const size_t baseCpu65 = skel65.probeCpuBytes();

  // Unbound defaults
  BowDraw bdUnbound;
  require(BowDrawRigContract::heldCap(bdUnbound) == 0 && BowDrawRigContract::ownCap(bdUnbound) == 0,
          "default BowDraw must have zero matrix heap capacity");
  checkMovedOrUnboundGettersSafe(bdUnbound, "default BowDraw must report safe unbound getters");

  // Cold first bind on 45-bone humanoid
  BowDraw bd45_1;
  uint64_t cold45Allocs = 0, cold45Bytes = 0;
  {
    ScopedAllocCounter counter(cold45Allocs, cold45Bytes);
    bd45_1.setSkeleton(&skel45);
  }
  require(bd45_1.isValid() && BowDrawRigContract::rigPtr(bd45_1) != nullptr,
          "45-bone humanoid must build valid BowDraw::Rig");
  require(BowDrawRigContract::rigNodeCount(bd45_1) == 45 &&
          BowDrawRigContract::hasBodyTree(bd45_1) &&
          BowDrawRigContract::hasArmTree(bd45_1) &&
          BowDrawRigContract::hasHeadTree(bd45_1),
          "45-bone humanoid must populate body/arm/head trees and nodeCount=45");
  require(BowDrawRigContract::heldCap(bd45_1) == 0 && BowDrawRigContract::ownCap(bd45_1) == 0,
          "cold bind must preserve #2274 lazy heldRel/ownRel zero capacity");
  const size_t rigBytes45 = skel45.bowDrawRigCache().cachedBytes();
  require(rigBytes45 > 0 && rigBytes45 < 2048, "compact 45-bone BowDraw::Rig must stay < 2 KiB");
  require(skel45.probeCpuBytes() == baseCpu45 + rigBytes45,
          "Skeleton::probeCpuBytes() must account for bowDrawRigCache().cachedBytes()");

  // Warm bind on 45-bone humanoid -> 0 heap allocations, exact Rig* sharing
  BowDraw bd45_2;
  uint64_t warm45Allocs = 0, warm45Bytes = 0;
  {
    ScopedAllocCounter counter(warm45Allocs, warm45Bytes);
    bd45_2.setSkeleton(&skel45);
  }
  if(kCanCountAllocs) {
    require(warm45Allocs == 0 && warm45Bytes == 0,
            "warm BowDraw::setSkeleton on cached 45-bone skeleton must perform 0 heap allocations");
    }
  require(BowDrawRigContract::rigPtr(bd45_2) == BowDrawRigContract::rigPtr(bd45_1),
          "second BowDraw bound to same Skeleton must share exact Rig pointer");
  require(BowDrawRigContract::heldCap(bd45_2) == 0 && BowDrawRigContract::ownCap(bd45_2) == 0,
          "warm bind must preserve #2274 lazy heldRel/ownRel zero capacity");
  require(skel45.bowDrawRigCache().cachedBytes() == rigBytes45,
          "repeated binds must not grow cached Rig memory");

  // Multiple Pose instances keep ArcheryIkState unallocated while idle, share Skeleton's cached BowDraw::Rig*
  // once active, and same-skeleton Pose::setSkeleton() does 0 allocs
  Pose p1, p2;
  p1.setSkeleton(&skel45);
  p2.setSkeleton(&skel45);
  require(!p1.hasArcheryIkAllocated() && !p2.hasArcheryIkAllocated(),
          "Pose::setSkeleton must keep ArcheryIkState unallocated");
  require(p1.isBowDrawValid() && p2.isBowDrawValid(),
          "Pose bound to 45-bone rig must report isBowDrawValid()");
  require(!p1.hasArcheryIkAllocated() && !p2.hasArcheryIkAllocated(),
          "Pose::isBowDrawValid() must not allocate ArcheryIkState");
  require(BowDrawRigContract::heldCap(p1.bowDrawIk()) == 0 && BowDrawRigContract::ownCap(p1.bowDrawIk()) == 0,
          "Pose::setSkeleton must keep BowDraw lazy matrix buffers at 0 capacity");
  uint64_t poseSameAllocs = 0, poseSameBytes = 0;
  {
    ScopedAllocCounter counter(poseSameAllocs, poseSameBytes);
    p1.setSkeleton(&skel45);
  }
  if(kCanCountAllocs) {
    require(poseSameAllocs == 0 && poseSameBytes == 0,
            "same-skeleton Pose::setSkeleton fast path must perform 0 total heap allocations");
    }

  // Bound-idle BowDraw copy ctor & copy assignment -> 0 total heap allocations
  BowDraw bdCopyCtor(bd45_1);
  require(BowDrawRigContract::rigPtr(bdCopyCtor) == BowDrawRigContract::rigPtr(bd45_1) &&
          BowDrawRigContract::heldCap(bdCopyCtor) == 0 && BowDrawRigContract::ownCap(bdCopyCtor) == 0,
          "bound-idle BowDraw copy ctor must share Rig pointer and keep 0 matrix capacity");
  BowDraw bdCopyAssign;
  uint64_t after45CopyAllocs = 0, after45CopyBytes = 0;
  {
    ScopedAllocCounter counter(after45CopyAllocs, after45CopyBytes);
    bdCopyAssign = bd45_1;
  }
  if(kCanCountAllocs) {
    require(after45CopyAllocs == 0 && after45CopyBytes == 0,
            "bound-idle BowDraw value copy must perform 0 heap allocations");
    }
  require(BowDrawRigContract::rigPtr(bdCopyAssign) == BowDrawRigContract::rigPtr(bd45_1) &&
          BowDrawRigContract::heldCap(bdCopyAssign) == 0 && BowDrawRigContract::ownCap(bdCopyAssign) == 0,
          "BowDraw copy assignment must share Rig pointer and keep 0 matrix capacity");

  // Pose copy ctor & bound-idle Pose copy assignment with reused BoneSlab
  Pose pCopyCtor(p1);
  require(!pCopyCtor.hasArcheryIkAllocated() && pCopyCtor.isBowDrawValid(),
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
  require(!p2.hasArcheryIkAllocated() && p2.isBowDrawValid(),
          "bound-idle Pose copy assignment must keep ArcheryIkState unallocated and valid");

  // Active Pose instances & copies share Skeleton's cached BowDraw::Rig*
  {
    const BowDraw::Input activeDraw = makeDrawInput(16, 0.5f);
    require(p1.updateBowDraw(activeDraw) && p2.updateBowDraw(activeDraw),
            "active Pose::updateBowDraw must allocate and activate BowDraw");
    require(p1.hasArcheryIkAllocated() && p2.hasArcheryIkAllocated(),
            "active Pose::updateBowDraw must allocate ArcheryIkState");
    require(BowDrawRigContract::rigPtr(p1.bowDrawIk()) == BowDrawRigContract::rigPtr(bd45_1) &&
            BowDrawRigContract::rigPtr(p2.bowDrawIk()) == BowDrawRigContract::rigPtr(bd45_1),
            "active Pose::bowDrawIk() must share Skeleton's cached BowDraw::Rig across instances");
    Pose pActiveCopy(p1);
    require(pActiveCopy.hasArcheryIkAllocated() &&
            BowDrawRigContract::rigPtr(pActiveCopy.bowDrawIk()) == BowDrawRigContract::rigPtr(p1.bowDrawIk()),
            "active Pose copy ctor must share BowDraw::Rig pointer");
    Pose pActiveAssign;
    pActiveAssign = p1;
    require(pActiveAssign.hasArcheryIkAllocated() &&
            BowDrawRigContract::rigPtr(pActiveAssign.bowDrawIk()) == BowDrawRigContract::rigPtr(p1.bowDrawIk()),
            "active Pose copy assignment must share BowDraw::Rig pointer");
  }

  // Cold & warm 65-bone bind
  BowDraw bd65_1, bd65_2;
  uint64_t cold65Allocs = 0, cold65Bytes = 0;
  {
    ScopedAllocCounter counter(cold65Allocs, cold65Bytes);
    bd65_1.setSkeleton(&skel65);
  }
  require(bd65_1.isValid() && BowDrawRigContract::rigPtr(bd65_1) != nullptr,
          "65-bone humanoid must build valid BowDraw::Rig");
  require(BowDrawRigContract::heldCap(bd65_1) == 0 && BowDrawRigContract::ownCap(bd65_1) == 0,
          "65-bone cold bind must preserve #2274 zero matrix capacity");
  const size_t rigBytes65 = skel65.bowDrawRigCache().cachedBytes();
  require(rigBytes65 > 0 && rigBytes65 < 2560, "compact 65-bone BowDraw::Rig must stay < 2.5 KiB");
  require(skel65.probeCpuBytes() == baseCpu65 + rigBytes65,
          "65-bone Skeleton::probeCpuBytes() must account for bowDrawRigCache().cachedBytes()");

  uint64_t warm65Allocs = 0, warm65Bytes = 0;
  {
    ScopedAllocCounter counter(warm65Allocs, warm65Bytes);
    bd65_2.setSkeleton(&skel65);
  }
  if(kCanCountAllocs) {
    require(warm65Allocs == 0 && warm65Bytes == 0,
            "warm BowDraw::setSkeleton on cached 65-bone skeleton must perform 0 heap allocations");
    }
  require(BowDrawRigContract::rigPtr(bd65_2) == BowDrawRigContract::rigPtr(bd65_1),
          "second BowDraw bound to same 65-bone Skeleton must share exact Rig pointer");

  // Rejected skeletons: null, 0, 1, missing/broken hierarchy, 65536, cyclic parents -> 0 allocs
  {
    BowDraw bdNull;
    uint64_t nullAllocs = 0, nullBytes = 0;
    {
      ScopedAllocCounter counter(nullAllocs, nullBytes);
      bdNull.setSkeleton(nullptr);
    }
    if(kCanCountAllocs)
      require(nullAllocs == 0 && nullBytes == 0, "nullptr setSkeleton must perform 0 heap allocations");
    require(!bdNull.isValid() && BowDrawRigContract::rigPtr(bdNull) == nullptr,
            "nullptr setSkeleton must remain invalid with null rig");
  }

  {
    Skeleton sk0 = makeBowHumanoidSkeleton(20, "BOWDRAW_EMPTY.MDS", noArmsOpts);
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
    const Skeleton sk1(src1, nullptr, "BOWDRAW_ONE.MDS");

    Skeleton sk65535 = makeBowHumanoidSkeleton(45, "BOWDRAW_65535.MDS");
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
      BowDraw bdMax;
      bdMax.setSkeleton(&sk65535);
      require(bdMax.isValid() && BowDrawRigContract::rigPtr(bdMax) != nullptr &&
              BowDrawRigContract::rigNodeCount(bdMax) == 65535 &&
              sk65535.bowDrawRigCache().cachedBytes() > 0,
              "65535-node (UINT16_MAX) skeleton must succeed and cache valid BowDraw::Rig");
    }

    Skeleton sk65536 = makeBowHumanoidSkeleton(45, "BOWDRAW_65536.MDS");
    sk65536.nodes.resize(65536);

    auto makeBroken = [](int mode) -> Skeleton {
      Skeleton sk = makeBowHumanoidSkeleton(45, "BOWDRAW_BROKEN.MDS");
      const size_t rUpper = sk.findNode("BIP01 R UPPERARM");
      const size_t rFore  = sk.findNode("BIP01 R FOREARM");
      const size_t rHand  = sk.findNode("BIP01 R HAND");
      const size_t slot   = sk.findNode("ZS_RIGHTHAND");
      const size_t lHand  = sk.findNode("BIP01 L HAND");
      const size_t lSlot  = sk.findNode("ZS_LEFTHAND");
      const size_t root   = sk.findNode("BIP01");
      switch(mode) {
        case 0: sk.setNodeName(rUpper, "MISSING"); break;
        case 1: sk.setNodeName(rFore,  "MISSING"); break;
        case 2: sk.setNodeName(rHand,  "MISSING"); break;
        case 3: sk.setNodeName(slot,   "MISSING"); break;
        case 4:
          sk.setNodeName(lSlot, "MISSING");
          sk.setNodeName(lHand, "MISSING");
          break;
        case 5: sk.nodes[rFore].parent = root; break;
        case 6: sk.nodes[rHand].parent = rUpper; break;
        case 7: sk.nodes[slot].parent  = rFore; break;
        case 8:
          sk.nodes[rUpper].parent = rFore;
          sk.nodes[rFore].parent  = rUpper;
          break;
        case 9:
          sk.nodes[root].parent  = rHand;
          sk.nodes[rHand].parent = root;
          break;
        case 10:
          sk.nodes[lSlot].parent = lSlot;
          break;
        default: break;
        }
      return sk;
      };

    std::vector<Skeleton> brokenStorage;
    brokenStorage.reserve(11);
    for(int mode = 0; mode <= 10; ++mode)
      brokenStorage.push_back(makeBroken(mode));

    std::vector<const Skeleton*> rejected = {&skelBad, &sk0, &sk1, &sk65536};
    for(const auto& b : brokenStorage)
      rejected.push_back(&b);

    for(const Skeleton* sk : rejected) {
      BowDraw b1, b2;
      uint64_t a1 = 0, by1 = 0, a2 = 0, by2 = 0;
      {
        ScopedAllocCounter counter(a1, by1);
        b1.setSkeleton(sk);
      }
      {
        ScopedAllocCounter counter(a2, by2);
        b2.setSkeleton(sk);
      }
      if(kCanCountAllocs) {
        require(a1 == 0 && by1 == 0 && a2 == 0 && by2 == 0,
                "rejected/broken/cyclic skeleton must perform 0 heap allocations on first and repeated binds");
        }
      require(!b1.isValid() && !b2.isValid() &&
              BowDrawRigContract::rigPtr(b1) == nullptr &&
              BowDrawRigContract::rigPtr(b2) == nullptr &&
              BowDrawRigContract::heldCap(b1) == 0 && BowDrawRigContract::ownCap(b1) == 0,
              "rejected/broken/cyclic skeleton must leave BowDraw invalid with null rig and 0 matrix capacity");
      require(sk->bowDrawRigCache().cachedBytes() == 0,
              "rejected/broken/cyclic skeleton must leave bowDrawRigCache().cachedBytes() == 0");
      }
  }

  // Paired before/after allocation counts comparing BaselineBowDraw vs BowDraw
  BaselineBowDraw base45_1, base45_2;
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

  BaselineBowDraw base65_1, base65_2;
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

  BowDraw after65Copy;
  uint64_t after65CopyAllocs = 0, after65CopyBytes = 0;
  {
    ScopedAllocCounter counter(after65CopyAllocs, after65CopyBytes);
    after65Copy = bd65_1;
  }

  if(kCanCountAllocs) {
    require(base45BindAllocs >= 9 && base45CopyAllocs >= 9,
            "BaselineBowDraw 45-bone bind and copy must allocate >= 9 vector buffers");
    require(base65BindAllocs >= 9 && base65CopyAllocs >= 9,
            "BaselineBowDraw 65-bone bind and copy must allocate >= 9 vector buffers");
    require(after65CopyAllocs == 0 && after65CopyBytes == 0,
            "BowDraw 65-bone value copy must perform 0 heap allocations");
    }

  std::printf("BowDraw footprint: sizeof(BaselineBowDraw)=%zu B -> sizeof(BowDraw)=%zu B | "
              "sizeof(Pose)=%zu B | sizeof(XsomaPose)=%zu B | Rig45=%zu B | Rig65=%zu B\n",
              sizeof(BaselineBowDraw), sizeof(BowDraw), sizeof(Pose), sizeof(XsomaPose), rigBytes45, rigBytes65);
  std::printf("BowDraw allocs [humanoid45] before(bind=%llu/%llu B, copy=%llu/%llu B) | "
              "after(cold=%llu/%llu B, warm=%llu/%llu B, copy=%llu/%llu B)\n",
              static_cast<unsigned long long>(base45BindAllocs), static_cast<unsigned long long>(base45BindBytes),
              static_cast<unsigned long long>(base45CopyAllocs), static_cast<unsigned long long>(base45CopyBytes),
              static_cast<unsigned long long>(cold45Allocs),     static_cast<unsigned long long>(cold45Bytes),
              static_cast<unsigned long long>(warm45Allocs),     static_cast<unsigned long long>(warm45Bytes),
              static_cast<unsigned long long>(after45CopyAllocs),static_cast<unsigned long long>(after45CopyBytes));
  std::printf("BowDraw allocs [humanoid65] before(bind=%llu/%llu B, copy=%llu/%llu B) | "
              "after(cold=%llu/%llu B, warm=%llu/%llu B, copy=%llu/%llu B)\n",
              static_cast<unsigned long long>(base65BindAllocs), static_cast<unsigned long long>(base65BindBytes),
              static_cast<unsigned long long>(base65CopyAllocs), static_cast<unsigned long long>(base65CopyBytes),
              static_cast<unsigned long long>(cold65Allocs),     static_cast<unsigned long long>(cold65Bytes),
              static_cast<unsigned long long>(warm65Allocs),     static_cast<unsigned long long>(warm65Bytes),
              static_cast<unsigned long long>(after65CopyAllocs),static_cast<unsigned long long>(after65CopyBytes));
  }

void runPairedArcheryScenario(const Skeleton& skel, const char* label) {
  Tempest::Matrix4x4 ownHand0, ownHead0;
  computeOwnBases(skel, ownHand0, ownHead0);
  const auto obj = objectAt({180.f, 12.f, -95.f}, 0.35f);

  for(const bool releaseOn : {true, false}) {
    BowReleaseGuard rg(true, releaseOn);

    for(const bool track : {false, true}) {
      BowDraw         after;
      BaselineBowDraw before;
      after.setTrackMetrics(track);
      before.setTrackMetrics(track);
      after.setSkeleton(&skel);
      before.setSkeleton(&skel);
      require(after.isValid() && before.isValid(), label);
      checkBowDrawGettersParity(after, before, label);

      auto stepBoth = [&](const BowDraw::Input& in, float yawDeg, float shiftZ) {
        const bool chA = after.update(in);
        const bool chB = before.update(in);
        require(chA == chB, label);
        checkBowDrawGettersParity(after, before, label);

        auto trA = makeWorldPose(skel, obj, yawDeg, shiftZ);
        auto trB = trA;

        after.hold(trA.data(), trA.size(), obj);
        before.hold(trB.data(), trB.size(), obj);
        require(vecMatricesExact(trA, trB), label);

        after.apply(trA.data(), trA.size());
        before.apply(trB.data(), trB.size());
        for(size_t i = 0; i < trA.size(); ++i) {
          require(matrixFinite(trA[i]), label);
          require(matricesExact(trA[i], trB[i]), label);
          }

        BowDraw::Probe pa{}, pb{};
        after.probe(pa);
        before.probe(pb);
        require(probesExact(pa, pb), label);
        checkBowDrawGettersParity(after, before, label);
        };

      // 1) Idle
      BowDraw::Input idle{};
      idle.dt = 16;
      stepBoth(idle, 0.f, 0.f);

      // 2) Draw with hasString=true, cant=0 and cant=1, then let-down
      stepBoth(makeDrawInput(200, 0.90f, true, 0.f), 0.f, 0.f);
      stepBoth(makeDrawInput(120, 0.90f, true, 1.f), 4.f, 1.f);
      stepBoth(makeDrawInput(80,  0.40f, true, 0.5f), 2.f, 0.f);

      // 3) Draw with hasString=false
      stepBoth(makeDrawInput(100, 0.85f, false, 0.f), 0.f, 0.f);

      // 4) Shot release
      BowDraw::Input shot = makeDrawInput(16, 0.f, true, 0.25f);
      shot.ready  = false;
      shot.kick   = 0.85f;
      shot.settle = 0.7f;
      stepBoth(shot, 2.f, 1.f);

      // 5) Ordinary reload sequence
      for(const float p : {0.10f, 0.25f, 0.60f, 0.85f, 1.f})
        stepBoth(makeReloadInput(p, false, false, ownHand0, ownHead0, false, true), 12.f, 6.f);

      // 6) Re-draw and own-clip reload sequence
      stepBoth(makeDrawInput(200, 0.85f, true, 0.f), 0.f, 0.f);
      for(const float p : {0.05f, 0.15f, 0.36f, 0.50f, 0.88f, 1.f})
        stepBoth(makeReloadInput(p, true, true, ownHand0, ownHead0, true, true), 10.f, 4.f);

      // 7) Exit aim cleanly
      BowDraw::Input off{};
      off.active = false;
      off.ready  = false;
      off.dt     = 100;
      for(int i = 0; i < 4; ++i)
        stepBoth(off, 0.f, 0.f);
      }
    }
  }

void testSubtreeAndFunctionalParity() {
  // 1. Bit-for-bit matrix, Probe, and getter parity across all rig topologies
  {
    const Skeleton sk45        = makeBowHumanoidSkeleton(45, "BOWDRAW_PARITY_45.MDS");
    const Skeleton sk65        = makeBowHumanoidSkeleton(65, "BOWDRAW_PARITY_65.MDS");
    const Skeleton skUnordered = makeUnorderedBowSkeleton("BOWDRAW_PARITY_UNORDERED.MDS");

    BowSkelOpts armsOnlyOpts{};
    armsOnlyOpts.withSpine = false;
    const Skeleton skArmsOnly  = makeBowHumanoidSkeleton(16, "BOWDRAW_PARITY_ARMSONLY.MDS", armsOnlyOpts);

    BowSkelOpts noLeftOpts{};
    noLeftOpts.withLeftArm = false;
    const Skeleton skNoLeftArm = makeBowHumanoidSkeleton(32, "BOWDRAW_PARITY_NOLEFT.MDS", noLeftOpts);

    BowSkelOpts noClavOpts{};
    noClavOpts.withClavicle = false;
    const Skeleton skNoClav    = makeBowHumanoidSkeleton(34, "BOWDRAW_PARITY_NOCLAV.MDS", noClavOpts);

    BowSkelOpts noHelmOpts{};
    noHelmOpts.withHelmet = false;
    const Skeleton skNoHelmet  = makeBowHumanoidSkeleton(34, "BOWDRAW_PARITY_NOHELM.MDS", noHelmOpts);

    BowSkelOpts extraOpts{};
    extraOpts.withExtraDescendants = true;
    const Skeleton skExtra     = makeBowHumanoidSkeleton(58, "BOWDRAW_PARITY_EXTRA.MDS", extraOpts);

    const Skeleton sk110       = makeBowHumanoidSkeleton(110, "BOWDRAW_PARITY_110.MDS", extraOpts);

    runPairedArcheryScenario(sk45,        "45-bone ordered humanoid parity");
    runPairedArcheryScenario(sk65,        "65-bone ordered humanoid parity");
    runPairedArcheryScenario(skUnordered, "unordered (ordered == false) humanoid parity");
    runPairedArcheryScenario(skArmsOnly,  "armsOnly partial rig parity");
    runPairedArcheryScenario(skNoLeftArm, "noLeftArm partial rig parity");
    runPairedArcheryScenario(skNoClav,    "noClavicle partial rig parity");
    runPairedArcheryScenario(skNoHelmet,  "noHelmet partial rig parity");
    runPairedArcheryScenario(skExtra,     "extra-descendants rig parity");
    runPairedArcheryScenario(sk110,       "110-bone humanoid rig parity");
  }

  // 2. Pose::updateBowDraw + Pose::save / Pose::load uncompressed size invariance & round-trip parity
  {
    const Skeleton skel = makeBowHumanoidSkeleton(45, "BOWDRAW_POSE_SAVE.MDS");
    AnimationSolver solver;
    solver.setSkeleton(&skel);
    const Animation::Sequence reloadSeq = makeReloadSequence(skel, true);

    Tempest::Matrix4x4 ownHand0, ownHead0;
    computeOwnBases(skel, ownHand0, ownHead0);
    const auto obj = objectAt({260.f, 15.f, -140.f}, 0.6f);

    Pose pFreshIdle;
    pFreshIdle.setSkeleton(&skel);
    pFreshIdle.setObjectMatrix(obj, true);
    pFreshIdle.update(1000, true);

    std::vector<uint8_t> freshIdleBytes;
    {
      Tempest::MemWriter w(freshIdleBytes);
      Serialize out(w);
      out.setEntry("pose");
      pFreshIdle.save(out);
    }

    Pose pIdle;
    pIdle.setSkeleton(&skel);
    pIdle.setObjectMatrix(obj, true);
    pIdle.update(1000, true);
    require(pIdle.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1000),
            "own-reload sequence must start on idle reference Pose");
    pIdle.update(1000, true);
    pIdle.update(1016, true);
    pIdle.update(1032, true);

    std::vector<uint8_t> idleBytes;
    {
      Tempest::MemWriter w(idleBytes);
      Serialize out(w);
      out.setEntry("pose");
      pIdle.save(out);
    }

    Pose pActive;
    pActive.setSkeleton(&skel);
    pActive.setObjectMatrix(obj, true);
    pActive.update(1000, true);
    require(pActive.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1000),
            "own-reload sequence must start on Pose");
    pActive.update(1000, true);

    require(pActive.updateBowDraw(makeDrawInput(200, 0.85f, true, 0.5f)),
            "Pose::updateBowDraw must trigger pose rebuild on active draw");
    pActive.update(1016, true);
    require(pActive.updateBowDraw(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true)),
            "Pose::updateBowDraw must advance own-clip reload");
    pActive.update(1032, true);
    require(BowDrawRigContract::heldCap(pActive.bowDrawIk()) >= skel.nodes.size() &&
            BowDrawRigContract::ownCap(pActive.bowDrawIk()) >= skel.nodes.size(),
            "active Pose own-clip reload must lazily allocate heldRel and ownRel");

    std::vector<uint8_t> activeBytes;
    {
      Tempest::MemWriter w(activeBytes);
      Serialize out(w);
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
              "BowDraw::Rig must have zero impact on uncompressed Pose::save entry size");
    }

    Pose pLoaded;
    pLoaded.setSkeleton(&skel);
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
    require(!pLoaded.hasArcheryIkAllocated() && pLoaded.isBowDrawValid() && !pLoaded.bowDrawIk().isActive() &&
            BowDrawRigContract::heldCap(pLoaded.bowDrawIk()) == 0 &&
            BowDrawRigContract::ownCap(pLoaded.bowDrawIk()) == 0,
            "loaded Pose must have valid BowDraw with unallocated ArcheryIkState and zero lazy matrix buffer capacity");
    require(pLoaded.updateBowDraw(makeDrawInput(16, 0.5f)) &&
            BowDrawRigContract::rigPtr(pLoaded.bowDrawIk()) == BowDrawRigContract::rigPtr(pActive.bowDrawIk()),
            "reactivated loaded Pose must share Skeleton's cached BowDraw::Rig");

    // Rebinding Pose resets BowDraw and serializes identically to fresh idle Pose
    pActive.setSkeleton(nullptr);
    pActive.setSkeleton(&skel);
    pActive.setObjectMatrix(obj, true);
    pActive.update(1000, true);
    std::vector<uint8_t> resetBytes;
    {
      Tempest::MemWriter w(resetBytes);
      Serialize out(w);
      out.setEntry("pose");
      pActive.save(out);
    }
    require(resetBytes == freshIdleBytes, "reset Pose after BowDraw must serialize identically to fresh idle Pose");
  }
  }

void testLifecycleEdgeCasesAndConcurrency() {
  const Skeleton skel45  = makeBowHumanoidSkeleton(45, "BOWDRAW_LIFE_45.MDS");
  const Skeleton skel65  = makeBowHumanoidSkeleton(65, "BOWDRAW_LIFE_65.MDS");
  BowSkelOpts noArmsOpts{};
  noArmsOpts.withArms = false;
  const Skeleton skelBad = makeBowHumanoidSkeleton(20, "BOWDRAW_LIFE_BAD.MDS", noArmsOpts);
  const auto     obj     = makeOffset(30.f, 0.f, -40.f);

  auto driveDirtyOwnReload = [&](BowDraw& bd, const Skeleton& sk) {
    Tempest::Matrix4x4 ownHand0, ownHead0;
    computeOwnBases(sk, ownHand0, ownHead0);

    auto tr = makeWorldPose(sk, obj);
    bd.update(makeDrawInput(200, 0.9f, true, 0.5f));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    tr = makeWorldPose(sk, obj, 10.f, 5.f);
    bd.update(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    tr = makeWorldPose(sk, obj, 12.f, 5.f);
    bd.update(makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    tr = makeWorldPose(sk, obj, 14.f, 5.f);
    bd.update(makeReloadInput(0.90f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    require(BowDrawRigContract::heldCap(bd) > 0 && BowDrawRigContract::ownCap(bd) > 0 &&
            BowDrawRigContract::held(bd) && BowDrawRigContract::ownHeld(bd) &&
            BowDrawRigContract::ownStarted(bd) && BowDrawRigContract::leadFrozen(bd) &&
            BowDrawRigContract::activeFlag(bd) && BowDrawRigContract::weight(bd) > 0.f,
            "dirty fixture must populate both matrix buffers and all dirty flags");
    };

  // 1. Rebind chain: valid1 -> valid2 -> same -> incompatible -> valid1 -> nullptr
  {
    BowDraw bd;
    bd.setSkeleton(&skel45);
    const void* rig45Ptr = BowDrawRigContract::rigPtr(bd);
    require(rig45Ptr != nullptr && bd.isValid(), "initial bind must succeed");
    driveDirtyOwnReload(bd, skel45);

    // Rebind to valid2 (skel65)
    bd.setSkeleton(&skel65);
    const void* rig65Ptr = BowDrawRigContract::rigPtr(bd);
    require(bd.isValid() && rig65Ptr != nullptr && rig65Ptr != rig45Ptr,
            "rebind to second valid skeleton must switch Rig pointer");
    require(BowDrawRigContract::rigNodeCount(bd) == 65 &&
            BowDrawRigContract::heldCap(bd) == 0 && BowDrawRigContract::ownCap(bd) == 0,
            "rebind to second valid skeleton must free heldRel/ownRel to 0 capacity");
    require(!BowDrawRigContract::held(bd) && !BowDrawRigContract::ownHeld(bd) &&
            !BowDrawRigContract::ownStarted(bd) && !BowDrawRigContract::leadFrozen(bd) &&
            !bd.isActive() && bd.needsHold() && bd.needsApply() && BowDrawRigContract::weight(bd) == 0.f,
            "rebind to second valid skeleton must clear dirty state and restore default trackMetrics=true");
    bd.setTrackMetrics(false);
    require(!bd.needsHold() && !bd.needsApply(),
            "idle valid BowDraw with trackMetrics=false must report !needsHold() && !needsApply()");

    // Make dirty on skel65, then same-skeleton rebind -> 0 allocs, same Rig*, frees heldRel/ownRel
    driveDirtyOwnReload(bd, skel65);
    uint64_t rebindSameAllocs = 0, rebindSameBytes = 0;
    {
      ScopedAllocCounter counter(rebindSameAllocs, rebindSameBytes);
      bd.setSkeleton(&skel65);
    }
    if(kCanCountAllocs)
      require(rebindSameAllocs == 0 && rebindSameBytes == 0,
              "same-skeleton BowDraw::setSkeleton rebind must perform 0 heap allocations");
    require(BowDrawRigContract::rigPtr(bd) == rig65Ptr &&
            BowDrawRigContract::heldCap(bd) == 0 && BowDrawRigContract::ownCap(bd) == 0 &&
            !bd.isActive() && !BowDrawRigContract::held(bd) && !BowDrawRigContract::ownHeld(bd) &&
            bd.needsHold() && bd.needsApply(),
            "same-skeleton rebind must reuse Rig*, free heldRel/ownRel, and clear dirty state");
    bd.setTrackMetrics(false);
    require(!bd.needsHold() && !bd.needsApply(),
            "idle same-skeleton rebind with trackMetrics=false must report !needsHold() && !needsApply()");

    // Rebind to incompatible skeleton -> 0 allocs, invalid, null rig, 0 capacity
    driveDirtyOwnReload(bd, skel65);
    uint64_t rebindBadAllocs = 0, rebindBadBytes = 0;
    {
      ScopedAllocCounter counter(rebindBadAllocs, rebindBadBytes);
      bd.setSkeleton(&skelBad);
    }
    if(kCanCountAllocs)
      require(rebindBadAllocs == 0 && rebindBadBytes == 0,
              "rebind to incompatible skeleton must perform 0 heap allocations");
    checkMovedOrUnboundGettersSafe(bd, "rebind to incompatible skeleton must reset BowDraw cleanly");
    require(BowDrawRigContract::heldCap(bd) == 0 && BowDrawRigContract::ownCap(bd) == 0,
            "rebind to incompatible skeleton must free heldRel/ownRel");

    // Rebind back to valid1 -> dirty -> nullptr
    bd.setSkeleton(&skel45);
    require(bd.isValid() && BowDrawRigContract::rigPtr(bd) == rig45Ptr,
            "rebind back to first skeleton must reuse cached Rig");
    driveDirtyOwnReload(bd, skel45);
    uint64_t rebindNullAllocs = 0, rebindNullBytes = 0;
    {
      ScopedAllocCounter counter(rebindNullAllocs, rebindNullBytes);
      bd.setSkeleton(nullptr);
    }
    if(kCanCountAllocs)
      require(rebindNullAllocs == 0 && rebindNullBytes == 0,
              "rebind to nullptr must perform 0 heap allocations");
    checkMovedOrUnboundGettersSafe(bd, "rebind to nullptr must reset BowDraw cleanly");
    require(BowDrawRigContract::heldCap(bd) == 0 && BowDrawRigContract::ownCap(bd) == 0,
            "rebind to nullptr must free heldRel/ownRel");
  }

  // 2. Active / mid-own-reload copy isolation & 0-alloc move with moved-from getter safety
  {
    BowDraw bdOrig;
    bdOrig.setSkeleton(&skel45);
    const void* rigPtr = BowDrawRigContract::rigPtr(bdOrig);
    driveDirtyOwnReload(bdOrig, skel45);

    BowDraw bdCopy(bdOrig);
    BowDraw bdAssign;
    bdAssign = bdOrig;
    require(BowDrawRigContract::rigPtr(bdCopy) == rigPtr &&
            BowDrawRigContract::rigPtr(bdAssign) == rigPtr,
            "mid-own-reload copies must share Rig pointer");
    require(BowDrawRigContract::heldPtr(bdCopy) != BowDrawRigContract::heldPtr(bdOrig) &&
            BowDrawRigContract::heldPtr(bdAssign) != BowDrawRigContract::heldPtr(bdOrig) &&
            BowDrawRigContract::ownPtr(bdCopy) != BowDrawRigContract::ownPtr(bdOrig) &&
            BowDrawRigContract::ownPtr(bdAssign) != BowDrawRigContract::ownPtr(bdOrig),
            "mid-own-reload copies must allocate independent heldRel/ownRel buffers");

    BowDraw::Probe pOrigBefore{}, pCopyBefore{};
    bdOrig.probe(pOrigBefore);
    bdCopy.probe(pCopyBefore);
    require(probesExact(pOrigBefore, pCopyBefore), "copied mid-own-reload Probe must match original");

    // Mutate copy and clear it; original must remain unaffected
    bdCopy.setSkeleton(nullptr);
    BowDraw::Probe pOrigAfter{};
    bdOrig.probe(pOrigAfter);
    require(probesExact(pOrigBefore, pOrigAfter) && bdOrig.isValid() && bdOrig.isActive(),
            "clearing copied BowDraw must not affect original BowDraw");

    // 0-alloc move ctor & move assignment
    BowDraw bdMoveSrc(bdOrig);
    const auto* srcHeldPtr = BowDrawRigContract::heldPtr(bdMoveSrc);
    const auto* srcOwnPtr  = BowDrawRigContract::ownPtr(bdMoveSrc);
    BowDraw bdMoveDst;
    uint64_t moveAllocs = 0, moveBytes = 0;
    {
      ScopedAllocCounter counter(moveAllocs, moveBytes);
      BowDraw tmp(std::move(bdMoveSrc));
      bdMoveDst = std::move(tmp);
    }
    if(kCanCountAllocs)
      require(moveAllocs == 0 && moveBytes == 0,
              "BowDraw move ctor & move assignment must perform 0 heap allocations");
    require(BowDrawRigContract::rigPtr(bdMoveDst) == rigPtr &&
            bdMoveDst.isValid() && bdMoveDst.isActive() &&
            BowDrawRigContract::heldPtr(bdMoveDst) == srcHeldPtr &&
            BowDrawRigContract::ownPtr(bdMoveDst) == srcOwnPtr,
            "moved BowDraw must transfer Rig* and heldRel/ownRel buffers");

    // Moved-from safety checks
    checkMovedOrUnboundGettersSafe(bdMoveSrc, "moved-from BowDraw getters must be safe");
    require(BowDrawRigContract::heldCap(bdMoveSrc) == 0 && BowDrawRigContract::ownCap(bdMoveSrc) == 0,
            "moved-from BowDraw must leave zero buffer capacity");
    auto trCheck = makeWorldPose(skel45, obj);
    const auto trRef = trCheck;
    require(!bdMoveSrc.update(makeDrawInput(16, 0.5f)),
            "moved-from BowDraw::update() must return false");
    bdMoveSrc.hold(trCheck.data(), trCheck.size(), obj);
    bdMoveSrc.apply(trCheck.data(), trCheck.size());
    require(vecMatricesExact(trCheck, trRef),
            "moved-from BowDraw::hold()/apply() must leave transforms untouched");

    // Pose active mid-own-reload copy isolation & move
    AnimationSolver solver;
    solver.setSkeleton(&skel45);
    const Animation::Sequence reloadSeq = makeReloadSequence(skel45, true);
    Tempest::Matrix4x4 ownHand0, ownHead0;
    computeOwnBases(skel45, ownHand0, ownHead0);
    Pose pA;
    pA.setSkeleton(&skel45);
    pA.setObjectMatrix(obj, true);
    pA.update(1000, true);
    require(pA.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1000),
            "own-reload sequence must start on Pose for mid-reload copy isolation check");
    pA.update(1000, true);
    pA.updateBowDraw(makeDrawInput(200, 0.85f));
    pA.update(1016, true);
    pA.updateBowDraw(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
    pA.update(1032, true);
    require(BowDrawRigContract::heldCap(pA.bowDrawIk()) >= skel45.nodes.size() &&
            BowDrawRigContract::ownCap(pA.bowDrawIk()) >= skel45.nodes.size(),
            "Pose mid-own-reload fixture must allocate both heldRel and ownRel");

    Pose pB(pA);
    require(BowDrawRigContract::rigPtr(pB.bowDrawIk()) == BowDrawRigContract::rigPtr(pA.bowDrawIk()),
            "active Pose copy must share BowDraw::Rig*");
    require(BowDrawRigContract::heldPtr(pB.bowDrawIk()) != BowDrawRigContract::heldPtr(pA.bowDrawIk()) &&
            BowDrawRigContract::ownPtr(pB.bowDrawIk()) != BowDrawRigContract::ownPtr(pA.bowDrawIk()),
            "active Pose copy must isolate BowDraw heldRel/ownRel buffers");
    const auto pATransform = pA.bone(skel45.findNode("BIP01 R HAND"));
    pB.setSkeleton(nullptr);
    require(matricesExact(pA.bone(skel45.findNode("BIP01 R HAND")), pATransform) &&
            pA.bowDrawIk().isValid() && pA.bowDrawIk().isActive(),
            "clearing copied Pose must not affect original Pose::bowDrawIk()");
  }

  // 3. Lazy heldRel/ownRel progression (0 on bind/idle -> heldRel only on capture/ordinary -> both reused)
  {
    Tempest::Matrix4x4 ownHand0, ownHead0;
    computeOwnBases(skel45, ownHand0, ownHead0);

    BowDraw bd;
    bd.setSkeleton(&skel45);
    require(BowDrawRigContract::heldCap(bd) == 0 && BowDrawRigContract::ownCap(bd) == 0,
            "lazy progression step 1: bind must keep 0 capacity");

    auto tr = makeWorldPose(skel45, obj);
    BowDraw::Input idle{};
    idle.dt = 16;
    bd.update(idle);
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    require(BowDrawRigContract::heldCap(bd) == 0 && BowDrawRigContract::ownCap(bd) == 0,
            "lazy progression step 2: idle must keep 0 capacity");

    // Capture
    bd.update(makeDrawInput(200, 0.85f));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    const auto*  heldPtr = BowDrawRigContract::heldPtr(bd);
    const size_t heldCap = BowDrawRigContract::heldCap(bd);
    require(BowDrawRigContract::heldSize(bd) == 45 && heldCap >= 45 && BowDrawRigContract::ownCap(bd) == 0,
            "lazy progression step 3: capture allocates heldRel only");

    // Ordinary reload
    tr = makeWorldPose(skel45, obj, 10.f, 4.f);
    bd.update(makeReloadInput(0.25f, false, false, ownHand0, ownHead0, false));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    require(BowDrawRigContract::heldPtr(bd) == heldPtr && BowDrawRigContract::heldCap(bd) == heldCap &&
            BowDrawRigContract::ownCap(bd) == 0,
            "lazy progression step 4: ordinary reload reuses heldRel and keeps ownRel at 0 capacity");

    // First own-clip reload
    tr = makeWorldPose(skel45, obj, 12.f, 5.f);
    bd.update(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    const auto*  ownPtr = BowDrawRigContract::ownPtr(bd);
    const size_t ownCap = BowDrawRigContract::ownCap(bd);
    require(BowDrawRigContract::heldPtr(bd) == heldPtr && BowDrawRigContract::heldCap(bd) == heldCap &&
            BowDrawRigContract::ownSize(bd) == 45 && ownCap >= 45,
            "lazy progression step 5: first own reload allocates ownRel once");

    // Repeated shots + own-clip reloads: 0 heap allocations
    std::vector<std::vector<Tempest::Matrix4x4>> drawPoses;
    drawPoses.reserve(4);
    for(int cycle = 0; cycle < 4; ++cycle)
      drawPoses.push_back(makeWorldPose(skel45, obj, float(cycle), 0.f));
    const auto reloadPose = makeWorldPose(skel45, obj, 10.f, 4.f);
    const auto drawInRep  = makeDrawInput(200, 0.8f);
    const std::array<BowDraw::Input, 3> ownInRep = {{
      makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true),
      makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true),
      makeReloadInput(0.88f, true, true, ownHand0, ownHead0, true),
      }};

    uint64_t repAllocs = 0, repBytes = 0;
    {
      ScopedAllocCounter counter(repAllocs, repBytes);
      for(size_t cycle = 0; cycle < drawPoses.size(); ++cycle) {
        std::copy(drawPoses[cycle].begin(), drawPoses[cycle].end(), tr.begin());
        bd.update(drawInRep);
        bd.hold(tr.data(), tr.size(), obj);
        bd.apply(tr.data(), tr.size());
        for(const auto& rIn : ownInRep) {
          std::copy(reloadPose.begin(), reloadPose.end(), tr.begin());
          bd.update(rIn);
          bd.hold(tr.data(), tr.size(), obj);
          bd.apply(tr.data(), tr.size());
          }
        }
    }
    if(kCanCountAllocs)
      require(repAllocs == 0 && repBytes == 0,
              "lazy progression step 6: repeated draw/shot/own-reload cycles must perform 0 heap allocations");
    require(BowDrawRigContract::heldPtr(bd) == heldPtr && BowDrawRigContract::heldCap(bd) == heldCap &&
            BowDrawRigContract::ownPtr(bd) == ownPtr && BowDrawRigContract::ownCap(bd) == ownCap,
            "lazy progression step 6: buffer pointers and capacities must remain stable");
  }

  // 4. Temporary Skeleton destruction survival
  {
    BowDraw survivor;
    std::vector<Tempest::Matrix4x4> tmpWorld;
    Tempest::Matrix4x4 tmpHand0, tmpHead0;
    {
      const Skeleton tmpSkel = makeBowHumanoidSkeleton(45, "BOWDRAW_TEMP_SKEL.MDS");
      survivor.setSkeleton(&tmpSkel);
      require(survivor.isValid(), "survivor must bind to temporary Skeleton");
      tmpWorld = makeWorldPose(tmpSkel, obj);
      computeOwnBases(tmpSkel, tmpHand0, tmpHead0);
    }
    require(survivor.isValid() && BowDrawRigContract::rigPtr(survivor) != nullptr,
            "BowDraw::Rig must survive temporary Skeleton destruction");

    std::vector<Tempest::Matrix4x4> tr = tmpWorld;
    survivor.update(makeDrawInput(200, 0.85f));
    survivor.hold(tr.data(), tr.size(), obj);
    survivor.apply(tr.data(), tr.size());
    for(const auto& m : tr)
      require(matrixFinite(m), "survivor draw apply must produce finite matrices after Skeleton destruction");

    tr = tmpWorld;
    survivor.update(makeReloadInput(0.15f, true, true, tmpHand0, tmpHead0, true));
    survivor.hold(tr.data(), tr.size(), obj);
    survivor.apply(tr.data(), tr.size());
    for(const auto& m : tr)
      require(matrixFinite(m), "survivor own-reload apply must produce finite matrices after Skeleton destruction");

    BowDraw::Probe pSurv{};
    survivor.probe(pSurv);
    require(pSurv.valid && pSurv.own, "survivor probe must succeed after Skeleton destruction");
  }

  // 5. Skeleton copy ctor / move ctor / copy assignment cache lifecycle
  {
    Skeleton skelCopy = skel45;
    require(skelCopy.bowDrawRigCache().cachedBytes() == 0,
            "copied Skeleton must start with uninitialized BowDraw::Rig cache");
    BowDraw bdFromCopy;
    bdFromCopy.setSkeleton(&skelCopy);
    require(bdFromCopy.isValid(), "copied Skeleton must build valid BowDraw::Rig");
    BowDraw bdOrigRef;
    bdOrigRef.setSkeleton(&skel45);
    require(BowDrawRigContract::rigPtr(bdFromCopy) != BowDrawRigContract::rigPtr(bdOrigRef),
            "copied Skeleton must build its own independent cached Rig");
    const void* copyRigPtr = BowDrawRigContract::rigPtr(bdFromCopy);

    Skeleton skelMoved = std::move(skelCopy);
    require(skelCopy.bowDrawRigCache().cachedBytes() == 0,
            "moved-from Skeleton must reset BowDraw cache");
    BowDraw bdFromMoved;
    bdFromMoved.setSkeleton(&skelMoved);
    require(BowDrawRigContract::rigPtr(bdFromMoved) == copyRigPtr,
            "moved Skeleton must retain cached BowDraw::Rig");

    Skeleton skelAssigned = skelBad;
    BowDraw bdAssigned;
    bdAssigned.setSkeleton(&skelAssigned);
    require(!bdAssigned.isValid(), "initially assigned incompatible Skeleton must leave BowDraw invalid");

    skelAssigned = skel65;
    require(skelAssigned.bowDrawRigCache().cachedBytes() == 0,
            "copy assignment must clear destination BowDraw cache");
    bdAssigned.setSkeleton(&skelAssigned);
    require(bdAssigned.isValid() && BowDrawRigContract::rigNodeCount(bdAssigned) == 65,
            "re-binding after Skeleton copy assignment must build Rig for 65-bone skeleton");

    const BowDraw kept65 = bdAssigned;
    const void* ptr65    = BowDrawRigContract::rigPtr(kept65);
    skelAssigned         = skel45;
    require(skelAssigned.bowDrawRigCache().cachedBytes() == 0,
            "copy assignment over valid cached Rig must invalidate destination cache");
    bdAssigned.setSkeleton(&skelAssigned);
    require(bdAssigned.isValid() && BowDrawRigContract::rigPtr(bdAssigned) != ptr65 &&
            BowDrawRigContract::rigNodeCount(bdAssigned) == 45 &&
            kept65.isValid() && BowDrawRigContract::rigNodeCount(kept65) == 65,
            "re-binding after overwriting valid Skeleton must build new Rig while keeping old Rig alive");
  }

  // 6. Concurrent first bind across 8 threads on ordered & unordered Skeletons
  {
    auto runConcurrent = [](const Skeleton& freshSkel, const char* label) {
      constexpr size_t NumThreads = 8;
      std::atomic<bool> go{false};
      std::vector<BowDraw> results(NumThreads);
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

      const void* expected = BowDrawRigContract::rigPtr(results[0]);
      require(expected != nullptr, label);
      for(size_t t = 0; t < NumThreads; ++t) {
        require(results[t].isValid(), "concurrent thread must observe valid BowDraw");
        require(BowDrawRigContract::rigPtr(results[t]) == expected,
                "all 8 threads must converge to exact same shared BowDraw::Rig pointer");
        }
      };

    const Skeleton fresh45        = makeBowHumanoidSkeleton(45, "BOWDRAW_CONC_45.MDS");
    const Skeleton freshUnordered = makeUnorderedBowSkeleton("BOWDRAW_CONC_UNORDERED.MDS");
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
      return makeBowHumanoidSkeleton(boneCount, skName);
      };

    const Skeleton warmSkel = makeSkel("BOWDRAW_BENCH_WARM.MDS");
    BowDraw primer;
    primer.setSkeleton(&warmSkel);
    require(primer.isValid(), "benchmark primer bind must succeed");

    BaselineBowDraw baseBound;
    baseBound.setSkeleton(&warmSkel);
    BowDraw afterBound;
    afterBound.setSkeleton(&warmSkel);

    std::vector<double> coldBefore(Rounds), coldAfter(Rounds);
    std::vector<double> warmBefore(Rounds), warmAfter(Rounds);
    std::vector<double> copyBefore(Rounds), copyAfter(Rounds);

    auto measureColdBefore = [&]() -> double {
      const Skeleton sk = makeSkel("BOWDRAW_BENCH_COLD_B.MDS");
      BaselineBowDraw b;
      const auto t0 = Clock::now();
      b.setSkeleton(&sk);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(b.isValid(), "cold BaselineBowDraw bind must succeed");
      doNotOptimize(b);
      return std::chrono::duration<double, std::nano>(t1 - t0).count();
      };

    auto measureColdAfter = [&]() -> double {
      const Skeleton sk = makeSkel("BOWDRAW_BENCH_COLD_A.MDS");
      BowDraw bd;
      const auto t0 = Clock::now();
      bd.setSkeleton(&sk);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(bd.isValid(), "cold BowDraw bind must succeed");
      doNotOptimize(bd);
      return std::chrono::duration<double, std::nano>(t1 - t0).count();
      };

    auto measureWarmBefore = [&]() -> double {
      BaselineBowDraw b;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        b.setSkeleton(&warmSkel);
        doNotOptimize(b);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(b.isValid(), "warm BaselineBowDraw bind must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureWarmAfter = [&]() -> double {
      BowDraw bd;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        bd.setSkeleton(&warmSkel);
        doNotOptimize(bd);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(bd.isValid(), "warm BowDraw bind must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureCopyBefore = [&]() -> double {
      BaselineBowDraw dst;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        dst = baseBound;
        doNotOptimize(dst);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(dst.isValid(), "BaselineBowDraw copy must succeed");
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureCopyAfter = [&]() -> double {
      BowDraw dst;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i) {
        dst = afterBound;
        doNotOptimize(dst);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(dst.isValid(), "BowDraw copy must succeed");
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

    std::printf("[bench %s] Paired BowDraw latency (%zu interleaved rounds, batch=%zu):\n",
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
  testFootprintAndAllocationSharing();
  testSubtreeAndFunctionalParity();
  testLifecycleEdgeCasesAndConcurrency();
  testPairedBindAndCopyLatencyBenchmark();
  std::printf("BowDraw rig contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
