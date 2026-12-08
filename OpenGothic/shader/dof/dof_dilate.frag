#version 450
#extension GL_ARB_separate_shader_objects : enable

// Pass 2 (half-res, separable H + V): dilates near-field CoC (negative values -> min filter)
// so out-of-focus foreground shoulders can softly feather over the sharp speaker.
layout(push_constant, std140) uniform Push {
  ivec2 dir;
  int   radius;
  int   pad0;
  } push;

layout(binding = 0) uniform sampler2D cocSrc;

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec2 outNearCoc;

void main() {
  const ivec2 size = textureSize(cocSrc, 0);
  const ivec2 px   = ivec2(gl_FragCoord.xy);
  const int   rad  = clamp(push.radius, 1, 6);

  float minNear = 0.0;
  for(int i = -rad; i <= rad; ++i) {
    const ivec2 p = clamp(px + push.dir * i, ivec2(0), size - ivec2(1));
    minNear = min(minNear, texelFetch(cocSrc, p, 0).r);
    }
  outNearCoc = vec2(minNear, 0.0);
  }
