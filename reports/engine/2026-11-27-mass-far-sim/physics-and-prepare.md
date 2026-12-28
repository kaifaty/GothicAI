# Optimization of `physics_ns`, `prepare_ns`, `cloth_ns` and `BodyController::tick`

Note to the `perf/physics-and-prepare` branch (base: `origin/main` `71a39ca06`, after PR #1952).

## 1. Basic measurements and CPU profile (`origin/main` `71a39ca06`)

Mac (`gothic-body-runner --game-parity --mode lockstep`, `NEWWORLD.ZEN`):

| Scenario | `physics_ns` (med / sum) | `cloth_ns` (med / sum) | `water_ns` (med / sum) | `prepare_ns` (med / sum) | `world_logic_ns` (med / sum) |
| --- | ---: | ---: | ---: | ---: | ---: |
| `day30` (3726 staff) | `260.2 us` / `994.95 ms` | `2.1 us` / `9.05 ms` | `10.2 us` / `40.93 ms` | `53.0 us` / — | `687.9 us` / `3200.28 ms` |
| `city` (241 frame) | `734.1 us` / `181.03 ms` | `334.5 us` / `85.32 ms` | `12.9 us` / `3.25 ms` | `133.2 us` / `46.60 ms` | `1427.0 us` / `830.62 ms` |
| `tower` (241 frame) | `283.0 us` / `70.19 ms` | `0.0 us` / `0.00 ms` | `—` | `90.8 us` / `35.46 ms` | `1060.8 us` / `654.61 ms` |
| `city_scale` (241 frame, 2553 NPC) | `1596.9 us` / `364.81 ms` | `341.9 us` / `87.46 ms` | `70.1 us` / `13.81 ms` | `783.8 us` / `205.60 ms` | `7747.2 us` / `2390.42 ms` |

4- `sample` (1 ms, main stream) on `day30` (1034 sample)  `city_scale` (1899) samples showed the specific reasons for the cost:

1. **Reconstruction of the wide phase of Jolt (`QuadTree::UpdatePrepare` → `BuildTree`) and `FindCollidingPairs`:**
   -  `day30` `JPH::PhysicsSystem::Update` takes `98/129` samples of `DynamicWorld::tick`,  **`60/98`** — `QuadTree::UpdatePrepare` → `BuildTree` (including `36` samples on the `PhysicsSystem.cpp:197` path!) `25/98` — `BroadPhaseQuadTree::FindCollidingPairs`.
   -  1: `C_LivingBody` lies in the same `dynamicLayer` as `~241` sleeper objects, `~387` sleeper mobile beans and sleeping corpses. Every movement of the bones of a living NPC labels all `dynamicLayer` dirty and forces Jolt to rearrange itself  ~750 tree bodies on each `1/60 с` substep, and `FindCollidingPairs` checks `C_LivingBody` bones with each other.
   -  2: `CollisionWorld::tick` puts `dynamicRagdolls = any_of(!body->isKinematic())` without checking `!body->isSleeping()`.  `NEWWORLD.ZEN` has a 3 dead from the start NPC; when they fall asleep through ~2 s, they keep `collisionSteps = 2` (double the number of Jolt substeps on each tick `1/60 с`!).  `rigidFragments` is already being tested `!body->isSleeping()`.
2. **Consistent tissue simulation (`Cloth::finishFrame` → `prepareStep` → `CustomUpdate`):**
   -  `city` and `city_scale` `cloth_ns` are `335–342 us/кадр` (`46%` of all physics in `city`, `51/286` physics samples in `city_scale`).
   - 7 city flags (`NW_CITY_FLAG_01`, 289 particles × 8 substeps) are considered sequentially on the main stream although the `C_Cloth` layer does not collide with any bodies (`ShouldCollide == false`), `mUpdatePosition == false`, and `OnSoftBodyContactAdded` writes only in `body.contacts` of a particular instance.
3. **Excessive passages on sleeping objects and `prepareBuoyancy`:**
   - At the end of `CollisionWorld::tick`, the synchronization cycle of objects bypasses all `rigid` (~630 bodies with movable beams in mind) allocates `std::vector<JPH::BodyID>`, takes `BodyLockRead` on each body, and causes `host->setPhysicsMatrix(*item, matrix)` even for immutable dormant objects (`5/129` samples in the body `day30`).
   - V `prepareBuoyancy` (`water_ns = 70.1 us` in `city_scale`) for each of the ~630 sleeper-body `BodyInterface::IsActive` with a lock a in all kinematics `ragdolls` it's an internal cycle 24 parts that immediately go out `rig->isKinematic()`.
4. **`WorldObjects::prepareRagdolls()`  `Pose::isStanding()` (`124/1899` samples, `783.8 us` in `city_scale`):**
   - **`84/124` sample**  `prepareRagdolls()` is `Npc::usesSimplifiedMovement()` → `nativeMobsiTransition()` → `Pose::isStanding()`, which makes up to 14 comparisons `std::string == const char*` (`_platform_strlen`) by sequence name, and is called up to `BS_MOBINTERACT | BS_CLIMB`.
   - Additionally, for each Full-NPC `usesSimplifiedMovement()` is recalculated 4 times in a row (`prepareRagdolls` → `prepareRagdoll` → `updateRagdollQuestAnchor` → `prepareLivingBody`).
5. **`BodyController::pumpWatchdogs()`  `Npc::tick()` (`47/1899` samples, 2.5% frames `city_scale`):**
   - `BodyController::tick()` causes `pumpWatchdogs()` on every tick NPC; `pumpWatchdogs()`  `Clock::now()` (`clock_gettime`) is performed before `pending` and `leases` are checked to be empty.

## 2. Decision-making

1. ** `C_LivingBody` insulation into a separate broad phase layer `livingLayer(3)`** ([collisionworld_internal.h](../../Jivat/common/physics/collisionworld_internal.h)):
   - `GetNumBroadPhaseLayers() = 4`. `C_LivingBody → livingLayer`.
   - `BroadPhaseFilter::ShouldCollide` exactly `LayerPairFilter`: `C_LivingBody` test only against `dynamicLayer` (Not against it `livingLayer` and not against `staticLayer`);  `livingLayer` is only checked with the `C_Item`, `C_Ragdoll`, `C_MovableVob`.
   - `QueryBroadPhaseFilter` includes `livingLayer` in the `(mask & (1u << C_LivingBody)) != 0`.
2. **Do not double your `collisionSteps` due to sleepy dynamic ragdoll** ([collisionworld.cpp](../../Jivat/common/physics/collisionworld.cpp)):
   - `dynamicRagdolls` checks for `!body->isKinematic() && !body->isSleeping()` (as it is `activeFragments`). The pulses (`AddImpulse`) come earlier in `prepareKinematicStep`, so the corpse awakened by the hit immediately receives the slug `collisionSteps = 2`.
3. **The parallel step of independent tissues through `JPH::JobSystem`** ([collisionworld.h](../../Jivat/common/physics/collisionworld.h), [collisionworld.cpp](../../Jivat/common/physics/collisionworld.cpp), [cloth.cpp](../../Jivat/common/physics/cloth.cpp)):
   - `CollisionWorld::jobSystem()` opens an existing `impl->jobs` (respectful `JIVAT_PHYSICS_THREADS=0`).
   - In `Cloth::finishFrame()`, `>= 2` active `stepPending` tissues and `jobs.GetMaxConcurrency() > 1`, the `stepBody` steps are run in parallel  `JobSystem::Barrier` (100% deterministic and bitwise identical result).
4. **Fast ways of synchronizing objects and buoyancy** ([collisionworld.h](../../Jivat/common/physics/collisionworld.h), [collisionworld.cpp](../../Jivat/common/physics/collisionworld.cpp), [collisionworld_water.cpp](../../Jivat/common/physics/collisionworld_water.cpp)):
   - Synchronize items on `rigidItems` with a reused `itemSyncIds` buffer and a `itemSyncedSleeping` flag (skips `Matrix4x4` + `setPhysicsMatrix` for immutable sleeper items, keeping check checks on the items `disable`).
   - `prepareBuoyancy` use `GetBodyInterfaceNoLock().IsActive()` on the main stream, cuts off the kinematics `ragdolls` round them 24 parts and track `anyInWater` quick-out `waterSteps` and `finishBuoyancy`.
5. **Precalculated `Animation::Sequence::standingAnim` + fast `prepareRagdolls`** ([animation.h](../../Jivat/common/graphics/mesh/animation.h), [animation.cpp](../../Jivat/common/graphics/mesh/animation.cpp), [pose.cpp](../../Jivat/common/graphics/mesh/pose.cpp), [npc_movement.cpp](../../Jivat/common/world/objects/npc_movement.cpp), [npc_ragdoll.cpp](../../Jivat/common/world/objects/npc_ragdoll.cpp), [npc.h](../../Jivat/common/world/objects/npc.h), [worldobjects.cpp](../../Jivat/common/world/worldobjects.cpp)):
   - `standingAnim` once-in `Animation::setupIndex()`; `Pose::isStanding()` it is reduced to reading a single flag.
   - `Npc::nativeMobsiTransition()` first, check the `BS_MOBINTERACT | BS_CLIMB` bits, then `!pose.isStanding()`.
   - `WorldObjects::prepareRagdolls()` calculates `usesSimplifiedMovement()` once on NPC and transmits to internal aisles without rechecking.
6. **Early `BodyController::tick` output and `pumpWatchdogs`** ([bodycontroller.cpp](../../Jivat/common/game/bodycontroller.cpp)):
   - Exit to `Clock::now()` when `pending.empty() && leases.empty()`.

## 3. Acceptance criteria

- **Contracts and layers:** `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `gothic-archery-contract`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`, `engine_layers.py` (`+0` violations), `debt.py`, `check.py run`, Ryzen `scripts/island.sh` (layer `platform`).
- **Parity:** 100% byte matching `npc-day.csv`, `npc-day-events.csv`, `activity_events` on Mac `day30` and 24 hourly `dev-ubuntu` `npc-day-parity`; clear passage `society-walk-handoff` and `far-fight` (`Worst events: none`).
- **Acceleration:** measurable decreases in `physics_ns`, `cloth_ns`, `water_ns`, `prepare_ns`, `world_logic_ns` on Mac A/B (`day30`, `city`, `tower`, `city_scale`) and `wall_s`/`other_wall` on `dev-ubuntu`.

## 4. Measurement results

### 4.1. Contracts, layers and autonomous island
- `gothic-physics-contract`: **passed** (`exit 0`).
- `gothic-ragdoll-contract --water`: **passed** (`exit 0`).
- `gothic-archery-contract`: **passed** (`exit 0`).
- `gothic-render-rig-test`: **35 233 assertions passed** (`exit 0`).
- `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py`: **2 breach (`+0`)**.
- `scripts/debt.py check --base origin/main`: purely.
- `python3 scripts/check.py run`: **27 passed**.
- **Ryzen `scripts/island.sh` (layer `platform`):** `island_program` (`835`  `passed: true`) + run under `strace` (`900` frames, `crossings: 4`, `loads: 14`, `unloads: 5`, `jumps: 1`, `landings: 1`, `traced_paths: 1488`, `forbidden_paths: []`, `failures: []`, `passed: true`).

### 4.2. Mac `day30` (3726 staff, `NEWWORLD.ZEN`, `--game-parity --mode lockstep`)
- **Parity:** `npc-day.csv`, `npc-day-events.csv` and all `npc-scale-end.json` (`zs`, `routine`, `far_idle_*`, `society_walk_*`, `npc_native_*`) — **100% bytes/exactly identical** based on `71a39ca06` (the only difference in the `FrameProfile`: `water_calls: 3 → 2`, because. `finishBuoyancy` before the opening of the zone `!anyBuoyancyWet`).

| Zone `FrameProfile` | Do (`71a39ca06`) sum / med | After sum / med | Δ sum / Δ med |
| --- | ---: | ---: | ---: |
| `physics_ns` | `1127.42 ms` / `299.1 us` | **`756.67 ms` / `199.7 us`** | **`-32.88%` / `-33.25%`** |
| `prepare_ns` | `278.13 ms` / `63.7 us` | **`244.32 ms` / `56.3 us`** | **`-12.16%` / `-11.64%`** |
| `world_logic_ns` | `3794.75 ms` / `856.1 us` | **`3611.65 ms` / `816.0 us`** | **`-4.83%` / `-4.69%`** |
| `npc_simplified_tick_ns` | `1808.01 ms` / `405.5 us` | **`1714.27 ms` / `384.5 us`** | **`-5.18%` / `-5.17%`** |
| `npc_full_tick_ns` | `1231.76 ms` / `283.9 us` | **`1168.93 ms` / `267.4 us`** | **`-5.10%` / `-5.79%`** |
| `sync_ns` | `23.66 ms` / `6.1 us` | **`22.19 ms` / `5.7 us`** | **`-6.17%` / `-6.16%`** |

### 4.3. Mac alternating A/B (`city`, `tower`, `city_scale`, 2 pass = 482 frame)
- **Parity:** all non-timed `FrameProfile` meters on all 6 pairs are identical except for (the expected number of times `water_calls: 3 → 2`).
- **`tower`:** `physics_ns` med **`-32.20%`** (`343.1 → 232.6 us`, p10 **`-34.77%`**, sum **`-33.21%`**); `water_ns` med **`-10.78%`** (p10 **`-16.78%`**); `prepare_ns` med **`-8.51%`** (p10 **`-11.34%`**).
- **`city` (1 physics, `bodyrunner` default):** `physics_ns` med **`-16.50%`** (`826.9 → 690.4 us`, p10 **`-28.34%`** `468.7 → 335.9 us`); `prepare_ns` med **`-8.00%`**.
- **`city` (`JIVAT_PHYSICS_THREADS=4`, live-play `Gothic2Notr`):**
  - `cloth_ns`: med **`-35.27%`** (`348.8 → 225.8 us`), sum **`-31.39%`** (`91.28 → 62.63 ms`).
  - `physics_ns`: med **`-24.35%`** (`806.1 → 609.8 us`), sum **`-23.60%`** (`205.17 → 156.76 ms`).
- **`city_scale` (2553 NPC):**
  - `physics_ns`: med **`-15.09%`** (`1667.5 → 1415.9 us`), p10 **`-26.82%`** (`614.4 → 449.6 us`), sum **`-12.26%`**.
  - `water_ns`: med **`-40.97%`** (`76.2 → 45.0 us`), sum **`-43.73%`**.
  - `prepare_ns`: med **`-30.10%`** (`829.3 → 579.7 us`), sum **`-27.58%`**.
  - `world_logic_ns`: med **`-6.36%`** (`8163.6 → 7644.5 us`, `npc_simplified_tick_ns -6.44%`, `npc_full_tick_ns -4.92%`).

### 4.4. `dev-ubuntu` 24-clockwork `npc-day-parity` (headless lockstep, `NEWWORLD.ZEN`)
- **Parity:** `npc-day.csv` (304 317) `npc-day-events.csv` (12 264 events) in `.bench/npc-day-parity-20261202-000350` — **100% byte-like** standard PR #1950 (`.bench/npc-day-parity-20261201-182757`) and PR #1952 (`.bench/npc-day-parity-20261201-195622`).

| Run | `wall_s` | `full_tot` | `simp_tot` | `other_wall` | `other / (full + simp)` |
| --- | ---: | ---: | ---: | ---: | ---: |
| PR #1950 (`main` base) | `245.02 s` | `42.08 s` | `39.24 s` | `163.70 s` | `2.0130` |
| PR #1952 (anim pass, loaded) | `252.42 s` | `43.68 s` | `42.02 s` | `166.72 s` | `1.9454` (`-3.36%`) |
| **This branch (`perf/physics-and-prepare`)** | **`232.68 s`** (`-5.04%` to #1950) | `42.10 s` | `39.86 s` | **`150.72 s`** (`-7.93%` to #1950) | **`1.8387`** (**`-5.48%`** to #1952, **`-8.66%`** to #1950) |

- Total acceleration of 24-hour days on `dev-ubuntu` from base to base PR #1939 (`557.53 s` → `232.68 s`): **×2.40**.
- *(Note `society-walk-handoff` and `far-fight` in `main` after PR #1954 expect a save version 57–58 with fixture version 55 and do not belong to this branch.)*
