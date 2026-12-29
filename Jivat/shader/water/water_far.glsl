#ifndef WATER_FAR_GLSL
#define WATER_FAR_GLSL

// The rivers' settled flow as graphics/farriver.h lays it out in words. The user declares it before the include:
//   layout(binding = N, std430) readonly buffer FarRiver { uint farWords[]; };

const int   FarCells  = 64; // along a tile's side
const int   FarRow    = FarCells+2;
const uint  FarTile   = 4u + uint(FarRow*FarRow)*4u; // words
const float FarLevel  = 0.25; // cm
const int   FarNone   = -32768;
const float FarRange  = 8.0;

// The first word of the tile that covers a place, 0 without one. Like the solver's surface it reaches from the middle
// of a cell to the middle of a cell.
uint farTileAt(vec2 worldXZ) {
  const ivec2 size = ivec2(farWords[2], farWords[3]);
  const ivec2 t    = ivec2(floor((worldXZ/SurfaceCellCm-0.5)/float(FarCells))) - ivec2(farWords[0], farWords[1]);
  if(any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, size)))
    return 0u;
  const uint n = farWords[8+t.y*size.x+t.x];
  return n==0u ? 0u : farWords[4] + (n-1u)*FarTile;
  }

float farBase  (uint tile) { return uintBitsToFloat(farWords[tile]); }
uint  farFalls (uint tile) { return farWords[tile+3u]; } // graphics/farriver.h
ivec2 farOrigin(uint tile) { return ivec2(farWords[tile+1u], farWords[tile+2u])*FarCells; }

// The cell p of the tile; those around the tile are known too.
uvec4 farCell(uint tile, ivec2 p) {
  const ivec2 q  = clamp(p, ivec2(-1), ivec2(FarCells)) + 1;
  const uint  at = tile + 4u + uint(q.y*FarRow + q.x)*4u;
  return uvec4(farWords[at], farWords[at+1u], farWords[at+2u], farWords[at+3u]);
  }

ivec2 farCellAt(uint tile, vec2 worldXZ) { return ivec2(floor(worldXZ/SurfaceCellCm)) - farOrigin(tile); }

// Height and the map's height (cm, NoWater), the waves' amplitude (cm), depth (m).
vec4 farSurface(uint tile, ivec2 p) {
  const uvec4 c      = farCell(tile, p);
  const int   height = int(c.x<<16)>>16, map = int(c.x)>>16;
  const float base   = farBase(tile);
  return vec4(height==FarNone ? NoWater : base+float(height)*FarLevel, map==FarNone ? NoWater : base+float(map)*FarLevel,
              float((c.y>>16) & 0xffu), float(c.y & 0xffffu)*0.001);
  }

// Slope xz and velocity xz (m/s), foam: between the middles of four cells, as a sampler reads the solver's maps.
vec4 farFlow(uint tile, vec2 worldXZ, out float foam) {
  const vec2  at = worldXZ/SurfaceCellCm - 0.5 - vec2(farOrigin(tile));
  const ivec2 p  = ivec2(floor(at));
  const vec2  f  = at - vec2(p);
  vec4 flow = vec4(0.0);
  foam = 0.0;
  for(int i=0; i<4; ++i) {
    const ivec2 own = ivec2(i&1, i>>1);
    const uvec4 c   = farCell(tile, p+own);
    const float w   = (own.x==0 ? 1.0-f.x : f.x)*(own.y==0 ? 1.0-f.y : f.y);
    flow += w*FarRange*vec4(unpackSnorm2x16(c.z), unpackSnorm2x16(c.w));
    foam += w*float(c.y>>24)/255.0;
    }
  return flow;
  }

#endif
