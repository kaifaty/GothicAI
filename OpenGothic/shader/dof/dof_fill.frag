#version 450
#extension GL_ARB_separate_shader_objects : enable

// Pass 4 (half-res): 3x3 tent filter (Jimenez 2014 bokeh fill) smoothing any inter-ring stepping
// on bright HDR bokeh highlights without hurting edge separation.
layout(binding = 0) uniform sampler2D farSrc;
layout(binding = 1) uniform sampler2D nearSrc;

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec4 outFar;
layout(location = 1) out vec4 outNear;

void main() {
  const vec2 invSize = 1.0 / vec2(textureSize(farSrc, 0));
  // 4 bilinear taps at (+-0.5, +-0.5) texels perform an exact 3x3 tent filter in 4 texture fetches.
  const vec2 o0 = vec2(-0.5, -0.5) * invSize;
  const vec2 o1 = vec2( 0.5, -0.5) * invSize;
  const vec2 o2 = vec2(-0.5,  0.5) * invSize;
  const vec2 o3 = vec2( 0.5,  0.5) * invSize;

  outFar = 0.25 * (
      textureLod(farSrc, uv + o0, 0) +
      textureLod(farSrc, uv + o1, 0) +
      textureLod(farSrc, uv + o2, 0) +
      textureLod(farSrc, uv + o3, 0));

  outNear = 0.25 * (
      textureLod(nearSrc, uv + o0, 0) +
      textureLod(nearSrc, uv + o1, 0) +
      textureLod(nearSrc, uv + o2, 0) +
      textureLod(nearSrc, uv + o3, 0));
  }
