#ifndef WETNESS_GLSL
#define WETNESS_GLSL

// Physical wet surfaces, standing puddles & animated raindrop ripples
// (reports/render-features/2026-12-01-wet-pom/README.md; Lekner & Dorf 1988, Lagarde 2012).

float wetHash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
  }

vec3 wetHash32(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yxz + 33.33);
  return fract((p3.xxy + p3.yzz) * p3.zyx);
  }

float wetValueNoise(vec2 p) {
  const vec2 i = floor(p);
  vec2       f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  const float a = wetHash12(i);
  const float b = wetHash12(i + vec2(1.0, 0.0));
  const float c = wetHash12(i + vec2(0.0, 1.0));
  const float d = wetHash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
  }

// 3-octave world-space fBm for organic puddle basins across stone streets and dirt roads.
float wetFbm(vec2 p) {
  float sum = 0.0;
  float amp = 0.55;
  mat2  rot = mat2(0.80, -0.60, 0.60, 0.80);
  for(int i = 0; i < 3; ++i) {
    sum += amp * wetValueNoise(p);
    p    = rot * p * 2.07 + vec2(13.7, 7.3);
    amp *= 0.45;
    }
  return sum / 0.90875;
  }

// Porous albedo darkening in G-buffer sRGB encoding (matches OpenGothic's textureAlbedo() = invACES(sRGB^2.2 * 0.78)*5).
// Darkens porous stone/wood/dirt ~45-55% in linear light while deepening saturation instead of turning muddy grey;
// metals and already-smooth non-porous surfaces barely darken.
vec3 wetPorousAlbedo(vec3 gbufSrgb, float baseRoughness, float metallic, float wetAmount) {
  const float porosity = clamp((baseRoughness - 0.22) / 0.68, 0.0, 1.0) * (1.0 - metallic);
  const float k        = clamp(wetAmount * porosity, 0.0, 1.0);
  if(k <= 0.001)
    return gbufSrgb;
  // Power curve deepens chroma (internal total reflection in water film); multiplier lowers diffuse reflectance.
  // Moderated so dark weathered wood barrels/crates stay rich wet timber instead of crushing to black.
  const vec3 darkened = pow(max(gbufSrgb, vec3(1e-4)), vec3(1.0 + 0.32 * k)) * (1.0 - 0.28 * k);
  return clamp(darkened, vec3(0.0), vec3(1.0));
  }

// Standing puddle distance fade (matches Wetness::puddleDistanceFade in common/graphics/wetness.h):
// keeps full standing puddles in the near/mid ground (0..18 m) while transitioning distant ground (18..42 m)
// cleanly to wet dark stone, preventing distant piers from visually flooding into the sky reflection.
float wetPuddleDistanceFade(float camDistCm) {
  return 1.0 - smoothstep(1800.0, 4200.0, camDistCm);
  }

// Gentle grazing-angle roughness lift beyond 8..22 m (matches Wetness::puddleRoughness):
// preserves crisp 0.022 mirrors nearby while avoiding harsh flat-sky sheets at shallow far angles.
float wetPuddleRoughness(float camDistCm, float viewUp) {
  const float grazing = 1.0 - smoothstep(0.06, 0.24, max(viewUp, 0.0));
  const float distW   = smoothstep(800.0, 2200.0, camDistCm);
  return 0.022 + 0.075 * grazing * distW;
  }

// Standing puddle mask in [0, 1] on genuinely flat horizontal ground & stone plazas.
// Water pools in low cobblestone mortar crevices (low AO) before flooding flat stone crowns.
float wetPuddleMask(vec3 worldPosCm, vec3 geomN, float ao, float albedoLuma, float puddleLevel) {
  if(puddleLevel <= 0.001)
    return 0.0;
  // Restrict standing puddles strictly to flat ground (< ~15 deg fade, full < ~7 deg):
  // prevents standing puddles on sloped staircases, ramps & tilted roofs.
  const float flatUp = smoothstep(0.965, 0.992, geomN.y);
  if(flatUp <= 0.001)
    return 0.0;

  // Macro depressions (~2.6 m & ~0.9 m) + fine stone-scale variation (~0.45 m) leaving clear wet-stone islands.
  const vec2  posM    = worldPosCm.xz * 0.01;
  const float macro   = wetFbm(posM * 0.38 + vec2(4.1, -2.7));
  const float detail  = wetValueNoise(posM * 2.1 + vec2(-9.3, 5.2));
  // Gentle crevice height bias from AO + low-weight albedo luma so puddle rims stay organic without pixel speckle.
  const float crevice = clamp((1.0 - ao) * 0.55 + (1.0 - smoothstep(0.10, 0.65, albedoLuma)) * 0.14, 0.0, 1.0);

  // Height of terrain + stone relief (~0.18..0.72); puddles fill wherever basin < waterH.
  const float basin   = macro * 0.78 + detail * 0.18 - crevice * 0.14;
  // At puddleLevel=0.35 only mortar/low dips pool; at 1.0 organic puddles cover ~35-42% with clear wet stone between them.
  const float waterH  = mix(0.22, 0.445, puddleLevel);
  const float puddle  = smoothstep(waterH + 0.042, waterH - 0.028, basin);
  return clamp(puddle * flatUp, 0.0, 1.0);
  }

// Single layer of Lagarde 2012 concentric expanding raindrop ripples in a regular world-space grid.
vec2 wetRippleLayer(vec2 uv, float timeSec) {
  const vec2 cell = floor(uv);
  const vec2 f    = fract(uv);
  vec2 grad = vec2(0.0);

  for(int j = -1; j <= 1; ++j) {
    for(int i = -1; i <= 1; ++i) {
      const vec2  nb  = cell + vec2(float(i), float(j));
      const vec3  rnd = wetHash32(nb);
      const float t   = fract(timeSec * (0.72 + 0.36 * rnd.z) + rnd.x);
      // Drop center jittered safely inside its cell so rings stay well inside the 3x3 neighborhood.
      const vec2  ctr = vec2(float(i), float(j)) + mix(vec2(0.22), vec2(0.78), rnd.xy);
      const vec2  d   = f - ctr;
      const float r   = length(d);
      const float maxR = 0.55;
      const float waveR = t * maxR;
      const float dist  = r - waveR;
      if(r > 1e-4 && abs(dist) < 0.16 && r < maxR) {
        // Two-crest damped ring pulse that fades smoothly at birth (t=0) and death (t=1).
        const float env  = (1.0 - t) * (1.0 - t) * smoothstep(0.0, 0.08, t) * (1.0 - smoothstep(0.0, 0.16, abs(dist)));
        const float wave = sin(dist * 38.0) * env;
        grad += (d / r) * wave;
        }
      }
    }
  return grad;
  }

// Dual-scale raindrop ripple normal perturbation (world XZ slope) with distance fade for zero TAA shimmer.
vec2 wetRainRipples(vec2 worldXZCm, float timeSec, float rainIntensity, float camDistCm) {
  if(rainIntensity <= 0.001)
    return vec2(0.0);
  const float distFade = 1.0 - smoothstep(700.0, 2000.0, camDistCm);
  if(distFade <= 0.001)
    return vec2(0.0);

  const vec2 p = worldXZCm * 0.01; // meters
  vec2 g = wetRippleLayer(p * 2.1, timeSec * 1.15);
  if(distFade > 0.25)
    g += 0.65 * wetRippleLayer(p * 3.7 + vec2(17.3, -11.9), timeSec * 1.45 + 0.37);
  return g * (0.14 * rainIntensity * distFade);
  }

// Subtle vertical rain-streak wetness modulation on walls and steep stone facades.
float wetWallStreaks(vec3 worldPosCm, vec3 geomN, float timeSec, float rainIntensity) {
  const float wallMask = 1.0 - smoothstep(0.42, 0.78, abs(geomN.y));
  if(wallMask <= 0.001)
    return 0.0;
  // Choose horizontal axis perpendicular to wall normal so streaks never stretch along either X or Z wall.
  const float horiz = abs(geomN.x) > abs(geomN.z) ? worldPosCm.z : worldPosCm.x;
  const float u     = horiz * 0.032; // ~31 cm streak spacing
  const float v     = worldPosCm.y * 0.006 + timeSec * (0.45 * rainIntensity);
  const float n0    = wetValueNoise(vec2(u, v));
  const float n1    = wetValueNoise(vec2(u * 2.4 + 5.1, v * 1.7));
  const float streak = smoothstep(0.45, 0.85, n0 * 0.65 + n1 * 0.35);
  return streak * wallMask;
  }

#endif
