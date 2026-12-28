#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"

// Full-res depth-aware 3x3 joint-bilateral upsample & energy-knee composite for volumetric point lights.
// Smooths IGN temporal dither in a single frame while preserving razor-sharp foreground pillar/NPC silhouettes
// and preventing 23 overlapping torches (e.g. Xardas's tower) from washing out to white milk.

layout(location = 0) out vec4 outColor;

layout(push_constant, std140) uniform ApplyPush {
  float knee;
  float maxLum;
  float gain;
  float pad0;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
#ifdef FROXEL
layout(binding = 1) uniform sampler3D volLight;
#else
layout(binding = 1) uniform sampler2D volLight;
#endif
layout(binding = 2) uniform sampler2D depthTex; // full-res zbuffer

void main() {
  const ivec2 fullPx  = ivec2(gl_FragCoord.xy);
  const ivec2 fullRes = textureSize(depthTex, 0);
#ifdef FROXEL
  const vec2 uv = gl_FragCoord.xy / vec2(fullRes);
  const float z = min(texelFetch(depthTex, fullPx, 0).r, dFogMax);
  const float start = linearDepth(dFogMin, scene.clipInfo);
  const float end = linearDepth(dFogMax, scene.clipInfo);
  const float d = (linearDepth(z, scene.clipInfo) - start) / (end - start);
  const int n = textureSize(volLight, 0).z;
  vec3 vol = textureLod(volLight, vec3(uv, fogCoord(d, n)), 0).rgb * fogFade(d, n);
#else
  const ivec2 volRes  = textureSize(volLight, 0);

  const float z0     = texelFetch(depthTex, fullPx, 0).r;
  const bool  isSky0 = (z0 >= 0.999995);
  const float linZ0  = isSky0 ? 100000.0 : linearDepth(z0, scene.clipInfo);
  const float zInv   = 1.0 / max(38.0, linZ0 * 0.065);

  const ivec2 baseQ  = clamp(fullPx / 4, ivec2(0), volRes - ivec2(1));

  // 3x3 depth-guided joint-bilateral kernel over quarter-res volLight with continuous sub-pixel Gaussian weights.
  // Eliminates 4x4 blockiness & IGN dither while keeping 1-pixel sharp full-res foreground silhouettes.
  vec3  sumColor = vec3(0.0);
  float sumW     = 0.0;

  for(int dy = -1; dy <= 1; ++dy) {
    for(int dx = -1; dx <= 1; ++dx) {
      const ivec2 qp = clamp(baseQ + ivec2(dx, dy), ivec2(0), volRes - ivec2(1));
      const ivec2 fp = min(qp * 4 + ivec2(1), fullRes - ivec2(1));
      const float zn = texelFetch(depthTex, fp, 0).r;
      const bool  sn = (zn >= 0.999995);

      float wDepth = 1.0;
      if(isSky0 != sn) {
        wDepth = 0.0;
        } else if(!isSky0) {
        const float linZn = linearDepth(zn, scene.clipInfo);
        const float dz    = (linZn - linZ0) * zInv;
        wDepth = exp(-dz * dz);
        }

      const vec2  sub      = (vec2(fp) - vec2(fullPx)) * 0.25;
      const float wSpatial = exp(-0.55 * dot(sub, sub));
      const float w        = wSpatial * wDepth;
      sumColor += max(texelFetch(volLight, qp, 0).rgb, vec3(0.0)) * w;
      sumW     += w;
      }
    }

  // A thin foreground may miss every depth anchor. Never normalize a tiny
  // background weight back to full brightness or copy the occluded centre.
  vec3 vol = sumColor / max(sumW, 0.05);
#endif
  vol *= push.gain;

  // Soft hue-preserving HDR luminance knee so overlapping torches keep rich warm depth without turning milky.
  const float lum = dot(vol, vec3(0.2126, 0.7152, 0.0722));
  if(lum > push.knee && push.maxLum > push.knee) {
    const float span   = push.maxLum - push.knee;
    const float mapped = push.knee + span * (1.0 - exp(-(lum - push.knee) / span));
    vol *= mapped / max(lum, 1e-5);
    }

  outColor = vec4(vol, 0.0);
  }
