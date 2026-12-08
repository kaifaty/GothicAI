#version 460
#extension GL_ARB_separate_shader_objects       : enable
#extension GL_GOOGLE_include_directive          : enable
#extension GL_EXT_samplerless_texture_functions : enable

#include "lighting/tonemapping.glsl"
#include "lighting/purkinje_shift.glsl"
#include "scene.glsl"
#include "common.glsl"
#if defined(MATERIAL_MAPS) && !defined(SURFEL_GI)
#include "lighting/eye_brdf.glsl"
#include "lighting/crown_light.glsl"
#endif
#if defined(MATERIAL_MAPS)
#include "lighting/material_brdf.glsl"
#include "lighting/skin_brdf.glsl"
#include "lighting/hair_brdf.glsl"
#endif

layout(binding  = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding  = 1) uniform texture2D  gbufDiffuse;
layout(binding  = 2) uniform usampler2D gbufNormal;
#if defined(MATERIAL_MAPS)
layout(binding = 12) uniform texture2D gbufOrm;
#if !defined(SURFEL_GI)
layout(binding = 13) uniform sampler2D skyViewLut;
layout(binding = 14) uniform texture2D gbufferDepth;
#endif
#endif
#if defined(SURFEL_GI)
layout(binding  = 3) uniform sampler2D  surfGi;
layout(binding  = 4) uniform sampler2D  ssao;
layout(binding  = 5, std430) readonly buffer SB0 { uint count, one1, one2, added; } surf;
#elif defined(SSAO)
layout(binding  = 3) uniform texture2D  irradiance;
layout(binding  = 4) uniform sampler2D  ssao;
#else
layout(binding  = 3) uniform texture2D  irradiance;
#endif

layout(location = 0) out vec4 outColor;

vec2 uv = gl_FragCoord.xy*scene.screenResInv;

#if defined(SSAO)
float textureSsao() { return textureLod(ssao, uv, 0).r; }
#else
float textureSsao() { return 1; }
#endif

#if !defined(SURFEL_GI)
vec3 skyIrradiance(vec3 n) {
  ivec3 d;
  d.x = n.x>=0 ? 1 : 0;
  d.y = n.y>=0 ? 1 : 0;
  d.z = n.z>=0 ? 1 : 0;

  n = n*n;

  vec3 ret = vec3(0);
  ret += texelFetch(irradiance, ivec2(0,d.x), 0).rgb * n.x;
  ret += texelFetch(irradiance, ivec2(1,d.y), 0).rgb * n.y;
  ret += texelFetch(irradiance, ivec2(2,d.z), 0).rgb * n.z;

  return ret;
  }
#endif

float grayscale(vec3 color) {
  return dot(color, vec3(0.2125, 0.7154, 0.0721));
  }

vec3 luminance(vec3 norm) {
#if defined(SURFEL_GI)
  vec3 ambient = textureLod(surfGi, uv, 0).rgb;
  return ambient;
#else
  vec3 ambient = scene.ambient;
  vec3 sky     = skyIrradiance(norm);

  vec3 ret  = vec3(0);
  ret += ambient;
  ret += sky*0.8;
  ret += (norm.y*0.25+0.75) * NightAmbient * Fd_Lambert;
  return ret;
#endif
  }

void main() {
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);

  const vec4  diff4 = texelFetch(gbufDiffuse, fragCoord, 0);
  const vec3  diff = diff4.rgb;
  const vec3  norm = normalFetch(gbufNormal, fragCoord);

  // const vec3  linear = vec3(1);
  const vec3  linear = textureAlbedo(diff);
  float ao = textureSsao();

  vec3 color;
  vec3 eyeReflection = vec3(0); // the tear film's reflection of the sky, over the screen-space visibility below
#if defined(MATERIAL_MAPS) && !defined(SURFEL_GI)
  const vec4 ormG = texelFetch(gbufOrm, fragCoord, 0);
  const vec4 orm  = gbufOrmMaterial(ormG, diff4.a);
  if(orm.a>0.5 && isGBufHair(diff4.a)) {
    // Hair cards and GRM2 strands: chromatic Dual-Scattering self-shadowing keeps shadowed hair rich and deep
    // instead of chalky clay; subtle keratin sky sheen on dry hair (IOR 1.55) + crisp water-film sheen when wet.
    const vec3  sky   = skyIrradiance(norm);
    const vec3  ms    = hairMultiScatterTint(linear, orm.r);
    color = linear * (scene.ambient + sky*0.8 + (norm.y*0.25+0.75) * NightAmbient * Fd_Lambert) * ms;
    const float hairR = hairDecodeRoughness(orm.a);
    const float wetH  = hairWetHint(hairR);
    const float rOcc  = mix(0.12, 1.0, orm.r * orm.r);
    const float z     = texelFetch(gbufferDepth, fragCoord, 0).r;
    const vec4  pos   = scene.viewProjectInv * vec4(uv*2.0 - 1.0, z, 1.0);
    const vec3  view  = normalize(scene.camPos - pos.xyz/pos.w);
    const float noV   = max(dot(norm, view), 0.0);
    const vec3  refl  = reflect(-view, norm);
    const float dryR  = clamp(hairR * 1.15, 0.36, 0.72);
    const float envR  = mix(dryR, hairR, wetH);
    const vec3  sharpSky = textureSkyLUT(skyViewLut, vec3(0,RPlanet,0), refl, scene.sunDir) * scene.GSunIntensity;
    const vec3  envCol   = mix(sharpSky, sky, envR*envR);
    const float envGain  = mix(0.24 * rOcc, 0.65 * hairShade(orm.r), wetH);
    color += envCol * materialEnvBrdf(vec3(mix(0.042, 0.032, wetH)), envR, noV) * envGain;
    } else
  if(orm.a>0.5 && isGBufEye(diff4.a)) {
    // An eyeball (eye_brdf.glsl): the lids' shade takes all of the ambient light and of the sky's reflection - a
    // white of the eye lit by the ambient alone is what made it glow in the dark. The tear film reflects the sky
    // sharply, by its own F0 and with no fade by roughness. That reflection does not take SSAO: its spheres of
    // 50-150 cm make the whole socket one dark hollow and put out the catchlight; the lids' shade is the eye's own
    // occlusion
    const float lid = orm.b;
    const vec3  sky = skyIrradiance(norm);
    color = linear * (scene.ambient + sky*0.8*orm.r + (norm.y*0.25+0.75) * NightAmbient * Fd_Lambert) * lid;

    const float z = texelFetch(gbufferDepth, fragCoord, 0).r;
    const vec4 pos = scene.viewProjectInv * vec4(uv*2.0 - 1.0, z, 1.0);
    const vec3 view = normalize(scene.camPos - pos.xyz/pos.w);
    const float noV = max(dot(norm, view), 0.0);
    const vec3 refl = reflect(-view, norm);
    const vec3 sharpSky = textureSkyLUT(skyViewLut, vec3(0,RPlanet,0), refl, scene.sunDir) * scene.GSunIntensity;
    // Wet tear-film sky reflection + crisp specular catchlight on the curved corneal dome:
    // Note: main.frag applies Kaplanyan-Tokuyoshi specularAaScreen() to outOrm.g, which raises roughness
    // on the strongly curved corneal dome from 0.03 up to ~0.14..0.24! So smoothstep(0.38, 0.10, orm.g)
    // stays active on the glossy cornea while fading off on rougher surfaces.
    const float wetCornea = smoothstep(0.38, 0.10, orm.g);
    const vec3  catchDir  = normalize(vec3(scene.sunDir.x, max(scene.sunDir.y, 0.38), scene.sunDir.z));
    const vec3  camRight  = normalize(cross(vec3(0.0, 1.0, 0.0), view));
    // Primary sky-window catchlight at classic 10:30 o'clock on the curved corneal dome (just off pupil,
    // low enough in elevation so BOTH eyes catch a symmetric crisp spark cleanly below the hooded upper lid!)
    const vec3  skyDomeDir = normalize(view * 0.86 + vec3(0.0, 0.30, 0.0) - camRight * 0.24);
    const float skyLobe   = pow(max(dot(refl, catchDir), 0.0), 160.0) * 6.0 +
                            pow(max(dot(refl, skyDomeDir), 0.0), 220.0) * 15.0;
    const float upMask    = smoothstep(-0.05, 0.35, refl.y);
    const vec3  skyRefl   = mix(sharpSky, sky, orm.g*orm.g) * (1.0 + 2.0 * wetCornea * upMask);
    // Crisp white specular glint scaled by sky irradiance (bright outdoors, dims naturally at night/indoors)
    const vec3  glintTint = mix(sky, vec3(dot(sky, vec3(0.2126, 0.7152, 0.0722))), 0.72);
    const vec3  catchCol  = (sharpSky * 0.30 + glintTint) * (skyLobe * wetCornea);
    eyeReflection = (skyRefl * materialEnvBrdf(vec3(EyeF0), orm.g, noV) + catchCol) * smoothstep(0.06, 0.35, lid);
    } else
  if((scene.viewFlags2 & VF2_SKIN_SSS)!=0u && isGBufSkin(diff4.a)) {
    const vec3  sky      = skyIrradiance(norm);
    const bool  ownSkin  = orm.a>0.5;
    const float skinAo   = ownSkin ? orm.r : 1.0;
    const vec3  dermalAo = skinMultiScatterAo(skinAo);
    const vec3  diffuseLight = scene.ambient * mix(vec3(1.0), dermalAo, 0.35) + sky*0.8*dermalAo +
                               (norm.y*0.25+0.75) * NightAmbient * Fd_Lambert;
    color = linear * diffuseLight;
    const float z = texelFetch(gbufferDepth, fragCoord, 0).r;
    const vec4  pos = scene.viewProjectInv * vec4(uv*2.0 - 1.0, z, 1.0);
    const vec3  view = normalize(scene.camPos - pos.xyz/pos.w);
    color += skinEnvSpecular(linear, sky*0.8 + scene.ambient, norm, view, orm.g, ownSkin ? orm.b : 0.0, ownSkin) * skinAo;
    } else
  if(orm.a>0.5) {
    // Map AO occludes only diffuse sky light. Screen-space visibility below
    // remains shared with the old ambient path, including inside buildings.
    const float metal = isGBufSkin(diff4.a) ? 0.0 : orm.b;
    const vec3 sky = skyIrradiance(norm);
    const vec3 diffuseLight = scene.ambient + sky*0.8*orm.r +
                              (norm.y*0.25+0.75) * NightAmbient * Fd_Lambert;
    color = linear * diffuseLight * (1.0 - metal);

    const float z = texelFetch(gbufferDepth, fragCoord, 0).r;
    const vec4 pos = scene.viewProjectInv * vec4(uv*2.0 - 1.0, z, 1.0);
    const vec3 view = normalize(scene.camPos - pos.xyz/pos.w);
    const float noV = max(dot(norm, view), 0.0);
    const vec3 reflection = reflect(-view, norm);
    const vec3 sharpSky = textureSkyLUT(skyViewLut, vec3(0,RPlanet,0), reflection, scene.sunDir) * scene.GSunIntensity;
    // The existing sky LUT has no roughness mips. Its diffuse convolution
    // supplies the broad lobe without another pass; split-sum attenuates it.
    const vec3 reflectedSky = mix(sharpSky, sky, orm.g*orm.g);
    const bool isCloth = isGBufCloth(diff4.a);
    const float surfW = ((scene.viewFlags & VF_SURFACE_REFL)!=0u && !isGBufCrown(diff4.a) && !isGBufFoliage(diff4.a) && !isCloth)
                          ? surfaceReflWeight(orm.g, metal) : 0.0;
    color += reflectedSky * materialEnvBrdf(materialF0(linear, metal), orm.g, noV) *
             materialSpecularWeight(orm.g, metal) * (1.0 - surfW);
    if(isCloth)
      color += clothEnvSheen(linear, diffuseLight, norm, view, orm.g, clothDecodeSheen(orm.a));
    if(!isGBufCrown(diff4.a) && !isGBufFoliage(diff4.a) && !isCloth) {
      // Wet glossy dielectric saliva/enamel clearcoat (e.g. teeth IOR 1.63 F0=0.057, wet gums/tongue, glazed wet surfaces):
      // small curved oral geometry gets roughness lifted to ~0.16..0.28 by specularAaScreen and sits inside large-radius
      // SSAO; a restrained sky-dome + key clearcoat lobe gated strictly by baked cavity AO (orm.r^2) restores authentic
      // wet specular glints on exposed front enamel & gum meniscus while keeping deep crevices/molars dark.
      const float wetCoat = smoothstep(0.42, 0.12, orm.g) * (1.0 - smoothstep(0.02, 0.12, metal)) * (orm.r * orm.r);
      if(wetCoat > 0.001) {
        const vec3  camRight = normalize(cross(vec3(0.0, 1.0, 0.0), view));
        const vec3  keyDir   = normalize(vec3(scene.sunDir.x, max(scene.sunDir.y, 0.30), scene.sunDir.z));
        // Gentle +14 deg sky-window reflection catches curved vertical enamel crowns & wet gums cleanly
        const vec3  domeDir  = normalize(view * 0.95 + vec3(0.0, 0.24, 0.0) - camRight * 0.14);
        const float rDome    = clamp(dot(reflection, domeDir), 0.0, 1.0);
        const float rKey     = clamp(dot(reflection, keyDir), 0.0, 1.0);
        const float broad    = (rDome > 1e-4) ? pow(rDome, 12.0) * 0.80 : 0.0;
        const float crisp    = ((rKey  > 1e-4) ? pow(rKey,  36.0) * 2.4 : 0.0) +
                               ((rDome > 1e-4) ? pow(rDome, 42.0) * 4.2 : 0.0);
        const vec3  specTint = mix(sky, vec3(dot(sky, vec3(0.2126, 0.7152, 0.0722))), 0.85);
        const vec3  coatCol  = (sharpSky * 0.18 + specTint) * (broad + crisp);
        // Enamel/saliva Schlick Fresnel (IOR 1.63 -> F0=0.057) without pow(<=0) so noV==1 never produces NaN!
        const float f1       = 1.0 - clamp(noV, 0.0, 1.0);
        const float f2       = f1 * f1;
        const float fWet     = 0.057 + 0.943 * (f2 * f2 * f1);
        eyeReflection += coatCol * (0.30 + 2.6 * fWet) * wetCoat;
        }
      }
    if(isGBufCrown(diff4.a)) {
      // A tree's crown (crown_light.glsl): the same light from behind a leaf comes through it, and the shade of
      // the crown's depth takes its share of all of it
      if(isGBufFoliage(diff4.a)) {
        const vec3 behind = scene.ambient + skyIrradiance(-view)*0.8*orm.r + (0.75-view.y*0.25) * NightAmbient * Fd_Lambert;
        color += linear * FoliageThroughTint * behind * crownSkyThrough(ormG.b, norm, view);
        }
      color *= gbufCrownShade(ormG, diff4.a);
      }
    } else
#endif
    {
    color = linear;
    color *= luminance(norm);
#if defined(MATERIAL_MAPS) && !defined(SURFEL_GI)
    if((scene.viewFlags2 & VF2_FOLIAGE_AUTO)!=0u && isGBufFoliage(diff4.a) && !isGBufGrass(diff4.a) && ormG.b>0.0) {
      // Backlit sky translucency for auto-classified trees, bushes and forest canopies (FoliageAuto),
      // matching the remastered crown path above while leaving legacy Lambert albedo intact.
      const float z = texelFetch(gbufferDepth, fragCoord, 0).r;
      const vec4  pos = scene.viewProjectInv * vec4(uv*2.0 - 1.0, z, 1.0);
      const vec3  view = normalize(scene.camPos - pos.xyz/pos.w);
      const vec3  behind = scene.ambient + skyIrradiance(-view)*0.8 + (0.75-view.y*0.25) * NightAmbient * Fd_Lambert;
      color += linear * FoliageThroughTint * behind * crownSkyThrough(ormG.b, norm, view);
      }
#endif
#if defined(MATERIAL_MAPS) && defined(SURFEL_GI)
    const vec4 ormG = texelFetch(gbufOrm, fragCoord, 0);
    const vec4 orm = gbufOrmMaterial(ormG, diff4.a);
    if(orm.a>0.5 && isGBufEye(diff4.a))
      color *= orm.r * orm.b; // the lid's shade of an eye (common.glsl, GBufEyeBit)
    else if(orm.a>0.5 && isGBufSkin(diff4.a))
      color *= ((scene.viewFlags2 & VF2_SKIN_SSS)!=0u ? skinMultiScatterAo(orm.r) : vec3(orm.r));
    else if(orm.a>0.5 && !isGBufHair(diff4.a))
      color *= orm.r * (1.0 - orm.b) * gbufCrownShade(ormG, diff4.a);
#endif
    }
#if defined(SURFEL_GI)
  //NOTE: pre-exposed already
  color *= ao;
#else
  color *= ao;
  color += eyeReflection;
  color *= scene.exposure;
#endif
#if defined(MATERIAL_MAPS)
  // own glow (embers, burning wood): common.glsl, emissiveMeshGlow
  color += emissiveMeshGlow(texelFetch(gbufOrm, fragCoord, 0), diff4.a, scene.GSunIntensity, scene.exposure);
#endif

#if defined(SURFEL_GI) && 1
  if(drawInt(fragCoord.xy-ivec2(100,100), int(surf.count))>0) {
    outColor = vec4(1);
    return;
    }
  if(drawInt(fragCoord.xy-ivec2(100,120), int(surf.added))>0) {
    outColor = vec4(1);
    return;
    }
#endif

#if defined(MATERIAL_MAPS)
  if((scene.viewFlags & VF_HAIR_DEBUG)!=0u && isGBufHair(diff4.a)) {
    const vec4 ormH = texelFetch(gbufOrm, fragCoord, 0);
    if(ormH.a>0.5)
      color = hairDebugColor(decodeHairDir(norm, ormH.b)) * 0.5; // the direction of the strand, root to tip
    }
#endif
  outColor = vec4(color, 1);
  // outColor = vec4(vec3(ao), 0);
  // outColor = vec4(linear, 0);
  // outColor = vec4(srgbEncode(linear), 0);
  }
