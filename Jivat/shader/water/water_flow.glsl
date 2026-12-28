#ifndef WATER_FLOW_GLSL
#define WATER_FLOW_GLSL

// Dual-phase flowmap advection (reports/engine/2026-12-waterfall-st-flip):
// two copies shifted half a cycle apart, blended with a triangle weight so each phase resets at zero weight.
void waterDualPhase(vec2 baseUv, vec2 flowVel, float flowSpeed, float flowDistort, float phaseNoise,
                    out vec2 uv0, out vec2 uv1, out float blend) {
  const float t  = float(scene.tickCount32 % 1000000u) * 0.001 * flowSpeed;
  const float p0 = fract(t + phaseNoise);
  const float p1 = fract(t + phaseNoise + 0.5);
  uv0   = baseUv - flowVel * (p0 * flowDistort);
  uv1   = baseUv - flowVel * (p1 * flowDistort);
  blend = abs(2.0 * p0 - 1.0);
  }

vec3 waterAbsorptionTransmittance(float rayLenCm, vec3 absorption, float depthCm) {
  const float depth = rayLenCm / max(depthCm, 1.0);
  return exp(-depth * absorption * 1.25);
  }

#endif
