#ifndef TEMPORAL_COMMON_GLSL
#define TEMPORAL_COMMON_GLSL

#extension GL_EXT_control_flow_attributes : enable

// Shared temporal AA / TAAU math (docs/graphics-plan.md, step 1): FP16 colour types on Metal, YCoCg conversion,
// 5-tap Keys cubic sampling, Karis variance box clipping, contrast-aware anti-flicker weight cap and accumulation.

#if defined(FP16)
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#define hfloat float16_t
#define hvec3  f16vec3
const float BoxEps = 1e-4;  // 1e-5 is below half's normal range
const float BoxFar = 60000; // 1e30 is past it
#else
#define hfloat float
#define hvec3  vec3
const float BoxEps = 1e-5;
const float BoxFar = 1e30;
#endif

const float WeightInit            = 0.05; // the weight of a frame taken as it is: soon replaced by converged samples
const float MaskSmooth            = 8.0;  // the reactive mask from 1/MaskSmooth takes one share and empties history weight
const float AntiFlickerStillSpeed = 0.08; // output px/frame (Taa::AntiFlickerStillSpeed): strict stillness gate for soft clip

const float ApartFloor           = 0.10; // Taa::AntiFlickerApart*: a colour within this share of the luminance is the same one
const float ApartLo              = 1.0;  // box extents away from which a history is another picture's
const float ApartHi              = 2.0;

const hfloat H025 = hfloat(0.25);
const hfloat H05  = hfloat(0.5);

hvec3 rgb2ycocg(hvec3 c) {
  return hvec3( H025*c.r + H05*c.g + H025*c.b,
                H05 *c.r           - H05 *c.b,
               -H025*c.r + H05*c.g - H025*c.b);
  }

hvec3 ycocg2rgb(hvec3 c) {
  return hvec3(c.x + c.y - c.z,
               c.x       + c.z,
               c.x - c.y - c.z);
  }

// 5 bilinear taps of the 4x4 cubic of Keys with a = -`sharp` (0.5: Catmull-Rom; more: deeper negative lobes);
// `pos` in texels of `tex`, `centerA` is the alpha of the centre tap, `tap` the five colours as read.
hvec3 sampleCubicTaps(sampler2D tex, vec2 pos, vec2 size, float sharp, out float centerA, out hvec3 tap[5]) {
  const vec2 pos1 = floor(pos - 0.5) + 0.5;
  const vec2 f    = pos - pos1;
  const vec2 g    = 1.0 - f;

  const vec2 w0  = -sharp*f*g*g;
  const vec2 w1  = 1.0 + f*f*((2.0 - sharp)*f - (3.0 - sharp));
  const vec2 w2  = 1.0 + g*g*((2.0 - sharp)*g - (3.0 - sharp));
  const vec2 w3  = -sharp*g*f*f;
  const vec2 w12 = w1 + w2;

  const vec2 tc0  = (pos1 - 1.0)/size;
  const vec2 tc3  = (pos1 + 2.0)/size;
  const vec2 tc12 = (pos1 + w2/w12)/size;

  const float  ks = w12.x*w0.y + w0.x*w12.y + w12.x*w12.y + w3.x*w12.y + w12.x*w3.y;
#if defined(FP16)
  const float  kn = 1.0/ks; // normalized before the sum: the half sum stays near the colour
#else
  const float  kn = 1.0;
#endif
  const hfloat k0 = hfloat(w12.x*w0.y *kn);
  const hfloat k1 = hfloat(w0.x *w12.y*kn);
  const hfloat k2 = hfloat(w12.x*w12.y*kn);
  const hfloat k3 = hfloat(w3.x *w12.y*kn);
  const hfloat k4 = hfloat(w12.x*w3.y *kn);

  const vec4 h12 = textureLod(tex, tc12, 0);
  centerA = h12.a;
  tap[0] = hvec3(textureLod(tex, vec2(tc12.x, tc0.y ), 0).rgb);
  tap[1] = hvec3(textureLod(tex, vec2(tc0.x,  tc12.y), 0).rgb);
  tap[2] = hvec3(h12.rgb);
  tap[3] = hvec3(textureLod(tex, vec2(tc3.x,  tc12.y), 0).rgb);
  tap[4] = hvec3(textureLod(tex, vec2(tc12.x, tc3.y ), 0).rgb);
  const hvec3 c = tap[0]*k0 + tap[1]*k1 + tap[2]*k2 + tap[3]*k3 + tap[4]*k4;
#if defined(FP16)
  return max(c, hvec3(0));
#else
  return max(c/ks, hvec3(0));
#endif
  }

hvec3 sampleCubic(sampler2D tex, vec2 pos, vec2 size, float sharp, out float centerA) {
  hvec3 tap[5];
  return sampleCubicTaps(tex, pos, size, sharp, centerA, tap);
  }

// How far `p` lies from the box centre, in the box's half extents (Taa::boxDistance).
float boxDistance(vec3 c, vec3 ext, vec3 p) {
  const vec3 a = abs(p - c)/max(ext, vec3(ApartFloor*max(c.x, p.x) + 1e-5));
  return max(a.x, max(a.y, a.z));
  }

// The anti-flicker holds a history outside of this frame's box where nothing moves, as a needle thinner than a pixel
// that this frame's samples have missed. Around such a needle the history still has the colours of the box. Where a
// figure has left the point, or a shadow has come over it, none of the history around it does: 1, no holding.
float historyApart(hvec3 c, hvec3 ext, hvec3 tap[5]) {
  float d = BoxFar;
  [[unroll]]
  for(int i=0; i<5; ++i)
    d = min(d, boxDistance(vec3(c), vec3(ext), vec3(rgb2ycocg(tap[i]))));
  return smoothstep(ApartLo, ApartHi, d);
  }

// From the box centre towards `p` until the box edge (Karis 2014).
hvec3 clipToBox(hvec3 c, hvec3 ext, hvec3 p) {
  const hvec3  e = ext + hfloat(BoxEps);
  const hvec3  v = p - c;
  const hvec3  a = abs(v/e);
  const hfloat m = max(a.x, max(a.y, a.z));
  return m>hfloat(1.0) ? c + v/m : p;
  }

// Contrast-aware history weight cap (Taa::temporalWeightCap): high-contrast sub-pixel detail accumulates up to
// wBase + wBoost in stillness while smooth areas stay near wBase and moving pixels drop to moveWeight.
float temporalWeightCap(float wBase, float wBoost, float contrast, float cLo, float cHi,
                        float move, float moveWeight) {
  const float span = max(cHi - cLo, 1e-5);
  const float u    = clamp((contrast - cLo)/span, 0.0, 1.0);
  const float t    = u*u*(3.0 - 2.0*u);
  const float wSt  = wBase + max(wBoost, 0.0)*t;
  return mix(wSt, moveWeight, clamp(move, 0.0, 1.0));
  }

// Scale clip trust with the boosted cap (Taa::temporalClipTrust) so a genuine box clip drops weight below 1.
float temporalClipTrust(float clipTrust, float wBase, float wCap) {
  if(clipTrust<=0.0)
    return 0.0;
  return clipTrust*max(wCap/max(wBase, 1.0), 1.0);
  }

// Unified temporal accumulation: luminance-weighted blend of `cur` and clipped `hist` with weight tracking,
// clip trust, bounded static weight decay, disocclusion attenuation and reactive mask emptying.
vec4 temporalAccumulate(vec3 cur, hvec3 hist, hvec3 histY, float histA,
                        float confM, float wBase, float wCap, float moved,
                        float clipTrust, float staticDecay, float stillClean,
                        float hidden, float k, float kS) {
  const float trust   = temporalClipTrust(clipTrust, wBase, wCap);
  const float wMin    = mix(0.0, clamp(staticDecay, 0.0, 1.0), clamp(stillClean, 0.0, 1.0));
  const float wFactor = max(1.0/(1.0 + trust*moved), wMin);
  const float wH      = min(max(histA, 0.0), wCap)*wFactor*(1.0 - hidden);
  const float aAcc    = confM/(confM + wH + 1e-4);
  const float a       = mix(mix(aAcc, 1.0/(1.0 + wBase), kS), 1.0, k);
  const float wCur    = a      /(1.0 + (1.0 - k)*float(rgb2ycocg(hvec3(cur)).x));
  const float wHist   = (1.0 - a)/(1.0 + (1.0 - k)*float(histY.x));
  const vec3  res     = (cur*wCur + vec3(hist)*wHist)/max(wCur + wHist, 1e-6);
  const float outW    = max(min(wH + confM, wCap)*(1.0 - kS), WeightInit);
  return vec4(res, outW);
  }

#endif
