# Where screen gather loses light

[Diagnostic #2985](https://github.com/kaifaty/GothicAI/issues/2985) on `5f263d41a1e6d1df08473770342c706bb3b9c45a`. The [previous pilot](../2026-12-28-gather-rotated/README.md) darkened a board that was already below the PT reference. Separate the screen intersection, energy replacement and 4×4 transfer on the same captured receivers. Keep the two-target 20% improvement requirement and the individual regression limit of two percentage points or repeat spread, whichever is larger.

## Reproduction

Use the [previous cameras, masks, lamp sides, waits and launch settings](../2026-12-28-gather-rotated/README.md#decision-rules-and-reproduction). Apply [audit.patch](audit.patch) alone for the instrumented bounce pilot. For indirect PT use the baseline linear.patch alone with the same renderer.cpp context adjustment as before. Both use JIVAT_LINEAR_SHOT=1. The patch assumes the half-resolution path, a populated RT scene and exactly 640×480 or 1920×1080. The shader collects per-ray data only during shots, over the whole room or the two game strips containing all test masks and their cell centers. No production or performance use.

The planned ceiling was six game and eight room runs. Run [audit.py](audit.py) with NumPy from the capture root once for room and once for game. Name the room directories ptred, ptwhite, pilotred and pilotwhite. The game uses pilot1, pt1, pt2, pilot2 with the files in their run/ subdirectories. Keep auditN.bin, tapsN.bin and the linear and screen RGBA16F outputs. Each ray record has incoming RGB, a status, RT distance, screen step, distance along the ray and perpendicular offset of the reconstructed screen point. The last eight vectors per receiver hold sector sums.

## Intersection test

Each pixel casts the pilot's eight cosine-weighted rays starting 0.5 cm above the receiver. The screen march checks distances 2, 4, 7, 11, 16, 23, 32 and 45 cm. A separate nearest-hit query uses identical starts and directions to 45 cm with the GI alpha and backface rules. A binary false hit means RT missed, as a fraction of screen hits. A miss means the screen rejected an RT hit, as a fraction of RT hits. Both can hit different surfaces. Match5 also requires that the depth-buffer point reconstructed at the sampled texel center lie within 5 cm of the first RT hit. Match2 tightens that to 2 cm. Neither proves triangle identity.

Ray tables split actual receiver rays into centers at (2,2) and neighbours. Add these two groups for per-pixel totals. Transferred counts instead repeat each center over its cell before the receiver gate, including centers just outside the mask. No_cross, exit, gap, facing and half_depth partition missed RT hits by first rejection. Gap means penetration greater than min(5 cm, 1 cm + 0.22 × step). It can reflect an intervening foreground surface or coarse stepping. Facing tests the hit normal against the negative ray at 0.15. Half_depth requires agreement within 2 cm. Depth_gate and normal_gate count receiver pixels excluded from sharing, independently of whether a ray hit. These are separate from ray rejections. RT geometry, transparency and raster visibility can differ. The measurements describe agreement with that RT scene.

## Light controls

A and B are the captured probe and screen outputs. The cell replay starts from A and replaces the hit fraction of ambient diffuse after contact AO with the screen sum divided by eight. It uses the original channel cap and receiver material and exposure. Ungated removes the depth and normal sharing tests. Pixel traces at each receiver instead of sharing the center. Binary keeps only hits with an RT intersection. Near and tight keep only Match5 and Match2 respectively. Rejected samples retain probe light. No control invents lighting for missed surfaces. The gap between cell and B checks replay precision including half-float rounding and any downstream material operations.

Energy tables separate removals and incoming light in mean Y over the entire mask. No_rt, far and close split accepted rays into binary false hits, mismatches beyond 5 cm and the rest. Net evaluates each subset alone. Marginal is the difference when dropping that subset from the full result, so interactions with the cap can prevent additivity.

For s0, group raw probe radiances by the nearest of the eight directions at the ray origin. Use the actual rotated directions of each traced grid node, front-hemisphere cosine, probe distance, normal and BAD weights. Normalize the eight sector means per channel to preserve the measured diffuse total, filling empty sectors with the mean. Replace only the removed energy by the corresponding sector shares. Keep the same screen contribution. Controls s1–s7 cyclically shift only the removal mask. Their average with s0 must reproduce the uniform replay. This proxy uses the full-resolution grid query at the origin. It cannot exactly decompose SH, temporal filtering or the four half-resolution taps.

Error columns use absolute relative mean Y and L1 of mean RGB divided by the PT channel sum, in percent. Centered is the standard deviation of pixel Y residuals. Uniform is the same error after fitting a single gain on A to match the tested mean for that region. Lower is better. Step0–3 pool horizontal and vertical absolute Y differences with both endpoints in the mask by starting coordinate modulo four. Step3 crosses cells. MAE columns compare to captured B.

## Closed room

Four RTX 3090 runs, both lamp positions, 481 PT frames each. The two sides gave identical [intersection counts](room-rays.csv). In the narrow gap 6,720 of 8,960 rays hit RT geometry. Only 270 reached a screen hit. All 270 hit RT, 256 matched within 5 cm and 126 within 2 cm. The penetration test rejected 6,144 RT hits and half depth rejected 306. The wide gap missed 97.34% of RT hits. Its 160 centers accepted zero rays while neighbours accepted 391. Cells straddling a mask can still import hits from outside.

[Room light](room.csv) and [energy](room-energy.csv) show why agreement alone is insufficient. On the red side the narrow gap Y error drops from 20.69% to 17.56% with B. All 340 transferred hits passed Match5. Yet centered error grows from 0.00843 to 0.01143 and per-pixel tracing gives 0.01252. At the nearby ceiling mask B reduces Y error from 23.75% to 10.55%, but rejecting distant hits raises it to 19.72%. Some inaccurate hits compensate for a dark baseline.

On the white side, narrow gap Y/RGB errors go from 30.56/33.16% to 28.22/30.99%. Mean boundary step rises from 0.000508 to 0.002437 while within-cell steps stay near 0.00050. Per-pixel tracing brings the boundary step to 0.001440 but increases within-cell steps to 0.00155–0.00216. It trades a grid for local variation. Centered error stays above equal-mean scaling (0.00738 vs 0.00689). Directional removal gives 28.50% Y error, inside the range of the shifted masks (27.79–28.78%).

## Game

Four RTX 3080 runs at 1920×1080, pilot, PT, PT, pilot. Both PT references used 370, 370 and 639 frames. Compare each pilot to the corresponding PT. A is the same-frame control, without a separate stock run. Across all game regions the largest mean absolute Y difference between cell replay and captured B was 0.000000725 or less.

[Per-pixel intersection counts](game-rays.csv), first repeat. Outside 5 cm includes binary false hits. Wheel detail is nested, with no separate vote.

| Region | RT hits | Screen hits | False % | Missed % | Outside 5 cm % | Main reason RT hits were missed |
|---|---:|---:|---:|---:|---:|---|
| Shelf | 151339 | 20289 | 3.97 | 87.13 | 29.48 | 110142 gap |
| Wheel | 65367 | 12697 | 14.01 | 83.30 | 37.48 | 21920 facing, 20138 gap |
| Wheel detail | 77 | 583 | 92.80 | 45.45 | 100 | 27 facing |
| Upper board | 15702 | 3938 | 0.89 | 75.14 | 27.20 | 7733 exit |
| Lower board | 140280 | 77254 | 0.10 | 44.99 | 26.96 | 38042 exit |

Neither repeat had a single Match5 on the wheel detail (583 and 585 screen hits). The apparent improvement there vanishes when requiring agreement. The shelf has sparse coverage even before the receiver gate. Removing that gate only changes the first pair's shelf/wheel gain from 11.26% to 11.58% in replay.

[Mean errors](game.csv) in percent, Y / RGB for repeat one. The final column is relative reduction in median shelf and wheel Y error.

| Control | Shelf | Wheel | Detail | Upper | Lower | Gain % |
|---|---:|---:|---:|---:|---:|---:|
| A | 31.08 / 28.58 | 18.11 / 17.95 | 33.09 / 32.99 | 1.84 / 2.44 | 5.67 / 5.68 | 0 |
| B | 27.30 / 24.89 | 16.34 / 16.19 | 23.90 / 23.90 | 1.63 / 2.22 | 13.70 / 13.36 | 11.28 |
| Cell Match5 | 28.53 / 26.09 | 17.21 / 17.05 | 33.09 / 32.99 | 1.67 / 2.26 | 11.31 / 10.93 | 7.01 |
| Pixel | 27.40 / 24.99 | 16.24 / 16.08 | 23.76 / 23.76 | 1.64 / 2.23 | 13.70 / 13.36 | 11.29 |
| Pixel Match5 | 28.64 / 26.19 | 17.15 / 16.98 | 33.09 / 32.99 | 1.67 / 2.27 | 11.34 / 10.96 | 6.92 |
| Cell s0 | 29.33 / 26.85 | 17.63 / 17.51 | 28.16 / 28.13 | 1.24 / 1.84 | 11.40 / 11.04 | 4.54 |

B gains 11.24% on repeat two. The four-mask median Y error rises from 11.89% to 15.02% and from 11.85% to 14.97%. Centered errors for B on shelf and wheel exceed equal-mean scaling (0.002664 vs 0.002640 and 0.005615 vs 0.005608 on repeat one). The small differences include PT noise.

### Lower board

* **Replacement.** First pair mean Y is 0.004185 PT, 0.003948 A and 0.003611 B. The [energy balance](game-energy.csv) removes 592.5 and returns only 256.3 in millionths of Y. Of the 336.2 loss, the Match5 subset alone loses 236.1, the distant subset 100.3 and binary false hits add 0.14. In repeat two Match5 alone loses 238.1 of 336.0. The incoming cap changes these marginal estimates by less than 0.2. The board starts dark and the accepted directions return less than half the removed mean share.
* **Transfer.** Depth excludes zero receivers and normals exclude 283 of 64,800 in pair one. Replacing centers by per-pixel traces changes B by 0.49 millionths at centers and 102.12 elsewhere in mean absolute Y. Boundary step falls from 593 to 559 millionths, close to interior steps of 549–557. Yet the mean loss stays at 336.1 and centered error is 0.002584 vs 0.002488 for equal-mean scaling. Sharing leaves a grid but explains little of the mean loss.
* **Direction.** Cell s0 partly recovers brightness, but shifted masks span 9.10–20.10% Y error. Match5 with s0 together (additional offline control near_s0) gives 9.55% and 9.51%, or 9.61% and 9.54% per pixel. Even Match2 with uniform removal gives 8.34% and 8.21%, versus A at 5.67% and 5.54%. B reaches 13.70% and 13.57%. Repeat spread is well below two points.

## Decision

Stop before #2665. No tested spatial control clears the 20% target and board tolerance together. The screen march misses most shelf and wheel intersections. On the lower board most darkening survives a first-point check, and tracing every pixel barely changes the mean. Directional removal helps there at the cost of the other targets. The experiment isolates a deficit at replacement but cannot separate excessive subtraction from underestimated incoming radiance or bias in which directions survive. A discriminating further test would measure incident radiance at the actual RT first hits for both accepted and missed rays with a matched directional probe integral. Keep the current probe path. No runtime, motion or timing changes.
