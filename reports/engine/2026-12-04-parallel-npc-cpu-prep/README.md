# Parallelization of CPU-tic NPC, pool `Workers` and preparation of frame commands

- **Date:** 2026-12-04
- **Branch:** `feat/parallel-npc-cpu-prep` (from `origin/main` = `80a9956f6`, after PR #2028 and #2029)
- **Productivity objective:** moving to the **1 000 000 individual NPC at 120 FPS (8,33 ms/frame)** target without any noticeable simplifications and with strict beat 24-hour parity of simulation (`npc-day-parity`).
- **Check-in test bench:** exclusively remote **Ryzen 3950X** machines (Linux Vulkan, C++ contracts, `scripts/perf.sh`, `scripts/island.sh`, e2e) and **`dev-ubuntu`** (screenless 24-hour `npc-day-parity`), without runs and builds on the MacBook.

---

## 1. Root bottlenecks by code

1. **Pool overheads `Workers` (`Jivat/common/utils/workers.{h,cpp}`):**
   - Every challenge `parallelFor` / `parallelTasks` allocated `std::function<void(void*,size_t)>` for large circuits (e.g `updateNpc` in `WorldObjects::updateAnimation`).
   - Each 16 snatch-up `std::mutex sync` at the end of the (`complete()`) even when it is not the last;  `parallelTasks(N)` causes the flow to go to `std::this_thread::yield()` instead of participating in the work, and `N > MAX_THREADS` requires `N` awakenings.
   - The designer has always created 16 streams, regardless of the `maxThreads()`.
   - No protection against nested `parallelFor`/`parallelTasks` call from the workman.
2. **Parallel prefetch movement NPC (`worldobjects_npctick.cpp`):**
   - The default threshold `JIVAT_PARALLEL_MOVE` stood in `256` moving NPC; in the middle clusters (64–255 simultaneous NPC) read-only request Jolt remained consistent.
   - Lowering the default threshold to `64` (with fast 7/8 tick scan skip on `lastMovingNativeCount < 32` and `JIVAT_PARALLEL_MOVE=0` switch) saves `0` overhead in the quiet Khorinis and includes a parallel prefetch clustered 4before **100 % battered 24-hourly parity**.
3. **Identity scan `npcBodyCandidatesOrder` in `WorldObjects::catchUpAnimation` (`worldobjects.cpp`):**
   - The `!animLodPinned.empty()` condition is almost always true in Khorinis due to long-range monster skirmishes, even when no fixed fighter has a squat `bodySuspended()`. Replacing `pinnedBodySuspended` with precision check removes extra reason to run scan.
4. **Consistent CPU-preparation of the frame (`WorldView::preFrameUpdate`, `PfxObjects`, `LightGroup`, `VisualObjects`):**
   - `pfxGroup.tickEmitters`  `gLights.tick` + `gLights.ensureSpatialGrid()` is fully independent to phase `PfxBucket::buildSsbo()`.
   - `PfxBucket::buildSsbo()` takes the mutex `LightGroup::sync` and mutates `spatialStamp` when reading nearby light sources, which does not allow it to be called in parallel.
   - `VisualObjects::preFrameUpdateTrees()`  `treeIds` was bypassed in one stream, even on scenes with thousands of (trees lock-free `DrawClusters::markClusters`).

---

## 2. Implementation (final round 3)

1. **`Workers` (`common/utils/workers.{h,cpp}`, `tests/workers_test.cpp`):**
   - Replaced `std::function` with zero-alloc springboard `(WorkFn, const void* workCtx)`.
   - Retained rapid single awakening through `sync` (`notify_all()` at `active >= numWorkers`, `notify_one()` × `active` at `active < numWorkers` – without 16 of individual mutex /futex calls on the main stream).
   - Only the last completed workman takes `sync` for `workDone.notify_one()` (minus 15/16 mutex captures on each animation pass); flow-causing `completedWorkers.load(acquire) == active` checks without `sync` capture on fast track.
   - The caller stream participates in `parallelTasks(N, fn)` via work-stealing `indexedLoop()` (with `N <= 1` – without the pool waking up;  `N > 1` is a `min(N - 1, numWorkers)` workman).
   - Added `thread_local bool inWorkerThread` (safe recursive fallback), the creation of exactly `maxThreads()` flow, and stress test 64 posture `parallelTasks` plug-in `workers_test.cpp`.
2. **Moving NPC and `catchUpAnimation` (`worldobjects_npctick.cpp`, `worldobjects.cpp`):**
   -  `JIVAT_PARALLEL_MOVE` = `64` (`=0` switches off, `numWorkers = min(maxW, (n + 15) / 16)`, chunk `4`).
   - Exact `pinnedBodySuspended` filter in `WorldObjects::catchUpAnimation`.
3. **Parallel training of the staff (`lightgroup.{h,cpp}`, `pfxobjects.{h,cpp}`, `pfxbucket.{h,cpp}`, `worldview.cpp`, `visualobjects.cpp`):**
   - `LightGroup::ensureSpatialGrid()` + lock-free read-only `LightGroup::nearLightsReadOnly(...)` (stack deduplication of 64 records + overflow vector, without `sync` capture and without mutation `spatialStamp`).
   - `PfxObjects::tick` divided into `tickEmitters(ticks)` + `buildAllSsbo(bool parallel)` (in parallel with `≥ 16` non-empty packets with `nearLightsReadOnly`) and `worthParallelTick()` (threshold for active dynamic particles `≥ 200`).
   - `WorldView::preFrameUpdate` ( `JIVAT_PARALLEL_PREP=0`)switch: overlaps `pfxGroup.tickEmitters` with `gLights.tick` + `gLights.ensureSpatialGrid()` via `Workers::parallelTasks(2, ...)`, then causes `pfxGroup.buildAllSsbo(true)`.
   - `VisualObjects::preFrameUpdateTrees()` parallelizes the passage through `treeIds` by buns on 64 at `treeIds.size() >= 256` (with `JIVAT_PARALLEL_PREP != 0` and QQ `!verify`).

---

## 3. Iterations and measurements Ryzen 3950X + `dev-ubuntu`

### 3.1. Diagnostics of 1–2 Rounds and the effect of Round Corrections 3

- **Round 1** (`.bench/perf-20261204T124012Z-20904`): `workWait.notify_all()` + `workerSpinIters=128` it has been used to wake up all 16 streams even on `parallelTasks(2)`, spending cgroup `CPUQuota=400%` (`market active_cpu = 2.691 мс`).
- **Round 2** (`.bench/perf-20261204T130203Z-55685`): 16 some `WorkerSlot` (`16× mutex + cv.notify_one()`) have been removed from spin, but have slowed 16-threaded `animation_npc_pass` outputs on the spin `+0.012…+0.024 мс` (`market active_cpu = 2.757 мс`).
- **Symmetrical A/B/C/C/B/A on one binary (`market`, `.bench/perf-20261204T131852Z-80365`, 2 rounds per variant):** confirmed that the bias against Wave 3 was due to a different build/base, and within one `on` binary, the faster `off`: `world_pre_frame 0.227 → 0.206 мс` (**`−9.3%`**), `encode_main 0.491 → 0.465 мс` (**`−5.3%`**), `active_cpu 2.652 → 2.597 мс` (**`−0.055 мс` / `−2.1%`**).
- **Round 3 (final)** (`.bench/perf-20261204T140308Z-55108`): single-back `sync`-wake + 1 lock speeded up `active_cpu` vs. 2 Round on **`−0.145 мс`** in `market`, **`−0.043 мс`** in `market-walk` and **`−0.083 мс`** in `combat`.

### 3.2. Final measurements for Ryzen 3950X + RTX 3080 (1080p)

#### 4-stage-run 3 (`.bench/perf-20261204T140308Z-55108`)

| Scene | `tick` (ms) | `world_logic` (ms) | `finish_step` / `anp` (ms) | `world_pre_frame` (ms) | `encode_main` (ms) | `encode_record` (ms) | `active_cpu` (ms) | vs Round 2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | `0.979` | `0.764` | `0.452 / 0.305` | **`0.208`** | **`0.468`** | `0.644` | **`2.612`** | **`−0.145 мс` (−5.3%)** |
| `market-walk` | **`0.908`** | **`0.697`** | `0.530 / 0.356` | **`0.252`** | **`0.497`** | `0.524` | **`2.520`** | **`−0.043 мс` (−1.7%)** |
| `forest` | `0.866` | `0.699` | `0.509 / 0.351` | `0.136` | `0.417` | `0.629` | `2.484` | `+0.002 мс` |
| `combat` | `0.889` | `0.688` | `0.418 / 0.291` | `0.161` | `0.389` | `0.511` | **`2.255`** | **`−0.083 мс` (−3.6%)** |

#### Single-binary symmetrical A/B (`off` vs `on`, 2 round, heated GPU)

| Scene | Run | `tick` (`off → on`) | `finish_step` (`off → on`) | `world_pre_frame` (`off → on`) | `active_cpu` (`off → on`) | Δ `active_cpu` | `frame_mean` (`off → on`) |
|---|---|---:|---:|---:|---:|---:|---:|
| `market` | `perf-20261204T131852Z-80365` | `1.001 → 0.988` | `0.444 → 0.436` | `0.227 → 0.206` (**−9.3%**) | `2.652 → 2.597` | **`−0.055 мс` (−2.1%)** | `5.197 → 5.190` |
| `forest` | `perf-20261204T141758Z-81127` | `0.836 → 0.811` | `0.494 → 0.477` | `0.123 → 0.132` | `2.410 → 2.356` | **`−0.054 мс` (−2.2%)** | `5.197 → 5.152` |

### 3.3. 24-clock-parity (`dev-ubuntu`, headless lockstep)

- Round run 3 (`.bench-out/npc-day-parity-r3`, 201 s exit 0) vs consecutive `JIVAT_PARALLEL_MOVE=0` (`.bench-out/npc-day-parity-serial-move`, 194, exit 0):
  - `npc-day.csv`: **304 318  100 % bitwise match** (`cmp` exit 0).
  - `npc-day-events.csv`: **12 265  100 % bitwise match** (`cmp` exit 0).

### 3.4. Contracts, receptions and guards

- **C++ contract Ryzen (`~/gothic-ai/e2e/3l7ailbg/build`):** `gothic-workers-test` (9/9, including 64 stress test of the `parallelTasks`), `gothic-taa-test` (13 481), `gothic-anim-tail-test`, `gothic-instance-storage-contract`, `gothic-physics-contract`, `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link` - all green.
- **Guards:** `engine_layers.py check --base origin/main` (`2 → 2`, `+0` ) `debt.py check --base origin/main` (PASS), `check.py plan` (0 of Python-affected tests).
- **`scripts/island.sh` on Ryzen:** **PASS** (`passed: true`, `835/835`  `900` of the frames, `1 495` of the tracked paths, `forbidden_paths: []`, `failures: []`).
