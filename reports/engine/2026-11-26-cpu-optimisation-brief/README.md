# Brief: CPU optimization – a map of directions and priorities

Date: 2026-11-26. Status: Synthetic brief links (reports and sets priorities, does not duplicate them). Budget for the run of this document — 0. Ground: [CPU-optimization 25.11](../2026-11-25-cpu-optimisations/README.md), [architecture CPU](../2026-11-26-cpu-architecture/README.md), [C1 parallel-wind / encode-par](../2026-11-26-encode-par/README.md), [pipeline tick/encode](../2026-11-26-render-pipeline/README.md), [Society D1](../2026-11-26-society-idle/README.md)/[D2](../2026-11-26-society-pose/README.md)/[D3](../2026-11-26-society-fix/README.md)/[D4](../2026-11-26-society-profile/README.md), [scale NPC](../2026-11-26-npc-scale/README.md), [ 10 000 stress of trees](../2026-11-26-scalability-10k-trees/README.md), [city-forest measurement](../../performance/2026-11-25-cpu-city-wild/README.md).

## Purpose and principle

Reduce the CPU-price of the frame and improve scaling by the number of objects and NPC - stock for future content remaster (city, complex geometry, objects, growth in the number of objects). The frame of the home world is already ~6,4–6,9 ms P50 after LTOparty R2+N3 and C1; the bottleneck shifts from "live to 8 ms" to "hold 10× resources and cheap backgrounds".

**The user principle (26.11): optimization under the player’s gaze should not be noticeable.** The visible LOD posture of the far NPC (N4) is rejected and removed (revert #1819) despite  −0,36 ms wall and −1,1 ms P95. The levers below are invisible: behavior and picture do not change, gate is bypass parity. Visible changes - only with explicit user acceptance by clips.

## Current map CPU

The critical path of the main stream is consistent (`MainWindow::render`): `fence.wait → tick → finishStep → encode → submit`; parallel. Market, MS/frame (LTO): tick ~3,2 (world_logic 2,3 + prepare 0,37 + physics 0,47), finishStep ~1,0, encode ~1,7 → **~6,4 ms**; GPU ~4,3 (stockpile).

Two clarifications that set priorities:
- **`encode_main` — preferably CPU Preparation before Recording** (wind/morphs `preFrameUpdate`, `InstanceStorage` packaging, particles, light appearance `prepareUniforms`)rather API-recording ~69–79 indirect-team. Secondary command buffers  Tempest is not; serializer - `VPoolCache::allocBindless` (linear scan of 32 slots under mutex). Only a small amount of parallel recording - reserve in preparation ([encode-par](../2026-11-26-encode-par/README.md)).
- **The scale is down to CPU- management, not in GPU.** The stress of 10 000 trees  10,90 ms entirely CPU (GPU 3,52), among the trees of 12,32 ms (GPU 11,54, util 97 %); CPU LOD 3,03/3,44 ms; `InstanceStorage` 138 buffer overgrowths (1,197 GB copies, 357 ms) on warming up; TLAS 338 build at the start, 0 in the windows; VSM-pages/pairs with stock, losses 0. GPU and limits hold 10×, CPU- Management, no ([stress 10k](../2026-11-26-scalability-10k-trees/README.md)).

## Status of directions (made not to repeat)

| Direction | Status | Winning/result |
|---|---|---|
| A. LTO engine (OpenAL excluded) | **done**, `JIVAT_ENABLE_LTO` (default OFF, Ryzen/release ON) | −0,5…−0,76 I'm sorry, parity by chance |
| R2. Legacy-fruit-wind + N3. Interactive parking | **done** (#1812) | −0,25…−0,3 ms. CPU work |
| C1. parallel wind cycle on the Workers | **done**, `JIVAT_WIND_PARALLEL` (default ON) | −0,21/−0,22 ms encode_main market/forest |
| C2.  lights tick parallel / copy of the plan storage | **rejected** | +0,03/+0,02 ms, 0,08–0,09 cycles don't pay off dispatch |
| Pipeline tick N+1   recording N (#1845) | **implemented**, `JIVAT_RENDER_PIPELINE` (default OFF) |  −0,755 ms market, −0,369 ms forest in final pair v1; joint-regime coverage — P2a |
| D1–D4. Event simulation Society | **closed, negative** | overhead shadow simulation of > savings;  ~0,1–0,2 ms ceiling (long-range AiFar2 only), near Full inaccessible;  0,8–1 ms score overestimated |
| B. Parallel tics NPC | blocked by an orderly-dependent mutation | ~1–1,4 ms, Mass redesign |
| N1. MoveAlgo / N4. visible LOD postures / R3. descriptors (home world) / N2. livingBody | rejected/deferred | N1 0,033 ms; N4 principledly; R3 0,07 ms; N2 low-level |

**Withdrawal of reports:** D not a large lever (closed), priority - **C (parallel CPU preparation/encode)** and scaling of instance management.

## Priorities

### P1. CPU-preparation of encode and scaling of instances

- **P1a.  CPU Preparation Residue encode (lever C).** The wind is already parallel (C1); other zones - morphs, `InstanceStorage` (`storage_commit`/`pack` ~0,35 ms), particles, light, visibility, `prepareUniforms`. Parallel / remove independent zones on Workers (infrastructure is available, poses are already in the pool); pre-adjustment. R3 damsel `allocBindless` reconsider 10k+ (in the home world 0,07 ms, but the linear scan under the mutex scales with the number draw). Gate: parity of records / frames, interior control.
- **P1b. `InstanceStorage`: capacity reserve/pool.** 138 overgrowth, 1,197 GB copies, 357 ms on warming up 10k. Reserve by number of registered/depreciate growth, reuse pool. Invisible; counter `storage_grow`/`upload_execution_bytes`. Start/streaming effect.
- **P1c. Depreciation LOD/wind spheres + spatial prefilter (R1).** `preFrameUpdateLevels`/`Trees` without a frustum prefilter, the cache of the spheres on the 64 record misses when 1024+. In the home world of `objects_tree_n=0`, but 10k CPU LOD 3,03/3,44 ms article it grows with the number of copies, key to future content. Steps: cache of spheres → pass with an unchanged camera (key adjusted for TAA) → temporary cutting of long-distance → Workers. Ceiling on 1024 forest −0,85 p 10k more. Gate: broken recordings on a still camera, clip without steps, wind spheres not less than a standard.

### P1a. Results of the 27 parsing of November: selective refresh `BucketPub`

The review was completed without new runs on [script](steady_analysis.py). Main archives – current `coverage-pipeline/price-a1/a2` and previous `instance-management/d2/d3`; mother-world — `perf-stand/runs/perf-20261127T073344Z-2964/{market,forest}/repeat-1`. Steady-cohort casts 250 ms at window boundaries; publication-the cohort saves them so as not to lose load at the start of the species.

| Homeworld cohort | Staffing | Full frame P50, MS | Remainder of preparation R, P50, MS |
|---|---:|---:|---:|
| Sustainable | 10 611 | 5,782 | 0,105 |
| Actual publication of texture | 12 | 8,717 | 1,520 |

Here `R = encode_main − world_pre_frame − storage_commit − clusters_commit − rt_scene − bindless_rebuild − bindless_patch − lighting_prep`. Parental and nested areas do not add up. `encode_record`  R is not included: it is a separate descriptor/record work, in pipeline it is executed on the write stream. The windows of the test bench 10 000 tree-line publication- No footage. In the home world of `objects_levels_n=objects_tree_n=0`, 0,022–0,049 particles, 0,127–0,138 light, 0,019–0,020 ms visibility, so there are no new candidates there.

**One candidate selected is to update `BucketPub` only for modified textures instead of complete reassembly.** When changing `textureGeneration` `DrawBuckets::publishBuckets()` now re-isolates the vector and copies for about 1,3 thousand VBO/IBO/morph bakets, up to six texture handle and animation frames. This happens before the early release of cleanliness descriptor commit. Code attribution is confirmed by the cohort: after subtracting the RT and descriptor zones, it is the only complete operation dependent on the texture generation. There is no direct timer function in the archive; he's needed in the prototype.

On the way, "only a generation of textures has changed" is proposed:

1. Get it `Resources::textureChanges(pubGeneration)` and in one pass on the bags replace only handleThe following are the textures `tex/normal/orm`, fringe and `frames`.
2. Update existing `pubBuckets` in place, without new vector and without re-copying mesh buffer handles.  `frames` size does not change.
3. Complete reassembly to leave for `cpuDirty`, change the number of bakets and mesh/streaming publications. The previous early-out on equal `pubGeneration` is saved, so the steady frames do not change.
4. Existing `joinRecord()` before streaming and publishing keeps the security of changing the image before the fork recording.

Expected net gain – **1,0–1,3 full-frame publication** after scanning materials. This is not an estimate of steady P50 savings and does not include individual ~0,6–0,7 ms `encode_record`. To receive the `bucket_publish` zone and `buckets_total/buckets_refreshed` meters: waiting - units or dozens of updates instead of a full thousand. Gate - ≥0,5 ms R and full frame on the publication cohort  mip/texture handles, no regression of steady and mesh-streaming frames.

A lower priority item is also measured after #1860 freshly-frustrated imposter is worth 0,628–0,669  19 492 has the same hits in LOD cache. Its caching would only give 0,58–0,62 ms, taking into account the invoices, so the prototype of this stage was not selected. Particles, light, visibility and other packaging below the threshold; C2 already rejected. **Selective refresh `BucketPub` — single-prototype.** JSON, table — `/mnt/shared/gothic-ai/cpu-steady-analysis/`.

### Implementation of the prototype

`DrawBuckets::publishBuckets()` received the selective path over `Resources::textureChanges(pubGeneration)` with the update of the existing vector in place.  `bucket_publish` zone, `buckets_total/buckets_refreshed` counters and rollbacks added `JIVAT_BUCKET_SELECTIVE_REFRESH=0`. Complete reassembly saved for `cpuDirty`, Baket change and mesh/streaming publications; steady-the path without a generation change has not changed.

Existing `gothic-material-texture-test` is supplemented with albedo/normal/ORM and animation frames replacement checks, mip requested and neighboring material retained. Focused- Ryzen has passed **2 546 501** selective and **2 546 477** checks full fallback; logic and SHA-256 binary — `/mnt/shared/gothic-ai/cpu-steady-analysis/{test-receipt,focused-receipt}/`. Outside of the task: the complete Ryzen test stops in independent `vsmRecords` and fallback, so the focused variant only ruled out this test, not the validation test mip.

###  A/B/B/A acceptance on Ryzen

One binary and fingerprint in all shoulders. A1 `72ee99e03f05` (full), B1 `4a0a75af7557` (selective), B2 `c8969d7c0df8` (selective), A2 `7004761656c3` (full), market and forest without auto-heating GPU. On 11–12 footage of actual publication:

| Metric P50 | A1 full | B1 selective | B2 selective | A2 full | Winning A1/B1 | Winning B2/A2 |
|---|---:|---:|---:|---:|---:|---:|
| `bucket_publish`, ms | 1,381 | 0,139 | 0,133 | 1,363 | **1,242** | **1,229** |
| Residue R, ms | 1,484 | 0,250 | 0,239 | 1,480 | **1,234** | **1,241** |
| Full shot, Ms | 8,794 | 7,445 | 7,350 | 8,519 | **1,349** | **1,169** |
| `buckets_refreshed` | 5 475 | 7 | 7 | 5 475 | −5 468 | −5 468 |

All three gates ≥0,5 ms are passed in both comparisons.  steady frames `buckets_refreshed=0`, R remains 0,103–0,104 ms, `bucket_publish` is zero; full frame shows no regression. `encode_record` the effect is only changed by 0,015/0,035 ms, so the effect is related to the preparation of a CPU image, not to a descriptor recording. Full JSON — `/mnt/shared/gothic-ai/cpu-steady-analysis/price.json`, receipts — `queue.json`.

Budget with pending orders: first `27c72523fdf0` build stopped at last link for 225,436 s;  `5f715e16c66b` — 38,513 s. Autoprogressrev `10664fe5290a` stopped 226,338 down measuring-window. Four successful shoulders took 107,637 + 107,901 + 107,651 + 108,634 = 431,823. Total **922,110 from 1 140 with** with allowable fine-tuning and repetition A1; maximum waiting queue – 36,142 with the limit 180 s.

### Standalone island

A clean copy of the branch with default settings passed everything **835 check-up**. Build `4aad21ff8359` — 128,961 with a ceiling 300 with and waiting for 0,134 s;  `049e1413339a` — 428,898 with 480 ceiling and 0,149 waiting with. Total time of the script is 573 s. The program performed 900 frames in 60 seconds, 4 intersections, 14 downloads and 5 uploads; `forbidden_paths=[]`, `failures=[]`, exit 0. Dry verification of the original copy with the PR branch showed no differences. Report, journals and checksums — `/mnt/shared/gothic-ai/cpu-steady-analysis/island/`; footage — `/mnt/shared/gothic-ai/e2e/instance-management/island/run-20261127T203350-42060/output/`.

### P2. Pipeline × coverage and the inclusion of the pipeline

- **P2a. Combine #1845 s coverage LOD.** Preparation publishes one sign of visibility of 3D kroner. The recording stream does not bypass the crown table or living clusters.  RTX 3080 confirms depth and ownership areas in 29 frame pairs, including changing resident trees. A/B/B/A: long-range view wins 0,972 and 0,768 ms, near loses 0,367 and 0,251 ms due to the tail of the record/present; user accepts compromise. [Implementation and measurement](../2026-11-26-render-pipeline/README.md#joint-recording-with-coverage-lod-p2a).
- **P2b. Default pipeline** after parity/performance testing on target scenes (now OFF; serial-fallback  capture/video/inventory/download already available).

### P3. Large projects (separate solution)

- **B. Parallel tics of NPC (~1–1,4 ms).** Tick - orderly-dependent mutation (`npcArr` changes in tics, combat pairs/`currentTarget`, orderpoint armor, perception of tics). Safe parallel-for small;  Mass redesign: Deferred structural changes (command buffer), independent archetypes/cells, dependency graphs. High effort/risk.

### Strategic scale of NPC (not micro-optimization)

[Scope NPC](../2026-11-26-npc-scale/README.md): 10k NPC give **~20 frame** in the established phase (tics NPC 99 %, Simplified 87 %), memory ≥150 KB/NPC a million ≥150 GB and ≥1800 s/frame- **unattainable on 2–3 order** on current content. Price increases as they move towards common routines (life degeneration: hundreds of NPC per bed/bench), graph fallback out of the box waynet. This is the limit of content / architecture, not CPU-editing: scale the active zone with a pool (AC Unity, KCD2), reduce the cost of the background by simulating on time / cells, dilute content by points. A Million is a Strategic Redesign, Not the Purpose of the First Cycle.

## Gates and budget

- **Offline design ≥0,5 ms** before the prototype; pre-adjustment. Article <0,1 ms start off.
- **Party:** each edit - switch + contract; A/B/B/A with warm-up, P50 in both comparisons; daily `npc-day-parity` by byte, e2e contracts. The price of the party is one common run after the merger with the switching of measures through the environment; controls - the latest general measurements.
- **Test environments:** market/Forest (home world), 1024 spruce (`perf-trees`), 10 000 trees (far/close), staircase NPC (`npcscale`).
- **Stop:** second round is not accepted - the third selection does not start, to understand the reason; over budget – ask first, calling runs and minutes.
- **Invisibility:** behavioural/picture parity; visible - only with the user's acceptance.

## Limitations

- Mac  GPU, CPU 's priorities are different;  Ryzen numbers cannot be transferred to Mac.
- The price of the AI server and P30 is not included in the card.
- Evaluations - order on the article, not measured; numbers give diagnosis and pairs.
- Numbers of dense forest (1024, pilot) do not mix with the native world; 10k tree-trees 10k NPC - individual test benchs of scale.
