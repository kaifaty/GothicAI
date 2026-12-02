#version 450
#extension GL_ARB_separate_shader_objects : enable

// Pass 1 (internal G-buffer resolution -> RG16F):
// Combines camera reprojection velocity and per-object G-buffer residual velocity (gbufMotion)
// into a single frame-rate-normalized half-blur vector in output HDR pixels, clamped to maxRadiusPx.
// Both mv_cam and mv_obj are summed before shutter scaling to preserve Galilean invariance for
// camera-tracked foreground subjects (e.g., 3rd-person hero stays sharp while background blurs).

layout(push_constant, std430) uniform Push {
  mat4  reproject;
  float outW;
  float outH;
  float halfShutterScale;
  float maxRadiusPx;
  } push;

layout(binding = 0) uniform sampler2D depthTex;
layout(binding = 1) uniform sampler2D motionTex;

layout(location = 0) out vec2 outVelocity;

void main() {
  const ivec2 size = textureSize(depthTex, 0);
  const ivec2 pix  = ivec2(gl_FragCoord.xy);
  const float z    = texelFetch(depthTex, pix, 0).r;
  const vec2  ndc  = ((vec2(pix) + vec2(0.5)) / vec2(size)) * 2.0 - 1.0;

  const vec4 prev = push.reproject * vec4(ndc, z, 1.0);
  if(prev.w <= 1e-4) {
    outVelocity = vec2(0.0);
    return;
    }

  const vec2 mvCam   = (prev.xy / prev.w - ndc) * 0.5;
  const vec2 mvObj   = texelFetch(motionTex, pix, 0).xy;
  const vec2 mvTotal = mvCam + mvObj;

  vec2 halfVelPx = mvTotal * vec2(push.outW, push.outH) * push.halfShutterScale;

  // Reject NaN/Inf and clamp to max half-blur radius while preserving direction.
  if(any(isnan(halfVelPx)) || any(isinf(halfVelPx))) {
    outVelocity = vec2(0.0);
    return;
    }
  const float len2 = dot(halfVelPx, halfVelPx);
  const float maxR = push.maxRadiusPx;
  if(len2 > maxR * maxR)
    halfVelPx *= maxR * inversesqrt(len2);

  // Deadzone suppresses sub-pixel numerical jitter on stationary cameras.
  if(len2 < 0.04)
    halfVelPx = vec2(0.0);

  outVelocity = halfVelPx;
  }
