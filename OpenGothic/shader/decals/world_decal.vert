#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "decals/world_decal.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer Decals {
  WorldDecalGpu decals[];
  };
layout(push_constant, std140) uniform Push {
  vec3 originLwc;
  uint baseIndex;
  } push;

layout(location = 0) flat out uint outDecalIdx;

out gl_PerVertex {
  vec4 gl_Position;
  };

// 12 triangles of unit cube [-1, 1]^3, wound so inner faces face the camera (works when camera is inside box too).
const int cubeIndex[36] = int[](
  0,2,1, 1,2,3,  4,5,6, 5,7,6,
  0,1,4, 1,5,4,  2,6,3, 3,6,7,
  0,4,2, 2,4,6,  1,3,5, 3,7,5);

void main() {
  const uint idx = push.baseIndex + uint(gl_InstanceIndex);
  const WorldDecalGpu d = decals[idx];
  const int  v      = cubeIndex[gl_VertexIndex];
  const vec3 corner = vec3((v & 1) != 0 ? 1.0 : -1.0,
                           (v & 2) != 0 ? 1.0 : -1.0,
                           (v & 4) != 0 ? 1.0 : -1.0);
  const vec3 world = d.centerFade.xyz
                   + corner.x * d.axisU.xyz
                   + corner.y * d.axisV.xyz
                   + corner.z * d.axisW.xyz;
  outDecalIdx = idx;
  gl_Position = scene.viewProject * vec4(world, 1.0);
  }
