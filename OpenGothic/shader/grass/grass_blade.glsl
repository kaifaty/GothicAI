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
// Plain blades (kind 0/1) get natural 3-tier height diversity (short understory, main turf, tall wild arching stems)
// shared identically between grass.vert and grass_cull.comp.
float grassBladeHeight(uvec4 b, uint kind, float rank, vec4 ring, float d) {
  float height = float((b.y >> 16) & 0xFFu)*grassKindHeightStep(kind);
  if(kind<=1u) {
    const float hr = fract(rank * 53.17 + float(b.z & 0xFFFFu) * 0.0001937);
    float tier;
    if(kind==1u) {
      tier = hr < 0.42 ? (0.50 + hr * (0.34 / 0.42))
           : (hr < 0.84 ? (0.84 + (hr - 0.42) * (0.32 / 0.42))
                        : (1.16 + (hr - 0.84) * (0.28 / 0.16)));
      } else {
      tier = hr < 0.32 ? (0.42 + hr * (0.34 / 0.32))
           : (hr < 0.78 ? (0.76 + (hr - 0.32) * (0.42 / 0.46))
                        : (1.18 + (hr - 0.78) * (0.34 / 0.22)));
      }
    height *= tier;
    }
  const float grow = clamp((ring.x/max(d,1.0)*1.12 - rank)/0.12, 0.0, 1.0);
  return height*(grow*(1.0 - smoothstep(ring.y, ring.z, d)));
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
