# Indirect light and path length

[Issue #2755](https://github.com/kaifaty/GothicAI/issues/2755) revisits [the ceiling test](../2026-12-27-gi-ceiling/README.md) for [#2661](https://github.com/kaifaty/GothicAI/issues/2661). The goal is to compare the same light transport at fixed exposure. A longer accumulation only reduces sampling noise for the paths the tracer actually visits.

## How it works now

The diagnostic [path tracer](../../../OpenGothic/shader/lighting/pt/pathtrace.frag) evaluates up to 129 intersections including the first visible surface. From the sixth intersection onward it uses [Russian roulette](https://pbr-book.org/4ed/Light_Transport_I_Surface_Reflection/A_Better_Path_Tracer) with probability of continuing equal to the largest throughput component capped at 1. Multiply throughput on surviving paths by the reciprocal probability. This preserves expected contributions up to the cap, including color in strongly tinted rooms. It avoids deciding the fate of local lamp paths using the brightness of sunlight. Use the existing `toggle pathtrace` bench command to enter and leave this mode. Normal GI and exposure are unchanged.

[Probe relighting](../../../OpenGothic/shader/lighting/rt/probe_lighting.comp) adds incident light from previous frames at each diffuse hit. Previously PT stopped at five intersections. Dropping direct light at the first one for the indirect comparison left four orders of lamp reflection. Both methods cap secondary diffuse albedo at 0.95. At a constant reflectance of 0.95 in a uniform closed field, four orders capture only 1−0.95⁴ of the infinite indirect sum, while 128 capture 1−0.95¹²⁸. This example motivates the depth sweep. It cannot predict individual pixels in a room with a red wall.

## Plan and log

Use the [baseline protocol](../2026-12-26-gi-baseline/README.md) on `dad39b382` and apply [linear.patch](../2026-12-26-gi-baseline/linear.patch) for measurements only. The room uses an RTX 3090 at 640×480 with fixed 30 Hz simulation, offscreen limited to 15 FPS. Generate both [lamp positions](../2026-12-26-gi-baseline/room.py). Use [room.bench](../2026-12-26-gi-baseline/room.bench) for GI and change the 10000 ms wait to 16000 ms with `toggle pathtrace` before setting time for PT. Check 481 accumulated frames. Use one fresh process per variant. Average linear RGB and Rec.709 Y over the five [frozen rectangles](../2026-12-27-screen-gather/compare.py). The label blue denotes the former sky leak at the ceiling.

[Room data](room.csv) uses R and W for the wall nearest the lamp. Use the original shader for base (5 intersections) and cut (129). Disable the early break on sun-weighted throughput for noCut (5), mid (17), deep (65) and long (129). Compare with the corrected shader (rr) plus the same capture patch. The dark control removes the lights array entries. Use gi for the original 10 s wait and steady for 40 s.

| Region | GI 10 s | PT 5 | PT 17 | PT 65 | PT 129 |
|---|---:|---:|---:|---:|---:|
| Red side, seam | 0.10627 | 0.05485 | 0.10747 | 0.14138 | 0.14397 |
| White side, seam | 0.11649 | 0.05041 | 0.12242 | 0.15990 | 0.16249 |
| Red side, narrow gap | 0.14547 | 0.05186 | 0.13353 | 0.17718 | 0.17979 |
| White side, narrow gap | 0.07351 | 0.01284 | 0.06008 | 0.10183 | 0.10443 |

In all ten regions GI at 10 s exceeds the old reference and falls below PT 129. The sun cutoff alone does not explain the gap. This rules out a global reduction of probe intensity as a correction for these observations.

Across the ten regions the new tracer is within 0.18% in Y and 0.35% normalized RGB L1 of the 129-intersection run without roulette. The largest Y shortfall at 65 intersections is 2.49%. Both cutoff controls match at the recorded precision. The no-lamp capture has a full-frame peak Y of 0.0003685, below the [0.0004 working tolerance](../2026-12-27-gi-decay/README.md). It is not exactly black. The largest regional mean channel is 0.0000002.

Longer GI warmup reduces the shortfall. After 40 s the open wall is +0.98% and −2.71% from PT 129 for red and white sides respectively. At the seam it remains −19.92% and −22.83%, and in the narrow gap −14.73% and −21.30%. Slow convergence accounts for part of the difference. Spatial interpolation, limited direction sampling and contact AO still differ from tracing every pixel. These measurements do not separate those effects.

### Limitations

This is a finite reference with a cap, stochastic path termination, half-float accumulation and the existing approximate light sampling. Long paths can cost more than the old five intersections, especially in bright interiors. The room data uses one accumulation per configuration. Checking the estimator against the long run tests the effect of roulette, with no claim of independent samples or zero residual bias.

## Game controls

Use the [matched game protocol](../2026-12-26-gi-baseline/README.md#matched-geometry-rtx-3080) with the same masks and 1920×1080 drawable on RTX 3080. [Game data](game.csv) stores exposed linear indirect means. For each of gi1, pt1, gi2 and pt2 run the baseline quality script in a new process. Enable PT as in the baseline for pt1 and pt2. Double the 12000 ms waits for pt2. PT frame counts are 370/370/639 and 730/730/999. Compare gi1 to pt1 for the new screen gather baseline and gi2 to pt2 for repeat spread.

For gione omit only the `albedo * bounce(...)` addition in probe_lighting.comp. Keep the sky and direct lighting at probe hits. For ptone set numBounces to 2 with the same direct exclusion as pt1. This keeps sky on the outgoing ray and one reflected lamp or sun contribution. PT accumulated 714/735/1275 frames. The comparison isolates the first indirect segment approximately. Different accumulation counts, light sampling, receiver geometry, material filtering, AO and spatial interpolation limit attribution.

| Matched region | GI excess Y %, runs 1 / 2 | GI−PT, run 1 | gione−ptone | Share of gap |
|---|---:|---:|---:|---:|
| Shelf | 36.35 / 36.36 | 0.001210 | 0.001090 | 90% |
| Wheel | 37.23 / 35.99 | 0.002120 | 0.001885 | 89% |
| Upper board | 41.22 / 40.56 | 0.003172 | 0.003070 | 97% |
| Lower board | 33.75 / 33.13 | 0.001412 | 0.001225 | 87% |

The game excess persists even without probe feedback. A correction at the receiver must be evaluated directly on the matched masks. Treat the wheel detail as a subset. Keep it out of the four-region median. The tracer change corrects the high-reflectance reference and leaves the game discrepancy open for the spatial experiment.
