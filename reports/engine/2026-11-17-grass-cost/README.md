# Price of the meadow: measurement along the aisles, research and the first measure

The reason is the debt of [#1480](https://github.com/kaifaty/GothicAI/issues/1480): after the merger of the road with `main`, the meadow with a trace came out more expensive than the 1,5 ms fence, and the reason was named for one pair of runs. Here is a measurement of the reasons, a study of ways to reduce the cost of grass and the first measure from his list.

## Summary

- **After all measures, the meadows laid in 1,5 ms on all five species in both pairs.** On `working-34`, the meadow adds +0,706…1,383 ms graphics card. Maximum turned out standing on a track, the reserve to the fence 0,117 ms. [Total measurement](#step-5-total-measurement).
- **In the initial measurement on `working-29`, the meadow cost +1,5…1,8 ms.** The main part was given blades of grass, +0,76…0,97 ms in `GBuffer`. The layers of the earth gave +0,24…0,45 ms, the sunbeam of grass +0,12…0,33 ms  +0,03 ms where it is scarce, and +0,4…0,5 ms standing on a track.
- **After the measure 1, the track material is 0,15 ms in the form of 5 and 0,04 ms in the form of 1.** Breakdown found no parts with price from 0,05 ms. In the step 3 remained the breakdown tool. [Breakdown and final measurement](#step-3-track)
- **Short shading of probes has nothing to do with it:** on the grass it costs about +0,06 ms.  [roadmark](../2026-11-15-meadow-road/README.md#cost) 's argument is wrong: its switch extinguishes the `SSAO` and `SSAO-blur` passes entirely.
- **First action done:** grass-painted. `GBuffer` became cheaper on 0,24…0,34 ms on the near-range and on 0,08 ms from afar; the two of them are no more different than the two of them.
- **The price of grass is their pitch, not a shader:** 0,50–0,65 ms stands the passage of vertices and triangles along the pipeline.
- **To the squares of 2 m on standing views, 46–58 % of the grasses served did not reach the screen.** According to the assessment of the subcell 2 m removed a third of the grasses and 33–41 % of triangles with a tenfold increase in the number of drawings.
- **Second measure done:** cell is drawn in squares of 2 m. Feeds 28–33 % less grass grass and 27–35 % less triangles, `Grass` passage cheaper on 0,13–0,25 ms; the same blades of grass reach the screen, the frames coincide within the noise.
- **Order of drawing, mask and boundaries of links** single-track. Their contribution to the passages and the spread of repetitions are given in [total](#step-5-total-measurement).

## Measurement

Ryzen, RTX 3080, 2560×1440, default tracing, `main` on `a8c1fe891`, content `working-29`. `scripts/perf.sh meadow`  `JIVAT_GPU_PASSES=1`: on Vulkan, the pass tags get their time stamps, the result is `gpu_passes` in `report.json` ([how it's arranged](../../../docs/performance.md)). The runs were interspersed;  Ryzen 's line was empty at the beginning.

| Variant | Variables | Runs |
|---|---|---|
| A - like a game | — | 2 |
| B — probe-free | `JIVAT_GI_CONTACT_AO=0` | 2 |
| C — grassless | `JIVAT_GRASS=0` | 2 |
| D — grassless | `JIVAT_GRASS_CONTACT=0` | 1 |
| E, F — A and C without pass markings | without `JIVAT_GPU_PASSES` | by 1 |
| G — grassland | `JIVAT_GRASS=ground` | 1 (second-timeout) |
| H — post- 1 | — | 2 (time-out) |

Types of `perf-meadow.bench`: 1 is the thickest, 2 — `stone`, 3 — `far`, 4 – pass, 5 – standing on track.

### All the meadow and parts, MS video card

| Type | Meadow, A − C | `GBuffer`, A − C | it's a grassy blade, A − G | layered, G − C | Sunbeam, A − D | Road, view − `noroad` |
|---|---|---|---|---|---|---|
| 1 | +1,54 | +1,14 | +0,90 | +0,24 | +0,26 | +0,03 |
| 2 | +1,67 | +1,18 | +0,91 | +0,27 | +0,29 | — |
| 3 | +1,51 | +1,23 | +0,97 | +0,27 | +0,12 | +0,04 |
| 4 | +1,65 | +1,19 | +0,79 | +0,40 | +0,33 | — |
| 5 | +1,77 | +1,21 | +0,76 | +0,45 | +0,29 | +0,38…0,50 |

Triangles in the frame: 2,5–3,5 million with grass vs. 0,63–1,04 million without it; drawing 152 against 73.

Other passes on the types 2, 4 and 5: `DirectSunLight-VSM` +0,11…0,15, `AmbientLight` +0,09…0,10, other less than 0,1 ms.

### What is worth believing

- **Noise between runs - 0,3–0,5 ms in total time of the video card:** the second run A is more expensive than the first in all five types.  `GBuffer` string is more stable: its spread 0,06–0,17 ms.
- **Passage tags shift total time** by a magnitude from −0,17 to +0,39 ms. Without the meadow marks, +1,85…2,11 ms (E − F, one pair is released).
- **Sunbeam and grass/earth breakdown - one run each.** The proportion of blades in `GBuffer` and the excess of the fence are visible on all runs.
- **Shading of probes.** `JIVAT_GI_CONTACT_AO=0` nullifies the `SSAO` (0,09–0,12 ms) and `SSAO-blur` (0,15–0,20 ms) strings, which are available without grass. On grass, these passages are more expensive at 0,02–0,07 ms.

## Study

What Others Do and What Our Code Can Do: [report](research.md) and Its Raw Notes [`research/`](research/): [geometry and levels of detail](research/geometry_lod_density.md), [video-card](research/gpu_pipeline_cost.md), [earth](research/lighting_and_ground.md), [code-breaking](research/engine_audit.md).

Mainstream:

- Grass we have already economical: 9, 7, 5 and 3 tops in distance, thinning with the expansion of the remaining, the grass does not go into the shadow maps and the scene of rays. Cutting geometry is the most risky way for the species.
- Reserve - in the work that is done in vain: the ground under the blades of grass, calculations of the blade of grass at each top, blades of grass out of sight, sunlight on the pixels without grass nearby, rut noises at any distance.
- Other people's numbers are weak: most of the slides of the reports have not opened, each number in the report indicates the degree of trust.

Report written before breaking down `GBuffer`. It shifts the order of his list: blades of grass give three times as many layers of earth, so the 4 and 5 measures (top shader and cut-off) weigh more than it says.

## Measure 1: Grass before the ground

`WorldView::drawGBuffer` he drew first all the objects of the world with the earth, then the grass. A pixel of earth, which was then covered by a blade of grass, managed to pay for the entire shader layers or ruts. Now the grass is the first, and such pixels throws the depth check to the shader: the version of the shader of the earth does not discard the pixels (`ATEST` in the landscape does not have a shadower). The grass received its `Grass` mark - in `gpu_passes` it has a separate string.

`GBuffer` before `GBuffer` + `Grass` after, ms (runs A and H):

| Type | Do | After | Difference | " post-line `Grass` |
|---|---|---|---|---|
| 1 | 1,47; 1,52 | 1,25; 1,27 | −0,24 | 0,81; 0,84 |
| 2 | 1,63; 1,75 | 1,30; 1,40 | −0,34 | 0,74; 0,77 |
| 3 | 1,86; 1,98 | 1,82; 1,87 | −0,08 | 0,76; 0,77 |
| 4 | 1,63; 1,80 | 1,39; 1,43 | −0,30 | 0,61; 0,62 |
| 5 | 1,69; 1,79 | 1,48; 1,49 | −0,25 | 0,60; 0,60 |

The total time of the graphics card is lower at 0,12–0,42 ms, but this difference is within the noise of the total time.

**Type.** The frames of the test bench `meadow-dense`, `stone`, `far` before and after compared by pixels. Wind and time smoothing make two runs of the same code different: the average difference 0,82–1,45 from 255, pixels with a difference greater than the average 8 — 1,2–6,7 %. Difference "up to | after"  0,73–1,43 and 0,9–6,5 %, i.e. the same.

**Not done.** A still couple of frames in lockstep was not filmed. On Metal measure was not measured: tiled render Apple hidden surfaces of opaque geometry removes itself, win there is not worth waiting. The fence after the measure again with the pair A − C is not removed: according to the difference in the line `GBuffer`, the meadow should cost about 1,2–1,5 ms.

## What is the price of grass

After the measure of 1, grass grass has its own line `Grass`. The `perf-grass.bench` (`scripts/perf.sh grass`) scenario on four standing views shoots it three times in one run: how is it; with `grass parts 32768` - grasses pass the entire apex stage and go beyond the right plane of cut-off, there is no rasterization;  `grass parts 128` – blades of grass are discarded in the first lines of the top (shader reading the record, root, distance). Two runs, Ms:

| Type | `Grass` how | top-stage rasterless | thrown away | rasterization | top-shader |
|---|---|---|---|---|---|
| 1, thickest | 0,82; 0,86 | 0,55; 0,56 | 0,55; 0,56 | +0,27; +0,30 | 0,00; 0,00 |
| 2, `stone` | 0,72; 0,75 | 0,50; 0,51 | 0,50; 0,50 | +0,22; +0,24 | 0,00; 0,00 |
| 3, `far` | 0,75; 0,80 | 0,65; 0,66 | 0,64; 0,65 | +0,11; +0,15 | 0,00; 0,00 |
| 4, ruttingly | 0,75; 0,78 | 0,55; 0,56 | 0,55; 0,55 | +0,20; +0,22 | +0,01; +0,01 |

 0,49–0,54 Million Grass and 2,0–2,3 Million Triangles (`grass stats`).

What does this mean:

- **Wind, tilt, texture samples and a second calculation for motion vectors are worth nothing measurable.** The measure of 4 list (calculate the total for a blade of grass once, take out in compute) will not give returns.  [code-breaking](research/engine_audit.md) ’s conclusion about the price of the top shader was not confirmed.
- **0,50–0,65 ms - the price of the grass grass itself:** their tops and triangles pass the pipeline, even if the shader casts a blade of grass in the first lines. That's 70–85 percent of the line `Grass`.
- **Rasterization and pixels of grass grasses - 0,11–0,30 ms.**
- **Lever is left alone: serve less grass and triangles.** The 8 m cell is drawn whole if its box is visible, and the number of blades of grass is taken at the near point of the cell: grasses outside the pyramid of view and those that have already gone to the ground in their distance are served in vain. How many — [below](#how-many-blades-of-grass-are-wasted).

## How many blades of grass are wasted

With `JIVAT_GRASS_WASTE=1`, the field holds blades of grass in the processor memory and once in 30 frames bypasses all submitted (`grasswaste.h`). About each it decides the same as the top shader: whether it went to the ground in its rank and distance and whether it is completely outside the pyramid of view. At the same time, he calculates how many blades of grass would be fed by cells cut into squares of 4, 2 and 1 m, according to the same rules that a 8 m cell now has: checking the box of square, ranks and the number of links at its near point. Numbers Writes `grass stats` in the Field `waste`. One run of `scripts/perf.sh grass`, `main` on `7b6ae442e`:

| Type | Grass grass served | Painting | Gone to the ground | Outside the view | It's coming to the screen |
|---|---|---|---|---|---|
| 1, thickest | 537 thousand. | 93 | 23 % | 27 % | 50 % |
| 2, `stone` | 487 thousand. | 79 | 25 % | 26 % | 49 % |
| 3, `far` | 621 thousand. | 97 | 39 % | 20 % | 42 % |
| 4, ruttingly | 526 thousand. | 90 | 22 % | 28 % | 50 % |

The triangles share the same: the screen comes 41–49 %.

What would be the squares, in proportion to the current:

| Type | 4 m: blades of grass / triangles / drawings | 2 m | 1 m |
|---|---|---|---|
| 1 | 77 % / 70 % / 281 | 67 % / 59 % / 872 | 63 % / 54 % / 3002 |
| 2 | 82 % / 80 % / 245 | 71 % / 67 % / 776 | 66 % / 61 % / 2673 |
| 3 | 80 % / 77 % / 301 | 72 % / 67 % / 998 | 68 % / 62 % / 3496 |
| 4 | 79 % / 73 % / 281 | 69 % / 60 % / 894 | 64 % / 55 % / 3049 |

What does this mean:

- **It's not good to serve half.** But the squares do not take everything: and at 1 m, 63–68 % is supplied at 42–50 % of the desired. Remainder – Rank rule margin (1,12 multiplier, near point minus meter) and box fields when checking the review.
- ** 2 m squares - reasonable limit:** minus 33–41 % of triangles. If the feed price is behind the number of triangles, it is about 0,17–0,25 ms 0,50–0,65.  1 m squares add more 5 points and triple renderings.
- **The drawing will become 800–1000 instead 80–100.** Their price on the processor was not measured; when working, they should be reduced to indirect rendering by one call to the cage.
- **Evaluation of winnings - calculation, not freezing:** the connection of the supply price with the number of triangles is accepted linear, run one.

The counter on the frame without a variable does not affect. With it, bypassing all blades of grass, each frame dropped the game to a frame per second, so the count goes once in 30 frames.

## Measure 2: squares 2 m

The herbs of the cell now lie in the buffer in squares 2 m, inside the square - in rank (`grassplace.cpp`; cell root is related to the near square). When drawing, each square is checked for review with its box and takes the beginning of its list at its near point. The number of blade blade links remained in the cell: squared it would give another 7–10 % of triangles, but this changes the appearance of blades of grass in the distant squares of the near cell.

**Drawings.** The first option drew each square with its challenge: 780–1000 renders instead of 80–100 and +0,12…0,17 ms of work of the processor in `GrassField::draw` - almost all the winnings of the graphics card, and the frame in the test environment rests on the processor. In the final version, the squares of one earth and one type of grass are one challenge: its copies are blades of grass of visible squares in a row a the frame table (up to 16 of call segments, buffer `Spans`) tells the top shader what a blade of grass is in the cell buffer; shader finds a segment in four comparisons. Draw again 76–93.

Ryzen, 2560×1440, `scripts/perf.sh grass`, run interspersed with `JIVAT_GRASS_SQUARES=0` (former path: one batch per cell):

| Type | The grass was served, thousands: it was | Triangles, thousands. | `Grass`, ms: was (6 runs) | became | `draw` on the processor, MS: it was |
|---|---|---|---|---|---|
| 1, thickest | 537 → 359 | 2276 → 1485 | 0,81–0,94 | 0,62 | 0,11 → 0,18 |
| 2, `stone` | 487 → 348 | 2036 → 1467 | 0,73–0,76 | 0,62 | 0,10 → 0,17 |
| 3, `far` | 621 → 448 | 2491 → 1827 | 0,75–0,88 | 0,56 | 0,12 → 0,21 |
| 4, ruttingly | 526 → 362 | 2212 → 1470 | 0,75–0,78 | 0,60 | 0,11 → 0,19 |

- **"Became" with a table - one run:** two more timeouts disrupted games on a busy test bench (also one run without squares was disrupted). The variant with separate calls feeds the same blades of grass, and its two runs gave the same 0,56–0,61 ms.
- **The median frame didn't move:** 7,8–8,3 ms squared against 7,4–8,4 without; frame of the test bench rests on the processor, so the winning video card is not visible in it.
- **From the present, it's useless 25–43 %** (50–58 %): 11–28 % went into the ground at its distance, 14–18 % out of sight.

**Type.** Counter: The number of blades of grass reaching the screen and their triangles coincides with the previous path up to units out of 240–270 thousand – as between two runs of the same path.  `meadow-1`, `far`, `game-verge-across`, `stone` in calm the average "difference of | squares without" 0,63–1,25 from 255, square-to-square — 0,73–0,96;  `game-verge-across` is the difference above the noise, and it lies on the foliage of the tree and on the hero, not on the grass.

**Checks.** `gothic-grass-test`  Ryzen: parties squared, root squared, ranks within the party, no squares - same cell in one party.

**Metal.** Verified after merging to Mac (`main` to `5dea5dd0b`, `working-29`):  `meadow-1`, `far`, `game-verge-across`, `stone` – grass in place, without holes and other people’s grasses; 288 thousands of blades of grass in 66 drawings. Time on Metal was unmeasured.

## Step 2 Plan: Mask of the Sun's Beam

### How many rays are going through an empty rectangle

Ryzen, RTX 3080, 2560×1440, content `working-34`. In `JIVAT_GRASS_CONTACT_STUDY=count`, the solar passage marks the illuminated pixels in red, after the entry conditions of the cycle in green, with an empty rectangle in blue. The rectangle from `px0` to `px1` is extended by one pixel and trimmed with a screen. For each of its Texel, the same `isGBufGrass` is tested as inside the beam.

In one launch, nine frames were shot. Five species `perf-meadow.bench` removed in the normal course of time, the passage - at the sixth second after the beginning of movement. Four species `grass-frames.bench` shot by the original script commands.  RGB score goes to tonmapping and smoothing. Passage time is assigned to step 5 [plan](../../../docs/grass-plan.md).

| Script and view | Lighted | Enter the cycle, the proportion of lighted | Empty rectangle, fraction of incoming |
|---|---:|---:|---:|
| `perf-meadow`, thick | 1 858 487 | 1 456 699 (78,3809 %) | 36 550 (2,5091 %) |
| `perf-meadow`, stone | 2 506 081 | 1 716 205 (68,4816 %) | 7 735 (0,4507 %) |
| `perf-meadow`, far away | 2 620 618 | 337 907 (12,8942 %) | 283 915 (84,0216 %) |
| `perf-meadow`, passageway | 1 466 279 | 825 377 (56,2906 %) | 209 045 (25,3272 %) |
| `perf-meadow`, ruttingly | 2 322 824 | 1 682 175 (72,4194 %) | 350 967 (20,8639 %) |
| `grass-frames`, `meadow-1` | 1 971 049 | 1 474 429 (74,8043 %) | 436 498 (29,6045 %) |
| `grass-frames`, `far` | 2 624 088 | 338 800 (12,9112 %) | 285 610 (84,3005 %) |
| `grass-frames`, `game-verge-across` | 1 756 080 | 1 184 147 (67,4313 %) | 280 185 (23,6613 %) |
| `grass-frames`, `stone` | 2 505 931 | 1 718 623 (68,5822 %) | 6 560 (0,3817 %) |

Three of the five `perf-meadow` species have passed the threshold 20 %. All nine frames of 0 pixels outside of classes. The script has come to pass `done`. Wrap returned 1 after saving frames, as `cadence normal` was waiting for a time report. For comparison, the same command is taken via the supported `on:` prefix, where no time report is requested.

### Mask and full beam control

After a G buffer, the compute pass collects one word per 64×64 pixel. Its 16 bit is marked by 16×16 cells that have at least one texel with a `isGBufGrass`. Before the cycle, the beam checks the bits of all cells crossing the extended rectangle. A skip is possible if all the necessary bits are zero. A full cycle is used when there is grass in these cells, going beyond four words, the risk of rounding behind the screen and insufficient projection accuracy.

The mask is on by default where the beam is on. `JIVAT_GRASS_CONTACT_MASK=0` turn it off. In `JIVAT_GRASS_CONTACT_STUDY=compare` mode, the mask solution is calculated on the same pixel and the full beam is executed. Blue marks safe pass, purple - pass with hit of full beam.

| Script and view | Entering the full beam cycle | Safe passes | Disparities |
|---|---:|---:|---:|
| `perf-meadow`, thick | 1 457 950 | 24 987 | 0 |
| `perf-meadow`, stone | 1 717 182 | 1 670 | 0 |
| `perf-meadow`, far away | 337 879 | 258 506 | 0 |
| `perf-meadow`, passageway | 827 353 | 196 524 | 0 |
| `perf-meadow`, ruttingly | 1 681 883 | 268 750 | 0 |
| `grass-frames`, `meadow-1` | 1 475 122 | 411 734 | 0 |
| `grass-frames`, `far` | 338 987 | 261 520 | 0 |
| `grass-frames`, `game-verge-across` | 1 185 035 | 83 121 | 0 |
| `grass-frames`, `stone` | 1 717 132 | 901 | 0 |
| **Totally** | **10 738 523** | **1 507 713** | **0** |

### Reception of personnel

Four launches of the original `grass-frames.bench` on Ryzen in order `маска-1`, `без-1`, `маска-2`, `без-2`. Logs confirmed the switch 1, 0, 1, 0. From 16 saved frames counted all six pairs on each view. In each cell, the average absolute difference between RGB channels and 255 channels and the proportion of pixels with at least one channel differing by more than one channel 8.

| Type | Mask -1 /mask-2 | Without -1 /No-2 | Mask -1 /without-1 | Mask -1 /without-2 | Mask -2 /without-1 | Mask -2 /without-2 |
|---|---:|---:|---:|---:|---:|---:|
| `meadow-1` | 1,008909 / 2,777968 % | 1,038933 / 2,292914 % | 1,092842 / 3,397624 % | 1,483706 / 5,233995 % | 0,798150 / 1,552219 % | 1,336043 / 4,032444 % |
| `far` | 0,968085 / 1,851997 % | 0,971672 / 1,625841 % | 0,877386 / 1,463270 % | 0,847846 / 1,335693 % | 0,755911 / 0,949382 % | 0,773335 / 1,094944 % |
| `game-verge-across` | 1,523229 / 6,249783 % | 1,617334 / 6,720350 % | 1,874458 / 7,996908 % | 1,478474 / 5,883382 % | 1,471532 / 5,723253 % | 0,622703 / 2,217584 % |
| `stone` | 1,354469 / 5,273926 % | 1,158289 / 4,342882 % | 1,147536 / 4,151015 % | 1,199563 / 4,505263 % | 0,958209 / 3,459798 % | 1,087548 / 3,841743 % |

**The host received the footage.** The initial estimate of noise for one pair with a mask was underestimated. For four types, the average difference between pairs of one variant is 0,97–1,62 from 255, and pairs with different variants — 0,62–1,87. Ranges overlap, there is no steady one-way shift. On `game-verge-across` "pair-2 without-2"gives 0,62below both pairs of the same variant in this form. The decisive confirmation was given by the comparison mode on one G buffer.  10 738 523 entries to the mask cycle missed 1 507 713 rays without a single discrepancy. Saved personnel used.

Local PNG and counting commands are in `.bench/grass-sun-mask/`. Counting and comparison frames in `count/` and `compare/`, four acceptance series in `mask-1/`, `off-1/`, `mask-2/` and `off-2/`.

**Metal.** The presenter checked the mask after the merger on Mac (`main` on `bf6486ef6`, content `working-34`, `grass-frames.bench`, `JIVAT_GRASS_CONTACT_STUDY=compare`). On Metal, the grass beam is turned off by default (`[INTERNAL] grassContact=0`), so in a normal game the mask does not work there. With `JIVAT_GRASS_CONTACT=1` on the types `far`, `game-verge-across`, `meadow-1` and `stone` entered the 66 421, 147 960, 179 324 and 218 653 pixels, respectively. The mask missed 51 158, 22 752, 46 397 and 11 pixels, discrepancies 0. Time on Metal was not measured.

## Next steps

 [report-list](research.md#ranked-list-of-measures-for-our-meadow), adjusted for both measurements:

1. Serve less grass — [done](#measure-2-squares-2-m).
2. Fewer triangles per blade of grass: the number of links (were 10, 25 and 45 m; from the step 4 plan - 8, 12 and 24 m). It changes the look, so only a couple of frames.
3. The sun is only where there is a blade of grass nearby (measure 2) — [mask and acceptance results](#step-2-plan-mask-of-the-suns-beam).
4. Rout: [price-cutting](#step-3-track) (step 3).

Measure 4 list (top shader) removed by measurement. The 2–4 steps are being taken in [grass-plane](../../../docs/grass-plan.md).

## Step 3: track

After the measure 1, the material tracks on the difference of the full path and `-noroad` stands **0,15 ms in the form of 5 and 0,04 ms 1**. Previous 0,4…0,5 ms on the form 5 measured to measure 1, when the earth was drawn before grass grass. By breakdown, none of the pieces showed a price from 0,05 ms. There's nothing to cheapen in a rut.

Ryzen, RTX 3080, 2560×1440, `working-34`, `JIVAT_GPU_PASSES=1`.  `scripts/perf.sh grass-track` breakup shot at `473274c04`, after 1 measure and before exact omissions. By 8 s per sample, 22 sample, 22 064 measured frame. Source — `.bench/perf-20261118T182001Z-63229/report.json`, `places.grass-track.views.<вид>.gpu_passes.GBuffer.mean_ms`.

### Breakdown to edits

On the form of 5, standing on a track, `GBuffer` occupied 0,784 ms, without its material - 0,629 ms.  1 — 0,465 and 0,426 ms. In the table, from the time of the full view, the time with one part off is subtracted. Module of difference less than 0,05 ms is counted for zero. The minus means that the option turned off is more expensive.

| What's off | `grass parts` | View 5, ms | View 1, ms |
|---|---:|---:|---:|
| Wandering tape | 65536 | 0 | 0 |
| Rut extinction | 131072 | 0 | 0 |
| The Torn Land | 262144 | 0 | 0 |
| ORM crusts and loose-land | 524288 | 0 | 0 |
| Color of crust and loose earth | 1048576 | −0,057 | 0 |
| Spots | 2097152 | 0 | 0 |
| Tone | 4194304 | 0 | 0 |
| Normal ribbon | 8388608 | −0,065 | 0 |
| The fine normal layer | 16777216 | −0,061 | 0 |
| Sum of differences | | −0,183 | 0 |
| All the rut material | 16384 | +0,156 | +0,039 |

None of the parts measured the price from 0,05 ms. Three negative differences are comparable to the previous `GBuffer` 0,06–0,17 ms. Outages change coverage and layer selection, so their contributions may overlap. The price of all materials is taken from the sample `-noroad`.

Part masks go through bits 16–24 existing `viewFlags` (`sceneglobals.cpp`, `scene.glsl`)The old masks of grass still go through `grassRing.w`. `perf.sh`  22 tests the sample length from 7,5 to each. `perf_report.py` this scenario is expected to include 1 and 5.

### Final measurement

One successful run of `scripts/perf.sh grass-track` on Ryzen, RTX 3080, 2560×1440, tracing enabled, `working-34`, `JIVAT_GPU_PASSES=1`, assembly `19def97fe`. Six samples on 8 c, 5 943 frame with mark `GBuffer`. Data in `.bench/perf-20261118T201407Z-19403/report.json`. Window launch ended with 1 code on 300 timeout from before the first sample. The state log at 282 second showed a 274 frame. Measurement was repeated on the same assembly with `TEMPEST_OFFSCREEN=1`, in the mode provided for [this window failure](../../../docs/map/tests.md). All six samples were recorded.

| Type | Sample of exact passes, ms | Full way, ms | Without track material, MS | Winning accurate passes, MS |
|---|---:|---:|---:|---:|
| 5, ruttingly | 0,771621 | 0,774465 | 0,622873 | 0,002844 |
| 1, thick-meadow | 0,427142 | 0,431096 | 0,392775 | 0,003954 |

We tried to skip work at zero coverage and reduce noise and ORM samples with a known zero contribution. On the form of 5, the gain was 0,003 ms (0,772 vs. 0,774 ms), within the noise range. Passes removed at the end of the review: branches complicated the shader, and tests did not catch the breakdown of their thresholds. The game has the original path of the material, nine masks are available in the test environment.

## Step 5: Total measurement

19 november 2026. Seven consecutive `scripts/perf.sh meadow` window runs on Ryzen (RTX 3080, Vulkan traced, actual frame size 2560×1440). All runs use pure `main` on `2ff325db3`, one build, `working-34` content and `JIVAT_GPU_PASSES=1`. There was no timeout. A₁, C₂, runaway mask and run the previous lines of the links started with an empty pipeline cache Vulkan. The first sample of each run began after the regular 20 with a waiting on the form.

First march A₁ C₁, A₂ and C₂, later run-off `JIVAT_GRASS_ORDER=0`, `JIVAT_GRASS_CONTACT_MASK=0` and `JIVAT_GRASS_LINKS=1000,2500,4500`. A - default settings, C — `JIVAT_GRASS=0`. The calculation includes five main types, 39 362 frames with measured time of the graphics card.

### Price of a meadow, MS

Total time is taken from `places.meadow.views.<вид>.gpu.mean_ms` to `report.json`, pass times from `gpu_passes.<проход>.mean_ms` of the same kind. In the columns of passages given A₁ − C₁, A₂ − C₂ and average.  `Grass` pass is missing in C and is considered zero. The last column shows the spread of repetitions by total time.

| Type | A₁ − C₁ | A₂ − C₂ | Average | ≤ 1,5 paired | `GBuffer` | `Grass` | `DirectSunLight-VSM` | A₂ − A₁ / C₂ − C₁ |
|---|---:|---:|---:|:---:|---:|---:|---:|---:|
| 1, thick | +0,847 | +0,706 | +0,776 | yes | +0,047 / +0,031 / +0,039 | +0,555 / +0,560 / +0,557 | +0,124 / +0,108 / +0,116 | +0,036 / +0,177 |
| 2, stone | +0,740 | +0,933 | +0,837 | yes | −0,003 / +0,025 / +0,011 | +0,546 / +0,566 / +0,556 | +0,126 / +0,150 / +0,138 | +0,250 / +0,057 |
| 3, far away | +0,997 | +0,967 | +0,982 | yes | +0,351 / +0,340 / +0,346 | +0,487 / +0,495 / +0,491 | +0,038 / +0,032 / +0,035 | +0,060 / +0,090 |
| 4, passageway | +0,969 | +1,126 | +1,047 | yes | +0,312 / +0,304 / +0,308 | +0,414 / +0,424 / +0,419 | +0,097 / +0,112 / +0,105 | +0,189 / +0,032 |
| 5, ruttingly | +1,166 | +1,383 | +1,275 | yes | +0,398 / +0,388 / +0,393 | +0,381 / +0,386 / +0,384 | +0,126 / +0,135 / +0,131 | +0,237 / +0,020 |

In all 10 comparisons, the meadows fit into 1,5 ms. The maximum on the form of 5 in the second pair was +1,383 ms with a reserve of 0,117 ms to the fence. [#1480](https://github.com/kaifaty/GothicAI/issues/1480).

### Contributions of individual measures, MS

Each measurement cell shows the time with the measure turned off minus the average of two A. The first number is the total time of the video card, the second is the time of the specified passage. A positive difference means that the shutdown has increased the time. For noise for each type and indicator we take the larger module A₂ − A₁ and C₂ − C₁. The † sign indicates the difference less noise on unrounded numbers. The decrease in the number of triangles is calculated from the average of two images of `grass stats` from A relative to the previous boundaries.

| Type | No order, GPU / `Grass` | No mask, GPU / `DirectSunLight-VSM` | Former links, GPU / `Grass` | Noise, GPU / `Grass` / `DirectSunLight-VSM` | Triangles A₁ / A₂ → previous boundaries (decrease in A) |
|---|---:|---:|---:|---:|---:|
| 1, thick | −0,057† / −0,004† | +0,240 / +0,022 | +0,015† / +0,042 | 0,177 / 0,004 / 0,019 | 1 088 022 / 1 088 022 → 1 484 796 (−26,7 %) |
| 2, stone | −0,204† / −0,017† | +0,201† / +0,018† | −0,105† / +0,034 | 0,250 / 0,019 / 0,029 | 1 068 011 / 1 068 011 → 1 467 015 (−27,2 %) |
| 3, far away | −0,242 / −0,003† | +0,131 / +0,026 | +0,021† / +0,057 | 0,090 / 0,007 / 0,010 | 1 354 482 / 1 354 482 → 1 826 720 (−25,9 %) |
| 4, passageway | −0,149† / −0,002† | +0,166† / +0,017 | +0,052† / +0,045 | 0,189 / 0,009 / 0,016 | 931 084 / 932 811 → 1 284 729 (−27,5 %) |
| 5, ruttingly | +0,243 / +0,013 | +0,007† / +0,001† | +0,016† / +0,028 | 0,237 / 0,005 / 0,010 | 875 832 / 875 918 → 1 123 893 (−22,1 %) |

- The order from the front back gave the difference in `Grass` above the noise only on the track (+0,013 ms when disconnected). The difference in the total time above the noise has different signs on the types 3 and 5.
- Turning off the mask increased `DirectSunLight-VSM` time more than noise on 1, 3 and other types of noise 4. The total time increased more than the noise on the 1 species and 3.
- New link boundaries reduced the number of triangles by 22,1–27,5 % and `Grass` time by 0,028–0,057 ms. The difference is higher than the noise on all five types of `Grass`. The difference is less than the noise in all five.

 `report.json` and `meadow/repeat-1/events.jsonl` are in `.bench/` and archives Ryzen `/mnt/shared/gothic-ai/perf-stand/runs/`. In order of launch, it's a folder `perf-20261118T213400Z-19031`, `perf-20261118T220544Z-56762`, `perf-20261118T221337Z-66953`, `perf-20261118T221848Z-76265`, `perf-20261118T222434Z-86135`, `perf-20261118T224137Z-15525`, `perf-20261118T225428Z-30431`.
