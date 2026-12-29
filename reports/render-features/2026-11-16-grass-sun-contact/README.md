# Sun on the grass: shadows of grass with a screen beam

Status: Research and First Circle, 2026-11-16. View received by user via clips 2026-11-16.

Continuation [contact shadow measurement](../2026-11-15-night-interiors/README.md#3-step-measurement-of-contact-shadows). From his conclusion remained one point – "the Sun on the grass": grass grass does not obscure the ground at the root, nor each other.

## Summary

- **Reason.** The grass is not drawn in shadow maps or in the scene of rays. The ground under the grass darkens the multiplier of material without shape, the blade of grass itself is darker at the root in its length. There is no shadow from a particular blade of grass.
- **Like life.** The shadow of a blade of grass is long in its height in the sun in 45° and four times longer in the evening; squishy at the root and blurred already half a meter away. In the thick grass in the sun remains from ten to half of the earth.
- **Like others.** Grass in the shadow maps try not to draw, and the fine shadow is taken with a short beam along the depth buffer: contact shadows Unreal, on-screen shadows Bend Studio in the image Days Gone.
- **Approach.** Short beam to the sun on the depth buffer for illuminated pixels near the camera. The shadow casts only a pixel of a blade of grass: everything else is already in the shadow map.

## What you see now

Measuring 2026-11-15, RTX 3080, 2560×1440, hero in the meadow ([sheet](../2026-11-15-night-interiors/contact-grass.jpg)):

- the grasses are on the flatly lit ground, there is no shadow from them at noon or at low sun;
- the shadow of the hero and the trees falls on the grass - this is a map of shadows;
- the ground under the standing grass is darker at 28 % (`GrassGroundShade`), from 10 to 24 m this dimming descends to distant view.

## Real-world appearance

Numbers – calculation, not measurement by photography. They set the order.

**Length of shadow.** Grass h high at e sun height casts shadow long h / tg e.

| Height of the sun | Length of shadow | Grass 20 cm |
|---|---|---|
| 60° (midsummer) | 0,58 h | 12 cm |
| 45° | 1,0 h | 20 cm |
| 30° | 1,7 h | 35 cm |
| 15° (evening) | 3,7 h | 75 cm |

**Sharpness.** Sun – disc in 0,53°, penumbra of a width of 0,9 % of the distance from blade of grass to the ground. The root has a sharp shadow; shadow of a blade of grass with a width of 0,5 cm loses the core in 54 cm from it, the width of 1,3 cm - in 1,4 m. It is no longer a shadow, but a general darkness.

**Share of illuminated land.** According to Behr-Lambert law for canopy: the share of land in the sun is equal to exp(−0,5 · L / sin e), where L is the area of leaves above the unit of land area.

| grass | 60° | 30° |
|---|---|---|
| rare, L = 1 | 56 % | 37 % |
| common, L = 2 | 32 % | 14 % |
| thick, L = 4 | 10 % | 2 % |

Hence the view: at noon the ground between the blades of grass is spotty, in the evening almost all in the shade, and only the upper parts of the blades of grass are illuminated.

## How other projects solve this

- **Unreal.** Epic with virtual shadow maps, contact shadows are no longer needed for sharp contact; they are not in the cards that they are drawn ([documentation VSM](https://dev.epicgames.com/documentation/unreal-engine/virtual-shadow-maps-in-unreal-engine?lang=en-US)). On the Epic forum for grass, it is advised to turn off the dynamic shadow and turn on the contact: grass in shadow maps is expensive, because it swings and the cache of pages for it does not work ([discussion](https://forums.unrealengine.com/t/relationship-between-virtual-shadow-map-and-contact-shadow/1838586)). This is the opinion of the forum participants, not frozen.
- **Bend Studio, Days Gone.** Screen shadows complement shadow maps with fine detail; Days Gone — the first game where the technique is applied to the light of the sun, the code of the example is laid out ([article Bend](https://www.bendstudio.com/blog/inside-bend-screen-space-shadows/)). No sample number and price on the page.
- **Ghost of Tsushima.** "Procedural Grass in Ghost of Tsushima" ([GDC Vault](https://gdcvault.com/play/1027214/contactUs)) report – grass grasses geometry, as we have here. About the shadow of grass the source could not read: retellings speak of screen shadows for small detail, it is not checked.
- **Traps Common to Screen Shadows.** The shadow disappears when what casts it is closed or has gone over the edge of the screen. A thin object thinner than the pitch of a beam makes noise. The buffer has no depth thickness: behind the near object, the beam either sees a solid wall, or nothing. Double shadow where the object is already in the shadow map.

## Our engine's capabilities

- **Grass** (`shader/grass/grass.vert`, `grass.frag`): geometry with a width of 1,3 cm at the root, turns wide to the eye, in the G buffer carries a bit of a sheet without a bit of an alpha test (`isGBufGrass`). Main herb 10–30 cm, buds up to 50 cm.
- **The grass ring** (`graphics/grass/grassfield.cpp`): full density up to 8 m from the camera, further blades are smaller and they are wider, to 40 m they are not.
- **Sunshine** (`shader/lighting/direct_light.frag`): one full screen pass, shadow from a virtual map. The grass shadow takes on the plane of its normal.
- **Screen beam of lamps** (`shader/lighting/lamp_contact.glsl`, [step 4](../2026-11-15-night-interiors/README.md)): same reception at lamps, accepted by the user. Noise on the pixel and frame smooths out TAA.
- **Gap:** the sun has no such ray, there is no blade of grass in the shadow maps.
- **Size of a blade of grass on screen.** V 1440p pixel 3 m from the camera, about 0,3 see  1,3 cm blade occupies a 4 pixel at the root and 1 at the tip. In 8 m, one and a half pixels at the root. Next, the screen beam will not distinguish the blade of grass.

## Approach

For an illuminated pixel no further than 9 m from the camera, a 30 cm-long beam to the sun along a depth buffer, up to 12 steps, thicker at the beginning (`shader/grass/grass_contact.glsl`).

- **Only a blade of grass casts a shadow.** The hit is considered if the pixel in the path of the beam is a blade of grass. Earth, stone, hero already in the map of shadows and the second time do not darken.
- **Accepts everything.** Earth, another blade of grass, the hero's boot, a stone in the grass.
- **Thickness of 4 cm.** A grass that is closer to the eye than a beam, larger than a 4 cm, stands in front of the beam, not in its path.
- **Your plane doesn't count.** The grass illuminated from behind lies in the path of its own beam: the depth in the 1,5 cm band at the plane of the receiver itself is not considered a hit.
- **Shadow is not black:** grass grass passes some light, the ray removes 85 % of the sun.
- **Range.** From 6 to 9 m, the shadow fades: then the blade of grass is thinner than a pixel, and for it the darkening of the ground under the grass works.
- **Without grass in the frame, the beam does not count.** The `VF_GRASS_CONTACT` flag is placed on the frame after the field of grass has drawn something.

Switch: `[INTERNAL] grassContact=0`, `JIVAT_GRASS_CONTACT=0|1` stronger.  Metal is off by default: the price of Mac is not measured.

## Acceptance

- **Eye, according to clips "without the | beam with a beam":** the hero stands and walks in the meadow at noon, in the morning and in the evening, the wind is game. Stop frames - only sheets with a difference.
- **Number fences:**
  - the average brightness of meadow species varies by no more than 5 %: the meadow view is accepted by the user;
  - the frame without grass (market) does not change;
  - no pixels are getting brighter;
  - price 1440p on RTX 3080 - within 0,5 ms on meadow and 0 without grass in frame.
- **What to watch on the move:** shadows flickering in the wind, noise at thin tips, shadow that disappears at the edge of the screen and behind the hero, a strip at 6–9 m, where the beam ends.

## First round: what happened

RTX 3080, 2560×1440, [`tools/grass-contact.bench`](tools/grass-contact.bench) two rounds, without a beam (`JIVAT_GRASS_CONTACT=0`) and with it. Leafs: left without a beam, in the middle with it, on the right the difference ×4 ([`tools/grass_contact_sheets.py`](tools/grass_contact_sheets.py)).

### What do you see

| Type | What's added |
|---|---|
| Feet in the grass at noon | on the ground between the grasses short dark strokes of shadows; grasses in the depth of the hemstone are darker than the front |
| Same side of the sun | shadows most: the ground at the roots and the lower parts of grass |
| In the evening, sun after grass | the grass has not changed, the ground between them is darker |
| Morning, camera by the ground along the grass | shadow grass-root; further 6 nothing |
| Noon game camera | the meadow is slightly more contrasted near the hero; common |
| Market | nothing's changed |

![Feet at noon](grass-contact-noon-feet-0.jpg)

![Side of the sun](grass-contact-noon-feet-120.jpg)

![It's evening](grass-contact-late-feet-240.jpg)

![Morning, by the ground](grass-contact-morning-low.jpg)

![Gaming camera](grass-contact-noon-game.jpg)

![Market](grass-contact-market-feet.jpg)

### Fences

| Fence | Goal | It's out |
|---|---|---|
| grassland | within 5 % |  −1,5…−1,7 %, general view −4,1 %; **high-footed −3,4…−7,0 %** — above the target on two of the three |
| grass-cut | change | market 0,0 % |
| it doesn't get brighter | no pixel | up to 0,13 % of the frame is brighter on 16 levels and higher |
| price | up to 0,5 ms in the meadow, 0 without grass | sun passage +0,02…+0,11 ms into the meadow; grassless 0 |

In the evening and in the morning, the frame with the beam is on average brighter by 1–3 %, while no pixel has become noticeably brighter: this is how the eye adapts to the darkened frame. On the red background of the sheet "in the evening" is her.

### Cost

RTX 3080, 2560×1440,  `meadow` test bench `scripts/perf.sh` with working content, four runs interspersed (with, without, without, with), the average of two.

| Type | Sun's passing without a c, ms | All the video card without a c, ms |
|---|---|---|
| view-1, thickest | 0,35 → 0,45 | 5,15 → 5,29 |
| view-2 | 0,46 → 0,57 | 5,80 → 5,87 |
| view-3, grassland | 0,50 → 0,52 | 6,13 → 6,13 |
| view-4 | 0,45 → 0,54 | 6,43 → 6,48 |

The frame time is the same within noise (7,4–7,6 ms). Without a set of grass (places `market`, `forest`, `meadow` without content), the passage of the sun has not changed: 0,27–0,45 ms in both runs.

### What's on the go

- **The grass has shaded itself.** In the first shot, a blade of grass illuminated from behind darkened with a hatch: its own curved surface fell into the path of the beam. The band "its own plane" is extended, and the blade of grass does not count hits on the first 3 cm. After the editing of grass in the evening do not change.
- ** SSH connection to Ryzen breaks after 60 seconds** (2026-11-16). The runs went through the `ssh` wrapper with keepalive; settings have not changed.

### Acceptance

The user took the form of 2026-11-16 on the clips "without a | beam with a beam": the hero stands and walks in the meadow at noon, in the morning and in the evening ([`tools/grass-contact-clips.bench`](tools/grass-contact-clips.bench), gluing — `../2026-11-15-night-interiors/tools/lamp_contact_clips.py --prefix grass-contact-`). The beam remains on by default; the darkening of the earth under the grass (`GrassGroundShade`) has not changed.

### Not done or tested

- ** `late-walk` clip weak:** after turning the camera looks at the tree, the grass in the frame is little.
- **The brightness of large species at the feet went beyond the fence.** The earth under the grass is already darkened by a shapeless multiplier (`GrassGroundShade`), the beam darkens it a second time. To weaken the multiplier where the beam works is a possible second circle; the view of the meadow is accepted by the user, so without his word the multiplier is not touched.
- **The long shadows of the evening do not work out:**  30 cm, the shadow of a blade of grass at low sun in life up to 75 cm.
- **Flickering in the wind** look clip-wise; numberless.
- **Mac untested:** on Metal beam is off by default.

## Checkerboard in the shadows (#2070, 2026-12-28)

**What was wrong.** Without TAA the shaded ground and blades were covered with one-pixel dots. The ray walks in steps of 3 px from a start that differs per pixel, and a blade is often 1–2 px wide: one pixel's ray lands on the blade, its neighbour's steps over it, and each hit is all or nothing. TAA averaged the dots away on a still frame.

**What changed.** `grassContactQuad` in `shader/grass/grass_contact.glsl` gives each pixel the mean of the rays in its 2×2 pixel quad, read through fine derivatives. The four starts of a quad are different, so the mean samples the path more densely with no extra ray. Only traced pixels of the same surface take part (a blade does not mix with the ground, nor near with far). The length, step and darkness of the ray are the accepted ones.

A shorter step was not taken: it costs rays on every pixel and leaves the hit all or nothing.

**Pitfall.** `even.x ? dFdxFine(v) : -dFdxFine(v)` compiled to a branch with the derivative inside, where it is undefined, and it came out as zero: the first build changed nothing. The derivative is now taken before the choice.

![Without TAA before and after, with TAA before and after](grass-contact-quad.jpg)

Rows: feet at noon, late sun. Columns: TAA off before and after, TAA on before and after. Crops of 200×200 px from 800×600 frames, enlarged.

RTX 3080, one build with a temporary switch, 800×600. The dots are measured as the mean one-pixel checkerboard component of brightness in the area the change touches; it also contains the detail of the grass itself, so it does not reach zero.

| View | Dots, TAA off | Frame brightness, TAA off | Dots, TAA on | Frame brightness, TAA on |
|---|---|---|---|---|
| noon, feet 0° | 6.13 → 3.88 (−37 %) | +0.60 % | −3 % | +0.64 % |
| noon, feet 120° | 6.38 → 4.25 (−33 %) | +0.65 % | −3 % | +0.41 % |
| noon, low camera | 5.86 → 4.20 (−28 %) | +0.21 % | −2 % | −0.05 % |
| noon, game camera | 1.74 → 1.62 (−7 %) | −0.06 % | 0 % | −0.05 % |
| late sun, feet 240° | 7.35 → 4.66 (−37 %) | +0.19 % | −4 % | −0.01 % |

**Cost.** Same build, TAA off, 800×600 (the stand's window over SSH), order new, old, old, new, about 1,570 frames per view and run, median GPU time of the sun pass (`DirectSunLight-VSM`), mean of two runs.

| View | Before, ms | After, ms | Difference |
|---|---|---|---|
| meadow, view-1 | 0.0809 | 0.0819 | +0.001 |
| feet in the grass | 0.0988 | 0.0998 | +0.001 |

The difference is one step of the GPU timer and less than the spread of the repeats (up to 0.003 ms). 1440p was not measured; scaled by the pixel count it would be about 0.01 ms, against the accepted limit of 0.5 ms for the whole ray.

**Limits.** At a quad's scale the shadow edge is up to 2 px coarser. Checked on still frames, not in motion or on Metal, where the ray is off by default.
