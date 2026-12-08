#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "materials_common.glsl"
#include "water/gerstner_wave.glsl"
#include "water/water_shore.glsl"
#include "water/river_flow.glsl"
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

#include "main_frag_sampling.glsl"

struct WaterDepthSample {
  vec3  back;      // refracted opaque background radiance
  vec3  origBack;  // unrefracted opaque background radiance at fragCoord
  vec3  bedPos;    // reconstructed 3D world position of the seabed/shore behind water
  float rayDepth;  // optical ray travel length in water (cm)
  float vertDepth; // vertical water column thickness shInp.pos.y - bedPos.y (cm)
  };

WaterDepthSample underWaterColorDepth(vec3 normal, float refractScale) {
  const vec2  fragCoord = (gl_FragCoord.xy*scene.screenResInv)*2.0-vec2(1.0);
  const vec3  origBack  = texelFetch(sceneColor,   ivec2(gl_FragCoord.xy), 0).rgb;
  const float depth     = texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r;

  const float ground = unproject(depth);
  const float water  = unproject(gl_FragCoord.z);
  float       dist   = (ground-water);

  vec3  back   = origBack;
  vec2  p2     = (gl_FragCoord.xy*scene.screenResInv) + normal.xz * min(max(dist, 0.0)*0.01, 1.0) * (0.1 * refractScale);
  float depth2 = textureLod(gbufferDepth, p2, 0).r;
  vec2  ndcBed = fragCoord;
  if(depth2>gl_FragCoord.z) {
    back   = textureLod(sceneColor, p2, 0).rgb;
    ndcBed = p2 * 2.0 - vec2(1.0);
    } else {
    depth2 = depth;
    }

  vec4 fragPos1 = scene.viewProjectInv*vec4(ndcBed, depth2, 1.0);
  fragPos1.xyz /= fragPos1.w;

  // Also check unrefracted seabed depth so shore contact distance never jumps across a refracted edge.
  vec4 origPos4 = scene.viewProjectInv*vec4(fragCoord, depth, 1.0);
  origPos4.xyz /= origPos4.w;

  WaterDepthSample s;
  s.back      = back;
  s.origBack  = origBack;
  s.bedPos    = fragPos1.xyz;
  s.rayDepth  = min(length(fragPos1.xyz - shInp.pos.xyz), length(origPos4.xyz - shInp.pos.xyz));
  s.vertDepth = max(min(shInp.pos.y - fragPos1.y, shInp.pos.y - origPos4.y), 0.0);
  return s;
  }

vec3 waterScatter(vec3 back, vec3 normal, float len) {
  vec3  transmittance = waterTransmittance(len);
  // note: less sun light and less obsevable light
  transmittance = transmittance*transmittance;

  const float f       = fresnel(scene.sunDir,normal,IorWater);
  const vec3  scatter = f * scene.sunColor * (1-exp(-len/20000.0)) * max(scene.sunDir.y, 0);
  return (back + scatter*scene.exposure)*transmittance;
  }

vec4 waterShading(vec4 t, const vec3 normal, float shadow, float minLength, float waveAmp,
                  bool shoreOn, float riverFlowMask, out float outReflMask) {
  outReflMask = 1.0;
  const bool underWater = (scene.underWater!=0);

  const float ior = underWater ? IorAir : IorWater;

  vec4 camPos = scene.viewProjectInv*vec4(0,0,0,1.0);
  camPos.xyz /= camPos.w;

  const vec3  view   = normalize(shInp.pos - camPos.xyz);
        vec3  refl   = reflect(view, normal);

  const float f      = fresnel(refl,normal,ior);

  if(underWater) {
    vec3 back = texelFetch(sceneColor, ivec2(gl_FragCoord.xy), 0).rgb;
    return vec4(back.rgb * (1.0-f),1);
    }

  // First evaluate unrefracted depth when shoreline is active so refraction damps smoothly at shore contact.
  float refractScale = 1.0;
  if(shoreOn) {
    const float d0 = texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r;
    const vec2  fc = (gl_FragCoord.xy*scene.screenResInv)*2.0-vec2(1.0);
    vec4 p0 = scene.viewProjectInv*vec4(fc, d0, 1.0);
    p0.xyz /= p0.w;
    const float c0 = min(length(p0.xyz - shInp.pos.xyz), max(shInp.pos.y - p0.y, 0.0));
    refractScale = smoothstep(0.0, 18.0, c0);
    }

  const WaterDepthSample ds = underWaterColorDepth(normal, refractScale);
  vec3 bedColor = ds.back;
  if(shoreOn) {
    const float camDist = length(shInp.pos - camPos.xyz);
    bedColor = applyWaterCaustics(bedColor, ds.bedPos, ds.vertDepth, camDist, minLength, shadow);
    }

  vec3 color = waterScatter(bedColor, normal, ds.rayDepth) * (1.0-f);
  if(shoreOn) {
    const float       camDist = length(shInp.pos - camPos.xyz);
    const ShoreResult sh      = evalWaterShore(shInp.pos, normal, ds.rayDepth, ds.vertDepth,
                                               camDist, minLength, waveAmp, shadow);
    // Suppress standing sea-surf blobs on narrow shallow creeks while keeping natural bank/pier foam on wide rivers.
    const float shoreFoam     = sh.foamCover * (1.0 - riverFlowMask);
    color += sh.shallowTint * (1.0 - f);
    color  = mix(ds.origBack, color, sh.softEdge);
    color  = mix(color, sh.foamColor, shoreFoam);
    outReflMask = sh.softEdge * (1.0 - shoreFoam * 0.92);
    }
  return vec4(color,1);
  }

void mainWater(vec4 t) {
  const float waveMaxAmplitude = bucket[bucketId].waveMaxAmplitude;
  const float turbidity        = bucket[bucketId].turbidity;
  const float turbidityDepth   = bucket[bucketId].turbidityDepth;
  // Water in a pot (it has a turbidity) ripples at the pot's scale: the sea's waves, 25 times smaller and slower.
  const float rippleScale      = turbidity>0.0 ? 25.0 : 1.0;
  const float waveAmp          = waveAmplitude(waveMaxAmplitude);

  vec3 lx = dFdx(shInp.pos), ly = dFdy(shInp.pos);
  float minLength = max(length(lx),length(ly));

  Wave wx = wave(shInp.pos*rippleScale, minLength*rippleScale, waveIterationsHigh, waveAmp);

  if(gl_FrontFacing) {
    // BROKEN: water mesh is two sided
    wx.normal = -wx.normal;
    }

  const bool  shoreOn = ((scene.viewFlags2 & VF2_WATER_SHORE) != 0u) && (turbidity <= 0.0) && (scene.underWater == 0);
  const bool  wfOn    = ((scene.viewFlags2 & VF2_WATERFALLS)  != 0u) && (turbidity <= 0.0) && (scene.underWater == 0);
  const bool  riverOn = ((scene.viewFlags2 & VF2_RIVER_FLOW)  != 0u) && (turbidity <= 0.0) && (scene.underWater == 0);
  const float shadow  = scene.underWater==0 ? sunShadow(shInp.pos, normalize(shInp.normal)) : 0.0;
  const float camDist = length(shInp.pos - scene.camPos);

  if(shoreOn) {
    // Calm Gerstner wave ripples smoothly as water shoals right against the shoreline.
    const float d0 = texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r;
    const vec2  fc = (gl_FragCoord.xy*scene.screenResInv)*2.0-vec2(1.0);
    vec4 p0 = scene.viewProjectInv*vec4(fc, d0, 1.0);
    p0.xyz /= p0.w;
    const float c0    = min(length(p0.xyz - shInp.pos.xyz), max(shInp.pos.y - p0.y, 0.0));
    const float calm  = smoothstep(0.0, 36.0, c0);
    const float sgn   = wx.normal.y < 0.0 ? -1.0 : 1.0;
    wx.normal = normalize(mix(vec3(0.0, sgn, 0.0), wx.normal, mix(0.25, 1.0, calm)));
    }
  if(wfOn) {
    // Radiating turbulent plunge waves shatter mirror-still reflections near waterfall impact pools.
    evalWaterfallPlungeWaves(shInp.pos, camDist, minLength, wx.normal);
    }
  RiverSample riverInfo;
  if(riverOn) {
    // LOD 1 directional river current ripples + LOD 0 2.5D wave/wake normals.
    evalRiverSurfaceWaves(shInp.pos, shInp.normal, camDist, minLength, wx.normal, riverInfo);
    }

  float reflMask = 1.0;
  const float riverFlowMask = riverOn
      ? smoothstep(0.22, 1.05, riverInfo.flowSpeed) * mix(0.86, 0.42, smoothstep(0.32, 0.80, riverInfo.openWater))
      : 0.0;
  outColor = waterShading(t, wx.normal, shadow, minLength, waveAmp, shoreOn, riverFlowMask, reflMask);
  if(wfOn) {
    applyWaterfallPlungeFoam(shInp.pos, wx.normal, camDist, minLength, shadow, outColor.rgb, reflMask);
    }
  if(riverOn) {
    applyRiverFoam(shInp.pos, wx.normal, camDist, minLength, shadow, riverInfo, outColor.rgb, reflMask);
    }
  const bool envIceOn = (scene.envField.w > 0.0) && (turbidity <= 0.0) && (scene.underWater == 0);
  if(envIceOn) {
    const vec4 wEnv = sampleEnvFieldLod(envFieldMap, scene.envField, shInp.pos.xz);
    applyWaterIceCrust(shInp.pos, scene.sunDir, scene.sunColor, scene.ambient, scene.exposure,
                       shadow, wEnv.b, wx.normal, outColor.rgb, reflMask);
    }
  if(turbidity>0.0) {
    // Water in a pot clouded with ash and fat, or a stew: the material's colour, lit like a surface, over the clear water.
    // With a depth (cm) the cloud thickens with the liquid it is seen through (Beer-Lambert): a stew is clearer at the wall.
    float cloud = turbidity;
    if(turbidityDepth>0.0)
      cloud *= 1.0 - exp(-underWaterColorDepth(wx.normal, 1.0).rayDepth/turbidityDepth);
    const vec3  n   = normalize(shInp.normal);
    const vec3  sun = scene.sunColor * clamp(dot(scene.sunDir,n), 0.0, 1.0) * shadow * Fd_Lambert; // as direct_light.frag
    const vec3  amb = scene.ambient + (n.y*0.25+0.75) * NightAmbient * Fd_Lambert; // x2 below stands for the sky irradiance
    outColor.rgb = mix(outColor.rgb, textureAlbedo(t.rgb) * (sun + 2.0*amb) * scene.exposure, cloud);
    }
  if(scene.underWater==0) {
    // Sun glint: the sun reflected by the rippled surface, not in shadow (water_reflection.frag adds only the sky).
    // A sharp GGX lobe over the sun's irradiance: in life it is the brightest thing on the water.
    const vec3 view = normalize(scene.camPos - shInp.pos);
    const vec3 n    = wx.normal.y<0.0 ? -wx.normal : wx.normal;
    const vec3 spec = materialSpecular(n, view, scene.sunDir, vec3(WaterF0), turbidity>0.0 ? PotWaterRoughness : WaterRoughness);
    outColor.rgb += spec * scene.sunColor * max(dot(n, scene.sunDir), 0.0) * shadow * scene.exposure * reflMask;
    }
  outDiffuse.rgb = (shoreOn || wfOn || envIceOn || riverOn) ? vec3(reflMask, t.gb) : t.rgb;
  outDiffuse.a   = encodeHintBits();
  outNormal      = encodeNormal(wx.normal);
  }

void main() {
#if defined(MAT_CLUSTER_LEVEL)
  bucketId = DRAW_MATERIAL_REF & 0x00FFFFFFu;
  uint clusterLevel = DRAW_MATERIAL_REF >> 24u;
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
