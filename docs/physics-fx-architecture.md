# CPU and GPU architecture for physics, cloth, particles and elemental effects

Status: Target architecture fixed 2026-12-02; **all 4 phases are implemented** (`GpuParticles`, `ClothGpu`, `ElementalField + EnvField`, elementary destructibility + ice bridges Jolt + spells / saves/`ai_bridge`). [Plan and log](#plan-and-log).

## How it works now

The engine is built on a single bus `ElementalField → EnvField` without readback:

- **Wind:**  [`WorldWind::sample`](../Jivat/common/physics/worldwind.h) analytical and running front gust [`FoliageFront`](../Jivat/common/graphics/foliagefront.h) transmitted to GPU in the global UBO scene. Grass (`GrassField`, [`grass.vert`](../Jivat/shader/grass/grass.vert)), live foliage/trees (`BK_FOLIAGE`), hair ([`hair_sim.comp`](../Jivat/shader/hair/hair_sim.comp)), mass particles (`GpuParticles`), massive fabric (`ClothGpu`) and fire propagation (`ElementalField`) use a single wind.
- **Elements (3–4.5 Stages Completed):** rarefied CPUnet [`ElementalField`](../Jivat/common/physics/elementalfield.h) (`1,0 м`, `0 мкс` restlessly;  `WorldWind` fire, ice melting → water + steam, water extinguishing, 2,4× freezing wet, `worlds/<WORLD>/elemental-field` save, clustering to 8 flickering light sources `collectFireLights`) updates GPU-clipma [`EnvField`](../Jivat/common/graphics/envfield.h) (`128×128 RGBA8`, `0 Б` / `192 КиБ`), the `LightGroup` (dynamic light pool lights up the world smoke and volume fog) and 5 visual subsystems without readback (`wet_surface.frag`, `grass.*`, `mainWater`/`L_EnvField=26`, `ClothGpu`, `GpuParticles`). In physics, [`dynamicworld_elemental.cpp`](../Jivat/common/physics/dynamicworld_elemental.cpp) creates temporary Jolt plates of ice above water (`C_Object`, up to 256 plates, top `waterY + 2 см`, friction `0,08`, reset `CacheLand::epoch`; a frozen cell that is dry or lies under something solid is remembered until the landscape changes and casts no more rays; a cell with someone who wades, swims or dives with the head above the water stays open until they have left), queries `Stream::cells` (`TerrainObjects::Cells<Entry>`) + `tracked` + `activeProps` (`O(local + active)`) for spontaneous destruction and frost embrittlement of `FractureMesh` v3 props (falling back to `bodies` only when unstreamed or before first publish), and uses intrusive `uint32_t` swap-tail slots with re-entrant `SlotIterGuard`s in `MovableVobs`.  RPG [`world_elemental.cpp`](../Jivat/common/world/world_elemental.cpp) binds spells (`Effect::onCollide`), ejection of GPU fragments `DebrisIce`/`Embers`, integrated `elemental.burn`/`elemental.chill`/`elemental.wet` statuses in `StatusEffectSystem`, save and perception `ai_bridge` (`NpcObserver` v36). Switches: `[INTERNAL] elementalField=0|1`, `JIVAT_ELEMENTAL_FIELD=0|1`, test bench `elemental`. Verification: `gothic-elemental-test` (96), `gothic-elemental-perf-contract`, [stage 3](../reports/render-features/2026-12-02-elemental-env-field/README.md), [stage 4](../reports/physics/2026-12-03-stage4-elemental-destruction/README.md), [light and status](../reports/physics/2026-12-03-elemental-lights-statuses/README.md).
- **Fabric (hybrid, 2 Stage + auto-binding world completed):** [`ClothGpu`](../Jivat/common/graphics/clothgpu.h) on GPU (up to 512 canvases / 65 536 vertices 3,0 MiB VRAM, 0 B / 0 ms at rest 1 workgroup = 1 canvas in shared memory, 4 substep XPBD on Vulkan and Metal, `WorldWind + FoliageFront`, up to 8 capsules of the skeleton/support vertex-pulling in G buffer and sun shadow, exact `prevFramePos`, smooth transition 55–75 m live response to `EnvField`) automatically attaches cloaks to 9 factional armor profiles and NPC and hero robes, people near the hero (30 m, the near list of the world; a cape itself fades out at 55–75 m), 128 at the most ([`CapeOwners`](../Jivat/common/graphics/clothgpu_capes.h): with more wearers the hero comes first, then the nearest; a cape changes hands only for somebody 10% nearer, and the places of those who took theirs off are free in the same tick; a new cape waits until the body is upright within about 37° and starts along the spine (`capeCanHang`, `capeAlongSpine`), so nobody rises through it after a swim or a knockout; the bench command `clothgpu stats` gives `cape_wearers`, `live_capes`, `capes_given`, `hero_cape` and `hero_swims`, checks in the game: [`cape-crowd.bench`](../scripts/bench/cape-crowd.bench), [`cape-water.bench`](../scripts/bench/cape-water.bench), [`cape-pose.bench`](../scripts/bench/cape-pose.bench); [`clothgpu_armor.h`](../Jivat/common/graphics/clothgpu_armor.h), [`world_clothgpu.cpp`](../Jivat/common/world/world_clothgpu.cpp)); narrow Jolt-layer [`Cloth`](../Jivat/common/physics/cloth.h) (40 m) remains for flags/sails of the world (`data/cloth-world.csv`). Switches: `[INTERNAL] clothGpu=0|1`, `JIVAT_CLOTH_GPU=0|1`, test bench `clothgpu`, `[GAME] cloth=0`. Verification: `gothic-clothgpu-test`, [stage-report 2](../reports/render-features/2026-12-02-cloth-gpu/README.md), [raincoat](../reports/render-features/2026-12-03-clothgpu-live-world/README.md).
- **Particles (hybrid, 1 stage completed):** [`PfxObjects`](../Jivat/common/graphics/pfx/pfxobjects.h)  CPU serves `particles.d`, `shelter`, `land`, and `light`;  [`GpuParticles`](../Jivat/common/graphics/pfx/gpuparticles.h) (65 536 particles, 5,25 MB VRAM, 0 ms at rest `dispatchIndirect` + `drawIndirect` on Vulkan and Metal, `WorldWind + FoliageFront`, curl-noise, thermal convection of `EnvField`, depth collisions, `taa.reactive`, fire sparks, steam/snow elements and micro-chips/ice fragments of destruction). Switch: `[INTERNAL] gpuParticles=0|1`, `JIVAT_GPU_PARTICLES=0|1`, test bench `gpupfx`. Verification: `gothic-gpuparticles-test`, [report](../reports/render-features/2026-12-02-gpu-particles/README.md).
- **Destruction:** [`FractureMesh`](../Jivat/common/physics/fracture.h) v3 (up to 64 pieces and `Bond` bonding, burning of combustible props by fire to spontaneous decay and embrittling of frozen props to `2,2×` damage / `1,8×` rupture radius) + composite Jolt debris bodies ([`dynamicworld_fragments.cpp`](../Jivat/common/physics/dynamicworld_fragments.cpp)), `C_Fragment` / `C_FragmentSmall`, emission of micro-chips/coal/ice fragments in `GpuParticles` and preservation in saves. Switches: `[GAME] destruction=0`, `JIVAT_FRACTURE_BONDS`.
- **Local fields and render response:**  [`WaterShore`](../Jivat/common/graphics/watershore.h) (`128×128 RG32F`), wet [`Wetness`](../Jivat/common/graphics/wetness.h), projection PBR decals [`WorldDecals`](../Jivat/common/graphics/worlddecals.h),  [`VolumetricLights`](../Jivat/common/graphics/volumetriclights.h) surround light, `drawHaze` heat marsh passage and biome GPU grass with recoiling ([`grassauto.h`](../Jivat/common/graphics/grass/grassauto.h)).
- **Limitations:** `ai_bridge` uses the existing v68 (`npc_event noise` v36 and `traces` v37/v40) without reserving a new number; composite 1440p all subsystems together RTX 3080 (Ryzen `quiet`) is performed separately when required.

Detailed lists of modules and current system checks: [physics](physics.md#how-it-works-now), [physics](map/engine-physics.md), [render-card](map/engine-render.md).

---

## Targeted architecture

The goal is modern interactive physics (mass fabric in the environment and on the crowd of NPC, destructibility, mechanics of fire, ice and water) and dense **project objectives: one million individual NPC with 120 FPS (8,33 pics)** graphics and requirements **invisibility of Optimizations for the Player**.

### Basic principle: "Field bus + Zero Readback"

1. **CPU owns the truth of the world and gameplay topology:** active pockets of elements, graph of destruction and large physical bodies JoltCharacter contacts, perception of AI-NPCdeterminism headless-Simulation and preservation.
2. **GPU it has density and secondary movement:** cloth of crowds and environments, tens and hundreds of thousands of particles/micro-fragments, millions of blades of grass, deformation of materials, water and light.
3. **Strictly unidirectional `CPU → GPU` stream in a hot frame.** No CPU-readback from compute shaders: reverse reading rips the frame pipeline, breaks the parity of the headless runner and does not see Jolt / AI.

```mermaid
flowchart TD
  subgraph CPU["CPU — the truth of the world, physics, AI, saves"]
    EF["ElementalField (rarefied active fire/ice/moisture)"]
    JOLT["Jolt Physics (hard bodies, FractureMesh v3, ice crust, rare gameplay fabric)"]
    PFX_CPU["PfxObjects (particles.d, raycast land, lights, gameplay projectiles)"]
    AI["RPG  ai_bridge (Damage, NPC status, Fire/Ice Perception, Sava)"]
    EF <--> JOLT
    EF --> AI
    JOLT --> AI
    PFX_CPU --> EF
  end

  subgraph BUS["Bridge CPU -> GPU (1 times / frame, Zero Readback)"]
    ENV["EnvField (clipmap 128x128..256x256: temperature, hazel/frost, wind pulse)"]
    SSBO["Frame buffers (WorldWind + FoliageFront, NPC, spawn commands)"]
  end

  subgraph GPU["GPU — density and visual response (Vulkan + Metal)"]
    CLOTH["ClothGpu (XPBD compute: cloaks/crowd robes + flags/canopies)"]
    PART["GpuParticles (compute-pool 65k-262k: sparks, ash, snow, steam, micro-fragments)"]
    WORLD["GrassField + WaterShore + Landscape + Wetness + WorldDecals"]
    LIGHT["LightGroup + VolumetricLights + drawHaze"]
  end

  EF --> ENV
  JOLT --> SSBO
  PFX_CPU --> SSBO
  ENV --> CLOTH
  ENV --> PART
  ENV --> WORLD
  ENV --> LIGHT
  SSBO --> CLOTH
  SSBO --> PART
```

---

### 1. Massive tissue everywhere (`ClothGpu` + narrow Jolt layer)

The fabric is planned widely: flags, banners, canopies, curtains and ropes in the surroundings, as well as cloaks, robe floors and ribbons in the crowd NPC.

- ** GPU XPBD Compute Solution (`cloth_sim.comp`)** on the engine-tested [`hair_sim.comp`](../Jivat/shader/hair/hair_sim.comp) sample (the same execution on Vulkan and Apple Metal):
  - **1 workgroup = 1 coat** (64–256 tops in `shared memory`, XPBD + stepping, without global synchronization between the canvases).
  - **Motion vectors:**  SSBO stores `currPos` and `prevFramePos` (as in `hair_sim.comp` and `GrassBend`),  TAA/TAAU and Motion Blur work without guesting and smearing.
- **Conflicts without conflict readback:**
  - For clothing NPC — 6–10 analytical capsules of bones of the skeleton (torso, pelvis, hips,) shoulders in the local space of the character (analogue `HairCapsuleGpu`).
  - For the surrounding fabric - capsules pole/support + sample `WorldWind`/`FoliageFront` and `EnvField`.
- **Scaling under the crowd without visible switching:**
  - The complete XPBD pass is only run for past frustum + HiZ canvases in the readable fold zone (~50–60 m); further the amplitude smoothly passes to the light analytical wave in the vertex shader (according to the principle of `treeWindFade`), without a visible threshold LOD.
- **Role of the role Jolt `Cloth`:** it remains a narrow layer for rare gameplay canvases that should give physical support or contact with bodies Jolt.
- **Responding to the elements:** `EnvField` changes the stiffness of the tissue (icing → `stiffness → 1`) and the burnout mask (`burn` burns through the edge in a fragmented shader and releases burnt bonds in the stained body `cloth_sim.comp`).

---

### 2. Hybrid particles (`PfxObjects` CPU + `GpuParticles` Compute)

Two complementary layers without duplication of responsibility:

| Layer | Where do we count | What it does |
|---|---|---|
| **gameplay and legacy PFX** (`PfxObjects`) | **CPU** | All original `particles.d`, wind shielding (`shelter`), accurate Jolt-raycast strikes (`land`), launch of child effects, light binding (`light`), transfer of arson/freeze triggers to `ElementalField` |
| **Massive visual pool** (`GpuParticles`) | **GPU Compute + Indirect Draw** | 65k–262k particles without load on CPU: sparks, embers, ash, snow dust, steam, ice crumb and micro-slivers of destruction |

- **Filing with CPU:** ring buffer of compact spawn commands (point, cone, material/element profile – tens of bytes per event).
- **Simulation GPU:** `WorldWind + FoliageFront` + thermal convection and gusts from `EnvField` + curl-noise + bounce from the depth screen (HiZ/depth + GBuffer normals).
- **Painting:** `vkCmdDrawIndirect` / Metal indirect without return to CPU, with a contribution to `drawHaze` and `VolumetricLights`.

---

### 3. Three-level destructibility overhead `FractureMesh` v3

It is based on the existing `.fracture` v3 ([`fracture.h`](../Jivat/common/physics/fracture.h)) format and composite bodies Jolt ([`dynamicworld_fragments.cpp`](../Jivat/common/physics/dynamicworld_fragments.cpp)):

- **Level A - Structural graph of connections (CPU, event, 0 ms at rest):**
  -  `Bond` (`Nail`, `Hoop`, `Groove`, `Dowel`, `Along`, `Across`) receive spontaneous modifiers:
    - **Fire:** gradual degradation of wooden and rope ties - a burning barrel, fence or support fall apart themselves when burned.
    - **frost:** embrittlement of material – a frozen object or ice barrier loses its viscosity and splits from less momentum.
  - When the breakup is recalculated components of connectivity to CPU (microseconds), the separated groups go to the Level B.
- ** B Level: Large physical debris (Jolt CPU, hard pool):**
  - Bodies that block the passage and blade (`C_Fragment`), floating/sinking, AI visible-NPC and saved in saves.
  - A rigid budget of waking bodies in the frame (128–256 reference point), rapid Jolt fall asleep and the transfer of cooled/fixed groups to static/sleep mode.
- ** C level - Micro-fragments, chips, ice crumb (< 10–15 cm, GPU):**
  - They don't make a Jolt-tel. The link break sends one spawn command to `GpuParticles` / GPU micro-fragment instances with rotation and depth collisions.

---

### 4. Natural simulation (Fire/Ice/Water/Wind)

#### CPU — rarefied `ElementalField`
- Stored as a sparse hash-grid of active cells ( `0,5–1,0 м` step) + a spontaneous state on destructible objects and NPC. In a quiet world, the load is equal **0 ms**.
- The cell/object model is based on two related parameters: **temperature `T`** and **fuel/moisture `F/W`**:
  - **Fire:** consumes fuel (grass, wood, fabric, oil), spreads along the `WorldWind` vector, dries moisture, melts ice (`T > 0` → water + spawn steam), weakens combustible bonds `FractureMesh::Bond`.
  - **Frost/ice:** cools the area, extinguishes weak fire, freezes wet surfaces (integration with [`Wetness`](../Jivat/common/graphics/wetness.h)) and shallow water (integration with [`WaterShore`](../Jivat/common/graphics/watershore.h)): on land switches friction Jolt slippery, on the water creates a temporary Jolt-collider of the ice crust, through which the hero and the NPC.
  - **Water/rain:** extinguishes open flames and accelerates (icing wet surfaces and targets freeze faster).
- **AI and save:** significant events (fire, ice bridge, set on fire) are published in `ai_bridge` for a conscious response NPC; active foci and burnt/frozen areas are serialized in saves.

#### GPU — clipmap `EnvField`
- Texture `128×128` or `256×256` around the camera (based on the [`WaterShore`](../Jivat/common/graphics/watershore.h) template), updated once per frame with the camera CPU (`< 0,05 мс`).
- Unified channels: temperature/heat, charred/frost, local vector pulse of wind (explosion, flame thrust).
- **Agreed response of the whole scene without separate crutches to the asset:**
  - **grass (`grass.vert` / `grass.frag`):**  `burn` bends, darkens and shortens to scorched stubble; at `frost` whitens with frost and ceases to swing in the wind (`windAmp *= 1 - frost`).
  - **Earth, rocks, walls (`main.frag`, `wet_surface.frag`, `world_decal`):** smoldering edge (`emissive`), frost/ice crust with glare.
  - **Water (`water_shore.glsl`):** freezes with an ice crust with cracks and quenching waves.
  - **Light and atmosphere:** the active foci cluster into a dynamic light pool (`LightGroup` + [`VolumetricLights`](../Jivat/common/graphics/volumetriclights.h)) and power `drawHaze` and `GpuParticles`.

---

### Layer boundaries (`platform` vs `rpg`)

| Layer | Ownership and modules |
|---|---|
| **`platform`** (`Jivat/common/physics/`, `common/graphics/`, `shader/`) | `ElementalField` (pure physics of foci and grids without rules of damage / quests) `EnvField` (GPU clipmap), `ClothGpu` (`cloth_sim.comp`), `GpuParticles`,  `FractureMesh::Bond` spontaneous degradation, Jolt ice collider, grass/water/materials/light shader response |
| **`rpg`** (`Jivat/common/game/`, `common/world/`, `ai_bridge/`, `server/`) | Fire and ice spells, NPC damage table and statuses (burning, frostbite, slipping), `World` binding, `ai_bridge` / `server` events and perception, preservation of active foci and traces |

All new subsystems must have independent switches (`[INTERNAL]` / `[GAME]` + `JIVAT_*=0`) and separate contracts + A/B test benchs.

---

### Targeted frame budget (120 FPS = 8,33 ms)

| Subsystem | CPU | GPU (1440p) | Target scale |
|---|---|---|---|
| `ElementalField` + loading `EnvField` | `0,05–0,25 мс` (`0 мс` restlessly) | `< 0,05 мс` | hundreds of active cells/hotspots |
| `ClothGpu` (XPBD compute) | `< 0,15 мс` (capsule-packing NPC) | `0,25–0,50 мс` | 100–300 picture-cloth |
| `GpuParticles` + depth-collision | `< 0,05 мс` (spawn-team) | `0,20–0,45 мс` | 65k–262k particle-fragmentation |
| `FractureMesh` v3 + Jolt wreckage | `0,15–0,40 мс` (fault-point) | standard `GBuffer` | pool of 128–256 active bodies |
| **Total budget increase** | **`~0,4–0,85 мс`** | **`~0,5–1,0 мс`** | fitting `8,33 мс` |

---

## Plan and log

### Implementation phases

1. ** 1 — `GpuParticles` (compute pool of particles and micro-fragments):**
   - Ring-buffer spawn  CPU, compute step with `WorldWind`/`FoliageFront`, curl-noise and depth collisions, indirect draw (Vulkan + Metal).
   - Acceptance: Test contract 65k particle `newworld.zen` on Mac and Ryzen within budget (`≤ 0,45 мс` GPU), clean vectors/no artifacts under TAAU.
2. ** 2 — `ClothGpu` (XPBD compute-solver of surrounding and crowd tissue):**
   - `cloth_sim.comp` modeled on `hair_sim.comp`, analytical capsules of the skeleton NPC and flag supports, `prevFramePos` for TAAU/Motion Blur, smooth attenuation in the distance.
   - Acceptance: Vulkan/Metal parity contract, test bench with flags + crowd cloaks (100+ canvases in frame ≤ 0,5 ms GPU, 0 visible clicks LOD).
3. ** 3 — `ElementalField` + `EnvField` (fire, ice, water):**
   - CPU hash-active foci grid + GPU clipmap `EnvField`,  `GrassField`, `WaterShore`, `Wetness`, `main.frag`, `ClothGpu` and `GpuParticles`.
   - Acceptance: 0 ms CPU at rest, headless contract for wind fire propagation and ice melting, A/B clips of burnout and freezing of meadow/shore/tissue.
4. **Stage 4 – Natural Destruction + RPG/AI:**
   - Degradation of `FractureMesh` wooden/rope bonds by fire, ice embrittlement, ice crust of water in Jolt, release of micro-fragments in `GpuParticles`, spells, NPC statuses, `ai_bridge` events and saves.
   - Acceptance: physical contracts `scripts/island.sh`, scripted e2e reaction NPC fire/ice, check the loading of the save.

### Log

- **2026-12-28 — `Stream::cells` spatial query in `DynamicWorld::tickElemental` & `O(1)` `MovableVobs` swap-tail containers ([#2958](https://github.com/kaifaty/GothicAI/issues/2958)).** Replaced the full-`movableVobs->bodies` linear scan in `tickElemental` with a clamped `Stream::cells` query (`field.boundsXZ` padded by `CellSizeCm` and intersected with `kObserverRadiusCm`) plus `movableVobs->tracked` deduplicated via `visitStamp`, and an intrusive `ElementalState::activeProps` swap-tail list for `O(active)` `frostBrittle = 0` resets and `Stream::Entry::resume()` re-activation (falling back to `bodies` only when `stream == nullptr || !stream->installed`). Replaced `MovableVobs::untrack`/`~BodyData` `O(M)` `std::remove` scans and `std::set<BodyData*> riders, loose` with intrusive `uint32_t` slot indices (`bodySlot`, `trackedSlot`, `riderSlot`, `looseSlot`, `elementalSlot`) and re-entrant `SlotIterGuard` deferred compaction. Verified in `gothic-elemental-perf-contract` (`O(local + active)` inspection count `<= 16` among `4096` resident props, `0`-alloc steady state, streamed/unstreamed/bootstrap parity vs pre-optimization scan oracle, callback-mutating `tick()`/`movePlatform()` safety, and `4096`-prop / `2048`-churn paired Release microbenchmarks).
- 2026-12-29 — [#2405](https://github.com/kaifaty/GothicAI/issues/2405) in the game, Windows Ryzen, physics streaming off: a bridge of 7 x 4 slabs over a lake about 5 m deep and over shallows of 1 m, one cell melted at a time.
  - **Supports:** a fire takes away one slab. Under its cell only the bottom is left (−504 cm, −103 cm), the slabs beside it keep their top at +2 cm. Frozen anew for every case, the bridge is again 28 slabs, with as many bodies in the world as before, and a fall gives at most one splash.
  - **Barrel** (64 x 70 cm, asleep in the middle or at the edge of a slab): wakes, falls at up to 1.9 m/s, dives to −69 cm and floats on its side. The control barrel on a whole slab sleeps on.
  - **Crate** (120 x 100 cm, wider than a cell): stays on the slabs beside it. With six cells melted it dives to −80 cm and floats half under water.
  - **Person:** falls through at once; in deep water swims after 0.6 s, in the shallows stands on the bottom up to the chest. In the frames the feet do not hang in the air.
  - **On a joint,** 60 cm from the middle of the melted cell, both stay on the next slab.
  - **Fixed:** frost closed the ice through a person in the water: the body stayed below, the head above it. Now their cell stays open, in three rounds of frost at both depths, and closes when they have left.
  - **Limits:** the hole of a single cell looks smaller than it is, as the frost is drawn smoothly between cells. The cell kept open around a person is still drawn as ice.
- 2026-12-29 — [#2406](https://github.com/kaifaty/GothicAI/issues/2406) in the game, Windows Ryzen, physics streaming off:
  - **Ordinary places** (upper quarter, monastery, Onar's farm, merchants' street): 4 to 8 people with a cape near the hero. The limit of 128 is reached only by an artificial crowd.
  - **A crowd of 138 paladins and the hero:** never more than 128 capes. The hero has one 0.1 s after putting the armor on, after changing and taking it off and back on, after a walk through the crowd, after getting up and on leaving the water. While the camera turned for 3 s at most one cape changed hands, during a walk of 6 s at most four, as the crowd itself moves and 11 people go without. Places are free after an armor is taken off, a knockout, a removal and when a half of the crowd is left behind.
  - **Fixed:** a cape was given while the body was still level, after a swim or a knockout, and hung straight down across it. The body then rose through the cape, which stayed under the armor or in front. Now a new cape waits for an upright body and starts along the spine.
  - **Cost** of giving and moving 128 capes, two runs each at 800x600, before the fix of the start: 163 µs of CPU a tick against 150 µs with the rule before #2588; on the GPU 37 µs of simulation and about 15 µs of drawing with both.
  - **Limits:** plates of heavy armor (the hips, the collar) still come through a resting cape, because the body is eight capsules thinner than the armor. Beyond 30 m a cape disappears at once, without the fade.
- 2026-12-26 — [#2406](https://github.com/kaifaty/GothicAI/issues/2406): with all 128 places taken the hero got no cape on putting on an armor or leaving the water, for as long as the crowd stayed within 75 m, and beyond the limit the places went by the order of the list, not to the nearest. `tickClothGpu` now asks first, frees and gives after that (`CapeOwners`). The fullest scene measured so far, the town hall of the upper quarter, had 14 capes ([report](../reports/render-features/2026-12-03-clothgpu-live-world/README.md)), so the limit was reached only in the test. Not run in the game.

- **2026-12-26 — melted ice lets its load go ([#2405](https://github.com/kaifaty/GothicAI/issues/2405)).** What slept on a slab hung in the air after the slab had melted: Jolt wakes nobody when a body is removed, and a resting Item often has no body. `CollisionWorld::releaseLoad` now wakes both, up to 32 slabs and 8 new bodies a tick. A slab may also go because the observer left (48 m) or a game is loaded: `iceLoads` keeps its place, and the load wakes only if the observer is near and no slab came back. Slabs are marked `P_IceSlab`, and `implWaterRay` no longer takes one for the roof of a cave: under the ice there is water. `testIceMeltsUnderLoad`: a box falls from the middle, the edge and the joint of a melting slab, dives about 20 cm and floats; the box on the next slab sleeps on; five more rounds of frost and melting leave no second slab and no new splash. Not run in the game: the steps and the weight of a person on melting ice, and the look.
- **2026-12-26 — cheaper steady field ([issue 2545](https://github.com/kaifaty/GothicAI/issues/2545)).** Dry frozen cells used to cast two vertical rays each on every frame. The water grid now rejects land far from water and `ElementalState::noSlab` remembers the rest. Props outside the field's box are skipped by their drawn pose, without a Jolt lookup.
- **2026-12-03 —  4.5 (dynamic light of `ElementalField` foci and statuses NPC).** Added spatial clustering of burning cells (`ElementalField::collectFireLights`, to 8 flickering lights in `WorldView`/`LightGroup` with `volScale = 1,35` for lighting the world, smoke and volume fog `0` lamps at rest) and 3 built-in status `StatusEffectSystem` (`elemental.burn`, `elemental.chill`, `elemental.wet` in `world_elemental.cpp` with DoT `-6 HP/с`, `0,68×` slowdown and mutual fire removal   ice/water; `0 мкс` restlessly). Tested `gothic-elemental-test` (96) and `23:00` night bench on the Khorinis market (Mac Metal: 3 dynamic fires, `burning_npcs=1` → `chilled_npcs=1` + paladin cloak icing). [Report and staffing](../reports/physics/2026-12-03-elemental-lights-statuses/README.md).
- **2026-12-03 — Live auto-tipping of `ClothGpu` cloaks in the world.** Added a declarative table 9 factional profiles of armor/robe ([`clothgpu_armor.h`](../Jivat/common/graphics/clothgpu_armor.h): paladins, fire and water magicians, Xardas/Searchers, militia officers, dragon hunters, guards of the Water Ring, know, heavy mercenaries; peasants/town dwellers/bandits/obedients without a cloak) and automatic [`world_clothgpu.cpp`](../Jivat/common/world/world_clothgpu.cpp) manager (up to 128 cloaks within a 75 m radius over `npcNearList()`, 8 shoulder-aligned skeleton capsules, `frost`/`burn` transmission from `ElementalField`, automatic death/swimming/armor removal/switching off `clothGpu`).  `gothic-clothgpu-test` (147) and `NEWWORLD.ZEN` Mac Metal (Xardas, QQ hero in `ITAR_PAL_H`/`ITAR_KDF_H`/`ITAR_KDW_H`/`ITAR_BAU_L`, 14 simultaneous cloaks at Lord Hagen `5–6 мкс` CPU). [Report and staffing](../reports/render-features/2026-12-03-clothgpu-live-world/README.md).
- **2026-12-03 —  4 (Spontaneous Destruction, Jolt Ice Bridges, Spells, Saves and `ai_bridge`) Completed.** Implemented: degradation of `FractureMesh` v3 props (`crate`, `barrel`, `fence`, `table`, `WOOD`) by fire before spontaneous collapse on the Jolt debris + GPU coals (`Embers`) and frost embrittlement (`frost >= 0,35` → to `2,2×` damage `1,8×` radius of the bond break + `DebrisIce` of the fragments); pool of temporary Jolt ice plates above water (`common/physics/dynamicworld_elemental.cpp`, up to 256 `110×16×110 см` plates, top `waterY + 2 см`,  `0,08` friction, `0,55/0,35` hysteresis, `MoveAlgo::CacheLand::epoch` reset when melting, `0 мкс` at rest);  Gothic Fire/Ice/water spells `GameRules::spellTag` + `Effect::onCollide` → `World::applySpellElemental` (`common/world/world_elemental.cpp`); optional save/download `worlds/<WORLD>/elemental-field` (`ELF1` v1, 100% backward compatibility o omission at empty field) and perception of `ai_bridge` (`NpcObserver` via `PhysicsNoise` v36 without changing the protocol version).  `gothic-elemental-test` (72) tested and live bench in `NEWWORLD.ZEN`  Mac Metal (Spontaneous collapse of 2 props burning a real Fireball, 231 Jolt-plate in the harbor, dry transition of the hero on the ice bridge and failure in swimming when melting). [Report and staffing](../reports/physics/2026-12-03-stage4-elemental-destruction/README.md).
- **2026-12-03 —  3 (`ElementalField` + `EnvField`) stage completed.** A rarefied CPU-network of elements (`common/physics/elementalfield.*`, step `1,0 м`, `0 мкс` at rest is implemented; spreading fire by `WorldWind`, melting ice → water + steam, extinguishing water, 2,4× accelerated icing of wet surfaces supply of sparks/coal/steam/snow to `GpuParticles`) and triple GPU clipmaps to `EnvField` (`common/graphics/envfield.*`, `128×128 RGBA8`, `0 Б` at rest / `192 КиБ` at activity; `R=fireHeat, G=burn, B=frost, A=updraft`, `SceneDesc::envField`). Through a single module `shader/common/env_field.glsl` connected all 5 scene subsystems without readback and without unnecessary passes surface of the world (`wet_surface.frag` binding 12 - smoldering cracks of coals through `emissiveMeshGlow`, glossy frost / ice, exclusion of skin / rock / canopies) GPU grass (`grass.{vert,frag}` binding 6  icing and precise vectors of motion,)water (`mainWater` + `water_reflection_apply.frag`, `L_EnvField=26` is a flat cracked ice)crust, `ClothGpu` tissue (living ice hardness, fire thrust and fumes) and `GpuParticles` (particles thermal convection).  `elemental` (`testbench_elemental.cpp`) and `gothic-elemental-test` (30 checks are added). Checked on Mac (Metal, `NEWWORLD.ZEN`): Meadow (fire/steam/frost + `ClothGpu` cloak), Khorinis night market (charcoals + sparks) and Khorinis harbour (ice crust on water, 804 cells per `11 мкс` CPU). [Study and report](../reports/render-features/2026-12-02-elemental-env-field/README.md).
- **2026-12-02 —  2 (`ClothGpu`) phase completed.** Implemented GPU XPBD compute-solver and vertex-pulling a mass-tissue renderer without readback (`common/graphics/clothgpu.*`, `shader/cloth/cloth_gpu*`, up to 512 canvases / 65 536 vertices 3,0 MiB VRAM, 0 B / 0 ms at rest 1 workgroup = 1 canvas in shared memory, 4 is the substrate of the red-black XPBD on Vulkan and Metal, `WorldWind + FoliageFront` + quadratic aerodynamics, up to 8 analytical capsules + floor all 4 variants of G buffer + cascades of sun shadows `prevFramePos` for TAAU/Motion Blur, smooth transition 55–75 m, touched `frostStiffness`/`burnMask`).  `clothgpu` test bench with NPC skeleton binding and `gothic-clothgpu-test` (105 checks contract added). Tested on Mac (Metal, `NEWWORLD.ZEN`): A/B, 16-frame clip of the hero running with a cloak icing (`frost 0.85`) and stress 160 canvases (21 024 tops 34 816 triangles, `sim_us = 10 мкс` CPU). [Study and report](../reports/render-features/2026-12-02-cloth-gpu/README.md).
- **2026-12-02 —  1 (`GpuParticles`) phase completed.** A compute pool of mass particles and micro-fragments without readback (`common/graphics/pfx/gpuparticles.*`, `shader/particles/gpu_particles*`, 65 536 particles, 5,25 MB VRAM, `dispatchIndirect` + `drawIndirect` on Vulkan and Metal, 7 profiles, `WorldWind + FoliageFront`, 6 wave curl-noise, screen collisions on `sceneDepth`/`gbufNormal`, soft particles, fog and `taa.reactive`). Automatic fire sparks (`PfxBucket`) and micro-chip/dust bursts (`World::emitPhysicsNoise`) are connected, `gpupfx` test bench and `gothic-gpuparticles-test` (142 verification contract are added).  Mac (Metal, 2560×1440 TAAU): A/B day/night 16 frame clips of rebound and stress 65 536 particles (`sim_us = 9–12 мкс` CPU). [Study and report](../reports/render-features/2026-12-02-gpu-particles/README.md).
- **2026-12-02.** The target architecture of physics, mass tissue (environment + crowd NPC), hybrid particles is recorded three-level destructibility and fire/ice mechanic on a single bus `ElementalField` → `EnvField` without GPU-readback, within the 120 FPS (8,33 ms) budget and layer boundaries `platform`/`rpg`.
