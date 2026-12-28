#ifndef FOLIAGE_WIND_GLSL
#define FOLIAGE_WIND_GLSL

// Living foliage (reports/engine/2026-11-14-living-foliage): the vertices of a material with `foliage` in
// materials.json (BK_FOLIAGE) move in the world's wind. The numbers and the same rule on the processor, for the
// tests and the bounds: common/graphics/foliagewind.h. Keep the two files in step.
//
// A tuft's own axes: X along the wall, Y up the surface, Z out of the rock; the roots lie on X. A vertex swings
// about the point of X over it and keeps the length of its arm: a hanging leaf is a pendulum, a standing one bends.
// The wind is the scene's (SceneDesc::foliageWind: xy its direction in the world's x and z, z the lean's pressure,
// w 1 when it blows; foliagePhase: 0..1 of the periods of the two waves and the two flutters; foliageSwing: x 0..1
// of the swing's period, y the swing as a share of the arm, z the flutter's pressure).
//
// Three motions: the lean follows the wind's pressure, with the two travelling waves as a ripple on it; the swing
// is the leaf's own pendulum about the lean, at a rate from its length, two close rates beating; the flutter is
// the small quick part.

const float FoliageMaxScale    = 4.0;
const float FoliageBendK       = 0.162;
const float FoliageBendMaxTan  = 0.3093;
const float FoliageBendRoot    = 0.35;
const float FoliageWaveSteady  = 0.875;
const float FoliageWaveSwing   = 0.125;
const float FoliageWave1Length = 2400.0;
const float FoliageWave2Length = 950.0;
const float FoliageWave1Share  = 0.55;
const float FoliageWave2Share  = 0.45;
const vec2  FoliageWave2Dir    = vec2(0.819152, 0.573576);
const float FoliageFlutterCalm = 0.004;
const float FoliageFlutterWind = 0.022;
const float FoliageFlutterMaxQ = 1.5;
const float FoliageFlutterLeaf = 0.35;
const float FoliageWallSign    = 0.04;
const float FoliageLeeLift     = 0.35;
const float FoliageSwingRate    = 366.3;
const float FoliageSwingLenMin  = 15.0;
const float FoliageSwingLenMax  = 150.0;
const float FoliageSwingSpread  = 0.3;
const float FoliageSwingBeatMin = 4.0;
const float FoliageSwingBeatVar = 6.0;
const float FoliageSwing1Share  = 0.6;
const float FoliageSwing2Share  = 0.4;
const float FoliageSwingMaxTan  = 0.12;
const float FoliageSwingAcross  = 0.3;
const float FoliageSwing1Leaf   = 0.012;
const float FoliageSwing2Leaf   = -0.009;

// A field of corn (anchor "field" of the record; reports/content/2026-11-19-crop-fields/alive.md, step B): a tuft
// by its motion, but the two waves are a deeper ripple on its lean, and the field shows them by its light, as the
// eye sees a wave on standing corn - a patch that lies over shows the faces of its stalks and is lighter. The same
// crest as a tuft's, so the bounds are a tuft's
const uint  FoliageAnchorField    = 2u;
const uint  FoliageAnchorAuto     = 3u;
const float FoliageFieldSteady    = 0.6;
const float FoliageFieldSwing     = 0.4;
const float FoliageFieldBreeze    = 0.45;  // of the gust's light the waves have in the breeze between gusts
const float FoliageFieldNormalTan = 0.5;   // the normal goes over against the wind by this tangent on a crest in a gust
const float FoliageFieldSheen     = 0.32;  // and the openness of the vertex (crown_light.glsl) rises by this

float foliagePackedWind   (uint bits) { return float( bits       & 0xFFu)*(FoliageMaxScale/255.0); }
float foliagePackedFlutter(uint bits) { return float((bits >> 8) & 0xFFu)*(FoliageMaxScale/255.0); }
// the share of the sun a leaf lets through (main.frag writes it into the G-buffer)
float foliageTranslucency (uint bits) { return float((bits >> 16) & 0xFFu)/255.0; }
bool  foliageMoves        (uint bits) { return (bits & 0xFFFFu)!=0u; }

// The travelling front (common/graphics/foliagefront.h): a gust does not come to the whole scene at once. The
// lean's pressure, the swing's share and the flutter's pressure of the place at `z` are those of the world's wind
// at the tick `t - z/c`, the front running along +Z. ph: 0..1 of the turns of the two terms of the wind's speed
// (SceneDesc::foliageFront, xy this frame's, zw the previous one's); k: SceneDesc::foliageFrontK. Returns what
// foliageBend reads as wind.z, swingOf.y and swingOf.z; without a front, the scene's own
const float FoliageGustSpeed = 5.65;
const float FoliageGustFrom  = 0.48;
const float FoliageGustFull  = 0.76;
const float FoliageEddyCurve = 0.75;
const float FoliageSwingK    = 0.085;
const float FoliageSwingTop  = 0.065;

vec3 foliageFrontAt(float z, vec2 ph, vec4 k, vec4 wind, vec4 swingOf) {
  if(k.w<=0.0)
    return vec3(wind.z, swingOf.y, swingOf.z);
  const float sa   = sin(6.2831853*fract(ph.x - z*k.x));
  const float g    = 0.5 + 0.5*sin(6.2831853*fract(ph.y - z*k.y));
  const float x    = (2.2 + 0.65*sa + 2.8*g*g*g*g)*k.z/FoliageGustSpeed;
  const float t    = clamp((x-FoliageGustFrom)/(FoliageGustFull-FoliageGustFrom), 0.0, 1.0);
  const float gust = t*t*(3.0-2.0*t);
  const float air  = min(x*x, 1.0);
  return vec3(air + (1.0-air)*gust, min(FoliageSwingK*sqrt(max(x,0.0)), FoliageSwingTop), pow(x, FoliageEddyCurve));
  }

float foliagePlaceHash(vec3 place) {
  uint h = uint(int(floor(place.x)))*0x9E3779B1u ^ uint(int(floor(place.z)))*0x85EBCA77u;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  return float(h & 0xFFFFu)/65536.0;
  }

// the two waves that run over the world, at a place: -1..1
float foliageWaves(vec3 place, vec4 phase) {
  const float w1 = sin(6.2831853*(fract(place.z/FoliageWave1Length) - phase.x));
  const float w2 = sin(6.2831853*(fract(dot(place.xz,FoliageWave2Dir)/FoliageWave2Length) - phase.y));
  return FoliageWave1Share*w1 + FoliageWave2Share*w2;
  }

// How far a field of corn lies over at a place, for its light: 0 in a trough, 1 on a crest in a gust. pressure: the
// lean's pressure of the place (foliageFrontAt)
float foliageFieldLight(uint bits, vec3 place, float pressure, vec4 wind, vec4 phase) {
  if(wind.w<=0.0 || foliagePackedWind(bits)<=0.0)
    return 0.0;
  return (0.5 + 0.5*foliageWaves(place, phase))*mix(FoliageFieldBreeze, 1.0, clamp(pressure, 0.0, 1.0));
  }

// p: the vertex in the tuft's axes; reach: the largest arm of the mesh at rest (Bucket::foliageReach); mat: the
// object's matrix. The result is the vertex moved, in the same axes
vec3 foliageBend(vec3 p, uint bits, float reach, mat4x3 mat, vec4 wind, vec4 phase, vec4 swingOf) {
  const float windK = foliagePackedWind(bits), flutK = foliagePackedFlutter(bits);
  if(wind.w<=0.0 || (windK<=0.0 && flutK<=0.0))
    return p;
  const float len = length(p.yz);
  if(len<1e-4)
    return p;
  const float s = min(len/max(reach,1e-3), 1.0);

  // the wind in the tuft's axes: what the wall stops turns along it and keeps its speed; none goes into the rock
  const vec3  w  = vec3(wind.x, 0.0, wind.y);
  const vec3  al = vec3(length(mat[0]), length(mat[1]), length(mat[2]));
  const vec3  wl = vec3(al.x>1e-6 ? dot(w,mat[0])/al.x : 0.0,
                        al.y>1e-6 ? dot(w,mat[1])/al.y : 0.0,
                        al.z>1e-6 ? dot(w,mat[2])/al.z : 0.0);
  const float own   = wl.x;
  const float into  = max(-wl.z,0.0);
  const float along = own + (length(vec2(own,into)) - abs(own))*own/sqrt(own*own + FoliageWallSign*FoliageWallSign);
  const vec3  dir   = vec3(along, wl.y, FoliageLeeLift*max(wl.z,0.0));

  // the lean: the wind's pressure, and two waves that run over the world as a ripple on it
  const vec3  place = mat[3];
  const float g     = foliageWaves(place, phase);
  const bool  field = (bits >> 24)==FoliageAnchorField;
  const float swing = min(windK*swingOf.y, FoliageSwingMaxTan);
  const float tanT  = min(FoliageBendK*windK*wind.z*((field ? FoliageFieldSteady : FoliageWaveSteady) +
                                                    (field ? FoliageFieldSwing : FoliageWaveSwing)*g), FoliageBendMaxTan - swing);
  const float arm   = len*mix(FoliageBendRoot, 1.0, s);
  vec3 d = dir*(arm*tanT);

  // the swing: the leaf's own, about its lean, a whole number of times in the swing's period (by the length of
  // the tuft's longest leaf and by its place). Mostly along the wind as the wall has turned it, to both sides; a
  // smaller part across. Off the rock it goes one way only
  const float h = foliagePlaceHash(place);
  if(swing>0.0) {
    const float own1 = FoliageSwingRate/sqrt(clamp(reach*al.y, FoliageSwingLenMin, FoliageSwingLenMax));
    const float n1 = floor(own1*(1.0 + FoliageSwingSpread*(fract(h*2.236068)-0.5)) + 0.5);
    const float n2 = n1 + FoliageSwingBeatMin + floor(fract(h*3.302776)*FoliageSwingBeatVar);
    const float a1 = 6.2831853*(fract(n1*swingOf.x) + fract(h*1.618034)) + p.x*FoliageSwing1Leaf;
    const float a2 = 6.2831853*(fract(n2*swingOf.x) + h)                 + p.x*FoliageSwing2Leaf;
    const float sa = FoliageSwing1Share*sin(a1) + FoliageSwing2Share*sin(a2);
    const float sb = FoliageSwing1Share*cos(a1) - FoliageSwing2Share*cos(a2);
    const float ux = length(vec2(own,into)), uz = max(wl.z,0.0);
    d.x += arm*swing*(ux*sa + FoliageSwingAcross*uz*sb);
    d.z += arm*swing*(FoliageLeeLift*uz*(0.5+0.5*sa) + FoliageSwingAcross*ux*(0.5+0.5*sb));
    }

  // the flutter: each tuft and each leaf of it in its own step, the tip most
  const float leaf = p.x*FoliageFlutterLeaf;
  const float amp  = len*s*flutK*(FoliageFlutterCalm + FoliageFlutterWind*min(swingOf.z,FoliageFlutterMaxQ));
  d.x += amp*0.8*sin(6.2831853*(phase.z + h) + leaf);
  d.z += amp*0.6*sin(6.2831853*(phase.w + fract(h*1.618034)) + leaf*1.3 + 1.7);

  const vec3  r  = vec3(d.x, p.y + d.y, p.z + d.z);
  const float rl = length(r);
  if(rl<1e-6)
    return p;
  return vec3(p.x,0.0,0.0) + r*(len/rl);
  }

#endif
