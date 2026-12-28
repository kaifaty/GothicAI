#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "cloth/cloth_gpu_common.glsl"

// Vertex-pulling G-buffer vertex shader for ClothGpu (zero VBO, zero IBO, Vulkan + Metal).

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

layout(location = 0) out vec3      outNormal;
layout(location = 1) out vec2      outUv;
layout(location = 2) out vec4      outColorMain; // rgb: albedo, a: roughness
layout(location = 3) out vec4      outColorTrim; // rgb: trim, a: burnMask
layout(location = 4) out vec3      outPrevStatic;
layout(location = 5) out vec3      outPrevDelta;
layout(location = 6) out vec3      outWorldPos;
layout(location = 7) out flat vec2 outSeedFrost; // x: seed01, y: frost

out gl_PerVertex {
  vec4 gl_Position;
  };

void main() {
  const ClothInstanceGpu inst = instances[push.instId];
  const uint cols  = clamp(inst.grid.x, 2u, ClothGpuMaxGridSide);
  const uint rows  = clamp(inst.grid.y, 2u, ClothGpuMaxGridSide);
  const uint base  = inst.grid.z;
  const uint maxV  = push.maxVerts;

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

  const vec3 wPos     = state[base + v].xyz;
  const vec3 prevWPos = state[2u * maxV + base + v].xyz;

  // Smooth vertex normal from neighboring grid vertices
  const uint cL = (c > 0u) ? (c - 1u) : c;
  const uint cR = (c + 1u < cols) ? (c + 1u) : c;
  const uint rU = (r > 0u) ? (r - 1u) : r;
  const uint rD = (r + 1u < rows) ? (r + 1u) : r;
  const vec3 dU = state[base + r * cols + cR].xyz - state[base + r * cols + cL].xyz;
  const vec3 dV = state[base + rD * cols + c].xyz - state[base + rU * cols + c].xyz;
  vec3       n  = cross(dU, dV);
  const float nLen = length(n);
  n = (nLen > 1e-5) ? (n / nLen) : vec3(0.0, 1.0, 0.0);

  const vec4 clip = scene.viewProject * vec4(wPos, 1.0);
  gl_Position     = clip;

  if(scene.motionVectors != 0u) {
    outPrevStatic = (scene.reprojectClip * clip).xyw;
    outPrevDelta  = (scene.viewProjectPrev * vec4(prevWPos - wPos, 0.0)).xyw;
    } else {
    outPrevStatic = vec3(0.0, 0.0, 1.0);
    outPrevDelta  = vec3(0.0);
    }

  outNormal    = n;
  outUv        = vec2(float(c) / float(max(cols - 1u, 1u)),
                      float(r) / float(max(rows - 1u, 1u)));
  outColorMain = inst.colorMain;
  outColorTrim = inst.colorTrim;
  outWorldPos  = wPos;
  outSeedFrost = vec2(float(inst.capInfo.y & 0xFFFFu) * (1.0 / 65536.0), inst.windFade.w);
  }
