#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#include "common.glsl"
#include "lighting/tonemapping.glsl"
#include "lighting/material_brdf.glsl"

// Pass 3 of pre-TAA PBR surface reflections (step 2b):
// Roughness-scaled edge-aware bilateral filter (0 blur on mirror/glass r < 0.10, smooth 13-tap
// normal/depth/roughness-guided filter on rough metals) + Fresnel/EnvBRDF additive composite into sceneLinear.
layout(location = 0) out vec4 outColor;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };

layout(binding = 1) uniform sampler2D  surfReflHist; // rgb: temporally accumulated radiance, a: weight
layout(binding = 2) uniform sampler2D  gbufDiffuse;  // shared with surface_reflection.mesh
layout(binding = 3) uniform sampler2D  gbufOrm;      // shared with surface_reflection.mesh
layout(binding = 4) uniform usampler2D gbufNormal;
layout(binding = 5) uniform sampler2D  zbuffer;
layout(binding = 6) uniform sampler2D  contactAo;

void main() {
  const ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  const vec4  center    = texelFetch(surfReflHist, fragCoord, 0);
  if(center.a < 0.5)
    discard;

  const vec4  diff4 = texelFetch(gbufDiffuse, fragCoord, 0);
  if(isGBufSkin(diff4.a))
    discard;
  const vec4  orm   = gbufOrmMaterial(texelFetch(gbufOrm, fragCoord, 0), diff4.a);
  if(orm.a <= 0.5)
    discard;

  const float specW = materialSpecularWeight(orm.g, orm.b);
  const float surfW = surfaceReflWeight(orm.g, orm.b);
  if(specW * surfW <= 0.005)
    discard;

  const float depth0 = texelFetch(zbuffer, fragCoord, 0).r;
  const vec3  norm0  = normalFetch(gbufNormal, fragCoord);
  const float rough0 = orm.g;

  vec3 reflColor = max(center.rgb, vec3(0.0));

  // Edge-aware bilateral filter where roughness > 0.08 (mirrors keep full-res sharpness; overlaps VNDF start at 0.10).
  if(rough0 > 0.08) {
    const ivec2 res    = textureSize(surfReflHist, 0);
    const float linZ0  = linearDepth(depth0, scene.clipInfo);
    const float zScale = 1.0 / max(10.0, linZ0 * 0.04);
    const int   stride = rough0 > 0.40 ? 2 : 1;

    // 12-tap dual-ring pattern around center (4 cardinal at 1px + 4 diagonal at 1*stride + 4 cardinal at 2*stride).
    const ivec2 offsets[12] = ivec2[12](
      ivec2( 1,  0), ivec2(-1,  0), ivec2( 0,  1), ivec2( 0, -1),
      ivec2( 1,  1) * stride, ivec2(-1,  1) * stride, ivec2( 1, -1) * stride, ivec2(-1, -1) * stride,
      ivec2( 2,  0) * stride, ivec2(-2,  0) * stride, ivec2( 0,  2) * stride, ivec2( 0, -2) * stride
    );
    const float spatialW[12] = float[12](
      0.85, 0.85, 0.85, 0.85,
      0.55, 0.55, 0.55, 0.55,
      0.30, 0.30, 0.30, 0.30
    );

    const float filterStrength = smoothstep(0.08, 0.28, rough0);
    vec3  sumColor = reflColor;
    float sumW     = 1.0;

    for(int i = 0; i < 12; ++i) {
      const ivec2 p = clamp(fragCoord + offsets[i], ivec2(0), res - ivec2(1));
      const vec4  s = texelFetch(surfReflHist, p, 0);
      if(s.a < 0.5)
        continue;

      const vec3  n     = normalFetch(gbufNormal, p);
      const float ndot  = max(dot(norm0, n), 0.0);
      if(ndot < 0.80)
        continue;

      const float linZ  = linearDepth(texelFetch(zbuffer, p, 0).r, scene.clipInfo);
      const float dz    = abs(linZ - linZ0) * zScale;
      if(dz > 3.0)
        continue;

      const float rNb   = texelFetch(gbufOrm, p, 0).g;
      const float dr    = abs(rNb - rough0) * 6.0;

      const float wN    = pow(ndot, 48.0);
      const float wZ    = exp(-dz * dz);
      const float wR    = exp(-dr * dr);
      const float w     = spatialW[i] * filterStrength * wN * wZ * wR;

      sumColor += max(s.rgb, vec3(0.0)) * w;
      sumW     += w;
      }

    reflColor = sumColor / sumW;
    }

  const vec2 uv     = gl_FragCoord.xy * scene.screenResInv;
  const vec2 ndc    = uv * 2.0 - vec2(1.0);
  const vec4 start4 = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth0, 1.0);
  const vec3 start  = start4.xyz / start4.w;
  const vec3 view   = normalize(scene.camPos - start);
  const float noV   = max(dot(norm0, view), 0.0);

  float ao = 1.0;
  if((scene.viewFlags & VF_CONTACT_AO) != 0u)
    ao = textureLod(contactAo, uv, 0).r;

  const vec3 linear  = textureAlbedo(diff4.rgb);
  const vec3 envBrdf = materialEnvBrdf(materialF0(linear, orm.b), orm.g, noV);

  // reflColor is already post-exposure HDR linear; probe_ambient.frag scaled its specular by (1 - surfW).
  outColor = vec4(reflColor * envBrdf * (specW * surfW * ao), 0.0);
  }
