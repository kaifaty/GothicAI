#version 460
#extension GL_GOOGLE_include_directive : require
layout(push_constant) uniform Push { mat4 view; mat4 sun; } pc;
layout(constant_id=0) const uint stride=9u;
layout(std430,binding=1) readonly buffer Vbo { uint v[]; };
#include "vertex.glsl"
layout(location=0) out vec3 n;
layout(location=1) out vec2 uv;
layout(location=2) out vec4 color;
layout(location=3) out vec3 light;
void main(){
  Vertex x=pull(gl_VertexIndex);
  gl_Position=pc.view*vec4(x.pos,1);
  n=x.normal;uv=x.uv;color=x.color;
  light=(pc.sun*vec4(x.pos,1)).xyz;
}
