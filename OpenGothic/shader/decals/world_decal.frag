#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "decals/world_decal.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer Decals {
  WorldDecalGpu decals[];
  };
layout(binding = 2) uniform sampler2D  gbufDiffuse;
layout(binding = 3) uniform usampler2D gbufNormal;
layout(binding = 4) uniform sampler2D  zbuffer;
layout(binding = 5) uniform sampler2D  decalAlbedo;
layout(binding = 6) uniform sampler2D  decalNormal;
layout(binding = 7) uniform sampler2D  decalOrm;

layout(push_constant, std140) uniform Push {
  vec3 originLwc;
  uint baseIndex;
  } push;

layout(location = 0) flat in uint inDecalIdx;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outStain;
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec4 outNormal;

vec3 decodeTangentNormal(const vec4 sampleN, const bool isDxt5nm) {
  vec2 xy;
  if(isDxt5nm)
    xy = vec2(sampleN.a, sampleN.g) * 2.0 - 1.0;
  else
    xy = sampleN.rg * 2.0 - 1.0;
  const float z = sqrt(max(1.0 - dot(xy, xy), 0.0001));
  return vec3(xy, z);
  }

void main() {
  const ivec2 px    = ivec2(gl_FragCoord.xy);
  const float depth = texelFetch(zbuffer, px, 0).r;
  if(depth >= 0.999995)
    discard;

  const float hint = texelFetch(gbufDiffuse, px, 0).a;
  if(isWorldDecalExcluded(hint, false, 0.0))
    discard;

  const WorldDecalGpu d = decals[inDecalIdx];
  const vec2 res = vec2(textureSize(zbuffer, 0));
  const vec2 ndc = (gl_FragCoord.xy / res) * 2.0 - 1.0;
  vec4 wPos = scene.viewProjectLwcInv * vec4(ndc, depth, 1.0);
  wPos.xyz /= wPos.w;

  const vec3 rel = wPos.xyz - (d.centerFade.xyz - push.originLwc);
  const vec3 u   = d.axisU.xyz;
  const vec3 v   = d.axisV.xyz;
  const vec3 w   = d.axisW.xyz;
  const vec3 l   = vec3(dot(rel, u) / max(dot(u, u), 1e-4),
                        dot(rel, v) / max(dot(v, v), 1e-4),
                        dot(rel, w) / max(dot(w, w), 1e-4));
  if(any(greaterThan(abs(l), vec3(1.0))))
    discard;

  const float depthFade = 1.0 - smoothstep(0.55, 1.0, abs(l.y));
  if(depthFade <= 0.001)
    discard;

  const vec3 surfN = normalFetch(gbufNormal, px);
  const vec3 projN = normalize(v);
  const float ndot = dot(surfN, projN);
  const float mid  = clamp(d.axisW.w, 0.0, 0.95);
  const float angLo = max(mid - 0.20, 0.02);
  const float angHi = min(mid + 0.20, 0.99);
  const float angFade = smoothstep(angLo, angHi, ndot);
  if(angFade <= 0.001)
    discard;

  vec2 uv = l.xz * 0.5 + 0.5;
  const float flip = d.normalParams.z;
  if(flip > 0.5 && flip < 1.5)
    uv.x = 1.0 - uv.x;
  else if(flip >= 1.5 && flip < 2.5)
    uv.y = 1.0 - uv.y;
  else if(flip >= 2.5)
    uv = 1.0 - uv;

  // Built-in procedural atlas: 4 columns x 2 rows (8 tiles) with 1-texel inner gutter to prevent bleed.
  vec2 sampleUv = uv;
  if(d.axisU.w >= 0.0) {
    const int tile = int(d.axisU.w + 0.5);
    const vec2 grid = vec2(4.0, 2.0);
    const vec2 cell = vec2(float(tile & 3), float(tile >> 2));
    const vec2 pad  = vec2(1.5) / vec2(textureSize(decalAlbedo, 0));
    sampleUv = (cell + clamp(uv, vec2(0.0), vec2(1.0))) / grid;
    sampleUv = clamp(sampleUv, cell / grid + pad, (cell + 1.0) / grid - pad);
    }

  const uint flags = floatBitsToUint(d.axisV.w);
  const bool isStain        = (flags & WorldDecalFlagStain) != 0u;
  const bool hasCustomNorm  = (flags & WorldDecalFlagCustomNormal) != 0u;
  const bool isNormalDxt5nm = (flags & WorldDecalFlagNormalDxt5nm) != 0u;
  const bool hasCustomOrm   = (flags & WorldDecalFlagCustomOrm) != 0u;

  const vec4  albSample = texture(decalAlbedo, sampleUv);
  const float alpha     = clamp(albSample.a * d.centerFade.w * depthFade * angFade, 0.0, 1.0);
  if(alpha <= 0.002)
    discard;

  // 1. Albedo / Stain premultiplied DBuffer outputs (unified One / OneMinusSrcAlpha blend).
  if(isStain) {
    const vec3 stainTint = clamp(albSample.rgb * d.tintSeed.rgb, vec3(0.0), vec3(1.0));
    outColor = vec4(0.0);
    outStain = vec4(stainTint * alpha, alpha);
    } else {
    const vec3 coverRgb = clamp(albSample.rgb * d.tintSeed.rgb, vec3(0.0), vec3(1.0));
    outColor = vec4(coverRgb * alpha, alpha);
    outStain = vec4(vec3(1.0) * alpha, alpha);
    }

  // 2. ORM premultiplied output.
  const float aOrm = clamp(alpha * d.pbrParams.w, 0.0, 1.0);
  if(aOrm > 0.001) {
    vec3 ormVal;
    if(hasCustomOrm) {
      const vec4 ormSample = texture(decalOrm, sampleUv);
      ormVal = vec3(clamp(ormSample.r * d.pbrParams.y, 0.0, 1.0),
                    clamp(ormSample.g, 0.02, 1.0),
                    clamp(ormSample.b, 0.0, 1.0));
      } else if(d.axisU.w >= 0.0) {
      // Built-in atlas ORM encodes AO in R (0..1) and roughness variation around 0.5 in G.
      const vec4 ormSample = texture(decalOrm, sampleUv);
      ormVal = vec3(clamp(d.pbrParams.y * ormSample.r, 0.0, 1.0),
                    clamp(d.pbrParams.x + (ormSample.g - 0.5) * 0.24, 0.02, 1.0),
                    clamp(d.pbrParams.z, 0.0, 1.0));
      } else {
      ormVal = vec3(clamp(d.pbrParams.y, 0.0, 1.0),
                    clamp(d.pbrParams.x, 0.02, 1.0),
                    clamp(d.pbrParams.z, 0.0, 1.0));
      }
    outOrm = vec4(ormVal * aOrm, aOrm);
    } else {
    outOrm = vec4(0.0);
    }

  // 3. World-space perturbed normal (TBN projected onto actual surface normal surfN).
  const float nStrength = d.normalParams.x;
  const float flatten   = clamp(d.normalParams.y, 0.0, 1.0);
  const bool  wantNorm  = (nStrength > 0.001 && (d.axisU.w >= 0.0 || hasCustomNorm)) || flatten > 0.001;
  if(wantNorm) {
    const vec3 baseN = normalize(mix(surfN, projN, flatten));
    vec3 pertN = baseN;
    if(nStrength > 0.001 && (d.axisU.w >= 0.0 || hasCustomNorm)) {
      const vec3 nt = decodeTangentNormal(texture(decalNormal, sampleUv), isNormalDxt5nm);
      const vec3 uDir = normalize(u);
      vec3 tProj = uDir - baseN * dot(uDir, baseN);
      const float tLen = length(tProj);
      vec3 T = tLen > 1e-3
             ? (tProj / tLen)
             : (abs(baseN.y) < 0.9 ? normalize(cross(vec3(0.0, 1.0, 0.0), baseN))
                                   : normalize(cross(vec3(1.0, 0.0, 0.0), baseN)));
      vec3 B = normalize(cross(baseN, T));
      if(dot(B, w) < 0.0)
        B = -B;
      pertN = normalize(T * (nt.x * nStrength) + B * (nt.y * nStrength) + baseN * max(nt.z, 0.05));
      }
    outNormal = vec4((pertN * 0.5 + 0.5) * alpha, alpha);
    } else {
    outNormal = vec4(0.0);
    }
  }
