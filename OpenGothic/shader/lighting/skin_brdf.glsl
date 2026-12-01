#ifndef SKIN_BRDF_GLSL
#define SKIN_BRDF_GLSL

#include "common.glsl"
#include "lighting/material_brdf.glsl"

// Physically based human skin shading (reports/render-features/2026-12-01-skin-sss/README.md):
//   1) Chromatic hemoglobin terminator wrap (red scatters ~2.4 mm past N.L = 0, green ~0.85 mm, blue ~0.32 mm)
//   2) Subtle grazing backlit translucency on thin features (ears, nostrils, cheek rim)
//   3) Dual-lobe sebum/epidermis GGX specular (F0 = 0.028, IOR ~1.4)
// Paired with 2-pass Separable Screen-Space SSS (shader/sss/sss_blur.frag) for soft shadow-edge scattering.

const float SkinF0 = 0.028;

// Scalar envelope for shadow-map evaluation: allows red wrap light to reach ~20 deg past the geometric terminator
// without wasting shadow lookups on the deep back of the head.
float skinShadowTerm(float noL) {
  return clamp((noL + 0.35) / 1.35, 0.0, 1.0);
  }

// Analytical fit to Penner & Borshukov (GPU Pro 2) pre-integrated skin diffuse curve:
// preserves 1.0 at noL = 1.0 (zero hue shift on front-lit faces) while adding a restrained rose-peach hemoglobin
// scattering band (~0.14 R / 0.07 G / 0.03 B at noL = 0) across nose ridge, cheekbones, jaw, neck, and arms.
vec3 skinDiffuseWrap(float noL) {
  const float base = max(noL, 0.0);
  const vec3  wrap = clamp((vec3(noL) + vec3(0.20, 0.10, 0.04)) / vec3(1.20, 1.10, 1.04), vec3(0.0), vec3(1.0));
  const float term = exp(-pow((noL - 0.04) / 0.26, 2.0));
  const vec3  hemo = vec3(0.038, 0.014, 0.004) * term;
  return mix(vec3(base), wrap, 0.60) + hemo;
  }

// Thin-feature backlit translucency (ears, nose wings, grazing jaw rim): strictly requires shadow > 0, grazing view
// angle (1 - N.V), and light coming from behind/side (dot(-L, V) > 0).
vec3 skinBackscatter(vec3 normal, vec3 view, vec3 lightDir, float noL) {
  const float rim  = pow(clamp(1.0 - max(dot(normal, view), 0.0), 0.0, 1.0), 2.5);
  const float back = pow(clamp(dot(-lightDir, view), 0.0, 1.0), 2.5);
  const float side = smoothstep(0.35, -0.20, noL);
  return vec3(1.0, 0.28, 0.10) * (0.18 * rim * back * side);
  }

// Legacy Gothic heads & naked bodies bake dark eyes, brows, beard, blonde/brown hair and tunic cloth onto the skin
// texture (`textureAlbedo` space ~0..2.5). Custom PBR skin (`ownMaterial == true`) applies full skin shading
// unconditionally; legacy textures softly gate out dark cloth/brows, neutral grey/sclera, and olive-yellow hair.
float skinFeatureMask(vec3 albedo, bool ownMaterial) {
  if(ownMaterial)
    return 1.0;
  const float luma   = dot(albedo, vec3(0.2125, 0.7154, 0.0721));
  const float rInv   = 1.0 / max(albedo.r, 0.05);
  const float bright = smoothstep(0.22, 0.50, luma);
  const float warm   = smoothstep(0.18, 0.42, (albedo.r - albedo.b) * rInv);
  const float peach  = smoothstep(0.15, 0.34, (albedo.r - albedo.g) * rInv);
  return bright * warm * peach;
  }

// Dual-lobe sebum/micro-skin GGX specular (F0 = 0.028).
// On 156-vertex legacy heads without normal/ORM maps, keep specular broad and gentle so low-poly mouth/hair facets
// never pick up harsh plastic streaks.
vec3 skinSpecular(vec3 albedo, vec3 normal, vec3 view, vec3 lightDir, float ormRoughness, bool ownMaterial) {
  const float r1    = ownMaterial ? clamp(ormRoughness, 0.25, 0.75) : 0.56;
  const float r2    = clamp(r1 * 1.65, 0.55, 0.92);
  const float scale = (ownMaterial ? 1.0 : 0.24) * skinFeatureMask(albedo, ownMaterial);
  if(scale<=0.0)
    return vec3(0.0);
  const vec3 s1 = materialSpecular(normal, view, lightDir, vec3(SkinF0), r1);
  const vec3 s2 = materialSpecular(normal, view, lightDir, vec3(SkinF0), r2);
  return (0.70 * s1 + 0.30 * s2) * scale;
  }

// Complete direct-light skin response per unit of shadowed irradiance (`lightColor * shadowOnly`).
vec3 skinDirectRadiance(vec3 albedo, vec3 normal, vec3 view, vec3 lightDir, float ormRoughness, bool ownMaterial) {
  const float noL   = dot(normal, lightDir);
  const float mask  = skinFeatureMask(albedo, ownMaterial);
  const vec3  wrap  = mix(vec3(max(noL, 0.0)), skinDiffuseWrap(noL) + skinBackscatter(normal, view, lightDir, noL), mask);
  const vec3  diff  = albedo * Fd_Lambert * wrap;
  const vec3  spec  = skinSpecular(albedo, normal, view, lightDir, ormRoughness, ownMaterial) * max(noL, 0.0);
  return diff + spec;
  }

// Environment Fresnel satin sheen for skin in ambient/GI probe passes (never runs mirror RT SurfaceRefl).
vec3 skinEnvSpecular(vec3 albedo, vec3 envLight, vec3 normal, vec3 view, float ormRoughness, bool ownMaterial) {
  const float r     = ownMaterial ? clamp(ormRoughness, 0.28, 0.75) : 0.62;
  const float scale = (ownMaterial ? 0.85 : 0.16) * skinFeatureMask(albedo, ownMaterial);
  if(scale<=0.0)
    return vec3(0.0);
  const float noV = max(dot(normal, view), 0.0);
  return envLight * materialEnvBrdf(vec3(SkinF0), r, noV) * scale;
  }

#endif
