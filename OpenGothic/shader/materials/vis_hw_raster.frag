#version 450

#extension GL_ARB_separate_shader_objects : enable
#if defined(ATEST)
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : enable
#endif
#if defined(MESH_SHADER)
#extension GL_EXT_mesh_shader : enable
#endif
#if defined(VISBUF_64)
#extension GL_ARB_gpu_shader_int64 : require
#extension GL_EXT_shader_atomic_int64 : require
#endif

#if !defined(ATEST) && !defined(SKIN_LATE_ATT)
layout(early_fragment_tests) in;
#elif defined(ATEST)
#include "common.glsl"
#include "scene.glsl"
#endif

#if defined(MESH_SHADER)
layout(location = 0) perprimitiveEXT flat in uint visClusterAndPrim;
#if defined(ATEST)
layout(location = 1) in vec2 visUv;
layout(location = 2) perprimitiveEXT flat in uint visBucketId;
#endif
#else
layout(location = 0) flat in uint visClusterAndPrim;
#if defined(ATEST)
layout(location = 1) in vec2 visUv;
layout(location = 2) flat in uint visBucketId;
#endif
#endif

#if defined(VISBUF_64) || defined(ATEST) || defined(SKIN_LATE_ATT)
layout(push_constant, std430) uniform UboPush {
  uint clusterOffset;
  uint screenW;
  uint screenH;
  uint clusterCount; // low 8 bits: indirect count word; bit 8: swActive32 (Metal); bit 9: doMaterialMaps; bit 10: earlyReject
  } push;
#endif

#if defined(ATEST)
layout(binding = 0, std140) uniform           UboScene { SceneDesc scene;         };
layout(binding = 3, std140) readonly  buffer  Bbo      { Bucket    bucket[];      };
layout(binding = 10)        uniform texture2D textureMain[];
layout(binding = 11)        uniform sampler   samplerMain;
#if defined(VISBUF_64)
layout(binding = 5,  std430) buffer           VisBuf64 { uint64_t  visBuf64[];    };
layout(binding = 12)         uniform sampler2D zbuffer;
#else
layout(binding = 5,  std430) readonly buffer  VisDepth32Buf { uint visDepth32[];  };
layout(binding = 12, std430) writeonly buffer VisSwId32Buf  { uint visSwId32[];   };
layout(location = 0) out uint outVisId;
#endif

float visAlphaThreshold(const uint bFlags, const vec2 rawUv) {
  if((scene.viewFlags & VF_TAA) == 0u || (bFlags & BK_HASHED_ALPHA) == 0u)
    return 0.5;
  const uvec2 cell  = uvec2(ivec2(floor(rawUv * 256.0)) & 0xFFFF);
  const float layer = float(pcgHash(cell.x | (cell.y << 16)) >> 8) * (1.0 / 16777216.0);
  const float step  = float(scene.taaFrame % 64u) * 0.61803399;
  return max(fract(interleavedGradientNoise(gl_FragCoord.xy) + layer + step), 0.5 / 255.0);
  }

void main() {
  if(visClusterAndPrim == 0u)
    discard;
  const uint px = uint(gl_FragCoord.x);
  const uint py = uint(gl_FragCoord.y);
  if(px >= push.screenW || py >= push.screenH)
    discard;

  const uint pixIdx      = py * push.screenW + px;
  const uint depthKey    = 0xFFFFFFFFu - floatBitsToUint(clamp(gl_FragCoord.z, 0.0, 1.0));
  const bool earlyReject = (push.clusterCount & 1024u) != 0u;
#if defined(VISBUF_64)
  if(earlyReject) {
    if(gl_FragCoord.z > texelFetch(zbuffer, ivec2(px, py), 0).r)
      discard;
    if(depthKey <= uint(visBuf64[pixIdx] >> 32ul))
      discard;
    }
#else
  uint swDepthKey = 0u;
  if(earlyReject && (push.clusterCount & 256u) != 0u) {
    swDepthKey = visDepth32[pixIdx];
    if(swDepthKey != 0u && depthKey < swDepthKey)
      discard;
    }
#endif

  const Bucket b = bucket[visBucketId];
  vec2 texAnim = vec2(0.0);
  if(b.texAniMapDirPeriod.x != 0)
    texAnim.x = float(scene.tickCount32 % abs(b.texAniMapDirPeriod.x)) / float(b.texAniMapDirPeriod.x);
  if(b.texAniMapDirPeriod.y != 0)
    texAnim.y = float(scene.tickCount32 % abs(b.texAniMapDirPeriod.y)) / float(b.texAniMapDirPeriod.y);
  vec2 uv = visUv + texAnim;
  if((push.clusterCount & 512u) != 0u)
    uv *= b.uvScale;

  nonuniformEXT uint tId = visBucketId;
  if(b.frameCount != 0u)
    tId = b.diffuseFrames + (scene.tickCount32 / b.frameDuration) % b.frameCount;

  const float alpha = texture(sampler2D(textureMain[tId], samplerMain), uv, scene.mipBias).a * b.alphaWeight;
  if(alpha < visAlphaThreshold(b.flags, visUv))
    discard;

#if defined(VISBUF_64)
  // Without early_fragment_tests, hardware depth test runs after SSBO atomics; reject occluded
  // fragments against read-only zbuffer (landscape + legacy Hi-Z occluders) before atomicMax.
  if(!earlyReject && gl_FragCoord.z > texelFetch(zbuffer, ivec2(px, py), 0).r)
    discard;
  const uint payload  = visClusterAndPrim | (gl_FrontFacing ? 64u : 0u);
  const uint64_t packed = (uint64_t(depthKey) << 32ul) | uint64_t(payload);
  atomicMax(visBuf64[pixIdx], packed);
#else
  if((push.clusterCount & 256u) != 0u) {
    if(!earlyReject)
      swDepthKey = visDepth32[pixIdx];
    if(swDepthKey != 0u) {
      if(!earlyReject && depthKey < swDepthKey)
        discard;
      visSwId32[pixIdx] = 0u;
      }
    }
  outVisId = visClusterAndPrim | (gl_FrontFacing ? 64u : 0u);
#endif
  }
#elif defined(VISBUF_64)
layout(binding = 5, std430) buffer VisBuf64 {
  uint64_t visBuf64[];
  };

void main() {
  if(visClusterAndPrim == 0u)
    return;
  const uint px = uint(gl_FragCoord.x);
  const uint py = uint(gl_FragCoord.y);
  if(px >= push.screenW || py >= push.screenH)
    return;
  const uint depthKey = 0xFFFFFFFFu - floatBitsToUint(clamp(gl_FragCoord.z, 0.0, 1.0));
  const uint payload  = visClusterAndPrim | (gl_FrontFacing ? 64u : 0u);
  const uint64_t packed = (uint64_t(depthKey) << 32ul) | uint64_t(payload);
  atomicMax(visBuf64[py * push.screenW + px], packed);
  }
#elif defined(SKIN_LATE_ATT)
layout(binding = 5,  std430) readonly  buffer VisDepth32Buf { uint visDepth32[]; };
layout(binding = 12, std430) writeonly buffer VisSwId32Buf  { uint visSwId32[];  };
layout(location = 0) out uint outVisId;

void main() {
  if(visClusterAndPrim == 0u)
    discard;
  const uint px = uint(gl_FragCoord.x);
  const uint py = uint(gl_FragCoord.y);
  if(px >= push.screenW || py >= push.screenH)
    discard;
  if((push.clusterCount & 256u) != 0u) {
    const uint pixIdx     = py * push.screenW + px;
    const uint swDepthKey = visDepth32[pixIdx];
    if(swDepthKey != 0u) {
      const uint depthKey = 0xFFFFFFFFu - floatBitsToUint(clamp(gl_FragCoord.z, 0.0, 1.0));
      if(depthKey < swDepthKey)
        discard;
      visSwId32[pixIdx] = 0u;
      }
    }
  outVisId = visClusterAndPrim | (gl_FrontFacing ? 64u : 0u);
  }
#else
layout(location = 0) out uint outVisId;

void main() {
  outVisId = (visClusterAndPrim != 0u) ? (visClusterAndPrim | (gl_FrontFacing ? 64u : 0u)) : 0u;
  }
#endif
