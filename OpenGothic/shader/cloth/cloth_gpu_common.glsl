#ifndef CLOTH_GPU_COMMON_GLSL
#define CLOTH_GPU_COMMON_GLSL

// Shared structures, rest-mesh generator and analytical capsule collision for ClothGpu
// (Stage 2 of docs/physics-fx-architecture.md).
// Mirror on CPU: OpenGothic/common/graphics/clothgpu.h — keep layouts in sync.

const uint ClothGpuMaxVerts    = 65536u;
const uint ClothGpuMaxGridSide = 16u;
const uint ClothGpuMaxCapsules = 8u;

const uint ClothPinTop    = 0u; // cape, vertical banner, curtain (row == 0)
const uint ClothPinLeft   = 1u; // horizontal flag on pole (col == 0)
const uint ClothPinAwning = 2u; // market awning / canopy (row == 0 and row == rows - 1)

const uint ClothFlagReset    = 1u << 0u;
const uint ClothFlagHasFloor = 1u << 1u;

struct ClothCapsuleGpu {
  vec4 aRadius; // xyz: world endpoint A (cm), w: radius (cm)
  vec4 bPad;    // xyz: world endpoint B (cm), w: friction [0..1]
  };

struct ClothInstanceGpu {
  mat4            anchorMat; // local cloth space -> world space (cm)
  vec4            dims;      // x: widthTop, y: widthBot, z: height (cm), w: floorY (cm)
  uvec4           grid;      // x: cols, y: rows, z: vertOffset, w: pinMode | flags<<8 | preset<<16
  vec4            physics;   // x: complianceStruct, y: complianceBend, z: damping, w: aeroDrag
  vec4            windFade;  // x: windScale, y: flutterScale, z: lodBlend [0..1], w: frostStiffness [0..1]
  vec4            colorMain; // rgb: sRGB albedo, a: roughness
  vec4            colorTrim; // rgb: sRGB trim color, a: burnMask [0..1]
  uvec4           capInfo;   // x: capsuleCount (0..8), y: seed, z: reserved, w: reserved
  ClothCapsuleGpu capsules[8];
  };

vec3 clothRestLocal(uint c, uint r, uint cols, uint rows, vec4 dims, uint pinMode) {
  const float u = float(c) / float(max(cols - 1u, 1u));
  const float v = float(r) / float(max(rows - 1u, 1u));
  if(pinMode == ClothPinLeft) {
    // Horizontal flag attached at col == 0 extending along +X, width along Y
    return vec3(u * dims.z, (0.5 - v) * dims.x, 0.0);
    }
  if(pinMode == ClothPinAwning) {
    // Overhead market canopy attached along front & back beams, sagging along -Y
    return vec3((u - 0.5) * dims.x, 0.0, (v - 0.5) * dims.z);
    }
  // Cape / vertical banner / curtain: hangs along -Y from top edge row == 0
  const float wRow = mix(dims.x, dims.y, v);
  return vec3((u - 0.5) * wRow, -v * dims.z, 0.0);
  }

bool clothIsPinned(uint c, uint r, uint cols, uint rows, uint pinMode) {
  if(pinMode == ClothPinLeft)
    return c == 0u;
  if(pinMode == ClothPinAwning)
    return (r == 0u) || (r + 1u == rows);
  return r == 0u;
  }

vec3 clothProjectCapsule(vec3 p, inout vec3 pPrev, ClothCapsuleGpu cap) {
  const vec3  ca   = cap.aRadius.xyz;
  const float rad  = cap.aRadius.w;
  const vec3  cb   = cap.bPad.xyz;
  const vec3  ab   = cb - ca;
  const float ab2  = dot(ab, ab);
  const float t    = (ab2 > 1e-6) ? clamp(dot(p - ca, ab) / ab2, 0.0, 1.0) : 0.0;
  const vec3  cPt  = ca + ab * t;
  const vec3  diff = p - cPt;
  const float dist = length(diff);
  if(dist < rad) {
    const vec3 n = (dist > 1e-5) ? (diff / dist) : vec3(0.0, 0.0, 1.0);
    p = cPt + n * rad;
    const vec3  v  = p - pPrev;
    const float vn = dot(v, n);
    if(vn < 0.0) {
      const float fric = clamp(cap.bPad.w, 0.0, 0.95);
      const vec3  vT   = v - n * vn;
      pPrev = p - vT * (1.0 - fric);
      }
    }
  return p;
  }

// Lightweight analytical cloth wave for seamless far distance transition (55..75 m)
vec3 clothAnalyticPos(vec3 restWorld, uint c, uint r, uint cols, uint rows, uint pinMode,
                      float timeSec, vec3 windDir, float windSpeed, float seedF) {
  if(clothIsPinned(c, r, cols, rows, pinMode))
    return restWorld;
  const float u = float(c) / float(max(cols - 1u, 1u));
  const float v = float(r) / float(max(rows - 1u, 1u));
  float freeW = v;
  if(pinMode == ClothPinLeft)
    freeW = u;
  else if(pinMode == ClothPinAwning)
    freeW = 4.0 * v * (1.0 - v);

  const float ph   = timeSec * 4.2 - (u * 5.0 + v * 6.5) + seedF * 6.2831853;
  const float wave = sin(ph) * 0.65 + cos(ph * 1.7 + u * 4.0) * 0.35;
  const float amp  = clamp(windSpeed * 0.015, 2.0, 14.0) * freeW;
  const vec3  sag  = (pinMode == ClothPinAwning) ? vec3(0.0, -10.0 * freeW, 0.0) : vec3(0.0);
  return restWorld + sag + windDir * (amp * (0.45 + 0.55 * wave)) + vec3(0.0, amp * 0.15 * wave, 0.0);
  }

#endif
