# Crops on arable land: research and design

Date: 2026-11-19. Study without code, according to "the rule New - first study". Sowing as a type of vegetation in the project has not yet been done.

Why the question: [grass-piece](../../engine/2026-11-18-grass-volume/README.md#a-prototype-layer-over-48-m) showed that flat from afar do not look meadows, and arable land. The grass will not help there: bread grows on the arable land.

**User decision, 2026-11-19:** image - "The Harvest in Stripes", the pilot on the field of Lobart.  1 Step: [design-card](intent.md) and Three Concepts ([edge](concepts/lobart-eye-1.jpg), [top-up](concepts/lobart-over-1.jpg), [large](concepts/lobart-close-1.jpg)); concepts accepted by 2026-11-19 ("user Accept, Do").  2–4 steps made with the first sample: [pilot lobart](#pilot-lobart-field); look waiter.

## Summary

- **Pasture on the island is small:** 7 fields, 14,7 thousand m². Two Onar fields give 9,8 thousand m² the other five lobart, Sekob and Akil.
- **In the original, the grain is already growing on the arable land**, not turnips: 79 cup ears, of which 71 is in Lobart, and 13 are in large row groups in Onar, Sekob and Akila. Lobart's turnip - 25 items on the ground.
- **Onar fields are planted on a sixth part.** The rest is bare plowed earth with straw stacks. This is the 2002 iron limit of the year, not the design: the mill stands at the field, and Onar feeds the city.
- **Close ears of the original are read by field, from above and from afar - no:** coupes are rare, the ground is visible between them, with 60 m the field looks brown spot.
- **The system of grass for bread is not good as is.** The grass is not higher than 60 cm, the color takes from the ground, there is no spike, and at the end of the ring the grass goes to the ground. The wall of breads with a height of 1,5 m can not disappear so.
- **I suggest building bread compartments - with their own mixes with levels of detail**, how to eat: foliage wind, gust front, levels and imposter have already been taken. The first test does not require engine editing.
- **Plan is harvest:** streaks of standing breads, compressed stripes with stubble and sheaves, plowed earth and rows of turnips. So the field is read from afar by flaps, and open places remain for peasants and field predators.
- **Pilot - Lobart field:** 1 200 m² at first farm of the game with the original ears for the "pair | became".

## 1. What's in play now

### Inventory

Top surface of `NEWWORLD`, 2 m cell, `NW_NATURE_ACKER_01..04` textures and transition `WALDBODEN_TRANS_ACKER_01`. Base `d8454d28…`.

| Field | Square, m² | Size, m | Slant, median | What's on it in the original |
|---|---|---|---|---|
| Onar, north | 5 804 | 112 × 68 | 7° | 9 grain row groups, 8 straw crackers, 9 farmer work points, 4 field predator points |
| Onar, south (by the mill) | 4 040 | 114 × 64 | 6° | 9 coops and sheaves, 15 points of field predators, grasses and arrows objects |
| Lobart, first of all | 1 200 | 40 × 54 | 10° | 60 ears, fence, 14 points of operation |
| Sekob | 744 | 24 × 34 | 6° | 2 series group, 2 sheaf, 15 points of operation |
| Akil, lower | 512 | 20 × 28 | 9° | 2 series group, 2 sheaf, 9 points of operation |
| Lobart, turnips | 424 | 26 × 28 | 10° | 25 rap objects (`ITPL_BEET`), 11 cup ears |
| Akil, top | 316 | 16 × 28 | 9° | 6 snoops and snoops, 4 points of operation |

Totally 14,7 thousand m² against 187 thousand m² grassland.  `FP_PICK` 's field work points — 51.

### What is the original grain made of

| Mesh | Number in the world | Size, m | Triangles | Purpose |
|---|---|---|---|---|
| `NW_NATURE_PLANT_03` | 79 | 4,9 × 4,6, height 1,9 | 112 | flat-plane |
| `NW_NATURE_GREAT_WEED_XGROUP` | 13 | 13,9 × 13,8, height 2,2 | 56 | row-piece |
| `NW_MISC_STRAW_01`, `_02`, `_GROUP_01` | 95 | up to 1,6 × 3,6, height up to 1,9 | 72–323 | straw-straw |

Couples at Lobart stand through 2–4 m (median to neighboring - 2,9 m). Picture one: golden-red ears on a transparent background, 512 × 512. The ground beneath them is three textures of plowed earth and one with a stubble (`ACKER_02`).

### What does it look like

One run of [`crop-fields.bench`](../../../scripts/bench/crop-fields.bench): Ryzen, 2560 × 1440, noon, today's content. Six frames: [sheet](shots/today.jpg), full frames - in `.bench-out/crop-fields/` outside git.

- **Lobart from the edge of the field.** The ears above the hero, red, between the compartments you can see the ground. Near this field of bread.
- **Lobart with 15 m above the field.** The ears turn into a rare brown haze above the ground. The field is read on the hedge, not on bread.
- **Nanar from the edge of the field.** The bare ground to the horizon, the strip of ears is visible only at the far edge.
- **Nalar above.** Gray-brown rectangles with dots of the copene. Near the grass and trees look aliveer than the fields.
- **Sekob.** One band of ears across a bare field.

## 2. Reference

| What | Number | Source |
|---|---|---|
| The height of medieval breads | about 1,6 m; early XIX century 1,2 m | [The Land](https://thelandmagazine.org.uk/articles/continuous-grain-cropping) |
| Sev | scatter, then harrow; no rows | [danish study](https://core.ac.uk/download/333849203.pdf) |
| Breadth of arable strip |  4,6 to 20 m, more often 7–9 m; length 200 m | [Ridge and furrow](https://en.wikipedia.org/wiki/Ridge_and_furrow) |
| Height of the ridge | up to 0,6 m in the remaining | there |
| Sheaves in the sulphur | 6–12, they're huts, ears up | [Stook](https://en.wikipedia.org/wiki/Stook) |
| Height of stubble under sickle and density of ears per m² | I didn't find the source; I take 20–30 cm and 200–300 as a working estimate | — |

What makes the field of bread recognizable:

1. **Straight top.** The ears stand at the same height, the field on top is a dense light surface, not bumps.
2. **Upstairs wave.** The gust is going through the field in a light strip. It's the main sign of movement.
3. **The wall at the edge.** From the height of the eyes, the field ends with a wall of stems with a dark depth below.
4. **Fragments from afar.** Stripes of different states give different tones: gold standing breads, pale stubble, dark arable land, greens of the top.

The original only holds the third sign, and only close to the.

## 3. How other projects handle this

Search yields few primary sources.  Warhorse (Kingdom Come) and CD Projekt field reports are not available; below is what is confirmed and general practice.

- **Coupes of planes and stems, arranged by a vegetation system.** [The wheat field in UE4](https://80.lv/articles/creating-a-realistic-wheat-field-in-ue4) scanned Megascans. Wind in three layers: large ripples in the field, swinging of the plant and noise on the plant. Color varies by instance.
- **Next, grass grass - wider and less.**  Ghost of Tsushima draws half as many blades of grass twice as wide at a distance. Source secondary, retelling of the report GDC 2021.
- **Density on the map, range of levels with a separate pen.** Farming Simulator stores crops with a density map, and the range of crop levels is adjusted separately from the drawing range. Sources – Patch notes and forums.

Pitfalls:

- **End of range visible.**  Witcher 3 [complain](https://www.gog.com/forum/the_witcher_3_wild_hunt/the_witcher_3_assets_bad_texture_popping_video) players that wheat and sunflower fields appear leap. High sowing cannot be removed by distance: a far level of the same height and the same tone is needed.
- **Color of the earth under sowing.** If the far ground is not equal to the tone of the bread, the end of the level is read by a step. The grass has the rule D [grass-system](../../engine/2026-11-14-grass-system/README.md).
- **Thin stems shimmer** transatlantic. In planes with a picture, it treats texture levels and a stem width of at least a pixel.
- **High breads hide the game:** enemies, objects and the hero himself in the chest.

## 4. Our engine's capabilities

| Remedy | What gives bread | What's missing |
|---|---|---|
| Grass system (`grass` in `materials.json`) | density, wind, front of gust, light through the leaf; grassland 1,5 ms | height to 60 cm (6 bit in the record); color is a multiplier of the color of the earth, and the earth is brown; no stool; no need for turf and squirrels; at the end of the 48–64 ring, the blade of grass goes into the ground, and the stem of 1,5 m is not hidden |
| They're mixing up a layer of material `foliage` | wind on the head and the front of the gust accepted; so there were beams of edges (`rock-grass-tufts`) | schema should be built with script |
| Levels of detail and imposter of custom meshes (`levels`) | the field is visible to the entire island, the price of the far level - units of triangles per compartment | levels change drastically; I've got it |
| Their layers of land (`ground`, `verge`, `track`) | corn-stubs worldly | there are no strips on the mask of the field yet: look at the construction |
| Circles of objects in the grass | fall-down | there is no such thing as a stain: objects in bread are not visible |

Three ways:

1. **Grass bread.** Needed engine changes: height, color, spike, sharp edge, far level with height. Close is the best view. But this is the second grass system over the accepted one, and the far level still has to be mixed up.
2. **Bread bundles with levels.** No test engine edits. Close to the coupe of planes is simpler than grass; it's treated with stems by near-level geometry. The far view and wave are given by ready-made means.
3. **Mixture:** coupes hold mass and distance, and the grass system gives stubble and weeds on the arable land with the usual `grass` record with low altitude.

I suggest the 2 path, and the rod from the 3 path is the second step if the sample shows bare ground between the stripes.

Estimation of the price of the 2 path, before measurement. Standing bread on half of Onara Square - 4,9 thousand m². With a 2 × 2 m coupe, it is about 1 200 coupe.  30 m from camera to them 180;  600 near-level triangles: about 110 thousand triangles. One spruce weighs 45 thousand. The rest of the coupes - on rough levels and imposter.

## 5. Design intent

**What the arables mean in the game.** Farms feed Khorinis, Onar - a large landowner with mercenaries, in his fields a mill. Field - workplace: peasants stand at the 51 point of gathering, Lobart gives the first quest for turnips, on the fields of Onara live field predators. Straw in the pocks already lies on all fields: in the game the harvest time.

**Image: Harvest in full swing.** The field is divided into strips of width 7–9 m along the furrows:

- **bread-storage** — golden-red, as the picture of the original, height 1,3–1,5 m, with a flat top;
- **stripe** — pale stubble and mustards on 6–8 sheaves;
- **plow-strip** — phonograph;
- **turnip** lobart has rows of green tops on the ridges, quest items remain in place.

Why stripes, not all stripes:

- from afar, flaps are read in a field better than one tone;
- the peasants’ work points and predators’ points fall on compressed and plowed stripes, so the game does not change;
- original items remain in view;
- the bread is half as much and the price is half as low.

The height of 1,3–1,5 m below the 1,6 m standard: the hero is visible on the shoulders, and the field does not hide him from the player.

**What we take from the original:** ear-colour, straw-colour, hedges, location of fields and points. **What we don't repeat:** rare coupes on bare ground and empty fields of Onar.

## 6. Plan and acceptance

| № | Step | Action | queue Ryzen |
|---|---|---|---|
| 1 | Concept | design sheet and concept `image_gen` field Lobart in harvest, according to the skill of `object-design` – made: [card](intent.md), concepts in `concepts/`, full PNG and the prompts in `~/.local/share/gothic-ai/crop-fields/concepts/` | no |
| 2 | Models | coupe of breads (near level and 2–3 coarse), mustard, turnip top - in Blender | no |
| 3 | Placement | census script: stripes along the furrows, dots and original items on open strips; content-set for Lobart field | no |
| 4 | Shooting | pair "was \| became" from the edge of the field and with a 15 m above it, clip pass along the field with a gust | 1 run, about 6 minutes |
| 5 | Cost | one time run on the field views: today against the test | 1 run, about 8 minutes |

Acceptance by appearance – by the user’s eye:

- clip of the hero passing along the field and through the bread, with a gust: the wave at the top is visible, the stems do not flicker;
- pairs of frames from the height of the eyes and from above: the field is read with breads at 15, 60 and 150 m, the change of levels is not visible by leap;
- peasants at work points and turnip quests are visible and accessible.

Price limit for the sample offer 0,5 ms graphics card in excess of today's frame on the views of the field. My number, the user decides.

After the pilot - field Onar with the same set, then Sekob and Akil.

## Pilot: Lobart field

First sample, 2026-11-19.  `crop-field-2` set outside git (`~/.local/share/gothic-ai/content-staging/`): copy of working content and crops overhead. No engine edges.

**What was built.**
- **Cards** draws [`crop_cards.py`](../../../scripts/content/mesh3d/blender/crop_cards.py) in Blender from numbers, without scans and without pixels of the original: three rows of rye on 105–120 stems, a rare row, two stubbles and a sheaf. Stem - tape along the curve: straw, neck, spiny spike, dry leaves. The far stalks of the row are darker, each darkening to the root. One atlas 2048 × 2048.
- **Mesh** collects [`crop_field_set.py`](../../../scripts/content/crop_field_set.py): row of rye - three cards through 10 cm long 1,5 m, 24 triangle; slug-line 4 triangle; soul - 6–8 sheaves with a hut, 24–32 triangle. With 2026-11-20 sheaf his, baked from a model of straws, souslon - 5–6 of such sheaves ([note](sheaf.md)).
- **Materials:** rye and stubble - foliage with wind (`foliage`, roots on the axis of the X mesh), the mustards stand still; two-way recordings.
- **Placement.** Lobart's field was two areas, 712 and 497 m². Each cut across a long axis into strips about 6,5 m: on the first arable land, rye, stubble, rye; on the second stubble, rye, arable land. Rows of rye stand across 30 cm along the strip and through 75 cm across. In 1,3 m from the points of work and original items rye is not. 60 the original boxes on the field are removed.
- **Account:** 2 121  38 thousand triangles in both areas. No level of detail: the series is already cheap.

**Shooting.** [`crop-pilot.bench`](../../../scripts/bench/crop-pilot.bench), Ryzen, 2560 × 1440, noon. [Couples "was | became"](shots/pilot-pairs.jpg), [six-fold](shots/pilot-views.jpg); video of the impulse and full frames in `~/.local/share/gothic-ai/crop-fields/pilot-1/` and `.bench-out/crop-pilot-3/` outside git.

**Outcome.**
- **From above, the field is read in flaps:** light stripes of bread, gray stubble, dark arable land. The original has a brown haze on the same frame.
- **From the edge of the field of bread stand a dense mass with a flat top,** the silk and the silk are read at first sight.
- **Color in the frame:** the illuminated top of the `#8e7145` breads at the `#9a7a45` target, the `#5d533d` stubble at the target `#7a6e4c`.

**What's wrong** after one round of editing (edge of bread, top, stubble, spike color):
1. **Bread close to like a block of straw.** The wall at the edge of the strip is flat, the top looks combed with a roof. The reason is the method: cards with normal upwards are illuminated in the same way, there are no separate stems at the edge.
2. **Bread is lighter and yellower than the concept.** The concept is redder and darker in depth.
3. **The squirrel on the side looks like a bunch of boards:** a sheaf of two crossed planes does not give volume.
4. **SUCK** tilts the rows, but the footage of the clip wave at the top is weak; the video was not viewed by the host.
5. **Small field with turnips** intact.

The second round of selection is not started: according to the rule of two circles, the reason for the first. What to suggest if the view is not accepted:
- edge of the band and near 10 m - stems geometry (near level), cards leave the mass and gave;
- top - a separate layer of ears with a wind tilt instead of the ends of the cards;
- soul is a sheaf of volume, 8–12 faces, not two planes.

**Budget.** Four Ryzen queues, about 20 minutes: the first one was lost due to repeated layer keys (script error), one failed to receive a window. Time frame did not measure: step 5 plan.

### Second round

2026-11-19, by the user Yes, ("second circle"). Set `crop-field-3`. The circle came from the causes of the first sample, not by the selection of numbers.

| Reason | Work completed |
|---|---|
| There are no separate stems at the edge of the strip: the wall is flat | last 90 see the stripes - not rows, but bundles 7–15 the stems with two crossed cards 7 on m² less to the edge part below, rare left in stubble |
| From above you can see the ends of "the cards: cooked roofing" | on top of each row five cards of the same ears, tilted on 42–68° in all directions |
| Bread is lighter and yellower than the concept | the spike and straw are darker and redder, the root is darker (0,36 vs 0,5) |
| A sheaf of two planes - a "bunch of boards" | sheaf - a body of eight faces from com to bandage and a fan of ears with three cards |
| Weak wave | wind of 1,4 recordings 1,0 |

Count: 2 505 additives, 57 thousand triangles for both sections (row - 34, beam - 16, crest — 324–432).

[ | was the first sample of | second round](shots/pilot-2-compare.jpg), [six-fold](shots/pilot-2-views.jpg); gust — `~/.local/share/gothic-ai/crop-fields/pilot-2/`.

**Outcome.**
- The edge of the strip became ragged, with individual stems and ears against a background of stubble; the straw block from the height of the eyes is no longer.
- The top of the field is ears, not the ends of cards; reddish: illuminated top `#89653a` (first sample `#8e7145`, target `#9a7a45`), stubble `#685c43`.
- The field is read from above by the same flaps.
- In the clip, the wall of bread moves: the average frame difference through 4 s - 12–16 from 255.

**Remaining work.**
1. **The squirrel is uneven in quality.** The volume is there, but some of the mustards body is read with a smooth cone: a straw strip from the picture is stretched around the body. I need my own body straw tile.
2. **The ears over rows are large when the camera is in the breads** ( `inside`): The lens card is blurred.
3. **The Earth Under Bread and Stubble – The Original Texture.** No furrow or row.
4. **Small field with turnips untouched; frame-price.**

**Second round budget:** one run, about 6 minutes of queue.

### Permeability

Rye, bundles and stubble stand without collision (`collision: none`): hero and NPC go through them like through grass; they do not respond to the wind, they only sway the wind. The squirrels are a barrier: with 2026-11-19, according to the user, they have `collision: mesh` (the engine knows only `none` for the layer addition `mesh`).  `crop-field-4` set: the arrangement is the same as that of `crop-field-3`, the difference is the collision of eight musters. The game is checked below.

### The emphasis on the mustard in play

[`crop-stook.bench`](../../../scripts/bench/crop-stook.bench),  `crop-field-4` set, one run on Ryzen: the hero runs 2,5 from 4 m to `crop-1-01154` crust and from the same place in three other courses. On the mustard he passed 3,4 m and stood at the sheaf; free courses - 7,1, 8,4 and 8,6 m. Suslon is a barrier.

### Frame price (step 5)

2026-11-19, by the user I ("accept, measure"). `PERF_ENV='JIVAT_GPU_PASSES=1' scripts/perf-content.sh crop-control crop-field-4 crops`:  [`perf-crops.bench`](../../../scripts/bench/perf-crops.bench) script, four pilot shots, noon, 8 from measurement to view, order A B B A with one application on one assembly. A – `crop-control`, a copy of the content from which the sample was collected (field as today, with bundles of the original); B — `crop-field-4`. Time - the entire frame interval, not one video card. Report: `.bench/perf-content-20261119T150420Z-70814/`, in storage `/mnt/shared/gothic-ai/perf-content-worktrees/runs/perf-content-20261119T150420Z-70814/`.

| Type | p50 today, ms | p50 sample, ms | Difference, Ms |
|---|---:|---:|---:|
| 1: edge | 8,11 | 7,74 | −0,37 |
| 2: with 15 m above | 8,64 | 8,29 | −0,35 |
| 3: rye | 7,85 | 7,69 | −0,17 |
| 4: stripe | 7,88 | 7,68 | −0,20 |
| four | 8,11 | 7,82 | −0,29 (−3,6 %) |

p95 four types: 9,35 → 8,76 ms (−6,3 %). The p50 spread between two repeats: 0,008 ms and 0,119 ms and B ms, that is, the difference is greater than the noise on three of the four species; in the form of 3, the A repeats diverge by 0,27 ms, and there is a difference in noise. Triangles per frame 1,59 million → 1,77 million (+177 thousand), drawing calls 126,7 → 130,2.

Conclusion: sample is no more expensive than the field as today, the step limit 5 (0,5 ms) is maintained. Why the frame became shorter with more triangles, not disassembled; probable reason - the layer removes from the field beams of the original `NW_NATURE_PLANT_03`, large transparent planes, but this is an assumption, it is not checked by the aisles of the video card.

What the meter doesn't say is, both Lobart sites -- 1,2 thousand m² and 2,5 thousand. Field Onar is eight times larger (9,8 thousand m², by same count around 20 thousand items 465 thousands of triangles) and the price of such arrangement with individual objects this measurement does not cover: it must be removed on the first field of Onar to the rest.

## Field Onara

2026-11-19, by the user Yes, (the"Onara field").  `crop-field-5`: Lobart field as in `crop-field-4` (write to record) and north onara field, two sites 2 954 and 3 130 m², point `578.1,-75.3` and `639.3,-76.4`.

What's changed in the assembler, [`crop_field_set.py`](../../../scripts/content/crop_field_set.py):
- the field is searched in 80 m from the point, not in 45 m: the area of Onara 55 × 68 m;
- strips up to twelve, not up to five: the width of the strip remains about 6,5 m, on the site there are eight of them;
- the groups of rows of the original `NW_NATURE_GREAT_WEED_XGROUP` are also removed from the field (Onar has 9 removed), like coupes `NW_NATURE_PLANT_03`.

Score: 11 874 subject and 264 thousand triangles at 6,1 thousand m²; of which the 46 of the coils are. Menhirs, dolmens and points of work of peasants stand as they were: around points and objects rye is not put.

![Field Onara on top: today and with bread](shots/onar-pair.jpg)

![Four types: along the stubble strip, against the wall of rye, from the corner, with 30 m](shots/onar-views.jpg)

Footage: [`crop-onar.bench`](../../../scripts/bench/crop-onar.bench), full — `~/.local/share/gothic-ai/crop-fields/onar-1/`.

**What do you see.** The field is read by strips of rye, stubble and arable land with mustards, from the height of the eyes between the walls of rye there is a passage along the stubble. From above the stripes on a long stretch are straight, as in a ruler: the wave of the edge in 0,7 m at a length of 68 m is not visible. Suslon near - smooth cones (known from the pilot). The Earth Under the Breads – The Original Texture.

### Price on Onara Field

`PERF_ENV='JIVAT_GPU_PASSES=1' scripts/perf-content.sh crop-control crop-field-5 crops-onar`,  [`perf-crops-onar.bench`](../../../scripts/bench/perf-crops-onar.bench) script, order A B B A, p50 frame as a whole, the average of two repetitions. Report: `.bench/perf-content-20261119T163751Z-35819/`, in storage `/mnt/shared/gothic-ai/perf-content-worktrees/runs/perf-content-20261119T163751Z-35819/`.

| Type | Tonight, ms | Bread, ms | Difference, Ms |
|---|---:|---:|---:|
| 1: south end, chamber in bread | 7,42 | 7,50 | +0,08 |
| 2: with 15 m above the western edge | 7,23 | 7,21 | −0,02 |
| 3: rye | 7,45 | 7,56 | +0,10 |
| 4: from the top east edge, the whole field in the frame | 8,25 | 8,30 | +0,06 |
| four | 7,49 | 7,56 | +0,07 (+1,0 %) |

p95: 8,73 → 8,72 ms.  p50 spread between 0,09 and 0,08 ms repeats: difference in noise, test bench verdict "- in noise". Triangles for 1,11 → 1,27 million. The limit of 0,5 ms is sustained with a margin and on a large field; arrangement of individual objects (12 thousand on the field) the frame does not lengthen. Cameras of 1, 3 and 4 rose in the rye or directly above it: for the price it is the worst case of overlap, for the species they are not suitable, the view is filmed by a separate scenario.

Not measurable: loading the world and memory with 14 thousand layer additions; onara, Sekob and Akil south field not delivered.

## Living field

2026-11-19, the question of the user: why the field looks dead and what to do about it — [research](alive.md). Six reasons; four are treated with content (land stripes in its way, the spread of rye, arrangement, mustards and traces of work, two are)treated with small edits of the engine (wind wave with light, shadowing of the depth of the wall). No tests yet.

2026-11-20: step circle A on the north field of Onara — [came out](alive.md#7-step-a-what-happened). His land stripes (ridges, litter), three tones and different heights of rye, bending stripes, unpressed strip with cart and sheaves, weeds. View awaits the user's words; price not withdrawn.

2026-11-20: step circle B – anchor of `field` foliage in the engine: [came out](alive.md#8-step-b-what-happened). The depth of the rye wall has shaded; wave is weak (5–11 % brightness), the reason is disassembled, the third circle is waiting for the user's word.

## User questions

1. **Image.** Harvesting in stripes as described, or solid standing breads? — **Harvesting in stripes** (user, 2026-11-19).
2. **Game.** Standing bread hides enemy below 1,3 m. The stripes leave predators in the open. Is it enough or should the bread be lower?
3. **Pilot.** Start with Lobart Field, as suggested, or immediately from Onar Fields?

## Budget

One run of the test bench, 6 frames, about 5 minutes of queue Ryzen. Time is not the limit.

Price measurement and focus in the curly (2026-11-19): two runs, about 26 minutes Ryzen together with build - 6 minutes, 20 minutes price (four launches of A B B A). The 8 minutes were promised: the evaluation did not include the assembly of the test bench and the order of the A B B A.

Onara field (2026-11-19): four runs  23 minutes Ryzen — 16 minutes price (A B B A) 5 minutes footage two runs per minute fell: the `bench.sh` scenario does not go ( `perf` teams need to assemble the price test bench). It was promised about 30 minutes.

2026-11-20: top-view — [analysis and technology](top.md). From above, rye is read with a grille and shingles: the plane of the cards. Three concepts of the view from above; the small-strand test didn't make a difference. The choice of technology (colos geometry, shells, distant view in the ground) awaits the user's word.
