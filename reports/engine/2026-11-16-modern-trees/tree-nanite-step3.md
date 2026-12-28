# Cluster tree rendering. Stage 3

> **Recording of a closed experiment.** Hybrid cluster path HCW (PR #1828) failed the price gate (+24,22 ms from inside) and closed; the solution to the forest optimization problem was the coverage LOD ([tree-coverage-lod.md](tree-coverage-lod.md), PR #1843, enabled by default).  3 step code and test bench removed from `main` as dead; commites harness closed-door PR #1828 archive `/mnt/shared/gothic-ai/tree-nanite-step3/`. Links to deleted files below are simple paths, not hyperlinks. The note is saved as history: why the hard way did not go and what offline gate stopped the second round.

## The playway

`JIVAT_TREE_NANITE=1` includes a Vulkan experiment with mesh/task shaders, bindless textures, and VSM.  `treeNanite` 's `meshes/meshes.json` record links the original spruce to `opaque.tndg`, the FCTL contours cache, and the four TNDG copyright bindings LOD. The downloader compares bindings with SHA-256 author GLB. The default switch is off. Without a suitable asset or device capabilities, the game uses cards.

Pilot serves one tied asset to the world. Medium and far-range viewers use one current author level with a contour selected from a UV print. At the terminal, geometry and a staff imposter divide the pixels into a common mask. Card geometry is retained for GI rays. A separate RT representation is entering the stage 4.

The world is drawn into a regular G buffer. Early wood meslets record ID in `RG32U` and depth with condition `Less`. Maximums of current depth form a pyramid 3b. The late phase misses the meslet when its nearest permissible depth is strictly farther than all affected texels of the pyramid. Resolve updates staff attachments diffuse, normal, ORM and motion. Reactivity mask gets a change of cut and is supplemented by transparency. VSM receives a separate fixed cut of 1 084 slugs with 10 561 triangle per spruce, including L4 bark and contours mip 7.

## Composition and price of publication

CPU four-inch `uint32_t` copy when changing the composition. The position is taken from the current and previous `InstanceStorage` buffers, and the GPU feed ID is formed by the instance slot and the stable smacklet address. When the composition changes, the story is reset. GPU selects detail and compacts raster lists. For 1 024 fir composition record takes 16 384 B. [Reason for measurement](https://github.com/kaifaty/GothicAI/issues/1825).

## Stand and threshold

Forest from 1 024 fir `crown-fix`, RTX 3080, TAAU 1280×720 → 2560×1440. One `gq quiet` run contains A/B/B/A, then two cross-checks of the new raster with the screening disabled. In the first reconciliation, the standard repeats the order of phases, in the second it feeds the entire section in one phase. Check compares winning ID, depth and flags on one tick. The route of recording passes the crown, change of slices, gust and distant view. First arm adds 52 with warm-up, first 250 ms of each window excluded from statistics.  `scripts/bench/tree-nanite-price.bench` price route `scripts/bench/tree-nanite-motion.bench` route `tree-nanite-step3/stand.py` (results collection and analysis all three are in closed access PR #1828).

The transition requires zero lost pixels, a win of a minimum 1,00 ms P50 full frame from the inside in both comparable pairs and no regression above the control noise on the pass, low sun and appearances. The type of movement is taken by the user on the clip.

## The first A/B 2026-11-26

Stage stopped at the price threshold. Inside the forest, the new path increased the P50 of the full frame at 24,22 ms while requiring a reduction of its minimum by 1,00 ms.  `6ff95b9b51d9` completes A1 and B1 over 171,23 from test bench. B2, A2 and two test shoulders didn't start. Number of discrepancies in pixels and motion clips are absent.

Both arms use a single `5e8cd9933`, 52 binary with warming up in A1 and `VSM_STATS=0`. B1 downloaded 15 604 source of DAG membranes and cortex 22 718 contour faces and rigs of 274 bones. The median SM frequency in the A1 windows was 1 841–1 890 MHz  B1 — 1 905–1 909 MHz.

| Type | A1 P50 / P95, ms | B1 P50 / P95, ms | Growth P50, ms | Filed in B1, Million Triangles P50 | Screw out B1, P50 |
|---|---:|---:|---:|---:|---:|
| Inside | 15,01 / 15,48 | 39,23 / 42,79 | 24,22 | 19,064 | 35,57 % |
| Passage | 13,41 / 14,58 | 33,93 / 38,16 | 20,52 | 12,667 | 40,37 % |
| Low sunshine | 16,56 / 18,47 | 33,74 / 35,52 | 17,18 | 14,790 | 29,48 % |
| Near-external | 8,77 / 9,54 | 31,79 / 33,21 | 23,03 | 4,414 | 64,79 % |
| External far | 7,82 / 8,65 | 23,51 / 24,23 | 15,69 | 0 | — |

Inside, GPU has grown from 14,975 to 39,198 ms P50. Main intervals B1 composed 6,95 early VB and 18,04 late. Within these intervals, task shaders and rasterization proper pass. Fixed VSM cut added 0,72 ms intervals for pairs and 5,13 ms for raster. At the same time, the `VSM-rendering` standard tag decreased from 2,88 to 0,11 ms `GBuffer` – from 6,17 to 0,37 ms  `Bough-cut` – from 0,91 to 0,01 ms. HiZ occupied 0,244 ms, late DAG 0,297 ms classification  0,358 ms history, resolve 0,171 ms and wind 0,059 ms. Intervals include dependency expectations.

On the far-out appearance was zero triangles of the main VB. Early and late intervals still took 5,87 and 6,11 ms. Raster sends task groups grid to the maximum number of faces of L1 and to the entire instance table, and the choice of level and visibility leaves most groups blank.  1 024 trees have up to 461 824 contour groups  31 208 groups of dense list. This constant price fixes [debt #1829](https://github.com/kaifaty/GothicAI/issues/1829). The interior fresh depth also left 19,064 out of 29,587 million triangles. The shadow at a distant view separately fed 1,843 million pairs, 17,826 million triangles and took 5,33 ms raster.

CPU published a table in five of 1 430 HR records of B1 (0,35 %),  14 800–16 384 B, P50/P95 0,0897/0,1006 ms for update. In a cropped window from inside the median of 0 B and 0 ms. CPU-encoding a new path from the inside took 0,141/0,158 ms P50/P95. Active CPU of the whole frame increased from 7,75 to 13,40 ms P50. GPU-the cut selection, contours preparation and sealing mark of `TreeNanite-publish` took 0,989/1,106 ms P50/P95. These tags and publishing times characterize [#1825](https://github.com/kaifaty/GothicAI/issues/1825) on the game path.

### Model of the phase 1

At `q=0,267` and A1 13,117 million needle triangles fed by `tree_bough_triangles`, the model gives an inside 3,61 ms gross savings. The measured GPU grew by 24,22 ms, so the remainder `H₃ ≈ 27,84 мс`. The new 5,79 million feed limit from the 1 stage refers to the 4,435 million card triangles and conditional `H₃ = 0,30 мс`. The `H₃` residue in the game measurement includes the error of the transfer of the pilot's tilt and the difference in the coverage of the meters, since the entire new main tree species is taken into account in B1, and its card needles are taken into account in A1. The publication is already entering the measured frame time. [Model pilot](tree-nanite-step1.md#model-of-the-phase-3).

The archive with `summary.json`, frame and GPU profiles, frequencies and binary manifest is located in the `/mnt/shared/gothic-ai/tree-nanite-step3/result-20261126T043449Z/`. To play, you need `Gothic2Notr` with `JIVAT_ENABLE_FRAME_PROFILE=ON` and `JIVAT_ENABLE_APP_CADENCE=ON`.

## Offline gate second round 2026-11-26

The user agreed to the second round provided that the offline model justifies the winning of 1,00 ms P50 from the inside in both orders of comparison. The total stage limit is eight runs and about 13 min. The first round used two runs and 171,23 s The second was allowed one `gq quiet` application up to six runs and 10 min after the gate passed. **Model stopped the second round to edits render and submitting the application.**

### What are the proposed amendments removed

- **Empty netting VB.** In all 126 long-range frames B1, zero main-view triangles are served. Median tags of early and late phases - 5,870 and 6,114 ms. Median of their frame-by-frame sum - 11,984 ms. Inside the forest, the frame-by-frame sum has a median of 25,001 ms. For the most favorable assessment of early screening of instances on frustum and imposter, sealing and indirect-start, the entire long-range median with a zero cut-off is subtracted from each phase.  13,018 ms P50. This balance includes active task/mesh groups, strain, raster and expectation. [The reason for the empty grid](https://github.com/kaifaty/GothicAI/issues/1829) · feed task- groups `Jivat/common/graphics/renderer_tree_nanite.cpp:299` (code in PR #1828).
- **Palette and deformation.** Palette 274 bones for the current and past position is already calculated by one dispatcher per frame and read in both phases VB, resolve and VSM. Median calculation - 0,059 ms from the inside. It is the deformation of the vertices that repeats. At the contour vertex, three vertexes of the original face are recalculated. Early and late phases provide non-overlapping recordings of meslets. The archive measures them together with the raster, so there is no separate warp price and achievable share of reuse. A solid cache of two positions 513 184 of the original vertices DAG and  LOD author's 1 024 firs require 12,61 GB only for XYZ in FP32.  RTX 3080 s 10 GB requires a sparse cache with separate sampling and recording. The sensitivity below additionally removes half of all active VB work, including work that would have remained even if re-skinning had been eliminated. Calculation of palette `Jivat/common/graphics/renderer_tree_nanite.cpp:198` (code in PR #1828) · [strain](../../../Jivat/shader/materials/tree_nanite_geometry.glsl#L187).
- **Shadows.**  B1 new VSM slice from 10 561 triangle to spruce  1,694 million pairs and 16,411 million triangles. Median sum of pairs and raster marks - 5,857 ms. In the card scenario, a new cut and the balance of the staff shadows are subtracted from B1   `VSM-visibility` and `VSM-rendering` (0,266 ms) tags, then their median is added to A1 (3,217 ms). In the 500 triangle scenario, the price of the raster is scaled as `500 / 10 561`, about 0,243 ms from the inside. For the construction of pairs left half or all the current price, about 0,36–0,73 ms. The number of passes in the ranges of meslets is reduced from two to one, and the work on copies and pages remains. This assessment assumes previous page coverage and coverage. Coarse shadow parity still needs checking. Removal of the VSM raster tag already takes into account the deformation of its meslets.  `Jivat/shader/materials/tree_nanite_vsm_pairs.comp:38` pair formation · VSM `Jivat/shader/materials/tree_nanite_vsm_prepare.comp:15` (command code in PR #1828).

### Staffing by personnel

Recalculation of raw `frameprofile.csv` and `frameprofile.csv.gpu.csv` from the archive reproduced the original summary. After trimming the first 250 ms, the 249 frames A1 and 71 frames remained in the window inside B1. For each B1, the calculation is `GPU′ = GPU_B1 − старые интервалы VB и заменяемой тени + исправленные VB и тень`. Full frame assessment - median `кадр_B1 + GPU′ − GPU_B1`. Tags use `BOTTOM_OF_PIPE` and include expectations. The calculation suggests that the shift of these intervals also shifts the time of the entire frame. Publication, HiZ, classification, history, resolve and wind remain in the frame. Their total median from the inside is 2,111 ms. [Profile analysis](../../../scripts/perf_report.py#L168) · [semantics GPU-mark](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp#L135).

| Type | A1, frame-measured P50, ms | Indirect without an empty grid, card shadows, calculation P50, MS | Indirect without an empty grid, 500 triangles of shadow per spruce, calculation P50, ms |
|---|---:|---:|---:|
| Inside | 15,009 | 24,357 | 22,005–22,362 |
| Passage | 13,407 | 19,440 | 17,607–17,888 |
| Low sunshine | 16,558 | 21,845 | 16,972–17,348 |
| Near-external | 8,766 | 13,657 | 13,231–13,561 |
| External far | 7,820 | 6,263 | 6,166–6,466 |

When you further reduce the active VB by half, you get **17,923 card-card** from the inside and **15,554–15,849 ms with shadow**. With completely free new shadows and the same reduction, you get **14,971 ms**, a 0,038 ms. To test the sensitivity to CPU took the median `max(GPU′, активный CPU_B1)` by personnel. For a quick rough cut and half of VB, it gives 15,490 ms from the inside. The far view in the table shows a decrease in the GPU price. Its measured active CPU B1 is 8,98 ms, so winning a full frame away also requires checking.

The ceiling from the inside — **14,009 ms**. With the card shadow, the rest of the frame in the model is 11,569 ms, and on active VB remains 2,439 ms. In a fast 500 scenario, the triangles remain 4,831 ms. Transferring the pace of the 1 (`0,12016 мс/млн`) stage triangle to the card shadow game VB gives 13,849 ms. At an effective price of 0,15 ms/ml, 14,406 ms. In the pilot, the meslets are fuller, so we checked the transfer by the number of meslets. In B1, the inside median `проверено − отсечено` is 859 129 of late meslets without early feeding and without past indefinite projection. The `4,424 мс / 822 115 мешлетов` pilot’s pace gives this incomplete 4,62 ms volume before game deformation and selection. Time-by-time substitution gives **16,118 ms** with cards and **13,781–14,156 ms** with rough shadow. The fast variant has 0,228 ms for early meslets, selection of active groups and cache deformation. The archive does not give grounds to lay such a stock as achievable. [Pilot price](tree-nanite-step1.md#price-and-model).

In the first and second half of the measured A1 window, the thresholds are 14,020 and 14,001 ms. A quick rough cut of even half the active VB work yields 15,580 and 15,445 ms in the corresponding halves. This is a test of the stability of the output to the spread within one A/B. The second order of A/B/B/A is missing from the archive. With a given set of edits, the offline model does not justify 1,00 ms in either of the two sensitivity windows. Duty #1829 open, the game metering of the second round, the pixel reconciliation and the clip remain behind the price gate.
