#include "asset/modeltypes.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"
#include "physics/dynamicworld.h"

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
#include <string>
#include <string_view>
#include <thread>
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

struct FootIkRigContract final {
  static const void* rigPtr(const FootIk& f) { return f.rig.get(); }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_FOOTIK_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_FOOTIK_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_FOOTIK_HAS_ASAN 1
#endif
#if !defined(GOTHIC_FOOTIK_HAS_ASAN)
#  define GOTHIC_FOOTIK_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_FOOTIK_HAS_ASAN == 0);

#if !GOTHIC_FOOTIK_HAS_ASAN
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

#if !GOTHIC_FOOTIK_HAS_ASAN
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

// Exact pre-change FootIk layout & setSkeleton() mirror for paired before/after verification.
class BaselineFootIk final {
  public:
    struct Chain final {
      size_t              thigh = size_t(-1);
      size_t              calf  = size_t(-1);
      size_t              foot  = size_t(-1);
      size_t              toe   = size_t(-1);
      std::vector<size_t> thighTree, calfTree, footTree;
      bool                front    = false;
      float               bendSign = 1;

      Tempest::Vec3       animAnkle  = {};
      Tempest::Vec3       animHip    = {};
      Tempest::Vec3       animToe    = {};
      Tempest::Vec3       finalAnkle = {};
      float               groundY    = 0;
      float               plant      = 1;
      float               slack      = 0;
      float               behind     = 0;
      float               reach      = 0;
      Tempest::Vec3       normal     = {0,1,0};
      Tempest::Vec3       heading    = {1,0,0};
      Tempest::Vec3       outDir     = {0,0,0};
      float               outward    = 0;
      float               kneeDev    = 0;
      float               tilt       = 0;
      float               roll       = 0;
      float               yaw        = 0;
      Tempest::Vec3       dbgAnim [4] = {};
      Tempest::Vec3       dbgFinal[4] = {};
      };

    void setSkeleton(const Skeleton* sk) {
      static constexpr float kDefaultMaxSpread = 100.f;
      static constexpr float kQuadHandHeight   = 0.35f;
      static constexpr float kHumanLeg         = 87.f;

      skeleton          = sk;
      valid             = false;
      quadruped         = false;
      numLegs           = 0;
      legMask           = {{0, 0}};
      legMaskSingleWord = false;
      scale             = 1.f;
      forward           = {};
      spread            = kDefaultMaxSpread;
      pelvis            = 0.f;
      crouch            = 0.f;
      chest             = 0.f;
      roll              = 0.f;
      pairWidth[0]      = 0.f;
      pairWidth[1]      = 0.f;
      lastFloor         = 0.f;
      lastDFloor        = 0.f;
      dbgTarget         = 0.f;
      dbgBad            = 0;
      dbgLimit          = 0.f;
      weight            = 0.f;
      logTimer          = 0;
      logTime           = 0;
      for(auto& c : legs)
        c = Chain();
      if(sk == nullptr)
        return;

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
      auto mkChain = [&](size_t l) {
        Chain& c = legs[l];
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
        for(size_t i = 0; i < nodes.size(); ++i) {
          if(isUnder(i, c.thigh))
            c.thighTree.push_back(i);
          if(isUnder(i, c.calf))
            c.calfTree.push_back(i);
          if(isUnder(i, c.foot))
            c.footTree.push_back(i);
          }
        return true;
        };

      if(!mkChain(FootIk::Left) || !mkChain(FootIk::Right))
        return;
      numLegs = 2;
      valid   = true;

      if(mkChain(FootIk::FrontLeft) && mkChain(FootIk::FrontRight) && sk->tr.size() == nodes.size()) {
        const float foot = sk->tr[legs[FootIk::Left].foot].at(3, 1);
        const float hip  = sk->tr[legs[FootIk::Left].thigh].at(3, 1) - foot;
        const float hand = sk->tr[legs[FootIk::FrontLeft].foot].at(3, 1) - foot;
        if(hip > IkMath::Eps && hand < kQuadHandHeight * hip) {
          quadruped = true;
          numLegs   = 4;
          }
        }
      if(!quadruped) {
        legs[FootIk::FrontLeft]  = Chain();
        legs[FootIk::FrontRight] = Chain();
        }

      if(sk->tr.size() == nodes.size()) {
        const float leg = sk->tr[legs[FootIk::Left].thigh].at(3, 1) - sk->tr[legs[FootIk::Left].foot].at(3, 1);
        if(leg > IkMath::Eps)
          scale = std::clamp(leg / kHumanLeg, 0.3f, 3.f);
        for(size_t i = 0; i < numLegs; ++i) {
          const auto& t = sk->tr[legs[i].foot];
          spread = std::max(spread, 2.f * std::sqrt(t.at(3, 0) * t.at(3, 0) + t.at(3, 2) * t.at(3, 2)));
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
        for(size_t i = 0; i < numLegs; ++i) {
          markAncestors(legs[i].thigh);
          markAncestors(legs[i].calf);
          markAncestors(legs[i].foot);
          if(legs[i].toe != size_t(-1))
            markAncestors(legs[i].toe);
          }
        legMask           = mask;
        legMaskSingleWord = (nodes.size() <= 64);
        }
      }

    bool                    isValid() const { return valid; }
    bool                    isQuadruped() const { return valid && quadruped; }
    size_t                  legCount() const { return numLegs; }
    float                   legScale() const { return scale; }
    uint64_t                legAncestorMask() const { return legMaskSingleWord ? legMask[0] : 0; }
    std::array<uint64_t, 2> legAncestorMask128() const { return legMask; }
    bool                    hasLegAncestor(size_t bone) const {
      return bone < 128 && ((legMask[bone >> 6] & (uint64_t(1) << (bone & 63))) != 0);
      }
    const Chain&            chain(size_t i) const { return legs[i]; }

  private:
    [[maybe_unused]] const Skeleton* skeleton = nullptr;
    Chain                            legs[FootIk::MaxLegs];
    size_t                           numLegs    = 0;
    bool                             quadruped  = false;
    float                            scale      = 1.f;
    [[maybe_unused]] Tempest::Vec3   forward    = {};
    [[maybe_unused]] float           spread     = 0.f;
    [[maybe_unused]] float           pelvis     = 0.f;
    [[maybe_unused]] float           crouch     = 0.f;
    [[maybe_unused]] float           chest      = 0.f;
    [[maybe_unused]] float           roll       = 0.f;
    [[maybe_unused]] float           pairWidth[2] = {};
    [[maybe_unused]] float           lastFloor  = 0.f;
    [[maybe_unused]] float           lastDFloor = 0.f;
    [[maybe_unused]] float           dbgTarget  = 0.f;
    [[maybe_unused]] uint32_t        dbgBad     = 0;
    [[maybe_unused]] float           dbgLimit   = 0.f;
    [[maybe_unused]] float           weight     = 0.f;
    bool                             valid      = false;
    [[maybe_unused]] bool            captureAnkles = true;
    std::array<uint64_t, 2>          legMask = {{0, 0}};
    bool                             legMaskSingleWord = false;
    [[maybe_unused]] uint64_t        logTimer   = 0;
    [[maybe_unused]] uint64_t        logTime    = 0;
  };

struct ProbingGuard final {
  bool prev = false;
  explicit ProbingGuard(bool enable) : prev(FootIk::isProbing()) { FootIk::setProbing(enable); }
  ~ProbingGuard() { FootIk::setProbing(prev); }
  ProbingGuard(const ProbingGuard&)            = delete;
  ProbingGuard& operator=(const ProbingGuard&) = delete;
  };

Tempest::Matrix4x4 makeOffset(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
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

bool matrixFinite(const Tempest::Matrix4x4& m) {
  for(size_t i = 0; i < 16; ++i)
    if(!std::isfinite(m.data()[i]))
      return false;
  return true;
  }

bool vec3Exact(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return a.x == b.x && a.y == b.y && a.z == b.z;
  }

bool probesExact(const FootIk::Probe& a, const FootIk::Probe& b) {
  if(a.skeleton != b.skeleton || a.numLegs != b.numLegs || a.badBones != b.badBones ||
     a.valid != b.valid || a.enable != b.enable || a.hardOff != b.hardOff ||
     a.weight != b.weight || a.pelvis != b.pelvis || a.chest != b.chest ||
     a.target != b.target || a.crouch != b.crouch || a.limit != b.limit || a.floorY != b.floorY)
    return false;
  for(size_t i = 0; i < FootIk::MaxLegs; ++i) {
    const auto& la = a.leg[i];
    const auto& lb = b.leg[i];
    for(size_t k = 0; k < 4; ++k) {
      if(!vec3Exact(la.anim[k], lb.anim[k]) || !vec3Exact(la.final[k], lb.final[k]))
        return false;
      }
    if(la.hasCol != lb.hasCol || la.groundY != lb.groundY || !vec3Exact(la.n, lb.n) ||
       la.toeCol != lb.toeCol || la.toeY != lb.toeY || la.smoothY != lb.smoothY ||
       la.plant != lb.plant || la.slack != lb.slack || la.err != lb.err ||
       la.kneeDev != lb.kneeDev || la.tilt != lb.tilt || la.roll != lb.roll ||
       la.yaw != lb.yaw || la.outward != lb.outward)
      return false;
    }
  return true;
  }

Tempest::Vec3 posOf(const Tempest::Matrix4x4& m) {
  return {m.at(3, 0), m.at(3, 1), m.at(3, 2)};
  }

Skeleton makeHumanoidSkeleton(size_t totalBones, std::string_view name,
                              bool withLegs = true, bool withToes = true, float legScaleFactor = 1.f) {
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
  const int16_t pelvis = addNode(root, "BIP01 PELVIS", 0.f, 92.f * legScaleFactor, 0.f);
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

  if(withLegs) {
    auto addLeg = [&](const char* side, float sgn) {
      const std::string pfx = std::string("BIP01 ") + side + " ";
      const std::string aux = std::string("AUX_") + side + "_";
      const int16_t th = addNode(pelvis, (pfx + "THIGH").c_str(), sgn * 10.f, -5.f * legScaleFactor, 0.f);
      (void)addNode(th, (aux + "THIGH_TWIST").c_str(), 0.f, -20.f * legScaleFactor, 0.f);
      const int16_t cf = addNode(th, (pfx + "CALF").c_str(), 0.f, -44.f * legScaleFactor, 4.f * legScaleFactor);
      (void)addNode(cf, (aux + "CALF_GREAVE").c_str(), 0.f, -20.f * legScaleFactor, 0.f);
      const int16_t ft = addNode(cf, (pfx + "FOOT").c_str(), 0.f, -43.f * legScaleFactor, -4.f * legScaleFactor);
      (void)addNode(ft, (aux + "FOOT_SPUR").c_str(), 0.f, 2.f * legScaleFactor, -6.f * legScaleFactor);
      if(withToes)
        (void)addNode(ft, (pfx + "TOE0").c_str(), 0.f, 0.f, 14.f * legScaleFactor);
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

Skeleton makeQuadrupedSkeleton(size_t totalBones, std::string_view name, bool withFrontRight = true) {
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
  if(withFrontRight)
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

// 110-node X-SOMA hierarchy (matches HUM_RIG_SOMA.MDH) with leg bones above index 64.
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

Skeleton makeHumanoidSkeletonWithLateLegs(size_t totalBones, std::string_view name) {
  require(totalBones >= 17, "late-legs humanoid requires at least 17 bones");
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
  const int16_t pelvis = addNode(root, "BIP01 PELVIS", 0.f, 92.f, 0.f);
  const int16_t spine2 = addNode(pelvis, "BIP01 SPINE2", 0.f, 28.f, 0.f);
  while(src.nodes.size() + 14 < totalBones) {
    const std::string extraName = "EXTRA_EARLY_" + std::to_string(src.nodes.size());
    (void)addNode(spine2, extraName.c_str(), 0.f, 1.f, 0.f);
    }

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

  require(src.nodes.size() == totalBones, "late-legs humanoid bone count mismatch");
  src.bbox.min       = {-35.f, 0.f, -35.f};
  src.bbox.max       = { 35.f, 180.f, 35.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

asset::WorldMesh makeFlatFloorMesh() {
  asset::WorldMesh mesh;
  mesh.vertices = {{-4000.f, 0.f, -4000.f}, {-4000.f, 0.f, 4000.f}, {4000.f, 0.f, 4000.f}, {4000.f, 0.f, -4000.f}};
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  mesh.polygons.vertex_indices   = {0, 2, 1, 0, 3, 2};
  mesh.polygons.material_indices = {0, 0};
  return mesh;
  }

void testFootprintAndAllocationSharing() {
  require(sizeof(FootIk) < sizeof(BaselineFootIk),
          "sizeof(FootIk) must be strictly smaller than pre-change BaselineFootIk");
  require(sizeof(BaselineFootIk) - sizeof(FootIk) >= 384,
          "FootIk must shed 12 inline std::vector<size_t> headers plus immutable rig fields");

  const Skeleton skel45  = makeHumanoidSkeleton(45, "FOOTIK_HUM_45.MDS");
  const Skeleton skel110 = makeXSoma110Skeleton("FOOTIK_SOMA_110.MDH");
  const Skeleton skelQ   = makeQuadrupedSkeleton(42, "FOOTIK_QUAD_42.MDS");
  const Skeleton skelBad = makeHumanoidSkeleton(24, "FOOTIK_NOLEGS.MDS", false, false);

  require(skel45.footIkRigCache().cachedBytes() == 0, "fresh humanoid Skeleton must start with 0 cached FootIk bytes");
  require(skel110.footIkRigCache().cachedBytes() == 0, "fresh 110-bone Skeleton must start with 0 cached FootIk bytes");
  require(skelQ.footIkRigCache().cachedBytes() == 0, "fresh quadruped Skeleton must start with 0 cached FootIk bytes");
  require(skelBad.footIkRigCache().cachedBytes() == 0, "fresh incompatible Skeleton must start with 0 cached FootIk bytes");

  const size_t baseCpu45   = skel45.probeCpuBytes();
  const size_t baseCpuQuad = skelQ.probeCpuBytes();

  // Unbound defaults
  FootIk fUnbound;
  require(!fUnbound.isValid() && !fUnbound.isQuadruped() && FootIkRigContract::rigPtr(fUnbound) == nullptr,
          "default FootIk must be unbound and invalid");
  require(fUnbound.legScale() == 1.f, "unbound FootIk::legScale() must return 1.f");
  require(fUnbound.legAncestorMask() == 0ull, "unbound FootIk::legAncestorMask() must return 0");
  require(fUnbound.legAncestorMask128() == (std::array<uint64_t, 2>{{0ull, 0ull}}),
          "unbound FootIk::legAncestorMask128() must return {0,0}");
  require(!fUnbound.hasLegAncestor(0) && !fUnbound.hasLegAncestor(128),
          "unbound FootIk::hasLegAncestor() must return false");

  // Cold first bind on humanoid (45 bones)
  FootIk fHum1;
  uint64_t coldHumAllocs = 0, coldHumBytes = 0;
  {
    ScopedAllocCounter counter(coldHumAllocs, coldHumBytes);
    fHum1.setSkeleton(&skel45);
  }
  require(fHum1.isValid() && !fHum1.isQuadruped() && FootIkRigContract::rigPtr(fHum1) != nullptr,
          "45-bone humanoid must build valid non-quadruped FootIk::Rig");
  const size_t rigBytes45 = skel45.footIkRigCache().cachedBytes();
  require(rigBytes45 > 0 && rigBytes45 < 2048, "compact FootIk::Rig for 45 bones must stay < 2 KiB");
  require(skel45.probeCpuBytes() == baseCpu45 + rigBytes45,
          "Skeleton::probeCpuBytes() must account for footIkRigCache().cachedBytes()");

  // Warm bind on humanoid (FootIk + Pose) -> 0 heap allocations, exact Rig* sharing
  FootIk fHum2;
  uint64_t warmHumAllocs = 0, warmHumBytes = 0;
  {
    ScopedAllocCounter counter(warmHumAllocs, warmHumBytes);
    fHum2.setSkeleton(&skel45);
  }
  if(kCanCountAllocs) {
    require(warmHumAllocs == 0 && warmHumBytes == 0,
            "warm FootIk::setSkeleton on cached humanoid must perform 0 heap allocations");
    }
  require(FootIkRigContract::rigPtr(fHum2) == FootIkRigContract::rigPtr(fHum1),
          "second FootIk bound to same humanoid Skeleton must share exact Rig pointer");
  require(skel45.footIkRigCache().cachedBytes() == rigBytes45,
          "repeated humanoid binds must not grow cached Rig memory");

  Pose pHum1, pHum2;
  pHum1.setSkeleton(&skel45);
  pHum2.setSkeleton(&skel45);
  require(pHum1.isFootIkValid() && !pHum1.hasGroundIkAllocated() &&
          pHum2.isFootIkValid() && !pHum2.hasGroundIkAllocated(),
          "idle Pose must validate FootIk without allocating GroundIkState");
  require(FootIkRigContract::rigPtr(pHum1.ensureFootIk()) == FootIkRigContract::rigPtr(fHum1) &&
          FootIkRigContract::rigPtr(pHum2.ensureFootIk()) == FootIkRigContract::rigPtr(fHum1),
          "activated Pose::footIk() must share Skeleton's cached FootIk::Rig across instances");

  // Cold & warm quadruped bind
  FootIk fQuad1, fQuad2;
  uint64_t coldQuadAllocs = 0, coldQuadBytes = 0;
  {
    ScopedAllocCounter counter(coldQuadAllocs, coldQuadBytes);
    fQuad1.setSkeleton(&skelQ);
  }
  require(fQuad1.isValid() && fQuad1.isQuadruped() && FootIkRigContract::rigPtr(fQuad1) != nullptr,
          "42-bone quadruped must build valid quadruped FootIk::Rig");
  const size_t rigBytesQuad = skelQ.footIkRigCache().cachedBytes();
  require(rigBytesQuad > 0 && rigBytesQuad < 2048, "compact quadruped FootIk::Rig must stay < 2 KiB");
  require(skelQ.probeCpuBytes() == baseCpuQuad + rigBytesQuad,
          "quadruped Skeleton::probeCpuBytes() must account for footIkRigCache().cachedBytes()");

  uint64_t warmQuadAllocs = 0, warmQuadBytes = 0;
  {
    ScopedAllocCounter counter(warmQuadAllocs, warmQuadBytes);
    fQuad2.setSkeleton(&skelQ);
  }
  if(kCanCountAllocs) {
    require(warmQuadAllocs == 0 && warmQuadBytes == 0,
            "warm FootIk::setSkeleton on cached quadruped must perform 0 heap allocations");
    }
  require(FootIkRigContract::rigPtr(fQuad2) == FootIkRigContract::rigPtr(fQuad1),
          "second FootIk bound to same quadruped Skeleton must share exact Rig pointer");

  // Incompatible skeleton: 0 heap allocations on 1st AND repeated calls
  FootIk fBad1, fBad2;
  uint64_t badFirstAllocs = 0, badFirstBytes = 0;
  {
    ScopedAllocCounter counter(badFirstAllocs, badFirstBytes);
    fBad1.setSkeleton(&skelBad);
  }
  uint64_t badWarmAllocs = 0, badWarmBytes = 0;
  {
    ScopedAllocCounter counter(badWarmAllocs, badWarmBytes);
    fBad2.setSkeleton(&skelBad);
  }
  if(kCanCountAllocs) {
    require(badFirstAllocs == 0 && badFirstBytes == 0,
            "first setSkeleton on incompatible skeleton must perform 0 heap allocations");
    require(badWarmAllocs == 0 && badWarmBytes == 0,
            "repeated setSkeleton on incompatible skeleton must perform 0 heap allocations");
    }
  require(!fBad1.isValid() && !fBad1.isQuadruped() && FootIkRigContract::rigPtr(fBad1) == nullptr,
          "incompatible skeleton must keep FootIk invalid with null rig");
  require(skelBad.footIkRigCache().cachedBytes() == 0,
          "incompatible skeleton must leave footIkRigCache().cachedBytes() == 0");
  require(fBad1.legScale() == 1.f && fBad1.legAncestorMask() == 0ull &&
          fBad1.legAncestorMask128() == (std::array<uint64_t, 2>{{0ull, 0ull}}) &&
          !fBad1.hasLegAncestor(0),
          "incompatible skeleton must preserve unbound getter invariants");

  // Paired before/after allocation counts comparing BaselineFootIk vs FootIk
  BaselineFootIk baseHum1, baseHum2;
  uint64_t baseHumBindAllocs = 0, baseHumBindBytes = 0;
  {
    ScopedAllocCounter counter(baseHumBindAllocs, baseHumBindBytes);
    baseHum1.setSkeleton(&skel45);
  }
  uint64_t baseHumCopyAllocs = 0, baseHumCopyBytes = 0;
  {
    ScopedAllocCounter counter(baseHumCopyAllocs, baseHumCopyBytes);
    baseHum2 = baseHum1;
  }

  BaselineFootIk baseQuad1, baseQuad2;
  uint64_t baseQuadBindAllocs = 0, baseQuadBindBytes = 0;
  {
    ScopedAllocCounter counter(baseQuadBindAllocs, baseQuadBindBytes);
    baseQuad1.setSkeleton(&skelQ);
  }
  uint64_t baseQuadCopyAllocs = 0, baseQuadCopyBytes = 0;
  {
    ScopedAllocCounter counter(baseQuadCopyAllocs, baseQuadCopyBytes);
    baseQuad2 = baseQuad1;
  }

  FootIk afterHumCopy;
  uint64_t afterHumCopyAllocs = 0, afterHumCopyBytes = 0;
  {
    ScopedAllocCounter counter(afterHumCopyAllocs, afterHumCopyBytes);
    afterHumCopy = fHum1;
  }
  FootIk afterQuadCopy;
  uint64_t afterQuadCopyAllocs = 0, afterQuadCopyBytes = 0;
  {
    ScopedAllocCounter counter(afterQuadCopyAllocs, afterQuadCopyBytes);
    afterQuadCopy = fQuad1;
  }

  if(kCanCountAllocs) {
    require(baseHumBindAllocs >= 6 && baseHumCopyAllocs >= 6,
            "BaselineFootIk humanoid bind and copy must allocate >= 6 vector buffers");
    require(baseQuadBindAllocs >= 12 && baseQuadCopyAllocs >= 12,
            "BaselineFootIk quadruped bind and copy must allocate >= 12 vector buffers");
    require(afterHumCopyAllocs == 0 && afterHumCopyBytes == 0,
            "FootIk humanoid value copy must perform 0 heap allocations");
    require(afterQuadCopyAllocs == 0 && afterQuadCopyBytes == 0,
            "FootIk quadruped value copy must perform 0 heap allocations");
    }

  std::printf("FootIk footprint: sizeof(BaselineFootIk)=%zu B -> sizeof(FootIk)=%zu B | "
              "sizeof(Pose)=%zu B | sizeof(XsomaPose)=%zu B | Rig45=%zu B | RigQuad=%zu B\n",
              sizeof(BaselineFootIk), sizeof(FootIk), sizeof(Pose), sizeof(XsomaPose), rigBytes45, rigBytesQuad);
  std::printf("FootIk allocs [humanoid45]  before(bind=%llu/%llu B, copy=%llu/%llu B) | "
              "after(cold=%llu/%llu B, warm=%llu/%llu B, copy=%llu/%llu B)\n",
              static_cast<unsigned long long>(baseHumBindAllocs), static_cast<unsigned long long>(baseHumBindBytes),
              static_cast<unsigned long long>(baseHumCopyAllocs), static_cast<unsigned long long>(baseHumCopyBytes),
              static_cast<unsigned long long>(coldHumAllocs),     static_cast<unsigned long long>(coldHumBytes),
              static_cast<unsigned long long>(warmHumAllocs),     static_cast<unsigned long long>(warmHumBytes),
              static_cast<unsigned long long>(afterHumCopyAllocs),static_cast<unsigned long long>(afterHumCopyBytes));
  std::printf("FootIk allocs [quadruped42] before(bind=%llu/%llu B, copy=%llu/%llu B) | "
              "after(cold=%llu/%llu B, warm=%llu/%llu B, copy=%llu/%llu B)\n",
              static_cast<unsigned long long>(baseQuadBindAllocs), static_cast<unsigned long long>(baseQuadBindBytes),
              static_cast<unsigned long long>(baseQuadCopyAllocs), static_cast<unsigned long long>(baseQuadCopyBytes),
              static_cast<unsigned long long>(coldQuadAllocs),     static_cast<unsigned long long>(coldQuadBytes),
              static_cast<unsigned long long>(warmQuadAllocs),     static_cast<unsigned long long>(warmQuadBytes),
              static_cast<unsigned long long>(afterQuadCopyAllocs),static_cast<unsigned long long>(afterQuadCopyBytes));
  }

void testCopyMoveRebindLifetimeAndSkeletonCache() {
  const Skeleton skel45  = makeHumanoidSkeleton(45, "FOOTIK_LIFE_HUM.MDS");
  const Skeleton skelQ   = makeQuadrupedSkeleton(42, "FOOTIK_LIFE_QUAD.MDS");
  const Skeleton skelBad = makeHumanoidSkeleton(24, "FOOTIK_LIFE_BAD.MDS", false, false);

  FootIk f;
  f.setSkeleton(&skel45);
  const void* rig45Ptr = FootIkRigContract::rigPtr(f);
  require(rig45Ptr != nullptr, "initial humanoid bind must produce non-null Rig*");

  // Drive dynamic state into FootIk
  auto tr = skel45.tr;
  f.capture(tr.data(), tr.size());
  FootIk::Input in{};
  in.enable = true;
  in.floorY = 0.f;
  in.crouch = 8.f;
  in.dt     = 1000;
  in.ground[0] = {true, -10.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
  in.ground[1] = {true,   0.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
  require(f.update(in), "FootIk::update must report changed state");
  f.apply(tr.data(), tr.size(), 0.f);

  // Copy shares Rig* with 0 heap allocations and isolates mutable state
  uint64_t copyAllocs = 0, copyBytes = 0;
  FootIk fCopy;
  {
    ScopedAllocCounter counter(copyAllocs, copyBytes);
    fCopy = f;
  }
  if(kCanCountAllocs)
    require(copyAllocs == 0 && copyBytes == 0, "FootIk copy assignment must perform 0 heap allocations");
  require(FootIkRigContract::rigPtr(fCopy) == rig45Ptr, "FootIk copy must share immutable Rig pointer");
  {
    ProbingGuard pg(true);
    FootIk::Probe pOrig{}, pCopy{};
    f.probe(pOrig, in);
    fCopy.probe(pCopy, in);
    require(pOrig.weight > 0.f && pOrig.pelvis != 0.f, "original FootIk must carry active dynamic state");
    require(probesExact(pOrig, pCopy), "copied FootIk must preserve dynamic state bit-for-bit");
  }
  fCopy.setSkeleton(nullptr);
  require(!fCopy.isValid() && FootIkRigContract::rigPtr(fCopy) == nullptr && f.isValid(),
          "clearing copied FootIk must not affect original");

  // Move transfers Rig* without reallocating and nulls moved-from rig
  FootIk fSrc = f;
  uint64_t moveAllocs = 0, moveBytes = 0;
  FootIk fMoved;
  {
    ScopedAllocCounter counter(moveAllocs, moveBytes);
    fMoved = std::move(fSrc);
  }
  if(kCanCountAllocs)
    require(moveAllocs == 0 && moveBytes == 0, "FootIk move assignment must perform 0 heap allocations");
  require(FootIkRigContract::rigPtr(fMoved) == rig45Ptr && fMoved.isValid(),
          "moved FootIk must preserve Rig pointer");
  require(!fSrc.isValid() && FootIkRigContract::rigPtr(fSrc) == nullptr,
          "moved-from FootIk must null rig");

  // Pose copy shares FootIk::Rig* with 0 FootIk allocations
  Pose pOrig;
  pOrig.setSkeleton(&skel45);
  pOrig.setObjectMatrix(makeOffset(10.f, 0.f, 20.f), true);
  pOrig.updateFootIk(in);
  Pose pCopy(pOrig);
  require(FootIkRigContract::rigPtr(pCopy.footIk()) == FootIkRigContract::rigPtr(pOrig.footIk()),
          "Pose copy constructor must share FootIk::Rig pointer");
  Pose pAssign;
  pAssign.setSkeleton(&skel45);
  (void)pAssign.ensureFootIk();
  uint64_t poseAssignAllocs = 0, poseAssignBytes = 0;
  {
    ScopedAllocCounter counter(poseAssignAllocs, poseAssignBytes);
    pAssign = pOrig;
  }
  if(kCanCountAllocs) {
    require(poseAssignAllocs == 0 && poseAssignBytes == 0,
            "Pose copy assignment with reused BoneSlab and GroundIkState must perform 0 total heap allocations (0 FootIk allocs)");
    }
  require(FootIkRigContract::rigPtr(pAssign.footIk()) == FootIkRigContract::rigPtr(pOrig.footIk()),
          "Pose copy assignment must share FootIk::Rig pointer");

  // setCaptureAnkles(false) preserved across setSkeleton()
  {
    const DynamicWorld world(nullptr, makeFlatFloorMesh());
    FootIk fNoCap;
    fNoCap.setCaptureAnkles(false);
    fNoCap.setSkeleton(&skel45);
    auto trFar = skel45.tr;
    const auto farObj = makeOffset(1000.f, 0.f, 0.f);
    for(auto& m : trFar)
      m = farObj * m;
    {
      ProbingGuard pg(false);
      fNoCap.apply(trFar.data(), trFar.size(), 0.f);
    }
    FootIk::Input groundIn{};
    groundIn.floorY = 0.f;
    // Since captureAnkles stayed false across setSkeleton(), animAnkle stayed at 0 while farObj is at x=1000 -> spread check rejects.
    const auto resNoCap = fNoCap.mkGroundInput(groundIn, world, farObj, false, nullptr);
    require(!resNoCap.enable && !resNoCap.ground[0].hasCol,
            "setCaptureAnkles(false) must be preserved across setSkeleton()");

    fNoCap.setCaptureAnkles(true);
    {
      ProbingGuard pg(false);
      fNoCap.apply(trFar.data(), trFar.size(), 0.f);
    }
    const auto resCap = fNoCap.mkGroundInput(groundIn, world, farObj, false, nullptr);
    require(resCap.enable && resCap.ground[0].hasCol,
            "enabling captureAnkles must allow apply() to capture ankle positions");
  }

  // Rebind chain: humanoid -> quadruped -> incompatible -> nullptr clears stale dynamic state
  {
    ProbingGuard pg(true);
    f.setSkeleton(&skelQ);
    require(f.isValid() && f.isQuadruped() && FootIkRigContract::rigPtr(f) != rig45Ptr,
            "rebind humanoid -> quadruped must switch to quadruped Rig");
    FootIk::Probe p{};
    f.probe(p, in);
    require(p.valid && p.numLegs == 4 && p.weight == 0.f && p.pelvis == 0.f && p.chest == 0.f,
            "rebind to quadruped must clear stale dynamic state");

    // Drive quadruped dynamic state, then rebind to incompatible and nullptr
    auto trQ = skelQ.tr;
    f.capture(trQ.data(), trQ.size());
    FootIk::Input qIn{};
    qIn.enable = true;
    qIn.floorY = 0.f;
    qIn.dt     = 1000;
    for(size_t i = 0; i < 4; ++i)
      qIn.ground[i] = {true, i < 2 ? -8.f : 6.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    f.update(qIn);
    f.apply(trQ.data(), trQ.size(), 0.f);

    f.setSkeleton(&skelBad);
    require(!f.isValid() && !f.isQuadruped() && FootIkRigContract::rigPtr(f) == nullptr,
            "rebind to incompatible skeleton must clear Rig");
    FootIk::Probe pBad{};
    f.probe(pBad, qIn);
    require(!pBad.valid && pBad.numLegs == 0 && pBad.weight == 0.f,
            "probe after incompatible rebind must report invalid and 0 legs");

    f.setSkeleton(&skel45);
    require(f.isValid() && !f.isQuadruped(), "rebind back to humanoid must succeed");
    f.setSkeleton(nullptr);
    require(!f.isValid() && !f.isQuadruped() && FootIkRigContract::rigPtr(f) == nullptr && f.legScale() == 1.f,
            "rebind to nullptr must reset Rig and getters");
  }

  // Temporary Skeleton lifetime safety
  {
    FootIk survivor;
    std::vector<Tempest::Matrix4x4> tmpTr;
    {
      const Skeleton tmpSkel = makeHumanoidSkeleton(45, "FOOTIK_TEMP.MDS");
      survivor.setSkeleton(&tmpSkel);
      tmpTr = tmpSkel.tr;
      require(survivor.isValid(), "survivor must bind to temporary Skeleton");
    }
    require(survivor.isValid() && FootIkRigContract::rigPtr(survivor) != nullptr,
            "FootIk::Rig must survive temporary Skeleton destruction");
    survivor.capture(tmpTr.data(), tmpTr.size());
    require(survivor.update(in), "survivor must update cleanly after Skeleton destruction");
    survivor.apply(tmpTr.data(), tmpTr.size(), 0.f);
    for(const auto& m : tmpTr)
      require(matrixFinite(m), "survivor apply must produce finite matrices after Skeleton destruction");
    ProbingGuard pg(true);
    FootIk::Probe pSurv{};
    survivor.probe(pSurv, in);
    require(pSurv.valid && pSurv.numLegs == 2 && pSurv.badBones == 0,
            "survivor probe must succeed after Skeleton destruction");
  }

  // Skeleton copy ctor / move ctor / copy assignment cache invalidation
  {
    Skeleton skelCopy = skel45;
    require(skelCopy.footIkRigCache().cachedBytes() == 0,
            "copied Skeleton must start with uninitialized FootIk::Rig cache");
    FootIk fFromCopy;
    fFromCopy.setSkeleton(&skelCopy);
    require(fFromCopy.isValid() && FootIkRigContract::rigPtr(fFromCopy) != rig45Ptr,
            "copied Skeleton must build its own independent cached Rig");
    const void* copyRigPtr = FootIkRigContract::rigPtr(fFromCopy);

    Skeleton skelMoved = std::move(skelCopy);
    require(skelCopy.footIkRigCache().cachedBytes() == 0,
            "moved-from Skeleton must reset FootIk cache");
    FootIk fFromMoved;
    fFromMoved.setSkeleton(&skelMoved);
    require(FootIkRigContract::rigPtr(fFromMoved) == copyRigPtr,
            "moved Skeleton must retain cached FootIk::Rig");

    Skeleton skelAssigned = skelBad;
    FootIk fAssigned;
    fAssigned.setSkeleton(&skelAssigned);
    require(!fAssigned.isValid(), "initially assigned incompatible Skeleton must leave FootIk invalid");

    skelAssigned = skelQ;
    require(skelAssigned.footIkRigCache().cachedBytes() == 0,
            "copy assignment must clear destination FootIk cache");
    fAssigned.setSkeleton(&skelAssigned);
    require(fAssigned.isValid() && fAssigned.isQuadruped(),
            "re-binding after Skeleton copy assignment must build quadruped Rig");

    const FootIk keptQuad = fAssigned;
    const void* quadPtr = FootIkRigContract::rigPtr(keptQuad);
    skelAssigned = skel45;
    require(skelAssigned.footIkRigCache().cachedBytes() == 0,
            "copy assignment over valid cached Rig must invalidate destination cache");
    fAssigned.setSkeleton(&skelAssigned);
    require(fAssigned.isValid() && !fAssigned.isQuadruped() &&
            FootIkRigContract::rigPtr(fAssigned) != quadPtr && keptQuad.isQuadruped(),
            "re-binding after overwriting valid Skeleton must reflect new humanoid Rig while keeping old Rig alive");
  }
  }

void testConcurrentFirstBind() {
  auto runConcurrent = [](const Skeleton& freshSkel, bool expectQuadruped, const char* label) {
    constexpr size_t NumThreads = 8;
    std::atomic<bool> go{false};
    std::vector<FootIk> results(NumThreads);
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

    const void* expected = FootIkRigContract::rigPtr(results[0]);
    require(expected != nullptr, label);
    for(size_t t = 0; t < NumThreads; ++t) {
      require(results[t].isValid(), "concurrent thread must observe valid FootIk");
      require(results[t].isQuadruped() == expectQuadruped, "concurrent thread must observe expected quadruped flag");
      require(FootIkRigContract::rigPtr(results[t]) == expected,
              "all 8 threads must converge to exact same shared FootIk::Rig pointer");
      }
    };

  const Skeleton freshHum  = makeHumanoidSkeleton(65, "FOOTIK_CONCURRENT_HUM.MDS");
  const Skeleton freshQuad = makeQuadrupedSkeleton(42, "FOOTIK_CONCURRENT_QUAD.MDS");
  runConcurrent(freshHum,  false, "concurrent first humanoid bind must build valid Rig");
  runConcurrent(freshQuad, true,  "concurrent first quadruped bind must build valid Rig");
  }

void testMaxSpreadRuntimeMutability() {
  const Skeleton skel45 = makeHumanoidSkeleton(45, "FOOTIK_MAXSPREAD.MDS");
  const DynamicWorld world(nullptr, makeFlatFloorMesh());

  FootIk ik;
  ik.setSkeleton(&skel45);
  require(ik.isValid(), "FootIk must bind for MaxSpread test");

  // Shift pose ankles to x = +150 relative to obj at origin (beyond default MaxSpread=100, within 500)
  const auto obj = makeOffset(0.f, 0.f, 0.f);
  auto trFarAnkles = skel45.tr;
  for(size_t i = 0; i < trFarAnkles.size(); ++i)
    trFarAnkles[i] = makeOffset(150.f, 0.f, 0.f) * trFarAnkles[i];
  ik.capture(trFarAnkles.data(), trFarAnkles.size());

  FootIk::Input baseIn{};
  baseIn.floorY = 0.f;

  // With default MaxSpread=100, 150 > 100 so mkGroundInput early-returns with enable=false
  const auto resDefault = ik.mkGroundInput(baseIn, world, obj, false, nullptr);
  require(!resDefault.enable && !resDefault.ground[0].hasCol,
          "default MaxSpread=100 must reject ankles at 150 cm from obj origin");

  // Raise MaxSpread at runtime WITHOUT re-calling setSkeleton(): already-bound FootIk must observe it immediately
  require(FootIk::setParam("MaxSpread", 500.f), "FootIk::setParam(MaxSpread, 500) must succeed");
  const auto resRaised = ik.mkGroundInput(baseIn, world, obj, false, nullptr);
  require(resRaised.enable && resRaised.ground[0].hasCol && resRaised.ground[1].hasCol,
          "raising MaxSpread at runtime must take effect immediately on already-bound FootIk");

  // Restore MaxSpread=100 and confirm already-bound FootIk reverts immediately
  require(FootIk::setParam("MaxSpread", 100.f), "FootIk::setParam(MaxSpread, 100) restore must succeed");
  const auto resRestored = ik.mkGroundInput(baseIn, world, obj, false, nullptr);
  require(!resRestored.enable && !resRestored.ground[0].hasCol,
          "restoring MaxSpread=100 at runtime must revert spread limit on already-bound FootIk");
  }

void testMasksSubtreesAndFunctionalRegression() {
  const Skeleton skel45     = makeHumanoidSkeleton(45, "FOOTIK_REG_45.MDS");
  const Skeleton skelTall   = makeHumanoidSkeleton(45, "FOOTIK_REG_TALL.MDS", true, true, 1.5f);
  const Skeleton skelQ      = makeQuadrupedSkeleton(42, "FOOTIK_REG_QUAD.MDS");
  const Skeleton skel110    = makeXSoma110Skeleton("FOOTIK_REG_SOMA110.MDH");

  auto verifyMaskAndScale = [](const Skeleton& sk, bool expectSingleWord, const char* label) {
    FootIk ik;
    BaselineFootIk base;
    ik.setSkeleton(&sk);
    base.setSkeleton(&sk);
    require(ik.isValid() == base.isValid() && ik.isQuadruped() == base.isQuadruped(), label);
    require(ik.legScale() == base.legScale(), "legScale() must match BaselineFootIk");
    require(ik.legAncestorMask() == base.legAncestorMask(), "legAncestorMask() must match BaselineFootIk");
    require(ik.legAncestorMask128() == base.legAncestorMask128(), "legAncestorMask128() must match BaselineFootIk");
    if(expectSingleWord) {
      require(ik.legAncestorMask() != 0ull && ik.legAncestorMask128()[0] == ik.legAncestorMask() &&
              ik.legAncestorMask128()[1] == 0ull,
              "<=64-bone rig must populate single-word 64-bit mask");
      } else {
      require(ik.legAncestorMask() == 0ull && ik.legAncestorMask128()[0] != 0ull && ik.legAncestorMask128()[1] != 0ull,
              ">64-bone rig must return 0 for 64-bit mask and populate both 128-bit words");
      }
    for(size_t b = 0; b < sk.nodes.size(); ++b)
      require(ik.hasLegAncestor(b) == base.hasLegAncestor(b), "hasLegAncestor(b) must match BaselineFootIk");
    require(!ik.hasLegAncestor(sk.nodes.size()) && !ik.hasLegAncestor(128) && !ik.hasLegAncestor(size_t(-1)),
            "hasLegAncestor must return false out of bounds");
    };

  verifyMaskAndScale(skel45,   true,  "45-bone humanoid mask parity");
  verifyMaskAndScale(skelTall, true,  "1.5x scaled humanoid mask & legScale parity");
  verifyMaskAndScale(skelQ,    true,  "42-bone quadruped mask parity");
  verifyMaskAndScale(skel110,  false, "110-bone X-SOMA mask parity");

  // Extra 110-bone X-SOMA specific assertions
  {
    FootIk ik110;
    ik110.setSkeleton(&skel110);
    const size_t lFoot = skel110.findRole(BoneRole::LeftFoot);
    const size_t rFoot = skel110.findRole(BoneRole::RightFoot);
    const size_t head  = skel110.findRole(BoneRole::Head);
    require(lFoot >= 64 && rFoot >= 64, "X-SOMA feet must live at indices >= 64");
    require(ik110.hasLegAncestor(lFoot) && ik110.hasLegAncestor(rFoot) && !ik110.hasLegAncestor(head),
            "110-bone X-SOMA must mark feet and exclude head in leg ancestor mask");
  }

  // (a) & (c) Humanoid capture/update/apply/probe parity + golden/subtree checks
  {
    ProbingGuard pg(true);
    FootIk a, b;
    a.setSkeleton(&skel45);
    b.setSkeleton(&skel45);
    require(FootIkRigContract::rigPtr(a) == FootIkRigContract::rigPtr(b), "humanoid Rig must be shared");

    FootIk::Input in{};
    in.enable    = true;
    in.floorY    = 0.f;
    in.crouch    = 10.f;
    in.dt        = 1000;
    in.ground[0] = {true, -15.f, {0.15f, 0.98f, 0.10f}, true, -12.f, -1.f};
    in.ground[1] = {true,   5.f, {-0.10f, 0.99f, 0.05f}, false, 0.f, -1.f};

    auto trA = skel45.tr;
    auto trB = skel45.tr;
    for(int step = 0; step < 3; ++step) {
      a.capture(trA.data(), trA.size());
      b.capture(trB.data(), trB.size());
      a.update(in);
      b.update(in);
      trA = skel45.tr;
      trB = skel45.tr;
      a.apply(trA.data(), trA.size(), 0.f);
      b.apply(trB.data(), trB.size(), 0.f);
      }
    for(size_t i = 0; i < trA.size(); ++i) {
      require(matrixFinite(trA[i]), "humanoid post-IK matrix must be finite");
      require(matricesExact(trA[i], trB[i]), "shared humanoid Rig must yield bit-for-bit identical transforms");
      }
    FootIk::Probe pa{}, pb{};
    a.probe(pa, in);
    b.probe(pb, in);
    require(probesExact(pa, pb), "shared humanoid Rig must yield bit-for-bit identical Probe");
    require(pa.valid && pa.numLegs == 2 && pa.badBones == 0, "humanoid probe must report valid, 2 legs, 0 bad bones");
    require(pa.pelvis < -15.f, "humanoid pelvis must drop for low left ground (-15) and crouch (10)");

    const size_t lFoot     = skel45.findRole(BoneRole::LeftFoot);
    const size_t rFoot     = skel45.findRole(BoneRole::RightFoot);
    const size_t lThigh    = skel45.findRole(BoneRole::LeftThigh);
    const size_t lCalf     = skel45.findRole(BoneRole::LeftCalf);
    const size_t lToe      = skel45.findRole(BoneRole::LeftToe);
    const size_t head      = skel45.findRole(BoneRole::Head);
    const size_t lTw       = skel45.findNode("AUX_L_THIGH_TWIST");
    const size_t lGreave   = skel45.findNode("AUX_L_CALF_GREAVE");
    const size_t lSpur     = skel45.findNode("AUX_L_FOOT_SPUR");

    require(posOf(trA[lFoot]).y < posOf(skel45.tr[lFoot]).y - 5.f,
            "humanoid left foot must move down toward -15 cm ground");
    require(posOf(trA[rFoot]).y > posOf(trA[lFoot]).y + 5.f,
            "humanoid right foot (+5 cm ground) must sit higher than left foot (-15 cm ground)");
    // Non-leg head bone only translates by pelvis * weight, never rotated
    require(std::fabs((posOf(trA[head]).y - posOf(skel45.tr[head]).y) - pa.pelvis * pa.weight) < 1e-3f,
            "humanoid head must translate purely by pelvis drop");
    require(std::fabs(trA[head].at(0, 0) - skel45.tr[head].at(0, 0)) < 1e-5f,
            "humanoid head orientation must remain untouched by leg solver");
    // Descendant subtree bones must move with their leg segments (rigidly rotated with thigh/calf/foot)
    auto dist = [](const Tempest::Vec3& u, const Tempest::Vec3& v) {
      return IkMath::length(u - v);
      };
    require(std::fabs(dist(posOf(trA[lTw]), posOf(trA[lThigh])) -
                      dist(posOf(skel45.tr[lTw]), posOf(skel45.tr[lThigh]))) < 1e-3f,
            "thigh descendant bone must rotate rigidly with thighTree");
    require(std::fabs(dist(posOf(trA[lGreave]), posOf(trA[lCalf])) -
                      dist(posOf(skel45.tr[lGreave]), posOf(skel45.tr[lCalf]))) < 1e-3f,
            "calf descendant bone must rotate rigidly with calfTree");
    require(std::fabs(dist(posOf(trA[lSpur]), posOf(trA[lFoot])) -
                      dist(posOf(skel45.tr[lSpur]), posOf(skel45.tr[lFoot]))) < 1e-3f,
            "foot descendant bone must rotate rigidly with footTree");
    // Verify Bone indices reported in Probe::Leg match BaselineFootIk
    BaselineFootIk baseHum;
    baseHum.setSkeleton(&skel45);
    require(vec3Exact(pa.leg[0].anim[0], posOf(skel45.tr[baseHum.chain(0).thigh])) &&
            vec3Exact(pa.leg[0].anim[1], posOf(skel45.tr[baseHum.chain(0).calf])) &&
            vec3Exact(pa.leg[0].anim[2], posOf(skel45.tr[baseHum.chain(0).foot])) &&
            vec3Exact(pa.leg[0].anim[3], posOf(skel45.tr[baseHum.chain(0).toe])),
            "Probe::Leg anim joints must match BaselineFootIk resolved bone indices");
    require(vec3Exact(pa.leg[0].final[2], posOf(trA[lFoot])) &&
            vec3Exact(pa.leg[0].final[3], posOf(trA[lToe])),
            "Probe::Leg final foot/toe must match post-IK transforms");
  }

  // (a) & (c) Quadruped capture/update/apply/probe parity + golden/subtree checks
  {
    ProbingGuard pg(true);
    FootIk a, b;
    a.setSkeleton(&skelQ);
    b.setSkeleton(&skelQ);
    require(FootIkRigContract::rigPtr(a) == FootIkRigContract::rigPtr(b), "quadruped Rig must be shared");

    FootIk::Input in{};
    in.enable    = true;
    in.floorY    = 0.f;
    in.dt        = 1000;
    in.ground[FootIk::Left]       = {true, -12.f, {0.10f, 0.99f, 0.05f}, false, 0.f, -1.f};
    in.ground[FootIk::Right]      = {true,   0.f, {0.10f, 0.99f, 0.05f}, false, 0.f, -1.f};
    in.ground[FootIk::FrontLeft]  = {true,  10.f, {0.10f, 0.99f, 0.05f}, false, 0.f, -1.f};
    in.ground[FootIk::FrontRight] = {true,   4.f, {0.10f, 0.99f, 0.05f}, false, 0.f, -1.f};

    auto trA = skelQ.tr;
    auto trB = skelQ.tr;
    for(int step = 0; step < 3; ++step) {
      a.capture(trA.data(), trA.size());
      b.capture(trB.data(), trB.size());
      a.update(in);
      b.update(in);
      trA = skelQ.tr;
      trB = skelQ.tr;
      a.apply(trA.data(), trA.size(), 0.f);
      b.apply(trB.data(), trB.size(), 0.f);
      }
    for(size_t i = 0; i < trA.size(); ++i) {
      require(matrixFinite(trA[i]), "quadruped post-IK matrix must be finite");
      require(matricesExact(trA[i], trB[i]), "shared quadruped Rig must yield bit-for-bit identical transforms");
      }
    FootIk::Probe pa{}, pb{};
    a.probe(pa, in);
    b.probe(pb, in);
    require(probesExact(pa, pb), "shared quadruped Rig must yield bit-for-bit identical Probe");
    require(pa.valid && pa.numLegs == 4 && pa.badBones == 0, "quadruped probe must report valid, 4 legs, 0 bad bones");
    require(pa.chest > pa.pelvis, "quadruped front paws on higher ground (+10/+4 vs -12/0) must pitch chest above pelvis");

    const size_t hindLFoot  = skelQ.findRole(BoneRole::LeftFoot);
    const size_t frontLPaw  = skelQ.findRole(BoneRole::FrontLeftPaw);
    const size_t frontLPad  = skelQ.findNode("AUX_FRONT_L_PAW_PAD");
    require(posOf(trA[hindLFoot]).y < posOf(skelQ.tr[hindLFoot]).y - 2.f,
            "quadruped hind left foot must step down toward -12 cm");
    require(posOf(trA[frontLPaw]).y > posOf(skelQ.tr[frontLPaw]).y + 2.f,
            "quadruped front left paw must step up toward +10 cm");
    require(IkMath::length(posOf(trA[frontLPad]) - posOf(trA[frontLPaw])) < 10.f,
            "quadruped front paw descendant bone must move rigidly with paw footTree");
  }

  // (b) Pose::prepareFootIkCapture() + Pose::updateFootIk() + Pose::flushSkeleton() vs full flushSkeleton() parity
  auto checkPoseBatchParity = [](const Skeleton& sk, bool isQuad, const char* label) {
    Pose pFast, pFull;
    pFast.setSkeleton(&sk);
    pFull.setSkeleton(&sk);

    for(int step = 0; step < 4; ++step) {
      const auto obj = makeOffset(float(step) * 35.f, float(step) * 4.f, float(step) * -20.f);
      FootIk::Input in{};
      in.enable    = true;
      in.floorY    = obj.at(3, 1);
      in.crouch    = isQuad ? 0.f : 6.f;
      in.dt        = 33;
      in.ground[0] = {true, in.floorY - 10.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
      in.ground[1] = {true, in.floorY + 3.f,  {0.f, 1.f, 0.f}, false, 0.f, -1.f};
      if(isQuad) {
        in.ground[2] = {true, in.floorY + 7.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
        in.ground[3] = {true, in.floorY - 2.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
        }

      pFast.beginSkeletonBatch();
      pFast.setObjectMatrix(obj, false);
      pFast.update(uint64_t(1000 + step * 33), true);
      pFast.prepareFootIkCapture();
      pFast.updateFootIk(in);
      pFast.endSkeletonBatch();

      pFull.beginSkeletonBatch();
      pFull.setObjectMatrix(obj, false);
      pFull.update(uint64_t(1000 + step * 33), true);
      pFull.flushSkeleton();
      pFull.updateFootIk(in);
      pFull.endSkeletonBatch();

      require(pFast.boneCount() == pFull.boneCount(), label);
      for(size_t i = 0; i < pFast.boneCount(); ++i)
        require(matricesExact(pFast.bone(i), pFull.bone(i)), label);
      }
    };

  checkPoseBatchParity(skel45,  false, "Pose::prepareFootIkCapture humanoid parity mismatch");
  checkPoseBatchParity(skelQ,   true,  "Pose::prepareFootIkCapture quadruped parity mismatch");
  checkPoseBatchParity(skel110, false, "Pose::prepareFootIkCapture >64-bone fallback parity mismatch");
  }

void testRigEdgeCasesAndIsolation() {
  // 1. Node count early-rejects: 0, 1, and > uint16_t::max() (65536) with 0 heap allocations
  {
    Skeleton sk0 = makeHumanoidSkeleton(24, "FOOTIK_EMPTY.MDS", false, false);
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
    const Skeleton sk1(src1, nullptr, "FOOTIK_ONE.MDS");

    Skeleton sk65536 = makeHumanoidSkeleton(45, "FOOTIK_65536.MDS");
    sk65536.nodes.resize(65536);

    const Skeleton* const rejected[] = {&sk0, &sk1, &sk65536};
    for(const Skeleton* sk : rejected) {
      FootIk f;
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter counter(allocs, bytes);
        f.setSkeleton(sk);
      }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0, "0/1/65536-node rejected skeletons must perform 0 heap allocations");
      require(!f.isValid() && !f.isQuadruped() && FootIkRigContract::rigPtr(f) == nullptr,
              "0/1/65536-node skeletons must fail Rig build cleanly");
      require(sk->footIkRigCache().cachedBytes() == 0,
              "0/1/65536-node skeletons must leave cachedBytes() == 0");
      }
  }

  // 2. Exact legMask boundaries: 64, 65, 128, 129 nodes
  {
    const Skeleton sk64  = makeHumanoidSkeleton(64, "FOOTIK_MASK_64.MDS");
    const Skeleton sk65  = makeHumanoidSkeletonWithLateLegs(65,  "FOOTIK_MASK_65.MDS");
    const Skeleton sk128 = makeHumanoidSkeletonWithLateLegs(128, "FOOTIK_MASK_128.MDS");
    const Skeleton sk129 = makeHumanoidSkeletonWithLateLegs(129, "FOOTIK_MASK_129.MDS");

    auto checkParity = [](const Skeleton& sk, const char* label) {
      FootIk ik;
      BaselineFootIk base;
      ik.setSkeleton(&sk);
      base.setSkeleton(&sk);
      require(ik.isValid() && base.isValid(), label);
      require(ik.legAncestorMask() == base.legAncestorMask(), label);
      require(ik.legAncestorMask128() == base.legAncestorMask128(), label);
      for(size_t b = 0; b < sk.nodes.size(); ++b)
        require(ik.hasLegAncestor(b) == base.hasLegAncestor(b), label);
      return ik;
      };

    const FootIk ik64  = checkParity(sk64,  "64-bone mask boundary parity");
    const FootIk ik65  = checkParity(sk65,  "65-bone mask boundary parity");
    const FootIk ik128 = checkParity(sk128, "128-bone mask boundary parity");
    const FootIk ik129 = checkParity(sk129, "129-bone mask boundary parity");

    require(ik64.legAncestorMask() != 0ull && ik64.legAncestorMask128()[0] == ik64.legAncestorMask() &&
            ik64.legAncestorMask128()[1] == 0ull && !ik64.hasLegAncestor(64),
            "64-bone skeleton must use single-word 64-bit mask");
    require(ik65.legAncestorMask() == 0ull && ik65.legAncestorMask128()[1] == 1ull &&
            ik65.hasLegAncestor(64) && !ik65.hasLegAncestor(65),
            "65-bone skeleton must spill bone 64 into second 64-bit mask word");
    require(ik128.legAncestorMask() == 0ull && (ik128.legAncestorMask128()[1] & (1ull << 63)) != 0ull &&
            ik128.hasLegAncestor(127) && !ik128.hasLegAncestor(128),
            "128-bone skeleton must mark bone 127 at bit 63 of second mask word");
    require(ik129.legAncestorMask() == 0ull &&
            ik129.legAncestorMask128() == (std::array<uint64_t, 2>{{0ull, 0ull}}) &&
            !ik129.hasLegAncestor(0) && !ik129.hasLegAncestor(127) && !ik129.hasLegAncestor(128),
            "129-bone skeleton must clear 128-bit ancestor mask");

    // Verify Pose::prepareFootIkCapture() partial-mask vs flushSkeleton() parity at exact 64-bone boundary
    Pose pFast, pFull;
    pFast.setSkeleton(&sk64);
    pFull.setSkeleton(&sk64);
    FootIk::Input in64{};
    in64.enable    = true;
    in64.floorY    = 0.f;
    in64.dt        = 33;
    in64.ground[0] = {true, -9.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    in64.ground[1] = {true,  2.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    pFast.beginSkeletonBatch();
    pFast.setObjectMatrix(makeOffset(12.f, 0.f, -8.f), false);
    pFast.update(1033u, true);
    pFast.prepareFootIkCapture();
    pFast.updateFootIk(in64);
    pFast.endSkeletonBatch();

    pFull.beginSkeletonBatch();
    pFull.setObjectMatrix(makeOffset(12.f, 0.f, -8.f), false);
    pFull.update(1033u, true);
    pFull.flushSkeleton();
    pFull.updateFootIk(in64);
    pFull.endSkeletonBatch();

    require(pFast.boneCount() == 64 && pFull.boneCount() == 64, "64-bone Pose count mismatch");
    for(size_t i = 0; i < 64; ++i)
      require(matricesExact(pFast.bone(i), pFull.bone(i)), "64-bone prepareFootIkCapture parity mismatch");
  }

  // 3. Empty tr (sk->tr.size() != sk->nodes.size()) and asymmetric front legs (FrontLeft only)
  {
    Skeleton skNoTr = makeQuadrupedSkeleton(42, "FOOTIK_EMPTY_TR.MDS");
    skNoTr.tr.clear();
    FootIk ikNoTr;
    BaselineFootIk baseNoTr;
    ikNoTr.setSkeleton(&skNoTr);
    baseNoTr.setSkeleton(&skNoTr);
    require(ikNoTr.isValid() && !ikNoTr.isQuadruped() && !baseNoTr.isQuadruped(),
            "empty tr quadruped must fall back to valid non-quadruped Rig");
    require(ikNoTr.legScale() == 1.f && baseNoTr.legScale() == 1.f,
            "empty tr must preserve default legScale() == 1.f");
    require(ikNoTr.legAncestorMask() == baseNoTr.legAncestorMask() &&
            ikNoTr.legAncestorMask128() == baseNoTr.legAncestorMask128(),
            "empty tr must exclude front legs from legMask");

    const Skeleton skAsym = makeQuadrupedSkeleton(42, "FOOTIK_ASYM_FRONT.MDS", false);
    FootIk ikAsym;
    BaselineFootIk baseAsym;
    ikAsym.setSkeleton(&skAsym);
    baseAsym.setSkeleton(&skAsym);
    require(ikAsym.isValid() && !ikAsym.isQuadruped() && !baseAsym.isQuadruped(),
            "asymmetric front legs (FrontLeft only) must reject quadruped mode cleanly");
    require(ikAsym.legAncestorMask() == baseAsym.legAncestorMask() &&
            ikAsym.legAncestorMask128() == baseAsym.legAncestorMask128(),
            "asymmetric front legs must exclude FrontLeft from legMask");
    const size_t flUpper = skAsym.findRole(BoneRole::FrontLeftUpper);
    const size_t flPaw   = skAsym.findRole(BoneRole::FrontLeftPaw);
    require(flUpper < skAsym.nodes.size() && flPaw < skAsym.nodes.size(),
            "FrontLeft roles must exist on asymmetric fixture");
    require(!ikAsym.hasLegAncestor(flUpper) && !ikAsym.hasLegAncestor(flPaw),
            "FrontLeft bones must not appear in legMask when FrontRight fails");

    ProbingGuard pg(true);
    FootIk::Probe pNoTr{}, pAsym{};
    FootIk::Input emptyIn{};
    ikNoTr.probe(pNoTr, emptyIn);
    ikAsym.probe(pAsym, emptyIn);
    require(pNoTr.numLegs == 2 && pAsym.numLegs == 2, "rejected quadrupeds must report numLegs == 2");
  }

  // 4. Same-skeleton rebind after active state + diverging copy LegState isolation (FootIk & Pose)
  {
    const Skeleton skel45 = makeHumanoidSkeleton(45, "FOOTIK_REBIND_ISO.MDS");
    const DynamicWorld world(nullptr, makeFlatFloorMesh());
    FootIk f;
    f.setCaptureAnkles(false);
    f.setSkeleton(&skel45);
    const void* rigPtr = FootIkRigContract::rigPtr(f);

    auto tr = skel45.tr;
    f.capture(tr.data(), tr.size());
    FootIk::Input inA{};
    inA.enable    = true;
    inA.floorY    = 0.f;
    inA.crouch    = 8.f;
    inA.dt        = 1000;
    inA.ground[0] = {true, -12.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    inA.ground[1] = {true,   0.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    require(f.update(inA), "initial update must succeed");
    f.apply(tr.data(), tr.size(), 0.f);

    // Rebinding the exact same Skeleton* must reuse Rig with 0 allocs, reset mutable state, and keep captureAnkles=false
    uint64_t rebindAllocs = 0, rebindBytes = 0;
    {
      ScopedAllocCounter counter(rebindAllocs, rebindBytes);
      f.setSkeleton(&skel45);
    }
    if(kCanCountAllocs)
      require(rebindAllocs == 0 && rebindBytes == 0, "same-skeleton FootIk::setSkeleton must perform 0 heap allocations");
    require(FootIkRigContract::rigPtr(f) == rigPtr, "same-skeleton rebind must reuse cached Rig");
    {
      ProbingGuard pg(true);
      FootIk::Probe pReset{};
      f.probe(pReset, inA);
      require(pReset.valid && pReset.weight == 0.f && pReset.pelvis == 0.f && pReset.crouch == 0.f &&
              pReset.chest == 0.f && pReset.leg[0].smoothY == 0.f,
              "same-skeleton rebind must reset all mutable state");
    }
    auto trFar = skel45.tr;
    const auto farObj = makeOffset(1000.f, 0.f, 0.f);
    for(auto& m : trFar)
      m = farObj * m;
    {
      ProbingGuard pg(false);
      f.apply(trFar.data(), trFar.size(), 0.f);
    }
    const auto resNoCap = f.mkGroundInput(FootIk::Input{}, world, farObj, false, nullptr);
    require(!resNoCap.enable && !resNoCap.ground[0].hasCol,
            "captureAnkles=false must remain preserved after same-skeleton rebind");

    // Diverging copy LegState isolation on FootIk and Pose
    f.setCaptureAnkles(true);
    tr = skel45.tr;
    f.capture(tr.data(), tr.size());
    require(f.update(inA), "FootIk update before copy must succeed");
    f.apply(tr.data(), tr.size(), 0.f);

    FootIk fCopy = f;
    FootIk::Probe pABefore{}, pAAfter{}, pBAfter{};
    {
      ProbingGuard pg(true);
      f.probe(pABefore, inA);
    }
    FootIk::Input inB{};
    inB.enable    = true;
    inB.floorY    = 0.f;
    inB.crouch    = 22.f;
    inB.dt        = 1000;
    inB.ground[0] = {true, 10.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    inB.ground[1] = {true, -6.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    auto trB = skel45.tr;
    fCopy.capture(trB.data(), trB.size());
    fCopy.update(inB);
    fCopy.apply(trB.data(), trB.size(), 0.f);
    {
      ProbingGuard pg(true);
      f.probe(pAAfter, inA);
      fCopy.probe(pBAfter, inB);
    }
    require(probesExact(pABefore, pAAfter), "mutating copied FootIk must isolate original FootIk LegState");
    require(pBAfter.pelvis != pAAfter.pelvis && pBAfter.crouch != pAAfter.crouch,
            "copied FootIk must evolve independently from original");

    const size_t lFoot = skel45.findRole(BoneRole::LeftFoot);
    Pose pA;
    pA.setSkeleton(&skel45);
    pA.updateFootIk(inA);
    const auto footABefore = pA.bone(lFoot);
    Pose pB(pA);
    pB.updateFootIk(inB);
    require(matricesExact(pA.bone(lFoot), footABefore),
            "mutating copied Pose::footIk() must not alter original Pose bones");
    require(!matricesExact(pB.bone(lFoot), footABefore),
            "copied Pose::footIk() must update independently from original");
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

  auto runRigBench = [&](bool isQuadruped, const char* label) {
    constexpr size_t Rounds = 25;
    constexpr size_t Batch  = 200;

    auto makeSkel = [&](const char* skName) -> Skeleton {
      return isQuadruped ? makeQuadrupedSkeleton(42, skName)
                         : makeHumanoidSkeleton(45, skName);
      };

    const Skeleton warmSkel = makeSkel("FOOTIK_BENCH_WARM.MDS");
    FootIk primer;
    primer.setSkeleton(&warmSkel);
    require(primer.isValid() && primer.isQuadruped() == isQuadruped, "benchmark primer bind must succeed");

    BaselineFootIk baseBound;
    baseBound.setSkeleton(&warmSkel);
    FootIk afterBound;
    afterBound.setSkeleton(&warmSkel);

    std::vector<double> coldBefore(Rounds), coldAfter(Rounds);
    std::vector<double> warmBefore(Rounds), warmAfter(Rounds);
    std::vector<double> copyBefore(Rounds), copyAfter(Rounds);

    auto measureColdBefore = [&]() -> double {
      const Skeleton sk = makeSkel("FOOTIK_BENCH_COLD_B.MDS");
      BaselineFootIk b;
      const auto t0 = Clock::now();
      b.setSkeleton(&sk);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(b.isValid(), "cold BaselineFootIk bind must succeed");
      doNotOptimize(b);
      return std::chrono::duration<double, std::nano>(t1 - t0).count();
      };

    auto measureColdAfter = [&]() -> double {
      const Skeleton sk = makeSkel("FOOTIK_BENCH_COLD_A.MDS");
      FootIk f;
      const auto t0 = Clock::now();
      f.setSkeleton(&sk);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(f.isValid(), "cold FootIk bind must succeed");
      doNotOptimize(f);
      return std::chrono::duration<double, std::nano>(t1 - t0).count();
      };

    auto measureWarmBefore = [&]() -> double {
      BaselineFootIk b;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i)
        b.setSkeleton(&warmSkel);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(b.isValid(), "warm BaselineFootIk bind must succeed");
      doNotOptimize(b);
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureWarmAfter = [&]() -> double {
      FootIk f;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i)
        f.setSkeleton(&warmSkel);
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(f.isValid(), "warm FootIk bind must succeed");
      doNotOptimize(f);
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureCopyBefore = [&]() -> double {
      BaselineFootIk dst;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i)
        dst = baseBound;
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(dst.isValid(), "BaselineFootIk copy must succeed");
      doNotOptimize(dst);
      return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(Batch);
      };

    auto measureCopyAfter = [&]() -> double {
      FootIk dst;
      const auto t0 = Clock::now();
      for(size_t i = 0; i < Batch; ++i)
        dst = afterBound;
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      require(dst.isValid(), "FootIk copy must succeed");
      doNotOptimize(dst);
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

    std::printf("[bench %s] Paired FootIk latency (%zu interleaved rounds, batch=%zu):\n",
                label, Rounds, Batch);
    printRow("cold_first_bind", coldBefore, coldAfter);
    printRow("warm_cached_bind", warmBefore, warmAfter);
    printRow("bound_value_copy", copyBefore, copyAfter);
    };

  runRigBench(false, "humanoid_45");
  runRigBench(true,  "quadruped_42");
  }

} // namespace

int main() {
  testFootprintAndAllocationSharing();
  testCopyMoveRebindLifetimeAndSkeletonCache();
  testConcurrentFirstBind();
  testMaxSpreadRuntimeMutability();
  testMasksSubtreesAndFunctionalRegression();
  testRigEdgeCasesAndIsolation();
  testPairedBindAndCopyLatencyBenchmark();
  std::printf("FootIk rig contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
