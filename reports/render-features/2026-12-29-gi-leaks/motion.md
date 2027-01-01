# Probe visibility during camera moves

[Issue #3144](https://github.com/kaifaty/GothicAI/issues/3144), revision 5f7fb8d4d7ff73596435bf53d629cf36b147e067. The [first test](README.md) photographed the room 4.7 seconds after the camera stopped. Here the two GI samples follow consecutive 225 ms camera moves with no settling period. Each shot redraws the view. This samples the history at two endpoints and cannot rule out flashes between them.

## Repeat the comparison

Use the [original setup](README.md#reproduction), including the same room package, Windows launch flags and raw file layout. Adapt leak.patch before applying it to this revision. The PT context line now calls `sampleLocalLight(hit.norm, hit.geom, rayOrigin, rngState)`. In the lamp event block use `id/14` for the room, `id%14==6` to move, `id%14==10` to disable and `id%14==0` to advance. Build A. For C also apply [trace](../2026-12-30-gi-wait/trace.patch), [read](../2026-12-30-gi-wait/read.patch) and [integration](../2026-12-29-gi-cost/integration.patch) in that order. The [timing comparison](../2026-12-30-gi-cadence/README.md) uses the same C. Capture timings are unsuitable for performance comparisons.

Run `python motion.py` here. For each of A and C run motion-gi.bench at 800×600 in motionA-room-gi and motionC-room-gi respectively. Run game-gi.bench at 1920×1080 in motionA-game-gi and motionC-game-gi. Every process starts fresh. Require 56 shots and 56 partition events per room process and six shots per game process. In each chamber record the lit side twice, then cut once to the other side. Follow the [coordinates](motion.py) twice per lamp state. Allow 10.5 seconds including the return before each pass. The one-tick wait after a shot prevents the next camera command from executing on the capture tick. Lamp changes take place after the last shot of each pair of passes. This tests motion after light changes have settled.

## Response to the lamp

[Measurements](sweep.csv) use the mean of two repeats per pose and state. Subtract the disabled mean from the enabled mean. Screen each sealed view for 8×8 cells with indirect Y change above both 0.0004 and three times the larger repeat range, at least two display levels of change and absolute direct lamp change below 0.0004. This first screen assumes zero physical response behind the barrier. The coordinates and signal columns describe the largest linear response in the view, which may fall outside the visible cells.

| Barrier | A, center | A, moved | C, center | C, moved |
|---|---:|---:|---:|---:|
| 20 cm wall | 1 | 41 | 0 | 0 |
| 4 cm wall | 209 | 260 | 0 | 0 |
| Slab | 0 | 16 | 0 | 0 |

Counts sum both poses. Across 90,000 cell observations A has 527 detections and C has none. The 213 detections in the earlier static study used other poses and a different reference. The largest A response is at (456,192) behind the thin wall with the moved lamp, 0.010864 linear Y and 24.77 display levels. C still has a measurable response below the slab at (408,360), 0.000868 and 1.74 levels. Zero detections does not imply zero transport.

[Lit sides and opening](room-colors.csv) use whole-frame mean linear RGB and Y. Averaging the two repeats, C changes lit-side Y by less than 0.5% and the opening's enabled Y by less than 1.5% relative to A, within the 5% allowance.

## Game controls

Run `python score.py room` and `python score.py game` from the directory containing the captures, using the [reader](score.py) and [original masks](measure.py). The [game samples](game-colors.csv) give linear means before display processing. Mean Y changes by −0.64% at the shelf, +0.14% around the wheel, +0.06% in the 23×40 detail underneath, −0.36% at the upper board and −0.03% at the lower board. The detail stays darker than its surroundings in both repeats. These controls check for broad darkening and local contrast. The warm shelf includes a colored object, so it cannot isolate color transfer.

## Matched PT after the shadow-ray correction

Use the A build with GI disabled and the [corrected shadow origin](README.md#the-reference-at-the-joints). Run motion-pt.bench in motionA-room-pt and game-pt.bench in motionA-game-pt. Run `python score.py room pt` and `python score.py game pt` alongside the GI results. The 56 room shots accumulated 150–211 frames each and the six game shots 300–639. The room reference holds each scripted endpoint for accumulation. It checks the light expected there, not the intervening motion.

[Sealed views](sweep-pt.csv) subtract PT's response to the lamp from GI's response. The noise term now uses three times the sum of GI and PT repeat ranges. The largest absolute PT response over the cells was 0.00000781. Counts remain 527 for A and zero for C. The residual under the slab remains below the display threshold.

[Room controls](room-errors.csv) and [game masks](game-errors.csv) use the mean linear RGB of two repeats. Y error is the absolute relative luminance error. RGB error divides the sum of absolute channel differences by the sum of PT channels. Red error is the absolute difference in red fraction R/(R+G+B) in percentage points. For each metric compare C's error minus A's error with the largest of 2 percentage points and the two within-variant ranges of paired repeat errors. Exclude the dark opening with its near-zero denominator. All 16 regions stayed within those limits. The largest increase was at the opening with the moved lamp in pose b, 1.36 points in Y and RGB.

The central 32×32 pixels at (384,284) of each vertical lit view hit the neutral divider. The camera aims at local (122,205,23) cm, outside the doorway's ±60 cm width. With the white lamp and a warm side wall, the red fractions are as follows.

| Divider | A | C | PT |
|---|---:|---:|---:|
| 20 cm | 37.70% | 37.70% | 37.75% |
| 4 cm | 37.94% | 37.94% | 38.01% |
| Opening | 37.53% | 37.53% | 37.74% |

C preserves the warm tint within 0.22 percentage points of PT. This comparison does not isolate the wall's contribution by repainting it. At the shelf, indirect Y remains 36.76% above PT with C and 37.64% with A. Under the wheel the corresponding errors are +32.18% and +32.09%. These are errors in the indirect component, not percentages of final display brightness. [Issue #3366](https://github.com/kaifaty/GothicAI/issues/3366) tracks their cause. Keep C for response and probe-update checks before production integration.

## Slab corner on production Q

[Q](https://github.com/kaifaty/GothicAI/pull/3445) retained the visibility test from C and removed repeated contact occlusion between world surfaces. Three cells below the slab now passed the visibility threshold after the lamp moved. Both repeats exceeded two display levels in each cell. Direct response and PT response were zero. C already showed weaker indirect light at these coordinates.

At (2675, 325, 275) cm the walls are 5 cm away on X and Z. The slab top is 7.5 cm below. Sorting confirmed planes by depth leaves only the walls. Replaying the 256 probe directions against three ideal planes predicts 24, 25 and 26 votes on X, Y and Z. These are geometric estimates. The capture tests the effect of retaining the third plane across the scene.

On `25e2e063a` change only the storage and lookup of exactly three confirmed planes with distinct axial normals. Keep Q's AO, lamp rays, vote threshold and 32-byte probe. Repeat the moving room sequence above against the archived Q and PT captures. All 56 shot times match Q. Values below are mean moved minus off over two repeats, in linear Y and display levels.

| Pose and cell | Q linear | Corner linear | C display | Q display | Corner display |
|---|---:|---:|---:|---:|---:|
| a (416,360) | 0.001082 | 0.000026 | 1.35 | 2.08 | 0.000 |
| a (424,360) | 0.001000 | 0.000081 | 1.17 | 2.21 | 0.017 |
| b (408,360) | 0.001387 | 0.000065 | 1.74 | 2.86 | 0.007 |

All three residuals are below the 0.0004 linear floor. The full sweep gives 527 visible cells for A, zero for C, three for Q and zero for Q with corner storage. The largest absolute change in the opening and lit controls is below 0.011 percentage points for Y error, RGB error and red share error against PT. The brightness differences tracked by [#3372](https://github.com/kaifaty/GothicAI/issues/3372) remain open.

The 22 game marks at 1280×720 matched Q in name, clock and game time. Across the paired screenshots the largest frame mean absolute change was 0.027 display levels and the largest 99th percentile was 0.7152. The mean shift in the 15 contact and control patches stayed below 0.23 levels, including the boots through a turn, the mug and the candle.

One production Q → corner pair ran in one exclusive RTX 3080 reservation at 1920×1080 with the [same route](../2026-12-29-gi-response/README.md). Both completed 546.18 m in 27.32 s. Median changes across seven segments, in ms, were −0.018 / −0.009 for frame p50 / p95, −0.038 / +0.021 for GPU and +0.001 / +0.005 for tracing. The largest frame increases were +0.059 / +0.083 on the fast segment. GPU p95 rose most during relighting (+0.092). This pair checks for a material slowdown and cannot establish a repeatable speedup.
