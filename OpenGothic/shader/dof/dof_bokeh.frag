#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "dof/dof_common.glsl"

// Pass 3 (half-res): 37-tap 3-ring concentric circular bokeh gather separating far and near fields
// (Jimenez SIGGRAPH 2014 / UE5 Diaphragm DoF).
// Far field weights each tap by its own farCoC >= tapDist so in-focus speaker heads never leak into the backdrop.
layout(push_constant, std140) uniform Push {
  DofPush dof;
  } push;

layout(binding = 0) uniform sampler2D halfColor;    // rgb: HDR, a: avgCoC
layout(binding = 1) uniform sampler2D halfCoc;      // r: minNearCoC (<=0), g: maxFarCoC (>=0)
layout(binding = 2) uniform sampler2D dilatedNear;  // r: dilated minNearCoC (<=0)

layout(location = 0) in  vec2 uv;
layout(location = 0) out vec4 outFar;  // rgb: far bokeh HDR, a: confidence
layout(location = 1) out vec4 outNear; // rgb: near bokeh HDR, a: coverage [0..1]

const float TwoPi = 6.28318530718;

void main() {
  const ivec2 halfSize  = textureSize(halfColor, 0);
  const vec2  invSize   = 1.0 / vec2(halfSize);
  const ivec2 px        = ivec2(gl_FragCoord.xy);

  const vec4  centerCol = texelFetch(halfColor, px, 0);
  const vec2  centerCoc = texelFetch(halfCoc,   px, 0).rg;
  const float dilNear   = texelFetch(dilatedNear, px, 0).r;

  // Convert full-res pixel CoC to half-res pixel radius.
  const float centerFarR  = centerCoc.g * 0.5;
  const float centerNearR = -dilNear * 0.5;

  vec3  farSum  = centerCol.rgb * 0.25;
  float farW    = 0.25;

  vec3  nearSum = vec3(0.0);
  float nearW   = 0.0;
  float nearCov = 0.0;

  if(centerCoc.r < -0.25) {
    nearSum = centerCol.rgb;
    nearW   = 1.0;
    nearCov = 1.0;
    }

  const bool doFar  = (centerFarR  > 0.35);
  const bool doNear = (centerNearR > 0.35);

  if(doFar || doNear) {
    // 4 concentric rings (1 + 6 + 12 + 18 + 24 = 61 taps): tight ring spacing keeps bright HDR torches
    // optically smooth even at strong aperture without introducing per-pixel rotation noise.
    const int   ringCounts[4] = int[4](6, 12, 18, 24);
    const float ringRadii[4]  = float[4](0.25, 0.50, 0.75, 1.0);
    const float ringPhase[4]  = float[4](0.0, 0.2617994, 0.1745329, 0.1308997);

    for(int ring = 0; ring < 4; ++ring) {
      const int   n     = ringCounts[ring];
      const float rNorm = ringRadii[ring];
      const float phase = ringPhase[ring];
      const float dAng  = TwoPi / float(n);

      for(int k = 0; k < n; ++k) {
        const float ang = phase + dAng * float(k);
        const vec2  dir = vec2(cos(ang), sin(ang));

        if(doFar) {
          const float tapR  = rNorm * centerFarR;
          const vec2  tapUv = clamp(uv + dir * (tapR * invSize), vec2(0.0), vec2(1.0));
          const vec3  sCol  = textureLod(halfColor, tapUv, 0).rgb;
          const float sFarR = textureLod(halfCoc,   tapUv, 0).g * 0.5;

          // Only accept background taps whose own CoC reaches the center pixel (strictly blocks foreground head bleed!).
          const float reach = smoothstep(tapR - 0.65, tapR + 0.65, sFarR);
          const float valid = smoothstep(0.15, 0.75, sFarR);
          const float w     = reach * valid;
          farSum += sCol * w;
          farW   += w;
          }

        if(doNear) {
          const float tapR   = rNorm * centerNearR;
          const vec2  tapUv  = clamp(uv + dir * (tapR * invSize), vec2(0.0), vec2(1.0));
          const vec3  sCol   = textureLod(halfColor, tapUv, 0).rgb;
          const float sNearR = -textureLod(halfCoc,  tapUv, 0).r * 0.5;

          const float reach = smoothstep(tapR - 0.85, tapR + 0.65, sNearR);
          const float valid = smoothstep(0.20, 0.80, sNearR);
          const float w     = reach * valid;
          nearSum += sCol * w;
          nearW   += w;
          nearCov += w;
          }
        }
      }
    }

  outFar = vec4(farSum / max(farW, 1e-4), clamp(farW, 0.0, 1.0));
  if(nearW > 1e-4) {
    // 61 total taps; scale coverage gently so feathered foreground edges stay smooth and translucent.
    const float alpha = clamp((nearCov / 61.0) * 1.85 * smoothstep(0.25, 1.25, centerNearR), 0.0, 1.0);
    outNear = vec4(nearSum / nearW, alpha);
    } else {
    outNear = vec4(0.0);
    }
  }
