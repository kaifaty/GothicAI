#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "sky/night_fog.glsl"

#include "lighting/shadow_sampling.glsl"
#include "virtual_shadow/vsm_sun_shadow.glsl"

// Volumetric rolling waterfall mist, fine spray plumes & horizontal plunge-pool foam ripples.
// Drawn inside Translucent pass right after wview.drawTranslucent (outputs sceneLinear + taa.reactive).

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 2) uniform sampler2D  gbufferDepth; // stashed opaque sceneDepth
layout(binding = 3) uniform sampler2D  textureSm0;
layout(binding = 4) uniform sampler2D  textureSm1;
layout(binding = 5) uniform utexture3D vsmPageTbl;
layout(binding = 6) uniform texture2D  vsmPageAtlas;
layout(binding = 7) uniform sampler3D  fogLut;
layout(binding = 8) uniform sampler3D  fogLutMs;

layout(location = 0) in vec2  inUv;
layout(location = 1) in vec3  inWorldPos;
layout(location = 2) in vec4  inMeta;   // x: age, y: seed, z: opacity, w: depthFadeCm
layout(location = 3) in vec2  inWater;  // x: baseWaterY (cm), y: float(mode)

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

float wmHash1(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
  }

float wmNoise(vec2 p) {
  const vec2 i = floor(p);
  const vec2 f = fract(p);
  const vec2 u = f * f * (3.0 - 2.0 * f);
  const float a = wmHash1(i + vec2(0.0, 0.0));
  const float b = wmHash1(i + vec2(1.0, 0.0));
  const float c = wmHash1(i + vec2(0.0, 1.0));
  const float d = wmHash1(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
  }

float wmFbm(vec2 p) {
  float v = 0.0;
  float a = 0.54;
  const mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
  for(int i = 0; i < 4; ++i) {
    v += a * wmNoise(p);
    p  = rot * p * 2.04 + vec2(11.3, 23.7);
    a *= 0.48;
    }
  return v / 1.02;
  }

float wmSunShadow(vec3 pos) {
  if(scene.sunDir.y <= 0.01)
    return 0.0;
  if(textureSize(vsmPageTbl, 0).z == VSM_PAGE_MIPS) {
    const mat4 m   = scene.viewVirtualShadow;
    const vec4 sh0 = m * vec4(pos, 1.0);
    const vec4 sh1 = m * vec4(pos + vec3(35.0, 0.0, 0.0), 1.0);
    const vec4 sh2 = m * vec4(pos + vec3(0.0, 0.0, 35.0), 1.0);
    return vsmSunShadow(sh0.xyz / sh0.w, sh1.xy / sh1.w, sh2.xy / sh2.w, m, vec3(0.0, 1.0, 0.0),
                        0.35, scene.vsmPageOrigin, vsmPageTbl, vsmPageAtlas,
                        (scene.viewFlags2 & VF2_VSM_SUN_EARLY_OUT) != 0u);
    }
  return calcShadow(vec4(pos, 1.0), 0, scene, textureSm0, textureSm1);
  }

vec4 wmFog(vec3 wpos) {
  if(scene.fogQuality == 0 || scene.underWater != 0)
    return vec4(0.0, 0.0, 0.0, 1.0);
  const vec2  uv = gl_FragCoord.xy * scene.screenResInv;
  const float dZ = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float d0 = linearDepth(dFogMin, scene.clipInfo);
  const float d1 = linearDepth(dFogMax, scene.clipInfo);
  const float d  = clamp((dZ - d0) / max(d1 - d0, 1e-4), 0.0, 1.0);
  const float near = fogFade(d, textureSize(fogLut,0).z);
  vec4 val = textureLod(fogLut, vec3(uv,fogCoord(d, textureSize(fogLut,0).z)), 0);
  if(scene.fogQuality == 2) {
    const vec4 ms = textureLod(fogLutMs, vec3(uv,fogCoord(d, textureSize(fogLutMs,0).z)), 0);
    val = vec4(val.rgb + ms.rgb, ms.a);
    }
  float trans = mix(1.0,val.a,near);
  vec3 lum = val.rgb*near*scene.GSunIntensity;
  if(textureSize(fogLut,0).z==128)
    lum += moonMist(uv,scene.viewProjectLwcInv,scene.isNight,scene.fogSkyVis,scene.cloudParams.z*scene.cloudParams.w,trans);
  return vec4(lum*scene.exposure,trans);
  }

float henyeyGreenstein(float cosTheta, float g) {
  const float g2 = g * g;
  return (1.0 - g2) / (4.0 * M_PI * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 1e-3), 1.5));
  }

vec2 wmHash2(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
  }

// 2D inverted cellular clumps for crisp sculptural foam & sparkling spray droplets (zero polka dots).
float wmClump(vec2 p) {
  const vec2 n = floor(p);
  const vec2 f = fract(p);
  float md = 4.0;
  for(int j = -1; j <= 1; ++j) {
    for(int i = -1; i <= 1; ++i) {
      const vec2 g = vec2(float(i), float(j));
      const vec2 o = wmHash2(n + g);
      const vec2 r = g + (0.18 + 0.64 * o) - f;
      md = min(md, dot(r, r));
      }
    }
  return clamp(1.0 - sqrt(md) * 0.95, 0.0, 1.0);
  }

void main() {
  const int   mode   = int(inWater.y + 0.5);
  const float age    = inMeta.x;
  const float seed   = inMeta.y;
  const float baseOp = inMeta.z;
  const float fadeCm = inMeta.w;
  const float t      = float(scene.tickCount32 % 3600000u) * 0.001;

  const vec2  centered = inUv * 2.0 - vec2(1.0);
  const float rad      = length(centered);
  if(rad >= 1.0)
    discard;

  // Soft depth fade against opaque rocks/cliff/hero + camera near fade.
  const float ownZ    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgZ     = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float touch   = smoothstep(0.0, fadeCm, max(bgZ - ownZ, 0.0));
  const float nearF   = smoothstep(45.0, 155.0, ownZ);
  const float camDist = length(inWorldPos - scene.camPos);
  const float farF    = 1.0 - smoothstep(9500.0, 13800.0, camDist);

  const vec3  view    = normalize(inWorldPos - scene.camPos);
  const float sunSh   = wmSunShadow(inWorldPos);
  const float sunElev = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const float cosT    = dot(view, scene.sunDir);
  const float phase   = mix(0.25, henyeyGreenstein(cosT, 0.60), 0.72);
  const vec3  nightAmb = scene.ambient * 0.82 + NightAmbient * 0.072;
  const vec3  dayAmb   = scene.ambient * 1.26 + NightAmbient * 0.08;
  const vec3  ambBase  = mix(nightAmb, dayAmb, sunElev);

  float alpha = 0.0;
  vec3  color = vec3(0.0);
  float react = 0.25;

  if(mode == 1) {
    // Mode 1: Horizontal plunge impact foam collar with DUAL-PHASE FLOW ADVECTION (ZERO radial spokes!).
    const vec2  outDir = (rad > 1e-3) ? (centered / rad) : vec2(1.0, 0.0);
    const float ph0    = fract(t * 0.48 + seed * 0.01);
    const float ph1    = fract(t * 0.48 + seed * 0.01 + 0.5);
    const float pw     = abs(2.0 * ph0 - 1.0);
    // Bounded advection (0..1.4 cells per cycle) eliminates polar spoke stretching completely!
    const vec2  baseP  = inWorldPos.xz * 0.016 + vec2(seed * 0.37, -seed * 0.21);
    const float n0     = wmFbm(baseP - outDir * (ph0 * 1.45));
    const float n1     = wmFbm(baseP - outDir * (ph1 * 1.45) + vec2(7.3, -11.9));
    const float nMacro = mix(n0, n1, pw);
    const float c0     = wmClump(baseP * 2.2 - outDir * (ph0 * 2.4));
    const float c1     = wmClump(baseP * 2.2 - outDir * (ph1 * 2.4) + vec2(5.1, 9.7));
    const float froth  = mix(c0, c1, pw) * 0.58 + nMacro * 0.42;

    const float rW        = rad + (nMacro - 0.5) * 0.26;
    const float coreZone  = 1.0 - smoothstep(0.08, 0.64, rW);
    const float outerWave = pow(0.5 + 0.5 * sin(rW * 13.0 - t * 5.8 + seed), 2.2) * (1.0 - smoothstep(0.28, 0.94, rW));
    const float env       = max(coreZone * 0.95, outerWave * 0.52);
    const float foam      = smoothstep(0.32, 0.72, froth) * env;

    alpha = clamp(foam * baseOp * touch * nearF * farF, 0.0, 0.58);
    if(alpha <= 0.002)
      discard;

    const float softSh = mix(0.45, 1.0, sunSh);
    const vec3  sunLit = scene.sunColor * max(scene.sunDir.y, 0.0) * softSh * Fd_Lambert;
    color = vec3(0.93, 0.96, 0.98) * (sunLit + ambBase) * scene.exposure;
    react = 0.52;
    } else if(mode == 3) {
    // Mode 3: Boiling 3D whitewater plunge cauldron — sculptural billowing froth hiding the hard waterline seam!
    const float lifeEnv   = smoothstep(0.0, 0.16, age) * (1.0 - smoothstep(0.52, 1.0, age));
    const float waterFade = smoothstep(-24.0, 26.0, inWorldPos.y - inWater.x);

    const vec2  nUv    = centered * 2.15 + vec2(seed * 0.61, seed * 0.97 - age * 1.9);
    const float nLo    = wmFbm(nUv);
    const float clumps = pow(wmClump(nUv * 1.9 + vec2((nLo - 0.5) * 0.9, -age * 1.2)), 1.25);
    const float froth  = nLo * 0.42 + clumps * 0.58;

    const float rMask = 1.0 - smoothstep(0.10, 0.94, rad + (froth - 0.5) * 0.46);
    const float shape = smoothstep(0.28, 0.68, froth + rMask * 0.22) * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.78);
    if(alpha <= 0.002)
      discard;

    const float softSh   = mix(0.42, 1.0, sunSh);
    const vec3  sunLit   = scene.sunColor * (0.62 + 0.95 * phase) * softSh * sunElev * Fd_Lambert;
    // 3D spherical top/bottom billow sculpting: bright sunlit tops, cool misty turquoise undersides.
    const float topLit   = clamp(inUv.y * 0.65 + clumps * 0.45, 0.0, 1.0);
    const vec3  volShade = mix(vec3(0.76, 0.87, 0.93), vec3(1.10, 1.10, 1.08), topLit);
    color = vec3(0.94, 0.97, 0.99) * volShade * (sunLit + ambBase) * scene.exposure;
    react = 0.62;
    } else if(mode == 4) {
    // Mode 4: Detached falling cascade veils & crest rollers (vertical turbulent plumes breaking 2002 straight edges).
    const float lifeEnv   = smoothstep(0.0, 0.20, age) * (1.0 - smoothstep(0.58, 1.0, age));
    const float waterFade = smoothstep(-20.0, 45.0, inWorldPos.y - inWater.x);

    // Vertically stretched flowing filaments inside each falling veil.
    const vec2  sUv    = vec2(centered.x * 2.5, centered.y * 1.15) + vec2(seed * 0.43, seed * 0.89 + age * 2.4);
    const float nLo    = wmFbm(sUv);
    const float ridge  = 1.0 - abs(wmFbm(sUv * vec2(2.4, 1.3) + vec2((nLo - 0.5) * 0.8, age * 1.8)) * 2.0 - 1.0);
    const float plume  = nLo * 0.48 + ridge * ridge * 0.52;

    const float ellip  = length(vec2(centered.x * 1.15, centered.y * 0.96));
    const float rMask  = 1.0 - smoothstep(0.08, 0.92, ellip + (plume - 0.5) * 0.44);
    const float shape  = smoothstep(0.30, 0.72, plume) * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.62);
    if(alpha <= 0.002)
      discard;

    const float softSh   = mix(0.45, 1.0, sunSh);
    const vec3  sunLit   = scene.sunColor * (0.58 + 1.05 * phase) * softSh * sunElev * Fd_Lambert;
    const vec3  volShade = mix(vec3(0.80, 0.90, 0.95), vec3(1.08, 1.09, 1.08), clamp(plume * 0.7 + inUv.y * 0.35, 0.0, 1.0));
    color = vec3(0.93, 0.97, 0.99) * volShade * (sunLit + ambBase) * scene.exposure;
    react = 0.58;
    } else if(mode == 2) {
    // Mode 2: Fine misty ballistic spray wisps & delicate irregular mist streaks (no large polka dots up close!).
    const float lifeEnv   = smoothstep(0.0, 0.16, age) * (1.0 - smoothstep(0.46, 1.0, age));
    const float waterFade = smoothstep(-10.0, 28.0, inWorldPos.y - inWater.x);

    const vec2  nUv    = centered * 2.5 + vec2(seed * 0.71, seed * 1.13 - age * 2.5);
    const float mistLo = wmFbm(nUv);
    const float mistHi = wmFbm(vec2(nUv.x * 3.1, nUv.y * 1.8) + vec2((mistLo - 0.5) * 1.4, -age * 1.9));
    const float wisps  = smoothstep(0.42, 0.84, mistHi) * smoothstep(0.30, 0.74, mistLo);
    const float rMask  = 1.0 - smoothstep(0.04, 0.92, rad + (mistLo - 0.5) * 0.45);
    const float body   = smoothstep(0.32, 0.78, mistLo * 0.65 + mistHi * 0.35) * rMask * rMask * 0.55;
    const float shape  = clamp(body + wisps * rMask * 0.70, 0.0, 1.0);

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.34);
    if(alpha <= 0.002)
      discard;

    const float softSh  = mix(0.38, 1.0, sunSh);
    const float glint   = wisps * (0.35 + 1.35 * phase) * softSh * sunElev;
    const vec3  sunLit  = scene.sunColor * (0.50 + 1.25 * phase + glint) * softSh * sunElev * Fd_Lambert;
    color = vec3(0.93, 0.97, 1.00) * (sunLit + ambBase) * scene.exposure;
    react = 0.42;
    } else {
    // Mode 0: Airy wispy sunlit volumetric mist curls drifting over the plunge pool & wet rocks.
    const float lifeEnv   = smoothstep(0.0, 0.24, age) * (1.0 - smoothstep(0.46, 1.0, age));
    const float waterFade = smoothstep(-15.0, 65.0, inWorldPos.y - inWater.x);

    const vec2  nUv   = centered * 1.75 + vec2(seed * 0.71, seed * 1.13 - age * 0.8);
    const float nLo   = wmFbm(nUv);
    const float nHi   = wmFbm(nUv * 2.25 + vec2((nLo - 0.5) * 1.1, -age * 1.1));
    const float cloud = nLo * 0.52 + nHi * 0.48;

    const float rMask = 1.0 - smoothstep(0.04, 0.92, rad + (cloud - 0.5) * 0.48);
    const float shape = smoothstep(0.28, 0.80, cloud) * rMask * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.21);
    if(alpha <= 0.002)
      discard;

    const float softSh = mix(0.35, 1.0, sunSh);
    const vec3  sunLit = scene.sunColor * (0.52 + 1.45 * phase) * softSh * sunElev * Fd_Lambert;
    const float topGrad = mix(0.84, 1.10, clamp(inUv.y, 0.0, 1.0));
    color = vec3(0.91, 0.96, 0.99) * (sunLit + ambBase) * topGrad * scene.exposure;
    react = 0.22;
    }

  const vec4 fog = wmFog(inWorldPos);
  color = color * fog.a + fog.rgb;

  outColor    = vec4(max(color, vec3(0.0)), alpha);
  outReactive = vec4(react, 0.0, 0.0, alpha);
  }
