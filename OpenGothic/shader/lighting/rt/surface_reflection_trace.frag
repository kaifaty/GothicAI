#version 460
#extension GL_ARB_separate_shader_objects       : enable
#extension GL_GOOGLE_include_directive          : enable
#extension GL_EXT_control_flow_attributes       : enable
#extension GL_EXT_samplerless_texture_functions : enable

#if defined(RAY_QUERY)
#include "lighting/rt/rt_common.glsl"
#endif
#include "lighting/tonemapping.glsl"
#if defined(GI_PROBES)
#include "lighting/rt/probe_common.glsl"
#include "lighting/lightstree/lights_common.glsl"
#endif
#include "scene.glsl"
#include "common.glsl"
#include "lighting/material_brdf.glsl"

// Pass 1 of pre-TAA PBR surface reflections (step 2b + Stage 3B HZB-SSR):
// Traces 1 GGX VNDF ray per reflective PBR pixel (roughness <= 0.45, excluding water/hair/eye/foliage/crown).
// Outputs vec4(radiancePostExp.rgb, rayT_cm), where rayT == 0 marks non-reflective pixels.
layout(location = 0) out vec4 outColor;

layout(push_constant, std140) uniform Push {
  uint flags; // bit 0: use SSR before RT fallback, bit 1: HZB-accelerated SSR, bits 8..9: half-res 2x2 phase
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };

layout(binding = 1) uniform sampler2D  sceneColor;  // sceneOpaque (for Hybrid/SSR)
layout(binding = 2) uniform sampler2D  gbufDiffuse; // shared with surface_reflection.mesh
layout(binding = 3) uniform sampler2D  gbufOrm;     // shared with surface_reflection.mesh
layout(binding = 4) uniform usampler2D gbufNormal;
layout(binding = 5) uniform sampler2D  zbuffer;

// Bindings 6..11 belong to rt_common.glsl when RAY_QUERY is enabled.
layout(binding = 12) uniform sampler2D skyLUT;
layout(binding = 13) uniform texture2D irradiance;
#if defined(GI_PROBES)
layout(binding = 14, std430) readonly buffer BVH  { BVHNode node[]; } lightsTree;
layout(binding = 15, std430) readonly buffer Hbo  { uint hashTable[]; };
layout(binding = 16, std430) readonly buffer Pbo  { ProbesHeader probeHeader; Probe probe[]; };
layout(binding = 17) uniform sampler2D            probesLighting;
#endif
layout(binding = 18) uniform sampler2D sceneDepth;
layout(binding = 19) uniform sampler2D ssrHzb;

#include "lighting/hzb_ssr.glsl"
#include "lighting/rt/rt_reflection.glsl"

const uint FlagUseSsr            = 1u << 0;
const uint FlagUseHzb            = 1u << 1;
const uint FlagHalfResPhaseShift = 8u;
const uint FlagHalfResPhaseMask  = 3u << 8u;

bool isReflectiveSurfaceAt(ivec2 px, out float hintOut, out vec4 ormOut, out float depthOut) {
  hintOut = texelFetch(gbufDiffuse, px, 0).a;
  if(isGBufWater(hintOut) || isGBufHair(hintOut) || isGBufEye(hintOut) || isGBufSkin(hintOut) ||
     isGBufFoliage(hintOut) || isGBufCrown(hintOut) || isGBufCloth(hintOut)) {
    ormOut   = vec4(0.0);
    depthOut = 1.0;
    return false;
    }
  ormOut = gbufOrmMaterial(texelFetch(gbufOrm, px, 0), hintOut);
  if(ormOut.a <= 0.5) {
    depthOut = 1.0;
    return false;
    }
  const float specW = materialSpecularWeight(ormOut.g, ormOut.b);
  const float surfW = surfaceReflWeight(ormOut.g, ormOut.b);
  if(specW * surfW <= 0.005) {
    depthOut = 1.0;
    return false;
    }
  depthOut = texelFetch(zbuffer, px, 0).r;
  return depthOut < 0.999995;
  }

// Spatio-temporal R2 + IGN low-discrepancy 2D sequence in [0, 1) for 1-spp VNDF sampling.
vec2 sampleXi(ivec2 px, uint frame) {
  const float ign = fract(52.9829189 * fract(dot(vec2(px), vec2(0.06711056, 0.00583715))));
  const vec2  h   = rtHaltonJitter(frame) + vec2(0.5);
  const float u1  = fract(ign + h.x);
  const float u2  = fract(ign * 1.61803399 + h.y);
  return vec2(u1, u2);
  }

// Heitz 2018 VNDF sampling in world space with lobe tail clamp (`u1 *= 0.70`) to eliminate grazing fireflies.
vec3 sampleGGXVNDF(vec3 V, vec3 N, float roughness, vec2 xi) {
  if(roughness < 0.10)
    return reflect(-V, N);

  const float alpha = max(roughness * roughness, 0.004);
  const vec3  up    = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  const vec3  T     = normalize(cross(up, N));
  const vec3  B     = cross(N, T);

  // Transform view vector to tangent space and stretch by alpha.
  const vec3 Ve = vec3(dot(V, T), dot(V, B), max(dot(V, N), 0.001));
  const vec3 Vh = normalize(vec3(alpha * Ve.x, alpha * Ve.y, Ve.z));

  const float lensq = Vh.x*Vh.x + Vh.y*Vh.y;
  const vec3  T1    = lensq > 1e-6 ? vec3(-Vh.y, Vh.x, 0.0) * inversesqrt(lensq) : vec3(1.0, 0.0, 0.0);
  const vec3  T2    = cross(Vh, T1);

  // Tail-clamped disk sample (core 70% energy cone eliminates grazing 1-spp fireflies).
  const float r   = sqrt(clamp(xi.x * 0.70, 0.0, 0.70));
  const float phi = 2.0 * M_PI * xi.y;
  const float t1  = r * cos(phi);
  float       t2  = r * sin(phi);
  const float s   = 0.5 * (1.0 + Vh.z);
  t2 = (1.0 - s) * sqrt(max(1.0 - t1*t1, 0.0)) + s * t2;

  const vec3 Nh = t1 * T1 + t2 * T2 + sqrt(max(0.0, 1.0 - t1*t1 - t2*t2)) * Vh;
  const vec3 Ne = normalize(vec3(alpha * Nh.x, alpha * Nh.y, max(0.0, Nh.z)));
  const vec3 H  = normalize(T * Ne.x + B * Ne.y + N * Ne.z);
  vec3       L  = reflect(-V, H);
  if(dot(L, N) <= 0.02)
    L = reflect(-V, N);
  return normalize(L);
  }

float ssrEdgeFade(vec2 uv) {
  const vec2 e = min(uv, vec2(1.0) - uv);
  return smoothstep(0.0, 0.08, e.x) * smoothstep(0.0, 0.08, e.y);
  }

vec4 ssrShortTrace(vec3 origNdc, vec3 start, vec3 refl, float jitter01, out float hitDistOut) {
  hitDistOut = SkyRayT;
  if((push.flags & FlagUseHzb) != 0u) {
    const float maxDist =
#if defined(RAY_QUERY)
        1500.0; // 15 m HZB screen-space hit before RT fallback in Hybrid mode
#else
        2800.0; // 28 m HZB screen-space trace in SSR-only mode (Metal / non-RT)
#endif
    const int steps =
#if defined(RAY_QUERY)
        28;
#else
        40;
#endif
    vec2  hUv   = vec2(0.0);
    float hZ    = 1.0;
    float hFade = 0.0;
    if(hzbSsrTrace(sceneDepth, ssrHzb, start, refl, maxDist, steps, 28.0, 0.03, jitter01, hUv, hZ, hFade)) {
      const vec4 hp4 = scene.viewProjectInv * vec4(hUv * 2.0 - vec2(1.0), hZ, 1.0);
      if(hp4.w > 0.001) {
        hitDistOut = max(length(hp4.xyz / hp4.w - start), 1.0);
        return vec4(textureLod(sceneColor, hUv, 0).rgb, hFade);
        }
      }
    return vec4(0.0);
    }

  const int   Steps   = 20;
  const float MaxDist = 1200.0; // 12 m short-range screen-space hit (catches hero/NPCs in Hybrid mode)
  const vec4  dest4   = scene.viewProject * vec4(start + refl * MaxDist, 1.0);
  if(dest4.w <= 0.001)
    return vec4(0.0);
  const vec3 dest = dest4.xyz / dest4.w;

  vec3  prevPos  = origNdc;
  float prevLinZ = linearDepth(origNdc.z, scene.clipInfo);

  for(int i = 1; i <= Steps; ++i) {
    const float t   = (float(i) / float(Steps));
    const vec3  pos = mix(origNdc, dest, t * t);
    if(abs(pos.x) > 1.0 || abs(pos.y) > 1.0 || pos.z <= 0.0 || pos.z >= 1.0)
      break;
    const vec2  uv  = pos.xy * 0.5 + vec2(0.5);
    const float z   = textureLod(sceneDepth, uv, 0).r;
    if(z >= 0.999995) {
      prevPos  = pos;
      prevLinZ = linearDepth(pos.z, scene.clipInfo);
      continue;
      }
    const float rayLinZ = linearDepth(pos.z, scene.clipInfo);
    const float hitLinZ = linearDepth(z,     scene.clipInfo);
    const float diffZ   = rayLinZ - hitLinZ;
    if(diffZ > 0.0 && diffZ < max(45.0, abs(rayLinZ - prevLinZ) * 1.5)) {
      const float edge = ssrEdgeFade(uv);
      if(edge <= 0.01)
        return vec4(0.0);
      const vec4 hp4 = scene.viewProjectInv * vec4(pos.xy, z, 1.0);
      hitDistOut = max(length(hp4.xyz / hp4.w - start), 1.0);
      return vec4(textureLod(sceneColor, uv, 0).rgb, edge);
      }
    prevPos  = pos;
    prevLinZ = rayLinZ;
    }
  return vec4(0.0);
  }

#if !defined(RAY_QUERY)
vec3 ssrSkyIrradiance(vec3 n) {
  ivec3 d;
  d.x = n.x >= 0.0 ? 1 : 0;
  d.y = n.y >= 0.0 ? 1 : 0;
  d.z = n.z >= 0.0 ? 1 : 0;

  n = n * n;
  vec3 diff = vec3(0.0);
  diff += n.x * texelFetch(irradiance, ivec2(0 + d.x, 0), 0).rgb;
  diff += n.y * texelFetch(irradiance, ivec2(2 + d.y, 0), 0).rgb;
  diff += n.z * texelFetch(irradiance, ivec2(4 + d.z, 0), 0).rgb;
  return diff;
  }
#endif

vec3 unprojectPx(ivec2 px, float d) {
  const vec2 uv  = (vec2(px) + vec2(0.5)) * scene.screenResInv;
  const vec2 ndc = uv * 2.0 - vec2(1.0);
  const vec4 p4  = scene.viewProjectInv * vec4(ndc.x, ndc.y, d, 1.0);
  return p4.xyz / p4.w;
  }

// Reconstruct true geometric triangle normal from 4-neighbor depth (minimum depth jump per axis avoids
// silhouette spikes; falls back to shading normal on 1-px thin geometry).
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

void main() {
  const ivec2 res = textureSize(zbuffer, 0);
#if defined(HALF_RES)
  const ivec2 halfCoord = ivec2(gl_FragCoord.xy);
  const ivec2 qBase     = halfCoord * 2;
  const uint  phase     = (push.flags & FlagHalfResPhaseMask) >> FlagHalfResPhaseShift;
  const ivec2 p0        = ivec2(int(phase & 1u), int((phase >> 1u) & 1u));
  const ivec2 offsets[4] = ivec2[4](
    p0,
    ivec2(p0.x ^ 1, p0.y),
    ivec2(p0.x,     p0.y ^ 1),
    ivec2(p0.x ^ 1, p0.y ^ 1)
  );
  ivec2 fragCoord = ivec2(0);
  float hint      = 0.0;
  vec4  orm       = vec4(0.0);
  float depth     = 1.0;
  bool  found     = false;
  [[unroll]]
  for(int i = 0; i < 4; ++i) {
    const ivec2 cand = qBase + offsets[i];
    if(cand.x < res.x && cand.y < res.y && isReflectiveSurfaceAt(cand, hint, orm, depth)) {
      fragCoord = cand;
      found     = true;
      break;
      }
    }
  if(!found)
    discard;
#else
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  float hint  = 0.0;
  vec4  orm   = vec4(0.0);
  float depth = 1.0;
  if(!isReflectiveSurfaceAt(fragCoord, hint, orm, depth))
    discard;
#endif

  const vec2  uv      = (vec2(fragCoord) + vec2(0.5)) * scene.screenResInv;
  const vec2  ndc     = uv * 2.0 - vec2(1.0);
  const vec4  start4  = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth, 1.0);
  const vec3  start   = start4.xyz / start4.w;
  const float linZ    = linearDepth(depth, scene.clipInfo);
  const vec3  norm    = normalFetch(gbufNormal, fragCoord);
  const vec3  toCam   = scene.camPos - start;
  const float camDist = length(toCam);
  const vec3  viewV   = toCam / max(camDist, 1e-4);

  // Clamp grazing normal-mapped shading normals slightly toward viewV so reflect(-V, N) never shoots into the surface.
  vec3 shadeN = norm;
  const float nv = dot(shadeN, viewV);
  if(nv < 0.05)
    shadeN = normalize(shadeN + viewV * (0.05 - nv));

  const vec3 geomN = reconstructGeomNormal(fragCoord, res, start, linZ, viewV, shadeN);

  const vec2 xi   = sampleXi(fragCoord, scene.taaFrame);
  vec3       refl = sampleGGXVNDF(viewV, shadeN, orm.g, xi);

  // Smoothly lift reflection rays that steep normal maps aim toward or behind the geometric triangle plane
  // back toward the geometric mirror direction, preventing wall self-intersection and grazing stipple.
  const float minRg = min(0.22, max(dot(viewV, geomN) * 0.6, 0.10));
  const float rg    = dot(refl, geomN);
  if(rg < minRg) {
    const vec3  geomRefl = reflect(-viewV, geomN);
    const float gRg      = max(dot(geomRefl, geomN), minRg + 0.01);
    const float t        = clamp((minRg - rg) / (gRg - rg), 0.0, 1.0);
    refl = normalize(mix(refl, geomRefl, t));
    }

  const vec3 sky  = textureSkyLUT(skyLUT, vec3(0, RPlanet, 0), refl, scene.sunDir) * scene.GSunIntensity * scene.exposure;

#if defined(RAY_QUERY)
  const float pixelAngle = 2.0 * scene.screenResInv.y / max(abs(scene.project[1][1]), 0.1);
  const float lobeSpread = 0.5 * orm.g * orm.g;
  const float originBias = clamp(camDist * 0.0025, 2.0, 8.0);
  const uint  cullMask   = CM_Opaque | CM_Transparent | CM_Water;

  vec4 resColor;
  if((push.flags & FlagUseSsr) != 0u) {
    float ssrDist = SkyRayT;
    const vec4 ssr = ssrShortTrace(vec3(ndc, depth), start, refl, xi.x, ssrDist);
    if(ssr.a >= 0.99) {
      resColor = vec4(ssr.rgb, ssrDist);
      } else {
      const vec4 rt = rtTraceReflection(start, geomN, refl, sky, camDist, pixelAngle, lobeSpread, originBias, 2.0, cullMask);
      resColor = (ssr.a > 0.0) ? vec4(mix(rt.rgb, ssr.rgb, ssr.a), mix(rt.a, ssrDist, ssr.a)) : rt;
      }
    } else {
    resColor = rtTraceReflection(start, geomN, refl, sky, camDist, pixelAngle, lobeSpread, originBias, 2.0, cullMask);
    }
#else
  // SSR-only path (Metal / non-RT): HZB-accelerated screen-space trace with sky/irradiance fallback
  // matching ambient_light.frag's roughness-blended specular environment.
  const vec3 skyIrr      = ssrSkyIrradiance(refl) * scene.exposure;
  const vec3 fallbackSky = mix(sky, skyIrr, orm.g * orm.g);
  float ssrDist = SkyRayT;
  const vec4 ssr = ssrShortTrace(vec3(ndc, depth), start, refl, xi.x, ssrDist);
  vec4 resColor = (ssr.a > 0.0)
      ? vec4(mix(fallbackSky, ssr.rgb, ssr.a), mix(SkyRayT, ssrDist, ssr.a))
      : vec4(fallbackSky, SkyRayT);
#endif

  // Gentle firefly cap (24x post-exposure white) preserves bright sun/torch glints while stopping 1-spp spikes.
  const float luma = dot(resColor.rgb, vec3(0.2126, 0.7152, 0.0722));
  if(luma > 24.0)
    resColor.rgb *= 24.0 / luma;

  outColor = vec4(max(resColor.rgb, vec3(0.0)), max(resColor.a, 1.0));
  }
