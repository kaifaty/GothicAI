#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_control_flow_attributes : enable
#extension GL_EXT_nonuniform_qualifier : enable

#include "common.glsl"
#include "scene.glsl"
#include "virtual_shadow/vsm_common.glsl"

#if !defined(GL_VERTEX_SHADER)
#extension GL_EXT_mesh_shader : enable
layout(local_size_x = 64) in;
layout(triangles, max_vertices = 64, max_primitives = 64) out;
#endif

// Nanite Phase 3.3 — Depth-Only Displaced Rasterizer (micro-tess & whole-cluster N=1) for near VSM Sun Pages.
// Dual-compiled as both -S vert (fallback) and -S mesh (primary) so shadows match 3D displaced silhouettes.
layout(binding = 0, std140) uniform           UboScene          { SceneDesc scene;             };
layout(binding = 1, std430) readonly  buffer  VsmDispClBuf      { uvec4     vsmDispClusters[]; };
layout(binding = 2, std430) readonly  buffer  Mem               { uint      instanceMem[];     };
layout(binding = 3, std140) readonly  buffer  Bbo               { Bucket    bucket[];          };
layout(binding = 4, std430) readonly  buffer  PoolWordsBuf      { uint      clusterPageWords[]; };
layout(binding = 5, std430) readonly  buffer  PagesBuf          { VsmHeader header; uint pageList[]; } vsm;
layout(binding = 6, std430) readonly  buffer  VsmPatchBuf       { uvec2     vsmDispPatches[];  };
layout(binding = 7)         uniform texture2D textureOrm[];
layout(binding = 8)         uniform sampler   samplerDisp;
#if !defined(GL_VERTEX_SHADER)
layout(binding = 9, std430) readonly  buffer  VsmPatchIndBuf    { uint      vsmDispPatchInd[]; };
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

#define DISP_HAS_HEIGHT_SAMPLER 1
#define DISP_LANDSCAPE_CONTACTS 1
#define DISP_HEIGHT_SAMPLER samplerDisp
#include "materials/vis_displacement.glsl"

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

void loadBaseTriangle(const uvec4 cl, const uint primId,
                      out vec3 p0, out vec3 p1, out vec3 p2,
                      out vec3 n0, out vec3 n1, out vec3 n2,
                      out vec3 sn0, out vec3 sn1, out vec3 sn2,
                      out vec2 uv0, out vec2 uv1, out vec2 uv2) {
  const uvec3 tri = pagedProcessPrimitive(cl.y, primId);
  const Vertex v0 = pagedPullVertexSmooth(cl.y, tri.x, sn0);
  const Vertex v1 = pagedPullVertexSmooth(cl.y, tri.y, sn1);
  const Vertex v2 = pagedPullVertexSmooth(cl.y, tri.z, sn2);

  if(cl.x != 0xFFFFFFFFu) {
    Instance obj = pullInstance(cl.x);
    applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    n0  = obj.mat * vec4(v0.normal, 0.0);
    n1  = obj.mat * vec4(v1.normal, 0.0);
    n2  = obj.mat * vec4(v2.normal, 0.0);
    p0  = obj.mat * vec4(v0.pos, 1.0) + n0 * obj.fatness;
    p1  = obj.mat * vec4(v1.pos, 1.0) + n1 * obj.fatness;
    p2  = obj.mat * vec4(v2.pos, 1.0) + n2 * obj.fatness;
    sn0 = normalize(obj.mat * vec4(sn0, 0.0));
    sn1 = normalize(obj.mat * vec4(sn1, 0.0));
    sn2 = normalize(obj.mat * vec4(sn2, 0.0));
    } else {
    p0 = v0.pos;    p1 = v1.pos;    p2 = v2.pos;
    n0 = v0.normal; n1 = v1.normal; n2 = v2.normal;
    }
  uv0 = v0.uv;
  uv1 = v1.uv;
  uv2 = v2.uv;
  }

vec4 mapViewportOrthoVsm(const uint data, const uint shadowPageId, vec4 pos, out float clipDistance[4]) {
  const ivec3 page = unpackVsmPageInfo(data);
  const ivec2 sz   = unpackVsmPageSize(data);
  pos.xy /= float(1u << page.z);

  pos.xy = (pos.xy * 0.5 + 0.5);
  pos.xy = (pos.xy * VSM_PAGE_TBL_SIZE + vsmMipPageBias(page.z, scene.vsmPageOrigin) - page.xy);

  clipDistance[0] = 0.0  + pos.x;
  clipDistance[1] = sz.x - pos.x;
  clipDistance[2] = 0.0  + pos.y;
  clipDistance[3] = sz.y - pos.y;

  const vec2 pageId = vec2(unpackVsmPageId(shadowPageId));
  pos.xy = (pos.xy + pageId) / VSM_PAGE_PER_ROW;

  pos.xy = pos.xy * 2.0 - 1.0;
  return pos;
  }

#if defined(GL_VERTEX_SHADER)
out gl_PerVertex {
  invariant vec4 gl_Position;
  float gl_ClipDistance[4];
  };

void main() {
  const uint  patchIdx = uint(gl_InstanceIndex);
  const uvec2 patchRec = vsmDispPatches[patchIdx];
  const uvec4 cl       = vsmDispClusters[patchRec.x];
  const Bucket b       = bucket[cl.z];
  const vec2 texAnim   = dispTexAnim(b, scene.tickCount32);

  if(patchRec.y == DISP_PATCH_WHOLE_CLUSTER) {
    const uint primId  = uint(gl_VertexIndex) / 3u;
    const uvec2 counts = pagedProcessMeshlet(cl.y);
    if(primId >= min(counts.y, 64u)) {
      gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
      [[unroll]] for(int i = 0; i < 4; ++i)
        gl_ClipDistance[i] = -1.0;
      return;
      }
    const uvec3 tri   = pagedProcessPrimitive(cl.y, primId);
    const uint corner = uint(gl_VertexIndex) - primId * 3u;
    const uint vIdx   = (corner == 0u) ? tri.x : ((corner == 1u) ? tri.y : tri.z);
    vec3 sn;
    const Vertex v = pagedPullVertexSmooth(cl.y, vIdx, sn);
    vec3 wPos = v.pos;
    vec3 wSmooth = sn;
    if(cl.x != 0xFFFFFFFFu) {
      Instance obj = pullInstance(cl.x);
      applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
      const vec3 wn = obj.mat * vec4(v.normal, 0.0);
      wPos    = obj.mat * vec4(v.pos, 1.0) + wn * obj.fatness;
      wSmooth = normalize(obj.mat * vec4(sn, 0.0));
      }
    const float dispCm = dispSampleOffsetCm(wPos, wSmooth, v.uv, texAnim, cl.z, b, max(scene.screenRes.y, 1.0));
    const vec4 pos4 = scene.viewProject * vec4(wPos + wSmooth * dispCm, 1.0);
    float clip[4];
    gl_Position = mapViewportOrthoVsm(vsm.pageList[cl.w], cl.w, pos4, clip);
    [[unroll]] for(int i = 0; i < 4; ++i)
      gl_ClipDistance[i] = clip[i];
    return;
    }

  const uint primId  = patchRec.y & 0x3Fu;
  const uint e01     = ((patchRec.y >> 6u) & 7u) + 1u;
  const uint e12     = ((patchRec.y >> 9u) & 7u) + 1u;
  const uint e20     = ((patchRec.y >> 12u) & 7u) + 1u;
  const uint N       = max(e01, max(e12, e20));

  const uint microId = uint(gl_VertexIndex) / 3u;
  if(microId >= N * N) {
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
    [[unroll]] for(int i = 0; i < 4; ++i)
      gl_ClipDistance[i] = -1.0;
    return;
    }

  vec3 p0, p1, p2, n0, n1, n2, sn0, sn1, sn2;
  vec2 uv0, uv1, uv2;
  loadBaseTriangle(cl, primId, p0, p1, p2, n0, n1, n2, sn0, sn1, sn2, uv0, uv1, uv2);

  const uvec3 mt     = dispMicroTriVerts(microId, N);
  const uint  corner = uint(gl_VertexIndex) - microId * 3u;
  const uint  vIdx   = (corner == 0u) ? mt.x : ((corner == 1u) ? mt.y : mt.z);
  const uvec2 ij     = dispVertToGrid(vIdx, N);

  vec3 wPos, wNorm, wSmooth;
  vec2 wUv;
  dispEvalGridAttr(ij, N, e01, e12, e20, p0, p1, p2, n0, n1, n2, sn0, sn1, sn2, uv0, uv1, uv2,
                   wPos, wNorm, wSmooth, wUv);

  const float dispCm = dispSampleOffsetCm(wPos, wSmooth, wUv, texAnim, cl.z, b, max(scene.screenRes.y, 1.0));
  vec4 pos4 = scene.viewProject * vec4(wPos + wSmooth * dispCm, 1.0);

  float clip[4];
  gl_Position = mapViewportOrthoVsm(vsm.pageList[cl.w], cl.w, pos4, clip);
  [[unroll]] for(int i = 0; i < 4; ++i)
    gl_ClipDistance[i] = clip[i];
  }
#elif defined(MULTIPATCH4)
// Nanite Phase 5.1 — 4x Multi-Patch Packed VSM Mesh Shader (N <= 4: <= 60 verts & <= 64 prims / WG).
out gl_MeshPerVertexEXT {
  invariant vec4 gl_Position;
  float gl_ClipDistance[4];
  } gl_MeshVerticesEXT[];

shared vec3 sMpP[4][3];
shared vec3 sMpN[4][3];
shared vec3 sMpSN[4][3];
shared vec2 sMpUv[4][3];
shared vec2 sMpTexAnim[4];
shared uint sMpBucketId[4];
shared uint sMpShadowPageId[4];
shared uint sMpPageData[4];
shared uint sMpE01[4];
shared uint sMpE12[4];
shared uint sMpE20[4];
shared uint sMpNMax[4];
shared uint sMpVCnt[4];
shared uint sMpMCnt[4];

void main() {
  const uint lane     = gl_LocalInvocationID.x;
  const uint grpIdx   = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x;
  const uint totalMp  = vsmDispPatchInd[11];
  const uint baseSlot = grpIdx * 4u;
  if(baseSlot >= totalMp) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }
  const uint activeSubs = min(4u, totalMp - baseSlot);
  const uint halfCap    = vsmDispPatches.length() >> 1u;

  if(lane < activeSubs) {
    const uvec2 patchRec = vsmDispPatches[halfCap + baseSlot + lane];
    const uvec4 cl       = vsmDispClusters[patchRec.x];
    const uint  primId   = patchRec.y & 0x3Fu;
    const uint  e01      = ((patchRec.y >> 6u) & 7u) + 1u;
    const uint  e12      = ((patchRec.y >> 9u) & 7u) + 1u;
    const uint  e20      = ((patchRec.y >> 12u) & 7u) + 1u;
    const uint  N        = min(max(e01, max(e12, e20)), 4u);

    sMpBucketId[lane]     = cl.z;
    sMpShadowPageId[lane] = cl.w;
    sMpPageData[lane]     = vsm.pageList[cl.w];
    sMpTexAnim[lane]      = dispTexAnim(bucket[cl.z], scene.tickCount32);
    sMpE01[lane]          = e01;
    sMpE12[lane]          = e12;
    sMpE20[lane]          = e20;
    sMpNMax[lane]         = N;
    sMpVCnt[lane]         = dispVertCount(N);
    sMpMCnt[lane]         = N * N;

    vec3 p0, p1, p2, n0, n1, n2, sn0, sn1, sn2;
    vec2 uv0, uv1, uv2;
    loadBaseTriangle(cl, primId, p0, p1, p2, n0, n1, n2, sn0, sn1, sn2, uv0, uv1, uv2);
    sMpP[lane][0]  = p0;  sMpP[lane][1]  = p1;  sMpP[lane][2]  = p2;
    sMpN[lane][0]  = n0;  sMpN[lane][1]  = n1;  sMpN[lane][2]  = n2;
    sMpSN[lane][0] = sn0; sMpSN[lane][1] = sn1; sMpSN[lane][2] = sn2;
    sMpUv[lane][0] = uv0; sMpUv[lane][1] = uv1; sMpUv[lane][2] = uv2;
    } else if(lane < 4u) {
    sMpVCnt[lane] = 0u;
    sMpMCnt[lane] = 0u;
    }
  barrier();

  const uint v0Cnt = sMpVCnt[0];
  const uint v1Cnt = sMpVCnt[1];
  const uint v2Cnt = sMpVCnt[2];
  const uint v3Cnt = sMpVCnt[3];
  const uint m0Cnt = sMpMCnt[0];
  const uint m1Cnt = sMpMCnt[1];
  const uint m2Cnt = sMpMCnt[2];
  const uint m3Cnt = sMpMCnt[3];
  const uint totalVerts = v0Cnt + v1Cnt + v2Cnt + v3Cnt;
  const uint totalPrims = m0Cnt + m1Cnt + m2Cnt + m3Cnt;
  SetMeshOutputsEXT(totalVerts, totalPrims);

  const uint sub     = lane >> 4u;
  const uint subLane = lane & 15u;
  if(sub < activeSubs) {
    const uint N  = sMpNMax[sub];
    const uint vb = (sub == 0u) ? 0u : ((sub == 1u) ? v0Cnt : ((sub == 2u) ? (v0Cnt + v1Cnt) : (v0Cnt + v1Cnt + v2Cnt)));
    const uint mb = (sub == 0u) ? 0u : ((sub == 1u) ? m0Cnt : ((sub == 2u) ? (m0Cnt + m1Cnt) : (m0Cnt + m1Cnt + m2Cnt)));
    if(subLane < sMpVCnt[sub]) {
      const uvec2 ij = dispVertToGrid(subLane, N);
      vec3 wPos, wNorm, wSmooth;
      vec2 wUv;
      dispEvalGridAttr(ij, N, sMpE01[sub], sMpE12[sub], sMpE20[sub],
                       sMpP[sub][0],  sMpP[sub][1],  sMpP[sub][2],
                       sMpN[sub][0],  sMpN[sub][1],  sMpN[sub][2],
                       sMpSN[sub][0], sMpSN[sub][1], sMpSN[sub][2],
                       sMpUv[sub][0], sMpUv[sub][1], sMpUv[sub][2],
                       wPos, wNorm, wSmooth, wUv);
      const uint bId = sMpBucketId[sub];
      const Bucket b = bucket[bId];
      const float dispCm = dispSampleOffsetCm(wPos, wSmooth, wUv, sMpTexAnim[sub], bId, b, max(scene.screenRes.y, 1.0));
      const vec4 pos4 = scene.viewProject * vec4(wPos + wSmooth * dispCm, 1.0);
      float clip[4];
      gl_MeshVerticesEXT[vb + subLane].gl_Position = mapViewportOrthoVsm(sMpPageData[sub], sMpShadowPageId[sub], pos4, clip);
      [[unroll]] for(int i = 0; i < 4; ++i)
        gl_MeshVerticesEXT[vb + subLane].gl_ClipDistance[i] = clip[i];
      }
    if(subLane < sMpMCnt[sub])
      gl_PrimitiveTriangleIndicesEXT[mb + subLane] = dispMicroTriVerts(subLane, N) + uvec3(vb);
    }
  }
#else
out gl_MeshPerVertexEXT {
  invariant vec4 gl_Position;
  float gl_ClipDistance[4];
  } gl_MeshVerticesEXT[];

shared vec3   sP[3];
shared vec3   sN[3];
shared vec3   sSN[3];
shared vec2   sUv[3];
shared vec2   sTexAnim;
shared mat4x3 sMat;
shared float  sFatness;
shared uint   sHasInst;
shared uint   sWholeCluster;
shared uint   sMeshletId;
shared uint   sBucketId;
shared uint   sShadowPageId;
shared uint   sPageData;
shared uint   sE01;
shared uint   sE12;
shared uint   sE20;
shared uint   sNMax;
shared uint   sVertCount;
shared uint   sMicroCount;

void main() {
  const uint lane     = gl_LocalInvocationID.x;
  const uint patchIdx = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x;
  if(patchIdx >= vsmDispPatchInd[7]) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }
  if(lane == 0u) {
    const uvec2 patchRec = vsmDispPatches[patchIdx];
    const uvec4 cl       = vsmDispClusters[patchRec.x];
    sMeshletId    = cl.y;
    sBucketId     = cl.z;
    sShadowPageId = cl.w;
    sPageData     = vsm.pageList[cl.w];
    sTexAnim      = dispTexAnim(bucket[cl.z], scene.tickCount32);

    if(patchRec.y == DISP_PATCH_WHOLE_CLUSTER) {
      const uvec2 counts = pagedProcessMeshlet(cl.y);
      sWholeCluster = 1u;
      sVertCount    = min(counts.x, 64u);
      sMicroCount   = min(counts.y, 64u);
      if(cl.x != 0xFFFFFFFFu) {
        Instance obj = pullInstance(cl.x);
        applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
        sMat     = obj.mat;
        sFatness = obj.fatness;
        sHasInst = 1u;
        } else {
        sMat     = mat4x3(1.0);
        sFatness = 0.0;
        sHasInst = 0u;
        }
      } else {
      const uint primId = patchRec.y & 0x3Fu;
      const uint e01    = ((patchRec.y >> 6u) & 7u) + 1u;
      const uint e12    = ((patchRec.y >> 9u) & 7u) + 1u;
      const uint e20    = ((patchRec.y >> 12u) & 7u) + 1u;
      const uint N      = max(e01, max(e12, e20));

      sWholeCluster = 0u;
      sE01          = e01;
      sE12          = e12;
      sE20          = e20;
      sNMax         = N;
      sVertCount    = dispVertCount(N);
      sMicroCount   = N * N;

      vec3 p0, p1, p2, n0, n1, n2, sn0, sn1, sn2;
      vec2 uv0, uv1, uv2;
      loadBaseTriangle(cl, primId, p0, p1, p2, n0, n1, n2, sn0, sn1, sn2, uv0, uv1, uv2);
      sP[0]  = p0;  sP[1]  = p1;  sP[2]  = p2;
      sN[0]  = n0;  sN[1]  = n1;  sN[2]  = n2;
      sSN[0] = sn0; sSN[1] = sn1; sSN[2] = sn2;
      sUv[0] = uv0; sUv[1] = uv1; sUv[2] = uv2;
      }
    }
  barrier();

  const uint vertCount  = sVertCount;
  const uint microCount = sMicroCount;
  SetMeshOutputsEXT(vertCount, microCount);

  if(sWholeCluster != 0u) {
    if(lane < vertCount) {
      vec3 sn;
      const Vertex v = pagedPullVertexSmooth(sMeshletId, lane, sn);
      vec3 wPos = v.pos;
      vec3 wSmooth = sn;
      if(sHasInst != 0u) {
        const vec3 wn = sMat * vec4(v.normal, 0.0);
        wPos    = sMat * vec4(v.pos, 1.0) + wn * sFatness;
        wSmooth = normalize(sMat * vec4(sn, 0.0));
        }
      const Bucket b = bucket[sBucketId];
      const float dispCm = dispSampleOffsetCm(wPos, wSmooth, v.uv, sTexAnim, sBucketId, b, max(scene.screenRes.y, 1.0));
      const vec4 pos4 = scene.viewProject * vec4(wPos + wSmooth * dispCm, 1.0);
      float clip[4];
      gl_MeshVerticesEXT[lane].gl_Position = mapViewportOrthoVsm(sPageData, sShadowPageId, pos4, clip);
      [[unroll]] for(int i = 0; i < 4; ++i)
        gl_MeshVerticesEXT[lane].gl_ClipDistance[i] = clip[i];
      }
    if(lane < microCount)
      gl_PrimitiveTriangleIndicesEXT[lane] = pagedProcessPrimitive(sMeshletId, lane);
    return;
    }

  const uint N = sNMax;
  if(lane < vertCount) {
    const uvec2 ij = dispVertToGrid(lane, N);
    vec3 wPos, wNorm, wSmooth;
    vec2 wUv;
    dispEvalGridAttr(ij, N, sE01, sE12, sE20,
                     sP[0], sP[1], sP[2], sN[0], sN[1], sN[2],
                     sSN[0], sSN[1], sSN[2], sUv[0], sUv[1], sUv[2],
                     wPos, wNorm, wSmooth, wUv);
    const Bucket b = bucket[sBucketId];
    const float dispCm = dispSampleOffsetCm(wPos, wSmooth, wUv, sTexAnim, sBucketId, b, max(scene.screenRes.y, 1.0));
    const vec4 pos4 = scene.viewProject * vec4(wPos + wSmooth * dispCm, 1.0);
    float clip[4];
    gl_MeshVerticesEXT[lane].gl_Position = mapViewportOrthoVsm(sPageData, sShadowPageId, pos4, clip);
    [[unroll]] for(int i = 0; i < 4; ++i)
      gl_MeshVerticesEXT[lane].gl_ClipDistance[i] = clip[i];
    }
  if(lane < microCount)
    gl_PrimitiveTriangleIndicesEXT[lane] = dispMicroTriVerts(lane, N);
  }
#endif
