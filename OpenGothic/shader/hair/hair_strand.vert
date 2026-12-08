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
      // Map render strand parameter [0..k-1] smoothly onto guide parameter [0..k0-1] so k > 16 (e.g. k=24)
      // never compresses the full guide tip deflection onto the upper two-thirds of the strand.
      const float            uStrand   = float(rawPt) / float(max(k - 1u, 1u));
      const float            f0        = uStrand * float(k0 - 1u);
      const uint             j0A       = min(uint(floor(f0)), k0 - 1u);
      const uint             j0B       = min(j0A + 1u, k0 - 1u);
      const float            t0        = f0 - float(j0A);
      const uint             idx0A     = gd0.firstPoint + j0A;
      const uint             idx0B     = gd0.firstPoint + j0B;
      const vec4             r0A       = guideRest[idx0A];
      const vec4             r0B       = guideRest[idx0B];
      const vec3             r0        = mix(r0A.xyz, r0B.xyz, t0);
      const vec3             c0        = mix(guideState[idx0A].xyz, guideState[idx0B].xyz, t0);
      const vec3             p0        = mix(guideState[2u * totalGPts + idx0A].xyz,
                                             guideState[2u * totalGPts + idx0B].xyz, t0);
      const float            stiff0    = mix(r0A.w, r0B.w, t0);
      vec3                   delta     = c0 - r0;
      vec3                   deltaPrev = p0 - r0;

      if(g1 < hi.guideMeta.x && g1 != g0) {
        const float            gw    = hairMetaGuideWeight(stMeta);
        const HairGuideDescGpu gd1   = guideDescs[g1];
        const uint             k1    = max(gd1.countAndGroup & 0xFFFFu, 2u);
        const float            f1    = uStrand * float(k1 - 1u);
        const uint             j1A   = min(uint(floor(f1)), k1 - 1u);
        const uint             j1B   = min(j1A + 1u, k1 - 1u);
        const float            t1    = f1 - float(j1A);
        const uint             idx1A = gd1.firstPoint + j1A;
        const uint             idx1B = gd1.firstPoint + j1B;
        const vec3             r1    = mix(guideRest[idx1A].xyz, guideRest[idx1B].xyz, t1);
        const vec3             c1    = mix(guideState[idx1A].xyz, guideState[idx1B].xyz, t1);
        const vec3             p1    = mix(guideState[2u * totalGPts + idx1A].xyz,
                                           guideState[2u * totalGPts + idx1B].xyz, t1);
        delta     = mix(delta,     c1 - r1, gw);
        deltaPrev = mix(deltaPrev, p1 - r1, gw);
        }

      localPos     += delta;
      localPosPrev += deltaPrev;

      // Wet clumping: pull ONLY mobile (non-scalp-pinned) points toward primary guide axis so wet crown hair
      // never cuts along a straight chord inside the convex skull dome.
      const float mobile   = clamp((1.0 - stiff0) * 2.5, 0.0, 1.0);
      const float wetClump = clamp(hi.bboxCenterWet.w, 0.0, 1.0) * 0.35 * pt.tipWeight * mobile;
      if(wetClump > 0.001) {
        localPos     = mix(localPos,     c0, wetClump);
        localPosPrev = mix(localPosPrev, p0, wetClump);
        }

      // Align strand tangent to deflected guide segment only on mobile points (keeps sculpted waves intact near tie).
      const uint jTanA = (j0A > 0u) ? (j0A - 1u) : 0u;
      const uint jTanB = min(j0B + 1u, k0 - 1u);
      if(jTanB > jTanA && mobile > 0.01) {
        const vec3 gTan = guideState[gd0.firstPoint + jTanB].xyz - guideState[gd0.firstPoint + jTanA].xyz;
        const float gl  = length(gTan);
        if(gl > 1e-4)
          localTan = normalize(mix(localTan, gTan / gl, 0.65 * mobile));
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

  // Ribbon is never thinner than 1 pixel on screen; actual hair share becomes smooth cylindrical coverage.
  // Facial hair (kind >= 3: beard, mustache, brows, stubble) uses soft root emergence from skin pores
  // and finely tapered tips so short strands never read as harsh black dots/dashes on the cheeks!
  const uint  kind      = (push.strideAndEffK >> 16u) & 0xFFu;
  const bool  isBaby    = (kind == 2u);
  const bool  isFacial  = (kind >= 3u);
  const bool  isStubble = (kind == 4u);
  const float rootW     = isStubble ? mix(0.72, 1.0, smoothstep(0.0, 0.30, pt.tipWeight))
                                    : ((isFacial || isBaby) ? mix(0.68, 1.0, smoothstep(0.0, 0.20, pt.tipWeight))
                                                            : mix(0.54, 1.0, smoothstep(0.0, 0.08, pt.tipWeight)));
  const float tipW      = isFacial ? mix(1.0, 0.22, smoothstep(0.55, 1.0, pt.tipWeight))
                                   : (isBaby ? mix(1.0, 0.24, smoothstep(0.56, 1.0, pt.tipWeight))
                                             : mix(1.0, 0.36, smoothstep(0.72, 1.0, pt.tipWeight)));
  const float py        = abs(scene.project[1][1]);
  const float pxWorld   = (py > 1e-5) ? (2.0 * dist * scene.screenResInv.y / py) : 0.05;
  const float hairW     = 2.0 * pt.halfWidth * push.wider * scale * rootW * tipW;
  // Compensate for the cylindrical cross-section coverage integral (~0.84) on scalp hair; keep facial & baby hairs fine.
  const float drawnW    = (isFacial || isBaby) ? max(hairW * 1.05, pxWorld * 1.05) : max(hairW * 1.12, pxWorld * 1.06);
  const float rootAlpha = isStubble ? mix(0.08, 0.78, smoothstep(0.0, 0.32, pt.tipWeight))
                                    : (isFacial ? mix(0.14, 1.0, smoothstep(0.0, 0.22, pt.tipWeight))
                                                : (isBaby ? mix(0.16, 0.92, smoothstep(0.0, 0.26, pt.tipWeight))
                                                          : mix(0.20, 1.0, smoothstep(0.0, 0.07, pt.tipWeight))));
  const float tipAlpha  = isFacial ? mix(1.0, 0.14, smoothstep(0.62, 1.0, pt.tipWeight))
                                   : (isBaby ? mix(1.0, 0.20, smoothstep(0.62, 1.0, pt.tipWeight))
                                             : mix(1.0, 0.58, smoothstep(0.84, 1.0, pt.tipWeight)));
  const float coverGain = isStubble ? 0.82 : (isBaby ? 0.90 : (isFacial ? 0.96 : 1.08));
  const float cover     = clamp((hairW * coverGain) / drawnW, 0.0, 1.0) * push.fadeAlpha * rootAlpha * tipAlpha;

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
  // Jitter-free screen-space motion speed (input px/frame) carried in outWorldRelZ.w for TAA reactive masking:
  // exactly 0 when stationary (full TAAU supersampling, zero flicker), ramps up on moving hair/ponytail so
  // TAAU never smears moving OIT hair into stale static background wall history.
  float speedPx = 0.0;
  if(scene.motionVectors != 0u && clip.w > 1e-4) {
    const vec3 prevPos = prevWPos + offset;
    const vec3 pStatic = (scene.reprojectClip * clip).xyw;
    const vec3 pDelta  = (scene.viewProjectPrev * vec4(prevPos - finalPos, 0.0)).xyw;
    const float w0     = pStatic.z;
    const float w1     = pStatic.z + pDelta.z;
    if(w0 > 1e-4 && w1 > 1e-4) {
      const vec2 invRes  = max(scene.screenResInv, vec2(1e-6));
      const vec2 objMvUv = (pDelta.xy * w0 - pStatic.xy * pDelta.z) / (w0 * w1) * 0.5;
      const vec2 camMvUv = (pStatic.xy / w0 - clip.xy / clip.w) * 0.5;
      const vec2 totMvUv = objMvUv + camMvUv;
      speedPx = max(length(objMvUv / invRes), 0.5 * length(totMvUv / invRes));
      }
    }
  outWorldRelZ = vec4(finalPos, clamp(speedPx, 0.0, 32.0));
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
  const float baseR      = isFacial ? 0.34 : (hi.params.y > 0.0 ? hi.params.y : 0.40);
  // Combine LOD widening and sub-pixel expansion on crown hair so 3 m aliasing is filtered.
  // Fine 0.08-0.11 mm facial bristles are always sub-pixel even at 50 cm, so use distance-based LOD
  // on isFacial instead of drawnW/hairW (which otherwise pushes effR to dead-matte 0.72 up close!).
  const float aliasRatio = isFacial ? max(push.wider, 1.0 + max(hi.params.z - 0.9, 0.0) * 1.6)
                                    : max(push.wider, drawnW / max(hairW, 1e-4));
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
