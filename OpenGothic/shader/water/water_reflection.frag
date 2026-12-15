#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#if defined(RAY_QUERY) || defined(HALF_RES)
#extension GL_EXT_control_flow_attributes : enable
#endif

#if defined(RAY_QUERY)
#include "lighting/rt/rt_common.glsl"
#include "lighting/tonemapping.glsl"
#endif
#if defined(GI_PROBES)
#include "lighting/rt/probe_common.glsl"
#include "lighting/lightstree/lights_common.glsl"
#endif
#include "scene.glsl"
#include "common.glsl"

// Pass 1 of decoupled water reflections:
// Traces 1 coherent ray per water pixel off the smooth macro water plane (0,1,0) with Halton subpixel
// jitter across TAA frames. Outputs vec4(rawRadiance.rgb, rayT_cm), where rayT==0 marks non-water pixels.
layout(location = 0) out vec4 outColor;

#if defined(RAY_QUERY) || defined(HALF_RES) || defined(SSR)
layout(push_constant, std140) uniform Push {
  uint flags; // bit 0: use SSR before RT fallback, bit 1: HZB-accelerated SSR, bits 8..9: half-res 2x2 phase
  } push;
#endif

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };

layout(binding = 1) uniform sampler2D  sceneColor;
layout(binding = 2) uniform sampler2D  gbufDiffuse; // shared with water_reflection.mesh
layout(binding = 3) uniform usampler2D gbufNormal;
layout(binding = 4) uniform sampler2D  gbufDepth;
layout(binding = 5) uniform sampler2D  zbuffer;

// Bindings 6..11 belong to rt_common.glsl when RAY_QUERY is enabled.
layout(binding = 12) uniform sampler2D skyLUT;

#if defined(RAY_QUERY)
layout(binding = 13) uniform texture2D irradiance;
#endif
#if defined(GI_PROBES)
layout(binding = 14, std430) readonly buffer BVH  { BVHNode node[]; } lightsTree;
layout(binding = 15, std430) readonly buffer Hbo  { uint hashTable[]; };
layout(binding = 16, std430) readonly buffer Pbo  { ProbesHeader probeHeader; Probe probe[]; };
layout(binding = 17) uniform sampler2D            probesLighting;
#endif

#if defined(SSR)
layout(binding = 19) uniform sampler2D ssrHzb;
#include "lighting/hzb_ssr.glsl"
#endif

#include "lighting/rt/rt_reflection.glsl"

const uint FlagUseSsr            = 1u << 0;
const uint FlagUseHzb            = 1u << 1;
const uint FlagHalfResPhaseShift = 8u;
const uint FlagHalfResPhaseMask  = 3u << 8u;

float intersectPlane(const vec3 pos, const vec3 dir, const vec4 plane) {
  float dist = dot(vec4(pos,1.0), plane);
  float step = -dot(plane.xyz,dir);
  if(abs(step)<=0.0)
    return 0;
  return dist/step;
  }

float intersectFrustum(const vec3 pos, const vec3 dir) {
  float ret = 0;
  for(int i=0; i<6; ++i) {
    if(i==0 || i==1)
      continue;
    float len = intersectPlane(pos,dir,scene.frustrum[i]);
    if(len>0 && (len<ret || ret==0))
      ret = len;
    }
  return ret;
  }

float ssrEdgeFade(vec2 uv) {
  const vec2 e = min(uv, vec2(1.0) - uv);
  return smoothstep(0.0, 0.08, e.x) * smoothstep(0.0, 0.08, e.y);
  }

vec4 ssrTrace(vec3 orig, vec3 start, vec3 refl, out float hitDistOut, out int occludedOut) {
#if defined(RAY_QUERY)
  const int   SSR_STEPS  = 32;
  const float MaxSsrDist = 5500.0;
#else
  const int   SSR_STEPS  = 64;
#endif
  const float ZBias      = 0.0;

  hitDistOut  = SkyRayT;
  occludedOut = 0;

#if defined(SSR)
  if((push.flags & FlagUseHzb) != 0u) {
    const float maxDist =
#if defined(RAY_QUERY)
        MaxSsrDist;
#else
        40000.0;
#endif
    const float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 5.588238 * float(scene.taaFrame & 63u),
                                                      vec2(0.06711056, 0.00583715))));
    vec2  hUv   = vec2(0.0);
    float hZ    = 1.0;
    float hFade = 0.0;
    // Hierarchical Z-buffer (min-depth 5-mip pyramid) traversal: skips 32x32 empty sky/air cells in 1 step.
    if(hzbSsrTrace(zbuffer, ssrHzb, start, refl, maxDist, 48, 35.0, 0.035, jitter, hUv, hZ, hFade)) {
      const vec3 hitNdc = vec3(hUv * 2.0 - vec2(1.0), hZ);
      const vec4 hitW4  = scene.viewProjectInv * vec4(hitNdc, 1.0);
      if(abs(hitW4.w) > 1e-7) {
        hitDistOut = max(length(hitW4.xyz / hitW4.w - start), 1.0);
        float weight = hFade;
#if defined(RAY_QUERY)
        weight *= 1.0 - smoothstep(2500.0, MaxSsrDist, hitDistOut);
#endif
        if(weight > 0.001)
          return vec4(textureLod(sceneColor, hUv, 0).rgb, weight);
        }
      }
    return vec4(0.0);
    }
#endif

  float rayLen = intersectFrustum(start, refl);
  if(rayLen<=0.0)
    return vec4(0.0);
#if defined(RAY_QUERY)
  rayLen = min(rayLen, MaxSsrDist);
#endif

  const vec4  dest4 = scene.viewProject * vec4(start + refl*rayLen, 1.0);
  const vec3  dest  = dest4.xyz / dest4.w;
  const float off   = 0.5;

  vec3  prevPos  = orig;
  float prevLinZ = linearDepth(orig.z, scene.clipInfo);
  vec2  hitUv    = orig.xy*0.5 + vec2(0.5);
  vec3  hitNdc   = orig;
  bool  found    = false;

  for(int i=1; i<=SSR_STEPS; ++i) {
    const float t   = float(i - 1 + off) / float(SSR_STEPS);
    const vec3  pos = mix(orig, dest, t*t);
    if(pos.z>=1.0)
      break;

    const vec2 p = pos.xy*0.5 + vec2(0.5);
    if(any(lessThan(p, vec2(0.0))) || any(greaterThan(p, vec2(1.0))))
      break;

    const float rayLinZ  = linearDepth(pos.z, scene.clipInfo);
    const float stepLinZ = abs(rayLinZ - prevLinZ);

    const float smpDepth = textureLod(zbuffer, p, 0).r + ZBias;
    if(smpDepth>=0.99999) {
      prevPos  = pos;
      prevLinZ = rayLinZ;
      continue;
      }

    if(smpDepth > pos.z) {
      prevPos  = pos;
      prevLinZ = rayLinZ;
      continue;
      }

    const float surfLinZ = linearDepth(smpDepth, scene.clipInfo);
    const float maxThick = max(45.0, stepLinZ * 1.5 + rayLinZ * 0.02);

    const vec4  hit4   = scene.viewProjectInv * vec4(pos.xy, smpDepth, 1.0);
    const vec3  hitVec = hit4.xyz/hit4.w - start;
    const float angCos = dot(hitVec, refl);

    if(angCos<0.0 || (rayLinZ - surfLinZ) > maxThick) {
      occludedOut++;
      prevPos  = pos;
      prevLinZ = rayLinZ;
      continue;
      }

    vec3 lo = prevPos;
    vec3 hi = pos;
    for(int b=0; b<4; ++b) {
      const vec3  mid = 0.5 * (lo + hi);
      const vec2  muv = mid.xy*0.5 + vec2(0.5);
      const float md  = textureLod(zbuffer, muv, 0).r + ZBias;
      if(md <= mid.z)
        hi = mid;
      else
        lo = mid;
      }

    hitNdc = hi;
    hitUv  = hi.xy*0.5 + vec2(0.5);
    found  = true;
    break;
    }

  if(!found)
    return vec4(0.0);

  const float hitDepth = textureLod(zbuffer, hitUv, 0).r;
  const vec4  finalHit = scene.viewProjectInv * vec4(hitNdc.xy, hitDepth, 1.0);
  hitDistOut = max(length(finalHit.xyz/finalHit.w - start), 1.0);

  float weight = ssrEdgeFade(hitUv);
#if defined(RAY_QUERY)
  weight *= 1.0 - smoothstep(2500.0, MaxSsrDist, hitDistOut);
#endif
  if(weight<=0.0)
    return vec4(0.0);

  const vec3 col = textureLod(sceneColor, hitUv, 0).rgb;
  return vec4(col, weight);
  }

vec3 evalSky(vec3 refl, bool underWater) {
  if(underWater)
    return vec3(0.0);
  return textureSkyLUT(skyLUT, vec3(0,RPlanet,0), refl, scene.sunDir) * scene.GSunIntensity * scene.exposure;
  }

void main() {
#if defined(HALF_RES)
  const ivec2 fullRes   = textureSize(gbufDiffuse, 0);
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
  ivec2 fragCoordPx = ivec2(0);
  vec4  diff        = vec4(0.0);
  bool  found       = false;
  [[unroll]]
  for(int i = 0; i < 4; ++i) {
    const ivec2 cand = qBase + offsets[i];
    if(cand.x < fullRes.x && cand.y < fullRes.y) {
      const vec4 d = texelFetch(gbufDiffuse, cand, 0);
      if(isGBufWater(d.a)) {
        fragCoordPx = cand;
        diff        = d;
        found       = true;
        break;
        }
      }
    }
  if(!found)
    discard;
#else
  const ivec2 fragCoordPx = ivec2(gl_FragCoord.xy);
  const vec4  diff        = texelFetch(gbufDiffuse, fragCoordPx, 0);

  if(!isGBufWater(diff.a))
    discard;
#endif

  const bool  underWater = (scene.underWater!=0);
  const float depth      = texelFetch(gbufDepth,  fragCoordPx, 0).r;
  const vec3  waveNormal = normalFetch(gbufNormal, fragCoordPx);

  // Smooth macro water plane normal: eliminates wave-driven ray divergence and lets Pass 2
  // accumulate 16x temporally anti-aliased reflections cleanly. Falls back to wave normal on steep waterfalls.
  vec3 smoothNormal = underWater ? vec3(0.0, -1.0, 0.0) : vec3(0.0, 1.0, 0.0);
  if(abs(waveNormal.y) < 0.5)
    smoothNormal = waveNormal;

  // Subpixel Halton jitter inside the pixel for temporal supersampling (only when RT is active).
#if defined(RAY_QUERY)
  const vec2 jitterPx = rtHaltonJitter(scene.taaFrame);
#else
  const vec2 jitterPx = vec2(0.0);
#endif
  const vec2 ndc   = (((vec2(fragCoordPx) + vec2(0.5)) + jitterPx) * scene.screenResInv) * 2.0 - vec2(1.0);
  const vec4 start4 = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth, 1.0);
  const vec3 start  = start4.xyz / start4.w;

  const vec3 view = normalize(start - scene.camPos);
  vec3       refl = reflect(view, smoothNormal);
  if(refl.y<0.0 && !underWater)
    refl.y = -refl.y;

  const vec3 sky = evalSky(refl, underWater);

#if defined(RAY_QUERY)
  const float camToWater = length(start - scene.camPos);
  const float pixelAngle = 2.0 * scene.screenResInv.y / max(abs(scene.project[1][1]), 0.1);
  if((push.flags & FlagUseSsr)!=0u) {
    float ssrDist  = SkyRayT;
    int   occluded = 0;
    const vec4 ssr = ssrTrace(vec3(ndc, depth), start, refl, ssrDist, occluded);
    if(ssr.a >= 0.999) {
      outColor = vec4(max(ssr.rgb, vec3(0.0)), clamp(ssrDist, 1.0, SkyRayT));
      return;
      }
    const vec4 rt = rtTraceReflection(start, smoothNormal, refl, sky, camToWater, pixelAngle, 0.0, 2.0, 1.0,
                                      CM_Opaque | CM_Transparent);
    outColor = vec4(max(mix(rt.rgb, ssr.rgb, ssr.a), vec3(0.0)), mix(rt.a, ssrDist, ssr.a));
    return;
    }
  const vec4 rt = rtTraceReflection(start, smoothNormal, refl, sky, camToWater, pixelAngle, 0.0, 2.0, 1.0,
                                    CM_Opaque | CM_Transparent);
  outColor = vec4(max(rt.rgb, vec3(0.0)), clamp(rt.a, 1.0, SkyRayT));
#elif defined(SSR)
  const int SSR_OCCLUSION = 50;
  float ssrDist  = SkyRayT;
  int   occluded = 0;
  const vec4 ssr = ssrTrace(vec3(ndc, depth), start, refl, ssrDist, occluded);
  vec3 col = sky;
  float distOut = SkyRayT;
  if(ssr.a > 0.0) {
    col     = mix(sky, ssr.rgb, ssr.a);
    distOut = mix(SkyRayT, ssrDist, ssr.a);
    }
  else if(occluded > SSR_OCCLUSION) {
    const float z  = texelFetch(zbuffer, fragCoordPx, 0).r;
    const vec3  zs = projectiveUnproject(scene.projectInv, vec3(ndc, z));
    const vec3  zb = projectiveUnproject(scene.projectInv, vec3(ndc, depth));
    float h = length(zs - zb) * 0.1;
    h = 0.1 + 0.9 * smoothstep(0.0, 0.25, h * 0.005);
    col = sky * h;
    }
  outColor = vec4(max(col, vec3(0.0)), clamp(distOut, 1.0, SkyRayT));
#else
  outColor = vec4(max(sky, vec3(0.0)), SkyRayT);
#endif
  }
