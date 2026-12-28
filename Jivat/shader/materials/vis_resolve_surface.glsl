#ifndef VIS_RESOLVE_SURFACE_GLSL
#define VIS_RESOLVE_SURFACE_GLSL

// Modular surface-map helpers for Deferred VisBuffer Material Resolve (Stage 2B):
// Included ONLY by VIS_RESOLVE_SURFACE (Bin 4), VIS_RESOLVE_HEAVY (Bin 1), and the
// fullscreen unbinned fallback (zero VGPR/include footprint in LIGHT, FOLIAGE, LANDSCAPE).

struct VisShInp {
  vec3 pos;
  vec3 normal;
  vec2 uv;
  };
VisShInp shInp;
#include "materials/material_projection.glsl"
#include "materials/parallax.glsl"

void visProjectionPlanes(out Projection p, vec3 pos, vec3 rawNormal, vec3 dpdx, vec3 dpdy, bool fringeOnly) {
  p.on      = false;
  p.fringe  = false;
  p.fOrmSet = false;
  p.fk      = 1.0;
  p.fTex    = 0u;
  p.on      = (bucket[bucketId].flags & BK_PROJECTION) != 0u;
  if(!p.on)
    return;
  // Only the grass overlay needs biplanar coordinates on projected relief.
  const float edge = projectionFringeDistance();
  if(fringeOnly && edge>=1.0) {
    p.on = false;
    return;
    }
  const vec3 n = normalize(rawNormal);
  vec3 face = cross(dpdx, dpdy);
  face = dot(face, face) > 1e-20 ? normalize(face) : n;
  if(dot(face, n) < 0.0)
    face = -face;
  vec3 select = n;
  if(dot(face, n) < ProjectionLimitCos) {
    const vec3 side = n - face * dot(face, n);
    select = dot(side, side) > 1e-12 ? face * ProjectionLimitCos + normalize(side) * ProjectionLimitSin : face;
    }
  const vec3 a      = abs(select);
  const uint major  = (a.x >= a.y && a.x >= a.z) ? 0u : (a.y >= a.z ? 1u : 2u);
  const uint o1     = (major + 1u) % 3u;
  const uint o2     = (major + 2u) % 3u;
  const uint median = a[o1] >= a[o2] ? o1 : o2;
  vec2 w = clamp((vec2(a[major], a[median]) - ProjectionDiagonal) / (1.0 - ProjectionDiagonal), 0.0, 1.0);
  w = pow(w, vec2(ProjectionSharpness));
  const float r  = w.y / max(w.x + w.y, 1e-6);
  const float s0 = max(1.0 - r - ProjectionSkip, 0.0);
  const float s1 = max(r - ProjectionSkip, 0.0);
  p.w1 = s1 / (s0 + s1);
  p.n  = n;
  const float k     = bucket[bucketId].uvScale;
  const float frame = dot(n, cross(dpdx, dpdy)) < 0.0 ? -1.0 : 1.0;
  projectionPlane(p.uv0, p.dx0, p.dy0, p.t0, p.b0, major,  select, n, pos, dpdx, dpdy, k, frame);
  projectionPlane(p.uv1, p.dx1, p.dy1, p.t1, p.b1, median, select, n, pos, dpdx, dpdy, k, frame);
  projectionFringe(p, edge);
  }

struct AntitileCell {
  vec2 uv;
  vec2 cs;
  vec2 duvdx, duvdy;
  };

vec3 antitileRandom(ivec2 cell) {
  uint seed = uint(cell.x) * 0x9E3779B9u ^ uint(cell.y) * 0x85EBCA6Bu;
  uint x = wangHash(seed);
  uint y = wangHash(seed);
  uint z = wangHash(seed);
  return vec3(x >> 8, y >> 8, z >> 8) * (1.0 / 16777216.0);
  }

AntitileCell antitileCell(ivec2 id, vec2 uv, vec2 duvdx, vec2 duvdy, float cellSize, bool rotate) {
  vec3 random = antitileRandom(id);
  float angle = rotate ? random.z * (2.0 * M_PI) : 0.0;
  float c = cos(angle), s = sin(angle);
  mat2 rotation = mat2(c, s, -s, c);
  vec2 centre = vec2(float(id.x) + 0.5 * float(id.y),
                     0.86602540378 * float(id.y)) * cellSize;
  AntitileCell cell;
  cell.uv    = rotation * (uv - centre) + centre + random.xy;
  cell.cs    = vec2(c, s);
  cell.duvdx = rotation * duvdx;
  cell.duvdy = rotation * duvdy;
  return cell;
  }

vec2 antitileSlope(uint tId, AntitileCell cell) {
  nonuniformEXT uint texId = tId;
  vec4 nm = textureGrad(sampler2D(textureNormal[texId], samplerMain), cell.uv,
                        cell.duvdx * scene.mipGradScale, cell.duvdy * scene.mipGradScale);
  vec2 xy = nm.ag * 2.0 - 1.0;
  float z = sqrt(max(0.0, 1.0 - dot(xy, xy)));
  vec2 rotated = vec2(cell.cs.x * xy.x + cell.cs.y * xy.y,
                      -cell.cs.y * xy.x + cell.cs.x * xy.y);
  return rotated / max(z, 1e-3);
  }

vec3 antitileOrm(uint tId, AntitileCell cell) {
  nonuniformEXT uint texId = tId;
  return textureGrad(sampler2D(textureOrm[texId], samplerMain), cell.uv,
                     cell.duvdx * scene.mipGradScale, cell.duvdy * scene.mipGradScale).rgb;
  }

// Lightweight POM-to-displacement fade curve (exact mirror of dispFadeWeight in vis_displacement.glsl)
// so VIS_RESOLVE_SURFACE handles mid-range POM handoff without pulling vis_displacement.glsl or visDispPatches[].
float visDispFadeWeight(const float distCm, const uint dispFadePacked) {
  const float fadeStart = float(dispFadePacked & 0xFFFFu);
  const float fadeEnd   = float((dispFadePacked >> 16u) & 0xFFFFu);
  const float span      = fadeEnd - fadeStart;
  if(!(span > 0.0))
    return (distCm < fadeStart) ? 1.0 : 0.0;
  const float t = clamp((distCm - fadeStart) / span, 0.0, 1.0);
  return 1.0 - (t * t * (3.0 - 2.0 * t));
  }

#if defined(VIS_HAS_EMISSIVE)
float emberBreath(vec3 pos) {
  const float t = float(scene.tickCount32 % 62832u) * 0.001;
  const float a = sin(pos.x * 0.23 + t * 1.1) * sin(pos.z * 0.19 - t * 0.7);
  const float b = sin((pos.x - pos.z) * 0.11 + pos.y * 0.3 + t * 1.9);
  return 0.775 + 0.225 * (0.6 * a + 0.4 * b);
  }
#endif

#endif
