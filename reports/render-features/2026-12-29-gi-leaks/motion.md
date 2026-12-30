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

## Game controls and remaining checks

Run `python score.py room` and `python score.py game` from the directory containing the captures, using the [reader](score.py) and [original masks](measure.py). The [game samples](game-colors.csv) give linear means before display processing. Mean Y changes by −0.64% at the shelf, +0.14% around the wheel, +0.06% in the 23×40 detail underneath, −0.36% at the upper board and −0.03% at the lower board. The detail stays darker than its surroundings in both repeats. These controls check for broad darkening and local contrast. The warm shelf includes a colored object, so it cannot isolate color transfer.

For a matched indirect reference use motion-pt.bench and game-pt.bench with A and GI disabled. The room script holds each endpoint to accumulate PT. Keep the same masks and poses. Compare the increase in absolute relative Y error and RGB L1 error normalized by summed reference RGB against the larger of two percentage points and repeat variation. Also check the red fraction on a neutral receiver. Subtract the PT response and include PT repeat noise as in the original screen. The older PT samples predate the shadow-ray correction or use different poses. These A/C results alone do not establish PT accuracy or authorize production rollout.
