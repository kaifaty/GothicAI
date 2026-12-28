#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

layout(vertices = 3) out;

#include "materials_common.glsl"

in gl_PerVertex {
  vec4 gl_Position;
  } gl_in[gl_MaxPatchVertices];

layout(location = 0) in  flat uint bucketIdIn[];
layout(location = 1) in  Varyings  shInp[];

layout(location = 0) out flat uint bucketId[];
layout(location = 1) out Varyings  shOut[];

// Cap projected edges crossing the near plane. A tiny w can otherwise
// drive a whole patch to the device limit, including off-screen water.
const float TessDensity = 16.;
const float TessLimit = 24.;

float tessFactor(vec3 a, vec3 b) {
  return clamp(length(a-b)*TessDensity+1.,2.,TessLimit);
  }

float tessInnerFactor(vec2 a, vec2 b, vec2 c) {
  a -= c;
  b -= c;
  float z = a.x*b.y - b.x*a.y;
  return clamp(sqrt(abs(z))*TessDensity,2.,TessLimit);
  }

float tessFactor(in vec4 a, in vec4 b) {
  return tessFactor(a.xyz/a.w, b.xyz/b.w);
  }

float tessInnerFactor(in vec4 a, in vec4 b, in vec4 c) {
  return tessInnerFactor(a.xy/a.w, b.xy/b.w, c.xy/c.w);
  }

// Water displacement happens after tessellation. Expand the four side
// planes in clip space so a wave can still enter the viewport. The wave
// weights sum to one, the dome and rings add at most 1.41 boil heights,
// and the simulated surface is clamped to 30 cm in Pool::propagate.
bool outsideWater(vec4 a, vec4 b, vec4 c, uint id) {
  float amplitude=bucket[id].waveMaxAmplitude;
  uint waterId=bucket[id].emberAuto;
  float reach=max(10.,amplitude*.5);
  if(waterId!=0u) {
    WaterParams wp=waterParams[waterId];
    reach=wp.waveScale*(amplitude>0. ? amplitude*.5 : 18.)+1.5*wp.boilHeightCm;
    }
  vec4 extent=(abs(scene.viewProject[0])+abs(scene.viewProject[1])+abs(scene.viewProject[2]))*max(31.,reach+1.);
  vec2 margin=extent.xy+extent.ww;
  vec2 low=max(max(a.xy+a.ww,b.xy+b.ww),c.xy+c.ww);
  vec2 high=min(min(a.xy-a.ww,b.xy-b.ww),c.xy-c.ww);
  return any(lessThan(low,-margin)) || any(greaterThan(high,margin));
  }

void main() {
  // The instanced draw pads short meshlets. Discard the whole patch before
  // reading the padding vertices' unwritten material attributes.
  if(all(equal(gl_in[0].gl_Position,MeshletPaddingPosition))) {
    if(gl_InvocationID==0) {
      gl_TessLevelOuter[0] = 0.0;
      gl_TessLevelOuter[1] = 0.0;
      gl_TessLevelOuter[2] = 0.0;
      gl_TessLevelInner[0] = 0.0;
      }
    return;
    }
  if(gl_InvocationID==0) {
    vec4 pos0 = gl_in[0].gl_Position;
    vec4 pos1 = gl_in[1].gl_Position;
    vec4 pos2 = gl_in[2].gl_Position;

    float inner0 = tessInnerFactor(pos0,pos1,pos2);
    float outer0 = tessFactor(pos1,pos2);
    float outer1 = tessFactor(pos0,pos2);
    float outer2 = tessFactor(pos0,pos1);

    const uint bId = bucketIdIn[0] & 0xffffu;
    if(outsideWater(pos0,pos1,pos2,bId)) {
      outer0=0.;
      } else if(bucket[bId].emberAuto!=0u) {
      // Both triangles must choose the same factor on a shared edge.
      vec3 nearFactor = vec3(4.) - 2.*smoothstep(10000.,12000.,vec3(pos0.w,pos1.w,pos2.w));
      // Already subdivided pond edges need no extra minimum. Keep the
      // projected factor for close views and the floor for large polygons.
      vec3 lengths=vec3(distance(shInp[1].pos,shInp[2].pos),
                        distance(shInp[2].pos,shInp[0].pos),
                        distance(shInp[0].pos,shInp[1].pos));
      vec3 minTess=mix(vec3(2.),max(nearFactor.yzx,nearFactor.zxy),smoothstep(60.,120.,lengths));
      inner0=max(inner0,max(minTess.x,max(minTess.y,minTess.z)));
      outer0=max(outer0,minTess.x);
      outer1=max(outer1,minTess.y);
      outer2=max(outer2,minTess.z);
      }

    gl_TessLevelInner[0] = inner0;

    gl_TessLevelOuter[0] = outer0;
    gl_TessLevelOuter[1] = outer1;
    gl_TessLevelOuter[2] = outer2;
    }

  bucketId[gl_InvocationID]           = bucketIdIn[gl_InvocationID];

  gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
  shOut[gl_InvocationID]              = shInp[gl_InvocationID];
  }
