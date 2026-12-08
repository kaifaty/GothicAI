#pragma once

#include "foliageactors.h"
#include "foliagefront.h"
#include "foliagewind.h"

#include <Tempest/Log>

// Modern bushes and undergrowth (reports/engine/2026-12-08-modern-bushes-foliage/README.md):
// 1. Bush wind (`"foliage": {"anchor": "bush"}`) — multi-stemmed shrub/fern/reed bending from its root at y=0,
//    higher natural frequencies (0.85..2.0 Hz) and stronger flexible lean than a rigid tree trunk, with early
//    pixel-based wind fade so distant undergrowth stops burning vertex ALU.
// 2. Undergrowth performance controls packed into the shared 32-bit BucketGpu::dispFadePacked slot (zero BucketGpu
//    size growth; mutually exclusive with BK2_DISPLACEMENT): screen-size culling + stochastic thinning,
//    shadow-distance cutoff, camera-proximity dither fade, and organic world-space tint variation.
// Processor side of shader/materials/foliage_bush.glsl; keep constants and math in step.
namespace FoliageBush {

// Whole-bush lean and sway about the root (y = 0); preserves distance from the root like FoliageTree.
constexpr float BushLean       = 0.08f;   // 8% of height at full gust pressure
constexpr float BushSwayCalm   = 0.004f;  // gentle breeze sway share of height
constexpr float BushSwayWind   = 0.018f;  // added sway share in a gust
constexpr float BushAcross     = 0.40f;   // cross-wind sway share
constexpr float Bush1Share     = 0.6f;
constexpr float Bush2Share     = 0.4f;
// Natural frequency in swings per SwingPeriod (60 s): ~0.85 Hz at 4.5 m (51 swings), ~2.0 Hz at 0.3 m (120 swings).
constexpr float BushRateBase   = 36.f;
constexpr float BushRateByCm   = 2520.f;
constexpr float BushHeightMin  = 30.f;    // cm
constexpr float BushHeightMax  = 450.f;   // cm
constexpr float BushSpread     = 0.25f;
constexpr float BushBeatMin    = 3.f;
constexpr float BushBeatVar    = 5.f;

// Individual stem deflection by COLOR_0.r (weight) and COLOR_0.g (stem phase), driven by the faster gust waves.
constexpr float BushStemGive   = 0.06f;   // share of height at full gust
constexpr float BushStemGust   = 0.55f;   // gust ripple amplitude over steady push
constexpr float BushStemLift   = 0.45f;   // lee stem rises, windward dips
constexpr float BushStemLinger = 450.f;   // cm of front run (~0.9 s)
constexpr float BushStemOwn    = 0.18f;   // phase spread across stems in turns
constexpr float BushWaveRun    = float(FoliageFront::Speed*double(FoliageWind::SwingPeriod)/1000.0);
constexpr float BushWaveRateZ  = 47.f;    // 0.78 Hz (6.4 m wave)
constexpr float BushWaveRateW  = 83.f;    // 1.38 Hz (3.6 m wave)
constexpr float BushWaveTiltZ  = 0.6f;
constexpr float BushWaveTiltW  = -0.4f;

// Leaf edge flutter by COLOR_0.b
constexpr float BushLeafMax    = 1.6f;    // cm
constexpr float BushLeafUp     = 0.75f;
constexpr float BushLeafSide   = 0.65f;
constexpr float BushLeafPlaceX = 0.045f;
constexpr float BushLeafPlaceY = 0.031f;
constexpr float BushLeafPlaceZ = 0.053f;

// Early pixel-based wind fade in pixels of the main view: leaf flutter freezes first, then stems, then whole bush.
constexpr float FadeLeafFull   = 1.2f;
constexpr float FadeLeafNone   = 0.7f;
constexpr float FadeStemFull   = 3.2f;
constexpr float FadeStemNone   = 1.8f;
constexpr float FadeWholeFull  = 2.8f;
constexpr float FadeWholeNone  = 1.5f;

// Parameter limits for materials.json "foliage" performance fields
constexpr float MaxShadowDistCm = 25500.f; // 255 m
constexpr float MaxCullPx       = 255.f;
constexpr float MaxThin         = 1.f;
constexpr float MaxCameraFadeCm = 510.f;   // 5.1 m in 2 cm steps
constexpr float MaxTint         = 0.30f;   // 0..0.30 in 0.02 steps
constexpr float CameraFadeInner = 0.35f;   // fully faded out closer than 35% of cameraFade

// Interactive actor bending (shader/materials/foliage_bush.glsl)
constexpr float ActorPushStrength = 0.78f; // share of actor push radius at full contact and bush top
constexpr float ActorVertReach    = 2.0f;  // vertical reach in multiples of actor radius around waist
constexpr float ActorMaxPushShare = 0.85f; // cap total horizontal push as a share of bush height

// Switches:
// OPENGOTHIC_FOLIAGE_OPT=0 disables undergrowth performance opts (cull_px, shadow_max_dist, camera_fade, tint, thin).
// OPENGOTHIC_FOLIAGE_RT=1 forces materials with "rt": false back into the RT scene (for A/B benchmarking).
inline bool optEnabled() {
  static const bool on = [] {
    const char* env = std::getenv("OPENGOTHIC_FOLIAGE_OPT");
    const bool  set = env!=nullptr && *env!='\0';
    const bool  v   = !set || std::string_view(env)!="0";
    if(set)
      Tempest::Log::i("render: foliage undergrowth opts = ", v ? "1" : "0", " by OPENGOTHIC_FOLIAGE_OPT");
    return v;
    }();
  return on;
  }

inline bool forceRtEnabled() {
  static const bool on = [] {
    const char* env = std::getenv("OPENGOTHIC_FOLIAGE_RT");
    const bool  set = env!=nullptr && *env!='\0';
    const bool  v   = set && std::string_view(env)!="0";
    if(set)
      Tempest::Log::i("render: force foliage RT = ", v ? "1" : "0", " by OPENGOTHIC_FOLIAGE_RT");
    return v;
    }();
  return on;
  }

inline bool isBush(const FoliageWind::Params& p) { return p.on && p.anchor==FoliageWind::AnchorBush; }
inline bool isBush(uint32_t bits)                { return (bits >> 24)==FoliageWind::AnchorBush; }

inline bool rtAllowed(const FoliageWind::Params& p) {
  return !p.on || p.rt || forceRtEnabled();
  }

inline bool castsShadow(const FoliageWind::Params& p) {
  return !p.on || p.castShadow || !optEnabled();
  }

// Pack bush/undergrowth performance parameters into BucketGpu::dispFadePacked (32 bits, tagged by BK2_BUSH_OPT):
//   bits  0..7 : cullPx (0..255 px, 0 = disabled)
//   bits  8..15: shadowMaxDist in metres (0..255 m, 0 = unlimited)
//   bits 16..23: cameraFade / 2 cm (0..255 -> 0..510 cm, 0 = disabled)
//   bits 24..27: tint / 0.02 (0..15 -> 0..0.30, 0 = disabled)
//   bits 28..31: thin * 15   (0..15 -> 0..1.0,  0 = disabled)
inline uint32_t packOpt(const FoliageWind::Params& p, bool on = optEnabled()) {
  if(!p.on || !on)
    return 0u;
  auto u8 = [](float v, float scale, float maxV) -> uint32_t {
    if(v<=0.f)
      return 0u;
    const uint32_t q = uint32_t(std::lround(std::clamp(v/scale, 0.f, maxV)));
    return std::max<uint32_t>(1u, std::min<uint32_t>(q, uint32_t(maxV)));
    };
  const uint32_t cull = u8(p.cullPx, 1.f, 255.f);
  const uint32_t sdst = u8(p.shadowMaxDist, 100.f, 255.f);
  const uint32_t cfad = u8(p.cameraFade, 2.f, 255.f);
  const uint32_t tint = u8(p.tint, 0.02f, 15.f);
  const uint32_t thin = u8(p.thin, 1.f/15.f, 15.f);
  return cull | (sdst << 8) | (cfad << 16) | (tint << 24) | (thin << 28);
  }

inline float unpackCullPx(uint32_t opt)       { return float( opt       & 0xFFu); }
inline float unpackShadowDistCm(uint32_t opt) { return float((opt >> 8) & 0xFFu)*100.f; }
inline float unpackCameraFadeCm(uint32_t opt) { return float((opt >> 16)& 0xFFu)*2.f; }
inline float unpackTint(uint32_t opt)         { return float((opt >> 24)& 0x0Fu)*0.02f; }
inline float unpackThin(uint32_t opt)         { return float((opt >> 28)& 0x0Fu)*(1.f/15.f); }

// Effective screen-height cull threshold (px) for an instance at world `place`, accounting for stochastic thinning.
inline float effectiveCullPx(uint32_t opt, const Tempest::Vec3& place) {
  const float cull = unpackCullPx(opt);
  if(cull<=0.f)
    return 0.f;
  const float thin = unpackThin(opt);
  if(thin<=0.f)
    return cull;
  const float rank = FoliageWind::placeHash(place);
  return cull*(1.f + 2.f*thin*rank);
  }

// Camera-proximity coverage (0 = fully faded near camera, 1 = fully opaque at or beyond cameraFadeCm).
inline float cameraCoverage(float distCm, float cameraFadeCm) {
  if(cameraFadeCm<=0.f || distCm>=cameraFadeCm)
    return 1.f;
  const float inner = cameraFadeCm*CameraFadeInner;
  const float t = std::clamp((distCm - inner)/std::max(cameraFadeCm - inner, 1e-3f), 0.f, 1.f);
  return t*t*(3.f - 2.f*t);
  }

inline float reach(const Tempest::Vec3& boxMax) {
  return std::max(boxMax.y, 1e-3f);
  }

struct Fade final {
  float whole = 1.f;
  float stem  = 1.f;
  float leaf  = 1.f;
  bool  none() const { return whole<=0.f; }
  };

inline Fade fade(uint32_t bits, float reach, float scale, float distance, float pxPerTan) {
  Fade f;
  if(!isBush(bits) || pxPerTan<=0.f)
    return f;
  const auto smooth = [](float from, float full, float v) {
    const float t = std::clamp((v - from)/(full - from), 0.f, 1.f);
    return t*t*(3.f - 2.f*t);
    };
  const float height = std::max(reach, 1e-3f);
  const float px     = scale*pxPerTan/std::max(distance, 1.f);
  f.leaf  = smooth(FadeLeafNone,  FadeLeafFull,  BushLeafMax*px);
  f.stem  = std::max(f.leaf, smooth(FadeStemNone,  FadeStemFull,  BushStemGive*height*px));
  f.whole = std::max(f.stem, smooth(FadeWholeNone, FadeWholeFull, BushLean*height*px));
  return f;
  }

inline float travel(uint32_t bits, float reach, const Fade& f = Fade()) {
  const float whole = 2.f*(BushLean + (BushSwayCalm + BushSwayWind)*(1.f + BushAcross));
  const float stem  = BushStemGive*(1.f + BushStemGust)*(1.f + BushStemLift);
  // applyActorPush clamps |pushXZ| <= reach*ActorMaxPushShare*f.whole and preserves root distance, so by the
  // triangle inequality |r' - r| <= |r' - (r+p)| + |p| = ||r+p| - |r|| + |p| <= 2*|p|.
  const float actor = FoliageActors::enabled() ? 2.f*reach*ActorMaxPushShare*f.whole : 0.f;
  return reach*FoliageWind::packedWind(bits)*(whole*f.whole + stem*f.stem) +
         FoliageWind::packedFlutter(bits)*BushLeafMax*(BushLeafUp + BushLeafSide)*f.leaf + actor;
  }

inline FoliageWind::SwingRates swayRates(float hash, float heightCm) {
  const float own = BushRateBase + BushRateByCm/std::clamp(heightCm, BushHeightMin, BushHeightMax);
  FoliageWind::SwingRates r;
  r.first  = std::floor(own*(1.f + BushSpread*(FoliageWind::fract(hash*2.236068f) - 0.5f)) + 0.5f);
  r.second = r.first + BushBeatMin + std::floor(FoliageWind::fract(hash*3.302776f)*BushBeatVar);
  return r;
  }

inline Tempest::Vec3 bend(const Tempest::Vec3& p, uint32_t color, uint32_t bits, float reach,
                          const Tempest::Vec3 axis[3], const Tempest::Vec3& place, const FoliageWind::Scene& sc,
                          const FoliageFront::Front& front = FoliageFront::Front(), bool previous = false,
                          const Fade& fd = Fade()) {
  using FoliageWind::fract;
  const float windK = FoliageWind::packedWind(bits), flutK = FoliageWind::packedFlutter(bits);
  if(sc.wind.w<=0.f || (windK<=0.f && flutK<=0.f) || fd.none())
    return p;
  const float height = std::max(reach, 1e-3f);
  const float u      = std::clamp(p.y/height, 0.f, 1.f);
  if(u<=0.f)
    return p;
  const float cR = float( color       & 0xFFu)/255.f;
  const float cG = float((color >> 8) & 0xFFu)/255.f;
  const float cB = float((color >>16) & 0xFFu)/255.f;

  const Tempest::Vec3 w(sc.wind.x, 0.f, sc.wind.y);
  float al[3] = {};
  for(int i=0; i<3; ++i)
    al[i] = axis[i].length();
  const float wx = al[0]>1e-6f ? Tempest::Vec3::dotProduct(w,axis[0])/al[0] : 0.f;
  const float wz = al[2]>1e-6f ? Tempest::Vec3::dotProduct(w,axis[2])/al[2] : 0.f;

  const float q = std::clamp(sc.wind.z, 0.f, 1.f);
  const float h = FoliageWind::placeHash(place);
  const FoliageWind::SwingRates n = swayRates(h, height*al[1]);
  Tempest::Vec3 r = p;

  if(windK>0.f) {
    const float a1    = 6.2831853f*(fract(n.first *sc.swing.x) + fract(h*1.618034f));
    const float a2    = 6.2831853f*(fract(n.second*sc.swing.x) + h);
    const float sa    = Bush1Share*std::sin(a1) + Bush2Share*std::sin(a2);
    const float sb    = Bush1Share*std::cos(a1) - Bush2Share*std::cos(a2);
    const float sway  = BushSwayCalm + BushSwayWind*q;
    const float bendW = u*u;
    const float along = height*bendW*windK*(BushLean*q + sway*sa)*fd.whole;
    const float side  = height*bendW*windK*sway*BushAcross*sb*fd.whole;
    const Tempest::Vec3 t(p.x + wx*along - wz*side, p.y, p.z + wz*along + wx*side);
    const float pl = p.length(), tl = t.length();
    r = tl>1e-6f ? t*(pl/tl) : p;
    }

  const bool stem = cR>0.f && windK>0.f && fd.stem>0.f;
  const bool leaf = cB>0.f && flutK>0.f && fd.leaf>0.f;
  if(!stem && !leaf)
    return r;

  const float atX  = place.x + axis[0].x*p.x + axis[1].x*p.y + axis[2].x*p.z;
  const float atZ  = place.z + axis[0].z*p.x + axis[1].z*p.y + axis[2].z*p.z;
  const float ql   = std::clamp(FoliageFront::atPlace(front,sc,atZ,previous).pressure, 0.f, 1.f);
  const float el   = std::max(ql, std::clamp(FoliageFront::atPlace(front,sc,atZ+BushStemLinger,previous).pressure, 0.f, 1.f));
  const float runZ = sc.swing.x - (atZ + BushWaveTiltZ*atX)/BushWaveRun;
  const float runW = sc.swing.x - (atZ + BushWaveTiltW*atX)/BushWaveRun;
  const float wZ   = std::sin(6.2831853f*fract(BushWaveRateZ*runZ + BushStemOwn*(cG - 0.5f)));
  const float wW   = std::sin(6.2831853f*fract(BushWaveRateW*runW + BushStemOwn*(cG - 0.5f)));

  if(stem) {
    const float gusts = 0.5f*(wZ + wW);
    const float push  = windK*height*BushStemGive*cR*u*(ql + BushStemGust*el*gusts)*fd.stem;
    const float rl    = std::sqrt(p.x*p.x + p.z*p.z);
    const float along = rl>1e-4f ? (wx*p.x + wz*p.z)/rl : 0.f;
    r.x += push*wx;
    r.z += push*wz;
    r.y += push*BushStemLift*along;
    }

  if(leaf) {
    const float amp = flutK*cB*u*BushLeafMax*el*fd.leaf;
    const float at  = p.x*BushLeafPlaceX + p.y*BushLeafPlaceY + p.z*BushLeafPlaceZ;
    const float s1  = std::sin(12.5663706f*(sc.phase.z + cG + h) + at);
    const float s2  = std::sin(12.5663706f*(sc.phase.w + cG + fract(h*1.618034f)) + at*1.3f + 1.7f);
    r.y += amp*BushLeafUp*s1;
    r.x -= amp*BushLeafSide*s2*wz;
    r.z += amp*BushLeafSide*s2*wx;
    }
  return r;
  }

// Per-actor horizontal push (world XZ, cm) on a bush vertex at world `wpos`, height share `u` (0 at root, 1 at top).
inline Tempest::Vec2 actorPush(const Tempest::Vec3& wpos, float u, const Tempest::Vec4& actor,
                               const Tempest::Vec3& restPos, float placeHash) {
  const float rad = actor.w;
  if(rad<=0.f || u<=0.f)
    return Tempest::Vec2(0.f, 0.f);
  const float dy    = std::abs(wpos.y - actor.y);
  const float vSpan = rad*ActorVertReach;
  if(dy>=vSpan)
    return Tempest::Vec2(0.f, 0.f);
  const float dx    = wpos.x - actor.x;
  const float dz    = wpos.z - actor.z;
  const float dist2 = dx*dx + dz*dz;
  if(dist2>=rad*rad)
    return Tempest::Vec2(0.f, 0.f);
  const float dist = std::sqrt(dist2);
  const float t    = 1.f - dist/rad;
  const float s    = t*t*(3.f - 2.f*t);
  const float vy   = 1.f - dy/vSpan;
  const float sv   = vy*vy*(3.f - 2.f*vy);
  float dirX = 0.f, dirZ = 0.f;
  if(dist>1e-3f) {
    dirX = dx/dist;
    dirZ = dz/dist;
    } else {
    const float rl = std::sqrt(restPos.x*restPos.x + restPos.z*restPos.z);
    if(rl>1e-3f) {
      dirX = restPos.x/rl;
      dirZ = restPos.z/rl;
      } else {
      const float a = 6.2831853f*placeHash;
      dirX = std::cos(a);
      dirZ = std::sin(a);
      }
    }
  const float mag = rad*ActorPushStrength*s*sv*u;
  return Tempest::Vec2(dirX*mag, dirZ*mag);
  }

// Apply accumulated world-XZ actor push to bush vertex `r` in local axes, preserving distance from root.
// `fadeWhole` scales both the push and the cap so interaction fades smoothly with distance and stays inside `travel`.
inline Tempest::Vec3 applyActorPush(const Tempest::Vec3& r, float reach, const Tempest::Vec3 axis[3],
                                    Tempest::Vec2 pushXZ, float fadeWhole = 1.f) {
  pushXZ.x *= fadeWhole;
  pushXZ.y *= fadeWhole;
  const float len = std::sqrt(pushXZ.x*pushXZ.x + pushXZ.y*pushXZ.y);
  if(len<=1e-5f || fadeWhole<=0.f)
    return r;
  const float height  = std::max(reach, 1e-3f);
  const float maxPush = height*ActorMaxPushShare*fadeWhole;
  if(len>maxPush) {
    const float k = maxPush/len;
    pushXZ.x *= k;
    pushXZ.y *= k;
    }
  const float l0 = Tempest::Vec3::dotProduct(axis[0], axis[0]);
  const float l2 = Tempest::Vec3::dotProduct(axis[2], axis[2]);
  const Tempest::Vec3 pw(pushXZ.x, 0.f, pushXZ.y);
  const float lx = l0>1e-6f ? Tempest::Vec3::dotProduct(pw, axis[0])/l0 : 0.f;
  const float lz = l2>1e-6f ? Tempest::Vec3::dotProduct(pw, axis[2])/l2 : 0.f;
  const Tempest::Vec3 bent(r.x + lx, r.y, r.z + lz);
  const float bl = bent.length();
  return bl>1e-6f ? bent*(r.length()/bl) : r;
  }

// Convenience CPU helper matching the vertex shader's full actor-bending loop (for tests).
inline Tempest::Vec3 bendByActors(const Tempest::Vec3& r, const Tempest::Vec3& restPos, float reach,
                                  const Tempest::Vec3 axis[3], const Tempest::Vec3& place,
                                  const Tempest::Vec4* actors, uint32_t count, float fadeWhole = 1.f) {
  if(count==0u || actors==nullptr || fadeWhole<=0.f)
    return r;
  const float height = std::max(reach, 1e-3f);
  const float u      = std::clamp(r.y/height, 0.f, 1.f);
  if(u<=0.f)
    return r;
  const Tempest::Vec3 wpos(place.x + axis[0].x*r.x + axis[1].x*r.y + axis[2].x*r.z,
                           place.y + axis[0].y*r.x + axis[1].y*r.y + axis[2].y*r.z,
                           place.z + axis[0].z*r.x + axis[1].z*r.y + axis[2].z*r.z);
  const float h = FoliageWind::placeHash(place);
  Tempest::Vec2 sum(0.f, 0.f);
  for(uint32_t i=0; i<count; ++i)
    sum += actorPush(wpos, u, actors[i], restPos, h);
  return applyActorPush(r, reach, axis, sum, fadeWhole);
  }

}
