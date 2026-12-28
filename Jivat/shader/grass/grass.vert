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
layout(location = 6) out vec4  outBlade;     // x: side*uvW (projective), y: t along blade, z: uvW, w: stripIdx+1 (0=procedural)
#else
layout(location = 6) out vec4  outEar;       // ear/procedural flora, or 3D flora atlas (x=U, y=V, z=2.0, w=species)
#endif
layout(location = 7) out vec4  outEnv;       // EnvField: r=fireHeat, g=burn, b=frost, a=updraft
layout(location = 8) out vec3  outTangent;   // analytical width tangent for noise-free tangent-space normal map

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
    // Natural cantilever blade curve with organic 3D sideways curl (breaks rigid parallel-quill alignment).
    // Short shoots fan wildly in all directions; tall blades arch smoothly to horizontal / gentle overhang (~105 deg).
    const float hFlex     = clamp((height - 3.0) / 22.0, 0.34, 1.35);
    const float randArch  = fract(own * 7.31 + tuft * 3.17);
    const float randDroop = fract(own * 13.73 + tuft * 5.41);
    const float randCurl  = fract(own * 19.87 + tuft * 11.23) - 0.5;
    const float extraOver = randDroop > 0.78 ? 0.24 * (randDroop - 0.78) * 4.54 : 0.0;
    const vec2  sideDir   = vec2(-fwd.y, fwd.x);
    const vec2  curlVec   = sideDir * (randCurl * archScale * (0.28 + 0.38 * hFlex));
    r.a     = fwd * (rest * 0.26);
    r.b     = fwd * (rest * 0.58) + curlVec * 0.50 + bendVec;
    r.c     = fwd * (rest * 0.42 + 0.28 * archScale * hFlex * (0.45 + 0.90 * randArch)) + curlVec;
    r.droop = archScale * hFlex * (0.15 + 0.30 * randArch + extraOver);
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

  // the lean: the place's pressure on a rod of this length, and coherent 2D rolling meadow wind waves
  const float w1 = sin(6.2831853*(fract(root.z/FoliageWave1Length) - phase.x));
  const float w2 = sin(6.2831853*(fract(dot(root.xz,FoliageWave2Dir)/FoliageWave2Length) - phase.y));
  const float g  = FoliageWave1Share*w1 + FoliageWave2Share*w2;
  const float waveAmp = archScale > 0.0 ? mix(0.16, 0.34, clamp(push.wind, 0.0, 1.0)) : FoliageWaveSwing;
  const float sw = min(push.wind*loc.y*GrassSwingK, FoliageSwingMaxTan)*2.0*still;
  const float tl = min(2.0*tan(min(grassLeanAngle(height)*loc.x*push.wind*((1.0 - waveAmp) + waveAmp*g), 1.2)),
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
  if(still > 0.0) {
    const float amp = 2.0*still*push.wind*(FoliageFlutterCalm + FoliageFlutterWind*min(loc.z,FoliageFlutterMaxQ));
    r.b += dir   *(amp*0.8*sin(6.2831853*(phase.z + tuft) + own*6.0));
    r.b += across*(amp*0.6*sin(6.2831853*(phase.w + fract(tuft*1.618034)) + own*7.8 + 1.7));
    }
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
  // Rotate the unit tangent (r,1) by the droop directly. The angle stays in [0,pi],
  // so its cosine also gives the original 1.66 radian limit. Used for both motion samples.
  const float a   = tilt.droop * t * (0.45 + 0.55 * t);
  const float s   = sin(a), c = cos(a);
  const vec2  dir = vec2(r*c + s, c - r*s) * inversesqrt(1.0 + dot(v,v));
  const vec2  sc  = dir.y < cos(1.66) ? vec2(sin(1.66),cos(1.66)) : dir;
  const vec2  hd  = r > 1e-4 ? v / r : vec2(1.0, 0.0);
  return vec3(hd.x * sc.x, sc.y, hd.y * sc.x);
  }

// The point at link k of n: the links keep their length, so does the blade
vec3 bladePoint(Tilt tilt, int k, int n, float height) {
  if(k <= 0)
    return vec3(0.0);
  // Phase 7.1b: 3-point Gauss-Legendre quadrature on [0, k/n] for deep macro/ultra strips (k >= 5):
  // exact up to degree 5 (< 0.02 cm error on 30 cm blades), cutting atan/sin/cos iterations 2x-4x.
  if(k >= 5) {
    const float tEnd  = float(k) / float(n);
    const float halfT = 0.5 * tEnd;
    const float off   = halfT * 0.7745966692; // sqrt(3/5)
    return (5.0 * bladeDir(tilt, halfT - off) +
            8.0 * bladeDir(tilt, halfT) +
            5.0 * bladeDir(tilt, halfT + off)) * (height * tEnd * (1.0 / 18.0));
    }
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
  outBlade      = vec4(0);
#else
  outEar        = vec4(0);
#endif
  outEnv        = vec4(0);
  outTangent    = vec3(1,0,0);
  }

void main() {
  const uint inst     = uint(gl_InstanceIndex);
  const bool isPacked = push.pack!=1u;
  const int  n        = int(push.segments & 0xFFu);
  const bool bladeTex = (push.segments & 0x100u)!=0u;
  const bool vBladeOn = (push.segments & 0x200u)!=0u;
  const int  verts    = (n == 5) ? 18 : ((n == 6) ? 8 : ((n == 7) ? 13 : ((n == 8) ? 29 :
                        ((n == 9) ? 10 : ((n == 10) ? 45 : ((n == 11) ? 26 : ((n == 12) ? 111 :
                        ((n == 13) ? 74 : (2*n + 1)))))))));
  int vertex = gl_VertexIndex;
  uint bladeIndex;
#if defined(GRASS_GPU_CULL)
  const uvec2 window = windows[push.table];
  uint at = inst*push.pack;
  if(isPacked) {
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

  // Decode GPU multi-blade clump folding:
  //   mode 8  (Clump3NearLink):  5+4+4 segs     (29 verts, 1.8..5.5 m meadow)
  //   mode 9  (Clump2MidLink):   2+2 segs       (10 verts, 5.5..14 m meadow / 2.4..14 m forest)
  //   mode 10 (Clump3UltraLink): 7+7+7 segs     (45 verts, 0.6..1.8 m meadow)
  //   mode 11 (Clump2NearLink):  6+6 segs       (26 verts, 0.6..2.4 m forest)
  //   mode 12 (Clump3MacroLink): 12+12+12 V-3D  (111 verts, <0.6 m sq -> 0..2.6 m meadow, 3-wide folded V-trough)
  //   mode 13 (Clump2MacroLink): 12+12 V-3D     (74 verts,  <0.6 m sq -> 0..2.6 m forest, 3-wide folded V-trough)
  int  subBlade = 0;
  int  nSeg     = (n == 7) ? 6 : min(n, 4);
  bool vStrip   = false;
  if(n == 8) {
    if(vertex < 11)      { subBlade = 0; nSeg = 5; }
    else if(vertex < 20) { subBlade = 1; nSeg = 4; vertex -= 11; }
    else                 { subBlade = 2; nSeg = 4; vertex -= 20; }
    } else if(n == 9) {
    if(vertex < 5)       { subBlade = 0; nSeg = 2; }
    else                 { subBlade = 1; nSeg = 2; vertex -= 5; }
    } else if(n == 10) {
    if(vertex < 15)      { subBlade = 0; nSeg = 7; }
    else if(vertex < 30) { subBlade = 1; nSeg = 7; vertex -= 15; }
    else                 { subBlade = 2; nSeg = 7; vertex -= 30; }
    } else if(n == 11) {
    if(vertex < 13)      { subBlade = 0; nSeg = 6; }
    else                 { subBlade = 1; nSeg = 6; vertex -= 13; }
    } else if(n == 12) {
    vStrip = true; nSeg = 12;
    if(vertex < 37)      { subBlade = 0; }
    else if(vertex < 74) { subBlade = 1; vertex -= 37; }
    else                 { subBlade = 2; vertex -= 74; }
    } else if(n == 13) {
    vStrip = true; nSeg = 12;
    if(vertex < 37)      { subBlade = 0; }
    else                 { subBlade = 1; vertex -= 37; }
    }

  vec3        root   = grassBladeRoot(b, push.origin.xyz);
  float       lean0  = radians(8.0 + float(b.x >> 28)*(40.0/15.0));
  const float rank   = grassBladeRank(b);
  float       facing = float(b.z & 0xFFu)*(6.2831853/256.0);
  const float tuft   = float((b.z >> 8) & 0xFFu)/256.0;
  const vec2  gxz    = vec2(float((b.z >> 16) & 0xFFu) - 128.0, float(b.z >> 24) - 128.0)/127.0;
  const vec3  gn     = vec3(gxz.x, sqrt(max(1.0 - dot(gxz,gxz), 0.04)), gxz.y);
  const vec2  uv     = vec2(float(b.w & 0xFFFu), float((b.w >> 12) & 0xFFFu))/4096.0;
  const float dry    = float(b.w >> 28)/15.0;
  const float bladeRank = subBlade == 0 ? rank : fract(rank * 3.713 + float(subBlade) * 0.38196601 + tuft * 1.618034);
#if defined(GRASS_PLAIN)
  const GrassRosette ros = grassMicroRosette(root, gn, push.kind, rank, tuft);
  root = ros.root;
#endif
  if(subBlade > 0) {
    // Organic fanned crown offset (2.4..5.6 cm) projected onto local terrain plane gn — triples near meadow density at 0 extra RAM
    const float subAng = facing + float(subBlade) * 2.0943951 + (bladeRank - 0.5) * 1.15;
    const float subRad = mix(2.4, 5.6, fract(bladeRank * 7.13 + tuft * 3.31));
    const vec2  subOff = vec2(cos(subAng), sin(subAng)) * subRad;
    const float subDy  = clamp(-dot(subOff, gn.xz) / max(gn.y, 0.35), -4.0, 4.0);
    root  += vec3(subOff.x, subDy, subOff.y);
    facing = subAng;
    lean0  = clamp(lean0 + radians(mix(3.0, 14.0, bladeRank)), radians(6.0), radians(58.0));
    }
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
#if defined(GRASS_PLAIN)
  // Coherent tussock height + taller upright heart / shorter fanning outer rim inside each micro-rosette
  height *= ros.hScale * mix(1.08, 0.84, ros.rim);
#endif
  if(subBlade > 0) {
    // Distinct companion height + seamless pop-free distance fade right before Clump3Near (5.5 m) / Clump2Mid (14 m) switch
    const float subFade = (subBlade == 2) ? smoothstep(545.0, 400.0, d) : smoothstep(1390.0, 1020.0, d);
    height *= mix(0.66, 1.18, fract(bladeRank * 13.37 + tuft * 5.71)) * subFade;
    }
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
  // Height-proportional slender near width: short 6..12 cm shoots become delicate narrow sprouts (never stubby
  // porcupine quills!), while tall blades stay graceful ribbons and far coverage restores to 1.0x beyond 11.5 m.
  const float hSlim     = mix(0.32, 0.74, clamp((height - 5.0)/24.0, 0.0, 1.0));
  const float nearSlim  = mix(1.0, push.shape.x>0.0 ? mix(0.48, 0.74, clamp((height - 4.0)/12.0, 0.0, 1.0)) : hSlim, nearMask);
  const float width     = max(grassBladeWidth(b, push.shape)*nearSlim*widen, thin);

  // the vertex: 2 wide for regular strips, 3 wide (left, recessed V-keel, right) for macro 3D V-trough strips, 1 at tip
  int   k;
  float side;
  if(vStrip) {
    k = min(vertex / 3, nSeg);
    const int col = vertex - k * 3;
    side = (k == nSeg) ? 0.0 : (col == 0 ? -0.5 : (col == 1 ? 0.0 : 0.5));
    } else {
    k    = min(vertex >> 1, nSeg);
    side = k==nSeg ? 0.0 : ((vertex & 1)==0 ? -0.5 : 0.5);
    }
  float t = float(k)/float(nSeg);

  // Organic rosette outward fan for plain grass: outer blades fan radially away from the tussock crown
  // with extra outward lean, while inner shoots arch taller and fuller — breaks isolated grid/quill alignment.
#if defined(GRASS_PLAIN)
  const float shortMask = 1.0 - smoothstep(10.0, 22.0, height);
  const float splayHash = fract(bladeRank * 37.19 + tuft * 13.43) - 0.5;
  const float rosAng    = atan(ros.outDir.y, ros.outDir.x) + splayHash * mix(0.95, 1.85, shortMask);
  const vec2  rosFwd    = vec2(cos(rosAng), sin(rosAng));
  const vec2  origFwd   = vec2(cos(facing), sin(facing));
  const vec2  fwd       = normalize(mix(origFwd, rosFwd, subBlade > 0 ? 0.35 : (push.kind == 1u ? 0.55 : mix(0.65, 0.92, ros.rim))));
  lean0                 = clamp(lean0 + radians(mix(-3.0, 14.0, ros.rim) + shortMask * 5.0), radians(6.0), radians(56.0));
#else
  const vec2  fwd       = vec2(cos(facing), sin(facing));
#endif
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
  const Tilt  tilt  = bladeTilt(fwd, lean0, height, tuft, bladeRank, still, archScale, windE, scene.foliagePhase,
                                scene.foliageSwing, loc, root, bendCur);
  vec3        dir   = bladeDir(tilt, t);
  vec3        stem  = bladePoint(tilt, k, nSeg, height);
  float       across = (nSeg==1) ? width : (k==nSeg ? 0.0 : max(width * grassBladeProfile(t), thin * mix(0.95, 0.58, t)));
#if !defined(GRASS_PLAIN)
  const bool  flora3d = flower && bladeTex && (n == 5 || n == 6);
  vec3        floraOff = vec3(0.0);
  float       floraHScale = 1.0;
  vec3        floraCardUp = vec3(0.0, 1.0, 0.0);
  outTangent = sideV;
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
    } else if(flora3d) {
    // 3D cupped botanical bouquet (mode 5: 3 curved 2-seg cards at 0/120/240 deg; mode 6: 2 curved 1-seg cards)
    const uint  sp       = b.w >> 28;
    const int   vPerCard = (n == 5) ? 6 : 4;
    const int   nSegs    = (n == 5) ? 2 : 1;
    const int   card     = vertex / vPerCard;
    const int   cv       = vertex - card * vPerCard;
    const int   row      = cv >> 1;
    const int   col      = cv & 1;
    k    = row;
    t    = float(row) / float(nSegs);
    side = (col == 0) ? -0.5 : 0.5;

    const bool  isBroadleaf = (sp == 10u || sp == 11u);
    const bool  isPanicle   = (sp == 15u);
    const float sizeJit     = 0.84 + 0.34 * float((b.w >> 24) & 0xFu) / 15.0;
    const float cardHash    = fract(rank * 31.73 + float(card) * 0.371 + tuft * 7.13);
    const float yawStep     = (n == 5) ? 2.0943951 : 1.5707963;
    const float yaw         = facing + float(card) * yawStep + (cardHash - 0.5) * 0.30;
    const vec3  cardT       = vec3(cos(yaw), 0.0, sin(yaw));
    const vec3  cardOut     = vec3(-sin(yaw), 0.0, cos(yaw));

    floraHScale             = sizeJit * (card == 0 ? 1.06 : (card == 1 ? 0.96 : 0.86));
    const float cardH       = height * floraHScale;
    const float aspect      = isBroadleaf ? 0.86 : (isPanicle ? 0.44 : 0.52);
    const float cardW       = max(cardH * aspect, thin * 2.0);
    // Outward chalice bow: keeps flowers & broadleaf rosettes volumetric even when viewed from steep overhead angles
    const float outA        = isBroadleaf ? 0.28 : (isPanicle ? 0.10 : 0.15);
    const float outB        = isBroadleaf ? 0.32 : (isPanicle ? 0.22 : 0.17);
    const float outBend     = (outA * t + outB * t * t) * cardH;
    const float outSlope    = outA + 2.0 * outB * t;
    // Slight per-card radial crown offset + backward edge cupping so cards never slice in a flat artificial '+' cross
    const float crownOff    = (n == 5 ? 1.15 : 0.65) * (isBroadleaf ? 1.45 : 1.0);
    const float cupBack     = -0.055 * cardW * (abs(side) * 2.0);
    floraOff                = cardOut * (crownOff + outBend + cupBack);

    dir         = bladeDir(tilt, t);
    stem        = bladePointAt(tilt, t, max(row, 1), cardH) + floraOff;
    across      = cardW;
    sideV       = cardT;
    floraCardUp = normalize(dir + cardOut * outSlope);

    const bool  flipU   = (card == 1);
    const float uLocal  = flipU ? (1.0 - float(col)) : float(col);
    const int   cell    = grassFlora3dCell(sp);
    const float cellCol = float(cell & 3);
    const float cellRow = float(cell >> 2);
    const float atlasU  = (cellCol + mix(0.015, 0.985, uLocal)) * 0.25;
    const float atlasV  = (cellRow + mix(0.010, 0.990, 1.0 - t)) * 0.50;
    outTangent          = flipU ? -cardT : cardT;
    outEar              = vec4(atlasU, atlasV, 2.0, float(sp));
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
  const vec3 sideVBase = sideV;
  float      twAng     = 0.0;
  float      cosTw     = 1.0;
  float      sinTw     = 0.0;
  if(nSeg >= 2 && nearMask > 0.001) {
    const float twHash = fract(bladeRank * 17.37 + tuft * 9.13);
    const float twSign = twHash >= 0.5 ? 1.0 : -1.0;
    twAng = nearMask * twSign * mix(0.20, 0.62, fract(twHash * 2.0)) * t * (1.25 - 0.35 * t);
    cosTw = cos(twAng);
    sinTw = sin(twAng);
    vec3 sOrtho = sideVBase - dir * dot(sideVBase, dir);
    const float sLen = length(sOrtho);
    if(sLen > 1e-3) {
      sOrtho /= sLen;
      const vec3 bNorm = cross(dir, sOrtho);
      sideV = sOrtho * cosTw + bNorm * sinTw;
      }
    }
  outTangent = sideV;
  // Physical 3D V-trough cross-section on macro blades (modes 12/13): recessed central keel + lifted outer rims
  // oriented in stable blade-local frame so blades never collapse paper-thin edge-on and catch distinct facet light.
  const vec3  bladeUp  = vec3(-fwd.x, 1.0, -fwd.y);
  const float vDepth   = (vStrip && vBladeOn && k < nSeg) ? (across * 0.34 * sin(t * 3.14159265) * (1.0 - 0.25 * t)) : 0.0;
  const float foldSign = 0.35 - (1.0 - abs(side) * 2.0); // +0.35 at rims, -0.65 at center keel
  vec3        foldN    = cross(sideV, dir);
  const float fLen     = length(foldN);
  foldN = fLen > 1e-4 ? (foldN / fLen) : vec3(0.0, 1.0, 0.0);
  if(dot(foldN, bladeUp) < 0.0)
    foldN = -foldN;
#endif
#if defined(GRASS_PLAIN)
  const vec3  off   = sideV*(side*across) + foldN*(foldSign*vDepth);
#else
  const vec3  off   = sideV*(side*across);
#endif
  const vec3  pos   = root + stem + off;

  const vec4 clip = scene.viewProject*vec4(pos,1.0);
  gl_Position = clip;
  if(scene.motionVectors!=0u) {
    outPrevStatic = (scene.reprojectClip*clip).xyw;
    if(k == 0) {
      // Phase 7.1b: Root vertices (k == 0) have stem == stemPrev == 0 and offPrev == off bit-exactly.
      outPrevDelta = vec3(0.0);
      } else {
      // where the previous frame's wind & elastic bending had the vertex; what depends on the camera is this frame's in both
      float      squashPrev = 0.0;
      const vec2 bendPrev   = sampleGrassBendGrid(grassBendPrev, scene.grassBendGridPrev, root, scene.grassBenderPrev, squashPrev);
      const bool sameBend   = (bendPrev == bendCur) && (squashPrev == squashCur);
      const bool sameWind   = (push.wind <= 0.0) ||
                              (windE.w <= 0.0 && scene.foliageWindPrev.w <= 0.0) ||
                              (scene.foliageWind == scene.foliageWindPrev &&
                               scene.foliagePhase == scene.foliagePhasePrev &&
                               scene.foliageSwing == scene.foliageSwingPrev &&
                               scene.foliageFront.xy == scene.foliageFront.zw);
      if(sameBend && sameWind) {
        outPrevDelta = vec3(0.0);
        } else {
        const vec3 locP  = foliageFrontAt(root.z, scene.foliageFront.zw, scene.foliageFrontK, scene.foliageWindPrev,
                                          scene.foliageSwingPrev);
        const vec4 windEP = vec4(scene.foliageWindPrev.xy, scene.foliageWindPrev.z * (1.0 - 0.85 * env.b), scene.foliageWindPrev.w);
        const float heightPrev = baseHeight * (1.0 - 0.22 * squashPrev);
        const Tilt tiltP = bladeTilt(fwd, lean0, heightPrev, tuft, bladeRank, still, archScale, windEP, scene.foliagePhasePrev,
                                     scene.foliageSwingPrev, locP, root, bendPrev);
        vec3 offPrev = off;
        vec3 deltaPos;
#if !defined(GRASS_PLAIN)
        vec3 stemPrev;
        if(ear)
          stemPrev = grassEarPoint(tiltP, fwd, droop, k, n, top, heightPrev);
        else if(flora3d)
          stemPrev = bladePointAt(tiltP, t, max(k, 1), heightPrev * floraHScale) + floraOff;
        else if(flower || cat)
          stemPrev = bladePointAt(tiltP, t, max(k, 1), heightPrev);
        else
          stemPrev = bladePoint(tiltP, k, nSeg, heightPrev);
        deltaPos = (stemPrev - stem) + (offPrev - off);
#else
        if(nSeg >= 2 && nearMask > 0.001) {
          const vec3 dirP = bladeDir(tiltP, t);
          vec3 sideVP = sideVBase;
          vec3 sOrthoP = sideVBase - dirP * dot(sideVBase, dirP);
          const float sLenP = length(sOrthoP);
          if(sLenP > 1e-3) {
            sOrthoP /= sLenP;
            const vec3 bNormP = cross(dirP, sOrthoP);
            sideVP = sOrthoP * cosTw + bNormP * sinTw;
            }
          vec3 foldNP = cross(sideVP, dirP);
          const float fLenP = length(foldNP);
          foldNP = fLenP > 1e-4 ? (foldNP / fLenP) : vec3(0.0, 1.0, 0.0);
          if(dot(foldNP, bladeUp) < 0.0)
            foldNP = -foldNP;
          offPrev = sideVP * (side * across) + foldNP * (foldSign * vDepth);
          }
        vec3 stemDelta;
        if(k >= 3) {
          // 2-point difference quadrature on [0, t]: exact 0 when stationary, < 0.005 px error in wind.
          const vec3 d0 = bladeDir(tiltP, 0.25 * t) * heightPrev - bladeDir(tilt, 0.25 * t) * height;
          const vec3 d1 = bladeDir(tiltP, 0.75 * t) * heightPrev - bladeDir(tilt, 0.75 * t) * height;
          stemDelta = (d0 + d1) * (0.5 * t);
          } else {
          stemDelta = bladePoint(tiltP, k, nSeg, heightPrev) - stem;
          }
        deltaPos = stemDelta + (offPrev - off);
#endif
        outPrevDelta = (scene.viewProjectPrev*vec4(deltaPos,0.0)).xyw;
        }
      }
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
  // Per-blade biological diversity inside every tuft: intermix young dark-green shoots, lush mature blades,
  // and ~10% warm golden-straw stems (mean tint ~1.00 so distant meadow tone stays rich and never washes white)
  const float colHash1  = fract(bladeRank * 29.13 + tuft * 11.71 + facing * 1.37);
  const float colHash2  = fract(bladeRank * 43.71 + tuft * 23.19);
  bladeDry              = colHash1 > 0.90 ? max(dry, mix(0.55, 0.88, (colHash1 - 0.90) * (1.0 / 0.10)))
                        : (colHash1 < 0.22 ? dry * 0.28 : clamp(dry * 0.85 + (colHash1 - 0.5) * 0.18, 0.0, 0.85));
  const float valJitter = mix(0.84, 1.12, colHash2);
  const vec3  hueShift  = mix(vec3(0.92, 1.05, 0.90), vec3(1.05, 0.99, 0.86), colHash1);
  const vec3  bladeTint = mix(vec3(1.0), hueShift * valJitter, 0.45 + 0.55 * nearMask);
  groundCol *= bladeTint;
  rootCol   *= mix(1.0, valJitter, 0.35);
  // Select 1 of 4 botanical PBR blade strips: strip 3 for senescent dry stalks, strips 0..2 for green/mature blades.
  // Pass homogeneous projective width coordinate (side * uvW, uvW) to eliminate diagonal UV shear across tapered/twisted quads.
  const float stripIdx  = bladeDry > 0.76 ? 3.0 : (colHash2 < 0.44 ? 0.0 : (colHash2 < 0.76 ? 1.0 : 2.0));
  const float uvW       = max(across, 0.06 * width);
  outBlade              = vec4(side * uvW, t, uvW, bladeTex ? (stripIdx + 1.0) : 0.0);
#endif
  const float waveCrest = 0.5 + 0.5 * foliageWaves(root, scene.foliagePhase);
  outColor = vec4(groundCol, kindCode);
  outRoot  = rootCol;
  outShade = vec4(t, push.translucency, bladeDry,
                  GrassLeanSheen*min(lean/(0.5*GrassLeanMaxTan), 1.0)*(0.70 + 0.60*waveCrest));
  outEnv   = env;

  // Two-sided thin-leaf normal: face camera hemisphere for guaranteed noV>0 waxy GGX specular, with an upward
  // sky-dome bias so upright blades catch overhead sun brightly without collapsing into dark silhouettes.
  vec3 face = cross(sideV, dir);
#if defined(GRASS_PLAIN)
  const vec3 toCam = scene.camPos - pos;
  if(dot(face, toCam) < 0.0)
    face = -face;
  const float sideTilt = (vStrip && vBladeOn) ? 2.25 : 1.85;
  face = normalize(face + vec3(0.0, 0.72, 0.0) + sideV*(side*sideTilt));
  const float bladeN = (vStrip && vBladeOn) ? mix(0.30, 0.74, t) : mix(0.22, 0.64, t);
#else
  float bladeN = mix(0.20, 0.52, t);
  if(flora3d) {
    face = normalize(cross(sideV, floraCardUp));
    if(dot(face, scene.camPos - pos) < 0.0)
      face = -face;
    face = normalize(face + vec3(0.0, 0.35, 0.0));
    bladeN = mix(0.35, 0.88, smoothstep(0.0, 0.30, t));
    } else {
    if(face.y < 0.0)
      face = -face;
    face = normalize(face + sideV*(side*1.55));
    }
#endif
  outNormal = normalize(mix(gn, face, bladeN) - vec3(tilt.lean.x, 0.0, tilt.lean.y)*(t*GrassNormalLean*0.5));
  if((partsOff & GrassPartNormal)!=0u)
    outNormal = gn;
  // the vertex stage's cost by difference: everything above is done, and the vertex leaves by the right plane
  if((partsOff & GrassPartOffscreen)!=0u)
    gl_Position = vec4(4.0*(abs(clip.w)+1.0), clip.y, clip.z, abs(clip.w)+1.0);
  }
