#ifndef WATER_SHORE_GLSL
#define WATER_SHORE_GLSL

#include "scene.glsl"
#include "common.glsl"

// Procedural shoreline foam, lapping swash waves, soft edge feathering, and energy-conserving
// animated underwater sunlight caustics (Stage 6 / B8; reports/render-features/2026-12-02-water-shoreline/README.md).
// Sin-free hash keeps results deterministic across Metal and Vulkan.

vec2 shoreHash2(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
  }

float shoreHash1(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
  }

float shoreValueNoise(vec2 p) {
  const vec2 i = floor(p);
  const vec2 f = fract(p);
  const vec2 u = f * f * (3.0 - 2.0 * f);
  const float a = shoreHash1(i + vec2(0.0, 0.0));
  const float b = shoreHash1(i + vec2(1.0, 0.0));
  const float c = shoreHash1(i + vec2(0.0, 1.0));
  const float d = shoreHash1(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
  }

float shoreFbm(vec2 p) {
  float v = 0.0;
  float a = 0.55;
  mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
  for(int i = 0; i < 3; ++i) {
    v += a * shoreValueNoise(p);
    p  = rot * p * 2.04 + vec2(17.1, 31.7);
    a *= 0.5;
    }
  return v;
  }

// 3x3 animated Voronoi minimum distance (sharp bright ridges along cell boundaries -> natural caustic/foam web).
float shoreVoronoi(vec2 p, float phase) {
  const vec2 n = floor(p);
  const vec2 f = fract(p);
  float md = 4.0;
  for(int j = -1; j <= 1; ++j) {
    for(int i = -1; i <= 1; ++i) {
      const vec2 g = vec2(float(i), float(j));
      const vec2 o = shoreHash2(n + g);
      const vec2 r = g + (0.5 + 0.42 * sin(phase + 6.2831853 * o)) - f;
      md = min(md, dot(r, r));
      }
    }
  return sqrt(md);
  }

// The colour rays differ by at most 0.027 cells. Share all nine animated
// sites. Even across a cell boundary a site outside this neighbourhood
// is at least 1.05 cells away, beyond saturation at 1 / 1.24.
vec3 causticDistances(vec2 red, vec2 green, vec2 blue, float phase) {
  vec2 cell = floor(green);
  vec2 fr = red-cell, fg = green-cell, fb = blue-cell;
  vec3 md = vec3(1.);
  for(int j=-1;j<=1;++j) {
    for(int i=-1;i<=1;++i) {
      vec2 g = vec2(i,j);
      vec2 site = g + (0.5 + 0.42*sin(phase + 6.2831853*shoreHash2(cell+g)));
      vec2 r = site-fr, m = site-fg, b = site-fb;
      md = min(md,vec3(dot(r,r),dot(m,m),dot(b,b)));
      }
    }
  return md;
  }

// Energy-conserving animated underwater sunlight caustics with subtle R/G/B chromatic dispersion.
// Modulates existing seabed radiance so dark stones stay grounded while sunlit sand/cobbles dance with light.
vec3 applyWaterCaustics(vec3 bedColor, vec3 bedPos, float vertDepthCm, float camDistCm,
                        float minLengthCm, float shadow) {
  const float sunElev = smoothstep(0.05, 0.28, scene.sunDir.y);
  if(shadow <= 0.005 || sunElev <= 0.001 || vertDepthCm <= 2.0 || vertDepthCm >= 1200.0)
    return bedColor;

  const float distFade = 1.0 - smoothstep(2200.0, 5200.0, camDistCm);
  const float aaFade   = 1.0 - smoothstep(6.0, 32.0, minLengthCm);
  const float env      = smoothstep(3.0, 35.0, vertDepthCm) * exp(-vertDepthCm / 240.0) *
                         sunElev * shadow * distFade * aaFade;
  if(env <= 0.005)
    return bedColor;

  const vec2  projXZ = bedPos.xz - scene.sunDir.xz * (vertDepthCm / max(scene.sunDir.y, 0.30));
  const vec2  uvBase = projXZ * 0.0135; // ~74 cm primary caustic cell scale
  const float t      = float(scene.tickCount32 % 3600000u) * 0.001;

  const vec2 sunHoriz = length(scene.sunDir.xz) > 0.01 ? normalize(scene.sunDir.xz) : vec2(1.0, 0.0);
  const vec2 dispDir  = vec2(-sunHoriz.y, sunHoriz.x) * (0.018 * clamp(vertDepthCm * 0.005, 0.0, 1.0));

  vec2 red = uvBase-dispDir, blue = uvBase+dispDir;
  vec2 drift = vec2(t*.20,-t*.14);
  vec3 d1 = causticDistances(red+drift,uvBase+drift,blue+drift,t*1.10);
  vec2 shift = vec2(t*.17,t*.22);
  vec2 bias = vec2(4.7,9.3);
  vec3 d2 = causticDistances(red*1.46-shift+bias,uvBase*1.46-shift+bias,blue*1.46-shift+bias,-t*.90);
  vec3 web = pow(min(sqrt(min(d1,d2))*1.24,vec3(1.)),vec3(4.6));

  const vec3 modFactor = vec3(1.0) + (web - vec3(0.11)) * (0.90 * env);
  return max(bedColor * modFactor, vec3(0.0));
  }

// High-contrast lacy cellular seafoam web (bright bubble rings with real clear-water holes between them).
float shoreFoamLace(vec2 worldXZ, float timeSec, float minLengthCm) {
  const float fineAa  = 1.0 - smoothstep(3.0, 22.0, minLengthCm);
  const vec2  pMacro  = worldXZ * 0.016 + vec2(timeSec * 0.04, -timeSec * 0.03);
  const float macro   = shoreFbm(pMacro);
  if(fineAa <= 0.01)
    return macro;

  // Two counter-drifting Voronoi cellular webs produce crisp bubbly foam rings & tendrils.
  const vec2  pCellA  = worldXZ * 0.036 + vec2(-timeSec * 0.06, timeSec * 0.05) + vec2(macro * 0.85);
  const vec2  pCellB  = worldXZ * 0.082 + vec2(timeSec * 0.08, -timeSec * 0.07) - vec2(macro * 0.55);
  const float cellA   = smoothstep(0.28, 0.82, shoreVoronoi(pCellA, timeSec * 0.35));
  const float cellB   = smoothstep(0.32, 0.85, shoreVoronoi(pCellB, -timeSec * 0.45));
  const float lace    = clamp(macro * 0.32 + cellA * 0.46 + cellB * 0.34, 0.0, 1.0);
  return mix(macro, lace, fineAa);
  }

// Foams from several sources do not add up: what a new one shows on top of what the others cover.
float foamOver(float foam, inout float covered) {
  const float over = max(foam-covered, 0.0)/max(1.0-covered, 0.05);
  covered = max(foam, covered);
  return over;
  }

struct ShoreResult {
  float softEdge;     // 0 at exact shore contact -> 1 in water (>= 16 cm)
  float foamCover;    // 0..1 visual foam opacity
  vec3  foamColor;    // physically lit foam radiance (post-exposure)
  vec3  shallowTint;  // subtle Nordic coastal subsurface scatter
  };

ShoreResult evalWaterShore(vec3 waterPos, vec3 waveN, float rayDepthCm, float vertDepthCm,
                           float camDistCm, float minLengthCm, float waveAmpCm, float shadow, bool foams) {
  ShoreResult r;
  const float contactDist = min(rayDepthCm, vertDepthCm);
  const float timeSec     = float(scene.tickCount32 % 3600000u) * 0.001;
  const float distFade    = 1.0 - smoothstep(3800.0, 9500.0, camDistCm);
  const float waveEnergy  = clamp((waveAmpCm - 4.0) / 14.0, 0.35, 1.0);

  // 1. Soft optical shoreline feathering (0..16 cm) dissolves the hard polygon intersection seam.
  r.softEdge = smoothstep(0.0, 16.0, contactDist);

  // 6. Very subtle dark-Nordic coastal shallow scatter.
  const float sunElev    = smoothstep(0.06, 0.28, scene.sunDir.y);
  const float shallowEnv = smoothstep(8.0, 50.0, vertDepthCm) * exp(-vertDepthCm / 190.0);
  r.shallowTint = vec3(0.002, 0.008, 0.009) * scene.sunColor * scene.exposure * (0.20 + 0.80 * shadow) * sunElev * shallowEnv;

  // No shore bands can reach beyond 155 cm. Only steep whitecaps
  // can still contribute there, and those fade completely at 48 m.
  float steep = 1.0-clamp(abs(waveN.y),0.0,1.0);
  if(!foams || distFade<=0. || (contactDist>=155. && (steep<=.16 || camDistCm>=4800.))) {
    r.foamCover = 0.;
    r.foamColor = vec3(0.);
    return r;
    }

  // Organic multi-octave warp so foam breaks up straight 2002 polygon shorelines into natural undulations.
  const float warpLo  = shoreFbm(waterPos.xz * 0.0065 + vec2(timeSec * 0.03, -timeSec * 0.02));
  const float warpHi  = shoreFbm(waterPos.xz * 0.022  - vec2(timeSec * 0.05,  timeSec * 0.04));
  const float warp    = warpLo * 0.65 + warpHi * 0.35;

  // 2. Broken lacy contact foam collar hugging rocks, quay walls, pilings, boat hulls & sandy beaches.
  // Uses threshold erosion against `bubble` so clear-water holes remain visible instead of a solid grey stripe.
  const float gentleMask = 1.0 - smoothstep(35.0, 115.0, vertDepthCm);
  const float wDist      = max(contactDist + (warp - 0.5) * 30.0, 0.0);
  const float collarW    = mix(26.0, 56.0, gentleMask) + 14.0 * warpLo;
  const float collarEnv  = (1.0 - smoothstep(0.0, collarW, wDist)) * smoothstep(0.0, 3.0, contactDist);

  // 3. Rhythmic lapping swash wave bands rolling shoreward across gentle beaches & shallow shelves.
  const float swashZone  = smoothstep(2.5, 14.0, contactDist) * (1.0 - smoothstep(50.0, 155.0, contactDist));
  const float swashPhase = contactDist * 0.078 - timeSec * 1.65 + warp * 4.2;
  const float swashWave  = pow(max(sin(swashPhase), 0.0), 4.0);
  const float swashEnv   = swashWave * swashZone * (0.30 + 0.70 * gentleMask) * waveEnergy;

  // 4. Subtle lacy whitecaps on choppy open-water wave crests (distance-faded for clean TAA).
  const float crestEnv   = smoothstep(0.16, 0.38, steep) * smoothstep(35.0, 110.0, vertDepthCm) * waveEnergy *
                           (1.0 - smoothstep(2200.0, 4800.0, camDistCm));

  // The bubbles cost more than all the rest: only where one of the three has any foam.
  if(max(max(collarEnv, swashEnv), crestEnv) <= 0.) {
    r.foamCover = 0.;
    r.foamColor = vec3(0.);
    return r;
    }
  const float bubble  = shoreFoamLace(waterPos.xz, timeSec, minLengthCm);
  const float collarF = smoothstep(0.74 - 0.48 * collarEnv, 0.90 - 0.32 * collarEnv, bubble) *
                        smoothstep(0.0, 0.22, collarEnv);
  const float swashF  = smoothstep(0.72 - 0.48 * swashEnv, 0.88 - 0.32 * swashEnv, bubble) *
                        smoothstep(0.0, 0.18, swashEnv);
  const float crestF  = crestEnv * smoothstep(0.50, 0.86, bubble) * 0.45;

  r.foamCover = clamp(max(max(collarF * 0.88, swashF * 0.78), crestF), 0.0, 0.90) * distFade;

  // 5. Physically lit seafoam (creamy white in direct sun, cool sky-tinted in shadow, dark moonlit at night).
  const vec3  upN        = waveN.y < 0.0 ? -waveN : waveN;
  const vec3  foamN      = normalize(mix(vec3(0.0, 1.0, 0.0), upN, 0.30));
  const float ndl        = max(dot(foamN, scene.sunDir), 0.0);
  const vec3  sunLit     = scene.sunColor * ndl * shadow * Fd_Lambert;
  const vec3  ambLit     = scene.ambient * 1.35 + NightAmbient * 0.25;
  const vec3  foamAlbedo = vec3(0.84, 0.88, 0.90) * waterMedium.foam;
  r.foamColor = foamAlbedo * (sunLit + ambLit) * scene.exposure;

  return r;
  }

// Physical lake-surface reaction around waterfall plunge pools: concentric radiating choppy waves
// (shattering mirror-still RT reflections near waterfalls), subsurface turquoise aeration, and
// dual-phase outward-advected lacy whitewater foam trails (zero radial spokes!).
void evalWaterfallPlungeWaves(vec3 waterPos, float camDistCm, float minLengthCm, inout vec3 waveN) {
  if((scene.viewFlags2 & VF2_WATERFALLS) == 0u || scene.waterfallPlunge[0].w <= 0.0)
    return;

  const float distFade = 1.0 - smoothstep(6500.0, 12500.0, camDistCm);
  if(distFade <= 0.005)
    return;

  const float t      = float(scene.tickCount32 % 3600000u) * 0.001;
  const float fineAa = 1.0 - smoothstep(4.0, 26.0, minLengthCm);
  const float sgn    = waveN.y < 0.0 ? -1.0 : 1.0;

  vec2 slope = vec2(0.0);
  for(int i = 0; i < 4; ++i) {
    const vec4 p = scene.waterfallPlunge[i];
    if(p.w <= 1.0)
      break;
    if(abs(waterPos.y - p.y) > 350.0)
      continue;

    const vec2  rel   = waterPos.xz - p.xz;
    const float r     = length(rel);
    const float maxR  = p.w * 2.9;
    if(r >= maxR)
      continue;

    const vec4  dInfo = scene.waterfallPlungeDir[i];
    const float rNorm = r / p.w;
    const vec2  radD  = (r > 1.0) ? (rel / r) : vec2(1.0, 0.0);
    // Slightly stronger wave energy downstream along the waterfall's outward flow direction.
    const float fwdBias = 0.78 + 0.36 * clamp(dot(radD, dInfo.xz), -0.5, 1.0);
    const float env     = (1.0 - smoothstep(0.15, 2.85, rNorm)) * smoothstep(0.0, 18.0, r) *
                          dInfo.w * fwdBias * distFade;
    if(env <= 0.005)
      continue;

    // Chaotic multi-directional plunge chop (breaks up geometric bull's-eye circles into natural turbulence!).
    const float heightScale = clamp((dInfo.y - p.y) / 1200.0, 0.65, 1.35);
    const float warpA = shoreFbm(waterPos.xz * 0.0065 + vec2(t * 0.16, -t * 0.13));
    const float warpB = shoreFbm(waterPos.xz * 0.0145 - vec2(t * 0.22,  t * 0.18));
    const vec2  perpD = vec2(-radD.y, radD.x);
    const float ph1   = r * 0.052 - t * 6.8 + warpA * 7.5;
    const float ph2   = dot(rel, normalize(dInfo.xz + perpD * 0.65)) * 0.078 - t * 8.4 + warpB * 5.2;
    const float ph3   = dot(rel, normalize(dInfo.xz - perpD * 0.70)) * 0.095 - t * 9.6 - warpA * 4.8;
    const float wRad  = cos(ph1) * 0.16;
    const float wDir1 = cos(ph2) * 0.14;
    const float wDir2 = cos(ph3) * 0.12 * fineAa;

    // Dual-phase advected 1024^2 fluid chop normals (lively turbulent ripples shattering mirror reflections).
    const float ph0 = fract(t * 0.40);
    const float phB = fract(t * 0.40 + 0.5);
    const float pw  = abs(2.0 * ph0 - 1.0);
    const vec2  flowD = normalize(mix(radD, dInfo.xz, 0.35));
    const vec2  n0    = texture(waterfallFluidTex, waterPos.xz * 0.0018 - flowD * (ph0 * 0.45)).ba * 2.0 - vec2(1.0);
    const vec2  n1    = texture(waterfallFluidTex, waterPos.xz * 0.0018 - flowD * (phB * 0.45) + vec2(0.37, 0.61)).ba * 2.0 - vec2(1.0);
    const vec2  chopN = mix(n0, n1, pw) * (0.30 * fineAa);
    slope += (radD * wRad + normalize(dInfo.xz + perpD * 0.65) * wDir1 + normalize(dInfo.xz - perpD * 0.70) * wDir2 + chopN) * (env * heightScale);
    }

  if(dot(slope, slope) > 1e-6) {
    vec3 nUp = waveN * sgn;
    nUp = normalize(nUp + vec3(slope.x, 0.0, slope.y));
    waveN = nUp * sgn;
    }
  }

void applyWaterfallPlungeFoam(vec3 waterPos, vec3 waveN, float camDistCm, float minLengthCm,
                              float shadow, inout vec3 color, inout float reflMask, inout float covered) {
  if((scene.viewFlags2 & VF2_WATERFALLS) == 0u || scene.waterfallPlunge[0].w <= 0.0)
    return;

  const float distFade = 1.0 - smoothstep(7500.0, 13500.0, camDistCm);
  if(distFade <= 0.005)
    return;

  const float t = float(scene.tickCount32 % 3600000u) * 0.001;

  float totalFoam  = 0.0;
  float totalAer   = 0.0;
  vec2  foamNormXZ = vec2(0.0);

  for(int i = 0; i < 4; ++i) {
    const vec4 p = scene.waterfallPlunge[i];
    if(p.w <= 1.0)
      break;
    if(abs(waterPos.y - p.y) > 350.0)
      continue;

    const vec2  rel   = waterPos.xz - p.xz;
    const float r     = length(rel);
    const float maxR  = p.w * 2.65;
    if(r >= maxR)
      continue;

    const vec4  dInfo  = scene.waterfallPlungeDir[i];
    const vec2  radD   = (r > 1.0) ? (rel / r) : vec2(1.0, 0.0);
    // Elongate drifting lacy foam trails subtly downstream away from the cliff face.
    const float fwdDot = dot(radD, dInfo.xz);
    const float effR   = r / max(p.w * (0.85 + 0.38 * max(fwdDot, 0.0)), 60.0);
    if(effR >= 2.45)
      continue;

    // Dual-phase streamline advection of our 1024x1024 lacy spider-web foam map (ZERO cow-spots, ZERO spokes!).
    const float ph0     = fract(t * 0.30);
    const float ph1     = fract(t * 0.30 + 0.5);
    const float pw      = abs(2.0 * ph0 - 1.0);
    const vec2  flowDir = normalize(mix(radD, dInfo.xz, 0.38));
    // Stretch UV subtly along flowDir so bubble webs shear organically in the plunge current (mip-safe scale).
    const vec2  flowPerp = vec2(-flowDir.y, flowDir.x);
    const vec2  uvBase   = vec2(dot(rel, flowPerp) * 0.0019, dot(rel, flowDir) * 0.0013);
    const vec4  s0       = texture(waterfallFoamTex, uvBase - vec2(0.0, ph0 * 0.45));
    const vec4  s1       = texture(waterfallFoamTex, uvBase - vec2(0.0, ph1 * 0.45) + vec2(0.43, 0.29));
    const vec4  sFoam    = mix(s0, s1, pw);

    const float warp = shoreFbm(waterPos.xz * 0.0075 - flowDir * (ph0 * 0.65));
    const float rW   = effR + (warp - 0.5) * 0.36;

    // 1. Churning frothy cauldron foot tight to the impact jet (eroded cellular foam, ZERO flat white puddle!).
    const float coreEnv = exp(-rW * rW * 3.80);
    const float coreF   = smoothstep(0.36, 0.78, sFoam.r * 0.60 + sFoam.g * 0.55 + coreEnv * 0.20) * coreEnv;

    // 2. Delicate spider-web bubble veins (sFoam.r) drifting outward & shredding cleanly into dark turbulent water!
    const float webEnv   = exp(-max(rW - 0.25, 0.0) * 1.45) * smoothstep(0.10, 0.45, rW);
    const float waveMod  = 0.58 + 0.42 * pow(0.5 + 0.5 * sin(r * 0.052 - t * 5.6 + warp * 5.5), 2.0);
    const float laceMask = smoothstep(0.40, 0.78, sFoam.r * (0.55 + 0.55 * sFoam.g)) * webEnv * waveMod;

    const float w    = dInfo.w * distFade;
    const float fCur = max(coreF * 0.78, laceMask * 0.66) * w;
    if(fCur > totalFoam) {
      totalFoam  = fCur;
      foamNormXZ = (sFoam.ba * 2.0 - vec2(1.0)) * 0.48;
      }
    // Natural subsurface emerald-turquoise aeration inside the churning plunge cauldron (keeps reflections alive!).
    totalAer = max(totalAer, exp(-rW * rW * 2.4) * 0.34 * w);
    }

  if(totalFoam <= 0.002 && totalAer <= 0.002)
    return;

  const float sunElev  = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const float softSh   = mix(0.35, 1.0, shadow);
  const vec3  upN      = waveN.y < 0.0 ? -waveN : waveN;
  const vec3  foamN    = normalize(mix(vec3(0.0, 1.0, 0.0), upN, 0.35) + vec3(foamNormXZ.x, 0.0, foamNormXZ.y));
  const float ndl      = clamp((dot(foamN, scene.sunDir) + 0.45) / 1.45, 0.0, 1.0);
  const vec3  sunLit   = scene.sunColor * ndl * softSh * Fd_Lambert;
  const vec3  nightAmb = scene.ambient * 0.80 + NightAmbient * 0.068;
  const vec3  dayAmb   = scene.ambient * 1.18 + NightAmbient * 0.06;
  const vec3  ambLit   = mix(nightAmb, dayAmb, sunElev);

  // Subtle natural subsurface aerated lift strictly in the plunge impact core (NO pastel-cyan paint flood!).
  if(totalAer > 0.002) {
    const vec3 aerColor = vec3(0.14, 0.26, 0.28) * (sunLit + ambLit) * scene.exposure;
    color = mix(color, max(color, aerColor), totalAer);
    }

  // Neutral-white physical lacy bubble-web foam with micro-relief shading.
  if(totalFoam > 0.002) {
    const float relief   = mix(0.84, 1.10, clamp(0.5 + foamNormXZ.y * 0.6, 0.0, 1.0));
    const vec3 foamColor = vec3(0.92, 0.94, 0.96) * waterMedium.foam * relief * (sunLit + ambLit) * scene.exposure;
    color    = mix(color, foamColor, foamOver(clamp(totalFoam, 0.0, 0.90), covered));
    reflMask *= (1.0 - clamp(totalFoam * 0.88 + totalAer * 0.30, 0.0, 0.92));
    }
  }

#endif
