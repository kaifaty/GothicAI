#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : enable
#extension GL_EXT_control_flow_attributes : enable

#include "common.glsl"
#include "scene.glsl"

#if !defined(GL_VERTEX_SHADER)
#extension GL_EXT_mesh_shader : enable
layout(local_size_x = 64) in;
layout(triangles, max_vertices = 64, max_primitives = 64) out;
#endif

// Stage A2 (Nanite Skinned Meshes) — HW Mesh / Vertex Rasterizer for pre-skinned VisBuffer clusters.
// Reads compact 32-byte world-space positions from skinnedVerts[] (zero bone/DQS math here) and emits
// visClusterAndPrim with VIS_ID_SKINNED_BIT (0x20000000u). Pairs with vis_hw_raster64*.frag on Vulkan
// and vis_hw_raster_skin_att*.frag on Metal 32-bit.
layout(binding = 0, std140) uniform           UboScene       { SceneDesc scene;             };
layout(binding = 1, std430) readonly  buffer  SkinClusterBuf { uvec4     skinnedClusters[]; };
layout(binding = 2, std430) readonly  buffer  SkinVertBuf    { uvec4     skinnedVerts[];    };
layout(binding = 3, std430) readonly  buffer  SkinHwListBuf  { uint      skinHwList[];      };
layout(binding = 4, std430) readonly  buffer  Ibo            { uint      indexes[];         } ibo[];
#if !defined(GL_VERTEX_SHADER)
layout(binding = 9, std430) readonly  buffer  SkinIndBuf     { uint      skinDrawInd[];     };
#endif

layout(push_constant, std430) uniform UboPush {
  uint clusterOffset;
  uint screenW;
  uint screenH;
  uint clusterCount; // low 8 bits: indirect count word (11); bit 8: swActive32 (Metal)
  } push;

const uint VIS_ID_SKINNED_BIT = 0x20000000u;
const uint MaxVert = 64u;
const uint MaxPrim = 64u;

uvec3 pullSkinPrimitive(const uint meshletId, const uint bucketId, const uint primId) {
  nonuniformEXT uint bi = bucketId;
  const uint bits = ibo[bi].indexes[meshletId * MaxPrim + primId];
  return uvec3(bits & 0xFFu, (bits >> 8u) & 0xFFu, (bits >> 16u) & 0xFFu);
  }

vec3 pullSkinnedPos(const uint skinIdx, const uint vertId) {
  const uvec4 v0 = skinnedVerts[(skinIdx * MaxVert + vertId) * 2u];
  return vec3(uintBitsToFloat(v0.x), uintBitsToFloat(v0.y), uintBitsToFloat(v0.z));
  }

#if defined(GL_VERTEX_SHADER)
out gl_PerVertex {
  invariant vec4 gl_Position;
  };
layout(location = 0) flat out uint visClusterAndPrim;

void main() {
  const uint  skinIdx   = skinHwList[uint(gl_InstanceIndex)];
  const uvec4 cl        = skinnedClusters[skinIdx];
  const uint  primCount = (cl.w >> 8u) & 0xFFu;
  const uint  primId    = uint(gl_VertexIndex) / 3u;
  if(primId >= primCount) {
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
    visClusterAndPrim = 0u;
    return;
    }
  const uvec3 tri    = pullSkinPrimitive(cl.y, cl.z, primId);
  const uint  corner = uint(gl_VertexIndex) - primId * 3u;
  const uint  vertId = corner == 0u ? tri.x : (corner == 1u ? tri.y : tri.z);
  const vec3  pos    = pullSkinnedPos(skinIdx, vertId);
  gl_Position        = scene.viewProject * vec4(pos, 1.0);
  visClusterAndPrim  = VIS_ID_SKINNED_BIT | ((skinIdx + 1u) << 7u) | (primId & 0x3Fu);
  }
#else
out gl_MeshPerVertexEXT {
  invariant vec4 gl_Position;
  } gl_MeshVerticesEXT[];
layout(location = 0) perprimitiveEXT flat out uint visClusterAndPrim[];

void main() {
  const uint workIdx = gl_WorkGroupID.y * 32768u + gl_WorkGroupID.x;
  const uint hwLimit = skinDrawInd[push.clusterCount & 0xFFu];
  if(workIdx >= hwLimit) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }
  const uint  skinIdx   = skinHwList[workIdx];
  const uvec4 cl        = skinnedClusters[skinIdx];
  const uint  vertCount = min(cl.w & 0xFFu, MaxVert);
  const uint  primCount = min((cl.w >> 8u) & 0xFFu, MaxPrim);
  SetMeshOutputsEXT(vertCount, primCount);

  const uint lane = gl_LocalInvocationID.x;
  if(lane < vertCount) {
    const vec3 pos = pullSkinnedPos(skinIdx, lane);
    gl_MeshVerticesEXT[lane].gl_Position = scene.viewProject * vec4(pos, 1.0);
    }
  if(lane < primCount) {
    gl_PrimitiveTriangleIndicesEXT[lane] = pullSkinPrimitive(cl.y, cl.z, lane);
    visClusterAndPrim[lane] = VIS_ID_SKINNED_BIT | ((skinIdx + 1u) << 7u) | (lane & 0x3Fu);
    }
  }
#endif
