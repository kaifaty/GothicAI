# Sky at the ceiling seam

[Issue #2693](https://github.com/kaifaty/GothicAI/issues/2693) follows the [screen gather study](../2026-12-27-screen-gather/README.md). The target is to remove excess blue at the ceiling for both lamp positions while preserving shelf contrast and outdoor lighting.

## How it works now

In [probe_trace.comp](../../../OpenGothic/shader/lighting/rt/probe_trace.comp), start the scene query and the opaque sky check 1 mm behind the probe along the sampled direction. Extend the range by that amount and subtract it from the stored hit distance, clamping at zero. This includes a front face coincident with the grid point. The existing near-hit test then suppresses unreliable probes. Ray count, back-face culling, visibility weighting and sky radiance are unchanged. This affects traced probes only. Use `-gi 0` to disable them.

The overlap is small relative to the 5 cm near-hit threshold and the 25 cm grid. It can include geometry within 1 mm behind the sample. It cannot close real holes in meshes or guarantee the same precision far from the world origin.

## Plan and log

Use the [baseline room](../2026-12-26-gi-baseline/room.py) at `e9d8e5d8d` with and without the shader change. Follow the [linear capture protocol](../2026-12-27-gi-decay/README.md) at 640×480 on RTX 3090 with lamp events disabled. Use one fresh process per combination of red-side lamp, white-side lamp or empty lights array and OPENGOTHIC_GI_AMBIENT_HALF_RES=0 or 1. Run [seam.bench](seam.bench). Shot 1 is the first capture after camera placement (GI frame 2). Shot 2 follows a ten-second simulated wait (GI frame 302).

[Room measurements](room.csv) give linear ambient means in rectangles (x, y, width, height). Compare seam (355,84,20,6) with near (388,84,18,6), short (220,192,160,7), wide (220,216,160,18) and back (300,110,100,35). Y uses Rec.709 weights. Check B minus G against the 481-frame [indirect PT values](../2026-12-27-screen-gather/compare.py).

### Isolation

The generated interior has a closed ceiling at Y=300 cm facing down and a rear wall at Z=280 facing −Z. The world import reflects X and transforms normals accordingly. Raster and RT use the landscape triangles with RT facing adjusted for the transform. Reconstructed full-resolution seam samples span Y=290.33–296.35 at Z≈280. The [dark PT control](../2026-12-27-gi-decay/README.md) is black. Removing sky misses also made the dark GI seam black. The blue was present before lamp bounces could accumulate.

For attribution, temporarily read back the 16×16 ray flags per probe, grid positions and status bits. Record up to eight IDs and their actual gather weights per receiver before upsampling. Normalize within each receiver and average over the seam. IDs vary between runs, so match by world position.

| Dark first shot, full | ID | Position in cm | Sky misses | Bad hits | Status | Mean weight |
|---|---:|---|---:|---:|---|---:|
| Stock | 1084 | −75,300,275 | 113 | 14 | 0x12 | 68.642% |
| Stock | 1082 | −100,300,275 | 82 | 45 | 0x1a | 0.001% |
| Stock | 1267 | −75,275,275 | 0 | 0 | 0x12 | 15.295% |
| Fix | 1097 | −75,300,275 | 0 | 127 | 0x1a | 0.004% |
| Fix | 1290 | −75,275,275 | 0 | 0 | 0x12 | 58.120% |

At t=0 upward rays could miss the interior face. The exterior face is back-facing. With only 14 bad hits, probe 1084 stayed below the rejection threshold (>16). Its neighbour already received the 0.00001 penalty. In half resolution the same offending position (ID 1063) carried 71.354% on shot 1 and 69.149% on shot 2 before upsampling (mean over the 11×3 intersecting blocks). This explains the local pattern even with valid interpolation weights. The previous zero-weight fallback control changed Y by only 0.00001.

### Result

| Lamp | Half seam B−G stock → fix, shot 2 | Full seam B−G stock → fix | PT B−G |
|---|---:|---:|---:|
| Off | 0.03775 → 0 | 0.03595 → 0 | 0 |
| Red side | 0.03537 → −0.00340 | 0.03356 → −0.00338 | −0.00139 |
| White side | 0.03595 → −0.00249 | 0.03416 → −0.00251 | −0.00037 |

Both seam and near pass B≤G on both shots in each fixed run. Dark Y is zero. Half-resolution short/wide Y stays near 0.1455/0.1655 with the red-side lamp and 0.0735/0.104 with the white-side lamp. The fix exposes the existing spatial bias. Seam Y rises from 0.0817 to 0.1063 and 0.0922 to 0.1165 respectively, above PT (0.05485 and 0.05041). The seam now tracks the adjacent wall more closely. This does not resolve the broader light transport error tracked in [#2661](https://github.com/kaifaty/GothicAI/issues/2661).

### Motion

With the lamp at the red wall and half-resolution ambient, record [move.bench](move.bench) in a fresh process for each variant. Read back the same linear target on each recorded frame. On the 60 cm traverse and return, all three blue patches disappear in the paired views. Across 120 frames the median fraction of pixels with B−G > 0.01 in (228,82,232,20) falls from 34.54% to zero. Two pixels (366–367,82) still cross this threshold on frames 102 and 110, peak 0.01746. The maximum absolute step in mean Y in (228,80,232,22) falls from 0.000449 to 0.000364.

### Game checks and cost

Use the [baseline protocol](../2026-12-26-gi-baseline/README.md#windows-performance-rtx-3080) with the same window lookup by PID and class. Both Windows benchmark builds exclude all capture changes. Discard one screenshot run and one timing run at 800×600 where the launcher required window visibility. All retained runs reported 1920×1080 with RT enabled. All six timing logs confirm drawable size and show no temporal upscaling or dynamic scale. There was no separate internal extent readback.

Inspect [paired shots](quality.bench) outside timing. At 480×270 the mean absolute channel differences on a 0–255 scale for interior, hut, leak, market and forest were 0.002, 0.620, 0.916, 0.396 and 0.584. Open doors, sunlit paving and shaded areas retained their lighting. These names are bench labels. The leak shot shows the market exterior. The last two shots are largely occluded by foliage, with mean forest intensity 4.60 → 4.42. They give little evidence about distant surfaces.

Run [perf.bench](../2026-12-26-gi-baseline/perf.bench) under one quiet reservation in order stock 1, fix 1, fix 2, stock 2, stock 3, fix 3. [Costs](costs.csv) are milliseconds, per-run percentiles from samples_from_profile and median across runs. Delta is fix minus stock. Range is the spread of the three stock percentiles. Omit missing values separately per metric. Missing GPU intervals in stock 3 were hut 2, leak 39, market 21 and forest 124. Fix 3 lacked market 6 and forest 80. The first two pairs were complete. Peak temperatures were 85.16–85.56 °C and median SM clocks at ≥70% utilization varied from 1710 to 1815 MHz.

Median GI-Trace P95 decreased in all five views, including 0.194 → 0.170 ms on the forest route. Whole GPU frame P50 deltas ranged from −0.029 to +0.038 ms. P95 deltas ranged from −0.042 to +0.115 ms. Interior P95 rose from 5.721 to 5.836 ms, just over the fresh stock range of 0.110 ms but within the original [0.591 ms spread](../2026-12-26-gi-baseline/timings.csv). The first two interior pairs differed by +0.115 and −0.001 ms. Treat the frame cost as uncertain. The trace pass alone cannot explain this variance.
