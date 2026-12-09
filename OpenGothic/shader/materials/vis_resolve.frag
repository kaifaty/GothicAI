#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : enable

#include "common.glsl"
#include "scene.glsl"

// Permutation capability flags (Nanite Phase 5.2 + 5.4 + 6.1):
//   - VIS_RESOLVE_LIGHT     (Bin 0): plain rigid objects & architectural landscape (no disp/tree/pom/antitile/proj/emissive/natural-landscape)
//   - VIS_RESOLVE_HEAVY     (Bin 1): complex objects & architectural landscape (disp/tree/pom/antitile/proj/emissive/foliage/crown/SSS; no natural-landscape)
//   - VIS_RESOLVE_LANDSCAPE (Bin 2): natural terrain landscape only (landscape_blend + grass_ground/track; no obj/disp/tree/pom/antitile/proj/motion)
//   - VIS_RESOLVE_FOLIAGE   (Bin 3): rigged tree wind, foliage translucency, crown, SSS & AlphaTest (no disp/pom/antitile/proj/emissive/natural-landscape)
//   - (none defined)        (fullscreen fallback when OPENGOTHIC_VIS_TILE_BINNING=0): all features enabled
#if !defined(VIS_RESOLVE_LIGHT) && !defined(VIS_RESOLVE_LANDSCAPE)
#define VIS_HAS_TREE_DEFORM 1
#endif
#if !defined(VIS_RESOLVE_LIGHT) && !defined(VIS_RESOLVE_LANDSCAPE) && !defined(VIS_RESOLVE_FOLIAGE)
#define VIS_HAS_OBJ_HEAVY 1
#define VIS_HAS_SURFACE_MAPS 1
#endif
#if !defined(VIS_RESOLVE_LIGHT) && !defined(VIS_RESOLVE_HEAVY) && !defined(VIS_RESOLVE_FOLIAGE)
#define VIS_HAS_LANDSCAPE_BLEND 1
#define VIS_HAS_GRASS 1
#endif
#if !defined(VIS_RESOLVE_LANDSCAPE)
#define VIS_HAS_OBJECTS 1
#endif

// Bindings for Deferred Visibility Buffer Material Resolve (Step 2.1, 5.2, 5.4).
// Works identically on Vulkan 64-bit SSBO VisBuffer (default) and Metal/fallback R32U attachment (-DVISBUF_ATT).
layout(binding = 0, std140) uniform           UboScene        { SceneDesc scene;              };
layout(binding = 1, std430) readonly  buffer  VisPayBuf       { uvec4     visPayload[];       };
#if defined(VIS_HAS_OBJECTS)
layout(binding = 2, std430) readonly  buffer  Mem             { uint      instanceMem[];      };
#endif
layout(binding = 3, std140) readonly  buffer  Bbo             { Bucket    bucket[];           };
#if defined(VIS_HAS_OBJECTS)
layout(binding = 4, std430) readonly  buffer  MemPrev         { uint      instanceMemPrev[];  };
#endif
layout(binding = 5, std430) readonly  buffer  PoolWordsBuf    { uint      clusterPageWords[]; };
layout(binding = 6)         uniform texture2D textureMain[];
layout(binding = 7)         uniform sampler   samplerMain;
#if defined(MATERIAL_MAPS)
layout(binding = 8)         uniform texture2D textureNormal[];
layout(binding = 9)         uniform texture2D textureOrm[];
#if defined(VIS_HAS_OBJ_HEAVY)
layout(binding = 13, std430) readonly buffer  VisDispPatchBuf { uvec2     visDispPatches[];   };
#endif
#endif
#if defined(VISBUF_ATT)
layout(binding = 10)        uniform usampler2D visIdTex;
layout(binding = 11, std430) readonly buffer   VisDepth32Buf   { uint      visDepth32[];       };
layout(binding = 12, std430) readonly buffer   VisSwId32Buf    { uint      visSwId32[];        };
#else
layout(binding = 10, std430) readonly buffer  VisBuf64Raw     { uvec2     visBuf64[];         };
#endif
#if defined(VIS_HAS_TREE_DEFORM)
layout(binding = 14, std430) readonly buffer  TreePoseMetaBuf { uvec4     treePoseMeta[];     };
layout(binding = 15, std430) readonly buffer  TreePoseBuf     { vec4      treePosesRaw[];     };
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

struct Vertex {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  uint color;
  };

#define MESH_TYPE 1
#define T_LANDSCAPE 0
#define T_OBJ 1
#define BINDLESS 1
#include "materials/cluster_page_decode.glsl"
#if defined(VIS_HAS_TREE_DEFORM)
#define VIS_TREE_HAS_POSE_BUFFERS 1
#include "materials/vis_tree_deform.glsl"
#include "materials/cluster_voxel_decode.glsl"
#include "lighting/crown_light.glsl"
#endif

#if defined(MATERIAL_MAPS)
#define GBUFFER 1
#include "materials/specular_aa.glsl"
uint bucketId;
#if defined(VIS_HAS_OBJ_HEAVY)
#define DISP_HAS_HEIGHT_SAMPLER 1
#define DISP_HEIGHT_SAMPLER samplerMain
#include "materials/vis_displacement.glsl"
#include "materials/window_glow.glsl"
#include "materials/hearth_fire.glsl"
#endif
#if defined(VIS_HAS_SURFACE_MAPS)
struct VisShInp {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  };
VisShInp shInp;
#include "materials/material_projection.glsl"
#include "materials/parallax.glsl"

void visProjectionPlanes(out Projection p, vec3 pos, vec3 rawNormal, vec3 dpdx, vec3 dpdy) {
  p.on      = false;
  p.fringe  = false;
  p.fOrmSet = false;
  p.fk      = 1.0;
  p.fTex    = 0u;
  p.on      = (bucket[bucketId].flags & BK_PROJECTION) != 0u;
  if(!p.on)
    return;
  const vec3 n = normalize(rawNormal);
  vec3 face = cross(dpdx, dpdy);
  face = dot(face, face) > 1e-20 ? normalize(face) : n;
  if(dot(face, n) < 0.0)
    face = -face;
  vec3 select = n;
  if(dot(face, n) < ProjectionLimitCos) {
    const vec3 side = n - face * dot(face, n);
    select = dot(side, side) > 1e-12 ? face * ProjectionLimitCos + normalize(side) * ProjectionLimitSin : face;
    }
  const vec3 a      = abs(select);
  const uint major  = (a.x >= a.y && a.x >= a.z) ? 0u : (a.y >= a.z ? 1u : 2u);
  const uint o1     = (major + 1u) % 3u;
  const uint o2     = (major + 2u) % 3u;
  const uint median = a[o1] >= a[o2] ? o1 : o2;
  vec2 w = clamp((vec2(a[major], a[median]) - ProjectionDiagonal) / (1.0 - ProjectionDiagonal), 0.0, 1.0);
  w = pow(w, vec2(ProjectionSharpness));
  const float r  = w.y / max(w.x + w.y, 1e-6);
  const float s0 = max(1.0 - r - ProjectionSkip, 0.0);
  const float s1 = max(r - ProjectionSkip, 0.0);
  p.w1 = s1 / (s0 + s1);
  p.n  = n;
  const float k     = bucket[bucketId].uvScale;
  const float frame = dot(n, cross(dpdx, dpdy)) < 0.0 ? -1.0 : 1.0;
  projectionPlane(p.uv0, p.dx0, p.dy0, p.t0, p.b0, major,  select, n, pos, dpdx, dpdy, k, frame);
  projectionPlane(p.uv1, p.dx1, p.dy1, p.t1, p.b1, median, select, n, pos, dpdx, dpdy, k, frame);
  projectionFringe(p);
  }
#elif defined(VIS_HAS_GRASS)
vec4 fringeTexture(uint map, uint id, vec2 uv, vec2 dx, vec2 dy) {
  nonuniformEXT uint fId = id;
  if(map == 0u)
    return textureGrad(sampler2D(textureMain[fId],   samplerMain), uv, dx, dy);
  if(map == 1u)
    return textureGrad(sampler2D(textureNormal[fId], samplerMain), uv, dx, dy);
  return textureGrad(sampler2D(textureOrm[fId], samplerMain), uv, dx, dy);
  }
#endif
#else
uint bucketId;
#endif

#if defined(VIS_HAS_OBJECTS)
Instance pullInstance(uint i) {
  i *= 16u;
  Instance ret;
  ret.mat[0][0]   = uintBitsToFloat(instanceMem[i + 0u]);
  ret.mat[0][1]   = uintBitsToFloat(instanceMem[i + 1u]);
  ret.mat[0][2]   = uintBitsToFloat(instanceMem[i + 2u]);
  ret.mat[1][0]   = uintBitsToFloat(instanceMem[i + 3u]);
  ret.mat[1][1]   = uintBitsToFloat(instanceMem[i + 4u]);
  ret.mat[1][2]   = uintBitsToFloat(instanceMem[i + 5u]);
  ret.mat[2][0]   = uintBitsToFloat(instanceMem[i + 6u]);
  ret.mat[2][1]   = uintBitsToFloat(instanceMem[i + 7u]);
  ret.mat[2][2]   = uintBitsToFloat(instanceMem[i + 8u]);
  ret.mat[3][0]   = uintBitsToFloat(instanceMem[i + 9u]);
  ret.mat[3][1]   = uintBitsToFloat(instanceMem[i + 10u]);
  ret.mat[3][2]   = uintBitsToFloat(instanceMem[i + 11u]);
  ret.fatness     = uintBitsToFloat(instanceMem[i + 12u]);
  ret.animPtr     = instanceMem[i + 13u];
  ret.deformPtr   = instanceMem[i + 14u];
  ret.deformCount = instanceMem[i + 15u];
  return ret;
  }

mat4x3 pullInstanceMatPrev(uint i) {
  i *= 16u;
  mat4x3 ret;
  ret[0][0] = uintBitsToFloat(instanceMemPrev[i + 0u]);
  ret[0][1] = uintBitsToFloat(instanceMemPrev[i + 1u]);
  ret[0][2] = uintBitsToFloat(instanceMemPrev[i + 2u]);
  ret[1][0] = uintBitsToFloat(instanceMemPrev[i + 3u]);
  ret[1][1] = uintBitsToFloat(instanceMemPrev[i + 4u]);
  ret[1][2] = uintBitsToFloat(instanceMemPrev[i + 5u]);
  ret[2][0] = uintBitsToFloat(instanceMemPrev[i + 6u]);
  ret[2][1] = uintBitsToFloat(instanceMemPrev[i + 7u]);
  ret[2][2] = uintBitsToFloat(instanceMemPrev[i + 8u]);
  ret[3][0] = uintBitsToFloat(instanceMemPrev[i + 9u]);
  ret[3][1] = uintBitsToFloat(instanceMemPrev[i + 10u]);
  ret[3][2] = uintBitsToFloat(instanceMemPrev[i + 11u]);
  return ret;
  }
#endif

struct VisInterp {
  vec3 q;
  vec3 dqDx;
  vec3 dqDy;
  };

float sum3(vec3 v) {
  return v.x + v.y + v.z;
  }

// Perspective-correct barycentrics and exact analytical screen-space derivatives
// (matches OpenGothic/shader/materials/tree_nanite_resolve.frag, zero quad-seam bleeding).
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

vec3 mappedNormal(vec3 normal, vec3 dpdx, vec3 dpdy, vec2 duvdx, vec2 duvdy, vec4 tex) {
  vec2 xy = tex.ag * 2.0 - 1.0; // DXT5nm: X in alpha, Y in green (linear).
  vec3 tangentNormal = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy, xy))));
  return mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, tangentNormal);
  }

#if defined(VIS_HAS_SURFACE_MAPS)
struct AntitileCell {
  vec2 uv;
  vec2 cs;
  vec2 duvdx, duvdy;
  };

vec3 antitileRandom(ivec2 cell) {
  uint seed = uint(cell.x) * 0x9E3779B9u ^ uint(cell.y) * 0x85EBCA6Bu;
  uint x = wangHash(seed);
  uint y = wangHash(seed);
  uint z = wangHash(seed);
  return vec3(x >> 8, y >> 8, z >> 8) * (1.0 / 16777216.0);
  }

AntitileCell antitileCell(ivec2 id, vec2 uv, vec2 duvdx, vec2 duvdy, float cellSize, bool rotate) {
  vec3 random = antitileRandom(id);
  float angle = rotate ? random.z * (2.0 * M_PI) : 0.0;
  float c = cos(angle), s = sin(angle);
  mat2 rotation = mat2(c, s, -s, c);
  vec2 centre = vec2(float(id.x) + 0.5 * float(id.y),
                     0.86602540378 * float(id.y)) * cellSize;
  AntitileCell cell;
  cell.uv    = rotation * (uv - centre) + centre + random.xy;
  cell.cs    = vec2(c, s);
  cell.duvdx = rotation * duvdx;
  cell.duvdy = rotation * duvdy;
  return cell;
  }

vec2 antitileSlope(uint tId, AntitileCell cell) {
  nonuniformEXT uint texId = tId;
  vec4 nm = textureGrad(sampler2D(textureNormal[texId], samplerMain), cell.uv,
                        cell.duvdx * scene.mipGradScale, cell.duvdy * scene.mipGradScale);
  vec2 xy = nm.ag * 2.0 - 1.0;
  float z = sqrt(max(0.0, 1.0 - dot(xy, xy)));
  vec2 rotated = vec2(cell.cs.x * xy.x + cell.cs.y * xy.y,
                      -cell.cs.y * xy.x + cell.cs.x * xy.y);
  return rotated / max(z, 1e-3);
  }

vec3 antitileOrm(uint tId, AntitileCell cell) {
  nonuniformEXT uint texId = tId;
  return textureGrad(sampler2D(textureOrm[texId], samplerMain), cell.uv,
                     cell.duvdx * scene.mipGradScale, cell.duvdy * scene.mipGradScale).rgb;
  }
#endif

#if defined(VIS_HAS_OBJ_HEAVY)
float emberBreath(vec3 pos) {
  const float t = float(scene.tickCount32 % 62832u) * 0.001;
  const float a = sin(pos.x * 0.23 + t * 1.1) * sin(pos.z * 0.19 - t * 0.7);
  const float b = sin((pos.x - pos.z) * 0.11 + pos.y * 0.3 + t * 1.9);
  return 0.775 + 0.225 * (0.6 * a + 0.4 * b);
  }
#endif

#if defined(VIS_HAS_GRASS)
#define L_GrassBorder 17u
#include "grass/grass_ground.glsl"
#include "grass/grass_track.glsl"
#endif
#endif

#if defined(VIS_HAS_LANDSCAPE_BLEND)
#define VIS_RESOLVE 1
#define L_LandscapeSeam 16u
#include "materials/landscape_blend.glsl"
#endif

#if !(defined(MATERIAL_MAPS) && defined(VIS_HAS_OBJ_HEAVY))
const uint VIS_ID_DISPLACED_BIT = 0x80000000u;
#endif

void main() {
  const ivec2 pixel = ivec2(gl_FragCoord.xy);
  const bool inBounds = pixel.x >= 0 && pixel.y >= 0 &&
                        uint(pixel.x) < push.screenW && uint(pixel.y) < push.screenH;

  uint visId = 0u;
#if defined(VISBUF_ATT)
  uint swDepthKey = 0u;
  if(inBounds) {
    if((push.swEnabled & 1u) != 0u) {
      const uint pixIdx = uint(pixel.y) * push.screenW + uint(pixel.x);
      swDepthKey = visDepth32[pixIdx];
      if(swDepthKey != 0u) {
        visId = visSwId32[pixIdx];
        if(visId == 0u)
          swDepthKey = 0u;
        }
      }
    if(swDepthKey == 0u)
      visId = texelFetch(visIdTex, pixel, 0).r;
    }
  const bool visValid = inBounds && (visId != 0u);
  float resolvedDepth = (swDepthKey != 0u) ? uintBitsToFloat(0xFFFFFFFFu - swDepthKey) : 1.0;
#else
  uint depthKey = 0u;
  if(inBounds) {
    const uvec2 v64 = visBuf64[uint(pixel.y) * push.screenW + uint(pixel.x)];
    visId    = v64.x;
    depthKey = v64.y;
    }
  const bool visValid = inBounds && (depthKey != 0u) && (visId != 0u);
  gl_FragDepth = visValid ? uintBitsToFloat(0xFFFFFFFFu - depthKey) : 1.0;
#endif

  vec3 shadedNormal = vec3(0.0);
  vec3 geoDnDx      = vec3(0.0);
  vec3 geoDnDy      = vec3(0.0);
  float clusterTag  = 0.0;
#if defined(MATERIAL_MAPS)
  bool applySpecAa  = false;
#endif
  bool pixelActive  = false;
  uint clusterLevel = 0u;

#if defined(VIS_HAS_GRASS) && defined(MATERIAL_MAPS)
  bool       lsPostActive = false;
  bool       lsProbePaint = false;
  uint       lsBFlags     = 0u;
  float      lsSward      = -1.0;
  float      lsGrassStrip = 0.0;
  GrassLayer lsGrassLayer;
  vec3       lsPos        = vec3(0.0);
  vec3       lsNormal     = vec3(0.0);
  vec3       lsDpdx       = vec3(0.0);
  vec3       lsDpdy       = vec3(0.0);
  vec2       lsUv         = vec2(0.0);
  vec2       lsDuvdx      = vec2(0.0);
  vec2       lsDuvdy      = vec2(0.0);
#endif

  outDiffuse = vec4(0.0);
  outNormal  = 0u;
  outMotion  = vec2(0.0);
#if defined(MATERIAL_MAPS)
  outOrm     = vec4(1.0, 1.0, 0.0, 0.0);
#endif

  if(visValid) {
  const bool frontFacing = ((visId >> 6u) & 1u) != 0u;
  const bool isVoxel     = (visId & 0x40000000u) != 0u;
#if defined(MATERIAL_MAPS) && defined(VIS_HAS_OBJ_HEAVY)
  const bool isDisplaced = (visId & VIS_ID_DISPLACED_BIT) != 0u;
  uint visClusterIdx     = 0u;
  uint primId            = 0u;
  uint dispE01           = 1u;
  uint dispE12           = 1u;
  uint dispE20           = 1u;
  uint dispMicroId       = 0u;
  if(isDisplaced) {
    const uint  patchIdx = ((visId & 0x7FFFFFFFu) >> 7u) - 1u;
    const uvec2 patchRec = visDispPatches[patchIdx];
    visClusterIdx        = patchRec.x;
    primId               = patchRec.y & 0x3Fu;
    dispE01              = ((patchRec.y >> 6u) & 7u) + 1u;
    dispE12              = ((patchRec.y >> 9u) & 7u) + 1u;
    dispE20              = ((patchRec.y >> 12u) & 7u) + 1u;
    dispMicroId          = visId & 0x3Fu;
    } else {
    visClusterIdx        = ((visId & 0x3FFFFFFFu) >> 7u) - 1u;
    primId               = visId & 0x3Fu;
    }
#else
  const bool isDisplaced   = (visId & VIS_ID_DISPLACED_BIT) != 0u;
  const uint visClusterIdx = isDisplaced ? 0u : (((visId & 0x3FFFFFFFu) >> 7u) - 1u);
  const uint primId        = visId & 0x3Fu;
#endif

  const uvec4 cl = isDisplaced ? uvec4(0u) : visPayload[visClusterIdx];
#if defined(VIS_RESOLVE_LANDSCAPE) || defined(VIS_RESOLVE_LIGHT) || defined(VIS_RESOLVE_HEAVY) || defined(VIS_RESOLVE_FOLIAGE)
  bool isNaturalLandscape = false;
  if(!isDisplaced && !isVoxel && cl.x == 0xFFFFFFFFu) {
    const Bucket bChk = bucket[cl.z];
    isNaturalLandscape = ((bChk.flags & (BK_GRASS | BK_GROUND | BK_VERGE | BK_TRACK)) != 0u) ||
                         (bChk.landscapeMeta != 0u &&
                          (scene.viewFlags2 & (VF2_LANDSCAPE_BLEND | VF2_LANDSCAPE_CLIFF)) != 0u);
    }
#endif
#if defined(VIS_RESOLVE_LANDSCAPE)
  pixelActive = !isVoxel && isNaturalLandscape;
#elif defined(VIS_RESOLVE_LIGHT)
  pixelActive = !isDisplaced && !isVoxel && !isNaturalLandscape;
#elif defined(VIS_RESOLVE_FOLIAGE)
  pixelActive = !isDisplaced && !isNaturalLandscape;
#elif defined(VIS_RESOLVE_HEAVY)
  pixelActive = isDisplaced || !isNaturalLandscape;
#else
  pixelActive = true;
#endif

  if(pixelActive) {
  clusterTag                = float((visClusterIdx & 0xFFFFu) + 1u);
  const uvec4 clAct         = isDisplaced ? visPayload[visClusterIdx] : cl;
  const uint instanceId     = clAct.x;
  const uint pagedMeshletId = clAct.y;
  bucketId                  = clAct.z;
  clusterLevel              = (clAct.w & 0xFFu); // non-zero only when OPENGOTHIC_CLUSTER_LOD=levels

#if defined(VIS_HAS_TREE_DEFORM)
  if(isVoxel) {
    const uint rigPoseRef = (clAct.w >> 8u);
    mat4x3 instMat     = mat4x3(1.0);
    mat4x3 prevInstMat = mat4x3(1.0);
    const bool hasInst = (instanceId != 0xFFFFFFFFu);
    if(hasInst) {
      Instance obj = pullInstance(instanceId);
      if((bucket[bucketId].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
        applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
      instMat = obj.mat;
      if(scene.motionVectors != 0u) {
        prevInstMat = pullInstanceMatPrev(instanceId);
        if((bucket[bucketId].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
          applyWorldWind(prevInstMat, obj.deformPtr, obj.deformCount, scene.worldWindPrev);
        }
      }
    const VoxelClusterHeader vHdr = pagedPullVoxelCluster(pagedMeshletId);
    const VoxelBrick         vBrk = pagedPullVoxelBrick(vHdr, min(primId, max(vHdr.brickCount, 1u) - 1u));
    const mat4x3 curWMat      = voxelComposeWorldMat(instMat, hasInst, rigPoseRef, vBrk.boneId, false);
    const vec3   localCorner  = vHdr.originCm + vBrk.offsetVox * vHdr.voxelSizeCm;
    const vec3   brickOriginW = curWMat * vec4(localCorner, 1.0);
    const mat3   basis        = mat3(curWMat[0] * vHdr.voxelSizeCm,
                                     curWMat[1] * vHdr.voxelSizeCm,
                                     curWMat[2] * vHdr.voxelSizeCm);
    const float  det          = determinant(basis);
    const mat3   invBasis     = (abs(det) > 1e-18) ? inverse(basis) : mat3(1.0);

    const vec2 ndc = (gl_FragCoord.xy / vec2(float(push.screenW), float(push.screenH))) * 2.0 - 1.0;
#if defined(VISBUF_ATT)
    const float zPix = resolvedDepth;
#else
    const float zPix = gl_FragDepth;
#endif
    const vec4  hitW4   = scene.viewProjectInv * vec4(ndc, zPix, 1.0);
    const vec3  hitW    = hitW4.xyz / hitW4.w;
    const vec4  farW4   = scene.viewProjectInv * vec4(ndc, 1.0, 1.0);
    const vec3  rayDirW = (farW4.xyz / farW4.w) - hitW;
    const vec3  rayDirB = invBasis * rayDirW;
    const float rdLen   = length(rayDirB);
    const vec3  nudgeB  = (rdLen > 1e-6) ? (rayDirB / rdLen) * 0.02 : vec3(0.0);
    const vec3  pBrick  = clamp(invBasis * (hitW - brickOriginW) + nudgeB, vec3(0.0), vec3(3.9999));
    const ivec3 cell    = ivec3(floor(pBrick));
    const uint  vIdx    = uint(cell.x) | (uint(cell.y) << 2u) | (uint(cell.z) << 4u);

    vec3  localNrm;
    vec3  albedoSrgb;
    float openness;
    pagedPullVoxelAttr(vHdr, vBrk, vIdx, localNrm, albedoSrgb, openness);

    const vec3 worldNormal = normalize(mat3(curWMat) * localNrm);
    outDiffuse.rgb = albedoSrgb;
    outDiffuse.a   = 0.0;
    outNormal      = encodeNormal(worldNormal);

    vec2 vMotion = vec2(0.0);
    if(scene.motionVectors != 0u && hasInst) {
      const mat4x3 prevWMat   = voxelComposeWorldMat(prevInstMat, true, rigPoseRef, vBrk.boneId, true);
      const vec3   localHitCm = localCorner + pBrick * vHdr.voxelSizeCm;
      const vec3   prevHitW   = prevWMat * vec4(localHitCm, 1.0);
      const vec4   curClip    = scene.viewProject * vec4(hitW, 1.0);
      const vec4   prevStatic = scene.reprojectClip * curClip;
      const vec4   prevDelta  = scene.viewProjectPrev * vec4(prevHitW - hitW, 0.0);
      const float  w0 = prevStatic.w;
      const float  w1 = prevStatic.w + prevDelta.w;
      if(w0 > 0.0 && w1 > 0.0)
        vMotion = (prevDelta.xy * w0 - prevStatic.xy * prevDelta.w) / (w0 * w1) * 0.5;
      }
    outMotion = vMotion;

#if defined(MATERIAL_MAPS)
    const uint bFlagsV = bucket[bucketId].flags;
    outOrm = vec4(1.0, vBrk.roughnessToksvig, 0.0, (bFlagsV & BK_MATERIAL_MAPS) != 0u ? 1.0 : 0.0);
    if((bFlagsV & BK_FOLIAGE) != 0u) {
      const uint  fBits   = bucket[bucketId].foliage;
      const bool  autoFol = (fBits >> 24u) == FoliageAnchorAuto;
      const float through = (!autoFol || (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) ? foliageTranslucency(fBits) : 0.0;
      if(through > 0.0) {
        outOrm.b     = through;
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
        }
      }
    if((bFlagsV & BK_CROWN) != 0u) {
      if((scene.viewFlags & VF_CROWN_MASK) != 0u) {
        outDiffuse.rgb = crownMask(openness, outOrm.b);
        } else if(outOrm.a > 0.5) {
        outOrm.a     = gbufCrownShadeCode(crownShade(openness));
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufCrownBit) / 255.0;
        }
      }
#else
    if((bucket[bucketId].flags & BK_FOLIAGE) != 0u && (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) {
      if(foliageTranslucency(bucket[bucketId].foliage) > 0.0)
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
      }
#endif
    } else {
#endif
  const uvec3 tri = pagedProcessPrimitive(pagedMeshletId, primId);
#if !defined(VIS_HAS_TREE_DEFORM)
  Vertex v0 = pagedPullVertex(pagedMeshletId, tri.x);
  Vertex v1 = pagedPullVertex(pagedMeshletId, tri.y);
  Vertex v2 = pagedPullVertex(pagedMeshletId, tri.z);
#elif defined(MATERIAL_MAPS) && defined(VIS_HAS_OBJ_HEAVY)
  const uint rigPoseRef = (clAct.w >> 8u);
  uint sk0 = 0xFFFFFFFFu, sk1 = 0xFFFFFFFFu, sk2 = 0xFFFFFFFFu;
  const Bucket bMeta = bucket[bucketId];
  const Bucket bDispMeta = bMeta;
  const bool isClusterDisp = !isDisplaced && ((push.swEnabled & 2u) != 0u) &&
                             ((bDispMeta.extraFlags & BK2_DISPLACEMENT) != 0u) &&
                             (bDispMeta.dispScaleCm > 0.0);
  bool dispClusterOffset = false;
  vec3 sn0Local, sn1Local, sn2Local;
  Vertex v0 = pagedPullVertexAll(pagedMeshletId, tri.x, sn0Local, sk0);
  Vertex v1 = pagedPullVertexAll(pagedMeshletId, tri.y, sn1Local, sk1);
  Vertex v2 = pagedPullVertexAll(pagedMeshletId, tri.z, sn2Local, sk2);
#else
  const uint rigPoseRef = (clAct.w >> 8u);
  uint sk0 = 0xFFFFFFFFu, sk1 = 0xFFFFFFFFu, sk2 = 0xFFFFFFFFu;
  const Bucket bMeta = bucket[bucketId];
  Vertex v0 = pagedPullVertexSkinned(pagedMeshletId, tri.x, sk0);
  Vertex v1 = pagedPullVertexSkinned(pagedMeshletId, tri.y, sk1);
  Vertex v2 = pagedPullVertexSkinned(pagedMeshletId, tri.z, sk2);
#endif

#if defined(VIS_HAS_OBJECTS)
  mat4x3 mat = mat4x3(1.0);
  mat4x3 prevMat = mat4x3(1.0);
  float fatness = 0.0;
  const bool hasInst = (instanceId != 0xFFFFFFFFu);
  if(hasInst) {
    Instance obj = pullInstance(instanceId);
    applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    mat = obj.mat;
    fatness = obj.fatness;
    if(scene.motionVectors != 0u) {
      prevMat = pullInstanceMatPrev(instanceId);
      applyWorldWind(prevMat, obj.deformPtr, obj.deformCount, scene.worldWindPrev);
      }
    }
#else
  const bool hasInst = false;
#endif

#if defined(VIS_HAS_TREE_DEFORM)
  const vec3 restPos0 = v0.pos;
  const vec3 restPos1 = v1.pos;
  const vec3 restPos2 = v2.pos;
  const vec3 restNrm0 = v0.normal;
  const vec3 restNrm1 = v1.normal;
  const vec3 restNrm2 = v2.normal;

  if(hasInst) {
    visDeformTreeVertex(v0.pos, v0.normal, v0.color, sk0, bMeta, mat, rigPoseRef, false);
    visDeformTreeVertex(v1.pos, v1.normal, v1.color, sk1, bMeta, mat, rigPoseRef, false);
    visDeformTreeVertex(v2.pos, v2.normal, v2.color, sk2, bMeta, mat, rigPoseRef, false);
    }
#endif

#if defined(VIS_HAS_OBJECTS)
  vec3 n0 = hasInst ? (mat * vec4(v0.normal, 0.0)) : v0.normal;
  vec3 n1 = hasInst ? (mat * vec4(v1.normal, 0.0)) : v1.normal;
  vec3 n2 = hasInst ? (mat * vec4(v2.normal, 0.0)) : v2.normal;

  vec3 p0 = hasInst ? (mat * vec4(v0.pos, 1.0) + n0 * fatness) : v0.pos;
  vec3 p1 = hasInst ? (mat * vec4(v1.pos, 1.0) + n1 * fatness) : v1.pos;
  vec3 p2 = hasInst ? (mat * vec4(v2.pos, 1.0) + n2 * fatness) : v2.pos;
#else
  vec3 n0 = v0.normal;
  vec3 n1 = v1.normal;
  vec3 n2 = v2.normal;
  vec3 p0 = v0.pos;
  vec3 p1 = v1.pos;
  vec3 p2 = v2.pos;
#endif

#if defined(VIS_HAS_TREE_DEFORM)
  if(hasInst && (bMeta.flags & BK_CROWN) != 0u) {
    float open0 = unpackUnorm4x8(v0.color).a;
    float open1 = unpackUnorm4x8(v1.color).a;
    float open2 = unpackUnorm4x8(v2.color).a;
    n0 = n0 * inversesqrt(max(dot(n0, n0), 1e-12));
    n1 = n1 * inversesqrt(max(dot(n1, n1), 1e-12));
    n2 = n2 * inversesqrt(max(dot(n2, n2), 1e-12));
    if((bMeta.flags & BK_FOLIAGE) != 0u && (bMeta.foliage >> 24u) == FoliageAnchorField) {
      const vec3  at = foliageFrontAt(mat[3].z, scene.foliageFront.xy, scene.foliageFrontK, scene.foliageWind, scene.foliageSwing);
      const float l  = foliageFieldLight(bMeta.foliage, mat[3], at.x, scene.foliageWind, scene.foliagePhase);
      const vec3  tilt = vec3(scene.foliageWind.x, 0.0, scene.foliageWind.y) * (FoliageFieldNormalTan * l);
      n0 = normalize(n0 - tilt);
      n1 = normalize(n1 - tilt);
      n2 = normalize(n2 - tilt);
      open0 = min(open0 + FoliageFieldSheen * l, 1.0);
      open1 = min(open1 + FoliageFieldSheen * l, 1.0);
      open2 = min(open2 + FoliageFieldSheen * l, 1.0);
      }
    n0 *= (0.5 + 0.5 * open0);
    n1 *= (0.5 + 0.5 * open1);
    n2 *= (0.5 + 0.5 * open2);
    }
#endif

  vec2 uv0 = v0.uv;
  vec2 uv1 = v1.uv;
  vec2 uv2 = v2.uv;

#if defined(VIS_HAS_OBJECTS)
  vec3 d0Prev = vec3(0.0);
  vec3 d1Prev = vec3(0.0);
  vec3 d2Prev = vec3(0.0);
  if(scene.motionVectors != 0u && hasInst) {
#if !defined(VIS_HAS_TREE_DEFORM)
    d0Prev = (prevMat - mat) * vec4(v0.pos, 1.0);
    d1Prev = (prevMat - mat) * vec4(v1.pos, 1.0);
    d2Prev = (prevMat - mat) * vec4(v2.pos, 1.0);
#else
    vec3 prevL0 = restPos0, prevN0 = restNrm0;
    vec3 prevL1 = restPos1, prevN1 = restNrm1;
    vec3 prevL2 = restPos2, prevN2 = restNrm2;
    visDeformTreeVertex(prevL0, prevN0, v0.color, sk0, bMeta, mat, rigPoseRef, true);
    visDeformTreeVertex(prevL1, prevN1, v1.color, sk1, bMeta, mat, rigPoseRef, true);
    visDeformTreeVertex(prevL2, prevN2, v2.color, sk2, bMeta, mat, rigPoseRef, true);
    d0Prev = (prevMat - mat) * vec4(prevL0, 1.0) + mat * vec4(prevL0 - v0.pos, 0.0);
    d1Prev = (prevMat - mat) * vec4(prevL1, 1.0) + mat * vec4(prevL1 - v1.pos, 0.0);
    d2Prev = (prevMat - mat) * vec4(prevL2, 1.0) + mat * vec4(prevL2 - v2.pos, 0.0);
#endif
    }
#endif

#if defined(MATERIAL_MAPS) && defined(VIS_HAS_OBJ_HEAVY)
  if(isDisplaced) {
    const uint N = max(dispE01, max(dispE12, dispE20));
    const vec3 sn0 = hasInst ? normalize(mat * vec4(sn0Local, 0.0)) : sn0Local;
    const vec3 sn1 = hasInst ? normalize(mat * vec4(sn1Local, 0.0)) : sn1Local;
    const vec3 sn2 = hasInst ? normalize(mat * vec4(sn2Local, 0.0)) : sn2Local;
    const uvec3 mt = dispMicroTriVerts(dispMicroId, N);
    const Bucket bDisp = bucket[bucketId];
    const vec2 dAnim = dispTexAnim(bDisp, scene.tickCount32);
    const float screenH = float(push.screenH);

    vec3 mp[3], mn[3], msn[3];
    vec2 muv[3];
    for(uint c = 0u; c < 3u; ++c) {
      const uint vIdx = (c == 0u) ? mt.x : ((c == 1u) ? mt.y : mt.z);
      const uvec2 ij  = dispVertToGrid(vIdx, N);
      dispEvalGridAttr(ij, N, dispE01, dispE12, dispE20,
                       p0, p1, p2, n0, n1, n2, sn0, sn1, sn2, uv0, uv1, uv2,
                       mp[c], mn[c], msn[c], muv[c]);
      const float offCm = dispSampleOffsetCm(mp[c], muv[c], dAnim, bucketId, bDisp, screenH);
      mp[c] += msn[c] * offCm;
      }
    if(scene.motionVectors != 0u && hasInst) {
      vec3 dummyN, dummySn;
      vec2 dummyUv;
      for(uint c = 0u; c < 3u; ++c) {
        const uint vIdx = (c == 0u) ? mt.x : ((c == 1u) ? mt.y : mt.z);
        const uvec2 ij  = dispVertToGrid(vIdx, N);
        vec3 md;
        dispEvalGridAttr(ij, N, dispE01, dispE12, dispE20,
                         d0Prev, d1Prev, d2Prev, n0, n1, n2, sn0, sn1, sn2, uv0, uv1, uv2,
                         md, dummyN, dummySn, dummyUv);
        if(c == 0u) d0Prev = md; else if(c == 1u) d1Prev = md; else d2Prev = md;
        }
      }
    p0  = mp[0];  p1  = mp[1];  p2  = mp[2];
    n0  = mn[0];  n1  = mn[1];  n2  = mn[2];
    uv0 = muv[0]; uv1 = muv[1]; uv2 = muv[2];
    } else if(isClusterDisp) {
    const vec3 sn0 = hasInst ? normalize(mat * vec4(sn0Local, 0.0)) : sn0Local;
    const vec3 sn1 = hasInst ? normalize(mat * vec4(sn1Local, 0.0)) : sn1Local;
    const vec3 sn2 = hasInst ? normalize(mat * vec4(sn2Local, 0.0)) : sn2Local;
    const vec2 dAnim = dispTexAnim(bDispMeta, scene.tickCount32);
    const float screenH = float(push.screenH);
    const float o0 = dispSampleOffsetCm(p0, uv0, dAnim, bucketId, bDispMeta, screenH);
    const float o1 = dispSampleOffsetCm(p1, uv1, dAnim, bucketId, bDispMeta, screenH);
    const float o2 = dispSampleOffsetCm(p2, uv2, dAnim, bucketId, bDispMeta, screenH);
    p0 += sn0 * o0;
    p1 += sn1 * o1;
    p2 += sn2 * o2;
    dispClusterOffset = (o0 != 0.0 || o1 != 0.0 || o2 != 0.0);
    }
#endif

  const vec4 clip0 = scene.viewProject * vec4(p0, 1.0);
  const vec4 clip1 = scene.viewProject * vec4(p1, 1.0);
  const vec4 clip2 = scene.viewProject * vec4(p2, 1.0);

  const vec2 viewport = vec2(float(push.screenW), float(push.screenH));
  const VisInterp interp = visInterpolation(clip0, clip1, clip2, gl_FragCoord.xy, viewport);
  const float qSum = sum3(interp.q);
  const vec3 weights = (qSum == 0.0) ? vec3(1.0, 0.0, 0.0) : (interp.q / qSum);
#if defined(VISBUF_ATT)
  if(swDepthKey == 0u) {
    const float clipZ = dot(vec3(clip0.z, clip1.z, clip2.z), weights);
    const float clipW = dot(vec3(clip0.w, clip1.w, clip2.w), weights);
    resolvedDepth = (clipW > 0.0) ? clamp(clipZ / clipW, 0.0, 1.0) : 1.0;
    }
#endif

  const vec3 dx = visQuadDerivative(interp.q, interp.dqDx, float(pixel.x & 1));
  const vec3 dy = visQuadDerivative(interp.q, interp.dqDy, float(pixel.y & 1));

  const mat3 posMat  = mat3(p0, p1, p2);
  const mat3 normMat = mat3(n0, n1, n2);
  const mat3x2 uvMat = mat3x2(uv0, uv1, uv2);

  const vec3 pos    = posMat * weights;
  const vec3 dpdx   = posMat * dx;
  const vec3 dpdy   = posMat * dy;
  vec3       normal = normMat * weights;
  const vec3 dndx   = normMat * dx;
  const vec3 dndy   = normMat * dy;
  if(frontFacing && (bucket[bucketId].flags & BK_TWO_SIDED_FLIP) != 0u)
    normal = -normal;

  vec2 motion = vec2(0.0);
#if defined(VIS_HAS_OBJECTS)
  if(scene.motionVectors != 0u && hasInst) {
    const vec3 prevStatic = mat3((scene.reprojectClip * clip0).xyw,
                                 (scene.reprojectClip * clip1).xyw,
                                 (scene.reprojectClip * clip2).xyw) * weights;
    const vec3 prevDelta  = mat3((scene.viewProjectPrev * vec4(d0Prev, 0.0)).xyw,
                                 (scene.viewProjectPrev * vec4(d1Prev, 0.0)).xyw,
                                 (scene.viewProjectPrev * vec4(d2Prev, 0.0)).xyw) * weights;
    const float w0 = prevStatic.z;
    const float w1 = prevStatic.z + prevDelta.z;
    if(w0 > 0.0 && w1 > 0.0)
      motion = (prevDelta.xy * w0 - prevStatic.xy * prevDelta.z) / (w0 * w1) * 0.5;
    }
#endif

  // Animated UVs + uvScale (exact match with main_frag_sampling.glsl).
  ivec2 texAniMapDirPeriod = bucket[bucketId].texAniMapDirPeriod;
  vec2 texAnim = vec2(0.0);
  if(texAniMapDirPeriod.x != 0)
    texAnim.x = float(scene.tickCount32 % abs(texAniMapDirPeriod.x)) / float(texAniMapDirPeriod.x);
  if(texAniMapDirPeriod.y != 0)
    texAnim.y = float(scene.tickCount32 % abs(texAniMapDirPeriod.y)) / float(texAniMapDirPeriod.y);

  const vec2 rawUv = (uvMat * weights) + texAnim;
  vec2 uv    = rawUv;
  vec2 duvdx = uvMat * dx;
  vec2 duvdy = uvMat * dy;
#if defined(MATERIAL_MAPS)
#if defined(VIS_HAS_SURFACE_MAPS)
  shInp = VisShInp(pos, normal, rawUv);
#endif
  const float uvScale = bucket[bucketId].uvScale;
  uv    *= uvScale;
  duvdx *= uvScale;
  duvdy *= uvScale;
#endif

  nonuniformEXT uint diffuseTexId = bucketId;
  if(bucket[bucketId].frameCount != 0)
    diffuseTexId = bucket[bucketId].diffuseFrames +
                   (scene.tickCount32 / bucket[bucketId].frameDuration) % bucket[bucketId].frameCount;

  const bool isLandscape = !hasInst;
  const vec3 flatCross   = isLandscape ? cross(dpdx, dpdy) : vec3(0.0);
  const bool flatBit     = isLandscape && dot(flatCross, flatCross) > 1e-20 &&
                           (dot(normalize(flatCross), scene.sunDir) <= 0.01);

#if defined(MATERIAL_MAPS) && defined(VIS_HAS_GRASS)
  const uint bFlagsLs = bucket[bucketId].flags;
  GrassLayer grassLayer;
  float sward = -1.0, grassStrip = 0.0;
  const uint extraHints = BK_HAIR | BK_STRAND | BK_EYE | BK_FOLIAGE | BK_CROWN | BK_PROJECTION;
  const bool probePaint = isLandscape &&
                          (scene.viewFlags & GrassPartGroundPaint) != 0u &&
                          (bFlagsLs & (BK_GROUND | BK_VERGE)) != 0u &&
                          (bFlagsLs & extraHints) == 0u &&
                          bucket[bucketId].emissive <= 0.0;
  if(probePaint)
    sward = grassOwnLayers(bucket[bucketId], pos, normal, dpdx, dpdy, grassLayer, grassStrip);
  const bool skipPaint = probePaint && sward >= 0.0 && grassLayer.share == 1.0;
#else
  const bool skipPaint = false;
#endif

#if defined(MATERIAL_MAPS) && defined(VIS_HAS_SURFACE_MAPS)
  const uint bFlags = bucket[bucketId].flags;

  const bool isAntitile = (bFlags & (BK_MATERIAL_MAPS | BK_ANTITILE)) == (BK_MATERIAL_MAPS | BK_ANTITILE);
  Projection proj;
  if(!skipPaint)
    visProjectionPlanes(proj, pos, normal, dpdx, dpdy);
  else
    proj.on = false;
  float pomHeight = 1.0;
  if(!skipPaint && (scene.viewFlags2 & VF2_PARALLAX) != 0u &&
     (bFlags & (BK_PARALLAX | BK_ORM)) == (BK_PARALLAX | BK_ORM) &&
     !isAntitile && !proj.on) {
    const float pomScale = bucket[bucketId].parallaxScale * scene.pomParams.x;
    const bool  useAo    = (bFlags & BK_PARALLAX_AO) != 0u;
#if defined(VIS_HAS_OBJ_HEAVY)
    const bool  hasDispHandoff = ((push.swEnabled & 2u) != 0u) &&
                                 ((bucket[bucketId].extraFlags & BK2_DISPLACEMENT) != 0u) &&
                                 (bucket[bucketId].dispScaleCm > 0.0);
    if(hasDispHandoff) {
      const float camDist      = length(scene.camPos - pos);
      const float dispW        = dispFadeWeight(camDist, bucket[bucketId].dispFadePacked);
      const float pomRamp      = clamp(1.0 - dispW, 0.0, 1.0);
      const float fadeEndCm    = float((bucket[bucketId].dispFadePacked >> 16u) & 0xFFFFu);
      const float pomFadeStart = fadeEndCm * 0.75;
      const float pomFadeEnd   = fadeEndCm * 1.25;
      const float pomOuter     = 1.0 - smoothstep(pomFadeStart, pomFadeEnd, camDist);
      const float pomBlend     = pomRamp * pomOuter;
      if(pomBlend > 0.001) {
        uv = parallaxDisplaceUvRange(diffuseTexId, uv, duvdx, duvdy, pos, normal,
                                     dpdx, dpdy, pomScale * pomRamp, useAo,
                                     pomFadeStart, pomFadeEnd, pomHeight);
        pomHeight = mix(1.0, pomHeight, pomBlend);
        }
      } else {
      uv = parallaxDisplaceUv(diffuseTexId, uv, duvdx, duvdy, pos, normal,
                              dpdx, dpdy, pomScale, useAo, pomHeight);
      }
#else
    uv = parallaxDisplaceUv(diffuseTexId, uv, duvdx, duvdy, pos, normal,
                            dpdx, dpdy, pomScale, useAo, pomHeight);
#endif
    }

  vec4 t = vec4(0.0);
  AntitileCell atA, atB, atC;
  vec3 atWeights = vec3(1.0, 0.0, 0.0);
  if(skipPaint) {
    t = vec4(0.0, 0.0, 0.0, 1.0);
    } else if(isAntitile) {
    const float cellSize = bucket[bucketId].antitileCell;
    vec2 grid = uv / cellSize;
    vec2 skew = vec2(grid.x - grid.y * 0.57735026919, grid.y * 1.15470053838);
    ivec2 base = ivec2(floor(skew));
    vec2 f = fract(skew);
    ivec2 ia, ib, ic;
    if(f.x + f.y < 1.0) {
      ia = base; ib = base + ivec2(1, 0); ic = base + ivec2(0, 1);
      atWeights = vec3(1.0 - f.x - f.y, f.x, f.y);
      } else {
      ia = base + ivec2(1, 1); ib = base + ivec2(0, 1); ic = base + ivec2(1, 0);
      atWeights = vec3(f.x + f.y - 1.0, 1.0 - f.x, 1.0 - f.y);
      }
    const bool rotate = (bFlags & BK_ANTITILE_ROTATE) != 0u;
    atA = antitileCell(ia, uv, duvdx, duvdy, cellSize, rotate);
    atB = antitileCell(ib, uv, duvdx, duvdy, cellSize, rotate);
    atC = antitileCell(ic, uv, duvdx, duvdy, cellSize, rotate);
    vec4 sa = textureGrad(sampler2D(textureMain[diffuseTexId], samplerMain), atA.uv,
                          atA.duvdx * scene.mipGradScale, atA.duvdy * scene.mipGradScale);
    vec4 sb = textureGrad(sampler2D(textureMain[diffuseTexId], samplerMain), atB.uv,
                          atB.duvdx * scene.mipGradScale, atB.duvdy * scene.mipGradScale);
    vec4 sc = textureGrad(sampler2D(textureMain[diffuseTexId], samplerMain), atC.uv,
                          atC.duvdx * scene.mipGradScale, atC.duvdy * scene.mipGradScale);
    const vec3 lum = vec3(0.299, 0.587, 0.114);
    vec3 br = vec3(dot(sa.rgb, lum), dot(sb.rgb, lum), dot(sc.rgb, lum));
    vec3 w = max(atWeights, vec3(0.0));
    vec3 w2 = w * w;
    vec3 w4 = w2 * w2;
    atWeights = mix(vec3(1.0), br, 0.6) * (w4 * w2 * w);
    atWeights /= dot(atWeights, vec3(1.0));
    t = sa * atWeights.x + sb * atWeights.y + sc * atWeights.z;
    } else if(proj.on) {
    t = projectionAlbedo(proj, diffuseTexId);
    } else {
    t = textureGrad(sampler2D(textureMain[diffuseTexId], samplerMain), uv,
                    duvdx * scene.mipGradScale, duvdy * scene.mipGradScale);
    }
#else
  vec4 t = skipPaint ? vec4(0.0, 0.0, 0.0, 1.0)
                     : textureGrad(sampler2D(textureMain[diffuseTexId], samplerMain), uv,
                                   duvdx * scene.mipGradScale, duvdy * scene.mipGradScale);
#endif

  outDiffuse.rgb = t.rgb;
  const int hintBits = (flatBit ? 2 : 0) | (((bucket[bucketId].extraFlags & BK2_ALPHA_TEST) != 0u) ? 4 : 0);
  outDiffuse.a   = float(hintBits) / 255.0; // Matches encodeHintBits() (bit 1 = flat landscape, bit 2 = ATEST)
  outNormal      = encodeNormal(normal);
  outMotion      = motion;

#if defined(MATERIAL_MAPS)
  const uint bFlagsLight = bucket[bucketId].flags;
  outOrm = vec4(1.0, 1.0, 0.0, (bFlagsLight & BK_MATERIAL_MAPS) != 0u ? 1.0 : 0.0);
  nonuniformEXT uint mapTexId = bucketId;
#if !defined(VIS_HAS_SURFACE_MAPS)
  if(!skipPaint) {
    if((bFlagsLight & BK_ORM) != 0u)
      outOrm.rgb = textureGrad(sampler2D(textureOrm[mapTexId], samplerMain), uv,
                               duvdx * scene.mipGradScale, duvdy * scene.mipGradScale).rgb;
    if((bFlagsLight & BK_NORMAL) != 0u) {
      vec4 nm = textureGrad(sampler2D(textureNormal[mapTexId], samplerMain), uv,
                            duvdx * scene.mipGradScale, duvdy * scene.mipGradScale);
      vec2 xy = nm.ag * 2.0 - 1.0;
      vec3 tangentNormal = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy, xy))));
      outNormal = encodeNormal(mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, tangentNormal));
      }
#if defined(VIS_HAS_LANDSCAPE_BLEND)
    if(isLandscape)
      applyLandscapeBlend(bucketId, pos, normal, dpdx, dpdy, uv, duvdx, duvdy, outDiffuse, outNormal, outOrm);
#endif
    if((scene.viewFlags & VF_SPECULAR_AA) != 0u && outOrm.a > 0.5) {
      const float nLen = max(length(normal), 1e-6);
      geoDnDx = dndx / nLen;
      geoDnDy = dndy / nLen;
      shadedNormal = decodeNormal(outNormal);
      applySpecAa = true;
      }
#if defined(VIS_HAS_TREE_DEFORM)
    if((bFlagsLight & BK_FOLIAGE) != 0u) {
      const uint  fBits   = bucket[bucketId].foliage;
      const bool  autoFol = (fBits >> 24u) == FoliageAnchorAuto;
      const float through = (!autoFol || (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) ? foliageTranslucency(fBits) : 0.0;
      if(through > 0.0) {
        outOrm.b     = through;
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
        }
      }
    if((bFlagsLight & BK_CROWN) != 0u) {
      const float openness = crownOpenness(normal);
      if((scene.viewFlags & VF_CROWN_MASK) != 0u) {
        outDiffuse.rgb = crownMask(openness, outOrm.b);
        } else if(outOrm.a > 0.5) {
        outOrm.a     = gbufCrownShadeCode(crownShade(openness));
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufCrownBit) / 255.0;
        }
      }
#endif
    }
#if defined(VIS_HAS_GRASS)
  if(isLandscape) {
    lsPostActive = true;
    lsProbePaint = probePaint;
    lsBFlags     = bFlagsLs;
    lsSward      = sward;
    lsGrassStrip = grassStrip;
    lsGrassLayer = grassLayer;
    lsPos        = pos;
    lsNormal     = normal;
    lsDpdx       = dpdx;
    lsDpdy       = dpdy;
    lsUv         = uv;
    lsDuvdx      = duvdx;
    lsDuvdy      = duvdy;
    }
#endif
#else
  if(!skipPaint) {
    if(isAntitile) {
      const bool hasNormal = (bFlags & BK_NORMAL) != 0u;
      const bool hasOrm    = (bFlags & BK_ORM) != 0u;
      const float peak = max(atWeights.x, max(atWeights.y, atWeights.z));
      const uint dom = (atWeights.x == peak) ? 0u : ((atWeights.y == peak) ? 1u : 2u);
      vec2 slope = vec2(0.0);
      vec3 orm = vec3(0.0);
      if(peak >= 0.7) {
        AntitileCell cell = (dom == 0u) ? atA : ((dom == 1u) ? atB : atC);
        if(hasNormal) slope = antitileSlope(mapTexId, cell);
        if(hasOrm)    orm   = antitileOrm(mapTexId, cell);
        } else {
        vec3 winner = (dom == 0u) ? vec3(1, 0, 0) : ((dom == 1u) ? vec3(0, 1, 0) : vec3(0, 0, 1));
        vec3 w = mix(atWeights, winner, smoothstep(0.6, 0.7, peak));
        if(hasNormal)
          slope = w.x * antitileSlope(mapTexId, atA) + w.y * antitileSlope(mapTexId, atB) + w.z * antitileSlope(mapTexId, atC);
        if(hasOrm)
          orm   = w.x * antitileOrm(mapTexId, atA)   + w.y * antitileOrm(mapTexId, atB)   + w.z * antitileOrm(mapTexId, atC);
        }
      if(hasNormal)
        outNormal = encodeNormal(mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, vec3(slope, 1.0)));
      if(hasOrm)
        outOrm.rgb = orm;
      } else if(proj.on) {
      projectionMaps(proj, mapTexId, outNormal, outOrm.rgb);
      } else {
      if((bFlags & BK_ORM) != 0u)
        outOrm.rgb = textureGrad(sampler2D(textureOrm[mapTexId], samplerMain), uv,
                                 duvdx * scene.mipGradScale, duvdy * scene.mipGradScale).rgb;
      if(pomHeight < 0.999)
        outOrm.r *= mix(0.76, 1.0, smoothstep(0.0, 0.42, pomHeight));
      if((bFlags & BK_NORMAL) != 0u) {
        vec4 nm = textureGrad(sampler2D(textureNormal[mapTexId], samplerMain), uv,
                              duvdx * scene.mipGradScale, duvdy * scene.mipGradScale);
        vec2 xy = nm.ag * 2.0 - 1.0;
        vec3 tangentNormal = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy, xy))));
        outNormal = encodeNormal(mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, tangentNormal));
        }
#if defined(VIS_HAS_OBJ_HEAVY)
      else if(isDisplaced || dispClusterOffset) {
        vec3 gFace = cross(p1 - p0, p2 - p0);
        if(dot(gFace, gFace) > 1e-12) {
          gFace = normalize(gFace);
          if(dot(gFace, normal) < 0.0)
            gFace = -gFace;
          outNormal = encodeNormal(gFace);
          }
        }
#endif
      }

#if defined(VIS_HAS_LANDSCAPE_BLEND)
    if(isLandscape)
      applyLandscapeBlend(bucketId, pos, normal, dpdx, dpdy, uv, duvdx, duvdy, outDiffuse, outNormal, outOrm);
#endif

    if((scene.viewFlags & VF_SPECULAR_AA) != 0u && outOrm.a > 0.5) {
      const float nLen = max(length(normal), 1e-6);
      geoDnDx = dndx / nLen;
      geoDnDy = dndy / nLen;
      shadedNormal = decodeNormal(outNormal);
      applySpecAa = true;
      }

#if defined(VIS_HAS_OBJ_HEAVY)
    if((bFlags & BK_FOLIAGE) != 0u) {
      const uint  fBits   = bucket[bucketId].foliage;
      const bool  autoFol = (fBits >> 24u) == FoliageAnchorAuto;
      const float through = (!autoFol || (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) ? foliageTranslucency(fBits) : 0.0;
      if(through > 0.0) {
        outOrm.b     = through;
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
        }
      }
    if((bFlags & BK_CROWN) != 0u) {
      const float openness = crownOpenness(normal);
      if((scene.viewFlags & VF_CROWN_MASK) != 0u) {
        outDiffuse.rgb = crownMask(openness, outOrm.b);
        } else if(outOrm.a > 0.5) {
        outOrm.a     = gbufCrownShadeCode(crownShade(openness));
        outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufCrownBit) / 255.0;
        }
      }

    const float glow = bucket[bucketId].emissive;
    if(glow > 0.0 && !isAntitile) {
      const bool hasOrm    = (bFlags & BK_ORM) != 0u;
      const bool isWin     = (bFlags & BK_WINDOW) != 0u;
      const uint winAuto   = isWin ? windowPackedAutoStyle(bucket[bucketId].foliage) : 0u;
      const uint emberAuto = bucket[bucketId].emberAuto;
      if(isWin && (winAuto == 0u ? hasOrm : (scene.viewFlags2 & VF2_WINDOW_AUTO) != 0u)) {
        const float mask = (winAuto != 0u)
          ? windowAutoMask(winAuto, uv, outDiffuse.rgb)
          : textureGrad(sampler2D(textureOrm[mapTexId], samplerMain), uv,
                        duvdx * scene.mipGradScale, duvdy * scene.mipGradScale).a;
        float light = 0.0;
        if(mask > 0.004)
          light = windowLight(bucket[bucketId].foliage, uv, pos, duvdx, duvdy, dpdx, dpdy,
                              scene.dayHour, scene.tickCount32);
        const float share = clamp(glow * mask * light, 0.0, 1.0);
        if(share > 0.0) {
          outOrm.a     = 1.0 - EmissiveOrmCode * share;
          outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufWindowBit) / 255.0;
          }
        } else if(!isWin && (emberAuto == 0u ? hasOrm : (scene.viewFlags2 & VF2_HEARTH_FIRE) != 0u)) {
        const float mask = (emberAuto != 0u)
          ? hearthEmberAutoMask(emberAuto, uv, outDiffuse.rgb, pos)
          : textureGrad(sampler2D(textureOrm[mapTexId], samplerMain), uv,
                        duvdx * scene.mipGradScale, duvdy * scene.mipGradScale).a;
        const float share = clamp(glow * mask * emberBreath(pos), 0.0, 1.0);
        if(emberAuto == 0u || share > 0.004) {
          outOrm.a = 1.0 - EmissiveOrmCode * share;
          outDiffuse.rgb *= 1.0 - share;
          }
        }
      }
#endif
    } // !skipPaint

#if defined(VIS_HAS_GRASS)
  if(isLandscape) {
    lsPostActive = true;
    lsProbePaint = probePaint;
    lsBFlags     = bFlags;
    lsSward      = sward;
    lsGrassStrip = grassStrip;
    lsGrassLayer = grassLayer;
    lsPos        = pos;
    lsNormal     = normal;
    lsDpdx       = dpdx;
    lsDpdy       = dpdy;
    lsUv         = uv;
    lsDuvdx      = duvdx;
    lsDuvdy      = duvdy;
    }
#endif
#endif
#else
#if defined(VIS_HAS_LANDSCAPE_BLEND)
  if(isLandscape)
    applyLandscapeBlend(bucketId, pos, normal, dpdx, dpdy, uv, duvdx, duvdy, outDiffuse, outNormal);
#endif
#if defined(VIS_HAS_TREE_DEFORM)
  if((bucket[bucketId].flags & BK_FOLIAGE) != 0u && (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) {
    if(foliageTranslucency(bucket[bucketId].foliage) > 0.0)
      outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
    }
#endif
#endif

#if defined(VIS_HAS_TREE_DEFORM)
  if((bucket[bucketId].flags & BK_SSS) != 0u)
    outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufSkinBits) / 255.0;
  } // !isVoxel
#endif
  } // pixelActive
  } // visValid

#if defined(MATERIAL_MAPS)
  // Uniform-control-flow screen-space derivatives of the final mapped normal (runs BEFORE grassGround,
  // exact execution order match with main_gbuffer.frag:262), falling back to analytical geometric
  // derivatives whenever a 2x2 quad crosses a cluster, bin, or background edge.
  const vec3  mapDnDx = dFdx(shadedNormal);
  const vec3  mapDnDy = dFdy(shadedNormal);
  const float tagDx   = dFdx(clusterTag);
  const float tagDy   = dFdy(clusterTag);
  if(applySpecAa) {
    const vec3 dnDx = (tagDx == 0.0) ? mapDnDx : geoDnDx;
    const vec3 dnDy = (tagDy == 0.0) ? mapDnDy : geoDnDy;
    outOrm.g = specularAaRoughness(outOrm.g, dnDx, dnDy, SpecularAaVariance, SpecularAaThreshold);
    }
#endif

#if defined(VIS_HAS_GRASS) && defined(MATERIAL_MAPS)
  if(lsPostActive) {
    const Bucket lMat = bucket[bucketId];
    if((lsBFlags & (BK_GROUND | BK_VERGE | BK_TRACK)) != 0u) {
      if(!lsProbePaint)
        lsSward = grassOwnLayers(lMat, lsPos, lsNormal, lsDpdx, lsDpdy, lsGrassLayer, lsGrassStrip);
      grassOwnGround(lMat, lsSward, lsGrassLayer, lsGrassStrip, lsUv, lsDuvdx, lsDuvdy,
                     lsPos, lsNormal, lsDpdx, lsDpdy, outDiffuse, outNormal, outOrm);
      applyLandscapeBlendAfterGrass(bucketId, lsPos, lsNormal, lsDpdx, lsDpdy,
                                    lsUv, lsDuvdx, lsDuvdy, outDiffuse, outNormal, outOrm);
      }
    if(lsSward > -1.5 && ((lsBFlags & BK_GRASS) != 0u || lsSward > 0.0))
      grassGround(lMat.foliage, lsPos, lsNormal, lsSward, outDiffuse, outNormal, outOrm);
    }
#endif

  if(pixelActive) {
    if(clusterLevel != 0u)
      outDiffuse.rgb = debugColors[(clusterLevel - 1u) % uint(debugColors.length())];
    if((scene.viewFlags & VF_TREE_OCCLUSION_PROBE) != 0u)
      outNormal = 0u;
#if defined(HISTORY_OWNER)
    outHistoryOwner = 0u;
#endif
    }

#if defined(VISBUF_ATT)
  gl_FragDepth = resolvedDepth;
#endif
  if(!pixelActive)
    discard;
  }
