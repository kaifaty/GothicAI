#version 450
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "particles/gpu_particles_common.glsl"

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer Pool {
  ParticleGpu pool[];
  };
layout(binding = 2, std430) readonly buffer DrawList {
  uint drawList[];
  };

layout(push_constant, std430) uniform Push {
  uint  isAdditive;
  float timeSec;
  } push;

layout(location = 0) out vec2      outUv;
layout(location = 1) out vec4      outColor;
layout(location = 2) out flat uint outMeta;    // kind | flags<<8 | seed16<<16
layout(location = 3) out float     outAge;     // 0 at birth -> 1 at death
layout(location = 4) out float     outEnergy;  // subpixel min-size energy conservation

void main() {
  const vec2 corners[6] = vec2[6](
    vec2(-0.5, -0.5), vec2( 0.5, -0.5), vec2(-0.5,  0.5),
    vec2(-0.5,  0.5), vec2( 0.5, -0.5), vec2( 0.5,  0.5)
    );

  const uint slot = drawList[gl_InstanceIndex];
  const ParticleGpu p = pool[slot];

  const vec3  pos     = p.posLife.xyz;
  const float life    = max(p.posLife.w, 0.0);
  const float maxLife = max(p.velMaxLife.w, 0.001);
  const float age     = clamp(1.0 - life / maxLife, 0.0, 1.0);
  const vec3  vel     = p.velMaxLife.xyz;

  const uint  packed  = floatBitsToUint(p.meta.w);
  const uint  kind    = packed & 0xFFu;
  const uint  flags   = (packed >> 8u) & 0xFFu;

  float sz = p.meta.x;
  // Steam / smoke expands smoothly as it cools and disperses; sparks shrink toward burnout.
  if(kind == GpuPfxKindSteam)
    sz *= mix(0.65, 2.65, sqrt(age));
  else if(kind == GpuPfxKindSparks)
    sz *= mix(1.0, 0.45, age * age);
  else if(kind == GpuPfxKindEmbers)
    sz *= mix(1.0, 0.65, age);
  else if(kind == GpuPfxKindWater && (flags & GpuPfxFlagSpin) != 0u)
    sz *= mix(0.6, 1.8, sqrt(age)); // a lump of water flies apart

  // Camera right & up vectors (scene.pfxLeft points left, scene.pfxTop points down/up consistently with pfx.vert)
  vec3 camRight = -scene.pfxLeft;
  vec3 camUp    = -scene.pfxTop;
  const float rLen = length(camRight);
  const float uLen = length(camUp);
  camRight = (rLen > 1e-5) ? (camRight / rLen) : vec3(1.0, 0.0, 0.0);
  camUp    = (uLen > 1e-5) ? (camUp    / uLen) : vec3(0.0, 1.0, 0.0);

  vec3  axisX = camRight;
  vec3  axisY = camUp;
  float halfW = sz * 0.5;
  float halfH = sz * 0.5;

  if((flags & GpuPfxFlagStretch) != 0u) {
    // Stretch sparks along screen-projected velocity for natural fast streak look
    const float vx = dot(vel, camRight);
    const float vy = dot(vel, camUp);
    const float v2 = sqrt(vx * vx + vy * vy);
    if(v2 > 25.0) {
      const vec2 d2 = vec2(vx, vy) / v2;
      axisY = camRight * d2.x + camUp * d2.y;
      axisX = camRight * (-d2.y) + camUp * d2.x;
      halfH = clamp(sz * 0.5 + v2 * 0.016, halfW, sz * 7.5);
      }
    } else if((flags & GpuPfxFlagSpin) != 0u) {
    const float c = cos(p.meta.y);
    const float s = sin(p.meta.y);
    axisX = camRight * c - camUp * s;
    axisY = camRight * s + camUp * c;
    if(kind == GpuPfxKindDebrisWood)
      halfH *= 2.1; // elongated wood splinter silhouette
    }

  float opacity = 1.0;
  if(kind == GpuPfxKindLeaf || kind == GpuPfxKindTwig) {
    // Flat on the water
    axisX   = vec3(cos(p.meta.y), 0.0, sin(p.meta.y));
    axisY   = vec3(-axisX.z, 0.0, axisX.x);
    opacity = clamp(min(life, maxLife-life)/FloatFadeSec, 0.0, 1.0);
    }

  // Enforce minimum screen-space footprint (~1.45 px) with energy conservation so sparks never flicker under TAAU
  float energy = 1.0;
  const vec4 centerClip = scene.viewProject * vec4(pos, 1.0);
  if(centerClip.w > 1.0) {
    const float pxPerCm = (0.5 * float(scene.screenRes.y) * abs(scene.project[1][1])) / centerClip.w;
    const float minCm   = 0.75 / max(pxPerCm, 1e-4); // half-extent >= 0.75 px (1.5 px diameter)
    if(halfW < minCm) {
      energy *= halfW / minCm;
      halfW   = minCm;
      }
    if(halfH < minCm) {
      energy *= halfH / minCm;
      halfH   = minCm;
      }
    }

  const vec2 corner = corners[gl_VertexIndex];
  const vec3 wPos   = pos + axisX * (corner.x * halfW * 2.0) + axisY * (corner.y * halfH * 2.0);

  gl_Position = scene.viewProject * vec4(wPos, 1.0);
  if(kind == GpuPfxKindLeaf || kind == GpuPfxKindTwig) {
    // The water's grid is coarser than a leaf, so its depth is taken a little nearer to the camera.
    const vec3 toCam = scene.camPos - wPos;
    const vec4 lifted = scene.viewProject * vec4(wPos + toCam*min(4.0/max(length(toCam), 1.0), 0.5), 1.0);
    if(lifted.w > 0.0)
      gl_Position.z = lifted.z/lifted.w*gl_Position.w;
    }
  outUv       = corner * 2.0; // -1..1
  outColor    = vec4(p.color.rgb, p.color.a*opacity);
  outMeta     = packed;
  outAge      = (kind == GpuPfxKindLeaf || kind == GpuPfxKindTwig) ? 0.3 : age; // these fade by the second, not by their age
  outEnergy   = clamp(energy, 0.12, 1.0);
  }
