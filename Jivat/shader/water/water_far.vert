#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

// A tile of a river beyond the solver's window (graphics/farriver.h), a vertex per metre.

#include "scene.glsl"
#include "water_surface.glsl"

layout(push_constant, std430) uniform Push {
  ivec2 window; // the first cell of the solver's surface
  int   side;   // its size in cells, 0 without one
  uint  tile;
  } push;

layout(binding = 0, std140) uniform UboScene { SceneDesc scene; };
layout(binding = 22, std430) readonly buffer FarRiver { uint farWords[]; };

#include "water_far.glsl"
#include "gerstner_wave.glsl"

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec2 outFall; // under the highest and over the lowest water next to it, cm
layout(location = 2) out flat uint outTile;

const int Stride    = 4;
const int FallCells = 16;

void main() {
  const ivec2 corner[6] = ivec2[6](ivec2(0,0), ivec2(1,0), ivec2(0,1), ivec2(0,1), ivec2(1,0), ivec2(1,1));
  const uint  tile  = farWords[4] + push.tile*FarTile;
  const int   quads = FarCells/Stride;
  const int   quad  = gl_VertexIndex/6;
  const ivec2 first = ivec2(quad%quads, quad/quads)*Stride;
  const ivec2 own   = corner[gl_VertexIndex%6];
  const ivec2 p     = first + own*Stride;
  const ivec2 world = farOrigin(tile);

  outPos  = vec3(0.0);
  outFall = vec2(0.0);
  outTile = tile;
  const ivec2 inside = world + first - push.window;
  float h[4];
  for(int i=0; i<4; ++i)
    h[i] = farSurface(tile, first + corner[i==3 ? 5 : i]*Stride).x;
  const float top = max(max(h[0],h[1]), max(h[2],h[3]));
  if(top<SurfaceWaterY || (all(greaterThanEqual(inside, ivec2(0))) && all(lessThan(inside, ivec2(push.side))))) {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0); // no water or the solver's: all corners in one point
    return;
    }

  vec4 here = farSurface(tile, p);
  if(here.x<SurfaceWaterY)
    here.x = top; // the last cell under a bank
  const ivec2 square = first/FallCells;
  if((farFalls(tile) & (1u<<uint(square.y*(FarCells/FallCells)+square.x)))!=0u) {
    float high = here.x, low = here.x;
    for(int z=-1; z<=1; ++z)
      for(int x=-1; x<=1; ++x) {
        const float n = farSurface(tile, p+ivec2(x,z)*Stride).x;
        if(n>SurfaceWaterY) {
          high = max(high, n);
          low  = min(low,  n);
          }
        }
    outFall = vec2(high-here.x, here.x-low);
    }

  outPos = vec3((vec2(world+p)+0.5)*SurfaceCellCm, here.x).xzy;
  if(here.z>0.5)
    outPos += wave(outPos, 0.0, waveIterationsLow, waveAmplitude(here.z)).offset;
  gl_Position = scene.viewProject*vec4(outPos,1.0);
  }
