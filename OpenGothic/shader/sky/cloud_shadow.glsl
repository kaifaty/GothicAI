#ifndef CLOUD_SHADOW_GLSL
#define CLOUD_SHADOW_GLSL

// Shared ground cloud shadow projection (used by direct_light.frag and kept in lockstep with clouds_volumetric.glsl).
// Kept free of sky_common.glsl globals so lighting shaders cannot collide with atmosphere constants.

const float CloudWeatherTileM = 18000.0; // must match VolumetricClouds::WeatherTileM

float evalCloudShadow(vec3 worldPosCm, vec3 sunDir, vec4 cloudParams, vec4 cloudWind, in sampler2D weatherTex) {
  if(cloudParams.w < 0.5 || sunDir.y <= 0.01)
    return 1.0;

  const float coverage = cloudParams.x;
  const float storm    = cloudParams.z;
  const float baseH    = cloudWind.z;
  const float topH     = cloudWind.w;
  const float hShadow  = mix(baseH, topH, 0.22);

  const vec3  posM     = worldPosCm * 0.01;
  const float sunY     = max(sunDir.y, 0.20);
  const float t        = max(hShadow - posM.y, 100.0) / sunY;
  const vec2  projXZ   = posM.xz + sunDir.xz * t + cloudWind.xy;

  // Macro cloud bank + medium sub-bank shadow modulation (aligned with sky weatherTex).
  const vec2  uv0      = projXZ / CloudWeatherTileM;
  const vec2  uv1      = (projXZ * 2.4 + vec2(920.0, -640.0)) / CloudWeatherTileM;
  const float w0       = textureLod(weatherTex, uv0, 1.0).b;
  const float w1       = textureLod(weatherTex, uv1, 1.5).r;
  const float field    = w0 * 0.68 + w1 * 0.32;

  const float thresh   = clamp(1.0 - coverage * 1.05, 0.08, 0.86);
  const float cloudCol = smoothstep(thresh - 0.12, thresh + 0.24, field) * (1.35 + storm * 1.25);

  const float lowFade  = smoothstep(0.02, 0.16, sunDir.y);
  const float minTrans = mix(0.28, 0.16, storm);
  const float rawTrans = mix(minTrans, 1.0, exp(-cloudCol * 1.50));
  return mix(1.0, rawTrans, lowFade);
  }

#endif
