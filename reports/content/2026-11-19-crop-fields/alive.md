# The Living Field: Why Bread Looks Dead and What to Do About It

Date: 2026-11-19. A study without code and without runs, on the user's question: How to make the view of "fields more alive and real with our approach, and whether it is possible to do so, and whether it is possible to do so.". Basis - [pilot Lobart](shots/pilot-2-views.jpg) and [field](shots/onar-views.jpg) frames accepted by [concept](concepts/lobart-eye-1.jpg), code for wind and foliage light. [Main article](README.md).

## Summary

- **Maybe.** The method - rows and bundles of cards with a layer of objects - life does not interfere. Six causes make a dead field, and five of them lie not in the bread, but around them: the earth, the light in the mass, the monotony, the arrangement of the ruler, the lack of movement and traces of work.
- **Four of the six causes are treated with content**, without engine edits: land, variety, arrangement, mustards and traces of work.
- **Two require small engine edits:** the wind wave is not visible now because the wind moves the tops, and normal and light does not change; the wall of rye is flat in the light, because the shade of the depth is only in the trees.
- **Limit of method:** half a meter from the camera, the card remains a card, and the stems do not respond to the stems going through the rye. The second is treated with a separate engine editing, the first is not.

## 1. What's dead in the shot

My staffing analysis; the user's eye is not checked.

| № | What do you see | Reason | What heals |
|---|---|---|---|
| 1 | **Earth is a grey blurry photograph.** The stubble stands on a motley gray-purple earth, arable land from the stubble earth does not differ. In the concept of arable land dark brown with clods and furrows, under the stubble - straw litter | original 2002 texture stretched under the camera; flat-length | content |
| 2 | **The wall of rye is bright from top to bottom.** No depth, top and wall of the same tone. In the concept of the bottom of the wall is dark, the ears glow | normal cards on 70 % look upwards (`NORMAL_UP`) to make the field glow with one surface; no depth shading | partial content, engine |
| 3 | **Rye is one tone and one height.** The top is flat like a sheared hedge; spots, stained places, no weeds | three cards of a row of the same color, one height, one material | content |
| 4 | **Stripes on a ruler, block angles straight.** Top field - barcode; edge of row visible step in 1,5 m | strips of equal width with straight boundaries; row straight-line | content |
| 5 | **The field stands.** The rows are tilted, but the wave at the top is not readable; hero-like rye doesn't respond; no dust, no insects, no birds | the wind does not change the (light below, section 4); no response to the body; there are no particles in the field | engine, content |
| 6 | **Harvest without reapers.** Souls are smooth cones of one shape; no sheaves on the ground, rolls, abandoned sickle, carts | squirrel - body with a stretched strip of picture; no work items | content |

Colors are not in one family: red rye, gray-green stubble, purple earth. In the concept, the whole field is in a warm straw range, only dark arable land.

## 2. Reference

| What | Number | Source |
|---|---|---|
| The wave stain on the breads | 15–20 stem heights: at 1,5 m it is 22–30 m | [Py, de Langre, Moulia, JFM 2006](https://yakari.polytechnique.fr/Django-pub/documents/py2006rp-1pp.pdf), with reference to barley measurements |
| Wave speed | 1,8 wind speed at the top of bread (wheat, Finnigan 1979) | there |
| Rocking frequency | coincides with the stem's own frequency; example of 1,05 Hz at a height of 0,69 m (culture found not named) | [Finnigan 1979](https://ui.adsabs.harvard.edu/abs/1979BoLMe..16..181F/abstract), [Dupont etc., JFM 2010](https://yakari.polytechnique.fr/Django-pub/documents/duponts2010rp-1pp.pdf) |
| What the wave is | not by shifting the stems, but by changing the light: the inclined ears reflect differently, a bright spot runs along the field | knowledge, the source of the number was not found |
| Old-fashioned rye | genetically significantly more diverse than current varieties - the field is uneven in height and tone | [iScience 2025](https://doaj.org/article/20c4b3ede1b646d2adf19a9d0d026592) |
| Weeds of the medieval field | cornflower and navel are "very characteristic," doll; cornflower and fire rye - companions of winter | [ScARF](https://scarf.scot/regional/pkarf/9-palaeoenvironment-and-science/9-4-archaeobotany/9-4-7-medieval/), [Leiden](https://scholarlypublications.universiteitleiden.nl/access/item%3A2860234/download) |
| Strip shape | ridges and furrows, stripes slightly curved (reverse S from the harness reversal) | [Ridge and furrow](https://en.wikipedia.org/wiki/Ridge_and_furrow) |

Not found: the proportion of weeds in the field, the proportion of sloping places, the frequency of rocking is the rye height 1,5 m. Below are my work grades, not my measurements.

## 3. How other projects handle this

- **Wind three layers and tone from the place.** [The wheat field in UE4](https://80.lv/articles/creating-a-realistic-wheat-field-in-ue4): large ripples across the field, swinging plants, noise on the plant - the author added a third layer because the close plants "moved quite the same way.". The shade of the plant is taken from its place in the world. The furrows are made of earth material. Straw particles fly in the air, the shadows of bread move.
- **One wind for everything and light thickness.** Ghost of Tsushima: general wind from two-dimensional noise, lumen and shading are output from the grass so that the mass is read thick; pampas grass broomsticks - artists' models on top of procedural grass ([blog PlayStation](https://blog.playstation.com/?p=345372);  GDC 2021 Report Retellings Secondary).
- **Body response.** CryEngine (Kingdom Come)engine: the grass in 16 m cells bends with the wind, bushes and ferns are pushed by the player and NPC — [Touch Bending](https://cryengine.com/docs/static/engines/cryengine-3/categories/1114113/pages/1310750), [Merged Meshes](https://cryengine.com/docs/static/engines/cryengine-5/categories/23756816/pages/24285892).  Kingdom Come 2 fields are not the source of the original source.
- **Life is not just a plant.** In Horizon Zero Dawn, the "ecotope" of the place defines together plant species, their color, effects, sound and wildlife ([slides GDC 2017](https://www.guerrilla-games.com/media/News/Files/GDC2017_VanMuijden_GPUBasedProceduralPlacementInHorizonZeroDawn.pdf)).

The general conclusion: in others, the field is animated not by a more detailed spike, but by four things - a visible wave, a spread of tone and height, the earth of its material and the small things (around particles, shadows, weeds, objects).

## 4. Our engine's capabilities

| Need to | What's there | Gap |
|---|---|---|
| A wave visible to light | grass has: the impulse tilts the normal and brightens the tone (`GrassNormalLean`, `GrassLeanSheen`, [`grass_ground.glsl`](../../../Jivat/shader/grass/grass_ground.glsl)) | at the foliage-beam (`foliage`, anchor "line") the wind moves only the tops, the normal stands ([`vertex_process.glsl`](../../../Jivat/shader/materials/vertex_process.glsl), "The normal stays"). Rifle - 12,5 % of slope (`FoliageWaveSwing`), slope no more 17°. Wave length 24 m with the standard coincides |
| Dark depth of the wall | [crownlight](../../engine/2026-11-16-modern-trees/crown-light.md): shading by the openness of the color of the top, the spruce gave a contrast of twice | plug-in `"anchor": "tree"` (`crownlight.h`) |
| His land under the strip |  `ground` layers of earth and track `track` | the layer is tied to the texture of the original, not to the strip: arable land and stubble have one texture. Bypass content - its own mesh of land, laid on the relief |
| Stubble and weeds by geometry | grass system: grass blades to 60 cm, wind, lowering of objects | grass recording applies to the entire texture of `ACKER`, no strips are divided; grass-colour |
| Responding to the hero | — | no grass or foliage |
| Dust, midges, straws | layer `kind: emitter` particle-recorded | there are no particle records for the field; is there a suitable ready, I have not checked |
| The sound of the field | — | layer no-sound (`mesh`, `light`, `emitter`) |
| Dispersion of tone by subject | — | no color for layering; bypass - two or three materials of one atlas with different tone |

## 5. Impact measures

Impact: my HR score and benchmark, before the trial.

**Step A. Content, no engine, one lap on Onara's north field.**

1. **The land is in its own way.** The collector already knows the triangles of the field. He lays the relief of the tape of land on 2–3 cm above: arable land is dark, with ridges and clumps of real geometry (range 10–15 cm, step about 30 cm), stubble is straw litter. The edge of the ribbon is torn, with the transition to the meadow. This removes the cause of 1 and half the cause 4. Risk: twinkling of two surfaces in the distance and seam with the ground of the original - watch in the footage.
2. **Spread of rye.** Height spots 5–10 m (±15 cm), three tones of one satin (ripe, pale, green) spots, sloping spots on 3–5 % of the area in rows under 40–70°, rare bald spots. On the edge and spots inside - cornflower, navel, doll, thistle by the hedge: cards in the same satin.
3. **Placement.** Bands of different widths (5–9 m) with a slight bending, rows along the curve, not segments of the same length. One strip is not compressed to the end: the torn front of the harvest, behind it unbound rollers and sheaves on the ground, further the musters.
4. **Light in mass, which is possible without the engine.** Normal closer to their edge and at the wall (share "up" 0,4 instead of 0,7), the inner rows are darker with satin, the root is darker. Colors of stubble and earth - in the gamut of the concept.
5. **Souls and work.** Soul with straws in silhouette and its straw tile, three different slopes, one fallen sheaf. At the points of work - sickle, rake, jug, cart with sheaves of finished objects of the world.

Price: models and assembler - without a queue; shooting – 2 run, about 12 minutes Ryzen (frames and clip). Measurement of price – one run, about 16 minutes, after acceptance of the type.

**Step B. Small changes to the engine - shader code, does Claude.**

6. **Wave light.** Leave-beam: the slope normal in the wind and the lightening of the inclined, like the grass; for breads, ripples are larger (field of recording material). Acceptance - clip from the top point: a bright spot 20–30 m goes along the field.
7. **The depth of the wall.** Shading by the color of the top and for the anchor "line": root and inner rows in the shade, ears open.

Price: two runs, about 12 minutes; price measurement with step A.

**Step B. Responding to the hero** — the stems diverge in 60 cm from the body and converge after it. Need the position of the hero and close NPC in the top shader of the foliage. More than any other edits; do after A and B if the wave field still seems to be a scenery.

**I'm not suggesting now:** reapers with animation of harvest, the waning of bread by day, trampled footprints are the rules of the game, not the kind of; stems geometry in the near level - expensive, and the footage shows that the trouble is not in the spike.

## 6. Acceptance

View takes the user, a pair of "now | has become" from four shooting points Onar and the clip: 10 from the top point on the gust and 10 from the passage of the hero along the wall of rye. Stop frame movement not accepted.

If the circle of step A is not accepted, there is no second round of selection: first the reason.

## 7. Step A: What happened

2026-11-20, by the user Yes, ("step A").  `crop-field-7` set (outside git): Onara North Field only, two sections. Collector – [`crop_field_set.py`](../../../scripts/content/crop_field_set.py), numbers and maps of the circle – [`crop_field_life.py`](../../../scripts/content/crop_field_life.py), weed cards – in [`crop_cards.py`](../../../scripts/content/mesh3d/blender/crop_cards.py).

![Now | has become: along the stripes, against the wall of rye, from the corner, with 30 m](shots/alive-pairs.jpg)

![Unpressed strip with cart and sheaves; eye-wall](shots/alive-views.jpg)

**Work completed.**

- **Earth.** Each strip has its own mesh on 4 cm above the ground of the original: arable land - ridges by geometry (step 31 cm, height 12 cm), under the stubble - litter of cut straw, under the rye - earth. The earth is a layer of land, reduced to a dark brown; the bedding is drawn from numbers, the straw covers 27 % of the tiles. 67 pieces 127 thousands of triangles.
- **Rye.** Three tones of one atlas spots (ripe, pale, with greenery - three color cards, one layout), height spots 5–10 m (nearer to 30 cm), 13 spots (tilt 30–55°), 19 bald spots. The rows at the edge of the strip are illuminated more by their (normal "share up" 0,4).
- **Placement.** Bands 4,7–8,1 m, bending smooth S at 1,7–2,0 m, rows go in bending. In each section, one strip is not squeezed: a torn front, behind it rolls, lying sheaves, then the mustards.
- **Traces of work.** 55 lying sheaves, 16 rolls, original cart with sheaves on each site, rakes and sickles. The sheaf has a thinner body, and the cards go full length: the straw goes beyond the silhouette. The souslons stand tilted to 7°.
- **Weeds.** His atlas: cornflower, doll, navel, thistle - 699 bundles on the edges of rye, in bald spots and along the boundary.
- **Colour.** Rye, stubble and sheaves are brought together in one straw scale. In the first run, the rye went pink (removed saturation, and a shift to yellow was needed) - corrected in the second.

Score: 11 596 items and 351 thousand items triangles against 11 874 and 264 thousand in `crop-field-5` in the same areas.

**What you see on the footage.** Ranges of arable land and litter are read from the height of the eyes and from above, there is no gray-purple texture. From above the strips go arc and different widths. The wall of rye shows a depth and an uneven top.

**What didn't work or was not checked.**

- **The weeds in the footage are almost invisible**: thin stems and flowers in 2–4 cm are lost with 5 m. Need either a larger and thicker edge, or a close frame.
- **Clip of a gust** shot from the point where the frame is more stubble than rye: the waves on it are not visible. It's a matter of step B, but the clip point needs to be changed.
- **Sheaves in a cart** darker than those lying on the ground, triangles of shadows are visible on the bodies.
- **Spotted spots** near read like a crumpled rye, but from the height of the eyes at the edge of the stripe look sloppy.
- **Edge of the field** the sleeve is not straight; there is no sleeve.
- **Shimmering** two surfaces are not visible in the footage; I didn't look far away.
- **Price not withdrawn** — according to plan after taking the species, one run of about 16 minutes.

Shooting: [`crop-onar-alive.bench`](../../../scripts/bench/crop-onar-alive.bench), two runs on Ryzen, as promised. Full footage and clips (`gust`, `walk`) — `~/.local/share/gothic-ai/crop-fields/onar-alive-1/`.

## 8. Step B: What happened

2026-11-20, by the user let's ("go b").  `crop-field-9` set (outside git), same two Onar sites.

**What's done in the engine.**  `foliage` has a third anchor, `"anchor": "field"` has a row of bread fields:

- swings like a beam (`line`), but the ripples of two traveling waves on the slope are deeper: 0,6 + 0,4 instead of 0,875 + 0,125, the crest is the same, the boundaries of the mesh do not change;
- gets depth shading like a crown of spruce (`BK_CROWN`): openness of the alpha top `COLOR_0`. The collector cards carry it: at the root of the inner 0,1 series, at the edge of the 0,4 band, at the top 0,68–0,74;
- **light-wave:** where the rye lies (the crest of the wave, stronger in the gust), the normal top tilts against the wind (tangent to 0,5), and openness increases up to the (gust +0,32). It is considered in the place of the row, in the top shader ([`foliage_wind.glsl`](../../../Jivat/shader/materials/foliage_wind.glsl), `foliageFieldLight`).

Weeds remain at anchor `line`.  `gothic-material-texture-test` test on Ryzen passed (record with `field`, crown shadow for her).

![Step A | Step B: Wall of rye from the height of the eyes, at the wall of rye](shots/wave-pairs.jpg)

**What do you see.**

- **The depth of the wall is gone:** lower walls and inner rows in the shade, ears are lighter. You can see it on the couple.
- **The wave of light is weak.** The clip above the brightness of the rye changes by 5–11 % (the wool next to 1,5 %), and the band lightens and darkens almost all at once, and not a running spot. The second run, with the reinforced numbers, gave the same: 5–11 %.

**Why is the wave weak – analysis, without a third run.**

1. The light of the wave goes through the shadow of the crown, and it can only remove shading, not add light. Top rye open on 0,7, open reading trims top tenth (`CrownOpenTop` 0,9), floor shadow 0,25. Hence the calculation: the shadow of the top of 0,83 in the hollow and 1,0 on the crest of the gust, between the gusts 0,86–0,93. This is 8–17 % between the ridge and the hollow - as much and intentionally. The numbers were chosen timidly; this channel can only bring to 30 % by darkening the calm field by a third.
2. Rye stripes are narrow (5–8 m), and the length of the main wave 24 m: two ridges are placed on the band in 55 m, and the eye sees not a running spot, but a blinking.
3. The slope of normal at noon sun overhead almost does not change the light: the stubble with the same material — 1,5 %.

**What does this mean.** The wave needs its own channel of lightening, not a removed shadow (as `GrassLeanSheen` in grass: tone multiplier), and it should be checked on a solid field of rye and in low sun, not on narrow stripes at noon. This is the third circle — it usually starts with this analysis and the user's word, not with the selection of numbers.

Shooting: [`crop-onar-wave.bench`](../../../scripts/bench/crop-onar-wave.bench), two runs on Ryzen as promised; test and assembly – another application. Footage and clips (`gust-over`, `gust-wall`) — `~/.local/share/gothic-ai/crop-fields/onar-wave-1/`. The price of steps A and B is not withdrawn.
