#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "antialiasing/rcas.glsl"

// Pass 4 (full output resolution -> R11G11B10UF HDR linear):
// Depth-aware dual-axis reconstruction filter (McGuire 2012 + Guertin 2014).
// - Early-outs in 1 tile fetch when tile max speed < 0.5 px (exact identity with RCAS on still scenes).
// - Dual-axis symmetric sampling (vMax on even pairs, vCenter on odd pairs) with Interleaved Gradient Noise.
// - Soft relative depth test + cone/cylinder overlap weights prevent background bleeding onto sharp foregrounds
//   while letting fast foreground objects (swords, NPCs) blur smoothly over static backgrounds.
// - Smoothly fades out RCAS on blurred pixels so streaks stay silky without sharpening halos.

layout(push_constant, std430) uniform Push {
  float invOutW;
  float invOutH;
  float rcasSharpness;
  float maxRadiusPx;
  int   tilePx;
  int   flags; // bit0: adaptive tapPairs (Phase 7.1d)
  int   pad1;
  int   pad2;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D hdrInput;
layout(binding = 2) uniform sampler2D velocityTex;
layout(binding = 3) uniform sampler2D neighborMaxTex;
layout(binding = 4) uniform sampler2D zbuffer;

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec4 outColor;

const float MIN_SPEED_PX = 0.5;
const int   TAP_PAIRS    = 8; // 16 symmetric taps + center = 17 taps total

float ign(vec2 p) {
  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
  }

vec2 ign2(vec2 p) {
  return vec2(ign(p), ign(p + vec2(17.0, 59.0)));
  }

float sampleLinearDepth(ivec2 zp) {
  const float d = texelFetch(zbuffer, zp, 0).r;
  return (d >= 0.999995) ? scene.clipInfo.z : linearDepth(d, scene.clipInfo);
  }

vec3 sanitizeHdr(vec3 c) {
  c = max(c, vec3(0.0));
  const float m = max(c.r, max(c.g, c.b));
  if(m > 32.0)
    c *= 32.0 / m;
  return c;
  }

float softDepthCompare(float zA, float zB, float softZ) {
  return clamp(1.0 - (zA - zB) / max(softZ, 1e-3), 0.0, 1.0);
  }

float cone(float distPx, float speedPx) {
  if(speedPx < MIN_SPEED_PX)
    return 0.0;
  return clamp(1.0 - distPx / speedPx, 0.0, 1.0);
  }

float cylinder(float distPx, float speedPx) {
  if(speedPx < MIN_SPEED_PX)
    return 0.0;
  return 1.0 - smoothstep(0.95 * speedPx, 1.05 * speedPx, distPx);
  }

void main() {
  const ivec2 px       = ivec2(gl_FragCoord.xy);
  const ivec2 velSize  = textureSize(velocityTex, 0);
  const ivec2 tileSize = textureSize(neighborMaxTex, 0);
  const vec2  invOut   = vec2(push.invOutW, push.invOutH);
  const vec2  centerUv = (vec2(px) + vec2(0.5)) * invOut;

  const ivec2 velPx    = clamp(ivec2(centerUv * vec2(velSize)), ivec2(0), velSize - ivec2(1));
  const float tileF    = float(max(push.tilePx, 1));
  const vec2  tileJit  = (ign2(gl_FragCoord.xy) - vec2(0.5)) * 0.5;
  const ivec2 tilePx   = clamp(ivec2(floor((centerUv * vec2(velSize)) / tileF + tileJit)),
                               ivec2(0), tileSize - ivec2(1));
  const vec2  vMax     = texelFetch(neighborMaxTex, tilePx, 0).xy;
  const float maxSpeed = length(vMax);

  // Fast early-out: still neighborhood -> exact pass-through with RCAS (zero softening on static shots).
  if(maxSpeed < MIN_SPEED_PX) {
    const vec3 sharp = (push.rcasSharpness > 0.001)
                           ? rcas(hdrInput, px, push.rcasSharpness)
                           : texelFetch(hdrInput, px, 0).rgb;
    outColor = vec4(max(sharp, vec3(0.0)), 1.0);
    return;
    }

  const vec2  vCenter     = texelFetch(velocityTex, velPx, 0).xy;
  const float speedCenter = length(vCenter);
  const float zCenter     = sampleLinearDepth(velPx);
  const float softZ       = max(zCenter * 0.08, 12.0);
  const float rcasAmt     = push.rcasSharpness * (1.0 - smoothstep(0.35, 1.5, speedCenter));
  const vec3  rawCenter   = (rcasAmt > 0.001)
                                ? max(rcas(hdrInput, px, rcasAmt), vec3(0.0))
                                : max(texelFetch(hdrInput, px, 0).rgb, vec3(0.0));

  const float wCenter = mix(1.5, clamp(1.0 / max(speedCenter, MIN_SPEED_PX), 0.05, 1.0),
                            smoothstep(0.35, 1.0, speedCenter));
  vec3  sumColor  = rawCenter * wCenter;
  float sumWeight = wCenter;

  const float jitter      = ign(gl_FragCoord.xy) - 0.5;
  const bool  useDualAxis = (speedCenter >= 0.75) && (length(vMax - vCenter) > 1.5);
  const int   tapPairs    = ((push.flags & 1) != 0)
                                ? clamp(int(ceil(maxSpeed * 0.5)), 2, TAP_PAIRS)
                                : TAP_PAIRS;

  for(int i = 0; i < tapPairs; ++i) {
    const float t      = (float(i) + 0.5 + jitter) / float(tapPairs);
    const vec2  axis   = (useDualAxis && (i & 1) == 1) ? vCenter : vMax;
    const vec2  stepPx = axis * t;
    const float distPx = length(stepPx);
    if(distPx < 0.25)
      continue;
    const vec2 stepUv = stepPx * invOut;

    // Positive direction (+stepUv)
    {
      const vec2  sUv    = clamp(centerUv + stepUv, vec2(0.0), vec2(1.0));
      const ivec2 sVelPx = clamp(ivec2(sUv * vec2(velSize)), ivec2(0), velSize - ivec2(1));
      const float zS     = sampleLinearDepth(sVelPx);
      const float spdS   = length(texelFetch(velocityTex, sVelPx, 0).xy);

      const float f    = softDepthCompare(zS, zCenter, softZ);
      const float b    = softDepthCompare(zCenter, zS, softZ);
      const float aY   = f * cone(distPx, spdS);
      const float aX   = b * cone(distPx, speedCenter);
      const float both = cylinder(distPx, spdS) * cylinder(distPx, speedCenter) * 2.0;
      const float w    = aY + aX + both;
      if(w > 1e-4) {
        const vec3 cS = sanitizeHdr(textureLod(hdrInput, sUv, 0.0).rgb);
        sumColor  += cS * w;
        sumWeight += w;
        }
    }

    // Negative direction (-stepUv)
    {
      const vec2  sUv    = clamp(centerUv - stepUv, vec2(0.0), vec2(1.0));
      const ivec2 sVelPx = clamp(ivec2(sUv * vec2(velSize)), ivec2(0), velSize - ivec2(1));
      const float zS     = sampleLinearDepth(sVelPx);
      const float spdS   = length(texelFetch(velocityTex, sVelPx, 0).xy);

      const float f    = softDepthCompare(zS, zCenter, softZ);
      const float b    = softDepthCompare(zCenter, zS, softZ);
      const float aY   = f * cone(distPx, spdS);
      const float aX   = b * cone(distPx, speedCenter);
      const float both = cylinder(distPx, spdS) * cylinder(distPx, speedCenter) * 2.0;
      const float w    = aY + aX + both;
      if(w > 1e-4) {
        const vec3 cS = sanitizeHdr(textureLod(hdrInput, sUv, 0.0).rgb);
        sumColor  += cS * w;
        sumWeight += w;
        }
    }
  }

  const vec3 result = sumColor / max(sumWeight, 1e-4);
  outColor = vec4(max(result, vec3(0.0)), 1.0);
  }
