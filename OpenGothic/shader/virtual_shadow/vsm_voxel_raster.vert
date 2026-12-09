#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_control_flow_attributes : enable

#include "common.glsl"
#include "scene.glsl"
#include "virtual_shadow/vsm_common.glsl"

#if !defined(GL_VERTEX_SHADER)
#extension GL_EXT_mesh_shader : enable
// 16 bricks per workgroup -> <= 64 vertices and <= 32 primitives (portable on Vulkan & Apple Metal).
// Each voxel cluster-page pair (<= 64 bricks) uses 4 workgroups (sub = 0..3); sparse clusters exit early.
layout(local_size_x = 16) in;
layout(triangles, max_vertices = 64, max_primitives = 32) out;
#endif

// Nanite Voxels Stage V3 — Depth-only VSM Rasterizer (Sun Ortho + Omni Projective) for 4x4x4 voxel bricks.
// Dual-compiled as -S vert (MS=0 fallback) and -S mesh (MS=1 primary).
layout(binding = 0, std140) uniform           UboScene          { SceneDesc     scene;              };
layout(binding = 1, std430) readonly  buffer  VsmVoxelClBuf     { uvec4         vsmVoxelClusters[]; };
layout(binding = 2, std430) readonly  buffer  Mem               { uint          instanceMem[];      };
layout(binding = 3, std140) readonly  buffer  Bbo               { Bucket        bucket[];           };
layout(binding = 4, std430) readonly  buffer  PoolWordsBuf      { uint          clusterPageWords[]; };
layout(binding = 5, std430) readonly  buffer  PagesBuf          { VsmHeader header; uint pageList[]; } vsm;
layout(binding = 6, std430) readonly  buffer  LightsBuf         { LightSource   lights[];           };
layout(binding = 7, std430) readonly  buffer  TreePoseMetaBuf   { uvec4         treePoseMeta[];     };
layout(binding = 8, std430) readonly  buffer  TreePoseBuf       { vec4          treePosesRaw[];     };
#if !defined(GL_VERTEX_SHADER)
layout(binding = 9, std430) readonly  buffer  VsmVoxelIndBuf    { uint          vsmVoxelInd[];      };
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
#include "materials/cluster_page_decode.glsl"
#define VIS_TREE_HAS_POSE_BUFFERS 1
#include "materials/vis_tree_deform.glsl"
#include "materials/cluster_voxel_decode.glsl"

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

struct BrickQuad {
  bool  valid;
  vec2  qMin;
  vec2  qMax;
  float maxZ;
  float fastDepth;
  uint  brickInfo;
  };

BrickQuad projectVoxelBrickVsm(const uvec4 cl, const VoxelClusterHeader hdr,
                               const mat4x3 instMat, const bool hasInst,
                               const uint rigPoseRef, const uint brickIdx) {
  BrickQuad q;
  q.valid     = false;
  q.qMin      = vec2(0.0);
  q.qMax      = vec2(0.0);
  q.maxZ      = 0.0;
  q.fastDepth = 0.0;
  q.brickInfo = brickIdx & 0x3Fu;

  if(brickIdx >= hdr.brickCount)
    return q;

  const uint  shadowPageId = cl.w & 0x1FFFu;
  const uint  data         = vsm.pageList[shadowPageId];
  const ivec2 sz           = unpackVsmPageSize(data);
  if(data == 0u || sz.x <= 0 || sz.y <= 0)
    return q;

  const VoxelBrick b = pagedPullVoxelBrick(hdr, brickIdx);
  if(b.occMask == uvec2(0u))
    return q;

  const mat4x3 wMat        = voxelComposeWorldMat(instMat, hasInst, rigPoseRef, b.boneId, false);
  const vec3   localCorner = hdr.originCm + b.offsetVox * hdr.voxelSizeCm;
  const vec3   brickOrigin = wMat * vec4(localCorner, 1.0);
  const vec3   eX          = wMat[0] * (hdr.voxelSizeCm * 4.0);
  const vec3   eY          = wMat[1] * (hdr.voxelSizeCm * 4.0);
  const vec3   eZ          = wMat[2] * (hdr.voxelSizeCm * 4.0);

  const vec2  pageId     = vec2(unpackVsmPageId(shadowPageId));
  const float invPerRow  = 1.0 / float(VSM_PAGE_PER_ROW);
  const vec2  pageNdcMin = (pageId * invPerRow) * 2.0 - 1.0;
  const vec2  pageNdcMax = ((pageId + vec2(sz)) * invPerRow) * 2.0 - 1.0;

  vec2  mn          = vec2(1e30);
  vec2  mx          = vec2(-1e30);
  float zHi         = -1e30;
  float zLo         =  1e30;
  uint  behindCount = 0u;

  if(vsmPageIsOmni(data)) {
    const uvec2       light     = unpackLightId(data);
    const LightSource lx        = lights[light.x];
    const float       sRange    = lx.shadowRange > 0.0 ? lx.shadowRange : lx.range;
    const float       zNearNorm = max(0.03, scene.vsmLampNear / max(sRange, 1e-4));
    for(uint cm = 0u; cm < 8u; ++cm) {
      vec3 wp = brickOrigin;
      if((cm & 1u) != 0u) wp += eX;
      if((cm & 2u) != 0u) wp += eY;
      if((cm & 4u) != 0u) wp += eZ;
      const vec3 fPos = vsmMapDirToFace((wp - lx.pos) / max(sRange, 1e-4), light.y);
      if(fPos.z <= zNearNorm) {
        ++behindCount;
        zHi = 1.0;
        continue;
        }
      const vec4  p4       = vsmApplyProjective(fPos);
      const vec2  ndcXY    = p4.xy / p4.w;
      const float ndcZ     = p4.z / p4.w;
      const vec2  localP   = (ndcXY * 0.5 + 0.5) * vec2(sz);
      const vec2  atlasNdc = ((localP + pageId) * invPerRow) * 2.0 - 1.0;
      mn  = min(mn, atlasNdc);
      mx  = max(mx, atlasNdc);
      zHi = max(zHi, ndcZ);
      zLo = min(zLo, ndcZ);
      }
    if(behindCount == 8u)
      return q;
    if(behindCount > 0u) {
      mn  = pageNdcMin;
      mx  = pageNdcMax;
      zHi = 1.0;
      zLo = min(zLo, 0.0);
      }
    } else {
    const ivec3 page    = unpackVsmPageInfo(data);
    const float invScale = 1.0 / float(1u << page.z);
    const vec2  mipBias = vsmMipPageBias(page.z, scene.vsmPageOrigin) - vec2(page.xy);
    for(uint cm = 0u; cm < 8u; ++cm) {
      vec3 wp = brickOrigin;
      if((cm & 1u) != 0u) wp += eX;
      if((cm & 2u) != 0u) wp += eY;
      if((cm & 4u) != 0u) wp += eZ;
      const vec4 p4       = scene.viewProject * vec4(wp, 1.0);
      const vec2 localP   = (p4.xy * invScale * 0.5 + 0.5) * float(VSM_PAGE_TBL_SIZE) + mipBias;
      const vec2 atlasNdc = ((localP + pageId) * invPerRow) * 2.0 - 1.0;
      mn  = min(mn, atlasNdc);
      mx  = max(mx, atlasNdc);
      zHi = max(zHi, p4.z);
      zLo = min(zLo, p4.z);
      }
    }

  if(zHi <= 0.0 || mx.x <= pageNdcMin.x || mx.y <= pageNdcMin.y || mn.x >= pageNdcMax.x || mn.y >= pageNdcMax.y)
    return q;

  // Conservative 0.5-texel pad clamped strictly inside this VSM page's atlas rectangle so sub-texel
  // distant bricks never drop between texel centers and never bleed into neighbor pages.
  const float halfTexelNdc = 1.0 / float(VSM_PAGE_PER_ROW * VSM_PAGE_SIZE);
  const vec2  qMin         = clamp(mn - vec2(halfTexelNdc), pageNdcMin, pageNdcMax);
  const vec2  qMax         = clamp(mx + vec2(halfTexelNdc), pageNdcMin, pageNdcMax);
  if(qMax.x <= qMin.x || qMax.y <= qMin.y)
    return q;

  const vec2  rawTexels = (mx - mn) * (0.5 * float(VSM_PAGE_PER_ROW * VSM_PAGE_SIZE));
  const bool  isFast    = (behindCount == 0u) && (max(rawTexels.x, rawTexels.y) <= 2.2);
  const float maxZ      = clamp(zHi, 0.0, 1.0);
  const float midZ      = clamp(0.5 * (zHi + max(zLo, 0.0)), 0.0, maxZ);

  q.valid     = true;
  q.qMin      = qMin;
  q.qMax      = qMax;
  q.maxZ      = maxZ;
  q.fastDepth = midZ;
  q.brickInfo = (brickIdx & 0x3Fu) | (isFast ? 64u : 0u);
  return q;
  }

#if defined(GL_VERTEX_SHADER)
out gl_PerVertex {
  invariant vec4 gl_Position;
  };
layout(location = 0) flat out uint  vPairIdx;
layout(location = 1) flat out uint  vBrickInfo;
layout(location = 2) flat out float vFastDepth;
layout(location = 3) flat out float vMaxZ;

void main() {
  const uint  pairIdx  = uint(gl_InstanceIndex);
  const uint  brickIdx = uint(gl_VertexIndex) / 6u;
  const uint  corner   = uint(gl_VertexIndex) - brickIdx * 6u;
  const uvec4 cl       = vsmVoxelClusters[pairIdx];

  const bool hasInst = (cl.x != 0xFFFFFFFFu);
  mat4x3 instMat = mat4x3(1.0);
  if(hasInst) {
    Instance obj = pullInstance(cl.x);
    if((bucket[cl.z].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
      applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    instMat = obj.mat;
    }

  const VoxelClusterHeader hdr = pagedPullVoxelCluster(cl.y);
  const BrickQuad q = projectVoxelBrickVsm(cl, hdr, instMat, hasInst, cl.w >> 16u, brickIdx);
  if(!q.valid) {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
    vPairIdx    = 0u;
    vBrickInfo  = 0u;
    vFastDepth  = 0.0;
    vMaxZ       = 0.0;
    return;
    }

  const uint cIdx = (corner == 0u || corner == 3u) ? 0u :
                    (corner == 1u) ? 1u :
                    (corner == 2u || corner == 4u) ? 2u : 3u;
  const vec2 posXY = vec2(((cIdx == 1u || cIdx == 2u) ? q.qMax.x : q.qMin.x),
                          ((cIdx >= 2u)               ? q.qMax.y : q.qMin.y));
  gl_Position = vec4(posXY, q.maxZ, 1.0);
  vPairIdx    = pairIdx;
  vBrickInfo  = q.brickInfo;
  vFastDepth  = q.fastDepth;
  vMaxZ       = q.maxZ;
  }
#else
out gl_MeshPerVertexEXT {
  invariant vec4 gl_Position;
  } gl_MeshVerticesEXT[];
layout(location = 0) flat out uint  vPairIdx[];
layout(location = 1) flat out uint  vBrickInfo[];
layout(location = 2) flat out float vFastDepth[];
layout(location = 3) flat out float vMaxZ[];

shared uvec4  sCl;
shared mat4x3 sInstMat;
shared uint   sHasInst;
shared vec3   sOriginCm;
shared float  sVoxelSizeCm;
shared uint   sBrickCount;
shared uint   sBrickWordOff;
shared uint   sAttrWordOff;
shared uint   sEmitCount;

void main() {
  const uint lane   = gl_LocalInvocationID.x;
  const uint grpIdx = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x;
  const uint pairIdx = grpIdx >> 2u;
  const uint sub     = grpIdx & 3u;

  if(pairIdx >= vsmVoxelInd[8]) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }

  if(lane == 0u) {
    const uvec4 cl = vsmVoxelClusters[pairIdx];
    sCl      = cl;
    sHasInst = (cl.x != 0xFFFFFFFFu) ? 1u : 0u;
    sInstMat = mat4x3(1.0);
    if(sHasInst != 0u) {
      Instance obj = pullInstance(cl.x);
      if((bucket[cl.z].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
        applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
      sInstMat = obj.mat;
      }
    const VoxelClusterHeader hdr = pagedPullVoxelCluster(cl.y);
    sOriginCm     = hdr.originCm;
    sVoxelSizeCm  = hdr.voxelSizeCm;
    sBrickCount   = min(hdr.brickCount, 64u);
    sBrickWordOff = hdr.brickWordOff;
    sAttrWordOff  = hdr.attrWordOff;
    sEmitCount    = 0u;
    }
  barrier();

  const uint brickBase = sub * 16u;
  if(brickBase >= sBrickCount) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }

  VoxelClusterHeader hdr;
  hdr.originCm     = sOriginCm;
  hdr.voxelSizeCm  = sVoxelSizeCm;
  hdr.brickCount   = sBrickCount;
  hdr.brickWordOff = sBrickWordOff;
  hdr.attrWordOff  = sAttrWordOff;
  hdr.cFlags       = CLUSTER_FLAG_VOXEL;

  const uint brickIdx = brickBase + lane;
  const BrickQuad q = projectVoxelBrickVsm(sCl, hdr, sInstMat, sHasInst != 0u, sCl.w >> 16u, brickIdx);
  uint mySlot = 0xFFFFFFFFu;
  if(q.valid)
    mySlot = atomicAdd(sEmitCount, 1u);
  barrier();

  const uint emitN = min(sEmitCount, 16u);
  SetMeshOutputsEXT(emitN * 4u, emitN * 2u);
  if(mySlot < emitN) {
    const uint vb = mySlot * 4u;
    const uint pb = mySlot * 2u;
    const vec2 corners[4] = vec2[4](
      vec2(q.qMin.x, q.qMin.y),
      vec2(q.qMax.x, q.qMin.y),
      vec2(q.qMax.x, q.qMax.y),
      vec2(q.qMin.x, q.qMax.y));
    [[unroll]] for(uint c = 0u; c < 4u; ++c) {
      gl_MeshVerticesEXT[vb + c].gl_Position = vec4(corners[c], q.maxZ, 1.0);
      vPairIdx[vb + c]   = pairIdx;
      vBrickInfo[vb + c] = q.brickInfo;
      vFastDepth[vb + c] = q.fastDepth;
      vMaxZ[vb + c]      = q.maxZ;
      }
    gl_PrimitiveTriangleIndicesEXT[pb + 0u] = uvec3(vb + 0u, vb + 1u, vb + 2u);
    gl_PrimitiveTriangleIndicesEXT[pb + 1u] = uvec3(vb + 0u, vb + 2u, vb + 3u);
    }
  }
#endif
