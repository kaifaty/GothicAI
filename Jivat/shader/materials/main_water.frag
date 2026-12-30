#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#extension GL_EXT_control_flow_attributes : enable
#define WATER_UNROLL

#include "materials_common.glsl"
#include "water/gerstner_wave.glsl"
#include "water/water_flow.glsl"
#include "water/water_optics.glsl"
WaterMedium waterMedium; // of this water, set by mainWater
#include "water/water_boil.glsl"
#include "water/water_shore.glsl"
#include "water/river_flow.glsl"
#define WATER_RAIN_SCENE
#include "water/water_rain.glsl"
#include "common/env_field.glsl"
#include "lighting/shadow_sampling.glsl"
#include "lighting/tonemapping.glsl"
#include "lighting/material_brdf.glsl"
#if defined(MAT_SUN_SHADOW)
#include "virtual_shadow/vsm_sun_shadow.glsl"
#endif

#include "main_frag_common.glsl"

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outDiffuse;
layout(location = 2) out uint outNormal;

#if !defined(WATER_SURFACE)
#include "main_frag_sampling.glsl"
#endif

struct WaterDepthSample {
  vec3  back;      // refracted opaque background radiance
  vec3  origBack;  // unrefracted opaque background radiance at fragCoord
  vec3  bedPos;    // reconstructed 3D world position of the seabed/shore behind water
  float rayDepth;  // optical ray travel length in water (cm)
  float vertDepth; // vertical water column thickness shInp.pos.y - bedPos.y (cm)
  };

// The last coarse fragment can straddle the edge of an odd-sized target.
ivec2 waterPixel() {
  return min(ivec2(gl_FragCoord.xy),textureSize(gbufferDepth,0)-1);
  }

// One unrefracted bed sample drives shoreline damping, refraction and depth.
vec4 waterBed() {
  float depth = texelFetch(gbufferDepth,waterPixel(),0).r;
  vec2 ndc = (vec2(waterPixel())+.5)*scene.screenResInv*2.-1.;
  vec4 p = scene.viewProjectInv*vec4(ndc,depth,1.);
  return vec4(p.xyz/p.w,depth);
  }

WaterDepthSample underWaterColorDepth(vec3 normal, float refractScale, vec4 bed) {
  const vec3 origBack = texelFetch(sceneColor,waterPixel(),0).rgb;
  const float depth = bed.w;
  const float ground = unproject(depth);
  const float water  = unproject(gl_FragCoord.z);
  float       dist   = (ground-water);

  vec3  back   = origBack;
  vec2  p2     = (gl_FragCoord.xy*scene.screenResInv) + normal.xz * min(max(dist, 0.0)*0.01, 1.0) * (0.1 * refractScale);
  float depth2 = textureLod(gbufferDepth, p2, 0).r;
  vec3 bedPos = bed.xyz;
  if(depth2>gl_FragCoord.z) {
    back = textureLod(sceneColor,p2,0).rgb;
    vec4 p = scene.viewProjectInv*vec4(p2*2.-1.,depth2,1.);
    bedPos = p.xyz/p.w;
    }

  WaterDepthSample s;
  s.back      = back;
  s.origBack  = origBack;
  s.bedPos    = bedPos;
  s.rayDepth  = min(length(bedPos - shInp.pos.xyz), length(bed.xyz - shInp.pos.xyz));
  s.vertDepth = max(min(shInp.pos.y - bedPos.y, shInp.pos.y - bed.y), 0.0);
  return s;
  }

// depth: of the bed under the surface, cm
vec3 waterScatter(vec3 back, vec3 normal, float len, float depth, float shadow) {
  const float f     = fresnel(scene.sunDir,normal,IorWater);
  const float down  = max(scene.sunDir.y, 0);
  const vec3  glint = f * scene.sunColor * (1-exp(-len/20000.0)) * down;
  vec3 color = (back + glint*scene.exposure)*waterTransmittance(waterMedium, len);
  if(any(greaterThan(waterMedium.scattering, vec3(0.0)))) {
    const vec3  up     = vec3(0.0, 1.0, 0.0);
    const float nightW = computeNightWeight();
    const vec3  light  = scene.sunColor*(down*shadow*Fd_Lambert) + scene.ambient + physicalSkyFill(sampleSkyIrradiance(up), nightW) +
                         physicalNightFill(up, nightW);
    color += waterInscatter(waterMedium, len, 0.0, -clamp(depth/max(len, 1.0), 0.0, 1.0), light*scene.exposure);
    }
  return color;
  }

vec4 waterShading(vec4 bed, float refractScale, const vec3 normal, float shadow, float minLength, float waveAmp,
                  bool shoreOn, float riverFlowMask, float solved,
                  out float outReflMask, out float covered) {
  outReflMask = 1.0;
  covered     = 0.0;
  const bool underWater = (scene.underWater!=0);

  const float ior = underWater ? IorAir : IorWater;

  vec4 camPos = scene.viewProjectInv*vec4(0,0,0,1.0);
  camPos.xyz /= camPos.w;

  const vec3  view   = normalize(shInp.pos - camPos.xyz);
        vec3  refl   = reflect(view, normal);

  const float f      = fresnel(refl,normal,ior);

  if(underWater) {
    vec3 back = texelFetch(sceneColor, waterPixel(), 0).rgb;
    return vec4(back.rgb * (1.0-f),1);
    }

  const WaterDepthSample ds = underWaterColorDepth(normal, refractScale, bed);
  vec3 bedColor = ds.back;
  if(shoreOn) {
    const float camDist = length(shInp.pos - camPos.xyz);
    bedColor = applyWaterCaustics(bedColor, ds.bedPos, ds.vertDepth, camDist, minLength, shadow);
    }

  vec3 color = waterScatter(bedColor, normal, ds.rayDepth, ds.vertDepth, shadow) * (1.0-f);
  if(shoreOn) {
    const float       camDist = length(shInp.pos - camPos.xyz);
    const ShoreResult sh      = evalWaterShore(shInp.pos, normal, ds.rayDepth, ds.vertDepth,
                                               camDist, minLength, waveAmp, shadow, solved<1.0);
    // Suppress standing sea-surf blobs on narrow shallow creeks while keeping natural bank/pier foam on wide rivers.
    const float shoreFoam     = sh.foamCover * (1.0 - riverFlowMask) * (1.0 - solved);
    color += sh.shallowTint * (1.0 - f);
    color  = mix(ds.origBack, color, sh.softEdge);
    color  = mix(color, sh.foamColor, shoreFoam);
    outReflMask = sh.softEdge * (1.0 - shoreFoam * 0.92);
    covered     = shoreFoam;
    }
  return vec4(color,1);
  }

#if defined(WATER_SURFACE)
float surfaceWave; // cm
#endif

void mainWater(vec4 t) {
#if defined(WATER_SURFACE)
  const float waveMaxAmplitude = surfaceWave;
  const float turbidity        = 0.0;
  const float turbidityDepth   = 0.0;
  const uint  waterId          = 0u;
#else
  const float waveMaxAmplitude = bucket[bucketId].waveMaxAmplitude;
  const float turbidity        = bucket[bucketId].turbidity;
  const float turbidityDepth   = bucket[bucketId].turbidityDepth;
  const uint  waterId          = bucket[bucketId].emberAuto;
#endif
  // Water in a pot (it has a turbidity) ripples at the pot's scale: the sea's waves, 25 times smaller and slower.
  const float rippleScale      = turbidity>0.0 ? 25.0 : 1.0;
  float       waveAmp          = waveAmplitude(waveMaxAmplitude);

  waterMedium = plainWater();
#if defined(WATER_OPTICS_MAP)
  if(turbidity<=0.0 && waterId==0u)
    waterMedium = waterMediumAt(shInp.pos.xz);
#endif

  const vec3  lx = dFdx(shInp.pos), ly = dFdy(shInp.pos);
  const float minLength = max(length(lx),length(ly));

  const vec3  macroN = normalize(shInp.normal);
  vec3  surfNormal        = macroN;
  float roughness         = turbidity>0.0 ? PotWaterRoughness : WaterRoughness;
  float flowFoam          = 0.0;
  float rawFlowFoam       = 0.0;
  float bowlEdge          = 0.0;
  float scatterK          = 0.0;

  const bool  riverOn   = ((scene.viewFlags2 & VF2_RIVER_FLOW)  != 0u) && (turbidity <= 0.0) && (scene.underWater == 0) && (waterId == 0u);
  RiverSample riverInfo = sampleRiverData(shInp.pos, macroN, riverOn);

#if !defined(WATER_SURFACE)
  if(waterId!=0u) {
    const WaterParams wp = waterParams[waterId];
    waterMedium.absorption = vec3(wp.absorptionR, wp.absorptionG, wp.absorptionB)*(250.0/max(wp.absorptionDepthCm, 1.0));
    roughness         = wp.roughness;
    scatterK          = wp.foamScatter;

    // Bypass amplitudeMin = 10 cm when WaterParams drives waveScale (0 keeps streams/calm pools flat).
    const float baseAmp = waveMaxAmplitude>0.0 ? waveMaxAmplitude * 0.5 : 18.0;
    waveAmp             = wp.waveScale * baseAmp;
    if(waveAmp>0.001) {
      Wave wx = wave(shInp.pos*rippleScale, minLength*rippleScale, waveIterationsMid, waveAmp);
      // Reorient wx.normal (relative to +Y) onto macroN so 3D boil dome & radial wave slopes are preserved.
      const float mSign = macroN.y<0.0 ? -1.0 : 1.0;
      const vec3  mN    = macroN * mSign;
      const vec3  tRnm  = vec3(mN.xz, mN.y + 1.0);
      const vec3  uRnm  = vec3(-wx.normal.xz, wx.normal.y);
      const vec3  rRnm  = tRnm * (dot(tRnm, uRnm) / max(tRnm.z, 1e-4)) - uRnm;
      surfNormal = normalize(vec3(rRnm.x, rRnm.z, rRnm.y)) * mSign;
      }
#if defined(MATERIAL_MAPS)
    const vec2 detailUv = shInp.uv * wp.detailUvScale;
    const vec2 duvdx    = dFdx(detailUv);
    const vec2 duvdy    = dFdy(detailUv);
#if defined(BINDLESS)
    nonuniformEXT uint tId = bucketId;
#else
    const uint tId = 0u;
#endif
    vec4 flow = vec4(0.5, 0.5, 0.0, 0.0);
    if((wp.flags & WF_HAS_FLOW)!=0u) {
      if(shInp.uv.x>=0.0 && shInp.uv.x<=1.0 && shInp.uv.y>=0.0 && shInp.uv.y<=1.0) {
        flow        = texture(sampler2D(textureOrm[tId], samplerMain), shInp.uv);
        rawFlowFoam = clamp(flow.b * wp.foamStrength, 0.0, 1.0);
        flowFoam    = rawFlowFoam;
        bowlEdge    = flow.a;
        if(wp.boilHeightCm>0.001 && bowlEdge>0.001) {
          const ivec2 flowSz = textureSize(sampler2D(textureOrm[tId], samplerMain), 0);
          const vec2  uvDx   = dFdx(shInp.uv);
          const vec2  uvDy   = dFdy(shInp.uv);
          const float uvDet  = dot(macroN, cross(lx, ly));
          if(flowSz.x>=4 && flowSz.y>=4 && abs(uvDet)>1e-20) {
            const float tBoil = float(scene.tickCount32 % 1000000u) * 0.001;
            const float hPx   = waterBoilUvHeight(textureLodOffset(sampler2D(textureOrm[tId], samplerMain), shInp.uv, 0.0, ivec2( 1,  0)), wp.boilHeightCm, tBoil);
            const float hMx   = waterBoilUvHeight(textureLodOffset(sampler2D(textureOrm[tId], samplerMain), shInp.uv, 0.0, ivec2(-1,  0)), wp.boilHeightCm, tBoil);
            const float hPy   = waterBoilUvHeight(textureLodOffset(sampler2D(textureOrm[tId], samplerMain), shInp.uv, 0.0, ivec2( 0,  1)), wp.boilHeightCm, tBoil);
            const float hMy   = waterBoilUvHeight(textureLodOffset(sampler2D(textureOrm[tId], samplerMain), shInp.uv, 0.0, ivec2( 0, -1)), wp.boilHeightCm, tBoil);
            const float dhdu  = (hPx - hMx) * 0.5 * float(flowSz.x);
            const float dhdv  = (hPy - hMy) * 0.5 * float(flowSz.y);
            const vec3  gu    = cross(ly, macroN) * uvDx.x + cross(macroN, lx) * uvDy.x;
            const vec3  gv    = cross(ly, macroN) * uvDx.y + cross(macroN, lx) * uvDy.y;
            vec3 gradH = (gu * dhdu + gv * dhdv) / uvDet;
            const float gLen  = length(gradH);
            if(gLen>1.2)
              gradH *= 1.2 / gLen;
            surfNormal = normalize(surfNormal - gradH);
            }
          }
        }
      }
    if((wp.flags & WF_HAS_NORMAL)!=0u || (wp.flags & WF_HAS_FLOW)!=0u) {
      vec2 uv0, uv1;
      float blend;
      const vec2 flowVel = flow.rg * 2.0 - 1.0;
      const float phaseNoise = interleavedGradientNoise(floor(shInp.pos.xz * 0.02)) * 0.25;
      waterDualPhase(detailUv, flowVel, wp.flowSpeed, wp.flowDistort, phaseNoise, uv0, uv1, blend);
      if((wp.flags & WF_HAS_NORMAL)!=0u) {
        const vec4 nm0 = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv0, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale);
        const vec4 nm1 = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv1, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale);
        const vec2 xy0 = nm0.ag * 2.0 - 1.0;
        const vec2 xy1 = nm1.ag * 2.0 - 1.0;
        const float normalWt = (wp.flags & WF_HAS_FLOW)!=0u ? bowlEdge : 1.0;
        vec2 xy = mix(xy0, xy1, blend) * normalWt;
        // Outward-propagating plunge-pool ripples driven by ST-FLIP flow direction & core distance (works for 1..N streams)
        if((wp.flags & WF_HAS_FLOW)!=0u && bowlEdge>0.01) {
          const float fLen = length(flowVel);
          if(fLen>0.04) {
            const vec2  outDir   = flowVel / fLen;
            const float distCore = 1.0 - bowlEdge;
            const float tRip     = float(scene.tickCount32 % 1000000u) * 0.001;
            const float phaseJit = dot(xy0 + xy1, vec2(0.85, -0.75));
            const float ring     = (cos(distCore * 38.0 - tRip * 7.6 + phaseJit) * 0.62 +
                                    cos(distCore * 74.0 - tRip * 11.8 - phaseJit * 0.7) * 0.38);
            const float ringEnv  = smoothstep(0.02, 0.20, bowlEdge) * smoothstep(0.02, 0.16, distCore) * (1.0 - rawFlowFoam * 0.50);
            xy += outDir * (ring * 0.28 * ringEnv);
            }
          }
        const vec3 tn = vec3(xy, sqrt(max(0.05, 1.0 - min(dot(xy, xy), 0.95))));
        surfNormal = mappedNormal(surfNormal, lx, ly, duvdx, duvdy, tn);
        }
#if MESH_TYPE==T_LANDSCAPE
      // The time-averaged map only supplies subsurface aeration in a live
      // plunge. Visible lace comes from the transported optical density.
      int base;
      vec2 cell;
      float live;
      if(flowFoam>0. && wp.boilHeightCm<=.001 && plungeCell(shInp.pos,-1,85.,base,cell,live))
        flowFoam*=1.-live;
#endif
      // Both lace and core are exactly zero below the first smoothstep.
      if(flowFoam>0.001 && flowFoam<=.02)
        flowFoam = 0.;
      if(flowFoam>.02) {
        // Two-octave lacy Voronoi foam breakup: solid frothy boil at core, crisp lace web & drifting wisps outward.
        const vec3 fa0 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv0, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale).rgb;
        const vec3 fa1 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv1, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale).rgb;
        const vec3 fb0 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv0 * 2.35, duvdx*2.35*scene.mipGradScale, duvdy*2.35*scene.mipGradScale).rgb;
        const vec3 fb1 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv1 * 2.35, duvdx*2.35*scene.mipGradScale, duvdy*2.35*scene.mipGradScale).rgb;
        const float lace = mix(fa0.r, fa1.r, blend);
        const float fine = mix(fb0.g, fb1.g, blend);
        const float pat  = lace * 0.72 + fine * 0.28;
        const float lo   = clamp(0.66 - flowFoam * 0.64, 0.0, 0.74);
        const float hi   = clamp(lo + 0.20, 0.05, 0.98);
        const float boilTex = clamp(pat * 0.72 + fine * 0.45, 0.0, 1.0);
        const float core    = smoothstep(0.58, 0.94, flowFoam) * smoothstep(0.14, 0.72, boilTex) * 0.90;
        flowFoam = clamp(max(smoothstep(lo, hi, pat) * smoothstep(0.02, 0.20, flowFoam), core), 0.0, 1.0);
        }
      }
#endif
    } else
#endif
  if(riverStill(riverInfo)>0.0) {
    Wave wx = wave(shInp.pos*rippleScale, minLength*rippleScale, waveIterationsMid, waveAmp);
    surfNormal = wx.normal;
    }

#if defined(WATER_SURFACE)
  const bool fromBelow = dot(shInp.pos-scene.camPos, shInp.normal) > 0.0;
#else
  const bool fromBelow = gl_FrontFacing; // BROKEN: water mesh is two sided
#endif
  if(fromBelow)
    surfNormal = -surfNormal;

  const bool  shoreOn = ((scene.viewFlags2 & VF2_WATER_SHORE) != 0u) && (turbidity <= 0.0) && (scene.underWater == 0);
  const bool  wfOn    = ((scene.viewFlags2 & VF2_WATERFALLS)  != 0u) && (turbidity <= 0.0) && (scene.underWater == 0) && (waterId == 0u);
  const float shadow  = scene.underWater==0 ? sunShadow(shInp.pos, normalize(shInp.normal)) : 0.0;
  const float camDist = length(shInp.pos - scene.camPos);

  vec4 bed = vec4(0.);
  if(scene.underWater==0 || (turbidity>0. && turbidityDepth>0.))
    bed = waterBed();
  float contact = 36.;
  if(shoreOn)
    contact = min(length(bed.xyz-shInp.pos.xyz),max(shInp.pos.y-bed.y,0.));
  if(shoreOn && waterId==0u) {
    // Calm Gerstner wave ripples smoothly as water shoals right against the shoreline.
    const float calm  = smoothstep(0.0, 36.0, contact);
    const float sgn   = surfNormal.y < 0.0 ? -1.0 : 1.0;
    surfNormal = normalize(mix(vec3(0.0, sgn, 0.0), surfNormal, mix(0.25, 1.0, calm)));
    }
  if(wfOn) {
    // Radiating turbulent plunge waves shatter mirror-still reflections near waterfall impact pools.
    evalWaterfallPlungeWaves(shInp.pos, camDist, minLength, surfNormal);
    }
  if(riverOn) {
    // LOD 1 directional river current ripples + LOD 0 2.5D wave/wake normals.
    evalRiverSurfaceWaves(shInp.pos, macroN, camDist, minLength, riverInfo, surfNormal);
    }
  float raining = 0.0, crown = 0.0;
  if(scene.waterRain.x>0.0 && turbidity<=0.0 && waterId==0u)
    raining = rainOnWater(shInp.pos.xz);
  if(raining>0.0) {
    const float sgn  = surfNormal.y<0.0 ? -1.0 : 1.0;
    const float time = float(scene.tickCount32 % 3600000u)*0.001;
    const vec3  ring = rainSeen(shInp.pos.xz*0.01, riverInfo.flowVelMs, time, raining, sqrt(length(lx)*length(ly))*0.01);
    surfNormal = normalize(surfNormal - vec3(ring.x, 0.0, ring.y)*sgn);
    crown      = scene.underWater==0 ? ring.z : 0.0;
    }

  float reflMask = 1.0, covered = 0.0;
  const float riverFlowMask = riverOn
      ? smoothstep(0.22, 1.05, riverInfo.flowSpeed) * mix(0.86, 0.42, smoothstep(0.32, 0.80, riverInfo.openWater))
      : 0.0;
  outColor = waterShading(bed, smoothstep(0.,18.,contact), surfNormal, shadow, minLength, waveAmp, shoreOn, riverFlowMask, riverInfo.solved, reflMask, covered);
  if(wfOn) {
    applyWaterfallPlungeFoam(shInp.pos, surfNormal, camDist, minLength, shadow, outColor.rgb, reflMask, covered);
    }
  if(riverOn) {
    applyRiverFoam(shInp.pos, surfNormal, camDist, minLength, shadow, riverInfo, outColor.rgb, reflMask, covered);
    }
  const bool envIceOn = (scene.envField.w > 0.0) && (turbidity <= 0.0) && (scene.underWater == 0);
  if(envIceOn) {
    const vec4 wEnv = sampleEnvFieldLod(envFieldMap, scene.envField, shInp.pos.xz);
    applyWaterIceCrust(shInp.pos, scene.sunDir, scene.sunColor, scene.ambient, scene.exposure,
                       shadow, wEnv.b, surfNormal, outColor.rgb, reflMask);
    }
  reflMask *= 1.0 - RainDulls*raining;
  if(crown>0.0) {
    const vec3 up    = vec3(0.0, 1.0, 0.0);
    const vec3 light = scene.ambient + scene.sunColor * (clamp(scene.sunDir.y, 0.0, 1.0) * shadow * Fd_Lambert)
                     + physicalSkyFill(sampleSkyIrradiance(up), computeNightWeight()) * 0.8;
    outColor.rgb = mix(outColor.rgb, light * scene.exposure * 0.8, RainWhite*crown);
    reflMask    *= 1.0 - RainWhite*crown;
    }
  if(turbidity>0.0) {
    // Water in a pot clouded with ash and fat, or a stew: the material's colour, lit like a surface, over the clear water.
    // With a depth (cm) the cloud thickens with the liquid it is seen through (Beer-Lambert): a stew is clearer at the wall.
    float cloud = turbidity;
    if(turbidityDepth>0.0)
      cloud *= 1.0 - exp(-underWaterColorDepth(surfNormal, 1.0, bed).rayDepth/turbidityDepth);
    const vec3  n      = normalize(shInp.normal);
    const vec3  sun    = scene.sunColor * clamp(dot(scene.sunDir,n), 0.0, 1.0) * shadow * Fd_Lambert; // as direct_light.frag
    const float nightW = computeNightWeight();
    const vec3  sky    = physicalSkyFill(sampleSkyIrradiance(n), nightW) * 0.8;
    const vec3  amb    = scene.ambient + mix((n.y*0.25+0.75) * NightAmbient * Fd_Lambert, physicalNightFill(n, nightW), nightW);
    outColor.rgb = mix(outColor.rgb, textureAlbedo(t.rgb) * (sun + amb + sky) * scene.exposure, cloud);
    }
  if(rawFlowFoam>0.001 || flowFoam>0.001) {
    const vec3  n          = surfNormal.y<0.0 ? -surfNormal : surfNormal;
    const vec3  viewDir    = normalize(shInp.pos - scene.camPos);
    const float cosT       = dot(viewDir, scene.sunDir);
    const float mie        = 0.72 * henyeyGreenstein(cosT, 0.65) + 0.28 * henyeyGreenstein(cosT, -0.35);
    const float nightW     = computeNightWeight();
    const float wrapSun    = clamp(dot(scene.sunDir, n) * 0.5 + 0.5, 0.0, 1.0);
    const float foamShadow = mix(shadow, max(shadow, 0.28 + 0.14 * wrapSun),
                                 smoothstep(0.20, 0.88, flowFoam) * scatterK);
    const float subShadow  = mix(shadow, max(shadow, 0.24),
                                 smoothstep(0.10, 0.70, rawFlowFoam) * scatterK);
    const vec3  sunFoam    = scene.sunColor * (clamp(dot(scene.sunDir, n), 0.0, 1.0) * Fd_Lambert + mie * 0.35) * foamShadow;
    const vec3  sunSub     = scene.sunColor * (clamp(dot(scene.sunDir, n), 0.0, 1.0) * Fd_Lambert + mie * 0.35) * subShadow;
    const vec3  skyIrr     = physicalSkyFill(mix(sampleSkyIrradiance(n), sampleSkyIrradiance(vec3(0.0, 1.0, 0.0)), 0.35), nightW);
    const vec3  amb        = scene.ambient + physicalNightFill(n, nightW);
    const vec3  incFoam    = (sunFoam + amb + skyIrr * 0.85) * scene.exposure;
    const vec3  incSub     = (sunSub  + amb + skyIrr * 0.85) * scene.exposure;
    // Underwater entrained bubbles give a cool turquoise aeration glow around the plunge boil before surface lace.
    const float bubbleGlow = smoothstep(0.05, 0.60, rawFlowFoam) * 0.56;
    const vec3  aerateCol  = vec3(0.14, 0.42, 0.46) * incSub;
    outColor.rgb = mix(outColor.rgb, aerateCol, bubbleGlow);
    if(flowFoam>0.001) {
      const vec3 bounceTint = mix(vec3(0.42, 0.64, 0.78), vec3(0.90, 0.94, 0.98), foamShadow);
      const vec3 foamAlbedo = mix(vec3(0.88, 0.93, 0.96), bounceTint, scatterK);
      const vec3 foamColor  = foamAlbedo * incFoam;
      outColor.rgb = mix(outColor.rgb, foamColor, flowFoam * 0.92);
      reflMask *= (1.0 - flowFoam * 0.78);
      }
    }
  if(scene.underWater==0) {
    // Sun glint: the sun reflected by the rippled surface, not in shadow (water_reflection.frag adds only the sky).
    // A sharp GGX lobe over the sun's irradiance: in life it is the brightest thing on the water.
    const vec3 view = normalize(scene.camPos - shInp.pos);
    const vec3 n    = surfNormal.y<0.0 ? -surfNormal : surfNormal;
    const vec3 spec = materialSpecular(n, view, scene.sunDir, vec3(WaterF0), roughness);
    outColor.rgb += spec * scene.sunColor * max(dot(n, scene.sunDir), 0.0) * shadow * scene.exposure * reflMask * (1.0 - flowFoam*0.7);
    }
  if(scene.overview>0.0) {
    float shoal = 1.0-smoothstep(0.0,1200.0,max(0.0,shInp.pos.y-bed.y));
    vec3 aerial = mix(OverviewSea,vec3(0.002,0.025,0.030),shoal);
    outColor.rgb = mix(outColor.rgb,aerial,scene.overview);
    }
  outDiffuse.rgb = (shoreOn || wfOn || envIceOn || riverOn || flowFoam>0.001) ? vec3(reflMask, t.gb) : t.rgb;
  outDiffuse.a   = encodeHintBits();
  outNormal      = encodeNormal(surfNormal);
  }

#if defined(WATER_SURFACE)
void main() {
  // The water bends over the lip of a fall and ends there: no curtain hangs between two waters.
  // Nor does a wide quad reach further over the land than the cells do.
#if defined(WATER_FAR)
  const vec4 here = farSurface(surfaceTile, farCellAt(surfaceTile, surfacePos.xz));
#else
  const vec4 here = texelFetch(surfaceMap, surfaceCell(surfacePos.xz), 0);
#endif
  if(min(surfaceFall.x, surfaceFall.y) > 40.0 || here.x < SurfaceWaterY)
    discard;
  surfaceWave = max(here.z, 0.0);
#if defined(WATER_FAR)
  surfaceFlow  = farFlow(surfaceTile, surfacePos.xz, surfaceFoam);
  surfaceKnown = 1.0;
#else
  const vec2 uv = surfacePos.xz/(SurfaceCellCm*float(SurfaceGrid));
  surfaceFlow  = texture(surfaceFlowMap, uv);
  surfaceFoam  = textureLod(surfaceFoamMap, uv, 0.0).r;
  surfaceKnown = 1.0;
  if(farTileAt(surfacePos.xz)==0u) {
    const vec2 p   = surfacePos.xz - scene.waterSurface.xy;
    const vec2 rim = min(p, scene.waterSurface.z-p);
    surfaceKnown = smoothstep(0.0, 800.0, min(rim.x, rim.y)); // no river goes on beyond the window
    }
#endif
  shInp.uv     = vec2(0.0);
  shInp.pos    = surfacePos;
  shInp.normal = normalize(vec3(-surfaceFlow.x, 1.0, -surfaceFlow.y));
  mainWater(vec4(1.0));
  }
#else
void main() {
#if defined(MAT_CLUSTER_LEVEL)
  bucketId = DRAW_MATERIAL_REF & 0x00FFFFFFu;
  uint clusterLevel = DRAW_MATERIAL_REF >> 24u;
#endif
#if defined(UNDER_WATER_SURFACE)
  // The solver's surface is drawn in place of this sheet.
  if(abs(waterSurfaceAt(shInp.pos.xz).y - shInp.pos.y) < 50.0 + bucket[bucketId].waveMaxAmplitude &&
     bucket[bucketId].emberAuto==0u && bucket[bucketId].turbidity<=0.0)
    discard;
#endif
  vec4 t = diffuseTex();
#if (MESH_TYPE!=T_PFX)
  if((bucket[bucketId].flags & BK_STRAND)!=0u)
    t = strandTexel();
#endif
#if defined(MAT_COLOR)
  t *= shInp.color;
#endif

  mainWater(t);

#if defined(MAT_CLUSTER_LEVEL)
  if(clusterLevel != 0u) {
    const vec3 color = debugColors[(clusterLevel - 1u) % uint(debugColors.length())];
    outColor.rgb   = color * scene.exposure;
    outDiffuse.rgb = color;
    }
#endif
#if DEBUG_DRAW
  outColor = vec4(debugColors[debugId%debugColors.length()],1.0);
#endif
  }
#endif
