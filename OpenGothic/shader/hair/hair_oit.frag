#version 460
#extension GL_ARB_separate_shader_objects       : enable
#extension GL_GOOGLE_include_directive          : enable
#extension GL_EXT_samplerless_texture_functions : enable
#if defined(VIRTUAL_SHADOW)
#extension GL_EXT_control_flow_attributes       : enable
#endif

#include "scene.glsl"
#include "common.glsl"
#include "lighting/tonemapping.glsl"
#include "lighting/material_brdf.glsl"
#include "lighting/hair_brdf.glsl"
#include "lighting/shadow_sampling.glsl"
#include "hair/hair_common.glsl"
#if defined(VIRTUAL_SHADOW)
#include "virtual_shadow/vsm_sun_shadow.glsl"
#endif

// Forward Log-Transmittance WBOIT fragment shader for GRM2 strand hair.
// Zero hashed-alpha discard: every sub-pixel fiber blends smoothly with continuous cylindrical alpha coverage,
// eliminating salt-and-pepper pixel dots on ponytails, hairlines, and beards across both Apple Metal and Vulkan.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 3, std430) readonly buffer HairInstances {
  HairInstanceGpu inst[];
  };
layout(binding = 4) uniform sampler2D rampTex;
layout(binding = 9) uniform texture2D  irradiance;
layout(binding = 10) uniform sampler2D skyViewLut;
layout(binding = 11) uniform sampler2D textureSm0;
layout(binding = 12) uniform sampler2D textureSm1;
#if defined(VIRTUAL_SHADOW)
layout(binding = 13) uniform utexture3D vsmPageTbl;
layout(binding = 14) uniform texture2D  vsmPageAtlas;
#endif
layout(binding = 15) uniform texture2D  hairDepth;

layout(location = 0) in vec3      inNormal;
layout(location = 1) in vec3      inTangent;
layout(location = 2) in vec4      inStrand;     // x: tint (0..255), y: cover (0..1), z: vis (0..1), w: raw randId
layout(location = 3) in vec4      inParams;     // x: roughness, y: wetness, z: debugMode, w: stride
layout(location = 4) in vec4      inWorldRelZ;  // xyz: worldPos (cm), w: relDistM (distM - headDistM)
layout(location = 5) flat in uint inInstId;
layout(location = 6) in vec4      inAa;         // x: filtered randId, y: attachMode, z: cross (-1..1), w: tipWeight

// Both attachments use identical additive BlendMode::One / BlendMode::One (no per-attachment blend needed):
//   outAccum = vec4(hdr * alpha, alpha) * w(relZ)
//   outTau   = -log(1 - alpha)  =>  exp(-sum(outTau)) == prod(1 - alpha_i) exactly!
layout(location = 0) out vec4 outAccum;
layout(location = 1) out vec2 outTau;

vec3 skyIrradiance(vec3 n) {
  const ivec3 d = ivec3(n.x >= 0.0 ? 1 : 0, n.y >= 0.0 ? 1 : 0, n.z >= 0.0 ? 1 : 0);
  const vec3  s = n * n;
  vec3 ret = vec3(0.0);
  ret += texelFetch(irradiance, ivec2(0, d.x), 0).rgb * s.x;
  ret += texelFetch(irradiance, ivec2(1, d.y), 0).rgb * s.y;
  ret += texelFetch(irradiance, ivec2(2, d.z), 0).rgb * s.z;
  return ret;
  }

float sampleSunShadow(vec3 wPos, vec3 n) {
#if defined(VIRTUAL_SHADOW)
  if(textureSize(vsmPageTbl, 0).z == VSM_PAGE_MIPS) {
    const vec3 dpdx   = dFdx(wPos);
    const vec3 dpdy   = dFdy(wPos);
    const mat4 m      = scene.viewVirtualShadow;
    const vec4 sh0    = m * vec4(wPos, 1.0);
    const vec4 sh1    = m * vec4(wPos + dpdx, 1.0);
    const vec4 sh2    = m * vec4(wPos + dpdy, 1.0);
    vec3       planeN = cross(dpdx, dpdy);
    planeN = dot(planeN, planeN) > 1e-12 ? normalize(planeN) : n;
    if(dot(planeN, n) < 0.0)
      planeN = -planeN;
    return vsmSunShadow(sh0.xyz / sh0.w, sh1.xy / sh1.w, sh2.xy / sh2.w, m, planeN, 0.25,
                        scene.vsmPageOrigin, vsmPageTbl, vsmPageAtlas,
                        (scene.viewFlags2 & VF2_VSM_SUN_EARLY_OUT) != 0u);
    }
#endif
  return calcShadow(vec4(wPos, 1.0), 0, scene, textureSm0, textureSm1);
  }

void main() {
  const float c2      = clamp(inAa.z * inAa.z, 0.0, 1.0);
  // Smooth analytical cylindrical cross-section coverage (zero binary discard stipple).
  const float cylProf = sqrt(max(1.0 - 0.85 * c2, 0.0));
  const float alpha   = clamp(inStrand.y * cylProf, 0.0, 0.96);
  if(alpha < 1e-4)
    discard;

  const float kindF = floor(inParams.w / 16.0);
  const bool  isFacial  = (kindF >= 2.5);
  const bool  isStubble = (kindF >= 3.5);
  const float uRamp = (clamp(inStrand.x, 0.0, 255.0) + 0.5) / 256.0;
  vec3 color = textureLod(rampTex, vec2(uRamp, 0.5), 0.0).rgb;
  // Subtle root melanin depth: crown scalp roots darken gently, and facial hair roots retain natural pore depth
  // while hair_strand.vert's rootAlpha softly feathers opacity out of skin.
  if(!isFacial)
    color *= mix(0.84, 1.0, smoothstep(0.0, 0.12, inAa.w));
  else
    color *= mix(0.88, 1.0, smoothstep(0.0, 0.25, inAa.w));

  const float wetness = clamp(inParams.y, 0.0, 1.0);
  if(wetness > 0.001)
    color = clamp(pow(max(color, vec3(1e-4)), vec3(1.0 + 0.30 * wetness)) * (1.0 - 0.25 * wetness), 0.0, 1.0);

  const vec3  n         = normalize(inNormal);
  const vec3  tRaw      = inTangent - n * dot(n, inTangent);
  const float tLen2     = dot(tRaw, tRaw);
  const vec3  strandDir = tLen2 > 1e-12 ? (tRaw * inversesqrt(tLen2)) : normalize(inTangent);
  const vec3  wPos      = inWorldRelZ.xyz;
  const vec3  view      = normalize(scene.camPos - wPos);
  const float reach     = clamp(inStrand.z, 0.0, 1.0);
  const float effR      = clamp(inParams.x, 0.20, 0.72);
  const float effRandId = clamp(inAa.x, 0.0, 1.0);
  const vec3  linear    = srgbDecode(color);

  vec3 hdr = vec3(0.0);
  const int dbg = int(inParams.z + 0.5);
  if((scene.viewFlags & VF_HAIR_DEBUG) != 0u) {
    hdr = hairDebugColor(strandDir) * 0.5;
    } else if(dbg == 2) {
    const float m = inAa.y;
    hdr = srgbDecode((m < 0.5) ? vec3(0.20, 0.45, 0.95) : ((m < 1.5) ? vec3(0.20, 0.85, 0.30) : vec3(0.95, 0.55, 0.15))) * scene.exposure;
    } else if(dbg == 3) {
    const float s = mod(inParams.w, 16.0);
    hdr = srgbDecode((s < 1.5) ? vec3(0.15, 0.85, 0.25) : ((s < 3.0) ? vec3(0.95, 0.80, 0.15) : vec3(0.95, 0.20, 0.15))) * scene.exposure;
    } else if(dbg == 4) {
    hdr = srgbDecode(mix(vec3(0.10, 0.15, 0.35), vec3(0.25, 0.90, 1.00), wetness)) * scene.exposure;
    } else {
    // 1. Direct sun (Marschner/Karis + Dual Scattering + VSM/cascade shadow)
    const float fLuma      = dot(linear, vec3(0.2126, 0.7152, 0.0722));
    // Dark facial stubble (fLuma < 0.14) attenuates direct diffuse wash to stay rich dark brown on sunlit skin;
    // melanin-free silver/white facial hair (fLuma > 0.45) keeps full white-silver albedo matching sunlit scalp!
    const float lightMask  = smoothstep(0.14, 0.55, fLuma);
    const float facialMul  = mix(0.50, 0.96, lightMask);
    vec3 direct = vec3(0.0);
    if(scene.sunDir.y > 0.0) {
      const float noL    = dot(scene.sunDir, n);
      const float sh     = sampleSunShadow(wPos, n);
      const float shell  = hairShell(noL);
      if(sh * shell > 1e-4) {
        const float bl = hairBacklit(noL);
        if(isFacial) {
          const float faceSun = mix(mix(0.28, 0.55, lightMask), 1.0, clamp(noL, 0.0, 1.0)) * shell;
          direct = hairBrdf(linear * facialMul, strandDir, view, scene.sunDir, effRandId, bl, effR, reach) * (scene.sunColor * (sh * faceSun));
          } else {
          direct = hairBrdf(linear, strandDir, view, scene.sunDir, effRandId, bl, effR, reach) * (scene.sunColor * (sh * shell));
          }
        }
      }

    // 2. Ambient sky + chromatic Dual Scattering + dry keratin / wet water-film sky sheen
    const vec3  sky      = skyIrradiance(n);
    const vec3  ms       = isFacial ? mix(vec3(1.0), hairMultiScatterTint(linear, reach), 0.22)
                                    : hairMultiScatterTint(linear, reach);
    const float skyMul   = isFacial ? mix(0.80, 0.92, lightMask) : 0.92;
    vec3        ambient  = linear * (scene.ambient + sky * skyMul + (n.y * 0.25 + 0.75) * NightAmbient * Fd_Lambert) * ms;
    const float wetH     = hairWetHint(effR);
    const float rOcc     = mix(0.16, 1.0, reach * reach);
    const float noV      = max(dot(n, view), 0.0);
    const vec3  refl     = reflect(-view, n);
    const float dryR     = clamp(effR * 1.15, 0.36, 0.72);
    const float envR     = mix(dryR, effR, wetH);
    const vec3  sharpSky = textureSkyLUT(skyViewLut, vec3(0.0, RPlanet, 0.0), refl, scene.sunDir) * scene.GSunIntensity;
    const vec3  envCol   = mix(sharpSky, sky, envR * envR);
    const float envGain  = mix(0.28 * rOcc, 0.65 * hairShade(reach), wetH) * (isFacial ? mix(0.20, 0.55, lightMask) : 1.0);
    ambient += envCol * materialEnvBrdf(vec3(mix(0.044, 0.032, wetH)), envR, noV) * envGain;

    hdr = (direct + ambient) * scene.exposure;

    // 3. Up to 4 nearest local point lights (torches, campfires, spells) — exact inverse-square + knee formula
    //    matching lighting/light.frag (lines 547-593, 704-707) so indoor torchlit hair & beard match face skin!
    const HairInstanceGpu hi   = inst[inInstId];
    const uint            lCnt = min(uint(hi.params.w + 0.5), 4u);
    const float           pExp = max(1.0, scene.exposure) * 0.25;
    const vec3            pAlb = isFacial ? (linear * facialMul) : linear;
    for(uint li = 0u; li < lCnt; ++li) {
      const vec4  lp  = hi.lightPosR[li];
      const vec3  toL = lp.xyz - wPos;
      const float d2  = dot(toL, toL);
      const float r2  = lp.w * lp.w;
      if(d2 >= r2 || lp.w <= 0.0)
        continue;
      const float d            = sqrt(max(d2, 1.0));
      const vec3  ldir         = toL / d;
      const float factor       = d2 / r2;
      const float smoothFactor = max(1.0 - factor * factor, 0.0);
      const float noL          = dot(ldir, n);
      const float shell        = hairShell(noL);
      float       light        = (shell / max(factor, 0.005)) * (smoothFactor * smoothFactor);
      if(scene.lampNearKnee > 0.0) {
        const float limit = scene.lampNearKnee;
        const float knee  = 0.4 * limit;
        if(light > knee)
          light = knee + (limit - knee) * (1.0 - exp(-(light - knee) / (limit - knee)));
        }
      const float bl = hairBacklit(noL);
      hdr += hairBrdf(pAlb, strandDir, view, ldir, effRandId, bl, effR, reach) * (hi.lightCol[li].rgb * (light * pExp));
      }
    }

  // Keep crown hair solid without forming a harsh opaque hairline wall; feather hairline baby hairs (kind==2)
  // and facial hair (beard/brows/stubble, kind>=3) softly out of skin!
  const bool  isBaby   = (kindF >= 1.5 && kindF < 2.5);
  const float tauScale = (kindF < 1.5) ? mix(1.32, 1.15, smoothstep(0.0, 0.25, inAa.w))
                                       : (isBaby ? 0.96 : (isStubble ? 0.72 : 0.92));
  // Front-depth-anchored exponential WBOIT weight: dzCm is measured from the pixel's frontmost hair core,
  // keeping w strictly in (0, 1] (zero FP16 overflow) while suppressing deep interior/back-of-head strands
  // by 37x within 2 cm — eliminating the opaque skull-silhouette jump across every camera angle.
  const float zMin     = texelFetch(hairDepth, ivec2(gl_FragCoord.xy), 0).r;
  const float curCm    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float minCm    = (zMin < 0.99999) ? linearDepth(zMin, scene.clipInfo) : curCm;
  const float dzCm     = max(curCm - minCm, 0.0);
  const float w        = alpha * exp(-dzCm * 1.8);
  const float speedPx  = clamp(inWorldRelZ.w, 0.0, 32.0);
  outAccum = vec4(hdr * alpha, alpha) * w;
  outTau   = vec2(-log(max(1.0 - alpha, 1e-4)) * tauScale, w * alpha * speedPx);
  }
