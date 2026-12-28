#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "materials_common.glsl"
#if (MESH_TYPE!=T_PFX)
#include "foliage_bush.glsl"
#endif
#include "main_frag_common.glsl"

#if defined(TREE_BOUGH_JOINT)
#include "tree_bough_dissolve.glsl"
#endif

#if defined(MAT_UV)
#include "main_frag_sampling.glsl"
#endif

void main() {
#if defined(MAT_UV)
#if defined(ANTITILE_MATERIAL)
  MaterialSampling maps;
  vec4 t = diffuseTex(maps);
#else
  vec4 t = diffuseTex();
#endif
#if (MESH_TYPE!=T_PFX)
  if((bucket[bucketId].flags & BK_STRAND)!=0u)
    t = strandTexel();
#endif
#if defined(ATEST)
#if !defined(VIRTUAL_SHADOW) && (MESH_TYPE!=T_PFX)
  // Conservative occluder prepass: any pixel that may be camera-dithered in main_gbuffer must not write HiZ depth.
  if((scene.viewFlags & VF_HIZ)!=0u && (bucket[bucketId].extraFlags & BK2_BUSH_OPT)!=0u) {
    const float camFade = foliageOptCameraFadeCm(bucket[bucketId].dispFadePacked);
    if(camFade>0.0 && linearDepth(gl_FragCoord.z, scene.clipInfo) < camFade)
      discard;
    }
#endif
  if(t.a<alphaThreshold())
    discard;
#endif
#endif

#if defined(TREE_BOUGH_JOINT)
  if(!boughBandCovers(boughBandIn.x, true, uvec2(ivec2(floor(boughBandCellIn))), boughBandIn.y))
    discard;
#endif
  }
