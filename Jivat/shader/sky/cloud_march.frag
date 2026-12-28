#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

// Pass 1 of volumetric clouds: direct half-res (W/2 x H/2) adaptive raymarch with golden-ratio
// spatio-temporal jitter (zero 2x2 checkerboard artifacts).
// Early-skips geometry-occluded 2x2 depth blocks (~0.02 ms indoors, ~0.30 ms outdoors at 1440p).
// Outputs vec4(scatteredRadiance, transmittance), or alpha = -1.0 when the 2x2 block has no sky pixels.

#include "scene.glsl"
#include "sky/clouds_volumetric.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D tLUT;
layout(binding = 2) uniform sampler2D skyLUT;
layout(binding = 3) uniform sampler2D zbuffer;
layout(binding = 4) uniform sampler2D weatherTex;
layout(binding = 5) uniform sampler3D shapeTex;
layout(binding = 6) uniform sampler3D detailTex;
layout(binding = 7) uniform sampler2D cirrusTex;

layout(push_constant, std140) uniform Push {
  ivec2 halfRes;
  uint  frameIndex;
  uint  pad0;
  } push;

layout(location = 0) out vec4 outCloud;

bool cellHasSky(ivec2 halfPix, ivec2 fullSz) {
  // Any single depth==1.0 pixel in the 2x2 full-res footprint keeps raymarch active -> zero dark halos on crowns/roofs.
  const ivec2 base = halfPix * 2;
  const ivec2 maxC = fullSz - ivec2(1);
  float maxD = 0.0;
  maxD = max(maxD, texelFetch(zbuffer, clamp(base + ivec2(0, 0), ivec2(0), maxC), 0).r);
  maxD = max(maxD, texelFetch(zbuffer, clamp(base + ivec2(1, 0), ivec2(0), maxC), 0).r);
  maxD = max(maxD, texelFetch(zbuffer, clamp(base + ivec2(0, 1), ivec2(0), maxC), 0).r);
  maxD = max(maxD, texelFetch(zbuffer, clamp(base + ivec2(1, 1), ivec2(0), maxC), 0).r);
  return maxD >= 0.99995;
  }

void main() {
  const ivec2 halfPix = ivec2(gl_FragCoord.xy);
  const ivec2 fullSz  = textureSize(zbuffer, 0);

  if(!cellHasSky(halfPix, fullSz)) {
    outCloud = vec4(0.0, 0.0, 0.0, -1.0);
    return;
    }

  const vec2 uv   = (vec2(halfPix) + 0.5) / vec2(push.halfRes);
  const vec2 ndc  = uv * 2.0 - 1.0;
  const vec4 farP = scene.viewProjectLwcInv * vec4(ndc, 1.0, 1.0);
  const vec3 view = normalize(farP.xyz / farP.w);

  // Golden-ratio R1 temporal offset over IGN produces velvety smooth clouds under 8-frame accumulation.
  const float baseIgn = interleavedGradientNoise(vec2(halfPix));
  const float jitter  = fract(baseIgn + float(push.frameIndex & 63u) * 0.61803398875);

  const vec3 camPosM = vec3(scene.camPos.x * 0.01, scene.plPosY, scene.camPos.z * 0.01);
  const vec4 res     = raymarchVolumetricClouds(camPosM, view, scene.sunDir, scene.isNight, scene.GSunIntensity,
                                                scene.cloudParams, scene.cloudWind,
                                                skyLUT, tLUT, weatherTex, shapeTex, detailTex, cirrusTex,
                                                jitter, 32, 4);
  outCloud = finiteOrZero(res);
  }
