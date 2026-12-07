#ifndef SKIN_DQS_GLSL
#define SKIN_DQS_GLSL

// Dual-quaternion skinning (Kavan et al. 2008) encoded in the unused 4th row of each mat4 bone slot:
//   - Standard affine bone (LBS): row 3 = (0, 0, 0, 1), dot(r, r) = 1.0
//   - RenderRig DQS bone:         row 3 = 2.0 * q_delta (unit quat of R_world * R_bind^T), dot(r, r) = 4.0
// Vertex-origin-shifted formulation: using t_k = mat4x3(m_k) * vec4(pos_k, 1.0) and v_k = t_k - t0,
// the rest-pose vertex cancels identically, preserving full float32 precision far from the world origin.

vec4 dqsRow3(const mat4 m) {
  return vec4(m[0][3], m[1][3], m[2][3], m[3][3]);
  }

vec4 dqsDualPart(const vec3 v, const vec4 q) {
  return 0.5 * vec4(
    v.x*q.w + v.y*q.z - v.z*q.y,
    v.y*q.w + v.z*q.x - v.x*q.z,
    v.z*q.w + v.x*q.y - v.y*q.x,
    -dot(v, q.xyz));
  }

vec3 dqsRotate(const vec4 q, const vec3 v) {
  return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
  }

// Returns the relative displacement from t0 to the DQS-skinned position, plus the unit blended rotation quaternion
// in outQuat (valid when outIsDqs is true). Falls back to LBS when row 3 is affine (dot(r0,r0) <= 2.5)
// or when weight.x >= 0.9999 (rigid single-bone vertex).
vec3 skinBlendOffset(const mat4 m0, const mat4 m1, const mat4 m2, const mat4 m3,
                     const vec3 t0, const vec3 t1, const vec3 t2, const vec3 t3,
                     const vec4 weight, out vec4 outQuat, out bool outIsDqs) {
  const vec4 r0 = dqsRow3(m0);
  if(dot(r0, r0) <= 2.5) {
    outIsDqs = false;
    outQuat  = vec4(0.0, 0.0, 0.0, 1.0);
    return vec3(0.0);
    }

  outIsDqs = true;
  const vec4 q0 = r0 * 0.5;
  if(weight.x >= 0.9999) {
    outQuat = q0;
    return vec3(0.0);
    }

  const vec4 q1 = dqsRow3(m1) * 0.5;
  const vec4 q2 = dqsRow3(m2) * 0.5;
  const vec4 q3 = dqsRow3(m3) * 0.5;

  const float w1 = (dot(q0, q1) < 0.0) ? -weight.y : weight.y;
  const float w2 = (dot(q0, q2) < 0.0) ? -weight.z : weight.z;
  const float w3 = (dot(q0, q3) < 0.0) ? -weight.w : weight.w;

  const vec4 qr = q0 * weight.x + q1 * w1 + q2 * w2 + q3 * w3;
  const vec4 qd = dqsDualPart(t1 - t0, q1) * w1
                + dqsDualPart(t2 - t0, q2) * w2
                + dqsDualPart(t3 - t0, q3) * w3;

  const float qLen2 = dot(qr, qr);
  if(qLen2 <= 1e-12) {
    outQuat = q0;
    return (t1 - t0) * weight.y + (t2 - t0) * weight.z + (t3 - t0) * weight.w;
    }

  const float invLen2 = 1.0 / qLen2;
  outQuat = qr * sqrt(invLen2);
  return 2.0 * (qd.xyz * qr.w - qr.xyz * qd.w + cross(qr.xyz, qd.xyz)) * invLen2;
  }

#endif
