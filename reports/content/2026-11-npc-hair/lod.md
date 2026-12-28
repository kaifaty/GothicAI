# Levels of strand detailing and rare shadow

2026-11-11. This is a step after [price-measurement](cost.md): strands entirely cost the 3080 1,5–2,6 video card per head, and the price almost did not fall with distance. To "Do rare strand shadow and levels over distance?" the user replied "Yes, do it.". Hats away yet.

## Goal

The rows should be worth the size of the head on the screen: the face - about as it is now, in conversation with 1–3 m - fractions of a millisecond, in the distance - zero. Shadows are no more precious than strands themselves. The face should not change, and the change of level on the move should not be visible. Reception – the user’s eye on the camera ride clip and a couple of frames "all strands of | levels".

## Implementation

- **List instead of selection in shader.** The strands in the file are mixed into groups: hair, short hair, beard, bristles. The loader ([`groommesh.cpp`](../../../Jivat/common/graphics/mesh/groommesh.cpp)) distributes the clusters interspersed, evenly. So any beginning of the list is the same proportion of hair, beard and bristles. The level is just how many smacks you draw from the beginning. It doesn't add to memory.
- **Share by size on screen** ([`VisualObjects::preFrameUpdateStrands`](../../../Jivat/common/graphics/visualobjects.cpp)). Each frame is counted as how many pixels on the screen is the average strand, 0,15 mm. The strands merge until one becomes the width of the `JIVAT_GROOM_LOD` pixel (0,5 by default): the proportion of = is the width of the strand / (0,5 × pixel at the head). Lower border — 2 %. Level step - 1/8 doubling. The level changes only when the desired one is a step away, so there is no blinking between two neighboring ones.
- **The remaining strands are wider**: and the number of the stains is less than the (number of stains, `strandExpand`). The hair covering of the head is the same.
- **The shadow is the first eighth of what is drawn in the frame** (`StrandShadowList` in `scene.glsl`). Shadow screening (`Visibility` for cascades, `VSM-visibility`) takes only her from the list, tapes in the shadows are eight times wider. Previously, the share for the shadow was chosen by the top shader, and the screening and tops were paid for all strands.
- **The rods don't block.** Passing the barriers in front of the G buffer (`VF_HIZ`) lets them through: thin tape does not cover anything, and the screening cost as much as everything else.

Turn off levels: `JIVAT_GROOM_LOD=0` - all strands always, shadow still from part eight.

Share by calculation (vertical angle of camera 67,5°, 1080 rows):

| Distance to head | 0,4 m | 0,7 m | 1,2 m | 3 m | 7 m | 15 m |
|---|---|---|---|---|---|---|
| `GROOM_LOD=0.5`, default | 61 % | 35 % | 20 % | 8 % | 3,5 % | 2 % |
| `GROOM_LOD=1` | 31 % | 18 % | 10 % | 4 % | 2 % | 2 % |

## Cost

Ryzen, RTX 3080, 1920×1080, VSM,  `face` and `face-far` test benchs from [price-measurement](cost.md), through the aisles (`JIVAT_GPU_PASSES=1`). Addition of passages that draw and sift geometry to the head without strands, MS:

| Type | Stick it all together | Default levels | among `GBuffer` | shadow (`VSM-visibility` + `VSM-rendering`) |
|---|---|---|---|---|
| Face is big, four angles | 2,10–2,56 | 0,55–0,75 | 0,33–0,56 | 0,03–0,14 |
| 1,2 m | 1,87 | 0,20 | 0,05 | 0,09 |
| 3 m | 1,85 | 0,08 | 0,01 | 0,04 |
| 7 m | 1,55 | 0,04 | 0,01 | 0,02 |
| 15 uh, backside | 1,52 | 0,00 | 0,00 | 0,00 |

Shadows fell from 1,0 ms to 0,1 ms or less. In the distance, strands are no longer worth anything measurable. The face has 0,6–0,75 ms, almost all of it is `GBuffer`, that is, pixels.  Mac with levels not measured.

## Type

 3a hero's head with strands, market at noon, sun in face.  [`hair-lod.bench`](../../../scripts/bench/hair-lod.bench) test bench: frames with 0,4, 0,7, 1,2, 3 and 7 m and camera travel from 40 cm to 5 m and back. Three runs on the same code: all strands (`GROOM_LOD=0`), default (0,5) and twice as coarse (1). Footage and clips off git: `~/.local/share/gothic-ai/remaster/npc-hair/lod/f2/`. There is also a couple of passes "all strands of | by default" — `lod-dolly-pair.mp4`.

![Head on 0,4, 0,7, 1,2 and 3 m: all strands are, by default, twice as coarser](lod-3a-distances.jpg)

What I see in my assessment. The user on the sheet and the clip of the passage accepted the levels by default (2026-11-11):
-  0,4 and 0,7 m, the default level from all strands is almost no different; beard less;
- at 1,2 m, hair strands are read in individual light strokes more contrasting than all strands: each is five times wider and catches glare more strongly; beard is less frequent but keeps shape;
- at 3 m hairstyle in all three options is "tailtailtail" - rippling stripes; at 1 level, the bands are larger;
-  1 level is already noticeable in the face: the beard and mustache break into separate dark threads. He's rougher than he needs to be;
- the 7 m shot in the wall of the market, no head in it.

## Findings

- **Shadow is expensive because of dropouts, not pixels.** Its former rarity in the top shader saved nothing: the road was screened out all the meslets. The list gave ten times less.
- **The proportion of the face is 61 %, not 100 %.** The average strand of 0,15 mm is already on 40 cm thinner than half a pixel (0,25 mm). The difference is only visible in the beard.
- **Average width behaves worse for thin groups.** Beard and bristles (0,08–0,11 mm) are thinner than hair (0,16 mm), and the proportion is total. So the beard thins first.
- **Broad strands brighter.** The glare on the tape wider than the pixel is going in a stroke; all strands are pixel-blurred. You can see it on a 1,2–3 m.

## Outstanding work

- View received one clip of travel with the sun in the face. Night, torch and several heads were not removed.
- No hat - hairstyle net without strands further than 10–15 m. Now in the distance - 2 % of strands, 50 times wider.
- Shares common to all groups; your share of the beard is not made.
- On Mac levels were not measured or removed. Several heads with strands in the frame did not measure.
- The squirrels of the "boat" at 3 m are also in all strands; it's smoothing, not levels. I didn't know.

## Commands

```
# personnel and travel at the same level (Ryzen)
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen JIVAT_GROOM_LOD=0.5 \
  JIVAT_CONTENT=<корень контента> scripts/bench.sh scripts/bench/hair-lod.bench <папка>
# price: as in cost.md, with JIVAT_GROOM_LOD in PERF_ENV
```
