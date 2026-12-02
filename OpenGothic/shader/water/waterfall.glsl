#ifndef WATERFALL_GLSL
#define WATERFALL_GLSL

#include "scene.glsl"
#include "common.glsl"
#include "lighting/material_brdf.glsl"

// Multi-scale turbulent PBR waterfall curtain & rock-splash foam (reports/render-features/2026-12-02-waterfalls/README.md).
// Included by main.frag on the FORWARD non-PFX path where sceneColor (sceneOpaque), gbufferDepth (sceneDepth),
// sunShadow (VSM / cascades), and fogOwnDepth are all available.

float wfHash13(vec3 p3) {
  p3 = fract(p3 * 0.1031);
  p3 += dot(p3, p3.zyx + 31.32);
  return fract((p3.x + p3.y) * p3.z);
  }

vec3 wfHash33(vec3 p3) {
  p3 = fract(p3 * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yxz + 33.33);
  return fract((p3.xxy + p3.yxx) * p3.zyx);
  }

float wfNoise3(vec3 p) {
  const vec3 i = floor(p);
  const vec3 f = fract(p);
  const vec3 u = f * f * (3.0 - 2.0 * f);
  const float n000 = wfHash13(i + vec3(0.0, 0.0, 0.0));
  const float n100 = wfHash13(i + vec3(1.0, 0.0, 0.0));
  const float n010 = wfHash13(i + vec3(0.0, 1.0, 0.0));
  const float n110 = wfHash13(i + vec3(1.0, 1.0, 0.0));
  const float n001 = wfHash13(i + vec3(0.0, 0.0, 1.0));
  const float n101 = wfHash13(i + vec3(1.0, 0.0, 1.0));
  const float n011 = wfHash13(i + vec3(0.0, 1.0, 1.0));
  const float n111 = wfHash13(i + vec3(1.0, 1.0, 1.0));
  const float nx00 = mix(n000, n100, u.x);
  const float nx10 = mix(n010, n110, u.x);
  const float nx01 = mix(n001, n101, u.x);
  const float nx11 = mix(n011, n111, u.x);
  return mix(mix(nx00, nx10, u.y), mix(nx01, nx11, u.y), u.z);
  }

// 4-octave 3D fBm in world meters: zero UV seams, zero normal-tangent distortion across curved polygons.
float wfFbm3(vec3 p) {
  float v = 0.0;
  float a = 0.52;
  const mat2 rotXZ = mat2(0.80, -0.60, 0.60, 0.80);
  for(int i = 0; i < 4; ++i) {
    v += a * wfNoise3(p);
    p.xz = rotXZ * p.xz * 2.06 + vec2(11.3, 19.7);
    p.y  = p.y * 2.03 + 7.1;
    a *= 0.48;
    }
  return v / 0.99;
  }

// Ridged 3-octave 3D turbulence: crisp energetic water filaments & tumbling liquid streaks (no soft Gaussian blur).
float wfRidged3(vec3 p) {
  float v = 0.0;
  float a = 0.56;
  const mat2 rotXZ = mat2(0.80, -0.60, 0.60, 0.80);
  for(int i = 0; i < 3; ++i) {
    const float n = 1.0 - abs(wfNoise3(p) * 2.0 - 1.0);
    v += a * (n * n);
    p.xz = rotXZ * p.xz * 2.12 + vec2(7.7, -13.1);
    p.y  = p.y * 2.04 + 5.3;
    a *= 0.46;
    }
  return v / 0.935;
  }

// Fast 3D inverted cellular foam heads (cauliflower tumbling water crests — bright frothy clumps, zero polka dots).
float wfClump3(vec3 p) {
  const vec3 n = floor(p);
  const vec3 f = fract(p);
  float md = 4.0;
  for(int k = -1; k <= 1; ++k) {
    for(int j = -1; j <= 1; ++j) {
      for(int i = -1; i <= 1; ++i) {
        const vec3 g = vec3(float(i), float(j), float(k));
        const vec3 o = wfHash33(n + g);
        const vec3 r = g + (0.15 + 0.70 * o) - f;
        md = min(md, dot(r, r));
        }
      }
    }
  return clamp(1.0 - sqrt(md) * 0.92, 0.0, 1.0);
  }

// 4-scale turbulent falling water field in world meters (pM = worldPos * 0.01).
// Returns vec4(macroBillow, detailRelief, foamDensity, edgeErosion).
vec4 wfEvalCurtainField(vec3 pM, float t, float lipMask, float detailAa) {
  // 1. Macro tumbling water surges (~1.25 m wide, ~3.8 m tall, falling at ~3.2 m/s).
  const vec3  pMacro  = vec3(pM.x * 0.78, pM.y * 0.25 + t * 1.65, pM.z * 0.78);
  const float macroA  = wfFbm3(pMacro);
  const float macroB  = wfFbm3(vec3(pM.x * 1.15, pM.y * 0.34 + t * 2.65, pM.z * 1.15) + vec3(4.3, 0.0, -6.7));
  // Gravity-skewed domain warp bends falling parcels into arched plunging heads with trailing tails.
  const vec3  warpVec = vec3((macroA - 0.5) * 0.95, (macroA - 0.5) * 0.22, (macroB - 0.5) * 0.95);

  // 2. Cauliflower plunging foam crests (~0.70 m wide, ~2.2 m stretched downward) + ridged filaments (~0.42 m).
  const vec3  pClump  = vec3(pM.x * 1.35, pM.y * 0.42 + t * 3.15, pM.z * 1.35) + warpVec * 0.65;
  const float clumps  = pow(wfClump3(pClump), 1.45);
  const vec3  pRidgeA = vec3(pM.x * 2.15, pM.y * 0.48 + t * 4.55, pM.z * 2.15) + warpVec * 0.50 + vec3(9.1, 0.0, -3.7);
  const float ridgeA  = wfRidged3(pRidgeA);

  // 3. Dual-phase flow-advected fine vertical liquid streaks & sparkling veins (~10-18 cm wide, AA-faded).
  float fine = ridgeA;
  if(detailAa > 0.01) {
    const float ph0 = fract(t * 0.72);
    const float ph1 = fract(t * 0.72 + 0.5);
    const float pw  = abs(2.0 * ph0 - 1.0);
    const vec3  fBase = vec3(pM.x * 4.40, pM.y * 0.78, pM.z * 4.40) - warpVec * 0.45;
    const float f0    = wfRidged3(fBase + vec3(0.0, ph0 * 4.8 + t * 2.6, 0.0) + warpVec * (ph0 * 0.85));
    const float f1    = wfRidged3(fBase + vec3(13.2, ph1 * 4.8 + t * 2.6, -7.4) + warpVec * (ph1 * 0.85));
    const float fineAdv = mix(f0, f1, pw);
    fine = mix(ridgeA, fineAdv, detailAa);
    }

  // Sculptural billow height (for 3D sunlit top / blue-shaded underside volume) + crisp liquid ripple relief.
  const float macroBillow  = macroA * 0.48 + macroB * 0.24 + clumps * 0.28;
  const float detailRelief = ridgeA * 0.55 + fine * 0.45;

  // High-contrast crisp whitewater erosion: sharp frothy tongues & streaming filaments separated by deep turquoise channels.
  const float rawEnergy = macroA * 0.26 + clumps * 0.30 + ridgeA * 0.26 + fine * 0.18;
  float foam = smoothstep(0.30, 0.64, rawEnergy);
  // Extra crisp bright highlight threads along fast ridged crests.
  foam = clamp(max(foam, smoothstep(0.56, 0.84, ridgeA * 0.65 + fine * 0.35) * 0.96), 0.0, 1.0);
  // Thick churning whitewater roller across the top cliff crest (lipMask).
  const float crestChurn = smoothstep(0.22, 0.58, clumps * 0.55 + ridgeA * 0.45);
  foam = clamp(max(foam, lipMask * crestChurn * 0.98), 0.0, 1.0);

  // Ragged high-contrast edge breakup signal.
  const float edgeErosion = clumps * 0.50 + ridgeA * 0.30 + macroA * 0.20;
  return vec4(macroBillow, detailRelief, foam, edgeErosion);
  }

// Physical PBR turbulent falling waterfall curtain (BK_WATERFALL).
vec4 evalWaterfallCurtain(vec4 texSample, vec3 worldPos, vec3 rawNormal, vec2 rawUv,
                          float shadow, vec4 fog, out float outReact) {
  const float t = float(scene.tickCount32 % 3600000u) * 0.001;

  vec3 geomN = normalize(rawNormal);
  const vec3  toCam   = scene.camPos - worldPos;
  const float camDist = length(toCam);
  const vec3  view    = toCam / max(camDist, 1e-4);
  if(dot(geomN, view) < 0.0)
    geomN = -geomN;

  // Local tangent frame ONLY for normal perturbation & billow slopes (never dotted with absolute worldPos!).
  const vec2  hN   = geomN.xz;
  const float hLen = length(hN);
  const vec3  T    = (hLen > 0.05) ? normalize(vec3(-hN.y, 0.0, hN.x)) : vec3(1.0, 0.0, 0.0);
  const vec3  B    = normalize(cross(geomN, T));

  const vec3  pM       = worldPos * 0.01;
  const vec3  dpdx     = dFdx(worldPos), dpdy = dFdy(worldPos);
  const float minLenCm = max(length(dpdx), length(dpdy));
  const float detailAa = 1.0 - smoothstep(4.0, 28.0, minLenCm);
  const float lipMask  = smoothstep(0.28, 0.78, abs(geomN.y));

  // Evaluate 4-scale turbulent field + dual-scale normal (broad 3D billows + crisp fine liquid ripples).
  const vec4  fC   = wfEvalCurtainField(pM, t, lipMask, detailAa);
  const float epsM = 0.22;
  const vec4  fT   = wfEvalCurtainField(pM + T * epsM, t, lipMask, 0.0);
  const vec4  fB   = wfEvalCurtainField(pM + B * epsM, t, lipMask, 0.0);
  float dT = (fT.x - fC.x) / epsM;
  float dB = (fB.x - fC.x) / epsM;

  // High-frequency liquid ripple slope for sparkling sunlit highlights in close-ups.
  if(detailAa > 0.05) {
    const float epsF = 0.07;
    const float dFT  = (wfEvalCurtainField(pM + T * epsF, t, lipMask, detailAa).y - fC.y) / epsF;
    const float dFB  = (wfEvalCurtainField(pM + B * epsF, t, lipMask, detailAa).y - fC.y) / epsF;
    dT += dFT * (0.28 * detailAa);
    dB += dFB * (0.22 * detailAa);
    }

  const vec3 flowN = normalize(geomN - T * (dT * 0.42) - B * (dB * 0.30));

  // Soft optical depth fade against rocks / cliff walls behind the waterfall.
  const vec2  screenUv = gl_FragCoord.xy * scene.screenResInv;
  const float ownZ     = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgRawD   = texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r;
  const float bgZ      = linearDepth(bgRawD, scene.clipInfo);
  const float thickCm  = max(bgZ - ownZ, 0.0);
  const float rockFade = smoothstep(0.0, 20.0, thickCm);

  // Organic ragged lateral silhouette breakup (erodes straight 2002 trapezoid borders into tumbling wisps).
  const float uClamped = clamp(rawUv.x, 0.0, 1.0);
  const float uEdge    = min(uClamped, 1.0 - uClamped);
  const float ragged   = (fC.w - 0.5) * 0.26;
  const float edgeMask = smoothstep(0.02, 0.22, uEdge + ragged);
  const float coreMask = smoothstep(0.08, 0.32, uEdge + ragged * 0.65);

  const float foam = fC.z;

  // Clean screen-space refraction of dark wet rock primarily along the thinner ragged side curtains.
  const vec3  nView   = (scene.viewProject * vec4(flowN - geomN, 0.0)).xyz;
  const float refrAmt = 0.026 * smoothstep(0.0, 50.0, thickCm) * (1.0 - foam * 0.65) * edgeMask;
  vec2  refrUv = clamp(screenUv + nView.xy * refrAmt, vec2(0.002), vec2(0.998));
  const float refrZ = linearDepth(textureLod(gbufferDepth, refrUv, 0).r, scene.clipInfo);
  if(refrZ < ownZ)
    refrUv = screenUv;
  const vec3 bgColor = textureLod(sceneColor, refrUv, 0).rgb;

  // Deep alpine emerald-teal absorption over refracted cliff (masks flat 2002 cliff polygons cleanly).
  const vec3 waterTransmit = mix(vec3(0.24, 0.46, 0.52), vec3(0.58, 0.74, 0.78), clamp(1.0 - thickCm * 0.006, 0.0, 1.0));
  const vec3 refracted     = bgColor * waterTransmit;

  // Smooth lighting across Gothic's coarse facets + real 3D billow self-shadowing (sunlit crests vs cool undersides).
  const float softShadow = mix(0.48, 1.0, shadow);
  const float sunElev    = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const vec3  smoothN    = normalize(mix(geomN, vec3(geomN.x * 0.7, 0.55, geomN.z * 0.7), 0.45));
  const float ndlWrap    = clamp((dot(smoothN, scene.sunDir) + 0.62) / 1.62, 0.0, 1.0);
  const float billowTop  = clamp(fC.x * 0.75 + clamp(dB * 0.30, -0.35, 0.35) + 0.12, 0.0, 1.0);
  const vec3  billowTint = mix(vec3(0.72, 0.84, 0.90), vec3(1.12, 1.11, 1.08), billowTop);

  const vec3  sunDiff    = scene.sunColor * ndlWrap * softShadow * Fd_Lambert;
  const vec3  nightAmb   = scene.ambient * 0.85 + NightAmbient * 0.075;
  const vec3  dayAmb     = scene.ambient * 1.28 + NightAmbient * 0.08;
  const vec3  ambDiff    = mix(nightAmb, dayAmb, sunElev);

  // Creamy glacier-white aerated foam crests over rich alpine glacial blue-teal water channels.
  const vec3 foamAlbedo = vec3(0.95, 0.98, 1.00);
  const vec3 waterBody  = vec3(0.18, 0.40, 0.48);
  const vec3 litBody    = mix(waterBody, foamAlbedo, foam) * billowTint * (sunDiff + ambDiff) * scene.exposure;

  // Backlit subsurface scattering glow through aerated water sheets & thin crests.
  const float backDot = pow(clamp(dot(-view, scene.sunDir), 0.0, 1.0), 2.5);
  const float sssW    = (backDot * 0.70 + 0.25 * (1.0 - coreMask)) * (0.45 + 0.55 * (1.0 - foam * 0.4)) * softShadow * sunElev;
  const vec3  sssGlow = vec3(0.24, 0.54, 0.60) * scene.sunColor * scene.exposure * (sssW * 0.62);

  // Crisp sparkling wet GGX specular highlights on liquid filaments + Fresnel sky sheen.
  const float rough    = mix(0.09, 0.46, foam);
  const vec3  spec     = materialSpecular(flowN, view, scene.sunDir, vec3(0.030), rough);
  const float specNdl  = max(dot(flowN, scene.sunDir), 0.0);
  const vec3  sunGlint = spec * scene.sunColor * specNdl * softShadow * scene.exposure * 0.95;
  const float fres     = fresnel(view, flowN, IorWater);
  const vec3  skyRefl  = mix(nightAmb * 0.9, dayAmb * 1.50, sunElev) * scene.exposure * (fres * (1.0 - foam * 0.55) * 0.55);

  // Dense churning whitewater core (hides ugly 2002 cliff shards) thinning into translucent refracted side curtains.
  const float baseDensity    = mix(0.32, 0.72, coreMask);
  const float curtainDensity = clamp(mix(baseDensity, 0.98, foam) + lipMask * 0.18, 0.0, 0.99);
  vec3 finalRgb = mix(refracted, litBody, curtainDensity) + sssGlow + sunGlint + skyRefl;

  finalRgb = finalRgb * fog.a + fog.rgb;
  const float alpha = clamp(edgeMask * rockFade * mix(0.68, 0.99, foam), 0.0, 0.99);
  outReact = clamp(0.50 + 0.30 * foam, 0.0, 0.82);
  return vec4(max(finalRgb, vec3(0.0)), alpha);
  }

// Churning plunge-pool splash collar (OWODWFALL_HITSURFACE_A0) & rock splash decals (OWODWFALL_STONE_A0).
// Crisp cellular 3D froth with analytical border feathering (zero 1-bit TGA dots, zero polygon seams).
vec4 evalWaterfallFoam(vec4 texSample, vec3 worldPos, vec3 rawNormal, vec2 rawUv,
                       float shadow, vec4 fog, bool isDecal, out float outReact) {
  const float t = float(scene.tickCount32 % 3600000u) * 0.001;

  vec3 geomN = normalize(rawNormal);
  const vec3  toCam   = scene.camPos - worldPos;
  const float camDist = length(toCam);
  const vec3  view    = toCam / max(camDist, 1e-4);
  if(dot(geomN, view) < 0.0)
    geomN = -geomN;

  // Soft depth fade against rocks / cliff walls.
  const float ownZ    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgZ     = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float thickCm = max(bgZ - ownZ, 0.0);
  const float depthFade = smoothstep(0.0, isDecal ? 44.0 : 28.0, thickCm);

  // Upward-churning cellular + fBm 3D froth (sculptural cauliflower spray puffs).
  const vec3  pM      = worldPos * 0.01;
  const float billowA = wfFbm3(vec3(pM.x * 1.15, pM.y * 1.25 - t * 2.15, pM.z * 1.15));
  const float clumps  = pow(wfClump3(vec3(pM.x * 2.10, pM.y * 2.00 - t * 3.10, pM.z * 2.10) + vec3(billowA * 0.7)), 1.35);
  const float froth   = clamp(billowA * 0.45 + clumps * 0.55, 0.0, 1.0);

  // Seamless edge feathering:
  //   - OWODWFALL_STONE_A0 (decal): crisp cellular spray puff modulated by texSample.a.
  //   - OWODWFALL_HITSURFACE_A0: analytical feathering (warp damped to 0 at V<=0.58 and V>=0.94 -> zero 1-bit dots).
  float mask = 1.0;
  if(isDecal) {
    const vec2  dc    = rawUv * 2.0 - vec2(1.0);
    const float rWarp = length(dc) + (billowA - 0.5) * 0.42;
    mask = (1.0 - smoothstep(0.14, 0.86, rWarp)) * smoothstep(0.04, 0.50, texSample.a);
    } else {
    const float uEdge    = min(clamp(rawUv.x, 0.0, 1.0), 1.0 - clamp(rawUv.x, 0.0, 1.0));
    const float uWarp    = (billowA - 0.5) * 0.14 * smoothstep(0.02, 0.14, uEdge);
    const float uFade    = smoothstep(0.04, 0.24, uEdge + uWarp);
    const float vSafe    = smoothstep(0.58, 0.72, rawUv.y) * (1.0 - smoothstep(0.84, 0.94, rawUv.y));
    const float topFade  = smoothstep(0.62, 0.82, rawUv.y + (clumps - 0.5) * 0.14 * vSafe);
    const float botFade  = 1.0 - smoothstep(0.84, 0.94, rawUv.y - (billowA - 0.5) * 0.08 * vSafe);
    mask = uFade * topFade * botFade;
    }

  const float density = smoothstep(0.28, 0.70, froth * 0.78 + mask * 0.34) * mask;
  const float alpha   = clamp(density * depthFade * (isDecal ? 0.58 : 0.54), 0.0, 0.62);
  if(alpha <= 0.002)
    discard;

  // Physical lighting with 3D billow volume shading (warm sunlit tops, cool turquoise undersides).
  const float softShadow = mix(0.45, 1.0, shadow);
  const float sunElev    = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const vec3  foamN      = normalize(mix(vec3(0.0, 1.0, 0.0), geomN, 0.32));
  const float ndl        = clamp((dot(foamN, scene.sunDir) + 0.52) / 1.52, 0.0, 1.0);
  const vec3  sunLit     = scene.sunColor * ndl * softShadow * Fd_Lambert;
  const vec3  nightAmb   = scene.ambient * 0.85 + NightAmbient * 0.075;
  const vec3  dayAmb     = scene.ambient * 1.28 + NightAmbient * 0.08;
  const vec3  ambLit     = mix(nightAmb, dayAmb, sunElev);
  const float backDot    = pow(clamp(dot(-view, scene.sunDir), 0.0, 1.0), 2.5) * softShadow * sunElev;
  const vec3  sss        = vec3(0.22, 0.38, 0.42) * scene.sunColor * (backDot * 0.45);
  const vec3  shade      = mix(vec3(0.78, 0.87, 0.92), vec3(1.10, 1.10, 1.08), clumps);
  vec3 color = (vec3(0.94, 0.97, 0.99) * shade * (sunLit + ambLit) + sss) * scene.exposure;

  color = color * fog.a + fog.rgb;
  outReact = clamp(0.40 + 0.30 * density, 0.0, 0.72);
  return vec4(max(color, vec3(0.0)), alpha);
  }

#endif
