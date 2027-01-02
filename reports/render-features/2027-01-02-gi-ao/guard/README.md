# Keeping the boot contact in a field

[Issue #3503](https://github.com/kaifaty/GothicAI/issues/3503) continues [the plant study](../README.md). The earlier paving and object controls had no plants next to the boots. A foliage hit rejected on soil also affects the AO reconstructed at the boot boundary.

## Rule

Retain the original short AO test near visible instances. At world or plant receivers check four 2×2 groups of cached depths, four to five AO texels to the left, right, above and below. The groups are rotated around the receiver. This samples beyond the four display pixels of the measured contact and the three-pixel blur radius at half resolution. An untagged value below the bits of 1.0 indicates visible geometry outside the world and plant classes. The test deliberately protects objects as well as actors. It uses no texture names or additional buffers. Away from such samples, keep the plant rule. World pairs still skip each other.

This is a sparse screen-space test. Thin silhouettes can fall between taps. Unrelated foreground or background instances can reduce the benefit. The footprint in scene units depends on depth and resolution. Full-radius AO ignores both tags.

## Linear comparison

Start with `91c010632`. For diagnostics only, apply the stack from [#3496](../../2027-01-02-gi-card/README.md) and [plant.patch](../plant.patch). Run [feet.bench](feet.bench) with the settings from [#3501](../README.md), first with JIVAT_SSAO_STUDY=0 then 4. For the third run add [guard.patch](guard.patch) with study 4. Use separate processes. Run `python feet.py BASE PLANT` and `python feet.py BASE GUARD` on directories with the logs and raw run subfolder. Inspect the views for occluded boots. Both positions include crops. Use the four rows either side of the lowest continuous visible boundary of tags 48 and 10 in the central area. The far control samples visible soil 41–44 rows lower. These view-dependent tags define measurement masks only.

Require ≥90% retention of the original attenuation on each side in all nine shots. As in #3501, attenuation is one minus the ratio of mean linear indirect luminance to its unit-AO counterpart. Factor columns separately use unweighted mean occlusion. [Plant](plant.txt) retained as little as 80.62% on boots and 46.61% on soil. [Guard](guard.txt) raised the minima to 95.91% and 91.32%. The weakest soil strip, edge-turn3, retained 88.79% by the unweighted measure. The farther soil still brightens. The original boot shadow and plant occlusion cannot be separated completely by this measurement.

Repeat the field survey with guard and study 4. Use the original #3496 capture and [score.py](../score.py) as in #3501. In [fields.txt](fields.txt) the plant column now denotes the guarded capture. Grain MAE on Lobart is .004466/.004454 against .005778/.005804 before filtering and .004447/.004436 with plant. Soil MAE is .001590/.001613 against .002244/.002281 and .001590/.001613. Tile luminance is .030994/.029873 against .029439/.028563 and .030994/.029873. Q before #3493 gave .018154/.016538. Onar and Sekob grain MAE and P95 improve over the unfiltered base. Mean absolute change in error between the two grain samples remains below baseline on all three fields.

## Production builds

Use the original and modified shaders without the diagnostic stack. The original executable was reused from #3493 after matching its engine source patch against this baseline. Run [game.bench](game.bench) at 1280×720 on stock Gothic II with the survey settings, JIVAT_SCENE_PT and JIVAT_SSAO_STUDY unset. For [room.bench](room.bench) at 800×600 use [the partition package](../../2026-12-29-gi-leaks/rooms.py) with four fixed copies of its lamp at (0,150,125), (800,150,125), (1600,150,125) and (2400,430,100) cm, with distinct names and keys. Unset JIVAT_LIGHT_FREEZE in the rooms. No lamp events are required.

Run [display.py](display.py) with NumPy and Pillow in the parent directory of base-game-gi, fix-game-gi, base-room-gi and fix-room-gi. [Output](display.txt) gives mean signed change, MAE, P95 absolute change, largest absolute 8×8 mean change and mean absolute change of the difference from the preceding shot in display luma levels. Compare the last value only within a continuous camera sequence. On the dark side of sealed partitions the largest cell change was .0033 levels. The aperture retained its light. On paving and under objects frame MAE stayed below .021 levels. No new separation or flashes were apparent in paired boot views. These discrete samples cannot exclude flicker between captures.

The production logs agree on benchmark events, but do not record each camera matrix. The linear comparison also checks camera records. The RT-off, GI-off smoke reached shade-feet.

## IrrC replay

For [#3511](https://github.com/kaifaty/GothicAI/issues/3511) use the start of [ao-game-gi.bench](../../2026-12-29-gi-response/ao-game-gi.bench) through the first shade-feet shot followed by a 400 ms wait. Set JIVAT_RT=1, JIVAT_GI=2 and leave volumetric clouds and async compute on. On Windows Vulkan the original executable and the AO-only change both exited with -529697949 before capturing the shot. Only the latter stack had engine symbols. Tempest rejected a compute pipeline in prepareSurfels while the cloud resolve graphics pass was still open.

End the graphics pass before the first surfel dispatch every frame. Free-list initialization runs only once, then the update dispatch comes first. The combined build reached shade-feet and exited normally at 1280×720. The log confirmed gi = 2, ray queries, volumetric clouds and async compute. This checks execution, not IrrC lighting accuracy. The GI-off capture above predates the fix and returns before the changed code.

## GPU cost

Windows Vulkan, RTX 3080, 1920×1080, stock Gothic II, one exclusive reservation. Run [the seven segments](../../2026-12-29-gi-cost/perf.bench) with JIVAT_RT=1, JIVAT_GI=1, JIVAT_GI_JUMP_RESET=1, JIVAT_RENDER_PIPELINE=0 and JIVAT_EYE=0. All four routes covered 546.18 m in 27.320–27.323 s. A is the original engine, B includes the contact guard and the IrrC fix.

Use samples_from_profile in scripts/perf_report.py. Combine the seven segments per run. Use all frame intervals and keep GPU samples with timings for both GI-Integrate and GI-Ambient-Half (over 95% valid in every segment). Compute each percentile per run and compare the two means. Reject a full GPU median or P95 increase above 3% outside baseline spread.

| Metric (ms) | A1 | B1 | B2 | A2 | Change (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| gpu P50 | 6.06560 | 6.10312 | 6.06880 | 6.08976 | 0.00828 |
| gpu P95 | 7.49820 | 7.48930 | 7.41392 | 7.41432 | -0.00465 |
| interval P50 | 5.88840 | 5.93410 | 5.88510 | 5.89990 | 0.01545 |
| interval P95 | 7.71888 | 7.64973 | 7.62320 | 7.65660 | -0.05128 |
| SSAO P50 | 0.09626 | 0.09318 | 0.09523 | 0.08602 | 0.00307 |
| SSAO P95 | 0.16179 | 0.16589 | 0.16282 | 0.13722 | 0.01485 |
| SSAO-depth P50 | 0.02458 | 0.02458 | 0.02355 | 0.02458 | -0.00051 |
| SSAO-depth P95 | 0.06963 | 0.03482 | 0.04198 | 0.03174 | -0.01229 |
| SSAO-blur P50 | 0.10650 | 0.09933 | 0.10035 | 0.10752 | -0.00717 |
| SSAO-blur P95 | 0.12288 | 0.11469 | 0.15974 | 0.12288 | 0.01434 |
| Async-wait P50 | 0.67379 | 0.71578 | 0.65536 | 0.64307 | 0.02714 |
| Async-wait P95 | 1.56467 | 1.58925 | 1.57082 | 1.62611 | -0.01536 |
| GI-Integrate P50 | 0.74650 | 0.74240 | 0.74035 | 0.72602 | 0.00512 |
| GI-Integrate P95 | 0.94249 | 0.97587 | 0.91443 | 0.89805 | 0.02488 |

GPU median rose 0.14% and P95 fell 0.06%, both within baseline spread. Forest had the largest segment P95 increase, 5.292 to 5.354 ms. SSAO P95 rose 0.015 ms against 0.025 ms between baseline runs. Blur P95 rose in B2 only. The stages overlap other work, so their times cannot be added to predict frame cost. Two pairs on one GPU do not establish the cost on other hardware.
