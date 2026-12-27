#include "parkournet.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#  include <emmintrin.h>
#  define GOTHIC_PK_SIMD_SSE2 1
#  define GOTHIC_PK_SIMD_NEON 0
#elif defined(__ARM_NEON) && defined(__aarch64__)
#  include <arm_neon.h>
#  define GOTHIC_PK_SIMD_SSE2 0
#  define GOTHIC_PK_SIMD_NEON 1
#else
#  define GOTHIC_PK_SIMD_SSE2 0
#  define GOTHIC_PK_SIMD_NEON 0
#endif

#if defined(_MSC_VER)
#  include <intrin.h>
#endif

namespace SmallNet {
namespace {

constexpr uint8_t kTier2Bit = 1u << 0; // dy24 <= 0.28 && lat12 <= 0.16
constexpr uint8_t kTier1Bit = 1u << 1; // dy12 <= 0.35

[[noreturn]] void failParkour(const std::string& reason) {
  throw std::runtime_error("parkour net: " + reason);
  }

inline uint32_t countTrailingZeros32(uint32_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
  return uint32_t(__builtin_ctz(v));
#elif defined(_MSC_VER)
  unsigned long idx = 0;
  _BitScanForward(&idx, v);
  return uint32_t(idx);
#else
  uint32_t n = 0;
  while((v & 1u) == 0u) {
    v >>= 1u;
    ++n;
    }
  return n;
#endif
  }

inline float eluScalar(float x) noexcept {
  return x >= 0.f ? x : std::expm1(x);
  }

inline float dot4Scalar(const float* a, const float* b, size_t n) noexcept {
  float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;
  const size_t n4 = n & ~size_t(3);
  for(size_t i = 0; i < n4; i += 4) {
    s0 += a[i] * b[i];
    s1 += a[i + 1] * b[i + 1];
    s2 += a[i + 2] * b[i + 2];
    s3 += a[i + 3] * b[i + 3];
    }
  float sum = (s0 + s1) + (s2 + s3);
  const size_t nTail = n & size_t(3);
  for(size_t t = 0; t < nTail; ++t)
    sum += a[n4 + t] * b[n4 + t];
  return sum;
  }

// Portable 4-wide SIMD float wrapper (SSE2 on x86-64, NEON on AArch64, 4-way scalar fallback).
#if GOTHIC_PK_SIMD_SSE2
struct Vec4f final {
  __m128 v;

  static inline Vec4f zero() noexcept { return {_mm_setzero_ps()}; }
  static inline Vec4f set1(float x) noexcept { return {_mm_set1_ps(x)}; }
  static inline Vec4f set4(float a, float b, float c, float d) noexcept { return {_mm_set_ps(d, c, b, a)}; }
  static inline Vec4f load(const float* p) noexcept { return {_mm_loadu_ps(p)}; }
  inline void         store(float* p) const noexcept { _mm_storeu_ps(p, v); }
  };

inline Vec4f vadd(Vec4f a, Vec4f b) noexcept { return {_mm_add_ps(a.v, b.v)}; }
inline Vec4f vmul(Vec4f a, Vec4f b) noexcept { return {_mm_mul_ps(a.v, b.v)}; }
inline Vec4f vmadd(Vec4f acc, Vec4f a, Vec4f b) noexcept { return {_mm_add_ps(acc.v, _mm_mul_ps(a.v, b.v))}; }

inline float vhsum(Vec4f a) noexcept {
  const __m128 shuf = _mm_shuffle_ps(a.v, a.v, _MM_SHUFFLE(2, 3, 0, 1));
  const __m128 sums = _mm_add_ps(a.v, shuf);
  const __m128 hi   = _mm_movehl_ps(sums, sums);
  return _mm_cvtss_f32(_mm_add_ss(sums, hi));
  }

inline Vec4f vhsum4x4(Vec4f a0, Vec4f a1, Vec4f a2, Vec4f a3) noexcept {
  _MM_TRANSPOSE4_PS(a0.v, a1.v, a2.v, a3.v);
  return {_mm_add_ps(_mm_add_ps(a0.v, a1.v), _mm_add_ps(a2.v, a3.v))};
  }

// 4-wide vectorized ELU: exact x for x >= 0, Cody-Waite + degree-6 expm1(r) for x < 0 (~1.5e-7 max err).
inline Vec4f velu(Vec4f x) noexcept {
  const __m128  zero   = _mm_setzero_ps();
  const __m128  one    = _mm_set1_ps(1.0f);
  const __m128  xc     = _mm_min_ps(_mm_max_ps(x.v, _mm_set1_ps(-18.0f)), zero);
  const __m128  kfRaw  = _mm_sub_ps(_mm_mul_ps(xc, _mm_set1_ps(1.44269504088896341f)), _mm_set1_ps(0.5f));
  const __m128i ki     = _mm_cvttps_epi32(kfRaw);
  const __m128  kf     = _mm_cvtepi32_ps(ki);
  const __m128  r      = _mm_sub_ps(_mm_sub_ps(xc, _mm_mul_ps(kf, _mm_set1_ps(0.693359375f))),
                                    _mm_mul_ps(kf, _mm_set1_ps(-2.12194440e-4f)));
  __m128 p = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(1.3888889225199819e-3f), r), _mm_set1_ps(8.333333767950535e-3f));
  p        = _mm_add_ps(_mm_mul_ps(p, r), _mm_set1_ps(4.16666679084301e-2f));
  p        = _mm_add_ps(_mm_mul_ps(p, r), _mm_set1_ps(1.666666716337204e-1f));
  p        = _mm_add_ps(_mm_mul_ps(p, r), _mm_set1_ps(0.5f));
  p        = _mm_mul_ps(_mm_add_ps(_mm_mul_ps(p, r), one), r);
  const __m128 pow2k   = _mm_castsi128_ps(_mm_slli_epi32(_mm_add_epi32(ki, _mm_set1_epi32(127)), 23));
  const __m128 negVal  = _mm_add_ps(_mm_mul_ps(pow2k, p), _mm_sub_ps(pow2k, one));
  const __m128 ltZero  = _mm_cmplt_ps(x.v, zero);
  return {_mm_or_ps(_mm_and_ps(ltZero, negVal), _mm_andnot_ps(ltZero, x.v))};
  }
#elif GOTHIC_PK_SIMD_NEON
struct Vec4f final {
  float32x4_t v;

  static inline Vec4f zero() noexcept { return {vdupq_n_f32(0.f)}; }
  static inline Vec4f set1(float x) noexcept { return {vdupq_n_f32(x)}; }
  static inline Vec4f set4(float a, float b, float c, float d) noexcept {
    const float arr[4] = {a, b, c, d};
    return {vld1q_f32(arr)};
    }
  static inline Vec4f load(const float* p) noexcept { return {vld1q_f32(p)}; }
  inline void         store(float* p) const noexcept { vst1q_f32(p, v); }
  };

inline Vec4f vadd(Vec4f a, Vec4f b) noexcept { return {vaddq_f32(a.v, b.v)}; }
inline Vec4f vmul(Vec4f a, Vec4f b) noexcept { return {vmulq_f32(a.v, b.v)}; }
inline Vec4f vmadd(Vec4f acc, Vec4f a, Vec4f b) noexcept { return {vaddq_f32(acc.v, vmulq_f32(a.v, b.v))}; }

inline float vhsum(Vec4f a) noexcept {
  const float32x4_t p0 = vpaddq_f32(a.v, a.v);
  const float32x4_t p1 = vpaddq_f32(p0, p0);
  return vgetq_lane_f32(p1, 0);
  }

inline Vec4f vhsum4x4(Vec4f a0, Vec4f a1, Vec4f a2, Vec4f a3) noexcept {
  const float32x4_t s01 = vpaddq_f32(a0.v, a1.v);
  const float32x4_t s23 = vpaddq_f32(a2.v, a3.v);
  return {vpaddq_f32(s01, s23)};
  }

inline Vec4f velu(Vec4f x) noexcept {
  const float32x4_t zero   = vdupq_n_f32(0.0f);
  const float32x4_t one    = vdupq_n_f32(1.0f);
  const float32x4_t xc     = vminnmq_f32(vmaxnmq_f32(x.v, vdupq_n_f32(-18.0f)), zero);
  const float32x4_t kfRaw  = vsubq_f32(vmulq_f32(xc, vdupq_n_f32(1.44269504088896341f)), vdupq_n_f32(0.5f));
  const int32x4_t   ki     = vcvtq_s32_f32(kfRaw);
  const float32x4_t kf     = vcvtq_f32_s32(ki);
  const float32x4_t r      = vsubq_f32(vsubq_f32(xc, vmulq_f32(kf, vdupq_n_f32(0.693359375f))),
                                       vmulq_f32(kf, vdupq_n_f32(-2.12194440e-4f)));
  float32x4_t p = vaddq_f32(vmulq_f32(vdupq_n_f32(1.3888889225199819e-3f), r), vdupq_n_f32(8.333333767950535e-3f));
  p             = vaddq_f32(vmulq_f32(p, r), vdupq_n_f32(4.16666679084301e-2f));
  p             = vaddq_f32(vmulq_f32(p, r), vdupq_n_f32(1.666666716337204e-1f));
  p             = vaddq_f32(vmulq_f32(p, r), vdupq_n_f32(0.5f));
  p             = vmulq_f32(vaddq_f32(vmulq_f32(p, r), one), r);
  const float32x4_t pow2k  = vreinterpretq_f32_s32(vshlq_n_s32(vaddq_s32(ki, vdupq_n_s32(127)), 23));
  const float32x4_t negVal = vaddq_f32(vmulq_f32(pow2k, p), vsubq_f32(pow2k, one));
  return {vbslq_f32(vcltq_f32(x.v, zero), negVal, x.v)};
  }
#else
struct Vec4f final {
  float v[4];

  static inline Vec4f zero() noexcept { return {{0.f, 0.f, 0.f, 0.f}}; }
  static inline Vec4f set1(float x) noexcept { return {{x, x, x, x}}; }
  static inline Vec4f set4(float a, float b, float c, float d) noexcept { return {{a, b, c, d}}; }
  static inline Vec4f load(const float* p) noexcept { return {{p[0], p[1], p[2], p[3]}}; }
  inline void         store(float* p) const noexcept { p[0] = v[0]; p[1] = v[1]; p[2] = v[2]; p[3] = v[3]; }
  };

inline Vec4f vadd(Vec4f a, Vec4f b) noexcept {
  return {{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3]}};
  }
inline Vec4f vmul(Vec4f a, Vec4f b) noexcept {
  return {{a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3]}};
  }
inline Vec4f vmadd(Vec4f acc, Vec4f a, Vec4f b) noexcept { return vadd(acc, vmul(a, b)); }
inline float vhsum(Vec4f a) noexcept { return (a.v[0] + a.v[1]) + (a.v[2] + a.v[3]); }
inline Vec4f vhsum4x4(Vec4f a0, Vec4f a1, Vec4f a2, Vec4f a3) noexcept {
  return {{vhsum(a0), vhsum(a1), vhsum(a2), vhsum(a3)}};
  }
inline Vec4f velu(Vec4f x) noexcept {
  return {{eluScalar(x.v[0]), eluScalar(x.v[1]), eluScalar(x.v[2]), eluScalar(x.v[3])}};
  }
#endif

static_assert(ParkourClipBank::FeatDim == 28, "SimdQuery28 assumes 28-D features");

struct SimdQuery28 final {
  Vec4f q[7];
  void load(const float* src) noexcept {
    for(size_t i = 0; i < 7; ++i)
      q[i] = Vec4f::load(src + i * 4);
    }
  };

inline float dot28(const SimdQuery28& sq, const float* row) noexcept {
  Vec4f acc = vmul(sq.q[0], Vec4f::load(row + 0));
  acc = vmadd(acc, sq.q[1], Vec4f::load(row + 4));
  acc = vmadd(acc, sq.q[2], Vec4f::load(row + 8));
  acc = vmadd(acc, sq.q[3], Vec4f::load(row + 12));
  acc = vmadd(acc, sq.q[4], Vec4f::load(row + 16));
  acc = vmadd(acc, sq.q[5], Vec4f::load(row + 20));
  acc = vmadd(acc, sq.q[6], Vec4f::load(row + 24));
  return vhsum(acc);
  }

// Multi-output register-blocked (8-row -> 4-row -> 1-row) SIMD Linear (+ optional vectorized ELU).
void linearInto(const float* input, const Linear& layer, float* output, bool applyElu) noexcept {
  const size_t inDim   = layer.inputs;
  const size_t outDim  = layer.outputs;
  const size_t k4      = inDim & ~size_t(3);
  const size_t kTail   = inDim & size_t(3);
  const size_t out8    = outDim & ~size_t(7);
  const size_t out4    = outDim & ~size_t(3);
  const size_t outTail = outDim & size_t(3);
  const float* w       = layer.weight.data();
  const float* b       = layer.bias.data();

  for(size_t o = 0; o < out8; o += 8) {
    const float* w0 = w + (o + 0) * inDim;
    const float* w1 = w + (o + 1) * inDim;
    const float* w2 = w + (o + 2) * inDim;
    const float* w3 = w + (o + 3) * inDim;
    const float* w4 = w + (o + 4) * inDim;
    const float* w5 = w + (o + 5) * inDim;
    const float* w6 = w + (o + 6) * inDim;
    const float* w7 = w + (o + 7) * inDim;

    Vec4f a0 = Vec4f::zero(), a1 = Vec4f::zero(), a2 = Vec4f::zero(), a3 = Vec4f::zero();
    Vec4f a4 = Vec4f::zero(), a5 = Vec4f::zero(), a6 = Vec4f::zero(), a7 = Vec4f::zero();
    for(size_t k = 0; k < k4; k += 4) {
      const Vec4f xv = Vec4f::load(input + k);
      a0 = vmadd(a0, xv, Vec4f::load(w0 + k));
      a1 = vmadd(a1, xv, Vec4f::load(w1 + k));
      a2 = vmadd(a2, xv, Vec4f::load(w2 + k));
      a3 = vmadd(a3, xv, Vec4f::load(w3 + k));
      a4 = vmadd(a4, xv, Vec4f::load(w4 + k));
      a5 = vmadd(a5, xv, Vec4f::load(w5 + k));
      a6 = vmadd(a6, xv, Vec4f::load(w6 + k));
      a7 = vmadd(a7, xv, Vec4f::load(w7 + k));
      }
    Vec4f s0 = vhsum4x4(a0, a1, a2, a3);
    Vec4f s1 = vhsum4x4(a4, a5, a6, a7);
    if(kTail != 0u) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f, t4 = 0.f, t5 = 0.f, t6 = 0.f, t7 = 0.f;
      for(size_t t = 0; t < kTail; ++t) {
        const size_t k = k4 + t;
        const float  x = input[k];
        t0 += x * w0[k]; t1 += x * w1[k]; t2 += x * w2[k]; t3 += x * w3[k];
        t4 += x * w4[k]; t5 += x * w5[k]; t6 += x * w6[k]; t7 += x * w7[k];
        }
      s0 = vadd(s0, Vec4f::set4(t0, t1, t2, t3));
      s1 = vadd(s1, Vec4f::set4(t4, t5, t6, t7));
      }
    s0 = vadd(s0, Vec4f::load(b + o));
    s1 = vadd(s1, Vec4f::load(b + o + 4));
    if(applyElu) {
      s0 = velu(s0);
      s1 = velu(s1);
      }
    s0.store(output + o);
    s1.store(output + o + 4);
    }
  if(out8 < out4) {
    const size_t o  = out8;
    const float* w0 = w + (o + 0) * inDim;
    const float* w1 = w + (o + 1) * inDim;
    const float* w2 = w + (o + 2) * inDim;
    const float* w3 = w + (o + 3) * inDim;
    Vec4f a0 = Vec4f::zero(), a1 = Vec4f::zero(), a2 = Vec4f::zero(), a3 = Vec4f::zero();
    for(size_t k = 0; k < k4; k += 4) {
      const Vec4f xv = Vec4f::load(input + k);
      a0 = vmadd(a0, xv, Vec4f::load(w0 + k));
      a1 = vmadd(a1, xv, Vec4f::load(w1 + k));
      a2 = vmadd(a2, xv, Vec4f::load(w2 + k));
      a3 = vmadd(a3, xv, Vec4f::load(w3 + k));
      }
    Vec4f s0 = vhsum4x4(a0, a1, a2, a3);
    if(kTail != 0u) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
      for(size_t t = 0; t < kTail; ++t) {
        const size_t k = k4 + t;
        const float  x = input[k];
        t0 += x * w0[k]; t1 += x * w1[k]; t2 += x * w2[k]; t3 += x * w3[k];
        }
      s0 = vadd(s0, Vec4f::set4(t0, t1, t2, t3));
      }
    s0 = vadd(s0, Vec4f::load(b + o));
    if(applyElu)
      s0 = velu(s0);
    s0.store(output + o);
    }
  for(size_t t = 0; t < outTail; ++t) {
    const size_t o = out4 + t;
    const float  v = dot4Scalar(input, w + o * inDim, inDim) + b[o];
    output[o] = applyElu ? eluScalar(v) : v;
    }
  }

// Branchless Conv2d(inCh=1, outCh=16, 21x21 -> 11x11, k=3, s=2, p=1) + ELU using a zero-padded 23x23 stack buffer
// and prepacked [4][9][4] weights (4 output channels computed in parallel per pixel).
void conv0_21x21_1to16_s2p1_elu(const float* input, const float* packedWeight,
                                const float* bias, float* output) noexcept {
  constexpr size_t inH = 21, inW = 21, padW = 23, outH = 11, outW = 11, outPlane = outH * outW;
  float pad[padW * padW]{};
  for(size_t y = 0; y < inH; ++y)
    std::memcpy(pad + (y + 1) * padW + 1, input + y * inW, inW * sizeof(float));

  for(size_t oy = 0; oy < outH; ++oy) {
    const float* row0 = pad + (oy * 2) * padW;
    const float* row1 = row0 + padW;
    const float* row2 = row1 + padW;
    for(size_t ox = 0; ox < outW; ++ox) {
      const size_t px = oy * outW + ox;
      const size_t x  = ox * 2;
      const Vec4f p0 = Vec4f::set1(row0[x + 0]);
      const Vec4f p1 = Vec4f::set1(row0[x + 1]);
      const Vec4f p2 = Vec4f::set1(row0[x + 2]);
      const Vec4f p3 = Vec4f::set1(row1[x + 0]);
      const Vec4f p4 = Vec4f::set1(row1[x + 1]);
      const Vec4f p5 = Vec4f::set1(row1[x + 2]);
      const Vec4f p6 = Vec4f::set1(row2[x + 0]);
      const Vec4f p7 = Vec4f::set1(row2[x + 1]);
      const Vec4f p8 = Vec4f::set1(row2[x + 2]);
      for(size_t g = 0; g < 4; ++g) {
        const float* wg = packedWeight + g * 36;
        Vec4f acc = Vec4f::load(bias + g * 4);
        acc = vmadd(acc, p0, Vec4f::load(wg +  0));
        acc = vmadd(acc, p1, Vec4f::load(wg +  4));
        acc = vmadd(acc, p2, Vec4f::load(wg +  8));
        acc = vmadd(acc, p3, Vec4f::load(wg + 12));
        acc = vmadd(acc, p4, Vec4f::load(wg + 16));
        acc = vmadd(acc, p5, Vec4f::load(wg + 20));
        acc = vmadd(acc, p6, Vec4f::load(wg + 24));
        acc = vmadd(acc, p7, Vec4f::load(wg + 28));
        acc = vmadd(acc, p8, Vec4f::load(wg + 32));
        acc = velu(acc);
        alignas(16) float tmp[4];
        acc.store(tmp);
        const size_t ocBase = g * 4;
        output[(ocBase + 0) * outPlane + px] = tmp[0];
        output[(ocBase + 1) * outPlane + px] = tmp[1];
        output[(ocBase + 2) * outPlane + px] = tmp[2];
        output[(ocBase + 3) * outPlane + px] = tmp[3];
        }
      }
    }
  }

// Interior/border-specialized im2col for Conv2d(k=3, s=2, p=1) -> [outH*outW, inCh*9],
// followed by 4-channel x 2-pixel SIMD register-blocked GEMM + vectorized ELU.
void conv3x3Stride2Pad1EluIm2Col(const float* input, size_t inCh, size_t inH, size_t inW,
                                 const float* weight, const float* bias, size_t outCh,
                                 float* im2colBuf, float* output) noexcept {
  const size_t outH      = (inH + 2 - 3) / 2 + 1;
  const size_t outW      = (inW + 2 - 3) / 2 + 1;
  const size_t inPlane   = inH * inW;
  const size_t outPixels = outH * outW;
  const size_t kDim      = inCh * 9;

  for(size_t oy = 0; oy < outH; ++oy) {
    const int  iy0       = int(oy) * 2 - 1;
    const bool yInterior = (iy0 >= 0 && iy0 + 2 < int(inH));
    const int  kyBeg     = iy0 < 0 ? -iy0 : 0;
    const int  kyEnd     = (iy0 + 3 > int(inH)) ? (int(inH) - iy0) : 3;
    for(size_t ox = 0; ox < outW; ++ox) {
      const int ix0 = int(ox) * 2 - 1;
      float* dstRow = im2colBuf + (oy * outW + ox) * kDim;
      if(yInterior && ix0 >= 0 && ix0 + 2 < int(inW)) {
        const size_t baseOff = size_t(iy0) * inW + size_t(ix0);
        float* dst = dstRow;
        for(size_t ic = 0; ic < inCh; ++ic) {
          const float* p = input + ic * inPlane + baseOff;
          dst[0] = p[0];           dst[1] = p[1];           dst[2] = p[2];
          dst[3] = p[inW];         dst[4] = p[inW + 1];     dst[5] = p[inW + 2];
          dst[6] = p[2 * inW];     dst[7] = p[2 * inW + 1]; dst[8] = p[2 * inW + 2];
          dst += 9;
          }
        } else {
        std::memset(dstRow, 0, kDim * sizeof(float));
        const int kxBeg = ix0 < 0 ? -ix0 : 0;
        const int kxEnd = (ix0 + 3 > int(inW)) ? (int(inW) - ix0) : 3;
        for(size_t ic = 0; ic < inCh; ++ic) {
          const float* inPtr = input + ic * inPlane;
          float* dstCh = dstRow + ic * 9;
          for(int ky = kyBeg; ky < kyEnd; ++ky) {
            const float* row = inPtr + size_t(iy0 + ky) * inW;
            float* dRow = dstCh + size_t(ky) * 3;
            for(int kx = kxBeg; kx < kxEnd; ++kx)
              dRow[size_t(kx)] = row[size_t(ix0 + kx)];
            }
          }
        }
      }
    }

  const size_t oc4     = outCh & ~size_t(3);
  const size_t ocTail  = outCh & size_t(3);
  const size_t px2     = outPixels & ~size_t(1);
  const size_t k4      = kDim & ~size_t(3);
  const size_t kTail   = kDim & size_t(3);

  for(size_t oc = 0; oc < oc4; oc += 4) {
    const float* w0 = weight + (oc + 0) * kDim;
    const float* w1 = weight + (oc + 1) * kDim;
    const float* w2 = weight + (oc + 2) * kDim;
    const float* w3 = weight + (oc + 3) * kDim;
    const Vec4f  b4 = Vec4f::load(bias + oc);
    float* out0 = output + (oc + 0) * outPixels;
    float* out1 = output + (oc + 1) * outPixels;
    float* out2 = output + (oc + 2) * outPixels;
    float* out3 = output + (oc + 3) * outPixels;

    for(size_t px = 0; px < px2; px += 2) {
      const float* x0 = im2colBuf + (px + 0) * kDim;
      const float* x1 = im2colBuf + (px + 1) * kDim;
      Vec4f a00 = Vec4f::zero(), a10 = Vec4f::zero(), a20 = Vec4f::zero(), a30 = Vec4f::zero();
      Vec4f a01 = Vec4f::zero(), a11 = Vec4f::zero(), a21 = Vec4f::zero(), a31 = Vec4f::zero();
      for(size_t k = 0; k < k4; k += 4) {
        const Vec4f xv0 = Vec4f::load(x0 + k);
        const Vec4f xv1 = Vec4f::load(x1 + k);
        const Vec4f wv0 = Vec4f::load(w0 + k);
        const Vec4f wv1 = Vec4f::load(w1 + k);
        const Vec4f wv2 = Vec4f::load(w2 + k);
        const Vec4f wv3 = Vec4f::load(w3 + k);
        a00 = vmadd(a00, wv0, xv0);
        a10 = vmadd(a10, wv1, xv0);
        a20 = vmadd(a20, wv2, xv0);
        a30 = vmadd(a30, wv3, xv0);
        a01 = vmadd(a01, wv0, xv1);
        a11 = vmadd(a11, wv1, xv1);
        a21 = vmadd(a21, wv2, xv1);
        a31 = vmadd(a31, wv3, xv1);
        }
      Vec4f v0 = vadd(vhsum4x4(a00, a10, a20, a30), b4);
      Vec4f v1 = vadd(vhsum4x4(a01, a11, a21, a31), b4);
      if(kTail != 0u) {
        float t00 = 0.f, t10 = 0.f, t20 = 0.f, t30 = 0.f;
        float t01 = 0.f, t11 = 0.f, t21 = 0.f, t31 = 0.f;
        for(size_t t = 0; t < kTail; ++t) {
          const size_t k   = k4 + t;
          const float  sx0 = x0[k], sx1 = x1[k];
          t00 += w0[k] * sx0; t10 += w1[k] * sx0; t20 += w2[k] * sx0; t30 += w3[k] * sx0;
          t01 += w0[k] * sx1; t11 += w1[k] * sx1; t21 += w2[k] * sx1; t31 += w3[k] * sx1;
          }
        v0 = vadd(v0, Vec4f::set4(t00, t10, t20, t30));
        v1 = vadd(v1, Vec4f::set4(t01, t11, t21, t31));
        }
      v0 = velu(v0);
      v1 = velu(v1);
      alignas(16) float r0[4], r1[4];
      v0.store(r0);
      v1.store(r1);
      out0[px] = r0[0]; out0[px + 1] = r1[0];
      out1[px] = r0[1]; out1[px + 1] = r1[1];
      out2[px] = r0[2]; out2[px + 1] = r1[2];
      out3[px] = r0[3]; out3[px + 1] = r1[3];
      }
    if(px2 < outPixels) {
      const size_t px = px2;
      const float* x0 = im2colBuf + px * kDim;
      Vec4f a0 = Vec4f::zero(), a1 = Vec4f::zero(), a2 = Vec4f::zero(), a3 = Vec4f::zero();
      for(size_t k = 0; k < k4; k += 4) {
        const Vec4f xv = Vec4f::load(x0 + k);
        a0 = vmadd(a0, Vec4f::load(w0 + k), xv);
        a1 = vmadd(a1, Vec4f::load(w1 + k), xv);
        a2 = vmadd(a2, Vec4f::load(w2 + k), xv);
        a3 = vmadd(a3, Vec4f::load(w3 + k), xv);
        }
      Vec4f v0 = vadd(vhsum4x4(a0, a1, a2, a3), b4);
      if(kTail != 0u) {
        float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
        for(size_t t = 0; t < kTail; ++t) {
          const size_t k  = k4 + t;
          const float  sx = x0[k];
          t0 += w0[k] * sx; t1 += w1[k] * sx; t2 += w2[k] * sx; t3 += w3[k] * sx;
          }
        v0 = vadd(v0, Vec4f::set4(t0, t1, t2, t3));
        }
      v0 = velu(v0);
      alignas(16) float r0[4];
      v0.store(r0);
      out0[px] = r0[0];
      out1[px] = r0[1];
      out2[px] = r0[2];
      out3[px] = r0[3];
      }
    }
  for(size_t t = 0; t < ocTail; ++t) {
    const size_t oc   = oc4 + t;
    const float* wOc  = weight + oc * kDim;
    const float  bVal = bias[oc];
    float*       outC = output + oc * outPixels;
    for(size_t px = 0; px < outPixels; ++px)
      outC[px] = eluScalar(dot4Scalar(wOc, im2colBuf + px * kDim, kDim) + bVal);
    }
  }

std::string requireString(const rapidjson::Value& obj, const char* name) {
  if(!obj.IsObject() || !obj.HasMember(name) || !obj[name].IsString())
    failParkour(std::string("missing string header field: ") + name);
  return {obj[name].GetString(), obj[name].GetStringLength()};
  }

} // namespace

Linear ParkourNet::loadLinear(const TensorFile& file, const std::string& prefix, size_t inDim, size_t outDim) {
  const auto& w = file.tensor(prefix + ".weight", {outDim, inDim});
  const auto& b = file.tensor(prefix + ".bias", {outDim});
  Linear layer;
  layer.inputs  = inDim;
  layer.outputs = outDim;
  layer.weight  = w.values;
  layer.bias    = b.values;
  return layer;
  }

ParkourNet::Conv2d3x3 ParkourNet::loadConv(const TensorFile& file, const std::string& prefix,
                                           size_t inCh, size_t outCh) {
  const auto& w = file.tensor(prefix + ".weight", {outCh, inCh, 3, 3});
  const auto& b = file.tensor(prefix + ".bias", {outCh});
  Conv2d3x3 layer;
  layer.inCh   = inCh;
  layer.outCh  = outCh;
  layer.weight = w.values;
  layer.bias   = b.values;
  return layer;
  }

ParkourNet::ParkourNet(const std::filesystem::path& path) {
  TensorFile file(path);
  const auto& hdr = file.header;
  if(requireString(hdr, "format") != "parkournet.v1")
    failParkour("unsupported format (expected parkournet.v1)");
  domainName = requireString(hdr, "domain");
  ckptSha = hdr.HasMember("checkpoint_sha256") && hdr["checkpoint_sha256"].IsString()
              ? std::string(hdr["checkpoint_sha256"].GetString(), hdr["checkpoint_sha256"].GetStringLength())
              : std::string();
  if(!hdr.HasMember("skill_bit") || !hdr["skill_bit"].IsUint64() || hdr["skill_bit"].GetUint64() >= 64)
    failParkour("invalid skill_bit (expected 0..63)");
  skillBitIndex = uint8_t(hdr["skill_bit"].GetUint64());

  if(hdr.HasMember("action_scale") && hdr["action_scale"].IsNumber()) {
    actScale = float(hdr["action_scale"].GetDouble());
    if(!std::isfinite(actScale) || actScale <= 0.f || actScale > 2.f)
      failParkour("invalid action_scale");
    }

  const auto& meanT = file.tensor("vec_norm.mean", {VecDim});
  const auto& varT  = file.tensor("vec_norm.var", {VecDim});
  for(size_t i = 0; i < VecDim; ++i) {
    vecMean[i] = meanT.values[i];
    const float v = std::max(varT.values[i], 0.01f);
    vecInvStd[i] = 1.0f / std::sqrt(v + 1.e-5f);
    }

  conv0  = loadConv(file, "hf_cnn.conv.0", 1, 16);
  conv1  = loadConv(file, "hf_cnn.conv.2", 16, 32);
  conv2  = loadConv(file, "hf_cnn.conv.4", 32, 32);
  for(size_t g = 0; g < 4; ++g) {
    for(size_t tap = 0; tap < 9; ++tap) {
      for(size_t c = 0; c < 4; ++c)
        conv0Packed[(g * 9 + tap) * 4 + c] = conv0.weight[(g * 4 + c) * 9 + tap];
      }
    }
  hfFc   = loadLinear(file, "hf_cnn.fc", 32 * 3 * 3, HfOutDim);
  trunk0 = loadLinear(file, "trunk.0", TrunkIn, 512);
  trunk1 = loadLinear(file, "trunk.2", 512, 512);
  trunk2 = loadLinear(file, "trunk.4", 512, 256);
  mu     = loadLinear(file, "mu", 256, ActDim);
  }

void ParkourNet::evaluate(const float* vecObs, const float* heightmap21x21,
                          float* outAction28, Workspace& ws) const {
  for(size_t i = 0; i < VecDim; ++i) {
    const float raw = std::isfinite(vecObs[i]) ? vecObs[i] : 0.f;
    ws.trunkIn[i] = std::clamp((raw - vecMean[i]) * vecInvStd[i], -5.0f, 5.0f);
    }

  conv0_21x21_1to16_s2p1_elu(heightmap21x21, conv0Packed.data(), conv0.bias.data(), ws.conv0.data());
  conv3x3Stride2Pad1EluIm2Col(ws.conv0.data(), 16, 11, 11, conv1.weight.data(), conv1.bias.data(), 32,
                              ws.im2col.data(), ws.conv1.data());
  conv3x3Stride2Pad1EluIm2Col(ws.conv1.data(), 32, 6, 6, conv2.weight.data(), conv2.bias.data(), 32,
                              ws.im2col.data(), ws.conv2.data());
  linearInto(ws.conv2.data(), hfFc, ws.trunkIn.data() + VecDim, false);

  linearInto(ws.trunkIn.data(), trunk0, ws.h0.data(), true);
  linearInto(ws.h0.data(), trunk1, ws.h1.data(), true);
  linearInto(ws.h1.data(), trunk2, ws.h2.data(), true);
  linearInto(ws.h2.data(), mu, outAction28, false);
  for(size_t i = 0; i < ActDim; ++i)
    outAction28[i] = std::tanh(outAction28[i]);
  }

ParkourClipBank::ParkourClipBank(const std::filesystem::path& path) {
  TensorFile file(path);
  const auto& hdr = file.header;
  if(requireString(hdr, "format") != "parkourclips.v1")
    failParkour("unsupported clip bank format (expected parkourclips.v1)");
  bankKind = requireString(hdr, "bank_kind");
  if(bankKind != "loco" && bankKind != "parkour")
    failParkour("unknown bank_kind: " + bankKind);
  if(hdr.HasMember("stand_pz") && hdr["stand_pz"].IsNumber())
    standPz = float(hdr["stand_pz"].GetDouble());
  if(!hdr.HasMember("num_frames") || !hdr["num_frames"].IsUint64() || hdr["num_frames"].GetUint64() == 0)
    failParkour("missing num_frames in clip bank");
  numFrames = size_t(hdr["num_frames"].GetUint64());
  if(!hdr.HasMember("num_clips") || !hdr["num_clips"].IsUint64() || hdr["num_clips"].GetUint64() == 0)
    failParkour("missing num_clips in clip bank");
  const size_t numClips = size_t(hdr["num_clips"].GetUint64());

  fRp = file.tensor("f_rp", {numFrames, 3}).values;
  fRr = file.tensor("f_rr", {numFrames, 4}).values;
  fLv = file.tensor("f_lv", {numFrames, 3}).values;
  fDp = file.tensor("f_dp", {numFrames, DofCount}).values;
  fKl = file.tensor("f_kl", {numFrames, KeyDim}).values;

  if(bankKind == "loco") {
    const auto& cm = file.tensor("c_meta", {numClips, 4}).values;
    locoClips.resize(numClips);
    for(size_t i = 0; i < numClips; ++i) {
      const uint32_t st = uint32_t(cm[i * 4 + 0]);
      const uint32_t ln = uint32_t(cm[i * 4 + 1]);
      if(ln == 0 || size_t(st) + size_t(ln) > numFrames)
        failParkour("loco clip out of bounds");
      locoClips[i] = {st, ln, uint8_t(cm[i * 4 + 2])};
      }
    if(!hdr.HasMember("num_queries") || !hdr["num_queries"].IsUint64() || hdr["num_queries"].GetUint64() == 0)
      failParkour("missing num_queries in loco clip bank");
    numQueries = size_t(hdr["num_queries"].GetUint64());
    const auto& fs = file.tensor("feat_scale", {FeatDim}).values;
    std::copy_n(fs.begin(), FeatDim, featScale.begin());
    const auto& rawFeatsScaled = file.tensor("q_feats_scaled", {numQueries, FeatDim}).values;
    const auto& rawFeatsSq     = file.tensor("q_feats_sq", {numQueries}).values;
    const auto& qm             = file.tensor("q_meta", {numQueries, 10}).values;

    // Pass 1: validate and count queries per kind bucket [0..31] (overflow kinds >= 32 stored in bucket 32).
    std::array<size_t, KindBucketCount + 1> counts{};
    for(size_t i = 0; i < numQueries; ++i) {
      const float*   r      = qm.data() + i * 10;
      const uint32_t clipId = uint32_t(r[0]);
      if(clipId >= numClips)
        failParkour("query clip id out of bounds");
      const float  kindF  = r[2];
      const size_t bucket = (std::isfinite(kindF) && kindF >= 0.f && kindF < float(KindBucketCount))
                              ? size_t(kindF)
                              : KindBucketCount;
      ++counts[bucket];
      }

    kindOffset[0] = 0;
    for(size_t b = 0; b <= KindBucketCount; ++b)
      kindOffset[b + 1] = kindOffset[b] + counts[b];

    // Pass 2: scatter into kind-partitioned SoA arrays preserving original order within each kind.
    qFeatsScaled.resize(numQueries * FeatDim);
    qFeatsSq.resize(numQueries);
    qSpeed.resize(numQueries);
    qVx0.resize(numQueries);
    qClipEndSpd.resize(numQueries);
    qStraightFlags.resize(numQueries);
    qClipId.resize(numQueries);
    qFrame.resize(numQueries);
    qOrigIdx.resize(numQueries);

    std::array<size_t, KindBucketCount + 1> cursor{};
    for(size_t b = 0; b <= KindBucketCount; ++b)
      cursor[b] = kindOffset[b];

    for(size_t i = 0; i < numQueries; ++i) {
      const float*   r      = qm.data() + i * 10;
      const uint32_t clipId = uint32_t(r[0]);
      const uint32_t frame  = uint32_t(r[1]);
      const float    kindF  = r[2];
      const float    speed  = r[3];
      const float    dy12   = r[5];
      const float    dy24   = r[6];
      const float    endSpd = r[7];
      const float    vx0    = r[8];
      const float    lat12  = r[9];

      const size_t bucket = (std::isfinite(kindF) && kindF >= 0.f && kindF < float(KindBucketCount))
                              ? size_t(kindF)
                              : KindBucketCount;
      const size_t dst    = cursor[bucket]++;

      std::memcpy(qFeatsScaled.data() + dst * FeatDim, rawFeatsScaled.data() + i * FeatDim, FeatDim * sizeof(float));
      qFeatsSq[dst]    = rawFeatsSq[i];
      qSpeed[dst]      = speed;
      qVx0[dst]        = vx0;
      qClipEndSpd[dst] = endSpd;
      uint8_t sflags   = 0u;
      if(!(dy24 > 0.28f || lat12 > 0.16f))
        sflags |= kTier2Bit;
      if(!(dy12 > 0.35f))
        sflags |= kTier1Bit;
      qStraightFlags[dst] = sflags;
      qClipId[dst]        = clipId;
      qFrame[dst]         = frame;
      qOrigIdx[dst]       = uint32_t(i);
      }
    } else {
    const auto& cm = file.tensor("c_meta", {numClips, 6}).values;
    const bool hasNames = hdr.HasMember("clip_names") && hdr["clip_names"].IsArray() &&
                          hdr["clip_names"].Size() == numClips;
    parkourClips.resize(numClips);
    for(size_t i = 0; i < numClips; ++i) {
      const float* r = cm.data() + i * 6;
      const uint32_t st = uint32_t(r[0]);
      const uint32_t ln = uint32_t(r[1]);
      if(ln == 0 || size_t(st) + size_t(ln) > numFrames)
        failParkour("parkour clip out of bounds");
      ParkourClipMeta m;
      m.start        = st;
      m.length       = ln;
      m.skillBit     = uint8_t(r[2]);
      m.scenario     = uint8_t(r[3]);
      m.obstacleH    = r[4];
      m.maneuverKind = uint8_t(r[5]);
      if(hasNames && hdr["clip_names"][rapidjson::SizeType(i)].IsString()) {
        const auto& s = hdr["clip_names"][rapidjson::SizeType(i)];
        m.name.assign(s.GetString(), s.GetStringLength());
        }
      parkourClips[i] = std::move(m);
      }
    }
  }

ParkourClipBank::Frame ParkourClipBank::sampleFrame(size_t clipId, int32_t frameIdx) const {
  uint32_t start = 0;
  uint32_t len = 1;
  if(isLoco()) {
    const auto& c = locoClips.at(clipId);
    start = c.start;
    len = c.length;
    } else {
    const auto& c = parkourClips.at(clipId);
    start = c.start;
    len = c.length;
    }
  const uint32_t clamped = uint32_t(std::clamp(frameIdx, int32_t(0), int32_t(len - 1)));
  const size_t gi = size_t(start) + size_t(clamped);

  Frame out;
  std::memcpy(out.rootPos.data(),     fRp.data() + gi * 3,        3 * sizeof(float));
  std::memcpy(out.rootRotWxyz.data(), fRr.data() + gi * 4,        4 * sizeof(float));
  std::memcpy(out.linVel.data(),      fLv.data() + gi * 3,        3 * sizeof(float));
  std::memcpy(out.dofPos.data(),      fDp.data() + gi * DofCount, DofCount * sizeof(float));
  std::memcpy(out.keyLocal.data(),    fKl.data() + gi * KeyDim,   KeyDim * sizeof(float));
  return out;
  }

template<bool TrackStats>
ParkourClipBank::LocoMatch ParkourClipBank::queryLocoImpl(const std::array<float, FeatDim>& rawFeat,
                                                          const LocoQueryFilter& filter,
                                                          LocoQueryStats* stats) const {
  if constexpr(TrackStats)
    *stats = {};
  if(!isLoco() || numQueries == 0 || filter.allowedKindMask == 0u)
    return {};

  std::array<float, FeatDim> qs{};
  float qSq = 0.f;
  for(size_t i = 0; i < FeatDim; ++i) {
    qs[i] = rawFeat[i] * featScale[i];
    qSq += qs[i] * qs[i];
    }
  SimdQuery28 sq;
  sq.load(qs.data());

  const float*    featsPtr   = qFeatsScaled.data();
  const float*    featsSqPtr = qFeatsSq.data();
  const float*    speedPtr   = qSpeed.data();
  const float*    vx0Ptr     = qVx0.data();
  const float*    endSpdPtr  = qClipEndSpd.data();
  const uint8_t*  sflagsPtr  = qStraightFlags.data();
  const uint32_t* clipIdPtr  = qClipId.data();
  const uint32_t* framePtr   = qFrame.data();
  const uint32_t* origIdxPtr = qOrigIdx.data();

  const float    maxV0     = filter.maxV0;
  const float    minV0     = filter.minV0;
  const float    maxVx0    = filter.maxVx0;
  const float    maxEndSpd = filter.maxEndSpd;
  const bool     hasHyst   = (filter.curClip >= 0);
  const uint32_t curClipU  = hasHyst ? uint32_t(filter.curClip) : 0u;
  const int32_t  curFrame  = filter.curFrame;
  const float    hyst      = filter.hysteresis;

  struct TierBest final {
    float    cost    = std::numeric_limits<float>::infinity();
    uint32_t origIdx = std::numeric_limits<uint32_t>::max();
    size_t   slot    = 0;
    bool     valid   = false;
    };

  auto updateBest = [&](TierBest& b, float d2, size_t idx) noexcept -> bool {
    if(d2 < b.cost) {
      b.cost    = d2;
      b.origIdx = origIdxPtr[idx];
      b.slot    = idx;
      b.valid   = true;
      return true;
      }
    if(b.valid && d2 == b.cost) {
      const uint32_t orig = origIdxPtr[idx];
      if(orig < b.origIdx) {
        b.origIdx = orig;
        b.slot    = idx;
        }
      }
    return b.valid;
    };

  // Match Phase 1 motion_matcher.py straight-line trajectory filter for forward locomotion
  // (not step_back = kind 7): track best (tier2, tier1, tier0) in a single pass over allowed kinds.
  const bool              wantStraight = ((filter.allowedKindMask & (1u << 7)) == 0u);
  [[maybe_unused]] size_t scanned      = 0;
  [[maybe_unused]] size_t dotEvaluated = 0;

  TierBest best2, best1, best0;
  uint8_t  reqMask = 0u;

  uint32_t kindMask = filter.allowedKindMask;
  while(kindMask != 0u) {
    const uint32_t k   = countTrailingZeros32(kindMask);
    kindMask &= (kindMask - 1u);
    const size_t   beg = kindOffset[k];
    const size_t   end = kindOffset[k + 1];
    if(beg == end)
      continue;

    if(wantStraight) {
      for(size_t idx = beg; idx < end; ++idx) {
        if constexpr(TrackStats)
          ++scanned;
        const uint8_t sf = sflagsPtr[idx];
        if(reqMask != 0u && (sf & reqMask) == 0u)
          continue;
        const float spd = speedPtr[idx];
        if(spd > maxV0 || spd < minV0)
          continue;
        if(vx0Ptr[idx] > maxVx0 || endSpdPtr[idx] > maxEndSpd)
          continue;

        if constexpr(TrackStats)
          ++dotEvaluated;
        float d2 = qSq + featsSqPtr[idx] - 2.f * dot28(sq, featsPtr + idx * FeatDim);
        if(d2 < 0.f)
          d2 = 0.f;
        if(hasHyst && clipIdPtr[idx] == curClipU && std::abs(int32_t(framePtr[idx]) - curFrame) <= 4)
          d2 = std::max(0.f, d2 - hyst);

        if((sf & kTier2Bit) != 0u) {
          if(updateBest(best2, d2, idx))
            reqMask = kTier2Bit;
          } else if((sf & kTier1Bit) != 0u) {
          if(updateBest(best1, d2, idx) && reqMask == 0u)
            reqMask = kTier2Bit | kTier1Bit;
          } else {
          updateBest(best0, d2, idx);
          }
        }
      } else {
      for(size_t idx = beg; idx < end; ++idx) {
        if constexpr(TrackStats)
          ++scanned;
        const float spd = speedPtr[idx];
        if(spd > maxV0 || spd < minV0)
          continue;
        if(vx0Ptr[idx] > maxVx0 || endSpdPtr[idx] > maxEndSpd)
          continue;

        if constexpr(TrackStats)
          ++dotEvaluated;
        float d2 = qSq + featsSqPtr[idx] - 2.f * dot28(sq, featsPtr + idx * FeatDim);
        if(d2 < 0.f)
          d2 = 0.f;
        if(hasHyst && clipIdPtr[idx] == curClipU && std::abs(int32_t(framePtr[idx]) - curFrame) <= 4)
          d2 = std::max(0.f, d2 - hyst);

        updateBest(best0, d2, idx);
        }
      }
    }

  const TierBest* chosen = best2.valid ? &best2 : (best1.valid ? &best1 : (best0.valid ? &best0 : nullptr));

  if constexpr(TrackStats) {
    stats->candidatesScanned = scanned;
    stats->dotEvaluated      = dotEvaluated;
    stats->resolvedTier      = best2.valid ? 2u : (best1.valid ? 1u : (best0.valid ? 0u : 255u));
    }

  if(chosen == nullptr)
    return {};

  LocoMatch res;
  res.clipId = clipIdPtr[chosen->slot];
  res.frame  = framePtr[chosen->slot];
  res.cost   = chosen->cost;
  res.valid  = true;
  return res;
  }

ParkourClipBank::LocoMatch ParkourClipBank::queryLoco(const std::array<float, FeatDim>& rawFeat,
                                                      const LocoQueryFilter& filter) const {
  return queryLocoImpl<false>(rawFeat, filter, nullptr);
  }

ParkourClipBank::LocoMatch ParkourClipBank::queryLoco(const std::array<float, FeatDim>& rawFeat,
                                                      const LocoQueryFilter& filter,
                                                      LocoQueryStats& stats) const {
  return queryLocoImpl<true>(rawFeat, filter, &stats);
  }

int32_t ParkourClipBank::selectParkourClip(uint64_t enabledSkills, uint8_t maneuverKind, float obstacleHeightM) const {
  if(!isParkour())
    return -1;
  int32_t bestIdx = -1;
  float bestErr = std::numeric_limits<float>::infinity();
  for(size_t i = 0; i < parkourClips.size(); ++i) {
    const auto& c = parkourClips[i];
    if(c.skillBit >= 64 || ((enabledSkills >> c.skillBit) & 1ull) == 0ull)
      continue;
    if(c.maneuverKind != maneuverKind)
      continue;
    const float err = std::abs(c.obstacleH - obstacleHeightM);
    if(err < bestErr) {
      bestErr = err;
      bestIdx = int32_t(i);
      }
    }
  return bestIdx;
  }

} // namespace SmallNet
