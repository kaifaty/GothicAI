# C. Parallel encode: the correct diagnosis and plan

Date: 2026-11-26. Status: study + diagnosis. Code `main` `ff8aa3100`. Continues [architecture CPU](../2026-11-26-cpu-architecture/README.md) (lever C). It is based on [combating the 8 command recordings in November](../2026-11-08-frame-waits/research/cpu_and_frame.md#recording-rendering-commands-calls-descriptors-allocations-metal-cost-per-call-and-waits-in-encode_main) and [CPU-optimization of 25 in November](../2026-11-25-cpu-optimisations/README.md) (R3).

## Correction of diagnosis

"C = parallel-record (secondary command buffers)" — **misdirection**. November 8 parsing and Tempest map (this study) show:
- Render GPU-driven: ~69–79 graphical commands/frame (indirect draw on the bakette). The API record itself is cheap.
- `encode_main` (1,628 ms market, 1,553 ms forest, LTO) – predominantly **CPU-pre-record**: wind/morph (`preFrameUpdate`), `InstanceStorage` packaging, particles, light, visibility, `prepareUniforms`.
- Secondary command buffers in Tempest **absent** (No `vkCmdExecuteCommands`/`RENDER_PASS_CONTINUE`);  chunks (multiple PRIMARY per buffer) and multithreaded transfer buffer recording (UploadEngine).  PSO/descriptor/bindless cache protected by global locks; main serializer - `VPoolCache::allocBindless` (linear scan of 32 slots under mutex for each dirty one draw).

Parallel only the ~69 commands record is not enough (8 's conclusion "of November: write commands in parallel or cach them do not need to be cached"). The real reserve is **parallelize/exercise CPU training** and **deduplication (R3)**.

## Current breakdown (LTO, market, 6347 personnel, MS/framework)

| Zone | ms |
|---|---:|
| encode_main (everything) | 1,628 |
| storage_commit | 0,184 |
| storage_pack | 0,163 |
| pfx_prepare | 0,015 |
| bindless_rebuild | 0,032 |
| storage_dispatch/join | 0,010 |
| **spotless** | **~1,2** |

`wind_computed` 623/frame `wind_skipped` 2042 (LOD wind-wind 1 I've cut the rounds off ~4800 up to 623).  8 Report: storage_commit Drops From ~0,84 to 0,184 in November; ~1,2 ms encode_main is no longer marked ( `preFrameUpdateWind` wind cycle without zone, `preFrameUpdate` whole, visibility, `prepareUniforms`/`prepareGlobals`).

## Diagnosis (run perf-20261126T104705Z-71840, market, 6602 frame, LTO, ms/frame)

| Zone | ms |
|---|---:|
| encode_main | 1,543 |
| world_pre_frame | 0,765 |
| — visuals_prepare | 0,529 |
| — **wind_prepare** | **0,519** |
| — morph_prepare | 0,010 |
| — strands/trees/levels_prepare | ~0,000 |
| — houses/lights/grass/commitUbo (leftover world_pre_frame) | 0,221 |
| prepare_uniforms | 0,001 |
| storage_commit + pack + dispatch/grow | 0,362 |
| rt_scene / bindless_rebuild / pfx_prepare | 0,061 |
|  encode_main residue (visibility, sky, HiZ, recording GBuffer, SSAO) | 0,354 |

`wind_computed` 585/frame, `wind_skipped` 2097, draw_calls 79. ** C1 target: wind cycle: 0,519 ms/frame (34% encode_main), ~0,9 μs per object.** Trees and levels in the city are cheap; forest stock will check the pair OFF/ON.

## C1: parallel-wind

`JIVAT_WIND_PARALLEL=0` leaves the cycle on the caller stream; by default, the `objectsWind` image is given to the pool Workers (`parallelFor`, grain 64). Code-independence order:
- matrix is a pure function (`WorldWind::shaderMatrix`, worldwind.h:22);
- `InstanceStorage::Id::set` — memcmp/memcpy non-intersecting `dataCpu` + atomic slots `bitSet` dirty-bitmap (instancestorage.cpp:28-33,133-155);
- `DrawClusters::markClusters` — atomic `fetch_or` (drawclusters.cpp:289-297); cluster spheres - non-overlapping slots on the object;
- `TreeBoughRender::setTransform` — recording in different nodes map without inserts (treeboughrender.cpp:173-177);
- join Workers synchronizes records to `commit` storage on the main stream;  dirty bit order does not affect the result (bitmap OR, scan in commit is determined by the).

 `computed/skipped` counters are atomic, the sum is the same. The frame must be identical; acceptance - meters + price for OFF/ON (zones frame pairs for the wind are not suitable: the phase depends on the world clock, two runs will always show a different phase).

Budget: 1 diagnostic run (performed) + pair OFF/ON `market forest shot` (2 applications, one build; shot — smear-check). Over-to-ask.

## Result C1 (OFF perf-20261126T110447Z-97469, ON perf-20261126T111634Z-20442, one build, LTO)

| ms/frame | off | market | ophthalm | ON |
|---|---:|---:|---:|---:|
| wind_prepare | 0,519 | 0,341 (−0,177) | 0,528 | 0,303 (−0,225) |
| encode_main | 1,532 | 1,327 (−0,205) | 1,464 | 1,247 (−0,217) |
| storage_commit/pack | 0,344 | 0,339 | 0,372 | 0,378 |
| p50 frame | 6,211 | 5,850 | 5,780 | 5,765 |

Counters: `wind_computed` 586→583 (market), 766→769 (forest); `wind_skipped` 2097→2095 / 1924→1914 — within the noise of runs (different number of frames and streaming), there is no systematic loss. `draw_calls` same.

View: shot frames OFF/ON are structurally (identical same ferns and geometry; shifting the phase of leaves and fireflies - the wind phase depends on the clock of the world and walks between runs). Control without wind - interior mean|d| 0,07, px>8 = 0% (frames match). No gross damage.

Scaling: Winning ~2–2,5x, not by number of cores.  perf test bench application comes with `--threads 4`, gq puts `CPUQuota=400%` (scripts/gq.py:822-824),  Workers creates up to 16 streams – quota cuts parallelism; plus wind recording – scattered memcpy/atomics (memory-bound). On a machine without a quota, the winnings are more; measurement.

Conclusion: C1 accepted by criteria (counters, price, type).  2026-11-26 user decision: default switch on (`JIVAT_WIND_PARALLEL=0` - sequential cycle).  encode_main residue after C1: ~1,32 ms market (storage 0,34, world residue 0,22, unlabeled 0,35, other). Next step is C2 (remainder of preparation), budget: 1 diagnostic run + pair OFF/ON.

## Diagnosis of C2 (perf-20261126T113613Z-51545 run, market, 6929 frames, C1 ON, ms/frame)

| Zone | ms |
|---|---:|
| encode_main | 1,345 |
| world_pre_frame | 0,572 |
| — visuals_prepare (wind 0,335) | 0,345 |
| — lights_tick | 0,079 |
| — pfx_prepare / commit_ubo | 0,019 |
| — not marked (pfx tick, shadow matrices, setters) | 0,129 |
| storage_commit | 0,184 |
| — storage_plan_scan | 0,034 |
| — storage_plan_copy | 0,078 |
| — storage_plan_history | 0,051 |
| clusters_commit | 0,085 |
| visibility_cpu / sky_prepare | 0,053 |
| gbuffer_record | 0,000 |
| lighting_prep | 0,059 |
|  encode_main (residue light recording, SSAO, HiZ, irradiance/exposure, prep) | 0,345 |

 GBuffer recording is free (indirect draw, anchors cached) – per-draw price is not in it. Large independent residue cycles: lights_tick 0,079 and storage_plan_copy 0,078.

## C2:  lights tick parallel and copy of storage plan – DEPROVED

Implemented and measured (OFF perf-20261126T114655Z-71618 /ON perf-20261126T115939Z-89450 pair, one build, `market forest shot`):

| ms/frame | off | market | ophthalm | ON |
|---|---:|---:|---:|---:|
| lights_tick | 0,094 | 0,126 (+0,032) | 0,095 | 0,124 (+0,029) |
| storage_plan_copy | 0,080 | 0,096 (+0,016) | 0,092 | 0,099 (+0,007) |
| wind_prepare (C1, unchanged) | 0,326 | 0,331 (+0,005) | 0,303 | 0,334 (+0,030) |
| encode_main | 1,359 | 1,418 (+0,058) | 1,288 | 1,341 (+0,052) |

**Negative in both places.** Reason: cycles are small (0,08–0,09 ms sequentially), and each `parallelFor` is a pool awakening + join (~-tens of μs) under the application quota gq `CPUQuota=400%`; scattered memcpy 256 B and memory-bound light updates and not scaled. Extra dispatch's also take the quota from the parallel wind (wind_prepare grew without editing). The payback threshold of parallelism in the test environment is noticeably higher than 0,1 ms of sequential work; C1 (0,52 ms) it passes, C2 - no.

 C2 editing is siphoned out completely (including atomic `markAsDurtyNoSync` – it was only needed in parallel tick).  C2 zones are abandoned: they attribute the rest of the preparation for future solutions. Engine code = main + C1.

## Plan (by rules: diagnosis before editing)

1. **Marking and diagnosis of C1 - completed:** preparation areas added, run found target (wind_prepare 0,519 ms).
2. **Party C1 - merged (#1842):** parallel wind cycle on Workers, default on-line after user acceptance 2026-11-26.
3. **C2 — rejected:**  lights tick parallel and copy of the plan storage negative (+0,03/+0,02 ms lights, +0,02/+0,01 copy, wind +0,005/+0,03 from competition for quota);  0,08–0,09 ms cycles do not pay off the awakening pool under the CPUQuota 4 core. Edit pumped, zones left.
4. **R3 (separately):**  `allocBindless` hash search/deduplication instead of linear scanning – reduces per-draw price and contention while writing in parallel.
5. **Next (candidates, not the first step):** gaming/render stream pipeline (~1,6 ms, double buffering VisualObjects) and B (parallel tics NPC) – large projects, user decision.

## Acceptance criteria

- C1:  `wind_computed/wind_skipped` counters are the same (OFF and ON the same set of objects); `wind_prepare`  `encode_main` is significantly below OFF ( ~0,1 ms); shot-vegetation-free. Pixel comparison of runs is not used: the wind phase depends on the clock of the world and walks between runs lesson (of the wind party). Daily parity NPC is not needed: editing only in the render, the simulation does not touch.
-  C1: 1 Diagnostic perf Run (fulfilled) + OFF/ON (2 `market forest shot` application) + Species check in the same applications. Over-to-ask.

## Limitations

- Preparation parallelism requires fixing the game state to fork (DrawBuckets/InstanceStorage commit, hiddenTypes, per-fId buffers); resource barriers – the owner (per-buffer ResourceState does not see other people’s readings).
- Metal:  encode_main sits synchronous expectations upload (MtBuffer::update) fix (decal buffer in Upload heap / updateAsync), not parallelism.
- Secondary command buffers — large project with limited returns (69 teams); stepping-stone.

## General status of preparation cycles code, (before measurement)

- `objectsWind/objectsTree/objectsLevels` — `std::unordered_set<size_t>` (visualobjects.h:332-336):  Workers requires a picture of the vector.
- Wind (`preFrameUpdateWind`, visualobjects.cpp:1212): LOD test + clean `WorldWind::shaderMatrix` + `updateInstance`. The cycle itself is order-independent, but `updateInstance` (306) writes more than just its own slot `clustersMem.markClusters` (352-357) and `drawCmd.setBoughTransform` (331) – General state. Only the calculation of matrices can be paralleled; slots and marks recording – either under lock or serial phase after fork.
- Trees (`preFrameUpdateTrees`, 937):  `fades[64]` shared cache on e cycle + `clustersMem.markClusters` stack – naive parallel-for is unsafe.
- Levels (`preFrameUpdateLevels`, 1046): General `impostorDraws`, `count[]`, `shadowProbe`, `drawCmd.addClusters` – Redesign is not the first candidate.
- `prepareUniforms` (renderer.cpp:676) — it's just setters, cheap.
- Workers: `parallelFor` over a continuous array, grain 64, ≤128 of elements on the caller stream; the parallelism is not supported. The pool is already used by the passage of the NPC — fork in encode should not overlap with it in time (frame is consistent: finishStep → encode).