# Deep-sized mikes for SSAO, 2026-11-08

> **Replaced the same day.** The chain was replaced by a single copy of the depth of the size of SSAO (`ssao_depth.comp`), which is read by all samples, without selecting a level and adjusting for tilt. It was faster: the chain for all samples was no faster than this edit, and the level arithmetic in each sample ate the winnings. Measurements - in [note on shader optimization](../2026-11-07-shader-optimisation/README.md#ssao-time-lapse-2026-11-08). Below is a record of #991 like he was.

 1 "'s Next Step" [`docs/performance.md`](../../../docs/performance.md#next-steps)  [a deinterleaved that did not pass in appearance](../2026-11-08-ssao-deinterleave/README.md).  [note on AO and fog](../2026-11-08-frame-waits/research/modern_ao_fog.md) (XeGTAO: depth mips, level shift 3,3).

**Outcome.**  SSAO 's far-flung samples read thinned depth. On Mac SSAO, along with blurring and a new pass, fell in price  4,34 → 4,12 ms, in the forest 7,69 → 6,99, in the interior 5,91 → 5,06. Footage in the forest 19,59 → 19,02 ms, in the interior 16,64 → 15,79 ms. View: average AO frame within 0,004 from the base, in the pictures "only AO" there are no blocks or stripes. On Ryzen clips, sharpness and flickering of 1,00 from base. View is taken by the user on the clip.

![AO without light and textures, the wall under the canopy in the market: base and mips](ao-wall.jpg)

## Design

- **The depth chain** —  `SSAO-mips` (`shader/ssao/ssao_mips.comp`) pass before `SSAO`. Half-size R32F image, six levels. Texel of k level - depth of one pixel of the buffer, the upper left in its block 2^(k+1). Values are not averaged and coincide with the buffer to the bit.
- **Level of displacement** (`readSample` in `ssao.comp`). A sample in `d` pixels from its point reads the level `floor(log2(d) − 3,3)`. Closer to 20 pixels read the same, from full buffer. Then the sample takes the nearest stored pixel, the shift is no more than 5–10 % displacement.
- **Inclination correction.** The sample depth is transferred to the read pixel by the slope of the NDC depth of the receiving plane. The slope gives the same neighboring pixel on which the normal is built. Without correction, the sample at the most inclined surface could falsely be "under" it. In our pictures, the difference without correction is no more than 0,001 on average, but the amendment is cheap and closes the case of canopy land in the distance.

White turn to pixel, 32 samples, early group output and blur did not change.

## Cost

Mac M1 Pro, 3456×1918, order A B A B, encoder time `SSAO-mips | SSAO | SSAO-blur` and frame, MS.

| Run | Market SSAO | Forest SSAO | Interior SSAO | Les les sleeve | Interior frame |
|---|---:|---:|---:|---:|---:|
| base | 4,33 | 7,68 | 5,91 | 19,61 | 16,66 |
| mipa | 4,11 | 6,98 | 5,05 | 19,02 | 15,78 |
| base B | 4,35 | 7,70 | 5,90 | 19,57 | 16,62 |
| mime B | 4,13 | 7,00 | 5,07 | 19,01 | 15,80 |

Market shot in this series of noise (15,4 / 18,1 / 15,3 / 15,8 ms): Mac shared other builds. Picture on Ryzen I didn't measure it. It's a point CPUnot in SSAO. Vulkan  RTX 3080 level chain works: clips shot there.

The gain is less than the `eF2` second round (−27…−39 % of the total pass). That sample read the depth in the center, and along with the cache misses, the outcome of the samples changed: the hits became less, and with them, the work was done. Here the sample outcome is the same, and only a cache miss of long-distance readings is removed.

The threshold of 2,3 instead of 3,3 (levels at half the displacements) did not accelerate: the forest 7,19 ms in one clean run. The forest is lighter on 0,015 on average AO. There's a threshold left XeGTAO 3,3.

## Type

Average AO of the frame (1 – open) from the sample pictures [`ao-view.patch`](../2026-11-08-ssao-deinterleave/probes/ao-view.patch):

| Photo | Base | Mips | Mips without tilt correction | Mips, threshold 2,3 |
|---|---:|---:|---:|---:|
| market, type A | 0,937 | 0,938 | 0,938 | 0,937 |
| market B | 0,910 | 0,909 | 0,909 | 0,909 |
| forest | 0,528 | 0,532 | 0,531 | 0,543 |
| interior | 0,446 | 0,447 | 0,447 | 0,447 |

Clips of the `scripts/bench/ssao-clips.bench` test bench on Ryzen, 1920×1080, base against meeps: sharpness of 1,00, difference of neighboring 1,00 frames in all four clips.

## Measurement method

- Mac: `scripts/perf.sh market forest interior`  `JIVAT_GPU_PASSES=1`, RelWithDebInfo builds with profiler. The series waited for GPU load to be below 30 %, the average CPU load was 100–250 from other tasks.
- " AO"-only images – the `shot` assembly location to which the sample is added `ao-view.patch`.
- Ryzen: `TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen scripts/bench.sh scripts/bench/ssao-clips.bench`,  `metrics.py` from [report TAA](../../render-features/2026-11-03-taa/metrics.py) with mask `ssao-*.mp4`.
