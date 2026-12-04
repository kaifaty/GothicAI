#version 450

#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "materials_common.glsl"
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
  if(t.a<alphaThreshold())
    discard;
#endif
#endif

#if defined(TREE_BOUGH_JOINT)
  if(!boughBandCovers(boughBandIn.x, true, uvec2(ivec2(floor(boughBandCellIn))), boughBandIn.y))
    discard;
#endif
  }
