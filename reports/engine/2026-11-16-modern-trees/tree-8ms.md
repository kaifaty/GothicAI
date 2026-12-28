# Forest from 1 024 fir in 8 ms: remaining options

Date: 2026-11-25. Status: Study completed; user decisions are accepted, execution has begun. Budget run and queue study - 0: all below is taken from code, open PR and saved runs on the Ryzen. Target: Full frame ≤ 8 ms on test bench `perf-trees` with 1 024 fir (RTX 3080, Vulkan, TAAU 1280×720 → 2560×1440). Note brings state down after November 18–25 measures and flags remaining options; it continues with [methodologies](tree-optimization.md), [shadow-price](tree-shadow-cost.md) and 8 ms plan from 22 November (Section "Dense Forests in the 720p"in [tree-plane](../../../docs/trees-plan.md)comes with PR #1705).

**User decisions 2026-11-25:**  8 ms target - over median (P50); coarsening of the silhouette of the shadow at medium distance (A1) and changing the fog mask to ~6 % texels (A2 m4) are acceptable; reduced internal resolution (E) is prohibited. The 1 batch and B1 diagnostics were delivered to Codex: branch `codex/tree-8ms-batch1` (from the stairs PR #1705) and `codex/tree-8ms-b1-diag` (from main).

## Summary

1. **The frame does not fit into 8 ms in any window.** Heated forest: P50 11,3–11,5 ms, P95 12,2–12,5; pass-through P50 10,8–11,0; underspruce P50 14,2–14,6. Share of staff in the budget 8 ms — 0 %. The gap in the median is about 3,4 ms, on P95 - about 4,5.
2. **One measure is not.** The largest uninfused arms: L4 for the middle needles in the solar shadows (measured by −1,0 ms of the frame from the inside) and screening hidden needles, which gives 82,8 % of the served triangles and zero pixels ( −1,0…−1,6 ms score, need a prototype). The rest is 0,1–0,5 ms.
3. **The second ceiling is the processor.** The main stream outside the slot waiting is about 9,3 ms in the heated forest. Even with GPU 8 ms, the frame will not be satisfied until CPU becomes ≤ 8: you need to shoot another ~1,3 ms outside the render of trees.
4. **A dozen and a half ways have already been tested and have not given a reproducible win** (section 2). You don't have to repeat them.
5. **A realistic path** — batch of shadows (−1,3…−1,9 ms) + hidden needles (−0,7…−1,3 ms) + trifles (−0,2…−0,4 ms) + CPU (−1,3 ms). The amount covers the gap in the median; P95 the low sun is a separate work.

## 1. Stand and current price

**Configuration.**  1 024 A fir with hierarchy (Variant B of early mergers)  `JIVAT_TREE_BOUGH_LOD=1`, `shadowLevels`, imposter, HiZ history, wind attenuation, regular GI and VSM. Cameras - `perf-trees.bench` plus a view "under the spruce in low sun". **Important: in the game the pilot is switched off by default**; all numbers below - with the pilot on, which runs the ladder of shadows and rules L4. Comparison "of off against on with all measures" – separate run before the decision on silence (section 6).

**Video card, heated forest.** Full frame profile from 24 November (`main` `28302c041`, `/mnt/shared/gothic-ai/forest-frame-budget-20261124/`,  `codex/forest-frame-budget-report`) branch adjusted for the infused 25 of November L4 fog m5–m6 (atlas became 2,94–2,99 instead 3,74):

| Passage | ms | Purpose |
|---|---:|---|
| `VSM-rendering` | 2,94–2,99 | solar atlas and lamps |
| `VSM-pages`/`visibility`/fog | 0,45 | page requests, selection, packaging |
| `GBuffer` | 2,78–2,91 | mainland |
| selection + HiZ history + `Bough-cut` | 1,0–1,1 | cut-out |
| GI (tracing, lighting, convolution, `Irradiance`) | 2,0–2,3 | lens |
| sunshine + AO | 0,37 | |
| sky, fog, marsh | 0,21 | |
| water, reflections, transparency | 0,06 | |
| post-processing + TAAU | 0,42 | himself TAAU 0,14–0,15 |
| grass | 0,2 | |
| **whole-body** | **~11,3–11,5** | |

 25 control November (`sun-crown-compact-20261125/result/`, A)  P50 11,471 / P95 12,546, GPU P50 11,438, atlas P50 2,983, `encode_main` P50 2,538, served 4 435 028 of needle triangles 7 153 krone membrane.

**Main stream, heated forest** (the same profile 24 November:)tick world 3,96 (3,12 logic, from it simplified NPC 1,66),  1,47 animation and camera, 3,31 command recording (2,70 main pass), other ~0,5; slot-waiting 2,45. Simulation and recording together – 8,74 ms, all main stream without waiting – 9,26 ms.  P50 11,71 / P95 12,90 frame interval – frame limited to the graphics card but with GPU 8 ms, the limiter will be CPU.

**Worst species.** Under the spruce at low sun: frame P50 14,25–14,62, P95 15,8–16,1; atlas 5,6–6,2 ms, `GI-Lighting` 1,85 ms (sun rays from hit points go to 500 ms). First entry into the forest: P95 16–18 ms due to TLAS assembly and re-establishment of the descriptor bank; baket updates (infused in 24 November) and selective descriptors removed most of the, but the first input remains a separate window.

## 2. It has already been verified that there is no reproducible winnings

Don't waste your time running again. Numbers are from saved A/B/B/A series with warming up, where it is not otherwise stated.

| Mera | Result | Where it's written |
|---|---|---|
| Early screening out of fully transparent 2×2 groups `GBuffer` | 45 % groups of needles are transparent, but the winning frame is not (reproduced pair signs diverge) | [tree-optimization.md](tree-optimization.md#checking-the-early-dropout-of-transparent-needles-on-rtx-3080-2026-11-23) |
| Separate early depth of slice cards | +0,78…+3,40 ms: the depth passage costs almost as much as `GBuffer`, the price is set by geometry, not paint | [tree-bough-lod.md](tree-bough-lod.md#cheap-cut-out-drawing) |
| Visibility buffer for near needles | `GBuffer` −0,24 ms, but recovery +0,52…+0,61; normal and ORM Outside Admission |  `codex/fir-visibility-buffer` branch, archive `fir-vbuffer-20261123` |
| The slugs are removed from the depth of the receivers in VSM | conservative 0 %, direct ~2 % with shadow change | [tree-shadow-cost.md](tree-shadow-cost.md#selection-of-pairs-by-depth-of-receivers-2026-11-23) |
| Overlap on the finished solar atlas m0–m1 | 1,1 % / 4,0 % triangles below the 25 % reference for an individual early phase |  `codex/sun-depth-m01-report` branch, archive `sun-depth-m01-20261123` |
| Precise reuse of sun pages in live hours | 0 %: the projection of the sun does not retain the basis in any frame | plan 22 november (PR #1705), archive `forest-dense-16/runs/20261122T143310Z` |
| Reuse of the tops when re-filing on m2 | +0,6 ms frame: additional deformation pass is more expensive than savings (3,45 feed per smack, up to 21 recording) | archive `sun-m2-vertices/result-compatible` |
| Compact outputs of the solar mesh shader | no difference: frame 11,47 vs 11,49 | archive `sun-crown-compact-20261125` |
| GI: squirt | 2,030 → 2,028 ms |  `codex/gi-lighting-lod-report` branch, archive `gi-delta-20261125` |
| GI: 64 direction of samples beyond 20 m | there's no winning inside; at the approximate brightness to 23,4 % at tolerance 2 % | ibid., archive `gi-far-20261125` |
| GI: base-sheet | convolution 0,437 → 0,502 ms | ibid., archive `gi-basis-20261125` |
| GI:  1 024 trace cache of remote samples | `GI-Trace` −0,045 ms., no win shot; hit 10 % |  `codex/gi-trace-cache` branch, archive `gi-trace-cache-1024-20261123` |
| GI: scatter-light | retracement 134 → 302 samples / frame; retention returns 86,6, but sample availability drops to 0,26 % vs 74 % |  `codex/tree-gi-relight` branch, archives `gi-stable-20261123-step4`, `gi-probe-retention-20261123` |
| GI: stochastic coating of needles from 5 m | −0,08 ms GI, indirect light −6,35 % - out of tolerance in all scenes |  `codex/gi-lighting-lod-report` branch, archive `gi-crown-5-20261125` |
| Weeding out the upper branches and whole crowns off-screen |  0,6 million triangles out of frame, shot win not confirmed; cutting off at current early depth from the inside — 0 | [plan](../../../docs/trees-plan.md#spatial-weeding-of-upper-crown-branches), PR #1705 |
| Cash the lamp pages | +1,6 ms: collection of changes to CPU and general mutex | [why not](../../render-features/2026-11-04-vsm-cache/why-slower.md) |

A general lesson from these experiences: **the price is set by the geometry, not by coloring and not by formulas**. Measures that remove only pixels or only calculations on the same feed don’t pay off on this test bench. Measures that remove the feeds themselves work: levels, L4 in shadows, cut-off before writing commands.

## 3. The foundation: what's already in

Mush and imposter levels, wind attenuation, crowns outside the bars, accurate check HiZ (3) a and biphasic history (3b), reuse of history tables, selective descriptors in the passage of history buckets update, your shadow level 800/400 px, cutting off triangles at the edges of the sun page (#1740)whole L4 on m7–m8 and on pages of fog m5–m6. Condition and switches in [tree-plane](../../../docs/trees-plan.md#how-it-works-now).

 PR open on the subject: **#1705** - 800/400/240 px shadow ladder and cutting off the whole crown before feeding needles; **#1710** — weeding out the paws on the frame and the depth (pyramid modes 0/1/2); **#1708** — forest Measurement Options with a Single Application; **#1790** — LOD long-range NPC (post processor).

## 4. Remaining options

### A. Sunshades - 2,9 atlas ms, ceiling 4,2 ms

Ceiling measured by 22 November: complete shutdown of the sun shadows of fir trees gives a frame of 12,84 → 8,68 ms from the inside and 12,31 → 9,62 on the aisle (archive `fir-cpu-sun-cost-20261122T162054Z`). And down below, the fractions of this ceiling.

**A1. L4 for medium needles in solar m0–m6 – priority 1.** Measured by 22 November ( `fir-mid-sun-20261122T165000Z/abba/`): high-fruit 225–914 px with 1080p (inside 195 from 1 024) gives off the L4 (1 180 triangles) instead of L1/L2 (14 412 / 5 189). Solar triangles needles −24,6 % inside and −23,7 % in the passageway; `VSM-rendering` 5,01 → 3,95 and 3,90 → 3,18; ** −1,02 / −0,70 ms on average, −1,03 / −0,77 on average P95**, double-paired A/B/B/A. That's 24–25 percent of the ceiling.  1 rule selects the shadow range of the hierarchy (`treelevelband.h`, `visualobjects_levelband.cpp`) on top of the ladder PR #1705. In the full needle band, L4 takes a share L1. In L1/L2 and L2/L4 bands, one side is a whole L4. Risk for the species: the silhouette of the shadow at a medium distance becomes coarse, small gaps are filled; acceptance - a clip of departure and return through the 225–914 px band and pairs under the spruce, the user watches.

**A2. Geometry of records needed only by fog is a priority 2.** Mist marking adds 120 853 pair and 6,22 million triangles from inside; atlas without it 2,05 vs. 3,39 ms (25 measurement November, archive `sun-fog-demand/result-confirm/`). L4  m5–m6 is already in the (−0,43 ms atlas).  m4–m7 gives 3,93 million added triangles from the inside. Options for increasing risk:
- L4  m4 (m4–m6 range in its entirety)  3,399 → 2,788, frame P50 11,877 → 11,230, but the fog mask changes to 5,745 % texels, maximum 18 from 32 steps (archive `sun-fog-lod/result-lod-paired/`). Against the infused m5–m6 add ~0,15 I'm a little bit of a shot, but it changes 5,7 % Tex mask instead of 1,8 %.
- Separate coarse crown or shadow imposter only for recordings without surface receivers: imposter - 2 triangle instead of 1 408, depth is already baked in satin; need orientation to the sun (current imposter facing the camera) – the middle edit of `DrawCommands` and shaders. Acceptance - a mask of fog and full illumination of fog in motion, direct shadows of surfaces coincide.
- Coarser fog pages (shifting m4–m7 to level): −0,19 ms  5,6 % Texels and up to 17 steps are worse than L4 at the same gain; not recommended.

**A3. Near L1 on m4–m6.** Measured by 22 November ( `fir-near-m456-20261122T180706Z/abba/`): P95 frame −0,245 ms on the pass, inside indeterminately; `VSM-rendering` 3,81 → 3,57 and 3,11 → 2,84. A little measure after A1; control is already using the average L4.

**A4. A narrower fog depth boundary.** Now for all the counts of the epipolar line is taken `min(dBegin, dEnd)`, although the depth of the visible area varies along it. More accurate border will reduce fog page requests. No number; you need to check full illumination of fog and direct shadows. Cheap shader edit, but the win is unknown.

**A5. Quantization of the Sun's Turn + Cache of Static Pages.** If only A1–A4 would not be enough. With live watches accurate reuse 0 %; quantization of the sun's pitch risks stepwise shadow movement, and lamp cache showed +1,6 ms on infrastructure. Major high-risk edit; start by diagnosing the proportion of suitable tiles in a quantized sun.

### B. Main view: `GBuffer` 2,8–2,9 ms

**B1. Hidden needles versus depth containing near crowns - 2 priority, after diagnosis.**

Facts (22 November measurement, `fir-view1-pixels-20261122T184646Z/` archive): from 1 024 oils **990 don't give a single pixel**; 626 no longer they are (squirted with a squirt,)and **364 spruces serve 3 671 029 triangles of needles – 82,77 % of all served needles – and do not win a single pixel**.  34 firs, 763 999 triangles.

Why the current cut-off doesn't see them: Early depth (`HiZ-history-depth`) draws winners of the previous frame, but **cut-off** - a slice of the frame is not yet selected (`finishBoughVisibility` comes after early rendering, [renderer_hiz_history.cpp](../../../Jivat/common/graphics/renderer_hiz_history.cpp)). In 489 014 from 489 016 pixels visible needles early depth beyond the needles (PR #1705). Against the same depth tested paws regimes PR #1710 and grass, so cutting deep inside gives you a lot of scaling 0. The geometry covering the rear spruces appears only in the main passage.

Candidate: **draw in early depth a slice of the past frame** (the selection is stored by instances, the geometry of both versions is already in buffers, the wind considers the same shader), then test the nodes of the current slice on a fresh pyramid before writing in the `boughEmit`. It's a two-phase HZB ([UE 5.1](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5.1-release-notes), [UE 5.2](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5.2-release-notes)) at the node level: rejected nodes can be rechecked at fresh depth after early rendering, as 3b rechecks the clusters. The cut-off acts only in its main form: a branch hidden from the camera can cast a visible shadow.

Early depth of +0,3–0,5 ms (visible crowns of ~0,76 million triangles) `GBuffer` −1,0…−1,6 ms (3,67 million × 0,45 ns minus test price). Pure −0,7…−1,3 ms from the inside; less on the aisle due to camera movement. **First, the diagnosis of one run:** count nodes that are provably closed according to the final pyramid of the previous frame (`hiz.hiZ` already contains crowns) - this is the upper limit without changing the early rendering. If ≥ 20 % of the supplied needles - prototype and series A/B/B/A.

Acceptance: zero lost pixels, bitwise matching depth and ID to TAAU on the same ticks, wind, turn, teleport, reset history; the video of the passage is watched by the presenter and the user. Risk: growth of early rendering and false cut-off when mismatching wind phases - the box of the node is taken with a reserve of wind, as in the case of a box of the node PR #1710.

**B2. The map of normals only in the near needles.**  25 measurement in November ( `tree-normal-cost-20261125/result-timed/`): disabling reading of the normal map for all crowns gives `GBuffer` 2,912 → 2,782,  11,362 → 11,244 (−0,12 ms).  1, the usual GLB saves the card to the L0/L1. In a compact cut, the entire crown below the author's threshold passes to the top normals L2. In the bench spruce it is equal to 200 px in the internal frame 720p. Normal shells are already in the tops. Acceptance - a couple of frames on the thresholds.

**B3. Close circuit of cards (6–8 vertices).** The painted area falls by about half, but the triangles become more, and the `GBuffer` on this test bench is limited by geometry (0,45 ns per triangle of the slice). Expectation low; generator-modification. Low priority.

**B4. Early imposter (Variant B, 100 px).** Editing only set: helps the appearance (from 300 m forecast of needles ×0,01 to L0–L4), from the inside of the forest almost nothing changes. View received by user; atlas on 100 px gives 0,68 Texel per pixel at the top edge of the junction.

### C. GI — 2,0–2,3 ms

Cheap ways exhausted (section 2). It's left:
- **Retention of samples without collapse of availability.** Rare relight saves relight (P95 GI 2,52 → 2,00), but the samples needed by the neighbors are replaced and traced again. The subject of the test is an early signal of a change in light (the current threshold sees a change after choosing the next portion of directions) and prolonging the life of samples created at the request of neighbors without blocking new requests. Upper ~0,5 ms, risk of delay when changing the day (already observed +32 % brightness through 0,5 s).
- **The length of the solar beam from the point of impact - 500 m.** Texel Contribution Limit (long-range flaps are only important in low sun). Diagnosis of readings of alpha by distance is already there: from 5 m 19,8 % of readings from the inside are replaced, of which 790 850 is rays to the sun. No winning number.
- **Microcards of opacity.**  [research](tree-optimization.md#whats-wrong) hardware acceleration - with RTX 40;  RTX 3080 wins are not expected. Extension can be available – check the capabilities of the card before spending a run.

Waiting ≤ 0,3–0,5 ms at high risk to light. After A and B.

### D. CPU mainstream

Based on `0b5106347` (first batch, [#1801](https://github.com/kaifaty/GothicAI/pull/1801)) assessed the remainder within the wind and LOD firs, resource publication and animated passage. Median below recalculated from `frameprofile.csv` by sent frames, with the first 250 ms cut off from each window. The main flow time is calculated on each frame as `end_ns − begin_ns − fence_poll_ns`. The frame is measured between neighbouring `begin_ns` same-window. The animation shows `parallel_animation`, which is included in `finish_step` along with the camera.

| Archive and view | `tick` | Animation / `finish_step` | `encode_main` | Mainstream | Frame P50 / P95 | FPS | SM, MHz |
|---|---:|---:|---:|---:|---:|---:|---:|
| 24 november, heated forest from the inside, 327 intervals | 3,758 | 1,328 / 1,449 | 2,670 | 9,003 | 11,732 / 12,858 | 85,31 | 1 860 |
| 24 november, re-pass, 521 interval | 3,746 | 1,686 / 1,820 | 2,962 | 9,634 | 11,016 / 12,224 | 90,77 | 1 845 |
| 25 november, 1 (F/F) batch, pass, 365 / 363 interval | 3,603–3,656 | 1,475–1,486 / 1,629–1,650 | 2,789–2,810 | 8,946–9,004 | 10,318–10,422 / 11,482–11,484 | 95,80–96,26 | 1 830–1 837,5 |

Times in MS. The first two lines - `28302c041`, archive `/mnt/shared/gothic-ai/forest-frame-budget-20261124/evidence-final/`. The last - ranges on two ready-made repeats `ae2a453d1`, `/mnt/shared/gothic-ai/tree-8ms-batch1/result-20261125T135755Z/{02-all,03-all}/`.  F assembly made before #1799. Inside the forest, after 6,5, hundreds of frames were still updated with the descriptors or going to wait in the 1 batch TLAS. For the heated view, the re-entry profile from 24 November was used. Archives provide separate landmarks for different assemblies and routes.

- **Wind and LOD.** In two repetitions with then poured editing [#1775](https://github.com/kaifaty/GothicAI/pull/1775) after cutting off 250 ms, the median of the frame-by-frame sum of two rounds — **0,454–0,456 ms from inside and 0,511–0,528 ms on a pass**. This is the entire duration of both rounds, together with the necessary calculations. Previously specified 0,85 ms in the transition from 10 to 1 024 firs included the rest of the command record. The already proven reuse of projection between materials in two pairs has changed the  LOD median at −0,004 / +0,001 ms from the inside and +0,004 / +0,005 ms on the pass (B − A). The moving camera changes the screen height and weights of the stripes that are included in the exact frame commands. [Wind boundaries](tree-wind.md#reuse-of-the-calculation-for-cpu-2026-11-24),  `/mnt/shared/gothic-ai/fir-wind-bounds-20261124/result-warm/` archives and `/mnt/shared/gothic-ai/fir-lod-projection-paired-20261124/result/analysis/`.
- **Resource preparation and publication.** In both heated windows 24 November and on the aisles of the 1 party - zero re-creation of the bank, point updates of the array of descriptors and assemblies TLAS.  HiZ rest boxes are collected when the buckets are changed. Packaging of instance changes took 0,314 ms from the inside and 0,415 ms on the 24 passage of November, 0,349–0,351 ms on the party aisles 1. The reduction in bit scanning affects only a part of this zone, which involves generating and copying changed data, including a palette of posings. Calculation of the direction of the normal wind can be divided between objects, but it does not have a separate time. The old measurement gives about 0,63 ms for the entire site with a regular wind, morphs, hair and copy recording. [Publication of the bikes](../../../Jivat/common/graphics/drawbuckets.cpp#L318) · [Packaging of copies](../../../Jivat/common/graphics/instancestorage.cpp#L220) · [State wind](../../../Jivat/common/physics/worldwind.h), archive `/mnt/shared/gothic-ai/fir-cpu-split-20261124/analysis/`.
- **Animation.** [#1790](https://github.com/kaifaty/GothicAI/pull/1790) already includes skipping suitable long-range poses, [#1799](https://github.com/kaifaty/GothicAI/pull/1799) - removing bodies and a delayed posture in suitable sleepers and waiting people. On two passes of F, the pool positions were occupied by 1,023 ms, the remainder of `parallel_animation` after subtracting the pool on each frame is 0,454 ms over the combined median. The remainder includes faces, interframe contacts, animation of interactive objects and synchronization of bodies. A separate pre-frame Dogon occupied 0,118 ms. Cheap reduction on 0,5 ms with the same results was not found. [Animation Passage](../../../Jivat/common/world/worldobjects.cpp#L925)

** 25 decision of November.** We applied the 0,5 ms stop threshold: none of the measures tested justify such a gain in both types of data and code while maintaining commands and behavior. New A/B/B/A series and candidate equivalence test not launched. The goal of −1,0 ms in two pairs remains open.

### E. Internal permission - denied

Decline 720p → 600/540p scaled pixel passes ( `GBuffer`, `GI-Lighting`, post) but **user has banned it 2026-11-25**. TAAU already working 720p; there is no escape route for resolution - the gap is closed only by measures A–D.

## 5. Procedure and budget for runs

Measurements - on the [AGENTS.md](../../../AGENTS.md#tests) budget: the exact number of runs and minutes, one control per batch, the price of the batch - the total run after the merger. The test bench warms up the map before the first measurement. The pairs are compared on both sides of the mid-series.

| Party | What | Runs | Line limit |
|---|---|---:|---:|
| 1 | Bring to the product the measured A1 (average L4) + A2 (L4  m4) + B2 (long range fog).  C/A1/F/F/A1/C series, where C is control, F is full batch. Diagnosis of pairs and fog masks separately from timings | 6 + 1 | up to 6 min |
| 2 | Diagnosis of B1: nodes provably closed according to the final pyramid of the last frame | 1 | up to 2 min |
| 2b | If the diagnosis is ≥ 20 %: prototype B1, series A/B/B/A | 4 | up to 5 min |
| 3 | CPU (D) — A separate plan, outside of this note | — | — |

In the 1 batch, warming up lasts at least 50 s  C − A1 and C − F differences are checked in both pairs. The difference between A1 and F averages estimates the total contribution of A2 and B2. If the whole series, together with the diagnosis, does not fit into 6 minutes, it remains C/F/F/C. When calculating the frame time, the first 250 ms of each window are excluded.  SM frequency is written on windows. Diagnosis compares two atlases on one tick when turned on A1to check the exact match of the direct solar shadow and measure the change of the mask when the mist transitions from the m5–m6 on m4–m6.

The first two games total: ** 12 runs, ~13 minutes of queue**. Stop rule: if the 1 batch gives less 1 ms or the B1 diagnosis is less than 20 %, stop and show the numbers to the user, the third round of the selection does not start. View of each step (medium distance shadows, fog mask, normal long crowns) is taken by the user by video and pairs; the host looks up.

Expected result of the batch 1 + B1: −1,7…−3,2 ms from the inside (P50 11,4 → 8,2–9,7). Before 8 ms on the median remains CPU and trifles; P95 and low sunshine is the next job.

### Party result 1, 2026-11-25

Ryzen 3950X, RTX 3080, Vulkan IMMEDIATE, 1 024 supple B-option, TAAU 1280×720 → 2560×1440. Control C — `3af6f2c67`, full batch F — `ae2a453d1`. Script and set taken from the test bench `sun-fog-lod-depth`.  v3’s native database, the v8 catalog, is assembled from the same game archives.

The actual series — **C/F/F/C**. The warming up took 52 seconds in the scene and 75,48 seconds with the launch. After warming up, the calculation for C/A1/F/F/A1/C with diagnosis gave 408 seconds.  `fea223513cc3` application completed with **325,67 with** with diagnosis and archive transfer. There are no separate A1 timings in the series.

 C → F values combine two launches. Time in milliseconds. The first 250 ms of each window are excluded from the calculation.

| Scene | Frame P50 / P95 | FPS | Footage ≤8 ms | VSM-rendering P50 / P95 | GBuffer P50 / P95 | SM, MHz |
|---|---:|---:|---:|---:|---:|---:|
| Inside the forest | 12,450 / 15,426 → 11,901 / 15,203 | 76,12 → 79,63 | 0 → 0,17% | 3,204 / 3,400 → 2,543 / 2,713 | 2,899 / 3,192 → 2,884 / 3,157 | 1 880 → 1 841 |
| The hero's passage | 11,145 / 12,501 → 10,359 / 11,486 | 89,60 → 96,03 | 0 → 0% | 2,833 / 3,037 → 2,104 / 2,292 | 2,878 / 3,275 → 2,850 / 3,233 | 1 836 → 1 834 |
| Under the spruce in the low sun | 15,846 / 17,526 → 13,719 / 15,184 | 63,21 → 72,59 | 0 → 0% | 7,181 / 8,007 → 5,036 / 5,598 | 2,908 / 3,090 → 2,906 / 2,952 | 1 879 → 1 873 |

Inside the Forest, P50 declined by 0,501 and 0,625 ms in two pairs, combined gain — **0,549 ms**. P95 changed to +0,035 and −0,554 ms.  SM frequency in both comparisons was lower on 2,06%  F. On the pass, the win of P50 was 0,794 and 0,775 ms, under spruce - 1,997 and 2,213 ms. The target P50 is 8 ms. The stop rule in 1 ms from the inside worked. Acceptance of the species in this application reached the diagnostic masks under the spruce.

**Two atlases on one tick.** For isolated A2 in six pairs exactly matched 4 821 915 tested direct Sunshade and 1 407 745 pairs on protected records. Maximum change in fog mask – **5,548%** texels in the forest, up to 14 from 32 steps. At this tick, the solar pairs decreased from 216 755 to 202 387, input triangles with 11,210 to 10,468 million. In a separate pair of A1 under spruce with A2 enabled solar pairs reduced from 471 730 to 329 869, triangles with 23,854 to 16,945 million.

The `/mnt/shared/gothic-ai/tree-8ms-batch1/result-20261125T135755Z/` archive contains `timing.md`, `summary.json` and source profiles. The breakdown by mipa, class and mask lie in `diagnostic/summary.json` and `diagnostic/under-low-*-direct-sun.png`.

### Coupled footage B2, 2026-11-25

| Application Ryzen | Time with archiving | Result |
|---|---:|---|
| `46003d59128f` | 63,67 with | Both launches ended before the first frame. Deterministic landscape expectation in 6,5 with expired when 253 site remained. |
| `8eb0c63ef030` | 103,30 s | Repeat covered the threshold of compact cut 200 px. Two pairs on 210 and 190 px with the same A/B, 1101 and 2234 ms. |

In the repeat after installing the camera, 500 ms of fixed-step game time passed. The waiting limits for the landscape were 25 and 15 s Filmed in daylight, TAAU 1280×720 → 2560×1440. Heights are indicated for the internal frame. Control A1+A2 — `e392cd2aa`, variant with B2 — `ae2a453d1`. In both angles, next to the compact cut, the usual GLB. The geometry counters matched each pair and showed the transition of ordinary spruce from L1 to L2 at distance.

First-run logs — `/mnt/shared/gothic-ai/tree-8ms-batch1/visual-20261125T142945Z-b2/normals/`. Footage, camera states and repeat tics — `/mnt/shared/gothic-ai/tree-8ms-batch1/visual-20261125T143403Z-b2/normals/`.  `without-b2` and `with-b2` folders, `03-above-200.png` files, and `04-below-200.png`.

## 6. Limitations and open questions

- **Mac not measured.** There are no sideshaders on Metal: compact slice feed does not work there, the price is different. All numbers — RTX 3080.
- **Pilot turned off by default.** Numbers above - with the pilot on. Turning on gives the user-accepted smooth transitions, but without weeding out the hidden needles, +2,9 ms `GBuffer` is from the inside against the circuit turned off (21 measurement November). After B1 and the party of shadows, one comparative run of "off against on with all measures" is needed to decide on silence.
- **8 ms full-frame**, including simulation, command recording and display; the goal for GPU would be easier. Metric of recent experiments - the proportion of intervals in the budget 8 ms (now 0 %).
- **Low sun is the worst kind** (14,2)MS: long shadows inflate m4–m6 pairs, GI sun rays go to 500 m. The 1 party helps there as well (L4 fog m4–m6: atlas 6,25 → 5,70,  P50 14,93 → 14,52), but there is no specific target for this type of image.
- Number of single runs marked in sources; standard of action – reproducibility in both A/B/B/A pairs after heating up.

User decisions (2026-11-25):
1. Target 8 ms — **median (P50)**. P95 low Sun: The Next Job After Reaching the Median.
2. Changes in the silhouette of the shadow at medium distance (A1) and fog masks to ~6 % texel (A2 m4) **acceptable**; receptions are still on clip and couples.
3. Reduced internal resolution (E) **forbidden**.

## Diagnosis B1: hidden needles by the depth of the past frame

 `hiz.hiZ` staff built from early screens before drawing crowns. For diagnosis, `JIVAT_BOUGH_HIZ_DIAG_EVERY=16` retains a separate `R32F` max pyramid after complete `GBuffer` and a camera matrix with a jitter of this frame. With TAAU 1280×720, the base of the 128×64 pyramid, one of its texel covers up to 16×16 pixels depth. After the break of history, a new reference frame is needed.

Shader repeats staff cut selection. For compact crown nodes, it projects boxes of instances with a full margin of vertices in the wind according to the rule PR #1710. For each box, all crossed texels are checked with a one-pixel inlet. A node is considered closed only if its nearest depth is strictly greater than the maximum along this trail, taking into account the error of projection and step D16. background and indefinite projection keep the knot. Boxes entirely behind the current frame cut-off plane are counted separately. The denominator includes all served needles, including crowns that went whole GLB. On the diagnostic frame, he checks with the staff `tree_bough_triangles` after fence.

First launch on Ryzen (`gq quiet` `38347eefea3c`) he opened the world and put TAAU 1280×720 → 2560×1440, but completed before the first diagnostic shot with `Invalid texture`. When transferring the source, the old file dates were preserved. In one binary `buildHiZ` addressed `hiz.hiZ` shiftingly `0x51c8`eh `drawTreeHistory` by `0x52a0`. Clean build in a separate directory eliminates mixing of object files. The original application log and checksums are in `/mnt/shared/gothic-ai/tree-8ms-b1-diag/output/`.

In pure assembly, `buildHiZ` and `drawTreeHistory` address the same bias `0x52a0`. All 643 standard SPIR-V module bitwise coincided with the assembly of the original `main`, the diagnostic module passed `spirv-val`.

### Result

The permitted `aa98dcf77ba9` repeat was passed on Ryzen with RTX 3080 and Vulkan. The test bench took `811bed3cf` with a B1, 1 024 ate with a hierarchy from `sun-fog-lod-depth`, TAAU 1280×720 → 2560×1440, `JIVAT_TREE_BOUGH_LOD=1`, wind and clocks. Each 16-appropriate frame was shot after warming up. In all 38 frames, the denominator coincided with the staff counter.

| Scene | Footage | Filed triangles off-screen | Closed off-screen knots | Closed triangles per frame, average and range | Share of total supply, average and range |
|---|---:|---:|---:|---:|---:|
| Inside the forest | 14 | 4 443 207 | 361 946 | 1 754 940 (1 745 951–1 765 098) | **39,50 %** (39,34–39,80 %) |
| The hero's passage | 24 | 3 583 410 | 239 019 | 1 159 127 (1 064 974–1 270 039) | **32,35 %** (30,05–36,88 %) |

Outside the frame, the average 194 043 (192 309–195 755) and 989 011 triangles. On the hero pass, the average 167 087 nodes (93 222–194 041) and 838 942 triangle. They are excluded from the numerator of the portion closed.

 `fir-view1-pixels-20261122T184646Z` archived image yields 82,77 % of the fed needles in 364 trees without winning pixels. In B1, the unit of verification is the box of the compact slice node, and each crossed pyramid texel takes into account the furthest depth. Within the forest, the provable share per 43,27 pp is below the archival share. Even at least in each series above 20 %, so the threshold for a two-phase prototype is passed. It will require a fresh depth test.

On the frame `attempt=633` inside the forest matched 48 009 471 word in bitwise command buffers and feed records and all 921 600 depth values `GBuffer`. Both readings were performed after fence. Raw `samples.json` results, `summary.json` summary, script and logs are saved in `/mnt/shared/gothic-ai/tree-8ms-b1-diag/output-clean/`.

Checks passed: `scripts/check.py plan/run` (12), frame profile contract, `gothic-material-texture-test`, GPU WCB verification for depth and visibility `tree_bough_cut` (38 293) and island (900 frames 4 of the chanka border, 0 of prohibited appeals).  `gothic-mesh-gltf-test` 's full purpose on `main` references remote API. The cut-off contract was launched from a separate copy with the same checks. GPU- WCB tests were run on their synthetic scenes because the available full base was in a different format.

## Current limiter (2026-11-26)

Archives without new runs: what the frame rests on now and why CPU is not the only answer.

| Control, from the inside | GPU P50 | Active CPU P50 | Who limits |
|---|---:|---:|---|
| Crown-fix A1 (stage 3) | 14,975 | 7,749 | **GPU** |
|  1 party, raw replays | 11,248 | 11,726 | **CPU  61–65 % of staff** |
| Heated 24 control November | 11,683 | 9,003 | GPU |

**GPU stand-up (crown-fix A1):** `GBuffer` 6,175 ms – raster and alpha redrawing of 13,117 million card triangles of needles (`tree_bough_triangles`); `VSM-rendering` 2,882 ms – Everyday re-drawing of pages;  GI 2,279 ms (`GI-Trace` 0,249 + `GI-Lighting` 1,614 with convolution ~0,44); `Bough-cut` 0,906 ms - bypass. These are articles that closed the program models: foliage representation (gate F / step 3), VSM cache (gate C), GI (canopy gate K).

**CPU:** steady-state 7,3–9,0 ms (tick 3,482–3,758 simplified NPC 1,349–1,66animation ~1,3, `encode_main` 2,282–2,670) does not limit the frame on the accepted test bench by itself. Median CPU 11,726 ms on the batch of 1 runs from **distribution of resources, TLAS and bindless-rebuild** on streaming footage 11,925 ms on 531 frame with publications vs 7,289 ms on 65 without them. Package updates of the bagets (part 1) removed part, the remainder - the publication price when changing the composition / residency, and not the tick of the world.

**Conclusion:** on the accepted form, the frame is limited to GPU (needles in `GBuffer`, pages VSM, GI);  1 control median is further raised by CPU spike. Both limiters are tested by the program models: removing each individually does not give 8 ms, joint - the ~10,4–12,1 ms. Therefore, the result is accepted as a limit, not as a defect.
