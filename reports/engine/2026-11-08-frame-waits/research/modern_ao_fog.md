# Modern cheap AO and volume fog: 2016–2026 algorithms, prices and what to take from them

 SSAO and Mac fog prices are taken from `reports/engine/2026-11-07-shader-optimisation/README.md`. Facts about our code - from reading files in this worktree; I didn't start the game and build it. Published numbers are given with GPU and resolution as in source. Everything that is converted to M1 Pro is marked **"score"**. That's my count, not my freeze.

How we are now doing (by code):
- **SSAO** (`Jivat/shader/ssao/ssao.comp`): half resolution, with 3456×1918 is 1728×959 ≈ 1,66 million streams, groups 8×8. Up to 32 point samples in the cosine hemisphere, 8 iterations over 4. Early exit group-wide (`isSolved`). The radius of the point is `sphereLen*r`, where `r = 0.5 + i/32`, that is, 50–147 cm: **closer to 50 cm sample no**. Noise is white `wangHash`, pixel-free. Normal is restored from 5 depth readings. The hits are accumulated in the 5×5 grid of the octahedron in total memory: 13 words per stream, 3328 bytes per group.
- **Blurring** (`ssao_blur.comp`): in **full-fledged** permission, separate 7+7 depth-cut. It's also apscaylit.
- **Fog on Mac** (default `zFogRadial=1`, `common/gothic.cpp:178` → `VolumetricHQ`; VSM on Mac off):
  - there are two dispatches under the `Fog-LUTs` label. First, `fog_view_lut_sep.comp`: LUT 128×64×32, one thread per column, 32 sequential steps, two `imageStore` entries per step. Second – `fog3d.comp`: shadow mask in half resolution, 32 sampling map of the sun’s shadows on a half pixel, the result is packed in 32 bit (`renderer.cpp:2503–2560`);
  -  `Fog` is a `fog3d_hq.frag` label in full resolution. He scans a series of identical mask bits and reads LUT.

## AO: as XeGTAO, GTAO, HBAO+, CACAO, ASSAO, SSILVB and new works correlate in quality per MS; sampling, deinterlying, mips, temporary noise reduction; is any of them better than our appraiser

### Takeaway
Published Horizontal Methods (GTAO, XeGTAO, bitmask visibility) standing 0,35–1,1 pr 1080p on GPU level PS4 and RTX 2060–2080. Their common feature is depth mips or deinterliving, and in most cases also accumulation of personnel. Our appraiser has neither, nor the other, and each sample he has is one binary point test. The closest thing to our "maximum-in-direction grid is" the bitmask of visibility (Therrien 2023): it stores the same knowledge in a single 32-bit register and does not waste total memory. Of course, there is no better in appearance: all horizontal methods give a contact shadow closer to 50 cm, which we do not have. The view will change, and you need to take it on the video.

### Found in the sources (Cited Findings)
- **GTAO (Jimenez, Activision, 2016).**
  - Budget: 0,5 ms on PS4  1080p. It was only half the resolution and one direction per pixel.
  -  4×4 double-sided filter gives 16 directions, time filter - 96 directions per pixel. The authors write that they are "strongly relying" on a time filter for stability.
  - Price: GTAO itself around 0,35 ms, spatial and temporal noise cancellation - 0,15 ms.
  - [slides SIGGRAPH 2016](https://blog.selfshadow.com/publications/s2016-shading-course/activision/s2016_pbs_activision_occlusion.pdf)
- **GTAO paraphrased XeGTAO:** half resolution, 1 slice per pixel, 12 samples per slice (6 side) — [XeGTAO](https://github.com/GameTechDev/XeGTAO).
- **XeGTAO (Intel, 2021).**
  - High — 3 × 6 of = 18 samples per pixel in full resolution. Lower presset — 2 × 4 = 8.
  - Cost High:
    - ≈0,56 ms on RTX 2060 at 1080p;
    - ≈1,4 ms on RTX 3070 at 4K;
    - 2,39 ms on the built-in i7-1195G7 graphics with 1080p;
    - on GTX 1050 with 1080p Medium ≈1,5 ms vs. 2,2 ms y High; Low ≈ 2/3 from Medium.
  - Bent normals add ≈25 %, fp16 gives +5–20 %.
  - Deep meps build PrefilterDepths pass, default misalignment mip 3,15. At 2,0 and below, the detail is lost.
  - Noise suppression - one pass, filter 5×5 depth. No one accumulates their own personnel: the noise changes in frames only if there is TAA, and its temporal variance should be small.
  - Noise: R2 on the Hilbert curve index 64×64. 2D  3D blue noise authors tried and found worse.
  - Normals are optional, there is a generator of normals from the depths.
  - Traps: Thin dampers give halos and excess shading, and it grows with radius.
  - Project closed.
  - Comparison from the same Intel: at RTX 2060 with 1080p ASSAO Medium ≈0,72 ms vs. XeGTAO High ≈0,56 ms.
  - [XeGTAO](https://github.com/GameTechDev/XeGTAO), [README](https://github.com/GameTechDev/XeGTAO/blob/master/README.md)
- **Bitmask of visibility, SSILVB (Therrien, Levesque, Gilet, 2023).**
  - The two corners of the horizon are replaced by a mask from the 32 sectors to the slice: it is placed in one `uint`, and in the 32 sectors the bands are almost invisible. The thickness is constant, in world units.
  - AO on RTX 2080 with 1080p, 1 pixel-slice with trembling on frames, passage of samples, MS:

    | Selecting sideways | radius | GTAO | mask |
    |---:|---:|---:|---:|
    | 8 | 0,8 | 0,49 | 0,51 |
    | 12 | 1 | 0,75 | 0,77 |
    | 16 | 1 | 0,95 | 0,97 |
    | 16 | 2–3 | 1,12 | 1,13 |

  - Noise reduction – constant 0,3 ms at 1080p. The mask adds 0,01–0,02 ms, around 15 instructions for the sample.
  - Mask removes GTAO halos from thin objects and fences on the same samples.
  - Indirect light by the same passage 1080pMs:

    | Mode | Totally |
    |---|---:|
    | 8 sampling, full resolution | 1,23 |
    | 16 sampling, full resolution | 2,63–2,93 |
    | 16 sample, half-permission | 1,07 |

    Half resolution 'about "four times more efficient'"but can flicker and soap.
  - Restrictions: demanding to memory band, samples do not fit well in the cache, light leaks at breaks of depth.
  - [arXiv 2301.11376](https://arxiv.org/abs/2301.11376), [full-length](https://ar5iv.labs.arxiv.org/html/2301.11376)
- **Who took the mask:** Blender EEVEE-Next ("horizon scan" on the mask of visibility, PR is infused 2023-11-02; later it was made SSILVB as a spare tracing path — [PR 114150](https://projects.blender.org/blender/blender/pulls/114150), [PR 114259](https://projects.blender.org/blender/blender/pulls/114259)). Bevy — SSAO base-mask XeGTAO v1.30, compute 8×8 ([PR 13454](https://github.com/bevyengine/bevy/pull/13454), [shader](https://docs.rs/crate/bevy_pbr/latest/source/src/ssao/ssao.wgsl)). I didn't find any Apple measurements on Bevy.
- **ASSAO (Intel, 2016).**
  -  2×2 Deinterleav: Four Buffers in a Quarter Resolution. Depths only on High and Highest. Highest adaptive: base pass builds a map of importance, then 10–64 sample per pixel. Radius on the price does not affect, the passages of blur affect.
  - Preset samples — 3, 6, 10, 24, 10–64.
  - Price at 1080pMs:

    | preset | GTX 1080 | RX 480 | Iris Pro 580 |
    |---|---:|---:|---:|
    | Lowest | 0,15 | 0,35 | 1,40 |
    | Medium | 0,46 | 1,03 | 4,12 |
    | Highest | 1,16 | 2,32 | 10,25 |

    On 4K GTX 1080 Medium — 2,12 ms.
  - Limitations: only DX11; high detail gives aliasing and temporary instability.
  - [Intel](https://www.intel.com/content/www/us/en/developer/articles/technical/adaptive-screen-space-ambient-occlusion.html)
- **FidelityFX CACAO (AMD, 2020–2023).**
  - Optimized ASSAO for RDNA, DX12 and Vulkan.
  - Deinterleav 2×2. Lowest leaves 2 out of 4 buffers. Mips via SPD with Medium. Map of importance and adaptive passage only on Highest.
  - There is a mode with lowering the resolution and bilateral upscale 5×5. Blurring – 0–8 passes 3×3, by default 4.
  - Normals are not necessary: without them, they are taken from the derivatives of depth.
  - No published MS in the documentation.
  - [documentation](https://gpuopen.com/manuals/fidelityfx_sdk/fidelityfx_sdk-page_techniques_combined-adaptive-compute-ambient-occlusion/), [page](https://gpuopen.com/fidelityfx-cacao/)
- **HBAO+ (NVIDIA).** Coarse AO — 32 samples in a variable radius disk, detailed - more 4. Noise is given by "interleaved rendering": passageways with unique tremors per passageway instead of texture of noise. Blurring in depth with radius 2, 4 or 8. Normals are optional: they add a detail of the normal cards, and advise to start without them. MS tables are not in the documentation ([documentation](https://archive.docs.nvidia.com/gameworks/content/gameworkslibrary/visualfx/hbao/product.html)). Marketing "three times faster than HBAO" is not a measurement ([NVIDIA](https://developer.nvidia.com/rendering-technologies/horizon-based-ambient-occlusion-plus)).
- **Net measurement of deinterliving (NVIDIA gl_ssao, Quadro M6000, 1080pwithout MSAA).**
  - Classic HBAO — 2434 μs, including cache - 1264 µs.  AO 2177 → 762 μs, that is, in 2,86 times.
  - Overhead: 93 deinterly, 100 assembly, 76 µs.
  - The depth is stored in 16 layers of a quarter resolution, each layer has one direction.
  - [gl_ssao](https://github.com/nvpro-samples/gl_ssao)
- **SAO (McGuire etc., 2012):** A chain of depth meeps, distant samples read a small meep. The authors call the total gain of all 7× techniques at 2560×1600 and remove the dependence of price on radius – [NVIDIA Research](https://research.nvidia.com/publication/2012-06_scalable-ambient-obscurance) (quoted from our report).
- **Our story:** depth meps tested 2026-10-30 at 75 % render and SSAO 0,7 ms; there was no gain. Report advises repeating — [report](../../../../reports/engine/2026-11-07-shader-optimisation/README.md).

### Conclusions from what was found (Inferences)
- **Why is the horizon more profitable than the point of the same MS.** In the horizontal method, each depth reading raises the slice horizon, that is, it closes a whole range of angles. Our sample gives one bit "hit/not hit and weight" by distance, and then maximum in the cell of the octahedron 5×5. This is a poor version of the bitmask: it stores the 32 sector in the register, and we have 25 cells in common memory with atomics and barriers. Hence the assumption (not frozen): the mask at the same 8–16 readings per pixel will give less noise and remove the total memory.
- **Ranked list for AO.** Prices for M1 Pro — **score**. Support - XeGTAO on i7-1195G7: 2,39 pr 1080p (2,07 MPix). We have half the resolution -- 1,66 MPix, that's ≈0,8 from 1080p. If M1 Pro is not slower than this built-in Intel graphics (my assumption) the entire XeGTAO High chain would cost us no more than ≈1,9 ms, Medium ≈1,3, Low ≈0,85.

| # | What | Input | Published | Can be returned from 3,7–6 ms | View and reception |
|---|---|---|---|---|---|
| 1 | Quick blur path when the entire tile is 1,0 (below, the section about the constant part) | what is | — | **score:** −0,3…−1,0 sm 0,8–1,6 | frame is pixel-shaped; A `perf-shot` pair with zero difference is enough |
| 2 | Our evaluator is unchanged, but the samples read half linear depth R16F/R32F with mipes (SAO) | depth | SAO: 7× summation; ASSAO: the radius does not affect the price | **score:** −1…−3 ms in the forest and interior, if the emphasis is in the cache (check - E2 experience below) | mips smooth out distant samples; clip of wood and interior near the original |
| 3 |  2×2 or 4×4 (ASSAO, CACAO, HBAO+) deinterly plus noise tile size blur | depth | gl_ssao: calculation 2,86× faster, overhead ≈0,19 ms at 1080p | **score:** tracing 3,1–5,5 → 1,2–2,5 ms | white noise will be replaced by repeated 4×4, which blur removes precisely; clip |
| 4 | Cycle GTAO + half-resolution visibility mask, 2 slice × 2–4 step to side, mips | depth and normality | RTX 2080, 1080p full: 0,49–1,13 ms + 0,3 noise reduction; iGPU Intel: 2,39 pr XeGTAO High | **score:** the entire AO 1–2 ms chain, i.e. −2…−4 ms | **shift:** A contact shadow is closer to 50 cm. Reduce the blackout to the current staff, take the clip. The same pass then gives SSGI from the same pass [schedule](../../../../docs/graphics-plan.md) |
| 5 | Fewer samples with accumulation by personnel (section on replacement and thinning) |  TAA history or its own | GTAO PS4: 1 frame-point → 96 | **score:** −0,5…−1,5 ms beyond 2–4 | risk #897; clip with NPC at the wall, flicker metric |
| 6 | Take ASSAO or CACAO as is | depth, normal at will | ASSAO Medium: 0,46 ms on GTX 1080, 4,12 ms on Iris Pro 580 at 1080p | as 2–3 points together | need to be moved SPIR-V; Metal there's no there or there |

- **Neural networks for AO** I do not suggest: there are no fresh (measurements section about new works).
- **The outcome of the "question definitely better".** Quality per MS published data for the horizon and mask. But "certainly" wrong: a different radius profile, a different heuristic account of thickness, and probably a stronger blackout. In terms of contribution to average brightness, our AO is now almost invisible: 0,3 from the 255.

### Gaps
- Measurement XeGTAO, ASSAO, CACAO or mask Apple M1 there is no place I have been looking, including Bevy. All conversions to M1 - estimates.
- MS Tables for CACAO and HBAO+ are not in the documentation.
- The original Bavoil 2014 table about deinterlying I didn't open;  gl_ssao is the number of NVIDIA measured by Quadro M6000.
- There is no comparison of a "point evaluator in the hemisphere with adaptive output against the horizon" at an equal price. Our own appraiser.

## AO: replace or thin by what is already there (half depth, reprojection of TAA, quarter pixels per frame, temporary AO, skip flat, classification of tiles)

### Takeaway
The main published lever is the accumulation of personnel: GTAO on PS4 fits into 0,5 ms only thanks to it. But we don't have vectors of motion of objects, and #897 has already failed on a similar scheme: early output on a random subset of samples, changing from frame to frame. So first you should do something that does not touch time: half linear depth with mips, fast blur path and classification of tiles. Temporary – then, a separate step and only with a sustainable decision on early exit.

### Found in the sources (Cited Findings)
- **Temporary accumulation.**
  - GTAO: half resolution + 1 direction per frame + filter 4×4 + = 96 directions, total 0,5 ms on PS4 at 1080p — [Activision](https://blog.selfshadow.com/publications/s2016-shading-course/activision/s2016_pbs_activision_occlusion.pdf).
  - TSSAO (Mattausch, Scherzer, Wimmer, 2010) reuses samples of past frames and adds samples and filters only where history is lacking. It also works in dynamic scenes; I didn't get the speed numbers — [TU Wien](https://www.cg.tuwien.ac.at/research/publications/2010/mattausch-2010-tao/), [CGF](https://diglib.eg.org/handle/10.2312/CGF.v29i8pp2492-2503).
- **Time-cutting.** Stenciled SSAO (ICCMT 2024) by time consistency, it cuts off areas without AO and separately processes dynamic objects and error accumulation. In some "cases, noticeably faster without loss of quality"; full text — [ACM](https://dl.acm.org/doi/10.1145/3675249.3675305).
- **Software VRS in compute.** DOOM: The Dark Ages, 2026: Variable Rate Compute Shaders diminish unique pixels and early shoot whole waves. Around 1–2 ms GPU in game on 60 Hz; "before" 1 ms on deferred texturing, 0,4 on G-buffer, 0,8 on lighting.  −30 % in the heaviest passes at ≈85 % dynamic resolution; particularly Xbox Series S. Mechanics and artifacts not described — [Microsoft](https://developer.microsoft.com/en-us/games/articles/2026/04/variable-rate-compute-shaders-doom-the-dark-ages/).
- Activision (Drobot, 2020):  VRS software in compute with speed evaluators and pixel packing; there are no numbers in the open description — [Activision](https://research.activision.com/publications/2020-09/software-based-variable-rate-shading-in-call-of-duty--modern-war).
- **Classification of tiles** — elbow. Split/Second marked 4×4 tiles with shader ID and ran only the desired code on the tile — [description](https://sites.google.com/view/georgeparrish/splitsecond/efficient-deferred-shading).
- **Half-deep.** XeGTAO stores depth of view in 16-bit float and builds mips in a separate passage — [XeGTAO](https://github.com/GameTechDev/XeGTAO/blob/master/README.md). CACAO  ASSAO prepares deinterlyzed depth buffers with its passageway Prepare — [CACAO](https://gpuopen.com/manuals/fidelityfx_sdk/fidelityfx_sdk-page_techniques_combined-adaptive-compute-ambient-occlusion/).
- **A third-party guide GTAO:** the most important factor in the price is the resolution, full or half — [HTrace AO](https://ipgames.gitbook.io/htrace-ao/settings-and-properties/quality/gtao-quality-settings).
- **Our code and history:**
  - the engine already has `dispatchIndirect` (CMAA2, `renderer.cpp:1132`; `visList`, `renderer.cpp:1919`). So the compressed queue of tiles is technically available;
  - HiZ  R16 is not greater than 128×128 and is only for selection (`renderer.cpp:628,1588`). For AO, it's too rough;
  - TAA re-projecting the story in depth; there are no vectors of movement of objects, for NPC the train remains (1b) — [schedule](../../../../docs/graphics-plan.md);
  - #897: time-pattern failed to pass. Early output "all lit" on the outer ring let light into contact shadows, the grain survived TAA, flickering +28…+285 % — [analysis](../../../../reports/render-features/2026-11-04-lamp-pcss/step-2d-why.md).

### Conclusions from what was found (Inferences)
- **Half linear depth by separate passage.** Cheap (estimated: ≈0,1 ms: one reading and one writing per half pixel), and gives three things: cache, mips and rejection `unproject`. All samples are now in the depth of full resolution.  Depth32F is 26,5 MB – more SLC 24 MB M1 Pro.  Depth16 — 13 MB, and the format chooses `renderer.cpp:55–74`, I did not check it on Mac. Half R16F occupies 3,3 MB, its 2 — 0,2 MB this is the order of L2 (256 KB for M1 Pro [Philip Turner](https://github.com/philipturner/metal-benchmarks)). The view is almost unchanged if the 0 mipe is an exact copy of half depth.
- **Reprojection of the past AO and a quarter of pixels per frame.**
  - Diagram: half-resolution 2×2 deinterly, one of the four layers is considered per frame, the rest are taken from the story with depth check. Traceability is about four times cheaper (**score**), but AO is late on the 4 of the frame and flickers in layers when the camera moves.
  - I did not find any ready-made measurements of this scheme for AO; next: GTAO with a time filter.
  - Without object vectors, the shadow of a moving NPC on the wall will lag behind or be pulled by a plume. Cutting down on depth catches only disclosure.
- **The skip is even: the mechanism itself is already there, but it is stochastic.** `isSolved` stops the group after the first 4 samples if the largest change in the group is less 0,12. Threshold increases with number of samples: 0,1 + 0,005·n. On the open floor, it comes out: AO = 0 after 4 samples. But the first 4 samples per half-pixel are still random and far away (section about the constant part).
- **Classification of tiles**, which proves AO = 0 without random samples, my proposal, published analogue for AO I did not find.
  - Test: half-deep meep at radius scale to check that in the window 147 cm nothing protrudes above the tangential plane of the tile.
  - If you are a tile, the tile goes the usual way. If not, it is written 1,0, and through `dispatchIndirect`, such tiles do not run at all.
  - The test is conservative, so the view does not change; mistakes are only made in the direction of unnecessary work.
  - Price reference: −30 % in heavy passes at VRCS in DOOM.  AO is **score**, not a number transfer.
- ** G-buffer normal instead of 5 depth readings.**  `gbufNormal` has a normal with a normal map (`main.frag:461,468`). The hemisphere, tilted on the map detail, with a minimum radius of 50 cm, goes under the real surface and gives a false dimming at sliding corners. The gain is small: the four adjacent readings of the ±2 pixel are the centers of neighboring streams, they are almost always in the middle of the pixel L1. And "four readings in a pack" has already made the frame worse on 0,4–1,8 ms ([report](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)). Not first.
- **Temporary - after stable noise.** Once #897 failed at an early exit by a random subset, the decision `isSolved` under the temporary noise, it must be stable. For example, take it from the past AO frame or from the tile test above, rather than from the 4 samples of the current frame.

### Gaps
-  TSSAO and Stenciled SSAO acceleration numbers not reached: Wiley and ACM closed.
- Published "four pixels per frame" for AO measurements not found.
- How our TAA (clipping next door) will treat AO noise, changing frames, without measuring can not say: AO affects only ambient light.

## Noise and sampling: STBN, FAST, R2; how much can the number of samples be reduced with a small blur and TAA; will the mask, fitted under the filter, remove the blur passage

### Takeaway
According to published RMSE mask fitting to the filter (FAST), gives AO 4 sample error 31–38 % less white noise at the same filter. For noise that decreases as 1/√N, that's about half to three times fewer samples for the same error. A fixed mask can be put without temporary risk #897. Remove the blur completely mask will not allow: we have it also apscalite half resolution in full. Squeezing it down to a single 3×3 or 5×5 pass is real.

### Found in the sources (Cited Findings)
- **FAST (Donnelly, Wolfe, Bütepage, Valdés; EA SEED, I3D 2024).**
  - Samples are optimized for a given spatial and temporal filter; tested on AO, Wednesday march and dithering — [EA SEED](https://www.ea.com/seed/news/spatio-temporal-sampling), [article](https://media.contentapi.ea.com/content/dam/ea/seed/presentations/seed-id3-2024-spatio-temporal-sampling-paper.pdf).
  - AO by tracing 4 pixel sampling RMSE screenwise (figure. 4 articles):

    | Noise | frame 5×5 deep | Gauss σ = 1 |
    |---|---:|---:|
    | white-coloured | 0,02639 | 0,03428 |
    | STBN | 0,01945 | 0,02425 |
    | FAST framed 5×5 | **0,01811** | 0,02458 |
    | FAST gaussian 1,0 | 0,01883 | **0,02111** |
    | FAST framed 3×3 | 0,01924 | 0,02142 |

  - Wednesday march 1 step FAST bottom 5×5 and EMA (rice. 7):  EMA — RMSE 0,258 on the first frame, 0,045 on the 32 frame; EMA plus the 5×5 — 0,0253 on the first frame, 0,0104 per 32 frame.
  - Authors’ advice: where the small structure (smoke) or no spatial filter – noise under the binomial 3×3; optimize time under EMA better than under Gauss (blue noise in time).
  - Sizes: Textures of 128×128 in space and 64 in time; 64×64  128×128 is sufficient for most cases. With EMA with = 0,1, the effective number of samples rests approximately in the 19.
  - Limitation: Real edge-dependent filters, and FAST model is linear filter; this is put into future work. Tests go to EMA without reprojection and without clipping the story, that is, ideally more than the present TAA.
- **STBN (Wolfe, Morrical, Akenine-Möller, Ramamoorthi; EGSR 2022).**  blue noise masks in space and time.
  - In a volumetric render against independent 2D blue noise error is less 1,4 times FLIP and 1,8 times SSIM.  AO converges much better than other noises, but there is no table of numbers.
  - Target: 1–4 sample per pixel or less than one at lower resolution. Grab the 64×64×16 (64 KB).
  - TAA with such noise can work with less α, that is, with less delay.
  - [arXiv 2112.09629](https://arxiv.org/abs/2112.09629), [NVIDIA](https://research.nvidia.com/publication/2022-07_spatiotemporal-blue-noise-masks)
- **XeGTAO:** Hilbert + R2 procedurally (calculation of +7 % index, table cheaper). 2D  3D blue noise was also used by the authors; blue noise with shifts in frames gave temporary artifacts — [XeGTAO](https://github.com/GameTechDev/XeGTAO).
- **We have** white noise (`wangHashNoise`, pixel-free), IGN commented (`ssao.comp:249–250`). In the foggy mask IGN is motionless, step shift — `/steps` (`fog.frag:96–97`).  32 → 16 samples: −0,25 / −1,4 / −1,5 ms, view changes ([report](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)).

### Conclusions from what was found (Inferences)
- **Order without temporary risk:** white noise → still on frames mask FAST, adjusted to our blur, then 32 → 16 samples. My rice count. 4 FAST: −31 % RMSE against white noise at the frame and −38 % at Gauss, it is ≈2,1× and ≈2,6× in the samples with equal error. So the 16 of the masked samples should look as good as the current white noise 32  (**score**; FAST  AO measured by ray tracing, not our appraiser). The price is the same −0,25…−1,5 ms that are already intended for 16 samples. View: The grain will become smaller and smoother, but will remain tied to the screen, as it is now. Take the clip, where you can see whether the picture "floats" when you turn the camera.
- **Our turn is one scalar number `f0`** on the Hammersley set, so a scalar mask (STBN or FAST scalar).  FAST ’s caveat that transformations spoil the spectrum does not refer directly to the rotation of a fixed set: check only by clip.
- **Blue noise and deinterlys are incompatible directly.** The deinterleav requires the entire layer to have one rotation, which is a 2×2 or 4×4 period, not a single rotation blue noise. Option two: deinterly and 4×4 tile with 4×4 blur (HBAO+ and gl_ssao, cache benefit) or blue noise and depth mips (XeGTAO path, no deinterly). I would go the XeGTAO path: mips give cache, masks give noise quality.
- **Remove the blur passage?** No, he's also upscale. Really squeeze to one pass and / or consider it in half resolution, and the upscale in depth in 4 of the withdrawal move to the half-definition `ambient_light.frag`. Evaluation: part from 0,8–1,6 ms; the view changes at the edges, you need a clip of silhouettes.
- **Noise on the footage below TAA** masked FAST bottom EMA - Only after #897-a similar test  `flicker.py` flickering from 2 in step and comparison with the "truth", that is, the average of many turns.

### Gaps
- No published measurement of "how many samples can be taken" for screen-space AO with edge-dependent filter; FAST  STBN measured by AO trace.
- IGN  FAST and STBN are not compared.
- XeGTAO reject blue noiseeh STBN and FAST for him, but on different pipelines. There is no direct comparison.

## Fog: Wronski 2014, Hillaire 2015/2020, Unreal, epipolar sample min-max mips, re-projection of froxel grid stochastic shift of the march under TAA, analytics, low resolution – what permits and prices are published

### Takeaway
Published froxel grids cost 0,8–3 ms on 2013 consoles of the year. Their price is independent of screen resolution: 160×90×64 is 0,92 million cells, and our shadow mask makes ≈53 million shadow map samples in half resolution 3456×1918. Near-term steps without new: divide the `Fog-LUTs` label and measure, do not count the shadow mask when the map of the sun’s shadows is not drawn (at night, by code), and shorten the steps on short beams. Froxel grid is a big step: it changes the appearance (softer rays, plumes at flickering lights), but at the same time gives "lamps in the fog", which are not in the fog [chart-plan](../../../../docs/graphics-plan.md).

### Found in the sources (Cited Findings)
- **Wronski 2014 (Ubisoft, AC4 and the new console for the 2014 year of the generation).**
  -  160×90×64 or 160×90×128 volume on the platform; the price of almost all passes is not dependent on the screen resolution. Cells in 160×90×64 as many as the pixels in 720pBut the light is counted once per cell.
  - Range 50–128 m.
  - Price: only about 1,1 ms, in doubled resolution 1,6 ms; density and volume lighting - 0,43 ms, the remaining passes are less than 0,2 ms.
  - Compatible with any number of transparent layers. Volume fog greatly benefits from the employment of GPU and a small number of registers, so it is worth dividing into aisles.
  - A lowered shadow map was used. The best the author tried was a 1 sample with trembling frames and reprojection almost (all"the artifacts of the edges are gone"); in 3D re-projection is easier than in 2D.
  - The platform and preset in the text of the slides, which was extracted, was not named.
  - [slides](https://bartwronski.com/wp-content/uploads/2014/08/bwronski_volumetric_fog_siggraph2014.pdf)
- **Hillaire 2015 (Frostbite).**
  - By default, the 8×8 pixel tiles and the 64 depth layer are aligned along the 16×16 light pickup tiles. V-buffer — RGBA16F.
  - PS4, 900p, 64 layer, ms:

    | Tailah | material | scattering | accumulation | application | everything |
    |---|---:|---:|---:|---:|---:|
    | 8×8 | 0,45 | 2,00 | 0,40 | 0,10 | **2,95** |
    | 16×16 | 0,15 | 0,50 | 0,08 | 0,10 | **0,83** |

     8×8 scattering inside: 1,1 lamps, +0,5 sun, temporary +0,4 ms.
  - Temporary: one sample per frame with Halton trembling, one full-beam displacement, mixing 5 % (EMA).
  - Limitations: In strong extraction, underselection gives aliasing in motion; animated materials and moving sources leave plumes.
  - [slides](https://www.slideshare.net/slideshow/physically-based-and-unified-volumetric-rendering-in-frostbite/51840934), [course](https://advances.realtimerendering.com/s2015/index.html)
- **Unreal, Volumetric Fog.**
  - About 1 ms on PS4 on High; about 3 ms on GTX 970 on Epic, where there are more voxels in 8 times. Severe temporary reprojection, sub-voxel tremors per frame.
  - Fast-changing light (lantern, flash of shot) leaves plumes. The fog doesn't obscure itself.
  - [documentation Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-fog-in-unreal-engine)
  - According to unofficial copies of `BaseScalability.ini`: High — 16 pixels and 64 layer; upper shadow level – 8 pixels, 128 layers and `HistoryMissSupersampleCount=4` ([pastebin](https://pastebin.com/1M4GvTaU), [fashion Oblivion Remastered](https://www.nexusmods.com/oblivionremastered/mods/3585)). Source informal.
  - Without reprojection, the plume leaves, but strong froxel artifacts open — [forum UE](https://forums.unrealengine.com/t/spotlight-paints-artifacts-with-volumetric-fog/2747596).
- **Reprojection of froxels (dissertation, University of Gothenburg, year not set).** Clipping on dispersion directly according to froxels plus heuristics against flicker greatly reduces ghosting with a slight flicker; best of all, the six nearest froxels. Introduced in Frostbite with a "acceptable" price on consoles — [GUPEA](https://gupea.ub.gu.se/items/e05613c2-e1d4-48b0-b41e-c32f4b0ecbae), [job opening EA with the same topic](https://jobs.ea.com/en_US/careers/JobDetail/Master-Thesis-Intern/209444). Author and year not confirmed: the page is closed by protection from bots.
- **Hillaire 2020 (atmosphere, EGSR).**
  - No multidimensional LUT; scaling from iPhone 6s to PC by LUT resolution and number of steps — [EG](https://diglib.eg.org/handle/10.1111/cgf14050).
  - Permissions and Prices – **secondary-narrative**: Transparency 256×64, Multiple Scattering 32×32, sky-view 96×50;  aerial perspective in retelling and 32×32×32, and 32×32×16 – the data contradict each other. The entire chain ≈1 ms on iPhone 6s in Fortnite — [storytelling](https://jojo-lyu.notion.site/s2020-Scalable-Atmospheres-in-Unreal-Engine-6cbf50aae15f4701a4c01b589f63c2c1).
- **Epipolar sampling and min-max.** Yusov (Intel, GDC 2013; GPU Pro 5, "High Performance Outdoor Light Scattering Using Epipolar Sampling"): parameters allow you to change quality to speed;  Intel HD 5000 table with 1280×720 is available, but I did not see its numbers — [GDC Vault](https://gdcvault.com/play/1017716/Practical-Implementation-of-Light-Scattering), [GPU Pro 5](https://www.oreilly.com/library/view/gpu-pro-5/9781482208641/chapter-32.html). Chen etc. 2011: after the epipolar straightening, the line of the shadow map is a one-dimensional field of heights, on it a min-max tree is built — [MIT](https://groups.csail.mit.edu/graphics/mmvs/).
- **Stochastic shift march:** FAST — 1 march with noise to the frames of 5×5 and EMA, RMSE 0,0253 on the first frame and 0,0104 on the 32 frame ([article](https://media.contentapi.ea.com/content/dam/ea/seed/presentations/seed-id3-2024-spatio-temporal-sampling-paper.pdf)). STBN in volumetric rendering – 1,4 times less error on FLIP than in the 2D blue noise ([arXiv](https://arxiv.org/abs/2112.09629)).
- **Our code.**
  - We already have 160×90×64 grids for `None` and `VolumetricLQ`.  HQ two LUT 128×64×32 (`renderer.cpp:701–713`).
  - `fog_view_lut.comp` — 8192 stream, each 32 has a successive step with two entries per step.
  - `fog3d.comp` — 32 half-definition shadow map, `[[dont_unroll]]`; the turn of the winning cycle did not give.
  - The shadow map is cleared each frame, and drawn only if `mainLight().dir().y > Camera::minShadowY` (`renderer.cpp:2309–2314`). The mask of fog is always considered.
  - `shader/sky/shadow_downsample.comp`  `CMakeLists.txt` is not going to.
  - The Epipolar Path (`fog_epipolar*.comp`) works only with the VSM;  Mac for these kernels the flow limit is lower 1024.
  - Prices: Fog-LUTs 2,01 / 1,73 / 1,21 / 1,22 ms (market forest, interior, night harbour,) Fog 0,54–0,68 ms ([report](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)).

### Conclusions from what was found (Inferences)
- **Ranked list for fog.** Numbers for M1 Pro - Estimates.

| # | What | Input | Published | Can be returned from 1,2–2 ms (+0,6 Fog) | View and reception |
|---|---|---|---|---|---|
| 0 | Separate the mark `Fog-LUTs` on "view LUT"Shadow "mask and" remove both through `JIVAT_GPU_SKIP` | — | — | 0, but without it, it's all down | — |
| 1 | Not count `fog3d.comp`, when the map of the shadows of the sun is not drawn (at night code: `dir().y <= minShadowY`), and write a permanent mask | what is | — | **score:** night-time.  1,21–1,22 ms threshold in interior and night harbor is similar to "mask + LUT on an empty map". For the interior, first check whether there is a map of shadows | the cleaned map gives all 32 samples one answer, so that the frame is the same as the pixel; check out |
| 2 | Number of steps of the mask by beam length (`distZ`): short beam in the room → 4–8 steps, the remaining bits are copied | what is | — | **score:** −0,2…−0,5 ms in interior and woodland | short-light scattering; couple of shots and clip at the entrance to the house |
| 3 | Lower shadow map for fog (Wronski) for example 512² from 2048² | shadow-card | Wronski: all fog 1,1 ms | **score:** −0,2…−0,6 ms in the market, if the emphasis in the cache of the shadow card | softer; leaf-light |
| 4 | View LUT less (64×32×32 or 32×32×32, like AP in Hillaire) or align across the sun and the world and update in pieces every few frames: the atmosphere is spherically symmetrical, `scatteringValues` depends only on the height | LUT transparency and multiple scattering | AP ≈32×32×32, the entire atmosphere ≈1 ms on iPhone 6s (secondary source) | **score:** share LUT. Dispatch has few flows, and steps they are in chain, so fewer columns are faster; the winning will only give updates in pieces |  Mie halo near the sun may "have a step"; sunrise-sunset |
| 5 | 16 mask steps with shifted frames under TAA (FAST or STBN instead of fixed IGN) | history TAA | Frostbite: 1 screen-off + 5 % EMA; FAST: 1 step + 5×5 | **score:** −0,3…−0,8 ms. in the market and in the forest | risk #897: flickering at the edges of the rays; sunset clip, `flicker.py` |
| 6 | Froxel grid (Wronski, Frostbite, UE) first only for the sun, then with lamps from clusters | shadow map, LUT atmosphere, list of lamps | 0,83 ms (16×16×64, PS4 900p) … 2,95 ms (8×8×64); 1,1 ms (160×90×64); ≈1 ms UE High on PS4 | **score:** all fog 0,6–1,2 ms instead of 1,8–2,6 → −0,8…−1,5 ms, plus fog lamps and fog for transparent lighting | **shift:** rays softer on 8–16 px, plumes at flickering torches (Frostbite, UE). Reprojection in froxels and clipping on dispersion is needed; flashlight |
| 7 | Epipolar path (already in the engine, only with the VSM) | VSM | Yusov: I didn't find any numbers | vaguely | sunshine;  Mac for kernels low flow limit - not for Mac now |
| 8 | Min-max mime (Chen 2011) | epipolar | I didn't find any numbers | vaguely | large infrastructure for one source; I don't recommend it |

- **Why Froxels Are Cheaper at Our Resolution.** Shadow mask scales with screen: 1,66 million half-pixels × 32 sample ≈ 53 million.  160×90×64 — 0,92 million samples (57 times less), and application – one trilinear reading per pixel instead of scanning series of bits. The larger the screen, the more profitable the grid.  Wronski and UE have this rightly called resolution independence.
- **Analytical fog** it only saves where there are no shadows. In our HQ, shadows and LUT are expensive, so analytics is a fallback for `LQ` and the far layers, not a replacement HQ. I did not look for published prices in detail; Wronski in the past generation of consoles, "analytical" fog was the norm.
- **`fog3d_hq.frag` half-permit** (report point) remains a separate lever on 0,6 ms with the risk of halos on the silhouettes; with froxels, this passage disappears.

### Gaps
-  Hillaire 2020 performance tables from the article itself I didn’t read: PDF is bigger than 10 MB, EG digital library answered 403. There is only a secondary retelling with a contradiction in size AP.
-  Yusov 2013 and Chen 2011 did not find the price GDC Vault and book closed.
- The platform in the Wronski slides is not named in the extracted text, and "1,1 ms" is given without preset.
- Published prices of froxel fog on Apple GPU not found.
- How Mac draws a shadow map in the "interior" of the bench, the code did not establish.  1 for the interior must be checked.

## New and unexpected 2023–2026: stochastic filtering of textures, neural networks and small MLP for AO, Gaussian and frequency approaches, adaptive shading frequency in compute, queue compression

### Takeaway
Three things are applicable: the visibility mask (2023, already in EEVEE and Bevy), FAST (I3D 2024) and  VRS in compute (DOOM:  Dark Ages, 2026, about −30 % in heavy passes). Stochastic Texture Filtering (I3D 2024) is weak. On neural network AO fresh work with the price was not found; I did not find Gaussian and frequency methods for AO and fog.

### Found in the sources (Cited Findings)
- **Stochastic texture filtering** (Pharr, Wronski, Salvi, Fajardo; I3D 2024, best article:)quality of conventional filtering when render acceleration is 1,60 times for trilinear and 2,77 for tricubic; small-sided error — [NVIDIA](https://research.nvidia.com/labs/rtr/publication/pharr2024stochtex), [arXiv](https://arxiv.org/abs/2407.06107v1).
- **NNAO** (Holden, 2016): after switching to a spiral sample, as in SAO, the time fell more than half, to ≈1,5 ms; GPU and permission is not named — [writer](https://theorangeduck.com/page/neural-network-ambient-occlusion).
- **MLP baking AO** (EG 2017, short-story) — [EG](https://diglib.eg.org/handle/10.2312/egsh20171003). **Eidos-Montréal**: MLP normal and depth in shader, no time numbers — [blog](https://www.eidosmontreal.com/news/adventures-in-machine-learning-with-real-time-rendering/).
- **Variable Rate Compute Shaders**, DOOM: The Dark Ages, April 2026: ≈1–2 ms GPU, ≈30 % in heavy passages — [Microsoft](https://developer.microsoft.com/en-us/games/articles/2026/04/variable-rate-compute-shaders-doom-the-dark-ages/).
- **Stenciled SSAO** (ICCMT 2024) — severance AO ([ACM](https://dl.acm.org/doi/10.1145/3675249.3675305)). **Stereo-aware SSAO** (IEEE CG&A, 2025): Expensive calculation only "for discordant" pixels, for VR — [DOI](https://doi.org/10.1109/mcg.2025.3560155).

### Conclusions from what was found (Inferences)
- **Stochastic filtration** could replace the LUT trilinear readings in `fog3d_hq.frag` with a single point sample with a trembling underside TAA. But there's only a few readings per pixel, and the risk of grain is the same as that of a grain #897. Low priority.
- **Neural network for AO** it won’t pay off: published ≈1,5 ms without the named GPU is no better than XeGTAO, and for Metal you would have to write the network output in a shader.
- **VRCS** — published support for the idea of classifying SSAO tiles and fog with queue compression through `dispatchIndirect`, which is already in the engine.

### Gaps
- Work 2024–2026 neuromeasured-AO orbital MLP for AO found out.
- Gaussian and frequency approaches to AO and fog for rasterization did not find.
- Details of the mechanics of VRCS (classification, filling of missed pixels) article Microsoft does not give.
- Slides INSIDE (Playdead, GDC 2016: fog with march, dithering, etc. TAA) closed in GDC Vault, their numbers are not enough — [GDC Vault](https://gdcvault.com/play/1023783/Low-Complexity-High-Fidelity-INSIDE).

## What Attacks the Permanent Part of Our SSAO – The Price That Doesn’t Go Off With Sample Number

### Takeaway
The code for the "constant" part is not the arithmetic of the cycle, but the first 4 samples that always go. Each of them lies in 50–147 cm from the point, that is, close to hundreds of pixels, and with a white turn per pixel. Neighboring SIMD group streams read different cache lines. This explains why 16 samples yielded almost nothing instead of 32, and why wood with interiors is three times more expensive than the market. It is hit by the mips and half depth, deinterleav and conservative classification of tiles, not the normal of the G-buffer. The hypothesis is tested by three cheap experiments.

### Found in the sources (Cited Findings)
- **Our code.**
  - Samples start with `r = 0.5`, i.e. with 50 cm (`ssao.comp:139–141, 151`).
  - The `i` iteration takes the `i0*8 + i` sample: each iteration covers the entire radius range (`ssao.comp:145–147`).
  - `isSolved` — 3 barrier and atoms on iteration, cycle goes all `shMaxSteps` = 8 iterations without iterations `break` (`ssao.comp:260–274`).
  -  `wangHash` noise is pixel-independent and stationary (`ssao.comp:250`).
- **Our measurements.**
  - 16 sample instead of 32: −0,25 / −1,4 / −1,5 ms at tracing 3,1 / 5,1 / 5,5 ms.
  - The direction table and one barrier yielded nothing (4,85 → 4,82 ms).
  - The grid packing gave −0,33…−0,76 ms, and the 8-bit grid 3328 → 1792 bytes gave nothing.
  - "Four readings in a pack" worsened the frame on 0,4–1,8 ms.
  -  compute: ALU 59 %, 17 % sample, employment 28 %.
  - [report](../../../../reports/engine/2026-11-07-shader-optimisation/README.md)
- **M1 Pro:** cache string 128 B, L1 8 KB data on the core, L2 256 KB SLC 24 MB, total memory ≈60 KB per core, 384–3072 stream per core — [Philip Turner](https://github.com/philipturner/metal-benchmarks).
- **Deinterleav in its purest form:**  AO 2,86 x is faster at the same sample — [gl_ssao](https://github.com/nvpro-samples/gl_ssao). ASSAO on mips and deinterleav: the radius does not affect the price — [Intel](https://www.intel.com/content/www/us/en/developer/articles/technical/adaptive-screen-space-ambient-occlusion.html).
- **Normal:** XeGTAO he advises to give normal, but can do without them; the depth normal generator is incompatible with the 16-bit depth ([XeGTAO](https://github.com/GameTechDev/XeGTAO)). HBAO+ he advises to start without normal ([NVIDIA](https://archive.docs.nvidia.com/gameworks/content/gameworkslibrary/visualfx/hbao/product.html)). ASSAO: normals are more expensive and slightly different in appearance ([Intel](https://www.intel.com/content/www/us/en/developer/articles/technical/adaptive-screen-space-ambient-occlusion.html)).

### Conclusions from what was found (Inferences)
- **Why 16 Samples Have Not Helped Much** (code-reading). Early output is grouped: if the largest change after 4 is less than 0,12, the group stops. On the open floor, it does, so many tiles don't reach 16 samples, and the ceiling 32 → 16 doesn't touch them. The "permanent" is the price of the first iteration on all 1,66 million half-pixels: 6,6 million distant random readings.
- **Top Traffic Estimate** ()estimation: if each such reading pulls its string 128 B, it is ≈0,85 GB per frame, or ≈4 ms at 200 GB/s, which receives the report. Even a quarter of misses - about 1 ms. Arithmetic before the cycle (`reconstructNormal`, tangential basis, hash) is smaller in volume, and its reduction has not yielded results.
- **What attacks the constant part, downward (estimates):**
  1. Half linear depth plus mips where the mip is selected along the radius in pixels. Samples in 50–147 cm on a small mipe fall into L1 and L2. Almost does not change the appearance with the correct displacement of the mip: XeGTAO is 3,15, below 2 the detail is lost.
  2.  2×2 or 4×4 Deinterly: Neighbors in SIMD group read neighboring Texels. Changes the noise pattern (noise section).
  3. Conservative classification of tiles "AO = 0" by depth meep and `dispatchIndirect`. Empty tiles do not make any samples or zero total memory. The species doesn't change.
  4. Early output for all celestial groups to `reconstructNormal`: now `valid` of the celestial stream is still restoring normal. Little; the only gain is a large portion of the sky.
  5. Normal from `gbufNormal`: the least, and its materials have a map of normals section (about replacement and thinning).
- **Blurring: the permanent part is easily removed and up to the pixel is accurate.**
  - `ssao.comp` purport `1 − occlusion`eh `ambient_light.frag` multiplied by it (`color *= ao`,lines 130 and 132).
  - Early `ssaoMax < 0.001` blur output only works on all-black tiles. This is the sky: it has `0/0` → NaN, and NaN when written in R8 becomes 0 by the rules Vulkan;  Metal probably did the same thing - didn't check it out.
  - The flat tiles with visibility 1,0 – and the average shadow of all 0,3 from 255 – pass both aisles of blur completely, and the depth for them is read before the solution.
  - Edit: First read only AO halo and count min and max; if everything is ≥ 1,0 or sky, write 1,0 and go out; read depth only for uneven tiles.
  - A double-sided constant-value filter gives the same value, so the frame will match to a pixel. The difference between the market (0,8 ms) and the forest and interior (1,6 ms) is similar to the fraction of the sky that is already coming out early. **Evaluation:** −0,3…−1,0 ms.
- **Accompanying find by code, untested - race to `isSolved`.** After the third barrier, each stream reads `vCnt`. Next call writes `vCnt = 0` to first barrier. A fast SIMD group can reset the counter until the second of the two has read it. Then the second one decides "ready" and stops earlier. Possible consequence: 8×4 blocks with fewer samples. Treated with a barrier before reset or separate counters according to parity iteration.
- **Three experiments to test the hypothesis of the emphasis "on the cache of the first iteration"** (each - editing a constant or string, measuring A B B A in the market, in the forest and in the interior):
  - E0 — enable debugging output `smp`/`dbg` (`ssao.comp:282–285`) and remove histogram of the number of samples per frame;
  - E1 — `numIter = 1`, exactly 4 sample, and separately 0 sample: gives the half cost and price of the first iteration;
  - E2 — leave all the arithmetic, but read the depth at the center point (`at1.xy = inPos`). If the tracing is sharply cheaper - emphasis on memory and 1–3 points are correct; if not, focus on registers and ALU, and then the main move is to rewrite the appraiser on the visibility mask without shared memory.

### Gaps
- There are no texture cache counters for SSAO: the 0 step did not remove them. Registers and employment by shader - too: a rough `maxTotalThreadsPerThreadgroup` test showed 1024 for SSAO.
- 8-the bit grid did not give a win - therefore, the common memory is no longer the main limiter of employment. What limits it to 28 %, without Xcode meters can not be installed.
- Which depth format is selected on Mac (D16, D24 or D32F) is not specified by the code. It depends on whether the depth is in SLC.
