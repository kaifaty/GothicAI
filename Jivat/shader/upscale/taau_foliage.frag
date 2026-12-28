#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "common.glsl"

// Leaves, needles and grass of the G-buffer for our own temporal upscale (taau_prepare.frag). Kept in a texture of
// its own, because the water pass clears the hint bits before the upscale runs.

layout(binding = 0) uniform sampler2D gbufDiffuse;

layout(location = 0) out float outFoliage;

void main() {
  const float hint = texelFetch(gbufDiffuse, ivec2(gl_FragCoord.xy), 0).a;
  outFoliage = (isGBufFoliage(hint) || isGBufCrown(hint)) ? 1.0 : 0.0;
  }
