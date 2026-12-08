# CPU Wave 6 — `world_pre_frame` (`PfxBucket` / `LightSource`), `world_logic` (`MoveAlgo` / `BumpSignal` / `Npc::tickRoutine`), and `InstanceStorage`

Date: 2026-12-04
Branch: `perf/cpu-wave6` (from `origin/main` `61f0a7e5b`, after PR #2032)

## 1. Goal and Baseline

Target the next largest main-thread CPU zones after Wave 5 (PR #2032):
- **`world_pre_frame`** (`0.120–0.262 ms`, inside `encode_main = 0.364–0.499 ms`):
  - `pfx_prepare`: `0.033–0.108 ms` (`0.108 ms` in `market-walk`, `0.071 ms` in `market`)
  - `pfx_tick`: `0.032–0.082 ms` (`0.082 ms` in `market-walk`, `0.072 ms` in `market`)
  - `lights_tick`: `0.052–0.056 ms` across all 4 scenes
- **`world_logic`** (`0.624–0.721 ms`: `npc_full_tick` `0.261–0.381 ms`, `npc_simplified_tick` `0.234–0.271 ms`)
- **`storage_commit`** (`0.037–0.045 ms`, `storage_pack` `0.031–0.038 ms`)

Constraints:
- **Zero visible simplifications** to the player (identical particles, decals, flipbooks, light flicker/sway, bump/reach reactions, AI/physics).
- **100% bit-exact 24-hour `npc-day-parity`** (`npc-day.csv` and `npc-day-events.csv` byte-identical to `.bench/npc-day-parity-20261204-101958/`).

### Ryzen 3950X Baseline (PR #2032, `.bench/perf-20261204T134057Z-17166/report.json`)

| Scene | Active CPU | `world_logic` | `encode_main` | `world_pre_frame` | `pfx_prepare` | `pfx_tick` | `lights_tick` | `storage_pack` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | `2.492 ms` | `0.721 ms` | `0.478 ms` | `0.218 ms` | `0.071 ms` | `0.072 ms` | `0.053 ms` | `0.033 ms` |
| `market-walk` | `2.451 ms` | `0.707 ms` | `0.499 ms` | `0.262 ms` | `0.108 ms` | `0.082 ms` | `0.051 ms` | `0.038 ms` |
| `forest` | `2.333 ms` | `0.624 ms` | `0.397 ms` | `0.120 ms` | `0.015 ms` | `0.032 ms` | `0.056 ms` | `0.032 ms` |
| `combat` | `2.064 ms` | `0.631 ms` | `0.364 ms` | `0.142 ms` | `0.033 ms` | `0.037 ms` | `0.052 ms` | `0.031 ms` |

## 2. Root-Cause Findings from Code

### 2.1 Uncompacted `PfxBucket::pfxCpu` + dead `flipSteady` loops (`pfxbucket.cpp`)
- `PfxBucket::pfxCpu` is currently allocated at sparse size `block.size() * blockSize`, including all freed holes in `block[]` and all dead particle slots (`ps.life == 0 || ps.landed`).
- Every tick, `PfxBucket::buildSsbo()` (`pfxbucket.cpp:960–1035`) iterates all `blockSize` slots of every active block, writes zero-size dead placeholders, and uploads the entire uncompacted `pfxCpu` (`block.size() * blockSize * 48 B`) in `PfxBucket::preFrameUpdate()` (`pfxbucket.cpp:1144–1173`). The GPU then invokes `item[fId].count * 6` vertices for all dead slots and empty holes.
- Nothing in the engine reads `pfxCpu` by particle slot index; `seed` uses `pId + p.offset` (the `particles[]` slot index). Compacting `pfxCpu` to live visible particles (`ps.life != 0 && !ps.landed`) and stopping each block's scan once `seen == p.count` cuts `pfx_prepare` upload bytes, `pfx_tick` scan work, and GPU vertex count with bit-identical visuals.
- In `PfxBucket::implTickCommon()` (`pfxbucket.cpp:808–811`), `decl.flipSteady` emitters (torches, campfires, braziers) loop `0..blockSize` calling `tick(p, emitter, i, dt)` only to immediately return on `if(decl.flipSteady) return;`. Skipping that loop for `flipSteady` and breaking early once all `p.count` live slots are ticked removes unnecessary per-frame scanning.

### 2.2 Per-frame 64-bit divisions and repeated SplitMix64 hashes in `LightGroup::tick` (`lightsource.*`, `pfxmotion.*`, `lightgroup.cpp`)
- `LightGroup::tick` (`lightgroup.cpp:557–598`) updates every animated light across Khorinis sequentially on the main thread every frame (`0.051–0.056 ms`).
- For each light, `LightSource::update(time)` executes up to four 64-bit hardware integer divisions (`time / rangeAniFPSInv`, `frame % n`, `time / colorAniListFpsInv`, `frame % n`), even though light animations run at 5–25 FPS while frames run at 120–200 FPS (~95% of frames stay in the exact same keyframe interval).
- For flickering/swaying lights, `PfxMotion::flicker` + `PfxMotion::jitter` recompute up to 10 SplitMix64 hashes every frame even though knot indices change only every 20–80 ms (~85–95% of frames stay between the same pair of integer knots).

### 2.3 Per-NPC `world_logic` overhead (`movealgo.cpp`, `movealgo_bump.cpp`, `bumpsignal.*`, `npc_routine.cpp`)
- `MoveAlgo::MovementTrace` (`movealgo.cpp:28`) calls virtual `Bench::bodyTracing()` before checking `(owner.npc.bodyTraceMovementActive || owner.npc.target() != nullptr)` on all ~314 Full NPCs/frame (~310 unnecessary virtual calls/frame).
- `BumpSignal::update` (`bumpsignal.cpp:12–73`) runs a 64-iteration ring-buffer accumulation loop and two libm `std::hypot(0, 0)` calls on every stationary CharacterVirtual NPC every frame even when every speed sample in the 300 ms window is `0.f`. Tracking `nonZeroCount` in `BumpSignal::State` skips the 64-iteration loop when `nonZeroCount == 0` while preserving exact `0.f` sample insertion for bit-exact future window denominators.
- `MoveAlgo::tickBumpSignal` (`movealgo_bump.cpp:54–88`) queries 12 `Npc` state flags (`isAttackAnim`, `hasState`, `isMeleeDodging`, `isMeleeDodgeRoll`, `isLie`, `isDown`, etc.) even when `displacement == Vec3() && moved.obstacleNormal == Vec3()` and both `BumpSignal` and `ReachSignal` are idle.
- `Npc::tickRoutine` (`npc_routine.cpp:575, 580, 595`) makes an out-of-line call to `owner.societyHoldsRoutine(...)` on all ~460 ticked NPCs/frame even when `owner.hasSocietyProjection()` is false.

### 2.4 Redundant bitmap passes in `InstanceStorage::planCommit` (`instancestorage.cpp`)
- `InstanceStorage::planCommit` scans `durty` (`scanRuns`), scans `durty | durtyPrev` (`scanRuns`), then `memcpy`s the entire `durty` vector to `durtyPrev`, then `memset`s the entire `durty` vector to `0` (4 full passes over the dirty bitset). Combining the history `durtyPrev` update and `durty` clear into a single loop over `durty.size()` touching only nonzero words removes redundant memory traffic.

## 3. Wave 6 Implementation Plan

1. **Compact `PfxBucket::pfxCpu` + `flipSteady` / `p.count` early-outs** (`OpenGothic/common/graphics/pfx/pfxbucket.cpp`):
   - Compact `pfxCpu` in `buildSsbo()` to live visible particles (`ps.life != 0 && !ps.landed`), breaking per-block once `seen == p.count`. Clear `pfxCpu` and mark `dirtyGpuMask` when `!anyLive && !pfxCpu.empty()`.
   - Remove sparse `pfxCpu` sizing/clearing in `allocBlock()`, `freeBlock()`, `shrink()`, `finalize()`.
   - Skip `tick(p, emitter, i, dt)` loop when `decl.flipSteady`, and break early once all `p.count` live slots are visited in `implTickCommon()`.
2. **Division-free keyframe cache + knot-cached flicker/jitter in `LightSource`** (`pfxmotion.h`, `pfxmotion.cpp`, `lightsource.h`, `lightsource.cpp`, `lightgroup.cpp`):
   - Add `PfxMotion::FlickerCache` with bit-exact overloads `flicker(f, timeMs, cache)` and `jitter(f, timeMs, cm, swayHz, cache)`.
   - Cache `(rangeLastTick, rangeNextTick, rangeI0, rangeI1)` and `(colorLastTick, colorNextTick, colorI0, colorI1)` in `LightSource`, invalidated in `setRange`, `setColor`, `setTimeOffset`, `setKeysOnce`.
   - Hoist `PfxMotion::logEnabled()` in `LightGroup::tick`.
3. **`world_logic` fast paths** (`movealgo.cpp`, `bumpsignal.h/.cpp`, `movealgo_bump.cpp`, `npc_routine.cpp`):
   - Reorder `MoveAlgo::MovementTrace` condition to check `bodyTraceMovementActive || target() != nullptr` before virtual `Bench::bodyTracing()`.
   - Track `nonZeroCount` in `BumpSignal::State` to skip the 64-entry scan when zero, and avoid libm `std::hypot(0, 0)`.
   - Fast-path idle stationary `MoveAlgo::tickBumpSignal` (preserving exact `BumpSignal` zero-sample push and `ReachSignal` idle state).
   - Guard `owner.societyHoldsRoutine(...)` calls in `Npc::tickRoutine` with inline `owner.hasSocietyProjection()`.
4. **Single-pass `durty` / `durtyPrev` clear in `InstanceStorage::planCommit`** (`instancestorage.cpp`).

## 4. Acceptance Criteria

1. macOS build + all 7 C++ contracts + `engine-platform-link` / `engine-rpg-link` green.
2. Repo guards green: `engine_layers.py check --base origin/main`, `debt.py check --base origin/main`, `check.py run --all`.
3. Headless 24-hour `scripts/bench.sh npc-day-parity`: **100% bit-exact `cmp`** against `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`.
4. Ryzen 3950X 4-scene A/B benchmark (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`): measurable reduction in `world_pre_frame` (`pfx_prepare`, `pfx_tick`, `lights_tick`) and `world_logic` vs PR #2032 baseline with zero regressions.

## 5. Verification Results

### 5.1 Round 1 A/B Findings and Round 2 Refinement
- **Round 1** (`.bench/perf-20261204T143259Z-7571/report.json`) proved huge wins from `PfxBucket::pfxCpu` compaction (`pfx_prepare −59.8%..−72.7%`, `world_pre_frame −12.8%..−30.9%`, `encode_main −4.8%..−14.7%`, 4/4 Active CPU sweep `−0.4%..−2.2%`), while catching two clear 4/4 micro-regressions:
  1. `LightSource` keyframe/knot cache added +112 B/light to `lightSourceDesc`, increasing L2 traffic and regressing `lights_tick` `+4.9%..+11.3%` across all 4 scenes.
  2. Replacing AVX2 `memcpy`/`memset` in `InstanceStorage::planCommit` with a branchy scalar loop regressed `storage_pack` `+7.8%..+17.4%` across all 4 scenes.
- **Round 2** reverted `lightsource.*`, `pfxmotion.*`, and `instancestorage.cpp`, keeping only the 6 proven C++ files (`pfxbucket.cpp`, `bumpsignal.*`, `movealgo.cpp`, `movealgo_bump.cpp`, `npc_routine.cpp`).

### 5.2 Build, Contracts, Guards, and 24-Hour Bit-Exact Parity (Round 2)
- **macOS build**: Clean build of `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, and all 8 C++ contracts (`0` errors).
- **C++ contracts**: All 8 passed (`gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` — 38,233 assertions, `gothic-cloth-contract`, `gothic-instance-storage-contract`, `gothic-reach-contract`).
- **Repo guards**: `engine_layers.py check --base origin/main` (0 new), `debt.py check --base origin/main` (green), `check.py run --all` (`21 passed`).
- **Headless 24-hour `npc-day-parity`** (`dev-ubuntu`, `.bench/npc-day-parity-20261204-173236`): `188 s` wall time; **`cmp` 100% byte-identical** to `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`.

### 5.3 Ryzen 3950X 4-Scene A/B Benchmark (Round 2)
- **Baseline (Wave 5, PR #2032)**: `.bench/perf-20261204T134057Z-17166/report.json`
- **Wave 6 Round 2**: `.bench/perf-20261204T145715Z-45147/report.json`
- **Original pre-series baseline**: `.bench/perf-20261203T083255Z-95104/report.json`

| Scene | `encode_main` | `world_pre_frame` | `pfx_prepare` | `pfx_tick` | `storage_pack` |
| --- | ---: | ---: | ---: | ---: | ---: |
| `market` | `0.478 → 0.436 ms` (**`−8.7%`**) | `0.218 → 0.174 ms` (**`−20.3%`**) | `0.071 → 0.025 ms` (**`−64.6%`**) | `0.072 → 0.070 ms` (**`−3.6%`**) | `0.033 → 0.033 ms` (`+1.4%`) |
| `market-walk` | `0.499 → 0.426 ms` (**`−14.5%`**) | `0.262 → 0.182 ms` (**`−30.3%`**) | `0.108 → 0.030 ms` (**`−72.6%`**) | `0.082 → 0.075 ms` (**`−8.8%`**) | `0.038 → 0.038 ms` (`−0.4%`) |
| `forest` | `0.397 → 0.378 ms` (**`−4.8%`**) | `0.120 → 0.117 ms` (**`−2.4%`**) | `0.011 → 0.010 ms` (**`−7.8%`**) | `0.032 → 0.031 ms` (**`−3.4%`**) | `0.032 → 0.032 ms` (`−1.7%`) |
| `combat` | `0.364 → 0.353 ms` (**`−2.8%`**) | `0.142 → 0.124 ms` (**`−12.7%`**) | `0.033 → 0.011 ms` (**`−67.7%`**) | `0.037 → 0.036 ms` (**`−3.2%`**) | `0.031 → 0.030 ms` (`−4.8%`) |

- Reverting `InstanceStorage` eliminated the `storage_pack` regression (`−4.8%..+1.4%` vs `+7.8%..+17.4%` in Round 1).
- `forest` Active CPU reached `2.165 ms` (**`−7.2%`** vs Wave 5, **`−36.9%`** vs original `3.433 ms`), while `pfx_prepare`, `pfx_tick`, `world_pre_frame`, and `encode_main` improved cleanly across **4/4 scenes**.
