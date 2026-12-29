#ifndef LANDSCAPE_BLEND_GLSL
#define LANDSCAPE_BLEND_GLSL

// World-wide automatic landscape material height-blending, steep-cliff biplanar projection,
// continuous macro variation, and distance Vista-UV anti-tiling
// (reports/render-features/2026-12-02-landscape-blend/README.md).
//
// Works on BOTH vanilla/HD textures (!MATERIAL_MAPS) and custom PBR materials (MATERIAL_MAPS),
// strictly for opaque natural terrain buckets (bucket[bucketId].landscapeMeta != 0).

const uint LS_NONE            = 0u;
const uint LS_GROUND          = 1u;
const uint LS_PATH            = 2u;
const uint LS_ROCK            = 3u;
const uint LS_ROCK_STRIP      = 4u; // STEIN_02: painted top grass, pure rock body v in [0.41, 0.97]
const uint LS_ROCK_STRIP_BOTH = 5u; // STEIN_04/WALL_TRANS: top+bottom grass, pure rock body v in [0.36, 0.70]

const uint LS_SEAM_WORDS = 9u;
const uint LS_OWN_GROUND_MASK = BK_GROUND | BK_VERGE | BK_TRACK;

// Quilez biplanar parameters (aligned with material_projection.glsl)
const float LsProjSharpness = 2.0;
const float LsProjSkip      = 1.0 / 64.0;
const float LsProjDiagonal  = 0.57735027;
const float LsProjLimitSin  = 0.34202014; // sin(20 deg)
const float LsProjLimitCos  = 0.93969262; // cos(20 deg)

#if (defined(GBUFFER) && defined(FLAT_NORMAL) && !defined(HISTORY_DEPTH) && defined(BINDLESS)) || defined(VIS_RESOLVE)
#ifndef L_LandscapeSeam
const uint L_LandscapeSeam = 27u;
#endif
#ifndef DISP_LANDSCAPE_CONTACTS
layout(binding = L_LandscapeSeam, std430) readonly buffer LandscapeSeamBuf { uint landscapeSeams[]; };
#endif
#endif

bool lsIsRock(uint cls) {
  return cls == LS_ROCK || cls == LS_ROCK_STRIP || cls == LS_ROCK_STRIP_BOTH;
  }

bool lsIsRockStrip(uint cls) {
  return cls == LS_ROCK_STRIP || cls == LS_ROCK_STRIP_BOTH;
  }

// Deterministic smooth value noise in [-1, 1] (zero time dependence -> rock-solid under TAA/TAAU).
float lsHash2(ivec2 c) {
  uint h = uint(c.x) * 0x8da6b343u ^ uint(c.y) * 0xd8163841u;
  h = (h ^ (h >> 16u)) * 0x7feb352du;
  h = (h ^ (h >> 15u)) * 0x846ca68bu;
  return float((h ^ (h >> 16u)) & 0xffffu) * (2.0 / 65535.0) - 1.0;
  }

float lsNoise2D(vec2 x) {
  const ivec2 c = ivec2(floor(x));
  vec2 f = fract(x);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(lsHash2(c),              lsHash2(c + ivec2(1, 0)), f.x),
             mix(lsHash2(c + ivec2(0, 1)), lsHash2(c + ivec2(1, 1)), f.x), f.y);
  }

// Continuous world-space macro tone & subtle warm/cool weathering modulation (zero cell seams,
// identical across all material classes so seams stay 100% continuous).
vec3 lsMacroTint(vec3 pos) {
  const vec2  p      = pos.xz + vec2(pos.y * 0.35, -pos.y * 0.35);
  const float nLarge = lsNoise2D(p * (1.0 / 2600.0));
  const float nMed   = lsNoise2D(p * (1.0 / 850.0) + vec2(37.1, 19.7));
  const float nHue   = lsNoise2D(p * (1.0 / 1700.0) + vec2(-13.4, 51.2));
  const float tone   = 1.0 + 0.095 * (0.68 * nLarge + 0.32 * nMed);
  return vec3(tone * (1.0 + 0.024 * nHue), tone, tone * (1.0 - 0.024 * nHue));
  }

// Compute 20-degree face-clamped selection normal so rock beds stay aligned without flat-facet jumps.
vec3 lsSelectNormal(vec3 n, vec3 dpdx, vec3 dpdy) {
  vec3 face = cross(dpdx, dpdy);
  face = dot(face, face) > 1e-20 ? normalize(face) : n;
  if(dot(face, n) < 0.0)
    face = -face;
  if(dot(face, n) < LsProjLimitCos) {
    const vec3 side = n - face * dot(face, n);
    return dot(side, side) > 1e-12 ? (face * LsProjLimitCos + normalize(side) * LsProjLimitSin) : face;
    }
  return n;
  }

struct LsBiplanar {
  vec2  uv0, dx0, dy0;
  vec2  uv1, dx1, dy1;
  vec3  t0, b0, t1, b1;
  float w1;
  };

void lsPlaneCoords(out vec2 uv, out vec2 dx, out vec2 dy, out vec3 t, out vec3 b,
                   uint axis, vec3 select, vec3 n, vec3 pos, vec3 dpdx, vec3 dpdy, float k, float frame) {
  const float side = select[axis] >= 0.0 ? 1.0 : -1.0;
  vec3 eu, ev;
  if(axis == 1u) {
    eu = vec3(1.0, 0.0, 0.0);
    ev = vec3(0.0, 0.0, -side);
    } else if(axis == 0u) {
    eu = vec3(0.0, 0.0, side);
    ev = vec3(0.0, -1.0, 0.0);
    } else {
    eu = vec3(-side, 0.0, 0.0);
    ev = vec3(0.0, -1.0, 0.0);
    }
  uv = vec2(dot(pos, eu), dot(pos, ev)) * k;
  dx = vec2(dot(dpdx, eu), dot(dpdx, ev)) * k * scene.mipGradScale;
  dy = vec2(dot(dpdy, eu), dot(dpdy, ev)) * k * scene.mipGradScale;
  t  = (eu - n * dot(n, eu)) * frame;
  b  = (ev - n * dot(n, ev)) * frame;
  }

LsBiplanar lsBuildBiplanar(vec3 pos, vec3 n, vec3 select, vec3 dpdx, vec3 dpdy, float k) {
  LsBiplanar bp;
  const vec3 a = abs(select);
  const uint major  = (a.x >= a.y && a.x >= a.z) ? 0u : (a.y >= a.z ? 1u : 2u);
  const uint o1     = (major + 1u) % 3u;
  const uint o2     = (major + 2u) % 3u;
  const uint median = a[o1] >= a[o2] ? o1 : o2;
  vec2 w = clamp((vec2(a[major], a[median]) - LsProjDiagonal) / (1.0 - LsProjDiagonal), 0.0, 1.0);
  w = pow(w, vec2(LsProjSharpness));
  const float r  = w.y / max(w.x + w.y, 1e-6);
  const float s0 = max(1.0 - r - LsProjSkip, 0.0);
  const float s1 = max(r - LsProjSkip, 0.0);
  bp.w1 = s1 / max(s0 + s1, 1e-6);
  const float frame = dot(n, cross(dpdx, dpdy)) < 0.0 ? -1.0 : 1.0;
  lsPlaneCoords(bp.uv0, bp.dx0, bp.dy0, bp.t0, bp.b0, major,  select, n, pos, dpdx, dpdy, k, frame);
  lsPlaneCoords(bp.uv1, bp.dx1, bp.dy1, bp.t1, bp.b1, median, select, n, pos, dpdx, dpdy, k, frame);
  return bp;
  }

// Fold a biplanar UV's V coordinate smoothly into a strip texture's pure-rock interior [vLo, vHi]
// with exact 1:1 texel aspect ratio (|d(vFold)/d(v)| == 1.0, zero green grass stripes repeated!).
vec2 lsFoldStripUv(vec2 uv, float vLo, float vHi) {
  const float span  = vHi - vLo;
  const float phase = uv.y / span;
  const float tri   = abs(2.0 * fract(phase * 0.5) - 1.0);
  return vec2(uv.x, vLo + span * tri);
  }

struct LsSample {
  vec3  albedo;
  vec3  normal;
  vec3  orm;
  float hasOrm;
  float height;
  };

vec3 lsSampleTexAlbedo(uint bId, vec2 uv, vec2 dx, vec2 dy) {
#if defined(BINDLESS)
  nonuniformEXT uint tId = bId;
#else
  const uint tId = 0u;
#endif
  return textureGrad(sampler2D(textureMain[tId], samplerMain), uv, dx, dy).rgb;
  }

#if defined(MATERIAL_MAPS)
vec3 lsProjNormal(vec3 t, vec3 b, vec3 n, vec4 tex) {
  const vec2 xy = tex.ag * 2.0 - 1.0;
  const float len2 = max(dot(t, t), dot(b, b));
  if(len2 <= 1e-20)
    return n;
  const float s = inversesqrt(len2);
  return normalize(t * (xy.x * s) + b * (xy.y * s) + n * sqrt(max(0.0, 1.0 - dot(xy, xy))));
  }

vec4 lsSampleTexNormal(uint bId, vec2 uv, vec2 dx, vec2 dy) {
#if defined(BINDLESS)
  nonuniformEXT uint tId = bId;
#else
  const uint tId = 0u;
#endif
  return textureGrad(sampler2D(textureNormal[tId], samplerMain), uv, dx, dy);
  }

vec3 lsSampleTexOrm(uint bId, vec2 uv, vec2 dx, vec2 dy) {
#if defined(BINDLESS)
  nonuniformEXT uint tId = bId;
#else
  const uint tId = 0u;
#endif
  return textureGrad(sampler2D(textureOrm[tId], samplerMain), uv, dx, dy).rgb;
  }
#endif

// Height proxy in [0, 1]: raised stones/tufts are high, crevices/dark soil are low.
float lsExtractHeight(vec3 albedo, vec3 orm, bool hasOrm, vec3 pos) {
  const float luma  = dot(albedo, vec3(0.299, 0.587, 0.114));
  const float lumaH = smoothstep(0.04, 0.58, luma);
  const float micro = 0.5 + 0.5 * (0.65 * lsNoise2D(pos.xz * (1.0 / 32.0) + pos.y * 0.015) +
                                   0.35 * lsNoise2D(pos.xz * (1.0 / 13.0) + vec2(11.7, -7.3)));
  if(hasOrm)
    return clamp(0.55 * orm.r + 0.25 * lumaH + 0.20 * micro, 0.0, 1.0);
  return clamp(0.66 * lumaH + 0.34 * micro, 0.0, 1.0);
  }

// Exact endpoint-preserving symmetric height-blend weight (mirrors LandscapeBlend::heightBlendWeight).
float lsHeightBlendWeight(float hA, float hB, float w, float contrast) {
  const float wc   = clamp(w, 0.0, 1.0);
  const float mask = 4.0 * wc * (1.0 - wc);
  const float s    = wc + (hB - hA) * 0.42 * mask;
  const float c    = clamp(contrast, 0.02, 0.49);
  return smoothstep(0.5 - c, 0.5 + c, s);
  }

// Sample a natural landscape material with appropriate projection (world biplanar for Rock & RockStrip,
// planar XZ + steep biplanar fallback for Ground, authored mesh UV for Path).
// When `keepStripRim` is true on RockStrip, the artist-painted top/bottom grass rim is height-blended
// over the biplanar rock body so ledges stay grassy while the entire cliff wall is unstretched.
LsSample lsSampleMaterial(uint bId, uint cls, float tileCm, vec3 pos, vec3 n, vec3 select,
                          vec3 dpdx, vec3 dpdy, vec2 meshUv, vec2 dMeshDx, vec2 dMeshDy,
                          float camDist, bool cliffOn, bool seamOn, bool keepStripRim,
                          vec3 ownMeshAlbedo, vec3 ownMeshNormal, vec3 ownMeshOrm) {
  LsSample s;
  s.albedo = vec3(0.0);
  s.normal = n;
  s.orm    = vec3(1.0, 1.0, 0.0);
  s.hasOrm = 0.0;

  const uint flags = bucket[bId].flags;
#if defined(MATERIAL_MAPS)
  const bool hasMaps   = (flags & BK_MATERIAL_MAPS) != 0u;
  const bool hasNormal = hasMaps && (flags & BK_NORMAL) != 0u;
  const bool hasOrm    = hasMaps && (flags & BK_ORM) != 0u;
  s.hasOrm = hasMaps ? 1.0 : 0.0;
#else
  const bool hasOrm = false;
#endif
  const float k = 1.0 / max(tileCm, 50.0);

  // Rock & RockStrip: Quilez 2-plane biplanar projection + distance x4 Vista anti-tiling.
  if(lsIsRock(cls) && cliffOn) {
    const LsBiplanar bp = lsBuildBiplanar(pos, n, select, dpdx, dpdy, k);
    const bool strip = lsIsRockStrip(cls);
    const float vLo  = (cls == LS_ROCK_STRIP_BOTH) ? 0.36 : 0.41;
    const float vHi  = (cls == LS_ROCK_STRIP_BOTH) ? 0.70 : 0.97;
    const vec2 uv0   = strip ? lsFoldStripUv(bp.uv0, vLo, vHi) : bp.uv0;
    const vec2 uv1   = strip ? lsFoldStripUv(bp.uv1, vLo, vHi) : bp.uv1;

    vec3 col = lsSampleTexAlbedo(bId, uv0, bp.dx0, bp.dy0);
    if(bp.w1 > 0.0)
      col = mix(col, lsSampleTexAlbedo(bId, uv1, bp.dx1, bp.dy1), bp.w1);

    const float vistaW = smoothstep(1800.0, 5200.0, camDist) * 0.45;
    if(vistaW > 0.004) {
      const vec2 uvFar = strip ? lsFoldStripUv(bp.uv0 * 0.25, vLo, vHi) : (bp.uv0 * 0.25);
      const vec3 colFar = lsSampleTexAlbedo(bId, uvFar, bp.dx0 * 0.25, bp.dy0 * 0.25);
      col = mix(col, colFar, vistaW);
      }
    s.albedo = col;

#if defined(MATERIAL_MAPS)
    if(hasNormal) {
      vec3 nm = lsProjNormal(bp.t0, bp.b0, n, lsSampleTexNormal(bId, uv0, bp.dx0, bp.dy0));
      if(bp.w1 > 0.0)
        nm = mix(nm, lsProjNormal(bp.t1, bp.b1, n, lsSampleTexNormal(bId, uv1, bp.dx1, bp.dy1)), bp.w1);
      if(vistaW > 0.004)
        nm = mix(nm, n, vistaW * 0.45);
      s.normal = normalize(nm);
      }
    if(hasOrm) {
      vec3 o = lsSampleTexOrm(bId, uv0, bp.dx0, bp.dy0);
      if(bp.w1 > 0.0)
        o = mix(o, lsSampleTexOrm(bId, uv1, bp.dx1, bp.dy1), bp.w1);
      s.orm = o;
      }
#endif
    s.height = lsExtractHeight(s.albedo, s.orm, hasOrm, pos);

    // Preserve artist-painted top (and bottom on STEIN_04) grass rim via height-blend over the biplanar rock!
    if(strip && keepStripRim) {
      const float vRaw  = (meshUv.y >= -0.05 && meshUv.y <= 1.50) ? clamp(meshUv.y, 0.0, 1.0) : fract(meshUv.y);
      const float wNoise = 0.06 * lsNoise2D(pos.xz * (1.0 / 450.0));
      const float topEnd = (cls == LS_ROCK_STRIP_BOTH) ? 0.34 : 0.40;
      float rimW = 1.0 - smoothstep(0.12 + wNoise, topEnd + wNoise, vRaw);
      if(cls == LS_ROCK_STRIP_BOTH)
        rimW = max(rimW, smoothstep(0.72 + wNoise, 0.90 + wNoise, vRaw));
      if(rimW > 0.001) {
        const float hRim = lsExtractHeight(ownMeshAlbedo, ownMeshOrm, hasOrm, pos);
        const float bRim = lsHeightBlendWeight(s.height, hRim, rimW, 0.16);
        s.albedo = mix(s.albedo, ownMeshAlbedo, bRim);
        s.normal = normalize(mix(s.normal, ownMeshNormal, bRim));
        s.orm    = mix(s.orm, ownMeshOrm, bRim);
        s.height = mix(s.height, hRim, bRim);
        }
      }
    return s;
    }

  // Ground: fast 1-tap planar XZ on flat/gentle terrain, biplanar on steep slopes (|n.y| < 0.72),
  // plus distance x3.5 Vista anti-tiling to break up repeating meadow grids.
  if(cls == LS_GROUND && (seamOn || cliffOn)) {
    const float steep  = 1.0 - smoothstep(0.58, 0.78, abs(select.y));
    const float vistaW = smoothstep(2200.0, 5800.0, camDist) * 0.35;
    if(steep < 0.01 || !cliffOn) {
      const vec2 uv = pos.xz * k;
      const vec2 dx = dpdx.xz * k * scene.mipGradScale;
      const vec2 dy = dpdy.xz * k * scene.mipGradScale;
      vec3 col = lsSampleTexAlbedo(bId, uv, dx, dy);
      if(vistaW > 0.004)
        col = mix(col, lsSampleTexAlbedo(bId, uv * 0.285, dx * 0.285, dy * 0.285), vistaW);
      s.albedo = col;
#if defined(MATERIAL_MAPS)
      if(hasNormal) {
        const float frame = dot(n, cross(dpdx, dpdy)) < 0.0 ? -1.0 : 1.0;
        const vec3 t = (vec3(1.0, 0.0, 0.0) - n * n.x) * frame;
        const vec3 b = (vec3(0.0, 0.0, 1.0) - n * n.z) * frame;
        vec3 nm = lsProjNormal(t, b, n, lsSampleTexNormal(bId, uv, dx, dy));
        if(vistaW > 0.004)
          nm = mix(nm, n, vistaW * 0.40);
        s.normal = normalize(nm);
        }
      if(hasOrm)
        s.orm = lsSampleTexOrm(bId, uv, dx, dy);
#endif
      } else {
      const LsBiplanar bp = lsBuildBiplanar(pos, n, select, dpdx, dpdy, k);
      vec3 col = lsSampleTexAlbedo(bId, bp.uv0, bp.dx0, bp.dy0);
      if(bp.w1 > 0.0)
        col = mix(col, lsSampleTexAlbedo(bId, bp.uv1, bp.dx1, bp.dy1), bp.w1);
      if(vistaW > 0.004)
        col = mix(col, lsSampleTexAlbedo(bId, bp.uv0 * 0.285, bp.dx0 * 0.285, bp.dy0 * 0.285), vistaW);
      s.albedo = col;
#if defined(MATERIAL_MAPS)
      if(hasNormal) {
        vec3 nm = lsProjNormal(bp.t0, bp.b0, n, lsSampleTexNormal(bId, bp.uv0, bp.dx0, bp.dy0));
        if(bp.w1 > 0.0)
          nm = mix(nm, lsProjNormal(bp.t1, bp.b1, n, lsSampleTexNormal(bId, bp.uv1, bp.dx1, bp.dy1)), bp.w1);
        s.normal = normalize(nm);
        }
      if(hasOrm) {
        vec3 o = lsSampleTexOrm(bId, bp.uv0, bp.dx0, bp.dy0);
        if(bp.w1 > 0.0)
          o = mix(o, lsSampleTexOrm(bId, bp.uv1, bp.dx1, bp.dy1), bp.w1);
        s.orm = o;
        }
#endif
      }
    s.height = lsExtractHeight(s.albedo, s.orm, hasOrm, pos);
    return s;
    }

  // Authored mesh UV path (Path, or cliff-projection disabled).
  const vec2 dx = dMeshDx * scene.mipGradScale;
  const vec2 dy = dMeshDy * scene.mipGradScale;
  s.albedo = lsSampleTexAlbedo(bId, meshUv, dx, dy);
#if defined(MATERIAL_MAPS)
  if(hasNormal)
    s.normal = mappedNormal(n, dpdx, dpdy, dMeshDx, dMeshDy, lsSampleTexNormal(bId, meshUv, dx, dy));
  if(hasOrm)
    s.orm = lsSampleTexOrm(bId, meshUv, dx, dy);
#endif
  s.height = lsExtractHeight(s.albedo, s.orm, hasOrm, pos);
  return s;
  }

#if (defined(GBUFFER) && defined(FLAT_NORMAL) && !defined(HISTORY_DEPTH) && defined(BINDLESS)) || defined(VIS_RESOLVE)
bool lsNearestSeam(vec3 pos, uint myMatKey, uint myCls, bool myOwnGround, bool cliffOn, float limitCm,
                   out float outDist, out uint outOtherBucket, out uint outOtherCls, out bool outSymmetric) {
  outDist        = limitCm;
  outOtherBucket = 0u;
  outOtherCls    = LS_NONE;
  outSymmetric   = false;
  const uint side = landscapeSeams[0];
  if(side == 0u || myMatKey == 0u || myCls == LS_NONE)
    return false;

  const ivec2 c = ivec2(floor(pos.xz / float(landscapeSeams[1])));
  const uint  e = landscapeSeams[4u + (uint(c.y) & (side - 1u)) * side + (uint(c.x) & (side - 1u))];
  const uint  count = e & 63u;
  if(count == 0u)
    return false;

  // BK_GROUND / BK_VERGE / BK_TRACK buckets keep their custom grassOwnGround look and act as
  // asymmetric receivers (world-projected rock/ground blends seamlessly over their seam edge).
  const bool myWorld = !myOwnGround && ((myCls == LS_GROUND) || (cliffOn && lsIsRock(myCls)));
  uint at = e >> 6u;
  uint bestMat = 0xFFFFu;
  bool found = false;

  for(uint i = 0u; i < count; ++i, at += LS_SEAM_WORDS) {
    const uint w8 = landscapeSeams[at + 8u];
    const uint matA = w8 & 0x1FFFu;
    const uint matB = (w8 >> 13u) & 0x1FFFu;
    const bool matchA = (matA == myMatKey);
    const bool matchB = (matB == myMatKey);
    if(!matchA && !matchB)
      continue;
    const uint otherCls = matchA ? ((w8 >> 29u) & 0x7u) : ((w8 >> 26u) & 0x7u);
    const uint otherBucket = matchA ? landscapeSeams[at + 7u] : landscapeSeams[at + 6u];
    const bool otherOwnGround = (bucket[otherBucket].flags & LS_OWN_GROUND_MASK) != 0u;
    // Skip meadow<->road pairs already handled by grassOwnGround (BK_GROUND/BK_VERGE/BK_TRACK).
    if(myOwnGround && otherOwnGround)
      continue;
    const bool otherWorld = !otherOwnGround && ((otherCls == LS_GROUND) || (cliffOn && lsIsRock(otherCls)));
    // Asymmetric seam (world-projected <-> Path/OwnGround): blend on the non-world side (w=1 at edge -> seamless!).
    if(myWorld && !otherWorld)
      continue;
    if(!otherWorld)
      continue;

    const vec3 a = vec3(uintBitsToFloat(landscapeSeams[at + 0u]),
                        uintBitsToFloat(landscapeSeams[at + 1u]),
                        uintBitsToFloat(landscapeSeams[at + 2u]));
    const vec3 b = vec3(uintBitsToFloat(landscapeSeams[at + 3u]),
                        uintBitsToFloat(landscapeSeams[at + 4u]),
                        uintBitsToFloat(landscapeSeams[at + 5u]));
    const vec3 ab = b - a;
    const vec3 ap = pos - a;
    const float t = clamp(dot(ap, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
    const float d = length(ap - ab * t);

    const uint otherMat = matchA ? matB : matA;
    if(d < outDist - 0.5 || (abs(d - outDist) <= 0.5 && (!found || otherMat < bestMat))) {
      outDist        = d;
      outOtherBucket = otherBucket;
      outOtherCls    = otherCls;
      outSymmetric   = myWorld && otherWorld;
      bestMat        = otherMat;
      found          = true;
      }
    }
  return found;
  }
#endif

// Core implementation shared by mainGBuffer (normal landscape) and post-grassOwnGround (BK_GROUND/VERGE/TRACK).
void applyLandscapeBlendImpl(uint bId, bool afterGrassOwn, vec3 pos, vec3 n, vec3 dpdx, vec3 dpdy,
                             vec2 meshUv, vec2 dMeshDx, vec2 dMeshDy,
                             inout vec4 diffuseOut, inout uint normalOut
#if defined(MATERIAL_MAPS)
                             , inout vec4 ormOut
#endif
                             ) {
  const uint meta = bucket[bId].landscapeMeta;
  if(meta == 0u)
    return;
  const bool ownGround = (bucket[bId].flags & LS_OWN_GROUND_MASK) != 0u;
  if(ownGround != afterGrassOwn)
    return;

  const uint vf2     = scene.viewFlags2;
  const bool seamOn  = (vf2 & VF2_LANDSCAPE_BLEND) != 0u;
  const bool cliffOn = (vf2 & VF2_LANDSCAPE_CLIFF) != 0u;
  if(!seamOn && !cliffOn)
    return;
  if(afterGrassOwn && !seamOn)
    return;

  const uint  myCls    = meta & 0x7u;
  const uint  myMatKey = (meta >> 3u) & 0x1FFFu;
  const float myTileCm = float(meta >> 16u);
  const float camDist  = length(pos - scene.camPos);
  const vec3  select   = lsSelectNormal(n, dpdx, dpdy);

  if(!seamOn && !lsIsRock(myCls))
    return;

  const vec3 origAlbedo = diffuseOut.rgb;
  const vec3 origNormal = decodeNormal(normalOut);
#if defined(MATERIAL_MAPS)
  const vec3  origOrm    = ormOut.rgb;
  const float origHasOrm = ormOut.a;
  const bool  origOrmOn  = ormOut.a > 0.5 && (bucket[bId].flags & BK_ORM) != 0u;
#else
  const vec3  origOrm    = vec3(1.0, 1.0, 0.0);
  const float origHasOrm = 0.0;
  const bool  origOrmOn  = false;
#endif

  // Primary sample (keep grassOwnGround or authored Path result when appropriate).
  LsSample a;
  if(!ownGround && (lsIsRock(myCls) || myCls == LS_GROUND)) {
    a = lsSampleMaterial(bId, myCls, myTileCm, pos, n, select, dpdx, dpdy, meshUv, dMeshDx, dMeshDy,
                         camDist, cliffOn, seamOn, true, origAlbedo, origNormal, origOrm);
    } else {
    a.albedo = origAlbedo;
    a.normal = origNormal;
    a.orm    = origOrm;
    a.hasOrm = origHasOrm;
    a.height = lsExtractHeight(a.albedo, a.orm, origOrmOn, pos);
    }

  vec3  finalAlbedo = a.albedo;
  vec3  finalNormal = a.normal;
  vec3  finalOrm    = a.orm;
  float finalHasOrm = a.hasOrm;
  bool  blendedSeam = false;

#if (defined(GBUFFER) && defined(FLAT_NORMAL) && !defined(HISTORY_DEPTH) && defined(BINDLESS)) || defined(VIS_RESOLVE)
  if(seamOn) {
    float seamDist = 0.0;
    uint  otherBucket = 0u;
    uint  otherCls = LS_NONE;
    bool  symmetric = false;
    if(lsNearestSeam(pos, myMatKey, myCls, ownGround, cliffOn, 155.0, seamDist, otherBucket, otherCls, symmetric)) {
      const float wander = 1.0 + 0.30 * lsNoise2D(pos.xz * (1.0 / 320.0)) +
                                 0.14 * lsNoise2D(pos.xz * (1.0 / 110.0) + vec2(19.3, -11.1));
      const float baseWidth = symmetric ? ((lsIsRock(myCls) && lsIsRock(otherCls)) ? 90.0 : 108.0) : 78.0;
      const float effWidth  = baseWidth * clamp(wander, symmetric ? 0.55 : 0.60, symmetric ? 1.45 : 1.35);
      if(seamDist < effWidth) {
        const uint  otherMeta   = bucket[otherBucket].landscapeMeta;
        const float otherTileCm = otherMeta != 0u ? float(max(otherMeta >> 16u, 50u)) : 400.0;
        const LsSample b = lsSampleMaterial(otherBucket, otherCls, otherTileCm, pos, n, select, dpdx, dpdy,
                                            meshUv, dMeshDx, dMeshDy, camDist, cliffOn, seamOn, false,
                                            origAlbedo, origNormal, origOrm);
        const float ramp     = 1.0 - smoothstep(0.0, effWidth, seamDist);
        const float wRaw     = symmetric ? (0.5 * ramp) : ramp;
        const float contrast = mix(0.14, 0.34, smoothstep(2500.0, 6500.0, camDist));
        const float blend    = lsHeightBlendWeight(a.height, b.height, wRaw, contrast);

        // Apply world macro tint to the incoming neighbor when blending onto grassOwnGround (which has its own tone).
        const vec3 bAlbedo = ownGround ? (b.albedo * lsMacroTint(pos)) : b.albedo;
        finalAlbedo = mix(a.albedo, bAlbedo, blend);
        finalNormal = normalize(mix(a.normal, b.normal, blend));
        finalOrm    = mix(a.orm, b.orm, blend);
        finalHasOrm = max(a.hasOrm, b.hasOrm);
        blendedSeam = true;

        const bool isRockGround = (lsIsRock(myCls) && !lsIsRock(otherCls)) ||
                                  (!lsIsRock(myCls) && lsIsRock(otherCls));
        if(isRockGround) {
          const float crevice = (1.0 - smoothstep(0.0, effWidth, seamDist)) * (1.0 - min(a.height, b.height));
          finalAlbedo *= (1.0 - 0.10 * crevice);
          finalOrm.r  *= (1.0 - 0.14 * crevice);
          }
        }
      }
    }
#endif

  // Keep grassOwnGround untouched away from seams (it already has its own macro tone!).
  if(ownGround && !blendedSeam)
    return;

  if(!ownGround)
    finalAlbedo *= lsMacroTint(pos);

  diffuseOut.rgb = finalAlbedo;
  normalOut      = encodeNormal(finalNormal);
#if defined(MATERIAL_MAPS)
  ormOut.rgb = finalOrm;
  ormOut.a   = finalHasOrm;
#endif
  }

// Main G-buffer hook (non-BK_GROUND/VERGE/TRACK natural landscape)
void applyLandscapeBlend(uint bId, vec3 pos, vec3 n, vec3 dpdx, vec3 dpdy,
                         vec2 meshUv, vec2 dMeshDx, vec2 dMeshDy,
                         inout vec4 diffuseOut, inout uint normalOut
#if defined(MATERIAL_MAPS)
                         , inout vec4 ormOut
#endif
                         ) {
  applyLandscapeBlendImpl(bId, false, pos, n, dpdx, dpdy, meshUv, dMeshDx, dMeshDy,
                          diffuseOut, normalOut
#if defined(MATERIAL_MAPS)
                          , ormOut
#endif
                          );
  }

// Post-grassOwnGround hook (height-blends BK_GROUND/VERGE/TRACK borders against adjacent cliffs & forest ground)
void applyLandscapeBlendAfterGrass(uint bId, vec3 pos, vec3 n, vec3 dpdx, vec3 dpdy,
                                   vec2 meshUv, vec2 dMeshDx, vec2 dMeshDy,
                                   inout vec4 diffuseOut, inout uint normalOut
#if defined(MATERIAL_MAPS)
                                   , inout vec4 ormOut
#endif
                                   ) {
  applyLandscapeBlendImpl(bId, true, pos, n, dpdx, dpdy, meshUv, dMeshDx, dMeshDy,
                          diffuseOut, normalOut
#if defined(MATERIAL_MAPS)
                          , ormOut
#endif
                          );
  }

#endif
