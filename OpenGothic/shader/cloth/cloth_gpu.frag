#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "common/env_field.glsl"

// G-buffer pixel shader for ClothGpu (supports all 4 G-buffer attachment layouts: MATERIAL_MAPS x HISTORY_OWNER).
// Procedural woven cloth micro-texture, woven trim border, two-sided normal flip, grazing fabric sheen & exact motion vectors.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 3) uniform sampler2D envFieldMap;

layout(location = 0) in vec3      inNormal;
layout(location = 1) in vec2      inUv;
layout(location = 2) in vec4      inColorMain;
layout(location = 3) in vec4      inColorTrim;
layout(location = 4) in vec3      inPrevStatic;
layout(location = 5) in vec3      inPrevDelta;
layout(location = 6) in vec3      inWorldPos;
layout(location = 7) in flat vec2 inSeedFrost;

layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
#if defined(MATERIAL_MAPS)
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 4) out uint outHistoryOwner;
#endif
#else
layout(location = 2) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 3) out uint outHistoryOwner;
#endif
#endif

void main() {
  // Subtle procedural woven linen/wool texture (warp & weft threads)
  const vec2  weaveUv = inUv * vec2(44.0, 64.0) + inSeedFrost.x * 13.0;
  const float warp    = sin(weaveUv.x * 6.2831853);
  const float weft    = sin(weaveUv.y * 6.2831853);
  const float weave   = 0.95 + 0.05 * (warp * weft);

  // Decorative woven border / hem along side and bottom edges
  const float edgeSide = min(inUv.x, 1.0 - inUv.x);
  const float edgeBot  = 1.0 - inUv.y;
  const float trimBand = max(smoothstep(0.085, 0.055, edgeSide) * smoothstep(0.015, 0.032, edgeSide),
                             smoothstep(0.095, 0.065, edgeBot)  * smoothstep(0.018, 0.035, edgeBot));
  // Subtle organic cloth weathering / fold darkening toward hem
  const float hemWear  = mix(1.0, 0.80, smoothstep(0.65, 1.0, inUv.y));

  vec3 albedo = mix(inColorMain.rgb, inColorTrim.rgb, trimBand * 0.85) * weave * hemWear;

  // Stage 3 ElementalField / EnvField live response on cloth (frost crust + scorched hem + ember edge)
  const vec4  env   = sampleEnvFieldLod(envFieldMap, scene.envField, inWorldPos.xz);
  const float frost = max(clamp(inSeedFrost.y, 0.0, 1.0), env.b);
  const float burn  = max(clamp(inColorTrim.a, 0.0, 1.0), env.g * smoothstep(0.25, 1.0, inUv.y));
  if(burn > 0.005)
    albedo = mix(albedo, vec3(0.05, 0.04, 0.035), burn * 0.85);
  if(frost > 0.001)
    albedo = mix(albedo, vec3(0.76, 0.86, 0.95), frost * 0.72);

  // Two-sided normal flip toward camera (invariant across Vulkan/Metal viewport Y-flip and mirrored anchors)
  const vec3 vDir = normalize(scene.camPos - inWorldPos);
  vec3       n    = normalize(inNormal);
  if(dot(n, vDir) < 0.0)
    n = -n;

  // Subtle fabric grazing sheen (micro-fiber velvet/wool rim)
  const float ndv   = clamp(dot(n, vDir), 0.0, 1.0);
  const float sheen = pow(1.0 - ndv, 3.0) * 0.14;
  albedo = min(albedo + vec3(sheen) * (0.4 + 0.6 * albedo), vec3(1.0));

  outDiffuse = vec4(albedo, 0.0);
  outNormal  = encodeNormal(n);
#if defined(MATERIAL_MAPS)
  const float rough = clamp(mix(inColorMain.a, 0.35, frost * 0.6) - trimBand * 0.08, 0.15, 0.98);
  const float ao    = mix(0.86, 1.0, smoothstep(0.0, 0.18, inUv.y)) * (0.94 + 0.06 * weave);
  outOrm = vec4(ao, rough, 0.0, 1.0);
#endif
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
