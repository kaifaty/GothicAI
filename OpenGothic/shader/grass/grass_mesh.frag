#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "grass/grass_common.glsl"

// Solid 3D volumetric flora meshes: zero discard enables full hardware Early-Z / Hi-Z rejection.
layout(early_fragment_tests) in;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 11) uniform sampler2D floraMeshAlbedo;
layout(binding = 12) uniform sampler2D floraMeshNormal;
layout(binding = 13) uniform sampler2D floraMeshOrm;

layout(location = 0) in vec4 inColor;      // textured: groundCol + jitter; fallback: harmonized base color + AO
layout(location = 1) in vec3 inNormal;     // world-space 3D botanical normal
layout(location = 2) in vec4 inPbr;        // textured: uv.xy, sheen, heightFrac; fallback: rough, sss, sheen, heightFrac
layout(location = 3) in vec3 inPrevStatic;
layout(location = 4) in vec3 inPrevDelta;
layout(location = 5) in vec3 inViewDir;
layout(location = 6) in vec4 inEnv;        // EnvField: r=fireHeat, g=burn, b=frost, a=updraft
layout(location = 7) in vec4 inLocal;      // textured: world tangent xyz + sign; fallback: local coords + harmony
layout(location = 8) flat in uint inTexMode;
layout(location = 9) in float inVertAo;

layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 4) out uint outHistoryOwner;
#endif

vec3 floraSrgbToLinear(vec3 s) {
  const vec3 lo = s / 12.92;
  const vec3 hi = pow(max((s + 0.055) / 1.055, vec3(0.0)), vec3(2.4));
  return mix(hi, lo, lessThanEqual(s, vec3(0.04045)));
  }

void main() {
  const uint  partsOff = grassPartsOff(scene.grassRing.w);
  const float t        = clamp(inPbr.w, 0.0, 1.0);

  vec3  color   = vec3(0.5);
  float ao      = 1.0;
  float rough   = 0.55;
  float through = 0.55;
  float ormA    = 1.0;

  // Guaranteed two-sided botanical normal facing camera hemisphere
  vec3 N = normalize(inNormal);
  const bool backFace = dot(N, inViewDir) < 0.0;
  if(backFace)
    N = -N;

  if(inTexMode != 0u) {
    const vec2 uv   = inPbr.xy;
    const vec3 albS = texture(floraMeshAlbedo, uv, -0.35).rgb;
    const vec3 albL = floraSrgbToLinear(albS);
    const vec3 texN = texture(floraMeshNormal, uv, -0.35).xyz * 2.0 - 1.0;
    const vec4 texO = texture(floraMeshOrm,    uv, -0.35); // r=AO, g=rough, b=SSS, a=foliageHarmony

    // Reconstruct orthonormal tangent frame & perturb normal with crisp 1K/512 PBR relief
    if((partsOff & GrassPartNormal)==0u) {
      vec3 T = inLocal.xyz - N * dot(inLocal.xyz, N);
      const float tLen = length(T);
      if(tLen > 1e-3) {
        T /= tLen;
        const float bSign = (inLocal.w < 0.0 ? -1.0 : 1.0) * (backFace ? -1.0 : 1.0);
        const vec3  B     = cross(N, T) * bSign;
        N = normalize(T * (texN.x * 1.25) + B * (texN.y * 1.25) + N * max(texN.z, 0.22));
        }
      }
    N = normalize(N + vec3(0.0, 0.04, 0.0));

    // Harmonize green foliage & stems with Gothic's warm olive meadow tone while keeping flower petals vivid
    const float isGreen  = clamp(texO.a, 0.0, 1.0);
    const float gLuma    = max(dot(inColor.rgb, vec3(0.2126, 0.7152, 0.0722)), 0.025);
    const vec3  gChroma  = inColor.rgb / max(gLuma, 0.04);
    // Pull only excess cold green (G > 1.05*R) toward warm olive chlorophyll; neutral buds/petals stay clean
    const float gOver    = max(albL.g - albL.r * 1.05, 0.0);
    const vec3  olive    = vec3(albL.r + gOver * 0.30, albL.g - gOver * 0.58, albL.b * mix(0.72, 0.45, clamp(gOver * 6.0, 0.0, 1.0)));
    const vec3  folHarm  = mix(olive, olive * mix(vec3(1.0), gChroma, 0.52), 0.58);
    // Softly cap overly bright green foliage tiles (e.g. plantain rosette at 0.29G) so no clump glows above the meadow
    const float folLuma  = max(dot(folHarm, vec3(0.2126, 0.7152, 0.0722)), 1e-4);
    const float lumaCap  = folLuma > 0.10 ? (0.10 + (folLuma - 0.10) * 0.30) / folLuma : 1.0;
    const float harmK    = clamp(gLuma / 0.11, 0.56, 1.12);
    const vec3  folCol   = folHarm * (harmK * lumaCap);
    const float rootK    = (partsOff & GrassPartRoot)!=0u ? 1.0 : mix(0.50, 1.0, smoothstep(0.0, 0.28, t));
    const float jitter   = inColor.a;
    color   = min(mix(albL, folCol, isGreen) * (jitter * rootK * (1.0 + inPbr.z * t)), vec3(1.0));
    ao      = (partsOff & GrassPartRootAo)!=0u ? 1.0 : clamp(texO.r * inVertAo * mix(0.54, 1.0, smoothstep(0.0, 0.34, t)), 0.14, 1.0);
    rough   = clamp(texO.g, 0.22, 0.94);
    through = clamp(texO.b, 0.08, 0.92);
    // Thin translucent leaves viewed from below transmit diffuse sky light instead of turning black in shade
    if(backFace && through > 0.25)
      N = normalize(vec3(N.x, mix(N.y, max(N.y, 0.18), 0.58 * through), N.z));
    } else {
    color   = min(inColor.rgb * (1.0 + inPbr.z * t), vec3(1.0));
    ao      = clamp(inColor.a, 0.15, 1.0);
    rough   = clamp(inPbr.x, 0.24, 0.95);
    through = clamp(inPbr.y, 0.05, 0.94);
    N       = normalize(N + vec3(0.0, 0.18, 0.0));

    // Seamless procedural botanical micro-detail (fallback only)
    const vec3  lp     = inLocal.xyz;
    const float isLeaf = inLocal.w;
    const float radA   = atan(lp.z, lp.x);
    const float radR   = length(lp.xz);
    const float vein   = sin(radA * (isLeaf > 0.5 ? 24.0 : 32.0) + sin(radR * 22.0 + lp.y * 14.0) * 1.8) * 0.5 + 0.5;
    const float mottle = sin(lp.x * 29.0 + lp.z * 23.0) * cos(lp.y * 31.0 - lp.x * 17.0) * 0.5 + 0.5;
    const float detail = mix(0.055, 0.11, isLeaf);
    color = min(color * (1.0 + detail * ((vein - 0.5) * 0.75 + (mottle - 0.5) * 0.85)), vec3(1.0));
    rough = clamp(rough + detail * 0.55 * (0.5 - vein), 0.24, 0.95);
    const vec3 microN = vec3(sin(lp.x * 47.0 + lp.y * 19.0), 0.0, cos(lp.z * 47.0 - lp.y * 23.0)) * (0.09 + 0.05 * isLeaf);
    N = normalize(N + microN);
    }

  // EnvField response (fire heat/burn & frost) matching grass.frag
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
    color   = vec3(0,1,0);
    ao      = 1.0;
    through = 0.0;
    }

  outDiffuse = vec4(color, float(GBufGrassBits)/255.0);
  outNormal  = (scene.viewFlags & VF_TREE_OCCLUSION_PROBE)!=0u ? 0u : encodeNormal(N);
  outOrm     = vec4(ao, rough, through, ormA);
#if defined(HISTORY_OWNER)
  outHistoryOwner = 0u;
#endif

  outMotion = vec2(0);
  if(scene.motionVectors!=0u) {
    const float w0 = inPrevStatic.z;
    const float w1 = inPrevStatic.z + inPrevDelta.z;
    if(w0>0.0 && w1>0.0)
      outMotion = (inPrevDelta.xy*w0 - inPrevStatic.xy*inPrevDelta.z)/(w0*w1)*0.5;
    }
  }
