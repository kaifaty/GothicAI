#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Point>

#include <cmath>
#include <cstddef>
#include <limits>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define OPENGOTHIC_ANIMMATH_SSE2 1
#include <emmintrin.h>
#elif defined(__ARM_NEON)
#define OPENGOTHIC_ANIMMATH_NEON 1
#include <arm_neon.h>
#endif

#include "asset/modeltypes.h"

inline float mixFloat(float x, float y, float a) {
  return x+(y-x)*a;
  }

inline asset::Quat slerp(const asset::Quat& x, const asset::Quat& y, float a) {
  if(a==0.f)
    return x;
  if(x.w==y.w && x.x==y.x && x.y==y.y && x.z==y.z)
    return x;

#if defined(OPENGOTHIC_ANIMMATH_SSE2)
  const __m128 vx = _mm_loadu_ps(&x.w);
  __m128       vz = _mm_loadu_ps(&y.w);
  // Exact order: ((x.x*y.x + x.y*y.y) + x.z*y.z) + x.w*y.w
  const __m128 p = _mm_mul_ps(vx, vz);
  __m128 s = _mm_add_ss(_mm_shuffle_ps(p, p, _MM_SHUFFLE(1,1,1,1)), _mm_movehl_ps(p, p));
  s = _mm_add_ss(s, _mm_shuffle_ps(p, p, _MM_SHUFFLE(3,3,3,3)));
  s = _mm_add_ss(s, p);
  float cosTheta = _mm_cvtss_f32(s);
  if(cosTheta < 0.f) {
    vz = _mm_xor_ps(vz, _mm_set1_ps(-0.f));
    cosTheta = -cosTheta;
    }
  if(cosTheta > 0.9995f) {
    const __m128 q  = _mm_add_ps(vx, _mm_mul_ps(_mm_sub_ps(vz, vx), _mm_set1_ps(a)));
    const __m128 q2 = _mm_mul_ps(q, q);
    __m128 ls = _mm_add_ss(q2, _mm_shuffle_ps(q2, q2, _MM_SHUFFLE(1,1,1,1)));
    ls = _mm_add_ss(ls, _mm_movehl_ps(q2, q2));
    ls = _mm_add_ss(ls, _mm_shuffle_ps(q2, q2, _MM_SHUFFLE(3,3,3,3)));
    const float invLen = 1.f / std::sqrt(_mm_cvtss_f32(ls));
    asset::Quat out;
    _mm_storeu_ps(&out.w, _mm_mul_ps(q, _mm_set1_ps(invLen)));
    return out;
    }
  const float angle  = std::acos(cosTheta);
  const float invDiv = 1.f / std::sin(angle);
  const float kx     = std::sin((1.f - a) * angle) * invDiv;
  const float kz     = std::sin(a * angle) * invDiv;
  asset::Quat out;
  _mm_storeu_ps(&out.w, _mm_add_ps(_mm_mul_ps(vx, _mm_set1_ps(kx)), _mm_mul_ps(vz, _mm_set1_ps(kz))));
  return out;
#elif defined(OPENGOTHIC_ANIMMATH_NEON) && defined(__aarch64__)
  const float32x4_t vx = vld1q_f32(&x.w);
  float32x4_t       vz = vld1q_f32(&y.w);
  const float32x4_t p  = vmulq_f32(vx, vz);
  float cosTheta = ((vgetq_lane_f32(p, 1) + vgetq_lane_f32(p, 2)) + vgetq_lane_f32(p, 3)) + vgetq_lane_f32(p, 0);
  if(cosTheta < 0.f) {
    vz = vnegq_f32(vz);
    cosTheta = -cosTheta;
    }
  if(cosTheta > 0.9995f) {
    const float32x4_t q  = vaddq_f32(vx, vmulq_f32(vsubq_f32(vz, vx), vdupq_n_f32(a)));
    const float32x4_t q2 = vmulq_f32(q, q);
    const float l2 = ((vgetq_lane_f32(q2, 0) + vgetq_lane_f32(q2, 1)) + vgetq_lane_f32(q2, 2)) + vgetq_lane_f32(q2, 3);
    const float invLen = 1.f / std::sqrt(l2);
    asset::Quat out;
    vst1q_f32(&out.w, vmulq_f32(q, vdupq_n_f32(invLen)));
    return out;
    }
  const float angle  = std::acos(cosTheta);
  const float invDiv = 1.f / std::sin(angle);
  const float kx     = std::sin((1.f - a) * angle) * invDiv;
  const float kz     = std::sin(a * angle) * invDiv;
  asset::Quat out;
  vst1q_f32(&out.w, vaddq_f32(vmulq_f32(vx, vdupq_n_f32(kx)), vmulq_f32(vz, vdupq_n_f32(kz))));
  return out;
#else
  asset::Quat z = y;

  float cosTheta = x.x*y.x + x.y*y.y + x.z*y.z + x.w*y.w;
  // If cosTheta < 0, the interpolation will take the long way around the sphere.
  // To fix this, one quat must be negated.
  if(cosTheta < 0.f) {
    z.x = -y.x;
    z.y = -y.y;
    z.z = -y.z;
    z.w = -y.w;
    cosTheta = -cosTheta;
    }

  // Perform normalized linear interpolation when cosTheta is close to 1:
  // for angle < 1.8 deg (cosTheta > 0.9995), max angular error vs exact slerp is < 6e-7 rad (float32 precision).
  if(cosTheta > 0.9995f) {
    const float w = mixFloat(x.w, z.w, a);
    const float qx = mixFloat(x.x, z.x, a);
    const float qy = mixFloat(x.y, z.y, a);
    const float qz = mixFloat(x.z, z.z, a);
    const float invLen = 1.f / std::sqrt(w*w + qx*qx + qy*qy + qz*qz);
    return asset::Quat(w*invLen, qx*invLen, qy*invLen, qz*invLen);
    }

  // Essential Mathematics, page 467
  const float angle = std::acos(cosTheta);
  const float invDiv = 1.f / std::sin(angle);
  const float kx  = std::sin((1.f - a) * angle) * invDiv;
  const float kz  = std::sin(a * angle) * invDiv;
  return asset::Quat(x.w*kx + z.w*kz,
                     x.x*kx + z.x*kz,
                     x.y*kx + z.y*kz,
                     x.z*kx + z.z*kz);
#endif
  }

inline asset::AnimationSample mix(const asset::AnimationSample& x, const asset::AnimationSample& y, float a) {
  if(a==0.f)
    return x;
  asset::AnimationSample r {};

  r.rotation   = slerp(x.rotation,y.rotation,a);
  r.position.x = mixFloat(x.position.x,y.position.x,a);
  r.position.y = mixFloat(x.position.y,y.position.y,a);
  r.position.z = mixFloat(x.position.z,y.position.z,a);

  return r;
  }

inline Tempest::Matrix4x4 mkMatrix(const asset::AnimationSample& s) {
  const float x  = s.rotation.x, y = s.rotation.y, z = s.rotation.z, w = s.rotation.w;
  const float xx = x*x, yy = y*y, zz = z*z, ww = w*w;
  const float xy = x*y, xz = x*z, yz = y*z;
  const float wx = w*x, wy = w*y, wz = w*z;

  float m[4][4] = {};
  m[0][0] = ww + xx - yy - zz;
  m[0][1] = 2.0f * (xy - wz);
  m[0][2] = 2.0f * (xz + wy);
  m[1][0] = 2.0f * (xy + wz);
  m[1][1] = ww - xx + yy - zz;
  m[1][2] = 2.0f * (yz - wx);
  m[2][0] = 2.0f * (xz - wy);
  m[2][1] = 2.0f * (yz + wx);
  m[2][2] = ww - xx - yy + zz;
  m[3][0] = s.position.x;
  m[3][1] = s.position.y;
  m[3][2] = s.position.z;
  m[3][3] = 1.0f;

  return Tempest::Matrix4x4(reinterpret_cast<float*>(m));
  }

inline bool isAffineMat(const Tempest::Matrix4x4& m) {
  const float* d = m.data();
  return d[3]==0.f && d[7]==0.f && d[11]==0.f && d[15]==1.f;
  }

inline void mulAffineDirect(Tempest::Matrix4x4& dst, const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  const float* ap = a.data();
  const float* bp = b.data();
#if defined(OPENGOTHIC_ANIMMATH_SSE2)
  const __m128 a0 = _mm_loadu_ps(ap + 0);
  const __m128 a1 = _mm_loadu_ps(ap + 4);
  const __m128 a2 = _mm_loadu_ps(ap + 8);
  const __m128 a3 = _mm_loadu_ps(ap + 12);
  const __m128 maskXYZ = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
  auto mulCol = [&](float b0, float b1, float b2) -> __m128 {
    __m128 r = _mm_add_ps(_mm_mul_ps(a0, _mm_set1_ps(b0)), _mm_mul_ps(a1, _mm_set1_ps(b1)));
    r = _mm_add_ps(r, _mm_mul_ps(a2, _mm_set1_ps(b2)));
    return _mm_and_ps(r, maskXYZ);
    };
  const __m128 c0 = mulCol(bp[0],  bp[1],  bp[2]);
  const __m128 c1 = mulCol(bp[4],  bp[5],  bp[6]);
  const __m128 c2 = mulCol(bp[8],  bp[9],  bp[10]);
  const __m128 c3 = _mm_add_ps(mulCol(bp[12], bp[13], bp[14]), a3);
  _mm_storeu_ps(dst[0], c0);
  _mm_storeu_ps(dst[1], c1);
  _mm_storeu_ps(dst[2], c2);
  _mm_storeu_ps(dst[3], c3);
#elif defined(OPENGOTHIC_ANIMMATH_NEON)
  const float32x4_t a0 = vld1q_f32(ap + 0);
  const float32x4_t a1 = vld1q_f32(ap + 4);
  const float32x4_t a2 = vld1q_f32(ap + 8);
  const float32x4_t a3 = vld1q_f32(ap + 12);
  const uint32x4_t  maskXYZ = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u};
  auto mulCol = [&](float b0, float b1, float b2) -> float32x4_t {
    float32x4_t r = vaddq_f32(vmulq_f32(a0, vdupq_n_f32(b0)), vmulq_f32(a1, vdupq_n_f32(b1)));
    r = vaddq_f32(r, vmulq_f32(a2, vdupq_n_f32(b2)));
    return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(r), maskXYZ));
    };
  const float32x4_t c0 = mulCol(bp[0],  bp[1],  bp[2]);
  const float32x4_t c1 = mulCol(bp[4],  bp[5],  bp[6]);
  const float32x4_t c2 = mulCol(bp[8],  bp[9],  bp[10]);
  const float32x4_t c3 = vaddq_f32(mulCol(bp[12], bp[13], bp[14]), a3);
  vst1q_f32(dst[0], c0);
  vst1q_f32(dst[1], c1);
  vst1q_f32(dst[2], c2);
  vst1q_f32(dst[3], c3);
#else
  for(size_t col=0; col<3; ++col) {
    float* out = dst[col];
    const float b0 = bp[col*4+0], b1 = bp[col*4+1], b2 = bp[col*4+2];
    out[0] = (ap[0]*b0 + ap[4]*b1) + ap[8]*b2;
    out[1] = (ap[1]*b0 + ap[5]*b1) + ap[9]*b2;
    out[2] = (ap[2]*b0 + ap[6]*b1) + ap[10]*b2;
    out[3] = 0.f;
    }
  float* out3 = dst[3];
  const float bx = bp[12], by = bp[13], bz = bp[14];
  out3[0] = ((ap[0]*bx + ap[4]*by) + ap[8]*bz)  + ap[12];
  out3[1] = ((ap[1]*bx + ap[5]*by) + ap[9]*bz)  + ap[13];
  out3[2] = ((ap[2]*bx + ap[6]*by) + ap[10]*bz) + ap[14];
  out3[3] = 1.f;
#endif
  }

inline void mulSampleDirect(Tempest::Matrix4x4& dst, const Tempest::Matrix4x4& parent, const asset::AnimationSample& s) {
  const float x  = s.rotation.x, y = s.rotation.y, z = s.rotation.z, w = s.rotation.w;
  const float xx = x*x, yy = y*y, zz = z*z, ww = w*w;
  const float xy = x*y, xz = x*z, yz = y*z;
  const float wx = w*x, wy = w*y, wz = w*z;

  const float b00 = ww + xx - yy - zz;
  const float b01 = 2.0f * (xy - wz);
  const float b02 = 2.0f * (xz + wy);
  const float b10 = 2.0f * (xy + wz);
  const float b11 = ww - xx + yy - zz;
  const float b12 = 2.0f * (yz - wx);
  const float b20 = 2.0f * (xz - wy);
  const float b21 = 2.0f * (yz + wx);
  const float b22 = ww - xx - yy + zz;
  const float bx  = s.position.x;
  const float by  = s.position.y;
  const float bz  = s.position.z;

  const float* ap = parent.data();
#if defined(OPENGOTHIC_ANIMMATH_SSE2)
  const __m128 a0 = _mm_loadu_ps(ap + 0);
  const __m128 a1 = _mm_loadu_ps(ap + 4);
  const __m128 a2 = _mm_loadu_ps(ap + 8);
  const __m128 a3 = _mm_loadu_ps(ap + 12);
  const __m128 maskXYZ = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
  auto mulCol = [&](float b0, float b1, float b2) -> __m128 {
    __m128 r = _mm_add_ps(_mm_mul_ps(a0, _mm_set1_ps(b0)), _mm_mul_ps(a1, _mm_set1_ps(b1)));
    r = _mm_add_ps(r, _mm_mul_ps(a2, _mm_set1_ps(b2)));
    return _mm_and_ps(r, maskXYZ);
    };
  _mm_storeu_ps(dst[0], mulCol(b00, b01, b02));
  _mm_storeu_ps(dst[1], mulCol(b10, b11, b12));
  _mm_storeu_ps(dst[2], mulCol(b20, b21, b22));
  _mm_storeu_ps(dst[3], _mm_add_ps(mulCol(bx, by, bz), a3));
#elif defined(OPENGOTHIC_ANIMMATH_NEON)
  const float32x4_t a0 = vld1q_f32(ap + 0);
  const float32x4_t a1 = vld1q_f32(ap + 4);
  const float32x4_t a2 = vld1q_f32(ap + 8);
  const float32x4_t a3 = vld1q_f32(ap + 12);
  const uint32x4_t  maskXYZ = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u};
  auto mulCol = [&](float b0, float b1, float b2) -> float32x4_t {
    float32x4_t r = vaddq_f32(vmulq_f32(a0, vdupq_n_f32(b0)), vmulq_f32(a1, vdupq_n_f32(b1)));
    r = vaddq_f32(r, vmulq_f32(a2, vdupq_n_f32(b2)));
    return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(r), maskXYZ));
    };
  vst1q_f32(dst[0], mulCol(b00, b01, b02));
  vst1q_f32(dst[1], mulCol(b10, b11, b12));
  vst1q_f32(dst[2], mulCol(b20, b21, b22));
  vst1q_f32(dst[3], vaddq_f32(mulCol(bx, by, bz), a3));
#else
  float* c0 = dst[0];
  c0[0] = (ap[0]*b00 + ap[4]*b01) + ap[8]*b02;
  c0[1] = (ap[1]*b00 + ap[5]*b01) + ap[9]*b02;
  c0[2] = (ap[2]*b00 + ap[6]*b01) + ap[10]*b02;
  c0[3] = 0.f;
  float* c1 = dst[1];
  c1[0] = (ap[0]*b10 + ap[4]*b11) + ap[8]*b12;
  c1[1] = (ap[1]*b10 + ap[5]*b11) + ap[9]*b12;
  c1[2] = (ap[2]*b10 + ap[6]*b11) + ap[10]*b12;
  c1[3] = 0.f;
  float* c2 = dst[2];
  c2[0] = (ap[0]*b20 + ap[4]*b21) + ap[8]*b22;
  c2[1] = (ap[1]*b20 + ap[5]*b21) + ap[9]*b22;
  c2[2] = (ap[2]*b20 + ap[6]*b21) + ap[10]*b22;
  c2[3] = 0.f;
  float* c3 = dst[3];
  c3[0] = ((ap[0]*bx + ap[4]*by) + ap[8]*bz)  + ap[12];
  c3[1] = ((ap[1]*bx + ap[5]*by) + ap[9]*bz)  + ap[13];
  c3[2] = ((ap[2]*bx + ap[6]*by) + ap[10]*bz) + ap[14];
  c3[3] = 1.f;
#endif
  }

inline void mulAffine(Tempest::Matrix4x4& dst, const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  if(!isAffineMat(a) || !isAffineMat(b)) {
    dst = a*b;
    return;
    }
  mulAffineDirect(dst,a,b);
  }

inline void mulSample(Tempest::Matrix4x4& dst, const Tempest::Matrix4x4& parent, const asset::AnimationSample& s) {
  if(!isAffineMat(parent)) {
    dst = parent*mkMatrix(s);
    return;
    }
  mulSampleDirect(dst,parent,s);
  }
