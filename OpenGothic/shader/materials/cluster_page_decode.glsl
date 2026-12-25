#ifndef CLUSTER_PAGE_DECODE_GLSL
#define CLUSTER_PAGE_DECODE_GLSL

// GPU decoder for compressed 64 KiB ClusterPages (Phase 1.2/1.3).
// Matches OpenGothic/common/graphics/mesh/clusterpages.{h,cpp} bit-for-bit.
//
// Paged meshletId encoding in payload[].y:
//   bit 31:     1 (CLUSTER_PAGE_FLAG_BIT)
//   bit 30:     0 for page slots, 1 for a shoot template (shoot_data.glsl)
//   bits 10..29: poolSlot (the pool is limited to 32,768 x 64 KiB slots)
//   bits  0..9:  localClusterIndex (0..1023)

#if defined(SHOOT_BINDING)
#include "materials/shoot_data.glsl"

// Template vertices are in shoot space. Return tree rest space here, before
// the shared skinning step for the current pose, previous pose and shadows.
Vertex shootPullVertex(uint id, uint vertex, out uint packedSkin) {
  const uint placement = shootPlacement(id);
  const uint at = shootBase(id) + shootWords[shootGroup(id) + 3u] + vertex * 6u;
  const uint color = shootWords[at + 5u];
  const uint openness = ((color >> 24u) * (shootWords[placement + 13u]&255u) + 127u) / 255u;
  packedSkin = shootWords[placement + 12u];
  Vertex v;
  v.pos    = shootPoint(placement, shootXYZ(at));
  v.normal = shootVector(placement, i_octahedral_32(shootWords[at + 3u]));
  v.uv     = unpackHalf2x16(shootWords[at + 4u]);
  v.color  = (color & 0x00FFFFFFu) | (openness << 24u);
  return v;
  }

// What every vertex of one group shares, for passes that decode several of them.
struct ShootFrame {
  mat3 basis;
  mat3 cotangent;
  vec3 origin;
  uint vertices;
  uint skin;
  uint openness;
  };

ShootFrame shootFrame(uint id) {
  const uint placement = shootPlacement(id);
  ShootFrame f;
  f.basis     = shootBasis(placement);
  f.cotangent = transpose(inverse(f.basis));
  f.origin    = shootOrigin(placement);
  f.vertices  = shootBase(id) + shootWords[shootGroup(id) + 3u];
  f.skin      = shootWords[placement + 12u];
  f.openness  = shootWords[placement + 13u] & 255u;
  return f;
  }

Vertex shootFrameVertex(const ShootFrame f, uint vertex) {
  const uint at    = f.vertices + vertex * 6u;
  const uint color = shootWords[at + 5u];
  Vertex v;
  v.pos    = f.basis * shootXYZ(at) + f.origin;
  v.normal = normalize(f.cotangent * i_octahedral_32(shootWords[at + 3u]));
  v.uv     = unpackHalf2x16(shootWords[at + 4u]);
  v.color  = (color & 0x00FFFFFFu) | ((((color >> 24u) * f.openness + 127u) / 255u) << 24u);
  return v;
  }
#endif

const uint CLUSTER_PAGE_FLAG_BIT = 0x80000000u;
const uint CLUSTER_PAGE_WORDS    = 16384u; // 65536 / 4
const uint CLUSTER_OCT_BITS           = 8u;
const uint CLUSTER_OCT_MAX            = 255u;
const uint CLUSTER_FLAG_GREY_RGB      = 1u;
const uint CLUSTER_FLAG_SMOOTH_NORMAL = 2u;
const uint CLUSTER_FLAG_TREE_SKIN     = 4u;

bool isPagedMeshlet(const uint meshletId) {
  return (meshletId & CLUSTER_PAGE_FLAG_BIT) != 0u;
  }

uint pagedPoolSlot(const uint meshletId) {
  return (meshletId >> 10u) & 0x1FFFFFu;
  }

uint pagedLocalCluster(const uint meshletId) {
  return meshletId & 0x3FFu;
  }

uint pagedReadBits(const uint baseWord, const uint bitOffset, const uint bitCount) {
  if(bitCount == 0u)
    return 0u;
  const uint wordIdx = baseWord + (bitOffset >> 5u);
  const uint shift   = bitOffset & 31u;
  uint val = clusterPageWords[wordIdx] >> shift;
  if(shift + bitCount > 32u)
    val |= (clusterPageWords[wordIdx + 1u] << (32u - shift));
  const uint mask = bitCount >= 32u ? 0xFFFFFFFFu : ((1u << bitCount) - 1u);
  return val & mask;
  }

vec3 pagedDecodeOctNormal8x2(const uint packed) {
  const float ox = (float(packed & CLUSTER_OCT_MAX) / float(CLUSTER_OCT_MAX)) * 2.0 - 1.0;
  const float oy = (float((packed >> CLUSTER_OCT_BITS) & CLUSTER_OCT_MAX) / float(CLUSTER_OCT_MAX)) * 2.0 - 1.0;
  const float oz = 1.0 - abs(ox) - abs(oy);
  vec3 n = vec3(ox, oy, oz);
  if(oz < 0.0) {
    const vec2 s = vec2(ox >= 0.0 ? 1.0 : -1.0, oy >= 0.0 ? 1.0 : -1.0);
    n.xy = (1.0 - abs(vec2(oy, ox))) * s;
    }
  return normalize(n);
  }

uint pagedClusterHeaderWord(const uint meshletId, out uint pageBaseWord) {
  pageBaseWord = pagedPoolSlot(meshletId) * CLUSTER_PAGE_WORDS;
  const uint clusterTableWordOffset = clusterPageWords[pageBaseWord + 3u];
  return pageBaseWord + clusterTableWordOffset + pagedLocalCluster(meshletId) * 16u;
  }

uvec2 pagedProcessMeshlet(const uint meshletId) {
#if defined(SHOOT_BINDING)
  if(isShootId(meshletId)) {
    const uint counts = shootWords[shootGroup(meshletId) + 7u];
    return uvec2(counts, counts >> 8u) & 0xFFu;
    }
#endif
  uint pageBaseWord;
  const uint clWord = pagedClusterHeaderWord(meshletId, pageBaseWord);
  const uint materialAndCounts = clusterPageWords[clWord + 7u];
  const uint vertCount = (materialAndCounts >> 16u) & 0xFFu;
  const uint primCount = (materialAndCounts >> 24u) & 0xFFu;
  return uvec2(vertCount, primCount);
  }

uvec3 pagedProcessPrimitive(const uint meshletId, const uint primId) {
#if defined(SHOOT_BINDING)
  if(isShootId(meshletId)) {
    const uint group = shootGroup(meshletId);
    const uint vertices = shootBase(meshletId) + shootWords[group + 3u];
    const uint indices = vertices + (shootWords[group + 7u] & 0xFFu) * 6u;
    const uint tri = shootWords[indices + primId];
    return uvec3(tri, tri >> 8u, tri >> 16u) & 0xFFu;
    }
#endif
  uint pageBaseWord;
  const uint clWord = pagedClusterHeaderWord(meshletId, pageBaseWord);
  const uint colorBitsAndStride = clusterPageWords[clWord + 10u];
  const uint dataOffsets        = clusterPageWords[clWord + 15u];
  const uint idxDeltaBits       = (colorBitsAndStride >> 24u) & 0xFu;
  const uint iWordOff           = pageBaseWord + ((dataOffsets >> 16u) & 0xFFFFu);
  const uint triBitStride       = 6u + idxDeltaBits * 2u;
  const uint baseBit            = primId * triBitStride;
  const uint i0 = pagedReadBits(iWordOff, baseBit, 6u);
  const uint i1 = (i0 + pagedReadBits(iWordOff, baseBit + 6u, idxDeltaBits)) & 63u;
  const uint i2 = (i0 + pagedReadBits(iWordOff, baseBit + 6u + idxDeltaBits, idxDeltaBits)) & 63u;
  return uvec3(i0, i1, i2);
  }

#if (MESH_TYPE==T_LANDSCAPE) || (MESH_TYPE==T_OBJ)
Vertex pagedPullVertexAll(const uint meshletId, const uint vertId, out vec3 smoothNormal, out uint packedSkin) {
#if defined(SHOOT_BINDING)
  if(isShootId(meshletId)) {
    Vertex v = shootPullVertex(meshletId, vertId, packedSkin);
    smoothNormal = v.normal;
    return v;
    }
#endif
  uint pageBaseWord;
  const uint clWord = pagedClusterHeaderWord(meshletId, pageBaseWord);

  const float posStep = uintBitsToFloat(clusterPageWords[pageBaseWord + 4u]);
  const ivec3 qOrigin = ivec3(int(clusterPageWords[clWord + 4u]),
                              int(clusterPageWords[clWord + 5u]),
                              int(clusterPageWords[clWord + 6u]));
  const uint bitCounts          = clusterPageWords[clWord + 9u];
  const uint colorBitsAndStride = clusterPageWords[clWord + 10u];
  const uint baseColor          = clusterPageWords[clWord + 11u];
  const ivec2 qUvOrigin         = ivec2(int(clusterPageWords[clWord + 12u]),
                                        int(clusterPageWords[clWord + 13u]));
  const float uvStep            = uintBitsToFloat(clusterPageWords[clWord + 14u]);
  const uint vWordOff           = pageBaseWord + (clusterPageWords[clWord + 15u] & 0xFFFFu);

  const uint pbX = bitCounts & 0x1Fu;
  const uint pbY = (bitCounts >> 5u) & 0x1Fu;
  const uint pbZ = (bitCounts >> 10u) & 0x1Fu;
  const uint ubU = (bitCounts >> 15u) & 0x1Fu;
  const uint ubV = (bitCounts >> 20u) & 0x1Fu;

  const uint cbR     = colorBitsAndStride & 0xFu;
  const uint cbG     = (colorBitsAndStride >> 4u) & 0xFu;
  const uint cbB     = (colorBitsAndStride >> 8u) & 0xFu;
  const uint cbA     = (colorBitsAndStride >> 12u) & 0xFu;
  const uint vStride = (colorBitsAndStride >> 16u) & 0xFFu;
  const uint cFlags  = (colorBitsAndStride >> 28u) & 0xFu;

  uint bit = vertId * vStride;
  const uint dx  = pagedReadBits(vWordOff, bit, pbX); bit += pbX;
  const uint dy  = pagedReadBits(vWordOff, bit, pbY); bit += pbY;
  const uint dz  = pagedReadBits(vWordOff, bit, pbZ); bit += pbZ;
  const uint oct = pagedReadBits(vWordOff, bit, CLUSTER_OCT_BITS * 2u); bit += CLUSTER_OCT_BITS * 2u;
  const uint du  = pagedReadBits(vWordOff, bit, ubU); bit += ubU;
  const uint dv  = pagedReadBits(vWordOff, bit, ubV); bit += ubV;
  const uint dr  = pagedReadBits(vWordOff, bit, cbR); bit += cbR;
  const uint dg  = pagedReadBits(vWordOff, bit, cbG); bit += cbG;
  const uint db  = pagedReadBits(vWordOff, bit, cbB); bit += cbB;
  const uint da  = pagedReadBits(vWordOff, bit, cbA); bit += cbA;

  const bool hasSmooth = (cFlags & CLUSTER_FLAG_SMOOTH_NORMAL) != 0u;
  uint smoothOct = oct;
  if(hasSmooth) {
    smoothOct = pagedReadBits(vWordOff, bit, CLUSTER_OCT_BITS * 2u);
    bit += CLUSTER_OCT_BITS * 2u;
    }
  const bool hasTreeSkin = (cFlags & CLUSTER_FLAG_TREE_SKIN) != 0u;
  packedSkin = hasTreeSkin ? pagedReadBits(vWordOff, bit, 32u) : 0xFFFFFFFFu;

  const uint baseR = baseColor & 0xFFu;
  const uint baseG = (baseColor >> 8u) & 0xFFu;
  const uint baseB = (baseColor >> 16u) & 0xFFu;
  const uint baseA = (baseColor >> 24u) & 0xFFu;
  const bool greyRgb = (cFlags & CLUSTER_FLAG_GREY_RGB) != 0u;
  const uint rr = (baseR + dr) & 0xFFu;
  const uint gg = greyRgb ? rr : ((baseG + dg) & 0xFFu);
  const uint bb = greyRgb ? rr : ((baseB + db) & 0xFFu);
  const uint aa = (baseA + da) & 0xFFu;

  Vertex ret;
  // Exact int32 lattice addition before float conversion guarantees zero cracks across clusters/chunks.
  ret.pos    = vec3(qOrigin + ivec3(int(dx), int(dy), int(dz))) * posStep;
  ret.normal = pagedDecodeOctNormal8x2(oct);
  ret.uv     = vec2(qUvOrigin + ivec2(int(du), int(dv))) * uvStep;
  ret.color  = rr | (gg << 8u) | (bb << 16u) | (aa << 24u);
  smoothNormal = hasSmooth ? pagedDecodeOctNormal8x2(smoothOct) : ret.normal;
  return ret;
  }

Vertex pagedPullVertexSmooth(const uint meshletId, const uint vertId, out vec3 smoothNormal) {
  uint unusedSkin;
  return pagedPullVertexAll(meshletId, vertId, smoothNormal, unusedSkin);
  }

Vertex pagedPullVertexSkinned(const uint meshletId, const uint vertId, out uint packedSkin) {
  vec3 unusedSmooth;
  return pagedPullVertexAll(meshletId, vertId, unusedSmooth, packedSkin);
  }

Vertex pagedPullVertex(const uint meshletId, const uint vertId) {
  vec3 unusedSmooth;
  uint unusedSkin;
  return pagedPullVertexAll(meshletId, vertId, unusedSmooth, unusedSkin);
  }

// Position-only fast decode for HW/SW VisBuffer rasterization (skips octahedral normal, UV, color, skin).
vec3 pagedPullPosition(const uint meshletId, const uint vertId) {
#if defined(SHOOT_BINDING)
  if(isShootId(meshletId)) {
    const uint at = shootBase(meshletId) + shootWords[shootGroup(meshletId) + 3u] + vertId * 6u;
    return shootPoint(shootPlacement(meshletId), shootXYZ(at));
    }
#endif
  uint pageBaseWord;
  const uint clWord = pagedClusterHeaderWord(meshletId, pageBaseWord);
  const float posStep = uintBitsToFloat(clusterPageWords[pageBaseWord + 4u]);
  const ivec3 qOrigin = ivec3(int(clusterPageWords[clWord + 4u]),
                              int(clusterPageWords[clWord + 5u]),
                              int(clusterPageWords[clWord + 6u]));
  const uint bitCounts          = clusterPageWords[clWord + 9u];
  const uint colorBitsAndStride = clusterPageWords[clWord + 10u];
  const uint vWordOff           = pageBaseWord + (clusterPageWords[clWord + 15u] & 0xFFFFu);
  const uint pbX     = bitCounts & 0x1Fu;
  const uint pbY     = (bitCounts >> 5u) & 0x1Fu;
  const uint pbZ     = (bitCounts >> 10u) & 0x1Fu;
  const uint vStride = (colorBitsAndStride >> 16u) & 0xFFu;
  uint bit = vertId * vStride;
  const uint dx = pagedReadBits(vWordOff, bit, pbX); bit += pbX;
  const uint dy = pagedReadBits(vWordOff, bit, pbY); bit += pbY;
  const uint dz = pagedReadBits(vWordOff, bit, pbZ);
  return vec3(qOrigin + ivec3(int(dx), int(dy), int(dz))) * posStep;
  }
#endif

#endif
