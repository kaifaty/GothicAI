# Closed trees

Exploration of step 3 from 2026-11-18. With 100 m 744 from 902 firs, passing HiZ didn't win a single pixel GBuffer. With 300 m of such 439 firs from 984. The relief is already in the depths of the barriers. The first is to narrow the HiZ sample to the texels under the box and select the mip by its position on the grid. One increase in the pyramid with the previous sample preserved all the extra firs and returned some of the already cut off.

## How many oils are passing

One run of `perf-trees.bench` on Ryzen, RTX 3080, 2560×1440.  1 024 places on the ground stand 1 007 fir forests. Numbers by tree exclude a single spruce. "Triangles" - triangles of selected levels, submitted to the GBuffer. The zero screen result is determined after alpha testing and depth testing.

| Type | Pyramid of view | Gone HiZ | Won the pixel | Zero pixels | Filed in GBuffer, mellets/triugues. | Zero pixels, meslets/triuges. |
|---|---:|---:|---:|---:|---:|---:|
| 100 m | 995 | 902 | 158 | 744 (82,5 %) | 145 665 / 7 449 436 | 108 663 / 5 553 886 |
| 300 m | 1 007 | 984 | 545 | 439 (44,6 %) | 64 633 / 3 335 751 | 27 465 / 1 419 645 |

HiZ already removed 93 firs from 100 m and 23 from 300 m after the pyramid review. From the inside 750 from 1 007 in both stages 710 they're missing pixels.  710 took 11,58 million of the triangles used. This explains part of the price of the main passage near where the levels are more detailed.

**Convert with GPU.** In the diagnostic frames obtained 902 / 985 clusters crown and 129 062 / 53 176 crown meslets with single spruce.  557 / 706 sent frames of neighboring windows  `main_canopy_clusters` profiles ranged from 902 to 903 /from 984 to 986,? `main_canopy_meshlets` from 129 062 up to 129 157 from 53 076 up to 53 276. No ID with pixels was out of the selection in the recalculation. Meeps collected from the damp depth on CPU, differed from the recorded GPU mips in 36 / 17 from 2 731 texel by one step R16. No decision on the selection of spruce cluster has changed from this. The numbers above are obtained from recorded mipams GPU.

## Why HiZ leaves a closed spruce

[Selection code](../../../Jivat/shader/materials/visibility_pass.comp) first checks the sphere on six planes. For HiZ, the instance is projected eight corners of the box. Wood and crown baskets now receive a box of the whole tree on all levels, extended to maximum wind speed. The reserve of the sphere is already dwindling in distance. For the box, the reserve along each axis was 1,83–2,79 m, and the estimated attenuation of the sphere in the form of 300 m gave 0 m for all past oils. If you give the box the same actual supply, from the past oils will go away 27 / 31. The reverse effect due to the change of texels will return 9 / 1 spruce. Even the withdrawal of the entire stock removes only 40 / 31 from the previous past.

[renderer](../../../Jivat/common/graphics/renderer.cpp) limits the pyramid to the number 64 on the long side. The 128 limit refers to the shader of construction. On the test bench, the 64×32 base and its texel cover the 64×64 pixel. Mip is selected by the size of the box indexes. When exiting one base texel, the current check takes the maximum 2×2 block of the selected mip, including the axis neighbor, which the box could not cross at all. It takes one distant value in the coating to make the near corner of the box pass the check. At 300 m 1 335 spruce clusters passed on the 0 meter and another 633 on the meep 1.

The reasons below are distributed by crowns of fir trees with zero pixels. Each row shows how much more the next, more accurate step has removed. The box and depth of the barriers did not change.

| Condition under which the crown is cut off | 100 m | 300 m |
|---|---:|---:|
| Excluded extra neighbors on the chosen mipe | 47 | 10 |
| We took the smallest meep, on which the box takes up to 2×2 Texels | 3 | 0 |
| We took exactly all the basic texels that cross the box | 24 | 16 |
| Checked the pixels of raw depth inside the box rectangle | 55 | 111 |
| Removed the R16 rounding reserve when checking pixels | 0 | 0 |
| Within the box was an empty pixel depth of the screens | 149 | 0 |
| Within the box, the recorded depth is no closer than the nearest corner | 466 | 302 |
| **Just a crown for a pixel-zero fir** | **744** | **439** |

The last two series describe cases that have passed even with a pixel sample. At 300 m, the main residual false passes are associated with the rectangle itself checking the nearest corner. A background, distant geometry or slope inside the rectangle is sufficient, although all the painted needles may lie behind the near side of the hill. With 100 m, holes in the depth of the barriers are additionally noticeable. Inside boxes of crowns without pixels GBuffer closed 2 061 574 / 198 960 pair "box-pixel" not closed by the nearest corner of the box. Among them are 1 858 446 / 105 360 (90,1 % / 53,0 %) closed fir. One screen point can be found in multiple boxes.

**Relief participates.** `DrawCommands::drawHiZ` takes opaque and alpha-tested meslets of the busy landscape. The 16 Texel Area Threshold refers to specimens, not landscape. Camera range - 1 km. In the passage of the screens also acts cutting off the landscape pyramid of the previous frame. On two shots, all 2 005 577 / 1 954 086 pixels with ID the landscapes in GBuffer were exactly the same depth that was already in the screens. Among them, 8 975 / 248 918 pixels deeper than 300 m the furthest - 504,5 / 676,6 m on the axis of view.  700 from 744 / 428 from 439 closed crowns has a landscape that obscures at least part of the box rectangle. On average, over all closed crowns, it covers 33,3 % / 58,1 % of the rectangle in front of the nearest angle. The loss of visible relief in the passage of the barriers in these frames, the figures do not show. [New fir crowns](hiz-occluders.md) they are still excluded from the fence.

## What options will give

Calculation for the same two frames. In the columns "ere" are shown completely removed minus newly admitted spruce. In the columns "thousand triuges" - a net reduction in the number of triangles, including partial cut-off. A negative number means an increase. For changing boxes, partitioning and density, all clusters that have passed the pyramid of review have been checked. For history and cut-off in size added another check after the staff HiZ.

| Variant | Eat, 100 m | Eat, 300 m | Thousand. triug, 100 m | Thousand. triug, 300 m |
|---|---:|---:|---:|---:|
| The smallest mip with a coating up to 2×2, only crossed texels | 50 | 10 | 448,2 | 43,4 |
| Precise coverage on the base mip 64×32 | 74 | 26 | 702,6 | 133,0 |
| Increase the base to 128×64, staff sample | −7 | −14 | −53,9 | −65,4 |
| Increase the base to 256×128, staff sample | −16 | −20 | −138,3 | −78,3 |
| Raw depth of the barriers inside the rectangle, upper accuracy score | 129 | 137 | 1 113,2 | 607,3 |
| Box separately for material and level selected, full wind supply | 18 − 11 | 9 − 4 | 179,1 | 54,7 |
| Same box with fading wind supply | 42 − 8 | 34 − 5 | 331,9 | 194,7 |
| Four parts, staff pyramid and sample | 29 − 11 | 17 − 4 | 598,3 | 344,9 |
| Four parts, pixel depth of the walls | 145 | 156 | 1 537,9 | 862,2 |
| Depth of the previous frame, staff pyramid and sample | 71 | 1 | 401,5 | 6,5 |
| Depth of the previous frame, pixel check | 460 | 154 | 3 224,9 | 655,0 |
| The largest side of the screen box is smaller than 32 pixels | 0 | 0 | 0 | 0 |
| Same check with 64 pixel threshold | 9 | 500 | 48,9 | 728,8 |

**Build first** — choose the smallest mip in which the end indices on each axis are not more than one texel, and read only the crossed texels. This is up to four samples at the same box and depth. Effect in the test environment - 50 / 10 firs and 6,0 % / 1,3 % of the submitted triangles. The increase to 128×64 or 256×128 along with this sample yielded the same 50 / 10 oils. Clarification of the coating conservatively, as long as all the pixels of the projection are covered and the maximum depth is stored. Rounding error at tile boundary can hide visible branch. The calculation did not remove any cluster with a won pixel. To accept the implementation, you need a match ID in the frame and the passage of the camera across the hill border. The price of more samples with exact coverage of the base mip is not yet known.

**Division.** One cluster of wood and three tiers of needles in height of the supporting crown. In calculation, each connected set of triangles of the card is entirely assigned to a tier according to the average height of its vertices. The box of the part is taken along its tops and expanded by the previous wind supply. For implementation, it is possible to submit separate ranges of memlets, spheres and boxes through existing baskets and clusters. Selection Shadeer is already reading them. All parts must retain coordinates relative to the common root, `COLOR_0`, the initial height for the wind, and the overall level selected. Otherwise, tiers can diverge in the wind or change the level at different times. Even with the state pyramid, the calculation removed 8,0 % / 10,3 % of triangles the number of clusters that have passed has increased from 1 804 / 1 968 to 3 343 / 3 706. Before paying this price, it is worth checking the box of each of the two existing materials and its wind supply.

**History.** A tight check of the opaque depth of the immediate previous frame gives a large reserve with 100 m. The gross sample loses most of that reserve. Inside the forest, a rough story has removed 295 oils, so it may be more useful there. When moving, the camera, wind and moving shields open surfaces that are not present in the old depth. For this mode, you need a fresh depth recheck before the final failure and a history reset when the camera jumps.

**Size.** Median of the larger side of the box is 121,3 / 63,7 pixel.  64 threshold with 300 m would remove the 271 spruce, which now gives pixels, and 10 571 its won pixel.  32 threshold does not help on these species. Cut-off size makes sense separately from the relief, with a threshold and transition for distant oils.

## What remained unknown

Filmed still footage and one diagnostic frame in the view. The price of GPU options, the behavior of the story when moving and the coincidence of visible parts after the division of the tree require a separate acceptance. ID the meter is the whole material, so the meter can detect the disappearance of the entire crown or wood, but does not by itself prove the preservation of each tier. With a larger base, the previous barrier area threshold would have missed more small copies. In the calculation, the contents of the depth are fixed and this side effect is excluded. Shadows, GI and spruce appearance in the task did not change.

## How did you think

[Plan of trees](../../../docs/trees-plan.md)  [price-test](tree-cost.md#summary) sets the same forest and camera position. For a forest with four levels, `fir_set.py forest --count 1024 --levels` left 1 007 fir on the ground and one single fir out of the forest. The arrangement and five full GLB coincided with the breakdown of the price. The four levels of 400, 200, 100 and 50 pixels. The set is on Ryzen in `~/gothic-ai/tree-hidden/content/tree-hidden-1024`.

 `[INTERNAL] treeOcclusionProbe=1` or `JIVAT_TREE_OCCLUSION_PROBE=1` was used to diagnose the virus after normal `shot`. She drew an extra frame to the end of GBuffer and instead of normal wrote in an integer purpose the number of the instance of the winning fragment. The relief had a common number. The initial depth of the screens, all HiZ mips, the final depth and ID GBuffer, spheres, boxes, matrices and mellets ranges were recorded. The depth of the previous frame and its matrix were taken from the usual `shot`.

[Calculation script](tree-hidden.py) repeats the check of six planes and HiZ on CPU according to the recorded parameters. Wood and crown clusters with one root position are considered to be one spruce. If none of their numbers won a pixel in GBuffer, spruce is among the zero-pixel fir trees. Single spruce excluded from forest. The main type of profile counters include its. The pixels are counted to water, clear passage and TAA. The footage was not visually assessed.

 Ryzen is running `perf-trees.bench` content unchanged. The copy name `streaming-flythrough.bench` includes the profile of the frame in `scripts/ryzen.sh`. The game run took 170 with and ended with the code 0. No second run for object numbers needed. Raw data and profile are outside git  `/mnt/shared/gothic-ai/tree-hidden/runs/probe`. Diagnostics Mode works on images after `perf stop`, outside profile windows.

The calculation is repeated from the root of the repository. In this worktree, local copies of GLB with `meshes.json` and measurement files are in the following folders.

```sh
SET=.bench/tree-hidden/geometry
RUN=.bench/tree-hidden/run
uv run --offline --no-project --with numpy python \
  reports/engine/2026-11-16-modern-trees/tree-hidden.py "$SET" \
  "$RUN/tree-hidden-3.txt" "$RUN/tree-hidden-4.txt"
```

## Step 3a: what's built

The main view chooses the smallest mipe, on which the rectangle crosses no more than two texels on each axis. The boundaries of the projection are limited by the visible screen. The upper border is included, including when the exact hit on the edge of the tiles. Comparison is with the maximum of crossed teksels in the former pyramid `R16`. Spheres projection takes into account the shift of rasterization TAA. Geometry with skinning, morphing, tapes or thickness retains the previous HiZ solution, as its tops can go beyond the rest box. Deformable tissue still bypasses inspection of this box.

For the material of the tree, the box is taken along the tops of the slugs of the selected GLB. The trunk, branches and needles add to the stock its limit stroke with the same three attenuation coefficients as the top shader. With `JIVAT_TREE_WIND_FADE=0`, the stock is taken full swing. The size of the pyramid, the passage of the barriers, the sphere of cut-off and the choice of levels are saved. `JIVAT_HIZ_PRECISE=0`  `[INTERNAL] hizPrecise=0` returns the previous check and box. The environment variable takes priority. At the start, a single value is logged.

The sample now records the cluster's ID per pixel, including the relief. The `tree-hidden-N.decisions.u32` file contains for each cluster the bits of three solutions (old rule, new, new with the old box), signs of HiZ and drawing, the number of obstacles and the number of triangles in the cluster removed. Triangles are counted according to the same packaged indexes as when drawing. `JIVAT_TREE_OCCLUSION_PROBE=2` draws according to the old rule and saves both GPU solutions for one shot. `tree-hidden.py` crosses the ID of winning clusters with ID clusters that would remove the new rule. A separate reconciliation compares GPU solutions for clusters of fir trees with the calculation of CPU on recorded boxes and pyramids.

In the nested box, the nearest depth does not get closer, and the smallest suitable mips coincide or the nested box takes a smaller one. All of her selected texels are inside the cover of the previous box. The maximum depth does not increase. Reconciliation compares solutions for both boxes with an accurate sample.

### Rule included

`perf-trees.bench`, Ryzen, RTX 3080, 2560×1440. Restored 1 007 fir and one single spruce from `tree-hidden-1024`. Five full GLB matched the standard SHA-256The placement coincided by chance. Four rough levels obtained with the same random thinning as in the exploration. Recalculation of archival frames on the restored set gave the original 744 / 439 firs and 5 553 886 / 1 419 645 zero-pixel triangles.

| Type | Feedback footage | `main_clusters` | `main_meshlets` | `main_canopy_clusters` | `main_canopy_meshlets` | Frame p50, ms | `GBuffer` medium, ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| Inside | 403 | 5 292 | 272 270 | 750 | 230 756 | 18,820 | 7,578 |
| 30 m | 810 | 6 116 | 167 862,5 | 671 | 133 572 | 9,851 | 3,891 |
| 100 m | 861 | 6 380 | 146 909 | 826 | 117 817 | 9,273 | 2,987 |
| 300 m | 974 | 16 734 | 110 491 | 937 | 49 099 | 8,127 | 2,147 |
| The hero's passage | 432 | 4 310,5 | 158 776 | 396,5 | 133 819,5 | 20,984 | 7,894 |

The counters in the table are given by medians. Neighboring footage with 100 m gave 825–829 clusters of crowns, with 300 m — 935–937. Test footage has been given 826 / 937. For all materials of firs CPU and GPU selected  1 620 / 1 838 clusters are exactly zero-decision.

| Type | Spruce with zero pixels, exploration 3 | Their meslets, exploration → 3 | Their Triangles, Exploration → 3 |
|---|---:|---:|---:|
| 100 m | 744 → 666 | 108 663 → 94 815 | 5 553 886 → 4 840 514 |
| 300 m | 439 → 390 | 27 465 → 22 085 | 1 419 645 → 1 140 131 |

On the same diagnostic frames, the new rule removed the 186 / 130 clusters of fir trees over and above the previous one 13 243 / 4 988 mellets and 682 286 / 259 831 triangles. The narrowing of the box with an accurate sample did not return any clusters. Across the scene, accurate verification missed 3 / 7 clusters outside the forest that weeded out the previous rule. They won 0 pixels on both frames.

### Checking on the won pixels

The second launch drew by the old rule. Three still frames and four continuous flyby points are captured at noon on a single 41 367 ms game tick close to peak gust. The first launch footage from 100 and 300 m also shows noon and wind phase  99 408 and 138 121 ms. The wind worked with normal attenuation. Flight points are taken through 0,8 / 2,3 / 3,8 / 5,3 from camera motion from view to 100 m up, above the crest. They were then brought to the trees by the trees.

| Type | Spice forests with pixels | Filmed in scene, clusters/mullets/triuges. | Filmed in the forest, clusters/mullets/triuges. | Violations, clusters/pixels |
|---|---:|---:|---:|---:|
| Inside | 38 | 77 / 215 / 9 548 | 2 / 107 / 5 438 | 0 / 0 |
| 100 m | 129 | 297 / 13 658 / 701 064 | 184 / 13 204 / 679 912 | 0 / 0 |
| 300 m | 542 | 175 / 5 392 / 279 543 | 133 / 5 113 / 266 138 | 0 / 0 |
| Passage 1 | 171 | 352 / 13 949 / 714 686 | 192 / 13 212 / 681 974 | 0 / 0 |
| Passage 2 | 244 | 403 / 15 725 / 806 294 | 221 / 15 205 / 782 562 | 0 / 0 |
| Passage 3 | 322 | 362 / 16 849 / 865 551 | 240 / 16 347 / 840 311 | 0 / 0 |
| Passage 4 | 430 | 286 / 13 208 / 674 560 | 165 / 12 996 / 667 609 | 0 / 0 |

On seven frames, CPU and GPU coincided all the decisions on clusters of oils. The new rule did not return any cluster of spruce beyond the previous one. The box narrowing did not return any clusters at an accurate sample.

One `gq quiet` `431c7d456aab` entry, two `scripts/bench.sh` game launches `perf-trees.bench`. The first one is 193 s, the second 90 s Both ended with code 0. Raw data, scripts, GLB, `shot-times.json` hashes and reconciliation results `/mnt/shared/gothic-ai/tree-hidden-3a/runs/20261119T120535Z/`. Set on Ryzen in `~/gothic-ai/tree-hidden-3a/content/tree-hidden-1024/`.

## Step 3b project

I suggest selecting the early set by the winners of the previous frame, stripping its depth again and checking the remaining clusters of oils on this fresh depth. For the second test, select the `R32F` pyramid with a 128×64 base at 2560×1440 and before 8×8 readings. In the 3 archive frame from the forest, this film captures 334 spruce and 3,49 million triangles. After re-rasterization of the early set, there are about 3,08 million savings triangles left. At the later points of the span, repeated geometry is more expensive than the removed one. Whether `GBuffer` will achieve the 2,5 ms goal, this calculation does not follow.

### Frame diagram and history

1. Leave it `visibilityPass(0) → drawHiZ → buildHiZ → visibilityPass(1)` step 3. Main view receives the previous list and order of submission. The usual barriers still fill the `zbuffer` and the state pyramid. Branch 3b only works with the result of the main type.
2. **Phase one.** Take from the list the regular opaque and alpha-tested `drawCommon` mesh, which in the last completed `GBuffer` had at least 16 wins on the grid with one pixel from the top of the list 4×4. Draw them in an already filled `zbuffer` only in depth. Take the same tops, skinning, wind, level, TAA jitter, alpha sample and threshold as the current `GBuffer` frame.  `pHiZ` has a different `MASK` coverage under TAA, so early recruitment requires a master shader depth specialization with a general alpha check. The set includes the usual mixes. In the 3 frame, only wood and crowns leave gaps in the near depth of the forest, and at 128×64 to 8×8, only 18 firs and 135,4 thousand triangles are removed.
3. **Phase two.** Build a separate pyramid from the current one `zbuffer`. Check only the remaining tree clusters with a valid box of the selected range of smacklets from the 3. Remove proven closed records, keeping order inside the original commands when sealed. One ordinary `GBuffer` color paints everything left, including an early set. The sequence of "grass → solid → alpha test → imposters → PFX" and the order of the remaining commands are preserved. Imposters write their depth in a fragmented shader and go the usual way. Branch 3b does not check animations, moving objects and other removal interferences at all.
4. After full `GBuffer`, before decals and water, the `R32U` extra target has a ID winner. The compute pass takes one fixed pixel from 4×4 and updates the cluster counters to GPU for the next frame. Grass, imposters, PFX and background give empty ID. If the fifth color target is not supported, or `R32F` storage image use 3. The cluster is in the early set in terms of the number of actual victories. If you count the drawing application, after the first frame, all the basic candidates would remain in the first phase forever.

History - two arrays of counters on current slots `DrawClusters`. Clean the recordable array before counting and reset the record when the reused slot is published in the same queue that updates the clusters. A new Chunk, a new cut node, or another /GLB range will have a zero history if the current record differs. Changing the mesh to an imposter and back also changes the record. Change of level and cut is selected exactly once in the regular way. History takes only clusters from the current list 3. At the first frame, change of world or size, break of sequence of the main view and jump of the camera in case of a change of the world or size (`Camera::cuts()`, `camHistory.continuous`) the frame is drawn by 3and it's setting up a new story. With a normal turn, a new hero position or a gust of wind, an early set may prove unsuccessful. Its current depth remains valid, and the cluster that opened is drawn in the same frame.

**Why do pixels persist.** For each pixel, depth after the early phase is the minimum depth of the previous barriers and depths of a subset of real fragments of the same frame. These fragments also participate in the final `GBuffer`. Therefore, the early depth can only coincide with the final or lie further. To remove the cluster, the lower limit of its depth must be strictly beyond the maximum of early depth by the *everywhere* texels covering its screen box. The maximum contains the far boundary of 1 in an unclosed pixel. There's no equal depth of failure. Expand coordinate intervals when transferring the box to clip space with a margin for the arithmetic of its angles and vertices. With positive lower `w` divide the intervals, expand the screen boundaries outwards to entire cells with a margin for rasterization, round down the lower limit of the depth with a margin of D32F, D24 or D16. If such an estimate cannot be established, there is a near-plane intersection or invalid coordinates, the cluster passes through the. Current matrix and box with wind speed limit are used for proof. Even history’s error cannot substitute the old depth of inequality.

In `LEqual`, a pre-recorded fragment is allowed to be re-recorded at the same depth. The rearrangement of the two color phases could change the winner at equal depth. One color phase with steady recording deletion leaves it the same. For this reason, early meds are destroyed a second time. Reproducing the depth of the past frame is suitable for choosing a set, but its holes and mismatch with moving geometry exclude a rigid failure.  HiZ for selecting a set would be an alternative to the target with ID. It requires reduction of full depth and re-evaluation of boxes, and by rough sampling sends to the first phase of a lot of closed crowns. The early rasterization and retest approach is used in Nanite and Bevy. [Nanite, SIGGRAPH 2021](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf), [Bevy 0.16](https://bevy.org/news/bevy-0-16/#occlusion-culling).

### Grain on saved footage

[Calculation CPU](tree-hidden.py) takes `PRECISE` from `decisions.u32` of the 3 step, including `verify` frames drawn according to the old rule. In intelligence, counting 3a for the tree served GLB, recorded matrices, wind supply and pyramid. Triangles are taken from the chosen GLB. Spruce is considered removed when all its submitted clusters are removed. The triangles also include partially removed clusters of firs with zero won pixels.

The archives contain the depth and matrix of the previous conventional image, but it does not have a ID. To approximate the early set, take the past depth in the centers of the 4×4 grid, translate the points into the current frame and count the current ID with the agreement of the depths to the current frame 0,00002. It's a heuristic just for calculation. The implementation will be ID of the actual winners of the previous frame. The first phase depth proxy takes `min(pre, main)` where the winner from the restored early set is recorded. The rest of the pixels remain `pre`. For the selected set, this is a weaker cover than the real rasterization, which sometimes will give a fragment of an early mesh behind another winner. In exploration, the marks of ordinary meddling are absent, so in the early set only known spruce and landscape are taken into account. Flight frames - different angles. Inside each pair, the usual picture and diagnostic are redrawn in almost the same camera pose. Continuous history of the turn or leap archive does not give.

Numbers in cells - completely removed spruces / thousand triangles. `64 / 128 / 256` — long side of the base, `2×2 / 4×4 / 8×8` - maximum readings on two axes. Take the smallest mip, which is placed in the specified block, with reading only crossed teksels. The calculation extends the boundaries by pixel on each side and shifts the near depth to 8 of the float32 machine epsilons towards the camera. The above conservative margin of error is required GPU.

| Type | 64, 2×2 | 64, 4×4 | 128, 2×2 | 128, 4×4 | 256, 2×2 | 256, 4×4 | Phase one pixels | Full depth pixels |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside | 213 / 1918,4 | 285 / 2659,4 | 213 / 1918,4 | 285 / 2660,2 | 213 / 1918,4 | 285 / 2660,2 | 378 / 4133,2 | 607 / 7858,4 |
| 100 m | 67 / 485,8 | 140 / 1166,8 | 68 / 492,7 | 170 / 1341,0 | 68 / 492,7 | 170 / 1341,0 | 239 / 1901,2 | 550 / 3907,3 |
| 300 m | 0 / 1,4 | 8 / 43,9 | 3 / 12,7 | 57 / 251,4 | 3 / 12,7 | 65 / 274,9 | 127 / 534,3 | 157 / 631,4 |
| Passage 1 | 64 / 326,5 | 83 / 532,7 | 64 / 327,2 | 106 / 661,2 | 64 / 327,2 | 106 / 661,2 | 195 / 1236,4 | 466 / 2895,4 |
| Passage 2 | 16 / 81,0 | 90 / 645,4 | 16 / 81,0 | 103 / 728,0 | 16 / 81,0 | 104 / 728,7 | 178 / 1283,9 | 420 / 2773,6 |
| Passage 3 | 4 / 35,0 | 51 / 425,3 | 4 / 35,0 | 69 / 528,7 | 4 / 35,0 | 69 / 531,0 | 127 / 944,7 | 274 / 1812,6 |
| Passage 4 | 0 / 1,6 | 19 / 144,0 | 0 / 1,6 | 46 / 297,0 | 0 / 1,6 | 46 / 297,0 | 111 / 767,1 | 203 / 1329,4 |
| 100 m, 3 measurement | 65 / 371,4 | 101 / 736,3 | 66 / 377,6 | 120 / 855,2 | 66 / 377,6 | 121 / 860,7 | 182 / 1305,9 | 495 / 3332,8 |
| 300 m, 3 measurement | 0 / 1,4 | 8 / 43,9 | 4 / 14,1 | 58 / 248,9 | 4 / 14,1 | 67 / 273,8 | 129 / 538,2 | 158 / 629,2 |
| Inside, intelligence | 0 / 1,5 | 0 / 5,2 | 0 / 1,5 | 0 / 6,7 | 0 / 1,5 | 0 / 6,7 | 29 / 271,3 | 602 / 7745,2 |
| 30 uh, reconnaissance | 0 / 0,0 | 41 / 684,5 | 0 / 0,0 | 41 / 684,5 | 0 / 0,0 | 41 / 684,5 | 126 / 2022,8 | 126 / 2025,1 |
| 100 uh, reconnaissance | 13 / 80,8 | 33 / 290,2 | 13 / 82,3 | 56 / 415,1 | 13 / 82,3 | 56 / 415,9 | 115 / 904,3 | 492 / 3321,6 |
| 300 uh, reconnaissance | 0 / 0,0 | 8 / 42,5 | 2 / 9,3 | 54 / 236,9 | 2 / 9,3 | 62 / 259,7 | 119 / 501,2 | 161 / 629,6 |
| Hero's passage, reconnaissance | 30 / 317,1 | 52 / 562,7 | 30 / 317,1 | 52 / 562,7 | 30 / 317,1 | 52 / 562,7 | 105 / 1365,7 | 256 / 3884,0 |

The same test of the first phase at the limit to 8×8.

| Type | 64, 8×8 | **128, 8×8** | 256, 8×8 | 512, 8×8 |
|---|---:|---:|---:|---:|
| Inside | 317 / 3303,5 | **334 / 3491,2** | 334 / 3492,0 | 334 / 3492,0 |
| 100 m | 145 / 1222,9 | **189 / 1506,4** | 201 / 1599,1 | 201 / 1599,1 |
| 300 m | 8 / 43,9 | **57 / 251,4** | 101 / 416,7 | 106 / 442,6 |
| Passage 1 | 84 / 545,6 | **118 / 760,5** | 142 / 882,0 | 145 / 899,1 |
| Passage 2 | 98 / 733,0 | **120 / 896,1** | 142 / 1010,4 | 143 / 1018,0 |
| Passage 3 | 55 / 471,0 | **84 / 632,8** | 93 / 684,8 | 93 / 684,8 |
| Passage 4 | 25 / 210,0 | **71 / 478,6** | 85 / 552,3 | 85 / 552,3 |
| 100 m, 3 measurement | 103 / 759,1 | **130 / 937,1** | 145 / 1025,9 | 145 / 1026,6 |
| 300 m, 3 measurement | 8 / 43,9 | **58 / 248,9** | 104 / 420,1 | 108 / 441,8 |
| Inside, intelligence | 0 / 5,2 | **9 / 76,2** | 11 / 89,4 | 11 / 89,4 |
| 30 uh, reconnaissance | 84 / 1376,7 | **86 / 1400,8** | 86 / 1400,8 | 86 / 1400,8 |
| 100 uh, reconnaissance | 35 / 313,4 | **83 / 654,3** | 96 / 734,6 | 97 / 739,3 |
| 300 uh, reconnaissance | 8 / 42,5 | **54 / 236,9** | 98 / 396,5 | 101 / 408,3 |
| Hero's passage, reconnaissance | 65 / 703,4 | **68 / 736,5** | 68 / 736,5 | 68 / 736,5 |

The pixel limit uses all current depth, including the future second phase. At full depth, 128×64 and 8×8 shoot from inside 574 spruce/ 7,12 million triangles hero 251 / 3,73 million. This is the limit for this graininess with full coverage of the first phase.

In the first phase of 128×64, the transition from 4×4 to 8×8 added 49 firs and 831 thousand triangles from the inside, 16 firs and 174 thousand on the hero's pass. Moving to 256×128 at 8×8 adds 748 triangles from the inside and nothing on the hero's pass. The maximum gain of this base is visible at 300 m, another 46 firs and 171 thousand triangles. Continued transition to 512×256 gives up to 26 thousand triangles. With 2×2 and 4×4 on all 14 frames, 256 and 512 database solutions yielded the same numbers. 128×64 it is divided into eight memes and a current breakdown dispatch. 256×128 requires the addition of the ninth binding of the mipa.  512×256 requires a breakdown of the upper reduction into groups and separate synchronization.

For 128×64, the average for the verified cluster is 2,93–3,29 reading at the 4, 5,36–9,25 at 16 and 5,38–28,94 at limit 64. Phase one pixel sample – average 1 763–171 340 readings depending on the type of reading. No one has removed a single pixel won on the recorded data.

It's a repetition `meshes/` from `~/gothic-ai/tree-hidden-3a/content/tree-hidden-1024/` on Ryzen file `tree-hidden-N.*` from `/mnt/shared/gothic-ai/tree-hidden-3a/runs/20261119T120535Z/{verify,profile}/` and `/mnt/shared/gothic-ai/tree-hidden/runs/probe/`. Local Copies with Local Copies with Installed NumPy.

```sh
P=.bench-out/tree-hidden-3b
python3 reports/engine/2026-11-16-modern-trees/tree-hidden.py --history "$P/content" \
  "$P/three-a"/verify/tree-hidden-[1-7].txt "$P/three-a"/profile/tree-hidden-[1-2].txt \
  "$P/recon"/tree-hidden-[1-5].txt
```

### Consumers of depth

Passage of the barriers preserves the former materials, the threshold of the area and the depth of the early test. The Pyramid is built before the early phase 3b. It will be read by `vsm_cull_lights.comp` when choosing lamps and `surf_culling.comp` when cutting off surfles. They have all the old conservatives.  VSM page markup, surf highlight, SSAO and grass contact read the full results `GBuffer`. The grass is still drawn once before the relief. Early fir fragments can pre-close distant material, and equal depth still passes. Raster lists of shadows GI and the rays don't get solutions 3b. `stashSceneAux` after lighting, it gets a full opaque depth. The water is tested by it, writes its depth, and transmits both versions to the reflections in the same way.

### Price unmeasured

- **Second visibility.** 63 168 slots in `verify` recording over 48 B - 2,89 MiB and 987 groups over 64 stream for complete bypass. I propose to transfer to the second check the compact records of only the remaining spruce clusters, about 1,5–1,9 thousand on the main types. This is up to 32 groups and 128 thousand `R32F` readings at 64 per write. The order is maintained by a steady consolidation of previous lists within affected teams. If you run through it all 272 270 records of the main type from the profile inside the forest, reading and writing 16 B on the record will give you up to 8,31 MiB. The early-list working buffer can be reused at sealing, it reserves 16 B for capacity mesh and 20 B for command.
- **Re-rasterization and goals.** Color `GBuffer` split would add one full Store+Load of all goals.  2560×1440 s D32 and RG16F is 112,50 MiB without ORM or 140,625 MMB ORM.  RGBA16F instead of RG16F would add another 28,125 MiB. The project leaves color targets in one pass and adds only Store+Load depth, 28,125 MiB for D32 or 14,0625 MiB for the first time D16. Repeated rasterization of early winners should be considered separately. She has a depth test and fragment processing cheaper than the color `GBuffer`, but she still pays for tops, cards and alpha checks.
- **pyramid.** One additional construction, 3 686 400 input texels, up to 14,0625 MiB reading D32.  `R32F` 's complete chain for 128×64 takes 43 692 B. The pyramid is built once as before. Building a second pyramid is not necessary for history.
- **History.** Two uint32 arrays on 63 168 slots occupy 505 344 B.  `R32U` adds 14,0625 MBI and one logical memory Store. The calculation takes 230 400 values, up to 0,879 MBI reading without taking into account transaction size and atomic records. Total fixed logic traffic at D32 – about 57,1 MMB per frame before sealing and meters. This is the number of bytes by format, the actual traffic depends on compression, cache and backend.

| Type | Filmed in GBuffer, thousand triugas. | Repeat, thousands of triugal oils + top of others | Remainder, thousand triugas. |
|---|---:|---:|---:|
| Inside | 3491,2 | 410,9 + 0,8 | +3079,6 |
| 100 m | 1506,4 | 461,5 + 26,0 | +1018,9 |
| 300 m | 251,4 | 133,5 + 95,1 | +22,8 |
| Passage 1 | 760,5 | 623,4 + 33,8 | +103,2 |
| Passage 2 | 896,1 | 799,8 + 39,8 | +56,4 |
| Passage 3 | 632,8 | 1028,6 + 50,4 | −446,2 |
| Passage 4 | 478,6 | 1365,7 + 52,3 | −939,4 |
| 100 m, 3 measurement | 937,1 | 632,3 + 29,5 | +275,3 |
| 300 m, 3 measurement | 248,9 | 143,4 + 96,6 | +9,0 |
| 30 uh, reconnaissance | 1400,8 | 2141,3 + unknown | ≤ −740,5 |
| Hero's passage, reconnaissance | 736,5 | 288,6 + unknown | ≤ +447,9 |

Top for others – 64 triangle on recorded slug. With a lower threshold for early 4 admission, the early firs on 300 m would themselves be worth 844 thousand triangles with 266 thousand taken. In this form, 128×64 samples give the same numbers as 4×4 and 8×8.  16 has 133 thousand early with 251 thousand shots. On the pass of the hero, the old archive allows you to evaluate the 68 of fir trees and no more than 448 thousand triangles of net economy. The decision on the benefit of the moving camera should be taken at a total price, since a large early set on the flyby and a weak margin on the 300 m can eat the winnings.

### Verification of implementation

Continue step check 3a in the normal sequence of personnel. On the screened frame, calculate solutions for the present depth GPU first phase, then perform the reference `GBuffer` 3a with all its clusters and ID. Before the benchmark, restore `zbuffer` to the depth of the standard barriers, otherwise an erroneous early fragment will affect the standard. Count the intersection ID the winners with the tags would be "shooted 3b". Separately on the same stage state, with the same history, wind, jitter and order of records compare depth and maps ID from the circuit on and from 3. The comparison also catches errors of the early alpha test and the change of the equid-deep winner. Update the story once in a real frame. Normal `shot` and repeated drawing for diagnosis do not replace sequence. In the file write counters and the first few coordinates in case of discrepancies, save large maps only for diagnosis in the archive git.

**Budget: 1 Start and 5 Minutes Ryzen** via `scripts/bench.sh` or `scripts/perf.sh`, `gq quiet`, with `--archive`. One scenario tests 248 frame pairs, 16 on each of the three fixed views, 32 in a row on a fast turn 16 around the jump (8 before and 8 starting from the jump frame), 120 through the nine-second pass of the hero with the wind and 8 in a row around four points of the flyby. Each block requires 0 of the removed clusters with pixels, 0 of the removed pixels and 0 of the discrepancies of the owner map and the depth in the pair. First frame check and jump must confirm history reset. Profile counters – clusters and early set mellets, checked and removed clusters, removed mellets. Exact triangles and pixels are needed in the sample, where the indexes are already read. The price in MS will remove the overall run after the step 3.

Before the window is allocated, the CPU contract checks the boundaries of tiles, the choice of the mip, the hole, equal depth, the near plane, the quantization reserve and the reuse of the slot. For mixed GPU visibility contract, check `gothic-wcb-contract --gpu` on Mac. If the implementation hits the `platform` layer, you also need one run of the island on Ryzen without a play window. The circuit is enabled by default on supported equipment. The `JIVAT_HIZ_HISTORY=0` or `[INTERNAL] hizHistory=0` switch must bypass the whole new path, including the additional target, and keep the 3 behavior beat. The environment variable takes priority. At the project stage, 0 launches of the game were performed.

## Step 3b: what's built

`DrawCommands` maintains the original visibility list 3. Previous `GBuffer` winners with 16 or more hits to the 4×4 grid form early list. The early passage writes the current depth using the same vertex or mesh- shader and the same alpha test material as the color passage 3b. The locks, early depth, and both color passages compute the position with a common code with current matrices, wind, and jitter and declare it `invariant`. Metal compile shaders with an invariant position with `preserveInvariance`. Early Pass and Final `GBuffer` Used `LEqual`.

From the early depths a separate pyramid of maxima is built `R32F`. At 2560×1440, her base is 128×64. Second check reads to 8×8 the squashed tree clusters are considered only the remaining static tree clusters with a box of the selected range 3. The lower depth limit takes into account the error of the transformations and format depth. The seal within the commands retains the original order of the meslets. Grass, imposters, particles and other passages receive the final frame in the previous sequence. Shadows of lamps, GI and other consumers continue to read the regular pyramid of barriers.

 `R32U` target stores ID of winning mesh cluster. ID imposters marked with a high bit for comparison with a breakdown 3they are outside the range that fills the story. Two arrays of pairs "counter, slot generation" protect against loading and range change. The first frame, the change of world or size and the camera jump start the story anew. Code in `drawcommands_history.cpp`, `renderer_hiz_history.cpp` and shaders `shader/hiz/hiz_history_*.comp`.  `JIVAT_HIZ_HISTORY=0` or `[INTERNAL] hizHistory=0` switch returns 3 path without purpose ID. The environment variable is more important. The threshold for early tolerance is set by `[INTERNAL] hizHistoryMinWins`, by default 16.

The main type profile writes `hiz_history_early_clusters`, `hiz_history_early_meshlets`, `hiz_history_tested_clusters`, `hiz_history_rejected_clusters` and `hiz_history_rejected_meshlets`. In the `tree-hidden-3b` scenario, the benchmark re-draws the standard barriers at a separate depth. Then `pMain` draw up a full list 3a and records owners for the purpose of normal through the sample 3. Verification GPU juxtapose ID and bits of depth with the same frame 3b and separately check the early depth at the same owner, including on crowns. Contract `gothic-wcb-contract --gpu` on Metal compares real passes 3and 3b after the wall for the landscape, solid mud and crown with alpha test.

### Acceptance 3b

Ryzen, Vulkan, RTX 3080, 2560×1440. Re-acceptance with the `pMain` standard passed in one run through `scripts/bench.sh` in the application `gq quiet` `640b728a507e`. The game worked out 161 with code 0. The test compared the 248 pairs and 914 227 200 pixels. In every pair 3and 3b receive one source list, camera, wind and TAA.

| Block | Personnel pair | Amount of clusters removed by personnel | Pixel crowns with the same owner in the early phase | Selected pixels/depth divergences/differences ID |
|---|---:|---:|---:|---:|
| Inside | 16 | 12 321 | 31 028 084 | 0 / 0 / 0 |
| 100 m | 16 | 6 608 | 2 703 001 | 0 / 0 / 0 |
| 300 m | 16 | 1 663 | 265 578 | 0 / 0 / 0 |
| Quick turn | 32 | 25 865 | 79 240 846 | 0 / 0 / 0 |
| Until the leap | 8 | 5 110 | 22 899 848 | 0 / 0 / 0 |
| After the horse race | 8 | 5 228 | 13 573 177 | 0 / 0 / 0 |
| Hero's Pass with the Wind, 9 s | 120 | 48 269 | 392 062 839 | 0 / 0 / 0 |
| Four points of passage | 32 | 8 583 | 8 640 675 | 0 / 0 / 0 |
| **Totally** | **248** | **113 647** | **550 414 048** | **0 / 0 / 0** |

 838 347 906 pixels with the same early and final owner the depth bits matched in all cases, including 550 414 048 pixels of the crowns. The early depth was nowhere near the reference depth. In the first frame after the jump, the story is dropped, early, verified and filmed clusters on the 0. The result of `hiz_history_verify` is `passed:true`. CSV and the journal is preserved in `/mnt/shared/gothic-ai/tree-hidden-3b/runs/verify-3a-reference/`.

 Mac contract `gothic-wcb-contract --gpu` compared the depth bits and the owners’ maps on three 64×64 sites with the standard depth of the barriers. Disparities 0. Inside the 32×32 control area, the landscape and solid mesh won over the 1 024 pixel wind crown and TAA won 670 pixels and left 354 pixels in the background. Step 3b is in place of the support provided by Metal. The island passed 900 frames and 4 border chunks, prohibited paths in 0 tracing from 1 486.

## The price of a step 3

On Ryzen, accurate verification saved 0,63–0,98 ms from the inside, with 100 m and on-pass. History saved 0,59–4,28 ms in five types. [Total step measurement 3](tree-optimization.md#total-step-measurement-3-2026-11-20).
