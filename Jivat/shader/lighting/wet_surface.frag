#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#if defined(RAY_QUERY)
#extension GL_EXT_ray_query               : require
#endif

#include "scene.glsl"
#include "common.glsl"
#include "lighting/wetness.glsl"
#include "common/env_field.glsl"
#include "water/water_surface.glsl"
#if defined(RAY_QUERY)
#include "lighting/rt/rt_common.glsl"
#endif

// Deferred G-buffer Rain Wetness & Puddle pass (Stage 3; reports/render-features/2026-12-01-wet-pom/README.md).
// Runs ONLY when wetness > 0.001 (0.000 ms GPU in dry weather).
// Transforms gbufDiffuse, gbufNormal and gbufOrm into wet/puddled equivalents that automatically trigger
// GGX direct/lamp highlights, L2 GI probe specular, and 3-pass pre-TAA RT SurfaceRefl reflections.
layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
layout(location = 2) out vec4 outOrm;

layout(push_constant, std140) uniform WetPush {
  float wetness;
  float puddleLevel;
  float rippleIntensity;
  float timeSec;
  uint  flags; // bit 0: has input gbufOrm, bit 1: has RT TLAS, bit 2: has waterShoreMap
  float shoreOriginX;
  float shoreOriginZ;
  float shoreInvExtent;
  vec4  sprayBottom; // xyz: nearest waterfall plunge base (cm), w: spray radius (cm; 0 = inactive)
  vec4  sprayTop;    // xyz: nearest waterfall crest top (cm), w: spray wetness strength [0..1]
  vec4  trace;       // x: the water solver's time (s)
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D  gbufDiffuse;
layout(binding = 2) uniform usampler2D gbufNormal;
layout(binding = 3) uniform sampler2D  gbufOrm;
layout(binding = 4) uniform sampler2D  zbuffer;
layout(binding = 5) uniform sampler2D  waterShoreMap; // 128x128 RG32F: R = waterY (cm), G = XZ dist to water (cm)
// When RAY_QUERY is defined, bindings 6..11 belong to rt_common.glsl (topLevelAS at binding 6).
layout(binding = 12) uniform sampler2D envFieldMap;   // 128x128 RGBA8: R=fireHeat, G=burn, B=frost, A=updraft

layout(binding = 13, std430) readonly buffer Trace { vec2 trace[]; }; // WaterSolver::trace

const uint WetFlagHasOrm   = 1u << 0;
const uint WetFlagHasRt    = 1u << 1;
const uint WetFlagHasShore = 1u << 2;
const uint WetFlagHasTrace = 1u << 3;

// Validity-weighted 4-tap bilinear lookup in waterShoreMap (RG32F nearest) so empty sentinel texels (-1e5)
// never corrupt the local water elevation along the outer 4 m border.
bool sampleWaterShore(vec2 worldXZ, out float outWaterY, out float outDistCm) {
  const vec2 uv = (worldXZ - vec2(push.shoreOriginX, push.shoreOriginZ)) * push.shoreInvExtent;
  if(uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0)
    return false;
  const ivec2 sz = textureSize(waterShoreMap, 0);
  const vec2  fc = uv * vec2(sz) - vec2(0.5);
  const ivec2 p0 = clamp(ivec2(floor(fc)), ivec2(0), sz - ivec2(1));
  const ivec2 p1 = clamp(p0 + ivec2(1),    ivec2(0), sz - ivec2(1));
  const vec2  f  = clamp(fc - vec2(p0), vec2(0.0), vec2(1.0));

  const vec2 s00 = texelFetch(waterShoreMap, ivec2(p0.x, p0.y), 0).rg;
  const vec2 s10 = texelFetch(waterShoreMap, ivec2(p1.x, p0.y), 0).rg;
  const vec2 s01 = texelFetch(waterShoreMap, ivec2(p0.x, p1.y), 0).rg;
  const vec2 s11 = texelFetch(waterShoreMap, ivec2(p1.x, p1.y), 0).rg;

  const float w00 = (s00.y < 399.0) ? ((1.0 - f.x) * (1.0 - f.y)) : 0.0;
  const float w10 = (s10.y < 399.0) ? (       f.x  * (1.0 - f.y)) : 0.0;
  const float w01 = (s01.y < 399.0) ? ((1.0 - f.x) *        f.y ) : 0.0;
  const float w11 = (s11.y < 399.0) ? (       f.x  *        f.y ) : 0.0;
  const float wSum = w00 + w10 + w01 + w11;
  if(wSum <= 0.001)
    return false;

  outWaterY = (s00.x * w00 + s10.x * w10 + s01.x * w01 + s11.x * w11) / wSum;
  // Blend distance across all 4 taps (clamped to 400 cm for out-of-range taps) so edges stay smooth.
  const float d00 = min(s00.y, 400.0);
  const float d10 = min(s10.y, 400.0);
  const float d01 = min(s01.y, 400.0);
  const float d11 = min(s11.y, 400.0);
  outDistCm = mix(mix(d00, d10, f.x), mix(d01, d11, f.x), f.y);
  return outDistCm < 360.0;
  }

const float DryingSec = 70.0;
const float BankDark  = 0.2; // soaked ground, of which the sheen of the sky on it takes a part back

// How wet the water has left this place: the ground it covers or reaches, drying since. bank: of that above its level.
float tracedWetness(vec3 at, out float bank) {
  const float noise = wetValueNoise(at.xz*0.036)*0.6 + wetValueNoise(at.xz*0.011 + vec2(3.7,-8.1))*0.4;
  const vec2  p     = at.xz/SurfaceCellCm - 0.5;
  const ivec2 c     = ivec2(floor(p));
  const vec2  f     = p - vec2(c);
  float wet = 0.0, over = 0.0;
  for(int i=0; i<4; ++i) {
    const ivec2 o     = ivec2(i&1, i>>1);
    const vec2  t     = trace[traceAt(c+o)];
    const float above = at.y - t.x;
    const float share = (o.x==1 ? f.x : 1.0-f.x)*(o.y==1 ? f.y : 1.0-f.y);
    const float here  = share*exp(-max(push.trace.x-t.y, 0.0)/DryingSec)*
                        smoothstep(-400.0, -5.0, above)*
                        (1.0-smoothstep(6.0, 26.0+28.0*noise, above)); // the damp climbs above the water
    wet  += here;
    over += here*smoothstep(-15.0, 0.0, above);
    }
  const float ragged = smoothstep(0.0, 0.45, wet+(noise-0.5)*0.35);
  bank = over*ragged;
  return wet*ragged;
  }

vec3 unprojectPx(ivec2 px, float d) {
  const vec2 uv  = (vec2(px) + vec2(0.5)) * scene.screenResInv;
  const vec2 ndc = uv * 2.0 - vec2(1.0);
  const vec4 p4  = scene.viewProjectInv * vec4(ndc.x, ndc.y, d, 1.0);
  return p4.xyz / p4.w;
  }

// Minimum-jump 4-neighbor depth geometric normal so cobblestone normal maps never tilt flat standing puddles.
vec3 reconstructGeomNormal(ivec2 px, ivec2 res, vec3 pC, float linZ, vec3 viewV, vec3 fallbackN) {
  const ivec2 pL = ivec2(max(px.x - 1, 0), px.y);
  const ivec2 pR = ivec2(min(px.x + 1, res.x - 1), px.y);
  const ivec2 pU = ivec2(px.x, max(px.y - 1, 0));
  const ivec2 pD = ivec2(px.x, min(px.y + 1, res.y - 1));

  const float dL = texelFetch(zbuffer, pL, 0).r;
  const float dR = texelFetch(zbuffer, pR, 0).r;
  const float dU = texelFetch(zbuffer, pU, 0).r;
  const float dD = texelFetch(zbuffer, pD, 0).r;

  const float zL = abs(linearDepth(dL, scene.clipInfo) - linZ);
  const float zR = abs(linearDepth(dR, scene.clipInfo) - linZ);
  const float zU = abs(linearDepth(dU, scene.clipInfo) - linZ);
  const float zD = abs(linearDepth(dD, scene.clipInfo) - linZ);

  const float maxDz = max(25.0, linZ * 0.08);
  if(min(zL, zR) >= maxDz || min(zU, zD) >= maxDz)
    return fallbackN;

  const vec3  dx   = (zR < zL) ? (unprojectPx(pR, dR) - pC) : (pC - unprojectPx(pL, dL));
  const vec3  dy   = (zD < zU) ? (unprojectPx(pD, dD) - pC) : (pC - unprojectPx(pU, dU));
  const vec3  cr   = cross(dx, dy);
  const float len2 = dot(cr, cr);
  if(len2 < 1e-10)
    return fallbackN;

  vec3 gN = cr * inversesqrt(len2);
  if(dot(gN, viewV) < 0.0)
    gN = -gN;
  return gN;
  }

// Detect nearby ground-level ATEST grass/reed tufts (within 1.8 m depth so overhead tree canopies never
// punch halos onto distant streets). Suppresses mirror puddle speckle right inside/around sparse 2D tufts
// while keeping the underlying stone/dirt dark and wet.
float computeAtestFoliageProximity(ivec2 px, ivec2 res, float linZ) {
  const ivec2 offs[8] = ivec2[8](
    ivec2(-1,  0), ivec2( 1,  0), ivec2( 0, -1), ivec2( 0,  1),
    ivec2(-2, -2), ivec2( 2, -2), ivec2(-2,  2), ivec2( 2,  2)
    );
  const float w[8] = float[8](1.0, 1.0, 1.0, 1.0, 0.65, 0.65, 0.65, 0.65);

  float hit = 0.0;
  for(int i = 0; i < 8; ++i) {
    const ivec2 q = clamp(px + offs[i], ivec2(0), res - ivec2(1));
    const float h = texelFetch(gbufDiffuse, q, 0).a;
    if((int(h * 255.0 + 0.5) & (1 << 2)) == 0)
      continue;
    const float d  = texelFetch(zbuffer, q, 0).r;
    const float zq = linearDepth(d, scene.clipInfo);
    if(abs(zq - linZ) < 180.0)
      hit += w[i];
    }
  return smoothstep(0.0, 1.5, hit);
  }

#if defined(RAY_QUERY)
// Trace strictly against CM_Opaque (solid roofs, walls, ceilings, archways, market stall roofs/awnings, crates):
// CM_Transparent holds alpha-tested tree leaf billboards & bushes which gl_RayFlagsOpaqueEXT would turn into
// solid rectangular rain-shadow blocks on streets underneath trees.
bool raySkyOpen(vec3 origin, vec3 dir) {
  const uint flags = gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT;
  rayQueryEXT rq;
  rayQueryInitializeEXT(rq, topLevelAS, flags, CM_Opaque, origin, 2.0, dir, 4500.0);
  while(rayQueryProceedEXT(rq)) {}
  return rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionNoneEXT;
  }

// Detect elevated canopies, cloth awnings, tables, crates & barrel tops: a short downward ray
// starting 10 cm beneath the surface hits the street/floor below in open air, whereas solid ground
// has no floor below it. Keeps standing puddles strictly on solid ground/stone plazas.
bool isElevatedPropOrCanopy(vec3 worldPos) {
  if((push.flags & WetFlagHasRt) == 0u)
    return false;
  const uint flags = gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT;
  rayQueryEXT rq;
  rayQueryInitializeEXT(rq, topLevelAS, flags, CM_Opaque,
                        worldPos - vec3(0.0, 10.0, 0.0), 2.0, vec3(0.0, -1.0, 0.0), 340.0);
  while(rayQueryProceedEXT(rq)) {}
  return rayQueryGetIntersectionTypeEXT(rq, true) != gl_RayQueryCommittedIntersectionNoneEXT;
  }

// 2-tap world-warped vertical rain-shelter occlusion against solid CM_Opaque geometry:
// guarantees 100% dry interiors/under-roofs with an organic wind-warped drip eave and zero warp divergence.
float computeRainExposure(vec3 worldPos, vec3 geomN, ivec2 px) {
  if((push.flags & WetFlagHasRt) == 0u)
    return smoothstep(0.05, 0.35, scene.fogSkyVis);

  const vec2  posM  = worldPos.xz * 0.01;
  const vec2  warp  = (vec2(wetValueNoise(posM * 1.85 + vec2(3.1, -5.7)),
                            wetValueNoise(posM * 1.85 + vec2(-7.4, 9.2))) - vec2(0.5)) * 28.0;
  const vec3  base  = worldPos + geomN * 6.0 + vec3(warp.x, 0.0, warp.y);
  const vec3  dir0  = normalize(vec3(0.016, 1.0, -0.013));

  const bool  o0 = raySkyOpen(base + vec3( 16.0, 0.0,  16.0), dir0);
  const bool  o1 = raySkyOpen(base + vec3(-16.0, 0.0, -16.0), dir0);
  return (o0 ? 0.5 : 0.0) + (o1 ? 0.5 : 0.0);
  }
#else
float computeRainExposure(vec3 worldPos, vec3 geomN, ivec2 px) {
  return smoothstep(0.05, 0.35, scene.fogSkyVis);
  }
#endif

void main() {
  const ivec2 px   = ivec2(gl_FragCoord.xy);
  const vec4  diff = texelFetch(gbufDiffuse, px, 0);
  const uint  nRaw = texelFetch(gbufNormal,  px, 0).r;
  const bool  hasOrm = (push.flags & WetFlagHasOrm) != 0u;
  const vec4  ormIn  = hasOrm ? texelFetch(gbufOrm, px, 0) : vec4(1.0, 1.0, 0.0, 0.0);

  // Passthrough defaults (exact bit-copy for excluded/dry/indoor pixels).
  outDiffuse = diff;
  outNormal  = nRaw;
  outOrm     = ormIn;

  const bool hasRain  = push.wetness > 0.001;
  const bool hasShore = (push.flags & WetFlagHasShore) != 0u;
  const bool hasTrace = (push.flags & WetFlagHasTrace) != 0u;
  const bool hasSpray = push.sprayBottom.w > 1.0 && push.sprayTop.w > 0.001;
  const bool hasEnvOn = scene.envField.w > 0.0;
  if(!hasRain && !hasShore && !hasTrace && !hasSpray && !hasEnvOn)
    return;

  const float depth = texelFetch(zbuffer, px, 0).r;
  if(depth >= 0.999995)
    return;

  // Exclude special surfaces: water, alpha-tested cards (vanilla tree leaves/bushes/ivy/grass),
  // human skin, hair, eyeballs, leaves, tree crowns, glowing windows & embers.
  const float hint = diff.a;
  if((int(hint * 255.0 + 0.5) & (1 << 2)) != 0)
    return;
  if(isGBufWater(hint) || isGBufSkin(hint) || isGBufHair(hint) || isGBufEye(hint) ||
     isGBufFoliage(hint) || isGBufCrown(hint) || isGBufWindow(hint) || isGBufCloth(hint))
    return;
  if(hasOrm && ormIn.a > 0.5 && ormIn.a < 0.995)
    return; // glowing embers / charcoal

  const ivec2 res     = textureSize(zbuffer, 0);
  const vec3  worldP  = unprojectPx(px, depth);
  const float linZ    = linearDepth(depth, scene.clipInfo);
  const vec3  toCam   = scene.camPos - worldP;
  const float camDist = length(toCam);
  const vec3  viewV   = toCam / max(camDist, 1e-4);
  const vec3  shadeN  = normalFetch(gbufNormal, px);
  const vec3  geomN   = reconstructGeomNormal(px, res, worldP, linZ, viewV, shadeN);

  // Fade wetness gently in the far horizon (65-110 m).
  const float farFade = 1.0 - smoothstep(6500.0, 11000.0, camDist);
  if(farFade <= 0.001)
    return;

  // 0. Around the solver's water the ground remembers how high it was. Over the last 8 m of its window, and beyond,
  // a band above the map's water is taken for that.
  float shoreWet = 0.0, traced = 0.0, bank = 0.0;
  if(hasTrace) {
    const vec2 p = worldP.xz - scene.waterSurface.xy;
    traced = smoothstep(0.0, 800.0, min(min(p.x,p.y), scene.waterSurface.z-max(p.x,p.y)));
    if(traced > 0.0) {
      const float seen = traced*smoothstep(-0.45, -0.05, geomN.y)*farFade;
      shoreWet = tracedWetness(worldP, bank)*seen;
      bank    *= seen;
      }
    }
  if(hasShore && traced < 1.0) {
    float waterY = 0.0, distCm = 0.0;
    if(sampleWaterShore(worldP.xz, waterY, distCm)) {
      const float aboveY = worldP.y - waterY;
      if(aboveY > -420.0 && aboveY < 105.0) {
        const float nLo   = wetValueNoise(worldP.xz * 0.011 + vec2(3.7, -8.1));
        const float nHi   = wetValueNoise(worldP.xz * 0.036 - vec2(5.2, 2.4));
        const float sN    = nLo * 0.65 + nHi * 0.35;
        const float tide  = sin(push.timeSec * 1.45 + sN * 4.5) * 4.5;
        const float bandH = 56.0 + 38.0 * sN + tide; // organic 56..94 cm wavy waterline
        const float vertW = smoothstep(-400.0, -5.0, aboveY) * (1.0 - smoothstep(10.0, bandH, aboveY));
        const float horzW = 1.0 - smoothstep(125.0, 340.0, distCm);
        const float faceW = smoothstep(-0.45, -0.05, geomN.y);
        shoreWet += vertW * horzW * faceW * farFade * (1.0-traced);
        }
      }
    }

  // 0b. Waterfall spray-drenched cliff/rock/moss wetness capsule (active even in dry sunny weather).
  if(hasSpray) {
    const vec3  ab  = push.sprayTop.xyz - push.sprayBottom.xyz;
    const float ab2 = max(dot(ab, ab), 1.0);
    const float s   = clamp(dot(worldP - push.sprayBottom.xyz, ab) / ab2, 0.0, 1.0);
    const vec3  cl  = push.sprayBottom.xyz + ab * s;
    const float d   = length(worldP - cl);
    const float rad = push.sprayBottom.w;
    if(d < rad * 1.18) {
      const float nSpray = wetValueNoise(worldP.xz * 0.009 + vec2(worldP.y * 0.006, 2.3));
      const float wRad   = rad * (0.82 + 0.34 * nSpray);
      const float fall   = 1.0 - smoothstep(wRad * 0.25, wRad, d);
      // Plunge pool base gets slightly stronger soaking than high upper cliff rim.
      const float hBias  = mix(1.0, 0.72, s);
      const float sprayW = fall * hBias * push.sprayTop.w * farFade;
      shoreWet = max(shoreWet, sprayW * 0.90);
      }
    }

  const bool  ownMat   = hasOrm && ormIn.a > 0.5;
  const float baseAo   = ownMat ? ormIn.r : 1.0;
  const float baseR    = ownMat ? ormIn.g : 0.86;
  const float baseMet  = ownMat ? ormIn.b : 0.0;

  // Rain wetness + standing puddles (completely skipped in dry weather -> 0 RT rays when only shore is active).
  float localWet = 0.0;
  float streaks  = 0.0;
  float puddle   = 0.0;
  if(hasRain) {
    const float upFacing = smoothstep(-0.18, 0.12, geomN.y);
    if(upFacing > 0.001) {
      const float skyExposure = computeRainExposure(worldP, geomN, px);
      if(skyExposure > 0.001) {
        const float slopeFactor = mix(0.68, 1.0, smoothstep(0.05, 0.70, geomN.y));
        streaks  = wetWallStreaks(worldP, geomN, push.timeSec, push.rippleIntensity);
        localWet = clamp(push.wetness * skyExposure * upFacing * farFade * (slopeFactor + 0.28 * streaks), 0.0, 1.0);

        const float puddleDistFade = wetPuddleDistanceFade(camDist);
        if(puddleDistFade > 0.001) {
          const float luma = dot(diff.rgb, vec3(0.2126, 0.7152, 0.0722));
          puddle = wetPuddleMask(worldP, geomN, baseAo, luma, push.puddleLevel * skyExposure * puddleDistFade) *
                   (1.0 - baseMet);
          if(puddle > 0.01) {
            const float atestProx = computeAtestFoliageProximity(px, res, linZ);
            puddle *= (1.0 - atestProx);
            }
#if defined(RAY_QUERY)
          if(puddle > 0.01 && isElevatedPropOrCanopy(worldP))
            puddle = 0.0;
#endif
          }
        }
      }
    }

  vec4 env = vec4(0.0);
  if(scene.envField.w > 0.0) {
    env = sampleEnvFieldLod(envFieldMap, scene.envField, worldP.xz);
    if(env.r > 0.05) {
      localWet *= (1.0 - env.r * 0.85);
      puddle   *= (1.0 - env.r * 0.95);
      }
    }

  const float combWet = max(localWet, shoreWet);
  const bool  hasEnv  = max(max(env.r, env.g), env.b) > 0.004;
  if(combWet <= 0.001 && puddle <= 0.001 && !hasEnv)
    return;

  vec3 finalN = shadeN;
  if(combWet > 0.001 || puddle > 0.001) {
    // 1. Porous albedo darkening (deeper in soaked puddles & wave-washed shoreline; deepens wet stone chroma).
    const float darkStrength = clamp(max(max(localWet * 0.85, shoreWet * 0.96), puddle * 1.15), 0.0, 1.0);
    outDiffuse.rgb = wetPorousAlbedo(diff.rgb, baseR, baseMet, darkStrength)*
                     (1.0 - BankDark*bank*(1.0-baseMet)*smoothstep(0.22, 0.9, baseR));

    // 2. Roughness drop:
    //    - Rain damp stays in 0.46..0.54; wave-washed shoreline glosses down to 0.22..0.34 right above waterline;
    //    - Standing rain puddles snap to crisp mirror meniscus nearby, softening slightly at far grazing angles.
    const float rainTarget   = mix(0.54, 0.46, streaks * 0.55 + 0.45 * localWet);
    const float rainRough    = mix(baseR, min(baseR, rainTarget), localWet * 0.88);
    const float shoreTarget  = mix(0.44, 0.18, smoothstep(0.28, 0.88, shoreWet));
    const float shoreRough   = mix(baseR, min(baseR, shoreTarget), shoreWet * 0.92);
    const float dampRough    = min(rainRough, shoreRough);
    const float waterSurface = smoothstep(0.18, 0.48, puddle);
    const float puddleRough  = wetPuddleRoughness(camDist, viewV.y);
    const float finalRough   = clamp(mix(dampRough, puddleRough, waterSurface), 0.022, 1.0);

    // 3. Normal flattening in puddles + animated concentric raindrop ripples.
    if(puddle > 0.05) {
      const vec2 rippleGrad = wetRainRipples(worldP.xz, push.timeSec, push.rippleIntensity, camDist);
      const vec3 puddleN    = normalize(vec3(rippleGrad.x, 1.0, rippleGrad.y));
      finalN = normalize(mix(shadeN, puddleN, smoothstep(0.14, 0.46, puddle) * 0.98));
      }
    outNormal = encodeNormal(finalN);

    // 4. Write ORM (mark orm.a = 1.0 on wet pixels so PBR GGX & RT SurfaceRefl engage even without materials.json).
    outOrm = vec4(baseAo, finalRough, baseMet, (ownMat || combWet > 0.04 || puddle > 0.02) ? 1.0 : 0.0);
    }

  if(hasEnv) {
#if defined(RAY_QUERY)
    if(!isElevatedPropOrCanopy(worldP))
#endif
      applyEnvSurface(worldP, geomN, finalN, push.timeSec, env, combWet, outDiffuse, outNormal, outOrm);
    }
  }
