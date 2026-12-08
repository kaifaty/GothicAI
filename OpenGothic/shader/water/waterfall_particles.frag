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

layout(push_constant, std430) uniform FlipPush {
  uint  enabled;
  float mvScale;
  uint  cols;
  uint  rows;
  } flip;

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
layout(binding = 11) uniform sampler2D wfSurgePos;
layout(binding = 12) uniform sampler2D wfSurgeNeg;
layout(binding = 13) uniform sampler2D wfSurgeMv;
layout(binding = 14) uniform sampler2D wfBoilPos;
layout(binding = 15) uniform sampler2D wfBoilNeg;
layout(binding = 16) uniform sampler2D wfBoilMv;

layout(location = 0) in vec2  inUv;
layout(location = 1) in vec3  inWorldPos;
layout(location = 2) in vec4  inMeta;   // x: ageNorm, y: seed, z: baseAlpha, w: speedMps
layout(location = 3) in vec4  inBasis;  // xyz: +Y_local axis, w: waterY (cm)
layout(location = 4) in float inKind;
layout(location = 5) in vec3  inRight;  // +X_local axis (aligned with increasing cellU)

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
                        0.32, scene.vsmPageOrigin, vsmPageTbl, vsmPageAtlas,
                        (scene.viewFlags2 & VF2_VSM_SUN_EARLY_OUT) != 0u);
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

vec2 fbCellUv(uint frameIdx, vec2 uv) {
  const uint cCnt = max(flip.cols, 1u);
  const uint rCnt = max(flip.rows, 1u);
  const uint idx  = frameIdx % (cCnt * rCnt);
  const uint col  = idx % cCnt;
  const uint row  = idx / cCnt;
  // Half-texel clamp inside a 256px cell prevents bilinear bleed from neighboring flipbook frames.
  const vec2 cu   = clamp(uv, vec2(0.5 / 256.0), vec2(255.5 / 256.0));
  return vec2((float(col) + cu.x) / float(cCnt),
              (float(row) + cu.y) / float(rCnt));
  }

float evalSixWay(vec3 dLocal, vec3 pos3, vec3 neg3) {
  const vec3 wp = max( dLocal, vec3(0.0));
  const vec3 wn = max(-dLocal, vec3(0.0));
  const float s = dot(wp + wn, vec3(1.0));
  return (dot(wp, pos3) + dot(wn, neg3)) / max(s, 1e-4);
  }

void sampleSixWayFlow(sampler2D tPos, sampler2D tNeg, sampler2D tMv,
                      vec2 cellUv, float frameF,
                      out vec4 outPos, out vec4 outNeg, out vec2 outNrm) {
  const uint  total   = max(flip.cols * flip.rows, 1u);
  const float wrapped = mod(frameF, float(total));
  const uint  f0      = uint(floor(wrapped)) % total;
  const uint  f1      = (f0 + 1u) % total;
  const float frac    = fract(wrapped);

  const vec4 mv0   = texture(tMv, fbCellUv(f0, cellUv));
  const vec4 mv1   = texture(tMv, fbCellUv(f1, cellUv));
  const vec2 flow0 = (mv0.rg * 2.0 - vec2(1.0)) * flip.mvScale;
  const vec2 flow1 = (mv1.rg * 2.0 - vec2(1.0)) * flip.mvScale;

  const vec2 uvA = fbCellUv(f0, cellUv - flow0 * frac);
  const vec2 uvB = fbCellUv(f1, cellUv + flow1 * (1.0 - frac));

  outPos = mix(texture(tPos, uvA), texture(tPos, uvB), frac);
  outNeg = mix(texture(tNeg, uvA), texture(tNeg, uvB), frac);
  outNrm = mix(mv0.ba, mv1.ba, frac) * 2.0 - vec2(1.0);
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
  if((flip.enabled == 0u || kind == 1) && rad >= 1.0)
    discard;

  // Soft depth fade against opaque rocks/cliffs/hero + camera near/far fade.
  const float ownZ    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgZ     = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float fadeCm  = (kind == 3) ? 165.0 : ((kind == 2) ? 95.0 : 42.0);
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

  if(flip.enabled != 0u && kind != 1) {
    // 6-Way Blender Mantaflow FLIP Volumetric Shading + Cyclic DIS Optical Flow Frame Interpolation!
    // Kind 0 uses wfSurge (cropped smoothly into an organic teardrop billow); Kind 2 & 3 use wfBoil
    // zoomed onto the active churning whitewater mound (rows 0.30..0.86) with soft elliptical edge dissolve.
    const float vRaw    = 1.0 - inUv.y; // DDS row 0 is top (+up), row H-1 is bottom (-up)
    const vec2  cellUv  = (kind == 0)
        ? vec2(inUv.x, vRaw)
        : vec2(mix(0.08, 0.92, inUv.x), mix(0.30, 0.86, vRaw));
    const float totalF  = float(max(flip.cols * flip.rows, 1u));
    const float cycles  = (kind == 0) ? 1.15 : ((kind == 2) ? 1.05 : 0.70);
    const float frameF  = fract(seed * 0.379) * totalF + age * totalF * cycles;

    vec4 sPos, sNeg;
    vec2 nrmXY;
    if(kind == 0) {
      sampleSixWayFlow(wfSurgePos, wfSurgeNeg, wfSurgeMv, cellUv, frameF, sPos, sNeg, nrmXY);
      } else {
      sampleSixWayFlow(wfBoilPos, wfBoilNeg, wfBoilMv, cellUv, frameF, sPos, sNeg, nrmXY);
      }

    // Organic elliptical envelope guarantees ZERO rectangular card silhouettes while preserving full FLIP detail!
    const float rEllip  = length(vec2(centered.x * 1.12, centered.y * 1.06));
    const float softEnv = 1.0 - smoothstep(0.16, 0.96, rEllip + (1.0 - sPos.a) * 0.26);
    const float texAlpha = sPos.a * softEnv;
    if(texAlpha <= 0.012)
      discard;

    const float lifeEnv = (kind == 3)
        ? smoothstep(0.0, 0.24, age) * (1.0 - smoothstep(0.48, 1.0, age))
        : ((kind == 2)
            ? smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.56, 1.0, age))
            : smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.70, 1.0, age)));
    const float waterFade = (kind == 3)
        ? smoothstep(-14.0, 52.0, inWorldPos.y - waterY)
        : ((kind == 2)
            ? smoothstep(-22.0, 14.0, inWorldPos.y - waterY)
            : smoothstep(-10.0, 16.0, inWorldPos.y - waterY));

    const float aer = clamp(smoothstep(1.0, 8.5, speedM), 0.38, 1.0);
    if(kind == 0) {
      alpha = clamp(texAlpha * lifeEnv * baseOp * mix(0.68, 1.08, aer) * touch * waterFade * nearF * farF, 0.0, 0.68);
      react = 0.76;
      } else if(kind == 2) {
      alpha = clamp(texAlpha * lifeEnv * baseOp * 1.28 * touch * waterFade * nearF * farF, 0.0, 0.54);
      react = 0.66;
      } else {
      alpha = clamp(texAlpha * lifeEnv * baseOp * 1.05 * touch * waterFade * nearF * farF, 0.0, 0.085);
      react = 0.22;
      }
    if(alpha <= 0.003)
      discard;

    // Exact 6-Way directional volumetric lighting in quad's orthonormal basis (+Right, +Up, +ToCam).
    const vec3 R     = normalize(inRight);
    const vec3 U     = normalize(inBasis.xyz);
    const vec3 F     = toCam;
    const vec3 sunL  = vec3(dot(scene.sunDir, R), dot(scene.sunDir, U), dot(scene.sunDir, F));
    const vec3 skyL  = vec3(dot(vec3(0.0, 1.0, 0.0), R), dot(vec3(0.0, 1.0, 0.0), U), dot(vec3(0.0, 1.0, 0.0), F));

    const float sun6    = evalSixWay(sunL,  sPos.rgb, sNeg.rgb);
    const float skyUp6  = evalSixWay(skyL,  sPos.rgb, sNeg.rgb);
    const float lakeDn6 = evalSixWay(-skyL, sPos.rgb, sNeg.rgb);
    const float backSss = sNeg.b; // real Cycles transmitted light from behind the water volume

    const float softSh   = mix((kind == 3) ? 0.34 : 0.40, 1.0, sunSh);
    // Volumetric self-shadowing contrast: deep troughs stay weighty blue-grey, sunlit crests pop bright white!
    const float sunTerm  = sun6 * ((kind == 3) ? 0.88 : 1.40) + backSss * phase * ((kind == 3) ? 1.15 : 0.64);
    const vec3  sunLit   = scene.sunColor * sunTerm * softSh * sunElev * Fd_Lambert;
    const vec3  ambLit   = ambBase * (0.20 + 0.88 * skyUp6 + 0.32 * lakeDn6);

    // Sparkling GGX liquid highlights using Cycles baked view-space surface normals (mv.ba) & mask (neg.a).
    vec3 glint = vec3(0.0);
    if(kind != 3) {
      const float nz    = sqrt(max(1.0 - dot(nrmXY, nrmXY), 0.06));
      const vec3  pNorm = normalize(R * nrmXY.x + U * nrmXY.y + F * nz);
      const float rough = (kind == 2) ? 0.24 : mix(0.07, 0.26, aer * 0.6);
      const vec3  spec  = materialSpecular(pNorm, toCam, scene.sunDir, vec3(0.028), rough);
      const float gMul  = (kind == 2) ? 0.48 : 1.10;
      glint = spec * scene.sunColor * max(dot(pNorm, scene.sunDir), 0.0) * softSh * sunElev * sNeg.a * gMul;
      }

    // Subtle physical optical depth tint in self-shadowed bulk-water troughs, neutral crisp white on lit foam.
    const float litAmt = clamp(skyUp6 * 0.55 + sun6 * 0.45, 0.0, 1.0);
    const vec3  tint   = mix(vec3(0.80, 0.86, 0.92), vec3(0.99, 0.99, 1.00), litAmt);
    color = (tint * (sunLit + ambLit) + glint) * scene.exposure;
    } else if(kind == 1) {
    // Kind 1: Fine airy micro-droplet spray cloud + sparkling sunlit mist veil (NO chunky solid oval "rice grains"!).
    const float lifeEnv   = smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.50, 1.0, age));
    const float waterFade = smoothstep(-8.0, 16.0, inWorldPos.y - waterY);

    // Rotate UV per-particle so neighboring spray puffs never align into repetitive patterns.
    const float ang  = seed * 1.37;
    const float ca   = cos(ang), sa = sin(ang);
    const vec2  rotC = vec2(centered.x * ca - centered.y * sa, centered.x * sa + centered.y * ca);
    const vec2  rUv  = rotC * 0.5 + vec2(0.5);

    // Multi-scale micro-droplet speckle breakup + soft surrounding spray veil.
    const vec4  fLo    = texture(wfFoamTex,  rUv * 1.55 + seedOff);
    const vec4  fHi    = texture(wfFoamTex,  rUv * 2.95 + seedOff * 1.73 + vec2(0.29, -age * 0.14));
    const float fFluid = texture(wfFluidTex, rUv * 0.85 + seedOff * 0.61 + vec2(0.0, -age * 0.18)).g;

    // Tiny glittering droplet specks (1-3 cm) embedded inside a very delicate translucent mist puff.
    const float specks    = smoothstep(0.42, 0.80, fHi.r * fLo.r * 1.85 + fLo.g * 0.20);
    const float sprayVeil = smoothstep(0.22, 0.78, fLo.g * 0.60 + fFluid * 0.40) * 0.22;
    const float softEnv   = pow(clamp(1.0 - smoothstep(0.04, 0.96, rad + (fLo.g - 0.5) * 0.28), 0.0, 1.0), 1.65);

    alpha = clamp((specks * 0.62 + sprayVeil) * softEnv * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.42);
    if(alpha <= 0.003)
      discard;

    const vec2  n2       = fHi.ba * 2.0 - vec2(1.0);
    const vec3  upAxis   = normalize(inBasis.xyz);
    const vec3  rightAxis = normalize(cross(toCam, upAxis));
    const vec3  pNorm    = normalize(toCam * 0.72 + rightAxis * (centered.x * 0.35 + n2.x * 0.45)
                                     + upAxis * (centered.y * 0.35 + n2.y * 0.45));
    const float softSh   = mix(0.36, 1.0, sunSh);
    const float ndl      = clamp((dot(pNorm, scene.sunDir) + 0.45) / 1.45, 0.0, 1.0);
    const vec3  sunLit   = scene.sunColor * (ndl * 0.78 + phase * 1.05) * softSh * sunElev * Fd_Lambert;
    const vec3  spec     = materialSpecular(pNorm, toCam, scene.sunDir, vec3(0.025), 0.10);
    const vec3  glint    = spec * scene.sunColor * max(dot(pNorm, scene.sunDir), 0.0) * softSh * sunElev * specks * 0.75;
    const float topGrad  = mix(0.82, 1.08, clamp(inUv.y, 0.0, 1.0));
    color = (vec3(0.92, 0.95, 0.98) * topGrad * (sunLit + ambBase * 1.05) + glint) * scene.exposure;
    react = 0.46;
    } else if(kind == 0) {
    // Kind 0 (procedural v3.1 fallback for falling water streaks/plumes).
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
