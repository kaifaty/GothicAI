#ifndef VIS_PYRAMID_GLSL
#define VIS_PYRAMID_GLSL

// Fine occlusion pyramid of the camera (VisBuffer::fineHiZEnabled). One texel of mip 0 covers 4x4 pixels, against 32x32 in hiz.hiZ:
// a crown has gaps, and a coarse texel over one is as far as the sky. Values are packHiZ(depth), rounded away from the camera
// by more than the 8 ulp the rasterizers allow, so a rejected box is one whose every pixel would be rejected.
const int VIS_PYRAMID_TILE_LOG = 2;
const int VIS_PYRAMID_LAST_MIP = 6;
const float VIS_PYRAMID_BIAS   = 1e-5;

bool isVisPyramid(sampler2D tex) {
  return textureSize(tex,0).x > 128; // hiz.hiZ never exceeds 128
  }

// Farthest depth over an inclusive pixel box. `span` limits the texels read along an axis (one more at an odd start).
float visPyramidFetch(sampler2D tex, ivec4 px, int span) {
  ivec2 lo = px.xy >> VIS_PYRAMID_TILE_LOG;
  ivec2 hi = px.zw >> VIS_PYRAMID_TILE_LOG;
  int mip = 0;
  for(; mip<VIS_PYRAMID_LAST_MIP && any(greaterThan(hi-lo,ivec2(span-1))); ++mip) {
    lo >>= 1;
    hi >>= 1;
    }
  if(any(greaterThan(hi-lo,ivec2(7))))
    return 1e30;
  float z = -1e30;
  for(int y=lo.y; y<=hi.y; ++y)
    for(int x=lo.x; x<=hi.x; ++x)
      z = max(z, texelFetch(tex, ivec2(x,y), mip).x);
  return z;
  }

// The same for up to 2x2 texels, read together: a loop waits for each texel before it asks for the next.
float visPyramidFetch2(sampler2D tex, ivec4 px) {
  ivec2 lo = px.xy >> VIS_PYRAMID_TILE_LOG;
  ivec2 hi = px.zw >> VIS_PYRAMID_TILE_LOG;
  int mip = 0;
  for(; mip<VIS_PYRAMID_LAST_MIP && any(greaterThan(hi-lo,ivec2(1))); ++mip) {
    lo >>= 1;
    hi >>= 1;
    }
  if(any(greaterThan(hi-lo,ivec2(1))))
    return visPyramidFetch(tex,px,2);
  const float a = texelFetch(tex, lo, mip).x;
  const float b = texelFetch(tex, ivec2(hi.x,lo.y), mip).x;
  const float c = texelFetch(tex, ivec2(lo.x,hi.y), mip).x;
  const float d = texelFetch(tex, hi, mip).x;
  return max(max(a,b),max(c,d));
  }

#endif
