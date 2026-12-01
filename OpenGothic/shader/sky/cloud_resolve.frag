#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

// Pass 2 of volumetric clouds: 1:1 half-res (W/2 x H/2) temporal accumulation with valid-sky bilinear
// reprojection and 3x3 neighborhood clamping (zero checkerboard pattern, zero ghosting, zero silhouette halos).

#include "scene.glsl"
#include "common.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D cloudRaw;
layout(binding = 2) uniform sampler2D cloudPrev;
layout(binding = 3) uniform sampler2D zbuffer;

layout(push_constant, std140) uniform Push {
  ivec2 halfRes;
  uint  frameIndex;
  uint  resetHistory;
  } push;

layout(location = 0) out vec4 outCloud;

vec4 sampleValidBilinear(in sampler2D tex, vec2 uv) {
  const ivec2 sz   = textureSize(tex, 0);
  const vec2  fpos = uv * vec2(sz) - 0.5;
  const ivec2 p0   = ivec2(floor(fpos));
  const vec2  fr   = clamp(fpos - vec2(p0), vec2(0.0), vec2(1.0));
  const ivec2 maxC = sz - ivec2(1);

  const vec4 s00 = texelFetch(tex, clamp(p0 + ivec2(0, 0), ivec2(0), maxC), 0);
  const vec4 s10 = texelFetch(tex, clamp(p0 + ivec2(1, 0), ivec2(0), maxC), 0);
  const vec4 s01 = texelFetch(tex, clamp(p0 + ivec2(0, 1), ivec2(0), maxC), 0);
  const vec4 s11 = texelFetch(tex, clamp(p0 + ivec2(1, 1), ivec2(0), maxC), 0);

  const float w00 = (s00.a >= 0.0) ? (1.0 - fr.x) * (1.0 - fr.y) : 0.0;
  const float w10 = (s10.a >= 0.0) ? (      fr.x) * (1.0 - fr.y) : 0.0;
  const float w01 = (s01.a >= 0.0) ? (1.0 - fr.x) * (      fr.y) : 0.0;
  const float w11 = (s11.a >= 0.0) ? (      fr.x) * (      fr.y) : 0.0;
  const float ws  = w00 + w10 + w01 + w11;
  if(ws <= 1e-5)
    return vec4(0.0, 0.0, 0.0, -1.0);
  return (s00 * w00 + s10 * w10 + s01 * w01 + s11 * w11) / ws;
  }

void main() {
  const ivec2 halfPix = ivec2(gl_FragCoord.xy);
  const vec4  raw     = texelFetch(cloudRaw, halfPix, 0);

  if(raw.a < 0.0) {
    outCloud = vec4(0.0, 0.0, 0.0, -1.0);
    return;
    }

  const ivec2 maxC = push.halfRes - ivec2(1);

  // Gather 3x3 valid-sky neighborhood of fresh half-res samples for gentle spatial de-jitter & ghosting clamp
  vec4  cMin   = raw;
  vec4  cMax   = raw;
  vec4  avgSum = vec4(0.0);
  float wSum   = 0.0;
  for(int dy = -1; dy <= 1; ++dy) {
    for(int dx = -1; dx <= 1; ++dx) {
      const ivec2 p = clamp(halfPix + ivec2(dx, dy), ivec2(0), maxC);
      const vec4  s = texelFetch(cloudRaw, p, 0);
      if(s.a < 0.0)
        continue;
      cMin = min(cMin, s);
      cMax = max(cMax, s);
      const float w = (dx == 0 && dy == 0) ? 4.0 : ((dx == 0 || dy == 0) ? 2.0 : 1.0);
      avgSum += s * w;
      wSum   += w;
      }
    }
  const vec4 softFresh = (wSum > 0.0) ? (avgSum / wSum) : raw;

  if(push.resetHistory != 0u) {
    outCloud = finiteOrZero(softFresh);
    return;
    }

  // Reproject infinite sky ray into previous frame clip space
  const vec2 uv       = (vec2(halfPix) + 0.5) / vec2(push.halfRes);
  const vec2 ndc      = uv * 2.0 - 1.0;
  const vec4 farP     = scene.viewProjectLwcInv * vec4(ndc, 1.0, 1.0);
  const vec3 viewDir  = normalize(farP.xyz / farP.w);
  const vec4 prevClip = scene.viewProjectPrev * vec4(viewDir, 0.0);

  bool histValid = false;
  vec4 hist      = softFresh;
  if(prevClip.w > 1e-5) {
    const vec2 prevUv = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
    if(all(greaterThanEqual(prevUv, vec2(0.001))) && all(lessThanEqual(prevUv, vec2(0.999)))) {
      const vec4 sampled = sampleValidBilinear(cloudPrev, prevUv);
      if(sampled.a >= 0.0) {
        hist      = sampled;
        histValid = true;
        }
      }
    }

  if(!histValid) {
    outCloud = finiteOrZero(softFresh);
    return;
    }

  // Clamp reprojected history to 3x3 fresh neighborhood with small margin so fast turns stay trail-free
  const vec4 pad = max((cMax - cMin) * 0.12, vec4(0.002, 0.002, 0.002, 0.015));
  hist = clamp(hist, max(cMin - pad, vec4(0.0)), min(cMax + pad, vec4(1e6, 1e6, 1e6, 1.0)));

  // Smooth 1:1 temporal accumulation (~6-frame exponential window) eliminates step jitter cleanly
  outCloud = finiteOrZero(mix(hist, raw, 0.16));
  }
