#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"

// Instanced procedural waterfall mist, rising spray plumes & horizontal plunge-pool foam rings
// (reports/render-features/2026-12-02-waterfalls/README.md). Zero vertex buffers needed.

struct MistQuad {
  vec4 posRadius; // xyz: base emitter world pos (cm), w: half-size (cm)
  vec4 dirParams; // xyz: drift velocity (cm/s), w: cycle speed (1/s)
  vec4 anim;      // x: phase [0..1), y: seed, z: base opacity, w: soft depth fade (cm)
  uint mode;      // 0=mist, 1=plunge collar, 2=ballistic spray, 3=boiling cauldron, 4=falling cascade veil
  float aspectY;  // pad[0]: vertical stretch ratio (0 -> 1.0)
  float waterY;   // pad[1]: basin plunge waterline Y (cm)
  float pad2;
  };

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer MistBuf {
  MistQuad quads[];
  };

layout(location = 0) out vec2  outUv;
layout(location = 1) out vec3  outWorldPos;
layout(location = 2) out vec4  outMeta;   // x: age [0..1], y: seed, z: opacity, w: depthFadeCm
layout(location = 3) out vec2  outWater;  // x: baseWaterY (cm), y: float(mode)

void main() {
  const MistQuad q = quads[gl_InstanceIndex];
  const float    t = float(scene.tickCount32 % 3600000u) * 0.001;

  // 2 triangles forming a [-1, +1] quad from gl_VertexIndex 0..5.
  const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2(-1.0,  1.0),
    vec2(-1.0,  1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0)
    );
  const vec2 c = corners[gl_VertexIndex % 6];

  vec3  center = q.posRadius.xyz;
  float radius = q.posRadius.w;
  float age    = fract(t * q.dirParams.w + q.anim.x);
  const float lifeSec = age / max(q.dirParams.w, 0.01);
  vec3  wpos   = center;

  if(q.mode == 1u) {
    // Horizontal plunge-pool boiling foam collar hugging the lake surface.
    const vec3 right = vec3(1.0, 0.0, 0.0);
    const vec3 fwd   = vec3(0.0, 0.0, 1.0);
    wpos = center + (right * c.x + fwd * c.y) * radius;
    } else {
    vec3 drift = q.dirParams.xyz * lifeSec;
    if(q.mode == 2u) {
      // Energetic ballistic arc for airborne sparkling spray & droplets.
      drift.y -= 260.0 * lifeSec * lifeSec;
      radius  *= mix(0.55, 1.30, age);
      } else if(q.mode == 3u) {
      // Boiling 3D whitewater cauldron billowing up and curling outward at the impact foot.
      drift.y -= 130.0 * lifeSec * lifeSec;
      radius  *= mix(0.68, 1.38, age);
      } else if(q.mode == 4u) {
      // Detached falling cascade veils & crest rollers accelerating downward under gravity.
      drift.y -= 280.0 * lifeSec * lifeSec;
      radius  *= mix(0.75, 1.28, age);
      } else {
      // Mode 0: buoyant sunlit mist swirling outward & upward across the plunge pool.
      const float sway = sin(t * 0.55 + q.anim.y) * 38.0 * age;
      drift.x += sway;
      drift.z -= sway * 0.6;
      radius  *= mix(0.72, 1.55, age);
      }
    center += drift;

    // Build orthonormal camera-facing basis (vertical-aligned for falling cascade veils so streaks stay vertical!).
    const vec3 toCam = normalize(scene.camPos - center);
    vec3 right, up;
    if(q.mode == 4u) {
      const vec3 horizToCam = (length(toCam.xz) > 0.05) ? normalize(vec3(toCam.x, 0.0, toCam.z)) : vec3(0.0, 0.0, 1.0);
      right = normalize(cross(vec3(0.0, 1.0, 0.0), horizToCam));
      up    = vec3(0.0, 1.0, 0.0);
      } else {
      const vec3 upRef = abs(toCam.y) > 0.96 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
      right = normalize(cross(upRef, toCam));
      up    = cross(toCam, right);
      }

    const float aspY = (q.aspectY > 0.1) ? q.aspectY : 1.0;
    vec2 sc = c;
    if(q.mode != 4u) {
      // Gentle per-puff roll so overlapping puffs never align on the same noise axis.
      const float ang = q.anim.y * 0.37 + age * (q.mode == 0u ? 0.45 : 0.95) * (fract(q.anim.y) > 0.5 ? 1.0 : -1.0);
      const float ca  = cos(ang), sa = sin(ang);
      sc = vec2(c.x * ca - c.y * sa, c.x * sa + c.y * ca);
      }
    wpos = center + right * (sc.x * radius) + up * (sc.y * radius * aspY);
    }

  outUv       = c * 0.5 + vec2(0.5);
  outWorldPos = wpos;
  outMeta     = vec4(age, q.anim.y, q.anim.z, q.anim.w);
  outWater    = vec2(q.waterY, float(q.mode));

  gl_Position = scene.viewProject * vec4(wpos, 1.0);
  }
