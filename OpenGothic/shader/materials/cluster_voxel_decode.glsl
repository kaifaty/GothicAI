#ifndef CLUSTER_VOXEL_DECODE_GLSL
#define CLUSTER_VOXEL_DECODE_GLSL

// GPU decoder for ClusterFlagVoxel (4x4x4 Nanite Voxel Bricks, .clod v5).
// Mirrors OpenGothic/common/graphics/mesh/clustervoxels.{h,cpp} bit-for-bit.

const uint CLUSTER_FLAG_VOXEL        = 8u;
const uint VIS_ID_VOXEL_BIT          = 0x40000000u;
const uint VOXEL_BRICK_HEADER_WORDS  = 6u;
const uint VOXEL_NO_BONE             = 0xFFFu;

struct VoxelClusterHeader {
  vec3 originCm;
  float voxelSizeCm;
  uint brickCount;
  uint brickWordOff;
  uint attrWordOff;
  uint surfaceWords; // 0: two materials per word, 1: sphere, 2: sphere plus needle axis
  };

struct VoxelBrick {
  uvec2 occMask;
  vec3  offsetVox;
  uint  boneId;
  uint  bindingWord;
  vec3  baseAlbedoSrgb;
  float baseOpenness;
  vec3  baseNormal;
  float roughnessToksvig;
  float albedoSpread;
  uint  attrStart;
  };

uint voxelRank(const uvec2 mask, const uint vIdx) {
  if(vIdx < 32u) {
    const uint loMask = (vIdx == 0u) ? 0u : ((1u << vIdx) - 1u);
    return uint(bitCount(mask.x & loMask));
    }
  const uint hiShift = vIdx - 32u;
  const uint hiMask  = (hiShift == 0u) ? 0u : ((1u << hiShift) - 1u);
  return uint(bitCount(mask.x)) + uint(bitCount(mask.y & hiMask));
  }

bool voxelBitOccupied(const uvec2 mask, const uint vIdx) {
  return (vIdx < 32u)
           ? (((mask.x >> vIdx) & 1u) != 0u)
           : (((mask.y >> (vIdx - 32u)) & 1u) != 0u);
  }

vec3 voxelDecodeOctNormal4x2(const uint packed) {
  const float ox = (float(packed & 0xFu) / 15.0) * 2.0 - 1.0;
  const float oy = (float((packed >> 4u) & 0xFu) / 15.0) * 2.0 - 1.0;
  const float oz = 1.0 - abs(ox) - abs(oy);
  vec3 n = vec3(ox, oy, oz);
  if(oz < 0.0) {
    const vec2 s = vec2(ox >= 0.0 ? 1.0 : -1.0, oy >= 0.0 ? 1.0 : -1.0);
    n.xy = (1.0 - abs(vec2(oy, ox))) * s;
    }
  return normalize(n);
  }

float voxelSrgbToLinCh(const float c) {
  const float x = clamp(c, 0.0, 1.0);
  return (x <= 0.04045) ? (x / 12.92) : pow((x + 0.055) / 1.055, 2.4);
  }

float voxelLinToSrgbCh(const float c) {
  const float x = clamp(c, 0.0, 1.0);
  return (x <= 0.0031308) ? (x * 12.92) : (1.055 * pow(x, 1.0 / 2.4) - 0.055);
  }

vec3 voxelSrgbToLinear(const vec3 c) {
  return vec3(voxelSrgbToLinCh(c.r), voxelSrgbToLinCh(c.g), voxelSrgbToLinCh(c.b));
  }

vec3 voxelLinearToSrgb(const vec3 c) {
  return vec3(voxelLinToSrgbCh(c.r), voxelLinToSrgbCh(c.g), voxelLinToSrgbCh(c.b));
  }

VoxelClusterHeader pagedPullVoxelCluster(const uint meshletId) {
  uint pageBaseWord;
  const uint clWord = pagedClusterHeaderWord(meshletId, pageBaseWord);

  const float posStep = uintBitsToFloat(clusterPageWords[pageBaseWord + 4u]);
  const ivec3 qOrigin = ivec3(int(clusterPageWords[clWord + 4u]),
                              int(clusterPageWords[clWord + 5u]),
                              int(clusterPageWords[clWord + 6u]));
  const uint matCounts   = clusterPageWords[clWord + 7u];
  const uint dataOffsets = clusterPageWords[clWord + 15u];

  VoxelClusterHeader hdr;
  hdr.originCm     = vec3(qOrigin) * posStep;
  hdr.voxelSizeCm  = uintBitsToFloat(clusterPageWords[clWord + 14u]);
  hdr.brickCount   = (matCounts >> 16u) & 0xFFu;
  hdr.brickWordOff = pageBaseWord + (dataOffsets & 0xFFFFu);
  hdr.attrWordOff  = pageBaseWord + ((dataOffsets >> 16u) & 0xFFFFu);
  hdr.surfaceWords = (matCounts >> 24u)>=2u ? (matCounts >> 24u)-1u : 0u;
  return hdr;
  }

VoxelBrick pagedPullVoxelBrick(const VoxelClusterHeader hdr, const uint brickIdx) {
  const uint base = hdr.brickWordOff + brickIdx * VOXEL_BRICK_HEADER_WORDS;
  const uint w0 = clusterPageWords[base + 0u];
  const uint w1 = clusterPageWords[base + 1u];
  const uint w2 = clusterPageWords[base + 2u];
  const uint w3 = clusterPageWords[base + 3u];
  const uint w4 = clusterPageWords[base + 4u];
  const uint w5 = clusterPageWords[base + 5u];

  VoxelBrick b;
  b.occMask          = uvec2(w0, w1);
  b.offsetVox        = vec3(float(w2 & 0x3Fu), float((w2 >> 6u) & 0x3Fu), float((w2 >> 12u) & 0x3Fu));
  b.boneId           = (w2 >> 18u) & 0xFFFu;
  // The skinned format places one word per brick immediately before the attributes.
  b.bindingWord = (w5>>31u)!=0u ? clusterPageWords[hdr.attrWordOff-hdr.brickCount+brickIdx] : 0xffffffffu;
  b.baseAlbedoSrgb   = vec3(float(w3 & 0xFFu), float((w3 >> 8u) & 0xFFu), float((w3 >> 16u) & 0xFFu)) * (1.0 / 255.0);
  b.baseOpenness     = float((w3 >> 24u) & 0xFFu) * (1.0 / 255.0);
  b.baseNormal       = pagedDecodeOctNormal8x2(w4 & 0xFFFFu);
  b.roughnessToksvig = float((w4 >> 16u) & 0xFFu) * (1.0 / 255.0);
  b.albedoSpread     = float((w4 >> 24u) & 0xFFu) * (1.0 / 255.0);
  b.attrStart        = w5 & 0xFFFFu;
  return b;
  }

// The cluster pool is capped at 2 GiB. Tag word addresses in transit so
// projected bricks and shadow varyings can carry the stride without growing.
const uint VOXEL_AXIS_TAG = 0x80000000u;
uint voxelSurfaceAddress(uint address, uint words) {
  return words==0u ? 0u : (words==2u ? address | VOXEL_AXIS_TAG : address);
  }

// The source-area centroid and projected radius describe the occupied
// part of this cell. Clip to the current DDA segment so neighbouring
// cells and different motion groups keep independent ownership.
bool voxelSurfaceHit(uint start, uvec2 mask, uint bit, ivec3 cell,
                     vec3 origin, vec3 dir, float exitT, inout float t) {
  if(start==0u)
    return true;
  const bool oriented = (start & VOXEL_AXIS_TAG)!=0u;
  const uint addr = (start & ~VOXEL_AXIS_TAG) + (voxelRank(mask,bit) << uint(oriented));
  const uint code = clusterPageWords[addr] >> 16u;
  const vec3 center = (vec3((uvec3(code)>>uvec3(0,4,8))&15u)+0.5)*(1.0/16.0);
  float radius = float((code>>12u)+1u)*(1.0/24.0);
  vec3 q = center - ((origin+dir*t)-vec3(cell));
  if(oriented) {
    const uint axisCode = clusterPageWords[addr+1u];
    if(axisCode!=0u) {
      // Map the ellipsoid (2r, r/2, r/2) to a sphere of radius r/2.
      // Transform both vectors so t remains in the original cell segment.
      const vec3 axis = i_octahedral_32(axisCode);
      q -= axis*(0.75*dot(axis,q));
      dir -= axis*(0.75*dot(axis,dir));
      radius *= 0.5;
      }
    }
  const float inv = 1.0/dot(dir,dir);
  const float h = dot(q,dir)*inv;
  const vec3 radial = q-dir*h;
  const float d = radius*radius-dot(radial,radial);
  if(d<0.0)
    return false;
  const float halfSpan = sqrt(d*inv);
  const float first = t+max(0.0,h-halfSpan);
  if(h+halfSpan<0.0 || first>exitT)
    return false;
  t = first;
  return true;
  }

void pagedPullVoxelAttr(const VoxelClusterHeader hdr, const VoxelBrick b, const uint vIdx,
                        out vec3 localNrm, out vec3 albedoSrgb, out float openness) {
  if(!voxelBitOccupied(b.occMask, vIdx)) {
    localNrm   = b.baseNormal;
    albedoSrgb = b.baseAlbedoSrgb;
    openness   = b.baseOpenness;
    return;
    }
  const uint idx   = b.attrStart + voxelRank(b.occMask, vIdx);
  const uint word  = clusterPageWords[hdr.attrWordOff + (hdr.surfaceWords!=0u ? idx*hdr.surfaceWords : (idx >> 1u))];
  const uint shift = hdr.surfaceWords==0u && (idx & 1u) != 0u ? 16u : 0u;
  const uint attr  = (word >> shift) & 0xFFFFu;

  localNrm = voxelDecodeOctNormal4x2(attr & 0xFFu);
  const float deltaNorm = float(int((attr >> 8u) & 0xFu) - 8) * (1.0 / 7.0);
  openness = float((attr >> 12u) & 0xFu) * (1.0 / 15.0);

  if(b.albedoSpread > 1e-4) {
    const vec3  baseLin  = voxelSrgbToLinear(b.baseAlbedoSrgb);
    const float baseLuma = max(dot(baseLin, vec3(0.2126, 0.7152, 0.0722)), 1e-4);
    const float targetL  = clamp(baseLuma + deltaNorm * b.albedoSpread, 0.0, 1.0);
    const vec3  adjLin   = clamp(baseLin * (targetL / baseLuma), vec3(0.0), vec3(1.0));
    albedoSrgb = voxelLinearToSrgb(adjLin);
    } else {
    albedoSrgb = b.baseAlbedoSrgb;
    }
  }

#if defined(VIS_TREE_HAS_POSE_BUFFERS)
mat4x3 voxelComposeWorldMat(const mat4x3 instMat, const bool hasInst,
                            const uint rigPoseRef, const uint boneId, const bool previous) {
  mat4x3 wMat = hasInst ? instMat : mat4x3(1.0);
  if(rigPoseRef == 0u || boneId == VOXEL_NO_BONE)
    return wMat;
  const uint rigIdx = rigPoseRef - 1u;
  if(rigIdx >= treePoseMeta.length())
    return wMat;
  const uvec4 meta = treePoseMeta[rigIdx];
  const uint poseBase = previous ? meta.y : meta.x;
  if(poseBase == TREE_INVALID_POSE || meta.z == 0u)
    return wMat;
  const TreePose p = visPullTreePose(poseBase + min(boneId, meta.z - 1u));
  mat4x3 bMat;
  bMat[0] = vec3(p.x.x, p.y.x, p.z.x);
  bMat[1] = vec3(p.x.y, p.y.y, p.z.y);
  bMat[2] = vec3(p.x.z, p.y.z, p.z.z);
  bMat[3] = vec3(p.x.w, p.y.w, p.z.w);
  mat4x3 outMat;
  outMat[0] = wMat * vec4(bMat[0], 0.0);
  outMat[1] = wMat * vec4(bMat[1], 0.0);
  outMat[2] = wMat * vec4(bMat[2], 0.0);
  outMat[3] = wMat * vec4(bMat[3], 1.0);
  return outMat;
  }
#endif

#endif
