#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_control_flow_attributes : enable
#ifdef VOXEL_STATS
#extension GL_ARB_gpu_shader_int64 : require
#extension GL_EXT_shader_atomic_int64 : require
#endif

#include "common.glsl"
#include "scene.glsl"
#include "virtual_shadow/vsm_common.glsl"

#if !defined(GL_VERTEX_SHADER)
#extension GL_EXT_mesh_shader : enable
// 16 bricks per workgroup -> <= 64 vertices and <= 32 primitives (portable on Vulkan & Apple Metal).
// Each voxel cluster-page pair (<= 64 bricks) uses 4 workgroups (sub = 0..3); sparse clusters exit early.
layout(local_size_x = 16) in;
layout(triangles, max_vertices = 64, max_primitives = 32) out;
#endif

// Nanite Voxels Stage V3 — Depth-only VSM Rasterizer (Sun Ortho + Omni Projective) for 4x4x4 voxel bricks.
// Dual-compiled as -S vert (MS=0 fallback) and -S mesh (MS=1 primary).
layout(binding = 0, std140) uniform           UboScene          { SceneDesc     scene;              };
layout(binding = 1, std430) readonly  buffer  VsmVoxelClBuf     { uvec4         vsmVoxelClusters[]; };
layout(binding = 2, std430) readonly  buffer  Mem               { uint          instanceMem[];      };
layout(binding = 3, std140) readonly  buffer  Bbo               { Bucket        bucket[];           };
layout(binding = 4, std430) readonly  buffer  PoolWordsBuf      { uint          clusterPageWords[]; };
layout(binding = 5, std430) readonly  buffer  PagesBuf          { VsmHeader header; uint pageList[]; } vsm;
layout(binding = 6, std430) readonly  buffer  LightsBuf         { LightSource   lights[];           };
layout(binding = 7, std430) readonly  buffer  TreePoseMetaBuf   { uvec4         treePoseMeta[];     };
layout(binding = 8, std430) readonly  buffer  TreePoseBuf       { vec4          treePosesRaw[];     };
#if !defined(GL_VERTEX_SHADER)
layout(binding = 9, std430) readonly  buffer  VsmVoxelIndBuf    { uint          vsmVoxelInd[];      };
#endif

struct Vertex {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  uint color;
  };

#define MESH_TYPE 1
#define T_LANDSCAPE 0
#define T_OBJ 1
#include "materials/cluster_page_decode.glsl"
#define VIS_TREE_HAS_POSE_BUFFERS 1
#include "materials/vis_tree_deform.glsl"
#include "materials/cluster_voxel_decode.glsl"
#define SHOOT_BINDING 10
#include "materials/shoot_density.glsl"

Instance pullInstance(uint i) {
  i *= 16u;
  Instance ret;
  ret.mat[0][0]   = uintBitsToFloat(instanceMem[i + 0u]);
  ret.mat[0][1]   = uintBitsToFloat(instanceMem[i + 1u]);
  ret.mat[0][2]   = uintBitsToFloat(instanceMem[i + 2u]);
  ret.mat[1][0]   = uintBitsToFloat(instanceMem[i + 3u]);
  ret.mat[1][1]   = uintBitsToFloat(instanceMem[i + 4u]);
  ret.mat[1][2]   = uintBitsToFloat(instanceMem[i + 5u]);
  ret.mat[2][0]   = uintBitsToFloat(instanceMem[i + 6u]);
  ret.mat[2][1]   = uintBitsToFloat(instanceMem[i + 7u]);
  ret.mat[2][2]   = uintBitsToFloat(instanceMem[i + 8u]);
  ret.mat[3][0]   = uintBitsToFloat(instanceMem[i + 9u]);
  ret.mat[3][1]   = uintBitsToFloat(instanceMem[i + 10u]);
  ret.mat[3][2]   = uintBitsToFloat(instanceMem[i + 11u]);
  ret.fatness     = uintBitsToFloat(instanceMem[i + 12u]);
  ret.animPtr     = instanceMem[i + 13u];
  ret.deformPtr   = instanceMem[i + 14u];
  ret.deformCount = instanceMem[i + 15u];
  return ret;
  }

struct BrickQuad {
  bool  valid;
  vec2  qMin;
  vec2  qMax;
  float maxZ;
  vec3  depthPlane;
  float fastDepth;
  uint  brickInfo;
  // Sun only: ray origin in brick space at the quad's centre, its change per atlas NDC, direction.
  vec3  rayOrig;
  mat2x3 raySlope;
  vec3  rayDir;
  uvec3 cells; // occupancy or field region, first surface word
  };

vec3 rayOrigin(BrickQuad q, vec2 pos) {
  return q.rayOrig + q.raySlope*(pos-0.5*(q.qMin+q.qMax));
  }

// The sun sees a parallelepiped. Its most front-facing pair of planes
// bounds Z for every texel, including after clipping the quad to a page.
// Store the slope in atlas NDC and the intercept at the projected centre.
vec3 fieldDepthPlane(vec3 x, vec3 y, vec3 z, vec3 radius, float scale) {
  vec3 n = cross(x,y);
  const vec3 a = cross(y,z), b = cross(z,x);
  if(abs(a.z)>abs(n.z)) n = a;
  if(abs(b.z)>abs(n.z)) n = b;
  if(abs(n.z)<1e-20)
    return vec3(0.0,0.0,radius.z);
  const vec2 slope = -n.xy/n.z;
  const vec3 residual = vec3(x.z,y.z,z.z) - slope*mat3x2(x.xy,y.xy,z.xy);
  // Account for atlas coordinate rounding and subpixel vertex snapping.
  const vec2 g = slope/scale;
  const float guard = 1e-6 + dot(abs(g),vec2(2e-6));
  const float height = dot(abs(residual),vec3(0.5))+guard;
  return height<radius.z ? vec3(g,height) : vec3(0.0,0.0,radius.z);
  }

float vertexDepth(BrickQuad q, vec2 pos) {
  return q.depthPlane.z + dot(q.depthPlane.xy,pos-0.5*(q.qMin+q.qMax));
  }

BrickQuad projectVoxelBrickVsm(const uvec4 cl, const VoxelClusterHeader hdr,
                               const mat4x3 instMat, const bool hasInst,
                               const uint rigPoseRef, const uint brickIdx) {
  BrickQuad q;
  q.valid     = false;
  q.qMin      = vec2(0.0);
  q.qMax      = vec2(0.0);
  q.maxZ      = 0.0;
  q.depthPlane = vec3(0.0);
  q.fastDepth = 0.0;
  q.brickInfo = brickIdx & 0x3Fu;
  q.rayOrig   = vec3(0.0);
  q.raySlope  = mat2x3(0.0);
  q.rayDir    = vec3(0.0);
  q.cells     = uvec3(0u);

  if(brickIdx >= hdr.brickCount)
    return q;

  const uint  shadowPageId = cl.w & 0x1FFFu;
  const uint  data         = vsm.pageList[shadowPageId];
  const ivec2 sz           = unpackVsmPageSize(data);
  if(data == 0u || sz.x <= 0 || sz.y <= 0)
    return q;

  vec3 brickOrigin, size;
  mat3 basis;
  uvec2 mask;
  const uint surfaceStart = rasterBox(cl.y,hdr,brickIdx,instMat,hasInst,rigPoseRef,brickOrigin,basis,size,mask);
  if(mask==uvec2(0u))
    return q;
  const vec3 cellOrigin = brickOrigin; // crownProjection() moves the projected box only
  const bool crown = crownProjection(cl.y,hdr,mask,basis,brickOrigin,size);
  const vec3 eX = basis[0]*size.x;
  const vec3 eY = basis[1]*size.y;
  const vec3 eZ = basis[2]*size.z;

  const vec2  pageId     = vec2(unpackVsmPageId(shadowPageId));
  const float invPerRow  = 1.0 / float(VSM_PAGE_PER_ROW);
  const vec2  pageNdcMin = (pageId * invPerRow) * 2.0 - 1.0;
  const vec2  pageNdcMax = ((pageId + vec2(sz)) * invPerRow) * 2.0 - 1.0;

  vec2  mn          = vec2(1e30);
  vec2  mx          = vec2(-1e30);
  float zHi         = -1e30;
  float zLo         =  1e30;
  uint  behindCount = 0u;

  if(vsmPageIsOmni(data)) {
    const uvec2       light     = unpackLightId(data);
    const LightSource lx        = lights[light.x];
    const float       sRange    = lx.shadowRange > 0.0 ? lx.shadowRange : lx.range;
    const float       zNearNorm = max(0.03, scene.vsmLampNear / max(sRange, 1e-4));
    vec2 faceMin = vec2(1e30);
    vec2 faceMax = vec2(-1e30);
    for(uint cm = 0u; cm < 8u; ++cm) {
      vec3 wp = brickOrigin;
      if((cm & 1u) != 0u) wp += eX;
      if((cm & 2u) != 0u) wp += eY;
      if((cm & 4u) != 0u) wp += eZ;
      const vec3 fPos = vsmMapDirToFace((wp - lx.pos) / max(sRange, 1e-4), light.y);
      faceMin = min(faceMin, fPos.xy);
      faceMax = max(faceMax, fPos.xy);
      if(fPos.z <= zNearNorm) {
        ++behindCount;
        zHi = 1.0;
        continue;
        }
      const vec4  p4       = vsmApplyProjective(fPos);
      const vec2  ndcXY    = p4.xy / p4.w;
      const float ndcZ     = p4.z / p4.w;
      const vec2  localP   = (ndcXY * 0.5 + 0.5) * vec2(sz);
      const vec2  atlasNdc = ((localP + pageId) * invPerRow) * 2.0 - 1.0;
      mn  = min(mn, atlasNdc);
      mx  = max(mx, atlasNdc);
      zHi = max(zHi, ndcZ);
      zLo = min(zLo, ndcZ);
      }
    if(behindCount == 8u)
      return q;
    if(behindCount > 0u) {
      // Every new vertex from clipping an edge lies inside the original XY bounds.
      // At the near plane all those vertices have the same perspective divisor.
      const vec2 nearMin = (faceMin / zNearNorm * 0.5 + 0.5) * vec2(sz);
      const vec2 nearMax = (faceMax / zNearNorm * 0.5 + 0.5) * vec2(sz);
      mn = min(mn, ((nearMin + pageId) * invPerRow) * 2.0 - 1.0);
      mx = max(mx, ((nearMax + pageId) * invPerRow) * 2.0 - 1.0);
      zHi = 1.0;
      zLo = min(zLo, 0.0);
      }
    } else {
    const ivec3 page    = unpackVsmPageInfo(data);
    const float invScale = 1.0 / float(1u << page.z);
    const vec2  mipBias = vsmMipPageBias(page.z, scene.vsmPageOrigin) - vec2(page.xy);
    // Orthographic projection is affine. Centre and half-extent give the
    // exact extrema of all eight corners, also for a skewed placement.
    const vec3 c = (scene.viewProject * vec4(brickOrigin+0.5*(eX+eY+eZ),1.0)).xyz;
    const mat3 sun = mat3(scene.viewProject);
    const vec3 x = sun*eX, y = sun*eY, z = sun*eZ;
    const vec3 r = 0.5*(abs(x)+abs(y)+abs(z));
    const vec2 localP = (c.xy*invScale*0.5+0.5)*float(VSM_PAGE_TBL_SIZE)+mipBias;
    const vec2 atlas = (localP+pageId)*(2.0*invPerRow)-1.0;
    const vec2 radius = r.xy*(invScale*float(VSM_PAGE_TBL_SIZE)*invPerRow);
    mn = atlas-radius;
    mx = atlas+radius;
    zHi = c.z+r.z;
    zLo = c.z-r.z;
    if(isShootId(cl.y)) {
      q.depthPlane = fieldDepthPlane(x,y,z,r,invScale*float(VSM_PAGE_TBL_SIZE)*invPerRow);
      q.depthPlane.z += c.z;
      }
    }

  if(zHi <= 0.0 || mx.x <= pageNdcMin.x || mx.y <= pageNdcMin.y || mn.x >= pageNdcMax.x || mn.y >= pageNdcMax.y)
    return q;

  // Conservative 0.5-texel pad clamped strictly inside this VSM page's atlas rectangle so sub-texel
  // distant bricks never drop between texel centers and never bleed into neighbor pages.
  const float halfTexelNdc = 1.0 / float(VSM_PAGE_PER_ROW * VSM_PAGE_SIZE);
  const float pad = (isShootId(cl.y) || crown) ? 0.02*halfTexelNdc : halfTexelNdc;
  const vec2  qMin         = clamp(mn - vec2(pad), pageNdcMin, pageNdcMax);
  const vec2  qMax         = clamp(mx + vec2(pad), pageNdcMin, pageNdcMax);
  if(qMax.x <= qMin.x || qMax.y <= qMin.y)
    return q;

  const vec2  rawTexels = (mx - mn) * (0.5 * float(VSM_PAGE_PER_ROW * VSM_PAGE_SIZE));
  const bool  isFast    = !crown && !isShootId(cl.y) && (behindCount == 0u) && (max(rawTexels.x, rawTexels.y) <= 2.2);
  const float maxZ      = clamp(zHi, 0.0, 1.0);
  const float midZ      = clamp(0.5 * (zHi + max(zLo, 0.0)), 0.0, maxZ);

  if(isShootId(cl.y) && !vsmPageIsOmni(data)) {
    const float side = float(VSM_PAGE_PER_ROW * VSM_PAGE_SIZE);
    // Reject rectangles between sample centres before they emit triangles.
    if(any(greaterThan(ceil(qMin*(0.5*side)-0.51),floor(qMax*(0.5*side)-0.49))))
      return q;
    q.depthPlane.z += dot(q.depthPlane.xy,0.5*((qMin-mn)+(qMax-mx)));
    const float span = dot(abs(q.depthPlane.xy),0.5*(qMax-qMin));
    // Do not clip or clamp individual corners: that could cut through
    // the true front face and violate the depth_less contract.
    if(q.depthPlane.z+span>1.0 || q.depthPlane.z-span<0.0)
      q.depthPlane = vec3(0.0,0.0,maxZ);
    } else {
    q.depthPlane = vec3(0.0,0.0,maxZ);
    }
  q.valid     = true;
  q.qMin      = qMin;
  q.qMax      = qMax;
  q.maxZ      = maxZ;
  q.fastDepth = midZ;
  q.brickInfo = (brickIdx & 0x3Fu) | (isFast ? 64u : 0u);
  if(!isFast && !vsmPageIsOmni(data)) {
    // The light is orthographic, so the ray's origin is affine over the quad. Invert the transform
    // once a brick instead of once a fragment.
    const mat3 brickToSun = mat3(scene.viewProject)*basis;
    if(abs(determinant(brickToSun))<1e-18) {
      q.valid = false;
      return q;
      }
    const mat3  inv   = inverse(brickToSun);
    const ivec3 page  = unpackVsmPageInfo(data);
    const float scale = float(1u << page.z);
    const vec2  local = (0.5*(qMin+qMax)*0.5+0.5)*float(VSM_PAGE_PER_ROW) - pageId;
    const vec2  uv    = (local + vec2(page.xy) - vsmMipPageBias(page.z, scene.vsmPageOrigin))/float(VSM_PAGE_TBL_SIZE);
    const vec3  from  = vec3((uv*2.0-1.0)*scale,1.0) - (scene.viewProject*vec4(cellOrigin,1.0)).xyz;
    const float slope = scale*float(VSM_PAGE_PER_ROW)/float(VSM_PAGE_TBL_SIZE);
    q.rayOrig   = inv*from;
    q.raySlope  = mat2x3(inv[0]*slope,inv[1]*slope);
    q.rayDir    = -inv[2];
    q.cells     = uvec3(mask,surfaceStart);
    q.brickInfo |= 128u | (isShootId(cl.y) ? 256u : 0u);
    }
  return q;
  }

#if defined(GL_VERTEX_SHADER)
out gl_PerVertex {
  invariant vec4 gl_Position;
  };
layout(location = 0) flat out uint  vPairIdx;
layout(location = 1) flat out uint  vBrickInfo;
layout(location = 2) flat out float vFastDepth;
layout(location = 3) flat out float vMaxZ;
layout(location = 4) out vec3       vRayOrig;
layout(location = 5) flat out vec3  vRayDir;
layout(location = 6) flat out uvec3 vCells;

void main() {
  const uint  pairIdx  = uint(gl_InstanceIndex);
  const uint  brickIdx = uint(gl_VertexIndex) / 6u;
  const uint  corner   = uint(gl_VertexIndex) - brickIdx * 6u;
  const uvec4 cl       = vsmVoxelClusters[pairIdx];

  const bool hasInst = (cl.x != 0xFFFFFFFFu);
  mat4x3 instMat = mat4x3(1.0);
  if(hasInst) {
    Instance obj = pullInstance(cl.x);
    if((bucket[cl.z].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
      applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
    instMat = obj.mat;
    }

  const VoxelClusterHeader hdr = rasterHeader(cl.y);
  const BrickQuad q = projectVoxelBrickVsm(cl, hdr, instMat, hasInst, cl.w >> 16u, brickIdx);
#ifdef VOXEL_STATS
  if(corner==0u && !vsmPageIsOmni(vsm.pageList[cl.w&0x1fffu]))
    rasterProjection(cl.y,brickIdx,hdr.brickCount,q.valid);
#endif
  if(!q.valid) {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
    vPairIdx    = 0u;
    vBrickInfo  = 0u;
    vFastDepth  = 0.0;
    vMaxZ       = 0.0;
    vRayOrig    = vec3(0.0);
    vRayDir     = vec3(0.0);
    vCells      = uvec3(0u);
    return;
    }

  const uint cIdx = (corner == 0u || corner == 3u) ? 0u :
                    (corner == 1u) ? 1u :
                    (corner == 2u || corner == 4u) ? 2u : 3u;
  const vec2 posXY = vec2(((cIdx == 1u || cIdx == 2u) ? q.qMax.x : q.qMin.x),
                          ((cIdx >= 2u)               ? q.qMax.y : q.qMin.y));
  gl_Position = vec4(posXY, vertexDepth(q,posXY), 1.0);
  vPairIdx    = pairIdx;
  vBrickInfo  = q.brickInfo;
  vFastDepth  = q.fastDepth;
  vMaxZ       = q.maxZ;
  vRayOrig    = rayOrigin(q,posXY);
  vRayDir     = q.rayDir;
  vCells      = q.cells;
  }
#else
out gl_MeshPerVertexEXT {
  invariant vec4 gl_Position;
  } gl_MeshVerticesEXT[];
layout(location = 0) flat out uint  vPairIdx[];
layout(location = 1) flat out uint  vBrickInfo[];
layout(location = 2) flat out float vFastDepth[];
layout(location = 3) flat out float vMaxZ[];
layout(location = 4) out vec3       vRayOrig[];
layout(location = 5) flat out vec3  vRayDir[];
layout(location = 6) flat out uvec3 vCells[];

shared uvec4  sCl;
shared mat4x3 sInstMat;
shared uint   sHasInst;
shared vec3   sOriginCm;
shared float  sVoxelSizeCm;
shared uint   sBrickCount;
shared uint   sBrickWordOff;
shared uint   sAttrWordOff;
shared uint   sSurface;
shared uint   sEmitCount;

void main() {
  const uint lane   = gl_LocalInvocationID.x;
  const uint grpIdx = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x;
  const uint pairIdx = grpIdx >> 2u;
  const uint sub     = grpIdx & 3u;

  if(pairIdx >= vsmVoxelInd[8]) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }

  if(lane == 0u) {
    const uvec4 cl = vsmVoxelClusters[pairIdx];
    sCl      = cl;
    sHasInst = (cl.x != 0xFFFFFFFFu) ? 1u : 0u;
    sInstMat = mat4x3(1.0);
    if(sHasInst != 0u) {
      Instance obj = pullInstance(cl.x);
      if((bucket[cl.z].flags & (BK_SKIN | BK_MORPH | BK_STRAND)) == 0u)
        applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
      sInstMat = obj.mat;
      }
    const VoxelClusterHeader hdr = rasterHeader(cl.y);
    sOriginCm     = hdr.originCm;
    sVoxelSizeCm  = hdr.voxelSizeCm;
    sBrickCount   = min(hdr.brickCount, 64u);
    sBrickWordOff = hdr.brickWordOff;
    sAttrWordOff  = hdr.attrWordOff;
    sSurface      = hdr.surfaceWords;
    sEmitCount    = 0u;
    }
  barrier();

  const uint brickBase = sub * 16u;
  if(brickBase >= sBrickCount) {
    SetMeshOutputsEXT(0u, 0u);
    return;
    }

  VoxelClusterHeader hdr;
  hdr.originCm     = sOriginCm;
  hdr.voxelSizeCm  = sVoxelSizeCm;
  hdr.brickCount   = sBrickCount;
  hdr.brickWordOff = sBrickWordOff;
  hdr.attrWordOff  = sAttrWordOff;
  hdr.surfaceWords = sSurface;

  const uint brickIdx = brickBase + lane;
  const BrickQuad q = projectVoxelBrickVsm(sCl, hdr, sInstMat, sHasInst != 0u, sCl.w >> 16u, brickIdx);
#ifdef VOXEL_STATS
  if(!vsmPageIsOmni(vsm.pageList[sCl.w&0x1fffu]))
    rasterProjection(sCl.y,brickIdx,hdr.brickCount,q.valid);
#endif
  uint mySlot = 0xFFFFFFFFu;
  if(q.valid)
    mySlot = atomicAdd(sEmitCount, 1u);
  barrier();

  const uint emitN = min(sEmitCount, 16u);
  SetMeshOutputsEXT(emitN * 4u, emitN * 2u);
  if(mySlot < emitN) {
    const uint vb = mySlot * 4u;
    const uint pb = mySlot * 2u;
    const vec2 corners[4] = vec2[4](
      vec2(q.qMin.x, q.qMin.y),
      vec2(q.qMax.x, q.qMin.y),
      vec2(q.qMax.x, q.qMax.y),
      vec2(q.qMin.x, q.qMax.y));
    [[unroll]] for(uint c = 0u; c < 4u; ++c) {
      gl_MeshVerticesEXT[vb + c].gl_Position = vec4(corners[c], vertexDepth(q,corners[c]), 1.0);
      vPairIdx[vb + c]   = pairIdx;
      vBrickInfo[vb + c] = q.brickInfo;
      vFastDepth[vb + c] = q.fastDepth;
      vMaxZ[vb + c]      = q.maxZ;
      vRayOrig[vb + c]   = rayOrigin(q,corners[c]);
      vRayDir[vb + c]    = q.rayDir;
      vCells[vb + c]     = q.cells;
      }
    gl_PrimitiveTriangleIndicesEXT[pb + 0u] = uvec3(vb + 0u, vb + 1u, vb + 2u);
    gl_PrimitiveTriangleIndicesEXT[pb + 1u] = uvec3(vb + 0u, vb + 2u, vb + 3u);
    }
  }
#endif
