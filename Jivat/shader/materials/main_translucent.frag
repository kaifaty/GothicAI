#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "materials_common.glsl"
#include "lighting/tonemapping.glsl"

#if defined(FORWARD) || defined(WATERFALL)
#include "lighting/shadow_sampling.glsl"
#if defined(MAT_SUN_SHADOW)
#include "virtual_shadow/vsm_sun_shadow.glsl"
#endif
#if defined(WATERFALL)
#include "water/water_flow.glsl"
#include "lighting/material_brdf.glsl"
#elif (MESH_TYPE!=T_PFX)
#include "water/waterfall.glsl"
#endif
#endif

#if defined(EMISSIVE) && (MESH_TYPE==T_PFX) && !defined(MULTIPLY)
#include "hearth_fire.glsl"
#endif

#include "main_frag_common.glsl"

layout(location = 0) out vec4 outColor;

// The TAA reactive mask (graphics plan 1v, Renderer::taa.reactive): the second attachment of the translucent pass,
// R8. The pass blends it as the colour: the alpha of this output weighs it (Shaders::materialPipeline)
#if defined(FORWARD) || (defined(EMISSIVE) && !defined(MULTIPLY)) || defined(GHOST) || defined(WATERFALL)
#define TAA_REACTIVE
layout(location = 1) out vec4 outReactive;
#if (MESH_TYPE==T_PFX)
layout(push_constant, std430) uniform PushPfx {
  float reactive;    // ParticleFx::taaReactive: 1 for particles, 0 for rain and snow
  float hdrFrom;     // particles.d "hdr" (mainEmissive): the night's gain over a texel's brightness
                     // of a haze (GHOST, mainGhost): its largest shift, cm
  float hdrInvRange; // 1/(to - from); 0: off. Of a haze: one over its noise cell, 1/cm
  float hdrEdge;
  uint  fireStyle;   // HearthFire::FlameStyle + packed flipbook grid cols/rows
  float softDepth;   // soft particle depth fade distance in cm (default 15.0)
  } pushPfx;
#endif
#endif

#include "main_frag_sampling.glsl"

#if defined(TAA_REACTIVE) && !defined(GHOST)
// the material's weight: particles by their effect, meshes by a texture animation (Material::taaReactive)
float reactiveWeight() {
#if (MESH_TYPE==T_PFX)
  return pushPfx.reactive;
#else
  return bucket[bucketId].reactive;
#endif
  }
#endif

#if defined(FORWARD)
float lambert(const vec3 normal) {
  return clamp(dot(scene.sunDir,normal), 0.0, 1.0);
  }

#if (MESH_TYPE==T_PFX) && defined(MATERIAL_MAPS)
// 6-Way Volumetric Lightmap evaluation (R=+X, G=+Y, B=+Z in posL; R=-X, G=-Y, B=-Z in negL)
float eval6WayDir(vec3 dirWorld, vec3 R, vec3 U, vec3 F, vec3 posL, vec3 negL) {
  const vec3 d = vec3(dot(dirWorld, R), dot(dirWorld, U), dot(dirWorld, F));
  return dot(max(d, vec3(0.0)), posL) + dot(max(-d, vec3(0.0)), negL);
  }

vec3 diffuseLight6Way(vec3 posL, vec3 negL) {
  const vec3  R      = normalize(shInp.pfxRight);
  const vec3  U      = normalize(shInp.pfxUp);
  const vec3  F      = normalize(shInp.normal);
  const float shadow = sunShadow(shInp.pos, F);

  const vec3  fromCam = normalize(shInp.pos - scene.camPos);
  const float cosT    = dot(fromCam, scene.sunDir);
  const float mie     = 0.72 * henyeyGreenstein(cosT, 0.65) + 0.28 * henyeyGreenstein(cosT, -0.35);
  const float nightW  = computeNightWeight();

  // Direct sun with real 6-Way directional self-shadowing + Mie forward scattering
  const float sun6    = eval6WayDir(scene.sunDir, R, U, F, posL, negL);
  const float sunTerm = sun6 * 1.18 * Fd_Lambert + mie * (0.42 + 0.58 * sun6) * 1.35;
  const vec3  lcolor  = scene.sunColor * sunTerm * mix(0.18, 1.0, shadow);

  // 6-Way Sky Hemisphere Irradiance: bright sunlit/sky-lit top crest + cool self-shadowed underside!
  const float wUp     = eval6WayDir(vec3(0.0,  1.0, 0.0), R, U, F, posL, negL);
  const float wDn     = eval6WayDir(vec3(0.0, -1.0, 0.0), R, U, F, posL, negL);
  const float wSide   = 0.5 * (eval6WayDir(R, R, U, F, posL, negL) + eval6WayDir(-R, R, U, F, posL, negL));
  const vec3  irrUp   = sampleSkyIrradiance(vec3(0.0,  1.0, 0.0));
  const vec3  irrSide = sampleSkyIrradiance(F);
  const vec3  irrDn   = sampleSkyIrradiance(vec3(0.0, -1.0, 0.0));
  const vec3  skyRaw  = irrUp * (wUp * 0.62) + irrSide * (wSide * 0.34) + irrDn * (wDn * 0.16);
  const vec3  sky     = physicalSkyFill(skyRaw, nightW);

  const float ao6     = clamp(0.45 + 0.55 * (wUp * 0.65 + wSide * 0.35), 0.32, 1.15);
  const vec3  ambient = scene.ambient * ao6 +
                        mix((F.y * 0.25 + 0.75) * NightAmbient * Fd_Lambert * ao6,
                            physicalNightFill(F, nightW) * ao6, nightW);
  return (lcolor + ambient + sky + mistRainbow(shInp.pos, shadow, nightW));
  }
#endif

vec3 diffuseLight(float a) {
  vec3  norm   = normalize(shInp.normal);
  float shadow = sunShadow(shInp.pos, norm);
#if (MESH_TYPE==T_PFX)
  const vec3  fromCam = normalize(shInp.pos - scene.camPos);
  const float cosT    = dot(fromCam, scene.sunDir);
  const float mie     = 0.72 * henyeyGreenstein(cosT, 0.65) + 0.28 * henyeyGreenstein(cosT, -0.35);
  const float light   = mie * 1.8 + 0.22 * Fd_Lambert;
  const float nightW  = computeNightWeight();

  const vec3  lcolor  = scene.sunColor * light * shadow;
  const vec3  skyIrr  = mix(sampleSkyIrradiance(vec3(0.0, 1.0, 0.0)), sampleSkyIrradiance(norm), 0.5) * 0.85;
  const vec3  sky     = physicalSkyFill(skyIrr, nightW);
  const vec3  ambient = scene.ambient + mix((norm.y * 0.25 + 0.75) * NightAmbient * Fd_Lambert,
                                            physicalNightFill(norm, nightW), nightW);
  return (lcolor + ambient + sky);
#else
  const float light   = lambert(norm);
  const vec3  lcolor  = scene.sunColor * light * shadow;
  const vec3  ambient = scene.ambient + (norm.y * 0.25 + 0.75) * NightAmbient * Fd_Lambert;
  const vec3  sky     = sampleSkyIrradiance(norm) * 0.8;
  return (lcolor + ambient + sky);
#endif
  }

void mainForward(vec4 t) {
#if (MESH_TYPE!=T_PFX)
  if((scene.viewFlags2 & VF2_WATERFALLS) != 0u) {
    const uint bFlags = bucket[bucketId].flags;
    if((bFlags & (BK_WATERFALL | BK_WATERFALL_FOAM)) != 0u) {
      const float shadow = sunShadow(shInp.pos, normalize(shInp.normal));
      const vec4  fog    = fogOwnDepth();
      float react = 0.70;
      if((bFlags & BK_WATERFALL) != 0u) {
        outColor = evalWaterfallCurtain(t, shInp.pos, shInp.normal, shInp.uv, shadow, fog, react);
        } else {
#if defined(FLAT_NORMAL)
        const bool isDecal = false;
#else
        const bool isDecal = true;
#endif
        outColor = evalWaterfallFoam(t, shInp.pos, shInp.normal, shInp.uv, shadow, fog, isDecal, react);
        }
#if defined(TAA_REACTIVE)
      outReactive = vec4(react, 0, 0, outColor.a);
#endif
      return;
      }
    }
#endif
  vec3  color = t.rgb;
  float alpha = t.a;

#if defined(ATEST)
  alpha = (alpha-0.5)*2.0;
#endif

  const vec3 albedo = textureAlbedo(color.rgb);
#if (MESH_TYPE==T_PFX) && defined(MATERIAL_MAPS)
  vec3 posL, negL;
  if(shInp.flip.z>=0.0) {
    const float bl  = shInp.flip.z;
    const vec4  n0r = texture(sampler2D(textureNormal[0], samplerMain), shInp.uv,      scene.mipBias);
    const vec4  o0r = texture(sampler2D(textureOrm[0],    samplerMain), shInp.uv,      scene.mipBias);
    const vec4  n1r = texture(sampler2D(textureNormal[0], samplerMain), shInp.flip.xy, scene.mipBias);
    const vec4  o1r = texture(sampler2D(textureOrm[0],    samplerMain), shInp.flip.xy, scene.mipBias);
    const vec2  mv0 = (vec2(n0r.a, o0r.a) * 2.0 - 1.0) * (8.0 / 1024.0);
    const vec2  mv1 = (vec2(n1r.a, o1r.a) * 2.0 - 1.0) * (8.0 / 1024.0);
    const vec2  u0  = shInp.uv - mv0 * bl;
    const vec2  u1  = shInp.flip.xy + mv1 * (1.0 - bl);
    posL = mix(texture(sampler2D(textureNormal[0], samplerMain), u0, scene.mipBias).rgb,
               texture(sampler2D(textureNormal[0], samplerMain), u1, scene.mipBias).rgb, bl);
    negL = mix(texture(sampler2D(textureOrm[0],    samplerMain), u0, scene.mipBias).rgb,
               texture(sampler2D(textureOrm[0],    samplerMain), u1, scene.mipBias).rgb, bl);
    } else {
    posL = texture(sampler2D(textureNormal[0], samplerMain), shInp.uv, scene.mipBias).rgb;
    negL = texture(sampler2D(textureOrm[0],    samplerMain), shInp.uv, scene.mipBias).rgb;
    }
  color = albedo * diffuseLight6Way(posL, negL) * scene.exposure;
#else
  color = albedo * diffuseLight(alpha) * scene.exposure;
#endif
#if (MESH_TYPE==T_PFX)
  // smoke and steam lit by the fires next to them, as light.frag lights a surface
  color += albedo * shInp.pointLight * max(1.0, scene.exposure) * Fd_Lambert * 0.25;
#endif

  const vec4 fog = fogOwnDepth();
  color = color*fog.a + fog.rgb;

#if defined(SOFT_PARTICLE)
  alpha *= softParticle(pushPfx.softDepth);
#endif
  outColor = vec4(color,alpha);
#if defined(TAA_REACTIVE)
  // SrcAlpha, 1-SrcAlpha: mask = w*a + mask*(1-a), the opacity of the reactive; a still surface in front hides it
  outReactive = vec4(reactiveWeight(), 0, 0, alpha);
#endif
  }
#endif

#if defined(EMISSIVE)
void mainEmissive(vec4 t) {
  vec3  color = textureEmmisive(t.rgb);
  float alpha = t.a;
#if (MESH_TYPE==T_PFX) && !defined(MULTIPLY)
  // A flame keeps its own luminance, so it reads brighter than the scene as the exposure rises at dusk and at
  // night; the factor leaves it as it was under the noon sun (EmissiveSunRatio, common.glsl).
  float gain = min(EmissiveSunRatio * scene.GSunIntensity * scene.exposure, EmissiveMaxGain);
#if defined(TAA_REACTIVE)
  const uint fStyle = pushPfx.fireStyle & 0xFFu;
  if(fStyle!=0u && fStyle!=HearthFlameFlipbook && (scene.viewFlags2 & VF2_HEARTH_FIRE)!=0u) {
    // World-wide automatic procedural HDR fire for vanilla additive fire sprites/PFX (hearth_fire.glsl).
    const vec2 screenUv = gl_FragCoord.xy * scene.screenResInv;
    vec4 wpos = scene.viewProjectInv * vec4(screenUv*2.0 - vec2(1.0), gl_FragCoord.z, 1.0);
    wpos.xyz /= wpos.w;
#if defined(MAT_COLOR)
    const vec3 tintRgb = shInp.color.rgb;
#else
    const vec3 tintRgb = vec3(1.0);
#endif
    color = evalHearthFlame(t, shInp.uv, tintRgb, wpos.xyz, fStyle, gain, alpha);
    } else {
    // Remastered multi-frame particles.d fire flipbooks: carve rising turbulent filaments and
    // blackbody thermal color separation BEFORE the "hdr" edge-vs-core gain curve so carved
    // pockets drop cleanly into deep crimson-orange while hot crests blaze white-gold.
    if(fStyle==HearthFlameFlipbook && (scene.viewFlags2 & VF2_HEARTH_FIRE)!=0u) {
      const vec2 screenUv = gl_FragCoord.xy * scene.screenResInv;
      vec4 wpos = scene.viewProjectInv * vec4(screenUv*2.0 - vec2(1.0), gl_FragCoord.z, 1.0);
      wpos.xyz /= wpos.w;
      color = evalFlipbookFlameDetail(color, shInp.uv, pushPfx.fireStyle, wpos.xyz);
      }
    // particles.d "hdr": dim texels take hdrEdge of the gain and keep their hue; bright core goes to white.
    if(pushPfx.hdrInvRange>0.0) {
      const float peak = max(color.r, max(color.g, color.b));
      const float k    = clamp((peak-pushPfx.hdrFrom)*pushPfx.hdrInvRange, 0.0, 1.0);
      gain = 1.0 + (gain-1.0)*mix(pushPfx.hdrEdge, 1.0, k*k*(3.0-2.0*k));
      }
    color *= gain;
    }
#else
  color *= gain;
#endif
#endif
#if defined(MAT_FOG)
  color *= fogOwnDepth().a;
#endif
#if defined(SOFT_PARTICLE)
  alpha *= softParticle(pushPfx.softDepth); // additive with SrcAlpha: the alpha weighs the added light
#endif
  outColor = vec4(color,alpha);
#if defined(TAA_REACTIVE)
  // SrcAlpha, One: mask += w*e*a, the added light in shares of Lref (on screen, after the exposure)
  const float e = clamp(dot(color, vec3(0.25, 0.5, 0.25))*scene.reactiveLrefInv, 0.0, 1.0);
  outReactive = vec4(reactiveWeight()*e, 0, 0, alpha);
#endif
  }
#endif

#if defined(GHOST) && (MESH_TYPE==T_PFX)
// The shimmer of hot air over a fire (particles.d "haze").
float hazeHash(vec3 p) {
  p = fract(p*vec3(0.1031, 0.1030, 0.0973));
  p += dot(p, p.yxz + 33.33);
  return fract((p.x + p.y)*p.z);
  }

float hazeNoise(vec3 p) {
  const vec3 i = floor(p);
  vec3       f = fract(p);
  f = f*f*(3.0-2.0*f);
  const float a = mix(mix(hazeHash(i),               hazeHash(i+vec3(1,0,0)), f.x),
                      mix(hazeHash(i+vec3(0,1,0)),   hazeHash(i+vec3(1,1,0)), f.x), f.y);
  const float b = mix(mix(hazeHash(i+vec3(0,0,1)),   hazeHash(i+vec3(1,0,1)), f.x),
                      mix(hazeHash(i+vec3(0,1,1)),   hazeHash(i+vec3(1,1,1)), f.x), f.y);
  return mix(a, b, f.z);
  }

void mainGhost(vec4 t) {
  const vec2  uv   = gl_FragCoord.xy*scene.screenResInv;
  const vec2  c    = shInp.uv*2.0 - vec2(1.0);
  const float rim  = clamp(1.0 - dot(c,c), 0.0, 1.0);
  const float k    = rim*rim*shInp.color.a;

  const float own  = linearDepth(gl_FragCoord.z, scene.clipInfo);
  vec4        wpos = scene.viewProjectInv*vec4(uv*2.0-vec2(1.0), gl_FragCoord.z, 1.0);
  wpos.xyz /= wpos.w;

  // hot air rises at about 1 m/s and its cells live for a fraction of a second
  const float time = float(scene.tickCount32 % 1000000u)*0.001;
  vec3        q    = wpos.xyz*pushPfx.hdrInvRange;
  q.y -= time*100.0*pushPfx.hdrInvRange;
  const vec3  morph = vec3(0.0, 0.0, time*1.7);
  vec2 n = vec2(hazeNoise(q + morph), hazeNoise(q.zyx + vec3(17.3, 5.1, 9.7) - morph)) - vec2(0.5);
  n     += (vec2(hazeNoise(q*2.3 - morph), hazeNoise(q.zyx*2.3 + vec3(3.1, 11.9, 1.3) + morph)) - vec2(0.5))*0.5;
  n     *= vec2(1.0, 0.6);

  const float cmPerPx = max(length(dFdx(wpos.xyz)), 1e-3);
  vec2 shift = n*(2.0*k*pushPfx.hdrFrom/cmPerPx)*scene.screenResInv;
  const float behind = linearDepth(textureLod(gbufferDepth, uv+shift, 0).r, scene.clipInfo);
  if(behind<own)
    shift = vec2(0.0);

  outColor = vec4(textureLod(sceneColor, uv+shift, 0).rgb, 1.0);
#if defined(TAA_REACTIVE)
  outReactive = vec4(1.0, 0, 0, smoothstep(0.0, 0.25, k));
#endif
  }
#elif defined(GHOST)
void mainGhost(vec4 t) {
  vec3  color  = textureAlbedo(t.rgb) * 5.0;
  vec3  normal = normalize(shInp.normal);

  normal = (scene.viewProject*vec4(normal,0.0)).xyz;

  vec2  fragCoord = (gl_FragCoord.xy*scene.screenResInv)*2.0-vec2(1.0);
  fragCoord += normal.xy * 0.01;

  vec4 back = textureLod(sceneColor, (fragCoord*0.5+0.5), 0);

  // sceneColor is stashed after the fog pass, so back.rgb already carries full-ray distance fog.
  const vec4 fog    = fogOwnDepth();
  const vec3 tinted = mix(back.rgb * color, back.rgb, vec3(0.6));
  outColor = vec4(back.rgb + (tinted - back.rgb) * fog.a, t.a);
#if defined(TAA_REACTIVE)
  outReactive = vec4(0); // no blending: the refracted scene behind is not reactive
#endif
  }
#endif

#if defined(WATERFALL)
// Post-fog translucent waterfall pass (reports/engine/2026-12-waterfall-st-flip & xardas-waterfall):
// dual-layer gravity-stretched scrolling + dynamic lateral edge erosion + DXT5nm normals +
// post-water depth intersection fade + skyIrradiance/Mie/SSS + single-pass surface fog + TAA reactive mask.
void mainWaterfall(vec4 t) {
  const WaterParams wp = waterParams[bucket[bucketId].emberAuto];
  if(wp.opacity<=0.0)
    discard;
  const vec3 dpdx = dFdx(shInp.pos);
  const vec3 dpdy = dFdy(shInp.pos);
  const vec3 view = normalize(scene.camPos - shInp.pos);

  vec3 surfN = normalize(shInp.normal);
  if(dot(surfN, view)<0.0)
    surfN = -surfN;

#if defined(BINDLESS)
  nonuniformEXT uint tId = bucketId;
#else
  const uint tId = 0u;
#endif

#if defined(MATERIAL_MAPS)
  const bool  hasFlow  = (wp.flags & WF_HAS_FLOW)!=0u;
#else
  const bool  hasFlow  = false;
#endif
  // Per-strand UV decoding (v.uv.x = strandId + clamp(localU, 0.002, 0.998)) gated on WF_HAS_FLOW
  // so legacy wrapping waterfalls keep continuous UVs across integer boundaries.
  const float strandId = hasFlow ? floor(shInp.uv.x) : 0.0;
  const float localU   = hasFlow ? (shInp.uv.x - strandId) : shInp.uv.x;
  const float uOff     = hasFlow ? fract(strandId * 0.381966) : 0.0;

  // Physically proportional 360-degree seamless UV tiling on volumetric 3D water columns:
  // Integer horizontal wrap around the full 360 deg perimeter matches vertical texel density 1:1.3
  // on both front and oblique views with zero seam!
  const float fallT   = clamp(shInp.uv.y, 0.0, 1.0);
  const float uTileA  = max(2.0, floor(wp.detailUvScale * 2.85 + 0.5));
  const float uTileB  = max(3.0, floor(wp.detailUvScale * 4.20 + 0.5));
  const vec2  uvBaseA = vec2((localU + uOff) * uTileA,        (shInp.uv.y / (1.0 + 0.20 * fallT)) * wp.detailUvScale * 3.45);
  const vec2  uvBaseB = vec2((localU + uOff + 0.37) * uTileB, (shInp.uv.y / (1.0 + 0.48 * fallT)) * wp.detailUvScale * 5.10);
  const vec2  duvdxA  = dFdx(uvBaseA);
  const vec2  duvdyA  = dFdy(uvBaseA);
  const vec2  duvdxB  = dFdx(uvBaseB);
  const vec2  duvdyB  = dFdy(uvBaseB);

  vec2  flowVel  = vec2(0.0, 1.0);
  float flowFoam = clamp(dot(t.rgb, vec3(0.3, 0.59, 0.11)) * wp.foamStrength, 0.0, 1.0);
  float flowEdge = 1.0;

#if defined(MATERIAL_MAPS)
  if(hasFlow) {
    const vec4 flow = textureGrad(sampler2D(textureOrm[tId], samplerMain),
                                  vec2(localU, shInp.uv.y), dFdx(shInp.uv), dFdy(shInp.uv));
    flowVel = flow.rg * 2.0 - 1.0;
    if(dot(flowVel, flowVel)<1e-4)
      flowVel = vec2(0.0, 1.0);
    flowFoam = clamp(flow.b * wp.foamStrength, 0.0, 1.0);
    flowEdge = flow.a;
    }
#endif

  vec2 curlOffA = vec2(0.0);
  vec2 curlOffB = vec2(0.0);
  if(wp.curlWarp>0.001) {
    const float tSec     = float(scene.tickCount32 % 1000000u) * 0.001;
    const float warpGain = wp.curlWarp * smoothstep(0.05, 0.75, fallT);
    const float spdW     = max(wp.flowSpeed, 0.35);

    // 2pi-periodic long-wavelength organic fluid S-bends around closed 360-degree columns (zero seam!)
    const float angA     = (localU + uOff) * 6.2831853;
    const float yWarpA   = shInp.uv.y * 2.4 - tSec * spdW * 0.45;
    const vec2  curlA1   = vec2(
      sin(yWarpA * 1.7 + cos(angA + tSec * 0.55)),
      cos(angA - sin(yWarpA * 1.4 - tSec * 0.42)) * 0.55
    );
    const vec2  curlA2   = vec2(
      sin(yWarpA * 3.1 + cos(angA * 2.0 - tSec * 0.85)),
      cos(angA * 2.0 - sin(yWarpA * 2.7 + tSec * 0.70)) * 0.55
    ) * 0.35;
    curlOffA = (curlA1 + curlA2) * (warpGain * 0.22);

    const float angB     = (localU + uOff + 0.37) * 6.2831853;
    const float yWarpB   = shInp.uv.y * 2.9 - tSec * spdW * 0.68;
    const vec2  curlB1   = vec2(
      sin(yWarpB * 1.8 - cos(angB - tSec * 0.70)),
      cos(angB + sin(yWarpB * 1.7 + tSec * 0.50)) * 0.55
    );
    const vec2  curlB2   = vec2(
      sin(yWarpB * 3.3 - cos(angB * 2.0 + tSec * 0.95)),
      cos(angB * 2.0 + sin(yWarpB * 3.0 - tSec * 0.80)) * 0.55
    ) * 0.35;
    curlOffB = (curlB1 + curlB2) * (warpGain * 0.26);
    }

  // 3-Layer Internal Parallax Thickness (Death Stranding / UE5 technique):
  vec2 parallaxOff = vec2(0.0);
  if(hasFlow) {
    const vec3 pN  = normalize(surfN);
    const vec3 py  = cross(dpdy, pN);
    const vec3 px  = cross(pN, dpdx);
    const vec3 tV  = py * duvdxA.x + px * duvdyA.x;
    const vec3 bV  = py * duvdxA.y + px * duvdyA.y;
    const float l2 = max(dot(tV, tV), dot(bV, bV));
    if(l2 > 1e-18) {
      const float invL  = inversesqrt(l2);
      const vec3  tDir  = tV * invL;
      const vec3  bDir  = bV * invL;
      const float vDotN = max(abs(dot(view, pN)), 0.34);
      parallaxOff = clamp(vec2(dot(view, tDir), dot(view, bDir)) / vDotN, vec2(-1.6), vec2(1.6));
      }
    }

  vec4  texA   = t;
  vec4  texB   = t;
  vec4  texD   = t;
  vec2  uv0A   = uvBaseA + curlOffA, uv1A = uv0A;
  vec2  uv0B   = uvBaseB + curlOffB + parallaxOff * 0.022, uv1B = uv0B;
  vec2  uv0D   = uvBaseA + curlOffA * 0.65 - parallaxOff * 0.095 + vec2(0.19, 0.43), uv1D = uv0D;
  float blendA = 0.0, blendB = 0.0, blendD = 0.0;

  if(wp.flowSpeed>0.001) {
    const float distort = max(wp.flowDistort, hasFlow ? 0.0 : 0.45);
    waterDualPhase(uvBaseA + curlOffA, flowVel, wp.flowSpeed * 0.70, distort, 0.0,  uv0A, uv1A, blendA);
    waterDualPhase(uvBaseB + curlOffB + parallaxOff * 0.022, flowVel, wp.flowSpeed * 1.25, distort, 0.31, uv0B, uv1B, blendB);
    waterDualPhase(uvBaseA + curlOffA * 0.65 - parallaxOff * 0.095 + vec2(0.19, 0.43), flowVel, wp.flowSpeed * 0.50, distort * 0.85, 0.63, uv0D, uv1D, blendD);
    const vec4 a0 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv0A, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
    const vec4 a1 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv1A, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
    const vec4 b0 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv0B, duvdxB*scene.mipGradScale, duvdyB*scene.mipGradScale);
    const vec4 b1 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv1B, duvdxB*scene.mipGradScale, duvdyB*scene.mipGradScale);
    const vec4 d0 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv0D, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
    const vec4 d1 = textureGrad(sampler2D(textureMain[tId], samplerMain), uv1D, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
    texA = mix(a0, a1, blendA);
    texB = mix(b0, b1, blendB);
    texD = mix(d0, d1, blendD);
    } else {
    const float tSec = float(scene.tickCount32 % 1000000u) * 0.001;
    texB = textureGrad(sampler2D(textureMain[tId], samplerMain),
                       uv0B - vec2(0.0, tSec * 0.55), duvdxB*scene.mipGradScale, duvdyB*scene.mipGradScale);
    texD = texA;
    }

#if defined(MATERIAL_MAPS)
  if((wp.flags & WF_HAS_NORMAL)!=0u) {
    if(wp.flowSpeed>0.001) {
      const vec4 nm0A = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv0A, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
      const vec4 nm1A = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv1A, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
      const vec4 nm0B = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv0B, duvdxB*scene.mipGradScale, duvdyB*scene.mipGradScale);
      const vec4 nm1B = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv1B, duvdxB*scene.mipGradScale, duvdyB*scene.mipGradScale);
      const vec2 xyA  = mix(nm0A.ag, nm1A.ag, blendA) * 2.0 - 1.0;
      const vec2 xyB  = mix(nm0B.ag, nm1B.ag, blendB) * 2.0 - 1.0;
      const vec2 xy   = xyA * 0.60 + xyB * 0.55;
      const vec3 tn   = vec3(xy, sqrt(max(0.05, 1.0 - min(dot(xy, xy), 0.95))));
      surfN = mappedNormal(surfN, dpdx, dpdy, duvdxA, duvdyA, tn);
      } else {
      const vec4 nm = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv0A, duvdxA*scene.mipGradScale, duvdyA*scene.mipGradScale);
      surfN = mappedNormal(surfN, dpdx, dpdy, duvdxA, duvdyA, nm);
      }
    }
#endif

  const float lumaA     = dot(texA.rgb, vec3(0.299, 0.587, 0.114));
  const float lumaB     = dot(texB.rgb, vec3(0.299, 0.587, 0.114));
  const float lumaD     = dot(texD.rgb, vec3(0.299, 0.587, 0.114));
  const float billowA   = smoothstep(0.18, 0.88, lumaA);
  const float billowB   = smoothstep(0.22, 0.90, lumaB);
  const float billowD   = smoothstep(0.16, 0.86, lumaD);
  const float clumpSurf = clamp(billowA * 0.58 + billowB * 0.42 + billowA * billowB * 0.28, 0.0, 1.0);
  const float clump     = clamp(mix(billowD * 0.72, clumpSurf, smoothstep(0.10, 0.65, clumpSurf)), 0.0, 1.0);
  const float rawLuma   = mix(lumaD * 0.76, max(lumaA, lumaB), clumpSurf);
  const vec3  deepCol   = vec3(0.50, 0.58, 0.65) * mix(0.84, 1.05, billowD);
  const vec3  surfCol   = vec3(0.97, 0.985, 1.00);
  const vec3  albedoTex = mix(deepCol, surfCol, smoothstep(0.16, 0.90, rawLuma));
  const float combAlpha = clamp(mix(max(texA.a, texD.a * 0.85), max(texA.a, texB.a), 0.55), 0.0, 1.0);

  // Post-water gbufferDepth intersection fade where the falling sheet meets rock or the plunge pool
  const vec2  screenUv  = gl_FragCoord.xy * scene.screenResInv;
  const float behind    = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float own       = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float depthGap  = max(behind - own, 0.0);
  const float depthFade = wp.softEdgeCm>0.0 ? smoothstep(0.0, wp.softEdgeCm, depthGap) : 1.0;

  // Height-dependent 360-degree optical thickness & spray dispersion
  const vec3  geomN     = normalize(shInp.normal);
  const float ndotv     = clamp(abs(dot(view, geomN)), 0.0, 1.0);
  const float dispT     = smoothstep(0.08, 0.95, fallT);
  const float coreWt    = hasFlow ? smoothstep(mix(0.18, 0.30, dispT), mix(0.68, 0.90, dispT), ndotv) : 1.0;
  const float sprayMask = clamp(billowB * 0.62 + clump * 0.38, 0.0, 1.0);
  const float grazeLo   = mix(0.08, 0.22, dispT);
  const float grazeHi   = mix(0.42, 0.86, dispT);
  const float grazeBase = smoothstep(grazeLo, grazeHi, ndotv);
  const float grazeEdge = smoothstep(mix(0.60, 0.05, grazeBase), mix(0.97, 0.45, grazeBase), sprayMask);
  const float viewSoft  = hasFlow ? mix(grazeEdge * grazeBase, 1.0, smoothstep(0.58, 0.92, ndotv)) : 1.0;

  const float streakDen = clamp(clump * 0.68 + combAlpha * 0.32, 0.0, 1.0);
  const float eroded    = clamp(flowEdge * mix(0.45, 1.35, smoothstep(0.14, 0.78, streakDen)), 0.0, 1.0);
  const float edgeMask  = hasFlow ? smoothstep(0.06, 0.52, eroded) * viewSoft : 1.0;
  const float edgeFade  = depthFade * edgeMask;

  // Screen-space refraction of the post-water, post-fog scene behind the stream (stronger in coherent upper stream)
  const float upperStruct = hasFlow ? (1.0 - smoothstep(0.08, 0.42, fallT)) : 0.0;
  vec2 refrUv = screenUv + (scene.viewProject * vec4(surfN, 0.0)).xy * wp.refraction * mix(1.0, 2.2, upperStruct) * edgeFade * (1.0 - coreWt * 0.35);
  const float refrBehind = linearDepth(textureLod(gbufferDepth, refrUv, 0).r, scene.clipInfo);
  if(refrBehind<own)
    refrUv = screenUv;
  const vec3 refrColor = textureLod(sceneColor, refrUv, 0).rgb;

  // Physical volumetric whitewater lighting: bright multiple scattering + 3D cumulus billow relief.
  const float shadow   = sunShadow(shInp.pos, surfN);
  const float nDotL    = clamp(dot(scene.sunDir, surfN), 0.0, 1.0);
  const float wrapSun  = clamp(dot(scene.sunDir, surfN) * 0.45 + 0.55, 0.0, 1.0);
  const float cosTheta = dot(-view, scene.sunDir);
  const float mie      = 0.72 * henyeyGreenstein(cosTheta, 0.62) + 0.28 * henyeyGreenstein(cosTheta, -0.30);
  const float nightW   = computeNightWeight();

  const float crestShade  = hasFlow ? mix(0.52, 1.0, smoothstep(0.0, 0.14, fallT)) : 1.0;
  const float aerateRamp  = hasFlow ? mix(0.12, 1.0, smoothstep(0.05, 0.48, fallT)) : 1.0;
#if (MESH_TYPE!=T_PFX)
  const float vatSurge    = clamp(shInp.vatSurge, -1.0, 1.0);
#else
  const float vatSurge    = 0.0;
#endif
  const float billowShade = mix(0.60, 1.12, clump) *
                            clamp(0.62 + 0.36 * surfN.y + 0.20 * dot(surfN, normalize(vec3(0.35, 0.82, 0.45))), 0.48, 1.16) *
                            clamp(1.0 + 0.16 * vatSurge, 0.80, 1.18);

  const vec3  skyDir   = physicalSkyFill(sampleSkyIrradiance(surfN), nightW);
  const vec3  skyUp    = physicalSkyFill(sampleSkyIrradiance(vec3(0.0, 1.0, 0.0)), nightW);
  const vec3  skyMulti = mix(skyDir, skyUp, 0.45) * mix(0.84, 0.26, nightW);
  const vec3  amb      = scene.ambient * mix(0.95, 0.52, nightW) + physicalNightFill(surfN, nightW);
  const vec3  sunTerm  = scene.sunColor * (nDotL * 0.65 * Fd_Lambert + wrapSun * 0.38 * Fd_Lambert + mie * 0.42) * mix(0.28, 1.0, shadow);
  const vec3  incident = (sunTerm + amb + skyMulti) * crestShade * billowShade * scene.exposure;

  const float mistAtomize = smoothstep(0.70, 1.0, fallT);
  const float coreFloor   = mix(0.05, 0.30, coreWt) * aerateRamp;
  const float surgeFoam   = 0.18 * max(vatSurge, 0.0) - 0.14 * max(-vatSurge, 0.0);
  const float streakFoam  = clamp(max(coreFloor, flowFoam * aerateRamp * mix(0.18, 1.05, clump) + mistAtomize * 0.14 + surgeFoam), 0.0, 0.96);
  const vec3  foamLit     = textureAlbedo(albedoTex) * incident + mistRainbow(shInp.pos, shadow, nightW) * (mistAtomize * scene.exposure);

  const vec3  refl       = reflect(-view, surfN);
  const float f          = fresnel(-view, surfN, IorWater);
  const vec3  skyRefl    = physicalSkyFill(sampleSkyIrradiance(refl), nightW) * mix(0.68, 0.28, nightW);
  const vec3  envRefl    = (skyRefl + amb * 0.60) * crestShade * wp.indoorSkyVis * scene.exposure * WaterAlbedo;
  const float wetRough   = mix(mix(0.32, 0.20, upperStruct), 0.48, streakFoam);
  const vec3  spec       = materialSpecular(surfN, view, scene.sunDir, vec3(WaterF0), wetRough) *
                           scene.sunColor * (nDotL * shadow * mix(0.32, 0.55, upperStruct)) * scene.exposure;
  const vec3  liquidTint = mix(vec3(0.82, 0.88, 0.86), vec3(0.86, 0.90, 0.92), aerateRamp);
  const float fClamped   = clamp(f * 0.95, 0.0, 0.68);
  const float refrWeight = (1.0 - fClamped) * (1.0 - streakFoam);
  // refrColor is sampled from post-fog sceneColor: keep its existing fog intact and apply foreground fog only
  // to the waterfall's own reflection, specular and foam lighting.
  const vec3  bgContrib  = refrColor * liquidTint * refrWeight;
  const vec3  fgContrib  = (envRefl * fClamped + spec * (1.0 - streakFoam * 0.78)) * (1.0 - streakFoam) +
                           foamLit * streakFoam;
  const vec4  fog        = fogOwnDepth();
  const vec3  color      = bgContrib + fgContrib * fog.a + fog.rgb * (1.0 - refrWeight);

  const float upperAlpha   = mix(1.0, 0.72, upperStruct * (1.0 - streakFoam * 0.65));
  const float sheetDensity = mix(0.20, 0.86, clamp(streakFoam * 0.65 + coreWt * 0.22 + combAlpha * 0.13, 0.0, 1.0)) *
                             upperAlpha * (1.0 - mistAtomize * 0.14) * clamp(1.0 + 0.18 * vatSurge, 0.78, 1.16);
  const float alpha        = clamp(sheetDensity * wp.opacity * edgeFade, 0.0, 1.0);
  outColor = vec4(color, alpha);
#if defined(TAA_REACTIVE)
  outReactive = vec4(1.0, 0.0, 0.0, alpha);
#endif
  }
#endif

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
#if defined(ATEST)
  if(t.a<alphaThreshold())
    discard;
#endif
#if defined(MAT_COLOR)
  t *= shInp.color;
#endif

#if defined(WATERFALL)
  mainWaterfall(t);
#elif defined(FORWARD)
  mainForward(t);
#elif defined(EMISSIVE)
  mainEmissive(t);
#elif defined(GHOST)
  mainGhost(t);
#endif

#if defined(MAT_CLUSTER_LEVEL)
  if(clusterLevel != 0u) {
    outColor.rgb = debugColors[(clusterLevel - 1u) % uint(debugColors.length())] * scene.exposure;
    }
#endif
#if DEBUG_DRAW
  outColor = vec4(debugColors[debugId%debugColors.length()],1.0);
#endif
  }
