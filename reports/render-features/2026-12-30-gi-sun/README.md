# Direct sun and probe integration

[Issue #3313](https://github.com/kaifaty/GothicAI/issues/3313) follows [the visibility experiment](../2026-12-30-gi-wait/README.md). Keep the production join before direct sun. Moving the join on an unfiltered build was sufficient to increase GI-Integrate in the forest. The alternative with 32 lanes and visibility rejection cleared the static test and reduced GPU P50 everywhere. It failed two P95 checks. No runtime change ships.

## Separate scheduling from visibility

Use the [original profiles](archive3313-runs.csv) first. With the same filter, pairing by exact integrated count gives [489 and 640 forest pairs](archive3313-matched.csv) against the single read-u run. Moving the join increases the integration marker by 0.100 and 0.133 ms with 0.244 and 0.252 ms of sun overlap. Fast adds only 0.001 and 0.019 ms with 0.001 and 0.018 ms overlap. This motivated a separate unfiltered control.

Fresh Windows benchmark builds at cc6d78392588253e3bfa91a74be20858f040fbd3, patched cumulatively from each indicated parent with git apply. All use the [capture diagnostics](../2026-12-29-gi-leaks/leak.patch). No edits to sampling density, history, update periods or brightness.

| Build | Parent | Addition |
|---|---|---|
| A | Base | Capture diagnostics only |
| J | A | [Join after direct sun](../2026-12-30-gi-wait/join.patch), including the color target reopen |
| U | A | [Collect planes](../2026-12-30-gi-wait/trace.patch) and [reject blocked samples](../2026-12-30-gi-wait/read.patch) |
| B | U | Same join change as J |
| C | U | [32 lanes](../2026-12-29-gi-cost/integration.patch), retaining 256 rays and the original join |

One quiet RTX 3080 reservation, [seven segments](../2026-12-29-gi-cost/perf.bench) per run, A1 J1 C1 U1 B1 C2 J2 A2, 1920×1080 at normal cadence with RT, GI and jump reset on, eye adaptation off. Unset JIVAT_LINEAR_SHOT and LAMP_EVENTS. All eight routes finished 546.176 m. Median SM clock across samples at ≥90% GPU utilization was 1365 MHz in every archived and fresh run. These are run-level samples and cannot exclude brief clock changes.

[Matched means](fresh3313-matched.csv), milliseconds. Compare J against A in each direction without a filter. Δ VSM is the change in overlap of VSM-* with the integration dispatch. The original join gives zero sun overlap.

| Segment | Pairs | Sun overlap J | Δ VSM | Δ Integrate | Δ Async-wait |
|---|---:|---:|---:|---:|---:|
| Forest 1 | 245 | 0.271 | −0.152 | +0.249 | +0.137 |
| Forest 2 | 1414 | 0.264 | −0.0004 | +0.243 | −0.015 |
| Turn 1 | 287 | 0.198 | −0.009 | +0.176 | −0.028 |
| Turn 2 | 480 | 0.223 | −0.006 | +0.201 | −0.026 |
| Fast 1 | 1105 | 0.033 | +0.0004 | +0.038 | −0.043 |
| Fast 2 | 1054 | 0.017 | −0.0002 | +0.012 | −0.065 |

Forest 2 holds VSM overlap nearly fixed. The sun pass itself grows only 0.0024 ms. Most of the extra time exposed by the schedule appears in integration. The [full forest means](fresh3313-runs.csv) also rise from 0.922 to 1.160 and 0.891 to 1.132 ms. With visibility enabled, B versus U adds 0.288 ms on 1443 matched pairs. U alone versus A changes integration by −0.039 and −0.013 ms. U and B are single controls. They cannot establish the exact cost of the filter.

The pattern is consistent with graphics delaying compute during concurrent work. The Vulkan markers measure completion intervals including barriers. They cannot distinguish bandwidth, cache, SM occupancy, scheduling priority or actual simultaneous shader execution. The change also splits a render pass. A shorter wait can coexist with slower integration because graphics reaches the join later.

## Candidate acceptance

Two 800×600 [room sequences](../2026-12-29-gi-leaks/README.md), 32 captures each with the same saved #3144 PT reference. Sealed visible tiles drop from [213](a3313-diff.csv) to [zero](c3313-diff.csv). Mean linear indirect response inside the opening beyond the 10 cm rim changes from 0.0101380 to 0.0101378 (PT 0.0098867) and from 0.0064796 to 0.0064794 after lamp relocation (PT 0.0071347). Each lit view changes by less than 0.5%. Camera motion, contact, color transfer and temporal response remain unverified.

[Per-run percentiles](route3313.csv) follow [the previous protocol](../2026-12-30-gi-wait/README.md). Each cell gives C mean minus A mean / absolute A1−A2 in ms. Reject any increase above that spread. This is a gate with two repeats, not a significance test.

| Segment | GPU P50 | GPU P95 | Submitted interval P50 | Submitted interval P95 |
|---|---:|---:|---:|---:|
| Entry | −0.35576 / 0.08304 | −0.36830 / 0.21255 | −0.37585 / 0.13375 | −0.30410 / 0.61756 |
| Interior | −0.26707 / 0.00114 | −0.30574 / 0.01066 | −0.27917 / 0.00435 | −0.26881 / 0.05643 |
| Time jump | −0.25003 / 0.13699 | −0.30038 / 0.07791 | −0.22390 / 0.15290 | −0.45789 / 0.21139 |
| Market | −0.14494 / 0.03386 | −0.11064 / 0.03692 | −0.25205 / 0.03575 | **+0.07525 / 0.05909** |
| Forest | −0.15690 / 0.12109 | **+0.05068 / 0.04833** | −0.17840 / 0.09040 | −0.08301 / 0.03087 |
| Turn | −0.49768 / 0.11392 | −0.32987 / 0.01061 | −0.48892 / 0.02450 | −0.35697 / 0.07504 |
| Fast | −0.48304 / 0.01365 | −0.48979 / 0.04436 | −0.47682 / 0.03810 | −0.49624 / 0.02577 |

[Frames around P95](tails3313.csv) show two different limitations. Market interval P95 rises in both pairs despite faster GPU time. In the P94–96 interval band, preceding intervals average 2.61 and 2.67 ms versus 2.93 and 2.76 in A. Investigate cadence in [#3202](https://github.com/kaifaty/GothicAI/issues/3202). Forest GPU P95 varies from 5.964 to 5.422 ms in C versus 5.667 and 5.618 in A. Even the slower C run spends less time integrating in that GPU band. The failing average alone cannot identify a repeatable forest bottleneck.

## Repeat the analysis

From the directory containing the raw run folders, put the report directory and repository scripts directory on PYTHONPATH. Run the scripts below with Python 3.12. Preserve the folder names. The first step writes per-attempt data locally in ns. The published summaries use ms and counts.

    python -m overlap3313 archive3313 control-a late-b trace-t read-u late-c control-d
    python -m match3313 archive3313
    python -m overlap3313 fresh3313 a3313-1 j3313-1 c3313-1 u3313-1 b3313-1 c3313-2 j3313-2 a3313-2
    python -m match3313 fresh3313
    python -m tails3313

Use valid submitted attempts with GI-Stats. Associate counters with the previous use of the same command slot within the segment because readGiStats consumes the preceding write. Require one async GI-Integrate with dispatches and one DirectSunLight marker with draws. This excludes the empty integration marker and a resumed label across the join. Match integrated counts exactly in chronological order without replacement within each comparison. Counts do not control ray hits, VSM work or camera phase. Check full means where matches are sparse, especially C2 versus A2 in the forest (42 pairs). The tail analysis uses perf_report totals, including all same-name markers. Lag and rolling pair P95 describe cadence only. Submitted intervals do not measure display times.
