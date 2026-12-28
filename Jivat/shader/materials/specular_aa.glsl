#ifndef SPECULAR_AA_GLSL
#define SPECULAR_AA_GLSL

// Normal-variance specular antialiasing (Kaplanyan & Tokuyoshi, I3D 2019; Toksvig-style mip-difference variance
// for visibility-buffer tree resolve). Raises GGX perceptual roughness `roughness` (alpha = roughness^2) where
// the surface normal varies rapidly across a pixel footprint, suppressing highlight sparkle without blurring albedo.
const float SpecularAaVariance  = 0.25;
const float SpecularAaThreshold = 0.18;

float specularAaNormalVariance(float roughness, float normalVarianceSum, float variance, float threshold) {
  const float kernel = min(max(variance*normalVarianceSum, 0.0), max(threshold, 0.0));
  const float r2     = roughness*roughness;
  const float a2     = clamp(r2*r2 + kernel, 0.0, 1.0);
  return sqrt(sqrt(a2));
  }

float specularAaRoughness(float roughness, vec3 dnDx, vec3 dnDy, float variance, float threshold) {
  return specularAaNormalVariance(roughness, dot(dnDx, dnDx) + dot(dnDy, dnDy), variance, threshold);
  }

// Screen-space derivative variant for rasterized fragment passes (main.frag).
float specularAaScreen(float roughness, vec3 normal, float variance, float threshold) {
  return specularAaRoughness(roughness, dFdx(normal), dFdy(normal), variance, threshold);
  }

#endif
