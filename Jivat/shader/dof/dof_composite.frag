#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "antialiasing/rcas.glsl"
#include "dof/dof_common.glsl"

// Pass 5 (full-res): depth-exact composite of sharp RCAS foreground, far bokeh, and near bokeh.
// Applies RCAS exclusively to sharp in-focus pixels so speaker faces stay razor-sharp while bokeh stays silky smooth.
layout(push_constant, std140) uniform Push {
  DofPush dof;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D hdrInput;
layout(binding = 2) uniform sampler2D zbuffer;
layout(binding = 3) uniform sampler2D farBokeh;
layout(binding = 4) uniform sampler2D nearBokeh;

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec4 outColor;

void main() {
  const ivec2 fullSize = textureSize(hdrInput, 0);
  const ivec2 zSize    = textureSize(zbuffer, 0);
  const ivec2 px       = ivec2(gl_FragCoord.xy);
  const ivec2 zp       = (zSize == fullSize)
                             ? px
                             : clamp(ivec2(uv * vec2(zSize)), ivec2(0), zSize - ivec2(1));

  const float d        = texelFetch(zbuffer, zp, 0).r;
  const float linZ     = (d >= 0.999995) ? scene.clipInfo.z : linearDepth(d, scene.clipInfo);
  const float fullCoC  = evalSignedCoC(linZ, push.dof);

  // RCAS only on sharp in-focus pixels (smoothly fades out as CoC rises so bokeh discs never get ringing halos).
  const float sharpMask = 1.0 - smoothstep(0.25, 1.5, abs(fullCoC));
  const vec3  sharpCol  = rcas(hdrInput, px, push.dof.rcasSharpness * sharpMask);

  const vec4  farSample  = textureLod(farBokeh,  uv, 0);
  const vec4  nearSample = textureLod(nearBokeh, uv, 0);

  // Strict per-pixel far mask: speaker face/hair pixels have fullCoC <= 0 -> farBlend == 0 -> zero background halo.
  const float farBlend  = smoothstep(0.25, 2.0, fullCoC) * push.dof.blend;
  const float nearBlend = clamp(nearSample.a * push.dof.blend, 0.0, 1.0);

  vec3 color = mix(sharpCol, farSample.rgb, farBlend);
  color      = mix(color, nearSample.rgb, nearBlend);

  outColor = vec4(max(color, vec3(0.0)), 1.0);
  }
