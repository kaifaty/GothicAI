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

  vec3 web;
  for(int c = 0; c < 3; ++c) {
    const float ch = float(c - 1);
    const vec2  uv = uvBase + dispDir * ch;
    const float v1 = shoreVoronoi(uv + vec2(t * 0.20, -t * 0.14), t * 1.10);
    const float v2 = shoreVoronoi(uv * 1.46 - vec2(t * 0.17, t * 0.22) + vec2(4.7, 9.3), -t * 0.90);
    const float net = pow(clamp(min(v1, v2) * 1.24, 0.0, 1.0), 4.6);
    web[c] = net;
    }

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

struct ShoreResult {
  float softEdge;     // 0 at exact shore contact -> 1 in water (>= 16 cm)
  float foamCover;    // 0..1 visual foam opacity
  vec3  foamColor;    // physically lit foam radiance (post-exposure)
  vec3  shallowTint;  // subtle Nordic coastal subsurface scatter
  };

ShoreResult evalWaterShore(vec3 waterPos, vec3 waveN, float rayDepthCm, float vertDepthCm,
                           float camDistCm, float minLengthCm, float waveAmpCm, float shadow) {
  ShoreResult r;
  const float contactDist = min(rayDepthCm, vertDepthCm);
  const float timeSec     = float(scene.tickCount32 % 3600000u) * 0.001;
  const float distFade    = 1.0 - smoothstep(3800.0, 9500.0, camDistCm);
  const float waveEnergy  = clamp((waveAmpCm - 4.0) / 14.0, 0.35, 1.0);

  // 1. Soft optical shoreline feathering (0..16 cm) dissolves the hard polygon intersection seam.
  r.softEdge = smoothstep(0.0, 16.0, contactDist);

  // Organic multi-octave warp so foam breaks up straight 2002 polygon shorelines into natural undulations.
  const float warpLo  = shoreFbm(waterPos.xz * 0.0065 + vec2(timeSec * 0.03, -timeSec * 0.02));
  const float warpHi  = shoreFbm(waterPos.xz * 0.022  - vec2(timeSec * 0.05,  timeSec * 0.04));
  const float warp    = warpLo * 0.65 + warpHi * 0.35;
  const float bubble  = shoreFoamLace(waterPos.xz, timeSec, minLengthCm);

  // 2. Broken lacy contact foam collar hugging rocks, quay walls, pilings, boat hulls & sandy beaches.
  // Uses threshold erosion against `bubble` so clear-water holes remain visible instead of a solid grey stripe.
  const float gentleMask = 1.0 - smoothstep(35.0, 115.0, vertDepthCm);
  const float wDist      = max(contactDist + (warp - 0.5) * 30.0, 0.0);
  const float collarW    = mix(26.0, 56.0, gentleMask) + 14.0 * warpLo;
  const float collarEnv  = (1.0 - smoothstep(0.0, collarW, wDist)) * smoothstep(0.0, 3.0, contactDist);
  const float collarF    = smoothstep(0.74 - 0.48 * collarEnv, 0.90 - 0.32 * collarEnv, bubble) *
                           smoothstep(0.0, 0.22, collarEnv);

  // 3. Rhythmic lapping swash wave bands rolling shoreward across gentle beaches & shallow shelves.
  const float swashZone  = smoothstep(2.5, 14.0, contactDist) * (1.0 - smoothstep(50.0, 155.0, contactDist));
  const float swashPhase = contactDist * 0.078 - timeSec * 1.65 + warp * 4.2;
  const float swashWave  = pow(max(sin(swashPhase), 0.0), 4.0);
  const float swashEnv   = swashWave * swashZone * (0.30 + 0.70 * gentleMask) * waveEnergy;
  const float swashF     = smoothstep(0.72 - 0.48 * swashEnv, 0.88 - 0.32 * swashEnv, bubble) *
                           smoothstep(0.0, 0.18, swashEnv);

  // 4. Subtle lacy whitecaps on choppy open-water wave crests (distance-faded for clean TAA).
  const float steep      = 1.0 - clamp(abs(waveN.y), 0.0, 1.0);
  const float crestEnv   = smoothstep(0.16, 0.38, steep) * smoothstep(35.0, 110.0, vertDepthCm) * waveEnergy;
  const float crestF     = crestEnv * smoothstep(0.50, 0.86, bubble) * (1.0 - smoothstep(2200.0, 4800.0, camDistCm)) * 0.45;

  r.foamCover = clamp(max(max(collarF * 0.88, swashF * 0.78), crestF), 0.0, 0.90) * distFade;

  // 5. Physically lit seafoam (creamy white in direct sun, cool sky-tinted in shadow, dark moonlit at night).
  const vec3  upN        = waveN.y < 0.0 ? -waveN : waveN;
  const vec3  foamN      = normalize(mix(vec3(0.0, 1.0, 0.0), upN, 0.30));
  const float ndl        = max(dot(foamN, scene.sunDir), 0.0);
  const vec3  sunLit     = scene.sunColor * ndl * shadow * Fd_Lambert;
  const vec3  ambLit     = scene.ambient * 1.35 + NightAmbient * 0.25;
  const vec3  foamAlbedo = vec3(0.84, 0.88, 0.90);
  r.foamColor = foamAlbedo * (sunLit + ambLit) * scene.exposure;

  // 6. Very subtle dark-Nordic coastal shallow scatter.
  const float sunElev    = smoothstep(0.06, 0.28, scene.sunDir.y);
  const float shallowEnv = smoothstep(8.0, 50.0, vertDepthCm) * exp(-vertDepthCm / 190.0);
  r.shallowTint = vec3(0.002, 0.008, 0.009) * scene.sunColor * scene.exposure * (0.20 + 0.80 * shadow) * sunElev * shallowEnv;

  return r;
  }

#endif
