#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "hair/hair_common.glsl"

// Vertex-pulling SSBO strand ribbons (Phase H0: reports/render-features/2026-12-01-hair-next-gen/README.md).
// Zero vertex buffer, zero index buffer, zero meshlet overhead; identical path on Vulkan and Metal.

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
layout(binding = 6, std430) readonly buffer HairGuideDescs {
  HairGuideDescGpu guideDescs[];
  };
layout(binding = 7, std430) readonly buffer HairGuideRest {
  vec4 guideRest[];
  };
layout(binding = 8, std430) readonly buffer HairGuideState {
  vec4 guideState[];
  };

layout(push_constant, std430) uniform Push {
  uint  instanceId;
  uint  firstStrand;
  uint  firstPoint;
  uint  pointsPerStrand;
  uint  strideAndEffK; // bits 0..7: stride (1|2|4), bits 8..15: effectiveK, bits 16..23: kind, bits 24..31: attach
  float wider;
  float fadeAlpha;
  float shadowWidthCm;
  } push;

layout(location = 0) out vec3 outNormal;     // world hairstyle surface normal
layout(location = 1) out vec3 outTangent;    // world strand direction, root to tip
layout(location = 2) out vec4 outStrand;     // x: tint (0..255), y: cover (0..1), z: vis (0..1), w: raw randId (0..1)
layout(location = 3) out vec4 outParams;     // x: roughness, y: wetness, z: debugMode, w: stride
#if defined(HAIR_OIT)
layout(location = 4) out vec4      outWorldRelZ; // xyz: worldPos (cm), w: relDistM (distM - headDistM)
layout(location = 5) flat out uint outInstId;
#else
layout(location = 4) out vec3 outPrevStatic;
layout(location = 5) out vec3 outPrevDelta;
#endif
layout(location = 6) out vec4 outAa;         // x: filtered randId, y: attachMode (0|1|2), z: cross (-1..1), w: tipWeight (0..1)

out gl_PerVertex {
  vec4 gl_Position;
  };

void main() {
  const uint stride = max(push.strideAndEffK & 0xFFu, 1u);
  const uint effK   = max((push.strideAndEffK >> 8u) & 0xFFu, 2u);
  const uint k      = max(push.pointsPerStrand, 2u);

  // 2 triangles (6 vertices) per ribbon segment; no index buffer needed.
  const uint vertsPerStrand = (effK - 1u) * 6u;
  const uint localStrand    = uint(gl_VertexIndex) / vertsPerStrand;
  const uint vInStrand      = uint(gl_VertexIndex) - localStrand * vertsPerStrand;
  const uint seg            = vInStrand / 6u;
  const uint triVert        = vInStrand - seg * 6u;

  const uint  ptStep = seg + ((triVert == 1u || triVert == 4u || triVert == 5u) ? 1u : 0u);
  const float side   = (triVert == 2u || triVert == 3u || triVert == 5u) ? 1.0 : -1.0;

  // Always preserve the exact tip (k - 1) regardless of stride.
  const uint rawPt     = min(ptStep * stride, k - 1u);
  const uint rootIdx   = push.firstPoint + localStrand * k;
  const uint pointIdx  = rootIdx + rawPt;
  const uint strandIdx = push.firstStrand + localStrand;

  const HairInstanceGpu   hi     = inst[push.instanceId];
  const HairPointUnpacked pt     = hairUnpackPoint(pts[pointIdx], hi.bboxCenterWet.xyz);
  const uvec2             stMeta = meta[strandIdx];
  const float             randId = hairMetaRandId(stMeta);

  vec3 localPos     = pt.localPos;
  vec3 localPosPrev = pt.localPos;
  vec3 localTan     = pt.tangent;
  vec3 localNrm     = pt.normal;

  const uint attachMode = (push.strideAndEffK >> 24u) & 0xFFu;
  if(attachMode == 1u) {
    const uint triIdx = hairMetaGuide0(stMeta);
    if(triIdx < hi.skinMeta.z && triIdx != HairSkinUnboundTri) {
      const vec3 rootRest = (rawPt == 0u) ? pt.localPos : hairUnpackPoint(pts[rootIdx], hi.bboxCenterWet.xyz).localPos;
      const vec2 baryUV   = hairMetaBaryUV(stMeta);
      if(hi.skinMeta.x != HairSkinInvalidOffset)
        hairApplySkinAttach(skinTris[hi.skinMeta.x + triIdx], baryUV, rootRest, localPos, localTan, localNrm);
      if(scene.motionVectors != 0u && hi.skinMeta.y != HairSkinInvalidOffset)
        hairApplySkinPos(skinTris[hi.skinMeta.y + triIdx], baryUV, rootRest, localPosPrev);
      }
    } else if(attachMode == 2u && hi.guideMeta.x > 0u && hi.guideMeta.z < 2u) {
    const uint g0 = hairMetaGuide0(stMeta);
    const uint g1 = hairMetaGuide1(stMeta);
    if(g0 < hi.guideMeta.x) {
      const uint             totalGPts = hi.guideMeta.y;
      const HairGuideDescGpu gd0       = guideDescs[g0];
      const uint             k0        = max(gd0.countAndGroup & 0xFFFFu, 2u);
      const uint             j0        = min(rawPt, k0 - 1u);
      const uint             idx0      = gd0.firstPoint + j0;
      const vec3             r0        = guideRest[idx0].xyz;
      const vec3             c0        = guideState[idx0].xyz;
      vec3                   delta     = c0 - r0;
      vec3                   deltaPrev = guideState[2u * totalGPts + idx0].xyz - r0;

      if(g1 < hi.guideMeta.x && g1 != g0) {
        const float            gw   = hairMetaGuideWeight(stMeta);
        const HairGuideDescGpu gd1  = guideDescs[g1];
        const uint             k1   = max(gd1.countAndGroup & 0xFFFFu, 2u);
        const uint             idx1 = gd1.firstPoint + min(rawPt, k1 - 1u);
        const vec3             r1   = guideRest[idx1].xyz;
        delta     = mix(delta,     guideState[idx1].xyz - r1, gw);
        deltaPrev = mix(deltaPrev, guideState[2u * totalGPts + idx1].xyz - r1, gw);
        }

      localPos     += delta;
      localPosPrev += deltaPrev;

      // Wet clumping: pull ONLY mobile (non-scalp-pinned) points toward primary guide axis so wet crown hair
      // never cuts along a straight chord inside the convex skull dome.
      const float mobile   = clamp((1.0 - guideRest[idx0].w) * 2.5, 0.0, 1.0);
      const float wetClump = clamp(hi.bboxCenterWet.w, 0.0, 1.0) * 0.35 * pt.tipWeight * mobile;
      if(wetClump > 0.001) {
        localPos     = mix(localPos,     c0, wetClump);
        localPosPrev = mix(localPosPrev, guideState[2u * totalGPts + idx0].xyz, wetClump);
        }

      // Align strand tangent to deflected guide segment so Marschner highlights track motion.
      const uint jA = (j0 > 0u) ? (j0 - 1u) : 0u;
      const uint jB = min(j0 + 1u, k0 - 1u);
      if(jB > jA) {
        const vec3 gTan = guideState[gd0.firstPoint + jB].xyz - guideState[gd0.firstPoint + jA].xyz;
        const float gl  = length(gTan);
        if(gl > 1e-4)
          localTan = gTan / gl;
        }
      }
    }

  const vec3 wPos     = (hi.currMat * vec4(localPos, 1.0)).xyz;
  const vec3 prevWPos = (hi.prevMat * vec4(localPosPrev, 1.0)).xyz;

  const mat3 rot     = mat3(hi.currMat);
  const vec3 wTan    = normalize(rot * localTan);
  const vec3 wNorm   = normalize(rot * localNrm);
  const float scale  = length(rot[0]);

  const vec3  toEye = scene.camPos - wPos;
  const float dist  = max(length(toEye), 1e-3);
  const vec3  eyeV  = toEye / dist;

  // Ribbon is never thinner than 1 pixel on screen; actual hair share becomes hashed-alpha coverage.
  // Root/tip width taper and tight follicle emergence eliminate blunt stumps without thinning the forehead hairline.
  const uint  kind      = (push.strideAndEffK >> 16u) & 0xFFu;
  const bool  isStubble = (kind == 4u);
  const float rootW     = isStubble ? mix(0.88, 1.0, smoothstep(0.0, 0.25, pt.tipWeight))
                                    : mix(0.94, 1.0, smoothstep(0.0, 0.025, pt.tipWeight));
  const float tipW      = mix(1.0, 0.45, smoothstep(0.76, 1.0, pt.tipWeight));
  const float py        = abs(scene.project[1][1]);
  const float pxWorld   = (py > 1e-5) ? (2.0 * dist * scene.screenResInv.y / py) : 0.05;
  const float hairW     = 2.0 * pt.halfWidth * push.wider * scale * rootW * tipW;
  // Compensate for the cylindrical cross-section coverage integral (~0.84) so hair never looks thinner/balder.
  const float drawnW    = max(hairW * 1.15, pxWorld * 1.08);
  const float rootAlpha = isStubble ? mix(0.82, 1.0, smoothstep(0.0, 0.25, pt.tipWeight))
                                    : mix(0.92, 1.0, smoothstep(0.0, 0.018, pt.tipWeight));
  const float tipAlpha  = mix(1.0, 0.68, smoothstep(0.88, 1.0, pt.tipWeight));
  const float cover     = clamp((hairW * 1.18) / drawnW, 0.0, 1.0) * push.fadeAlpha * rootAlpha * tipAlpha;

  vec3  across    = cross(wTan, eyeV);
  float aLen      = length(across);
  vec3  acrossDir = vec3(0.0);
  vec3  offset    = vec3(0.0);
  if(aLen > 1e-4) {
    acrossDir = across / aLen;
    offset    = acrossDir * (side * 0.5 * drawnW);
    }

  const vec3 finalPos = wPos + offset;
  const vec4 clip     = scene.viewProject * vec4(finalPos, 1.0);
  gl_Position = clip;

#if defined(HAIR_OIT)
  outWorldRelZ = vec4(finalPos, dist * 0.01 - hi.params.z);
  outInstId    = push.instanceId;
#else
  if(scene.motionVectors != 0u) {
    const vec3 prevPos = prevWPos + offset;
    outPrevStatic = (scene.reprojectClip * clip).xyw;
    outPrevDelta  = (scene.viewProjectPrev * vec4(prevPos - finalPos, 0.0)).xyw;
    } else {
    outPrevStatic = vec3(0.0, 0.0, 1.0);
    outPrevDelta  = vec3(0.0);
    }
#endif

  const float wetness    = hi.bboxCenterWet.w;
  const float baseR      = hi.params.y > 0.0 ? hi.params.y : 0.40;
  // Combine LOD widening and sub-pixel expansion so 3 m aliasing is filtered even when GROOM_LOD=0.
  const float aliasRatio = max(push.wider, drawnW / max(hairW, 1e-4));
  const float effR       = hairRoughnessLod(baseR, aliasRatio, wetness);
  const float effRandId  = hairStrandIdFilter(randId, aliasRatio);

  // Micro-cylinder normal wrap across ribbon width gives individual locks 3D roundness up close,
  // smoothly fading back to the macro hairstyle normal at 3 m to avoid distance aliasing.
  const float cylTilt   = 0.26 * (1.0 - clamp((aliasRatio - 1.5) / 4.5, 0.0, 1.0));
  const vec3  shadeNorm = normalize(wNorm + acrossDir * (side * cylTilt));

  outNormal  = shadeNorm;
  outTangent = wTan;
  outStrand  = vec4(pt.tint, cover, pt.vis, randId);
#if defined(HAIR_OIT)
  outParams  = vec4(effR, wetness, hi.params.x, float(stride) + float(kind) * 16.0);
#else
  outParams  = vec4(effR, wetness, hi.params.x, float(stride));
#endif
  outAa      = vec4(effRandId, float(attachMode), side, pt.tipWeight);
  }
