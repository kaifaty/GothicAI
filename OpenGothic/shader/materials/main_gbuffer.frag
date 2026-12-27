#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "materials_common.glsl"
#if (MESH_TYPE!=T_PFX)
#include "aquatic_flora.glsl"
#include "foliage_bush.glsl"
#endif

#if !defined(HISTORY_DEPTH)
#if defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)
#include "specular_aa.glsl"
#include "window_glow.glsl"
#include "hearth_fire.glsl"
#include "lighting/crown_light.glsl"
#include "water/river_flow.glsl"
#endif
#endif

// FLAT_NORMAL: the landscape's variants (a fragment shader is not told MESH_TYPE)
#if defined(MATERIAL_MAPS) && defined(FLAT_NORMAL)
#include "grass/grass_ground.glsl"
#if defined(BINDLESS) && !defined(HISTORY_DEPTH) && !defined(ATEST)
#define GRASS_PAINT_PROBE
#endif
#endif

#include "main_frag_common.glsl"

#if defined(TREE_BOUGH_CARDS) || defined(TREE_BOUGH_JOINT)
#include "tree_bough_dissolve.glsl"
#endif

#if defined(HISTORY_DEPTH)
#if defined(HISTORY_OWNER)
layout(location = 0) out uint outHistoryOwner;
#endif
#else
layout(location = 0) out vec4 outDiffuse;
layout(location = 1) out uint outNormal;
#if defined(MATERIAL_MAPS)
layout(location = 2) out vec4 outOrm;
layout(location = 3) out vec2 outMotion; // Renderer::gbufMotion: after the material maps
#if defined(HISTORY_OWNER)
layout(location = 4) out uint outHistoryOwner;
#endif
#else
layout(location = 2) out vec2 outMotion;
#if defined(HISTORY_OWNER)
layout(location = 3) out uint outHistoryOwner;
#endif
#endif
#endif

// The vertex normal of the side the pixel shows. A material of two sides (materials.json "two_sided": "flip") turns
// it to the eye on the side away from the winding: Tempest's front face is clockwise and the pipelines cull it, so
// the side every material shows is the back one, and the other side is gl_FrontFacing. A fragment shader is not told
// MESH_TYPE: the bit is set for objects' meshes alone (DrawBuckets::commit)
vec3 sideNormal() {
#if (MESH_TYPE!=T_PFX)
  if(gl_FrontFacing && (bucket[bucketId].flags & BK_TWO_SIDED_FLIP)!=0u)
    return -shInp.normal;
#endif
  return shInp.normal;
  }

vec3 flatNormal() {
#if defined(FLAT_NORMAL)
  vec3 pos   = shInp.pos;
  vec3 dx    = dFdx(pos);
  vec3 dy    = dFdy(pos);
  return normalize(cross(dx,dy));
#else
  return shInp.normal;
#endif
  }

#include "main_frag_sampling.glsl"

#if !defined(HISTORY_DEPTH)
#if defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)
vec2 antitileSlope(uint tId, AntitileCell cell) {
#if defined(BINDLESS)
  nonuniformEXT uint texId = tId;
#else
  const uint texId = 0;
#endif
  vec4 nm = textureGrad(sampler2D(textureNormal[texId], samplerMain), cell.uv, cell.duvdx*scene.mipGradScale, cell.duvdy*scene.mipGradScale);
  vec2 xy = nm.ag * 2.0 - 1.0;
  float z = sqrt(max(0.0, 1.0 - dot(xy,xy)));
  // q = R * uv: the height gradient (and normal XY) returns with R^T.
  vec2 rotated = vec2(cell.cs.x * xy.x + cell.cs.y * xy.y,
                     -cell.cs.y * xy.x + cell.cs.x * xy.y);
  return rotated / max(z,1e-3);
  }

vec3 antitileOrm(uint tId, AntitileCell cell) {
#if defined(BINDLESS)
  nonuniformEXT uint texId = tId;
#else
  const uint texId = 0;
#endif
  return textureGrad(sampler2D(textureOrm[texId], samplerMain), cell.uv, cell.duvdx*scene.mipGradScale, cell.duvdy*scene.mipGradScale).rgb;
  }

// Embers do not flicker like flames: heat creeps over them in patches of about 20-40 cm over seconds, 0.55..1.
// The clock wraps at 20 pi seconds, where every term here completes whole periods.
float emberBreath(vec3 pos) {
  const float t = float(scene.tickCount32 % 62832u)*0.001;
  const float a = sin(pos.x*0.23 + t*1.1) * sin(pos.z*0.19 - t*0.7);
  const float b = sin((pos.x - pos.z)*0.11 + pos.y*0.3 + t*1.9);
  return 0.775 + 0.225*(0.6*a + 0.4*b);
  }
#endif

#if defined(BINDLESS) && defined(MATERIAL_MAPS) && defined(FLAT_NORMAL)
#include "grass/grass_track.glsl"
#endif

#if defined(FLAT_NORMAL) && defined(MAT_UV)
#define LANDSCAPE_BLEND_PASS 1
#include "landscape_blend.glsl"
#endif

#if defined(ANTITILE_MATERIAL)
void mainGBuffer(vec4 t, MaterialSampling maps
#if defined(GRASS_PAINT_PROBE)
                 , bool skipPaint
#endif
                 ) {
#else
void mainGBuffer(vec4 t) {
#endif
  outDiffuse.a   = encodeHintBits();
#if defined(GRASS_PAINT_PROBE)
  if(skipPaint)
    return; // The layer writes every other material channel.
#endif
  outDiffuse.rgb = t.rgb;
  const vec3 normal = sideNormal();
  outNormal      = encodeNormal(normal);
#if defined(LANDSCAPE_BLEND_PASS) && !defined(ANTITILE_MATERIAL)
  applyLandscapeBlend(bucketId, shInp.pos, normal, dFdx(shInp.pos), dFdy(shInp.pos),
                      shInp.uv, dFdx(shInp.uv), dFdy(shInp.uv), outDiffuse, outNormal);
#endif
#if defined(MATERIAL_MAPS)
  outOrm = vec4(1,1,0,0);
#if (MESH_TYPE!=T_PFX)
  // The record bit distinguishes own materials even if their ORM equals the
  // defaults, or if the record only replaces albedo. Legacy pixels stay zero.
  outOrm.a = (bucket[bucketId].flags & BK_MATERIAL_MAPS)!=0 ? 1.0 : 0.0;
  const vec2 uv = maps.uv;
  vec3 dpdx = maps.dpdx, dpdy = maps.dpdy;
  vec2 duvdx = maps.duvdx, duvdy = maps.duvdy;
#if defined(BINDLESS)
  nonuniformEXT uint tId = bucketId;
#else
  const uint tId = 0;
#endif
  if(maps.antitile) {
    const bool hasNormal = GBUF_HAS_NORMAL;
    const bool hasOrm = (bucket[bucketId].flags & BK_ORM)!=0;
    const float peak = max(maps.weights.x, max(maps.weights.y, maps.weights.z));
    const uint dominant = maps.weights.x==peak ? 0u : (maps.weights.y==peak ? 1u : 2u);
    vec2 slope = vec2(0);
    vec3 orm = vec3(0);
    if(peak>=0.7) {
      AntitileCell cell;
      if(dominant==0u)
        cell = maps.a;
      else if(dominant==1u)
        cell = maps.b;
      else
        cell = maps.c;
      if(hasNormal)
        slope = antitileSlope(tId, cell);
      if(hasOrm)
        orm = antitileOrm(tId, cell);
      } else {
      // Reach the single-cell result continuously before dropping its two
      // zero-weight fetches. Winner changes happen below the fade interval.
      vec3 winner = dominant==0u ? vec3(1,0,0) : (dominant==1u ? vec3(0,1,0) : vec3(0,0,1));
      vec3 weights = mix(maps.weights, winner, smoothstep(0.6,0.7,peak));
      if(hasNormal)
        slope = weights.x * antitileSlope(tId, maps.a) +
                weights.y * antitileSlope(tId, maps.b) +
                weights.z * antitileSlope(tId, maps.c);
      if(hasOrm)
        orm = weights.x * antitileOrm(tId, maps.a) +
              weights.y * antitileOrm(tId, maps.b) +
              weights.z * antitileOrm(tId, maps.c);
      }
    if(hasNormal)
      outNormal = encodeNormal(mappedNormal(normal, dpdx, dpdy, duvdx, duvdy,
                                           vec3(slope,1)));
    if(hasOrm)
      outOrm.rgb = orm;
    } else if(maps.proj.on) {
    projectionMaps(maps.proj, tId, outNormal, outOrm.rgb);
    } else {
    if((bucket[bucketId].flags & BK_ORM)!=0)
      outOrm.rgb = textureGrad(sampler2D(textureOrm[tId], samplerMain), uv, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale).rgb;
    if(maps.pomHeight < 0.999)
      outOrm.r *= mix(0.76, 1.0, smoothstep(0.0, 0.42, maps.pomHeight));
    vec3 tangentNormal = vec3(0.0, 0.0, 1.0);
    bool applyMappedNormal = false;
    if(GBUF_HAS_NORMAL) {
      vec4 nm = textureGrad(sampler2D(textureNormal[tId], samplerMain), uv, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale);
      vec2 xy = nm.ag * 2.0 - 1.0; // DXT5nm: X in alpha, Y in green (linear).
      tangentNormal = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy,xy))));
      applyMappedNormal = true;
      }
#if defined(MAT_WRINKLE)
    if((bucket[bucketId].flags & BK_WRINKLE)!=0u && wrinkleIn!=0u) {
      if(applySkinWrinkle(bucket[bucketId], wrinkleIn, uv, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale,
                          tangentNormal, outDiffuse.rgb, outOrm.rgb))
        applyMappedNormal = true;
      }
#endif
#if defined(ANTITILE_MATERIAL)
    if((bucket[bucketId].extraFlags & BK2_DETAIL_NORMAL)!=0u) {
      const float dScale  = bucket[bucketId].fringeBottom0;
      const float dStr    = bucket[bucketId].fringeBottom1;
      const vec4  dnTex   = fringeTexture(1u, bucket[bucketId].fringeTex, uv * dScale,
                                          duvdx * (dScale * scene.mipGradScale),
                                          duvdy * (dScale * scene.mipGradScale));
      const vec2  dnXy    = (dnTex.ag * 2.0 - 1.0) * dStr;
      const vec3  detailN = normalize(vec3(dnXy, sqrt(max(0.0, 1.0 - min(dot(dnXy, dnXy), 0.99)))));
      tangentNormal       = blendNormalRnm(tangentNormal, detailN);
      applyMappedNormal   = true;
      }
#endif
    if(applyMappedNormal)
      outNormal = encodeNormal(mappedNormal(normal, dpdx, dpdy, duvdx, duvdy, tangentNormal));
    }
#if defined(LANDSCAPE_BLEND_PASS)
  applyLandscapeBlend(bucketId, shInp.pos, normal, dpdx, dpdy, uv, duvdx, duvdy, outDiffuse, outNormal, outOrm);
#endif
  bool streamBed = (scene.viewFlags2 & VF2_RIVER_FLOW)!=0u && (bucket[bucketId].extraFlags & BK2_STREAM_BED)!=0u;
#if defined(UNDER_WATER_SURFACE)
  // Real water stands over it: no film of its own.
  if(streamBed)
    streamBed = waterSurfaceAt(shInp.pos.xz).x < shInp.pos.y;
#endif
  if(streamBed) {
    applyStreamBedFlow(shInp.pos, normal, outDiffuse.rgb, outNormal, outOrm);
    }
  if((scene.viewFlags2 & VF2_AQUATIC_FLORA)!=0u && (bucket[bucketId].flags & BK_MATERIAL_MAPS)==0u) {
    const uint aqCls = aquaticFloraClass(bucket[bucketId].extraFlags);
    if(aqCls != AquaticNone)
      applyAquaticFloraPbr(aqCls, shInp.pos, normal, uv, outDiffuse, outNormal, outOrm);
    }
  if((scene.viewFlags & VF_SPECULAR_AA)!=0u && outOrm.a>0.5 && (bucket[bucketId].flags & (BK_HAIR | BK_EYE))==0u) {
    // Normal-variance specular AA (specular_aa.glsl): suppresses highlight shimmer from rapid normal variation
    // across geometric edges and normal maps without blurring albedo. Hair uses outOrm.g for strand ID; eye
    // applies its own corneal specular AA below.
    outOrm.g = specularAaScreen(outOrm.g, decodeNormal(outNormal), SpecularAaVariance, SpecularAaThreshold);
    }
  if((bucket[bucketId].flags & BK_HAIR)!=0) {
    // Hair cards. The strands run along v, the root at v=0, so the strand's direction on the surface is where v
    // grows: the cotangent frame's b, as in mappedNormal(). It goes into the G-buffer as an angle around the
    // normal, in the channel of metal, which hair has none of; the normal there is the one the light passes will
    // decode. r and g stay the hair map's shade and strand number
    const vec3 n  = normalize(shInp.normal);
    const vec3 py = cross(dpdy, n);
    const vec3 px = cross(n, dpdx);
    vec3 dir = py*duvdx.y + px*duvdy.y;
    if(dot(n, cross(dpdx, dpdy))<0.0)
      dir = -dir;
    if((bucket[bucketId].flags & BK_STRAND)!=0) {
      dir          = dpdy*duvdx.x - dpdx*duvdy.x;
      outNormal    = encodeNormal(n);
      outOrm.r     = clamp(length(shInp.normal)*2.0 - 1.0, 0.0, 1.0);
      outOrm.g     = fract(floor(shInp.uv.y)*0.61803399);
      }
    const vec3 nq = decodeNormal(outNormal);
    dir -= nq*dot(nq, dir);
    if(dot(dir,dir)>1e-20) {
      outOrm.b     = encodeHairAngle(nq, dir);
      outOrm.a     = 1.0;
      outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufHairBit)/255.0;
      } else {
      outOrm.b = 0.0; // a degenerate UV: plain Lambert, not a strand of unknown direction
      }
    }
  if((bucket[bucketId].flags & BK_EYE)!=0u) {
    const float EyeLidAlbedo  = 0.65;
    const float EyeRoughness  = 0.08;
    const float EyeIrisDepth  = 0.5;          // cm at b = 1 (eye_cornea.py, DEPTH_MAX_CM)
    const float EyeEta        = 1.0/1.336;    // air to the aqueous humour
    const float lid = clamp(length(shInp.normal)*2.0 - 1.0, 0.0, 1.0);
    const vec3  n   = normalize(shInp.normal);
    const float r0  = (bucket[bucketId].flags & BK_ORM)!=0 ? outOrm.g : EyeRoughness;
    const float eyeR = specularAaScreen(r0, n, 0.5, SpecularAaThreshold);
    const float depth = (bucket[bucketId].flags & BK_ORM)!=0 ? outOrm.b*EyeIrisDepth : 0.0;
    const vec3  view = normalize(scene.camPos - shInp.pos);
    const float noV  = dot(n, view);
    if(depth>0.0 && noV>0.0) {
      const vec3  ray  = refract(-view, n, EyeEta);
      const vec3  run  = ray * (depth/dot(n, -ray)) * smoothstep(0.0, 0.25, noV);
      const float det  = dot(n, cross(dpdx, dpdy));
      if(abs(det)>1e-20) {
        const vec3 gu = cross(dpdy, n)*duvdx.x + cross(n, dpdx)*duvdy.x;
        const vec3 gv = cross(dpdy, n)*duvdx.y + cross(n, dpdx)*duvdy.y;
        const vec2 shift = vec2(dot(gu, run), dot(gv, run))/det;
        vec3 iris = textureGrad(sampler2D(textureMain[tId], samplerMain), uv + shift,
                                duvdx*scene.mipGradScale, duvdy*scene.mipGradScale).rgb;
#if defined(MAT_COLOR)
        iris *= shInp.color.rgb;
#endif
        outDiffuse.rgb = iris;
        }
      }
    outOrm.g        = eyeR;
    outOrm.b        = lid;
    outOrm.a        = 1.0;
    outDiffuse.rgb *= mix(EyeLidAlbedo, 1.0, lid);
    outDiffuse.a    = float(int(outDiffuse.a*255.0 + 0.5) | GBufEyeBit)/255.0;
    }
  if((bucket[bucketId].flags & BK_FOLIAGE)!=0u) {
    const uint  fBits   = bucket[bucketId].foliage;
    const bool  autoFol = (fBits >> 24)==FoliageAnchorAuto;
    const float through = (!autoFol || (scene.viewFlags2 & VF2_FOLIAGE_AUTO)!=0u) ? foliageTranslucency(fBits) : 0.0;
    if(through>0.0) {
      outOrm.b     = through;
      outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufFoliageBit)/255.0;
      }
    }
  if((bucket[bucketId].flags & BK_CROWN)!=0u) {
    const float openness = crownOpenness(shInp.normal);
    if((scene.viewFlags & VF_CROWN_MASK)!=0u) {
      outDiffuse.rgb = crownMask(openness, outOrm.b);
      }
    else if(outOrm.a>0.5) {
      outOrm.a     = gbufCrownShadeCode(crownShade(openness), (bucket[bucketId].extraFlags & BK2_CROWN_RAYS)!=0u);
      outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufCrownBit)/255.0;
      }
    }
  if((bucket[bucketId].extraFlags & BK2_SHEEN)!=0u && outOrm.a>0.5 &&
     (bucket[bucketId].flags & (BK_HAIR | BK_EYE | BK_SSS | BK_FOLIAGE | BK_CROWN | BK_WINDOW))==0u) {
    // Charlie fabric sheen: attenuate by (1 - metallic) so metal rivets/buckles sharing the same atlas keep full GGX.
    const float effSheen = bucket[bucketId].sheen * (1.0 - outOrm.b);
    if(effSheen > 0.005) {
      outOrm.a     = clothEncodeSheen(effSheen);
      outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufClothBits)/255.0;
      }
    }
  const float glow = bucket[bucketId].emissive;
  if(glow>0.0 && !maps.antitile) {
    const bool hasOrm    = (bucket[bucketId].flags & BK_ORM)!=0;
    const bool isWin     = (bucket[bucketId].flags & BK_WINDOW)!=0;
    const uint winAuto   = isWin ? windowPackedAutoStyle(bucket[bucketId].foliage) : 0u;
    const uint emberAuto = bucket[bucketId].emberAuto;
    if(isWin && (winAuto==0u ? hasOrm : (scene.viewFlags2 & VF2_WINDOW_AUTO)!=0u)) {
      const float mask = winAuto!=0u
        ? windowAutoMask(winAuto, uv, outDiffuse.rgb)
        : textureGrad(sampler2D(textureOrm[tId], samplerMain), uv, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale).a;
      float light = 0.0;
      if(mask>0.004)
        light = windowLight(bucket[bucketId].foliage, uv, shInp.pos, duvdx, duvdy, dpdx, dpdy,
                            scene.dayHour, scene.tickCount32);
      const float share = clamp(glow*mask*light, 0.0, 1.0);
      if(share>0.0) {
        outOrm.a     = 1.0 - EmissiveOrmCode*share;
        outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufWindowBit)/255.0;
        }
      } else if(!isWin && (emberAuto==0u ? hasOrm : (scene.viewFlags2 & VF2_HEARTH_FIRE)!=0u)) {
      const float mask = emberAuto!=0u
        ? hearthEmberAutoMask(emberAuto, uv, outDiffuse.rgb, shInp.pos)
        : textureGrad(sampler2D(textureOrm[tId], samplerMain), uv, duvdx*scene.mipGradScale, duvdy*scene.mipGradScale).a;
      const float share = clamp(glow*mask*emberBreath(shInp.pos), 0.0, 1.0);
      if(emberAuto==0u || share>0.004) {
        outOrm.a = 1.0 - EmissiveOrmCode*share;
        outDiffuse.rgb *= 1.0 - share;
        }
      }
    }
#endif
#endif
#if (MESH_TYPE!=T_PFX)
#if !defined(MATERIAL_MAPS)
  if((bucket[bucketId].flags & BK_FOLIAGE)!=0u && (scene.viewFlags2 & VF2_FOLIAGE_AUTO)!=0u) {
    if(foliageTranslucency(bucket[bucketId].foliage)>0.0)
      outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufFoliageBit)/255.0;
    }
#if defined(MAT_POSITION) && defined(MAT_UV)
  if((scene.viewFlags2 & VF2_AQUATIC_FLORA)!=0u) {
    const uint aqCls = aquaticFloraClass(bucket[bucketId].extraFlags);
    if(aqCls != AquaticNone) {
      vec4 dummyOrm = vec4(1.0, 1.0, 0.0, 0.0);
      applyAquaticFloraPbr(aqCls, shInp.pos, normal, shInp.uv, outDiffuse, outNormal, dummyOrm);
      }
    }
#endif
#endif
  if((bucket[bucketId].flags & BK_SSS)!=0u && (bucket[bucketId].flags & (BK_HAIR | BK_EYE))==0u) {
    outDiffuse.a = float(int(outDiffuse.a*255.0 + 0.5) | GBufSkinBits)/255.0;
    }
#if defined(MAT_POSITION)
  if((bucket[bucketId].extraFlags & BK2_BUSH_OPT)!=0u) {
    const float tint = foliageOptTint(bucket[bucketId].dispFadePacked);
    if(tint>0.0)
      outDiffuse.rgb *= foliageOptTintFactor(shInp.pos, tint);
    }
#endif
#endif
#if DEBUG_DRAW
  outDiffuse.rgb *= debugColors[debugId%debugColors.length()];
#endif
  }

// Motion vectors of objects (graphics plan 1b): where the point was a frame ago minus where it would be had it stood
// still, texture coordinates, current -> previous (Taa::motionResidual). Landscape and particles: 0
vec2 motionResidual() {
#if defined(MAT_MOTION)
  if(scene.motionVectors==0u)
    return vec2(0);
  const vec3  s  = shInp.prevStatic;
  const vec3  d  = shInp.prevDelta;
  const float w0 = s.z;
  const float w1 = s.z + d.z;
  if(w0<=0.0 || w1<=0.0)
    return vec2(0); // behind the previous camera: no history to point at
  return (d.xy*w0 - s.xy*d.z)/(w0*w1)*0.5;
#else
  return vec2(0);
#endif
  }
#endif

void main() {
#if !defined(HISTORY_DEPTH)
  const bool treeProbe = (scene.viewFlags & VF_TREE_OCCLUSION_PROBE)!=0u;
#endif
#if defined(TREE_BOUGH_JOINT)
  const bool treeJoint = (materialRef & BoughJointTag)!=0u;
  const uint taskRef   = DRAW_MATERIAL_REF & ~BoughJointTag;
#endif
#if defined(TREE_BOUGH_CARDS)
  bucketId = DRAW_MATERIAL_REF;
#elif defined(HISTORY_PAYLOAD)
#if defined(TREE_BOUGH_JOINT)
  const uvec4 historyTask = payload[taskRef];
#else
  const uvec4 historyTask = payload[DRAW_MATERIAL_REF];
#endif
  const uint historyOwner = historyTask.w & 0x00FFFFFFu;
  bucketId = historyTask.z;
  uint clusterLevel = historyTask.w >> 24u;
#elif defined(MAT_CLUSTER_LEVEL)
  bucketId = DRAW_MATERIAL_REF & 0x00FFFFFFu;
  uint clusterLevel = DRAW_MATERIAL_REF >> 24u;
#elif defined(MAT_MOTION)
  bucketId = DRAW_MATERIAL_REF;
#endif
#if defined(MAT_CLUSTER_LEVEL) && !defined(HISTORY_PAYLOAD) && !defined(TREE_BOUGH_CARDS)
  uint probeCluster = 0u;
#if defined(TREE_BOUGH_JOINT)
  if(treeProbe || treeJoint) {
    const uvec4 task = payload[taskRef];
#else
  if(treeProbe) {
    const uvec4 task = payload[DRAW_MATERIAL_REF];
#endif
    bucketId = task.z;
    const bool historyReference = (scene.viewFlags & VF_HIZ_HISTORY_REFERENCE)!=0u;
    probeCluster = historyReference ? ((task.w & 0x00FFFFFFu) - 1u) : task.w;
    clusterLevel = 0u;
    }
#endif

#if defined(MATERIAL_MAPS) && defined(FLAT_NORMAL) && defined(BINDLESS) && !defined(HISTORY_DEPTH)
  const Bucket material = bucket[bucketId];
  GrassLayer layer;
  float sward = -1.0, strip = 0.0;
#endif
#if defined(GRASS_PAINT_PROBE)
  // Keep the base path when coverage or G-buffer hints can depend on the painted material.
  const uint extraHints = BK_HAIR | BK_STRAND | BK_EYE | BK_FOLIAGE | BK_CROWN | BK_PROJECTION;
  const bool probePaint = (scene.viewFlags & GrassPartGroundPaint)!=0u &&
                         (material.flags & (BK_GROUND | BK_VERGE))!=0u &&
                         (material.flags & extraHints)==0u && material.emissive<=0.0;
  const vec3 grassDpdx = dFdx(shInp.pos), grassDpdy = dFdy(shInp.pos);
  if(probePaint)
    sward = grassOwnLayers(material, shInp.pos, shInp.normal, grassDpdx, grassDpdy, layer, strip);
  const bool skipPaint = probePaint && sward>=0.0 && layer.share==1.0;
#endif

#if defined(MAT_UV) && (!defined(HISTORY_DEPTH) || defined(ATEST))
#if defined(ANTITILE_MATERIAL)
  MaterialSampling maps;
  vec4 t = diffuseTex(maps
#if defined(GRASS_PAINT_PROBE)
                      , probePaint, skipPaint
#endif
                      );
#else
  vec4 t = diffuseTex();
#endif
#if (MESH_TYPE!=T_PFX)
  if((bucket[bucketId].flags & BK_STRAND)!=0u)
    t = strandTexel();
#endif
#if defined(ATEST) && !defined(MATERIAL_MAPS)
  float alphaTest = t.a;
#if defined(MAT_POSITION) && defined(MAT_UV) && (MESH_TYPE!=T_PFX)
  if((scene.viewFlags2 & VF2_AQUATIC_FLORA)!=0u) {
    const uint aqCls = aquaticFloraClass(bucket[bucketId].extraFlags);
    if(aqCls != AquaticNone)
      alphaTest = refineAquaticAlpha(aqCls, shInp.pos, shInp.uv, t, alphaTest);
    }
#endif
  if(alphaTest<alphaThreshold())
    discard;
#endif
#endif

#if defined(ATEST) && defined(MAT_POSITION) && (MESH_TYPE!=T_PFX)
  if((bucket[bucketId].extraFlags & BK2_BUSH_OPT)!=0u) {
    const float camFade = foliageOptCameraFadeCm(bucket[bucketId].dispFadePacked);
    if(camFade>0.0) {
      const float cov = foliageOptCameraCoverage(distance(shInp.pos, scene.camPos), camFade);
      if(cov<=0.0)
        discard;
      if(cov<1.0) {
        const float step = (scene.viewFlags & VF_TAA)!=0u ? float(scene.taaFrame % 64u) * 0.61803399 : 0.0;
        if(fract(interleavedGradientNoise(gl_FragCoord.xy) + step) >= cov)
          discard;
        }
      }
    }
#endif

#if defined(ATEST) && defined(MATERIAL_MAPS)
  float alphaTest = t.a;
#if defined(MAT_POSITION) && defined(MAT_UV) && (MESH_TYPE!=T_PFX)
  if((scene.viewFlags2 & VF2_AQUATIC_FLORA)!=0u && (bucket[bucketId].flags & BK_MATERIAL_MAPS)==0u) {
    const uint aqCls = aquaticFloraClass(bucket[bucketId].extraFlags);
    if(aqCls != AquaticNone)
      alphaTest = refineAquaticAlpha(aqCls, shInp.pos, shInp.uv, t, alphaTest);
    }
#endif
#if (MESH_TYPE!=T_PFX)
  // Skip G-buffer normal/ORM/crown work for transparent foliage pixels (derivatives already computed in maps).
  if((bucket[bucketId].flags & BK_FOLIAGE)!=0u && alphaTest<alphaThreshold())
    discard;
#endif
#endif
#if defined(MAT_COLOR)
  t *= shInp.color;
#endif

#if !defined(HISTORY_DEPTH)
#if defined(ANTITILE_MATERIAL)
  mainGBuffer(t, maps
#if defined(GRASS_PAINT_PROBE)
              , skipPaint
#endif
              );
#else
  mainGBuffer(t);
#endif
  outMotion = motionResidual();
#if defined(MATERIAL_MAPS) && defined(FLAT_NORMAL)
  {
  const uint ground = bucket[bucketId].flags;
#if defined(BINDLESS)
  if((ground & (BK_GROUND | BK_VERGE | BK_TRACK))!=0u) {
#if defined(GRASS_PAINT_PROBE)
    if(!probePaint)
#endif
      sward = grassOwnLayers(material, shInp.pos, shInp.normal, maps.dpdx, maps.dpdy, layer, strip);
    grassOwnGround(material, sward, layer, strip, shInp.uv*material.uvScale, maps.duvdx, maps.duvdy,
                   shInp.pos, shInp.normal, maps.dpdx, maps.dpdy, outDiffuse, outNormal, outOrm);
#if defined(LANDSCAPE_BLEND_PASS)
    applyLandscapeBlendAfterGrass(bucketId, shInp.pos, sideNormal(), maps.dpdx, maps.dpdy,
                                  shInp.uv*material.uvScale, maps.duvdx, maps.duvdy, outDiffuse, outNormal, outOrm);
#endif
    }
#else
  const float sward = -1.0;
#endif
  if(sward>-1.5 && ((ground & BK_GRASS)!=0u || sward>0.0))
    grassGround(bucket[bucketId].foliage, shInp.pos, shInp.normal, sward, outDiffuse, outNormal, outOrm);
  }
#endif
#if defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)
  // Smooth per-pixel rock & shoreline wetting around waterfalls/rapids (worlds/<WORLD>/wet-zones.d/*.json).
  if(scene.wetZoneCount>0u &&
     (bucket[bucketId].flags & (BK_FOLIAGE | BK_CROWN | BK_HAIR | BK_EYE | BK_STRAND))==0u &&
     bucket[bucketId].emissive<=0.0) {
    float wet = 0.0;
    const uint nZones = min(scene.wetZoneCount, WET_ZONE_MAX);
    for(uint zi=0u; zi<nZones; ++zi) {
      const vec4 z0 = scene.wetZone[zi*2u + 0u];
      const vec4 z1 = scene.wetZone[zi*2u + 1u];
      const vec3 d  = shInp.pos - z0.xyz;
      const float dr = length(d.xz) - z0.w;
      const float dy = abs(d.y) - z1.x;
      const float sd = max(dr, dy);
      const float zWet = (1.0 - smoothstep(-z1.y * 0.25, z1.y, sd)) * z1.z;
      wet = max(wet, zWet);
      }
    if(wet>0.005) {
      const vec3  wp   = shInp.pos * 0.0075;
      const float wN   = 0.5 + 0.5 * (sin(wp.x * 2.1 + cos(wp.z * 1.9 + wp.y * 1.3)) * 0.6 +
                                      sin(wp.z * 4.7 - wp.y * 3.1 + wp.x * 2.3) * 0.4);
      const float wEff = clamp(wet * (0.72 + 0.42 * wN), 0.0, 1.0);
      outDiffuse.rgb *= mix(1.0, 0.54, wEff);
      const float baseRough = outOrm.a>0.5 ? outOrm.g : 0.92;
      outOrm.g = mix(baseRough, 0.34, wEff);
      if(wEff>0.06)
        outOrm.a = max(outOrm.a, 1.0);
      }
    }
#endif
#endif

#if defined(ATEST) && defined(MATERIAL_MAPS)
  // The history depth pass uses exactly the G-buffer coverage, including hashed TAA alpha.
  if(alphaTest<alphaThreshold())
    discard;
#endif
#if defined(TREE_BOUGH_CARDS)
  const uint joint = boughFadeIn.z;
  const vec3 mask = joint!=0u ? boughMaskCoordinates(boughMaskIn, scene) : boughMaskIn;
  const vec2 boughSample = boughSampleOffset(gl_FragCoord.xy, mask);
  if(joint!=0u && !boughCovers(joint ^ BoughFadeChild, boughJointSeed(boughMaskIn), boughSample))
    discard;
  if(!boughCovers(boughFadeIn.x, boughFadeIn.y, boughSample))
    discard;
#elif defined(TREE_BOUGH_JOINT)
  if(treeJoint) {
    // the impostor joint's 3D side, then the side of a level band, at independent ranks of the same sample
    const Instance instance = pullInstance(payload[taskRef].x);
#if defined(MATERIAL_MAPS) && defined(ATEST)
    const uint fade = boughJointFade(instance.animPtr & ~CanopyVertexNormal) ^ BoughFadeChild;
#else
    const uint fade = boughJointFade(instance.animPtr) ^ BoughFadeChild;
#endif
    const uint seed = boughJointSeed(instance.mat[3]);
    const vec2 sampleOffset = boughSampleOffset(gl_FragCoord.xy, boughMaskCoordinates(instance.mat[3], scene));
    if(!boughCovers(fade, seed, sampleOffset) ||
       !boughBandCovers(boughBandWord(instance), false, uvec2(ivec2(floor(sampleOffset))), seed))
      discard;
    }
#endif

#if !defined(HISTORY_DEPTH)
  if(treeProbe) {
#if defined(HISTORY_PAYLOAD)
    outNormal = historyOwner == 0u ? 0u : (0x80000000u | (historyOwner - 1u));
#elif defined(MAT_CLUSTER_LEVEL) && !defined(TREE_BOUGH_CARDS)
    outNormal = 0x80000000u | probeCluster;
#else
    outNormal = 0u;
#endif
    }
#endif

#if defined(HISTORY_OWNER)
#if defined(HISTORY_PAYLOAD)
  outHistoryOwner = historyOwner;
#elif defined(TREE_COVERAGE)
  outHistoryOwner = 0x40000000u | crownOwner;
#else
  // Opaque particles can win the pixel after a mesh and must clear its owner.
  outHistoryOwner = 0u;
#endif
#endif

#if defined(MAT_CLUSTER_LEVEL) && !defined(HISTORY_DEPTH) && !defined(TREE_BOUGH_CARDS)
  if(clusterLevel != 0u) {
    outDiffuse.rgb = debugColors[(clusterLevel - 1u) % uint(debugColors.length())];
    }
#endif
  }
