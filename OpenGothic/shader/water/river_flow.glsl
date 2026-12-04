#ifndef RIVER_FLOW_GLSL
#define RIVER_FLOW_GLSL

// Stage 2: Rivers, mountain streams & progressive 2.5D GPU flow shading
// (reports/render-features/2026-12-03-river-flow/README.md).
//   - WATER pass: LOD 1 dual-phase flow-advected ripples & rapids foam + LOD 0 2.5D wave normals & wakes.
//   - GBUFFER pass: wet flowing mountain stream bed (NW_NATURE_SMALL_STREAM_01, BK2_STREAM_BED).

const float RF_MAX_FLOW_MS = 6.0;

float rfHash21(vec2 p) {
  p = fract(p * vec2(127.1, 311.7));
  p += dot(p, p + 34.53);
  return fract(p.x * p.y);
  }

float rfNoise2(vec2 p) {
  const vec2 i = floor(p);
  vec2       f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  const float a = rfHash21(i);
  const float b = rfHash21(i + vec2(1.0, 0.0));
  const float c = rfHash21(i + vec2(0.0, 1.0));
  const float d = rfHash21(i + vec2(1.0, 1.0));
  return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
  }

float rfFbm2(vec2 p) {
  float s = 0.0;
  float a = 0.52;
  for(int i = 0; i < 3; ++i) {
    s += a * rfNoise2(p);
    p  = mat2(1.62, 1.18, -1.18, 1.62) * p + vec2(13.7, 7.3);
    a *= 0.48;
    }
  return s;
  }

#if defined(WATER)

struct RiverSample {
  vec2  flowVelMs;   // world XZ river current velocity (m/s)
  float flowSpeed;   // length(flowVelMs) (m/s)
  float rapids;      // [0..1] slope + rock constriction rapids intensity
  float openWater;   // [0..1] distance from banks/boulders (0=solid, 1=open)
  float simWeight;   // [0..1] radial LOD 0 blend weight
  float simHeight;   // cm, live 2.5D wave height
  vec2  simGrad;     // dh/dx, dh/dz (dimensionless slope)
  float simFoam;     // [0..1] flow-advected dynamic wake & bow-wave foam
  };

RiverSample sampleRiverData(vec3 worldPos) {
  RiverSample r;
  r.flowVelMs = vec2(0.0);
  r.flowSpeed = 0.0;
  r.rapids    = 0.0;
  r.openWater = 1.0;
  r.simWeight = 0.0;
  r.simHeight = 0.0;
  r.simGrad   = vec2(0.0);
  r.simFoam   = 0.0;

  if(scene.riverFlow.w > 0.5) {
    const vec2 uv = (worldPos.xz - scene.riverFlow.xy) * scene.riverFlow.z;
    if(all(greaterThanEqual(uv, vec2(0.005))) && all(lessThanEqual(uv, vec2(0.995)))) {
      const vec4 rf = textureLod(riverFlowMap, uv, 0.0);
      r.flowVelMs   = (rf.rg * 255.0 - 128.0) * (RF_MAX_FLOW_MS / 127.0);
      r.flowSpeed   = length(r.flowVelMs);
      r.rapids      = rf.b;
      r.openWater   = rf.a;
      }
    }

  if(scene.riverSim.w > 0.5) {
    const vec2 uv = (worldPos.xz - scene.riverSim.xy) * scene.riverSim.z;
    if(all(greaterThan(uv, vec2(0.04))) && all(lessThan(uv, vec2(0.96)))) {
      // Smooth radial fadeout inside [11.5 m .. 15.0 m] so the 32x32 m LOD 0 clipmap edge is invisible.
      const vec2  rel  = (uv - 0.5) * 2.0; // [-1..1]
      const float rNorm = length(rel);
      const float fade  = 1.0 - smoothstep(0.68, 0.94, rNorm);
      if(fade > 0.001) {
        const float du = 1.0 / 256.0;
        const vec4  c  = textureLod(riverSimMap, uv, 0.0);
        const vec4  l  = textureLod(riverSimMap, uv - vec2(du, 0.0), 0.0);
        const vec4  rg = textureLod(riverSimMap, uv + vec2(du, 0.0), 0.0);
        const vec4  d  = textureLod(riverSimMap, uv - vec2(0.0, du), 0.0);
        const vec4  u  = textureLod(riverSimMap, uv + vec2(0.0, du), 0.0);
        // Zero height gradient across solid obstacles so bank edges stay crisp.
        const float hL = (l.a  > 0.5) ? c.r : l.r;
        const float hR = (rg.a > 0.5) ? c.r : rg.r;
        const float hD = (d.a  > 0.5) ? c.r : d.r;
        const float hU = (u.a  > 0.5) ? c.r : u.r;
        // 2 * 12.5 cm = 25.0 cm central difference span.
        r.simWeight = fade;
        r.simHeight = c.r * fade;
        r.simGrad   = vec2(hR - hL, hU - hD) * (1.0 / 25.0) * fade;
        r.simFoam   = c.b * fade;
        }
      }
    }

  return r;
  }

// Dual-phase flow-advected normal/filament sample (eliminates rubber-carpet scrolling & phase pulsing).
vec4 rfSampleDualFlow(sampler2D tex, vec2 worldXZ, vec2 flowDir, float speedMs, float scaleInvCm, float timeSec) {
  const float cycle  = 2.1;
  const float jitter = rfNoise2(worldXZ * 0.0045) * 0.35;
  const float ph0    = fract(timeSec / cycle + jitter);
  const float ph1    = fract(ph0 + 0.5);
  const float w1     = abs(2.0 * ph0 - 1.0); // smooth triangle blend 0->1->0

  // Align texture U along stream cross-section and V along flow direction (elongated 2.8x along current).
  const vec2  side   = vec2(-flowDir.y, flowDir.x);
  const vec2  baseUv = vec2(dot(worldXZ, side) * 1.70, dot(worldXZ, flowDir) * 0.60) * scaleInvCm;
  const float travel = clamp(speedMs, 0.35, 4.5) * 95.0 * cycle * scaleInvCm;

  const vec2 uv0 = baseUv - vec2(0.0, ph0 * travel);
  const vec2 uv1 = baseUv - vec2(0.0, ph1 * travel) + vec2(0.37, 0.21);
  return mix(texture(tex, uv0), texture(tex, uv1), w1);
  }

void evalRiverSurfaceWaves(vec3 worldPos, vec3 geomNormal, float camDist, float minLength,
                           inout vec3 waveNormal, out RiverSample outInfo) {
  outInfo = sampleRiverData(worldPos);
  const float sgn = waveNormal.y < 0.0 ? -1.0 : 1.0;
  vec3 n = waveNormal * sgn; // work in +Y hemisphere, restore sign at end

  const float timeSec = float(scene.tickCount32 % 3600000u) * 0.001;
  const float distFade = 1.0 - smoothstep(4500.0, 11000.0, camDist);

  // 1. LOD 1 directional flow ripples along river current (replaces blobby 30cm ocean Gerstner chop in narrow rivers).
  if(outInfo.flowSpeed > 0.12 && distFade > 0.001) {
    const float flowMask = smoothstep(0.12, 0.65, outInfo.flowSpeed) * distFade;
    const vec2  flowDir  = outInfo.flowVelMs / max(outInfo.flowSpeed, 1e-4);
    const vec2  side     = vec2(-flowDir.y, flowDir.x);

    // Two spatial scales of dual-phase advected silky current ripples (macro flow swells + crisp capillary streaks).
    const vec4 fMacro = rfSampleDualFlow(waterfallFluidTex, worldPos.xz, flowDir, outInfo.flowSpeed, 1.0 / 165.0, timeSec);
    const vec4 fFine  = rfSampleDualFlow(waterfallFluidTex, worldPos.xz, flowDir, outInfo.flowSpeed * 1.35, 1.0 / 62.0, timeSec * 1.18);

    const vec2 slopeMacro = (fMacro.ba * 2.0 - 1.0);
    const vec2 slopeFine  = (fFine.ba  * 2.0 - 1.0);
    const float fineAtten = 1.0 - smoothstep(2.0, 14.0, minLength);
    const vec2  combSlope = slopeMacro * 0.65 + slopeFine * (0.45 * fineAtten);

    // Zero-mean tangent-space liquid normals yield crystal-clear refracted riverbeds + crisp streaming sky/sun glints.
    const float amp = mix(0.18, 0.36, clamp(outInfo.flowSpeed * 0.24 + outInfo.rapids * 0.45, 0.0, 1.0));
    const vec2  worldTilt = (side * combSlope.x + flowDir * combSlope.y) * amp;

    // Preserve sloped riverbed tilt so steep mountain river chutes catch sky/sun properly.
    vec3 gN = normalize(geomNormal);
    if(gN.y < 0.0) gN = -gN;
    const vec2 slopeTilt = gN.xz * smoothstep(0.02, 0.18, length(gN.xz)) * 0.45;

    const vec3 riverN = normalize(vec3(worldTilt.x + slopeTilt.x, 1.0, worldTilt.y + slopeTilt.y));
    // Fully replace isotropic ocean Gerstner chop with directional flowing stream ripples in moving rivers.
    n = normalize(mix(n, riverN, flowMask * 0.94));
    }

  // 2. LOD 0 real-time 2.5D wave height gradient (Kelvin wakes, stepping rings, plunge waves & bow waves).
  if(outInfo.simWeight > 0.001) {
    // Vivid yet natural physical wave slopes so wading wakes, Kelvin arms & waterfall waves gleam cleanly without harsh banding.
    const vec2 simTilt = -outInfo.simGrad * 2.15;
    n = normalize(vec3(n.x + simTilt.x, n.y, n.z + simTilt.y));
    }

  waveNormal = n * sgn;
  }

void applyRiverFoam(vec3 worldPos, vec3 waveNormal, float camDist, float minLength, float shadow,
                    const RiverSample info, inout vec3 waterColor, inout float reflMask) {
  const float distFade = 1.0 - smoothstep(5500.0, 12500.0, camDist);
  if(distFade <= 0.001)
    return;

  const float hasFlowFoam = (info.flowSpeed > 0.45 && (info.rapids > 0.02 || info.openWater < 0.72 || info.flowSpeed > 1.0)) ? 1.0 : 0.0;
  const float hasSimFoam  = (info.simFoam > 0.015) ? 1.0 : 0.0;
  if(hasFlowFoam < 0.5 && hasSimFoam < 0.5)
    return;

  const float timeSec = float(scene.tickCount32 % 3600000u) * 0.001;
  const vec2  flowDir = (info.flowSpeed > 0.15) ? (info.flowVelMs / info.flowSpeed) : vec2(1.0, 0.0);

  // Sample tileable lacy spider-web bubble texture modulated by high-contrast froth plumes (fluidStr.g):
  // guarantees 65-80% clear glossy reflective water with crisp aerated whitewater threads on fast rapids!
  const vec4  foamLace  = rfSampleDualFlow(waterfallFoamTex,  worldPos.xz, flowDir, max(info.flowSpeed, 0.40), 1.0 / 128.0, timeSec);
  const vec4  fluidStr  = rfSampleDualFlow(waterfallFluidTex, worldPos.xz, flowDir, max(info.flowSpeed, 0.40), 1.0 / 245.0, timeSec * 0.94);
  const float streakMod = 0.22 + 0.90 * smoothstep(0.24, 0.74, fluidStr.g * 0.72 + fluidStr.r * 0.35);
  const float lace      = clamp(foamLace.r * streakMod, 0.0, 1.0);

  float foam = 0.0;

  // A. Slope-driven whitewater rapids, crisp longitudinal foam ribbons & fast-current bank collars.
  if(hasFlowFoam > 0.5) {
    const float speedK   = smoothstep(0.50, 2.4, info.flowSpeed);
    const float bankRub  = (1.0 - smoothstep(0.10, 0.62, info.openWater)) * smoothstep(0.75, 2.0, info.flowSpeed) * 0.55;
    const float ribbons  = smoothstep(1.05, 2.5, info.flowSpeed) * smoothstep(0.50, 0.84, fluidStr.g) *
                           smoothstep(0.32, 0.70, foamLace.r) * 0.48;
    const float rapidPow = clamp(info.rapids * 0.95 + bankRub, 0.0, 1.0) * speedK;
    // High-contrast eroded cellular lacy foam: bright frothy threads on crests, crystal-clear glossy water between streaks.
    const float crest    = smoothstep(0.38, 0.78, lace + rapidPow * 0.16);
    foam = max(foam, clamp(rapidPow * crest * 0.78 + ribbons, 0.0, 0.78));
    }

  // B. LOD 0 2.5D dynamic wake, plunge outflow & boulder bow-wave foam (advected by river_sim.comp).
  if(hasSimFoam > 0.5) {
    // High-frequency lacy bubble breakup so swimmer, plunge & boulder wakes look frothy and airy.
    const float laceFine = texture(waterfallFoamTex, worldPos.xz * (1.0 / 88.0) - flowDir * (timeSec * 0.15)).r;
    const float laceMid  = foamLace.r;
    const float bubbles  = smoothstep(0.30, 0.78, laceFine * 0.68 + laceMid * 0.50 + info.simFoam * 0.18);
    const float simF     = smoothstep(0.08, 0.86, info.simFoam) * bubbles * 0.76;
    foam = max(foam, simF);
    }

  foam = clamp(foam * distFade, 0.0, 0.86);
  if(foam <= 0.004)
    return;

  // Physically lit whitewater foam (consistent with water_shore.glsl & waterfall.glsl).
  const vec3  nUp   = waveNormal.y < 0.0 ? -waveNormal : waveNormal;
  const float nDotL = max(dot(nUp, scene.sunDir), 0.0);
  const vec3  sun   = scene.sunColor * (nDotL * 0.82 + 0.18) * shadow * Fd_Lambert;
  const vec3  amb   = scene.ambient * 1.15 + NightAmbient * 0.85 * Fd_Lambert;
  const vec3  albedo = mix(vec3(0.82, 0.88, 0.91), vec3(0.95, 0.97, 0.99), smoothstep(0.35, 0.85, foam));
  const vec3  foamLit = albedo * (sun + amb) * scene.exposure;

  waterColor = mix(waterColor, foamLit, foam);
  reflMask  *= (1.0 - foam * 0.90);
  }

#endif // WATER

#if defined(GBUFFER) && defined(MATERIAL_MAPS)

// Wet flowing mountain creek bed enhancement for solid terrain stream meshes (NW_NATURE_SMALL_STREAM_01).
// Keeps geometry opaque in GBuffer (zero void holes!) while darkening submerged wet river cobbles,
// adding animated downhill water-film normals, live RT reflections (roughness 0.09..0.18), and rapids whitewater.
void applyStreamBedFlow(vec3 worldPos, vec3 geomNormal, inout vec3 diffuseRgb, inout uint encodedNormal, inout vec4 orm) {
  vec3 gN = normalize(geomNormal);
  if(gN.y < 0.0) gN = -gN;

  const float horiz   = length(gN.xz);
  const float slope   = horiz / max(gN.y, 0.25);
  const vec2  flowDir = (horiz > 0.02) ? (gN.xz / horiz) : vec2(1.0, 0.0);
  const vec2  side    = vec2(-flowDir.y, flowDir.x);

  const float timeSec = float(scene.tickCount32 % 3600000u) * 0.001;
  const float speedCm = mix(145.0, 320.0, smoothstep(0.05, 0.55, slope));

  // Detect original 2002 painted white/cyan stream channel vs grassy mossy bank edges so banks blend seamlessly.
  const float origLum   = dot(diffuseRgb, vec3(0.299, 0.587, 0.114));
  const float origWhite = smoothstep(0.22, 0.48, origLum) * smoothstep(-0.06, 0.04, diffuseRgb.b - diffuseRgb.r * 0.75);
  const float greenEdge = smoothstep(0.03, 0.14, diffuseRgb.g - max(diffuseRgb.r, diffuseRgb.b));
  const float channel   = clamp(max(origWhite, 1.0 - greenEdge * 1.15), 0.18, 1.0);

  // Stream-aligned coordinates: stretched along downhill flow so ripples read as fast mountain water filaments.
  const float along  = dot(worldPos.xz, flowDir) - worldPos.y * 0.40;
  const float across = dot(worldPos.xz, side);

  // Dual-phase advected procedural water-film height field (zero extra GBuffer texture bindings).
  const float cycle  = 1.65;
  const float jitter = rfNoise2(worldPos.xz * 0.007) * 0.35;
  const float ph0    = fract(timeSec / cycle + jitter);
  const float ph1    = fract(ph0 + 0.5);
  const float blend  = abs(2.0 * ph0 - 1.0);
  const float shift  = speedCm * cycle;

  const vec2 p0 = vec2(across * 0.034, (along - ph0 * shift) * 0.011);
  const vec2 p1 = vec2(across * 0.034 + 3.1, (along - ph1 * shift) * 0.011 + 5.7);

  // Finite-difference normal perturbation of the running water sheet.
  const float eps = 0.075;
  const float h0C = rfFbm2(p0);
  const float h0X = rfFbm2(p0 + vec2(eps, 0.0));
  const float h0Y = rfFbm2(p0 + vec2(0.0, eps));

  const float h1C = rfFbm2(p1);
  const float h1X = rfFbm2(p1 + vec2(eps, 0.0));
  const float h1Y = rfFbm2(p1 + vec2(0.0, eps));

  const float hC   = mix(h0C, h1C, blend);
  const float dhAc = (mix(h0X, h1X, blend) - hC) / eps;
  const float dhAl = (mix(h0Y, h1Y, blend) - hC) / eps;

  // Fine sparkling surface capillary ripples running fast downhill.
  const float fine = sin(along * 0.11 - timeSec * 15.0 + across * 0.05) *
                     cos(across * 0.13 + hC * 5.0);

  const float camDist  = length(worldPos - scene.camPos);
  const float distFade = 1.0 - smoothstep(4500.0, 11500.0, camDist);

  // Keep authentic wet Gothic river cobbles from NW_NATURE_SMALL_STREAM_01 darkened with wet sheen.
  const vec3  wetBed    = diffuseRgb * mix(vec3(0.68, 0.72, 0.68), vec3(0.52, 0.60, 0.62), channel);

  // Dynamic lacy aerated whitewater streaks on steep drops & fast crests.
  const float rapidBase = smoothstep(0.14, 0.52, slope);
  const float streak0   = rfFbm2(vec2(across * 0.042, (along - timeSec * speedCm * 0.92) * 0.0085));
  const float streak1   = rfFbm2(vec2(across * 0.085 + 7.1, (along - timeSec * speedCm * 1.18) * 0.019));
  const float lacyRib   = smoothstep(0.54, 0.82, hC * 0.42 + streak0 * 0.40 + streak1 * 0.24 + rapidBase * 0.22);
  const float foam      = clamp(lacyRib * mix(0.15, 0.82, rapidBase) * channel * distFade, 0.0, 0.80);

  // Perturb decoded surface normal in stream tangent basis (crisp glossy water film, softened on foam).
  vec3 surfN = decodeNormal(encodedNormal);
  const vec3 flowT = normalize(vec3(flowDir.x, -horiz, flowDir.y));
  const vec3 sideT = normalize(cross(gN, flowT));
  const float rippleStr = mix(0.28, 0.08, foam) * channel * distFade;
  surfN = normalize(surfN + sideT * (dhAc * rippleStr) + flowT * ((dhAl + fine * 0.16) * rippleStr * 0.75));
  encodedNormal = encodeNormal(surfN);

  const vec3 foamRgb = vec3(0.86, 0.92, 0.96);
  diffuseRgb = mix(wetBed, foamRgb, foam);

  // Glossy wet film (roughness 0.09..0.18 -> RT SurfaceRefl & sun glints); foam is matte (0.62).
  const float waterRough = mix(0.09, 0.18, clamp(hC * 0.55 + rapidBase * 0.45, 0.0, 1.0));
  const float edgeRough  = mix(0.45, waterRough, channel);
  orm.g = mix(edgeRough, 0.62, foam);
  orm.b = 0.0; // non-metallic dielectric water/stone
  orm.a = 1.0; // enable PBR GGX + RT SurfaceRefl shading on the stream bed
  }

#endif // GBUFFER && MATERIAL_MAPS

#endif // RIVER_FLOW_GLSL
