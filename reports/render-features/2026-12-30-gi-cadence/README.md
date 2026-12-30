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
