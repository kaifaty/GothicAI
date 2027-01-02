#ifndef WATER_BOWL_GLSL
#define WATER_BOWL_GLSL

#if defined(WATERFALL_VOLUME) || (defined(WATER) && MESH_TYPE==T_LANDSCAPE)
// Foam that the water of a baked fall leaves in its pool (WaterfallStream::prepareFoam): optical density and the
// velocity weighted by it. Slot 27 is the landscape seam buffer only in the opaque pass.
layout(binding=27,std430) readonly buffer PlungeGrid { float cells[]; } plunge;
const int plungeN=65;
bool plungeCell(vec3 p, int foamSite, out int base, out vec2 cell, out float weight) {
  for(int site=0;site<int(plunge.cells[0]);++site) {
    if(foamSite>=0 && site!=foamSite)
      continue;
    base=1+site*(4+3*plungeN*plungeN);
    float stepCm=plunge.cells[base+3];
    if(stepCm<=0.0 || abs(p.y-plunge.cells[base+1])>85.0)
      continue;
    cell=(p.xz-vec2(plunge.cells[base],plunge.cells[base+2]))/stepCm+vec2(32.0);
    vec2 edge=min(cell,vec2(64.)-cell);
    if(min(edge.x,edge.y)<=0.)
      continue;
    weight=smoothstep(0.,5.,min(edge.x,edge.y));
    return true;
    }
  return false;
  }

// density: slope along x per cm, value, slope along z.
bool plungeFoam(vec3 p, int foamSite, out vec3 density, out vec2 current, out float weight) {
  const int n=plungeN;
  int b;
  vec2 cell;
  if(!plungeCell(p,foamSite,b,cell,weight))
    return false;
  float stepCm=plunge.cells[b+3];
  int index=int(cell.x)+n*int(cell.y);
  int i=b+4+index;
  vec2 f=fract(cell);
  vec4 h=vec4(plunge.cells[i],plunge.cells[i+1],plunge.cells[i+n],plunge.cells[i+n+1]);
  float a=mix(h.x,h.y,f.x);
  float c=mix(h.z,h.w,f.x);
  density=vec3(mix(h.y-h.x,h.w-h.z,f.y)/stepCm,mix(a,c,f.y),(c-a)/stepCm);
  current=vec2(0.0);
  if(density.y>.001) {
    // Interpolate momentum first so empty neighbours cannot slow the pattern.
    int k=b+4+n*n+2*index;
    int l=k+2*n;
    vec2 m0=mix(vec2(plunge.cells[k],plunge.cells[k+1]),vec2(plunge.cells[k+2],plunge.cells[k+3]),f.x);
    vec2 m1=mix(vec2(plunge.cells[l],plunge.cells[l+1]),vec2(plunge.cells[l+2],plunge.cells[l+3]),f.x);
    current=mix(m0,m1,f.y)/density.y;
    }
  return true;
  }
#endif

#if defined(WATER) && (MESH_TYPE!=T_PFX)
#if MESH_TYPE==T_LANDSCAPE && !defined(GL_FRAGMENT_SHADER)
#include "water/water_surface.glsl"
layout(binding = L_WaterSurface) uniform sampler2D solverSurface;

// How far the solver's water under this sheet stands from the map's here (cm) and its slope along x and z. It fades
// with the distance from the camera by itself.
bool solverWaves(vec3 p, out float height, out vec2 slope) {
  const vec2 rel = p.xz - scene.waterSurface.xy;
  if(scene.waterSurface.w<=0.0 || min(rel.x,rel.y)<=0.0 || max(rel.x,rel.y)>=scene.waterSurface.z)
    return false;
  const vec2  at = p.xz/SurfaceCellCm - 0.5;
  const ivec2 i  = ivec2(floor(at));
  const vec2  f  = at - vec2(i);
  vec4 h = vec4(0.0);
  bool known = false;
  for(int k=0; k<4; ++k) {
    const vec4 s = texelFetch(solverSurface, (i+ivec2(k&1,k>>1)) & (SurfaceGrid-1), 0);
    float level;
    if(keptWater(s, level) && abs(level-p.y)<100.0) {
      h[k]  = s.z;
      known = true;
      }
    }
  const float a = mix(h.x,h.y,f.x), b = mix(h.z,h.w,f.x);
  height = mix(a,b,f.y);
  slope  = vec2(mix(h.y-h.x,h.w-h.z,f.y), b-a)/SurfaceCellCm;
  return known;
  }
#endif

// The waves of a sheet of water: the wind's, and with a material of its own the solver's on top of them.
void applyWaterWaves(inout vec3 worldPos, inout vec3 worldNormal, uint bucketId, out vec3 worldOffset) {
  worldOffset = vec3(0.0);

  const float waveMaxAmplitude = bucket[bucketId].waveMaxAmplitude;
  const uint  waterId          = bucket[bucketId].emberAuto;

  float amp = 0.0;
  if(waterId!=0u) {
    const float baseAmp = waveMaxAmplitude>0.0 ? waveMaxAmplitude * 0.5 : 18.0;
    amp = waterParams[waterId].waveScale * baseAmp;
    } else if(waveMaxAmplitude>0.0) {
    amp = waveAmplitude(waveMaxAmplitude);
    }

  vec3 n = dot(worldNormal, worldNormal)>1e-8 ? normalize(worldNormal) : vec3(0.0, 1.0, 0.0);
  if(amp>0.001) {
    Wave w = wave(worldPos, 0.0, waveIterationsLow, amp);
    worldOffset += w.offset;
    n = w.normal;
    }
#if MESH_TYPE==T_LANDSCAPE && !defined(GL_FRAGMENT_SHADER)
  float height;
  vec2  slope;
  if(waterId!=0u && solverWaves(worldPos, height, slope)) {
    worldOffset.y += height;
    n = normalize(vec3(n.x - slope.x*n.y, n.y, n.z - slope.y*n.y));
    }
#endif
  worldPos   += worldOffset;
  worldNormal = n;
  }

#endif
#endif
