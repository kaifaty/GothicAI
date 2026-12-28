# Reflections of the environment (hybrid SSR → RT and samples GI)

2026-11-30.  2 of Group A ("Significantly Immediately") [`docs/graphics-plan.md`](../../../docs/graphics-plan.md). The goal is to give honest reflections of the surroundings to the water (including indoors, boilers and under piers) and its PBR materials metal, (metal, and water armor, glass, wet stone,)based on the already working RTX ray scene (`RtScene::tlas`), lamp tree (`lightsTree.bvh`) and GI samples (`probesLighting`).

## 1. How it looks and works in practice - a standard with numbers

- **Water (`IOR = 1.333`, `F0 = 0.0204`):** when viewed from above, reflects ≈2 %, at sliding angles `70–85°` — `13–65 %`. On the street in the water read buildings, rocks, piers, trees and torches without a "cliff" at the edge of the frame; in a cave, tavern, boiler or under a pier, water reflects the ceiling, walls and fire — **day-sky**.
- **Metal and armor (`metallic = 0.5–1.0`, `F0 = albedo`):** according to the measurements of the market set ([`2026-10-21-rough-specular`](../../engine/2026-10-21-rough-specular/README.md)), blades, shield and brass have `metallic 0.78–0.84, roughness 0.55–0.57`, iron trolleys and counter — `metallic 0.48–0.65, roughness 0.61–0.68`. In pure metal, the diffuse component of `(1 − metallic)` is close to zero: its appearance is almost completely formed by the reflection of the surroundings. When the sky is closed (`skyVisibility ≈ 0` in the interior or under the roof), metal without local reflections falls into the black silhouette.
- **Smooth dielectrics (wet stone, glass, polished stone, eyes — `F0 = 0.04`, `roughness = 0.05–0.50`):** `materialSpecularWeight(roughness, metallic)`  `material_brdf.glsl` retains full glare to `roughness = 0.5` and reduces it to `0` on `0.8` (rough wood, fabric and earth in `roughness ≥ 0.8` do not and should not gray).
- **Target budget (RTX 3080, 2560×1440, 60 FPS = 16,6 ms):**  GPU is currently VSM + GI + TAA + AgX  `3,1–4,1 мс` ([measurement](../../render-features/2026-11-08-rt-revisit/step-default.md#price-for-3080)). Reflection budget: **≤ 0,8 ms** for water (1 step) and **≤ 2,0–2,5 ms summarily** with PBR surfaces (2), the total GPU is kept within the `≤ 6,5 мс`.

## 2. How others decide and what traps are there

In UE5 (Lumen Reflections), Frostbite and Cyberpunk 2077 use **tri-level** for roughness and hit:

1. **Screen beam (SSR) first:** cheap and sees **everything in the frame** – including NPC, hero, dynamic objects and a full G buffer with shadows VSM.
2. **Hardware RT ray (`rayQueryEXT`) on miss SSR:** closes all the misses of the screen space (objects behind the edge of the frame, behind the foreground, a view from above into the water / puddle, ceilings and walls of rooms), illuminating the point of contact with direct sun, a tree of lamps and **one-read GI test** for multiple bounces; slip-in — `skyViewLut`.
3. **Rough environment without rays for large roughness (`roughness ≥ 0.60–0.65`):**  GGX wide lobe on matte metal makes noise on 1 spp and carries almost no sharp details; instead of the beam, **directed L2 harmonics of GI tests** is read by `reflect(-view, norm)` — 0 rays, 0 noise, and the metal in the interior immediately receives the color of the walls and torches.

### Traps (checked against our code)

1. **Double addition of the reflection of the sky:** `probe_ambient.frag:264-269` and `ambient_light.frag:141-146` is already on the rise `reflectedSky * materialEnvBrdf(...)`. The new reflection pass for PBR surfaces owes **substitute** this contribution (by turning off `reflectedSky` in the ambient pass during active reflections or subtracting/combining in one place), otherwise the energy will double.
2. **`drawGWater` cleanses G buffer of opaque objects (`renderer.cpp:1423-1425`):** before drawing water `gbufDiffuse` and `gbufNormal` are poured `Vec4(0)`. Therefore:
   -  **opaque PBR surfaces** reflections must be considered **up to `drawGWater`** (immediately after `stashSceneAux`,  `sceneOpaque`, `sceneDepth`, `gbufDiffuse`, `gbufNormal` and `gbufOrm` are still intact);
   -  **water-water** (`drawReflections`, `renderer.cpp:1188`) reflections follow `drawGWater`, where the `gbufDiffuse`/`gbufNormal`/`zbuffer` contains water  `sceneOpaque`/`sceneDepth` has a lighted opaque scene behind it.
3. **Existing `hiz.hiZ` is not suitable for Hi-Z SSR:** `hiz.hiZ` (`R16`, `hiz_mip.comp`) it is built from prepass occluders (`drawHiZ`) with reduction of **`max`** (long-range z, because we have a `0 = near, 1 = far`). To accelerate SSR need or need `min`-pyramid `sceneDepth`Or a close march with a binary clarification on `sceneDepth`.
4. **`RtScene` it contains only `Landscape` and `Static` (`rtscene.cpp:204-210`):** moving objects (`Movable`), skeletal NPC/hero and fire particles in `topLevelAS` are not included. Therefore, pure RT without SSR will lose NPC and hero reflections in the water;  **SSR → RT** hybrid retains NPC on-screen reflections and adds RT where SSR is blind. Fire particles (`drawTranslucent`) are drawn after `drawReflections`, but their light is already present in `lightsTree.bvh` (RT reflection of walls and ceiling around the fire is correctly glowing).
5. **Different units of brightness (`scene.exposure`):** `sceneOpaque`  `scene.exposure` is already multiplied, while `skyViewLut` and `probe_lighting.comp` count light before exposure. When mixing SSR (`sceneOpaque`) and RT follback, both paths must be reduced to the same scale.
6. **"Blue Sky in" the Water of the Indoors (`water_reflection.frag:160-166`):** now any SSR miss in the water returns `skyLUT * GSunIntensity * exposure` without checking the sky visibility. Because of this, the water in boilers, caves, taverns and under the pier glows bright day sky. On the RT path, the SSR misses `rayQueryEXT`, which immediately hits the ceiling/wall/boiler.
7. **Reproducing and Noise on Rough Surfaces:** for mirror water (1 deterministic beam) the denuser is not required. For rough PBR surfaces (`0.05 < roughness < 0.65`) you need a 1 GGX VNDF beam + temporary accumulation with re-projection on the surface **virtual-range (`hitT`)** (otherwise, when the camera moves, the reflection "floats" on the surface) + lightweight edge-aware spatial filter.

## 3. What our engine and tools can do – by code, with gaps

| Component | What's already in `main` | Gap |
|---|---|---|
| The ray scene (`RtScene`) | `topLevelAS`, bindless `tex`/`vbo`/`ibo`/`rtDesc`, alpha-test  `two_sided`, Auto Update of Pieces of Landscape (`rt_common.glsl`), is enabled by default on NVIDIA RTX Vulkan | no `Movable`/NPC/particle (closed SSR- first step); in `RtObjectDesc` no ORM/emissive-maps (lighting hit - diffuse albedo, as in the `probe_lighting.comp`) |
| Coverage of RT hits | `lightsTree.bvh` (all lamps in BVH), `probesLighting` (L2 SH + hash sample table, 25 cm at the camera), `skyViewLut`, `shadowRay` (`probe_lighting.comp`) | impression lighting functions (`sunLight`, `localLight`, `findProbe`) live inside `probe_lighting.comp` – they should be carried out / reused in general `.glsl` without duplication |
| Water reflections |  `drawReflections` separate passage with `water_reflection.mesh` (`8×8`, draws only tiles with water!), additive blend `One + One`, `sceneOpaque` + `sceneDepth` + `sky.viewCldLut` | only naive 64-step SSR (`t*t`), fading only at the upper edge (`uv.y`), when missed - bare day sky; no RT fallback |
| Reflections of PBR materials | `gbufOrm` (AO, roughness, metallic, own-bit), `materialEnvBrdf`, `materialSpecularWeight`, `gbufMotion`, `camHistory` | `probe_ambient.frag`  `ambient_light.frag` is only a reflection of `skyViewLut`; in the interior metal black (with GI) or reflects the street sky (without the GI) |
| Switches and test bench | `settings.zEnvMappingEnabled` (only on/off SSR water) | no `[INTERNAL] reflections`, `JIVAT_REFLECTIONS`, test bench commands `reflections` |

## 4. Implementation plan (phased, with independent acceptance)

###  1 – Hybrid SSR → RT water reflection (fast and most noticeable victory)
- **The Domain:** `water_reflection.frag` (+ removal of RT-lighting compact helper from `probe_lighting.comp` / general `rt_reflection.glsl`), `renderer.cpp`, `shaders.*`, `settings.cpp`, `testbench_camera.cpp`.
- **How it works:**
  - For each pixel of water (Tile `water_reflection.mesh` skips non-aqueous tiles - on a stage without water the price is high `0,00 мс`):
    1. Improved SSR by `sceneDepth` / `sceneOpaque`: smooth attenuation by **all 4 edges of the screen** (`uv.x` and `uv.y`), correct thickness check so (that front objects do not give "stretched plumes").
    2. If SSR misses, is locked by the foreground or at the edge of the screen (`ssrWeight < 1`) and RT (`RAY_QUERY` + `topLevelAS`): we launch 1 `rayQueryEXT` over `refl` (with `CM_Opaque | CM_Transparent`, ignoring `CM_Water` so that the beam does not get stuck in the water itself!).
    3.  RT illumination: `albedo * (sunLight * sunColor + lampLight * expScale + probeIrradiance) * Fd_Lambert * scene.exposure` (or `skyLUT * GSunIntensity * scene.exposure` when skipping the sky – with `sunLight` skipped at `sunDir.y <= minShadowY`, and for spot light lamps at the point the hit is enough 1 fast pass through `lightsTree.bvh` without heavy 8 ray square of the spot, because it is a point beam, not a sample cone!).
    4. If `ssrWeight` is partial (screen edge), smoothly mix `mix(rtColor, ssrColor, ssrWeight)` – no hard seams at the edge of the frame.
  - On the non--RT path (Mac / `-rt 0`): there remains an improved SSR with a 4-sided edge and, if there is no sky, no breakdown.
- **Switches:** `[INTERNAL] reflections` (`auto` = `rt` active RT+GI, otherwise `ssr`), `JIVAT_REFLECTIONS=auto|rt|ssr|sky`, `reflections <mode>` (test bench command sample-based `tonemap <mode>`).
- **Expected price:** `0,0 мс` waterless; `~0,3–0,7 мс` GPU in 1440p in the harbor (1 pixel-to-pixel water, no denuser).

###  2 Step – Reflections of the environment for all PBR materials (metal, armor, glass, wet stone)
- **Step 2a (0 he's fixing the interiors):**  `probe_ambient.frag` for `ownMaterial` with a large roughness (and as a base environment under the roof) instead of one `skyViewLut * skyVisibility` take directional L2 harmonics `probeReadIrradiance(probesLighting, ..., reflection)` - metal, armor and iron fittings in taverns, houses and caves cease to be black.
- **Step 2b (hybrid SSR → RT Time/spatial filter for the `roughness < 0.60`):**
  - Calculated immediately after `stashSceneAux` (up to `drawGWater`, when all opaque G buffer is intact).
  - Tile classification `8×8`: trace only tiles where there is `ownMaterial` with `materialSpecularWeight > 0.01` and `roughness < 0.60` (in the city/forest it is usually 5–20 % of the screen).
  - 1 GGX VNDF ray (SSR → RT fallback), temporary accumulation (reprojection  `hitT` + `gbufMotion`) + 1–2 edge-aware À-Trous.
  - **No double addition:** `probe_ambient.frag` (when active surface reflections) does not add `reflectedSky` to the place where the new passage has recorded the reflection (or the ambient speculator is replaced by the result of the reflection passage).

###  3 Step – Mac / `-rt 0` (backup path if necessary)
- Total SSR screen for smooth PBR materials (`roughness < 0.35` / `metallic > 0.5`) with a rollback to `skyViewLut` without trace.

## 5. Acceptance procedure

The reflections are taken by **clips in motion** (no flickering "hole" at edges and plumes) + **the two of them were " | "** on RTX 3080 (1440p) and measurement `scripts/perf.sh`:

- **Acceptance scenes of step 1 (water):**
  1. **Khorinis harbor by day (12:00)** — reflections of houses, piers, ships, edge of the frame, lack of seam at the border SSR/RT;
  2. **harbour at night (23:00)** — reflections of warm lights, walls under the pier and dark sky;
  3. **Water under the roof / in the boiler / cave (12:00)** — the main proof: there is "no blue day sky in" closed water;
  4. **River/waterfall or pond by the road** — camera movement ( `rec` clip), smoothness without trembling;
  5. **Cost (`scripts/perf.sh`, 1440p RTX 3080):** GPU-step increase 1 ≤ `0,8 мс` in the harbor and ≈ `0,0 мс` without water.
- **Acceptance scenes of the 2 (PBR materials):**
  1. Arms barrel, shield, metal armour at the market day (and) inside the house/tavern (night);
  2. Wet/smooth stone and window glass;
  3. Energy control (coarse `roughness ≥ 0.8` tree does not change to 0,0 % [`2026-10-21-rough-specular`](../../engine/2026-10-21-rough-specular/README.md));
  4. Clip in motion (no plume and strobe) + price GPU total ≤ `2,5 мс` in 1440p.
- **Contract Tests (CPU + Platform):** unit test parser mode/flags and reflection geometry (`gothic-taa-test` or separate), mandatory run `scripts/island.sh` on Ryzen (the beach and sea of the island as a live water test without Gothic!).

## 6. Results of the 1 (2026-11-30, accepted by the user)

Based on the results of 5 iterations (`v1–v5b`, detailed analysis of noise and architecture change - in [`noise-research.md`](noise-research.md)) step 1 is implemented as **4-pass-through water-reflection architecture** (on by default on NVIDIA RTX Vulkan, `[INTERNAL] reflections=auto`, `JIVAT_REFLECTIONS=auto|rt|hybrid|ssr|sky`, test bench team `reflections <mode>`):

1. **Passage 1 (`water_reflection.frag`):** 1 coherent beam /px (`rayQueryEXT`) from smooth macroplane of water `N_smooth = (0, ±1, 0)` (on steep waterfalls `|normal.y| < 0.5` uses the real normal) with 16 phase subpixel Halton shift (`taaFrame & 15u`), physical cone beam by density of triangle texels, shadow of the sun, lamp tree `lightsTree.bvh` and reading `probesLighting`; slip-up — `skyLUT`. Writes `vec4(radiance, rayT_cm)` in `waterRefl.raw` (`RGBA16F`).
2. **Passage 2 (`water_reflection_taa.frag`):** temporary accumulation with **virtual reflected 3D point** `start + view * rayT` (infinity to the sky), 3×3 YCoCg-clipping water masked and `textureGather`-protection from black leakage of the shores (`a >= 0.5`).
3. **Passage 3 (`water_reflection_down.frag`):** water-masked 2-level Karis pyramid (`waterRefl.mip[0..1]`).
4. **Passage 4 (`water_reflection_apply.frag`):** precise geometric projection of the beam reflected from the Gerstner wave through the virtual image `P_virt = start + vec3(R_wave.x, -R_wave.y, R_wave.z) * rayT` (natural contact-lock at `rayT → 0` and vertical image wave stretching at gentle angles,) quad-uniform Jacobian mip on compressed ridges, 4 step binary search from shore/boat edge and additive `WaterAlbedo * fresnel(-view, normal, ior)`. In `gerstner_wave.glsl`, hard cutoff octaves replaced by smooth `smoothstep`.

### Measurement of price (RTX 3080, 2560×1440, `scripts/perf.sh harbour`, ABBA)

| Variant | FPS (ABBA mean) | Frame mean ms | GPU p50 ms (r1 / r2 / mean) | SM MHz (mean) |
|---|---:|---:|---:|---:|
| `JIVAT_REFLECTIONS=ssr` | `166.0` | `6.023` | `4.365 / 4.348 / 4.357` | `1773.5` |
| **`JIVAT_REFLECTIONS=rt` (default)** | **`165.2`** | **`6.056`** | **`4.346 / 4.376 / 4.361`** | **`1774.5`** |
| **Difference (`rt − ssr`)** | `-0.8` | `+0.033` | **`+0.004 мс` (+0,1 %, noiselessly)** | `+1.0` |

The price of RT-reflections of water with stock fits into the target budget (`≤ 0,8 мс`): 1 coherent beam /px on RT RTX 3080 equal in cost to a screen 64-step SSR.

### Species acceptance and verification
- **RTX 3080 (`1920×1080`, `water-shots.bench`, 5 scene):** user has taken the final form `v5b` (absence 1-px points in foliage, noise, "soap" and leaking along the banks, live physical waves of Gerstner, full of reflections of piers and buildings to the edge of the frame).
- **CPU-test:** `gothic-taa-test` (`reflectionsMath`:  `auto/rt/hybrid/ssr/sky`, 4 third-party `ssrEdgeFade`, 12 596 checks).
- **Platform:** `scripts/island.sh`  Ryzen (island, sea and beach without Gothic).
