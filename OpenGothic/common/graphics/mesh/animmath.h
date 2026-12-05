#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Point>

#include <cmath>
#include <cstddef>
#include <limits>

#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__ARM_NEON) && defined(__aarch64__)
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

#if defined(__SSE2__)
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
#elif defined(__ARM_NEON) && defined(__aarch64__)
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
