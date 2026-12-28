# Forest price: ways to reduce the cost of trees without losing sight

Date: 2026-11-18. Status: research, decision on the order of measures - for the user. The reason - the first numbers of the [price-test](engine-plan.md) forest of new fir trees and the user's question: what optimization methods exist and how to leave both graphics and speed.

Three Research Streams with Sources:
- [`research/opt_geometry.md`](research/opt_geometry.md) — near and middle spruce in the main passage;
- [`research/opt_far.md`](research/opt_far.md) — long forest, imposters, level changes;
- [`research/opt_shadows_rt_wind.md`](research/opt_shadows_rt_wind.md) — shadows, rays, wind.

Previous study – [`research/tree_tech.md`](research/tree_tech.md), state of the engine — [`research/engine_audit.md`](research/engine_audit.md).

## Summary

- **A forest of fir trees without levels is not good:** 1 024 spruce adds to 14–27 ms (RTX 3080, 2560×1440).
- **The main price is geometry, which you do not need to draw.** The eighth part of the triangles removes about 75 % increase. The engine also draws the whole tree, even when a small part of it is visible, and once again the whole tree is drawn on each page of the shadow map.
- **The view is not held on triangles in the distance.** All disassembled games have one scheme: the full model is only close, then levels with fewer larger cards, even further - imposter; the shadows, rays and wind are simplified before the picture.
- **Procedures** — in [section 3](#3-procedures). The first three steps do not require new content and do not change the appearance of spruce near the site.
- **What's wrong with us:** Nanite Foliage and voxels kroner, visibility buffer, microcard opacity on RTX 3080.

## 1. What the measurement showed

Intermediate numbers of the sample price (branch `codex/tree-cost-probe`, one or two runs per variant, noise 0,1–0,2 ms); full table will be in the sample note.

| Variant | Inside the woods, ms | Outside, ms |
|---|---|---|
| No oils | 7,4 | 7,4–7,9 |
| 64 fir | 18,5 | 11,5–13,4 |
| 256 oil | 22,4 | 14,0–17,1 |
| 1 024 fir | 34,2 | 21,5–24,9 |
| 1 024, half-triangle | 24,8 | 16,3–18,8 |
| 1 024, quarter-quarter | 20,3 | 14,3–16,2 |
| 1 024, eighth | 19,3 | 12,2–13,7 |
| 1 024 rayless | 25,5 | 19,9–22,4 |
| 1 024 windless | 26,7 | 16,9–20,4 |

Where does the increase in 1 024 oil go:

| Passage | Addition, Ms | Purpose |
|---|---|---|
| `GBuffer` | +10…12 | geometry and pixel crowns |
| `VSM-rendering` | +4,3…4,7 | shadows, in any form |
| `HiZ-occluders` | +1…4,4 | crown-barrel |
| `GI-Lighting`, `GI-Trace` | +5 les forest | rays with alpha-checking cards |

What does this mean:
- Prices fall faster than the number of triangles. So behave small triangles (the rasterizer paints over the blocks of 2×2 pixel and loses work on the edges) and the constant price for a piece of mesh and a shadow page.
- Even 64 spruces cost +4…11 ms: it is not only the number of trees, but also how expensive one tree is drawn.
- Wind costs 4–7 ms not because of formulas: the shader of the tops is repeated on each page of the shadow and for the past frame, the cutoff box is wider, there is no cache of shadows.

## 2. Ways

### Don't paint too much

| Approach | What gives | Price for the view | Source |
|---|---|---|---|
| Cut off by parts of the tree: the tree is cut into pieces of mesh (trunk, tiers of the crown), each is checked by the pyramid, screens and a page of shadow | the visible part is drawn, not the whole tree; in the shadows, only pieces of your page | no | Alan Wake 2, AC Unity; we're already drawing the landscape |
| Screen size cut-off | the tree and its small parts are not drawn below the threshold | disappearance faraway; threshold is coming | Decima, CryEngine |
| The crohns are not a barrier to `HiZ` | −1…4,4 we have | no: a leaky crown is a bad barrier, trees hide the relief | Unreal it does not take the leaves in the blanks |
| Pre-deepness with alpha-check, color passage with check "equal" without pixel throwback | the shader of the material is counted once per pixel;  Pettineo (2025) just one drop in the shader cost +32 % of calls | no | Unreal, Pettineo |
| Close card contour (6–8 vertices instead of rectangle) | stained over about half the area | no; more triangles | Humus, 2009 |

### Levels of detail

- **Level chain.** Full spruce near, then less cards, but larger: removed cards are compensated by the size of the remaining ones, so that the crown does not thin out. Simple simplification of the grid (meshoptimizer) for cards is not good: it breaks their scan; it fits bark and twigs.
- **Selecting the level on the video card** size on the screen, for each view separately: main view, each level of the shadow map. Numbers of levels from the games are almost not published; trees of about 10 thousand triangles with dividing in half by a level (Ubisoft, 2018).
- **Dissolution change** through the noise threshold of transparency with time smoothing, with hysteresis. Both levels are drawn in the shift lane, so the lane is short.
- **A rougher level for shadows and rays.** The shadow of the crown does not require its near net; CryEngine and Horizon keep separate levels or simplified mixes for shadows.

### The far forest

- **imposter** — baked wood species from different sides (hemisphere 12×12 frames in the 2048 atlas, settings Fortnite). Burned not ready-made colors, but layers for light: color with coating, normal with depth, shading with open crown. The imposter is then illuminated by the same light as the model.
- **Change to imposter - not earlier than 150–200 m** (110–150 pixels of spruce height), and it is baked from the last three-dimensional level, and not from the full model: so coincide the silhouette and tone.
- **Coverage in mipas.** A rigid transparency threshold on small mips makes distant trees darker and rarer; keeping coverage that removes without price.
- **Rejected for us:** crosses of two planes, fused woods, a layer of color on the relief - on the crests against the sky they lose the silhouette. Number of instances (2–5 thousand) is not a problem: Horizon cuts off 100 thousand objects in a quarter of a millisecond.

### Shadows

- **Cache of shadow pages alone won't help:** moving foliage drops it every frame. Fortnite this is why I came out without cache of sun pages. First, the distant trees must become immobile for shade.
- **The shadow fades before the picture.** According to the pixel size, the shivering of needles is not visible beyond 30–40 m, the paws are further than 140–270 m, the inclination of the trunk is further than 400–700 m (estimate, the sources of thresholds do not give a). Unreal this keeps the distance the wind is off and levels without wind.
- **Contact shadows at the camera** (we already have) cover a shallow shadow near where the rough shadow level is more noticeable.

### Rays and light

- **No alpha-testing in the rays.** Indiana Jones in the mode without trace path turns off alpha check completely. Avatar it sends rays through simplified levels with one material, and it takes the foliage into the foliage on a noise coating without reading the texture.
- **Probes need average transparency and crown volume, not the contour of the crown** (AMD)lesson: whole cards make the forest floor too dark, without cards it is too light and flicker.
- **Wind in the ray scene is not needed** for scattered light: the tree is stationary, there is no reassembly. We've done it already.
- **Microcards of opacity** they are only accelerated with the series RTX 40;  RTX 3080 wins are not expected. Check – only after checking the capabilities of the card.
- **Canopy map** — blurred map of crown heights from above: darkening of the forest floor, distant shadow of the sun, fog. Cheap replacement for the rays away and on Mac. No precedents for trees have been found, this is the conclusion of the study.

### Wind

- Attenuation by distance and levels: first the tremors of the needles turn off, then the paws move, the trunk - the last; at the threshold, the tree is drawn by a pipeline without wind.
- Nanite Foliage turns off animation below 0,1 screen height – for our spruce it’s around 150–170 m.

### What's wrong

- **Nanite Foliage and voxel krone** (UE 5.7): we need a hierarchy of Nanite clusters that we don’t have.
- **Visibility buffer** (Horizon Forbidden West): rendering;  PC has been replaced by a G buffer.
- **Fully geometric needles:** wins only when Nanite.

## 3. Procedures

Steps are ordered in relation to gain to work and risk to the species. Winning numbers – estimate by our measurement, each measure is checked by its run.

| № | Mera | Waiting | Risk to the species | We need content |
|---|---|---|---|---|
| 1 | Remove the crowns from the walls `HiZ` | −1…4,4 ms | no | no |
| 2 | Wood in parts: cutting off pieces in the pyramid, screens and pages of shadow; screen-cutting | unknown, before measurement; the biggest gain is probably in the shadows and near | no | no |
| 3 | The wind is stained by the distance: needles, legs, trunk; outside. **Done 2026-11-18** ([note](tree-wind.md#4-distance-attenuation)), switcher `JIVAT_TREE_WIND_FADE=0` | part 4–7 ms; not measured – the price removes the total run after the merger | squirrel; you can't see the fading in the clips | no |
| 4 | Level chain with selection on video card and dissolution; their rough level for shadows and for rays. **The first part is done 2026-11-18** ([note](tree-lod.md)): up to three levels per mesh, the choice on the processor by height on the screen, hard shift, rays - at the grossest level; switcher `JIVAT_MESH_LEVELS=0` | up to −75 % gain away;  −4,1…−6,0 ms shot in the forest 1 024 | click on 400 pixels freezes finds, the eye - only a couple of frames; the tone of 2–3 levels is darker 1,6–1,7 % | generator levels: `fir_set.py --levels` |
| 5 | Radiation without alpha-testing for the rough crown level | −2…5 silk | crownlight | no |
| 6 | Pre-passage of depth for foliage, close contour of cards | unknown: I need a picture of the redrawing | no | circuit in the generator |
| 7 | Imposter further 150–200 m and baking script | farwood free-for-nothing | mismatch of tone and silhouette when changing | rock-atlas |
| 8 | Canopy map | wood-light far away Mac | — | no |

**Step 1 made** 2026-11-18 ([note](hiz-occluders.md)), measure is on by default, switch — `JIVAT_HIZ_SKIP_CROWNS=0`. In the forest of 1 024 fir, `HiZ-occluders` fell to a control level (inside the forest, 4,10 → 0,09 ms) frame is shorter on 0,2–3,9 ms in species, cut-off of the main view is almost the same (+0–0,25 % of smacklets). `GBuffer` the price of 0,2–0,8 ms rose in three out of five types: the passage of the barriers was an early depth test for the crowns. Whether to leave the measure on with such `GBuffer`, the user decides. The beams and leaves of the original remained barriers: in the test environment the entire passage with them costs less than 0,1 ms.  `main_canopy_*` counters showed another thing: crown after crown was not cut off even when crowns were barriers, and crown membranes - 87 % of the main type of membranes near the forest. That's a step 2.

Before the 2 step, one image with a debugging view of the redraw and a counter "drawn but closed" is needed: it will divide the price into "invisible" and "visible but expensive" and show what is more important – the 2 step or step 6.

**Step 4, the first part, done** 2026-11-18 ([note](tree-lod.md)). The choice of level is on the processor, not on the graphics card, as suggested by the table: so he stood by the trees to attenuate the wind and does not touch the `visibility_pass.comp`. Your level for shadows and dissolution - the following parts. In the forest of 1 024 fir trees with 1/2, 1/4, 1/8 under 400, 200, 100 pixels, one run each:
- frame 25,1 / 19,4 / 20,2 / 17,5 / 27,0 → 20,2 / 15,3 / 14,8 / 11,5 / 22,3 ms by species;
- `GBuffer` forests with 100 and 300 m – 2,6 and 2,0 m vs. 8,8 and 7,0;
- `GI-Lighting` inside and in the aisle - 4,6–4,9 → 2,4 ms;
- `VSM-rendering` grew at 0,4–0,7 ms on three types. Runs are shot to [shadow-blinking](shadow-flicker.md): without levels on the frames, flooded pages are visible, with levels they are not. The price of shadows with levels must be removed again.

### The total measurement of 1 steps and 3

2026-11-18, `main` on `565b73ecf`, forest of 1 024 firs (test bench [price-test](tree-cost.md), `perf-trees.bench`), Ryzen, RTX 3080, 2560×1440. Three options for one run, one application; noise of two runs of the same code on the sample - 0,1–0,2 ms on standing views, more in the hero's passage. Runs to the vault, `tree-cost/runs/tree-cost-20261118T133828Z`.

| Type | Both measures are off, MS | Only the crowns are out of the box | Both are included | Winning frame |
|---|---|---|---|---|
| Inside the forest | 31,05 | 28,58 | 28,60 | −2,5 |
|  30 m | 24,40 | 21,32 | 21,25 | −3,2 |
| With 100 m | 23,60 | 22,21 | 20,56 | −3,0 |
|  300 m | 21,23 | 21,18 | 17,19 | −4,0 |
| The hero's passage | 29,69 | 26,45 | 27,59 | −2,1 |

- **Step 1** takes the entire passage of the screens (4,42 → 0,09 ms from the inside) and gives a frame of 2,5–3,2 ms near the;  300 m - nothing.
- **Step 3** nothing changes in the near as planned; with 100 m gives 1,7 ms, with 300 ms, 4,0 ms. All winnings in `GBuffer`: 300 m 11,74 → 7,93 ms.
- **Shadows are not cheaper:** `VSM-rendering` 5,0–5,2 ms any way. The passage rests on the limit of "pairs meshlet - page" ([shadow-blinking](tree-cost.md#interference-shadows-of-vsm-blink)); until it is fixed, the price of shadows and the gain in them is not measured.
- The difference +1,1 ms in the hero's passage between the second and third column - the noise of the moving view, not the price of attenuation.
- Forest from 1 024 fir still costs 17–29 ms frame vs 7,4 ms without fir. The main price is triangles in `GBuffer` (8–12 ms) and shadows; these are the 2 steps and 4.

### Total batch measurement 2026-11-19

Pure `main` on `9909de80f48868874ce27959112758064fa3feb6`, Ryzen, RTX 3080, 2560×1440, regular tracing, GI and VSM, `JIVAT_GPU_PASSES=1`. Five `perf.sh` launches in one `gq quiet` `dd16ef40ea3c` application in order 1, 4, 5, 2, 3. From the start of the first game to the end of the last version, 11 min 42 s CSV, journalism and cadres are in `/mnt/shared/gothic-ai/tree-cost-batch3/runs/batch-20261119T102018Z/`.

For `perf-trees.bench`, a copy of the [`tree-shadow-level`](tree-shadow-level.md#acceptance) set with 1 024 firs A was taken L1–L4 and three baked imposter cards on 49 px from the [`tree-impostor`](tree-impostor.md).  1 is silent, 2 — `JIVAT_SHADOW_LEVELS=0`, 3 — `JIVAT_IMPOSTORS=0`, 4 – both switches. The 4 variant returns the GLB shadow selection by picture level and removes the imposter. Selection of blocklets on the page and the code of the cluster hierarchy are common to all variants.

Scene - average time GPU.  [price-test](tree-cost.md#video-card-time) took control of `C` for each species (4,8–5,2 ms standing, 6,93 ms on corrected passage) and its breakdown of passes. About 7,4 ms in [prior-to-component](#the-total-measurement-of-1-steps-and-3) corresponds to the frame interval without a forest near. We estimate the plan's protection by time GPU. The reference point for the noise of the frame time on standing views is 0,1–0,2 ms, in the passage the spread is higher.

| Type | 1. All inclusive, Ms | 2. No shadow level | 3. Without an imposter | 4. Both off | Change of change 4 → 1 | Controlling `C` | The price of the forest, 1 − `C` |
|---|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 18,51 | 23,46 | 20,06 | 20,80 | −2,28 | 4,90 | +13,62 |
|  30 m | 10,20 | 15,69 | 11,25 | 15,27 | −5,07 | 4,88 | +5,32 |
| With 100 m | 9,47 | 13,88 | 9,98 | 13,53 | −4,07 | 5,15 | +4,32 |
|  300 m | 6,91 | 8,79 | 7,62 | 8,77 | −1,86 | 4,80 | +2,10 |
| The hero's passage | 19,51 | 23,34 | 20,71 | 23,25 | −3,74 | 6,93 | +12,58 |

In the cells below, the 1 variant / variant 4. Duration of GPU in ms GI include `GI-*` and `Irradiance`, HiZ — `HiZ-occluders` and `HiZ-mip`. `triangles` counts all the passages Vulkan. `JIVAT_VSM_STATS=frames` the same for all four forest options and adds a passageway `VSM-frame-stats`. Demand peaks and renderings by sample frames are matched to CSV on this aisle.

| Passage or counter | Inside the forest |  30 m | With 100 m |  300 m | The hero's passage |
|---|---:|---:|---:|---:|---:|
| `GBuffer` | 6,926 / 7,206 | 4,184 / 4,405 | 3,296 / 3,199 | 2,021 / 2,235 | 7,347 / 8,218 |
| `VSM-rendering` | 4,666 / 6,339 | 1,225 / 5,585 | 1,060 / 4,613 | 1,241 / 2,326 | 3,576 / 6,018 |
| `VSM-visibility` | 0,330 / 0,347 | 0,275 / 0,273 | 0,295 / 0,333 | 0,341 / 0,351 | 0,293 / 0,329 |
| `VSM-pages` | 0,097 / 0,102 | 0,095 / 0,099 | 0,092 / 0,095 | 0,115 / 0,119 | 0,146 / 0,151 |
| `VSM-pages-alloc` | 0,029 / 0,031 | 0,030 / 0,032 | 0,032 / 0,033 | 0,033 / 0,034 | 0,032 / 0,034 |
| `VSM-pages-epipolar` | 0,022 / 0,024 | 0,023 / 0,024 | 0,023 / 0,024 | 0,023 / 0,023 | 0,024 / 0,025 |
| `VSM-epipolar-fog` | 0,035 / 0,034 | 0,028 / 0,030 | 0,028 / 0,036 | 0,029 / 0,032 | 0,031 / 0,032 |
| `VSM-frame-stats` | 0,004 / 0,004 | 0,004 / 0,004 | 0,004 / 0,005 | 0,007 / 0,004 | 0,005 / 0,010 |
| `DirectSunLight-VSM` | 0,634 / 0,650 | 0,459 / 0,485 | 0,367 / 0,394 | 0,313 / 0,328 | 0,610 / 0,618 |
| `Visibility` | 0,078 / 0,081 | 0,064 / 0,055 | 0,043 / 0,040 | 0,042 / 0,064 | 0,112 / 0,089 |
| HiZ | 0,14 / 0,11 | 0,14 / 0,27 | 0,11 / 0,11 | 0,13 / 0,14 | 0,21 / 0,18 |
| GI | 2,76 / 2,81 | 1,09 / 1,45 | 1,35 / 1,72 | 0,77 / 0,97 | 3,55 / 3,84 |
| Triangles, millions | 32,41 / 37,22 | 12,59 / 25,79 | 10,37 / 21,10 | 7,77 / 11,90 | 20,36 / 28,92 |
| Peak demand for pairs VSM | 394 173 / 1 045 654 | 76 594 / 512 811 | 62 341 / 328 989 | 82 402 / 153 476 | 312 246 / 776 568 |
| Peak of painted pairs VSM | 394 173 / 509 083 | 76 594 / 384 928 | 62 341 / 328 989 | 82 402 / 153 476 | 312 246 / 523 567 |

**Market.** Option 5 — `perf-market`, working set `working-34`. Control of `77e7bfd1e40264c5aa5d82d44183514aa6fd933f` from `perf-20261116T121503Z-26807/market`. The average of four types of personnel, MS.

| Metric | Control, 4 060 personnel | Option 5, 3 778 frames | Difference |
|---|---:|---:|---:|
| Frame GPU | 4,0755 | 5,6460 | +1,5704 |
| Frame interval | 7,8775 | 8,4680 | +0,5906 |
| `GBuffer` | 0,1293 | 0,3599 | +0,2306 |
| `Visibility` | 0,0166 | 0,0273 | +0,0107 |
| `VSM-rendering` | 0,1685 | 0,4319 | +0,2634 |
| `VSM-visibility` | 0,0619 | 0,2369 | +0,1749 |
| `VSM-pages` | 0,1710 | 0,2155 | +0,0445 |
| `VSM-pages-alloc` | 0,0301 | 0,0325 | +0,0024 |
| `VSM-pages-epipolar` | 0,0220 | 0,0256 | +0,0036 |
| `VSM-epipolar-fog` | 0,0183 | 0,0179 | −0,0004 |

- **Your level of shadow** with the enabled imposter saved 1,88–5,49 ms of the frame GPU (2 → 1), of which 1,12–4,50 ms on the label `VSM-rendering`. Without an imposter, `VSM-rendering` won 1,00–4,20 ms. With its 1 level, demand is fully mapped across all five species, peaking at 75,2% from the limit 524 288. The 2 and 4 variants cast pairs from the inside, with 30 m and on the aisle, so their time reflects working with a limited set of shadows.
- **imposter** with 300 m, the 491 card is displayed in the frame and the 0,69 million triangles are shot in both pairs.  GPU frame with the shadow level turned on is cheaper at 0,72 ms (3 → 1), `GBuffer` - at 0,25 ms. With the shadow level off, the frame difference is +0,02 ms (4 → 2), within the noise range. On other types, the counter of the cards is zero, and the difference between the launches places exceeds the noise reference point. These differences in the winnings of the imposter are not included.
- **Fence.** Forests are laid in +4 ms only with 300 m. Inside the largest gap with the target, +13,62 ms at limit +4. `GBuffer` adds from +1,09 ms with 300 ms to +6,18 ms in the aisle where exceeding the +2,5 ms limit is greatest. With 100 m, the excess of +0,11 ms fits into the noise. `VSM-rendering` over-control is +0,61–0,87 ms on external standing views, +4,37 ms on the inside and +3,12 ms on the aisle. The sum of `VSM-*` labels without diagnosis adds +1,06 ms with 30 m at the boundary of +1 ms and +0,83–0,87 ms with 100 and 300 m. Nearest Largest Article Beyond Control — `GBuffer`.
- **Cluster recording, 32 → 48 byte.**  `VSM-visibility` market has grown significantly - by 0,1749 ms (3,8 times).  `Visibility` supplement was 0,0107 ms. The repeatability of individual market passes was not measured.  `working-34` is loaded in the new run, it was not in control. The base has grown from 473 502 to 535 026 triangles a triangle counter of all passes - from 0,68 to 1,79 million in the frame. The game did not report the loading of cluster graphs on the market. The comparison shows the price of the whole scene, the price of the enlarged recording is not separately determined. [Duty #1598](https://github.com/kaifaty/GothicAI/issues/1598).

### Total step measurement 3, 2026-11-20

Pure `main` on `2d12a27270b9898594411d80d396c76a74034d4d`, Ryzen, RTX 3080, Vulkan, 2560×1440, standard tracing, GI and VSM. Three `perf-trees.bench` runs via `perf.sh` with `JIVAT_GPU_PASSES=1` and `JIVAT_VSM_STATS=frames` in one `gq quiet` `adda8127cfdd` application, order 1 → 3 → 2. From the start of the first version to the completion of the last 8 min 16 s CSV, journalism and cadres are in `/mnt/shared/gothic-ai/tree-cost-step3/runs/step3-20261119T222001Z/`.

Forest copied from `~/gothic-ai/tree-cost-batch3/forest/` to Ryzen and checked sums. It is the same `tree-shadow-level` set with 1 024 firs A, L1–L4, its shadow level and baked imposter on the 49 px.  `JIVAT_TREE_BOUGH_LOD` pilot switched off normally. Variant 1 omittedly 3and 3b.  2 variant with `JIVAT_HIZ_HISTORY=0` leaves 3.  3 with `JIVAT_HIZ_PRECISE=0 JIVAT_HIZ_HISTORY=0` returns to step 3.

Scene - average time GPU.  `C` control and breakdown of its passes are taken from [price-test](tree-cost.md#video-card-time), as in the 19 batch of November. The reference point for the noise of the frame on standing views is 0,1–0,2 ms, the spread on the passage is higher. A negative change means an acceleration. Differences counted to rounding.

| Type | 1. All inclusive, Ms | 2. Only 3ah, ms | 3. Up to step 3, ms | 3?, 3 → 2 | 3b, 2 → 1 | Step 3, 3 → 1 | Controlling `C` | The price of the forest, 1 − `C` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 16,29 | 20,57 | 21,20 | −0,63 | −4,28 | −4,91 | 4,90 | +11,39 |
|  30 m | 10,20 | 11,57 | 11,56 | +0,01 | −1,38 | −1,36 | 4,88 | +5,31 |
| With 100 m | 9,11 | 9,87 | 10,55 | −0,68 | −0,75 | −1,43 | 5,15 | +3,97 |
|  300 m | 7,02 | 7,61 | 7,59 | +0,02 | −0,59 | −0,57 | 4,80 | +2,22 |
| The hero's passage | 16,94 | 20,77 | 21,75 | −0,98 | −3,84 | −4,81 | 6,93 | +10,00 |

In the cells below, the option 1 / 2 / 3. Duration of GPU in ms. HiZ join `HiZ-occluders` and `HiZ-mip`, GI - tags `GI-*` and `Irradiance`. `triangles` — average of all completed passes Vulkan. For VSM, the demand and rendering in the measured frames gave the same peak in each cell. Visibility meters averaged per frame. Lines `hiz_history_*` optionally 1, `main_*` the list after the main type of cut-off, before 3b.

| Passage or counter | Inside the forest |  30 m | With 100 m |  300 m | The hero's passage |
|---|---:|---:|---:|---:|---:|
| `GBuffer` | 3,778 / 7,877 / 8,654 | 3,182 / 4,938 / 5,140 | 2,394 / 3,267 / 3,822 | 1,914 / 2,292 / 2,443 | 4,133 / 8,220 / 8,277 |
| `VSM-rendering` | 4,697 / 5,260 / 5,177 | 1,243 / 1,376 / 1,351 | 1,086 / 1,159 / 1,143 | 1,275 / 1,319 / 1,301 | 3,660 / 3,798 / 3,736 |
| `VSM-visibility` | 0,333 / 0,365 / 0,362 | 0,277 / 0,300 / 0,294 | 0,299 / 0,317 / 0,312 | 0,326 / 0,352 / 0,327 | 0,359 / 0,318 / 0,308 |
| `VSM-pages` | 0,134 / 0,108 / 0,108 | 0,136 / 0,107 / 0,105 | 0,134 / 0,103 / 0,102 | 0,194 / 0,128 / 0,160 | 0,237 / 0,156 / 0,153 |
| `VSM-pages-alloc` | 0,029 / 0,032 / 0,031 | 0,031 / 0,033 / 0,032 | 0,032 / 0,034 / 0,034 | 0,033 / 0,046 / 0,034 | 0,033 / 0,034 / 0,033 |
| `VSM-pages-epipolar` | 0,023 / 0,024 / 0,024 | 0,023 / 0,025 / 0,024 | 0,024 / 0,025 / 0,025 | 0,023 / 0,031 / 0,025 | 0,024 / 0,025 / 0,024 |
| `VSM-epipolar-fog` | 0,018 / 0,020 / 0,017 | 0,018 / 0,019 / 0,018 | 0,016 / 0,017 / 0,017 | 0,017 / 0,017 / 0,019 | 0,017 / 0,019 / 0,019 |
| `VSM-frame-stats` | 0,005 / 0,004 / 0,004 | 0,004 / 0,004 / 0,004 | 0,004 / 0,004 / 0,005 | 0,004 / 0,005 / 0,004 | 0,010 / 0,014 / 0,009 |
| `DirectSunLight-VSM` | 0,618 / 0,672 / 0,688 | 0,458 / 0,504 / 0,527 | 0,373 / 0,395 / 0,388 | 0,320 / 0,331 / 0,328 | 0,599 / 0,621 / 0,613 |
| `Visibility` | 0,086 / 0,076 / 0,096 | 0,056 / 0,058 / 0,076 | 0,042 / 0,046 / 0,047 | 0,043 / 0,045 / 0,046 | 0,109 / 0,102 / 0,103 |
| `Visibility-stats` | 0,027 / 0,026 / 0,036 | 0,027 / 0,025 / 0,025 | 0,025 / 0,025 / 0,025 | 0,024 / 0,024 / 0,024 | 0,030 / 0,028 / 0,030 |
| `HiZ-occluders` | 0,077 / 0,085 / 0,085 | 0,085 / 0,126 / 0,091 | 0,088 / 0,092 / 0,092 | 0,113 / 0,109 / 0,107 | 0,108 / 0,119 / 0,118 |
| `HiZ-mip` | 0,023 / 0,023 / 0,029 | 0,029 / 0,076 / 0,023 | 0,023 / 0,023 / 0,022 | 0,025 / 0,024 / 0,022 | 0,053 / 0,054 / 0,049 |
| HiZ | 0,101 / 0,107 / 0,114 | 0,114 / 0,202 / 0,113 | 0,111 / 0,115 / 0,115 | 0,138 / 0,133 / 0,129 | 0,160 / 0,174 / 0,168 |
| GI | 2,386 / 2,885 / 2,639 | 0,997 / 1,190 / 1,402 | 1,205 / 1,424 / 1,612 | 0,711 / 0,880 / 0,828 | 2,829 / 3,572 / 4,618 |
| `HiZ-history-seeds` | 0,002 / — / — | 0,003 / — / — | 0,001 / — / — | 0,003 / — / — | 0,002 / — / — |
| `HiZ-history-pack-seeds` | 0,032 / — / — | 0,036 / — / — | 0,025 / — / — | 0,022 / — / — | 0,030 / — / — |
| `HiZ-history-depth` | 1,211 / — / — | 0,955 / — / — | 0,460 / — / — | 0,180 / — / — | 1,138 / — / — |
| `HiZ-history-mip` | 0,242 / — / — | 0,216 / — / — | 0,041 / — / — | 0,025 / — / — | 0,247 / — / — |
| `HiZ-history-retest` | 0,014 / — / — | 0,016 / — / — | 0,020 / — / — | 0,010 / — / — | 0,015 / — / — |
| `HiZ-history-pack-final` | 0,037 / — / — | 0,038 / — / — | 0,121 / — / — | 0,025 / — / — | 0,032 / — / — |
| `HiZ-history-owners` | 0,302 / — / — | 0,262 / — / — | 0,278 / — / — | 0,070 / — / — | 0,314 / — / — |
| `triangles`, million | 27,81 / 32,40 / 32,41 | 12,98 / 12,11 / 12,59 | 9,01 / 9,53 / 10,38 | 7,33 / 7,47 / 7,77 | 18,42 / 20,48 / 20,38 |
| Peak demand and drawn pairs VSM | 396 622 / 394 048 / 393 629 | 76 767 / 76 388 / 76 791 | 65 324 / 62 254 / 62 155 | 82 299 / 82 271 / 82 628 | 317 899 / 311 997 / 310 657 |
| `main_clusters` | 5 319 / 5 320 / 5 380 | 6 174 / 6 174 / 6 242 | 6 431 / 6 431 / 6 760 | 16 789 / 16 790 / 16 948 | 4 395 / 4 399 / 4 548 |
| `main_meshlets` | 280 415 / 280 418 / 280 508 | 176 988 / 176 988 / 186 317 | 147 728 / 147 728 / 164 230 | 110 563 / 110 577 / 116 430 | 163 980 / 163 825 / 162 278 |
| `main_canopy_clusters` | 763 / 763 / 763 | 698 / 698 / 719 | 829 / 829 / 923 | 950 / 950 / 997 | 397 / 396 / 384 |
| `main_canopy_meshlets` | 238 031 / 238 031 / 238 031 | 141 661 / 141 661 / 149 851 | 117 892 / 117 892 / 131 785 | 48 827 / 48 827 / 53 421 | 137 489 / 137 277 / 135 665 |
| `hiz_history_early_clusters` | 22 | 653 | 272 | 900 | 24 |
| `hiz_history_early_meshlets` | 8 499 | 53 355 | 12 567 | 3 604 | 7 947 |
| `hiz_history_tested_clusters` | 1 448 | 1 132 | 1 576 | 866 | 715 |
| `hiz_history_rejected_clusters` | 875 | 204 | 344 | 94 | 399 |
| `hiz_history_rejected_meshlets` | 98 179 | 34 296 | 22 011 | 5 747 | 47 395 |

 3 vs 1 variant of 2026-11-19 (`9909de80f`) is more expensive on 2,68 / 1,36 / 1,08 / 0,69 / 2,24 ms in order of table. All four differences on standing views above the noise reference point. The number of triangles of all passages is almost the same – 32,41 / 12,59 / 10,38 / 7,77 / 20,38 against 32,41 / 12,59 / 10,37 / 7,77 / 20,36 million. The four most erect species have grown `GBuffer`. Its increase in five types is +1,73 / +0,96 / +0,53 / +0,42 / +0,93 ms. He's a little bigger on the aisle `GI-Lighting`.

- **3?** saved 0,63 ms from the inside, 0,68 ms from 100 ms and 0,98 ms on the aisle.  0,01 ms with 30 ms and 0,02 ms with 300 ms are all about noise. **3b** cheaper frame on all five views on 4,28 / 1,38 / 0,75 / 0,59 / 3,84 ms in order of the table. The most expensive new label, `HiZ-history-depth`, takes 0,18–1,21 ms. `GBuffer` cheaper at 0,38–4,10 ms. With 100 m, the sum of history tags on 0,08 ms is greater than the gain of `GBuffer`, while the entire frame is cheaper on 0,75 ms.  Vulkan tag times may overlap.
- **Triangles 3b.** The number of triangles of all passes decreased by 4,59 million from the inside at the forecast of saving 3,08 million and by 0,51 million from 100 m at the forecast of 1,02 million. From 30 m, the total re-drawing counter increased by 0,87 million, as expected by calculation. On this view, `GBuffer` saved 1,76 ms, frame - 1,38 ms.  2,05 million shot on the pass, 300 m – 0,14 million. Late points of the flight remain in the calculation of the project.
- **Fence.**  +4 ms are in excess of `C`  300 m (+2,22) and 100 m (+3,97, noise-bound). Biggest gap from inside: +11,39 ms, at 7,39 ms above target.  `GBuffer` surcharge exceeds +2,5 ms from inside (+2,64) and on the pass (+2,97). GI and screens along with history labels add +3,57 / +1,80 / +1,26 / +0,29 / +3,25 ms in order of the table, in +0,5 ms fit 300 m. Inside, the largest item over control is `VSM-rendering` (+4,40 ms at +1 ms). The sum of VSM tags without diagnosis adds +4,69 ms.
- **Clusters for 3in.** After a late check 3b remains 39,6 Percentage of the verified spruce clusters from within and 78,2 per cent 100 m, in respect of amounts `1 − rejected / tested`. Early winners and clusters for which the projection is not built are not included in the denominator. `main_canopy_clusters`  3 → 2 shows 763 → 763 inside and 923 → 829 with 100 m (89,8 %), by crown until late inspection. Profile gives me kroner counters to 3b and late refusal on crowns and wood together. The share of all spruce clusters in the final list of these meters is not calculated.
- **Launching order (amendment 2026-11-20).**  1 was the first, 2 was the third, and the second launch was slower than the first. In and out of the aisle, win 3b confirms. With 30, 100 and 300 m, it is the same size as the place contribution and is not confirmed. The 3 win is rather understated. [Discussion](#launch-order-in-the-application).

### How to get more expensive after 19 November

20 november, three clean points `main`: P1 — `b6d7cf6d5`, P2 — `f67dc2b2f`, P3 — `da702d844`. One `perf-trees.bench` run per point, 8 min 27 with all three in one window application `gq quiet` `ffc475baec22`. Assemblies made via `perf.sh` in three `gq quick` applications, in metadata of all launches `PERF_DIRTY=0`. Raw CSV lies in `/mnt/shared/gothic-ai/tree-cost-drift/runs/drift-20261119T230155Z/`.

Ryzen, RTX 3080, Vulkan, 2560×1440, standard tracing, GI and VSM. In all three launches `JIVAT_HIZ_PRECISE=0`, `JIVAT_HIZ_HISTORY=0`, `JIVAT_GPU_PASSES=1`, `JIVAT_VSM_STATS=frames`. The cut of the crown is left in the normal off state. SHA-256 all 357 files of the forest matched both batches. The base of P1–P3 is the same as that of Z. All 37 353 entries of the A-base manifest matched SHA-256 with the new database, where one definition file was added NPC.

A - 1 variant from 19 November (`9909de80f`), Z - 3 step measurement variant 3 (`2d12a2727`). The numbers A and Z are taken from their CSV. In the tables, the averages for completed measurements, increments are calculated from the values shown with an accuracy of 0,001 ms, so their sum in each row is equal to Z − A. The reference point for the noise of the frame on standing views is 0,1–0,2 ms, the spread on the passage is higher.

**Frame GPU, ms**

| Type | A | P1 | P2 | P3 | Z | A → P1 | P1 → P2 | P2 → P3 | P3 → Z | Z − A |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 18,513 | 18,929 | 19,967 | 21,829 | 21,197 | +0,416 | +1,038 | +1,862 | −0,632 | +2,684 |
|  30 m | 10,203 | 10,306 | 11,049 | 11,422 | 11,560 | +0,103 | +0,743 | +0,373 | +0,138 | +1,357 |
| With 100 m | 9,466 | 9,430 | 10,007 | 10,194 | 10,547 | −0,036 | +0,577 | +0,187 | +0,353 | +1,081 |
|  300 m | 6,906 | 6,981 | 7,228 | 7,424 | 7,594 | +0,075 | +0,247 | +0,196 | +0,170 | +0,688 |
| The hero's passage | 19,510 | 20,148 | 20,402 | 21,028 | 21,750 | +0,638 | +0,254 | +0,626 | +0,722 | +2,240 |

**`GBuffer`, ms**

| Type | A | P1 | P2 | P3 | Z | A → P1 | P1 → P2 | P2 → P3 | P3 → Z | Z − A |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 6,926 | 7,052 | 7,525 | 9,030 | 8,654 | +0,126 | +0,473 | +1,505 | −0,376 | +1,728 |
|  30 m | 4,184 | 4,274 | 4,587 | 4,859 | 5,140 | +0,090 | +0,313 | +0,272 | +0,281 | +0,956 |
| With 100 m | 3,296 | 3,198 | 3,491 | 3,580 | 3,822 | −0,098 | +0,293 | +0,089 | +0,242 | +0,526 |
|  300 m | 2,021 | 2,067 | 2,134 | 2,175 | 2,443 | +0,046 | +0,067 | +0,041 | +0,268 | +0,422 |
| The hero's passage | 7,347 | 7,935 | 7,885 | 8,344 | 8,277 | +0,588 | −0,050 | +0,459 | −0,067 | +0,930 |

**`VSM-rendering`, ms**

| Type | A | P1 | P2 | P3 | Z | A → P1 | P1 → P2 | P2 → P3 | P3 → Z | Z − A |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 4,666 | 4,690 | 5,043 | 5,200 | 5,177 | +0,024 | +0,353 | +0,157 | −0,023 | +0,511 |
|  30 m | 1,225 | 1,227 | 1,335 | 1,359 | 1,351 | +0,002 | +0,108 | +0,024 | −0,008 | +0,126 |
| With 100 m | 1,060 | 1,080 | 1,136 | 1,156 | 1,143 | +0,020 | +0,056 | +0,020 | −0,013 | +0,083 |
|  300 m | 1,241 | 1,245 | 1,295 | 1,315 | 1,301 | +0,004 | +0,050 | +0,020 | −0,014 | +0,060 |
| The hero's passage | 3,576 | 3,620 | 3,789 | 3,814 | 3,736 | +0,044 | +0,169 | +0,025 | −0,078 | +0,160 |

**Triangles of all passages, millions per frame**

| Type | A | P1 | P2 | P3 | Z |
|---|---:|---:|---:|---:|---:|
| Inside the forest | 32,413 | 32,404 | 32,407 | 32,413 | 32,410 |
|  30 m | 12,587 | 12,591 | 12,591 | 12,587 | 12,592 |
| With 100 m | 10,374 | 10,375 | 10,375 | 10,375 | 10,376 |
|  300 m | 7,768 | 7,767 | 7,770 | 7,769 | 7,773 |
| The hero's passage | 20,356 | 20,392 | 20,350 | 20,362 | 20,380 |

** `GBuffer` addition per million triangles, MS.** For each segment, the average number of triangles at its starting point is taken. The spread of this counter on points of one type does not exceed 0,21 %.

| Type | A → P1 | P1 → P2 | P2 → P3 | P3 → Z | A → Z |
|---|---:|---:|---:|---:|---:|
| Inside the forest | +0,004 | +0,015 | +0,046 | −0,012 | +0,053 |
|  30 m | +0,007 | +0,025 | +0,022 | +0,022 | +0,076 |
| With 100 m | −0,009 | +0,028 | +0,009 | +0,023 | +0,051 |
|  300 m | +0,006 | +0,009 | +0,005 | +0,035 | +0,054 |
| The hero's passage | +0,029 | −0,002 | +0,023 | −0,003 | +0,046 |

Between A and Z, four species yield 0,046–0,054 ms per million, with 30 m — 0,076. In the P2 → P3 segment, the ratio drops from 0,046 from the inside to 0,005 from 300 m on P3 → Z change-sign. The approximate proportion between the ends consists of different segments. `triangles` the Vulkan CSV counts all passes and gives `GBuffer` the entire time. The contribution of the vertex stage from these measurements is not separately determined.

**Amendment 2026-11-20.** Conclusion #1637 not confirmed below: this cut does not change the executable bytes of staff shaders.  P1, P2 and P3 were also ranked first, second and third in one application, and the place itself adds time. [Discussion](#launch-order-in-the-application).

**The increase in price is distributed by segments.** On each standing view, the largest increase in `GBuffer` fell on the segment after P1.  P1 `invariant gl_Position` already operates in standard `GBuffer` variants with step off 3.

- **A → P1.** The frame grew on 0,416 ms inside and on 0,638 ms in the aisle. On three external standing views, the change fits into the noise reference, and `GBuffer` on standing views changed to −0,098…+0,126 ms. In this segment 3and 3b Not divided. It also includes the effects of objects #1617.
- **P1 → P2.** The frame grew by 0,247–1,038 ms on all four standing views. Here is the largest increase in `VSM-rendering` for each species (+0,050–0,353 ms standing, +0,169 ms in the aisle). In the segment together the effects of objects #1624 and packing #1635.
- **P2 → P3, #1637 (`da702d844`), croon-cut.** The largest jump inside the forest, +1,862 ms frame at +1,505 ms in `GBuffer`. With 30 m, the frame grew at 0,373 ms, in aisle at 0,626 ms, with 100 and 300 m gains within the noise reference. The Diff of the merger in `Jivat/shader` changed `materials/main.vert`, `materials/main.frag`, `materials/visibility_pass.comp`, `hiz/hiz_history_classify.comp`.  `materials/` added `tree_bough_buffer.comp`, `tree_bough_cards.glsl`, `tree_bough_cut.glsl`, `tree_bough_cut_test.comp`, `tree_bough_expand.comp`, `tree_bough_vertex.glsl`, `tree_bough_visibility.glsl`.
- **P3 → Z, #1639 (`27ce76fa8`), grass-sampling.** The frame from the inside fell in price on 0,632 ms, with 100 m grew on 0,353 ms. In all three appearances, `GBuffer` grew by 0,242–0,281 ms. In the aisle, the frame grew at 0,722 ms with the growth of `GI-Lighting` at 0,884 ms. The merger diffuser changes `materials/main.frag`, `scene.glsl` and `grass/{grass_common,grass_cover,grass_ground,grass_layers,grass_track}.glsl`. The new `probePaint` is part of a conventional fragmented landscape.

### Launch order in the application

20 november, after [#1652](https://github.com/kaifaty/GothicAI/pull/1652). The two sections above read with this amendment.

**The reason is the heating of the video card** ([analysis](../../compute/2026-11-20-gpu-warmup/README.md)).  80 from the heavy scene RTX 3080 reaches the heat limit and reduces the temperature of the environment  SM frequency from 1832 to 1600–1700 MHz, and the place in the application itself has nothing to do with it. With [#1670](https://github.com/kaifaty/GothicAI/pull/1670), the test bench writes a frequency log and warms up the map before the first measurement. After warming up, there is a slide of about 1,4 % of the frequency per launch.

**Second launch slower than first launch.** #1652 removed the same two binary options in two applications, in direct and reverse order ([off-scheme](tree-bough-lod.md#the-price-of-the-circuit-off)). Both binarys have second launches slower than the first in all five types. The place contribution below is the average of two "second place minus first" differences of one binary, the difference between applications in it is reduced. That difference is no more than 0,12 ms. Third place these applications were not removed.

| Type | Frame GPU, ms | `GBuffer`, ms |
|---|---:|---:|
| Inside the forest | +0,57 | −0,23 |
|  30 m | +0,83 | +0,34 |
| With 100 m | +0,43 | +0,14 |
|  300 m | +0,26 | +0,03 |
| The hero's passage | +0,43 | 0,00 |

The contribution of space on all types is greater than the previous reference point for noise 0,1–0,2 ms. The difference between two options from one application without reverse order contains it in its entirety.  2026-11-19 was in the order of 1, 4, 5, 2, 3, and its differences contain it, too.

**Cost-seeking.** P1 → P2 — transition from first place to second. With 30 and 300 m and on the aisle, the increase is no more than the contribution of space, with 100 m it is more at 0,14 ms, from the inside - at 0,47 ms. Bridging SPIR-V in #1652 showed what #1637 and #1644 do not change the performances bytes of regular shaders, so the cut of the crown in the jump P2 → P3 is not to blame. The jump from the inside, +1,505 ms `GBuffer`, remains unexplained: `GBuffer` from the inside out of the application is not growing. The price of the standard path added #1649, joint with the imposter, poured after Z. #1652 put it away. In two orders of magnitude from the inside, the frame fell in price by 1,29 ms, and `GBuffer` - by 1,19 ms, to 7,89 ms.  P2 had a 7,53 ms.

**Step measurement 3.** It was fine 1 → 3 → 2. Variant 1 first, the option 2 - third, so the difference 2 − 1ie, the winning 3b Contains a third place contribution against the first place. If each subsequent launch is slower, this contribution is no less than the contribution of the second place.

- In and out of the aisle, win 3b 4,28 and 3,84 ms, much more than that contribution.
- With 30, 100 and 300 m gain – 1,38 / 0,75 / 0,59 ms a contribution of one second place - 0,83 / 0,43 / 0,26 ms. Outside win 3b unconfirmed.
- Winning 3a. the difference of option 3 second place 2 third. He's more understated.

### Reuse of history tables HiZ, 2026-11-23

When adding or removing the meslets, `DrawCommands::commit` marks the history for reassembly. The command table describes blocks by 128 slugs. If the command capacity has changed within the same block, the table may remain the same. The second table is defined entirely by the first. The variant stores the last loaded command table in its instance `DrawCommands`. When all fields are exactly matched, it skips building a block list and sending both buffers. Checking the capacity of working buffers is performed at each reassembly.

**Diagnosis on Ryzen.** The algorithm independently built both tables for each reassembly. In four windows, the number of times when only the teams or only the blocks matched is zero.

| Window | Re-assembly | Both tables are the same | Bytes of re-sending | Buffer pairs read from GPU |
|---|---:|---:|---:|---:|
| Forest, first entrance | 166 | 125 | 11 452 000 | 33 |
| The hero's passage, first | 22 | 22 | 2 020 128 | 4 |
| Forest, re-entry | 17 | 17 | 1 561 008 | 4 |
| Hero's passing, repeat | 21 | 21 | 1 928 304 | 4 |

On both passes, adding and releasing clusters never moved the team across the block boundary. One extra pair sending was 91 824 byte. The decision to reuse coincided with the byte benchmark for all 226 reassemblies in these windows. Selective reading of 45 pairs of real GPU buffers gave 4 125 056 bytes without discrepancies. Pixel comparison of the image was not included in this experience.

**Quiet A/B.** Ryzen 3950X, RTX 3080, 1 024  Vulkan IMMEDIATE, 1280×720 → 2560×1440 TAAU,  GI, wind and two-phase cut-off. A is the original reassembly, B is the reuse. Procedure A1, B1, B2, A2. Each process has its first and second entry. Standing windows lasted 8 and 3,5 s, both passes of the hero - on 9 s the help of the silk. Between the four launches, the position spread at the end of the route did not exceed 5 cm. The GPU reference and verification reading were performed in a separate diagnostic run.  A/B collected the personnel profile and the duration of the preparation of tables. Frame time – the interval between the beginnings of adjacent frames of one window. P95 calculated by the personnel of both launches of the variant. The last columns show the difference in P95 separately for each pair, in milliseconds. A negative difference means acceleration.

| Window | Footage A / B | P95 Ah, miss | P95 B, ms | B − Ah, miss | B1 − A1, ms | B2 − A2, ms |
|---|---:|---:|---:|---:|---:|---:|
| Forest, first entrance | 1 157 / 1 146 | 16,920 | 16,774 | −0,146 | +0,353 | −0,558 |
| The hero's passage, first | 1 448 / 1 428 | 14,293 | 14,187 | −0,106 | +0,183 | −0,089 |
| Forest, re-entry | 527 / 525 | 16,067 | 14,725 | **−1,342** | −1,275 | −1,509 |
| Hero's passing, repeat | 1 419 / 1 428 | 15,087 | 13,997 | **−1,090** | −1,082 | −1,132 |

In the B re-windows, all 31 re-assembly in the forest and 49 on the aisle did not send. Median CPU time of the training site itself fell from 100,1 to 0,7 μs in the forest and from 91,4 to 0,8 μs on the aisle. P95  CPU recording decreased from 6,62 to 3,73 ms and from 6,51 to 4,18 ms. P95  GPU moved to −0,035 and −0,041 ms. Timers show where the difference is visible, but do not distinguish between internal driver expectations.

The full frame win was reproduced in both pairs on the second visit. On the first visit, the difference changes the sign. The test bench worked with free frequency GPU, the average windows were 1 667–1 852 MHz. For the evaluation of the first entry of this series is not enough. In the repass to the target 8 ms remains about 6 ms, inside the forest – 6,7 ms.

Control and candidate are assembled on the same bench base from `dcd1949bd`, with staff shaders from the previous series. The only differences in `Jivat/common` before the measurement meters are the two `drawcommands` files of this edit. Other experimental editing of landscape descriptors in A/B was not included in the study.  `5f04e20f4dd8` Quiet Application Takes 288,94 with Diagnostics and Archiving. Profiles, scripts, diagnostic code and patch are stored in `/mnt/shared/gothic-ai/hiz-command-reuse-20261123/result/`, parsing is in the next folder `analysis/`.

### Cutting off triangles of needles on the boundaries of the sun page, 2026-11-23

A virtual shadow map feeds a snag on every atlas entry that touches its boundary. The variant uses four standard distances to the edges of the recording after deformation by the wind. For each vertex, he remembers a four-bit mask of negative distances. A common bit at three vertices means that the triangle is entirely outside one edge. In a mesh shader, such a triangle gets `gl_CullPrimitiveEXT`. The rule is valid on sun pages for alpha-test geometry with a flag `BK_CROWN`. It also applies to rectangles of combined pages. The cost of calling a mesh shader and processing its tops is maintained.

**One-frame check.** Ryzen 3950X, RTX 3080, 1 024 spruce, normal wind and GI, history of HiZ with table reuse, TAAU 1280×720 → 2560×1440. Independent staff and modified shaders drew two atlases with one list of pages and one commands of one game tick. Each test compared all 8192×8192 depth texels. The third drawing considered needle triangles that had passed the previous cut-off in orientation, and additional refusals on the boundaries. The time of these renderings in A/B is not included.

| Type | Staffing vetted | Handing triangles needles to sunny pages per frame | Additionally cut off-screen | Share | Differences in depth / checked by the Texels |
|---|---:|---:|---:|---:|---:|
| Inside the woods | 8 | 14 355 803 | 9 068 710 | 63,17 % | 0 / 536 870 912 |
| The hero's passage | 11 | 10 122 063 | 7 169 166 | 70,83 % | 0 / 738 197 504 |

Share weighted by the number of servings in each frame. One triangle, filed in several records, is accounted for in each.  89 807 844 Texels Were Filled with Geometry. The check covered the depth of the atlas. The final color of the frame was not separately compared.

**Time for time Ryzen.** Same binary and one scene, order A1, B1, B2, A2. The only difference between the modes is the four variants of the shadow shadow shadower. Same GPU tags measured `VSM-rendering` in all four launches. Full-frame comparison of atlases and triangle counters worked only in diagnostics. Standing windows of the first and re-entry lasted 6,5 and 3,5 s, each pass of the hero - 7,5 s The largest coordinate difference between the ends of the same route is 5,48 cm. The average GPU frequencies on the windows varied from 1 682 to 1 888 MHz.

All the time, ms. P95 the full frame is calculated by the intervals between the beginnings of the adjacent frames inside each window. For the combined P95 combined initial intervals of two launches of the variant. The last columns show individual pairs where a negative difference means acceleration.

| Window | Footage A / B | P95 full-frame A → B | B − A | B1 − A1 / B2 − A2 | P95 VSM-rendering A → B | B1 − A1 / B2 − A2 for VSM |
|---|---:|---:|---:|---:|---:|---:|
| Forest, first entrance | 944 / 970 | 17,297 → 16,939 | −0,358 | −0,630 / +0,007 | 4,547 → 4,003 | −0,293 / −0,531 |
| The hero's passage, first | 1 261 / 1 295 | 13,596 → 13,049 | −0,548 | +0,044 / −0,776 | 3,838 → 3,459 | −0,264 / −0,385 |
| Forest, re-entry | 555 / 563 | 14,332 → 13,650 | −0,683 | −0,614 / −0,661 | 4,583 → 4,139 | −0,158 / −0,448 |
| Hero's passing, repeat | 1 269 / 1 280 | 13,222 → 12,958 | −0,265 | +0,051 / −0,413 | 3,921 → 3,518 | −0,146 / −0,450 |

Rasterization of the atlas accelerated in both pairs in all four windows. The full shot win was confirmed in both pairs at the re-entry into the forest. At the first input and in motion, the combined P95 also decreased, but on one of the pairs the result is about zero or differs in sign. In the budget of the hero passage reproducible savings are not yet laid.

For comparison, a poster build of previous experience was used with the HiZ edit included from #1738. For standard and modified variants of object and transition shaders (slot and bindless) after deletion of debugging information SPIR-V when assembled by one compiler from bench source and from the corresponding state of this branch coincided. Executed on Ryzen modules passed `spirv-val`.

Quiet test bench took over **253,12 with**. This is the technical start time before the game (1,66 s `971fd13b83e9`) and successful diagnosis of c A/B and archiving (251,45 s, `55928d92dba0`). After the technical start, the original set of firs from the archive was restored, the checksum of the placement and the contents of the catalog were checked. Both CPU preparations totaled 9,70 s Frame and GPU profiles, scripts, module checksums, reconciliation code and shader patch are in `/mnt/shared/gothic-ai/sun-page-cull-20261123/result/`, parsing output is in `analysis/analysis.txt` near. Local copy of this experience — `.bench-out/page-cull/`.

### Can I miss the material of transparent needles, 2026-11-23

After [#1740](https://github.com/kaifaty/GothicAI/pull/1740) two saved runs of the modified version are re-disassembled B1 and B2. The cost of GBuffer includes both sections with this label in each frame and all scene materials. P95 counted by the combined frames of each window. The full frame is measured from the beginning of one frame to the beginning of the next in the same window.

| Scene | Staffing | P95 frame, ms | P95 GBuffer, ms | P95 solar atlas drawings, MS |
|---|---:|---:|---:|---:|
| Forest, first entrance | 970 | 16,939 | 3,058 | 4,003 |
| Forest, again | 563 | 13,650 | 3,216 | 4,139 |
| The hero's passage, first | 1 295 | 13,049 | 3,271 | 3,459 |
| The hero's passing, again | 1 280 | 12,958 | 3,365 | 3,518 |

In [shader](../../../Jivat/shader/materials/main.frag), the value of transparency is already available after albedo sampling. Then the shader calculates normal, surface parameters and movement. The staff coverage test is standing after them. This order is confirmed in the locally assembled and verified SPIR-V variant `main_obj_g_at_orm_hist_bindless`. Normal and ORM textures assigned to `OWN_TREE_FIR_BOUGHS` material in test bench arrangement.

To assess the coverage, a near-range model with 38 745 needle triangles and its standard BC3 texture were taken 2048×2048. A million points are distributed evenly over the surface area of triangles in the model space, seed 1740. At each point, a bilinear sample is made from a mip recorded in DDS. To evaluate the block, three more points per texel to the right and down are taken. Only blocks lying entirely inside a UV triangle are taken into account.

| Mip texture |  2×2 blocks in a triangle | In all four points, alpha is strictly zero | All four points are alpha below 0,5 |
|---:|---:|---:|---:|
| 0 | 982 045 | 45,65 % | 55,57 % |
| 1 | 964 365 | 41,44 % | 53,82 % |
| 2 | 929 361 | 35,58 % | 51,05 % |
| 3 | 861 804 | 26,40 % | 45,96 % |

The screen fraction depends on the orientation of the branch, filtration, selected crown detail and depth.  GPU fragment groups are oriented around the screen. Therefore, the percentage of the table cannot be multiplied by the cost of the passage or frame.

**Next experience.** In the existing GBuffer pass, check the early output for fully transparent 2×2 groups on the needles. Mixed groups leave the standard computation to keep the neighbors needed for derivatives. Decide on the same coating as the current shader, including phase TAA. Diagnosis should count completely discarded and mixed screen groups among the really evoked needle groups and compare in one frame depth, albedo, normal, ORM, motion vector and the identity of the owner of the history. Check the stationary camera, motion, crown edges and several wind phases and TAA. Quiet window plan – one check and four A/B/B/A passes on both scenes, totaling up to 5 minutes. When the exits diverge, interrupt until the speed is measured. In the time runs, turn off the counters and reconciliation. Winnings count on P95 full frame in both pairs. [Groups of fragments and derivatives in the specification Vulkan](https://docs.vulkan.org/spec/latest/chapters/shaders.html)

The first entry requires separate analysis CPU. All 49 frames from the top 5 % recorded assembly TLAS. All such assemblies of 325 on 970 frames. In these slow frames, the median CPU command preparation was 10,03 ms at 3,17 ms across the window. Median time in the RT — 0,83 ms. In all three other windows, the assemblies counter is zero. The largest shift within team training was the CPU (`encode_main`) main pass: the median 8,10 ms in these 49 frames and 2,60 ms throughout the first input. This is the next section for detailing on calls. The effect of early needle testing has not yet been measured.

The original profiles lie in `/mnt/shared/gothic-ai/sun-page-cull-20261123/result/{b1,b2}/`. Scripts parsing, tables and checksums of input assets lie in `/mnt/shared/gothic-ai/sun-page-cull-20261123/analysis/alpha-coverage/`.

### Checking the early dropout of transparent needles on RTX 3080, 2026-11-23

In three versions of the fragmentary shader GBuffer (common needles, transition and branch cards), early exit is allowed to crowns with a flag `BK_CROWN`. After reading the albedo, each fragment calculates a regular coverage check. Two exchanges between horizontal and vertical neighbors show whether anyone in the screen group has passed the test 2×2. With a fully transparent group, the shader completes the work before calculating normal, ORM and movement. In mixed groups, the shader passes the usual path.  [#1740](https://github.com/kaifaty/GothicAI/pull/1740) solar shadows included in control and variant.

**Picture and scope of work.** In one frame, independent staff and modified shaders received the same commands, wind phase and TAA and the same initial depth. Each of the 1280×720 pixels compared depth, albedo, encoded normal, ORM, movement and ID history holder. An additional pass with counters measured groups of fragments before recording GBuffer. It is separated from the reconciliation and from the measurement of time.

| Scene | Staffing vetted | Transparent / all groups on average per frame | Share | Pixels with differences |
|---|---:|---:|---:|---:|
| Inside the woods | 7 | 7,33 / 16,26 million | 45,06 % | 0 |
| The hero's passage | 10 | 6,16 / 13,55 million | 45,48 % | 0 |

The group is counted once on the call of the shader group when drawing geometry. One area of the screen can be covered by different triangles. Shares refer to calls with diagnostic meters. They don’t define the amount of GPU time that can be saved.

**Quiet A/B/B/A.** Ryzen 3950X and RTX 3080, 1 024 ate wind, GI, HiZ with history, TAAU 1280×720 → 2560×1440. Both versions used a single executable file; in the changed catalog, only the shaders of the experiment were replaced. Reassembled control modules of all six combinations of geometry and texture binding matched the standard after debugging information was removed. Early dropout and counter modules passed `spirv-val`. In four runs of time counters and additional drawing are turned off. P95 it is calculated by combined intervals within each scene. The last two columns show the stability of the result in terms of the order of run and the cost of the pass itself.

| Scene | Footage A / B | P95 full frame A → B, MS | Δ, ms | Δ in pairs B1−A1 / B2−A2, ms | P95 GBuffer A → B, ms |
|---|---:|---:|---:|---:|---:|
| Forest, first entrance | 948 / 963 | 17,854 → 16,926 | −0,927 | −1,509 / −0,025 | 3,127 → 3,054 |
| Forest, again | 570 / 553 | 13,375 → 13,878 | +0,503 | +1,451 / −0,507 | 3,292 → 3,100 |
| The hero's passage, first | 1 311 / 1 287 | 12,841 → 13,148 | +0,307 | +1,044 / −0,124 | 3,256 → 3,241 |
| The hero's passing, again | 1 306 / 1 274 | 12,875 → 13,118 | +0,243 | +1,395 / −0,295 | 3,276 → 3,312 |

At the first input, the combined P95 improved by 0,927 ms, in the second pair the difference was 0,025 ms. In the heated forest and on the route, the couple gave different signs. First pair GPU on the route worked at different frequencies, especially when passing again (average 1802 MHz A1 and 1712 MHz B1). The position of the hero between runs differed maximum on 5,48 cm. Data does not confirm reproducible full frame win. Staff shader retained.

Quiet test bench occupied by 250,09 with archiving. Two preparatory CPU applications took another 10,64 s, including a fix to the location of the insertion of the diagnosis. Total 260,73 with resources Ryzen. Profiles, logs, scripts and shaders are stored in `/mnt/shared/gothic-ai/fir-alpha-quad-20261123/result/`, the final table and parsing script are stored in the adjacent folder `analysis/`.

### First Entry into the Forest: What CPU Calls Take When Recording Commands, 2026-11-23

One diagnostic run Ryzen 3950X / RTX 3080. In the 1 024 scene, the spruce, the regular GI, the wind, the history of HiZ and the sunshades from the #1740, TAAU 1280×720 → 2560×1440. The location and route coincided with a quiet run of transparent needles check. Staff shaders used. In the bench assembly, the duration of 28 main pass calls, processor render flow time and embedded engine calls were measured and Vulkan. Each recording is matched to exactly one shot attempt on a monotonous clock.  GPU profile checks for no experimental pass `Fir-visibility-resolve`.

At the first input, 489 intervals between the beginnings of neighboring frames were obtained, P95 — 17,776 ms. Of these, 159 contained assembly TLAS. All 25 longest frames contained both TLAS assembly and bindless reassembly tables. For comparison, 330 frames of the same scene without assembly are taken TLAS. In the two previous solar shadow control runs and the two transparency test controls, all the upper 5 % first input frames also contained the assembly TLAS.

| Main passageway CPU | No TLAS build, median, MS | Longest 5 %, median, MS | The difference in mean between groups, MS |
|---|---:|---:|---:|
| The entire main aisle recording (`encode_main`) | 2,704 | 8,718 | +6,315 |
| Preparation of the world's resources (`WorldView::prepareGlobals`) | 0,511 | 2,958 | +2,881 |
| Recording of drawing with visibility history (`Renderer::drawTreeHistory`) | 0,317 | 2,346 | +2,045 |
| Update of the trace scene (`WorldView::updateRtScene`) | 0,003 | 0,898 | +0,774 |
| Recording of early depth geometry (`Renderer::drawHiZ`) | 0,039 | 0,347 | +0,317 |

Resource preparation and rendering with history together explain 78 % difference in the mean main passageway. On areas outside timers had in the median 0,036 ms in slow frames. One frame lasted 68,49 ms and affects the average. Within the resource preparation in this frame passed 16,91 ms at 2,71 ms processor flow time. On the remaining 24 slow frames, the average time for preparing resources was 2,84 ms. The median in the table refers to all 25.

**What's going on inside.** In preparing resources, [`DrawBuckets::commit`](../../../Jivat/common/graphics/drawbuckets.cpp) held in the 2,066 ms median in the slow frame, including 1,242 ms for reassembling arrays of binding materials and geometry. Then, when writing commands, [`VPoolCache::allocBindless`](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vpoolcache.cpp) searched for or created a set of descriptors for specific passage bindings. From 34 frame queries, the median misses rose from 0 to 26. All `allocBindless` calls per frame took the total in the median 2,004 ms vs. 0,033 ms. Within this time, 1,721 ms was on `vkUpdateDescriptorSets` driver calls when filling new sets. Median number of copied descriptors per frame - 564 312, vs 0. The counter takes into account elements of arrays in copy commands; the driver call itself also records single anchorages.

A history page requested in the median 18 new sets and 494 592 slow-frame. It had 87,6 % of copies in all 25 frames together. The time of receiving sets within `drawTreeHistory` was 1,655 ms of its 2,346 ms over medians. The value of the attached functions is already taken into account by the parental. On the re-entry was 298 intervals, P95 frame 12,557 ms, assemblies TLAS — 0.

**Next check-up.** On 18 rendering misses with history, determine which anchorages have changed compared to the previous set of the same layout. Cash compares all slots in [`Bindings::operator==`](../../../Jivat/lib/Tempest/Engine/gapi/abstractgraphicsapi.cpp), and when initializing the set, it copies only active slots. Calculate separately only misses on unused slots and misses with changes in real-world arrays. This will give the number of sets and copies that can be eliminated by a specific edit. Diagnostic run did not measure the optimization gain.

 `4ba17b5e4dd3` quiet application took 53,98 s, timer build – more 8,16 with separate CPU application. Archive of profiles, binary counts, field diagrams and assembly recipes — `/mnt/shared/gothic-ai/fir-encode-main-20261123/result/`. Processing script, table for each frame of the first input and summary - in the adjacent folder `analysis/`.

###  Vulkan cache misses when comparing only active slots, 2026-11-23

One diagnostic run on the Ryzen 3950X / RTX 3080 with the same 1 024 fir shaders #1740In the wind GI and TAAU 1280×720 → 2560×1440. During the drawing of the usual cache, a cache model for active slots was conducted next to it. The model has the same Vulkan layouts and resource destruction events. It stores only active links and compares for them the resource, array anchor type, offset, sampler and color channel rearrangement. Getting hit means that the set can be used with the same values of active slots. Updates to the contents of the array in place retain its identity in both caches. For four windows, the model did not lose a single regular hit. The tooled model's operating time was not used to estimate the speed of the variant.

| Scene and site | Staffing | Failures in the standard model | Copyed descriptors regularly → in the model | Percentage of removable copies |
|---|---:|---:|---:|---:|
| First entrance, all main passage | 500 | 3 978 → 3 755 | 89 553 062 → 88 495 352 | 1,18 % |
| First entrance, main passage to the slowest 5 % | 25 | 608 → 602 | 13 931 672 → 13 909 004 | 0,16 % |
| Same 25 frames, pass with visibility history | 25 | 422 → 422 | 12 171 264 → 12 171 264 | 0 % |
| All footage of the first entry with the TLAS build, the passage with history | 158 | 2 784 → 2 784 | 76 130 304 → 76 130 304 | 0 % |
| The hero's passage, first, all main passage | 680 | 30 → 20 | 119 430 → 79 620 | 33,33 % |
| Forest and passage of the hero again, the whole main passageway | 297 + 690 | 0 → 0 | 0 → 0 | — |

In 25 slow frames for all 422 pass misses with history, the model already knew such layout. In 140, one of the remaining sets matched arrays, but other active bindings differed. In 282 cases, at least one active array differed for each remaining set of this layout. When filling new 11 111 424  12 171 264 copied elements (91,29 %) came from arrays that were already copied in this passage of the same frame. The counter compares objects of arrays. For real reuse, content changes, kit layout and resource lifespan are also important.

Save the staff key. For the target pass in frames with the build TLAS match on active slots did not eliminate copies, so the separate time of the option was not removed. The next candidate is to tie common arrays regardless of the changing bindings of a particular team. The first step is to highlight the array combinations reused by multiple sets and check how many copies remain, taking into account the layouts and updates of the array.

 `0d5611e91d7f` 's Quiet Application Takes 52,85 s Preparatory CPU-assembly took 9,90 s Counters and playback scripts are in `/mnt/shared/gothic-ai/fir-descriptor-key-20261123/diagnostic/`, parsing is in the adjacent folder `analysis/`.

### How to evaluate typical frame, slow frames and average FPS

In the following A/B scaffolds are shown for each scene P50 and P95 full frame in milliseconds, average FPS and the proportion of intervals in the budget 8 ms. P50 — median, P95 - the boundary of the upper 5 % by duration. The average FPS is the number of intervals divided by their total duration in seconds. For rare visible pauses, we additionally look at individual intervals. First entry and re-entry remain separate windows: they have different streaming loads.

The table reprocessed the saved quiet A1/B1/B2/A2, without diagnostic meters. Interval: The time between the beginnings of two adjacent sent frames in one continuous window. In all selected windows, attempts are consecutive, GPU completion is confirmed and no overflows are available. Border spacing between scenes is excluded. Results A and B are combined within each frame variant, and the attached file also shows both B−A differences separately. These metrics describe the output of the engine.

| Experience | Scene | P50 A → B, ms | P95 A → B, ms | Average FPS A → B |
|---|---|---:|---:|---:|
| Cutting off the triangles of the sun page (#1740) | Forest, first entrance | 12,98 → 12,34 | 17,30 → 16,94 | 72,52 → 74,43 |
| | Forest, again | 12,63 → 12,36 | 14,33 → 13,65 | 79,48 → 80,63 |
| | The hero's passage, first | 11,86 → 11,55 | 13,60 → 13,05 | 84,12 → 86,38 |
| | The hero's passing, again | 11,83 → 11,76 | 13,22 → 12,96 | 84,64 → 85,41 |
| Early screening of transparent needles | Forest, first entrance | 12,67 → 12,48 | 17,85 → 16,93 | 72,73 → 73,90 |
| | Forest, again | 12,24 → 12,54 | 13,37 → 13,88 | 81,57 → 79,22 |
| | The hero's passage, first | 11,39 → 11,59 | 12,84 → 13,15 | 87,40 → 85,85 |
| | The hero's passing, again | 11,49 → 11,81 | 12,87 → 13,12 | 87,12 → 85,03 |

In the first pair of shadows experience on the first pass of the hero, P50 decreased from 11,56 to 11,38 ms  FPS has increased from 86,33 to 87,68, P95 changed from 12,89 to 12,93 ms. In the second pair, the average FPS increased by 3,17, P95 decreased by 0,78 ms. The transparent needle experience improved the average FPS of the first entry in both pairs (+1,91 and +0,44), but the sign changed at the re-entry and on the difference route. In all eight rows of the table in both variants, the proportion of intervals up to 8 ms inclusive was 0 %.  `cadence.py` and the results in two orders are in `/mnt/shared/gothic-ai/fir-descriptor-key-20261123/analysis/`.

### Separate Vulkan sets for arrays and other resources, 2026-11-23

The purpose of the experiment is to reuse already filled arrays at the first entrance to the forest when changing the buffer or single texture. Previous counter saw a repeat copy of the same object array, even when the sets had different layouts. To bind Vulkan requires a compatible layout in the corresponding position of the pipeline. Updating or releasing the set should also take into account the GPU commands that still use it. [Rules of compatibility and time of life Vulkan](https://docs.vulkan.org/spec/latest/chapters/descriptorsets.html#descriptorsets-compatibility). [Example of set management Khronos](https://docs.vulkan.org/samples/latest/samples/performance/descriptor_management/README.html).

The option for the test bench places the arrays in set 1The remaining resources are retained in set 0. At the bindings the numbers, types, sizes and stages of shaders are saved. Suitable sets are selected by their own layout and resources used. Update of the array element goes through existing cache notifications. Both versions load the same modules SPIR-V. When creating a Vulkan module, the B variant changes only the sets numbers of arrays and when creating a graphics pipeline, checks the consistency of bindings between stages.

The check includes reading test colors from GPU after texture swapping, including for a previously recorded command. In a separate diagnostic process, a standard cache model with the same requests and destruction events was added to the real split cache. We consider separately filling out sets and updating an already copied element. Time criteria - P50 and P95 full frame interval, average FPS and the proportion of intervals up to 8 ms, separately for the forest and the hero's route at the first and repeated inputs. Quiet order of comparison – A1, B1, B2, A2 without descriptor counters.

**The price of a full frame.** Ryzen 3950X / RTX 3080, 1 024 eating, GI, wind, HiZ, 1280×720 → 2560×1440 TAAU, Vulkan IMMEDIATE. Control A uses a staffed combined set. FPS calculated by the number of intervals and their total duration. In all rows, both variants of 0 % of intervals were within 8 ms.

| Scene | par A/B | Footage A / B | P50, ms → B | P95, ms → B | Average FPS A → B |
|---|---:|---:|---:|---:|---:|
| Forest, first entrance, 5,5 s | 2 | 793 / 856 | 12,92 → 12,50 | 17,48 → 14,95 | 71,72 → 77,84 |
| Hero, first 4 move | 2 | 690 / 670 | 11,50 → 11,84 | 13,09 → 13,74 | 86,38 → 83,88 |
| Hero, same first pass as the whole, 7,5 s | 1 | 664 / 634 | 11,26 → 11,80 | 12,57 → 13,54 | 88,60 → 84,56 |
| Forest, re-entry, 2,1 s | 1 | 173 / 168 | 12,05 → 12,41 | 13,65 → 13,95 | 82,86 → 80,42 |
| Hero, Re-pass, 3 s | 1 | 258 / 253 | 11,55 → 11,84 | 13,17 → 13,12 | 85,95 → 84,12 |

In the forest, the difference between B-A and P95 was −2,20 and −2,65 ms in two orders of magnitude.  FPS average increased by 5,60 and 6,64. In the first four seconds of the route P95 grew 1,08 and 0,72 ms, middle FPS fell 3,69 and 1,31. In the first pair, the hero passed all 7,5 s, in the second - 4,2 s. For comparison of two orders of magnitude, we took the intervals that completely fell into the first 4 from each window. The full route line also uses the frames of the first pair from the row above. Repeated inputs are removed only in the first pair. On the route, the median frequencies of GPU in the first pair were 1815 and 1763 MHz, in reverse order for both variants - 1710 MHz.

**Where does the winning come from.** In a separate process, 3,2 from the first entry into the forest was obtained 241 interval. In the aisle with visibility history was 5 959 addresses. The standard cache model created 2 676 sets  B actually filled the 738 array sets and 1 628 sets of other resources. The number of copied items dropped from 74 287 104 to 20 660 224 (−72,19 %). In the main pass the whole - with 84 463 024 to 25 193 718 (−70,17 %). In 13 's slowest frames, the passage with the story cut back on copying on 71,04 %. Over the same intervals, there were 28 of individual updates to the array element. Extending these changes to already filled sets required 252 single-element copies, the standard cache would need to be used 700. In diagnostic 2,4 with the movement of the hero, both caches did not have new sets and copying elements in all the considered passages.

In quiet P95 launches, CPU 's time on recording the main passage in the forest dropped from 8,14 to 6,58 ms. In TLAS reassembly frames, the median of this site decreased from 7,20 to 5,64 ms (345 frames A and 286 frames B). In the first four seconds of the hero's movement, P95 CPU of the same site grew from 3,27 to 3,50 ms. Both variants passed GPU-test materials, including reading the updated slot, its neighbor and saving the old resource for the previously recorded command. A pixel comparison of the full forest frames was not included in this experiment.

**Solution.** We leave the regular binding in the game. At the first entrance, the separation unloaded CPU, on the route the frame slowed down in both pairs. [The patch of the measured B variant for Tempest](probes/split-vulkan-descriptors.patch) you can reproduce in a separate working copy on the Commitet `988e1614c`. To control A, collect this commit, for B, apply the patch with the `git apply reports/engine/2026-11-16-modern-trees/probes/split-vulkan-descriptors.patch` command and repeat the build.

**When to Separate Sets.** In the saved diagnosis, the `bindless_texture_slots` field was compared with the number of copies when filling sets in `drawTreeHistory` by frame number and monotonous clock. The field is positive when [DrawBuckets recreates texture arrays for the current frame](../../../Jivat/common/graphics/drawbuckets.cpp). In the woods, it happened in 152 from 241 frames. They accounted for the entire difference in 53 626 880 elements. In the remaining 89 forest and 214 motion frames, both variants were copied in this passage at zero elements. The TLAS build condition singled out only 147 frames and 51 511 296 from these copies. In the clean launches, the event of re-creating arrays was also absent from the hero's movement and re-entry.

**Next experience.** Prepare for the passage with history compatible pairs of shaders and layouts Vulkan. Enable split binding in this aisle only in the frame in which `DrawBuckets::updateTextureArrays(fId)` recreated arrays. Separate upgrade of one slot via `set` leaves the usual path. Check the transition in both directions on materials, color and depth of the deterministic frame. Then four A/B/B/A runs within five minutes of a quiet test bench. Compare P50, P95, average FPS and the proportion of frames up to 8 ms for the same forest and route sections. To accept the edit, you need to win P95 first entry in both orders without reproducible deterioration on the movement and re-entry. Only a global option has been measured.

The magazine queue build on CPU took 21,45 s, three quiet bids together - 272,56 s, total **4 min 54 ** occupied test bench. In the first application, both materials tests were completed, the forest profile was not limited to its limit. The next application stopped before the game was launched on the missing profile. The latest application completed diagnosis and all four clean launches. Raw profiles, window schedules, test logs and patch – `/mnt/shared/gothic-ai/fir-descriptor-arrays-20261123/measure/`, processing the same intervals and tables – in the adjacent folder `analysis/`.

### Separate descriptors in the aisle with history in the re-creation of arrays, 2026-11-23

The poster patch from the local `522592c90` commit selected a pair of shaders and the corresponding Vulkan layout only for graphical commands with arrays inside `Renderer::drawTreeHistory`, if `DrawBuckets::updateTextureArrays` recreated the arrays of the current frame slot. In the usual update of a separate texture, a standard binding was in effect. Outside the aisle with history and when writing computational commands, the original layout was used. The control was the same standard executable file as in the experience with global separation.

**Reconciliation before time measurement.** Diagnostic assembly before early depth copied the original depth. The same geometry was drawn into two independent goals with a standard and selective reference. The depth was compared before the HiZ was constructed, then the GBuffer was drawn with the same command lists, camera, wind and phase TAA. After completing GPU, pixel-by-pixel verification of the final depth, albedo, normal, ORM, movement and owner history was performed. This is a comparison of the outputs of the altered passageway before the lighting and upscale.

On all 39 -verified 1280×720 (35 942 400 pixels) frames, all seven discrepancy counters are zero. In 12 frames, the path really turned on, by 25 bindings per frame. The rest of the 27 frames worked the usual way. Round-the-way transitions are verified, including one on frame and six off frames. In verified separate-reference frames, the pass computational commands did not request sets with arrays.

**Quiet A/B/B/A.** Ryzen 3950X / RTX 3080, 1 024 fruit, standard wind, GI, HiZ and TAAU 1280×720 → 2560×1440, personnel issuance Vulkan IMMEDIATE. In each of the four separate processes, the same first and re-entry windows are provided. Both lines of motion cover the entire 7,5-second pass. A is the standard assembly, B is the selective division. Measure the time between the beginnings of the adjacent completed frames within a single window. The time of the diagnostic process is not included in the table.

| Scene | Intervals A / B | P50, ms → B | P95, ms → B | Δ P95 B−A in two pairs, ms | Average FPS A → B |
|---|---:|---:|---:|---:|---:|
| Forest, first entrance, 5,5 s | 796 / 834 | 12,83 → 12,54 | 17,73 → 16,17 | −1,555 / −1,526 | 72,20 → 75,57 |
| Forest, re-entry, 3,5 s | 579 / 566 | 12,09 → 12,33 | 13,19 → 13,39 | +0,587 / −0,001 | 82,90 → 81,06 |
| Hero, first pass, 7,5 s | 1 313 / 1 293 | 11,30 → 11,52 | 13,06 → 13,21 | +0,317 / +0,260 | 87,58 → 86,30 |
| Hero, Re-pass, 7,5 s | 1 317 / 1 297 | 11,36 → 11,59 | 12,81 → 13,03 | +0,613 / +0,131 | 87,86 → 86,51 |

At the first input, the P95 of the full frame decreased by 1,556 ms P95 main pass recording CPU – from 8,369 to 7,011 ms. In the frames with the re-creation of P95 arrays of this site CPU decreased from 8,879 to 7,337 ms (335 frames in A, 320 frames in y B). In each window, the proportion of frames up to 8 ms is inclusively zero for both options.

In both orders, P95 movement has risen. For all these windows on the route and when you re-enter, the arrays of textures were not recreated. If you take only the first four seconds of the first pass, as in the previous experience, P95 changed from 13,249 to 13,648 ms. The influence of GPU order and mode is noticeable on heated scenes. For example, on the repeat route, the median frequencies in the order of A1/B1/B2/A2 were 1838/1740/1710/1695 MHz. The reason for the slight slowdown of the route is not established by this experience.

**Solution.** Inclusion in the regular assembly postponed. On the first entry, the winnings were repeated, the criterion for the hero’s route has not yet been fulfilled. The next verifiable reason is the cost of searching for standard bindings: ordinary and separate sets in the prototype are stored in the same list. On the heated route, it is worth counting the number of recorded hits and the search time before changing the cache device.

CPU-the build took 11,24 s, reconciliation and four quiet launches with archiving - 228,22 s Total **3 min 59,46 ** of occupied test bench.  `ca8ed594f27d` applications and `563fa467b896`. Primary readings, frame-by-frame reconciliation and assembly recipe lie in `/mnt/shared/gothic-ai/fir-scoped-descriptors-20261123/measure/`, window checking and calculation of metrics - in the neighboring `analysis/`.

### Search in the cache of descriptors on the heated passage of the hero, 2026-11-23

Compared the standard Vulkan cache A and the B variant with separation in the aisle with the history of the re-creation of arrays. Four separate A1/B1/B2/A2 processes have passed the previous scene with 1 024 firs wind, GI, HiZ and TAAU 1280×720 → 2560×1440 on the Ryzen 3950X / RTX 3080. Analyze 7,5 with the hero's replay after the first entry and first pass in each process.

The counter takes the position of the matching record in the vector, counting from one. When you miss, all the records viewed are taken into account. A separate table follows the addition, rearrangement, and deletion of elements and stores the origin of each entry. This way you can find out how many separate path records a typical search has encountered. Two readings of a monotonous clock limit the comparison cycle within the already captured lock. Selection of layouts, waiting for blocking, selection, filling and binding of the set in this interval are not included. The track statistics and file are recorded after the final mark. The following reading of the clock gives the duration of the empty interval for control.

| The heated route metric | A, full-time | B, selective |
|---|---:|---:|
| Footage/hit/miss | 1 301 / 68 953 / 0 | 1 309 / 69 377 / 0 |
| Searching for every frame | 53 | 53 |
| The records are in the cache, from them created separately | 82 / 0 | 108 / 26 |
| Records are viewed for hit, average / P50 / P95 | 41,61 / 41 / 78 | 60,65 / 66 / 104 |
| Search time per hit, average / P50 / P95, ns | 338,7 / 300 / 691 | 370,7 / 321 / 782 |
| Total search time per frame, average / P50 / P95, μx | 17,95 / 17,59 / 22,43 | 19,65 / 19,68 / 23,62 |

In the 7,5-second window of each launch, all searches were in the test environmentard path.  B caches the 26 separate path records created earlier. On one hit, the search looked at an average 18,84 of such records, but never returned one of them. The number of recorded views increased on 19,04 in both pairs. At the first entrance to the forest, the same diagnostic B1 and B2 were registered  7 818 and 7 768 separate path requests.

The table shows the measured time without subtracting the empty interval of hours. Its median was 20 ns for both variants, the average was 22,39 and 22,48 ns. The addition to the total search time per frame on average was 1,02 and 2,41 μs in two orders, by P95 — 0,77 and 1,36 µs. Combined increase in P95 search — **0,00119 pics**. For comparison, in the previous quiet A/B/B/A without these timers, the difference in P95 of the full frame on the repeated route was **0,220 ms**. This is a scale comparison of the two measurements. A longer linear search was confirmed, but its direct price is too low to explain the observed slowdown in the route.

The assembly of two diagnostic variants took 5,98 s, a quiet application together with archiving – 203,51 s, a total of **3 min 29,50 ** over unrounded queue lengths.  `bd9babb1c0a1` applications and `332e1dc72489`. The source binary tracks, frame profiles, patched source and recipe are all in `/mnt/shared/gothic-ai/fir-descriptor-scan-20261123/measure/`, the processing, distribution and results of each run are in the adjacent folder `analysis/`.

### Where did 0,22 ms come from on the hero's re-route

Calculated the initial quiet A1/B1/B2/A2 from the stored `measure/timed/{a1,b1,b2,a2}/frameprofile.csv` experience with selective division. Only `entry-repeat-5` was taken, by 7,5 c on the process. Check the sequence of attempt numbers, successful filing and completion of GPU at both boundaries of each interval. Received the previous 682, 652, 645 and 635 intervals. The textures in these windows were not recreated.

| P95, ms | A1 | B1 | B2 | A2 | B1 − A1 | B2 − A2 | All A's B |
|---|---:|---:|---:|---:|---:|---:|---:|
| Full frame between the beginnings of the neighboring frames | 12,392 | 13,005 | 13,032 | 12,901 | +0,613 | +0,131 | 12,806 → 13,026 |
| Main stream from entry to exit from frame, including expectations | 12,378 | 12,993 | 12,948 | 12,888 | +0,615 | +0,061 | 12,799 → 12,992 |
| GPU time-stamped | 11,553 | 12,221 | 12,270 | 12,572 | +0,669 | −0,302 | 12,462 → 12,250 |
| Waiting for GPU before reusing the frame slot on the CPU | 1,930 | 2,588 | 2,616 | 3,356 | +0,659 | −0,740 | 3,094 → 2,604 |
| All teams on the record CPU | 4,185 | 4,111 | 4,143 | 3,695 | −0,074 | +0,448 | 3,992 → 4,131 |
| Including the recording of the main passageway CPU (`encode_main`) | 3,346 | 3,461 | 3,516 | 3,108 | +0,114 | +0,408 | 3,243 → 3,512 |

The difference +0,220 ms refers to the P95 combined intervals of each variant. In the first pair, along with the time of the frame, the duration of GPU commands and the expectation of a personnel slot increased. In the second pair, both indicators decreased, while the recording of teams on the CPU. Median full frame time in the second pair even improved on 0,186 ms.  GPU mode has changed throughout the series. Telemetry samples median frequency in order of launches was 1 837,5 / 1 740 / 1 710 / 1 695 MHz temperature — 78 / 83 / 85 / 86 °C. The frequency and temperature contribution to the difference are not measured separately.

To compare the steps of **same-frame**, intervals were selected in each process  P92,5 and P97,5 are complete frame (34 / 32 / 32 / 32 frame). Below the average difference for these intervals. This is the neighborhood of P95, so it can be compared without adding the percentiles of the different stages. CPU  GPU is performed with overlapping.

| Metric in frames near P95, MS | B1 − A1 | B2 − A2 |
|---|---:|---:|
| Full frame | +0,584 | +0,119 |
| GPU | +0,687 | −0,482 |
| Waiting for a staff slot | +1,032 | −0,536 |
| All teams on the record CPU | +0,041 | +0,242 |
| Including the main passageway recording | +0,079 | +0,167 |

In the original series, the main passage record is a common section with time increasing in both pairs. This area combines several stages of rendering, including work with history and lighting. There is no CPU-timer for each of them in the saved profiles. Direct price of extended search was estimated in the previous section in +0,00119 ms P95 per frame.

Separately recalculated the same area on the saved profiles of four diagnostic launches with search timers. In this P95 series, the full frame of B relative to A **decreased by 0,079 and 0,332 ms**, P95 main pass recordings - on 0,113 and 0,189 ms. The added timers changed the executable code, so the series did not combine. Thus, in the original series, the sign of slowing down the full frame was repeated. Its magnitude and contribution to CPU and GPU depended on the pair. The stable price of selective separation is not set by these profiles.

### Selective descriptors after B/A/A/B with warming GPU, 2026-11-23

One quiet application for Ryzen 3950X / RTX 3080. After the warm-up, four new processes were launched in order B1/A1/A2/B2. A - the former standard assembly, B - the former assembly with separate reference in the history passage when re-creating arrays. The fingerprints of both executable files and the world matched the original A/B/B/A. Scene, route, 1 024 spruce, GI, HiZ and TAAU 1280×720 → 2560×1440. Frame time – the interval between the beginnings of adjacent successfully submitted and completed GPU frames. FPS — number of intervals for total window time.

The initial warming up scenario ended through 10,4 with due to a disabling profiler. For warming up, a full 50-second pass and a separate 18 process with exposure inside the forest were used. All three processes are excluded from measurement. Before the start of the first measurement, 87,8 s passed, the temperature of GPU rose from 44 to 81 °C on the last sample under load. When changing the processes, the frequencies fluctuated. At the first input, the median frequency in four dimensions  1 867,5 / 1 860 / 1 755 / 1 725 MHz the hero's hot passage is 1 725 / 1 710 / 1 680 / 1 680 MHz. The endpoints of each pass of the hero differed at a maximum of 3,32 cm.

| Window | Running | intervalov | P50, ms | P95, ms | Medium FPS |
|---|---|---:|---:|---:|---:|
| First entry, 5,5 s | B1 | 407 | 13,113 | 16,381 | 73,73 |
| | A1 | 372 | 14,668 | 18,223 | 67,59 |
| | A2 | 401 | 12,798 | 16,628 | 72,56 |
| | B2 | 412 | 12,776 | 16,017 | 74,49 |
| Hero's heated pass, 7,5 s | B1 | 614 | 12,024 | 14,224 | 81,97 |
| | A1 | 603 | 12,364 | 14,310 | 80,42 |
| | A2 | 640 | 11,740 | 12,955 | 85,38 |
| | B2 | 639 | 11,804 | 12,737 | 85,25 |

| Window | P50 all A → all B, ms | P95 all A → all B, ms | The average FPS of all A → all B | Δ P95 B1−A1 / B2−A2, ms |
|---|---:|---:|---:|---:|
| First entrance | 13,522 → 12,876 | 17,887 → 16,279 | 70,08 → 74,11 | −1,843 / −0,611 |
| Hero's heated pass | 12,031 → 11,920 | 13,959 → 13,881 | 82,90 → 83,61 | −0,086 / −0,218 |

At the first input, the arrays were recreated in 160 / 185 / 159 / 154 frames in order of launches. On such P95 footage, the main passage recording CPU was 7,531 / 8,928 / 8,265 / 7,455 ms. In the second pair, the number of these frames is close (159 for A2 and 154 for B2), B2 has both a smaller P95 full frame and a larger average FPS at a lower median frequency GPU. On the heated route, the arrays have never been recreated. The same median frequency in the second pair P95 full frame down by 0,218 ms P50 grew 0,064 ms, middle FPS down 0,13. The difference between P95 and two regular repeats is 1,355 ms.

**The user accepted selective separation in the aisle with the history when re-creating the arrays.** The P95 win of the first entry was repeated in all four pairs of two pure series. In the B/A/A/B P95 heated route decreased in both pairs. Given the spread of regular repeats, a steady win on the hero’s pass is not put into the budget. The pixel reconciliation of the same assembly options is described above.

 `4039d6eaea1b` 's application takes **4 min 50,14 ** from admission to completion of archiving. All four dimensions ended with code 0. Profiles and scenarios – `/mnt/shared/gothic-ai/fir-descriptor-baab-20261123/measure/`, calculation source, individual and combined results – in the neighboring `analysis/`.

### Packet update of arrays of buckets at the first entrance

In the B `DrawBuckets::commit` uses the current buffer bank
the staff slot and batch updates the changed ranges of arrays
textures and buffers. Vulkan it carries the same ranges into the normal and
split-cache. When the length changes, the array is created
freshly. The life cycle details are described in
[residency note](../../../docs/world-streaming-textures.md).

Quiet A1/B1/B2/A2 series on Ryzen 3950X with RTX 3080, 1 024 spruce, TAAU
1280×720 → 2560×1440, primal pipeline-cache Vulkan.
 `7c681a111` booth with L4 for `m7–m8` solar pages and already infused
wind-shielding. B it is compiled with the same batch update code as in
work-line. The first entrance was measured from the installation of a camera in the forest, the passageway
hero - after loading. The difference in the position of the hero between
the launches were a maximum of 3,03 cm. Full frame - the interval between
the beginnings of neighboring sent frames within one scene.

| Scene | Stage | P50 A → B, ms | P95 A → B, ms |
|---|---|---:|---:|
| First entry, 822 / 885 frames | `encode_main` | 5,516 → 4,701 | 7,868 → 6,994 |
| First entry, 822 / 885 frames | Full frame | 13,734 → 12,862 | 20,670 → 18,336 |
| Heated pass, 735 / 742 frame | `encode_main` | 2,916 → 2,899 | 3,308 → 3,252 |
| Heated pass, 735 / 742 frame | Full frame | 10,920 → 10,889 | 12,447 → 11,948 |

 P95 `encode_main` dropped on 1,176 and 0,537 ms
double-paired. P95 full frame decreased on 2,664 and 1,470 ms.
 TLAS assembly recorded in 689 A and 688 frames B. Scenes
the creation of buffer descriptors became 16 instead 690.
When publishing bakettes, A created arrays with 23 746 560 slots.
B recorded 663 552 slot when creating arrays and another 892 824 slot
packet-change. In the scorching passage, the creation of arrays and
 TLAS reassembly was not available in both versions. median and P95
`encode_main` on the aisle changed the sign in separate pairs.

In diagnostic run on one tick for each angle
comparison of newly filled reference arrays and working banks B
post-load. The comparison recorded a bit-by-bit color match,
 ORM and GBuffer depth on 1 843 200 pixels. Coefficients
the sun shadow and the receiver mask matched two shots, including the
2 437 hero pixels on the aisle in low sun. Service bits
the receiver tags are stored in raw materials separately from the shadow coefficients.
In the diagnostic run registered 283 245 batch
revamped slots.

The final RGB at the first capture inside the forest differed after the
tonmapping. On the additional A/A/B/A series with unchanged ticks and
the direction of the sun between the first two reference drawings
 2 830 499 from 3 686 400 pixels margin
the channel was composed of 25  255. Between B and the next benchmark
 61 pixel differed by a maximum of one channel level. Nana
the gap between the second standard and B differed 137 pixels,
two-level. In both scenes, the comparisons matched
GBuffer, depth, solar shadow coefficients and receiver mask.

Build, capture, A/B/B/A and additional reconciliation took 194,93 s
Ryzen archival. Of these, 12,31 came from the first assembly
missing reference-grabbing. Profiles, pictures and
squirrels are in the
`/mnt/shared/gothic-ai/fir-bucket-batch-run-20261124/result/`.
The control of the final color is saved in
`/mnt/shared/gothic-ai/fir-bucket-batch-color-20261124/result/`.

## 4. What we don't know

- Numbers of levels and thresholds of change of major games (Horizon, RDR2, Kingdom Come, Witcher) in primary sources are not available.
- How many trees are tested by the crest of the fences - not measured.
- For the near needles, the proportions of transparent areas on the model and groups of fragments in two scenes are known. The proportion of closed pixels throughout the frame has not yet been measured.
- Distances at which the frozen shadow is invisible - pixel size estimate, not frozen; clipped.
- Mac not measured.
- Some of the sources are read by paraphrasing (Fortnite posts, Snowdrop slides and slides Horizon); note--in flow notes.
