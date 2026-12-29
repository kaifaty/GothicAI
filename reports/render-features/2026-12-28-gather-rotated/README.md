# Screen Probe Gather after probe rotation

[Experiment #2937](https://github.com/kaifaty/GothicAI/issues/2937) on `e61b47f7d252f52c9cff6f6a743512fb2ae8ad8f`. [Rotating directions by world node](../2026-12-28-probe-sampling/README.md#full-feedback) removed most of the excess light on the two boards. Does the [previous screen pilot](../2026-12-27-gather-repeat/README.md) recover local detail on the shelf and wheel without losing accuracy on the boards?

## Decision rules and reproduction

Use the [original masks and thresholds](../2026-12-26-gi-baseline/README.md#decision-rules-before-optimization). Confirm stock error above 15% and repeat spread on shelf and wheel before scoring. Require at least 20% relative reduction of median absolute Y error and a gain beyond repeat spread. Reject individual Y or RGB regressions greater than two percentage points or repeat spread, whichever is larger. Report the four-mask median separately. Wheel detail overlaps the wheel and has no separate vote. Only passing variants proceed to motion and three paired GPU routes.

Follow the [previous patch adjustments](../2026-12-27-gather-repeat/README.md#reproduction) on Jivat. This revision already has the mesh cache include. Apply linear.patch alone for stock and PT. For bounce apply pilot.patch and capture.patch on the clean tree. For direct add direct.patch to omit reflected probe light at screen hits. Use JIVAT_LINEAR_SHOT=1, JIVAT_RT=1, JIVAT_RENDER_PIPELINE=0, JIVAT_EYE=0, JIVAT_GI=1 except 0 for PT. Measure linear indirect diffuse light before tone mapping.

Run [measure.py](measure.py) with NumPy from the capture root once with argument room and once with game. P is fresh PT, S is stock, A is the same-frame probe output in the pilot. B adds the screen term without contact AO on hits. C applies AO to both terms. D scales A at each pixel to B's luminance where possible, retaining chromaticity. E scales A by a single factor for the whole mask to match B's mean Y. The centered Y RMSE is the standard deviation of per-pixel Y differences from P. It removes the mean bias but includes reference noise. Compare B with E to check whether spatial changes improve on uniform scaling.

## Contact and edge controls

Eight RTX 3090 offscreen runs at 640×480. Use the baseline room generator and room.bench with both lamp positions for each of stock, pt, bounce and direct. Append red or white to each directory name. PT accumulated 481 frames at each position. [Room results](room.csv) use the five original rectangles plus the same corner and shelf lip as the previous pilot. One capture per condition.

| Lamp and gap | Y error % A → B, bounce | Y error % A → B, direct | Gap/back Y, PT | Gap/back Y, A → B, bounce |
|---|---:|---:|---:|---:|
| Red narrow | 20.69 → 17.56 | 20.68 → 22.76 | 1.240 | 1.060 → 1.100 |
| White narrow | 30.58 → 28.23 | 30.58 → 33.15 | 0.662 | 0.508 → 0.524 |
| Red wide | 12.34 → 11.87 | 12.34 → 12.61 | 1.297 | 1.225 → 1.230 |
| White wide | 20.11 → 19.93 | 20.11 → 20.42 | 0.823 | 0.727 → 0.727 |

Bounce brings the narrow gap mean closer to PT on both sides. On red, centered error grows from 0.00843 to 0.01143. Direct darkens both narrow gaps beyond tolerance. At the white-side ceiling neighbour the direct Y error increases from 24.48% to 32.03%.

[Room coverage](room-coverage.csv) is identical for both hit models. 3.263% of rays hit. Of 19,200 cells, 16,153 had no hits and the remaining 3,047 were partial. Both B and C preserve A exactly on zero-hit cells. Partial cells retain the original weight for missed rays by construction. The capture does not identify individual depth and normal rejections. B changes 13.20% of pixels and 6.28% in the outer 16 pixels. On white the right border P99 absolute Y change reaches 0.08874 for bounce.

For each phase i, step_i is the mean absolute Y difference to the next pixel pooled across rows and columns where the starting coordinate modulo four is i. Phase 3 crosses cells. On red, bounce raises this step from 0.00079 to 0.00272 while the other B steps range from 0.00083 to 0.00143. On white it rises from 0.00079 to 0.00248. The four-pixel sampling grid leaves a measurable discontinuity.

## Game results

Eight RTX 3080 runs at 1920×1080 with the [baseline camera script](../2026-12-26-gi-baseline/quality.bench) and the same Windows window lookup adjustment. Use directories one and two, with linear captures under each mode's run/ directory. Run stock, pt, bounce, direct then reverse the order for two. Insert toggle pathtrace before the first time command for pt. Both references accumulated 370, 370 and 639 frames. Keep the same waits across modes. [Per-region data](game.csv) repeat P and S under both variants for convenience.

| Region | S error % in runs one / two | Spread, Y / RGB points | Bounce A → B, one / two | Direct A → B, one / two |
|---|---:|---:|---:|---:|
| Shelf | 31.52 / 31.78 | 0.262 / 0.199 | 31.35 → 27.57 / 31.69 → 27.89 | 32.49 → 28.09 / 30.91 → 26.63 |
| Wheel | 18.11 / 18.08 | 0.026 / 0.042 | 18.17 → 16.37 / 18.16 → 16.41 | 18.12 → 16.11 / 18.08 → 16.08 |
| Upper | 1.88 / 1.87 | 0.018 / 0.015 | 1.82 → 1.62 / 1.88 → 1.68 | 1.81 → 1.53 / 1.60 → 1.33 |
| Lower | 5.58 / 5.50 | 0.087 / 0.050 | 4.99 → 13.14 / 5.52 → 13.58 | 4.93 → 17.71 / 5.39 → 18.01 |
| Wheel detail | 31.96 / 32.16 | 0.199 / 0.207 | 32.73 → 23.16 / 33.95 → 24.47 | 33.18 → 23.43 / 32.16 → 22.30 |

Errors are absolute relative mean Y except RGB, which uses L1 of mean RGB divided by the PT channel sum. Spread is the range across the four S and P combinations. Both targets clear the entry thresholds. For each run take the median over regions first, then compute relative gain from A. The measured improvement exceeds repeat spread but falls short of 20% even compared to S (best 14.41% with direct C).

| Variant | Run | Two-target median % A → B | Gain B / C | Four-mask median % A → B |
|---|---|---:|---:|---:|
| Bounce | one | 24.759 → 21.967 | 11.28% / 11.54% | 11.576 → 14.753 |
| Bounce | two | 24.927 → 22.150 | 11.14% / 11.39% | 11.843 → 14.999 |
| Direct | one | 25.302 → 22.099 | 12.66% / 12.73% | 11.523 → 16.911 |
| Direct | two | 24.495 → 21.357 | 12.81% / 12.89% | 11.731 → 17.044 |

The lower board is already too dark. In the first bounce run, P is 0.004184, A is 0.003976 and B falls to 0.003635. RGB error grows from 5.14% to 12.82%. This exceeds the two-point limit. AO on hits makes the Y error worse in both repeats.

The wheel detail improves in mean Y, but B loses to uniform scaling E on centered Y RMSE for the shelf, wheel and wheel detail in both runs and both variants. For example, on the first bounce shelf A/B/E give 0.002653/0.002654/0.002628. B and the per-pixel brightness control D have median target RGB errors of 20.64% and 20.60%. E uses a fitted mean for each mask and is only a diagnostic. The measured gains do not demonstrate restoration of detail.

[Game coverage](game-coverage.csv) ranges from 2.02% to 3.77% accepted rays. B changes Y on 9.18–17.28% of pixels and 7.06–8.10% of the outer 16-pixel frame. No zero-hit cell changed in B or C. The first bounce interior has a phase 3 step of 0.001221 against 0.001082–0.001095 inside cells, a smaller grid effect than in the room.

## Decision

Reject both spatial variants on the rotated baseline. Keep the existing world probes. The static failures stop the experiment before clips and GPU timing. No timing from the previous base is transferred here. No experimental shader, runtime switch or history buffer is retained. [Temporal stabilization](https://github.com/kaifaty/GothicAI/issues/2665) and [combined evaluation](https://github.com/kaifaty/GothicAI/issues/2666) still lack an accepted spatial input.
