#ifndef VIS_DISPLACEMENT_GLSL
#define VIS_DISPLACEMENT_GLSL

// Nanite Phase 3.2 — Shared Watertight Micro-Tessellation & Height Displacement helpers.
//
// Invariants:
//   1. Snapped-perimeter triangular grid of side N = max(e01, e12, e20) in [1..8]:
//      - At most (N+1)*(N+2)/2 <= 45 vertices and N*N <= 64 micro-triangles per base triangle.
//      - Consistent CCW perimeter snapping (round-half-up along v0->v1, v1->v2, v2->v0) is
//        proven 100% manifold and T-junction-free across all 512 edge-factor tuples in [1..8]^3.
//   2. Canonical endpoint ordering (dispLessPos) guarantees bit-identical tessEdge(vA, vB) and
//      bit-identical edge vertex interpolation across shared edges, clusters, and 64 m chunks.
//   3. Distance-driven trilinear height mip depends only on vertex world position, camera, and
//      material parameters (never on triangle edge lengths), guaranteeing 0 corner/seam cracks.

const uint VIS_ID_DISPLACED_BIT     = 0x80000000u;
const uint DISP_PATCH_WHOLE_CLUSTER = 0xFFFFFFFFu;

bool dispLessPos(const vec3 a, const vec3 b) {
  if(a.x != b.x)
    return a.x < b.x;
  if(a.y != b.y)
    return a.y < b.y;
  return a.z < b.z;
  }

float dispFadeWeight(const float distCm, const uint dispFadePacked) {
  const float fadeStart = float(dispFadePacked & 0xFFFFu);
  const float fadeEnd   = float((dispFadePacked >> 16u) & 0xFFFFu);
  const float span      = fadeEnd - fadeStart;
  if(!(span > 0.0))
    return (distCm < fadeStart) ? 1.0 : 0.0;
  const float t = clamp((distCm - fadeStart) / span, 0.0, 1.0);
  return 1.0 - (t * t * (3.0 - 2.0 * t));
  }

// Symmetric, camera-rotation-invariant edge subdivision factor in [1..maxSubdiv].
// Depends ONLY on the unordered pair {pA, pB}, camera position, projection scale, and material params.
uint dispTessEdge(const vec3 pA, const vec3 pB,
                  const vec3 camPos, const float projY, const float screenH, const float targetPx,
                  const uint dispParams, const uint dispFadePacked,
                  out float edgePxOut) {
  const bool swap = dispLessPos(pB, pA);
  const vec3 a = swap ? pB : pA;
  const vec3 b = swap ? pA : pB;

  const vec3  mid    = 0.5 * (a + b);
  const float lenCm  = length(b - a);
  const float distCm = max(length(mid - camPos), 10.0);
  const float edgePx = (lenCm * abs(projY) * 0.5 * screenH) / distCm;
  edgePxOut = edgePx;

  const uint maxSub = clamp((dispParams >> 16u) & 0xFFu, 1u, 8u);
  const float fadeW = dispFadeWeight(distCm, dispFadePacked);
  if(fadeW <= 0.0 || maxSub <= 1u)
    return 1u;

  // Taper subdivision smoothly in the far 25% of the fade band (where displacement is already < 15%)
  // so edges step down cleanly to 1 right at fadeEndCm with zero geometric pop.
  const float effPx = edgePx * min(fadeW * 4.0, 1.0);
  const float raw   = ceil(effPx / max(targetPx, 0.25));
  return clamp(uint(raw), 1u, maxSub);
  }

uint dispRowStart(const uint j, const uint N) {
  return (j * (2u * N + 3u - j)) >> 1u;
  }

uint dispVertCount(const uint N) {
  return ((N + 1u) * (N + 2u)) >> 1u;
  }

uvec2 dispVertToGrid(const uint vIdx, const uint N) {
  const uint total = dispVertCount(N);
  const uint r = total - 1u - vIdx;
  uint m = uint(max(0.0, (sqrt(float(8u * r + 1u)) - 1.0) * 0.5));
  if((((m + 1u) * (m + 2u)) >> 1u) <= r)
    m += 1u;
  if(((m * (m + 1u)) >> 1u) > r)
    m -= 1u;
  const uint j = N - m;
  const uint i = vIdx - dispRowStart(j, N);
  return uvec2(i, j);
  }

uvec3 dispMicroTriVerts(const uint microIdx, const uint N) {
  const uint total = N * N;
  const uint rem = total - 1u - microIdx;
  uint k = uint(sqrt(float(rem)));
  if((k + 1u) * (k + 1u) <= rem)
    k += 1u;
  if(k * k > rem)
    k -= 1u;
  const uint j = N - 1u - k;
  const uint rowBase = total - (k + 1u) * (k + 1u);
  const uint loc = microIdx - rowBase;
  const uint i = loc >> 1u;
  const bool isDown = (loc & 1u) != 0u;
  const uint r0 = dispRowStart(j, N);
  const uint r1 = dispRowStart(j + 1u, N);
  if(isDown)
    return uvec3(r0 + i + 1u, r1 + i + 1u, r1 + i);
  return uvec3(r0 + i, r0 + i + 1u, r1 + i);
  }

void dispEvalEdgeCanon(const vec3 pA, const vec3 pB,
                       const vec3 nA, const vec3 nB,
                       const vec3 snA, const vec3 snB,
                       const vec2 uvA, const vec2 uvB,
                       const uint k, const uint e,
                       out vec3 outPos, out vec3 outNorm, out vec3 outSmooth, out vec2 outUv) {
  if(k == 0u) {
    outPos    = pA;
    outNorm   = nA;
    outSmooth = snA;
    outUv     = uvA;
    return;
    }
  if(k >= e) {
    outPos    = pB;
    outNorm   = nB;
    outSmooth = snB;
    outUv     = uvB;
    return;
    }
  if(dispLessPos(pB, pA)) {
    const float t = float(e - k) / float(e);
    outPos    = mix(pB,  pA,  t);
    outNorm   = mix(nB,  nA,  t);
    outSmooth = mix(snB, snA, t);
    outUv     = mix(uvB, uvA, t);
    } else {
    const float t = float(k) / float(e);
    outPos    = mix(pA,  pB,  t);
    outNorm   = mix(nA,  nB,  t);
    outSmooth = mix(snA, snB, t);
    outUv     = mix(uvA, uvB, t);
    }
  }

void dispEvalGridAttr(const uvec2 ij, const uint N,
                      const uint e01, const uint e12, const uint e20,
                      const vec3 p0,  const vec3 p1,  const vec3 p2,
                      const vec3 n0,  const vec3 n1,  const vec3 n2,
                      const vec3 sn0, const vec3 sn1, const vec3 sn2,
                      const vec2 uv0, const vec2 uv1, const vec2 uv2,
                      out vec3 outPos, out vec3 outNorm, out vec3 outSmooth, out vec2 outUv) {
  const uint i = ij.x;
  const uint j = ij.y;
  // Snapped endpoints keep the exact smooth normal used by whole (N=1) meshlets.
  if(j == 0u) {
    const uint k = (i == 0u) ? 0u : ((i == N) ? e01 : ((2u * i * e01 + N) / (2u * N)));
    dispEvalEdgeCanon(p0, p1, n0, n1, sn0, sn1, uv0, uv1, k, e01, outPos, outNorm, outSmooth, outUv);
    if(k == 0u || k == e01)
      return;
    } else if(i == 0u) {
    // e20 runs v2->v0 CCW, so round-half-down along v0->v2 equals round-half-up along v2->v0.
    const uint k = (j == N) ? e20 : ((2u * j * e20 + N - 1u) / (2u * N));
    dispEvalEdgeCanon(p0, p2, n0, n2, sn0, sn2, uv0, uv2, k, e20, outPos, outNorm, outSmooth, outUv);
    if(k == 0u || k == e20)
      return;
    } else if(i + j == N) {
    const uint k = (2u * j * e12 + N) / (2u * N);
    dispEvalEdgeCanon(p1, p2, n1, n2, sn1, sn2, uv1, uv2, k, e12, outPos, outNorm, outSmooth, outUv);
    if(k == 0u || k == e12)
      return;
    } else {
    const float invN = 1.0 / float(N);
    const float b1   = float(i) * invN;
    const float b2   = float(j) * invN;
    const float b0   = 1.0 - b1 - b2;
    outPos    = b0 * p0  + b1 * p1  + b2 * p2;
    outNorm   = b0 * n0  + b1 * n1  + b2 * n2;
    outSmooth = b0 * sn0 + b1 * sn1 + b2 * sn2;
    outUv     = b0 * uv0 + b1 * uv1 + b2 * uv2;
    }
  const float snLen2 = dot(outSmooth, outSmooth);
  if(snLen2 > 1e-12)
    outSmooth *= inversesqrt(snLen2);
  }

vec2 dispTexAnim(const Bucket b, const uint tickCount32) {
  vec2 anim = vec2(0.0);
  if(b.texAniMapDirPeriod.x != 0)
    anim.x = float(tickCount32 % uint(abs(b.texAniMapDirPeriod.x))) / float(b.texAniMapDirPeriod.x);
  if(b.texAniMapDirPeriod.y != 0)
    anim.y = float(tickCount32 % uint(abs(b.texAniMapDirPeriod.y))) / float(b.texAniMapDirPeriod.y);
  return anim;
  }

#if defined(DISP_HAS_HEIGHT_SAMPLER)
mat3x2 dispPlanes(const vec3 p) {
  return mat3x2(vec2(p.z, -p.y), p.xz, vec2(p.x, -p.y));
  }

// Use the post-fade weights. A weight can round to one while a second
// plane still contributes, so testing the largest weight alone is unsafe.
uint dispPlaneMask(const vec3 w) {
  return (w.x > 0.0 ? 1u : 0u) | (w.y > 0.0 ? 2u : 0u) | (w.z > 0.0 ? 4u : 0u);
  }

vec3 dispWeights(const vec3 n) {
  const vec3 n2 = n*n;
  const vec3 w = n2*n2;
  const vec3 share = w / max(w.x + w.y + w.z, 1e-8);
  // Fade each minor contribution independently. A three-way tie stays symmetric.
  const vec3 kept = share * smoothstep(vec3(0.001), vec3(0.01), share);
  return kept / max(kept.x + kept.y + kept.z, 1e-8);
  }

// DXT5nm axes grow in the same fixed world directions as dispPlanes, even
// on a negative face. Project the slope onto the surface before blending.
vec3 dispPlaneNormal(const int axis, const vec3 n, const vec4 tex) {
  const vec2 xy = tex.ag * 2.0 - 1.0;
  const vec3 slope = axis == 0 ? vec3(0, -xy.y, xy.x) :
                     axis == 1 ? vec3(xy.x, 0, xy.y) : vec3(xy.x, -xy.y, 0);
  const float z = sqrt(max(0.0, 1.0 - dot(xy, xy)));
  const vec3 mapped = slope + n * (z - dot(n, slope));
  return dot(mapped, mapped) > 1e-12 ? normalize(mapped) : n;
  }

#ifdef DISP_LANDSCAPE_CONTACTS
layout(binding = 16, std430) readonly buffer LandscapeSeamBuf { uint landscapeSeams[]; };

// The contact table follows the color seams in LandscapeBlend::packSeamGrid.
// Test the undisplaced position, including snapped edge samples and whole-cluster corners.
float dispContactWeight(vec3 pos, uint key) {
  const uint table = landscapeSeams[3];
  if(table==0u)
    return 1.0;
  const uint side = landscapeSeams[0];
  const uvec2 cell = uvec2(ivec2(floor(pos.xz / float(landscapeSeams[1])))) & (side-1u);
  const uint bin = table + 1u + cell.y*side + cell.x;
  const uint end = landscapeSeams[bin+1u];
  uint at = landscapeSeams[bin];
  if(at==end)
    return 1.0;
  const float width = uintBitsToFloat(landscapeSeams[table]);
  float nearest2 = width*width;
  for(;at<end;at+=7u) {
    const uint keys = landscapeSeams[at];
    if((keys & 0xFFFFu)!=key && (keys >> 16u)!=key)
      continue;
    const vec3 a = uintBitsToFloat(uvec3(landscapeSeams[at+1u],landscapeSeams[at+2u],landscapeSeams[at+3u]));
    const vec3 b = uintBitsToFloat(uvec3(landscapeSeams[at+4u],landscapeSeams[at+5u],landscapeSeams[at+6u]));
    const vec3 ab = b-a;
    const vec3 ap = pos-a;
    const vec3 delta = ap - ab*clamp(dot(ap,ab)/max(dot(ab,ab),1e-8),0.0,1.0);
    nearest2 = min(nearest2,dot(delta,delta));
    }
  // Seam endpoints match on a 2 cm lattice. Allow for that and the compressed page grid.
  return smoothstep(4.0,width,sqrt(nearest2));
  }
#endif

// Evaluates signed displacement offset in cm at a world vertex using a vertex-only distance LOD
// so every shared corner/edge across adjacent triangles, clusters, and chunks samples identical height.
float dispSampleOffsetCm(const vec3 worldPos, const vec3 smoothN, const vec2 rawUv, const vec2 texAnim,
                         const uint bId, const Bucket b, const float screenH) {
  const float distCm = length(worldPos - scene.camPos);
  float fadeW = dispFadeWeight(distCm, b.dispFadePacked);
  if(fadeW <= 0.0 || b.dispScaleCm <= 0.0)
    return 0.0;

#ifdef DISP_LANDSCAPE_CONTACTS
  const uint reliefKey = b.extraFlags >> 16u;
  if(reliefKey!=0u) {
    fadeW *= dispContactWeight(worldPos,reliefKey);
    if(fadeW==0.0)
      return 0.0;
    }
#endif
  const uint hTexIdx = ((b.extraFlags & BK2_DISPLACEMENT_TEX) != 0u) ? b.fringeTex : bId;
  nonuniformEXT uint hTex = hTexIdx;
  const ivec2 hSz = textureSize(textureOrm[hTex], 0);
  const float worldPerPx = (2.0 * max(distCm, 10.0)) / max(abs(scene.project[1][1]) * screenH, 1.0);
  const bool projected = (b.flags & BK_PROJECTION) != 0u;
  const float repeatsPerCm = projected ? b.uvScale : 0.005 * max(b.uvScale, 0.25);
  const float texDensity = float(max(hSz.x, hSz.y)) * repeatsPerCm;
  const float hLod = clamp(log2(max(worldPerPx * texDensity, 1.0)), 0.0, 6.0);

  vec4 s;
  if(projected) {
    const mat3x2 uv = dispPlanes(worldPos * b.uvScale);
    const vec3 w = dispWeights(smoothN);
    s = vec4(0.0);
    for(int axis = 0; axis < 3; ++axis)
      if(w[axis] > 0.0)
        s += textureLod(sampler2D(textureOrm[hTex], DISP_HEIGHT_SAMPLER), uv[axis], hLod) * w[axis];
    } else {
    const vec2 texUv = (rawUv + texAnim) * b.uvScale;
    s = textureLod(sampler2D(textureOrm[hTex], DISP_HEIGHT_SAMPLER), texUv, hLod);
    }
  const float h = ((b.extraFlags & (BK2_DISPLACEMENT_AO | BK2_DISPLACEMENT_TEX)) != 0u) ? s.r : s.a;
  const float center = float(b.dispParams & 0xFFFFu) * (1.0 / 65535.0);
  return (h - center) * b.dispScaleCm * fadeW;
  }
#endif

#endif
