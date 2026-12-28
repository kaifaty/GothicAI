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

#include "water/water_reflection_mask.glsl"

void main() {
  const ivec2 pix     = ivec2(gl_FragCoord.xy);
  const bool  isReset = (push.reset & 1u) != 0u;
  const bool  isHalf  = (push.reset & 2u) != 0u;
  const uint  phase   = (push.reset >> 2u) & 3u;

  const vec4 raw = texelFetch(waterReflRaw, pix, 0);
  if(raw.a <= 0.0)
    discard;

  // A coarse trace can cover an adjacent block containing only land.
  // Keep the history mask exact even on the first frame after a cut.
  const ivec2 fullRes = textureSize(gbufDiffuse,0);
  const ivec2 rep = isHalf ? waterRepresentative(gbufDiffuse,pix,phase,fullRes) : pix;
  if(rep.x < 0)
    discard;
  const vec3 cur = raw.rgb;
  if(isReset) {
    outHistory = vec4(cur, 1.0);
    return;
    }

  const ivec2 size  = textureSize(waterReflRaw, 0);
  const vec2  sizeF = vec2(size);
  // Reproject the actual traced ray. Store one temporal result per ray
  // instead of reconstructing and filtering four mostly identical histories.
  const vec2  uv = (vec2(rep)+.5)/vec2(fullRes);
  const vec2  ndc   = uv * 2.0 - vec2(1.0);

  // Compute virtual reflected point depth for accurate reflection parallax reprojection.
  const float depth = texelFetch(gbufDepth, rep, 0).r;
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
  // Move by the representative ray's motion, not its rotating subpixel offset.
  const vec2 delta = (prev4.xy / prev4.w)*.5+.5-uv;
  const vec2 histUv = (vec2(pix)+.5)/sizeF + delta;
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
      const vec4  s = (dx==0 && dy==0) ? raw : texelFetch(waterReflRaw, q, 0);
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

  const float speed = length(delta*vec2(fullRes));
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
  }
