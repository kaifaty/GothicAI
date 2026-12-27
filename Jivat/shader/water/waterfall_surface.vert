#version 450
#extension GL_GOOGLE_include_directive : enable
#include "scene.glsl"

layout(binding = 0, std140) uniform UboScene { SceneDesc scene; };

// SurfaceVertex is stored as twelve little-endian bytes in the ST-FLIP bake.
layout(location = 0) in uvec3 words;
struct Lane {
  vec4 lip;
  float live[256];
  };
layout(binding = 1, std430) readonly buffer Skin {
  vec4 centerPhase;
  vec4 spill;
  Lane lanes[];
  };
layout(push_constant, std430) uniform SurfacePush {
  uint enabled;
  float weight;
  uint cols;
  uint rows;
  } frame;

// Match the accumulation pass used by the live spray and deflected water.
layout(location = 0) out vec2 outUv;
layout(location = 1) out vec3 outWorldPos;
layout(location = 2) out vec4 outMeta;
layout(location = 3) out vec4 outBasis;
layout(location = 4) out float outKind;
layout(location = 5) out vec3 outRight;

void main() {
  ivec3 data = ivec3(words);
  vec3 pos = centerPhase.xyz + vec3(bitfieldExtract(data.x,0,16),bitfieldExtract(data.x,16,16),
                                    bitfieldExtract(data.y,0,16));
  vec3 normal = vec3(bitfieldExtract(data.y,16,8),bitfieldExtract(data.y,24,8),bitfieldExtract(data.z,0,8))/127.;
  uint lane = bitfieldExtract(words.z,8,8);
  uint cs = bitfieldExtract(words.z,16,8);
  float air = float(bitfieldExtract(words.z,24,5))/31.;
  float support = float(words.z>>29)/7.;
  float opacity = .035+.965*support;
  float t = float(cs)*.01;
  // Above the lip all flight times clamp to zero. Only texture advection
  // uses the inlet projection. The travelling hole stays on packet time.
  float flowTime = t;
  vec2 across = vec2(spill.z,-spill.x);
  bool directed = dot(across,across)>0.;
  if(t<.5 && directed) {
    float inlet = dot(pos-lanes[lane].lip.xyz,spill.xyz)-.55;
    float w = t*2.;
    flowTime = inlet+(t-inlet)*(w*w*(3.-2.*w));
    }
  // Sample across the current in the undeformed sheet. A fixed world
  // projection would sweep the pattern sideways as the water descends.
  const vec2 projection = vec2(.0031,.0019);
  float transverse = dot(pos.xz,projection);
  if(directed) {
    across = normalize(across);
    float x = dot(pos.xz-centerPhase.xz,across);
    transverse = dot(centerPhase.xz,projection)+length(projection)*x;
    // Both faces share the same travelling gaps and lateral displacement.
    float fall = smoothstep(.09,.42,t)*smoothstep(45.,220.,pos.y-centerPhase.y);
    float release = (t-spill.w)*(6.28318530718/67.);
    // At a given flight time the lateral gradient is bounded by 0.63.
    float swell = sin(.023*x+39.*release);
    float curl = sin(.039*x-108.*release+1.7);
    pos.xz += across*fall*(17.*swell+6.*curl);
    float strand = sin(.068*x+14.*release+1.4*swell);
    // Break the solid side walls first, retaining denser cores.
    float side = abs(dot(normal.xz,across));
    float split = smoothstep(.54,1.22,strand+.48*curl-.26*swell+.42*side*side);
    opacity *= 1.-fall*split;
    }
  gl_Position = scene.viewProject*vec4(pos,1.);
  // Project onto the same 3i+1 sample grid as the sharp spray pass.
  vec2 extent = vec2((scene.screenRes+2)/3);
  gl_Position.xy = ((gl_Position.xy+gl_Position.w)*vec2(scene.screenRes))/(3.*extent)-gl_Position.w;
  outWorldPos = pos;
  outUv = vec2(flowTime-centerPhase.w,air);
  outMeta = vec4(flowTime,transverse,frame.weight*lanes[lane].live[cs]*opacity,flowTime-spill.w);
  outBasis = vec4(normal,pos.y-centerPhase.y);
  outKind = 4.;
  outRight = vec3(0.);
  }
