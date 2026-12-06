#ifndef CLUSTER_LOD_GLSL
#define CLUSTER_LOD_GLSL

// For an instanced mesh the transition records are in object space. The maximum absolute row sum of the
// linear transform's Gram matrix bounds the squared scale even when the instance stretches or shears.
float clusterLodScale(mat4x3 mat) {
  vec3 lengthsSq = vec3(dot(mat[0], mat[0]), dot(mat[1], mat[1]), dot(mat[2], mat[2]));
  vec3 products = abs(vec3(dot(mat[0], mat[1]), dot(mat[1], mat[2]), dot(mat[2], mat[0])));
  vec3 rowSums = lengthsSq + products + products.zxy;
  return sqrt(max(max(rowSums.x, rowSums.y), rowSums.z));
  }

#if defined(CLUSTER_LOD_CUT_WRITE)

struct ClusterLevel {
  vec4 bounds;
  vec4 parentBounds;
  float errorCm;
  float parentErrorCm;
  uint level;
  uint flags;
  };

layout(binding = L_ClusterLevelIndex, std430) readonly buffer ClusterLevelIndices { uint clusterLevelIndex[]; };
layout(binding = L_ClusterLevel, std430) readonly buffer ClusterLevels { ClusterLevel clusterLevels[]; };

// Match ClusterLod::projectError, including the order of float operations.
float clusterProjectError(vec4 sphere, float errorCm) {
  precise vec3 offset = sphere.xyz - push.lodCamera.xyz;
  precise float distanceSq = offset.x*offset.x + offset.y*offset.y + offset.z*offset.z;
  precise float nearDistance = max(sqrt(distanceSq) - sphere.w, 1.0);
  precise float scale = 0.5 * abs(push.lodProjection) * push.lodHeight;
  precise float errorPx = errorCm / nearDistance * scale;
  return errorPx;
  }

// Check the infinite error from a far-plane intersection separately for backends using fast math.
bool clusterLodClipsFar(vec4 sphere) {
  if(push.lodCamera.w <= 0.0)
    return false;
  precise vec3 offset = sphere.xyz - push.lodCamera.xyz;
  const vec3 forward = push.lodForwardAndGuard.xyz;
  precise float depth = offset.x*forward.x + offset.y*forward.y + offset.z*forward.z;
  const float guard = push.lodForwardAndGuard.w;
  return depth + sphere.w >= push.lodCamera.w - guard && depth - sphere.w <= push.lodCamera.w + guard;
  }

bool clusterLodEvaluate(uint clusterId, uint instanceId, out uint level) {
  level = 0u;
  if(clusterId >= clusterLevelIndex.length())
    return true;

  const uint index = clusterLevelIndex[clusterId];
  if(index == 0u)
    return true;
  ClusterLevel record = clusterLevels[index-1u];
  if((record.flags & 1u) == 0u)
    return true;

  level = record.level + 1u; // zero is reserved for a cluster without hierarchy
  const bool leaf = record.level == 0u;
  // A degenerate view (height <= 0, projection == 0, NaN) or threshold <= 0 safely draws only level 0.
  if(!(push.lodHeight > 0.0) || !(abs(push.lodProjection) > 0.0) || !(push.lodPx > 0.0))
    return leaf;
  // The recorded sentinel is positive infinity. Test its bits on backends that compile with fast math.
  const uint infinity = 0x7f800000u;
  const bool terminal = floatBitsToUint(record.parentErrorCm) == infinity;
  if(floatBitsToUint(push.lodPx) == infinity)
    return terminal;

  if(instanceId != 0xffffffffu) {
    const mat4x3 mat = pullInstance(instanceId).mat;
    const float scale = clusterLodScale(mat);
    record.bounds = vec4(mat * vec4(record.bounds.xyz, 1.0), record.bounds.w * scale);
    record.parentBounds = vec4(mat * vec4(record.parentBounds.xyz, 1.0), record.parentBounds.w * scale);
    record.errorCm *= scale;
    record.parentErrorCm *= scale;
    }

  const bool ownAcceptable = leaf || (clusterProjectError(record.bounds, record.errorCm) <= push.lodPx &&
                                      !clusterLodClipsFar(record.bounds));
  return ownAcceptable && (terminal || clusterProjectError(record.parentBounds, record.parentErrorCm) > push.lodPx ||
                           clusterLodClipsFar(record.parentBounds));
  }

#elif !defined(CLUSTER_LOD_SCALE_ONLY)

// One word per cluster selected once per frame by cluster_lod_cut.comp:
// 0 = culled by the LOD cut, 1 = visible without hierarchy (level 0), N+2 = visible at hierarchy level N (level N+1).
layout(binding = L_ClusterCut, std430) readonly buffer ClusterCut { uint clusterCut[]; };

bool clusterLodVisible(uint clusterId, out uint level) {
  level = 0u;
  if(clusterId >= clusterCut.length())
    return true;
  const uint cut = clusterCut[clusterId];
  if(cut == 0u)
    return false;
  level = cut - 1u;
  return true;
  }

#endif

#endif
