# Trails and lost details of the temporal antialiasing in motion

2026-12-30, issue #2390. Base revision `b4a1fadb0`.

**Answer.** Two defects, one cause, both fixed. Behind a runner native TAA kept the old colour of the ground for
about five frames. Under TAAU the runner's shadow hardly appeared at all. In both cases the anti-flicker, made for
needles thinner than a pixel, held a history that already belonged to another picture.

![Before and after](before-after.jpg)

Two moments of the clip `run`, brightened 1.5 times: no history, TAA before and after, TAAU before and after.

## Scene

[`taa-trails.bench`](../../../scripts/bench/taa-trails.bench) records five clips. The bench step is fixed at 1/30 s
and the seed is the same, so frame k shows the same moment in every run.

| Clip | What moves | Camera |
|---|---|---|
| `run` | the hero runs across the market and leaves the picture | `NW_CITY_MERCHANT_TRADE_04`, `cam look 120`, `cam world 600 170 0`, held |
| `halt` | the hero runs and stops in the picture | the same |
| `blade` | sword strikes, the body stays | the same place, `cam look 130`, `cam world 330 60 90`, held |
| `turn-town` | the camera turns 40° in 0.4 s, stands 0.6 s, turns back | from `blade` |
| `turn-forest` | the same among ferns and branches | `NW_FOREST_PATH_16`, `cam look 150`, `cam world 500 230 0` |

| Mode | Environment | Internal / output |
|---|---|---|
| No history | `JIVAT_TAA=0` | 640×480 / 640×480 |
| TAA | `JIVAT_TAA=1` | 640×480 / 640×480 |
| TAAU | `JIVAT_TAA=1 JIVAT_RENDER_SCALE=0.667 JIVAT_UPSCALE=taau` | 426×320 / 640×480 |
| Control | the mode with `JIVAT_TAAU_ANTI_FLICKER=0` | the same |

All runs: noon, NEWWORLD, offscreen on an RTX 3090. The other settings are the defaults. The clips are nearly
lossless (`JIVAT_BENCH_ENCODER="-c:v libx264 -preset veryfast -crf 1"`). [`metrics.py`](metrics.py) compares them.

## What was found

`old` is the share of the old colour left on ground the runner has just uncovered. `shown` is the share of the new
colour where the runner or the shadow has just arrived. Medians, clip `run`, by frames since the change.

| Mode | `old`, frames 1–5, % | `shown`, frames 1–4, % |
|---|---|---|
| No history | 4, 3, 3, 3, 3 | 100, 100, 100, 100 |
| TAA before | 30, 14, 9, 6, 5 | 70, 87, 93, 97 |
| TAA, control | 7, 4, 3, 3, 3 | 97, 99, 100, 100 |
| **TAA after** | **10, 5, 4, 3, 3** | **96, 98, 99, 99** |
| TAAU before | 6, 4, 4, 4, 3 | 33, 55, 54, 51 |
| TAAU, control | 9, 5, 4, 3, 3 | 88, 96, 97, 97 |
| **TAAU after** | **6, 3, 3, 2, 2** | **90, 95, 96, 96** |

The floor of 3–4 % is the light that changes during the clip. The other clips agree: behind the blade TAA left
30, 13 and 7 % before and 14, 6 and 3 % after.

| Suspect | Result |
|---|---|
| Visibility of the object | Fine. The runner, the blade and the shadow are in every frame of `JIVAT_TAA=0` |
| Motion vectors | Not the cause. The control has the same vectors and no trail |
| Reactive mask | Not involved. People, ground and shadow are opaque and have no mask |
| History reset | Works as designed. The turn makes about 3° a frame, a cut starts at 30° |
| Anti-flicker | **The cause of both defects.** Without it the trail goes and the shadow returns |

The anti-flicker clips the history only half way and keeps at least half of its weight where nothing moves. TAAU also
remembers the colour box of the last frames. A pixel of the ground does not move either when a figure leaves it or
a shadow covers it. TAAU sees the figure by its depth, but a shadow has none.

## The fix

A missed needle leaves its background in the history around the pixel, and this frame's colour box has the same
colours. After a figure or a change of light, none of the history around the pixel fits the box. `historyApart`
(`temporal_common.glsl`, checked on the CPU by `gothic-taa-test`) compares five points of the history with the box.
From one box extent away the holding fades, from two there is none. Colours within 20 % of the luminance count as the same.

- Native TAA takes the five points its cubic filter reads anyway.
- TAAU makes the test once per input pixel in `taau_prepare.frag`, only where nothing moves, and marks the pixel as an
  edge. The kept box is dropped there too.

Two other tests for TAAU were tried and dropped. The distance to the kept box and its two bounds left the shadow
in shreds, because on cobbles with dark joints the box in the light and in the shadow overlap.

## Flicker and sharpness

Share of pixels, %, that flicker by more than 4 levels of 255 while everything stands. The forest is recorded
without wind (`JIVAT_FOLIAGE=light`).

| Clip, part | TAA before | TAA after | TAAU before | TAAU after |
|---|---|---|---|---|
| Market, `run` after the hero has left | 0.300 | 0.318 | 0.034 | 0.042 |
| Forest before the turn | 0.714 | 0.742 | 0.150 | 0.259 |
| Forest after the turn | 0.577 | 0.639 | 0.100 | 0.202 |

With the anti-flicker off the market gives 0.728 % in TAA and 0.129 % in TAAU. The mean gradient of the standing
picture has changed by at most 0.4 %. After the turn back the sharpness in the town recovers as before, frame by
frame: 0.47, 0.72, 0.75 … 0.92 in TAA.

## Cost

RTX 3080, output 2560×1440, `perf-market.bench`, one `quiet` job with the build before and after. Median GPU time over
the four views, ms. TAA ran twice in the order before, after, after, before.

| Pass | Before | After |
|---|---|---|
| `TAA` | 0.245–0.261 | 0.270–0.276 |
| `TAAU-prepare`, internal 1707×960 | 0.182–0.204 | 0.255–0.284 |
| `TAAU` | 0.239–0.261 | 0.238–0.259 |

That is about 0.02 ms for TAA and 0.07–0.08 ms for TAAU. The whole frame, 8.2–13.1 ms in TAA, differs by less than
between repeats of one build.

## Checked cases

| Case | TAA | TAAU |
|---|---|---|
| Fast pass in front of a background | trail fixed | no trail before or after |
| Shadow of a runner | delay fixed | loss fixed, some grain stays |
| Stop after a run | old colour 32 → 18 % in the first frame | unchanged, 8 % |
| Blade | old colour 30 → 14 % | unchanged, 5–6 % |
| Turn and return, town | no trail, sharpness unchanged | the same |
| Turn and return, forest | the same within the noise of the light | the same |

## Limitations

- The TAAU shadow keeps some grain: a tenth of its pixels show less than a third of the shadow in the second frame.
  The control has grain too, but less (57 %).
- TAAU flickers more than before on thin bright slivers over dark ground.
- The look was checked at 640×480 offscreen. Nobody has yet judged it by eye at 1440p, and Metal was not run.
- The leaves and clouds in `halt` and `blade` also count as covered and uncovered, so only the medians are used there.
