#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

// A tile of the solver's water, 4 m wide (graphics/watersolver.h).

#include "scene.glsl"
#include "water_surface.glsl"

layout(push_constant, std430) uniform Push {
  ivec2 origin;
  vec2  focus;
  uint  coarse;
  } push;

layout(binding = 0,  std140) uniform UboScene { SceneDesc scene; };
layout(binding = 1,  std430) readonly buffer Tiles { uint tiles[]; };
layout(binding = 17) uniform sampler2D surfaceMap;

#include "gerstner_wave.glsl"

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec2 outFall; // under the highest and over the lowest water next to it, cm a cell

vec2 heightWave(ivec2 p) { return texelFetch(surfaceMap, p & (SurfaceGrid-1), 0).xz; }

// Height and wave of a grid point. Far from the camera the points the coarse grid lacks lie on its edges.
vec2 point(ivec2 p) {
  const vec2 h = heightWave(p);
  const ivec2 odd = (p-push.origin) & 1;
  if(push.coarse!=0u || (odd.x|odd.y)==0 || h.x<SurfaceWaterY)
    return h;
  const vec2  d = abs((vec2(p)+0.5)*(SurfaceCellCm*0.01) - push.focus);
  const float k = clamp((max(d.x,d.y)-FineM)/(CoarseM-FineM), 0.0, 1.0);
  if(k<=0.0)
    return h;
  const ivec2 e = odd.x+odd.y==2 ? ivec2(1,-1) : odd;
  const vec2  a = heightWave(p+e), b = heightWave(p-e);
  if(min(a.x,b.x)<SurfaceWaterY)
    return h;
  return mix(h, 0.5*(a+b), k);
  }

void main() {
  const ivec2 corner[6] = ivec2[6](ivec2(0,0), ivec2(1,0), ivec2(0,1), ivec2(0,1), ivec2(1,0), ivec2(1,1));
  const int   stride = push.coarse!=0u ? 2 : 1;
  const int   quads  = TileCells/stride;
  const uint  tile   = tiles[push.coarse*uint(TileCount*TileCount) + uint(gl_InstanceIndex)];
  const int   quad   = gl_VertexIndex/6;
  const ivec2 first  = push.origin + EdgeCells + ivec2(tile & 255u, tile>>8)*TileCells + ivec2(quad%quads, quad/quads)*stride;
  const ivec2 own    = corner[gl_VertexIndex%6];

  const vec2  h[4] = vec2[4](point(first), point(first+ivec2(stride,0)), point(first+ivec2(0,stride)), point(first+ivec2(stride)));
  const float top  = max(max(h[0].x,h[1].x), max(h[2].x,h[3].x));
  vec3 pos = vec3((vec2(first+own*stride)+0.5)*SurfaceCellCm, 0.0).xzy;
  outPos  = pos;
  outFall = vec2(0.0);
  if(top<SurfaceWaterY) {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0); // no water: all corners in one point
    return;
    }
  vec2 here = h[own.x+own.y*2];
  if(here.x<SurfaceWaterY)
    here.x = top; // the last cell under a bank
  float high = here.x, low = here.x;
  for(int z=-1; z<=1; ++z)
    for(int x=-1; x<=1; ++x) {
      const float n = heightWave(first + (own+ivec2(x,z))*stride).x;
      if(n>SurfaceWaterY) {
        high = max(high, n);
        low  = min(low,  n);
        }
      }
  outFall = vec2(high-here.x, here.x-low)/float(stride);
  pos.y = here.x;
  if(here.y>0.5)
    pos += wave(pos, 0.0, waveIterationsLow, waveAmplitude(here.y)).offset;
  outPos      = pos;
  gl_Position = scene.viewProject*vec4(pos,1.0);
  }
