# Cluster-based tree rendering

## How it works now

Wind trees with opaque geometry and bone rig (`.clod` v4, `content-convert cook-tree-clod`) integrated into the overall Nanite (`ClusterPagePool` + 4 pipeline GPU `ClusterBVH` + 2-Pass Hi-Z `VisBuffer` + `VsmCache` + `tree_pose.comp`, switcher `JIVAT_TREE_VISBUFFER=1` / `[INTERNAL] treeVisBuffer=1`). In a dense forest from 1 024 oil on RTX 3080 (`1280×720 → 2560×1440` TAAU, `GI+VSM+RT`) target gate `≤ 8,0 мс` closed with a margin of **`5,94 мс`** GPU P50 from the inside (`view-1` vs. archival `11,90 мс`), **`6,00 мс`** on mileage (`view-5`, vs. `10,36 мс`) and **`6,99 мс`** with 30 m (`view-2`);  Apple Silicon Metal has passed the bit parity `HW vs SW = 0` and `VisBuffer vs DrawCommands MAE ≤ 0,0007/255`. The standard path of the card trees is preserved in [tree-plane](trees-plan.md#how-it-works-now). [Phase report 4](../reports/engine/2026-12-07-nanite-phase4/README.md).

## Plan and log

### Decisions 2026-11-26

- Near and middle levels - geometric needles. The far-level can use voxel briques after a separate RT shadow check. When a failure remains simplified geometry or imposter.
- Trees receive cluster DAG, visibility buffer and delayed material calculation with recording in the regular attachments of the G buffer. The world, grass and particles are on the current path. The standard and time switch of the new path are saved for the pilot’s time.
- First test bench - Vulkan on RTX 3080 10 GB. Native Metal passes parity in stage 5. Spruce goes first, the view is taken by the user on clips.

[Design and reference numbers](../reports/engine/2026-11-16-modern-trees/tree-nanite-design.md) · [architectural study](../reports/engine/2026-11-16-modern-trees/tree-architectures.md).

### Stages and budget

Budgets below are stage ceilings and include warming up, checking and archiving. Shader assembly, format check, asset preparation and script go to the playing window. The budget of the next stage is opened after the adoption of the previous one. Diagnostic frames separated from timings.

| Stage | What we rent | Condition of transition | Launches and queues |
|---|---|---|---|
| **0. Design** | Formats, frame order, archive forecast, correctness conditions and budget | The presenter checked the design, assumptions and open questions. Two documents are available in draft PR | **0 / 0 min**. Offline to archives, heavy calculations through `gq batch` |
| **1. Prototype Vulkan** | Export of one spruce to DAG, cut selection, repack and verification path `растр → буфер видимости → G-буфер`. A straight raster of the same opaque grid with the same depth comparison serves as a benchmark | Zero divergences of depth and winners in one slice and order. Materials and motion in Design Assumptions.  RTX 3080 tested formats, limits, meters and peak memory. Measurement separately shows the price of raster, attribute restoration, resolve and barriers. There is a calculated way to win the stage 3 | **4–6 / ≤10 min**. A/B/B/A weighs in. Up to two additional shoulders to diagnose cause or borderline outcome |
| **2. Spruce and wind** | Spruce A with geometric needles, wind skeleton, DAG levels and geometric/imposter far-range level. Reconciliation with corrected crown | The user takes a couple of clips with the same route, including a gust, close pass, top view, far-level junction and low sun. The report - covering, lumen, tone, silhouette, poses and weight of the model | **2 content Launch / ≤5 Min window**, price-measurement. Options and personnel are prepared offline |
| **3. Main view** | Two passes on the current one HZB history 3b, cluster LODwind and motion vectors regular-frame | Zero Lost Winning Pixels by the Same Content Pair.  **1,00 ms** minimum win P50 full frame from the inside in both comparisons in order. Passage, low sun and exterior views pass the fence | **6 / ≤10 min**. Four A/B/B/A runs for price and two for paired frame and motion check |
| **4. Shadows, GI and far-range** | Page slice VSM and RT representation of geometric needles. Separate sample of long-distance brigs under the same light sources | Zero losses in safe dropout passage VSM. Geometric RT substituent is tested for coverage, light, time and memory. Voxel long-range level is turned on only after a separate check of raster and RT shadows. For any failure of the brig check, the far-range level remains a geometry/imposter | **6 / ≤10 min**. Four A/B/B/A runs for geometry and shadows, two for RT and long-distance junction. Four shoulders give control of the unchanging scene |
| **5. Metal** | The same asset and render results on supported Metal. Checking capabilities and choosing a path on the device | Pass the contract of visibility, verification of G buffer and movement, acceptance of the clip, memory and fencing Metal. On unsupported opportunities, a regular path works. The price of Mac is measured on the Mac | **1 total measurement at Mac / ≤5 min of the playing window**. It compares both ways. Ryzen and his turn for this measurement is not necessary |

The proposed layout for each ten-minute window is four price leverages up to 80 each, two checks up to 100 each and up to 80 with for unloading and closing the application. At 1, only two reserved seats occupy additional shoulders.  2 takes you to 120 with each clip and to 60 with with the upload. Exceeding the ceiling requires separate approval.

### Stage 1. Verification Vulkan 2026-11-26

Corrected spruce A is exported to TNDG v1. On its grid, 64/64 yielded fewer physical meslets and more verified transitions than the logic clusters before the 128 triangles with the repaca. The first RTX 3080 pairings have retained all winners, depth and flags. Material tolerances exceeded several subpixel hits of spruce, the discrepancy is reproduced offline quantization of screen coordinates. [Results and archives of the phase 1](../reports/engine/2026-11-16-modern-trees/tree-nanite-step1.md).

After taking into account the subpixel grid of the driver, the reconciliation passed all nine pairs with initial tolerances. In a dense profile of a separate Vulkan-test bench chain VB cut GPU P50 by 1,681 and 1,702 ms in two pairs A/B/B/A. With a conditional `H₃ = 0,30` ms model requires feeding up to 5,79 million triangles, the pilot filed 36,38 million after the pilot had completed the test frustum. The transition to the 3 stage remains closed until the residual geometric needle feed and game frame costs are checked. [Measurement and calibration](../reports/engine/2026-11-16-modern-trees/tree-nanite-step1.md#price-and-model).

### Stage 2. Spruce A and bone wind 2026-11-26

Opaque shoots are built on the accepted crown of `+Y`, in the pilot both versions use a common rig of 274 bones. The user took the first three episodes and chose an adaptive opaque long-range outline with a staff imposter in the terminal. Re-assembly checked 240 transitions. On 192 corrected frames, the maximum deviations from the card path were 0,526 pp of lumen and 0,125 % of linear tone. On 127, cut changes in the first four episodes are the maximum measure of jump – 1,421 median. The second geometry record reached 337 frames. After the agreed 47 reshoot, both clips contain 384 frames, the total window with archiving was 310,08 s a single image. The second pair is ready for acceptance by the user. [Asset, numbers and clips](../reports/engine/2026-11-16-modern-trees/tree-nanite-step2.md).

### Finding a path to 8 ms after the stage 3. 2026-11-26

The program continues according to the user's decision. The price of the first A/B game and the offline gate of the second round remain in the [stage draft 3 #1828](https://github.com/kaifaty/GothicAI/pull/1828). No new runs and edits of the renderer. From 11,901 ms of 1 batch to 8,00 ms target remains 3,901 ms. With a margin of estimated threshold - about 4,15 ms net savings.

The design is first followed by VSM cache with sun step and the common GI standard of canpi, a short-term census for light opaque needles and a limit check CPU. Two queues are evaluated by the residual window after VSM and GI. Voxel long-range LOD retains separate tolerance for raster and RT shadows. The model for the archives does not yet confirm the package with a stock on the target test bench. For past measures after diagnosis, one total measurement of A/B/B/A to 7 minutes is provided by separate agreement. [Estimates, tolerances and budgets](../reports/engine/2026-11-16-modern-trees/tree-8ms-variants.md).

Offline design leaves C, K, F and E gates closed.  C reprojection confirms window crossing, and page suitability archives do not show.  K has an estimated contribution from the inside to 0,008 ms, both verified crown cards with 1 m increments go beyond the light tolerance.  F requires light asset and confirmed short-hand, E requires net slice length at 8 ms. D stays C, G - in reserve after F. Play runs and queues — 0. [Design, Results and Conditions of Prototypes](../reports/engine/2026-11-16-modern-trees/tree-8ms-designs.md).

### Combination with general Nanite `VisBuffer` (Phase 4, 2026-12-07)

Instead of a separate render `TNDG` trees moved c general `ClusterPagePool` (`.clod` v4 s 32-bit skin `ClusterFlagTreeSkin`, 274-bone rig and conservative wind-spheres) `tree_pose.comp`, 2-Pass Hi-Z `VisBuffer` (c 2D Mesh Shader dispatch to `524 288` clusters and  `BK_TWO_SIDED`) and `VsmCache` (`mip ≥ 2` static cache, `mip ≤ 1` dynamics). On RTX 3080 (`perf-trees.bench`, 1 024 firs, `1280×720 → 2560×1440` TAAU, `GI+VSM+RT`) obtained by **`5,94 мс`** GPU P50  `view-1` (`−5,96 мс` to archival `11,90 мс`, `−2,82 мс` to `treeVisBuffer=0`), **`6,00 мс`** in `view-5` and **`6,99 мс`** in `view-2` at `VSM = 0,601 мс` and peak VRAM `4 276 МиБ`. Gates of 3 (`≤ 8,0 мс`) and 5 (Apple Silicon Metal) parity closed. [Phase report 4](../reports/engine/2026-12-07-nanite-phase4/README.md).

### Order of breeds and species acceptance

The first asset is spruce A with crown correction `+Y`. After parity on spruce we take a high spruce and a group of fir trees, then a wide leafy crown (oak) and a small leafy one, then a half-naked and dead tree, then a naked seedling. It's a work order [censuses of eight](../reports/engine/2026-11-16-modern-trees/README.md#original-trees). Three conifers check the transfer to close content, oak - transfer to another crown structure. Before replacing each view, the user watches paired clips with the same cameras, sun, wind phase, movement and display time. Photos on the thresholds and offline numbers are used for diagnosis. The 1 024 spruce arrangement on Khorinis gives a separate route to check the load after a dense forest. [Corrected crown](../reports/engine/2026-11-16-modern-trees/tree-crown-fix.md) · [spruce](../reports/engine/2026-11-16-modern-trees/tree-world-spread.md).

### Fence and stop

- Fix the script, the Asset Catalog, GI and VSM settings, the crown version, internal 1280×720,  2560×1440, TAAU, GPU, resource publication status and settings `VSM_STATS`.  1 Party Archive Set Up Historic Fence. The causal effect is considered within one balanced series on P50/P95 full frame, frame-by-frame GPU and active CPU. Three main windows - from the inside, the hero's passage and the low sun. Exterior views and scenes with small tree cover test the price of permanent passage. [Archive conditions](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#party-result-1-2026-11-25).
- Lost pixel won in the 3 stage or gain from the inside less than 1 ms in the first comparable arm stops the prototype. Discrepancies are clarified on the saved tick. Costs on aisles with a small proportion of trees and tails P95 compared with the noise of own control. Regression above noise requires analysis before moving on.
- If the second round of edits of one element is not accepted, we analyze the reason and show the results to the user before the third. Closed tests of card needles, additional early depth and partial resolve serve as project boundaries. [Granularity](../reports/engine/2026-11-16-modern-trees/tree-cull-granularity.md) · [early-deepness](../reports/engine/2026-11-16-modern-trees/tree-early-crown-depth.md) · [gateway](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#2-it-has-already-been-verified-that-there-is-no-reproducible-winnings).
