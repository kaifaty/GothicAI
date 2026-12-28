# Granularity of hidden needle weeding

25 november 2026. The goal of B1 is to win at least a 0,5 ms P50 frame inside a forest of 1 024 firs. ** 2 circle not to be run now. Budget – 0 game launches and 0 queue minutes.** The tier retains most of the geometric gain of the node test by **final** depth and allows you to skip the bypass. At the available early depth, even tighter sectors give only 0,331 ms of savings from the inside and 0,056 ms on the aisle even before the price of the test itself. Previous two-phase experience with upper branches tested close circuit and did not give a reproducible frame win. [Diagnostics B1](tree-8ms.md#diagnosis-b1-hidden-needles-by-the-depth-of-the-past-frame), [prototype B1](https://github.com/kaifaty/GothicAI/pull/1803).

## Staff and rule

 `tree-8ms-b1-diag/output-clean/` saves 38 lines of counters, and `tree-8ms-b1-proto/output-abba/` saves profiles and one incomplete acceptance clip. There are no raw depth maps and ID from these launches.  `fir-view1-pixels-20261122T184646Z` has one frame from the inside (`1287`, `11644`, 1280×720) and the actual list of crowns and their feed. The matrix of this frame is recovered from the camera team and the engine perspective. The TAA phase is not written, so the projection box encloses all the 32 phase. For the passage and the second check, the `fir-bough-depth-20261122T201811Z` pair, `10141` and `27339` tics, with recorded VP, early and final depth and the ID. The four ID maps and the final depth in A/B matched in two scenes. The passage begins at the same point and in the same direction as B1. The archived frame is shot roughly through 5 with a hold forward, around 0,45 with after the B1 window, so this is one close-up shot along the route.

All archives have the same SHA-256 arrangement of oils.  GLB and JSON hierarchy matched B1. For a paired archive, the list of crowns is restored by selecting the frame and reconciling the counters of the previous count, the GPU bitset is not saved by instances. Re-bypassing 64 array slices coincided with the list of `trees.csv` for each served census tree, and for the pair - with reconstructed modes and feeding of each crown and the final GPU counters. In the full GLB profile of the pair considers 7 175 the original records per crown, census considers 781 the medlet. To bypass below, reads of an array of nodes from CPU replay are used, regardless of these feed units.

| Frame | Filed crowns/compact | All needle triangles | Compact feed units | Readings of Full Disclosure Check + Bypass |
|---|---:|---:|---:|---:|
| Inside, census | 398 / 360 | 4 435 028 | 599 542 | 267 610 + 724 580 = 992 190 |
| Inside, couple | 398 / 360 | 4 447 020 | 602 087 | 267 722 + 727 324 = 995 046 |
| Passage, couple | 281 / 244 | 3 655 016 | 451 250 | 166 534 + 535 219 = 701 753 |

The source boxes of the cut already include the wind stroke. On the tops and materials GLB restored the residual `cullPadding` **0,640183 cm**. It includes the admission of nested boxes `64 × 0,01 см`. The complete needles of the initial mesh coincided in positions and colors of the vertices with the original needles of the hierarchy. The crown box includes the original needles and all the roots of the cut. The projection of eight angles is extended by the error of transformations, the projection with a gap at the near plane retains the supply. From the depth of the frame is built the base of maximums `R32F` 128×64. On 1280×720, the Texel contains up to 16×16 pixels. The test takes **each** crossed texel with field in 1 px. Failure requires that the nearest depth of the box minus one step of D16 strictly exceeds the maximum. Background and missing texel rule out rejection. Outside frame boxes are counted separately and are not included in the hidden share. [Shayder B1](https://github.com/kaifaty/GothicAI/blob/a87492476f7eca4f80fc7ff3b666b43ab5356118/OpenGothic/shader/materials/tree_bough_hiz.glsl), [construction HiZ](../../../Jivat/shader/hiz/hiz_pot.comp), [exporter's box](../../../scripts/content/mesh3d/blender/fir_hierarchy.py).

## How much work does the final depth cover

The triangles are taken from the entire needle feed, the proportion of selected nodes from the compact feed, the fraction of the bypass from all the readings from the previous table. Crohn may miss both a full disclosure check and a bypass. In the set of 12 tiers height 1,5 m and 36 root sectors width 120°. The root binding to the tiers was verified by the original fir cards (`fir-a`, seed 7) and the exporter's grid. The sector combines boxes of all descendants, a whole tier - boxes of three of its sectors. For tiers in the model, a full disclosure check is maintained so that the full or compact crown regime remains the same. The proportion of tier bypass shows readings relating to the removed subtrees, provided that the root mask is available up to `boughWalkSlice`. Actual refusal of readings and the price of processing the boundaries of segments depend on the implementation of the.

The group model takes the selected nodes from 2, 4 or 8 in a direct order of bypass within the tree, GLB primitive and size class. The group tail allows for less filling. Working mix-shader receives groups after atomic recording in common commands, there are possible nodes of different trees. The order of these records is not in the archive. The group serves as a reproducible estimate of one local layout. It and a separate node are ready after the bypass, so the economy of bypassing them is zero. [Circumvention](../../../Jivat/shader/materials/tree_bough_cut.glsl), [bag-packing](tree-bough-lod.md#cheap-cut-out-drawing).

| Scene | Unit | Hidden triangles | Proportion of compact selected nodes | Readings bypass available for skip |
|---|---|---:|---:|---:|
| Inside, census | crohn | 1 202 052 (27,10%) | 41,34% | 394 380 (39,75%) |
| | tierus | 1 615 052 (36,42%) | 55,70% | 413 252 (41,65%) |
| | Level sector | 1 676 577 (37,80%) | 57,75% | 427 254 (43,06%) |
| | Group | 1 721 318 (38,81%) | 59,24% | 0 |
| | Node | 1 753 715 (39,54%) | 60,36% | 0 |
| Inside, couple | crohn | 1 155 086 (25,97%) | 39,56% | 380 324 (38,22%) |
| | tierus | 1 620 726 (36,45%) | 55,64% | 414 382 (41,64%) |
| | Level sector | 1 670 556 (37,57%) | 57,29% | 425 744 (42,79%) |
| | Group | 1 720 156 (38,68%) | 58,95% | 0 |
| | Node | 1 754 636 (39,46%) | 60,12% | 0 |
| Passage, couple | crohn | 690 996 (18,91%) | 31,66% | 224 087 (31,93%) |
| | tierus | 1 052 957 (28,81%) | 48,24% | 265 458 (37,83%) |
| | Level sector | 1 061 386 (29,04%) | 48,63% | 267 160 (38,07%) |
| | Group | 1 116 715 (30,55%) | 51,06% | 0 |
| | Node | 1 149 154 (31,44%) | 52,51% | 0 |

Among the 256 removed census crowns, there is no winning needle pixel ID. Archival 82,77% Triangles in Trees Without Winning Pixels include Boxes whose Clearances Cannot Prove Failure. Archived B1 at the depth of the previous frame gave for the node 39,50% inside 32,35% passway (ranges 39,34–39,80% and 30,05–36,88%). The share of nodes in the compact feed there was 60,19% and 52,99%. Proximity to the count confirms the order of magnitudes. For other granularities, there are no consecutive frames saved. ID the initial images do not distinguish between individual sectors or nodes, their failure is checked by inequality in depth. [Census diagnostics](tree-8ms.md#result).

At **early**, the depth of the paired archive with three fully exposed crowns in the screens are the same tests shoot inside 3,01% / 8,72% / 12,26% / 17,01% / 23,52% triangles in table order. On the aisle — 0% / 1,43% / 2,56% / 4,54% / 8,20%. Sector skips 140 196 and 25 798 readings. The early depth of this old build includes additional barriers, so the result cannot be carried over to the regular early set 3b. It shows why substituting the final depth at the beginning of the cut overstates the effect on the existing passageway.

## Price model RTX 3080

Calibration by A1/B1 from #1803. Inside/on the P50 `Bough-cut` pass in A1 — 0,610 / 0,370 ms. B1 added 1,591 / 1,843 ms of this pass at 601 267 / 451 064 Compact Nodes for Diagnostics. This is 2,65 / 4,09 NS on the candidate node along with projection, early output and writing. Archive doesn't count the sample `texelFetch`. The average number of samples per box is taken from the offline repeat node of the same scene. The test for a large box is scaled by `число коробок × среднее число прочитанных текселей`, including the first failed texel when circumvented in line order. To assess the sensitivity, we also consider the option in which the price is determined by the number of projections. Two scores give the range of the model, not the confidence interval GPU.

| Scene | Unit | Testing `Q` | Read the texels `X` |  `Q` / `X` test, MS | Savings bypass / GBuffer, ms |
|---|---|---:|---:|---:|---:|
| Inside, couple | crohn | 398 | 21 770 | 0,001 / 0,011 | 0,233 / 0,520 |
| | tierus | 4 320 | 96 190 | 0,011 / 0,047 | 0,254 / 0,729 |
| | Level sector | 12 960 | 207 852 | 0,034 / 0,102 | 0,261 / 0,752 |
| | Group | 78 890 | 961 567 | 0,209 / 0,473 | 0 / 0,774 |
| | Node | 602 087 | 3 240 503 | 1,593 / 1,593 | 0 / 0,790 |
| Passage, couple | crohn | 281 | 14 807 | 0,001 / 0,012 | 0,118 / 0,311 |
| | tierus | 2 928 | 61 231 | 0,012 / 0,049 | 0,140 / 0,474 |
| | Level sector | 8 784 | 133 608 | 0,036 / 0,107 | 0,141 / 0,478 |
| | Group | 58 937 | 663 116 | 0,241 / 0,532 | 0 / 0,503 |
| | Node | 451 250 | 2 299 084 | 1,843 / 1,843 | 0 / 0,517 |

Roundup numbers scale A1 by share of missed readings. The GBuffer model takes 0,45 ns to the triangle taken. An independent B1 score gives 0,48 / 0,65 ns, but includes a change in GBuffer order and price overall. The price of re-checking scales from 0,666 / 0,666 ms at 362 601 / 237 714 deferred nodes using the number of hidden boxes of the current count as the number of postponed boxes. Pyramids - conditionally constant price for a frame of this size. In raw profiles, the final pyramid was occupied by 0,014 ms, fresh - 0,219 / 0,250 ms. P50 sum of two passes in the frame - 0,234 / 0,268 ms. Fresh label may include waiting for dependencies.

| Unit | Inside, only history | Inside, two phases | The passageway, just history | Passage, two phases |
|---|---:|---:|---:|---:|
| crohn | −0,74…−0,73 | −0,52…−0,51 | −0,41…−0,40 | −0,16…−0,15 |
| tierus | −0,96…−0,92 | −0,73…−0,70 | −0,59…−0,55 | −0,33…−0,29 |
| Level sector | −0,96…−0,90 | −0,72…−0,66 | −0,57…−0,50 | −0,30…−0,23 |
| Group | −0,55…−0,29 | −0,24…+0,02 | −0,25…+0,04 | +0,09…+0,38 |
| Node | +0,82 | +1,70 | +1,34 | +2,26 |

The minus sign means a gain of GPU in ms. For census, the two phases are close. The crown gives −0,55…−0,54 ms, tier −0,73…−0,69 ms sector −0,73…−0,66 ms, group −0,25…+0,01 ms, node +1,70 ms. History Column – Optimistic Assessment with One Final Pyramid. The two phases assume that the entire failure from the final depth is found from history and confirmed by a fresh pyramid, without additional recovery commands. The phases and labels themselves may overlap. In real B1, the inside of the P50 frame grew by 1,639 ms, on the pass - by 1,790 ms. The time of the full frame by the sum of the marks is not predicted.

In coarse units, linear extrapolation makes rechecking too cheap. In the `fir-temporal-depth-20261122T205040Z` archive, they already laid the upper branches until they were bypassed, checked by a fresh pyramid and finished drawing the past ones. Two zero difference test frames removed 567 491 / 329 802 triangle, restored 3 226 / 610. The recheck with the do-drawing took an average of about 0,17 / 0,16 ms. If you substitute this price instead of proportional, the expected gain of the tier from the inside decreases to about 0,53–0,57 ms even before the price of maintaining order and loss of coverage from the transition from the final depth to early. In that ABBA, the median of the frame changed to +0,541 / −0,059 ms from the inside and +0,327 / +0,116 ms on the aisle. Spatial screening of the upper branches from the `fir-root-abba-20261123T090744Z/timing/` archive with a sample up to 2×2 texels also did not confirm a steady frame gain.

## When weeding is safe

The reserve protects the geometry to be tested, including both sides of the cut transition and wind offset. The shield from the old frame can move itself, change the alpha mask, go to another cut or open a gap between itself and the neighboring trunk due to parallax. Even a camera with a moving screen can make a mistake. Checking only the past final depth does not prove a refusal in the current frame. For a large box, a mistake can remove an entire crown or sector per frame. [Two-phase selection in Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf).

History is good for choosing candidates. A sufficient condition for final failure is a fresh depth test from a subset of guaranteed drawn fragments of the same frame. This depth at each point is the same or farther than in the full frame. Clearly a farther box could not give a winner in any covered texel. If the early pyramid already has a suitable current coating, a separate recheck pyramid is not needed. V 3b compact needles are not drawn in early depth, and its staff shader history writes ID 0. To add compact screens, you need ID kroner, a deep version with current cut, wind, alpha test and jitter, as well as a budget for their disclosure and rendering. [Passage 3b](../../../Jivat/common/graphics/renderer_hiz_history.cpp), [shader](../../../Jivat/shader/CMakeLists.txt).

In the re-examination of history, only successive frames of the same kind, world, resolution, and projection are given. Leap swift (>5 m or >30° over-frame), teleport, manual reset, change of world or permissions lead to a regular feed on the first frame and recording a new support. In normal motion, historical classification may be skipped if the projection shift is greater than one tile 16×16. This threshold limits attempts, the final failure is confirmed by the current depth at any displacement. For an unknown state, changing slot generation or indefinite projection, the standard path is again used. [Camera threshold](../../../Jivat/common/graphics/taa.h).

V 3b past ID they just chose the early screens. The dropout checked the current depth, then went one `GBuffer` with the same order. The result is 248 pairs, 914 227 200 pixels 113 647 failures by cluster for all personnel 0 Lost Pixels and 0 Differences of Depth and ID. On the first frame after the jump, the early list and rejections are empty. Two phases of `GBuffer` B1 color can change the winner at equal depth `LEqual`.  B1 check recording interrupted on teleport before unloading steam. [Acceptance 3b](tree-hidden.md#acceptance-3b), [acceptance B1](https://github.com/kaifaty/GothicAI/pull/1803).

## Decision on the circle 2

Return to B1 is worth when there is a cheap current depth with sufficient coverage of needles. Then start with the whole tier. It requires three times fewer tests than the sector and shoots 97% of its triangles from the inside at the final depth. Check the **up to** `boughWalkSlice` tier, keeping the choice of a full or compact path, and give the past records in one `GBuffer` in the original order. When resetting, unknown projection, on the full crown without separate feeding and outside the main view, a standard path is used. Repeating a scheme with history as the only reason for refusal is dangerous. Preserved early depth does not give enough gain. The option with a new fresh pyramid and re-drawing leaves too little stock at the price from the inside and noticeably less on the aisle. The stock model does not justify another game launch.

If such a depth source appears in another job, acceptance of the candidate requires 0 of the lost pixels of the removed units, bit depth and ID to TAAU on the same ticks and a regular feed on the first frame of each reset. A separate inspection will be needed for the sector ID. Needed from the inside, a passage with wind and cut change, turn, teleport, manual reset and size change. In synchronous clips on the crown area, measure the average absolute brightness change relative to the median in the 61 frame window. Local peak threshold — ×1,5. Requirement - zero additional peaks from the dropout, suspicious frames are checked with pairs and ID before compression. The price is calculated by P50 of the frame separately from the verification drawing, the goal of winning from the inside ≥0,5 ms. [Measure of leaps](../../../scripts/content/fir_bough_pops.py).

## Reproduction

In Ryzen, the initial data are under `/mnt/shared/gothic-ai/`.

- `fir-view1-pixels-20261122T184646Z/` — `capture/snapshot/{pixels-depth.u32,bough.u32,frame.txt}`, `analysis/trees.csv`, placement and checksum.
- `fir-bough-depth-20261122T201811Z/abba/` —  `comparison/{inside,walk}-{A,B}.u32` pairs, `*-vp.txt` matrices, owners, `*.csv` counters and scenario. The six planes of each pair are ID, final depth, color, normal, ORM and early depth.
- `tree-8ms-b1-diag/output-clean/` — `samples.json`, `summary.json` and confirmation of matching of the feed counter. `tree-8ms-b1-proto/output-abba/` — `partial-a1-b1.json` and raw CPU/GPU profiles.
- `fir-temporal-depth-20261122T205040Z/abba/` — pre-test, `comparison/{inside,walk}.csv`, `run/report.md`.
- `tree-8ms-cull-granularity/` —  `fixture/` tested set with SHA-256, restored crown lists and original conversion to `pair/analysis/final-depth/`, raw meters and model results in the `result/`.

The scripts use Python ≥3.11 and NumPy. Teams read only archives and write JSON to the specified directory. [Offline recount](tree-cull-granularity/recount.py), [model](tree-cull-granularity/model.py).

```sh
archive=/mnt/shared/gothic-ai
bundle="$archive/tree-8ms-cull-granularity"
script=reports/engine/2026-11-16-modern-trees/tree-cull-granularity
result=.bench-out/tree-cull-granularity/result
python3 "$script/recount.py" "$archive/fir-view1-pixels-20261122T184646Z" \
  "$archive/fir-bough-depth-20261122T201811Z" "$bundle/pair/analysis/final-depth" \
  "$bundle/fixture" "$result"
python3 "$script/model.py" --scene inside "$result/inside.json" \
  "$archive/tree-8ms-b1-proto/output-abba" "$archive/tree-8ms-b1-diag/output-clean"
python3 "$script/model.py" --scene hero "$result/walk.json" \
  "$archive/tree-8ms-b1-proto/output-abba" "$archive/tree-8ms-b1-diag/output-clean"
```
