#version 450

#extension GL_ARB_separate_shader_objects : enable
#if defined(MESH_SHADER)
#extension GL_EXT_mesh_shader : enable
#endif
#if defined(VISBUF_64)
#extension GL_ARB_gpu_shader_int64 : require
#extension GL_EXT_shader_atomic_int64 : require
#endif

layout(early_fragment_tests) in;

#if defined(MESH_SHADER)
layout(location = 0) perprimitiveEXT flat in uint visClusterAndPrim;
#else
layout(location = 0) flat in uint visClusterAndPrim;
#endif

#if defined(VISBUF_64)
layout(push_constant, std430) uniform UboPush {
  uint clusterOffset;
  uint screenW;
  uint screenH;
  uint clusterCount;
  } push;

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
#else
layout(location = 0) out uint outVisId;

void main() {
  outVisId = (visClusterAndPrim != 0u) ? (visClusterAndPrim | (gl_FrontFacing ? 64u : 0u)) : 0u;
  }
#endif
