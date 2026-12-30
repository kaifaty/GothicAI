#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

// A tile of the solver's water, 4 m wide (graphics/watersolver.h).

#include "scene.glsl"
#include "water_surface.glsl"

layout(push_constant, std430) uniform Push {
  ivec2 origin;
  vec2  focus;
  uint  density;
  } push;

layout(binding = 0,  std140) uniform UboScene { SceneDesc scene; };
layout(binding = 1,  std430) readonly buffer Tiles { uint tiles[]; };
layout(binding = 17) uniform sampler2D surfaceMap;

#include "gerstner_wave.glsl"

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec2 outFall; // under the highest and over the lowest water next to it, cm

vec2 heightWave(ivec2 p) { return texelFetch(surfaceMap, p & (SurfaceGrid-1), 0).xz; }

vec3 placed(ivec2 p, vec2 h) {
  vec3 pos = vec3((vec2(p)+0.5)*SurfaceCellCm, h.x).xzy;
  if(h.y>0.5)
    pos += wave(pos, 0.0, waveIterationsLow, waveAmplitude(h.y)).offset;
  return pos;
  }

float turned(ivec2 p, vec2 range) {
  const vec2 d = abs((vec2(p)+0.5)*(SurfaceCellCm*0.01) - push.focus);
  return clamp((max(d.x,d.y)-range.x)/(range.y-range.x), 0.0, 1.0);
  }

// The two points of the next grid that p lies between, p-e and p+e; 0 where p is one of them.
ivec2 between(ivec2 p, int stride) {
  const ivec2 odd = ((p-push.origin)/stride) & 1;
  return (odd.x+odd.y==2 ? ivec2(1,-1) : odd)*stride;
  }

// A point of the grid by two cells on its way to the one by four.
vec3 byTwo(ivec2 p, vec2 h) {
  const vec3  pos = placed(p, h);
  const ivec2 e   = between(p, 2);
  const float k   = turned(p, FourM);
  if(e==ivec2(0) || k<=0.0)
    return pos;
  const vec2 a = heightWave(p+e), b = heightWave(p-e);
  return min(a.x,b.x)<SurfaceWaterY ? pos : mix(pos, 0.5*(placed(p+e,a)+placed(p-e,b)), k);
  }

vec3 byOne(ivec2 p, vec2 h) {
  const ivec2 e = between(p, 1);
  if(e==ivec2(0))
    return byTwo(p, h);
  const vec3  pos = placed(p, h);
  const float k   = turned(p, TwoM);
  if(k<=0.0)
    return pos;
  const vec2 a = heightWave(p+e), b = heightWave(p-e);
  return min(a.x,b.x)<SurfaceWaterY ? pos : mix(pos, 0.5*(byTwo(p+e,a)+byTwo(p-e,b)), k);
  }

void main() {
  const ivec2 corner[6] = ivec2[6](ivec2(0,0), ivec2(1,0), ivec2(0,1), ivec2(0,1), ivec2(1,0), ivec2(1,1));
  const int   stride = 1<<push.density;
  const int   quads  = TileCells/stride;
  const uint  tile   = tiles[push.density*uint(TileCount*TileCount) + uint(gl_InstanceIndex)];
  const int   quad   = gl_VertexIndex/6;
  const ivec2 start  = push.origin + EdgeCells + ivec2(tile & 255u, (tile>>8) & 255u)*TileCells;
  const ivec2 first  = start + ivec2(quad%quads, quad/quads)*stride;
  const ivec2 own    = corner[gl_VertexIndex%6];
  const ivec2 p      = first + own*stride;

  const vec2  h[4] = vec2[4](heightWave(first), heightWave(first+ivec2(stride,0)), heightWave(first+ivec2(0,stride)), heightWave(first+ivec2(stride)));
  const float top  = max(max(h[0].x,h[1].x), max(h[2].x,h[3].x));
  outPos  = vec3(0.0);
  outFall = vec2(0.0);
  if(top<SurfaceWaterY) {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0); // no water: all corners in one point
    return;
    }
  vec2 here = h[own.x+own.y*2];
  const bool dry = here.x<SurfaceWaterY;
  for(int i=0; i<4 && dry; ++i)
    if(h[i].x==top)
      here = h[i]; // the last cell under a bank

  const bool fall = (tile & TileFall)!=0u;
  bool turns = !dry;
  if(fall) {
    const uvec4 at = uvec4(p.x==start.x, p.x==start.x+TileCells, p.y==start.y, p.y==start.y+TileCells);
    turns = turns && (((tile>>TileEdge) & (at.x | (at.y<<1) | (at.z<<2) | (at.w<<3)))!=0u);
    float high = here.x, low = here.x;
    for(int z=-1; z<=1; ++z)
      for(int x=-1; x<=1; ++x) {
        const float n = heightWave(p+ivec2(x,z)*stride).x;
        if(n>SurfaceWaterY) {
          high = max(high, n);
          low  = min(low,  n);
          }
        }
    outFall = vec2(high-here.x, here.x-low);
    }
  outPos      = turns ? byOne(p, here) : placed(p, here);
  gl_Position = scene.viewProject*vec4(outPos,1.0);
  }
