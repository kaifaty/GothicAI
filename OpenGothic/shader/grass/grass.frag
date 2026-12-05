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

layout(location = 0) in vec4 inColor;     // the painted ground under the root; w: 1 on a ground with its own layers,
                                          // 2 a stalk with an ear
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inShade;     // the share of the blade's length, of the sun through, the dryness, the sheen
layout(location = 3) in vec3 inPrevStatic;
layout(location = 4) in vec3 inPrevDelta;
layout(location = 5) in vec3 inRoot;      // on a ground with its own layers: the sward under the root
#if defined(GRASS_PLAIN)
layout(location = 6) in float inSide;     // -0.5..+0.5 across blade width for midrib & translucent edge shading
#else
layout(location = 6) in vec4 inEar;       // a stalk's ear seen close (grassEarCard)
#endif
layout(location = 7) in vec4 inEnv;       // EnvField: r=fireHeat, g=burn, b=frost, a=updraft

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
  float ao;
  float through = inShade.y;
  float rough   = GrassRoughness;
  float ormA    = 1.0;

#if defined(GRASS_PLAIN)
  const float tone        = grassTone(t);
  const vec3  tip         = (partsOff & GrassPartTip)!=0u ? vec3(1.0) : mix(GrassTipGreen, GrassTipStraw, inShade.z);
  const float root        = (partsOff & GrassPartRoot)!=0u ? 1.0 : GrassRootShade;
  const float midrib      = clamp(1.0 - abs(inSide) * 2.0, 0.0, 1.0);
  // Subtle botanical central midrib highlight and slightly darker blade margins (area-mean ~0.998 -> zero far shift)
  const float acrossShade = mix(0.90, 1.07, smoothstep(0.0, 0.85, midrib));
  color   = inColor.a>0.5 ? mix(inRoot*root, inColor.rgb*tip, tone) : inColor.rgb*mix(vec3(root), tip, tone);
  color   = min(color*(acrossShade*(1.0 + inShade.w*t)), vec3(1.0));
  ao      = (partsOff & GrassPartRootAo)!=0u ? 1.0 : mix(GrassRootAo, 1.0, tone);
  rough   = mix(0.78, GrassRoughness - 0.10 * midrib, tone);
  through = clamp(inShade.y * mix(1.12, 0.90, midrib * 0.7), 0.0, 1.0);
#else
  const bool  isEar    = inColor.a > 1.5 && inColor.a < 2.5;
  const bool  isFlora  = inColor.a > 2.5;
  float earShade = 1.0;

  if(isFlora) {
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
  outNormal  = (scene.viewFlags & VF_TREE_OCCLUSION_PROBE)!=0u ? 0u : encodeNormal(normalize(inNormal));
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
