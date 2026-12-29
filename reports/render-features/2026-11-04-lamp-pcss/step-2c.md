#  2 step, 1 move: PCSS lamp price on Mac and "penumbra-width sampling lever" (4.11.2026)

Continues [research](README.md). The pattern of samples on the frames under TAA is the next move, there is no it.

## Outcome

- **Price of the filter in the interior - 10–14 ms** interval of the encoder of lighting (PCSS minus "a hard" shadow in one sample, rather)than 7,6 ms. How I assessed the step 2b. Almost all of it is in the 3–4 (21–24 ms) form, where the pixel is the 2,5 lamp. In the night harbor, the filter is within noise: the lamps illuminate 1–5 % of the frame.
- **Emphasis is in the number of samples, not in the arithmetic of the plane of the receiver.** The "flat"(variant same samples, compared to the depth of the receiver is no) cheaper than the current one. The price grows linearly with the number of samples: ≈1,75 ms per one extra sample per "lamp-pixel pair in" the interior.
- ** 1 lever is made and enabled by default.** Narrow penumbra (up to 1,5 texel) filtered 4 samples instead of 12. Checking the neighboring edge is the actual radius of the search and filter, not the largest (24 texel). Price of the filter in the interior – 13,7 → 11,4 ms (−16 %),  3–4 — 24,4 → 21,0 and 21,4 → 17,1 ms. In the harbor, the difference is within noise.
- **The old look.** The frames of two runs of the same code coincide to a pixel, so that the difference with the lever is formally greater than zero noise. It is smaller than 4 levels of 255 in 99,9 % pixels, and more 8 levels in 0,012 % pixels, at the edges of the shadows. Neighboring footage of the same still camera (100 ms, flame and flash of light) differ in 25–100 times stronger.
- **The goal of "three times cheaper" with one lever 1 is unattainable.** Even if all the pairs that reach the filter were in the first 4 sample, the filter would cost ≈45 % of the current one: 4 of the first search sample gets each pair. The third part requires to reduce and the first search is a pattern of frames under TAA (section "What I suggest for a pattern on personnel").

## What's added for measurement

Everything is through the environment variables. Without them, the game takes the previous shader `light_vsm(_orm).frag`, in which there is no measurement code.

- **`light_vsm_probe(_orm).frag`** — same `light.frag` with `-DVSM_LAMP_PROBE`. The game takes it if any of the variables below is set.
- **`JIVAT_VSM_LAMP=hard`** — "hard" shadow: one sample of `textureGather` in the center, as `faint`.
- **`JIVAT_VSM_LAMP=flat`** — samples are the same, but each texel is compared to the depth of the receiver `Pf.z`, without a plane along the beam.
- **`JIVAT_VSM_LAMP_NARROW=<тексели>`** — penumbra `OmniNarrow` (1,5); `0` — always 12 filter samples, i.e. filter to lever.
- **`JIVAT_VSM_STATS=1`** — page-line VSM time 5 c add two lines:
  - `vsm lamp stats` — "lamp-pixel pairs at" the filter, pixels illuminated by at least one lamp, lamps per pixel, pairs without `faint`, share of outputs after the first 4 samples (lit / in the shadow), samples per pair, the proportion of samples with checking the neighboring edge and reading from it;
  - `vsm lamp filter` — histogram of penumbra `filterR` in the texels of the center of the face (1 - floor ≤1,5, ≤2, ≤3, ≤6, wider), the search share on the 1,5 texel floor and the proportion of pairs that filter the 4 sample.

  Counters count one frame of five seconds: the buffer `LampProbe` (16 counters and mark per pixel) is reset after reading, and the next frame writes it atomics. The rest of the counter frames are not touched.

Interval analysis – [`lamp_passes.py`](lamp_passes.py): average per frame encoders, in the labels of which there are `Point lights`. On Metal, it is one encoder `DirectSunLight-VSM | AmbientLight | Point lights | Sky`: VSM sun, background and lamps. Staff comparison — [`frame_diff.py`](frame_diff.py).

## Cost

M1 Pro, `scripts/perf.sh interior harbour-night`, `PERF_WINDOW=2560x1440`, `JIVAT_GPU_PASSES=1`, build `build-perf`. The window rests on the screen drawable — 5120×1918, 9,8 Mpix, like a step 2b. Each column is the average of four types of place, MS per frame of the encoder lighting. Two runs of each option, options mixed.

**Round 1** — lever-lever (`19f2f0c6`):

| Variant | interior, run-off | interior, mean | harbour-night, run-off | harbour-night, mean |
|---|---|---:|---|---:|
| current PCSS | 22,01 / 22,60 | 22,3 | 5,47 / 4,89 | 5,2 |
| " shadow | 13,98 / 9,99 | 12,0 | 6,25 / 4,72 | 5,5 |
| «flat» | 24,17 / 22,66 | 23,4 | 5,42 / 5,32 | 5,4 |
| `-vsm 0` | 5,02 / 5,36 | 5,2 | 3,00 / 2,98 | 3,0 |
| **filter-price** (PCSS − hard-core) | | **10,3** | | **≈0** |

**Round 2** — before and after the lever, in one series:

| Variant | interior, run-off | interior, mean | species 3 / 4 | harbour-night, mean |
|---|---|---:|---|---:|
| PCSS lever-lever | 23,87 / 25,05 | 24,5 | 35,8 / 33,4 | 4,40 |
| PCSS levered | 21,16 / 23,32 | 22,2 | 32,4 / 29,1 | 4,56 |
| " shadow | 9,88 / 11,73 | 10,8 | 11,4 / 12,0 | 4,65 |
| **filter-price** | | **13,7** | 24,4 / 21,4 | ≈0 |
| **filter price** | | **11,4** (−16 %) | 21,0 / 17,1 | ≈0 |

- **Noise.** One option between runs is to 4 ms ("hard" shadow in the 1: 14,0 and 10,0), between rounds - ≈2 ms (PCSS 22,3 and 24,5). The leverage is only compared within the round 2.
- **Species 1–2** interior (1,5 lamps per pixel, 80–88 % outputs after 4 samples): filter costs 1–5 ms.
- **`-vsm 0`** — 5,2 ms. The difference between a "hard" shadow with it (≈6–7 ms in the interior) is the VSM sun and one sample of lamps, not a filter.

Folders (on storage - `/Volumes/shared/gothic-ai/lamp-pcss/bench-2026-11-04/`, without `run/`):
- round-trip 1: `perf-20261104T124457Z-47917`, `…T124830Z-56900`, `…T125046Z-61228`, `…T125300Z-67498`, `…T125505Z-73068`, `…T125719Z-77732`, `…T125928Z-79995`, `…T130154Z-84834`;
- round-trip 2: `…T155237Z-75298`, `…T155533Z-77575`, `…T155759Z-79546`, `…T160225Z-83815`, `…T160645Z-87768`, `…T161059Z-90914`;
- compliance with the options in `runs.txt`.

## Counters

 `perf-20261104T130650Z-95745` (`JIVAT_VSM_LAMP_NARROW=0`, filter to lever) and `…T131101Z-4778` (runs lever lever). Line times in 5 s: the species is determined by the number of pairs. The values of both runs in one form are equal to fractions of a percent, except for samples and the proportion of 4 samples.

| Location | Couples | pixel-light | No `faint` | Exit after 4 (lit/in shadow) | Samples a couple before the after | Filter on 4 samples | Half-dawn on the floor 1 texel |
|---|---:|---:|---:|---|---|---:|---:|
| interior, light-headedness | 3,9 M | 1,54 | 95 % | 88 % (26 / 63 %) | 5,90 → 5,70 | 11 % | 12 % |
| interior, middle-class | 7,9 M | 1,66 | 89 % | 81 % (46 / 35 %) | 7,08 → 6,51 | 37 % | 52 % |
| interior, heavy (3) | 23,4 M | 2,52 | 94 % | 70 % (64 / 6 %) | 8,75 → 7,69 | 44 % | 78 % |
| interior, heavy (4) | 24,4 M | 2,56 | 92 % | 75 % (53 / 21 %) | 8,00 → 6,81 | 59 % | 75 % |
| harbour-night | 0,07–0,49 M | 1,00–1,09 | 66–86 % | 57–98 % | 10,9 → 7,7 | 56–94 % | 67–93 % |

- **Half-dawn.** In pairs that have reached the filter, in the interior 75–78 % of penumbra sit on the floor (`filterR` = 1 texel center of the boundary). Wide 3 Texels - 6–9 % in heavy species and up to 40 % in light.
- **Why 4 Samples Take Less Pairs Than They Place on the Floor.** The threshold is considered in the texels where they are smallest: the texel at the edge of the edge of the edge of the 1/(1+x²) less corner-point. The floor in 1 is the center texel at the edge of the edge - up to 2 local texels, and such pairs remain on 12 samples.
- **Neighborhood.** With the actual radius test, the proportion of samples that choose the edge fell from 15–27 to 7–11 % (first run with counters, `perf-20261104T124102Z-42221`). Only 0,5–2 % of the samples are read from the neighboring edge.
- **Search on the floor of 1,5 tex** in the interior does not occur: the flame of the candle gives a wide cone search.

## What the filter comes up with

- **Not in plane arithmetic.** "flat" removes division and `clamp` for each texel, but the price is the same: 23,4 ms vs. 22,3 ms in the 1 round, within noise.
- **In the sample count.** The price falls straight:
  - to the lever: 7,75 extra sample per pair (8,75 − 1 in "hard") → 13,7 ms, that is, 1,77 ms per sample;
  - after: ≈6,7 → 11,4 ms, 1,70 ms sample.
- **What is inside the sample – `textureGather` or work around it** (`vsmMapDirToFace`, division of `df.xy/df.z`, depth of `OmniZk/(z4 + OmniZk)` flap on 4 Texel, offset and comparisons, this)measurement does not separate: "flat" removes only the plane. For levers, it doesn't matter - they all reduce the number of samples.
- **Cheap wins in the sample itself are almost selected.**
  - `homeOnly` on the actual radius made: checks of the neighboring edge - two to three times less.
  - Search without bilinear weight is unlikely to give anything: the search does not use the returned `lit`, and after substitution of the function, its calculation is dead code (SPIR-V before the Metal compiler this was not checked).

## Lever 1

`shader/lighting/light.frag`, `omniShadow`:
- **Narrow penumbra.** If `filterR ≤ OmniNarrow·texel/(1 + x²)`, the filter is 4 of the sample on a square of radius 0,7071·`filterR` with the same rotation IGN. Here `OmniNarrow` = 1,5, `x` is the largest receiver coordinate on the edge.  12 samples on the disk have the same second moment (r²/2). Widely, the old 12.
- ** 1,5 threshold selected by personnel.** With the 3 (`JIVAT_VSM_LAMP_NARROW=3`) threshold, the difference from code to lever is twice as large p99.9 to 7 levels, greater than 8 levels – 0,02–0,05 % pixels.
- **Checking the neighbouring edge** — separately for search (`searchHome`, `searchR`) and for filter (`filterHome`, `filterR`), formerly one for 24 texels. Multiplier -- 2,5 instead 2. Turning to a small angle shifts the coordinate of the face to √(1+x²)·√(1+x²+y²) more than that 2 in the middle of the edge, 2,45 in the corner. The sample that stays on its edge reads the same thing in both ways, so the `homeOnly` extension does not change the view.
- **Searching for the shutter** unabridged. Second 4 search samples are obtained only by pairs with mixed response of the first four, ≈1,2 samples per pair in heavy species. Reducing them means changing your assessment d₁/d₂ and penumbra width, and it's not the same "species anymore"; place in the pattern of the staff.

## Type

`scripts/bench.sh vsm-clips`, Mac, `TEMPEST_WINDOW_SIZE=1920x1080`, `JIVAT_VSM=1`;  1920×959 (frames window rests against screen).  `b1` and `b2` runs to the lever, `a15` runs to the lever, `a3` runs to the threshold 3. Difference by largest channel, 8 bit:

| Frame | b1 ↔ b2 (noise) | b1 ↔ a15: medium / p99.9 /max / >8 | b1 ↔ a3: mean / p99.9 / >8 | next-facing frame via 100 ms: average / p99.9 / >8 |
|---|---|---|---|---|
| interior-1 | 0 | 0,000 / 0 / 7 / 0 % | 0,000 / 0 / 0 % | 0,048 / 2 / 0,001 % |
| interior-2 | 0 | 0,005 / 2 / 31 / 0,003 % | 0,013 / 4 / 0,020 % | 0,512 / 43 / 0,98 % |
| interior-3 | 0 | 0,020 / 4 / 45 / 0,012 % | 0,040 / 7 / 0,046 % | 0,593 / 22 / 0,65 % |
| interior-4 | 0 | 0,022 / 4 / 19 / 0,012 % | 0,034 / 6 / 0,039 % | 0,958 / 23 / 1,09 % |
| harbour-night-1 | 0 | 0,000 / 0 / 2 / 0 % | 0 | 0,271 / 7 / 0,046 % |
| harbour-night-2 | 0 | 0,000 / 0 / 1 / 0 % | 0 | 0,279 / 7 / 0,065 % |
| harbour-night-3 | 0 | 0,000 / 0 / 9 / 0 % | 0 | 0,258 / 5 / 0,017 % |
| harbour-night-4 | 0 | 0,000 / 0 / 5 / 0 % | 0 | 0,228 / 5 / 0,018 % |

- **Noise "code with itself" - zero.** The scenario is deterministic: the same sid, at the same time, the frames of two runs of the same binary coincide to a pixel. Formally, any lever that changes samples is "more noise".
- **The second standard - neighboring frames of one stationary camera.** Same scenario with second frame via 100 ms (run `n1`, binary to lever). They differ in the flame of the candle and the flickering of its light on the walls and floor - this is what the eye sees. On average, they differ in 25–50 times more than the lever.
- **Where the lever changes the picture.** Only in the interior, rare spots on the edges of the shadows. The harbor is unchanged: there almost all narrow penumbras lie on the floor, and the 4 and 12 samples give the same result.
- **Couples with the biggest difference**,  192×192 cutout is twice as large (up to | the | lever difference ×4):
  - interior-3: ![](step-2c/lever-interior-3.png)
  - interior-4: ![](step-2c/lever-interior-4.png)
  - interior-2: ![](step-2c/lever-interior-2.png)
- **For comparison, a neighboring frame** interior-4 via 100 ms, same cutout: ![](step-2c/next-frame-interior-4.png)

Clips of the script (`harbour-brazier`, `walk-brazier`, `interior-pan`) shot in the same runs; footage and clips - on the vault, `…/bench-2026-11-04/shots/{b1,a15,b2,a3,n1}`. A couple of clips "now | is cheap" for the user collect after the pattern on the frames: he changes the picture in motion, the 1 lever – no.

## What I'm suggesting for a staffing pattern

The goal is the price of the filter in the interior is not more than a third of the current: ≈4,5 ms from 13,7, that is, ≈2,6 of the extra sample per pair against the current 7,75 (≈6,7 with a lever). On the counters:

- **First search 2 sample 4**, twisted IGN staffed. The first 4 sample is given to each pair, and this is ≈3 from the 6,7 extra sample. 70–88 % pairs come out on the first search, and for them, 2 samples × 4 of the = 8 texels usually give the same answer. A mistake on the edge in a few frames will get TAA.
- **Second search - 2 samples**, not 4: it reaches 12–30 % of pairs.
- **Filter** — 4 sample for narrow penumbra, as now, and 6 for wide instead 12. Wide penumbra (wider than 3 texels) in heavy 6–9 %, and the noise there TAA hides the worst; if the clips show the grain, 8.
- **Evaluation:** 0,7·2 + 0,3·(4 + ≈4,6) ≈ 4,0 sample per pair, ≈3,0 extra → ≈5,2 ms, ≈38 % of the current. Up to a third is missing ≈0,7 ms. Can get them:
  - output after 1 of the penumbra search sample (75 % of filtered pairs sit on the floor);
  - or the threshold of narrow penumbra in the texels of the center of the edge, and not in local: another ≈20 % of the filtered pairs will go to the 4 sample.

  Both options are decided by clips, not by stop frames.
- **No TAA (`-taa 0`)** — current fixed pattern and current number of lever samples 1.

## Checks

- `~/.codex/checks/gothic/mac-contract.sh "$PWD" gothic-taa-test gothic-vob-layer-test` and assembly of `Gothic2Notr` - as a result of the move.
- Ryzen no race (briff: queue busy training); fence "at Ryzen frame time within noise" - before the VSM on the Mac.
