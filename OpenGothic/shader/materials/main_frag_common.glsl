#ifndef MAIN_FRAG_COMMON_GLSL
#define MAIN_FRAG_COMMON_GLSL

// Shared fragment-stage interface declarations and utility functions used by
// main_gbuffer.frag, main_water.frag, main_translucent.frag, and main_depth.frag.

#if defined(MAT_MOTION) || defined(MAT_CLUSTER_LEVEL)
layout(location = 0) in flat uint materialRef;
uint bucketId;
#elif defined(MAT_VARYINGS)
layout(location = 0) in flat uint bucketId;
#endif
#if defined(MAT_VARYINGS)
layout(location = 1) in Varyings shInp;
#endif

#if defined(GBUFFER_MOTION) && defined(MATERIAL_MAPS) && defined(ATEST)
// The coarse crown's detail normal is already in its vertices. The tag can decorate a bucket or a payload index.
#define DRAW_MATERIAL_REF (materialRef & ~CanopyVertexNormal)
#define GBUF_HAS_NORMAL ((bucket[bucketId].flags & BK_NORMAL)!=0 && (materialRef & CanopyVertexNormal)==0u)
#else
#define DRAW_MATERIAL_REF materialRef
#define GBUF_HAS_NORMAL ((bucket[bucketId].flags & BK_NORMAL)!=0)
#endif

#if defined(TREE_BOUGH_CARDS)
#ifdef TREE_COVERAGE
layout(location = 11) flat in uint crownOwner;
#endif
layout(location = 7) in flat uvec3 boughFadeIn;
layout(location = 8) in flat vec3  boughMaskIn;
#endif
#if defined(TREE_BOUGH_JOINT) && defined(DEPTH_ONLY)
layout(location = 9)  in vec2       boughBandCellIn;
layout(location = 10) in flat uvec2 boughBandIn;
#endif
#if defined(VIRTUAL_SHADOW)
layout(location = 3) in flat uint vsmMipId;
layout(push_constant, std430) uniform Push {
  uint commandId;
  } push;
#endif
#if defined(MAT_WRINKLE)
layout(location = 6) in flat uint wrinkleIn;
#endif
#if DEBUG_DRAW
layout(location = DEBUG_DRAW_LOC) in flat uint debugId;
#endif

#if defined(WATER) || defined(GHOST)
float unproject(float depth) {
  mat4 projInv = scene.projectInv;
  vec4 o;
  o.z = depth * projInv[2][2] + projInv[3][2];
  o.w = depth * projInv[2][3] + projInv[3][3];
  return o.z/o.w;
  }
#endif

#if defined(GBUFFER) || defined(WATER)
bool isFlat() {
#if defined(GBUFFER) && defined(FLAT_NORMAL)
  {
    vec3 pos   = shInp.pos;
    vec3 dx    = dFdx(pos);
    vec3 dy    = dFdy(pos);
    vec3 flatN = (cross(dx,dy));
    if(dot(normalize(flatN),scene.sunDir)<=0.01)
      return true;
  }
#endif
  return false;
  }

float encodeHintBits() {
  const int flt  = (isFlat() ? 1 : 0) << 1;
#if defined(ATEST)
  const int atst = (1) << 2;
#else
  const int atst = (0) << 2;
#endif

#if defined(WATER)
  const int water = (gl_FrontFacing) ? 0 : (1 << 3);
#elif defined(LVL_OBJECT)
  const int water = (0) << 3;
#else
  const int water = (0) << 3;
#endif

  return float(flt | atst | water)/255.0;
  }
#endif

#if defined(MAT_SUN_SHADOW)
// The sun's shadow for the forward/water pass: from the virtual shadow map under VSM (the deferred sun's test),
// else from the two cascades. Forward geometry marks no pages: vsmSunShadow takes the next coarser mip that has one.
float sunShadow(const vec3 pos, const vec3 normal) {
  const vec3 dpdx = dFdx(pos);
  const vec3 dpdy = dFdy(pos);
  if(textureSize(vsmPageTbl, 0).z==VSM_PAGE_MIPS) {
    const mat4 m      = scene.viewVirtualShadow;
    const vec4 sh0    = m*vec4(pos, 1);
    const vec4 sh1    = m*vec4(pos + dpdx, 1);
    const vec4 sh2    = m*vec4(pos + dpdy, 1);
    vec3       planeN = cross(dpdx, dpdy);
    planeN = dot(planeN,planeN)>1e-12 ? normalize(planeN) : normal;
    if(dot(planeN, normal)<0)
      planeN = -planeN;
    return vsmSunShadow(sh0.xyz/sh0.w, sh1.xy/sh1.w, sh2.xy/sh2.w, m, planeN, 0.25,
                        scene.vsmPageOrigin, vsmPageTbl, vsmPageAtlas,
                        (scene.viewFlags2 & VF2_VSM_SUN_EARLY_OUT) != 0u);
    }
  return calcShadow(vec4(pos,1), 0, scene, textureSm0, textureSm1);
  }
#endif

#if defined(MAT_FOG)
// Translucent surfaces don't write depth, so the fog pass, drawn before them, fogs what lies behind.
// Here they take the fog of their own depth: in-scattered light (rgb) and transmittance (a).
vec4 fogOwnDepth() {
  if(scene.fogQuality==0 || scene.underWater!=0)
    return vec4(0,0,0,1);

  const vec2  uv = gl_FragCoord.xy*scene.screenResInv;
  const float dZ = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float d0 = linearDepth(dFogMin,        scene.clipInfo);
  const float d1 = linearDepth(dFogMax,        scene.clipInfo);
  const float d  = (dZ-d0)/(d1-d0);

  // as fog.frag: the scattering and the transmittance fade in from the camera over half the LUT's first slice
  const float near = min(d*float(textureSize(fogLut,0).z)*2.0, 1.0);
  vec4 val = textureLod(fogLut, vec3(uv,d), 0);
  if(scene.fogQuality==2) {
    // as fog.frag (VOLUMETRIC), without the shadow occlusion of single scattering.
    // Under GI the multiple scattering as fog.frag (FOG_SKY_VIS) lets it: by mix(the sun's bit, 1, the sky over the
    // camera) along the ray. The bits are those of the fog pass for this pixel (32 steps to the opaque surface behind);
    // their lit share stands in for the lit share of the scattering up to this surface (step-2-shade.md, «Дымка
    // прозрачного»). Exactly 1 without GI: the bits are not read
    const vec4 ms = textureLod(fogLutMs, vec3(uv,d), 0);
    float k = 1.0;
    if(scene.fogSkyVis<1.0) {
      const ivec2 occSize  = imageSize(fogOcclusion);
      const ivec2 occRatio = (scene.screenRes + occSize - 1)/occSize;
      const uint  bits     = imageLoad(fogOcclusion, min(ivec2(gl_FragCoord.xy)/occRatio, occSize-1)).r;
      const float lit      = float(bitCount(bits))/32.0;
      k = scene.fogSkyVis + (1.0-scene.fogSkyVis)*lit;
      }
    val = vec4(val.rgb + ms.rgb*k, ms.a);
    }
  return vec4(val.rgb*near*scene.GSunIntensity*scene.exposure, mix(1.0, val.a, near));
  }
#endif

#if defined(SOFT_PARTICLE)
// A sprite fades over the last cm before the opaque scene behind it (a flame against a pot, a log, the ground)
// and next to the camera, so no straight seam shows where its quad cuts through geometry.
float softParticle() {
  const float behind = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float own    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float touch  = clamp((behind-own)/SoftParticleDepth, 0.0, 1.0);
  const float near   = clamp((own-SoftParticleNear.x)/(SoftParticleNear.y-SoftParticleNear.x), 0.0, 1.0);
  return touch*touch*(3.0-2.0*touch) * near;
  }
#endif

#if defined(ATEST)
// The alpha test's threshold. Our glTF MASK (BK_HASHED_ALPHA: brows, lashes, hair cards) under TAA takes a threshold
// of its own per pixel and frame (reports/content/2026-11-npc-hair): from the pixel's interleaved gradient noise it
// steps by the golden ratio each TAA frame, so a texel of alpha 0.3 stays in 30% of the frames, and the history
// averages the edge to the texel's coverage without sorting. Neighbours differ, so the resolve's 3x3 box takes the
// spread as legit. A hash of the texture cell under the pixel shifts the start: two cards over one pixel take
// different thresholds and their coverages add up, where one threshold would let the front card hide the back.
// The occluders drawn into the main depth ahead of the G-buffer (Renderer::drawHiZ) keep only what no threshold
// drops, else the G-buffer would find the card's depth in front of the skin it lets through. Shadows and frames
// without TAA keep 0.5
float alphaThreshold() {
#if defined(MAT_UV) && (MESH_TYPE!=T_PFX)
  if((scene.viewFlags & VF_TAA)==0u || (bucket[bucketId].flags & BK_HASHED_ALPHA)==0u)
    return 0.5;
#if defined(GBUFFER)
  const uvec2 cell  = uvec2(ivec2(floor(shInp.uv*256.0)) & 0xFFFF);
  const float layer = float(pcgHash(cell.x | (cell.y << 16)) >> 8) * (1.0/16777216.0);
  const float step  = float(scene.taaFrame % 64u) * 0.61803399;
  return max(fract(interleavedGradientNoise(gl_FragCoord.xy) + layer + step), 0.5/255.0);
#elif defined(DEPTH_ONLY) && !defined(VIRTUAL_SHADOW)
  return (scene.viewFlags & VF_HIZ)!=0u ? 1.0 - 0.5/255.0 : 0.5;
#else
  return 0.5;
#endif
#else
  return 0.5;
#endif
  }
#endif

#endif
