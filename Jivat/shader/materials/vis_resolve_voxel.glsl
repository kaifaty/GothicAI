#ifndef VIS_RESOLVE_VOXEL_GLSL
#define VIS_RESOLVE_VOXEL_GLSL

// Modular Nanite Voxel brick resolve path for Deferred VisBuffer Resolve (Stage 2B):
// Included ONLY when VIS_HAS_TREE_DEFORM is defined (VIS_RESOLVE_FOLIAGE, VIS_RESOLVE_HEAVY, unbinned).
void visResolveVoxel(const uvec4 clAct, const uint primId, const float zPix) {
  const uint instanceId     = clAct.x;
  const uint pagedMeshletId = clAct.y;
  const uint rigPoseRef = (clAct.w >> 8u);
  mat4x3 instMat     = mat4x3(1.0);
  mat4x3 prevInstMat = mat4x3(1.0);
  const bool hasInst = (instanceId != 0xFFFFFFFFu);
  if(hasInst) {
    Instance obj = pullInstance(instanceId);
    if((bucket[bucketId].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
      applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    instMat = obj.mat;
    if(scene.motionVectors != 0u) {
      prevInstMat = pullInstanceMatPrev(instanceId);
      if((bucket[bucketId].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
        applyPreviousWorldWind(prevInstMat, obj.deformPtr, obj.deformCount, scene.worldWindPrev);
      }
    }
  const bool field = isShootId(pagedMeshletId);
  const VoxelClusterHeader vHdr = rasterHeader(pagedMeshletId);
  const uint index = min(primId, max(vHdr.brickCount, 1u)-1u);
  VoxelBrick vBrk;
  mat4x3 curWMat;
  vec3 localCorner = vHdr.originCm;
  vec3 size = vec3(4.0);
  if(field) {
    curWMat = fieldWorld(pagedMeshletId,instMat,rigPoseRef,false);
    size = vec3(fieldXYZ(shootWords[vHdr.brickWordOff-3u]));
    } else {
    vBrk = pagedPullVoxelBrick(vHdr,index);
    curWMat = brickWorld(instMat,hasInst,rigPoseRef,vBrk,false);
    localCorner += vBrk.offsetVox*vHdr.voxelSizeCm;
    }
  const vec3   brickOriginW = curWMat * vec4(localCorner, 1.0);
  const mat3   basis        = mat3(curWMat[0] * vHdr.voxelSizeCm,
                                   curWMat[1] * vHdr.voxelSizeCm,
                                   curWMat[2] * vHdr.voxelSizeCm);
  const float  det          = determinant(basis);
  const mat3   invBasis     = (abs(det) > 1e-18) ? inverse(basis) : mat3(1.0);

  const vec2 ndc = (gl_FragCoord.xy / vec2(float(push.screenW), float(push.screenH))) * 2.0 - 1.0;
  // Use the same origin as traceBrickPixel for the cell and material.
  const bool relative = field || crownLayout(vHdr.brickWordOff,vHdr.attrWordOff,vHdr.brickCount);
  const mat4  invVP   = relative ? scene.viewProjectLwcInv : scene.viewProjectInv;
  const vec3  offset  = relative ? scene.camPos : vec3(0.0);
  const vec4  hitW4   = invVP * vec4(ndc, zPix, 1.0);
  const vec3  hitPos  = hitW4.xyz / hitW4.w;
  const vec3  hitW    = hitPos + offset;
  const vec4  farW4   = invVP * vec4(ndc, 1.0, 1.0);
  const vec3  rayDirW = (farW4.xyz / farW4.w) - hitPos;
  const vec3  rayDirB = invBasis * rayDirW;
  const float rdLen   = length(rayDirB);
  const vec3  nudgeB  = (rdLen > 1e-6) ? (rayDirB / rdLen) * 0.02 : vec3(0.0);
  const vec3  pBrick  = clamp(invBasis * (hitPos - (brickOriginW - offset)) + nudgeB, vec3(0.0), size-0.0001);
  const ivec3 cell    = ivec3(floor(pBrick));
  const uint  vIdx    = uint(cell.x) | (uint(cell.y) << 2u) | (uint(cell.z) << 4u);

  vec3  localNrm;
  vec3  albedoSrgb;
  float openness;
  float fieldRoughness = 1.0;
  vec3 worldNormal;
  if(field) {
    worldNormal = fieldNormal(pagedMeshletId,vHdr,pBrick,mat3(curWMat));
    const vec4 surface = fieldSurface(pagedMeshletId,vHdr,uvec3(cell),openness);
    albedoSrgb = surface.rgb;
    fieldRoughness = surface.a;
    } else {
    pagedPullVoxelAttr(vHdr,vBrk,vIdx,localNrm,albedoSrgb,openness);
    worldNormal = normalize(mat3(curWMat)*localNrm);
    }
  outDiffuse.rgb = albedoSrgb;
  outDiffuse.a   = 0.0;
  outNormal      = encodeNormal(worldNormal);

  vec2 vMotion = vec2(0.0);
  if(scene.motionVectors != 0u && hasInst) {
    const mat4x3 prevWMat = field ? fieldWorld(pagedMeshletId,prevInstMat,rigPoseRef,true) :
                                    brickWorld(prevInstMat,true,rigPoseRef,vBrk,true);
    const vec3   localHitCm = localCorner + pBrick * vHdr.voxelSizeCm;
    const vec3   prevHitW   = prevWMat * vec4(localHitCm, 1.0);
    const vec4   curClip    = scene.viewProject * vec4(hitW, 1.0);
    const vec4   prevStatic = scene.reprojectClip * curClip;
    const vec4   prevDelta  = scene.viewProjectPrev * vec4(prevHitW - hitW, 0.0);
    const float  w0 = prevStatic.w;
    const float  w1 = prevStatic.w + prevDelta.w;
    if(w0 > 0.0 && w1 > 0.0)
      vMotion = (prevDelta.xy * w0 - prevStatic.xy * prevDelta.w) / (w0 * w1) * 0.5;
    }
  outMotion = vMotion;

#if defined(MATERIAL_MAPS)
  const uint bFlagsV = bucket[bucketId].flags;
  outOrm = vec4(1.0, field ? fieldRoughness : vBrk.roughnessToksvig, 0.0, (bFlagsV & BK_MATERIAL_MAPS) != 0u ? 1.0 : 0.0);
  if((bFlagsV & BK_FOLIAGE) != 0u) {
    const uint  fBits   = bucket[bucketId].foliage;
    const bool  autoFol = (fBits >> 24u) == FoliageAnchorAuto;
    const float through = (!autoFol || (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) ? foliageTranslucency(fBits) : 0.0;
    if(through > 0.0) {
      outOrm.b     = through;
      outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
      }
    }
  if((bFlagsV & BK_CROWN) != 0u) {
    if((scene.viewFlags & VF_CROWN_MASK) != 0u) {
      outDiffuse.rgb = crownMask(openness, outOrm.b);
      } else if(outOrm.a > 0.5) {
      if(hasInst && (bucket[bucketId].extraFlags & BK2_BUSH_OPT)!=0u)
        outDiffuse.rgb *= foliageOptTintFactor(instMat[3], foliageOptTint(bucket[bucketId].dispFadePacked));
      outOrm.a     = gbufCrownShadeCode(crownShade(openness), (bucket[bucketId].extraFlags & BK2_CROWN_RAYS)!=0u);
      outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufCrownBit) / 255.0;
      }
    }
#else
  if((bucket[bucketId].flags & BK_FOLIAGE) != 0u && (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) {
    if(foliageTranslucency(bucket[bucketId].foliage) > 0.0)
      outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
    }
#endif
  }

#endif
