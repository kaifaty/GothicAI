# The volume layer of grass in the distance: a study

The user question: can you combine bulk textures with blades of grass to make grass cheaper. This has never been done in the project, so the rule of "New - first research" ([`AGENTS.md`](../../../AGENTS.md)) we start with a study, without building. Whether or not to build, the user decides after this note.

The basis is [grass-plant](../2026-11-14-grass-system/README.md), [grass-price](../2026-11-17-grass-cost/README.md), [step 1 plan](../2026-11-17-grass-cost/step-1.md) and [grass-plane](../../../docs/grass-plan.md). Ryzen, RTX 3080, 2560×1440. First move - pilot meadow, `working-34` content, one run without time. Second move (2026-11-19) – large fields: eight runs, about 35 minutes of queue. Of these, two accounts (today’s content and a set of live games), four time measurements (grass is off, up to 24 m, as it is today, up to 100 m) and two frame runs from above.

## Summary

The first move counted on the pilot meadow at the tavern.  2026-11-19 user asked to measure with a lot of grass, as in a live game, and judge not only the price, but also the view at all distances. The second move is on the five large fields of the island (Sekoba, Lobart and Onara farms, the road from the tavern, the path to the castle mine) with a gaming camera. For a live game, a set is assembled where grass grows on all land. Numbers below - from the fields; pilot in his section.

- **On large fields, the meadow is laid in the 1,5 ms** even with grass on the whole earth: +0,83…1,45 ms graphics card, string `Grass` — 0,48–0,63 ms. One run per variant.
- **Grass beyond 24 m – 58–66 % of submitted and 0,20–0,25 ms line `Grass`.** Without them, the land under them rises in price at 0,06–0,12 ms. The ultimate gain of any replacement of distant grasses - 0,09–0,19 ms to the price of the replacement itself, about a tenth of a meadow.
- **In the fields, distant blades of grass are visible.** From the game camera, the 24–48 band is narrow, 1,6–3,8 % of the frame, but the blades of grass cover it on the camera 60–95 %. Without them, the distant meadow becomes a flat, painted lawn, stones appear. Replacing them for 0,1–0,2 ms is a risk to the species where it is visible.
- **Grass to 100 m instead of 64 almost nothing gives a look:** from the height of the eyes 64–100 m is less than 1 % of the frame, and from the slope above the field of Onar they add only rare ripples. Price - +0,15…0,24 ms `Grass` string, 39–55 % more grass.
- **The far meadow from above is already read by grass; only the field of Onara was flat, arable land that would not receive grass in a live game.** From the slope above the fields of Onar, the meadow land on 48–100 m occupies 15 % of the frame and looks like a drawn field. But there the grass lies on the arable `ACKER` only in the set of live game. Real meadows of Sekob and Lobart (land `WALDBODEN_03` with its layers) from above at 48–100 m - textured grass.
- **A prototype of the three-dimensional layer for 48 m is built and the form almost does not change** ([section](#a-prototype-layer-over-48-m)). In the meadows, it shifts the tone by 6–12 %, smaller than the earth itself changes, and darkens it by a very small amount 1–7 %. The eyes of the couple are almost impossible to distinguish.
- **Recommendation:** no volume to build - neither in place of grasses 24–48 m, nor beyond 48 m. The sample code remains in the PR draft until the user decides.

## Goal

The size layer could take on one of two roles:

1. **Replace the blades with 24–48 m for the price.** A layer is needed if it is noticeably cheaper than grass grasses, which replace, and on a couple of frames and a clip of passage across the border, the meadow remains the same grass.
2. **Extend the meadow beyond 48 m - for the sake of the species.** Now there is a flat earth with a view of grass. A layer is needed if a distant meadow noticeably comes to life (volume, gust), and the price remains small.

 2026-11-19 user: Measure on a large amount of grass, as in a live game, to get the final win; and not just for the price, but for the species -- the meadow should look good, close and far away. Therefore, both roles are judged on large fields and in appearance at each distance.

Frames: meadow fencing - 1,5 ms video card ([#1480](https://github.com/kaifaty/GothicAI/issues/1480)); the view of the meadow is accepted by the user 2026-11-15, it can only be changed by a couple of frames and a clip; single-round.

## Like now

Ring 64 m from 8 m cells, cell drawn by 2 m squares. Up to 10 m - full density. Next, the share of `10/d` grass grasses remains, each wider in the same amount. From 48 to 64 m, grasses go into the ground. Earth from 24 to 48 m takes the form of grass from afar: color, matteness, lumen and tone of gust (`grass_ground.glsl`).

The links of the usual blade of grass - 4, 3, 2 and 1 (7, 5, 3 and 1 triangle). Former boundaries: 10, 25 and 45 m (set A). The 2026-11-18 user chose B — 8, 12 and 24 m and with [#1578](https://github.com/kaifaty/GothicAI/pull/1578) it is the main. Now all the blades of grass beyond 24 m - one triangle, three vertices. The bill is withdrawn on assembly before #1578; the counter arranges triangles for both sets, so the B numbers are the same as a new build would give.

 `Grass` after squares is worth 0,56–0,62 ms. 70–85 % this is the supply of vertices and triangles, not pixels ([grass-price](../2026-11-17-grass-cost/README.md#what-is-the-price-of-grass)). So you can save only by the number of submitted.

## Big fields

2026-11-19, at the user's request: measure with a large amount of grass, as in a live game, and watch the view at all distances. Ryzen, RTX 3080, 2560×1440, tracing `main` on `71f2b7557` (option of links B basic).

### Where the grass is in the live game

Census of the upper surface of NEWWORLD (Cell 2 m, slope to 35°):

- **Today, the grass is on `NW_NATURE_WALDBODEN_03`** — 187 thousand m². It is the main land of the meadow of the whole island, not only the pilot. So the farm fields are already overgrown.
- **Live play kit** — `grass-stress-working-34`, outside git. This is `working-34` and `"grass": {}` recording on 17 textures of land:
  - forest floor `DARKWOOD_BODEN_01`, 108 thousand m²;
  - transitions, `SWEETGRASS`, `WBODEN_VAR`;
  - plough `ACKER_01..04`;
  - burning-land.

  The grass in it lies on 349 thousand m² nearly double. Sand, seabed, gravel, roads and streams were left without grass.
- **Places selected from the same census.** For each point of the track network was considered the area of grass in the distance strips. Five of the best places are taken, one on the field; the camera looks where the grass is most in the sector ±45°. At Sekoba Farm, grass occupies 88 % of the 24–48 m sector.

| Type | Point, look | What's in the shot |
|---|---|---|
| 1 | `NW_FARM3_PATH_04`, −65° | sekoba field under the road |
| 2 | `NW_TAVERNE_BIGFARM_05`, 100° | meadow downhill from the tavern to Onar |
| 3 | `NW_FARM1_PATH_CITY_SHEEP_02`, 75° | lobart pasture from the road to town |
| 4 | `NW_BIGFARM_FARM4_PATH_07`, −175° | onar arable land: today without grass, in a set of live games - with grass |
| 5 | `NW_CASTLEMINE_PATH_13`, −140° | meadows on the way to the castle mine, most of further 48 m; count |

Playing camera behind standing hero, noon. Scenarios: [`grass-fields.bench`](../../../scripts/bench/grass-fields.bench) - count and bands, [`perf-grass-fields.bench`](../../../scripts/bench/perf-grass-fields.bench) - time (`scripts/perf.sh grass-fields`), [`grass-overlook.bench`](../../../scripts/bench/grass-overlook.bench) - fields from above.

### Bill by strip

A set of live games, a share of the submitted in the form, %. Triangles and vertices - at the main boundaries of the links (B).

| Type | Filed | 0–10 | 10–24 | 24–48 | 48+ | Triuge. ≥24 m | Peaks ≥24 m | Earth 24–48 m, % frame | It's between the blades |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 488 588 | 8 | 30 | 39 | 22 | 30 | 44 | 3,2 | 0,6 |
| 2 | 422 345 | 8 | 28 | 42 | 22 | 34 | 47 | 1,7 | 0,1 |
| 3 | 421 327 | 13 | 25 | 39 | 23 | 28 | 42 | 2,7 | 0,9 |
| 4 | 440 300 | 6 | 25 | 41 | 28 | 38 | 53 | 3,8 | 1,0 |
| 5 | 280 107 | 10 | 27 | 32 | 31 | 29 | 44 | 1,6 | 0,4 |

-  24 m – 61–69 % of grass grass, 28–38 % of triangles and 42–53 % of vertices.
- The Earth beyond 48 m takes up from the game camera 0,1–0,9 % of the frame.
- With today’s content, the types of 1, 2 and 5 are almost the same: 276–414 thousand blades of grass. On the 3 and 4 species, grasses are smaller (182 and 86 thousand): Lobart's pasture is part of it, and Onar's arable land is entirely on other textures.

**The 24–48 m band from the height of the eyes is narrow, but it can be seen in the fields.** The earth in it is 1,6–3,8 % of the frame, a flat field further on the camera does not fit. The grasses close this lane on 60–95 %. The pilot was not so: there the land beyond 24 m was almost invisible (0–2 %), she was hiding behind the crest.

### Time

`scripts/perf.sh grass-fields`, set of live game, `JIVAT_GPU_PASSES=1`, one run per variant, MS video card. Options: grass off (`JIVAT_GRASS=0`); grass-bags only up to 24 m (`JIVAT_GRASS_RING=2000,2400`); as it is today (going into the ground at 48–64 m); up to 100 m (`JIVAT_GRASS_RING=8400,10000`).

| Type | Meadow: on - off, frame | `Grass` today | `Grass` up to 24 m | Far blades of grass |  `GBuffer` growth without them | `Grass` up to 100 m | 100 - today, `Grass` |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | +1,45 | 0,63 | 0,41 | 0,23 | +0,10 | 0,85 | +0,22 |
| 2 | +0,88 | 0,48 | 0,27 | 0,21 | +0,12 | 0,63 | +0,15 |
| 3 | +0,83 | 0,53 | 0,34 | 0,20 | +0,07 | 0,77 | +0,24 |
| 4 | +1,10 | 0,49 | 0,24 | 0,25 | +0,06 | 0,65 | +0,16 |

- **Meadow fits into 1,5 ms** and with grass in all the land.
- **The far blades of grass are 0,20–0,25 ms, it is 37–51 % of the line `Grass`.** Cut to 24 m removes 58–66 % of blades of grass, but only 22–34 % of triangles: distant blades of grass are already one triangle. So the price goes for the number of blades of grass, not triangles. Without grass grass, the ground beneath them is drawn whole, and `GBuffer` rises in price at 0,06–0,12 ms. Net gain - 0,09–0,19 ms.
- **Grass to 100 m:**  39–55 % more grass grass, 15–19 % more triangles, `Grass` +0,15…0,24 ms. The frame of the video card is completely noisy at 0,3–0,5 ms, so the comparison goes by the lines of passages.

### Type

[Footage of the view 1](shots/fields-view-1.jpg) and [species 4](shots/fields-view-4.jpg): upper left grass off, right grass up to 24 m; bottom left as today, right to 100 m. With a whole frame, four options with grass are almost indistinguishable: in the frame the main thing is the near grass.

The strip at the horizon in full resolution ([look 2](shots/fields-strip-2.jpg), [look 4](shots/fields-strip-4.jpg); from top to bottom - up to 24 m, today up to 100 m):

- **Without grasses beyond 24 m distant meadow - flat painted lawn.** On the slope near the road from the tavern all the stones are visible, on the field of Onara the texture of grass disappears. There's a grass reading in there today.
- **Up to 100 m and today from the height of the eyes can not distinguish.**

**Upstairs.** [`grass-overlook.bench`](../../../scripts/bench/grass-overlook.bench): free camera at 14 m above the edge of the field looks at 90 m forward. Two of the three chambers were in the crowns of trees: the height is taken on the upper surface, and she is there - the crown. One is good - over the arable land of Onar ([frame](shots/onar-overlook.jpg): top today, midway to 100 m, bottom land by stripes).

- The land of the meadow 48–100 m occupies 15 % of the frame, 0,56 million pixels. Further 100 m it is not less, but the paint of this strip in the haze coincides in hue with straw, so `farbands` does not consider it.
- Today, grasshoppers are closing this land on 8 %, at the ring 100 m-on 27 %. The field there reads drawn. Grass to 100 m add only a rare ripple: at the proportion of `10/d` on 70 m, there is one blade of grass out of seven, and it is seven times wider.

**The result is in view.** Close and at 24–48 m, grass grasses are held, and this is visible. Onara's flat field looks further than 48 m from above. Long ring of grass is almost not cured, and costs +0,15…0,24 ms. Prototype correction: this is arable grass from a set of live games, and real meadows from above look like grass — [below](#a-prototype-layer-over-48-m).

## Pilot meadow: numbers by strip

First move, 2026-11-18: five types of `perf-meadow.bench` at the tavern, content `working-34`. What did he show:

- **Next 24 m is half the grass served: 49–62 %.** Triangles there 33–49 % at the previous boundaries of the links (10, 25, 45 m) and 23–35 % in the B (8, 12, 24 m,)mainly with #1578. The score of the ("leading half blades of grass, about 40 % of triangles") was confirmed.
- **From the height of the eyes, these blades of grass are almost invisible.** On four of the five views, the meadow land beyond 24 m occupies 0–2 % of the frame: it is covered by the crest of the slope, trees and a tavern. The grasses are served and discarded in depth. Only from a height of 12 m (`far`) the band 24–48 m occupies 15 % of the frame.
- **The ceiling of the volumetric layer savings - 0,06–0,2 ms** from 1,0–1,4 ms meadow. This is provided that it replaces all blades of grass beyond 24 m. On the form of `far`, the layer would have to paint over 0,58 million pixels, and their price (0,05–0,2 ms, estimate) eats up the winnings.
- **The same savings on views from the height of the eyes gives the cut off of squares 2 m by HiZ, and it does not change the appearance.** This is a 5 [price-test](../2026-11-17-grass-cost/research.md) measure, but it was not included in the plan. The volume there would save exactly on blades of grass that you can not see.
- **Of the ways, only a beam in texture fits our angle** (Habel 2007): it's made for a first-person look along the meadow. The shells we have stratified and under Metal cost more than all. "Far-off" Ghost of Tsushima tile is not volume: there is a texture on the ground beyond the grass grass, as we have here.
- **The withdrawal of the first (move replaced by the output on large fields):** layerless. For the price - first calculate and cut off the HiZ. Volume as a new layer beyond 48 m is a matter of species: to return to it when the grass lies on large open fields and the distant meadow on the clip will seem flat.


### How did you think

- **Counter.** Bypassing the wasted blades of grass (`JIVAT_GRASS_WASTE=1`, `grasswaste.cpp`) now lays out all the blades of grass served along the distance bands from the camera: 0–10, 10–24, 24–48 m and beyond. The distance is three-dimensional, the same as the top shader. Every strip he writes:
  - number of grasses and small grasses of sod;
  - how many of them are visible by the shader rule: the blade of grass did not go into the ground and did not come out of the pyramid of view;
  - triangles at three sets of step lines 1b.

  The tops are considered as triangles plus two per blade of grass. Field - `waste.bands` in `grass stats`. The counter converges with the previous: on `stone` 1 467 015 triangles at A and 1 068 011 at B,  `far` 1 827 590 at A as in [step 1](../2026-11-17-grass-cost/step-1.md#account-and-materials-for-selection).
- **pixels.** The new part of the `grass parts 512` species paints the ground with grass along the distance bands (`grassPaintFarBand`): up to 10 m purple up to 24 m red, up to 48 m blue, up to 64 m green, up to 100 m blue, then yellow. With `640`, grass blades are hidden and the whole earth is visible. Account — `python3 scripts/grass_look.py farbands <кадры>`. Colors vary in hue, not channels: paint in the shade takes a little sky, and sun straw is checked channels for yellow.
- **Run.** One run [`grass-bands.bench`](../../../scripts/bench/grass-bands.bench): five standing species `perf-meadow.bench` same-camera. Fourth - the beginning of the `meadow-walk` pass, the game camera at the `_03`. Build 219 s, play 111 s

  In this run, the names of the frames are shifted to one. The `shot` team takes the next shot, and the `grass parts` team then manages to work in the same beat. So `view-N.png` is the land between the blades of grass, `view-N-bands.png` is the whole earth, and `view-N-bands-all.png` is the next species. In the scenario after each `shot` is now a pause. Light on the frames is not important: only paint is considered for them.

  The second run is on the branch after the merger with `main`where B the main thing: assembly 71 s, play 98 s The names of the frames matched the state, the triangles served the same number how many in the B column of the first run: 1 088 022, 1 068 011 and 1 040 462 on the 1, 2 and 5. On the 3 and 4 blades on 0,1–0,4 % differently: the ring was completed in a different order, as well as in step 1.

### Grass, triangles, peaks

Share of the file, %. A - boundaries 10, 25, 45 m; B — 8, 12, 24 m.

| Type | Filed | 0–10 | 10–24 | 24–48 | 48+ | ≥24 TM. A / B | ≥24 m: A-tops / B | 24–48 TM. A / B | 24–48 m-top B |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1, thickest | 358 676 | 13 | 34 | 30 | 23 | 33 / 25 | 40 / 36 | 27 / 17 | 22 |
| 2, `stone` | 347 567 | 14 | 34 | 35 | 17 | 35 / 23 | 40 / 34 | 29 / 17 | 24 |
| 3, `far`, 12 above ground | 447 992 | 0 | 38 | 43 | 19 | 49 / 35 | 53 / 46 | 42 / 29 | 35 |
| 4, pass-through | 325 313 | 12 | 39 | 35 | 15 | 36 / 26 | 40 / 35 | 31 / 21 | 26 |
| 5, ruttingly | 361 662 | 11 | 33 | 35 | 21 | 37 / 27 | 43 / 39 | 31 / 20 | 26 |

What's changing the option B. The number of blades on all types is the same. Triangles are 26–29 % smaller, tops - on 17–20 %. Hardest B it makes it easier to walk the distance 24–48 m her share of triangles falls with 27–42 percentage 17–29 %. The volume after B remains less work: distant blades of grass are already standing on one triangle.

According to the shader rule, 57–75 % of grasses served is visible, in the 24–48 m band — 71–85 %. This rule does not know the relief: it also considers the blade of grass behind the hill visible.

### Meadow pixels

Share of the frame 2560×1440, %. "All the Earth" - frame without grass grasses, "between grasses" - with them.

| Type | 0–10 | 10–24 | 24–48 | 48–64 | 64–100 | All Earth ≥24 m, thousand pixels | 24–48 m between grasses |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | 36,2 | 6,7 | 0,0 | 0,0 | 0,0 | 1 | 0,0 |
| 2 | 39,0 | 4,0 | 0,1 | 0,4 | 0,0 | 16 | 0,0 |
| 3 | 0,0 | 15,6 | 15,0 | 0,3 | 0,5 | 582 | 4,3 |
| 4 | 24,4 | 4,3 | 2,0 | 0,1 | 0,1 | 81 | 0,3 |
| 5 | 32,0 | 12,2 | 0,8 | 0,0 | 0,0 | 30 | 0,0 |

Further 100 m of land with grass in these frames there is no: the `grass` field is only the land of the pilot meadow. [List](shots/bands.jpg) —  1, 3 and Q 4; on the left, the earth in the strips between the blades of grass, on the right, the whole earth.

### What does this mean

- **Views from the height of the eyes (1, 2, 4, 5) blades of grass further than 24 m - half served, and their land - 0–2 % of the frame.** On the 1 and 5 views, the red stripe of 10–24 m reaches the crest of the slope, behind it are trees and a tavern. Grass after crest pass the apex stage and are thrown away by the depth of the earth. Their price is a net pitch.
- **From a height (view 3) the band 24–48 m is visible:** 15 % frame, 0,58 million pixels. Here, distant grasses really paint a meadow.
- On an open flat meadow from the height of the eyes, the 24–48 m band is a thin stripe near the horizon of the meadow. On the form `meadow-along` [step 1](../2026-11-17-grass-cost/step-1.md#link-boundaries) rays were found in 25–45 m about 4 % of the frame.

### The price of distant grass

Calculation, not frozen:

- **Filing at B — 0,28–0,44 ms.** At A, the feed costs 0,39–0,53 ms (70–85 % of the 0,56–0,62).  B is less: 17–20 % if the price goes beyond the tops, and 26–29 % if the triangles are below the tops.  `Grass` line at B will remove the overall step run 5.
- **Savings ceiling – all blades of grass beyond 24 m are not served.** From the eye height is 23–39 % of feed, 0,06–0,17 ms.  `far` — 35–46 %, 0,10–0,20 ms. If you remove only 24–48 m: 0,05–0,11 ms and 0,08–0,15 ms.
- **The price of a volume pixel.** The standard is the land of a meadow with layers: +0,24…0,27 ms per 1,2–1,6 million pixels of the 1–3,  0,15–0,23 ms per million pixels ([grass-price](../2026-11-17-grass-cost/README.md#all-the-meadow-and-parts-ms-video-card), "layers of the earth"). I take the 4–6 step beam for 0,5–1,5 at the price of 0,08–0,35 ms per million.
- **Outcome by type.**  `far` needs 0,58 million pixels, this is 0,05–0,20 ms: gain from −0,10 to +0,15 ms, about zero. From the eye height of pixels to 0,08 million, to 0,03 ms, and the gain is almost all left - but he saves on blades of grass behind the crest.
- **Stand noise.** Total frame time noises at 0,3–0,5 ms, string `GBuffer` - at 0,06–0,17 ms. The win of 0,1 ms is visible only in the `Grass` string with several runs.

## Ways

| | Shells (Lengyel 2001) | The beam in texture (Habel 2007) | Long-range tiles Ghost of Tsushima | Mixture Boulanger (2006, 2009) |
|---|---|---|---|---|
| How it works | the earth is drawn N times, each copy is higher; on the copy - a cut of grass with transparency | shader leads the beam through a grid of vertical slices inside the landfill; 4 step, the remainder - opaque cut; cut-out | near the grass of 15 vertices, further 7; in large 3 far field tiles from 4 grass grasses discarded; next up is texture on the ground | near geometry, in the middle vertical slices, in the distance horizontal slice; transition - density, in probability on a blade of grass |
| Our angle (eye 0,6–2,5 m, band 24–48 m: 0,7–6° to the ground) | the layers are visible from the side, the fur for the silhouette put fins. At 24–48 m, the stratum (about 1,25 cm at 16 layers on 20 cm) is less than a pixel (2,2–4,5 cm): the layers merge into moss, there are no vertical grass grasses, the top is flat | made to look along a meadow in the first person; you can see the grid on top, it's treated with a horizontal slice. Grass does not stick over the edge of the polygon, there is no silhouette | — | the closest to the "volume on 24–48 m", but this is the work of researchers, in the game is not found |
| pixels at 2560×1440 | N layers × pixels band, each layer has an alpha check.  `far` at 16 layers – about 9 million fragments. The most expensive | 4–6 steps on 1–2 sampling per pixel band;  `far` 0,58 million pixels – 0,05–0,20 ms (estimated above). The thickness of the grass does not depend on | — | flatly |
| The gust and tone of the far earth | the shift of the cut in height can be carried out by our pressure in place (`foliageFrontAt`), the tone - by the same factors | the authors have shifted the sample on the noise map; we have the same pressure in place as the grass and far land. Slices need to be baked or counted from our blade of grass model, otherwise the tone will diverge | the tone is the texture of an artist on earth, like ours `GrassFarTint` | — |
| Grass seam | layer density rises as grass blades thin down the rank | same. If the landfill is the ground itself, the top of the grass will be at ground level, and the blades of grass are higher. Need raised landfill carrier (extra call or) grass in the "ground" | stitching up the rank | density |
| Metal | worst of all: N layers with `discard` turn off the Apple removal of hidden surfaces, redrawing ×N | slice-shade. The depth is through `depth(greater)` (Vulkan `depth_greater`), otherwise the early depth test for these pixels will be lost | — | — |

What the practice says:

- **Ghost of Tsushima** — grass with levels of detail, further texture on the ground. The scheme is the same as ours; no volume. Secondary sources, retelling of the report GDC 2021.
- **Angelo Pesce** (c0de517e) I tried the far grass in volume in the prototype for PS4, but it didn’t get to the game. He wanted it not for the price, but for the tall grass in which they hide. Far blades of grass in him pass into the form of the earth, normal - into the normal earth.
- **Shells and cards in the distance are layered at a sliding angle**, from the height of the eyes above the grass ([csarko](https://csarko.sh/research/grass-and-trail-realism), already in the [price-test](../2026-11-17-grass-cost/research.md)).

## Options

Numbers from large fields; where the pilot gives another, it says.

| Variant | Savings | Added price | Type | Risk |
|---|---|---|---|---|
| 1. Beam in texture instead of grasses beyond 24 m | ceiling 0,09–0,19 ms in the fields, 0,06–0,17 ms on the pilot | pixels of the band 24–48 m: from the height of the eyes 0,06–0,14 million, 0,01–0,05 ms (estimate); higher | the texture of the distant meadow, which is now given by grasses, is lost; and you can see the cut-out grid | high: in the fields these blades of grass are visible |
| 2. The beam in texture as a new layer beyond 48 m | — | above the Onara field 0,56 million pixels, 0,04–0,20 ms (estimate); with eye height less than 0,01 ms | the far meadow on top gets volume, parallax and gust incline instead of a painted field. On 50–100 m pixel 4,5–9 see: slices need their own levels of detail, otherwise flickering, and with them the volume comes down to a flat tone | medium: large work slices (from our model of blades of grass, carrier, impulse, tone); view - only by clip |
| 3. Grass blade ring up to 100 m | — | `Grass` +0,15…0,24 ms. grass +39–55 % | from the height of the eyes can not distinguish, from above - a rare ripple | low, but there's nothing to pay for |
| 4. Without volume: cut off squares 2 m over HiZ | on the pilot to 0,06–0,17 ms: there are long blades of grass behind the crest. There are less open fields: they are visible there | square-checking pass on the video card; flatly | change | HiZ it is already built to a G buffer, the grass does not read it. Need a conservative box and indirect challenges - a lot of work |
| 5. No volume: shorter range of access to the ground (for example, 40–52 m instead of 48–64) | part of the 48+ band: on the 22–31 fields % of grass grass | — | grass-end | small, but changes the accepted look - a couple of frames and a clip |
| 6. Nothing | — | — | — | — |

## How to take it if you build

**Layer behind 48 m (option 2).** View is taken by the user on the clip.

- **Footage of "was | became" from above:**  `grass-overlook.bench` 's Onar field and two more cameras above Sekob and Lobart fields rearranged from crowns. From the height of the eyes - five types of `grass-fields.bench`: there the layer should not be noticeable.
- **Clips:**
  - camera descends from slope to field, the boundary 48 m passes through the frame;
  - camera-field;
  - gust through the field - without stepping tone and jump in inclination on 48 m.
- **The bill and the price:** `grass-overlook.bench` (pixels in stripes) and `perf-grass-fields.bench` with a space above the field, one run with and without a layer. Near 4 runs, 30 minutes queue.
- **The presenter watches the footage to the user.** Looks like one round of editing.

**Replacement of grass 24–48 m (option 1)** — the same frames from the height of the eyes, the stripe at the horizon in full resolution ("up to 24 m | today | with a layer"), the clip of the passage through 24 m.

**Cut-off by HiZ (option 4).** The species doesn't change. Need a bill submitted before and after on the pilot and fields, a pair of frames within the spread of two runs of the same code, the price - in the overall run.

## Recommendation

1. **Grass 24–48 m volume not to replace.** On large grass fields all over the earth, the entire gain is 0,09–0,19 ms to the price of the layer itself. And these blades of grass are visible: without them, the distant meadow becomes a painted lawn.
2. **The blade ring cannot be lengthened.** Grass to 100 m are +0,15…0,24 ms, and the difference is almost invisible.
3. **The volume layer for 48 m is not built.** The prototype showed: a real distant meadow on top and so read grass, the layer almost does not change anything. Flat was only the field of Onara - arable grass from the set of live game. If a land without its layers ever gets grass, the cure for it is its layers of land, like a meadow, not its volume.
4. **The price of a meadow in the fields is in the fence** (+0,83…1,45 ms), no urgent action is required.  HiZ cut-off remains a measure for hilly areas where grass blades hide behind a crest, like on a pilot; decider.

## A prototype layer over 48 m

2026-11-19, " user-yes. Code - in draft PR, in `main` does not.

**What was built.** Earth Shader with `grass` field further 43 m leads the beam from the eye down through the grass shell below the ground surface: 8 steps, shell - 3,2 recording height (64 cm). This is a Habel 2007 way, but instead of the textures of the slices in the shell lies our meadow:
- height and density are set by spots (`Grass::patchHeight`, `patchDensity`);
- the hems of the 75 cm lattice collect grass into bodies of their height and dryness, like grasses;
- at each step - the tips are lighter, the roots are darker, in the shade of the bump from the sun;
- the result multiplies the accepted far tone divided by the same calculation for the middle meadow - the average tone remains the same, there is no step at the end of the blades of grass;
- the layer enters from 43 to 64 m, where the blades of grass go into the ground, and fades when the bump is less than a few pixels.

Sample files: `shader/grass/grass_volume.glsl`, `grass_ground.glsl` call, `VF_GRASS_VOLUME` scene flag, `JIVAT_GRASS_VOLUME=0`, part of the `grass parts 1024` booth (layer off - the pair "was | became" of one moment), scenario `grass-far-volume.bench`.

**Shooting.** Ryzen, 2560×1440, set of live game, calm, noon, one run. The cameras above the fields are rearranged: the height of the eye is on the ground and on the rock without crowns, the line of sight is free at the first 45 %. [Couples](shots/far-volume-pairs.jpg), left without layer, right with layer; from top to bottom - the arable land of Onar, the Sekob meadow from above, the Lobart meadow from above, the road from the tavern from the height of the eyes.

| Type | The stripe | pixels | Shift of tone: mean | Shift spread |
|---|---|---:|---:|---:|
| cornfield | 48–64 m | 313 thousand. | −1 % | 6 % |
| cornfield | 64–100 m | 197 thousand. | −5 % | 9 % |
| sekoba | 48–64 m | 281 thousand. | −3 % | 7 % |
| sekoba | 64–100 m | 175 thousand. | −6 % | 11 % |
| lobart | 48–64 m | 146 thousand. | −3 % | 8 % |
| lobart | 64–100 m | 167 thousand. | −5 % | 12 % |

Shift - natural logarithm of the ratio of brightness "with / without layer" on the pixels of the band. The brightness spread of the earth without a layer - 16–27 from 255 with an average of about 60: the pattern of the earth changes more than the layer.

**What do you see.**
- In the meadows of Sekob and Lobart, a distant meadow from above and without a layer is read by textured grass: meadows with a long-term repetition give it already now. The layer adds a barely noticeable spot of buds and slightly darkens the meadow.
- On the arable land of Onara, the layer gives spotting over the painted furrows, but the furrows remain: the layer multiplies the pattern of the earth, rather than replacing it. The grass there gave only a set of live games; in the game, the arable land will get bread, not a meadow.
- From the height of the eyes there is no difference: further 48 m there is less 1 % of the frame.

**Why is that.** The mistake was in the conclusion on the fields: "flat field from above" was filmed on arable land, which will not become grass in the game, and real meadows from a height I did not look to the sample. The layer is strong where the earth is a flat painted texture; the land of the meadow has its layers, and the drawing there is already grass.

**The decision is up to the user.** Options:
- close the sample: draft PR close, conclusion - here;
- leave the layer for the land without its layers (the litter of the forest, transitions), if they get grass. Then the basis is the rough level of the texture of the earth, like the root of a blade of grass: the furrows and strokes go away, the drawing gives the volume. One frame run, about 5 minutes of queue.

The time of the layer is not measured: with this form, the measurement is not necessary.

## What's added to the code

Just for counting and measurement, the kind of game does not change:

- `JIVAT_GRASS_RING=<от>,<до>` (`grassparams.h`, cm) - where the blades of grass go into the ground: a cut for the price of distant blades of grass or a long ring for the view;
- [`grass-fields.bench`](../../../scripts/bench/grass-fields.bench), [`perf-grass-fields.bench`](../../../scripts/bench/perf-grass-fields.bench) ( `grass-fields` in `scripts/perf.sh`) and [`grass-overlook.bench`](../../../scripts/bench/grass-overlook.bench) are large fields;

- `grasswaste.*` — roundabout `JIVAT_GRASS_WASTE=1`;
- `grass stats` — field `waste.bands`;
- `grass parts 512` — strip-colouring (`grass_ground.glsl`, `grass_common.glsl`, `grassdiag.h`);
- [`grass-bands.bench`](../../../scripts/bench/grass-bands.bench);
- `grass_look.py farbands`;
- strip-checking link-set `gothic-grass-test`.

The footage and journals of the runs lie outside git: pilot in `.bench/grass-volume/run-1/` and `run-2/` first branch, fields in `.bench/grass-volume/` branch `claude/grass-volume-stress` ot `.bench/perf-20261119T08*`. The set of live game - `~/.local/share/gothic-ai/content-staging/grass-stress-working-34`, on Ryzen — `~/gothic-ai/grass-volume/content/`.

## Sources

- [HABEL] R. Habel, M. Wimmer, S. Jeschke, "Instant Animated Grass", Journal of WSCG 15, 2007 — [preprint](https://www.cg.tuwien.ac.at/research/publications/2007/Habel_2007_IAG/Habel_2007_IAG-Preprint.pdf). Read in full: 4 of the beam pitch, grille on top and horizontal slice, depth on the cut, animation by shifting the sample on the noise map, 140 k / s against 90 in beams with semitransparency (GeForce 7900 GT, 1024×768); silhouette and camera entrance into "grass - future work".
- [OBOL] J. Lengyel, E. Praun, A. Finkelstein, H. Hoppe, "Real-Time Fur over Arbitrary Surfaces", I3D 2001 — [page](https://hhoppe.com/proj/fur/). The fins at the silhouette -- from there; this article was not read again this time.
- [BOUL] K. Boulanger, S. Pattanaik, K. Bouatouch, "Rendering Grass in Real Time with Dynamic Lighting", IEEE CG&A 29(1), 2009; sketch SIGGRAPH 2006 — [abstract](https://history.siggraph.org/learning/rendering-grass-terrains-in-real-time-with-dynamic-lighting-by-boulanger-pattanaik-and-bouatouch). Read the annotations and contents of the dissertation, the article in its entirety - no; numberless.
- [GoT] E. Wohllaib, "Procedural Grass in Ghost of Tsushima", GDC 2021 — [page report](https://gdcvault.com/play/1027214/); storytelling: [tigerabrodi](https://tigerabrodi.blog/grass-in-ghost-of-tsushima), [summary](https://gist.ly/youtube-summarizer/procedural-grass-systems-in-ghost-of-tsushima-achieving-art-direction). Secondary.
- [PESCE] A. Pesce, «Making a greener grass» — [c0de517e](https://c0de517e.com/017_vegetation_part2.htm).
- [CSARKO] [csarko.sh](https://csarko.sh/research/grass-and-trail-realism) — by [price-test](../2026-11-17-grass-cost/research.md).
