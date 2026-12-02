#version 460
#extension GL_ARB_separate_shader_objects       : enable
#extension GL_EXT_samplerless_texture_functions : enable

// Fullscreen premultiplied composite of Log-Transmittance WBOIT hair over sceneLinear.
// Hardware blend: One / OneMinusSrcAlpha.

layout(binding = 0) uniform texture2D hairAccum;
layout(binding = 1) uniform texture2D hairTau;

layout(location = 0) out vec4 outColor;

void main() {
  const ivec2 pix = ivec2(gl_FragCoord.xy);
  const float tau = texelFetch(hairTau, pix, 0).r;
  if(tau <= 1e-4)
    discard;

  const vec4  accum      = texelFetch(hairAccum, pix, 0);
  const float reveal     = exp(-tau);
  const float totalAlpha = clamp(1.0 - reveal, 0.0, 1.0);
  const vec3  hairColor  = accum.rgb / max(accum.a, 1e-5);
  outColor = vec4(hairColor * totalAlpha, totalAlpha);
  }
