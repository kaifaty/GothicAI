# Shattered shadows on a tight grid (11.11.2026)

On his head of the hero ([pipeline NPC](../../../docs/npc-pipeline.md)) with the light gliding across his face, sharp triangles the size of the face of the grid appeared: dark from the sun, light orange from the candle. The analysis of the skin and strands showed that the fragments do not belong to them - this is a shadow check. Sun shadows and lamps from VSM are the steps taken by [schedule](../../../docs/graphics-plan.md), so cause and editing are disassembled separately.

The user took a view by pairs of frames 2026-11-11.

## Summary

- **The reason is common to the sun and lamps:** shadow check compares the depth of the map to the plane of the receiver, and the plane is taken from one face of the grid. The walls and the ground have a large edge, and the plane is precise. The head faces are smaller than the core of the shadow filter, and the plane of one face describes the surface under the core incorrectly.
- **Sunshine.** Near the camera, the texel map of the sun - 0,5 cm, the filter 4×4 texel. Median edge of head - 0,53 cm. The plane of the face steep to the sun, extended to the neighbors, goes under them, and its neighbors shade it: the face darkens completely, with a sharp edge along its ribs. For the same reason, the edge of the real shadow (from the nose, from the jaw on the neck) went steps along the edges of the real shadow.
- **Lamps.** At the edge standing to the lamp with the edge or back, the depth of its plane on the rays of the Texels degenerates into zero, and each Texel is read "as lit up". The smoothed normal of this face still takes the light of the lamp, and triangles light up on the dark side of the face.
- **Sun editing:** the normal plane is taken along the depth buffer in a step in one shade texel, and not in one pixel. Where the Texel is no more than a pixel (anything that is further than a few meters), the step remains in the pixel and the answer is the same in construction.
- **Lamp edit:** if the face plane is steeper than 84° to the lamp, the flattened normal plane is taken.
- **Face:** there are no fragments on `sunface-close` and `candle-close` frames ([sun-spot](3-sun-face.jpg), [candle-leaf](7-candle.jpg)).
- **City in low sun:** in fourteen types of market and harbor, the edit changes the shadow of the sun by more than a tenth of ≤ 0,002 % of pixels, more than a fiftieth of the pixels ≤ 0,08 %. No new defects on the pairs ([sheet](8-city-low-sun.jpg)).
- **Price - 0,17 ms video card on the market, in the interior it is not visible** (RTX 3080, 1920×1080): sun check costs 6,9 % of the time of the graphics card where the sun shines on the whole frame, the rule of lamps - nothing measurable ([number](#price-in-the-frame)).

## Goal and acceptance

- **Goal:** on his head, the hero has no triangles of shadow the size of the face of neither the sun nor the lamp; the shadows of the world remain the same.
- **Acceptance:**
  - the reason is confirmed by experience on the frames, not just by reading the code;
  - pairs "up to | after" face large and at a distance of conversation, at the sun and at the candle;
  - pairs of the city with low sun and interior with lamps: no new eels and leaks;
  - for the sun – a map of the change in shadow, taken in the same frame: couples make noise because the world between frames is not worth it.

## What you saw

Scenes - as in the note about the skin: the Khorinis market at noon, the hero facing the sun, the camera in 40 cm from the face; harbour house in 22:00, candle on the side and back.

![Sun: before, classes of faces, limit of inclination, plane of smoothed normal](1-sun-cause.jpg)

On the left is the frame to edit: dark triangles on the cheek and at the chin, the torn edge of the shadow at the nose. The second frame is the debugging color `vsm study 4`: the cosine edges of their plane to the sun where the smoothed normal takes light. Reds are facing the sun with their backs, yellows are cooler than 84°, gray-blues are the rest; the dark tone means "the test answered: shadow.". The shards of the "do" frame coincide with the yellow and red faces.

## Reason: Sunshine

Verification - `vsmSunShadow` in [`vsm_sun_shadow.glsl`](../../../Jivat/shader/virtual_shadow/vsm_sun_shadow.glsl). It takes the 4×4 of the texel card and each compares it to the reference depth extended from the receiver along its plane. The normal plane gives `depthNormal` in [`direct_light.frag`](../../../Jivat/shader/lighting/direct_light.frag): the difference of positions of neighboring pixels from the depth buffer, that is, the flat normal of one facet.

Sizes, from code and from head file:

| magnitude | significance |
|---|---|
| texel of the map of the sun at the most detailed level (`Camera::mkViewShadowVsm`, 2048 cm on 4096 texels) | 0,5 cm |
| filter-core | 4×4 texel, up to 2 cm |
| scalp edge, median (10 and 90 percentile) | 0,53 cm (0,17 and 1,5 cm); 8360 triangle |
| texel on the camera screen in 40 cm | near 20 pixels |
| displacement of the reference depth to the sun (2/65535 range 512 m) | 1,56 cm |

The core covers three or four faces. The plane is only accurate on its edge. At the edge under 85° to the sun, the depth along the plane changes by 5–10 cm per centimeter of the map. On the one hand of the core, such a plane goes for centimeters under the neighboring faces, which are tilted weaker, and they read like a flap. The edge loses about half of the samples and darkens everything: the answer depends on the slope of the edge, and it is constant on it.

The hypothesis of the problem was confirmed with clarification: it is not in the sliding light itself, but in the fact that the edge is smaller than the filter core. Experiments, all in one frame by the test bench switch (versions - in the `751e176cb` branch commite, only the necessary ones remained in the final code):

| variant | final |
|---|---|
| flattened normal | no fragments, the edge of the shadow is flat - the reason is in the plane of the boundary |
| limit of the inclination of the plane 89° instead of 84° | without change, the limit has nothing to do with it |
| with your back to the sun to raise a point above the normal line | the shards on the cheek go away, the torn edge of the shadow at the nose remains |
| texel is illuminated if it passes along the plane of the face or along the plane of the smoothed normal | the fragments go away, the nose remains small steps |
| **normal edge on step into the texel of shadow** | no shards, the edge of the shadow is flat; chosen |

![Sun: before, two planes, normal on a step into texel, classes with it](2-sun-candidates.jpg)

The plane of the smoothed normal everywhere is not suitable as an edit: in the G buffer, this normal is already with a map of normals, and on the wall with relief, the plane would tilt after it. So the test took the normal from the depths.

## Reason: lamps

 `omniGatherFace` in [`light.frag`](../../../Jivat/shader/lighting/light.frag): depth of the receiver on the beam of each texel - intersection of the beam with the plane of the receiver. The normal plane is also flat, from the derivative position.

- The back of the lamp does not cross the plane; depth is clamped to zero, and no texel is considered a flap.
- At the edge almost edge to the lamp, the plane is shifted to the lamp on 0,5 cm and texel (shift by the normal of the bilateral map), and along the beam it is centimeters: with cosine 0,05 - more 10 cm. At the edge of its own shadow of the head, the flap is closer.

The smoothed normal of such faces is still turned to the lamp, and the light next to it is strong, so the triangle burns brightly.

![Candle: before, face classes, cosine threshold 0,03 and 0,09](6-candle-cause.jpg)

The bright shards of the "do" frame coincide with the red and yellow faces. The flattened normal for cosine-less faces 0,03 removes almost everything, one remains on the jaw; at the threshold of 0,09, it goes away.

## Change

- **Sunshine** (`depthNormalWide`, `direct_light.frag`): normal plane is considered in the neighbors at a distance of one shade texel in the pixels of the screen, from 1 to 24.
  - Where the surface goes smoothly through the pixel, both axis neighbors are taken, otherwise, the near-deepness, as before.
  - If the normal on a wide step diverges from the normal pixel more than 60° (thin thing, silhouette inside the step), the normal pixel remains.
  - Step in one pixel - the old code without unnecessary samples. It comes out wherever the shadow texel is no bigger than a pixel: the texel is selected on the trail of the pixel, so it is further and further away than a few meters.
- **Lamps** (`main` in `light.frag`, `OmniFacetMinCos` = 0,1): the plane of the face is steeper than 84° to the lamp is not readable, the plane of the smoothed normal is taken. In the grid of the world, such faces used to be read as "always illuminated.".
- **Switch for the test bench** —  `vsm study <биты>` team is always in the game 0:
  - `1` — sun reads one pixel plane, `2` – lamps leave the face plane; both before the edit;
  - `4` — color-face; `8` — where the edit changes the shadow of the sun in the same frame: purple is darker, green is lighter.
- **Scenario** — [`facet-shards.bench`](../../../scripts/bench/facet-shards.bench), pairing — [`tools/pairs.py`](tools/pairs.py).

 `vsmStudy` took one of two spare fields of the stage block (`scene.glsl`, `SceneGlobals::UboGlobal`).

## Couples

Sun, face is large: fragments on the cheek and chin are gone, the edge of the shadow at the nose and the shadow of the jaw on the neck is flat.

![Face by the Sun: Before, After, Change of Shadow](3-sun-face.jpg)

Second angle and talk distance (140 cm):

![Face by the sun, second angle](4-sun-face-2.jpg)

![Distance of conversation](5-sun-talk.jpg)

Candle: there are no light triangles on the dark side of the face, the illuminated edge of the cheek remained.

![Candle: Large and three-quarters, before and after](7-candle.jpg)

City in low sun (market in 7:30 and 17:30, harbor in the city 17:30). Third column - a map of the change of shadow; it's almost empty.

![City in low sun](8-city-low-sun.jpg)

House in the harbor at night, four views. The third column is the classes of faces: the lamp rule applies only to red and yellow.

![Lamps at night](9-lamps-night.jpg)

## Figures

The map of the change in the shadow of the sun (`vsm study 8`) is counted in one frame and does not make noise. Share of pixels of a 1920×1080 frame where editing changes shadow:

| look | darker, > 0,1 of the sun | darkened, > 0,02 | lighter, > 0,1 | lighter, > 0,02 |
|---|---|---|---|---|
| face, 40 cm | 0,26 % | 0,38 % | 0,26 % | 0,29 % |
| face, second-point | 0,13 % | 0,17 % | 0,13 % | 0,11 % |
| face, 140 cm | 0,009 % | 0,07 % | 0,02 % | 0,08 % |
| market in the morning, 4 species and 2 near | ≤ 0,001 % | ≤ 0,02 % | ≤ 0,001 % | ≤ 0,014 % |
| evening market, 4 species and 2 near | ≤ 0,002 % | ≤ 0,025 % | 0 | ≤ 0,05 % |
| harbor in the evening, 2 view | 0 | 0 | 0 | 0 |

"Darker" on the face is a shift of the edge of the real shadows: it stopped walking along the edges of the faces. In the city of change - lines on the bodies of NPC next to the camera.

There's no such map for lamps. Pairs "up to | after | before" measure the upper limit: the proportion of pixels, where "after" differs from both "before" as long as they coincide with each other, is 0,003–1,2 % in the interior with the noise of the "before" 0–3,2 % (NPC and the hero move). Change lies on the bodies; on the walls and floors, they are not visible on the sheets.

## Price in the frame

One build, two sides: `JIVAT_VSM_STUDY=3` returns both previous checks (the sun reads the face plane one pixel, the lamps do not throw it away), `JIVAT_VSM_STUDY=0` - the current.  `scripts/perf.sh`, Ryzen with RTX 3080, 1920×1080 window, light frozen, two reps per side  `market` (sun above the whole frame) and `interior` (lamps in the harbor house).

The frame in both places is waiting for the processor (8–9 ms frame vs 2,5 ms graphics card), so the aisle editing is visible only in the own time of the graphics card:

| place | p50 video cards, the former ones | Δ ms | Δ % | repetition-spread |
|---|---|---|---|---|
| market | 2,471 → 2,640 ms | +0,169 | +6,9 % | 0,065 ms |
| interior | 2,532 → 2,524 ms | −0,008 | −0,3 % | 0,077 ms |

Repeats do not overlap: on the market 2,422 and 2,487 ms vs. 2,623 and 2,663 ms. In the interior, the difference is less than the spread, that is, the rule of lamps in the frame does not cost anything measurable - it adds one scalar product to a pair "of lamps - pixels".

Market 0,17 ms are four extra samples of depth per pixel, and only where the shadow texel is larger than the pixel, that is, in the first meters from the camera. The place was chosen the worst of the usual: the sun in the frame is the whole and close geometry. FPS  p95 frames also diverged on the market (120,5 → 112,4), but stronger than the time of the graphics card allows: the "current" side was filmed when the Ryzen queue was nine applications, and this difference is the download of the machine, not the editing.

Reproduce:

```
NO_BUILD=1 BENCH_HOST=ryzen PERF_WINDOW=1920x1080 PERF_REPEAT=2 \
  PERF_ENV='JIVAT_VSM_STUDY=3 JIVAT_LIGHT_FREEZE=1' scripts/perf.sh market interior
NO_BUILD=1 BENCH_HOST=ryzen PERF_WINDOW=1920x1080 PERF_REPEAT=2 \
  PERF_ENV='JIVAT_VSM_STUDY=0 JIVAT_LIGHT_FREEZE=1' scripts/perf.sh market interior
python3 scripts/perf_report.py compare <папка STUDY=3> <папка STUDY=0>
```

## Limitations and what is not done

- **The aisles are not laid out:**  `JIVAT_GPU_PASSES=1` runs are not cancelled, Ryzen queue is busy (nine applications, waiting in hours). From the sun, there is one edit, so 0,17 ms refer to it without indiscriminate passages.
- **Mac untested.** VSM on Mac by default turned off; the silk is checked by the assembly for Vulkan.
- **The real self-shading of the folds remains.** The edges in the concave fold shadow each other in geometry; there are no such fragments on the frames of the face, but editing them does not exclude them.
- **A wide step at the edge of the subject.** Next to the silhouette closer Texel is taken neighbor on one side; there are no defects in the pairs, and they are not measured separately.
- **Straight passage untouched:** water, translucent and particles take the plane from the derivative positions as before.
- **Night harbor** (brazier and two common views) in this run out almost without light bulbs in the frame; the lamp rule is estimated only by number: up to 0,05 % pixels.
- **The shooting was on an engine `main`**  `hero-head-3a-skin1-nogroom` content: skin with a normal map, no strands. Leather branch and strands infused (#1221) after this shooting the fields of the block of the scene diverged themselves – `vsmStudy` and `viewFlags` are next to each other in `scene.glsl` and `sceneglobals.h` in the same order, there is nothing to dilute. Couples with strands didn't reshoot.

## How to reproduce

```
C=~/.local/share/gothic-ai/content-tests/hero-head-3a-skin1-nogroom
TEMPEST_WINDOW_SIZE=1920x1080 JIVAT_LIGHT_FREEZE=1 BENCH_HOST=ryzen JIVAT_CONTENT=$C \
  scripts/bench.sh facet-shards <папка>
server/.venv/bin/python reports/render-features/2026-11-11-facet-shards/tools/pairs.py <папка> <папка листов>
```

The full frames of the three runs lie outside git on Mac: `~/.local/share/gothic-ai/render/facet-shards/` (`study1`, `study2`, `final1`, the result). Note sheets collected `tools/sheet.py`.
