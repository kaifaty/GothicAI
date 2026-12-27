#version 460

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#extension GL_EXT_control_flow_attributes : enable

#include "lighting/rt/probe_common.glsl"
#include "lighting/tonemapping.glsl"
#include "lighting/purkinje_shift.glsl"
#include "scene.glsl"
#include "common.glsl"
#include "lighting/material_brdf.glsl"
#include "lighting/skin_brdf.glsl"
#if defined(MATERIAL_MAPS)
#include "lighting/eye_brdf.glsl"
#include "lighting/crown_light.glsl"
#endif

layout(binding  = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding  = 1) uniform sampler2D  gbufDiffuse;
layout(binding  = 2) uniform usampler2D gbufNormal;
layout(binding  = 3) uniform sampler2D  contactAo;
layout(binding  = 4) uniform sampler2D  depth;
layout(binding  = 5) uniform sampler2D  halfDiffSky;
layout(binding  = 6) uniform sampler2D  halfDepth;
layout(binding  = 7) uniform usampler2D halfNormal;
#if defined(MATERIAL_MAPS)
layout(binding  = 8) uniform sampler2D  halfFolCrown;
layout(binding  = 9) uniform sampler2D  probesLighting;
layout(binding = 12) uniform sampler2D  gbufOrm;
layout(binding = 13) uniform sampler2D  skyViewLut;
#endif

layout(location = 0) out vec4 outColor;

vec3 unprojectDepthAt(ivec2 fragCoord, float z, ivec2 screenSize, mat4 viewProjectInv) {
  const vec2 inPos = vec2(2 * fragCoord + ivec2(1, 1)) / vec2(screenSize) - vec2(1.0);
  const vec4 pos   = vec4(inPos.xy, z, 1.0);
  const vec4 ret   = viewProjectInv * pos;
  return ret.xyz / ret.w;
  }

void main() {
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  const ivec2 fullSize  = ivec2(textureSize(depth, 0));
  const float z         = texelFetch(depth, fragCoord, 0).x;
  const float linZ      = linearDepth(z, scene.clipInfo);

  const vec4  diff4 = texelFetch(gbufDiffuse, fragCoord, 0);
  const vec3  diff  = diff4.rgb;
  const vec3  norm  = normalFetch(gbufNormal, fragCoord);
#if defined(MATERIAL_MAPS)
  const vec4 ormG        = texelFetch(gbufOrm, fragCoord, 0);
  const vec4 orm         = gbufOrmMaterial(ormG, diff4.a);
  const bool ownMaterial = orm.a > 0.5 && !isGBufHair(diff4.a);
#endif

  const vec3 basePos = unprojectDepthAt(fragCoord, z, fullSize, scene.viewProjectInv);
  const bool isSkin  = (scene.viewFlags2 & VF2_SKIN_SSS) != 0u && isGBufSkin(diff4.a);
  const vec3 viewDir = normalize(scene.camPos - basePos);
#if defined(MATERIAL_MAPS)
  const bool  crown   = ownMaterial && isGBufCrown(diff4.a);
  const bool  foliage = ownMaterial && isGBufFoliage(diff4.a);
  float       through = 0.0;
  bool        crownThrough = false;
  if(crown && foliage) {
    through      = crownSkyThrough(ormG.b, norm, viewDir);
    crownThrough = through > 0.0;
    }
  const float metal       = isGBufSkin(diff4.a) ? 0.0 : orm.b;
  const bool  probeSpecOn = (ownMaterial || isSkin) && !isGBufEye(diff4.a) && !crown && !foliage &&
                            (isSkin || materialSpecularWeight(orm.g, metal) > 0.0) &&
                            (scene.viewFlags & VF_PROBE_SPECULAR) != 0u;
#endif

  const ivec2 halfSize   = ivec2(textureSize(halfDiffSky, 0));
  const vec2  hPos       = (vec2(fragCoord) + 0.5) * 0.5 - 0.5;
  const ivec2 base       = ivec2(floor(hPos));
  const vec2  f          = fract(hPos);
  const float wx[2]      = float[2](1.0 - f.x, f.x);
  const float wy[2]      = float[2](1.0 - f.y, f.y);
  const float sigmaZInv2 = 1.0 / (0.06 * 0.06);

  vec3  ambAcc  = vec3(0.0);
  float wAcc    = 0.0;
  float bestErr = 1e30;
  ivec2 bestTap = ivec2(-1);
#if defined(MATERIAL_MAPS)
  float skyAcc     = 0.0;
  vec3  reflAcc    = vec3(0.0);
  float reflW      = 0.0;
  vec3  throughAcc = vec3(0.0);
  float throughW   = 0.0;
#endif

  for(int oy = 0; oy < 2; ++oy) {
    for(int ox = 0; ox < 2; ++ox) {
      const ivec2 hc   = clamp(base + ivec2(ox, oy), ivec2(0), halfSize - 1);
      const float tapZ = texelFetch(halfDepth, hc, 0).x;
      if(tapZ >= 1.0)
        continue;

      const float tapLinZ = linearDepth(tapZ, scene.clipInfo);
      const float relZ    = abs(tapLinZ - linZ) / max(linZ, 1.0);
      const vec3  tapNorm = normalFetch(halfNormal, hc);
      const float ndot    = max(dot(norm, tapNorm), 0.0);
      const float ndot2   = ndot * ndot;
      const float ndot4   = ndot2 * ndot2;
      const float wNorm   = ndot4 * ndot4;
      const float wDepth  = exp(-0.5 * relZ * relZ * sigmaZInv2);
      const float w       = (wx[ox] * wy[oy]) * wDepth * wNorm;

      const float err = relZ + 0.02 * (1.0 - ndot);
      if(err < bestErr) {
        bestErr = err;
        bestTap = hc;
        }

      const vec4 t0 = texelFetch(halfDiffSky, hc, 0);
      ambAcc += t0.rgb * w;
      wAcc   += w;
#if defined(MATERIAL_MAPS)
      skyAcc += t0.a * w;
      if(probeSpecOn || crownThrough) {
        const vec4 t1 = texelFetch(halfFolCrown, hc, 0);
        if(probeSpecOn && t1.a > 0.5 && t1.a < 1.5) {
          reflAcc += t1.rgb * w;
          reflW   += w;
          }
        if(crownThrough && t1.a > 1.5) {
          throughAcc += t1.rgb * w;
          throughW   += w;
          }
        }
#endif
      }
    }

  const vec3 ambient = ((wAcc > 1e-6) ? (ambAcc / wAcc) :
                       (bestTap.x >= 0 ? texelFetch(halfDiffSky, bestTap, 0).rgb : vec3(0.0))) * (1.0 / probeStoreScale);
#if defined(MATERIAL_MAPS)
  const float skyVisibilitySum = (wAcc > 1e-6) ? (skyAcc / wAcc) :
                                 (bestTap.x >= 0 ? texelFetch(halfDiffSky, bestTap, 0).a : 1.0);
  const vec3  reflSum          = probeSpecOn ? ((reflW > 1e-6) ? (reflAcc / reflW) * (1.0 / probeStoreScale) : ambient) : vec3(0.0);
  const vec3  throughSum       = crownThrough ? ((throughW > 1e-6) ? (throughAcc / throughW) * (1.0 / probeStoreScale) : ambient) : vec3(0.0);
#endif

  const vec3 linear = textureAlbedo(diff);

  float ao = 1.0;
  if((scene.viewFlags & VF_CONTACT_AO) != 0u)
    ao = textureLod(contactAo, gl_FragCoord.xy * scene.screenResInv, 0).r;
#if defined(MATERIAL_MAPS)
  if(orm.a > 0.5 && isGBufFoliage(diff4.a))
    ao = 1.0;
#endif

  vec3 color = linear;
  color *= ambient * ao;
#if defined(MATERIAL_MAPS)
  if(orm.a > 0.5 && isGBufHair(diff4.a)) {
    color *= hairMultiScatterTint(linear, orm.r);
    const float hairR      = hairDecodeRoughness(orm.a);
    const float wetH       = hairWetHint(hairR);
    const float rOcc       = mix(0.12, 1.0, orm.r * orm.r);
    const float noV        = max(dot(norm, viewDir), 0.0);
    const vec3  reflection = reflect(-viewDir, norm);
    const float dryR       = clamp(hairR * 1.15, 0.36, 0.72);
    const float envR       = mix(dryR, hairR, wetH);
    const vec3  sharpSky   = textureSkyLUT(skyViewLut, vec3(0, RPlanet, 0), reflection, scene.sunDir) * scene.GSunIntensity;
    const float skyVis     = 0.0;
    const vec3  envBase    = probeReadIrradiance(probesLighting, 0, reflection);
    const vec3  envCol     = mix(mix(envBase, sharpSky, skyVis * smoothstep(0.0, 0.15, reflection.y)),
                                 ambient, envR * envR);
    const float envGain    = mix(0.22 * rOcc, 0.65 * hairShade(orm.r), wetH) * ao;
    color += envCol * materialEnvBrdf(vec3(mix(0.042, 0.032, wetH)), envR, noV) * envGain;
    } else
  if(ownMaterial && isGBufEye(diff4.a)) {
    const float lid = orm.b;
    color *= orm.r * lid;
    const vec3 view = normalize(scene.camPos - basePos);
    const float noV = max(dot(norm, view), 0.0);
    const vec3 sharpSky = textureSkyLUT(skyViewLut, vec3(0, RPlanet, 0), reflect(-view, norm), scene.sunDir) * scene.GSunIntensity;
    const vec3 sky = probeReadIrradiance(probesLighting, 0, norm);
    color += mix(sharpSky, sky, orm.g * orm.g) * materialEnvBrdf(vec3(EyeF0), orm.g, noV) * lid *
             clamp(skyVisibilitySum, 0.0, 1.0);
    } else
  if(isSkin) {
    const float skinAo = ownMaterial ? orm.r : 1.0;
    if(ownMaterial)
      color *= skinMultiScatterAo(skinAo);
    const vec3 envLight = probeSpecOn ? reflSum : ambient;
    color += skinEnvSpecular(linear, envLight, norm, viewDir, orm.g, ownMaterial ? orm.b : 0.0, ownMaterial) * (skinAo * ao);
    } else
  if(ownMaterial) {
    const bool  isCloth = isGBufCloth(diff4.a);
    const float metal   = isGBufSkin(diff4.a) ? 0.0 : orm.b;
    color *= orm.r * (1.0 - metal);
    const float specW = materialSpecularWeight(orm.g, metal);
    if(specW > 0.0) {
      const float surfW   = ((scene.viewFlags & VF_SURFACE_REFL) != 0u && !crown && !foliage && !isCloth)
                              ? surfaceReflWeight(orm.g, metal) : 0.0;
      const float envKeep = 1.0 - surfW;
      if(envKeep > 0.0) {
        const float noV        = max(dot(norm, viewDir), 0.0);
        const vec3  reflection = reflect(-viewDir, norm);
        const vec3  sharpSky   = textureSkyLUT(skyViewLut, vec3(0, RPlanet, 0), reflection, scene.sunDir) * scene.GSunIntensity;
        const float skyVis     = clamp(skyVisibilitySum, 0.0, 1.0);
        vec3        envLight;
        if(probeSpecOn) {
          const float skyMix  = skyVis * smoothstep(0.0, 0.15, reflection.y);
          const vec3 sharpEnv = mix(reflSum, sharpSky, skyMix);
          envLight = mix(sharpEnv, reflSum, orm.g * orm.g);
          } else {
          const vec3 sky = probeReadIrradiance(probesLighting, 0, norm);
          envLight = mix(sharpSky, sky, orm.g * orm.g) * skyVis;
          }
        color += envLight * materialEnvBrdf(materialF0(linear, metal), orm.g, noV) * specW * envKeep * ao;
        }
      }
    if(isCloth)
      color += clothEnvSheen(linear, ambient * orm.r, norm, viewDir, orm.g, clothDecodeSheen(orm.a)) * ao;
    if(!crown && !foliage && !isCloth) {
      const float wetCoat = smoothstep(0.42, 0.12, orm.g) * (1.0 - smoothstep(0.02, 0.12, metal)) * (orm.r * orm.r);
      if(wetCoat > 0.001) {
        const float noV        = max(dot(norm, viewDir), 0.0);
        const vec3  reflection = reflect(-viewDir, norm);
        const vec3  camRight   = normalize(cross(vec3(0.0, 1.0, 0.0), viewDir));
        const vec3  sharpSky   = textureSkyLUT(skyViewLut, vec3(0, RPlanet, 0), reflection, scene.sunDir) * scene.GSunIntensity;
        const vec3  keyDir     = normalize(vec3(scene.sunDir.x, max(scene.sunDir.y, 0.30), scene.sunDir.z));
        const vec3  domeDir    = normalize(viewDir * 0.95 + vec3(0.0, 0.24, 0.0) - camRight * 0.14);
        const float rDome      = clamp(dot(reflection, domeDir), 0.0, 1.0);
        const float rKey       = clamp(dot(reflection, keyDir), 0.0, 1.0);
        const float broad      = (rDome > 1e-4) ? pow(rDome, 12.0) * 0.80 : 0.0;
        const float crisp      = ((rKey  > 1e-4) ? pow(rKey,  36.0) * 2.4 : 0.0) +
                                 ((rDome > 1e-4) ? pow(rDome, 42.0) * 4.2 : 0.0);
        const vec3  specTint   = mix(ambient, vec3(dot(ambient, vec3(0.2126, 0.7152, 0.0722))), 0.85);
        const vec3  coatCol    = (sharpSky * 0.18 + specTint) * (broad + crisp);
        const float f1         = 1.0 - clamp(noV, 0.0, 1.0);
        const float f2         = f1 * f1;
        const float fWet       = 0.057 + 0.943 * (f2 * f2 * f1);
        color += coatCol * (0.30 + 2.6 * fWet) * wetCoat * clamp(skyVisibilitySum, 0.0, 1.0);
        }
      }
    if(through > 0.0)
      color += linear * FoliageThroughTint * throughSum * (through * orm.r);
    if(crown)
      color *= gbufCrownShadeProbes(ormG, diff4.a);
    }
#else
  if(isSkin)
    color += skinEnvSpecular(linear, ambient, norm, viewDir, 0.52, 0.0, false) * ao;
#endif
  color *= scene.exposure;
#if defined(MATERIAL_MAPS)
  color += emissiveMeshGlow(orm, diff4.a, scene.GSunIntensity, scene.exposure);
#endif
  outColor = vec4(color, 1);
  }
