#ifndef DOF_COMMON_GLSL
#define DOF_COMMON_GLSL

// Matches Dof::Push in OpenGothic/common/graphics/dof.h (32 bytes, std140).
struct DofPush {
  float focusDistCm;   // distance from camera to sharp focus plane (cm)
  float deadZoneCm;    // half-width of 100% sharp zone around focus plane (cm)
  float cocScale;      // thin-lens CoC scale (full-res pixels at infinity)
  float maxNearPx;     // max foreground blur radius (full-res pixels)
  float maxFarPx;      // max background blur radius (full-res pixels)
  float blend;         // 0..1 smooth dialogue enter/exit weight
  float rcasSharpness; // RCAS sharpening applied only to sharp in-focus pixels in composite
  float pad0;
  };

// Returns signed Circle of Confusion in full-res pixels (>0 far background, <0 near foreground, 0 in dead zone).
float evalSignedCoC(float linZ, const DofPush p) {
  const float delta = linZ - p.focusDistCm;
  if(abs(delta) <= p.deadZoneCm)
    return 0.0;
  const float effDelta = delta - sign(delta) * p.deadZoneCm;
  const float raw      = p.cocScale * (effDelta / max(linZ, 1.0));
  return clamp(raw, -p.maxNearPx, p.maxFarPx);
  }

// Gentle HDR firefly cap preserves bright circular torch/window bokeh discs without NaN/explosions.
vec3 dofSanitizeHdr(vec3 c) {
  c = max(c, vec3(0.0));
  const float m = max(c.r, max(c.g, c.b));
  if(m > 16.0)
    c *= 16.0 / m;
  return c;
  }

#endif
