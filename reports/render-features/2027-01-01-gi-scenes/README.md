# Indirect light in 24 game views

[Issue #3145](https://github.com/kaifaty/GothicAI/issues/3145) asks which probe errors remain visible after game postprocessing. The sample deliberately includes known problems. Its frequencies describe these views only.

## Reproduction

Use `f09390fd6` with Q and the [slab fix](../2026-12-29-gi-leaks/motion.md#slab-corner-on-production-q). Apply [receiver.patch](receiver.patch) in a disposable checkout and build Gothic2Notr for benchmarks. The patch repurposes the diagnostic PT pipeline. Do not use `toggle pathtrace` with it. The stock toggle exits before part of the normal postprocessing.

Run [scenes.bench](scenes.bench) twice with Gothic II, NEWWORLD.ZEN, seed 73013, Vulkan, RTX 3080, Windows, 1280×720 and no content overlay. Use these settings in both processes.

```text
JIVAT_RT=1
JIVAT_GI=1
JIVAT_GI_JUMP_RESET=1
JIVAT_LIGHT_FREEZE=1
JIVAT_EYE=0
JIVAT_RENDER_PIPELINE=0
```

Leave `JIVAT_SCENE_PT` unset for GI and set it to 1 for PT. Each view settles for 6.5 seconds and holds for 2.5 more before the first shot. Repeat after 500 ms of bench time. The cameras come from [GI reference](../../../scripts/bench/gi-reference.bench), [sunset](../2026-12-29-gi-response/sunset.bench), [low sun](../../../scripts/bench/streaming-shots-low-sun.bench) and [fields](../../../scripts/bench/crop-fields.bench). Both processes log frame, game time, PT shot index, listener position, forward vector and rain intensity. Require all 48 records to match except for the expected PT index. Position in the output CSV is the camera's listener point in cm. Time is the first shot's engine day clock, with the requested hour in the bench.

On each PT shot trace 32 independent cosine-weighted paths per opaque pixel from its rasterized position and normal, starting at bounce one. Replace only the diffuse probe term including its contact AO. Keep primary albedo, direct lighting, material and reflection handling, fog and the normal game screenshot pipeline on both sides. Eye adaptation is off. Exposure still follows the sky. Lamp animation is frozen. This estimates indirect light on a common visible surface. Secondary rays still depend on TLAS coverage, sampled materials, a small normal offset and PT's sky model. Dynamic geometry and transmission can differ. This is neither a complete path-traced image nor a measurement of temporal stability in play.

The PNGs measure a single-frame substitution with normal TAA (sharpness 0.75, mip bias −0.5). TAA inherits GI history from the preceding frames. This can hide differences relative to a continuously path-traced sequence. Check the linear pass before concluding that similar screenshots imply similar lighting.

The first PT run was discarded. Reusing the probe renderer did not populate the separate stochastic lamp tree required by PT. The corrected patch builds both structures on PT shots in `prepareLightsBvh`. GI shots follow the original path.

## Scoring

Run `python compare.py GI_DIR PT_DIR OUTPUT_DIR` with NumPy and Pillow. Each input contains the game log (`log.txt`), `bench.log`, shot PNGs and `run/indirect-N.rgba16f` saved before postprocessing. Keep the full captures and inspection sheets outside Git. Each overview shows GI on the left and PT on the right. Crops show both GI samples followed by both PT samples.

Apply Rec. 709 luma weights to the display codes. Average 32×32 cells over the two repeats per mode. The grid covers 1280×704, excluding the last 16 rows. A cell counts if the absolute GI minus PT difference exceeds both three display levels and three times the sum of the two within-mode absolute repeat differences. Large cells also reach ten levels. The CSV gives counts out of 880, coordinates and signed difference for the strongest passing cell (largest absolute difference if none pass), repeat noise and corresponding linear ambient pass values. That pass can also include shared material terms. Two repeats screen out obvious changes but cannot guarantee convergence. Check the visible extent and linear response before attributing a difference to GI.

## Results

All 48 corrected PT shots matched the archived GI records in camera pose, frame number, game time and rain (zero). The only build change enabled the lamp tree on PT shots. [Measurements](views.csv) include all 24 views for audit. Exclude `low-sun-forest` from the counts below. Almost the entire frame is black on both sides (mean 0.50 and 0.45 out of 255), so it tells us little about the forest.

In 21 of 23 usable views the mean absolute difference of cell averages stayed below one display level. Local errors survived the repeat test in 243 of 20,240 cells (1.20%). Ten reached ten levels, nine in the grain at Lobart's farm. The other was on a dark hut exterior. The sign changes between the grain and the interiors, so a global brightness adjustment would harm one of them.

| Scene group | Views with passing cells / usable | Passing cells | At least 10 levels |
|---|---:|---:|---:|
| Interiors and doorways, first eight views | 8/8 | 98 | 0 |
| Harbour, market and three hut checks | 5/8 | 23 | 1 |
| Daytime forest and caves | 4/4 | 35 | 0 |
| Fields | 2/3 | 87 | 9 |

The table describes visibility in the paired frames and native crops. Low means a small local difference or matching overall appearance. Moderate means a visible regional difference. A flag can still be inconclusive about the cause. The last three CSV fields show linear GI and PT means at the selected cell and the sum of their absolute repeat differences. Only the night cave peak fails the additional check that the linear difference exceed three times this sum.

| View | Assessment | Observation |
|---|---|---|
| interior-night-1 | Low | Candle pool and character read similarly. GI lifts the dark timber. |
| interior-night-2 | Low | Shelving is slightly brighter with GI. |
| dusk-hut | Low | Lit wall and shadow boundary agree overall. A few dark boards differ. |
| hut-day-2 | Low | GI lifts the area around the wheel. The doorway remains legible. |
| stable-day-1 | Moderate | The foreground rails and shaded floor are lighter with GI. |
| stable-day-2 | Moderate | The shadow under the bed near the rails is lighter with GI. |
| farmhouse-day-1 | Low | Similar transition from the red interior to daylight. |
| farmhouse-day-2 | Low | The table and rug retain their contrast. One flagged cell. |
| harbour-night-1 | Low | Both lamps and the pool of light agree. No passing cells. |
| harbour-night-2 | Low | Subtle lift on the timber at the left. |
| forest-1 | Low | Small differences in the shaded vegetation. |
| forest-2 | Low | One darker GI patch under the canopy. |
| cave-day-1 | Low | The transition at the cave mouth looks similar. |
| cave-night-2 | Inconclusive | The ceiling near the fire is noisy in PT. Keep the display counts but do not infer a transport error. |
| market-day | Low | Good agreement on paving, awning and gate. No passing cells. |
| leak-lamp-night | Local | One bright GI cell at the upper plank edge (+10.58). The pair alone cannot establish light crossing the wall. |
| leak-fire-night | Low | Similar light on the outer boards. One passing cell. |
| leak-sun-day | Low | Slight lift around the shaded wall. Sunlit threshold stays distinct. |
| low-sun-market | Low | Small differences on the facade. Torch pools agree. |
| low-sun-harbour | Low | Similar silhouette and dark masonry. No passing cells. |
| low-sun-forest | Excluded | Too dark to assess at the captured exposure. |
| lobart-eye | Moderate | GI darkens a band of grain. The largest cell difference is −21.61 levels at (480,384). |
| onar-eye | Low | Open soil and distant vegetation agree. No passing cells. |
| sekob-eye | Low | Two small differences near the field edge. |

## Priorities

1. Check the grain in [#3486](https://github.com/kaifaty/GothicAI/issues/3486). At the peak the linear ambient pass gives 0.01617 with GI and 0.04809 with PT. Their combined repeat spread is 0.00381. Verify coverage of the thin cards in the ray scene and the foliage material response before treating PT as ground truth.
2. Keep the shelf and wheel investigation in [#3366](https://github.com/kaifaty/GothicAI/issues/3366). Add the stable as a cross-check for the same sign of error. The two strongest stable cells differ by +9.15 and +9.76 levels. These peaks do not replace the original fixed masks. Retain the opening and contact controls in [#3372](https://github.com/kaifaty/GothicAI/issues/3372).
3. Keep Screen Probe Gather paused. Reconsider it only if repeatable missing contact detail or light bleeding at thin boundaries remains visible in motion after matching geometry, materials and exposure, and a screen-space prototype fixes those same regions within the frame budget. These stills give no reason to replace the probe path across the world.
