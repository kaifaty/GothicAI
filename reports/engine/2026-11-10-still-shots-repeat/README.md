# Repeatability of `streaming-shots` stop frames on Ryzen in 1920×1080: 2026-11-10

Objective: Two runs of the same binary give the same `perf-market`, `perf-harbour`, `perf-forest` and `perf-island`. This is the reception of edits render "off feature gives a frame bytes in bytes with `main`" ([rule](../../../scripts/bench/README.md), [first-hand](../2026-11-03-streaming-optimisation/deterministic-shots.md)). 2026-11-10 two-run `main` (915a429e8) in 1920×1080 they were hundreds of thousands of pixels away.

## Outcome

- **The main reason is the SSAO phase by personnel; corrected** ([PR #1161](https://github.com/kaifaty/GothicAI/pull/1161)). `Renderer::resetTemporal()` non-zero `ssao.frame`.  `main` pairs diverged by 350–775 thousand pixels (up to 18 levels); after editing - on 0–59 pixels at 1 level.
- ** VSM Dependence on the Order of Flows – Two Errors in Shaders; corrected.** The cut depth in `fog_epipolar.comp` was not initialized, and `markPage` in `vsm_mark_pages.comp` lost page in collision. With both edits, all VSM buffers and the illuminated scene are the same in the 2–24 repeats of the frozen frame at all four points (section "VSM").
- **The second state of the frame is not VSM; stand-up.** The harbour, forest and island fell into one of two states (6837, ~375 and 17 784 pixels) depending on whether the `streaming wait` had to wait. Now the world is always four frames before resetting (history "Second State").
- **It's left:**  0–1 pixel forest, 0–38 pixel island (max 2) between runs; market and Harbor - 0 in all 10 pairs of five runs. This is another discrete state with the same pixels in `main`, no cause found (Section "What's left").
- **Rule on 10 November.** VSM left on. For each dot, a pair of off   on with zero different pixels was searched (section "How to Compare").

Stand: `BENCH_HOST=ryzen TEMPEST_WINDOW_SIZE=1920x1080 RYZEN_BENCH_CLASS=quick scripts/bench.sh streaming-shots <папка>`, Ryzen (RTX 3080, Vulkan, `meshlets = 1`, `vsm = 1`, windowless), `gq` queue is occupied by other sessions. Comparison - [`shots_diff.py --all-pairs`](../2026-11-03-streaming-optimisation/shots_diff.py): pixels with |Δ| > 0 in any channel and max |Δ|. All couples — [`pairs.csv`](pairs.csv).

| Series | What | Runs | market | harbour | forest | island |
|---|---|---|---|---|---|---|
| m | `main` ce470b34c | 4 | 4 – 352 719 px, max 16 | 0 – 395 487 px, max 18 | 4 – 775 408 px, max 18 | 2 – 47 451 px, max 8 |
| s | `main`, `JIVAT_SSAO_HISTORY=0` | 2 | 1 px, max 1 | 2 px, max 1 | 2 px, max 1 | 2 px, max 1 |
| f | editing | 5 | 2 – 59 px, max 1 | 0 – 29 px, max 1 | 0 – 3 px, max 1 | 2 – 44 px, max 2; one-run — 17 784 – 17 826 px, max 3 |
| h | finish-tree PR | 2 | 0 | 0 | 0 | 6 px, max 1 |
| v | editing, `JIVAT_VSM=0` | 5 | 0 | 0 | 0 | 0 |
| b, c | `main` a545f43a4 (after PR #1161) | 6 | 0–3 px, max 1 | 0–23 px, max 1; second-order 6837–6860 px, max 8 | 0–2 px, max 1; second-order 373–376 px, max 2 | 1–39 px, max 2; second-order 17 785–17 824 px, max 3 |
| x | two-edit VSM | 5 | 0 | 0; second-order 6837 px, max 8 | 0–1 px, max 1; second-order 373–374 px, max 2 | 0; second-order 17 784 px, max 3 |
| y | two edits VSM and excerpt of the world in the test bench | 5 | 0 | 0 | 0–1 px, max 1 | 0–38 px, max 2 |

Series: m, s — `main` with timeline journal; f, v — edited (f4, f5 - also with a temporary magazine of the order of lamps, render the same); h, v4, v5 — finish-tree PR; t (`JIVAT_TAA=0`)  g (also edited by `markPage`) – in the section on the balance.

 b, c, x, y series are taken under load: for the most part, two runs are taken test bench at the same time (b with x, c with y), `gq` queue is occupied by other sessions. In the table they have all pairs of the series 15 at b, c plough 10 at x and y.

`perf-market-teleport` it is removed without waiting for streaming and depends on the download, as before  f 0–3 px (max 6),  v 0 series or 17 px (max 12), in the x series and y 0–3 px (max 6).

## Cause: cycle phase SSAO

SSAO by frame ([PR #1120](https://github.com/kaifaty/GothicAI/pull/1120)) traces the rays from the 8 frame 32. A quarter of the set for Texel selects a phase: `k = (frame + (x&1) + 2·(y&1)) % 4` (`ssao.comp`), `frame` - `ssao.frame` counter, it grows with each frame drawn. The story accumulates frames with a new weight not less than 1/8, so its outcome depends on the phase it began with.

 `deterministic on` mode in streaming readiness frame calls `resetTemporal()` and takes 16 steps to the next level `shot`. Reset declared SSAO history empty, but the counter didn't touch. While the test bench is waiting for streaming, the world test benchs, and the frames are drawn: their number depends on the wall clock. The story began with one of four phases.

Proof: four `main` runs with the timeline of the journal in `resetTemporal()` (not included in the commit):

| Run | `ssao.frame` discharged: market, harbour, forest, island | mod 4 |
|---|---|---|
| m1 | 433, 1149, 1861, 2500 | 1, 1, 1, 0 |
| m2 | 460, 1192, 1900, 2556 | 0, 0, 0, 0 |
| m3 | 509, 1315, 2102, 2822 | 1, 3, 2, 2 |
| m4 | 412, 740, 1114, 1433 | 0, 0, 2, 1 |

In all 24 comparisons (6 pairs × 4 points), the pair matches to the remainder if and only if the phase coincides:

| Phase pairing | market | harbour | forest | island |
|---|---|---|---|---|
| equal | 4–5 px, max 1 | 0 | 4 px, max 1 | 2 px, max 1 |
| different | 352 715 – 352 719 px, max 16 | 384 074 – 395 487 px, max 14–18 | 758 683 – 775 408 px, max 15–18 | 28 913 – 47 451 px, max 6–8 |

S `JIVAT_SSAO_HISTORY=0` (all set each frame, no history) couple s1 ↔ s2 coincidentally 1–2 px at all points in the harbour and in the forest, the phases of the runs are different see below (0 and 2, 3 and 1). `perf-market-teleport` it depends on the same phase: 0 px at equal 621 956 – 636 720 px.

In 800×600, some pairs matched exactly (observation from the problem, not remeasured here): this is a phase coincidence, its probability is 1/4 per point.

## Change

`Renderer::resetTemporal()` nullifies `ssao.frame` and `ssao.cur` with phase TAA. The function is called only by the test bench (`TestBench::takeRenderReset()`), the view of the game outside the test bench does not change. After editing, the 0 phase frame coincides with the `main` run, which randomly had a 0: f1 ↔ m2 — market 4 px, harbour 0, forest 1 px (last lines `pairs.csv`).

## VSM: flow-flow

After editing SSAO pairs diverged into units to tens of pixels on the 1 level. With `JIVAT_VSM=0`, five runs (v1–v5) yield 0 px in all 10 pairs and four points so the source is connected to virtual shadow maps.

**probe** (temporary, not included in the commissions). At `shot`, the frozen frame is drawn 24 times in a row with `JIVAT_TAA=0` and `JIVAT_SSAO_HISTORY=0`. After each pass of VSM and each lighting step, the hash of its buffer on GPU is considered: the sum of the hashes of the pairs "index, value", it does not depend on the order of the flows. One run of the test bench shows which buffer changes first. Repeats 0 and 1 do not count: in them the frame still catches up with the state of the past (frames "section Second state").

Number of different buffer states in 2–23 repeats, by points market, harbour, forest, island:

| Buffer, after which pass | Just editing `markPage` | Both edits |
|---|---|---|
| G-buffer, depth | 1, 1, 1, 1 | 1, 1, 1, 1 |
| `pageTbl`, `pageHiZ` pixel-marking | 1, 1, 1, 1 | 1, 1, 1, 1 |
| `pageTblOmni` lamp-marking | 1, 1, 1, 1 | 1, 1, 1, 1 |
| Buffer of fog slices `epipoles` | 22, 22, 22, 22 | 1, 1, 1, 1 |
| `pageHiZ` fog-paper | 22, 22, 22, 22 | 1, 1, 1, 1 |
| `pageTbl`  `pageList` after clump, list, alloc, merge | 1, 1, 1, 1 | 1, 1, 1, 1 |
| List of clusters after visibility pass (as many), header counters | 1, 3, 1, 1 | 1, 1, 1, 1 |
| Atlas of depth `pageData` | 1, 2, 1, 1 | 1, 1, 1, 1 |
| Illuminated scene after fog passes | 1, 1, 1, 21 | 1, 1, 1¹, 1 |

¹ In the forest once in a series, the passage of the sky changed the result on the 16-m repeat and remained so;  VSM buffers have not changed. In "the `markPage`"only run, this was not the case. No reason found.

Without edits (`main`) the probe's log cropped on first buffers; it is evident that `pageTbl` immediately after markup takes on 2 status in the market. The order of records in `vsm.visibleLights` changes in each repetition and after editing (up to 22 states), this is normal: a set of lamps is one, and the consumer does not depend on the order.

### 1. `fog_epipolar.comp`: cut-hole baseless

The passage considers for each epipolar section a minimum of shadow depth common to the group: `atomicMin(dBeginUint, …)`, `atomicMin(dEndUint, …)`. The initial value was obtained only by `tMinUint` and `tMaxUint`. The group’s total memory is not reset, therefore:

- in the sample slice, the depth was the minimum of its samples and what the other group left in this memory;
- the sample-free slice (the edge of the screen from the sun, the 655 slices from 2048 at three points and 578 on the island) recorded the remainder itself: the probe read the values to 1e38 and the probe read the results of the test NaN.

What residue will get the cut depends on how the graphics card placed the groups from memory. Further, the depth diverges in three ways: `vsm_fog_shadow.comp -DPAGES` writes it at least page depth (`pageHiZ`), the VSM visibility passage cuts off clusters along it, and the passage of fog shadows throws obstacles behind it. Hence the changing list of clusters and atlases in the harbor and fog on the island.

Edit - two lines: `dBeginUint = dEndUint = 0xFFFFFFFF` is the same as the initial values of `tMin` and `tMax`.

### 2. `vsm_mark_pages.comp`: `markPage` loses page in collision

 16×8 pixel group holds a page hash table on 128 cells. `atomicMin` leaves the smaller of the two packaged values "page, depth" in the cell and returns the previous value `v`. If there was another page in the cell, the code was written to the page table `v`. This is true only when `v` is larger and it is supplanted. When `cur` is higher, `v` remains in the cell, it is written again, and `cur` does not go anywhere.

Alternation: threads A (P page, packed value greater) and B (Q page, less) fall into the same cell. First B, then A: in Q cell, A gets `v = Q` and writes Q, P page is lost. First A, then B: B gets `v = P` and writes P, both labeled.  `pageIdHash7` hash takes `x&3`, `y&3`, `z&7`, so that the pages of one mip collide through four different slates.

Editing - one line: `storeHiZValue(max(v, cur))`.

### What was verified and the source was not

- The order of lamps in the light buffer: the hash of `LightGroup` slots at the moment of `shot` is the same in two runs (3401 slot, 1540 live).
- Overflows VSM (`JIVAT_VSM_STATS=1`): page pool 468–1112 from 4096No slacks, no slacks, no slacks 5,6–78 thousand 524 288.
- Selection of lamps in `vsm_mark_omni_pages.comp` tile: the code results depend on the order of flows only when the candidates in the tile are larger than 256 or the two lamps on the selection boundary are of equal importance.  `pageTblOmni` is the same in all repetitions, although the order of `visibleLights` is different each time.
- `vsm_clump_pages`, `vsm_list_pages`, `vsm_alloc_pages`, `vsm_merge_pages`, `vsm_visibility_pass`, `vsm_pack_draws`: the same output is the same in all repetitions.
- Without VSM (`JIVAT_VSM=0`, the same probe), the illuminated scene differs only in 0 and 1 repeats, then 22 repeats are the same at all points. It is not a race, but a convergence (the next section).

### Type and price

Shader edits do not change the game’s appearance: pairs "`main`   edits" in one frame state diverge on 0–5 pixels on 1 level forest and island 0–23 in the harbor (y1 ↔ b1, y2 ↔ c2 in `pairs.csv`), meaning no more than `main` diverges from itself. Only a random change of individual pixels from frame to frame leaves.

Price: `scripts/perf.sh` (`BENCH_HOST=ryzen PERF_WINDOW=1920x1080`, `quiet` class, four angles on 8 from per place), four runs in a row `main`, edits, edits, `main`. Average GPU frame time, MS:

| | Market | Forest | harbor |
|---|---|---|---|
| `main` (two-run) | 2,568 and 2,548 | 2,389 and 2,399 | 2,400 and 2,381 |
| (sliding) | 2,562 and 2,587 | 2,418 and 2,405 | 2,417 and 2,392 |
| meanness | +0,017 | +0,018 | +0,014 |

The difference is at the level of the spread between runs of one assembly (0,010–0,025 ms) and six times less than the tolerance of +0,1 ms. The sign is the same in all three places: it may be the pages that `markPage` no longer loses.

## Second frame state

In the b, c and x series, the harbor, forest and island fell into one of two states. Within the state of the pair with edits coincide to the 0–1 pixel, between the states - 6837 px (max 8) in the harbor 373–376 px (max 2) in the forest 17 784 px (0,86 %, max 3) on the island. Differences lie in the mobile: bands of clouds, foliage, water. The same island (0,78–0,86 %, max 3) was seen on Mac, where VSM is turned off, and in the series f.

**It's not a VSM or a race.** We have a fortune in `main` and with the edits, the pixels are the same (x1 ↔ b1harbour 0forest 3island 2 px). Without TAA and SSAO history, three runs of the probe coincided to a 0–1 pixel.

**The reason is whether the world stood before the reset of history.** If everything is already loaded to `streaming wait`, the reset is on the frame immediately after the step of world. If the download had to wait, the world before the reset is worth a few frames. And the frame takes some of the state from past frames:

- clouds are placed on the tick of the previous frame: `SceneGlobals::setSky` reads `tickCount` before `setTime` updates it (`WorldView::preFrameUpdate`);
- the exposition goes behind the sky with a delay of two frames: in the probe, the illuminated scene of the frozen frame changes in the repetitions of 0 and 1 and does not change anymore.

In the world that is standing, this delay is extinguished, after a step, no. The first frame of a new story TAA it is different, and through 16 his footsteps in history remain his mark.

Indirect confirmation: in `streaming.csv`, the three runs with the least number of rows (1389, 1389, 1403): eight of the nine points in one state, the two with the highest (1883, 2139) all six in the other.

**Editing in the test bench:** `streaming wait`  `deterministic on` mode holds the loaded world four frames before reset (`DeterministicHoldFrames`, `testbench_loop.cpp`), had to wait for download or not.  y series: all five runs at all three points in the standing "state in" the standing state (b and x — 12 points from 24),  0 px harbor in all 10 pairs.

Lag of clouds per frame in the game is not the rules: it is constant and the eye is not visible, and editing would shift all the reference frames.

## Remaining work

 y, 10 pairs: 0 market, 0,  0 (4 pair) or 1 px (6 pair) forest  0 (3 pair) 3 px (3 pair)  35–38 px (4 pair), max 2.

It's discrete states again, not noise:

- forest: same pixel (1321, 552) distinguishes y1, y2 from y3–y5 and x4  x2, x3;
-  35 pixels of y3 run are the same coordinates as the 38 run pixels c1 in `main` (small 1–7 pixel spots on rocks, trees and roofs throughout the frame); 3 pixel run y1 - one spot (1492, 598–600).

What is known: inside the frame, all VSM buffers are constant, and between the two runs the contents of the `clusters.ssbo` (cluster buffer differ the order in which streaming published objects). With `JIVAT_VSM=0`, there were no such states in five runs of the v series, but it went without a parallel load. No reason found; leftover [issue #946](https://github.com/kaifaty/GothicAI/issues/946).

Not rules, because it's not a race and the result of the probe is not affected:

- `vsm_fog_shadow.comp -DPAGES`, `flushCache`: for two empty adjacent streams at the end of the group writes a page with coordinates outside the table (`imageAtomicExchange` outside the image boundary);
- slices without samples (`steps == 0`) in `fog_epipolar.comp` leave `tMin` equal to NaN, and marking fog pages counts the page from them NaN.

## How to compare

This is the 10 acceptance of November. After correcting the GI history, all four points must match in each pair. [Net pairs from 22 November](../2026-11-03-streaming-optimisation/deterministic-shots.md#ryzen-2026-11-22).

1. Both runs on Ryzen in a row, one binar, feature switches its variable. VSM stays on.
2. `shots_diff.py` should give 0 pixels at four points with waiting.
3. If the point is different, remove the off and on again: the edit is accepted when each of the four points gives 0 at least one pair off ↔ on. The market and the harbor always match; forests can differ by 1 pixel, islands by 3 or 35–38 pixels (max 2) in the same places.
4. `perf-market-teleport` they look with their eyes as before.

The same rule applies to 800×600.
