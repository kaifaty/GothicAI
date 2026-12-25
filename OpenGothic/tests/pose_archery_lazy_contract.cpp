#include "asset/modeltypes.h"
#include "game/serialize.h"
#include "graphics/mesh/aim.h"
#include "graphics/mesh/aimwalk.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/bowdraw.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/quiverhand.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"
#include "physics/dynamicworld.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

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
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must preserve nothrow move semantics");

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN 1
#endif
#if !defined(GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN)
#  define GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN == 0);

#if !GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN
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

#if !GOTHIC_POSE_ARCHERY_LAZY_HAS_ASAN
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

struct EnableArcheryGuard final {
  bool aPrev;
  bool wPrev;
  bool bPrev;
  bool rPrev;

  EnableArcheryGuard()
    : aPrev(Aim::isEnabled()),
      wPrev(AimWalk::isEnabled()),
      bPrev(BowDraw::isEnabled()),
      rPrev(BowDraw::isReleaseEnabled()) {
    Aim::setEnabled(true);
    AimWalk::setEnabled(true);
    BowDraw::setEnabled(true);
    BowDraw::setReleaseEnabled(true);
    }

  ~EnableArcheryGuard() {
    Aim::setEnabled(aPrev);
    AimWalk::setEnabled(wPrev);
    BowDraw::setEnabled(bPrev);
    BowDraw::setReleaseEnabled(rPrev);
    }

  EnableArcheryGuard(const EnableArcheryGuard&)            = delete;
  EnableArcheryGuard& operator=(const EnableArcheryGuard&) = delete;
  };

struct EagerArcheryBaseline final {
  Aim        aim;
  AimWalk    walk;
  BowDraw    bowDraw;
  QuiverHand qhand;
  };

struct Stage1EagerPose final {
  Pose                            pose;
  EagerArcheryBaseline            eager;
  std::vector<Tempest::Matrix4x4> scratchTr;
  Tempest::Matrix4x4              obj = Tempest::Matrix4x4::mkIdentity();

  Stage1EagerPose() = default;
  Stage1EagerPose(const Stage1EagerPose& other)
    : pose(other.pose), eager(other.eager), obj(other.obj) {
    }
  Stage1EagerPose& operator=(const Stage1EagerPose& other) {
    if(this == &other)
      return *this;
    pose  = other.pose;
    eager = other.eager;
    obj   = other.obj;
    return *this;
    }
  Stage1EagerPose(Stage1EagerPose&&) noexcept = default;
  Stage1EagerPose& operator=(Stage1EagerPose&&) noexcept = default;

  void runEagerMkSkeletonArchery() {
    const size_t n = pose.boneCount();
    const Tempest::Matrix4x4* src = pose.transform();
    if(n == 0 || src == nullptr)
      return;
    if(scratchTr.size() < n)
      scratchTr.resize(n);
    std::copy_n(src, n, scratchTr.data());
    if(eager.walk.needsApply()) {
      std::vector<asset::AnimationSample> scratchBase(n);
      eager.walk.apply(scratchTr.data(), n, scratchBase.data(), obj);
      }
    if(eager.walk.needsApply())
      eager.walk.captureFeet(scratchTr.data(), n);
    if(eager.bowDraw.needsHold())
      eager.bowDraw.hold(scratchTr.data(), n, obj);
    const Tempest::Vec3 origin{obj.at(3, 0), obj.at(3, 1), obj.at(3, 2)};
    const Tempest::Vec3 facing{obj.at(2, 0), 0.f, obj.at(2, 2)};
    if(eager.aim.needsApply())
      eager.aim.apply(scratchTr.data(), n, origin, facing);
    if(eager.bowDraw.needsApply())
      eager.bowDraw.apply(scratchTr.data(), n);
    if(eager.qhand.weight() > 0.f)
      eager.qhand.apply(scratchTr.data(), n);
    if(eager.aim.needsFinish())
      eager.aim.finish(scratchTr.data(), n, origin, facing, eager.bowDraw.seenOnly());
    }

  void setSkeleton(const Skeleton* sk) {
    pose.setSkeleton(sk);
    eager.aim.setSkeleton(sk);
    eager.walk.setSkeleton(sk);
    eager.bowDraw.setSkeleton(sk);
    eager.qhand.setSkeleton(sk);
    scratchTr.resize(pose.boneCount());
    if(sk != nullptr)
      runEagerMkSkeletonArchery();
    }

  void setObjectMatrix(const Tempest::Matrix4x4& m, bool sync) {
    obj = m;
    pose.setObjectMatrix(m, sync);
    if(sync)
      runEagerMkSkeletonArchery();
    }

  void idleTick(uint64_t t, const Aim::Input& aIn, const AimWalk::Input& wIn,
                const BowDraw::Input& bIn, const QuiverHand::Input& qIn) {
    pose.update(t, true);
    runEagerMkSkeletonArchery();
    if(eager.aim.update(aIn)) {
      pose.setObjectMatrix(obj, true);
      runEagerMkSkeletonArchery();
      }
    if(eager.walk.update(wIn)) {
      pose.setObjectMatrix(obj, true);
      runEagerMkSkeletonArchery();
      }
    if(eager.bowDraw.update(bIn)) {
      pose.setObjectMatrix(obj, true);
      runEagerMkSkeletonArchery();
      }
    if(eager.qhand.update(qIn)) {
      pose.setObjectMatrix(obj, true);
      runEagerMkSkeletonArchery();
      }
    }
  };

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

bool vec3Exact(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return std::memcmp(&a, &b, sizeof(Tempest::Vec3)) == 0;
  }

bool vec3Near(const Tempest::Vec3& a, const Tempest::Vec3& b, float eps = 1e-4f) {
  return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z) &&
         std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.z) &&
         std::abs(a.x - b.x) <= eps && std::abs(a.y - b.y) <= eps && std::abs(a.z - b.z) <= eps;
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
  return true;
  }

bool aimProbeExact(const Aim::Probe& a, const Aim::Probe& b) {
  return std::memcmp(&a, &b, sizeof(Aim::Probe)) == 0;
  }

bool aimWalkProbeExact(const AimWalk::Probe& a, const AimWalk::Probe& b) {
  return std::memcmp(&a, &b, sizeof(AimWalk::Probe)) == 0;
  }

bool bowDrawProbeExact(const BowDraw::Probe& a, const BowDraw::Probe& b) {
  return std::memcmp(&a, &b, sizeof(BowDraw::Probe)) == 0;
  }

bool floatExact(float x, float y) {
  return std::memcmp(&x, &y, sizeof(float)) == 0;
  }

bool leanResultExact(const Aim::LeanResult& a, const Aim::LeanResult& b) {
  return floatExact(a.angle, b.angle) &&
         a.visible == b.visible &&
         a.room == b.room &&
         a.shotClear == b.shotClear &&
         a.headClear == b.headClear &&
         a.edge == b.edge &&
         a.limited == b.limited &&
         a.roomLimited == b.roomLimited &&
         floatExact(a.hitDistance, b.hitDistance) &&
         floatExact(a.headHitDistance, b.headHitDistance) &&
         floatExact(a.shotHitDistance, b.shotHitDistance) &&
         floatExact(a.edgeDistance, b.edgeDistance) &&
         floatExact(a.edgeDrop, b.edgeDrop) &&
         floatExact(a.edgeHeight, b.edgeHeight) &&
         a.line == b.line;
  }

bool leanResultNear(const Aim::LeanResult& a, const Aim::LeanResult& b, float eps = 1e-4f) {
  return a.visible == b.visible && a.room == b.room && a.shotClear == b.shotClear &&
         a.headClear == b.headClear && a.edge == b.edge && a.limited == b.limited &&
         a.roomLimited == b.roomLimited && a.line == b.line &&
         std::abs(a.angle - b.angle) <= eps &&
         std::abs(a.hitDistance - b.hitDistance) <= eps &&
         std::abs(a.headHitDistance - b.headHitDistance) <= eps &&
         std::abs(a.shotHitDistance - b.shotHitDistance) <= eps &&
         a.edgeDistance == b.edgeDistance && a.edgeDrop == b.edgeDrop && a.edgeHeight == b.edgeHeight;
  }

Skeleton makeHumanoidSkeleton(size_t totalBones, std::string_view name, bool withTwist = false) {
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
  auto arrowSlot = makeOffset(0.f, 2.f, 0.f);
  arrowSlot.rotateOY(180.f);
  (void)add("ZS_RIGHTHAND", rHand, arrowSlot);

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

// Quadruped / monster skeleton missing ZS_RIGHTHAND and humanoid bow-draw arm hierarchy.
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

asset::WorldMesh makeFlatFloorMesh() {
  asset::WorldMesh mesh{};
  mesh.vertices = {{-4000.f, 0.f, -4000.f}, {-4000.f, 0.f, 4000.f}, {4000.f, 0.f, 4000.f}, {4000.f, 0.f, -4000.f}};
  mesh.materials.resize(1);
  mesh.materials[0].group        = asset::MaterialGroup::STONE;
  mesh.polygons.vertex_indices   = {0, 2, 1, 0, 3, 2};
  mesh.polygons.material_indices = {0, 0};
  return mesh;
  }

Animation::Sequence makeWalkSequence(const Skeleton& skel) {
  Animation::Sequence seq{};
  seq.name      = "S_BOWWALKL";
  seq.animCls   = Animation::Loop;
  seq.data      = std::make_shared<Animation::AnimData>();
  auto& d       = *seq.data;
  d.numFrames   = 9;
  d.fpsRate     = 8.f;
  d.moveTr      = {0.f, 0.f, 100.f};
  d.hasMoveTr   = true;

  const size_t n = skel.nodes.size();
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

Animation::Sequence makeReloadSequence(const Skeleton& skel, bool ownReload) {
  Animation::Sequence seq{};
  seq.name      = BowDraw::ReloadAnim;
  seq.animCls   = Animation::Transition;
  seq.ownReload = ownReload;
  seq.data      = std::make_shared<Animation::AnimData>();
  auto& d       = *seq.data;
  d.numFrames   = 21;
  d.fpsRate     = 10.f;

  const size_t n     = skel.nodes.size();
  const size_t chest = skel.findNode("BIP01 SPINE2");
  const size_t rHand = skel.findNode("BIP01 R HAND");
  const size_t head  = skel.findNode("BIP01 HEAD");

  d.nodeIndex.reserve(n);
  for(size_t b = 0; b < n; ++b)
    d.nodeIndex.push_back(uint32_t(b));

  d.samples.reserve(size_t(d.numFrames) * n);
  for(size_t f = 0; f < d.numFrames; ++f) {
    const float s = float(f) / float(d.numFrames - 1);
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
      d.samples.push_back(sample);
      }
    }
  d.setupMoveTr();
  return seq;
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

Aim::Input makeActiveAimIn(bool arrow = true, size_t slot = size_t(-1)) {
  Aim::Input in{};
  in.active  = true;
  in.arrow   = arrow;
  in.manual  = true;
  in.dir     = {0.35f, 0.15f, 0.92f};
  in.forward = {0.f, 0.f, 1.f};
  in.lean    = 0.20f;
  in.side    = 0.08f;
  in.slot    = slot;
  in.dt      = 100;
  return in;
  }

BowDraw::Input makeDrawIn(uint64_t dtMs = 200, float draw = 0.8f, bool ready = true, float kick = 0.f) {
  BowDraw::Input in{};
  in.active     = true;
  in.ready      = ready;
  in.draw       = draw;
  in.span       = 40.f;
  in.reload     = -1.f;
  in.arrow      = true;
  in.hasString  = true;
  in.stringRest = {0.f, 0.f, 0.f};
  in.stringPull = {-40.f, 0.f, 0.f};
  in.stringHigh = {0.f, 2.f, 0.f};
  in.bowAxis    = {0.f, 1.f, 0.f};
  in.kick       = kick;
  in.settle     = 1.f;
  in.dt         = dtMs;
  return in;
  }

BowDraw::Input makeReloadIn(float reloadP, bool own, const Tempest::Matrix4x4& ownHand0,
                            const Tempest::Matrix4x4& ownHead0) {
  BowDraw::Input in{};
  in.active      = true;
  in.ready       = false;
  in.draw        = 0.f;
  in.span        = 40.f;
  in.reload      = reloadP;
  in.reloadTime  = 1.f;
  in.arrow       = true;
  in.hasString   = true;
  in.stringRest  = {0.f, 0.f, 0.f};
  in.stringPull  = {-40.f, 0.f, 0.f};
  in.stringHigh  = {0.f, 2.f, 0.f};
  in.bowAxis     = {0.f, 1.f, 0.f};
  in.grabKnown   = !own;
  in.grabHand    = makeOffset(-22.f, -20.f, -15.f);
  in.grabElbow   = makeOffset(-18.f, -5.f, -10.f);
  in.own         = own;
  in.ownKnown    = own;
  in.ownHand0    = ownHand0;
  in.ownHead0    = ownHead0;
  in.quiverKnown = own;
  in.quiverNow   = makeOffset(-20.f, -40.f, -15.f);
  in.quiverClip  = makeOffset(-18.f, -35.f, -12.f);
  in.dt          = 16;
  return in;
  }

void primeSkeletonCaches(const Skeleton* sk) {
  if(sk == nullptr)
    return;
  Pose primer;
  primer.setSkeleton(sk);
  // FootIk rig cache is also lazy on Pose::setSkeleton and used by Aim::pelvisOffset() via FootIk::applyBodyOffsetOnly.
  (void)primer.isFootIkValid();
  (void)primer.isAimValid();
  (void)primer.isAimWalkValid();
  (void)primer.isBowDrawValid();
  (void)primer.isQuiverHandValid();
  require(!primer.hasGroundIkAllocated() && !primer.hasReactionIkAllocated() && !primer.hasArcheryIkAllocated(),
          "priming validity checks must not allocate lazy IK state");
  }

// Pre-allocates ArcheryIkState cleanly via a QuiverHand toggle (leaving all archery IK idle).
void forceAllocateIdleArcheryForOracle(Pose& pose) {
  QuiverHand::Input on{};
  on.weight = 1.f;
  on.grip   = Tempest::Matrix4x4::mkIdentity();
  require(pose.updateQuiverHand(on), "oracle archery pre-allocation must succeed on valid humanoid");
  QuiverHand::Input off{};
  off.weight = 0.f;
  off.grip   = Tempest::Matrix4x4::mkIdentity();
  require(pose.updateQuiverHand(off), "oracle archery reset must clear QuiverHand weight");
  require(pose.hasArcheryIkAllocated(), "oracle pose must hold allocated ArcheryIkState");
  }

// ============================================================================
// 1. Layout & Footprint
// ============================================================================

void testLayoutAndFootprint() {
  const size_t eagerPoseBytes = sizeof(Pose) - sizeof(void*) + sizeof(EagerArcheryBaseline);
  std::printf("Pose lazy archery footprint: sizeof(Pose)=%zu B (eager baseline ~%zu B, saved ~%zu B) | "
              "sizeof(ArcheryBaseline)=%zu B | sizeof(XsomaPose)=%zu B\n",
              sizeof(Pose), eagerPoseBytes, eagerPoseBytes - sizeof(Pose),
              sizeof(EagerArcheryBaseline), sizeof(XsomaPose));

  require(sizeof(Pose) <= 2600, "sizeof(Pose) must be <= 2600 B after lazy ArcheryIkState extraction");
  require(sizeof(Pose) + 2000 < eagerPoseBytes,
          "sizeof(Pose) must save at least 2 KB compared to inline archery baseline");
  require(sizeof(XsomaPose) > 0, "sizeof(XsomaPose) must remain valid");
  }

// ============================================================================
// 2. Non-archer / Idle 0-Alloc Invariants
// ============================================================================

void testNonArcherZeroAllocInvariants() {
  const DynamicWorld world(nullptr, makeFlatFloorMesh());
  const Skeleton skel45      = makeHumanoidSkeleton(45, "LAZY_IDLE_45.MDS", false);
  const Skeleton skel65      = makeHumanoidSkeleton(65, "LAZY_IDLE_65.MDS", true);
  const Skeleton skelMonster = makeMonsterSkeleton("LAZY_IDLE_MONSTER.MDS");
  const Animation::Sequence validWalkSeq45 = makeWalkSequence(skel45);
  const Animation::Sequence validWalkSeq65 = makeWalkSequence(skel65);

  Animation::Sequence invalidSeqEmpty{};
  Animation::Sequence invalidSeqOneFrame = validWalkSeq45;
  invalidSeqOneFrame.data = std::make_shared<Animation::AnimData>(*validWalkSeq45.data);
  invalidSeqOneFrame.data->numFrames = 1;
  Animation::Sequence invalidSeqZeroFps = validWalkSeq45;
  invalidSeqZeroFps.data = std::make_shared<Animation::AnimData>(*validWalkSeq45.data);
  invalidSeqZeroFps.data->fpsRate = 0.f;
  Animation::Sequence invalidSeqNoNodes = validWalkSeq45;
  invalidSeqNoNodes.data = std::make_shared<Animation::AnimData>(*validWalkSeq45.data);
  invalidSeqNoNodes.data->nodeIndex.clear();

  primeSkeletonCaches(&skel45);
  primeSkeletonCaches(&skel65);
  primeSkeletonCaches(&skelMonster);

  struct RigCase final {
    const char*                label;
    const Skeleton*            skel;
    const Animation::Sequence* walkSeq;
    bool                       expectAim;
    bool                       expectWalk;
    bool                       expectBow;
    bool                       expectQuiver;
    };

  const std::array<RigCase, 4> cases{{
    {"humanoid_45", &skel45,      &validWalkSeq45, true,  true,  true,  true},
    {"humanoid_65", &skel65,      &validWalkSeq65, true,  true,  true,  true},
    {"monster",     &skelMonster, nullptr,         false, false, false, false},
    {"nullptr",     nullptr,      nullptr,         false, false, false, false},
    }};

  const auto  obj    = makeOffset(120.f, 15.f, -80.f, 0.4f);
  const auto  origin = Tempest::Vec3{120.f, 15.f, -80.f};
  const auto  facing = Tempest::Vec3{0.f, 0.f, 1.f};
  const auto  dir    = Tempest::Vec3{0.4f, 0.1f, 0.9f};
  const float qNan   = std::numeric_limits<float>::quiet_NaN();

  for(const auto& rc : cases) {
    // Pose() construction must never allocate ArcheryIkState (only lay.reserve(4)).
    uint64_t ctorAllocs = 0, ctorBytes = 0;
    Pose p;
    {
      ScopedAllocCounter c(ctorAllocs, ctorBytes);
      Pose pTmp;
      require(!pTmp.hasArcheryIkAllocated(), rc.label);
      doNotOptimize(pTmp);
    }
    if(kCanCountAllocs)
      require(ctorAllocs <= 1, "Pose() must perform at most 1 alloc (lay.reserve(4)) and 0 ArcheryIkState allocs");

    p.setSkeleton(rc.skel);
    require(!p.hasArcheryIkAllocated(), "setSkeleton must keep ArcheryIkState unallocated");

    // Pre-sized Pose same-skeleton setSkeleton -> 0 total heap allocs
    Pose pReuse;
    pReuse.setSkeleton(rc.skel);
    {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        pReuse.setSkeleton(rc.skel);
      }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0,
                "same-skeleton Pose::setSkeleton must perform 0 heap allocs");
      require(!pReuse.hasArcheryIkAllocated(), rc.label);
    }

    // Standalone oracles for default probes & pre-aim helpers
    Aim aRef;     aRef.setSkeleton(rc.skel);
    AimWalk wRef; wRef.setSkeleton(rc.skel);
    BowDraw bRef; bRef.setSkeleton(rc.skel);

    // Every idle read/update/probe/getter/inactive-call on bound Pose -> 0 total heap allocs!
    {
      Pose pMovedAssign;
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);

        p.setObjectMatrix(obj, true);
        p.update(1000, true);
        if(p.boneCount() > 0 && p.boneCount() <= MaxSkeletalNodes && p.transform() != nullptr) {
          std::array<Tempest::Matrix4x4, MaxSkeletalNodes> trRef{};
          std::copy_n(p.transform(), p.boneCount(), trRef.data());
          aRef.apply(trRef.data(), p.boneCount(), origin, {obj.at(2, 0), 0.f, obj.at(2, 2)});
          }
        p.setAimTrackMetrics(false);
        p.setBowDrawTrackMetrics(false);
        p.setAimTrackMetrics(true);
        p.setBowDrawTrackMetrics(true);

        require(p.isAimValid() == rc.expectAim, "isAimValid mismatch");
        require(p.isAimWalkValid() == rc.expectWalk, "isAimWalkValid mismatch");
        require(p.isBowDrawValid() == rc.expectBow, "isBowDrawValid mismatch");
        require(p.isQuiverHandValid() == rc.expectQuiver, "isQuiverHandValid mismatch");

        Aim::Probe ap{}, apRef{};
        AimWalk::Probe wp{}, wpRef{};
        BowDraw::Probe bp{}, bpRef{};
        p.probeAim(ap);
        p.probeAimWalk(wp);
        p.probeBowDraw(bp);
        aRef.probe(apRef);
        wRef.probe(wpRef);
        bRef.probe(bpRef);
        require(aimProbeExact(ap, apRef), "idle Pose::probeAim must match standalone Aim::probe");
        require(aimWalkProbeExact(wp, wpRef), "idle Pose::probeAimWalk must match standalone AimWalk::probe");
        require(bowDrawProbeExact(bp, bpRef), "idle Pose::probeBowDraw must match standalone BowDraw::probe");

        const auto hPose = p.aimHeadAt(origin, facing, dir, 0.25f);
        const auto hRef  = aRef.headAt(origin, facing, dir, 0.25f);
        const auto arPose = p.aimArrowAt(origin, facing, dir, 0.25f);
        const auto arRef  = aRef.arrowAt(origin, facing, dir, 0.25f);
        const auto lrPose = p.aimLeanNeeded(&world, origin, 0.f, dir, dir, 0.f, Aim::LeanEdge{});
        const auto lrRef  = aRef.leanNeeded(&world, origin, 0.f, dir, dir, 0.f, Aim::LeanEdge{});
        require(vec3Exact(hPose, hRef), "idle Pose::aimHeadAt must match Aim::headAt");
        require(vec3Exact(arPose, arRef), "idle Pose::aimArrowAt must match Aim::arrowAt");
        require(leanResultExact(lrPose, lrRef), "idle Pose::aimLeanNeeded must match Aim::leanNeeded");

        require(vec3Exact(p.animMoveSpeed(1000, 33), Tempest::Vec3{}),
                "idle animMoveSpeed must be zero");
        p.prepareFootIkCapture();

        // Const getters
        const auto& cAim   = p.aimIk();
        const auto& cWalk  = p.aimWalk();
        const auto& cBow   = p.bowDrawIk();
        const auto& cQuiv  = p.quiverHandIk();
        require(!cAim.isValid() && !cAim.isActive() && !cAim.needsApply() && !cAim.needsFinish() &&
                !cAim.isSteady() && cAim.trackError() == -1.f && cAim.appliedLean() == 0.f &&
                vec3Exact(cAim.pelvisOffset(), Tempest::Vec3{}),
                "empty aimIk() getters must return safe idle defaults");
        require(!cWalk.isValid() && !cWalk.isActive() && !cWalk.isStopping() && !cWalk.needsApply() &&
                cWalk.blendWeight() == 0.f && cWalk.lowered() == 0.f &&
                vec3Exact(cWalk.move(33), Tempest::Vec3{}),
                "empty aimWalk() getters must return safe idle defaults");
        require(!cBow.isValid() && !cBow.isActive() && !cBow.needsHold() && !cBow.needsApply() &&
                cBow.string() == -1.f && cBow.aligned() == 0.f && !cBow.loosed() &&
                vec3Exact(cBow.seenOnly(), Tempest::Vec3{}) && cBow.drawOut() == -1.f && !cBow.arrowInHand(),
                "empty bowDrawIk() getters must return safe idle defaults");
        require(!cQuiv.isValid() && cQuiv.weight() == 0.f && cQuiv.miss() == -1.f,
                "empty quiverHandIk() getters must return safe idle defaults");

        // Inactive / zero / NaN / blocked / invalid-seq calls
        Aim::Input aimIdle{};
        aimIdle.active = false;
        aimIdle.dt     = 16;
        require(!p.updateAim(aimIdle), "inactive updateAim must return false");

        Aim::Input aimZeroFwd = makeActiveAimIn();
        aimZeroFwd.forward    = {};
        require(!p.updateAim(aimZeroFwd), "zero-forward updateAim must return false");

        Aim::Input aimZeroDir = makeActiveAimIn();
        aimZeroDir.dir        = {};
        require(!p.updateAim(aimZeroDir), "zero-dir updateAim must return false");

        Aim::Input aimNan = makeActiveAimIn();
        aimNan.dir.x      = qNan;
        require(!p.updateAim(aimNan), "NaN-dir updateAim must return false");
        aimNan            = makeActiveAimIn();
        aimNan.forward.z  = qNan;
        require(!p.updateAim(aimNan), "NaN-forward updateAim must return false");

        AimWalk::Input walkIdle{};
        walkIdle.active = false;
        walkIdle.walk   = 1.f;
        walkIdle.legs   = rc.walkSeq;
        walkIdle.dt     = 33;
        require(!p.updateAimWalk(walkIdle), "inactive updateAimWalk must return false");

        AimWalk::Input walkZero = walkIdle;
        walkZero.active         = true;
        walkZero.walk           = 0.f;
        require(!p.updateAimWalk(walkZero), "zero-walk updateAimWalk must return false");
        walkZero.walk = -0.f;
        require(!p.updateAimWalk(walkZero), "neg-zero-walk updateAimWalk must return false");
        walkZero.walk = qNan;
        require(!p.updateAimWalk(walkZero), "NaN-walk updateAimWalk must return false");

        AimWalk::Input walkBlocked = walkIdle;
        walkBlocked.active         = true;
        walkBlocked.walk           = 1.f;
        walkBlocked.blocked        = true;
        require(!p.updateAimWalk(walkBlocked), "blocked updateAimWalk must return false");

        AimWalk::Input walkNullSeq = walkIdle;
        walkNullSeq.active         = true;
        walkNullSeq.legs           = nullptr;
        require(!p.updateAimWalk(walkNullSeq), "null-seq updateAimWalk must return false");

        for(const auto* badSeq : {&invalidSeqEmpty, &invalidSeqOneFrame, &invalidSeqZeroFps, &invalidSeqNoNodes}) {
          AimWalk::Input walkBad = walkIdle;
          walkBad.active         = true;
          walkBad.legs           = badSeq;
          require(!p.updateAimWalk(walkBad), "invalid-seq updateAimWalk must return false");
          }

        BowDraw::Input bowIdle{};
        bowIdle.active = false;
        bowIdle.ready  = false;
        bowIdle.dt     = 16;
        require(!p.updateBowDraw(bowIdle), "inactive updateBowDraw must return false");

        QuiverHand::Input qZero{};
        qZero.weight = 0.f;
        require(!p.updateQuiverHand(qZero), "zero-weight updateQuiverHand must return false");
        qZero.weight = -0.25f;
        require(!p.updateQuiverHand(qZero), "negative-weight updateQuiverHand must return false");
        qZero.weight = qNan;
        require(!p.updateQuiverHand(qZero), "NaN-weight updateQuiverHand must return false");

        // Disabled flags must reject active inputs with 0 allocs
        {
          Aim::setEnabled(false);
          require(!p.updateAim(makeActiveAimIn()), "disabled Aim must reject active input");
          Aim::setEnabled(true);

          AimWalk::setEnabled(false);
          AimWalk::Input wActive = walkIdle;
          wActive.active         = true;
          require(!p.updateAimWalk(wActive), "disabled AimWalk must reject active input");
          AimWalk::setEnabled(true);

          BowDraw::setEnabled(false);
          require(!p.updateBowDraw(makeDrawIn()), "disabled BowDraw must reject active input");
          BowDraw::setEnabled(true);
        }

        // Pre-sized copy assignment & move ctor/assign -> 0 total allocs
        pReuse = p;
        Pose pMoved(std::move(pReuse));
        pMovedAssign = std::move(pMoved);
        pReuse       = std::move(pMovedAssign);
      }
      if(kCanCountAllocs) {
        require(allocs == 0 && bytes == 0,
                "idle Pose read/probe/helper/inactive-update/copy-assign/move sequence must do 0 heap allocs");
        }
      require(!p.hasArcheryIkAllocated() && !pReuse.hasArcheryIkAllocated(),
              "idle Pose operations must leave hasArcheryIkAllocated() == false");
    }

    // Idle copy ctor: 0 ArcheryIkState allocs (at most BoneSlab + 4 AnimBlend vectors)
    {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        Pose pCopy(p);
        require(!pCopy.hasArcheryIkAllocated(), "idle Pose copy ctor must keep archery unallocated");
        doNotOptimize(pCopy);
      }
      if(kCanCountAllocs)
        require(allocs <= (rc.skel != nullptr ? 5u : 0u),
                "idle Pose copy ctor must allocate only BoneSlab + AnimBlend (0 ArcheryIkState)");
    }

    // Idle ragdoll / OriginReplay path (via setRagdollPose + update) must keep archery unallocated
    if(rc.skel != nullptr && rc.skel->nodes.size() >= 3) {
      std::vector<Tempest::Matrix4x4> phys(rc.skel->nodes.size(), Tempest::Matrix4x4::mkIdentity());
      for(size_t b = 0; b < phys.size(); ++b)
        phys[b] = p.bone(b);
      require(p.setRagdollPose(rc.skel, phys, {0, 1}), "idle ragdoll overlay must set");
      p.update(1016, true);
      require(!p.hasArcheryIkAllocated(),
              "idle Pose ragdoll/OriginReplay path must not allocate ArcheryIkState");
      p.clearRagdollPose(false, 1032);
      p.update(1032, true);
      require(!p.hasArcheryIkAllocated(), "clearing idle ragdoll must not allocate ArcheryIkState");
      }
    }
  }

// ============================================================================
// 3. Archer First-Use & Reuse + #2274 Lazy Buffers
// ============================================================================

void testArcherFirstUseAndReuse() {
  const Skeleton skel45 = makeHumanoidSkeleton(45, "LAZY_ARCHER_45.MDS", false);
  const Skeleton skel65 = makeHumanoidSkeleton(65, "LAZY_ARCHER_65.MDS", true);
  const Animation::Sequence walkSeq45   = makeWalkSequence(skel45);
  const Animation::Sequence reloadSeq45 = makeReloadSequence(skel45, true);
  const Animation::Sequence reloadSeq65 = makeReloadSequence(skel65, true);

  primeSkeletonCaches(&skel45);
  primeSkeletonCaches(&skel65);

  for(const bool use65 : {false, true}) {
    const Skeleton&            skel      = use65 ? skel65 : skel45;
    const Animation::Sequence& reloadSeq = use65 ? reloadSeq65 : reloadSeq45;
    AnimationSolver solver;
    solver.setSkeleton(&skel);

    Tempest::Matrix4x4 ownHand0, ownHead0;
    computeOwnBases(skel, ownHand0, ownHead0);
    const auto obj = makeOffset(150.f, 0.f, -90.f, 0.25f);

    // 1) First active updateAim allocates ArcheryIkState once, preserves #2274 lazy BowDraw buffers,
    //    and reuses ArcheryIkState across repeated draw/shot/reload cycles with 0 additional allocs.
    Pose p;
    p.setSkeleton(&skel);
    p.setObjectMatrix(obj, true);
    p.update(1000, true);
    require(!p.hasArcheryIkAllocated(), "setSkeleton/update must not allocate ArcheryIkState");

    uint64_t firstAllocs = 0, firstBytes = 0;
    {
      ScopedAllocCounter c(firstAllocs, firstBytes);
      require(p.updateAim(makeActiveAimIn()), "first active updateAim must return true");
    }
    require(p.hasArcheryIkAllocated(), "first active updateAim must allocate ArcheryIkState");
    if(kCanCountAllocs) {
      require(firstAllocs == 1 && firstBytes >= 2400 && firstBytes <= 3200,
              "first active archery update must perform exactly 1 ArcheryIkState allocation (~2760 B)");
      }

    // #2274 preservation: bow raise (ready=false) does 0 heap allocs (no heldRel/ownRel yet)
    {
      uint64_t raiseAllocs = 0, raiseBytes = 0;
      {
        ScopedAllocCounter c(raiseAllocs, raiseBytes);
        require(p.updateBowDraw(makeDrawIn(16, 0.5f, false)), "bow raise must succeed");
      }
      if(kCanCountAllocs)
        require(raiseAllocs == 0 && raiseBytes == 0,
                "bow raise (ready=false) must preserve #2274 lazy 0-alloc BowDraw buffers");
    }

    // First ready=true draw lazily allocates heldRel inside BowDraw
    {
      uint64_t drawAllocs = 0, drawBytes = 0;
      {
        ScopedAllocCounter c(drawAllocs, drawBytes);
        require(p.updateBowDraw(makeDrawIn(200, 0.85f, true)), "first ready draw must succeed");
        p.update(1016, true);
      }
      if(kCanCountAllocs)
        require(drawAllocs == 1 && drawBytes >= skel.nodes.size() * sizeof(Tempest::Matrix4x4),
                "first ready BowDraw capture must allocate heldRel only (#2274)");
    }

    // Repeated draw / shot / ordinary reload must reuse ArcheryIkState + heldRel with 0 allocs
    {
      uint64_t ordAllocs = 0, ordBytes = 0;
      {
        ScopedAllocCounter c(ordAllocs, ordBytes);
        p.updateAim(makeActiveAimIn());
        p.updateBowDraw(makeDrawIn(16, 0.f, true, 0.7f));
        p.update(1032, true);
        p.updateBowDraw(makeReloadIn(0.25f, false, ownHand0, ownHead0));
        p.update(1048, true);
        p.updateBowDraw(makeReloadIn(0.65f, false, ownHand0, ownHead0));
        p.update(1064, true);
      }
      if(kCanCountAllocs)
        require(ordAllocs == 0 && ordBytes == 0,
                "shot and ordinary reload must perform 0 heap allocs (reusing ArcheryIkState & heldRel)");
    }

    // First own-clip reload lazily allocates ownRel inside BowDraw
    require(p.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1080),
            "own-reload clip must start on archer Pose");
    p.update(1080, true);
    {
      uint64_t ownAllocs = 0, ownBytes = 0;
      {
        ScopedAllocCounter c(ownAllocs, ownBytes);
        p.updateBowDraw(makeReloadIn(0.15f, true, ownHand0, ownHead0));
        p.update(1096, true);
      }
      if(kCanCountAllocs)
        require(ownAllocs == 1 && ownBytes >= skel.nodes.size() * sizeof(Tempest::Matrix4x4),
                "first own-clip reload must allocate ownRel only (#2274)");
    }

    // Steady-state repeated aim / draw / shot / own-reload / quiver-hand cycles -> 0 additional allocs
    {
      uint64_t repAllocs = 0, repBytes = 0;
      {
        ScopedAllocCounter c(repAllocs, repBytes);
        for(int cycle = 0; cycle < 6; ++cycle) {
          const uint64_t tBase = 1112u + uint64_t(cycle) * 80u;
          p.updateAim(makeActiveAimIn());
          p.updateBowDraw(makeDrawIn(200, 0.85f, true));
          p.update(tBase, true);
          p.updateBowDraw(makeDrawIn(16, 0.f, true, 0.6f));
          p.update(tBase + 16u, true);
          p.updateBowDraw(makeReloadIn(0.15f, true, ownHand0, ownHead0));
          p.update(tBase + 32u, true);
          p.updateBowDraw(makeReloadIn(0.50f, true, ownHand0, ownHead0));
          p.update(tBase + 48u, true);
          QuiverHand::Input qIn{0.8f, makeOffset(-15.f, -12.f, -14.f)};
          p.updateQuiverHand(qIn);
          p.update(tBase + 64u, true);
          }
      }
      if(kCanCountAllocs)
        require(repAllocs == 0 && repBytes == 0,
                "repeated aim/draw/shot/reload/quiver cycles must perform 0 additional heap allocs");
    }

    // 2) First active call via updateBowDraw / updateAimWalk / updateQuiverHand each allocates once
    {
      Pose pBow;
      pBow.setSkeleton(&skel);
      pBow.setObjectMatrix(obj, true);
      uint64_t a = 0, b = 0;
      {
        ScopedAllocCounter c(a, b);
        require(pBow.updateBowDraw(makeDrawIn(16, 0.5f, false)), "first BowDraw raise must succeed");
      }
      require(pBow.hasArcheryIkAllocated(), "first BowDraw raise must allocate ArcheryIkState");
      if(kCanCountAllocs)
        require(a == 1 && b >= 2400 && b <= 3200,
                "first active BowDraw raise must perform exactly 1 ArcheryIkState alloc");
    }
    if(!use65) {
      Pose pWalk;
      pWalk.setSkeleton(&skel45);
      pWalk.setObjectMatrix(obj, true);
      AimWalk::Input win{};
      win.active = true;
      win.legs   = &walkSeq45;
      win.walk   = 1.f;
      win.dt     = 33;
      require(!pWalk.hasArcheryIkAllocated(), "pre-walk Pose must be unallocated");
      require(pWalk.updateAimWalk(win), "first active AimWalk must succeed");
      require(pWalk.hasArcheryIkAllocated(), "first active AimWalk must allocate ArcheryIkState");
      uint64_t walkRepAllocs = 0, walkRepBytes = 0;
      {
        ScopedAllocCounter c(walkRepAllocs, walkRepBytes);
        for(int step = 0; step < 5; ++step)
          require(pWalk.updateAimWalk(win), "subsequent AimWalk step must succeed");
      }
      if(kCanCountAllocs)
        require(walkRepAllocs == 0 && walkRepBytes == 0,
                "steady-state AimWalk must perform 0 additional allocs");
    }
    {
      Pose pQ;
      pQ.setSkeleton(&skel);
      pQ.setObjectMatrix(obj, true);
      uint64_t a = 0, b = 0;
      {
        ScopedAllocCounter c(a, b);
        require(pQ.updateQuiverHand({0.85f, makeOffset(-15.f, -12.f, -14.f)}),
                "first active QuiverHand must succeed");
      }
      require(pQ.hasArcheryIkAllocated(), "first active QuiverHand must allocate ArcheryIkState");
      if(kCanCountAllocs)
        require(a == 1 && b >= 2400 && b <= 3200,
                "first active QuiverHand must perform exactly 1 ArcheryIkState alloc");
    }
    }
  }

// ============================================================================
// 4. Lifecycle, Rebind, Copy/Move, OriginReplay, Save/Load & Bit-for-Bit Parity
// ============================================================================

void testLifecycleRebindCopySaveAndParity() {
  const Skeleton skel45_a    = makeHumanoidSkeleton(45, "LAZY_LIFE_45A.MDS", false);
  const Skeleton skel45_b    = makeHumanoidSkeleton(45, "LAZY_LIFE_45B.MDS", false);
  const Skeleton skelMonster = makeMonsterSkeleton("LAZY_LIFE_MON.MDS");
  const Animation::Sequence walkSeqA   = makeWalkSequence(skel45_a);
  const Animation::Sequence reloadSeqA = makeReloadSequence(skel45_a, true);

  primeSkeletonCaches(&skel45_a);
  primeSkeletonCaches(&skel45_b);
  primeSkeletonCaches(&skelMonster);

  const auto obj = makeOffset(220.f, 10.f, -110.f, 0.35f);
  Tempest::Matrix4x4 ownHand0, ownHead0;
  computeOwnBases(skel45_a, ownHand0, ownHead0);

  // 1) Rebind frees ArcheryIkState with 0 heap allocs on matching-size / nullptr
  {
    Pose p;
    p.setSkeleton(&skel45_a);
    p.setAimTrackMetrics(false);
    p.setBowDrawTrackMetrics(false);
    require(!p.hasArcheryIkAllocated(), "set*TrackMetrics(false) before archery must not allocate");
    require(p.updateQuiverHand({0.9f, makeOffset(-15.f, -12.f, -14.f)}),
            "updateQuiverHand must allocate ArcheryIkState");
    require(p.hasArcheryIkAllocated(), "active Pose must have ArcheryIkState allocated");
    require(!p.aimIk().needsApply() && !p.aimIk().needsFinish() &&
            !p.bowDrawIk().needsHold() && !p.bowDrawIk().needsApply(),
            "pre-allocation setAimTrackMetrics(false)/setBowDrawTrackMetrics(false) must propagate into ArcheryIkState");
    require(p.updateAim(makeActiveAimIn()), "updateAim must succeed");

    uint64_t rebindAllocs = 0, rebindBytes = 0;
    {
      ScopedAllocCounter c(rebindAllocs, rebindBytes);
      p.setSkeleton(&skel45_b);
    }
    if(kCanCountAllocs)
      require(rebindAllocs == 0 && rebindBytes == 0,
              "cross-skeleton rebind freeing ArcheryIkState on same bone count must do 0 allocs");
    require(!p.hasArcheryIkAllocated(), "rebind to other skeleton must free ArcheryIkState");

    require(p.updateQuiverHand({0.9f, makeOffset(-15.f, -12.f, -14.f)}),
            "reactivation after rebind must allocate fresh ArcheryIkState");
    require(p.hasArcheryIkAllocated(), "reactivated Pose must hold ArcheryIkState");
    require(p.aimIk().needsApply() && p.aimIk().needsFinish() &&
            p.bowDrawIk().needsHold() && p.bowDrawIk().needsApply(),
            "setSkeleton rebind must reset trackAimMetrics and trackBowDrawMetrics to true");

    p.setSkeleton(&skelMonster);
    require(!p.hasArcheryIkAllocated(), "rebind to monster skeleton must free ArcheryIkState");

    p.setSkeleton(&skel45_a);
    require(p.updateAim(makeActiveAimIn()), "reactivation on humanoid must succeed");
    {
      uint64_t nullAllocs = 0, nullBytes = 0;
      {
        ScopedAllocCounter c(nullAllocs, nullBytes);
        p.setSkeleton(nullptr);
      }
      if(kCanCountAllocs)
        require(nullAllocs == 0 && nullBytes == 0, "rebind to nullptr must do 0 heap allocs");
      require(!p.hasArcheryIkAllocated(), "rebind to nullptr must free ArcheryIkState");
    }
  }

  // 2) Active copy ctor isolation, copy-assign reuse, copy-assign from idle frees with 0 allocs, move
  {
    AnimationSolver solver;
    solver.setSkeleton(&skel45_a);

    Pose src;
    src.setSkeleton(&skel45_a);
    src.setObjectMatrix(obj, true);
    src.update(1000, true);
    require(src.startAnim(solver, &reloadSeqA, 0, BS_NONE, Pose::Force, 1000),
            "reload sequence must start");
    src.update(1000, true);
    src.updateAim(makeActiveAimIn());
    src.updateBowDraw(makeDrawIn(200, 0.8f, true));
    src.update(1016, true);
    src.updateBowDraw(makeReloadIn(0.15f, true, ownHand0, ownHead0));
    src.update(1032, true);
    require(src.hasArcheryIkAllocated(), "active fixture must have ArcheryIkState allocated");

    Pose copyCtor(src);
    require(copyCtor.hasArcheryIkAllocated() && poseTransformsExact(copyCtor, src),
            "active Pose copy ctor must match source transforms bit-for-bit");

    // Mutate copyCtor and verify src is completely untouched
    const auto srcSnap = std::vector<Tempest::Matrix4x4>(src.transform(), src.transform() + src.boneCount());
    copyCtor.updateBowDraw(makeReloadIn(0.75f, true, ownHand0, ownHead0));
    copyCtor.update(1064, true);
    for(size_t i = 0; i < srcSnap.size(); ++i)
      require(matricesExact(src.bone(i), srcSnap[i]),
              "mutating copied active Pose must not affect source Pose");

    // Copy-assign into Pose with already allocated ArcheryIkState -> reuses allocation (0 allocs)
    Pose reuseDst;
    reuseDst.setSkeleton(&skel45_a);
    reuseDst.setObjectMatrix(obj, true);
    reuseDst.update(1000, true);
    require(reuseDst.startAnim(solver, &reloadSeqA, 0, BS_NONE, Pose::Force, 1000),
            "reload sequence must start on reuseDst");
    reuseDst.update(1000, true);
    reuseDst.updateAim(makeActiveAimIn());
    reuseDst.updateBowDraw(makeDrawIn(200, 0.7f, true));
    reuseDst.update(1016, true);
    reuseDst.updateBowDraw(makeReloadIn(0.25f, true, ownHand0, ownHead0));
    reuseDst.update(1032, true);

    uint64_t reuseAllocs = 0, reuseBytes = 0;
    {
      ScopedAllocCounter c(reuseAllocs, reuseBytes);
      reuseDst = src;
    }
    if(kCanCountAllocs)
      require(reuseAllocs == 0 && reuseBytes == 0,
              "active Pose copy-assign with existing capacities must reuse ArcheryIkState with 0 allocs");
    require(reuseDst.hasArcheryIkAllocated() && poseTransformsExact(reuseDst, src),
            "reused copy-assign Pose must match source transforms bit-for-bit");

    // Copy-assign from idle Pose frees target ArcheryIkState with 0 allocs
    Pose idleSrc;
    idleSrc.setSkeleton(&skel45_a);
    idleSrc.setObjectMatrix(obj, true);
    idleSrc.update(1000, true);
    require(!idleSrc.hasArcheryIkAllocated(), "idleSrc must be unallocated");

    uint64_t freeAssignAllocs = 0, freeAssignBytes = 0;
    {
      ScopedAllocCounter c(freeAssignAllocs, freeAssignBytes);
      reuseDst = idleSrc;
    }
    if(kCanCountAllocs)
      require(freeAssignAllocs == 0 && freeAssignBytes == 0,
              "copy-assign from idle Pose onto active Pose must free ArcheryIkState with 0 allocs");
    require(!reuseDst.hasArcheryIkAllocated() && poseTransformsExact(reuseDst, idleSrc),
            "copy-assign from idle Pose must clear hasArcheryIkAllocated() and match idle transforms");

    // Move ctor / move assign -> 0 allocs
    Pose moved2;
    uint64_t moveAllocs = 0, moveBytes = 0;
    {
      ScopedAllocCounter c(moveAllocs, moveBytes);
      Pose moved(std::move(copyCtor));
      require(moved.hasArcheryIkAllocated(), "moved-to active Pose must own ArcheryIkState");
      moved2 = std::move(moved);
      require(moved2.hasArcheryIkAllocated(), "move-assigned active Pose must own ArcheryIkState");
      doNotOptimize(moved2);
    }
    if(kCanCountAllocs)
      require(moveAllocs == 0 && moveBytes == 0, "active Pose move ctor/assign must do 0 heap allocs");
  }

  // 3) Save/load uncompressed size invariance and load() resets ArcheryIkState with 0 allocs
  {
    AnimationSolver solver;
    solver.setSkeleton(&skel45_a);

    Pose pIdle, pEagerIdle;
    pIdle.setSkeleton(&skel45_a);
    pEagerIdle.setSkeleton(&skel45_a);
    pIdle.setObjectMatrix(obj, true);
    pEagerIdle.setObjectMatrix(obj, true);
    forceAllocateIdleArcheryForOracle(pEagerIdle);
    pIdle.update(1000, true);
    pEagerIdle.update(1000, true);
    require(!pIdle.hasArcheryIkAllocated() && pEagerIdle.hasArcheryIkAllocated(),
            "idle vs eager-idle fixture setup mismatch");
    std::vector<uint8_t> idleBytes, eagerIdleBytes;
    {
      Tempest::MemWriter w(idleBytes);
      Serialize out(w);
      out.setEntry("pose");
      pIdle.save(out);
    }
    {
      Tempest::MemWriter w(eagerIdleBytes);
      Serialize out(w);
      out.setEntry("pose");
      pEagerIdle.save(out);
    }
    require(idleBytes == eagerIdleBytes,
            "Pose::save() bytes must be identical regardless of ArcheryIkState allocation");

    Pose pActiveRef;
    pActiveRef.setSkeleton(&skel45_a);
    pActiveRef.setObjectMatrix(obj, true);
    pActiveRef.update(1000, true);
    require(pActiveRef.startAnim(solver, &reloadSeqA, 0, BS_NONE, Pose::Force, 1000),
            "reload sequence must start on idle reference");
    pActiveRef.update(1000, true);
    pActiveRef.update(1016, true);
    pActiveRef.update(1032, true);
    std::vector<uint8_t> activeRefBytes;
    {
      Tempest::MemWriter w(activeRefBytes);
      Serialize out(w);
      out.setEntry("pose");
      pActiveRef.save(out);
    }

    Pose pActive;
    pActive.setSkeleton(&skel45_a);
    pActive.setObjectMatrix(obj, true);
    pActive.update(1000, true);
    require(pActive.startAnim(solver, &reloadSeqA, 0, BS_NONE, Pose::Force, 1000),
            "reload sequence must start");
    pActive.update(1000, true);
    pActive.updateAim(makeActiveAimIn());
    pActive.updateBowDraw(makeDrawIn(200, 0.85f, true));
    pActive.update(1016, true);
    pActive.updateBowDraw(makeReloadIn(0.20f, true, ownHand0, ownHead0));
    pActive.update(1032, true);

    std::vector<uint8_t> activeBytes;
    {
      Tempest::MemWriter w(activeBytes);
      Serialize out(w);
      out.setEntry("pose");
      pActive.save(out);
    }
    {
      Tempest::MemReader ir(idleBytes), er(eagerIdleBytes), rr(activeRefBytes), ar(activeBytes);
      Serialize ii(ir), ei(er), ri(rr), ai(ar);
      const auto isz = ii.entrySize("pose");
      const auto esz = ei.entrySize("pose");
      const auto rsz = ri.entrySize("pose");
      const auto asz = ai.entrySize("pose");
      require(isz.has_value() && esz.has_value() && *isz == *esz &&
              rsz.has_value() && asz.has_value() && *rsz == *asz,
              "lazy ArcheryIkState must not alter uncompressed Pose::save entry size");
    }

    // Load into an active dirty Pose (must reset archery with 0 allocs and match bone transforms bit-for-bit)
    Pose pLoaded;
    pLoaded.setSkeleton(&skel45_a);
    pLoaded.setObjectMatrix(obj, true);
    pLoaded.update(1000, true);
    pLoaded.updateAim(makeActiveAimIn());
    require(pLoaded.hasArcheryIkAllocated(), "pre-load dirty Pose must have ArcheryIkState allocated");
    {
      Tempest::MemReader r(activeBytes);
      Serialize in(r);
      require(in.setEntry("pose"), "saved pose entry must exist");
      uint64_t loadAllocs = 0, loadBytes = 0;
      {
        ScopedAllocCounter c(loadAllocs, loadBytes);
        pLoaded.load(in, solver);
      }
      if(kCanCountAllocs)
        require(loadAllocs <= 4 && loadBytes < 2000, "Pose::load must not allocate ArcheryIkState");
    }
    require(!pLoaded.hasArcheryIkAllocated(), "Pose::load must reset ArcheryIkState");
    require(poseTransformsExact(pLoaded, pActive),
            "Pose::load must restore active-archery bone transforms bit-for-bit");
  }

  // 4) Bit-for-bit transform & probe parity vs eager baseline across all archery modes
  {
    AnimationSolver solver;
    solver.setSkeleton(&skel45_a);

    auto checkStepParity = [&](Pose& lazyP, Pose& eagerP, const char* stepLabel) {
      require(poseTransformsExact(lazyP, eagerP), stepLabel);
      Aim::Probe apL{}, apE{};
      AimWalk::Probe wpL{}, wpE{};
      BowDraw::Probe bpL{}, bpE{};
      lazyP.probeAim(apL);     eagerP.probeAim(apE);
      lazyP.probeAimWalk(wpL); eagerP.probeAimWalk(wpE);
      lazyP.probeBowDraw(bpL); eagerP.probeBowDraw(bpE);
      require(aimProbeExact(apL, apE), stepLabel);
      require(aimWalkProbeExact(wpL, wpE), stepLabel);
      require(bowDrawProbeExact(bpL, bpE), stepLabel);
      require(vec3Exact(lazyP.animMoveSpeed(1000, 33), eagerP.animMoveSpeed(1000, 33)), stepLabel);
      };

    // (a) Full bow scenario: idle -> raise -> draw -> shot -> ordinary reload -> own reload -> AimWalk -> QuiverHand -> OriginReplay
    {
      Animation::Sequence standSeq = walkSeqA;
      standSeq.name = "S_AIMSTAND";

      Pose lazyP, eagerP;
      lazyP.setSkeleton(&skel45_a);
      eagerP.setSkeleton(&skel45_a);
      lazyP.setObjectMatrix(obj, true);
      eagerP.setObjectMatrix(obj, true);
      forceAllocateIdleArcheryForOracle(eagerP);
      require(lazyP.startAnim(solver, &standSeq, 0, BS_NONE, Pose::Force, 1000) &&
              eagerP.startAnim(solver, &standSeq, 0, BS_NONE, Pose::Force, 1000),
              "looping stance clip must start on both Poses");
      lazyP.update(1000, true);
      eagerP.update(1000, true);
      require(!lazyP.hasArcheryIkAllocated(), "idle lazy Pose must remain unallocated");
      require(poseTransformsExact(lazyP, eagerP), "idle parity");

      // Idle updates on lazy vs eager
      Aim::Input aimIdle{}; aimIdle.dt = 16;
      BowDraw::Input bowIdle{}; bowIdle.dt = 16;
      AimWalk::Input walkIdle{}; walkIdle.dt = 33;
      QuiverHand::Input qIdle{};
      lazyP.updateAim(aimIdle);          eagerP.updateAim(aimIdle);
      lazyP.updateBowDraw(bowIdle);      eagerP.updateBowDraw(bowIdle);
      lazyP.updateAimWalk(walkIdle);     eagerP.updateAimWalk(walkIdle);
      lazyP.updateQuiverHand(qIdle);     eagerP.updateQuiverHand(qIdle);
      lazyP.update(1016, true);          eagerP.update(1016, true);
      require(!lazyP.hasArcheryIkAllocated(), "idle updates must not allocate ArcheryIkState");
      require(poseTransformsExact(lazyP, eagerP), "post-idle-update parity");

      // Bow raise (active=true, ready=false)
      const auto raiseIn = makeDrawIn(16, 0.4f, false);
      lazyP.updateBowDraw(raiseIn);  eagerP.updateBowDraw(raiseIn);
      lazyP.update(1032, true);      eagerP.update(1032, true);
      checkStepParity(lazyP, eagerP, "bow raise parity");

      // Aim + Bow draw (ready=true)
      const auto aimIn  = makeActiveAimIn();
      const auto drawIn = makeDrawIn(200, 0.85f, true);
      lazyP.updateAim(aimIn);      eagerP.updateAim(aimIn);
      lazyP.updateBowDraw(drawIn); eagerP.updateBowDraw(drawIn);
      lazyP.update(1048, true);    eagerP.update(1048, true);
      checkStepParity(lazyP, eagerP, "bow draw parity");

      // Shot / release
      const auto shotIn = makeDrawIn(16, 0.f, true, 0.75f);
      lazyP.updateBowDraw(shotIn); eagerP.updateBowDraw(shotIn);
      lazyP.update(1064, true);    eagerP.update(1064, true);
      checkStepParity(lazyP, eagerP, "bow shot parity");

      // Ordinary reload
      const auto ordIn = makeReloadIn(0.30f, false, ownHand0, ownHead0);
      lazyP.updateBowDraw(ordIn); eagerP.updateBowDraw(ordIn);
      lazyP.update(1080, true);   eagerP.update(1080, true);
      checkStepParity(lazyP, eagerP, "ordinary reload parity");

      // Own-clip reload + QuiverHand + AimWalk
      require(lazyP.startAnim(solver, &reloadSeqA, 0, BS_NONE, Pose::Force, 1080) &&
              eagerP.startAnim(solver, &reloadSeqA, 0, BS_NONE, Pose::Force, 1080),
              "reload clip must start on both Poses");
      lazyP.update(1080, true);
      eagerP.update(1080, true);
      const auto ownIn = makeReloadIn(0.20f, true, ownHand0, ownHead0);
      AimWalk::Input win{}; win.active = true; win.legs = &walkSeqA; win.walk = 1.f; win.dt = 33;
      QuiverHand::Input qin{0.8f, makeOffset(-15.f, -12.f, -14.f)};
      lazyP.updateAimWalk(win);    eagerP.updateAimWalk(win);
      lazyP.updateBowDraw(ownIn);  eagerP.updateBowDraw(ownIn);
      lazyP.updateQuiverHand(qin); eagerP.updateQuiverHand(qin);
      lazyP.update(1096, true);    eagerP.update(1096, true);
      checkStepParity(lazyP, eagerP, "own-reload + AimWalk + QuiverHand parity");

      // Active OriginReplay via setRagdollPose (exercises copyOriginReplayFrom)
      std::vector<Tempest::Matrix4x4> phys(skel45_a.nodes.size(), Tempest::Matrix4x4::mkIdentity());
      for(size_t b = 0; b < phys.size(); ++b)
        phys[b] = lazyP.bone(b);
      require(lazyP.setRagdollPose(&skel45_a, phys, {0, 1, 2}) &&
              eagerP.setRagdollPose(&skel45_a, phys, {0, 1, 2}),
              "active ragdoll overlay must set on both Poses");
      lazyP.update(1112, true);
      eagerP.update(1112, true);
      checkStepParity(lazyP, eagerP, "active OriginReplay parity");
    }

    // (b) Mage & Crossbow parity (BowDraw inactive called BEFORE Aim on frame 0)
    const size_t lSlot = skel45_a.findNode("ZS_LEFTHAND");
    for(const bool isCrossbow : {false, true}) {
      Pose lazyP, eagerP;
      lazyP.setSkeleton(&skel45_a);
      eagerP.setSkeleton(&skel45_a);
      lazyP.setObjectMatrix(obj, true);
      eagerP.setObjectMatrix(obj, true);
      forceAllocateIdleArcheryForOracle(eagerP);
      lazyP.update(2000, true);
      eagerP.update(2000, true);

      const auto aimIn = makeActiveAimIn(isCrossbow, isCrossbow ? lSlot : size_t(-1));
      BowDraw::Input bowInactive{}; bowInactive.active = false; bowInactive.ready = false; bowInactive.dt = 100;
      for(int f = 0; f < 6; ++f) {
        lazyP.updateBowDraw(bowInactive);
        eagerP.updateBowDraw(bowInactive);
        lazyP.updateAim(aimIn);
        eagerP.updateAim(aimIn);
        const uint64_t t = 2000u + uint64_t(f + 1) * 16u;
        lazyP.update(t, true);
        eagerP.update(t, true);
        checkStepParity(lazyP, eagerP, isCrossbow ? "crossbow parity" : "mage parity");
        }
      }

    // (c) Non-bind animated pose: pre-aim helpers (0 allocs & parity) + Aim metric priming on first updateAim
    {
      const DynamicWorld world(nullptr, makeFlatFloorMesh());
      const Tempest::Vec3 origin{obj.at(3, 0), obj.at(3, 1), obj.at(3, 2)};
      const Tempest::Vec3 facing{0.f, 0.f, 1.f};
      const Tempest::Vec3 dir{0.35f, 0.15f, 0.92f};
      const Aim::LeanEdge edge{true, 60.f, 180.f, origin.y};

      Animation::Sequence crouchSeq{};
      crouchSeq.name    = "S_CROUCH_TEST";
      crouchSeq.animCls = Animation::Loop;
      crouchSeq.data    = std::make_shared<Animation::AnimData>();
      {
        auto& d     = *crouchSeq.data;
        d.numFrames = 11;
        d.fpsRate   = 10.f;
        const size_t n      = skel45_a.nodes.size();
        const size_t pelvis = skel45_a.findNode("BIP01 PELVIS");
        const size_t spine  = skel45_a.findNode("BIP01 SPINE");
        const size_t rHand  = skel45_a.findNode("BIP01 R HAND");
        d.nodeIndex.reserve(n);
        for(size_t b = 0; b < n; ++b)
          d.nodeIndex.push_back(uint32_t(b));
        d.samples.reserve(size_t(d.numFrames) * n);
        for(size_t f = 0; f < d.numFrames; ++f) {
          const float s = float(f) / float(d.numFrames - 1);
          for(size_t b = 0; b < n; ++b) {
            auto local = skel45_a.nodes[b].tr;
            if(b == pelvis)
              local.translate(0.f, -15.f * s, 0.f);
            if(b == spine)
              local.rotateOX(25.f * s);
            if(b == rHand)
              local.translate(0.f, -4.f * s, -6.f * s);
            asset::AnimationSample sample{};
            const auto q    = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(local)));
            sample.rotation = {q.w, q.x, q.y, q.z};
            sample.position = {local.at(3, 0), local.at(3, 1), local.at(3, 2)};
            d.samples.push_back(sample);
            }
          }
        d.setupMoveTr();
      }

      // Player trackMetrics=true path: before updateAim, pre-aim helpers on non-bind animated pose
      // must perform 0 allocs and match eagerPlayer (which captured animated base* via Aim::apply) bit-for-bit.
      Pose lazyPlayer, eagerPlayer;
      lazyPlayer.setSkeleton(&skel45_a);
      eagerPlayer.setSkeleton(&skel45_a);
      lazyPlayer.setObjectMatrix(obj, true);
      eagerPlayer.setObjectMatrix(obj, true);
      forceAllocateIdleArcheryForOracle(eagerPlayer);
      lazyPlayer.update(1000, true);
      eagerPlayer.update(1000, true);
      const Tempest::Vec3 headBind  = lazyPlayer.aimHeadAt(origin, facing, dir, 0.25f);
      const Tempest::Vec3 arrowBind = lazyPlayer.aimArrowAt(origin, facing, dir, 0.25f);

      require(lazyPlayer.startAnim(solver, &crouchSeq, 0, BS_NONE, Pose::Force, 1000) &&
              eagerPlayer.startAnim(solver, &crouchSeq, 0, BS_NONE, Pose::Force, 1000),
              "player animated fixture must start crouchSeq");
      lazyPlayer.update(1500, true);
      eagerPlayer.update(1500, true);
      require(!lazyPlayer.hasArcheryIkAllocated() && eagerPlayer.hasArcheryIkAllocated(),
              "non-bind animated lazy Pose must remain unallocated");
      require(poseTransformsExact(lazyPlayer, eagerPlayer),
              "non-bind animated Pose transforms must match eager oracle");

      uint64_t helperAllocs = 0, helperBytes = 0;
      Tempest::Vec3 headL{}, arrowL{};
      Aim::LeanResult leanL{};
      {
        ScopedAllocCounter c(helperAllocs, helperBytes);
        headL  = lazyPlayer.aimHeadAt(origin, facing, dir, 0.25f);
        arrowL = lazyPlayer.aimArrowAt(origin, facing, dir, 0.25f);
        leanL  = lazyPlayer.aimLeanNeeded(&world, origin, 0.2f, facing, dir, 1.0f, edge);
      }
      if(kCanCountAllocs)
        require(helperAllocs == 0 && helperBytes == 0,
                "pre-aim helpers on non-bind animated Pose must perform 0 heap allocs");
      require(!lazyPlayer.hasArcheryIkAllocated(),
              "pre-aim helpers on non-bind animated Pose must keep ArcheryIkState unallocated");
      require(!vec3Exact(headL, headBind) && !vec3Exact(arrowL, arrowBind),
              "non-bind animated Pose aimHeadAt/aimArrowAt must reflect animated crouchSeq pose rather than bind pose");
      require(vec3Near(headL, eagerPlayer.aimHeadAt(origin, facing, dir, 0.25f)) &&
              vec3Near(arrowL, eagerPlayer.aimArrowAt(origin, facing, dir, 0.25f)) &&
              leanResultNear(leanL, eagerPlayer.aimLeanNeeded(&world, origin, 0.2f, facing, dir, 1.0f, edge)),
              "non-bind animated Pose pre-aim helpers must match eager oracle within 1-ULP finish rounding");

      // Non-player trackMetrics=false path: 0 allocs and identical animated pre-aim result
      Pose lazyNpc;
      lazyNpc.setSkeleton(&skel45_a);
      lazyNpc.setObjectMatrix(obj, true);
      lazyNpc.setAimTrackMetrics(false);
      require(lazyNpc.startAnim(solver, &crouchSeq, 0, BS_NONE, Pose::Force, 1000),
              "NPC animated fixture must start crouchSeq");
      lazyNpc.update(1500, true);
      require(!lazyNpc.hasArcheryIkAllocated(), "NPC non-bind animated Pose must remain unallocated");

      uint64_t npcAllocs = 0, npcBytes = 0;
      Tempest::Vec3 headNpc{}, arrowNpc{};
      Aim::LeanResult leanNpc{};
      {
        ScopedAllocCounter c(npcAllocs, npcBytes);
        headNpc  = lazyNpc.aimHeadAt(origin, facing, dir, 0.25f);
        arrowNpc = lazyNpc.aimArrowAt(origin, facing, dir, 0.25f);
        leanNpc  = lazyNpc.aimLeanNeeded(&world, origin, 0.2f, facing, dir, 1.0f, edge);
      }
      if(kCanCountAllocs)
        require(npcAllocs == 0 && npcBytes == 0,
                "NPC pre-aim helpers on non-bind animated Pose must perform 0 heap allocs");
      require(!lazyNpc.hasArcheryIkAllocated(),
              "NPC pre-aim helpers must keep ArcheryIkState unallocated");
      require(vec3Exact(headNpc, headL) && vec3Exact(arrowNpc, arrowL) && leanResultExact(leanNpc, leanL),
              "NPC animated pre-aim helpers must match player pre-aim helpers bit-for-bit");

      // Priming Aim metrics on first active updateAim matches eagerPlayer bit-for-bit
      const auto aimIn = makeActiveAimIn();
      lazyPlayer.updateAim(aimIn);
      eagerPlayer.updateAim(aimIn);
      lazyPlayer.update(1516, true);
      eagerPlayer.update(1516, true);
      checkStepParity(lazyPlayer, eagerPlayer, "non-bind animated Aim priming parity");
      require(vec3Exact(lazyPlayer.aimHeadAt(origin, facing, dir, 0.25f),
                        eagerPlayer.aimHeadAt(origin, facing, dir, 0.25f)) &&
              vec3Exact(lazyPlayer.aimArrowAt(origin, facing, dir, 0.25f),
                        eagerPlayer.aimArrowAt(origin, facing, dir, 0.25f)) &&
              leanResultExact(lazyPlayer.aimLeanNeeded(&world, origin, 0.2f, facing, dir, 1.0f, edge),
                              eagerPlayer.aimLeanNeeded(&world, origin, 0.2f, facing, dir, 1.0f, edge)),
              "primed non-bind animated Aim helpers must match eager oracle bit-for-bit");
    }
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

void benchNonArcher(const Skeleton& skel, const char* label) {
  constexpr size_t Rounds = 25;
  constexpr size_t Batch  = 32;

  primeSkeletonCaches(&skel);

  Aim::Input aIdle{}; aIdle.dt = 16;
  AimWalk::Input wIdle{}; wIdle.dt = 33;
  BowDraw::Input bIdle{}; bIdle.dt = 16;
  QuiverHand::Input qIdle{};

  const auto obj = makeOffset(120.f, 0.f, -80.f, 0.3f);

  uint64_t beforeAllocs = 0, beforeBytes = 0;
  uint64_t afterAllocs  = 0, afterBytes  = 0;
  {
    Stage1EagerPose bReuse;
    bReuse.setSkeleton(&skel);
    Pose aReuse;
    aReuse.setSkeleton(&skel);
    {
      ScopedAllocCounter c(beforeAllocs, beforeBytes);
      Stage1EagerPose p;
      p.setSkeleton(&skel);
      p.setObjectMatrix(obj, true);
      for(uint64_t t = 0; t < 10; ++t)
        p.idleTick(1000u + t * 16u, aIdle, wIdle, bIdle, qIdle);
      Stage1EagerPose copy(p);
      bReuse = p;
      doNotOptimize(copy);
      doNotOptimize(bReuse);
    }
    {
      ScopedAllocCounter c(afterAllocs, afterBytes);
      Pose p;
      p.setSkeleton(&skel);
      p.setObjectMatrix(obj, true);
      for(uint64_t t = 0; t < 10; ++t) {
        p.update(1000u + t * 16u, true);
        p.updateAim(aIdle);
        p.updateAimWalk(wIdle);
        p.updateBowDraw(bIdle);
        p.updateQuiverHand(qIdle);
        }
      Pose copy(p);
      aReuse = p;
      doNotOptimize(copy);
      doNotOptimize(aReuse);
    }
  }

  std::vector<double> beforeSamples(Rounds), afterSamples(Rounds);

  auto runBefore = [&]() -> double {
    Stage1EagerPose dst;
    dst.setSkeleton(&skel);
    return measureBatchNs(Batch, [&](size_t) {
      Stage1EagerPose p;
      p.setSkeleton(&skel);
      p.setObjectMatrix(obj, true);
      for(uint64_t t = 0; t < 10; ++t)
        p.idleTick(1000u + t * 16u, aIdle, wIdle, bIdle, qIdle);
      Stage1EagerPose copy(p);
      dst = p;
      doNotOptimize(copy);
      doNotOptimize(dst);
      });
    };

  auto runAfter = [&]() -> double {
    Pose dst;
    dst.setSkeleton(&skel);
    return measureBatchNs(Batch, [&](size_t) {
      Pose p;
      p.setSkeleton(&skel);
      p.setObjectMatrix(obj, true);
      for(uint64_t t = 0; t < 10; ++t) {
        p.update(1000u + t * 16u, true);
        p.updateAim(aIdle);
        p.updateAimWalk(wIdle);
        p.updateBowDraw(bIdle);
        p.updateQuiverHand(qIdle);
        }
      Pose copy(p);
      dst = p;
      doNotOptimize(copy);
      doNotOptimize(dst);
      });
    };

  doNotOptimize(runBefore());
  doNotOptimize(runAfter());

  for(size_t r = 0; r < Rounds; ++r) {
    if((r % 2) == 0) {
      afterSamples[r]  = runAfter();
      beforeSamples[r] = runBefore();
      } else {
      beforeSamples[r] = runBefore();
      afterSamples[r]  = runAfter();
      }
    }

  const Stats sb = computeStats(beforeSamples);
  const Stats sa = computeStats(afterSamples);
  std::printf("[bench non_archer %s] (%zu rounds, batch=%zu):\n", label, Rounds, Batch);
  std::printf("  %-22s before p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B) | "
              "after p50=%8.1f ns (p95=%8.1f ns, %llu/%llu B)\n",
              "10tick_idle_and_copy", sb.p50Ns, sb.p95Ns,
              static_cast<unsigned long long>(beforeAllocs), static_cast<unsigned long long>(beforeBytes),
              sa.p50Ns, sa.p95Ns,
              static_cast<unsigned long long>(afterAllocs), static_cast<unsigned long long>(afterBytes));
  }

void benchArcher(const Skeleton& skel, const char* label) {
  constexpr size_t Rounds = 25;
  constexpr size_t Batch  = 32;

  primeSkeletonCaches(&skel);
  const Animation::Sequence reloadSeq = makeReloadSequence(skel, true);
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  Tempest::Matrix4x4 ownHand0, ownHead0;
  computeOwnBases(skel, ownHand0, ownHead0);
  const auto obj    = makeOffset(150.f, 0.f, -90.f, 0.25f);
  const auto aimIn  = makeActiveAimIn();
  const auto drawIn = makeDrawIn(200, 0.85f, true);
  const auto ownIn  = makeReloadIn(0.20f, true, ownHand0, ownHead0);

  // Measure alloc counts for first-aim and steady-state reuse
  uint64_t firstBeforeA = 0, firstBeforeB = 0, firstAfterA = 0, firstAfterB = 0;
  uint64_t steadyBeforeA = 0, steadyBeforeB = 0, steadyAfterA = 0, steadyAfterB = 0;
  {
    Pose pPre, pLazy;
    pPre.setSkeleton(&skel);
    pPre.setObjectMatrix(obj, true);
    forceAllocateIdleArcheryForOracle(pPre);
    pPre.update(1000, true);
    pLazy.setSkeleton(&skel);
    pLazy.setObjectMatrix(obj, true);
    pLazy.update(1000, true);

    {
      ScopedAllocCounter c(firstBeforeA, firstBeforeB);
      pPre.updateAim(aimIn);
      pPre.updateBowDraw(drawIn);
      pPre.update(1016, true);
    }
    {
      ScopedAllocCounter c(firstAfterA, firstAfterB);
      pLazy.updateAim(aimIn);
      pLazy.updateBowDraw(drawIn);
      pLazy.update(1016, true);
    }
    pPre.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1016);
    pLazy.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1016);
    pPre.updateBowDraw(ownIn);
    pLazy.updateBowDraw(ownIn);
    pPre.update(1032, true);
    pLazy.update(1032, true);

    {
      ScopedAllocCounter c(steadyBeforeA, steadyBeforeB);
      for(int k = 0; k < 4; ++k) {
        pPre.updateAim(aimIn);
        pPre.updateBowDraw(drawIn);
        pPre.update(1048u + uint64_t(k) * 32u, true);
        pPre.updateBowDraw(ownIn);
        pPre.update(1064u + uint64_t(k) * 32u, true);
        }
    }
    {
      ScopedAllocCounter c(steadyAfterA, steadyAfterB);
      for(int k = 0; k < 4; ++k) {
        pLazy.updateAim(aimIn);
        pLazy.updateBowDraw(drawIn);
        pLazy.update(1048u + uint64_t(k) * 32u, true);
        pLazy.updateBowDraw(ownIn);
        pLazy.update(1064u + uint64_t(k) * 32u, true);
        }
    }
  }

  std::vector<double> firstBefore(Rounds), firstAfter(Rounds);
  std::vector<double> steadyBefore(Rounds), steadyAfter(Rounds);

  std::vector<Pose> poolBefore(Batch), poolAfter(Batch);
  auto resetFirstPools = [&]() {
    for(size_t i = 0; i < Batch; ++i) {
      poolBefore[i].setSkeleton(nullptr);
      poolBefore[i].setSkeleton(&skel);
      poolBefore[i].setObjectMatrix(obj, true);
      forceAllocateIdleArcheryForOracle(poolBefore[i]);
      poolBefore[i].update(1000, true);

      poolAfter[i].setSkeleton(nullptr);
      poolAfter[i].setSkeleton(&skel);
      poolAfter[i].setObjectMatrix(obj, true);
      poolAfter[i].update(1000, true);
      }
    };

  auto runFirstBefore = [&]() -> double {
    return measureBatchNs(Batch, [&](size_t i) {
      poolBefore[i].updateAim(aimIn);
      poolBefore[i].updateBowDraw(drawIn);
      poolBefore[i].update(1016, true);
      doNotOptimize(poolBefore[i]);
      });
    };

  auto runFirstAfter = [&]() -> double {
    return measureBatchNs(Batch, [&](size_t i) {
      poolAfter[i].updateAim(aimIn);
      poolAfter[i].updateBowDraw(drawIn);
      poolAfter[i].update(1016, true);
      doNotOptimize(poolAfter[i]);
      });
    };

  Pose pSteadyBefore, pSteadyAfter;
  pSteadyBefore.setSkeleton(&skel);
  pSteadyBefore.setObjectMatrix(obj, true);
  forceAllocateIdleArcheryForOracle(pSteadyBefore);
  pSteadyBefore.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1000);
  pSteadyBefore.updateAim(aimIn);
  pSteadyBefore.updateBowDraw(drawIn);
  pSteadyBefore.update(1016, true);
  pSteadyBefore.updateBowDraw(ownIn);
  pSteadyBefore.update(1032, true);

  pSteadyAfter.setSkeleton(&skel);
  pSteadyAfter.setObjectMatrix(obj, true);
  pSteadyAfter.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1000);
  pSteadyAfter.updateAim(aimIn);
  pSteadyAfter.updateBowDraw(drawIn);
  pSteadyAfter.update(1016, true);
  pSteadyAfter.updateBowDraw(ownIn);
  pSteadyAfter.update(1032, true);

  auto runSteadyBefore = [&]() -> double {
    return measureBatchNs(Batch, [&](size_t i) {
      const uint64_t t = 1100u + uint64_t(i) * 16u;
      pSteadyBefore.updateAim(aimIn);
      pSteadyBefore.updateBowDraw(drawIn);
      pSteadyBefore.update(t, true);
      pSteadyBefore.updateBowDraw(ownIn);
      pSteadyBefore.update(t + 8u, true);
      doNotOptimize(pSteadyBefore);
      });
    };

  auto runSteadyAfter = [&]() -> double {
    return measureBatchNs(Batch, [&](size_t i) {
      const uint64_t t = 1100u + uint64_t(i) * 16u;
      pSteadyAfter.updateAim(aimIn);
      pSteadyAfter.updateBowDraw(drawIn);
      pSteadyAfter.update(t, true);
      pSteadyAfter.updateBowDraw(ownIn);
      pSteadyAfter.update(t + 8u, true);
      doNotOptimize(pSteadyAfter);
      });
    };

  resetFirstPools();
  doNotOptimize(runFirstBefore());
  doNotOptimize(runFirstAfter());
  doNotOptimize(runSteadyBefore());
  doNotOptimize(runSteadyAfter());

  for(size_t r = 0; r < Rounds; ++r) {
    resetFirstPools();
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

  std::printf("[bench archer %s] (%zu rounds, batch=%zu):\n", label, Rounds, Batch);
  printRow("first_aim_and_draw",   firstBefore,  firstAfter,  firstBeforeA,  firstBeforeB,  firstAfterA,  firstAfterB);
  printRow("steady_aim_draw_rel",  steadyBefore, steadyAfter, steadyBeforeA, steadyBeforeB, steadyAfterA, steadyAfterB);
  }

void testPairedBeforeAfterBenchmark() {
  const Skeleton skel45      = makeHumanoidSkeleton(45, "LAZY_BENCH_45.MDS", false);
  const Skeleton skel65      = makeHumanoidSkeleton(65, "LAZY_BENCH_65.MDS", true);
  const Skeleton skelMonster = makeMonsterSkeleton("LAZY_BENCH_MON.MDS");

  benchNonArcher(skel45, "humanoid_45");
  benchNonArcher(skel65, "humanoid_65");
  benchNonArcher(skelMonster, "monster_quadruped");

  benchArcher(skel45, "humanoid_45");
  benchArcher(skel65, "humanoid_65");

  std::printf("Scope note: metrics apply strictly to Pose::ArcheryIkState lazy allocation, Pose footprint, "
              "and isolated non-archer/archer Pose microbenchmarks on synthetic rigs; do not extrapolate to "
              "full-game FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  const EnableArcheryGuard enableGuard;
  testLayoutAndFootprint();
  testNonArcherZeroAllocInvariants();
  testArcherFirstUseAndReuse();
  testLifecycleRebindCopySaveAndParity();
  testPairedBeforeAfterBenchmark();
  std::printf("Pose lazy archery IK contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
