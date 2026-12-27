# Screen Probe Gather with a longer reference

[Repeat #2817](https://github.com/kaifaty/GothicAI/issues/2817) at `f3c6c5d16453ec23d94b5abc0ed39c06f005849e` includes the [ceiling fix](../2026-12-27-gi-ceiling/README.md) and [path length correction](../2026-12-27-gi-reference/README.md). The question is whether short screen traces improve the four matched game regions beyond the [original thresholds](../2026-12-26-gi-baseline/README.md#decision-rules-before-optimization). The median absolute relative Y error must fall by at least 20% and exceed repeat spread in improvement. Check individual Y and RGB regressions against the larger of two percentage points or repeat spread. Budget 0.30 ms added P50 for the changed passes and preserve whole-frame GPU P95 within the original repeat spread.

## Reproduction

Follow the [original pilot](../2026-12-27-screen-gather/README.md#reproduction) on the normal probe schedule. For this revision update only patch context. In pilot.patch replace `Resources::MaxFramesInFlight` with `ResourceTypes::MaxFramesInFlight`. In capture.patch and the baseline linear.patch start the renderer.cpp include hunk on line 2 instead of 1 in both ranges and replace its context line `#include "renderer.h"` with `#include "resources.h"`. Windows builds also include `<array>` in packedmeshcache.cpp as in [#2826](https://github.com/kaifaty/GothicAI/pull/2826). The sampling and composition code stays identical.

Use linear.patch alone for fresh PT and stock captures. For the paired gather outputs apply pilot.patch then capture.patch. Variant bounce uses direct light plus reflected probe light at the hit. For direct apply direct.patch on top. A is the baseline from the same buffers as B (screen hit without contact AO on that hit) and C (AO on both terms). D keeps A's chromaticity at B's luminance. P is the new indirect PT reference. Errors are percentages of reference Y and reference RGB sum respectively. D is a control for brightness alone.

Run [report.py](report.py) with NumPy from the capture root. For `red white` use folders ptred, ptwhite, bouncered, bouncewhite, directred, directwhite. For `game` use pt1, shift, bounce and direct with the linear files in each run/ subdirectory. Zero-hit cells must preserve A exactly in B. All figures use pre-tonemap linear data.

## Room

Six fresh 640×480 runs on RTX 3090 use the same camera as #2755, 481 PT frames and 10 s GI warmup. See [red side](red.csv) and [white side](white.csv). Accepted rays were 3.263% across all cells. B changed 13.202% of pixels, including 6.284% of the outer 16-pixel border. There were no mismatches on zero-hit cells.

| Lamp and region | Y error A → B, bounce | Y error A → B, direct |
|---|---:|---:|
| Red, narrow | 19.10 → 15.96 | 19.09 → 21.22 |
| White, narrow | 29.68 → 27.33 | 29.68 → 32.28 |
| Red, wide | 11.97 → 11.50 | 11.98 → 12.25 |
| White, wide | 19.77 → 19.58 | 19.78 → 20.09 |

The longer reference reverses the interpretation of brightening in the narrow gaps. The bounce variant moves toward PT. The direct-only variant worsens both gaps beyond two points. At the red-side corner B improves RGB error by 1.09 points over D. The narrow gap is 0.14 points worse than D. The 4×4 pattern remains visible at wall edges. On the upper shelf lip the 99th percentile absolute channel change in B is 0.1250 with the red-side lamp and 0.0365 with the white-side lamp. Mean brightness can hide these local changes.

## GPU cost

Use clean stock and pilot.patch alone (bounce) with the original [Windows timing route](../2026-12-26-gi-baseline/perf.bench). All six RTX 3080 runs finished in one quiet reservation at 1920×1080 without missing metric values. Order S P P S S P. Loaded median SM clocks in that order were 1860, 1785, 1740, 1755, 1710 and 1710 MHz. Peak temperature was 85.09 °C. See [per-run percentiles and median differences](costs.csv). Spatial time sums Point lights, GI-ScreenGather and AmbientLight on each frame before taking percentiles. The 480×270 RGBA16F payload costs 1,036,800 bytes, excluding allocation overhead.

| View | Gather P50 / P95 ms | Spatial Δ P50 ms | Full GPU P95 stock → pilot ms | Stock range ms |
|---|---:|---:|---:|---:|
| Interior | 0.120 / 0.500 | +0.143 | 5.737 → 5.904 | 0.352 |
| Hut | 0.122 / 0.124 | +0.136 | 4.791 → 4.930 | 0.506 |
| Leak | 0.125 / 0.127 | +0.139 | 4.825 → 4.958 | 0.397 |
| Market | 0.087 / 0.090 | +0.094 | 3.980 → 4.055 | 0.197 |
| Forest | 0.085 / 0.113 | +0.100 | 5.482 → 5.488 | 0.181 |

The P50 changes fit the budget. The interior has a much slower tail. In every view the increase in median full GPU P95 was smaller than both the current and [original stock repeat spreads](../2026-12-26-gi-baseline/timings.csv). The pilot median exceeded the current stock maximum in Market and the original maximum in Leak. In Hut, spatial P95 rose from 0.772 to 1.303 ms. Clock drift limits attribution.

## Paired origins

Apply [shift.patch](shift.patch) over the adjusted linear.patch. Run the first PT sequence with this build. R and G store indirect Y for a single secondary ray from the receiver and from a grid corner respectively. Both paths use the same direction and random stream. B counts samples with no eligible corner, which keep the receiver origin. The grid uses the receiver's distance LOD and normal bias. Reservoir sampling selects one front-facing corner in proportion to the ambient shader's cosine and inverse squared distance weights.

This control isolates a change of ray origin in PT. It assumes every slot is traced and valid, skips BAD weighting and does not model spherical harmonics, probe history or contact AO. A ray can start on the other side of a wall. Compare the signed change with the [one-bounce GI minus PT gap](../2026-12-27-gi-reference/game.csv) to test direction and scale. The ratios are diagnostics, not a decomposition of production error.

| Region | Surface Y | Corner Y | Change / one-bounce gap |
|---|---:|---:|---:|
| Shelf | 0.002565 | 0.003417 | 78.2% |
| Wheel | 0.004255 | 0.005613 | 72.1% |
| Upper | 0.006211 | 0.006429 | 7.1% |
| Lower | 0.002998 | 0.003226 | 18.6% |

All four had zero missing corners. Displacing the origin increases light everywhere, with an effect comparable to the gap on the shelf and wheel. In the leak view the effect is much smaller than the gap. A correction based only on distance would miss most of that discrepancy. Next [isolate actual probe selection](https://github.com/kaifaty/GothicAI/issues/2837) and directional reconstruction in this view before adjusting energy.

## Game and decision

Seven 1920×1080 runs on RTX 3080. [Stock and PT means](baseline.csv) use the same masks as [the paired outputs](game.csv). PT1 accumulated 370/370/639 frames, PT2 730/730/999, paired origins 370/370/648. The table uses PT1 and absolute Y errors in percent. Spread is the range in points over all four stock and PT pairings. Only the first four regions count toward the median.

| Region | Stock | Spread | Bounce A → B | Direct A → B |
|---|---:|---:|---:|---:|
| Shelf | 35.83 | 2.33 | 33.68 → 29.36 | 34.05 → 29.15 |
| Wheel | 37.01 | 1.17 | 37.08 → 34.87 | 36.91 → 34.44 |
| Upper | 40.86 | 0.27 | 40.87 → 40.37 | 41.31 → 40.71 |
| Lower | 34.07 | 0.94 | 33.83 → 21.02 | 33.56 → 13.98 |
| Wheel detail | 71.74 | 3.94 | 75.16 → 62.91 | 72.08 → 59.45 |

All targets remain too bright and exceed both entry thresholds. No individual target regressed in Y or RGB from A to B or C. Accepted rays covered 2.02–3.76% of grid samples. B changed 9.20–17.24% of pixels and 7.03–8.20% of outer border pixels. Zero-hit cells preserved A exactly.

Bounce B lowered median Y error from 35.45% to 32.12% (9.41% relative gain). Direct B lowered it from 35.48% to 31.79% (10.39%). Applying AO to both terms gave 9.61% and 10.44%. Even against PT2 the largest gain was 10.56%. The old B gains were 13.07% and 16.12% on a different base. Median RGB errors for bounce B and brightness control D were 30.73% and 30.68%, for direct 30.35% and 30.33%. The improvement can largely be reproduced by dimming alone.

Reject both variants. Cost passes for the timed bounce pilot, but neither clears the 20% quality gate. Direct also degrades narrow contacts. Stop before motion testing or temporal stabilization. No production shader, switch or history buffer is retained.
