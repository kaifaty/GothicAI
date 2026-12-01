#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

// Dialogue Depth of Field (DoF) settings and thin-lens Circle of Confusion math mirrored in
// OpenGothic/shader/dof/dof_common.glsl (reports/render-features/2026-11-30-grading-dof/README.md).
// [INTERNAL] dof=dialog|off|on; OPENGOTHIC_DOF overrides INI.
namespace Dof {

enum class Mode : uint32_t {
  Off    = 0,
  Dialog = 1, // active only during NPC dialogues (0.000 ms during exploration/combat)
  On     = 2, // always active (for testing / bench inspection)
  };

// Matches DofPush in OpenGothic/shader/dof/dof_common.glsl (32 bytes, std140).
struct Push {
  float focusDistCm   = 180.f; // distance from camera to sharp focus plane (cm)
  float deadZoneCm    = 38.f;  // half-width of 100% sharp zone around focus plane (cm)
  float cocScale      = 14.8f; // thin-lens CoC scale (full-res pixels at infinity)
  float maxNearPx     = 5.5f;  // max foreground blur radius (full-res pixels)
  float maxFarPx      = 11.0f; // max background blur radius (full-res pixels)
  float blend         = 0.f;   // 0..1 smooth dialogue enter/exit weight
  float rcasSharpness = 0.f;   // RCAS sharpening applied only to sharp in-focus pixels in composite
  float pad0          = 0.f;
  };
static_assert(sizeof(Push) == 32);

inline const char* modeName(Mode m) {
  switch(m) {
    case Mode::Off:    return "off";
    case Mode::Dialog: return "dialog";
    case Mode::On:     return "on";
    }
  return "dialog";
  }

inline bool parseMode(std::string_view s, Mode& out) {
  if(s=="off" || s=="0") {
    out = Mode::Off;
    return true;
    }
  if(s=="dialog" || s=="auto" || s=="1") {
    out = Mode::Dialog;
    return true;
    }
  if(s=="on" || s=="always" || s=="2") {
    out = Mode::On;
    return true;
    }
  return false;
  }

// Compute resolution-invariant dialogue DoF parameters scaled to `screenH` (1080p baseline).
// `strength` scales bokeh radius (default 1.0 = ~f/2.4 portrait lens, 11 px max far radius at 1080p).
inline Push makeParams(float focusDistCm, uint32_t screenH, float blend, float rcasSharpness, float strength = 1.f) {
  const float hScale   = std::clamp(float(screenH) / 1080.f, 0.5f, 3.0f);
  const float str      = std::clamp(strength, 0.1f, 2.5f);
  const float focus    = std::clamp(focusDistCm, 45.f, 2500.f);
  // Keep head + shoulders razor-sharp: at least +-38 cm, scaling gently if camera stands farther back.
  const float deadZone = std::clamp(focus * 0.22f, 36.f, 65.f);
  const float maxFar   = 11.0f * hScale * str;
  const float maxNear  = 5.5f  * hScale * str;

  Push p;
  p.focusDistCm   = focus;
  p.deadZoneCm    = deadZone;
  p.cocScale      = maxFar * 1.35f;
  p.maxNearPx     = maxNear;
  p.maxFarPx      = maxFar;
  p.blend         = std::clamp(blend, 0.f, 1.f);
  p.rcasSharpness = std::max(rcasSharpness, 0.f);
  return p;
  }

// Exact CPU mirror of evalSignedCoC() in OpenGothic/shader/dof/dof_common.glsl.
// Returns signed Circle of Confusion in full-res pixels (>0 far background, <0 near foreground, 0 in dead zone).
inline float evalSignedCoC(float linZ, const Push& p) {
  const float delta = linZ - p.focusDistCm;
  if(std::fabs(delta) <= p.deadZoneCm)
    return 0.f;
  const float effDelta = delta - (delta > 0.f ? p.deadZoneCm : -p.deadZoneCm);
  const float raw      = p.cocScale * (effDelta / std::max(linZ, 1.f));
  return std::clamp(raw, -p.maxNearPx, p.maxFarPx);
  }

} // namespace Dof
