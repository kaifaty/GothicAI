# D5: Publication of streaming in the budget 120 FPSpackaging of the near ring outside the main stream, and 32-bit baskets O(1)

Study Note Before Implementing Step D5 ([`docs/landscape-plan.md`](../../../docs/landscape-plan.md#the-engine-track)) and paragraph 5 [streaming](../2026-11-03-streaming-optimisation/README.md).

## Purpose and orientation

- The goal of the game performance: **120 FPS (≤ 8,33 pics)** without visible simplifications, including the growth of the density of the world geometry to **×16** (`g16`: 7,58 million triangles `NEWWORLD` in 463 pieces and 3,69 million triangles of static mesh).
- Step D acceptance threshold5:
  - 32-bit numbers of baskets (`DrawBuckets::Id`) with search, free slot issuance and disability for **O(1)** (without 16-bit ceiling 65 535 and without line scanning across all baskets).
  - Packaging of the near ring outside the main stream: parallel at start/teleport and in the background pool with priority distance when driving.
  - Publication and unloading of pieces and vobs to the staff budget (`ChunkResidency::WorkBudget = 2 мс`), without multi-millisecond jerks when publishing pieces on ×1 and ×16.
  - Full contract retention: `streaming wait`, first frame after teleport (`streaming-shots`), `vobNearMissing == 0`, `JIVAT_STREAMING=0`, `JIVAT_VOB_STREAMING=0`, 24 hour `npc-day-parity` bit match and all contracts C++.

## Basic measurement on Ryzen (until edited, `origin/main` `67c8ce178`)

Conditions Ryzen 3950X, RTX 3080 10 GB Vulkan + RT/GI by default, window `800×600`, `gq quiet --display-exclusive`, `JIVAT_ENABLE_FRAME_PROFILE=ON`, `JIVAT_ENABLE_APP_CADENCE=ON`, `JIVAT_CONTENT=`, `JIVAT_TEXTURES=`, `JIVAT_LOADPROBE=1`.
- **×1:**  `NEWWORLD` (403 piece, 473 thousand triangles, `glb_reads=403`).
- **`g16` (×16):** a copy of `content-convert stress-base --subdivide 2` (463 baked `.wcb` piece, 7,58 million landscape triangles 3,69 million triangles in a 1351 static mix).

| Metric (`streaming-flythrough`) | Base ×1 | Base `g16` (×16) |
|---|---:|---:|
| `landscape_pack` (25 Near-chunks at start), ms | **149,5** (`read 68,6`) | **586,6** (`read 88,3`) |
| `landscape_view` (start Near), ms | **246+** | **833,9** |
| Warming up: Far-piece publications | 359 | 419 |
| Warming up: publication Far p50 / p90 / p99 / max, MS | 0,315 / 0,909 / **1,496** / **21,442** | 0,386 / **5,068** / **11,860** / **15,020** |
| Warming up  > 2 ms/ > 5 ms/ > 8,33 ms | 1 / 1 / 1 | **92 / 42 / 13** |
| Warming up: frame `dt` p95 / p99, MS | 16,22 / 16,49 | 16,31 / **32,64** |
| Warming up: > 8,33 ms / > 16,67 ms | 666 / 31 | **1169 / 154** |
| Warming up: `world_pre_frame` p99 / max, ms | 2,111 / 2,941 | **6,121 / 7,749** |
| Warming up: `clusters_commit` p99 / max, ms | 0,247 / 0,444 | **2,632 / 4,608** |
| Warming up: `bucket_publish` p99 / max, ms | **1,481 / 1,860** | **1,632 / 2,400** |
| Warming up: `bindless_rebuild` p99 / max, MS (challenges) | 0,579 / 1,543 (369) | 0,670 / 1,668 (476) |
| Warming up: `encode` p99 / max, ms | 7,804 / 192,115 | **16,409 / 548,780** |
| Route `run`: p50 / p99 / max, MS | 4,999 / 5,785 / 35,185 | 4,999 / 6,026 / 18,985 |
| Route `fly`: p50 / p99 / max, MS | 4,998 / 6,333 / 27,871 | 4,998 / 7,561 / 18,910 |
| `buckets_total` framed | 5 476 | 5 476+ |
| Memory of landscape pages on GPU, MIB | 44,14 (4 strap.) | 749,08 (52 strap.) |

## Code audit: the exact reasons for jerks

1. **`DrawBuckets` (`Jivat/common/graphics/drawbuckets.{h,cpp}`):**
   - `DrawBuckets::Id::id` — `uint16_t` (ceiling 65 535); `bucketId` also packed in 16 bit in `DrawClusters::Cluster` / `shader/scene.glsl` (`bucketId_commandId`), intermediate VSM buffer (`vsm_cull_meshlets.comp` → `vsm_pack_draws.comp`), `MAT_CLUSTER_LEVEL` (`main.vert` / `main_gbuffer.frag` / `main_water.frag` / `main_translucent.frag`), `TreeBoughRender::command` and `LandscapeSeamField` (`SeamWords = 8`).
   - `alloc(StaticMesh)` makes two `O(B)` linear passes across all ~5 500 baskets (Coincidence search + empty slot search); `alloc(AnimMesh)` makes a linear pass and does not reuse free slots; `invalidate(StaticMesh)` linear `O(B)`.
   - `publishBuckets()` with each `cpuDirty`, all `std::vector<BucketPub>` is redistributed and the ~55 000 of the reference counters is copied (**1,5–2,4 ms** per frame of each publication).
2. **`LandscapeSeamField` (`Jivat/common/graphics/landscapeseamfield.{h,cpp}`, `mesh/landscape.cpp`):**
   - When a piece of `Landscape::init()` is published, it causes `seams->addChunk()`, which hashes all the ribs of all the main streams L0- triangulars of the piece (`unordered_map<EdgeKey, EdgeEntry>`before 150 thousands of smears on a tight `g16`-A piece of it **11,86–15,02 ms** in `publish()`).
   - In the same frame, `LandscapeSeamField::commit()` inside `world_pre_frame` reunites all the seams of all the 463 pieces reconfigures global `borderMap` across all the edges of the world and repacks all 256×256 SSBO (**6,12–7,75 ms** in every warm-up frame `g16`).
3. **`DrawClusters::commit()` (`Jivat/common/graphics/drawclusters.cpp`):**
   - The size of `clustersGpu` is rounded only to 4 KiB (`0xFFF`), so almost every piece publication overshoots the and re-infuses the entire multi-megabyte cluster buffer (**2,63–4,61 ms** on `g16`, plus pressure on staging/fence in the clusters `encode`).
4. **`WorldView::LandscapeStreaming` and `VobStreaming` (`Jivat/common/graphics/worldview.cpp`, `common/world/chunkresidency.cpp`):**
   - One background packing stream with `readyCount == 0` condition and FIFO `jobs` queue without distance priority.
   - When a piece enters `Near`, the package is synchronously on one main stream (**586,6 ms** for 25 Near pieces on `g16`), without parallelism at start/teleport and without background preparation/budget for smooth movement.
   - `LandscapeStreaming` looks for a piece index linear `std::find_if` instead `residency.indexOf(id)`.
   - `ChunkResidency::update()` copy `std::map` of listeners at each transition of each piece.
   - `VobStreaming` it processes `pending` in FIFO without distance priority and publishes/releases `Near`/`Outside` without budget when driving.

## Architecture D5

1. **32- `O(1)` + incremental bit baskets publish/commit:**
   - `DrawBuckets::Id` (`uint32_t`), `VisualObjects::Item::bucketId()` (`uint32_t`), `TreeBoughRender::command(..., uint32_t)`.
   - `DrawClusters::Cluster` and `shader/scene.glsl`: separate fields `uint32_t bucketId`, `uint32_t commandId` (48 B `alignas(16)`), update all 7 compute shaders and `tests/vsm_pair_cap_test.h`.
   - Intermediate VSM-payload (`vsm_cull_meshlets.comp` → `vsm_pack_draws.comp`): Complete 32-bit `bucketId` in `.z`;  `.w` — `(commandId << 16) | (entry & 0x1FFF) | ((geometry >> 3) & 0xE000)` (`entry < 4096 < 0x1FFF`, collision with `VSM_PAIR_SKIP = 0xFFFFFFFF` is impossible).
   - `MAT_CLUSTER_LEVEL` (`main.vert`, `main_gbuffer.frag`, `main_water.frag`, `main_translucent.frag`): 24- `bucketId` (`0x00FFFFFF`, up to 16,7 million baskets) + 6 bit `clusterLevel` in 24.29 bits + `CanopyVertexNormal`/`BoughJointTag` flags in bits 30.31.
   - `LandscapeSeamField` / `LandscapeBlend` / `landscape_blend.glsl`: `uint32_t bucketA/bucketB`, `SeamWords = 9`.
   -  `DrawBuckets`: `staticIndex`/`animIndex` hash indexes for `(mesh, page, tex, alpha)`, `meshBuckets[&mesh]` for `O(1)` `invalidate()`,  `freeBuckets` stack for `O(1)` reuse slots in both `alloc()`, incremental `pubBuckets` update only for `dirtyPubBuckets`.
   - In `DrawClusters::commit()`: geometric growth of `clustersGpu` (a multiple of 256 CIB, step ≥ × 1,5) so that `patchClusters` is triggered on publications instead of a complete overburdening.
2. **Out-of-stream packaging of seams and near ring:**
   - Extraction of the raw seams and edges of the piece (`LandscapeSeamField::extractRaw`) is transferred to the background stream of `LandscapeStreaming::pack()`, next to the `PackedMesh`. On the main stream in `Landscape::init()`, only O(seams) substitution is performed `submeshIdx → (bucketId, matKey)`.
   - In `LandscapeSeamField::commit()`: incremental maintenance of interchance joints (match only the edges of the changed pieces and their neighbors, cache `allSeams` and reuse `packSeamGrid` buffers), without going through all 463 pieces on each frame.
   - In `LandscapeStreaming`: pool of workflows (up to 4 streams, respecting `Workers::serialExecution()`), limited buffer of ready-made `MaxReadyPacks = 8` packages, priority choice of tasks for the minimum Chebyshev distance to the hero / camera (Near ring strictly earlier Far).
   - On `firstUpdate || residency.viewJumped()` (start and teleport): the missing Near pieces are collected by batch and packed with a **parallelly** work pool, then published before the frame (first frame after teleport and all contracts remain complete).
   - In smooth motion (`!firstUpdate && !viewJumped()`): Near pieces do not pack synchronously on the main stream - they are put in the head of the priority queue of the workers (if not already ready from preload) and published from the frame budget immediately upon readiness.
3. **Publication and unloading of personnel to the budget:**
   -  `LandscapeStreaming`: index search via `residency.indexOf(id)`, cooperative publication of finished pieces (Near priority before Far, no more than one Far piece per frame within `WorkBudget`) and budget `Outside` unloading when driving.
   -  `VobStreaming`: `pending` 's priority in distance to the hero/camera; synchronous publication of Near on `firstUpdate || viewJumped()`, budget publication/unloading in smooth motion.
   -  `ChunkResidency::update()`: Take a snapshot of listeners once on `update()`, not copy `std::map` at every hop.

## Acceptance plan

1. **Ryzen `streaming-flythrough` (`gq quiet`, ×1 and `g16` ×16):** before/after comparisons of `landscape_pack`, `Far publish p99/max`, `WARMUP dt p99`, `world_pre_frame`, `clusters_commit`, `bucket_publish`, `run`/`fly` p99/max and GPU memory.
2. ** C++ Contracts on Ryzen:** `Gothic2Notr`, `gothic-material-texture-test` (including `vsm_pair_cap_test`), `gothic-worldbase-contract`, `gothic-wcb-contract`, `gothic-taa-test` ( `LandscapeBlend::nearestSeam`), `engine-platform-link`, `engine-rpg-link`, and a new unit test in the `gothic-material-texture-test` on >65 535 basket / `O(1)` reuse & `invalidate()`.
3. **24-clock-time `npc-day-parity`  `dev-ubuntu`:** bit-bit `cmp` standard `.bench/bench-out-archive/npc-day-parity-serial-move/`.
4. **Repo-guardians:** `engine_layers.py`, `debt.py check --base origin/main`, `commit_identity.py check --base origin/main`, `large_files.py check --base origin/main`, `scripts/check.py plan/run`.

## Results and verification (2026-12-05)

###  `streaming-flythrough` measurements on Ryzen (`gq quiet`, ×1 and QQ `g16` ×16)

| Metric (`streaming-flythrough`) | Base ×1 | D5 ×1 | Change of change ×1 | Base `g16` (×16) | D5 `g16` (×16) | Change of change `g16` |
|---|---:|---:|---:|---:|---:|---:|
| `landscape_pack` (25 Near-chunks), MS | 149,5 | **24,7** | **−83,5 % (6,1×)** | 586,6 | **130,7** | **−77,7 % (4,5×)** |
| `landscape_view` (landscape start), MS | 506,5 | **159,7** | **−68,5 % (3,2×)** | 833,9 | **345,0** | **−58,6 % (2,4×)** |
| Warming up: publication Far p50 / p90, MS | 0,315 / 0,906 | **0,270 / 0,561** | −14 % / **−38 %** | 0,386 / 4,953 | **0,275 / 1,242** | −29 % / **−74,9 % (4,0×)** |
| Warming up: publication Far p95 / p99, MS | 1,121 / 1,496 | **0,717 / 0,915** | −36 % / **−39 %** | 6,845 / 11,860 | **1,706 / 4,838** | **−75,1 % / −59,2 %** |
| Warming up  Far > 2 / > 5 / > 8,33 ms | 1 / 1 / 1 | **0 / 0 / 0** | **−100 %** | 92 / 42 / 13 | **17 / 4 / 2** | **−82 % / −90 % / −85 %** |
| Warming up: `bucket_publish` p99 / max, ms | 1,485 / 1,860 | **0,019 / 0,818** | **−98,7 % (78×)** | 1,658 / 2,400 | **0,028 / 0,654** | **−98,3 % (59×)** |
| Warming up: `world_pre_frame` p99 / max, ms | 2,132 / 2,941 | **0,443 / 3,265** | **−79,2 % (4,8×)** | 6,309 / 7,749 | **0,483 / 9,592** | **−92,3 % (13,1×)** |
| Warming up: `clusters_commit` p99, ms | 0,253 | **0,160** | **−37 %** | 2,793 | **1,630** | **−42 %** |
| Warming up: `encode` p99, ms | 7,922 | **5,156** | **−35 %** | 18,323 | **10,612** | **−42 %** |
| Warming up: frame `wall` p99 / > 16,67 ms | 13,26 / 16 | **11,89 / 23** | −10 % | 32,63 / 141 | **22,37 / 42** | **−31 % / −70 %** |
| Route `run`: p50 / p99, MS | 4,999 / 5,785 | **4,999 / 5,826** | parity (< 8,33 ms) | 4,999 / 6,026 | **4,998 / 5,865** | **−2,7 % (< 8,33 ms)** |
| Route `fly`: p50 / p99, MS | 4,998 / 6,333 | **4,999 / 6,398** | parity (< 8,33 ms) | 4,998 / 7,561 | **4,998 / 7,645** | parity (< 8,33 ms) |
| Memory of landscape pages on GPU, MIB | 44,14 (4 strap.) | 44,14 (4 strap.) | 0 | 749,08 (52 strap.) | 749,08 (52 strap.) | 0 |

Note on single peaks `g16` (2 from 420 publications: 33,59 and 14,68 ms; other 418/420 ≤ 6,25 ms, 403/420 ≤ 2)ms peaks correspond to the system allocation of new 16 MiB GPU pages (`vkAllocateMemory`, 52 of = 755 MiB page) and waiting for the staging driver ring with intensive 200 chunks / s heating; no peaks on ×1 (`max = 1,102 мс`, `0 > 2 мс` from the 360).

### Contracts, Visual Parity and Determinism

- **Assembling on Ryzen (`-Wall -Wconversion -Werror`):** `Gothic2Notr`, `gothic-material-texture-test`, `gothic-wcb-contract`, `gothic-taa-test`, `gothic-worldbase-contract`, `engine-platform-link`, `engine-rpg-link` — without warning.
- **`gothic-material-texture-test --d5-buckets` (Ryzen):** PASS (9 checks 70 000 live 32-bit  > 65 535, O(1) dedup/invalidate/reuse, 32-bit grid `LandscapeBlend::packSeamGrid`/`nearestSeam`).
- **`gothic-material-texture-test --vsm` (Ryzen):** PASS (824  `vsm_cull_meshlets.comp`, `vsm_pack_draws.comp`, `vsm_visibility_pass.comp`, 48-byte `Cluster`, 32-bit `bucketId`, spruce shadow LOD, pageOrigin, pair cap & hysteresis).
- **`gothic-taa-test` (Ryzen):** PASS (15 774 inspections, including `LandscapeBlend::nearestSeam`).
- **`gothic-wcb-contract` (Ryzen):** PASS (including 48 B `DrawClusters::Cluster` step in `cluster_lod_cut.comp` and visibility shaders).
- **`streaming-shots` on Ryzen (`JIVAT_STREAMING=1` vs `=0`):** `perf-forest` `mean_abs=0,0013` (0,000 % > 2/255), `perf-harbour` `0,0127` (0,003 %), `perf-market` `0,0282` (0,050 %), **`perf-market-teleport` (first post-return shot without `streaming wait`) `0,0931` (0,205 %)**, `perf-island` `0,2431` (1,517 %).
- **24-clock-time `npc-day-parity`  `dev-ubuntu`:** bit match (`cmp`) `npc-day.csv` (67 MiB) and `npc-day-events.csv` (891 KiB) with the reference.
