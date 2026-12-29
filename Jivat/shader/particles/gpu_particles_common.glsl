#ifndef GPU_PARTICLES_COMMON_GLSL
#define GPU_PARTICLES_COMMON_GLSL

// Shared structures, curl-noise and physics profiles for GpuParticles (Stage 1 of docs/physics-fx-architecture.md).
// Mirror on CPU: Jivat/common/graphics/pfx/gpuparticles.h — keep struct layouts in sync.

const uint GpuPfxKindSparks      = 0u;
const uint GpuPfxKindEmbers      = 1u;
const uint GpuPfxKindSnow        = 2u;
const uint GpuPfxKindSteam       = 3u;
const uint GpuPfxKindDebrisWood  = 4u;
const uint GpuPfxKindDebrisStone = 5u;
const uint GpuPfxKindDebrisIce   = 6u;
const uint GpuPfxKindWater       = 7u;
const uint GpuPfxKindLeaf        = 8u; // floats on the solver's water
const uint GpuPfxKindTwig        = 9u; // the same

const uint GpuPfxFlagAdditive = 1u << 0u;
const uint GpuPfxFlagStretch  = 1u << 1u;
const uint GpuPfxFlagBounce   = 1u << 2u;
const uint GpuPfxFlagLit      = 1u << 3u;
const uint GpuPfxFlagSoft     = 1u << 4u;
const uint GpuPfxFlagSpin     = 1u << 5u;

const float FloatFadeSec = 1.5; // a leaf comes and goes

struct ParticleGpu {
  vec4 posLife;    // xyz: world pos (cm), w: remaining life (s)
  vec4 velMaxLife; // xyz: velocity (cm/s), w: initial life (s)
  vec4 color;      // rgb: linear HDR or albedo, a: base alpha
  vec4 meta;       // x: size (cm), y: angle (rad), z: angVel (rad/s), w: floatBits(kind | flags<<8 | seed16<<16)
  };

struct SpawnCmdGpu {
  vec4  posRadius;  // xyz: world origin (cm), w: spawn sphere radius (cm)
  vec4  dirSpread;  // xyz: unit cone axis, w: cone spread [0..1]
  vec4  speedLife;  // x: speedMin, y: speedMax (cm/s), z: lifeMin, w: lifeMax (s)
  vec4  colorStart; // rgba: linear color & base alpha
  uvec4 meta;       // x: prefixOffset, y: count, z: kind | flags<<8 | sizeMin01mm<<16, w: seed16 | sizeMax01mm<<16
  };

// Layout matches DrawIndirectCommand / DispatchIndirectCommand of Tempest (all uint32, std430).
// Byte offsets:
//   emitDispatch :  8 * 4 = 32
//   simDispatch  : 12 * 4 = 48
//   drawAdd      : 16 * 4 = 64
//   drawAlpha    : 20 * 4 = 80
struct GpuPfxCounters {
  uint deadCount;       // 0
  uint aliveCountIn;    // 1
  uint aliveCountOut;   // 2
  uint drawCountAdd;    // 3

  uint drawCountAlpha;  // 4
  uint emitGranted;     // 5
  uint emitDeadBase;    // 6
  uint emitAliveBase;   // 7

  uint emitDispatchX;   // 8  (DispatchIndirectCommand at byte 32)
  uint emitDispatchY;   // 9
  uint emitDispatchZ;   // 10
  uint pad0;            // 11

  uint simDispatchX;    // 12 (DispatchIndirectCommand at byte 48)
  uint simDispatchY;    // 13
  uint simDispatchZ;    // 14
  uint pad1;            // 15

  uint drawAddVerts;    // 16 (DrawIndirectCommand at byte 64)
  uint drawAddInst;     // 17
  uint drawAddFirstV;   // 18
  uint drawAddFirstI;   // 19

  uint drawAlphaVerts;  // 20 (DrawIndirectCommand at byte 80)
  uint drawAlphaInst;   // 21
  uint drawAlphaFirstV; // 22
  uint drawAlphaFirstI; // 23
  };

uint gpuPfxHash(uint x) {
  x ^= x >> 16u;
  x *= 0x7FEB352Du;
  x ^= x >> 15u;
  x *= 0x846CA68Bu;
  x ^= x >> 16u;
  return x;
  }

float gpuPfxRand01(inout uint state) {
  state = gpuPfxHash(state);
  return float(state & 0x00FFFFFFu) * (1.0 / 16777216.0);
  }

// Divergence-free 6-wave icosahedral curl-noise field, matching PfxMotion::curl (common/graphics/pfx/pfxmotion.cpp).
// Units: `at` in cm, `timeSec` in s, `waveRadPerCm` in rad/cm, `driftCmPerSec` in cm/s, `strength` in cm/s^2.
vec3 gpuPfxCurl(vec3 at, float timeSec, float strength, float waveRadPerCm, float driftCmPerSec) {
  if(strength <= 0.0 || waveRadPerCm <= 0.0)
    return vec3(0.0);

  const vec3 k0 = vec3( 0.000000,  0.525731,  0.850651);
  const vec3 c0 = vec3( 0.000000,  0.850651, -0.525731);
  const vec3 k1 = vec3( 0.000000, -0.525731,  0.850651);
  const vec3 c1 = vec3(-0.793112,  0.594834,  0.130495);
  const vec3 k2 = vec3( 0.525731,  0.850651,  0.000000);
  const vec3 c2 = vec3( 0.850651, -0.525731,  0.000000);
  const vec3 k3 = vec3(-0.525731,  0.850651,  0.000000);
  const vec3 c3 = vec3( 0.594834,  0.367626, -0.714769);
  const vec3 k4 = vec3( 0.850651,  0.000000,  0.525731);
  const vec3 c4 = vec3(-0.525731,  0.000000,  0.850651);
  const vec3 k5 = vec3(-0.850651,  0.000000,  0.525731);
  const vec3 c5 = vec3(-0.367626,  0.714769, -0.594834);

  const float tau = 6.2831853;
  const float w   = waveRadPerCm;
  const float dt  = driftCmPerSec * timeSec;

  vec3 sum = vec3(0.0);
  sum += c0 * cos(w * 0.71 * (dot(k0, at) - dt) + 0.05 * tau);
  sum += c1 * cos(w * 1.00 * (dot(k1, at) - dt) + 0.33 * tau);
  sum += c2 * cos(w * 1.37 * (dot(k2, at) - dt) + 0.70 * tau);
  sum += c3 * cos(w * 0.86 * (dot(k3, at) - dt) + 0.19 * tau);
  sum += c4 * cos(w * 1.19 * (dot(k4, at) - dt) + 0.89 * tau);
  sum += c5 * cos(w * 1.58 * (dot(k5, at) - dt) + 0.52 * tau);
  return sum * (strength * 0.57735027); // sqrt(2/6)
  }

struct GpuPfxProfile {
  float gravity;       // cm/s^2 (+Y is up in Jivat)
  float drag;          // 1/s
  float windGain;      // multiplier on world air velocity
  float curlStrength;  // cm/s^2
  float curlWave;      // rad/cm
  float curlDrift;     // cm/s
  float restitution;   // normal bounce factor
  float friction;      // tangential damping on hit
  };

GpuPfxProfile gpuPfxProfile(uint kind) {
  GpuPfxProfile p;
  if(kind == GpuPfxKindSparks) {
    p.gravity      = -680.0;
    p.drag         = 1.40;
    p.windGain     = 0.85;
    p.curlStrength = 260.0;
    p.curlWave     = 0.045;
    p.curlDrift    = 90.0;
    p.restitution  = 0.48;
    p.friction     = 0.28;
    } else if(kind == GpuPfxKindEmbers) {
    p.gravity      = 45.0; // warm buoyancy upward
    p.drag         = 2.20;
    p.windGain     = 1.35;
    p.curlStrength = 220.0;
    p.curlWave     = 0.028;
    p.curlDrift    = 55.0;
    p.restitution  = 0.25;
    p.friction     = 0.50;
    } else if(kind == GpuPfxKindSnow) {
    p.gravity      = -58.0;
    p.drag         = 2.60;
    p.windGain     = 1.45;
    p.curlStrength = 175.0;
    p.curlWave     = 0.022;
    p.curlDrift    = 45.0;
    p.restitution  = 0.05;
    p.friction     = 0.90;
    } else if(kind == GpuPfxKindSteam) {
    p.gravity      = 55.0;
    p.drag         = 1.80;
    p.windGain     = 1.15;
    p.curlStrength = 110.0;
    p.curlWave     = 0.018;
    p.curlDrift    = 35.0;
    p.restitution  = 0.05;
    p.friction     = 0.65;
    } else if(kind == GpuPfxKindDebrisWood) {
    p.gravity      = -980.0;
    p.drag         = 0.48;
    p.windGain     = 0.25;
    p.curlStrength = 45.0;
    p.curlWave     = 0.030;
    p.curlDrift    = 30.0;
    p.restitution  = 0.36;
    p.friction     = 0.52;
    } else if(kind == GpuPfxKindDebrisIce) {
    p.gravity      = -980.0;
    p.drag         = 0.35;
    p.windGain     = 0.18;
    p.curlStrength = 25.0;
    p.curlWave     = 0.035;
    p.curlDrift    = 25.0;
    p.restitution  = 0.42;
    p.friction     = 0.22; // icy chips slide further
    } else if(kind == GpuPfxKindWater) {
    p.gravity      = -980.0;
    p.drag         = 0.90;
    p.windGain     = 0.30;
    p.curlStrength = 30.0;
    p.curlWave     = 0.030;
    p.curlDrift    = 30.0;
    p.restitution  = 0.0;
    p.friction     = 1.0;
    } else { // GpuPfxKindDebrisStone
    p.gravity      = -980.0;
    p.drag         = 0.32;
    p.windGain     = 0.12;
    p.curlStrength = 20.0;
    p.curlWave     = 0.035;
    p.curlDrift    = 20.0;
    p.restitution  = 0.28;
    p.friction     = 0.62;
    }
  return p;
  }

#endif
