#ifndef HAIR_COMMON_GLSL
#define HAIR_COMMON_GLSL

// Compact GRM2 GPU layouts and shared math (reports/render-features/2026-12-01-hair-next-gen/README.md).
// Must match OpenGothic/common/graphics/hair/hairformat.h and hairlod.h.

struct HairInstanceGpu {
  mat4 currMat;       // head world transform this frame (cm)
  mat4 prevMat;       // head world transform previous frame (cm)
  vec4 bboxCenterWet; // xyz: asset bbox center (cm), w: wetness [0..1]
  vec4 params;        // x: debugMode, y: baseRoughness, z: reserved, w: reserved
  };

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
float hairMetaRandId(uvec2 meta) {
  return float((meta.y >> 8u) & 0xFFu) / 255.0;
  }

// LOD roughness filtering (matches HairLod::roughnessLod in hairlod.h):
// widens highlights smoothly as merged LOD ribbons grow wider, preventing straw streaks at 1.2..3 m.
float hairRoughnessLod(float baseRoughness, float wider, float wetness) {
  const float r = mix(baseRoughness, 0.22, clamp(wetness, 0.0, 1.0));
  return clamp(r + 0.09 * log2(max(wider, 1.0)), 0.20, 0.72);
  }

// Encodes effective roughness into G-buffer ORM.a in [0.55, 0.99] so orm.a > 0.5 holds and legacy orm.a == 1.0
// continues to decode to default HairRoughness (0.40) for hair cards and GRM1.
float hairEncodeOrmAlpha(float roughness) {
  const float t = clamp((roughness - 0.20) / (0.72 - 0.20), 0.0, 1.0);
  return 0.55 + (0.99 - 0.55) * t;
  }

#endif
