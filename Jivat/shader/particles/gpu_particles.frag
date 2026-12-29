#version 450
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "particles/gpu_particles_common.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 3) uniform sampler2D sceneDepth;
layout(binding = 4) uniform sampler3D fogLut;

layout(push_constant, std430) uniform Push {
  uint  isAdditive;
  float timeSec;
  } push;

layout(location = 0) in vec2      inUv;
layout(location = 1) in vec4      inColor;
layout(location = 2) in flat uint inMeta;
layout(location = 3) in float     inAge;
layout(location = 4) in float     inEnergy;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

float gpuSoftParticle(float depthRangeCm) {
  const float rawBehind = texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r;
  if(rawBehind <= 0.0 || rawBehind >= 0.99999)
    return 1.0;
  const float behind = linearDepth(rawBehind,      scene.clipInfo);
  const float own    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float touch  = clamp((behind - own) / depthRangeCm, 0.0, 1.0);
  const float nearF  = clamp((own - SoftParticleNear.x) / (SoftParticleNear.y - SoftParticleNear.x), 0.0, 1.0);
  return touch * touch * (3.0 - 2.0 * touch) * nearF;
  }

vec4 gpuFogOwnDepth() {
  if(scene.fogQuality == 0u || scene.underWater != 0u)
    return vec4(0.0, 0.0, 0.0, 1.0);
  const vec2  uv = gl_FragCoord.xy * scene.screenResInv;
  const float dZ = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float d0 = linearDepth(dFogMin,        scene.clipInfo);
  const float d1 = linearDepth(dFogMax,        scene.clipInfo);
  const float d  = clamp((dZ - d0) / max(d1 - d0, 1e-4), 0.0, 1.0);
  const float near = fogFade(d, textureSize(fogLut,0).z);
  vec4 val = textureLod(fogLut, vec3(uv,fogCoord(d, textureSize(fogLut,0).z)), 0.0);
  val.rgb *= near;
  val.a    = mix(1.0, val.a, near);
  return val;
  }

void main() {
  const uint  kind  = inMeta & 0xFFu;
  const uint  flags = (inMeta >> 8u) & 0xFFu;
  const uint  seed  = (inMeta >> 16u) & 0xFFFFu;
  const float r2    = dot(inUv, inUv);
  if(r2 >= 1.0)
    discard;

  // Smooth fade-in and fade-out over lifetime
  const float fadeIn  = smoothstep(0.0, 0.08, inAge);
  const float fadeOut = 1.0 - smoothstep(0.55, 1.0, inAge);
  const float lifeFade = fadeIn * fadeOut;

  vec3  color = inColor.rgb;
  float alpha = inColor.a * lifeFade * inEnergy;
  float reactiveW = 0.85;

  if(push.isAdditive != 0u) {
    // Sparks & Embers: bright incandescent core + warm saturated halo, HDR scaled like main.frag
    const float r    = sqrt(r2);
    const float core = exp(-r2 * 10.0);
    const float halo = pow(max(0.0, 1.0 - r), 2.2);
    float pulse = 1.0;
    if(kind == GpuPfxKindEmbers) {
      const float ph = float(seed) * 0.013 + push.timeSec * (4.5 + float(seed & 7u) * 0.6);
      pulse = 0.72 + 0.28 * sin(ph);
      }
    const vec3  hotCore = mix(color, vec3(1.0, 0.92, 0.72), 0.70 * core * (1.0 - 0.5 * inAge));
    const float gain    = min(EmissiveSunRatio * scene.GSunIntensity * scene.exposure, EmissiveMaxGain);
    color = hotCore * (0.45 * halo + 1.55 * core) * pulse * gain;
    alpha *= clamp(halo + core, 0.0, 1.0);
    if((flags & GpuPfxFlagSoft) != 0u)
      alpha *= gpuSoftParticle(SoftParticleDepth);

    const vec4 fog = gpuFogOwnDepth();
    color *= fog.a;
    if(alpha <= 1e-4)
      discard;

    outColor = vec4(color, alpha);
    const float e = clamp(dot(color, vec3(0.25, 0.5, 0.25)) * scene.reactiveLrefInv, 0.0, 1.0);
    outReactive = vec4(e, 0.0, 0.0, alpha);
    return;
    }

  // Alpha-blended particles: Steam/Smoke, Snow/Frost, and faceted micro-debris (Wood/Stone/Ice)
  const float ang = atan(inUv.y, inUv.x);
  const float s1  = float(seed & 255u) * 0.02454;
  const float s2  = float((seed >> 8u) & 255u) * 0.02454;

  if(kind == GpuPfxKindSteam) {
    const float lobe = 0.80 + 0.14 * sin(ang * 3.0 + s1) + 0.08 * cos(ang * 5.0 - s2);
    const float d    = sqrt(r2) / lobe;
    if(d >= 1.0)
      discard;
    const float puff = pow(max(0.0, 1.0 - d * d), 1.6);
    alpha *= puff;
    reactiveW = 0.75;
    } else if(kind == GpuPfxKindSnow) {
    const float star = 0.82 + 0.18 * cos(ang * 6.0 + s1);
    const float d    = sqrt(r2) / star;
    if(d >= 1.0)
      discard;
    alpha *= smoothstep(1.0, 0.25, d);
    reactiveW = 0.35; // gentle snow stays clean under TAA
    } else if(kind == GpuPfxKindWater) {
    if((flags & GpuPfxFlagSpin) != 0u) {
      // White water thrown up in a lump: ragged from the start, it tears into shreds as it flies.
      const vec2  q    = inUv * 3.1 + vec2(s1, s2);
      const float torn = 0.5 + 0.25 * sin(q.x * 1.7 + 1.9 * sin(q.y * 1.3)) + 0.17 * sin(q.y * 3.9 + 2.3 * sin(q.x * 2.7 + s1))
                             + 0.10 * sin((q.x + q.y) * 8.3 + s2);
      const float hole = mix(0.18, 0.72, inAge) + 0.45 * r2;
      alpha *= smoothstep(hole, hole + 0.42, torn) * (1.0 - r2);
      color *= mix(vec3(0.55, 0.66, 0.74), vec3(1.0), smoothstep(hole, hole + 0.6, torn)); // thin water is darker
      } else {
      alpha *= 1.0 - r2;
      }
    } else if(kind == GpuPfxKindLeaf) {
    // Pointed at both ends, bent a little, with a rib and a stalk; green, yellow or brown.
    const float along = inUv.x, bend = inUv.y - 0.12*sin(s1)*(1.0-along*along);
    const float body  = mix(0.34, 0.52, float((seed >> 4u) & 15u)/15.0)*pow(max(1.0-along*along/0.72, 0.0), 0.8)*(1.0 - 0.25*along);
    const float px    = max(fwidth(inUv.y), 1e-3);
    const float leaf  = smoothstep(px, -px, abs(bend)-body);
    const float stalk = smoothstep(px, -px, abs(bend)-0.03)*step(along, -0.5);
    alpha *= max(leaf, stalk);
    const float hue = fract(s2*1.7);
    color *= hue<0.35 ? vec3(0.45, 0.95, 0.75) : hue<0.6 ? vec3(1.7, 1.55, 0.9) : vec3(0.85, 0.75, 0.8);
    color *= 1.0 - 0.35*smoothstep(0.06, 0.0, abs(bend)) + 0.25*sin(along*9.0 + s2)*smoothstep(0.0, 0.4, abs(bend));
    } else if(kind == GpuPfxKindTwig) {
    const float along = inUv.x, bend = inUv.y - 0.05*sin(along*3.0 + s1);
    const float fork  = inUv.y - 0.05*sin(s1) - (s2>3.14 ? 0.7 : -0.7)*(along-0.05);
    const float px    = max(fwidth(inUv.y), 1e-3);
    const float stem  = smoothstep(px, -px, abs(bend)-0.035*(1.2-0.6*along));
    const float side  = smoothstep(px, -px, abs(fork)-0.022)*step(0.05, along)*step(along, 0.5);
    alpha *= max(stem, side);
    } else {
    // Micro-debris shard/splinter: irregular faceted polygon with subtle bevel shading
    const float facets = (kind == GpuPfxKindDebrisWood) ? 4.0 : 5.0;
    const float edge   = 0.74 + 0.18 * cos(ang * facets + s1) + 0.10 * sin(ang * (facets - 2.0) + s2);
    const float d      = sqrt(r2) / edge;
    if(d >= 1.0)
      discard;
    const float bevel = mix(1.18, 0.68, smoothstep(0.15, 0.95, d));
    const float facetLight = 0.85 + 0.25 * dot(normalize(vec3(inUv, 0.7)), normalize(vec3(0.35, 0.85, 0.4)));
    color *= bevel * facetLight;
    alpha *= smoothstep(1.0, 0.78, d);
    reactiveW = 0.90;
    }

  if((flags & GpuPfxFlagLit) != 0u) {
    // Sun + sky ambient lighting matching scene exposure
    const float sunVis = clamp(scene.sunDir.y * 2.5 + 0.25, 0.0, 1.0);
    vec3 lit = scene.ambient + scene.sunColor * (0.55 * sunVis);
    if(kind == GpuPfxKindDebrisIce)
      lit += vec3(0.18, 0.28, 0.40) * (0.4 + 0.6 * sunVis); // icy specular sheen
    color = color * lit * scene.exposure;
    }

  if((flags & GpuPfxFlagSoft) != 0u)
    alpha *= gpuSoftParticle(28.0);

  const vec4 fog = gpuFogOwnDepth();
  color = color * fog.a + fog.rgb;
  if(alpha <= 1e-4)
    discard;

  outColor    = vec4(color, alpha);
  outReactive = vec4(reactiveW, 0.0, 0.0, alpha);
  }
