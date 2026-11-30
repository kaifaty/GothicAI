#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "dof/dof_common.glsl"

// Pass 1 (half-res): 2x2 CoC & far-weighted HDR prefilter.
// Prevents in-focus foreground head/hair pixels from bleeding into half-res background bokeh samples.
layout(push_constant, std140) uniform Push {
  DofPush dof;
  } push;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D hdrInput;
layout(binding = 2) uniform sampler2D zbuffer;

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec4 outColor; // rgb: far-biased half-res HDR, a: signed avg CoC (full-res px)
layout(location = 1) out vec2 outCoc;   // r: min near CoC (<=0), g: max far CoC (>=0)

void main() {
  const ivec2 fullSize = textureSize(hdrInput, 0);
  const ivec2 zSize    = textureSize(zbuffer, 0);
  const ivec2 base     = ivec2(gl_FragCoord.xy) * 2;
  const ivec2 offsets[4] = ivec2[4](ivec2(0,0), ivec2(1,0), ivec2(0,1), ivec2(1,1));

  vec3  col[4];
  float coc[4];
  float minNear = 0.0;
  float maxFar  = 0.0;
  float sumCoc  = 0.0;

  for(int i = 0; i < 4; ++i) {
    const ivec2 p  = clamp(base + offsets[i], ivec2(0), fullSize - ivec2(1));
    // Map cleanly if internal zbuffer resolution differs from upscaled HDR input (TAAU/MetalFX).
    const ivec2 zp = (zSize == fullSize)
                         ? p
                         : clamp(ivec2((vec2(p) + vec2(0.5)) / vec2(fullSize) * vec2(zSize)), ivec2(0), zSize - ivec2(1));
    const float d  = texelFetch(zbuffer, zp, 0).r;
    const float lz = (d >= 0.999995) ? scene.clipInfo.z : linearDepth(d, scene.clipInfo);
    const float c  = evalSignedCoC(lz, push.dof);

    col[i]  = dofSanitizeHdr(texelFetch(hdrInput, p, 0).rgb);
    coc[i]  = c;
    minNear = min(minNear, c);
    maxFar  = max(maxFar,  c);
    sumCoc += c;
    }

  // Weight toward background pixels when any background is present in the 2x2 quad so sharp head silhouettes
  // never darken/contaminate the blurred backdrop; near-only quads stay unbiased.
  vec3  colorSum = vec3(0.0);
  float wSum     = 0.0;
  for(int i = 0; i < 4; ++i) {
    const float w = (maxFar > 0.25) ? (0.04 + max(coc[i], 0.0)) : 1.0;
    colorSum += col[i] * w;
    wSum     += w;
    }

  outColor = vec4(colorSum / max(wSum, 1e-4), sumCoc * 0.25);
  outCoc   = vec2(minNear, maxFar);
  }
