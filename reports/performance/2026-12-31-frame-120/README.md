# 120 FPS in five scenes

[Check #2396](https://github.com/kaifaty/GothicAI/issues/2396). No change of the engine.

**The goal is a p99 of the whole frame of 8.33 ms or less. Seen through the player's own camera, no scene meets it in all its
views.** The market comes close, the dense city is far off. The card sets the pace everywhere: the processor needs 2–6 ms of a
frame.

| Scene | Camera | Views within the goal | p99 of the views, ms |
|---|---|---|---|
| Market at noon | the game's | 3 of 4 | 8.28, 8.42, 8.02, 7.90 |
| | orbit | 2 of 4 | 7.44, 8.16, 11.32, 9.29 |
| Harbour at midnight | the game's, a street with lamps | 0 of 4 | 10.18, 10.03, 9.73, 9.74 |
| | orbit, a place without lamps in view | 4 of 4 | 8.07, 7.67, 7.69, 7.31 |
| Forest road | the game's | 0 of 4 | 8.61, 8.62, 9.36, 10.20 |
| | orbit | 1 of 4 | 8.80, 7.76, 9.50, 9.57 |
| Fight with eight bandits | the game's | 0 of 1 | 9.36 |
| | orbit | 1 of 4 | 8.76, 7.91, 8.57, 8.89 |
| Dense city, 84M triangles | fixed and a flight | 0 of 3 | 12.98, 12.63, 12.86 |

**Why two cameras.** The four older scenes turn the camera round the hero at a set distance, whatever stands there. In the forest
it ends up inside bushes, at the market once inside a house, and two of the four harbour views are a dark wall. So the harbour's
result says little about playing. [perf-player.bench](../../../scripts/bench/perf-player.bench) measures the same kinds of
places with the camera the game itself places behind the hero.

## Protocol

- **Checked** 4c96e1dd07d76f18b597bbf394b8ad89eb0c2848, `main` with #2387–#2395. **Control**
  c4e92da6ede4c7100aa75a57c0817933bd7a8f7f, `main` right before the first change of the renderer in that series
  (#3369). Other merged work of 30–31 December is in between as well.
- Windows, Vulkan, RTX 3080 held at 1365 MHz by its owner (1350–1365 in the runs), driver 621.47, Ryzen 9 3950X, 32 GB,
  a 2560×1440 window, default settings: ray tracing, GI and TAA on, displacement off, no upscaling.
- [Market](../../../scripts/bench/perf-market.bench), [forest](../../../scripts/bench/perf-forest.bench),
  [harbour](../../../scripts/bench/perf-harbour-night.bench) and [fight](../../../scripts/bench/perf-combat.bench) run on
  the imported base game without a content pack. The [city](../../../scripts/bench/highpoly-nanite.bench) runs with
  `highpoly_bench_assets.py --seed 73013 --tile-grid 250 --tex-size 512 --instances 12 --cook-lod`.
- One `quiet` reservation, three runs a side in alternating order, `JIVAT_GPU_PASSES=1`. The scenes warm up 10 s after the
  teleport and measure 8 s a view, the flight over the city 10 s. One more run a scene without `JIVAT_GPU_PASSES` gives the
  same medians within 0.25 ms, so the pass timers do not decide the result.
- `perf-player.bench` ran in a second `quiet` reservation of the same day with the same two builds, three runs a side in
  alternating order.
- The frame is the time between two submitted frames. `python3 frame120.py frames.csv RUN_DIR...` makes
  [frames.csv](frames.csv), one row for each run and view.

## Whole frame through the game's camera, ms

Mean of three runs, for p99 with their range. "Worst" is the longest frame of the three runs, "over" the share of frames longer
than 8.33 ms.

| View | Control p99 | p50 | p95 | p99 | Worst | Over, % | Processor p99 | Card p50 | Card p99 | Card waits for its second queue |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Market 1 | 8.39 (8.23–8.61) | 7.11 | 7.77 | **8.28** (8.18–8.42) | 10.1 | 0.9 | 5.67 | 7.06 | 7.40 | 0.79 |
| Market 2 | 8.60 (8.52–8.67) | 7.51 | 8.07 | 8.42 (8.34–8.46) | 13.2 | 1.4 | 4.03 | 7.47 | 7.75 | 0.80 |
| Market 3 | 8.21 (8.10–8.34) | 7.10 | 7.69 | **8.02** (7.95–8.07) | 9.1 | 0.2 | 3.09 | 7.04 | 7.34 | 0.95 |
| Market 4 | 8.05 (8.01–8.08) | 7.08 | 7.59 | **7.90** (7.87–7.95) | 9.8 | 0.2 | 3.09 | 7.06 | 7.30 | 0.86 |
| Harbour street 1 | 10.21 (10.08–10.32) | 9.05 | 9.69 | 10.18 (9.97–10.54) | 12.4 | 97.2 | 5.82 | 8.97 | 9.43 | 1.76 |
| Harbour street 2 | 10.14 (10.03–10.33) | 9.10 | 9.65 | 10.03 (9.92–10.20) | 12.4 | 98.8 | 3.61 | 9.00 | 9.46 | 1.40 |
| Harbour street 3 | 9.81 (9.78–9.82) | 8.86 | 9.38 | 9.73 (9.64–9.79) | 12.5 | 95.1 | 2.81 | 8.78 | 9.13 | 1.71 |
| Harbour street 4 | 9.86 (9.79–9.90) | 8.91 | 9.40 | 9.74 (9.73–9.74) | 20.1 | 96.6 | 2.79 | 8.85 | 9.16 | 1.90 |
| Forest road 1 | 8.74 (8.67–8.84) | 7.84 | 8.33 | 8.61 (8.53–8.66) | 10.9 | 5.1 | 3.32 | 7.80 | 8.10 | 1.25 |
| Forest road 2 | 8.80 (8.74–8.84) | 7.92 | 8.37 | 8.62 (8.52–8.69) | 11.3 | 6.1 | 2.05 | 7.88 | 8.17 | 1.35 |
| Forest road 3 | 9.54 (9.47–9.59) | 8.63 | 9.09 | 9.36 (9.32–9.43) | 10.1 | 92.5 | 2.77 | 8.61 | 8.86 | 1.44 |
| Forest road 4 | 9.42 (9.35–9.48) | 8.44 | 9.03 | 10.20 (9.11–12.27) | 256.4 | 70.4 | 4.23 | 8.41 | 8.67 | 1.51 |
| Fight | 9.50 (9.29–9.71) | 8.05 | 8.88 | 9.36 (9.18–9.46) | 12.4 | 27.9 | 4.13 | 8.03 | 8.72 | 1.52 |

- **One run of forest road 4 has a frame of 256 ms**, and three more of 15–37 ms. The recorded work inside them is
  ordinary, 4–5 ms on the processor and 8.4 on the card. The time passes between two frames, 247 ms of it once. No other
  run has a gap longer than 14 ms. What held the game is not known. The other two runs give a p99 of 9.17 ms.
- **Against the control** the median is lower in all 13 views, by 0.09–0.17 ms. The ranges of p99 do not touch in seven:
  market 2–4, harbour street 4 and forest road 1–3. The gain is small and within the spread in the other six.

## Whole frame in the older scenes and the city, ms

| View | Control p99 | p50 | p95 | p99 | Worst | Over, % |
|---|---:|---:|---:|---:|---:|---:|
| Market 1 | 7.37 (7.31–7.45) | 6.32 | 6.91 | **7.44** (7.29–7.60) | 16.3 | 0.2 |
| Market 2 | 8.28 (8.21–8.38) | 7.12 | 7.76 | **8.16** (8.04–8.30) | 19.5 | 0.7 |
| Market 3, two runs | 11.37 (11.34–11.39) | 10.29 | 11.00 | 11.32 (11.32–11.33) | 13.1 | 99.8 |
| Market 4 | 9.60 (9.46–9.73) | 8.33 | 8.96 | 9.29 (9.20–9.40) | 10.2 | 49.4 |
| Forest 1 | 8.64 (8.57–8.70) | 7.60 | 8.13 | 8.80 (8.50–9.10) | 10.1 | 2.1 |
| Forest 2 | 7.78 (7.55–8.05) | 6.57 | 7.20 | **7.76** (7.51–8.25) | 10.1 | 0.5 |
| Forest 3 | 9.59 (9.53–9.66) | 8.50 | 9.06 | 9.50 (9.43–9.63) | 20.1 | 70.5 |
| Forest 4 | 9.70 (9.54–9.83) | 8.73 | 9.22 | 9.57 (9.50–9.69) | 11.6 | 93.3 |
| Harbour 1 | 8.28 (8.22–8.38) | 7.29 | 7.76 | **8.07** (8.02–8.12) | 18.2 | 0.3 |
| Harbour 2 | 7.71 (7.55–7.82) | 6.53 | 7.09 | **7.67** (7.42–8.11) | 9.4 | 0.4 |
| Harbour 3 | 7.61 (7.52–7.70) | 6.33 | 7.03 | **7.69** (7.60–7.85) | 17.4 | 0.5 |
| Harbour 4 | 7.47 (7.46–7.49) | 6.44 | 6.99 | **7.31** (7.29–7.36) | 9.9 | 0.2 |
| Fight 1 | 8.64 (8.44–8.90) | 7.20 | 8.14 | 8.76 (8.37–9.03) | 11.1 | 3.0 |
| Fight 2 | 7.88 (7.68–8.02) | 6.75 | 7.33 | **7.91** (7.57–8.38) | 9.8 | 0.5 |
| Fight 3 | 9.04 (8.89–9.18) | 7.43 | 8.17 | 8.57 (8.51–8.64) | 14.9 | 2.8 |
| Fight 4 | 9.01 (8.90–9.17) | 7.75 | 8.49 | 8.89 (8.67–9.12) | 12.9 | 10.3 |
| City 1, close-up | 13.99 (13.83–14.19) | 11.28 | 12.07 | 12.98 (12.28–14.10) | 16.0 | 99.9 |
| City 2, flight | 13.32 (12.94–13.56) | 11.32 | 12.13 | 12.63 (12.43–12.81) | 14.1 | 99.9 |
| City 3, overview | 13.16 (13.05–13.34) | 12.00 | 12.53 | 12.86 (12.73–12.97) | 14.4 | 99.8 |

Bold marks a mean within the goal. Fight 2 has one run of three above it.

- **One run of market 3 is left out of its row.** For 1.2 s all the work of the processor slowed down at once, from the
  logic to the recording of the passes, up to a frame of 136 ms, while the card kept its 10.7 ms. With that run the mean p99 is
  23.87 ms. The other two runs, the run without pass timers and three runs of the control do not have it. No job of the
  queue started in that minute. Interference from outside is likely, its source is not known.
- **The bench stops one frame every ten seconds** for 7–9 ms to write its heartbeat file. "Worst" leaves these frames out,
  the percentiles keep them. They move a p99 by up to 0.2 ms.
- **Against the control** the ranges of p99 do not touch in harbour 1 and 4, market 3 and 4, fight 3, city 2 and city 3. All
  seven are lower, by 0.05–0.7 ms. The rest is within the spread. Little was to be expected: four of the five scenes stand
  still, and the series removed stalls of a moving camera and work of settings that are off by default.
- Peak memory of the game 1.4–1.5 GiB, of the card 2.4–2.5 GiB. In the city 1.5–1.6 and 3.2–3.4 GiB. The two sides differ
  by less than 0.15 GiB.

## Processor, card and waits, ms

The checked revision, older scenes and city. Market 3 is without its disturbed run.
Processor is the frame without the wait for the card.

| View | Processor p50 | p99 | Card p50 | p99 | Processor waits for the card | Card waits for its second queue |
|---|---:|---:|---:|---:|---:|---:|
| Market 1 | 2.41 | 2.89 | 6.31 | 7.13 | 3.86 | 0.51 |
| Market 2 | 2.48 | 3.19 | 7.10 | 7.55 | 4.58 | 0.77 |
| Market 3 | 4.79 | 5.56 | 10.38 | 10.85 | 5.40 | 1.27 |
| Market 4 | 3.37 | 3.87 | 8.38 | 8.80 | 4.89 | 1.20 |
| Forest 1 | 2.49 | 2.88 | 7.55 | 8.66 | 5.06 | 0.94 |
| Forest 2 | 3.12 | 3.86 | 6.58 | 7.22 | 3.38 | 0.75 |
| Forest 3 | 3.63 | 4.31 | 8.49 | 8.86 | 4.77 | 1.14 |
| Forest 4 | 2.11 | 2.55 | 8.73 | 9.12 | 6.56 | 1.54 |
| Harbour 1 | 2.01 | 2.42 | 7.28 | 7.62 | 5.24 | 2.59 |
| Harbour 2 | 2.08 | 2.62 | 6.59 | 7.08 | 4.36 | 1.63 |
| Harbour 3 | 3.95 | 4.88 | 6.44 | 6.76 | 2.27 | 1.52 |
| Harbour 4 | 2.85 | 3.30 | 6.48 | 6.84 | 3.51 | 1.43 |
| Fight 1 | 3.91 | 4.97 | 7.19 | 7.95 | 3.19 | 0.56 |
| Fight 2 | 2.29 | 3.13 | 6.74 | 7.30 | 4.36 | 0.94 |
| Fight 3 | 2.34 | 3.22 | 7.42 | 7.92 | 5.01 | 0.93 |
| Fight 4 | 3.11 | 3.95 | 7.74 | 8.04 | 4.53 | 1.43 |
| City 1 | 3.86 | 4.61 | 11.24 | 12.85 | 7.38 | 1.39 |
| City 2 | 5.91 | 6.70 | 11.29 | 12.06 | 5.44 | 0.71 |
| City 3 | 4.76 | 5.27 | 11.99 | 12.25 | 7.16 | 0.09 |

The wait for the image of the window is 0.01 ms everywhere.

## What stands in the way

The view, its excess of p99 over the goal, and the passes to look at. Times are means of the passes in GPU ms. GI runs on the
second queue beside the others, so its time does not add to the frame directly. The wait of the card for it does.

| View | Excess, ms | Subsystem |
|---|---:|---|
| Harbour street 1–4 | 1.4–1.9 | **Point lights 1.2–1.6**, against 0.3 at the market by day. GI 2.3–2.4 and the wait for it 1.4–1.9, shadow maps 0.7–1.1 |
| Forest road 1, 2, game's camera | 0.3 | Wait for GI 1.3, shadow maps 0.8 |
| Forest road 3, 4, game's camera | 1.0, 1.9 | GI 2.5–2.6 and the wait for it 1.4–1.5, shadow maps 1.0–1.1. For view 4 also the gap above, without it 0.8 |
| Fight, game's camera | 1.0 | GI 2.6 and the wait for it 1.5, shadow maps 1.1 |
| Market 2, game's camera | 0.1 | GI 2.2 and the wait for it 0.8, shadow maps 1.4 |
| Market 3 | 3.0 | **Point lights 3.1**, against 0.2–0.4 in the other views of the market. Wait for GI 1.3 |
| Market 4 | 1.0 | GI 2.4 and the wait for it 1.2, shadow maps 1.3 |
| Forest 1 | 0.5 | Its slowest frames only: GI takes 0.7 ms longer in them |
| Forest 3 | 1.2 | GI 2.3 and the wait for it 1.1, shadow maps 1.3, reflections 0.7 |
| Forest 4 | 1.2 | GI 2.4 and the wait for it 1.5, shadow maps 0.9, reflections 0.8 |
| Fight 1 | 0.4 | Its slowest frames only: GI takes 0.8 ms longer in them. Shadow maps 1.4 |
| Fight 3 | 0.2 | Wait for GI 0.9, shadow maps 1.1 |
| Fight 4 | 0.6 | GI 2.4 and the wait for it 1.4, shadow maps 1.0 |
| City 1 | 4.7 | GI 2.3 and the wait for it 1.4, materials of the visibility buffer 1.2, shadow maps 1.0, culling 0.9 |
| City 2 | 4.3 | GI 2.7, shadow maps 2.0, `GBuffer` 1.5, culling 1.0 |
| City 3 | 4.5 | Shadow maps 2.4, GI 2.3, `GBuffer` 2.2, culling 1.0 |

- **A street with lamps at night is the clearest lead in the game itself.** Point lights and the wait for GI together take
  3.0–3.3 ms there. At their cost at the market by day they would take about 1.9 ms less, which is the size of the
  excess. That is arithmetic, not a measurement.
- **Market 3 of the older scene is an interior.** The orbit puts the camera inside the house behind the stall, where a wall
  lamp close by lights the whole picture. The 3.1 ms are what lamps cost when they cover the screen. Without them the
  view would cost about as much as its neighbours. How many lights reach a pixel there was not counted.
- **The wait for GI is 0.9–1.5 ms in seven of the eight older views** of the market, the forest and the fight that miss the
  goal, and 1.2–1.9 ms in all nine views outside the market through the game's camera. In fight 1 it is 0.6.
- **The city needs a third of its frame less.** No single pass does that.

## Does it look the same

Yes, as far as separate runs can tell. One clip a scene and side at 2560×1440 and 30 frames a second, the camera going round
the hero or flying over the city, and a still from each view. The clips do not start on the same frame of the game, so they are
compared by eye on evenly spaced frames, and by numbers that do not need equal frames.

| Scene | Mean luma of the clip, control / checked | Mean change from frame to frame | Stills: pixels more than 16 of 255 apart |
|---|---:|---:|---:|
| Market | 61.2 / 61.3 | 9.09 / 9.17 | 0.2–0.9 % |
| Harbour at night | 13.1 / 13.1 | 2.73 / 2.74 | 0.0–0.3 % |
| City | 70.3 / 70.2 | 6.85 / 6.93 | 1.3 and 5.7 % |
| Forest road | 37.8 / 37.5 | 8.67 / 8.86 | 13–42 % |
| Fight | 68.1 / 61.0 | 10.65 / 10.65 | 79–87 % |

- In the forest swaying leaves fill the picture, so two stills never match. In the fight the bandits push the hero
  by up to 5.6 m, and the camera follows him. There a pixel comparison says nothing, and the check is by eye only.
- Twelve frames spread over each clip and the stills show the same objects, shadows and light on both sides. The clips
  were also searched for frames unlike both of their neighbours. The largest, in the market, is the camera passing through a beam of the house, and both sides have such frames.
- No clips were made with the game's own camera. Lamps are compared only in the house of market 3, where the two stills
  differ in 0.9 % of the pixels, and not in the lit harbour street.
- The clips stay outside Git.

## Limits

- One card at a held clock. At its own clock the RTX 3080 is faster, and this check does not say by how much.
- The four scenes of the game run without the content pack of a player. The dense spruce forest is a scene of its own,
  [20–24 ms](../../render-features/2026-12-31-forest-cost/README.md), and not the road measured here.
- The camera stands still in all timed views except the flight over the city.
- In the older fight scene the hero is pushed about, and the camera stands up to 5.6 m from its usual place. The spread
  includes that.
- Metal, AMD, the joined campaign and the simulation of a million people are not part of it.
