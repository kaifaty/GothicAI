# Dynamic render scale, step 1

2026-12-22. Status: implemented on Vulkan, **off by default**. The first run on an RTX 3080 found two faults: the timer counted the wait for the screen (fixed below and measured again), and a change of the scale stalled two frames ([fixed](#the-stall-of-a-change)). All GPU times before the restart at 19:43 were taken [at 1365 MHz](#the-clock-of-the-gpu). Not accepted by view.

## Goal

Keep the GPU time under a target by drawing the scene smaller only where the view is heavy. Our TAAU makes the frame of the screen's size. A light view must stay sharp and a change of the scale must not cost a visible stall or restart the picture.

## Reference

Measured on an RTX 3080 at 2560×1440 with 1 024 spruces ([V4 branch](https://github.com/kaifaty/GothicAI/blob/c2b5822cb/reports/engine/2026-12-12-nanite-voxels-v4/README.md), card foliage, GPU P50 in ms).

| View | 1.0 | 0.75 | 0.5 | Constant share at 1.0 | 0.75 predicted from the ends |
|---|---:|---:|---:|---:|---:|
| Run through the forest | 22.86 | 17.18 | 12.90 | 0.42 | 17.1 |
| Inside | 24.55 | 17.97 | 12.72 | 0.36 | 17.7 |
| 300 m | 10.13 | 8.25 | 5.33 | 0.37 | 7.3 |

The time is close to `a + b·scale²`, so the controller predicts the level instead of trying the neighbours. The 300 m view is off by about 1 ms. The native frame there has no TAAU, which costs 0.2–0.3 ms more than TAA at these scales. The rest is not explained.

## What stood in the way

`Renderer::resetViewport` waited for the GPU and rebuilt everything, including the shadow atlas with its static cache and the TAA history. Changing `OPENGOTHIC_RENDER_SCALE` at run time would have stalled the frame and restarted both.

## What is built

- [`dynamicscale.h`](../../../OpenGothic/common/graphics/dynamicscale.h) is the controller, without a device or a clock. Levels are 1/2, 7/12, 2/3, 3/4 and 5/6 of the frame, starting at 2/3, the share accepted by view on 2026-11-15.
  - **Down.** The median of 12 frames is over the target by 3 %, or of 5 frames by 25 %. It jumps straight to the level predicted to fit.
  - **Up.** One level at a time, after 2 s in which the next level is predicted to fit. If the scale drops within 8 s of going up, the next wait doubles, up to 32 s.
  - **No relief.** If the first settled window still exceeds the threshold and the improvement is negligible, restore the sharper level. Wait 15 s before retrying a decrease, doubling to 120 s. A sustained lighter view can still increase the scale and clear the delay.
  - A cut keeps the current level but discards the old view's samples and retry delays before testing for a new GPU timestamp. Ignore the first six samples after either a cut or a level change.
- [`renderer_scale.cpp`](../../../OpenGothic/common/graphics/renderer_scale.cpp) allocates the targets of the internal size. A change of the scale alone replaces only them. Old targets go to the recycle bin of the frame slot, without `waitIdle`. The TAAU history, VSM atlas and cache, and UI depth are kept.
- For one frame after a change TAAU has no previous input depth or colour box, so the disocclusion test is skipped for that frame. SSAO, clouds, reflections and tree Hi-Z history start over.
- `Encoder<CommandBuffer>::measureGpuTime` and `Device::lastGpuTime` in Tempest add up to four timestamps per frame, also in ordinary builds. The result is read when the command buffer is recorded again, without waiting. The wait for the screen's image is taken out ([below](#first-run-on-an-rtx-3080)).

## Limitations

- Vulkan only. Metal and DirectX 12 have no timer behind `lastGpuTime`, so with the switch on the scale stays at 2/3.
- Old and new targets coexist for up to two frames, and the pages for both stay. On the market at 1440p the process holds 160 MB more at a constant 2/3 and about 670 MB more once every level was used (4.5 GB in all).
- The 7.5 ms default assumes 120 FPS with a margin. For 60 FPS set `dynamicScaleMs` to about 14.
- A scene too heavy at one half stays over the target.

## Verification

`gothic-taa-test` (`dynamicScaleMath`) simulates light, heavy and swinging loads, spikes, a scene that never fits and a time pinned to a 60 Hz screen. Removing the no-relief rule or the growing wait makes it fail.

The standalone island ran on a software Vulkan driver (llvmpipe, 480×270, `OPENGOTHIC_MS=0`) with the validation layer. This checks the change itself, not the speed.

- The timer returned times and the scale changed both ways. There the time hardly depends on the pixels, so the no-relief rule restored 2/3 as intended.
- In motion the scale was forced to alternate between 2/3 and 1/2 every 10 frames, in a temporary build. The difference from a run fixed at the same scale, as mean absolute error out of 255 over five changes:

| Frames after the change | History kept | Full `resetViewport` |
|---|---:|---:|
| 0 | 0.54–0.69 | 0.90–1.18 |
| 1 | 0.40–0.52 | 0.79–0.99 |
| 5 | 0.16–0.20 | 0.21–0.27 |
| 9 | 0.07–0.09 | 0.08–0.11 |

![The frame before a change from 2/3 to 1/2 and the two after it: fixed 2/3, history kept, full reset](change.jpg)

- The validation layer reports four images in an undefined layout after each change, five with a full reset. Not traced to the passes yet. No other message appeared.

With the switch off, 25 frames in motion are bit-identical to the renderer before this change, both at the full resolution and with TAAU at 2/3.

Not checked: mesh shaders (the software driver's compiler fails on them, also at a fixed scale), async compute, ray tracing and GI, Metal and DirectX 12 builds, the game itself.

## First run on an RTX 3080

Windows, 2560×1440 on a 120 Hz screen, `perf-market-walk`, one warm-up and A/B/B/A of eight-second views: fixed 2/3 against the dynamic scale with a target of 7.5 ms.

| | Fixed 2/3 | Dynamic |
|---|---:|---:|
| FPS | 117.97 | 118.38 |
| GPU time reported, P50 | 8.24 ms | 8.24 ms |
| Longest frame | 15.80 ms | 24.16 ms |
| Frames over 16.67 ms | 0 | 13 |

**The timer counted the screen.** In two of the four views the GPU time stood at 8.31 ms, one period of 120 Hz, at every scale. The excess was in `Clouds-resolve`, the last pass before asynchronous compute joins: 3.9 ms there, 1.6 ms in the lighter case. All passes but that one took 4.4–4.7 ms at 2/3. `VDevice::submit` made the whole rest of the frame wait for the swapchain's image, although only tonemapping and the UI draw into it. The controller took the wait for load and changed the scale nine times in a run.

Now only the command buffers from the first pass into the swapchain wait for its image. Timestamps on both sides of that point measure the wait, and `lastGpuTime` leaves it out. The pass profile shows it as `Swapchain-wait`. The total `gpu_ns` of the profile still contains it, as in all earlier reports. A side effect to measure: the GPU does the rest of the frame earlier instead of standing still.

**A change of the scale stalls twice.** The frame of the change took 2.0–2.9 times its neighbours: 10–17 ms of encoding, against 1.5–1.8 ms, while the new targets are allocated. Two frames later freeing the old ones takes 6–15 ms more. That breaks the limit of 1.5 set below. Fixed in [the next section](#the-stall-of-a-change).

## The stall of a change

**Cause.** The driver asks for a memory of its own for most render targets, and Tempest's allocator kept only one freed page. A change made about 45 images with 26 new memory blocks, and two frames later gave the old ones back. On Windows both take milliseconds.

**Fix.** While the dynamic scale is on, `Device::keepImageMemory` places render targets, storage images and transient heaps in shared 128 MB pages that stay when they become empty. The images are still made anew, only their memory is reused. A set of targets per level is not needed: in any order of changes the pages hold two sets of the largest level and at most a page more (`keptImagePages` in `gothic-taa-test`). `OPENGOTHIC_DYNAMIC_SCALE_KEEP_MEMORY=0` restores the old way.

RTX 3080, 2560×1440, `perf-market-walk`, TAAU, the scale forced through all five levels every 120 frames in a temporary build. Medians over 28 to 30 changes per run, in ms:

| | Before | Pages kept (three runs) |
|---|---:|---:|
| Frame before the change | 8.4 | 8.7 / 8.6 / 8.3 |
| Frame of the change | 24.9 | 10.7 / 10.6 / 10.8 |
| Two frames later | 22.9 | 8.5 / 8.4 / 9.1 |
| Images and their memory made | 13.6 | 0.5 / 0.5 / 0.5 |
| Images and their memory freed | 8.7 | 0.3 / 0.3 / 0.3 |
| Changes with a frame over 1.5 times its neighbours | 28 of 28 | 1 of 30 / 1 of 30 / 2 of 31 |

- One exception is the same change in all three runs, 1/2 to 3/4 in the first view: 12.0–12.4 ms against 8, and a wait for the GPU two frames later (20–23 ms). It is the change at which the pages grow for the last time. The other one, in the third run, is an NPC tick four frames after a change.
- The first few changes still ask the driver for a page or two, up to 4.7 ms.
- At a constant 2/3 the GPU time is the same within 0.1 ms.
- Reused memory holds an old picture instead of zeros, so a pass that reads a target before writing it would show it. 48 frames around changes, on the stepped clock in the market and the forest, differ from the old way no more than two runs of the old way from each other (mean 0.01 of 255).
- Single frames near 100 ms, waiting for the GPU with its usual load, appeared 8 to 110 frames after a change in the first series, with the old way too, and not in the 61 changes of the repeat. Cause unknown.

With DLSS, forced changes: 10.5 ms at the change against 8.9 before it, 8.5 two frames later, 1 of 30 over 1.5 (13.0 ms against 8.1, more encoding, no new memory in it).

Open: a change made by the controller itself. In both runs with it the scale went from 2/3 to 5/6 while the world was still loading and stayed there for the whole walk, so none fell into a measured view.

## The clock of the GPU

Every recorded run up to 19:23 on 2026-12-22 ran the RTX 3080 at 1335–1365 MHz whatever the load and the temperature. After Windows was restarted at 19:43 the same card ran at 1905–1950 MHz. The user caps the clock on purpose, so that the card runs evenly and is not strained; the cap was off after the restart. So the GPU times above, and the scale the controller chose, belong to about 1365 MHz. The stall is work of the CPU and the driver, and its comparison was made at one clock.

| At 1905–1935 MHz, `perf-market-walk`, the controller on | TAAU | DLSS |
|---|---:|---:|
| Scale during the walk | 5/6 | 5/6 |
| GPU, P50 by view | 4.6–5.1 ms | 5.5–5.7 ms |
| Upscale pass, P50 | 0.16 ms | 1.21 ms |

One run each. The one with TAAU was the first after the restart and had no warm-up: the CPU held its first two views at 12–15 ms a frame.

## Verification of the timer

Software Vulkan, 480×270 in a real window. A shim held the second part of each submission back, as a late screen would. The controller reported 290 ms of GPU work with no delay, 297 ms with 400 ms and 304 ms with 1 000 ms. In a small program on the engine's graphics library, built with the frame profile, a screen late by 200 ms gave 201 ms of `gpu_ns`, about 175 ms of it in the `Swapchain-wait` row, and 27 ms from `lastGpuTime`, against 29 ms with the screen in time. Synchronization validation gives the same 128 messages as the renderer before the change. Eight frames drawn without a window are bit-identical, but those never reach the swapchain. The path with asynchronous compute was not run here: the software driver has one queue.

## Next: RTX 3080

1. **Speed.** `perf-trees`, `perf-market-walk` and `highpoly-nanite` in A/B/B/A order, fixed `OPENGOTHIC_RENDER_SCALE=0.6667 OPENGOTHIC_UPSCALE=taau` against `OPENGOTHIC_DYNAMIC_SCALE=1`. Compare GPU and frame P50/P95/P99 and the lines `render: dynamic scale A -> B` in the log.
2. **Stall.** Full frame time of the frames next to a change. Accept if none is longer than 1.5 times its neighbours. Failed on the first run; with the kept pages 1 or 2 changes of 30 exceed it. Repeat with the controller's own changes.
3. **View.** A clip from the meadow into the forest and back. Look for a visible jump of sharpness, trails behind figures on the frame of the change, and clouds or reflections starting over.
4. **Vsync.** The same market at 120 Hz with the corrected timer: about 5.8 ms reported at 2/3 with TAAU (5.5 ms with `OPENGOTHIC_ASYNC_COMPUTE=0`). With the 7.5 ms target the scale stays between 2/3 and 3/4 after a try at 5/6, which takes 8.0–8.1 ms (two runs with TAAU on 2026-12-22). With DLSS the GPU takes about 7.1 ms at a fixed 2/3, too close to the target for a steady scale: it moved between 1/2 and 3/4 in one run (3 changes, the last to 1/2) and between 1/2 and 2/3 in the other (5 changes, the last to 7/12), at 6.0–6.7 ms P50 by view. Then the same at 60 Hz.

## Recovery after an ineffective downshift (#2727)

A failed reduction used to block all changes for 15–120 s. That delay could
outlive the scene that triggered it. The controller now allows recovery on
a sustained light view and resets the delay on a camera cut. The renderer
checks the current camera before choosing a scale. Shadow matrices still
use the light updated for this frame.

### Controller check

Use `ScaleRun` in [the TAA contract](../../../OpenGothic/tests/taa_test.cpp)
with its two-frame delay, a 7.5 ms target and scale `s`. Compare the previous
controller at `3837dd197d22788f0c53d1950be44f219d5e49dd` and the change
above. These are simulated costs.

- After one second at `9 + 0.5s²` ms both controllers returned to 2/3.
  Dropping to 1/2 saved only 0.097 ms. At 120 s both had made eight switches
  including the returns, and both were at 2/3.
- From the one-second state, cut to `3.6 + 13s²` ms for two seconds.
  Previously every frame exceeded the 7.725 ms downshift threshold at 2/3.
  After the change 4.6% exceeded it and the scale reached 1/2.
- From the same state, ease to `2 + 3s²` ms without a cut for six seconds.
  The old controller stayed at 2/3. The new one reached 5/6 in two steps.

### Live 4K check

Windows Vulkan, RTX 3080, driver 621.47, the [RT setup and corrected
profiler](../2026-12-27-upscale-4k/README.md), dynamic scale on, 7.5 ms,
no fixed input override. One uncaptured normal-cadence run per column
before and after the change, plus one DLAA control after it. Use seed
73013, noon, dry. Look from (7406,548,-4383) at (7406,5388,-5083),
warm up for 10 s, hold 6.5 s, pan the target down to y=388 in 6 s,
hold 7.5 s, pan back in 7 s and hold 13 s. Repeat the two changes as
instant cuts over 12 s. At NW_FOREST_PATH_16 look from (31312,4256,27114)
towards (31310,4297,26730), pan down to y=4090 then up to 6900 over
a 25 s sample including stops.

Join temporary buffer and history records to the profile by frame start.
Use GPU work excluding the swapchain wait. The controller reads earlier
completed GPU samples. Intervals below are between consecutive frame
starts, not display times. Times are ms. The last two columns cover the
union of ±12 frames around scale changes.

| View | Mode | Switches before → after | Input heights after | GPU P50/P95 after | Interval P95/max before | Interval P95/max after |
|---|---|---:|---|---:|---:|---:|
| Market, 40 s | TAAU | 5 → 7 | 1800→1620→1260→1440→1260→1440→1620→1800 | 5.21/6.53 | 10.35/16.15 | 9.96/16.25 |
| Market | Quality K | 4 → 4 | 1620→1260→1080→1260→1440 | 6.45/7.45 | 11.13/15.67 | 10.83/17.71 |
| Cuts, 12 s | TAAU | 4 → 4 | 1800→1260→1440→1620→1800 | 5.21/6.39 | 10.22/12.21 | 11.15/15.60 |
| Cuts | Quality K | 3 → 3 | 1440→1080→1260→1440 | 6.25/7.11 | 10.26/13.38 | 10.47/13.48 |
| Forest, 25 s | TAAU | 2 → 3 | 1080→1260→1440→1620 | 7.85/8.95 | 9.48/10.18 | 9.25/11.68 |
| Forest | Quality K | 0 → 0 | 1080 | 7.94/11.06 | — | — |

TAAU returned to 1800p at 32.97 s. Quality reached 1440p at 25.80 s.
Its median decision value over the remaining 14.19 s was 6.20 ms. To
reach 1620p, the predicted cost must stay under 6.975 ms for two seconds,
requiring about 6.06 ms at 1440p. Reconstruction alone took 2.35–2.39 ms
by market level (medians). The forest missed the target even at the
Quality floor. Its maximum frame-start interval there reached 23.93 ms
away from any switch.

All sampled colour, depth and reconstruction inputs agreed on both axes
(1920×1080, 2240×1260, 2560×1440, 2880×1620 or 3200×1800 within the
allowed set). Output stayed at 3840×2160. DLAA stayed there on input too,
with market and forest GPU medians of 9.09 and 13.30 ms. Each NVIDIA run
created one feature. Each mode lost temporal history on both cuts and on
no ordinary resize. Peak held image pages were 3484/1932 MiB for
TAAU/Quality. Sampled whole-device peaks were 7192/5916/5236 MiB for
TAAU/Quality/DLAA.

**Keep dynamic scale off by default.** Compare the longest interval at
offsets 0 through +2 to the median at −12…−1 and +3…+12. The 1.5× limit
still failed for 2/14 TAAU changes and 2/7 Quality changes (previously
1/11 and 2/7). One pass cannot establish a speedup or explain every
stall. The change addresses a reproducible recovery error, not pacing.

### Separate motion check

Two more runs recorded the market and ship at 4K, 30 Hz for six seconds
each. Force 1440→1080→1260→1440 at frames 45, 90 and 135 in the recording
build only. Match captured indices to actual buffers. All twelve transitions
kept valid history. These clips test the resize, not the controller timing.

Across the adjacent frames and inspected 1:1 crops, no obvious duplicate
silhouette, sudden loss of focus or flash in the sky or hull reflection
stood out. TAAU still shows steps on the shoulder. At quarter size, excluding
the border, the largest absolute change in mean luma was 0.85/255 and
mean absolute spatial gradient changed by at most 0.9% (rounded). At
ship frame 90 Quality's mean absolute pixel change rose to 2.08/255
against 1.61 nearby. The most changed 50×50 tile stayed below the local
maximum over the ten frames on either side at every switch. These checks
can miss isolated thin details and do not cover every pair of levels.
