# The shadow of the sun blinks black over the forest of oil

Date: 2026-11-18. Status: Black pages corrected in the first round. Blinking shadows away when overflowing the pair limit is removed in [second-round](#second-round): the selection of blocklets on the page is made, and the overflow now discards the pairs according to the rule. Price from inside the forest (+0,8 ms of VSM passes) was accepted by the leading, the pair limit does not decrease. Overflow of 256 and 1 024 full firs remains and awaits levels for shadows (task 5 [engine-work](engine-plan.md)). 2026-11-19: [third-round](#third-circle-rhythm-in-4-frame) I found why one distant shadow was still blinking in the 4 rhythm of the clip footage. Page layout now does not depend on selection or on the grid of jitter ([third-version](#third-version-layout-on-the-grid-of-the-table)). At the test bench of 1 024 full firs, selection from 30 m is still changing: the demand for one rough page walks more than the reserve of hysteresis; no flashing in the frame, the rest — [debt #1592](https://github.com/kaifaty/GothicAI/issues/1592). Price of the third version on the forest with levels (up to +0,6 ms of VSM passes) the presenter took 2026-11-19.

A user saw on a Ryzen screen during [timber-measurement](tree-cost.md) that "part of the screen blinks black.". The hillside under the camera and the valley went into black shadow in pieces on the pages of the shadow map (VSM), and the neighboring run of the same kind was illuminated normally.

![ 270 video shot: it was (main) | became](shots/shadow-flicker-pair.jpg)

## Summary

1. **The reason is the overflow of the limit of pairs "meshlet-page" and the tail of the pair buffer from the last frame.** The VSM (`vsm_visibility_pass.comp`) Visibility Pass reserves pair slots with a counter. The cluster that crossed the 524 288 limit left its slots below the limit unwritten. They had a couple of past shots in them. Packaging (`vsm_pack_draws.comp`, 1 pass) reads all slots below the limit. She counted these pairs to their drawings beyond the ranges that the 0 pass had spread out on the score of this frame. Couples fell into the range of the next drawing, and she drew other people's meslets with her pipeline. These are the meslets of another bucket, read in someone else's top layout. Garbage triangles cut in the rectangle of the page, filled the entire page with near depth: the whole page in the "shadows".
2. **Eat is the first thing that fills the limit.** The cluster of the object is its entire mesh: spruce A - about 724 smorglets. Its cluster goes entirely to every page that its sphere touches.  `near-30` 64 spruces ask for about 0,56 million pairs 256 – about 1 million, 1 024 – about 3 million. Control without fir asks for 24–26 thousand.
3. **Not every frame** — because which cluster will hit the limit and whose pairs lie in the tail, decides the order in which the graphics card performs the groups of visibility passage. Not every other couple gives away garbage. Without oils at the limit lowered to 16 384, the pairs also shimmer (5–63 per frame), but the slope does not blacken once.
4. **Fixing:** the cluster that has crossed the limit fills its slots below the limit with a `VSM_PAIR_SKIP` pair and the packaging misses it. The new `spilled` counter in `JIVAT_VSM_STATS=1` magazine counts pairs that lie beyond the range of their rendering: before editing 24–680 per frame, after — 0.
5. **Outcome:** 0 dark frames from 750 on 64, 256 and 1 024 firs;  `main` — 3,2–4,4 % on 1 024 spruces  64 — 35,6 % (in old behaviour). Control without fir has not changed.  VSM passes are not more expensive: +0,004 ms `VSM-rendering`.
6. **What the editing doesn't do:** pairs above the limit are still not drawn. Shadows of distant rough meeps and shadows of lamps fall out when overflowing. Here the first circle was wrong: they fell out not "steadily, without blinking.". Which clusters will be pushed to the limit, decided the order of the video card groups, and in the distance shadows appeared and disappeared from frame to frame. The average brightness of a large frame did not see this; scavenging and repairing [second-round](#second-round). Coarsening of the mip does not cure: a forest of 1 024 firs - 741 thousand meslets, more than the limit even for one page per spruce. Treat levels of detail for shadows ([debt #1556](https://github.com/kaifaty/GothicAI/issues/1556)).

## How to reproduce

 `scripts/bench/tree-shadow-flicker.bench` scenario: `near-30` view from [`perf-trees.bench`](tree-cost.md) - camera on a rock hill 30 m from the edge of the forest, noon. First stop frame and clip 25 s, then stop frame view `inside`. Forest sets build `scripts/content/fir_set.py forest` (`--count 0` ).

```bash
JIVAT_CONTENT=<набор> JIVAT_VSM_STATS=1 TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen \
  scripts/bench.sh tree-shadow-flicker <папка>
python3 reports/engine/2026-11-16-modern-trees/shadow_flicker.py <папка>/near-30.mp4 [--ref <клип-эталон>]
```

Measure – the proportion of frames of the clip where the average brightness of the slope under the camera (frame 0,08–0,40 × 0,60–0,95 frame) fell by more than a third from the benchmark. Reference - the median of the slope in the clip without limit (`JIVAT_VSM_PAIRS=4194304`): 73,5 from 255. `JIVAT_VSM_PAIRS=<n>` sets another limit of pairs: with it you can see the real demand of the scene and reproduce the overflow without a forest. When overflowing, the `meshletCount` counter is the lower limit of demand: the cluster throws the remaining pages after the first failure.

## Least reproduction

Ryzen, RTX 3080, 1920×1080, video clip 25 s (750 frames; run-down 500). Experience with "old behavior" – assembly with a switch that left the tail unwritten, as if on a computer `main`. The switch is removed after the experience.

| Run | Steam per frame (magazine) | `spilled` framed | Dark cadres |
|---|---:|---:|---:|
| 64 eating, old behavior | 0,559–0,563 million | 197–625 | 267 / 750 (35,6 %) |
| 256 oil, old | 0,962–0,968 million | 129–680 | 69 / 750 (9,2 %) |
| 1 024 eat, old | 2,14–2,19 million | 24–572 | 31 / 500 (6,2 %) |
| 1 024, old, without mesh shaders (`JIVAT_MS=0`) | 2,14–2,15 million | 202–604 | 27 / 750 (3,6 %) |
| 1 024, old, windless (`JIVAT_FOLIAGE=light`) | 1,86–1,92 million | 40–447 | 24 / 750 (3,2 %) |
| 1 024, rayless (`JIVAT_RT=0`) | 2,14–2,16 million | 65–179 | 34 / 750 (4,5 %) |
| without oil, limit 16 384, old | 19,5–20,6 thousand. | 5–63 | 0 / 750 |
| without oil, limit 16 384, with omissions | 19,6–20,2 thousand. | 0 | 0 / 750 |
| oilless, no edits | 24–26 below (the limit) | 0 | 0 / 750 |
| 1 024, just skips | 2,15–2,17 million | 0 | 0 / 750 |
| 1 024 limitless (`JIVAT_VSM_PAIRS=4194304`) | 2,94–3,17 million | 0 | 0 / 750 |
| `main` `3f071ac2e`, 1 024 | — | — | 24 / 750 (3,2 %) |
| `main` `24de3fddb`, 1 024 | — | — | 33 / 750 (4,4 %) |

Conclusion: blinking comes with overflow and only with a transfusion of steam. Wind, rays and mesh shaders do not remove it: they change demand no more than on the Internet 15 %. The light of the crown and bilaterality were not separately checked: they do not change either clusters or their spheres, and therefore the pair count. One spruce limit does not overflow: in the control set, a single spruce stands in 36 m from the camera, the demand is 24–26 thousand. On this view, the limit is already overflowing with 64 spruce.

## What's changed

- `vsm_visibility_pass.comp`, `emitCluster`: the cluster that crossed the limit writes `VSM_PAIR_SKIP` to its slots below the limit. The limit comes with a push-constant (`DrawCommands::vsmPairCap`).
- `vsm_pack_draws.comp`,  1 pass: misses pairs `VSM_PAIR_SKIP`. The couple who fell behind the range of their drawing, consider in `VsmHeader::pairSpill`.
- `vsm_common.glsl`: `VSM_PAIR_SKIP`, field `pairSpill`; `vsm_clear.comp` zero it out.
- `renderer_vsm.cpp`:  `vsm stats` string writes `spilled = …` and the limit of this run.
- `DrawCommands::vsmPairCap`:  524 288 or `JIVAT_VSM_PAIRS=<n>` limit for experiments;  VSM cluster buffers follow it.
- Test: `tests/vsm_pair_cap_test.h` in `gothic-material-texture-test`. The real `vsm_clear`, `vsm_visibility_pass` and `vsm_pack_draws` on the graphics card receive six clusters of three renderings: 42 pairs at the limit 40. Buffer tail filled with "'past frame'". The test checks that there is no overflow, each render takes only its own meslets, and the cluster that crossed the limit is not drawn. With an old shader, the test falls to "no pair is. packed past its draw's range".

## Numbers after editing

- **Dark footage:** 0 / 750 for 64, 256 and 1 024 oils; three runs on the branch merged with `main`, `spilled = 0` with `OVERFLOW`. The slope is held in 72,95–73,90 for everyone; standard — 72,97–73,87.
- **Overflow stability:** the difference in the brightness of the valley and the forest – the median 0,13, the maximum 0,90 of the 255. The standard without limit 0,08 and 0,56And the old behavior 0,66 and 13,7. This measure was blind: the average brightness of a large frame does not see a shadow spot in the corner of the frame. The measure of blocks of the second circle found on the same clips 41 flashing block in 1 024 firs and 3 - at 256.
- **Control without oils**, two runs on each assembly, stop frames 1920×1080. `near-30`: meanness `main ↔ стало` 0,006–0,009, `main ↔ main` — 0,007. `inside`: 0,002 and 0,002. The brightness of the frames is equal to hundredths: 68,06 and 53,61.
- **Time frame**, `scripts/perf.sh trees`, 2560×1440, 1 024 eating, two repetitions, look `view-2` (`near-30`). `main` `24de3fddb` — 20,872 ms, branch `72c68b787` — 19,949 ms.  VSM: `VSM-rendering` 4,740 → 4,744, `VSM-visibility` 0,171 → 0,173, `DirectSunLight-VSM` 0,465 → 0,474 ms. The difference in −0,92 ms was given by passes outside VSM (`GI-Lighting`, `SSAO-depth`, `Irradiance`): this is a scattering test bench, not editing.

## Mild degradation: why not "coarser meep"

The problem asked that when the limit is exhausted, the shadow becomes coarse, not blackened. The first circle did so: shifting the mip of the sun’s pages on the load of the previous frame. The frame counter raised the offset if the pair is greater than the 0,85 limit, and slowly lowered if less 0,35. Experience with 1 024 fir:

| Variant | Steam-size | Displacement | The Brightness of Valley and Forest vs. the Standard |
|---|---:|---:|---:|
| just skips | 2,15 m (Overflow) | 0 | +0,65 |
| slip-over | 1,05–1,08 m (Overflow) | 3,0 (ceiling) | +1,51 |

When the displacement of three mipa pages became 64 times larger in area, and the pair became less only 2,9 times. Reached the floor: spruce whole, all of her 724 meshlet, lies in at least one page of each mip next to her. 1 024 eat - 741 thousand meslets, this is more than the limit. Coarsening made the shadows of the entire frame 8 times coarser, and the overflow remained. So he refused to do it.

What you see when you overflow now. Visibility passes through the mipas from small to large, the lamps last. Couples beyond the limit are shadows of rough meeps: far slopes, far edge of forest, yard by hut. Near shadows are intact. Average error in the valley and forest - +0,65 brightness. The conclusion "it does not blink" was wrong: on average, the error is in place, and in some places shadows appeared and disappeared ([second-round](#second-round)). The shadows of the lamps fall out completely when overflowing. There are no lamps this day.

![where the shadow disappears when overflowing: red is lighter than the standard without limit](shots/shadow-flicker-overflow.jpg)

## Remaining work

- **The pair limit is full on any kind with 64 and more full firs.** Treat your level of detail for shadows (p. 3 [level-proposals](tree-cost.md#what-this-implies-for-levels)) or selecting the blocklets of the subject on the page. Measure of readiness – `meshletCount` below the limit on all `perf-trees.bench` types `JIVAT_VSM_STATS=1`. Recorded in [debt #1556](https://github.com/kaifaty/GothicAI/issues/1556). The selection of slugs is done in the second round: 64 spruces are now placed, 256 and 1 024 are not.
- **The shadows of the lamps fall first when overflowing:** the passing of sight puts them last. In the second round, the lamps are allowed first.
- **The overflow meter is understated:** after the first refusal, the cluster does not count the remaining pages. In the second round, demand is counted before the pairs are recorded, and `demand` in the journal is total demand.
-  `VSM` in [forestry](tree-cost.md) tables cannot be read as shadow price. The black pages are gone, but the shadows beyond the limit are not drawn.

## Location

Clips and footage - off git, `~/.local/share/gothic-ai/remaster/trees-fir/shadow-flicker/`:

- `before-main-24de3fd-f1024-near-30.mp4` — "was, `main`, 1 024 spruce;
- `after-fix-f1024-near-30.mp4` — "became";
- `before-after-f1024-near-30.mp4` — the slug was " | became", 1920×540;
- `before-after-f1024-near-30-frame270.png` — the darkest frame "was" next to the same frame "became";
- `overflow-skip-vs-uncapped-diff.jpg` — where shadow disappears when overflowing;
- `perf/main-24de3fd`, `perf/fix-72c68b7` —  `perf.sh trees` time measurements with video card passes;
- `runs/` — all runs with journals: `r*`, `s*` - experiments `fix-*`, `main-*` before merging with `main`, `m-*` after;
- `sets/` — forest sets, copy of `~/gothic-ai/tree-shadow-flicker/content/` on Ryzen.

## Second round

Date: 2026-11-18. The user watched the snippet "was | it was the first round: "in the foreground fixed, and in the background, where the trees still blink.".

![ 302 and 303 frames: after PR 1557 | second circle, bottom - jump maps](shots/shadow-flicker-round2.jpg)

### What was wrong with the first assessment

The measure of stability was the average brightness of a large frame - slope, valley and forest. The shadow spot at the farm that appears and disappears shifts the mean frame by fractions of one and sinks in it. Hence the incorrect phrase "fall out – steadily, without blinking". When overflowing, which clusters will be pushed to the limit, the order of the video card groups was decided, and it changes from frame to frame.

**Measure of blocks** (`shadow_flicker.py --blocks <клип> [--map карта.png]`):
- the frame is reduced to 480×270 and divided into 10×10 pixel blocks;
- the block "jumps" if its brightness between adjacent frames has changed by more than 15 % of its median on the clip (plus 4, so that the dark blocks do not jump with noise);
- the video flashes if at least one block jumped three times or more; second number – shots where two blocks or more jumped.

Map draws block jump number in red over the middle frame of the clip. The measure repeats the user's first count and gives the user's number.

> **Amendment of the third round.**  10×10 blocks with 15 % threshold, the spot that disappears on the 2 frame from 4, not seen. On the `b2-f1024` clip of the end of this circle, they give a 0 flashing blocks. The third circle measure (960×540, blocks 6×6, 8 %, without grass at the camera) finds there two blocks at the shed on the 374 jump. The line "0, 0" in the [number](#figures) table below is only true for the old measure; [calculation](#third-circle-rhythm-in-4-frame).  `--blocks` mode now considers the default new measure, the old one — `--size 480x270 --block 10 --jump 0.15 --exclude none`.


| Video of `near-30` after PR 1557 | Blinking blocks | Jumping footage | Worst block | Location |
|---|---:|---:|---:|---|
| 1 024 fir | 41 from 1 296 | 366 from 750 | 346 | x 0,65–1,00, y 0,37–0,70: valley, farm |
| 256 | 3 | 73 | 238 | x 0,60–0,67, y 0,37–0,41 |
| 64, control | 0 | 0 | 0 | |
| 1 024 limitless | 0 | 0 | 0 | |

### Where is the demand

 `vsm stats` second round counters count full demand before pair recording. This is a type of `near-30`, 1 024 spruce, 1920×1080:

| | Lamps | Mips 0–4 | Mik 5 | Mik 6 | Mik 7 | Mik 8 |
|---|---:|---:|---:|---:|---:|---:|
| after the selection of the slugs, thousands of. | 23–27 | 30–40 | 481–487 | 512–521 | 299–302 | 250–255 |

The forest on the screen lies in the mips 2–5.  5–8 also detects fog (`vsm_fog_shadow.comp`): it takes the mip four times coarser than the screen at the same point, and covers the entire frame with beams. In a rough page, the spruce lies entirely in one record. Selection of slugs there does not give anything, only the level of detail for shadows would help.

### Work completed

1. **Selection of the subject's obstacles on the page.** Transparency (`vsm_visibility_pass.comp`) no longer writes pairs. For each page entry that is affected by the cluster sphere, it records the candidate "cluster – record – basket". New `vsm_cull_meshlets.comp` Pass takes candidate by one group of 64 streams. For an object—a specimen of a static pouch without deformation and morph—it checks the sphere of each meslet against the rectangle of the record or face of the lamp. The remaining clusters (earth, skins, strands) go entirely as before.
   -  `PackedMesh` counted the spheres of mellets before, now it stores them, levels of detail, too. `StaticMesh::meshletSpheres` keeps them on the processor. The total array on the video card is `MeshletSpheres` (`graphics/meshletspheres.*`): the i mesh mesh is on the displacement of `Bucket::meshletSpheres` plus i. The array fills `DrawBuckets` when it writes baskets with the same frame and the same `patch.comp` as the instances.
   - The radius of the meshlet grows on the scale of the instance and on what shifts the vertices: the wind of the tree and the wave of the material (the difference between the sphere of the cluster and the `bboxRadius` basket) and the thickness of the.
   - The 32 rule of pixels of the visibility pass remained on the cluster. There is no meslet for meslets: otherwise the small meslets of a coarse mip would erase the shadow of a distant tree.
2. **The limit is by the rule, not by the counter race.** Pairs split into baskets:
   - first lamps - 16 baskets by distance from the camera;
   - and then the pages of the sun go from small to large, and in the mipe, the ring of the table of pages that the record reaches, from the center out.

   `vsm_clear.comp` at the beginning of the frame zeroes demand and transfers baskets drawn in the previous frame, in the `admitPrevBits`. The header buffer is zeroed when creating: in the first frame, no basket is listed as drawn. The first pass of `vsm_cull_meshlets.comp` counts the pairs of each basket, the second writes them. Before writing, he takes the baskets in order until the amount is placed in the limit. The first basket is over the limit and everything behind it is thrown away entirely. Demand is calculated before at least one pair is recorded, so the order of the video card groups does not solve anything: with a fixed camera, the same baskets are discarded. The basket discarded in the previous frame only returns if it fits into the 7/8 limit. The basket drawn in the last frame holds the entire limit. So the demand at the border does not include and does not turn off the ring of pages: early baskets walk on ±12 thousand pairs, and the 1/8 limit is 65 thousand.
3. **Counters.** `JIVAT_VSM_STATS=1`  `meshletCount` (drawn), `demand` (post-selection demand; `OVERFLOW`, if it is above the limit,) `whole clusters` (demand if we take clusters as a whole), `candidates` and `vsm pairs by class` string with the demand for lamps and each mip and with what is discarded.
4. **Test** `vsmPairCapRecords` (`tests/vsm_pair_cap_test.h`) it runs real `vsm_visibility_pass`, `vsm_cull_meshlets` and `vsm_pack_draws` on a graphics card. Data: three sun records (0–2 mips) and lamp face, seven meslet object and earth cluster. Test checks:
   - `vsm_clear.comp` it zeroes out demand, candidates and pairs of entire clusters and transfers the painted baskets to "the past frame";
   - the object records only the slugs whose spheres touch it, and the spheres are read by the displacement of the basket;
   - the sphere of the meshlet grows by the instance scale (2) and by the reserve of the cluster sphere over the mesh (wind, wave): the 6 meshlet touches the 0 mipe page only so;
   - cluster without spheres goes entirely;
   - baskets go in order and lamps go first; at 16, 17 demand drops the 1 mip and everything behind it, although the 2 mip would fit in;
   - the discarded 1 mip does not return at the 17 limit without a margin of 1/8;
   - the painted basket enters exactly at the limit;
   - packaging misses the `VSM_PAIR_SKIP` (slot finding the first round review); the slot names the existing render, so without the filter it would have taken it for sure, not on the race;
   - `spilled = 0`, and no drawing takes past frame pairs.

   The first version of the test fell on the demand check in the saved check on the Ryzen. The error was in the test: he put a single matrix of the species. The scheider takes the center of the sphere through the view of the sun, and the radius translates to the scale of 1/1024 per centimeter (`smWidthInv`, as in the case of the Sun `Camera::mkViewShadowVsm`). At a single form, the mellets in 32 cm from the center were in 32 units NDC, behind the page table, and the demand for sunbaskets came out zero. Now the kind of test scales x and y to 1/1024 as a game. Checks are old, their messages write the actual demand baskets.

The rule in this circle was measured by the:
- baskets whole mips gave 0 flashing blocks, but dropped the entire 5 mipe: the valley became lighter than the standard on 11 from the 255;
- greedy filling, which after a broken basket tries the following, swung the number of drawn pairs between the pictures from 230 to 480 thousand: large rings of meeps 7–8 now entered, then no;
- prefixed baskets with hysteresis.

### Figures

 `tree-shadow-flicker.bench` runs on Ryzen, RTX 3080, 1920×1080, two for each forest. Counters taken during the video `near-30` and after it on the form `inside`.

| Forest |  `near-30` Demand: Entire Clusters by Messel | Drawn by | Demand `inside` | Drawn by | Blinking blocks, two runs |
|---|---|---:|---|---:|---|
| oilless | 24,5 thousand → 18,6–19,0 thousand. (×1,3) | everything | — | — | 0 (run-off) |
| 64 | 0,86–0,96 million 0,24 million (×3,6–3,9) | everything | 1,38–1,57 million 0,25 million (×5,6–6,2) | everything | 0, 0 |
| 256 | 1,60–1,70 million 0,78–0,79 million (×2,1) | 0,48–0,49 millions, 7–8 mips and mip edges dropped 6 | 2,65–2,87 million 0,68–0,70 million (×4) | 0,37–0,39 millions, Mips thrown away 7–8 | 0, 0 |
| 1 024 | 2,68–2,78 million 1,61–1,63 million (×1,7) | 0,23–0,25 millions, outer rings of the 5 and mipas discarded 6–8 | 3,2–3,6 million 1,13–1,16 million (×3) | 0,37–0,40 millions, Mips thrown away 7–8 | 0, 0 |

In all `spilled = 0` runs, candidates are no more than 20,5 thousand at capacity 524 288. In 256 spruce, the cut once moved outwards before the start of the clip, when the 1/8 limit was released. During the clip, exactly 482–491 thousand is drawn.

- **Control without oils**, stop frames against two runs after PR 1557. `near-30`: |former - new| 0,008, |former - former₂| 0,009; `inside`: 0,003 and 0,003. The average brightness is the same: 69,94 and 57,03.
- **What's thrown away, 1 024 ate.** Median 60 frames of the clip vs. clip without the limit of the first circle (`r4-f1024-full`, same view).  +0,36 brightness from 255, after PR 1557 was +0,38. In the frame of the valley and farm: +1,0, was +0,7. Pixels that went beyond 6, — 1,3 % vs 1,2 %. Lighter than the standard distant ridge and the farm yard: these are the outer rings of the Mip 5, and in the clip they stand.

### Cost

One Quiet `shadow_flicker_price.sh`: `perf-trees.bench`, 1 024 Eat, 2560×1440, `JIVAT_GPU_PASSES=1`. Branch `c544ed714` - the code of the second circle, merged with `main` `60a42adf2`; squashing of "the branch, main, branch". Time in MS:

| Type | Footage: main /branch | `VSM-rendering` | `VSM-visibility` |  VSM passes together |
|---|---|---|---|---|
| `inside` (view-1) | 26,38 / 26,34, 27,82 | 5,03 / 5,50, 6,20 | 0,189 / 0,201, 0,221 | 6,15 / 6,53, 7,34 |
| `near-30` (view-2) | 20,49 / 16,83, 18,49 | 5,01 / 2,53, 2,83 | 0,175 / 0,191, 0,209 | 5,88 / 3,33, 3,74 |
| `far-100` (view-3) | 20,92 / 21,17, 21,90 | 5,22 / 6,08, 6,24 | 0,205 / 0,214, 0,223 | 6,01 / 6,88, 7,05 |
| `far-300` (view-4) | 17,47 / 12,70, 12,98 | 5,06 / 0,51, 0,52 | 0,205 / 0,231, 0,236 | 5,80 / 1,25, 1,29 |

- `near-30`  `far-300` is cheaper on the 2,0–4,7 ms frame.
- `inside`  `far-100` is more expensive on `VSM-rendering` on 0,5–1,2 ms. Two runs of the branch themselves diverge on 0,7 ms: the noise of the test bench is great, but the sign of both has one.
- Why is more expensive: `main` drew a random portion of pairs from 5–6 mips (fog and far pages), and the branch draws the admitted baskets entirely. Selection of slugs removed cheap pairs - slugs off the page, which were cut off by planes. There's work left that gives shade.
- `VSM-visibility` with the passage of meslets more expensive on 0,01–0,03 ms.
- Memory: candidate buffer - 8 MB at limit 524 288. Spherical Array – 16 bytes per mesh of loaded static mesh.

### Remaining work

- **Price from inside the forest accepted** (decision leading 2026-11-18). The brief set the threshold of +0,5 ms of the frame, and on `inside` the branch on average two runs more expensive than `main` on 0,71 ms of the frame and on 0,79 ms of passes VSM. On other types, the frame is cheaper. `main` it was cheaper only because it accidentally under-drawn distant shadows. The pairing limit remains 524 288.
- **Demand for 256 and 1 024 full firs above limit** —  5–8 mips, shadows of fog and distant rings. Treat levels for shadows: spruce with `fir_set.py --levels` levels in the distance draws 1/8 smorglets. Duty #1556 remains.
- **List of candidates** keeps up to 524 288 records of "the cluster-record"; it's now up to 20,5 thousand. If it is overflowing, then which candidates are lost will again decide the order of the groups (`LOST` in the journal).
- **Cutting baskets** it can shift outwards at a fixed camera when demand falls on the 1/8 limit: the ring of pages appears once and remains.

Out git, `~/.local/share/gothic-ai/remaster/trees-fir/shadow-flicker/round-2/`:
- `before-after-f1024-near-30.mp4` — plugging "after PR 1557 | second round", 1920×540;
- `blocks-pr1557-f1024.png`, `blocks-round2-f1024.png` — the maps of the two halves, and their JSON;
- `shadow-flicker-round2-sheet.png` — full-length;
- `runs/` — run with magazines: `a1` - baskets in whole mips, `a2` - greedy filling, `a3`, `b1`, `b2` - the result; `price/` — bid (`main`, `fix-1`, `fix-2`).

## Third circle: rhythm in 4 frame

Date: 2026-11-19. After PR 1566, the user saw that there was "still a slight flash of one shadow in the distance". PR 1566 he promised that when the camera is still, the same baskets are thrown away. The promise held for baskets, but not for pages.

### Previous state

Third Circle Block Measure (`shadow_flicker.py --blocks`): 960×540 frame, 6×6 blocks, jump – the change in brightness of the block between adjacent frames is greater than 8 % of its median (plus 4). Grass by camera (x < 0,18, y > 0,66 frame) is not considered to be she's wobbling in the wind and jumping in the clip without oil.

| clip `near-30` | Blinking blocks | Jumping footage | Worst blocks |
|---|---:|---:|---|
| `b2-f1024`, second-round | 3 | 374 | (0,694; 0,356) and (0,700; 0,356) —  374 jump: land in front of farm shed behind forest |
| `b2-f256` | 21 | 234 |  234 jump: far points of the edge, (0,469; 0,267), (0,25; 0,30) |
| `b2-f64`, fir-free `b1-f0` | 0 | 0 | — |
| `b2-f1024` old-fashioned (10×10, 15 %) | 0 | 0 | — |

The barn has a strict rhythm: 2 frame of the clip with a shadow, 2 without. The dark value (~54) is true: there is no limit and there is exactly as much control there.

### How found

**Time-story** `JIVAT_VSM_STATS=frames` (`Renderer::logVsmFrame`, `renderer_vsm.cpp`). After passing the slugs, `VsmHeader` is copied to the read buffer of its frame slot, and read when the slot comes again: there is no expectation of the graphics card. The line for each frame in a row contains:
- frame number, candidates, page records, pairs drawn, demand;
- the first discarded basket and whether it was drawn in the last frame;
- `admitBits` and `admitPrevBits`;
- `gpu==cpu` — the same `admit()` selection repeated on the processor according to demand and past frame;
- `prev==last` — the last picture of the picture is the same as the one he painted;
- demand for each empty basket with `+` (drawn) or `-`.

Selection mode doesn't change. The `c1` (with magazine) and `c2` (the same `30dbf01a265c` engine, without magazine) runs on the 1 024 full firs are given in the barn the same way 374 jump, pattern "LLdd" in one phase, 376 light frames from 750.

 `c1`, 1 499 footage of clip recording:
- `admitBits` never changed;
- `gpu==cpu` in all frames, `admitPrevBits` is always equal to `admitBits` of the frame in front of it;
- hysteresis, state transfer between frames in flight and recording `admitBits` group work as intended, candidates no more than 17 thousand with capacity 524 288.

The basket composition has changed:

```
vsm frame 1360: … drawn 221045, demand 1599408, cut m5r9 313296 left out before, gpu==cpu … bins m4r4+8799 m4r5+2071  … m5r6+130147 m5r7+93 m5r9-313296  | фаза 0
vsm frame 1361: … drawn 234174, demand 1618608, cut m5r9 312466 left out before, gpu==cpu … bins            m4r5+23503 … m5r6+130140 m5r7+20 m5r9-312466  | фаза 1
vsm frame 1362: … drawn 233578, demand 1618023, cut m5r9 312473 left out before, gpu==cpu … bins            m4r5+23503 … m5r6+130150 m5r7+93 m5r9-312473  | фаза 2
vsm frame 1363: … drawn 235908, demand 1613482, cut m5r9 312470 left out before, gpu==cpu … bins            m4r5+23501 … m5r6+130144         m5r9-312470  | фаза 3
```

The composition repeats with the period exactly 8 rendering personnel: the availability of `m4r4` autocorrelation 1,00 shifting 8 and 0,99 on 16. Eight is the number of phases of jitter TAA (Halton 2, 3; `Taa::Phases`). In phases, `m5r7` holds a 93–101 pair in 0, 2, 4, 5, 7 and 17 – in phases 1, 3, 6. So 76 pairs of records at the barn go into discarded `m5r9`. Clip writes every second frame of the render: the test bench picture draws its frame through `Renderer::screenshoot`, and jitter goes on each. In the odd phases of 1, 3, 5, 7, shadow disappears on the 2 frame of the clip from the video 4.  256 firs are similar, but 1 frame 4.

### Reason

A basket of pairs is set by a page record, not a page. Records are squares 2×2 and 4×4 from `vsm_clump_pages.comp` and horizontal stripes to 15 page `vsm_merge_pages.comp`. Squares are counted from the grid that begins with the first marked page of the row strip. The record basket is the ring of its far page (`vsmSunBin`), and the slice throws the baskets away entirely.

The page at the cut, merged with the more distant, goes into their basket. Page markup at the edges changes with the frame jitter, behind it squares and stripes are shifted. Page by the barn (5 mip, 7 ring) was either in its `m5r7` record (drawn), then in the band to the 9 (`m5r9`, discarded). The switch was not needed here: both the magazine and the clip show exactly eight phases.

### Change

**First version** (`cf7a26d1b`): no square or stripe holds pages on either side of the edge of baskets drawn by the past frame. After that, one of them was a set:

| Set | Blinking blocks `near-30` | Drawn by `near-30` |  `inside` selection, still camera footage |
|---|---:|---:|---|
| 1 024 fir-fruit | 0 | 460–511 until (edited 217–253) | changes in each of the 600 frames |
| 256 full | 0 | 474–498 thousand. | changing in each 600 |
| 256 leveled | 0 | 217–226 thousand, all | it doesn’t change: there is no overflow |
| 1 024 leveled | 0 | 375–413 thousand, all | changes from 543 to 600 |

On `near-30`, the blinking went away. But the `inside` magazine found that the first version rocks the cut: before editing, the selection there changed once per 600 frames.

```
vsm frame 2720: … drawn 404556, cut m7r1 350684 left out before … bins m6r1+144176 m7r1-350684
vsm frame 2721: … drawn 396441, cut m7r0 299492 drawn before    … bins m6r1+144176 m7r0-299492
vsm frame 2722: … drawn 410058, cut m7r1 350680 left out before … bins m6r1+144175 m7r1-350680
```

How the cut swings:
1. When the 1 ring of the 7 mipe is discarded, the bands are cut at the edge of the 0 rings and 1.
2. The inner parts of the bands fall into the 0 ring, it asks for 299 thousand pairs and does not fit.
3. Then the entire 7 mipe is thrown away, there is no edge in it, the stripes merge and go into the ring 1.
4.  0 ring is empty "and re-enters" – cycle repeats.

The cut along the edge made the layout a function of the cut, and the cut a function of the layout.

**Second version** (`a99be18a0`): in the first basket mepe, thrown by the previous frame (`vsmCutMip`), neither the square nor the stripe hold two rings, wherever in this mepe the cut is located. In other mipas and without overflowing, the pages merge as before. The layout now depends only on the cut-off mip.

The calculation was as follows: the cut of records does not reduce the number of pairs, so the transition of the cut to another meep fixes itself. For bands, this is true: checking the sphere against the rectangle, the 32 rule of the cluster pixels, and checking the depth of the monoton pages by combining. For squares, no, the test bench denied it ([below](#checking-the-second-version)). The square 2×2 or 4×4 captures unlabeled pages, and in the slice mepe it breaks down into one marked, and the pair becomes less.

Inside the cut-off meep, each page has its own basket, and the hysteresis holds the cut as before.

Test of the second version (`vsmCutMipRecords`) replaced by the third test ([below](#third-version-layout-on-the-grid-of-the-table)).

### Checking the second version

Two over-budget runs allowed by the user, with log:

| Set | Blinking blocks `near-30` | Change of selection for clip `near-30` | `inside`, last 600 of the staff |
|---|---|---:|---|
| 1 024 leveled (`e2`) | 0, no overflow: 375–413 thousand pairs | 0 | 0 shift: `m8r0` cut, 8 mipe discarded entirely (154 thousand.); 2 changes only in frames immediately after the teleport |
| 1 024 full (`e1`) | **5**: at the shed of 170, 170 and 169 jumps, (0,881; 0,389) — 29 | **1 497 from 1 499** | 0 shift `m7r0` |

In this content, the second version is. In full forest, a cut with `near-30` swings between the 5 and 6 mips through the frame:

```
vsm frame 1360: … drawn 221045, cut m5r9 313296 drawn before  … bins m5r5+39939 m5r6+130147 m5r7+93 m5r9-313296 …
vsm frame 1361: … drawn 430716, cut m6r6 517222 left out before … bins m5r0+14924 m5r2+36553 m5r3+59265 m5r4+88188 m5r5+88944 m5r6+39584 m5r7+21509 m5r8+17545 m5r9+104 …
```

How the cut swings:
1. Cut in the 6 mipe, the 5 mipe is drawn whole and not cut.  5 MIP asks for 483 thousand pairs (479–504), of which 312 thousand – in long bands `m5r9`. They do not fit in at full limit.
2. The cut goes into the 5 mip, the 5 mip cuts into rings and asks for 370 thousand. (360–393). The whole mip fits in, the slice comes back into the mip 6.

The cut reduced the demand for MIP 23 %. These are squares: in the slice mepe, they break up into single marked pages, and the unmarked pages of the square no longer take pairs. Without a cut, the layout of the mip depends on where the cut is, and the loop is closed already between the mips, not between the rings.

The pickup didn't go any further. The user chose the layout of the pages, which does not depend on the selection at all.

### Third version: layout on the grid of the table

User decision 2026-11-19. The layout of records should not depend on the selection cut, nor on the jitter TAA, and the basket of records - only on the layout. Then the demand for baskets does not depend on selection, and the loop is impossible for the device; hysteresis remains the same.

What was the bad of the previous layouts:
- **`main`.** The grid of squares began with the first marked page of the row strip. One mark on the edge, which the jitter puts or doesn't put, shifted all the squares of the stripe. The bands went through the rings, and the far page record basket carried the near pages into someone else's basket.
- **Both versions of the cut.** The layout depended on the selection of the past frame: from the edge of the cut in the first version, from its mip in the second. The cut changed demand: the stripes get bigger and the squares lose unlabeled pages. Changed demand drove the cut.

**Third version** (`fc757e8e8`, `vsm_common.glsl`, `vsm_clump_pages.comp`, `vsm_merge_pages.comp`):
- **Cart rings with a 2 page width** (`VSM_RING_WIDTH`). Mip takes 8 from its 16 basket seats. The center of the table (16) is even, so the boundaries of the rings go along even columns and rows.
- **Squares only 2×2, on even x and y tables.** The square of such a grid always lies in one ring. The rule of "at least two marks and not one line" is the same.  4×4 squares are no longer in the same ring: the 4×4 square never lies in the same ring as the width of the square 2.
- **The strip ends at the change of the ring and on each 8 column of the table** (`VSM_STRIPE_PAGES`). The end of the page does not depend on which page it started from.

What does this mean:
- each record is in one ring, and the basket of any page is its mip and ring, whatever is marked next to it and whatever the previous frame draws;
- `admitPrevBits` no more reading, `vsmCutMip` removed;
- the superfluous label only changes its record.

Why is the width of 2, not 1  4:
- with a width of 1, the 2×2 square almost never lies in the same ring, and each mipe would have single pages;
- at the width of 4, the squares of 4×4 remain, but the 4 basket comes out on the mip, and the outer ring of the mip (most of the pages of the mip from the first fall there) is one basket in half a microp.

The width of 2 cuts a quarter of the mip and leaves squares 2×2.

The record still merges with the neighboring only in the neighborhood and in the table, and in the pool of pages. Where the band ends depends on where the placement put the records; the rings don't change that.

**Test** `vsmLayoutRecords` (`tests/vsm_pair_cap_test.h`,  `gothic-material-texture-test`) drives the full frame chain on the video card: `vsm_clear`, `vsm_mark_pages`, `vsm_clump_pages`, `vsm_list_pages`, `vsm_alloc_pages`, `vsm_merge_pages`, `vsm_visibility_pass`, `vsm_cull_meshlets`.  32×32 pixel screen, pixel marks mip cell 0. Test checks:
- layout: each entry in one ring, squares on an even grid, a band in one 8 column, each marked page in exactly one record; expected 11 records;
- that the layout is the same for any baskets of the past frame: none, all, two prefixes of the 0 mipe and the cut in the mipe 1;
- the fact that the label far away (3, 3) and the label at the edge of the row (22, 16), as from the jitter, do not change any other record;
- four-shot. The cluster asks for 10 pairs to record 30, 40 and 40 ring-ring 0, 1 and 2. At 72, the 1 ring is at the full limit (70), but not at the limit 7/8 (63). From the frame where nothing was drawn, the 1 ring remains outside, from the frame where everything was drawn, remains inside. The layout, demand and baskets are the same in each frame.

With `main` shaders, test falls on "(17,12 4x4) (10,16 12x1)". The third version passes: `passed`, 2 546 544  Ryzen (RTX 3080). `glslangValidator` collects all 277 shader variants that include modified files.

### Verification of the third version

Three `tree-shadow-flicker.bench` runs with magazine (Ryzen, 1920×1080). Selection changes are counted for the last 600 frames before the end of the clip (`near-30`) and before the snapshot (`inside`).

| Set | Blinking blocks `near-30` | Change of selection `near-30` | Change of selection `inside` |
|---|---:|---|---|
| 1 024 full (`f1`) | 0 | **230 from 600** (511 whole clip) | 1:  2124 frame, via 2 frame after teleport, further 0 |
| 1 024 leveled (`f2`) | 0 | 0: no overflow, demand 314–366 thousand (in the second version 375–413) | 2:  2124 and 2130 frames, via 2 and 8 frames after teleport  0 per 594 frame; cut-off `m7r0` |
| fir-free (`f3`) | 0 | 0, demand of 20–22 thousand. | 0, demand of 9–15 thousand. |

**The control is the same as the previous one.** Stop-frame `near-30` control of the second round and two controls after PR 1557 average 0,007–0,010 from 255and the two former controls between them 0,008–0,009. For `inside` — 0,003–0,004 vs 0,003; the average brightness is the same as 69,94 and 57,03.

**What swings in the full forest.** Switches one basket – `m6r0`, ring 0 mip 6. Its demand jumps between 49–50 thousand and 144–155 thousand pairs and sometimes (it is not possible to do so 91–98):

```
vsm frame 1504: … drawn 450990, cut m6r1 323854 left out before | … m5r5+32 m6r0+49687 m6r1-323854
vsm frame 1505: … drawn 400968, cut m6r0 145294 drawn before    | … m5r5+32 m6r0-145294 m6r1-323867
vsm frame 1506: … drawn 451052, cut m6r1 323854 left out before | … m5r5+32 m6r0+49685 m6r1-323854
```

With 145 thousand basket does not fit into the full limit (400 thousand + 145 thousand), with 50 thousand fits into the full limit 7/8. A jump in 96 thousand pairs is greater than the reserve of hysteresis (1/8 limit, 65 thousand.). The records are the same hundred (123–124), candidates are almost the same: it is not a matter of layout, but whether one rough page is marked. In the 6 mipa page lies a large piece of forest, and it alone brings ~96 thousand pairs of full fir trees.

What is known about the cause of the jump:
- Markup depends on the phase of jitter: the proportion of frames with 145 thousand phases — 0,34–0,62.
- Markup depends on time: large and small demand are held in series on 2,5 and 3 frames. Apparently, the wind crowns - it's not checked out.
- The markup does not depend on the selection: `vsm_mark_pages` and fog marking (`vsm_fog_shadow.comp`, `PAGES`) shadows are not read, layout is also.
- The difference between the "after drawn/after discarded basket" (0,32 and 0,54) is held on 26 frames and is explained by the fact that large demand itself throws the basket away.

The clip doesn't show any blinking because the shot takes odd phases, where the basket is almost always thrown away. In a game where all phases are drawn, the shadows of `m6r0` pages with 30 m in full forest will switch.

On real content (Fruit with levels) this is not: on `near-30` there is no overflow, from the inside the slice is on `m7r0` after the scene has loaded.

The presenter accepted the third version (2026-11-19): no loops through the layout, on all three sets of 0 flashing blocks. Noise markup of coarse pages recorded by debt [#1592](https://github.com/kaifaty/GothicAI/issues/1592). He is the one who has his own shadows (#1556) or the basket demand at maximum per jitter cycle.

### Price of the third version

One Quiet `shadow_flicker_price.sh`: `perf-trees.bench`, Five Species, 2560×1440, `JIVAT_GPU_PASSES=1`, One Run. Compare the branch merged with `main` (`4b7c7e839`), and the `main` (`426eec6c3`).  1 024 Eats with Levels and Controls Without Oils. Time in MS, " VSM passes" - the sum of `VSM-pages`, `VSM-pages-alloc`, `VSM-pages-epipolar`, `VSM-epipolar-fog`, `VSM-visibility`, and `VSM-rendering`;  +0,3 ms threshold in any form.

| Type | Eating with levels: frame GPU, main → branch | Passages VSM | among `VSM-rendering` | `VSM-visibility` | Control: passages VSM |
|---|---|---|---|---|---|
| inside (view-1) | 21,27 → 21,46 | 5,98 → 6,15 (+0,17) | 5,58 → 5,63 | 0,21 → 0,33 | 0,66 → 0,69 (+0,03) |
| 30 m (view-2) | 16,08 → 15,96 | 5,99 → 6,33 (**+0,34**) | 5,51 → 5,84 | 0,30 → 0,31 | 0,75 → 0,78 (+0,03) |
| 100 m (view-3) | 13,42 → 13,70 | 4,23 → 4,84 (**+0,60**) | 3,79 → 4,35 | 0,27 → 0,32 | 0,82 → 0,85 (+0,04) |
| 300 m (view-4) | 9,34 → 9,51 | 3,01 → 3,30 (+0,29) | 2,50 → 2,77 | 0,31 → 0,34 | 1,03 → 1,11 (+0,08) |
| passageway (view-5) | 23,93 → 24,54 | 5,99 → 6,52 (**+0,54**) | 5,49 → 5,97 | 0,27 → 0,33 | 0,89 → 0,91 (+0,02) |

**In the forest with levels, the threshold does not hold:**  30 m, 100 m and VSM aisle are more expensive at 0,34–0,60 ms, almost all — `VSM-rendering`. The difference in control is no more than 0,08 ms. `VSM-visibility` everywhere more expensive on 0,01–0,12 ms: records have become more.

Why is it more expensive, not cleared. On the test bench of the 1920×1080 clip, the branch drew fewer pairs on 30 m than the previous layout: 314–366 thousand vs. 375–413 thousand. There's no pair in the price report. Probably, the thing is in the records without 4×4 squares: there are more of them, they are smaller, the meshlet often gets into several records. Each option is shot with one run; in the second round, two runs of one branch diverged on the 0,7 ms of the frame and on the 0,3 ms `VSM-rendering`.

**Price accepted by leading 2026-11-19 without second run.**  +0,54 and +0,60 ms are higher than the known `VSM-rendering` (0,3 ms) +0,17…0,34 is within it, so a second run of the solution would not change the way it is; the project budget (2026-11-18) rule does not remove it. For this price, the shadows over the forest do not blink on any set, and there is no loop between the layout and selection on the device. Remove her level spruce for shadows ([debt #1556](https://github.com/kaifaty/GothicAI/issues/1556)): pairs of rough pages will be an order of magnitude less. Total measurement of the price of the batch of measures - after the merger, together with it.

### View and price in full forest

 1 024 has about 313 thousand full firs before editing, and the pairs of 5 mipas lie in long stripes up to the ring 9. The bands went entirely to `m5r9` along with their ring pages 5–6. This is an underdrawing, not a rule: the 5–6 ring pages were in order before the cut.

After editing, these pages are drawn. The pair on `near-30` is twice as much (476 thousand vs. 234 thousand), and the cut is on the ring 7. The shadow of the shed in the 7 ring is now cast away forever, without blinking. Block by shed - 74 vs. benchmark 54.

Against the clip without limit (`r4-f1024-full`), the median of 60 frames:

| | On the frame | pixels further 6 | Valley frame and farms |
|---|---:|---:|---:|
| second-round | +0,41 | 1,6 % | +1,01 |
| first-hand | +0,39 | 1,6 % | +1,01 |

The rest of the finished pages in the frame are almost invisible: the 5–8 mips mark mainly fog.

Price not withdrawn. In a full forest with `near-30`, there are twice as many pairs, so `VSM-rendering` there is probably more expensive. In a forest with `near-30` levels, the limit is not overflowing, and editing doesn’t change anything. On `inside`, the first version draws as many pairs as before editing: 380–431 thousand vs. 380–432 thousand.

### Demand by class

Runs of the first version; without overflowing the layout does not touch the layout. Demand and drawing - thousands of pairs per frame, classes - median, in brackets discarded.

| Set, view | Demand | Drawn by | Lamps | Mips 0–4 | Mik 5 | Mik 6 | Mik 7 | Mik 8 |
|---|---|---|---:|---:|---:|---:|---:|---:|
| 1 024 full, `near-30` | 1 559–1 778, beyond | 460–511 | 25 | 39 | 451 (−38) | 516 (−516) | 301 (−301) | 252 (−252) |
| 1 024 full, `inside` | 1 106–1 202, beyond | 380–431 | — | 210 | 52 | 144 | 325 (−325) | 412 (−412) |
| 256 full, `near-30` | 765–792, beyond | 474–498 | 26 | 22 | 219 | 221 | 173 (−173) | 119 (−119) |
| 256 full, `inside` | 689–745, beyond | 380–423 | — | 207 | 52 | 144 | 200 (−200) | 116 (−116) |
| 256 leveled, `near-30` | 217–226 | everything | 15 | 10 | 58 | 57 | 46 | 37 |
| 256 leveled, `inside` | 473–500 | everything | — | 172 | 45 | 92 | 107 | 71 |
| 1 024 leveled, `near-30` | 375–413 | everything | 14 | 18 | 111 | 105 | 73 | 63 |
| 1 024 leveled, `inside` | 589–629, beyond | 445–475 | — | 173 | 45 | 92 | 151 | 143 (−143) |

**Real content** — eat with engine detail levels (`fir_set.py forest … --levels`, 1/2, 1/4, 1/8, 1/32 under 400, 200, 100, 50 pixels):
- the `near-30` limit is not exceeded 256 fir is asked for 217–226 thousand, 1 024 — 375–413 thousand of the 524 288;
- from the inside of the forest 256 firs are laid side by side (up to 500 thousand.);
- 1 024 the inside of the line exceeds the limit by 65–105 thousand, and the entire 8 mipe is discarded.

Remain - for its level for shadows by page resolution, [debt #1556](https://github.com/kaifaty/GothicAI/issues/1556).

### Location

Out git, `~/.local/share/gothic-ai/remaster/trees-fir/shadow-flicker/round-3/`:
- `runs/c1-f1024-frames` — playback with a magazine, `runs/c2-f1024-nolog` - same engine without a magazine;
- `runs/d1-f1024`, `d2-f256`, `d3-f256-levels`, `d4-f1024-levels` — first version of the edit, with a journal, blocks maps `blocks.png` and `blocks.json`;
- `runs/e1-f1024`, `e2-f1024-levels` — the second version, too;
- `runs/f1-f1024`, `f2-f1024-levels`, `f3-f0` — third version, as well;
- `price/run` — third version price application: `levels/{fix,main}`, `control/{fix,main}`, reports `perf_report.py`;
- `sets/tree-cost-256-levels`, `sets/tree-cost-1024-levels` — sets with levels: the places of the fir are the same as the full sets, the base `95b3827d…`;
- `ref-c1-d1-valley.png` — valley and Farm: No Limits, Update, First Version.

```bash
U="uv run --no-project --with numpy --with pillow --with scipy python"
T=~/.local/share/gothic-ai/remaster/trees-fir/fir-probe-4/materials/trees_fir
$U scripts/content/fir_set.py forest shadow-flicker/round-3/sets/tree-cost-1024-levels --textures $T --from working-34 \
  --count 1024 --levels --base ~/.cache/gothic-ai/base/95b3827d5c2d6e588b2398018d7a749cfd242df8eebf76a2c8c455f9113c03d2
JIVAT_CONTENT=<набор> JIVAT_VSM_STATS=frames TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen \
  scripts/bench.sh tree-shadow-flicker <папка>
uv run --no-project --with numpy python reports/engine/2026-11-16-modern-trees/shadow_flicker.py --blocks <папка>/near-30.mp4
```
