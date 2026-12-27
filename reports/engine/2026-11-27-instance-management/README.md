# CPU-instance management: LOD interval caches and capacity reserve

27 november 2026. The goal is to reduce the CPU frame price with an increase in the **general** number of registered instances and remove the full reboots of instance storage with growth. Ground: [ 10 000 stress of trees](../2026-11-26-scalability-10k-trees/README.md), [CPU-optimization 25.11](../2026-11-25-cpu-optimisations/README.md) (R1), [brief CPU](../2026-11-26-cpu-optimisation-brief/README.md) (P1b).

## How it works now (after editing)

Wind spheres and mesh LOD selection both use analytical distance intervals (`FoliageFadeInterval`, `MeshLevelInterval`) stored alongside object centers/radii in `ObjectEntries::Tree` and `ObjectEntries::Level`, and GPU buffer `InstanceStorage` grows with reserve ×2. Camera translation no longer bumps `lodSceneKey`: `LodSceneInputs` tracks only projection scale, resolution, card scale, shadow/impostor/material flags, and bench/probe modes. In `preFrameUpdateLevels`, `levelEntries` are scanned sequentially for `[loSq, hiSq)` holds; misses are gathered into `levelMisses` and evaluated in parallel, while cache hits without an active `bandCluster` skip `StaticMesh` pointer chasing and `std::sqrt` completely (still checking `at.middle`/`at.radius` against the main frustum for impostors). Continuous transition bands (impostor joint fade or active `TreeLevelBand`) return a singleton `[d0Sq, nextafter(d0Sq, +inf))` interval, and 1-frame shadow hysteresis settling returns an empty interval so the next frame settles cleanly.

`OPENGOTHIC_LOD_CACHE_VERIFY=1` verifies cache hits (including moving-camera hits inside `[loSq, hiSq)`) against full evaluation, including impostor list inclusion. `levels_verified` counts verified hits and `lod_cache_mismatch` counts discrepancies (norm 0). By default, the diagnostic is off.

Dense iteration (N2, no switch): the frame traverses sorted vectors `treeIds`/`levelsIds` (rebuilt when set membership changes) instead of `unordered_set` for sequential access to `objects[]`, with `Object::levelEntry` mirroring each object's slot for O(1) interval invalidation on `setObjMatrix`/`setAsGhost`/`setDeformation`. The order of impostors of one mesh after sorting by ID may differ (depth-tested, neutral).

Check: contract tests `gothic-fade-interval-test` and `gothic-meshlevel-interval-test` against full brute-force evaluation, counters `tree_fade_computed/skipped`, `levels_computed/skipped`, `objects_levels_n/tree_n`, `OPENGOTHIC_LOD_CACHE_VERIFY=1` parity on moving cameras, and price batch A/B/B/A in the 10k test environment. Limitations: frames with many continuous transition bands active take singleton intervals and re-evaluate on distance change; near GPU-bound frames, CPU savings add margin rather than changing frame median.

## Facts (offline analysis of the stress test archive, no applications)

Far view of CPU-bound: frame 10,90 ms P50, GPU 3,52. Areas of frame profile (`measure/frameprofile.csv`, medians of windows):

| Zone | Away | Closer | Contents |
|---|---:|---:|---|
| `levels_prepare` | 3,03 | 3,44 | LOD + shadow level + cluster record for all `objectsLevels` |
| `trees_prepare` | 2,24 | 2,28 | wind spheres across all `objectsTree`, 64 cache recording misses |
| `wind_prepare` | 0,31 | 0,32 | legacy-wind (R2 is already limited to frustum) |
| `encode_record` | 0,79 | 1,12 | commands from the number (of commands draw) |
| `tick` | 2,82 | 2,97 | /NPC logic is beyond the task |
| `storage_commit` | ~0,1 | 0,13 | patch-up |

Addressable work O(N_ total): **≈5,3 ms away / 5,7 ms near** - design gate ≥0,5 ms passed offline. You're out (frustum/HiZ) — GPU; CPU-price – LOD and sphere selection for all registered objects without prefilter ([visualobjects.cpp](../../../OpenGothic/common/graphics/visualobjects.cpp)). Warming up: 138 outgrowths storage, 1,197 GB full copies, 357 ms `alloc` grows `dataCpu` exactly on demand, `commit` sends the entire buffer when changing capacity.

## Measures in the initial experiment (switches and measurement conditions)

### M1. Interval cache of wind spheres (`trees_prepare`, waiting for −1,9…−2,1 ms)

`fadeCode` — monotonous step function of distance: three smoothstep-components (`LeafMax`, `bough`, `TreeLean·height`)quantized `ceil` to `FadeBoundSteps=8`, `fadeBound` takes range with margin `FadeBoundNear=0.98`. The boundaries of the steps are closed: `t(q/8) = 0.5 − sin(asin(1−2q/8)/3)`, `d_q = K/(v_q·0.98)`, `v_q = from + (full−from)·t`.  max = max quantized, so the code boundaries are the union of the boundaries of three components. The object is cached `[lo, hi)` of the current stage, `px`, `scale`, `mesh`; counting only when the distance is out of the interval or the inputs are changed. The camera is still zero counts; code 0 (no wind) → `hi=∞`. Sphere recording is still only when the code is changed.  `OPENGOTHIC_TREE_FADE_CACHE=0` switch returns 64 cache recording.

### M2.  LOD selection skip with unchanged inputs (`levels_prepare`, waiting for −2,0…−2,4 ms)

`pickLevel`/`pickShadow`/joint — piecewise-permanent screen height functions with hysteresis. Object key: Global stage key (camera, `proj[1][1]`, resolution, shadow/impostor/material flags; grows when any input is changed) + the object transform stamp (`setObjMatrix`, `setAsGhost`) + `deformCount`. When the key matches, the choice is not recalculated: saved `level`, `shadowLevel`, `sunFlags`, `shadowCoarse`, the result of the frustum impostor test are used; `obj.visible` read each frame list (of impostors and counters are collected anew, the)tail comparison of the cluster recording is performed as before (catch external mutations). TAA — subpixel shift, `[1][1]` and `camPos` do not change; scalars are checked by diagnosis. Conservative complete paths: `benchImpostors=Force` (choice dependent on `visible`), active `probePx`, not-Static/Movable, `deformCount>0`. Disable switch `OPENGOTHIC_LEVELS_CACHE=0`.

### M3. Geometric reserve of InstanceStorage capacity (warming up −300 ms)

`alloc` grows a ×2 capacity with a floor 128 KIB and rounded to 4 KIB instead of the exact size; new blocks are labeled dirty and loaded with a patch as before. GPU-buffer is created once per capacity: 138 full downloads → ≤8, copies 1,2 GB → ≤~30 MB. Price: up to +5 MB VRAM/RAM per buffer (final 11,4 MB → capacity ≤16 MB; budget 8,9 GB).  `OPENGOTHIC_INSTANCE_RESERVE=0` switch returns precise growth. The median frame does not (change the stationary commit is already incremental).

## gates

- Contract test of M1 intervals against complete `fadeBound` (brute force offline, random interference/scale/trajectories).
- `OPENGOTHIC_LOD_CACHE_VERIFY=1` parity-run: `lod_cache_mismatch=0`.
- Bitwise parity of cluster/level records on a fixed camera (change counters), wind spheres not less than the standard.
- Parity with coverage LOD ON (test bench already with it), pipeline `OPENGOTHIC_RENDER_PIPELINE=0` as in the standard.
- Departure/return/turn clip without steps; visible - only with the user's acceptance.
- Streaming / teleport: the first frame after the disability counts everything, the splash is no worse than today.

## Budget (approved: ~16 mins of occupied resource, 10 games)

Host of runs **Ryzen** (`gq quiet`): window test bench 10k and `quiet` only; dev-ubuntu — screenless benches. Build Linux through `gq` on Ryzen.

1. Diagnostics + parity M1/M3: counters and measures in one assembly, the first run of the OFF measure (diagnostics: number of objects, the share of misses), then ON (parity) - 1 game ≈2 min.
2.  M2 — 1 game ≈2 min (second build).
3. Price batch after merger, one common run with switching through environment:
   - test bench 10k A/B/B/A — 4 games × ~117 s ≈ 8 min;
   - homeworld market/forest OFF/ON — 2 games ≈ 2,5 min;
   -  1024 `perf-trees` OFF/ON — 2 game ≈ 2 min;
   - motion clip - 1 application ≈ 1,5 min.

Repeat only when the gate fails or the difference is less noise. Over budget - ask first.

## We're not doing this cycle

Spatial prefilter, temporary slicing, Workers (next cycle with residue ≥0,5 ms;  C2 lesson: Small cycles don't pay off dispatch); `tick`/NPC (P3); GPU near-in; reducing the render resolution is prohibited.

## The result of the party (27 November, after the merger #1853)

Stand 10 000 fir, A/B/B/A,  merged main `15387c229`, the conditions of the standard 26.11 (RT+GI+coverage+HiZ+bough LOD, TAAU 0.5, VSM_STATS=1pipeline). Applications: b1 `fcfbf2ff4938`, b2 `86e05815d301`, b3 `70ee7c18ffb5`, b4 `a18065703aea`. Motion clip (flight/turn/return, `cam fly`) recorded in the shoulders of b1/b2: `motion.mp4`, 285 frames.

| Shoulder | Dahl frame P50 | GPU | SM | Active CPU | Closer frame P50 | GPU | Active CPU |
|---|---:|---:|---:|---:|---:|---:|---:|
| b1 OFF (A1) | 10,911 | 3,689 | 1492 | 10,882 | 12,136 | 11,028 | 12,104 |
| b2 ON (B1) | 8,829 | 3,051 | 1710 | 8,798 | 12,001 | 12,002 | 10,165 |
| b3 ON (B2) | 8,968 | 3,054 | 1718 | 8,940 | 12,109 | 12,070 | 10,381 |
| b4 OFF (A2) | 11,004 | 3,767 | 1440 | 10,971 | 12,414 | 11,957 | 12,306 |

**Far view: −2,082 ms (A1/B1) and −2,036 ms (B2/A2) P50 in both comparisons** —  CPU winnings confirmed by active CPU (−2,08/−2,03).  GPU (3,7 → 3,05) is a consequence of SM: CPU-bound frame OFF shoulders keep GPU in plain (1440–1492 MHz), ON shoulders loaded evener (1710–1718); the supply is the same in all shoulders (157 clusters, 285 mellitus, impostors 10). Goal 8 scale 10k **failed** (8,83–8,97):  memory-bound bypassing scattered data (see below). Near-range GPU-bound: the median of the frame does not change, active CPU −1,93 ms in both comparisons (stock).

**Warming up (load_to_far):** OFF – 146/144 growth, 1,265/1,249 GB full downloads, 369/364 ms; ON - **2/2 growth, 14,0/14,0 MB, 7,9/9,3 ms** (−355 ms, −99 % bytes). TLAS, bindless, texture publications unchanged.

**Long-range areas (OFF → ON):** `levels_prepare` 3,358 → 2,032, `trees_prepare` 2,158 → 1,565, `world_pre_frame` 6,132 → 4,190, `encode` 7,232 → 5,290. On-shoulder counters `levels_skipped`=`tree_fade_skipped`=19 492/frame `levels_computed`=`tree_fade_computed`=0 (fixed cell), `lod_cache_mismatch`=0.

**Residue and next cycle.** Passage removes math, but not memory traffic: bypassing `unordered_set` and random access to ~19 492 objects in ~28 MB array give ~100 n/object (2,0 ms levels + 1,6 ms trees on passes). The next cycle paths (a separate solution, outside the budget of this batch): skipping the entire tree cycle with the camera unchanged (spheres do not depend on visibility), dense/sorted iteration of `objectsLevels`, SoA-packaging of cache fields. Estimation of the remainder ≥3 ms - the design gate of the next cycle passed this measurement.

## Control (home world and perf-trees 1024)

One run per shoulder, `perf.sh`, binary merged main. Home World Market/Forest: OFF `.bench/perf-20261126T222235Z-82831`, ON `.bench/perf-20261126T224703Z-18104`; perf-trees 1024 ( `tree-nanite-step3/inputs/content`, 1024 ate:)OFF `.bench/perf-20261126T225002Z-21160`, ON `.bench/perf-20261126T225312Z-26264`. Archives of runs - `/mnt/shared/gothic-ai/perf-stand/runs/` by the same names.

| Type | OFF frame P50 | ON frame P50 | Δ |
|---|---:|---:|---:|
| market view-1…4 | 5,21 / 5,44 / 7,23 / 5,83 | 5,21 / 5,40 / 7,20 / 5,84 | ±0,04 (noise) |
| forest view-1…4 | 5,16 / 5,86 / 6,10 / 5,00 | 5,14 / 5,93 / 6,00 / 5,00 | ±0,10 (noise) |
| trees 1024 view-1 (inside) | 12,035 | 12,019 | −0,016 (GPU-bound) |
| trees view-2 (30 m) | 6,832 | 6,810 | −0,021 |
| trees view-3 (100 m) | 6,540 | 6,547 | +0,007 |
| trees view-4 (300 m) | 6,451 | 6,174 | −0,276 |
| trees view-5 (pass-through) | 11,103 | 11,264 | +0,161 |

Home World: No regression (all deltas in the noise of one run; there are no modern trees, `objects_tree_n=0`). trees 1024: static views neutral/small gain, hero pass +0,161 ms – moving camera disables key every frame, full path plus recording cache fields; within the noise of one run, the mechanism is named. Winning measures - on scale and a fixed/slow camera; the next cycle should reduce the cost and moving.

## Budget (fact)

Occupied by **45,2 min** (13 quiet games + 10 builds/tests), plan rated ~16 min. Articles: Diagnostics and parities before merger - 4 game ≈ 5,4 min (of which 93,7 with - OOM run of the first version of M3, marriage);  4× ≈ 11 min assemblies (first complete 304 s, reassemblies after OOM fix and M3 contract redesign);  2× ≈ 0,2 min; party 10k A/B/B/A — 4 play- 8,5 min;  4 games ≈ 14,2 min (complete LTO build perf-stand 340 c + warming up perf.sh to 300 s per place) + assemblies ≈ 5,8 min. Overspending vs plan: defective OOM cycle and redesign of M3 (~8 min), underestimation of full builds and warming up of perf.sh (~12 min). The parity repeats were a failure of -Driven (OOM, contract), but the budget had to be re-negotiated before going beyond 16 mins - this has not been done; recorded.

## Next cycle: dense iteration (N2, 27 November)

 3,6 ms residue after measures - memory-bound bypass: `unordered_set` gives pointer chase over scattered nodes  `objects[id]` – random access to the ~28 MB array (~100 n/object and on pass, and on full way). N2: many remain a source of membership, the frame bypasses **lens-sorted id** (`treeIds`/`levelsIds`, reassembly only when changing membership) - sequential access to `objects[]` with hardware prefetch. No switch (structural improvement, not behavioral measure); the order of the imposters of one mesh after sorting by mesh may differ (depth-test, visually neutral), cross-mesh order of the former.

Parity `parity-dense` (`2f60668bca14`): `lod_cache_mismatch=0`. Party A/B/B/A (d1 `1c9765d31a79`, d2 `3db9da92f999`, d3 `b49f707a7dd9`, d4 `5877986eee4c`); OFF shoulders here -- measures off, N2 on (N2 has no switch), so the isolates batch measures over N2,  N2 contribution is compared to the previous cycle batch (active CPU, independent of frequency GPU).

| Shoulder | Dahl frame P50 | Active CPU | SM | levels_prepare | trees_prepare |
|---|---:|---:|---:|---:|---:|
| d1 measures OFF, N2 (A1) | 7,781 | 7,749 | 1920 | 1,782 | 0,600 |
| d2 measures, N2 (B1) | 6,336 | 6,304 | 1890 | 0,646 | 0,511 |
| d3 measures, N2 (B2) | 6,567 | 6,534 | 1890 | 0,662 | — |
| d4 measures OFF, N2 (A2) | 7,640 | 7,610 | 1890 | 1,766 | — |

- **Measures over N2: −1,445 / −1,073 ms frame P50 in both comparisons** (CPU −1,45/−1,08), SM aligned (1890–1920). Filing identical (157/285/10), `levels_skipped`=`tree_fade_skipped`=19 492, mismatch 0.
- **N2 self-indulgence** (d1 vs. b1 of the previous cycle, both OFF)measures: active CPU 10,882 → 7,749 = **−3,13 ms**; `levels_prepare` 3,358 → 1,782. The full journey is also a full journey.
- **Total of reference standard:**  10,91 → **6,34–6,57 ms** (−4,6 ms), **goal 8 scale 10k achieved**. Preparation balance ~1,2 ms (levels 0,65 + trees 0,51).
- Near GPU-bound: median ~12,4 unchanged, active CPU measures −0,9…−1,5 ms. Warming up storage 2 growth / 14 MB (M3).

 N2 (OFF/ON measures over N2): home world market/forest - all deltas ±0,27 ms, signs mixed (noise one run, no regression); trees 1024 — ±0,17 miss, hero's pass +0,06. Runs: Market/Forest OFF `.bench/perf-20261127T071415Z-73806`, ON `.bench/perf-20261127T073344Z-2964`; trees OFF `.bench/perf-20261127T073557Z-5777`, ON `.bench/perf-20261127T073855Z-11348` (archives `/mnt/shared/gothic-ai/perf-stand/runs/`). Party Archive - `/mnt/shared/gothic-ai/instance-management/{parity-dense,d1,d2,d3,d4}/`, binary `9974dbfd…`.

 N2 cycle budget: **29,6 min** (9 quiet games + 5 builds/tests) vs. the declared ceiling 25; overexpenditure ~4,6 min - full-time LTO-assembly perf-stand and market/forest warming.  8 ms target achieved. Remainder of preparation: levels 0,65 / trees 0,51 ms - on the threshold of the gate 0,5 ms; further cycle (SoA-packaging of hot cache fields, skipping the entire tree cycle with a fixed camera) is possible, but the return decreases and the risk of disability increases - open only by the user's decision.

## Removal of experimental circuit breakers: turning in place

After receiving the clips M1–M3 removed three modes of rollback. Of the two contracts, interval checking against `fadeBound` and storage growth checking with palette reading byte and tail pristine control are saved.

 LOD is important for testing **those shots where the list of impostors changes when hit in the cache**. Route 10k it uses the previous distant view: the camera is in `(-10731, 1194, -19296)`Looking at the forest 2,5 and turn to the sky and 2,5 return. In all phases, reconciliation is included. Diagnostics compares for each ID the predicted listing with the full path solution before the cache fields update.

- First game (`93875c89789b`): 10 → 0 → 10 impostures and zero discrepancies but no change in their number was on the frame with 19 492 hits. The position from the inverse matrix of the species changed in the lower discharges when turning. For the **and** key for calculating the distance, `scene.originLwc` is taken - the same starting position from which the matrix of the form is built.
- Repeat after correction (`7e6cc7db9a97`, `1a3aea498497`): **19 492 convergences on each 1 036 frame** five phases. On the turn out of the forest (322 frame), the number of impostors decreased one by one from 10 to 0, on the return (343 frame) increased one by one to the next 10. All 20 transitions occurred on hits in the cache; `lod_cache_mismatch=0` all 5 971 profile lines. This is a validation, not a new time measurement.

Archives with route, settings and frame profile: `/mnt/shared/gothic-ai/instance-management/{turn-parity,turn-origin}/`. Build and contract – 241,2 from 300 s: `c39c3ca13065` (153,8 s, unsuccessful link due to outdated source list) `247e388c5cac` (43,4 c, after configuration both contracts passed), `6b6452cee172` (43,9 c, final linkage). Games took 74,3 with 120 and 72,2 with separately agreed 90; waiting for each of the five applications in less than a second.

Acceptance of the platform without Gothic data also passed: 835 checks of the program, 900 frames of the route under `strace`, no prohibited requests. Build `88884a50667a` — 170,3 with 300,  `ec6ebda9e17d` — 434,5 with 540, expectation for each application - 0,15 s. Report and record: `/mnt/shared/gothic-ai/e2e/instance-management/island/run-20261127T125948-22746/output/`.

## Plan and log

- 2026-11-27: plan approved by the user; offline analysis of archive zones (5,3 ms addressable work); implementation.
- 2026-11-27: diagnostics (OFF measures, test bench 10k,  `b3310c69b47b`): `objects_levels_n`=`objects_tree_n`=19 492, `levels_prepare` 3,376 ms, `trees_prepare` 2,179 ms  144 growth / 1,25 GB warming up – plan confirmed. The first parity run killed OOM (peak 16 GiB): in M3 `r.begin` was taken from the end of the capacity it was not the data that was allocated, and each alloc grew the buffer ×2 exponentially. Fixed: separate `used` (high-water) mark in `InstanceStorage`;  2 build, parity restarted. Verify- M2 mode is supplemented by reconciliation of the impostor feed solution (cached frustum vs. fresh).
- 2026-11-27:  2 (`312bbba4ba31`, binary with OOM fix) M1 — 19 492 pass/frame, 0 recalculations on a fixed camera; M2 — `lod_cache_mismatch=0` on all 19 492 objects × 808 frames (verify drives the full path with reconciliation, so the zones are higher and more complex `levels_skipped=0`); M3 — 2 growth / 25 MB warming up instead of 144 / 1,25 GB.  `gothic-instance-storage-contract` contract fell on the invariant "Initialization does not overwrite someone else’s GPU capacity": zero slack in `dataCpu` loaded into GPU tail. M3 rewritten: `dataCpu` remains accurate, the geometric capacity is only in the GPU buffer (`gpuCapacity`, `commitBytes`); the tail of the data is not loaded or readable. The contract is supplemented by a depreciation check (≤12 growths on 2000 alloc in reserve, ≥60 in exact mode) and by-byte reading of all palettes; growth fixtures are made mode-dependent without weakening invariants. Build 3, the contract was held in both modes (`d1bc20679f9e`), final parity `656d969368ce`.
- 2026-12-27: #2707 — replaced per-frame `cam` in `LodSceneInputs` with analytical squared-distance intervals (`MeshLevelInterval`, `ObjectEntries::Level::holds`) so moving cameras keep LOD hits without `StaticMesh` reads or `std::sqrt` on the hit path, while continuous fade bands use singleton intervals and shadow hysteresis uses a 1-frame settling guard. Added `gothic-meshlevel-interval-test` contract suite.
