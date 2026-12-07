#ifndef PARALLAX_GLSL
#define PARALLAX_GLSL

// Height-map Parallax Occlusion Mapping (POM, docs/world-detail-plan.md step D4;
// reports/render-features/2026-12-01-wet-pom/README.md).
// Uses OpenGothic's screen-space cotangent frame (same surface gradients as mappedNormal & eye iris parallax),
// distance-adaptive linear raymarch + secant/binary refinement, offset limiting, and explicit textureGrad
// preservation so 2x2 quad mipmaps never corrupt inside the loop.

const float PomFadeStartCm = 800.0;
const float PomFadeEndCm   = 1600.0;

float parallaxSampleHeight(uint tId, vec2 uv, vec2 gradX, vec2 gradY, bool useAo) {
#if defined(BINDLESS)
  nonuniformEXT uint texId = tId;
#else
  const uint texId = 0;
#endif
  const vec4 orm = textureGrad(sampler2D(textureOrm[texId], samplerMain), uv, gradX, gradY);
  return useAo ? orm.r : orm.a;
  }

// Compute POM-displaced UV and hit height in [0, 1] (0 = deep mortar crevice, 1 = raised stone surface).
// Returns original uv unchanged if outside distance/angle range or degenerate cotangent frame.
vec2 parallaxDisplaceUvRange(uint tId,
                             vec2 uv,
                             vec2 duvdx,
                             vec2 duvdy,
                             vec3 pos,
                             vec3 normal,
                             vec3 dpdx,
                             vec3 dpdy,
                             float scale,
                             bool useAo,
                             float fadeStartCm,
                             float fadeEndCm,
                             out float hitHeight) {
  hitHeight = 1.0;
  if(scale <= 1e-4)
    return uv;

  const vec3  toCam   = scene.camPos - pos;
  const float camDist = length(toCam);
  const float distFade = 1.0 - smoothstep(fadeStartCm, fadeEndCm, camDist);
  if(distFade <= 0.001)
    return uv;

  const vec3  n    = normalize(normal);
  const vec3  view = toCam / max(camDist, 1e-4);
  const float noV  = dot(n, view);
  const float angFade = smoothstep(0.08, 0.30, noV);
  const float fade = distFade * angFade;
  if(fade <= 0.001)
    return uv;

  // Surface gradients of u and v in world cm^-1 (exact cotangent frame, handles mirrored/rotated UVs).
  const float det = dot(n, cross(dpdx, dpdy));
  if(abs(det) <= 1e-20)
    return uv;

  const vec3  gradU   = (cross(dpdy, n) * duvdx.x + cross(n, dpdx) * duvdy.x) / det;
  const vec3  gradV   = (cross(dpdy, n) * duvdx.y + cross(n, dpdx) * duvdy.y) / det;
  const float uvPerCm = sqrt(max(0.5 * (dot(gradU, gradU) + dot(gradV, gradV)), 1e-12));

  // Offset-limited tangential ray into the recessed heightfield (prevents grazing stretch & silhouette disconnect).
  const vec3 tanRay   = (-view + n * noV) / (noV + 0.35);
  const vec2 maxShift = vec2(dot(gradU, tanRay), dot(gradV, tanRay)) * ((scale * fade) / uvPerCm);

  // Pre-scaled mip gradients stay constant across the variable-step loop (zero quad-seam artifacts).
  // Slightly wider mip footprint (1.5x) suppresses high-frequency micro-grain spikes in steep heightfields.
  const vec2 gradX = duvdx * (scene.mipGradScale * 1.5);
  const vec2 gradY = duvdy * (scene.mipGradScale * 1.5);

  // Adaptive step count: 6 steps head-on up to 20 steps at oblique viewing angles.
  const int   steps     = clamp(int(round(mix(20.0, 6.0, clamp(noV, 0.0, 1.0)))), 6, 20);
  const float stepDepth = 1.0 / float(steps);
  const vec2  stepUv    = maxShift * stepDepth;

  float curDepth = 0.0;
  vec2  curUv    = uv;
  float curH     = parallaxSampleHeight(tId, curUv, gradX, gradY, useAo);
  float prevH    = curH;
  float prevDepth = 0.0;

  // Fast exit if already at the top crest.
  if(curH >= 0.996) {
    hitHeight = curH;
    return uv;
    }

  for(int i = 0; i < steps; ++i) {
    if(curDepth >= 1.0 - curH)
      break;
    prevDepth = curDepth;
    prevH     = curH;
    curDepth += stepDepth;
    curUv    += stepUv;
    curH      = parallaxSampleHeight(tId, curUv, gradX, gradY, useAo);
    }

  // 2-step binary refinement between [prevDepth, curDepth] for razor-crisp stone edges without stepping.
  float loD = prevDepth;
  float hiD = curDepth;
  float loH = prevH;
  float hiH = curH;
  for(int r = 0; r < 2; ++r) {
    const float midD = 0.5 * (loD + hiD);
    const float midH = parallaxSampleHeight(tId, uv + maxShift * midD, gradX, gradY, useAo);
    if(midD < 1.0 - midH) {
      loD = midD;
      loH = midH;
      } else {
      hiD = midD;
      hiH = midH;
      }
    }

  // Final linear secant contact interpolation inside the refined bracket.
  const float dBefore = (1.0 - loH) - loD;
  const float dAfter  = hiD - (1.0 - hiH);
  const float denom   = dBefore + dAfter;
  const float w       = denom > 1e-5 ? clamp(dBefore / denom, 0.0, 1.0) : 0.5;
  const float bestD   = mix(loD, hiD, w);
  hitHeight           = clamp(1.0 - bestD, 0.0, 1.0);
  return uv + maxShift * bestD;
  }

vec2 parallaxDisplaceUv(uint tId,
                        vec2 uv,
                        vec2 duvdx,
                        vec2 duvdy,
                        vec3 pos,
                        vec3 normal,
                        vec3 dpdx,
                        vec3 dpdy,
                        float scale,
                        bool useAo,
                        out float hitHeight) {
  return parallaxDisplaceUvRange(tId, uv, duvdx, duvdy, pos, normal, dpdx, dpdy, scale, useAo,
                                 PomFadeStartCm, PomFadeEndCm, hitHeight);
  }

#endif
