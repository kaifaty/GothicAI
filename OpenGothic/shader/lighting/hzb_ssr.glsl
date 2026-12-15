#ifndef HZB_SSR_GLSL
#define HZB_SSR_GLSL

// Hierarchical Z-Buffer (Min-Depth) screen-space raymarcher (UE 5.9 style).
//
// Uses a 5-mip conservative MIN-depth pyramid (mips 0..4 = 2x2 .. 32x32 full-res pixel blocks)
// built from sceneDepth by hiz_min.comp + hiz_min_mip.comp, plus full-res sceneDepth at level -1.
// Standard depth convention: 0 = near, 1 = far (sky >= 0.99995).
//
// Requires scene.glsl (SceneDesc scene) and common.glsl (linearDepth) to be included before this file.

bool hzbClipAxis(float p0, float dp, float lo, float hi, inout float tMin, inout float tMax) {
  if(abs(dp) < 1e-6)
    return p0 >= lo && p0 <= hi;
  const float inv = 1.0 / dp;
  const float a   = (lo - p0) * inv;
  const float b   = (hi - p0) * inv;
  tMin = max(tMin, min(a, b));
  tMax = min(tMax, max(a, b));
  return tMax > tMin;
  }

bool hzbSsrTrace(sampler2D depthTex, sampler2D hzbTex,
                 vec3 startWorld, vec3 reflDir, float maxDistCm,
                 int maxSteps, float minThicknessCm, float maxThicknessFrac,
                 float jitter01,
                 out vec2 hitUv, out float hitZ, out float fade) {
  hitUv = vec2(0.0);
  hitZ  = 1.0;
  fade  = 0.0;

  const vec4 startClip = scene.viewProject * vec4(startWorld, 1.0);
  if(startClip.w <= 0.001)
    return false;

  vec4 endClip = scene.viewProject * vec4(startWorld + reflDir * maxDistCm, 1.0);
  // Clip against camera near plane (clip.w >= 0.01) before perspective divide.
  if(endClip.w < 0.01) {
    const float denom = startClip.w - endClip.w;
    if(denom <= 1e-5)
      return false;
    const float s = clamp((startClip.w - 0.01) / denom, 0.0, 1.0);
    endClip = mix(startClip, endClip, s);
    }

  const vec3 startNdc = startClip.xyz / startClip.w;
  const vec3 endNdc   = endClip.xyz   / endClip.w;

  const ivec2 fullSzI = textureSize(depthTex, 0);
  const vec2  fullSz  = vec2(fullSzI);
  const vec3  p0      = vec3((startNdc.xy * 0.5 + vec2(0.5)) * fullSz, startNdc.z);
  const vec3  p1      = vec3((endNdc.xy   * 0.5 + vec2(0.5)) * fullSz, endNdc.z);
  const vec3  dp      = p1 - p0;

  const float maxDeltaPx = max(abs(dp.x), abs(dp.y));
  if(maxDeltaPx < 0.5)
    return false;

  float tMin = 0.0;
  float tMax = 1.0;
  if(!hzbClipAxis(p0.x, dp.x, 0.5, fullSz.x - 0.5, tMin, tMax))
    return false;
  if(!hzbClipAxis(p0.y, dp.y, 0.5, fullSz.y - 0.5, tMin, tMax))
    return false;
  if(!hzbClipAxis(p0.z, dp.z, 0.0, 0.99995,        tMin, tMax))
    return false;

  // Reparameterize onto the screen-clipped segment [q0, q1] so rays clipped at the near plane
  // (pointing back toward the camera) have bounded pixel span (<= max(W, H)) and pixel-accurate steps.
  const vec3  q0           = p0 + dp * tMin;
  const vec3  q1           = p0 + dp * tMax;
  const vec3  dq           = q1 - q0;
  const float clippedMaxPx = max(abs(dq.x), abs(dq.y));
  if(clippedMaxPx < 0.5)
    return false;

  // Step past origin pixel (1.5..2.25 px) when the clipped segment starts at the ray origin.
  float t = (tMin <= 1e-6) ? ((1.5 + 0.75 * jitter01) / clippedMaxPx) : 0.0;
  if(t >= 1.0)
    return false;

  const float minStepT   = 0.01 / max(clippedMaxPx, 1.0);
  const vec2  invDq      = vec2(abs(dq.x) > 1e-6 ? 1.0 / dq.x : 1e9,
                                abs(dq.y) > 1e-6 ? 1.0 / dq.y : 1e9);
  const vec2  stepDir    = vec2(dq.x >= 0.0 ? 1.0 : 0.0,
                                dq.y >= 0.0 ? 1.0 : 0.0);
  const vec2  crossNudge = vec2(dq.x >= 0.0 ? 0.002 : -0.002,
                                dq.y >= 0.0 ? 0.002 : -0.002);

  int level = 0; // start at 2x2 block, coarsen up to mip 4 (32x32)
  for(int step = 0; step < maxSteps && t < 1.0; ++step) {
    const vec3  p      = q0 + dq * t;
    const ivec2 ip     = clamp(ivec2(p.xy), ivec2(0), fullSzI - ivec2(1));
    const float cellPx = (level < 0) ? 1.0 : float(2 << level);

    const vec2  cellIdx = floor(p.xy / cellPx);
    const vec2  bound   = (cellIdx + stepDir) * cellPx + crossNudge;
    const float tx      = abs(dq.x) > 1e-6 ? (bound.x - q0.x) * invDq.x : 1.0;
    const float ty      = abs(dq.y) > 1e-6 ? (bound.y - q0.y) * invDq.y : 1.0;
    const float tNext   = min(1.0, max(min(tx, ty), t + minStepT));

    const float zNext   = q0.z + dq.z * tNext;
    const float zMaxSeg = max(p.z, zNext);

    float cellZ;
    if(level < 0)
      cellZ = texelFetch(depthTex, ip, 0).r;
    else
      cellZ = texelFetch(hzbTex, ip >> (level + 1), level).r;

    if(zMaxSeg < cellZ) {
      // Strictly in front of every surface inside this cell: skip entire cell and coarsen.
      t     = tNext;
      level = min(level + 1, 4);
      continue;
      }

    if(level >= 0) {
      // Advance to the Z entry plane inside the current cell before descending a mip level.
      if(dq.z > 1e-7 && p.z < cellZ) {
        const float tZ = (cellZ - q0.z) / dq.z;
        if(tZ > t && tZ < tNext)
          t = tZ;
        }
      --level;
      continue;
      }

    // level == -1: full-resolution pixel hit & thickness check.
    if(cellZ < 0.99995) {
      const float rayZ     = 0.5 * (p.z + zNext);
      const float linRay   = linearDepth(clamp(rayZ, 0.0, 0.99999), scene.clipInfo);
      const float linScene = linearDepth(cellZ, scene.clipInfo);
      const float dz       = linRay - linScene;
      const float thick    = max(minThicknessCm, linScene * maxThicknessFrac);
      const float nearTol  = max(4.0, linScene * 0.005);
      if(dz >= -nearTol && dz <= thick) {
        float tHit = 0.5 * (t + tNext);
        if(abs(dq.z) > 1e-7) {
          const float tExact = (cellZ - q0.z) / dq.z;
          if(tExact >= t && tExact <= tNext)
            tHit = tExact;
          }
        const vec2 hitPx = clamp(q0.xy + dq.xy * tHit, vec2(0.5), fullSz - vec2(0.5));
        hitUv = hitPx / fullSz;
        hitZ  = cellZ;
        const vec2 ef = smoothstep(vec2(0.0), vec2(0.08), hitUv) *
                        smoothstep(vec2(0.0), vec2(0.08), vec2(1.0) - hitUv);
        fade = ef.x * ef.y;
        return fade > 0.001;
        }
      }

    // Passed behind a thin foreground occluder or hit sky: advance out of this pixel.
    t = tNext;
    }

  return false;
  }

#endif
