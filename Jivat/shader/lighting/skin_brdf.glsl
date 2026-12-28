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
// preserves 1.0 at noL = 1.0 (zero hue shift on front-lit faces) while adding a restrained warm dermal
// scattering band across nose ridge, cheekbones, jaw, neck, and arms without pushing tanned skin into copper under sunset.
vec3 skinDiffuseWrap(float noL) {
  const float base = max(noL, 0.0);
  const vec3  wrap = clamp((vec3(noL) + vec3(0.16, 0.10, 0.06)) / vec3(1.16, 1.10, 1.06), vec3(0.0), vec3(1.0));
  const float term = exp(-pow((noL - 0.04) / 0.26, 2.0));
  const vec3  hemo = vec3(0.022, 0.010, 0.004) * term;
  return mix(vec3(base), wrap, 0.50) + hemo;
  }

// Thin-feature backlit translucency (ears, nose wings, grazing jaw rim): strictly requires shadow > 0, grazing view
// angle (1 - N.V), and light coming from behind/side (dot(-L, V) > 0).
vec3 skinBackscatter(vec3 normal, vec3 view, vec3 lightDir, float noL) {
  const float rim  = pow(clamp(1.0 - max(dot(normal, view), 0.0), 0.0, 1.0), 2.5);
  const float back = pow(clamp(dot(-lightDir, view), 0.0, 1.0), 2.5);
  const float side = smoothstep(0.35, -0.20, noL);
  return vec3(1.0, 0.36, 0.16) * (0.11 * rim * back * side);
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

// Multi-scatter dermal occlusion (Jimenez 2016 / UE5 Skin): red wavelengths bounce deeper inside skin
// folds (clavicles, neck creases, fingers, eyelids) than blue, preventing muddy grey ambient shadows.
vec3 skinMultiScatterAo(float ao) {
  const float a = clamp(ao, 0.0, 1.0);
  return vec3(pow(a, 0.78), pow(a, 1.08), pow(a, 1.42));
  }

// Per-pixel skin biology encoding in unused `gbufOrm.b` (backwards-compatible with legacy `orm.b == 0`):
//   orm.b <  0.02 -> default neutral skin (sssMask = 1.0, backscatter = 1.0)
//   orm.b >= 0.02 -> explicit per-pixel biology:
//                    0.04 = dense beard/stubble/dirt (suppresses red wrap & glossy sebum)
//                    0.50 = normal thick body/cheek skin (full SSS, restrained backscatter)
//                    1.00 = thin translucent features (ears, nostrils, finger webs -> stronger backlit glow)
float skinSssMask(vec3 albedo, float ormB, bool ownMaterial) {
  const float baseMask = skinFeatureMask(albedo, ownMaterial);
  if(!ownMaterial || ormB < 0.02)
    return baseMask;
  return baseMask * smoothstep(0.04, 0.35, ormB);
  }

float skinBackscatterScale(float ormB, bool ownMaterial) {
  if(!ownMaterial || ormB < 0.02)
    return 1.0;
  return mix(0.25, 1.35, smoothstep(0.35, 0.95, ormB));
  }

// Dual-lobe sebum/micro-skin GGX specular (F0 = 0.028) + cavity occlusion & subtle vellus peach-fuzz rim.
// Keep the primary lobe satin-matte on weathered custom skin so angled sun never flashes white ridges on creases,
// and broad/gentle on 156-vertex legacy heads without normal/ORM maps.
vec3 skinSpecular(vec3 albedo, vec3 normal, vec3 view, vec3 lightDir, float ormRoughness, float ormAo, float ormB, bool ownMaterial) {
  const float r1    = ownMaterial ? clamp(ormRoughness, 0.34, 0.82) : 0.56;
  const float r2    = clamp(r1 * 1.65, 0.60, 0.94);
  const float mask  = skinSssMask(albedo, ormB, ownMaterial);
  const float cav   = ownMaterial ? mix(0.35, 1.0, clamp(ormAo, 0.0, 1.0)) : 1.0;
  const float scale = (ownMaterial ? 0.72 : 0.24) * mask * cav;
  if(scale<=0.0)
    return vec3(0.0);
  const vec3  s1     = materialSpecular(normal, view, lightDir, vec3(SkinF0), r1);
  const vec3  s2     = materialSpecular(normal, view, lightDir, vec3(SkinF0), r2);
  const float noV    = max(dot(normal, view), 0.0);
  const float vellus = ownMaterial ? pow(1.0 - noV, 4.0) * 0.055 * mask * cav : 0.0;
  return (0.55 * s1 + 0.45 * s2) * scale + vec3(1.0, 0.94, 0.88) * (vellus * Fd_Lambert);
  }

// Complete direct-light skin response per unit of shadowed irradiance (`lightColor * shadowOnly`).
vec3 skinDirectRadiance(vec3 albedo, vec3 normal, vec3 view, vec3 lightDir, float ormRoughness, float ormAo, float ormB, bool ownMaterial) {
  const float noL   = dot(normal, lightDir);
  const float mask  = skinSssMask(albedo, ormB, ownMaterial);
  const float bsMul = skinBackscatterScale(ormB, ownMaterial);
  const vec3  wrap  = mix(vec3(max(noL, 0.0)), skinDiffuseWrap(noL) + skinBackscatter(normal, view, lightDir, noL) * bsMul, mask);
  const vec3  diff  = albedo * Fd_Lambert * wrap;
  const vec3  spec  = skinSpecular(albedo, normal, view, lightDir, ormRoughness, ormAo, ormB, ownMaterial) * max(noL, 0.0);
  return diff + spec;
  }

// Environment Fresnel satin sheen + subtle vellus rim for skin in ambient/GI passes (never runs mirror RT SurfaceRefl).
vec3 skinEnvSpecular(vec3 albedo, vec3 envLight, vec3 normal, vec3 view, float ormRoughness, float ormB, bool ownMaterial) {
  const float r     = ownMaterial ? clamp(ormRoughness, 0.38, 0.82) : 0.62;
  const float mask  = skinSssMask(albedo, ormB, ownMaterial);
  const float scale = (ownMaterial ? 0.46 : 0.16) * mask;
  if(scale<=0.0)
    return vec3(0.0);
  const float noV    = max(dot(normal, view), 0.0);
  const float vellus = ownMaterial ? pow(1.0 - noV, 4.0) * 0.045 * mask : 0.0;
  return envLight * (materialEnvBrdf(vec3(SkinF0), r, noV) * scale + vec3(1.0, 0.94, 0.88) * vellus);
  }

#endif
