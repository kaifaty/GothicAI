#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"

// Instanced velocity-stretched GPU physics waterfall particles (falling streaks, ballistic splash
// droplets, boiling 3D cauldron & buoyant sunlit mist). Zero vertex buffers needed.

struct WfParticle {
  vec4 posAge;   // xyz: world pos (cm), w: age (sec)
  vec4 velLife;  // xyz: world velocity (cm/s), w: maxLife (sec)
  vec4 params;   // x: radius (cm), y: seed, z: kind (0=falling, 1=droplet, 2=boil, 3=mist), w: waterY (cm)
  vec4 extra;    // x: emitterIdx, y: baseAlpha, z: stretchScale, w: impactFlag
  };

layout(push_constant, std430) uniform FlipPush {
  uint  enabled;
  float mvScale;
  uint  cols;
  uint  rows;
  } flip;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer ParticleBuf {
  WfParticle particles[];
  };

layout(location = 0) out vec2  outUv;
layout(location = 1) out vec3  outWorldPos;
layout(location = 2) out vec4  outMeta;   // x: ageNorm [0..1], y: seed, z: baseAlpha, w: speedMps
layout(location = 3) out vec4  outBasis;  // xyz: world +Y_local axis, w: waterY (cm)
layout(location = 4) out float outKind;   // 0=falling, 1=droplet, 2=boil, 3=mist
layout(location = 5) out vec3  outRight;  // world +X_local axis (aligned with increasing cellU)

void main() {
  const WfParticle p = particles[gl_InstanceIndex];
  const float maxL   = p.velLife.w;
  if(maxL <= 0.01 || p.posAge.w < 0.0 || p.posAge.w >= maxL) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
    }

  const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2(-1.0,  1.0),
    vec2(-1.0,  1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0)
    );
  const vec2  c       = corners[gl_VertexIndex % 6];
  const vec3  center  = p.posAge.xyz;
  const float ageNorm = clamp(p.posAge.w / maxL, 0.0, 1.0);
  const vec3  vel     = p.velLife.xyz;
  const float speed   = length(vel);
  const uint  kind    = uint(p.params.z + 0.5);

  const vec3 toCamVec = scene.camPos - center;
  const float camDist = length(toCamVec);
  if(camDist < 20.0 || camDist > 14200.0) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
    }
  const vec3 toCam = toCamVec / camDist;

  float radX = p.params.x;
  float radY = p.params.x;
  vec3  right, up;
  bool  mirrorU = false;

  if(flip.enabled != 0u && kind != 1u) {
    // 6-Way Blender FLIP flipbook mode for falling billows (Kind 0), plunge boil (Kind 2) & mist (Kind 3).
    // Kind 1 (ballistic splash droplets) stays on the fine velocity-stretched droplet path below!
    mirrorU = (fract(p.params.y * 0.731) > 0.5);
    if(kind == 0u) {
      const vec3  velPlane = vel - toCam * dot(vel, toCam);
      const float vpLen    = length(velPlane);
      if(vpLen > 12.0) {
        // Keep +up pointing skyward (opposite falling velocity) so top of Blender surge matches cliff crest.
        const vec3 vDir = velPlane / vpLen;
        up    = (vDir.y < 0.0) ? -vDir : vDir;
        right = normalize(cross(toCam, up));
        } else {
        const vec3 upRef = abs(toCam.y) > 0.96 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
        right = normalize(cross(upRef, toCam));
        up    = cross(toCam, right);
        }
      const float shutter = vpLen * 0.030 * p.extra.z;
      radX *= mix(1.06, 1.54, ageNorm);
      radY  = clamp(radX * 1.25 + shutter, radX * 1.25, radX * 2.85);
      } else {
      // Kind 2 (boil) & Kind 3 (mist): stay upright so boiling base hugs waterline & sky/lake bounce align!
      const vec3 upRef  = abs(toCam.y) > 0.96 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
      const vec3 bRight = normalize(cross(upRef, toCam));
      const vec3 bUp    = cross(toCam, bRight);
      const float tilt  = (fract(p.params.y * 0.413) - 0.5) * (kind == 2u ? 0.28 : 0.55);
      const float ca = cos(tilt), sa = sin(tilt);
      right = bRight * ca - bUp * sa;
      up    = bRight * sa + bUp * ca;
      if(kind == 2u) {
        radX *= mix(1.12, 1.78, ageNorm);
        radY *= mix(0.88, 1.42, ageNorm);
        } else {
        const float grow = mix(0.88, 1.85, ageNorm);
        radX *= grow;
        radY *= grow;
        }
      }
    } else if(kind == 0u || kind == 1u) {
    // Procedural v3.1 fallback: velocity-aligned photographic motion stretching.
    const vec3  velPlane = vel - toCam * dot(vel, toCam);
    const float vpLen    = length(velPlane);
    if(vpLen > 12.0) {
      up    = velPlane / vpLen;
      right = normalize(cross(toCam, up));
      } else {
      const vec3 upRef = abs(toCam.y) > 0.96 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
      right = normalize(cross(upRef, toCam));
      up    = cross(toCam, right);
      }

    const float shutterStretch = vpLen * (kind == 0u ? 0.036 : 0.009) * p.extra.z;
    if(kind == 0u) {
      radX *= mix(0.78, 1.25, ageNorm);
      radY  = clamp(radX * 1.15 + shutterStretch, radX * 1.15, radX * 6.2);
      } else {
      radX *= mix(0.72, 1.32, ageNorm);
      radY  = clamp(radX * 1.05 + shutterStretch, radX * 1.05, radX * 1.80);
      }
    } else {
    // Procedural v3.1 fallback: gently rotating soft 3D billboards.
    const vec3 upRef = abs(toCam.y) > 0.96 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
    const vec3 bRight = normalize(cross(upRef, toCam));
    const vec3 bUp    = cross(toCam, bRight);
    const float ang   = p.params.y * 0.43 + ageNorm * (kind == 2u ? 0.85 : 0.42) * (fract(p.params.y) > 0.5 ? 1.0 : -1.0);
    const float ca = cos(ang), sa = sin(ang);
    right = bRight * ca - bUp * sa;
    up    = bRight * sa + bUp * ca;
    const float grow = (kind == 2u) ? mix(0.62, 1.48, ageNorm) : mix(0.68, 1.65, ageNorm);
    radX *= grow;
    radY *= grow;
    }

  const vec3 wpos = center + right * (c.x * radX) + up * (c.y * radY);
  const vec2 uv   = c * 0.5 + vec2(0.5);

  outUv       = mirrorU ? vec2(1.0 - uv.x, uv.y) : uv;
  outWorldPos = wpos;
  outMeta     = vec4(ageNorm, p.params.y, p.extra.y, speed * 0.01);
  outBasis    = vec4(up, p.params.w);
  outKind     = float(kind);
  outRight    = mirrorU ? -right : right;

  gl_Position = scene.viewProject * vec4(wpos, 1.0);
  }
