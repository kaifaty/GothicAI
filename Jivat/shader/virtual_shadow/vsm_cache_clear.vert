#version 450

#extension GL_GOOGLE_include_directive    : enable
#extension GL_ARB_separate_shader_objects : enable

#include "virtual_shadow/vsm_common.glsl"

// Instanced depth-clear quad for dirty 128x128 tiles in staticPageData (0 triangles on cache hit).
layout(binding = 0, std430) readonly buffer DirtySlotBuf { uint dirtySlots[]; };

out gl_PerVertex {
  vec4 gl_Position;
  };

const vec2 kQuad[6] = vec2[6](
  vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
  vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
  );

void main() {
  const uint  slot = dirtySlots[uint(gl_InstanceIndex)];
  const ivec2 tile = unpackVsmPageId(slot);
  const vec2  uv   = (vec2(tile) + kQuad[uint(gl_VertexIndex) % 6u]) / float(VSM_PAGE_PER_ROW);
  gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
  }
