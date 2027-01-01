#ifndef VSM_CULL_GLSL
#define VSM_CULL_GLSL

// Bits 16..30 of the cut record. Keep a separate lamp bit and use the
// finer cut for mips 13..15, beyond the largest supported crown cell.
const uint VsmOmniLod = 1u << 14u;
const uint VsmAllLods = (VsmOmniLod << 1u)-1u;

// push.flags of the paged emit pass: the count pass went through the instances in batches and left one cut of them all.
// Leaves are searched again only if that cut overflowed.
const uint VsmBatchedCut = 1u << 24u;

uint vsmSunLodBit(int mip) {
  return 1u << uint(clamp(mip, 0, 13));
  }

// Orthographic projection, 2048 cm across at mip 0 (see vsmProjectSphere).
// Use exactly the same comparison on both sides of a replacement, even
// when a cluster straddles two pages. Lamps keep the camera cut.
// From mip 2 up the cut may be off by 1<<farTexels texels: those shadows are seen from afar. The two finest mips keep
// one texel for all receivers. Only loosen the far cut on distant cached
// crowns. Keep the one-texel reference and the eight-texel ceiling.
uint vsmCrownMask(float errorCm, uint passFlags, uint instanceFlags, bool refineLamps) {
  const uint budget = (passFlags>>VsmCrownTexels)&3u;
  const bool cached = ((passFlags>>12u)&3u)!=0u;
  const bool distant = cached && budget!=0u && (instanceFlags & VsmDistantCrown)!=0u;
  const float texels = errorCm * (float(VSM_CLIPMAP_SIZE) / 2048.0);
  // Number of powers of two strictly below texels. Taking the exponent
  // of its predecessor keeps an exact power of two on the coarse side.
  const uint prev = floatBitsToUint(max(1.0,texels))-1u;
  const uint count = min(14u,(prev >> 23u)-126u);
  const uint farTexels = min(3u,budget+uint(distant));
  return (refineLamps ? VsmOmniLod : 0u) | (((1u << count)-1u) & 3u) | ((1u << (count-min(count,farTexels)))-1u);
  }

// Legacy geometry only coarsens the camera cut. Keep 0/1 and lamps.

uint vsmRefineMask(float errorCm) {
  const float twoTexels = 2.0 * 2048.0 / float(VSM_CLIPMAP_SIZE);
  return VsmOmniLod | 3u | (errorCm > 4.0 * twoTexels ? 4u : 0u) | (errorCm > 8.0 * twoTexels ? 8u : 0u)
                         | (errorCm > 16.0 * twoTexels ? 16u : 0u) | (errorCm > 32.0 * twoTexels ? VsmOmniLod-32u : 0u);
  }

uint vsmPairBand(int mip) {
  return mip == 16 ? 6u : uint(min(mip, 5));
  }

// The tests of a sphere against the shadow pages, the same for a cluster (vsm_visibility_pass.comp) and for a meshlet
// of it (vsm_cull_meshlets.comp). Needs scene.glsl and vsm_common.glsl.

// The sphere in the sun's view: the box it covers in mip 0's [-1..1] and its farthest depth; false past the depth range
bool vsmProjectSphere(const mat4 viewProject, const vec4 sphere, out vec4 aabb, out float depthMax) {
  const vec3  c = (viewProject * vec4(sphere.xyz, 1)).xyz;
  const float R = sphere.w;

  const float smWidthInv = 1.0/(1024.0); // NOTE: from camera.cpp
  const float zScale     = 1.0/(10*5120.0);

  float Rz = R * zScale;
  if(c.z - Rz > 1 || c.z + Rz < 0)
    return false;

  float Rx = R * smWidthInv;
  float Ry = R * smWidthInv;
  aabb     = vec4(c.xy-vec2(Rx,Ry), c.xy+vec2(Rx,Ry));
  depthMax = c.z + Rz;
  return true;
  }

// The box of vsmProjectSphere in the units of the page table of a mip, aligned to the world page grid
vec4 vsmPageTableBox(vec4 aabb, uint mip, ivec2 pageOrigin) {
  aabb /= float(1u << mip);
  aabb = aabb*0.5+0.5; // [0..1]
  return aabb*VSM_PAGE_TBL_SIZE + vsmMipPageBias(int(mip), pageOrigin).xyxy;
  }

// The box in the units of the page table touches the entry's rect of sz pages at page.xy
bool vsmEntryOverlap(vec4 aabb, const ivec3 page, const ivec2 sz) {
  aabb -= page.xyxy;
  if(aabb.z < 0 || sz.x <= aabb.x)
    return false;
  if(aabb.w < 0 || sz.y <= aabb.y)
    return false;
  return true;
  }

// In the orthographic sun view the wind-expanded sphere projects to a disk.
// Reject pages touching only a corner of its box, allowing half a texel for rounding.
bool vsmClusterPageOverlap(vec4 sunAabb, ivec3 page, ivec2 sz, ivec2 pageOrigin, bool treeTriangles, bool voxels) {
  const vec4 box = vsmPageTableBox(sunAabb, uint(page.z), pageOrigin);
  if(!vsmEntryOverlap(box, page, sz))
    return false;
  if(!voxels && (!treeTriangles || page.z > 1))
    return true;
  const vec2 center = (box.xy + box.zw) * 0.5 - vec2(page.xy);
  const vec2 delta  = center - clamp(center, vec2(0.0), vec2(sz));
  const vec2 extent = box.zw - box.xy;
  const float r = max(extent.x, extent.y) * 0.5 + 0.5 / float(VSM_PAGE_SIZE);
  return dot(delta, delta) <= r * r;
  }

// A face of a lamp's cube in the face's frame (vsmMapDirToFace): the sphere at pos of radius r is inside its frustum
bool vsmFrustumOmniTest(vec3 pos, float r) {
  const vec3  plane[] = {vec3(0,-1,1),  vec3(0,+1,1), vec3(-1,0,1), vec3(+1,0,1)};
  const float scale   = 1.41421356237; //sqrt(2);

  [[unroll]]
  for(int i=0; i<4; ++i) {
    if(dot(pos, plane[i]) < -r*scale)
      return false;
    }
  return true;
  }

// The sphere is in the lamp's range and inside its face
bool vsmOmniFaceTest(const vec4 sphere, const vec3 lightPos, const float range, const uint face) {
  const vec3  dvec = sphere.xyz - lightPos;
  const float r    = sphere.w   + range;
  if(dot(dvec,dvec) > r*r)
    return false;
  return vsmFrustumOmniTest(vsmMapDirToFace(dvec, face), sphere.w);
  }

#endif
