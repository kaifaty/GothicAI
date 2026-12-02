#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "lighting/material_brdf.glsl"
#include "lighting/shadow_sampling.glsl"
#include "virtual_shadow/vsm_sun_shadow.glsl"

// Physically lit GPU-simulated waterfall particles:
//   kind 0 = velocity-stretched falling water streaks & torn whitewater plumes
//   kind 1 = sparkling ballistic splash droplets from rock/pool impacts
//   kind 2 = boiling 3D whitewater plunge cauldron
//   kind 3 = buoyant sunlit mist clouds (HG forward scattering + VSM shadows)
// Samples our 1024x1024 precomputed curl-fluid & lacy-foam textures (ZERO painted blue tint!).

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 2) uniform sampler2D  gbufferDepth;
layout(binding = 3) uniform sampler2D  textureSm0;
layout(binding = 4) uniform sampler2D  textureSm1;
layout(binding = 5) uniform utexture3D vsmPageTbl;
layout(binding = 6) uniform texture2D  vsmPageAtlas;
layout(binding = 7) uniform sampler3D  fogLut;
layout(binding = 8) uniform sampler3D  fogLutMs;
layout(binding = 9) uniform sampler2D  wfFluidTex;
layout(binding = 10) uniform sampler2D wfFoamTex;

layout(location = 0) in vec2  inUv;
layout(location = 1) in vec3  inWorldPos;
layout(location = 2) in vec4  inMeta;   // x: ageNorm, y: seed, z: baseAlpha, w: speedMps
layout(location = 3) in vec4  inBasis;  // xyz: motion axis, w: waterY (cm)
layout(location = 4) in float inKind;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

float wpSunShadow(vec3 pos) {
  if(scene.sunDir.y <= 0.01)
    return 0.0;
  if(textureSize(vsmPageTbl, 0).z == VSM_PAGE_MIPS) {
    const mat4 m   = scene.viewVirtualShadow;
    const vec4 sh0 = m * vec4(pos, 1.0);
    const vec4 sh1 = m * vec4(pos + vec3(32.0, 0.0, 0.0), 1.0);
    const vec4 sh2 = m * vec4(pos + vec3(0.0, 0.0, 32.0), 1.0);
    return vsmSunShadow(sh0.xyz / sh0.w, sh1.xy / sh1.w, sh2.xy / sh2.w, m, vec3(0.0, 1.0, 0.0),
                        0.32, scene.vsmPageOrigin, vsmPageTbl, vsmPageAtlas);
    }
  return calcShadow(vec4(pos, 1.0), 0, scene, textureSm0, textureSm1);
  }

vec4 wpFog(vec3 wpos) {
  if(scene.fogQuality == 0 || scene.underWater != 0)
    return vec4(0.0, 0.0, 0.0, 1.0);
  const vec2  uv = gl_FragCoord.xy * scene.screenResInv;
  const float dZ = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float d0 = linearDepth(dFogMin, scene.clipInfo);
  const float d1 = linearDepth(dFogMax, scene.clipInfo);
  const float d  = clamp((dZ - d0) / max(d1 - d0, 1e-4), 0.0, 1.0);
  const float near = min(d * float(textureSize(fogLut, 0).z) * 2.0, 1.0);
  vec4 val = textureLod(fogLut, vec3(uv, d), 0);
  if(scene.fogQuality == 2) {
    const vec4 ms = textureLod(fogLutMs, vec3(uv, d), 0);
    val = vec4(val.rgb + ms.rgb, ms.a);
    }
  return vec4(val.rgb * near * scene.GSunIntensity * scene.exposure, mix(1.0, val.a, near));
  }

float henyeyGreenstein(float cosTheta, float g) {
  const float g2 = g * g;
  return (1.0 - g2) / (4.0 * M_PI * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 1e-3), 1.5));
  }

void main() {
  const int   kind    = int(inKind + 0.5);
  const float age     = inMeta.x;
  const float seed    = inMeta.y;
  const float baseOp  = inMeta.z;
  const float speedM  = inMeta.w;
  const float waterY  = inBasis.w;

  const vec2  centered = inUv * 2.0 - vec2(1.0);
  const float rad      = length(centered);
  if(rad >= 1.0)
    discard;

  // Soft depth fade against opaque rocks/cliffs/hero + camera near/far fade.
  const float ownZ    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgZ     = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float fadeCm  = (kind == 3) ? 165.0 : ((kind == 2) ? 95.0 : 38.0);
  const float touch   = smoothstep(0.0, fadeCm, max(bgZ - ownZ, 0.0));
  const float nearF   = smoothstep(32.0, 130.0, ownZ);
  const float camDist = length(inWorldPos - scene.camPos);
  const float farF    = 1.0 - smoothstep(9500.0, 13800.0, camDist);

  const vec3  toCam   = normalize(scene.camPos - inWorldPos);
  const vec3  view    = -toCam;
  const float sunSh   = wpSunShadow(inWorldPos);
  const float sunElev = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const float cosT    = dot(view, scene.sunDir);
  const float phase   = mix(0.28, henyeyGreenstein(cosT, 0.62), 0.72);
  // Neutral natural ambient (NO artificial baby-blue tint — takes real color from sun/sky!).
  const vec3  nightAmb = scene.ambient * 0.80 + NightAmbient * 0.068;
  const vec3  dayAmb   = scene.ambient * 1.18 + NightAmbient * 0.06;
  const vec3  ambBase  = mix(nightAmb, dayAmb, sunElev);

  const vec2 seedOff = vec2(fract(seed * 0.371), fract(seed * 0.619));
  float alpha = 0.0;
  vec3  color = vec3(0.0);
  float react = 0.45;

  if(kind == 0 || kind == 1) {
    // Kind 0 (falling water streaks/plumes) & Kind 1 (ballistic splash droplets).
    const float lifeEnv   = smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.68, 1.0, age));
    const float waterFade = smoothstep(-10.0, 18.0, inWorldPos.y - waterY);

    // Sample high-res 1024^2 curl-advected fluid filament + micro-droplet texture!
    const vec2 fUv    = inUv * vec2(0.32, 0.42) + seedOff + vec2(0.0, -age * 0.22);
    const vec4 fSamp  = texture(wfFluidTex, fUv);
    const vec2 n2     = fSamp.ba * 2.0 - vec2(1.0);

    // Tapered droplet / liquid-streak silhouette (narrow sharp head & wispy tail).
    const float taperX = centered.x * mix(1.25, 0.88, inUv.y);
    const float rEllip = length(vec2(taperX, centered.y));
    const float texMod = mix(fSamp.r, fSamp.g, (kind == 1) ? 0.72 : 0.48);
    const float rMask  = 1.0 - smoothstep(0.06, 0.94, rEllip + (texMod - 0.5) * 0.46);
    const float core   = smoothstep(0.20, 0.76, texMod + rMask * 0.32) * rMask;

    // Velocity-based aeration: slow water at crest is more translucent, fast water & splashes are heavy dense white.
    const float aer    = clamp((kind == 1) ? 0.88 : smoothstep(1.2, 9.5, speedM), 0.34, 1.0);
    alpha = clamp(core * lifeEnv * baseOp * mix(0.66, 1.0, aer) * touch * waterFade * nearF * farF, 0.0, 0.82);
    if(alpha <= 0.003)
      discard;

    // Build crisp 3D perturbed normal + heavy volumetric top-to-bottom shading so bills feel weighty, not flat!
    const vec3 upAxis    = normalize(inBasis.xyz);
    const vec3 rightAxis = normalize(cross(toCam, upAxis));
    const vec3 pNorm     = normalize(toCam * 0.68 + rightAxis * (centered.x * 0.48 + n2.x * 0.58)
                                     + upAxis * (centered.y * 0.30 + n2.y * 0.58));
    const float softSh   = mix(0.38, 1.0, sunSh);
    const float ndl      = clamp((dot(pNorm, scene.sunDir) + 0.40) / 1.40, 0.0, 1.0);
    const float volRel   = clamp(0.54 + centered.y * 0.30 + n2.y * 0.34 + n2.x * 0.16, 0.16, 1.22);
    const vec3  massCol  = mix(vec3(0.66, 0.71, 0.76), vec3(1.12, 1.11, 1.09), volRel);
    const vec3  sunLit   = scene.sunColor * (ndl * 0.94 + phase * 0.55) * softSh * sunElev * Fd_Lambert;
    // Sparkling micro-droplet GGX sun glints!
    const float rough    = mix(0.06, 0.34, aer * 0.65);
    const vec3  spec     = materialSpecular(pNorm, toCam, scene.sunDir, vec3(0.025), rough);
    const vec3  glint    = spec * scene.sunColor * max(dot(pNorm, scene.sunDir), 0.0) * softSh * sunElev * 0.95;

    // Neutral photographic whitewater with sculpted 3D weight (zero cyan paint!).
    color = (vec3(0.94, 0.96, 0.98) * massCol * (sunLit + ambBase) + glint) * scene.exposure;
    react = 0.74;
    } else if(kind == 2) {
    // Kind 2: Dense sculpted low-lying plunge boil using 1024^2 lacy foam texture + deep 3D relief shading.
    const float lifeEnv   = smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.52, 1.0, age));
    const float waterFade = smoothstep(-20.0, 18.0, inWorldPos.y - waterY);

    const vec2 fUv   = inUv * 0.58 + seedOff + vec2(0.0, -age * 0.18);
    const vec4 fSamp = texture(wfFoamTex, fUv);
    const vec4 fHi   = texture(wfFluidTex, inUv * 0.50 + seedOff * 1.3 + vec2(age * 0.10, -age * 0.24));
    const float froth = fSamp.g * 0.56 + fSamp.r * 0.24 + fHi.g * 0.20;
    const float rMask = 1.0 - smoothstep(0.08, 0.94, rad + (froth - 0.5) * 0.48);
    const float shape = smoothstep(0.26, 0.68, froth + rMask * 0.24) * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.50);
    if(alpha <= 0.003)
      discard;

    const float softSh = mix(0.40, 1.0, sunSh);
    const vec2  n2     = fSamp.ba * 2.0 - vec2(1.0);
    const float topLit = clamp(0.48 + centered.y * 0.44 + n2.y * 0.34, 0.0, 1.0);
    const vec3  shade  = mix(vec3(0.62, 0.67, 0.73), vec3(1.14, 1.13, 1.10), topLit);
    const vec3  sunLit = scene.sunColor * (0.64 + 0.92 * phase) * softSh * sunElev * Fd_Lambert;
    color = vec3(0.94, 0.96, 0.98) * shade * (sunLit + ambBase) * scene.exposure;
    react = 0.64;
    } else {
    // Kind 3: Buoyant wispy sunlit volumetric mist (delicate & atmospheric, zero opaque fog balls).
    const float lifeEnv   = smoothstep(0.0, 0.24, age) * (1.0 - smoothstep(0.45, 1.0, age));
    const float waterFade = smoothstep(-14.0, 52.0, inWorldPos.y - waterY);

    const vec2  mUv   = inUv * 0.42 + seedOff + vec2(age * 0.06, -age * 0.10);
    const float wispA = texture(wfFoamTex,  mUv).g;
    const float wispB = texture(wfFluidTex, mUv * 0.85 + vec2(0.37, 0.19)).r;
    const float cloud = wispA * 0.55 + wispB * 0.45;
    const float rMask = 1.0 - smoothstep(0.04, 0.92, rad + (cloud - 0.5) * 0.45);
    const float shape = smoothstep(0.22, 0.82, cloud) * rMask * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.085);
    if(alpha <= 0.002)
      discard;

    const float softSh  = mix(0.34, 1.0, sunSh);
    const vec3  sunLit  = scene.sunColor * (0.48 + 1.35 * phase) * softSh * sunElev * Fd_Lambert;
    const float topGrad = mix(0.84, 1.08, clamp(inUv.y, 0.0, 1.0));
    color = vec3(0.91, 0.94, 0.96) * (sunLit + ambBase) * topGrad * scene.exposure;
    react = 0.22;
    }

  const vec4 fog = wpFog(inWorldPos);
  color = color * fog.a + fog.rgb;

  outColor    = vec4(max(color, vec3(0.0)), alpha);
  outReactive = vec4(react, 0.0, 0.0, alpha);
  }
