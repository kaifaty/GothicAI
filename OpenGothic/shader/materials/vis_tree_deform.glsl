#ifndef VIS_TREE_DEFORM_GLSL
#define VIS_TREE_DEFORM_GLSL

#include "materials/foliage_tree.glsl"

// Shared tree wind deformation helpers for ClusterPagePool + VisBuffer (SW/HW/Resolve) + VSM (Nanite Phase 4.1).
// Supports both:
//   1) Skeletal wind poses from tree_pose.comp when ClusterFlagTreeSkin is set (packedSkin != 0xFFFFFFFFu)
//      and the instance has an active pose slot in treePoseMeta[];
//   2) Analytical wind (foliageMove: foliageTreeBend / foliageAutoBend / foliageBend) for non-rigged BK_FOLIAGE.
//
// Callers declaring VIS_TREE_HAS_POSE_BUFFERS must bind:
//   readonly buffer TreePoseMetaBuf { uvec4 treePoseMeta[]; };
//   readonly buffer TreePoseBuf     { TreePose treePoses[]; };

struct TreePose {
  vec4 x;
  vec4 y;
  vec4 z;
  };

const uint TREE_INVALID_POSE = 0xFFFFFFFFu;

vec3 treePoseMulPos(const TreePose p, const vec3 v) {
  const vec4 v4 = vec4(v, 1.0);
  return vec3(dot(p.x, v4), dot(p.y, v4), dot(p.z, v4));
  }

vec3 treePoseMulNrm(const TreePose p, const vec3 n) {
  const vec4 n4 = vec4(n, 0.0);
  return vec3(dot(p.x, n4), dot(p.y, n4), dot(p.z, n4));
  }

// Conservative runtime wind bound padding in world cm for culling passes (frustum / Hi-Z / VSM).
// Matches tree_hiz_bounds.glsl and FoliageTree::travel scaled by current distance fade.
float pagedFoliageWindPadWorld(const Bucket bx, const mat4x3 mat, const float objScale, const bool hasOfflineBounds) {
  if(hasOfflineBounds || (bx.flags & BK_FOLIAGE) == 0u)
    return 0.0;
  const uint fBits  = bx.foliage;
  const uint anchor = fBits >> 24u;
  const bool isBush = (anchor == FoliageAnchorBush);
  if(!isBush && (!foliageMoves(fBits) || scene.foliageWind.w <= 0.0))
    return 0.0;
  if(anchor == FoliageAnchorAuto && (scene.viewFlags2 & VF2_FOLIAGE_AUTO) == 0u)
    return 0.0;
  const vec3 fade = foliageTreeFade(fBits, bx.foliageReach, mat, scene.camPos, scene.foliageFade.x);
  if(fade.x <= 0.0)
    return 0.0;
  float localGrow = 0.0;
  if(isBush) {
    localGrow = foliageBushTravel(fBits, bx.foliageReach, fade);
    } else if(anchor == FoliageAnchorTree) {
    const float trunk  = 2.0 * (FoliageTreeLean + (FoliageTreeSwayCalm + FoliageTreeSwayWind) * (1.0 + FoliageTreeAcross));
    const float branch = FoliageTreeBranchReach * FoliageTreeBranchGive * FoliageTreeBranchTopK * (1.0 + FoliageTreeBranchGust);
    const float leaf   = FoliageTreeLeafMax * (FoliageTreeLeafUp + FoliageTreeLeafSide);
    localGrow = bx.foliageReach * foliagePackedWind(fBits) * (trunk * fade.x + branch * fade.y) +
                foliagePackedFlutter(fBits) * leaf * fade.z;
    } else if(anchor == FoliageAnchorAuto) {
    localGrow = (min(bx.foliageReach * 0.08, 22.0) * foliagePackedWind(fBits) +
                 4.5 * foliagePackedFlutter(fBits)) * fade.x;
    } else {
    localGrow = bx.foliageReach * (FoliageBendMaxTan + 0.15) * foliagePackedWind(fBits) +
                bx.foliageReach * 0.05 * foliagePackedFlutter(fBits);
    }
  return localGrow * objScale;
  }

#if defined(VIS_TREE_HAS_POSE_BUFFERS)
TreePose visPullTreePose(const uint idx) {
  const uint base = idx * 3u;
  return TreePose(treePosesRaw[base + 0u], treePosesRaw[base + 1u], treePosesRaw[base + 2u]);
  }

// Both bones of one binding, mixed. Posing is linear, so this equals mixing the posed results.
bool visMixedTreePose(const uint packedSkin, const uint rigPoseRef, const bool previous, out TreePose pose) {
  if(rigPoseRef == 0u || rigPoseRef - 1u >= treePoseMeta.length())
    return false;
  const uvec4 meta = treePoseMeta[rigPoseRef - 1u];
  const uint  base = previous ? meta.y : meta.x;
  if(base == TREE_INVALID_POSE || meta.z == 0u)
    return false;
  const uint     b0 = min(packedSkin & 0xFFFu, meta.z - 1u);
  const uint     b1 = min((packedSkin >> 12u) & 0xFFFu, meta.z - 1u);
  const float    w  = float(packedSkin >> 24u) / 255.0;
  const TreePose a  = visPullTreePose(base + b0);
  const TreePose b  = (b1 == b0) ? a : visPullTreePose(base + b1);
  pose = TreePose(mix(b.x,a.x,w), mix(b.y,a.y,w), mix(b.z,a.z,w));
  return true;
  }

void visDeformTreeVertex(inout vec3 localPos,
                         inout vec3 localNormal,
                         const uint vColor,
                         const uint packedSkin,
                         const Bucket bx,
                         const mat4x3 mat,
                         const uint rigPoseRef,
                         const bool previous) {
  if(packedSkin != 0xFFFFFFFFu) {
    TreePose pose;
    if(visMixedTreePose(packedSkin, rigPoseRef, previous, pose)) {
      localPos    = treePoseMulPos(pose, localPos);
      localNormal = treePoseMulNrm(pose, localNormal);
      }
    return;
    }

  if((bx.flags & BK_FOLIAGE) == 0u)
    return;
  const uint rawFol  = bx.foliage;
  const uint foliage = ((rawFol >> 24u) == FoliageAnchorAuto && (scene.viewFlags2 & VF2_FOLIAGE_AUTO) == 0u) ? 0u : rawFol;
  const bool isBush  = ((foliage >> 24u) == FoliageAnchorBush);
  if(!foliageMoves(foliage) && !isBush)
    return;
  const vec3 treeFade = foliageTreeFade(foliage, bx.foliageReach, mat, scene.camPos, scene.foliageFade.x);
  if(treeFade.x <= 0.0)
    return;
  const vec3 bushRestPos = localPos;
  if(foliageMoves(foliage)) {
    if(!previous) {
      const vec3 at = foliageFrontAt(mat[3].z, scene.foliageFront.xy, scene.foliageFrontK,
                                     scene.foliageWind, scene.foliageSwing);
      localPos = foliageMove(localPos, vColor, foliage, bx.foliageReach, mat,
                             vec4(scene.foliageWind.xy, at.x, scene.foliageWind.w), scene.foliagePhase,
                             vec4(scene.foliageSwing.x, at.y, at.z, 0.0),
                             scene.foliageFront.xy, scene.foliageFrontK, treeFade);
      } else {
      const vec3 at = foliageFrontAt(mat[3].z, scene.foliageFront.zw, scene.foliageFrontK,
                                     scene.foliageWindPrev, scene.foliageSwingPrev);
      localPos = foliageMove(localPos, vColor, foliage, bx.foliageReach, mat,
                             vec4(scene.foliageWindPrev.xy, at.x, scene.foliageWindPrev.w), scene.foliagePhasePrev,
                             vec4(scene.foliageSwingPrev.x, at.y, at.z, 0.0),
                             scene.foliageFront.zw, scene.foliageFrontK, treeFade);
      }
    }
  if(isBush) {
    const uint actorCnt = previous ? scene.foliageActorPrevCount : scene.foliageActorCount;
    if(actorCnt > 0u) {
      const float bushH = max(bx.foliageReach, 1e-3);
      const float u     = clamp(localPos.y / bushH, 0.0, 1.0);
      if(u > 0.0) {
        const vec3  wpos = mat * vec4(localPos, 1.0);
        const float h    = foliagePlaceHash(mat[3]);
        vec2 pushXZ = vec2(0.0);
        const uint n = min(actorCnt, uint(FOLIAGE_ACTORS_MAX));
        for(uint i = 0u; i < n; ++i) {
          const vec4 actor = previous ? scene.foliageActorsPrev[i] : scene.foliageActors[i];
          pushXZ += foliageBushActorPush(wpos, u, actor, bushRestPos, h);
          }
        localPos = foliageBushApplyPush(localPos, bushH, mat, pushXZ, treeFade.x);
        }
      }
    }
  }
#endif

#endif
