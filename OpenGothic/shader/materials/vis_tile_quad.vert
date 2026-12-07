#version 450

#extension GL_ARB_separate_shader_objects : enable

// Nanite Phase 5.4 — Hierarchical Tile Quad Vertex Shader for Binned VisBuffer Resolve.
// Expands each tile in tileCoords[binOffset + gl_InstanceIndex] (16x16, 32x32, or 64x64 px)
// into a screen-space quad (2 triangles, 6 vertices) clamped to the viewport.
layout(binding = 18, std430) readonly buffer VisTileCoords { uint tileCoords[]; };

layout(push_constant, std430) uniform UboPush {
  uint screenW;
  uint screenH;
  uint swEnabled;
  uint binOffset;
  } push;

const vec2 kQuadCorner[6] = vec2[6](
  vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(0.0, 1.0),
  vec2(1.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
);

void main() {
  const uint  packed  = tileCoords[push.binOffset + uint(gl_InstanceIndex)];
  const uint  tx16    = packed & 0x3FFu;
  const uint  ty16    = (packed >> 10u) & 0x3FFu;
  const uint  sizePx  = 16u << ((packed >> 20u) & 3u);
  const float x0      = float(tx16 * 16u);
  const float y0      = float(ty16 * 16u);
  const float x1      = min(x0 + float(sizePx), float(push.screenW));
  const float y1      = min(y0 + float(sizePx), float(push.screenH));
  const vec2  c       = kQuadCorner[gl_VertexIndex % 6];
  const vec2  px      = mix(vec2(x0, y0), vec2(x1, y1), c);
  const vec2  ndc     = (px / vec2(float(push.screenW), float(push.screenH))) * 2.0 - 1.0;
  gl_Position         = vec4(ndc, 0.0, 1.0);
  }
