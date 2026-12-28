#ifndef MAIN_FRAG_SAMPLING_GLSL
#define MAIN_FRAG_SAMPLING_GLSL

// Shared diffuse / hex-antitile / projection / parallax / strand / flipbook sampling helpers.

#if defined(MATERIAL_MAPS) && defined(MAT_UV) && (MESH_TYPE!=T_PFX) && !defined(WATER) && !defined(WATERFALL)
#define ANTITILE_MATERIAL 1
#include "material_projection.glsl"
#if defined(GBUFFER) && !defined(HISTORY_DEPTH)
#include "parallax.glsl"
#endif
#if defined(GBUFFER) && defined(MAT_WRINKLE)
#include "skin_wrinkle.glsl"
#endif

// Mikkelsen, Practical Real-Time Hex-Tiling (JCGT 2022), section 2:
// https://jcgt.org/published/0011/03/05/
// Keep the three cells and the albedo-derived weights for every material map.
struct AntitileCell {
  vec2 uv;
  vec2 cs;
  vec2 duvdx, duvdy;
  };

struct MaterialSampling {
  vec2 uv;
  vec2 duvdx, duvdy;
#if defined(GBUFFER)
  vec3 dpdx, dpdy;
  float pomHeight;
#endif
  AntitileCell a, b, c;
  vec3 weights;
  bool antitile;
  Projection proj;
  };

vec3 antitileRandom(ivec2 cell) {
  uint seed = uint(cell.x) * 0x9E3779B9u ^ uint(cell.y) * 0x85EBCA6Bu;
  uint x = wangHash(seed);
  uint y = wangHash(seed);
  uint z = wangHash(seed);
  return vec3(x >> 8, y >> 8, z >> 8) * (1.0 / 16777216.0);
  }

AntitileCell antitileCell(ivec2 id, vec2 uv, vec2 duvdx, vec2 duvdy, float cellSize, bool rotate) {
  vec3 random = antitileRandom(id);
  float angle = rotate ? random.z * (2.0 * M_PI) : 0.0;
  float c = cos(angle), s = sin(angle);
  mat2 rotation = mat2(c,s,-s,c);
  vec2 centre = vec2(float(id.x) + 0.5 * float(id.y),
                     0.86602540378 * float(id.y)) * cellSize;
  AntitileCell cell;
  cell.uv = rotation * (uv - centre) + centre + random.xy;
  cell.cs = vec2(c,s);
  // All maps reuse these gradients; named cells avoid dynamic local arrays.
  cell.duvdx = rotation * duvdx;
  cell.duvdy = rotation * duvdy;
  return cell;
  }

void antitileGrid(inout MaterialSampling maps) {
  const float cellSize = bucket[bucketId].antitileCell;
  // Unit-distance equilateral lattice; its vertices are the hexagon centres.
  // Cell size changes only the lattice, never the source texture's UV scale.
  vec2 grid = maps.uv / cellSize;
  vec2 skew = vec2(grid.x - grid.y * 0.57735026919, grid.y * 1.15470053838);
  ivec2 base = ivec2(floor(skew));
  vec2 f = fract(skew);
  ivec2 a, b, c;
  if(f.x + f.y < 1.0) {
    a = base;
    b = base + ivec2(1,0);
    c = base + ivec2(0,1);
    maps.weights = vec3(1.0 - f.x - f.y, f.x, f.y);
    } else {
    a = base + ivec2(1,1);
    b = base + ivec2(0,1);
    c = base + ivec2(1,0);
    maps.weights = vec3(f.x + f.y - 1.0, 1.0 - f.x, 1.0 - f.y);
    }

  const bool rotate = (bucket[bucketId].flags & BK_ANTITILE_ROTATE)!=0;
  maps.a = antitileCell(a, maps.uv, maps.duvdx, maps.duvdy, cellSize, rotate);
  maps.b = antitileCell(b, maps.uv, maps.duvdx, maps.duvdy, cellSize, rotate);
  maps.c = antitileCell(c, maps.uv, maps.duvdx, maps.duvdy, cellSize, rotate);
  }

vec4 antitileDiffuse(inout MaterialSampling maps, uint tId) {
  antitileGrid(maps);
#if defined(BINDLESS)
  nonuniformEXT uint texId = tId;
#else
  const uint texId = 0;
#endif
  vec4 a = textureGrad(sampler2D(textureMain[texId], samplerMain), maps.a.uv, maps.a.duvdx*scene.mipGradScale, maps.a.duvdy*scene.mipGradScale);
  vec4 b = textureGrad(sampler2D(textureMain[texId], samplerMain), maps.b.uv, maps.b.duvdx*scene.mipGradScale, maps.b.duvdy*scene.mipGradScale);
  vec4 c = textureGrad(sampler2D(textureMain[texId], samplerMain), maps.c.uv, maps.c.duvdx*scene.mipGradScale, maps.c.duvdy*scene.mipGradScale);
  const vec3 luminance = vec3(0.299, 0.587, 0.114);
  vec3 brightness = vec3(dot(a.rgb,luminance), dot(b.rgb,luminance), dot(c.rgb,luminance));
  // The exponent limits ghosting, while luminance breaks up straight seams.
  vec3 w = max(maps.weights,vec3(0));
  vec3 w2 = w * w;
  vec3 w4 = w2 * w2;
  maps.weights = mix(vec3(1.0), brightness, 0.6) * (w4 * w2 * w);
  maps.weights /= dot(maps.weights,vec3(1));
  return a * maps.weights.x + b * maps.weights.y + c * maps.weights.z;
  }
#endif

#if defined(MAT_UV) && (MESH_TYPE!=T_PFX)
// A strand's ribbon (strandRibbon, vertex_process.glsl): its colour is looked up in the hair's ramp by the strand's
// tint, its alpha is the hair's share of the ribbon's width
vec4 strandTexel() {
  const float tint  = floor(shInp.uv.y);
  const float cover = clamp((shInp.uv.y - tint)/0.98, 0.0, 1.0);
#if defined(DEPTH_ONLY)
  return vec4(0,0,0,cover);
#else
#if defined(BINDLESS)
  nonuniformEXT uint tId = bucketId;
#else
  const         uint tId = 0;
#endif
  return vec4(textureLod(sampler2D(textureMain[tId], samplerMain), vec2((tint+0.5)/256.0, 0.5), 0.0).rgb, cover);
#endif
  }
#endif

#if defined(MAT_UV)
#if defined(ANTITILE_MATERIAL)
vec4 diffuseTex(out MaterialSampling maps
#if defined(GRASS_PAINT_PROBE)
                , bool probePaint, bool skipPaint
#endif
                ) {
#else
vec4 diffuseTex() {
#endif
#if defined(ANTITILE_MATERIAL)
  // Take derivatives before any nonuniform animation/material/cell branch.
  vec2 scaledUv = shInp.uv * bucket[bucketId].uvScale;
  maps.duvdx = dFdx(scaledUv);
  maps.duvdy = dFdy(scaledUv);
#if defined(GBUFFER)
  maps.dpdx = dFdx(shInp.pos);
  maps.dpdy = dFdy(shInp.pos);
#endif
  projectionPlanes(maps.proj);
#if defined(GRASS_PAINT_PROBE)
  if(skipPaint)
    return vec4(0);
#endif
#endif
#if !defined(SIMPLE_MAT) && (MESH_TYPE!=T_PFX)
  ivec2 texAniMapDirPeriod = bucket[bucketId].texAniMapDirPeriod;
  float alphaWeight        = bucket[bucketId].alphaWeight;
#else
  ivec2 texAniMapDirPeriod = ivec2(0);
  float alphaWeight        = 1;
#endif

#if !defined(SIMPLE_MAT)
  vec2 texAnim = vec2(0);
  {
    // FIXME: this not suppose to run for every-single material
    if(texAniMapDirPeriod.x!=0) {
      uint fract = scene.tickCount32 % abs(texAniMapDirPeriod.x);
      texAnim.x  = float(fract)/float(texAniMapDirPeriod.x);
      }
    if(texAniMapDirPeriod.y!=0) {
      uint fract = scene.tickCount32 % abs(texAniMapDirPeriod.y);
      texAnim.y  = float(fract)/float(texAniMapDirPeriod.y);
      }
  }
  vec2 uv = shInp.uv + texAnim;
#else
  vec2 uv = shInp.uv;
#endif

#if defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)
  uv *= bucket[bucketId].uvScale;
#endif

#if defined(ANTITILE_MATERIAL)
  maps.uv = uv;
  maps.antitile = (bucket[bucketId].flags & (BK_MATERIAL_MAPS | BK_ANTITILE)) ==
                  (BK_MATERIAL_MAPS | BK_ANTITILE);
#endif

#if defined(BINDLESS)
  nonuniformEXT uint tId = bucketId;
  if(bucket[bucketId].frameCount!=0)
    tId = bucket[bucketId].diffuseFrames +
          (scene.tickCount32 / bucket[bucketId].frameDuration) % bucket[bucketId].frameCount;
#else
  const         uint tId = 0;
#endif

#if defined(ANTITILE_MATERIAL)
#if defined(GBUFFER) && !defined(HISTORY_DEPTH)
  maps.pomHeight = 1.0;
  if((scene.viewFlags2 & VF2_PARALLAX)!=0u &&
     (bucket[bucketId].flags & (BK_PARALLAX | BK_ORM))==(BK_PARALLAX | BK_ORM) &&
     !maps.antitile && !maps.proj.on) {
    const float pomScale = bucket[bucketId].parallaxScale * scene.pomParams.x;
    const bool  useAo    = (bucket[bucketId].flags & BK_PARALLAX_AO)!=0u;
    uv = parallaxDisplaceUv(tId, uv, maps.duvdx, maps.duvdy, shInp.pos, sideNormal(),
                            maps.dpdx, maps.dpdy, pomScale, useAo, maps.pomHeight);
    maps.uv = uv;
    }
#endif
  vec4 tex;
  if(maps.antitile)
    tex = antitileDiffuse(maps, tId);
  else if(maps.proj.on)
    tex = projectionAlbedo(maps.proj, tId);
#if defined(GRASS_PAINT_PROBE)
  else if(probePaint) {
    // At a partial layer, the skip can differ across a quad. Use the gradients taken above.
    tex = textureGrad(sampler2D(textureMain[tId], samplerMain), uv,
                      maps.duvdx*scene.mipGradScale, maps.duvdy*scene.mipGradScale);
    }
#endif
#if defined(GBUFFER) && !defined(HISTORY_DEPTH)
  else if(maps.pomHeight < 0.999)
    tex = textureGrad(sampler2D(textureMain[tId], samplerMain), uv,
                      maps.duvdx*scene.mipGradScale, maps.duvdy*scene.mipGradScale);
#endif
  else
    // The material flag is uniform within the primitive (flat bucketId).
    tex = texture(sampler2D(textureMain[tId], samplerMain),uv,scene.mipBias);
#elif (MESH_TYPE==T_PFX) && defined(EMISSIVE) && !defined(MULTIPLY) && defined(TAA_REACTIVE)
  vec4 tex;
  if(shInp.flip.z>=0.0 && (pushPfx.fireStyle & 0xFFu)==HearthFlameFlipbook && (scene.viewFlags2 & VF2_HEARTH_FIRE)!=0u) {
    const vec2 screenUv = gl_FragCoord.xy * scene.screenResInv;
    vec4 wpos = scene.viewProjectInv * vec4(screenUv*2.0 - vec2(1.0), gl_FragCoord.z, 1.0);
    wpos.xyz /= wpos.w;
    vec2 fUv0, fUv1;
    evalFlipbookFlameUv(uv, shInp.flip.xy, shInp.flip.z, pushPfx.fireStyle, wpos.xyz, fUv0, fUv1);
    tex = mix(texture(sampler2D(textureMain[tId], samplerMain), fUv0, scene.mipBias),
              texture(sampler2D(textureMain[tId], samplerMain), fUv1, scene.mipBias),
              shInp.flip.z);
    } else {
    tex = texture(sampler2D(textureMain[tId], samplerMain), uv, scene.mipBias);
    if(shInp.flip.z>=0.0)
      tex = mix(tex, texture(sampler2D(textureMain[tId], samplerMain), shInp.flip.xy, scene.mipBias), shInp.flip.z);
    }
#elif (MESH_TYPE==T_PFX) && defined(FORWARD) && defined(MATERIAL_MAPS)
  vec4 tex;
  if(shInp.flip.z>=0.0) {
    // Optical-Flow Motion Vector flipbook interpolation (mv.x in normal.a, mv.y in orm.a, max +/-8 px / 1024)
    const float bl  = shInp.flip.z;
    const vec2  mv0 = (vec2(texture(sampler2D(textureNormal[tId], samplerMain), uv,          scene.mipBias).a,
                            texture(sampler2D(textureOrm[tId],    samplerMain), uv,          scene.mipBias).a) * 2.0 - 1.0) * (8.0 / 1024.0);
    const vec2  mv1 = (vec2(texture(sampler2D(textureNormal[tId], samplerMain), shInp.flip.xy, scene.mipBias).a,
                            texture(sampler2D(textureOrm[tId],    samplerMain), shInp.flip.xy, scene.mipBias).a) * 2.0 - 1.0) * (8.0 / 1024.0);
    const vec4  t0  = texture(sampler2D(textureMain[tId], samplerMain), uv - mv0 * bl,                  scene.mipBias);
    const vec4  t1  = texture(sampler2D(textureMain[tId], samplerMain), shInp.flip.xy + mv1 * (1.0 - bl), scene.mipBias);
    tex = mix(t0, t1, bl);
    } else {
    tex = texture(sampler2D(textureMain[tId], samplerMain), uv, scene.mipBias);
    }
#else
  vec4 tex = texture(sampler2D(textureMain[tId], samplerMain),uv,scene.mipBias);
#if (MESH_TYPE==T_PFX)
  if(shInp.flip.z>=0.0)
    tex = mix(tex, texture(sampler2D(textureMain[tId], samplerMain), shInp.flip.xy, scene.mipBias), shInp.flip.z);
#endif
#endif

#if !defined(SIMPLE_MAT)
  tex.a *= alphaWeight;
#endif

  return tex;
  }
#endif

#if defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX) && ((defined(GBUFFER) && !defined(HISTORY_DEPTH)) || defined(WATER) || defined(WATERFALL))
vec3 mappedNormal(vec3 normal, vec3 dpdx, vec3 dpdy, vec2 duvdx, vec2 duvdy, vec3 tangentNormal) {
  // Cotangent frame: Gothic meshes have no stored tangents. This also follows
  // mirrored UVs and uses the same scaled coordinates as all three textures.
  vec3 n = normalize(normal);
  vec3 py = cross(dpdy, n);
  vec3 px = cross(n, dpdx);
  vec3 t = py * duvdx.x + px * duvdy.x;
  vec3 b = py * duvdx.y + px * duvdy.y;
  float len2 = max(dot(t,t), dot(b,b));
  if(len2 <= 1e-20)
    return n;
  return normalize(mat3(t * inversesqrt(len2), b * inversesqrt(len2), n) * tangentNormal);
  }

vec3 mappedNormal(vec3 normal, vec3 dpdx, vec3 dpdy, vec2 duvdx, vec2 duvdy, vec4 tex) {
  vec2 xy = tex.ag * 2.0 - 1.0; // DXT5nm: X in alpha, Y in green (linear).
  vec3 tangentNormal = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy,xy))));
  return mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, tangentNormal);
  }
#endif

#endif
