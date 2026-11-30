#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "lighting/material_brdf.glsl"

// Pass 2 of pre-TAA PBR surface reflections (step 2b):
// Temporal accumulation reprojecting smooth reflections via virtual 3D hit point and rougher/dynamic
// reflections via surface motion vectors (gbufMotion), with normal/depth-guided 3x3 YCoCg variance clamp
// and textureGather boundary protection (a >= 0.5).
layout(location = 0) out vec4 outColor;

layout(push_constant, std140) uniform Push {
  mat4  reproject;
  uint  reset;
  float maxWeight;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };

layout(binding = 1) uniform sampler2D  surfReflRaw;  // rgb: raw radiance, a: rayT_cm (0 = non-reflective)
layout(binding = 2) uniform sampler2D  gbufDiffuse;  // shared with surface_reflection.mesh
layout(binding = 3) uniform sampler2D  gbufOrm;      // shared with surface_reflection.mesh
layout(binding = 4) uniform usampler2D gbufNormal;
layout(binding = 5) uniform sampler2D  zbuffer;
layout(binding = 6) uniform sampler2D  surfReflPrev; // rgb: accumulated radiance, a: weight (1..maxWeight)
layout(binding = 7) uniform sampler2D  gbufMotion;

const float SkyRayT = 25000.0;

vec3 rgbToYcocg(vec3 c) {
  const float co = c.r - c.b;
  const float t  = c.b + 0.5 * co;
  const float cg = c.g - t;
  const float y  = t + 0.5 * cg;
  return vec3(y, co, cg);
  }

vec3 ycocgToRgb(vec3 ycc) {
  const float t = ycc.x - 0.5 * ycc.z;
  const float g = ycc.z + t;
  const float b = t - 0.5 * ycc.y;
  const float r = b + ycc.y;
  return max(vec3(r, g, b), vec3(0.0));
  }

vec3 toneWeight(vec3 c) {
  return c / (vec3(1.0) + max(c, vec3(0.0)));
  }

vec3 toneUnweight(vec3 c) {
  return c / max(vec3(1.0) - c, vec3(1e-4));
  }

void main() {
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  const vec4  raw       = texelFetch(surfReflRaw, fragCoord, 0);
  if(raw.a < 0.5)
    discard;

  const vec3  curRgb    = max(raw.rgb, vec3(0.0));
  if(push.reset != 0u) {
    outColor = vec4(curRgb, 1.0);
    return;
    }

  const float hint   = texelFetch(gbufDiffuse, fragCoord, 0).a;
  const vec4  orm    = gbufOrmMaterial(texelFetch(gbufOrm, fragCoord, 0), hint);
  const vec3  norm0  = normalFetch(gbufNormal, fragCoord);
  const float depth0 = texelFetch(zbuffer, fragCoord, 0).r;
  const float linZ0  = linearDepth(depth0, scene.clipInfo);
  const vec2  uv     = gl_FragCoord.xy * scene.screenResInv;
  const vec2  ndc    = uv * 2.0 - vec2(1.0);

  // Surface reprojection (handles dynamic/moving objects via gbufMotion).
  vec2 surfUv = uv;
  if(scene.motionVectors != 0u) {
    const vec2 mv = texelFetch(gbufMotion, fragCoord, 0).xy;
    surfUv = uv + mv;
    } else {
    const vec4 prevSurf = push.reproject * vec4(ndc, depth0, 1.0);
    if(prevSurf.w > 0.001)
      surfUv = (prevSurf.xy / prevSurf.w) * 0.5 + vec2(0.5);
    }

  // Virtual reflected point reprojection (accurate for smooth static reflectors like glass/wet stone).
  vec2 virtUv = surfUv;
  if(orm.g < 0.35) {
    const vec4 start4 = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth0, 1.0);
    const vec3 start  = start4.xyz / start4.w;
    const vec3 vDir   = normalize(start - scene.camPos);
    float virtNdcZ = 1.0;
    if(raw.a < SkyRayT * 0.9) {
      const vec3 virtWorld = start + vDir * raw.a;
      const vec4 virtClip  = scene.viewProject * vec4(virtWorld, 1.0);
      if(virtClip.w > 0.001)
        virtNdcZ = clamp(virtClip.z / virtClip.w, 0.0, 1.0);
      }
    const vec4 prevVirt = push.reproject * vec4(ndc, virtNdcZ, 1.0);
    if(prevVirt.w > 0.001)
      virtUv = (prevVirt.xy / prevVirt.w) * 0.5 + vec2(0.5);
    }

  // Smoothly select between virtual reprojection (sharp glass) and surface motion (rough metal / dynamic props).
  const vec2  histUv = mix(virtUv, surfUv, smoothstep(0.08, 0.35, orm.g));
  const ivec2 res    = textureSize(surfReflRaw, 0);
  if(any(lessThan(histUv, vec2(0.0))) || any(greaterThan(histUv, vec2(1.0)))) {
    outColor = vec4(curRgb, 1.0);
    return;
    }

  // Boundary-safe history sample: accept bilinear only if all 4 taps are valid reflective pixels.
  const vec4 ga = textureGather(surfReflPrev, histUv, 3);
  vec4 prev;
  if(min(min(ga.x, ga.y), min(ga.z, ga.w)) >= 0.5) {
    prev = textureLod(surfReflPrev, histUv, 0);
    } else {
    const ivec2 hpx = clamp(ivec2(histUv * vec2(res)), ivec2(0), res - ivec2(1));
    prev = texelFetch(surfReflPrev, hpx, 0);
    if(prev.a < 0.5) {
      outColor = vec4(curRgb, 1.0);
      return;
      }
    }

  // Normal- and depth-guided 3x3 YCoCg variance clamp (prevents background/wood bleed into thin metallic edges).
  vec3  m1    = vec3(0.0);
  vec3  m2    = vec3(0.0);
  float count = 0.0;
  for(int dy = -1; dy <= 1; ++dy) {
    for(int dx = -1; dx <= 1; ++dx) {
      const ivec2 p = clamp(fragCoord + ivec2(dx, dy), ivec2(0), res - ivec2(1));
      const vec4  s = texelFetch(surfReflRaw, p, 0);
      if(s.a < 0.5)
        continue;
      if(dx != 0 || dy != 0) {
        const vec3  n = normalFetch(gbufNormal, p);
        const float z = linearDepth(texelFetch(zbuffer, p, 0).r, scene.clipInfo);
        if(dot(n, norm0) < 0.75 || abs(z - linZ0) > max(12.0, linZ0 * 0.08))
          continue;
        }
      const vec3 ycc = rgbToYcocg(toneWeight(max(s.rgb, vec3(0.0))));
      m1    += ycc;
      m2    += ycc * ycc;
      count += 1.0;
      }
    }

  const vec2  motionPx = (histUv - uv) * vec2(res);
  const float speedPx  = length(motionPx);
  const bool  moving   = speedPx > 0.35;

  const vec3 mean   = m1 / max(count, 1.0);
  const vec3 sigma  = sqrt(max(m2 / max(count, 1.0) - mean * mean, vec3(0.0)));
  // Wider clamp on static rough surfaces lets 16 VNDF samples converge smoothly; tighter in motion kills ghosting.
  const float gamma = moving ? 1.15 : mix(1.8, 2.6, orm.g);
  const vec3  lo    = mean - sigma * gamma;
  const vec3  hi    = mean + sigma * gamma;

  const vec3 curT  = toneWeight(curRgb);
  const vec3 prevT = toneWeight(max(prev.rgb, vec3(0.0)));
  const vec3 clampedPrevT = ycocgToRgb(clamp(rgbToYcocg(prevT), lo, hi));

  const float maxW  = moving ? min(push.maxWeight, 7.0) : push.maxWeight;
  const float wPrev = min(prev.a, maxW - 1.0);
  const float wNew  = wPrev + 1.0;
  const vec3  accum = toneUnweight(mix(clampedPrevT, curT, 1.0 / wNew));

  outColor = vec4(max(accum, vec3(0.0)), wNew);
  }
