# What redraws the sun's shadow pages while nothing changes

[Task #2392](https://github.com/kaifaty/GothicAI/issues/2392). Two rules of the static shadow cache changed. The size and
the reach of the shadows did not.

**One tree that began or ceased to sway froze the frame.** In a run through the spruces at a low sun the frame jumped from
25 to 50–90 ms in series of about seven frames. Each series began with a single spruce whose wind had dropped or risen.
All pages under it were redrawn in that frame, up to 271 instead of some 30. Now they wait for their turn. The slowest 1 %
of the frames of the run takes 32 ms instead of 58, and the median falls from 27.2 to 26.0.

## Protocol

- Engine f33dc214cfb3ecbf18dae5760aa74ef59b845a62, based on f43d5d35c. Both sides come from one build in which two
  temporary switches returned the old rules. The switches are not in the change.
- Windows, Vulkan, RTX 3080 held at 1365 MHz, 2560×1440, default settings. The 1,024 spruces of
  `fir_set.py forest`, as in [the cost of a forest](../2026-12-31-forest-cost/README.md).
- [`perf-vsm-cache.bench`](../../../scripts/bench/perf-vsm-cache.bench): the camera stands, flies 6 m aside and back and
  stands again, in the forest at noon and at a low sun (20:30) and among the lit lamps of the harbour at midnight. Then the
  hero runs through the spruces at the low sun.
- Time: one `quiet` job, `JIVAT_GPU_PASSES=1`, new, old, old, new, new, old. Pages: separate runs with
  `JIVAT_VSM_STATS=frames`, which prints every frame and is not used for time.

## Where the pages go

Pages of the sun a frame, means over a view, old rule of the sway:

| View | Asked for | Taken from the cache | Redrawn | With moving things on top |
|---|---:|---:|---:|---:|
| Noon, standing | 536 | 93 % | 37 | 485 |
| Noon, moving | 457 | 92 % | 37 | 410 |
| Noon, returned | 538 | 93 % | 37 | 489 |
| Low sun, standing | 333 | 94 % | 20 | 261 |
| Low sun, moving | 297 | 93 % | 21 | 229 |
| Low sun, returned | 332 | 94 % | 20 | 260 |
| Low sun, run | 372 | 89 % | 35 | 322 |

- **Standing costs as much as moving.** About a sixteenth of the pages is redrawn in every frame, because crowns sway and
  each page takes its turn once in 16 frames. A return to the first place adds nothing.
- **Moving things** are drawn over a copy of the cached page. This overlay takes 0.35–0.7 ms of the forest frame.
- **The harbour at night** takes its lamp pages from the cache too, with 0–0.2 misses a frame. What remains there is the
  overlay, 0.55 ms. There was nothing to repeat less often.

## What changed

1. **One order for the camera and the wind.** Around a moving camera the near pages were redrawn once in 16 frames in an
   order of their own, and the pages under a swaying crown in another. A page under both was drawn twice a round. Now both
   use one order (`vsmPageTurn`).
2. **The wind may stop without a redraw at once.** `tree_pose.comp` gives a tree no pose in a lull or too far from the
   camera. The cache took the loss or return of the pose for another object. It is the same tree, and its motion fades to
   nothing before the pose goes, so its pages now wait for their turn, 16 frames at most.

A counter of the reasons showed the second one. In the frames of the three series exactly two objects changed, the crown
and the trunk of one spruce, both by the sway. With the new rule the same trees change as often, and no frame of the run
redraws more than 71 pages:

| Run, low sun | Old | New |
|---|---:|---:|
| Pages redrawn a frame | 35 | 28 |
| Most in one frame | 271 | 71 |
| Pages left without the cache a frame | 5.7 | 0 |

Two earlier guesses were wrong and are not in the change: the place of a crown in the list of crowns, and the arrival of
geometry pages. Neither coincided with the series.

## Time of the frame, ms

Three runs a side, the mean and, in brackets, the range of the runs.

| View | | Old | New |
|---|---|---:|---:|
| Low sun, run | p50 | 27.20 (26.91–27.38) | **26.04** (25.90–26.15) |
| | p95 | 38.24 (36.16–40.86) | **30.77** (30.63–30.91) |
| | p99 | 57.91 (55.50–60.88) | **31.98** (31.90–32.12) |
| | shadows | 11.79 | **9.70** |
| Low sun, moving | p50 | 22.25 (22.19–22.30) | **21.58** (21.37–21.73) |
| | p95 | 24.53 (24.30–24.97) | **23.30** (22.97–23.57) |
| | shadows | 6.33 | **5.72** |
| Noon, moving | p50 | 21.14 (20.86–21.29) | 20.94 (20.67–21.10) |
| Low sun, standing | p50 | 21.10 | 21.10 |
| Noon, standing | p50 | 21.14 | 21.25 |
| Harbour, moving | p50 | 9.97 | 9.94 |

At the low sun no new run reaches an old one. Noon and the harbour are within the spread. The first change alone was
measured before, four runs a side: 22.13 → 21.59 ms moving and 27.17 → 26.74 on the run, with the series still there.

## Do the shadows keep up

Pairs of clips, old and new, the same moments:

- **A thing moved out of sight.** A barrel stands on ice. The camera turns away, the ice melts and the barrel falls, the
  camera comes back. Its shadow lies where the barrel lies, and nothing is left of the standing one or of the ice. Then a
  person falls through the ice in view of a moving camera.
- **The edge of the forest at 17:30.** The camera flies 50 m towards the spruces and back.
- In both, old and new differ by more than 16 of 255 in 0.1 % of the pixels on average and in 0.3 % at worst, and the step from
  frame to frame is the same. There is no lost shadow, no seam and no flicker.
- The forest at 20:30 was filmed too, but it is too dark there to judge a shadow.

![Left the old rules, right the new. The barrel on the ice, the first look after the return, and later](moved-barrel.jpg)

## Limits

- One card and one kind of spruce. On Metal nearby crowns are not cached, so the second change does nothing there. AMD was
  not measured.
- The shadow of a tree that has just stopped may be 16 frames behind, as it is under any swaying crown.
- A cut of the camera still redraws all pages it shows, 260–270 in one frame.
- Original trees and bushes of the game are drawn into the overlay in every frame, over almost every near page.
  Caching them like the spruces is a possible next step, worth less than the 0.35–0.7 ms of the whole overlay.
