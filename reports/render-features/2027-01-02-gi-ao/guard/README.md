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

The production logs agree on benchmark events, but do not record each camera matrix. The linear comparison also checks camera records. The RT-off, GI-off smoke reached shade-feet. IrrC with volumetric clouds stopped in prepareSurfels before the first shot ([#3511](https://github.com/kaifaty/GothicAI/issues/3511)). Comparison with the unmodified executable and matched GPU timings are pending.
