// The queue runs from the camera outwards. The first slices are short: a few near clusters close most of the screen, and each
// slice is rasterized against the pyramid of those before it.
uint voxelSliceBegin(uint count, uint slice, uint slices) {
  const float f = float(slice)/float(slices);
  return slice>=slices ? count : uint(float(count)*f*f);
  }
