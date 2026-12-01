#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "lighting/tonemapping.glsl"

// 2-pass Separable Screen-Space Subsurface Scattering (Jimenez SIGGRAPH 2015 / d'Eon 3-Gaussian human skin profile)
// with full albedo demodulation (Pass 0: H blur of irradiance -> sss.temp; Pass 1: V blur + albedo remodulate -> sceneLinear).
// Non-skin pixels exit after 1 texelFetch; distant NPCs (spanPx < minStepPx) exit bit-identically on both passes.
layout(push_constant, std430) uniform Push {
  float pxHalfPerInvZ; // pixel half-span at linZ = 1 cm (identical on Pass 0 & Pass 1 -> bit-exact early-out)
  float depthFalloff;  // cm^-1 bilateral depth rejection across nose/chin silhouettes
  float strength;      // 0..2 scatter blend
  float maxRadiusPx;   // max half-span in pixels (prevents undersampling at extreme close-up)
  float minStepPx;     // early-out threshold in pixels (skips distant NPCs)
  uint  passIndex;     // 0 = horizontal demodulate+blur, 1 = vertical blur+remodulate
  uint  pad0;
  uint  pad1;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D  srcColor;
layout(binding = 2) uniform sampler2D  gbufDiffuse;
layout(binding = 3) uniform usampler2D gbufNormal;
layout(binding = 4) uniform sampler2D  zbuffer;

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec4 outColor;

// Exact Gaussian-CDF-integrated 11-tap (center + 5 symmetric pairs) 3-Gaussian skin diffusion profile
// over halfWidth = 13.0 mm; mirrors SkinSss::Kernel in common/graphics/skinsss.h.
const float sssOffsets[6] = float[6](
  0.00, 0.12, 0.27, 0.46, 0.70, 1.00
);
const vec3 sssWeights[6] = vec3[6](
  vec3(0.31126, 0.51081, 0.70239),
  vec3(0.15992, 0.16044, 0.10972),
  vec3(0.09642, 0.05325, 0.02658),
  vec3(0.05875, 0.02081, 0.00847),
  vec3(0.02462, 0.00849, 0.00340),
  vec3(0.00466, 0.00161, 0.00064)
);

const vec3 AlbedoFloor = vec3(0.06);

vec3 safeRgb(vec3 c) {
  return clamp(max(c, vec3(0.0)), vec3(0.0), vec3(64.0));
  }

vec3 fetchIrradiance(ivec2 sp, vec3 diffRgb) {
  const vec3 col = safeRgb(texelFetch(srcColor, sp, 0).rgb);
  if(push.passIndex==0u) {
    const vec3 alb = max(textureAlbedo(diffRgb), AlbedoFloor);
    return safeRgb(col / alb);
    }
  return col;
  }

void main() {
  const ivec2 fullSize = textureSize(srcColor, 0);
  const ivec2 px       = clamp(ivec2(gl_FragCoord.xy), ivec2(0), fullSize - ivec2(1));
  const vec4  cDiff    = texelFetch(gbufDiffuse, px, 0);
  const vec3  cSrc     = safeRgb(texelFetch(srcColor, px, 0).rgb);

  // Fast exit for ~95% non-skin pixels: 1 texture load, zero extra fetches.
  if(!isGBufSkin(cDiff.a) || push.strength<=0.001) {
    outColor = vec4(cSrc, 1.0);
    return;
    }

  const float cDepth = texelFetch(zbuffer, px, 0).r;
  if(cDepth>=0.999995) {
    outColor = vec4(cSrc, 1.0);
    return;
    }

  const float linZ = linearDepth(cDepth, scene.clipInfo);
  const float span = push.pxHalfPerInvZ / max(linZ, 1.0);

  // Distant NPC early-out: bit-identical across Pass 0 and Pass 1 so output is exact identity.
  if(span < push.minStepPx) {
    outColor = vec4(cSrc, 1.0);
    return;
    }
  const float clampedSpan = min(span, push.maxRadiusPx);
  const vec2  halfSpanPx  = (push.passIndex==0u) ? vec2(clampedSpan, 0.0) : vec2(0.0, clampedSpan);

  const vec3 cAlb   = max(textureAlbedo(cDiff.rgb), AlbedoFloor);
  const vec3 cIrrad = (push.passIndex==0u) ? safeRgb(cSrc / cAlb) : cSrc;
  const vec3 cNorm  = normalFetch(gbufNormal, px);
  const vec3 capHi  = max(cIrrad * 4.0, vec3(0.20));

  vec3 accum = sssWeights[0] * cIrrad;
  const vec2 centerPx = vec2(px) + vec2(0.5);

  for(int i=1; i<6; ++i) {
    const vec2 stepPx = halfSpanPx * sssOffsets[i];
    const vec3 wTap   = sssWeights[i];

    for(int side=-1; side<=1; side+=2) {
      const ivec2 sp    = clamp(ivec2(floor(centerPx + float(side) * stepPx)), ivec2(0), fullSize - ivec2(1));
      const vec4  sDiff = texelFetch(gbufDiffuse, sp, 0);
      vec3 contrib = cIrrad;

      if(isGBufSkin(sDiff.a)) {
        const float sDepth = texelFetch(zbuffer, sp, 0).r;
        const float sZ     = linearDepth(sDepth, scene.clipInfo);
        const bool  sValid = (push.passIndex==0u) || ((push.pxHalfPerInvZ / max(sZ, 1.0)) >= push.minStepPx);
        if(sValid) {
          // Jimenez 2015 depth-driven bilateral weight: photons scatter through volume around curved noses/cheeks,
          // so only reject sharp depth silhouettes and strictly back-facing faces (not gently curved triangles).
          const float wDepth = exp(-abs(sZ - linZ) * push.depthFalloff);
          const vec3  sNorm  = normalFetch(gbufNormal, sp);
          const float wNorm  = smoothstep(-0.35, 0.15, dot(cNorm, sNorm));
          const float w      = wDepth * wNorm;
          if(w > 0.001) {
            const vec3 sIrrad = min(fetchIrradiance(sp, sDiff.rgb), capHi);
            contrib = mix(cIrrad, sIrrad, w);
            }
          }
        }
      accum += wTap * contrib;
      }
    }

  const vec3 blended = mix(cIrrad, accum, clamp(push.strength, 0.0, 1.0));
  if(push.passIndex==0u) {
    // Pass 0 stores horizontally-blurred demodulated irradiance for Pass 1.
    outColor = vec4(safeRgb(blended), 1.0);
    } else {
    // Pass 1 remodulates with crisp native-resolution per-pixel albedo -> 100% sharp eyes/brows/beard/pores.
    outColor = vec4(safeRgb(blended * cAlb), 1.0);
    }
  }
