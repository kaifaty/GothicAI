# Indirect light after a source changes

[Issue #3142](https://github.com/kaifaty/GothicAI/issues/3142) measures the production probe path at `3355ea0f40885cbe607b5b38fd5c17c04ecdaae1`. The [capture patch](response.patch) was verified on this revision and c4e92da6e below. It adds two cleared half-float targets to a screenshot and logs the current GI frame and game clock. It also holds a pointer to the standalone test lamp for a single world lifetime. Use a fresh process for every run. Never use these passes in a timing run.

## Reproduction

Apply the patch with git apply. Build Gothic2Notr on the runner. Use RTX 3080, Windows, 800×600 drawable, native scale, sound and music off, fixed exposure, default contact AO and relighting. Set JIVAT_RT=1, JIVAT_GI=1, JIVAT_EYE=0, JIVAT_GI_JUMP_RESET=1, JIVAT_LINEAR_SHOT=1, JIVAT_RENDER_PIPELINE=0 and JIVAT_BENCH_VISIBLE=1. Use a fresh directory per run. Set JIVAT_BENCH_OUT to it and JIVAT_BENCH to the absolute scenario path. Run from the run subdirectory. Save log.txt as game.log in the parent and keep bench.log, the PNGs and the two sets of raw captures. The runs of 29 December left `JIVAT_CONTENT` unset and used the installed content set. The runs of 30 December used an empty one, so the two series [cannot be compared](#comparable-runs-3373). For new runs point `JIVAT_CONTENT` at an empty directory. Use the native game base, `-window -devmode -nomenu -w NEWWORLD.ZEN -nointro` and the standard game postprocessing. Only the standalone package needs `--game` in place of the game installation and world.

| Runs | Input |
|---|---|
| torch2, torch3, dark1 | [Torch](torch.bench). For dark1 omit both equip commands and retain movement. |
| magic1, idle1, magic2, bolt1 | [Fireball](magic.bench). For idle1 omit press action, tap forward and release action. For magic2 append waits of 3000 ms and seven times 4000 ms with a shot after each before the final 300 ms. For bolt1 substitute ItRu_FireBolt. |
| jump2, jump3 | [Time jump](jump.bench). In jump2 there was no wait after shot before. The next shot replaced it. Compare from now. |
| yard-1, yard-2 | [Time jump in a yard](yard.bench), steps included. |
| sunset1, sunset2 | [Natural sunset](sunset.bench). Let the clock run through 21:33. |
| lamp1, lamp2, white1, black1 | [Room](room.bench). Generate the red-side [package](../2026-12-26-gi-baseline/room.py). Set LAMP_EVENTS=1 for lamp1, lamp2, fixed1 and fixed2 only. Move from X = −205 to +115 cm after shot 1 and switch off after shot 11. For white1 start on the white side, keeping the red wall. For black1 empty the lights array before loading. |

Run `python scan.py <run directories...> > measurements.csv` with NumPy and Pillow. The [reader](scan.py) validates completion, dimensions, finite samples and frame order. [Curves](measurements.csv) give exposed linear Rec.709 Y of the ambient pass (including contact AO) and local lamp pass separately. The last column is luma of the displayed PNG in code values. It includes postprocessing and other lighting. Direct sunlight is outside the lamp target. The two linear columns alone cannot reconstruct the final image.

Compare at matching shot names and use elapsed world milliseconds divided by 14.5 for simulated milliseconds within a continuous interval. At a clock jump start the interval at now. Report the first sample after which all remaining samples stay within the largest of 0.0004 linear Y, 10% of the initial excess and three population standard deviations of the last three residuals. Use simultaneous control shots for the torch and room. Use the last three night samples' median for the hut. For the jump, include cells where the noon to night change exceeds that band. Each delay is an upper bound at the sampling cadence.

## Torch

The item toggles a light on the hand. Its finite range enters the same light tree as the other lamps. [Probe hits](../../../Jivat/shader/lighting/rt/probe_lighting.comp) sample a local light with a shadow ray. The direct and indirect passes can see different contributions at the same pixel.

On the curtain the first sample at 33 ms already shows direct light. In torch2 the ambient excess over dark1 is 0.00036 at 33 ms and 0.00118 at 100 ms. Forward movement puts the curtain in shadow by move2. The direct term matches dark1 there while indirect light increases from 0.03330 before the walk to 0.03755 after it. Turning off the torch removes the extra light. At 400 ms the remaining difference is 0.00439. At 800 ms it is 0.00135, down from 0.01540. The displayed value at that point is 45.73 against 43.28. At the end it is 43.62 with the torch sequence and 43.61 in dark1.

Both repeats settle by 24 GI frames (800 ms) on the curtain, barrel, crate and stone. The beam takes up to 48 frames (1600 ms). The largest final absolute ambient difference among these five regions is below 0.00002. The changing flame makes a single still reference misleading.

## Closed room

The direct lamp term reaches zero on the first frame after switch-off. The gap still receives 0.08227 and 0.08183 in the two runs. At 3.2 s it receives 0.02488 and 0.02470. At 6.4 s it receives 0.00689 and 0.00672. Its displayed value falls from about 95 before switch-off to 12 at 6.4 s and 0.22 at 25.4 s, the same as the dark control. Moving the lamp changes the direct gap term immediately. The indirect gap settles to the white-side control by 3.2 s. The rear surface brightens from 0.14531 to 0.15511 while the side wall darkens from 0.09997 to 0.08117 in lamp1.

| Region | Move, first stable sample in s | Off, first stable sample in s | GI frames after off |
|---|---:|---:|---:|
| Narrow gap | 3.2 / 3.2 | 6.4 / 6.4 | 918 / 1022 |
| Wide gap | 1.6 / 1.6 | 6.4 / 6.4 | 918 / 1022 |
| Wall | 0.8 / 1.6 | 10.4 / 10.4 | 1582 / 1502 |
| Rear | 6.4 / 6.4 | 6.4 / 6.4 | 918 / 1022 |

This is a visible decay in a sealed cavity. [The earlier isolation study](../2026-12-27-gi-decay/README.md) found that the wall textures hit the reflectance clamp of 0.95. Previous-frame bounces survive many iterations. The renderer [updates groups of directions](../../../Jivat/common/graphics/renderer_gi.cpp) and filters the estimate with a time constant of 0.1 s. Clearing the history alone leaves the stored directions. The normal [bench clock](../../../Jivat/common/mainwindow.cpp) can skip simulation ticks on frames shorter than 5 ms. The GI frame counter still advances. The ordinary room runs therefore provide a time comparison but cannot establish a one-frame regression.

For fixed1 and fixed2 use the same red-side package and LAMP_EVENTS=1 as lamp1. Prepend `deterministic on` to room.bench without a streaming wait. Both repeats advance exactly 192 GI frames over the first 6400 ms after switch-off. The gap retains 28% then, compared with about 8% above. It crosses the band between frames 312 and 462 (10.4–15.4 s) in both runs. The two samples at frame 462 are 0.004009 and 0.004010. The final signal is still decreasing at 0.000764 after 25.4 s. The separate black control reads zero. Its different cadence limits comparisons of nonzero noise. This confirms the known slow convergence of highly reflective rooms. [#3156](https://github.com/kaifaty/GothicAI/issues/3156) tracks reducing that delay at low update rates.

## Spell light

An effect contributes through a light preset or an explicit light with positive range. Particle brightness alone cannot establish that the lighting tree received a source. The bench logged a physical impact for both fireballs. On the stone the lamp pass reaches 0.07332 at cast11 against 0.00795 without the cast. Ambient still differs by less than 0.0001. Three frames (100 ms) later it reaches 0.02603 and 0.02579 against 0.01090. The two ambient peaks at after4 are 0.05231 and 0.05243. Both lamp peaks at after5 are 0.44407. At after7, 10.2 s after release, the direct term is still 0.05187 against 0.00803. The image shows burning ground. Using this interval to time an indirect trail would include real source light.

At tail13 the local lamp term on the stone is back in its usual range but ambient is 0.04328. By tail17 (120 frames later) ambient is 0.01219 and stays within 10% of the peak excess around the idle baseline (median of its last three samples). There is no matched late control or exact extinguish timestamp. This bounds the observed tail only. FireBolt gives a shorter first pulse. The lamp peak is 0.07332 at cast11, followed by the ambient peak of 0.03592 nine frames later (300 ms). Both fall near the idle values by after3. Both rise again at after4. This run measures the cast, with no confirmed physical impact in the log. It cannot establish an isolated impact decay.

## Daylight

In the hut a noon to 22:00 jump logs a new probe lighting pass at the clock change. Ten and eleven of the 48 cells have enough signal respectively. All selected cells settle by 18 frames (600 ms) after now. The right edge of row two in jump2 dips to 0.00350 at the reset and returns to 0.00464 by d06. Its noon to night change is below the inclusion floor. The [reset](../../../Jivat/common/graphics/renderer_gi.cpp) reuses geometric hits while discarding old lighting.

In both sunset runs the clock passes [21:33](../../../Jivat/common/graphics/sky/sky.cpp) between sky9 and sky10 without a reset during the observation. The median absolute step over 48 cells is 0.000522 and 0.000516 linear Y. The largest step in mean displayed luma across those samples is 1.41 and 1.40 out of 255. The hut contains flickering lamps. This two-second cadence cannot rule out a single-frame artifact. [#3148](https://github.com/kaifaty/GothicAI/issues/3148) covers the separate GPU test whose two clock values precede sunset.

## Decision and limits

Keep the existing production settings. No missed light event, persistent torch offset or stale daylight exceeding the measured bounds was demonstrated. The sealed room remains a visible limitation. The two moving torch frames move0 and move2 show the shadow change on the curtains. The last three curtain samples have a displayed population standard deviation of 0.614 and 0.612 code values against 0.614 in dark1. This sparse flicker check cannot measure high-frequency flicker or separate every moving occluder.

For [#3143](https://github.com/kaifaty/GothicAI/issues/3143) match clocks, masks and GI frame counts. Retain the first stable sample and compare residuals at the same steps. Allow at most one extra GI frame beyond repeat spread and one percentage point of additional steady-state coefficient of variation beyond spread, following the [baseline](../2026-12-26-gi-baseline/README.md). Sample every frame near a disputed crossing before claiming a single-frame win. Check steady brightness separately against PT. Profile only the uninstrumented builds under quiet conditions.

Twelve game launches include one minimized Windows run that timed out before the first shot. All eleven valid game runs and six room runs finished. The first valid torch run logged completion in stdout and bench.log while the wrapper checked only log.txt. Verify bench.log for all runs. The Linux request was withdrawn before launch. The output contains 4369 region samples. No production renderer change or GPU timing claim is part of this study.

## Matched A and C response, 30 December 2026

[Issue #3143](https://github.com/kaifaty/GothicAI/issues/3143), c4e92da6ede4c7100aa75a57c0817933bd7a8f7f. No later stable sample in the qualifying regions with [C](../2026-12-30-gi-sun/README.md). This result covers sampled response only. Keep C for the narrow gap check before production integration.

Apply response.patch to both builds. For C also apply [trace](../2026-12-30-gi-wait/trace.patch), [read](../2026-12-30-gi-wait/read.patch) and [integration](../2026-12-29-gi-cost/integration.patch) in order. Use the Windows setup above. Prepend `deterministic on` to each script. Run the fixed red room with lamp events, torch, extended magic2 and jump with the wait after before. For magic2 label the eight extra shots tail13 through tail41 in steps of four. Use one process per variant and scenario, A then C. No new dark or idle controls were captured. Pass the eight folders to scan.py in this order, named respA-room-gi, respC-room-gi and likewise for torch, magic and jump. [All 935 pairs](matched.csv) have identical shot names, GI frames, world clocks and regions. There were 23, 31, 32 and 11 shots respectively per variant.

Use the stability band above. Count GI frames after start for the move and after moved9 for switch-off. The white1 control has different cadence, so also use each run's own median of moved7–9. For switch-off the black control is zero. For the torch count from hold5, for the spell from tail13 and for the clock jump from now. These are first stable observations, not exact crossing times.

| Test and region | A frames | C frames |
|---|---:|---:|
| Move vs white1, narrow / wide / wall / back | 96 / 192 / 192 / 312 | 96 / 192 / 192 / 312 |
| Move vs own endpoint, same order | 96 / 192 / 192 / 192 | 96 / 192 / 192 / 192 |
| Off, same order | 462 / 462 / 462 / 312 | 462 / 462 / 462 / 312 |
| Torch vs dark1, curtain / barrel / stone / beam | 24 / 24 / 24 / 48 | 24 / 24 / 24 / 48 |
| Fireball, stone | 120 | 120 |
| Noon to night, r1c7 | 18 | 9 |

**Room.** At frame 192 after switch-off the narrow gap retains 0.022753 / 0.022688 linear Y, falling to 0.004008 / 0.003958 at frame 462. [Slow decay](https://github.com/kaifaty/GothicAI/issues/3156) remains. At moved9, C is 3.73% darker in that gap (0.081163 → 0.078135, display 94.83 → 93.19). It is brighter at start (0.144095 → 0.146325). The wide gap at moved9 changes by less than 0.01%. The [previous PT](../2026-12-28-probe-sampling/full-white.csv) used another resolution and shadow origin. [#3372](https://github.com/kaifaty/GothicAI/issues/3372) needs a matched reference to determine whether the narrow gap lost accuracy.

**Torch.** The crate never settles against the original dark1. Before ignition its mean difference across base and still already measures −0.000723 in both variants. Subtract that per-region initial offset from both the hold5 excess and each off residual as a sensitivity check. Both variants then settle at 24 frames on the crate, with final absolute residual below 0.00002. Other crossings stay unchanged. This correction cannot replace a current unlit control.

**Magic.** Both projectiles hit at (8261.90, 307.27, 1870.76) cm. On the stone the lamp term reaches 0.07162 at cast11 and ambient rises to 0.02453 / 0.02469 three frames later. The source still lights the scene at after7. Compare tail13 onward with the median of the last three idle1 samples, using peak ambient minus that median as the initial excess. At tail17 ambient is 0.01083 / 0.01124.

**Jump.** Only r1c7 clears the signal floor in both runs. Its night residual in C at d03 is −0.000385, barely inside the 0.0004 band. The 11 cells selected in either previous jump show no later stable sample in C. Of all 48 cells, only r6c8 settles later (9 → 18 frames), below the signal floor. This does not establish a speedup. The [later repeats](#comparable-runs-3373) explain the lost signal and the dark control, and do not reproduce the later samples of A.

For the last three ambient samples of each series (moved7–9 for the room, excluding its decaying off tail), the largest increase in population coefficient of variation across the measured regions was under 0.02 percentage points. One pair per scenario limits repeatability. Sparse measurements can miss a single-frame regression.

## Comparable runs (#3373)

31 December 2026, b157d1b98 with response.patch, one build, RTX 3080, the Windows setup above, `deterministic on`. [All samples](comparable.csv).

**Cause.** The signal was lost to another content set, not to the fixed step or the renderer. Shots, GI frames and clocks of both series are identical. With the installed set the jump repeats jump3 within 0.000028 linear Y in every sample. With an empty set the same build returns to one responding cell. The installed set changes the hut and its materials: at noon the sun reaches the floor there (r6c3 displays 89 against 37) and the walls, barrel and stone reflect the lamps differently. In the tavern the new unlit control on an empty set agrees with the torch runs of 30 December before the event within 0.000005 in all five regions, the crate included. The offset against dark1 has the same origin.

| Runs of this build | Content | Before the event, largest difference | Between repeats | Responding regions |
|---|---|---:|---:|---:|
| Hut, against jump3 | installed | 0.000002 | 0.000028 | 12 of 48 |
| Hut, two repeats | empty | 0.000042 | 0.000051 | 1 of 48 |
| Yard, two repeats | empty | 0.000008 | 0.000023 | 45 of 48 |
| Torch, two repeats and two dark controls | empty | 0.000007 | 0.000167 | 5 of 5 |

**Time jump.** The [yard](yard.bench) lies in the shade beside sunlit ground and needs no content of ours. It keeps the grid of 48 cells, the shots and the 0.0004 band. All 45 cells are stable by GI frame 18 after now (600 ms) in both repeats: 43 by frame 9, r2c4 and r3c4 at frame 18. One cell (r6c7) crosses the band at frame 3 in one repeat and 9 in the other, one sample apart. The variation of the last three samples is 0.00–4.22%, the largest in the doorway lit by a candle. It differs between repeats by at most 0.01 percentage points.

**Torch.** The control now matches before the event, so no offset is subtracted. The curtain, barrel, crate and stone are stable at frame 24 after switch-off and the beam at 48, the same in both repeats and the same as in the first series. Against this control the 30 December runs of A and C give the same frames, crate included.

**Correction to the comparison of A and C.** In r1c7 both new repeats are stable at frame 9, as C was. The 18 frames of A came from one run whose samples d01 to d06 lag. The current renderer does not reproduce that lag. The step from 18 to 9 frames is no property of C.

Measure a pair with scan.py, then run [settle.py](settle.py). It stops when shots, frames or clocks differ, or when the runs or the control differ by more than 0.0001 before the event in the ambient or lamp term. It rejects both mixed pairs of the older series.

```
python settle.py jump comparable.csv yard-1 yard-2
python settle.py torch comparable.csv torch-1 torch-2 --control dark-1 dark-2
```

Limits: one GPU, one yard, samples 1–120 GI frames apart. The hut stays for comparison with the first series and needs the installed set of that date. Candidates for a new acceptance need both variants in the same content.

## White-side reference for the 16 cm gap

[Issue #3372](https://github.com/kaifaty/GothicAI/issues/3372). The change in the narrow gap **exceeds the two-point allowance**. The unchanged white-side PT signal is higher than both GI estimates. The darker result in C moves farther from it.

Use the [indirect PT build A](../2026-12-29-gi-leaks/motion.md#repeat-the-comparison) from 5f7fb8d4d7 with the corrected shadow origin at 800×600. Generate the same [shelf room](../2026-12-26-gi-baseline/room.py) with the white lamp position (115,150,135) cm from the start. Keep the red wall. Use GI off, fixed exposure, deterministic stepping and the same camera as room.bench. Insert `toggle pathtrace` before setting the clock. Replace everything after the camera command with two 15000 ms waits, each followed by a shot (white1, white2), then wait 300 ms. The capture patch resets accumulation after each shot. Its first lamp event would move the light after shot six. The two captures accumulated 451 and 450 frames in one process. This tests the final lamp position, not the transition.

Run `python gap.py > gap.csv` with [gap.py](gap.py) and scan.py next to gap-room-pt, respA-room-gi and respC-room-gi. Keep log.txt in all three directories alongside bench.log, in addition to the game.log copies for scan.py. Reuse shot 11 (moved9) of the matched runs above. The PT build predates those GI builds. The PT and RT lighting shader directories did not change between the revisions. The indirect GI target includes contact AO. The comparison does not isolate AO or estimate GI repeat noise.

[Results](gap.csv) use the mean of the two PT region means. Y error is absolute relative error. RGB error sums absolute differences and divides by summed reference RGB. Contrast is region Y divided by back Y, compared by absolute relative error. For each metric the allowance is the greater of two percentage points and the largest change in either GI variant's error when switching between the two PT samples.

| Narrow gap | A | C | PT mean | Increase in error |
|---|---:|---:|---:|---:|
| Linear Y | 0.081163 | 0.078135 | 0.104054 | 2.91 pp |
| RGB error | 22.37% | 25.37% | 0% | 3.00 pp |
| Contrast | 0.52649 | 0.50684 | 0.66102 | 2.97 pp |

Y error rises from 22.00% to 24.91%. The two PT means are 0.104098 and 0.104009. The corresponding change in Y error in the wide gap is just +0.0064 points. Within x = 275…474, y = 240…248, all 1800 pixels are darker in C, 1764 by more than 0.0004 linear Y. The row mean loss falls from 0.00530 at the top to 0.00133 at the bottom. Mean loss grows from 0.00273 at moved7 to 0.00303 at moved9. This is a local change that persists after the response has settled.

At 25 cm grid spacing the 167…183 cm opening contains only the row at 175 cm. A neighboring row at 150 or 200 cm can be behind a shelf. A rejected contribution may have crossed a real board. To distinguish that from an overly broad plane, compare the rejected segments against the finite boards at the half-resolution gather before reconstruction. Keep the sealed-wall and aperture controls from [#3367](../2026-12-29-gi-leaks/motion.md) when testing a correction.

## Isolating the 16 cm gap (#3372)

Keep C. At moved9, restoring **only unobstructed** segments rejected by the plane test changes none of the 1,800 gap pixels. Replacing the test with finite room solids gives the same result there. Removing the test entirely recovers A's brightness to within 0.000002 Y, including contributions across solid geometry. At start it makes the same gap darker (0.146337 → 0.144094). A constant boost would miss the direction change.

| Same probe data, moved9 | Narrow Y | Y error | RGB error | Contrast error | Wide Y |
|---|---:|---:|---:|---:|---:|
| C, replay | 0.078136 | 24.91% | 25.37% | 23.32% | 0.113968 |
| Planes off | 0.081161 | 22.00% | 22.37% | 20.35% | 0.113968 |
| Restore visible | 0.078136 | 24.91% | 25.37% | 23.32% | 0.113968 |
| Finite solids | 0.078136 | 24.91% | 25.37% | 23.32% | 0.113652 |
| C, full resolution | 0.078041 | 25.00% | 25.44% | 23.37% | 0.113994 |
| C, contact AO off | 0.093722 | 9.93% | 10.47% | 8.07% | 0.120563 |
| C, full resolution and AO off | 0.093608 | 10.04% | 10.56% | 8.12% | 0.120591 |
| PT mean | 0.104054 | — | — | — | 0.129338 |

Two effects have different origins. The added loss vs A is reproduced by the visibility test. The larger absolute shortfall vs PT already exists with planes disabled. Contact AO accounts for about 60% of the C-to-PT deficit in this view. Bypassing that multiplication also reduces Y error in the wide gap (11.88 → 6.78%), side wall (7.40 → 3.28%) and back wall (2.07 → 2.03%). The AO bypass is a diagnostic upper bound on the recoverable mean here. It cannot explain the residual 9.93% or establish that all contact darkening is redundant.

At 1,200 GI frames after the move, C reaches 0.078728 Y (24.34% error). The no-plane value is 0.081691. The difference persists. This single later sample includes a changing game clock and sampling variance. It does not measure a convergence limit. No frame timings were taken.

**Next experiment.** Check overlap of the 25 cm [contact term](../2026-11-16-contact-ambient/README.md) with geometry already represented by probes. Compare C against a shorter contact radius for static geometry. Preserve contact from actors and props absent from the probe scene. Check both lamp positions, the shelf edges, sealed partitions, the aperture and moving foot/ground contact. Keep the A error bands, response and paired GPU checks before release. Investigate the remaining pre-AO error separately.

### Reproduce the isolation

On `c8fa8ded4` apply the four patches for C above, then [isolate.patch](isolate.patch). This is a room-only game capture build. Use the same red-side setup and deterministic room script through `shot moved9`. Replace everything after that line with `wait 24600`, `shot late`, `wait 300` on separate lines. The lamp now switches off after shot 12. Leave half-resolution GI and contact AO enabled.

At GI frames 332, 794 and 1532 the build draws 16 cleared ambient targets after the queue join, without updating probe history between modes. The low two bits select C (0), no planes (1), restore visible (2), or test all surviving candidates against finite solids (3). The segment runs from the reconstructed point to the probe. The six room slabs and five boards are inset by 0.01 cm per face to ignore grazing contacts. Earlier candidate selection and normal checks still apply. Value 4 bypasses contact AO in the final material pass. Value 8 selects a full-resolution gather. The normal C draw is restored afterwards.

Run `python isolate.py` with [the reader](isolate.py), gap.py and scan.py in the parent of isoC-room-gi and the three previous capture directories. The [192 measurements](isolate.csv) use the same four masks and PT bands as gap.csv. The first 11 frame IDs and clocks matched A and C. All three mode-0 RGB images matched their normal captures exactly. The new moved9 C differs from historical C by 0.0000006 mean gap Y. The last column checks all three error limits vs historical A using the white-side PT pair. For late this is indicative only. Start has no matching PT in this comparison.

## Contact radius by occluder (#3372)

Keep C's visibility test. A 6.25 cm world radius with 25 cm for instances improves both gaps at both lamp positions. It preserves the measured **ground** contact under boots and props. The **boot** loses much of its own shading where it faces the floor. Keep this experiment as a reference for a two-sided test before shipping.

| Mean Y error vs indirect PT | A | C replay | World 12.5 cm | World 6.25 cm | Instances only |
|---|---:|---:|---:|---:|---:|
| Red side, narrow | 19.34% | 18.07% | 12.57% | 5.95% | 1.70% |
| White side, narrow | 22.00% | 24.91% | 19.79% | 13.64% | 9.93% |

In the white-side narrow gap, mode 2 lowers RGB error from 25.37% to 14.19% and contrast error from 23.32% to 11.86%. In the wide gap, Y error drops from 11.90% to 6.85% on white and from 10.89% to 5.78% on red. Side wall Y error rises by 0.76 and 0.67 points respectively. Both reduced radii pass all four regions at both endpoints against A using the bands above. Excluding world hits entirely also passes, but removes almost all shading from the boot. These [measurements](radius.csv) support excess attenuation by AO over already occluded geometry. They do not prove that the probe and AO rays hit the same surface or explain the remaining GI bias.

**Game controls.** Use the [strips](radius.py) selected on the displayed frames. Measure 100 × (1 − mean ambient Y / mean ambient Y with AO disabled) on exactly the same pixels. The target was to retain at least 90% of C's darkening at contact. Across eight foot support strips including four turns, mode 2 retains 99.23–99.98%. Four table strips by the mug, cup and candles match C to four decimal places. The open strip remains at zero. Globally halving the radius retains only 59.13% at turn2 and 82.38% by the cup. See [contact measurements](contacts.csv).

Additional strips **on** the boots in turn2 and turn3 show a limitation. At turn2, C darkens the boot by 20.72%, mode 2 by 3.75% and mode 3 by 0.28%. At turn3 these values are 25.09%, 5.26% and 0.05%. The occluder is the world even when the receiver is a character. There is no game PT target for these strips. Treat this as a change in contact appearance requiring review.

**Next test.** Require both the receiver and occluder to be world mesh before reducing AO. Compare mode 2 and world exclusion under this rule with A and C. Check the same strips on both sides of each contact, static edges, the moving camera, sealed partitions, the aperture and light response. Verify GPU cost separately. This diagnostic samples twice in some directions and does not establish a performance budget.

### Reproduce the radius sweep

Apply the four C patches above to `dc2584bb5`, followed by [radius.patch](radius.patch) alone. Run the fixed red-side GI setup through moved9, then wait 300 ms. Name it aoC-room-gi. Run [the game sequence](ao-game-gi.bench) as aoC-game-gi with the same GI build, stock content, 1280×720, JIVAT_LIGHT_FREEZE=1 and no lamp events. Keep linear capture on. The game script uses the [contact study](../2026-11-16-contact-ambient/README.md) locations. The two GI runs use one normal history and five independent SSAO histories. Their cleared ambient targets share the same probe data. Mode 0 is the normal linear shot. Modes 1 and 2 retain a 25 cm instance hit, otherwise resampling world geometry along the same direction at 12.5 and 6.25 cm. The original off-screen rejection still applies. Mode 3 counts world hits as misses. Mode 4 uses 12.5 cm globally. Mode 5 writes unit AO. The numbers are sphere scales, with samples distributed from 0.5 to almost 1.5 times the scale.

For this Windows RTX 3080 experiment only, a pair of negative zeros marks world mesh motion in the G-buffer. The test reads the same top-left texel as the depth copy. Signed zero can be lost or collide with other motion values. This proxy needs a reliable replacement in a production build. In the all-world room the selective and global 12.5 cm gap means agree, as do world exclusion and AO off. The C replay is within 0.000031 Y of the historical narrow-gap values.

Use the same **indirect-only PT build** as gap-room-pt for redAO-room-pt, changing the lamp's initial position to the red side and naming the shots red1 and red2. Both pairs accumulated 451 and 450 frames with a reset. Discard the first red attempt made with the GI diagnostic build, which included direct light and accumulated across shots. Run `python radius.py` next to these captures, the two historical GI runs, scan.py, gap.py and isolate.py. The script checks PT logs and both GI clocks. A and C in radius.csv are historical, 0 is the replay. Four launches including the excluded PT run. No production settings changed.

## Contact radius by surface pair (#3372)

Keep C's visibility test. Restrict the shorter radius to world receivers as well as world occluders. **Mode 1** retains the gap improvement of mode 2 while restoring boot shading. **Mode 4** gives the closest gap luminance in this room and has less margin at the sole. Keep both for the next comparison.

| Narrow gap, absolute Y error | Red side | White side | Boot darkening retained at turn2 / turn3 |
|---|---:|---:|---:|
| A, historical | 19.34% | 22.00% | — |
| C, replay (0) | 18.08% | 24.91% | 100 / 100% |
| World occluder 6.25 cm (2) | 5.96% | 13.64% | 18.11 / 20.96% |
| World pair 6.25 cm (1) | 5.96% | 13.64% | 100 / 100% |
| Skip world pair (4) | 1.71% | 9.93% | 100 / 100% |

Both candidates pass the [A bands](pair-room.csv) in both gaps and on both walls at each endpoint. Mode 1 increases side wall Y error vs C by 0.67 and 0.76 points on red and white. Mode 4 improves that wall. On red, mode 1 better preserves the narrow gap to back wall ratio (0.68% error vs 3.81%). On white, mode 4 wins (8.06% vs 11.85%).

[Edge strips](pair-edges.csv) cover the first and last two rows within each gap mask. Compare each to the remaining rows of that mask. All eight edge means stay below PT for both candidates. At the top of the narrow gap on white, the edge to center ratio error rises from 2.91% in C to 5.52% in mode 1. Mode 4 brings it down to 0.16%. These strips do not cover every board silhouette or rule out individual bright pixels.

[Game strips](pair-game.csv) pass the 90% retention target in both candidates. Mode 1 retains at least 99.82% on the eight original ground strips. Both match C on the four table strips and both boot strips to four decimals. The open strip remains at zero. Four additional 20×4 strips sample near the shoe boundary in turn2 and turn3. The lowest retention is just inside the sole at turn3, 98.62% in mode 1 and 91.60% in mode 4. The half-resolution trace, history and blur can still mix surface classes. The four turn samples check poses, with no claim about continuous flicker or PT accuracy in the game.

### Reproduce the pair comparison

On `f43d5d35c`, repeat the preceding C and radius patch sequence, then apply [pair.patch](pair.patch). Run the same two GI scenarios into pairC-room-gi and pairC-game-gi. Reuse both indirect PT pairs and historical captures from the radius sweep. Run [pair.py](pair.py) next to those directories with the updated radius.py and its dependencies. The previous radius reader still defaults to aoC-room-gi. Room and game clock sequences matched their respective controls. The normal shot is C (0). Modes 2 and 3 replay the previous occluder-only options. Mode 5 remains the unit AO control.

The shader checks the receiver at the actual depth texel used to start the SSAO trace. For a world receiver, mode 1 preserves an instance hit at 25 cm and otherwise tries a 6.25 cm world sample. Mode 4 turns a world hit into a miss. Other receivers keep the original trace. This still relies on the diagnostic signed-zero tag from the radius study. The mechanism does not distinguish every static object or guarantee classification on other devices.

**Next step.** Verify a reliable world mask against the tagged captures. Compare both pair options in static interiors with fine contacts, camera motion, partitions and the aperture. Keep the 90% floor on both sides of each contact and recheck light response. Time only a single production candidate per build against A and C in a quiet reservation. The six-history diagnostic cannot measure the cost of a shipping implementation.

## World surface mask (#3372)

The two pair options reproduce the signed-zero reference exactly in the same frame. [All 40 comparisons](mask.csv) had zero differing RGB pixels across 11 room shots and nine game shots. Comparing separate runs includes small lighting differences. The last column reports the mean absolute Y difference from the earlier pair captures, including those differences.

Use bits 1 and 3 of the RGBA8 diffuse hint together. The field after masking with 0x0A is 0 for ordinary instances, 2 for world geometry with the existing flat flag, 8 for the water flag, and 10 for the rest of the world mesh. Flat was already restricted to landscape geometry. Water writes the other flag separately. This preserves alpha testing and all other material bits. It identifies mesh ownership, including the room boards. Stationary instances still get the instance rule.

Both the G-buffer and visibility resolve write the field. The short AO pass reads the receiver's full-resolution depth texel and maps the sampled depth back to its source texel. The extra diffuse reads reuse an existing texture. An exhaustive CPU check of the decoder covered all 256 hint values. It cannot verify every writer or replace testing water and other render paths on target hardware.

### Reproduce the mask comparison

Start from `38cbe6a76` with C (trace, read and integration patches above). For diagnostics apply response, radius and pair in that order, then [mask.patch](mask.patch) and [mask-study.patch](mask-study.patch). Repeat the pair scenarios in maskD-room-gi and maskD-game-gi. Run [mask.py](mask.py) alongside the readers with the earlier pairC captures present. Modes 1 and 4 use the field. Modes 2 and 3 now implement the same respective pair rules using signed zero for both surfaces. The reader checks shot names and frame clocks.

For the single-pass timing candidate M, start with C alone. Apply mask.patch and [mask-run.patch](mask-run.patch). Mode 4 only counts instance-to-world, world-to-instance and instance-to-instance hits. It skips the second depth sample used by mode 1. M has one SSAO history and no diagnostic motion tag. Both patch sequences were checked against the exact built source diffs.

## Mask cost on the GI route (#3372)

One exclusive Windows RTX 3080 reservation ran A, C, M, C in order at 1920×1080.
All four completed the [seven segments](../2026-12-29-gi-cost/perf.bench).
The final traversal covered 546.176 m in 27.317–27.322 s.
An earlier interrupted reservation contributed no samples.
Use source `38cbe6a76` and the single-pass builds above, with JIVAT_RT,
JIVAT_GI and JIVAT_GI_JUMP_RESET set to 1, JIVAT_EYE and JIVAT_RENDER_PIPELINE
set to 0 and linear captures off. Save events.jsonl, run_meta.json,
frameprofile.csv and frameprofile.csv.gpu.csv in each run directory (maskA-1, maskC-1, maskM-1
and maskC-2). From their parent run [mask_perf.py](mask_perf.py)
with the repository's scripts directory on PYTHONPATH.

[Segment measurements](mask-perf.csv) are in milliseconds. Frame intervals
measure successive submissions. Display timing remains open in #3202.
For each percentile compare M with the mean of the two C percentiles.
Use their absolute difference as a repeatability check. One M sample run
cannot establish a confidence interval. GPU passes may overlap.

Each row takes the median of seven segment differences. The last column
counts segments where M exceeded the C mean by more than the C spread.

| Metric | M − A (ms) | M − C (ms) | Above spread |
|---|---:|---:|---:|
| GPU p50 | −0.2671 | +0.0457 | 4/7 |
| GPU p95 | −0.3031 | +0.0607 | 5/7 |
| Frame p50 | −0.2787 | +0.0452 | 4/7 |
| Frame p95 | −0.4400 | +0.0654 | 3/7 |
| SSAO p50 | +0.0236 | +0.0343 | 7/7 |
| SSAO-blur p50 | +0.0358 | +0.0323 | 4/7 |
| Async-wait p50 | −0.1843 | +0.0394 | 4/7 |
| GI-Integrate p50 | −0.3922 | −0.0118 | 0/7 |

M beat A for both GPU percentiles in every segment. Market frame p95
rose by 0.046 ms versus A. Against C, GPU p50 rose most during relight
(+0.183 ms) and forest (+0.137 ms). Relight frame p95 rose by 0.549 ms.
During relight SSAO itself added only 0.011 ms. SSAO-depth rose by
0.087 ms, Async-wait rose by 0.206 ms and GI-Integrate fell by 0.173 ms.
The markers suggest a change in overlap. They cannot isolate the cause.

Keep C as the speed reference and M as the mode 4 quality reference.
Next isolate the scattered full-resolution hint reads by caching the world
flag at the SSAO depth sample's resolution. Keep the shared early-depth
and Hi-Z copies unchanged. Check same-frame mask and contact parity first,
then inspect queue overlap during relight and forest against M, C and A.
Require the earlier partition, opening, response, water and moving-view
checks before release. This series measured neither mode 1 nor visual parity
of the single-pass build.

## Caching the world flag with AO depth (#3372)

K stores the world flag in bit 31 of an R32U texel alongside the remaining
bits of nonnegative window depth. The AO depth pass reads the hint at the
same top-left source pixel as depth. The ordinary depth copy for early depth
and Hi-Z retains its R32F pipeline. The goal is to remove scattered full-size
hint reads while matching M exactly before measuring performance.

Start at `d429b1bf0` with the diagnostic mask sequence above. Apply
[cache-study.patch](cache-study.patch). Mode 3 reads M's full-resolution
hint and original depth copy. Mode 4 uses the packed texel for both.
They use separate histories in the same frame. The normal linear capture
is C. Use the fixed red-side room (132 triangles in four chunks) at 800×600
and the contact sequence at 1280×720. Preserve the maskD logs for shot and
clock checks. Store the new runs as cacheD-room-gi and cacheD-game-gi.
Run [cache_compare.py](cache_compare.py) with argument `room` then `game`
beside the readers. The script writes all shot deltas before failing on
any RGB mismatch. The changed_vs_C column compares M with C. The strip counts use the regions from the pair study.

The first run used a different standalone package with 360 triangles.
All modes matched C, so this run was excluded. The corrected run used
the same red-side package as maskD. Both room runs count against the budget.

[All 11 room shots](cache-room.csv) matched exactly. In the
[nine game shots](cache-game.csv), 879 of 8,294,400 pixels changed
(0.0106%). Every shot had at least one difference. The largest absolute
linear RGB channel delta was 0.001373291 on cup-day-wide. All 19 measured
strips, including the open control, matched exactly. This covers the
sampled contacts only. Peak coordinates are zero-based from the top left.

The exact RGB check failed, so the series stopped after three process
launches. No performance result is available for K. The single-pass
[cache-run.patch](cache-run.patch) applies on top of M's mask-run.patch.
Its application was checked, but only the diagnostic build was compiled
and run. Keep M as the reference for mode 4 and C as the speed baseline.

M samples depth with hardware nearest filtering and maps the hint manually.
K computes one integer coordinate for both. Rounding near texel boundaries
could explain the sparse differences. Test this in the same game frames
by keeping K's cached class and replacing only its depth with M's
readSampleZ. In a second control keep M's class and read its depth with
the same explicit texel coordinate as K. If the first matches M and the
second matches K, isolate sampling before changing storage or tolerances.

## Depth sampling and cached surface class (#3372)

Changing only how the shader reads depth reproduced all 879 differing
pixels from #3415. Keeping hardware nearest depth and switching to the
cached class gave exact RGB parity with M across all 8,294,400 pixels.
The [per-shot counts](depth-game.csv) cover one diagnostic game launch
on Windows with an RTX 3080 at 1280×720. There was no timing run.

| Layer | Surface class | Depth lookup | Pixels different from M | Pixels different from K |
|---|---|---|---:|---:|
| 3 (M) | Full hint | Hardware nearest, R32F | 0 | 879 |
| 1 | Full hint | Integer fetch, R32F | 879 | 0 |
| 2 | Cached flag | Hardware nearest, R32F | 0 | 879 |
| 4 (K) | Cached flag | Integer fetch, packed R32U | 879 | 0 |

All layers use the same manual coordinate for the class of a sampled
surface. Layers 1 and 3 read the same R32F depth texture. Their difference
isolates the effect of replacing nearest sampling with an explicit texel
address. The two integer variants agree even with different storage.
A boundary rounding difference is plausible, but these captures do not
record the hardware texel address or establish which depth is more accurate.

Start with the paired K build on `d429b1bf0` above and apply
[depth-study.patch](depth-study.patch) after cache-study.patch. Repeat the
same nine game shots as depthD-game-gi. Keep cacheD-game-gi from #3415.
Run [depth_compare.py](depth_compare.py) with the earlier readers in their
parent directory. It checks shot names and frame clocks. Pair columns count
pixels with any unequal linear RGB component. M_K_previous counts old
differences and same_locations counts their intersection with the new
differences in each shot. M_K_peak is the largest absolute channel delta.
M_C checks that the selective AO still changes the baseline.

Keep layer 2 as the reference for cached classification. It uses two depth
resources in the diagnostic build. For the next single-pass candidate,
test nearest sampling of the packed depth while retaining the explicit
class coordinate. Check parity with layer 2 in the room and game before
comparing cost against A, C and M on a matched revision.

## Packed nearest depth and explicit class (#3372)

The new layer 1 matched M and layer 2 exactly at all 13,574,400 pixels in
[11 room frames](packed-room.csv) and [nine game frames](packed-game.csv).
K still differed from M at the same 879 game pixels as in #3415. The
selective AO changed the baseline C in every frame. This tests the linear
RGB output on one Windows RTX 3080. It does not measure frame cost.

Layer 1 obtains both values from the same R32U AO texture. It samples
depth with hardware nearest filtering at LOD 0 and clears the class bit
before converting the word back to float. For the class it fetches the
explicit integer texel as in K. The two lookups can address different
texels. Layer 2 retains the separate R32F depth reference. Layers 3 and 4
retain M and K. The diagnostic build still needs all reference resources.

Apply [packed-study.patch](packed-study.patch) after depth-study.patch on
the diagnostic sequence at `d429b1bf0`. Run the fixed red-side room at
800×600 and the contact sequence at 1280×720 into packedD-room-gi and
packedD-game-gi. Keep cacheD-room-gi and cacheD-game-gi from #3415. Run
[packed_compare.py](packed_compare.py) with argument `room` and then
`game` beside the readers. The script checks geometry in the room, shot
names, clocks, pairwise RGB differences and the previous M/K difference
locations. The peak column reports the largest absolute channel difference
from M. Pair columns count pixels and same_locations counts the intersection
of the current and previous M/K differences.

For timing, start from single-pass K on the same revision and apply
[packed-run.patch](packed-run.patch) after cache-run.patch. It keeps
the nearest depth lookup and only requests the explicit class for a hit
on a world receiver. Only patch application was checked for this build.
Compare it with A, C and M in one exclusive reservation, including relight
and forest. Repeat C to estimate spread.

## Single-pass packed cost (#3372)

One exclusive Windows RTX 3080 reservation ran A, C, M, P and C at
1920×1080. All four builds used `d429b1bf0`. Use the seven-segment route
and environment from the mask cost study. A is unmodified. Apply trace,
read and integration for C, then mask and mask-run for M, then cache-run
and packed-run for P. No diagnostic histories were built into the route.
Each final traversal covered 546.176 m in 27.317–27.323 seconds.

Save the same four profile inputs per run in costA-1, costC-1, costM-1,
costP-1 and costC-2. Run [packed_perf.py](packed_perf.py) with scripts
on PYTHONPATH. The [112 measurements](packed-perf.csv) use the earlier
percentile and C repeat definitions. Each row below reports the median
of seven segment differences in milliseconds. The last column counts
segments where P exceeds the C mean by more than the absolute C repeat
difference. This is a screening rule, not a significance test.

| Metric | P − A | P − C | P − M | Above C spread |
|---|---:|---:|---:|---:|
| GPU p50 | −0.2513 | −0.0225 | −0.0558 | 2/7 |
| GPU p95 | −0.2848 | −0.0495 | −0.0769 | 1/7 |
| Submission interval p50 | −0.3200 | −0.0322 | −0.0768 | 2/7 |
| Submission interval p95 | −0.3034 | −0.0609 | −0.0531 | 1/7 |
| SSAO p50 | +0.0031 | +0.0164 | −0.0195 | 6/7 |
| SSAO-depth p50 | +0.0102 | +0.0041 | +0.0072 | 5/7 |
| Async-wait p50 | −0.2586 | −0.0072 | −0.0353 | 1/7 |
| GI-Integrate p50 | −0.3154 | −0.0020 | 0.0000 | 1/7 |

P beat M on GPU p50 in six segments and on SSAO p50 in all seven.
In forest, GPU p50 fell by 0.077 ms versus M and 0.054 ms versus C.
Entry and interior still exceeded C's GPU p50 by about 0.032 ms each.
Submission intervals measure successive submissions. Display timing
remains open in #3202.

During relight, P's GPU p50 was 7.573 ms, up 0.299 ms from A but only
0.020 ms from C, within C's 0.028 ms spread. C and M already took about
7.55–7.56 ms. P's GPU p95 rose by 0.180 ms versus C and 0.101 ms versus
M. Its submission interval p95 rose by 0.159 ms versus C.

For a closer look, select each run's relight frames at or above its GPU
p95. Each group has 16 frames. In P, 11 exceeded both 0.1 ms SSAO-depth
and 0.7 ms Async-wait. In M, 11 exceeded the wait threshold and none
exceeded the depth threshold. The two C runs had zero joint exceedances.
Across all 313 valid relight frames of P, 26 exceeded both thresholds.
These cutoffs describe this sample. They are not release gates.
The markers overlap and the coincidence cannot establish causality.

Keep P as the next candidate with C as the speed reference. Before
release, isolate the relight cost by reversing the M/P order between
two C controls and aligning frames to the lighting change. Check whether
the high depth and wait times still coincide. Compare entry and interior
in the same captures. This series contains only one run each of A, M
and P. It does not replace the visual acceptance checks.

## Reversed packed cost order (#3372)

A second exclusive reservation reused the C, P and M executables from
the previous study, in order C3, P2, M2, C4. All four 1920×1080 routes
covered 546.176 m in 27.317–27.323 seconds. A was not rerun. Use its
earlier comparison only within the first reservation.

Run [reverse_perf.py](reverse_perf.py) with scripts on PYTHONPATH and
the four profile files per run as above. Keep costC-1, costM-1, costP-1
and costC-2, then add costC-3, costP-2, costM-2 and costC-4. The reader
checks executable paths across reservations. The [second series](reverse-perf.csv)
uses the same median of seven segment differences in milliseconds.

| Metric | P − C | P − M | Above C spread |
|---|---:|---:|---:|
| GPU p50 | +0.0412 | −0.0180 | 3/7 |
| GPU p95 | +0.0380 | −0.0086 | 1/7 |
| Submission interval p50 | +0.0314 | −0.0133 | 4/7 |
| Submission interval p95 | −0.0565 | −0.0549 | 1/7 |
| SSAO p50 | −0.0020 | −0.0328 | 2/7 |
| SSAO-depth p50 | +0.0092 | +0.0092 | 4/7 |
| Async-wait p50 | +0.0305 | +0.0113 | 1/7 |

P beat M on GPU p50 in five segments. In both orders, P reduced SSAO
p50 and increased SSAO-depth p50 versus M in all seven segments. The
overall GPU p50 advantage over C did not repeat. Entry remained above
the C spread (+0.0172 ms versus mean C). Interior was within it
(+0.0168 ms). Forest still beat M by 0.0320 ms but exceeded C by
0.0579 ms. Market also exceeded C's spread at both GPU percentiles.

### Relight timing

Frame zero contains the time command. Its single bench zone lasted
31.5–33.6 ms across the eight captures. Separate that frame, then group
valid submissions by CPU begin time relative to its bench_last_ns.
The intervals [0, 320), [320, 1900) and [1900, end) in ms approximate
the earlier groups of slow frames. They do not measure display latency
or the instant at which the GPU applied the new lighting.

| Run | Early GPU median (ms) | Early frames above both cutoffs | Middle above both | Late frames at or above GPU p95 |
|---|---:|---:|---:|---:|
| C1 | 7.701 | 0/33 | 0 | 8 |
| M1 | 7.838 | 0/34 | 0 | 0 |
| P1 | 7.858 | 25/33 | 0 | 5 |
| C2 | 7.747 | 0/34 | 0 | 0 |
| C3 | 7.836 | 0/33 | 0 | 0 |
| P2 | 7.842 | 0/34 | 0 | 0 |
| M2 | 7.755 | 0/33 | 0 | 0 |
| C4 | 7.892 | 9/33 | 5 | 0 |

P1 also crossed both cutoffs in frame zero. P2 never crossed both,
yet relight GPU p95 still exceeded M by 0.0984 ms (previously 0.1015).
Against C the delta fell from +0.1795 to +0.0312 ms, within the second
C spread of 0.0618 ms. P2's submission interval p95 was 0.0565 ms
below mean C. The joint spikes are neither unique to P nor required
for the observed difference versus M. Reversing order once cannot
separate ordering effects from variation between reservations.

### Early queue overlap

The first 320 ms after the bench zone show a more consistent difference.
These are separate medians in ms. Overlap is the intersection of recorded
graphics and async work excluding wait markers, as in perf_report.py.
For each early attempt in frameprofile.csv.gpu.csv, subtract the begin_ns
of SSAO-depth from that of Async-wait before taking the median window.
Both GPU timestamps are relative to the frame. Do not sum medians.

| Run | Async duration | Overlap | Async-wait | Window |
|---|---:|---:|---:|---:|
| M1 | 1.959 | 1.315 | 0.701 | 1.320 |
| P1 | 1.974 | 1.203 | 0.820 | 1.210 |
| P2 | 1.891 | 1.346 | 0.525 | 1.352 |
| M2 | 1.874 | 1.521 | 0.423 | 1.528 |

Compared with M, P started SSAO-depth 0.028 and 0.035 ms later and
reached Async-wait 0.058 and 0.143 ms earlier by median marker start.
The shorter window coincided with less overlap. It does not show that
moving either marker would improve frame time. Even C3 and C4 differed
by 0.221 ms in median overlap.

Keep P and the original C reference. Next isolate the dependency on
surfaceHints in the packed depth pass. Check when the diffuse buffer
is ready relative to the async launch and which graphics work can
safely overlap it. Preserve nearest depth and explicit class addressing.
Check early overlap, whole-frame cost and pixel parity before adopting
a scheduling change. The remaining quality gates still apply.

## GI before SSAO (#3372)

Apply [order.patch](order.patch) to the single-pass P build above on
`d429b1bf0`. Q moves prepareGi before prepareSSAO on the async queue.
Both read the G-buffer and maintain separate histories. Ambient-half
remains last. The graphics queue consumes blurred AO after the join.
The diagnostic patch leaves the graph declaration order unchanged.
Use GPU timestamps to verify execution order. Update the declaration
if adopting Q. No production changes or pixel parity claim here.

One exclusive RTX 3080 reservation ran the same P executable twice
around one Q run. All three 1920×1080 routes covered 546.176 m in
27.320–27.322 seconds. Each log reported two time jumps. With scripts
on PYTHONPATH run [order_perf.py](order_perf.py) with the same four
inputs in costP-3, costQ-1 and costP-4. The [122 rows](order-perf.csv)
compare Q to mean P, with the absolute P difference as spread. For
the early window use the first async marker through the start of
Async-wait on each of the 33, 32 and 33 frames in the 320 ms group
defined above. The reader verifies GI-Alloc versus SSAO-depth order.

| Metric | Q − mean P (ms) | Below spread | Above spread |
|---|---:|---:|---:|
| GPU p50 | −0.0620 | 4/7 | 0/7 |
| GPU p95 | −0.0128 | 2/7 | 3/7 |
| Submission interval p50 | −0.0488 | 5/7 | 0/7 |
| Submission interval p95 | −0.0313 | 0/7 | 0/7 |
| SSAO p50 | −0.0481 | 7/7 | 0/7 |
| SSAO-blur p50 | −0.0763 | 6/7 | 0/7 |
| GI-Integrate p50 | +0.1172 | 0/7 | 7/7 |

Rows summarize seven segment deltas by median. GPU p95 exceeded
spread in relight (+0.0618 ms), turn (+0.0279) and market (+0.0015).
In relight, GPU p50 fell 0.0880 ms overall but rose 0.0652 ms early.
Early median overlap changed by −0.0010 ms within 0.0164 ms spread.
Async duration fell 0.0799 ms at p50 and wait fell 0.0729 ms at p95.
Early GPU p95 changed by +0.0099 ms within 0.1892 ms spread. A shorter
wait did not produce the targeted improvement in slow frames.

### Integration under matched load

Run [order_dispatch.py](order_dispatch.py) with scripts and
[the matching helper](../2026-12-30-gi-sun/match3313.py) directory on
PYTHONPATH. Read probe counts on the next use of the same command slot
within the segment. Match each Q dispatch to one P dispatch with the
same integrated count, without reuse within each comparison. Intersect
the actual integration dispatch with graphics work excluding waits.
VSM and fog columns select VSM-* and Fog-* markers respectively.
Values are mean paired differences in ms, Q minus the named P run.

| Segment | Control | Pairs | Integrate | Graphics overlap | VSM | Fog |
|---|---|---:|---:|---:|---:|---:|
| Forest | P3 | 331 | +0.306 | +0.547 | +0.375 | +0.166 |
| Forest | P4 | 481 | +0.261 | +0.422 | +0.330 | +0.089 |
| Market | P3 | 923 | +0.166 | +0.385 | +0.352 | +0.054 |
| Market | P4 | 210 | +0.216 | +0.380 | +0.297 | +0.084 |
| Turn | P3 | 189 | +0.185 | +0.283 | +0.179 | +0.096 |
| Turn | P4 | 226 | +0.180 | +0.250 | +0.135 | +0.095 |

Only three exact pairs per control survived in relight. The table
cannot explain that segment or distinguish resource contention from
other timing effects. A and C were absent from this reservation.
Keep Q's route gains for comparison with P. Next try running depth
and SSAO before GI while leaving blur after GI. Test whether this
reduces integration overlap with shadows while retaining cheap blur.
Require matched checks against C and A and visual acceptance before
shipping.

## Split AO blur around GI (#3372)

Apply [split.patch](split.patch) on top of Q from #3437. R computes
packed depth and SSAO before GI and blurs SSAO after integration.
The early exits still invalidate SSAO, history advances once and
the serial path still blurs immediately. The async graph groups
blur with SSAO. Use the actual GPU markers to check the split.

One exclusive RTX 3080 reservation ran P5, R1, Q2 and P6 at 1920×1080.
P and Q reused the #3437 executables. All four routes covered 546.176 m
in 27.317–27.321 seconds. Each log recorded two time jumps. Run
[split_perf.py](split_perf.py) with the four files per run as before
in costP-5, costR-1, costQ-2 and costP-6. Include scripts and
../2026-12-30-gi-sun on PYTHONPATH. The reader checks the early
marker order and reproduces the matched count comparison above.
Reprocessing the previous P–Q–P captures reproduced the original
CSV and matched differences.

[Segment results](split-perf.csv) in ms. Take the median of seven
differences per column. Compare each R minus mean P difference to
the absolute P repeat difference. One Q and one R do not establish
their repeatability.

| Metric | R − P | R − Q | Below P spread | Above P spread |
|---|---:|---:|---:|---:|
| GPU p50 | −0.0524 | +0.0204 | 3/7 | 0/7 |
| GPU p95 | −0.0121 | +0.0649 | 0/7 | 1/7 |
| Submission interval p50 | −0.0384 | +0.0359 | 2/7 | 0/7 |
| Submission interval p95 | −0.0107 | +0.0375 | 1/7 | 1/7 |
| SSAO-blur p50 | −0.0791 | −0.0041 | 7/7 | 0/7 |
| GI-Integrate p50 | +0.0727 | −0.0379 | 0/7 | 7/7 |

R kept the cheaper blur. Integration p50 was between P mean and Q
on all seven segments. With equal integrated counts, R versus Q
reduced mean integration duration and its overlap with graphics.

| Segment | Pairs | Integrate | Graphics overlap | VSM | Fog |
|---|---:|---:|---:|---:|---:|
| Forest | 1326 | −0.139 | −0.303 | −0.271 | −0.024 |
| Market | 181 | −0.092 | −0.269 | −0.249 | −0.030 |
| Turn | 562 | −0.101 | −0.153 | −0.147 | −0.005 |

Relight had only three R–Q pairs. In the first 320 ms (33, 33, 34
and 32 frames) R reduced wait p95 by 0.1597 ms versus mean P, while
GPU p95 rose 0.0115 ms within a 0.1415 ms spread. Full relight and
turn GPU p95 were within P spread (+0.0054 and −0.0153 ms). Q itself
beat R on both in this series. The earlier Q regression relative to
P on those segments did not repeat.

### Interior slowdown

R exceeded P spread in the interior at GPU p95 (+0.7209 ms) and
submission interval p95 (+0.3410 ms). Keep the entire segment.
[Inspect the outliers](split_interior.py) with the same inputs.
For each run, take the frames at or above its interior GPU p95.
Sum valid graphics marker durations by label per frame, counting
absent labels as zero. Subtract each label's median outside that
tail and record the largest increase per frame.

All 57 tail frames in R fell between segment frames 604 and 731
inclusive. The median largest increase was 0.9421 ms. The largest
increase exceeded 0.5 ms in 122 frames in that range and seven
elsewhere in R. P5, Q2 and P6 had zero such increases in the
same range. Across the 57 tail frames, 14 labels led the increase,
including Point lights (24), VisBuffer-TileClassify (7) and
Async-wait (2). The interval and threshold describe this observation.
A single run cannot attribute it to the split or to external activity.

Keep R as the lower integration cost alternative to Q. Q remains
the first candidate for comparison with the C reference. It beat
R on both median segment GPU deltas in this series. Repeat R beside
Q and C to check whether the interior slowdown recurs. Keep the
same interval diagnostic and all-frame percentiles. Neither A nor C
ran here. Pixel parity, response and visibility gates remain open.

## Engine integration

The production candidate for #3372 uses Q from the GI-before-SSAO
experiment. It keeps C's nearby plane test, excludes world-to-world
contact AO and packs surface class with nearest depth. There is one
production path. The earlier patches document how to reproduce the
experiments on their listed revisions.

Compare against `77e2efd22` with the same settings. Use the
[moving partitions](../2026-12-29-gi-leaks/motion.md) and their PT
reference for leaks, lit surfaces and openings. Check the game at
matched times for contact shadows, indoor detail and changes of light.
Measure both uninstrumented builds at 1920×1080 on the seven segments
in a single quiet reservation. Report GPU and submission p50 and p95
per segment, including the interior and relight tails. One pair can
identify a large regression but cannot establish small timing gains.

## Production Q response, 1 January 2027

[Issue #3143](https://github.com/kaifaty/GothicAI/issues/3143).
Apply only [response.patch](response.patch) to `2ecb47eaf`. The renderer
already includes [Q](https://github.com/kaifaty/GothicAI/pull/3445).
Repeat the four deterministic scenarios under “Matched A and C response”
above with empty game content overrides and the red-side test package for
the room. Use scan.py to read [Q samples](q-response.csv). Names, GI
frames and world clocks match the archived A room and magic samples and
the torch-1 and jump-empty samples from [the control study](comparable.csv).
The lamp pass agrees to the recorded precision before each event.

### Light in the gaps

Use [gap.py](gap.py) on moved9, shot 11 of q3143-room-gi, with the two
archived white-side PT shots from [the gap study](gap.csv). Average the
two PT region means before computing errors. Contrast is the region's
indirect Y divided by the rear wall's Y. Values are absolute errors in
percent. Each Q metric stays within the 2 percentage point allowance
relative to A and improves on C or ties it.

| Region | A Y | C Y | Q Y | Q RGB | Q contrast |
|---|---:|---:|---:|---:|---:|
| 16 cm gap | 22.00 | 24.91 | 9.93 | 10.47 | 8.06 |
| Wide gap | 11.89 | 11.89 | 6.80 | 6.74 | 4.87 |
| Side wall | 7.40 | 7.40 | 3.28 | 3.33 | 1.28 |
| Rear wall | 2.07 | 2.07 | 2.03 | 2.34 | 0.00 |

In the narrow gap Q reaches 0.09372 against PT 0.10405. The PT reference
covers the endpoint after the move. It does not cover the initial lamp
position, where Q raises displayed luma by 8.23 levels against A.

### Response and limits

Use each run's moved7–9 median for movement and zero after switch-off.
In table order, with the two walls last, A, C and Q settle at
96/192/192/192 GI frames after the move and 462/462/462/312 after
switch-off. The narrow gap's residual at frame 192 rises from 0.02275
to 0.02723. The first stable sample is unchanged under the relative
band. [Slow decay](https://github.com/kaifaty/GothicAI/issues/3156)
remains. On the stone the fireball response rises by cast12, three
frames after cast11, and settles 120 frames after tail13 as in A and C.

[settle.py](settle.py) rejects the mixed torch and jump comparisons
before the event. Against torch-1 the beam differs by 0.000271 linear Y.
The other four regions differ by at most 0.000002. Against jump-empty
the largest difference is 0.000383 in r1c3. The responsive cell r1c7
also exceeds 0.0001. Keep the original tolerance. A Q dark control and
a Q jump repeat are needed to distinguish a stable offset from a delay.

The [age measurements](../2026-12-29-gi-cost/README.md#age-and-waiting-time-on-the-unchanged-schedule)
were made on A. Q retains the visible and offscreen update conditions.
Each new list index belongs to the group with that index modulo the
dispatch width. Integration pairs blocks i and i+32 for i from 0 through
31, preserving all 64 blocks of four samples. This is a coverage check
in source. No probe age counters or performance timings were collected
in these captures.
