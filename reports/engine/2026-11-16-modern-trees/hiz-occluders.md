# Crohns outside the gates

Date: 2026-11-18.  1 [measure](tree-optimization.md#3-procedures) Step to Cheaper Forest. The goal is to remove the crowns of new trees from the `HiZ-occluders` barrier passageway. A price test showed that on the forest of 1 024 fir this passage is +1…4,4 ms. Crohn of cards with alpha-checking is a bad barrier: it has holes, and the trees on the island already hide the relief. Unreal and it also does not take the leaves into the walls ([research](research/opt_shadows_rt_wind.md#4-hiz--occlusion-with-foliage)).

**Outcome.** In the forest of 1 024 fir trees, the passage of the bars fell to the level of control without fir trees: inside the forest 4,10 → 0,09 ms (0,07 ms). The frame became shorter in all kinds: inside the forest at 3,1 ms, in the hero's passage at 3,9 ms from 30 m to 2,1 ms, from 100 m to 0,9 ms  300 m at 0,2 ms. Cut-off of the main species has not changed: the meslets passed by 0–0,25 % more. But `GBuffer` rose in price on 0,2–0,8 ms in three of five types: the depth of the passage of the barriers served as an early test of depth. By brief, it's a stop with a question — [section 4](#4-what-to-decide).

## How it works now

- **What it does.** The leaves of the tree in the regular passage of the barriers do not fall. At step 3b a separate deep phase for a portion of the crowns and its own pyramid. [Step 3b](tree-hidden.md#step-3b-whats-built). Wood leaves are `"foliage": {"anchor": "tree"}` and alpha-tested material. The bark of the same tree is a solid material, it remains a barrier. Beams (`foliage` anchored with `line`), alpha-tested original foliage and trees sewn into the world's mesh are also shields ([section 3](#3-original-bundles-and-foliage)). `GBuffer`, the shadows and rays draw the crown as before.
- **Design.** While the material is collected in the basket, `DrawBuckets::commit` puts it a bit `BK_CANOPY` - at any position of the switch. The switch puts in the flags of the stage `VF_HIZ_NO_CANOPY`. The `visibility_pass.comp` Visibility Passage as Barriers (`VF_HIZ`) with this flag skips the basket cluster with the `BK_CANOPY`. The drawing command is common for all baskets with the same pipelines, so the krone cannot be distinguished by command: the decision is made by cluster. They also had hair stripped from the walls earlier (`BK_STRAND`).
- **Counters.** The frame profile (`perf.sh`, `JIVAT_ENABLE_FRAME_PROFILE`) considers how many clusters and mellets of the main type have been cut off and how many of them are crowned: `main_clusters`, `main_meshlets`, `main_canopy_clusters`, `main_canopy_meshlets`. They are considered to pass `Visibility-stats` (`visibility_stats.comp`, 0,03–0,04 ms) in the frame slot buffer visible to the processor. Reads their CPU when the slot fence is passed, without waiting. Without a profile, this passage will not start.
- **Modules.** `common/graphics/hizoccluders.h` (switch, the rule is "it's a crown"), `drawbuckets.*` (`BK_CANOPY`), `sceneglobals.*` (`VF_HIZ_NO_CANOPY`), `shader/materials/visibility_pass.comp`, `shader/scene.glsl`; counter — `drawcommands.*` (`visibilityStats`), `shader/materials/visibility_stats.comp`, `common/frameprofile.*`.
- **How to disable.** `JIVAT_HIZ_SKIP_CROWNS=0` or `[INTERNAL] hizSkipCrowns=0`, the variable is the main. What is included, writes the `render: occluders without the crowns of trees` line in the game log.
- **What's being tested.** `gothic-material-texture-test` (`hizOccluderRule`: switch and what materials are the crown). Price and frames - [`hiz-occluders/run.sh`](hiz-occluders/run.sh) runner on the price sample test bench (`perf-trees.bench`), frame comparison — [`hiz-occluders/frames.py`](hiz-occluders/frames.py).
- **Limitations.** A dense forest without walls of crowns cuts off less behind it. And on this test bench, the difference is +1 percent of the clusters inside the forest, +3,6 percent in the aisle, almost all of them are pieces of landscape. `GBuffer` they are where the crowns overlap ([section 2](#2-measurement)).  Mac is not measured.

## 1. What's been figured out before the code

**The depth of the passage of the barriers is not only the pyramid.** `Renderer::drawHiZ` it cleans `zbuffer` and writes depth of barriers into it.  `buildHiZ` then builds a pyramid out of it. `drawGBuffer` this depth does not clear (`Preserve`) and draws with verification `LEqual`. So the passage of the barriers is also a partial depth prepass for `GBuffer`: a crown fragment, closed by a dense needle of another crown, is thrown to the shader of the material. Without crowns in the screens, this work goes to `GBuffer`, and it can go up in price. Remove the crown from the pyramid, but leave in the prepass, meaningless: the price is the very drawing of the depth of the crown.

**What leaves fall into the walls.** In the form of screens are clusters in the field of view, whose frame on the screen is not less than 16 of the pyramid’s texels in area. There is no pyramid check: it has not been built yet. `DrawCommands::drawHiZ` draws from them teams of solid materials and materials with alpha-testing, landscape and static objects. Mobility, animated and transparent in the barriers do not go. So before this change, the slacks were:

- whole-tree crown. Our glTF `MASK` writes only opaque texels ( `1 − 0,5/255`, `alphaThreshold` in `main.frag`) into the screen, so the crown is even more leaky in the screen than in the frame;
- tree-bark;
- bundles (`foliage` with `line` anchor) when they are large on the screen;
- original trees: items with foliage under alpha testing and 852 wood sewn into the world's mix (landscape).

The grass of the field does not fall into the passage of the barriers: it has its own way of drawing.

## 2. Measurement

Price test test bench: `tree-cost-1024` set (copy in `~/gothic-ai/tree-hiz/content/`), `perf-trees.bench` script, noon, 2560×1440, Ryzen (RTX 3080). One assembly, one run with and without a measure (`JIVAT_HIZ_SKIP_CROWNS=1`) (`=0`, code `main`), one application `gq quiet`. Number of runs and other people's control - by the decision of the user 2026-11-18. The measurement branch is `ceeca42d3`, its engine code is the same as in the `0fc65b620`; foundation — `main` `0e7d1cc90`. Control without fir and noise of two runs of the same code are taken from the sample price (`tree-cost-20261118T085831Z`, `main` with booth files, `095191733`). Stand files are taken from the `codex/tree-cost-probe` (`61ef2fb8d`) branch as is.

Time, MS, average by frame of type; "off":

| Type | Frame | Frame p95 | `HiZ-occluders` | `HiZ-mip` | `Visibility` | `GBuffer` |
|---|---|---|---|---|---|---|
| woodland | 28,98 → 25,92 (−3,06) | 30,40 → 27,15 | 4,095 → 0,088 | 0,248 → 0,024 | 0,174 → 0,100 | 10,65 → 11,48 (+0,83) |
| 30 m | 22,44 → 20,36 (−2,08) | 23,31 → 21,03 | 2,734 → 0,112 | 0,246 → 0,070 | 0,189 → 0,102 | 10,03 → 10,38 (+0,35) |
| 100 m | 22,37 → 21,46 (−0,92) | 23,14 → 22,30 | 1,200 → 0,090 | 0,241 → 0,023 | 0,162 → 0,114 | 10,82 → 11,01 (+0,19) |
| 300 m | 20,74 → 20,56 (−0,18) | 21,42 → 21,34 | 0,107 → 0,107 | 0,128 → 0,127 | 0,152 → 0,131 | 11,45 → 11,36 (−0,09) |
| pass-through | 29,44 → 25,52 (−3,92) | 31,66 → 27,25 | 2,984 → 0,109 | 0,253 → 0,046 | 0,154 → 0,119 | 9,52 → 9,34 (−0,18) |

- **Control without oils** (price sample:) `HiZ-occluders` 0,07–0,10 ms in the types 1–4 and 0,03 ms in the aisle, frame 7,4–7,9 ms. With a measure of the passage of barriers in the forest - 0,09–0,11 ms, that is, at the level of control.
- **Noise from two runs of the same code** (1 024): `GBuffer` 13,50 / 11,81 ms inside the forest 10,50 / 10,60 s 30 m 11,03 / 11,16 with 100 m 11,34 / 11,52 s 300 m. The frame diverges on 0,3–2,4 ms. In my pair, the passages that are not affected by the measure have also shifted: inside the `VSM-rendering` +0,37 ms, `GI-Lighting` +0,19, `GI-Trace` −0,42.
- **`GBuffer`.**  +0,83 ms within the forest is within the noise of this species in the sample (1,7 ms). With 30 m +0,35 ms – above the sound of the sample (0,09).  100 m +0,19 ms – at the noise boundary (0,13). With 300 m and in the aisle, he hasn't grown up.  [section 1](#1-whats-been-figured-out-before-the-code): Crowns lost early depth testing. Growth is several times less than saved: in the same types of passage of barriers fell in price by 1,1–4,0 ms.
- **`HiZ-mip`** it's also down on 0,2 ms. His mark appears to include a tail of depth drawing in front of him. Where the measure does not change anything (300 m), it is the same.
- **`Visibility`** cheaper by 0,02–0,09 ms: in the form of barriers leaves less clusters.
- **Dark shadow dips** ( `tree-shadow-flicker`) problem is not visible in the images: the average brightness of the 50,6 / 49,7 pairs (inside) 63,3 / 63,3 (100 m) 78,8 / 80,1 (300 m). They didn't affect the passages.

Main view cut-off per (frame):

| Type | Clusters | Mashlets | Clusters of crowns | Meshlets of crowns |
|---|---|---|---|---|
| woodland | 5 301 → 5 352 (+1,0 %) | 661 041 → 661 583 (+0,08 %) | 747 → 747 | 575 514 → 575 514 |
| 30 m | 6 215 → 6 215 | 630 561 → 630 560 | 705 → 705 | 543 362 → 543 362 |
| 100 m | 6 672 → 6 672 | 780 456 → 780 455 | 880 → 880 | 677 793 → 677 792 |
| 300 m | 16 895 → 16 893 | 899 335 → 899 318 | 975 → 975 | 751 452 → 751 450 |
| pass-through | 4 403 → 4 563 (+3,6 %) | 337 660 → 338 498 (+0,25 %) | 377 → 378 | 291 295 → 291 661 |

Crones hid behind them almost only small clusters of the landscape: in the passage added 160 clusters and 838 mellets. No crowns were ever passed, even when the crowns were shields, crown after crown did not cut off. This is what the study predicted: a leaky barrier leaves the depth of the pyramid tile far away. Crown meshlets - 87 % of all main species of meshlets in the forest; this is a matter of 2 (cutting off by parts of a tree) step, not barriers.

**Footage.** Five shots of the script, "off | on" the same two runs ([`frames.py`](hiz-occluders/frames.py)). The difference is the average `|A − B|` in pixels and channels (0–255) and the proportion of pixels whose most different channel differs more than on 8 and on the other side of the channel 32. Noise - two runs of one code from the sample:

| Photo | Couple "off \| on" | Noise of the test |
|---|---|---|
| woodland | 6,93; 17,2 %; 6,34 % | 1,02; 2,2 %; 0,07 % |
| 30 m | 4,79; 25,6 %; 3,03 % | 3,66; 17,4 %; 0,92 % |
| 100 m | 1,65; 6,3 %; 0,67 % | 4,33; 24,4 %; 1,14 % |
| 300 m | 3,24; 14,9 %; 0,55 % | 0,72; 1,2 %; 0,14 % |
| pass-through | 15,78; 54,8 %; 18,49 % | 2,00; 10,3 %; 1,77 % |

With 30 m and 100 m vapor within the sound of the sample. Inside the forest and with a 300 m, it is higher than this noise, but the difference is not measured:

- **300 m.** The measure here does not change anything: `HiZ-occluders` 0,107 ms in both runs, the counters coincide up to two clusters of the 16 895. Crohns are so far smaller than the barrier threshold. The difference is still 3,24 and a flat layer lies along the edges of the entire geometry - rocks, towers, fir trees. This is a jitter TAA and the moment of the shot. So this couple has more noise than the sample pair.
- **Inside the woods.** Differences sit on the leaves of the bush in the foreground and on the paws of the tree on the right. The leaves are shifted, the shadow spots on them are different: the wind at the time of the picture in another phase. There are no missing or superfluous objects, holes and dark spots.
- **The hero's passage.** The camera at the time of the picture is in another place: the hero ran a different distance, the branches are shifted entirely. You can't compare this picture.

Why a measure can't change a frame. With it, a subset of the former is written in the depth of the barriers, so the pyramid can only become further away, and the cut-off does not remove anything beyond the former. `GBuffer`  `LEqual` leaves the nearest surface, whether there is a pre-pass or not. The threshold of the alpha prepass is not below the threshold of `GBuffer` (our `MASK` has only Texels with alpha 1), so the crown wrote depth only where `GBuffer` also draws it, and holes prepass did not give. To prove the match of frames within the noise of two runs of one code by this measurement is impossible: there is no such pair, and with 300 m it is clear that the noise of the image here is higher than that of a pair of samples. The replay was not filmed: so decided the user.

## 3. Original bundles and foliage

They remain barriers. On this test bench with a measure, the entire passage of barriers in the forest costs 0,09–0,11 ms. The control of the sample without spruces is 0,03–0,10 ms, and there the barriers are the relief, the houses, the original trees with alpha testing and the bundles of this place. Remove from them the foliage of the original and beams - means to win less 0,1 ms, and then not for sure: some of them, unlike spruce, closes its place tightly. The dense forest of the original (`perf-forest.bench`) is not measured: the number of runs is limited by the user. If there is a passage of barriers is noticeable, the `HiZOccluders::canopy` rule is extended by one line.

## 4. What to decide

Brief: "If `GBuffer` has grown, don’t pick it up, but describe the cause and stop". It grew on +0,35 ms with 30 m (above noise) and on +0,19…0,83 ms in two more forms (within or at the boundary of the sample noise). The frame is shorter in each form, at 0,2–3,9 ms. Measure on by default; turn off — `JIVAT_HIZ_SKIP_CROWNS=0`.

Options:

1. **Leave it on by default.** Net win – 2–4 ms in the forest and near, 0,2–0,9 ms published.
2. **Returning early depth to crowns is cheaper** — pre-passage of depth for foliage (step 6 of order of measures) after the pyramid, according to the already cut off main view. The main view does not cut off a single crown, so that such a prepass would cost almost as much as the previous passage of the barriers. Before the 2 (step, it will) likely not pay off.
