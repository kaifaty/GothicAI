#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#if defined(RAY_QUERY)
#extension GL_EXT_ray_query               : require
#endif

#include "scene.glsl"
#include "common.glsl"
#include "lighting/wetness.glsl"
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
  uint  flags; // bit 0: has input gbufOrm, bit 1: has RT TLAS
  float pad0, pad1, pad2;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D  gbufDiffuse;
layout(binding = 2) uniform usampler2D gbufNormal;
layout(binding = 3) uniform sampler2D  gbufOrm;
layout(binding = 4) uniform sampler2D  zbuffer;
// When RAY_QUERY is defined, bindings 6..11 belong to rt_common.glsl (topLevelAS at binding 6).

const uint WetFlagHasOrm = 1u << 0;
const uint WetFlagHasRt  = 1u << 1;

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

  if(push.wetness <= 0.001)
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
     isGBufFoliage(hint) || isGBufCrown(hint) || isGBufWindow(hint))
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

  // Downward-facing undersides/ceilings stay dry.
  const float upFacing = smoothstep(-0.18, 0.12, geomN.y);
  if(upFacing <= 0.001)
    return;

  // Fade wetness gently in the far horizon (65-110 m) to avoid tracing unnecessary sky-horizon rays.
  const float farFade = 1.0 - smoothstep(6500.0, 11000.0, camDist);
  if(farFade <= 0.001)
    return;

  // Per-pixel roof / overhang / indoor shelter check.
  const float skyExposure = computeRainExposure(worldP, geomN, px);
  if(skyExposure <= 0.001)
    return;

  const bool  ownMat   = hasOrm && ormIn.a > 0.5;
  const float baseAo   = ownMat ? ormIn.r : 1.0;
  const float baseR    = ownMat ? ormIn.g : 0.86;
  const float baseMet  = ownMat ? ormIn.b : 0.0;

  // Local wetness scaled by sky shelter, upward exposure & distance.
  // Vertical walls get slightly less soaking (~0.72x) than open horizontal stone (1.0x), plus vertical rain streaks.
  const float slopeFactor = mix(0.68, 1.0, smoothstep(0.05, 0.70, geomN.y));
  const float streaks     = wetWallStreaks(worldP, geomN, push.timeSec, push.rippleIntensity);
  const float localWet    = clamp(push.wetness * skyExposure * upFacing * farFade * (slopeFactor + 0.28 * streaks), 0.0, 1.0);

  // Standing puddles on upward-facing solid ground (crevices & mortar joints flood before cobblestone crowns).
  const float luma   = dot(diff.rgb, vec3(0.2126, 0.7152, 0.0722));
  float       puddle = wetPuddleMask(worldP, geomN, baseAo, luma, push.puddleLevel * skyExposure * farFade) *
                       (1.0 - baseMet);
#if defined(RAY_QUERY)
  if(puddle > 0.01 && isElevatedPropOrCanopy(worldP))
    puddle = 0.0;
#endif

  // 1. Porous albedo darkening (deeper in soaked puddles & capillary rim; preserves hue & deepens wet stone chroma).
  const float darkStrength = clamp(max(localWet * 0.85, puddle * 1.15), 0.0, 1.0);
  outDiffuse.rgb = wetPorousAlbedo(diff.rgb, baseR, baseMet, darkStrength);

  // 2. Roughness drop:
  //    - Damp non-puddle surfaces (walls, wet cobble crowns, wooden barrels/crates) stay in 0.46..0.54,
  //      giving realistic GGX sun/lantern sheen + GI probe specular WITHOUT triggering mirror RT SurfaceRefl
  //      (which starts below 0.45 and would make wet barrels/wood look lacquered/plastic).
  //    - Standing puddles use a crisp physical water meniscus (smoothstep 0.18..0.48) snapping to roughness 0.022
  //      so lantern & building reflections stay razor-sharp without blurry intermediate orange plastic halos.
  const float dampTarget   = mix(0.54, 0.46, streaks * 0.55 + 0.45 * localWet);
  const float dampRough    = mix(baseR, min(baseR, dampTarget), localWet * 0.88);
  const float waterSurface = smoothstep(0.18, 0.48, puddle);
  const float puddleRough  = 0.022;
  const float finalRough   = clamp(mix(dampRough, puddleRough, waterSurface), 0.022, 1.0);

  // 3. Normal flattening in puddles + animated concentric raindrop ripples.
  vec3 finalN = shadeN;
  if(puddle > 0.05) {
    const vec2 rippleGrad = wetRainRipples(worldP.xz, push.timeSec, push.rippleIntensity, camDist);
    const vec3 puddleN    = normalize(vec3(rippleGrad.x, 1.0, rippleGrad.y));
    finalN = normalize(mix(shadeN, puddleN, smoothstep(0.14, 0.46, puddle) * 0.98));
    }
  outNormal = encodeNormal(finalN);

  // 4. Write ORM (mark orm.a = 1.0 on wet pixels so PBR GGX & RT SurfaceRefl engage even without materials.json).
  outOrm = vec4(baseAo, finalRough, baseMet, (ownMat || localWet > 0.04 || puddle > 0.02) ? 1.0 : 0.0);
  }
