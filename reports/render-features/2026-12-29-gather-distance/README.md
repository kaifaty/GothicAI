# Near and far light in screen gather

[Issue #3074](https://github.com/kaifaty/GothicAI/issues/3074) follows the [fixed-ray incident radiance experiment](../2026-12-28-gather-radiance/README.md). Short hits select darker directions on the lower board. Can we retain the distant probe contribution while updating only short paths? Keep the [20% shelf/wheel gain requirement and individual Y and RGB limits](../2026-12-28-gather-rotated/README.md#decision-rules-and-reproduction). This diagnostic stays outside the production renderer.

## Reproduction

On 072947d5110c3d27dff1e9043903a0ac36f66e5d apply [incident.patch](../2026-12-28-gather-radiance/incident.patch), then [distance.patch](distance.patch). Follow the [same settings and masks](../2026-12-28-gather-radiance/README.md#reproduction-and-precision). Keep splitN.bin with each pilot shot. Set JIVAT_SHOT_TURN to 0, 1, 2 or 3 for azimuth offsets of 0°, 90°, 180° and 270° about the normal. Each uses the same eight inclinations and two groups of four PT continuations with common seeds. Compare full-hemisphere Y range across turns with twice the absolute full_half_diff (difference of group means). This separates sensitivity to azimuth from continuation noise on these draws. It cannot test every angular bias.

Planned limits including retries were nine game and fourteen room launches. Use p0red through p3red plus ptred, likewise white. For the game use p0, pt1, p1, p2, p3, pt2, repeat with files in run/ under each. Repeat uses the original angle and the second camera PT. The four turns all use pt1. Run [measure.py](measure.py) with NumPy from the capture root once with argument room and once with game. Report the mean of four separate errors, excluding repeat, unless a phase is specified. These are separate equal-cost samples, without averaging frames into a higher sample count.

## Distance split

The probe atlas stores R16 normalized distance over 200 m, about 0.305 cm per step. The trace already removes the origin overlap. For each valid raw probe ray use the same rotated direction and sample index as probe lighting. Split records contain eight float32 RGBA vectors per origin, weighted RGB and weight. Node classifies by probe path length up to 45 cm. Receiver reconstructs the endpoint and measures its distance from the receiver offset 0.5 cm along its normal. Both keep sector assignments based on the probe direction. Proximity does not establish visibility or matching surfaces.

Use the [previous directional estimate](../2026-12-28-gather-audit/README.md#light-controls) D normalized to the applied probe diffuse U including contact AO. For each channel, near N equals D times the ratio of near to total weighted radiance in the sector. A zero denominator gives zero near. Far is D minus N. The corresponding weight ratio q measures geometric coverage. The analysis checks that near sums never exceed totals and that adding both parts with no correction recovers A per pixel and channel. This is a normalized proxy using raw samples. It cannot uniquely decompose the filtered half-resolution output or separate direct and later bounces within a single probe ray.

A is captured probe light and B is the captured pilot. For cell, H selects screen hits after receiver gates and T is screen light with the pilot cap on the integrated input. For pixel, H selects all short RT hits per pixel and T is path-traced incident light times receiver gain. Angle brackets sum over eight slots and divide by eight. Each row gives the correction added to A.

| Mode | Correction |
|---|---|
| mean | ⟨H(T − U)⟩ |
| sector | ⟨H(T − D)⟩ |
| selected | ⟨H(T − N)⟩ |
| weighted | ⟨H(qT − N)⟩, cap scaled by q for cell |
| replace | ⟨HT⟩ − ⟨N⟩ over active pixels |
| ao | AO × ⟨HT⟩ − ⟨N⟩ |
| full | All active PT directions minus their D |

Selected can add light over a retained far contribution. Weighted limits the incoming share in mixed sectors. Replace removes the entire estimated near contribution, including in sectors without a short receiver hit. It requires complete short-ray coverage and is tested only with RT. The script checks the difference from sector against retained far minus near outside H. The centered error is the standard deviation of Y residuals against camera PT. Uniform scales A to match each tested mean. The spatial measurements include sampling noise.

## Room

Ten 640×480 RTX 3090 runs, four turns and one 481-frame reference per lamp position. [Energy](room-energy.csv) in the narrow gap is 77.57% near on red and 64.48% on white by receiver distance, versus 80.81% and 67.70% by node. In sectors selected by short RT hits the receiver shares rise to 83.79% and 74.11%. These are means of per-turn ratios.

[Room errors](room.csv) for the narrow gap in percent, Y / RGB.

| Method | Red | White |
|---|---:|---:|
| A | 20.68 / 23.15 | 30.56 / 33.16 |
| B | 18.56 / 21.18 | 29.13 / 31.83 |
| Pixel sector | 1.76 / 5.56 | 9.27 / 10.23 |
| Pixel receiver replace | 4.08 / 4.12 | 3.74 / 4.26 |
| Pixel receiver AO | 12.47 / 12.99 | 12.85 / 13.74 |

Receiver replacement improves the wide gap Y error from 12.34% to 3.20% and 20.09% to 2.67%. In the narrow gap its centered error exceeds equal-mean scaling by 0.01228 and 0.01218. The full eight-ray mean spans 0.17144–0.18249 on red and 0.09872–0.10810 on white. Maximum continuation group differences are 0.00162 and 0.00173 respectively.

## Game

Seven valid RTX 3080 runs at 1920×1080 with 370/370/639 frames for both camera references. The Windows build completed, then the newer packaging script requested an extra importer absent from this revision. The game, converter and runtime libraries required by the recorded revision were already copied. The native base resolved and all shots ran with the expected turns.

The [distance tables](game-energy.csv) classify by the first hit of the same PT path that supplies incoming light. The independent bounded query disagreed once, on one shelf ray at turn zero. PT recorded exactly 45 cm, the bounded query missed. Using the bounded mask instead changed Y and RGB errors by less than 0.00032 percentage points and centered error by less than 0.000000009. Neither lamp had a mismatch. The only negative Y values occurred in the full-direction wheel control (at most four pixels of 64,800). We retained the signed residual from subtracting the unrounded diffuse estimate from a half-float capture.

### How much light belongs to near geometry?

Mean percentages over four turns. Total is near divided by applied diffuse. Selected is near debit divided by sector debit on short per-pixel RT hits. These are shares of light, independent of the number of hits.

| Region | Node total | Receiver total | Node selected | Receiver selected |
|---|---:|---:|---:|---:|
| Shelf | 3.01 | 1.82 | 11.24 | 8.47 |
| Wheel | 0.31 | 0.24 | 1.01 | 0.86 |
| Wheel detail | 0.11 | 0.06 | 0.23 | 0.12 |
| Upper board | 2.13 | 0.44 | 28.58 | 15.36 |
| Lower board | 16.39 | 9.12 | 59.94 | 41.53 |

At zero rotation the lower board receives 495 millionths of Y from short paths. The original sector debit is 822, the receiver near debit in those sectors is 359 and the total receiver near debit is 419. Replacing the whole near contribution turns a 327 loss into a 76 gain. On the overlit shelf and wheel the corresponding incoming values are 138 and 146 versus total near debits of 83 and 18. Retaining all distant light makes both brighter. The large benefit of sector subtraction there depends on removing light classified as distant. A near occluder can block that distant light, but endpoint distance alone cannot tell which probe contributions it blocks.

### Quality

[Mean errors](game.csv) in percent, Y / RGB. Pixel methods use PT for incoming light. Detail overlaps the wheel and has no separate vote.

| Method | Shelf | Wheel | Detail | Upper | Lower |
|---|---:|---:|---:|---:|---:|
| A | 31.79 / 29.20 | 18.12 / 17.95 | 32.98 / 32.90 | 1.83 / 2.42 | 5.16 / 5.27 |
| B | 28.12 / 25.63 | 15.38 / 15.27 | 26.17 / 26.15 | 1.78 / 2.36 | 10.27 / 9.93 |
| Cell receiver selected | 32.23 / 29.67 | 18.89 / 18.81 | 33.50 / 33.48 | 2.05 / 2.63 | 2.45 / 2.87 |
| Pixel mean | 5.66 / 7.20 | 4.33 / 4.26 | 26.20 / 26.19 | 1.37 / 2.49 | 16.23 / 15.94 |
| Pixel sector | 14.07 / 12.27 | 8.16 / 8.04 | 35.76 / 35.71 | 1.08 / 1.78 | 10.30 / 10.04 |
| Pixel node replace | 31.67 / 29.14 | 19.21 / 19.13 | 33.27 / 33.23 | 0.44 / 1.49 | 9.49 / 9.13 |
| Pixel receiver selected | 33.82 / 31.38 | 19.41 / 19.34 | 33.41 / 33.38 | 2.31 / 2.90 | 1.14 / 1.71 |
| Pixel receiver weighted | 31.61 / 29.03 | 18.15 / 17.97 | 32.98 / 32.90 | 1.82 / 2.41 | 7.27 / 6.88 |
| Pixel receiver replace | 33.24 / 30.78 | 19.30 / 19.22 | 33.34 / 33.30 | 2.08 / 2.67 | 2.59 / 2.94 |
| Pixel receiver AO | 32.85 / 30.36 | 19.23 / 19.14 | 33.33 / 33.29 | 2.08 / 2.67 | 4.31 / 4.32 |

B improves the two-target median by 11.4–14.1%. Pixel receiver replacement worsens it by 4.1–7.9%. Four-mask medians for A are 11.56, 11.53, 11.63 and 11.84% versus 11.77, 10.32, 10.46 and 11.31% for that replacement. Its centered errors exceed uniform scaling on shelf (0.002733 vs 0.002703), wheel (0.005653 vs 0.005640) and lower board (0.002717 vs 0.002456). The improved board mean does not establish a spatial gain.

### Direction sensitivity and decision

The full eight-direction upper-board Y estimate before capture rounding is 0.017336, 0.002975, 0.004770 and 0.005472 versus camera PT 0.007696. The original angle repeats at 0.017368. The maximum difference between continuation groups is 0.000161 including repeat. The direction range exceeds that by about 89 times. The 125% excess at turn zero is highly sensitive to azimuth. As a diagnostic, averaging the four full outputs yields 0.007635 on the upper board but only 0.002827 against 0.004185 on the lower board. Four times the samples cannot be credited as a fixed-budget result.

At 90° even the previous pixel sector control gains 58.68% with a maximum individual regression of 1.68 points. At 0°, 180° and 270° lower-board regression exceeds two points, and at 270° wheel detail error reaches 63.73%. Selecting the best angle after seeing PT would overfit these views.

**Stop before #2665.** Distance splitting restores the lower-board mean but no near-only method reaches 20% gain on the shelf and wheel. Keep production GI unchanged. A future test would need to distinguish visibility of distant radiance behind a near blocker from radiance already occluded in the probe, and control angular variance independently. No motion or time measurements were performed.
