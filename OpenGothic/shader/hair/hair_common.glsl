#ifndef HAIR_COMMON_GLSL
#define HAIR_COMMON_GLSL

// Compact GRM2 GPU layouts and shared math (reports/render-features/2026-12-01-hair-next-gen/README.md).
// Must match OpenGothic/common/graphics/hair/hairformat.h and hairlod.h.

struct HairInstanceGpu {
  mat4  currMat;       // head world transform this frame (cm)
  mat4  prevMat;       // head world transform previous frame (cm)
  vec4  bboxCenterWet; // xyz: asset bbox center (cm), w: wetness [0..1]
  vec4  params;        // x: debugMode, y: baseRoughness, z: headDistM, w: localLightCount
  uvec4 skinMeta;      // x: skinCurrOffset (or 0xFFFFFFFF), y: skinPrevOffset (or 0xFFFFFFFF), z: skinTriCount, w: flags
  uvec4 guideMeta;     // x: guideCount, y: totalGuidePts, z: tier (0|1|2), w: guideStateOffset (0 in per-inst buffer)
  vec4  lightPosR[4];  // xyz: nearest local light world pos (cm), w: range (cm, <= 0 unused)
  vec4  lightCol[4];   // rgb: light color, w: 0
  };

struct HairGuideDescGpu {
  uint  firstPoint;
  uint  countAndGroup; // low 16: pointCount, high 16: groupIndex
  float stiffnessScale;
  float dampingScale;
  };

struct HairSkinTriGpu {
  vec4 dA_qx; // xyz: pos[v0] - rest[v0] (cm), w: rotQuat.x (canonical qw >= 0)
  vec4 dB_qy; // xyz: pos[v1] - rest[v1] (cm), w: rotQuat.y
  vec4 dC_qz; // xyz: pos[v2] - rest[v2] (cm), w: rotQuat.z
  };

const uint HairSkinInvalidOffset = 0xFFFFFFFFu;
const uint HairSkinUnboundTri    = 0xFFFFu;

struct HairPointUnpacked {
  vec3  localPos;   // cm, head local frame
  float halfWidth;  // cm
  vec3  tangent;    // unit, root to tip, head local frame
  vec3  normal;     // unit, hairstyle surface normal, head local frame
  float vis;        // 0..1 baked self-shadowing reach
  float tipWeight;  // 0..1 root to tip
  float tint;       // 0..255 ramp index
  uint  groupFlags;
  };

vec3 hairUnpackOct16(uint bits) {
  vec2 e = vec2(float(bits & 0xFFu), float((bits >> 8u) & 0xFFu)) / 255.0;
  e = e * 2.0 - 1.0;
  vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
  if(n.z < 0.0)
    n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
  return normalize(n);
  }

HairPointUnpacked hairUnpackPoint(uvec4 raw, vec3 bboxCenter) {
  HairPointUnpacked p;
  const vec2 xy = unpackHalf2x16(raw.x);
  const vec2 zw = unpackHalf2x16(raw.y);
  p.localPos   = vec3(xy, zw.x) + bboxCenter;
  p.halfWidth  = max(zw.y, 1e-4);
  p.tangent    = hairUnpackOct16(raw.z & 0xFFFFu);
  p.vis        = float((raw.z >> 16u) & 0xFFu) / 255.0;
  p.tipWeight  = float((raw.z >> 24u) & 0xFFu) / 255.0;
  p.normal     = hairUnpackOct16(raw.w & 0xFFFFu);
  p.tint       = float((raw.w >> 16u) & 0xFFu);
  p.groupFlags = (raw.w >> 24u) & 0xFFu;
  return p;
  }

// Unpacks HairStrandMetaGpu (8 bytes -> uvec2)
uint hairMetaGuide0(uvec2 meta) {
  return meta.x & 0xFFFFu;
  }

uint hairMetaGuide1(uvec2 meta) {
  return (meta.x >> 16u) & 0xFFFFu;
  }

float hairMetaGuideWeight(uvec2 meta) {
  return float(meta.y & 0xFFu) / 255.0;
  }

vec2 hairMetaBaryUV(uvec2 meta) {
  return vec2(float(meta.y & 0xFFu), float((meta.y >> 16u) & 0xFFu)) / 255.0;
  }

float hairMetaRandId(uvec2 meta) {
  return float((meta.y >> 8u) & 0xFFu) / 255.0;
  }

vec3 hairQuatRotate(vec4 q, vec3 v) {
  const vec3 t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
  }

// Applies Phase H1 Skin Attachment (exact barycentric translation + orthonormal triangle frame rotation).
void hairApplySkinAttach(HairSkinTriGpu tri, vec2 baryUV, vec3 rootRest,
                         inout vec3 localPos, inout vec3 localTan, inout vec3 localNrm) {
  const float w1 = baryUV.x;
  const float w2 = baryUV.y;
  const float w0 = max(0.0, 1.0 - w1 - w2);
  const vec3  anchorDelta = w0 * tri.dA_qx.xyz + w1 * tri.dB_qy.xyz + w2 * tri.dC_qz.xyz;
  const vec3  qxyz = vec3(tri.dA_qx.w, tri.dB_qy.w, tri.dC_qz.w);
  const float qw   = sqrt(max(0.0, 1.0 - dot(qxyz, qxyz)));
  const vec4  q    = vec4(qxyz, qw);
  localPos = rootRest + anchorDelta + hairQuatRotate(q, localPos - rootRest);
  localTan = hairQuatRotate(q, localTan);
  localNrm = hairQuatRotate(q, localNrm);
  }

void hairApplySkinPos(HairSkinTriGpu tri, vec2 baryUV, vec3 rootRest, inout vec3 localPos) {
  const float w1 = baryUV.x;
  const float w2 = baryUV.y;
  const float w0 = max(0.0, 1.0 - w1 - w2);
  const vec3  anchorDelta = w0 * tri.dA_qx.xyz + w1 * tri.dB_qy.xyz + w2 * tri.dC_qz.xyz;
  const vec3  qxyz = vec3(tri.dA_qx.w, tri.dB_qy.w, tri.dC_qz.w);
  const float qw   = sqrt(max(0.0, 1.0 - dot(qxyz, qxyz)));
  const vec4  q    = vec4(qxyz, qw);
  localPos = rootRest + anchorDelta + hairQuatRotate(q, localPos - rootRest);
  }

// LOD + sub-pixel AA roughness filtering (matches HairLod::roughnessLod in hairlod.h):
// keeps close-up (aliasRatio <= 1.5) crisp, then smoothly widens highlights as ribbons merge or become sub-pixel.
float hairRoughnessLod(float baseRoughness, float aliasRatio, float wetness) {
  const float wet    = clamp(wetness, 0.0, 1.0);
  const float r      = mix(baseRoughness, 0.22, wet);
  const float excess = max(aliasRatio / 1.5, 1.0);
  const float slope  = 0.09 - 0.025 * wet;
  return clamp(r + slope * log2(excess), 0.20, 0.72);
  }

// Distance attenuation of per-strand cuticle shift variance (matches HairLod::strandIdFilter in hairlod.h):
// eliminates 3 m zebra/braid aliasing between adjacent sub-pixel ribbons while preserving close-up glint variety.
float hairStrandIdFilter(float randId, float aliasRatio) {
  const float t = clamp((aliasRatio - 2.0) / 8.0, 0.0, 1.0);
  return mix(randId, 0.5, t * 0.85);
  }

// Encodes effective roughness into G-buffer ORM.a in [0.55, 0.99] so orm.a > 0.5 holds and legacy orm.a == 1.0
// continues to decode to default HairRoughness (0.40) for hair cards and GRM1.
float hairEncodeOrmAlpha(float roughness) {
  const float t = clamp((roughness - 0.20) / (0.72 - 0.20), 0.0, 1.0);
  return 0.55 + (0.99 - 0.55) * t;
  }

#endif
