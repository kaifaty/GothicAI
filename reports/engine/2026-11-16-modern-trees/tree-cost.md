# Price of the forest from spruce A: sample for levels of detail

Date: 2026-11-18. Status: measured by filmed. The course is stopped by the 2026-11-18 user’s decision: there are too many options and runs, the Ryzen queue is occupied for hours. There were no new runs after that. Where one run or the set is cut off, it is said by the number.

Why: 5 [engine-plan](engine-plan.md) task – levels of detail, size cut-off and dissolution. She waited for the number: how much is a spruce near and far, what aisle pays and where you can simplify. A is the one that is accepted by the user in appearance and movement 45 167 triangles (6 422,  38 745), 7 175 cards. The 26 759 number of the problem statement refers to `fir-probe-3`. Since then, the branches have been clothed with shoot brushes, and the spruce has become heavier.

## Summary

1. **The forest is expensive.** Control, same place without fir trees - 4,8–5,2 ms graphics card. On four standing species, a forest of 64 full fir trees adds 6,7–13,4 ms from 256 — 8,8–17,2 ms  1 024 (cost 1 007) — 16,5–27,5 ms. On a spruce in the viewing pyramid, the `GBuffer` pass spends 10–11 μx with 100 and 300 m and 15–17 μx with 30 m and inside. Taking into account all the passes - 16 μs per spruce with 300 m 19 with 100 m, 31 s 30 m and 41 from inside. The price of spruce almost does not fall with distance: a spruce in 50 pixels costs the same amount of triangles as a spruce in the full screen.
2. **Who pays.**
   - **`GBuffer`, triangle.** Time grows linearly: 0,19–0,22 ms for every thousand triangles ate at 1 007 firs, about 0,2 ns per triangle. Pixels and redrawing - a segment of this straight line at zero triangles: 0,8–1,7 ms.
   - **Passage of the shields `HiZ`** — to 4,7 ms from the inside: spruce go into it entirely.
   - **Tracing** — +6,1 ms from inside, +1,2–1,3 ms with 30–100 m, +0,5 ms with 300 m. Almost everything is in the probe passages GI.
   - **Wind on 1 007 full firs** — 3,8–5,1 ms. Part is the work of the vertices, part is the stock of cut-off boxes: with the wind in the frame on 7–8 million triangles more.
   - **The light of the crown** — 0,5–0,8 ms.
   - **Shadows VSM** — +4,4…5,4 ms, but it's not the price of shadows.  1 024 asks for 3–4,4 times more "mashlet-page pairs"than the limit allows 524 288. Excess shadows are cast, shadows blink with black pages (task `tree-shadow-flicker`). I do not draw the price of shadows from these runs ([nuisance](#interference-shadows-of-vsm-blink)).
3. **Simplification pays off almost linearly.** `GBuffer`  1 024 forests with 100 m: full spruce - 10,4 ms 1/2 — 5,6, 1/4 — 3,2, 1/8 — 1,9 ms. The entire frame with 300 m: forest costs 16,5 → 11,5 → 9,3 → 7,4 ms. The residue on 1/8 is the shadows at the limit, GI and the passage of the shields, not the triangles of the main passageway.
4. **Where to simplify.**
   - **The size of the fir on the screen.** With 100 m 95 % of the triangles of the forest are spruces with a height of 50–200 pixels. With 300 m, everyone ate less than 100 pixels, half of them — 25–50. With 30 m 74 % - on spruce 50–200 pixels.
   - **silhouette 1/2** cannot be distinguished from full to 200 pixels. On 400–800 pixels, the card is slightly larger, it can only be seen close by.
   - **silhouette 1/4** not distinguishable to 100 pixels;  200 pixels are weak differences.
   - **silhouette 1/8** not distinguishable by 50 pixels. On 100 pixels, the edge is slightly prickier, larger - prickly large cards are visible.
5. **What the engine cuts off.**
   - **The review pyramid is working:**  30 m in the review falls 626 firs from 1 007.
   - **The ceiling is almost not working.** Inside the forest, `GBuffer` per spruce in the pyramid is even more expensive than with 300 m. With 300 m, the forest is half behind the hills, but drawn entirely: 66 million triangles in the frame. A single cluster of "all or nothing".
   - **There is no cut-off in size on the screen.** There are no cut-off items for meds.
   - **Lack of meters:** how many instances and clusters have reached the drawing after the pyramid and `HiZ`, by species, and triangles by aisles.  VSM pair counter is available (`JIVAT_VSM_STATS=1`).

Proposal for the task 5 — [end-of-life](#what-this-implies-for-levels).

## Test setup

**Forest.** `scripts/content/fir_set.py forest` builds sets outside git, in `~/.local/share/gothic-ai/remaster/trees-fir/tree-cost-*`; on Ryzen they lie in `~/gothic-ai/tree-cost/content/`.
- **Grid** 32 × 32  6,6 m increments – distance to the neighbor in the forest of the original. Each seat is shifted by a random amount to 1,5 m and turned.
- **Five fir samples `fir-probe`** (14–22 m) interspersed.
- **Place:** x 515–726 m, z −161…51 m - the basin of the Akila farm east of the meadow `fir-probe`. The firs are without collision.
- **nested forests.** Forests from 64, 256 and 1 024 fir trees are nestled together at the southwestern edge  `NEST_ROW`: the 64 block occupies x 515–568 m z −131…−85 m.
- **Places without land.** Where there is no land under the point, but only the house of the farm, there is no food. In the 1 024 forest, there are 1 007 firs  256 and 64 are all.
- **Single spruce A** stands on top of a rocky hill west of the forest (`LONE`, land at 63,8 m) - for pairs of frames.
- **Controlling** — same-size, `--count 0`; single-spruce.

**Simplified spruces**  `fir_tree.thin()` collects: it is a measurement test bench, not levels of detail, and the form is not accepted.
- **Cora** loses the same proportion of triangles: the trunk, dry knots and the longest branches remain.
- **Cards** taken randomly, the proportion of p is increased by 1/√p times around its center. The area of the crown is preserved, and therefore the painted pixels. Options differ in triangles, not redrawing.
- **Crown width** returns to the original compression to the axis.
- **Light of silhouette:** full-fledged — 10,6 %, 1/2 — 12,0 %, 1/4 — 11,6 %, 1/8 — 11,4 %.
- **Why not at the edge of the crown.** The variant, where the cards of the edge of the crown were first left, gave holes: 23–24 % of the lumen.
- **Ere A by default** assembling. It holds the test `test_spruce_a_is_built_as_before_and_thin_is_a_separate_step`.

| el | Triangles (A/five fir oils) | Cards | Card growth |
|---|---|---|---|
| full-fledged | 45 167 / 42 869–46 318 | 7 175 | — |
| 1/2 | 22 570 / 21 415–23 131 | 3 592 | ×1,41 |
| 1/4 | 11 262 / 10 711–11 571 | 1 790 | ×2,00 |
| 1/8 | 5 639 / 5 340–5 767 | 894 | ×2,83 |

**Species** — `scripts/bench/perf-trees.bench`, place `trees` in `scripts/perf.sh`. Noon, weather default, 8 with view.

The basin is closed by cliffs, crowns of the original, large stones and farms. From the ground, the forest is not visible with 100 or 300 m. Therefore, the points are chosen by the map of obstacles: the world's obstacle plus the framework of the objects of the base.
- **Inside** — in the 64 block, eye on 1,7 m. In front of the camera bush of the original.
- **30 m** — from the southern edge of the hill, the eye on 5 m above the top and on 46 m above the ground of the forest. A top-down look.
- **100 m** — from west-southwest, eye on 1,7 m, across the pond.
- **300 m** — west, eye on 70 m above ground. The forest is half-closed by the hills at the tavern.
- **Passage** —  9 hero runs north through 64 block, the game's camera.

Species: [`shots/tree-cost-views.jpg`](shots/tree-cost-views.jpg): without fir, 1 024 complete and 1 024  1/8. Footage of the passage on the sheet - from the first series, where the hero rested on the hut; pass measurements - only from the second series, with a corrected line.

**Runs.** Ryzen, RTX 3080, 2560×1440, default trace, `JIVAT_GPU_PASSES=1`, quiet application `gq quiet`. All options were raced in one application interspersed, the second round - in reverse order. Starter – [`tree-cost/run.sh`](tree-cost/run.sh), each run — `perf.sh __run … trees`.

Engine - `main` on `c7b32f314`: there are no `Jivat/` edits in the branch, both series have one `1deec665add1…` binary and a source print `d232a241df6c…`. Controls removed in the same applications.

| Series | Entering Ryzen | Outcome |
|---|---|---|
| 1 | `tree-cost-20261118T085831Z` | 11 × 2 circle and one run with counters VSM (`F1024`). Three runs hovered during loading: no wind (circle 1), no crown light both (circles). The passage in this series rested on the hut of the 64 block, so its measurements are not taken |
| 2 | `tree-cost-20261118T103353Z` | repeat; application withdrawn before start, empty |
| 3 | `tree-cost-20261118T104306Z` | same-machine. Broken by stop on the 2 lap: reached 17 runs. 1/2  1 hovers while booting, `F1024` in 2 is interrupted;  VSM meters for 64, 256 and simplified forests not removed |

**Hanging up.** 4 from 42 run-offs: the game is set at 14 seconds before the script's first command, and `perf.sh` takes it down by 300 timeout from the first script command. A normal full forest run ends at 138 s Hanging 1/2 forest and 1 024 variants full with switch. It's about the `main` engine, not the kits.

Total runs for each of the types 1–4:
- C, `F64`, `F256`, `F1024` and 1/2, by 3;
- 1/4, 1/8, C without rays, `F1024` without rays - by 4;
- windless — 3;
- croonless — 2.

The passage (5) is only shot in the 3: C, `F64`, `F256`, `F1024` and 1/2 each run, the others two run. Making tables [`tree-cost/tables.py`](tree-cost/tables.py).

### Noise

- **Total time of the video card.** The spread between runs of one variant - 0,03–1,2 ms on views with 30, 100 and 300 m. From the inside, up to 2,9 ms in `F1024` and without wind, up to 1,9 ms in 1/4 and 1/8: the first run of the 1 series is more expensive than the rest. Control has 0,14–0,44 ms.
- ** `GBuffer` string more stable:** 0,02–0,2 ms; from the inside, `F1024` - up to 2 ms, 1/8 - up to 1 ms (the same first run).
- **Differences below ~0,5 ms** total time and below ~0,2 ms on `GBuffer` - within noise.
- **Aisle markers** shift common ([grass-price](../2026-11-17-grass-cost/README.md#what-is-worth-believing)). No runs without marks.

## Measurements

### Video card time

Average runs, MS; bracketed - the spread between runs; after the semicolon - triangles in the frame for all passes, million. Triangle counter — `CLIPPING_INVOCATIONS`.

| Variant | inside | 30 m | 100 m | 300 m | passageway |
|---|---|---|---|---|---|
| C — oilless | 4,90 (0,44); 1,5 | 4,88 (0,35); 2,4 | 5,15 (0,35); 1,6 | 4,80 (0,14); 4,3 | 6,93 (single); 2,8 |
| 64 full | 18,33 (0,50); 30,1 | 13,17 (0,10); 32,0 | 13,26 (0,18); 30,6 | 11,53 (0,10); 30,3 | 21,04 (single); 31,5 |
| 256 full | 22,07 (0,53); 42,9 | 16,97 (0,10); 45,8 | 16,32 (0,70); 41,0 | 13,58 (0,67); 38,2 | 23,32 (single); 36,2 |
| 1 024 full | 32,35 (2,93); 80,5 | 24,56 (0,51); 78,9 | 23,75 (1,16); 72,8 | 21,28 (0,32); 70,4 | 30,70 (single); 57,0 |
| 1 024 by 1/2 | 25,04 (0,54); 53,3 | 18,72 (0,36); 52,5 | 17,69 (0,24); 49,1 | 16,29 (0,24); 48,5 | 24,71 (single); 41,8 |
| 1 024 by 1/4 | 19,72 (1,75); 39,6 | 15,84 (0,95); 39,4 | 15,46 (0,54); 37,5 | 14,09 (0,30); 37,5 | 21,32 (0,03); 34,3 |
| 1 024 by 1/8 | 18,73 (1,95); 32,5 | 13,50 (0,40); 27,7 | 12,07 (0,30); 22,5 | 12,21 (0,28); 28,2 | 17,74 (0,08); 22,8 |
| C rayless | 3,98 (0,23); 1,5 | 3,86 (0,15); 2,4 | 3,89 (0,19); 1,6 | 3,75 (0,17); 4,3 | 4,78 (0,01); 2,8 |
| 1 024 rayless | 25,37 (0,19); 80,5 | 22,22 (0,32); 78,9 | 21,28 (0,25); 72,8 | 19,72 (0,39); 70,4 | 22,31 (0,27); 56,9 |
| 1 024 windless | 28,19 (2,93); 73,2 | 20,24 (0,28); 70,5 | 18,67 (0,44); 64,9 | 16,72 (0,29); 69,2 | 26,86 (0,30); 52,5 |
| 1 024 croonless | 31,13 (1,54); 80,5 | 23,91 (0,18); 78,9 | 22,95 (0,09); 72,8 | 20,74 (0,03); 70,4 | 28,96 (0,28); 57,0 |

Switches: no rays - `JIVAT_RT=0`, no wind - `JIVAT_FOLIAGE=light` (light leaves), no light crowns — `JIVAT_CROWN_LIGHT=0`. No new switch was added to the engine.

### Forest minus aisle control, MS

Line groups `gpu_passes`:
- `HiZ` — `HiZ-occluders` and `HiZ-mip`;
- `VSM` — `VSM-rendering`, `VSM-visibility`, `VSM-pages`;
- `Sun` — `DirectSunLight-VSM`;
- `GI` — `GI-Trace`, `GI-Lighting`, `GI-Alloc`, `GI-HashMap`, `Irradiance`;
- "other" - the remaining lines.

| Forest | Type | everything | `GBuffer` | `HiZ` | `VSM` ⚠ | `Sun` | `GI` | elsewhere | three, million |
|---|---|---|---|---|---|---|---|---|---|
| 64 | inside | 13,43 | 2,57 | 1,33 | 4,93 | 0,28 | 3,44 | 0,89 | 28,6 |
| 64 | 30 m | 8,29 | 1,49 | 0,58 | 5,08 | 0,01 | 0,66 | 0,46 | 29,6 |
| 64 | 100 m | 8,11 | 1,32 | 0,25 | 5,12 | 0,03 | 0,88 | 0,50 | 29,0 |
| 64 | 300 m | 6,73 | 0,81 | 0,11 | 5,03 | 0,02 | 0,24 | 0,52 | 26,0 |
| 256 | inside | 17,17 | 4,71 | 2,76 | 4,83 | 0,29 | 3,56 | 1,03 | 41,4 |
| 256 | 30 m | 12,09 | 4,47 | 1,58 | 4,58 | 0,04 | 0,76 | 0,64 | 43,4 |
| 256 | 100 m | 11,17 | 3,93 | 0,82 | 4,79 | 0,03 | 0,96 | 0,63 | 39,4 |
| 256 | 300 m | 8,77 | 2,98 | 0,15 | 4,42 | 0,02 | 0,44 | 0,77 | 33,8 |
| 1 024 | inside | 27,45 | 11,13 | 4,66 | 4,89 | 0,30 | 5,29 | 1,19 | 79,0 |
| 1 024 | 30 m | 19,67 | 9,70 | 3,13 | 4,66 | 0,05 | 1,31 | 0,81 | 76,5 |
| 1 024 | 100 m | 18,60 | 10,37 | 1,38 | 4,80 | 0,03 | 1,27 | 0,74 | 71,2 |
| 1 024 | 300 m | 16,47 | 10,48 | 0,10 | 4,41 | 0,02 | 0,56 | 0,91 | 66,1 |
| 1 024 | passageway | 23,77 | 8,46 | 3,32 | 4,66 | 0,30 | 6,25 | 0,81 | 54,2 |

⚠ — the shadows blink, the line is not the price of shadows ([nuisance](#interference-shadows-of-vsm-blink)). The grass on all species shifts less than 0,1 ms.

### How much for a spruce

Ate in the pyramid of view - by geometry of the species: [`tree-cost/screen.py`](tree-cost/screen.py), without taking into account the overlap.

| View, forest 1 024 | Oil in review | Nearest / median, m | `GBuffer` on spruce, mx | whole frame on spruce, mx |
|---|---|---|---|---|
| inside | 670 | 6,8 / 131 | 16,6 | 41 |
| 30 m | 626 | 39 / 151 | 15,5 | 31 |
| 100 m | 975 | 94 / 213 | 10,6 | 19 |
| 300 m | 1 007 | 296 / 402 | 10,4 | 16 |

On 64 spruces account for much more: 8,29 ms on 64 spruces in review with 30 m, about 130 μs per spruce. Almost all the difference is the `VSM` (+5 ms). It seems that the pair limit has already been reached on 64 full firs; they're not off the counter.

### Trace, wind, crown light

Difference of pairs of options, MS:

| What | inside | 30 m | 100 m | 300 m | passageway |
|---|---|---|---|---|---|
| rays (1 024 − C) − (1 024 rayless - C without rays) | 6,06 | 1,31 | 1,21 | 0,50 | 6,23 |
| wind: 1 024 − 1 024 without wind | 4,16 (noise 2,9) | 4,31 | 5,08 | 4,56 | 3,84 |
| from `GBuffer` | 1,80 | 1,95 | 2,97 | 3,83 | 1,29 |
| it's a triangle, millions of triangles | 7,3 | 8,4 | 7,9 | 1,3 | 4,5 |
| crown light: 1 024 − 1 024 without light | 1,22 (noise 2,9) | 0,64 | 0,80 | 0,54 | 1,74 |

- **Rays** — it's almost entirely probe passages GI (`GI-Lighting`, `GI-Trace`). Inside and in the passage, the probe rays rest on the canopy and check the alpha on each candidate. BLAS the wind is not a ray of light; the wind is not a ray of light.
- **Wind.** Part of its price is triangles: the tree cutoff box grows as the wind moves, and more clusters fall into the pyramid and into the pages of shadows. The rest is the vertex function of the wind in the main passage, the barrages and the shadows.
- **The light of the crown** it's in `GI` and so on; inside it, the difference within the noise.

### The "curve triangles ate → MS"

`GBuffer`  1 024 forests minus control, ms. Axis – triangles of one spruce, thousand: 44,6 – the middle of five complete.

| Spruce, thousand tregs. | inside | 30 m | 100 m | 300 m | passageway |
|---|---|---|---|---|---|
| 44,6 (full-fledged) | 11,13 | 9,70 | 10,37 | 10,48 | 8,46 |
| 22,3 (1/2) | 6,41 | 5,77 | 5,62 | 5,91 | 6,14 |
| 11,2 (1/4) | 3,89 | 3,43 | 3,24 | 3,62 | 4,59 |
| 5,6 (1/8) | 3,07 | 2,23 | 1,89 | 2,20 | 3,34 |
| tilt, MS at 1 thousand triugal fir | 0,21 | 0,19 | 0,22 | 0,21 | 0,13 |
| zero-out, ms | 1,74 | 1,30 | 0,77 | 1,16 | 2,99 |

- **Straight converges** dots up to 0,25 ms in views 1–4.
- **Slope** 0,19–0,22 ms per thousand triangles at 1 007 firs – about 0,2 ns per triangle fed into the main passage.
- **Segment** — what does not depend on the number of triangles: pixels, alpha-checking and redrawing. The crown area of the variants is one, so from the inside it is the largest (1,7 ms), with 100 m the least (0,8 ms).
- **Passage** it is different: its curve is lower, and the segment is larger (3 ms). Camera in the thick of branches, and decide pixels.

All frame minus control of the same options, MS:

| el | inside | 30 m | 100 m | 300 m | passageway |
|---|---|---|---|---|---|
| full-fledged | 27,45 | 19,67 | 18,60 | 16,47 | 23,77 |
| 1/2 | 20,14 | 13,84 | 12,54 | 11,49 | 17,78 |
| 1/4 | 14,82 | 10,96 | 10,31 | 9,29 | 14,39 |
| 1/8 | 13,83 | 8,61 | 6,92 | 7,40 | 10,81 |

At 1/8, there are around 4,3–5,4 ms in `VSM` (pair limit and blinking) 1,8–1,9 ms in `HiZ` inside and 2,2–2,5 ms in `GI` inside. Without levels for shadows, rays and shields, the simplification of the main passage rests on this residue.

### The size of the fir on the screen

[`tree-cost/screen.py`](tree-cost/screen.py) counts each spruce in the view pyramid: root-to-top height on the 2560×1440 screen, vertical field of view 67,5°. This field is confirmed by the frame: the top ate 18 m with 24 and 48 m stands on 403 and 201 pixel above the center, the calculation gives 404 and 202. Overlap is not taken into account, just as it is almost not taken into account by the engine.

 1 024 Forest, proportion of fir-fed triangles:

| Height, pix. | inside | 30 m | 100 m | 300 m |
|---|---|---|---|---|
| 25–50 | — | — | — | 51 % (517 oil) |
| 50–100 | 7 % (45) | 11 % (69) | 48 % (476) | 49 % (490) |
| 100–200 | 53 % (355) | 63 % (395) | 47 % (454) | — |
| 200–400 | 27 % (177) | 23 % (144) | 5 % (45) | — |
| 400–800 | 9 % (61) | 3 % (16) | — | — |
| more 800 | 5 % (32) | 0 % (2) | — | — |

The interior of the far fir trees is actually closed by the neighbors. But the engine feeds them: `GBuffer` per spruce in the view from the inside is no less than with 300 m.

The height of the spruce 18 m on the 2560×1440 screen in distance: 800 pixels - 24 m 400 — 48 m, 200 — 97 m 100 — 194 m, 50 — 388 m. A 25–30 m spruce gives the same pixels at 1,4–1,7 times further.

### Complete or Simplified: Silhouette

List — [`shots/tree-cost-lone-pairs.jpg`](shots/tree-cost-lone-pairs.jpg). Single spruce A on a hill from the west, camera at the height of the middle of the crown, each frame in the lull after the gust. Columns: full, full in second run (noise), 1/2, 1/4, 1/8. Lines – 800, 400, 200, 100 and 50 pixel heights. Cutouts with 194 and 388 m are enlarged without smoothing.

One run per variant is shot: `tree-cost.bench`, Ryzen, 2560×1440, `tree-cost-1024` sets and simplified. Full shot twice, second time on same noise set.

| Height | Compare difference, from 255: noise / 1/2 / 1/4 / 1/8 | The area of the silhouette against the background of the sky to full: 1/2 / 1/4 / 1/8 |
|---|---|---|
| 800 | 1,15 / 2,83 / 3,35 / 3,69 | 0,98 / 0,93 / 0,95 |
| 400 | 0,79 / 2,54 / 2,85 / 3,19 | 0,99 / 0,95 / 0,96 |
| 200 | 0,47 / 2,38 / 4,37 / 3,08 | 0,99 / 0,94 / 0,96 |
| 100 | 1,40 / 1,97 / 2,20 / 2,45 | 1,00 / 0,98 / 1,02 |
| 50 | 0,73 / 1,11 / 1,24 / 1,33 | 0,84 / 1,26 / 1,18 (50–70 pixel) |

The coincidence of silhouettes is pixel (XOR to the combination): between two runs of the full - 1–3,5 % (on 50 pixels - 18 %), in simplified — 21–31 %. The cards lie elsewhere, so this measure responds is it the same "spruce rather than"is the "difference visible". It is not good for the eye, I do not take conclusions.

Eye score:
- **1/2.**  800 and 400 pixels are slightly larger; it is only visible when compared next to each other. With 200 pixels and below can not be distinguished.
- **1/4.** On 800 and 400 pixels, the crown is noticeably coarser: large paws, a torn edge. On 200 pixels, the difference is weak;  100 and below cannot be distinguished: the difference in 2,2 at noise 1,4.
- **1/8.** On 800 and 400 pixels - large prickly cards, you can see immediately. On 200, the edge is thorny, on 100 the edge is slightly prickier.  50 pixels are not distinguishable: the difference in 1,3 at noise 0,7.

Pairs of frames in the forest, not at a single spruce, not filmed: the move stopped.

### What the engine cuts off

Counters are only such: triangles in the frame along all passages (`triangles`, `CLIPPING_INVOCATIONS`), drawings (`draw_calls`: 113–130 and the forest do not depend on - ate one mesh go indirect rendering) and pairs of pairs VSM (`JIVAT_VSM_STATS=1`).

- **Pyramid of Survey** fir-fish. With 30 m in 626 review from 1 007 firs, inside — 670. S 300 m-all 1 007,  66 million triangles: 1 007 × 44,6 thousand. = 45 millions of main passageway plus shadows to the limit.
- **Coverage (`HiZ`)** hardly ever cleans the spruce. `GBuffer` on spruce in view from the inside - 16,6 μs vs 10,4 s 300 m, although only nearby spruces are visible from the inside. With 300 m the forest is half behind the hills and `GBuffer` is the same as with 100 m. Causes by code ([audition](research/engine_audit.md#1-how-a-static-vob-mesh-is-drawn)): spruce is one "all-or-nothing cluster"; cluster frame runs across the ball of the entire spruce. Passage of the screeners himself draws spruce whole and costs 1,4–4,7 ms.
- **Mashlets.** The objects cut off by the meslets are not: the meslet shader throws only inverse triangles, and the bilateral needles do not have this.
- **Size on screen.** No cutoff: Spruce in 25 pixels gets all 45 thousand triangles.
- **Shadows.** Every spruce that touches them goes to the VSM pages with all its medlets: 1,5–2,3 million pairs to the forest 1 024.

What kind of meters are missing:
1. How many instances (clusters) of objects reached the drawing after the pyramid and after `HiZ` - by types: main, shields, shadows. Writes `visibility_pass.comp`, read once in N frames as couples VSM.
2. Triangles in the aisles, not over the frame.
3. Number of impediments served into the main passageway.

## Interference: shadows of VSM blink

On the test bench, the shadow of the sun blinks black on the pages VSM; this is done by the `tree-shadow-flicker` problem ( `claude/tree-shadow-flicker` branch: pair limit and its overflow). **2026-11-18:** the reason found and corrected – [analysis](shadow-flicker.md): cluster slots at the limit stored pairs of past frames. The real demand 1 024 fir on `near-30` — 2,9–3,2 million pairs (`JIVAT_VSM_PAIRS=4194304`): the counter understated when overflowing. Shadows are still not drawn above the limit, so the `VSM` string and after editing is not the price of shadows. The only run with a counter is `F1024` in the series 1. In all five types of pairs, the "meshlet-page" 1,5–2,3 million at the limit 524 288 (`OVERFLOW`). Excessive discarded.

- **It's been hit** all runs of the 1 024 forest full of firs: `F1024`, no rays, no wind, no light crown. Both approaches, all kinds.
- **Probably hurt** everyone yard-drive. The `VSM` string is the same, +4,4…5,4 ms, even 64 firs and 1/8 are signs of work at the limit. The counter for these sets is not removed: the course is stopped. According to the proportion of mellets, 1/8 should give about 0,2–0,3 million pairs, that is, below the limit. But her `VSM` (3,5–5,4 ms) doesn't confirm that. So the smack score is incomplete.
- **Not affected:** control and control without rays (no forest in them).

Therefore:
- I don’t read `VSM` in any table as the price of shadows;
- the difference in "all" includes shadows at the limit - this is the lower limit of the price of the forest with shadows, not the price of the forest;
- `GBuffer`, `HiZ` the simplification curve does not depend on shadows. `GI` and the "other" is indirectly affected: dark pages change the lighting of the frame, but not the number of rays.

## Limitations

- **Mac flat-out.**  Metal has no default VSM, trace and mellet shaders; the price is different and is removed separately.
- **Views raised above ground.** With 30, 100 and 300 m, the eye is on 5, 1,7 and 70 m above its ground: below the review is closed. View from 30 m - from top to bottom from the hill.
- **The forest test benchs on the farm of Akila.** The 64 block covers his hut, the 1 024 forest - farmhouse houses (17 seats missed) and the original trees. It's a test bench, not a placement.
- **Forest thicker than pilot.** 1 007 oil on 4,5 ha - 225 per hectare; on a pilot 46 trees per hectare of land. The number of 255 conifer pilots is the closest forest 256.
- **A spruce skirt touches the ground**, at step 6,6, the spruces close: the view from the inside is a wall of needles. For a real forest, this is the worst case of redrawing.
- **Few runs.**  2–4 looks like; without light, two crowns; five options - one run.  VSM meters – one run of one set.
- **Simplified spruces - test bench.** They didn't look like they were; levels of detail, their appearance and dissolution - the task 5.
- **No passes without a mark:** mark-time.

## How to reproduce

Runs stopped by 18 decision in November. View the full schedule without
SSH, assemblies and queues can be made by one team from the root of the repository.

```sh
PERF_DRY_RUN=1 reports/engine/2026-11-16-modern-trees/tree-cost/run.sh /absolute/out
```

To resume, prepare the sets by command below and call the same
`run.sh /absolute/out [вариант...]` without `PERF_DRY_RUN=1`. No names, he's passing
in [mode `perf.sh`](../../../docs/performance.md#several-options-in-one-application)
two circles and six separate counter launches VSM. Names after folders are selected
only specified runs, in the circle 3 and in the circle 4 when repeating the name. Name
`F1024-vsmstats` he writes the full forest counters in `F1024-vsmstats/round-1/`.
The frame time is compared by major circles. `NO_BUILD=1` build
matched.

```sh
U="uv run --no-project --with numpy --with pillow --with scipy python"
T=~/.local/share/gothic-ai/remaster/trees-fir/fir-probe-4/materials/trees_fir   # текстуры ели А
$U scripts/content/fir_set.py forest tree-cost-0 --textures $T --count 0
$U scripts/content/fir_set.py forest tree-cost-1024 --textures $T --count 1024
$U scripts/content/fir_set.py forest tree-cost-1024-e --textures $T --count 1024 --share .125   # и 64, 256, .5, .25
ssh ryzen mkdir -p gothic-ai/tree-cost/content
rsync -a ~/.local/share/gothic-ai/remaster/trees-fir/tree-cost-0/ ryzen:gothic-ai/tree-cost/content/tree-cost-0/
rsync -a --link-dest=../tree-cost-0/ ~/.local/share/gothic-ai/remaster/trees-fir/tree-cost-1024/ \
  ryzen:gothic-ai/tree-cost/content/tree-cost-1024/        # и остальные наборы
reports/engine/2026-11-16-modern-trees/tree-cost/run.sh /absolute/out          # все варианты, одна тихая заявка
python3 reports/engine/2026-11-16-modern-trees/tree-cost/tables.py --old-pass <серия 1> <серия 3>
python3 reports/engine/2026-11-16-modern-trees/tree-cost/screen.py ~/.local/share/gothic-ai/remaster/trees-fir/tree-cost-1024
JIVAT_CONTENT=<набор> TEMPEST_WINDOW_SIZE=2560x1440 BENCH_HOST=ryzen scripts/bench.sh tree-cost /absolute/out
```

The Ryzen sets lie in `~/gothic-ai/tree-cost/content/`. Results of the new
applications are saved to the selected folder together with `ryzen.log`. The application file is here
in `/mnt/shared/gothic-ai/perf-stand/runs/`. Measurement results from this note
are in `/mnt/shared/gothic-ai/tree-cost/runs/` (1 series) and in
`~/gothic-ai/tree-cost/runs/` (3 series, no archiving: application interrupted).

## What this implies for levels

A sentence for the 5 problem, not a solution: the draft levels are written by the master. Numbers below - calculation by inclination 0,2 ns per triangle and by histogram of dimensions, not measurement.

1. **Levels - four grids and imposter.**

   | Level | Triangles ate | Height eating on screen, pix. (2560×1440) | Spruce 18 m - distance |
   |---|---|---|---|
   | 0 — full-fledged | ≤ 45 thousand. | more 400 | up to 48 m |
   | 1 | ≈ 22 thousand. (1/2) | 200–400 | 48–97 m |
   | 2 | ≈ 11 thousand. (1/4) | 100–200 | 97–194 m |
   | 3 | ≈ 5,5 thousand. (1/8) | 50–100 | 194–388 m |
   | imposter | 2–8 | less 50 | further than 388 m |

   Thresholds - in silhouettes above: each level enters a size where it is not yet distinguishable from the previous one. They should be set in pixels of height, not in meters, with a reserve of hysteresis about 10 %. At a lower resolution, the same pixels are reached closer.
2. **How much will it pay.** `GBuffer`  1 024 forest by histogram of species:
   - with 300 m: about 0,6 ms of triangles plus ~1 ms of pixels - vs. 10,5 ms;
   - with 100 m: about 1,8 + 0,8 ms vs 10,4;
   - with 30 m: about 1,9 + 1,3 ms vs 9,7.

   This is a calculation: check the measurement on the same views after the task 5.
3. **Shadows are your level, necessarily.** Full spruces overflow the pair limit VSM in 3–4,4 once 1 024 ferment 64. Suggestion: in the shadow is a level coarse than the main, not thinner than the level 3; the imposter does not cast a shadow, the distant shadow is radiant. Acceptance – a pair counter below the limit on all types of test bench and the absence of blinking (task `tree-shadow-flicker`).
4. **Luchi is his deputy.** Tracing costs +6 ms from the inside and +1,2 ms with 30–100 m on full firs.  BLAS from 3 (≈5,5 thousand) or even rougher, with the same alpha cycle. Measure how much it takes in `GI`.
5. **Barriers `HiZ`** — also rough level or only the barrel with a dense part of the crown: now 1,4–4,7 ms.
6. **Imposter is needed on the pilot.** With 300 m, half of the 25–50 pixels firs and even on 1/8, the 1 024 forest is worth 7,4 ms. Start with 50 pixels height: spruce 18 m - from 390 m, spruce 25–30 m - from 550–650 m.
7. **Wind level by level.** Wind on 1 007 full firs costs 4–5 ms. Suggestion: full wind at 0–1 levels, on 2–3 - only trunk and branches without sheet tremors, the imposter has no wind. Expand the cutoff box through the level wind, not the strongest. View to check clip.
8. **Fence the price of forests.** Pilot, near 1 000 fir in the frame forest is not more expensive than 4 ms video card on RTX 3080 with 2560×1440 traced, including:
   - `GBuffer` ≤ 2,5 ms;
   - shadow ≤ 1 ms;
   - `GI` and shields ≤ 0,5 ms.

   The main aisle triangles are no more than ~10 million per forest. Now the same forest is 16,5–27,5 ms, forest 256 — 8,8–17,2.
9. **What is missing from the project:**
   - cutoff counters from the section above;
   - shadow-price;
   - flat-board Mac.
