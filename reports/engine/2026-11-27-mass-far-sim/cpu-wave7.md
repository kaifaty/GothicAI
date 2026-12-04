# CPU Wave 7 — `world_logic` (`idleParked`, `Npc::tick`, `Interactive`, `MoveTrigger`), `melee_shadow`, `clusters_commit`, and `encode_water` / `VPoolCache`

Date: 2026-12-04
Branch: `perf/cpu-wave7` (from `origin/main` after PR #2034)

## 1. Goal and Baseline

Target the highest-ROI remaining invisible CPU costs across `world_logic`, `finish_step` (`animation_npc_pass` / `melee_shadow` / `interactive_animation`), `clusters_commit`, and `encode_record` (`encode_water` / `lighting_prep` / `encode_main`) with **zero visible simplifications** and **100% bit-exact 24-hour `npc-day-parity`**.

### Ryzen 3950X Baseline (Wave 6 / PR #2034, `.bench/perf-20261204T145715Z-45147/report.json`)

| Scene | `world_logic` | `npc_full_tick` | `npc_simplified_tick` | `animation_npc_pass` | `melee_shadow` | `triggers_tick` | `interactive_tick` | `interactive_animation` | `clusters_commit` | `encode_water` | `lighting_prep` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | `0.741 ms` | `0.383 ms` | `0.244 ms` | `0.269 ms` | `0.029 ms` | `0.029 ms` | `0.020 ms` | `0.028 ms` | `0.038 ms` | `0.123 ms` | `0.062 ms` |
| `market-walk` | `0.723 ms` | `0.355 ms` | `0.263 ms` | `0.316 ms` | `0.031 ms` | `0.028 ms` | `0.019 ms` | `0.026 ms` | `0.048 ms` | `0.103 ms` | `0.053 ms` |
| `forest` | `0.594 ms` | `0.241 ms` | `0.257 ms` | `0.306 ms` | `0.014 ms` | `0.027 ms` | `0.019 ms` | `0.025 ms` | `0.038 ms` | `0.080 ms` | `0.055 ms` |
| `combat` | `0.672 ms` | `0.291 ms` | `0.281 ms` | `0.257 ms` | `0.019 ms` | `0.028 ms` | `0.021 ms` | `0.026 ms` | `0.035 ms` | `0.079 ms` | `0.053 ms` |

## 2. Root-Cause Findings from Code

1. **`idleParked` cadence wheel excludes all qualifying Simplified humans (`worldobjects_npctick.cpp:506-509`)**:
   - Currently restricted to `(state.walkScheduled || npc.weaponState()==WeaponState::Fist)`, leaving ~150–250 qualifying Simplified humans (`WeaponState::NoWeapon`) unparked and visited every single frame at 120–200 FPS (`dt < 33 ms`), running `nativeCombatMovement()`, `nativeMobsiApproach()`, `NpcSimTick::qualifies()`, and `NpcSimTick::due()` only to defer.
   - All NPC state mutations already call `Npc::wakeSociety()` -> `owner.noteIdleNpcChange(*this)`. Tracking `idleNativeParked` separately from `societyWalkParked` keeps `simTiers.nativeCombatNpcTicks` and `simNative` counters exact while allowing all qualifying Simplified NPCs (when `!hasSociety`) to park in the bitmask wheel.
2. **Unnecessary per-frame melee shadow posing and publishing (`npc_melee_shadow.cpp:597-649`, `worldobjects_walk.cpp:591-658`)**:
   - `Npc::wantsMeleeShadowBody()` returns `true` for every `AiNormal` and `AiFar` NPC (100–200 NPCs) plus armed `AiFar2` NPCs even when zero melee swings or fighters exist.
   - `poseMeleeShadowBody()` hits a single global `static std::atomic<uint64_t> serials` across animation workers (cross-core cache-line contention), and `updateMeleeShadow()` takes `shadowMutex` and deep-copies `std::vector<MeleeBodyCapsule>` on the main thread.
   - `CollisionWorld::stepShadowBlades()` only queries `shadowBodies` when an active blade swing exists (`hasShadowBlades`). Pinning the armed player + fighters + bystanders within `BladeReach = 400 cm` in `pinAnimationLodTargets()` lets `wantsMeleeShadowBody()` return `false` for all non-combat NPCs (except when `Bench::bodyTracing()` or `NpcMeleeShadow::checking()`), and replacing global `serials` with a per-NPC counter removes cross-core atomic contention.
3. **`Interactive` wake storm & parked-animated ping-pong (`interactive.cpp:277-360, 1157-1166`, `worldobjects.cpp:755-788`, `worldobjects_animtail.cpp:94-129`, `mdlvisual.cpp:1074-1099`, `effect.h/.cpp`)**:
   - `Interactive::setState(int st)` calls `wake()` **before** `if(st == state) return;`, so every occupied bed/bench/chair wakes itself every frame, setting `animStatic = false`, locking `interactiveWakeLock`, and forcing `std::sort(activeAnimInteractives)` + `updateAnimation(dt)`.
   - Parked animated interactives call `noteInteractiveTickActive()` every frame, triggering lock + append + `std::sort(activeTickInteractives)`, only for `WorldObjects::tick` to skip `if(i->isParked()) continue;` and immediately strip them back out.
   - Static interactives with looped non-rotating `untilStop` `Effect`s (campfires, stoves, braziers) never become `animStatic` even though `Effect::tick(dt)` is a no-op when `emSelfRotVel == Vec3()`.
   - Guarding `interactiveWakeLock` with an atomic empty flag and tracking `anyBecameStatic` avoids unconditional per-frame lock/compaction overhead.
4. **Empty sound dispatch in `MoveTrigger::emitSound` (`movetrigger.cpp:127`)**:
   - Looping movers (windmills, waterwheels, harbor boats) call `emitSound(sfxMoving)` every tick even when `sfxMoving.empty()`, allocating `std::string("")` and locking `WorldSound::sync`.
5. **Per-NPC `world_logic` wastes (`pose.h/.cpp`, `npc.cpp`, `npc_visual.cpp`, `npc_observation.cpp`, `inventory.h/.cpp`, `attention.cpp`)**:
   - `Pose::hasLayerEvents` counts `d.gfx` (footstep sound events), which are only consumed by `isPlayer()` or `NpcLogicAudit::enabled()`. Tracking `hasNonGroundEvents` lets non-player NPCs skip `Animation::EvCount` + `Pose::processEvents` during walking/running.
   - `Npc::updateQuiver()` runs `invent.itemCount(st.ammo)` linear scan every tick for every bow-equipped NPC. Caching against a monotonic `Inventory::changeVersion()` eliminates repeated scans.
   - `Npc::BodyMovementTrace` (`npc.cpp:71`) calls virtual `Bench::bodyTracing()` before checking `npc.currentTarget != nullptr`; `Npc::traceVisibilityDiagnostic` (`npc_observation.cpp:117`) checks 3 globals before `currentTarget == nullptr`; `Attention::tick` (`attention.cpp:116`) calls `canLook(self)` before `qDistTo(*pl) > NearHero*NearHero`.
6. **Render / encoding wastes (`renderer.cpp:1050`, `vpoolcache.h/.cpp`, `drawclusters.h/.cpp`, `visualobjects.cpp`)**:
   - `renderer.cpp:1050` calls `cmd.setFramebuffer({{sceneLinear, Preserve, Preserve}})` right before `drawReflections()`, which immediately switches to `raw` (`renderer_reflections.cpp:218`) with zero draws — wasting 1 full Vulkan render pass + `VCommandBuffer::newChunk()` split every frame.
   - `VPoolCache::allocBindless` (`vpoolcache.cpp:415-424`) linearly scans `descriptorKeys` under `std::mutex` on every RT/bindless draw/dispatch. Replacing the scan with an open-addressed hash table gives O(1) lookup.
   - `DrawClusters::patchClusters` (`drawclusters.cpp:339-360`) scans all words between `minW` and `maxW`, and `markClusters` loops per-bit with atomic `fetch_or`. Adding a 2-level summary bitmask (`clustersDurtyL1`), word-level bitmasks in `markClusters`, and batched `markClusters` in `VisualObjects::updateInstance` cuts `clusters_commit` overhead.

## 3. Acceptance Criteria

1. Clean macOS build + all 7 C++ contracts + `engine-platform-link` / `engine-rpg-link` green.
2. Repo guards green: `engine_layers.py check --base origin/main`, `debt.py check --base origin/main`, `check.py run --all`.
3. Headless 24-hour `scripts/bench.sh npc-day-parity`: **100% byte-identical `cmp`** against `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`.
4. Ryzen 3950X 4-scene A/B benchmark (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`): measurable wins across targeted zones with zero regressions.

## 4. Verification Results

### 4.1 Build, Contracts, Repo Guards, and 24-Hour Bit-Exact Parity
- **macOS build**: Clean build (`304/304`, `0` errors) of `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, and 7 C++ contracts (`gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` — 38,233 assertions, `gothic-cloth-contract`, `gothic-instance-storage-contract`, `gothic-reach-contract`). Note: `gothic-workers-test` has a pre-existing Clang `-Wunused-lambda-capture` on `const uint64_t pad0..pad7` from PR #2033 on `main` (untouched by Wave 7).
- **Linux/Vulkan build (Ryzen)**: Clean build including `vpoolcache.h/.cpp` open-addressed hash table.
- **Repo guards**: `engine_layers.py check --base origin/main` (`2 → 2`, 0 new), `debt.py check --base origin/main` (green), `check.py run --all` (`33 passed`).
- **Headless 24-hour `npc-day-parity`** (`dev-ubuntu`, `.bench/npc-day-parity-20261204-193534`): **`186 s`** wall time (`188 s` in Wave 6); **`cmp` 100% byte-identical** to `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`.

### 4.2 Ryzen 3950X 4-Scene A/B Benchmark
- **Baseline (Wave 6, PR #2034, pre-#2033)**: `.bench/perf-20261204T145715Z-45147/report.json`
- **Wave 7 (post-#2033)**: `.bench/perf-20261204T160925Z-85655/report.json`
- **Original pre-series baseline**: `.bench/perf-20261203T083255Z-95104/report.json`

| Scene | `melee_shadow` | `npc_simplified_tick` | `world_logic` | `clusters_commit` | `npc_idle_wheel_deferred` | `npc_tail_shadow` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | `0.029 → 0.001 ms` (**`−97.0%`**) | `0.244 → 0.222 ms` (**`−9.0%`**) | `0.741 → 0.721 ms` (**`−2.6%`**) | `0.038 → 0.036 ms` (**`−4.4%`**) | `89.96 → 198.54` (`+108.6`) | `47.77 → 0.97` (`−98%`) |
| `market-walk` | `0.031 → 0.001 ms` (**`−96.9%`**) | `0.263 → 0.242 ms` (**`−8.0%`**) | `0.723 → 0.705 ms` (**`−2.4%`**) | `0.048 → 0.045 ms` (**`−6.7%`**) | `128.15 → 243.70` (`+115.6`) | `50.84 → 0.92` (`−98%`) |
| `forest` | `0.014 → 0.001 ms` (**`−94.0%`**) | `0.257 → 0.233 ms` (**`−9.6%`**) | `0.594 → 0.584 ms` (**`−1.7%`**) | `0.038 → 0.038 ms` (`0.0%`) | `81.60 → 228.49` (`+146.9`) | `20.49 → 0.97` (`−95%`) |
| `combat` | `0.019 → 0.015 ms` (**`−21.3%`**) | `0.281 → 0.246 ms` (**`−12.5%`**) | `0.672 → 0.617 ms` (**`−8.2%`**) | `0.035 → 0.033 ms` (**`−5.1%`**) | `95.63 → 239.91` (`+144.3`) | `15.44 → 8.19` (`−47%`) |

- In `combat` (which ran with zero concurrent Ryzen background upload), **`active_cpu`** dropped `2.233 → 2.191 ms` (**`−1.9%`** vs Wave 6, **`−37.6%`** vs original `3.512 ms`), with `tick −3.3%`, `npc_full_tick −4.3%`, `encode_record −3.2%`, `encode_main −2.0%`, `submit −3.8%`, `interactive_tick −6.3%`, `triggers_tick −5.3%`, and `npc_pre_tick −9.0%`.
- `npc_idle_wheel_deferred` now parks **99.9%+** of all deferred Simplified NPCs (`198.5/198.7` in `market`, `243.7/243.8` in `market-walk`).
- Note on Ryzen rerun: subsequent perf attempts hit GNOME/Wayland 1.00 FPS display sleep (`SM 1710 → 210 MHz`, 10 steps in 10.85 s), unrelated to code changes; `.bench/perf-20261204T160925Z-85655` completed all 4 scenes at 190–199 FPS with 0 stalls.
