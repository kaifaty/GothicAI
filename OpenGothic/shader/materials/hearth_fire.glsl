#ifndef HEARTH_FIRE_GLSL
#define HEARTH_FIRE_GLSL

// World-wide automatic procedural HDR fire & breathing hearth embers (graphics/hearthfire.h).
// Research note: reports/render-features/2026-12-03-hearth-fire/README.md.

// Must match HearthFire::FlameStyle in common/graphics/hearthfire.h.
const uint HearthFlameTongue   = 1u;
const uint HearthFlameEmber    = 2u;
const uint HearthFlameFireball = 3u;
const uint HearthFlameFlipbook = 4u;

// Must match HearthFire::EmberStyle in common/graphics/hearthfire.h.
const uint HearthEmberFireplace = 1u;
const uint HearthEmberBrazier   = 2u;
const uint HearthEmberStoveGrate = 3u;
const uint HearthEmberStoveDoor = 4u;
const uint HearthEmberLava      = 5u;

float hearthHash3(vec3 p) {
  p = fract(p * vec3(0.1031, 0.1030, 0.0973));
  p += dot(p, p.yxz + 33.33);
  return fract((p.x + p.y) * p.z);
  }

float hearthNoise3(vec3 p) {
  const vec3 i = floor(p);
  vec3       f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  const float a = mix(mix(hearthHash3(i),                   hearthHash3(i + vec3(1,0,0)), f.x),
                      mix(hearthHash3(i + vec3(0,1,0)),     hearthHash3(i + vec3(1,1,0)), f.x), f.y);
  const float b = mix(mix(hearthHash3(i + vec3(0,0,1)),     hearthHash3(i + vec3(1,0,1)), f.x),
                      mix(hearthHash3(i + vec3(0,1,1)),     hearthHash3(i + vec3(1,1,1)), f.x), f.y);
  return mix(a, b, f.z);
  }

// 3-octave turbulent fBm for rising fire tongues & glowing charcoal veins.
float hearthFbm(vec3 p) {
  float v = 0.0;
  float a = 0.56;
  v += a * hearthNoise3(p);
  p  = p * 2.07 + vec3(11.3, -4.7, 7.1);
  a *= 0.50;
  v += a * hearthNoise3(p);
  p  = p * 2.13 + vec3(-6.1, 9.4, 3.7);
  a *= 0.50;
  v += a * hearthNoise3(p);
  return v;
  }

// Physical blackbody palette for wood/charcoal combustion (linear sRGB before HDR gain):
// deep soot-crimson rim -> saturated fire orange -> bright amber -> incandescent white-gold core.
vec3 hearthBlackbody(float temp) {
  const float t = clamp(temp, 0.0, 1.0);
  const vec3 c0 = vec3(0.08, 0.004, 0.0005); // dark red soot edge
  const vec3 c1 = vec3(0.72, 0.065, 0.004);  // deep glowing crimson-orange
  const vec3 c2 = vec3(1.00, 0.30,  0.022);  // vivid fire orange
  const vec3 c3 = vec3(1.00, 0.72,  0.16);   // blazing golden amber
  const vec3 c4 = vec3(1.00, 0.96,  0.78);   // incandescent white-gold core
  vec3 col = mix(c0, c1, smoothstep(0.00, 0.22, t));
  col      = mix(col, c2, smoothstep(0.20, 0.50, t));
  col      = mix(col, c3, smoothstep(0.48, 0.78, t));
  col      = mix(col, c4, smoothstep(0.74, 1.00, t));
  return col;
  }

#if defined(EMISSIVE) && (MESH_TYPE==T_PFX) && !defined(MULTIPLY)
// Evaluates modern procedural turbulent HDR flame radiance on vanilla additive fire sprites/PFX.
// Preserves full sprite height and footprint (zero quad clipping, no double-alpha attenuation),
// supports wind lean & coherent 3D rising convection, preserves non-fire colored magic tints,
// and applies HDR core-to-rim gain separation so outer tongues stay vivid orange-crimson under AgX
// while inner cores blaze incandescent white-gold.
vec3 evalHearthFlame(vec4 texSample, vec2 uv, vec3 tintRgb, vec3 wpos, uint style, float nightGain, inout float alpha) {
  // Use perceptual sRGB brightness so dim rising flame tips retain full sensitivity instead of being
  // crushed by gamma decoding before turbulence modulation.
  const vec3  srgb    = clamp(texSample.rgb, 0.0, 1.0);
  const float texPeak = max(srgb.r, max(srgb.g, srgb.b));
  const float texLum  = dot(srgb, vec3(0.30, 0.56, 0.14));
  const float fuelRaw = mix(texLum, texPeak, 0.65);
  if(fuelRaw < 0.008)
    return vec3(0.0);

  // Soft quad-edge margin so procedural tongues never clip sharply against billboard borders.
  const vec2  edgeDist = min(uv, 1.0 - uv);
  const float quadMask = smoothstep(0.01, 0.10, min(edgeDist.x, edgeDist.y));
  const float radial   = clamp(1.0 - length((uv - vec2(0.5, 0.54)) * vec2(1.95, 1.80)), 0.0, 1.0);
  // In pfx.vert V=1 is the bottom of the sprite and V=0 is the top rising tip.
  const float height   = clamp(1.0 - uv.y, 0.0, 1.0);

  // Detect whether the emitter carries a non-fire magic color tint (blue/green/violet).
  const float tintMax  = max(tintRgb.r, max(tintRgb.g, tintRgb.b));
  const bool  warmTint = (tintMax < 0.01) || (tintRgb.r >= tintRgb.b * 1.08 && tintRgb.r >= tintRgb.g * 0.82);

  // Coherent 3D world-space clock (wraps cleanly every 600 s).
  const float time = float(scene.tickCount32 % 600000u) * 0.001;

  // Subtle upper-tip wind lean from worldWind (scene.glsl).
  const vec2  windXz = (scene.worldWind.w > 0.5) ? scene.worldWind.xy * (height * height * 12.0) : vec2(0.0);

  float density = 0.0;
  float temp    = 0.0;

  if(style == HearthFlameEmber) {
    // Slow breathing glowing ember/coal sprite without tall flame tongues.
    const vec3  q     = wpos * 0.055 + vec3(0.0, -time * 0.55, 0.0);
    const float n     = hearthFbm(q);
    const float pulse = 0.82 + 0.18 * sin(time * 2.7 + wpos.x * 0.17 + wpos.z * 0.13);
    const float env   = smoothstep(0.02, 0.58, fuelRaw) * (0.55 + 0.45 * radial) * quadMask;
    density           = env * clamp(0.75 + 0.70 * n, 0.0, 1.45) * pulse;
    temp              = clamp(density * 0.68 + n * 0.22, 0.0, 0.90);
    }
  else if(style == HearthFlameFireball) {
    // Isotropic 3D turbulent plasma/fireball tongues.
    const vec3  q0     = wpos * 0.052 - vec3(0.0, time * 2.6, 0.0);
    const vec3  warp   = vec3(hearthNoise3(q0 + vec3(3.1, 1.7, 5.3)),
                              hearthNoise3(q0 + vec3(8.7, 4.3, 2.1)),
                              hearthNoise3(q0 + vec3(2.3, 9.1, 6.7))) - vec3(0.5);
    const float n      = hearthFbm(q0 * 1.50 + warp * 1.65);
    const float center = clamp(1.0 - length((uv - vec2(0.5)) * 2.05), 0.0, 1.0);
    const float base   = smoothstep(0.015, 0.52, fuelRaw) * quadMask;
    const float carve  = mix(0.28, 1.48, smoothstep(0.22, 0.80, n));
    density            = base * mix(carve, 1.18, center * 0.65);
    temp               = clamp(center * 0.55 + base * 0.42 + (n - 0.38) * 0.50, 0.0, 1.0);
    }
  else {
    // HearthFlameTongue: campfires, braziers, fireplaces, torches, burning bodies.
    // Domain-warped rising convection field in 3D world space (~20 cm cells rising ~3.2 m/s).
    vec3 q = vec3((wpos.x - windXz.x) * 0.055,
                  wpos.y * 0.036 - time * 3.4,
                  (wpos.z - windXz.y) * 0.055);
    // Sprite-local phase breaks up blocky 32x32/64x64 texels on close-up torches & campfires.
    q.xz += (uv - vec2(0.5)) * 1.35;

    const float w1    = hearthNoise3(q * 1.15 + vec3(4.1, -time * 1.8, 2.9)) - 0.5;
    const float w2    = hearthNoise3(q * 2.25 + vec3(-3.7, -time * 2.6, 7.3)) - 0.5;
    const vec3  qWarp = q + vec3(w1 * 0.95, w2 * 0.60 - height * 0.55, -w1 * 0.95);
    const float turb  = hearthFbm(qWarp * 1.60);

    // Keep full flame height; carve high-contrast licking tongues along edges & upper body
    // while keeping the lower incandescent core fuller and hotter.
    const float spriteEnv = smoothstep(0.015, 0.46, fuelRaw) * quadMask;
    const float centerX   = abs((uv.x - 0.5) - (w1 * 0.14 * height));
    const float coreX     = clamp(1.0 - centerX * 2.1, 0.0, 1.0);
    const float coreBias  = (1.0 - smoothstep(0.15, 0.88, height)) * (0.45 + 0.55 * coreX);

    // Non-destructive tongue carving: deep fiery gaps at low turb, bright licking tips at high turb.
    const float edgeCarve = smoothstep(mix(0.16, 0.34, height), mix(0.68, 0.84, height), turb);
    const float tongueMod = mix(mix(0.20, 1.55, edgeCarve), mix(0.75, 1.32, turb), spriteEnv * 0.65);

    // Subtle high-frequency flicker tied to world position so adjacent torches dance independently.
    const float flicker   = 0.91 + 0.09 * sin(time * 11.5 + wpos.x * 0.09 + wpos.z * 0.11);

    density = spriteEnv * tongueMod * flicker;
    // Physical temperature: deep crimson-orange licking tips (0.22..0.55) to white-gold core (0.78..1.0).
    temp    = clamp(spriteEnv * 0.58 + coreBias * 0.32 + (turb - 0.38) * 0.52, 0.0, 1.0);
    }

  if(density < 0.004)
    return vec3(0.0);

  // HDR core-to-rim gain separation (built-in equivalent of particles.d "hdr"):
  // Outer and mid tongues (temp < 0.62) take ~15% of night exposure gain so even stacked campfire sprites
  // stay vivid crimson-orange-amber under AgX; only the hottest inner tongues blaze white-gold & bloom.
  const float coreK   = smoothstep(0.58, 0.96, temp);
  const float hdrGain = 1.0 + (nightGain - 1.0) * mix(0.15, 0.82, coreK * coreK);

  vec3 baseCol;
  if(warmTint) {
    baseCol = hearthBlackbody(temp);
    } else {
    // Preserve custom magic/colored flame hue while adding turbulent structure & white-hot core.
    const vec3 linTex   = srgbDecode(srgb);
    const float linPeak = max(linTex.r, max(linTex.g, linTex.b));
    const vec3 normTint = linTex / max(linPeak, 1e-4);
    baseCol = mix(normTint * 0.70, mix(normTint, vec3(1.0), 0.75), coreK);
    }

  // Match engine HDR radiance budget of textureEmmisive() under stacked additive fire particles.
  const float radianceScale = mix(0.95, 2.35, coreK);
  return baseCol * (density * radianceScale * hdrGain);
  }

// Computes optical-flow-advected, 3D-turbulence-warped flipbook cell UVs for remastered particles.d
// fire atlases (OWN_CAMP_FLAME, OWN_TORCH_FLAME, OWN_BRAZIER_*, OWN_HEARTH_*, OWN_LAMP_CANDLE).
// Strictly clamps inside each cell [0.012..0.988] so neighboring atlas frames can never bleed in.
void evalFlipbookFlameUv(vec2 uv0, vec2 uv1, float blend, uint packedStyle, vec3 wpos,
                         out vec2 outUv0, out vec2 outUv1) {
  const vec2 grid = vec2(float((packedStyle >> 8u) & 0xFFu), float((packedStyle >> 16u) & 0xFFu));
  if(grid.x < 1.0 || grid.y < 1.0) {
    outUv0 = uv0;
    outUv1 = uv1;
    return;
    }

  const vec2  cell   = 1.0 / grid;
  const vec2  cell0  = floor(uv0 * grid) * cell;
  const vec2  cell1  = floor(uv1 * grid) * cell;
  const vec2  local  = fract(uv0 * grid);
  // In pfx.vert V=1 is the base of the flame and V=0 is the rising tip.
  const float height = clamp(1.0 - local.y, 0.0, 1.0);

  // Taper warp to 0 at cell borders & at the anchored flame base so wick/logs stay rock-solid.
  const vec2  border   = min(local, 1.0 - local);
  const float edgeSafe = smoothstep(0.012, 0.14, min(border.x, border.y));
  const float heightW  = smoothstep(0.06, 0.88, height);

  // Coherent 3D world-space rising convection breaks up identical 64-frame loops across
  // stacked campfire layers and neighboring wall torches.
  const float time   = float(scene.tickCount32 % 600000u) * 0.001;
  const vec2  windXz = (scene.worldWind.w > 0.5) ? scene.worldWind.xy * (height * height * 10.0) : vec2(0.0);
  const vec3  q      = vec3((wpos.x - windXz.x) * 0.058,
                            wpos.y * 0.040 - time * 5.2,
                            (wpos.z - windXz.y) * 0.058);
  const float wx     = (hearthNoise3(q + vec3(2.7, 0.0, 5.1)) - 0.5) +
                       0.52 * (hearthNoise3(q * 2.25 + vec3(-4.3, -time * 2.4, 8.2)) - 0.5);
  const float wy     = (hearthNoise3(q * 1.45 + vec3(9.1, -time * 1.8, 1.7)) - 0.5);

  const vec2  warp    = vec2(wx * 0.096, wy * 0.056) * (heightW * edgeSafe);
  // Optical-flow-like rising advection between consecutive flipbook frames eliminates cross-fade ghosting.
  const float advectY = 0.052 * (0.35 + 0.65 * height) * edgeSafe;

  vec2 l0 = clamp(local + warp + vec2(0.0,  blend         * advectY), vec2(0.015), vec2(0.985));
  vec2 l1 = clamp(local + warp - vec2(0.0, (1.0 - blend)  * advectY), vec2(0.015), vec2(0.985));

  outUv0 = cell0 + l0 * cell;
  outUv1 = cell1 + l1 * cell;
  }

// Sculpted 3D turbulent filament detail & physical blackbody thermal contrast for remastered
// particles.d fire flipbooks. Runs on pre-gain textureEmmisive() radiance (exposure-independent)
// right BEFORE particles.d "hdr" edge-vs-core gain separation so carved valleys stay deep glowing
// crimson-orange while blazing inner ridges leap cleanly into incandescent white-gold.
vec3 evalFlipbookFlameDetail(vec3 linearEmissive, vec2 uv0, uint packedStyle, vec3 wpos) {
  const float peak = max(linearEmissive.r, max(linearEmissive.g, linearEmissive.b));
  if(peak < 0.008)
    return vec3(0.0);

  const vec2  grid   = vec2(float((packedStyle >> 8u) & 0xFFu), float((packedStyle >> 16u) & 0xFFu));
  const vec2  local  = (grid.x >= 1.0 && grid.y >= 1.0) ? fract(uv0 * grid) : uv0;
  const float height = clamp(1.0 - local.y, 0.0, 1.0);

  // Domain-warped high-frequency rising 3D turbulence + sprite-local phase so stacked campfire
  // layers & close-up wall torches carve crisp independent fiery tendrils.
  const float time = float(scene.tickCount32 % 600000u) * 0.001;
  vec3        qHi  = vec3(wpos.x * 0.115, wpos.y * 0.072 - time * 6.8, wpos.z * 0.115);
  qHi.xz          += (local - vec2(0.5)) * 1.45;
  const float w1   = hearthNoise3(qHi * 1.10 + vec3(3.7, -time * 2.1, 6.1)) - 0.5;
  const float turb = hearthFbm(qHi * 1.45 + vec3(w1 * 0.85, -height * 0.45, -w1 * 0.85));

  // Carve crisp dark-orange convection pockets & lift hot licking tongues in the upper 85% of the flame,
  // keeping the anchored wick/log base full and steady.
  const float detailW  = smoothstep(0.06, 0.74, height);
  const float ridge    = smoothstep(0.22, 0.78, turb);
  const float carve    = mix(1.0, mix(0.36, 1.46, ridge), detailW);
  // Tighten faint muddy fringe halo so outer silhouette edges read crisp against dark walls.
  const float edgeTrim = smoothstep(0.015, 0.16, peak);
  const float modPeak  = peak * carve * edgeTrim;

  // Preserve custom non-fire magic tints; grade warm wood/pitch flames onto a rich blackbody ramp
  // so mid-tongues burn molten orange-crimson instead of washing out to flat pastel yellow.
  const bool warmHue = (linearEmissive.r >= linearEmissive.b * 1.15) &&
                       (linearEmissive.r >= linearEmissive.g * 0.85);
  if(!warmHue)
    return linearEmissive * (carve * edgeTrim);

  // Perceptual log mapping of textureEmmisive() [0..10] into physical flame temperature [0..1].
  const float temp     = clamp(log2(1.0 + modPeak * 0.95) * 0.30, 0.0, 1.0);
  const vec3  bb       = hearthBlackbody(temp);
  const float bbPeak   = max(bb.r, max(bb.g, bb.b));
  const vec3  bbNorm   = bb / max(bbPeak, 1e-4);
  const vec3  srcNorm  = linearEmissive / max(peak, 1e-4);

  // Blend authored flame palette with physical blackbody chromaticity (stronger in mid/rim tongues
  // where additive stacking otherwise desaturates into cream-yellow).
  const float gradeW   = mix(0.62, 0.35, smoothstep(0.72, 0.98, temp));
  const vec3  graded   = mix(srcNorm, bbNorm, gradeW);
  return graded * modPeak;
  }
#endif

#if defined(GBUFFER) && defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)
// Evaluates automatic breathing charcoal/ember mask [0..1] for vanilla Gothic hearth, brazier,
// stove, and lava meshes without a manual materials.json emissive ORM texture.
float hearthEmberAutoMask(uint style, vec2 uv, vec3 albedo, vec3 wpos) {
  const vec2 u = fract(uv);
  const float r = albedo.r;
  const float g = albedo.g;
  const float b = albedo.b;

  // Fine world-space glowing ember crack network (8-18 cm charcoal chunks with creeping heat veins).
  const float time = float(scene.tickCount32 % 600000u) * 0.001;
  const float veinNoise = hearthFbm(wpos * 0.16 + vec3(time * 0.04, 0.0, -time * 0.03));
  const float cracks    = smoothstep(0.34, 0.78, veinNoise);

  if(style == HearthEmberFireplace) {
    // MOSTFIREPLACE02 & MOWOFIREPLACE01: charcoal bed strictly in bottom-right UV quadrant [0.50..1.00]x[0.49..1.00].
    const float region = smoothstep(0.49, 0.54, u.x) * smoothstep(0.48, 0.53, u.y);
    if(region < 0.01)
      return 0.0;
    // Warm orange-red coal cracks on dark charcoal (excludes grey stone mortar and wood beams).
    const float warm    = smoothstep(0.14, 0.44, r) * smoothstep(1.18, 1.75, r / max(g, 0.02)) *
                          smoothstep(1.55, 2.60, r / max(b, 0.02));
    // Also let dark crevices deep inside the coal bed smolder faintly with procedural cracks.
    const float darkBed = (1.0 - smoothstep(0.18, 0.36, max(r, max(g, b)))) * smoothstep(0.56, 0.84, veinNoise);
    return region * clamp(warm * (0.65 + 0.55 * cracks) + darkBed * 0.38, 0.0, 1.0);
    }

  if(style == HearthEmberBrazier) {
    // MOMEBRAZIER: red-hot ember plate strictly in [0.00..0.28]x[0.54..0.78] (excludes rusty iron bands at u > 0.28).
    const float region = (1.0 - smoothstep(0.24, 0.29, u.x)) *
                         smoothstep(0.53, 0.58, u.y) * (1.0 - smoothstep(0.74, 0.79, u.y));
    if(region < 0.01)
      return 0.0;
    const float warm = smoothstep(0.18, 0.48, r) * smoothstep(1.20, 1.80, r / max(g, 0.02)) *
                       smoothstep(1.50, 2.40, r / max(b, 0.02));
    return region * clamp(warm * (0.62 + 0.55 * cracks), 0.0, 1.0);
    }

  if(style == HearthEmberStoveGrate) {
    // OBJ_CITY_STOVE_01: burning coals/fire inside circular cast-iron grate; keep dark rusty iron bars crisp black.
    const float radial = 1.0 - smoothstep(0.29, 0.35, length(u - vec2(0.5)));
    if(radial < 0.01)
      return 0.0;
    const float bright = smoothstep(0.36, 0.72, r * 0.65 + g * 0.55);
    const float warm   = smoothstep(1.90, 3.20, r / max(b, 0.02));
    return radial * clamp(bright * warm * (0.72 + 0.40 * cracks), 0.0, 1.0);
    }

  if(style == HearthEmberStoveDoor) {
    // OBJ_CITY_STOVE_02: glowing orange diamond ember vents inside oval stove door [0.63..0.88]x[0.27..0.73].
    const float region = smoothstep(0.62, 0.66, u.x) * (1.0 - smoothstep(0.85, 0.89, u.x)) *
                         smoothstep(0.26, 0.31, u.y) * (1.0 - smoothstep(0.69, 0.74, u.y));
    if(region < 0.01)
      return 0.0;
    const float warm = smoothstep(0.34, 0.62, r) * smoothstep(1.30, 2.00, r / max(g, 0.02)) *
                       smoothstep(2.10, 3.40, r / max(b, 0.02));
    return region * clamp(warm * (0.75 + 0.35 * cracks), 0.0, 1.0);
    }

  if(style == HearthEmberLava) {
    // TPL_LAVA*: bright molten orange-yellow veins blaze while darker cooling basalt crust stays dim.
    const float heat = smoothstep(0.22, 0.82, r * 0.60 + g * 0.45) * smoothstep(1.35, 2.40, r / max(b, 0.02));
    return clamp(heat * (0.70 + 0.40 * cracks), 0.0, 1.0);
    }

  return 0.0;
  }
#endif

#endif
