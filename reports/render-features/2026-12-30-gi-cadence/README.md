# Frame cadence at the simulation threshold

[Investigation #3202](https://github.com/kaifaty/GothicAI/issues/3202). Retain [C from #3313](../2026-12-30-gi-sun/README.md) as the visibility and integration baseline. A is the original control. C preserves 256 rays, filters occluded probes and integrates with 32 lanes. Both wait before direct sunlight.

## What the archive measures

The four A/C runs on the RTX 3080 used normal cadence, 1920×1080, a single quiet reservation and serial recording (JIVAT_RENDER_PIPELINE=0). [Per-run statistics](prior3202-cadence.csv) include the median, P95, percent over 8.33 ms, lag-one and lag-two correlations and the two command slot means. Read each run separately. No averaging of neighboring intervals for acceptance.

MainWindow::render starts a profiled attempt, waits for the previous use of its slot (two frames in flight), ticks, records commands, submits and calls present. Compare consecutive timestamps within one segment at each CPU boundary. The GPU row is a duration within each frame. It has a separate time base. CPU present entry and return do not measure display changes. The archive has no display trace. Results do not cover the default pipelined Vulkan path.

### Market

| Run | Begin P50 / P95 (ms) | Over 8.33 ms | Lag one | Zero steps / interior frames | Previous step zero among intervals ≥ P95 |
|---|---:|---:|---:|---:|---:|
| A1 | 4.790 / 7.066 | 0.121% | −0.563 | 285 / 1653 | 98.80% |
| C1 | 4.508 / 7.168 | 0.059% | −0.637 | 537 / 1705 | 98.84% |
| C2 | 4.532 / 7.174 | 0.059% | −0.570 | 484 / 1693 | 98.82% |
| A2 | 4.755 / 7.125 | 0.060% | −0.565 | 284 / 1655 | 100% |

In C1, lag one changes from −0.637 at frame start to +0.102 after the slot wait, then −0.642 at present entry. P95 at those boundaries is 7.168, 4.835 and 7.076 ms. The two slots have nearly equal post-wait means (4.690 and 4.691 ms). GPU P95 falls from 4.950 in A1 to 4.814 in C1. The faster GPU and longer upper tail of CPU intervals coexist.

MainWindow::tick returns zero before advancing lastTick if fewer than five whole milliseconds have elapsed outside deterministic mode. Rendering continues. The next update includes accumulated time. In C1, tick averages 0.008 ms on zero steps and 1.140 ms on positive steps. A zero step starts an average 2.645 ms begin-to-begin interval, yet its present call starts a 6.875 ms present-to-present interval because the next call follows a full update. The two interval series label different parts of the cycle.

[Step classification](prior3202-step.csv) excludes the first and last rows for neighbor statistics. A zero dt is a proxy for skipping the world step in these active gameplay segments. Compare tick entry in truncated milliseconds to the last positive step. The estimate disagrees with recorded zero status on 18–29 market frames per run. It includes the last row when a previous positive step exists. The clock read inside tick follows handMotion.tick and is later than the zone boundary. [CPU breakdown](prior3202-slots.csv) groups by begin interval. The near95 group spans P94 through P96. The post-wait and present intervals in those rows use the same frame indices.

### Turn and fast route

There are no zero steps on the turn and at most four per run on the fast route. Fast begin P95 falls from 7.986 / 8.012 ms to 7.512 / 7.494 ms, and the share over 8.33 ms falls from 2.69 / 2.86% to 1.57 / 1.66%. Turn P95 also falls in both pairs. The [older fast-route regression](../2026-12-29-gi-cost/README.md) did not repeat with C. These observations cannot establish what caused it in a different build.

## Reproduction

Run cadence3202.py and step3202.py with Python 3.12 from the raw profile directory, with repository scripts on PYTHONPATH. For each pass supply the output prefix prior3202 followed by a3313-1 c3313-1 c3313-2 a3313-2. The inputs are frameprofile.csv in each of these folders. Use serial submitted attempts with one tick, wait, submit and present call. The suffixes 0 and 1 in the step table mean zero and positive dt respectively.

## Controlled threshold change

Build at 2e52182c3f8238636af38e725ef710d2aabcff22 plus the A and C patches from [#3313](../2026-12-30-gi-sun/README.md). D is C plus [threshold.patch](threshold.patch). The change lowers the minimum elapsed time from five to four integer milliseconds only with the normal benchmark clock. Production and deterministic steps retain their existing behavior.

Use the same [route](../2026-12-29-gi-cost/perf.bench) and serial settings as above. The first A completed but the capture timed out without display events. Exclude it from the comparison. Run A C D D C A in one new quiet reservation, with no background GPU polling or log reading during gameplay. Each run finished seven segments and the 546.176 m route. PresentMon 2.6.1 was started before the game with the executable name filter and QPC timing. It produced no event CSV in any of the six runs. There is no evidence here of a change in actual display intervals or dropped frames. Confirm working display capture separately before measuring scanout cadence.

[All seven segments](routes.csv) use the [same percentile protocol](../2026-12-30-gi-wait/README.md) as the visibility study. Differences are means of the two per-run percentiles. Spread is the absolute difference between repeats of the indicated control. In this series C passes all 28 GPU and begin interval comparisons against A, including forest GPU P95 (−0.352 ms). Market begin P95 still rises in both pairs, but the mean increase of 0.049 ms is smaller than the 0.174 ms A spread. A faster GPU can therefore coincide with a longer P95 even in an isolated run. The older fast-route increase did not repeat. Keep the earlier failed checks as evidence of variability.

### Market results

Times in ms. Begin lag is the correlation of adjacent begin intervals. Each row uses [individual intervals](fresh3202-cadence.csv). Skip counts exclude the first and last frames.

| Run | Zero steps | Begin P50 / P95 | Over 8.33 ms | Begin lag | Post-wait P95 | Present call P95 |
|---|---:|---:|---:|---:|---:|---:|
| A3 | 251 / 1646 | 4.808 / 7.218 | 0.121% | −0.554 | 4.974 | 7.153 |
| C1 | 560 / 1710 | 4.385 / 7.238 | 0.058% | −0.585 | 4.817 | 7.157 |
| D1 | 0 / 1750 | 4.545 / 5.141 | 0% | −0.261 | 4.772 | 5.050 |
| D2 | 0 / 1749 | 4.556 / 5.117 | 0.057% | −0.281 | 4.715 | 5.012 |
| C2 | 655 / 1730 | 4.398 / 7.121 | 0.058% | −0.748 | 4.808 | 7.037 |
| A2 | 208 / 1635 | 4.847 / 7.043 | 0.122% | −0.430 | 5.003 | 6.997 |

[Step counts](fresh3202-step.csv) and [CPU breakdown](fresh3202-slots.csv) identify a scheduling effect. In C, 98.84% and 100% of the longest 5% of begin intervals immediately follow zero steps. After the slot wait, intervals are much steadier. Tick takes about 0.008 ms on zero steps and 1.17–1.18 ms on positive steps. A short frame leaves more work outstanding at the next slot reuse. The wait and the next full update can then land in one frame. Reducing the threshold eliminates the skips here and lowers P95 by 2.050 ms versus C. Median begin interval rises by 0.159 ms as the unusually short frames disappear. Some negative lag remains.

There is at most one skipped step per run in the turn, forest and fast segments. On the fast route, the fraction over 8.33 ms falls from 3.06 / 2.67% in A to 1.56 / 1.49% in C and 1.59 / 1.56% in D. Turn fractions are 0.65 / 0.43%, 0.29 / 0.39% and 0.40 / 0.49% respectively. D still improves all 28 metrics against A, but loses 0.099 ms of the turn and 0.062 ms of the fast begin P95 gain versus C. These segments do not establish a causal penalty from the clock change.

Continue GI quality work on C. Preserve D for [simulation safety and pacing #3349](https://github.com/kaifaty/GothicAI/issues/3349). The threshold protects game math and lowering it may move the same discontinuity from 200 to 250 updates per second. Check short-step simulation and normal pipelined rendering before changing the game. [Done in #3349](../2026-12-31-short-steps/README.md): the world now steps in every frame.

To reproduce the CPU tables, use the commands above with prefix fresh3202 and folders a3202-3 c3202-1 d3202-1 d3202-2 c3202-2 a3202-2. The step script uses four milliseconds for the d3202- prefix. Other inputs use five.
