// The trace and history passes must select the same full-resolution pixel.
// Gather order is bottom left, bottom right, top right, top left in texel
// coordinates. Test the requested phase first, then its X, Y and XY flips.
ivec2 waterRepresentative(sampler2D mask, ivec2 block, uint phase, ivec2 size) {
  ivec2 base=block*2;
  vec4 a=textureGather(mask,vec2(base+1)/vec2(size),3).wzxy;
  for(uint i=0u;i<4u;++i) {
    uint k=phase^i;
    ivec2 p=base+ivec2(k&1u,k>>1u);
    if(isGBufWater(a[k]) && all(lessThan(p,size)))
      return p;
    }
  return ivec2(-1);
  }
