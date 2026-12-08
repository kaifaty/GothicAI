#ifndef GRASS_BLADE_GLSL
#define GRASS_BLADE_GLSL

#include "grass/grass_common.glsl"
#include "grass/grass_ear.glsl"
#include "grass/grass_flora.glsl"

vec3 grassBladeRoot(uvec4 b, vec3 origin) {
  return origin + vec3(float(b.x & 0x3FFFu), float((b.y & 0xFFFFu)*2u), float((b.x >> 14) & 0x3FFFu))*(1.0/16.0);
  }

float grassBladeRank(uvec4 b) {
  return (float(b.y >> 24) + 0.5)/256.0;
  }

vec4 grassBladeRing(vec4 shape, vec4 sceneRing) {
  return shape.x>0.0 ? vec4(shape.z, shape.w, shape.w*1.25, sceneRing.w) : sceneRing;
  }

// Past the full ring a share full/d of the blades is left. A blade shrinks into the ground before it is dropped.
// Plain blades (kind 0/1) get wide natural 5-tier height diversity (low sprouts, main turf, tall blades,
// overarching wild stems, rare 45..60 cm flowering culms — mean ~0.94) shared identically between grass.vert and grass_cull.comp.
float grassBladeHeight(uvec4 b, uint kind, float rank, vec4 ring, float d) {
  float height = float((b.y >> 16) & 0xFFu)*grassKindHeightStep(kind);
  if(kind<=1u) {
    const float hr = fract(rank * 53.17 + float(b.z & 0xFFFFu) * 0.0001937);
    float tier;
    if(kind==1u) {
      tier = hr < 0.36 ? (0.34 + hr * (0.38 / 0.36))
           : (hr < 0.78 ? (0.72 + (hr - 0.36) * (0.44 / 0.42))
                        : (1.16 + (hr - 0.78) * (0.42 / 0.22)));
      } else {
      tier = hr < 0.26 ? (0.26 + hr * (0.32 / 0.26))
           : (hr < 0.64 ? (0.58 + (hr - 0.26) * (0.46 / 0.38))
           : (hr < 0.86 ? (1.04 + (hr - 0.64) * (0.40 / 0.22))
           : (hr < 0.96 ? (1.44 + (hr - 0.86) * (0.41 / 0.10))
                        : (1.85 + (hr - 0.96) * (0.40 / 0.04)))));
      }
    height *= tier;
    } else if(kind == GrassKindFlower) {
    const uint sp = b.w >> 28;
    if(sp == 10u || sp == 11u)
      height *= 0.48; // low tucked broadleaf clover & plantain ground rosette (11..16 cm)
    else if(sp == 15u)
      height *= 1.24; // slender tall airy wild grass panicles rising above the canopy (32..46 cm)
    else
      height *= 0.72; // delicate wildflower sprays nestled naturally among the grass blades (17..26 cm)
    }
  const float grow = clamp((ring.x/max(d,1.0)*1.12 - rank)/0.12, 0.0, 1.0);
  return height*(grow*(1.0 - smoothstep(ring.y, ring.z, d)));
  }

// Organic 2x2 Voronoi micro-rosette clumping (Ø 3..7 cm root crowns, 4..7 fanning blades per tussock):
// pulls isolated grid blades into tight natural root tufts projected onto the local ground plane (zero extra tris,
// preserves CPU placementKept digest). Max horizontal shift <= 7.5 cm, vertical projection clamped to +-5 cm.
struct GrassRosette {
  vec3  root;
  vec2  outDir; // outward radial direction from rosette center
  float rim;    // 0 = upright inner heart, 1 = fanning outer rim
  float hScale; // subtle per-rosette coherent height scale (0.86..1.16)
  };

GrassRosette grassMicroRosette(vec3 root, vec3 gn, uint kind, float rank, float tuft) {
  GrassRosette r;
  r.root   = root;
  r.outDir = vec2(cos(rank * 6.2831853), sin(rank * 6.2831853));
  r.rim    = 0.5;
  r.hScale = 1.0;
  if(kind > 1u)
    return r;

  const float stepCm = kind == 1u ? 11.0 : 15.0;
  const vec2  p      = root.xz / stepCm;
  const ivec2 base   = ivec2(floor(p - 0.5));
  vec2        bestC  = root.xz;
  float       bestD2 = 1e9;
  uint        bestH  = 0u;
  for(int oz = 0; oz <= 1; ++oz) {
    for(int ox = 0; ox <= 1; ++ox) {
      const ivec2 cell = base + ivec2(ox, oz);
      const uint  h    = grassHash(cell.x, cell.y, 0x7A3Du);
      const vec2  jit  = 0.15 + 0.70 * vec2(float(h & 0xFFu), float((h >> 8) & 0xFFu)) * (1.0 / 255.0);
      const vec2  c    = (vec2(cell) + jit) * stepCm;
      const vec2  d    = root.xz - c;
      const float d2   = dot(d, d);
      if(d2 < bestD2) {
        bestD2 = d2;
        bestC  = c;
        bestH  = h;
        }
      }
    }

  const float dist   = sqrt(bestD2);
  const vec2  delta  = root.xz - bestC;
  const vec2  dir    = dist > 0.05 ? delta / dist : r.outDir;
  const float crownR = kind == 1u ? 2.4 : mix(1.4, 3.4, float((bestH >> 16) & 0xFFu) * (1.0 / 255.0));
  const float pull   = kind == 1u ? 0.36 : mix(0.62, 0.80, fract(rank * 11.37 + tuft * 5.19));
  const float pulled = dist > crownR ? (crownR + (dist - crownR) * (1.0 - pull)) : dist;
  const float clampedDist = max(pulled, dist - 7.5);
  const vec2  newXZ  = bestC + dir * clampedDist;
  const vec2  moveXZ = newXZ - root.xz;
  const float dy     = clamp(-dot(moveXZ, gn.xz) / max(gn.y, 0.35), -5.0, 5.0);

  r.root   = vec3(newXZ.x, root.y + dy, newXZ.y);
  r.outDir = dir;
  r.rim    = clamp(clampedDist / max(crownR * 1.45, 1.0), 0.0, 1.0);
  r.hScale = kind == 1u ? mix(0.92, 1.08, float((bestH >> 24) & 0xFFu) * (1.0 / 255.0))
                        : mix(0.86, 1.16, float((bestH >> 24) & 0xFFu) * (1.0 / 255.0));
  return r;
  }

bool grassBladeGrown(float height, vec4 ring, uint partsOff) {
  return !(height<=0.05 || ring.w<0.75 || (partsOff & GrassPartHide)!=0u);
  }

float grassBladeWidth(uvec4 b, vec4 shape) {
  const float width = float((b.w >> 24) & 0xFu);
  return shape.x>0.0 ? shape.x + width*shape.y : GrassWidth + width*GrassWidthStep;
  }

float grassBladeWiden(float d, float full) {
  return clamp(d/full, 1.0, 8.0);
  }

float grassBladeThin(float depth, float projectY, int screenHeight) {
  const float pixel = 2.0*max(depth,1.0)/(abs(projectY)*float(screenHeight));
  return 1.3*pixel;
  }

#endif
