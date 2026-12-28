#  1: `GpuParticles` — compute pool of particles and micro-fragments

Date: 2026-12-02
Architectural framework: [docs/physics-fx-architecture.md](../../../docs/physics-fx-architecture.md#2-hybrid-particles-pfxobjects-cpu--gpuparticles-compute)

## 1. Goal

Add to the `platform` layer a high-performance GPU compute pool mass visual particles and micro-fragments (`GpuParticles`) working alongside CPU `PfxObjects` without readback:
- concurrent particle capacity up to **65 536** (~4 MB VRAM for the main pool);
- **0 ms** CPU/GPU at rest, the target budget for an active scene is `≤ 0,05 мс` CPU and `≤ 0,45 мс` GPU (1440p);
- unified Wind Physics (`WorldWind + FoliageFront`), 6-wave divergent-free curl-noise ( `PfxMotion::curl` mirror) and **screen collisions with the depth and normals of the G buffer** (`zbuffer` + `gbufNormal`);
- the same work on **Vulkan (RTX)** and **Apple Metal (M1 Pro)**  `Tempest::Encoder::dispatchIndirect` / `drawIndirect`;
- clean integration with **TAA/TAAU** (`taa.reactive` + minimum screen size with energy saving) and **fog-deep** (`fogLut`);
- real connection in the game already at the stage of 1: sparks / coals from active fire (`PfxObjects`) and micro-chips/crumbs for object destruction (`DynamicWorld::emitBreakNoise` → `World::emitPhysicsNoise`), as well as ready-made API for future `ElementalField` and `ClothGpu`.

## 2. Number standards and traps

### Industry benchmarks (Unreal Niagara GPU, Frostbite GPU Particles, AMD GPU Particles)
- **Memory:** 64 byte particle-wise (`4 × vec4`: `posLife`, `velMaxLife`, `color`, `meta`). In `Capacity = 65 536`, the main pool is occupied by `4,0 МБ`, ancillary lists (`deadList`, `aliveA`, `aliveB`, `drawAdd`, `drawAlpha`) — `5 × 256 КБ = 1,25 МБ`, total `~5,3 МБ` device-local VRAM.
- **Particle profiles (engine units - cm and c):**
  - `Sparks` ()sparks: `180–520 см/с` speed, `-680 см/с²`, drag `1,4 /с` life, `0,45–1,35 с`,  `0,8–1,8 см` size with speed pull (`stretch`), `restitution = 0,48` rebound, friction `0,28`, HDR emissive (`Additive`).
  - `Embers` ()coals/ashes: `35–130 см/с` speed, `+45 см/с²`, drag `2,2 /с`, strong pickup `WorldWind` and curl-noise, life `1,6–4,0 с`, size `1,0–2,6 см`, `Additive`.
  - `Snow` / `FrostDust` (snow and ice)dust: `25–110 см/с` speed, `-55 см/с²`, drag `2,6 /с`, high curl-noise and wind  `2,2–5,5 с` life, size `1,6–4,0 см`, soft attenuation when touching surface, `Alpha` (lighted by sun/sky).
  - `Steam` / `Smoke` ()steam/smoke: `25–90 см/с` speed, `+55 см/с²`, drag `1,8 /с`, size increase ×2,6 per lifetime, soft-particle depth fade by `sceneDepth`, `Alpha`.
  - `Debris` (wood chips/crumb rock)and ice: `160–460 см/с` speed, `-980 см/с²`, drag `0,45 /с`,  `±14 рад/с` rotation, `restitution = 0,34` rebound, `0,55` friction, `2,5–6,5 см`, `Alpha` (lit by sun/sky).

### Famous Traps and Our Solutions
1. **"Air walls" in depth-buffer collisions:** naive `z_part > z_scene` comparison stops particles behind columns and front characters.
   *Solution:* compare linear depth (`linearDepth(d, scene.clipInfo)`) in the thin contact layer `0 < (partDepth - sceneDepth) < thickness` (`thickness = clamp(speed*dt + radius + 12 см, 16 см, 55 см)`) and require a close approach to the surface `dot(vel, normal) < 0` (where `normal = normalFetch(gbufNormal, px)`).
2. **Racing and leaving `deadCount` in the negative at parallel spaciousness:**  `atomicAdd(deadCount, -1)` in `emit.comp` during overflow, the counter temporarily becomes negative.
   *Solution:* a separate 1 thread passage `gpu_particles_prepare.comp` computes the deterministic `granted = min(totalRequested, deadCount)` quota, decrements `deadCount -= granted`,  `deadBase = deadCount` and `aliveBase = aliveCountIn` are recorded, and only after that `emit.comp` reads `deadList[deadBase + g]` without a single race.
3. **Depth-attachment hazard in `Translucent` pass (Vulkan + Metal):**  `Renderer` passes the `Translucent` pass hold `zbuffer` as depth attachment (`Preserve, Preserve`),  `zbuffer` cannot be read as sampler within `Translucent`.
   *Solution:* compute-the simulation is performed by **up to** `Translucent` (on `cmd.setFramebuffer({})`), where `zbuffer` and `gbufNormal` are free to read; soft particles in `gpu_particles.frag` read `sceneDepth` from the `stashSceneAux`.
4. **Blinking and guesting under TAA/TAAU:** small bright sparks without limiting the minimum size disappear in subpixels, and without `taa.reactive` pull dark traces.
   *Solution:* screen-size `≥ 1,35 px` energy-conserving (as in the case of `minPixels` in `pfx.vert`) and `outReactive` recording in `location = 1` (`taa.reactive`) with the same formula `EmissiveSunRatio`/`reactiveLrefInv`, what `main.frag`.
5. **Cross-platformity Vulkan/Metal:** no bindless arrays and non-standard extensions; strict SSBO (`std430`, 16-byte `vec4`/`uvec4`), 6 vertex `gl_VertexIndex` (without VBO/IBO).

## 3. Method of implementation in the engine

- **New layer files `platform`:**
  - `Jivat/common/graphics/pfx/gpuparticles.h` — public types (`Kind`, `SpawnParams`, `Stats`), `[INTERNAL] gpuParticles=0|1` / `JIVAT_GPU_PARTICLES=0|1`, CPU mirror of command packing and deterministic spawn quota (for unit contract).
  - `Jivat/common/graphics/pfx/gpuparticles.cpp` — manager of SSBO pool, ring buffer spawn-commands, `Shaders::compileGpuParticlesShaders()`, `simulate(...)` (5 Compact compute Steps with `dispatchIndirect`) and `drawTranslucent(...)` (2 `drawIndirect`: Additive and Alpha).
  - Shaders in `Jivat/shader/particles/`:
    - `gpu_particles_common.glsl` (structures, curl-noise, profiles, hashes);
    - `gpu_particles_init.comp` (primary initialization `deadList`);
    - `gpu_particles_prepare.comp` (spawn-rate + `dispatchIndirect`);
    - `gpu_particles_emit.comp` (particle generation from `SpawnCmd` to GPU);
    - `gpu_particles_sim.comp` ( `WorldWind + FoliageFront` + curl + drag + depth/normal collisions + frustum culling + splitting `drawListAdd`/`drawListAlpha`);
    - `gpu_particles_finalize.comp` ( `aliveCountIn` Update and both `DrawIndirectCommand`);
    - `gpu_particles.vert` / `gpu_particles.frag` (billboard / velocity-stretch / spinning / soft-particle / fog / `outReactive`).
- **Minimum connection points:**
  - `Shaders` (`shaders.h`, `shaders.cpp`): pipeline fields + call `compileGpuParticlesShaders()`.
  - `WorldView` (`worldview.h`, `worldview.cpp`): possession of `std::unique_ptr<GpuParticles>`, throw `prepareGpuParticles`, `simulateGpuParticles`, `drawTranslucent`.
  - `Renderer` (`renderer.cpp`, `settings.cpp`):  `[INTERNAL] gpuParticles=1` setting, `wview.simulateGpuParticles(cmd, fId, zbuffer, gbufNormal)` call before `Translucent`.
  - Live sources in play:
    - `PfxBucket` / `PfxObjects`: neat flow of sparks/coal from active fire emitters within a radius of 35 m from the camera;
    - `World::emitPhysicsNoise`: release of micro-chips / stone crumbs during destruction of objects (`break`).
  - Team test bench `gpupfx` in `Jivat/common/testbench_gpupfx.cpp` (`on|off|default|clear|burst|emitter|stats`).

## 4. Acceptance criteria

1. **Assembly and layers:** 0  `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, 0 build errors new violations in `scripts/engine_layers.py`, passed `scripts/debt.py check`.
2. **Unit-contract (`gothic-gpuparticles-test`):** check the size/alignment of GPU structures (`static_assert`), `ini`/`env`/test bench switches, deterministic scheduler spawn quotas (including overflow and discharge), fire emitter classifiers and destruction profiles (`WOOD`/`STONE`/ice).
3. **Visual acceptance in `newworld.zen` (2560×1440 TAAU):**
   - A/B-cadres (`gpuParticles=0` vs `1`): sparks and coals by fire/bonfire, all 5 profiles (`Sparks`, `Embers`, `Snow`, `Steam`, `Debris`), sparks and splinters bounce off real floor and walls;
   - **clip** (TAAU)frame pack: smooth flight over wind and curl-noise, visible rebound from the ground/walls, lack of guestroom and subpixel flicker;
   - ** 65 536 particle stress test** (`gpupfx burst` / `emitter`):  FPS, `alive <= 65536`, 0 artifacts and 0 GPU errors.
4. **Mandatory inspections PR:** `scripts/island.sh` on Ryzen (`passed: true`, `forbidden_paths: []`), e2e `SCENARIO=load_rewind`, `pytest` on the `check.py` plan and green CI `tests`.

## 5. Results of the audit

### Assembly, layers and contracts
- `Gothic2Notr`, `gothic-gpuparticles-test`, `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`) all 7 new SPIR-V the Shaders assembled without error.
- `gothic-gpuparticles-test`: **142 check-ups passed** (size/leveling structures, `planQuota` overflow quotas, packaging of all 7 presets, fire classifier `isFireEmitterName`, debris mapping `debrisKindForSurface`, priority switches).
- `scripts/engine_layers.py check --base origin/main`: **0 new Violations, 0 New Alien Definitions**.
- `scripts/debt.py check --base origin/main`: passed (hot files and large partitions not grown).
- `pytest` planfully `check.py` (`test_engine_layer_guard.py`, `test_engine_layers.py`, `test_engine_link_census.py`): **36 passed**.

### Visual check and numbers (`newworld.zen`, Apple M1 Pro Metal, TAAU)
Full frames and clips (`night_sparks_bounce.mp4` 54 frame, `day_debris_bounce.mp4` 45 frames): `.bench-out/gpu-particles-check/run2/` (outside git).

- **Pool memory:** `5 505 120` byte (`5,25 МБ` device-local VRAM for `Capacity = 65 536`).
- ** CPU encoding time of compute steps (`sim_us`):** `9–12 мкс` (`0,009–0,012 мс` even at 65 536 particles);  `gpuParticles=0` or simple compute/draw does not dispatch.
- **Night Khorinis (sparks + charcoal + rebound from paving stones and canopy + automatic sparks at the lantern):** ![Night sparks A/B](night_sparks_ab.jpg)
- **Daytime Khorinis (all 5 profiles at the same time: sparks, wood chips, ice shards, snow, soft steam):** ![Day showcase A/B](day_showcase_ab.jpg)
- **Dynamics of movement (16 frames: wind, curl-noise, soft steam, flight and rebound from the pavement without a guest room under the TAAU):** ![Debris motion sheet](debris_motion_sheet.jpg)
- ** 65 536 particle stress test simultaneously (`Sparks 32k + Snow 16k + DebrisIce 16k`, collision with alley walls):** ![65k stress test](stress_65k.jpg)
