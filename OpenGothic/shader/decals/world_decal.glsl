#ifndef WORLD_DECAL_GLSL
#define WORLD_DECAL_GLSL

const uint WorldDecalFlagStain          = 1u << 0;
const uint WorldDecalFlagCustomNormal   = 1u << 1;
const uint WorldDecalFlagNormalDxt5nm   = 1u << 2;
const uint WorldDecalFlagCustomOrm      = 1u << 3;

const uint WorldDecalApplyFlagHasOrm    = 1u << 0;

struct WorldDecalGpu {
  vec4 centerFade;    // xyz = world center (cm), w = effective opacity (opacity * distanceFade)
  vec4 axisU;         // xyz = half-extent U axis (cm), w = atlas tile index (0..7) or < 0 for custom texture
  vec4 axisV;         // xyz = half-extent V projection normal (cm), w = uintBitsToFloat(flags)
  vec4 axisW;         // xyz = half-extent W axis (cm), w = angleFade midpoint (0..0.95)
  vec4 tintSeed;      // rgb = albedo/stain tint, w = seed phase (0..1)
  vec4 pbrParams;     // x = roughness, y = ao, z = metallic, w = ormWeight
  vec4 normalParams;  // x = normalStrength, y = flattenNormal, z = uvFlipFlags, w = reserved
  };

bool isWorldDecalExcluded(const float hint, const bool hasOrm, const float ormAlpha) {
  // Note: do NOT exclude bit 2 (ATEST) here — Material::loadAlphaFunc classifies all non-DXT1 opaque
  // PNG/RGBA8/DXT5 landscape & building surfaces (e.g. standalone worlds and remastered stone) as AlphaTest.
  // Dedicated hint bits protect water, characters, foliage, tree crowns, glowing windows, and embers.
  if(isGBufWater(hint) || isGBufSkin(hint) || isGBufHair(hint) || isGBufEye(hint) ||
     isGBufFoliage(hint) || isGBufCrown(hint) || isGBufWindow(hint) || isGBufCloth(hint))
    return true;
  // Emissive meshes (embers/charcoal): orm.a in (0.5, 0.995).
  if(hasOrm && ormAlpha > 0.5 && ormAlpha < 0.995)
    return true;
  return false;
  }

#endif
