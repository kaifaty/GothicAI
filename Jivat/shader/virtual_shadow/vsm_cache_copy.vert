#version 450

#extension GL_GOOGLE_include_directive    : enable
#extension GL_ARB_separate_shader_objects : enable

#include "virtual_shadow/vsm_common.glsl"

// Instanced 128x128 tile copy from staticPageData -> per-frame pageData (exact integer texel coords).
layout(binding = 0, std430) readonly buffer CopyPairBuf { uvec2 copyPairs[]; }; // x: static tile | depth steps << 16

out gl_PerVertex {
  vec4 gl_Position;
  };
layout(location = 0) flat out ivec2 srcTileOrigin;
layout(location = 1) flat out ivec2 dstTileOrigin;
layout(location = 2) flat out float depthShift;

const vec2 kQuad[6] = vec2[6](
  vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
  vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
  );

void main() {
  const uvec2 pair    = copyPairs[uint(gl_InstanceIndex)];
  const ivec2 srcTile = unpackVsmPageId(pair.x & 0xFFFFu);
  const ivec2 dstTile = unpackVsmPageId(pair.y);
  const vec2  uv      = (vec2(dstTile) + kQuad[uint(gl_VertexIndex) % 6u]) / float(VSM_PAGE_PER_ROW);
  srcTileOrigin = srcTile * VSM_PAGE_SIZE;
  dstTileOrigin = dstTile * VSM_PAGE_SIZE;
  depthShift    = float(int(pair.x) >> 16)/VSM_DEPTH_STEPS;
  gl_Position   = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
  }
