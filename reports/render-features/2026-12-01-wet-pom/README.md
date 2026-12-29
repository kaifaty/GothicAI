# Stage 3 D4 + rain - Surfaces: sputum / puddles in the rain and parallax on the elevation map (POM)

Date of study: 2026-12-01<br>
Branch: `feat/wet-pom`<br>
Plan: [docs/graphics-plan.md](../../../docs/graphics-plan.md) (Phase 3), [docs/world-detail-plan.md](../../../docs/world-detail-plan.md) (Stage D4)

## 1. How it looks and works standard (with numbers)

### Wet surfaces and puddles in the rain
- **Darkening of the porous albedo** (Lekner & Dorf 1988, Lagarde 2012 *Water drop 3b*):
  - Water fills the micropores of stone, brick, paving stone, untreated wood and earth; internal full reflection holds some of the light in a thin film, reducing diffuse albedo and deepening the saturation of color rather (than taking it to gray).
  - Porosity: smooth and metallic surfaces (`metallic > 0.5`, `roughness < 0.25`) almost never darken (`porosity ≈ 0`); porous stone/soil/wood (`roughness 0.55..1.0`, `metallic = 0`) darkens on **40–55 %** in linear light (iv sRGB G-buffers - degree `1 + 0.38·porosity·wet` scale `1 - 0.32·porosity·wet`, giving45–55 percentage `textureAlbedo()`).
- ** roughness drop and reflection (IOR of water = 1,333, F0 = 0,0204):**
  - Dry stone/paving stone: `roughness ≈ 0,68..0,95` (not included in `SurfaceRefl` ).
  - Wet film (walls, sloping surfaces, cobblestone tops): `roughness` drops to **`0,18..0,28`** – there are glares of the sun / lanterns and soft reflections of the surroundings.
  - Standing Puddles on Horizontals (`geomN.y > 0,80`): Water first fills the seams of paving stones and depressions (by `orm.r` AO and local brightness), then spills into the world's puddles; in a puddle `roughness` falls to **`0,025..0,045`**, and normal smoothes to the `(0, 1, 0)` vertical with concentric circles of ripples from raindrops (Close amplitude `~0,08..0,14` rad, 2–3 layer of expanding rings, attenuation at distance 8–22 m against aliasing under TAA).
- **Dynamics of wetting and drying:**
  - Rain (`rainIntensity ∈ [0, 1]`) lifts `wetness` beyond ~25 s; after the rain stops, the surface dries ~90 s
  - The swelling is formed after the primary wetting (`puddleLevel = smoothstep(0.25, 0.95, wetness)`).
  - Rifles depend on the current `rainIntensity`: during the rain puddles ripple in drops; after rain (`rain = 0`, `wet > 0`) puddles become calm mirrors.
- **Shelter from the (rain roofs, canopies, rooms, caves):**
  - Under the roofs, market shelves, arches and inside the houses, rain does not fall - the floor and walls inside must remain **100 % dry**, with the soft edge of the droplet ~15–25 cm on the border of the roof overhang.

### Parallax on the elevation map (POM, step D4)
- **Physical depth of relief** (Tatarchuk 2006, UE5 `ParallaxOcclusionMapping`):
  - For paving, stonework walls and steps, the real depth of the seams is **2–5 cm** per **1–2 m** tile, i.e. the dimensionless scale in UV **`0,015..0,045`** (by default **`0,03`**).
  - Above `0,06` on flat faces begin to break off the edges of the silhouette ("floating" textures).
- **Precision of crossing and protection from artifacts:**
  - Adaptive number of linear steps in the angle of view (`6..20` steps from normal to moving angle) + sequential (linear) clarification of the contact between the last step above the surface and the first below the surface (+ 2 step binary refinement) completely remove "the layer cake" (stepping).
  - **Offset limiting** (`viewTS.xy / (viewTS.z + 0.35)`) + smooth attenuation at sliding angles (`smoothstep(0.08, 0.30, viewTS.z)`) excludes UV stretching and artifacts at the edges.
  - **Remote attenuation** (`fadeStart = 8 м`, `fadeEnd = 16 м`): on distant surfaces, the displacement of the < 0,5 pixel and does not give flickering under TAA, and the POM cycle is completely skipped (`0,00 мс`).
  - **Preservation of mip gradients:** all samples within the cycle go through `textureGrad(..., maps.duvdx * scene.mipGradScale, maps.duvdy * scene.mipGradScale)` – no block seams at the 2×2 quad boundaries.
  - **Self-shading of the seams in the direction of the sun:** A short 4-step walk along the elevation map in tangential space to `scene.sunDir` gives a soft contact shadow inside the deep seams of paving and masonry.

---

## 2. How the industry decides and what are the traps

| Trap | How we get around her Jivat |
|---|---|
| Constant price of sputum in `main.frag` even in sunny weather | Take out the sputum and puddles in **separate-pass `WetSurface`** immediately after `drawGBuffer` + `blood.draw`:  `wetness <= 0.001` does not start the passageway (**0,000 ms GPU** and **0 bit VRAM** in dry weather). |
| Lodges inside houses and under market sheds |  `WetSurface` on RTX (`doRayQuery`) let **2-spot-beam `+Y` against `topLevelAS`** (center + Jitter drops ~20 cm, `tMax = 45 м`, `CM_Opaque \| CM_Transparent`): any overlap (roof, ceiling, canopy, bridge) gives `shelter = 0` with a soft 20-cm edge of the droplet. Without RT, Folback `scene.fogSkyVis`. |
| Duplication of reflections and BRDF under wet surfaces | `WetSurface` records modified `wet.diffuse`, `wet.normal` and `wet.orm`, who directly read existing `direct_light`, `light`, `probe_ambient`, `ambient_light` and 3 pass before-TAA RT **`SurfaceRefl`**. The `surfaceReflWeight` (`roughness <= 0.30..0.45`) automatically includes RT reflections of buildings, sky and lanterns in all puddles! |
| Vanilla Gothic 2 / `hd-textures` without `materials.json` (`doMaterialMaps == false`) | In active `wet.activeThisFrame`, the `WetSurface` passage itself fills `wet.orm` (`orm.a = 1` on wet pixels, `0` on dry/interior/skin/water) a the render temporarily switches the light passes to `_orm`-versions and includes `SurfaceRefl`. Sputum and RT reflection puddles work **and on the -PBR remaster, and on the vanilla /HD Gothic 2**. |
| Dope. bindless-elevation-mapping POM | Packing a 8-bit elevation map in ** BC3-alpha independent channel `orm.a` (DXT5)** (in the same scheme as `emissive`/`window`,  `emissive` and `parallax`), with the mutual exclusion, plus `"source": "ao"` option for existing DXT1-ORM without repacking. In `BucketGpu` we occupy free 4-byte slot `padding` (`float parallaxScale`, `sizeof(BucketGpu) == 144` unchanged!). |
| The collision of the flags `SceneGlobals::viewFlags` with `Grass::PartViewMask` (`0xFFFF0000`) | All new flags (`VF2_WETNESS`, `VF2_PARALLAX`) are placed strictly in **`scene.viewFlags2`** (free bits of `1..31` after the first flag is installed `VF2_SKIN_SSS = 0x1`). |
|  `probe_ambient_orm` degradation without `doMaterialMaps` |  `probe_lighting.comp` always writes `probePackSkyVisibility` (3 ALU for a test at the overlight)  `probe_ambient_orm` in rain mode without `materials.json` always has correct sky visibility. |

---

## 3. What our engine and tools (code) and architecture plan can do

### Code-checked
- `Jivat/common/graphics/renderer.cpp`: after `drawGBuffer` + `blood.draw` G buffer (`gbufDiffuse`, `gbufNormal`, `gbufOrm`, `zbuffer`) is ready all lighting passes and `drawSurfaceReflections` read them directly.
- `Jivat/shader/lighting/{direct_light,light,ambient_light,rt/probe_ambient}.frag`: all `_orm` variants are already compiled in `shader/CMakeLists.txt` and give an accurate `orm.a <= 0.5`  legacy Lambert.
- `Jivat/common/graphics/drawbuckets.h` & `Jivat/shader/scene.glsl`: `BucketGpu` = 144 byte, last `uint32_t padding = 0` slot is free (`parallaxScale`), in `BucketFlg` free bits above `BK_SSS = 0x4000000` (`BK_PARALLAX = 0x8000000`, `BK_PARALLAX_AO = 0x10000000`).
- `Jivat/common/marvin.cpp:155`: blank `zstartrain` (`C_Invalid`); `gamescript_externals.cpp:283`: plug `GameScript::wld_israining()`.
- `scripts/content/pack_materials.py`  `scripts/content/test-material.py` + `character-tool/src/character_tool/body/dds.py`: DXT1/DXT5nm/DXT5 packer ready; add the elevation map integrator from normal map (2D FFT Frankot–Chellappa) and `height`  `orm.a` (DXT5) + `"parallax"` field in `materials.json`.

### Control and flags
- **Sputum and rain:**
  - `[INTERNAL] rainWetness=1` (default-on), `JIVAT_RAIN_WETNESS=0|1`.
  - Console Marvin: `zstartrain`, `zstoprain`;  `Wld_IsRaining()` returns the actual rain state.
  - Stand commands (`bench`): `rain <0..1|off|default>` (sets rain and immediately sputum), `wet <0..1|off|default>` (sets sputum directly, including. `rain 0` + `wet 1` for calm after-rain mirror puddles).
- **Parallax (POM, step D4):**
  - `[INTERNAL] parallax=1` (default-on), `JIVAT_PARALLAX=0|1`.
  - V `materials.json`: `"parallax": 0.03` or `"parallax": { "scale": 0.03, "source": "alpha"|"ao" }` (valid range `scale ∈ (0, 0.12]`incompatible with `emissive > 0` with `source="alpha"`).
  - Stand team (`bench`): `pom on|off|default [scale]`.

### Acceptance procedure
1. **Unit tests** (`gothic-taa-test`, `gothic-material-texture-test`): dynamics of wetting / drying, puddle thresholds, validation of `materials.json` (`"parallax"`), `sizeof(BucketGpu) == 144`, `UboGlobal` layout, calculation of steps and attenuation POM.
2. **Visual pairings A/B in 1080p on RTX 3080 (`scripts/bench.sh`) + 2×-forenzik-zoom:**
   - **Market Square and the port of Khorinis (day and night):** dry (`wet 0`) | wet (`wet 0.45`) | rainfall with puddles and ripples (`rain 1`) | the calm mirror puddles after the rain (`rain 0`, `wet 1`) – checking RT reflections of buildings, sky and night lights in puddles.
   - **Roofs, market sheds and a closed hut:** explicit verification that **inside and under roofs/canopies 0 puddles and floor dry**, with a soft droplet border at the entrance.
   - **Close-up of paving stones and masonry under 45°:** `pom off` | `pom on` (on real PBR content with a map of heights in `orm.a`) + 2×-zoom on the seams, corners and edges - checking the depth of the relief, the absence of steps, swimming and artifacts on the silhouette.
3. **Measurement of GPU price on RTX 3080 in 1440p (`scripts/perf.sh market` ABBA):**
   -  vs `main`: **≈ 0,000 ms** ( `WetSurface` Pass is not launched).
   - Rainfall with puddles + RT `SurfaceRefl` + POM: full frame confident in 60 FPS (< 16,6 ms).
4. **Platform verification (`scripts/island.sh`)** and CI on GitHub.

---

## 4. Outcome of implementation and audits (2026-12-01)

### What was built
- **Wet surfaces and puddles in the rain:**
  - `Jivat/common/graphics/wetness.h`, `Jivat/shader/lighting/wetness.glsl`, `Jivat/shader/lighting/wet_surface.frag` (`wet_surface.frag.sprv`, `wet_surface_rt.frag.sprv`).
  - Delayed `WetSurfaces` pass immediately after `drawGBuffer` + `blood.draw`,  `wet.{diffuse,normal,orm}` is lazy and **fully skipped `wetness <= 0.001`** (`0,000 мс` GPU is released `0` additional VRAM in dry weather).
  -  **and on the remaster -PBR (`MATERIAL_MAPS`), and on vanilla /HD-texturas without `materials.json`** (in rain temporarily includes `_orm` lighting and 3 pass pre-TAA RT `SurfaceRefl`).
  - Pixel 2-tap vertical RT ray query (`+Y`, `CM_Opaque | CM_Transparent`) holds the interiors arches and arches on 100 % dry with soft edge of droplet ~18 cm; short beam `-Y` (`isElevatedPropOrCanopy`, 340 cm, only on pixels of puddles) excludes puddles on fabric sheds of counters, tables, drawers and lids of barrels;  `ATEST` (`1 << 2`) bit exclusion removes the celestial glare on vanilla tree crowns, bushes and ivy.
  - Implemented `World::rainIntensity`/`setRain`, `GameServices::worldRainIntensity()` (default `0.f` for `island`), Marvin `zstartrain`/`zstoprain`, `Wld_IsRaining()` scripting function, test bench commands `rain`, `wet`, `pom`.
- **Parallax on the elevation map (POM, step D4):**
  - `Jivat/common/graphics/parallax.h`, `Jivat/shader/materials/parallax.glsl`, integration into `main.frag`, `material.{h,cpp}`, `resources_textures.cpp`, `drawbuckets.{h,cpp}` (`BK_PARALLAX`, `BK_PARALLAX_AO`, `parallaxScale` tail-to-tail 4 bytes `BucketGpu` growthless 144byte stride).
  - Offset-limited steep POM (6–20 adaptive steps + 2 of the binary refinement step + sequential interpolation attenuation along the distance of 8–16 m and the angle of `noV 0.08..0.30`, `textureGrad` with `1.5×` mip-footprint, self-shading of the seams).
  - Packer `character-tool/src/character_tool/body/dds.py` (`linear_alpha=True` DXT5 + `normal_to_height` — 2D FFT Frankot–Chellappa with Gaussian low-pass `smooth_sigma=2.5`) and `scripts/content/test-material.py --parallax <scale>`.

### Diagnostics and corrections in the circles of the review (RTX 3080, 1080p)
1. **Circle 1 Circle 2:** corrected algebra `smoothstep` puddle mask in `wetness.glsl` and  `isElevatedPropOrCanopy` (`-Y` ray query) verification added false puddles were removed on sagging fabric canopies of market stalls, boxes and barrels.
2. **Circle 2 Circle 3:**
   - On the vanilla crown of a tree behind the market (`pbr-wall-pom-rain.png`) reflected sky - cause: vanilla foliage marked with bit `ATEST` (`1 << 2`)rather `BK_FOLIAGE`/`BK_CROWN`.  `ATEST` 's `wet_surface.frag` exception completely removes artifact.
   - On the 2× crop of the `NW_MISC_OLDSTONEPATH_01` paving stones at `scale=0.042` and the raw FFT-elevation map, small "needles" were visible on the noise normals – added Gaussian frequency smoothing `smooth_sigma=2.5–3.0`, physical scale `DefaultScale=0.022` and `1.5×` mip-footprint in `parallax.glsl`. On 2× crop Round 3 joints of paving stone and masonry are clean, without needles, steps and quad seams.
   - Interior control in the Xardas Tower (`rain=1, wet=1`) and the port house confirmed 100 % dry floor (`mean_diff = 0.83` in the Xardas Tower - only flickering torches; `mean_diff = 0.16` port-house).
3. **Circle 3 → Circle 4 (forensic audit 2× crops):**
   - Removed blue puddle on a sloped staircase under the arch to the upper quarter (`flatUp` raised from `0.84..0.96` to `0.965..0.992`).
   - In `raySkyOpen()` / `isElevatedPropOrCanopy()`, the mask is narrowed to `CM_Opaque` (removed potential rectangular shadows from `ATEST` foliage cards) + added smooth world noise of the drop band (`±28 см`).
   - Wet non-pour surfaces (barrel covers, wood, walls) are raised to `roughness 0.46–0.54` (above the `SurfaceRefl` `0.45` threshold) and darken softer - the "varnish" shine on the tree has gone, and `SurfaceRefl-trace` accelerated to the rain **34–50 %**.
   - A narrow physical water meniscus (`smoothstep(0.18, 0.48, puddle)`) was introduced and `albedoLuma` ’s contribution to `crevice` was weakened – a pixelated rash went away at the edge of night puddles.

### Price for RTX 3080 (2560×1440, `quiet`, `JIVAT_ENABLE_FRAME_PROFILE=ON`, `JIVAT_GPU_PASSES=1`)

| Scene (2560×1440, RTX 3080) | GPU p50 | Frame p50 (FPS) | `GBuffer` | `WetSurfaces` | `SurfaceRefl` (trace+taa+apply) |
|---|---:|---:|---:|---:|---:|
| Market, dry, POM OFF | 5,908 ms | 6,455 ms (154,9) | 0,235 ms | **0,000 ms** | 0,231 ms |
| Market, dry, POM ON (12 PBR+POM) | 6,072 ms (**+0,164 ms**) | 6,497 ms (153,9) | 0,294 ms | **0,000 ms** | 0,234 ms |
| Market, rain (`rain=1, wet=1`) + POM | 8,027 ms (+1,955 ms) | 8,022 ms (**124,7**) | 0,291 ms | 0,932 ms | 1,020 ms |
| Promenade close, dry, POM OFF | 4,960 ms | 6,451 ms (155,0) | 0,228 ms | **0,000 ms** | 0,231 ms |
| Promenade close, dry, POM ON | 5,063 ms (**+0,103 ms**) | 6,456 ms (154,9) | 0,283 ms | **0,000 ms** | 0,232 ms |
| The waterfront is near, rainfall + POM | 7,526 ms (+2,463 ms) | 7,537 ms (**132,7**) | 0,367 ms | 1,340 ms | 1,039 ms |

- In dry weather, the `WetSurfaces` pass is exactly **`0,000 мс`**.
- parallax POM worth **`+0,103…+0,164 мс`** GPU in 1440p even in the big-picture.
- In the pouring rain with pixel RT shelter, puddles full RT reflections and ripples throughout `SurfaceRefl`  frame-point 1440p hold **125–133 FPS** (`7,5–8,0 мс` budgeted `16,6 мс`).

### Checks
- `gothic-taa-test`: `passed: true`, **12 789** (Mac Metal and Linux Vulkan).
- `gothic-material-texture-test`: `passed: true`, **2 547 455** check-up (Linux Vulkan RTX 3080).
- `python3 scripts/check.py run`: **51** Python-pass.
- `scripts/island.sh`: `island_program` (`835` checks) + clean `strace` run (`program_exit: 0`, `passed: true`, `forbidden_paths: []`, `failures: []`).
- `scripts/debt.py check --base origin/main` and `scripts/engine_layers.py check --base origin/main`: **0** violations.

---

## 5. Polishing puddles: remote attenuation and anti-ripples around `ATEST` grass (2026-12-02)

### Reason for the edits
When 3×-auditing rain shots of the port of Khorinis (in particular, the far pier under the left crane) and macro photography of the same place close to revealed three overlapping effects:
1. The puddles attenuation started only on `65 м` (`farFade 65..110 м`),  `waterH = 0,51` filled > 55–65 % of the flat pier with a solid mirror (`roughness = 0,022`), because of what at a sliding angle the distant pier visually "sinked" in the reflection of the sky and merged with the sea.
2. Subpixel 2D bundles of dry grass/reed (`ATEST`, `bit 2` in `gbufDiffuse.a`) at `25–40 м` distance at hard `discard` crumbled into 1–2 px dark dots which, against the background of a bright mirror, the puddles looked like a pixelated render artifact.
3. Inside the grass beds, 4-neighboring `reconstructGeomNormal` recovery rested on the grass depth jumps and on individual pixels between the stems shed a puddle, adding "salt-and-pepper.".

### Changes in changes
- **`Jivat/common/graphics/wetness.h` + `shader/lighting/wetness.glsl`:**
  - Separate remote attenuation of standing puddles is allocated `wetPuddleDistanceFade` / `Wetness::puddleDistanceFade` (`18 → 42 м`; darkening and wet gloss of `localWet` / `shoreWet` stone are retained to `65–110 м`, while `> 42 м` puddle samples and `-Y` beam are completely missed).
  - A soft increase in roughness of distant puddles at the sliding angles `wetPuddleRoughness` / `Wetness::puddleRoughness` (`0,022 → +0,075` at `viewUp < 0,24` and was added `camDist 8..22 м`).
  - Balanced filling of `wetPuddleMask` (`waterH = mix(0.22, 0.445, puddleLevel)`, `macro` `0,38`, `detail` `0,18`): between the puddles remain obvious islets of wet stone (~35–42 % of the area instead of continuous flooding).
- **`Jivat/shader/lighting/wet_surface.frag`:**
  - Added 8-Selective closeness check of the ground `ATEST`-grass `computeAtestFoliageProximity` (±1 along the axes ±2 diagonally, a depth window `|Δz| < 180 см` so that the top crowns of trees do not gave halos on the road behind) - performed only on pixels of puddles (`puddle > 0,01`), gently removes the mirror under bundles of grass, leaving a dark wet stone under them.
- **`Jivat/tests/taa_test.cpp`:**  `puddleDistanceFade` and `puddleRoughness` tests added to `wetnessMath()` (`12 895` checks, Mac and QQ Linux).

### Checks
- `gothic-taa-test`: `passed: true`, **12 895** (Mac Metal and Linux Vulkan).
- 1080p A/B on RTX 3080 (far angle port + 3×-crop, middle and close-up pier with grass, market area in a shower) the pixel ripples and the "flooded pier" effect disappeared completely, the near puddles (`0..18 м`) on the waterfront and the market square retained clear RT reflections.
- `scripts/island.sh`: passed (`strace`, 0 forbidden-way).
