#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "materials/foliage_wind.glsl"
#include "grass/grass_common.glsl"
#include "common/env_field.glsl"

// A blade of grass (reports/engine/2026-11-14-grass-system): a tapering strip of up to four links of one length,
// made here from 16 bytes of the cell's buffer (Grass::Blade, common/graphics/grass/grassplace.h) and the vertex's
// number. No vertex buffer, no meshlets: the same path with mesh shaders and without.

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer Blades { uvec4 blade[]; };
// the ground material's painted texture, by the mesh's uv
layout(binding = 2) uniform sampler2D ground;
// of a ground with its own layers the sward's map, by the world's x and z (grass_layers.glsl); else the same texture
layout(binding = 3) uniform sampler2D sward;
#if defined(GRASS_GPU_CULL)
layout(binding = 4, std430) readonly buffer Compacted { uint compact[]; };
layout(binding = 5, std430) readonly buffer Windows { uvec2 windows[]; };
#else
// the frame's table of the draws' spans
layout(binding = 4, std430) readonly buffer Spans { uint span[]; };
#endif
layout(binding = 6) uniform sampler2D envFieldMap;
layout(binding = 7) uniform sampler2D grassBendCur;
layout(binding = 8) uniform sampler2D grassBendPrev;

layout(push_constant, std430) uniform Push {
  vec4  origin;       // cm: the corner of the cell less its margin, its lowest root in y
  float wind;         // the record's
  float translucency;
  uint  table;        // of the draw's spans, or the draw index with GRASS_GPU_CULL
  uint  segments;     // links of a blade in this cell: 4, 3, 2 or 1
  // The fine blades of the short sward (GrassField): x the width at the root, cm, y per step of the blade's bits;
  // z their own ring's full count to here, w into the ground from here to a quarter further. 0: a blade of the
  // scene's ring and widths
  vec4  shape;
  float swardK;       // repeats of the sward's map in a cm; 0: a ground without its own layers
  uint  pack;         // blades per instance
  uint  kind;         // GrassKindEar: stalks with an ear (grass_ear.glsl); 0: blades of grass
  } push;

layout(location = 0) out vec4 outColor;      // the painted ground under the root; w: 1 on a ground with its own layers,
                                             // 2 a stalk with an ear
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec4 outShade;      // the share of the blade's length, of the sun through, the dryness, the sheen
layout(location = 3) out vec3 outPrevStatic; // as Varyings of materials_common.glsl
layout(location = 4) out vec3 outPrevDelta;
layout(location = 5) out vec3 outRoot;       // on a ground with its own layers: the sward under the root
#if defined(GRASS_PLAIN)
layout(location = 6) out float outSide;      // -0.5..+0.5 across the blade width (0 at tip) for midrib & edge shading
#else
layout(location = 6) out vec4 outEar;        // a stalk's ear (grassEarCard): cm across, the share of its length, how close, its length
#endif
layout(location = 7) out vec4 outEnv;        // EnvField: r=fireHeat, g=burn, b=frost, a=updraft

out gl_PerVertex {
  vec4 gl_Position;
  };

// The tilt of the blade off the vertical grows along it: tilt(t) = a + b*t + c*t*t, in the world's x and z
struct Tilt {
  vec2  a;
  vec2  b;
  vec2  c;
  vec2  lean;   // of b: the wind's lean alone
  float droop;  // >0 enables true polar gravity droop (tall tips can arch past horizontal to ~123 deg)
  };

// Interactive radial parting around the hero's feet (fallback when multi-actor GPU bend grid is inactive).
vec2 bladeBend(vec3 root, vec4 bender) {
  if(bender.w<=0.0)
    return vec2(0.0);
  const vec3 d = root - bender.xyz;
  if(abs(d.y)>130.0)
    return vec2(0.0);
  const float r2 = dot(d.xz, d.xz);
  const float R  = bender.w;
  if(r2>=R*R)
    return vec2(0.0);
  const float dist    = sqrt(r2);
  const float falloff = 1.0 - smoothstep(14.0, R, dist);
  const vec2  dir     = dist>1.0 ? d.xz/dist : vec2(1.0, 0.0);
  return dir*(falloff*1.95);
  }

// GrassAuto v2: O(1) lookup into the 256x256 RGBA16F multi-actor elastic bend & trample trail field.
vec2 sampleGrassBendGrid(sampler2D bendTex, vec4 grid, vec3 root, vec4 fallbackBender, out float squash) {
  squash = 0.0;
  if(grid.w > 0.5) {
    const vec2 uv = (root.xz - grid.xy) * grid.z;
    if(uv.x >= 0.01 && uv.x <= 0.99 && uv.y >= 0.01 && uv.y <= 0.99) {
      const vec4  b     = textureLod(bendTex, uv, 0.0);
      const float hMask = 1.0 - smoothstep(90.0, 130.0, abs(root.y - b.w));
      squash            = clamp(b.z * hMask, 0.0, 1.0);
      return b.xy * hMask;
      }
    }
  return bladeBend(root, fallbackBender);
  }

// loc: the lean's pressure, the swing's share and the flutter's pressure of the place (foliageFrontAt)
// archScale: >0 enables natural gravity drooping arch along the upper blade (0 for stiff stalks/flora)
Tilt bladeTilt(vec2 fwd, float lean0, float height, float tuft, float own, float still, float archScale,
               vec4 wind, vec4 phase, vec4 swingOf, vec3 loc, vec3 root, vec2 bendVec) {
  Tilt r;
  const float rest = tan(lean0);
  if(archScale > 0.0) {
    // Natural cantilever blade curve: smooth curvature distributed across all 4 links (no polygonal knee kinks),
    // with ~22% of taller blades arching cleanly to horizontal / gentle overhang (~90..102 deg).
    const float hFlex     = clamp((height - 4.0) / 22.0, 0.28, 1.30);
    const float randArch  = fract(own * 7.31 + tuft * 3.17);
    const float randDroop = fract(own * 13.73 + tuft * 5.41);
    const float extraOver = randDroop > 0.78 ? 0.30 * (randDroop - 0.78) * 4.54 : 0.0;
    r.a     = fwd * (rest * 0.24);
    r.b     = fwd * (rest * 0.60) + bendVec;
    r.c     = fwd * (rest * 0.45 + 0.30 * archScale * hFlex * (0.45 + 0.95 * randArch));
    r.droop = archScale * hFlex * (0.16 + 0.34 * randArch + extraOver);
    } else {
    r.a     = fwd * (rest * 0.35);
    r.b     = fwd * (rest * 0.9) + bendVec;
    r.c     = vec2(0.0);
    r.droop = 0.0;
    }
  r.lean = vec2(0);
  if(wind.w<=0.0 || push.wind<=0.0)
    return r;
  const vec2 dir = wind.xy, across = vec2(-wind.y, wind.x);

  // the lean: the place's pressure on a rod of this length, and the two waves as a ripple on it
  const float w1 = sin(6.2831853*(fract(root.z/FoliageWave1Length) - phase.x));
  const float w2 = sin(6.2831853*(fract(dot(root.xz,FoliageWave2Dir)/FoliageWave2Length) - phase.y));
  const float g  = FoliageWave1Share*w1 + FoliageWave2Share*w2;
  const float sw = min(push.wind*loc.y*GrassSwingK, FoliageSwingMaxTan)*2.0*still;
  const float tl = min(2.0*tan(min(grassLeanAngle(height)*loc.x*push.wind*(FoliageWaveSteady + FoliageWaveSwing*g), 1.2)),
                       GrassLeanMaxTan - sw);
  r.lean = dir*max(tl,0.0);
  r.b   += r.lean;
  if(archScale > 0.0)
    r.c += r.lean * 0.25;

  // the swing: the blade's own about its lean, by its length; a tuft swings as one body, each blade a little late
  if(sw>0.0) {
    const float len = height<16.0 ? 12.0 : (height<32.0 ? 20.0 : 40.0);
    const float n1  = floor(FoliageSwingRate/sqrt(len)*(1.0 + FoliageSwingSpread*(fract(tuft*2.236068)-0.5)) + 0.5);
    const float n2  = n1 + FoliageSwingBeatMin + floor(fract(tuft*3.302776)*FoliageSwingBeatVar);
    const float a1  = 6.2831853*(fract(n1*swingOf.x) + fract(tuft*1.618034)) + own*0.9;
    const float a2  = 6.2831853*(fract(n2*swingOf.x) + tuft)                 - own*0.7;
    r.b += dir   *(sw*(FoliageSwing1Share*sin(a1) + FoliageSwing2Share*sin(a2)));
    r.b += across*(sw*FoliageSwingAcross*(FoliageSwing1Share*cos(a1) - FoliageSwing2Share*cos(a2)));
    }
  // the flutter: small and quick, each blade in its own step
  const float amp = 2.0*still*push.wind*(FoliageFlutterCalm + FoliageFlutterWind*min(loc.z,FoliageFlutterMaxQ));
  r.b += dir   *(amp*0.8*sin(6.2831853*(phase.z + tuft) + own*6.0));
  r.b += across*(amp*0.6*sin(6.2831853*(phase.w + fract(tuft*1.618034)) + own*7.8 + 1.7));
  return r;
  }

// The link's direction at t of the blade's length
vec3 bladeDir(Tilt tilt, float t) {
  vec2 v = tilt.a + (tilt.b + tilt.c * t) * t;
  if(tilt.droop <= 0.0) {
    const float l = length(v);
    if(l>3.0)
      v *= 3.0/l;
    return normalize(vec3(v.x, 1.0, v.y));
    }
  const float r   = length(v);
  const float ang = min(atan(r) + tilt.droop * t * (0.45 + 0.55 * t), 1.78);
  const vec2  hd  = r > 1e-4 ? v / r : vec2(1.0, 0.0);
  const float sA  = sin(ang);
  return vec3(hd.x * sA, cos(ang), hd.y * sA);
  }

// The point at link k of n: the links keep their length, so does the blade
vec3 bladePoint(Tilt tilt, int k, int n, float height) {
  vec3 p = vec3(0);
  const float step = 1.0/float(n);
  for(int i=0; i<k; ++i)
    p += bladeDir(tilt, (float(i)+0.5)*step);
  return p*(height*step);
  }

#if !defined(GRASS_PLAIN)
// Smooth integration up to an arbitrary normalized height tEnd in [0..1] (used by non-uniform flora stalks).
vec3 bladePointAt(Tilt tilt, float tEnd, int steps, float height) {
  if(tEnd <= 0.0)
    return vec3(0.0);
  const int   cnt = max(steps, 1);
  const float dt  = tEnd / float(cnt);
  vec3 p = vec3(0.0);
  for(int i = 0; i < cnt; ++i)
    p += bladeDir(tilt, (float(i) + 0.5) * dt);
  return p * (height * dt);
  }

#define GRASS_EAR_SHAPE 1
#define GRASS_FLORA_SHAPE 1
#include "grass/grass_ear.glsl"
#endif
#include "grass/grass_blade.glsl"

void hideBlade() {
  gl_Position   = vec4(uintBitsToFloat(0x7fc00000));
  outColor      = vec4(0);
  outNormal     = vec3(0,1,0);
  outShade      = vec4(0);
  outPrevStatic = vec3(0,0,1);
  outPrevDelta  = vec3(0);
  outRoot       = vec3(0);
#if defined(GRASS_PLAIN)
  outSide       = 0.0;
#else
  outEar        = vec4(0);
#endif
  outEnv        = vec4(0);
  }

void main() {
  const uint inst     = uint(gl_InstanceIndex);
  const bool isPacked = push.pack!=1u;
  const int n = int(push.segments);
  int vertex = gl_VertexIndex;
  uint bladeIndex;
#if defined(GRASS_GPU_CULL)
  const uvec2 window = windows[push.table];
  uint at = inst*push.pack;
  if(isPacked) {
    const int verts = 2*n+1;
    const int copy  = vertex/verts;
    vertex -= copy*verts;
    at += uint(copy);
    if(at>=window.y) {
      hideBlade();
      return;
      }
    }
  bladeIndex = compact[window.x+at];
#else
  // Each of the draw's 16 spans stores the exclusive instance end and the blade offset.
  // Packed spans also store the exclusive blade end, so the last pack cannot read past it.
  const uint stride   = isPacked ? 3u : 2u;
  uint       at       = push.table;
  if(inst>=span[at + stride*7u]) at += stride*8u;
  if(inst>=span[at + stride*3u]) at += stride*4u;
  if(inst>=span[at + stride])    at += stride*2u;
  if(inst>=span[at])             at += stride;

  const uint bladeOffset = span[at+1u];
  bladeIndex = inst + bladeOffset;
  if(isPacked) {
    const int verts = 2*n+1;
    const int copy  = vertex/verts;
    vertex -= copy*verts;
    bladeIndex = inst*push.pack + uint(copy) + bladeOffset;
    if(bladeIndex>=span[at+2u]) {
      hideBlade();
      return;
      }
    }
#endif
  const uvec4 b = blade[bladeIndex];

  const vec3  root   = grassBladeRoot(b, push.origin.xyz);
  const float lean0  = radians(8.0 + float(b.x >> 28)*(40.0/15.0));
  const float rank   = grassBladeRank(b);
  const float facing = float(b.z & 0xFFu)*(6.2831853/256.0);
  const float tuft   = float((b.z >> 8) & 0xFFu)/256.0;
  const vec2  gxz    = vec2(float((b.z >> 16) & 0xFFu) - 128.0, float(b.z >> 24) - 128.0)/127.0;
  const vec3  gn     = vec3(gxz.x, sqrt(max(1.0 - dot(gxz,gxz), 0.04)), gxz.y);
  const vec2  uv     = vec2(float(b.w & 0xFFFu), float((b.w >> 12) & 0xFFFu))/4096.0;
  const float dry    = float(b.w >> 28)/15.0;
#if !defined(GRASS_PLAIN)
  const bool  ear    = push.kind==GrassKindEar;
  const bool  flower = push.kind==GrassKindFlower;
  const bool  fern   = push.kind==GrassKindFern;
  const bool  cat    = push.kind==GrassKindCattail;
  const bool  flora  = flower || fern || cat;
#endif

  const vec4  ring = grassBladeRing(push.shape, scene.grassRing);
  const float d    = distance(root, scene.camPos);
  float       height = grassBladeHeight(b, push.kind, rank, ring, d);
  const uint  partsOff = grassPartsOff(ring.w);
#if !defined(GRASS_GPU_CULL)
  if(!grassBladeGrown(height, ring, partsOff)) {
    hideBlade();
    return;
    }
#endif
  const float depth     = (scene.viewProject*vec4(root,1.0)).w;
  const float widen     = grassBladeWiden(d, ring.x), thin = grassBladeThin(depth, scene.project[1][1], scene.screenRes.y);
  const float nearMask  = 1.0 - smoothstep(280.0, 1150.0, d);
  // Up close (< 11 m), genuine slender botanical grass proportions (~20:1..38:1); smoothly restores full coverage far away
  const float nearSlim  = mix(1.0, push.shape.x>0.0 ? 0.72 : mix(0.56, 0.74, clamp((height - 10.0)/26.0, 0.0, 1.0)), nearMask);
  const float width     = max(grassBladeWidth(b, push.shape)*nearSlim*widen, thin);

  // the vertex: two at each link, one at the tip
  int   k    = min(vertex >> 1, n);
  float t    = float(k)/float(n);
  float side = k==n ? 0.0 : ((vertex & 1)==0 ? -0.5 : 0.5);

  // the strip's width is never edge-on to the eye (relaxed near the camera for true 3D depth instead of flat stickers)
  const vec2  fwd   = vec2(cos(facing), sin(facing));
  const vec2  eye   = normalize(scene.camPos.xz - root.xz + vec2(1e-3,0.0));
  const vec2  perp  = vec2(-eye.y, eye.x);
  const vec2  s0    = vec2(-fwd.y, fwd.x);
  const float sp    = dot(s0,perp);
  const float edgeMin = mix(0.35, 0.22, nearMask);
  const vec2  s1    = normalize(eye*(dot(s0,eye)*0.3) + perp*((sp>=0.0 ? 1.0 : -1.0)*max(abs(sp), edgeMin)));
  vec3        sideV = vec3(s1.x, 0.0, s1.y);

  const vec4  env   = sampleEnvFieldLod(envFieldMap, scene.envField, root.xz);
  // Burned grass shrivels to scorched stubble; frozen grass stiffens against the wind
  const float baseHeight = height * mix(1.0, 0.28, env.g);
  float       squashCur  = 0.0;
  const vec2  bendCur    = sampleGrassBendGrid(grassBendCur, scene.grassBendGrid, root, scene.grassBender, squashCur);
  height                 = baseHeight * (1.0 - 0.22 * squashCur);
  const float still = (1.0 - smoothstep(GrassStillFrom, GrassStillTo, d)) * (1.0 - 0.90 * env.b);
  const vec3  loc   = foliageFrontAt(root.z, scene.foliageFront.xy, scene.foliageFrontK, scene.foliageWind, scene.foliageSwing);
  const vec4  windE = vec4(scene.foliageWind.xy, scene.foliageWind.z * (1.0 - 0.85 * env.b), scene.foliageWind.w);
#if defined(GRASS_PLAIN)
  const float archScale = push.shape.x > 0.0 ? 0.35 : 1.0;
#else
  const float archScale = (ear || flora) ? 0.0 : (push.shape.x > 0.0 ? 0.35 : 1.0);
#endif
  const Tilt  tilt  = bladeTilt(fwd, lean0, height, tuft, rank, still, archScale, windE, scene.foliagePhase,
                                scene.foliageSwing, loc, root, bendCur);
  vec3        dir   = bladeDir(tilt, t);
  vec3        stem  = bladePoint(tilt, k, n, height);
  float       across = (n==1) ? width : (k==n ? 0.0 : max(width * grassBladeProfile(t), thin * mix(0.95, 0.58, t)));
#if !defined(GRASS_PLAIN)
  // a stalk with an ear: its own nodes and widths, the ear hangs over by the blade's three bits
  const float droop = mix(GrassEarDroopMin, GrassEarDroopMax, float((b.w >> 24) & 0xFu)/7.0);
  // seen close a stalk of four links has its ear as a card (grassEarCard)
  const float close = ear && n==4 ? 1.0 - smoothstep(GrassEarNearFrom, GrassEarNearTo, d) : 0.0;
  const float top   = mix(GrassEarTopFar, GrassEarTopNear, close);
  outEar = vec4(0);
  if(ear) {
    const vec3 widths = vec3(GrassEarStalkWidth, mix(GrassEarStalkWidth, GrassEarCardBase, close),
                             mix(GrassEarWidth, GrassEarCardWidth, close));
    const GrassEarVertex e = grassEarVertex(vertex, n, top, max(widths*widen, vec3(thin)));
    k     = e.k;
    t     = e.t;
    side  = e.side;
    dir   = grassEarDir(tilt, fwd, droop, t);
    stem  = grassEarPoint(tilt, fwd, droop, k, n, top, height);
    across= e.width;
    sideV = grassEarAxis(dir, scene.camPos - (root+stem), sideV);
    outEar = vec4(side*across, (t-GrassEarFrom)/(1.0-GrassEarFrom), close, height*(1.0-GrassEarFrom));
    } else if(flower) {
    const float closeFl = 1.0 - smoothstep(1400.0, 2800.0, d);
    const float headW   = max(GrassFlowerCardWidth * (0.72 + 0.38 * float((b.w >> 24) & 0xFu) / 15.0) * mix(0.65, 1.0, closeFl), thin);
    const float stemW   = max(GrassFlowerStemWidth * widen, thin);
    const GrassFloraVertex fv = grassFlowerVertex(vertex, n, stemW, headW);
    k      = fv.k;
    t      = fv.t;
    side   = fv.side;
    dir    = bladeDir(tilt, t);
    stem   = bladePointAt(tilt, t, max(k, 1), height);
    across = fv.width;
    sideV  = grassEarAxis(dir, scene.camPos - (root + stem), sideV);
    outEar = vec4(fv.cardUV, closeFl, float(b.w >> 28));
    } else if(fern) {
    const float closeFn = 1.0 - smoothstep(1200.0, 2800.0, d);
    const float maxW    = max(GrassFernMaxWidth * (0.75 + 0.35 * float((b.w >> 24) & 0xFu) / 15.0), thin);
    const float baseW   = max(GrassFernBaseWidth * widen, thin);
    const GrassFloraVertex fv = grassFernVertex(vertex, n, baseW, maxW);
    k      = fv.k;
    t      = fv.t;
    side   = fv.side;
    dir    = bladeDir(tilt, t);
    stem   = bladePoint(tilt, k, n, height);
    across = fv.width;
    outEar = vec4(fv.cardUV, closeFn, float(b.w >> 28));
    } else if(cat) {
    const float closeCt = 1.0 - smoothstep(1600.0, 3400.0, d);
    const float headW   = max(GrassCattailHeadWidth * mix(1.0, min(widen, 2.0), 0.35), thin);
    const float stemW   = max(GrassCattailStemWidth * widen, thin);
    const GrassFloraVertex fv = grassCattailVertex(vertex, n, stemW, headW);
    k      = fv.k;
    t      = fv.t;
    side   = fv.side;
    dir    = bladeDir(tilt, t);
    stem   = bladePointAt(tilt, t, max(k, 1), height);
    across = fv.width;
    sideV  = grassEarAxis(dir, scene.camPos - (root + stem), sideV);
    outEar = vec4(fv.cardUV, closeCt, float(b.w >> 28));
    }
#else
  // Gentle spiral twist around the blade tangent in the near zone (peaks mid-blade, never twists tip edge-on)
  if(n >= 2 && nearMask > 0.001) {
    const float twHash = fract(rank * 17.37 + tuft * 9.13);
    const float twSign = twHash >= 0.5 ? 1.0 : -1.0;
    const float twAng  = nearMask * twSign * mix(0.20, 0.62, fract(twHash * 2.0)) * t * (1.25 - 0.35 * t);
    vec3 sOrtho = sideV - dir * dot(sideV, dir);
    const float sLen = length(sOrtho);
    if(sLen > 1e-3) {
      sOrtho /= sLen;
      const vec3 bNorm = cross(dir, sOrtho);
      sideV = sOrtho * cos(twAng) + bNorm * sin(twAng);
      }
    }
  outSide = side;
#endif
  const vec3  off   = sideV*(side*across);
  const vec3  pos   = root + stem + off;

  const vec4 clip = scene.viewProject*vec4(pos,1.0);
  gl_Position = clip;
  if(scene.motionVectors!=0u) {
    // where the previous frame's wind & elastic bending had the vertex; what depends on the camera is this frame's in both
    const vec3 locP  = foliageFrontAt(root.z, scene.foliageFront.zw, scene.foliageFrontK, scene.foliageWindPrev,
                                      scene.foliageSwingPrev);
    const vec4 windEP = vec4(scene.foliageWindPrev.xy, scene.foliageWindPrev.z * (1.0 - 0.85 * env.b), scene.foliageWindPrev.w);
    float      squashPrev = 0.0;
    const vec2 bendPrev   = sampleGrassBendGrid(grassBendPrev, scene.grassBendGridPrev, root, scene.grassBenderPrev, squashPrev);
    const float heightPrev = baseHeight * (1.0 - 0.22 * squashPrev);
    const Tilt tiltP = bladeTilt(fwd, lean0, heightPrev, tuft, rank, still, archScale, windEP, scene.foliagePhasePrev,
                                 scene.foliageSwingPrev, locP, root, bendPrev);
    vec3 stemPrev;
#if !defined(GRASS_PLAIN)
    if(ear)
      stemPrev = grassEarPoint(tiltP, fwd, droop, k, n, top, heightPrev);
    else if(flower || cat)
      stemPrev = bladePointAt(tiltP, t, max(k, 1), heightPrev);
    else
#endif
      stemPrev = bladePoint(tiltP, k, n, heightPrev);
    const vec3 prev  = root + stemPrev + off;
    outPrevStatic = (scene.reprojectClip*clip).xyw;
    outPrevDelta  = (scene.viewProjectPrev*vec4(prev - pos,0.0)).xyw;
    } else {
    outPrevStatic = vec3(0,0,1);
    outPrevDelta  = vec3(0);
    }

  // The colour of the painted ground under the root, from a coarse level of its texture: the strokes of the
  // painted grass pass into the blades as patches. The pixel makes the blade's tone of it (grass.frag). On a ground
  // with its own layers the painted texture is not drawn, but the blades keep its colours: the root alone is of
  // the sward it stands in
  const bool  own  = push.swardK>0.0 && (partsOff & GrassPartLayers)==0u;
  const float lean = length(tilt.lean);
#if defined(GRASS_PLAIN)
  const float kindCode = own ? 1.0 : 0.0;
#else
  const float kindCode = ear ? 2.0 : (flower ? 3.0 : (fern ? 4.0 : (cat ? 5.0 : (own ? 1.0 : 0.0))));
#endif
  vec3 groundCol = textureLod(ground, uv, max(float(textureQueryLevels(ground)) - 6.0, 0.0)).rgb;
  vec3 rootCol   = own ? textureLod(sward, root.xz*push.swardK, max(float(textureQueryLevels(sward)) - 6.0, 0.0)).rgb : groundCol;
  float bladeDry = dry;
#if defined(GRASS_PLAIN)
  // Per-blade biological diversity inside every tuft: intermix young dark-green shoots, olive mature blades,
  // and ~15% individual dry/straw stems (mean tint ~1.00 so distant meadow tone is unchanged)
  const float colHash1  = fract(rank * 29.13 + tuft * 11.71 + facing * 1.37);
  const float colHash2  = fract(rank * 43.71 + tuft * 23.19);
  bladeDry              = colHash1 > 0.85 ? max(dry, mix(0.65, 1.0, (colHash1 - 0.85) * (1.0 / 0.15)))
                        : (colHash1 < 0.18 ? dry * 0.35 : clamp(dry + (colHash1 - 0.5) * 0.24, 0.0, 1.0));
  const float valJitter = mix(0.86, 1.13, colHash2);
  const vec3  hueShift  = mix(vec3(0.95, 1.03, 0.94), vec3(1.06, 0.98, 0.90), colHash1);
  const vec3  bladeTint = mix(vec3(1.0), hueShift * valJitter, 0.45 + 0.55 * nearMask);
  groundCol *= bladeTint;
  rootCol   *= mix(1.0, valJitter, 0.35);
#endif
  outColor = vec4(groundCol, kindCode);
  outRoot  = rootCol;
  outShade = vec4(t, push.translucency, bladeDry, GrassLeanSheen*min(lean/(0.5*GrassLeanMaxTan), 1.0));
  outEnv   = env;

  // Seamless ground-normal match at the root, transitioning to the twisted V-folded blade normal toward the tip
  vec3 face = cross(sideV, dir);
  if(face.y<0.0)
    face = -face;
  face = normalize(face + sideV*(side*2.15));
  const float bladeN = mix(0.18, 0.72, t);
  outNormal = normalize(mix(gn, face, bladeN) - vec3(tilt.lean.x, 0.0, tilt.lean.y)*(t*GrassNormalLean*0.5));
  if((partsOff & GrassPartNormal)!=0u)
    outNormal = gn;
  // the vertex stage's cost by difference: everything above is done, and the vertex leaves by the right plane
  if((partsOff & GrassPartOffscreen)!=0u)
    gl_Position = vec4(4.0*(abs(clip.w)+1.0), clip.y, clip.z, abs(clip.w)+1.0);
  }
