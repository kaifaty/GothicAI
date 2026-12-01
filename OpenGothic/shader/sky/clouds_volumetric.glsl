#ifndef CLOUDS_VOLUMETRIC_GLSL
#define CLOUDS_VOLUMETRIC_GLSL

#include "sky/sky_common.glsl"
#include "sky/cloud_shadow.glsl"

// Volumetric 3D clouds, cirrus layer, multi-scattering lighting and ground cloud shadows
// (reports/render-features/2026-12-01-volumetric-clouds/README.md).

const float CloudShapeScale   = 1.0 / 5200.0;
const float CloudDetailScale  = 1.0 / 680.0;
const float CloudMaxDistM     = 120000.0;
const float CirrusHeightM     = 6200.0;

float cloudRemap(float v, float lo0, float hi0, float lo1, float hi1) {
  return lo1 + (v - lo0) * (hi1 - lo1) / max(hi0 - lo0, 1e-5);
  }

float cloudHG(float cosTheta, float g) {
  const float g2    = g * g;
  const float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
  return (1.0 - g2) / (4.0 * M_PI * denom * sqrt(denom));
  }

float cloudDualPhase(float cosTheta, float gScale) {
  const float fwd  = cloudHG(cosTheta,  0.72 * gScale);
  const float back = cloudHG(cosTheta, -0.25 * gScale);
  return mix(back, fwd, 0.70);
  }

// Vertical cloud profile: flat wide cumulus base with rounded billowy dome / towering tops.
float cloudHeightGradient(float h, float cloudType) {
  const float topStart  = mix(0.28, 0.56, cloudType);
  const float topEnd    = mix(0.62, 0.96, cloudType);
  const float botFade   = smoothstep(0.0, 0.08, h);
  const float topFade   = 1.0 - smoothstep(topStart, topEnd, h);
  return botFade * topFade;
  }

// Ray-sphere intersection returning near and far positive intersections (tNear <= tFar).
vec2 cloudIntersectShell(vec3 ro, vec3 rd, float radius) {
  const float b = dot(ro, rd);
  const float c = dot(ro, ro) - radius * radius;
  const float d = b * b - c;
  if(d < 0.0)
    return vec2(-1.0);
  const float s = sqrt(d);
  return vec2(-b - s, -b + s);
  }

// Evaluate 3D cloud extinction density sigma_t (1/m) at world position posM (meters, Y above ground).
float sampleCloudDensity(vec3 posM, float heightFrac, float isNight, vec4 cloudParams, vec4 cloudWind,
                         in sampler2D weatherTex, in sampler3D shapeTex, in sampler3D detailTex,
                         bool cheap) {
  if(heightFrac <= 0.001 || heightFrac >= 0.999)
    return 0.0;

  const float coverage = cloudParams.x;
  const float sigmaT   = cloudParams.y;
  const float storm    = cloudParams.z;

  // Wind shear tilts cumulus tops gently in the wind direction.
  const vec2  windOff   = cloudWind.xy + vec2(120.0, 45.0) * heightFrac;
  const vec2  weatherUv = (posM.xz + windOff) / CloudWeatherTileM;
  const vec4  weather   = textureLod(weatherTex, weatherUv, 0.0);

  // Fair weather leaves wide open sky windows; storms form cohesive Gothic storm banks with sculpted breaks.
  const float localCov  = clamp(mix(weather.r, 0.26 + weather.r * 0.74, storm), 0.0, 1.0);
  const float nightTrim = mix(1.0, 0.78, isNight * (1.0 - storm));
  // Broaden cloud bases slightly so adjacent towers merge into realistic flat-bottomed cumulus ridges.
  const float baseMerge = (1.0 - heightFrac) * 0.14 * smoothstep(0.0, 0.12, heightFrac) * localCov;
  const float effCov    = clamp(coverage * mix(0.0, mix(1.58, 1.02, storm), localCov) * nightTrim + baseMerge, 0.0, mix(0.98, 0.86, storm));
  if(effCov <= 0.10)
    return 0.0;

  const float cloudType = mix(weather.g, min(weather.g + 0.35, 1.0), storm);
  const float hGrad     = cloudHeightGradient(heightFrac, cloudType);
  if(hGrad <= 0.001)
    return 0.0;

  // Base 3D Perlin-Worley shape carved by inverted Worley FBM (broad organic banks, turbulent storm undersides).
  const vec3  shapeUvw  = (posM + vec3(windOff.x, 0.0, windOff.y)) * CloudShapeScale;
  const vec4  shape     = textureLod(shapeTex, shapeUvw, 0.0);
  const float lowFbm    = shape.g * 0.625 + shape.b * 0.25 + shape.a * 0.125;
  float       baseCloud = clamp(cloudRemap(shape.r, (1.0 - lowFbm) * mix(0.26, 0.40, storm), 1.0, 0.0, 1.0), 0.0, 1.0);
  baseCloud            *= hGrad;

  // Apply coverage threshold to form bold sculpted cumulus banks with clean sky breaks.
  const float covThresh = clamp(1.0 - effCov, 0.06, 0.94);
  float d = clamp(cloudRemap(baseCloud, covThresh, 1.0, 0.0, 1.0), 0.0, 1.0);
  if(d <= 0.001)
    return 0.0;

  // High-frequency 64^3 Worley erosion + turbulent curl-wisp perturbation on cloud rims & storm undersides.
  if(!cheap) {
    const vec3  detUvw = (posM + vec3(windOff.x * 1.15, heightFrac * 240.0, windOff.y * 1.15)) * CloudDetailScale;
    const vec4  det    = textureLod(detailTex, detUvw, 0.0);
    const float detFbm = det.r * 0.625 + det.g * 0.25 + det.b * 0.125;
    // Turbulent curl channel (det.a) organically ruffles rims and breaks up smooth silhouette blobs.
    const float curl   = (det.a - 0.5) * mix(0.22, 0.30, storm) * smoothstep(0.06, 0.55, heightFrac);
    const float detMod = clamp(mix(detFbm, 1.0 - detFbm, clamp(heightFrac * 3.0, 0.0, 1.0)) + curl, 0.0, 1.0);
    d = clamp(cloudRemap(d, detMod * 0.38, 1.0, 0.0, 1.0), 0.0, 1.0);
    }

  // Height density profile: crisp flat base, calibrated optical thickness so storm rays sculpt 3D relief instead of saturating.
  const float densityProfile = smoothstep(0.0, 0.14, heightFrac) * mix(0.95, 0.65, storm);
  return max(d, 0.0) * densityProfile * sigmaT;
  }

// Compute optical depth along the sun/moon light ray from posM through the cloud shell.
float marchCloudLight(vec3 posM, vec3 lightDir, float baseH, float topH, float isNight,
                      vec4 cloudParams, vec4 cloudWind,
                      in sampler2D weatherTex, in sampler3D shapeTex, in sampler3D detailTex,
                      int lightSteps) {
  const float thickness = max(topH - baseH, 200.0);
  // Gently clamp grazing sun elevation so sunset rays still illuminate cloud flanks cleanly.
  const vec3  lDir      = normalize(vec3(lightDir.x, max(lightDir.y, 0.10), lightDir.z));
  float       stepLen   = thickness * 0.065;
  float       opticalD  = 0.0;
  float       t         = stepLen * 0.5;

  for(int i = 0; i < lightSteps; ++i) {
    const vec3  p = posM + lDir * t;
    const float h = (p.y - baseH) / thickness;
    if(h >= 1.0)
      break;
    const float d = sampleCloudDensity(p, h, isNight, cloudParams, cloudWind, weatherTex, shapeTex, detailTex, true);
    opticalD += d * stepLen;
    t        += stepLen;
    stepLen  *= 1.65;
    }
  return opticalD;
  }

// 3-octave Wrenninge / Schneider multi-scattering light factor with soft silver-lining knee.
float evalMultiScatter(float opticalDepth, float cosTheta, float powder) {
  float sum = 0.0;
  float a   = 1.0;
  float b   = 1.0;
  float c   = 1.0;
  for(int k = 0; k < 3; ++k) {
    sum += a * exp(-opticalDepth * b) * cloudDualPhase(cosTheta, c);
    a   *= 0.52;
    b   *= 0.48;
    c   *= 0.50;
    }
  const float raw = sum * powder;
  // Softly tame extreme on-axis forward-scatter peaks right next to the solar disc so silver lining stays golden.
  return raw / (1.0 + raw * 0.85);
  }

// Main 3D volumetric cloud raymarch returning vec4(scatteredRadiance, transmittance)
// in normalised skyLUT radiance units (before GSunIntensity * exposure).
vec4 raymarchVolumetricClouds(vec3 camPosM, vec3 rayDir, vec3 sunDir, float isNight, float GSunIntensity,
                              vec4 cloudParams, vec4 cloudWind,
                              in sampler2D skyLUT, in sampler2D tLUT,
                              in sampler2D weatherTex, in sampler3D shapeTex, in sampler3D detailTex,
                              in sampler2D cirrusTex,
                              float jitter, int maxSteps, int lightSteps) {
  if(cloudParams.w < 0.5)
    return vec4(0.0, 0.0, 0.0, 1.0);

  // Below horizon: no clouds visible above planet surface.
  if(rayDir.y < -0.015)
    return vec4(0.0, 0.0, 0.0, 1.0);

  const float baseH     = cloudWind.z;
  const float topH      = cloudWind.w;
  const float thickness = max(topH - baseH, 200.0);
  const float storm     = cloudParams.z;
  const float plY       = max(camPosM.y, 0.0);
  const vec3  planetRo  = vec3(0.0, RPlanet + plY, 0.0);

  // Intersect spherical cloud shell [RPlanet + baseH, RPlanet + topH]
  const vec2 hitBot = cloudIntersectShell(planetRo, rayDir, RPlanet + baseH);
  const vec2 hitTop = cloudIntersectShell(planetRo, rayDir, RPlanet + topH);

  float tStart = max(0.0, hitBot.y);
  float tEnd   = min(hitTop.y, CloudMaxDistM);
  if(tEnd <= tStart || hitTop.y < 0.0)
    return vec4(0.0, 0.0, 0.0, 1.0);

  // Also abort if ray hits planet before reaching cloud shell
  const float groundT = rayIntersect(planetRo, rayDir, RPlanet);
  if(groundT > 0.0 && groundT < tStart)
    return vec4(0.0, 0.0, 0.0, 1.0);

  // Choose active primary celestial light (sun by day/twilight, moon by night)
  const vec3  moonDir     = normalize(vec3(-1.0, 1.0, 0.0));
  const float sunUp       = smoothstep(-0.06, 0.08, sunDir.y);
  const vec3  lightDir    = sunUp > 0.01 ? sunDir : moonDir;
  const float cosTheta    = dot(rayDir, lightDir);

  // Direct light colour at cloud altitude in normalised skyLUT units
  const vec3  midCloudPos = vec3(0.0, RPlanet + baseH + thickness * 0.45, 0.0);
  const vec3  sunTrans    = textureLUT(tLUT, midCloudPos, sunDir);
  // Subtle silver-blue moon rim at night (never brighter than the moon disc itself!)
  const vec3  moonFlux    = (NightAmbient / max(GSunIntensity, 1.0)) * isNight * 0.38;
  // Slightly soften direct solar energy in storm (upper clouds filter sunlight while keeping bright silver breaks)
  const vec3  directFlux  = sunTrans * sunUp * mix(1.0, 0.58, storm) + moonFlux * (1.0 - sunUp * 0.85);

  // Ambient sky light sampled from Hillaire skyLUT (zenith + mid-sky average)
  const vec3  skyZenith   = textureSkyLUT(skyLUT, planetRo, vec3(0.0, 1.0, 0.0), sunDir);
  const vec3  skyMid      = textureSkyLUT(skyLUT, planetRo, normalize(vec3(rayDir.x, 0.30, rayDir.z)), sunDir);
  const vec3  skyHorizon  = textureSkyLUT(skyLUT, planetRo, normalize(vec3(rayDir.x, max(rayDir.y, 0.01), rayDir.z)), sunDir);
  const float nightDim    = mix(1.0, 0.55, isNight * (1.0 - storm));
  const vec3  ambientTop  = (skyZenith * 0.55 + skyMid * 0.45) * mix(1.12, 1.22, storm) * nightDim;
  // Cloud undersides keep deep Gothic maritime blue-slate bounce in storms; soft bright bounce on sunny days
  const vec3  groundTint  = mix(vec3(0.76, 0.78, 0.82), vec3(0.56, 0.64, 0.76), storm);
  const vec3  ambientBot  = skyMid * groundTint * mix(0.86, 0.96, storm) * nightDim;

  // Adaptive step sizing across the intersected chord
  const float rayLen      = tEnd - tStart;
  const float baseStep    = rayLen / float(maxSteps);
  float       t           = tStart + baseStep * jitter;

  vec3  scattered    = vec3(0.0);
  float transmittance = 1.0;
  float weightedDist  = 0.0;
  float weightSum     = 0.0;
  int   emptySteps    = 0;

  for(int i = 0; i < maxSteps; ++i) {
    if(t >= tEnd || transmittance < 0.015)
      break;

    // March 2x faster through empty sky; drop back to 1x fine detail inside clouds
    const bool  coarse = (emptySteps >= 3);
    const float dt     = coarse ? baseStep * 1.85 : baseStep;

    const vec3  pSph   = planetRo + rayDir * t;
    const float altM   = length(pSph) - RPlanet;
    const float hFrac  = (altM - baseH) / thickness;

    // World-space horizontal position (camera-anchored in meters + shell travel)
    const vec3  posM   = vec3(camPosM.x + rayDir.x * t, altM, camPosM.z + rayDir.z * t);

    const float dens = sampleCloudDensity(posM, hFrac, isNight, cloudParams, cloudWind,
                                          weatherTex, shapeTex, detailTex, coarse);

    if(dens > 0.0005) {
      // If we entered a cloud on a coarse stride, step back slightly to preserve sharp edges
      if(coarse) {
        t         -= baseStep * 0.85;
        emptySteps = 0;
        continue;
        }
      emptySteps = 0;

      const float stepTau = dens * dt;
      const float stepTr  = exp(-stepTau);

      // Light march toward sun/moon
      const float lightTau = marchCloudLight(posM, lightDir, baseH, topH, isNight,
                                             cloudParams, cloudWind,
                                             weatherTex, shapeTex, detailTex, lightSteps);

      // Soft powder effect boosts sculptural creases away from the sun
      const float powder = mix(1.0, 1.0 - 0.62 * exp(-dens * 42.0), clamp(1.0 - cosTheta * 0.5, 0.0, 1.0));
      const float ms     = evalMultiScatter(lightTau, cosTheta, powder);

      // Direct sunlight (4*pi phase normalisation -> crisp sunlit white tops over blue sky) + sky/ground ambient bounce.
      // Droplets scatter rather than absorb; storms carve slate-grey bellies against brighter silver breaks.
      const vec3  ambCol     = mix(ambientBot, ambientTop, smoothstep(0.0, 0.80, hFrac));
      const float stormRelief = mix(1.0, mix(0.62, 1.48, exp(-lightTau * 0.24)), storm);
      const float ambOcc     = mix(0.58, 1.0, exp(-lightTau * 0.30)) * stormRelief;
      const vec3  albedo     = mix(vec3(0.98), vec3(0.86, 0.90, 0.96), storm * (1.0 - hFrac * 0.45));
      const vec3  S          = albedo * (directFlux * (ms * 10.5) + ambCol * (ambOcc * mix(0.72, 0.90, storm)));

      // Analytical energy-conserving segment integration (Hillaire 2016)
      const vec3  S_int  = S * (1.0 - stepTr);
      scattered         += transmittance * S_int;

      const float w      = transmittance * (1.0 - stepTr);
      weightedDist      += t * w;
      weightSum         += w;
      transmittance     *= stepTr;
      } else {
      emptySteps++;
      }

    t += dt;
    }

  // High-altitude crisp 1024^2 cirrus wisps above cumulus layer (1 cheap tap when sky gaps are visible)
  if(transmittance > 0.04 && rayDir.y > 0.04) {
    const vec2 hitCirrus = cloudIntersectShell(planetRo, rayDir, RPlanet + CirrusHeightM);
    if(hitCirrus.y > 0.0 && hitCirrus.y < CloudMaxDistM * 1.4) {
      const vec2  cPos   = camPosM.xz + rayDir.xz * hitCirrus.y + cloudWind.xy * 1.45;
      const float cMask  = textureLod(cirrusTex, cPos / (CloudWeatherTileM * 1.6), 0.0).r;
      // Cirrus is crisp and delicate in clear/sunset skies, hidden under overcast storm
      const float cAlpha = cMask * 0.26 * (1.0 - storm * 0.85) * smoothstep(0.04, 0.20, rayDir.y);
      if(cAlpha > 0.002) {
        const float cPhase = cloudDualPhase(cosTheta, 0.70);
        const vec3  cLight = directFlux * (cPhase * 9.5) + ambientTop * 0.60;
        scattered         += transmittance * cLight * cAlpha;
        weightedDist      += hitCirrus.y * transmittance * cAlpha;
        weightSum         += transmittance * cAlpha;
        transmittance     *= (1.0 - cAlpha);
        }
      }
    }

  // Aerial perspective: distant clouds near the horizon blend seamlessly into Hillaire atmosphere,
  // while keeping overhead storm-cloud relief crisp and dramatic.
  if(weightSum > 1e-4) {
    const float avgDist    = weightedDist / weightSum;
    const float horizonAmt = 1.0 - smoothstep(0.0, mix(0.09, 0.18, storm), rayDir.y);
    const float distFade   = 1.0 - exp(-avgDist / mix(58000.0, 42000.0, storm));
    const float aerial     = clamp(max(distFade * mix(0.52, 0.45, storm), horizonAmt * mix(0.78, 0.96, storm)), 0.0, mix(0.86, 0.96, storm));
    const float opacity    = 1.0 - transmittance;
    scattered              = mix(scattered, skyHorizon * opacity, aerial);
    }

  return vec4(max(scattered, vec3(0.0)), clamp(transmittance, 0.0, 1.0));
  }

// Helper: sample cloud transmittance encoded in viewCldLut.a for sun/moon disc attenuation.
float textureSkyLUTAlpha(in sampler2D skyLUT, const vec3 viewPos, vec3 rayDir, vec3 sunDir) {
  float height = viewPos.y;
  vec3  up     = vec3(0, 1, 0);

  float horizonAngle  = safeacos(sqrt(height * height - RPlanet * RPlanet) / height);
  float altitudeAngle = horizonAngle - acos(clamp(dot(rayDir, up), -1.0, 1.0));
  float azimuthAngle;
  if(abs(altitudeAngle) > (0.5 * M_PI - 0.0001)) {
    azimuthAngle = 0.0;
    } else {
    vec3 right        = cross(sunDir, up);
    vec3 forward      = cross(up, right);
    vec3 projectedDir = normalize(rayDir - up * dot(rayDir, up));
    azimuthAngle      = atan(dot(projectedDir, right), dot(projectedDir, forward)) + M_PI;
    }
  float v  = 0.5 + 0.5 * sign(altitudeAngle) * sqrt(abs(altitudeAngle) * 2.0 / M_PI);
  vec2  uv = vec2(azimuthAngle / (2.0 * M_PI), v);
  return textureLod(skyLUT, uv, 0.0).a;
  }

#endif
