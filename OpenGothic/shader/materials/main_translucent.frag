#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "materials_common.glsl"
#include "lighting/tonemapping.glsl"

#if defined(FORWARD)
#include "lighting/shadow_sampling.glsl"
#if defined(MAT_SUN_SHADOW)
#include "virtual_shadow/vsm_sun_shadow.glsl"
#endif
#if (MESH_TYPE!=T_PFX)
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
#if defined(FORWARD) || (defined(EMISSIVE) && !defined(MULTIPLY)) || defined(GHOST)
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

float henyeyGreenstein(float cosTheta, float g) {
  float g2 = g * g;
  float denom = 1.0 + g2 - 2.0 * g * cosTheta;
  return (1.0 - g2) / (4.0 * M_PI * pow(denom, 1.5));
  }

vec3 diffuseLight(float a) {
  vec3  norm   = normalize(shInp.normal);
#if (MESH_TYPE==T_PFX)
  vec3  view   = normalize(shInp.pos - scene.camPos);
  float light  = henyeyGreenstein(-dot(view,scene.sunDir), a*0.63);
#else
  float light  = lambert(norm);
#endif
  float shadow = sunShadow(shInp.pos, norm);

  vec3  lcolor  = scene.sunColor * light * shadow;
  vec3  ambient = scene.ambient + (norm.y*0.25+0.75) * NightAmbient * Fd_Lambert;
  return (lcolor + ambient + ambient);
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
  color = albedo * diffuseLight(alpha) * scene.exposure;
#if (MESH_TYPE==T_PFX)
  // smoke and steam lit by the fires next to them, as light.frag lights a surface
  color += albedo * shInp.pointLight * max(1.0, scene.exposure) * Fd_Lambert * 0.25;
#endif

  const vec4 fog = fogOwnDepth();
  color = color*fog.a + fog.rgb;

#if defined(SOFT_PARTICLE)
  alpha *= softParticle();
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
  alpha *= softParticle(); // additive with SrcAlpha: the alpha weighs the added light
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

  // sceneColor is stashed before the fog pass
  const vec4 fog = fogOwnDepth();
  outColor = vec4(mix(back.rgb * color, back.rgb, vec3(0.6))*fog.a + fog.rgb, t.a);
#if defined(TAA_REACTIVE)
  outReactive = vec4(0); // no blending: the refracted scene behind is not reactive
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

#if defined(FORWARD)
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
