# Probe directions and lamp sampling

[Study #2849](https://github.com/kaifaty/GothicAI/issues/2849) on `7420534a39d0e423ed6e1987d0423d34bcf2743f`. The [previous study](../2026-12-28-probe-origin/README.md) found excess light before the spherical harmonic fit. Here we trace from the same receiver and its actual grid nodes, hold their weights fixed and rotate the 256 directions. We separately test lamp sampling and reference precision. All values below are exposed linear luminance in millionths. [RGB and Y by batch and rotation](measurements.csv) are in unscaled linear units.

## Direction and origin

Each row averages five stratified receiver batches. The two values in each cell are the shared production orientation and the mean of five rigid rotations. All use direct cosine integration at one bounce with an exhaustive sum of in-range lamps and the PT soft shadow model. Surface starts at the half-resolution receiver. Ideal moves to the grid with all front-facing nodes eligible. Grid applies the real BAD penalty and renormalizes. The last column spans the five rotated grid estimates.

| Mask | Surface | Ideal | Grid | Rotated range |
|---|---:|---:|---:|---:|
| Shelf | 2629 / 2661 | 3268 / 3386 | 3301 / 3408 | 3019–3907 |
| Wheel | 3984 / 4384 | 6585 / 5422 | 6607 / 5437 | 4818–6113 |
| Upper | 9226 / 7095 | 12673 / 7366 | 13080 / 7292 | 4249–10367 |
| Lower | 3947 / 3338 | 4698 / 3355 | 4807 / 3338 | 2231–3895 |

On the shelf the origin change (Ideal minus Surface) adds 726 on average across rotations. On the upper board it adds 3447 with the original directions but only 271 across rotations. BAD suppression (Grid minus Ideal) adds 407 there in the original orientation and averages −74 across rotations. Disabling BAD globally would therefore be a poor correction. A 1 mm surface offset changes the original means by at most 43. The unrotated upper grid value spans 12846–13286 over receiver batches. This is much smaller variation than changing the directions.

The original angular pattern is especially sensitive to lamps. On the upper board the hard lamp term alone falls from 11927 to a rotated mean of 6238. The direct grid experiment uses point estimates. Production averages the lamp footprint and has a smaller excess. Neither the finite rotation mean nor the surface replay is a converged reference.

## Lamp controls

The replay traverses the bounding boxes and probability tree together. It checks matching child pointers, stack bounds and completed lanes. On each common hit, all eligible lamps share the same random disk sample as the selected-lamp estimator. Hard uses the central ray. Visibility changes only the shadow test to a jittered ray. Cosine then uses the jittered direction for incidence. Removed sums the soft contributions from leaves with PDF below 0.001. Choice is the single-lamp importance estimate minus the exhaustive sum after cutoff. Rows tagged other include sky and sun.

| Grid, original directions | Hard lamps | Visibility Δ | Cosine Δ | Choice Δ |
|---|---:|---:|---:|---:|
| Shelf | 3317 | −19 | −1 | −117 |
| Wheel | 6610 | −10 | +4 | −54 |
| Upper | 11927 | +22 | −7 | −946 |
| Lower | 4139 | −15 | 0 | +678 |

Removed light was zero at CSV precision on the sampled surfaces and nodes. This result is local to these scenes. Single-lamp estimates fluctuate substantially. On the upper board the original choice delta ranges from −1919 to +524 over batches. The five rotated means average −1 there. A finite sample of this distribution can shift the result in either direction. The large orientation response persists with all lamps summed and hard shadows.

## Precision and coverage

Full-resolution PT records the original RGBA16F running mean and a side buffer summing the same samples in FP32 before division. Counts agreed with the renderer on all masks. The short and long series below use the same receiver batch for replay. Precision includes blending and rounding. Long accumulation in half precision can move the reference enough to matter in small comparisons. It does not account for the original excess.

| Mask | Short FP16 / FP32 | Long FP16 / FP32 | GI cosine full / batch mean |
|---|---:|---:|---:|
| Shelf | 2565 / 2570 | 2555 / 2567 | 3688 / 3699 |
| Wheel | 4256 / 4264 | 4298 / 4319 | 6389 / 6325 |
| Upper | 6238 / 6206 | 6094 / 6191 | 8964 / 9157 |
| Lower | 3009 / 2993 | 2967 / 3018 | 4139 / 4062 |

## Reproduction

Apply [replay.patch](replay.patch) to the specified revision. Use the [Windows protocol](../2026-12-26-gi-baseline/README.md#windows-performance-rtx-3080) with the stock Russian installation, empty content, native 1920×1080, RTX 3080, Vulkan, JIVAT_RT=1, JIVAT_EYE=0, JIVAT_RENDER_PIPELINE=0 and OPENGOTHIC_LINEAR_SHOT=1. Use the [route](../2026-12-26-gi-baseline/quality.bench) in a fresh process for every run. Each named directory contains a run/ working directory. Run [study.py](study.py) from their parent by its repository path with Python and NumPy.

1. Run **gi** with JIVAT_GI=1. Capture the half-resolution receivers, actual node flags, positions and weights, material and bilateral upsampling as in #2837. The analyzer rejects missing eligible nodes and fallback pixels. Fold per-pixel material, exposure and AO into the four tap weights and check reconstruction against the stored result.
2. Run `python study.py prepare 0`. Copy the three receivers files to **pt/run** and **ptlong/run** before launching them. Use JIVAT_GI=0 and insert `toggle pathtrace` before the first time command. For ptlong double all 12000 ms waits. Frame counts were 370/370/978 and 730/730/1712. Repeat the short route in **b1** through **b4**, each with its own prepare argument 1 through 4. Counts were 370/370/1061, 370/370/1269, 370/370/1273 and 523/498/1273. Use pt and b1–b4 for the five-batch averages, excluding ptlong.
3. Run `python study.py report`. Each batch samples 512 half pixels per view, split equally between the two board masks in the last view. Stratify by total pixel weight. Replay the exact same receiver and node positions for each turn. The sample uses the hit material mip and shadow model of PT, zero contribution for a secondary water hit, and a shared random stream per receiver and direction. It does not emulate GI hit quantization or footprint averaging. Changing orientation also changes the shadow jitter. The hard lamp control isolates direction sensitivity. The sampling batches reuse a single GI capture and the same five rotations, so their spread includes receiver selection and between-run changes in scene state. Even with identical inputs the upper grid at turn zero gives 13286 in pt and 13159 in ptlong with its longer waits.
4. For the [one-bounce GI pilot](pilot.csv), apply [turn.patch](turn.patch) on top of replay.patch. Run **turned** with the same settings as gi. Run `python study.py pilot` to compare both applied outputs with the FP32 PT captures.

## Stable orientation per node

Choose one of the six tested orientations by `probePositionKey(position) % 6`. The selection uses world coordinates, independent of frame and storage slot. Turn zero preserves the original sphere. Other turns use a seeded unit axis and angle and Rodrigues' rotation. The replay's per_node term selects the turn separately for each corner while retaining fixed weights. In the actual pilot tracing, hit lookup, relighting, integration, the debug view and the direct cosine check use the same rotated directions. The pilot allows BAD status and weights to change.

| Mask | Replay grid → per node Y | Applied Y error %, original → pilot | RGB error %, original → pilot |
|---|---:|---:|---:|
| Shelf | 3301 → 3456 | 42.15 → 37.16 | 37.93 → 34.35 |
| Wheel | 6607 → 5526 | 43.69 → 19.58 | 44.34 → 19.50 |
| Upper | 13080 → 6766 | 48.97 → 2.26 | 49.52 → 3.49 |
| Lower | 4807 → 3033 | 41.00 → 4.87 | 41.06 → 5.31 |

The applied columns use the short FP32 reference. Median absolute Y error fell from 42.92% to 12.23%, a 71.52% relative improvement. The long reference gives 42.08% to 11.87% (71.79%). The two board means are now slightly below PT. The shelf remains too bright. Its replay prediction and observed change differ in sign. This one-bounce pilot has one GI capture per variant and leaves the full production decision to separate checks. The eight diagnostic runs include two GI and six PT captures. None is suitable for timing.

## Full feedback

Base `e570246924cadb1dff0af5b80dec99d036de07e8`. Use the [baseline protocol](../2026-12-26-gi-baseline/README.md#decision-rules-before-optimization) and the standard probe schedule. Both builds use the baseline linear.patch for static images only. Adjust the renderer.cpp include context to line 2 and `#include "resources.h"`. For the candidate also apply [turn.patch](turn.patch) excluding probe_ambient_half.comp. Leave replay.patch out. This retains recursive lighting, SH, half-resolution ambient and contact AO. PT uses the normal path length, skips primary direct light and accumulates in FP16. Each scene uses its own fresh PT mean.

Run [full.py](full.py) with NumPy from the capture root. For `game` use the baseline quality.bench with the same waits for both repeats, inserting `toggle pathtrace` before the first time command for PT. The order was stock1, ref1, cand1, cand2, ref2, stock2. Read linear files from run/ within each directory. For `red white` use stockred, stockwhite, refred, refwhite, candred, candwhite with linear files directly inside. Use the same Windows launcher adjustment as in the baseline. All errors are percentages of PT, absolute for mean Y and L1 for mean RGB. The wheel detail is a subset, excluded from the median.

| Game region | Y error, first pair | Y error, second pair | RGB error, first pair | RGB error, second pair |
|---|---:|---:|---:|---:|
| Shelf | 34.12 → 31.87 | 34.15 → 30.82 | 30.71 → 29.34 | 30.78 → 28.33 |
| Wheel | 36.88 → 18.07 | 36.82 → 18.09 | 37.22 → 17.89 | 37.17 → 17.92 |
| Upper | 40.89 → 1.96 | 41.27 → 1.78 | 41.29 → 2.55 | 41.66 → 2.38 |
| Lower | 33.72 → 5.13 | 33.80 → 5.42 | 33.61 → 5.26 | 33.66 → 5.46 |
| Wheel detail | 73.11 → 32.18 | 71.97 → 33.10 | 73.78 → 32.08 | 72.68 → 33.03 |

[Game captures](full-game.csv), RTX 3080, Windows, 1920×1080. Both PT runs accumulated 370, 370 and 639 frames. Median Y error fell from 35.50 to 11.60 and 35.49 to 11.76 (67.32% and 66.87% reductions). Each exceeds the 20% target and baseline repeat spread. The lower board is now slightly dimmer than PT. The shelf still has a large positive bias. These cameras also informed the pilot, so the result measures repeatability on known targets.

Room, RTX 3090, Linux, 640×480, 481 PT frames per lamp side, one capture per condition. In the narrow gap the [red side](full-red.csv) Y error grew from 19.08 to 20.67 and the [white side](full-white.csv) from 29.69 to 30.58. Both gaps were already too dark. The largest regression over the ten regions was 1.73 percentage points in red-side narrow gap RGB, within the two-point limit. No room repeat spread was measured.

## Motion

Clean profiling builds without linear.patch. A uses the original sphere. B uses the same rotations as the static test with formatting changes and an unused sky direction removed. Follow the [baseline](../2026-12-26-gi-baseline/README.md) at 1920×1080 with jump reset disabled. Record gi-turn once per build and gi-decay twice per build in opposite orders. Use gi_compare.py with --turn and --decay. [Cell data](cells.csv) uses one-based row and column, last eight smoothed frames for mean, final 30 raw frames for flicker and the script's 15-frame median and noise cutoff for settling. Only keep=1 cells count for settling. Times are recorded frames at 30 Hz.

| Clip | A | B |
|---|---:|---:|
| Turn, median / max change on return | 0.9% / 8.3% | 1.0% / 8.2% |
| Hut, median / slowest frames | 88 / 106, 88 / 108 | 90 / 106, 88 / 107 |
| Cave, median / slowest frames | 103 / 386, 103 / 386 | 338 / 386, 103 / 385 |

The turn at frame 30 and return at 120 retained the wheel, doorway and floor contact without visible new trails in paired frames 29, 120, 121 and 179. The brightness cutoff retained 24 cells in A and 23 in B. Neither returned within 5% in every retained cell. Maximum end flicker fell from 0.445% to 0.347%.

The forced noon-to-night transition at frame 30 still washed out both views at frame 45. The hut retained 19 cells. The cave retained five, excluding two flickering cells near fire. Cave row 4 column 3 had a late excursion in the first B clip. Its settling frame changed from 103 to 338, then repeated at 103. Its brightness at two seconds was 23.39× and 22.46× final in A versus 23.00× and 22.58× in B. The slowest cell stayed within one frame across the four clips. The median delay increase did not repeat. These clips cannot establish a one-frame bound for every cell or predict normal time jumps with reset enabled.

## GPU cost

Use clean builds, the baseline perf.bench, normal pipeline recording and default time jump handling. [Per-run data](paired.csv) in ms comes from samples_from_profile in scripts/perf_report.py. Columns ending in 50 or 95 are percentiles. Pass columns are P50. Sum is the per-frame work of Trace, Lighting, RelightNew and Integrate. Missing dispatches contribute zero. Use gpu95 separately for full-frame cost.

An initial control completed but its paired launch stopped before starting because a directory name collided with an earlier diagnostic on Windows. Exclude that reservation. The remaining five routes ran together under one quiet reservation in order At1, Bt1, Bt2, At2, Bt3. All completed at 1920×1080. Peak reported temperatures were 85.25–85.94 °C. Median SM clocks were 1845, 1755, 1740, 1710 and 1725 MHz, so the first control had a clock advantage. The six-run limit left two controls and three candidate runs in the matched set.

| View | Work P50 A → B | GPU P95 A → B | B median less fastest A, GPU P95 | Original P95 range |
|---|---:|---:|---:|---:|
| Interior | 0.620 → 0.671 | 5.697 → 5.743 | 0.161 | 0.591 |
| Hut | 0.813 → 0.886 | 4.654 → 4.809 | 0.312 | 0.399 |
| Leak | 1.002 → 1.083 | 4.825 → 4.904 | 0.124 | 0.398 |
| Market | 0.903 → 0.984 | 4.018 → 4.046 | 0.077 | 0.335 |
| Forest | 1.503 → 1.573 | 5.370 → 5.465 | 0.249 | 0.448 |

Medians across runs. For any third control value the three-control median would be at least the faster measured control in each view. Even at that bound the candidate median stays within the [original range](../2026-12-26-gi-baseline/timings.csv). This bounds the decision without estimating an unmeasured run. The largest P50 work increase against the faster control was 0.115 ms in the hut. Integration accounts for most of the typical increase. Hut frame interval P95 was 8.54 ms for both builds, above the 8.33 ms frame budget.

## How it works now

GI probes use one rigid orientation per world grid node to decorrelate errors from sampling bright lamps. The hash selects one of six orientations. Tracing, reconstruction of hit positions, partial and full relighting, SH integration and debug rays share probeRay in probe_common.glsl. The choice is fixed for the lifetime of the node and survives eviction. The sky at the origin retains turn zero. No new setting or shader variant is needed. Disable probe GI with `-gi 0`. Irradiance cache and devices without ray queries keep their existing paths.

## Plan and log

On 28 December 2026 the single-bounce study isolated directional error. The full-feedback check retained the improvement on the four game targets at additional integration cost. Residual shelf bias, dark narrow gaps, the isolated cave excursion and performance on other devices remain limitations. Screen Probe Gather remains outside the runtime.
