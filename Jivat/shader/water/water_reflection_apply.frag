#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"

// Pass 4 of decoupled water reflections:
// Perturbs the clean, temporally-accumulated smooth-plane reflection buffer by the Gerstner wave normal,
// locks contact reflections at rayT->0, guards against shoreline/boat bleed, blends curvature-scaled mips
// (mip 0 razor-sharp on calm water, mip 0.5..1.5 on choppy crests), and applies WaterAlbedo * fresnel.
layout(location = 0) out vec4 outColor;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
#define WATER_RAIN_SCENE
#include "water/water_rain.glsl"

layout(binding = 1) uniform sampler2D  reflMip0;    // trace-resolution temporally accumulated smooth reflection
layout(binding = 2) uniform sampler2D  gbufDiffuse; // shared with water_reflection.mesh
layout(binding = 3) uniform usampler2D gbufNormal;  // actual bumpy Gerstner wave normal
layout(binding = 4) uniform sampler2D  gbufDepth;   // water depth
layout(binding = 5) uniform sampler2D  waterReflRaw;// a: current frame rayT (cm)
layout(binding = 6) uniform sampler2D  reflMip1;    // first water-masked mip
layout(binding = 7) uniform sampler2D  reflMip2;    // second water-masked mip

const float SkyRayT = 25000.0;

// Shoreline-safe sample of a water-masked mip: accepts bilinear only if all 4 gathered taps are valid
// water pixels (a >= 0.5), otherwise snaps to nearest valid texel to prevent black shoreline bleed.
bool sampleSafe(sampler2D tex, vec2 uv, out vec3 rgb) {
  const vec4 ga = textureGather(tex, uv, 3);
  if(min(min(ga.x, ga.y), min(ga.z, ga.w)) >= 0.5) {
    rgb = textureLod(tex, uv, 0).rgb;
    return true;
    }
  const ivec2 sz = textureSize(tex, 0);
  const ivec2 px = clamp(ivec2(uv * vec2(sz)), ivec2(0), sz - ivec2(1));
  const vec4  n  = texelFetch(tex, px, 0);
  if(n.a >= 0.5) {
    rgb = n.rgb;
    return true;
    }
  rgb = vec3(0.0);
  return false;
  }

vec3 samplePyramid(vec2 uv, float mip, vec3 c0) {
  if(mip <= 0.01)
    return c0;

  vec3 c1 = c0;
  if(!sampleSafe(reflMip1, uv, c1))
    return c0;
  if(mip <= 1.0)
    return mix(c0, c1, mip);

  vec3 c2 = c1;
  if(!sampleSafe(reflMip2, uv, c2))
    return c1;
  return mix(c1, c2, clamp(mip - 1.0, 0.0, 1.0));
  }

void main() {
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  const vec4  diff      = texelFetch(gbufDiffuse, fragCoord, 0);
  if(!isGBufWater(diff.a))
    discard;

  const ivec2 rawSz = textureSize(waterReflRaw,0);
  const bool halfRes = rawSz!=textureSize(gbufDiffuse,0);
  const ivec2 rawCoord = halfRes ? fragCoord/2 : fragCoord;
  const vec4 center = texelFetch(reflMip0, rawCoord, 0);
  if(center.a < 0.5)
    discard;

  const bool  underWater = (scene.underWater!=0);
  const float ior        = (underWater ? IorAir : IorWater);
  const vec2  uv         = gl_FragCoord.xy * scene.screenResInv;
  const vec2  ndc        = uv * 2.0 - vec2(1.0);
  const float depth      = texelFetch(gbufDepth, fragCoord, 0).r;
  const vec4  start4     = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth, 1.0);
  const vec3  start      = start4.xyz / start4.w;
  const vec3  normal     = normalFetch(gbufNormal, fragCoord);
  const vec3  view       = normalize(start - scene.camPos);

  const float f = fresnel(-view, normal, ior);
  if(f <= 0.0001)
    discard;

  const float rawRayT  = texelFetch(waterReflRaw, rawCoord, 0).a;
  const float rayT     = rawRayT > 0.0 ? rawRayT : SkyRayT;

  // Physical virtual-image reprojection for Gerstner wave perturbation:
  // Smooth mirror reflection hits at rayT along reflect(view, smoothN); the wave-tilted reflection
  // ray R_wave = reflect(view, normal) hits at rayT along R_wave, whose mirror image across the
  // horizontal water plane (y = start.y) is P_virt = start + vec3(R_wave.x, -R_wave.y, R_wave.z) * rayT.
  // Properties:
  //   1. When normal == smoothN, vec3(R_smooth.x, -R_smooth.y, R_smooth.z) == view -> zero offset.
  //   2. Automatic physical contact-lock: screen offset -> 0 linearly as rayT -> 0.
  //   3. Natural vertical shimmer stretch at grazing angles (matches real water physics).
  vec2 offset = vec2(0.0);
  if(abs(normal.y) >= 0.5) {
    vec3 reflWave = reflect(view, normal);
    if(!underWater && reflWave.y < 0.0)
      reflWave.y = -reflWave.y;
    else if(underWater && reflWave.y > 0.0)
      reflWave.y = -reflWave.y;

    const vec3 virtDir  = vec3(reflWave.x, -reflWave.y, reflWave.z);
    const vec3 virtPos  = start + virtDir * max(rayT, 1.0);
    const vec4 virtClip = scene.viewProject * vec4(virtPos, 1.0);
    if(virtClip.w > 0.001) {
      const vec2 virtUv = (virtClip.xy / virtClip.w) * 0.5 + vec2(0.5);
      offset = virtUv - uv;
      // Soft-clamp extreme offsets so lookups stay coherent on the water surface.
      const vec2 maxOff = vec2(0.06, 0.14);
      offset = (offset / (vec2(1.0) + abs(offset) / maxOff));
      // Damp distortion near screen borders so lookups stay inside the viewport.
      const vec2  edgeDist = min(uv, vec2(1.0) - uv);
      const float edgeFade = smoothstep(0.0, 0.04, edgeDist.x) * smoothstep(0.0, 0.04, edgeDist.y);
      offset *= edgeFade;
      }
    }

  const vec2 unclampedUv = uv + offset;

  // Quad-uniform check: compute exact Jacobian minification mip only when all 4 pixels in the 2x2
  // quad are valid water pixels (zero derivative spikes at shorelines, zero blur on flat water).
  const ivec2 q00 = fragCoord & ~ivec2(1);
  const vec2 quadUv = vec2(q00 + 1) * scene.screenResInv;
  const bool quadAllWater = all(greaterThanEqual(textureGather(reflMip0,quadUv,3),vec4(.5)));

  float mip = 0.0;
  if(quadAllWater) {
    const vec2  res       = vec2(textureSize(reflMip0, 0));
    const vec2  duvDx     = dFdx(unclampedUv) * res;
    const vec2  duvDy     = dFdy(unclampedUv) * res;
    const float footprint = max(length(duvDx), length(duvDy));
    mip = clamp(log2(max(footprint, 1.0)), 0.0, 1.75);
    }

  // Rain breaks the mirror up.
  mip = min(mip + 1.25*rainOnWater(start.xz), 1.75);

  // Shoreline/boat bleed guard: if wave perturbation crosses onto non-water, binary-search smoothly
  // back along the segment uv -> target so shorelines have neither bleed nor contour steps.
  vec2 sampleUv = clamp(unclampedUv, vec2(0.001), vec2(0.999));
  vec3 probe;
  if(!sampleSafe(reflMip0, sampleUv, probe)) {
    float lo = 0.0;
    float hi = 1.0;
    for(int step = 0; step < 4; ++step) {
      const float mid = 0.5 * (lo + hi);
      const vec2  tryUv = clamp(uv + offset * mid, vec2(0.001), vec2(0.999));
      vec3 candidate;
      if(sampleSafe(reflMip0,tryUv,candidate)) {
        lo = mid;
        sampleUv = tryUv;
        probe = candidate;
        } else {
        hi = mid;
        }
      }
    if(lo==0.) {
      sampleUv = clamp(uv,vec2(.001),vec2(.999));
      if(!sampleSafe(reflMip0,sampleUv,probe)) {
        probe = center.rgb;
        mip = 0.;
        }
      }
    }

  const vec3  reflColor = samplePyramid(sampleUv,mip,probe);
  // When VF2_WATER_SHORE, VF2_WATERFALLS, VF2_RIVER_FLOW or EnvField is enabled, mainWater packs reflMask in gbufDiffuse.r.
  const float reflMask  = (((scene.viewFlags2 & (VF2_WATER_SHORE | VF2_WATERFALLS | VF2_RIVER_FLOW)) != 0u) || scene.envField.w > 0.0) ? diff.r : 1.0;
  outColor = vec4(max(reflColor, vec3(0.0)) * WaterAlbedo * (f * reflMask * (1.-scene.overview)), 0.0);
  }
