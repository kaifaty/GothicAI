# Tail of 1 / Step 2 - Light of point lamps in volume fog (Volumetric Point Lights)

Date of study: 2026-12-01<br>
Branch: `feat/volumetric-lights`<br>
Plan: [docs/graphics-plan.md](../../../docs/graphics-plan.md) (Phase 2 / Recoil Order, Item 1 – "Lamps in the Air")<br>
 [reports/render-features/2026-11-15-night-interiors/README.md](../2026-11-15-night-interiors/README.md#3-lamps-in-the-air) (the step was delayed until rain/humidity and the decision on night haze/smoke of interiors; fluidly #1946 there is rain and humidity in the engine).

---

## 1. How it looks and works standard (with numbers)

### Physics of a single point lamp scattering in the air
- Along the camera beam $x(t) = O + t D$ radius $R$ spotlight $L$ (on the cut $[t_0, t_1]$, a single scattering of the scene with) a cut-off depth buffer is equal to:
  $$L_{\text{vol}} = \int_{t_0}^{t_1} \sigma_s(x)\, p(\cos\theta)\, V(x, L)\, C(x - L)\, E(x, L)\, dt$$
  where $\sigma_s$ - scattering factor environment ($\text{m}^{-1}$), $p(\cos\theta)$ phase function M + dust $V(x, L) \in \{0, 1\}$ - the visibility of the source (shadow from walls, columns, arches and NPC), $C$ - lamp mask (`cookie`), $E(x, L)$ - irradiation of the point source in units `light.frag`.
- **Equiangular sample (Kulla & Fajardo 2012, *Importance Sampling Techniques for Path Tracing in Participating Media*):**
  - A uniform march on $[t_0, t_1]$ loses accuracy near bright nucleus $1/d^2$ (sharp rings " fireflies).
  - Substitution $t(u) = t_{\text{closest}} + D \tan(\text{mix}(\theta_A, \theta_B, u))$ gives density $p(t) = \frac{D}{(\theta_B - \theta_A)\, d^2}$,  **analytically reduces the singularity $1/d^2$** point lamp: 8–10 stratified time-jitter steps under TAA give smoothness of 64+ uniform steps without a single firefly.
- **Two-petal phase function (Henyey–Greenstein):**
  - The direct halo of Mi around the lantern $g = 0{,}62$ (weight $0{,}65$) - soft warm halo when looking towards the fire.
  - Isotropic haze/dust $\frac{1}{4\pi}$ (weight $0{,}35$) Readable side rays of light (godrays) from openings, lattices of lamps and torches in the premises.
- **Density of the medium $\sigma_s$ the real world without ("a milky" day):**
  - **A clear day outdoors** (`sunDir.y > 0.25`, `fogSkyVis > 0.6`, dryly) $\sigma_s \approx 0{,}0015\ \text{m}^{-1}$ - the contribution of lamps is almost zero, a clear day frame does not get cloudy.
  - **Night and dusk outside** (`sunDir.y < 0.08`): phosphorus $\sigma_s \approx 0{,}014\ \text{m}^{-1}$ (range of visibility ~280 m) - soft warm glow around street lights, braziers and torches at the gate.
  - **Interiors with torches/fireplaces** (`scene.fogSkyVis < 0.5` — xardas Tower, Tavern, Huts, Caves:)Suspended Smoke and Dust of Medieval premises $\sigma_s \approx 0{,}012\ \text{m}^{-1}$ - readable volume light and column/arch shadows without whitening the room (additionally a soft `knee = 0.35` energy ceiling so that the 23 torch in Xardas Tower does not fold into white milk).
  - **Rain and damp air** (`rainIntensity`, `wetness` from #1946): drizzle and water suspension deepen $2{,}2\times$ (`~0.030 1/м` in rainfall) - expressive rain halos of street lights and roasting.

---

## 2. How the industry decides and what are the traps

| Approach | Pluses | Traps in Jivat |
|---|---|---|
| **A. 3D Froxel-net** (Wronski 2014 AC4, Hillaire 2015 Frostbite: 160×90×64) | One passage on all lamps, one environment with the sun | Rough pitch XY (~12 px) and Z (0,5–2 m) → **leakage thin-walled**; temporary re-projection of 3D voxels leaves **trail behind moving and flickering torches/fire arrows**; you need a new GPU cluster lamp and a 15–25 MB constant 3D-VRAM. |
| **B. Quarter-res lamp-volume level-march + depth-bilateral upsample** (path) | Completely reuses the ready-made `light.vert` + `cubeIbo` + `lightsSsbo` + `cookies`; **0 plume** flickering; fourth permit (art`640×360` with 1440p) + full-screen 3×3 joint-bilateral upsample with continuous subpixel Gaussian scales preserve 1-pixel silhouettes of columns, arches, counters and NPC; **0,000 ms** at 0 of visible lamps or `volfog off`. | Requires precise shadow at every step (otherwise light will seep through the wall), a retreat from the lantern's fittings and protection from the giant `R > 6,5 м` invisible ambient-fill lamps of Gothic 2 (`R^2/d^2`). |

### Key Traps and How We Avoid Them
1. **Light leaking through the walls** (lamp in the next room or behind the wall of the house):
   - **On RTX Vulkan (`RAY_QUERY`):** at each of the 8 steps of the equiangular march, we launch a 1 short  `rayQueryEXT` (`gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT`, `CM_Opaque`) shadow beam from a point in the air `samplePos` to `light.pos`! The lamp behind the brick wall gives exactly **0,000** leakage.
   - ** VSM without RT (`VIRTUAL_SHADOW`):** first, check if at least one of the 6 faces is highlighted in `pageTblOmni[lightId*6 + 0..5]` (if all 6 faces are empty, the lamp is completely hidden behind the walls and discarded entirely); on the highlighted edge read 1-selective depth from `vsm.pageData`, on the empty celestial face of the visible street lamp - openly (`1.0`).
   - **Without RT and VSM (Metal `-vsm 0`):**  `zbuffer` + soft screen test of the depth of the center of the lamp so that the lamps hidden behind the wall do not glow.
2. **Self-shading with lamp valve / brazier basket / torch pole:**
   - In `RAY_QUERY`, the shadow beam stops beyond `clamp(max(34.0, light.sourceSize * 1.25), 34.0, light.range * 0.25)` cm to `light.pos` (analogue to `[INTERNAL] vsmLampNearCm = 30 см` for VSM): the street lamp cell and the brazier basket never "extinguish" their own halo, and the pattern of the lantern grille is honestly drawn through the street lamp `cookieMask()`!
3. **Shifting auto exposure (`EyeAdaptation`):**
   - The `drawLightFog` passage is put **immediately after `drawEyeMeter` and before `drawTranslucent`** - the volumetric glow of lamps, like the flame of particles, does not distort the measurement of the illumination of the eye and does not darken the night street when approaching the lamp.
4. **Halo over the foreground with half-res apsemble:**
   - Full-screen `light_vol_apply.frag` uses **4- joint-bilateral upsample sampled at linear depth** (as in `ssao_blur`/`dof_composite`) – the dark column or silhouette of the hero in front of the flashlight keeps a clear edge without "draining" the glow.
5. **Flickering/noise on 8 steps:**
   - Equinoangular sampling + 64 phase IGN jitter (`scene.taaFrame & 63u`) + joint bilateral filter 3×3 in `light_vol_apply.frag` + the subsequent TAA give a perfectly smooth glow without grain and stripes.

---

## 3. What our engine and tools (code) and architecture plan can do

### Code-checked
- `Jivat/shader/lighting/light.vert`: already makes frustum-cull lamps on GPU, draws cubes on `Resources::cubeIbo()` and translates near-facing lamps to FSQ, transmitting `cenPosition (pos, range)`, `color`, `lightId`, `cookie`, `nearLimit`.
- `Jivat/common/graphics/lightgroup.h`: `LightSsbo` (48 B) already `pos`, `range`, `color`, `cookie`, `sourceSize`, `nearLimit`; `publishedCount()`  `publishedCookie(0..3)` is ready to read in the `Renderer`.
- `Jivat/common/graphics/renderer.cpp:1169-1190`:  `drawFog` → `drawEyeMeter` → `drawLightFog` (new) → `drawTranslucent` → `drawTaa`.
- `Jivat/common/graphics/wetness.h`: `wetness.state` (`rain`, `wetness`) already available directly to `Renderer`!
- `Jivat/common/graphics/sceneglobals.h` & `shader/scene.glsl`: `viewFlags2` has a free bit `0x4` (but for `light_vol`, a push constant without edits is sufficient `UboGlobal`!).

### New modules and management
- `Jivat/common/graphics/volumetriclights.h`: clean settings, calculation of the density of the medium (`computeDensity(sunY, fogSkyVis, rain, wetness)`), flag parsing, `Push`-structure for `light_vol` and `light_vol_apply`, equal-angle mathematics (mirror for unit tests).
- `Jivat/shader/lighting/light_vol.frag` ( `light_vol_rt.frag.sprv`, `light_vol_vsm.frag.sprv`, `light_vol.frag.sprv`) — half-res additive march by lamp (volumes reuses `light.vert`).
- `Jivat/shader/lighting/light_vol_apply.frag` — full-screen depth-bilateral upsample + soft energy ceiling (`volKnee`) `sceneLinear`.
- Management:
  - `[INTERNAL] volumetricLights=1` (default-on), `JIVAT_VOLUMETRIC_LIGHTS=0|1`.
  - Stand team (`bench`): `volfog <off|on|default|density>` (allows instant A/B pairs `volfog off` | `volfog on` in one frame).

### Acceptance procedure
1. **Unit tests** (`gothic-taa-test`): density of the medium (day/night/interior/rain), phase function Henyey–Greenstein (normalization and peak), equiangular sampling and integral without singularity, key parsing.
2. **Visual pairings A/B in 1080p on RTX 3080 + 2× crops:**
   - **Market Square at night (dry and rainfall):** `volfog off` | `volfog on` — warm halos of lanterns, reinforcement in the rain, clear silhouettes of paladins / counters without leaking to the foreground.
   - **Night Harbor roasts (and lanterns of the embankment):** `volfog off` | `volfog on`.
   - **Xardas Tower (23 torch):** `volfog off` | `volfog on` — warm haze and rays around the columns, without "white milk" and burnout.
   - **Controlling the absence of leakage through walls:** dark street outside of illuminated house / closed corner behind wall with torch - `0` leaking light through brick wall.
   - **Day control noon (on the market):** `volfog off` vs `volfog on` — (`mean_diff < 0.5`), a clear day does not become cloudy.
3. **Measurement of GPU price in 2560×1440 by RTX 3080 (`quiet`, `JIVAT_ENABLE_FRAME_PROFILE=ON`):**  **`≤ +0,6 мс`** GPU at night market and Xardas Tower, **`≈ 0,0 мс`** at `volfog off`.
4. **Platform validation (`scripts/island.sh`), `debt.py`, `engine_layers.py`, CI  GitHub.**

---

## 4. Results of implementation, audit and measurement (2026-12-01)

### Journal of Circles (diagnostics of causes by rules `AGENTS.md`)
1. ** 1 (half-res + RT 8 steps):**
   - **Cause of 1 (the washing of the Xardas Tower and the bluish haze in the corridor):** in the original `NEWWORLD.ZEN` in the rooms are large invisible filling `zCVobLight` (`R = 12–25 м`, cold gray-blue color). The `1 / (d/R)^2 = R^2 / d^2` formula inflated them into **~46×** stronger than real torches (`Xardas Room` `mean_dl = +15,26`, 93,9 % of the frame).
   - ** 2 (wide haze on dark walls of the market):**  `(1 - (d/R)^2)^2` 's decline kept 56 % brightness on `0,5·R`, and incomplete pruning did not give a pivot contrast to dark masonry.
   - **Cause 3 (harbour angle):** the chosen coordinate looked into the stone wall.
2. ** 2 (Circle Physics and Calibration):**
   - Normed `refR = min(R, 600 см)` + soft core `coreCm = max(44, 3·srcCm)` + linear-square decline `(1 - d/R)^2` + weakening Baer-Lambert `exp(-sigma_ext·(t + d))` + `sourceWeight(color, R)` for large cold/bleached fill-Lamp (`R > 6,5 м`, without affecting torches, lanterns, fires and bright magic) + accurate LWC-scan (`viewProjectLwcInv + push.origin`) + neat interior density (`0,42×`) and amplification in the rain (`+1,45×`).
   - Visually, all 6 scenes (including the verified angle of the port tavern and the alley with lanterns) became clean  **measurement of GPU  2560×1440 (`quiet`)** showed the price of `LightFog-march = 2,727 мс` in the market and **`9,756 мс`** in the Xardas Tower (half-res × 8 RT-ray x 23 lamps, including those hidden behind walls).
3. ** 3 (quarter-res + 6 steps + VSM omni priority with instant cut-off `anyFace == 0`):**
   - `sky.volLight` a the fourth permit is given (`(w+3)/4 × (h+3)/4`, `640×360` with 1440p) s 6 equiangular steps, continuous subpixel Gaussian steps  3×3 joint-bilateral `light_vol_apply.frag` full-screen weights and `light_vol_vsm.frag` priority when enabled VSM (`pageTblOmni` throws the lamps hidden behind the walls before the cycle; `light_vol_rt.frag` it is a backup route for `-vsm 0`).
   - **Acceleration of `LightFog-march` in 23,7× in the market and 38,7× in the Xardas Tower.** However, an honest audit of the full frames revealed 3 residual visual problems:
     1. In the base `FIRETREE_LAMP.ZEN`, the `FIRESMALL` point of light is shifted to **`−85 см` below-fire** – the halo hung in the middle of the wooden pole.
     2. In `NEWWORLD/vobs.json`, the tower of Xardas is **35+ unseen static fake -GI lamps** (`col=[72,88,91]`, `NW_STANDART_DARKBLUE`, `DEMONTOWER_LIGHT_02`, `is_static=true, ani=0`, radii `200–1000 см`) - they gave a cold blue-gray raid in the arch and on the puppets.
     3. The wide isotropic fraction (`0,35`, `g = 0,60`) over dark walls after AgX read as a slightly dusty brown coating.
4. **Circle 4 (final: flame binding + weeding out static 2002 fills + collected golden halo Mi):**
   - V 2 slot-free `LightSsbo` (`padding[2]`size 48 B unchanged) added `volScale` and `volOffsetY` (`scene.glsl`, `lightgroup.{h,cpp}`, `voblight.cpp`):
     - `VobLight` for daughter lamps of the lamp moved downwards (`15 < dy < 140 см`, incl. `FIRETREE_LAMP.ZEN` `+84,92 см`) transmits `volOffsetY = dy` by binding the center of the volumetric halo **strictly to the flame inside the lamp cell** (`delta_y`: `+104 px → −26 px`).
     - `LightGroup::add(VLight)` via `VolumetricLights::vobLightVolScale()` stake `volScale = 0` static unanimated fillers without `cookie`/`flicker`/PFX- children and no saturated magic – all 35+ cold fake -GI lamps of Xardas Tower are discarded in the first line of the shader.
   - The collected phase of Mi `g = 0,74` (80 % straight halo + 20 % haze), the cubic decline of `(1 − d/R)³` in a dry night (smoothly opens to `(1 − d/R)²` in rain) preservation of warm chromium (`1,18×`) in front of AgX – a pure glowing golden halo around the flame without a brown veil on dark walls and a 0 blue plaque in the Xardas Tower.

### Pixel metrics (1080p, RTX 3080, final lap 4, OFF → ON)
| Scene | `mean\|d\|` | `p95` | `p99` | `mean_dl` | `hue (R,G,B)` |  2 x audit observations |
|---|---:|---:|---:|---:|---|---|
| Market Night (dryly) | `1,63` | `7,0` | `25,0` | `+0,90` | `(18,9, 9,2, 3,9)` | Pure golden halo strictly around the flame cage of all 4 lanterns; darkwall; 0 slouching |
| Market Rain (rainfall) | `3,25` | `17,0` | `51,0` | `+3,38` | `(19,9, 12,5, 6,3)` | Expressive golden rain haze ( **3,8×** amplification) around the flames above wet pavers and RT puddles |
| Market Noon (day-to-day) | `1,06` | `4,0` | `11,0` | `+0,03` | — | Clear day unchanged (delta – NPC/leaf movement) |
| Harbour Night (tavern) | `1,08` | `4,0` | `21,0` | `+0,37` | `(18,8, 9,5, 7,3)` | Hare is strictly on the flames of near and far lanterns in the alley; **0,00 leakage** through the walls of the tavern at the open door |
| Xardas Room (23 torch) | `1,57` | `7,0` | `18,0` | `+0,80` | — | Cold gray-blue haze from 35 static fake -GI lamps completely removed; stone, moss and musicite retain the contrast |
| Xardas Arch (stone-arch) | `0,85` | `4,0` | `12,0` | `−0,48` | — | Blue raid in the opening completely removed; **0,00 leakage** stonewall |

### Price GPU on RTX 3080 (2560×1440, `quiet` exclusive, `JIVAT_GPU_PASSES=1`)
| Scene (2560×1440) | `LightFog-march` p50 | `LightFog-apply` p50 | Summarized `LightFog` |
|---|---:|---:|---:|
| **Khorinis Market Night** | **`0,099 мс`** | `0,127 мс` | **`0,226 мс`** |
| **Xardas Tower (23 torch)** | **`0,113 мс`** | `0,127 мс` | **`0,240 мс`** (in 86× faster than a rough half-res RT!) |

### Checks
- `gothic-taa-test`: **12 809 check-ups passed** (macOS Metal and Linux Vulkan).
- `scripts/island.sh`: **passed** (`passed: true`, 835  1 488 tracks under `strace`, 0 prohibited tracks).
- `scripts/debt.py check --base origin/main` and `scripts/engine_layers.py check --base origin/main`: **0 breach**.

## Shared fog grid

### How it works now

The fallback quarter-resolution lamp pass limits normalization when the 3×3 kernel has little depth support. Sky and solid samples never substitute for each other. An isolated foreground pixel can lose valid haze in front of it when all nine anchors lie behind it. The grid path instead samples the cumulative light at each full-resolution pixel's own depth.

With `JIVAT_FOG_GRID` unset or empty, the renderer uses compact (160×90×128) when VSM and radial fog are enabled and the GPU supports RGBA16F storage and sampling plus 16 KiB of shared memory. Otherwise it keeps the previous fog and lamp passes. Metal defaults to VSM off. Changing VSM or radial fog reevaluates the automatic selection and resets history when the layout changes.

Set `JIVAT_FOG_GRID=0` before launch to keep the previous path. Explicit `compact` or `quality` (256×144×128) requires the grid prerequisites. An invalid mode or an unsupported forced grid raises an error. The volumetric light switch still controls lamp scattering. The reference is [Epic's description of volumetric fog](https://dev.epicgames.com/documentation/unreal-engine/volumetric-fog-in-unreal-engine). Only the lamp volume uses temporal history.

`Renderer::resetSkyFog` allocates aligned volumes for direct sunlight, multiple scattering with transmittance and lamp radiance. Each slice ends at the square of its normalized index. The atmosphere integrates first. The grid uses 64 solar intervals along the visible ray in two stacked R32U planes. The fallback path keeps 32 intervals in one plane. Each grid sample stays within its interval. The composite reads cumulative scattering at the far boundary of each run, including the final interval. Translucent surfaces use both planes for their average sky visibility. Materials, particles and waterfalls use the same depth mapping.

The grid can fill a lit mask directly when the cleared shadow map and both endpoint depths guarantee a lit segment. For uniform masks the composite reads the end of the cumulative volume once, unless clouds can modulate the two halves differently. Mixed visibility keeps all transitions. The epipolar pass packs each 32-bit mask separately and groups four independent depth reads without dropping samples.

After exposure metering, `light_grid.comp` intersects each column with lamp spheres in world centimetres and samples overlapping cells with omni shadows and cookies. It uses atmospheric transmittance along the view ray and local extinction on the lamp segment. The lamp volume replaces the old march and composites once. The existing surface-lighting and transparency order remains unchanged. Each 8×8 tile filters the published light spheres against four side planes, the depth range, fog weight and allocated shadow faces. A shared list stores up to 256 indices and conservative masks for eight depth blocks. On overflow the tile examines the full list. Empty tiles clear their output, empty blocks carry the integral forward. Each column still tests the exact ray interval.

At a stationary unjittered camera, short intervals away from a source can share a scattering evaluation. Both shadow taps must be lit, and masked lights always keep individual samples. Successive frames alternate the sample and blend 45% of the previous cumulative light only where the channels agree within 16% of the current result. The previous RGBA16F volume costs 14.06 MiB in compact mode and 36 MiB in quality mode. Camera movement, cuts, a skipped pass or a density change restart full sampling. This is a fixed-view optimization. A moving view still benefits from tile and block culling.

Compact reduces the column count by 61% and retains depth resolution. The first compact version took 5.08–7.53 ms for all fog passes on an RTX 3080 at 1440p. Lamp integration dominated.

In grid mode, fog_view_lut.comp adds low-altitude Mie scattering when the sun is low. The morning maximum extinction is 0.00165 per metre, the evening maximum 0.00085 before weather scaling. Altitude is relative to world zero, with a 32 m half-height above 32 m. This approximates a ground layer without terrain data. It tapers off at 120–320 m along the view ray. The added extinction uses physical metres despite the 50x atmospheric distance scale. Direct and multiple scattering share transmittance. There is no separate map for local humidity or terrain height.

At night the shared grid applies atmospheric transmittance to the sky. The moon uses the same fixed direction as the cloud pass. Its diffuse contribution scales with lost transmittance, cloud cover during storms and available sky visibility. This calculation runs after converting from solar units to preserve dim light. It approximates a uniform incident field, without a separate lunar shadow map. The material and waterfall passes use their own depth.

The night layer has a 9 m half-height above 2 m and tapers from 18 to 100 m along the view ray. Three warped waves move about 0.19 m/s in world space with the material clock. Low ground receives more mist below 1 m world elevation. This assumes a coastal plain and does not follow hills. The existing WaterShore map adds mist within 1.9 m of the water surface and fades out towards the edge of its window. When the map is inactive only the elevation approximation remains. Lamps use the same variations for scattering and attenuation along the source segment, with a gentler falloff at night.

The moon tint is close to neutral at nearly unchanged luminance. With volumetric clouds enabled, stars lose contrast as the grid transmittance drops below 0.70, vanishing below 0.12. This additional fade only affects the separate star layer. The default grid night layer is light. For a dense test use `volfog on 6`. Values above one add 0.0115 per metre per unit at full night as well as increasing lamp scattering. Use `volfog default` to restore normal density. Set `JIVAT_FOG_GRID=0` before launch to disable the grid.

### Plan and log

The Mac audit used the older harbour layer with both lamps 59 cm above their emitters. The [corrected placements](../../../data/content/world/NEWWORLD/vobs.d/harbour-motion.json) from d074b3961 align XZ, raise each lamp 25 cm and set source_cm to 50. Only those two light records changed in the working installation. Keep the existing acceptance of the smoke effects. The corrected lamps await visual review.

Compare the original, corrected, quality and compact variants on the same GPU in 1440p. Keep the corrected content fixed after the baseline. Use the same camera motion and weather at the harbour, tavern, forest, window and grille. Check narrow silhouettes, smoke, the horizon, sudden exposure changes and moving occluders. Use a separate capture-free run after warmup. Compare median and p95 of per-frame summed fog and lamp GPU times, whole-frame time and peak memory. Keep async compute settings identical and verify timer coverage. The historical two-pass lamp timing excludes atmospheric work.


The atmosphere comparison uses the same compact grid before and after the change. Inspect low sun through foliage, haze over the slope and gaps in cloud cover at fixed times. Check that the view stays readable near the camera. Measure the fog passes in a separate capture-free run and verify the standalone island. The quarter-resolution renderer remains the control.


Night harbour comparison: repeat the same dry 23:00 cameras and lamp settings at 1, 3 and 6 where available, including the distant shot after extinguishing the carried torch. Inspect the flame, its halo, the crane and roof silhouettes and the sky above them. Check for loss of contrast in the near wall and visible repetition in the fog. The dense setting is a test override.


Silver mist pass. Compare the same 36 harbour frames against the previous moonlight pass. Check the RGB spread and brightness in distant fog away from the braziers, the torch outline and the lit stone. Hold the pier camera still to inspect the drift and compare the waterfront at two times. Keep all extra shots after the paired sequence.


Tile and temporal comparison. Reuse the two passes through eight scenes from the 1440p RTX 3080 benchmark, including dense fog as a separate case. Compare GPU time for all fog markers, local lights, whole frames and frame intervals. The working goal is 1.5 ms for fog. Check the original night harbour cameras, moving mist, camera changes and extinction of the carried torch against the previous grid. Run the standalone island separately.

Fog spikes and strand color. Inspect the distribution of individual passes and both route directions separately, including the fraction over 1.5 ms. Retain all scheduled GPU delays in the reported times. Repeat the same torch, mist and sunlight shots. Compare the head against both the earlier correct color and the white-hair capture. The hair ramp is a direct shader input outside the mesh streaming demand system. Exercise it with zero texture budget in `gothic-material-texture-test`.

Compact default. Verify a launch with the grid variable absent and check the 160×90×128 log entry and lamp pass. Run `gothic-taa-test` for the default, fallback and override selection and the standalone island for platform compatibility.
