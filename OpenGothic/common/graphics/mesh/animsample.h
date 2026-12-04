#pragma once

#include "asset/modeltypes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#endif

// AnimSample: the pose of a clip between two of its keys (reports/engine/2026-11-13-smooth-sampling).
//
// Gothic stores many clips with fewer keys than their source had: 10 a second for the dialog gestures, the
// stances with a weapon, sitting, work at objects; 15 for dances and many moves of creatures; 5 for a few
// (FPS:10 in the model script, a saving of 2001). Between two keys the pose went on a straight line: a joint
// kept one speed for the whole 0.1 s and changed it in one frame at the key - at 30 frames a second, steps of
// three frames in the arms and the trunk. Such a clip now goes on a cubic curve through its keys (Hermite, the
// tangent at a key from its two neighbours, Catmull-Rom), so the speed has no jump at a key.
//
// The tangent at a key is not longer than three times the shorter of the two chords at it (the bound of
// Fritsch and Carlson for a monotone cubic, on the length of the whole vector): next to a hold it is zero, so a
// hold stays a hold, and a joint that stops sharply does not swing past its key (plain Catmull-Rom took a hand
// up to 2.8 cm past it, this one 1.7 at most). The pose at a key is the key, as it was.
//
// A clip that is no loop comes to rest at its last key: the game holds that key for one more key interval when
// the keys are over, so on the chord's speed the joints stopped in one frame. It starts at the speed of its
// first chord, as it did: a clip starts with a switch from another pose, and AnimBlend, which takes the clip's
// speed, brings the joints up to it (from rest the clip would speed up on top of that switch).
//
// Clips keyed 16 times a second or more stay on the straight line: at 30 frames a second nearly every frame
// crosses a key there and the curve changes nothing (measured at 19 and 25 keys a second), and blows and walks
// (25) keep their frames. OPENGOTHIC_ANIM_SMOOTH=0 (the bench: `sample off`) brings the straight line back for
// all.
namespace AnimSample {

using Sample = asset::AnimationSample;

// keys a second: a clip keyed slower than this goes on the curve (the base has 5, 10, 12.5 and 15)
constexpr float SparseRate = 16.f;

bool enabled();
void setEnabled(bool e);

// A clip of this key rate and length is one for the curve (its data, whatever the switch says)
bool sparse(float fpsRate, uint32_t numFrames);

// The keys around a time of a clip, in the order they play
struct Keys final {
  size_t a = 0, b = 0;            // the pose is between these, t of the way from a to b
  size_t before = 0, after = 0;   // the key played before a and the one played after b
  bool   hasBefore = false;       // a clip that is no loop has no key before its first
  bool   hasAfter  = false;       // nor one after its last
  // a loop: how many cycles of the clip lie between a and the other key (the root of a loop that carries the
  // body is that many travels further on)
  int    cycBefore = 0, cycB = 0, cycAfter = 0;
  float  t = 0;
  };

// ms - the time since the clip began; count - the frames of one cycle of a loop (AnimData::loopFrames), else
// the frames of the clip
Keys   keys(uint64_t ms, float fpsRate, size_t count, bool loop, bool reverse);

// The pose t of the way from a to b on the curve; before and after are the keys around them as played, null
// where the clip has none: its first chord then goes on at its speed (no key before a), and it comes to rest at
// its last key (none after b)
// Precomputed Hermite weights shared across all bones of one animation frame.
struct Weights final {
  float h01 = 0.f;
  float h10 = 0.f;
  float h11 = 0.f;
  bool  isZero = true;

  static inline Weights make(float t) {
    Weights w;
    w.isZero = (t==0.f);
    if(!w.isZero) {
      const float t2 = t*t, t3 = t2*t;
      w.h01 = 3.f*t2-2.f*t3;
      w.h10 = t3-2.f*t2+t;
      w.h11 = t3-t2;
      }
    return w;
    }
  };

namespace detail {
constexpr float TangentLimitSq = 9.f; // 3.f * 3.f (Fritsch, Carlson)

inline asset::Quat normalizeQuat(float qw, float qx, float qy, float qz, const asset::Quat& fallback) {
  const float len = std::sqrt(qw*qw + qx*qx + qy*qy + qz*qz);
  if(len>1e-6f) {
#if defined(__SSE2__)
    alignas(16) float out[4];
    const __m128 q = _mm_set_ps(qz, qy, qx, qw);
    _mm_store_ps(out, _mm_div_ps(q, _mm_set1_ps(len)));
    return asset::Quat(out[0], out[1], out[2], out[3]);
#elif defined(__ARM_NEON) && defined(__aarch64__)
    alignas(16) float out[4];
    const float32x4_t q = {qw, qx, qy, qz};
    vst1q_f32(out, vdivq_f32(q, vdupq_n_f32(len)));
    return asset::Quat(out[0], out[1], out[2], out[3]);
#else
    return asset::Quat(qw/len,qx/len,qy/len,qz/len);
#endif
    }
  return fallback;
  }

inline void tangent3(float in0, float in1, float in2, float out0, float out1, float out2,
                     float& m0, float& m1, float& m2) {
  m0 = (in0+out0)*0.5f;
  m1 = (in1+out1)*0.5f;
  m2 = (in2+out2)*0.5f;
  const float len = m0*m0 + m1*m1 + m2*m2;
  const float in2Sq = in0*in0 + in1*in1 + in2*in2;
  const float out2Sq = out0*out0 + out1*out1 + out2*out2;
  const float lim = TangentLimitSq*std::min(in2Sq,out2Sq);
  if(len>lim) {
    const float k = std::sqrt(lim/len);
    m0 *= k; m1 *= k; m2 *= k;
    }
  }

inline void tangent4(float in0, float in1, float in2, float in3,
                     float out0, float out1, float out2, float out3,
                     float& m0, float& m1, float& m2, float& m3) {
  m0 = (in0+out0)*0.5f;
  m1 = (in1+out1)*0.5f;
  m2 = (in2+out2)*0.5f;
  m3 = (in3+out3)*0.5f;
  const float len = m0*m0 + m1*m1 + m2*m2 + m3*m3;
  const float in2Sq = in0*in0 + in1*in1 + in2*in2 + in3*in3;
  const float out2Sq = out0*out0 + out1*out1 + out2*out2 + out3*out3;
  const float lim = TangentLimitSq*std::min(in2Sq,out2Sq);
  if(len>lim) {
    const float k = std::sqrt(lim/len);
    m0 *= k; m1 *= k; m2 *= k; m3 *= k;
    }
  }
}

// Single-pass inline bone sampler using precomputed frame weights (bit-exact with mix()).
template<bool HasBefore, bool HasAfter>
inline Sample mixWeightedNonZero(const Sample* before, const Sample& a, const Sample& b, const Sample* after, const Weights& w) {
  Sample r;
  if(a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z) {
    r.position = a.position;
    } else {
    const float c0 = b.position.x-a.position.x;
    const float c1 = b.position.y-a.position.y;
    const float c2 = b.position.z-a.position.z;
    float m10 = c0, m11 = c1, m12 = c2;
    if constexpr(HasBefore)
      detail::tangent3(a.position.x-before->position.x,a.position.y-before->position.y,a.position.z-before->position.z,
                       c0,c1,c2,m10,m11,m12);
    float m20 = 0.f, m21 = 0.f, m22 = 0.f;
    if constexpr(HasAfter)
      detail::tangent3(c0,c1,c2,
                       after->position.x-b.position.x,after->position.y-b.position.y,after->position.z-b.position.z,
                       m20,m21,m22);
    r.position = asset::Vec3(a.position.x + (c0*w.h01 + m10*w.h10 + m20*w.h11),
                             a.position.y + (c1*w.h01 + m11*w.h10 + m21*w.h11),
                             a.position.z + (c2*w.h01 + m12*w.h10 + m22*w.h11));
    }

  const float aw = a.rotation.w, ax = a.rotation.x, ay = a.rotation.y, az = a.rotation.z;
  float bw = b.rotation.w, bx = b.rotation.x, by = b.rotation.y, bz = b.rotation.z;
  if(aw*bw + ax*bx + ay*by + az*bz < 0.f) {
    bw = -bw; bx = -bx; by = -by; bz = -bz;
    }
  if(aw==bw && ax==bx && ay==by && az==bz) {
    r.rotation = detail::normalizeQuat(aw,ax,ay,az,a.rotation);
    return r;
    }
  const float cw = bw-aw, cx = bx-ax, cy = by-ay, cz = bz-az;
  float m1w = cw, m1x = cx, m1y = cy, m1z = cz;
  if constexpr(HasBefore) {
    float p0 = before->rotation.w, p1 = before->rotation.x, p2 = before->rotation.y, p3 = before->rotation.z;
    if(aw*p0 + ax*p1 + ay*p2 + az*p3 < 0.f) {
      p0 = -p0; p1 = -p1; p2 = -p2; p3 = -p3;
      }
    detail::tangent4(aw-p0,ax-p1,ay-p2,az-p3,cw,cx,cy,cz,m1w,m1x,m1y,m1z);
    }
  float m2w = 0.f, m2x = 0.f, m2y = 0.f, m2z = 0.f;
  if constexpr(HasAfter) {
    float n0 = after->rotation.w, n1 = after->rotation.x, n2 = after->rotation.y, n3 = after->rotation.z;
    if(bw*n0 + bx*n1 + by*n2 + bz*n3 < 0.f) {
      n0 = -n0; n1 = -n1; n2 = -n2; n3 = -n3;
      }
    detail::tangent4(cw,cx,cy,cz,n0-bw,n1-bx,n2-by,n3-bz,m2w,m2x,m2y,m2z);
    }
  r.rotation = detail::normalizeQuat(aw + (cw*w.h01 + m1w*w.h10 + m2w*w.h11),
                                     ax + (cx*w.h01 + m1x*w.h10 + m2x*w.h11),
                                     ay + (cy*w.h01 + m1y*w.h10 + m2y*w.h11),
                                     az + (cz*w.h01 + m1z*w.h10 + m2z*w.h11),
                                     a.rotation);
  return r;
  }

inline Sample mixWeighted(const Sample* before, const Sample& a, const Sample& b, const Sample* after, const Weights& w) {
  if(w.isZero) {
    Sample r;
    r.position = a.position;
    r.rotation = detail::normalizeQuat(a.rotation.w,a.rotation.x,a.rotation.y,a.rotation.z,a.rotation);
    return r;
    }
  if(before!=nullptr && after!=nullptr)
    return mixWeightedNonZero<true, true>(before, a, b, after, w);
  if(before!=nullptr)
    return mixWeightedNonZero<true, false>(before, a, b, after, w);
  if(after!=nullptr)
    return mixWeightedNonZero<false, true>(before, a, b, after, w);
  return mixWeightedNonZero<false, false>(before, a, b, after, w);
  }

Sample mix(const Sample* before, const Sample& a, const Sample& b, const Sample* after, float t);

// How far the curve through these positions is from the straight line from a to b at t. The body travels along
// that line (Animation::Sequence::translateXZ), the legs are on the curve: the pose's root is shifted by this,
// or a planted foot would slide by it
asset::Vec3 offLine(const asset::Vec3* before, const asset::Vec3& a, const asset::Vec3& b,
                    const asset::Vec3* after, float t);

}
