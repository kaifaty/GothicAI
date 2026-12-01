#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "hair/hair_common.glsl"

// Sparse shadow-map ribbons for GRM2 strands (Phase H0): first 1/8 of strands, stride >= 2, faced towards sunDir.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer HairPoints {
  uvec4 pts[];
  };
layout(binding = 2, std430) readonly buffer HairMeta {
  uvec2 meta[];
  };
layout(binding = 3, std430) readonly buffer HairInstances {
  HairInstanceGpu inst[];
  };
layout(binding = 5, std430) readonly buffer HairSkinTris {
  HairSkinTriGpu skinTris[];
  };

layout(push_constant, std430) uniform Push {
  uint  instanceId;
  uint  firstStrand;
  uint  firstPoint;
  uint  pointsPerStrand;
  uint  strideAndEffK;
  float wider;
  float fadeAlpha;
  float shadowWidthCm;
  } push;

out gl_PerVertex {
  vec4 gl_Position;
  };

void main() {
  const uint stride = max(push.strideAndEffK & 0xFFu, 1u);
  const uint effK   = max((push.strideAndEffK >> 8u) & 0xFFu, 2u);
  const uint k      = max(push.pointsPerStrand, 2u);

  const uint vertsPerStrand = (effK - 1u) * 6u;
  const uint localStrand    = uint(gl_VertexIndex) / vertsPerStrand;
  const uint vInStrand      = uint(gl_VertexIndex) - localStrand * vertsPerStrand;
  const uint seg            = vInStrand / 6u;
  const uint triVert        = vInStrand - seg * 6u;

  const uint  ptStep = seg + ((triVert == 1u || triVert == 4u || triVert == 5u) ? 1u : 0u);
  const float side   = (triVert == 2u || triVert == 3u || triVert == 5u) ? 1.0 : -1.0;

  const uint rawPt     = min(ptStep * stride, k - 1u);
  const uint rootIdx   = push.firstPoint + localStrand * k;
  const uint pointIdx  = rootIdx + rawPt;
  const uint strandIdx = push.firstStrand + localStrand;

  const HairInstanceGpu   hi = inst[push.instanceId];
  const HairPointUnpacked pt = hairUnpackPoint(pts[pointIdx], hi.bboxCenterWet.xyz);

  vec3 localPos = pt.localPos;
  vec3 localTan = pt.tangent;
  vec3 localNrm = pt.normal;

  const uint attachMode = (push.strideAndEffK >> 24u) & 0xFFu;
  if(attachMode == 1u && hi.skinMeta.x != HairSkinInvalidOffset) {
    const uvec2 stMeta = meta[strandIdx];
    const uint  triIdx = hairMetaGuide0(stMeta);
    if(triIdx < hi.skinMeta.z && triIdx != HairSkinUnboundTri) {
      const vec3 rootRest = (rawPt == 0u) ? pt.localPos : hairUnpackPoint(pts[rootIdx], hi.bboxCenterWet.xyz).localPos;
      hairApplySkinAttach(skinTris[hi.skinMeta.x + triIdx], hairMetaBaryUV(stMeta), rootRest,
                          localPos, localTan, localNrm);
      }
    }

  const vec3  wPos  = (hi.currMat * vec4(localPos, 1.0)).xyz;
  const mat3  rot   = mat3(hi.currMat);
  const vec3  wTan  = normalize(rot * localTan);
  const float scale = length(rot[0]);

  const float ribbonW = max(2.0 * pt.halfWidth * push.wider * scale, push.shadowWidthCm * scale);
  vec3        across  = cross(wTan, scene.sunDir);
  const float aLen    = length(across);
  vec3        offset  = vec3(0.0);
  if(aLen > 1e-4)
    offset = across * (side * 0.5 * ribbonW / aLen);

  gl_Position = scene.viewProject * vec4(wPos + offset, 1.0);
  }
