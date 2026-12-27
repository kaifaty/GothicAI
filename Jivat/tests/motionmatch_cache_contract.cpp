#include "asset/modeltypes.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/skeletonprofile.h"
#include "graphics/mesh/xsoma_pose.h"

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
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#include <process.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static_assert(sizeof(MotionMatcher) <= 96,
              "MotionMatcher instance footprint must be <= 96 bytes (expected 72 B on 64-bit)");
static_assert(sizeof(MotionMatchBank::SkeletonMap) <= 128,
              "MotionMatchBank::SkeletonMap footprint must be <= 128 bytes (expected 88 B on 64-bit)");
static_assert(std::is_copy_constructible_v<MotionMatcher> && std::is_copy_assignable_v<MotionMatcher>,
              "MotionMatcher must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<MotionMatcher> &&
                std::is_nothrow_move_assignable_v<MotionMatcher>,
              "MotionMatcher must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<MotionMatchBank> && std::is_copy_assignable_v<MotionMatchBank>,
              "MotionMatchBank must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<MotionMatchBank> &&
                std::is_nothrow_move_assignable_v<MotionMatchBank>,
              "MotionMatchBank must support nothrow move semantics");

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN 1
#endif
#if !defined(GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN)
#  define GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN == 0);

#if !GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN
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

#if !GOTHIC_MOTIONMATCH_CACHE_HAS_ASAN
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
  std::fprintf(stderr, "FAIL: [motionmatch-cache-contract] %s\n", message);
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

bool floatBitsEqual(float a, float b) noexcept {
  uint32_t ua = 0, ub = 0;
  std::memcpy(&ua, &a, sizeof(ua));
  std::memcpy(&ub, &b, sizeof(ub));
  return ua == ub;
  }

bool vec3BitsEqual(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) && floatBitsEqual(a.z, b.z);
  }

bool sampleBitsEqual(const asset::AnimationSample& a, const asset::AnimationSample& b) noexcept {
  return floatBitsEqual(a.position.x, b.position.x) &&
         floatBitsEqual(a.position.y, b.position.y) &&
         floatBitsEqual(a.position.z, b.position.z) &&
         floatBitsEqual(a.rotation.w, b.rotation.w) &&
         floatBitsEqual(a.rotation.x, b.rotation.x) &&
         floatBitsEqual(a.rotation.y, b.rotation.y) &&
         floatBitsEqual(a.rotation.z, b.rotation.z);
  }

bool mat4BitsEqual(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) noexcept {
  const float* pa = a.data();
  const float* pb = b.data();
  for(int i = 0; i < 16; ++i) {
    if(!floatBitsEqual(pa[i], pb[i]))
      return false;
    }
  return true;
  }

bool contactsEqual(const MotionMatchBank::FootContacts& a, const MotionMatchBank::FootContacts& b) noexcept {
  return a.leftHeel == b.leftHeel && a.leftToe == b.leftToe &&
         a.rightHeel == b.rightHeel && a.rightToe == b.rightToe;
  }

class TempDirGuard final {
  public:
    TempDirGuard() {
      std::error_code ec;
      const auto base = std::filesystem::temp_directory_path(ec);
      require(!ec && !base.empty(), "temp_directory_path must succeed");
#if defined(_WIN32)
      const auto now = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
      path_ = base / ("gothic-mm-cache-" + std::to_string(now) + "-" + std::to_string(_getpid()));
      require(std::filesystem::create_directories(path_, ec) && !ec, "create private temp dir");
      std::filesystem::permissions(
        path_,
        std::filesystem::perms::owner_all,
        std::filesystem::perm_options::replace,
        ec);
#else
      std::string tmpl = (base / "gothic-mm-cache-XXXXXX").string();
      char* created = ::mkdtemp(tmpl.data());
      require(created != nullptr, "mkdtemp must succeed");
      ::chmod(created, mode_t(0700));
      path_ = created;
#endif
      }

    ~TempDirGuard() {
      std::error_code ec;
      if(!path_.empty())
        std::filesystem::remove_all(path_, ec);
      }

    TempDirGuard(const TempDirGuard&)            = delete;
    TempDirGuard& operator=(const TempDirGuard&) = delete;

    const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
  };

Tempest::Matrix4x4 makeIdentityMat() {
  Tempest::Matrix4x4 m;
  m.identity();
  return m;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4 out;
  for(unsigned c = 0; c < 4; ++c) {
    out[c].x = m.at(int(c), 0);
    out[c].y = m.at(int(c), 1);
    out[c].z = m.at(int(c), 2);
    out[c].w = m.at(int(c), 3);
    }
  return out;
  }

// ============================================================================
// Synthetic X-SOMA / HUMANS hierarchies, RenderRig & .parkourclips generators
// ============================================================================

asset::ModelHierarchy buildXSomaHierarchy() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz,
                 float rxDeg = 0.f, float ryDeg = 0.f) -> int16_t {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(tx, ty, tz);
    if(rxDeg != 0.f)
      m.rotateOX(rxDeg);
    if(ryDeg != 0.f)
      m.rotateOY(ryDeg);
    n.transform = toAssetMat4(m);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root  = add("Root", -1, -7.38f, 0.f, 5.79f);
  const int16_t hips  = add("Hips", root, 0.f, 106.92f, -5.15f);
  const int16_t s1    = add("Spine1", hips, 0.f, 5.63f, 0.f, 2.f, 0.f);
  const int16_t s2    = add("Spine2", s1, 0.f, 7.78f, 0.f, -1.5f, 0.f);
  const int16_t chest = add("Chest", s2, 0.f, 7.97f, 0.f);
  const int16_t neck1 = add("Neck1", chest, 0.f, 28.36f, 0.f);
  add("Neck2", neck1, 0.f, 8.39f, 0.f);
  const int16_t head  = add("Head", neck1, 0.f, 15.54f, 0.f);
  add("HeadEnd", head, 0.f, 17.35f, 0.f);
  add("Jaw", head, 0.f, 3.25f, 0.f);
  add("LeftEye", head, -3.49f, 8.58f, 4.65f);
  add("RightEye", head, 3.49f, 8.58f, 4.65f);

  auto addArm = [&](const char* side, float sgn) {
    const int16_t sh = add((std::string(side) + "Shoulder").c_str(), chest, sgn * 5.f, 25.f, 0.f);
    const int16_t ar = add((std::string(side) + "Arm").c_str(), sh, sgn * 17.5f, 0.f, 0.f, 0.f, sgn * 3.f);
    const int16_t fa = add((std::string(side) + "ForeArm").c_str(), ar, sgn * 28.5f, 0.f, 0.f, 4.f, 0.f);
    const int16_t ha = add((std::string(side) + "Hand").c_str(), fa, sgn * 26.8f, 0.f, 0.f);

    const int16_t t1 = add((std::string(side) + "HandThumb1").c_str(), ha, sgn * 2.f, 0.f, 2.f);
    const int16_t t2 = add((std::string(side) + "HandThumb2").c_str(), t1, sgn * 4.f, 0.f, 0.f);
    const int16_t t3 = add((std::string(side) + "HandThumb3").c_str(), t2, sgn * 3.f, 0.f, 0.f);
    add((std::string(side) + "HandThumbEnd").c_str(), t3, sgn * 3.f, 0.f, 0.f);

    for(const char* fn : {"Index", "Middle", "Ring", "Pinky"}) {
      int16_t p = ha;
      for(int k = 1; k <= 4; ++k)
        p = add((std::string(side) + "Hand" + fn + std::to_string(k)).c_str(), p, sgn * 3.f, 0.f, 0.f);
      add((std::string(side) + "Hand" + fn + "End").c_str(), p, sgn * 2.f, 0.f, 0.f);
      }

    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ForeArmTwist" + std::to_string(k)).c_str(), fa, sgn * float(k) * 5.f, 0.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ArmTwist" + std::to_string(k)).c_str(), ar, sgn * float(k) * 5.f, 0.f, 0.f);
    };
  addArm("Left", -1.f);
  addArm("Right", 1.f);

  auto addLeg = [&](const char* side, float sgn) {
    const int16_t lg = add((std::string(side) + "Leg").c_str(), hips, sgn * 11.2f, -8.9f, 0.f, -2.f, 0.f);
    const int16_t sh = add((std::string(side) + "Shin").c_str(), lg, 0.f, -46.5f, 0.f, 4.f, 0.f);
    const int16_t ft = add((std::string(side) + "Foot").c_str(), sh, 0.f, -45.1f, 0.f);
    const int16_t tb = add((std::string(side) + "ToeBase").c_str(), ft, 0.f, -5.4f, 13.4f);
    add((std::string(side) + "ToeEnd").c_str(), tb, 0.f, 0.f, 7.0f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ShinTwist" + std::to_string(k)).c_str(), sh, 0.f, -float(k) * 9.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "LegTwist" + std::to_string(k)).c_str(), lg, 0.f, -float(k) * 9.f, 0.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);

  require(h.nodes.size() == 110, "synthetic X-SOMA hierarchy has exact 110 nodes");
  return h;
  }

asset::ModelHierarchy buildSyntheticHumansHierarchy() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(tx, ty, tz);
    n.transform = toAssetMat4(m);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root = add("BIP01", -1, 0.f, 0.f, 0.f);
  const int16_t pelv = add("BIP01 PELVIS", root, 0.f, 100.f, 0.f);
  const int16_t sp0  = add("BIP01 SPINE", pelv, 0.f, 10.f, 0.f);
  const int16_t sp1  = add("BIP01 SPINE1", sp0, 0.f, 10.f, 0.f);
  const int16_t sp2  = add("BIP01 SPINE2", sp1, 0.f, 12.f, 0.f);
  const int16_t neck = add("BIP01 NECK", sp2, 0.f, 24.f, 0.f);
  add("BIP01 HEAD", neck, 0.f, 15.f, 0.f);

  auto addSideArm = [&](char side, float sgn) {
    const std::string pfx = std::string("BIP01 ") + side + " ";
    const int16_t cl = add((pfx + "CLAVICLE").c_str(), sp2, sgn * 5.f, 22.f, 0.f);
    const int16_t ua = add((pfx + "UPPERARM").c_str(), cl, sgn * 16.f, 0.f, 0.f);
    const int16_t fa = add((pfx + "FOREARM").c_str(), ua, sgn * 28.f, 0.f, 0.f);
    const int16_t ha = add((pfx + "HAND").c_str(), fa, sgn * 26.f, 0.f, 0.f);
    add((pfx + "FINGER0").c_str(), ha, sgn * 6.f, 0.f, 0.f);
    };
  addSideArm('L', -1.f);
  addSideArm('R', 1.f);

  auto addSideLeg = [&](char side, float sgn) {
    const std::string pfx = std::string("BIP01 ") + side + " ";
    const int16_t th = add((pfx + "THIGH").c_str(), pelv, sgn * 11.f, -8.f, 0.f);
    const int16_t cf = add((pfx + "CALF").c_str(), th, 0.f, -46.f, 0.f);
    const int16_t ft = add((pfx + "FOOT").c_str(), cf, 0.f, -45.f, 0.f);
    add((pfx + "TOE0").c_str(), ft, 0.f, -4.f, 13.f);
    };
  addSideLeg('L', -1.f);
  addSideLeg('R', 1.f);

  add("ZS_RIGHTHAND", int16_t(14), 0.f, -2.f, 0.f);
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

  auto addTwist = [&](const char* twBone, const char* ofBone, const char* againstBone,
                      const char* axisBone, float share) {
    RenderRigSpec::Twist t;
    t.bone    = twBone;
    t.of      = ofBone;
    t.against = againstBone;
    t.axis    = axisBone;
    t.share   = share;
    spec.twists.push_back(std::move(t));
    };
  addTwist("LeftForeArmTwist1",  "LeftHand",  "LeftForeArm",  "LeftHand",  0.25f);
  addTwist("LeftForeArmTwist2",  "LeftHand",  "LeftForeArm",  "LeftHand",  0.50f);
  addTwist("RightForeArmTwist1", "RightHand", "RightForeArm", "RightHand", 0.25f);
  return spec;
  }

std::vector<std::string> canonicalXSomaJoints65() {
  return {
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
  }

struct SyntheticClipSpec final {
  std::string name;
  uint32_t    frameCount = 24;
  uint32_t    flags      = MotionMatchBank::Loop | MotionMatchBank::Walk;
  float       velZ       = 145.f;
  float       yawRate    = 0.f;
  };

void writeSyntheticBank(const std::filesystem::path& outPath,
                        const std::vector<std::string>& boneNames,
                        const std::vector<SyntheticClipSpec>& clipSpecs,
                        float phaseSeed) {
  require(boneNames.size() >= MotionMatchBank::MinJoints, "synthetic bank requires >= MinJoints");
  require(!clipSpecs.empty(), "synthetic bank requires >= 1 clip");

  size_t numFrames = 0;
  for(const auto& cs : clipSpecs)
    numFrames += size_t(cs.frameCount);

  const size_t J         = boneNames.size();
  const size_t C         = clipSpecs.size();
  const size_t D         = MotionMatchBank::FeatDim;
  const size_t numBlocks = (numFrames + MotionMatchBank::BlockSize - 1) / MotionMatchBank::BlockSize;

  std::vector<float> metaFps    = {60.f};
  std::vector<float> clipRanges(C * 2, 0.f);
  std::vector<float> clipFlags(C, 0.f);
  std::vector<float> rd(numFrames * 4, 0.f);
  std::vector<float> hips(numFrames * 3, 0.f);
  std::vector<float> quats(numFrames * J * 4, 0.f);
  std::vector<float> contacts(numFrames * 4, 0.f);
  std::vector<float> feats(numFrames * D, 0.f);
  std::vector<float> fmean(D, 0.f);
  std::vector<float> fstd(D, 1.f);
  std::vector<float> bmin(numBlocks * D, std::numeric_limits<float>::max());
  std::vector<float> bmax(numBlocks * D, std::numeric_limits<float>::lowest());

  size_t cursor = 0;
  for(size_t c = 0; c < C; ++c) {
    const auto& cs = clipSpecs[c];
    clipRanges[c * 2 + 0] = float(cursor);
    clipRanges[c * 2 + 1] = float(cs.frameCount);
    clipFlags[c]          = float(cs.flags);

    for(uint32_t lf = 0; lf < cs.frameCount; ++lf) {
      const size_t f     = cursor + size_t(lf);
      const float  phase = phaseSeed + float(f) * 0.17f + float(c) * 1.13f;

      rd[f * 4 + 0] = std::sin(phase) * 0.25f;
      rd[f * 4 + 1] = 0.f;
      rd[f * 4 + 2] = cs.velZ / 60.f;
      rd[f * 4 + 3] = cs.yawRate / 60.f;

      hips[f * 3 + 0] = std::sin(phase * 0.5f) * 1.8f;
      hips[f * 3 + 1] = 100.f + std::cos(phase) * 2.5f;
      hips[f * 3 + 2] = std::cos(phase * 0.3f) * 1.1f;

      for(size_t j = 0; j < J; ++j) {
        const float a  = 0.08f * std::sin(phase + float(j) * 0.21f);
        const float ax = std::sin(float(j) * 0.37f);
        const float ay = std::cos(float(j) * 0.53f);
        const float az = std::sin(float(j) * 0.71f + 0.4f);
        const float al = std::sqrt(ax * ax + ay * ay + az * az);
        const float s  = std::sin(a * 0.5f) / std::max(al, 1.e-5f);
        const float w  = std::cos(a * 0.5f);
        const float qx = ax * s;
        const float qy = ay * s;
        const float qz = az * s;
        const float n  = std::sqrt(w * w + qx * qx + qy * qy + qz * qz);
        float*      pq = &quats[(f * J + j) * 4];
        pq[0]          = w / n;
        pq[1]          = qx / n;
        pq[2]          = qy / n;
        pq[3]          = qz / n;
        }

      contacts[f * 4 + 0] = (std::sin(phase) >= 0.f) ? 1.f : 0.f;
      contacts[f * 4 + 1] = (std::sin(phase + 0.4f) >= 0.f) ? 1.f : 0.f;
      contacts[f * 4 + 2] = (std::sin(phase) < 0.f) ? 1.f : 0.f;
      contacts[f * 4 + 3] = (std::sin(phase + 0.4f) < 0.f) ? 1.f : 0.f;

      for(size_t d = 0; d < D; ++d) {
        float v = std::sin(phase + float(d) * 0.25f) * 0.25f;
        if(d == 12)
          v = 0.f;
        else if(d == 13)
          v = cs.velZ * 0.01f;
        else if(d == 14)
          v = cs.yawRate;
        else if(d == 1 || d == 3 || d == 5)
          v = cs.velZ * 0.002f * float((d + 1) / 2);
        feats[f * D + d] = v;
        }
      }
    cursor += size_t(cs.frameCount);
    }

  for(size_t b = 0; b < numBlocks; ++b) {
    const size_t f0 = b * MotionMatchBank::BlockSize;
    const size_t f1 = std::min(numFrames, f0 + MotionMatchBank::BlockSize);
    for(size_t f = f0; f < f1; ++f) {
      for(size_t d = 0; d < D; ++d) {
        const float v = feats[f * D + d];
        bmin[b * D + d] = std::min(bmin[b * D + d], v);
        bmax[b * D + d] = std::max(bmax[b * D + d], v);
        }
      }
    }

  struct TSpec final {
    const char*               name;
    std::vector<size_t>       shape;
    const std::vector<float>* data;
    };
  const std::vector<TSpec> specs = {
    {"meta_fps",       {1},               &metaFps},
    {"clip_ranges",    {C, 2},            &clipRanges},
    {"clip_flags",     {C},               &clipFlags},
    {"root_delta",     {numFrames, 4},    &rd},
    {"hips_local_pos", {numFrames, 3},    &hips},
    {"joint_quats",    {numFrames, J, 4}, &quats},
    {"foot_contacts",  {numFrames, 4},    &contacts},
    {"features",       {numFrames, D},    &feats},
    {"feat_mean",      {D},               &fmean},
    {"feat_std",       {D},               &fstd},
    {"block_min",      {numBlocks, D},    &bmin},
    {"block_max",      {numBlocks, D},    &bmax},
    };

  auto escapeJson = [](const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for(char ch : s) {
      if(ch == '"' || ch == '\\')
        out.push_back('\\');
      out.push_back(ch);
      }
    return out;
    };

  size_t offset = 0;
  std::string hdr = "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"fps\":60.0,"
                    "\"num_clips\":" + std::to_string(C) +
                    ",\"num_frames\":" + std::to_string(numFrames) +
                    ",\"num_joints\":" + std::to_string(J) +
                    ",\"block_size\":16,\"bone_names\":[";
  for(size_t j = 0; j < J; ++j) {
    if(j > 0)
      hdr += ",";
    hdr += "\"" + escapeJson(boneNames[j]) + "\"";
    }
  hdr += "],\"clip_names\":[";
  for(size_t c = 0; c < C; ++c) {
    if(c > 0)
      hdr += ",";
    hdr += "\"" + escapeJson(clipSpecs[c].name) + "\"";
    }
  hdr += "],\"byte_order\":\"little\","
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

  std::ofstream out(outPath, std::ios::binary);
  require(out.is_open(), "open synthetic bank output file");
  out.write(hdr.data(), std::streamsize(hdr.size()));
  for(const auto& sp : specs)
    out.write(reinterpret_cast<const char*>(sp.data->data()),
              std::streamsize(sp.data->size() * sizeof(float)));
  require(out.good(), "write synthetic bank output file");
  }

std::vector<SyntheticClipSpec> defaultClipSpecs() {
  return {
    {"IDLE_STD",    24, MotionMatchBank::Loop | MotionMatchBank::Idle,    0.f,   0.f},
    {"WALK_FWD",    32, MotionMatchBank::Loop | MotionMatchBank::Walk,    145.f, 0.f},
    {"RUN_FWD",     24, MotionMatchBank::Loop | MotionMatchBank::Run,     360.f, 0.f},
    {"RECOVER_FWD", 20, MotionMatchBank::Recover,                         20.f,  0.1f},
    {"T_VAULT_L",   24, MotionMatchBank::Traversal,                       220.f, 0.f},
    };
  }

std::vector<SyntheticClipSpec> altClipSpecs() {
  return {
    {"ALT_IDLE",    20, MotionMatchBank::Loop | MotionMatchBank::Idle,    0.f,   0.f},
    {"ALT_STRIDE",  28, MotionMatchBank::Loop | MotionMatchBank::Walk,    160.f, 0.f},
    {"ALT_SPRINT",  20, MotionMatchBank::Loop | MotionMatchBank::Run,     410.f, 0.f},
    };
  }

// ============================================================================
// Exact pre-change BaselineMotionMatch O(J * N) uncached oracle
// ============================================================================

asset::Quat baselineNormalizeQuat(float w, float x, float y, float z) {
  const float len2 = w * w + x * x + y * y + z * z;
  if(len2 > 1.e-12f) {
    const float inv = 1.f / std::sqrt(len2);
    return asset::Quat(w * inv, x * inv, y * inv, z * inv);
    }
  return asset::Quat(1.f, 0.f, 0.f, 0.f);
  }

asset::AnimationSample baselineSampleFromMatrix(const Tempest::Matrix4x4& m) {
  asset::AnimationSample out;
  out.position = asset::Vec3(m.at(3, 0), m.at(3, 1), m.at(3, 2));
  const auto q = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(m)));
  out.rotation = baselineNormalizeQuat(q.w, q.x, q.y, q.z);
  return out;
  }

struct BaselineMotionMatch final {
  static bool bindSkeleton(const MotionMatchBank& bank, const Skeleton& skel, MotionMatchBank::SkeletonMap& outMap) {
    outMap = MotionMatchBank::SkeletonMap{};
    if(!bank.isLoaded() || skel.nodes.empty())
      return false;

    const size_t hips = skel.findNode("Hips");
    if(hips >= skel.nodes.size())
      return false;

    const auto& boneNames = bank.jointNames();
    outMap.jointToSkelBone.assign(boneNames.size(), -1);
    size_t matched = 0;
    for(size_t j = 0; j < boneNames.size(); ++j) {
      const size_t sb = skel.findNode(boneNames[j]);
      if(sb < skel.nodes.size()) {
        outMap.jointToSkelBone[j] = int32_t(sb);
        ++matched;
        }
      }
    if(matched < MotionMatchBank::MinJoints) {
      outMap = MotionMatchBank::SkeletonMap{};
      return false;
      }

    outMap.numSkelBones  = skel.nodes.size();
    outMap.hipsBone      = hips;
    outMap.leftFootBone  = skel.findNode("LeftFoot");
    outMap.rightFootBone = skel.findNode("RightFoot");
    outMap.bindSamples.resize(outMap.numSkelBones);
    for(size_t b = 0; b < outMap.numSkelBones; ++b)
      outMap.bindSamples[b] = baselineSampleFromMatrix(skel.nodes[b].tr);
    outMap.valid = true;
    return true;
    }
  };

class BaselineInlineMotionMatcher final {
  public:
    bool bind(const MotionMatchBank* bank, const Skeleton& skel) {
      reset();
      bankPtr = nullptr;
      skelMap = MotionMatchBank::SkeletonMap{};
      if(bank == nullptr || !bank->isLoaded())
        return false;
      if(!BaselineMotionMatch::bindSkeleton(*bank, skel, skelMap))
        return false;
      bankPtr = bank;
      return true;
      }

    void reset() {
      curClip         = -1;
      curFrame        = 0;
      curNextFrame    = 0;
      curAlpha        = 0.f;
      curFrameFloat   = 0.f;
      timeSinceSearch = 0.f;
      curContacts     = {};
      }

    bool isBound() const {
      return bankPtr != nullptr && bankPtr->isLoaded() && skelMap.valid;
      }

    const MotionMatchBank::SkeletonMap& skeletonMap() const { return skelMap; }

    size_t retainedHeapBytes() const noexcept {
      return skelMap.memoryBytes() - sizeof(skelMap);
      }

  private:
    const MotionMatchBank*       bankPtr = nullptr;
    MotionMatchBank::SkeletonMap skelMap;
    int32_t                      curClip         = -1;
    uint32_t                     curFrame        = 0;
    uint32_t                     curNextFrame    = 0;
    float                        curAlpha        = 0.f;
    float                        curFrameFloat   = 0.f;
    float                        timeSinceSearch = 0.f;
    double                       lastQueryMicros = 0.0;
    MotionMatchBank::FootContacts curContacts{};
  };

static_assert(sizeof(BaselineInlineMotionMatcher) >= 128,
              "BaselineInlineMotionMatcher mirrors ~136 B pre-change inline layout");

// ============================================================================
// Category 1: Footprint & Copy/Move Traits
// ============================================================================

void testFootprintAndTraits() {
  std::printf("[footprint] sizeof(MotionMatcher)=%zu B (<=96 B, baseline %zu B), sizeof(SkeletonMap)=%zu B (<=128 B)\n",
              sizeof(MotionMatcher), sizeof(BaselineInlineMotionMatcher), sizeof(MotionMatchBank::SkeletonMap));
  std::printf("PASS: footprint_and_traits\n");
  }

// ============================================================================
// Category 2: Zero-Allocation Invariants
// ============================================================================

void testZeroAllocInvariants(const std::filesystem::path& bankPath) {
  MotionMatchBank loadedBank;
  require(loadedBank.load(bankPath), "load synthetic bank for 0-alloc test");

  const auto xHier = buildXSomaHierarchy();
  const Skeleton xSkel(xHier, nullptr, "HUM_RIG_SOMA.MDH");

  // 1) Unloaded bank
  {
    MotionMatchBank unloaded;
    MotionMatchBank::SkeletonMap prePopulated;
    prePopulated.valid = true;
    prePopulated.numSkelBones = 5;
    MotionMatcher matcher;

    uint64_t allocs = 0, bytes = 0;
    std::shared_ptr<const MotionMatchBank::SkeletonMap> sh;
    bool okDirect = true;
    bool okBind   = true;
    {
      ScopedAllocCounter c(allocs, bytes);
      sh       = unloaded.bindSkeletonShared(xSkel);
      okDirect = unloaded.bindSkeleton(xSkel, prePopulated);
      okBind   = matcher.bind(&unloaded, xSkel);
    }
    require(!sh && !okDirect && !okBind && !prePopulated.valid && !matcher.isBound(),
            "unloaded bank must fail all binds and reset outMap");
    require(xSkel.motionMatchMapCache().cachedBytes() == 0,
            "unloaded bank must not touch Skeleton cache");
    if(kCanCountAllocs)
      require(allocs == 0, "unloaded bank bind paths must perform 0 heap allocations");
    }

  // 2) Empty Skeleton
  {
    Skeleton emptySkel(xHier, nullptr, "EMPTY.MDH");
    emptySkel.nodes.clear();
    emptySkel.tr.clear();
    MotionMatchBank::SkeletonMap outMap;
    MotionMatcher matcher;

    uint64_t allocs = 0, bytes = 0;
    std::shared_ptr<const MotionMatchBank::SkeletonMap> sh;
    bool okDirect = true;
    bool okBind   = true;
    {
      ScopedAllocCounter c(allocs, bytes);
      sh       = loadedBank.bindSkeletonShared(emptySkel);
      okDirect = loadedBank.bindSkeleton(emptySkel, outMap);
      okBind   = matcher.bind(&loadedBank, emptySkel);
    }
    require(!sh && !okDirect && !okBind && !outMap.valid && !matcher.isBound(),
            "empty skeleton must fail all binds");
    require(emptySkel.motionMatchMapCache().cachedBytes() == 0,
            "empty skeleton must cache 0 bytes");
    if(kCanCountAllocs)
      require(allocs == 0, "empty skeleton bind paths must perform 0 heap allocations");
    }

  // 3) Missing "Hips" skeleton (N <= 256, >= 60 other matching joints), even on first call
  {
    auto noHipsHier = xHier;
    for(auto& n : noHipsHier.nodes) {
      if(n.name == "Hips")
        n.name = "PelvisAlias";
      }
    const Skeleton noHipsSkel(noHipsHier, nullptr, "NO_HIPS.MDH");
    MotionMatchBank::SkeletonMap outMap;
    MotionMatcher matcher;

    uint64_t allocs = 0, bytes = 0;
    std::shared_ptr<const MotionMatchBank::SkeletonMap> sh;
    bool okDirect = true;
    bool okBind   = true;
    {
      ScopedAllocCounter c(allocs, bytes);
      sh       = loadedBank.bindSkeletonShared(noHipsSkel);
      okDirect = loadedBank.bindSkeleton(noHipsSkel, outMap);
      okBind   = matcher.bind(&loadedBank, noHipsSkel);
    }
    require(!sh && !okDirect && !okBind && !outMap.valid && !matcher.isBound(),
            "missing-Hips skeleton must fail all binds");
    require(noHipsSkel.motionMatchMapCache().cachedBytes() == 0,
            "missing-Hips skeleton must cache 0 bytes");
    if(kCanCountAllocs)
      require(allocs == 0, "missing-Hips skeleton must perform 0 heap allocations even on first call");
    }

  // 4) < MinJoints incompatible skeletons (1-node and 59-matching-nodes with Hips), even on first call
  {
    asset::ModelHierarchy oneHier;
    {
      asset::ModelHierarchyNode n;
      n.name         = "Hips";
      n.parent_index = -1;
      n.transform    = toAssetMat4(makeIdentityMat());
      oneHier.nodes.push_back(n);
    }
    const Skeleton oneSkel(oneHier, nullptr, "ONE_NODE.MDH");

    asset::ModelHierarchy belowMinHier;
    const auto            joints65 = canonicalXSomaJoints65();
    for(size_t i = 0; i < MotionMatchBank::MinJoints - 1; ++i) {
      asset::ModelHierarchyNode n;
      n.name         = joints65[i];
      n.parent_index = (i == 0) ? int16_t(-1) : int16_t(0);
      n.transform    = toAssetMat4(makeIdentityMat());
      belowMinHier.nodes.push_back(std::move(n));
      }
    const Skeleton belowMinSkel(belowMinHier, nullptr, "59_JOINTS.MDH");

    for(const Skeleton* badSkel : {&oneSkel, &belowMinSkel}) {
      MotionMatchBank::SkeletonMap outMap;
      MotionMatcher matcher;
      uint64_t allocs = 0, bytes = 0;
      std::shared_ptr<const MotionMatchBank::SkeletonMap> sh;
      bool okDirect = true;
      bool okBind   = true;
      {
        ScopedAllocCounter c(allocs, bytes);
        sh       = loadedBank.bindSkeletonShared(*badSkel);
        okDirect = loadedBank.bindSkeleton(*badSkel, outMap);
        okBind   = matcher.bind(&loadedBank, *badSkel);
      }
      require(!sh && !okDirect && !okBind && !outMap.valid && !matcher.isBound(),
              "< MinJoints skeleton must fail all binds");
      require(badSkel->motionMatchMapCache().cachedBytes() == 0,
              "< MinJoints skeleton must cache 0 bytes");
      if(kCanCountAllocs)
        require(allocs == 0, "< MinJoints skeleton must perform 0 heap allocations even on first call");
      }
    }

  // 5) Unbound MotionMatcher::skeletonMap() fallback (0 allocs)
  {
    MotionMatcher unbound;
    uint64_t allocs = 0, bytes = 0;
    bool valid = true;
    size_t nBones = 999;
    {
      ScopedAllocCounter c(allocs, bytes);
      const auto& ref = unbound.skeletonMap();
      valid           = ref.valid;
      nBones          = ref.numSkelBones;
      doNotOptimize(ref);
    }
    require(!valid && nBones == 0, "unbound MotionMatcher::skeletonMap() must return empty invalid fallback");
    if(kCanCountAllocs)
      require(allocs == 0, "unbound MotionMatcher::skeletonMap() must perform 0 heap allocations");
    }

  // 6) Warm bindSkeletonShared, warm MotionMatcher::bind, and copy/move 0-alloc invariants
  {
    auto coldPtr = loadedBank.bindSkeletonShared(xSkel);
    require(coldPtr != nullptr && coldPtr->valid, "cold prime must succeed");

    MotionMatcher matcherA;
    MotionMatcher matcherB;
    require(matcherB.bind(&loadedBank, xSkel), "pre-bind matcherB");

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      auto w1 = loadedBank.bindSkeletonShared(xSkel);
      auto w2 = loadedBank.bindSkeletonShared(xSkel);
      require(w1.get() == coldPtr.get() && w2.get() == coldPtr.get(), "warm bindSkeletonShared shares ptr");
      require(matcherA.bind(&loadedBank, xSkel), "warm fresh MotionMatcher::bind");
      require(matcherB.bind(&loadedBank, xSkel), "warm rebind MotionMatcher::bind");
    }
    if(kCanCountAllocs)
      require(allocs == 0, "warm bindSkeletonShared and MotionMatcher::bind must perform 0 heap allocations");

    MotionMatchQuery q;
    q.desiredVelCmS = {0.f, 145.f};
    const auto stepRes = matcherA.step(1.f / 60.f, q, true);
    require(stepRes.valid && matcherA.currentClip() >= 0, "step before copy/move checks");

    MotionMatcher copyTarget;
    MotionMatcher moveAssignTarget;
    {
      ScopedAllocCounter c(allocs, bytes);
      MotionMatcher copyCtor(matcherA);
      copyTarget = matcherA;
      require(copyCtor.isBound() && copyTarget.isBound(), "copied MotionMatchers must stay bound");
      require(&copyCtor.skeletonMap() == coldPtr.get() && &copyTarget.skeletonMap() == coldPtr.get(),
              "copied MotionMatchers must share exact SkeletonMap pointer");

      MotionMatcher moveCtor(std::move(copyCtor));
      require(moveCtor.isBound() && &moveCtor.skeletonMap() == coldPtr.get(),
              "move-constructed MotionMatcher must preserve binding");
      require(!copyCtor.isBound() && copyCtor.bank() == nullptr &&
                copyCtor.currentClip() == -1 && !copyCtor.skeletonMap().valid,
              "moved-from MotionMatcher (move ctor) must be cleanly reset");

      moveAssignTarget = std::move(copyTarget);
      require(moveAssignTarget.isBound() && &moveAssignTarget.skeletonMap() == coldPtr.get(),
              "move-assigned MotionMatcher must preserve binding");
      require(!copyTarget.isBound() && copyTarget.bank() == nullptr &&
                copyTarget.currentClip() == -1 && !copyTarget.skeletonMap().valid,
              "moved-from MotionMatcher (move assign) must be cleanly reset");
    }
    if(kCanCountAllocs)
      require(allocs == 0, "MotionMatcher copy/move ctor & assignment must perform 0 heap allocations");
    }

  std::printf("PASS: zero_alloc_invariants\n");
  }

// ============================================================================
// Category 3: Pointer Sharing & Skeleton::probeCpuBytes() Accounting
// ============================================================================

void testSharingAndProbeCpuBytes(const std::filesystem::path& bankPath) {
  MotionMatchBank bank;
  require(bank.load(bankPath), "load synthetic bank for sharing test");

  const Skeleton skel(buildXSomaHierarchy(), nullptr, "HUM_RIG_SOMA.MDH");
  const size_t baseCpuBytes = skel.probeCpuBytes();
  require(skel.motionMatchMapCache().cachedBytes() == 0,
          "fresh Skeleton motionMatchMapCache must report 0 bytes");

  const auto sharedMap = bank.bindSkeletonShared(skel);
  require(sharedMap != nullptr && sharedMap->valid, "cold bindSkeletonShared must succeed");
  const size_t cacheBytes = skel.motionMatchMapCache().cachedBytes();
  require(cacheBytes >= sharedMap->memoryBytes(),
          "cachedBytes must include SkeletonMap memoryBytes");
  require(skel.probeCpuBytes() == baseCpuBytes + cacheBytes,
          "Skeleton::probeCpuBytes() must increase by exact motionMatchMapCache().cachedBytes()");

  for(const size_t npcCount : {size_t(1000), size_t(10000)}) {
    std::vector<MotionMatcher> matchers(npcCount);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      for(size_t i = 0; i < npcCount; ++i)
        require(matchers[i].bind(&bank, skel), "warm bind in sharing test");
    }
    if(kCanCountAllocs)
      require(allocs == 0, "1k/10k warm MotionMatcher::bind must perform 0 heap allocations");
    for(size_t i = 0; i < npcCount; ++i) {
      require(&matchers[i].skeletonMap() == sharedMap.get(),
              "all 1k/10k MotionMatchers must share exact SkeletonMap pointer");
      }
    require(skel.motionMatchMapCache().cachedBytes() == cacheBytes &&
              skel.probeCpuBytes() == baseCpuBytes + cacheBytes,
            "Skeleton::probeCpuBytes() must remain unchanged across 1k/10k warm binds");
    }

  std::printf("PASS: sharing_and_probe_cpu_bytes\n");
  }

// ============================================================================
// Category 4: ABA-Safety & Skeleton Lifetime / Copy / Move Semantics
// ============================================================================

void testAbaSafetyAndSkeletonLifetime(const std::filesystem::path& bankAPath,
                                     const std::filesystem::path& bankBPath,
                                     const std::filesystem::path& badPath) {
  const auto xHier = buildXSomaHierarchy();
  const auto hHier = buildSyntheticHumansHierarchy();
  const auto rig   = RenderRig::build(buildSyntheticXSomaRigSpec(), xHier, hHier);
  require(rig != nullptr, "build synthetic RenderRig for ABA/lifetime test");
  const Skeleton humansSkel(hHier, nullptr, "HUMANS.MDH");

  // 1) Monotonic non-zero cacheId() across distinct banks, copies, moves, clear(), load()
  {
    MotionMatchBank b1;
    MotionMatchBank b2;
    const uint64_t id1 = b1.cacheId();
    const uint64_t id2 = b2.cacheId();
    require(id1 != 0 && id2 > id1, "default banks must have strictly monotonic non-zero cacheId");

    require(b1.load(bankAPath), "load bank A");
    const uint64_t idLoaded = b1.cacheId();
    require(idLoaded > id2, "load() must bump cacheId");

    require(!b1.load(badPath), "failed load must return false");
    const uint64_t idFailed = b1.cacheId();
    require(!b1.isLoaded() && idFailed > idLoaded, "failed load() must clear and bump cacheId");

    require(b1.load(bankAPath), "reload bank A");
    const uint64_t idReload = b1.cacheId();
    require(idReload > idFailed, "reload must bump cacheId");

    MotionMatchBank bCopyCtor(b1);
    require(bCopyCtor.isLoaded() && bCopyCtor.cacheId() > idReload,
            "copy-constructed bank must get strictly greater cacheId");

    const uint64_t idBeforeCopyAssign = b2.cacheId();
    b2 = b1;
    require(b2.isLoaded() && b2.cacheId() > idBeforeCopyAssign && b2.cacheId() != b1.cacheId(),
            "copy-assigned bank must get fresh cacheId");

    const uint64_t bCopyCtorIdBeforeMove = bCopyCtor.cacheId();
    MotionMatchBank bMovedCtor(std::move(bCopyCtor));
    require(bMovedCtor.isLoaded() && bMovedCtor.cacheId() > bCopyCtorIdBeforeMove,
            "move-constructed bank must get fresh cacheId");
    require(!bCopyCtor.isLoaded() && bCopyCtor.cacheId() > bCopyCtorIdBeforeMove &&
              bCopyCtor.cacheId() != bMovedCtor.cacheId(),
            "moved-from bank must clear and get fresh cacheId");

    const uint64_t idBeforeMoveAssign = b2.cacheId();
    const uint64_t srcIdBeforeMoveAssign = bMovedCtor.cacheId();
    b2 = std::move(bMovedCtor);
    require(b2.isLoaded() && b2.cacheId() > idBeforeMoveAssign && b2.cacheId() > srcIdBeforeMoveAssign,
            "move-assigned bank must get fresh cacheId");
    require(!bMovedCtor.isLoaded() && bMovedCtor.cacheId() != b2.cacheId(),
            "moved-from bank after move assign must clear and have distinct cacheId");

    const uint64_t idBeforeClear = b2.cacheId();
    b2.clear();
    require(!b2.isLoaded() && b2.cacheId() > idBeforeClear, "clear() must bump cacheId");
    }

  // 2) In-place clear() & in-place load(otherBankPath) invalidation + cache miss
  {
    const Skeleton skel(xHier, nullptr, "HUM_RIG_SOMA.MDH");
    MotionMatchBank bank;
    require(bank.load(bankAPath), "load bank A");
    const uint64_t idA  = bank.cacheId();
    const auto     mapA = bank.bindSkeletonShared(skel);
    require(mapA != nullptr && mapA->valid, "bind bank A");

    MotionMatcher mClear;
    MotionMatcher mReload;
    require(mClear.bind(&bank, skel) && mReload.bind(&bank, skel), "bind matchers to bank A");
    MotionMatchQuery q;
    q.desiredVelCmS = {0.f, 145.f};
    require(mClear.step(1.f / 60.f, q, true).valid, "mClear step valid");
    require(mReload.step(1.f / 60.f, q, true).valid, "mReload step valid");
    require(mClear.findClipByName("WALK_FWD") >= 0 && !mClear.findRecoverClips().empty(),
            "queries succeed while bound");

    // In-place clear()
    bank.clear();
    require(!mClear.isBound() && !mReload.isBound(), "clear() invalidates all bound MotionMatchers");
    require(!mClear.step(1.f / 60.f, q, true).valid, "step() after clear() returns invalid");
    require(mClear.findClipByName("WALK_FWD") == -1 && mClear.findRecoverClips().empty(),
            "clip queries after clear() fail cleanly");

    std::vector<asset::AnimationSample> sentinel(skel.nodes.size());
    for(auto& s : sentinel) {
      s.position = asset::Vec3(123.f, 456.f, 789.f);
      s.rotation = asset::Quat(0.f, 1.f, 0.f, 0.f);
      }
    const std::vector<asset::AnimationSample> sentinelRef = sentinel;
    mClear.samplePose(sentinel.data(), sentinel.size());
    for(size_t i = 0; i < sentinel.size(); ++i)
      require(sampleBitsEqual(sentinel[i], sentinelRef[i]), "samplePose after clear() must be a no-op");
    require(!mClear.sampleClipAt(0, 0.5f, sentinel.data(), sentinel.size()),
            "sampleClipAt after clear() must return false");

    // Reload bank A, rebind mReload, then in-place load(bankB)
    require(bank.load(bankAPath), "reload bank A");
    const auto mapA2 = bank.bindSkeletonShared(skel);
    require(mReload.bind(&bank, skel), "rebind mReload to bank A");
    require(mReload.step(1.f / 60.f, q, true).valid, "mReload step valid");
    const uint64_t idA2 = bank.cacheId();

    require(bank.load(bankBPath), "in-place load bank B at same bank address");
    require(bank.cacheId() > idA2 && bank.cacheId() > idA, "in-place load(bankB) bumps cacheId");
    require(!mReload.isBound(), "in-place load(bankB) invalidates mReload bound to prior cacheId");
    require(!mReload.step(1.f / 60.f, q, true).valid, "stale mReload step returns invalid");
    mReload.samplePose(sentinel.data(), sentinel.size());
    for(size_t i = 0; i < sentinel.size(); ++i)
      require(sampleBitsEqual(sentinel[i], sentinelRef[i]), "stale mReload samplePose must be a no-op");
    require(!mReload.sampleClipAt(0, 0.5f, sentinel.data(), sentinel.size()),
            "stale mReload sampleClipAt must return false");

    const auto mapB = bank.bindSkeletonShared(skel);
    require(mapB != nullptr && mapB->valid && mapB.get() != mapA2.get(),
            "in-place load(bankB) must miss stale Skeleton cache and build new SkeletonMap");
    require(mapB->jointToSkelBone != mapA2->jointToSkelBone,
            "new SkeletonMap must reflect bank B's shuffled bone order");

    MotionMatcher mNew;
    require(mNew.bind(&bank, skel) && mNew.isBound() && &mNew.skeletonMap() == mapB.get(),
            "new matcher binds cleanly to reloaded bank B");
    require(mNew.step(1.f / 60.f, q, true).valid, "new matcher steps cleanly on bank B");
    }

  // 3) Placement-new MotionMatchBank reuse at the exact same memory address
  {
    const Skeleton skel(xHier, nullptr, "HUM_ABA_PLACEMENT.MDH");
    alignas(MotionMatchBank) std::byte bankStorage[sizeof(MotionMatchBank)];

    MotionMatchBank* bA = new (bankStorage) MotionMatchBank();
    const void*      addrA = bA;
    const uint64_t   idA   = bA->cacheId();
    require(bA->load(bankAPath), "placement-new bank A load");
    const uint64_t   idALoaded = bA->cacheId();
    const auto       mapA      = bA->bindSkeletonShared(skel);
    require(mapA != nullptr && mapA->valid, "placement-new bank A bind");
    bA->~MotionMatchBank();

    MotionMatchBank* bB = std::launder(new (bankStorage) MotionMatchBank());
    require(static_cast<const void*>(bB) == addrA, "placement-new bank B must occupy exact same address");
    require(bB->cacheId() > idALoaded && bB->cacheId() > idA,
            "placement-new bank B must have strictly greater cacheId");
    require(bB->load(bankBPath), "placement-new bank B load");
    const auto mapB = bB->bindSkeletonShared(skel);
    require(mapB != nullptr && mapB->valid && mapB.get() != mapA.get(),
            "placement-new bank B must NOT hit stale Skeleton cache entry from bank A");
    require(mapB->jointToSkelBone != mapA->jointToSkelBone,
            "placement-new bank B SkeletonMap must reflect bank B joint order");
    bB->~MotionMatchBank();
    }

  // 4) Skeleton copy ctor/assign clear cache; Skeleton move ctor/assign transfer cache
  {
    MotionMatchBank bank;
    require(bank.load(bankAPath), "load bank A for Skeleton copy/move test");

    Skeleton skelSrc(xHier, nullptr, "SKEL_CACHE_SRC.MDH");
    const size_t baseCpuBytes = skelSrc.probeCpuBytes();
    const auto   sharedPtr    = bank.bindSkeletonShared(skelSrc);
    require(sharedPtr != nullptr, "prime skelSrc cache");
    const size_t cacheBytes = skelSrc.motionMatchMapCache().cachedBytes();
    require(cacheBytes > 0 && skelSrc.probeCpuBytes() == baseCpuBytes + cacheBytes,
            "skelSrc probeCpuBytes includes motionMatchMapCache");

    Skeleton skelCopyCtor(skelSrc);
    require(skelCopyCtor.motionMatchMapCache().cachedBytes() == 0,
            "Skeleton copy ctor must clear motionMatchMapCache");
    require(skelCopyCtor.probeCpuBytes() == baseCpuBytes,
            "Skeleton copy ctor probeCpuBytes must equal base");

    Skeleton skelCopyAssign(xHier, nullptr, "SKEL_CACHE_ASSIGN.MDH");
    require(bank.bindSkeletonShared(skelCopyAssign) != nullptr, "prime target before copy assign");
    require(skelCopyAssign.motionMatchMapCache().cachedBytes() > 0, "target primed");
    skelCopyAssign = skelSrc;
    require(skelCopyAssign.motionMatchMapCache().cachedBytes() == 0,
            "Skeleton copy assign must clear motionMatchMapCache");
    require(skelCopyAssign.probeCpuBytes() == baseCpuBytes,
            "Skeleton copy assign probeCpuBytes must equal base");

    Skeleton skelMovedCtor(std::move(skelSrc));
    require(skelMovedCtor.motionMatchMapCache().cachedBytes() == cacheBytes,
            "Skeleton move ctor must transfer motionMatchMapCache bytes");
    require(skelSrc.motionMatchMapCache().cachedBytes() == 0,
            "moved-from Skeleton must have 0 motionMatchMapCache bytes");
    {
      uint64_t allocs = 0, bytes = 0;
      std::shared_ptr<const MotionMatchBank::SkeletonMap> p;
      {
        ScopedAllocCounter c(allocs, bytes);
        p = bank.bindSkeletonShared(skelMovedCtor);
      }
      require(p.get() == sharedPtr.get(), "moved Skeleton must retain exact same SkeletonMap pointer");
      if(kCanCountAllocs)
        require(allocs == 0, "binding moved Skeleton must perform 0 heap allocations");
    }

    Skeleton skelMoveAssign(xHier, nullptr, "SKEL_CACHE_MOVE_ASSIGN.MDH");
    skelMoveAssign = std::move(skelMovedCtor);
    require(skelMoveAssign.motionMatchMapCache().cachedBytes() == cacheBytes,
            "Skeleton move assign must transfer motionMatchMapCache bytes");
    require(skelMovedCtor.motionMatchMapCache().cachedBytes() == 0,
            "moved-from Skeleton after move assign must have 0 bytes");
    require(bank.bindSkeletonShared(skelMoveAssign).get() == sharedPtr.get(),
            "move-assigned Skeleton must retain exact same SkeletonMap pointer");
    }

  // 5) Temporary Skeleton destruction safety (MotionMatcher + XsomaPose remain valid & identical)
  {
    MotionMatchBank bank;
    require(bank.load(bankAPath), "load bank A for temp Skeleton test");

    MotionMatcher surviveMatcher;
    MotionMatcher::StepResult stepBefore;
    std::vector<asset::AnimationSample> poseBefore(rig->skeleton().nodes.size());
    std::vector<asset::AnimationSample> clipBefore(rig->skeleton().nodes.size());
    std::vector<Tempest::Matrix4x4>     bonesBefore(rig->bones());
    std::vector<Tempest::Matrix4x4>     palBefore(rig->bones(), makeIdentityMat());

    Tempest::Matrix4x4 worldPos = makeIdentityMat();
    worldPos.translate(420.f, 15.f, -180.f);
    MotionMatchQuery q;
    q.desiredVelCmS = {0.f, 145.f};
    q.futurePosCm   = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};

    {
      const Skeleton tempSkel(xHier, nullptr, "TEMP_XSOMA.MDH");
      require(surviveMatcher.bind(&bank, tempSkel), "bind MotionMatcher to temporary Skeleton");

      stepBefore = surviveMatcher.step(1.f / 60.f, q, true);
      require(stepBefore.valid, "step on temp Skeleton valid");
      surviveMatcher.samplePose(poseBefore.data(), poseBefore.size());
      require(surviveMatcher.sampleClipAt(stepBefore.clipIndex, 0.35f, clipBefore.data(), clipBefore.size()),
              "sampleClipAt before temp Skeleton destruction");

      XsomaPose xp;
      xp.bind(rig.get(), &humansSkel);
      xp.evaluateMotionMatch(surviveMatcher, stepBefore, 1000, worldPos);
      for(size_t b = 0; b < rig->bones(); ++b)
        bonesBefore[b] = xp.bone(b);
      require(xp.fillRenderPalette(palBefore.data(), palBefore.size(), xp.reachHands()),
              "fillRenderPalette before temp Skeleton destruction");
      } // tempSkel destroyed here

    require(surviveMatcher.isBound(), "MotionMatcher must remain bound after temporary Skeleton destruction");
    surviveMatcher.reset();
    const auto stepAfter = surviveMatcher.step(1.f / 60.f, q, true);
    require(stepAfter.valid && stepAfter.clipIndex == stepBefore.clipIndex &&
              stepAfter.frameIndex == stepBefore.frameIndex &&
              floatBitsEqual(stepAfter.matchCost, stepBefore.matchCost) &&
              vec3BitsEqual(stepAfter.rootDeltaCm, stepBefore.rootDeltaCm) &&
              floatBitsEqual(stepAfter.rootYawDeltaRad, stepBefore.rootYawDeltaRad) &&
              contactsEqual(stepAfter.footContacts, stepBefore.footContacts),
            "step() must remain bitwise identical after temporary Skeleton destruction");

    std::vector<asset::AnimationSample> poseAfter(rig->skeleton().nodes.size());
    std::vector<asset::AnimationSample> clipAfter(rig->skeleton().nodes.size());
    surviveMatcher.samplePose(poseAfter.data(), poseAfter.size());
    require(surviveMatcher.sampleClipAt(stepAfter.clipIndex, 0.35f, clipAfter.data(), clipAfter.size()),
            "sampleClipAt after temp Skeleton destruction");
    for(size_t b = 0; b < poseBefore.size(); ++b) {
      require(sampleBitsEqual(poseAfter[b], poseBefore[b]),
              "samplePose must remain bitwise identical after temporary Skeleton destruction");
      require(sampleBitsEqual(clipAfter[b], clipBefore[b]),
              "sampleClipAt must remain bitwise identical after temporary Skeleton destruction");
      }

    XsomaPose xpAfter;
    xpAfter.bind(rig.get(), &humansSkel);
    xpAfter.evaluateMotionMatch(surviveMatcher, stepAfter, 1000, worldPos);
    for(size_t b = 0; b < rig->bones(); ++b) {
      require(mat4BitsEqual(xpAfter.bone(b), bonesBefore[b]),
              "XsomaPose::bone(i) must remain bitwise identical after temporary Skeleton destruction");
      }
    std::vector<Tempest::Matrix4x4> palAfter(rig->bones(), makeIdentityMat());
    require(xpAfter.fillRenderPalette(palAfter.data(), palAfter.size(), xpAfter.reachHands()),
            "fillRenderPalette after temp Skeleton destruction");
    for(size_t b = 0; b < palAfter.size(); ++b) {
      require(mat4BitsEqual(palAfter[b], palBefore[b]),
              "fillRenderPalette must remain bitwise identical after temporary Skeleton destruction");
      }
    }

  std::printf("PASS: aba_safety_and_skeleton_lifetime\n");
  }

// ============================================================================
// Category 5: Bounded LRU Eviction (MaxEntries = 128) & Hot Hit 0-Alloc
// ============================================================================

void testBoundedLruEviction(const std::filesystem::path& bankAPath) {
  constexpr size_t kExtra = 40;
  constexpr size_t kTotal = Skeleton::MotionMatchMapCache::MaxEntries + kExtra;

  MotionMatchBank protoBank;
  require(protoBank.load(bankAPath), "load prototype bank for LRU test");

  std::vector<MotionMatchBank> banks;
  banks.reserve(kTotal);
  for(size_t i = 0; i < kTotal; ++i)
    banks.push_back(protoBank); // each copy gets a distinct monotonic cacheId()

  const Skeleton skel(buildXSomaHierarchy(), nullptr, "HUM_LRU.MDH");

  const auto hotPtr = banks[0].bindSkeletonShared(skel);
  require(hotPtr != nullptr && hotPtr->valid, "bind hot entry 0");

  for(size_t i = 1; i <= 100; ++i)
    require(banks[i].bindSkeletonShared(skel) != nullptr, "bind cold entries 1..100");

  // Refresh entry 0 so its lastUse is newer than entries 1..100
  require(banks[0].bindSkeletonShared(skel).get() == hotPtr.get(), "refresh hot entry 0");

  for(size_t i = 101; i < kTotal; ++i)
    require(banks[i].bindSkeletonShared(skel) != nullptr, "bind cold entries 101..167");

  const size_t entryCount = skel.motionMatchMapCache().entries.size();
  require(entryCount == Skeleton::MotionMatchMapCache::MaxEntries,
          "motionMatchMapCache entry count must be bounded at MaxEntries (128)");

  const size_t boundedBytes = skel.motionMatchMapCache().cachedBytes();
  require(boundedBytes > 0 && boundedBytes < size_t(2) * 1024 * 1024,
          "motionMatchMapCache().cachedBytes() must stay strictly bounded");

  uint64_t allocs = 0, bytes = 0;
  std::shared_ptr<const MotionMatchBank::SkeletonMap> hotAgain;
  {
    ScopedAllocCounter c(allocs, bytes);
    hotAgain = banks[0].bindSkeletonShared(skel);
  }
  require(hotAgain.get() == hotPtr.get(),
          "hot entry 0 must survive LRU eviction and return exact same SkeletonMap*");
  if(kCanCountAllocs)
    require(allocs == 0, "hot entry 0 re-bind after eviction pressure must perform 0 heap allocations");

  std::printf("PASS: bounded_lru_eviction (entries=%zu, cachedBytes=%zu)\n", entryCount, boundedBytes);
  }

// ============================================================================
// Category 6: 8-Thread Concurrent First Bind Stress
// ============================================================================

void testConcurrentFirstBind(const std::filesystem::path& bankAPath) {
  MotionMatchBank bank;
  require(bank.load(bankAPath), "load bank A for 8-thread concurrent bind");

  const Skeleton freshSkel(buildXSomaHierarchy(), nullptr, "HUM_CONCURRENT.MDH");
  constexpr size_t kThreads = 8;

  struct ThreadOut final {
    const MotionMatchBank::SkeletonMap* mapFromShared = nullptr;
    const MotionMatchBank::SkeletonMap* mapFromBind   = nullptr;
    MotionMatcher::StepResult           stepRes{};
    std::vector<asset::AnimationSample> samples;
    };
  std::array<ThreadOut, kThreads> outs{};

  std::atomic<size_t> ready{0};
  std::atomic<bool>   go{false};

  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for(size_t tid = 0; tid < kThreads; ++tid) {
    threads.emplace_back([&, tid]() {
      ready.fetch_add(1, std::memory_order_acq_rel);
      while(!go.load(std::memory_order_acquire))
        std::this_thread::yield();

      auto sharedMap = bank.bindSkeletonShared(freshSkel);
      MotionMatcher matcher;
      const bool bound = matcher.bind(&bank, freshSkel);
      require(sharedMap != nullptr && bound, "concurrent bind must succeed");

      outs[tid].mapFromShared = sharedMap.get();
      outs[tid].mapFromBind   = &matcher.skeletonMap();

      MotionMatchQuery q;
      q.desiredVelCmS = {0.f, 145.f};
      outs[tid].stepRes = matcher.step(1.f / 60.f, q, true);
      require(outs[tid].stepRes.valid, "concurrent step valid");

      outs[tid].samples.resize(freshSkel.nodes.size());
      matcher.samplePose(outs[tid].samples.data(), outs[tid].samples.size());
      });
    }

  while(ready.load(std::memory_order_acquire) < kThreads)
    std::this_thread::yield();
  go.store(true, std::memory_order_release);

  for(auto& th : threads)
    th.join();

  require(freshSkel.motionMatchMapCache().entries.size() == 1,
          "concurrent first bind must insert exactly 1 cache entry");

  for(size_t tid = 0; tid < kThreads; ++tid) {
    require(outs[tid].mapFromShared != nullptr && outs[tid].mapFromShared == outs[0].mapFromShared,
            "all 8 threads must share exact SkeletonMap* from bindSkeletonShared");
    require(outs[tid].mapFromBind == outs[0].mapFromShared,
            "all 8 threads must share exact SkeletonMap* from MotionMatcher::bind");
    require(outs[tid].stepRes.clipIndex == outs[0].stepRes.clipIndex &&
              outs[tid].stepRes.frameIndex == outs[0].stepRes.frameIndex &&
              floatBitsEqual(outs[tid].stepRes.matchCost, outs[0].stepRes.matchCost) &&
              vec3BitsEqual(outs[tid].stepRes.rootDeltaCm, outs[0].stepRes.rootDeltaCm) &&
              floatBitsEqual(outs[tid].stepRes.rootYawDeltaRad, outs[0].stepRes.rootYawDeltaRad) &&
              contactsEqual(outs[tid].stepRes.footContacts, outs[0].stepRes.footContacts),
            "all 8 threads must produce identical step() results");
    for(size_t b = 0; b < outs[0].samples.size(); ++b) {
      require(sampleBitsEqual(outs[tid].samples[b], outs[0].samples[b]),
              "all 8 threads must produce bitwise identical samplePose() output");
      }
    }

  std::printf("PASS: concurrent_first_bind_8_threads\n");
  }

// ============================================================================
// Category 7: Bit-for-Bit Parity vs BaselineMotionMatch Oracle
// ============================================================================

asset::ModelHierarchy buildShuffledHierarchy(const asset::ModelHierarchy& src, uint32_t seed) {
  const size_t n = src.nodes.size();
  std::vector<size_t> perm(n);
  std::iota(perm.begin(), perm.end(), size_t(0));
  std::mt19937 rng(seed);
  std::shuffle(perm.begin(), perm.end(), rng);

  std::vector<int16_t> invPerm(n, -1);
  for(size_t newIdx = 0; newIdx < n; ++newIdx)
    invPerm[perm[newIdx]] = int16_t(newIdx);

  asset::ModelHierarchy out = src;
  out.nodes.resize(n);
  for(size_t newIdx = 0; newIdx < n; ++newIdx) {
    const size_t oldIdx = perm[newIdx];
    out.nodes[newIdx] = src.nodes[oldIdx];
    const int16_t oldPar = src.nodes[oldIdx].parent_index;
    out.nodes[newIdx].parent_index = (oldPar < 0) ? int16_t(-1) : invPerm[size_t(oldPar)];
    }
  return out;
  }

asset::ModelHierarchy buildDuplicateNameHierarchy(const asset::ModelHierarchy& src) {
  asset::ModelHierarchy out = src;
  for(const char* dupName : {"Hips", "LeftHand", "RightFoot", "Spine2", "Head"}) {
    asset::ModelHierarchyNode n;
    n.name         = dupName;
    n.parent_index = 0;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(12.f, -34.f, 56.f);
    m.rotateOX(25.f);
    n.transform = toAssetMat4(m);
    out.nodes.push_back(std::move(n));
    }
  // Also insert an earlier duplicate at index 1 to ensure lowest-index wins even when non-root
  asset::ModelHierarchyNode earlyDup;
  earlyDup.name         = "LeftHand";
  earlyDup.parent_index = 0;
  Tempest::Matrix4x4 m = makeIdentityMat();
  m.translate(-7.f, 8.f, -9.f);
  m.rotateOY(45.f);
  earlyDup.transform = toAssetMat4(m);
  out.nodes.insert(out.nodes.begin() + 2, std::move(earlyDup));
  for(size_t i = 3; i < out.nodes.size(); ++i) {
    if(out.nodes[i].parent_index >= 2)
      ++out.nodes[i].parent_index;
    }
  return out;
  }

Skeleton buildOver256NodeSkeleton(const asset::ModelHierarchy& base110, size_t targetCount) {
  // Construct a valid <=255-node Skeleton first so Debug assert(nodes.size() <= 255) holds,
  // then append dummy nodes to exercise MotionMatchBank's heap fallback (N > 256).
  Skeleton skel(base110, nullptr, "OVER_256.MDH");
  for(size_t i = skel.nodes.size(); i < targetCount; ++i) {
    Skeleton::Node extra;
    extra.parent = 0;
    extra.tr     = makeIdentityMat();
    extra.tr.translate(float(i), 0.f, 0.f);
    extra.name   = "ExtraBone_" + std::to_string(i);
    skel.nodes.push_back(std::move(extra));
    skel.tr.push_back(makeIdentityMat());
    }
  return skel;
  }

asset::ModelHierarchy buildMissingFeetHierarchy(const asset::ModelHierarchy& src) {
  asset::ModelHierarchy out = src;
  for(auto& n : out.nodes) {
    if(n.name == "LeftFoot" || n.name == "RightFoot")
      n.name += "_Missing";
    }
  return out;
  }

void compareMapsBitwise(const MotionMatchBank::SkeletonMap& expected,
                        const MotionMatchBank::SkeletonMap& actual,
                        const char* label) {
  require(actual.valid == expected.valid, label);
  require(actual.numSkelBones == expected.numSkelBones, "numSkelBones must match baseline");
  require(actual.hipsBone == expected.hipsBone, "hipsBone must match baseline");
  require(actual.leftFootBone == expected.leftFootBone, "leftFootBone must match baseline");
  require(actual.rightFootBone == expected.rightFootBone, "rightFootBone must match baseline");
  require(actual.jointToSkelBone == expected.jointToSkelBone, "jointToSkelBone must match baseline");
  require(actual.bindSamples.size() == expected.bindSamples.size(), "bindSamples size must match baseline");
  for(size_t b = 0; b < expected.bindSamples.size(); ++b) {
    require(sampleBitsEqual(actual.bindSamples[b], expected.bindSamples[b]),
            "bindSamples must be bitwise identical to baseline");
    }
  }

void testBitwiseParityVsBaseline(const std::filesystem::path& tmpDir,
                                 const std::filesystem::path& bankAPath) {
  MotionMatchBank bankA;
  require(bankA.load(bankAPath), "load bank A for parity");

  const auto xHier110      = buildXSomaHierarchy();
  const auto xHierShuffled = buildShuffledHierarchy(xHier110, 42u);
  const auto xHierDup      = buildDuplicateNameHierarchy(xHier110);
  const auto xHierNoFeet   = buildMissingFeetHierarchy(xHier110);

  const Skeleton skelOrdered(xHier110, nullptr, "PAR_ORDERED.MDH");
  const Skeleton skelShuffled(xHierShuffled, nullptr, "PAR_SHUFFLED.MDH");
  const Skeleton skelDup(xHierDup, nullptr, "PAR_DUP.MDH");
  const Skeleton skelOver256 = buildOver256NodeSkeleton(xHier110, 300);
  const Skeleton skelNoFeet(xHierNoFeet, nullptr, "PAR_NO_FEET.MDH");

  require(!skelShuffled.ordered, "shuffled hierarchy must have Skeleton::ordered == false");
  require(skelOver256.nodes.size() == 300, "over-256 hierarchy has 300 nodes");

  struct ParityCase final {
    const char*     name;
    const Skeleton* skel;
    };
  const std::array<ParityCase, 5> cases = {{
    {"ordered_110",  &skelOrdered},
    {"shuffled_110", &skelShuffled},
    {"duplicate",    &skelDup},
    {"over_256",     &skelOver256},
    {"missing_feet", &skelNoFeet},
    }};

  for(const auto& pc : cases) {
    MotionMatchBank::SkeletonMap baseMap;
    require(BaselineMotionMatch::bindSkeleton(bankA, *pc.skel, baseMap), pc.name);

    const auto sharedMap = bankA.bindSkeletonShared(*pc.skel);
    require(sharedMap != nullptr, pc.name);
    compareMapsBitwise(baseMap, *sharedMap, pc.name);

    MotionMatchBank::SkeletonMap directMap;
    require(bankA.bindSkeleton(*pc.skel, directMap), pc.name);
    compareMapsBitwise(baseMap, directMap, pc.name);

    // Compare sampleFramePair & sampleClipAt across baseline vs shared SkeletonMap
    std::vector<asset::AnimationSample> sBase(pc.skel->nodes.size());
    std::vector<asset::AnimationSample> sOpt(pc.skel->nodes.size());
    for(const float alpha : {0.f, 0.37f, 1.f}) {
      bankA.sampleFramePair(baseMap, 1, 3, 4, alpha, sBase.data(), sBase.size());
      bankA.sampleFramePair(*sharedMap, 1, 3, 4, alpha, sOpt.data(), sOpt.size());
      for(size_t b = 0; b < sBase.size(); ++b) {
        require(sampleBitsEqual(sOpt[b], sBase[b]),
                "sampleFramePair with shared SkeletonMap must be bitwise identical to baseline");
        }
      }
    for(const float u : {0.f, 0.42f, 1.f}) {
      require(bankA.sampleClipAt(baseMap, 2, u, sBase.data(), sBase.size()), "baseline sampleClipAt");
      require(bankA.sampleClipAt(*sharedMap, 2, u, sOpt.data(), sOpt.size()), "shared sampleClipAt");
      for(size_t b = 0; b < sBase.size(); ++b) {
        require(sampleBitsEqual(sOpt[b], sBase[b]),
                "sampleClipAt with shared SkeletonMap must be bitwise identical to baseline");
        }
      }
    }

  // Also exercise J > kStackJoints (270 joints > 256) against 300-node skeleton
  {
    std::vector<std::string> joints270 = canonicalXSomaJoints65();
    for(size_t i = joints270.size(); i < 270; ++i)
      joints270.push_back("ExtraBone_" + std::to_string(i));
    const auto bank270Path = tmpDir / "bank_270_joints.parkourclips";
    writeSyntheticBank(bank270Path, joints270, defaultClipSpecs(), 0.7f);

    MotionMatchBank bank270;
    require(bank270.load(bank270Path), "load 270-joint bank");
    MotionMatchBank::SkeletonMap base270;
    require(BaselineMotionMatch::bindSkeleton(bank270, skelOver256, base270), "baseline 270-joint bind");
    const auto shared270 = bank270.bindSkeletonShared(skelOver256);
    require(shared270 != nullptr, "shared 270-joint bind");
    compareMapsBitwise(base270, *shared270, "270_joints_over_256_nodes");
    }

  // Compare MotionMatcher::step() + XsomaPose::evaluateMotionMatch() + fillRenderPalette()
  {
    const auto hHier = buildSyntheticHumansHierarchy();
    const auto rig   = RenderRig::build(buildSyntheticXSomaRigSpec(), xHier110, hHier);
    require(rig != nullptr, "build RenderRig for XsomaPose parity");
    const Skeleton humansSkel(hHier, nullptr, "HUMANS_PAR.MDH");

    MotionMatchBank::SkeletonMap baseRigMap;
    require(BaselineMotionMatch::bindSkeleton(bankA, rig->skeleton(), baseRigMap), "baseline rig bind");

    MotionMatcher matcher;
    require(matcher.bind(&bankA, rig->skeleton()), "shared matcher rig bind");
    compareMapsBitwise(baseRigMap, matcher.skeletonMap(), "rig_skeleton_map_parity");

    XsomaPose xpOpt;
    XsomaPose xpRef;
    XsomaPose xpMirror;
    xpOpt.bind(rig.get(), &humansSkel);
    xpRef.bind(rig.get(), &humansSkel);
    xpMirror.bind(rig.get(), &humansSkel);

    MotionMatcher matcherMirror(matcher);

    Tempest::Matrix4x4 worldPos = makeIdentityMat();
    worldPos.translate(120.f, 0.f, -80.f);

    MotionMatchQuery q;
    q.desiredVelCmS = {0.f, 145.f};
    q.futurePosCm   = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};

    for(int s = 0; s < 6; ++s) {
      const uint64_t tick = uint64_t(1000 + s * 16);
      const auto     r    = matcher.step(1.f / 60.f, q, s == 0);
      const auto     rm   = matcherMirror.step(1.f / 60.f, q, s == 0);
      require(r.valid && rm.valid && r.clipIndex == rm.clipIndex && r.frameIndex == rm.frameIndex &&
                r.switched == rm.switched,
              "parity step valid & deterministic");
      xpOpt.evaluateMotionMatch(matcher, r, tick, worldPos);
      xpMirror.evaluateMotionMatch(matcherMirror, rm, tick, worldPos);

      for(size_t b = 0; b < rig->bones(); ++b) {
        require(mat4BitsEqual(xpOpt.bone(b), xpMirror.bone(b)),
                "XsomaPose::evaluateMotionMatch across copied matcher must be bitwise identical");
        }

      std::vector<asset::AnimationSample> optSamples(rig->bones());
      std::vector<asset::AnimationSample> refSamples(rig->bones());
      matcher.samplePose(optSamples.data(), optSamples.size());
      const auto& c = bankA.clip(size_t(r.clipIndex));
      const uint32_t f0 = r.frameIndex;
      const uint32_t f1 = ((c.flags & MotionMatchBank::Loop) != 0u)
                            ? (f0 + 1) % c.frameCount
                            : std::min(f0 + 1, c.frameCount - 1);
      const float alpha = r.fractionalFrame - float(f0);
      bankA.sampleFramePair(baseRigMap, size_t(r.clipIndex), f0, f1, alpha, refSamples.data(), refSamples.size());
      for(size_t b = 0; b < rig->bones(); ++b) {
        require(sampleBitsEqual(optSamples[b], refSamples[b]),
                "MotionMatcher::samplePose must be bitwise identical to baseline sampleFramePair");
        }
      if(s == 0) {
        // Sync initial switched state (setExternalTarget) before comparing steady evaluateClipSamples ticks
        xpRef = xpOpt;
        } else if(!r.switched) {
        xpRef.evaluateClipSamples(refSamples.data(), refSamples.size(), false, tick, worldPos, r.footContacts);
        for(size_t b = 0; b < rig->bones(); ++b) {
          require(mat4BitsEqual(xpOpt.bone(b), xpRef.bone(b)),
                  "XsomaPose::evaluateMotionMatch bone(i) must match baseline-sampled pose");
          }
        std::vector<Tempest::Matrix4x4> palOpt(rig->bones(), makeIdentityMat());
        std::vector<Tempest::Matrix4x4> palRef(rig->bones(), makeIdentityMat());
        require(xpOpt.fillRenderPalette(palOpt.data(), palOpt.size(), xpOpt.reachHands()), "fillRenderPalette opt");
        require(xpRef.fillRenderPalette(palRef.data(), palRef.size(), xpRef.reachHands()), "fillRenderPalette ref");
        for(size_t b = 0; b < rig->bones(); ++b) {
          require(mat4BitsEqual(palOpt[b], palRef[b]),
                  "XsomaPose::fillRenderPalette must match baseline-sampled pose");
          }
        }
      }
    }

  std::printf("PASS: bitwise_parity_vs_baseline\n");
  }

// ============================================================================
// Category 8: Paired Before/After Microbenchmarks (1k & 10k NPCs)
// ============================================================================

struct BenchStats final {
  double p50Ms = 0.0;
  double p95Ms = 0.0;
  };

BenchStats computeStatsMs(std::vector<double> samplesMs) {
  std::sort(samplesMs.begin(), samplesMs.end());
  const size_t n = samplesMs.size();
  const auto atPct = [&](double p) -> double {
    if(n == 0)
      return 0.0;
    const double idx = p * double(n - 1);
    const size_t lo  = size_t(idx);
    const size_t hi  = std::min(lo + 1, n - 1);
    const double f   = idx - double(lo);
    return samplesMs[lo] * (1.0 - f) + samplesMs[hi] * f;
    };
  return {atPct(0.50), atPct(0.95)};
  }

void runPairedNpcBench(size_t npcCount, const MotionMatchBank& bank) {
  using Clock = std::chrono::steady_clock;
  const size_t rounds = (npcCount <= 1000) ? 9 : 5;

  const auto     xHier   = buildXSomaHierarchy();
  const Skeleton skelTpl(xHier, nullptr, "HUM_BENCH_BASE.MDH");
  const Skeleton warmSkel(xHier, nullptr, "HUM_BENCH_WARM.MDH");
  require(bank.bindSkeletonShared(warmSkel) != nullptr, "prime warmSkel");

  std::vector<BaselineInlineMotionMatcher> baseN(npcCount);
  std::vector<MotionMatcher>               optN(npcCount);
  std::vector<BaselineInlineMotionMatcher> baseCopyDst(npcCount);
  std::vector<MotionMatcher>               optCopyDst(npcCount);

  uint64_t beforeAllocs = 0, beforeBytes = 0;
  uint64_t coldAllocs   = 0, coldBytes   = 0;
  uint64_t warmAllocs   = 0, warmBytes   = 0;
  uint64_t copyBAllocs  = 0, copyBBytes  = 0;
  uint64_t copyAAllocs  = 0, copyABytes  = 0;

  double sink                = 0.0;
  size_t retainedBeforeTotal = 0;
  size_t retainedAfterTotal  = 0;

  auto runBeforeOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(beforeAllocs, beforeBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        require(baseN[i].bind(&bank, skelTpl), "baseline bind");
        sink += double(baseN[i].skeletonMap().hipsBone);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        require(baseN[i].bind(&bank, skelTpl), "baseline bind");
        sink += double(baseN[i].skeletonMap().hipsBone);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runColdAfterOnce = [&](bool countAllocs) -> double {
    Skeleton freshSkel(xHier, nullptr, "HUM_BENCH_COLD.MDH");
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(coldAllocs, coldBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        require(optN[i].bind(&bank, freshSkel), "cold shared bind");
        sink += double(optN[i].skeletonMap().hipsBone);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        require(optN[i].bind(&bank, freshSkel), "cold shared bind");
        sink += double(optN[i].skeletonMap().hipsBone);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    if(countAllocs) {
      retainedAfterTotal = npcCount * sizeof(MotionMatcher) +
                           freshSkel.motionMatchMapCache().cachedBytes();
      }
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runWarmAfterOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(warmAllocs, warmBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        require(optN[i].bind(&bank, warmSkel), "warm shared bind");
        sink += double(optN[i].skeletonMap().hipsBone);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        require(optN[i].bind(&bank, warmSkel), "warm shared bind");
        sink += double(optN[i].skeletonMap().hipsBone);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runCopyBeforeOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(copyBAllocs, copyBBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        baseCopyDst[i] = baseN[i];
        sink += double(baseCopyDst[i].skeletonMap().hipsBone);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        baseCopyDst[i] = baseN[i];
        sink += double(baseCopyDst[i].skeletonMap().hipsBone);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runCopyAfterOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(copyAAllocs, copyABytes);
      for(size_t i = 0; i < npcCount; ++i) {
        optCopyDst[i] = optN[i];
        sink += double(optCopyDst[i].skeletonMap().hipsBone);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        optCopyDst[i] = optN[i];
        sink += double(optCopyDst[i].skeletonMap().hipsBone);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  // Warmup & allocation accounting
  doNotOptimize(runBeforeOnce(true));
  retainedBeforeTotal = npcCount * sizeof(BaselineInlineMotionMatcher);
  for(const auto& b : baseN)
    retainedBeforeTotal += b.retainedHeapBytes();

  doNotOptimize(runColdAfterOnce(true));
  doNotOptimize(runWarmAfterOnce(true));
  doNotOptimize(runCopyBeforeOnce(true));
  doNotOptimize(runCopyAfterOnce(true));

  if(kCanCountAllocs) {
    require(warmAllocs == 0, "warm MotionMatcher::bind benchmark must perform 0 heap allocations");
    require(copyAAllocs == 0, "MotionMatcher copy benchmark must perform 0 heap allocations");
    }

  std::vector<double> tBefore(rounds), tCold(rounds), tWarm(rounds), tCopyB(rounds), tCopyA(rounds);
  for(size_t r = 0; r < rounds; ++r) {
    if((r % 2) == 0) {
      tCold[r]   = runColdAfterOnce(false);
      tBefore[r] = runBeforeOnce(false);
      tWarm[r]   = runWarmAfterOnce(false);
      tCopyA[r]  = runCopyAfterOnce(false);
      tCopyB[r]  = runCopyBeforeOnce(false);
      } else {
      tBefore[r] = runBeforeOnce(false);
      tCold[r]   = runColdAfterOnce(false);
      tWarm[r]   = runWarmAfterOnce(false);
      tCopyB[r]  = runCopyBeforeOnce(false);
      tCopyA[r]  = runCopyAfterOnce(false);
      }
    }

  const BenchStats sbBind = computeStatsMs(tBefore);
  const BenchStats scBind = computeStatsMs(tCold);
  const BenchStats swBind = computeStatsMs(tWarm);
  const BenchStats sbCopy = computeStatsMs(tCopyB);
  const BenchStats saCopy = computeStatsMs(tCopyA);

  const double retainedBeforePerNpc = double(retainedBeforeTotal) / double(npcCount);
  const double retainedAfterPerNpc  = double(retainedAfterTotal) / double(npcCount);

  std::printf("[bench %zu NPCs] (%zu rounds, sink=%.1f):\n", npcCount, rounds, sink);
  std::printf("  bind before      p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B, retained=%.1f B/NPC)\n",
              sbBind.p50Ms, sbBind.p95Ms,
              static_cast<unsigned long long>(beforeAllocs),
              static_cast<unsigned long long>(beforeBytes),
              retainedBeforePerNpc);
  std::printf("  bind after(cold) p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B, retained=%.1f B/NPC)\n",
              scBind.p50Ms, scBind.p95Ms,
              static_cast<unsigned long long>(coldAllocs),
              static_cast<unsigned long long>(coldBytes),
              retainedAfterPerNpc);
  std::printf("  bind after(warm) p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B)\n",
              swBind.p50Ms, swBind.p95Ms,
              static_cast<unsigned long long>(warmAllocs),
              static_cast<unsigned long long>(warmBytes));
  std::printf("  copy before      p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B)\n",
              sbCopy.p50Ms, sbCopy.p95Ms,
              static_cast<unsigned long long>(copyBAllocs),
              static_cast<unsigned long long>(copyBBytes));
  std::printf("  copy after       p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B)\n",
              saCopy.p50Ms, saCopy.p95Ms,
              static_cast<unsigned long long>(copyAAllocs),
              static_cast<unsigned long long>(copyABytes));

  require(retainedAfterPerNpc * 10.0 < retainedBeforePerNpc,
          "retained bytes/NPC must be >10x smaller than baseline");
  }

void testPairedNpcBenchmarks(const std::filesystem::path& bankAPath) {
  MotionMatchBank bank;
  require(bank.load(bankAPath), "load bank A for paired benchmarks");
  runPairedNpcBench(1000, bank);
  runPairedNpcBench(10000, bank);
  std::printf("PASS: paired_npc_benchmarks\n");
  }

} // namespace

int main() {
  TempDirGuard tmpDir;

  const auto bankAPath = tmpDir.path() / "bank_a.parkourclips";
  const auto bankBPath = tmpDir.path() / "bank_b.parkourclips";
  const auto badPath   = tmpDir.path() / "bad.parkourclips";

  const auto jointsA = canonicalXSomaJoints65();
  std::vector<std::string> jointsB = jointsA;
  std::reverse(jointsB.begin(), jointsB.end());

  writeSyntheticBank(bankAPath, jointsA, defaultClipSpecs(), 0.25f);
  writeSyntheticBank(bankBPath, jointsB, altClipSpecs(), 1.50f);
  {
    std::ofstream bad(badPath, std::ios::binary);
    bad << "{\"format\":\"locomatch.v1\",\"meta_magic\":999,\"byte_order\":\"little\","
           "\"offset_origin\":\"first byte after JSON header newline\",\"data_nbytes\":0,\"tensors\":[]}\n";
  }

  testFootprintAndTraits();
  testZeroAllocInvariants(bankAPath);
  testSharingAndProbeCpuBytes(bankAPath);
  testAbaSafetyAndSkeletonLifetime(bankAPath, bankBPath, badPath);
  testBoundedLruEviction(bankAPath);
  testConcurrentFirstBind(bankAPath);
  testBitwiseParityVsBaseline(tmpDir.path(), bankAPath);
  testPairedNpcBenchmarks(bankAPath);

  std::printf("MotionMatchBank::SkeletonMap shared cache contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
