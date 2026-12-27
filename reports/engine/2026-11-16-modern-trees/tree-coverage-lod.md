# LOD crown-type

## Visual acceptance of 26 November 2026

The user watched the paired clips of ON/OFF with a gust of wind, a passage in both directions and low sun and took the ("look all good"). LOD deposit enabled by default for sequential frame recording, GPU cut-off of crowns and history HiZ. To return to the original slice, set `JIVAT_TREE_COVERAGE_LOD=0` or `[INTERNAL] coverageLod=0`.  RTX 3080 in the forest of 1024 fir wins P50 from the inside 4,327 ms A1/B1 and 3,498 ms B2/A2. Best full frame on the median - 10,818 ms in B1 at 10,794 ms GPU and 7,182 ms active time CPU. [Both comparisons in five types and frequencies SM](#a2-pair-clips-and-checking-of-controversial-pixels).

**Pipeline compatibility tick/encode.**  `JIVAT_RENDER_PIPELINE=1` has the same coverage settings as sequential recording. The preparation of the frame determines whether at least one 3D crown falls into the main form; the record uses this feature and token of the history of its frame. The pipeline switch is switched off by default. The measurements and accepted clips above relate to sequential recording. Co-mode tested on RTX 3080 in 29 frame pairs, including the change of resident trees: depth and areas of owners matched. In A/B/B/A, the long-range won 0,972 and 0,768 ms, the near lost 0,367 and 0,251 ms; compromise accepted by the user. [Implementation and acceptance of the joint regime](../2026-11-26-render-pipeline/README.md#joint-recording-with-coverage-lod-p2a).

**Agreed criterion of correctness.** 26 november 2026 after a year of reading and watching the video clips ON/OFFThe user has explicitly agreed to replace the previous requirement of equal depth. On this test bench, up to 11 isolated pixels are allowed in total for the two samples below, in which the rough cut covers the more distant undecreased crown. For each such pixel, the coordinates and the surrounding area of 3×3 must confirm a single protrusion, and the absolute depth difference must be **≤ 8 837 ULP**. In each sample, it is mandatory **`clear_losses=0`**. [Condition of equal depth in force prior to revision](#condition-of-admission-agreed-before-a2).

| Selection on | Checked pixels of undecreased crowns | Changed owner and depth | Maximum absolute depth difference | Empty pixels |
|---|---:|---:|---:|---:|
| Four reception frames | 1 954 652 | 2 | 4 616 ULP | 0 |
| Separate diagnostic cycle, 32 phase TAAU | 15 626 975 | 9 | 8 837 ULP | 0 |

In the main sample, both coordinates refer to the 4274 attempt, the 866 frame, the phase 7. In the diagnosis, four of the nine protrusions exceeded 4 616 ULP. The highest is in (1011, 304), 4300 attempt, 892 frame, phase 1.  27470 Cluster Closed Cluster on Coarse Cut 27466. The remaining eight pixels of the window have retained their owners. All 11 discrepancies are isolated, their depths are laid down in the agreed boundary. In both samples `clear_losses=0`. Criterion met. [Coordinates, ID, depth and cut states in windows 3×3](tree-coverage-lod/coverage-witness.csv).

A rough parent card can protrude by one pixel in the area of crown overlap. For future editing, a conservative overlap condition is proposed, with the usual branch cut remaining if the parent can add a closer opaque surface. [Task #1846](https://github.com/kaifaty/GothicAI/issues/1846).

Accepted clips lie in the archive of the test bench. ON — `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/recovery/B2/crowns.mp4`, OFF — `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/a2-control/A2/crowns.mp4`. Copies to view — `~/Movies/GothicAI/tree-coverage-lod-proto/round2/{ON,OFF}.mp4`. SHA-256 clip — `5dc59055d62e1e3f90ad6d8d1f4884db852fec503fce5b9f0b780682084d33f4`.

## Baseline estimate

26 november 2026. Design and offline evaluation of the measure proposed by the user after the adoption of the 8 ms limit: more strongly expose the LOD crowns that are partially visible. **0 game runs, 0 minutes of queue.** This is not a return to the full visibility buffer program or a revision of the accepted limit: even a favorable score leaves the ~10 ms floor inside because the shadows, GI and needles of the front layer are not touched. Gate measures ≥0,5 ms P50 from the inside on party control 1 **offline**; after the diagnostic measurement, the user opened the [prototype](#prototype). [Note 8 ms](tree-8ms.md), [granularity](tree-cull-granularity.md), [early-deepness](tree-early-crown-depth.md), [plan VB](../../../docs/renderer-vb-plan.md).

## How different is it from closed paths

- **B1** ([#1803](https://github.com/kaifaty/GothicAI/pull/1803)) proved the invisibility of each node by HiZ and hard cut: the error gave a hole, so you need a fresh recheck, and the frame grew to 1,639 ms from the inside. Here the solution is mild: the error is a rougher crown per frame, not a hole; safety check is not required, the increase occurs when the contribution appears.
- **Granularity** ([#1807](https://github.com/kaifaty/GothicAI/pull/1807)): A crown-level test costs 0,001–0,011 ms for 398 projections vs. 1,593 ms for 602 087 nodes. The decision is made on the krone, not on the knot.
- **F** ([design](tree-8ms-designs.md)) required a new light asset ≤9 009 triangles per crown. Use existing slice hierarchy and existing levels GLB.
- **Over-screen screening**  0,6 million extra-frame triangles without a confirmed win: out of frame triangles are cut off before paint. The purpose of this measure is closed by the shields, but located in the frame crowns: 82,77 % of the supply of needles census.

## Data

The layout is taken from the census `fir-view1-pixels-20261122T184646Z` archive (11644 tick, inside, static retention, 1280×720, TAAU): 398 filed crowns, 4 435 028 triangles needles 489 535 winning pixels of needles. The `needle_3d_pixels` column of frame layout is verified with decoded ID in [coverage.py](tree-early-crown-depth/coverage.py).  TAA phase of the image not recorded; single-phase contribution – top score of many low-contribution crowns.

| The pixel-winning crowns | croon | Triangles | Feeding share | Percentage of pixels | They're compact |
|---|---:|---:|---:|---:|---:|
| 0 | 364 | 3 671 029 | 82,77 % | 0 % | 331 |
| 1–15 | 13 | 226 332 | 5,10 % | 0,01 % | 12 |
| 16–99 | 10 | 164 795 | 3,72 % | 0,07 % | 10 |
| 100–255 | 1 | 39 493 | 0,89 % | 0,05 % | 1 |
| 256–999 | 4 | 101 643 | 2,29 % | 0,27 % | 3 |
| ≥1000 | 6 | 231 736 | 5,23 % | 99,59 % | 3 |

Six kroner carry 99,59 % of winning needle pixels. The context of the `fir-bough-depth-20261122T201811Z` pair: inside 398 kroner / 4 447 020 triangles (8 taken entirely early depth) 281 / 3 655 016. Join owners by crowns in the pair archive is not saved, so the time-lapse layout of the passage offline is not available; provable hidden portion of the aisle below (32,35 % vs. 39,50 % from the inside of the aisle [diagnostics B1](tree-8ms.md#diagnosis-b1-hidden-needles-by-the-depth-of-the-past-frame)).

## Mechanism (original design)

1. **Contribution to the crown** = accumulated winning pixels / projection of the crown box on the screen. ID winners are already written in `GBuffer` and read history; owner counting: atomics in an existing passage of history sampling or separate cheap passage. Projection of 398 boxes costs 0,001–0,011 ms on the model of granularity. The budget of the mechanism is fully accepted by 0,05–0,10 ms with a margin.
2. **hysteresis.** Lowering after K of low contribution frames (accumulation by TAA phases is mandatory), increasing immediately when the contribution appears. Lag in promotion per frame is the main risk of acceptance, not the price.
3. **The goal of the downgrade is a rougher 3D slice** the existing hierarchy, not imposter: imposter will show the billboard up close through the slits. Compact crowns (331 from 364 zero) are lowered by the choice of rougher nodes DAG; complete GLB (33 from 364) – changing the level of GLB through the existing mechanism of levels of the hysteresis mesh.
4. **Shadows, GI and RT are unchanged**: shadow slice and BLAS remain on the same scale as in terms of full VB. Therefore, `VSM-rendering` 2,882 ms and GI 2,279 ms of the accepted test bench are not removed, and the floor ~10 ms is retained.

## Price model and result

 RTX 3080 calibrations from [granularity](tree-cull-granularity.md#price-model-rtx-3080) and [design F](../../../docs/renderer-vb-plan.md): 0,45 ns on the removed card triangle ( `GBuffer` B1), 0,20 ns to new triangle (F with stock), `Bough-cut` P50 0,610 ms from inside. Bypass bonus – the upper limit on the share of knots of lower crowns, scaled by the share of removed triangles; the lower bound does not take into account the circumvention at all. `f` — the proportion of triangles remaining after the fall: 0,4 - one level (2 685 → 1 051 maps on the previous curve,) 0,16 two levels, 0 imposter (ceiling, near unsafe).

| Threshold of contribution, px | f | Downsized crown | Cut, million tris | GPU, ms | Net win, ms |
|---:|---:|---:|---:|---:|---:|
| 1 | 0,4 | 364 | 2,203 | 0,697 | 0,60–0,95 |
| 16 | 0,4 | 377 | 2,338 | 0,740 | 0,64–1,01 |
| 16 | 0,16 | 377 | 3,274 | 1,348 | 1,25–1,75 |
| 16 | 0 | 377 | 3,897 | 1,754 | 1,65–2,24 |
| 256 | 0,16 | 388 | 3,445 | 1,419 | 1,32–1,85 |
| 1000 | 0,16 | 392 | 3,531 | 1,454 | 1,35–1,90 |

**Gate ≥0,5 ms passed even at the same level of reduction and threshold 16 px** (lower bound 0,64 ms). The front layer of the 21 crown/ 537 667 triangles (12,12 % of feed) carries 99,99 % of pixels. On the control of the 1 (11,901 ms), the score gives a ~10,2–11,3 ms - converges with the floor of the 10,413 ms model of the full VB, which considered the removal of the same invisible work by more expensive means.

**Transfer to crown-fix confirmed with full windows** (90,88 % inside / 90,48 % on the pass, section "Result of continuation"). By the sum of the window from the inside (13,122 million triangles per frame, zero crowns 11,926 million) and the 0,471 n/triangle rate (`GBuffer` 6,175 ms) lowering gives ~2,3 pr f=0,4 and ~4,2 pr f=0,16 before deduction; on the pass (9,599 million, zero 8,685 million) – ~1,7 and ~3,1 ms. Control of 15,009 ms from the inside would fall to ~10,8–12,7 ms, passage 13,407 ms – to ~10,3–11,7 ms. The floor of ~10 ms is maintained: shadows and GI are not touched, the accepted limit is not revised.

## Limitations and open questions

1. Census old crown - one frame and one phase TAA; for the accepted crown-fix removed full windows (146/161 frame, 0 passes). Time-by-time layout of the old crown on the offline passage is not available.
2. Temporary stability is removed on full crown-fix: rare increases (maximum 4 per frame on the threshold of 16 px), leap-frog 0→≥256 px no; on the pass 4 jump 0→≥16 px - the risk of delaying the promotion per frame, acceptance by clips is mandatory.
3. The transfer of the share is confirmed by full windows: 90,88 % from the inside / 90,48 % on the (aisle frame ranges 90,04–91,81 / 87,58–93,80 %).
4. 33 zero kroner is going full GLB; they need a level change path separate from the DAG slice.
5. The estimate does not include the price of saving the cut order during transitions and possible loss of coverage at the junctions of versions; both items are in the prototype budget, not this note.

## Budget for the next step

Diagnostics performed on November 26: capture edit (CPU 96,5 c), game cancelled before kick-off due to  3080 (169,2 with waiting), and separately matched game on the ready-made binary (49,0 s, code 0). Full windows, analysis of transitions and series - in the section "Result of the continuation". The budget of the prototype measure and acceptance by clips is considered separately and opens only by the user's decision; ask the budget first to ask.

## Acceptance of the (prototype if opened)

- Pair clips: a passage in both directions, a gust, low sun; holeless and missing crowns; blinking at the closing boundaries - in the user's tolerance, the benchmarks of the step 2: ≤1 pp. along the lumen, ≤0,5 % on the linear tone shift.
-  A/B/B/A series with warming up, P50 ≥0,5 ms win in both comparisons, frequency fixation SM. Zero lost winning pixels are not required (LOD changes the image according to the plan), but on unshopped crowns, the loss of depth and owners is zero.

## Reproduction

 [analyze.py](tree-coverage-lod/analyze.py) script reads local copies of archives from `~/.local/share/gothic-ai/tree-coverage-lod/` (originals: `/mnt/shared/gothic-ai/fir-view1-pixels-20261122T184646Z/{analysis/trees.csv,harness/placements.csv,capture/snapshot/frame.txt}`, `/mnt/shared/gothic-ai/fir-bough-depth-20261122T201811Z/abba/comparison/{inside,walk}.csv`, `/mnt/shared/gothic-ai/tree-8ms-cull-granularity/pair/analysis/final-depth/{inside,walk}-candidates.csv`). Team team: `python3 analyze.py <папка> --json result.json`; result saved there. The amounts of triangles are checked with archival counters, the pair feed filter repeats [paired_capture.py](tree-cull-granularity/paired_capture.py).  [capture.bench](tree-coverage-lod/capture.bench) script and [stand.py](tree-coverage-lod/stand.py) run require capture patch from the `codex/tree-coverage-lod-diag` branch (committee `bb3b6fedc`, in main does not add);  `analyze.py <result> --saved-frames <папка>` frame analysis works offline on the archive `/mnt/shared/gothic-ai/tree-coverage-lod-diag/`.

## Diagnosis of crown-fix, 26 November

**The game reached the holding of the camera inside the forest and broke through 26,453 with the.** In two full frames, the proportion of triangles on crowns with zero wins was **90,96 % and 91,22 %**. This is on 8,19 and 8,45 pp above 82,77 % in the old crown single census. The game did not reach the end of the 2,5 window with and to the hero's pass. Transfer of the share to the entire window and temporary stability remain open.

Branch `codex/tree-coverage-lod-diag`, capture `bb3b6fedc`, base `ff8aa3100`.  Ryzen matched all three SHA-256 phases of 3 and the base format print. The magazine confirmed RTX 3080, Vulkan, TAAU 1280×720 → 2560×1440,  7 175 hierarchy of source cards and camera [54140, 1760, −10780]. Stand launched one game. The price of the renderer this run does not measure.

### Two saved footage

On each frame, the decoder matched the owners with 1 024 positions from the verified `vobs.json`. The sum of triangles by crown exactly matched the standard GPU counter, which recorded the sample the next time you use the same slot. Outside the submitted crowns of the winning pixels 3D needles are not found. Earlier, the same connection algorithm on the census archive reproduced the values for all firs 489 535 pixels and 4 435 028 triangles combined.

| Frame | Reading/slotting | Tick, ms | Served krone | The sum of triangles = to the counter | Pixels of 3D needles |
|---|---|---:|---:|---:|---:|
| 614 | 616 / 0 | 1853 | 648 | 13 104 180 | 484 340 |
| 615 | 617 / 1 | 1868 | 649 | 13 142 961 | 484 613 |

Both values are within the observed range of 250 fixed values  A1 phase 3 (13 080 308–13 198 353, median 13 117 098). Checking the median of all retention in the game did not have time to perform. Due to emergency termination, no independent CSV profile is available.

| Krone victories, px | croon 614 / 615 | Triangles 614 / 615 | Feeding share, % 614 / 615 | The pixels that won 614 / 615 |
|---|---:|---:|---:|---:|
| 0 | 617 / 619 | 11 919 966 / 11 988 853 | 90,96 / 91,22 | 0 / 0 |
| 1–15 | 12 / 11 | 452 391 / 422 285 | 3,45 / 3,21 | 59 / 53 |
| 16–99 | 8 / 8 | 305 712 / 305 712 | 2,33 / 2,33 | 252 / 270 |
| 100–255 | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| 256–999 | 6 / 5 | 232 382 / 193 629 | 1,77 / 1,47 | 2 623 / 1 598 |
| ≥1000 | 5 / 6 | 193 729 / 232 482 | 1,48 / 1,77 | 481 406 / 482 692 |

The front layer carried **99,39 % and 99,60 %** winning pixels. In the only frame change observed, no crowns submitted in both frames crossed the 16 and 256 px thresholds in either direction. Two crowns went from zero to one pixel, three lost last wins. For the two crowns that appeared, one previous zero frame was observed. The maximum duration of such series and the risk of delaying the rise outside the window are unknown. There's not a single frame on the aisle.

### Reason for stopping and archive

The test interrupted the game with a message `Unexpected fir capture frame or extent`. A common condition in `Renderer::drawTreeHistory` checks the output path, reset HiZ history, check pass request, image size and temporary buffer employment. The journal does not specify which component worked. According to the code, reset is possible when the cluster buffer grows during the loading of the world. The journal shows the continued publication of geometry, but the reset itself is not recorded. In the frames 616 and 617 managed to save only the tables of owners. Their data is excluded from the calculation. For a new run, you need to distinguish the reasons for the refusal in diagnosis and separately coordinate the game.

The original archive Ryzen — `/mnt/shared/gothic-ai/tree-coverage-lod-diag/result/`.  `/mnt/shared/gothic-ai/tree-coverage-lod-diag/analysis/` and `~/gothic-ai/tree-coverage-lod-diag/analysis/` saves the calculation and CSV on personnel, baskets, individual crowns and a single transition. Copy of summary and tables on Mac — `~/.local/share/gothic-ai/tree-coverage-lod-diag/`. Reproduction of partial parsing — `python3 analyze.py <result> --saved-frames <папка>`. [Scenario](tree-coverage-lod/capture.bench) · [Running](tree-coverage-lod/stand.py) · [Calculation](tree-coverage-lod/analyze.py).

### Time Ryzen

User allows two more minutes of CPU after initial shutdown. The final waiting limits were 420 with per build and 180 with per game order, with 80 with per game.

| Application gq | Waiting, with | Performance, with | Result |
|---|---:|---:|---|
| `541568ae05a8` | 0,034 | 0 | SSH shut down stdin before kick-off |
| `378cedddc10e` | 0,191 | 82,705 | Linker needed a way to get to the Vulkan SDK |
| `9784f268706f` | 0,177 | 41,358 | It took editing reading the mesh descriptor |
| `32bcb8f04cd6` | 0,157 | 172,620 | Hitchhiking on the initial budget |
| `8eaf31ec98a4` | 0,167 | 59,048 | Consensus continuation, linking completed |
| `a03dfc6ab159` | 0,176 | 27,905 | The only game, SIGABRT, the result is archived |

First assembly stage – **297,243 with** with waiting, agreed continuation – **59,215 with**, the entire assembly — **356,458 with**. In the first stage, instead of one assembly application, there were four IDThree of them were carried out. Game bid took **28,081 with** with waiting, game process – **26,453 with** with download. Sum of all applications — **384,539 sil 600 with**.  `queue.json` journal saved next to tables. There was no re-launch.

## Continuation of diagnosis crown-fix

Below is the re-discussion of the first game from the committee `c7124cf37`. The source lines refer to the assembly `bb3b6fedc`. The assessment in this review precedes the agreed limits of continuation. Actual applications and their times are listed after four subsections.

### Confirmation of the share transfer (2 frame, window not completed)

On each frame, the decoder matched the owners with 1 024 positions from the verified `vobs.json`. The sum of triangles by crown exactly matched the standard GPU counter, which recorded the sample the next time you use the same slot. Outside the submitted crowns of the winning pixels 3D needles are not found. Earlier, the same connection algorithm on the census archive reproduced the values for all firs 489 535 pixels and 4 435 028 triangles combined.

| Frame | Reading/slotting | Tick, ms | Served krone | The sum of triangles = to the counter | Pixels of 3D needles |
|---|---|---:|---:|---:|---:|
| 614 | 616 / 0 | 1853 | 648 | 13 104 180 | 484 340 |
| 615 | 617 / 1 | 1868 | 649 | 13 142 961 | 484 613 |

Both values are within the observed range of 250 fixed values  A1 phase 3 (13 080 308–13 198 353, median 13 117 098). Checking the median of all retention in the game did not have time to perform. Due to emergency termination, no independent CSV profile is available.

| Krone victories, px | croon 614 / 615 | Triangles 614 / 615 | Feeding share, % 614 / 615 | The pixels that won 614 / 615 |
|---|---:|---:|---:|---:|
| 0 | 617 / 619 | 11 919 966 / 11 988 853 | 90,96 / 91,22 | 0 / 0 |
| 1–15 | 12 / 11 | 452 391 / 422 285 | 3,45 / 3,21 | 59 / 53 |
| 16–99 | 8 / 8 | 305 712 / 305 712 | 2,33 / 2,33 | 252 / 270 |
| 100–255 | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| 256–999 | 6 / 5 | 232 382 / 193 629 | 1,77 / 1,47 | 2 623 / 1 598 |
| ≥1000 | 5 / 6 | 193 729 / 232 482 | 1,48 / 1,77 | 481 406 / 482 692 |

The front layer carried **99,39 % and 99,60 %** winning pixels. In the only frame change observed, no crowns submitted in both frames crossed the 16 and 256 px thresholds in either direction. Two crowns went from zero to one pixel, three lost last wins. For the two crowns that appeared, one previous zero frame was observed. The maximum duration of such series and the risk of delaying the rise outside the window are unknown. There's not a single frame on the aisle.

### Where the capture ended

In the `bb3b6fedc` capture commite, the check is in `Jivat/common/graphics/renderer_hiz_history.cpp:114`, the `Unexpected fir capture frame or extent` exception is thrown out by the string 115. The `Gothic2Notr+0x16a953` return address in the game stack indicates just after the `__cxa_throw` call for this message. The condition combines no `FIR_PIXEL_OUT`, reset HiZ (`reset`), check pass request, width or height outside 1280×720 and occupied `FirPixels::current.folder`. There's no comparison of the frame number. The sample assigns `attempt`, reads the tick, and creates a folder only after this check. [Checking and recording start of the frame](../../../Jivat/common/graphics/renderer_hiz_history.cpp#L114)

| The magnitude | Expected during the normal course of the window | What's left |
|---|---|---|
| Render Attempt Number and Slot GPU | After 617, the next attempt is 618, the next slot in the alternation 0/1 — 0. He was expecting a frame reading 616. |  614 frame read on 616 attempt in 0 slot, 615 frame on 617 slot 1.  616 and 617 are only available for `owners.csv`. The failure happened later 617. Attempt number and failure slot in the archive are missing. |
| The size of the buffer depth and plane of the owners | 1280×720, one `uint32` per pixel of the plane R32U. |  614 and 615 by 3 686 400 bytes in `winners.u32`.  616 and 617 sample passed size check and recorded owners. Size on failure attempt not recorded. |
| Camera, HiZ history and phase TAAU | The camera is held inside the forest. A test requires `reset=false`. TAAU uses 32 phase. | The last event of the route - the entrance to the `perf-coverage/inside`. In the journal one size TAAU 1280×720 → 2560×1440, there is no change of size event. Failure attempt phase, `reset` value and three components unknown. |

Before reusing the slot, the engine waits for it GPU-fence. When sending a capture, the sample transfers it to `pending[slot]` and cleanses it `current`. A busy `pending[slot]` would give a separate message. In this run, the exception occurred earlier, before the `finishBoughVisibility` call, through which the results of the previous frame in the slot are read on this path. This explains the unwritten 616 planes and 617. A normal change of slot was observed on two full frames. The TAAU phase itself is not included in the test, and the engine camera continuity is evaluated by matrices without subpixel displacement. [Waiting for the slot](../../../Jivat/common/mainwindow.cpp#L1588) · [Transmitting and reading capture](../../../Jivat/common/graphics/treeboughrender.cpp#L31) · [Continuity of the camera](../../../Jivat/common/graphics/renderer.cpp#L569)

**Working hypothesis – resetting the history of HiZ during the loading of geometry.** In the lines 228–231 `result/game.log` immediately before the accident, the number `landscape_slots` the tracing scene grew from 187 up to 214 and 216.  HiZ history has its own capacitance with the 1 024 cluster pitch. When it is exceeded, `prepareHistory` increases buffers and zeroes out `previousCount`.  `hasHistory()` returns `false`, and `drawTreeHistory` gets `reset=true` even when the camera is still. The log confirms the load but does not contain the number of HiZ clusters or the sign of buffer re-creation. Unambiguously choose a working condition for this record cannot be. [Buffer growth](../../../Jivat/common/graphics/drawcommands_history.cpp#L83) · [Verification of history](../../../Jivat/common/graphics/drawcommands.h#L89) · [Three reasons for dumping](../../../Jivat/common/graphics/renderer_hiz_history.cpp#L41)

### Proposed editing of the sample and cost of repetition

1. Before a general check, log the attempt, tick, segment, slot, actual dimensions of `zbuffer` and `winners`, the TAAU phase of the current frame, three features for `reset`, the verification request and the record state. In case of error, specify a specific condition and its meaning. This will save information about the frame and in case of emergency exit.
2. Allow recording of a staff frame with a history reset in two sample locations. In `drawTreeHistory`, write `history_reset` to the frame metadata and continue capturing.  `TreeBoughRender::expand` allows `lateHiZ=false` for this type of image. The engine already selects `Draw::Unfiltered` on reset and transmits the plane to the same GBuffer main pass `winners`. The sample can copy it and the lines of the actual feed in the usual way. The remaining checks, including 1 024 crowns and resolution, are retained. [Choice of regime](../../../Jivat/common/graphics/renderer_hiz_history.cpp#L149) · [Main GBuffer and copying](../../../Jivat/common/graphics/renderer_hiz_history.cpp#L175) · [Second sample inspection](../../../Jivat/common/graphics/treeboughrender.cpp#L398)
3. At the border of each window wait for the recording of both occupied slots after their fence. Compare the list of sent frames with the full sets of files and the sum of triangles of each frame with the counter. Leave discharges in the table and mark the transitions through them. Before the passage, check the median of retention at the previous tolerance 13 080 308–13 198 353.

| Work | Evaluation for separate harmonization |
|---|---|
| Correct capture and check parsing on saved files | 30–45 minute-out. For incremental build in the saved directory, one CPU application up to 3 minutes along with a wait. The last assembly application completed five Ninja actions per 59,048 s |
| Replay | One game bid up to 3 minutes along with waiting, game process up to 80 with boot and warm-up. Two windows on 2,5 s. |

New Ryzen budget proposed for 6 minutes. This is an assessment of future verification. Saved files and a binary were used to analyze the accident. No additional applications have been submitted.

### Archive and reproduction

The original archive Ryzen — `/mnt/shared/gothic-ai/tree-coverage-lod-diag/result/`.  `/mnt/shared/gothic-ai/tree-coverage-lod-diag/analysis/` and `~/gothic-ai/tree-coverage-lod-diag/analysis/` saves the calculation and CSV on personnel, baskets, individual crowns and a single transition. Copy of summary and tables on Mac — `~/.local/share/gothic-ai/tree-coverage-lod-diag/`. Reproduction of partial parsing — `python3 analyze.py <result> --saved-frames <папка>`. [Scenario](tree-coverage-lod/capture.bench) · [Running](tree-coverage-lod/stand.py) · [Calculation](tree-coverage-lod/analyze.py).

### Next PostNext 26 November 2026 Continue: Full Windows crown-fix

** 90,88 percent of the card triangles that were filed were crowns that didn’t win a single pixel. On the pass of the hero, the share was 90,48 %.** For the old crown, the archival frame from the inside gave 82,77 %. The difference with the total retention of crown-fix was 8,11 p. Triangle sums are taken for all frames of the window. Holding and passage recorded once. The price of LOD in this game was not measured.

| Indicator | Retention inside the forest | The hero's passage |
|---|---:|---:|
| All sent footage/full captures/passes | 146 / 146 / 0 | 161 / 161 / 0 |
| The interval from the first to the last frame, with | 2,493 | 2,495 |
| All Triangles Filed / on Croons with Zero Wins | 1 915 876 532 / 1 741 168 413 | 1 545 402 063 / 1 398 311 688 |
| Share of submission per zero crowns, minimum - maximum by personnel | 90,04–91,81 % | 87,58–93,80 % |
| Crohn in front layer ≥1000 px, minimum / median / maximum | 5 / 6 / 6 | 4 / 7 / 13 |
| Front layer triangles, median per frame | 232 482 | 271 219 |
| Front layer pixels / all winning needle pixels | 71 156 677 / 71 427 623 | 133 183 146 / 133 535 261 |
| The proportion of the front layer in the winning pixels | 99,62 % | 99,74 % |

**Post-record check.** Journal Confirms Completion of Geometry and Textures Published Before Withholding (`vob_pending=0`, `vob_near_missing=0`). For the four immediately preceding 989–992 frames, the `tree_bough_triangles` read on the next use of the corresponding slot was equal to **13 142 961, 13 115 696, 13 127 464 and 13 092 992**. All four were cleared 13 080 308–13 198 353. Before the game was passed, the game separately checked the median of all 146 frames retention — **13 117 425,5**. The distance between the positions on the window boundaries is 8,41 m.

In each of the 307 frames, the decoder matched the owners with 1 024 firs, checked the R32U 1280×720 plane and the exact equality of the sum of the triangles to the staff counter in the `frameprofile.csv`.  3D pixels outside of the applied crowns — 0. At the end of the hold, the last frames of slots 1 and 0 read-out 1137 → 1139 and 1138 → 1140. At the end of the pass for 0 and 1 — 1486 → 1488 and 1487 → 1489. No passes due to reset history, size or buffer employment were observed in this game.

#### Allocation of crown contributions

In each cell, first hold, then pass. Number of crowns and triangles – medians by frames. Submission and pixel shares are calculated from the sums in the window.

| Krone victories, px | Krone on frame | Triangles on frame | Feeding share, % | Pine needle pixel proportion, % |
|---|---:|---:|---:|---:|
| 0 | 618 / 409 | 11 924 891,5 / 8 909 764 | 90,88 / 90,48 | 0 / 0 |
| 1–15 | 13 / 7 | 498 718 / 269 824 | 3,85 / 2,89 | 0,015 / 0,004 |
| 16–99 | 7 / 4 | 267 194 / 154 304 | 2,02 / 1,67 | 0,038 / 0,024 |
| 100–255 | 1 / 2 | 38 745 / 77 242 | 0,32 / 0,86 | 0,052 / 0,042 |
| 256–999 | 4 / 3 | 154 884 / 116 199 | 1,18 / 1,23 | 0,274 / 0,194 |
| ≥1000 | 6 / 7 | 232 482 / 271 219 | 1,75 / 2,87 | 99,621 / 99,736 |

#### Transitions and delays in upgrades

The increase means that the krona filed on two adjacent frames has moved from the category below the threshold to the category at the threshold or above.  145 of the neighboring pairs from the inside and 160 on the aisle. The first kronor to be applied and immediately reached one of these thresholds is 0 in both windows.

| Window | Threshold, px | Ups/downs | Upgrades per frame, average | Media / P95 / maximum | Max. frames below the threshold before promotion | Max. series with zero in this period / immediately before the increase |
|---|---:|---:|---:|---:|---:|---:|
| Inside | 16 | 136 / 137 | 0,94 | 1 / 2 / 4 | 79 | 0 / 0 |
| Inside | 256 | 46 / 46 | 0,32 | 0 / 1 / 3 | 59 | 0 / 0 |
| Passage | 16 | 83 / 76 | 0,52 | 0 / 2 / 3 | 153 | 102 / 1 |
| Passage | 256 | 60 / 53 | 0,38 | 0 / 2 / 3 | 152 | 20 / 0 |

Four promotions to ≥16 px occurred immediately after the zero-win shot. No crown in either window went from zero to zero ≥256 px. For the crown, which remained below 16 px for a long time and then reached the threshold, a series of 102 zero frames was observed. There were already non-zero contributions between this series and promotions.

To transition **from zero to any positive number of pixels** registered 316 completed series from the inside and 308 on the pass. The distributions for all 1 024 firs and for continuously fed crowns are here the same. The table includes series for which the next victory was observed in the same window.

| Length of zero series, frames | The series from the inside | A series on the pass |
|---|---:|---:|
| 1 | 117 | 103 |
| 2–3 | 93 | 73 |
| 4–7 | 62 | 48 |
| 8–15 | 22 | 42 |
| 16–31 | 12 | 16 |
| 32–63 | 5 | 13 |
| 64–127 | 4 | 8 |
| ≥128 | 1 | 5 |

The longest observations are **140 staff** for `tree-cost-9-4` from the inside and **148 staff** for `tree-cost-5-12` on the pass. Both crowns then won one pixel each. Both series were already on the first frame of the window, so their full length could be longer. The left-hand side of the line was 17 and 28. If you require an observable beginning and end, the maximums are **77  127 personnel**, respectively.

#### Applications, reproduction and archive

| Budget | Application gq | Waiting, with | Performance, with | All of it | Result |
|---|---|---:|---:|---:|---|
| Continuation, CPU | `27bcec5a4b0a` | 0,360 | 96,102 | 96,462 | Incremental assembly |
| Continuation, play | `cfe1a6ea2629` | 169,210 | 0,000 | 169,210 | Cancelled before the start, for someone else's request `quiet` |
| Separately agreed-upon play | `a11a19a73626` | 0,278 | 48,753 | 49,031 |  0 code, both scenes and archive |

In the first budget, actual applications took **265,671 sil 300 with** before rounding. Between the assembly and submission of the canceled application, another 145,807 passed with out of turn. At the time of cancellation, it remained 10,8 sil 180The mandatory pauses of the script take 23,5 s. The user separately agreed another game on the ready binary. It took **49,031 c from new 180 with**, the game's very process of downloading — **45,941 sil 80 with**. Additional CPU applications in this budget — 0. Before the game, 57 GB was free, all three SHA-256 entries coincided with the stage 3.

Branch `codex/tree-coverage-lod-diag`. Enabling main from PR #1840 — `50f3b37dd`, binary and route - `4279d8912`, parsing of passes and series - `17f7f3e0b`, receipts of the first pair of applications – `4490a0096`, restoration of four subsections – `adf93ed70`, verification of four counters and slots — `6fdc496ce`. SHA-256 binary — `055f01d2b7d9727fa8bc05c1a96d725f103fd27c0ca19243606d00df30c3cc1d`.

Game archive Ryzen — `/mnt/shared/gothic-ai/tree-coverage-lod-diag/final-20261126/`. Raw planes, profile, logs and SHA inputs `result.tar.zst`. In `analysis/` are the reproducing script, `summary.json`, frame-by-frame tables of crowns and baskets, transitions and series on exact lengths, reconciliation of counters and reading slots, summary and receipts. Copies - `~/gothic-ai/tree-coverage-lod-diag/game-final-20261126/analysis/` on Ryzen and `~/.local/share/gothic-ai/tree-coverage-lod-diag/final-20261126/` on Mac. After unpacking, the decommissioning team — `python3 analysis/analyze.py result --capture-tables tables`. The previous cancelled application is also stored in `/mnt/shared/gothic-ai/tree-coverage-lod-diag/continuation-20261126/`. [Scenario](tree-coverage-lod/capture.bench) · [Calculation](tree-coverage-lod/analyze.py)

## Prototype

With the GPU cut-off of crowns and the HiZ history enabled, the engine defaults to the contribution of the crown to the main view (`[INTERNAL] coverageLod=1`). For the initial slice, set `JIVAT_TREE_COVERAGE_LOD=0` or `[INTERNAL] coverageLod=0`. The environment variable takes priority. The GPU cut is included separately through `treeBoughLod`. The compact slice receives in the full-size R32U plane ID instance tagged, full GLB — ID cluster. The resident crown tables give both ID single-counter. A single pass takes into account each pixel. In the second round, the stream combines ID in the 4×4 square, and the group in the tile 32×32. The staff history sample reads only 1/16 pixels. Expanding it to all pixels for all objects would change the selection of early screens.

After two consecutive zero-contribution shots submitted on the next frame, the compact crown undergoes the same bypass with a quarter focal scale. For the initial complete GLB, the existing L2 (L1 if there is only one level is selected). The positive contribution slice returns on the next frame. The projection size is taken from the screen box, the intersection of the near plane uses the screen area. Zero area, new entry, break of supply and reset history retain the original detail. Transition to long-range imposter, shadow ranges, BLAS and GI use full-time selection.

### Calibration on recorded footage

On each frame, the solution uses only earlier observations. The start of the window and the break of the serve reset the series.  CSV has no projection area. For positive area, checking for zero rationed contribution is equivalent to checking for zero wins. The table shows the proportion of **candidate** triangles before the on-screen area check and geometry replacement. The components are taken from all frames, including a start with an empty story.

| Previous posts without wins | Share of initial feed, inside / passage | Maximum pixels among lowered on the return frame, inside / pass |
|---:|---:|---:|
| 2 | 88,66 / 87,80 % | 5 / 13 |
| 4 | 86,73 / 85,11 % | 3 / 12 |
| 8 | 83,60 / 80,64 % | 3 / 4 |
| 16 | 78,16 / 73,07 % | 1 / 2 |

Two frames selected. From 71 427 623 and 133 535 261 wins in the starting sections respectively 243 and 312 are the first candidates to open after exposure. The front layer ≥1000 px in all 307 frames retained detail. These numbers describe the reproduction of the original record. In the game of victory, the next frame is determined by an already reduced geometry.

In OFF, compilation by one glslangValidator without debugging records gave byte matching all 409 variants of affected worker shaders with base `69b54b369` (192 fragmentary 108 top 108 mesh and expand). OFF selects the initial pipeline options. The diagnostic capture code is not included in the prototype.

### First comparison on RTX 3080, 26 November 2026

**Inside the forest, the full frame accelerated at 2,515 ms P50. The winners were counted by 0,215 ms P50 with a 0,100 ms budget for the entire mechanism. This series is over.** Decision on implementation is open. Second comparison of B2/A2, A1/A2 control scatter and pair clips no. Visual acceptance and verification of zero depth loss and owner of undegraded crowns on a full test bench remain open.

Both shoulders completed five windows of the stage route 3. A1 — OFF, B1 - ON, SHA-256 binary `18b55e89a904ee9d7830fdb4cb8543d61a8d29776d082aabe5893e91e16e6ad5`. All three SHA inputs matched. Both journals confirmed RTX 3080, TAAU 1280×720 → 2560×1440, 32 phase, 7 175 source cards, VSM, GI and history HiZ. A1 includes 52 from warming up before holding. From each window removed the initial 250 ms, SM - median of the references inside the remaining window. The gameplay time was 108,548 c and 59,611 c, respectively.

| Type | Frame A1 P50 / P95, MS | Frame B1 P50 / P95, MS | Winning P50 / P95, MS | SM A1 / B1, MHz |  B1 P50 / P95 count, ms |
|---|---:|---:|---:|---:|---:|
| Inside | 15,089 / 15,848 | 12,573 / 16,162 | +2,515 / −0,314 | 1845 / 1882,5 | 0,215 / 0,365 |
| Passage | 13,603 / 15,309 | 10,816 / 13,044 | +2,787 / +2,265 | 1822,5 / 1830 | 0,244 / 0,389 |
| Low sunshine | 16,844 / 18,260 | 14,256 / 15,999 | +2,588 / +2,262 | 1830 / 1875 | 0,239 / 0,365 |
| Near-external | 8,897 / 9,634 | 7,974 / 9,065 | +0,922 / +0,569 | 1815 / 1830 | 0,250 / 0,345 |
| External far | 7,574 / 8,240 | 7,835 / 8,519 | −0,261 / −0,279 | 1890 / 1890 | 0,009 / 0,211 |

Inside the forest, P50 feed fell 13 117 098 to 3 774 898 triangles P50 GPU pass GBuffer – from 6,237 to 2,618 ms.  23 of 289 B1 intervals exceeded 10 million triangles. P95 the submission remained at the level of 13,133 million, and the P95 frame grew by 0,314 ms. On the far-out appearance, the median feed of needles was zero in both shoulders. Without a second control, the result on this view cannot be compared with noise A1/A2.  SM frequencies inside differ at 37,5 MHz.

The `Bough-coverage-count` tag only measures the passage through the R32U. Projection and hysteresis are measured in conjunction with geometry selection in `Bough-cut` (from inside 1,129 → 0,419 ms P50). Therefore, 0,215 ms is the lower limit of the price of the mechanism on this type of device. The gender created by shadows and GI and the target of 8 ms remain the same.

### Offline analysis of counting and long-range view

** 4×4 's staff grid does not provide a boost on any win.** Of the two variants analyzed, this criterion retains a full R32U view with the same owners combined before being written into the group’s shared memory. In the far view, there is a separate opportunity to remove useless counting. The long-range profile localizes most of the difference in the full frame over time CPU.

#### How much work does the passage do

In five B1 windows, the profile registered a 1 633 launch, one for each frame counted.  1280×720 is the 3 600 of the 8×8, 230 400 shader calls and the same `textureGather` four pixels. It's 921 600 ID. In the **already** group, the table on the owner's 64 for the tiles 16×16. The same four gives one `addOwner` challenge, the mixed four gives four. Each ID after zero dropout and the higher bit causes one shared `atomicCompSwap` (CAS). A match or free slot gives one shared `atomicAdd`. In case of collision and when unloading a busy slot, global `atomicAdd` is performed only for the owner of the crown. [Shader counting](../../../Jivat/shader/materials/tree_bough_coverage_count.comp)

The number of atomists has been restored to **baseline geometry**. For each of the 1 024 firs on each of the 307 frames, the full count coincided with the stored firs `winner_px`. ID translated into Prototype Encoding.  B1 profile contains time, but not the plane of owners after downgrading. The table contains medians by personnel. For `atomicAdd`, the medians of the lower and upper bounds are shown by the possible first owner of each hash slot.

| Personnel operations, P50 | Inside, 146 frames | Passage, 161 frame |
|---|---:|---:|
| Current shader, `addOwner` calls before dropout | 321 625,5 | 373 341 |
| The current shader, shared CAS | 320 094,5 | 363 710 |
| The current shader, shared `atomicAdd` | 319 963–320 068,5 | 363 710 |
| The current shader, global `atomicAdd` | 3 877,5–3 962,5 | 6 265–6 327 |
| Full view with the uniting in the cell 4×4, shared CAS | 77 323,5 | 84 752 |
| Same option, global `atomicAdd` | 1 319–1 379,5 | 1 938–2 001 |

**One countdown per cell.**  1 phase of history already reads pixel `4 × cell + (2, 2)`. Total 57 600 counts. If directly added to the counter, they would give 30 587,5 and 51 507 additional global atoms per frame P50. Dividing the measured 0,215 ms by 16 by the number of pixels or 4 by the number of active calls gives a 0,013 or 0,054 ms from the inside out. These are the landmarks of two linear models. They don't take into account competition for meters and they don't set time limits. [Staff history sample](../../../Jivat/shader/hiz/hiz_history_sample.comp)

| Checking the fixed 4×4 grid on the source frames | Inside | Passage |
|---|---:|---:|
| Positive observations of the "crown × frame" | 4 563 | 3 815 |
| Of those, the grid returned zero | 1 582 | 955 |
| Skips at the crowns with ≥16 wins / maximum missed pixels at one crown | 238 / 33 | 57 / 64 |
| Additional decreases in the "crown × frame" relative to the full counting K=2 | 1 358 | 997 |
| Of these, with ≥16 wins on the frame of the decision / maximum of pixels for such a crown | 89 / 33 | 43 / 102 |

No record passes reached 256 pixels. The TAA phase shift may see the crown later, but does not restore the victory of the current frame. Using one sample to decide on a downgrade would mean changing the acceptance criterion.

**Full view with the uniting in the cell 4×4.** One thread collects four squares of 2×2 and transmits to the shared table each pair of "ID, number of pixels" once per cell.  8×8 Group Covers the 32×32 Pixel. The same ones are left in the test environment 230 400 `textureGather`but groups 920 instead 3 600. At the bottom of the screen, inactive streams must participate in group barriers. When combined with the 1 phase, only the previous central count is taken for the history itself, and for the crowns all are taken 16. With a separate pass, it can be skipped entirely on the frames without a suitable 3D feed.

On the record, the shared CAS number drops to 24,2 % of the original inside and 23,3 % on the pass. For sensitivity assessment, let the `s` fraction of the measured time remain constant, and the rest change proportionally to the number of times measured CAS. Then, with `s = 0`, the count would cost **0,052 / 0,057 ms** from inside/out. Primary `s = 25 %` — **0,093 / 0,104 ms**. For one calculation to fit into 0,100 ms model allows for `s ≤ 29,5 / 23,1 %`. Four readings per cell, ID comparisons and register pressures require measurement. The budget includes projection and exposure. Initial estimate of 398 projections - 0,001–0,011 ms.

#### Why there is too much work in the distant view

All right **393  A1 and 380 frames B1** afterwarming 1 024 imposter, zero nodes and zero triangles of needles. B1 I still run the count **380 once**. `finishBoughVisibility` puts `boughExpanded` after token processing. That’s enough to run from `finishHistory`, even if all the crowns are gone to imposters. In the shader of the cutout for the imposter is located **up to** projection box. Removable work here - viewing R32U. [Completion of the cut](../../../Jivat/common/graphics/treeboughrender.cpp) · [Starting the counting](../../../Jivat/common/graphics/drawcommands_history.cpp) · [Imposter checkup](../../../Jivat/shader/materials/tree_bough_expand.comp)

| Far outside, ms | A1 | B1 |
|---|---:|---:|
| Full frame P50 | 7,574 | 7,835 |
| GPU time-stamped frame buffers P50 | 3,9685 | 3,9692 |
| GPU `Bough-cut` P50 | 0,010 | 0,010 |
| GPU `Bough-coverage-count` P50 / P95 | — | 0,009 / 0,211 |
| CPU beginning-to-end P50 | 7,563 | 7,830 |
| CPU in `present` P50 | 0,116 | 0,287 |
| CPU in `tick` P50 | 3,023 | 3,092 |

 GPU pass price exceeds 0,100 ms in 28 of 380 frames. In the archives, the growth of the full frame is accompanied by an increase in CPU time at 0,267 ms including `present` on 0,171 ms and `tick` on 0,069 ms on medians. Median zones do not add up frame by frame.  SM frequency in all counts of this kind - 1890 MHz in both shoulders. The A1/B1 pair localizes the excess start, but does not establish the cause of the change in `present` or the amount of regression above the control noise.

**Gateing option.** In the existing GPU phase of reset, zero the number of groups of indirect counting start. The first suitable 3D slice, after visibility checks and imposters, allows full launch in the same frame. The condition must include both a compact crown and a full GLB with an available lower level. Otherwise, a window with only complete GLB will be mistakenly deprived of observations. The projection is sufficient for such candidates. In an empty frame, the number of groups remains zero, the usual history of HiZ works, reading the counter on CPU is not required. After the pass, the first serve goes with the original cut and begins a new shutter speed. A missed frame is not counted as zero observation.

Raw profiles and frequencies are stored in the `price/{A1,B1}/frameprofile.csv{,.gpu.csv}` and `price/gpu.csv` archive of the prototype. The number of SM counts in the order of five windows is 4, 4, 3, 3, 3 for each arm. The median is listed in [first-comparison](#first-comparison-on-rtx-3080-26-november-2026).  `verification/offline-review/` contains count scripts, frame-by-frame CSV, profile summary with minimum and maximum SM and playback commands. The initial receipts of the queue - `verification/queue.json` and `verification/queue.csv`. Only recorded data are used for analysis.

### Checks, queues and materials

On the RTX 3080, the `treeBoughCutCases()` function passed 42 076 checks, including the order of the nodes, the two sides of the transition and the down, up and down sequence. The full `gothic-mesh-gltf-test` target in the original tree is not compiled due to calls missing `Gothic::setupVmCommonApi` and `GameScript::findSymbol` in other tests. The focus driver from the archive includes the same test header and links with the libraries of the verified build. Local `scripts/check.py run` passed all six selected tests. Island assembly reaches 17 from 24 action. Full `scripts/island.sh` and the island's route not completed.

| Application gq | Work | Interval of MSC | Waiting/working, with | All of it |
|---|---|---|---:|---:|
| `e04619642c74` |  1 assembly stopped in time after 820/1000 actions | 14:24:10–14:27:04 | 0,281 / 173,077 | 173,358 |
| `75ffc9ec6a2f` |  2 build, compile error of the full test target | 14:28:32–14:30:39 | 0,272 / 126,716 | 126,988 |
| `6955b56526a3` |  3 build, game and focus test linked, stopped on island | 14:32:03–14:32:56 | 0,260 / 53,180 | 53,441 |
| `1a8cc87a12df` | Focus Test and Two A1/B1 Games in One Application quiet | 14:33:06–14:36:03 | 0,270 / 176,204 | 176,474 |

The sum of the assembly applications - 353,787 with 360. Two games out of eight, the game bid took 176,474 s. After exceeding the GPU budget, no new applications were submitted.  `/mnt/shared/gothic-ai/tree-coverage-lod-proto/price/{A1,B1}/` archive contains profiles, GPU tags, positions, settings and logs. `price/gpu.csv` contains frequencies, `verification/` – calibration, parity, test and receipt log, `harness/` – script and run. Local copy of the report — `~/.local/share/gothic-ai/tree-coverage-lod-proto/`.

### Second round. Accurate calculation and price crown-fix

One-count grid on 4×4 missed 1 582 from 4 563 positive observations inside and 955 from 3 815 on the pass. On the pass, one missed crown won a 64 pixel. The prototype reads the whole plane R32U. The stream combines the same ID among the 16 pixels before referring to the common histogram, the group covers the tile 32×32. Collision adds owner counter directly to global memory. At the edges of the frame only existing pixels are taken into account. Median shared CAS decreases with 320 095 to 77 324 in and with 363 710 to 84 752 on pass. Time target counting - 0,15 ms P50.

**Excerpt.** On the 146 frames inside and 161 frame of the passage, the solution for the frame used only previous observations. Percentage represents the proportion of original triangles fed to the lowered crowns, and maximum the largest number of pixels won by one such crown on the original geometry in the current frame.

| K, staff | Serve from inside/pass, % | Maximum wins from inside / pass, px |
|---:|---:|---:|
| 1 | 89,963 / 89,494 | 7 / 56 |
| **2** | **88,660 / 87,797** | **5 / 13** |
| 4 | 86,729 / 85,110 | 3 / 12 |
| 8 | 83,599 / 80,639 | 3 / 4 |

Left K=2. One positive pixel restores detail to the next frame. K=4 it almost does not reduce the maximum when returning on the pass and prolongs the recovery of savings after resetting the history. Inside the first B1 was a 11 frame with no late-onset HiZ. Taking into account the delay of the counter by two slots, all the 22 of the next heavy countdown coincide with these frames and the following ones. P50 GBuffer on the reset and the next frame - 7,044 and 6,086 ms, in the usual frame - 2,617 ms. In the P95 tail intervals themselves, the price of counting was 0,213 vs. 0,215 ms in the rest. With a large feed in the same profile bar, 6 matched the longest 15 intervals. Resets explain geometry spikes. This profile cannot be attributed to them the entire growth of the P95 frame at 0,314 ms.

**Measurement of 26 November.** SHA the three entrances coincided with the accepted test bench.  A1 game ended with 107,495. B1 passed five windows, then completed with SIGABRT via 60,611 with the first frame of the separate matching. The B1 profile closed at normal completion is not preserved.  SM magazine is preserved in its entirety, but it does not contain B1 binding to the boundaries of five windows.

| Type | A1 P50 / P95, ms | A1 SM P50, MHz | B1 against A1 | B2 against A2 |
|---|---:|---:|---|---|
| Inside | 15,144 / 16,158 | 1815 | No profile B1 | Didn't start |
| Passage | 13,687 / 15,155 | 1770 | No profile B1 | Didn't start |
| Low sunshine | 16,936 / 18,733 | 1800 | No profile B1 | Didn't start |
| Near-external | 8,893 / 9,638 | 1815 | No profile B1 | Didn't start |
| External far | 7,892 / 9,264 | 1875 | No profile B1 | Didn't start |

 `8dae7ea59a31bcd78d7ecdd902cc5122fb4e4484387b98d1250d5283d2b27a71` used indirect counting and separate indirect passage of hysteresis with the condition of having a compact crown. The precision-counting Shader passed the GPU test, including a single victory at the edge of the image 35×33. Total in the 42 077 focal test. For this binary, there is no measured price of accurate counting, second comparison, the result of matching owners and depth or paired clips.

In the source after a failure, the diagnostic GBuffer closes before returning to the working slice calculation. The B1 stack indicates `finishBoughVisibility → expand → setPipeline`. In the version for the next check, CPU takes into account the level command, the number of meslets and the visibility of the crown sphere before recording the passage. If there are only imposters in the field of view, the usual cut works without coating bindings and indirect launch. After dropping out on GPU, a compact crown or full GLB with an available rough level opens the count. The projection and hysteresis are performed in Bough-cut. Token ripping resets shutter speed. Results of this version on RTX 3080 are given below.

**island.** Capsule passes 835 checks. The first route launch ended in `pthread_mutex_lock` with code 134. In the profile assembly of the test bench engine-platform was given `JIVAT_ENABLE_FRAME_PROFILE=1`, island-lib when allocating WorldView - no.  RtScene conditional fields are included in the size WorldView. In the state island, profiling is off for both targets. Previous successful 3 island passed all 900 frames with the same LIGHTPRESETS.ZEN messages and four sky textures. Control shows that these messages are compatible with successful completion. With `faae2656c0d7` recovery, the island's targets were reassembled with the same definitions and the capsule passed 835 checks again. The user has made a full route in a separate application before the merger.

| Second round application | Purpose | Waiting, with | Execution, with | All of it |
|---|---|---:|---:|---:|
| `22702d39744b` | Game, island, focus target | 0,276 | 69,276 | 69,552 |
| `d5c708444393` | GPU-test and island, no launch Gothic2Notr | 0,275 | 6,250 | 6,526 |
| `eee32fa20a28` | Price, A1 and B1 | 0,267 | 173,532 | 173,798 |

Total with the first round - 423,339 from 540 with assemblies  356,798 from 1 020 with GPU waiting. Four games out of eight launched. Archive on Ryzen — `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/`.  `price-run/` contains the route and output of each game, the A1 profile, SM frequencies and the login manifest.  `verification/` retains calibration, measured binary source, B1 stack, receipts and island logs. In the original application, the clips were not filmed.

### Recovery series of the second round

 A1 control taken from five saved windows of the first second round application. Recovery assembly took place on the same source tree of the test bench with correction of diagnostic GBuffer, projection in Bough-cut and blank view skipping on the testbed CPU. SHA-256 executable — `73d7fdb3497ba01a6ec6af37c4ba9b80c152d1f2d43f1475e44992e569593ea4`. The set, layout and base were reconciled by three SHA. B1  52 warms up after a break between applications. Parity tested for 409 executable SPIR-V at OFF. The assembly does not contain diagnostic capture of planes R32U. The build archive contains SHA binaries and compilation log.  RTX 3080 has been tested 42 077.

 CPU times are taken on every eighth B frame from an instrumented copy of the test bench file. These include visibility and level commands, coverage binding, and recording indirect launch. File recording is made outside the interval boundaries.  GPU count time - tag `Bough-coverage-count`; in the frames without a team, it is zero. The projection and exposure are inside `Bough-cut`. The price of this pass includes the selection and release of geometry, there is no separate indirect projection start in the final version. Tables show the time of CPU and GPU separately.

| Type | A1 P50 / P95, ms | B1 P50 / P95, ms | A1−B1 P50 / P95, ms | B2 P50 / P95, ms | SM A1 / B1 / B2, MHz |
|---|---:|---:|---:|---:|---:|
| Inside | 15,144 / 16,158 | 10,818 / 11,187 | 4,327 / 4,971 | 11,718 / 15,812 | 1815 / 1830 / 1882,5 |
| Passage | 13,687 / 15,155 | 10,513 / 11,674 | 3,174 / 3,480 | 10,730 / 12,278 | 1770 / 1815 / 1845 |
| Low sunshine | 16,936 / 18,733 | 14,309 / 15,387 | 2,626 / 3,347 | 14,222 / 15,555 | 1800 / 1860 / 1875 |
| Near-external | 8,893 / 9,638 | 7,971 / 8,752 | 0,922 / 0,885 | 7,889 / 8,792 | 1815 / 1845 / 1860 |
| External far | 7,892 / 9,264 | 7,652 / 8,613 | 0,241 / 0,651 | 7,424 / 8,046 | 1875 / 1875 / 1875 |

The first comparison passed the condition of stopping in 1 m from the inside. On the far-range B1 frame accelerated at 0,241 ms P50. The indirect team was absent from all 387 staffing B1 and 399 staffing B2 window. Uncertainty over control spread remains: A2 did not start after the reconciliation failed B2.  B2 strings are self-measurements. There is no second double win and A1/A2 noise score.

| Type | GPU  B1 P50 / P95, MS | GPU  B2 P50 / P95, MS | All Bough-cut B1 / B2 P50, MS | CPU  B1 / B2 P50 mechanism, ms |
|---|---:|---:|---:|---:|
| Inside | 0,245 / 0,373 | 0,213 / 0,361 | 0,420 / 0,444 | 0,0129 / 0,0129 |
| Passage | 0,243 / 0,371 | 0,240 / 0,385 | 0,426 / 0,418 | 0,0132 / 0,0131 |
| Low sunshine | 0,234 / 0,362 | 0,234 / 0,360 | 0,407 / 0,409 | 0,0131 / 0,0139 |
| Near-external | 0,252 / 0,347 | 0,251 / 0,342 | 0,722 / 0,719 | 0,0111 / 0,0113 |
| External far | 0,000 / 0,000 | 0,000 / 0,000 | 0,010 / 0,010 | 0,0310 / 0,0295 |

The 0,15 ms benchmark inside will not be reached in both launches. The reduction of CAS in the model did not give a comparable reduction in the duration of the GPU pass. Exact share of sampling time, combining different ID atomists are indistinguishable by two marks. On the far side, CPU spends about 0,030 ms P50 on bypassing candidates, recording counting commands takes zero.  CPU and GPU times cannot be added to estimate the change in the full frame.

**Owner and depth reconciliation.** In the long-range control frame, CPU did not record the count command, GPU groups - zero. The four frames inside were 487 938, 488 766, 488 404 and 488 439 reference winning pixels of undegraded crowns. The first one shows one difference in ID and one difference in depth bits. In the next three frames, both counters are zero. Total 1 953 547 verified pixels and zero transitions to empty pixel. The check saves aggregates without coordinates and values of different pixels, so it is impossible to establish whether the two differences relate to the same pixel and which crown changed the winner. The exact zero criterion is stopped until A2.

**Clip on.** `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/recovery/B2/crowns.mp4`, H.264, 2560×1440, 30 personnel/s, 180 of personnel. The beginning of the gust and two directions of passage, then the low sun marked by frames 0, 44, 90 and 136. The video and all five price windows were shot in one game, the recording started after the measurement was completed. Copy on Mac — `~/Movies/GothicAI/tree-coverage-lod-proto/round2/ON.mp4`. SHA-256 archive — `11e46cdae85ca0ff720d14d31c8c9d524d4f16660b9ff336c2da34e06c23897c`. At this stage, only a video of ON was recorded. The pair clip OFF shot in A2.

| Reconstruction application | Interval of MSC | Expectation/execution, with | All of it |
|---|---|---:|---:|
| `faae2656c0d7`, build | 15:33:55–15:34:52 | 0,268 / 56,518 | 56,786 |
| `f7d9138aa591`, quiet B1 and B2 | 15:35:57–15:39:58 | 0,271 / 240,173 | 240,444 |

Recovered B1 and B2 occupied 107,994 and 123,105 from start-up to completion. Just the first round — **480,125 from 540 with assemblies 597,242 from 1 020  GPU queue and 6 from 8 games**.  quiet has an exit code 0: both games recorded profiles, then the script stopped the series on the counters `proof.json`.  `round2/recovery/` archive contains profiles, events, settings, frequencies, clips and `stand.log`, `round2/verification/` contains initial receipts, calculation, calibration and tooling CPU. The island's full route is postponed until separate approval before the merger.

### Condition of admission agreed before A2

In four frames with approximately 1,95 million reference winners of undegraded crowns, no more than two pixels are allowed with the owner divergence or depth. The tolerance is applicable only at the confirmed coordinates of equal depth at the border with the lowered crown. Each pixel must satisfy this condition. The number of transitions to an empty pixel should be zero. Additionally, the user accepts paired clips ON/OFF. Error of the path of coverage, different depths without confirmation of the equidistance boundary or the absence of coordinates leave the check open. Previous B2 units do not confirm the tolerance by themselves.

### A2, pair clips and checking of controversial pixels

**Result.** The price has passed both comparisons. The reconciliation violated the agreed condition of equal depth. At the time of measurement, the prototype was turned off by default. Later, the user took the form and inclusion of the default measure. [Visual acceptance](#visual-acceptance-of-26-november-2026).

A2 removed after a break from 52 from warming up on the same `73d7fdb3…` binary as B1 and B2. A1 — preserved control of the previous application. All three SHA test benchs match. Only five identical windows were used for the price before the clips were recorded. In two columns of winning, a positive number means a reduction in frame time.

| Type | A2 P50 / P95, ms | Winning A1−B1 P50 / P95, MS | Winning A2−B2 P50 / P95, MS |  A1–A2 P50 / P95, MS | SM P50 A1 / B1 / B2 / A2, MHz |
|---|---:|---:|---:|---:|---:|
| Inside | 15,216 / 15,964 | 4,327 / 4,971 | 3,498 / 0,152 | 0,072 / 0,193 | 1815 / 1830 / 1882,5 / 1845 |
| Passage | 13,627 / 14,934 | 3,174 / 3,480 | 2,897 / 2,656 | 0,060 / 0,221 | 1770 / 1815 / 1845 / 1807,5 |
| Low sunshine | 16,891 / 18,524 | 2,626 / 3,347 | 2,669 / 2,970 | 0,045 / 0,209 | 1800 / 1860 / 1875 / 1815 |
| Near-external | 8,918 / 9,595 | 0,922 / 0,885 | 1,029 / 0,803 | 0,025 / 0,043 | 1815 / 1845 / 1860 / 1845 |
| External far | 7,765 / 8,998 | 0,241 / 0,651 | 0,341 / 0,952 | 0,127 / 0,266 | 1875 / 1875 / 1875 / 1875 |

In the far window, no B1/B2 frame recorded a GPU count command. The price of the calculation itself from the inside is 0,245 / 0,213 ms P50 at the 0,15, CPU — 0,0129 / 0,0129 ms. Separate check-up in A2 caused regular HiZ diagnosis when switched off coverage. In each of the five frames, she tested the 921 600 pixels, found zero depth differences and zero remote winners. Full-time check brought `failed`: from the route from 248 pairs here were five. In four internal frames, her owner comparisons gave a difference between 483 330 and 484 554. The off path does not write a unique ID instance of a compact crown. This control does not prove the identity of the owners coverage ON/OFF. Reference table — `round2/a2-control/A2/tree-hidden-3b.csv`.

**Original B2.** The only mistake is that `attempt=4214`, `frame=863`.  TAAU **2 from 32** phase restored, countdown Halton 3. In `frameprofile.csv`, the end of deterministic load waiting corresponds to the 3784 attempt, the last with a zero delta before switching to fixed 50 ms and resetting the history. From it to the controversial frame, 611 passes of TAAU are recorded, including two in the video frames. When numbered from scratch, this is a frame TAA 610. The same algorithm gave a 612 frame and a 4 phase for the first internal measurement of the instrumented repeat, which coincided with a direct recording from the render. Coordinates, raw ID and individual depths of the original error cannot be restored: its shader recorded only the sums of the error. The next three frames of the initial reconciliation had zero counters.

**Instrumental repetition.** Before the working cut, the previous state of exposure is maintained. When checking, each pixel with a change in owner or depth is counted once. For the first three different pixels, the shader saves the 3×3 window in the coordinates of the internal R32U 1280×720, two raw ID countdown, cluster numbers, previous and current slice age, depth bits. The protocol stores the sample number, slice token, frame and phase TAA, number of ups and downs. The test is valid only with an explicit reconciliation command. SHA binary — `871f7089dcbc811279aa72a68058537905ac4cd108508a07c1153b2038d6205c`.

Four frames on the original schedule gave 488 702, 488 464, 489 336 and 488 150 reference winners of undegraded crowns. In the first, second and fourth frames, all discrepancies counters are zero. In the third, both coordinates simultaneously changed the owner and depth. On 1 954 652 pixels, 2 of different coordinates 2 divergences ID, 2 depth, 0 transitions to empty pixels. This is `attempt=4274`, `frame=866`, TAA 615 frame, phase 7. In the frame, one crown detail increased, two decreased.

| pixel | Reference cluster/example | Living cluster/example | Age of reference/live crown | Bits of depth, standard → living | Difference, ULP |
|---|---|---|---|---|---:|
| (649, 236) | 29365 / 82913 | 29329 / 82841 | 0→0 / 1→2 | `3f7f8f9b` → `3f7f7efd` | −4254 |
| (977, 208) | 27466 / 80296 | 27470 / 80304 | 0→0 / 2→2 | `3f7edb89` → `3f7ec981` | −4616 |

Both reference and both living ID point to instances of compact crowns. In both pixels, the coarser DAG slice was closer to the reference surface. One winner has dropped on the current frame, the second was demoted on the previous one. All eight neighbors around each coordinate have retained their owners and belong to undegraded crowns. The difference in depth excludes the rearrangement of equidistance fragments. **Both coordinates violated the original condition of equal depth**, despite the two-pixel limit being met.

After four main frames, the full cycle of 32 consecutive phases was separately checked. On 15 626 975 pixels obtained 9 differences of owner and depth in 9 different counts and zero empty pixels. All nine new winners are closer to the benchmark.  2 phases are found (652, 210) and (660, 186) for the pair 29365 → 29329. This is evidence of a mechanism in the initial failure phase, not the coordinates of the original frame. In the table, each row contains uncompressed values of one window count. [Raw 99 countdown 3×3 for all 11 coordinate](tree-coverage-lod/coverage-witness.csv)

**Reason and option of correction.** A reduced compact cut changes the set of rasterizable cards. When baking a parent, the child coverage is averaged, the tops of the parent card are placed on the plane of the median depth. Such a parent can fill a pixel in the lumen of a normal slice before the more distant undecreased crown. Correcting one recording order or increasing K does not protect against this event: the second winner was already at a rough level. The next editing project requires a restriction of replacement in the overlap area: where a rough card can introduce a closer opaque surface, leave the usual cut of the corresponding branch. The safety condition must take into account the alpha silhouette, depth and both sides of the transition. Two ID the table is not suitable as a list of exceptions. The implementation and measurement of such a condition will require a separate circle. [Building a parent card](../../../scripts/content/mesh3d/blender/tree_hierarchy_bake.py)

**Acceptance clips.**  Mac — `~/Movies/GothicAI/tree-coverage-lod-proto/round2/ON.mp4` and `OFF.mp4` in the same folder.  Ryzen — `round2/recovery/B2/crowns.mp4` (ON) and `round2/a2-control/A2/crowns.mp4` (OFF). Both 2560×1440, 180 frames, 30 frames/s. The gust, both directions of passage and low sun in both videos are tagged with 0, 44, 90 and the other video 136. Absolute playing time is different after additional warm-up A2. SHA-256 OFF — `5dc59055d62e1e3f90ad6d8d1f4884db852fec503fce5b9f0b780682084d33f4`. Both copies are checked with the archive.

| Application | Purpose | Expectation/execution, with | All of it |
|---|---|---:|---:|
| `3c8401025cf5` | A2, OFF video and control HiZ | 0,279 / 201,415 | 201,695 |
| `b5f7c6230384` | Bridging tools | 0,254 / 46,949 | 47,202 |
| `006cd489a122` | Standby ON reconciliation | 0,257 / 131,809 | 132,065 |

Total **8/8 game**, **527,327/540 assembly-wise** and **931,002/1 020 with GPU**. Source journals — `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/{a2-control,witness,witness-build}/`.  `round2/pixel-analysis/` contains `original-proof.json`, `witness-proof.json`, CSV pixels and receipts, phase calculation, `abba.json` and scripts. The full island then passed through a separately agreed window.

### Full Island 26 November 2026

 Ryzen checked `59d564e44` revision with default enabled coverage LOD. Island targets are collected with the same definitions of personnel profiling and application time as `engine-platform`. Staff `scripts/island.sh` used the prepared build cache through the test bench adapter. Route and `island_check.py` check taken from this revision. The capsule passed all 835 checks. SHA-256 binary `engine-island` — `b9ee86532084603aac6b6a23a3789bfb41aaa76f4e3b22ebeb2f0615af978649`.

The program passed 60 seconds of the route and ended with the code 0.  900 frames, four transitions between sections, 14 downloads and five unloads, one jump with a landing and three snapshots are tested (beach, rocks, hill).  1 486 is not prohibited in `strace`. Warnings about `LIGHTPRESETS.ZEN` and four sky textures remain. After the flags aligned, the previous `pthread_mutex_lock` failure did not reproduce when exiting.

| Application | Purpose | Waiting, with | Execution, with | All of it |
|---|---|---:|---:|---:|
| `fa042e20590a` | Assembly and testing of the island's program | 0,176 | 48,466 | 48,642 |
| `79b900efa0fb` | Route, trace and clip | 0,186 | 449,750 | 449,936 |

Two applications were taken by 498,578 with total. In the launch report with the transfer of results - 503 with the agreed 540 s. There were no additional Gothic2Notr launches.  `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/island-default-on/` archive contains `report.json`, `clip.mp4`, three snapshots, events, track, build log and receipts `metadata/queue.csv`. Checksums of all 17 files checked after copying.

### Integration with the frame recording pipeline

After the island, a pipeline line entered the branch from `a8aac4d28`. The window and the crown subsystem read one switch `JIVAT_RENDER_PIPELINE`. When it is turned on, coverage immediately selects the previous slice. The recording stream skips `entries` bypass and reading live clusters. The size of the diagnostic cut buffer is taken from `pubEntryCount` published in the preparation of the frame.

On Mac focus `treeBoughCutCases()` passed 42 077 check-up Metal. On first run, the Metal compiler rejected the name of the `quad` function in the shader of the count. After renaming it to `sampleOwners2x2`, the SPIR-V executable instructions matched in a bit after debugging names were deleted. All 409 variants of SPIR-V OFF path matched `origin/main` when compiled without debugging information. In a separate check of flag selection with a test substitution of the available HiZ history, both settings turned on gave the initial cut, and when the pipeline is turned off, the coverage was turned on and off with its toggler.

Price measurements and paired visual acceptance are for pre-integration revisions.

### The Full Island After Integration

26 november Ryzen `scripts/island.sh` passed on `de4cf7d50` with default settings (`coverageLod=1`, pipeline off). Manifest 52 files engine matched with a copy of the test bench. SHA-256 assembled `engine-island` — `9d1d8a7ecfb02562e4efbcff391309e05ec8aacd1b9acb65ec349be1427822fa`. The island's program passed all 835 checks.

The route ended in 60 seconds of game time with code 0.  900 frames, four transitions between sections, 14 downloads, five unloads and landing jumps are tested. Photos of beach, rocks and hill are saved, as well as a clip 1280×720.  `strace` tested 1 486 pathways, prohibited addresses — 0. Reports of missing `LIGHTPRESETS.ZEN` and four sky textures repeated. The route check was carried out without errors.

| Application | Purpose | Waiting, with | Execution, with | All of it |
|---|---|---:|---:|---:|
| `52d5352ecb01` | Assembly and testing of the island's program | 0,176 | 82,212 | 82,388 |
| `edb03f660e48` | GPU-route, trace and clip | 0,188 | 438,923 | 439,111 |

GPU-the application is within the 480 limit. The assembly was accounted for separately. In the launch report with the assembly and transmission of results - 524 s At the same audit, 42 077 bough-cut tests were re-run on Metal, six tests from `scripts/check.py plan/run` and a bit-by-bit comparison of 409 variants of the SPIR-V OFF path `a8aac4d28`.

Archives — `/mnt/shared/gothic-ai/tree-coverage-lod-proto/round2/island-pipeline-de4cf7d50/`. It has `report.json`, `clip.mp4`, three pictures, track, magazines and receipts `metadata/queue.csv`.  23 Files Checksums Verified on Storage.  Ryzen archive is also available through `~/gothic-ai/tree-coverage-lod-proto/round2/island-run-pipeline-merge/output/`.
