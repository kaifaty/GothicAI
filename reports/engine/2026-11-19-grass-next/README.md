# Grass: What else can you squeeze. Study

2026-11-19. A user question after [grass-plane](../../../docs/grass-plan.md) closes: are there other ways, algorithms or approaches that can reduce the cost of a meadow, for example, at 0,7 ms. This is the second round of research; first — [`2026-11-17-grass-cost/research.md`](../2026-11-17-grass-cost/research.md). Here is only what was not in the first, and what became visible after the measurement of the plan.

Raw notes in English, with sources and the degree of trust of each number, lie in the [`research/`](research/): [throughput on small primitives](research/tiny_primitive_throughput.md), [videocard](research/gpu_driven_culling.md), [midgrass](research/far_mid_representation.md), [earth](research/ground_and_deferred_cost.md), [code-breaking](research/engine_audit_2.md).

## Summary

- **0,7 I can't do it.** Meadow costs 0,78–1,28 ms. Measures without changing the species can be counted on 0,15–0,4 ms, and none of these estimates have yet been measured.
- **The final reception we missed is not.** All games with public details do what we do: grass grass grasses are smaller and wider with distance, further the texture of the earth. No new long-range views of grass for 2023–2026 years appeared; the industry has gone into cut-off on a video card.
- **The grass passage rests on the number of tops, and we are already close to the ceiling of the chip to the top:** about 6 billion peaks per second without rasterization against 6–11 billion in a large smack on the same chip family. So the main lever is to serve fewer tops, not to serve them differently.
- **Three candidates without changing their appearance:**
  1. blades of grass in packs in one instance - up to 0,15 ms, if small specimens really interfere with; the sources diverge, checked by one run;
  2. land of meadow - up to 0,1–0,2 ms on the views where it is a lot: first, the breakdown of the price by parts, then baking the rule of coverage in texture on a piece of the world;
  3. ambient light on the pixels of the grass - up to 0,05–0,09 ms: blades of grass break the fast path of sampling probes.
- **Cut off on the video card - after packs.** It removes blades of grass that do not reach the screen (25–43 % of the submitted), and blades of grass behind the crest. The work is large, and there is no index indirect rendering in the engine. On open fields, assessment - 0,05–0,15 ms.
- **The mask of the sunbeam pays off.** The conclusion of the presenter from 2026-11-19 "mask works at zero" was a mistake in the score: without a mask, its costs do not disappear, but move to the line `SSAO-depth`. With this in mind, the mask saves 0,03–0,06 ms on four out of five views and costs nothing on the fifth.

**Samples 2026-11-20.** Of the three candidates, the measurement was confirmed by one: four blades of grass in a copy give 0,08–0,14 ms. The probe cell and the ground beneath the layers return almost nothing; in the ground, only the search for the border of the meadow is noticeable, 0,11–0,16 ms on three types. [Outcome](#three-samples).

## What is the price now

Four runs of the total step measurement 5 (`main` on `2ff325db3`, Ryzen, RTX 3080, 2560×1440, trace, `working-34`), mean of two pairs of "meadows - without"grass, MS:

| Passage | Type 1 | Type 2 | Type 3 | Type 4 | Type 5 |
|---|---:|---:|---:|---:|---:|
| `Grass` | 0,56 | 0,56 | 0,49 | 0,42 | 0,38 |
| `GBuffer`, grassland | 0,04 | 0,01 | 0,35 | 0,31 | 0,39 |
| `DirectSunLight-VSM`, grass-light | 0,12 | 0,14 | 0,04 | 0,11 | 0,13 |
| `GrassContactMask` | 0,02 | 0,02 | 0,03 | 0,05 | 0,10 |
| `AmbientLight` | 0,07 | 0,08 | 0,06 | 0,08 | 0,09 |
| `GI-Alloc` and `GI-Lighting` | 0,02 | 0,04 | 0,01 | 0,03 | 0,06 |
| **The whole meadow** | **0,78** | **0,84** | **0,98** | **1,05** | **1,28** |

**Mask line overstated.** Passage timers are placed at the end of the pipeline, and transitions of the `GBuffer` buffer states are performed at the first computational pass after it. With a mask, it's her, without a mask - `SSAO-depth`: maskless `SSAO-depth` grew 0,018 up to 0,065 and 0,094 ms look-out 4 and 5. The sum of `GBuffer` + `Grass` + mask + `SSAO-depth` + beam with a mask is less than without it on 0,06, 0,05, 0,03 and 0,06 ms on 1–4 and more on 0,01 ms as 5. Run without a mask one.

** `Grass` progress on two experiments of the plan:**

- Grass blades cut further than 24 m on large fields: −298 thousand single-triangle blade blade blades, −894 thousand vertices, `Grass` −0,23 ms. This is 0,77 ns on the far blade of grass.
-  B links instead of the former ones with the same number of grasses −397…472 thousand vertices, `Grass` −0,034…0,057 ms. It's 0,09–0,12 ns on top.
- Of them: about 0,3 NS distant blade of grass - its three tops, the rest of 0,45 NS - everything that goes behind the number of blades of grass: the cost of the instance, rasterization and pixels of the blade of grass itself. These experiences cannot be shared.
- With blades of grass taken behind the screen (`grass parts 32768`, measured from 2026-11-17), the top stage went at a speed of 0,17 ns to the top - about 6 billion peaks per second.

## What did they find

### 1. Small copies

We have one copy - one blade of grass from 3–9 vertices. Sources say it is ineffective, but there are no fresh measurements.

- Measurement of the Outerra (2016, video cards up to GTX 1080, the grass of 7 vertices and 5 triangles  1 to 65 536 blades in instance:)best mode - index list of triangles;  NVIDIA instance should hold more 80 triangles, new AMD - more than a thousand;  1–20 thousand triangles per instance. Numbers on charts only. Verified from the source.
- Frostbite (GDC 2016, report transcript, verified:)small renderings chase "almost empty top waves"; best Cluster Size: 256 Triangles.
- NVIDIA packs the tops in batches up to 96 indices and no more than 32 of different tops (Kerbl 2018, confirmed on RTX 3090 by third-party measurement). Whether adjacent copies of one drawing are packed in one batch - sources diverge, there is no manufacturer's document.
-  Unity ’s advice "Do not make instances of the mesh less than 256 vertices" is given on the forum; in the current version of the manual, this phrase is not.
- Con: Large interference on the same chip family (Kitware, RTX A5000, OpenGL, ) 2 million triangles and 1 million total vertices per 0,18 ms, i.e. 6–11 billion vertex shader calls per second. Our 6 billion without rasterization is 1–1,8 times lower, not several times lower.

**Conclusion.** The winning ceiling from another feed of the same tops is 0–40 % of the top part, that is, up to 0,15 ms. Check cheap: index buffer for many blades of grass, number of blades of grass from `gl_VertexIndex`, pack size switched by the team of the test bench.

### 2. Cut-off on the video card

- Ghost  Tsushima, Ghost of Yōtei and Horizon cut grass with a computational passage and draw from records that the graphics card writes. Yōtei added a cut-off to this chain: one species is more than a million items at the entrance, about 60 thousand at the exit (blog Sony). Numbers "up to | after" for grass no one publishes.
- Frostbite: remove cut triangles to the pipeline - 15–30 % of the time of drawing (Fury X: 0,79 → 0,53 ms). This is the closest published analogue.
- To discard already served cheap will not work: AMD directly advises NaN in a position like ours, and cut-off distances and geometric shader calls expensive. It's cheaper than serving.
- Standard against barriers - testing the pyramid of depths. We have a pyramid of the current frame is built to the grass and the landscape in it is, so the second phase and "pop-up" will not be.
- Estimation of the price of the pass itself by memory bandwidth - 0,03–0,1 ms; no measurements.

### 3. Mesh-shaders

- NVIDIA recommends them for vegetation and small meddling, but no one has numbers for grass. The example of AMD with grass cuts only by distance and time does not give.
- Best numbers between manufacturers (Granite, RTX 3070, common mixes): index renders of 5,5 ms → indirect with cut-off of 3,9 clusters → with triangular cut-off 3,3.  task in amplification - 10 times slower.
- We have mesh shaders on RTX 3080 and off Mac, so the grass path would have to be kept in two versions.

**Conclusion.** Not now. Return only if after other measures the price remains in the supply of visible long-distance grasses.

### 4. Medium and far grass

- No game released describes replacing grass blades on 24–64 m with "bundles" of general geometry. Ghost of Tsushima puts texture on long-distance tiles, Yōtei bakes distant geometry into textures. Cutout cards are a step backwards: Unreal 5.7 has gone from them to geometry and voxels in the distance.
- Density by coating, not distance, is only in the study (Pixar, 2007). The conclusion from it for us: the view from the height of the eyes passes through the layer of grass the longer the further, so under our rule, the coating grows with distance. If you keep it constant, then 24 I'm gonna have enough density 1/d² - on 23–31 % grass less. This is the researcher's calculation, the view changes, without correction of contrast, the field will become smoother.
- Alternating half blades of grass on frames in the expectation of smoothing, drawing grass with a reduced frequency, imposter tiles: no one releases, in a delayed render with the wind waiting for flickering.
- Lines and points instead of distant triangles: no speed data, no wide lines in the distance Metal.

**Conclusion.** There are no measures without changing the species here. Given the task of "good view near and far", thinning in the distance is not offered.

### 5. Earth

- Battlefield 3 (GDC 2012 slides, primary source:)layers right in the pixel shader - 10–20 ms on PS3, finished baked texture - 2,5–3 ms. Cash - tiles 256² and clip-map; closer 50–100 m fine details finish full shader.
- Unity: at a given distance, the earth is drawn with one pre-concluded texture – the smallest cache without a system of virtual textures. Measurement of the shader options of the earth: the choice of one layer per pixel - 0,40 from the price of conventional mixing; procedural noise - 2,6–3,6 from it.
- Call  Duty (SIGGRAPH 2023): "One material on top" instead of masks on top; virtual texture cache loses quality on compression and lags behind when sharp turns.

**We have.** Meadow Pixel counts 20–30 hashes and 3–5 samples. The coverage rule, the boundary table and the noise of the spots work to the horizon, and with 24 m, far-range view is added. The texture is always read, even when the layers cover it completely. The CPU has a double coverage rule (`grasscover.h`, `grasspatch.h`), and textures on a piece of the world can be connected in the same way as layer maps. There are no virtual textures in the engine.

### 6. Light

- **Ambient light.** No passage is branched on the basis of grass. `AmbientLight` it is more expensive because the cells of the probes in the camera are 25 cm, and the blades of grass carry neighboring pixels to different cells: a fast path where a group of pixels reads eight probes once works only with a common cell. There are more live grass probes at 0–8 %, so `GI-Lighting` is barely growing; price-- `AmbientLight`.
- **Sunbeam.** The mask pays off. It can be made more accurately without losing severity: a blade of grass further than 9,4 m from the camera can not be hit, as well as the distant land of a meadow, which with 24 m carries the same sign. There are no ready-made numbers of the price of classifiers (FidelityFX, Bend) in the sources.

## Engine capabilities

Po Po Po [code-breaking](research/engine_audit_2.md):

- Indirect rendering with arguments from the computational passage is, but only non-index and one per call. There are no index indirect, multi-drawing and account buffers on Vulkan or on the Internet Metal. Without indices, a blade of grass of four links costs a 21 call to the top shader instead of 9, so a small addition to the top shader is needed to compress the list Tempest.
- The sample is: the visibility pass of clusters writes the count of instances through `atomicAdd`, the top shader reads the list by `gl_InstanceIndex`.
- The Pyramid of the Deep 64×32 tex 1440p (texel 64 pixel,)closer 2 m stores zero; the second, 128 wide, holds the trees of the previous frame. The computational passage is placed after its assembly, but only before the beginning of the passage `GBuffer`: `GrassField::draw` will have to be divided into preparation and drawing.
- The height limits are stored per 8 m cell, not per 2 m square. The grasses of each cell lie in their buffer.
- At the top are six readings of the buffer and two texture samples, the same for all the tops of the blade of grass. Measuring the plan showed that this work is worth nothing.

## Measures

Estimates are calculations, not measurements. " Species are five kinds `perf-meadow.bench`.

| № | Mera | Type | Assessment, MS | Confidence | Work | Verification |
|---|---|---|---|---|---|---|
| 1 | Grass in packs in one copy | doesn't change | 0–0,15, species | low: sources diverge | small | one `perf-grass` run with three pack sizes |
| 2 | Ambient light: a common cell of probes for pixels of grass | it almost does not change: the light on the tips of grass | 0,05–0,09, species | medium: the cause is visible in the code | small | one-run and a couple of frames |
| 3 | Earth: Do not read the painted texture under the layers; texture-coating rule | the first does not change, the second - on the boundaries of spots in the distance | 0,1–0,2, species 3–5 | middle-class; first-breakdown | middle-class | one run of breakdown, then a couple of frames |
| 4 | Limits in height per square 2 m | doesn't change | up to 0,02 | middle-class | small | misfiled |
| 5 | Cutting off blades on a video card with a compressed list | doesn't change | 0,05–0,15 in open fields, more behind the crest | middle-class | large: additive in Tempest, `draw` separation, common blade of grass buffer | the cut-off, then the run-off |
| 6 | Beam mask is stricter: no grasses beyond 9,4 m | doesn't change | up to 0,03 | low-key | small | full-beam comparison |
| 7 | The density of the coating is further than 24 m | changer | 0,05–0,08 | low-key | small | clip; offered |

 1–4 measures together – about 0,15–0,4 ms depending on the species. The 5 after the 1 measure is less than before: if the cost of the instance goes away, the extra blade of grass will only cost its three tops.

## What's gone

| Approach | Why |
|---|---|
| Mesh-shader | two paths of code, no numbers for grass, task stage on NVIDIA slow |
| Bundles and cards away | no one lets out; card-cutting more expensive than geometry |
| Alternating blades of grass by frames, reduced frequency of painting | wind-shimmer; the passage rests on the tops, not on the paint |
| Lines and points instead of distant triangles | there is no speed data, no broad lines in Metal |
| Another way to throw away the grass served | NaN better; cheaply |
| Full cache of land with virtual texture | all the land of the meadow is worth 0,3–0,4 ms; win-win |
| The bulk layer far away | [note-off](../2026-11-18-grass-volume/README.md) |

## Proposed arrangements

Three samples, each one task and one run on Ryzen, about 10 minutes queue for the run:

1. Packages: pack size by test bench command, `perf-grass` on four types at three sizes.
2. Ambient light: Common cell switch for grass pixels, `perf-meadow` and a pair of frames.
3. Earth: bits broken down by parts, like a gauge, `perf-meadow` on views 3–5.

 1 and 3 are also available on large live game fields (`perf-grass-fields.bench`). They decide what to build and whether a measure is needed 5.

## What we don't know

-  RTX 3080 packs adjacent small specimens into one top batch. The answer will be given by 1 or counters Nsight.
- How to divide 0,45 s "per blade of grass" between the cost of the copy and its rasterization.
- How many grass grasses on large fields are covered with relief: on the pilot almost further 24 m, on the fields - little.
- The price of any measure Metal.
- Not read in the original source: slides Ghost of Tsushima, Far Cry 4 and 5, Nanite, Horizon Forbidden West. They are too big to read or closed.

## Three samples

Samples taken by 2026-11-19…20 Codex tasks, one series in appearance; differences are calculated within a single run. Tables - in the sample sections below.

| Testing | Evaluation before the test, MS | Freeze, ms | Solution |
|---|---|---|---|
| 1. Grass in packs in a copy | 0–0,15 | four blades of grass in the `Grass` instance are cheaper on 0,08–0,14 on all eight species;  16 and 64 win less than 0,01–0,04 | measure works; code #1635 (`JIVAT_GRASS_PACK`). With 2026-11-20, the 4 pack is enabled by default: frames on Metal matched within noise, fencing is performed ([plan-book](../../../docs/grass-plan.md#log)) |
| 2. Probe cage larger for grass | 0,05–0,09 | 0,02–0,03  1 and 2, zero on 3 and 4;  5 type number - a surge in the retracing of probes in the sample "as now", not a gain | measure removed, no code inserted (PR #1636 closed,)no footage filmed |
| 3. grassland piece by piece | 0,1–0,2 ground-view | whole-layers 0,06–0,10; reading the painted texture under the layers - zero; visible part one: search and drawing of the meadow boundary, 0,11–0,16 on three views of five | skipping the drawn texture and baking the coverage rule removed: nothing to win. Candidate "'cheaper border search'" shot by [parsing](#discussion-of-the-meadow-boundary): this is the price of a curbside lane; the bits of the breakdown remain the tool |

What does that mean:

- There are costs of the RTX 3080 instance, and a pack of four blades of grass removes most of them. More than four does not help: the tail of incomplete packs grows from 0,3–0,4 % to 7–10 % of grass grasses served.
- The price of ambient light on the grass does not return by changing the cell. The calculation of "fast track break grass" measurement was not confirmed.
- Negative numbers of parts of the earth in the form of 3 and the field 1 - the spread of the `Grass` string within the view (0,05 ms), not the price.
- With packs, the score of the 5 measure (cut off on a video card) decreases: an extra blade of grass is now cheaper.

The result of the second round: about 0,1 ms from packs on all types. The meadow boundary after [parsing](#discussion-of-the-meadow-boundary) adds nothing. Together with the 2 sample, this is less than the estimated 0,15–0,4 ms.

## Discussion of the meadow boundary

Analysis of 2026-11-20 by code and one run on Mac (`working-34`, meadow track, type 5 from the `perf-meadow`). There were no time measurements.

**Searching for it is cheap.** In the 1162 boundary table, the segment is a total length of 5,3 km, an average of 4,6 m per segment: one per open edge of the grid.  65 536 cells over 4 m occupied 2737. In the occupied cell, the average 2,9 segment, the largest number 13;  2300 cells have no more than four. The 63 limit is not reached anywhere. A pixel reads one word of a table and goes through about three five-word segments. Outside the occupied cells, he leaves after reading the table.

**The Beat doesn't shoot a search, it's a drawing.** With a `67108864` bit, the road pixel with `verge` exits `grassLayers` immediately. Without it, almost every pixel of a track about 3 m wide lies closer to 1,8 m to the boundary and goes further: three `grassCoverBorder` noises, `grassCoverBare` spots, two end-of-band noises and reading the ORM of the ground. On the 4, 5 and 4 fields, the road occupies most of the bottom of the frame, there is a bit and gives 0,11–0,16 ms. There are no 1 roads on the field with `verge` and the difference is zero. This is the same price "as the `noroad`"road in [total](../2026-11-17-grass-cost/README.md): 0,15 ms in the form of 5, and no part of it gave 0,05 ms.

**What can be done without changing the view.** On the side of the `grassCoverBare` spot and the level is needed only where the turf languages have reached (`border > 0`); they can be considered further down the line. Estimation - 0,02–0,05 ms on views with the road, at the noise level of 0,03 ms. Smaller and denser packed segments will not give anything: the cycle is already short.

**Conclusion.** Candidate "cheaper search for the border" removed: the search is not worth a noticeable time, and 0,11–0,16 ms is the price of the curb strip, which without changing the view can not be removed.

##  1 sample: packs

Ryzen, RTX 3080, Vulkan traced, 2560×1440. Each view has one series B = 1, 4, 16, 64. After changing B — 2 with waiting, `grass stats` with last frame and 8 with measurement. Time is average, sum of `GBuffer` + `Grass` + `GrassContactMask` + `SSAO-depth`. A separate pass timer can capture the wait of the previous one.

`Травинки`  `Треугольники`: The number of present records and their triangles before being dropped by the shader. `С хвостом` = B × number. Each segment rounds the number of instances up, the excess positions are discarded by the top shader.

### Lug, `working-34`

In order are a dense meadow, `stone`, `far` and a gaming camera on a track. Source data in `.bench/perf-20261119T200315Z-64552/report.json`, score in `grass-pack/repeat-1/events.jsonl` near.

| Type | B | `Grass`, ms | Sum of four passes, MS | `gpu`, ms | Copies | Grass | Tailed | Triangles |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 0,620 | 1,019 | 4,896 | 358676 | 358676 | 358676 | 1088022 |
| 1 | 4 | 0,538 | 0,938 | 4,814 | 89961 | 358676 | 359844 | 1088022 |
| 1 | 16 | 0,552 | 0,955 | 4,860 | 22792 | 358676 | 364672 | 1088022 |
| 1 | 64 | 0,563 | 0,966 | 4,876 | 6013 | 358676 | 384832 | 1088022 |
| 2 | 1 | 0,585 | 1,079 | 5,465 | 347567 | 347567 | 347567 | 1068011 |
| 2 | 4 | 0,498 | 0,997 | 5,428 | 87152 | 347567 | 348608 | 1068011 |
| 2 | 16 | 0,515 | 1,022 | 5,504 | 22057 | 347567 | 352912 | 1068011 |
| 2 | 64 | 0,537 | 1,047 | 5,552 | 5802 | 347567 | 371328 | 1068011 |
| 3 | 1 | 0,462 | 1,343 | 5,811 | 447992 | 447992 | 447992 | 1354772 |
| 3 | 4 | 0,325 | 1,206 | 5,677 | 112271 | 447702 | 449084 | 1354482 |
| 3 | 16 | 0,332 | 1,211 | 5,679 | 28432 | 447702 | 454912 | 1354482 |
| 3 | 64 | 0,347 | 1,230 | 5,711 | 7489 | 447992 | 479296 | 1354772 |
| 4 | 1 | 0,570 | 1,366 | 6,295 | 361679 | 361679 | 361679 | 1040505 |
| 4 | 4 | 0,490 | 1,286 | 6,223 | 90730 | 361679 | 362920 | 1040505 |
| 4 | 16 | 0,508 | 1,306 | 6,271 | 22994 | 361679 | 367904 | 1040505 |
| 4 | 64 | 0,518 | 1,314 | 6,270 | 6061 | 361679 | 387904 | 1040505 |

### Big fields, `grass-stress-working-34`

Sekoba field, meadow from tavern to Onar, pasture of Lobart and arable land Onar. Source data in `.bench/perf-20261119T201959Z-14848/report.json`, score in `grass-fields-pack/repeat-1/events.jsonl` near. Binary reused after checking the source print.

| Type | B | `Grass`, ms | Sum of four passes, MS | `gpu`, ms | Copies | Grass | Tailed | Triangles |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 0,640 | 1,234 | 5,270 | 488539 | 488539 | 488539 | 1213955 |
| 1 | 4 | 0,502 | 1,099 | 5,140 | 122570 | 488539 | 490280 | 1213955 |
| 1 | 16 | 0,522 | 1,121 | 5,192 | 31083 | 488539 | 497328 | 1213955 |
| 1 | 64 | 0,538 | 1,141 | 5,236 | 8232 | 488539 | 526848 | 1213955 |
| 2 | 1 | 0,490 | 1,384 | 6,009 | 423459 | 423459 | 423459 | 1061831 |
| 2 | 4 | 0,369 | 1,269 | 5,925 | 106316 | 423764 | 425264 | 1062136 |
| 2 | 16 | 0,384 | 1,284 | 5,945 | 26964 | 423764 | 431424 | 1062136 |
| 2 | 64 | 0,403 | 1,302 | 5,968 | 7125 | 423459 | 456000 | 1061831 |
| 3 | 1 | 0,559 | 1,358 | 5,968 | 421096 | 421096 | 421096 | 1223616 |
| 3 | 4 | 0,450 | 1,249 | 5,853 | 105682 | 421096 | 422728 | 1223616 |
| 3 | 16 | 0,461 | 1,259 | 5,865 | 26848 | 421096 | 429568 | 1223616 |
| 3 | 64 | 0,481 | 1,281 | 5,905 | 7160 | 421096 | 458240 | 1223616 |
| 4 | 1 | 0,505 | 1,405 | 6,037 | 441557 | 441557 | 441557 | 1006233 |
| 4 | 4 | 0,386 | 1,288 | 5,928 | 110856 | 441557 | 443424 | 1006233 |
| 4 | 16 | 0,398 | 1,299 | 5,935 | 28199 | 441557 | 451184 | 1006233 |
| 4 | 64 | 0,412 | 1,313 | 5,948 | 7556 | 441557 | 483584 | 1006233 |

At B = 4, the 3,983–3,988 of the present blade of grass is per instance  B = 16 — 15,659–15,758, with B = 64 — 58,438–59,905. The tail adds 0,300–0,423 %, 1,538–2,180 % and 6,836–9,518 % to the number of actual grass blades, respectively.  B = 1 has as many instances as grass blades on all eight species.

In six species, the count of real blades of grass and triangles coincided for all B. On `far` with B = 4 and 16 score is lower  B = 1 and 64,  290 blades (0,065 %) and the same number of single-triangle stripes. On the 2 field at the same B it is higher on the 305 grass grass (0,072 %) and the same number of bands. `grass stats` shoot off cadres. When TAA is enabled, the visibility plane is considered with frame-by-frame jitter. Selection of grasses goes before packaging.

### Still footage

One run of Ryzen with `cloth wind calm` and `working-34`. Each of the four `grass-frames.bench` types is shot B = 1, 16, 1, 16.  `.bench/grass-packs-frames.bench`, 16 PNG in `.bench/grass-packs-frames-20261119-232943/`, names `<вид>-b1a.png`, `<вид>-b16a.png`, `<вид>-b1b.png`, `<вид>-b16b.png`.

`png_diff.py` considers the average absolute difference over RGB channels on the scale 0–255. In the local copy for this table, the pixel fraction threshold is changed to strictly more than 8 in at least one channel. For each species, all six pairs are counted.

| Type | Footage B | Average difference from 255 | Pixels with a difference >8, % |
|---|---|---:|---:|
| `meadow-1` | 1a / 16a | 1,5038 | 4,8302 |
| `meadow-1` | 1a / 1b | 1,6877 | 5,6933 |
| `meadow-1` | 1a / 16b | 1,9763 | 6,7626 |
| `meadow-1` | 16a / 1b | 1,3263 | 3,9415 |
| `meadow-1` | 16a / 16b | 1,6195 | 5,1434 |
| `meadow-1` | 1b / 16b | 1,3177 | 4,1740 |
| `far` | 1a / 16a | 1,2147 | 2,6065 |
| `far` | 1a / 1b | 1,0636 | 2,1833 |
| `far` | 1a / 16b | 1,2020 | 2,6069 |
| `far` | 16a / 1b | 0,9037 | 1,7953 |
| `far` | 16a / 16b | 0,9350 | 1,9233 |
| `far` | 1b / 16b | 0,9195 | 1,7866 |
| `game-verge-across` | 1a / 16a | 1,2392 | 4,7349 |
| `game-verge-across` | 1a / 1b | 1,6994 | 6,8381 |
| `game-verge-across` | 1a / 16b | 1,9435 | 7,8062 |
| `game-verge-across` | 16a / 1b | 1,2808 | 4,8567 |
| `game-verge-across` | 16a / 16b | 1,7222 | 7,0450 |
| `game-verge-across` | 1b / 16b | 1,2187 | 4,6538 |
| `stone` | 1a / 16a | 1,3356 | 4,8148 |
| `stone` | 1a / 1b | 1,3831 | 5,1368 |
| `stone` | 1a / 16b | 1,4567 | 5,6370 |
| `stone` | 16a / 1b | 1,3210 | 4,5163 |
| `stone` | 16a / 16b | 1,3757 | 5,2226 |
| `stone` | 1b / 16b | 1,1294 | 3,7194 |

All four species have a mixed pair, which both metrics are lower than both pairs with the same pair B.

## Step 6.1: Indirect rendering

Two `grass-links.bench` runs on one assembly (Ryzen, RTX 3080, Vulkan, offscreen, 2560×1440, `working-34`, pack 4). Footage and `events.jsonl` on storage in `/mnt/shared/gothic-ai/grass-cull-1-indirect/direct/` without flag and `/mnt/shared/gothic-ai/grass-cull-1-indirect/indirect/` with `JIVAT_GRASS_INDIRECT=1`.

The average difference is calculated on RGB channels from 255, the share is on pixels, where the difference in at least one channel is strictly greater 8. In the noise columns are both pairs with the same pack of [sample 1](#still-footage), average difference / percentage share.

| Frame | The middle of 255 | pixels >8, % | Noise, B = 1 | Noise, B = 16 | Drawings, no/s | Grass, no/s |
|---|---:|---:|---:|---:|---:|---:|
| `meadow-1.png` | 0,8673 | 2,2511 | 1,6877 / 5,6933 | 1,6195 / 5,1434 | 78 / 78 | 332 067 / 332 067 |
| `far.png` | 0,7344 | 0,9484 | 1,0636 / 2,1833 | 0,9350 / 1,9233 | 93 / 93 | 447 992 / 447 992 |
| `game-verge-across.png` | 0,7925 | 2,8223 | 1,6994 / 6,8381 | 1,7222 / 7,0450 | 73 / 73 | 335 111 / 335 111 |
| `stone.png` | 1,0595 | 3,7386 | 1,3831 / 5,1368 | 1,3757 / 5,2226 | 76 / 76 | 347 567 / 347 567 |
| `meadow-along.png` | 0,2106 | 0,5012 | — | — | 88 / 88 | 387 805 / 387 805 |

On `far`, the counter of copies was compiled 112 344 / 112 345. This counter is formed when packing segments, before selecting a drawing call.

##  6.2 Step: Preparation and the boundaries of squares

One run of `grass-links.bench` on Ryzen (RTX 3080, Vulkan, offscreen, 2560×1440, `working-34`, pack 4, `JIVAT_GRASS_INDIRECT=1`, `JIVAT_GRASS_WASTE=1`). Footage and `events.jsonl` preserved `/mnt/shared/gothic-ai/grass-cull-2-prepare/links/`. Control from step 6.1 - in `/mnt/shared/gothic-ai/grass-cull-1-indirect/direct/`. The heights of squares are built during the arrangement and stored in memory.

The difference and noise are calculated by step method 6.1. The counters are given "as control/new". `blades_drawn` considers the grasses served, `blades_submitted` involves filling incomplete packs.

| Frame | The middle of 255 | pixels >8, % | Noise, B = 1 | Noise, B = 16 | Drawings | `blades_drawn` | `blades_submitted` |
|---|---:|---:|---:|---:|---:|---:|---:|
| `meadow-1.png` | 0,0090 | 0,0001 | 1,6877 / 5,6933 | 1,6195 / 5,1434 | 78 / 75 | 332 067 / 328 738 | 333 180 / 329 824 |
| `far.png` | 0,9128 | 1,3741 | 1,0636 / 2,1833 | 0,9350 / 1,9233 | 93 / 89 | 447 992 / 437 404 | 449 376 / 438 724 |
| `game-verge-across.png` | 1,0508 | 3,4829 | 1,6994 / 6,8381 | 1,7222 / 7,0450 | 73 / 73 | 335 111 / 330 184 | 336 108 / 331 176 |
| `stone.png` | 0,8900 | 2,8615 | 1,3831 / 5,1368 | 1,3757 / 5,2226 | 76 / 76 | 347 567 / 346 254 | 348 608 / 347 292 |
| `meadow-along.png` | 0,2561 | 0,6616 | — | — | 88 / 88 | 387 805 / 383 756 | 389 124 / 385 056 |

## Step 6.3: Cut-off passage

`JIVAT_GRASS_GPU_CULL=1` includes the `GrassCull` passage between the preparation of the herb and `GBuffer`. The input is an array of descriptors of existing cell buffers that Tempest supports on Vulkan and Metal. So compute and top shader read the same records of grass grass. One compute call checks the candidate segments of all drawings. Each group reserves a place for its survivors in the drawing window and writes indexes in the cell buffer. The short second call records the number of packs to the indirect command. The order of drawings is maintained.

The boundaries take into account the increased height, the limit inclination in the wind and half-width with the screen minimum. The depth check takes the maximum on 1–4 texels of the current pyramid according to the rule `hiZTestPrecise`. The usual path and reset history use R16, the path with the finished pyramid of history - R32F from the re-visibility check. When touching the near plane or near depth range, the passage retains the blade of grass.

Two launches on Ryzen, RTX 3080, Vulkan, offscreen, 2560×1440both `JIVAT_GRASS_GPU_CULL=1` and `JIVAT_GRASS_WASTE=1`. According to `gq` magazine, the total expectation of builds and launches was 52,4 s

- `grass-links.bench`, `working-34`, pack 4. Staffing and `events.jsonl` in `/mnt/shared/gothic-ai/grass-cull-3-pass/links/`.
- `grass-fields.bench`, `grass-stress-working-34`, pack 1 (`JIVAT_GRASS_PACK=1`). Staffing and `events.jsonl` in `/mnt/shared/gothic-ai/grass-cull-3-pass/fields/`.

Footage of the meadow in calm compared with the eponymous PNG step 6.2 in `/mnt/shared/gothic-ai/grass-cull-2-prepare/links/`. The average absolute difference is calculated on RGB channels from 255, the share is calculated on pixels with a difference strictly greater than 8 in at least one channel. The 6.1 pitch noise columns show the average difference and percentage share for each control pair.

| Frame | The middle of 255 | pixels >8, % | Noise, B = 1 | Noise, B = 16 |
|---|---:|---:|---:|---:|
| `meadow-1.png` | 0,9179 | 2,1286 | 1,6877 / 5,6933 | 1,6195 / 5,1434 |
| `far.png` | 0,8022 | 0,8990 | 1,0636 / 2,1833 | 0,9350 / 1,9233 |
| `game-verge-across.png` | 1,1940 | 4,4623 | 1,6994 / 6,8381 | 1,7222 / 7,0450 |
| `stone.png` | 1,0742 | 3,7723 | 1,3831 / 5,1368 | 1,3757 / 5,2226 |
| `meadow-along.png` | 0,7641 | 1,5978 | — | — |

Account from the team's `cull` block `grass stats`. Every single piece of grass falls into one cause. Checks are in order of growth, review and depth. The score is read after GPU is completed with the frame slot and may be two frames behind.

| Stand, view | Candidates | Taken from the review | Shot in height | Taken in depth | Survived | Cut, % |
|---|---:|---:|---:|---:|---:|---:|
| Lug, `meadow-1` | 328 738 | 48 477 | 40 217 | 28 278 | 211 766 | 35,58 |
| Lug, `far` | 437 404 | 58 050 | 123 648 | 38 465 | 217 241 | 50,33 |
| Lug, `game-verge-across` | 330 184 | 52 201 | 50 538 | 75 843 | 151 602 | 54,09 |
| Lug, `stone` | 346 254 | 54 158 | 45 434 | 50 738 | 195 924 | 43,42 |
| Lug, `meadow-along` | 384 185 | 58 585 | 46 712 | 33 700 | 245 188 | 36,18 |
| Fields, `view-1` (Secob) | 488 024 | 53 106 | 53 268 | 101 924 | 279 726 | 42,68 |
| Fields, `view-2` (road from the tavern) | 420 710 | 36 586 | 54 917 | 40 266 | 288 941 | 31,32 |
| Fields, `view-3` (Lobart) | 418 137 | 58 070 | 46 226 | 81 750 | 232 091 | 44,49 |
| Fields, `view-4` (Onar) | 441 648 | 43 573 | 56 992 | 33 648 | 307 435 | 30,39 |
| Fields, `view-5` (the way to the castle mine) | 281 504 | 29 537 | 40 076 | 72 394 | 139 497 | 50,45 |

## Step 6.4: Cut-off price

Four `scripts/perf.sh` runs on `main` `05a516c5f`, Ryzen, RTX 3080, 2560×1440 window, tracing `JIVAT_GPU_PASSES=1`, one per variant `meadow` on `working-34` and `grass-fields` on `grass-stress-working-34`, with and without `JIVAT_GRASS_GPU_CULL=1`. Average transit time in appearance, MS. "Together" - `Grass` with cut-off plus `GrassCull` minus `Grass` without cut-off "The rest of the passes" – how much percent has changed the sum of all other frame passes between the two runs: this is a measure of the test bench drift, cutting them off does not affect them.

| Type | `Grass` without | `Grass` cut-off | `GrassCull` | Together | Other passages, % |
|---|---:|---:|---:|---:|---:|
| Meadow, view 1 | 0,541 | 0,409 | 0,035 | −0,096 | −0,9 |
| Meadow, view 2 | 0,482 | 0,429 | 0,035 | −0,019 | −0,7 |
| Meadow, view 3 | 0,321 | 0,266 | 0,040 | −0,016 | −1,1 |
| Meadow, view 4 | 0,364 | 0,334 | 0,035 | +0,005 | −1,2 |
| Meadow, view 5 | 0,305 | 0,290 | 0,031 | +0,015 | −0,7 |
| Fields, view 1 | 0,493 | 0,460 | 0,046 | +0,013 | +8,1 |
| Fields, view 2 | 0,339 | 0,323 | 0,044 | +0,028 | +11,9 |
| Fields, view 3 | 0,413 | 0,411 | 0,043 | +0,042 | +11,4 |
| Fields, view 4 | 0,362 | 0,345 | 0,046 | +0,029 | +9,3 |

- **The winnings are on one form.** On the form of 1 meadow, the cutoff returns about 0,1 ms. On other types of meadows and in the fields, the total is within ±0,04 ms.
- **Why is it so low at 30–54 %.** The blades of grass removed before were almost worthless: the top shader rejected them by growth and review before rasterization, and the closed pixels were removed by an early depth test. Only their top job, 0,02–0,13 ms, and the passage costs 0,03–0,05 ms. This converges with the measurement of the plan: the top stage goes at a speed of 0,17 ns to the top.
- **Fields are drifting.** Between the two field runs, all other passes grew by 8–12 %: next to Ryzen was another application with a window. Adjusted for drift, the total in the fields is about zero. The second pair did not shoot: it does not change the decision.
- **Failure of the test bench.** The first two runs with a cut-off fell on timeout on 1 frame per second. The reason is a hidden window under Xwayland, it does not depend on cutting off: a repeat on the same commit took place on 108–125 frames per second.  `perf.sh` adds a watchman who interrupts the measurement at 2 frames per second and below (#1678).

**Outcome of step 6.** The cut-off passage works, the view does not change and is turned off by default. On today’s content, it doesn’t pay off; switch on `JIVAT_GRASS_GPU_CULL=1`. It is worth returning if there is grass, which has the very top work: thicker, with a large number of links in the distance or behind large barriers.

## Step 6.5: rye, game camera

 2026-11-20 user: enable cut-off and check on a field with high thick grass, the usual third-person view. Field - rye of the northern field of Onar from the `crop-field-11` set: stems up to 160 cm through the grass system, 480 per m².  [`perf-crops-game.bench`](../../../scripts/bench/perf-crops-game.bench) scenario: Hero stands in rye, game camera behind him, four kinds. Ryzen, RTX 3080,  2560×1440 window, trace, `JIVAT_GPU_PASSES=1`. Four runs in the "no, c, c, no" order on a single `main` `05a516c5f` build with the cut-off enabled by default in the working copy; "without" — `JIVAT_GRASS_GPU_CULL=0`. Average of two runs, MS.  190–260 thousand blades of grass in appearance.

| Type | `Grass` without | `Grass` cut-off | `GrassCull` | Video card together | Frame encoding on the processor | The whole shot, p50 |
|---|---:|---:|---:|---:|---:|---:|
| 1, midfield, eastward | 0,568 | 0,537 | 0,032 | +0,001 | +0,170 | +0,441 |
| 2, midfield, westward | 0,671 | 0,563 | 0,031 | −0,077 | +0,095 | +0,245 |
| 3, west end, uphill | 0,566 | 0,594 | 0,030 | +0,059 | +0,099 | +0,196 |
| 4, upper east end, down | 0,338 | 0,323 | 0,030 | +0,015 | +0,128 | +0,291 |

- **On the video card, the total is about zero:**  −0,08 to +0,06 ms. The other passes between runs were 3–4 %, so the difference is noise.
- **On the processor, the cut-off costs 0,10–0,17 ms of frame encoding** on all four species in both pairs: each frame reassembles a list of blocks by 64 grass blade, an array of cell buffer descriptors and pass buffers.
- **The frame here is limited to the processor** (around 8–9 ms at 6 ms of the graphics card), so with the cut-off it is longer at 0,2–0,4 ms. Part of this difference is the spread between runs: in the second pair it is 0,03–0,23 ms.
- One of the five runs fell into the 1 frame per second due to the folding of the test bench window (#1686) and reshoot.

**Conclusion.** On a tall, thick grass from the third person, cutting off does not accelerate the frame, but slows it down by 0,1–0,2 ms due to the processor. To pay off, the preparation of the passage should be made cheap: do not reassemble blocks and array of descriptors each frame until the list of drawings has not changed.

##  2 sample: probe cell

In probe mode, `grass cage <0|1|2>` changes the level of the cell for the pixels of grass grass on the go. When starting, the same level is set by `JIVAT_GRASS_CAGE=<n>`, silence — 0. The camera cell has a 25, 50 or 100 cm. The far land maintains the usual level. Voting, highlighting and reading probes use one level calculation.  N = 0 uses the original GI shaders without additional reading of the G buffer. These four variants coincided with the original byte after compilation without debugging information. In the shader of the grass changes only the value of the pixel mark, which allows you to distinguish a blade of grass from the far ground.

### Time GPU

One run of `perf-meadow-cage.bench` on Ryzen, RTX 3080, Vulkan traced, 2560×1440, `working-34`, `JIVAT_GPU_PASSES=1`, assembly `197962c11`. Five species `perf-meadow`on every N = 0, 1, 2 in one run with shutter speed from 4 with switching. For the 4 species, the path is started anew with each N.  15 samples and 16 066 frames obtained over time GPU. Source — `.bench/perf-20261119T201513Z-2815/report.json`.

The time in "MS Light" adds up to `DirectSunLight-VSM`, `AmbientLight` and `Point lights`. "GI"adds `GI-Alloc`, `GI-Trace`, `GI-HashMap`, `GI-Lighting` and QQ `GI-Stats`. Summarizing neighboring labels takes into account the expectation of previous work. "Live" is the average `amounts.gi_probes_live.per_frame`, rounded to the whole.

| Type | N | `AmbientLight` | `GI-Alloc` | `GI-Lighting` | `GI-Trace` | Light | GI | Light + GI | All right GPU | Alive |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1, thick | 0 | 0,378 | 0,227 | 0,393 | 0,011 | 0,930 | 0,677 | 1,607 | 4,852 | 22 919 |
| 1 | 1 | 0,368 | 0,232 | 0,378 | 0,006 | 0,922 | 0,662 | 1,584 | 4,852 | 21 964 |
| 1 | 2 | 0,367 | 0,229 | 0,370 | 0,005 | 0,923 | 0,650 | 1,573 | 4,854 | 21 464 |
| 2, stone | 0 | 0,447 | 0,257 | 0,538 | 0,009 | 1,064 | 0,854 | 1,918 | 5,284 | 36 535 |
| 2 | 1 | 0,430 | 0,261 | 0,525 | 0,005 | 1,052 | 0,841 | 1,894 | 5,280 | 35 672 |
| 2 | 2 | 0,433 | 0,262 | 0,532 | 0,008 | 1,068 | 0,852 | 1,920 | 5,369 | 35 188 |
| 3, far away | 0 | 0,485 | 0,288 | 0,577 | 0,004 | 1,035 | 0,920 | 1,956 | 5,781 | 28 247 |
| 3 | 1 | 0,492 | 0,304 | 0,586 | 0,004 | 1,045 | 0,946 | 1,991 | 5,829 | 28 581 |
| 3 | 2 | 0,489 | 0,303 | 0,584 | 0,005 | 1,042 | 0,943 | 1,986 | 5,827 | 28 441 |
| 4, passageway | 0 | 0,485 | 0,280 | 0,873 | 0,134 | 1,118 | 1,344 | 2,462 | 6,259 | 56 974 |
| 4 | 1 | 0,482 | 0,293 | 0,875 | 0,115 | 1,117 | 1,341 | 2,457 | 6,249 | 56 520 |
| 4 | 2 | 0,480 | 0,291 | 0,870 | 0,110 | 1,116 | 1,330 | 2,445 | 6,249 | 56 292 |
| 5, ruttingly | 0 | 0,505 | 0,280 | 0,927 | 0,111 | 1,238 | 1,376 | 2,614 | 6,760 | 57 306 |
| 5 | 1 | 0,499 | 0,288 | 0,866 | 0,008 | 1,225 | 1,220 | 2,445 | 6,451 | 57 249 |
| 5 | 2 | 0,502 | 0,289 | 0,868 | 0,006 | 1,238 | 1,222 | 2,460 | 6,551 | 56 905 |

Difference from N = 0 calculated to round. A positive number means an increase in time.

| Type | Light + GI when N = 1 | All right GPU with N = 1 | Light + GI when N = 2 | All right GPU with N = 2 |
|---|---:|---:|---:|---:|
| 1 | −0,023 | −0,001 | −0,034 | +0,002 |
| 2 | −0,024 | −0,004 | +0,002 | +0,085 |
| 3 | +0,035 | +0,048 | +0,030 | +0,046 |
| 4 | −0,005 | −0,010 | −0,016 | −0,010 |
| 5 | −0,169 | −0,310 | −0,154 | −0,210 |

### Bridging N = 0

Control A₁ and A₂ general measurement `main` `2ff325db3`. The current branch is based on `6980130d0`. Between versions changed the selection of trees and the drawing of shadows. In the test scenario before the 5 view, there were three passes along the route at different N, in the control one - one. [Total measurement](../2026-11-17-grass-cost/README.md#step-5-total-measurement).

| Type | All GPU A₁ | All GPU A₂ | All right GPU with N = 0 | Difference with closest control |
|---|---:|---:|---:|---:|
| 1 | 4,690 | 4,727 | 4,852 | +0,126 |
| 2 | 5,180 | 5,430 | 5,284 | +0,104 |
| 3 | 5,730 | 5,790 | 5,781 | −0,009 |
| 4 | 6,054 | 6,243 | 6,259 | +0,016 |
| 5 | 6,296 | 6,533 | 6,760 | +0,227 |

In the form of 5, the difference with the nearest control run went beyond the threshold of 0,17 ms. Light and GI together occupied 2,614 ms in both N = 0 and A₂. Within that amount, `GI-Trace` went from 0,007 to 0,111 ms  `Point lights` decreased from 0,253 to 0,161 ms. The number of newly tracked probes per frame has increased from 0,07 in both control runs to 39,86 at the same time N = 0.  N = 1 and N = 2 is a 0,08 and 0,05. The difference in 5 includes this burst of update, so the number in the table for it can not be considered a gain from the size of the cell.

### Couples of staff

Not removed: the winning measure below the noise, the measure removed. No sample code (PR #1636 closed).

##  3 sample: land breakdown

Ryzen, RTX 3080, 2560×1440, `JIVAT_GPU_PASSES=1`. One run `scripts/perf.sh grass-ground` on `working-34`species 3, 4 (hero stands at the beginning of the passage) 5 from `perf-meadow`. One run of `scripts/perf.sh grass-ground-fields` on `grass-stress-working-34`: 1 and 4 types from the `perf-grass-fields`. In these species, the share of land in the 24–48 m band according to the previous frames was 3,2 % and 3,8 % of the frame. [Big fields](../2026-11-18-grass-volume/README.md#bill-by-strip).

On each view, ten samples of 8 s, after changing the mask pause 2 s. Total 30 samples and 28 206 frames in the meadow  20 samples and 19 834 frames in the fields. Both runs used one Vulkan (`018e750ab95d`) binary, all 48 040 frames have a video card measurement. For each cut-off, the full view time minus the cut-off time is given. Module of difference less than 0,03 ms inside run counted for zero. The minus means that the cut-off option took longer. The pass timer can capture the wait of the previous one, so the sum of `GBuffer` + `Grass` + `GrassContactMask` + `SSAO-depth` and the string are separately given `GBuffer`.

Reports in the `.bench/` of the working tree:

- grass-window — `.bench/perf-20261119T205839Z-27792/report.json`;
- field - `.bench/perf-20261119T213400Z-89020/report.json` with `TEMPEST_OFFSCREEN=1`. The first start in Xwayland was about 1 frame / s and for 300 did not reach the first sample. This launch log — `.bench/perf-20261119T212325Z-3328/ryzen.log`. Differences in tables are calculated within each run.

 25–31 bits go through `grass parts`, tone goes through second word `grass ground`. Border bit captures search and boundary noise, including curbside lane. The transition beat takes three noises into `grassCoverLevel`; comparison of layer heights is included in the ORM bit and normals. Repeat bits use close-up color repetition at all distances.  `grassGround` bit replaces spot noise with constant and takes long-range view with wind. Bit tone removes color modulation of loose earth and spots, as well as AO spots. The normal stain strengthening remains.

At the proportion of the 1 layer, the cut-off of the drawn base retains the pixel for the construction of opaque materials of the meadow and roadside, in which the features of `GBuffer` do not depend on the base. The layer itself records the color, normal and all of ORM, and `encodeHintBits` and further `grassGround` are executed as before. For an incomplete fraction, the base remains in the mixture, reading color uses explicit gradients. Materials with alpha test or special features continue the usual path.

Before the measurement, compared the type of 3 without bits with `main` (`6980130d0`). In the first scenario, two launches of one `main` binary diverged to 954 358 pixels: the expectation of grass in real time shifted the game beat of shooting on 67 ms. After shooting on a fixed stroke and removing the nearest NPC, there were 46 530 discrepancies in normal lighting, of which 46 322 is one channel level.  `JIVAT_GI=0 JIVAT_VSM=0` pair `main` and branches coincided by chance 0 from 3 686 400 pixels. The footage lies in `.bench/grass-ground-probe/capture-flat-lighting/`, a pair with ordinary lighting - in `.bench/grass-ground-probe/capture-default/`.

The sum of cutoffs adds up eight differences after cutting off small values and before rounding. In the 3 and 5 meadows and in the 1 field, the `Grass` line spread within the species was 0,047, 0,055 and 0,050 ms with a difference in the number of triangles not more than 0,32 %. Cutoffs can change the coating and choice of the layer.  `4096` control removes `BK_GROUND`'s own layers, leaving the curb and `grassGround` over the painted base. On the large fields in the set there is land with `grass` and without its own layers, including the arable land of Onar. The `grassGround` cutoff also works on it.

### Sum of four passes

| What's off | Mask | Lug 3 | Lug 4 | Lug 5 | Field 1 | Field 4 |
|---|---|---:|---:|---:|---:|---:|
| As is, MS | `0` | 1,353 | 1,272 | 1,506 | 1,265 | 1,477 |
| Drawn color, normal and ORM under full layer | `33554432` | 0 | 0 | −0,030 | 0 | 0 |
| Border search and drawing | `67108864` | +0,033 | +0,114 | +0,108 | 0 | +0,159 |
| Spots of bare ground in the coverage rule | `134217728` | 0 | +0,032 | 0 | 0 | 0 |
| Transition noise in the coverage rule | `268435456` | −0,048 | 0 | 0 | 0 | 0 |
| Mixing of turf color repeats and long-distance repetition | `536870912` | −0,077 | 0 | 0 | −0,037 | 0 |
| ORM, heights and normalities | `1073741824` | −0,073 | 0 | +0,037 | −0,045 | 0 |
| Spot noise and distant view in `grassGround` | `2147483648` | −0,057 | 0 | +0,057 | −0,058 | +0,031 |
| Tone of loose earth and stains | `grass ground 1` | −0,151 | 0 | 0 | −0,091 | 0 |
| **The sum of eight parts** |  | −0,374 | +0,146 | +0,172 | −0,231 | +0,191 |
| **Control: How to eat - without its own layers** | `4096` | +0,068 | +0,064 | +0,095 | +0,067 | +0,056 |
| No layers, Ms | `4096` | 1,285 | 1,208 | 1,411 | 1,198 | 1,421 |

### Only `GBuffer`

| What's off | Mask | Lug 3 | Lug 4 | Lug 5 | Field 1 | Field 4 |
|---|---|---:|---:|---:|---:|---:|
| As is, MS | `0` | 0,857 | 0,802 | 0,851 | 0,595 | 0,943 |
| Drawn color, normal and ORM under full layer | `33554432` | 0 | 0 | 0 | 0 | 0 |
| Border search and drawing | `67108864` | +0,043 | +0,113 | +0,129 | 0 | +0,160 |
| Spots of bare ground in the coverage rule | `134217728` | 0 | +0,034 | +0,036 | 0 | 0 |
| Transition noise in the coverage rule | `268435456` | 0 | 0 | 0 | 0 | 0 |
| Mixing of turf color repeats and long-distance repetition | `536870912` | −0,037 | 0 | 0 | 0 | 0 |
| ORM, heights and normalities | `1073741824` | −0,030 | 0 | +0,038 | 0 | 0 |
| Spot noise and distant view in `grassGround` | `2147483648` | 0 | 0 | +0,048 | 0 | +0,036 |
| Tone of loose earth and stains | `grass ground 1` | −0,072 | 0 | 0 | −0,054 | 0 |
| **The sum of eight parts** |  | −0,096 | +0,146 | +0,251 | −0,054 | +0,196 |
| **Control: How to eat - without its own layers** | `4096` | +0,072 | +0,064 | +0,083 | +0,067 | +0,057 |
| No layers, Ms | `4096` | 0,784 | 0,738 | 0,768 | 0,528 | 0,886 |
