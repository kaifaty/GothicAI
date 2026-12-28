#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_control_flow_attributes : enable
#ifdef VOXEL_STATS
#extension GL_ARB_gpu_shader_int64 : require
#extension GL_EXT_shader_atomic_int64 : require
#endif

#include "common.glsl"
#include "scene.glsl"
#include "virtual_shadow/vsm_common.glsl"

// Nanite Voxels Stage V3 — Depth-only VSM Fragment Shader for 4x4x4 voxel bricks.
//   - ZTestMode::Greater (1.0 = nearest to light, 0.0 = farthest).
//   - layout(depth_less) preserves hardware Early-Z because every DDA hit depth is <= brick corner maxZ!
//   - Distant bricks (<= 2.2 VSM texels) skip DDA entirely and write midpoint depth in 1 cycle.
//   - Near bricks run 12-step branchless Amanatides-Woo 3D DDA against uvec2 occMask in registers.
layout(depth_less) out float gl_FragDepth;

layout(location = 0) flat in uint  vPairIdx;
layout(location = 1) flat in uint  vBrickInfo;
layout(location = 2) flat in float vFastDepth;
layout(location = 3) flat in float vMaxZ;
layout(location = 4) in vec3       vRayOrig;
layout(location = 5) flat in vec3  vRayDir;
layout(location = 6) flat in uvec3 vCells;

layout(binding = 0, std140) uniform           UboScene          { SceneDesc     scene;              };
layout(binding = 1, std430) readonly  buffer  VsmVoxelClBuf     { uvec4         vsmVoxelClusters[]; };
layout(binding = 2, std430) readonly  buffer  Mem               { uint          instanceMem[];      };
layout(binding = 3, std140) readonly  buffer  Bbo               { Bucket        bucket[];           };
layout(binding = 4, std430) readonly  buffer  PoolWordsBuf      { uint          clusterPageWords[]; };
layout(binding = 5, std430) readonly  buffer  PagesBuf          { VsmHeader header; uint pageList[]; } vsm;
layout(binding = 6, std430) readonly  buffer  LightsBuf         { LightSource   lights[];           };
layout(binding = 7, std430) readonly  buffer  TreePoseMetaBuf   { uvec4         treePoseMeta[];     };
layout(binding = 8, std430) readonly  buffer  TreePoseBuf       { vec4          treePosesRaw[];     };

struct Vertex {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  uint color;
  };

#define MESH_TYPE 1
#define T_LANDSCAPE 0
#define T_OBJ 1
#include "materials/cluster_page_decode.glsl"
#define VIS_TREE_HAS_POSE_BUFFERS 1
#include "materials/vis_tree_deform.glsl"
#include "materials/cluster_voxel_decode.glsl"
#define SHOOT_BINDING 10
#include "materials/shoot_density.glsl"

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

// Exact inverse of vsmMapDirToFace() in virtual_shadow/vsm_common.glsl.
vec3 vsmFaceToDir(const vec3 f, const uint face) {
  switch(face) {
    case 0u: return vec3(+f.z, f.x, f.y);
    case 1u: return vec3(-f.z, f.y, f.x);
    case 2u: return vec3(f.y, +f.z, f.x);
    case 3u: return vec3(f.x, -f.z, f.y);
    case 4u: return vec3(f.x, f.y, +f.z);
    default: return vec3(f.y, f.x, -f.z);
    }
  }

bool ddaBrickHit(uint surfaceStart, const uvec2 occMask, const vec3 rayOrigB, const vec3 rayDirB, out float tHit) {
  tHit = 0.0;
  const bvec3 nearZero = lessThan(abs(rayDirB), vec3(1e-7));
  const vec3 safeDir   = vec3(
    nearZero.x ? (rayDirB.x < 0.0 ? -1e-7 : 1e-7) : rayDirB.x,
    nearZero.y ? (rayDirB.y < 0.0 ? -1e-7 : 1e-7) : rayDirB.y,
    nearZero.z ? (rayDirB.z < 0.0 ? -1e-7 : 1e-7) : rayDirB.z);
  const vec3 invDir = 1.0 / safeDir;

  const vec3 t0    = (vec3(0.0) - rayOrigB) * invDir;
  const vec3 t1    = (vec3(4.0) - rayOrigB) * invDir;
  const vec3 tLo   = min(t0, t1);
  const vec3 tHi   = max(t0, t1);
  const float tEnter = max(max(tLo.x, tLo.y), max(tLo.z, 0.0));
  const float tExit  = min(min(tHi.x, tHi.y), min(tHi.z, 1.0));
  if(tExit < tEnter)
    return false;

  const float eps = max((tExit - tEnter) * 1e-4, 1e-6);
  const vec3  p0  = clamp(rayOrigB + rayDirB * (tEnter + eps), vec3(0.0), vec3(3.9999));
  ivec3 cell      = ivec3(floor(p0));
  const ivec3 stp = ivec3(safeDir.x >= 0.0 ? 1 : -1,
                          safeDir.y >= 0.0 ? 1 : -1,
                          safeDir.z >= 0.0 ? 1 : -1);
  const vec3 nextBound = vec3(cell) + vec3(greaterThan(stp, ivec3(0)));
  vec3       tMax      = mix((nextBound - rayOrigB) * invDir, vec3(1e30), nearZero);
  const vec3 tDelta    = mix(abs(invDir), vec3(1e30), nearZero);
  float      tCur      = tEnter;

  for(int iter = 0; iter < 12; ++iter) {
    if(any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, ivec3(4))))
      break;
    const uint vIdx = uint(cell.x) | (uint(cell.y) << 2u) | (uint(cell.z) << 4u);
#ifdef VOXEL_STATS
    ++rasterSteps;
#endif
    if(voxelBitOccupied(occMask, vIdx) &&
       voxelSurfaceHit(surfaceStart,occMask,vIdx,cell,rayOrigB,rayDirB,
                       min(tExit,min(tMax.x,min(tMax.y,tMax.z))),tCur)) {
      tHit = tCur;
      return true;
      }
    if(tMax.x <= tMax.y && tMax.x <= tMax.z) {
      tCur = tMax.x;
      tMax.x += tDelta.x;
      cell.x += stp.x;
      } else if(tMax.y <= tMax.z) {
      tCur = tMax.y;
      tMax.y += tDelta.y;
      cell.y += stp.y;
      } else {
      tCur = tMax.z;
      tMax.z += tDelta.z;
      cell.z += stp.z;
      }
    }
  return false;
  }

void main() {
#ifdef VOXEL_STATS
  rasterSteps = 0u;
#endif
  // Fast path for distant <= 2.2 texel bricks: 0 SSBO fetches, 0 DDA.
  if((vBrickInfo & 64u) != 0u) {
#ifdef VOXEL_STATS
    const uvec4 fastPair = vsmVoxelClusters[vPairIdx];
    if(!vsmPageIsOmni(vsm.pageList[fastPair.w&0x1fffu]))
      atomicAdd(rasterCounts[rasterBase(fastPair.y)+8u],1ul);
#endif
    gl_FragDepth = min(vFastDepth, vMaxZ);
    return;
    }

  // Sun: the ray is ready, a fragment only walks the cells.
  if((vBrickInfo & 128u) != 0u) {
    const bool field = (vBrickInfo & 256u) != 0u;
    float tHit;
    const bool hit = field ? traceField(vCells.xy,vRayOrig,vRayDir,1.0,tHit) : ddaBrickHit(vCells.z,vCells.xy,vRayOrig,vRayDir,tHit);
#ifdef VOXEL_STATS
    rasterRay(vsmVoxelClusters[vPairIdx].y,hit);
#endif
    if(!hit)
      discard;
    const float hitZ = 1.0 - tHit;
    if(hitZ <= 0.0 || hitZ > 1.0)
      discard;
    gl_FragDepth = min(hitZ, min(vMaxZ, gl_FragCoord.z));
    return;
    }

  const uvec4 cl           = vsmVoxelClusters[vPairIdx];
  const uint  shadowPageId = cl.w & 0x1FFFu;
  const uint  rigPoseRef   = cl.w >> 16u;
  const uint  data         = vsm.pageList[shadowPageId];
  const ivec2 sz           = unpackVsmPageSize(data);
  if(data == 0u || sz.x <= 0 || sz.y <= 0)
    discard;

  const bool hasInst = (cl.x != 0xFFFFFFFFu);
  mat4x3 instMat = mat4x3(1.0);
  if(hasInst) {
    Instance obj = pullInstance(cl.x);
    if((bucket[cl.z].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
      applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    instMat = obj.mat;
    }

  const VoxelClusterHeader hdr = rasterHeader(cl.y);
  const uint brickIdx          = min(vBrickInfo & 0x3Fu, max(hdr.brickCount, 1u) - 1u);
  vec3 brickOrigin, size;
  mat3 basis;
  uvec2 mask;
  const uint surfaceStart = rasterBox(cl.y,hdr,brickIdx,instMat,hasInst,rigPoseRef,brickOrigin,basis,size,mask);
  if(mask==uvec2(0u))
    discard;

  const vec2 pageId       = vec2(unpackVsmPageId(shadowPageId));
  const vec2 localPagePos = gl_FragCoord.xy / float(VSM_PAGE_SIZE) - pageId;

  // Lamps keep the perspective path. Sun pages have returned above.
  if(abs(determinant(basis)) < 1e-18)
    discard;
  const mat3        invBasis  = inverse(basis);
  const uvec2       light     = unpackLightId(data);
  const LightSource lx        = lights[light.x];
  const float       sRange    = max(lx.shadowRange > 0.0 ? lx.shadowRange : lx.range, 1e-4);
  const vec2        faceNdc   = (localPagePos / vec2(sz)) * 2.0 - 1.0;
  const vec3        faceDir   = vsmFaceToDir(vec3(faceNdc, 1.0), light.y);
  const float       zNearDist = max(0.03 * sRange, scene.vsmLampNear);
  const vec3        rayStartW = lx.pos + faceDir * zNearDist;
  const vec3        rayDirW   = faceDir * max(sRange - zNearDist, 1e-4);
  const vec3        rayOrigB  = invBasis * (rayStartW - brickOrigin);
  const vec3        rayDirB   = invBasis * rayDirW;
  float tHit;
  if(!(isShootId(cl.y) ? traceField(mask,rayOrigB,rayDirB,1.0,tHit) : ddaBrickHit(surfaceStart,mask,rayOrigB,rayDirB,tHit)))
    discard;
  const vec3  hitW    = rayStartW + rayDirW * tHit;
  const vec3  facePos = vsmMapDirToFace((hitW - lx.pos) / sRange, light.y);
  if(facePos.z <= 0.03 || facePos.z < scene.vsmLampNear / sRange)
    discard;
  const float hitZ = vsmApplyProjective(facePos.z);
  if(hitZ <= 0.0 || hitZ > 1.0)
    discard;
  gl_FragDepth = min(hitZ, vMaxZ);
  }
