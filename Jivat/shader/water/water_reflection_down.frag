#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

// Pass 3 of decoupled water reflections:
// Water-masked 2x2 Karis-weighted mip downsample (excludes cleared a==0 non-water pixels so
// shorelines and boat hulls never bleed dark fringes into coarser reflection mip levels).
layout(location = 0) out vec4 outColor;

layout(binding = 0) uniform sampler2D srcTex;

float luma(vec3 c) {
  return dot(c, vec3(0.2126, 0.7152, 0.0722));
  }

void main() {
  const ivec2 dstPx  = ivec2(gl_FragCoord.xy);
  const ivec2 srcSz  = textureSize(srcTex, 0);
  const ivec2 basePx = dstPx * 2;

  vec3  sumColor = vec3(0.0);
  float sumW     = 0.0;
  float valid    = 0.0;

  for(int dy=0; dy<2; ++dy) {
    const int y = min(basePx.y + dy, srcSz.y - 1);
    for(int dx=0; dx<2; ++dx) {
      const int x = min(basePx.x + dx, srcSz.x - 1);
      const vec4 s = texelFetch(srcTex, ivec2(x, y), 0);
      if(s.a < 0.5)
        continue;
      const float w = 1.0 / (1.0 + luma(s.rgb));
      sumColor += s.rgb * w;
      sumW     += w;
      valid     = 1.0;
      }
    }

  outColor = valid > 0.5 ? vec4(sumColor / max(sumW, 1e-5), 1.0) : vec4(0.0);
  }
