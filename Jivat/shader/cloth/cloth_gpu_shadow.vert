#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "cloth/cloth_gpu_common.glsl"

// Shadow-map vertex shader for ClothGpu: renders animated cloth shadows into sun shadow cascades.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer ClothInstances {
  ClothInstanceGpu instances[];
  };
layout(binding = 2, std430) readonly buffer ClothState {
  vec4 state[];
  };

layout(push_constant, std430) uniform Push {
  uint instId;
  uint maxVerts;
  } push;

out gl_PerVertex {
  vec4 gl_Position;
  };

void main() {
  const ClothInstanceGpu inst = instances[push.instId];
  const uint cols   = clamp(inst.grid.x, 2u, ClothGpuMaxGridSide);
  const uint rows   = clamp(inst.grid.y, 2u, ClothGpuMaxGridSide);
  const uint base   = inst.grid.z;

  const uint quadsX = cols - 1u;
  const uint quadId = uint(gl_VertexIndex) / 6u;
  const uint triV   = uint(gl_VertexIndex) - quadId * 6u;
  const uint qr     = quadId / quadsX;
  const uint qc     = quadId - qr * quadsX;

  const uvec2 cornerOff[6] = uvec2[6](
    uvec2(0u, 0u), uvec2(1u, 0u), uvec2(0u, 1u),
    uvec2(0u, 1u), uvec2(1u, 0u), uvec2(1u, 1u)
    );
  const uint c = min(qc + cornerOff[triV].x, cols - 1u);
  const uint r = min(qr + cornerOff[triV].y, rows - 1u);
  const uint v = r * cols + c;

  const vec3 wPos = state[base + v].xyz;
  gl_Position     = scene.viewProject * vec4(wPos, 1.0);
  }
