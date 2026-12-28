# Accumulation of SSAO by personnel: a study, 2026-11-08

 1 "Step: Next Steps" [`docs/performance.md`](../../../docs/performance.md#next-steps). This is a study before the first attempt: it's not like the project has done. A general overview of AO and fog - in [note on AO and fog](../2026-11-08-frame-waits/research/modern_ao_fog.md). Here is only what is needed for accumulation: how others do it, what our engine knows and how to accept the result.

**Outcome.** Accumulation is possible. Others’ experience boils down to four rules: their own AO history at half resolution, around 8 samples per frame, narrow history clamping around current AO, and no early random sample yields.  Mac 8 samples are saved instead of 32  0,8 / 2,4 / 1,7 ms (market/forest/interior, etc. −22 / −38 / −41 %,)minus the price of history pass. In the woods and interiors, the "goal of a" third is achievable, in the market - about 20 %: there more than half the price of SSAO give a copy of depth and blurring. There are two risks: a bias in our estimate with a small number of samples and a AO plume with NPC, because we don't have vectors of object motion. The first is decided by evaluating without a grid of directions (sections " 1"Step "and Grid-free Assessment"). With 2026-11-09 story in game (Section "History"): view at rest within 0,004 from `main`, flickering clips like `main`, trace on Ryzen cheaper on 33–61 %. The train for NPC judged by the user on the clip 5.

## Goal and acceptance

- **Goal:** SSAO  Mac (copy depth, trace, history, blur) is cheaper than current 3,6 / 6,2 / 4,1 ms (market/forest/interior) by a third in the forest and interior and by 15 % in the market, with the same resting view. The market is lower due to the sample: there the main price is not given by samples.
- **The view at rest:**
  -  AO average "in AO"(only [`ao-view.patch`](../2026-11-08-ssao-deinterleave/probes/ao-view.patch) sample) after convergence within 0,01 from `main`;
  - difference, increased by 12 times, is grain without contours, blocks and stripes.
- **The view in motion:** clips [`ssao-clips.bench`](../../../scripts/bench/ssao-clips.bench). Sharpness not less than 0,98 of `main`. The difference in neighboring frames (flickering) is no more than 1,05 from `main` on clips with a still camera.
- **schleife:** A new clip in which NPC goes along the wall and under the canopy, and the camera is standing, then turning. Contact shadow plume judges the user with the eye: there is no reliable metric.
- **View is taken by the user on the clip**, number, only the fence.

## How other projects do it

| Whoa | History | Selectives over-the-frame | Reproofing | Rejection of history | Cost |
|---|---|---|---|---|---|
| UE 4.26, GTAO | after the spatial filter, up to the apsemple | 2 angle × 4–20 steps, pattern of 24 frames | cell-wise; speed, if the pixel is writing it |  `AO ± 0,1` clip around the current one, with a shift of more than 1 % of the screen per frame, the story is not taken; frame-up 0,1 | drop out |
| Unity HDRP, GTAO |  RGBA8: AO, depth, length of vector | 1 direction, 8–32 step, pattern of 24 frames | vector-wire; without them, the accumulation is turned off |  min/max 3×3 clamp of blurred AO, share of 0,85–0,95 history, depth test, speed | ≈1,75 ms at third-party measurement (RTX 3060 laptop 1080p, 64 sample) |
| Unity URP, GTAO (preview 2026) | own, counter to 20 frames | — | vectorly | depth [0,5; 2] or going behind the screen - reset;  3×3 ± 0,05 clamp weakens where the pixel is knocked out of the neighbors | drop out |
| SOMA (2014) | half-permission | 16 | **camera-only**, like us | the weight of the new frame increases with the difference of positions and **difference AO**; it only works if both of them work AO already blurred (5×5 before and after) | 1,1 miss, all together, 1080p, AMD 5870 |
| Bitsquid (2015) | own | 8, Halton | cell-wise | depth; "bit of movement" in the depth buffer: taps on moving objects reduce the weight of the story (the idea of Rise of the depth Tomb Raider) | target 1–1,5 ms on Xbox One |
| TSSAO (2010) | own | 32 → 8 accumulate | — | distances to the same sample | 23 → 45 FPS against SSAO  32 |
| XeGTAO, Bevy, classical SSAO UE | no, no, no, no noise TAA | 8–18 | — | — | XeGTAO: the time variance must be kept low, otherwise TAA takes noise for a part |

Sources: UE 4.26 source mirror (code under EULA Epic, we do not transfer to the repository, we take only)ideas, open source HDRP and URP in the [Unity-Technologies/Graphics](https://github.com/Unity-Technologies/Graphics), [SOMA](https://frictionalgames.com/?p=1267), [Bitsquid](https://bitsquid.blogspot.com/2015/09/temporal-reprojection-and-sao.html), [ Scherzer review. 2011](https://cse.hkust.edu.hk/~psander/docs/tempco.pdf), [XeGTAO](https://github.com/GameTechDev/XeGTAO), [Bevy](https://github.com/bevyengine/bevy/blob/main/crates/bevy_pbr/src/ssao/ssao.wesl), [Wronski 2014](https://bartwronski.com/2014/04/27/temporal-supersampling-pt-2-ssao-demonstration/).

**The traps that others call themselves:**
- **Revealing the background.** The depth is held next to AO and the depth ratio is compared.
- **Moving shielding object over a fixed surface.** The depth test does not see it: the surface did not move. Help narrow clamp (UE), blurred difference AO (SOMA) or marking moving objects (Bitsquid, ROTTR).
- **Flickering from clamp on noisy signal.** All three open implementations are AO -clamped after a spatial filter. URP it weakens the clamp where the pixel is knocked out of the neighbors.
- **Camera change and teleport** throw off history.
- **Early exit with noise changing in staff**, nowhere described.  GTAO has no early exit. Our failure #897 ([analysis](../../render-features/2026-11-04-lamp-pcss/step-2d-why.md)) explains why: the random sample output is one way wrong, the missed block always gives light. It is a noise, not a noise, and it does not average.

## Our engine's capabilities

Code, no launches:

- **Nonlinear assessment.** Directions are laid out on the octahedral grid 5×5 in the total memory. The maximum weight of the hits is stored in the cell, the result — `occlusionAll / (occlusionAll + ячейки только с промахами)` (`shader/ssao/ssao.comp`). Therefore, four frames of 8 A sample is not the same as a single frame from 32: average of the HR assessment from the 8 the sample may be offset from the estimate of 32. **That's the first thing to measure.**
- **The samples are already divided into fours.** Iteration k sample {k, k+8, k+16, k+24} from the Hammersley set on 32. The f frame can read iterations of `2(f mod 4)` and `2(f mod 4)+1`: the 4 frame will pass exactly the same set that is now in one.
- **Turning to pixel is still:** `wangHashNoise(fragCoord, 0)`. The SSAO shader does not receive the frame number. `taaFrame`  `SceneDesc` is filled only in the experiment with lamp shadows, so the frame number is needed in push constants.
- **The past view-proj is only available on CPU** (`taa.reproject`  `taa_resolve` and `motion_camera`), it must be passed to the new pass. No vectors of movement of objects: step 1b [schedule](../../../docs/graphics-plan.md) done.
- **History:**  TAA has a full-size RGBA16F pair ping-pong. There is no half history with ping-pong in the renderer, templates - `usesImage2d` and recycle when changing the size. Reset the history of TAA – on a camera change, jumping more than 5 m or 30°, changing the world, resize and on the command of the test bench. The new pass must be dropped by the same signals.
- **Where's AO in the shot:** SSAO → full sized blurring → `ambient_light.frag` multiplies only ambient light by AO → TAA much later. Your story will stand between tracing and blurring, in half resolution.
- ** Mac SSAO is turned off by default:** `zCloudShadowScale` it is only enabled on a discrete graphics card, and Metal reports on the built-in graphics card. On the test bench, it's on `Gothic.ini`. For players on Mac, the winnings will only appear if SSAO becomes default; it's a separate solution.

## Sample: How much less sample costs

Mac M1 Pro, 3456×1918, `main` after #1007. Assemblies differ only in the number of samples, the layout by radii is the same, the early output is the same. Time - `SSAO-depth | SSAO | SSAO-blur`, ms.

Series on 8 launches in order A B C D A D C B, two for assembly, the time is the average of two.

| Samples | Market | Forest | Interior | Scene, MS (market/forest/interior) |
|---|---|---|---|---|
| 32 (`main`) | 3,58 | 6,22 | 4,14 | 14,8 / 18,0 / 14,9 |
| 16 | 3,17 | 5,11 | 3,34 | 14,3 / 17,3 / 14,3 |
| 8 | 2,80 (−22 %) | 3,84 (−38 %) | 2,45 (−41 %) | 14,2 / 16,6 / 13,4 |
| 4 | 2,51 | 3,21 | 2,06 | 13,9 / 16,2 / 13,2 |

The spread of one build between launches - up to 0,15 ms. What do you see:
- **8 samples save 0,8 / 2,4 / 1,7 ms** on SSAO and almost as much on the frame. The early exit is still working here. Without it, 8 samples will cost a little more, but on 8 it will cut almost nothing.
- **Lower border high:** even 4 samples cost 2,1–3,2 ms. This is a copy of depth, a blur with an apsemble and the tracing of 4 samples itself. In the market more than half of the price of SSAO is not a sample, so the accumulation there is a third not to take.
- The passage of history will add its own: reading and writing half the texture, about 0,1–0,3 ms on the experience of TAA, it must be measured.

##  1 Step: Setting the Score (2026-11-09)

Sample without history and without game editing: the shader in one frame counts several independent estimates and displays their average. It is to this average that history would converge with a still camera. Option generator - [`bias/variant.py`](bias/variant.py), pictures " AO only" on Ryzen, `ryzen-shots.bench`, 800×600. The sky and the distance (in "only AO" they are black) are excluded from the average.

| Variant | Forest | harbor | island | Market | Market, teleport |
|---|---|---|---|---|---|
| 0. `main` (32 sampling, early exit) | 0,591 | 0,869 | 0,983 | 0,936 | 0,933 |
| 1. 32 pre-exit sampling | −0,014 | −0,008 | −0,001 | −0,005 | −0,005 |
| 2.  4 average of 8 scores (4 cycle) | **+0,016** | +0,001 | −0,001 | −0,002 | −0,002 |
| 3.  4 of rotation × 4 (rotation changes) | **+0,016** | +0,001 | −0,001 | −0,002 | −0,002 |
| 4.  2 average of 16 scores (2 cycle) | −0,002 | +0,000 | −0,001 | −0,000 | −0,000 |
| 5. without grid directions, 32 sample | **+0,048** | **+0,030** | **+0,015** | **+0,026** | **+0,027** |

 0 is the average AO (1 is light without shading), the rest are the difference with it.

- **The grid gives you a shift.** On equal terms (no early output) 4 × 8 is lighter than 32 on 0,030 in the forest 0,009 at the harbor and 0,002 at the market. The contact shadow under the fern weakens the most ([snapshot](bias/forest-ao.jpg): top left `main`, right at the top of 4 × 8, left at the bottom of 2 × 16, right at the bottom without a grid). Turning changes nothing (2 and 3 lines), so it is offset, not noise. Reason: a cell with at least one hit is considered closed whole, and in 32 samples, the average 1,3 of the sample falls into the cell, in 8 - less than one.
- **The early release of `main` also brightens**, on 0,014 (woodland 1), for the same reason as in #897: Missed obscuring object gives light.
- **16 framewise `main`** everywhere 0,002. This is a coincidence of two biases: 2 × 16 is lighter than 32 without 0,012 output, and the early output lightens by about the same amount.
- **Without a grid, the score is linear** by the amount of hits and misses, and the accumulation of amounts by personnel is exactly equal to one frame from 32. But the view is different: lighter on 0,015–0,048, contact shadows are noticeably weaker ([harbor](bias/harbour-ao.jpg)).

**What does this mean for the way.** Simple 8 sampling does not pass acceptance in the forest. Pathways, according to the data:

1. **16 sample per frame, cycle of 2 frames.** The view of rest coincides with `main`. Less gain: on sample price 16 samples save 0,4 / 1,1 / 0,8 ms (market/forest/interior), minus pass history. The "third goal" is not achieved anywhere.
2. **New assessment without grid**, with weights matched to the current form. Accumulation is accurate, sampling is cheaper: no shared memory. But this is a new look, it is taken by the user on the clip, and it changes SSAO without accumulation.
3. **To dig into history the grid itself**: 25  4 bit and miss mask cells – 128 bits per texel, RGBA32UI half-size, about 26 MB paired by Mac. Coincides with `main` exactly when the camera is stationary, but the window from the 4 frames requires you to store the contribution of each frame separately or reset the grid, which makes the view blink with a period 4. Difficult and expensive in memory.

The price of 1 and 5 variants could not be removed without early Mac release Mac was loaded with other sessions all day (load above 170), the series waited for 6 hours to be quiet. Repeat the Mac when it is free.

## Grade without grid (2026-11-09)

The user chose the 2 path: an evaluation without a grid of directions, selected for the current view. Without a grid, AO is the ratio of two sums across samples: `H` (hit weight) and `M` (missing number). The amounts are linear, so they can be saved in the history of personnel and take the relationship after accumulation. Then the accumulation of 4 frame on 8 samples is exactly equal to one frame from the 32.

**Selection.** Two sample assemblies (6 and 7 [`variant.py`](bias/variant.py) modes) display the share of hits and the average weight of the hit, the third - `main`, all without blurring: the curve is nonlinear, it must be applied to each texel before blurring. Samples from samples and `main` are the same, so you can compare Texel with Texel. Five-seat selection Ryzen:

| Curve | Worst average | Mean square difference (window 5×5) |
|---|---|---|
| `H / (H + M)` | 0,026–0,048 | 0,044–0,065 |
| `1,3·H / (1,3·H + M)` — hitting weighs in 1,3 times more | **0,008** | **0,044–0,053** |
| two parameters: the weight of the hit `k` and the degree of the share of misses | 0,003 | 0,044–0,070 |

The two-parametric curve is closer along the average, but further along the texels. Take a simple one, `k = 1,3`. The best `k` — 1,25 (forest), 1,35 (harbour), 1,55 (market). The island is almost not shaded and the choice does not affect.

**Blurr check** (8, 32 sample mode without early output – what the cycle of 4 frames on the sample will converge 8). The average " AO only" without the sky, the difference with the `main`:

| | Forest | harbor | island | Market | Market, teleport |
|---|---|---|---|---|---|
| netless, `k = 1,3` | −0,004 | +0,004 | +0,003 | +0,008 | +0,009 |

 0,01 threshold is held everywhere. Images of "`main` | without grid": [forest](bias/forest-nogrid.jpg), [market](bias/market-nogrid.jpg), [harbor](bias/harbour-nogrid.jpg). Eyes on me:
- general tone is the same, grains are smaller: there are no jumps from cell to cell;
- contact shadows at the feet of the table, lantern and legs of the NPC in place, but slightly weaker;
- shadow from the leaf of the fern lying on the ground, is noticeably weaker: this is the largest difference;
- the sky is white, the `main` is black (`0/0`). This is not visible in the frame, the AO sky is not used; in this book, the sky will remain as if `main`.

The price of the valuation without a grid on Mac has yet to be removed: Mac was busy. Waiting is cheaper than `main` per sample: no shared memory and cell packaging.

## History (2026-11-09)

The user took the form of a rating without a grid at rest and asked to build a story. Implementation (`shader/ssao/ssao.comp`, `Renderer::prepareSSAO`):

- **Samples.** The frame traces 8 from 32: iterations of `2k` and `2k+1`, where `k` is the cycle phase of 4 frames. The turn on the texel is the same and stationary, so the Texel cycle passes the same 32 direction as before in one frame. The phase shifts along the 2×2 block: each block in each frame traces all four quarters of the set. There is no early exit except the sky.
- **Evaluation.** Frame sums are the weight of `H` hits and the number of `M` misses divided by 8. The sample behind the screen is considered zero, not out of the norm. AO = `1,3·H / (1,3·H + M)` post-accumulation.
- **History.** Two textures of RGBA16F half size in turn: `H`, `M`, linear depth, number of frames. The proportion of new frame is `1/n` to 8 frames, then 1/8.
- **Transfer.**  `Taa::reprojection` matrix over the camera without biasing TAA, with this frame at both ends as the TAA. SSAO he thinks it is his own, so the story works without it TAA. Disclaimer: Point by screen or depth differs more than 10 %.
- **Clamp.** AO the story is kept in the 3×3 range of the neighbors of this frame ± 0,1. History is not reset, but tightened: the amount of `1,3·H + M` is saved, the share changes.
- **Reset.** Change of camera, jump more than 5 m or 30° (TAA rule), change of world, command test bench `resetTemporal`, change of size, frame without SSAO.
- **Push.** Transfer matrix, frame number, reset flag - 80 byte. The shader projection takes from the scene buffer (`scene.project`, with the same displacement TAA), otherwise push would grow beyond 128 bytes. 128 byte - limit of DX12 and parts Vulkan.

**Three mistakes of the first version**, photo-snapshot:

1. **Pulse of the whole frame in the interior.** The difference in neighboring frames on the candle clip grew by 1,49 times: the brightness of the frame jumped 19,8 / 19,4 through the frame. The clip is written with a 30 frame/s frequency when playing around 60, so this is the 4 period, that is, the sampling cycle. The fourth set in the texel has its average, and the share of 1/8 does not extinguish them until the end. The 2×2 block phase has removed it (1,49 → 1,00).
2. **The clamp dropped history.** In eight noisy samples, the range of neighbors was often below history, Texel remained with one frame, and the score on 8 samples was lighter. Pull-up instead of reset.
3. **Norm for screen sampling.** The frame, which part of the samples went over the edge of the screen, weighed as full. The ground below the forest frame came out brighter on 0,011. Control — the same story, but all 32 samples in each frame (`cycle = 1`) — matched the sample, and this indicated a set breakdown.

**The view at rest** (the average is " AO only" without the sky, the difference is `main`;  Ryzen images after 16 steps test bench with fresh history):

| | Forest | harbor | island | Market | The first shot after the teleport |
|---|---|---|---|---|---|
| first-hand | +0,018 | +0,004 | +0,000 | +0,004 | +0,003 |
| final | **−0,001** | +0,002 | +0,000 | +0,004 | +0,004 |

 0,01 threshold is held everywhere. There is no history on the market after teleport: this is the first frame, and AO there is 8 samples of one frame. Without TAA, the difference is the same: the shift of TAA does not affect the species. Photos of "`main` | history": [forest](history/forest-ao.jpg), [market](history/market-ao.jpg).

**Clips** `ssao-clips.bench`  Ryzen, 1920×1080, versus `main`:

| clip | Sharpness | Difference between neighbouring staff |
|---|---|---|
| market, camera after hero | 1,00 | 1,00 |
| roof-turn | 1,00 | 1,00 |
| forest-road | 1,02 | 1,00 |
| harbor-house | 1,00 | 1,00 |
| crooked-off-shop () | 1,00 | 1,00 |

New video 5: the hero goes along the facade of the bench past the counter, the camera first stands, then turns behind him. The plume judges the user with the eye, according to the "clip only AO".

**Cost.**

Ryzen, RTX 3080, Vulkan, graphics card timers (`JIVAT_GPU_PASSES=1`), four h m m h, spread between runs of one assembly ≤ 0,01 ms:

| ms | Market | Forest | Interior |
|---|---|---|---|
| trace `main` | 0,12 | 0,19 | 0,18 |
| history-tracking | 0,08 (−33 %) | 0,08 (−58 %) | 0,07 (−61 %) |
| blurring, a copy of depth | changeless (0,11–0,13) | | |

Mac M1 Pro, 3456×1918, series A B B A, `SSAO-depth | SSAO | SSAO-blur`. Mac the whole evening was loaded with other sessions (load 50–230), `main` swam from 6,9 to 8,9 ms in the forest, so numbers are only a guide:

| ms | Market | Forest | Interior |
|---|---|---|---|
| `main` in this series | 3,71 | 7,89 | 5,16 |
| `main` quiet Mac (sample 2026-11-08) | 3,58 | 6,22 | 4,14 |
| history | 3,32 | 4,57 | 3,16 |

Against Quiet `main`, winning around 0,3 / 1,7 / 1,0 ms, or −7 / −27 / −24 %.  8 samples with early output promised 2,80 / 3,84 / 2,45 ms, that is, the history and rejection of early output are still about 0,5–0,7 ms. The goal of "third" on Ryzen trace is made in the forest and interior. On Mac, it must be confirmed by a series on a quiet machine. The market, as predicted by the test, wins little: there the main price is given by a copy of depth and blurring.

**Disable switch:** `JIVAT_SSAO_HISTORY=0` — all 32 samples in each frame, with no history. Same view (this is a variant of 8 test), the price is the same.

## Approach

Step by step, each with his own acceptance:

1. **Displacement of the score, without game editing.** The sample assembly counts AO from 8 samples with a rotation by frame number and stores it in half a story without re-projection. Camera standing, frame determined. " AO"-only images after 32 frames are compared to `main`. If the average AO goes beyond 0,01, there are two ways to do it. The first is an amendment to the assessment: for example, with a small number of samples, a cell without samples is not considered a miss. The second is weight by number of cells that fall. Decide on the data.
2. **History and Reproduction by Camera.**
   - Half R16F or RG16F: AO and Linear Depth, ping-pong.
   - Past view-proj and frame number in push constants.
   - Rejection of history: the relationship of depths beyond [0,9; 1,1], screen-out, reset TAA.
   - History clamping: min/max 3×3 of the current AO ± 0,1 (UE). The raw noise clamping of the 8 samples may be too wide, then the 3×3 spatial filter is temporarily closed (SOMA, HDRP).
   - Share of new frame — 0,1–0,25. Pattern cycle – 4 of the frame (same set from 32) or longer, with rotation shift.
3. **Early exit.** On 8 samples, it costs almost nothing, so there is no such thing as the sky for the path with history. If the sample shows that without an exit is expensive, the decision to exit is made on the past frame (the history we store), and not on the random part of the current one.
4. **Shock for NPC.** First, only clamp ± 0,1 and weight difference AO (SOMA). If the user sees the plume on the clip, the next step is to mark the moving objects: the bit in the G buffer of the skimmed mesh, the story is not taken on it. It is cheaper than full-fledged vectors of movement.
5. **Measurement and view:** series B on MacThe pictures "are only AO" and clips on Ryzen- New clip from NPC.

## Gaps

-  TSSAO numbers with GPU and no resolution: full text closed.
- How the variant "noise eats TAA" is compared with its history, none of the found.
- There are no AO accumulation measurements on Apple GPU.
- Whether SSAO discards the TAA shift in the projection matrix is not verified by code. If not, AO itself trembles half a pixel from frame to frame. For history, it is a noise, not a mistake.
- Is there a free bit in the G buffer marked with moving objects, did not look at it.
