#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "water_solver_view.glsl"

layout(location = 0) in vec2 inWorld;
layout(location = 1) in vec4 inWater;

layout(location = 0) out vec4 outColor;

float hash(ivec2 p) {
  uint h = uint(p.x)*73856093u ^ uint(p.y)*19349663u;
  h = (h ^ (h>>13))*1274126177u;
  return float(h & 0xffffu)/65535.0;
  }
float noise(vec2 p) {
  const ivec2 i = ivec2(floor(p));
  const vec2  f = smoothstep(vec2(0), vec2(1), fract(p));
  return mix(mix(hash(i),            hash(i+ivec2(1,0)), f.x),
             mix(hash(i+ivec2(0,1)), hash(i+ivec2(1,1)), f.x), f.y);
  }
// Spots carried by the current: two copies half a period apart hide each other's restart.
float spots(vec2 world, vec2 velocity) {
  float sum = 0.0;
  for(int i=0; i<2; ++i) {
    const float age = fract(push.time + 0.5*float(i));
    sum += noise((world - velocity*age)*5.0 + 37.0*float(i))*(1.0-abs(2.0*age-1.0));
    }
  return sum;
  }

vec3 ramp(float t) { // blue, green, yellow, red
  t = clamp(t,0,1)*3.0;
  return t<1.0 ? mix(vec3(0.05,0.15,0.55), vec3(0.05,0.55,0.35), t)
       : t<2.0 ? mix(vec3(0.05,0.55,0.35), vec3(0.95,0.85,0.15), t-1.0)
               : mix(vec3(0.95,0.85,0.15), vec3(0.85,0.10,0.05), t-2.0);
  }

void main() {
  const vec3 color = push.mode==1u ? ramp(inWater.x/0.6+0.5) : ramp(length(inWater.yz)/4.0);
  outColor = vec4(color*(0.4+1.2*spots(inWorld,inWater.yz))*0.35, 0.85);
  }
