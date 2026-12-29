# Indirect light after a source changes

[Issue #3142](https://github.com/kaifaty/GothicAI/issues/3142) measures the production probe path at `3355ea0f40885cbe607b5b38fd5c17c04ecdaae1`. The [capture patch](response.patch) is for this revision only. It adds two cleared half-float targets to a screenshot and logs the current GI frame and game clock. It also holds a pointer to the standalone test lamp for a single world lifetime. Use a fresh process for every run. Never use these passes in a timing run.

## Reproduction

Apply the patch with git apply. Build Gothic2Notr on the runner. Use RTX 3080, Windows, 800×600 drawable, native scale, sound and music off, fixed exposure, default contact AO and relighting. Set JIVAT_RT=1, JIVAT_GI=1, JIVAT_EYE=0, JIVAT_GI_JUMP_RESET=1, JIVAT_LINEAR_SHOT=1, JIVAT_RENDER_PIPELINE=0 and JIVAT_BENCH_VISIBLE=1. Use a fresh directory per run. Set JIVAT_BENCH_OUT to it and JIVAT_BENCH to the absolute scenario path. Run from the run subdirectory. Save log.txt as game.log in the parent and keep bench.log, the PNGs and the two sets of raw captures. Use the native game base, `-window -devmode -nomenu -w NEWWORLD.ZEN -nointro` and the standard game postprocessing. Only the standalone package needs `--game` in place of the game installation and world.

| Runs | Input |
|---|---|
| torch2, torch3, dark1 | [Torch](torch.bench). For dark1 omit both equip commands and retain movement. |
| magic1, idle1, magic2, bolt1 | [Fireball](magic.bench). For idle1 omit press action, tap forward and release action. For magic2 append waits of 3000 ms and seven times 4000 ms with a shot after each before the final 300 ms. For bolt1 substitute ItRu_FireBolt. |
| jump2, jump3 | [Time jump](jump.bench). In jump2 there was no wait after shot before. The next shot replaced it. Compare from now. |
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
