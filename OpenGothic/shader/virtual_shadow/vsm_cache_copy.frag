#version 450

#extension GL_GOOGLE_include_directive    : enable
#extension GL_ARB_separate_shader_objects : enable
#extension GL_EXT_samplerless_texture_functions : enable

#include "virtual_shadow/vsm_common.glsl"

layout(binding = 1) uniform texture2D staticPageData;

layout(location = 0) flat in ivec2 srcTileOrigin;
layout(location = 1) flat in ivec2 dstTileOrigin;

void main() {
  const ivec2 local = clamp(ivec2(gl_FragCoord.xy) - dstTileOrigin, ivec2(0), ivec2(VSM_PAGE_SIZE - 1));
  gl_FragDepth = texelFetch(staticPageData, srcTileOrigin + local, 0).r;
  }
