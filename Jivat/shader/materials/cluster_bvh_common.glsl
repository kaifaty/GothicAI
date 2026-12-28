#ifndef CLUSTER_BVH_COMMON_GLSL
#define CLUSTER_BVH_COMMON_GLSL

const uint CLUSTER_PAGE_FLAG_BIT = 0x80000000u;
const uint CLUSTER_PAGE_WORDS    = 16384u;
const uint NO_LOCAL_GROUP        = 0xFFFFu;
const uint INVALID_INDEX         = 0xFFFFFFFFu;
const uint INFINITY_BITS         = 0x7F800000u;
const uint BVH_LEAF_BIT          = 0x80000000u;

struct PagedInstance {
  uint assetId;
  uint instanceId;
  uint bucketId;
  uint commandId;
  uint materialIndex;
  uint bvhRootNode;
  uint pageTableOffset;
  uint groupOffset;
  uint pageCount;
  uint rootPageCount;
  uint flags;      // bit0=active, bit1=landscape, bit2=shadowOnly, bit3=visBufferEligible, bit4=vsmDynamic, bit5=offlineWindBounds, bit6=merged, bit7=hasVoxels
  uint rigPoseRef; // 0=none, 1+jobIdx -> treePoseMeta[jobIdx]
  };

struct BvhChild {
  vec4  bounds;
  vec4  lodBounds;
  float minOwnErrorCm;
  float maxParentErrorCm;
  uint  childIndex;
  uint  flagsAndCount;
  };

struct BvhNode {
  BvhChild children[4];
  };

// Only the camera pass reports page usage for streaming. Scalar members keep
// the std430 stride at 12 bytes in VSM and 16 bytes in the camera pass.
struct VisibleLeaf {
  uint instanceId;
  uint slotAndStart;
  uint count;
#ifndef VSM
  uint globalPage;
#endif
  };

struct VsmCutCluster {
  uint pagedInstIdx;
  uint pagedMeshletId;
  uint reserved0;
  uint reserved1; // bits 0..15 command, 16..20 shadow LOD mask, 31 voxel
  vec4 bounds;
  };

layout(push_constant, std430) uniform UboPush {
  uint  instCount;
  float znear;
  float lodPx;
  float lodProjection;
  float lodHeight;
  uint  flags;       // bit0=emitFeedback (VSM: emit), bit1=lodDebug, bit2=useHistory, bit3=mainOrHiZ, bit4=ordered, bit5=vsmDirectEmit, bit6=routeVis, bit7=routeSw, bit8=skipVis, bit9=visOnly, bit10=prevHiZ, bit11=disp, bits12..13=vsmCasterMask, bit14=hideStatic, bit15=hideLandscape, bit16=routeVoxels, bit17=vsmVoxelLod, bit18=vsmPairStats
  uint  instOffset;  // first index in ownerInstIds[] for this owner/chunk
  uint  pairCap;     // VSM pair cap (unused outside VSM)
  vec4  lodCamera;
  vec4  lodForwardAndGuard;
  uint  maxGroupsX;
  float swThresholdPx;
  float atSwThresholdPx;
  uint  pad2;
  } push;

float pagedProjectError(vec4 sphere, float errorCm) {
  precise vec3 offset = sphere.xyz - push.lodCamera.xyz;
  precise float distanceSq = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
  precise float nearDistance = max(sqrt(distanceSq) - sphere.w, 1.0);
  precise float scale = 0.5 * abs(push.lodProjection) * push.lodHeight;
  precise float errorPx = errorCm / nearDistance * scale;
  return errorPx;
  }

bool pagedClipsFar(vec4 sphere) {
  if(push.lodCamera.w <= 0.0)
    return false;
  precise vec3 offset = sphere.xyz - push.lodCamera.xyz;
  const vec3 forward = push.lodForwardAndGuard.xyz;
  precise float depth = offset.x * forward.x + offset.y * forward.y + offset.z * forward.z;
  const float guard = push.lodForwardAndGuard.w;
  return depth + sphere.w >= push.lodCamera.w - guard && depth - sphere.w <= push.lodCamera.w + guard;
  }

vec4 mergeBoundingSpheres(vec4 a, vec4 b) {
  if(a.w < 0.0)
    return b;
  if(b.w < 0.0)
    return a;
  const vec3 diff = b.xyz - a.xyz;
  const float d = length(diff);
  if(d + b.w <= a.w)
    return a;
  if(d + a.w <= b.w)
    return b;
  const float newR = 0.5 * (a.w + d + b.w);
  const float t = (d > 1e-6) ? ((newR - a.w) / d) : 0.0;
  return vec4(a.xyz + diff * t, newR * 1.0001);
  }

#endif
