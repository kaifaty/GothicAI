#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"

layout(location = 0) out vec4 outColor;

#if defined(SCATTERING)
layout(push_constant, std430) uniform Push {
  float depth; // of the camera under the surface, cm
  } push;
#endif
layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D zbuffer;
layout(binding = 2, std430) readonly buffer WaterOptics { uint opticsWords[]; };
layout(binding = 3) uniform texture2D irradiance;
#define WATER_OPTICS_MAP
#include "water_optics.glsl"

vec3 unproject(vec4 screen) {
  const vec4 pos4 = scene.viewProjectInv * screen;
  return pos4.xyz/pos4.w;
  }

void main() {
  const vec2  fragCoord = (gl_FragCoord.xy*scene.screenResInv)*2.0-vec2(1.0);
  const float depth     = texelFetch(zbuffer,  ivec2(gl_FragCoord.xy), 0).r;

  const vec3  camPos    = unproject(vec4(0,0,0, 1.0));
  const vec3  wPos      = unproject(vec4(fragCoord.x, fragCoord.y, depth, 1.0));

  const float len = length(wPos-camPos);
  // The light in the water is that of the water around the camera.
  const WaterMedium m = waterMediumAt(camPos.xz);
  const vec3 transmittance = waterTransmittance(m, len);
#if defined(SCATTERING)
  const float f     = fresnel(scene.sunDir,vec3(0,1,0),IorWater);
  const vec3  glint = f * scene.sunColor * (1-exp(-len/20000.0));
  const vec3  light = scene.sunColor*(max(scene.sunDir.y,0.0)*Fd_Lambert) + scene.ambient + texelFetch(irradiance, ivec2(1,1), 0).rgb;
  outColor = vec4((glint*transmittance + waterInscatter(m, len, push.depth, (wPos.y-camPos.y)/max(len, 1.0), light))*scene.exposure, 1);
#else
  outColor = vec4(transmittance, 1);
#endif
  }
