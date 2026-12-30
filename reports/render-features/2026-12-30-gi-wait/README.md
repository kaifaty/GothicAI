# Probe visibility and the graphics wait

[Investigation #3276](https://github.com/kaifaty/GothicAI/issues/3276) for [partition leaks #3144](https://github.com/kaifaty/GothicAI/issues/3144). Reject the candidate. It clears the static leak test, but the forest exceeds the baseline range on all four timing checks. Only research patches remain here. Motion, contact detail and color transfer are still open.

## Why the wait grew

Use [queue means](queues.csv) in ms. Group submitted attempts by ID, requiring valid GPU timestamps, async work and a single Async-wait. Let a and b be the earliest async begin and latest async end. Let c and d be the start and end of Async-wait. Then

    wait = d-c = span (b-a) - lead (c-a) + tail (d-b)

The graphics queue can reach the join earlier relative to async start even when the compute cost stays constant. The wait includes synchronization and concurrent GPU work. It cannot measure GPU idle time. Overlap is the intersection of marked graphics and async intervals excluding Async-wait and Swapchain-wait. Mean each run separately, then weight runs equally. Probe counts are frame telemetry and can lag the GPU work. These rows can include the final attempt without a following frame interval.

In the [original experiment](https://github.com/kaifaty/GothicAI/issues/3276) (fixed-a/d vs accepted-b/c), turn wait rose 0.184 from a 0.106 longer span, 0.075 less lead and 0.003 more tail. GI-Lighting grew 0.104 while GI-Trace fell 0.004. Fast wait rose 0.143 (span +0.043, lead −0.098, tail +0.002). During the first 250 ms of each 3 s turn the wait grew 0.293 with 255 vs 246 new probes per frame. Excluding those windows it still grew 0.174 with 0.68 vs 0.60 probes. Optimizing only new probes misses the steady cost.

## Reproduction

Build Windows benchmark Gothic2Notr at 2d9da9b2fefeadb6b58a8bd9c9ea8e6454c89215 with [the common capture patch](../2026-12-29-gi-leaks/leak.patch) as A. Apply each additional patch cumulatively with git apply.

1. T adds [plane collection](trace.patch). Each of six buckets requires 16 agreeing hits. OR the packed plane and its complement in opposite halfwords to detect disagreement with one atomic instead of two extrema. Reuse the debug word and stride workgroups across the new list.
2. U adds [plane rejection](read.patch) at interpolation, skipping empty masks. Preserve the blocked fallback rule from #3144.
3. B adds [a later join](join.patch). Direct sun reads shadows and the G-buffer independently of GI and SSAO. Preserve and reopen the color target before ambient. No changes to brightness, sampling density, update periods or history.

Follow the [room protocol](../2026-12-29-gi-leaks/README.md) at 800×600. Compare 32 captures each for A and B against the same saved #3144 PT sequence. Visible 8×8 tiles behind sealed partitions fall from [213](control-diff.csv) to [zero](late-diff.csv). The doorway admits real light and is excluded from that count. Mean indirect lamp response more than 10 cm inside the projected aperture goes from 0.0101378 to 0.0101379 (PT 0.0098867), and stays 0.0064796 after moving the lamp (PT 0.0071347). Mean GI changes by less than 0.5% on each lit view. Moving the lamp between stills does not test camera motion.

Use the [seven segments](../2026-12-29-gi-cost/perf.bench) and [timing protocol](../2026-12-29-gi-cost/README.md), RTX 3080, 1920×1080, normal cadence, RT and GI enabled, eye adaptation off, jump reset enabled. Unset JIVAT_LINEAR_SHOT and LAMP_EVENTS. One quiet reservation, control-a, late-b, trace-t, read-u, late-c, control-d. All six completed 546.176 m. From perf_report.samples_from_profile use submitted intervals and valid GPU frames with GI-Integrate and GI-Ambient-Half. Compare [per-run percentiles](frames.csv) as (B1+B2−A1−A2)/2 against |A1−A2|. Each cell below gives delta / spread in ms. Bold increases exceed spread. Two baseline runs define an acceptance threshold, not a significance test.

| Segment | GPU P50 | GPU P95 | Interval P50 | Interval P95 |
|---|---:|---:|---:|---:|
| Entry | −0.03462 / 0.12395 | −0.18758 / 0.48564 | −0.11068 / 0.19315 | −1.85326 / 4.15860 |
| Interior | −0.00262 / 0.00486 | **+0.02042 / 0.00190** | **+0.00333 / 0.00180** | +0.03077 / 0.05521 |
| Time jump | −0.01860 / 0.03291 | +0.02588 / 0.11648 | −0.01662 / 0.02395 | +0.00692 / 0.15160 |
| Market | −0.00155 / 0.02176 | **+0.01172 / 0.00202** | **+0.02002 / 0.00815** | −0.02357 / 0.08474 |
| Forest | **+0.12389 / 0.07635** | **+0.06764 / 0.02174** | **+0.08597 / 0.06280** | **+0.11044 / 0.04226** |
| Turn | +0.06341 / 0.07926 | +0.00154 / 0.02029 | **+0.03160 / 0.00160** | +0.03056 / 0.11927 |
| Fast | −0.00290 / 0.05822 | +0.00413 / 0.08309 | −0.00543 / 0.06655 | +0.00437 / 0.08307 |

## What the controls isolate

Mean deltas in ms. T−A includes collection and work distribution. U−T adds the reader. B−U moves the join. T and U ran once each. Their differences include scheduling and run variation.

| Segment | T−A Trace | U−T Ambient Half | Wait T−A / U−T / B−U | B−A span / lead / wait |
|---|---:|---:|---:|---:|
| Turn | +0.014 | +0.007 | +0.050 / +0.050 / −0.066 | +0.263 / +0.230 / +0.033 |
| Fast | +0.057 | +0.008 | +0.118 / +0.134 / −0.127 | +0.247 / +0.122 / +0.125 |
| Forest | +0.003 | +0.007 | +0.046 / +0.107 / −0.061 | +0.321 / +0.230 / +0.091 |

In the forest both B waits exceed both A waits. The late join buys overlap but GI-Integrate grows 0.193 ms against A with 22,267 vs 22,328 integrated probes and about 0.2 new probes per frame. Both B integration means exceed 1.06 ms versus under 0.90 in A. The fast segment instead adds 0.140 ms in Trace with 388 vs 392 new probes. Timing alone cannot distinguish cache, bandwidth, occupancy or clock effects. A scheduled pass can change duration even when its shader is unchanged. Next isolate the join on unfiltered A and measure integration under matched load before combining it with a visibility change.
