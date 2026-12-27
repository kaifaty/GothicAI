#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "water_solver_view.glsl"

layout(location = 0) out vec2 outWorld; // m
layout(location = 1) out vec4 outWater; // height over the map (m), velocity xz (m/s), 1 in water

// Two triangles between the centres of four cells. A dry corner takes the level of the water beside it, so the
// surface runs into the bank.
void main() {
  const ivec2 corner[6] = ivec2[6](ivec2(0,0), ivec2(1,0), ivec2(0,1), ivec2(0,1), ivec2(1,0), ivec2(1,1));
  const int   quad = gl_VertexIndex/6;
  const ivec2 p    = ivec2(quad%(GridSize-1), quad/(GridSize-1)) + corner[gl_VertexIndex%6];

  float level = 0.0, wet = 0.0;
  const float depth = depthAt(p);
  if(depth>Dry) {
    level = bedAt(p) + depth;
    wet   = 1.0;
    } else {
    float n = 0.0;
    for(int z=-1; z<=1; ++z)
      for(int x=-1; x<=1; ++x) {
        const ivec2 q = p + ivec2(x,z);
        const float d = depthAt(q);
        if(d>Dry) {
          level += bedAt(q) + d;
          n     += 1.0;
          }
        }
    if(n==0.0) {
      gl_Position = vec4(uintBitsToFloat(0x7fc00000u)); // nothing to draw here
      outWorld = vec2(0);
      outWater = vec4(0);
      return;
      }
    level = min(level/n, bedAt(p));
    }

  const vec4 rest = texelFetch(restMap, at(p), 0);
  const vec2 v0   = texelFetch(velocityMap, at(p), 0).rg;
  const vec2 v    = 0.5*(v0 + vec2(texelFetch(velocityMap, at(p+ivec2(1,0)), 0).x,
                                   texelFetch(velocityMap, at(p+ivec2(0,1)), 0).y));
  outWorld    = (vec2(push.origin + p) + 0.5)*CellCm*0.01;
  if(rest.x>Dry)
    level = mix(bedAt(p) + rest.x, level, share(outWorld));
  outWater    = vec4(rest.x>Dry ? level - bedAt(p) - rest.x : 0.0, v, wet);
  gl_Position = scene.viewProject*vec4(outWorld.x*100.0, level*100.0, outWorld.y*100.0, 1.0);
  }
