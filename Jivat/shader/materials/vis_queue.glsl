#ifndef VIS_QUEUE_GLSL
#define VIS_QUEUE_GLSL

// One payload selects one raster queue. Hardware reads the low ends
// at offsets 0, cap, 2*cap and 3*cap (VisBuffer). Each partner reads
// backwards from the high end. Per-queue order and limits are unchanged.
// The tail is independent of raster admission and spans both Hi-Z passes.
uint visSwIndex(uint cap, uint i)      { return cap - 1u - i; }
uint visAtIndex(uint cap, uint i)      { return cap + i; }
uint visSwAtIndex(uint cap, uint i)    { return 2u*cap - 1u - i; }
uint visAtTwoIndex(uint cap, uint i)   { return 2u*cap + i; }
uint visDispIndex(uint cap, uint i)    { return 3u*cap - 1u - i; }
uint visHwTwoIndex(uint cap, uint i)   { return 3u*cap + i; }
uint visVoxelIndex(uint cap, uint i)   { return 4u*cap - 1u - i; }
uint visRetestIndex(uint cap, uint i)  { return 4u*cap + 2u*i; }

#endif
