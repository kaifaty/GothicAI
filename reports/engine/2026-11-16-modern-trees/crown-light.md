# The light of the crown: the plan and what was built

Date: 2026-11-17. Task 3 [tree-engine](engine-plan.md). The target is a spruce with 5 m is readable in volume: outside light paws, inside dark mass. Prior to this task, the needles in the depth of the crown were illuminated in the same way as outside, and the spruce looked like a set of flat pictures. Two circles of edits of spruce itself (PR 1488, 1505) rested on the engine light;  2026-11-17 user chose this path.

 1–2 sections written before the code: standard and measurement of the frame without light crown.  3 section – the way it is built.  4 section – files, numbers, frame pairs and limitations.

**Outcome.** S 5 m 2 at noon the crown is read in volume: the outer needles are brighter than the deep in the 2,1 and 3,3 median times (was 0,9 and 1,5). The bottom of the crown is not blackened. With 30, spruce is darker at 18–20 %, but not darker than the original fir. The light of the sky and lamps works, but weak: 3–6 % of the sky, weak glow of the feet before the fire. Without rays, the crown depth is almost black.

## 1. Reference: how the crown of spruce is illuminated

**The light that comes to the crown.** [Daylight, Wikipedia](https://en.wikipedia.org/wiki/Daylight): direct sun at clear noon - 100 000–120 000 lc shadow under a clear sky - about 20 000 lc, cloudy noon - 1 000–2 000 lc. A paw in the sun receives 5–6 times more light than a paw in the shade of the same spruce. On a cloudy day, there is no direct light, only one sky remains.

**How much light goes into the depths.** Light in the crown decreases according to the Behr-Lambert law (Monsi and Saeki): `I = I0·exp(−k·L)`, where `L` is the area of needles above a point per unit area of land, `k ≈ 0,5` for conifers. The spruce has all the crown – `L` from 3 to 8. Half a crown (`L` = 1,5–4) transmits 47–14 % of scattered light, all of which is — 22–2 %. The measurements under the canopy agree with this order:

- [Leuchner, Hertel, Menzel 2011](https://portal.fis.tum.de/en/publications/spatial-variability-of-photosynthetically-active-radiation-in-eur/) (Agric. For. Meteorol. 151(9)): in the shadow crown of the beech and near the ground the median of light is less than 1 % of the light above the canopy; conical crown spruce misses more in high sun.
- The adolescent spruce lives at 2–32 % of the light of the open place.
- Marková, Kubásek 2013 (Acta Univ. Agric. Silvic. Mendel. Brun. 61(1)): on a cloudy day, the canopy of spruce passes a much larger fraction of the light than on a clear one.

Score for single spruce (inference from these numbers, not direct measurement): the needles at the trunk receive **10–30 % scatter-light**, that is, in the shade and on an overcast day it is darker than the outer in **3–10 once** in brightness. In sRGB, this is in 1,6–2,8 times. Against the outer paw in the midday sun, the depth is darker 20–50 times - in the photo almost black. On a cloudy day, the gap is closer to the lower bound, 3–5 times.

**Paws against the sun.** The needles barely shine through. [Lukeš and others. 2013](https://cris.vtt.fi/en/publications/optical-properties-of-leaves-and-needles-for-boreal-tree-species-/) (Remote Sensing Letters 4(7), doi 10.1080/2150704X.2013.782112): the pine trees and the squirrels are much lower than the squirrels. [Hovi etc. 2017](https://www.silvafennica.fi/article/7753) (Silva Fennica 51(4)): in visible light, the needles absorb almost everything, the young needles are lighter in green. Therefore, the paws ate against the sun - a dark silhouette with a narrow light border along the edge, where the needles are rare. It doesn't glow through like a maple leaf. The exact numbers of needle transmission in open sources could not be found; the recording of spruce carries `translucency` 0,35, and this task does not change it.

**The plan was spruce** ([spruce](../../content/2026-11-trees/fir/README.md)) says the same in color: average `#161d22`, illuminated edges of the paws `#3a472e`, deep shadow in the crown `#0c1115`. Shadow is darker than average in 2,2 times in brightness, edges are lighter than shadow in 11 times.

**Target for the frame.** In the shade, the outer needles are brighter than the deep ones in 2,5–4 times in brightness (the lower half of the standard). We no longer take it for two reasons: "the depth" of channel A, seen from the outside through a rare crown, is not the deepest point, and the frame of the game should not fall into black. The median of the deep needles is no darker than `#0c1115`, that is `(12, 17, 21)`.

## 2. What's wrong with the current shot

 `fir-probe-4` Set, `fir-probe.bench` script, noon, 2560×1440, Ryzen.  `JIVAT_CROWN_LIGHT=mask` mode paints the crown pixels by the openness of A, and this mask divides the frame without the crown light into three classes: depth (A < 1/3), middle, outer needles (A ≥ 2/3). The brightness is linear Rec. 709; "shadow" - 25 percentile class, "sun" - 90-th.

With rays (GI) as in the test environment:

| Type | Share of depth/outer | Median depth, sRGB | Median outdoors, sRGB | Outer ÷ depth: shadow | median | sunshine |
|---|---|---|---|---|---|---|
| 30 m | 27 % / 56 % | `(40, 51, 50)` | `(36, 46, 47)` | 0,74 | 0,84 | 0,97 |
| 5 m | 17 % / 63 % | `(43, 53, 47)` | `(41, 50, 45)` | 0,64 | 0,91 | 1,03 |
| 2 m | 20 % / 59 % | `(39, 49, 44)` | `(49, 60, 49)` | 1,20 | 1,50 | 1,13 |
| paw, 3 m | 43 % / 33 % | `(55, 67, 49)` | `(61, 73, 53)` | 0,77 | 1,20 | 1,06 |

Without rays (`JIVAT_RT=0`), the whole frame is darker:

| Type | Median depth, sRGB | Median outdoors, sRGB | Outer ÷ depth: shadow | median | sunshine |
|---|---|---|---|---|---|
| 30 m | `(27, 34, 33)` | `(25, 31, 32)` | 0,79 | 0,87 | 1,00 |
| 5 m | `(20, 24, 22)` | `(19, 23, 21)` | 0,79 | 0,95 | 1,05 |
| 2 m | `(15, 18, 17)` | `(17, 21, 18)` | 1,09 | 1,23 | 1,13 |
| paw, 3 m | `(18, 22, 18)` | `(20, 24, 18)` | 0,93 | 1,14 | 1,06 |

1. **The depth is not darker than the outer needles.** The 0,6–1,5 ratio at the standard 3–10. With 5 m and 30 m, the deep needles in the shade are even lighter than the outside: the outer paws hang and face normal downwards, towards the dark ground.
2. **GI doesn't help.**  GI samples are in increments from 25 cm and the crown is not shaded from the inside: with and without rays, the relationship is the same.
3. **There is no difference in the sun and there should not be much:** 0,97–1,13. The sunspot in the depth of the crown is real, it is missed by the gaps between the paws, and the shadows from cards to cards (VSM, rays) are already considered to be.
4. **With 30 m, the middle of the silhouette is depth.** The feet facing the camera are visible from the end and almost nothing is covered; and you can see through them the needles at the trunk. Shading of the depth will darken the middle of the far spruce more than the near spruce.

The needles themselves ate in the frame lighter than the idea: a median on a mask with 5 m `(42, 52, 46)` with an average design `(22, 29, 34)`. Numbers of spruce notes (`(22, 29, 36)` with 5 m) are taken by rectangle, into which the dark forest falls behind the lumens of the crown.

## 3. Approach

The section describes what is built. The idea before the code was already: the shadowing of the crown extinguished only scattered light, and the sun and lamps remained shadows from card to card. The first run showed that it was not enough; why - in the section 4.

**What does Channel A read.** A basket of wood material (`"foliage": {"anchor": "tree"}`, bark and needles) gets bit `BK_CROWN`. The top shader of such a basket puts A in the length of the normal: `нормаль · (0,5 + 0,5·A)`. It's the shadow of the eye; all readers of the standard standardize it. The pixel shader of the G buffer takes out the length of **openness** and makes it **crown-shade**: `0,25 + 0,75·открытость`. The bottom of 0,25 - within the standard 10–30 %.

Norms of different directions between the tops are shorter: the trunk of ten faces - on 5 %. Therefore, the top tenth of A reads as complete openness (`открытость = A / 0,9`, no more than 1): a round mesh with A = 1 does not darken.

**Where it's written.** In the alpha ORM G buffer, and the pixel gets a bit of crown – a free zero bit of clues in the `gbufDiffuse.a`. G-buffer doesn't grow. Alpha ORM has a material larger than 0,5, and below one it already encodes the fraction of glow: `1 − 0,49·доля`. The shadowing of the crown is driven by the same code (`1 − 0,49·(1 − затенение)`), and the crown bit says that this number is shading, not glowing. Step of code — 0,4 %. Primary A = 1 alpha is equal to one, like any material of its own. AO (`gbufOrm.r`) cards remain AO cards.

Two rules from this:

- wood material with a glow (`emissive` greater than zero) crown is not considered: the number in alpha is one;
- material without its cards (alpha ORM is not greater than 0,5) crown is not considered: alpha has nowhere to carry shading.

**What it does.** All pixel light: each passage of light multiplies its total by shading.

| Consequence | Location |
|---|---|
| The sun, its glare and lumen | `direct_light.frag` |
| The lamps, their glare and (lumen new) | `light.frag` |
| Sky, constant addition, reflection of the sky and the sky is (not a new)light GI | `ambient_light.frag` |
| Scattered light from surfs multiplied by shading from G buffer | `ambient_light.frag`, variant `SURFEL_GI` |
|  GI samples, reflections and lumen of (samples new) | `rt/probe_ambient.frag` |

Scattered light formulas – like on `main`: AO maps still extinguish only the sky.

**Why does shading take the sun too.** Light in the needles decreases along the Bere - Lambert for any ray, straight too: the needles at the trunk of the sun comes in rare spots. Shadows of the engine from card to card do not give this: there are few cards in the crown, and the depth receives as much sun as the outer paw (section 4). Shading is the average fraction of light that reaches this depth; sunspots in the depths remain where they were left by shadows, but are four times darker.

**The light of the sky through the leaf.** Before this task, only the sun passed through the leaf: `foliageThrough()` gives a share of the `translucency · cos⁴` angle between the look and the direction of the sun, it goes out where normal is already facing the sun. The sky is the same source, smeared on the hemisphere. The integral of this petal in the hemispheric field behind the sheet is equal to 0,4 from the illumination of the site facing from the eye (`∫cos⁴ = 2π/5` vs `∫cos = π`). Therefore, the pixel of the crown with a fraction of the lumen receives an additive:

`альбедо · оттенок просвета · translucency · 0,4 · E(−взгляд) · гашение`, then-shading.

- `E(−взгляд)` — illumination from the side opposite to the eye: without GI - sky (under AO map) and constant addition in this direction, with GI - the same samples read in this direction;
- quenching is like the sun: where the normal card is facing from the eye, the usual diffused light has already calculated this flow;
- the shade is the same as the sun (`FoliageThroughTint`).

 `translucency` 0,35 is up to 14 % of the illumination of the back side. This is according to the standard: needles almost do not shine through.

**The light of the lamps through the sheet.** Same `foliageThrough()` petal with direction to the lamp instead of the sun, under the lamp shadow, with the same hue. The leaf facing the lamp ceases to be black from the side of the eye if the eye looks at the lamp through it. The lamp shadow for such a pixel is sought from the side of the lamp, as the sun; short screen shadow of the lamp for him is not considered - the beam goes beyond the card itself.

**What's not changing.**

- Material without `"anchor": "tree"` does not receive either a basket bit or a pixel bit: `line` beams, grass, everything else is drawn as if it were a pixel `main`.
- Mesh without `COLOR_0` carries A = 1: shading equals one, alpha ORM - the former. From `main`, such wood material differs only in the lumen of the sky and lamps.
- Base format and print: shaders, basket and flag rule; loaders don't touch. No new recording field is needed - the lumen force is taken from `translucency`.
- Switch one: `JIVAT_CROWN_LIGHT=0` ( `[INTERNAL] crownLight=0`)key, by the "rule on by default". Without it, the `BK_CROWN` bit is not put and the frame is equal `main`. The light of the crown turns off and with the light of the living foliage (`JIVAT_FOLIAGE=0|wind`).

**Acceptance.** Couples of frames "off | on" the same scenario at noon, one run at dusk, night by fire. Mask: ratio of outer needles to deep needles against the target 2,5–4, median depth is not darker than `(12, 17, 21)`, spruce with 30 m against the original fir in the same frame. Eyes: is the crown readable with a volume of 5 m and 2 m, is not the bottom of the crown blackened.

## 4. What's built and what's come out

### Files

| File | What's in it |
|---|---|
| `Jivat/common/graphics/crownlight.h` | flag and its modes, method numbers and the same rule on the processor - for the test |
| `Jivat/shader/lighting/crown_light.glsl` | openness from the length of the normal, shading, petal of the sky, the color of the mask |
| `Jivat/shader/common.glsl` | krone bit, the shading code in alpha ORM and its reading (`gbufCrownShade`); crown is not glowing |
| `Jivat/shader/materials/vertex_process.glsl`, `main.frag` | A in length normal; recording of shading or mask in a G buffer |
| `Jivat/shader/lighting/direct_light.frag`, `light.frag`, `ambient_light.frag`, `rt/probe_ambient.frag` | slurring and lighting in four passages of light |
| `Jivat/common/graphics/drawbuckets.*`, `sceneglobals.*`, `shader/scene.glsl`, `common/settings.cpp` |  `BK_CROWN` basket bit, `VF_CROWN_MASK` frame bit, key `crownLight` |
| `Jivat/tests/foliage_tree_test.h` | `crownLightMaths` in `gothic-material-texture-test` |
| `Jivat/tests/crown_light_test.h` | `gothic-material-texture-test --crown-light` draws a triangle through the shader of the material and the passage `SURFEL_GI` |
| `scripts/tests/test_crown_light.py` | compares the GLSL constants with the C++ reference to rounding in the G buffer |
| `scripts/bench/crown-light.bench`, [`crown-light-lamp.json`](crown-light-lamp.json) | dusk and night by fire; fire-layer |

Numbers: shading bottom 0,25; openness 0,9; petal 0,4; alpha code 0,49 is the same as the glow. The test on the processor checks the parsing of the flag, who is considered the crown, the path A through the length of the normal and through eight bits of alpha, A = 1 unchanged and the boundaries of the sky petal. No new field of record.

### First run and correction of the method

The first run was on the plan: shading multiplied by AO maps and extinguished only scattered light. The ratio of the outer needles to the deep ones on the median has almost not moved 0,84 → 0,90 s 30 m 0,91 → 1,00 s 5 m 1,50 → 1,72 s 2 m.

The reason is the fraction of scattered light. At noon, it gives the crown pixel a linear brightness of 0,003–0,005, and the deep needle median 0,03: the rest is the sun. Shadows from card to card do not darken the depth: depth and outer needles receive the same sun (ratio on the 90 percentile 0,97–1,13 from the section 2). Dimming a tenth of the world is useless.

The method is changed once: shading takes all the light of the pixel and goes to alpha ORM. The bottom of 0,25 was not picked up after that. Down below, second run.

### Noon, with the rays

 `fir-probe-4` set, `fir-probe.bench`, 2560×1440, Ryzen script, one run each. Classes - on the mask of the noon run `JIVAT_CROWN_LIGHT=mask`. Media class, sRGB:

| Type | Crona: off → on | Depth: off → on | Outer: off → on |
|---|---|---|---|
| 30 m | `(38, 49, 49)` → `(31, 40, 44)` | `(40, 51, 50)` → `(24, 33, 41)` | `(36, 46, 47)` → `(36, 46, 47)` |
| 5 m | `(42, 52, 46)` → `(35, 44, 42)` | `(43, 53, 47)` → `(26, 33, 38)` | `(41, 50, 45)` → `(41, 51, 45)` |
| 2 m | `(44, 55, 47)` → `(38, 48, 45)` | `(39, 49, 44)` → `(24, 32, 37)` | `(49, 60, 49)` → `(51, 63, 52)` |
| paw, 3 m | `(59, 71, 51)` → `(38, 47, 38)` | `(55, 67, 49)` → `(29, 36, 33)` | `(61, 73, 53)` → `(59, 71, 52)` |

External needles ÷ deep in linear brightness, off → on:

| Type | Shadow (25 percentile) | median | The sun (90-) |
|---|---|---|---|
| 30 m | 0,74 → 1,35 | 0,84 → 1,76 | 0,97 → 2,31 |
| 5 m | 0,64 → 1,20 | 0,91 → 2,07 | 1,03 → 2,90 |
| 2 m | 1,20 → 2,03 | 1,50 → 3,29 | 1,13 → 3,34 |
| paw, 3 m | 0,77 → 1,50 | 1,20 → 3,55 | 1,06 → 3,32 |

- **Goal 2,5–4** reached with 2 m and on paw on the median and in the sun, with 5 m - only in the sun (2,90; median 2,07), with 30 m not reached (1,76). In the shadows, the below-target ratio is everywhere (1,2–2,0): the outer paws hang normally to the dark ground, and their dark quarter is dark on its own.
- **The depth has not blackened.**  `(24–29, 32–36, 33–41)` depth median at the boundary `(12, 17, 21)`. The proportion of pixels of the crown is darker than the boundary: 0,0 % with 30 m, 5 m and 2 m, 2,5 % on the paw (without light of the crown 0,2 %). Lower third of the crown by median `(33, 42, 45)` with 30 m, `(35, 44, 40)` with 5 m `(34, 44, 40)` with 2 m.
- **The outer needles haven't changed**: shading doesn't touch her. With a 2 m, it is lighter on the 2–3 unit - the frame became darker, and the eye adaptation raised exposure.

The scorching of the sky (is the sky; they get a dark forest behind the)lumens, median / light 10 %:

| Type | Off | On |
|---|---|---|
| 30 m | `(26, 34, 42)` / `(67, 78, 65)` | `(22, 30, 40)` / `(64, 75, 65)` |
| 5 m | `(25, 33, 38)` / `(94, 105, 70)` | `(23, 30, 37)` / `(92, 103, 68)` |
| 5 uh, mid-crown | `(18, 25, 32)` / `(73, 86, 64)` | `(16, 22, 32)` / `(64, 76, 59)` |
| 2 m | `(30, 40, 44)` / `(113, 127, 83)` | `(29, 39, 43)` / `(113, 126, 82)` |
| paw, 3 m | `(25, 33, 37)` / `(157, 165, 85)` | `(22, 29, 35)` / `(153, 160, 80)` |

**A highlight reference with 5 m** —  10 % is not brighter than `(80, 92, 80)` at a median of about `(22–27, 30–35, 34–40)`. Median `(23, 30, 37)` within the. Light 10 % — `(92, 103, 68)`, above the benchmark for 12 and 11 in red and green, almost as if the crowns are without light: the lightest pixels are open paws in the sun, their shading does not affect the light. The landmark moved only in the middle of the crown: `(73, 86, 64)` → `(64, 76, 59)`.

**Spruce with 30 m against the original fir.** Our Eat Mask in `row`: Median `(30, 38, 40)` → `(24, 31, 37)`, Light 10 % `(52, 64, 57)` → `(47, 59, 55)`;  `far` — `(31, 40, 44)` → `(25, 33, 40)` and `(57, 70, 62)` → `(51, 64, 58)`. Spruce of the original in the frame `row`, rectangle: `(12, 17, 22)` and `(61, 71, 38)`. Our spruce darkened by 18–20 % on the median and remained lighter fir the original median. Comparison is rough: the forest behind it falls into the rectangle of the original. The bright spots of our fir tree are dimmer and bluer than the yellow-green sunspots on the fir trees of the original; and so it was without the light of the crown, the light of the crown took away another 5 units.

### No mesmerlets or rays

**`JIVAT_MS=0`**: numbers equal to running with mellets within a unit (relationships on the median 1,76 / 2,07 / 3,29 / 3,55).

**`JIVAT_RT=0`**: the frame is twice as dark as the `main` (section 2). External ÷ deep median: 0,87 → 1,66 s 30 m 0,95 → 1,63 s 5 m 1,23 → 1,96 s 2 m 1,14 → 2,17 on the paw. Crohn with 5 m: median `(19, 24, 22)` → `(16, 20, 20)`, light 10 % `(38, 45, 33)` → `(36, 43, 32)`.

Without rays, depth goes below the boundary: median `(13, 16, 17)` with 5 m, `(9, 12, 13)` with 2 m, `(11, 13, 12)` on the paw. The proportion of pixels of the crown is darker than `(12, 17, 21)`, off → on: 0,1 → 0,6 % with 30 m 26 → 37 % with 5 m 43 → 51 % with 2 m, 38 → 53 % on the paw. A third, half the crown, is dark and dark `main`; the crown light adds around 10 points.

### Twilight

There is no cloudy weather in the test environment: he has no weather team. Instead, it is twilight, 21:15 scenario `crown-light.bench`: the sun two degrees above the horizon behind the fir trees, the chamber side illuminates the sky.  21:45 's already night shot. Classes – on the noon mask from the same cameras: at night and at dusk the mask lights the scene, and the classes on it are incorrect.

| Type | External ÷ depth: median | 90-percentile | Median depth: off → on |
|---|---|---|---|
| 30 m | 1,02 → 1,30 | 0,98 → 1,35 | — |
| 5 m | 1,16 → 1,50 | 1,60 → 2,27 | `(26, 26, 21)` → `(21, 21, 19)` |
| 2 m | 1,25 → 1,62 | 1,46 → 2,20 | `(20, 20, 16)` → `(16, 16, 14)` |

Crohn with 5 m: `(27, 28, 22)` → `(25, 25, 21)`, outer needles `(28, 28, 22)` → `(27, 28, 22)`. Darker than the boundary – 0,0–0,1 % pixels. The depth with 2 m in brightness is at the border, the tone is warmer.

**The sky is barely visible.** The outer needles with crown light are brighter at 3–4 % on the 90 percentile and 5–6 % on the 99 mm. I can't see it in pairs of eyes. At noon, the increase cannot be separated from the eye adaptation.

### Night by the fire

Source is put by a layer of objects: [`crown-light-lamp.json`](crown-light-lamp.json) is placed in a `worlds/NEWWORLD/vobs.d/` copy of the set. It has a `FIRE_MEDIUM` flame and a 18 m radius of 5,6 m from the trunk of the second fir of a series.

- `lamp-near`, fir by the fire with 9,5 m from the trunk. Pixels illuminated by fire (with grass): median `(52, 45, 18)` → `(35, 31, 13)`, light 10 % `(165, 145, 51)` → `(160, 140, 49)`. The ratio "on ÷ off" in brightness 0,26 on 10- The percentile 0,76 on the median 1,00 on 90-. The illuminated outer paws remained as they were, the depth under the fire is darker four times.
- `lamp-through`, foot-paw. The rectangle of paws before fire: median `(11, 11, 11)` → `(26, 27, 13)`, light 10 % `(67, 59, 27)` → `(81, 81, 28)`. Where the black silhouette is without the light of the crown, a weak green glow appeared.
- `lamp-far`, same spruce with 25 m: light 10 % of the pixels illuminated by fire - 0,79 from the previous.

The flame hangs in the air above the grass: the layer puts the emitter without brazier. It doesn't affect the measurement of the crown.

### Pairs and eye evaluation

Steam sheet "off | on": [`shots/crown-light-pairs.jpg`](shots/crown-light-pairs.jpg). Top-down lines: noon with 5 m, 2 m, 30 m and row of oils; twilight with 5 m and 2 m; night by fire and paws against fire; noon with 5 m without rays.

![Couples "off | on"](shots/crown-light-pairs.jpg)

- **With 5 m and 2 m at noon, the crown is read in volume.** Light paws stand in front of a dark blue-green mass, tiers separated from each other. Without the light of the crown is a flat field of identical shoots. The escape itself remained a flat picture: the light of the crown does not cure this.
- ** 30 m** mid-silhouette darker, edges lighter. The spruce is darker than it was, but not darker than the original oil in the same frame; the lights are more stained than they are.
- **The bottom of the crown is not blackened** radiantly. The crown core at the barrel with 5 m is dark blue, about `(17–22, 24–28, 33–38)`, above the boundary.
- **Twilight**: depth is slightly darker, the volume is read weakly - the contrast in the frame is low by itself.
- **Night**: lighted paws at a dark depth are read in volume; lamplight.
- **No rays** depth blackish. A frame without rays of dark and on `main`.

### Time frame

Rough assessment: lockstep step between magazine marks, one run each, test bench noise. Noon: off 16,2 ms average (13,1–28,1 by species), including 14,6 ms (12,1–18,3); without 13,2 versus 10,8 ms; twilight and Nights scenario 15,15 vs 15,24 ms. The difference is within the noise of the test bench, the price of the light of the crown was not found.

### Limitations

-  GI rays and reflections see a crown without A: the light reflected by the crown on neighboring objects does not darken.
- Shading is a mean depth, not a shadow: it does not know which side of the light is from. The depth from the sun and from the shadow darkens equally.
- Without rays (`JIVAT_RT=0`) the depth of the crown goes lower `(12, 17, 21)`.
- The sky is 3–6 % and cannot be seen by the eye; the light of the lamp is a weak glow of the feet before the fire.
- With 5 m and 30 m, the ratio is below the 2,5–4 target, at dusk — 1,3–1,6.
- The material of wood with glow and material without its cards crown are not considered.
- The top tenth part of A reads as full openness.
- Mask mode is only true in daylight neutral.
- Cloudy weather not removed: the test bench has no weather team. On Mac (Metal) footage not filmed.

### What to change in spruce if necessary

The generator ate this task did not touch, and it is not necessary to change it for light. Two places where data, not light, is the next thing to decide:

- **Mid-silhouette with 30 m.** The legs facing the camera are visible from the end, through them you can see the needles at the trunk, and the middle of the far spruce darkens more than the edges. If this interferes, openness should be considered not by distance from the axis, but by how much needles close the point outside.
- **Dim glare against the original fir.** It's the color of the paw satin, not the light.

### How to reproduce

`gothic-material-texture-test --crown-light` it works with Vulkan without game data. It sets three alpha vertex values (0, 114 and 255), reads the crown bit and ORM alpha from the G buffer, and compares scattered light to the open edge. At `JIVAT_FOLIAGE=wind`, even the top with zero alpha gets full light.

```
SET=$HOME/.local/share/gothic-ai/remaster/trees-fir/fir-probe-4
JIVAT_CONTENT=$SET TEMPEST_WINDOW_SIZE=2560x1440 BENCH_HOST=ryzen scripts/bench.sh fir-probe <папка>
```

The pair is the second run with `JIVAT_CROWN_LIGHT=0`; classes - third, with `JIVAT_CROWN_LIGHT=mask`: depth red, middle green, outer needles blue, purple bark. Twilight and Night – `scripts/bench.sh crown-light <папка>` on a copy of a [`crown-light-lamp.json`](crown-light-lamp.json) set `worlds/NEWWORLD/vobs.d/`; pair, too.

## 5. Noon in a dense forest (24.12.2026)

**Goal.** 1024 voxel spruces at the original spacing of 6.6 m were almost black at noon, inside the forest and on the run through it. A path traced frame showed that the sun and the shadows were right and the scattered light was missing.

**Causes.**

- GI rays saw a crown as solid cubes of 32 cm. The needles cover about 23 % of such a cell, so the rays met several times more wood than there is.
- The light of the probes was then multiplied by the baked shade of the crown (`COLOR_0` A, down to a quarter). The rays had already met that shade, so it was counted twice.
- The eye stopped at its ceiling of +2.5 EV. See [the ceiling raised to 4](../../render-features/2026-11-08-rt-revisit/step-2-shade.md#ceiling-of-the-eye-raised-to-4-24122026).

**What was built.** Every voxel of the root pages becomes a closed octahedron around the centre of its needles (`ClusterVoxels::appendVoxelTuftsToGraph`). A convex body of random orientation covers a quarter of its surface, so the radius is `voxel · sqrt(share / sqrt(3))`, where `share` is what the needles cover. The mean colour of the brick travels in the first texture coordinate. The faces are one-sided with their fronts outwards by the engine's rule (the cross product of the edges opposes the normal): a ray from outside stops at the near side and meets the sun there, and a ray or a probe that starts inside a body leaves it. Voxels without surfaces stay full cells with the colour of their cluster. A submesh that mixes voxels and triangles keeps its texture. The baked shade is no longer applied to the light of the probes on such a tree (`BK2_CROWN_RAYS`; the lowest bit of the shade's code in the ORM alpha carries it to the light pass). Trees without voxels, mixed submeshes and trees out of the ray scene keep it, and so do the sun, lamps and the sky without GI.

**Median brightness of the frame**, 0 to 1, 2560×1440, noon:

| View | Before | After, with the ceiling of 4 |
|---|---:|---:|
| inside the forest | 0.047 | 0.143 |
| inside, the other way | 0.025 | 0.136 |
| thicket, the game's camera | 0.000 | 0.031 |
| edge | 0.255 | 0.255 |

At the old ceiling of 2.5 a first version of the crown rays gave 0.073, 0.046 and 0.008 in the three dark views, so both parts are needed.

**The screen gets its probes first.** A dense forest used up all 65 536 places of the probe pool, on `main` too. Probes that only light the hits of other probes take each other's light every few frames, so none of them aged out, and a pixel without a probe shows the open sky. The double shade hid it; without it, teal patches covered up to 5.5 % of a frame on the run through the thicket. Now hits get no new probes near the limit, and over it a random share of the probes no pixel takes is freed (`balanceHits`, `dropOffscreen` in `probe_aux.comp`). The standing views hold about 51 to 57 thousand probes, and the patches are back to 0.01 % of the frame, as before. While running, 440 to 470 probes a frame are freed and about as many traced anew.

**Cost.** Frame time p50 of two runs each on an RTX 3080, without and with the crown rays: inside 21.3/21.5 and 21.5/22.0 ms, running 22.1/22.4 and 21.9/22.6 ms, from 30 m 14.3/14.4 and 14.4/14.7 ms. The difference is within the spread of the runs.

**In motion.** Lockstep clips of 5 s, old light against new. Flicker is half the second difference of the luminance in time, taken relative to the mean brightness of the clip, because a brighter frame flickers more in absolute numbers.

| Clip | Mean brightness | Flicker, absolute (of 255) | Flicker, relative |
|---|---:|---:|---:|
| standing inside the forest | 0.120 → 0.230 | 2.69 → 3.19 | 8.8 % → 5.4 % |
| running through it | 0.014 → 0.070 | 1.98 → 4.58 | 54.6 % → 25.5 % |
| edge | 0.240 → 0.241 | 0.23 → 0.23 | 0.4 % → 0.4 % |

Clips of the market, a walk through the city, a house by day and by night, and the harbour have the same brightness and flicker before and after.

**Limitations.**

- The run through the forest is still dark: the eye sits at its ceiling of 4. The thicket stays very dark: it lacks about 8 to 10 EV.
- Boxes with their own colour and one-sided faces alone did not help (0.044 inside); the density did.
- Not run on Metal, AMD or Intel.

`JIVAT_RT_CROWN=0` returns the old rays and the double shade.
