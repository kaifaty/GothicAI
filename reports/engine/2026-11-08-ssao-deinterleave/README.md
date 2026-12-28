#  SSAO Deinterlyved - Not Passed in View, 2026-11-08

 1 "Step: Next Steps" [`docs/performance.md`](../../../docs/performance.md#next-steps). Before it, there were already [note on AO and fog](../2026-11-08-frame-waits/research/modern_ao_fog.md), 11 [summary](../2026-11-08-frame-waits/research.md) and [border-line SSAO](../2026-11-08-frame-waits/README.md#whats-the-point-ssao) of the second round: one turn per group took 35–51 % of the complete pass.

**Outcome.**  2×2 deinterleavage reduces SSAO along with Mac blur by 1,4–2 times, but more than half of the gain is obtained by the price AO. The common-turn streams have close scores, so the group’s common early output is triggered earlier. In the woods, the group makes 3,2 iterations instead of 6,2, in the interior, 2,2 instead of 6,8, and AO is noticeably lighter. Without an early output, AO levels are as base, but 32×16 pixel blocks appear. The reason: the entire SIMD group has the same sample directions, the estimation error is common to its area, and the blurring of ±3 pixel does not smooth it out. The random shift of rotation to pixel blocks weakens, but AO is still lighter.  4×4 depth atlas doesn't accelerate. Deinterly doesn't play. Included the repair of copying the source code on Ryzen and test bench clips SSAO.

![AO without light and textures, wall under a canopy in the market](ao-wall.jpg)

Frame – only blurred AO (white – open, dark – closed), market, 3456×1918, piece 1000×600. The base under the beam has a soft gradient and a fine grain. The deinterleav gradient is almost absent, blocks and vertical stripes of the pattern are visible 2×2. Without an early exit, the gradient returns, the blocks remain. With a spread of ±45° per pixel, the blocks are weaker, but AO under the canopy is lighter than the base.

## What's in

| Change | Rationale |
|---|---|
| `scripts/ryzen.sh` copy the source to Ryzen with `--no-times` as `perf.sh` with #987 | `rsync -a` saved the file time. The file that was modified until the last folder was assembled remained older than its objects, and ninja skipped it. In this round, `renderer.cpp` with satin did not change, the game fell on the first frame. Worse, the Ryzen engine cache kept this binary under the hash of the new source code, and the re-run took it from there. Cache recording manually deleted |
| Test setup `scripts/bench/ssao-clips.bench` | four clips on 7 s: market with a walking hero, slow turn of the camera at the roofs, forest road, house with a hearth at night. To take the next steps of SSAO on the clip "Now \| after" |

The deinterlude code is in [`probes/`](probes/): `deinterleave-2x2.patch` (2×2 phases and phase flows) `depth-atlas.patch` (4×4), `ao-view.patch` (sample that displays blurred images AO).

## Cost

Mac M1 Pro, 3456×1918,  `SSAO | SSAO-blur` encoder time (with atlas and `SSAO-depth`), MS, average run times. Order A B A B, then atlas between base and variant.

| Variant | Runs | Market | Forest | Interior |
|---|---:|---:|---:|---:|
| base | 3 | 4,35 | 7,82 | 5,92 |
| deinterleav 2×2 | 3 | 3,18 | 5,23 | 2,94 |
| he's got a depth atlas 4×4 | 2 | 3,30 | 5,07 | 3,04 |

Atlas – a copy of the depth in 16 sub-pictures so that neighboring streams read neighboring Texels – pays for its copy and no more. The frame time in these hours was not measured: Mac shared assemblies Xcode, simulators iOS and render shorts, the average load reached 700. The series was only waiting for GPU to load below 30 %. The number on the equal form gives the `eFG` sample of the second circle: all iterations for all groups and one turn per group. This is 5,12 / 6,44 / 4,18 ms vs  4,50 / 7,79 / 5,97, that is, the market is more expensive at 0,6 ms, wood and interior are cheaper at 1,4 and 1,8 ms.

## Type

Average AO of a frame (1 – open) from `ao-view.patch` sample images and an average number of iterations out of eight:

| Photo | Base | Deinterleav | No early exit | ±22° pixel-wise | ±45° pixel-wise | Iteration: base → deinterleav |
|---|---:|---:|---:|---:|---:|---|
| market, type A | 0,937 | 0,952 | 0,931 | 0,948 | 0,945 | 2,4 → 1,8 |
| market B | 0,910 | 0,929 | 0,902 | 0,923 | 0,919 | 2,8 → 2,0 |
| forest | 0,528 | 0,677 | 0,525 | 0,616 | 0,588 | 6,2 → 3,2 |
| interior | 0,446 | 0,768 | 0,426 | 0,689 | 0,612 | 6,8 → 2,2 |

Mechanism. `isSolved` stops iterations of the group when the greatest change in AO per iteration among its 64 streams is below the threshold.  `vCnt` is always 0 or 64, so `vCnt<4` is a group maximum comparison. In white 64, the scores are independent, and the maximum is large until at least one pixel converges. With a general turn, the neighbors' estimates are related, at most less, and the group comes out earlier with fewer samples.

The one-core full-screen option (without rotating the area) is even worse. On the screen, shifted "ghosts" of edges are repeated, the classical striping of one core, and groups with different number of iterations are visible with squares 32×32.

In the final frame, the difference is not noticeable. Clips Ryzen 1920×1080, base against deinterleav: sharpness 0,96–1,01, difference in neighboring frames 0,98–1,01. In the pictures 3456×1918 under the beam of the market at the deinterleav disappears darkening of the wall. Clip to the user is not shown: the version did not pass my screening AO.

## What might work

- **Meadows of depth (pathway XeGTAO)** — I recommend the following. White noise per pixel remains, distant samples read a shallow level of depth, and their readings are cached.  `eF2` second round, where all readings get cached, was shot from full aisle 27–39 %. The view changes only at a distance, through the depth of the level. You need to check the AO images and clip.
- **Deinterlich by HBAO+.** What is needed is a 4×4 phase with a fixed rotation, a blur that averages all 16 phases (rather than ±3 pixel), and a cycle exit by convergence of each pixel rather than group maximum. AO soften. Winnings on an equal number of samples are estimated by `eFG`: forest −1,4 ms, interior −1,8 ms, market +0,6 ms. It's more work and less good than the MIPs.

## Measurement method

- Mac: `scripts/perf.sh market forest interior`  `JIVAT_GPU_PASSES=1`, RelWithDebInfo builds with profiler. Photos - `shot` (place four types).  `ao-view.patch` and `vec4(float(dbg)/8.0)` samples instead of AO in `ssao.comp` display blurred AO and number of iterations.
- Ryzen: `TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen scripts/bench.sh scripts/bench/ssao-clips.bench`,  `metrics.py` from [report TAA](../../render-features/2026-11-03-taa/metrics.py) with mask `ssao-*.mp4`.
- First sample of "'clay'" through `JIVAT_GPU_SKIP` direct light yielded debris: missed passage leaves target uncleaned. Therefore, AO is displayed in a separate copy.
