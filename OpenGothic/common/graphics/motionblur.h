#pragma once

#include <Tempest/Matrix4x4>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

// Camera + per-object reconstruction-filter Motion Blur (McGuire 2012 / Guertin 2014 / UE5;
// reports/render-features/2026-12-02-motion-blur/README.md).
// [INTERNAL] motionBlur=1 (0/off disables, 1/on enables, or float strength 0.1..2.0);
// OPENGOTHIC_MOTION_BLUR overrides INI; bench `motionblur off|on|default [strength]` overrides live.
namespace MotionBlur {

constexpr float TargetFrameTimeSec  = 1.f / 60.f;
constexpr float DefaultShutterAngle = 0.5f;  // 180-degree cinematic shutter (half frame interval at 60 FPS)
constexpr float MinSpeedPx          = 0.5f;  // below this half-radius (px) pixel is treated as still (early-out)
constexpr float MaxRadiusBasePx     = 20.f;  // max half-blur radius at 1080p (40 px total streak, ~3.7% height)

struct GridSize {
  uint32_t w = 1;
  uint32_t h = 1;
  };

// Pass 1 (motion_blur_velocity.frag): 80 bytes, std430.
struct VelocityPush {
  Tempest::Matrix4x4 reproject;
  float              outW             = 1.f;
  float              outH             = 1.f;
  float              halfShutterScale = 0.25f;
  float              maxRadiusPx      = MaxRadiusBasePx;
  };
static_assert(sizeof(VelocityPush) == 80);

// Pass 2a/2b (motion_blur_tile_max.frag): 16 bytes, std430.
struct TileMaxPush {
  int32_t dirX   = 1;
  int32_t dirY   = 0;
  int32_t tilePx = 20;
  int32_t pad0   = 0;
  };
static_assert(sizeof(TileMaxPush) == 16);

// Pass 4 (motion_blur_gather.frag): 32 bytes, std430.
struct GatherPush {
  float   invOutW       = 1.f;
  float   invOutH       = 1.f;
  float   rcasSharpness = 0.f;
  float   maxRadiusPx   = MaxRadiusBasePx;
  int32_t tilePx        = 20;
  int32_t pad0          = 0;
  int32_t pad1          = 0;
  int32_t pad2          = 0;
  };
static_assert(sizeof(GatherPush) == 32);

// Parse INI / env / bench switch: "off"|"0" disables, "on"|"1" enables with strength 1.0,
// or positive float in (0, 2.5] sets custom strength (0 disables).
inline bool parseSwitch(std::string_view s, bool& enabled, float& strength) {
  if(s=="off" || s=="false" || s=="0") {
    enabled  = false;
    strength = 0.f;
    return true;
    }
  if(s=="on" || s=="true" || s=="1") {
    enabled  = true;
    strength = 1.f;
    return true;
    }
  if(s.empty())
    return false;
  std::string tmp(s);
  char* end = nullptr;
  const float val = std::strtof(tmp.c_str(), &end);
  if(end==tmp.c_str() || *end!='\0' || !std::isfinite(val) || val<0.f)
    return false;
  if(val<=0.001f) {
    enabled  = false;
    strength = 0.f;
    return true;
    }
  enabled  = true;
  strength = std::clamp(val, 0.1f, 2.5f);
  return true;
  }

// Resolution-invariant max half-blur radius in output pixels (20 px at 1080p, clamped 12..40 px).
inline float maxRadiusPx(uint32_t outH) {
  const float scaled = std::round(MaxRadiusBasePx * (float(outH) / 1080.f));
  return std::clamp(scaled, 12.f, 40.f);
  }

// Tile width/height in velocity-buffer pixels so 1 tile always strictly covers maxRadiusPx(outH)
// even when TAAU/MetalFX upscales from a lower internal velocity resolution.
inline uint32_t tileSizePx(uint32_t velH, uint32_t outH = 0) {
  const uint32_t effOutH = outH > 0 ? outH : velH;
  const float    maxRad  = maxRadiusPx(effOutH);
  const float    ratio   = (effOutH > 0) ? (float(velH) / float(effOutH)) : 1.f;
  const float    needed  = std::ceil(maxRad * ratio) + 1.f;
  return uint32_t(std::clamp(needed, 12.f, 32.f));
  }

inline GridSize tileGridSize(uint32_t w, uint32_t h, uint32_t tilePx) {
  const uint32_t k = std::max(tilePx, 1u);
  return {
    std::max(1u, (w + k - 1u) / k),
    std::max(1u, (h + k - 1u) / k),
    };
  }

// Frame-rate-independent half-shutter multiplier mapping 1-frame pixel displacement to half-blur vector:
// At 60 FPS (dt = 1/60 s, strength = 1.0) returns 0.25 -> symmetric gather [-v, +v] spans 0.5x frame delta (180 deg).
// At 120 FPS returns 0.5 (constant 8.33 ms physical shutter); at 30 FPS returns 0.125 (prevents low-FPS smear soup).
inline float evaluateHalfShutterScale(float dtSec, float strength = 1.f) {
  const float str = std::clamp(strength, 0.f, 2.5f);
  if(str <= 0.001f)
    return 0.f;
  const float fpsScale = (dtSec > 1e-4f && std::isfinite(dtSec))
                             ? std::clamp(TargetFrameTimeSec / dtSec, 0.25f, 2.0f)
                             : 1.f;
  return 0.5f * DefaultShutterAngle * fpsScale * str;
  }

// CPU mirrors of the depth-aware reconstruction weights in OpenGothic/shader/motionblur/motion_blur_gather.frag.
inline float softDepthCompare(float zA, float zB, float softZ) {
  return std::clamp(1.f - (zA - zB) / std::max(softZ, 1e-3f), 0.f, 1.f);
  }

inline float cone(float distPx, float speedPx) {
  if(speedPx < MinSpeedPx)
    return 0.f;
  return std::clamp(1.f - distPx / speedPx, 0.f, 1.f);
  }

inline float cylinder(float distPx, float speedPx) {
  if(speedPx < MinSpeedPx)
    return 0.f;
  const float e0 = 0.95f * speedPx;
  const float e1 = 1.05f * speedPx;
  const float t  = std::clamp((distPx - e0) / std::max(e1 - e0, 1e-5f), 0.f, 1.f);
  const float ss = t * t * (3.f - 2.f * t);
  return 1.f - ss;
  }

inline float sampleWeight(float distPx, float zCenter, float zSample, float speedCenter, float speedSample) {
  const float softZ = std::max(zCenter * 0.08f, 12.f);
  const float f     = softDepthCompare(zSample, zCenter, softZ); // sample in front of center
  const float b     = softDepthCompare(zCenter, zSample, softZ); // center in front of sample
  const float aY    = f * cone(distPx, speedSample);
  const float aX    = b * cone(distPx, speedCenter);
  // McGuire 2012 Eq. 4: when both center and sample move, smooth cylinder overlap eliminates
  // hard depth-silhouette step seams during camera pans; when either is still (<0.5 px), cylinder is 0.
  const float both  = cylinder(distPx, speedSample) * cylinder(distPx, speedCenter) * 2.f;
  return aY + aX + both;
  }

} // namespace MotionBlur
