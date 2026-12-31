# What a turn of the camera costs in light, clouds and the wait for async compute

[Investigation #2395](https://github.com/kaifaty/GothicAI/issues/2395). No change of the renderer.

**Reflected light (GI) is the source of the cost.** In an open field a turn there and back leaves the same view 0.90 ms
more expensive on the RTX 3080 (6.53 → 7.42 ms), and it stays so for the 4 s it was watched. The probes of the places
behind the camera keep each other alive and are updated every second frame. `Async-wait` grows with them and is their
shadow on the graphics queue. The clouds are not the source: without them the frame is 0.2–0.4 ms shorter, and the
growth stays.

## Protocol

- Engine 5516038750c512eb0b774035756200ac83f904da, `scripts/ryzen-run windows-build Gothic2Notr --benchmark`.
  Windows, Vulkan, RTX 3080 held at 1365 MHz, 2560×1440, default settings: ray tracing, `gi = 1`, volumetric clouds,
  TAA. No content pack.
- [`light-turn.bench`](../../../scripts/bench/light-turn.bench): Onar's field at noon and a room with a candle at 22:00.
  The eye never moves. In each place the camera stands 4 s (view 1), turns 180° in 2 s (2), stands 3 s (3), turns back
  (4), stands 4 s (5). Views 6 and 7 are the same turn there and back as a cut.
- One `quiet` reservation, normal cadence, no video, `JIVAT_GPU_PASSES=1`. Order: async, serial, no clouds, no GI, no
  GI, no clouds, serial, async. Serial is `JIVAT_ASYNC_COMPUTE=0`, the others `JIVAT_VOLUMETRIC_CLOUDS=0` and
  `JIVAT_GI=0` with async on. `python3 turn.py views.csv RUN_DIR...` makes [views.csv](views.csv).
- Numbers below are means of the two run medians, in ms. Two runs of one mode differ by 0.18 ms or less, except the turn
  in the room without async (8.90 and 8.28) and the turn in the field with async in the control (7.46 and 7.77), which
  are not used.

## Time of the frame on the graphics card

| Field | Async | Serial | No clouds | No GI | GI passes, serial | Probes live / integrated |
|---|---:|---:|---:|---:|---:|---:|
| 1. Before the turn | 6.53 | 6.65 | 6.15 | 5.52 | 0.83 | 24,085 / 18,932 |
| 2. Turning | 7.51 | 7.74 | 7.19 | 6.05 | 1.32 | 39,980 / 27,660 |
| 3. Turned round | 8.06 | 7.66 | 7.87 | 5.97 | 1.38 | 57,294 / 37,140 |
| 4. Turning back | 8.12 | 7.97 | 7.93 | 6.03 | 1.50 | 57,113 / 36,300 |
| 5. After the return | 7.42 | 7.07 | 7.14 | 5.55 | 1.31 | 57,134 / 35,448 |
| 7. After a cut back | 7.38 | 7.06 | 7.09 | 5.57 | 1.28 | 55,374 / 34,579 |

| Room | Async | Serial | No clouds | No GI | GI passes, serial | Probes live / integrated |
|---|---:|---:|---:|---:|---:|---:|
| 1. Before the turn | 9.73 | 9.54 | 9.70 | 8.23 | 0.97 | 35,038 / 19,134 |
| 3. Turned round | 7.13 | 6.91 | 7.11 | 5.62 | 0.96 | 36,578 / 19,318 |
| 5. After the return | 9.76 | 9.56 | 9.67 | 8.22 | 0.99 | 36,580 / 19,856 |

The slowest 5 % are in the field during the turn: P95 9.14 ms with async, 8.38 without, 6.38 without GI. The longest
frame of the series with async is the first one after the cut to a new view, 10.2–10.7 ms, with 2,600 probes traced in
it. Without GI that frame takes 6.6–6.8 ms.

## Where the growth comes from

- **Views 1 and 5 are the same picture.** Without GI both take 5.5 ms. So the scene, the shadows and the clouds are not
  more expensive after the turn, and neither is the card slower.
- **It is GI on either queue.** Without async the frame grows by 0.43 ms and the GI passes by 0.48 ms, almost all of it
  `GI-Lighting` (0.19 → 0.40) and `GI-Integrate` (0.30 → 0.55).
- **It follows the number of probes.** 1.87 times as many are integrated and `GI-Integrate` takes 1.83 times as long.
  A probe that no pixel takes is integrated once in two frames (`giOffPeriod`), so the counts give about 13,800 probes on
  the screen in both views and 10,300 → 43,400 off it. A room has few new places to see and does not grow.
- **It does not fade.** `giExpire` frees a probe unused for 5 s, but a sample of another probe that takes its light
  counts as use (`probe_aux.comp`, `pruneProbe`). The probes behind the camera light each other and none of them ages.
  No probe was freed in the median frame of any view. They go only when the places run out (`balanceHits`).

## Where the waiting affects the frame

SSAO and GI run on the compute queue beside the shadow maps, the fog and the clouds. The graphics queue then waits for
them before the sunlight. The clouds are the last pass before the join, so the wait used to look like theirs.

| | Async work | Graphics alongside | `Async-wait` | Frame, async − serial |
|---|---:|---:|---:|---:|
| Field, before the turn | 2.26 | 1.84 | 0.46 | −0.11 |
| Field, turned round | 3.16 | 1.60 | 1.63 | +0.40 |
| Field, after the return | 3.15 | 1.57 | 1.63 | +0.35 |
| Room, before the turn | 2.09 | 1.07 | 1.08 | +0.20 |
| Room, after the return | 2.11 | 1.18 | 0.99 | +0.20 |

- The wait delays the whole frame, since nothing else is left for the graphics queue. It is not a loss of the same size:
  with async off the same work moves into the frame.
- Both queues share one card. Beside the graphics work the GI passes take 2.56 ms instead of 1.38 and SSAO 0.6 instead
  of 0.3. The second queue pays only while its work fits beside the graphics work, which is so in
  the first view of the field alone.
- Without clouds the wait grows by 0.1–0.3 ms, because the graphics queue comes to the join earlier. The passes of
  the clouds take 0.2–0.3 ms in the field, and the frame without them is 0.2–0.4 ms shorter.

**Control without the timestamps of the passes.** A second `quiet` series, async, serial, serial, async, with
`JIVAT_GPU_PASSES=0` ([views-unmarked.csv](views-unmarked.csv)). Async − serial: field −0.14 before the turn, +0.38
turned round, +0.29 after the return; room +0.18, +0.25 and +0.17. P95 of the turn in the field is 9.23 with async and
8.31 without. So the loss is not made by the measurement, whose own cost is under 0.1 ms.

## Quality

A separate run without timing: stills of the same path at 30 steps per second, the return as a cut, eight frames of the
standing camera as the reference, luminance of the picture in 20-pixel cells of a 640×360 frame. Async on twice, off
once, GI off once, each with the eye's adaptation off (`JIVAT_EYE=0`), and three runs with it.

![Before the turn, the first and the sixth frame after the return; below, the cloud before, in the first and the second frame](return.jpg)

- **Async does not change the picture.** The median differences below agree between the runs with and without it to 0.1
  points in the field and 0.4 in the room, as do the two runs with it.
- **First frame after the return, field.** With the eye's adaptation on, the picture is 72 % brighter, 14 % in the fifth
  frame and under 1 % from the sixth, about 0.2 s. That is the eye used to the other view, not lost light: with the
  adaptation off the median cell differs by 0.6 %, in the shadows by 1.0 %, from the first frame on. The same remains
  without GI, so it is the sun and the wind that moved on.
- **Room.** The candle flickers by up to 17 %, the same in every run. Divided by the frame without GI, the cells where GI
  adds at least 15 % are 2.5 % too bright in the first frame (5 % in the worst cells), 1.2 % in the eighth and 1 % after
  0.5 s. The standing camera gives 0.8 %.
- **Clouds.** The history starts anew after a cut. The first frame shows a fine grain at the edge of the cloud, the
  second does not. After that the steps between frames are those of the standing camera (0.1–0.3 of 255).

## Next step

**Update the probes behind the camera less.** The place is `giOffPeriod` and the use stamp in `probe_lighting.comp`: a
probe that no pixel has taken for some time can be lit and integrated less often than every second frame, or stop
keeping its neighbours alive. The most to gain in this field is the 0.48 ms of GI that the turn adds, and up to 0.9 ms
of the frame with async. The check is this scene plus the first frame after the return and the response to a change of
light, since these probes are what makes the return clean.

**Choose async by the work.** On this card it is slower in every standing view but the first. It should be decided after the
probes, which change how long the second queue works.

**Leave the clouds as they are.** Their isolated cost is under 0.4 ms and does not depend on the turn.

## Limitations

One card at a fixed clock, one build, two places. The smooth turn was timed and not filmed: only the cut was compared as
pictures. AMD, Metal and content packs were not measured.
