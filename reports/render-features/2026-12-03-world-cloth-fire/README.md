# Living tissue of the environment at full distance and automatic haze/sparks on all foci

Date: 2026-12-03
Related documents: [`docs/world-detail-plan.md`](../../../docs/world-detail-plan.md), [`docs/graphics-plan.md`](../../../docs/graphics-plan.md), [`docs/physics-fx-architecture.md`](../../../docs/physics-fx-architecture.md), [`reports/render-features/2026-11-16-heat-haze/README.md`](../2026-11-16-heat-haze/README.md).

## 1. Purpose and problem

1. **encirclement fabric (flags and sails of the Paladin ship in the port of Khorinis + spontaneous response `ElementalField`):**
   -  [`docs/world-detail-plan.md`](../../../docs/world-detail-plan.md#how-it-works-now) captures gap: `Cloth::radiusCm = 4000 см` (40 m) is the same for all tissues of the world. Because of this, the flags of the Paladin ship (`NW_SHIP_FLAG_01`, `NW_SHIP_FLAG_02`) and both upper sails (`NW_SHIP_SAIL_02`) from the embankment and port road (50–115 m are displayed) **they always stay frozen** (`targetWeight == 0`).
   - In addition, the surrounding tissue (`Cloth`) does not respond to active `ElementalField` (foci fire under the banner or frost icing of the tissue).
2. **Automatic thermal haze and enhanced GPU sparks/charcoal on all open lights without external content pack:**
   - The refractive passage of the `Renderer::drawHaze` (`main.frag:mainGhost`) and GPU particles (`GpuParticles::emitFireSparks`) hot air is already in the engine but the marevo was enabled with **only** with an explicit `"haze"` field in the user content pack `particles.d`. In pure/base `NEWWORLD.ZEN` (and `ElementalField` fires), `hasHaze()` is always false: no fire, torch, brazier or fireplace produces heat haze.

## 2. The standard and the traps of others

- **Ship's cloth at distance:** on the embankment of the port of Khorinis, the Paladin ship reads as a main landmark at a distance `45–125 м`. In *The Witcher 3* / *Assassin's Creed*, large flags and sails have an increased simulation radius (`120–150 м`) while maintaining a narrow `40 м` radius for small interiors/straps, and cut off the camera on the frustum (in our `Cloth` `body.visible` already cuts off invisible bodies!).
- **Contract trap:** you can not change the global constant `Cloth::radiusCm = 4000.f` - it is tied to the `testbench_cloth.cpp` test bench and contracts. Add **radius-exemplar** `Cloth::Instance::setActiveRadius(radiusCm, blendStartCm)` with `4000 / 3500 см` silent and include `13500 / 11500 см` (135 m) only for large ship/orientation canvases (`NW_SHIP_FLAG_*`, `NW_SHIP_SAIL_*`, `boundsRadius >= 180 см`).
- **The fire is a fire, and the (fire is a fire `2026-11-16-heat-haze`):**
  - Noise cell size `5 см`, shift `2,0–3,0 см` (at a distance falls proportionally to `cmPerPx`),  `0,9 м/с` lift speed, `gbufferDepth` foreground protection, `outReactive` lift under TAA/TAAU.
  - **The duplication trap:** if a content pack with its own `"haze"` (`particles.d`) is loaded, the automatic marsh should NOT be superimposed with a second layer on the same focus (checking the proximity of `≤ 140 см` to any external haze emitter).
  - **The price trap:** without fire in the absence of `16 м` from the camera, the pool of slots should completely fall asleep `hasHaze() == false` → `Renderer::drawHaze` does not make a copy of the frame (`0,000 мс` GPU and `0` VRAM).

## 3. Implementation

1. **Surrounding fabric (`Jivat/common/physics/cloth.{h,cpp}`, `Jivat/common/graphics/clothvisual.cpp`, `Jivat/common/physics/dynamicworld_elemental.cpp`):**
   - `Cloth::Instance::setActiveRadius(float radiusCm, float blendStartCm)`: default `4000 / 3500 см`; for `NW_SHIP_FLAG_01`, `NW_SHIP_FLAG_02`, `NW_SHIP_SAIL_02` and any world paintings with `boundsRadius >= 180 см` exhibited by `13500 / 11500 см` (135 m).
   - `Cloth::applyElementalField(const ElementalField&)` (espoused `DynamicWorld::tickElemental` only `!field.empty()` — `0 мкс` at)rest: at `temp >= 0,25` add up thermal thrust `+Y` and gust to the wind of the canvas, with `frost >= 0,25` extinguishes the wind multiplier `(1 - 0,85 * frost)`.
2. **Automatic haze and enhanced GPU sparks (`Jivat/common/graphics/pfx/firehaze.{h,cpp}`, `pfxobjects.{h,cpp}`, `pfxbucket.cpp`, `gpuparticles.{h,cpp}`, `worldview.cpp`, `settings.cpp`):**
   - New `FireHaze` (`[INTERNAL] fireHaze=1`, `JIVAT_FIRE_HAZE=0|1`, test bench command `firehaze on|off|default|stats`).
   -  `PfxObjects` creates 2 synthetic `ParticleFx` (small `Small` torches `34 см`, `shift = 2,2 см`, `1,2 с`; large `Large` – fires/fireplaces/fireplaces `ElementalField` `70 см`, `shift = 3,0 см`, `1,7 с`, using `Resources::fallbackWhite()`, as `mainGhost` draws procedural noise without texture sampling).
   - Pool up to **16** of the nearest active foci within a radius of `16 м` (`PfxBucket` lights + `ElementalField::collectFireLights`), with automatic omission of foci, next to which (`≤ 140 см`) is already a clear `"haze"` from the `particles.d`.
   - Improved `GpuPfx::isFireEmitterName` (`FIRE`, `TORCH`, `FLAME`, `PYRO`, `HEARTH`, `FORGE`, `BRAZIER`, `BURN`, `CAMP`, `LAVA`, `MAGMA`) and the scale of the GPU spark/charcoal plume by flame size (`visSizeStart`).

## 4. Acceptance procedure

1. **Contracts:**
   - `gothic-cloth-contract`:  `setActiveRadius` check (40 m is not broken by default;  `135 м` cloth on `80 м` is active and moving) + `applyElementalField` (fire increases thrust up, frost extinguishes movement).
   - `gothic-gpuparticles-test`: classification of foci (`FireHaze::classifyFireScale` - torch / roast / fireplace / smoke and candles exclusion), `FireHaze` switch, deduplication with explicit `particles.d` haze, ceiling 16 slots.
2. **Live check in `NEWWORLD.ZEN` (Mac Metal):**
   - Port of Khorinis overlooking the Paladin ship (60–110 m): clip/pair frames with delta - the flags and upper sails of the ship are actively moving in the wind (`active` in `Cloth` grew on ship canvases).
   - Fire (fire/fireboat/torch + `ElementalField` fire): `firehaze stats` shows active marsh slots and `has_haze = true`, A/B frame pair (or delta of adjacent frames) confirms live hare and GPU sparks/charcoal; at `firehaze off` or away from fire `active_slots = 0`, `has_haze = false`.
3. **Integration:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, `debt.py check`, `engine_layers.py check`, `scripts/island.sh`  Ryzen, `SCENARIO=load_rewind` on Mac, green CI `tests`.

## 5. Results of the audits (2026-12-03)

- `gothic-gpuparticles-test`: **160 checks passed** (including `FireHaze::classifyFireScale` classifier, deduplication with explicit `particles.d` haze, merging of close focal points, 16 slot ceiling and switch priority).
- `gothic-cloth-contract`: **passed** (including the exponential radius of 135 m against base 40 m per 80 m and the tissue response to the thermal thrust of fire `ElementalField` at zero base wind).
- `gothic-elemental-test`: **96 passed, 0 failed**; `engine-platform-link`, `engine-rpg-link` (26/26), Engine layer guard (`505 platform / 319 RPG`): purely.
- Live bench in `NEWWORLD.ZEN` (Mac Metal, `.bench/world-cloth-fire-20261203-132653/`):
  - **Port of Khorinis ( `NW_CITY_WAY_TO_SHIP_FISCHER_06`, 60–110 m to Paladin ship):** all **10 from 10** of the ship's canvases are active and moving in the wind (`NW_SHIP_FLAG_01:1`, `NW_SHIP_FLAG_02:1..3` to `651 см/с`, all 6 sails `NW_SHIP_SAIL_02:1..6`, including the upper rays at altitude `45–47 м`, `weight = 0,54..1,0`, `anchor_error = 0`, `recoveries = 0`), the far-flung `NW_CITY_FLAG_01:1..7` banners remain dormant (`active = false`, `0` steps).
  - **Harad Forge + Fire `ElementalField` (`22:00`):** in the presence of an external content pack with a clear `"haze"` (`explicit_hazes = 24`) `AutoFireHaze` activated **0** duplicate slots; after the `elemental fire 280 220 0 1.0` arson, the **4** slot of the automatic marsh (`active_slots = 4`, `has_haze = true`) instantly rose, along with the dynamic light of the fire and GPU sparks / coals.

![Port of Khorinis, Paladin Ship (t0) – all 10 ship flags and sails are active from the waterfront](01_harbour_ship_t0.jpg)

![Port of Khorinis, Paladin ship (t0 + 1,2 s) - live flag waving on masts and upper sails](02_harbour_ship_t1.jpg)

![Harad forge at night with ElementalField — 4 automatic marsh slot, GPU spark/coal and dynamic fire light](03_elemental_fire_haze.jpg)
