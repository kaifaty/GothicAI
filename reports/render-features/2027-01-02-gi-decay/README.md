# How long light survives in a closed room

[Issue #3156](https://github.com/kaifaty/GothicAI/issues/3156) continues the [response measurements](../2026-12-29-gi-response/README.md) on 7e0368065. The production probes update 32 of 256 directions each turn at both measured rates. A visible probe replaces its directional cache in eight frames and an offscreen probe in sixteen. Each hit can read last frame’s irradiance at another probe or its own. In a bright enclosure (reflectance clamped to 0.95), a small loss per bounce lets old light circulate through many cache rotations. SH history adds a 100 ms filter at each step. The usual 33% reset catches large changes but misses a gradual fade.

## Measurements

After moving the lamp and letting it settle, turn it off immediately after moved9. The direct term vanishes by the first sample. Measure linear ambient Y before postprocessing in the 16 cm gap. Time to 10% is the first sample after which all remaining samples stay at or below 10% of moved9, without subtracting the last sample. The samples give upper bounds. The check is stricter than the visible threshold of 0.0004 for matte walls. [Paired curves](curves.csv) include frame counts and display values.

| White wall texture | GI steps/s | Original | Coherent change | Original remaining at 6.4 s | Coherent remaining at 6.4 s |
| --- | ---: | ---: | ---: | ---: | ---: |
| 200 | 30 | 12.0 s | 8.8 s | 29.06% | 17.66% |
| 200 | 60 | 8.0 s | 4.4 s | 14.76% | 3.95% |
| 128 | 30 | 2.0 s | 1.6 s | 0% | 0% |
| 128 | 60 | 1.6 s | 1.6 s | 0% | 0% |

A second 30 Hz pair in reverse order reproduced 360 and 264 GI frames with 29.05% and 17.65% remaining at frame 192. Across the four bright-room regions the time fell from 9.6–14.0 s to 7.6–10.8 s at 30 Hz. At 60 Hz the gap still took 264 frames with the candidate. At 30 Hz, refreshing all directions on scheduled frames took 5.2 s, at eight times the relighting samples per established probe. Keeping the original schedule and dropping SH history unconditionally took 8.8 s. The [earlier single-bounce control](../2026-12-27-gi-decay/README.md) reached zero within 15 frames but retained only about 2.5% of the lit gap signal. That control predates this build.

## Coherent change

The [shader change](../../../Jivat/shader/lighting/rt/probe_lighting.comp) uses the six existing axis tests. For a smaller change it takes the new SH estimate when all six axes brighten or all six darken by more than 0.5%, above the noise floor, with time advancing. Other gradual changes retain blending. It adds no rays, textures or dispatches. A single sign agreement can also describe a flickering light.

Compare the lamp-on endpoint to the mean of [two archived PT samples](../2026-12-29-gi-response/gap.csv) on the same white side. In the gap at 30 Hz, PT Y was 0.10405, baseline 0.09372 and candidate 0.09379. Absolute relative Y error fell from 9.93% to 9.86%. At 60 Hz it fell from 10.32% to 9.63%. No Y, RGB or rear-wall contrast error across four regions grew by more than the 2 percentage point allowance. PT checks the endpoint only.

## Replay

For diagnostics apply [response.patch](../2026-12-29-gi-response/response.patch) then [study.patch](study.patch) to 7e0368065. Use the same Windows Vulkan RTX 3080 setup as #3142 at 800×600. Keep an empty game override directory. In the standalone [room](../2026-12-26-gi-baseline/room.py) use the red-side lamp, LAMP_EVENTS=1 and [room.bench](room.bench). For matte replace only GI_WHITE.PNG with solid RGB 128. Use one process per capture. Set JIVAT_STUDY_60=1 for 60 Hz and unset for 30. Name runs material-rate-mode-repeat (red or matte, 30 or 60, mode below, a or b).

JIVAT_DECAY selects 0 baseline, 1 full relight, 2 instant SH, 3 single bounce (historical comparison only), 4 coherent. For each run save log.txt as game.log and run the [reader](../2026-12-29-gi-response/scan.py) on its directory into a CSV of the same name. Run `python curves.py red-*.csv matte-*.csv`. For timing use clean 7e0368065 and the same base with only the change to probe_lighting.comp from #3156.

## Motion and light changes

Run the [torch sequence](../2026-12-29-gi-response/torch.bench) with deterministic on prepended and repeat without both equip commands, once per mode (0 and 4). Unset LAMP_EVENTS and use the empty overrides from #3373. Compare each torch run to its own unlit control. The largest initial difference was 0.00000614 for 0 and 0.00000469 for 4. Both are below 0.0001. Mixing controls between modes would violate this tolerance. From hold5, apply the [same settling rule](../2026-12-29-gi-response/settle.py) within each pair.

| Region | Frames to settle (0 / 4) | Unlit ambient CV, last three (%) | Unlit display standard deviation, hold and off (levels) |
| --- | ---: | ---: | ---: |
| Curtain | 24 / 24 | 2.345 / 2.846 | 0.547 / 0.646 |
| Barrel | 24 / 24 | 1.791 / 2.160 | 0.113 / 0.125 |
| Crate | 24 / 24 | 2.123 / 2.448 | 0.175 / 0.190 |
| Stone | 24 / 24 | 2.499 / 3.135 | 0.457 / 0.526 |
| Beam | 48 / 24 | 2.124 / 2.420 | 0.301 / 0.364 |

The final ambient error against each matching control stayed below 0.000004. In the control without the torch, existing animated lights still vary. Mean Y on the curtain over hold and off changed from 0.02177 to 0.02173. Its standard deviation rose from 0.000486 to 0.000594. All five regions show increased temporal variation, including the crate with effectively zero direct term. Sparse images cannot determine how much of this is visible noise versus a faster response to real source changes. The fixed lamp in the room did not show a similar increase.

For each mode run [magic](../2026-12-29-gi-response/magic.bench) with deterministic on. After after7 wait 3000 ms for tail13, then 4000 ms per shot through tail41. Wait 300 ms, then append [jump](../2026-12-29-gi-response/jump.bench) from view full. In scan.py use `regions = {**TAVERN, **HUT}` for this combined run. Apply the tavern masks to the first sequence and the hut grid from noon. On stone the indirect signal rises by cast12, three frames after cast11. Direct Y at tail13 differs (0.22342 / 0.00794), so that pair cannot isolate the time from extinction ([#3534](https://github.com/kaifaty/GothicAI/issues/3534)). At tail17 direct Y agrees and ambient is 0.01102 / 0.01086. After the clock jump r1c7 settles by frame 9 in both. The jump follows the spell in the same process, unlike the standalone hut test.

## Cost and next test

One exclusive RTX 3080 reservation, Windows Vulkan 1920×1080. Use the [same seven segments](../2026-12-29-gi-cost/perf.bench) and [sampling procedure](../2027-01-02-gi-ao/guard/README.md#gpu-cost) as #3503. Each route covered 546.18 m in 27.316–27.322 s. A is the #3512 executable and B adds only the production shader change. Compare means of run percentiles in ms.

| Metric | A1 | B1 | B2 | A2 | Change |
| --- | ---: | ---: | ---: | ---: | ---: |
| GPU median | 6.05930 | 6.07848 | 6.11002 | 6.09306 | +0.30% |
| GPU P95 | 7.47938 | 7.42163 | 7.47119 | 7.46923 | −0.37% |
| Interval median | 5.90030 | 5.92380 | 5.96780 | 5.93700 | +0.46% |
| Interval P95 | 7.62683 | 7.64088 | 7.68269 | 7.79720 | −0.65% |
| GI-Integrate median | 0.75981 | 0.76186 | 0.76288 | 0.74752 | +0.00870 ms |
| GI-Integrate P95 | 0.99021 | 0.97382 | 0.96973 | 0.95642 | −0.00154 ms |
| Async-wait P95 | 1.48275 | 1.62918 | 1.75206 | 1.48275 | +0.20787 ms |

Full GPU times passed the 3% limit. The wait increase concentrates on fast traversal (P95 1.609 / 1.756 / 1.934 / 1.595 ms). GI-Integrate P95 on that segment was 0.951 / 0.899 / 0.920 / 0.898 ms. Check queue overlap on that route in the next comparison. These times overlap and do not establish the cause.

## Decision

Use the six-axis rule in the probe integration shader. The first stable sample after moving the lamp was never later for any of the four regions at either rate or reflectance. At 30 Hz in the bright room the gap took 96 frames and the others 192 in both builds, using the median of moved7–9 as the endpoint. Across the room and game controls, the largest increase in the last three samples’ ambient coefficient of variation was 0.636 percentage points on stone without the torch. This remains within the [one percentage point allowance](../2026-12-29-gi-response/README.md#decision-and-limits) even before allowing for repeat spread.

The paired move0, move1 and move2 views show the moving torch with comparable contact shadows. Direct lighting differs during motion, so pixel differences there cannot be attributed to probe filtering alone. [Follow-up #3535](https://github.com/kaifaty/GothicAI/issues/3535) compares consecutive frames with animated and fixed lights and revisits the wait on fast traversal. Keep the 30 Hz and 60 Hz response gains as controls.

### Torch moving past the curtain

Crops at (310,110) from the 800×600 captures. The curtain enters shadow in both sequences.

| Shot | Original | Coherent change |
| --- | --- | --- |
| move0 | ![Original before shadow](roi-0-0.png) | ![Coherent before shadow](roi-4-0.png) |
| move2 | ![Original in shadow](roi-0-2.png) | ![Coherent in shadow](roi-4-2.png) |
