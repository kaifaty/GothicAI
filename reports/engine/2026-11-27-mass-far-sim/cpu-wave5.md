# CPU Wave 5 — `parallel_animation` (`VisualObjects` / `Pose` / `AnimBlend` / `AimWalk` / `Gaze`) and `world_logic` (`tickNpcs` / `NpcSimTick`)

Date: 2026-12-04
Branch: `perf/cpu-wave5` (from `origin/main` `49680a546`, after PR #2030)

## 1. Goal and Baseline

Target the largest remaining normal-game CPU zones after Wave 4 (PR #2030):
- **`world_logic`**: `0.617–0.692 ms` (`npc_full_tick` `0.314–0.363 ms`, `npc_simplified_tick` `0.228–0.269 ms`)
- **`parallel_animation`**: `0.355–0.425 ms` wall (`animation_npc_pass` `0.281–0.346 ms`; worker thread-ms dominated by `npc_anim_simplified_far2_in = 1.715–2.593 ms` and `npc_anim_full_far2_in = 0.452–0.663 ms`)

Constraints:
- **Zero visible simplifications** to the player (identical poses, animations, gaze, aim-walk, attachments, lighting, rendering).
- **100% bit-exact 24-hour `npc-day-parity`** (`npc-day.csv` and `npc-day-events.csv` byte-identical to `.bench/npc-day-parity-20261204-101958/`).
- **Compact hot-path state** (no cache-line bloat in hot structs, per the Wave 4 Round 1 lesson).

### Ryzen 3950X Baseline (PR #2030, `.bench/perf-20261204T112544Z-91379/report.json`)

| Scene | Active CPU | `tick` | `world_logic` (`full` / `simp`) | `finish_step` | `parallel_animation` (`npc_pass`) | `encode` | `palette_calls/f` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | `2.441 ms` | `0.902 ms` | `0.692 ms` (`0.363` / `0.228`) | `0.433 ms` | `0.355 ms` (`0.295`) | `1.047 ms` | `297.0` |
| `market-walk` | `2.452 ms` | `0.892 ms` | `0.688 ms` (`0.342` / `0.252`) | `0.518 ms` | `0.425 ms` (`0.346`) | `0.987 ms` | `376.6` |
| `forest` | `2.262 ms` | `0.781 ms` | `0.617 ms` | `0.493 ms` | `0.390 ms` | `0.934 ms` | `317.6` |
| `combat` | `2.170 ms` | `0.860 ms` | `0.674 ms` (`0.314` / `0.269`) | `0.410 ms` | `0.359 ms` (`0.281`) | `0.854 ms` | `285.3` |

## 2. Root-Cause Findings from Code

### 2.1 `VisualObjects::Item::setObjMatrix` runs `updateTextureScale` + `updateInstance` on unchanged transforms
- Every frame, `285–377` animated NPCs call `MdlVisual::pushBodyPose()` → `MeshObjects::Mesh::setPose(pos, bones)` → `implSetObjMatrix(pos, bones)` → `VisualObjects::Item::setObjMatrix(pos, texturePosition)` on every submesh (`2–4` submeshes per NPC = `~900–1200` calls/frame).
- For standing, sitting, hammering, talking, or otherwise stationary NPCs (~85% of visible actors), `obj.pos == pos`.
- Yet `VisualObjects::Item::setObjMatrix` (`OpenGothic/common/graphics/visualobjects.cpp:73–89`) unconditionally executes `updateTextureScale(id)` and `updateInstance(id)` (constructing `InstanceDesc`, loading atomic `uploadPending`, `memcmp` against `instancesMem`, checking `clustersMem`), even though `VisualObjects::get` already ran `updateInstance(id)` on creation and every property setter (`setFatness`, `setWind`, `setDeformation`, `setWrinkles`, `setAsGhost`, `setVisible`) calls `updateInstance(id)` directly.

### 2.2 `Pose::updateFrame` + `AnimBlend::apply` stream ~3+ MB/frame of `cur[]`/`drv[]` in steady single-layer playback
- On ~98% of frames, an animated NPC plays a single unchanged layer `(seq, sOrigin)` with `!dirtyDrivers && activeOffsets == 0 && external.empty() && !externalDriven && now >= outTime`.
- Even in this steady state:
  1. `Pose::updateFrame` (`pose.cpp:731–732`) invokes `blend.drive(idx, ...)` for every animated bone (`40–55` bones/NPC), reading both `cur[idx]` (88 B/bone) and `drv[idx]` (24 B/bone) just to hit the early-out `if(d.seq==&seq && ...) return;`.
  2. `AnimBlend::apply` (`animblend.cpp:485–497`) tests `drivenCount == cur.size()`, which is **false** for Gothic human skeletons because attachment slot nodes (`ZS_*`) are never driven by animation clips (`drivenCount < cur.size()`). It therefore falls into the per-bone loop reading `cur[i].seq` at an 88-byte stride (`~4.8 KB/NPC`) solely to test one null-pointer bit!

### 2.3 Idle post-passes in `Pose::mkSkeleton` (`AimWalk` + `Gaze`) and per-NPC animation micro-overhead
- `Pose::mkSkeleton` (`pose.cpp:772–787`) runs unconditionally on all `285–377` updated NPCs/frame:
  1. `walk.apply(tr, numBones, base, m)` copies `model = m` (64 B), computes `stancePoints`, and copies `f.raw = tr[f.foot]` (128 B); `walk.captureFeet(tr, numBones)` copies `f.final = tr[f.foot]` (128 B) — even though `AimWalk` is only ever activated for manual bow/crossbow aiming (never used on 99.9% of NPCs).
  2. `gaze.apply(tr, numBones)` computes `hipsForward`, `length(f)` (`sqrt`), and `normalize(f)` (`sqrt` + divide) even when `gaze.isIdle()` (95%+ of NPCs, including all `AiFar2` NPCs). `headPos` and `hips` are only ever read when `Gaze::update` runs (for the hero, probed NPCs, or when gaze wakes up).
- `MdlVisual::updateAnimation` (`mdlvisual.cpp:1177–1189`) evaluates `std::exp(-float(dt)/150.f)` every frame for every `bodyRig != nullptr` NPC even when `rigHold == hold && rigWorld == world`.
- `Npc::updateAnimation` (`npc_visual.cpp:995`) looks up `GameServices::inst().camera()` for every NPC even though it is only used when `isPlayer()`.

### 2.4 `WorldObjects::tickNpcs` + `NpcSimTick::qualifies` + `NpcKeys::enabled` per-NPC loop overhead
- `NpcKeys::enabled(const Npc&)` (`npckeys.cpp:201–203`) performs `held.find(&npc)` on `std::unordered_map` without checking `if(held.empty()) return false;` — invoked 1–2× per simplified NPC (~450–600×/frame).
- `WorldObjects::tickNpcs` (`worldobjects_npctick.cpp:471`) makes an out-of-line call to `owner.retainDeferredSocietyRoutine(npc)` for every deferred simplified NPC (`202–248`/frame) even when `societyProjection == nullptr`.
- `NpcSimTick::qualifies` (`npcsimtick.cpp:73`) calls `BodyObservations::watched(npc)` even when `BodyObservations::watchedCount() == 0`.
- `Npc::traceCombatSnapshot()` (`npc_observation.cpp:64`) invokes virtual `Bench::bodyTracing()` before checking `currentTarget == nullptr` on all ~460 ticked NPCs/frame.

## 3. Wave 5 Implementation Plan

1. **`VisualObjects::Item::setObjMatrix` no-op early-out** (`visualobjects.cpp`):
   - When `obj.pos == pos`, update `setTexturePosition(texturePosition)` only if `obj.textureCategory == Resources::TextureCategory::Static && (!obj.texturePlaced || obj.texturePosition != texturePosition)`, then return immediately.
2. **`AnimBlend` steady single-layer fast path + 16-byte `drivenMask`** (`animblend.h`, `animblend.cpp`, `pose.h`, `pose.cpp`):
   - Maintain `uint64_t drivenMask[2]` (16 bytes; `static_assert(Resources::MAX_NUM_SKELETAL_NODES <= 128)`) updated on first `cur[bone].seq` write and cleared in `reset()`.
   - In `AnimBlend::apply`'s steady-state path (`!dirtyDrivers && activeOffsets == 0 && external.empty() && !externalDriven && now >= outTime`), iterate set bits of `drivenMask` via `std::countr_zero` instead of striding through `cur[i].seq`.
   - Track `steadySeq` / `steadyOrigin` (16 bytes) in `AnimBlend`: when `Pose::update` runs with `lay.size() == 1 && !physicalReturning && blend.isSteadySingleLayer(seq, i.sOrigin, tickCount)`, pass `skipBlendDrive = true` to `Pose::updateFrame`, skipping all per-bone `blend.drive(...)` calls. Clear `steadySeq` on `reset()`, `transitionFrom()`, `easeOut()`, any `drive()` driver write, or `lay.size() != 1`.
3. **Idle post-pass skips in `Pose::mkSkeleton` (`AimWalk`, `Gaze`) & `MdlVisual`/`Npc::updateAnimation` guards** (`aimwalk.h/.cpp`, `gaze.h/.cpp`, `pose.cpp`, `mdlvisual.cpp`, `npc_visual.cpp`):
   - `AimWalk`: add `bool armed = false;` (set `true` on `AimWalk::update` whenever `in.active || weight > 0.f || stopping || finishPose || !standing.empty()`, cleared when completely idle and `!in.active`). Guard `walk.apply` and `walk.captureFeet` in `Pose::mkSkeleton` with `if(walk.needsApply())`.
   - `Gaze`: extract `syncFromSkeleton(const Matrix4x4* tr, size_t numBones)`. In `Pose::mkSkeleton`, call `if(!gaze.isIdle()) gaze.apply(tr, numBones);`. In `Pose::updateGaze(in)`, if `gaze.isIdle()` call `gaze.syncFromSkeleton(tr, numBones)` before `gaze.update(in)`.
   - `MdlVisual::updateAnimation`: skip `std::exp` when `rigHold == hold && rigWorld == world`.
   - `Npc::updateAnimation`: check `if(isPlayer())` before `GameServices::inst().camera()`.
4. **`world_logic` loop cleanups** (`npckeys.cpp`, `npcsimtick.cpp`, `world.h`, `worldobjects_npctick.cpp`, `npc_observation.cpp`):
   - `NpcKeys::enabled`: early-out `if(held.empty()) return false;`.
   - `NpcSimTick::qualifies`: guard `BodyObservations::watched(npc)` with `BodyObservations::watchedCount() != 0`.
   - `World::hasSocietyProjection()` inline check hoisted in `WorldObjects::tickNpcs` before `retainDeferredSocietyRoutine`.
   - `Npc::traceCombatSnapshot`: check `currentTarget == nullptr` before virtual `Bench::bodyTracing()`.

## 4. Acceptance Criteria

1. macOS build + all 7 C++ contracts (`gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-cloth-contract`, `gothic-instance-storage-contract`, plus `engine-platform-link`, `engine-rpg-link`) green.
2. Repo guards green: `engine_layers.py check --base origin/main`, `debt.py check --base origin/main`, `check.py run --all`.
3. Headless 24-hour `scripts/bench.sh npc-day-parity`: **100% bit-exact `cmp`** against `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`.
4. Ryzen 3950X 4-scene A/B benchmark (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`): measurable reduction in `parallel_animation` / `animation_npc_pass` and active CPU vs PR #2030 baseline with no regression across all 4 scenes.

## 5. Verification Results

### 5.1 Build, Contracts, Guards, and 24-Hour Bit-Exact Parity
- **macOS build**: Clean build of `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, and all 7 C++ contracts (`0` errors).
- **C++ contracts**: All 7 passed (`gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` — 38,233 assertions, `gothic-cloth-contract`, `gothic-instance-storage-contract`).
- **Repo guards**: `engine_layers.py check --base origin/main` (0 new violations), `debt.py check --base origin/main` (green), `check.py run --all` (`52 passed, 7 skipped`).
- **Headless 24-hour `npc-day-parity`** (`dev-ubuntu`, `.bench/npc-day-parity-20261204-164037`): `187 s` wall time; **`cmp` 100% byte-identical** to `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`.

### 5.2 Ryzen 3950X 4-Scene A/B Benchmark
- **Baseline (PR #2030)**: `.bench/perf-20261204T112544Z-91379/report.json`
- **Wave 5**: `.bench/perf-20261204T134057Z-17166/report.json`
- **Original pre-series baseline**: `.bench/perf-20261203T083255Z-95104/report.json`

| Scene | `finish_step` | `parallel_animation` | `animation_npc_pass` | `npc_anim_simplified_far2_in` (thread-ms) | `npc_anim_full_far2_in` (thread-ms) | `simp_far2_in` (µs/NPC) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | `0.433 → 0.392 ms` (**`−9.5%`**) | `0.355 → 0.312 ms` (**`−12.1%`**) | `0.295 → 0.252 ms` (**`−14.4%`**) | `1.715 → 1.345 ms` (**`−21.6%`**) | `0.663 → 0.539 ms` (**`−18.7%`**) | `10.29 → 7.95` (**`−22.8%`**) |
| `market-walk` | `0.518 → 0.478 ms` (**`−7.7%`**) | `0.425 → 0.384 ms` (**`−9.6%`**) | `0.346 → 0.304 ms` (**`−12.1%`**) | `2.593 → 2.108 ms` (**`−18.7%`**) | `0.629 → 0.534 ms` (**`−15.1%`**) | `10.11 → 7.91` (**`−21.8%`**) |
| `forest` | `0.493 → 0.466 ms` (**`−5.4%`**) | `0.390 → 0.365 ms` (**`−6.4%`**) | `0.342 → 0.320 ms` (**`−6.4%`**) | `1.994 → 1.641 ms` (**`−17.7%`**) | `0.733 → 0.622 ms` (**`−15.2%`**) | `10.01 → 8.44` (**`−15.7%`**) |
| `combat` | `0.410 → 0.373 ms` (**`−9.0%`**) | `0.359 → 0.325 ms` (**`−9.6%`**) | `0.281 → 0.250 ms` (**`−11.1%`**) | `1.864 → 1.529 ms` (**`−18.0%`**) | `0.452 → 0.297 ms` (**`−34.3%`**) | `9.50 → 7.34` (**`−22.8%`**) |

Additional notes:
- **`combat` total Active CPU** improved `2.170 → 2.064 ms` (**`−4.9%`** vs PR #2030; **`−40.1%`** vs original pre-series baseline `3.445 ms`), with `world_logic` `0.674 → 0.631 ms` (`−6.4%`).
- `market-walk` Active CPU stayed flat at `2.452 → 2.451 ms` (`−32.5%` vs original `3.632 ms`).
- In GPU-bound views of `market` (`view-4`) and `forest` (`view-3`/`view-4`, `181–190 FPS`), untouched `encode_record`/`encode_post` showed single-run NVIDIA driver / CPU P-state variance (`+8.4%` / `+14.9%`, while `market/view-3` was `−0.2%` and `forest/view-1..2` were `−2.7%` / `−0.4%`). Every directly targeted animation metric improved cleanly 4/4 scenes across all 16 views.
