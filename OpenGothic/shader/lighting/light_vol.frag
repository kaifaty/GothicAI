#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#if defined(RAY_QUERY)
#extension GL_EXT_ray_query               : require
#endif

#include "scene.glsl"
#include "common.glsl"
#if defined(VIRTUAL_SHADOW)
#include "virtual_shadow/vsm_common.glsl"
#endif

// Half-res additive volumetric point-light single scattering pass (Stage 2 / item 1;
// reports/render-features/2026-12-01-volumetric-lights/README.md).
// Reuses light.vert + Resources::cubeIbo() for GPU frustum culling & FSQ camera-overlap handling.
// Uses Kulla-Fajardo 2012 equi-angular importance sampling so 8 stratified steps + bilateral/TAA
// converge smoothly with zero 1/d^2 fireflies, and per-step RT/VSM visibility prevents wall leaks.

layout(location = 0) out vec4 outColor;

layout(push_constant, std140) uniform Pbo {
  vec3  origin;    // offset 0: matches light.vert Pbo.origin
  float baseScale; // DefaultDensity * scaleMul (1/m)
  float mieG;      // forward Mie anisotropy
  float nightMix;  // 0: day, 1: night/dusk
  float wetAir;    // 0..1 rain/wetness mist boost
  uint  flags;     // bit 0: has RT TLAS, bit 1: has VSM omni
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 3) uniform sampler2D depthTex;
layout(binding = 4, std430) readonly buffer SsboLighting {
  LightSource lights[];
  };
#if defined(VIRTUAL_SHADOW)
layout(binding = 5, std430) readonly buffer Omni { uint pageTblOmni[]; };
layout(binding = 6)         uniform sampler2D pageData;
#elif defined(RAY_QUERY)
layout(binding = 6)         uniform accelerationStructureEXT topLevelAS;
#endif

layout(binding = 13) uniform sampler2D cookie1;
layout(binding = 14) uniform sampler2D cookie2;
layout(binding = 15) uniform sampler2D cookie3;
layout(binding = 16) uniform sampler2D cookie4;

layout(location = 0) in vec4      cenPosition;
layout(location = 1) in vec3      color;
layout(location = 2) in flat uint lightId;
layout(location = 3) in flat float cookie;
layout(location = 4) in flat float nearLimit;

const uint  VolFlagHasRt  = 1u << 0;
const uint  VolFlagHasVsm = 1u << 1;
const uint  VolMaskOpaque = 0x1u; // matches lighting/rt/rt_common.glsl CM_Opaque
const int   VolSteps      = 6;

float cookieMask(vec3 dir) {
  const float a  = -fract(cookie) * (2.0 * M_PI);
  const vec3  l  = vec3(cos(a) * dir.x - sin(a) * dir.z, dir.y, sin(a) * dir.x + cos(a) * dir.z);
  const vec3  g  = vec3(-l.x, l.y, l.z);
  const vec2  uv = vec2(atan(g.z, g.x) / (2.0 * M_PI) + 0.5, acos(clamp(g.y, -1.0, 1.0)) / M_PI);
  switch(int(cookie)) {
    case 1: return textureLod(cookie1, uv, 0).r;
    case 2: return textureLod(cookie2, uv, 0).r;
    case 3: return textureLod(cookie3, uv, 0).r;
    case 4: return textureLod(cookie4, uv, 0).r;
    }
  return 1.0;
  }

// Dual-lobe Henyey-Greenstein phase function (integrates to 1.0 over 4*pi):
// crisp 80% forward Mie aureole around the flame + 20% isotropic air haze (avoids muddy wall veil).
float dualPhase(float cosTheta, float g) {
  const float inv4Pi = 1.0 / (4.0 * M_PI);
  const float g2     = g * g;
  const float denom  = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
  const float hg     = (1.0 - g2) * inv4Pi / (denom * sqrt(denom));
  return 0.80 * hg + 0.20 * inv4Pi;
  }

#if defined(VIRTUAL_SHADOW)
const float OmniZk = 0.0309278; // matches light.frag vsmApplyProjective: k = zNear / (zFar - zNear)

float vsmOmniVis(vec3 P, float R, vec2 atlasInv, float indoor) {
  const uint face  = vsmLightDirToFace(P);
  const uint pageD = pageTblOmni[lightId * 6u + face];
  // An unallocated +Y sky face (face 2) on an outdoor lamp is open night sky; unallocated horizontal/indoor
  // faces were never visible on screen (behind solid walls/ceilings) and stay shadowed to prevent wall leaks.
  if((pageD & 0xFu) == 0u)
    return (face == 2u && indoor < 0.5) ? 1.0 : 0.0;
  const vec2  org = vec2(unpackVsmPageId(pageD >> 16u) * VSM_PAGE_SIZE);
  const float sz  = float((pageD & 0xFu) * VSM_PAGE_SIZE);
  const vec3  Pf  = vsmMapDirToFace(P, face);
  if(Pf.z <= 1e-3)
    return 1.0;
  const vec2  t   = clamp(((Pf.xy / Pf.z) * 0.5 + 0.5) * sz, vec2(0.5), vec2(sz - 0.5));
  const float z   = textureLod(pageData, (org + t) * atlasInv, 0.0).r;
  if(z <= 0.0)
    return 1.0;
  const float occ  = (OmniZk / (z + OmniZk)) * R;
  const float bias = 2.0 + (1.2 / sz) * Pf.z;
  return (occ < Pf.z - bias) ? 0.0 : 1.0;
  }
#endif

void main() {
  const float R = cenPosition.w;
  if(R <= 1.0 || push.baseScale <= 1e-5)
    discard;
  if(max(color.r, max(color.g, color.b)) <= 1e-4)
    discard;

  // Skip static invisible 2002 room bounce-fill lights (volScale == 0 set in LightGroup::add).
  const float volScale = lights[lightId].volScale;
  if(volScale <= 1e-4)
    discard;

  // Compute live atmospheric scattering density sigma_s (1/m) directly from GPU scene.fogSkyVis
  // (no CPU readback): clear noon stays crisp (0.04x), interiors reach 0.72x for real flickering torches,
  // night outdoors reaches 1.0x, and rain boosts outdoor mist up to ~2.65x.
  const float indoor  = 1.0 - smoothstep(0.10, 0.58, scene.fogSkyVis);
  const float baseEnv = max(0.04, max(push.nightMix, indoor * 0.72));
  const float outdoor = 1.0 - indoor * 0.85;
  const float mistMul = 1.0 + push.wetAir * 1.65 * outdoor;
  const float density = clamp(push.baseScale * baseEnv * mistMul, 0.0, 0.12);
  if(density * volScale <= 5e-4)
    discard;

#if defined(VIRTUAL_SHADOW)
  // Reject lights that illuminate zero visible pixels on screen (hidden behind walls/in closed rooms).
  uint anyFace = 0u;
  for(uint f = 0u; f < 6u; ++f)
    anyFace |= (pageTblOmni[lightId * 6u + f] & 0xFu);
  if(anyFace == 0u)
    discard;
  const vec2 atlasInv = 1.0 / vec2(textureSize(pageData, 0));
#endif

  // Anchor each quarter-res texel (qx, qy) to full-res depth pixel (4*qx + 1, 4*qy + 1) for exact bilateral pairing,
  // and unproject via LWC matrix + push.origin (exact match with light.frag).
  const ivec2 fullRes = textureSize(depthTex, 0);
  const ivec2 fullPx  = min(ivec2(gl_FragCoord.xy) * 4 + ivec2(1), fullRes - ivec2(1));
  const float depth   = texelFetch(depthTex, fullPx, 0).r;
  const vec2  ndc     = ((vec2(fullPx) + vec2(0.5)) / vec2(fullRes)) * 2.0 - vec2(1.0);

  const vec4  far4    = scene.viewProjectLwcInv * vec4(ndc, min(depth, 0.99999), 1.0);
  const vec3  hitPos  = far4.xyz / far4.w + push.origin;
  const vec3  rayVec  = hitPos - scene.camPos;
  const float rayLen  = length(rayVec);
  if(rayLen <= 1e-3)
    discard;
  const vec3  rayDir  = rayVec / rayLen;
  const float hitT    = (depth >= 0.999995) ? 100000.0 : rayLen;

  // Anchor volumetric center to the actual visual flame (e.g. +85 cm above pole light on base FIRETREE_LAMP).
  const float volOffY = lights[lightId].volOffsetY;
  const vec3  volPos  = cenPosition.xyz + vec3(0.0, volOffY, 0.0);

  // Analytical ray-sphere intersection with (volPos, R).
  const vec3  oc   = scene.camPos - volPos;
  const float b    = dot(oc, rayDir);
  const float c    = dot(oc, oc) - R * R;
  const float disc = b * b - c;
  if(disc <= 0.0)
    discard;

  const float sqrtD  = sqrt(disc);
  const float tEnter = max(14.0, -b - sqrtD);
  const float tExit  = min(hitT, -b + sqrtD);
  if(tExit <= tEnter + 1.0)
    discard;

  // Distance fade beyond 55-95 m so distant horizon lanterns don't waste shadow work.
  const float lightCamDist = length(oc);
  const float farFade      = 1.0 - smoothstep(5500.0, 9500.0, lightCamDist);
  if(farFade <= 0.001)
    discard;

#if !defined(RAY_QUERY) && !defined(VIRTUAL_SHADOW)
  // Unshadowed fallback (e.g. Metal without VSM): reject lights whose flame sits behind an opaque wall.
  const vec4 lClip = scene.viewProject * vec4(volPos, 1.0);
  if(lClip.w > 1.0) {
    const vec2 lUv = (lClip.xy / lClip.w) * 0.5 + vec2(0.5);
    if(all(greaterThanEqual(lUv, vec2(0.0))) && all(lessThanEqual(lUv, vec2(1.0)))) {
      const float zCenter = textureLod(depthTex, lUv, 0.0).r;
      const float linWall = linearDepth(zCenter, scene.clipInfo);
      const float linLamp = linearDepth(clamp(lClip.z / lClip.w, 0.0, 1.0), scene.clipInfo);
      if(zCenter < 0.99999 && linWall + 45.0 < linLamp)
        discard;
      }
    }
#endif

  // Equi-angular importance sampling (Kulla & Fajardo 2012) around the actual visual flame volPos:
  // tighter physical core (30 cm) produces a luminous golden aureole around the flame cage rather than
  // a wide muddy haze over dark stone walls.
  const float srcCm    = max(lights[lightId].sourceSize, 6.0);
  const float coreCm   = max(30.0, srcCm * 2.4);
  const float tClosest = -b;
  const float perpSq   = max(dot(oc, oc) - tClosest * tClosest, 0.0);
  const float D        = sqrt(perpSq + coreCm * coreCm);
  const float thetaA   = atan(tEnter - tClosest, D);
  const float thetaB   = atan(tExit  - tClosest, D);
  const float dTheta   = thetaB - thetaA;
  if(dTheta <= 1e-4)
    discard;

  const float jitter   = interleavedGradientNoise(gl_FragCoord.xy + 5.588238 * float(scene.taaFrame & 63u));
  const float nearCut  = clamp(max(36.0, srcCm * 1.4), 36.0, R * 0.28);
  const float vsmCut   = (volOffY > 15.0) ? max(nearCut, 65.0) : nearCut;
  const float refR     = min(R, 600.0);
  const float refR2    = refR * refR;
  const float invR     = 1.0 / R;
  const float core2    = coreCm * coreCm;
  const float volLimit = (nearLimit > 0.0) ? min(nearLimit, 20.0)
                       : ((scene.lampNearKnee > 0.0) ? min(scene.lampNearKnee, 20.0) : 20.0);
  const float volKnee  = 0.4 * volLimit;
  const float rainSpread = push.wetAir * outdoor * 0.70;

  float accum = 0.0;

  for(int i = 0; i < VolSteps; ++i) {
    const float u     = (float(i) + jitter) / float(VolSteps);
    const float theta = thetaA + u * dTheta;
    const float t     = clamp(tClosest + D * tan(theta), tEnter, tExit);
    const vec3  sPos  = scene.camPos + rayDir * t;
    const vec3  ldir  = sPos - volPos;
    const float d2    = dot(ldir, ldir);
    const float dist  = sqrt(d2);
    if(dist >= R)
      continue;

    float vis = 1.0;
#if defined(RAY_QUERY)
    if((push.flags & VolFlagHasRt) != 0u && dist > nearCut) {
      const vec3 toLight = -ldir / dist;
      rayQueryEXT rq;
      rayQueryInitializeEXT(rq, topLevelAS,
                            gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT,
                            VolMaskOpaque, sPos, 2.0, toLight, dist - nearCut);
      while(rayQueryProceedEXT(rq)) {}
      if(rayQueryGetIntersectionTypeEXT(rq, true) != gl_RayQueryCommittedIntersectionNoneEXT)
        vis = 0.0;
      }
#elif defined(VIRTUAL_SHADOW)
    if(dist > vsmCut)
      vis = vsmOmniVis(sPos - cenPosition.xyz, R, atlasInv, indoor);
#endif
    if(vis <= 0.0)
      continue;

    const vec3 dirFromLight = ldir / max(dist, 1e-3);
    if(cookie > 0.0)
      vis *= cookieMask(dirFromLight);
    if(vis <= 0.0)
      continue;

    // Tight cubic falloff (1 - d/R)^3 in dry air / interiors keeps dark walls crisp and contrasty;
    // opens smoothly toward (1 - d/R)^2 in heavy rain so wet mist envelopes streetlamps.
    const float edge   = max(1.0 - dist * invR, 0.0);
    const float radial = edge * edge * mix(edge, 1.0, rainSpread);
    float att = (refR2 / max(d2 + core2, 1.0)) * radial;
    if(att > volKnee)
      att = volKnee + (volLimit - volKnee) * (1.0 - exp(-(att - volKnee) / (volLimit - volKnee)));

    // Equi-angular differential step length (meters): dt = (dTheta/N) * (D^2 + (t - tClosest)^2) / D.
    const float dtOff = t - tClosest;
    const float dtM   = ((dTheta / float(VolSteps)) * (D * D + dtOff * dtOff) / D) * 0.01;

    // Forward Mie aureole peaks when light-to-sample points toward camera (-rayDir).
    const float cosTheta = dot(dirFromLight, -rayDir);
    const float phase    = dualPhase(cosTheta, push.mieG);

    // Subtle ground/harbour mist gradient + Beer-Lambert extinction along light->sample->camera path.
    const float heightMod = mix(1.10, 0.88, smoothstep(-100.0, 2200.0, sPos.y));
    const float ext       = exp(-density * 1.15 * (t + dist) * 0.01);

    accum += att * phase * vis * heightMod * ext * dtM;
    }

  if(accum <= 1e-6)
    discard;

#if !defined(RAY_QUERY) && !defined(VIRTUAL_SHADOW)
  accum *= 0.65;
#endif

  // Preserve warm golden chroma through AgX so halos read as luminous firelight instead of dusty brown haze.
  const float cLum     = dot(color, vec3(0.2126, 0.7152, 0.0722));
  const vec3  volColor = max(mix(vec3(cLum), color, 1.18), vec3(0.0));
  const vec3  radiance = volColor * (accum * density * volScale * farFade * max(1.0, scene.exposure) * 0.25);
  outColor = vec4(max(radiance, vec3(0.0)), 0.0);
  }
