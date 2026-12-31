# Frame peaks at the chunk borders of Khorinis

2026-12-30, issue #2387. Baseline: `main` at `74b7f5f4d`, with the fix of #2475 and pipelined command recording (the default).

On the route market – harbour – forest, preparing and recording a frame usually takes 1.8 ms. Around the places where
a chunk of the world is published it took 10–17 ms. The issue described two such peaks, near 125 and 450 m.

**Answer.** The peak near 125 m is gone on `main`. The one near 450 m is one of a series: it repeats at every busy
chunk border (216, 238, 267, 369, 465–476, 606 and 613 m). Four causes were found and fixed. The slowest frame of
preparation and recording fell from 11.6–16.8 ms to 6.9–8.5 ms.

## Results

`streaming-flythrough`, `NEWWORLD.ZEN`, seed 73030, noon, 2560×1440, original game content. RTX 3080 with the clock
capped by its owner, `quiet` queue. Two jobs, with runs of `main` and the fix mixed in each. Every value is one run.

| | `main`, 3 runs | Fix, 2 runs |
|---|---|---|
| **5 m/s:** frame p50, ms | 8.83 / 8.88 / 8.82 | 8.68 / 8.74 |
| frame p99, ms | 14.79 / 14.16 / 13.92 | 13.91 / 13.72 |
| frames over 8.33 ms | 10,483 / 10,883 / 10,623 of ~14,100 | 9,752 / 10,069 of ~14,300 |
| preparation + recording, slowest, ms | 11.6 / 12.0 / 11.9 | 8.5 / 7.4 |
| **20 m/s:** frame p50, ms | 9.18 / 9.30 / 9.26 | 9.03 / 9.19 |
| frame p99, ms | 14.82 / 14.74 / 14.67 | 14.32 / 14.20 |
| frames over 8.33 ms | 2,947 / 2,994 / 2,933 of ~3,380 | 2,792 / 2,896 of ~3,440 |
| preparation + recording, p99, ms | 4.58 / 4.36 / 4.42 | 3.59 / 3.46 |
| preparation + recording, slowest, ms | 11.9 / 13.8 / 16.8 | 7.5 / 6.9 |

The median and p99 of the whole frame are mostly the GPU's, so they move little. Two runs of an intermediate version
without the fourth fix gave the same medians and p99. In one of them a frame at 612 m still took 13.9 ms.

Single stalls of 40–1,050 ms happen on both sides, in different places and stages each time (the bench log, NPC
animation, physics). They are not tied to a published chunk and are not part of this work.

### The peaks

The third run of `main` and the first run of the fix, at 20 m/s. Each cell shows the frame number, then the previous,
the slowest and the next frame.

| Place | `main`: preparation + recording, ms | whole frame, ms | Fix: preparation + recording, ms | whole frame, ms |
|---|---|---|---|---|
| 20 m | 99: 2.0 / 5.2 / 2.8 | 9.0 / 11.7 / 7.5 | 112: 4.5 / 5.1 / 2.3 | 9.9 / 9.7 / 10.2 |
| 179 m | 886: 1.5 / 4.4 / 2.2 | 9.1 / 11.5 / 6.3 | 915: 1.9 / 4.8 / 4.7 | 8.1 / 9.0 / 8.4 |
| 239 m | 1227: 1.6 / 8.4 / 5.3 | 8.8 / 14.7 / 6.7 | 1253: 1.7 / 5.2 / 3.1 | 8.9 / 12.8 / 7.6 |
| 270 m | 1381: 9.1 / 12.5 / 4.4 | 17.5 / 17.0 / 6.8 | 1411: 4.0 / 5.1 / 2.7 | 11.4 / 12.6 / 7.3 |
| 370 m | 1936: 2.0 / 7.0 / 4.8 | 10.0 / 11.9 / 8.1 | 1980: 2.1 / 5.0 / 3.4 | 9.7 / 11.4 / 8.3 |
| 430 m | 2255: 1.9 / 6.5 / 4.4 | 8.7 / 11.2 / 7.4 | 2312: 1.9 / 4.1 / 3.4 | 8.9 / 10.9 / 8.1 |
| 476 m | 2504: 8.1 / 10.1 / 9.8 | 13.4 / 9.7 / 13.3 | 2568: 1.8 / 7.5 / 3.6 | 7.9 / 14.2 / 5.7 |
| 557 m | 2971: 2.1 / 5.4 / 3.4 | 10.6 / 10.7 / 8.8 | 3051: 5.5 / 6.2 / 2.5 | 9.6 / 10.6 / 8.7 |
| 607 m | 3234: 9.2 / 16.8 / 10.6 | 13.7 / 18.3 / 14.4 | 3309: 1.9 / 7.4 / 5.8 | 8.2 / 14.9 / 9.9 |
| 613 m | 3266: 6.5 / 12.3 / 11.8 | 17.4 / 15.2 / 15.3 | 3342: 1.9 / 5.5 / 4.2 | 9.8 / 12.6 / 10.3 |

At 5 m/s the peaks are in the same places, plus 83–98 m (8.7 → 4.7 ms) and 216 m (11.4 → 5.9 ms).

## Causes

Temporary timers (not in the repository) covered driver calls, submissions, waits, buffer uploads and descriptor sets.

1. **The pool of 32 fences ran out.** Every upload is a submission of its own. A published chunk makes 31–37 of them in
   10 ms, and the next one waited 2–6.6 ms for the GPU in `VDevice::submit`. `vkQueueSubmit` itself takes under 0.1 ms.
   The wait showed up in whichever call came next, mostly `DrawBuckets::commit`. The pool now has 256 fences, created on demand.
2. **Waiting for a fence held the submission lock.** The main thread waits for the GPU almost every frame, and the
   recording thread could not submit meanwhile: 2.6 ms in the median, up to 11 ms. `VDevice::waitFence` now waits outside the lock.
3. **Whole tables were created again.** The bucket records, tree bounds, water parameters and the landscape seam grid
   got new buffers with every publication, which dropped the cached descriptor sets of all passes that read them. The
   next frames rebuilt 21–30 sets in 1.6–4 ms. The seam grid was also packed on the main thread. These tables now live in
   [`GpuTable`](../../../Jivat/common/graphics/gputable.h), which patches changed blocks in place, and the grid is packed on a worker.
4. **The bindless texture arrays changed size.** Their length was rounded to 1,024, and the route moved it between 5,120
   and 6,144 six times. Each change created the arrays again and dropped 17–25 sets, 1.6–2.9 ms. The arrays now double
   and never shrink. On the route they were not created again in either run.

`gi.halfFolCrown` was not allocated on this route in any run, so #2475 has nothing to do with these peaks.

## What remains

- **Lists of materials**, about 1.5 ms per publication: all buckets are walked and the texture list is rebuilt. Fixed by #2959,
  [below](#only-the-changed-buckets-2959).
- **Water at 20, 178 and 556 m**, 2–3 ms once: the solver creates its images when the hero comes close. Water is outside #2387.
- **Landscape publication**, up to 2.7 ms: it has a budget of its own.

## Only the changed buckets (#2959)

2026-12-31. A publication adds or frees up to 233 of about 4,500 buckets, but all of them were packed again and the whole
texture list was compared with every descriptor array. Now `DrawBuckets::updateRecords` packs the changed buckets and
[`BucketTextures`](../../../Jivat/common/graphics/buckettextures.h) lists the slots that changed for each frame in flight.

The same route, stand and conditions, one `quiet` job: a run of the build above, with a run of the change before and
after it. "Preparation" is the frame's `pipe_prepare`, in the frames that publish buckets.

| | Before, 1 run | After, 2 runs |
|---|---|---|
| **5 m/s:** preparation p50, ms | 0.62 | 0.64 / 0.64 |
| preparation p99, ms | 3.79 | 2.80 / 2.76 |
| descriptor arrays, slowest frame, ms | 1.34 | 0.44 / 0.43 |
| descriptor arrays, whole route, ms | 42.0 | 24.1 / 23.8 |
| **20 m/s:** preparation p50, ms | 2.26 | 1.03 / 1.07 |
| preparation, slowest, ms | 3.96 | 2.89 / 2.77 |
| descriptor arrays, slowest frame, ms | 1.09 | 0.43 / 0.52 |
| descriptor arrays, whole route, ms | 26.3 | 8.1 / 8.3 |

The two runs of the same earlier build in the table at the top agree with the "before" column: 3.75 and 3.71 ms, 4.27 and 3.86 ms.
Whole comparisons of an array (`bindless_rebuild`) went from 70 on the route to none. What is left in the preparation of these
frames is mostly landscape publication and, in three places, the start of the water solver.

The frame as a whole hardly changes, since the GPU sets its time: p99 is 13.9 ms before and 14.0 / 14.0 ms after at 5 m/s, 14.3
and 14.5 / 14.1 ms at 20 m/s. Stalls of 30–430 ms happened in the runs of the change, and one of 118 ms in the first frame
of the other build's flight. None of them is in a frame that publishes buckets. They are in NPC animation, in the bench or
outside every timed stage, like the single stalls described above.

The picture: the nine views described below were captured with both builds. Eight differ about as much as two captures of `main`
(0.00–0.39 of 255 on average). The view after the flight back to the harbour differed by 7.8: the same roof with every edge
shifted. The hero is still settling there when the picture is taken. The four flight views were captured again, twice with
each build, with the hero's position logged. The positions were equal, that view differed by 0.02–0.06 both between the
builds and between runs of one build, and so did a view taken half a second after the hero was put down there. The shift did not
come back, so its exact cause in the first pair is not known.

Checks: `gothic-bucket-textures-contract` compares the slots, the users of every texture and three lagging banks with a full
rebuild over 24 random sequences of 400 steps, without a GPU, and runs in CI. `gothic-material-texture-test --d5-buckets`
compares the kept records with rebuilt ones and draws from each bank. `--texture-residency`, `--vsm`, `--crown-light` and
`--projected-height` pass as well (RTX 3090, Vulkan). DirectX 12 and Metal still make the arrays anew and were not run.

## The picture

`main` was captured twice and the fix once with the same camera: the four waited views of `streaming-shots`, its view of
the market right after a teleport, and four views right after flights at 20 m/s, taken without waiting for streaming.
The fix differs from `main` about as much as the two captures of `main` differ from each other. The largest difference is
in the swaying forest: 0.72 of 255 on average between two captures of `main`, 0.11 and 0.76 between them and the fix.
The flight views end close to roofs and walls, so distant detail is judged by the waited views.

## Checks

- `gothic-material-texture-test --d5-buckets`: the table on the GPU equals the CPU after each of 48 random edits, the buffer
  stays while the data fits. `--vsm`, `--crown-light` and `--projected-height` pass as well (RTX 3090, Vulkan).
- `--grass-hint` and `--two-sided` crash in the test itself: they leave a texture binding of their shader empty. The fix does
  not touch these shaders. The tests were not run on a clean `main`.

## Limits

- Measured on Vulkan and one GPU. On DirectX 12 the pool still has 32 fences. Metal already waits outside its lock.
  Neither was run.
- Physics streaming was at its default, ray tracing too. Our own content was not installed.

## Reproduce

Build `Gothic2Notr` with the frame profile and run
[`streaming-flythrough.bench`](../../../scripts/bench/streaming-flythrough.bench) at 2560×1440 in one `quiet` job for both builds.
Preparation and recording are `pipe_prepare_ns` + `encode_record_ns` in `frameprofile.csv`.
