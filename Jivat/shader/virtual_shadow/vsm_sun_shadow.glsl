#ifndef VSM_SUN_SHADOW_GLSL
#define VSM_SUN_SHADOW_GLSL

#extension GL_EXT_control_flow_attributes : enable

#include "virtual_shadow/vsm_common.glsl"

// The sun from the virtual shadow map, for the deferred sun (direct_light.frag) and the forward pass (water,
// translucent meshes, particles: materials/main.frag) alike.
// The page and mip as vsm_mark_pages.comp picks them; a point no page was marked for (forward geometry marks none,
// or the pool overflowed) takes the next coarser mip that has one, up to four steps. Then a 4x4 texel tent
// (a 3-texel box over bilinear weights, as the cascades' four gathers) in virtual texels, each texel through the
// page table. The receiver's depth at every texel centre comes from its plane, so the filter does not shadow
// the surface by itself on slopes; a texel whose page is missing takes the centre's answer.

int vsmSunLod(vec2 dx, vec2 dy, float bias) {
  float px     = dot(dx, dx);
  float py     = dot(dy, dy);
  float minLod = 0.5 * log2(min(px, py));
  return max(0, int(minLod + bias));
  }

// texel of the virtual clipmap 'mip' (0..VSM_CLIPMAP_SIZE): stored depth, or -1 where no page holds it
float vsmSunTexel(ivec2 tx, int mip, in utexture3D pageTbl, in texture2D pageData) {
  if(any(lessThan(tx, ivec2(0))) || any(greaterThanEqual(tx, ivec2(VSM_CLIPMAP_SIZE))))
    return -1;
  const uint pageD = texelFetch(pageTbl, ivec3(tx/VSM_PAGE_SIZE, mip), 0).x;
  if(pageD==0)
    return -1;
  const ivec2 at = unpackVsmPageId(pageD >> 16u)*VSM_PAGE_SIZE + (tx%VSM_PAGE_SIZE);
  return texelFetch(pageData, at, 0).x;
  }

vec2 vsmSunTexelPos(vec2 shPos, int mip, ivec2 pageOrigin) {
  return vsmSunPagePos(shPos, mip, pageOrigin)*float(VSM_PAGE_SIZE) - 0.5;
  }

// shPos0: the receiver in the shadow space of shadowMat; shPosDx, shPosDy: its neighbours one pixel aside;
// planeN: the receiver plane's normal in shadowMat's world space. 1 lit, 0 in shadow.
float vsmSunShadow(const vec3 shPos0, const vec2 shPosDx, const vec2 shPosDy, const mat4 shadowMat, const vec3 planeN,
                   const float mipBias, const ivec2 pageOrigin, in utexture3D pageTbl, in texture2D pageData,
                   const bool earlyOut) {
  int mip = vsmSunLod((shPosDx - shPos0.xy)*VSM_CLIPMAP_SIZE, (shPosDy - shPos0.xy)*VSM_CLIPMAP_SIZE, mipBias);
  mip = vsmCalcMipIndexAligned(shPos0.xy, mip, pageOrigin);

  ivec2 centerTx    = ivec2(0);
  uint  centerPageD = 0u;
  float zc          = -1.0;
  [[unroll]]
  for(int i=0; i<5; ++i) {
    if(mip>=VSM_PAGE_MIPS)
      return 1.0;
    centerTx = ivec2(floor(vsmSunTexelPos(shPos0.xy, mip, pageOrigin) + 0.5));
    if(all(greaterThanEqual(centerTx, ivec2(0))) && all(lessThan(centerTx, ivec2(VSM_CLIPMAP_SIZE)))) {
      centerPageD = texelFetch(pageTbl, ivec3(centerTx/VSM_PAGE_SIZE, mip), 0).x;
      if(centerPageD!=0u) {
        const ivec2 at = unpackVsmPageId(centerPageD >> 16u)*VSM_PAGE_SIZE + (centerTx%VSM_PAGE_SIZE);
        zc = texelFetch(pageData, at, 0).x;
        break;
        }
      }
    mip++;
    }
  if(zc<0)
    return 1.0;

  // receiver plane in shadow space: depth change per texel of this mip
  const vec3  r0 = vec3(shadowMat[0][0], shadowMat[1][0], shadowMat[2][0]);
  const vec3  r1 = vec3(shadowMat[0][1], shadowMat[1][1], shadowMat[2][1]);
  const vec3  r2 = vec3(shadowMat[0][2], shadowMat[1][2], shadowMat[2][2]);
  const vec3  pm = vec3(dot(r0,planeN)/dot(r0,r0), dot(r1,planeN)/dot(r1,r1), dot(r2,planeN)/dot(r2,r2));
  const float mz = max(pm.z, 0.1*length(pm)); // steeper than ~84 degrees counts as 84
  const vec2  dz = -(pm.xy/mz) * (2.0*float(1 << mip)/float(VSM_CLIPMAP_SIZE));
  const float bias = 2.0/65535.0;

  const vec2  t    = vsmSunTexelPos(shPos0.xy, mip, pageOrigin);
  const ivec2 base = ivec2(floor(t));
  const vec2  f    = t - vec2(base);
  const float refZ = shPos0.z + bias;

  // centre texel: the answer for the taps without a page
  const ivec2 near = ivec2(floor(t + 0.5));
  const float lc   = (zc==0 || zc < refZ + dot(dz, vec2(near) - t)) ? 1.0 : 0.0;

  const vec4 wx = vec4(1.0-f.x, 1.0, 1.0, f.x);
  const vec4 wy = vec4(1.0-f.y, 1.0, 1.0, f.y);

  // Phase 7.1c: Same-page fast-path (95.4% of pixels) skips 16 redundant 3D pageTbl fetches +
  // 5-tap corner+center penumbra early-out skips 11 pageData fetches on uniform lit/shadow interiors.
  if(earlyOut) {
    const ivec2 txMin      = base - ivec2(1);
    const ivec2 txMax      = base + ivec2(2);
    const ivec2 centerPage = centerTx / VSM_PAGE_SIZE;
    if(all(greaterThanEqual(txMin, ivec2(0))) && all(lessThan(txMax, ivec2(VSM_CLIPMAP_SIZE))) &&
       ((txMin / VSM_PAGE_SIZE) == centerPage) && ((txMax / VSM_PAGE_SIZE) == centerPage)) {
      const ivec2 physBase = unpackVsmPageId(centerPageD >> 16u)*VSM_PAGE_SIZE - centerPage*VSM_PAGE_SIZE;
      const ivec2 tx00 = base + ivec2(-1, -1);
      const ivec2 tx30 = base + ivec2( 2, -1);
      const ivec2 tx03 = base + ivec2(-1,  2);
      const ivec2 tx33 = base + ivec2( 2,  2);
      const float z00  = texelFetch(pageData, physBase + tx00, 0).x;
      const float z30  = texelFetch(pageData, physBase + tx30, 0).x;
      const float z03  = texelFetch(pageData, physBase + tx03, 0).x;
      const float z33  = texelFetch(pageData, physBase + tx33, 0).x;
      const float l00  = (z00==0 || z00 < refZ + dot(dz, vec2(tx00) - t)) ? 1.0 : 0.0;
      const float l30  = (z30==0 || z30 < refZ + dot(dz, vec2(tx30) - t)) ? 1.0 : 0.0;
      const float l03  = (z03==0 || z03 < refZ + dot(dz, vec2(tx03) - t)) ? 1.0 : 0.0;
      const float l33  = (z33==0 || z33 < refZ + dot(dz, vec2(tx33) - t)) ? 1.0 : 0.0;
      const float cSum = l00 + l30 + l03 + l33 + lc;
      if(cSum == 0.0 || cSum == 5.0)
        return lc;

      float sum = l00*wx[0]*wy[0] + l30*wx[3]*wy[0] + l03*wx[0]*wy[3] + l33*wx[3]*wy[3];
      [[unroll]]
      for(int y=0; y<4; ++y) {
        [[unroll]]
        for(int x=0; x<4; ++x) {
          if((x==0 || x==3) && (y==0 || y==3))
            continue;
          const ivec2 tx  = base + ivec2(x-1, y-1);
          const float z   = (tx == centerTx) ? zc : texelFetch(pageData, physBase + tx, 0).x;
          const float lit = (z==0 || z < refZ + dot(dz, vec2(tx) - t)) ? 1.0 : 0.0;
          sum += lit*wx[x]*wy[y];
          }
        }
      return sum/9.0;
      }
    }

  float sum = 0;
  [[unroll]]
  for(int y=0; y<4; ++y) {
    [[unroll]]
    for(int x=0; x<4; ++x) {
      const ivec2 tx = base + ivec2(x-1, y-1);
      const float z  = vsmSunTexel(tx, mip, pageTbl, pageData);
      float lit = lc;
      if(z>=0)
        lit = (z==0 || z < refZ + dot(dz, vec2(tx) - t)) ? 1.0 : 0.0;
      sum += lit*wx[x]*wy[y];
      }
    }
  return sum/9.0;
  }

float vsmSunShadow(const vec3 shPos0, const vec2 shPosDx, const vec2 shPosDy, const mat4 shadowMat, const vec3 planeN,
                   const float mipBias, const ivec2 pageOrigin, in utexture3D pageTbl, in texture2D pageData) {
  return vsmSunShadow(shPos0, shPosDx, shPosDy, shadowMat, planeN, mipBias, pageOrigin, pageTbl, pageData, true);
  }

#endif
