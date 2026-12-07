#ifndef ENV_FIELD_GLSL
#define ENV_FIELD_GLSL

// Stage 3 of docs/physics-fx-architecture.md: unified GPU clipmap sampler (128x128 RGBA8) and
// procedural surface/water elemental response (fire char, glowing ember veins, crystalline frost & glacial ice crust).
// Channels of envFieldMap: R = fireHeat [0..1], G = burn [0..1], B = frost [0..1], A = updraft [0..1].
// Sin-free hashes ensure identical visuals on Vulkan (RTX) and Apple Metal (M1 Pro).

vec4 sampleEnvFieldLod(sampler2D envTex, vec4 envParams, vec2 worldXZ) {
  if(envParams.w <= 0.0)
    return vec4(0.0);
  const vec2 uv = (worldXZ - envParams.xy) * envParams.z;
  if(uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0)
    return vec4(0.0);
  const vec2  edge = min(uv, vec2(1.0) - uv);
  const float fade = smoothstep(0.0, 0.04, min(edge.x, edge.y));
  return textureLod(envTex, uv, 0.0) * fade;
  }

vec2 envHash2(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
  }

float envHash1(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
  }

float envNoise(vec2 p) {
  const vec2 i = floor(p);
  const vec2 f = fract(p);
  const vec2 u = f * f * (3.0 - 2.0 * f);
  const float a = envHash1(i + vec2(0.0, 0.0));
  const float b = envHash1(i + vec2(1.0, 0.0));
  const float c = envHash1(i + vec2(0.0, 1.0));
  const float d = envHash1(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
  }

float envFbm(vec2 p) {
  float v = 0.0;
  float a = 0.54;
  mat2  r = mat2(0.80, -0.60, 0.60, 0.80);
  for(int i = 0; i < 3; ++i) {
    v += a * envNoise(p);
    p  = r * p * 2.03 + vec2(11.3, 27.9);
    a *= 0.5;
    }
  return v;
  }

// Returns x = closest Voronoi distance, y = edge distance (for ice fractures & ember cracks)
vec2 envVoronoiCrack(vec2 p) {
  const vec2 n = floor(p);
  const vec2 f = fract(p);
  float d1 = 8.0;
  float d2 = 8.0;
  for(int j = -1; j <= 1; ++j) {
    for(int i = -1; i <= 1; ++i) {
      const vec2  g = vec2(float(i), float(j));
      const vec2  o = envHash2(n + g);
      const vec2  r = g + o - f;
      const float d = dot(r, r);
      if(d < d1) {
        d2 = d1;
        d1 = d;
        } else if(d < d2) {
        d2 = d;
        }
      }
    }
  return vec2(sqrt(d1), sqrt(d2) - sqrt(d1));
  }

#if defined(COMMON_GLSL)
// Unified deferred G-buffer response for scorch, glowing ember cracks and glossy frost/ice crust
// (runs inside wet_surface.frag — zero extra fullscreen pass or G-buffer copy).
void applyEnvSurface(vec3 worldP, vec3 geomN, vec3 shadeN, float timeSec, vec4 env, float combWet,
                     inout vec4 outDiffuse, inout uint outNormal, inout vec4 outOrm) {
  const float heat  = env.r;
  const float burn  = env.g;
  const float frost = env.b;
  if(heat <= 0.004 && burn <= 0.004 && frost <= 0.004)
    return;
  if(isGBufSkin(outDiffuse.a) || isGBufHair(outDiffuse.a) || isGBufEye(outDiffuse.a) || isGBufCloth(outDiffuse.a))
    return;

  // Ground/slope mask prevents 2D XZ clipmap stretching up sheer vertical cliffs or standing NPC torsos.
  const float upM = smoothstep(0.32, 0.72, geomN.y);
  if(upM <= 0.004)
    return;

  const float fbmLo = envFbm(worldP.xz * 0.009);
  const float fbmHi = envFbm(worldP.xz * 0.034 + vec2(fbmLo * 1.4, -fbmLo * 1.1));
  const float fbm   = fbmLo * 0.60 + fbmHi * 0.40;
  const vec2  vor   = envVoronoiCrack(worldP.xz * 0.026 + vec2(fbmLo * 1.35, -fbmHi * 0.95));

  // 1. Scorch / soot char + active glowing ember cracks (feeds engine emissiveMeshGlow automatically!)
  if(burn > 0.01 || heat > 0.01) {
    const float charMask = smoothstep(0.08, 0.70, burn * upM * (0.72 + 0.58 * fbm));
    const vec3  charCol  = mix(vec3(0.025, 0.021, 0.019), vec3(0.070, 0.062, 0.055), fbmHi);
    outDiffuse.rgb       = mix(outDiffuse.rgb, charCol, charMask * 0.88);
    outOrm.g             = mix(outOrm.g, 0.94, charMask * 0.85);
    outOrm.a             = max(outOrm.a, charMask > 0.05 ? 1.0 : outOrm.a);

    if(heat > 0.08) {
      const float pulse = 0.82 + 0.18 * sin(timeSec * 4.5 + fbmLo * 14.0);
      const float crack = (1.0 - smoothstep(0.005, 0.038, vor.y)) * smoothstep(0.26, 0.76, fbmHi);
      const float coals = smoothstep(0.65, 0.88, fbmHi) * smoothstep(0.45, 0.90, heat) * 0.45;
      const float glowM = clamp(heat * (crack * 1.15 + coals) * upM * pulse, 0.0, 0.88);
      if(glowM > 0.06) {
        outDiffuse.rgb = mix(outDiffuse.rgb, emberColour(glowM), glowM * 0.85);
        int hint = int(outDiffuse.a * 255.0 + 0.5);
        if(!isGBufGrass(outDiffuse.a)) {
          hint &= ~(GBufWindowBit | GBufCrownBit);
          outDiffuse.a = float(hint) / 255.0;
          }
        outOrm.a = clamp(1.0 - EmissiveOrmCode * glowM * 0.48, 0.70, 0.995);
        }
      }
    }

  // 2. Crystalline frost & glossy ice crust (wet surfaces form thicker mirror-like ice!)
  if(frost > 0.01) {
    const float wetBoost  = 1.0 + 0.45 * combWet;
    const float rimeRaw   = frost * wetBoost * upM * (0.62 + 0.60 * fbm);
    const float rimeMask  = smoothstep(0.10, 0.68, rimeRaw);
    const float thinCrack = (1.0 - smoothstep(0.0, 0.028, vor.y)) * smoothstep(0.35, 0.80, fbmLo);
    const vec3  rimeCol   = mix(vec3(0.68, 0.80, 0.92), vec3(0.91, 0.96, 1.0),
                                clamp(fbmHi * 0.58 + thinCrack * 0.45, 0.0, 1.0));

    outDiffuse.rgb = mix(outDiffuse.rgb, rimeCol, rimeMask * 0.78);
    const float iceRough = mix(0.34, 0.12, smoothstep(0.32, 0.85, rimeMask));
    outOrm.g       = mix(outOrm.g, iceRough, rimeMask * 0.90);
    outOrm.b       = mix(outOrm.b, 0.0, rimeMask * 0.80);
    outOrm.a       = max(outOrm.a, rimeMask > 0.04 ? 1.0 : outOrm.a);

    if(rimeMask > 0.25) {
      const vec3 flatN = normalize(mix(shadeN, geomN, rimeMask * 0.55));
      outNormal = encodeNormal(flatN);
      }
    }
  }

// Glacial translucent cracked ice crust over water surfaces (called in mainWater when scene.envField.w > 0).
void applyWaterIceCrust(vec3 waterPos, vec3 sunDir, vec3 sunColor, vec3 ambient, float exposure,
                        float shadow, float frost,
                        inout vec3 waveN, inout vec3 outRgb, inout float reflMask) {
  if(frost <= 0.04)
    return;
  const float fbmLo    = envFbm(waterPos.xz * 0.008);
  const float fbmHi    = envFbm(waterPos.xz * 0.030 + vec2(fbmLo * 1.4, -fbmLo * 1.2));
  const float fbm      = fbmLo * 0.60 + fbmHi * 0.40;
  const vec2  vorLarge = envVoronoiCrack(waterPos.xz * 0.0085 + vec2(fbmLo * 1.15, -fbmHi * 0.75));
  const vec2  vorFine  = envVoronoiCrack(waterPos.xz * 0.024  - vec2(fbmHi * 0.90,  fbmLo * 0.85));
  const float iceMask  = smoothstep(0.08, 0.56, frost * (0.72 + 0.52 * fbm));
  if(iceMask <= 0.005)
    return;

  // Dampen Gerstner waves cleanly into a flat frozen ice sheet
  const float sgn = waveN.y < 0.0 ? -1.0 : 1.0;
  waveN = normalize(mix(waveN, vec3(0.0, sgn, 0.0), iceMask * 0.92));

  // Irregular multi-scale glacial fractures + drifted frost patches over deep translucent ice
  const float crackMain = (1.0 - smoothstep(0.0, 0.032, vorLarge.y)) * smoothstep(0.22, 0.75, fbmLo);
  const float crackFine = (1.0 - smoothstep(0.0, 0.022, vorFine.y))  * smoothstep(0.45, 0.85, fbmHi) * 0.55;
  const float crack     = clamp(crackMain + crackFine, 0.0, 1.0);
  const float snow      = smoothstep(0.48, 0.86, fbm) * iceMask;
  const vec3  iceAlbedo = mix(vec3(0.42, 0.64, 0.80), vec3(0.90, 0.96, 1.0), clamp(crack * 0.88 + snow * 0.58, 0.0, 1.0));

  const vec3  nUp    = vec3(0.0, 1.0, 0.0);
  const vec3  sunL   = sunColor * max(dot(sunDir, nUp), 0.0) * shadow * Fd_Lambert;
  const vec3  ambL   = ambient + NightAmbient * Fd_Lambert;
  const vec3  litIce = iceAlbedo * (sunL + 1.65 * ambL) * exposure;

  outRgb   = mix(outRgb, litIce, iceMask * 0.84);
  reflMask = mix(reflMask, mix(0.48, 0.08, clamp(crack + snow * 0.65, 0.0, 1.0)), iceMask);
  }
#endif

#endif
