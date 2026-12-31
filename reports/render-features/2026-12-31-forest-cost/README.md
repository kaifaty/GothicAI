# What limits the frame rate in a dense spruce forest

[Investigation #2389](https://github.com/kaifaty/GothicAI/issues/2389). No change of the renderer.

**The sun's shadows of the crowns cost the most.** Making them takes 7.4 of 24.3 ms while the hero runs through the
forest and 4.5 of 21.3 ms standing in it, against 1.4 and 1.1 ms without spruces. Drawing the crowns comes second,
4.4 and 4.1 ms. Inside the forest about half of the shadow time goes to the pages redrawn because the crowns sway.
The number of trees matters little: 1,024 spruces instead of 256 add 0.6–1.2 ms to any view.

## Protocol

- Engine ba47b1dd51c71f80cede5b80b5867343c8c4f5fa, `scripts/ryzen-run windows-build Gothic2Notr --benchmark`. Windows,
  Vulkan, RTX 3080 held at 1365 MHz, 2560×1440, default settings, ray tracing and `gi = 1` on, noon.
- [`perf-forest.bench`](../../../scripts/bench/perf-forest.bench) is the forest road of the game, without a content pack.
  [`perf-trees.bench`](../../../scripts/bench/perf-trees.bench) is the stand: four standing views and a run of the hero.
- One set of models: the spruce A (`OWN_TREE_FIR_A`) as clusters with voxels for the far levels and an impostor under
  126 px, on the 1,024 places of `fir_set.py forest`. The set of 256 is the nested block of the same places, the set of
  0 has the same models and no trees. The models are not in Git.
- Two `quiet` reservations, normal cadence, `JIVAT_GPU_PASSES=1`, no video, each order mirrored:
  road, 0, 256, 1,024, light, no GI | then the four sides of the shadow comparison. 20 runs, all ended by themselves.
- `python3 forest.py views.csv RUN_DIR...` makes [views.csv](views.csv). Percentiles are of the whole frame, stages are
  means over the frames of a view. The tables below average the two runs of a set.

**Spread.** Two runs of one set differ by 0.4 ms or less in the median. The 1,024 spruces were measured six times:
20.9–21.3 ms in view 1, 15.8–16.2 in view 2, 15.4–15.6 in view 3, 9.9–10.1 in view 4, 24.2–24.4 in view 5.

## Time of the frame, ms

| View | p50 | p95 | p99 | Occlusion | Crowns | Materials | Shadows | GI |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Road 1 | 7.60 | 8.13 | 8.57 | 0.39 | 0.11 | 0.09 | 1.05 | 1.65 |
| Road 2 | 6.65 | 7.31 | 7.94 | 0.43 | 0.11 | 0.09 | 0.73 | 1.38 |
| Road 3 | 8.57 | 9.10 | 9.45 | 0.50 | 0.12 | 0.09 | 1.18 | 2.25 |
| Road 4 | 8.78 | 9.23 | 9.58 | 0.39 | 0.12 | 0.09 | 0.89 | 2.33 |
| 1. Inside, 0 spruces | 9.68 | 10.12 | 10.36 | 0.92 | 0.14 | 0.09 | 1.07 | 1.73 |
| 1. Inside, 256 | 20.36 | 21.22 | 22.70 | 2.23 | 3.99 | 1.93 | 4.26 | 4.81 |
| 1. Inside, 1,024 | 21.29 | 22.53 | 23.55 | 2.75 | 4.06 | 1.96 | 4.53 | 5.00 |
| 2. From 30 m, 0 | 10.93 | 11.35 | 11.63 | 0.59 | 0.15 | 0.09 | 0.89 | 1.73 |
| 2. From 30 m, 256 | 14.89 | 15.49 | 15.83 | 1.84 | 1.41 | 0.40 | 2.87 | 2.96 |
| 2. From 30 m, 1,024 | 16.06 | 17.06 | 18.34 | 2.22 | 1.41 | 0.41 | 3.51 | 3.15 |
| 3. From 100 m, 0 | 12.18 | 12.66 | 12.90 | 0.81 | 0.15 | 0.09 | 1.06 | 2.42 |
| 3. From 100 m, 256 | 14.88 | 15.44 | 15.73 | 1.92 | 0.98 | 0.30 | 2.42 | 3.19 |
| 3. From 100 m, 1,024 | 15.61 | 16.38 | 17.39 | 2.30 | 1.05 | 0.31 | 2.57 | 3.33 |
| 4. From 300 m, 0 | 9.03 | 9.47 | 9.80 | 0.57 | 0.20 | 0.09 | 1.51 | 1.41 |
| 4. From 300 m, 256 | 9.41 | 9.96 | 10.23 | 0.70 | 0.23 | 0.09 | 1.71 | 1.60 |
| 4. From 300 m, 1,024 | 10.05 | 10.60 | 11.49 | 1.05 | 0.23 | 0.09 | 1.85 | 1.46 |
| 5. Run through, 0 | 13.04 | 13.67 | 14.05 | 0.79 | 0.12 | 0.09 | 1.40 | 3.25 |
| 5. Run through, 256 | 23.35 | 27.75 | 29.93 | 1.89 | 4.33 | 1.85 | 7.09 | 7.36 |
| 5. Run through, 1,024 | 24.33 | 28.77 | 30.79 | 2.35 | 4.38 | 1.85 | 7.36 | 7.60 |

Occlusion is the culling and the depth pyramids with their history. Crowns are the raster passes of the visibility buffer,
materials its resolve. Shadows are the passes that make the shadow pages. Reading them on the screen is another
0.4–0.9 ms, `shadow_lookup` of the table in Git.

**GI looks dearer than it is.** Its passes run on the second queue beside the others and slow down when they share the
card. Without GI (`JIVAT_GI=0`) the frame is 1.7 ms shorter inside, 1.9 on the run and 0.8–1.7 in the other views,
less than the shadows of the spruces add in the first two.

## What the shadows are redrawn for

1,024 spruces, one switch at a time. The change of the frame's median, ms:

| | Sun does not redraw pages | Swaying crowns redrawn twice as often | Coarser crowns in the far pages |
|---|---:|---:|---:|
| Switch | `JIVAT_VSM_CACHE_SUN_DEG=15` | `JIVAT_VSM_WIND_TURNS=8` | `JIVAT_VSM_CROWN_TEXELS=8` |
| 1. Inside | +0.14 | **+2.25** | +0.12 |
| 2. From 30 m | +0.08 | +0.27 | +0.17 |
| 3. From 100 m | 0.00 | +0.04 | +0.09 |
| 4. From 300 m | −0.07 | 0.00 | +0.04 |
| 5. Run through | −0.12 | **+1.66** | −0.06 |

- **The sway is the cause inside the forest.** A page under a swaying crown is redrawn in its turn, once in 16 frames on
  the two finest levels. Once in 8 frames adds 2.17 ms of shadow passes inside and 1.77 ms on the run. That is one more
  portion of the same work, so the present portion costs about as much: some 2.2 of the 4.5 ms inside and 1.8 of the
  7.4 ms on the run, 10 % and 7 % of the frame. This is an estimate from the slope, the sway itself was not stopped.
- **The rest of the run is not the sway.** About 5.6 ms remain. They were not split here. The camera moves over the finest
  pages and asks for new ones, which is the case #2392 has to measure.
- **The sun and the coarser crowns are within the spread.** The sun shows only at 300 m, where p99 falls from 11.2 to
  10.6 ms. There is nothing to gain from either in the median.

**Next step, for [#2392](https://github.com/kaifaty/GothicAI/issues/2392).** Redraw the pages under a swaying crown half
as often: once in 32 frames instead of 16 on the two finest levels, the next ones in proportion. By the same slope it is
worth about 1.1 ms inside and 0.9 ms on the run. `JIVAT_VSM_WIND_TURNS` is capped at 16 now, so it needs a change of the
code, and the shadow would be twice as far behind the needles: judge it on a clip. Then split the 5.6 ms of the run into
new pages and repeated ones.

## A turn of the camera and back

[`forest-turn.bench`](../../../scripts/bench/forest-turn.bench) turns the camera away for three seconds and back, inside the
forest and on the hill whose top hides a part of it. The control leaves the camera in place. Equal shots are taken at
equal moments, two runs of each.

![Left: the camera stayed. Right: it turned away and came back. Before the turn, two frames after the return inside the forest, the same from the hill, enlarged](return.jpg)

| Pixels off by more than 16 of 255 | Turned against stayed, two pairs | Stayed, two runs |
|---|---:|---:|
| Inside, second still after the return | 16.9 %, 7.4 % | 13.3 % |
| Inside, sixth still | 7.9 %, 1.5 % | 6.3 % |
| Inside, 0.5 s later | 8.2 %, 0.0 % | 8.2 % |
| Hill, first still | 13.4 %, 8.1 % | 11.4 % |
| Hill, second still | 8.5 %, 9.4 % | 5.6 % |
| Hill, sixth still | 2.3 %, 0.4 % | 2.4 % |

- The outline of the crowns, the gaps, the needles and the edge of the hill are in place in the second still. No tree is
  missing behind the hill. The difference that remains is the phase of the sway and the spots of shadow on the leaves,
  and two runs without any turn differ as much.
- Only the second still from the hill is above its control. Most of it is the swaying meadow in front (17–19 % against
  13 %), the forest behind has 5 % against 3 %. No whole tree or patch stands out, and the sixth still is level again.
- The first still inside is brighter after the return (56.9 against 50.6 of 255 on average) and is level by the third. A
  turn between places of unlike light does the same in [#2395](../2026-12-31-light-turn/README.md), where it is the
  adaptation of the eye. It was not switched off here.

## Limits

- The profile itself costs time. `Visibility-stats` runs only with the profile on and takes 0.42 ms with 1,024 spruces,
  0.02 ms without. It is counted in occlusion, so the forest is about 0.4 ms cheaper in the game.
- The passes of the visibility buffer draw other meshes too. The rows with 0 spruces show their share: 0.1–0.2 ms.
- `JIVAT_FOLIAGE=light` does not stop these spruces: `tree_pose.comp` gives them the full wind whatever the material says.
  The two runs meant as a windless control (`ft-light`) are repeats of the set of 1,024.
- One card, one kind of spruce, noon. AMD and Metal, low sun and rain were not measured. The turn was compared on stills,
  a smooth turn was not filmed.
