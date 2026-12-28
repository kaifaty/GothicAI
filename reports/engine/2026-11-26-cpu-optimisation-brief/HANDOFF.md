# Continuation of CPU optimization: brief for a new session

Date: 2026-11-28. Workbase at the time of the brief: `origin/main` = `4d958a600`. Start a new branch from the current `origin/main`;  `cpu-steady-analysis` branch has already been inserted, its deleted copy has been deleted.

## Starting mission

Continue to search for the next notable CPU optimization **without changing the visible image or behavior**. The objective is a proven **at least 0,5 ms P50 full frame** gain in both comparisons A/B/B/A.

First, **play-free**, re-evaluate the cache of the geometrical impostum frustum. Previous Offline Net Savings Estimate — **0,58–0,62 ms on CPU-bound long-range**. This is an article score, and not yet proven full frame win.

If, after checking the current code and archives, the net score remains ≥0,5 ms, show the user the design, acceptance criteria and exact build/run budget. Prototype and game runs start after confirmation. If the score is below the threshold, stop without a prototype and write down the reason; not pick up options with game runs.

## Already completed - no reworking

| Stage | State | Result |
|---|---|---|
| P2a: coverage LOD sequential and parallel recording | [PR #1862](https://github.com/kaifaty/GothicAI/pull/1862) pour, merge `8ee05a91d` | 29  26 726 400 pixels: depth and areas of owners matched. Long-range view wins 0,972 and 0,768 ms P50; nearby lost 0,367 and 0,251 ms. The user accepted the compromise. `JIVAT_RENDER_PIPELINE` remains **OFF by default**. |
| Selective refresh `BucketPub` | [PR #1865](https://github.com/kaifaty/GothicAI/pull/1865) pour, merge `4d958a600` | `bucket_publish` decreased by 1,242 and 1,229 ms; full publication-frame - on 1,349 and 1,169 ms. Update 7 buckets instead of 5 475. Steady-non-regression. `JIVAT_BUCKET_SELECTIVE_REFRESH=0` return. |

Additionally:

- For coverage owners, dynamic ID bisection is used between processes, rather than a literal number comparison; depth is compared by bit.
- Focused mip- selective refresh tests yield ~2,55 million checks; island — 835/835; CI both PR green.
- Unleaked edits and open-ended PR no, no, no, no.  Ryzen working copies cleaned.
- P2b (switching on the pipeline by default) and P3 (large redesign of parallel tics NPC) **they did not begin or enter into this task**.

## Hard limits

1. Do not reduce internal resolution or change visible LOD, image or behavior. Any behavioral change – only after the user’s explicit consent.
2. Before the prototype – offline calculation **pure** saving full frame ≥0,5 ms, taking into account the cache key, disability, checks and additional tools. Winning a single zone without a full frame is not enough.
3. New game runs and budget to be agreed separately. In the request, state the number of builds and games, the wall-time of each application and the queue limit. Include LTO-assembly, warming up and possible stopped applications in the ceiling.
4. Check the correctness to put before timings. In case of failure - stop the application, disassemble the reason offline and explicitly agree on the continuation.
5. Price check A/B/B/A on one binary, route and settings. Needs a P50 full frame ≥0,5 ms win in both comparisons. Sustainable and streaming/resource personnel separate; fix SM clock, GPU restriction and receipts `gq`.
6. The new way - behind the switch with the preservation of the former fallback. Change default `JIVAT_RENDER_PIPELINE`.
7. Do not repeat closed directions: C2 rejected, D1–D4 negative, N4 forbidden by the principle of invisibility. Before the new tree recertifies, read the closed paths to the `reports/engine/2026-11-16-modern-trees/`: `tree-8ms.md`, `tree-cull-granularity.md`, `tree-early-crown-depth.md`.
8. If the second circle of one element is not accepted, the third selection does not start: first analysis of the cause and showing the result to the user.

## Next candidate: Impostor Frustum cache

### What we know

Offline post-discussion #1860 found **19 492 similar hits in LOD cache**On which a fresh geometric test of the frustum of the impostore was worth **0,628–0,669 ms**. After the assessment of overhead costs, the **0,58–0,62 ms**. The margin above the threshold is small, so the assessment cannot be transferred to another type or considered a guaranteed result.

Basic code: `VisualObjects::preFrameUpdateLevels()` and `drawImpostor` lambda in `Jivat/common/graphics/visualobjects.cpp`. Now, even when you get into the LOD cache, the center, radius and the cache are recalculated `scene.frustrum[V_Main].testPoint(...)`.

### What to check in the design phase

1. Confirm the number of hits and cost on the target long-range CPU-bound form from existing archives. Do not transfer the share of hidden crowns or hits from one frame / view to others.
2. Determine the minimum cachable result: `middle/radius` geometry or result `testPoint`. Separately calculate the price of comparing the key and disability; cache doesn’t just replace one expensive job with another.
3. Do not use current `lodSceneKey` as a sufficient visibility key: `LodSceneInputs` intentionally does not include camera rotation because the choice of LOD depends on distance, and the imposter can enter or exit the view when rotating in place.
4. The key should take into account the full main fragment/orientation of the camera, projection parameters, object transformation (`posStamp`) and anything that can change the way the camera is used bounds. Disability rules to write down before implementation.
5. Each frame saves current `obj.visible`, `drawStatic`, `levelSub`, current LOD/joint, and other visibility-driven outputs. Only a proven pure geometric part is cached.
6. Provide verify mode with full count and zero mismatch. Existing `JIVAT_LOD_CACHE_VERIFY=1` and `lod_cache_mismatch` counters should not lose their meaning; for a separate cache, your own diagnosis may be required.
7. Check for serial and `JIVAT_RENDER_PIPELINE=1`: The cache must not read the changing state of the next tick from the write stream.

If any required key or verification component reduces the net score below 0,5 ms, the candidate closes without a game prototype.

## Acceptance after budget approval

### Correctness

- Camera turns in place, forward/backward movement, projection/resolution change, transformation change and resident set of trees.
- The same choice of imposters and the visible result with the same path; verify full-count **0 mismatch**.
- Separately confirm the absence of influence on steady-frames, streaming footage and coverage/pipeline.
- When discrepancies, first classify a particular frame/object; you cannot silently weaken the tolerance or write off the difference on the edge effect.

### Cost

- The main test bench is the far CPU-bound view of 10 000 trees;  GPU-bound: Controlling the absence of regression, not the source of the promised gain.
- A/B/B/A, one binary fingerprint, the same route, warm-up, coverage/TAA and resolution.
- gate: **≥0,5  P50 full frame in A1/B1 and B2/A2**. Additionally, show active CPU, GPU P50, P95 and SM clock.
- Resource publication and sustainable tick are considered separate cohorts. Not compensate for the failure of one species by another without an explicit user decision.

### Delivery

- Checks pick `python3 scripts/check.py`; the required game checks - on Ryzen through `gq`.
- For changes in the `platform` layer, `scripts/island.sh <пустая папка>` is required for Ryzen.
- Update the "How it works now" section, the feature registry with a new flag and the document map when you add a new document.
- Reports and heavy results - on `/mnt/shared/gothic-ai/<задача>/`;  git – code only, small documents and light images allowed.
- Before merge read the whole diff, wait for the green `tests`Leave one line of review in PR. After merge preserve `report.json` and receipts, then complete `scripts/ryzen.sh clean`.

## Sources

- [The main brief CPU-optimizations, implementation and price #1865](README.md)
- [P2a: coverage and parallel recording, acceptance and price #1862](../2026-11-26-render-pipeline/README.md#joint-recording-with-coverage-lod-p2a)
- [Previous work with interval cache and LOD](../2026-11-27-instance-management/README.md)
- `/mnt/shared/gothic-ai/cpu-steady-analysis/` — offline analysis, `price.json`, `queue.json`, focused tests, `island/report.json`, harness.
- `/mnt/shared/gothic-ai/coverage-pipeline/` — `acceptance.json`, pixel comparisons, price and receipts P2a.

Outside the task: complete `gothic-material-texture-test` on Ryzen stops in an independent `vsmRecords` ot fallback. It's already recorded; focused-variant #1865 excepted `vsmRecords`not mip-checking. Do not fix within the next candidate.
