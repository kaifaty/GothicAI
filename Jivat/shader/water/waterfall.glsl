#ifndef WATERFALL_GLSL
#define WATERFALL_GLSL

#include "scene.glsl"
#include "common.glsl"
#include "lighting/material_brdf.glsl"

// Physics-first 3D volumetric parallax waterfall curtain & lacy rock-splash foam (v3).
// Key principles (reports/render-features/2026-12-02-waterfalls/README.md):
//   1. True free-fall gravity kinematics from basin crest (topY) to plunge base (baseY):
//      slow glassy refractive sheet at the lip -> accelerating stretched turbulent filaments below.
//   2. 4-step 3D interior parallax raymarch (1.45 m physical volume thickness) with front-to-back
//      Beer-Lambert transmittance & real volumetric self-shadowing between outer plumes and deep core.
//   3. 1024x1024 GPU-precomputed curl-advected fluid & lacy spider-web foam maps + RNM normals
//      (centimeter-scale crispness, zero airbrush softness, faster than inline 3D Worley loops).
//   4. Honest colorless optics of falling water in air: ZERO painted cyan-teal albedo — clear
//      liquid shows refracted dark wet rock + sharp Fresnel sky sheen + GGX sun sparkles; aerated
//      whitewater is neutral-white Mie scattering shaded strictly by sun, VSM shadow & sky.

// Reoriented Normal Mapping (RNM) blends two tangent-space normals without flattening micro-relief.
vec3 wfBlendRnm(vec3 n1, vec3 n2) {
  const vec3 t = n1 + vec3(0.0, 0.0, 1.0);
  const vec3 u = n2 * vec3(-1.0, -1.0, 1.0);
  return normalize(t * dot(t, u) - u * t.z);
  }

// Query nearest waterfall basin height info from scene.waterfallPlunge/Dir (dInfo.y = topY cm).
void wfQueryKinematics(vec3 worldPos, out float fallDistM, out float fallFrac, out float plungeProx) {
  fallDistM  = 6.0;
  fallFrac   = 0.45;
  plungeProx = 0.0;
  float bestD2 = 1e20;
  for(int i = 0; i < 4; ++i) {
    const vec4 p = scene.waterfallPlunge[i];
    if(p.w <= 1.0)
      break;
    const vec2 dXZ = worldPos.xz - p.xz;
    const float d2 = dot(dXZ, dXZ);
    if(d2 < bestD2) {
      bestD2 = d2;
      const float baseY = p.y;
      const float topY  = max(scene.waterfallPlungeDir[i].y, baseY + 250.0);
      const float hM    = max((topY - baseY) * 0.01, 2.0);
      fallDistM  = clamp((topY - worldPos.y) * 0.01, 0.0, 45.0);
      fallFrac   = clamp(fallDistM / hM, 0.0, 1.0);
      plungeProx = 1.0 - smoothstep(0.0, 2.4, max((worldPos.y - baseY) * 0.01, 0.0));
      }
    }
  }

// Exact integrated free-fall travel time tau(h) = (sqrt(v0^2 + 2*g*h) - v0) / g.
// Using flowV = tau(h) - t guarantees ZERO time-phase explosion (d/dt = -1 everywhere!)
// while accelerating water physically under gravity and stretching features downward naturally!
float wfFallTime(float fallDistM) {
  const float v0 = 2.4;
  const float g  = 4.6;
  return (sqrt(v0 * v0 + 2.0 * g * max(fallDistM, 0.0)) - v0) / g;
  }

// Sample a single depth slice inside the 3D waterfall volume using 1024x1024 precomputed curl-fluid & foam maps.
// Returns vec4(aeratedFoam, liquidFilament, normalX, normalY).
vec4 wfSampleSlice(vec2 uvWorldM, float fallDistM, float t, float sliceIdx, float breakup) {
  // Exact gravity-integrated vertical flow coordinate: accelerates & stretches cleanly with zero horizontal banding!
  const float tau   = wfFallTime(fallDistM);
  const float shear = mix(1.12, 0.76, sliceIdx * 0.333);
  // Note: tau grows downward (as fallDistM increases), so (tau - t * shear) advects features DOWNWARD!
  const float flowA = (tau * 0.55 - t * 0.55 * shear);
  const float flowB = (tau * 0.92 - t * 0.92 * shear);

  // Per-slice spatial decorrelation so depth layers never stack identically.
  const vec2 slOff = vec2(sliceIdx * 0.317, sliceIdx * 0.543);

  // Large-scale surging water billows (~4.8 m) so tons of heavy water pulse downward instead of a flat thin sheet!
  const vec2 uvSurge = vec2(uvWorldM.x * 0.11, flowA * 0.56) + slOff * 0.65;
  const vec4 sSurge  = texture(waterfallFluidTex, uvSurge);
  const vec2 nSurge  = sSurge.ba * 2.0 - vec2(1.0);

  // Bold surging water chutes & plumes (~3.0 m horizontal tile -> zero sand-grain aliasing at 20-40 m!).
  const vec2 uvA = vec2(uvWorldM.x * 0.20, flowA) + slOff + nSurge * 0.04;
  const vec4 sA  = texture(waterfallFluidTex, uvA);

  // Secondary shearing filaments warped organically by primary normal.
  const vec2 nA  = sA.ba * 2.0 - vec2(1.0);
  const vec2 uvB = vec2(uvWorldM.x * 0.38, flowB) + slOff * 1.7 + vec2(0.41, 0.19) + nA * 0.05;
  const vec4 sB  = texture(waterfallFluidTex, uvB);
  const vec2 nB  = sB.ba * 2.0 - vec2(1.0);

  // Crisp lacy foam webbing inside breaking whitewater tongues.
  const vec2 uvF = vec2(uvWorldM.x * 0.30, flowA * 1.15) + slOff * 0.9 + nA * 0.035;
  const vec4 sF  = texture(waterfallFoamTex, uvF);

  const vec3 nMacro = wfBlendRnm(normalize(vec3(nSurge * 1.15, 1.0)), normalize(vec3(nA * 0.95, 1.0)));
  const vec3 nComb  = wfBlendRnm(nMacro, normalize(vec3(nB * 0.72, 1.0)));

  const float filament = clamp(sA.r * 0.48 + sB.r * 0.34 + sSurge.r * 0.18, 0.0, 1.0);
  // Heavy pulsating whitewater surges separated by deep glossy dark-water troughs!
  const float rawAer   = sSurge.g * 0.32 + sA.g * 0.34 + sB.g * 0.18 + sF.g * 0.16;
  const float foamLo   = mix(0.46, 0.26, breakup);
  const float foamHi   = mix(0.84, 0.68, breakup);
  const float foam     = smoothstep(foamLo, foamHi, rawAer + filament * 0.18);
  return vec4(foam, filament, nComb.x, nComb.y);
  }

// Physical 3D volumetric parallax falling waterfall curtain (BK_WATERFALL).
vec4 evalWaterfallCurtain(vec4 texSample, vec3 worldPos, vec3 rawNormal, vec2 rawUv,
                          float shadow, vec4 fog, out float outReact) {
  const float t = float(scene.tickCount32 % 3600000u) * 0.001;

  vec3 geomN = normalize(rawNormal);
  const vec3  toCam   = scene.camPos - worldPos;
  const float camDist = length(toCam);
  const vec3  view    = toCam / max(camDist, 1e-4);
  if(dot(geomN, view) < 0.0)
    geomN = -geomN;

  // Orthonormal tangent frame: T across horizontal stream width, B upward along the cascade slope.
  const vec2  hN   = geomN.xz;
  const float hLen = length(hN);
  const vec3  T    = (hLen > 0.05) ? normalize(vec3(-hN.y, 0.0, hN.x)) : vec3(1.0, 0.0, 0.0);
  const vec3  B    = normalize(cross(geomN, T));

  // World-space stream coordinates (continuous across polygons — zero UV seams & zero normal-tangent distortion!).
  // Use continuous cylindrical-planar projection from worldPos.xz/y with stable stream lateral coord.
  const vec3  pM     = worldPos * 0.01;
  const float uClamped = clamp(rawUv.x, 0.0, 1.0);
  const float uEdge    = min(uClamped, 1.0 - uClamped);

  // Query exact free-fall kinematics from basin crest to plunge waterline.
  float fallDistM, fallFrac, plungeProx;
  wfQueryKinematics(worldPos, fallDistM, fallFrac, plungeProx);
  const float lipMask  = smoothstep(0.32, 0.80, abs(geomN.y));
  // Smooth glassy sheet at top lip -> aerodynamic Rayleigh-Taylor breakup into tumbling whitewater below.
  const float breakup  = clamp(smoothstep(0.02, 0.48, fallFrac) + lipMask * 0.28 + plungeProx * 0.35, 0.0, 1.0);

  // Continuous world-space lateral & vertical coordinates in meters relative to nearest basin (zero polygon seams!).
  vec3 basinOrigin = vec3(0.0);
  float bestD2 = 1e20;
  for(int i = 0; i < 4; ++i) {
    const vec4 p = scene.waterfallPlunge[i];
    if(p.w <= 1.0)
      break;
    const vec2 d = worldPos.xz - p.xz;
    const float d2 = dot(d, d);
    if(d2 < bestD2) {
      bestD2 = d2;
      basinOrigin = p.xyz;
      }
    }
  const vec3  relM      = (worldPos - basinOrigin) * 0.01;
  // Basin-stable horizontal tangent from basin outDir (constant per waterfall -> ZERO polygon seam kinks!).
  vec3 stableOut = vec3(geomN.x, 0.0, geomN.z);
  for(int i = 0; i < 4; ++i) {
    const vec4 p = scene.waterfallPlunge[i];
    if(p.w <= 1.0)
      break;
    const vec2 d = worldPos.xz - p.xz;
    if(abs(dot(d, d) - bestD2) < 1.0) {
      stableOut = vec3(scene.waterfallPlungeDir[i].x, 0.0, scene.waterfallPlungeDir[i].z);
      break;
      }
    }
  const float soLen   = length(stableOut.xz);
  const vec3  sOut = (soLen > 0.05) ? normalize(vec3(stableOut.x, 0.0, stableOut.z)) : vec3(0.0, 0.0, 1.0);
  // Use continuous mesh cross-stream U coordinate (rawUv.x * 4.5 m) so curved half-cylinder chutes
  // (like Xardas right stream) NEVER smear horizontally along a fixed planar projection!
  const vec2  uvBaseM = vec2(rawUv.x * 4.5, relM.y);

  // Soft depth thickness behind the waterfall surface against opaque rock geometry.
  const vec2  screenUv = gl_FragCoord.xy * scene.screenResInv;
  const float ownZ     = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgRawD   = texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r;
  const float bgZ      = linearDepth(bgRawD, scene.clipInfo);
  const float thickCm  = max(bgZ - ownZ, 0.0);
  const float rockFade = smoothstep(0.0, 18.0, thickCm);

  // 4-step 3D Volumetric Interior Parallax Raymarch through 1.45 m real waterfall thickness!
  const float vTan  = dot(-view, T);
  const float vUp   = -view.y;
  const float vInto = max(abs(dot(view, geomN)), 0.38);
  const vec2  pStep = vec2(vTan / vInto, vUp / vInto);
  const float maxVolM = min(1.45, max(thickCm * 0.01, 0.25));

  float accFoamLit  = 0.0; // front-to-back sunlit volumetric whitewater scatter (with self-shadowing!)
  float accFoamAmb  = 0.0; // front-to-back ambient volumetric whitewater scatter
  float accFoamMass = 0.0; // total whitewater optical opacity [0..1]
  float accFilMass  = 0.0; // liquid filament coverage for edge erosion & spec
  float T_trans     = 1.0; // remaining optical transmittance through the waterfall volume
  vec3  accNorm     = vec3(0.0, 0.0, 1.0);
  float accNormW    = 0.001;
  float edgeBreak   = 0.0;

  const float coreMass = smoothstep(0.05, 0.28, uEdge) * smoothstep(0.02, 0.24, fallFrac);
  const float sliceDepths[4] = float[4](0.00, 0.28, 0.62, 1.00);
  for(int k = 0; k < 4; ++k) {
    const float dM   = sliceDepths[k] * maxVolM;
    const vec2  uvK  = uvBaseM + pStep * dM;
    const float fallK = max(fallDistM - pStep.y * dM, 0.0);
    const vec4  sl   = wfSampleSlice(uvK, fallK, t, float(k), breakup);
    const float fK   = sl.x;
    const float filK = sl.y;

    if(k == 0)
      edgeBreak = fK * 0.55 + filK * 0.45;

    // High-contrast sculptural whitewater surges over dense deep water (ZERO milky washout!).
    // Foam opacity stays strictly driven by real aerated surges fK so deep troughs remain crisp, dark & glossy,
    // while dense bulk water behind them gives true multi-ton weight!
    const float selfShadow = exp(-accFoamMass * 2.05) * mix(1.0, 0.34, float(k) * 0.333);
    const float baseOp     = (k == 0) ? 0.68 : 0.48;
    const float sliceOp    = clamp(fK * baseOp, 0.0, 0.86);
    const float contrib    = T_trans * sliceOp;

    accFoamLit  += contrib * selfShadow;
    accFoamAmb  += contrib * mix(1.0, 0.50, float(k) * 0.333);
    accFoamMass += contrib;
    accFilMass   = max(accFilMass, filK * (1.0 - float(k) * 0.18));
    T_trans     *= (1.0 - sliceOp);

    const float nw = (k == 0 ? 1.0 : 0.45) * (0.25 + 0.75 * max(fK, filK));
    accNorm  += vec3(sl.z, sl.w, 1.0) * nw;
    accNormW += nw;
    }

  const vec3 tanN  = normalize(accNorm / accNormW);
  const vec3 flowN = normalize(geomN + T * (tanN.x * 0.78) + B * (tanN.y * 0.66));

  // Organic ragged lateral border breakup (tight enough never to punch holes through multi-strip UV seams!).
  const float ragged   = (edgeBreak - 0.48) * 0.18;
  const float edgeMask = smoothstep(0.005, 0.15, uEdge + ragged);
  const float alpha    = clamp(edgeMask * rockFade * mix(0.86, 1.0, max(accFoamMass, coreMass * 0.85)), 0.0, 1.0);
  if(alpha <= 0.025)
    discard;

  // Clean screen-space optical refraction of the real dark wet cliff behind the waterfall.
  const vec3  nView   = (scene.viewProject * vec4(flowN - geomN, 0.0)).xyz;
  const float refrAmt = 0.038 * smoothstep(0.0, 45.0, thickCm) * (1.0 - accFoamMass * 0.55) * edgeMask;
  vec2  refrUv = clamp(screenUv + nView.xy * refrAmt, vec2(0.002), vec2(0.998));
  const float refrZ = linearDepth(textureLod(gbufferDepth, refrUv, 0).r, scene.clipInfo);
  if(refrZ < ownZ)
    refrUv = screenUv;
  const vec3 bgColor = textureLod(sceneColor, refrUv, 0).rgb;

  // Honest physical Beer-Lambert transmittance + deep bulk water body in thick core troughs:
  // edges stay glassy refractive over wet rock, while the thick core carries dense dark churning water mass
  // underneath crisp bright whitewater billows (no milky flat washout, no painted cyan!).
  const float pathM      = clamp(min(thickCm, 120.0) * 0.01 + coreMass * 0.75, 0.10, 1.65);
  const vec3  clearTrans = exp(-vec3(0.58, 0.34, 0.28) * pathM);

  // Sculpted 3D volumetric lighting: bright sunlit crests on protruding water billows + deep cool shadows
  // under each surge (gives heavy physical mass!) while softening sharp rock VSM shadow triangles inside thick foam.
  const float softShadow = mix(0.42, 1.0, shadow);
  const float sunElev    = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const vec3  smoothN    = normalize(mix(geomN, vec3(sOut.x * 0.72, 0.48, sOut.z * 0.72), 0.45));
  const float ndlBase    = clamp((dot(smoothN, scene.sunDir) + 0.50) / 1.50, 0.0, 1.0);
  const float ndlBillow  = clamp((dot(flowN,   scene.sunDir) + 0.30) / 1.30, 0.0, 1.0);
  const float ndlWrap    = mix(ndlBase, ndlBillow, 0.62);
  const float crestRel   = clamp(0.52 + tanN.y * 0.56 + tanN.x * 0.24, 0.14, 1.26);
  const vec3  massShade  = mix(vec3(0.60, 0.65, 0.71), vec3(1.15, 1.14, 1.11), crestRel);

  const vec3  nightAmb   = scene.ambient * 0.80 + NightAmbient * 0.068;
  const vec3  dayAmb     = scene.ambient * 1.18 + NightAmbient * 0.06;
  const vec3  ambBase    = mix(nightAmb, dayAmb, sunElev);

  // Deep internal bulk-water scatter inside dark troughs between whitewater surges (gives solid 3D weight!).
  const vec3  bulkScatter = vec3(0.18, 0.22, 0.25) * (ambBase + scene.sunColor * ndlWrap * softShadow * Fd_Lambert * 0.42)
                          * scene.exposure * (1.0 - clearTrans);

  // Neutral-white aerated Mie scattering with heavy 3D surge relief & front-to-back self-shadowing.
  const vec3  foamAlbedo = vec3(0.95, 0.97, 0.99) * massShade;
  const vec3  foamSun    = scene.sunColor * ndlWrap * softShadow * Fd_Lambert * accFoamLit * 1.18;
  const vec3  foamAmb    = ambBase * accFoamAmb * 1.06;
  const vec3  foamColor  = foamAlbedo * (foamSun + foamAmb) * scene.exposure;

  // Subtle backlit forward-scattering glow when looking toward the sun through thin falling spray.
  const float backDot = pow(clamp(dot(-view, scene.sunDir), 0.0, 1.0), 3.0);
  const vec3  sssGlow = vec3(0.75, 0.88, 0.92) * scene.sunColor * scene.exposure
                      * (backDot * 0.42 * (1.0 - accFoamMass * 0.35) * softShadow * sunElev);

  // Pin-sharp wet liquid GGX sun sparkles (roughness 0.04 on glassy streams -> 0.40 on aerated foam) + Fresnel sky sheen.
  const float rough    = mix(0.045, 0.40, clamp(accFoamMass, 0.0, 1.0));
  const vec3  spec     = materialSpecular(flowN, view, scene.sunDir, vec3(0.024), rough);
  const float specNdl  = max(dot(flowN, scene.sunDir), 0.0);
  const vec3  sunGlint = spec * scene.sunColor * specNdl * softShadow * sunElev * scene.exposure * 1.25;

  const float fres     = fresnel(view, flowN, IorWater);
  const vec3  skyRefl  = mix(nightAmb * 0.85, dayAmb * 1.65, sunElev) * scene.exposure
                       * (fres * (1.0 - accFoamMass * 0.65) * 0.72);

  // True physical composite: sceneColor is stashed post-fog in Renderer::draw, so preserve its existing fog
  // through the Beer-Lambert transmittance and apply foreground distance fog only to the waterfall medium & lighting.
  const vec3 bgTrans  = clearTrans * T_trans;
  const vec3 wfMedium = bulkScatter * coreMass * T_trans + foamColor + sssGlow + sunGlint + skyRefl;
  vec3 finalRgb = bgColor * bgTrans + wfMedium * fog.a + fog.rgb * (vec3(1.0) - bgTrans);

  outReact = clamp(0.55 + 0.30 * accFoamMass, 0.0, 0.86);
  return vec4(max(finalRgb, vec3(0.0)), alpha);
  }

// Churning plunge-pool splash collar (OWODWFALL_HITSURFACE_A0) & rock splash decals (OWODWFALL_STONE_A0).
// Samples 1024x1024 GPU-generated lacy bubble-web foam map + neutral physical lighting (zero cyan tint).
vec4 evalWaterfallFoam(vec4 texSample, vec3 worldPos, vec3 rawNormal, vec2 rawUv,
                       float shadow, vec4 fog, bool isDecal, out float outReact) {
  const float t = float(scene.tickCount32 % 3600000u) * 0.001;

  vec3 geomN = normalize(rawNormal);
  const vec3  toCam   = scene.camPos - worldPos;
  const float camDist = length(toCam);
  const vec3  view    = toCam / max(camDist, 1e-4);
  if(dot(geomN, view) < 0.0)
    geomN = -geomN;

  const float ownZ      = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgZ       = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float thickCm   = max(bgZ - ownZ, 0.0);
  const float depthFade = smoothstep(0.0, isDecal ? 44.0 : 28.0, thickCm);

  // Crisp 1024^2 lacy foam & fluid splash texture (two scrolling layers with dual-phase breakup).
  const vec3  pM   = worldPos * 0.01;
  const vec2  uv0  = vec2((pM.x + pM.z) * 0.36, pM.y * 0.42 - t * 0.55);
  const vec2  uv1  = vec2((pM.x - pM.z) * 0.48, pM.y * 0.52 - t * 0.85) + vec2(0.37, 0.19);
  const vec4  fA   = texture(waterfallFoamTex,  uv0);
  const vec4  fB   = texture(waterfallFluidTex, uv1);
  const float froth = clamp(fA.g * 0.48 + fA.r * 0.24 + fB.g * 0.28, 0.0, 1.0);

  float mask = 1.0;
  if(isDecal) {
    const vec2  dc    = rawUv * 2.0 - vec2(1.0);
    const float rWarp = length(dc) + (fB.r - 0.5) * 0.40;
    mask = (1.0 - smoothstep(0.14, 0.86, rWarp)) * smoothstep(0.04, 0.50, texSample.a);
    } else {
    const float uEdge   = min(clamp(rawUv.x, 0.0, 1.0), 1.0 - clamp(rawUv.x, 0.0, 1.0));
    const float uWarp   = (fB.r - 0.5) * 0.14 * smoothstep(0.02, 0.14, uEdge);
    const float uFade   = smoothstep(0.04, 0.24, uEdge + uWarp);
    const float vSafe   = smoothstep(0.58, 0.72, rawUv.y) * (1.0 - smoothstep(0.84, 0.94, rawUv.y));
    const float topFade = smoothstep(0.62, 0.82, rawUv.y + (fA.g - 0.5) * 0.14 * vSafe);
    const float botFade = 1.0 - smoothstep(0.84, 0.94, rawUv.y - (fB.r - 0.5) * 0.08 * vSafe);
    mask = uFade * topFade * botFade;
    }

  const float density = smoothstep(0.24, 0.68, froth * 0.82 + mask * 0.28) * mask;
  const float alpha   = clamp(density * depthFade * (isDecal ? 0.52 : 0.42), 0.0, 0.52);
  if(alpha <= 0.002)
    discard;

  // Neutral physical lighting with 3D foam micro-relief normal (ZERO baby-blue shading).
  const float softShadow = mix(0.35, 1.0, shadow);
  const float sunElev    = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const vec2  n2         = fA.ba * 2.0 - vec2(1.0);
  const vec3  foamN      = normalize(mix(vec3(0.0, 1.0, 0.0), geomN, 0.35) + vec3(n2.x * 0.30, 0.0, n2.y * 0.30));
  const float ndl        = clamp((dot(foamN, scene.sunDir) + 0.48) / 1.48, 0.0, 1.0);
  const vec3  sunLit     = scene.sunColor * ndl * softShadow * Fd_Lambert;
  const vec3  nightAmb   = scene.ambient * 0.80 + NightAmbient * 0.068;
  const vec3  dayAmb     = scene.ambient * 1.18 + NightAmbient * 0.06;
  const vec3  ambLit     = mix(nightAmb, dayAmb, sunElev);
  const float relief     = mix(0.82, 1.08, clamp(0.5 + n2.y * 0.5, 0.0, 1.0));
  vec3 color = vec3(0.93, 0.95, 0.97) * relief * (sunLit + ambLit) * scene.exposure;

  color = color * fog.a + fog.rgb;
  outReact = clamp(0.45 + 0.30 * density, 0.0, 0.75);
  return vec4(max(color, vec3(0.0)), alpha);
  }

#endif
