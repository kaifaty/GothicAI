#ifndef WATER_SURFACE_GLSL
#define WATER_SURFACE_GLSL

// The surface of the solver's water (graphics/watersolver.h): what its passes and its readers share.
// surfaceMap: height and the map's height (cm, NoWater where there is none), the waves' amplitude (cm), depth (m; where the
// solver has run dry minus the depth of the map's water).

const int   SurfaceGrid   = 512;
const float SurfaceCellCm = 25.0;
const float NoWater       = -1e6;
const float SurfaceWaterY = -1e5; // heights below are NoWater

// Water with a material of its own is drawn by its sheet. For all others there is none here: the height is NoWater and
// the map's one lies this far down, followed by the height over the map's (cm) and minus the depth (m).
const float KeptWater = -2e6;
bool keptWater(vec4 surface, out float level) {
  level = surface.y-KeptWater;
  return surface.y<1.5*NoWater;
  }

const int   TileCells = 16;
const int   TileCount = 31;
const int   EdgeCells = 8;

// A tile has a vertex per cell, per two or per four. Between these distances from the camera along x or z (m) a grid
// turns into the next one, and a tile that starts beyond the second has it. So both sides of a border between two
// densities have the same edge. A tile with a fall does not turn, only its edges bend to neighbours of another kind.
const int   Densities = 3;
const vec2  TwoM      = vec2(3.0, 5.0);
const vec2  FourM     = vec2(9.5, 12.0);
const uint  TileFall  = 1u<<16; // after the tile's x and z in 8 bits each
const int   TileEdge  = 17;     // bits of the edges at -x, +x, -z, +z that have to meet such a neighbour

// What is known of 8x8 cells lies in a buffer by address.
int groupAt(ivec2 cell) {
  const ivec2 g = (cell & (SurfaceGrid-1))/8;
  return g.y*(SurfaceGrid/8) + g.x;
  }
const uint WetSteps = 4u; // a group stays in work this long after its last water, until both copies of its state are still

// What the water leaves on the ground, by cell: the height it reached (cm) and when it was last there (s of the
// solver's time).
const vec2 NeverWet = vec2(NoWater, NoWater);
int traceAt(ivec2 cell) {
  const ivec2 a = cell & (SurfaceGrid-1);
  return a.y*SurfaceGrid + a.x;
  }

// Where water breaks up into drops (water_foam.comp).
struct Spray {
  vec4 pos; // cm, and the head the water loses there, m/s
  vec4 velocity; // of the water, m/s
  };
const uint MaxSprays = 64u;

ivec2 surfaceCell(vec2 worldXZ) { return ivec2(floor(worldXZ/SurfaceCellCm)) & (SurfaceGrid-1); }

#endif
