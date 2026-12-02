#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Point>

#include <cmath>
#include <limits>

#include "asset/modeltypes.h"

inline float mixFloat(float x, float y, float a) {
  return x+(y-x)*a;
  }

inline asset::Quat slerp(const asset::Quat& x, const asset::Quat& y, float a) {
  if(a==0.f)
    return x;
  if(x.w==y.w && x.x==y.x && x.y==y.y && x.z==y.z)
    return x;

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

  // Perform a linear interpolation when cosTheta is close to 1 to avoid side effect of sin(angle) becoming a zero denominator
  if(cosTheta > 1.f - std::numeric_limits<float>::epsilon()) {
    // Linear interpolation
    return asset::Quat(mixFloat(x.w, z.w, a),
                       mixFloat(x.x, z.x, a),
                       mixFloat(x.y, z.y, a),
                       mixFloat(x.z, z.z, a));
    }

  // Essential Mathematics, page 467
  float angle = std::acos(cosTheta);
  float kx  = std::sin((1.f - a) * angle);
  float kz  = std::sin(a * angle);
  float div = std::sin(angle);
  return asset::Quat((x.w*kx + z.w*kz)/div,
                     (x.x*kx + z.x*kz)/div,
                     (x.y*kx + z.y*kz)/div,
                     (x.z*kx + z.z*kz)/div);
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
