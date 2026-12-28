#pragma once

#include <cstdint>

namespace FoliageWind {

// materials.json "foliage" (Material::foliage)
struct Params final {
  bool    on            = false;
  float   wind          = 1.f;   // times the bend, 0..4
  float   flutter       = 1.f;   // times the flutter, 0..4
  float   translucency  = 0.6f;  // the share of the sun a leaf lets through, 0..1
  uint8_t anchor        = 0;     // AnchorLine: the roots on the mesh's X axis; AnchorTree: a tree (foliagetree.h);
                                 // AnchorField: a row of a field of corn; AnchorAuto: automatic foliage (foliageauto.h);
                                 // AnchorBush: a bush/shrub (foliagebush.h)
  bool    rt            = true;  // false: excluded from the RT scene (no alpha-test ray loops for undergrowth)
  bool    castShadow    = true;  // false: casts no shadow map geometry (use screen-space contact shadows)
  float   shadowMaxDist = 0.f;   // cm: beyond this distance from the main camera, stops casting shadows (0: unlimited)
  float   cullPx        = 0.f;   // px: screen height under which the cluster is culled on GPU (0: unlimited)
  float   thin          = 0.f;   // 0..1: stochastic density thinning strength with distance
  float   cameraFade    = 0.f;   // cm: smooth dither fade when closer than this to the camera (0: off)
  float   tint          = 0.f;   // 0..0.3: organic spatial hue/brightness variation per bush (0: off)
  bool    operator==(const Params&) const = default;
  };

}
