#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "hair/hair_common.glsl"

// G-buffer pixel shader for GRM2 vertex-pulling strands (Phase H0).
// Writes standard GBufHairBit so direct_light, light, ambient_light, skin SSS and wet_surface integrate cleanly.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 4) uniform sampler2D rampTex;

layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec3 inTangent;
layout(location = 2) in vec4 inStrand;     // x: tint (0..255), y: cover (0..1), z: vis (0..1), w: raw randId (0..1)
layout(location = 3) in vec4 inParams;     // x: roughness, y: wetness, z: debugMode, w: stride
layout(location = 4) in vec3 inPrevStatic;
layout(location = 5) in vec3 inPrevDelta;
layout(location = 6) in vec4 inAa;         // x: filtered randId, y: attachMode (0|1|2), z: cross (-1..1), w: tipWeight (0..1)

layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 4) out uint outHistoryOwner;
#endif

void main() {
  const float c2       = clamp(inAa.z * inAa.z, 0.0, 1.0);
  // Cylindrical fiber cross-section coverage: full opacity at core, feathery soft edges under TAA.
  const float cylProf  = sqrt(max(1.0 - 0.80 * c2, 0.0));
  const float cover    = inStrand.y * cylProf;
  const float randId   = inStrand.w;

  // Phase H3 anti-braid hashed alpha: shift the 2D IGN coordinates per strand (not just scalar phase)
  // to break diagonal herringbone beating against parallel 1-px ribbons at 2..4 m, plus golden-ratio TAA step.
  const vec2  ignShift  = vec2(fract(randId * 13.731), fract(randId * 29.417)) * 64.0;
  const float taaStep   = ((scene.viewFlags & VF_TAA) != 0u) ? (float(scene.taaFrame % 64u) * 0.61803399) : 0.0;
  const float threshold = max(fract(interleavedGradientNoise(gl_FragCoord.xy + ignShift) + taaStep), 0.5 / 255.0);
  if(cover <= threshold)
    discard;

  const float uRamp = (clamp(inStrand.x, 0.0, 255.0) + 0.5) / 256.0;
  vec3 color = textureLod(rampTex, vec2(uRamp, 0.5), 0.0).rgb;

  // Subtle natural root-to-tip melanin/scalp grounding so hairline blends organically into forehead skin.
  color *= mix(0.78, 1.0, smoothstep(0.0, 0.22, inAa.w));

  // Wet hair darkening in sRGB G-buffer encoding (matches wetPorousAlbedo curve).
  const float wetness = clamp(inParams.y, 0.0, 1.0);
  if(wetness > 0.001)
    color = clamp(pow(max(color, vec3(1e-4)), vec3(1.0 + 0.30 * wetness)) * (1.0 - 0.25 * wetness), 0.0, 1.0);

  const vec3 n = normalize(inNormal);
  outNormal    = encodeNormal(n);
  const vec3 nq = decodeNormal(outNormal);

  vec3 dir = inTangent - nq * dot(nq, inTangent);
  const float dirLen2 = dot(dir, dir);
  const float angle   = dirLen2 > 1e-12 ? encodeHairAngle(nq, dir * inversesqrt(dirLen2)) : 0.0;

  // Debug modes (OPENGOTHIC_HAIR_DEBUG):
  //   2 = zones (Rigid blue, SkinAttached green, GuideSimulated orange)
  //   3 = 2D-LOD stride (green=1, yellow=2, red=4)
  //   4 = wetness heat-map (dry navy -> damp teal -> soaked cyan-white)
  const int dbg = int(inParams.z + 0.5);
  if(dbg == 2) {
    const float m = inAa.y;
    color = (m < 0.5) ? vec3(0.20, 0.45, 0.95) : ((m < 1.5) ? vec3(0.20, 0.85, 0.30) : vec3(0.95, 0.55, 0.15));
    } else if(dbg == 3) {
    const float s = inParams.w;
    color = (s < 1.5) ? vec3(0.15, 0.85, 0.25) : ((s < 3.0) ? vec3(0.95, 0.80, 0.15) : vec3(0.95, 0.20, 0.15));
    } else if(dbg == 4) {
    color = mix(vec3(0.10, 0.15, 0.35), vec3(0.25, 0.90, 1.00), wetness);
    }

  outDiffuse = vec4(color, float(GBufHairBit) / 255.0);
  outOrm     = vec4(clamp(inStrand.z, 0.0, 1.0),
                    clamp(inAa.x, 0.0, 1.0),
                    angle,
                    hairEncodeOrmAlpha(inParams.x));
#if defined(HISTORY_OWNER)
  outHistoryOwner = 0u;
#endif

  outMotion = vec2(0.0);
  if(scene.motionVectors != 0u) {
    const float w0 = inPrevStatic.z;
    const float w1 = inPrevStatic.z + inPrevDelta.z;
    if(w0 > 0.0 && w1 > 0.0)
      outMotion = (inPrevDelta.xy * w0 - inPrevStatic.xy * inPrevDelta.z) / (w0 * w1) * 0.5;
    }
  }
