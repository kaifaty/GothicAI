#ifndef TEMPORAL_RESOLVE_GLSL
#define TEMPORAL_RESOLVE_GLSL

#extension GL_ARB_separate_shader_objects : enable
#extension GL_EXT_control_flow_attributes : enable

#include "temporal_common.glsl"

// Unified temporal resolver for native TAA (TEMPORAL_NATIVE, single-pass 1x) and temporal upscale (TAAU, <1x
// with taau_prepare.frag). Both paths share the same YCoCg variance clipping, Keys/Catmull-Rom history lookup,
// contrast-aware phase-scaled anti-flicker weight cap, clip trust, inverse-luminance blend and reactive mask.

#if defined(TEMPORAL_NATIVE)

layout(push_constant, std430) uniform Push {
  mat4  reproject;     // this frame's NDC and depth -> the history's NDC, both with this frame's jitter
  float wMax;          // base history weight cap (9.0 -> 0.1 share at full history)
  uint  reset;         // no history: take the frame as it is
  float reactiveMax;   // the reactive mask's ceiling
  uint  reactive;      // 0: the mask is off and not read
  float wBoost;        // extra static history weight cap on high-contrast sub-pixel edges (0: off)
  float clipTrust;     // how fast a history moved by the box loses its weight
  float moveWeight;    // history weight cap in motion
  float moveSpeed;     // output pixels/frame of full motion
  float antiFlickerLo; // relative 3x3 luminance contrast where the boost starts
  float antiFlickerHi; // relative 3x3 luminance contrast where the boost is full
  float staticClip;    // soft clip blend rate toward the colour box on clean static pixels (1: hard clip)
  float staticDecay;   // minimum per-frame weight retention on clean static clip (0: off)
  } push;

layout(binding = 0) uniform sampler2D current;  // linear HDR, pre-exposed
layout(binding = 1) uniform sampler2D depth;
layout(binding = 2) uniform sampler2D history;  // bilinear
layout(binding = 3) uniform sampler2D motion;   // objects' own motion, texture coordinates, current -> previous
layout(binding = 4) uniform sampler2D reactive; // reactive mask of this frame, R8

layout(location = 0) out vec4 outHistory;

const float VarianceGamma = 1.0;

void main() {
  const ivec2 size = textureSize(current, 0);
  const ivec2 pix  = ivec2(gl_FragCoord.xy);
  const vec3  cur  = texelFetch(current, pix, 0).rgb;
  const float k    = push.reactive!=0 ? min(texelFetch(reactive, pix, 0).r, push.reactiveMax) : 0.0;
  const float kS   = clamp(k*MaskSmooth, 0.0, 1.0);

  if(push.reset!=0) {
    outHistory = vec4(cur, WeightInit);
    return;
    }

  // 3x3 neighbourhood of this frame: colour box and nearest depth (its vector carries edges)
  vec3  m1 = vec3(0), m2 = vec3(0);
  hvec3 nMin = hvec3( BoxFar), nMax = hvec3(-BoxFar);
  float zNear = 2.0;
  ivec2 zPix  = pix;
  [[unroll]]
  for(int y=-1; y<=1; ++y) {
    [[unroll]]
    for(int x=-1; x<=1; ++x) {
      const ivec2 at = clamp(pix + ivec2(x,y), ivec2(0), size-1);
      const hvec3 c  = rgb2ycocg(hvec3(texelFetch(current, at, 0).rgb));
      const vec3  cf = vec3(c);
      m1  += cf;
      m2  += cf*cf;
      nMin = min(nMin, c);
      nMax = max(nMax, c);
      const float z = texelFetch(depth, at, 0).r;
      if(z<zNear) {
        zNear = z;
        zPix  = at;
        }
      }
    }

  const vec2  sizeF  = vec2(size);
  const vec2  ndcZ   = ((vec2(zPix) + 0.5)/sizeF)*2.0 - 1.0;
  const vec4  prev4  = push.reproject*vec4(ndcZ, zNear, 1.0);
  const vec2  uv     = (vec2(pix) + 0.5)/sizeF;
  vec2        mv     = vec2(-2);
  vec2        histUv = vec2(-1);
  if(prev4.w>0.0) {
    mv     = (prev4.xy/prev4.w - ndcZ)*0.5 + texelFetch(motion, zPix, 0).xy;
    histUv = uv + mv;
    }

  if(any(lessThan(histUv, vec2(0))) || any(greaterThan(histUv, vec2(1)))) {
    outHistory = vec4(cur, WeightInit);
    return;
    }

  float histA = 0.0;
  hvec3 tap[5];
  hvec3 hist  = sampleCubicTaps(history, histUv*sizeF, sizeF, 0.5, histA, tap);
  if(any(isnan(hist)) || any(isinf(hist)))
    hist = hvec3(cur);

  // Variance box (Salvi 2016) inside 3x3 min-max
  const vec3  mean  = m1/9.0;
  const vec3  sigma = sqrt(max(m2/9.0 - mean*mean, vec3(0)));
  const hvec3 vMin  = max(hvec3(mean - VarianceGamma*sigma), nMin);
  const hvec3 vMax  = min(hvec3(mean + VarianceGamma*sigma), nMax);
  const hvec3 bMid  = H05*(vMax + vMin);
  const hvec3 bExt  = H05*(vMax - vMin);

  const float speed       = length(mv*sizeF);
  const float move        = clamp(speed/max(push.moveSpeed, 1e-4), 0.0, 1.0);
  const float stillStrict = 1.0 - clamp(speed/AntiFlickerStillSpeed, 0.0, 1.0);
  const float stillClean  = stillStrict*(1.0 - kS)*(1.0 - historyApart(bMid, bExt, tap));
  const hvec3 histY0     = rgb2ycocg(hist);
  const hvec3 clippedY   = clipToBox(bMid, bExt, histY0);
  const float clipAlpha  = mix(1.0, push.staticClip, stillClean);
  const hvec3 histY      = mix(histY0, clippedY, hfloat(clipAlpha));
  hist = max(ycocg2rgb(histY), hvec3(0));

  const float moved      = length(vec3(clippedY - histY0))/(length(vec3(bExt)) + 1e-3);
  const float contrast   = max(float(bExt.x), abs(float(histY0.x - bMid.x)))/(max(float(bMid.x), float(histY0.x)) + 1e-4);
  const float wCap       = temporalWeightCap(push.wMax, push.wBoost, contrast,
                                             push.antiFlickerLo, push.antiFlickerHi,
                                             move, push.moveWeight);

  outHistory = temporalAccumulate(cur, hist, histY, histA,
                                  1.0, push.wMax, wCap, moved,
                                  push.clipTrust, push.staticDecay, stillClean,
                                  0.0, k, kS);
  }

#else // Temporal upscale (TAAU, <1x with taau_prepare.frag)

layout(push_constant, std430) uniform Push {
  vec2  jitter;        // this frame's offset, input pixels: the picture is moved by +jitter (Taa::jitterMatrix)
  float wMax;          // base history weight cap: a centre sample takes 1/(1 + wMax) on smooth areas
  uint  reset;         // no history: the frame as it is
  float reactiveMax;   // the mask's ceiling
  uint  reactive;      // 0: the mask is off and not read
  float kernel;        // exp(-kernel*d^2), d in output pixels
  float clipTrust;     // how fast a history that the colour box has moved loses its weight
  float boxStatic;     // the colour box's extent where nothing moves, times its own; 1 in motion
  float boxMotion;     // output pixels a frame from which the box is its own size
  float histSharp;     // the history's cubic in full motion: Keys' -a, 0.5 is Catmull-Rom
  float moveConf;      // the weight of the enlarged frame in full motion, as a sample at every pixel's centre
  float moveSpeed;     // output pixels a frame from which the motion is full
  float depthClip;     // the share of its weight that the history of a hidden point loses
  float edgeBox;       // 1: a texel at another surface's edge keeps the box at its own size
  float moveWeight;    // the most weight a history keeps in full motion
  float wBoost;        // extra static history weight cap on high-contrast sub-pixel detail (scaled by phases)
  float antiFlickerLo; // relative 3x3 luminance contrast where the boost starts
  float antiFlickerHi; // relative 3x3 luminance contrast where the boost is full
  float staticClip;    // soft clip blend rate toward the colour box on clean static pixels (1: hard clip)
  float staticDecay;   // minimum per-frame weight retention on clean static clip (0: off)
  } push;

layout(binding = 0) uniform sampler2D current;  // linear HDR, pre-exposed, input resolution, bilinear
layout(binding = 1) uniform sampler2D boxMid;   // taau_prepare.frag: the box's centre, YCoCg; a: motion x
layout(binding = 2) uniform sampler2D boxExt;   // taau_prepare.frag: the box's half extent, YCoCg; a: motion y
layout(binding = 3) uniform sampler2D history;  // bilinear, output resolution
layout(binding = 4) uniform sampler2D reactive; // the reactive mask of this frame, R8, input resolution
layout(binding = 5) uniform sampler2D flags;    // taau_prepare.frag: r: hidden, g: the edge

layout(location = 0) out vec4 outHistory; // the tonemapping sharpens the scene from it (tonemapping.frag RCAS)

void main() {
  const ivec2 inSizeI = textureSize(current, 0);
  const vec2  inSize  = vec2(inSizeI);
  const vec2  outSize = vec2(textureSize(history, 0));
  const vec2  uv      = gl_FragCoord.xy/outSize;
  const vec2  scale   = outSize/inSize;

  // The picture is moved by +jitter, so the point at this pixel's centre lies at uv*inSize + jitter of the input,
  // and the input texel that holds it sampled the scene `d0` input pixels away from that centre (Taa::upscaleTap)
  const vec2  pos = uv*inSize + push.jitter;
  const ivec2 c   = clamp(ivec2(floor(pos)), ivec2(0), inSizeI-1);
  const vec2  d0  = (vec2(c) + 0.5) - pos;
  const vec2  dC  = d0*scale;

  // Motion of the nearest point of the texel's neighbourhood: camera's and object's own
  const vec4  bm     = texelFetch(boxMid, c, 0);
  const vec4  be     = texelFetch(boxExt, c, 0);
  const vec2  mv     = vec2(bm.a, be.a);
  const vec2  histUv = uv + mv;
  const float k      = push.reactive!=0 ? min(texelFetch(reactive, c, 0).r, push.reactiveMax) : 0.0;

  const bool  alone  = push.reset!=0 || any(lessThan(histUv, vec2(0))) || any(greaterThan(histUv, vec2(1)));
  float unused = 0.0;
  if(alone) {
    outHistory = vec4(sampleCubic(current, pos, inSize, 0.5, unused), WeightInit);
    return;
    }

  const float speed  = length(mv*outSize);
  const float still  = 1.0 - clamp(speed/push.boxMotion, 0.0, 1.0);
  const float move   = clamp(speed/push.moveSpeed, 0.0, 1.0);
  const float conf   = exp(-push.kernel*dot(dC,dC)); // 1: a sample at this pixel's centre
  const float kS     = clamp(k*MaskSmooth, 0.0, 1.0);
  const vec2  fl     = (push.depthClip>0.0 || push.edgeBox>0.0) ? texelFetch(flags, c, 0).rg : vec2(0);
  const float hidden = fl.r*push.depthClip;
  const float edge   = fl.g*push.edgeBox;
  const float kE     = max(max(kS, move), hidden);
  vec3        cur    = texelFetch(current, c, 0).rgb;
  if(kE>0.0)
    cur = mix(cur, vec3(sampleCubic(current, pos, inSize, 0.5, unused)), kE);

  float histA = 0.0;
  hvec3 hist  = sampleCubic(history, histUv*outSize, outSize, mix(0.5, push.histSharp, move), histA);
  if(any(isnan(hist)) || any(isinf(hist)))
    hist = hvec3(cur);

  const float stillStrict = 1.0 - clamp(speed/AntiFlickerStillSpeed, 0.0, 1.0);
  const float stillClean  = stillStrict*(1.0 - max(hidden, edge))*(1.0 - kS);
  const float held        = clamp((histA - WeightInit)/(1.0 - WeightInit), 0.0, 1.0);
  const hvec3 bMid       = hvec3(bm.rgb);
  const hvec3 bExt       = hvec3(be.rgb)*hfloat(mix(1.0, push.boxStatic, still*held*(1.0 - max(hidden, edge))));
  const hvec3 histY0     = rgb2ycocg(hist);
  const hvec3 clippedY   = clipToBox(bMid, bExt, histY0);
  const float clipAlpha  = mix(1.0, push.staticClip, stillClean);
  const hvec3 histY      = mix(histY0, clippedY, hfloat(clipAlpha));
  hist = max(ycocg2rgb(histY), hvec3(0));

  const float moved      = length(vec3(clippedY - histY0))/(length(vec3(bExt)) + 1e-3);
  // Relative 3x3 input luminance contrast (un-widened `be.x`, which carries the temporal envelope when still):
  // smooth surfaces stay at wMax while sub-pixel edges accumulate up to wMax + wBoost.
  const float contrast   = float(be.x)/(float(bm.x) + 1e-4);
  const float wCap       = temporalWeightCap(push.wMax, push.wBoost, contrast,
                                             push.antiFlickerLo, push.antiFlickerHi,
                                             move, push.moveWeight);
  // Disoccluded pixels already bicubically upscaled `cur` (kE >= hidden); lift sample confidence with
  // `hidden` so off-centre 2x TAAU pixels (where exp(-6*d^2) ~ 1e-5) replace the uncovered occluder
  // immediately instead of preserving ~94% of the old head/sword history.
  const float confM      = mix(mix(conf, push.moveConf, move), 1.0, hidden);

  outHistory = temporalAccumulate(cur, hist, histY, histA,
                                  confM, push.wMax, wCap, moved,
                                  push.clipTrust, push.staticDecay, stillClean,
                                  hidden, k, kS);
  }

#endif

#endif
