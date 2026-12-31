struct Vertex {vec3 pos; vec3 normal; vec2 uv; vec4 color;};
vec3 decode(uint bits) {
  if(bits==0x80008000u) return vec3(0);
  vec2 e=unpackSnorm2x16(bits);
  vec3 n=vec3(e,1.0-abs(e.x)-abs(e.y));
  if(n.z<0.0) n.xy=(1.0-abs(n.yx))*vec2(n.x>=0.0?1:-1,n.y>=0.0?1:-1);
  return normalize(n);
}
Vertex pull(uint i) {
  uint b=i*stride;
  Vertex x;
  x.pos=uintBitsToFloat(uvec3(v[b],v[b+1],v[b+2]));
  if(stride==7u) x.normal=decode(v[b+3]);
  else x.normal=uintBitsToFloat(uvec3(v[b+3],v[b+4],v[b+5]));
  x.uv=uintBitsToFloat(uvec2(v[b+stride-3],v[b+stride-2]));
  x.color=unpackUnorm4x8(v[b+stride-1]);
  return x;
}
#include "shade.glsl"
