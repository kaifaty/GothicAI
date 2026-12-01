#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "common.glsl"
#include "decals/world_decal.glsl"

layout(binding = 0) uniform sampler2D  gbufDiffuse;
layout(binding = 1) uniform usampler2D gbufNormal;
layout(binding = 2) uniform sampler2D  gbufOrm;
layout(binding = 3) uniform sampler2D  zbuffer;
layout(binding = 4) uniform sampler2D  dbufColor;
layout(binding = 5) uniform sampler2D  dbufStain;
layout(binding = 6) uniform sampler2D  dbufOrm;
layout(binding = 7) uniform sampler2D  dbufNormal;

layout(push_constant, std140) uniform Push {
  uint flags;
  } push;

layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
layout(location = 2) out vec4 outOrm;

void main() {
  const ivec2 px     = ivec2(gl_FragCoord.xy);
  const vec4  diff   = texelFetch(gbufDiffuse, px, 0);
  const uint  nRaw   = texelFetch(gbufNormal,  px, 0).r;
  const bool  hasOrm = (push.flags & WorldDecalApplyFlagHasOrm) != 0u;
  const vec4  ormIn  = hasOrm ? texelFetch(gbufOrm, px, 0) : vec4(1.0, 1.0, 0.0, 0.0);

  // Exact bit-passthrough default for untouched or excluded pixels.
  outDiffuse = diff;
  outNormal  = nRaw;
  outOrm     = ormIn;

  const vec4 dCol   = texelFetch(dbufColor,  px, 0);
  const vec4 dStain = texelFetch(dbufStain,  px, 0);
  const vec4 dOrm   = texelFetch(dbufOrm,    px, 0);
  const vec4 dNorm  = texelFetch(dbufNormal, px, 0);
  if(dCol.a <= 0.001 && dStain.a <= 0.001 && dOrm.a <= 0.001 && dNorm.a <= 0.001)
    return;

  const float depth = texelFetch(zbuffer, px, 0).r;
  if(depth >= 0.999995)
    return;
  if(isWorldDecalExcluded(diff.a, hasOrm, ormIn.a))
    return;

  // 1. Albedo: cover OVER base, then multiplicative stain (exact zero-division Porter-Duff identity).
  const vec3 blended     = diff.rgb * (1.0 - dCol.a) + dCol.rgb;
  const vec3 stainFactor = vec3(1.0 - dStain.a) + dStain.rgb;
  outDiffuse = vec4(clamp(blended * stainFactor, vec3(0.0), vec3(1.0)), diff.a);

  // 2. ORM: blend AO/roughness/metallic and promote vanilla surfaces under decals to PBR (orm.a = 1.0).
  if(dOrm.a > 0.001) {
    const bool ownMat   = hasOrm && ormIn.a > 0.5;
    const vec3 baseOrm  = ownMat ? ormIn.rgb : vec3(1.0, 0.86, 0.0);
    const vec3 decOrm   = clamp(dOrm.rgb / dOrm.a, vec3(0.0, 0.02, 0.0), vec3(1.0));
    const vec3 finalOrm = mix(baseOrm, decOrm, clamp(dOrm.a, 0.0, 1.0));
    outOrm = vec4(finalOrm, 1.0);
    }

  // 3. Normal: blend world-space perturbed normal onto integer octahedron G-buffer normal.
  if(dNorm.a > 0.001) {
    const vec3 surfN = normalFetch(gbufNormal, px);
    vec3 decN = (dNorm.rgb / dNorm.a) * 2.0 - 1.0;
    const float len2 = dot(decN, decN);
    if(len2 > 1e-4) {
      decN *= inversesqrt(len2);
      outNormal = encodeNormal(normalize(mix(surfN, decN, clamp(dNorm.a, 0.0, 1.0))));
      }
    }
  }
