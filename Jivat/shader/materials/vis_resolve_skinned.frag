#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : enable

#include "common.glsl"
#include "scene.glsl"

// Stage A2 (Nanite Skinned Meshes) — Dedicated Bin 5 Deferred Material Resolve for Skinned VisBuffer pixels.
// Ultra-low-VGPR shader: reads 3 compact 32-byte pre-skinned vertices from skinnedVerts[] (zero bone/DQS/ClusterPagePool
// math), evaluates exact perspective barycentrics & analytical screen-space derivatives, PBR/ORM/Normal/SpecularAA,
// Charlie fabric sheen (BK2_SHEEN), Skin SSS (BK_SSS), emissive, and exact per-pixel motion vectors.
layout(binding = 0, std140) uniform           UboScene       { SceneDesc scene;             };
layout(binding = 1, std430) readonly  buffer  SkinClusterBuf { uvec4     skinnedClusters[]; };
layout(binding = 2, std430) readonly  buffer  SkinVertBuf    { uvec4     skinnedVerts[];    };
layout(binding = 3, std140) readonly  buffer  Bbo            { Bucket    bucket[];          };
layout(binding = 4, std430) readonly  buffer  Ibo            { uint      indexes[];         } ibo[];
layout(binding = 6)         uniform texture2D textureMain[];
layout(binding = 7)         uniform sampler   samplerMain;
#if defined(MATERIAL_MAPS)
layout(binding = 8)         uniform texture2D textureNormal[];
layout(binding = 9)         uniform texture2D textureOrm[];
#endif
#if defined(VISBUF_ATT)
layout(binding = 10)        uniform usampler2D visIdTex;
layout(binding = 11, std430) readonly buffer   VisDepth32Buf  { uint      visDepth32[];      };
layout(binding = 12, std430) readonly buffer   VisSwId32Buf   { uint      visSwId32[];       };
#else
layout(binding = 10, std430) readonly buffer   VisBuf64Raw    { uvec2     visBuf64[];        };
#endif

layout(push_constant, std430) uniform UboPush {
  uint screenW;
  uint screenH;
  uint swEnabled;
  uint pad1;
  } push;

layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
#if defined(MATERIAL_MAPS)
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 4) out uint outHistoryOwner;
#endif
#else
layout(location = 2) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 3) out uint outHistoryOwner;
#endif
#endif

#if defined(MATERIAL_MAPS)
#define GBUFFER 1
#include "materials/specular_aa.glsl"
#include "materials/body_wetness.glsl"
#endif

const uint VIS_ID_SKINNED_BIT = 0x20000000u;
const uint MaxVert = 64u;
const uint MaxPrim = 64u;

struct VisInterp {
  vec3 q;
  vec3 dqDx;
  vec3 dqDy;
  };

float sum3(vec3 v) {
  return v.x + v.y + v.z;
  }

VisInterp visInterpolation(vec4 a, vec4 b, vec4 c, vec2 pixel, vec2 viewport) {
  const vec3 w     = vec3(a.w, b.w, c.w);
  const vec3 clipX = vec3(a.x, b.x, c.x);
  const vec3 clipY = vec3(a.y, b.y, c.y);
  const vec2 invVp = 1.0 / viewport;
  const vec2 p     = (pixel - 0.5 * viewport) * (2.0 * invVp);
  const vec3 x     = fma(vec3(-p.x), w, clipX);
  const vec3 y     = fma(vec3(-p.y), w, clipY);
  return VisInterp(cross(x, y),
                   cross(-2.0 * invVp.x * w, y),
                   cross(x, -2.0 * invVp.y * w));
  }

vec3 visQuadDerivative(vec3 q, vec3 dq, float oddPixel) {
  const vec3  low     = q - oddPixel * dq;
  const float lowSum  = sum3(low);
  const float highSum = lowSum + sum3(dq);
  if(lowSum == 0.0 || highSum == 0.0)
    return vec3(0.0);
  return (dq - (low / lowSum) * sum3(dq)) / highSum;
  }

vec3 octNormalDecode(uint bits) {
  const vec2 e = unpackSnorm2x16(bits);
  vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
  if(n.z < 0.0)
    n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
  return normalize(n);
  }

#if defined(MATERIAL_MAPS)
vec3 mappedNormal(vec3 normal, vec3 dpdx, vec3 dpdy, vec2 duvdx, vec2 duvdy, vec3 tangentNormal) {
  vec3 n = normalize(normal);
  vec3 py = cross(dpdy, n);
  vec3 px = cross(n, dpdx);
  vec3 t = py * duvdx.x + px * duvdy.x;
  vec3 b = py * duvdx.y + px * duvdy.y;
  float len2 = max(dot(t, t), dot(b, b));
  if(len2 <= 1e-20)
    return n;
  return normalize(mat3(t * inversesqrt(len2), b * inversesqrt(len2), n) * tangentNormal);
  }
#endif

struct SkinVert {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  vec3 dPrev;
  float wet; // body_wetness.glsl
  };

SkinVert pullSkinnedVert(const uint skinIdx, const uint vertId) {
  const uint  base = (skinIdx * MaxVert + vertId) * 2u;
  const uvec4 w0   = skinnedVerts[base + 0u];
  const uvec4 w1   = skinnedVerts[base + 1u];
  SkinVert v;
  v.pos    = vec3(uintBitsToFloat(w0.x), uintBitsToFloat(w0.y), uintBitsToFloat(w0.z));
  v.normal = octNormalDecode(w0.w);
  v.uv     = vec2(uintBitsToFloat(w1.x), uintBitsToFloat(w1.y));
  const vec2 dxy = unpackHalf2x16(w1.z);
  const vec2 dz0 = unpackHalf2x16(w1.w);
  v.dPrev  = vec3(dxy, dz0.x);
  v.wet    = dz0.y;
  return v;
  }

void main() {
  const ivec2 pixel = ivec2(gl_FragCoord.xy);
  const bool inBounds = (pixel.x >= 0 && pixel.y >= 0 &&
                         uint(pixel.x) < push.screenW && uint(pixel.y) < push.screenH);
  uint visId = 0u;
  float resolvedDepth = 1.0;

  if(inBounds) {
#if defined(VISBUF_ATT)
    uint swDepthKey = 0u;
    if((push.swEnabled & 1u) != 0u) {
      const uint pixIdx = uint(pixel.y) * push.screenW + uint(pixel.x);
      swDepthKey = visDepth32[pixIdx];
      if(swDepthKey != 0u) {
        visId = visSwId32[pixIdx];
        if(visId != 0u)
          resolvedDepth = clamp(uintBitsToFloat(0xFFFFFFFFu - swDepthKey), 0.0, 1.0);
        else
          swDepthKey = 0u;
        }
      }
    if(swDepthKey == 0u)
      visId = texelFetch(visIdTex, pixel, 0).r;
#else
    const uvec2 v64 = visBuf64[uint(pixel.y) * push.screenW + uint(pixel.x)];
    if(v64.y != 0u && v64.x != 0u) {
      visId         = v64.x;
      resolvedDepth = clamp(uintBitsToFloat(0xFFFFFFFFu - v64.y), 0.0, 1.0);
      }
#endif
    }

  outDiffuse = vec4(0.0);
  outNormal  = 0u;
  outMotion  = vec2(0.0);
#if defined(MATERIAL_MAPS)
  outOrm     = vec4(1.0, 1.0, 0.0, 0.0);
#endif

  const bool pixelActive = ((visId & VIS_ID_SKINNED_BIT) != 0u);
  bool applySpecAa = false;
  vec3 worldPos = vec3(0.0);
  vec3 shadedNormal = vec3(0.0, 1.0, 0.0);
  vec3 geoDnDx = vec3(0.0);
  vec3 geoDnDy = vec3(0.0);
  float clusterTag = 0.0;

  if(pixelActive) {
    const uint skinIdx = ((visId & 0x1FFFFFFFu) >> 7u) - 1u;
    const uint primId  = visId & 0x3Fu;
    const uvec4 cl     = skinnedClusters[skinIdx];
    const uint meshletId = cl.y;
    const uint bucketId  = cl.z;
    clusterTag = float((skinIdx & 0xFFFFu) + 1u);

    nonuniformEXT uint bi = bucketId;
    const uint bits = ibo[bi].indexes[meshletId * MaxPrim + primId];
    const uvec3 tri = uvec3(bits & 0xFFu, (bits >> 8u) & 0xFFu, (bits >> 16u) & 0xFFu);

    const SkinVert v0 = pullSkinnedVert(skinIdx, tri.x);
    const SkinVert v1 = pullSkinnedVert(skinIdx, tri.y);
    const SkinVert v2 = pullSkinnedVert(skinIdx, tri.z);

    const vec4 clip0 = scene.viewProject * vec4(v0.pos, 1.0);
    const vec4 clip1 = scene.viewProject * vec4(v1.pos, 1.0);
    const vec4 clip2 = scene.viewProject * vec4(v2.pos, 1.0);

    const vec2 viewport = vec2(float(push.screenW), float(push.screenH));
    const VisInterp interp = visInterpolation(clip0, clip1, clip2, gl_FragCoord.xy, viewport);
    const float qSum   = sum3(interp.q);
    const vec3 weights = (qSum == 0.0) ? vec3(1.0, 0.0, 0.0) : (interp.q / qSum);

#if defined(VISBUF_ATT)
    if((push.swEnabled & 1u) == 0u || visDepth32[uint(pixel.y) * push.screenW + uint(pixel.x)] == 0u ||
       visSwId32[uint(pixel.y) * push.screenW + uint(pixel.x)] == 0u) {
      const float clipZ = dot(vec3(clip0.z, clip1.z, clip2.z), weights);
      const float clipW = dot(vec3(clip0.w, clip1.w, clip2.w), weights);
      resolvedDepth = (clipW > 0.0) ? clamp(clipZ / clipW, 0.0, 1.0) : 1.0;
      }
#endif

    const vec3 dx = visQuadDerivative(interp.q, interp.dqDx, float(pixel.x & 1));
    const vec3 dy = visQuadDerivative(interp.q, interp.dqDy, float(pixel.y & 1));

    const mat3   posMat  = mat3(v0.pos, v1.pos, v2.pos);
    const mat3   normMat = mat3(v0.normal, v1.normal, v2.normal);
    const mat3x2 uvMat   = mat3x2(v0.uv, v1.uv, v2.uv);

    worldPos          = posMat * weights;
    const vec3 dpdx   = posMat * dx;
    const vec3 dpdy   = posMat * dy;
    const vec3 normal = normMat * weights;
    const vec3 dndx   = normMat * dx;
    const vec3 dndy   = normMat * dy;

    vec2 motion = vec2(0.0);
    if(scene.motionVectors != 0u) {
      const vec3 dPrev = mat3(v0.dPrev, v1.dPrev, v2.dPrev) * weights;
      if(dot(dPrev, dPrev) > 0.0) {
        const vec4 clipPos    = clip0 * weights.x + clip1 * weights.y + clip2 * weights.z;
        const vec3 prevStatic = (scene.reprojectClip * clipPos).xyw;
        const vec3 prevDelta  = (scene.viewProjectPrev * vec4(dPrev, 0.0)).xyw;
        const float w0 = prevStatic.z;
        const float w1 = prevStatic.z + prevDelta.z;
        if(w0 > 0.0 && w1 > 0.0)
          motion = (prevDelta.xy * w0 - prevStatic.xy * prevDelta.z) / (w0 * w1) * 0.5;
        }
      }

    const Bucket b = bucket[bucketId];
    ivec2 texAniMapDirPeriod = b.texAniMapDirPeriod;
    vec2 texAnim = vec2(0.0);
    if(texAniMapDirPeriod.x != 0)
      texAnim.x = float(scene.tickCount32 % abs(texAniMapDirPeriod.x)) / float(texAniMapDirPeriod.x);
    if(texAniMapDirPeriod.y != 0)
      texAnim.y = float(scene.tickCount32 % abs(texAniMapDirPeriod.y)) / float(texAniMapDirPeriod.y);

    vec2 uv    = (uvMat * weights) + texAnim;
    vec2 duvdx = uvMat * dx;
    vec2 duvdy = uvMat * dy;
#if defined(MATERIAL_MAPS)
    uv    *= b.uvScale;
    duvdx *= b.uvScale;
    duvdy *= b.uvScale;
#endif

    nonuniformEXT uint texId = bucketId;
    const vec4 t = textureGrad(sampler2D(textureMain[texId], samplerMain), uv,
                               duvdx * scene.mipGradScale, duvdy * scene.mipGradScale);
    outDiffuse = vec4(t.rgb, 0.0);
    outNormal  = encodeNormal(normal);
    outMotion  = motion;

#if defined(MATERIAL_MAPS)
    outOrm = vec4(1.0, 1.0, 0.0, (b.flags & BK_MATERIAL_MAPS) != 0u ? 1.0 : 0.0);
    if((b.flags & BK_ORM) != 0u)
      outOrm.rgb = textureGrad(sampler2D(textureOrm[texId], samplerMain), uv,
                               duvdx * scene.mipGradScale, duvdy * scene.mipGradScale).rgb;
    if((b.flags & BK_NORMAL) != 0u) {
      const vec4 nm = textureGrad(sampler2D(textureNormal[texId], samplerMain), uv,
                                  duvdx * scene.mipGradScale, duvdy * scene.mipGradScale);
      const vec2 xy = nm.ag * 2.0 - 1.0;
      const vec3 tangentNormal = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy, xy))));
      outNormal = encodeNormal(mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, tangentNormal));
      }

    applyBodyWetness(dot(vec3(v0.wet, v1.wet, v2.wet), weights), (b.flags & BK_SSS) != 0u, outDiffuse.rgb, outOrm);
    if((scene.viewFlags & VF_SPECULAR_AA) != 0u && outOrm.a > 0.5) {
      const float nLen = max(length(normal), 1e-6);
      geoDnDx = dndx / nLen;
      geoDnDy = dndy / nLen;
      shadedNormal = decodeNormal(outNormal);
      applySpecAa = true;
      }

    if((b.extraFlags & BK2_SHEEN) != 0u && outOrm.a > 0.5 && (b.flags & BK_SSS) == 0u) {
      const float effSheen = b.sheen * (1.0 - outOrm.b);
      if(effSheen > 0.005) {
        outOrm.a     = clothEncodeSheen(effSheen);
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufClothBits) / 255.0;
        }
      }
#endif
    if((b.flags & BK_SSS) != 0u)
      outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufSkinBits) / 255.0;
    }

  // Uniform quad derivatives for SpecularAA before discarding inactive pixels (matches vis_resolve.frag).
  const vec3 dShadedDx = dFdx(shadedNormal);
  const vec3 dShadedDy = dFdy(shadedNormal);
  const bool sameCl    = (abs(dFdx(clusterTag)) < 0.5) && (abs(dFdy(clusterTag)) < 0.5);
  if(!pixelActive)
    discard;

#if defined(MATERIAL_MAPS)
  if(applySpecAa)
    outOrm.g = specularAaRoughness(outOrm.g,
                                   sameCl ? dShadedDx : geoDnDx,
                                   sameCl ? dShadedDy : geoDnDy,
                                   SpecularAaVariance, SpecularAaThreshold);

  // Smooth per-pixel shoreline/waterfall wetting (matches main_gbuffer.frag wetZone pass).
  if(scene.wetZoneCount > 0u) {
    float wet = 0.0;
    const uint nZones = min(scene.wetZoneCount, WET_ZONE_MAX);
    for(uint zi = 0u; zi < nZones; ++zi) {
      const vec4  z0   = scene.wetZone[zi * 2u + 0u];
      const vec4  z1   = scene.wetZone[zi * 2u + 1u];
      const vec3  d    = worldPos - z0.xyz;
      const float dr   = length(d.xz) - z0.w;
      const float dy   = abs(d.y) - z1.x;
      const float sd   = max(dr, dy);
      const float zWet = (1.0 - smoothstep(-z1.y * 0.25, z1.y, sd)) * z1.z;
      wet = max(wet, zWet);
      }
    if(wet > 0.005) {
      const vec3  wp   = worldPos * 0.0075;
      const float wN   = 0.5 + 0.5 * (sin(wp.x * 2.1 + cos(wp.z * 1.9 + wp.y * 1.3)) * 0.6 +
                                      sin(wp.z * 4.7 - wp.y * 3.1 + wp.x * 2.3) * 0.4);
      const float wEff = clamp(wet * (0.72 + 0.42 * wN), 0.0, 1.0);
      outDiffuse.rgb  *= mix(1.0, 0.54, wEff);
      const float baseRough = outOrm.a > 0.5 ? outOrm.g : 0.92;
      outOrm.g = mix(baseRough, 0.34, wEff);
      if(wEff > 0.06)
        outOrm.a = max(outOrm.a, 1.0);
      }
    }
#endif
  gl_FragDepth = resolvedDepth;
#if defined(HISTORY_OWNER)
  outHistoryOwner = 0u;
#endif
  }
