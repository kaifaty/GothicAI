# Stage 2Rivers, mountain streams and progressive 2.5D-flow around the player (`RiverFlow`)

Date of study: 2026-12-03.
Branch: `feat/river-flow`.
Related Plan: [docs/graphics-plan.md](../../../docs/graphics-plan.md) ("Rivers and Falls - Stage 2").

## 1. How it looks and works in nature standard (with numbers)

1. **Current speed and channel gradient:**
   - Calm plain river (Monastic river in Khorinis): `0.5–1.2 м/с`, soft longitudinal ripples, clear reflections of the sky and banks, local storms only at the bridge supports and coastal stones.
   - Mountain river with rolls (gorge from the second waterfall to the Onara valley, slope `5–35°`): `1.8–4.5 м/с`, longitudinally elongated threads of the current, white lace foam of rapids at inflections of slope (`slope > 0.16`) and in narrowing of the channel.
   - Rocky mountain stream (cascade from the lake near the tower of Xardas to the lower waterfall, `~15 м` drop): a thin layer of fast water `5–25 см` on top of wet dark stones; stone darkens and shines (`roughness 0.08–0.16`), at drops (`slope > 0.22`) water foams into white streaks, repeating the relief of the stones.
2. **Flowing obstacles and the kilvater of actors:**
   - The flow, meeting a boulder or a shore ledge, is slowed down on the windward side (forming a raised "cushion" - bow wave and white foam at the junction) and accelerates along the sides along the tangent, leaving behind the stone a V-shaped trace and foam swirls.
   - A person/being moving in water walking (for a wagon `1.2–2.0 м/с`jog `3.5–5.5 м/с`,swimming `1.5 м/с`) creates a physical V-kelvin-shaped kilvater (half-angle `~19.5°` deep water wider in shallow waters), concentric circles of steps (phase velocity of gravitational waves `c ≈ 1.1–1.5 м/с`) and a plume of bubbles, which **downstream** with river speed `v_flow`.
3. **Attenuation and wave scale:**
   - Gravitational waves in shallow water with a length of `0.25–1.5 м` fade away `2–4 с`; at the boundary of the simulation window, waves must be absorbed without reflex (sponge layer), and from real shores and boulders must be reflected (Neumann boundary condition `∂h/∂n = 0`).

## 2. How to do it in modern games and the main traps

Discussing Real Production Systems (*Red Dead Redemption 2*, *God of War Ragnarök*, *Far Cry 5*, *Ghost of Tsushima*, *Uncharted 4*):

- **Two-phase flow card (Flow Map, LOD 1):** instead of a single UV scrolling (the "crawling rubber carpet" effect), the surface is sampled twice with a phase shift by half-cycle (`frac(t)`, `frac(t + 0.5)`) and a triangular interpolation of `abs(2*phase - 1)`, with the `(vx, vz)` speed vectors locally bending the shores and stones.
- **Cascade 2.5DSimulation in the window around the player (LOD 0):** 2D-the solver of the wave equation with advection on the field of flow (`256×256` in the `32×32 м`, `12.5 см/тексель` window) is considered to be `< 0.10 мс` on GPU and gives live reflected waves, boulders and kilvaters of all actors in the water. This is the optimal step of progressive LOD over `mainWater`:  `> 16 м` is an analytical flow card LOD 1, inside `0–16 м` smoothly 2.5D-simulation LOD 0.

**Traps that you need to avoid immediately:**
1. **"Crawling Carpet" and Pulsing Phase:** if the cycle is too short or the speed is not normalized, the texture noticeably "breathes". Solution: `T = 2.4 с` cycle + space phase shift from noise (flow-jitter) + use of a seamless curl card `waterfallFluidTex` (`1024²`) rather than low-frequency noise.
2. **Floating net (clipmap swimming):** shifting 2.5D- simulations on fractional size of the camera, bilinear reproduction each frame blurs the waves into porridge. Solution: hard binding of origin window to whole texels (`12.5 см`) and integer `texelFetch` transfer to `(shiftX, shiftZ)` without filtering.
3. **Reflection from the edge of the simulation window:** without absorbing zone, waves bounce off the square boundary `32×32 м`. Solution: `16 px` (`2 м`) at the edges + smooth radial weight attenuation LOD 0 in the range `11.5–15.0 м`.
4. **Insecurity CFL:** wave equation explodes when `c * dt / dx > 0.707`. Solution: fixed substeps (`dt_sub <= 0.008 с`, `c = 140 см/с`, `dx = 12.5 см` → `0.09` Courant number, plus soft `clamp(h, -18, 18)` height limit and damping).
5. **False circles from actors on the bridge:** NPC, going over the bridge over the Monastyrskaya river, 2D XZ is over "the water". Solution: Inject the actor's pulse only if his height of the legs `pos.y` falls into the `[waterY - 190 см, waterY + 35 см]` corridor, calculated from the real height of the water cell.
6. **The rupture of the earth on the mountain stream of Gothic II:** attempting to translate `NW_NATURE_SMALL_STREAM_01` into a transparent pass `Material::Water` will leave a hole in the (sky details below).

## 3. Audit of Gothic II data and engine capabilities

### Inventory of rivers and streams in `NEWWORLD` (by base bucks `~/.cache/gothic-ai/base`)
- **`NW_MISC_SWAMPWATER_01_SEA_01`** (`MaterialGroup::WATER`, `wave_mode=0`, `ani=[0,0]`): the main current mountain river in the `5_-4`, `6_-4`, `6_-3`, `7_-3` — **`360` tilt-triangle** (`slope = 0.02..0.71`),  `Y = 2817` → `2545` → `1397` in the Onara/Sekoba Valley (`6_-2`, `7_-2`, `8_-2`).
- **`NW_MISC_SWAMPWATER_SEA_01`** (`MaterialGroup::WATER`): inland Lakes (at the `4_-4` `Y=3978`,  `7_5..9_5` `Y=6475`) trolls and flat **monastery** (`6_2..11_2` on `Y=3142`, where the flow is defined by connectivity and longitudinal gradient / shores).
- **`NW_WATER_LAKE01__OCEAN_CLOSE_01`** (`MaterialGroup::WATER`, `wave_mode=1`, `wave_max_amplitude=30`). The open sea and Khorinis harbor (`Y ≈ -702..0`) **must stay calm** (`riverSpeed = 0`). Avoid spurious river currents while preserving the ripples the player makes when swimming in the harbor.
- **`NW_NATURE_SMALL_STREAM_01`** (`MaterialGroup::EARTH`, `alpha_func=1 Solid`, `texture_anim_map_dir=[0.0001, 0]`): **`981` triangle**  `4_-4` (`Y=4210..3966`) → `5_-4` (`Y=4144..2645`, difference `15 м`, `slope=0.43..0.81`) → `6_-4` (`Y=2875..2639`) → `6_-3` (`Y=2733..2473`) → `7_-3` (`Y=2610..2300`).
  - **Critical beam test in `6_-3.glb`:**  `0 из 30` random triangles `NW_NATURE_SMALL_STREAM_01` have opaque ground below. This stuff **is the very surface of the landscape**.
  - **Conclusion:** we leave `NW_NATURE_SMALL_STREAM_01` opaque in `GBuffer`, tagging the batch with a `BK2_STREAM_BED` bit in the free `Bucket::extraFlags` slot (formerly `landscapePad1`, the size of `Bucket == 160 B` does not change). In `mainGBuffer`, when `VF2_RIVER_FLOW` is turned on, we add two-phase descending normals of the water film on the slope of `-normal.xz`, the effect of wet dark stone low roughness (`roughness 0.08..0.16`, which automatically includes honest RT reflections in `SurfaceRefl` and sparkles of the sun!) and lace foam of rapids on steep steps (`slope > 0.20`).
- **`OLDWORLD` and `ADDONWORLD`:** `OWODWAT_A0` (rivers of the Rudnikov)Valley, `SWAMP_A0` and `NW_WATER_LAKE01_A0` with nonzero `texAniMapDir=[0.0001, 0]` - are automatically picked up by the extractor of the current from the slope and `texAniMapDir`.

### Architecture and slots in the engine (pure layer `platform`, 0 bytes of assets in the engine git)
- **Switches:** `[INTERNAL] riverFlow=1|0` (default `1`), `JIVAT_RIVER_FLOW=0|1`, Testbench `river on|off|default`.
- **Free slots:**
  - `SceneDesc::viewFlags2`: `VF2_RIVER_FLOW = 0x200`.
  - `SceneDesc`: `vec4 riverFlow` (`xy: originXZ cm, z: 1/9600, w: active`) and `vec4 riverSim` (`xy: originXZ cm, z: 1/3200, w: active`).
  - `materials_common.glsl` (`WATER`-only): `L_RiverFlow = 23` (`128×128 RGBA8`), `L_RiverSim = 24` (`256×256 RGBA16F`).
  - `Bucket`: renamed `landscapePad1 → extraFlags`, the `BK2_STREAM_BED = 0x1u` (`sizeof(Bucket)` still `160 B`).
  - Reuse of already-linked `WATER` procedure-card `L_WaterfallFluid = 28` and `L_WaterfallFoam = 29` (`1024×1024`).
- **Module `Jivat/common/graphics/riverflow.{h,cpp}` (`RiverSystem`):**
  - Collects in `addChunk`/`dropChunk`/`addPackedMesh` (near `WaterShore` and `WaterfallSystem`) water triangles, stream streams and water-crossing obstacles (boulders, bridge supports, steep banks).
  - Builds **LOD 1 `128×128 RGBA8` (`96×96 м`, `0.75 м/тексель`)** on CPU when the `>= 9 м` camera is shifted or the chunks are changed:
    - `R, G`: encoded flow rate `(vx, vz) ∈ [-6, +6] м/с` (`0.5 + v / 12.0`) extracted from triangle slope (`-normal.xz`), `texAniMapDir` and flow diffusion to adjacent gently gently stretched rivers (4 iterations of smoothing + tangential flowing of obstacles). The ocean/sea (`OCEAN`) has zero current.
    - `B`: intensity of `rapids ∈ [0, 1]` (rapids and burrows sharp slope + windward edges of boulders / banks).
    - `A`:  `openWater ∈ [0, 1]` (`0` on land and boulders, `1` in the depth of the bed - sets the boundaries of reflection for LOD 0 and flowing).
  - Keep it on CPU net `waterY[128*128]` (64 CB) for accurate high-altitude filtration of actors (`pos.y ∈ [waterY - 190, waterY + 35]`).
  - Manages **LOD 0 `256×256 RGBA16F` (`32×32 м`, `12.5 см/тексель`)** ping-pong `StorageImage` + UBO/SSBO to `16` of the nearest cast (`ActorWake`: `posX, posZ, radius, splash`, `velX, velZ, speed, active`).
  - **Zero price away from the water:** if window-wise `40 м` there is no water around the (chamber `riverFlow=0`), `RiverSim` compute Pass is not launched (`0.000 ms`, `0 B` VRAM under ping-pong buffers).
- **Compute-shader `Jivat/shader/water/river_sim.comp`:**
  - Executed in `Renderer::prepareRivers` before `drawGWater` (1–2 CFL stable substeps).
  - Channels `RGBA16F`: `R = height h (cm)`, `G = velocity dh/dt (cm/s)`, `B = advected foam & wake trail [0..1]`, `A = obstacle/bank mask [0..1]`.
  - Integer shift transfer origin, height/speed/foam advection along `(vx, vz)`, wave reflection from shores and boulders, windward storm + V trail behind stones, absorbing `16 px` frame, live pulses and plumes from the hero and NPC.
- **Shayder `Jivat/shader/water/river_flow.glsl`:**
  - Integrated into `mainWater` (`main.frag`) and `water_reflection_apply.frag` (`VF2_RIVER_FLOW` includes `reflMask` foam mask).
  - Two-phase flow normal (`waterfallFluidTex`) and lace foam (`waterfallFoamTex`) in flowing rivers + seamless radial mixing of height gradients `riverSimTex.r` and plumes of `riverSimTex.b` foam in the zone LOD 0 (`0..15 м`).

## 4. Acceptance Plan (which we check before PR)

1. **Unit tests (`gothic-taa-test`, group `riverFlowMath`):**
   - scraping (`ini`, `JIVAT_RIVER_FLOW`, `bench`);
   - classification `isStreamBed` / `isOceanWater`;
   - extraction of the downward flow vector from the inclined triangle and zero velocity for the ocean;
   -  origin integer snapping for LOD 1 (`100 см`) and LOD 0 (`12.5 см`);
   - flowing of obstacles in `rasterizeFlowField` and high-altitude filtration of actors (vs bridge ford);
   - check the number of the Courant (CFL stability).
2. **Visual acceptance on Ryzen RTX 3080 (1080p A/B `river off` vs `river on` + live MP4 clips):**
   -  `NW_NATURE_SMALL_STREAM_01` (`5_-4` / `6_-3`): A/B + live clip `gorge_stream_live.mp4` (check: no holes in the ground, you can see the live flow of the film on the stones, wet shine and foam on the gradients).
   -  `NW_MISC_SWAMPWATER_01_SEA_01` (`6_-3` / `7_-3`): A/B + live clip `mountain_river_live.mp4` (visibly directed downhill stream, white rapids, streamlined banks/stones).
   - The hero walks / runs on water: live video `hero_wade_live.mp4` (apparently divergent circles, V-shaped kilvater, foam demolition by the current, the absence of "floating" the grid when the camera moves).
   - Control of calm water and land: Monastery River (`6_2..8_2`) and Khorinis Harbour (the sea remains calm, on land zero artifacts).
3. **Measurement of GPU time (`2560×1440`, `quiet`  RTX 3080, `JIVAT_GPU_PASSES=1`):**
   - Separately on a mountain river, on a hero in the water and at a land/harbour checkpoint (`RiverSim = 0.000 ms` far from the water; water-budget `<= 0.25 ms`).
4. **Mandatory `platform` Layer Checks:** `scripts/island.sh`, `engine_layers.py`, `debt.py`, `check.py run --all`, `commit_identity.py`, `large_files.py`, 4/4 CI.

## 5. Implementation and acceptance outcomes (2026-12-03)

### Clarifications from the visual circles (Round 1–5, 1080p RTX 3080)
1. **Flow field resolution LOD 1 (`0,75 м/тексель`, `96×96 м` window, shift reassembly `>= 9 м`):** increased from `1,0 м/тексель` and the threshold of the obstacle protrusion raised to `+35 см` with protection of narrow sloped channels from self-blocking by overhanging banks (with full preservation of the lock and tangent flow of isolated boulders inside the bed - covered with unit tests in the `riverFlowMath`).
2. **Separation of the `WATER` and coasts `NW_NATURE_SMALL_STREAM_01`:** coastal triangles `NW_NATURE_SMALL_STREAM_01` are excluded from the field of water velocities (so that the counter normals of the V-shaped shores do not zero out the longitudinal current) and shade directly into `GBuffer` via `BK2_STREAM_BED` (`applyStreamBedFlow` in the water `river_flow.glsl`).
3. **Suppression of sea surf on current rivers (`main.frag`):** `shoreFoam` loosen `88 %` non-zero `riverFlowMask`, removing static whites Voronoi-stains `WaterShore` in shallow mountain streams and giving way to directional flow and lace river foam.
4. **Kilvater lace foam (`river_flow.glsl` / `river_sim.comp`):** the foam of the trail is broken by a two-frequency `waterfallFoamTex` without a solid substrate, giving an organic plume of bubbles and a clear V-shaped Kelvin kilvater with a reflection of the sky and piles.
5. **Switching reassembly `river off -> on`:** `RiverSystem::update` resets `hasBuilt = false` when disabled so that re-energizing on-site instantly rebuilds LOD 1 and LOD 0.
6. **Audit of wide fast rivers `OLDWORLD` (`3_1`, `2_0`, `3_2`) and lakes under waterfalls (`4_-4`, `6_-5`) (Round 6–8):**
   - Fixed decompression of the tangent normal `waterfallFluidTex` in `river_flow.glsl` (`.gb → .ba`: the `.g` channel stored a scalar foam mask and skewed the normal / bottom washing) a the rapid foam formula is translated into high contrast lace (`foamLace.r * streakMod(fluidStr.g)`), removing milk pouring on steep `slope 0,21..0,28` rapids and preserving `65–80 %` of pure clear water.
   - Active waterfall bowls (`WaterfallSystem::plungeZones/plungeDirs`, to 4 pcs.) connected via `RiverSystem::setPlunges` (`MaxSimSources = 20`) straight-up 2.5D GPU-solar `river_sim.comp`: the falling water mass excites chaotic multidirectional 2.5Dwaves and radial outflow flow, physically carrying bubble foam along the lake to the shores; in `water_shore.glsl` removed flat matte pouring of the impact bowl (`coreEnv = exp(-rW² * 3,8)`).
7. **Upgrading the waterfall splash (Round 9, as noted by the user):**
   -  `waterfall_sim.comp`, `waterfall_particles.vert` and `waterfall_particles.frag` remove large opaque oval "pictures" `kind == 1` (previously 65 % of water bounces were stretched to `5×` with `alpha ≤ 0,82`): 68 % of the rebounds are translated into volumetric 6-way FLIP surge near the bottom (`kind == 2`), the remaining 32 % `kind == 1` is rewritten into a translucent scattering of tiny microdrops with individual UV rotation and a soft spray veil (`alpha ≤ 0,42`, stretching `≤ 1,8×`).

### Measurement of GPU (`2560×1440`, `quiet` exclusive by Ryzen RTX 3080, `JIVAT_GPU_PASSES=1`)

| Scene (`275–532` frames per segment) | `RiverSim` (ms) | `GWater` (ms) | `GBuffer` (ms) | `Reflections-apply` (ms) | `TOTAL GPU` p50 (ms) | Δ `TOTAL GPU` |
|---|---:|---:|---:|---:|---:|---:|
| Mountain river `7_-3` (`river off`) | — | 0,156 | 0,386 | 0,084 | 8,393 (119 FPS) | — |
| Mountain river `7_-3` (`river on`) | **0,011** | 0,183 (+0,027) | 0,392 (+0,006) | 0,095 (+0,011) | 8,334 (120 FPS) | −0,059 ms (straight passages **+0,055 ms**) |
| A hero's harbour swim (`river off`) | — | 1,906 | 0,184 | 0,176 | 8,913 (112 FPS) | — |
| A hero's harbour swim (`river on`) | **0,009** | 2,000 (+0,094) | 0,185 (+0,001) | 0,183 (+0,007) | 9,059 (110 FPS) | **+0,146 ms** |
| Khorinis' `> 40 м` Market from Water (`river off`) | — | 0,001 | 0,172 | 0,076 | 5,541 (181 FPS) | — |
| Khorinis' `> 40 м` Market from Water (`river on`) | **0,000** | 0,001 (+0,000) | 0,173 (+0,001) | 0,075 (−0,001) | 5,518 (181 FPS) | **−0,023 ms** (noise, `0 Б` VRAM) |

### Checks
- `gothic-taa-test` (`riverFlowMath`): **13 209** checks, passed (Linux RTX 3080).
- `scripts/engine_layers.py`: `0` stratification `platform` (`engine-platform-link: 25/25`).
- `scripts/debt.py check --base origin/main`: passed (0 growth of tech debt).
- `scripts/large_files.py check` and `scripts/check.py run --all`: **40 passed**.
- `scripts/island.sh`: passed (**835 check-up**, `1 495` paths `strace`, `0` prohibited).
