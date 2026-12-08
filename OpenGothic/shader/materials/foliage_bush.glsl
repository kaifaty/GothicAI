#ifndef FOLIAGE_BUSH_GLSL
#define FOLIAGE_BUSH_GLSL

#include "foliage_wind.glsl"

// Modern bushes and undergrowth (reports/engine/2026-12-08-modern-bushes-foliage/README.md):
// GPU side of common/graphics/foliagebush.h. Keep constants and formulas in step.

const uint  FoliageAnchorBush     = 4u;

const float FoliageBushLean       = 0.08;
const float FoliageBushSwayCalm   = 0.004;
const float FoliageBushSwayWind   = 0.018;
const float FoliageBushAcross     = 0.40;
const float FoliageBush1Share     = 0.6;
const float FoliageBush2Share     = 0.4;
const float FoliageBushRateBase   = 36.0;
const float FoliageBushRateByCm   = 2520.0;
const float FoliageBushHeightMin  = 30.0;
const float FoliageBushHeightMax  = 450.0;
const float FoliageBushSpread     = 0.25;
const float FoliageBushBeatMin    = 3.0;
const float FoliageBushBeatVar    = 5.0;

const float FoliageBushStemGive   = 0.06;
const float FoliageBushStemGust   = 0.55;
const float FoliageBushStemLift   = 0.45;
const float FoliageBushStemLinger = 450.0;
const float FoliageBushStemOwn    = 0.18;
const float FoliageBushWaveRun    = 30000.0;
const float FoliageBushWaveRateZ  = 47.0;
const float FoliageBushWaveRateW  = 83.0;
const float FoliageBushWaveTiltZ  = 0.6;
const float FoliageBushWaveTiltW  = -0.4;

const float FoliageBushLeafMax    = 1.6;
const float FoliageBushLeafUp     = 0.75;
const float FoliageBushLeafSide   = 0.65;
const vec3  FoliageBushLeafPlace  = vec3(0.045, 0.031, 0.053);

const float FoliageBushFadeLeafFull   = 1.2;
const float FoliageBushFadeLeafNone   = 0.7;
const float FoliageBushFadeStemFull   = 3.2;
const float FoliageBushFadeStemNone   = 1.8;
const float FoliageBushFadeWholeFull  = 2.8;
const float FoliageBushFadeWholeNone  = 1.5;

const float FoliageBushCameraFadeInner = 0.35;

const float FoliageBushActorPushStrength = 0.78;
const float FoliageBushActorVertReach    = 2.0;
const float FoliageBushActorMaxPushShare = 0.85;

float foliageOptCullPx      (uint opt) { return float( opt        & 0xFFu); }
float foliageOptShadowDistCm(uint opt) { return float((opt >>  8) & 0xFFu) * 100.0; }
float foliageOptCameraFadeCm(uint opt) { return float((opt >> 16) & 0xFFu) * 2.0; }
float foliageOptTint        (uint opt) { return float((opt >> 24) & 0x0Fu) * 0.02; }
float foliageOptThin        (uint opt) { return float((opt >> 28) & 0x0Fu) * (1.0 / 15.0); }

float foliageOptEffectiveCullPx(uint opt, vec3 place) {
  const float cull = foliageOptCullPx(opt);
  if(cull<=0.0)
    return 0.0;
  const float thin = foliageOptThin(opt);
  if(thin<=0.0)
    return cull;
  return cull * (1.0 + 2.0 * thin * foliagePlaceHash(place));
  }

float foliageOptCameraCoverage(float distCm, float cameraFadeCm) {
  if(cameraFadeCm<=0.0 || distCm>=cameraFadeCm)
    return 1.0;
  const float inner = cameraFadeCm * FoliageBushCameraFadeInner;
  return smoothstep(inner, cameraFadeCm, distCm);
  }

// Smooth macro world-space tint variation (~3-5 m patches) so nearby bushes differ naturally without extra textures.
vec3 foliageOptTintFactor(vec3 worldPos, float tint) {
  const float w1 = sin(worldPos.x * 0.0021 + worldPos.z * 0.0017) * cos(worldPos.z * 0.0023 - worldPos.x * 0.0013);
  const float w2 = sin(worldPos.x * 0.0011 - worldPos.z * 0.0027 + 1.3);
  const float warmth = w1 * tint;
  const float luma   = w2 * tint * 0.65;
  return clamp(vec3(1.0 + luma + warmth * 0.7, 1.0 + luma + warmth * 0.2, 1.0 + luma - warmth * 0.6), vec3(0.7), vec3(1.3));
  }

bool foliageOptHasDynamicShadow(uint flags, uint extraFlags, uint foliage, uint opt) {
  if((extraFlags & BK2_NO_SHADOW)!=0u)
    return false;
  if((extraFlags & BK2_BUSH_OPT)!=0u && foliageOptShadowDistCm(opt)>0.0)
    return true;
  // Interactive bushes (FoliageAnchorBush) bend on actor contact: keep out of static VSM cache.
  return (flags & BK_FOLIAGE)!=0u && (foliage >> 24)==FoliageAnchorBush;
  }

bool foliageOptShadowCulled(uint extraFlags, uint opt, vec4 sphere, vec3 mainCamPos) {
  if((extraFlags & BK2_NO_SHADOW)!=0u)
    return true;
  if((extraFlags & BK2_BUSH_OPT)==0u)
    return false;
  const float maxDist = foliageOptShadowDistCm(opt);
  if(maxDist<=0.0)
    return false;
  return distance(sphere.xyz, mainCamPos) - sphere.w > maxDist;
  }

bool foliageOptMainCulled(uint extraFlags, uint opt, vec4 sphere, vec3 place, vec3 mainCamPos, float pxPerTan) {
  if((extraFlags & BK2_BUSH_OPT)==0u || pxPerTan<=0.0)
    return false;
  const float cullPx = foliageOptEffectiveCullPx(opt, place);
  if(cullPx<=0.0)
    return false;
  const float dist = max(distance(sphere.xyz, mainCamPos), 1.0);
  const float screenPx = (2.0 * sphere.w) * pxPerTan / dist;
  return screenPx < cullPx;
  }

vec3 foliageBushFade(uint bits, float reach, mat4x3 mat, vec3 camPos, float pxPerTan) {
  if((bits >> 24)!=FoliageAnchorBush || pxPerTan<=0.0)
    return vec3(1.0);
  const float scale  = length(mat[1]);
  const float height = max(reach, 1e-3);
  const float px     = scale * pxPerTan / max(distance(mat[3], camPos), 1.0);
  const float leaf   = smoothstep(FoliageBushFadeLeafNone,  FoliageBushFadeLeafFull,  FoliageBushLeafMax * px);
  const float stem   = max(leaf, smoothstep(FoliageBushFadeStemNone,  FoliageBushFadeStemFull,  FoliageBushStemGive * height * px));
  const float whole  = max(stem, smoothstep(FoliageBushFadeWholeNone, FoliageBushFadeWholeFull, FoliageBushLean * height * px));
  return vec3(whole, stem, leaf);
  }

float foliageBushTravel(uint bits, float reach, vec3 fade) {
  const float whole = 2.0 * (FoliageBushLean + (FoliageBushSwayCalm + FoliageBushSwayWind) * (1.0 + FoliageBushAcross));
  const float stem  = FoliageBushStemGive * (1.0 + FoliageBushStemGust) * (1.0 + FoliageBushStemLift);
  const float leaf  = FoliageBushLeafMax * (FoliageBushLeafUp + FoliageBushLeafSide);
  const float actor = 2.0 * reach * FoliageBushActorMaxPushShare * fade.x;
  return reach * foliagePackedWind(bits) * (whole * fade.x + stem * fade.y) +
         foliagePackedFlutter(bits) * leaf * fade.z + actor;
  }

vec3 foliageBushBend(vec3 p, uint color, uint bits, float reach, mat4x3 mat, vec4 wind, vec4 phase, vec4 swingOf,
                     vec2 frontPh, vec4 frontK, vec3 fade) {
  const float windK = foliagePackedWind(bits), flutK = foliagePackedFlutter(bits);
  if(wind.w<=0.0 || (windK<=0.0 && flutK<=0.0) || fade.x<=0.0)
    return p;
  const float height = max(reach, 1e-3);
  const float u      = clamp(p.y / height, 0.0, 1.0);
  if(u<=0.0)
    return p;
  const vec4  c = unpackUnorm4x8(color);

  const vec3  w  = vec3(wind.x, 0.0, wind.y);
  const vec3  al = vec3(length(mat[0]), length(mat[1]), length(mat[2]));
  const float wx = al.x>1e-6 ? dot(w, mat[0]) / al.x : 0.0;
  const float wz = al.z>1e-6 ? dot(w, mat[2]) / al.z : 0.0;

  const float q   = clamp(wind.z, 0.0, 1.0);
  const float h   = foliagePlaceHash(mat[3]);
  const float own = FoliageBushRateBase + FoliageBushRateByCm / clamp(height * al.y, FoliageBushHeightMin, FoliageBushHeightMax);
  const float n1  = floor(own * (1.0 + FoliageBushSpread * (fract(h * 2.236068) - 0.5)) + 0.5);
  const float n2  = n1 + FoliageBushBeatMin + floor(fract(h * 3.302776) * FoliageBushBeatVar);
  vec3 r = p;

  if(windK>0.0) {
    const float a1    = 6.2831853 * (fract(n1 * swingOf.x) + fract(h * 1.618034));
    const float a2    = 6.2831853 * (fract(n2 * swingOf.x) + h);
    const float sa    = FoliageBush1Share * sin(a1) + FoliageBush2Share * sin(a2);
    const float sb    = FoliageBush1Share * cos(a1) - FoliageBush2Share * cos(a2);
    const float sway  = FoliageBushSwayCalm + FoliageBushSwayWind * q;
    const float bendW = u * u;
    const float along = height * bendW * windK * (FoliageBushLean * q + sway * sa) * fade.x;
    const float side  = height * bendW * windK * sway * FoliageBushAcross * sb * fade.x;
    const vec3  t     = vec3(p.x + wx * along - wz * side, p.y, p.z + wz * along + wx * side);
    const float tl    = length(t);
    r = tl>1e-6 ? t * (length(p) / tl) : p;
    }

  const bool stem = c.r>0.0 && windK>0.0 && fade.y>0.0;
  const bool leaf = c.b>0.0 && flutK>0.0 && fade.z>0.0;
  if(!stem && !leaf)
    return r;

  const vec3  at   = mat * vec4(p, 1.0);
  const float ql   = clamp(foliageFrontAt(at.z, frontPh, frontK, wind, swingOf).x, 0.0, 1.0);
  const float el   = max(ql, clamp(foliageFrontAt(at.z + FoliageBushStemLinger, frontPh, frontK, wind, swingOf).x, 0.0, 1.0));
  const float runZ = swingOf.x - (at.z + FoliageBushWaveTiltZ * at.x) / FoliageBushWaveRun;
  const float runW = swingOf.x - (at.z + FoliageBushWaveTiltW * at.x) / FoliageBushWaveRun;
  const float wZ   = sin(6.2831853 * fract(FoliageBushWaveRateZ * runZ + FoliageBushStemOwn * (c.g - 0.5)));
  const float wW   = sin(6.2831853 * fract(FoliageBushWaveRateW * runW + FoliageBushStemOwn * (c.g - 0.5)));

  if(stem) {
    const float gusts = 0.5 * (wZ + wW);
    const float push  = windK * height * FoliageBushStemGive * c.r * u * (ql + FoliageBushStemGust * el * gusts) * fade.y;
    const float rl    = length(p.xz);
    const float along = rl>1e-4 ? (wx * p.x + wz * p.z) / rl : 0.0;
    r.x += push * wx;
    r.z += push * wz;
    r.y += push * FoliageBushStemLift * along;
    }

  if(leaf) {
    const float amp   = flutK * c.b * u * FoliageBushLeafMax * el * fade.z;
    const float place = dot(p, FoliageBushLeafPlace);
    const float s1    = sin(12.5663706 * (phase.z + c.g + h) + place);
    const float s2    = sin(12.5663706 * (phase.w + c.g + fract(h * 1.618034)) + place * 1.3 + 1.7);
    r.y += amp * FoliageBushLeafUp * s1;
    r.x -= amp * FoliageBushLeafSide * s2 * wz;
    r.z += amp * FoliageBushLeafSide * s2 * wx;
    }
  return r;
  }

vec2 foliageBushActorPush(vec3 wpos, float u, vec4 actor, vec3 restPos, float placeHash) {
  const float rad = actor.w;
  if(rad<=0.0 || u<=0.0)
    return vec2(0.0);
  const float dy    = abs(wpos.y - actor.y);
  const float vSpan = rad * FoliageBushActorVertReach;
  if(dy>=vSpan)
    return vec2(0.0);
  const vec2  d     = wpos.xz - actor.xz;
  const float dist2 = dot(d, d);
  if(dist2>=rad*rad)
    return vec2(0.0);
  const float dist = sqrt(dist2);
  const float t    = 1.0 - dist / rad;
  const float s    = t * t * (3.0 - 2.0 * t);
  const float vy   = 1.0 - dy / vSpan;
  const float sv   = vy * vy * (3.0 - 2.0 * vy);
  vec2 dir;
  if(dist>1e-3) {
    dir = d / dist;
    } else {
    const float rl = length(restPos.xz);
    if(rl>1e-3)
      dir = restPos.xz / rl;
    else
      dir = vec2(cos(6.2831853 * placeHash), sin(6.2831853 * placeHash));
    }
  return dir * (rad * FoliageBushActorPushStrength * s * sv * u);
  }

vec3 foliageBushApplyPush(vec3 r, float reach, mat4x3 mat, vec2 pushXZ, float fadeWhole) {
  pushXZ *= fadeWhole;
  const float len = length(pushXZ);
  if(len<=1e-5 || fadeWhole<=0.0)
    return r;
  const float maxPush = max(reach, 1e-3) * FoliageBushActorMaxPushShare * fadeWhole;
  if(len>maxPush)
    pushXZ *= maxPush / len;
  const float l0 = dot(mat[0], mat[0]);
  const float l2 = dot(mat[2], mat[2]);
  const vec3  pw = vec3(pushXZ.x, 0.0, pushXZ.y);
  const float lx = l0>1e-6 ? dot(pw, mat[0]) / l0 : 0.0;
  const float lz = l2>1e-6 ? dot(pw, mat[2]) / l2 : 0.0;
  const vec3  bent = vec3(r.x + lx, r.y, r.z + lz);
  const float bl   = length(bent);
  return bl>1e-6 ? bent * (length(r) / bl) : r;
  }

#endif
