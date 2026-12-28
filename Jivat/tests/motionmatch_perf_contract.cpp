// Headless CPU-only contract test, 1-to-1 parity vs verbatim BaselineMotionMatcher,
// global operator new zero-alloc invariants, copy/move/clear bank integrity, and
// paired A/B/B/A microbenchmarks for:
//   - MotionMatchBank 28-float SIMD-padded tables, FrameEndGuardBit flags & 64-frame super-blocks
//   - MotionMatcher::step 2-stage branchless 4-wide SIMD AABB/frame search, exact sameClipBonus
//     pruning window & search-only clock measurement
//   - MotionMatchBank::sampleFramePair memcpy bind copy & hoisted zero-alpha fast path
// (zero Gothic II assets, zero GPU/window).

#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/skeleton.h"
#include "asset/modeltypes.h"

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
#include <new>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#include <process.h>
#else
#include <unistd.h>
#endif

static_assert(sizeof(MotionMatcher) <= 96,
              "MotionMatcher footprint must stay <= 96 bytes");
static_assert(sizeof(MotionMatchBank::SkeletonMap) <= 128,
              "MotionMatchBank::SkeletonMap footprint must stay <= 128 bytes");
static_assert(std::is_trivially_copyable_v<asset::AnimationSample>,
              "asset::AnimationSample must be trivially copyable");
static_assert(std::is_copy_constructible_v<MotionMatchBank> &&
                std::is_copy_assignable_v<MotionMatchBank>,
              "MotionMatchBank must stay copyable");
static_assert(std::is_nothrow_move_constructible_v<MotionMatchBank> &&
                std::is_nothrow_move_assignable_v<MotionMatchBank>,
              "MotionMatchBank must stay nothrow-movable");

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MM_PERF_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MM_PERF_HAS_ASAN 1
#  else
#    define GOTHIC_MM_PERF_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_MM_PERF_HAS_ASAN 0
#endif

namespace {

constexpr bool kAllocCountingEnabled = (GOTHIC_MM_PERF_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_MM_PERF_HAS_ASAN
void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
  void* p = nullptr;
#if defined(_WIN32)
  p = _aligned_malloc(size, align);
#else
  const std::size_t rounded = ((size + align - 1u) / align) * align;
  p = std::aligned_alloc(align, rounded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* p) noexcept { std::free(p); }

void trackedAlignedFree(void* p) noexcept {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
  }
#endif

struct ScopedAllocCounter final {
  bool     prevActive = false;
  uint64_t prevCount  = 0;
  uint64_t prevBytes  = 0;

  ScopedAllocCounter() noexcept {
    prevActive = g_allocTracker.active;
    prevCount  = g_allocTracker.count;
    prevBytes  = g_allocTracker.bytes;
    g_allocTracker.active = true;
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = prevActive;
    g_allocTracker.count  = prevCount;
    g_allocTracker.bytes  = prevBytes;
    }

  uint64_t count() const noexcept { return g_allocTracker.count; }
  uint64_t bytes() const noexcept { return g_allocTracker.bytes; }
  };

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

using Clock = std::chrono::steady_clock;

bool floatBitsEqual(float a, float b) noexcept {
  uint32_t ua = 0, ub = 0;
  std::memcpy(&ua, &a, sizeof(ua));
  std::memcpy(&ub, &b, sizeof(ub));
  return ua == ub;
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

} // namespace

#if !GOTHIC_MM_PERF_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }

void operator delete(void* p) noexcept { trackedFree(p); }
void operator delete[](void* p) noexcept { trackedFree(p); }
void operator delete(void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete[](void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
#endif

// White-box access to verify padded tables & super-blocks and feed verbatim baseline sampleFramePair.
struct MotionMatchPerfContractAccess final {
  static const std::vector<float>& jointQuats(const MotionMatchBank& b) noexcept { return b.jointQuats; }
  static const std::vector<float>& hipsLocalPos(const MotionMatchBank& b) noexcept { return b.hipsLocalPos; }
  static void verifyBankTables(const MotionMatchBank& b, const char* ctx) {
    if(!b.isLoaded()) {
      CHECK(b.featuresPad.empty());
      CHECK(b.blockMinPad.empty());
      CHECK(b.blockMaxPad.empty());
      CHECK(b.superMinPad.empty());
      CHECK(b.superMaxPad.empty());
      CHECK(b.numSuperBlocks == 0);
      return;
      }
    const size_t N = b.totalFrames;
    const size_t B = b.numBlocks;
    CHECK(b.featuresPad.size() == N * MotionMatchBank::FeatStride);
    CHECK(b.blockMinPad.size() == B * MotionMatchBank::FeatStride);
    CHECK(b.blockMaxPad.size() == B * MotionMatchBank::FeatStride);
    CHECK(b.frameSearchFlags.size() == N);
    CHECK(b.blockSearchFlagsAny.size() == B);
    CHECK(b.blockSearchFlagsAll.size() == B);
    CHECK(b.invFeatStd[27] == 0.f);
    for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d)
      CHECK(std::abs(b.invFeatStd[d] * b.featStd[d] - 1.f) < 1.e-5f);
    for(size_t f = 0; f < N; ++f) {
      if(b.featuresPad[f * MotionMatchBank::FeatStride + 27] != 0.f) {
        std::fprintf(stderr, "FAIL [%s]: non-zero pad lane at frame %zu\n", ctx, f);
        ++g_failCount;
        break;
        }
      }
    if(B >= 16u) {
      const size_t expS = (B + MotionMatchBank::SuperBlockBlocks - 1u) / MotionMatchBank::SuperBlockBlocks;
      CHECK(b.numSuperBlocks == expS);
      CHECK(b.superMinPad.size() == expS * MotionMatchBank::FeatStride);
      CHECK(b.superMaxPad.size() == expS * MotionMatchBank::FeatStride);
      for(size_t sb = 0; sb < expS; ++sb) {
        const size_t b0 = sb * MotionMatchBank::SuperBlockBlocks;
        const size_t b1 = std::min(B, b0 + MotionMatchBank::SuperBlockBlocks);
        for(size_t cb = b0; cb < b1; ++cb) {
          for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
            if(b.superMinPad[sb * MotionMatchBank::FeatStride + d] >
               b.blockMinPad[cb * MotionMatchBank::FeatStride + d] ||
               b.superMaxPad[sb * MotionMatchBank::FeatStride + d] <
               b.blockMaxPad[cb * MotionMatchBank::FeatStride + d]) {
              std::fprintf(stderr, "FAIL [%s]: super-block %zu does not enclose block %zu dim %zu\n",
                           ctx, sb, cb, d);
              ++g_failCount;
              return;
              }
            }
          }
        }
      } else {
      CHECK(b.numSuperBlocks == 0);
      }
    }
  };

namespace {

static const char* kBones65[65] = {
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

asset::Mat4 makeTranslation(float x, float y, float z) {
  asset::Mat4 m;
  m[0] = {1.f, 0.f, 0.f, 0.f};
  m[1] = {0.f, 1.f, 0.f, 0.f};
  m[2] = {0.f, 0.f, 1.f, 0.f};
  m[3] = {x, y, z, 1.f};
  return m;
  }

asset::ModelHierarchy buildSyntheticXSoma110() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    n.transform    = makeTranslation(tx, ty, tz);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root  = add("Root", -1, 0.f, 0.f, 0.f);
  const int16_t hips  = add("Hips", root, 0.f, 100.f, 0.f);
  const int16_t s1    = add("Spine1", hips, 0.f, 6.f, 0.f);
  const int16_t s2    = add("Spine2", s1, 0.f, 8.f, 0.f);
  const int16_t chest = add("Chest", s2, 0.f, 8.f, 0.f);
  const int16_t neck1 = add("Neck1", chest, 0.f, 28.f, 0.f);
  add("Neck2", neck1, 0.f, 8.f, 0.f);
  const int16_t head  = add("Head", neck1, 0.f, 15.f, 0.f);
  add("HeadEnd", head, 0.f, 17.f, 0.f);
  add("Jaw", head, 0.f, 3.f, 0.f);
  add("LeftEye", head, -3.5f, 8.5f, 4.6f);
  add("RightEye", head, 3.5f, 8.5f, 4.6f);

  auto addArm = [&](const char* side, float sgn) {
    const int16_t sh = add((std::string(side) + "Shoulder").c_str(), chest, sgn * 5.f, 25.f, 0.f);
    const int16_t ar = add((std::string(side) + "Arm").c_str(), sh, sgn * 17.f, 0.f, 0.f);
    const int16_t fa = add((std::string(side) + "ForeArm").c_str(), ar, sgn * 28.f, 0.f, 0.f);
    const int16_t ha = add((std::string(side) + "Hand").c_str(), fa, sgn * 26.f, 0.f, 0.f);
    int16_t t = ha;
    for(int k = 1; k <= 3; ++k)
      t = add((std::string(side) + "HandThumb" + std::to_string(k)).c_str(), t, sgn * 3.f, 0.f, 0.f);
    add((std::string(side) + "HandThumbEnd").c_str(), t, sgn * 2.f, 0.f, 0.f);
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
    const int16_t lg = add((std::string(side) + "Leg").c_str(), hips, sgn * 11.f, -9.f, 0.f);
    const int16_t sh = add((std::string(side) + "Shin").c_str(), lg, 0.f, -46.f, 0.f);
    const int16_t ft = add((std::string(side) + "Foot").c_str(), sh, 0.f, -45.f, 0.f);
    const int16_t tb = add((std::string(side) + "ToeBase").c_str(), ft, 0.f, -5.f, 13.f);
    add((std::string(side) + "ToeEnd").c_str(), tb, 0.f, 0.f, 7.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ShinTwist" + std::to_string(k)).c_str(), sh, 0.f, -float(k) * 9.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "LegTwist" + std::to_string(k)).c_str(), lg, 0.f, -float(k) * 9.f, 0.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);
  return h;
  }

struct ClipSpec final {
  const char* name;
  uint32_t    frames;
  uint32_t    flags;
  float       vx;
  float       vz;
  float       yawRate;
  };

void writeSyntheticBankFile(const std::filesystem::path& outPath,
                            const std::vector<ClipSpec>& specs,
                            bool periodicMode) {
  constexpr size_t J = 65;
  constexpr size_t D = MotionMatchBank::FeatDim;

  size_t totalFrames = 0;
  for(const auto& s : specs)
    totalFrames += s.frames;
  const size_t numBlocks = (totalFrames + MotionMatchBank::BlockSize - 1u) / MotionMatchBank::BlockSize;
  const size_t C = specs.size();

  std::vector<float> metaFps = {60.f};
  std::vector<float> clipRanges(C * 2u, 0.f);
  std::vector<float> clipFlags(C, 0.f);
  std::vector<float> rd(totalFrames * 4u, 0.f);
  std::vector<float> hips(totalFrames * 3u, 0.f);
  std::vector<float> quats(totalFrames * J * 4u, 0.f);
  std::vector<float> contacts(totalFrames * 4u, 0.f);
  std::vector<float> featsRaw(totalFrames * D, 0.f);
  std::vector<float> fmean(D, 0.f);
  std::vector<float> fstd(D, 1.f);

  size_t cursor = 0;
  for(size_t ci = 0; ci < C; ++ci) {
    const auto& cs = specs[ci];
    clipRanges[ci * 2u + 0u] = float(cursor);
    clipRanges[ci * 2u + 1u] = float(cs.frames);
    clipFlags[ci] = float(cs.flags);
    for(uint32_t lf = 0; lf < cs.frames; ++lf) {
      const size_t gf = cursor + lf;
      const float phase = float(gf) * 0.1f + float(ci) * 0.7f;
      rd[gf * 4u + 0u] = cs.vx / 60.f;
      rd[gf * 4u + 1u] = 0.f;
      rd[gf * 4u + 2u] = cs.vz / 60.f;
      rd[gf * 4u + 3u] = cs.yawRate / 60.f;
      hips[gf * 3u + 0u] = std::sin(phase) * 2.5f;
      hips[gf * 3u + 1u] = 98.f + std::cos(phase * 2.f) * 3.f;
      hips[gf * 3u + 2u] = 0.f;

      for(size_t j = 0; j < J; ++j) {
        const float ang = 0.18f * std::sin(phase + float(j) * 0.13f);
        const float c = std::cos(ang * 0.5f);
        const float s = std::sin(ang * 0.5f);
        quats[(gf * J + j) * 4u + 0u] = c;
        quats[(gf * J + j) * 4u + 1u] = s * 0.6f;
        quats[(gf * J + j) * 4u + 2u] = s * 0.8f;
        quats[(gf * J + j) * 4u + 3u] = 0.f;
        }
      contacts[gf * 4u + 0u] = (std::sin(phase) >= 0.f) ? 1.f : 0.f;
      contacts[gf * 4u + 1u] = (std::sin(phase - 0.35f) >= 0.f) ? 1.f : 0.f;
      contacts[gf * 4u + 2u] = (std::sin(phase) < 0.f) ? 1.f : 0.f;
      contacts[gf * 4u + 3u] = (std::sin(phase - 0.35f) < 0.f) ? 1.f : 0.f;

      if(periodicMode) {
        for(size_t d = 0; d < D; ++d)
          featsRaw[gf * D + d] = std::sin(float(gf) * 0.1f + float(d) * 0.25f);
        } else {
        const float wob = std::sin(phase) * 6.f;
        const float drift = float(lf) * 0.03f;
        for(size_t k = 0; k < 3; ++k) {
          const float t = 0.2f * float(k + 1);
          const float yaw = cs.yawRate * t;
          featsRaw[gf * D + k * 2u + 0u]      = cs.vx * t + wob * 0.5f;
          featsRaw[gf * D + k * 2u + 1u]      = cs.vz * t + std::cos(phase) * 4.f;
          featsRaw[gf * D + 6u + k * 2u + 0u] = std::sin(yaw);
          featsRaw[gf * D + 6u + k * 2u + 1u] = std::cos(yaw);
          }
        featsRaw[gf * D + 12u] = cs.vx + wob;
        featsRaw[gf * D + 13u] = cs.vz + std::cos(phase) * 8.f;
        featsRaw[gf * D + 14u] = cs.yawRate + std::sin(phase * 0.5f) * 0.08f;
        for(size_t d = 15u; d < D; ++d)
          featsRaw[gf * D + d] = float(ci) * 1.5f +
                                 std::sin(phase + float(d) * 0.37f) * 18.f +
                                 (((d & 1u) != 0u) ? drift : -drift);
        }
      }
    cursor += cs.frames;
    }

  std::vector<float> feats(totalFrames * D, 0.f);
  if(periodicMode) {
    feats = featsRaw;
    } else {
    for(size_t d = 0; d < D; ++d) {
      double sum = 0.0;
      for(size_t f = 0; f < totalFrames; ++f)
        sum += featsRaw[f * D + d];
      const double mean = sum / double(totalFrames);
      double var = 0.0;
      for(size_t f = 0; f < totalFrames; ++f) {
        const double diff = featsRaw[f * D + d] - mean;
        var += diff * diff;
        }
      const double sd = std::max(0.25, std::sqrt(var / double(totalFrames)));
      fmean[d] = float(mean);
      fstd[d]  = float(sd);
      for(size_t f = 0; f < totalFrames; ++f)
        feats[f * D + d] = (featsRaw[f * D + d] - fmean[d]) / fstd[d];
      }
    }

  std::vector<float> bmin(numBlocks * D, std::numeric_limits<float>::max());
  std::vector<float> bmax(numBlocks * D, std::numeric_limits<float>::lowest());
  for(size_t f = 0; f < totalFrames; ++f) {
    const size_t b = f / MotionMatchBank::BlockSize;
    for(size_t d = 0; d < D; ++d) {
      const float v = feats[f * D + d];
      bmin[b * D + d] = std::min(bmin[b * D + d], v);
      bmax[b * D + d] = std::max(bmax[b * D + d], v);
      }
    }

  struct TSpec { const char* name; std::vector<size_t> shape; const std::vector<float>* data; };
  const std::vector<TSpec> tensors = {
    {"meta_fps",       {1},              &metaFps},
    {"clip_ranges",    {C, 2},           &clipRanges},
    {"clip_flags",     {C},              &clipFlags},
    {"root_delta",     {totalFrames, 4}, &rd},
    {"hips_local_pos", {totalFrames, 3}, &hips},
    {"joint_quats",    {totalFrames, J, 4}, &quats},
    {"foot_contacts",  {totalFrames, 4}, &contacts},
    {"features",       {totalFrames, D}, &feats},
    {"feat_mean",      {D},              &fmean},
    {"feat_std",       {D},              &fstd},
    {"block_min",      {numBlocks, D},   &bmin},
    {"block_max",      {numBlocks, D},   &bmax},
    };

  size_t offset = 0;
  std::string hdr = "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"fps\":60.0,"
                    "\"num_clips\":" + std::to_string(C) +
                    ",\"num_frames\":" + std::to_string(totalFrames) +
                    ",\"num_joints\":65,\"block_size\":16,\"bone_names\":[";
  for(size_t j = 0; j < J; ++j) {
    if(j > 0) hdr += ",";
    hdr += std::string("\"") + kBones65[j] + "\"";
    }
  hdr += "],\"clip_names\":[";
  for(size_t ci = 0; ci < C; ++ci) {
    if(ci > 0) hdr += ",";
    hdr += std::string("\"") + specs[ci].name + "\"";
    }
  hdr += "],\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"tensors\":[";
  for(size_t i = 0; i < tensors.size(); ++i) {
    if(i > 0) hdr += ",";
    const size_t nbytes = tensors[i].data->size() * sizeof(float);
    hdr += "{\"name\":\"" + std::string(tensors[i].name) + "\",\"dtype\":\"float32\",\"shape\":[";
    for(size_t s = 0; s < tensors[i].shape.size(); ++s) {
      if(s > 0) hdr += ",";
      hdr += std::to_string(tensors[i].shape[s]);
      }
    hdr += "],\"offset\":" + std::to_string(offset) + ",\"nbytes\":" + std::to_string(nbytes) + "}";
    offset += nbytes;
    }
  hdr += "],\"data_nbytes\":" + std::to_string(offset) + "}\n";

  std::ofstream out(outPath, std::ios::binary);
  out.write(hdr.data(), std::streamsize(hdr.size()));
  for(const auto& sp : tensors)
    out.write(reinterpret_cast<const char*>(sp.data->data()),
              std::streamsize(sp.data->size() * sizeof(float)));
  }

// Verbatim pre-optimization scalar MotionMatcher::step & MotionMatchBank::sampleFramePair oracle.
class BaselineMotionMatcher final {
  public:
    void bind(const MotionMatchBank* bank, const MotionMatchBank::SkeletonMap* map) {
      bankPtr = bank;
      skelMap = map;
      reset();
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

    MotionMatcher::StepResult step(float dtSec, const MotionMatchQuery& query, bool forceSearch = false) {
      MotionMatcher::StepResult res;
      if(bankPtr == nullptr || !bankPtr->isLoaded() || skelMap == nullptr || !skelMap->valid)
        return res;

      const auto tStart = Clock::now();
      const float dt = std::max(0.f, dtSec);
      const float fps = bankPtr->fps();
      const size_t N = bankPtr->frameCount();
      const size_t B = bankPtr->blockCount();

      bool nearClipEnd = false;
      if(curClip >= 0) {
        const auto& c = bankPtr->clip(size_t(curClip));
        const float adv = dt * fps;
        const float prevFrameF = curFrameFloat;
        float nextFrameF = prevFrameF + adv;

        if(c.frameCount <= 1) {
          nextFrameF = 0.f;
          nearClipEnd = (c.flags & MotionMatchBank::Loop) == 0u;
          } else if((c.flags & MotionMatchBank::Loop) != 0u) {
          const float lenF = float(c.frameCount);
          nextFrameF = std::fmod(nextFrameF, lenF);
          if(nextFrameF < 0.f)
            nextFrameF += lenF;
          } else {
          if(nextFrameF >= float(c.frameCount - 1)) {
            nextFrameF = float(c.frameCount - 1);
            nearClipEnd = true;
            }
          }

        if(adv > 0.f && c.frameCount > 0) {
          const uint32_t fA = std::min(uint32_t(prevFrameF), c.frameCount - 1);
          const size_t gfA = size_t(c.startFrame) + size_t(fA);
          const auto rd = bankPtr->rootDelta(gfA);
          res.rootDeltaCm = Tempest::Vec3(rd.dxCm * adv, rd.dyCm * adv, rd.dzCm * adv);
          res.rootYawDeltaRad = rd.dyawRad * adv;
          }

        curFrameFloat = nextFrameF;
        curFrame = std::min(uint32_t(curFrameFloat), c.frameCount - 1);
        curNextFrame = ((c.flags & MotionMatchBank::Loop) != 0u)
                         ? (curFrame + 1) % c.frameCount
                         : std::min(curFrame + 1, c.frameCount - 1);
        curAlpha = curFrameFloat - float(curFrame);
        timeSinceSearch += dt;
        }

      const bool needSearch = (curClip < 0) || forceSearch || query.hasHandoffOverride ||
                              nearClipEnd || (timeSinceSearch >= std::max(0.f, query.searchIntervalS));

      if(needSearch) {
        std::array<float, MotionMatchBank::FeatDim> qRaw{};
        for(size_t i = 0; i < 3; ++i) {
          qRaw[i * 2 + 0]     = query.futurePosCm[i].x;
          qRaw[i * 2 + 1]     = query.futurePosCm[i].y;
          qRaw[6 + i * 2 + 0] = query.futureDir[i].x;
          qRaw[6 + i * 2 + 1] = query.futureDir[i].y;
          }
        if(query.hasHandoffOverride) {
          qRaw[12] = query.handoffPelvisVelCmS.x;
          qRaw[13] = query.handoffPelvisVelCmS.y;
          qRaw[14] = query.handoffYawRateRadS;
          qRaw[15] = query.handoffFootPosCm[0].x;
          qRaw[16] = query.handoffFootPosCm[0].y;
          qRaw[17] = query.handoffFootPosCm[0].z;
          qRaw[18] = query.handoffFootPosCm[1].x;
          qRaw[19] = query.handoffFootPosCm[1].y;
          qRaw[20] = query.handoffFootPosCm[1].z;
          qRaw[21] = query.handoffFootVelCmS[0].x;
          qRaw[22] = query.handoffFootVelCmS[0].y;
          qRaw[23] = query.handoffFootVelCmS[0].z;
          qRaw[24] = query.handoffFootVelCmS[1].x;
          qRaw[25] = query.handoffFootVelCmS[1].y;
          qRaw[26] = query.handoffFootVelCmS[1].z;
          } else {
          qRaw[12] = query.desiredVelCmS.x;
          qRaw[13] = query.desiredVelCmS.y;
          qRaw[14] = query.desiredYawRateRadS;
          if(curClip >= 0) {
            std::array<float, MotionMatchBank::FeatDim> curRaw{};
            const size_t curGf = size_t(bankPtr->clip(size_t(curClip)).startFrame) + size_t(curFrame);
            bankPtr->rawFeatures(curGf, curRaw.data());
            for(size_t d = 15; d < MotionMatchBank::FeatDim; ++d)
              qRaw[d] = curRaw[d];
            }
          }

        const float* mean = bankPtr->featureMean();
        const float* stdv = bankPtr->featureStd();
        std::array<float, MotionMatchBank::FeatDim> qNorm{};
        for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d)
          qNorm[d] = (qRaw[d] - mean[d]) / stdv[d];
        if(!query.hasHandoffOverride && curClip < 0) {
          for(size_t d = 15; d < MotionMatchBank::FeatDim; ++d)
            qNorm[d] = 0.f;
          }

        std::array<float, MotionMatchBank::FeatDim> w{};
        for(size_t d = 0; d < 6; ++d)   w[d] = query.trajPosWeight;
        for(size_t d = 6; d < 12; ++d)  w[d] = query.trajDirWeight;
        for(size_t d = 12; d < 15; ++d) w[d] = query.velWeight;
        for(size_t d = 15; d < 21; ++d) w[d] = query.footPosWeight;
        for(size_t d = 21; d < 27; ++d) w[d] = query.footVelWeight;

        const auto clipAllowed = [&](uint32_t flags) -> bool {
          if((flags & query.forbiddenFlags) != 0u)
            return false;
          if(query.requiredAnyFlags != 0u && (flags & query.requiredAnyFlags) == 0u)
            return false;
          return true;
          };

        const float* feats   = bankPtr->normalizedFeatures();
        const float* bminAll = bankPtr->blockMinPtr();
        const float* bmaxAll = bankPtr->blockMaxPtr();

        float bestCost = std::numeric_limits<float>::infinity();
        int32_t bestClip = -1;
        uint32_t bestLocal = 0;

        float curCursorCost = std::numeric_limits<float>::infinity();
        if(curClip >= 0 && !nearClipEnd) {
          const auto& cc = bankPtr->clip(size_t(curClip));
          if(clipAllowed(cc.flags)) {
            const size_t curGf = size_t(cc.startFrame) + size_t(curFrame);
            const float* row = feats + curGf * MotionMatchBank::FeatDim;
            float cost = 0.f;
            for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
              const float diff = qNorm[d] - row[d];
              cost += w[d] * diff * diff;
              }
            curCursorCost = std::max(0.f, cost - query.sameClipBonus);
            if(!forceSearch && !query.hasHandoffOverride) {
              bestCost  = curCursorCost;
              bestClip  = curClip;
              bestLocal = curFrame;
              }
            }
          }

        const float pruneMargin = std::max(0.f, query.sameClipBonus);

        if(!std::isfinite(bestCost)) {
          const size_t clipCount = bankPtr->clipCount();
          for(size_t ci = 0; ci < clipCount; ++ci) {
            const auto& c = bankPtr->clip(ci);
            if(!clipAllowed(c.flags) || c.frameCount == 0)
              continue;
            const uint32_t lf = (c.frameCount > 3 && (c.flags & MotionMatchBank::Loop) == 0u)
                                    ? (c.frameCount / 2)
                                    : 0u;
            const size_t gf = size_t(c.startFrame) + size_t(lf);
            const float* row = feats + gf * MotionMatchBank::FeatDim;
            float cost = 0.f;
            for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
              const float diff = qNorm[d] - row[d];
              cost += w[d] * diff * diff;
              }
            if(cost < bestCost) {
              bestCost  = cost;
              bestClip  = int32_t(ci);
              bestLocal = lf;
              }
            }
          }

        for(size_t b = 0; b < B; ++b) {
          const uint32_t anyF = bankPtr->blockFlagsOr(b);
          const uint32_t allF = bankPtr->blockFlagsAnd(b);
          if(query.requiredAnyFlags != 0u && (anyF & query.requiredAnyFlags) == 0u)
            continue;
          if((allF & query.forbiddenFlags) != 0u)
            continue;

          const float* bmin = bminAll + b * MotionMatchBank::FeatDim;
          const float* bmax = bmaxAll + b * MotionMatchBank::FeatDim;
          float lb = 0.f;
          const float pruneLimit = bestCost + pruneMargin;
          for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
            const float q = qNorm[d];
            float diff = 0.f;
            if(q < bmin[d])
              diff = bmin[d] - q;
            else if(q > bmax[d])
              diff = q - bmax[d];
            lb += w[d] * diff * diff;
            if(lb >= pruneLimit)
              break;
            }
          if(lb >= pruneLimit)
            continue;

          const size_t fStart = b * MotionMatchBank::BlockSize;
          const size_t fEnd   = std::min(N, fStart + MotionMatchBank::BlockSize);
          for(size_t gf = fStart; gf < fEnd; ++gf) {
            const int32_t ci = bankPtr->frameClipIndex(gf);
            const auto& c = bankPtr->clip(size_t(ci));
            if(!clipAllowed(c.flags))
              continue;
            const uint32_t lf = bankPtr->frameLocalIndex(gf);
            if((c.flags & MotionMatchBank::Loop) == 0u && c.frameCount > 2 && lf + 2 >= c.frameCount)
              continue;

            const float* row = feats + gf * MotionMatchBank::FeatDim;
            float cost = 0.f;
            const float frameLimit = bestCost + pruneMargin;
            for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
              const float diff = qNorm[d] - row[d];
              cost += w[d] * diff * diff;
              if(cost >= frameLimit)
                break;
              }
            if(cost >= frameLimit)
              continue;
            if(curClip >= 0 && ci == curClip && std::abs(int32_t(lf) - int32_t(curFrame)) <= 4)
              cost = std::max(0.f, cost - query.sameClipBonus);

            if(cost + 1.e-4f < bestCost || bestClip < 0) {
              bestCost  = cost;
              bestClip  = ci;
              bestLocal = lf;
              }
            }
          }

        if(bestClip < 0) {
          for(size_t gf = 0; gf < N; ++gf) {
            const int32_t ci = bankPtr->frameClipIndex(gf);
            if(!clipAllowed(bankPtr->clip(size_t(ci)).flags))
              continue;
            const float* row = feats + gf * MotionMatchBank::FeatDim;
            float cost = 0.f;
            for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
              const float diff = qNorm[d] - row[d];
              cost += w[d] * diff * diff;
              }
            if(cost < bestCost) {
              bestCost  = cost;
              bestClip  = ci;
              bestLocal = bankPtr->frameLocalIndex(gf);
              }
            }
          }

        if(bestClip >= 0) {
          const bool didSwitch = (bestClip != curClip) ||
                                 (std::abs(int32_t(bestLocal) - int32_t(curFrame)) > 4);
          if(didSwitch || curClip < 0 || forceSearch || query.hasHandoffOverride) {
            const auto& bc = bankPtr->clip(size_t(bestClip));
            curClip       = bestClip;
            curFrame      = bestLocal;
            curNextFrame  = ((bc.flags & MotionMatchBank::Loop) != 0u)
                              ? (curFrame + 1) % bc.frameCount
                              : std::min(curFrame + 1, bc.frameCount - 1);
            curAlpha      = 0.f;
            curFrameFloat = float(curFrame);
            res.switched  = didSwitch;
            if(dt > 0.f) {
              const size_t gfBest = size_t(bc.startFrame) + size_t(curFrame);
              const auto rd = bankPtr->rootDelta(gfBest);
              const float adv = dt * fps;
              res.rootDeltaCm     = Tempest::Vec3(rd.dxCm * adv, rd.dyCm * adv, rd.dzCm * adv);
              res.rootYawDeltaRad = rd.dyawRad * adv;
              }
            }
          res.matchCost = bestCost;
          } else {
          res.matchCost = curCursorCost;
          }
        timeSinceSearch = 0.f;
        }

      const auto tEnd = Clock::now();
      const double us = std::chrono::duration<double, std::micro>(tEnd - tStart).count();

      if(curClip >= 0) {
        const auto& c = bankPtr->clip(size_t(curClip));
        const size_t gf = size_t(c.startFrame) + size_t(curFrame);
        curContacts         = bankPtr->footContacts(gf);
        res.valid           = true;
        res.clipIndex       = curClip;
        res.frameIndex      = curFrame;
        res.fractionalFrame = curFrameFloat;
        res.footContacts    = curContacts;
        res.lastQueryUs     = us;
        }
      return res;
      }

    static void sampleFramePair(const MotionMatchBank& bank, const MotionMatchBank::SkeletonMap& map,
                                size_t clipIdx, uint32_t f0, uint32_t f1, float alpha,
                                asset::AnimationSample* outSamples, size_t numBones) {
      if(!bank.isLoaded() || !map.valid || outSamples == nullptr || clipIdx >= bank.clipCount() ||
         map.jointToSkelBone.size() != bank.jointCount())
        return;
      const auto& c = bank.clip(clipIdx);
      if(c.frameCount == 0)
        return;
      const size_t copyCount = std::min(numBones, map.bindSamples.size());
      for(size_t b = 0; b < copyCount; ++b)
        outSamples[b] = map.bindSamples[b];
      const uint32_t cf0 = std::min(f0, c.frameCount - 1);
      const uint32_t cf1 = std::min(f1, c.frameCount - 1);
      const size_t gf0 = size_t(c.startFrame) + size_t(cf0);
      const size_t gf1 = size_t(c.startFrame) + size_t(cf1);
      const float a = std::clamp(alpha, 0.f, 1.f);
      const size_t J = bank.jointCount();
      const auto& jq = MotionMatchPerfContractAccess::jointQuats(bank);
      const auto& hp = MotionMatchPerfContractAccess::hipsLocalPos(bank);
      const float* qRow0 = jq.data() + gf0 * J * 4u;
      const float* qRow1 = jq.data() + gf1 * J * 4u;
      for(size_t j = 0; j < J; ++j) {
        const int32_t sb = map.jointToSkelBone[j];
        if(sb < 0 || size_t(sb) >= numBones)
          continue;
        const float* p0 = qRow0 + j * 4u;
        const float* p1 = qRow1 + j * 4u;
        const asset::Quat q0(p0[0], p0[1], p0[2], p0[3]);
        if(a <= 1.e-6f || gf0 == gf1) {
          outSamples[sb].rotation = q0;
          } else {
          const asset::Quat q1(p1[0], p1[1], p1[2], p1[3]);
          outSamples[sb].rotation = slerp(q0, q1, a);
          }
        }
      if(map.hipsBone < numBones) {
        const float* h0 = hp.data() + gf0 * 3u;
        const float* h1 = hp.data() + gf1 * 3u;
        outSamples[map.hipsBone].position = asset::Vec3(
          mixFloat(h0[0], h1[0], a),
          mixFloat(h0[1], h1[1], a),
          mixFloat(h0[2], h1[2], a));
        }
      }

  private:
    const MotionMatchBank*              bankPtr = nullptr;
    const MotionMatchBank::SkeletonMap* skelMap = nullptr;
    int32_t                             curClip = -1;
    uint32_t                            curFrame = 0;
    uint32_t                            curNextFrame = 0;
    float                               curAlpha = 0.f;
    float                               curFrameFloat = 0.f;
    float                               timeSinceSearch = 0.f;
    MotionMatchBank::FootContacts       curContacts{};
  };

std::vector<ClipSpec> makeMultiGaitSpecs(uint32_t scale) {
  using F = MotionMatchBank::ClipFlag;
  return {
    {"idle_a",    120u * scale, F::Loop | F::Idle,           0.f,    0.f,  0.0f},
    {"walk_fwd",  180u * scale, F::Loop | F::Walk,           0.f,  145.f,  0.0f},
    {"walk_arcL", 140u * scale, F::Loop | F::Walk,         -30.f,  135.f, -0.7f},
    {"walk_arcR", 140u * scale, F::Loop | F::Walk,          30.f,  135.f,  0.7f},
    {"run_fwd",   160u * scale, F::Loop | F::Run,            0.f,  410.f,  0.0f},
    {"run_arcL",  120u * scale, F::Loop | F::Run,          -65.f,  380.f, -1.1f},
    {"turn_L90",   60u * scale, F::Turn,                     0.f,   10.f, -2.6f},
    {"turn_R180",  60u * scale, F::Turn,                     0.f,   10.f,  3.6f},
    {"stop_walk",  50u * scale, F::Stop,                     0.f,   25.f,  0.0f},
    {"strafe_L",   90u * scale, F::Loop | F::Strafe,      -125.f,    0.f,  0.0f},
    {"strafe_R",   90u * scale, F::Loop | F::Strafe,       125.f,    0.f,  0.0f},
    {"recover_a",  40u * scale, F::Recover,                  0.f,   10.f,  0.0f},
    {"vault_l",    30u * scale, F::Traversal,                0.f,  180.f,  0.0f},
    };
  }

std::vector<MotionMatchQuery> makeDiverseQueries() {
  std::vector<MotionMatchQuery> out;
  auto add = [&](float vx, float vz, float yaw, uint32_t req, uint32_t forb, float bonus, bool handoff) {
    MotionMatchQuery q;
    for(size_t k = 0; k < 3; ++k) {
      const float t = 0.2f * float(k + 1);
      q.futurePosCm[k] = Tempest::Vec2(vx * t, vz * t);
      q.futureDir[k]   = Tempest::Vec2(std::sin(yaw * t), std::cos(yaw * t));
      }
    q.desiredVelCmS      = Tempest::Vec2(vx, vz);
    q.desiredYawRateRadS = yaw;
    q.requiredAnyFlags   = req;
    q.forbiddenFlags     = forb;
    q.sameClipBonus      = bonus;
    q.hasHandoffOverride = handoff;
    if(handoff) {
      q.handoffPelvisVelCmS = Tempest::Vec2(vx, vz);
      q.handoffYawRateRadS  = yaw;
      q.handoffFootPosCm    = {Tempest::Vec3(-11.f, -50.f, 4.f), Tempest::Vec3(11.f, -50.f, -4.f)};
      q.handoffFootVelCmS   = {Tempest::Vec3(0.f, 0.f, vz * 0.2f), Tempest::Vec3(0.f, 0.f, -vz * 0.2f)};
      }
    out.push_back(q);
    };

  using F = MotionMatchBank::ClipFlag;
  const uint32_t defForb = F::Traversal | F::Recover;
  add(0.f, 0.f, 0.f, 0u, defForb, 0.35f, false);
  add(0.f, 145.f, 0.f, 0u, defForb, 0.35f, false);
  add(-30.f, 135.f, -0.7f, F::Walk, defForb, 0.35f, false);
  add(30.f, 135.f, 0.7f, F::Walk, defForb, 0.0f, false);
  add(0.f, 410.f, 0.f, 0u, defForb, 0.35f, false);
  add(-65.f, 380.f, -1.1f, F::Run | F::Walk, defForb, 0.35f, false);
  add(0.f, 10.f, -2.6f, F::Turn, defForb, 0.35f, false);
  add(0.f, 10.f, 3.6f, F::Turn, defForb, 0.35f, false);
  add(0.f, 25.f, 0.f, F::Stop, defForb, 0.35f, false);
  add(-125.f, 0.f, 0.f, F::Strafe, defForb, 0.35f, false);
  add(125.f, 0.f, 0.f, F::Strafe, defForb, 1.0f, false);
  add(0.f, 10.f, 0.f, F::Recover, F::Traversal, 0.35f, true);
  add(0.f, 180.f, 0.f, F::Traversal, 0u, 0.35f, false);

  std::mt19937 rng(0xC0FFEE42u);
  std::uniform_real_distribution<float> vxDist(-140.f, 140.f);
  std::uniform_real_distribution<float> vzDist(0.f, 440.f);
  std::uniform_real_distribution<float> yawDist(-3.0f, 3.0f);
  for(int i = 0; i < 60; ++i)
    add(vxDist(rng), vzDist(rng), yawDist(rng), 0u, defForb, (i % 4 == 0) ? 0.f : 0.35f, (i % 15 == 0));
  return out;
  }

void checkStepParity(const MotionMatcher::StepResult& opt, const MotionMatcher::StepResult& base,
                     const char* ctx) {
  CHECK(opt.valid == base.valid);
  if(!opt.valid)
    return;
  const float costDiff = std::abs(opt.matchCost - base.matchCost);
  const float costTol  = std::max(1.e-4f, 1.e-5f * std::max(std::abs(opt.matchCost), std::abs(base.matchCost)));
  if(opt.clipIndex != base.clipIndex || opt.frameIndex != base.frameIndex || costDiff > costTol) {
    std::fprintf(stderr,
                 "PARITY FAIL [%s]: opt=(clip=%d frame=%u cost=%.6f switched=%d) "
                 "vs base=(clip=%d frame=%u cost=%.6f switched=%d)\n",
                 ctx,
                 opt.clipIndex, opt.frameIndex, double(opt.matchCost), int(opt.switched),
                 base.clipIndex, base.frameIndex, double(base.matchCost), int(base.switched));
    ++g_failCount;
    return;
    }
  CHECK(opt.switched == base.switched);
  CHECK(std::abs(opt.rootDeltaCm.x - base.rootDeltaCm.x) < 1.e-4f);
  CHECK(std::abs(opt.rootDeltaCm.y - base.rootDeltaCm.y) < 1.e-4f);
  CHECK(std::abs(opt.rootDeltaCm.z - base.rootDeltaCm.z) < 1.e-4f);
  CHECK(std::abs(opt.rootYawDeltaRad - base.rootYawDeltaRad) < 1.e-5f);
  CHECK(opt.footContacts.leftHeel  == base.footContacts.leftHeel);
  CHECK(opt.footContacts.leftToe   == base.footContacts.leftToe);
  CHECK(opt.footContacts.rightHeel == base.footContacts.rightHeel);
  CHECK(opt.footContacts.rightToe  == base.footContacts.rightToe);
  }

// Explicit contract for exact ties (earlier global frame wins deterministically) and
// hysteresis near-ties (< 1e-4f improvement does not flip the winner).
void testIntentionalTieParity(const std::filesystem::path& tmpDir, const Skeleton& skel) {
  constexpr size_t J = 65;
  constexpr size_t D = MotionMatchBank::FeatDim;
  constexpr size_t N = 48; // 3 blocks
  constexpr size_t B = (N + MotionMatchBank::BlockSize - 1u) / MotionMatchBank::BlockSize;

  std::vector<float> metaFps = {60.f};
  std::vector<float> clipRanges = {0.f, 24.f, 24.f, 24.f};
  std::vector<float> clipFlags  = {
    float(MotionMatchBank::Loop | MotionMatchBank::Walk),
    float(MotionMatchBank::Loop | MotionMatchBank::Walk),
    };
  std::vector<float> rd(N * 4u, 0.f);
  std::vector<float> hips(N * 3u, 0.f);
  std::vector<float> quats(N * J * 4u, 0.f);
  std::vector<float> contacts(N * 4u, 0.f);
  std::vector<float> feats(N * D, 5.f);
  std::vector<float> fmean(D, 0.f);
  std::vector<float> fstd(D, 1.f);

  for(size_t f = 0; f < N; ++f) {
    rd[f * 4u + 2u] = 2.f + float(f) * 0.01f;
    hips[f * 3u + 1u] = 98.f;
    for(size_t j = 0; j < J; ++j)
      quats[(f * J + j) * 4u + 0u] = 1.f;
    contacts[f * 4u + 0u] = ((f & 1u) == 0u) ? 1.f : 0.f;
    contacts[f * 4u + 1u] = ((f & 2u) != 0u) ? 1.f : 0.f;
    contacts[f * 4u + 2u] = ((f & 4u) != 0u) ? 1.f : 0.f;
    contacts[f * 4u + 3u] = ((f & 8u) != 0u) ? 1.f : 0.f;
    }

  // Case A: exact tie between clip 0 frame 5 (gf=5) and clip 1 frame 5 (gf=29): both all-zero.
  for(size_t d = 0; d < D; ++d) {
    feats[5u * D + d]  = 0.f;
    feats[29u * D + d] = 0.f;
    }
  // Case B: near-tie within 1e-4f epsilon: gf=10 has dist^2 = 1.00004f, gf=34 has dist^2 = 1.00000f
  // against target (10, 0, ..., 0) -> gf=10 wins because 1.00000 + 1e-4 >= 1.00004.
  for(size_t d = 0; d < D; ++d) {
    feats[10u * D + d] = 0.f;
    feats[34u * D + d] = 0.f;
    }
  feats[10u * D + 0u] = 10.f - std::sqrt(1.00004f);
  feats[34u * D + 0u] = 10.f - 1.f;

  std::vector<float> bmin(B * D, std::numeric_limits<float>::max());
  std::vector<float> bmax(B * D, std::numeric_limits<float>::lowest());
  for(size_t f = 0; f < N; ++f) {
    const size_t b = f / MotionMatchBank::BlockSize;
    for(size_t d = 0; d < D; ++d) {
      bmin[b * D + d] = std::min(bmin[b * D + d], feats[f * D + d]);
      bmax[b * D + d] = std::max(bmax[b * D + d], feats[f * D + d]);
      }
    }

  struct TSpec { const char* name; std::vector<size_t> shape; const std::vector<float>* data; };
  const std::vector<TSpec> tensors = {
    {"meta_fps",       {1},     &metaFps},
    {"clip_ranges",    {2, 2},  &clipRanges},
    {"clip_flags",     {2},     &clipFlags},
    {"root_delta",     {N, 4},  &rd},
    {"hips_local_pos", {N, 3},  &hips},
    {"joint_quats",    {N, J, 4}, &quats},
    {"foot_contacts",  {N, 4},  &contacts},
    {"features",       {N, D},  &feats},
    {"feat_mean",      {D},     &fmean},
    {"feat_std",       {D},     &fstd},
    {"block_min",      {B, D},  &bmin},
    {"block_max",      {B, D},  &bmax},
    };
  size_t offset = 0;
  std::string hdr = "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"fps\":60.0,"
                    "\"num_clips\":2,\"num_frames\":48,\"num_joints\":65,\"block_size\":16,\"bone_names\":[";
  for(size_t j = 0; j < J; ++j) {
    if(j > 0) hdr += ",";
    hdr += std::string("\"") + kBones65[j] + "\"";
    }
  hdr += "],\"clip_names\":[\"tie_a\",\"tie_b\"],\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"tensors\":[";
  for(size_t i = 0; i < tensors.size(); ++i) {
    if(i > 0) hdr += ",";
    const size_t nbytes = tensors[i].data->size() * sizeof(float);
    hdr += "{\"name\":\"" + std::string(tensors[i].name) + "\",\"dtype\":\"float32\",\"shape\":[";
    for(size_t s = 0; s < tensors[i].shape.size(); ++s) {
      if(s > 0) hdr += ",";
      hdr += std::to_string(tensors[i].shape[s]);
      }
    hdr += "],\"offset\":" + std::to_string(offset) + ",\"nbytes\":" + std::to_string(nbytes) + "}";
    offset += nbytes;
    }
  hdr += "],\"data_nbytes\":" + std::to_string(offset) + "}\n";

  const auto path = tmpDir / "_mm_perf_ties.parkourclips";
  {
    std::ofstream out(path, std::ios::binary);
    out.write(hdr.data(), std::streamsize(hdr.size()));
    for(const auto& sp : tensors)
      out.write(reinterpret_cast<const char*>(sp.data->data()),
                std::streamsize(sp.data->size() * sizeof(float)));
  }

  MotionMatchBank bank;
  CHECK(bank.load(path));
  std::filesystem::remove(path);

  MotionMatcher opt;
  CHECK(opt.bind(&bank, skel));
  BaselineMotionMatcher base;
  base.bind(&bank, &opt.skeletonMap());

  // Exact tie: query all-zero with unit weights -> earlier global frame (clip 0, frame 5) must win.
  {
    MotionMatchQuery q;
    q.futureDir = {Tempest::Vec2(0.f, 0.f), Tempest::Vec2(0.f, 0.f), Tempest::Vec2(0.f, 0.f)};
    q.trajPosWeight = 1.f; q.trajDirWeight = 1.f; q.velWeight = 1.f;
    q.footPosWeight = 1.f; q.footVelWeight = 1.f;
    const auto ro = opt.step(1.f / 60.f, q, true);
    const auto rb = base.step(1.f / 60.f, q, true);
    checkStepParity(ro, rb, "exact-tie");
    CHECK(ro.clipIndex == 0 && ro.frameIndex == 5u);
  }

  // Hysteresis near-tie (< 1e-4f): query (10, 0, ...) -> earlier frame (clip 0, frame 10) must hold.
  {
    opt.reset();
    base.reset();
    MotionMatchQuery q;
    q.futurePosCm[0] = Tempest::Vec2(10.f, 0.f);
    q.futureDir = {Tempest::Vec2(0.f, 0.f), Tempest::Vec2(0.f, 0.f), Tempest::Vec2(0.f, 0.f)};
    q.trajPosWeight = 1.f; q.trajDirWeight = 1.f; q.velWeight = 1.f;
    q.footPosWeight = 1.f; q.footVelWeight = 1.f;
    const auto ro = opt.step(1.f / 60.f, q, true);
    const auto rb = base.step(1.f / 60.f, q, true);
    checkStepParity(ro, rb, "hysteresis-near-tie");
    CHECK(ro.clipIndex == 0 && ro.frameIndex == 10u);
  }
  }

void testSmallPartialAndEdgeClips(const std::filesystem::path& tmpDir, const Skeleton& skel) {
  using F = MotionMatchBank::ClipFlag;
  // Non-multiple-of-16 total frames (1 + 2 + 3 + 4 + 25 + 70 = 105 frames -> 7 blocks < 16 -> 0 super-blocks).
  const std::vector<ClipSpec> smallSpecs = {
    {"single_f",  1u, F::Stop,           0.f,  10.f, 0.f},
    {"two_f",     2u, F::Stop,           0.f,  20.f, 0.f},
    {"three_f",   3u, F::Turn,           0.f,   5.f, 2.f},
    {"four_f",    4u, F::Turn,           0.f,   5.f, -2.f},
    {"short_nl", 25u, F::Recover,        0.f,  15.f, 0.f},
    {"walk_70",  70u, F::Loop | F::Walk, 0.f, 140.f, 0.f},
    };
  const auto path = tmpDir / "_mm_perf_small.parkourclips";
  writeSyntheticBankFile(path, smallSpecs, false);

  MotionMatchBank bank;
  CHECK(bank.load(path));
  std::filesystem::remove(path);
  MotionMatchPerfContractAccess::verifyBankTables(bank, "small-105");
  CHECK(bank.superBlockCount() == 0);

  MotionMatcher opt;
  CHECK(opt.bind(&bank, skel));
  BaselineMotionMatcher base;
  base.bind(&bank, &opt.skeletonMap());

  const auto queries = makeDiverseQueries();
  for(const auto& q : queries) {
    opt.reset();
    base.reset();
    const auto ro = opt.step(1.f / 60.f, q, true);
    const auto rb = base.step(1.f / 60.f, q, true);
    checkStepParity(ro, rb, "small-single");
    }

  // Test non-looping clip reaching end and re-searching cleanly.
  {
    opt.reset();
    base.reset();
    MotionMatchQuery q;
    q.requiredAnyFlags = F::Recover;
    q.forbiddenFlags   = 0u;
    q.searchIntervalS  = 10.f; // force playback until nearClipEnd
    for(int step = 0; step < 35; ++step) {
      const auto ro = opt.step(1.f / 60.f, q, false);
      const auto rb = base.step(1.f / 60.f, q, false);
      checkStepParity(ro, rb, "small-nonloop-end");
      }
  }
  }

void testMultiGaitParityAndCopyMove(const std::filesystem::path& tmpDir, const Skeleton& skel,
                                    MotionMatchBank& outLargeBank) {
  // 8x scale = 10,240 frames (640 blocks -> 160 super-blocks).
  const auto specs = makeMultiGaitSpecs(8u);
  const auto path  = tmpDir / "_mm_perf_multigait10k.parkourclips";
  writeSyntheticBankFile(path, specs, false);

  CHECK(outLargeBank.load(path));
  std::filesystem::remove(path);
  MotionMatchPerfContractAccess::verifyBankTables(outLargeBank, "multigait-10240");
  CHECK(outLargeBank.frameCount() == 10240u);
  CHECK(outLargeBank.blockCount() == 640u);
  CHECK(outLargeBank.superBlockCount() == 160u);

  // Copy/move/clear integrity of MotionMatchBank padded tables & super-blocks.
  {
    MotionMatchBank copyCtor(outLargeBank);
    MotionMatchPerfContractAccess::verifyBankTables(copyCtor, "copy-ctor");
    MotionMatchBank copyAssign;
    copyAssign = copyCtor;
    MotionMatchPerfContractAccess::verifyBankTables(copyAssign, "copy-assign");
    MotionMatchBank moveCtor(std::move(copyCtor));
    MotionMatchPerfContractAccess::verifyBankTables(moveCtor, "move-ctor");
    MotionMatchPerfContractAccess::verifyBankTables(copyCtor, "moved-from-ctor");
    MotionMatchBank moveAssign;
    moveAssign = std::move(copyAssign);
    MotionMatchPerfContractAccess::verifyBankTables(moveAssign, "move-assign");
    MotionMatchPerfContractAccess::verifyBankTables(copyAssign, "moved-from-assign");
    moveAssign.clear();
    MotionMatchPerfContractAccess::verifyBankTables(moveAssign, "cleared");
  }

  MotionMatcher opt;
  CHECK(opt.bind(&outLargeBank, skel));
  BaselineMotionMatcher base;
  base.bind(&outLargeBank, &opt.skeletonMap());

  // 1. Fresh forceSearch parity across all diverse queries.
  const auto queries = makeDiverseQueries();
  for(const auto& q : queries) {
    opt.reset();
    base.reset();
    const auto ro = opt.step(1.f / 60.f, q, true);
    const auto rb = base.step(1.f / 60.f, q, true);
    checkStepParity(ro, rb, "multigait-force");
    }

  // 2. Continuous 36-frame locomotion sequence (mix of non-search playback ticks + periodic searches).
  {
    opt.reset();
    base.reset();
    MotionMatchQuery q;
    q.futurePosCm = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};
    q.desiredVelCmS = Tempest::Vec2(0.f, 145.f);
    q.searchIntervalS = 0.10f; // search every 6 frames at 60 Hz
    double savedLastUs = 0.0;
    for(int t = 0; t < 36; ++t) {
      if(t == 18) {
        q.futurePosCm = {Tempest::Vec2(0.f, 82.f), Tempest::Vec2(0.f, 164.f), Tempest::Vec2(0.f, 246.f)};
        q.desiredVelCmS = Tempest::Vec2(0.f, 410.f);
        }
      const auto ro = opt.step(1.f / 60.f, q, false);
      const auto rb = base.step(1.f / 60.f, q, false);
      checkStepParity(ro, rb, "multigait-sequence");
      if(t == 0) {
        CHECK(ro.lastQueryUs > 0.0);
        savedLastUs = opt.lastQueryUs();
        }
      else if(t == 1) {
        // Non-search playback frame skips clock_gettime, sets res.lastQueryUs == 0.0,
        // and preserves matcher.lastQueryUs() from the previous search.
        CHECK(ro.lastQueryUs == 0.0);
        CHECK(opt.lastQueryUs() == savedLastUs);
        }
      }
  }

  // 3. Bit-for-bit sampleFramePair parity across all alpha edge cases.
  {
    const auto& map = opt.skeletonMap();
    const size_t nBones = skel.nodes.size();
    std::vector<asset::AnimationSample> sOpt(nBones), sBase(nBones);
    const float alphas[] = {0.f, 1.e-7f, 0.001f, 0.25f, 0.5f, 0.999999f, 1.f};
    for(size_t ci = 0; ci < outLargeBank.clipCount(); ++ci) {
      const uint32_t f0 = 7u;
      const uint32_t f1 = 8u;
      for(float a : alphas) {
        outLargeBank.sampleFramePair(map, ci, f0, f1, a, sOpt.data(), nBones);
        BaselineMotionMatcher::sampleFramePair(outLargeBank, map, ci, f0, f1, a, sBase.data(), nBones);
        for(size_t b = 0; b < nBones; ++b)
          CHECK(sampleBitsEqual(sOpt[b], sBase[b]));
        }
      // Same frame f0 == f1 with non-zero alpha.
      outLargeBank.sampleFramePair(map, ci, f0, f0, 0.42f, sOpt.data(), nBones);
      BaselineMotionMatcher::sampleFramePair(outLargeBank, map, ci, f0, f0, 0.42f, sBase.data(), nBones);
      for(size_t b = 0; b < nBones; ++b)
        CHECK(sampleBitsEqual(sOpt[b], sBase[b]));
      }
  }

  // 4. Zero heap allocations on steady-state step() (search & non-search), samplePose(), sampleClipAt().
  if(kAllocCountingEnabled) {
    std::vector<asset::AnimationSample> poseBuf(skel.nodes.size());
    MotionMatchQuery q = queries[1];
    q.searchIntervalS = 0.10f;
    // Prime once before counting.
    opt.step(1.f / 60.f, q, true);
    opt.samplePose(poseBuf.data(), poseBuf.size());

    ScopedAllocCounter ac;
    for(int i = 0; i < 60; ++i) {
      opt.step(1.f / 60.f, queries[size_t(i) % queries.size()], (i % 3 == 0));
      opt.samplePose(poseBuf.data(), poseBuf.size());
      }
    opt.sampleClipAt(0, 0.33f, poseBuf.data(), poseBuf.size());
    CHECK(ac.count() == 0);
    if(ac.count() != 0) {
      std::fprintf(stderr, "Expected 0 allocs in steady-state MotionMatcher, got %llu (%llu B)\n",
                   static_cast<unsigned long long>(ac.count()),
                   static_cast<unsigned long long>(ac.bytes()));
      }
    }
  }

struct BenchStats final {
  double p50 = 0.0;
  double p95 = 0.0;
  };

BenchStats summarize(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  return {samples[n / 2u], samples[(n * 95u) / 100u]};
  }

volatile uint64_t g_sink = 0;

inline void mixSink(uint64_t v) noexcept {
  g_sink = g_sink ^ v;
  }

template <class FnA, class FnB>
void runPairedABBA(const char* label, int rounds, FnA&& runBase, FnB&& runFast) {
  mixSink(runBase());
  mixSink(runFast());

  std::vector<double> baseUs, fastUs;
  baseUs.reserve(static_cast<size_t>(rounds) * 2u);
  fastUs.reserve(static_cast<size_t>(rounds) * 2u);

  for(int r = 0; r < rounds; ++r) {
    auto measure = [](auto&& fn) {
      const auto t0 = Clock::now();
      const uint64_t acc = fn();
      const auto t1 = Clock::now();
      mixSink(acc);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    baseUs.push_back(measure(runBase));
    fastUs.push_back(measure(runFast));
    fastUs.push_back(measure(runFast));
    baseUs.push_back(measure(runBase));
    }

  const auto bs = summarize(std::move(baseUs));
  const auto fs = summarize(std::move(fastUs));
  const double ratio = (fs.p50 > 0.0) ? (bs.p50 / fs.p50) : 0.0;
  std::printf("BENCH %-34s base p50=%8.1f us (p95=%8.1f) | opt p50=%8.1f us (p95=%8.1f) | speedup=%5.2fx\n",
              label, bs.p50, bs.p95, fs.p50, fs.p95, ratio);
  }

void runBenchmarks(const std::filesystem::path& tmpDir, const Skeleton& skel,
                   const MotionMatchBank& multiGaitBank) {
  std::puts("=== Synthetic paired A/B/B/A microbenchmarks (isolated MotionMatcher, not full-frame) ===");

  // 1. Multi-gait 10,240-frame search (200 varied queries, forceSearch=true).
  {
    MotionMatcher opt;
    CHECK(opt.bind(&multiGaitBank, skel));
    BaselineMotionMatcher base;
    base.bind(&multiGaitBank, &opt.skeletonMap());

    const auto baseQueries = makeDiverseQueries();
    std::vector<MotionMatchQuery> batch;
    batch.reserve(200);
    for(size_t i = 0; i < 200; ++i)
      batch.push_back(baseQueries[i % baseQueries.size()]);

    runPairedABBA("search_multigait_10240_200q", 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const auto& q : batch) {
          const auto r = base.step(1.f / 60.f, q, true);
          acc += uint64_t(r.frameIndex) + uint64_t(r.clipIndex & 0xFF);
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const auto& q : batch) {
          const auto r = opt.step(1.f / 60.f, q, true);
          acc += uint64_t(r.frameIndex) + uint64_t(r.clipIndex & 0xFF);
          }
        return acc;
        });
  }

  // 2. Periodic single-clip 10,240-frame search (mirrors scale_10240_frames in motionmatch_contract).
  {
    const auto perPath = tmpDir / "_mm_perf_periodic10k.parkourclips";
    writeSyntheticBankFile(perPath, {{"stress_walk", 10240u, MotionMatchBank::Loop | MotionMatchBank::Walk, 0.f, 144.f, 0.f}}, true);
    MotionMatchBank perBank;
    CHECK(perBank.load(perPath));
    std::filesystem::remove(perPath);

    MotionMatcher opt;
    CHECK(opt.bind(&perBank, skel));
    BaselineMotionMatcher base;
    base.bind(&perBank, &opt.skeletonMap());

    std::vector<MotionMatchQuery> batch(200);
    for(size_t it = 0; it < batch.size(); ++it) {
      batch[it].desiredVelCmS = {0.f, 150.f};
      batch[it].futurePosCm[0].x = std::sin(float(it) * 0.1f) * 20.f;
      batch[it].futurePosCm[2].y = 80.f + float(it % 10u) * 5.f;
      }

    runPairedABBA("search_periodic_10240_200q", 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const auto& q : batch) {
          const auto r = base.step(1.f / 60.f, q, true);
          acc += uint64_t(r.frameIndex);
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const auto& q : batch) {
          const auto r = opt.step(1.f / 60.f, q, true);
          acc += uint64_t(r.frameIndex);
          }
        return acc;
        });
  }

  // 3. Non-search playback ticks (10,000 ticks without searchInterval expiry).
  {
    MotionMatcher opt;
    CHECK(opt.bind(&multiGaitBank, skel));
    BaselineMotionMatcher base;
    base.bind(&multiGaitBank, &opt.skeletonMap());

    MotionMatchQuery q;
    q.desiredVelCmS = {0.f, 145.f};
    q.searchIntervalS = 1e6f; // playback only after initial seed
    opt.step(1.f / 60.f, q, true);
    base.step(1.f / 60.f, q, true);

    runPairedABBA("step_playback_nosearch_10k", 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(int i = 0; i < 10000; ++i) {
          const auto r = base.step(1.f / 60.f, q, false);
          acc += r.frameIndex;
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(int i = 0; i < 10000; ++i) {
          const auto r = opt.step(1.f / 60.f, q, false);
          acc += r.frameIndex;
          }
        return acc;
        });
  }

  // 4. sampleFramePair (alpha = 0.f and alpha = 0.37f, 65 joints -> 110 bones).
  {
    MotionMatcher opt;
    CHECK(opt.bind(&multiGaitBank, skel));
    const auto& map = opt.skeletonMap();
    std::vector<asset::AnimationSample> out(skel.nodes.size());

    runPairedABBA("sampleFramePair_a0_2000", 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(int i = 0; i < 2000; ++i) {
          BaselineMotionMatcher::sampleFramePair(multiGaitBank, map, 1, uint32_t(i % 100), uint32_t((i + 1) % 100),
                                                 0.f, out.data(), out.size());
          acc += uint64_t(out[1].rotation.w > 0.f);
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(int i = 0; i < 2000; ++i) {
          multiGaitBank.sampleFramePair(map, 1, uint32_t(i % 100), uint32_t((i + 1) % 100),
                                        0.f, out.data(), out.size());
          acc += uint64_t(out[1].rotation.w > 0.f);
          }
        return acc;
        });

    runPairedABBA("sampleFramePair_slerp_2000", 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(int i = 0; i < 2000; ++i) {
          BaselineMotionMatcher::sampleFramePair(multiGaitBank, map, 1, uint32_t(i % 100), uint32_t((i + 1) % 100),
                                                 0.37f, out.data(), out.size());
          acc += uint64_t(out[1].rotation.w > 0.f);
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(int i = 0; i < 2000; ++i) {
          multiGaitBank.sampleFramePair(map, 1, uint32_t(i % 100), uint32_t((i + 1) % 100),
                                        0.37f, out.data(), out.size());
          acc += uint64_t(out[1].rotation.w > 0.f);
          }
        return acc;
        });
  }
  }

} // namespace

int main() {
#if defined(_WIN32)
  const unsigned long pid = static_cast<unsigned long>(_getpid());
#else
  const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
  const auto tmpDir = std::filesystem::temp_directory_path() / ("gothic_mm_perf_" + std::to_string(pid));
  std::filesystem::create_directories(tmpDir);

  const Skeleton skel(buildSyntheticXSoma110(), nullptr, "HUM_RIG_SOMA.MDH");
  MotionMatchBank multiGaitBank;

  testSmallPartialAndEdgeClips(tmpDir, skel);
  testIntentionalTieParity(tmpDir, skel);
  testMultiGaitParityAndCopyMove(tmpDir, skel, multiGaitBank);
  runBenchmarks(tmpDir, skel, multiGaitBank);

  std::error_code ec;
  std::filesystem::remove_all(tmpDir, ec);

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-motionmatch-perf-contract: %d failure(s)\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("PASS gothic-motionmatch-perf-contract");
  return EXIT_SUCCESS;
  }
