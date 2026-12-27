#version 460
#extension GL_ARB_separate_shader_objects       : enable
#extension GL_EXT_samplerless_texture_functions : enable

// Fullscreen premultiplied composite of Log-Transmittance WBOIT hair over sceneLinear.
// Hardware blend: One / OneMinusSrcAlpha.

layout(binding = 0) uniform texture2D hairAccum;
layout(binding = 1) uniform texture2D hairTau;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

void main() {
  const ivec2 pix = ivec2(gl_FragCoord.xy);
  const vec2  t2  = texelFetch(hairTau, pix, 0).rg;
  const float tau = t2.r;
  if(tau <= 1e-4)
    discard;

  const vec4  accum      = texelFetch(hairAccum, pix, 0);
  const float reveal     = exp(-tau);
  const float totalAlpha = clamp(1.0 - reveal, 0.0, 1.0);
  const vec3  hairColor  = accum.rgb / max(accum.a, 1e-5);
  // Weighted average screen-space hair speed (input px/frame): 0 when stationary (full TAAU stability),
  // ramps reactive up to 0.85 when moving/swinging so TAAU discards stale background history without smearing.
  const float avgSpeedPx = t2.g / max(accum.a, 1e-5);
  const float reactive   = smoothstep(0.22, 1.60, avgSpeedPx) * totalAlpha * 0.85;
  outColor    = vec4(hairColor * totalAlpha, totalAlpha);
  outReactive = vec4(reactive, 0.0, 0.0, totalAlpha);
  }
