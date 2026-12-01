#ifndef SKIN_WRINKLE_GLSL
#define SKIN_WRINKLE_GLSL

// Dynamic facial wrinkle maps in the skin G-buffer pass
// (reports/render-features/2026-12-01-skin-wrinkles/README.md, common/graphics/skinwrinkle.h).
// Paired with FaceRig::wrinkleWeights(): 4 x 7-bit weights packed into bits 0..27 of wrinkleIn.
// Bucket slots (mutually exclusive with BK_FRINGE / BK_GROUND / BK_VERGE / BK_TRACK):
//   fringeTex   = bindless index of {mask(RGBA), normal(DXT5nm), orm(optional)} in fringeMaps
//   fringeScale = strength in (0..2]
//   fringeTop0  = cavity in [0..0.5]
//   fringeTop1  = >0.5 when optional wrinkle ORM map is bound

vec4 unpackWrinkleWeights(uint bits) {
  return vec4(
    float((bits >>  0u) & 0x7Fu),
    float((bits >>  7u) & 0x7Fu),
    float((bits >> 14u) & 0x7Fu),
    float((bits >> 21u) & 0x7Fu)
  ) * (1.0 / 127.0);
  }

// Reoriented Normal Mapping (Barré-Brisebois & Hill 2012):
// rotates base skin micro-relief (pores) onto the dynamic wrinkle fold without washing out detail.
vec3 blendNormalRnm(vec3 baseN, vec3 detailN) {
  const vec3 t = baseN + vec3(0.0, 0.0, 1.0);
  const vec3 u = detailN * vec3(-1.0, -1.0, 1.0);
  return normalize(t * dot(t, u) - u * t.z);
  }

bool applySkinWrinkle(in Bucket mat, uint packedWrinkles, vec2 uv, vec2 dx, vec2 dy,
                      inout vec3 tangentNormal, inout vec3 albedo, inout vec3 orm) {
  if(packedWrinkles==0u)
    return false;
  const vec4  weights = unpackWrinkleWeights(packedWrinkles);
  const vec4  mask    = fringeTexture(0u, mat.fringeTex, uv, dx, dy);
  const float w       = clamp(dot(mask, weights) * mat.fringeScale, 0.0, 1.0);
  if(w<=1e-4)
    return false;

  const vec4  wnTex   = fringeTexture(1u, mat.fringeTex, uv, dx, dy);
  const vec2  wnXy    = wnTex.ag * 2.0 - 1.0; // DXT5nm: X in alpha, Y in green
  const vec3  wn      = vec3(wnXy, sqrt(max(0.0, 1.0 - dot(wnXy, wnXy))));
  const vec3  detailN = normalize(vec3(wn.xy * w, mix(1.0, wn.z, w)));
  tangentNormal       = blendNormalRnm(tangentNormal, detailN);

  const float cavity  = mat.fringeTop0;
  if(mat.fringeTop1>0.5) {
    const vec3 wOrm = fringeTexture(2u, mat.fringeTex, uv, dx, dy).rgb;
    orm.r   = mix(orm.r, orm.r * wOrm.r, w);
    orm.g   = mix(orm.g, wOrm.g, w);
    albedo *= mix(1.0, mix(1.0, wOrm.r, cavity), w);
    } else if(cavity>0.0) {
    const float crease = clamp(length(wn.xy) * w, 0.0, 1.0);
    orm.r  *= 1.0 - cavity * crease;
    albedo *= 1.0 - (cavity * 0.5) * crease;
    }
  return true;
  }

#endif
