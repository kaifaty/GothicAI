#  3: `ElementalField` + `EnvField` – Unified Field of Fire, Ice and Water (CPU + GPU)

Date: 2026-12-02<br>
Architectural framework: [docs/physics-fx-architecture.md](../../../docs/physics-fx-architecture.md#4-natural-simulation-fireicewaterwind)

## 1. Goal

Build a single element bus in the `platform` layer "CPU → GPU without readback" (`ElementalField` → `EnvField`), this is a physically consistent response of the whole scene (herb earth/stones/wood, water, `ClothGpu` mass fabric and `GpuParticles` particles) without crutches on individual assets and with zero price in a peaceful world:

- **`ElementalField` (CPU, `platform`):** sparse hash grid of active cells (`1,0 м` step, `0,000 мс` CPU and `0` cells at rest). Two-parametric model `(temp, fuel, burn, frost, wet)`:
  - **Fire:** consumes `fuel`, spreads in the direction of `WorldWind` (stronger in the wind, weaker against), leaves a charred trail of `burn`, dries `wet`, melts `frost` into water + steam, gives sparks / coals in the water `GpuParticles`.
  - **Frost/ice:** cools the area, extinguishes a weak fire with the release of steam, builds up the crust `frost` (**on a wet surface faster in 2,4×**), feeds ice dust / snow into the ice `GpuParticles`.
  - **Water/rain:** extinguishes the fire with steam clubs, wets the surface and accelerates the subsequent icing.
  - **Auto-cleaning:** cooled and dried cells are removed from the card, returning the load to the map `0 мс`.
- **`EnvField` (GPU clipmap, `platform`):** `128 × 128 RGBA8` around the camera (`1,0 м/тексель → 128 × 128 м`, triple buffering as `WaterShore`, guaranteed hardware bilinear filtering to Vulkan and Metal; **`0 Б` VRAM and `0,000 мс` GPU at rest**, `192 КиБ` VRAM activity).
  - Channels: `R = fireHeat [0..1]`, `G = burn [0..1]`, `B = frost [0..1]`, `A = updraft [0..1]` (thermal traction/pulse).
  - Global parameters in `SceneDesc::envField` (`xy = originXZ`, `z = invExtent`, `w = active 0|1`).
- **Unified response of 5 scene subsystems:**
  1. **Earth, stones, walls, wood** (built into the delayed `WetSurfaces` / `wet_surface.frag` pass, `binding = 12` — **without extra full-screen passage and a copy of the G buffer!**): charred soot + thin smoldering cracks of coals through the standard `emissiveMeshGlow` (`outOrm.a`, automatic night boost ×6 and Bloom), frost/gloss crust of ice (`roughness → 0.12`, reflections), drying puddles with fire, increased icing of wet surfaces, net exclusion of skin/hair/eyes and vertical rocks (`geomN.y`) + RT exclusion of canopies/roofs.
  2. **grass (`GrassField` — `grass.vert` / `grass.frag`, `binding = 6`):**  `burn` shrinks to burnt stubble and darkens with smoldering tips on the edge of the fire;  `frost` is covered with frost and stops swinging in the wind (`wind *= 1 - 0.9·frost`), with precise vectors of motion (`windEP`).
  3. **Water (`mainWater` / `water_reflection_apply.frag`, `L_EnvField = 26` – common slot with G-buffer-only `L_GrassBorder`, below the limit Metal `MSL_BUFFER_LENGTH`):** at `frost` extinguishes the Gerstner waves and is covered with a translucent cracked ice crust with various scale Voronoi cracks, snowdrifts and quenching of mirror glare (`reflMask`).
  4. **Massive tissue (`ClothGpu` — `cloth_gpu_sim.comp` binding 4 / `cloth_gpu.frag` binding 3):** feels `EnvField` in real time - heat thrust from fire raises the cloak floors, the smear darkens the edge, the frost freezes and makes the canvas hard.
  5. **Particle mass (`GpuParticles` — `gpu_particles_sim.comp`, binding 10):** thermal convection over fire + automatic spawn sparks / coal, steam in contact with fire with water / ice and snow dust over frost.

## 2. Number standards and traps

- **Clipmap `128×128 RGBA8` (1,0 m/texel):** similar to Far Cry 2/5 fire grid and Zelda BotW/TotK elemental field — 128 m it covers the entire near and middle combat zone around the hero; packaging and loading on GPU takes `~0,08–0,18 мс` CPU and `192 КиБ` VRAM (3 frame).
- **Traps and solutions:**
  1. *Hard square on the border of 128 m clipmap:*  `env_field.glsl` smooth `edgeFade` over `[0.04..0.96]` UV and out-of-window returns `vec4(0)`.
  2. *Simple in peacetime:*  `ElementalField::empty()` — 0 Tics, 0 Texture Downloads, `scene.envField.w = 0`, `WetSurfaces` is not activated (if dry), all shaders bypass the sample on uniform condition.
  3. *Global reshuffle `main.frag`:* do not touch 100+ G-buffer permutations; all surfaces of the world (landscape, houses, stones, vanilla and PBR-textures) receive scorching, coal and frost in a single deferred passage of `wet_surface.frag`, and water takes `L_EnvField = 26` in the water `mainWater`.
  4. *Backward compatibility with the island (`scripts/island.sh`):* on an island without `MATERIAL_MAPS` `wet_surface.frag` is already working (it creates a temporary `wet.orm`), `L_EnvField = 26` is tethered with an inactive field `Resources::fallbackBlack()`.

## 3. Implementation plan

- `Jivat/common/physics/elementalfield.{h,cpp}` (`platform`): rarefied CPU-grid of foci, fire spreading over `WorldWind`, ice melting, water quenching, freezing acceleration by moisture, statistics, switch `[INTERNAL] elementalField=1` / `JIVAT_ELEMENTAL_FIELD=0|1` / test bench `elemental`.
- `Jivat/common/graphics/envfield.{h,cpp}` (`platform`): `128×128 RGBA8` clipmap, lazy secretion, `snapOrigin`, `rasterize` (tested for CPU), `SceneDesc::envField` pass and `SceneGlobals::envFieldTex`.
- `Jivat/shader/common/env_field.glsl`: single sampler + procedural functions of burns/charcoal/ineum/ice crust.
- Integration into `wet_surface.frag`, `grass.vert` + `grass.frag`, `main.frag` + `water_reflection_apply.frag`, `cloth_gpu_sim.comp` + `cloth_gpu.frag`, `gpu_particles_sim.comp`.
- Test setup `elemental` (`Jivat/common/testbench_elemental.cpp`): `on|off|default|clear|stats|fire|frost|water`.
-  `gothic-elemental-test` (`Jivat/tests/elemental_field_test.cpp`) contract: wind propagation, ice melting with steam, accelerated wet surface icing, water quenching, resting zeroing, `EnvField::rasterize` and switches.

## 4. Acceptance criteria

1. **Assembly and layers:** 0 errors `Gothic2Notr`, `gothic-elemental-test`, `engine-platform-link`, `engine-rpg-link`, 0 new violations `engine_layers.py`, 0 growth hot files `debt.py`.
2. **Headless-contract `gothic-elemental-test`:** 100% checks of physics of fire/wind/ice/water, rasterization of the clipmap and zero price at rest.
3. **Visual acceptance in `NEWWORLD.ZEN` (Mac Metal):**
   - A/B: scorched and smoldering meadow + burning out of GPU grass (`elemental fire` with wind);
   - A/B: fire-extinguishing with steam clubs `GpuParticles` (`elemental water`);
   - A/B: frosting `ClothGpu` (`elemental frost`);
   - A/B: ice crust on the water near the harbor (`elemental frost` above the water, wave quenching + Voronoi cracks, the net exclusion of vertical rocks and skin NPC);
   - Night scene in the market square of Khorinis: black scorch + thin glowing cracks of coals + sparks.
4. **Mandatory inspections PR:** `scripts/island.sh`  Ryzen, e2e `SCENARIO=load_rewind`, selected by `pytest` and green CI `tests`.

## 5. Results of the audit (2026-12-03, Mac M1 Pro Metal, `NEWWORLD.ZEN`)

Full footage and event log: `.bench-out/elemental-check/run10/` (outside git).

- **Assembly and layers:** `Gothic2Notr`, `gothic-elemental-test`, `engine-platform-link` (25/25 platform), `engine-rpg-link` (26/26 platform/rpg), `engine_layers.py check` (502 platform + 314 RPG, 0 new violations), `debt.py check` (0 growth of hot files).
- **Unit-contract `gothic-elemental-test`:** `30 passed, 0 failed`.
- **Selected `pytest` (`scripts/check.py plan`):** `36 passed` (`test_engine_layer_guard.py`, `test_engine_layers.py`, `test_engine_link_census.py`).

###  CPU / VRAM (`elemental stats` in `NEWWORLD.ZEN`)

| Status/scene | `active_cells` | `burning` | `frozen` | `burned` | `tick_us` (CPU) | `gpu_upload_us` | `vram_bytes` |
|---|---:|---:|---:|---:|---:|---:|---:|
| Off (`elemental off`) | 0 | 0 | 0 | 0 | **0 µs** | **0 µs** | **0 B** |
| Meadow: Fire (`elemental fire`) | 108 | 73 | 0 | 56 | 12 µs | 152 µs | 196 608 (192 quib) |
| Meadow: water extinguishing → steam | 139 | 73 | 0 | 85 | 15 µs | 121 µs | 196 608 (192 quib) |
| Meadow + `ClothGpu` cloak: frost | 59 | 0 | 59 | 0 | 4 µs | 180 µs | 196 608 (192 quib) |
| Khorinis Night Market: Fire | 74 | 57 | 0 | 37 | 12 µs | 121 µs | 196 608 (192 quib) |
| Khorinis Harbour (R = 16 m): ice | 804 | 0 | 804 | 0 | **11 µs** | **84 µs** | 196 608 (192 quib) |
| After `elemental clear` | 0 | 0 | 0 | 0 | **0 µs** | **0 µs** | 196 608 (passively) |

### Visual acceptance of A/B (compressed JPEG, 1280×960)

1. **Meadow + Coat `ClothGpu`: OFF control → fire (scorched stubble + coals +) sparks → water (extinguishing) vapor clubs → deep (frost hard white grass + icy cloak):**

![Lug OFF](meadow_off.jpg)
![Meadow: Fire](meadow_fire.jpg)
![Meadow: water and steam extinguishing](meadow_steam.jpg)
![Meadow: frost and icing of the cloak](meadow_frost.jpg)

2. **Khorinis Night Market (23:00): Black smudge + fine glowing cracks of coals through `emissiveMeshGlow` + sparks `GpuParticles`:**

![Night Market: Fire](night_fire.jpg)

3. **Khorinis Harbour (`NW_CITY_WAY_TO_SHIP_FISCHER_06`): OFF control → shore freezing and translucent cracked ice crust on seawater (vertical rock and NPC skin clean):**

![harbour OFF](water_off.jpg)
![Harbour: ice crust on the water](water_frozen.jpg)
