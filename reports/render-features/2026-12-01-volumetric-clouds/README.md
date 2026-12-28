# Volume 3D clouds, shadows of clouds on the ground and stormy skies in the rain (6 / B8)

Status: research and project, 2026-12-01.
Branch: `feat/volumetric-clouds` (from `origin/main` `67140fcc0`).
 [`docs/graphics-plan.md`](../../../docs/graphics-plan.md) – 6 (effects and atmosphere), point B8; closes the last space of the line "Heaven and atmosphere" in the "table How it works now".

## 1. The standard is how clouds work in reality (with numbers)

The climate of the island of Khorinis corresponds to temperate (coastal Europe high cumulus clouds on a clear day, layer-heap cloudiness at sunset, low dense layer-rain clouds in a shower):

- **The geometry of (the layer spherical shell above the planet `RPlanet = 6360 км`):**
  - Clear Variable Cloudiness (Cumulus / Stratocumulus): base of `H_bot = 1400 м`, top of `H_top = 3800 м` (layer thickness `2400 м`).
  - Rain/storm (Nimbostratus / Cumulonimbus): base drops to `H_bot = 1050 м`, top remains `3800 м` (layer thicker on `350 м`, clouds visually hang over the city and sea).
  - Altitude cirrus clouds (Cirrus): thin upper layer on `H_cirrus = 6200 м` (adds depth and layering of the sky in the lumens).
- **Coverage and optical density:**
  - Clear day: `coverage ≈ 0.46` coating, baseline `σ_t ≈ 0.048 м⁻¹` extinction, optical core thickness `τ ≈ 3..12`.
  - Heavy rain (`rain = 1.0`): `coverage ≈ 0.90` coating, `σ_t ≈ 0.082 м⁻¹` (`~1.7×`) extinction, dense lead cover with rare lumens.
- **Lighting and multiple scattering:**
  - Cloud droplets almost do not absorb visible light (albedo of single scattering `ω ≈ 0.99`). The dark bottom of the storm cloud is due to the high optical thickness from above (direct light fades in the thickness of the cloud), and not because of the "black" color.
  - Booger-Lambert’s single law `exp(-τ)` makes cumulus clouds too dark and flat. Multi-octave multiple scattering approximation (Wrenninge / Schneider): the sum of 3 octaves with attenuation coefficients `a = 0.52`, `b = 0.48`, `c = 0.50` gives a natural milky-white volume.
  - The Henyi–Greenstein double-petal phase function `mix(HG(cosθ, -0.25), HG(cosθ, 0.78), 0.72)` forms a bright silver/gold border (*silver lining*) around the sun, especially at dawn and sunset, and a soft backscattering on the opposite side of the sky.
  - The effect of "sugar powder" (*powder*, `1 - exp(-2·d)`) emphasizes the folds and volume of clouds from the shadow.
  - Scattered celestial light and rebound from the ground: the top of the cloud (`h → 1`) catches celestial light from `skyLUT`, the base (`h → 0`) gets a muted warm/earth bounce during the day and darkens to lead-blue in a storm.
  - Air Perspective (*aerial perspective*): Distant clouds at `15..85 км` distances merge exponentially with the color of the `skyLUT` atmosphere near the horizon.
- **Shadows of clouds on the ground:**
  - In variable cloudiness under the cumulus cloud, the direct sun drops to `~28..35%` (keeping blue skylight in shadow from the sky GI/ambient).
  - In a rainstorm, the direct sun is attenuated to `~12..18%`, removing sharp sun shadows and creating a soft overcast light that is consistent with wet surfaces and puddles (PR #1946).
  - The scale of the cloud cells above Khorinis (`~750 м` per cell) gives both monumental clouds in the sky and well-read moving shadows of the width of `150..400 м` on fields, roofs and in the harbor.

## 2. How the industry and the main traps are solved

Classical standard (Schneider — *Horizon Zero Dawn / Nubis*, Hillaire — *Frostbite / UE5 SkyAtmosphere*):
1. **Precalculated 3D tiles of noise:**
   - The basic form of `128³ RGBA8` (R: Perlin–Worley, GBA: 3 octaves of inverted Worley FBM).
   - High frequency erosion of `32³ RGBA8` (3 octaves Worley FBM).
   - 2D-weather map `256² RGBA8` (R: macro coverage, G: cloud type stratus/cumulus/tower, B: pre-calculated soft density silhouette for shadows on the ground, A: cirrus clouds).
   - Generation on GPU once upon initialization of the sky (`~8.4 МБ` VRAM, **0 byte** binary assets in the sky git).
2. **The main traps and their solutions:**
   - *Price of full-reach reymarsh (`3–5 мс` per 1440p).* Solution: 2×2 temporary chess remarch at quarter resolution (`1/4 × 1/4` rays per frame, i.e. `640×360` on 1440p) + pass of re-projection/reconstruction at half resolution (`1280×720`) through existing in `SceneDesc` matrix `viewProjectPrev` (for endless directions `vec4(dir, 0)`). Plus early skip of depth blocks, where all pixels are closed by geometry (`maxDepth < 0.99999`), making the price in interiors close to zero (`~0.02 мс`).
   - *Black border around the crowns of trees and roofs on the border of the sky.* Solution: A `4×4` depth block is labeled "sky" if ONE full-res pixel has `depth == 1.0`, a pixels without a sky are marked with a invalid flag (`a < 0`) and are excluded from the 3×3 neighborhood clamp and bilinear apsamp in the `sky.frag`.
   - *Trail (ghosting) with a quick camera rotation or first frame.* Solution: 3×3 neighborhood clamp history to fresh quad resolution samples and instant bilinear fallback at `reset` /outside screen/break `camHistory.continuous`.
   - *The sun and moon shine through a black storm cloud.* Solution: `sky.viewCldLut` (`RGBA32F`) saves `cloudTransmittance` in the alpha channel; `sun.frag` multiply the brightness of the sun/moon disc by this transparency.
   - *Night stars disappear or shine through dense clouds.* Solution: The original `textureNightL0` star layer is stored in `sky.frag` and multiplied by `cloudTransmittance * scene.isNight`, while the edges of the night clouds are illuminated by the moon (`normalize(-1, 1, 0)`).
   - *A sharp seam at the horizon and conflict with `maxFog`.* Solution: Clouds use air-based perspective to `skyLUT` at far-beams, and in `sky.frag`, the `skyWithClouds = sky * tr + scatter` composite is applied in uniform normalized units up to `maxFog` and `GSunIntensity * exposure`.
   - *Reflections in water, puddles and GI do not see new clouds.* Solution: `sky_view_clouds_lut.frag` (`512×256`, only the upper hemisphere of `uv.y >= 0.5`, 16 steps) use the same 3D cloud function – water (`water_reflection.frag`), wet surfaces (`surface_reflection_trace.frag`), GI (`probe_lighting.comp`), irradiance (`irradiance.comp`) and autoexposure (`sky_exposure.comp`) get real 3D clouds and storm skies automatically.

## 3. Audit of our engine (by code)

- **`Jivat/shader/sky/clouds.glsl`:** flat 2D layer of two original textures with dummy 4 point sampling `skyLUT` and additive overlay (`skyColor + cloud.rgb * cloud.a`). There's even a comment in the code `// TODO: ... Siggraph15_Schneider_Real-Time_Volumetric_Cloudscapes_of_Horizon_Zero_Dawn.pdf`.
- **`Jivat/common/graphics/renderer_sky.cpp`:**
  - `prepareSky()` once builds `cloudsLut` (`2×1`), `transLut`, `multiScatLut`, and each frame updates `viewLut` (`128×64 RGBA32F`) and `viewCldLut` (`512×256 RGBA32F`).
  - `viewCldLut` already tied to `prepareExposure`, `prepareIrradiance`, `drawSurfaceReflections`, `drawReflections` and `prepareGi`.
  - `drawSky()` is drawn after `drawLights()` with `ZTestMode::LEqual` at `z = 1.0` (`triangle.vert`), i.e. only from the pixels of the sky (`zbuffer == 1.0`).
  - `drawSunMoon()` later drawn with `ZTestMode::Equal`, `Blend(One, SrcAlpha)`.
- **`Jivat/shader/lighting/direct_light.frag`:** direct sunlight for all opaque surfaces (VSM, RQ, cascades, Wet — 8 piplins). Free bidding `14` allows you to connect 2D-weather map (`cloudWeather2D`) single `cmd.setBinding(14, ...)` in `Renderer::drawShadowResolve`.
- **`Jivat/common/graphics/sceneglobals.h` / `shader/scene.glsl`:** end-of-life `UboGlobal` (`SceneDesc`) after `pomParams` add two `vec4` (`cloudParams`, `cloudWind`) from `static_assert` to `std140` displacements - all 8 shaders of the sky fog, exposure and shadows are given a uniform state of clouds and storms.
- **Weather (`wet.state` / `GameServices::worldRainIntensity()` / `benchRain`):** already alive and synchronized with the rain of the world (`zstartrain`/`zstoprain`) and the team of the test bench `rain <0..1|off|light|heavy|default>`.

## 4. Architecture, management and budget

### Modules and shaders
- `Jivat/common/graphics/volumetricclouds.h`: pure C++ mathematics and parameters (`Params`, `evaluate(rain, wetness, override, coverageOverride, tickMs)`, `parseSwitch`, `computeCoverage`, `computeStormFactor`, `computeCloudShadowFloor`, `dualPhase`, `multiScatterOctaves`) – covered by unit tests in the `Jivat/tests/taa_test.cpp`.
- `Jivat/shader/sky/cloud_noise_gen.comp`:  3D noise is generated in the form (`128³ RGBA8`, Perlin–Worley + 3 Worley FBM), 3D noise of parts (`32³ RGBA8`, 3 Worley FBM) and 2D-weather maps (`256² RGBA8`) - three options through `-DGEN_SHAPE`, `-DGEN_DETAIL`, `-DGEN_WEATHER`.
- `Jivat/shader/sky/clouds_volumetric.glsl`: general library of 3D density multiple scattering (3 octave + Beer–Powder + dual-lobe HG), lunar lighting, cirrus clouds, airborne perspective and the projection of cloud shadows onto the ground (`evalCloudShadow`).
- `Jivat/shader/sky/cloud_march.frag`: quarter resolution (`1/4` from internal), 2×2 chess shift over `scene.taaFrame`, early skip of blocks of depth without sky, adaptive reymarsh (32–48 steps + 5 light steps to the sun / moon).
- `Jivat/shader/sky/cloud_resolve.frag`: half resolution (`1/2`), temporary projection through `scene.viewProjectPrev` (for `vec4(viewDir, 0)`), 3×3 neighborhood clamp by valid celestial samples, instant fallback on first frame/camera tear.
- Integration into existing shaders:
  - `sky.frag`: reading smoothed `cloudTex` with protection of edges of silhouettes + stars `textureNightL0 * cloudTrans` (with `cloudParams.w < 0.5` - the former 2D path `clouds.glsl`).
  - `sky_view_clouds_lut.frag`: 16-step-range 3D-rimarch for the upper hemisphere (`viewCldLut.rgb = skyWithClouds`, `viewCldLut.a = cloudTrans`).
  - `sky_view_lut.frag`  `fog_view_lut.comp`: soft `stormFactor` counting in atmospheric/smoke (scattering blush-gray-blue sky and fog in rainfall).
  - `sky_exposure.comp`: mild attenuation of the direct sun in a storm (`mix(1.0, 0.28, stormFactor)`), maintaining accurate exposure to a clear day.
  - `sun.frag`: effacement of the disk of the sun and moon through `viewCldLut.a`.
  - `direct_light.frag`: soft moving cloud shadows on the ground, roofs and city via `evalCloudShadow(...)` with low sun protection and interiors.

### Switches
- `[INTERNAL] volumetricClouds=1` (default `1`; `0` returns the previous 2D cloud with zero cost).
- `JIVAT_VOLUMETRIC_CLOUDS=0|1` (interrupt INI).
- Stand team: `clouds off|on|default [coverage]`.

### Target budget and acceptance criteria
- **Productivity (2560×1440, RTX 3080, `quiet`):** total `≤ 0.45–0.70 ms` GPU in open frame; `≤ 0.05 ms` interior; `0.000 ms` with `clouds off`.
- **Visual reception (1080p RTX 3080, A/B pairs 2× crop):**
  1. Noon, open sky/meadow: expressive bulky cumulus clouds with soft light + readable soft cloud shadows on the ground/grass.
  2. Noon, Harbor/Sea: 3D clouds in the sky and their reflection in the harbor water.
  3. Sunset/Golden Hour: bright *silver lining* around the sun, warm lighting and volumetric shadow of the lower edge.
  4. Rain/storm (`rain 1.0`): low dense lead clouds, overcast atmosphere, consistency with wet pavers and puddles.
  5. Night: clear stars in the gaps between the clouds, soft lunar illumination of the edges, lack of illumination of the sky.
  6. Interior (Xardas Tower): zero side effect, no cloud shadow leaks.
  7. Edges of silhouettes (tree crowns, roof, mast): 2× crop confirms the absence of a black or white border and plume.

## 5. Implementation results, visual audit and measurements (2026-12-02)

### What has changed regarding the draft project
- **Rejection of 2×2 chess reproduction in favor of  1:1 half-res (`W/2×H/2`) + R1 IGN Jitter:** on 2- around 2×2 Bayer checkerboard left a prominent grid at the edges of the clouds;  `1:1` half-res (`cloud_march.frag` + `cloud_resolve.frag` with valid bilinear  3×3 neighborhood clamp) was completely removed chess net and halos on the single-pixel rigging of "the Esmeralda,"fitting into `0,334 мс` (`march 0,310 + resolve 0,024 мс`) in the 2560×1440.
- **Clean integration with `maxFog` and `fog.frag`:** on the 3 Circle, subtracting `maxFog` from `skyWithClouds` in the unsigned `R11G11B10UF` gave a purple hue at the bottom edge of the clouds the (blue channel was cut off). Corrected by subtracting `maxFog` from the background sky only in `sky.frag` (`(max(skyCol - maxFog, 0) + stars) * cld.a + cld.rgb`) and scaling the sky fog to `sampleCloudSkyTrans(uv)` in `fog.frag` (`binding 6`).
- **Relief and horizon of storm clouds (circles 4–6):** at `effCov = 0,98` and `densityProfile = 1,50`, the beam is extinguished on the first 100 m flat plate (`lightTau ≈ 250`),  `CloudMaxDistM = 64 км` and undarked `fog_view_lut.comp` gave a bright white stripe near the horizon. Removal of coating saturation (`effCov ≤ 0,86`, enhanced 3D lower edge erosion, `CloudMaxDistM = 120 км`) and coordinated storm attenuation in `sky_view_lut.frag`  `fog_view_lut.comp` gave expressive volumetric thunderstorm clouds with silvery lumens and a smooth transition into the stormy haze of the sea.

### Visual acceptance (RTX 3080, 1920×1080, 6 circles + 2× crops)
- **Harbour by day (`harbour-sea`):** cumulus clouds with warm illuminated peaks and soft silver-blue bases, cirrus fibers, clean rigging on 2× crop without halos, real RT-reflections of 3D clouds in the water at the nose "of the Esmeralda".
- **Storm (`storm-harbour`, `storm-market`, `rain 1.0`, `14:00`):** voluminous dark lead clouds over the "Esmeralda" and the gates of Khorinis, a smooth horizon without a strip, reflection of clouds in the sea, soft darkening of the wet pier and paving stones.
- **Meadow by day (`meadow-noon`):** soft moving shadows of clouds across grass and slope, synchronized with the 3D clouds of the sky through a common cloud `weatherTex` + `cloudWind`.
- **Sunset (`sunset-silver`, `19:50`):** golden *silver lining* at the sun's disk, preserved sunlight.
- **Night (`night-stars`, `01:00`):** full moon, clear stars in the lumens, faint moon clouds.
- **Interior (`interior-ctrl`, Xardas Tower):** zero side effect (`mean |Δ| = 1,26` from candle animation only).

### Productivity GPU (2560×1440, RTX 3080, `quiet` exclusive)
Measurement through `JIVAT_GPU_PASSES=1` (`219–330` frames per segment, median):

| Passage GPU | `harbour_off` (OFF) | `harbour_on` (Okay, ON) | `storm_on` (Storm ON) | `interior_on` (ON's interior) |
|---|---:|---:|---:|---:|
| `Clouds-march` | 0,000 ms | 0,310 ms | 0,402 ms | 0,016 ms |
| `Clouds-resolve` | 0,000 ms | 0,024 ms | 0,024 ms | 0,013 ms |
| `Sky LUT` (`skyViewCldLut`) | 0,034 ms | 0,090 ms | 0,101 ms | 0,088 ms |
| `Sky` | 0,104 ms | 0,047 ms | 0,045 ms | 0,000 ms |
| `DirectSunLight-VSM` | 0,209 ms | 0,216 ms | 0,268 ms | 0,284 ms |
| `Fog` | 0,143 ms | 0,152 ms | 0,138 ms | 0,099 ms |
| **Net cloud allowance** | **0,000 ms** | **+0,348 ms** | **+0,435 ms** | **+0,030 ms** (`march+resolve`) |

### Checks
- `gothic-taa-test` (`volumetricCloudsMath`): **12 831**  Mac (Metal) and Linux (Vulkan) tests.
- `engine-platform-link`, `engine-rpg-link`, `debt.py`, `engine_layers.py`: purely.
- `scripts/island.sh`: passed (`passed: true`, 835 `island_program`, 1 488 traced paths under `strace`, 0 prohibited, 0 errors).

## 6. Revision v2 — Gothic storm palette, cloud god rays and sharp `1024²` cirrus (2026-12-02)

After visual analysis `storm-harbour` (PR #1965) three reasons were identified with the user that led the storm away from juicy and contrasting palettes of the original Gothic, plus added volumetric rays of light through the clouds and clearer procedural detailing:

1. **Gothic palette and contrast in a storm:**
   -  `fog_view_lut.comp` and `sky_view_lut.frag` reduced storm elevation Mi-dymka (`clouds` with `0,24` to `0,06–0,08`) and reduced discoloration (`0,55 → 0,22`) with deep sea blue-griffel shade - completely disappeared "milk veil" on the tap and stern "Esmeralda".
   - In `sky_exposure.comp`, the exposure is left tied to the daily level (`meterCld = baseClouds * mix(1.0, 0.85, storm)` instead of `0,34`) – the auto exposure no longer takes shade in the rain, so that the wet wood, paving stones and puddles remain deep and juicy.
   -  `clouds_volumetric.glsl` mitigates the thundercloud core failure (`stormRelief` from `0,45` to `0,62`) and sets a blue-slate lower bounce `vec3(0.56, 0.64, 0.76)`.
2. **Volume rays through the clouds' lumens (*Cloud God-Rays*):**
   -  `fog.frag` ( `7` — `cloudWeather2D` in `Renderer::drawFog`)  `evalCloudShaftFactor` ( `VolumetricClouds::cloudShaftFactor` mirror in `volumetricclouds.h`): open-air `40 м` is performed by 1–2 IGN sampling `evalCloudShadow` along the soft-amplification `pow(max(dot(viewDir, sunDir), 0), 4)` beam in illuminated lumens. Price in 1440p: `Fog +0,053 мс` clearly `+0,034 мс` stormy.
3. **Increase procedural detail without hitting the cache GPU:**
   - A separate `1024×1024 R8` procedural layer of anisotropic cirrus fibers (`cloud_cirrus_gen.comp`, `1 МБ` VRAM, 1 sample outside the reymarsh cycle) and 3D curl channel in `cloudDetail3D.a`.
   - Measurement 1440p it shows that the expansion 3D- Textures  `64³` (`1 МБ`) takes samples from the L1/L2 cache RTX 3080 (`Clouds-march 0,31 → 0,82 мс`);  `cloudDetail3D` returns to `32³` (`128 КБ`) and `cloudWeather2D` to `256²`  L1-residence and gave the final delta of the entire frame `TOTAL_GPU`: **`6,293 → 6,840 мс` (`+0,547 мс`, 146 FPS in 2560×1440)** while maintaining the sharpness of `1024²` cirrus and curl edge.

### Checks v2
- `gothic-taa-test` (`volumetricCloudsMath` + `cloudShaftFactor`): **12 833**  Mac and Linux tests – completed.
- 1080p  7 audit scenes + v1 vs v2 (comparison harbour/market storm, sunset, harbor day, meadow, night, interior `mean |Δ| = 1,10`).
- `scripts/island.sh`: passed (`passed: true`, 835 `island_program`, 1 489 traced paths under `strace`, 0 prohibited, 0 errors).
