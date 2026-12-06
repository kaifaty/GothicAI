#pragma once

#include <Tempest/Pixmap>

namespace Grass {

// Procedural / built-in 1024x1024 4-strip botanical PBR blade atlas (reports/render-features/2026-12-06-grass-pbr-flora):
//   Strip 0: lush meadow fescue (fine parallel vascular ribs, glossy waxy cuticle, subtle pale tip)
//   Strip 1: broad forest sedge (pronounced central V-keel, coarser veins, organic dark micro-flecks, damp sheath)
//   Strip 2: warm mature meadow grass (olive-gold marbling, weathered edges, sun-bleached upper quarter)
//   Strip 3: senescent golden-straw stalk (fibrous straw ridges, stem node ring, matte rough tip)
//
// Encoding (linear RGBA8, safe for hardware mipmapping across strips):
//   albedo: neutral-mean RGB modulation * 0.5 (128 = 1.0x multiplier on local terrain/blade color)
//   normal: tangent-space normal (nx*0.5+0.5, ny*0.5+0.5, nz*0.5+0.5, 255)
//   orm:    R = micro-AO, G = roughness, B = translucency multiplier, A = dry/parched straw tint mask
struct BladeAtlasPixmaps final {
  Tempest::Pixmap albedo;
  Tempest::Pixmap normal;
  Tempest::Pixmap orm;
  };

// Generates the 512x512 4-strip PBR atlas deterministically on CPU (used when no override DDS/PNG is in OPENGOTHIC_CONTENT).
BladeAtlasPixmaps buildBladeAtlas();

}
