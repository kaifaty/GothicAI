# Probe integration cost and frame intervals

[Study #3143](https://github.com/kaifaty/GothicAI/issues/3143) on 0b916452d173bae5a4acf5b4c3f5ea199463188b. Keep production unchanged. Projecting 256 directions to spherical harmonics with 32 invocations saved GPU work in both pairs. Three frame interval checks failed. The [cadence investigation](https://github.com/kaifaty/GothicAI/issues/3202) tracks the remaining uncertainty. No image quality or response equivalence claim is possible. The PT, motion capture and response comparisons were conditional on passing the timing checks.

## Reproduction and limits

Build Gothic2Notr with benchmark support for Windows from the revision above (A). For B apply only [integration.patch](integration.patch). Each lane accumulates two four-ray blocks separately, then combines them before writing shared memory. The two blocks are the same pair as the first reduction in A. The shared array for the nine coefficients falls from 9 to 4.5 KiB. Sky visibility retains the original 64 blocks and is initialized only on fresh probes. There are no changes to probe selection, ray directions, update period or history. Arithmetic order in the source alone cannot establish equal images across compiled shaders.

Use the [Windows protocol](../2026-12-26-gi-baseline/README.md#windows-performance-rtx-3080) with [perf.bench](perf.bench), native 1920×1080, RTX 3080, normal cadence, RT and GI on, eye adaptation off, default jump reset and pipeline. Use the same window sizing workaround. Use matching game data and an empty content folder. Keep all four runs in one quiet reservation in order base-d, cand-d, cand-e, base-e. Check all seven perf_segment events and a passing route_end, reject any ragdoll_error. All four finish the 546.18 m route in 27.316 to 27.321 seconds. The turn segment has two 180° cuts with a reset of camera history. Entry starts after 500 ms in the world. It excludes loading from disk.

Four earlier attempts reached the first sample in the same step as enabling the normal clock and aborted before collecting any segment ([#3196](https://github.com/kaifaty/GothicAI/issues/3196)). This left [two pairs](https://github.com/kaifaty/GothicAI/issues/3143#issuecomment-8187836540) in the eight-launch budget. A PowerShell log read during parts of both B runs produced repeated errors. CPU interference is possible. Treat the results as grounds to withhold the change. They cannot establish that the shader caused the frame pacing change.

Run [timings.py](timings.py), [intervals.py](intervals.py) and [cadence.py](cadence.py) with Python 3.12 and scripts on PYTHONPATH. Pass the directories in order base-d base-e cand-d cand-e, each containing frameprofile.csv and its companion files. See [individual runs](runs.csv), [summary](summary.csv), [intervals](intervals.csv) and [neighboring frames](cadence.csv). Timings are ms. Percentiles use submitted frame intervals from perf_report. Take the median of the two per-run percentiles for each version. Spread is the range of the two A values. Pass only with lower median update time in both pairs on both target scenes, savings beyond spread and no GPU or interval P50/P95 increase beyond spread in any scene.

## Results

Each cell gives P50 / P95 for A → B. Update sums Trace, Lighting, RelightNew and Integrate per frame. GPU covers the full reported GPU frame. Interval runs from one submitted frame start to the next.

| Segment | Update | GPU | Interval |
|---|---|---|---|
| Entry | 1.035 / 1.438 → 0.808 / 1.192 | 5.983 / 7.283 → 5.749 / 6.908 | 6.567 / 13.285 → 6.035 / 11.775 |
| Interior | 0.693 / 0.922 → 0.487 / 0.523 | 5.553 / 5.876 → 5.250 / 5.707 | 5.840 / 6.593 → 5.655 / 6.426 |
| Time jump | 0.841 / 1.233 → 0.714 / 1.108 | 6.155 / 6.352 → 6.053 / 6.294 | 6.474 / 7.816 → 6.398 / 7.769 |
| Market | 0.928 / 1.308 → 0.764 / 0.830 | 3.544 / 3.953 → 3.388 / 3.815 | 3.893 / 6.166 → 4.485 / 6.027 |
| Forest | 0.968 / 1.370 → 0.772 / 1.177 | 4.216 / 4.639 → 4.027 / 4.492 | 4.298 / 6.923 → 4.147 / 6.799 |
| Turn | 1.336 / 1.767 → 1.054 / 1.487 | 4.818 / 5.280 → 4.583 / 4.981 | 5.075 / 6.990 → 4.900 / 7.506 |
| Fast | 1.639 / 2.147 → 1.328 / 1.768 | 4.995 / 5.756 → 4.687 / 5.348 | 5.264 / 7.357 → 5.034 / 7.938 |

Forest P50 saved 0.196 against 0.002 spread, fast saved 0.311 against 0.014. Adding Alloc, HashMap and Stats yields 1.164 → 0.972 and 1.847 → 1.536. Integration alone fell from 0.670 to 0.484 and 0.944 to 0.568. Fast Lighting increased from 0.395 to 0.439. These are marker durations, with no attribution to individual lights or claims about hardware utilization. Quantiles of individual passes do not add up to the quantile of their sum.

On the fast route the median scheduled integration count is 35,962 → 36,105, relit count 35,619 → 35,733, traced count 237 → 222. Counts use delayed readback. The faster build submits more frames over the same distance. The forest integrates 22,234 → 22,371 probes with median zero newly traced. Short spikes can disappear even at P95.

The market interval median grew by 0.592 against 0.438 spread. Turn and fast P95 grew by 0.516 and 0.581 against 0.068 and 0.386. The share above 8.33 ms on turns increased from 1.35% and 0.68% to 2.85% and 2.60%. No retries occurred in these three segments.

The market alternates short and long intervals in both versions (lag-one correlation near −0.98). Mean interval improves even while the median regresses. On the fast route the correlation shifts from −0.25 and −0.33 to −0.62 and −0.61. Near P95 (P94 through P96), the preceding interval averages 3.17 and 3.53 in A versus 2.11 and 2.27 in B. Mean CPU fence wait rises by about 0.14 and tick by about 0.25 in that band. The GPU queue wait reported for the current submission falls. The fence guards reuse of an earlier slot. These waits have different boundaries. P95 of the rolling two-frame mean improves on the route but cannot replace individual intervals or measure display times.

## Age and waiting time on the unchanged schedule

Apply [age.patch](age.patch) and the [lamp instrumentation](../2026-12-29-gi-response/response.patch) to A. These runs cannot measure performance. Record frame profiles to enable readback. Run the same route as aged-perf and the [fixed room procedure](../2026-12-29-gi-response/README.md#closed-room) as aged-room at 800×600. Keep log.txt and bench.log in each directory. Run `python age.py aged-perf aged-room` with the [reader](age.py) to obtain the [stamp summary](age.csv). Values are maxima per column except for frame counts, frame bounds, periods and the two final error totals. Readback can omit the last in-flight frames.

Each live probe except the sky has an integration stamp and 32 ray stamps. One ray represents the eight directions sharing its index modulo 32. All allowed periods divide 32, so those directions are scheduled together. The check observes representative stores. It cannot catch a missed store in one of the other seven lanes. A visible probe should integrate every frame, a hidden one at least every second frame. With the longest period of 32, each direction should refresh within 64 frames. The stale counter checks those bounds. For existing probes the mismatch counter checks whether integration coincides with at least one representative write. It cannot detect a partial batch in that frame. At period 8, one of the four expected writes is sufficient for this check. Fresh probes require all 32 writes.

| Run | Consecutive GI frames | Maximum integration age / gap | Maximum direction age / gap | Stale / mismatch |
|---|---:|---:|---:|---:|
| Game | 14,936 | 1 / 2 | 63 / 64 | 0 / 0 |
| Room | 1,563 | 1 / 2 | 15 / 16 | 0 / 0 |

The longest time since use (822 frames) is distinct from the age of the lighting. During the first 32 game frames up to 9,148 probes were traced per frame. The later clock jump at frame 2,024 relit 35,218 live probes in full with only 15 fresh traces. The integration list can also include the sky. In the first 32 frames following each of the lamp move and switch-off events, no new traces were needed and the largest directional gap was 16 frames. These checks cover scheduling. [Slow decay in a closed room](https://github.com/kaifaty/GothicAI/issues/3156) can still occur even when the schedule is respected.
