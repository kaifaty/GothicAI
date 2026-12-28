#  SSAO samples behind the camera (13.11.2026)

The user asked about the frame [second-person](../../content/2026-11-npc-hair/skin-sun.md): "What is this strange face? – the" face in its own shadow went dark spots and "cracks". The spots were not skin and not its maps: they were painted by shading on the screen (SSAO). User: "Yes, repair it".

![The face in the shadow is big: our head and the original head of the game](1-face.jpg)

## Summary

- **Reason.** SSAO takes around the sample point at a distance of 50–150 cm. When the camera is closer to the surface, some of the samples go beyond the camera. Shader still projected them on the screen: such a sample falls into a point mirrored through the center of the frame, with a depth beyond the far plane, and everything that was drawn there was considered its flap.
- **Where do you see.** Face in 38 cm from the camera took so noticeable part of the samples - from its own mirror pixels. Which samples will fall where depends on the slope of the mesh verge, so the spots repeated the edges. On the original head of the game, these are large triangles, on our dense grid - small ripples "and cracks".
- **You can only see in the shadows:** SSAO it darkens the sky, not the sun and the lamps. The sun and the torch are drowning.
- **Same mistake on the walls.** The flat wall of the house close to the camera received shading on average 0,36 instead of 0,91 - flat gray with grain.
- **Change** — in [`ssao.comp`](../../../Jivat/shader/ssao/ssao.comp): Sample behind the camera from the screen is not readable and is considered open.
- **What's not changing:** the usual camera of the game, the market is published and near the ground, the distance of conversation is the average shading of the same to 0,3 from the 255.
- **Cost:** on the market within noise, in the interior of +0,06 ms video card from 2,5 ([measurement](#price-in-the-frame)).

## Goal and acceptance

- **Goal:** there is no shading on the face and wall near the camera that is not present in the scene; the normal camera remains the same.
- **Acceptance:**
  - the reason is confirmed by experience on the frames, not by reading the code;
  - pairs "was | became" in one frame by a test bench switch: the face is large, three-quarters, at a conversation distance;
  - the same is true on the original head of the game – the error should not depend on our content;
  - species that should not change: the game camera, the market is far away, the land is nearby;
  - view taken by the user on sheets.

## What you saw

Scene - [`npc-head-look.bench`](../../../scripts/bench/npc-head-look.bench), Khorinis Market at Noon, Sun from Above and Behind the Hero, Camera in 38 cm from the Face. Face in its own shadow, illuminated only by the sky.

On the sheet above left frame of the game, on the right one shading (`ssao study 2`): white - open. Before editing, dark areas with straight edges go on the face: a "star" on the chin, cheeks, eye sockets. The neck of the original body has a wedge.

## Reason

Passage - [`ssao.comp`](../../../Jivat/shader/ssao/ssao.comp), one call per texel of half buffer.

| magnitude | significance |
|---|---|
| point-test | 32,  8, the 4 cycle of the frame |
| sample-point | 50–150 cm (`sphereLen` 100 cm, radius 0,5–1,5) |
| hemisphere | around the normal face, restored in depth, with a weight on the cosine: more samples at the normal |
| hitting | `2 / (1 + d²/100²)`, where `d` is from the point to the found flap, cm |
| face-to-face | 38 cm |

At the edge, turned to the camera, the normal looks at the camera, and the samples at the normal go to her. At 38 cm to the face, everything further than 38 cm along the look is behind the camera.

The projection of such a point does not make sense, but it is considered. The point behind the camera `w` negatively:

- `x/w` and `y/w` change the sign - the sample enters the point of the frame, mirrored through its center;
- `z/w` more than one is out, further away from the far plane.

The test of "depth in the frame is less than the depth of the sample" is then true for any drawn pixel. The face occupies the middle of the frame, the mirror point is the face again, it is a few centimeters from the starting point, and the hit gets almost full weight 2. If the mirror dot hit the background, the flap is far away and there is no weight. The slope of the boundary decides how many samples will fall where - from here the sections on the edges.

## Experiences

Temporary sample in shaders (in git not included), one frame, test bench switch. Content — [second-person](../../content/2026-11-npc-pipeline/build.md).

| variant | final |
|---|---|
| without SSAO | face-shade |
| one-off SSAO | flat-spot |
| normal-card | same spot; only a light strip of relief on the cheek goes away |
| A common shadow map instead of a virtual one (`JIVAT_VSM=0`) | same spot |
| sunshine 11.11 (`vsm study 1`) | same spot |
| skyless | same spot |
| sample behind camera thrown away | no spots; the eyes, beards and neck have darker grains |
| **the camera-by-camera test is considered open** | no spots; chosen |

The first hypothesis – the relief of the map of normals under the sliding sun – was not confirmed: the classes of faces (`vsm study 4`) showed that the sun does not reach the cheeks at all.

Why are "they open"rather than "thrown away". At the edge of the camera facing the camera go just samples from the normal, the most weighty. If they are thrown out, the assessment is given by one sliding samples, and they often rest on the neighboring relief - shading goes darker than the present. The surface is visible from the camera, so the path from it to the camera is free.

## Change

- [`ssao.comp`](../../../Jivat/shader/ssao/ssao.comp):  `w` is considered to be the same projection matrix. If `w ≤ 0`, the test is a miss, the screen is not readable.
- **Stand switcher** —  `ssao study <биты>` team is always in the game 0:
  - `1` — samples behind the camera are read from the screen, as before editing;
  - `2` — the frame shows one blurred shading, in a red channel.

  Same from the entourage for the whole run: `JIVAT_SSAO_STUDY=<биты>`.
- **Scenario** — [`ssao-behind-camera.bench`](../../../scripts/bench/ssao-behind-camera.bench), counting - [`tools/pairs.py`](tools/pairs.py), sheets — [`tools/sheet.py`](tools/sheet.py).

The history of SSAO on personnel edited is not affected: the amount of hits and misses accumulate as before.

## Pairs and numbers

Ryzen, RTX 3080, 1920×1080, noon, overlay test bench off - this is a frame of the game without stretching brightness. Each view is captured by one camera: old reading, new, old again. Shading is the average of the frame surfaces, 0–255, 255 is open. "Lighter" and "darker" are the fraction of the pixels of the frame, where the new shading differs from both the old ones by more than a fraction of the pixels of the frame 8.

| look | shading, it was a | lighter | darkened | the brightness of the frame was turned (again it was) |
|---|---|---|---|---|
| face large, 38 cm | 200,2 → 225,5 | 27,8 % | 0,8 % | 24,8 → 26,3 (24,9) |
| three-quarterer | 200,9 → 229,4 | 27,6 % | 0,3 % | 30,3 → 31,8 (30,2) |
| distance of conversation, 140 cm | 221,8 → 222,1 | 1,7 % | 1,2 % | 31,6 → 31,7 (31,6) |
| play-camera | 238,9 → 238,9 | 1,0 % | 1,0 % | 50,0 → 50,0 (50,0) |
| market-place | 239,4 → 239,4 | 1,2 % | 1,1 % | 60,7 → 60,7 (60,7) |
| land | 238,2 → 238,1 | 0,9 % | 1,0 % | 63,4 → 63,4 (63,4) |
| house-wall | 92,8 → 232,7 | 86,6 % | 0,0 % | 7,1 → 10,0 (7,1) |
| room | 158,6 → 208,0 | 46,0 % | 0,4 % | 24,5 → 26,0 (24,5) |
| face in the house, 40 cm | 188,2 → 213,0 | 28,9 % | 1,5 % | 23,8 → 24,9 (23,7) |
| market wall, lamp | 215,7 → 217,0 | 2,4 % | 0,0 % | 108,9 → 104,4 (108,4) |

The edit only opens the samples, so "darker" - the noise of the passage itself: about 1 %. Where it is "lighter" at the same level, the editing has not changed anything.

With the original head of the game (without its content) the numbers are close: face large 202,3 → 227,1, three-quarters 202,1 → 231,1; the other species are the same 0,3.

![What doesn’t change: conversation, game camera, market from afar, land near](2-unchanged.jpg)

![Walls and face close to the camera](3-walls.jpg)

Pictures by pixels are not compared. Under TAA, neighboring frames diverge in a displacement phase on each sharp texture, and the lamps flicker: the wall with the lamp frame darkened by 4 % between the pictures, although the shading only opened. The shading has neither.

## What's going to change in the game

- **Close-up plans of the face in the shadows** — flat-skin. The sun and the torch are almost no different.
- **Interiors.** Walls, beams and tables a step away from the camera in diffuse light will become lighter: they were previously darkened by this error. In the room of the harbor house, the frame is lighter by 6 %, at the wall itself - by 1,4 times. The real shading in corners and under objects remains.
- **A normal camera behind the hero on the street** — changeless.

## Price in the frame

One build, two sides: `JIVAT_SSAO_STUDY=1` – the samples behind the camera read as before, `0` – the current. Test setup `scripts/perf.sh`, Ryzen with RTX 3080window 1920×1080The lights are frozen two repetitions on the side, places `market` and `interior`.

| place | p50 the video card, it was a | Δ ms | Δ % | repetition-spread | mid-card |
|---|---|---|---|---|---|
| market | 2,547 → 2,560 ms | +0,013 | +0,5 % | 0,080 ms | — |
| interior | 2,497 → 2,555 ms | +0,058 | +2,3 % | 0,005 ms | 2,507 → 2,538 ms |

In the market, the difference within the repeat spread. In the interior it is more scatter: +0,06 ms on the median, +0,03 ms on the average. Along the aisles, it is not decomposed, so it is impossible to attribute it to the edit itself or to the difference between launches. The frame in both places is waiting for the processor (8,3–8,7 ms frame vs 2,5 ms graphics card) FPS 121,0 → 118,7 in the interior and 115,8 → 115,3 in the market, the processor part of the frame in the second run was also longer (8,26 → 8,41 ms), and the shader does not affect it.

Reproduce:

```
BENCH_HOST=ryzen PERF_WINDOW=1920x1080 PERF_REPEAT=2 \
  PERF_ENV='JIVAT_SSAO_STUDY=1 JIVAT_LIGHT_FREEZE=1' scripts/perf.sh market interior
NO_BUILD=1 BENCH_HOST=ryzen PERF_WINDOW=1920x1080 PERF_REPEAT=2 \
  PERF_ENV='JIVAT_SSAO_STUDY=0 JIVAT_LIGHT_FREEZE=1' scripts/perf.sh market interior
python3 scripts/perf_report.py compare <папка STUDY=1> <папка STUDY=0>
```

## Limitations and what is not done

- **The price on the aisles is not spread out:** couple of `JIVAT_GPU_PASSES=1` runs not removed.
- **Mac untested.** SSAO  Mac is turned off by default (`zCloudShadowScale` is only enabled on a discrete graphics card); the shader is checked by the assembly for Vulkan.
- **Camera back to wall.** The camera behind the camera is always open. If there is a wall behind the camera in step, the real shading from it is lost. The screen doesn’t know anything about her before: the previous answer was random.
- **Over-the-frame sample** it is not considered anything, it is the old rule, it has not changed.
- **Normal in depth.** The hemisphere of samples is on the normal edge, not on the smoothed: a weak shading cut in low-poly models remains after editing wedge on (the neck of the original body).
- **The interiors were not removed at night:** at night, scattered light is small, the contribution of SSAO to the frame is less.
- **Radio 50–150 cm** it is designed for homes and does not distinguish the folds of the face; small shading in the eyelids and nostrils - a task [skin shader](../../content/2026-11-hero-head/engine-plan.md#7-shaders-of-skin-eyes-and-hair).

## How to reproduce

```
W=~/.local/share/gothic-ai/mpfb/work/build/face2
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen JIVAT_CONTENT=$W/content \
  scripts/bench.sh ssao-behind-camera <папка>
python reports/engine/2026-11-13-ssao-behind-camera/tools/pairs.py <папка> [<папка листов>]
```

Without `JIVAT_CONTENT` - the original head of the game. The two runs are outside git on Mac, in `.bench/ssao-behind-own` and `.bench/ssao-behind-orig` working copy.
