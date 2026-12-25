#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_control_flow_attributes : enable

#include "common.glsl"
#include "scene.glsl"

#if !defined(GL_VERTEX_SHADER)
#extension GL_EXT_mesh_shader : enable
layout(local_size_x = 64) in;
layout(triangles, max_vertices = 64, max_primitives = 64) out;
#endif

// Shared binding layout for VisBuffer HW rasterization (Step 2.1).
layout(binding = 0, std140) uniform           UboScene     { SceneDesc scene;              };
layout(binding = 1, std430) readonly  buffer  VisPayBuf    { uvec4     visPayload[];       };
layout(binding = 2, std430) readonly  buffer  Mem          { uint      instanceMem[];      };
layout(binding = 3, std140) readonly  buffer  Bbo          { Bucket    bucket[];           };
layout(binding = 4, std430) readonly  buffer  PoolWordsBuf { uint      clusterPageWords[]; };
layout(binding = 6, std430) readonly  buffer  VisIdxBuf       { uint      visIndexLists[];    };
layout(binding = 7, std430) readonly  buffer  TreePoseMetaBuf { uvec4     treePoseMeta[];     };
layout(binding = 8, std430) readonly  buffer  TreePoseBuf     { vec4      treePosesRaw[];     };
#if !defined(GL_VERTEX_SHADER)
layout(binding = 9, std430) readonly  buffer  VisIndBuf       { uint      visDrawIndirect[];  };
#endif

layout(push_constant, std430) uniform UboPush {
  uint clusterOffset;
  uint screenW;
  uint screenH;
  uint clusterCount;
  } push;

struct Vertex {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  uint color;
  };

#define MESH_TYPE 1
#define T_LANDSCAPE 0
#define T_OBJ 1
#define SHOOT_BINDING 13
#include "materials/cluster_page_decode.glsl"
#define VIS_TREE_HAS_POSE_BUFFERS 1
#include "materials/vis_tree_deform.glsl"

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

#if defined(GL_VERTEX_SHADER)
out gl_PerVertex {
  invariant vec4 gl_Position;
  };
layout(location = 0) flat out uint visClusterAndPrim;
#if defined(ATEST)
layout(location = 1) out vec2 visUv;
layout(location = 2) flat out uint visBucketId;
#endif

void main() {
  const uint visClusterIdx = visIndexLists[push.clusterOffset + uint(gl_InstanceIndex)];
  const uvec4 cl = visPayload[visClusterIdx];
  const uvec2 counts = pagedProcessMeshlet(cl.y);
  const uint primId = uint(gl_VertexIndex) / 3u;
  if(primId >= counts.y) {
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
    visClusterAndPrim = 0u;
#if defined(ATEST)
    visUv = vec2(0.0);
    visBucketId = 0u;
#endif
    return;
    }
  const uvec3 tri = pagedProcessPrimitive(cl.y, primId);
  const uint corner = uint(gl_VertexIndex) - primId * 3u;
  const uint vertId = corner == 0u ? tri.x : (corner == 1u ? tri.y : tri.z);
  if(cl.x == 0xFFFFFFFFu) {
#if defined(ATEST)
    Vertex v = pagedPullVertex(cl.y, vertId);
    gl_Position = scene.viewProject * vec4(v.pos, 1.0);
    visUv = v.uv;
#else
    gl_Position = scene.viewProject * vec4(pagedPullPosition(cl.y, vertId), 1.0);
#endif
    } else {
    const uint rigPoseRef = cl.w >> 8u;
    Instance obj = pullInstance(cl.x);
    applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    if(rigPoseRef == 0u && obj.fatness == 0.0 && (bucket[cl.z].flags & BK_FOLIAGE) == 0u) {
#if defined(ATEST)
      Vertex v = pagedPullVertex(cl.y, vertId);
      const vec3 pos = obj.mat * vec4(v.pos, 1.0);
      gl_Position = scene.viewProject * vec4(pos, 1.0);
      visUv = v.uv;
#else
      const vec3 pos = obj.mat * vec4(pagedPullPosition(cl.y, vertId), 1.0);
      gl_Position = scene.viewProject * vec4(pos, 1.0);
#endif
      } else {
      uint packedSkin;
      Vertex v = pagedPullVertexSkinned(cl.y, vertId, packedSkin);
      visDeformTreeVertex(v.pos, v.normal, v.color, packedSkin, bucket[cl.z], obj.mat, rigPoseRef, false);
      const vec3 worldNormal = obj.mat * vec4(v.normal, 0.0);
      const vec3 pos = obj.mat * vec4(v.pos, 1.0) + worldNormal * obj.fatness;
      gl_Position = scene.viewProject * vec4(pos, 1.0);
#if defined(ATEST)
      visUv = v.uv;
#endif
      }
    }
  visClusterAndPrim = ((visClusterIdx + 1u) << 7u) | (primId & 0x3Fu);
#if defined(ATEST)
  visBucketId = cl.z;
#endif
  }
#else
out gl_MeshPerVertexEXT {
  invariant vec4 gl_Position;
  } gl_MeshVerticesEXT[];
layout(location = 0) perprimitiveEXT flat out uint visClusterAndPrim[];
#if defined(ATEST)
layout(location = 1) out vec2 visUv[];
layout(location = 2) perprimitiveEXT flat out uint visBucketId[];
#else
shared vec3  shootClip[64];
shared float shootSide;
#endif

void main() {
  const uint workIdx = gl_WorkGroupID.y * 32768u + gl_WorkGroupID.x;
  const uint hwLimit = visDrawIndirect[push.clusterCount & 0xFFu];
  if(workIdx >= hwLimit) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }
  const uint visClusterIdx = visIndexLists[push.clusterOffset + workIdx];
  const uvec4 cl = visPayload[visClusterIdx];
  const uvec2 counts = pagedProcessMeshlet(cl.y);
  const uint vertCount = min(counts.x, 64u);
  const uint primCount = min(counts.y, 64u);
  SetMeshOutputsEXT(vertCount, primCount);

  const uint lane = gl_LocalInvocationID.x;
  if(lane < vertCount) {
    if(cl.x == 0xFFFFFFFFu) {
#if defined(ATEST)
      Vertex v = pagedPullVertex(cl.y, lane);
      gl_MeshVerticesEXT[lane].gl_Position = scene.viewProject * vec4(v.pos, 1.0);
      visUv[lane] = v.uv;
#else
      gl_MeshVerticesEXT[lane].gl_Position = scene.viewProject * vec4(pagedPullPosition(cl.y, lane), 1.0);
#endif
      } else {
      const uint rigPoseRef = cl.w >> 8u;
      Instance obj = pullInstance(cl.x);
      applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
      if(rigPoseRef == 0u && obj.fatness == 0.0 && (bucket[cl.z].flags & BK_FOLIAGE) == 0u) {
#if defined(ATEST)
        Vertex v = pagedPullVertex(cl.y, lane);
        const vec3 pos = obj.mat * vec4(v.pos, 1.0);
        gl_MeshVerticesEXT[lane].gl_Position = scene.viewProject * vec4(pos, 1.0);
        visUv[lane] = v.uv;
#else
        const vec3 pos = obj.mat * vec4(pagedPullPosition(cl.y, lane), 1.0);
        gl_MeshVerticesEXT[lane].gl_Position = scene.viewProject * vec4(pos, 1.0);
#endif
        } else {
        uint packedSkin;
        Vertex v = pagedPullVertexSkinned(cl.y, lane, packedSkin);
        visDeformTreeVertex(v.pos, v.normal, v.color, packedSkin, bucket[cl.z], obj.mat, rigPoseRef, false);
        const vec3 worldNormal = obj.mat * vec4(v.normal, 0.0);
        const vec3 pos = obj.mat * vec4(v.pos, 1.0) + worldNormal * obj.fatness;
        gl_MeshVerticesEXT[lane].gl_Position = scene.viewProject * vec4(pos, 1.0);
#if defined(ATEST)
        visUv[lane] = v.uv;
#endif
        }
      }
    }
#if !defined(ATEST)
  // Shoots come through the two-sided queue. Half of a closed needle faces away, and the triangles are what this pass
  // costs near a tree. A mirrored placement swaps the sides.
  const bool closed = cl.x != 0xFFFFFFFFu && isShootId(cl.y) && isClosedShoot(cl.y);
  if(closed) {
    if(lane < vertCount)
      shootClip[lane] = gl_MeshVerticesEXT[lane].gl_Position.xyw;
    if(lane == 0u)
      shootSide = determinant(mat3(pullInstance(cl.x).mat)) * determinant(shootBasis(shootPlacement(cl.y)));
    barrier();
    }
#endif
  if(lane < primCount) {
    const uvec3 tri = pagedProcessPrimitive(cl.y, lane);
    gl_PrimitiveTriangleIndicesEXT[lane] = tri;
#if !defined(ATEST)
    // The sign of the homogeneous determinant is the facing, also for a triangle cut by w=0 (main.vert).
    const float facing = closed ? dot(shootClip[tri.x], cross(shootClip[tri.y], shootClip[tri.z])) : 0.0;
    gl_MeshPrimitivesEXT[lane].gl_CullPrimitiveEXT = shootSide < 0.0 ? facing < 0.0 : facing > 0.0;
#endif
    visClusterAndPrim[lane] = ((visClusterIdx + 1u) << 7u) | (lane & 0x3Fu);
#if defined(ATEST)
    visBucketId[lane] = cl.z;
#endif
    }
  }
#endif
