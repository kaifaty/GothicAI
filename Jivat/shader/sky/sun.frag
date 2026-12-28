#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "lighting/tonemapping.glsl"
#include "sky/clouds_volumetric.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D sunSprite;
layout(binding = 2) uniform sampler2D tLUT;
layout(binding = 3) uniform sampler2D viewCldLut;

layout(push_constant, std430) uniform UboPush {
  vec2  sunPos;
  vec2  sunSz;
  vec3  sunDir;
  float GSunIntensity;
  mat4  viewProjectInv;
  uint  isSun;
  } push;

layout(location = 0) in  vec2 uv;
layout(location = 1) in  vec2 inPos;

layout(location = 0) out vec4 outColor;

vec3 project(mat4 m, vec3 pos) {
  vec4 p = m*vec4(pos,1);
  return p.xyz/p.w;
  }

void main() {
  const vec3 pos  = vec3(0, RPlanet+1, 0);
  const vec3 pos0 = project(push.viewProjectInv, vec3(inPos,0.0));
  const vec3 pos1 = project(push.viewProjectInv, vec3(inPos,1.0));
  const vec3 view = normalize(pos1);

  const vec4 clr = texture(sunSprite, uv);
  vec3 lum;
  if(push.isSun!=0) {
    //lum = srgbDecode(clr.rgb);
    lum = clr.rgb;
    //lum = textureEmmisive(clr.rgb)*1.1;
    lum *= textureLUT(tLUT, pos, push.sunDir).rgb;
    } else {
    lum = textureEmmisive(clr.rgb);
    }

  lum *= push.GSunIntensity;
  lum *= scene.exposure;

  if(scene.cloudParams.w > 0.5) {
    const float cldTr = textureSkyLUTAlpha(viewCldLut, vec3(0.0, RPlanet + scene.plPosY, 0.0), view, scene.sunDir);
    // Sun and moon attenuate naturally behind thick cloud decks while peeking through wispy edges.
    lum *= smoothstep(0.02, 0.82, cldTr);
    }

  if(rayIntersect(pos, view, RPlanet)>=0.0) {
    lum = vec3(0.0);
    }

  outColor = vec4(lum, clr.a);
  }
