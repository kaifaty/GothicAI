#version 450
#extension GL_ARB_separate_shader_objects : enable

// Pass 2a/2b (separable Tile-Max, horizontal then vertical -> RG16F):
// Finds the maximum-magnitude velocity vector within each tilePx x tilePx block.
// Exact 2D reduction via associative 1D max passes for high GPU occupancy and coalesced reads.

layout(push_constant, std430) uniform Push {
  int dirX;
  int dirY;
  int tilePx;
  int pad0;
  } push;

layout(binding = 0) uniform sampler2D velocityTex;

layout(location = 0) out vec2 outTileMax;

void main() {
  const ivec2 srcSize = textureSize(velocityTex, 0);
  const ivec2 dstPix  = ivec2(gl_FragCoord.xy);
  const ivec2 dir     = ivec2(push.dirX, push.dirY);
  const ivec2 start   = ivec2(
    push.dirX != 0 ? dstPix.x * push.tilePx : dstPix.x,
    push.dirY != 0 ? dstPix.y * push.tilePx : dstPix.y);

  vec2  bestV  = vec2(0.0);
  float bestL2 = -1.0;
  for(int i = 0; i < push.tilePx; ++i) {
    const ivec2 p = start + dir * i;
    if(p.x >= srcSize.x || p.y >= srcSize.y)
      break;
    const vec2  v  = texelFetch(velocityTex, p, 0).xy;
    const float l2 = dot(v, v);
    if(l2 > bestL2) {
      bestL2 = l2;
      bestV  = v;
      }
    }

  outTileMax = bestV;
  }
