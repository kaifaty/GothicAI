#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#extension GL_EXT_control_flow_attributes : enable

#include "scene.glsl"
#include "common.glsl"

// Pass 2 of decoupled water reflections:
// Virtual-motion temporal accumulation (NRD ReBLUR / FFX style) on the smooth-plane water reflection
// buffer. Reprojects history through the virtual reflected 3D point (start + view * rayT) so panning
// and walking preserve crisp reflections without smearing, while stationary/slow frames converge to
// 16x temporally anti-aliased reflections with zero alpha-test leaf noise.
layout(location = 0) out vec4 outHistory;

layout(push_constant, std140) uniform Push {
  mat4  reproject; // current NDC -> previous NDC (matches Renderer::taa.reproject)
  uint  reset;     // 1 on first frame, camera cut/jump, or reflection mode change
  float maxWeight; // maximum temporal sample count (e.g. 16.0)
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };

layout(binding = 1) uniform sampler2D waterReflRaw;  // rgb: radiance, a: rayT (>0 = valid water)
layout(binding = 2) uniform sampler2D gbufDiffuse;   // shared with water_reflection.mesh
layout(binding = 3) uniform sampler2D waterReflPrev; // rgb: accumulated radiance, a: history weight
layout(binding = 4) uniform sampler2D gbufDepth;     // water depth

const float SkyRayT = 25000.0;

vec3 toYCoCg(vec3 c) {
  const float co = c.r - c.b;
  const float t  = c.b + 0.5 * co;
  const float cg = c.g - t;
  const float y  = t + 0.5 * cg;
  return vec3(y, co, cg);
  }

vec3 fromYCoCg(vec3 c) {
  const float t = c.x - 0.5 * c.z;
  const float g = c.z + t;
  const float b = t - 0.5 * c.y;
  const float r = b + c.y;
  return max(vec3(r, g, b), vec3(0.0));
  }

vec3 clipYCoCg(vec3 mid, vec3 ext, vec3 p) {
  const vec3 d = p - mid;
  const vec3 u = abs(d) / max(ext, vec3(1e-4));
  const float m = max(u.x, max(u.y, u.z));
  return m > 1.0 ? (mid + d / m) : p;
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
    if(cand.x < fullRes.x && cand.y < fullRes.y && isGBufWater(texelFetch(gbufDiffuse, cand, 0).a))
      return cand;
    }
  return clamp(qBase + p0, ivec2(0), fullRes - ivec2(1));
  }

void main() {
  const ivec2 pix     = ivec2(gl_FragCoord.xy);
  const bool  isReset = (push.reset & 1u) != 0u;
  const bool  isHalf  = (push.reset & 2u) != 0u;
  const uint  phase   = (push.reset >> 2u) & 3u;

  if(!isHalf) {
    const vec4 raw = texelFetch(waterReflRaw, pix, 0);
    if(raw.a <= 0.0)
      discard;

    const vec3 cur = raw.rgb;
    if(isReset) {
      outHistory = vec4(cur, 1.0);
      return;
      }

    const ivec2 size  = textureSize(waterReflRaw, 0);
    const vec2  sizeF = vec2(size);
    const vec2  uv    = (vec2(pix) + vec2(0.5)) / sizeF;
    const vec2  ndc   = uv * 2.0 - vec2(1.0);

    // Compute virtual reflected point depth for accurate reflection parallax reprojection.
    const float depth = texelFetch(gbufDepth, pix, 0).r;
    float virtualNdcZ = 1.0;
    if(raw.a < SkyRayT * 0.95) {
      const vec4 start4  = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth, 1.0);
      const vec3 start   = start4.xyz / start4.w;
      const vec3 viewDir = normalize(start - scene.camPos);
      const vec3 virtPos = start + viewDir * raw.a;
      const vec4 virt4   = scene.viewProject * vec4(virtPos, 1.0);
      if(virt4.w > 0.0)
        virtualNdcZ = clamp(virt4.z / virt4.w, 0.0, 1.0);
      }

    const vec4 prev4 = push.reproject * vec4(ndc.x, ndc.y, virtualNdcZ, 1.0);
    if(prev4.w <= 0.0) {
      outHistory = vec4(cur, 1.0);
      return;
      }
    const vec2 histUv = (prev4.xy / prev4.w) * 0.5 + vec2(0.5);
    if(any(lessThan(histUv, vec2(0.0))) || any(greaterThan(histUv, vec2(1.0)))) {
      outHistory = vec4(cur, 1.0);
      return;
      }

    // Shoreline-safe history lookup: accept bilinear only if all 4 gathered taps are valid water pixels.
    vec4 hist;
    const vec4 ga = textureGather(waterReflPrev, histUv, 3);
    if(min(min(ga.x, ga.y), min(ga.z, ga.w)) >= 0.5) {
      hist = textureLod(waterReflPrev, histUv, 0);
      } else {
      const ivec2 histPx = clamp(ivec2(histUv * sizeF), ivec2(0), size - ivec2(1));
      hist = texelFetch(waterReflPrev, histPx, 0);
      if(hist.a < 0.5) {
        outHistory = vec4(cur, 1.0);
        return;
        }
      }

    // Water-masked 3x3 YCoCg variance box of current frame for ghosting-free convergence.
    vec3  m1 = vec3(0.0), m2 = vec3(0.0);
    vec3  nMin = vec3(1e9), nMax = vec3(-1e9);
    float cnt = 0.0;
    [[unroll]]
    for(int dy=-1; dy<=1; ++dy) {
      [[unroll]]
      for(int dx=-1; dx<=1; ++dx) {
        const ivec2 q = clamp(pix + ivec2(dx, dy), ivec2(0), size - ivec2(1));
        const vec4  s = texelFetch(waterReflRaw, q, 0);
        if(s.a <= 0.0)
          continue;
        const vec3 yc = toYCoCg(s.rgb);
        m1  += yc;
        m2  += yc * yc;
        nMin = min(nMin, yc);
        nMax = max(nMax, yc);
        cnt += 1.0;
        }
      }

    const float speed = length((histUv - uv) * sizeF);
    const float move  = clamp(speed / 1.5, 0.0, 1.0);

    vec3 histRgb = hist.rgb;
    if(cnt >= 3.0) {
      const vec3  mean  = m1 / cnt;
      const vec3  sigma = sqrt(max(m2 / cnt - mean * mean, vec3(0.0)));
      // Wider variance envelope when still (lets 16-phase Halton resolve subpixel leaves cleanly),
      // tighter in motion to prevent ghosting trails.
      const float gamma = mix(2.0, 1.0, move);
      const vec3  vMin  = max(mean - gamma * sigma, nMin);
      const vec3  vMax  = min(mean + gamma * sigma, nMax);
      const vec3  bMid  = 0.5 * (vMax + vMin);
      const vec3  bExt  = 0.5 * (vMax - vMin);
      const vec3  hY    = toYCoCg(histRgb);
      const vec3  cY    = clipYCoCg(bMid, bExt, hY);
      histRgb = fromYCoCg(mix(hY, cY, mix(0.45, 1.0, move)));
      }

    const float wCap = mix(push.maxWeight, min(push.maxWeight, 7.0), move);
    const float w    = min(hist.a + 1.0, wCap);
    const vec3  outC = mix(histRgb, cur, 1.0 / w);
    outHistory = vec4(max(outC, vec3(0.0)), w);
    return;
    }

  // Half-res path: 2x2 rotating-phase reconstruction + temporal convergence.
  if(!isGBufWater(texelFetch(gbufDiffuse, pix, 0).a))
    discard;

  const ivec2 fullRes   = textureSize(gbufDiffuse, 0);
  const ivec2 halfRes   = textureSize(waterReflRaw, 0);
  const ivec2 halfCoord = clamp(pix >> 1, ivec2(0), halfRes - ivec2(1));
  const vec4  centerRaw = texelFetch(waterReflRaw, halfCoord, 0);
  if(centerRaw.a <= 0.0)
    discard;

  const ivec2 centerRep = resolveRepPx(halfCoord, phase, fullRes);
  const bool  isDirect  = (pix == centerRep);
  const vec3  centerRgb = max(centerRaw.rgb, vec3(0.0));
  const float depth     = texelFetch(gbufDepth, pix, 0).r;
  const float linZ0     = linearDepth(depth, scene.clipInfo);

  vec3 spatialRgb = centerRgb;
  if(!isDirect) {
    const vec2  hFloat = (vec2(pix) + vec2(0.5)) * 0.5 - vec2(0.5);
    const ivec2 hBase  = clamp(ivec2(floor(hFloat)), ivec2(0), halfRes - ivec2(1));
    const vec2  f      = clamp(hFloat - vec2(hBase), vec2(0.0), vec2(1.0));

    vec3  spatialSum = vec3(0.0);
    float sumW       = 0.0;
    [[unroll]]
    for(int dy = 0; dy <= 1; ++dy) {
      [[unroll]]
      for(int dx = 0; dx <= 1; ++dx) {
        const ivec2 hTap = clamp(hBase + ivec2(dx, dy), ivec2(0), halfRes - ivec2(1));
        const vec4  s    = texelFetch(waterReflRaw, hTap, 0);
        if(s.a <= 0.0)
          continue;
        const ivec2 repPx = resolveRepPx(hTap, phase, fullRes);
        const float zTap  = linearDepth(texelFetch(gbufDepth, repPx, 0).r, scene.clipInfo);
        const float dz    = abs(zTap - linZ0) / max(12.0, linZ0 * 0.08);
        const float wZ    = exp(-dz * dz);
        const float wBil  = ((dx == 0) ? (1.0 - f.x) : f.x) * ((dy == 0) ? (1.0 - f.y) : f.y);
        const float w     = wBil * wZ;
        spatialSum += max(s.rgb, vec3(0.0)) * w;
        sumW       += w;
        }
      }
    if(sumW > 1e-5)
      spatialRgb = spatialSum / sumW;
    }

  const vec3 initRgb = isDirect ? centerRgb : spatialRgb;
  if(isReset) {
    outHistory = vec4(initRgb, 1.0);
    return;
    }

  const vec2 sizeF = vec2(fullRes);
  const vec2 uv    = (vec2(pix) + vec2(0.5)) / sizeF;
  const vec2 ndc   = uv * 2.0 - vec2(1.0);

  float virtualNdcZ = 1.0;
  if(centerRaw.a < SkyRayT * 0.95) {
    const vec4 start4  = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth, 1.0);
    const vec3 start   = start4.xyz / start4.w;
    const vec3 viewDir = normalize(start - scene.camPos);
    const vec3 virtPos = start + viewDir * centerRaw.a;
    const vec4 virt4   = scene.viewProject * vec4(virtPos, 1.0);
    if(virt4.w > 0.0)
      virtualNdcZ = clamp(virt4.z / virt4.w, 0.0, 1.0);
    }

  const vec4 prev4 = push.reproject * vec4(ndc.x, ndc.y, virtualNdcZ, 1.0);
  if(prev4.w <= 0.0) {
    outHistory = vec4(initRgb, 1.0);
    return;
    }
  const vec2 histUv = (prev4.xy / prev4.w) * 0.5 + vec2(0.5);
  if(any(lessThan(histUv, vec2(0.0))) || any(greaterThan(histUv, vec2(1.0)))) {
    outHistory = vec4(initRgb, 1.0);
    return;
    }

  vec4 hist;
  const vec4 ga = textureGather(waterReflPrev, histUv, 3);
  if(min(min(ga.x, ga.y), min(ga.z, ga.w)) >= 0.5) {
    hist = textureLod(waterReflPrev, histUv, 0);
    } else {
    const ivec2 histPx = clamp(ivec2(histUv * sizeF), ivec2(0), fullRes - ivec2(1));
    hist = texelFetch(waterReflPrev, histPx, 0);
    if(hist.a < 0.5) {
      outHistory = vec4(initRgb, 1.0);
      return;
      }
    }

  // Water-masked 3x3 half-res YCoCg variance box.
  vec3  m1 = vec3(0.0), m2 = vec3(0.0);
  vec3  nMin = vec3(1e9), nMax = vec3(-1e9);
  float cnt = 0.0;
  [[unroll]]
  for(int dy = -1; dy <= 1; ++dy) {
    [[unroll]]
    for(int dx = -1; dx <= 1; ++dx) {
      const ivec2 hTap = clamp(halfCoord + ivec2(dx, dy), ivec2(0), halfRes - ivec2(1));
      const vec4  s    = texelFetch(waterReflRaw, hTap, 0);
      if(s.a <= 0.0)
        continue;
      const vec3 yc = toYCoCg(max(s.rgb, vec3(0.0)));
      m1  += yc;
      m2  += yc * yc;
      nMin = min(nMin, yc);
      nMax = max(nMax, yc);
      cnt += 1.0;
      }
    }

  const float speed  = length((histUv - uv) * sizeF);
  const float move   = clamp(speed / 1.5, 0.0, 1.0);
  const bool  moving = speed > 0.35;

  vec3 clampedRgb = max(hist.rgb, vec3(0.0));
  vec3 softRgb    = clampedRgb;
  if(cnt >= 3.0) {
    const vec3  mean  = m1 / cnt;
    const vec3  sigma = sqrt(max(m2 / cnt - mean * mean, vec3(0.0)));
    const float gamma = (!isDirect && !moving) ? 2.8 : mix(2.0, 1.0, move);
    const vec3  vMin  = max(mean - gamma * sigma, nMin);
    const vec3  vMax  = min(mean + gamma * sigma, nMax);
    const vec3  bMid  = 0.5 * (vMax + vMin);
    const vec3  bExt  = 0.5 * (vMax - vMin);
    const vec3  hY    = toYCoCg(clampedRgb);
    const vec3  cY    = clipYCoCg(bMid, bExt, hY);
    clampedRgb = fromYCoCg(cY);
    softRgb    = fromYCoCg(mix(hY, cY, mix(0.45, 1.0, move)));
    }

  float wNew;
  vec3  outC;
  if(isDirect) {
    const float wCap = mix(push.maxWeight, min(push.maxWeight, 7.0), move);
    wNew = min(hist.a, wCap - 1.0) + 1.0;
    outC = mix(softRgb, centerRgb, 1.0 / wNew);
    } else if(moving) {
    wNew = min(hist.a + 1.0, 4.0);
    outC = mix(clampedRgb, spatialRgb, 1.0 / wNew);
    } else if(hist.a < 4.0) {
    wNew = min(hist.a + 1.0, 4.0);
    outC = mix(softRgb, spatialRgb, 0.25 / wNew);
    } else {
    wNew = hist.a;
    outC = softRgb;
    }
  outHistory = vec4(max(outC, vec3(0.0)), wNew);
  }
