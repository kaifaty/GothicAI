#ifndef MATERIAL_BRDF_GLSL
#define MATERIAL_BRDF_GLSL

#include "common.glsl"

vec3 materialF0(vec3 albedo, float metallic) {
  return mix(vec3(0.04), clamp(albedo, 0.0, 1.0), metallic);
  }

// Original textures are lit by Lambert alone, through textureAlbedo(), and our
// albedo targets are matched to them. A rough dielectric's GGX lobe is broad and
// uncoloured: it only lays a flat grey-blue veil the originals never get (+11%
// luminance and bluer on the crate pile at the same texel). Fade it from 0.5,
// where the lobe still forms a highlight, to 0.8, where it no longer depends on
// the view. Metals keep their specular in full.
float materialSpecularWeight(float roughness, float metallic) {
  return mix(1.0 - smoothstep(0.5, 0.8, roughness), 1.0, metallic);
  }

// Share of PBR environment specular handled by traced surface reflections (step 2b) vs L2 GI probes
// (step 2a). Matches UE5 Lumen Reflections' physical roughness split: smooth glass, wet stone,
// water-film surfaces and polished metal (roughness <= 0.30) take 100% traced RT reflections;
// medium-rough brushed/weathered metals transition smoothly into noise-free directional L2 GI probes
// over 0.30..0.45; rough dielectrics remain untouched (0.0) by materialSpecularWeight.
float surfaceReflWeight(float roughness, float metallic) {
  if(materialSpecularWeight(roughness, metallic) <= 0.0)
    return 0.0;
  return 1.0 - smoothstep(0.30, 0.45, roughness);
  }

vec3 materialSpecular(vec3 normal, vec3 view, vec3 light, vec3 f0, float roughness) {
  const float noL = max(dot(normal, light), 0.0);
  const float noV = max(dot(normal, view), 0.0);
  if(noL<=0.0 || noV<=0.0)
    return vec3(0.0);

  const vec3 sum = view + light;
  const vec3 h   = sum * inversesqrt(max(dot(sum,sum), 1e-8));
  const float noH = max(dot(normal, h), 0.0);
  const float voH = clamp(dot(view, h), 0.0, 1.0);

  // Perceptual roughness -> GGX slope variance. Keep the delta limit finite.
  const float alpha = max(roughness*roughness, 0.002025);
  const float a2    = alpha*alpha;
  const float denom = noH*noH*(a2 - 1.0) + 1.0;
  const float d     = a2 / max(M_PI*denom*denom, 1e-12);

  // Height-correlated Smith visibility: G2 / (4 * NoL * NoV).
  const float lambdaV = noL * sqrt(noV*noV*(1.0 - a2) + a2);
  const float lambdaL = noV * sqrt(noL*noL*(1.0 - a2) + a2);
  const float visibility = 0.5 / max(lambdaV + lambdaL, 1e-8);
  const float f = 1.0 - voH;
  const float f2 = f*f;
  const float schlick = f2*f2*f;
  const vec3 fresnel = f0 + (vec3(1.0) - f0)*schlick;
  return d * visibility * fresnel;
  }

vec3 materialBrdf(vec3 albedo, vec3 normal, vec3 view, vec3 light, vec3 orm) {
  const float metallic = orm.b;
  const vec3 diffuse = albedo * Fd_Lambert * (1.0 - metallic);
  const float weight = materialSpecularWeight(orm.g, metallic);
  if(weight<=0.0)
    return diffuse;
  return diffuse + materialSpecular(normal, view, light, materialF0(albedo, metallic), orm.g) * weight;
  }

vec3 materialEnvBrdf(vec3 f0, float roughness, float noV) {
  // Karis' analytical split-sum approximation (no integration LUT).
  const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
  const vec4 c1 = vec4( 1.0,  0.0425,  1.04, -0.04);
  const vec4 r  = roughness*c0 + c1;
  const float a004 = min(r.x*r.x, exp2(-9.28*noV))*r.x + r.y;
  const vec2 ab = vec2(-1.04, 1.04)*a004 + r.zw;
  return max(f0*ab.x + ab.y, vec3(0.0));
  }

// Charlie Fabric Sheen BRDF (Estevez & Kulla 2017, Sony Imageworks / Filament):
// Grazing micro-fiber scattering for coarse wool, linen, and velvet without lifting metallic rivets.
vec3 clothSheenColor(vec3 albedo, float sheen) {
  const vec3 fiberTint = mix(vec3(0.78), clamp(albedo * 1.45 + vec3(0.06), vec3(0.08), vec3(1.0)), 0.45);
  return clamp(fiberTint * clamp(sheen, 0.0, 1.0), vec3(0.0), vec3(1.0));
  }

float charlieDistribution(float roughness, float noH) {
  const float alpha  = max(roughness * roughness, 0.07);
  const float invR   = 1.0 / alpha;
  const float cos2h  = clamp(noH * noH, 0.0, 1.0);
  const float sin2h  = max(1.0 - cos2h, 0.0078125);
  return (2.0 + invR) * pow(sin2h, invR * 0.5) / (2.0 * M_PI);
  }

float neubeltVisibility(float noV, float noL) {
  return 1.0 / max(4.0 * (noL + noV - noL * noV), 1e-4);
  }

vec3 clothBrdf(vec3 albedo, vec3 normal, vec3 view, vec3 light, vec3 orm, float sheen) {
  const float noL = max(dot(normal, light), 0.0);
  const float noV = max(dot(normal, view), 0.0);
  const vec3  base = materialBrdf(albedo, normal, view, light, orm);
  if(noL<=0.0 || noV<=0.0 || sheen<=0.005)
    return base;
  const vec3  sum   = view + light;
  const vec3  h     = sum * inversesqrt(max(dot(sum, sum), 1e-8));
  const float noH   = max(dot(normal, h), 0.0);
  const vec3  sc    = clothSheenColor(albedo, sheen);
  const float d     = charlieDistribution(orm.g, noH);
  const float v     = neubeltVisibility(noV, noL);
  const float maxS  = max(sc.r, max(sc.g, sc.b));
  const float atten = max(1.0 - maxS * 0.25 * (1.0 - max(noV, noL)), 0.55);
  return base * atten + sc * (d * v * 0.65);
  }

// Grazing fiber retro-scatter under diffuse sky / GI probe irradiance (envLight is already /pi irradiance).
vec3 clothEnvSheen(vec3 albedo, vec3 envLight, vec3 normal, vec3 view, float roughness, float sheen) {
  if(sheen<=0.005)
    return vec3(0.0);
  const float noV = clamp(dot(normal, view), 0.0, 1.0);
  const float rim = pow(1.0 - noV, 2.5) * mix(0.18, 0.34, clamp(roughness, 0.0, 1.0));
  return envLight * clothSheenColor(albedo, sheen) * rim;
  }

#endif
