# What shader optimizations remained - a study 2026-11-07

User question: what else can be accelerated by shaders after editing the layout (#980) and fp16 (#983).

**Main conclusion after measurements.** SSAO  3,7–6 ms of 14–20 ms of the frame, the most of all that was measured. The first round gave −0,67 ms in the market, −0,53 ms in the forest and −0,12 ms in the interior. The main part is the transfer of SSAO before shadow maps. The SSAO arithmetic, which I considered the main reserve, yielded nothing. The estimates below in the sections "First Circle" and further - initial, before measurements; what they say is confirmed, they say.

**Second round, 2026-11-08.**  SSAO Trace rested on reading full-length depth past cache. All samples now read one copy of the depth of the SSAO. In parallel, `main` includes [#991](../2026-11-08-ssao-depth-mips/README.md) depth mips only for distant samples; the copy for all samples was faster and replaced them. Against #991 SSAO cheapened 0,4 ms. Market  0,85 ms in the forest and 0,8 ms in the interior. Details in the section ["SSAO: time-lapse"](#ssao-time-lapse-2026-11-08).

## SSAO: time-lapse (2026-11-08)

The second round began with analysis, not with edits: diagnostic builds of `ssao.comp` on the Internet Mac, M1 Pro, 3456×1918. Time - GPU interval of `SSAO` and `SSAO-blur` tags from `JIVAT_GPU_PASSES`, MS.

| Build | Market | Forest | Interior |
|---|---:|---:|---:|
| `main` | 4,50 | 8,01 | 5,97 |
| No trace: depth, normal, record | 1,91 | 2,39 | 1,38 |
| Same thing without normal | 1,85 | 2,30 | 1,28 |
| All 8 steps without early exit | 9,57 | 9,95 | 8,63 |
| Just blur (`JIVAT_GPU_SKIP=SSAO`) | 1,12 | 1,25 | 0,70 |

From here:

- **The tracing step (4 sampling per texel) costs about 1 ms on the full screen.** Early release stops the band on 2,7 steps from 8 in the market, on 5,9 in the woods and on 5,0 in the interior. It's a formula score `(main − без трассировки) / (все 8 − без трассировки) × 8`.
- **The permanent part is small:** about 0,8 ms with launch. Restoring normal at four depths costs 0,06 ms.
- **The option without a net hits did not give anything:** with it, the early exit works later, and in the forest and interior it became worse.

I checked the steps on the assemblies, where all 8 steps always go:

| Assembly, all 8 steps | Market | Forest | Interior |
|---|---:|---:|---:|
| How is it | 9,57 | 9,99 | 8,63 |
| Samples in 3 cm instead of meter: next to the pixel | 4,91 | 7,81 | 5,84 |
| Without reading depth in the samples | 5,90 | 7,29 | 5,30 |

Tracing awaits memory. If the samples are placed next to the pixel, their price drops by almost half. Without reading the depth falls the same: then the calculations have nothing to do with it. 32 texel samples are scattered across the screen into hundreds of pixels, and from the full-size buffer depth Depth32F (26 MB) each reading misses the cache.

### Work completed

The `ssao_depth.comp` pass replicates the depth in a R32F the size of SSAO, that is, half as much on each side (6,6 MB). Each Texel takes the depth of the pixel from which it traces (`ssao.comp` has already read the top left pixel of the block 2×2). Tracing samples read this copy. The starting point and normal read the full buffer as before.

While I was measuring the copy, `main` included [depth-mip #991](../2026-11-08-ssao-depth-mips/README.md): six levels, but only samples beyond 20 pixels read them, with a level selection, a link to the saved pixel and an adjustment for tilt. I compared three assemblies on it:

| Assembly, SSAO with passage and blur, MS | Market | Forest | Interior |
|---|---:|---:|---:|
| `main` with #991three runs | 4,04–4,08 | 6,96–7,00 | 5,05–5,12 |
| all samples read the chain #991 (level from first) | 4,08 | 6,99–7,02 | 5,08–5,59 |
| all samples read 0 without correction | 3,61–3,62 | 6,05–6,41 | 4,27–4,52 |

The chain for all samples is no faster than `main`: long-distance reading is already cheap, and level selection, binding and correction in each sample eat up what gives a smaller size. One level without this arithmetic is faster, so in the editing it replaced the chain. My sample of MIPs on the old `main` ( `log2(расстояние) − 3` level, point) also did not add anything to the copy, with `− 2` getting worse. Adjustment for tilt at one level is not necessary: the sample is shifted no more than a full-sized pixel, and #991 I didn’t see the difference without correction, even on rough levels.

### Measurement

The old one `main`before #991, Mac, order `main`, copy, copy, `main`, copy, `main`; three-run average. Spread between repetitions around 0,1 ms.

| Place | Scene, Ms | GPU- SSAO time with blur, ms |
|---|---:|---:|
| Market | 15,47 → **14,79** | 4,47 → 3,67 |
| Forest | 19,21 → **17,88** | 7,88 → 6,21 |
| Interior | 19,75 → **18,04** | 5,96 → 4,22 |

On `main` with #991, order A B A B A B, three-run average. The third run of the copy was on a heated machine and came out slower than the first two.

| Place | Scene, Ms | SSAO slug-and-wash, ms |
|---|---:|---:|
| Market | 15,34 → **15,05** | 4,14 → 3,73 |
| Forest | 19,21 → **18,62** | 7,16 → 6,31 |
| Interior | 15,96 → **15,31** | 5,11 → 4,30 |

Vulkan, RTX 3080 on Ryzen, old `main` and a copy in a row  10,08 → 10,13 ms, 9,81 → 9,71, Interior 9,90 → 9,76. There's a shot in there CPU.

### Type

On the old `main`: Ryzen `perf-*.png` frames with and without copy differ in sample noise. More than that 4 level 255 changed 0,04 % of pixels in the forest and 0,01–0,04 % of the remaining places, maximum 22. Two `main` runs diverge to 4 levels in half pixels or more. The difference, enhanced by 12 times, is smooth noise without contours. The sample from the copy is moved no more than one full-size pixel from the place where it was aimed.

On `main` with #991, Ryzenassemblies in succession:

-  `perf-*.png`: more than 4 level from 255 changed 0,01–0,13 % pixels, maximum 23.
- Photos " AO only" ( [`ao-view.patch`](../2026-11-08-ssao-deinterleave/probes/ao-view.patch) sample), the average AO frame (1 - open):

  | Photo | `main` with #991 | Copy |
  |---|---:|---:|
  | market | 0,888 | 0,887 |
  | post-teleport | 0,872 | 0,871 |
  | harbor | 0,765 | 0,766 |
  | forest | 0,595 | 0,591 |
  | island | 0,578 | 0,578 |

  The difference in pixels, amplified by 12 times, is a smooth grain without contours, blocks and stripes. Most of them are in the forest: on average 0,033.
- Clips `scripts/bench/ssao-clips.bench`, 1920×1080, `metrics.py` from [report TAA](../../render-features/2026-11-03-taa/metrics.py) with a `ssao-*.mp4`: sharpness and difference of 1,00 from `main` in all four clips.

View is taken by the user on the clip.

### What's next in SSAO

After the copy, the trace step costs about 0,6 ms: this is the calculation and hit grid. In the forest still almost 6 steps from 8, blur costs 0,7–1,25 ms. Further, the gain will give only fewer steps: accumulation of personnel or other criteria for early exit. Both change appearance and are accepted by the clip.

## The outcome of the first round

Mac, M1 Pro, 3456×1918, average frame interval, ms, order A B B A: original, left edits, transfer, again left, original. Mean of two runs.

| Place | `main` | RCAS smack-mock | plus SSAO before shadows |
|---|---:|---:|---:|
| Market | 16,19 | 16,06 | **15,52** |
| Forest | 20,02 | 19,88 | **19,49** |
| Interior | 19,92 | 19,73 | **19,80** |

The interior has not changed much: there are no shadow maps there, and there is nothing to overlap SSAO with.

### Price list

Mac,  `main`, `JIVAT_GPU_SKIP` build, how much ms the frame drops. Base - average of two runs. `Stash scene` not removed: my script in the series did not screen a gap in the tag.

| Mark | Market | Forest | Interior | Night harbor |
|---|---:|---:|---:|---:|
| SSAO blurry | 3,69 | 5,67 | 6,04 | 3,87 |
| Fog-LUTs | 2,01 | 1,73 | 1,21 | 1,22 |
| Fog | 0,64 | 0,68 | 0,55 | 0,54 |
| Reflections | 0,20 | 0,24 | 0,18 | 0,17 |
| GWater | 0,03 | 0,32 | 0,07 | 0,02 |
| Irradiance | 0,02 | −0,01 | 0,03 | −0,02 |

Separately (one base, same build with edits): only SSAO — 3,1 / 5,1 / 5,5 ms on the market in the forest and interior, only blurring - 0,8 / 1,6 / 1,6 ms.

Cutting off water (1) does not pay off: ceiling 0,3 ms and only in the forest. Irradiance nothing is worth it, the old question is closed.

### What's gone in and what's not

| Item | Change | Outcome |
|---|---|---|
| 2 | doorway Underwater | it is not measured separately, the encoder is less |
| 3 | RCAS and mixing bloom in tonmapping | included: −0,13…−0,19 ms. The sum of RCAS fragments and tonmapping does not fall (0,80 → 0,78 ms), saving only on recording and reading the frame. The score was −0,5…−0,9 ms |
| 9 | SSAO shadow-card |  −0,5 ms in the market, −0,4 ms in the forest, in the interior within noise |
| 4 | fuse Sun&Moon, Multiply, reflections and fog into one encoder | not included: no winnings. Transparent merge is impossible at all: `Material::Ghost` writes depth |
| 5 | direction-sheet SSAO | not included: compute 4,85 → 4,82 ms, in noise. The projection is already sparse (`projectiveProject`) |
| 6 | one-barrier `isSolved` | not included: together with 5, the same result |
| 7 |  SSAO grid in 8 bit | it is not included: there is no gain, and the accuracy drops |
| 8 | cycle fog-shading | not included: no winnings |
| — | four readings of SSAO depth in a pack | not included: **worse** frame on 0,4 / 1,4 / 1,8 ms (net base in this series is one, but the difference is large) |
| — |  SSAO blurring in groups 16×16 | it is not the same number as the number without it |
| — | 16 sample-in 32 | exploration only: −0,25 / −1,4 / −1,5 ms, view changes |

Conclusion for the next round. The reduction of total memory and arithmetic did not help, and extra live values in registers made it worse. 16 only a quarter of the samples were taken.  SSAO appears to be limited to GPU employment due to registers and a constant portion up to the sampling cycle. It's a hypothesis: I didn't take the register counters off. The depth meters were tested by 2026-10-30, then there was no win, but the test was at 75 % and at the price of SSAO 0,7 ms, so it should be repeated, not crossed out.

### Type

 `taa-clips.bench` Clips, Original and New Build, Mac: `sharp` New/Original 1,00–1,01, `frame-diff` 1,01–1,02. PSNR between clips of 41–47 dB. View is taken by the user on the clip.

 Vulkan vs. `main`, 480 000 pixels: differ in 47–99 % pixels but more than a 4 unit, from 0 to 9 pixels, maximum 14. Reason: The frame is no longer rounded to R11G11B10 before tonnupping, and bloom is counted from the frame without sharpness. Transfer SSAO does not change the view.

Vulkan, RTX 3080, `main` and new assembly in a row, `PERF_REPEAT=2`, MS: market 9,91 → 9,94, forest 9,52 → 9,53, interior 9,60 → 9,65. No change: the frame is in the CPU. The morning `main` gave 10,7–11,1 ms, so you can only compare runs in a row.

When measuring on Mac were games and simulator of other sessions. Load average this does not show, so my script in the series waited for GPU to load below 30 % and repeated the run. There is no such verification in `scripts/perf.sh`.

The original study below is left unchanged: its estimates and pass prices are made before measurements.

## Where's the frame time now

Mac, M1 Pro, 3456×1918 (6,6 Mpix), market, meter recording, MS. The recording itself blows up time.

| Passage | ms | ALU, % | sample, % | employment, % |
|---|---:|---:|---:|---:|
| block compute (Irradiance, Exposure, SSAO, Fog-LUTs) | 5,84 | 59 | 17 | 28 |
| lightning | 2,62 | 67,5 | 29 | 39 |
| TAA | 2,10 | 80 | 49 | 37 |
| GBuffer, fragment | 1,63 | 43,5 | 25 | 25 |
| «Multiply» | 1,11 | 72,5 | 38 | 66 |
| Bloom | 0,87 | 37 | 58,5 | 59 |
| TAA-sharpen | 0,69 | 77 | 32 | 55 |
| Tonemapping | 0,27 | 78,5 | 20 | 85 |

"Multiply"line - almost certainly not Multiply. The encoder in the track is signed with a tag active in its creation, and the encoder `renderer.cpp:969` is created under this tag and draws reflections and fog.  1,11 ms is `fog.frag` and reflections. Check it out: `JIVAT_GPU_SKIP=Fog`.

Breakdown of compute block is outdated: fog 4–6 ms and SSAO 2,7–7,7 ms filmed 2026-10-29, to several edits. The first step is a new price list.

## Step 0: Price list

`JIVAT_GPU_SKIP` on the market, forest, interior and night harbour labels, order A B B A: SSAO, Fog-LUTs, Irradiance, Fog, Reflections, GWater, Stash scene, TAA-sharpen, Bloom. This will also close the old Irradiance question "from Next Steps". At the same time counters: errors in the texture cache in SSAO and whether shadow maps overlap with the shadows compute. Need free Mac, about an hour.

## First round: cheap, the view almost does not change

| # | What | Location | Evaluation |
|---|---|---|---|
| 1 | Do not do the work of water in the frame without water. The passage always clears two G-buffer buffers, loads and writes the stage and depth; behind it is a full-screen passage of reflections | `drawGWater`, `drawReflections` | 24 byte per pixel: ceiling 0,8 ms at 200 GB/s, really smaller due to compression; plus-price reflections. In the woods and interiors |
| 2 | Remove an empty passageway: `setFramebuffer` stands before the "camera in water" test and without water draws nothing | `renderer.cpp:993` |  0,27 ms if the driver does not remove it. One line |
| 3 | Infuse RCAS and mix bloom into tonmapping. The `-DBLOOM` option is already available. Two complete passages of writing and reading go away | `taa_sharpen.frag`, `bloom_mix.frag`, `tonemapping.frag` | −0,5…−0,9 everywhere. Bloom will be considered from the frame without sharpness: you need a couple of frames |
| 4 | Merge Sun&Moon/Multiply encoders, reflections and fog, transparent into one. All draw in `sceneLinear`, depth is not written (this must be checked for the sun) | `renderer.cpp:959–978` | 24 bytes per pixel: ceiling 0,8 ms. Apple it is recommended to drain such encoders |
| 5 | SSAO:  32 direction table and turn to `f0` instead of Hammersley, two `sqrt`, `sin` and `cos` for each sample. `sin`/`cos` are about 14 bars against 1 bars FMA. Projection: `proj*pos0` and three columns count once, 3 FMA instead of two matrices | `ssao.comp`, `calcOcclussion` | 10–20 % passageway. The view changes only by rounding |
| 6 | SSAO: `isSolved` gives the 3 barrier and atoms to iteration, the 24 barrier per group. One barrier and `subgroupMax`/`ballot` are enough: there are only two in the group SIMD | `ssao.comp` | low or medium, with 28 % employment barriers do not hide |
| 7 |  SSAO grid in 8 bit 25 cells in 7 words, 3328 → 1792 bytes. Continuation of packaging, which has already given −0,33…−0,76 ms | `ssao.comp` | check the view: 0.2 values in 256 steps |
| 8 | Shading of the fog: remove `[[dont_unroll]]` or turn the cycle on 4 so that the shadow map samples go simultaneously. Remove the division by `w` if the matrix of the sun is orthogonal | `fog.frag`, `main_comp` | 10–30 % pass, if he waits for memory. Same species |
| 9 | Count SSAO to shadow maps. Now the entire compute block is one encoder, and the shadowing of the fog in it depends on the shadow map. It seems that this is why the block does not overlap with shadow maps (2 ms, almost without any ALU) | `renderer.cpp`, call-out | 0–2 ms. Hypothesis, but the edit is short |

 1 and 2 depend on whether the driver is throwing away empty work. I didn't find that, so I need a measurement. The water is drawn from the GPU selection, which means that CPU will require a rough check: is there water in the camera pyramid.

 1: Before editing, check that after water, no one reads purified `gbufDiffuse` and `gbufNormal`. `sceneDepth` you can’t remove it: it is read by soft particles (`drawcommands.cpp:160`, `pfxbucket.cpp:970`).

## Second round: days, reception by video

- **Deep-sized mikes for SSAO.** The magazine already suspected that SSAO in the woods and interiors is three times more expensive than the market, because in close geometry, the radius in pixels grows and the samples miss the cache. This is the problem with [Scalable Ambient Obscurance](https://research.nvidia.com/publication/2012-06_scalable-ambient-obscurance): the chain of depth meeps, distant samples read the small meep. The authors call the total gain of all 7× techniques at 2560×1600 and remove the dependence on radius. First, confirm with the counters from the step 0. Rating: −1…−3 ms in the woods and interior. The biggest point.
- **Fewer samples and staffing.** SSAO 32 → 16  32 → 16 steps with noise that changes from frame to frame; smoothing TAA. There's a recipe in the engine: `omniShadowTaa`. Careful: for lamp shadows, such samples by frames did not pass the view (#897). Evaluation: −1…−2,5 ms. Take it from the clip only.
- **`fog.frag` half-permit** deep-upscale. Shading is already half, and the collection of bits goes for each pixel of the full frame. Risk - halos on silhouettes.
- **One passage instead of the sun and the surrounding light.** Both are full screen and read the same buffers. Assessment: up to 0,5 ms. There are many shader options, so the edit is wider than it seems.
- **Depth sampling in TAA through `textureGather`:** 9 → 4. After half, the pass rests on ALU at 80 %, so the gain is small.

## The third round: only if the first is not enough

- **Parallel dispatch in Metal.** By default, Metal executes them in turn, and Irradiance and Exposure – one group for the whole GPU. Parallel mode requires you to place barriers yourself, and `MtCommandBuffer::barrier` is now empty. Risk of racing. First, check out the point 9.
- **Grouping of light sources by tiles** for interiors and night harbor: now every source is read anew G-buffer. Decide on the price list.
- **RGBA16F instead RGBA32F**  `viewLut` and `viewCldLut`: Little at night, there is a risk of bandwidth.

## Checked and not needed

- **Mathematics mode Metal.** `MTLCompileOptions` it doesn’t change, so it’s a fast math. `invariant_float_math` off, `invariant` in shaders is not.
- **Function constants.** Council Apple against uberShaders do not apply to us: the options are already collected by macros, and the lamps have separate `lightsVsmHard` and `lightsVsmProbe`.
- **Memoryless and G-buffer in tyle memory.** All buffers are read later, and between GBuffer and light is the time of the day SSAO. Without a frame restructuring is impossible.
- **Compressing the render's goals.** `attachment` does not put `ShaderWrite`, which interferes with compression. Open trivia: `gbufNormal` as R32U gets `ShaderAtomic` (`mttexture.cpp:44`). Whether this affects compression, the documentation does not say. Check in Xcode.
- **Procedure GBuffer.** First solid, then alpha test, as advised to hide surfaces on the surface of the surface Apple GPU.
- **Registers in compute.** Compiled 100 kernels from MSL cache and read `maxTotalThreadsPerThreadgroup`.  91 has a 1024 limit, including SSAO, blurring and fog shading. Nine below are ray tracing, RTSM, epipolar fog and the like: on Mac, they don't work by default. The check is rough, the cache was collected before the SSAO packaging, and it does not cover fragmentary shaders. On M1 registers are allocated by the peak of the entire shader, so `main.frag` and `light.frag` I'll look at it Xcode.
- **fp16 on Vulkan.**  `shaderFloat16` needs to be in Tempest for one pass; I didn't measure or suggest.

## Along the way

`fast math` allows the compiler to assume that NaN does not exist.  `isnan` tests in `taa_resolve.frag` and `finiteOrZero` can do nothing at all Metal. It is a matter of correctness, not speed; check if there are black spots in history TAA.

## Order and acceptance

1. Step 0.
2.  2, 5, 6, 8: the view is almost unchanged, edits are short.
3. Paragraphs 1, 3, 4, 7, 9.
4. Measured depth if the counters confirm cache errors.

Each edit is a separate version: A B B A on the aisle in the market, in the forest and interior, Vulkan control on the ground Ryzen. View: `shot` frames before and after; anything that changes noise, smoothing or sharpness, according to the `taa-clips.bench` clip, the user accepts.

The first circle can give approximately −1,5…−3,5 ms at full resolution. Estimates overlap and do not add up directly. Meeps of depth can add more 1–3 ms in the woods and interior. In the game on Mac, the default render is 75 %, so there is less gain there.

## Sources

- [Apple:  M3 and A17 Pro, including register allocation to family 9](https://developer.apple.com/videos/play/tech-talks/111375/)
- [Apple: fusion, Metal Best Practices](https://developer.apple.com/library/archive/documentation/3DDrawing/Conceptual/MTLBestPracticesGuide/RenderCommandEncoders.html)
- [Apple: maths](https://developer.apple.com/documentation/metal/mtlmathmode)
- [Apple: `MTLDispatchType.concurrent`](https://developer.apple.com/documentation/metal/mtldispatchtype/concurrent)
- [Apple: `shaderWrite` compression](https://developer.apple.com/documentation/metal/mtltextureusage/shaderwrite)
- [Apple, WWDC23: function constants and uber shaders](https://developer.apple.com/videos/play/wwdc2023/10127/)
- [Philip Turner: measurement Apple GPU](https://github.com/philipturner/metal-benchmarks)
- [Alyssa Rosenzweig: registers and employment M1](https://rosenzweig.io/blog/asahi-gpu-part-3.html)
- [McGuire etc.: Scalable Ambient Obscurance, 2012](https://research.nvidia.com/publication/2012-06_scalable-ambient-obscurance)
