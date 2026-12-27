#ifndef WATER_SURFACE_GLSL
#define WATER_SURFACE_GLSL

// The surface of the solver's water (graphics/watersolver.h): what its passes and its readers share.
// surfaceMap: height and the map's height (cm, NoWater where there is none), the waves' amplitude (cm), depth (m).

const int   SurfaceGrid   = 512;
const float SurfaceCellCm = 25.0;
const float NoWater       = -1e6;
const float SurfaceWaterY = -1e5; // heights below are NoWater

const int   TileCells = 16;
const int   TileCount = 31;
const int   EdgeCells = 8;

// The fine grid turns into the coarse one over these distances from the camera along x or z, m. A tile that starts
// beyond the second is coarse, so both sides of a border between the densities have the same edge.
const float FineM   = 18.0;
const float CoarseM = 23.0;

ivec2 surfaceCell(vec2 worldXZ) { return ivec2(floor(worldXZ/SurfaceCellCm)) & (SurfaceGrid-1); }

// The current of a river that nothing else is known about, from its slope (m/s).
vec2 riverCurrentOfSlope(vec2 slope) {
  const float s = length(slope);
  return s>0.003 ? -slope/s*min(14.0*sqrt(s), 3.0)*smoothstep(0.003, 0.01, s) : vec2(0.0);
  }

#endif
