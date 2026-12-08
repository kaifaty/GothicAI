#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "grass/grass_common.glsl"
#if defined(GRASS_PLAIN)
// Pure opaque plain grass blades: zero discard enables hardware Early-Z / Hi-Z rejection on front-to-back draws.
layout(early_fragment_tests) in;
#else
#define GRASS_EAR_PIXEL 1
#define GRASS_FLORA_PIXEL 1
#include "grass/grass_ear.glsl"
#include "grass/grass_flora.glsl"
#endif

// A blade's pixel in the G-buffer (reports/engine/2026-11-14-grass-system): GBufGrassBits (GBufFoliageBit plus
// GBufWindowBit, common.glsl — translucency in the channel of metal, and distinct from opaque `foliage`), an own
// material by its mark. Needs the material maps' attachment: without it there is no grass.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
#if defined(GRASS_PLAIN)
layout(binding = 9)  uniform sampler2D bladeAlbedo;
layout(binding = 10) uniform sampler2D bladeNormal;
layout(binding = 11) uniform sampler2D bladeOrm;
#else
layout(binding = 9)  uniform sampler2D floraAlbedo;
layout(binding = 10) uniform sampler2D floraNormal;
layout(binding = 11) uniform sampler2D floraOrm;
#endif

layout(location = 0) in vec4 inColor;     // the painted ground under the root; w: 1 on a ground with its own layers,
                                          // 2 a stalk with an ear
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inShade;     // the share of the blade's length, of the sun through, the dryness, the sheen
layout(location = 3) in vec3 inPrevStatic;
layout(location = 4) in vec3 inPrevDelta;
layout(location = 5) in vec3 inRoot;      // on a ground with its own layers: the sward under the root
#if defined(GRASS_PLAIN)
layout(location = 6) in vec4  inBlade;    // x: side*uvW (projective), y: t along blade, z: uvW, w: stripIdx+1 (0=procedural)
#else
layout(location = 6) in vec4  inEar;      // ear/procedural flora, or 3D flora atlas (x=U, y=V, z=2.0, w=species)
#endif
layout(location = 7) in vec4  inEnv;      // EnvField: r=fireHeat, g=burn, b=frost, a=updraft
layout(location = 8) in vec3  inTangent;  // analytical width tangent for noise-free tangent-space normal map

layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 4) out uint outHistoryOwner;
#endif

void main() {
  // Darker at the root, lighter and greener or more like straw at the tip. Counted here, not per vertex: a blade
  // of one link far away has the tone of a blade of four
  const uint  partsOff = grassPartsOff(scene.grassRing.w);
  const float t        = clamp(inShade.x, 0.0, 1.0);
  vec3  color;
  vec3  N       = normalize(inNormal);
  float ao;
  float through = inShade.y;
  float rough   = GrassRoughness;
  float ormA    = 1.0;

#if defined(GRASS_PLAIN)
  const float tone = grassTone(t);
  const vec3  tip  = (partsOff & GrassPartTip)!=0u ? vec3(1.0) : mix(GrassTipGreen, GrassTipStraw, inShade.z);
  const float root = (partsOff & GrassPartRoot)!=0u ? 1.0 : GrassRootShade;
  color = inColor.a>0.5 ? mix(inRoot*root, inColor.rgb*tip, tone) : inColor.rgb*mix(vec3(root), tip, tone);
  ao    = (partsOff & GrassPartRootAo)!=0u ? 1.0 : mix(GrassRootAo, 1.0, tone);

  const float inSide = clamp(inBlade.x / max(inBlade.z, 1e-4), -0.5, 0.5);
  if(inBlade.w > 0.5) {
    // PBR botanical grass blade atlas (1024x1024, 4 strips) with projective trapezoid UV (zero diagonal quad shear):
    // neutral-mean albedo modulation, tangent-space vascular normal relief, cuticle roughness, micro-AO & dry tips.
    const float stripIdx = floor(inBlade.w - 0.5);
    const vec2  uvB      = vec2((stripIdx + mix(0.10, 0.90, inSide + 0.5)) * 0.25, inBlade.y);
    const vec4  texA = texture(bladeAlbedo, uvB);
    const vec3  texN = texture(bladeNormal, uvB).xyz * 2.0 - 1.0;
    const vec4  texO = texture(bladeOrm,    uvB);
    // Analytical tangent frame along blade width (T) and blade length (B) — zero dFdx/dFdy quad-block noise
    vec3 T = inTangent - N * dot(inTangent, N);
    const float tLen = length(T);
    if(tLen > 1e-3 && (partsOff & GrassPartNormal)==0u) {
      T /= tLen;
      const vec3  B    = cross(N, T);
      const float nStr = 0.95 * mix(0.42, 1.0, t);
      N = normalize(N + (T * texN.x + B * texN.y) * nStr);
      }
    color *= texA.rgb * 2.0;
    const float dryMix = clamp(texO.a * (0.28 + 0.52 * inShade.z), 0.0, 0.78);
    const vec3  dryCol = vec3(dot(color, vec3(0.30, 0.59, 0.11))) * vec3(1.04, 0.86, 0.42);
    color   = min(mix(color, dryCol, dryMix) * (1.0 + inShade.w * t), vec3(1.0));
    ao     *= mix(1.0, texO.r, (partsOff & GrassPartRootAo)!=0u ? 0.0 : 1.0);
    // Soft botanical satin cuticle (0.48..0.94): catches subtle warm sun sheen without turning silvery-white from sky reflection!
    rough   = clamp(mix(0.80, texO.g, mix(0.35, 1.0, smoothstep(0.05, 0.55, t))), 0.48, 0.94);
    through = clamp(inShade.y * mix(0.55, 1.32, texO.b) * (1.0 - 0.50 * dryMix), 0.0, 1.0);
    } else {
    // Fallback procedural shading when OPENGOTHIC_GRASS_BLADE_TEX=0
    const float uAcross      = clamp(abs(inSide) * 2.0, 0.0, 1.0);
    const float detailW      = 1.0 - smoothstep(0.08, 0.36, fwidth(inSide));
    const float midribCrease = exp(-uAcross * uAcross * 18.0);
    const float veins        = sin(inSide * 37.69911) * 0.5 + 0.5;
    const float mottle       = sin(t * 13.0 + inShade.z * 23.0) * 0.5 + 0.5;
    const float acrossShade  = 1.0 + detailW * (0.08 * (veins - 0.5) - 0.11 * midribCrease
                                              + 0.06 * smoothstep(0.60, 1.0, uAcross) + 0.05 * (mottle - 0.5));
    const float dryTip       = smoothstep(0.76, 1.0, t) * (0.16 + 0.52 * inShade.z) * detailW;
    const vec3  parchedCol   = vec3(dot(color, vec3(0.30, 0.59, 0.11))) * vec3(1.22, 1.04, 0.64);
    color   = mix(color, parchedCol, dryTip);
    color   = min(color*(acrossShade*(1.0 + inShade.w*t)), vec3(1.0));
    rough   = mix(0.80, GrassRoughness - 0.12 * (1.0 - midribCrease), tone);
    rough   = clamp(rough + detailW * (0.07 * (1.0 - veins) + 0.16 * dryTip), 0.44, 0.92);
    through = clamp(inShade.y * mix(0.82, 1.18, smoothstep(0.15, 0.95, uAcross)) * (1.0 - 0.45 * dryTip), 0.0, 1.0);
    }
#else
  const bool  isEar    = inColor.a > 1.5 && inColor.a < 2.5;
  const bool  isFlora  = inColor.a > 2.5;
  float earShade = 1.0;

  if(isFlora) {
    if(inColor.a < 3.5 && inEar.z > 1.5) {
      // 3D curved bouquet mapped to Blender Cycles-baked 2048x2048 PBR meadow flora atlas (slight negative LOD bias keeps petals crisp)
      const vec4 texA = texture(floraAlbedo, inEar.xy, -0.35);
      if(texA.a < 0.5)
        discard;
      const vec3 texN = texture(floraNormal, inEar.xy, -0.35).xyz * 2.0 - 1.0;
      const vec4 texO = texture(floraOrm,    inEar.xy, -0.35);

      // Reconstruct analytical card tangent frame (T = width right, B = stem up, N = camera-facing card normal)
      vec3 T = inTangent - N * dot(inTangent, N);
      const float tLen = length(T);
      if(tLen > 1e-3 && (partsOff & GrassPartNormal)==0u) {
        T /= tLen;
        vec3 B = cross(N, T);
        if(B.y < 0.0)
          B = -B;
        N = normalize(T * texN.x + B * texN.y + N * max(texN.z, 0.25));
        N = normalize(N + vec3(0.0, 0.22, 0.0));
        }

      // Harmonize green foliage & stems gently with local ground luminance/tone while keeping blossoms true to species
      const float isGreenFoliage = smoothstep(0.01, 0.07, texA.g - max(texA.r, texA.b));
      const float gLuma  = max(dot(inColor.rgb, vec3(0.30, 0.59, 0.11)), 0.04);
      const float harmK  = clamp(gLuma / 0.14, 0.55, 1.35);
      const vec3  folCol = mix(texA.rgb * harmK, texA.rgb * (0.55 + 0.45 * (inColor.rgb / max(gLuma, 0.06)) * harmK), 0.42);
      const float rootK  = (partsOff & GrassPartRoot)!=0u ? 1.0 : mix(0.46, 1.0, smoothstep(0.0, 0.26, t));
      color   = min(mix(texA.rgb, folCol, isGreenFoliage) * rootK * (1.0 + inShade.w * t), vec3(1.0));
      rough   = clamp(texO.g, 0.22, 0.94);
      through = clamp(texO.b, 0.10, 0.92);
      ao      = (partsOff & GrassPartRootAo)!=0u ? 1.0 : mix(GrassRootAo, 1.0, grassTone(t)) * texO.r;
      } else {
      bool kept = false;
      if(inColor.a < 3.5)
        kept = grassFlowerCard(inEar, inColor.rgb, color, rough, through);
      else if(inColor.a < 4.5)
        kept = grassFernCard(inEar, inColor.rgb, color, rough, through);
      else
        kept = grassCattailCard(inEar, inColor.rgb, color, rough, through);
      if(!kept)
        discard;
      const float tone = grassTone(t);
      color = min(color * (1.0 + inShade.w * t), vec3(1.0));
      ao    = (partsOff & GrassPartRootAo)!=0u ? 1.0 : mix(GrassRootAo, 1.0, tone);
      }
    } else {
    // seen close an ear is its grains and awns, the rest of its card is empty
    if(isEar && !grassEarCard(inEar, inShade.z, earShade))
      discard;
    // a stand of stalks is deep: the light reaches the ears, the stalks under them stand in each other's shade
    const float tone     = isEar ? pow(t, GrassEarDepth) : grassTone(t);
    const vec3  tip      = (partsOff & GrassPartTip)!=0u ? vec3(1.0) :
                           (isEar ? grassEarTip(t, inShade.z) : mix(GrassTipGreen, GrassTipStraw, inShade.z));
    const float root     = (partsOff & GrassPartRoot)!=0u ? 1.0 : GrassRootShade;
    // on a ground with its own layers the root is of the sward the blade stands in, so the blade grows out of its
    // ground; the tip is what it is on a painted ground: green or straw by the blade, over the painted colours
    color   = inColor.a>0.5 ? mix(inRoot*root, inColor.rgb*tip, tone) : inColor.rgb*mix(vec3(root), tip, tone);
    color   = min(color*(earShade*(1.0 + inShade.w*t)), vec3(1.0));
    ao      = (partsOff & GrassPartRootAo)!=0u ? 1.0 : mix(GrassRootAo, 1.0, tone);
    }
#endif
  // Stage 3 EnvField response on grass blades: charred stubble + ember tips on fire, crisp white-blue frost on freeze
  if(inEnv.g > 0.01 || inEnv.r > 0.01) {
    color    = mix(color, vec3(0.04, 0.035, 0.03), clamp(inEnv.g * 0.92, 0.0, 0.92));
    through *= (1.0 - inEnv.g * 0.9);
    rough    = mix(rough, 0.95, inEnv.g);
    const float tipEmber = clamp(inEnv.r * smoothstep(0.35, 1.0, t), 0.0, 1.0);
    if(tipEmber > 0.08) {
      color = mix(color, emberColour(tipEmber), tipEmber * 0.75);
      ormA  = clamp(1.0 - EmissiveOrmCode * tipEmber, 0.51, 0.995);
      }
    }
  if(inEnv.b > 0.01) {
    const float frostTip = clamp(inEnv.b * (0.55 + 0.55 * t), 0.0, 1.0);
    color    = mix(color, vec3(0.78, 0.88, 0.98), frostTip * 0.82);
    rough    = mix(rough, 0.22, frostTip * 0.85);
    through *= (1.0 - frostTip * 0.65);
    }
  if((partsOff & GrassPartPaint)!=0u) {
    color   = vec3(1,0,0);
    ao      = 1.0;
    through = 0.0;
    }
  outDiffuse = vec4(color, float(GBufGrassBits)/255.0);
  outNormal  = (scene.viewFlags & VF_TREE_OCCLUSION_PROBE)!=0u ? 0u : encodeNormal(N);
  outOrm     = vec4(ao, rough, through, ormA);
#if defined(HISTORY_OWNER)
  outHistoryOwner = 0u;
#endif

  // as motionResidual of materials/main.frag
  outMotion = vec2(0);
  if(scene.motionVectors!=0u) {
    const float w0 = inPrevStatic.z;
    const float w1 = inPrevStatic.z + inPrevDelta.z;
    if(w0>0.0 && w1>0.0)
      outMotion = (inPrevDelta.xy*w0 - inPrevStatic.xy*inPrevDelta.z)/(w0*w1)*0.5;
    }
  }
