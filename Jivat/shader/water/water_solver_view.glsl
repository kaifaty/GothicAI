#ifndef WATER_SOLVER_VIEW_GLSL
#define WATER_SOLVER_VIEW_GLSL

// The solver's own surface over the frame, a developer view: bench `solver view level|speed`.

#include "scene.glsl"

layout(push_constant, std430) uniform Push {
  ivec2 origin;
  uint  mode; // 1: height over the map's level, 2: speed
  float time; // s
  } push;

layout(binding = 0, std140) uniform UboScene { SceneDesc scene; };
layout(binding = 1) uniform sampler2D depthMap;
layout(binding = 2) uniform sampler2D velocityMap;
layout(binding = 3) uniform sampler2D bedMap;
layout(binding = 4) uniform sampler2D restMap;

const int   GridSize = 512;
const float CellCm   = 25.0;
const float Dry      = 1e-3;

ivec2 at(ivec2 p) { return (push.origin + clamp(p, ivec2(0), ivec2(GridSize-1))) & (GridSize-1); }
float depthAt(ivec2 p) { return texelFetch(depthMap, at(p), 0).r; }
float bedAt  (ivec2 p) { return texelFetch(bedMap,   at(p), 0).r; }

// WaterSolver::share
float share(vec2 world) {
  const vec2 d = abs(world*100.0 - scene.camPos.xz);
  return 1.0 - smoothstep(4200.0, 5800.0, max(d.x,d.y));
  }

#endif
