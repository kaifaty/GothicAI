# The world moves in every frame

[Issue #3349](https://github.com/kaifaty/GothicAI/issues/3349), the continuation of the [frame cadence study](../2026-12-30-gi-cadence/README.md). `MainWindow::tick` skipped the world while fewer than 5 ms had passed since its last step. The limit came with OpenGothic "to avoid math issues". Above 200 FPS frames without a step alternated with full ones and the pace broke.

**Decision.** The world steps in every frame of at least 1 ms, the resolution of the game clock. What is shorter waits for the next frame. A limit of 4 ms, tried as variant D, would only have moved the break from 200 to 250 FPS. Deterministic scenes, the GI budgets and the cadence of the probes stay as they were.

## What short steps broke

`Pose::animMoveSpeed` cut `dt*speed` to a whole millisecond in every step, so a clip with a pace other than 1 lost a part of its way. At 1 ms and a pace of 0.9 it stood still. This concerned some melee stumbles and recoveries, the hit stop and the catch-up after it, and `T_BOWRELOAD`. The way now comes from the layer's time at both ends of the step.

`gothic-aimwalk-contract` (`testPacedClipKeepsItsWay`) covers it. The old line fails there at 1 ms (0 cm of 180), the new one passes at 1, 2, 4, 5 and 16 ms.

A slowed clip rightly stands still in some steps of 1 ms. A standalone game replaces a missing way with the usual speed of the movement, so `Pose::isMoveHeld` tells such a step from a clip without a way. The same contract checks it. No standalone game was run with a slowed clip.

The rest of the reading found nothing that depends on the length of the step. Regeneration and damage under water keep what is left over. The lead of archers, the lean, the hair and the camera smooth by elapsed time. The physics makes fixed steps of 1/60 s with an accumulator. No divisor is zero because a step has at least 1 ms.

## Movement in steps of 8 to 1–2 ms

[`short-step.bench`](../../../scripts/bench/short-step.bench) repeats the same movements of the hero for the same game time. Way in 1.5 s, cm:

| Movement | 8 ms | 4 ms | 2 ms | 1–2 ms |
|---|---:|---:|---:|---:|
| Run | 517.8 | 517.1 | 517.4 | 516.6 |
| Walk | 213.6 | 213.1 | 213.5 | 212.9 |
| Back | 255.9 | 257.7 | 261.0 | 261.4 |
| Strafe | 553.5 | 552.4 | 551.7 | 552.1 |
| Run at 0.9 of the pace, before | 447.9 | 382.8 | 256.0 | 204.8 |
| Run at 0.9 of the pace, after | 460.8 | 459.6 | 460.0 | 460.4 |

The turn is 90.0° at every step. Jumps agree within 5 %. The hero stops at walls within about 20 cm of the same place. The correction changed only the paced clip.

Arrows, spells and swings of a blade already have contracts that take a step of 1 ms as the reference for longer ones (`testFlightInLongFrames`, `testBladeAndBodyInLongFrames`).

## The pace of frames

RTX 3080 at its capped clock, driver 621.47, one `quiet` job, the usual pipelined Vulkan recording, order A5 C5 C1 C1 C5 A5. A is `main`. C adds the GI filter and integration of [#3313](../2026-12-30-gi-sun/README.md). The digit is the least step in ms, chosen in one binary by a switch that is not part of the change. Begin of a frame to begin of the next, both runs, ms:

| Segment, 1920×1080 | | A, 5 ms | C, 5 ms | C, 1 ms |
|---|---|---:|---:|---:|
| Market | P50 | 4.902 / 4.836 | 4.403 / 4.468 | 4.580 / 4.583 |
| | P95 | 6.992 / 6.965 | 6.997 / 7.063 | **5.038 / 5.114** |
| | P99 | 7.424 / 7.266 | 7.383 / 7.409 | 5.351 / 5.517 |
| | Frames without a step, % | 9.5 / 13.7 | 36.6 / 36.1 | **0 / 0** |
| | Step against real time, mean error | 0.942 / 1.328 | 3.385 / 3.332 | **0.482 / 0.469** |
| Turn | P95 | 7.061 / 7.233 | 6.560 / 6.755 | 6.567 / 6.732 |
| | Over 8.33 ms, % | 0.429 / 0.327 | 0.294 / 0.202 | 0.196 / 0.299 |
| Fast route | P95 | 7.910 / 7.913 | 7.353 / 7.489 | 7.465 / 7.486 |
| | Over 8.33 ms, % | 2.479 / 2.386 | 1.310 / 1.228 | 1.227 / 1.331 |

| Market at 1280×720, about 325 FPS, one run each | C, 5 ms | C, 1 ms |
|---|---:|---:|
| P50 / P95 / P99 | 2.506 / 4.986 / 5.352 | 3.071 / 3.680 / 4.126 |
| Frames without a step, % | 50.0 | 0 |
| Step against real time, mean error | 2.995 | 0.145 |
| World step per frame, mean | 0.485 | 0.844 |
| Frames in 15 s | 4816 | 4810 |

- **Market.** The gain of D is kept and holds with pipelined recording: P95 falls by about 2 ms. The median rises by 0.15 ms because the unusually short frames without a step are gone. The number of frames in the same time does not fall (1726 / 1722 against 1744 / 1742).
- **Turn and fast route.** Both hold under 200 FPS and had almost no skipped steps. C1 and C5 differ by less than the two runs of C5 do, so the earlier loss of D there did not repeat.
- **Above 250 FPS.** Every second frame showed a world that had not moved. Now each one moves. The world is stepped more often, which costs 0.36 ms of the CPU per frame here, but the GPU sets the pace and the frame rate stays.

[All segments](pace.csv). `pace.py OUT.csv RUN_FOLDER...` makes the table from `frameprofile.csv`. Both variants were built on `188b56703`.

## Limits

- The intervals are taken at the begin of frames on the CPU. They are not the moments of display.
- `main` without the GI patches of C was not measured with the new step. It had 10–14 % of frames without a step in the market, so the same break disappears there, but the size of the gain is not known.
- A whole melee fight between NPCs was not compared at short steps in the game, only its parts in contracts.
- A scene limited by the CPU above 200 FPS would lose some of its frame rate to the additional steps. None of the measured segments is one.
- Frames shorter than 1 ms can still show the same world twice.

The GI work goes on from C in [#3202](https://github.com/kaifaty/GothicAI/issues/3202) with the step in every frame. The change of variant D is no longer needed there.
