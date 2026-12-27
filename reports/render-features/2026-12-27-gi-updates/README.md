# Stable probe integration

[Experiment #2663](https://github.com/kaifaty/GothicAI/issues/2663) follows the [baseline protocol](../2026-12-26-gi-baseline/README.md) at `e9cacf22cf90ca49688cdc59306f6f46f35a6823`.

## Method

To reproduce B, apply [the archived experiment](experiment.patch) to the baseline on a test runner. It is excluded from all builds. The GPU already integrates unseen probes on alternating frames. Keep every normal relight and advance its sample phase even on a deferred frame. Defer integration of a visible probe by one frame only when all six axial luminance estimates changed by at most 1% at the previous integration. The denominator includes the existing exposure-dependent noise floor. Never defer the sky, a fresh probe or one with an outstanding update. Use the same phase as offscreen work to guarantee that the next frame is due even when visibility changes. Apply two frames of blending to the deferred result. A lamp can still affect each direction on its original relight turn.

The experiment uses the upper bits of the existing turn word. The maximum cycle length is 32 and all periods are powers of two. When the preceding frame deferred integration, advance the sample phase once during pruning. Otherwise advance after integration. The active list omits the deferred IDs. The dense dispatch tests the same state inside the workgroup. New and reset probes take all samples and skip history. After a jump the candidate also resets the next sample phase to zero while A keeps the previous phase for existing probes. This additional difference limits attribution in the solar control.

With unchanged phase assignment, measure age in completed GI frames since integration. At period two the only ages after a frame are zero (integrated) and one (remaining live probes). Include the sky slot in this accounting. Each non-fresh probe is due at least every second frame irrespective of stability. For a fixed relight period P, every direction is revisited within 2P GI frames. This bound is per direction, not a bound on multi-bounce convergence.

## Lamp motion

Apply [lamp.patch](lamp.patch) only to the two isolated diagnostic builds of the baseline red-wall room. The harness holds a pointer to the one lamp for a single scene lifetime. Do not reload or change worlds in this fixture. Use [lamp.bench](lamp.bench) and the baseline 640×480 offscreen settings on RTX 3090, at 30 recorded FPS with lossless x264 in YUV420. The room package and the lamp events were checked in the game logs. Move the lamp from X = −205 to 115 cm on frame 30, disable it on 150 and enable it on 330. Frames 29, 149, 329 and 509 show the same sequence of light positions and the red residual in both builds.

Measure mean linearized sRGB luminance of the three baseline rectangles in the video. Count the first frame after the last deviation exceeding the largest of 10% of the final 30-frame mean, three standard deviations of those frames and 0.0004. The first changed frame counts as one. The last second can still contain a trend, especially after lights out. These times describe the recorded interval. For absolute decay see [#2687](https://github.com/kaifaty/GothicAI/issues/2687).

| Event | Region | Active baseline | Active candidate | Dense baseline | Dense candidate |
|---|---|---:|---:|---:|---:|
| Move | Narrow | 69 / 67 | 66 / 63 | 64 | 70 |
| Move | Wide | 37 / 33 | 32 / 29 | 29 | 36 |
| Move | Wall | 1 / 1 | 1 / 1 | 1 | 1 |
| Off | Narrow | 142 / 143 | 142 / 144 | 142 | 142 |
| Off | Wide | 143 / 145 | 144 / 143 | 144 | 144 |
| Off | Wall | 147 / 147 | 147 / 141 | 147 | 146 |
| On | Narrow | 131 / 134 | 132 / 131 | 132 | 131 |
| On | Wide | 122 / 124 | 122 / 121 | 122 | 121 |
| On | Wall | 108 / 109 | 108 / 105 | 107 | 106 |

Both default runs meet the response allowance. With `OPENGOTHIC_GI_ACTIVE_DISPATCH=0`, movement took six and seven extra frames on the shelves. There is only one dense pair, so the dense mode has no repeat estimate. The two active baseline repeats span two and four frames respectively. In the first active run the median relight count in profile samples 220–289 was 3396 for both builds. Median integration fell from 3396 to 2687.5 with 5374 live probes. This count alone does not demonstrate a frame-time gain.

## Paired performance

Six 1920×1080 runs on a quiet RTX 3080 with the [original route and settings](../2026-12-26-gi-baseline/perf.bench). Run order A1 B1 B2 A2 A3 B3, A baseline and B candidate. Median SM frequency under at least 70% load was 1875, 1800, 1755, 1770, 1755 and 1755 MHz respectively. Peak temperatures ranged from 84.69 to 85.91 °C. Six of 21,464 forest samples in A3 lacked aggregate GPU and async durations. Exclude these from the respective percentiles. Pass durations were available for all samples.

[Raw percentiles and medians](costs.csv) use the baseline profiler. For each frame, `scheduled_ms` adds GI-Alloc, GI-Trace, GI-HashMap, GI-Lighting and GI-Integrate on async, including the cost of selecting the list. `update_ms` includes only the final two passes. Keep graphics and async separate. Age zero is `integrated`. Age one is `aged_one`, live plus the sky slot minus the integrated count. `deferred_min` is the non-negative difference of relit plus traced minus integrated and can undercount when probes are relit as new without tracing. Use steady segments for this accounting. All entries below are medians across the three run percentiles. Spread is the baseline P50 range. Times are milliseconds.

| View | Age 0 / 1, B P50 | Deferred P50 | Scheduled A → B P50 | Spread | GPU A → B P95 |
|---|---:|---:|---:|---:|---:|
| Interior | 18237 / 16706 | 74 | 0.772 → 0.773 | 0.020 | 5.830 → 5.829 |
| Hut | 18102 / 17680.5 | 1948.5 | 1.059 → 1.020 | 0.032 | 4.758 → 4.709 |
| Leak | 20674 / 20165.5 | 1507 | 1.222 → 1.187 | 0.049 | 4.722 → 4.670 |
| Market | 14856 / 12328 | 5218 | 1.164 → 1.040 | 0.058 | 3.940 → 3.830 |
| Forest | 32375 / 24637 | 3695 | 1.713 → 1.657 | 0.026 | 5.342 → 5.285 |

The market and hut cleared the stationary pass threshold. The night interior had too few qualifying probes and the board view stayed within spread. Forest scheduled P95 fell from 2.136 to 2.070 ms. On the route, integration P50 improved by 0.090 ms while lighting cost 0.023 ms more. Full GPU and frame P95 changes stayed inside the baseline range on all views. On the market, frame P50 rose from 3.9195 to 4.3544 ms, above the 0.1998 ms baseline range despite lower GPU time. These data do not establish the cause. There is no demonstrated end-to-end frame-time win.

## Quality and decision

Compare one linear capture per build to the first PT reference RGB means from #2662, using its cameras, masks, diagnostic patch and settings. Values below are percentage errors. They include contact AO.

| Matched region | Y baseline → candidate | RGB L1 baseline → candidate |
|---|---:|---:|
| Shelf | 32.62 → 34.45 | 29.24 → 30.52 |
| Wheel | 41.30 → 41.67 | 41.92 → 42.30 |
| Wall under the spoke | 75.69 → 78.71 | 76.53 → 79.68 |
| Upper board | 44.09 → 44.50 | 44.62 → 45.01 |
| Lower board | 38.73 → 38.36 | 38.75 → 38.39 |

Use the [turn](../../../scripts/bench/gi-turn.bench) and [decay](../../../scripts/bench/gi-decay.bench) clips and metrics from #2662 with jump reset off. The [solar control](solar.bench) steps by four game minutes at a time, then jumps to 22:00 with reset enabled. These are separate runs with recording and serial command generation. At 30 recorded FPS the change occurs at frame 30 for decay and 180 for solar.

| Clip | Last-second median CV %, A → B | Response in frames, A → B |
|---|---:|---:|
| Turn | 0.031 → 0.047 | All cells within 10% of the final second from frame 1 in both |
| Hut | 0.017 → 0.012 | Median 89 → 87, slowest 107 → 107 |
| Cave | 4.529 → 4.491 | Median 104 → 104, slowest 385 → 385 |
| Solar | 0.015 → 0.016 | Median 3 → 1, slowest 24 → 21 |

Compared frames 29/120 on the turn, 45/449 for both decays and 179/180 for solar. The door darkens on the time jump. No new trail was apparent on return. Maximum cell change against the pre-turn frame was 8.4% in both. The six successive one-second mean luminances in daylight rose from 0.01258 to 0.01325 for A and from 0.01259 to 0.01327 for B. For cave decay only five cells qualified and fire dominated the final variation.

Both solar profiles traced up to 9148 probes during startup. The first 100 live samples peaked at 2.425 / 2.385 ms of scheduled work. On mass relighting the counts reached 35,305 / 35,301 integrated probes with zero partial relights. After those first 100 samples peak scheduled cost was 7.882 / 8.497 ms. This single recorded pair cannot establish a repeatable peak improvement. Delayed counters do not identify the same frame as the timestamp peak.

**Decision.** Keep the original scheduler. The wall detail regressed by 3.02 points of luminance error and 3.15 points of RGB error, beyond the conservative two-point matched-region allowance carried over from the gather protocol. A single pair does not identify a cause. The dense response and the peak measurement also fail to establish safe adoption. The savings depend on finding enough stable probes, especially scarce at night, while the remaining relights and queue overlap limit frame savings. The experiment was removed from the shaders. Use the original schedule for the screen gather study.

The 20 launches comprise six lamp runs, six performance runs, six motion runs and two linear captures. The lamp patch is a single-scene diagnostic only. No player switch was added.
