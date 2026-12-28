// The two page masks have already admitted this group. Decode and pose it
// once, then keep the clip planes and raster decisions local to each page.
layout(binding = L_Orm, std430) readonly buffer DualCount { uint dualInd[]; };

void main() {
  const uint work = gl_WorkGroupID.y*gl_NumWorkGroups.x + gl_WorkGroupID.x;
  if(work>=dualInd[27]) {
    SetMeshOutputsEXT(0u,0u);
    return;
    }

  const uvec4 item = payload[uint(payload.length())-1u-work];
  const uint lane = gl_LocalInvocationIndex;
  const uint group = shootGroup(item.y);
  const uint vertices = shootBase(item.y) + shootWords[group+3u];
  const uint packed = shootWords[group+7u];
  const uvec2 count = uvec2(packed,packed>>8u) & 255u;
  SetMeshOutputsEXT(2u*count.x,2u*count.y);
  const uvec2 ids = uvec2(item.w & 65535u, item.w >> 16u);
  const uvec2 data = uvec2(vsm.pageList[ids.x], vsm.pageList[ids.y]);
  if(lane<count.x) {
    const uint at = shootPlacement(item.y);
    vec3 pos = shootPoint(at,shootXYZ(vertices+lane*6u));
    Instance obj = pullInstance(item.x);
    applyWorldWind(obj.mat,obj.deformPtr,obj.deformCount,scene.worldWind);
    const uint rig = item.x<treePoseInstMap.length() ? treePoseInstMap[item.x] : 0u;
    vec3 normal = vec3(0.0);
    visDeformTreeVertex(pos,normal,0u,shootWords[at+12u],bucket[item.z],obj.mat,rig,false);
    const vec3 world = obj.mat * vec4(pos,1.0);
    const vec4 sun = scene.viewProject * vec4(world,1.0);
    [[unroll]] for(uint i=0u;i<2u;++i) {
      shadowPageId = ids[i];
      const uint dst = lane + i*count.x;
      float clip[4];
      const vec4 p = mapViewportOrtho(data[i],sun,clip);
      gl_MeshVerticesEXT[dst].gl_Position = p;
      [[unroll]] for(uint j=0u;j<4u;++j)
        gl_MeshVerticesEXT[dst].gl_ClipDistance[j] = clip[j];
#if VSM_CLIP_COUNT>4
      gl_MeshVerticesEXT[dst].gl_ClipDistance[4] = 1.0;
#endif
      vsmClip[dst] = p.xyw;
      vsmOutside[dst] = (clip[0]<0.0 ? 1u : 0u) | (clip[1]<0.0 ? 2u : 0u) |
                        (clip[2]<0.0 ? 4u : 0u) | (clip[3]<0.0 ? 8u : 0u);
      }
    }
  barrier();
  if(lane<count.y) {
    const uint indices = shootWords[vertices + count.x*6u + lane];
    const uvec3 tri = uvec3(indices,indices>>8u,indices>>16u) & 255u;
    const uint flags = bucket[item.z].flags;
    [[unroll]] for(uint i=0u;i<2u;++i) {
      shadowPageId = ids[i];
      const uint dst = lane + i*count.y;
      const uvec3 p = tri + i*count.x;
      const float det = dot(vsmClip[p.x],cross(vsmClip[p.y],vsmClip[p.z]));
      const uint outside = vsmOutside[p.x] & vsmOutside[p.y] & vsmOutside[p.z];
      gl_PrimitiveTriangleIndicesEXT[dst] = p;
      gl_MeshPrimitivesEXT[dst].gl_CullPrimitiveEXT =
          ((flags & BK_TWO_SIDED)==0u && det>0.0) ||
          ((flags & BK_CROWN)!=0u && outside!=0u) || emptyShootTriangle(p,data[i]);
      }
    }
  }
