#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#extension GL_EXT_control_flow_attributes : enable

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

bool isReflectiveSurfaceAt(ivec2 px) {
  const float hint = texelFetch(gbufDiffuse, px, 0).a;
  if(isGBufWater(hint) || isGBufHair(hint) || isGBufEye(hint) || isGBufSkin(hint) ||
     isGBufFoliage(hint) || isGBufCrown(hint) || isGBufCloth(hint))
    return false;
  const vec4 orm = gbufOrmMaterial(texelFetch(gbufOrm, px, 0), hint);
  if(orm.a <= 0.5)
    return false;
  return (materialSpecularWeight(orm.g, orm.b) * surfaceReflWeight(orm.g, orm.b)) > 0.005 &&
         texelFetch(zbuffer, px, 0).r < 0.999995;
  }

ivec2 resolveRepPx(ivec2 hTap, uint phase, ivec2 fullRes) {
  const ivec2 qBase = hTap * 2;
  const ivec2 p0    = ivec2(int(phase & 1u), int((phase >> 1u) & 1u));
  const ivec2 offsets[4] = ivec2[4](
    p0,
    ivec2(p0.x ^ 1, p0.y),
    ivec2(p0.x,     p0.y ^ 1),
    ivec2(p0.x ^ 1, p0.y ^ 1)
  );
  [[unroll]]
  for(int i = 0; i < 4; ++i) {
    const ivec2 cand = qBase + offsets[i];
    if(cand.x < fullRes.x && cand.y < fullRes.y && isReflectiveSurfaceAt(cand))
      return cand;
    }
  return clamp(qBase + p0, ivec2(0), fullRes - ivec2(1));
  }

void main() {
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  const bool  isReset   = (push.reset & 1u) != 0u;
  const bool  isHalf    = (push.reset & 2u) != 0u;
  const uint  phase     = (push.reset >> 2u) & 3u;

  if(!isHalf) {
    const vec4 raw = texelFetch(surfReflRaw, fragCoord, 0);
    if(raw.a < 0.5)
      discard;

    const vec3 curRgb = max(raw.rgb, vec3(0.0));
    if(isReset) {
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
    return;
    }

  // Half-res path: 2x2 rotating-phase reconstruction + temporal convergence.
  const float hint = texelFetch(gbufDiffuse, fragCoord, 0).a;
  if(isGBufWater(hint) || isGBufHair(hint) || isGBufEye(hint) || isGBufSkin(hint) ||
     isGBufFoliage(hint) || isGBufCrown(hint) || isGBufCloth(hint))
    discard;
  const vec4 orm = gbufOrmMaterial(texelFetch(gbufOrm, fragCoord, 0), hint);
  if(orm.a <= 0.5)
    discard;
  if((materialSpecularWeight(orm.g, orm.b) * surfaceReflWeight(orm.g, orm.b)) <= 0.005)
    discard;
  const float depth0 = texelFetch(zbuffer, fragCoord, 0).r;
  if(depth0 >= 0.999995)
    discard;

  const ivec2 fullRes   = textureSize(gbufDiffuse, 0);
  const ivec2 halfRes   = textureSize(surfReflRaw, 0);
  const ivec2 halfCoord = clamp(fragCoord >> 1, ivec2(0), halfRes - ivec2(1));
  const vec4  centerRaw = texelFetch(surfReflRaw, halfCoord, 0);
  if(centerRaw.a < 0.5)
    discard;

  const ivec2 centerRep = resolveRepPx(halfCoord, phase, fullRes);
  const bool  isDirect  = (fragCoord == centerRep);
  const vec3  centerRgb = max(centerRaw.rgb, vec3(0.0));
  const vec3  norm0     = normalFetch(gbufNormal, fragCoord);
  const float linZ0     = linearDepth(depth0, scene.clipInfo);

  vec3 spatialRgb = centerRgb;
  if(!isDirect) {
    const vec2  hFloat = (vec2(fragCoord) + vec2(0.5)) * 0.5 - vec2(0.5);
    const ivec2 hBase  = clamp(ivec2(floor(hFloat)), ivec2(0), halfRes - ivec2(1));
    const vec2  f      = clamp(hFloat - vec2(hBase), vec2(0.0), vec2(1.0));

    vec3  spatialSum = vec3(0.0);
    float sumW       = 0.0;
    [[unroll]]
    for(int dy = 0; dy <= 1; ++dy) {
      [[unroll]]
      for(int dx = 0; dx <= 1; ++dx) {
        const ivec2 hTap = clamp(hBase + ivec2(dx, dy), ivec2(0), halfRes - ivec2(1));
        const vec4  s    = texelFetch(surfReflRaw, hTap, 0);
        if(s.a < 0.5)
          continue;
        const ivec2 repPx = resolveRepPx(hTap, phase, fullRes);
        const float zTap  = linearDepth(texelFetch(zbuffer, repPx, 0).r, scene.clipInfo);
        const vec3  nTap  = normalFetch(gbufNormal, repPx);
        const float dz    = abs(zTap - linZ0) / max(12.0, linZ0 * 0.08);
        const float wZ    = exp(-dz * dz);
        const float wN    = pow(max(dot(nTap, norm0), 0.0), 16.0);
        const float wBil  = ((dx == 0) ? (1.0 - f.x) : f.x) * ((dy == 0) ? (1.0 - f.y) : f.y);
        const float w     = wBil * wZ * wN;
        spatialSum += max(s.rgb, vec3(0.0)) * w;
        sumW       += w;
        }
      }
    if(sumW > 1e-5)
      spatialRgb = spatialSum / sumW;
    }

  const vec3 initRgb = isDirect ? centerRgb : spatialRgb;
  if(isReset) {
    outColor = vec4(initRgb, 1.0);
    return;
    }

  const vec2 uv  = (vec2(fragCoord) + vec2(0.5)) * scene.screenResInv;
  const vec2 ndc = uv * 2.0 - vec2(1.0);

  vec2 surfUv = uv;
  if(scene.motionVectors != 0u) {
    const vec2 mv = texelFetch(gbufMotion, fragCoord, 0).xy;
    surfUv = uv + mv;
    } else {
    const vec4 prevSurf = push.reproject * vec4(ndc, depth0, 1.0);
    if(prevSurf.w > 0.001)
      surfUv = (prevSurf.xy / prevSurf.w) * 0.5 + vec2(0.5);
    }

  vec2 virtUv = surfUv;
  if(orm.g < 0.35) {
    const vec4 start4 = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth0, 1.0);
    const vec3 start  = start4.xyz / start4.w;
    const vec3 vDir   = normalize(start - scene.camPos);
    float virtNdcZ = 1.0;
    if(centerRaw.a < SkyRayT * 0.9) {
      const vec3 virtWorld = start + vDir * centerRaw.a;
      const vec4 virtClip  = scene.viewProject * vec4(virtWorld, 1.0);
      if(virtClip.w > 0.001)
        virtNdcZ = clamp(virtClip.z / virtClip.w, 0.0, 1.0);
      }
    const vec4 prevVirt = push.reproject * vec4(ndc, virtNdcZ, 1.0);
    if(prevVirt.w > 0.001)
      virtUv = (prevVirt.xy / prevVirt.w) * 0.5 + vec2(0.5);
    }

  const vec2 histUv = mix(virtUv, surfUv, smoothstep(0.08, 0.35, orm.g));
  if(any(lessThan(histUv, vec2(0.0))) || any(greaterThan(histUv, vec2(1.0)))) {
    outColor = vec4(initRgb, 1.0);
    return;
    }

  const vec4 ga = textureGather(surfReflPrev, histUv, 3);
  vec4 prev;
  if(min(min(ga.x, ga.y), min(ga.z, ga.w)) >= 0.5) {
    prev = textureLod(surfReflPrev, histUv, 0);
    } else {
    const ivec2 hpx = clamp(ivec2(histUv * vec2(fullRes)), ivec2(0), fullRes - ivec2(1));
    prev = texelFetch(surfReflPrev, hpx, 0);
    if(prev.a < 0.5) {
      outColor = vec4(initRgb, 1.0);
      return;
      }
    }

  // 3x3 half-res YCoCg variance box with representative-pixel normal/depth filtering.
  vec3  m1    = vec3(0.0);
  vec3  m2    = vec3(0.0);
  float count = 0.0;
  [[unroll]]
  for(int dy = -1; dy <= 1; ++dy) {
    [[unroll]]
    for(int dx = -1; dx <= 1; ++dx) {
      const ivec2 hTap = clamp(halfCoord + ivec2(dx, dy), ivec2(0), halfRes - ivec2(1));
      const vec4  s    = texelFetch(surfReflRaw, hTap, 0);
      if(s.a < 0.5)
        continue;
      if(dx != 0 || dy != 0) {
        const ivec2 repPx = resolveRepPx(hTap, phase, fullRes);
        const vec3  n     = normalFetch(gbufNormal, repPx);
        const float z     = linearDepth(texelFetch(zbuffer, repPx, 0).r, scene.clipInfo);
        if(dot(n, norm0) < 0.75 || abs(z - linZ0) > max(12.0, linZ0 * 0.08))
          continue;
        }
      const vec3 ycc = rgbToYcocg(toneWeight(max(s.rgb, vec3(0.0))));
      m1    += ycc;
      m2    += ycc * ycc;
      count += 1.0;
      }
    }

  const vec2  motionPx = (histUv - uv) * vec2(fullRes);
  const float speedPx  = length(motionPx);
  const bool  moving   = speedPx > 0.35;

  const vec3 mean  = m1 / max(count, 1.0);
  const vec3 sigma = sqrt(max(m2 / max(count, 1.0) - mean * mean, vec3(0.0)));
  float gamma = moving ? 1.15 : mix(1.8, 2.6, orm.g);
  if(!isDirect && !moving && orm.g < 0.10)
    gamma = max(gamma, mix(3.2, 1.8, orm.g / 0.10));
  const vec3 lo = mean - sigma * gamma;
  const vec3 hi = mean + sigma * gamma;

  const vec3 prevT        = toneWeight(max(prev.rgb, vec3(0.0)));
  const vec3 clampedPrevT = ycocgToRgb(clamp(rgbToYcocg(prevT), lo, hi));

  float wNew;
  vec3  accum;
  if(isDirect) {
    const vec3  curT = toneWeight(centerRgb);
    const float maxW = moving ? min(push.maxWeight, 7.0) : push.maxWeight;
    wNew  = min(prev.a, maxW - 1.0) + 1.0;
    accum = toneUnweight(mix(clampedPrevT, curT, 1.0 / wNew));
    } else if(moving) {
    const vec3 spatialT = toneWeight(spatialRgb);
    wNew  = min(prev.a + 1.0, 4.0);
    accum = toneUnweight(mix(clampedPrevT, spatialT, 1.0 / wNew));
    } else if(prev.a < 4.0) {
    const vec3 spatialT = toneWeight(spatialRgb);
    wNew  = min(prev.a + 1.0, 4.0);
    accum = toneUnweight(mix(clampedPrevT, spatialT, 0.25 / wNew));
    } else {
    wNew  = prev.a;
    accum = toneUnweight(mix(prevT, clampedPrevT, 0.25));
    }

  outColor = vec4(max(accum, vec3(0.0)), wNew);
  }
