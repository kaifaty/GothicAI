#ifndef AQUATIC_FLORA_GLSL
#define AQUATIC_FLORA_GLSL

// Modern aquatic & lakeside flora upgrade (reports/render-features/2026-12-04-grass-auto-v2/README.md):
// Upgrades legacy 2002 pond duckweed (NW_MISC_DUCKWEED_01), water lily pads (NW_MISC_SEEROSE_01),
// water lily blossoms (NW_MISC_SEEROSE_BLUETE_*), and shoreline water reeds (NW_MISC_GRASS_SPITZEN_01,
// OW_LOB_BUSH_REED_V1_*, OW_LOB_BUSH_WATER_V1_*) with water-wave buoyancy, waterfall plunge agitation,
// hero wading parting, crisp procedural micro-detail/venation, anti-halo alpha refinement, wet PBR
// roughness and backlit translucency — with 0 B binary assets in git.

const uint AquaticNone       = 0u;
const uint AquaticDuckweed   = 1u;
const uint AquaticLilyPad    = 2u;
const uint AquaticLilyFlower = 3u;
const uint AquaticWaterReed  = 4u;
const uint AquaticWaterGrass = 5u; // grass of the bed in the world mesh: only bends with the stream

uint aquaticFloraClass(uint extraFlags) {
  return (extraFlags & BK2_AQUATIC_MASK) >> BK2_AQUATIC_SHIFT;
  }

// The solver's water moves the plants in the opaque passes and in their shadows. The forward passes have other maps in
// these slots.
#if !defined(GL_FRAGMENT_SHADER) && (MESH_TYPE==T_OBJ || MESH_TYPE==T_LANDSCAPE) && !defined(FORWARD) && !defined(WATER) && !defined(TREE_BOUGH_CARDS)
#define AQUATIC_WATER 1
#include "water/water_surface.glsl"
#include "water/gerstner_wave.glsl"
layout(binding = L_PlantSurface) uniform sampler2D plantSurfaceMap;
layout(binding = L_PlantFlow)    uniform sampler2D plantFlowMap;

struct PlantWater {
  float level;    // cm, over the map's water, on which the plants were set; that of the bed where the water is gone
  float surface;  // cm
  float wave;     // cm, amplitude
  float depth;    // cm
  vec2  velocity; // m/s
  };

// false where the solver has no window or the map no water: there the plants stay as they were set.
bool plantWater(vec2 xz, out PlantWater w) {
  w = PlantWater(0.0, 0.0, 0.0, 0.0, vec2(0.0));
  const vec2 p = xz - scene.waterSurface.xy;
  if(scene.waterSurface.w<=0.0 || min(p.x,p.y)<0.0 || max(p.x,p.y)>scene.waterSurface.z)
    return false;
  const vec2  at    = xz/SurfaceCellCm - 0.5;
  const ivec2 first = ivec2(floor(at));
  const vec2  f     = fract(at);
  float sum = 0.0, map = 0.0;
  for(int i=0; i<4; ++i) {
    const ivec2 e = ivec2(i&1, i>>1);
    const ivec2 c = (first+e) & (SurfaceGrid-1);
    vec4  s = texelFetch(plantSurfaceMap, c, 0);
    float level;
    if(keptWater(s, level))
      s = vec4(level+s.z, level, 0.0, -s.w);
    if(s.y<SurfaceWaterY)
      continue;
    const float k = mix(1.0-f.x, f.x, float(e.x))*mix(1.0-f.y, f.y, float(e.y));
    sum        += k;
    map        += k*s.y;
    w.level    += k*(s.w>0.0 ? s.x-s.y : s.w*100.0);
    w.wave     += k*(s.w>0.0 ? s.z : 0.0);
    w.depth    += k*max(s.w, 0.0)*100.0;
    w.velocity += k*texelFetch(plantFlowMap, c, 0).zw;
    }
  if(sum<=0.0)
    return false;
  w.level    /= sum;
  w.wave     /= sum;
  w.depth    /= sum;
  w.velocity /= sum;
  w.surface   = map/sum + w.level;
  return true;
  }

// Where the water carries a plant from the place it was set. Leaves lie on the drawn surface and pull at their stems,
// stalks stand in the bed: they bend as far as the stream reaches and are straight above it.
vec3 aquaticWaterOffset(uint cls, vec3 pos, float timeSec, out bool known) {
  PlantWater w;
  known = plantWater(pos.xz, w);
  if(!known)
    return vec3(0.0);
  const float speed = length(w.velocity);
  const float phase = dot(pos.xz, vec2(0.011, 0.017)) + timeSec*(1.3 + speed);
  if(cls == AquaticWaterReed || cls == AquaticWaterGrass) {
    const float slope = 0.8*speed*speed/(0.25 + speed*speed)*(1.0 + 0.12*sin(phase))*smoothstep(0.0, 20.0, w.depth);
    if(slope < 1e-3)
      return vec3(0.0);
    const float h    = max(pos.y - (w.surface - w.depth), 0.0);
    const float in0  = min(h, w.depth);
    const float bend = slope*(0.5*in0*in0/max(w.depth, 1.0) + h - in0);
    return vec3(w.velocity/speed*bend, -0.5*slope*bend).xzy;
    }
  vec3 off = vec3(0.0, w.level, 0.0);
  if(w.wave > 0.5) {
    const vec3 swell = wave(vec3(pos.x, w.surface, pos.z), 0.0, waveIterationsLow, waveAmplitude(w.wave)).offset;
    off += cls == AquaticDuckweed ? vec3(0.0, swell.y, 0.0) : swell; // its fronds are drawn by place and must not slide
    }
  if(cls != AquaticDuckweed && speed > 1e-3) {
    const float slack = min(25.0, 0.5*w.depth);
    off.xz += w.velocity/speed*(slack*speed*speed/(speed*speed + 0.09)*(0.85 + 0.15*sin(phase)));
    }
  return off;
  }
#endif

// Smooth water-wave buoyancy + waterfall plunge agitation + hero wading interaction in world space.
// Called for both current pos and prevPos (for exact TAA/TAAU/MotionBlur motion vectors).
// onWater: aquaticWaterOffset has the water's part.
vec3 evalAquaticVertexOffset(uint cls, vec3 worldPos, bool onWater, float timeSec, vec4 bender) {
  if(cls == AquaticNone)
    return vec3(0.0);

  vec3 off = vec3(0.0);
  const vec2 wdir = scene.worldWind.w > 0.5 ? scene.worldWind.xy : vec2(0.8, 0.6);

  if(cls == AquaticDuckweed || cls == AquaticLilyPad || cls == AquaticLilyFlower) {
    // Synchronized water-surface heave across pond surface so floating lily pads & blossoms always ride
    // cleanly ABOVE fine surface duckweed at every wave phase (never dipping below duckweed on troughs).
    const float ph1 = dot(worldPos.xz, vec2(0.021, 0.017)) + timeSec * 1.95;
    const float ph2 = dot(worldPos.xz, vec2(-0.015, 0.026)) + timeSec * 1.45;
    const float ph3 = dot(worldPos.xz, wdir * 0.032) - timeSec * 2.45;
    const float heave = 1.65 * (0.55 * sin(ph1) + 0.30 * sin(ph2) + 0.15 * sin(ph3));
    const float layerBias = (cls == AquaticDuckweed) ? 0.0 : 1.4;
    off.y += layerBias;
    if(!onWater) {
      off.y  += heave;
      off.xz += vec2(cos(ph1), sin(ph2)) * (cls == AquaticDuckweed ? 0.75 : 1.15);
      }

    // Waterfall plunge-pool radial chop: lily pads & duckweed near waterfall impacts bob & ripple harder!
    for(int i = 0; i < 4 && !onWater; ++i) {
      const vec4 pl = scene.waterfallPlunge[i];
      if(pl.w <= 1.0)
        continue;
      const vec2  dp   = worldPos.xz - pl.xz;
      const float dist = length(dp);
      const float maxR = pl.w * 2.8 + 450.0;
      if(dist < maxR && abs(worldPos.y - pl.y) < 260.0) {
        const float k = (1.0 - smoothstep(pl.w * 0.4, maxR, dist)) * scene.waterfallPlungeDir[i].w;
        const float rip = sin(dist * 0.055 - timeSec * 6.8 + ph2);
        off.y  += rip * (2.6 * k);
        off.xz += (dp / max(dist, 1.0)) * (rip * 1.4 * k);
        }
      }

    // Hero wading ripple & gentle lateral parting on floating lily pads / duckweed.
    if(bender.w > 0.0 && abs(worldPos.y - bender.y) < 150.0) {
      const vec2  db = worldPos.xz - bender.xz;
      const float rb = length(db);
      const float R  = bender.w * 1.45;
      if(rb < R) {
        const float k = 1.0 - smoothstep(16.0, R, rb);
        off.xz += (db / max(rb, 1.0)) * (k * 12.0);
        off.y  -= onWater ? 0.0 : k * 2.2;
        }
      }
    } else if(cls == AquaticWaterReed) {
    // Shoreline water reeds: flexible wind sway + interactive wading parting around hero!
    const float ph1 = dot(worldPos.xz, vec2(0.014, 0.019)) + timeSec * 1.85;
    const float ph2 = dot(worldPos.xz, vec2(-0.023, 0.011)) + timeSec * 2.95;
    const float windAmp = scene.foliageWind.w > 0.0 ? (4.5 + 7.5 * scene.foliageWind.z) : 5.0;
    // Stronger sway near flexible tips (approximated via slight vertical variation + normal slope).
    const float tipMask = clamp(0.45 + 0.55 * abs(sin(worldPos.y * 0.028)), 0.25, 1.0);
    off.xz += (wdir * (0.65 * sin(ph1) + 0.35 * sin(ph2)) + vec2(-wdir.y, wdir.x) * (0.28 * cos(ph2))) * (windAmp * tipMask);

    if(bender.w > 0.0 && abs(worldPos.y - bender.y) < 160.0) {
      const vec2  db = worldPos.xz - bender.xz;
      const float rb = length(db);
      const float R  = bender.w * 1.35;
      if(rb < R) {
        const float k = 1.0 - smoothstep(14.0, R, rb);
        off.xz += (db / max(rb, 1.0)) * (k * 36.0 * tipMask);
        off.y  -= k * 7.0 * tipMask;
        }
      }
    }

  return off;
  }

#if defined(GBUFFER)
// Fast 2D hash for crisp procedural aquatic micro-fronds & leaf venation.
vec2 aqHash2(vec2 p) {
  p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
  return fract(sin(p) * 43758.5453);
  }

// Layered oval duckweed micro-frond field (worldPos.xz in cm, cellScaleCm ~ 1.4..2.2 cm).
// Returns: x = frond height/dome [0..1], y = leaf shade seed [0..1], z = coverage [0..1], w = unused.
vec4 aqDuckweedFronds(vec2 xz, float cellCm) {
  const vec2 p = xz / cellCm;
  const vec2 ip = floor(p);
  const vec2 fp = fract(p);

  float bestH    = 0.0;
  float bestSeed = 0.5;
  vec2  bestGrad = vec2(0.0);

  for(int j = -1; j <= 1; ++j) {
    for(int i = -1; i <= 1; ++i) {
      const vec2 nb   = vec2(float(i), float(j));
      const vec2 rnd  = aqHash2(ip + nb);
      const vec2 rnd2 = aqHash2(ip + nb + vec2(37.2, 91.7));
      const vec2 ctr  = nb + 0.18 + 0.64 * rnd;
      const vec2 d    = fp - ctr;
      // Rotate into local oval Lemna leaf frame.
      const float ang = rnd2.x * 6.2831853;
      const float cs  = cos(ang), sn = sin(ang);
      const vec2  ld  = vec2(cs * d.x + sn * d.y, (-sn * d.x + cs * d.y) * 1.38);
      const float rad = 0.34 + 0.22 * rnd2.y;
      const float r2  = dot(ld, ld) / (rad * rad);
      if(r2 < 1.0) {
        const float dome = sqrt(max(1.0 - r2, 0.0));
        if(dome > bestH) {
          bestH    = dome;
          bestSeed = rnd.x;
          bestGrad = d / max(rad, 0.1);
          }
        }
      }
    }
  return vec4(bestH, bestSeed, bestGrad.x, bestGrad.y);
  }

// Refine alpha before ATEST discard (keeps GBUFFER and HISTORY_DEPTH 100% matched!).
float refineAquaticAlpha(uint cls, vec3 worldPos, vec2 uv, vec4 texel, float origAlpha) {
  if(cls == AquaticDuckweed) {
    // Turn blocky low-res 2002 cutout mats into organic drifting duckweed islands + crisp 6-9 mm Lemna micro-fronds!
    const float dCam = distance(worldPos, scene.camPos);
    const float lod  = 1.0 - smoothstep(1100.0, 2800.0, dCam);
    // Macro organic drift channels (35..90 cm) so mid-distance mats read as lush natural pond drift, not flat carpet.
    const float w1   = sin(worldPos.x * 0.029 + sin(worldPos.z * 0.023) * 1.9);
    const float w2   = cos(worldPos.z * 0.041 - sin(worldPos.x * 0.034) * 1.5);
    const float driftMask = smoothstep(-0.62, 0.38, 0.6 * w1 + 0.4 * w2 + (origAlpha - 0.52) * 1.35);
    float refined = origAlpha * mix(0.55, 1.15, driftMask);
    if(lod > 0.01) {
      const vec4 f1 = aqDuckweedFronds(worldPos.xz, 2.2);
      const vec4 f2 = aqDuckweedFronds(worldPos.xz + vec2(4.7, 3.1), 1.45);
      const float frondCov = max(f1.x, f2.x * 0.92);
      // Keep dense interior solidly covered by micro-leaves; break up sparse edges into individual drifting leaflets.
      const float nearCut = smoothstep(0.08, 0.48, refined) * smoothstep(0.08, 0.34, frondCov + refined * 0.32);
      refined = mix(refined, nearCut, lod);
      }
    return clamp(refined, 0.0, 1.0);
    }
  if(cls == AquaticLilyPad) {
    // Strip ugly 1-bit dark muddy fringe around low-res 2002 lily pads with subtle organic rim detail.
    const float lum = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
    const vec2  h   = aqHash2(floor(worldPos.xz * 0.5));
    const float rim = 0.04 * sin(worldPos.x * 0.25 + worldPos.z * 0.21 + h.x * 6.28);
    // Slightly tighten alpha where low-res edge texels darkened into muddy black borders.
    const float darkBorder = 1.0 - smoothstep(0.02, 0.09, lum);
    return clamp(origAlpha - darkBorder * 0.22 + rim * (1.0 - origAlpha), 0.0, 1.0);
    }
  if(cls == AquaticLilyFlower) {
    // Clean dark edge halo on white/pink water-lily petals.
    const float lum = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
    const float darkHalo = 1.0 - smoothstep(0.04, 0.14, lum);
    return clamp(origAlpha - darkHalo * 0.20, 0.0, 1.0);
    }
  return origAlpha;
  }

// Upgrade aquatic flora shading in mainGBuffer: crisp procedural micro-detail, wet waxy PBR & backlit SSS.
void applyAquaticFloraPbr(uint cls, vec3 worldPos, vec3 geomNormal, vec2 uv,
                          inout vec4 outDiffuse, inout uint outNormal, inout vec4 outOrm) {
  if(cls == AquaticNone)
    return;

  const float dCam  = distance(worldPos, scene.camPos);
  const float nearK = 1.0 - smoothstep(1800.0, 4800.0, dCam);
  const vec3  n0    = normalize(geomNormal);

  if(cls == AquaticDuckweed) {
    // Multi-scale crisp Lemna minor micro-frond carpet up close + lush organic moss-emerald drift clusters at mid range.
    const float detailK = 1.0 - smoothstep(700.0, 1900.0, dCam);
    const vec4 f1 = aqDuckweedFronds(worldPos.xz, 2.2);
    const vec4 f2 = aqDuckweedFronds(worldPos.xz + vec2(4.7, 3.1), 1.45);
    const bool use1  = f1.x >= f2.x * 0.92;
    const float dome = use1 ? f1.x : f2.x;
    const float seed = use1 ? f1.y : f2.y;
    const vec2  grad = use1 ? f1.zw : f2.zw;

    // Rich natural Gothic pond duckweed palette: deep emerald-olive water crevices + vibrant sunlit moss micro-leaves.
    const float macroPatch = 0.5 + 0.5 * sin(worldPos.x * 0.022 + sin(worldPos.z * 0.019) * 2.3);
    const float finePatch  = 0.5 + 0.5 * cos(worldPos.z * 0.055 + sin(worldPos.x * 0.048) * 1.7);
    const vec3  leafDeep   = vec3(0.062, 0.140, 0.028);
    const vec3  leafFresh  = vec3(0.168, 0.278, 0.052);
    const vec3  leafWarm   = vec3(0.245, 0.312, 0.072);
    // Blend micro-dome detail smoothly into macro drift richness at >10m so mid-distance mats stay lush green, never grey!
    const float effDome    = mix(0.55 + 0.30 * finePatch, dome, detailK);
    const float effSeed    = mix(finePatch, seed, detailK);
    vec3 leafCol = mix(leafDeep, mix(leafFresh, leafWarm, macroPatch * 0.55 + effSeed * 0.45), smoothstep(0.05, 0.78, effDome));
    const vec3  gapCol     = vec3(0.022, 0.055, 0.024);
    const vec3  procCol    = mix(gapCol, leafCol, smoothstep(0.08, 0.40, effDome));

    // Preserve macro brightness variation from artist texture while keeping rich natural moss-emerald saturation.
    const float origLum = clamp(dot(outDiffuse.rgb, vec3(0.30, 0.59, 0.11)) * 2.1, 0.55, 1.35);
    outDiffuse.rgb = mix(outDiffuse.rgb * vec3(0.76, 0.92, 0.54), procCol * mix(0.88, origLum, 0.32), 0.75 * detailK + 0.58);

    // Per-frond convex micro-dome normal catches sparkling sun glints up close without aliasing at distance.
    const vec3 nPert = normalize(n0 + vec3(grad.x, 0.0, grad.y) * (0.40 * detailK));
    outNormal = encodeNormal(nPert);

    // Matte-velvet leafy tops (0.48..0.60 -> stays lush green instead of reflecting grey sky) + wet crevices (0.24).
    outOrm.r = mix(0.62, 1.0, smoothstep(0.06, 0.55, effDome));
    outOrm.g = mix(0.24, 0.56, smoothstep(0.12, 0.52, effDome));
    outOrm.b = 0.36 * smoothstep(0.15, 0.75, effDome);
    outOrm.a = 1.0;
    outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
    return;
    }

  if(cls == AquaticLilyPad) {
    // Crisp botanical radial leaf venation + waxy hydrophobic cuticle + micro water droplets!
    const vec2  cUV   = fract(uv) - 0.5;
    const float rPad  = length(cUV) * 2.0;
    const float ang   = atan(cUV.y, cUV.x);
    // Primary radial veins + subtle secondary forks.
    const float v1    = pow(0.5 + 0.5 * cos(ang * 14.0 + rPad * 1.8), 6.0);
    const float v2    = pow(0.5 + 0.5 * cos(ang * 28.0 - rPad * 4.5), 8.0) * smoothstep(0.25, 0.85, rPad);
    const float veins = clamp(v1 * 0.75 + v2 * 0.45, 0.0, 1.0) * smoothstep(0.04, 0.22, rPad);

    // Tiny glistening water droplets resting on the waxy pad surface.
    const vec4  drops = aqDuckweedFronds(worldPos.xz * 1.15, 3.8);
    const float bead  = smoothstep(0.58, 0.88, drops.x) * step(0.62, drops.y) * nearK;

    // Enrich muddy 2002 lily-pad color into deep glossy jade/olive with subtle bronze-crimson rim tint.
    const vec3  orig      = outDiffuse.rgb;
    const float origLum   = dot(orig, vec3(0.30, 0.59, 0.11));
    const float rimTint   = smoothstep(0.68, 0.98, rPad);
    const vec3  jadeBase  = mix(vec3(0.055, 0.125, 0.045), vec3(0.135, 0.215, 0.062), clamp(origLum * 2.4, 0.0, 1.0));
    const vec3  bronzeRim = vec3(0.16, 0.095, 0.055);
    vec3 col = mix(orig, mix(jadeBase, bronzeRim, rimTint * 0.38), 0.62);
    col *= mix(0.92, 1.16, veins * nearK); // lighter raised veins
    outDiffuse.rgb = col;

    // Upturned pad rim + radial vein relief + water bead micro-dome normal.
    const vec2  radDir = rPad > 0.01 ? (cUV / max(rPad * 0.5, 0.01)) : vec2(0.0);
    const vec2  tanDir = vec2(-radDir.y, radDir.x);
    const float veinSlope = sin(ang * 14.0 + rPad * 1.8) * 0.16 * nearK;
    const vec3  nPad = normalize(n0 +
                                 vec3(tanDir.x, 0.0, tanDir.y) * veinSlope -
                                 vec3(radDir.x, 0.0, radDir.y) * (rimTint * 0.22 * nearK) +
                                 vec3(drops.z, 0.0, drops.w) * (bead * 0.45));
    outNormal = encodeNormal(nPad);

    // Waxy wet leaf cuticle (roughness 0.16..0.28 -> crisp sunlight specular & RT SurfaceRefl!) + backlit SSS.
    outOrm.r = mix(0.84, 1.0, smoothstep(0.0, 0.35, rPad));
    outOrm.g = mix(mix(0.27, 0.18, veins * 0.5 + rimTint * 0.5), 0.05, bead);
    outOrm.b = 0.46; // luminous backlit green leaf translucency
    outOrm.a = 1.0;
    outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
    return;
    }

  if(cls == AquaticLilyFlower) {
    // Delicate waxy water-lily petals: silky longitudinal veins, luminous backlit SSS & clean crisp color.
    const float ridge = sin(uv.x * 46.0 + uv.y * 6.0);
    const vec3  nFl   = normalize(n0 + vec3(ridge * 0.14 * nearK, 0.0, cos(uv.y * 34.0) * 0.08 * nearK));
    outNormal = encodeNormal(nFl);

    // Lift dull 2002 grey-ish white/pink petals slightly while preserving white vs pink identity.
    const vec3 orig = outDiffuse.rgb;
    const float maxC = max(orig.r, max(orig.g, orig.b));
    const float sat  = (maxC - min(orig.r, min(orig.g, orig.b))) / max(maxC, 0.01);
    vec3 col = orig * mix(1.12, 1.24, smoothstep(0.15, 0.75, maxC));
    // Subtle warm golden glow near blossom heart (low UV / inner base).
    const float coreHint = (1.0 - smoothstep(0.0, 0.42, length(fract(uv) - 0.5) * 2.0)) * (1.0 - sat * 0.5);
    col = mix(col, vec3(0.88, 0.72, 0.22), coreHint * 0.28);
    outDiffuse.rgb = min(col, vec3(0.96));

    outOrm.r = 0.95;
    outOrm.g = mix(0.38, 0.26, 0.5 + 0.5 * ridge);
    outOrm.b = 0.68; // strong glowing backlit translucency on lotus petals
    outOrm.a = 1.0;
    outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
    return;
    }

  if(cls == AquaticWaterReed) {
    // Shoreline reeds & water-grass: longitudinal fibrous ribs, wet waterline base, sunlit olive-straw tips & SSS.
    const float rib    = sin(uv.x * 64.0 + worldPos.x * 0.35);
    const float heightF = clamp(1.0 - fract(uv.y), 0.0, 1.0); // base ~0 -> tip ~1
    const vec3  nReed  = normalize(n0 + vec3(rib * 0.24 * nearK, 0.0, -rib * 0.16 * nearK));
    outNormal = encodeNormal(nReed);

    // Natural vertical reed gradient: dark wet base -> fresh olive mid-blade -> warm golden-straw tips.
    const vec3  baseTone = vec3(0.52, 0.66, 0.42);
    const vec3  midTone  = vec3(0.92, 1.08, 0.76);
    const vec3  tipTone  = vec3(1.18, 1.12, 0.74);
    const vec3  gradCol  = mix(baseTone, mix(midTone, tipTone, smoothstep(0.45, 0.95, heightF)), smoothstep(0.0, 0.55, heightF));
    outDiffuse.rgb = min(outDiffuse.rgb * gradCol * (0.93 + 0.10 * rib), vec3(1.0));

    outOrm.r = mix(0.62, 1.0, smoothstep(0.0, 0.45, heightF));
    outOrm.g = mix(0.28, 0.58, smoothstep(0.0, 0.65, heightF)); // wet glossy stalk near water, drier fibrous tip
    outOrm.b = 0.58;                                            // warm backlit reed translucency
    outOrm.a = 1.0;
    outDiffuse.a = float(int(outDiffuse.a * 255.0 + 0.5) | GBufFoliageBit) / 255.0;
    }
  }
#endif

#endif
