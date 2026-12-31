#version 460
#extension GL_GOOGLE_include_directive : require
#include "shade.glsl"
layout(binding=4) uniform sampler2D shadow;
layout(location=0) in vec3 n;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 color;
layout(location=3) in vec3 light;
layout(location=0) out vec4 dst;
void main(){
  float s=texture(shadow,light.xy*.5+.5).r+.0015<light.z ? .38 : 1;
  dst=shade(n,uv,color,s);
}
