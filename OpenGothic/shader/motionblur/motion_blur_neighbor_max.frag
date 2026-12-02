#version 450
#extension GL_ARB_separate_shader_objects : enable

// Pass 3 (Neighbor-Max over 3x3 tile neighborhood -> RG16F):
// Expands dominant velocity vectors across tile boundaries so fast foreground objects
// smoothly bleed over adjacent static tiles without tile-edge seams.

layout(binding = 0) uniform sampler2D tileMaxTex;

layout(location = 0) out vec2 outNeighborMax;

void main() {
  const ivec2 tileSize = textureSize(tileMaxTex, 0);
  const ivec2 center   = ivec2(gl_FragCoord.xy);

  vec2  bestV  = vec2(0.0);
  float bestL2 = -1.0;

  for(int dy = -1; dy <= 1; ++dy) {
    for(int dx = -1; dx <= 1; ++dx) {
      const ivec2 p  = clamp(center + ivec2(dx, dy), ivec2(0), tileSize - ivec2(1));
      const vec2  v  = texelFetch(tileMaxTex, p, 0).xy;
      const float l2 = dot(v, v);
      if(l2 > bestL2) {
        bestL2 = l2;
        bestV  = v;
        }
      }
    }

  outNeighborMax = bestV;
  }
