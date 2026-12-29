#include "motionmatch.h"

#include "animmath.h"
#include "ikmath.h"
#include "nets/smallnet.h"
#include "skeleton.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#  include <emmintrin.h>
#  define GOTHIC_MM_SIMD_SSE2 1
#  define GOTHIC_MM_SIMD_NEON 0
#elif defined(__ARM_NEON) || defined(__aarch64__)
#  include <arm_neon.h>
#  define GOTHIC_MM_SIMD_SSE2 0
#  define GOTHIC_MM_SIMD_NEON 1
#else
#  define GOTHIC_MM_SIMD_SSE2 0
#  define GOTHIC_MM_SIMD_NEON 0
#endif

static_assert(std::is_trivially_copyable_v<asset::AnimationSample>,
              "AnimationSample must be trivially copyable for fast bind-pose memcpy");

namespace {

#if GOTHIC_MM_SIMD_SSE2
struct SimdQuery28 final {
  __m128 q[7];
  __m128 w[7];

  void load(const float* qNorm28, const float* weights28) noexcept {
    for(size_t i = 0; i < 7; ++i) {
      q[i] = _mm_loadu_ps(qNorm28 + i * 4);
      w[i] = _mm_loadu_ps(weights28 + i * 4);
      }
    }
  };

inline float hsum4(__m128 v) noexcept {
  __m128 shuf = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1));
  __m128 sums = _mm_add_ps(v, shuf);
  shuf        = _mm_movehl_ps(shuf, sums);
  sums        = _mm_add_ss(sums, shuf);
  return _mm_cvtss_f32(sums);
  }

// Two-stage branchless 4-wide SSE2 AABB lower bound (dims 0..15 early exit, then 16..27).
inline bool blockPruned28(const SimdQuery28& sq, const float* bmin, const float* bmax, float limit) noexcept {
  const __m128 zero = _mm_setzero_ps();
  const __m128 d0 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 0),  sq.q[0]),
                                                _mm_sub_ps(sq.q[0], _mm_loadu_ps(bmax + 0))));
  const __m128 d1 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 4),  sq.q[1]),
                                                _mm_sub_ps(sq.q[1], _mm_loadu_ps(bmax + 4))));
  const __m128 d2 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 8),  sq.q[2]),
                                                _mm_sub_ps(sq.q[2], _mm_loadu_ps(bmax + 8))));
  const __m128 d3 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 12), sq.q[3]),
                                                _mm_sub_ps(sq.q[3], _mm_loadu_ps(bmax + 12))));
  const __m128 a0 = _mm_add_ps(_mm_mul_ps(sq.w[0], _mm_mul_ps(d0, d0)),
                               _mm_mul_ps(sq.w[2], _mm_mul_ps(d2, d2)));
  const __m128 a1 = _mm_add_ps(_mm_mul_ps(sq.w[1], _mm_mul_ps(d1, d1)),
                               _mm_mul_ps(sq.w[3], _mm_mul_ps(d3, d3)));
  const float lb1 = hsum4(_mm_add_ps(a0, a1));
  if(lb1 >= limit)
    return true;

  const __m128 d4 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 16), sq.q[4]),
                                                _mm_sub_ps(sq.q[4], _mm_loadu_ps(bmax + 16))));
  const __m128 d5 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 20), sq.q[5]),
                                                _mm_sub_ps(sq.q[5], _mm_loadu_ps(bmax + 20))));
  const __m128 d6 = _mm_max_ps(zero, _mm_max_ps(_mm_sub_ps(_mm_loadu_ps(bmin + 24), sq.q[6]),
                                                _mm_sub_ps(sq.q[6], _mm_loadu_ps(bmax + 24))));
  const __m128 a4 = _mm_add_ps(_mm_mul_ps(sq.w[4], _mm_mul_ps(d4, d4)),
                               _mm_mul_ps(sq.w[5], _mm_mul_ps(d5, d5)));
  const float lb2 = lb1 + hsum4(_mm_add_ps(a4, _mm_mul_ps(sq.w[6], _mm_mul_ps(d6, d6))));
  return lb2 >= limit;
  }

// Two-stage branchless 4-wide SSE2 weighted squared distance.
inline float frameDistSq28(const SimdQuery28& sq, const float* row, float limit) noexcept {
  const __m128 d0 = _mm_sub_ps(sq.q[0], _mm_loadu_ps(row + 0));
  const __m128 d1 = _mm_sub_ps(sq.q[1], _mm_loadu_ps(row + 4));
  const __m128 d2 = _mm_sub_ps(sq.q[2], _mm_loadu_ps(row + 8));
  const __m128 d3 = _mm_sub_ps(sq.q[3], _mm_loadu_ps(row + 12));
  const __m128 a0 = _mm_add_ps(_mm_mul_ps(sq.w[0], _mm_mul_ps(d0, d0)),
                               _mm_mul_ps(sq.w[2], _mm_mul_ps(d2, d2)));
  const __m128 a1 = _mm_add_ps(_mm_mul_ps(sq.w[1], _mm_mul_ps(d1, d1)),
                               _mm_mul_ps(sq.w[3], _mm_mul_ps(d3, d3)));
  const float c1 = hsum4(_mm_add_ps(a0, a1));
  if(c1 >= limit)
    return c1;

  const __m128 d4 = _mm_sub_ps(sq.q[4], _mm_loadu_ps(row + 16));
  const __m128 d5 = _mm_sub_ps(sq.q[5], _mm_loadu_ps(row + 20));
  const __m128 d6 = _mm_sub_ps(sq.q[6], _mm_loadu_ps(row + 24));
  const __m128 a4 = _mm_add_ps(_mm_mul_ps(sq.w[4], _mm_mul_ps(d4, d4)),
                               _mm_mul_ps(sq.w[5], _mm_mul_ps(d5, d5)));
  return c1 + hsum4(_mm_add_ps(a4, _mm_mul_ps(sq.w[6], _mm_mul_ps(d6, d6))));
  }

inline float frameDistSqFull28(const SimdQuery28& sq, const float* row) noexcept {
  return frameDistSq28(sq, row, std::numeric_limits<float>::infinity());
  }
#elif GOTHIC_MM_SIMD_NEON
struct SimdQuery28 final {
  float32x4_t q[7];
  float32x4_t w[7];

  void load(const float* qNorm28, const float* weights28) noexcept {
    for(size_t i = 0; i < 7; ++i) {
      q[i] = vld1q_f32(qNorm28 + i * 4);
      w[i] = vld1q_f32(weights28 + i * 4);
      }
    }
  };

inline float hsum4(float32x4_t v) noexcept {
#if defined(__aarch64__)
  return vaddvq_f32(v);
#else
  const float32x2_t sum = vadd_f32(vget_low_f32(v), vget_high_f32(v));
  return vget_lane_f32(vpadd_f32(sum, sum), 0);
#endif
  }

inline bool blockPruned28(const SimdQuery28& sq, const float* bmin, const float* bmax, float limit) noexcept {
  const float32x4_t zero = vdupq_n_f32(0.f);
  const float32x4_t d0 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 0),  sq.q[0]),
                                                   vsubq_f32(sq.q[0], vld1q_f32(bmax + 0))));
  const float32x4_t d1 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 4),  sq.q[1]),
                                                   vsubq_f32(sq.q[1], vld1q_f32(bmax + 4))));
  const float32x4_t d2 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 8),  sq.q[2]),
                                                   vsubq_f32(sq.q[2], vld1q_f32(bmax + 8))));
  const float32x4_t d3 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 12), sq.q[3]),
                                                   vsubq_f32(sq.q[3], vld1q_f32(bmax + 12))));
  const float32x4_t a0 = vmlaq_f32(vmulq_f32(sq.w[0], vmulq_f32(d0, d0)), sq.w[2], vmulq_f32(d2, d2));
  const float32x4_t a1 = vmlaq_f32(vmulq_f32(sq.w[1], vmulq_f32(d1, d1)), sq.w[3], vmulq_f32(d3, d3));
  const float lb1 = hsum4(vaddq_f32(a0, a1));
  if(lb1 >= limit)
    return true;

  const float32x4_t d4 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 16), sq.q[4]),
                                                   vsubq_f32(sq.q[4], vld1q_f32(bmax + 16))));
  const float32x4_t d5 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 20), sq.q[5]),
                                                   vsubq_f32(sq.q[5], vld1q_f32(bmax + 20))));
  const float32x4_t d6 = vmaxq_f32(zero, vmaxq_f32(vsubq_f32(vld1q_f32(bmin + 24), sq.q[6]),
                                                   vsubq_f32(sq.q[6], vld1q_f32(bmax + 24))));
  const float32x4_t a4 = vmlaq_f32(vmulq_f32(sq.w[4], vmulq_f32(d4, d4)), sq.w[5], vmulq_f32(d5, d5));
  const float lb2 = lb1 + hsum4(vmlaq_f32(a4, sq.w[6], vmulq_f32(d6, d6)));
  return lb2 >= limit;
  }

inline float frameDistSq28(const SimdQuery28& sq, const float* row, float limit) noexcept {
  const float32x4_t d0 = vsubq_f32(sq.q[0], vld1q_f32(row + 0));
  const float32x4_t d1 = vsubq_f32(sq.q[1], vld1q_f32(row + 4));
  const float32x4_t d2 = vsubq_f32(sq.q[2], vld1q_f32(row + 8));
  const float32x4_t d3 = vsubq_f32(sq.q[3], vld1q_f32(row + 12));
  const float32x4_t a0 = vmlaq_f32(vmulq_f32(sq.w[0], vmulq_f32(d0, d0)), sq.w[2], vmulq_f32(d2, d2));
  const float32x4_t a1 = vmlaq_f32(vmulq_f32(sq.w[1], vmulq_f32(d1, d1)), sq.w[3], vmulq_f32(d3, d3));
  const float c1 = hsum4(vaddq_f32(a0, a1));
  if(c1 >= limit)
    return c1;

  const float32x4_t d4 = vsubq_f32(sq.q[4], vld1q_f32(row + 16));
  const float32x4_t d5 = vsubq_f32(sq.q[5], vld1q_f32(row + 20));
  const float32x4_t d6 = vsubq_f32(sq.q[6], vld1q_f32(row + 24));
  const float32x4_t a4 = vmlaq_f32(vmulq_f32(sq.w[4], vmulq_f32(d4, d4)), sq.w[5], vmulq_f32(d5, d5));
  return c1 + hsum4(vmlaq_f32(a4, sq.w[6], vmulq_f32(d6, d6)));
  }

inline float frameDistSqFull28(const SimdQuery28& sq, const float* row) noexcept {
  return frameDistSq28(sq, row, std::numeric_limits<float>::infinity());
  }
#else
struct SimdQuery28 final {
  float q[MotionMatchBank::FeatStride]{};
  float w[MotionMatchBank::FeatStride]{};

  void load(const float* qNorm28, const float* weights28) noexcept {
    std::memcpy(q, qNorm28, sizeof(q));
    std::memcpy(w, weights28, sizeof(w));
    }
  };

inline bool blockPruned28(const SimdQuery28& sq, const float* bmin, const float* bmax, float limit) noexcept {
  float lb = 0.f;
  for(size_t d = 0; d < 16; ++d) {
    const float diff = std::max(0.f, std::max(bmin[d] - sq.q[d], sq.q[d] - bmax[d]));
    lb += sq.w[d] * diff * diff;
    }
  if(lb >= limit)
    return true;
  for(size_t d = 16; d < MotionMatchBank::FeatDim; ++d) {
    const float diff = std::max(0.f, std::max(bmin[d] - sq.q[d], sq.q[d] - bmax[d]));
    lb += sq.w[d] * diff * diff;
    }
  return lb >= limit;
  }

inline float frameDistSq28(const SimdQuery28& sq, const float* row, float limit) noexcept {
  float c = 0.f;
  for(size_t d = 0; d < 16; ++d) {
    const float diff = sq.q[d] - row[d];
    c += sq.w[d] * diff * diff;
    }
  if(c >= limit)
    return c;
  for(size_t d = 16; d < MotionMatchBank::FeatDim; ++d) {
    const float diff = sq.q[d] - row[d];
    c += sq.w[d] * diff * diff;
    }
  return c;
  }

inline float frameDistSqFull28(const SimdQuery28& sq, const float* row) noexcept {
  return frameDistSq28(sq, row, std::numeric_limits<float>::infinity());
  }
#endif

asset::Quat normalizeQuat(float w, float x, float y, float z) {
  const float len2 = w * w + x * x + y * y + z * z;
  if(len2 > 1.e-12f) {
    const float inv = 1.f / std::sqrt(len2);
    return asset::Quat(w * inv, x * inv, y * inv, z * inv);
    }
  return asset::Quat(1.f, 0.f, 0.f, 0.f);
  }

asset::AnimationSample sampleFromMatrix(const Tempest::Matrix4x4& m) {
  asset::AnimationSample out;
  out.position = asset::Vec3(m.at(3, 0), m.at(3, 1), m.at(3, 2));
  const auto q = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(m)));
  out.rotation = normalizeQuat(q.w, q.x, q.y, q.z);
  return out;
  }

bool readStringArray(const rapidjson::Value& hdr, const char* key, std::vector<std::string>& out) {
  if(!hdr.IsObject() || !hdr.HasMember(key) || !hdr[key].IsArray())
    return false;
  const auto& arr = hdr[key].GetArray();
  out.clear();
  out.reserve(arr.Size());
  for(const auto& item : arr) {
    if(!item.IsString() || item.GetStringLength() == 0)
      return false;
    out.emplace_back(item.GetString(), item.GetStringLength());
    }
  return !out.empty();
  }

} // namespace

uint64_t MotionMatchBank::nextCacheId() noexcept {
  static std::atomic<uint64_t> counter{1};
  return counter.fetch_add(1, std::memory_order_relaxed);
  }

MotionMatchBank::MotionMatchBank(const MotionMatchBank& other)
  : loaded(other.loaded),
    clipFps(other.clipFps),
    totalFrames(other.totalFrames),
    numBlocks(other.numBlocks),
    numSuperBlocks(other.numSuperBlocks),
    boneNames(other.boneNames),
    clips(other.clips),
    frameClip(other.frameClip),
    frameLocal(other.frameLocal),
    rootDeltas(other.rootDeltas),
    hipsLocalPos(other.hipsLocalPos),
    jointQuats(other.jointQuats),
    contacts(other.contacts),
    features(other.features),
    featMean(other.featMean),
    featStd(other.featStd),
    invFeatStd(other.invFeatStd),
    blockMin(other.blockMin),
    blockMax(other.blockMax),
    blockFlagsAny(other.blockFlagsAny),
    blockFlagsAll(other.blockFlagsAll),
    featuresPad(other.featuresPad),
    blockMinPad(other.blockMinPad),
    blockMaxPad(other.blockMaxPad),
    frameSearchFlags(other.frameSearchFlags),
    blockSearchFlagsAny(other.blockSearchFlagsAny),
    blockSearchFlagsAll(other.blockSearchFlagsAll),
    superMinPad(other.superMinPad),
    superMaxPad(other.superMaxPad),
    superSearchFlagsAny(other.superSearchFlagsAny),
    superSearchFlagsAll(other.superSearchFlagsAll),
    cacheUid(nextCacheId()) {
  }

MotionMatchBank& MotionMatchBank::operator=(const MotionMatchBank& other) {
  if(this == &other)
    return *this;
  loaded              = other.loaded;
  clipFps             = other.clipFps;
  totalFrames         = other.totalFrames;
  numBlocks           = other.numBlocks;
  numSuperBlocks      = other.numSuperBlocks;
  boneNames           = other.boneNames;
  clips               = other.clips;
  frameClip           = other.frameClip;
  frameLocal          = other.frameLocal;
  rootDeltas          = other.rootDeltas;
  hipsLocalPos        = other.hipsLocalPos;
  jointQuats          = other.jointQuats;
  contacts            = other.contacts;
  features            = other.features;
  featMean            = other.featMean;
  featStd             = other.featStd;
  invFeatStd          = other.invFeatStd;
  blockMin            = other.blockMin;
  blockMax            = other.blockMax;
  blockFlagsAny       = other.blockFlagsAny;
  blockFlagsAll       = other.blockFlagsAll;
  featuresPad         = other.featuresPad;
  blockMinPad         = other.blockMinPad;
  blockMaxPad         = other.blockMaxPad;
  frameSearchFlags    = other.frameSearchFlags;
  blockSearchFlagsAny = other.blockSearchFlagsAny;
  blockSearchFlagsAll = other.blockSearchFlagsAll;
  superMinPad         = other.superMinPad;
  superMaxPad         = other.superMaxPad;
  superSearchFlagsAny = other.superSearchFlagsAny;
  superSearchFlagsAll = other.superSearchFlagsAll;
  cacheUid            = nextCacheId();
  return *this;
  }

MotionMatchBank::MotionMatchBank(MotionMatchBank&& other) noexcept
  : loaded(other.loaded),
    clipFps(other.clipFps),
    totalFrames(other.totalFrames),
    numBlocks(other.numBlocks),
    numSuperBlocks(other.numSuperBlocks),
    boneNames(std::move(other.boneNames)),
    clips(std::move(other.clips)),
    frameClip(std::move(other.frameClip)),
    frameLocal(std::move(other.frameLocal)),
    rootDeltas(std::move(other.rootDeltas)),
    hipsLocalPos(std::move(other.hipsLocalPos)),
    jointQuats(std::move(other.jointQuats)),
    contacts(std::move(other.contacts)),
    features(std::move(other.features)),
    featMean(other.featMean),
    featStd(other.featStd),
    invFeatStd(other.invFeatStd),
    blockMin(std::move(other.blockMin)),
    blockMax(std::move(other.blockMax)),
    blockFlagsAny(std::move(other.blockFlagsAny)),
    blockFlagsAll(std::move(other.blockFlagsAll)),
    featuresPad(std::move(other.featuresPad)),
    blockMinPad(std::move(other.blockMinPad)),
    blockMaxPad(std::move(other.blockMaxPad)),
    frameSearchFlags(std::move(other.frameSearchFlags)),
    blockSearchFlagsAny(std::move(other.blockSearchFlagsAny)),
    blockSearchFlagsAll(std::move(other.blockSearchFlagsAll)),
    superMinPad(std::move(other.superMinPad)),
    superMaxPad(std::move(other.superMaxPad)),
    superSearchFlagsAny(std::move(other.superSearchFlagsAny)),
    superSearchFlagsAll(std::move(other.superSearchFlagsAll)),
    cacheUid(nextCacheId()) {
  other.clear();
  }

MotionMatchBank& MotionMatchBank::operator=(MotionMatchBank&& other) noexcept {
  if(this == &other)
    return *this;
  loaded              = other.loaded;
  clipFps             = other.clipFps;
  totalFrames         = other.totalFrames;
  numBlocks           = other.numBlocks;
  numSuperBlocks      = other.numSuperBlocks;
  boneNames           = std::move(other.boneNames);
  clips               = std::move(other.clips);
  frameClip           = std::move(other.frameClip);
  frameLocal          = std::move(other.frameLocal);
  rootDeltas          = std::move(other.rootDeltas);
  hipsLocalPos        = std::move(other.hipsLocalPos);
  jointQuats          = std::move(other.jointQuats);
  contacts            = std::move(other.contacts);
  features            = std::move(other.features);
  featMean            = other.featMean;
  featStd             = other.featStd;
  invFeatStd          = other.invFeatStd;
  blockMin            = std::move(other.blockMin);
  blockMax            = std::move(other.blockMax);
  blockFlagsAny       = std::move(other.blockFlagsAny);
  blockFlagsAll       = std::move(other.blockFlagsAll);
  featuresPad         = std::move(other.featuresPad);
  blockMinPad         = std::move(other.blockMinPad);
  blockMaxPad         = std::move(other.blockMaxPad);
  frameSearchFlags    = std::move(other.frameSearchFlags);
  blockSearchFlagsAny = std::move(other.blockSearchFlagsAny);
  blockSearchFlagsAll = std::move(other.blockSearchFlagsAll);
  superMinPad         = std::move(other.superMinPad);
  superMaxPad         = std::move(other.superMaxPad);
  superSearchFlagsAny = std::move(other.superSearchFlagsAny);
  superSearchFlagsAll = std::move(other.superSearchFlagsAll);
  cacheUid            = nextCacheId();
  other.clear();
  return *this;
  }

void MotionMatchBank::clear() noexcept {
  loaded         = false;
  clipFps        = 60.f;
  totalFrames    = 0;
  numBlocks      = 0;
  numSuperBlocks = 0;
  boneNames.clear();
  clips.clear();
  frameClip.clear();
  frameLocal.clear();
  rootDeltas.clear();
  hipsLocalPos.clear();
  jointQuats.clear();
  contacts.clear();
  features.clear();
  featMean.fill(0.f);
  featStd.fill(1.f);
  invFeatStd.fill(0.f);
  blockMin.clear();
  blockMax.clear();
  blockFlagsAny.clear();
  blockFlagsAll.clear();
  featuresPad.clear();
  blockMinPad.clear();
  blockMaxPad.clear();
  frameSearchFlags.clear();
  blockSearchFlagsAny.clear();
  blockSearchFlagsAll.clear();
  superMinPad.clear();
  superMaxPad.clear();
  superSearchFlagsAny.clear();
  superSearchFlagsAll.clear();
  cacheUid = nextCacheId();
  }

bool MotionMatchBank::load(const std::filesystem::path& path) {
  clear();
  auto fail = [this]() {
    clear();
    return false;
    };
  try {
    SmallNet::TensorFile file(path);
    const auto& hdr = file.header;

    if(!hdr.HasMember("format") || !hdr["format"].IsString() ||
       std::string_view(hdr["format"].GetString(), hdr["format"].GetStringLength()) != "locomatch.v1")
      return fail();
    if(!hdr.HasMember("meta_magic") || !hdr["meta_magic"].IsUint64() || hdr["meta_magic"].GetUint64() != Magic)
      return fail();

    if(!readStringArray(hdr, "bone_names", boneNames) || boneNames.size() < MinJoints)
      return fail();
    std::vector<std::string> clipNames;
    if(!readStringArray(hdr, "clip_names", clipNames))
      return fail();

    if(!hdr.HasMember("num_frames") || !hdr["num_frames"].IsUint64() || hdr["num_frames"].GetUint64() == 0)
      return fail();
    const size_t N = size_t(hdr["num_frames"].GetUint64());
    const size_t C = clipNames.size();
    const size_t J = boneNames.size();
    const size_t B = (N + BlockSize - 1) / BlockSize;

    const auto& fpsT = file.tensor("meta_fps", {1});
    if(!std::isfinite(fpsT.values[0]) || fpsT.values[0] <= 0.f || fpsT.values[0] > 480.f)
      return fail();

    const auto& rangesT   = file.tensor("clip_ranges", {C, 2});
    const auto& flagsT    = file.tensor("clip_flags", {C});
    const auto& rdT       = file.tensor("root_delta", {N, 4});
    const auto& hipsT     = file.tensor("hips_local_pos", {N, 3});
    const auto& quatsT    = file.tensor("joint_quats", {N, J, 4});
    const auto& contactsT = file.tensor("foot_contacts", {N, 4});
    const auto& featT     = file.tensor("features", {N, FeatDim});
    const auto& meanT     = file.tensor("feat_mean", {FeatDim});
    const auto& stdT      = file.tensor("feat_std", {FeatDim});
    const auto& bminT     = file.tensor("block_min", {B, FeatDim});
    const auto& bmaxT     = file.tensor("block_max", {B, FeatDim});

    invFeatStd.fill(0.f);
    for(size_t d = 0; d < FeatDim; ++d) {
      if(!std::isfinite(meanT.values[d]) || !std::isfinite(stdT.values[d]) || stdT.values[d] <= 1.e-6f)
        return fail();
      featMean[d]   = meanT.values[d];
      featStd[d]    = stdT.values[d];
      invFeatStd[d] = 1.f / featStd[d];
      }

    for(size_t i = 0; i < B * FeatDim; ++i) {
      if(bminT.values[i] > bmaxT.values[i] + 1.e-5f)
        return fail();
      }

    clips.resize(C);
    frameClip.assign(N, -1);
    frameLocal.assign(N, 0);
    for(size_t c = 0; c < C; ++c) {
      const float sf = rangesT.values[c * 2 + 0];
      const float lf = rangesT.values[c * 2 + 1];
      const float ff = flagsT.values[c];
      if(sf < 0.f || lf < 1.f || ff < 0.f)
        return fail();
      const uint32_t st = uint32_t(std::lround(sf));
      const uint32_t ln = uint32_t(std::lround(lf));
      if(size_t(st) + size_t(ln) > N)
        return fail();
      clips[c].name       = std::move(clipNames[c]);
      clips[c].startFrame = st;
      clips[c].frameCount = ln;
      clips[c].flags      = uint32_t(std::lround(ff));
      for(uint32_t lfIdx = 0; lfIdx < ln; ++lfIdx) {
        const size_t gf = size_t(st) + size_t(lfIdx);
        if(frameClip[gf] != -1)
          return fail(); // overlapping clip range
        frameClip[gf]  = int32_t(c);
        frameLocal[gf] = lfIdx;
        }
      }
    for(size_t gf = 0; gf < N; ++gf) {
      if(frameClip[gf] < 0)
        return fail();
      }

    // Validate quaternion norms (reject zero/unnormalized corrupt data).
    for(size_t i = 0; i < N * J; ++i) {
      const float* q = quatsT.values.data() + i * 4;
      const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
      if(n2 < 0.5f || n2 > 1.5f)
        return fail();
      }

    clipFps      = fpsT.values[0];
    totalFrames  = N;
    numBlocks    = B;
    rootDeltas   = rdT.values;
    hipsLocalPos = hipsT.values;
    jointQuats   = quatsT.values;
    features     = featT.values;
    blockMin     = bminT.values;
    blockMax     = bmaxT.values;

    contacts.resize(N * 4);
    for(size_t i = 0; i < N * 4; ++i)
      contacts[i] = contactsT.values[i] >= 0.5f ? uint8_t(1) : uint8_t(0);

    blockFlagsAny.assign(B, 0u);
    blockFlagsAll.assign(B, 0xFFFFFFFFu);
    frameSearchFlags.resize(N);
    blockSearchFlagsAny.assign(B, 0u);
    blockSearchFlagsAll.assign(B, 0xFFFFFFFFu);
    for(size_t b = 0; b < B; ++b) {
      const size_t f0 = b * BlockSize;
      const size_t f1 = std::min(N, f0 + BlockSize);
      uint32_t anyF  = 0u;
      uint32_t allF  = 0xFFFFFFFFu;
      uint32_t anySF = 0u;
      uint32_t allSF = 0xFFFFFFFFu;
      for(size_t f = f0; f < f1; ++f) {
        const auto& c = clips[size_t(frameClip[f])];
        const uint32_t cf = c.flags & ~FrameEndGuardBit;
        const bool endGuarded = ((cf & Loop) == 0u) && c.frameCount > 2u && (frameLocal[f] + 2u >= c.frameCount);
        const uint32_t sf = cf | (endGuarded ? FrameEndGuardBit : 0u);
        frameSearchFlags[f] = sf;
        anyF  |= cf;
        allF  &= cf;
        anySF |= sf;
        allSF &= sf;
        }
      blockFlagsAny[b]       = anyF;
      blockFlagsAll[b]       = allF;
      blockSearchFlagsAny[b] = anySF;
      blockSearchFlagsAll[b] = allSF;
      }

    // Build 4-wide SIMD-padded feature and block AABB tables (stride = 28, lane 27 == 0).
    featuresPad.assign(N * FeatStride, 0.f);
    for(size_t f = 0; f < N; ++f)
      std::memcpy(featuresPad.data() + f * FeatStride, features.data() + f * FeatDim, FeatDim * sizeof(float));

    blockMinPad.assign(B * FeatStride, 0.f);
    blockMaxPad.assign(B * FeatStride, 0.f);
    for(size_t b = 0; b < B; ++b) {
      std::memcpy(blockMinPad.data() + b * FeatStride, blockMin.data() + b * FeatDim, FeatDim * sizeof(float));
      std::memcpy(blockMaxPad.data() + b * FeatStride, blockMax.data() + b * FeatDim, FeatDim * sizeof(float));
      }

    // Build 2nd-level super-blocks (4 blocks = 64 frames) when bank is large enough to benefit.
    if(B >= 16u) {
      numSuperBlocks = (B + SuperBlockBlocks - 1u) / SuperBlockBlocks;
      superMinPad.assign(numSuperBlocks * FeatStride, 0.f);
      superMaxPad.assign(numSuperBlocks * FeatStride, 0.f);
      superSearchFlagsAny.assign(numSuperBlocks, 0u);
      superSearchFlagsAll.assign(numSuperBlocks, 0xFFFFFFFFu);
      for(size_t sb = 0; sb < numSuperBlocks; ++sb) {
        const size_t b0 = sb * SuperBlockBlocks;
        const size_t b1 = std::min(B, b0 + SuperBlockBlocks);
        float* smin = superMinPad.data() + sb * FeatStride;
        float* smax = superMaxPad.data() + sb * FeatStride;
        std::memcpy(smin, blockMinPad.data() + b0 * FeatStride, FeatStride * sizeof(float));
        std::memcpy(smax, blockMaxPad.data() + b0 * FeatStride, FeatStride * sizeof(float));
        uint32_t anySF = blockSearchFlagsAny[b0];
        uint32_t allSF = blockSearchFlagsAll[b0];
        for(size_t b = b0 + 1u; b < b1; ++b) {
          const float* cmin = blockMinPad.data() + b * FeatStride;
          const float* cmax = blockMaxPad.data() + b * FeatStride;
          for(size_t d = 0; d < FeatDim; ++d) {
            if(cmin[d] < smin[d]) smin[d] = cmin[d];
            if(cmax[d] > smax[d]) smax[d] = cmax[d];
            }
          anySF |= blockSearchFlagsAny[b];
          allSF &= blockSearchFlagsAll[b];
          }
        superSearchFlagsAny[sb] = anySF;
        superSearchFlagsAll[sb] = allSF;
        }
      } else {
      numSuperBlocks = 0;
      superMinPad.clear();
      superMaxPad.clear();
      superSearchFlagsAny.clear();
      superSearchFlagsAll.clear();
      }

    cacheUid = nextCacheId();
    loaded   = true;
    return true;
    } catch(const std::exception&) {
    clear();
    return false;
    }
  }

int32_t MotionMatchBank::findClipByName(std::string_view name) const {
  for(size_t i = 0; i < clips.size(); ++i) {
    if(clips[i].name == name)
      return int32_t(i);
    }
  return -1;
  }

std::vector<int32_t> MotionMatchBank::findClipsWithFlag(uint32_t flagMask) const {
  std::vector<int32_t> out;
  for(size_t i = 0; i < clips.size(); ++i) {
    if((clips[i].flags & flagMask) != 0u)
      out.push_back(int32_t(i));
    }
  return out;
  }

bool MotionMatchBank::buildSkeletonMap(const Skeleton& skel, SkeletonMap* outDirect,
                                       std::shared_ptr<const SkeletonMap>* outShared) const {
  const size_t N = skel.nodes.size();
  const size_t J = boneNames.size();
  if(!loaded || N == 0 || N > size_t(std::numeric_limits<int32_t>::max()))
    return false;

  struct NodeNameIdx final {
    std::string_view name;
    uint32_t         index = 0;
    };

  static constexpr size_t kStackNodes  = 256;
  static constexpr size_t kStackJoints = 256;

  std::array<NodeNameIdx, kStackNodes> stackNodes;
  std::vector<NodeNameIdx>             heapNodes;
  NodeNameIdx*                         nodesPtr = nullptr;
  if(N <= kStackNodes) {
    nodesPtr = stackNodes.data();
    } else {
    heapNodes.resize(N);
    nodesPtr = heapNodes.data();
    }

  for(size_t i = 0; i < N; ++i) {
    nodesPtr[i].name  = skel.nodes[i].name;
    nodesPtr[i].index = uint32_t(i);
    }

  std::sort(nodesPtr, nodesPtr + N, [](const NodeNameIdx& a, const NodeNameIdx& b) {
    if(a.name != b.name)
      return a.name < b.name;
    return a.index < b.index;
    });

  auto findSorted = [nodesPtr, N](std::string_view name) -> size_t {
    if(name.empty())
      return size_t(-1);
    const NodeNameIdx key{name, 0u};
    const NodeNameIdx* it = std::lower_bound(nodesPtr, nodesPtr + N, key,
      [](const NodeNameIdx& a, const NodeNameIdx& b) {
        return a.name < b.name;
        });
    if(it != nodesPtr + N && it->name == name)
      return size_t(it->index);
    return size_t(-1);
    };

  const size_t hipsBone = findSorted("Hips");
  if(hipsBone >= N)
    return false;

  std::array<int32_t, kStackJoints> stackJoints{};
  size_t matched = 0;
  if(J <= kStackJoints) {
    for(size_t j = 0; j < J; ++j) {
      const size_t nodeIdx = findSorted(boneNames[j]);
      if(nodeIdx < N) {
        stackJoints[j] = int32_t(nodeIdx);
        ++matched;
        } else {
        stackJoints[j] = -1;
        }
      }
    } else {
    for(size_t j = 0; j < J; ++j) {
      if(findSorted(boneNames[j]) < N)
        ++matched;
      }
    }
  if(matched < MinJoints)
    return false;

  SkeletonMap*                 dst = outDirect;
  std::shared_ptr<SkeletonMap> owned;
  if(dst == nullptr) {
    owned = std::make_shared<SkeletonMap>();
    dst   = owned.get();
    }

  dst->numSkelBones  = N;
  dst->hipsBone      = hipsBone;
  dst->leftFootBone  = findSorted("LeftFoot");
  dst->rightFootBone = findSorted("RightFoot");
  dst->jointToSkelBone.resize(J);
  if(J <= kStackJoints) {
    std::copy_n(stackJoints.data(), J, dst->jointToSkelBone.data());
    } else {
    for(size_t j = 0; j < J; ++j) {
      const size_t nodeIdx = findSorted(boneNames[j]);
      dst->jointToSkelBone[j] = (nodeIdx < N) ? int32_t(nodeIdx) : -1;
      }
    }

  dst->bindSamples.resize(N);
  for(size_t b = 0; b < N; ++b)
    dst->bindSamples[b] = sampleFromMatrix(skel.nodes[b].tr);

  dst->valid = true;
  if(outShared != nullptr)
    *outShared = std::move(owned);
  return true;
  }

std::shared_ptr<const MotionMatchBank::SkeletonMap> MotionMatchBank::buildSharedSkeletonMap(const Skeleton& skel) const {
  std::shared_ptr<const SkeletonMap> out;
  if(!buildSkeletonMap(skel, nullptr, &out))
    return nullptr;
  return out;
  }

bool MotionMatchBank::bindSkeleton(const Skeleton& skel, SkeletonMap& outMap) const {
  outMap = SkeletonMap{};
  return buildSkeletonMap(skel, &outMap, nullptr);
  }

std::shared_ptr<const MotionMatchBank::SkeletonMap> MotionMatchBank::bindSkeletonShared(const Skeleton& skel) const {
  if(!loaded || skel.nodes.empty())
    return nullptr;
  const uint64_t key = cacheUid;
  return skel.motionMatchMapCache().getOrBuild<SkeletonMap>(
    key,
    [this, &skel](size_t& bytes) -> std::shared_ptr<const SkeletonMap> {
      auto map = buildSharedSkeletonMap(skel);
      bytes = map ? map->memoryBytes() : 0;
      return map;
      });
  }

void MotionMatchBank::sampleFramePair(const SkeletonMap& map, size_t clipIdx, uint32_t f0, uint32_t f1, float alpha,
                                      asset::AnimationSample* outSamples, size_t numBones) const {
  if(!loaded || !map.valid || outSamples == nullptr || clipIdx >= clips.size() ||
     map.jointToSkelBone.size() != boneNames.size())
    return;

  const auto& c = clips[clipIdx];
  if(c.frameCount == 0)
    return;

  const size_t copyCount = std::min(numBones, map.bindSamples.size());
  if(copyCount > 0)
    std::memcpy(outSamples, map.bindSamples.data(), copyCount * sizeof(asset::AnimationSample));

  const uint32_t cf0 = std::min(f0, c.frameCount - 1);
  const uint32_t cf1 = std::min(f1, c.frameCount - 1);
  const size_t gf0 = size_t(c.startFrame) + size_t(cf0);
  const size_t gf1 = size_t(c.startFrame) + size_t(cf1);
  const float a = std::clamp(alpha, 0.f, 1.f);

  const size_t J = boneNames.size();
  const float* qRow0 = jointQuats.data() + gf0 * J * 4;
  const float* qRow1 = jointQuats.data() + gf1 * J * 4;
  const int32_t* jointToSkel = map.jointToSkelBone.data();

  if(a <= 1.e-6f || gf0 == gf1) {
    for(size_t j = 0; j < J; ++j) {
      const int32_t sb = jointToSkel[j];
      if(sb < 0 || size_t(sb) >= numBones)
        continue;
      const float* p0 = qRow0 + j * 4;
      outSamples[sb].rotation = asset::Quat(p0[0], p0[1], p0[2], p0[3]);
      }
    } else {
    for(size_t j = 0; j < J; ++j) {
      const int32_t sb = jointToSkel[j];
      if(sb < 0 || size_t(sb) >= numBones)
        continue;
      const float* p0 = qRow0 + j * 4;
      const float* p1 = qRow1 + j * 4;
      outSamples[sb].rotation = slerp(asset::Quat(p0[0], p0[1], p0[2], p0[3]),
                                      asset::Quat(p1[0], p1[1], p1[2], p1[3]), a);
      }
    }

  if(map.hipsBone < numBones) {
    const float* h0 = hipsLocalPos.data() + gf0 * 3;
    const float* h1 = hipsLocalPos.data() + gf1 * 3;
    outSamples[map.hipsBone].position = asset::Vec3(
      mixFloat(h0[0], h1[0], a),
      mixFloat(h0[1], h1[1], a),
      mixFloat(h0[2], h1[2], a));
    }
  }

bool MotionMatchBank::sampleClipAt(const SkeletonMap& map, int32_t clipIdx, float normalizedU,
                                   asset::AnimationSample* outSamples, size_t numBones) const {
  if(!loaded || !map.valid || outSamples == nullptr || clipIdx < 0 || size_t(clipIdx) >= clips.size() ||
     map.jointToSkelBone.size() != boneNames.size())
    return false;
  const auto& c = clips[size_t(clipIdx)];
  if(c.frameCount == 0)
    return false;
  const float u = std::clamp(normalizedU, 0.f, 1.f);
  const float frameF = u * float(c.frameCount - 1);
  const uint32_t f0 = uint32_t(frameF);
  const uint32_t f1 = std::min(f0 + 1, c.frameCount - 1);
  const float alpha = frameF - float(f0);
  sampleFramePair(map, size_t(clipIdx), f0, f1, alpha, outSamples, numBones);
  return true;
  }

MotionMatchBank::RootDelta MotionMatchBank::rootDelta(size_t globalFrame) const {
  if(!loaded || globalFrame >= totalFrames)
    return {};
  const float* p = rootDeltas.data() + globalFrame * 4;
  return {p[0], p[1], p[2], p[3]};
  }

MotionMatchBank::FootContacts MotionMatchBank::footContacts(size_t globalFrame) const {
  if(!loaded || globalFrame >= totalFrames)
    return {};
  const uint8_t* c = contacts.data() + globalFrame * 4;
  return {c[0] != 0, c[1] != 0, c[2] != 0, c[3] != 0};
  }

void MotionMatchBank::rawFeatures(size_t globalFrame, float* out27) const {
  if(!loaded || globalFrame >= totalFrames || out27 == nullptr)
    return;
  const float* f = features.data() + globalFrame * FeatDim;
  for(size_t d = 0; d < FeatDim; ++d)
    out27[d] = f[d] * featStd[d] + featMean[d];
  }

MotionMatcher::MotionMatcher(MotionMatcher&& other) noexcept
  : bankPtr(other.bankPtr),
    boundBankCacheId(other.boundBankCacheId),
    skelMap(std::move(other.skelMap)),
    curClip(other.curClip),
    curFrame(other.curFrame),
    curNextFrame(other.curNextFrame),
    curAlpha(other.curAlpha),
    curFrameFloat(other.curFrameFloat),
    timeSinceSearch(other.timeSinceSearch),
    lastQueryMicros(other.lastQueryMicros),
    curContacts(other.curContacts) {
  other.bankPtr          = nullptr;
  other.boundBankCacheId = 0;
  other.skelMap.reset();
  other.reset();
  other.lastQueryMicros  = 0.0;
  }

MotionMatcher& MotionMatcher::operator=(MotionMatcher&& other) noexcept {
  if(this == &other)
    return *this;
  bankPtr          = other.bankPtr;
  boundBankCacheId = other.boundBankCacheId;
  skelMap          = std::move(other.skelMap);
  curClip          = other.curClip;
  curFrame         = other.curFrame;
  curNextFrame     = other.curNextFrame;
  curAlpha         = other.curAlpha;
  curFrameFloat    = other.curFrameFloat;
  timeSinceSearch  = other.timeSinceSearch;
  lastQueryMicros  = other.lastQueryMicros;
  curContacts      = other.curContacts;

  other.bankPtr          = nullptr;
  other.boundBankCacheId = 0;
  other.skelMap.reset();
  other.reset();
  other.lastQueryMicros  = 0.0;
  return *this;
  }

bool MotionMatcher::bind(const MotionMatchBank* bank, const Skeleton& skel) {
  reset();
  bankPtr          = nullptr;
  boundBankCacheId = 0;
  skelMap.reset();
  if(bank == nullptr || !bank->isLoaded())
    return false;
  const uint64_t bid = bank->cacheId();
  auto map = bank->bindSkeletonShared(skel);
  if(!map || !map->valid || !bank->isLoaded() || bank->cacheId() != bid)
    return false;
  bankPtr          = bank;
  boundBankCacheId = bid;
  skelMap          = std::move(map);
  return true;
  }

void MotionMatcher::reset() {
  curClip         = -1;
  curFrame        = 0;
  curNextFrame    = 0;
  curAlpha        = 0.f;
  curFrameFloat   = 0.f;
  timeSinceSearch = 0.f;
  curContacts     = {};
  }

MotionMatcher::StepResult MotionMatcher::step(float dtSec, const MotionMatchQuery& query, bool forceSearch) {
  StepResult res;
  if(!isBound())
    return res;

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

    // Integrate actor-local root delta across the step interval.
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
    const auto tStart = std::chrono::steady_clock::now();

    // 1. Assemble 27-D query vector and Z-score normalize into 28-float SIMD-padded array.
    std::array<float, MotionMatchBank::FeatStride> qNorm{};
    const float* mean    = bankPtr->featureMean();
    const float* invStdv = bankPtr->invFeatureStd();
    const float* featsPad = bankPtr->paddedFeaturesPtr();

    for(size_t i = 0; i < 3; ++i) {
      qNorm[i * 2 + 0]     = (query.futurePosCm[i].x - mean[i * 2 + 0]) * invStdv[i * 2 + 0];
      qNorm[i * 2 + 1]     = (query.futurePosCm[i].y - mean[i * 2 + 1]) * invStdv[i * 2 + 1];
      qNorm[6 + i * 2 + 0] = (query.futureDir[i].x   - mean[6 + i * 2 + 0]) * invStdv[6 + i * 2 + 0];
      qNorm[6 + i * 2 + 1] = (query.futureDir[i].y   - mean[6 + i * 2 + 1]) * invStdv[6 + i * 2 + 1];
      }

    if(query.hasHandoffOverride) {
      qNorm[12] = (query.handoffPelvisVelCmS.x  - mean[12]) * invStdv[12];
      qNorm[13] = (query.handoffPelvisVelCmS.y  - mean[13]) * invStdv[13];
      qNorm[14] = (query.handoffYawRateRadS     - mean[14]) * invStdv[14];
      qNorm[15] = (query.handoffFootPosCm[0].x  - mean[15]) * invStdv[15];
      qNorm[16] = (query.handoffFootPosCm[0].y  - mean[16]) * invStdv[16];
      qNorm[17] = (query.handoffFootPosCm[0].z  - mean[17]) * invStdv[17];
      qNorm[18] = (query.handoffFootPosCm[1].x  - mean[18]) * invStdv[18];
      qNorm[19] = (query.handoffFootPosCm[1].y  - mean[19]) * invStdv[19];
      qNorm[20] = (query.handoffFootPosCm[1].z  - mean[20]) * invStdv[20];
      qNorm[21] = (query.handoffFootVelCmS[0].x - mean[21]) * invStdv[21];
      qNorm[22] = (query.handoffFootVelCmS[0].y - mean[22]) * invStdv[22];
      qNorm[23] = (query.handoffFootVelCmS[0].z - mean[23]) * invStdv[23];
      qNorm[24] = (query.handoffFootVelCmS[1].x - mean[24]) * invStdv[24];
      qNorm[25] = (query.handoffFootVelCmS[1].y - mean[25]) * invStdv[25];
      qNorm[26] = (query.handoffFootVelCmS[1].z - mean[26]) * invStdv[26];
      } else {
      qNorm[12] = (query.desiredVelCmS.x    - mean[12]) * invStdv[12];
      qNorm[13] = (query.desiredVelCmS.y    - mean[13]) * invStdv[13];
      qNorm[14] = (query.desiredYawRateRadS - mean[14]) * invStdv[14];
      if(curClip >= 0) {
        // Copy normalized foot features directly without unnormalizing & renormalizing.
        const size_t curGf = size_t(bankPtr->clip(size_t(curClip)).startFrame) + size_t(curFrame);
        const float* curRow = featsPad + curGf * MotionMatchBank::FeatStride;
        std::memcpy(&qNorm[15], curRow + 15, (MotionMatchBank::FeatDim - 15u) * sizeof(float));
        }
      }
    qNorm[27] = 0.f;

    std::array<float, MotionMatchBank::FeatStride> w{};
    for(size_t d = 0; d < 6; ++d)   w[d] = query.trajPosWeight;
    for(size_t d = 6; d < 12; ++d)  w[d] = query.trajDirWeight;
    for(size_t d = 12; d < 15; ++d) w[d] = query.velWeight;
    for(size_t d = 15; d < 21; ++d) w[d] = query.footPosWeight;
    for(size_t d = 21; d < 27; ++d) w[d] = query.footVelWeight;
    w[27] = 0.f;

    SimdQuery28 sq;
    sq.load(qNorm.data(), w.data());

    const uint32_t reqAny        = query.requiredAnyFlags & ~MotionMatchBank::FrameEndGuardBit;
    const uint32_t forbidden     = query.forbiddenFlags & ~MotionMatchBank::FrameEndGuardBit;
    const uint32_t forbiddenOrEnd = forbidden | MotionMatchBank::FrameEndGuardBit;

    const auto clipAllowed = [&](uint32_t flags) -> bool {
      if((flags & forbidden) != 0u)
        return false;
      if(reqAny != 0u && (flags & reqAny) == 0u)
        return false;
      return true;
      };

    float bestCost = std::numeric_limits<float>::infinity();
    int32_t bestClip = -1;
    uint32_t bestLocal = 0;

    // Exact global frame half-open range [bonusLo, bonusHi) eligible for sameClipBonus.
    bool hasBonus = false;
    size_t bonusLo = 0;
    size_t bonusHi = 0;
    const float pruneMargin = std::max(0.f, query.sameClipBonus);
    if(curClip >= 0) {
      const auto& cc = bankPtr->clip(size_t(curClip));
      if(cc.frameCount > 0) {
        const uint32_t lfLo = (curFrame > 4u) ? (curFrame - 4u) : 0u;
        const uint32_t lfHi = std::min(cc.frameCount - 1u, curFrame + 4u);
        bonusLo  = size_t(cc.startFrame) + size_t(lfLo);
        bonusHi  = size_t(cc.startFrame) + size_t(lfHi) + 1u;
        hasBonus = (query.sameClipBonus != 0.f);
        }
      }

    // Seed with current cursor cost when valid so hysteresis prevents jitter and tightens AABB pruning.
    float curCursorCost = std::numeric_limits<float>::infinity();
    if(curClip >= 0 && !nearClipEnd) {
      const auto& cc = bankPtr->clip(size_t(curClip));
      if(clipAllowed(cc.flags)) {
        const size_t curGf = size_t(cc.startFrame) + size_t(curFrame);
        const float cost = frameDistSqFull28(sq, featsPad + curGf * MotionMatchBank::FeatStride);
        curCursorCost = std::max(0.f, cost - query.sameClipBonus);
        if(!forceSearch && !query.hasHandoffOverride) {
          bestCost  = curCursorCost;
          bestClip  = curClip;
          bestLocal = curFrame;
          }
        }
      }

    // Coarse seed when bestCost is still +inf (e.g., forceSearch or first query) so AABB pruning
    // kicks in immediately from block 0 instead of scanning unpruned blocks until a good clip appears.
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
        const float cost = frameDistSqFull28(sq, featsPad + gf * MotionMatchBank::FeatStride);
        if(cost < bestCost) {
          bestCost  = cost;
          bestClip  = int32_t(ci);
          bestLocal = lf;
          }
        }
      }

    const float* bminAll = bankPtr->paddedBlockMinPtr();
    const float* bmaxAll = bankPtr->paddedBlockMaxPtr();
    const uint32_t* fFlags = bankPtr->frameSearchFlagsPtr();
    const uint32_t* bAny   = bankPtr->blockSearchFlagsAnyPtr();
    const uint32_t* bAll   = bankPtr->blockSearchFlagsAllPtr();

    const auto scanBlock = [&](size_t b) {
      const uint32_t anyF = bAny[b];
      const uint32_t allF = bAll[b];
      if(reqAny != 0u && (anyF & reqAny) == 0u)
        return;
      if((allF & forbiddenOrEnd) != 0u)
        return;

      const size_t fStart = b * MotionMatchBank::BlockSize;
      const size_t fEnd   = std::min(N, fStart + MotionMatchBank::BlockSize);
      const bool blockHasBonus = hasBonus && (bonusLo < fEnd && fStart < bonusHi);
      const float pruneLimit = blockHasBonus ? (bestCost + pruneMargin) : bestCost;
      if(blockPruned28(sq, bminAll + b * MotionMatchBank::FeatStride,
                       bmaxAll + b * MotionMatchBank::FeatStride, pruneLimit))
        return;

      const bool allAllowed = ((anyF & forbiddenOrEnd) == 0u) &&
                              (reqAny == 0u || (allF & reqAny) != 0u);
      const float* row = featsPad + fStart * MotionMatchBank::FeatStride;

      if(!blockHasBonus) {
        if(allAllowed) {
          for(size_t gf = fStart; gf < fEnd; ++gf, row += MotionMatchBank::FeatStride) {
            const float cost = frameDistSq28(sq, row, bestCost);
            if(cost + 1.e-4f < bestCost || bestClip < 0) {
              bestCost  = cost;
              bestClip  = bankPtr->frameClipIndex(gf);
              bestLocal = bankPtr->frameLocalIndex(gf);
              }
            }
          } else {
          for(size_t gf = fStart; gf < fEnd; ++gf, row += MotionMatchBank::FeatStride) {
            const uint32_t ff = fFlags[gf];
            if((ff & forbiddenOrEnd) != 0u)
              continue;
            if(reqAny != 0u && (ff & reqAny) == 0u)
              continue;
            const float cost = frameDistSq28(sq, row, bestCost);
            if(cost + 1.e-4f < bestCost || bestClip < 0) {
              bestCost  = cost;
              bestClip  = bankPtr->frameClipIndex(gf);
              bestLocal = bankPtr->frameLocalIndex(gf);
              }
            }
          }
        } else {
        for(size_t gf = fStart; gf < fEnd; ++gf, row += MotionMatchBank::FeatStride) {
          if(!allAllowed) {
            const uint32_t ff = fFlags[gf];
            if((ff & forbiddenOrEnd) != 0u)
              continue;
            if(reqAny != 0u && (ff & reqAny) == 0u)
              continue;
            }
          const bool inBonus = (gf >= bonusLo && gf < bonusHi);
          const float frameLimit = inBonus ? (bestCost + pruneMargin) : bestCost;
          float cost = frameDistSq28(sq, row, frameLimit);
          if(cost >= frameLimit)
            continue;
          if(inBonus)
            cost = std::max(0.f, cost - query.sameClipBonus);
          if(cost + 1.e-4f < bestCost || bestClip < 0) {
            bestCost  = cost;
            bestClip  = bankPtr->frameClipIndex(gf);
            bestLocal = bankPtr->frameLocalIndex(gf);
            }
          }
        }
      };

    const size_t S = bankPtr->superBlockCount();
    if(S > 0) {
      const float* sminAll = bankPtr->paddedSuperMinPtr();
      const float* smaxAll = bankPtr->paddedSuperMaxPtr();
      const uint32_t* sAny = bankPtr->superSearchFlagsAnyPtr();
      const uint32_t* sAll = bankPtr->superSearchFlagsAllPtr();
      for(size_t sb = 0; sb < S; ++sb) {
        if(reqAny != 0u && (sAny[sb] & reqAny) == 0u)
          continue;
        if((sAll[sb] & forbiddenOrEnd) != 0u)
          continue;
        const size_t b0 = sb * MotionMatchBank::SuperBlockBlocks;
        const size_t b1 = std::min(B, b0 + MotionMatchBank::SuperBlockBlocks);
        const size_t fSbStart = b0 * MotionMatchBank::BlockSize;
        const size_t fSbEnd   = std::min(N, b1 * MotionMatchBank::BlockSize);
        const bool sbHasBonus = hasBonus && (bonusLo < fSbEnd && fSbStart < bonusHi);
        const float sbLimit   = sbHasBonus ? (bestCost + pruneMargin) : bestCost;
        if(blockPruned28(sq, sminAll + sb * MotionMatchBank::FeatStride,
                         smaxAll + sb * MotionMatchBank::FeatStride, sbLimit))
          continue;
        for(size_t b = b0; b < b1; ++b)
          scanBlock(b);
        }
      } else {
      for(size_t b = 0; b < B; ++b)
        scanBlock(b);
      }

    // Fallback: if all clips were excluded by end-frame guard, allow any allowed clip frame.
    if(bestClip < 0) {
      for(size_t gf = 0; gf < N; ++gf) {
        const uint32_t ff = fFlags[gf] & ~MotionMatchBank::FrameEndGuardBit;
        if(!clipAllowed(ff))
          continue;
        const float cost = frameDistSqFull28(sq, featsPad + gf * MotionMatchBank::FeatStride);
        if(cost < bestCost) {
          bestCost  = cost;
          bestClip  = bankPtr->frameClipIndex(gf);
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

    const auto tEnd = std::chrono::steady_clock::now();
    lastQueryMicros = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
    res.lastQueryUs = lastQueryMicros;
    }

  if(curClip >= 0) {
    const auto& c = bankPtr->clip(size_t(curClip));
    const size_t gf = size_t(c.startFrame) + size_t(curFrame);
    curContacts      = bankPtr->footContacts(gf);
    res.valid        = true;
    res.clipIndex    = curClip;
    res.frameIndex   = curFrame;
    res.fractionalFrame = curFrameFloat;
    res.footContacts = curContacts;
    }
  return res;
  }

void MotionMatcher::samplePose(asset::AnimationSample* outSamples, size_t numBones) const {
  if(!isBound() || curClip < 0 || outSamples == nullptr)
    return;
  bankPtr->sampleFramePair(*skelMap, size_t(curClip), curFrame, curNextFrame, curAlpha, outSamples, numBones);
  }

bool MotionMatcher::sampleClipAt(int32_t clipIndex, float normalizedU, asset::AnimationSample* outSamples, size_t numBones) const {
  if(!isBound())
    return false;
  return bankPtr->sampleClipAt(*skelMap, clipIndex, normalizedU, outSamples, numBones);
  }

int32_t MotionMatcher::findClipByName(std::string_view name) const {
  return isBound() ? bankPtr->findClipByName(name) : -1;
  }

std::vector<int32_t> MotionMatcher::findRecoverClips() const {
  return isBound() ? bankPtr->findRecoverClips() : std::vector<int32_t>{};
  }
