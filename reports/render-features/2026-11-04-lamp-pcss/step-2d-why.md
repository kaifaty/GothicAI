#  2 step, 2 move: why the pattern on frames is not similar to main (5.11.2026)

Discussion [move 2](step-2d/vsm-still.bench) ([move 1](step-2c.md), [research](README.md)). Silence `OmniTaa*` (search 2+2filter 4/6) has not changed.

## Outcome

- **The past fence measured the flames main.**  `JIVAT_LIGHT_FREEZE=1` light freezing is only available in the branch.  main ’s binary doesn’t know her, and his footage was animated with radius and color of the lamps. Hence the penumbra mask in 42,6 % of the interior-3 frame: in fact, this is the 4,6 %. The " main error on the wide table".
- **Shifting to the light side is an early exit "all lit" on the outer search ring (1 hypothesis, yes).** The first stage takes the 2 external samples (0,79–0,94 `searchR`), does not see the flap inside the ring and gives the 1,0. In interior-2, the prohibition of this exit to the end of the search (`litall`) returns the contact shadow under the shelf: distance to the truth 5,39 → 2,77 main 2,69. In interior-3 and interior-4, it only removes part of the shift 7,29 → 4,79 and 7,87 → 5,29,  main 3,64 and 3,88.
- **Grain and netting - the rest of the noise after TAANot the wrong expectation of pattern (hypothesis 3partly).** The average 16 of patterns in a single frame (`expect`) flickers almost as if it were a main (+7…+18 %). But it's as far away as the truth is as 2+2/4/6 (interior-2.4: 5,14 / 6,90 / 7,37 against 5,39 / 7,29 / 7,87). The shift sits in the assessment itself, and TAA does not create or remove it: the output of TAA coincides with the expectation on average and differs only in flickering.
- **Constant radii have nothing to do with it (2 hypothesis, no).** Radial shift in personnel (arts`radial`) gives the same numbers as 2+2/4/6within 0,05.
- **Main on wide surfaces, it is not wrong (4 hypothesis, no).** With main frozen, it's closer to the truth than any variant: interior-3 — 3,64 vs 4,74–17,19. The net on the shadow of the wings of interior-4 gives and the main itself is stationary IGN. The truth is not.
- **The fence of the species did not pass any option:** neither 2+2/4/6neither 1+1/4/6, not the best corrected (`litall`). In all interior frames, they fail in flickering (+28…+285 %), and in interior-2.4 - in distance to the truth, except for `litall` in the interior interior-2. Therefore, the price of the corrected version was not withdrawn (paragraph 8 Brief).

##  main standard with frozen light

- `JIVAT_LIGHT_FREEZE` transferred to the main binary in temporary worktree (`/tmp/lamp-pcss-main`, `cbabc302` plus the same editing `LightGroup::tick`, no committ).
- With the `still` mode of the shader measurement, it coincides almost to the pixel: the average 0,000. Single pixels differ: up to 17 levels, ≤0,001 % pixels in the harbor, in the interior no more than 2 levels.
- It is not "up to the pixel", so the main benchmark is the main binary itself with freezing (`main-fz`; table `main`). Binary without freezing - a line `main-bin`.
- Penumbra mask – main with freezing against "hard" shadow, more 2 levels.

## Experiments and switches

Everything is in the `light_vsm_probe` shader, which includes any of these variables. His 2+2/4/6 it is the same as a binary with constants up to a pixel.

| Switcher | What it does | Hypothesis |
|---|---|---|
| `JIVAT_VSM_LAMP_EXP=still` |  TAA - fixed pattern and number of samples main | standard |
| `…_EXP=inner` | the first step of the search takes internal samples of Vogel's disk, not external ones | 1 |
| `…_EXP=litall` | "all lighted" is counted only after all search samples; the "all in the shadow" exit is the old | 1 |
| `…_EXP=radial` | sample radius `sqrt((i + ξ)/n)`, ξ is the second IGN, its own per frame | 2 |
| `…_EXP=expect` |  16 average of patterns (`taaFrame`…`+15`) in one frame | 3 |
| `…_EXP=paths` | the way of exit by color instead of light: green - illuminated after the first step, red - in the shade, blue - narrow filter, yellow - wide, gray — `faint`; lamp deposits add up | 1 |
| `JIVAT_VSM_LAMP=truth` | standard of truth: 32 search and Vogel 64 filter, no early outputs, fixed pattern | 4 |
| `JIVAT_LIGHT_FREEZE=1` | animation of the radius and color of the lamps is on the first frame | everything |

 `EXP` flags are written in comma. Scenario – [`step-2d/vsm-still.bench`](step-2d/vsm-still.bench): 1,5 exposure with, then 8 frames in a row. The last frame of the series is taken after the camera turns to the next view, so the analysis takes the first 7 frames (6 pairs). Discussion — [`why.py`](why.py).

## Table

Mac, 1920×1080 (frame 1920×959), `-vsm 1`, TAA, `JIVAT_LIGHT_FREEZE=1`. Options:
- `main` —  main binary with freezing; `main-bin` — without;
- `d6` — 2+2/4/6 (constant-binary);
- `a1` — 1+1/4/6 (constant-binary);
- the rest are the shader of measurement with 2+2/4/6 flag-and-flag `EXP`.

Numbers - penumbra mask, 8 bit, largest channel: average, in brackets the share is greater than 8 levels.

The option passes the frame if:
- it is no further than main plus the flickering of main – the noise of a still camera;
- flickering main, +10 %.

Harbor masks are less than 0,05 % of the frame (several hundred pixels), their number is noisy.  harbour-night-1 mask is empty, frame is missed.

| View | mask, % | variant | to truth (>8) | to main (>8) | flicker | flicker vs main | passes |
|---|---:|---|---:|---:|---:|---:|---|
| interior-1 | 0.6 | main | 0.74 (0.3 %) | 0.00 (0.0 %) | 0.53 | +0 % | yes |
| interior-1 | 0.6 | main-bin | 0.75 (0.3 %) | 0.01 (0.0 %) | 0.53 | +0 % | yes |
| interior-1 | 0.6 | d6 | 0.88 (0.6 %) | 0.96 (0.3 %) | 0.70 | +31 % | **no** |
| interior-1 | 0.6 | a1 | 3.76 (4.2 %) | 3.29 (2.9 %) | 1.36 | +156 % | **no** |
| interior-1 | 0.6 | inner | 1.08 (0.4 %) | 1.41 (0.1 %) | 0.69 | +29 % | **no** |
| interior-1 | 0.6 | litall | 0.84 (0.5 %) | 0.95 (0.2 %) | 0.68 | +28 % | **no** |
| interior-1 | 0.6 | radial | 0.89 (0.6 %) | 0.99 (0.3 %) | 0.70 | +32 % | **no** |
| interior-1 | 0.6 | litall-radial | 0.85 (0.5 %) | 0.97 (0.2 %) | 0.68 | +29 % | **no** |
| interior-1 | 0.6 | expect | 0.93 (0.4 %) | 1.32 (0.2 %) | 0.44 | -17 % | yes |
| interior-2 | 2.7 | main | 2.69 (4.9 %) | 0.00 (0.0 %) | 1.20 | +0 % | yes |
| interior-2 | 2.7 | main-bin | 2.69 (4.8 %) | 0.13 (0.0 %) | 1.21 | +1 % | yes |
| interior-2 | 2.7 | d6 | 5.39 (13.6 %) | 5.04 (12.4 %) | 2.48 | +106 % | **no** |
| interior-2 | 2.7 | a1 | 11.97 (36.9 %) | 11.33 (34.6 %) | 3.19 | +165 % | **no** |
| interior-2 | 2.7 | inner | 3.58 (8.6 %) | 3.90 (9.5 %) | 2.17 | +80 % | **no** |
| interior-2 | 2.7 | litall | 2.77 (5.8 %) | 3.37 (7.9 %) | 1.89 | +57 % | **no** |
| interior-2 | 2.7 | radial | 5.41 (13.7 %) | 5.07 (12.5 %) | 2.49 | +107 % | **no** |
| interior-2 | 2.7 | litall-radial | 2.81 (5.9 %) | 3.46 (8.2 %) | 1.89 | +57 % | **no** |
| interior-2 | 2.7 | expect | 5.14 (13.0 %) | 5.01 (12.5 %) | 1.40 | +16 % | **no** |
| interior-3 | 4.6 | main | 3.64 (6.8 %) | 0.00 (0.0 %) | 1.23 | +0 % | yes |
| interior-3 | 4.6 | main-bin | 5.43 (14.7 %) | 3.17 (7.3 %) | 1.32 | +7 % | **no** |
| interior-3 | 4.6 | d6 | 7.29 (22.8 %) | 6.66 (22.1 %) | 2.88 | +134 % | **no** |
| interior-3 | 4.6 | a1 | 17.19 (56.4 %) | 16.15 (54.5 %) | 4.75 | +285 % | **no** |
| interior-3 | 4.6 | inner | 5.43 (15.5 %) | 5.45 (16.7 %) | 2.51 | +103 % | **no** |
| interior-3 | 4.6 | litall | 4.79 (14.2 %) | 5.08 (15.9 %) | 2.23 | +81 % | **no** |
| interior-3 | 4.6 | radial | 7.31 (22.8 %) | 6.68 (22.2 %) | 2.89 | +134 % | **no** |
| interior-3 | 4.6 | litall-radial | 4.74 (14.1 %) | 5.12 (16.0 %) | 2.23 | +81 % | **no** |
| interior-3 | 4.6 | expect | 6.90 (21.1 %) | 6.48 (21.3 %) | 1.45 | +18 % | **no** |
| interior-4 | 5.9 | main | 3.88 (7.0 %) | 0.00 (0.0 %) | 1.27 | +0 % | yes |
| interior-4 | 5.9 | main-bin | 4.83 (8.0 %) | 1.91 (0.7 %) | 1.33 | +4 % | yes |
| interior-4 | 5.9 | d6 | 7.87 (22.6 %) | 7.60 (23.1 %) | 2.98 | +134 % | **no** |
| interior-4 | 5.9 | a1 | 16.73 (50.3 %) | 15.79 (48.4 %) | 4.43 | +248 % | **no** |
| interior-4 | 5.9 | inner | 5.69 (16.1 %) | 6.14 (17.8 %) | 2.51 | +97 % | **no** |
| interior-4 | 5.9 | litall | 5.29 (15.3 %) | 5.79 (17.3 %) | 2.32 | +82 % | **no** |
| interior-4 | 5.9 | radial | 7.84 (22.6 %) | 7.57 (23.0 %) | 2.99 | +134 % | **no** |
| interior-4 | 5.9 | litall-radial | 5.22 (15.2 %) | 5.80 (17.4 %) | 2.31 | +81 % | **no** |
| interior-4 | 5.9 | expect | 7.37 (20.8 %) | 7.22 (21.3 %) | 1.36 | +7 % | **no** |
| harbour-night-2 | 0.0 | main | 4.08 (8.3 %) | 0.00 (0.0 %) | 1.39 | +0 % | yes |
| harbour-night-2 | 0.0 | main-bin | 0.22 (0.0 %) | 4.15 (8.3 %) | 1.43 | +3 % | yes |
| harbour-night-2 | 0.0 | d6 | 0.24 (0.0 %) | 4.22 (8.3 %) | 1.44 | +3 % | yes |
| harbour-night-2 | 0.0 | a1 | 0.62 (0.6 %) | 4.56 (8.8 %) | 1.56 | +12 % | **no** |
| harbour-night-2 | 0.0 | inner | 0.28 (0.0 %) | 4.27 (8.3 %) | 1.45 | +4 % | yes |
| harbour-night-2 | 0.0 | litall | 0.21 (0.0 %) | 4.18 (8.3 %) | 1.43 | +3 % | yes |
| harbour-night-2 | 0.0 | radial | 0.24 (0.0 %) | 4.19 (8.3 %) | 1.44 | +3 % | yes |
| harbour-night-2 | 0.0 | litall-radial | 0.20 (0.0 %) | 4.18 (8.3 %) | 1.43 | +3 % | yes |
| harbour-night-2 | 0.0 | expect | 0.15 (0.0 %) | 4.13 (8.3 %) | 1.41 | +2 % | yes |
| harbour-night-3 | 0.0 | main | 0.64 (0.0 %) | 0.00 (0.0 %) | 1.50 | +0 % | yes |
| harbour-night-3 | 0.0 | main-bin | 0.91 (0.0 %) | 1.07 (0.0 %) | 1.48 | -1 % | yes |
| harbour-night-3 | 0.0 | d6 | 2.00 (2.2 %) | 2.22 (2.2 %) | 1.64 | +9 % | yes |
| harbour-night-3 | 0.0 | a1 | 6.29 (24.4 %) | 5.93 (24.4 %) | 2.03 | +35 % | **no** |
| harbour-night-3 | 0.0 | inner | 1.36 (0.0 %) | 1.36 (0.0 %) | 1.45 | -3 % | yes |
| harbour-night-3 | 0.0 | litall | 1.16 (0.0 %) | 1.42 (0.0 %) | 1.57 | +5 % | yes |
| harbour-night-3 | 0.0 | radial | 1.62 (2.2 %) | 1.78 (2.2 %) | 1.61 | +7 % | yes |
| harbour-night-3 | 0.0 | litall-radial | 1.24 (0.0 %) | 1.36 (0.0 %) | 1.52 | +2 % | yes |
| harbour-night-3 | 0.0 | expect | 1.02 (0.0 %) | 1.38 (0.0 %) | 1.37 | -9 % | yes |
| harbour-night-4 | 0.0 | main | 1.18 (1.5 %) | 0.00 (0.0 %) | 2.28 | +0 % | yes |
| harbour-night-4 | 0.0 | main-bin | 1.00 (0.7 %) | 0.93 (2.2 %) | 2.34 | +3 % | yes |
| harbour-night-4 | 0.0 | d6 | 1.60 (0.7 %) | 1.80 (1.5 %) | 2.49 | +9 % | yes |
| harbour-night-4 | 0.0 | a1 | 4.29 (12.5 %) | 4.84 (14.7 %) | 2.74 | +20 % | **no** |
| harbour-night-4 | 0.0 | inner | 1.40 (0.0 %) | 2.15 (2.2 %) | 2.48 | +9 % | yes |
| harbour-night-4 | 0.0 | litall | 1.30 (0.0 %) | 1.99 (1.5 %) | 2.43 | +7 % | yes |
| harbour-night-4 | 0.0 | radial | 1.76 (0.7 %) | 2.01 (1.5 %) | 2.46 | +8 % | yes |
| harbour-night-4 | 0.0 | litall-radial | 1.15 (0.0 %) | 1.84 (2.2 %) | 2.39 | +5 % | yes |
| harbour-night-4 | 0.0 | expect | 1.32 (1.5 %) | 1.95 (2.9 %) | 2.33 | +2 % | yes |

## Cuttings

Frozen main | 2+2/4/6 | `litall` | truth 192×192 is twice as large, the place of the greatest difference between main and Q 2+2/4/6:

- interior-2, silk-shade. U 2+2/4/6 it's a grid light that passes through it `litall` she's dark again: ![](step-2d-why/interior-2.png)
- interior-3: ![](step-2d-why/interior-3.png)
- interior-4, wing-shade. The grid has main and variants, the truth has none: ![](step-2d-why/interior-4.png)

## TAA: why the noise doesn't add up

Code `shader/antialiasing/taa_resolve.frag` and `common/graphics/renderer.cpp`, `taa.h`:
- **Share of new frame `alpha` = 0,1.** Exponential history extinguishes the variance in α/(2 − α) ≈ 0,053 times, this is ≈19 frames. Scatter of score after TAA — ≈0,23 from the spread of one frame. With 2, the yes/no search "sample is" not enough, hence +30…+130 % flickering against main.
- **Fresh footage weighs more.** The residue in the frame is basically the IGN pattern of the last 2–3 frames, and IGN has the correct spatial structure. Hence the "right pattern, not noise" in the shadow of the wings.
- **Cut-off by spread 3×3 (γ = 1).** Noisy penumbra inflates the scatter of neighbors, so cutting off the history almost does not touch and does not interfere with the averaging. The train in motion will last longer - it's watching in the clips.
- **Periods.** Shift IGN — 64 frame (`frame & 63`), camera shake – 8 phases Halton: they do not match, and this is not the reason.
- `expect` it shows the same thing: when the 16 patterns are averaged to TAA, the flickering is almost like that of main, and the shift to truth is the same.

## What I suggest for the next round

1. **Remove the early exit "all lit" after the first step** — without it, there is no shift in contact shadows (`litall`). But this output gives the most part of the savings: according to [stroke 1](step-2c.md#counters) meters, "all is illuminated" after the first stage - 26–64 % of pairs in the interior. With `litall`, finding a illuminated pair costs a 4 sample as in main. The savings will remain only in the filter (6 instead of 12) and in pairs in the shade.
2. **Twinkle.** When searching 4 samples and the 4/6 filter, the pattern on the frames still makes noise on the screen +57…+82 %. To get to "+10 %,"you need more samples per frame – this eats up the winnings. Or smoothing the score to TAA, neighbors in space, depth and normal. It's a new technique, he needs his research.
3. **An honest assessment.** Under TAA, the pattern of personnel in this scheme is cheaper than main only due to early release errors. Without them, the gain, according to the model "≈1,7 ms per sample per"pair, is about 1–3 ms from ≈11, not three times.  `litall` price not measured. I suggest that you show the user this analysis and decide:
   - take the 1 lever (1, −16 %) as the result of the step and turn on VSM on Mac with the current one PCSS;
   - or explore penumbra in half resolution - README has set it aside as a changing passageway device.

## Data

`/mnt/shared/gothic-ai/lamp-pcss/bench-2026-11-04-turn2/why/`:
- freight options - by folder on the option; `main-fz` — main freezing, `main-bin` without it;
- exit — `paths-main`, `paths-d6`;
- table — `table.md`.
