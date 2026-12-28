# Shadow under GI: Why the Forest and Cave Are Black (12.11.2026)

 2 [tracing](README.md#steps) step, acceptance by clips "without GI | GI".  12.11.2026 user decision: rooms and nights with GI are good, the woods at noon and the cave in the afternoon are too dark – first to disassemble the darkness.

## Design intent

### Goal

Understand what the shadow darkness with GI is made of, and show the user on the frames what each correction path would give and what it costs. The purpose of the picture is as in life for the eye, which stands in this place: in the forest at noon the shadow is read, the rock and the ground are visible, the hero is not a silhouette; in the cave by day at the mouth is light, in the depths dark, but the walls are distinguishable. The cave at night and the depth of the cave should remain dark – this is the spirit of Gothic.

Receives the user on the frame sheets. Numbers-thresholds in parse: the numbers explain what the darkness is made of.

### What do we know

- **GI standard.** `gi_compare` on `main` `8e59d13aa`: `forest-1` 0,99, `forest-2` 1,01, `cave-day-1` 0,95, `cave-day-2` 0,98, `cave-night-1` 0,90 (GI medians/standard). Dark shadow is a property of light, exposure and tone curves shared by GI and the path tracer.
- **Without GI, shadow illuminates what is not in the standard** (`ambient_light.frag`, `luminance`): constant `scene.ambient` (`sky.cpp`: fraction of the sun, "tuneup" 0,3), plus normal irradiation of the sky × 0,8 **shieldless** – in the cave and under the crowns the sky shines like in the field, plus a night supplement `NightAmbient`. It's all multiplied by SSAO. With GI, the sky only comes where the rays reach, and there is no additive.
- **Exposure one on the whole stage and does not depend on the frame** (`sky_exposure.comp`): `lum = max(objLum·2,5; skyLum·1,5)`, `exposure = 1/(lum·1,25 + 1,5)`,  `objLum` is the brightness of the white area under the sun, sky and additive. A white area in the sun gets 0,32 to the curve of tones anywhere in the world: in the forest, in a cave, in a house. No eye habituation.
- **Lamps are specified via 1/exposure**: during the day, their brightness is multiplied so that on the screen they look the same (hence the 10⁶ in sample-store 2b-1). Changing the exposure from place to place will touch the lamps.
- **The tone curve is squeezing down** (`tonemapping.glsl`, `acesTonemap` — near Narkowicz): 0,02 → 0,0105, 0,01 → 0,0038, 0,005 → 0,0016. Below 0,02, it darkens 2–3 times stronger than the linear one, that is, it takes away from the deep shadow another 1–1,6 step. *Edit by experience: against the line through the 0,05 point, the bottom takes the 0,75 step at 0,02, 1,2 with 0,01, 1,6 with 0,005 and 1,7–1,8 with 0,002–0,003. The shadow of the cave lies at 0,003, the shadow of the forest at 0,0045.*
- **"Albedo" is not an albedo** (`textureAlbedo`): the texture color passes the inverse curve of the tones and is multiplied by 5 – paired to the 0,32 exposure. The texture of 0,2 (linear) gives ≈0,58, the texture of 0,5 — ≈1,3, more than one. It depends on the strength of the rebound; which way it draws the shadow, the measurement will show. *Editing by experience (Z5): the textures of the world are dark, around 0,2 in sRGBand the average "albedo" in the frames — 0,22–0,34; more than one – 0,3–3 % pixels. It's within the confines of life.*
- **Sun and sky**: `DirectSunLux` 128 000; sky-table of the atmosphere (`skyLUT`) × `GSunIntensity`. Commentary in `sky.cpp` names the target: Sun 70 000 LK, Sky 20 000 LK. What happens in practice, not measured. In 12:00 game time, the sun is ≈57° above the horizon.
- Night: in a miss of a beam to the sky is added `NightSky`; the nighttime exposure holds the component 1,5.

Pre-measurement (assessment check D1-Z3): the shadow in the 1/8–1/16 of the sun with the "albedo" 0,5 gives up to the 0,02–0,01 curve, after it - 25 and 12 from the 255. Under the crown (1/32) — 5 from 255. That's what "almost black is". *Edit by experience: with the 1/2,2 gamut, 0,02 and 0,01 games to the curve give 32 and 20 from the 255, 0,005 — 13, 0,003 — 10. Shadow of the forest with GI — 0,0045 to the curve and 12 from 255 on the screen, shadow of the cave – 0,0029 and 10; half the brightness of the forest shadow to the curve gives a veil of haze (section "Debriefing").*

### The standard of life

- Clear noon: Sun ≈100 000 lc, sky ≈20 000 lc on a horizontal platform (test "sun, 16" at Frostbite, [Moving Frostbite to PBR](https://www.slideshare.net/slideshow/moving-frostbite-to-physically-based-rendering/41070721)). Sky - 15–25 % of the sum.
- The rule of "sun, 16" for photographers: open shadow - on the 3 steps darker than the sun (1/8), deep shadow - on the 4 (1/16). Under the closed crowns, the ground reaches 1–5 % of the light of the open place: 4,5–6,5 step. These numbers are well-known, according to sources are not checked: check during analysis and correct.
  *Edit by sources: in the table "Sunny, 16" ([Wikipedia](https://en.wikipedia.org/wiki/Sunny_16_rule)) open shadow - f/4, that is, on the 4 stage is darker than the sun, and on the 3 stage (f/5,6) - solid cloudiness. Under the closed canopy: 1–2 % of the total sun in the untouched forest, on average 4,4 % (0,4–37 % by points) in the dense coniferous, 7–9 % under the canopy with a closed canopy 95 % (according to the found reports, the numbers by types of forest are not checked piece by piece: [1](https://www.fsl.orst.edu/rna/Documents/publications/Ashland%201970.%20Selective%20filtering%20of%20light.pdf), [2](https://www2.mdpi.com/1999-4907/2/4/984), [3](https://digitalcommons.lsu.edu/biosci_pubs/3047)). Total shadow in the forest - from −3,5 to −6,6 stage. The share of the sky 15–25 % at a clear noon the source did not verify: in energy units it is usually given 10–20 %, Frostbite in lux — 17 %.*
- The eye and camera get used to: in the forest and the cave, the exposition rises several steps, and the shadow is read, and the sunspots burn out. The sun exposure image "shows the" shadow of the dark, which is what the engine is doing now.

### How other projects handle this

- **Unreal Engine 5** ([autoexposure](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine)): exposure by histogram logarithm of the brightness of the frame (64 basket), the speed limits in EV100, the speed of addiction up and down separately, compensation for the exposure of the curve from the brightness of the (scene the dark place remains darker than the light, but not black). On top – local exposition (Local Exposure): shadows and lights are pressed within the limits set by the artist.
- **Frostbite**: physical units of light, camera exposure from EV100, solar "test, 16".
- **Curves of tones**:  ACES approximation from Narkowicz is known as the dark bottom; [Khronos PBR Neutral](https://gamedev.net/news/khronos-pbr-neutral-tone-mapper-released-for-true-to-life-color-rendering-of-3d-objects-r2733) linear in the bottom and middle, AgX (Blender 4) keeps the bottom softer.
- **Lumen and DDGI**: in rooms and caves, the light of the sky honestly obscures, and "too dark interiors" are a frequent complaint; they are treated with autoexposure, not supplementation. Supplement (minimum scattered light) is a cheap old technique, it is also worth it without us GI.
- Traps: The histogram on the frame flickers and "breathes" when turning to a light wall or sky; exposure affects everything that is specified in the screen units (lamps, particles, interface); full adaptation kills the difference between a light and dark place.

### Candidate reasons

| | Reason | What's being tested |
|---|---|---|
| P1 | no habituation: the exposition is exposed to the open sun and in the shade, and in the cave | Z1Oh1 |
| P2 | crooked | Z2Oh2 |
| P3 | sun-light | Z4Oh4 |
| P4 | "albedo" understates or overstates rebound | Z5Oh5 |
| P5 | the crowns in the scene of deaf rays: cover the sky stronger than the living | Z6 |
| P6 | without GI, the shadow was kept on the supplement and the sky without obscuring; there is no honest replacement | ,3, ,7, O6 |

### Measurements

 `gi-clips`: `forest-1`, `forest-2`, `cave-day-1`, `cave-day-2`, `hut-day-2`, `stable-day-1`, `cave-night-1`, Control — `market-day`. Options: without GI, GI, standard. Linear frame before exposure and tone curve.

- **Z1.** Scene exposure (number) and how many steps the average geometric brightness of the frame after exposure is below the gray point 0,18. Separately - the same on the lower half of the frame (ground).
- **Z2.** The proportion of pixels of a frame is below 0,02 and below 0,005 after exposure – where the curve darkens more than the linear curve.
- **Z3.** Shadow vs. Sun: the ratio of irradiation (light without albedo) of the shadowed earth to the illuminated in one frame, in steps, in three versions. Compare with life: −3 open shadow, −4,5…−6,5 under crowns.
- **Z4.** Sky vs. Sun on an open horizontal platform in 12:00: irradiation from the sky and from the sun, their relationship. Life: Sky 15–25 % of the sum.
- **Z5.** Average "albedo" after `textureAlbedo` on forest land, rock, cave walls, hut boards; the proportion of pixels with albedo is greater 1. Life: 0,1–0,25 earth, 0,2–0,25 grass, 0,2–0,4 stone, old tree 0,2–0,4.
- **Z6.** The proportion of the sample rays that reached the sky from points on the ground of the forest in the angles `forest-1/2`. Life: the lumens of a closed forest 5–20 %.
- **Z7.** What is shadow light without GI in the forest and cave: the proportion of a permanent supplement, the sky without obscurity and night supplementation.

### Experiences

| | Experience | Conditions | What will he tell |
|---|---|---|---|
| Oh1 | exposure by frame: average geometric brightness → gray point, the course is limited to +4 steps; three forces, the whole gap, 2/3, 1/2 | always | how many steps does addiction give and how does the forest and cave look like with it |
| Oh1′ | *experiential*: same exposure by frame, but to the level of the open sun - the average frame `market-day` with GI (−2,9 EV), not to 0,18. Oh1 "q 0,18"It also raises the market itself to 1,5–2,9 steps, the sun paving stones are burning out | always | adjustment that doesn’t change the open sun |
| Oh2 | same exposure, different tone curve: Khronos PBR Neutral, AgX and current with linear bottom below 0,05 | always | how much shadow returns the bottom of the curve without changing the exposure |
| Oh3 | Oh1 (2/3 rupture) + O2 (best of three on a sheet) | always | both. *On the main sheets -- O1' + O2Oh3 - on the lists of options* |
| Oh4 | sky × k to the share of life, in GI and in the standard | Z4 sliding down 15 percentage | how much does the sky give |
| Oh5 | albedo × k to average of life, in the standard | Z5 it's more than a life away from life 1,5 once | how much does it bounce |
| Oh6 | the light of the sky is the lowest of the lights, and the light of the sky is the lowest of the earth7 so that the shadow of the forest can be seen −4 stage | always | cheap way "as without GI" - for comparison with honest |

Oh1 and2 Counting linear frames outside the game. Oh4ROYO6 change the light: debugging assembly.

### Ways of correction (for evaluation, not for branch)

- **K1 - eye habituation.** Exposition at the camera location. Two sources: histogram of the frame (as UE; flickering on turns) or the average irradiation of samples around the camera (we have already calculated, it does not depend on the look). Limitation of course, speed of addiction, incomplete compensation. Question - lamps and particles specified via 1/exposure.
- **K2 - tone curve** linearly.
- **K3 sky**: level out.
- **K4 - albedo**: bring forth `textureAlbedo` real-life.
- **K5 supplement**: minimum scattered light in samples.

For everyone: what gives in the frame, the price, what changes in the rest of the frame, the risks. There is no constant selection: the value is from measurements, life or other people’s silences.

## Analysis: done

12.11.2026, `main` `0315d13fc`, Ryzen, RTX 3080, 2560×1440. Footage without hero, NPC and particles (`view hide animated morph pfx`, like `-bare` in `gi-clips`), without TAA and a Blom. Data — `/mnt/shared/gothic-ai/gi-shade/2026-11-12/`:
- `exp` —  `gishade-debug.patch` debugging build (not included in the branch), `shade-{off,gi,pt}.bench` scripts, parsing scripts, `measures.json`, `exps.json`, `README.md`;
- `lin/{off,gi,pt}` — line-frame;
- `sheets` — leaflet.

### Measurement method

Debugging builds a linear frame up to the tone curve while the camera is standing and writes it in `.npy`: 1280×720, float32, already multiplied by exposure. Nearby she writes the albedo `textureAlbedo`, the normal and depth of the G buffer and the number of the scene: exposure, sun, additive, the irradiation table of the sky and the integral of the sky over an open horizontal area. Recalculation of the frame to the screen coincided with the PNG game to 0,0007 on the median.

 `gidbg` switches lights in the game, all angles are shot in one run:

| Run | Footage |
|---|---|
| without GI (`JIVAT_RT=0`) | `a` light; `b` only direct light from the first hit |
| GI (`-rt 1 -gi 1`) | `a`, `b`; `c` — the sky is full of (light and no light); `d` — the sky is only (visible the black rays are rays); `e` — sky without obscurity (sample 0) |
| standard (traceer, `-gi 0`) | `a`, `b`, `c` like GI; `nf` — hazeless |

Experiments O1ROYO4 and6 Counting these frames outside the game: the light is linear by source so "sky x k"This is it. `a + (k−1)·c` with the exposition recalculated by `sky_exposure.comp`.and — `a + f·e`.

**Veil of haze.** In the shadow, the frame "only direct light" is not black: it has 0,0020–0,0027 to the curve in all day angles. The meaning is independent of albedo and depth and equally in the forest, hut and cave. This is scattering in the haze (`drawFog`, Table `fogLut3D`): the reference frame without the haze is darker by exactly this value (0,0022 in the shadow of the forest). Therefore, the irradiation of the shadow below is considered as `(a − b) / экспозиция / альбедо`, without a veil. Masks: Earth is normal upwards 0,7; solar earth is direct light more than one-half of the sun in an open area; shadow – `b` no higher than 1,3 veil level.

### Measurements

Average geometric and proportions - by frame `a` to the curve, at Z1 - the whole frame and the lower half. Z3 - median irradiation of the shaded earth against the open horizontal platform (sun + sky, without GI and there's an) additive in the steps. "Screen" is the median of the shadow on the screen 255.

| Racource | Z1 without GI | Z1 GI | Z1 standard | Z2 without GI, % <0,02 / <0,005 | Z2 GI | Z2 standard | Z3 without GI | Z3 GI | Z3 standard | screen-screen GI | screen GI | standard-screen | veil GI | Z6 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `forest-1` | −3,8 / −4,0 | −4,8 / −5,2 | −4,7 / −5,2 | 84 / 4 | 90 / 52 | 89 / 49 | −2,7 | −4,6 | −4,6 | 22 | 12 | 13 | 49 % | 0,20 |
| `forest-2` | −3,6 / −4,0 | −4,5 / −5,2 | −4,4 / −5,2 | 72 / 8 | 80 / 44 | 79 / 40 | −2,6 | −4,5 | −4,7 | 21 | 12 | 12 | 50 % | 0,21 |
| `cave-day-1` | −3,7 / −3,3 | −4,9 / −4,5 | −4,9 / −4,5 | 74 / 8 | 87 / 65 | 86 / 61 | −2,6 | −6,4 | −6,5 | 23 | 10 | 10 | 76 % | 0,01 |
| `cave-day-2` | −3,8 / −3,6 | −5,0 / −4,8 | −5,0 / −4,9 | 76 / 10 | 93 / 57 | 92 / 57 | −2,6 | −6,4 | −6,5 | 21 | 10 | 10 | 78 % | 0,01 |
| `hut-day-2` | −3,8 / −3,6 | −4,1 / −4,1 | −4,1 / −4,1 | 71 / 10 | 80 / 18 | 80 / 20 | −2,8 | −4,3 | −4,4 | 20 | 13 | 13 | 45 % | 0,03 |
| `stable-day-1` | −3,8 / −4,0 | −4,4 / −4,8 | −4,5 / −4,9 | 78 / 5 | 85 / 30 | 85 / 36 | −2,9 | −5,0 | −5,6 | 19 | 12 | 11 | 56 % | 0,00 |
| `cave-night-1` | −5,0 / −4,2 | −6,9 / −5,9 | −7,2 / −6,1 | 87 / 47 | 90 / 79 | 89 / 79 | — | — | — | — | — | — | — | — |
| `market-day` | −2,8 / −2,0 | −2,9 / −2,3 | −2,9 / −2,3 | 50 / 4 | 52 / 5 | 51 / 5 | −2,7 | −3,7 | −3,8 | 27 | 19 | 18 | 32 % | 0,29 |

- **Z1exposure.** In the afternoon, she is alone in all angles and variants: 7,75·10⁻⁶. It is set by the branch `objLum` of the formula: sun / π 35 700, additive 2 190, sky 3 410. The sky is not up, but horizontally (+z): `sky_exposure.comp` reads the texel (2,1). At night, the 0,657 exposition holds it together 1,5. The Open Sun (`market-day`) lies on −2,9 EV from the gray, this is the game's frame key during the day. Forest with GI on 1,5–1,9 steps below market, cave on 2,0–2,1, hut on 1,2, stable on 1,5.
- **Z2.**  GI below 0,005 to curve – 44–52 % forest frame and 57–65 % cave, without GI — 4–10 %.
- **Z3.** Without GI, the shadow is everywhere on the −2,6…−2,9 step from the open area, in the cave as in the forest. With GI and the shadow of the forest −4,5…−4,7,  −6,4…−6,5 Cave, −5,0…−5,6 Stable, Market −3,7…−3,8. Against the sunshine of the same frame, the same numbers ±0,1 in the forest and in the market. Life: Open shadow −4 for "Sunny, 16", forest −3,5…−6,6 (edited in "Etalon from Life").
- **Z4sky against sun** open-air 12:00. The sun is standing 57°. The sun/π gives 30 090, the sky gives 5 170 (the integral of the atmospheric table coincided with the irradiation table +y: 5 165). Sky - **14,7 %** sum, in luxes ≈94 500 and ≈16 250. Life — 15–25 %.
- **Z5"albedo"** `textureAlbedo`, middle: 0,22–0,23 Forest (land 0,22–0,24), 0,25 Cave (walls 0,25–0,27),  0,24 hut (0,29 floor, 0,21 walls), 0,24 stable, 0,34 (market paving stones 0,38). More than one – 0,3–3,1 % pixels. Life: 0,1–0,4. There is no difference more than 1,5 times.
- **Z6, sky-light.** Share of irradiation of the sky, which reaches the pixel through samples, against the sky without obscurity (`d/e`, weighed by cosine), median over the shaded earth: 0,20–0,21 forest, 0,29 market, 0,01 cave, 0,03 hut, stable 0. Life: the lumens of a closed forest 5–20 %.
- **What is the light of shadow with GI** (medians, without veils:)in the forest 66–68 % is visible sky, 2–4 % is rebound sky, 27–32 % is rebound sun. In the cave, hut and stable 83–100 % - rebound of the sun, visible sky 0–16 %.
- **Z7light without shadow GI.** Day for the ground (normal up): `scene.ambient` 2 190 — 35 %, sky without shielding × 0,8 — 4 120, 65 %, night supplement - 0,04, zero. For the wall: 44 % / 56 %. SSAO leaving 0,92 in the forest and cave and 0,78–0,80 in the hut and stable.  `scene.ambient` = 0 night shadow without GI at 89 % `NightAmbient`. All of this is the same in the field, under the crowns and in the depths of the cave.

### Experiences

On the screen is the median of the shadowed earth from 255 at the same exposure and curve, unless otherwise stated. The meaning of the experiments is taken this way:
- Oh1′ - the key of the market with GI, −2,9 EV;
- Oh2 - formulae Khronos PBR Neutral and AgX ("Minimal AgX", Blender 4 base), ACES with straight line through point 0,05;
- Oh4 - sky x 1,45before 20 % of the sum, mid-point 15–25 % of life;
- Oh6 supplement 0,144 skyless. This is the fraction at which the median shadow of both forest angles is out on the −4 step.

| Racource | GI | Oh1 ½ | Oh1 ⅔ | Oh1 whole | Oh1′ | Oh2 ACES linear | Oh2 Neutral | Oh2 AgX | Oh3 (Oh1 ⅔ + linear) | Oh1' + O2 | Oh4 GI | Oh4 standard | Oh6 | standard | move1 ½ / ⅔ /all / oh1′, EV |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `forest-1` | 12 | 37 | 55 | 80 | 29 | 21 | 10 | 13 | 57 | 38 | 13 | 13 | 14 | 13 | +2,4 / +3,2 / +4,0 / +1,9 |
| `forest-2` | 12 | 34 | 48 | 80 | 24 | 21 | 10 | 13 | 53 | 34 | 13 | 13 | 14 | 12 | +2,2 / +3,0 / +4,0 / +1,5 |
| `cave-day-1` | 10 | 27 | 41 | 58 | 22 | 17 | 8 | 9 | 47 | 32 | 10 | 10 | 12 | 10 | +2,5 / +3,3 / +4,0 / +2,0 |
| `cave-day-2` | 10 | 29 | 43 | 61 | 24 | 17 | 8 | 9 | 49 | 33 | 10 | 10 | 12 | 10 | +2,5 / +3,3 / +4,0 / +2,1 |
| `hut-day-2` | 13 | 34 | 47 | 87 | 23 | 22 | 8 | 14 | 52 | 32 | 14 | 13 | 15 | 13 | +2,1 / +2,8 / +4,0 / +1,2 |
| `stable-day-1` | 12 | 30 | 43 | 73 | 21 | 19 | 6 | 11 | 49 | 31 | 11 | 11 | 13 | 11 | +2,2 / +2,9 / +4,0 / +1,5 |
| `market-day` | 19 | 37 | 47 | 75 | 19 | 28 | 13 | 22 | 52 | 28 | 20 | 20 | 21 | 18 | +1,5 / +1,9 / +2,9 / 0 |

`cave-night-1`: Oh1 frame up +3,5…+4,0 EVand1With the day key, also on +4,0. The cave becomes lit at night (leaf `shade-o1o2-cave-night-1.jpg`). Oh2 with a linear bottom, it raises it little, it remains dark.

- **Oh1 Oh1′.** Getting used to is the most important thing. Oh1 "q 0,18"The market is also increasing in every way (+1,5…+2,9 EV): sunny places are burning out, it's a change of view of the whole game. Oh1The market does not touch the key of the open sun. He lifts the forest on the 1,5–1,9 steps, the cave on the 2,0–2,1, the shadow on the screen becomes 24–29 and 22–24 from 255 vs. 21–23 without GI. The mouth of the cave remains the brightest place, the depth is darker than it. WO1 a great force appears veil of haze - gray-blue veil over the shadow (leafs `shade-o1o2-*`).
- **Oh2.** The best of the three ACES linearly bottomed: shadow 17–22 from 255 instead 10–13. This is a +1,6…+1,8 step at the bottom at the same exposure. PBR Neutral shadow darkens: "its sock" at the bottom (`x − 6,25x²`) cuts 0,003 to 6–10 from the bottom 255. AgX the bottom is almost equal to the current curve.
- **Oh3 and1' + O2.** Oh1 squat linearly 47–57 from 255But the market is getting better, too 52. Oh1' + O2 forest 34–38cave 32–33,  32 hut, 31,  28 (19 Now: The Market Changes the Curve).
- **Oh4 (sky × 1,45).** Condition fulfilled on the verge: sky 14,7 % < 15 %. The shadow rises on 0–1 from 255: the lights in the forest the shadows of the heavens the exhibition is also slightly lower because `objLum` sky. There's no effect in the cave. The reason isn't in the sky.
- **Oh5 (rebound albedo in benchmark)** did not: on the 5 "albedo" scene (0,22–0,34) within life (0,1–0,4), there is no discrepancy in 1,5 times.
- **Oh6 (addition).** Shadow of the forest is already at the −4,6 stage, to −4 is not enough 0,6. Therefore, the 0,144 supplement gives +2 from 255 (14 forest, cave 12). To return the forest shadow to a level without GI (−2,65), you need a fraction of 0,84 – almost the entire sky without obscurity, that is, the old "sky shines into the cave".

### Causes

| | Reason | Outcome | Forest | Cave by day |
|---|---|---|---|---|
| P1 | no-addiction | **confirmed**, principal. Exhibits one for the whole world; forest frame on the 1,5–1,9 step is darker than the open sun, caves on 2,0–2,1, the eye chooses this | 1,5–1,9 step (up to 3,0–3,2 at O1 ⅔) | 2,0–2,1 stage |
| P2 | curve | **confirmed**. At 0,002–0,005 to the bottom curve, ACES Narkowicz takes the 1,6–1,8 step away from the linear step | ≈1,7 stage | ≈1,8 stage |
| P3 | sky-slim | **almost**: 14,7 % against 15–25 % | ≤0,1 steps (4: +1 from 255) | 0 |
| P4 | "albedo" | **unconfirmed**: 0,22–0,34 alive 0,1–0,4 | 0 | 0 |
| P5 | croon | **unconfirmed**: from the ground of the forest you can see 20 % of the sky, life 5–20 %; shadow of the −4,6 forest, life −3,5…−6,6 | 0 (crowns are rare) | — |
| P6 | without GI shadow kept the supplement and sky without obscuring | **confirmed** the reason why GI seems darker than usual. Without GI, shadow light is everywhere −2,7 grade (35 % additive 65 % sky × 0,8, SSAO 0,92),  GI — −4,6 in the forest and −6,4 in the cave. It's a light that's not there in life | 1,9 light-step " GI" | 3,8 stage |

**New is a veil of haze.** `drawFog` puts on each daily pixel almost constant 0,0020–0,0027 to the curve, and two meters from the camera, and in the cave. This is 45–56 % of the shadow brightness to the tone curve in the forest, hut and stable and 76–78 % in the cave. The true light on the walls of the cave is four times weaker than the amount with the veil; on the screen, the difference is smaller because the curve and the gamma compress the bottom. The veil is common to all three, and now it's a little shadow-raising. When used to it becomes a noticeable gray-blue veil. Where did it come from in the haze table (the near layer of `fogLut3D`?), the analysis was not sought.

**Does the score agree.** Shadow light with GI is physically true: −4,6 step forest, open shadow of −3,7 market, cave −6,4. This is the same as the standard before the 0,1–0,6 level and lies within the limits of life. The shadow is black on the screen because of two things. The camera is not used to the place (P1): forest and cave shown with exposure to the open sun, on 1,5–2,1 the steps are darker than the eye would see in them after getting used to the key of the open place. And the bottom of the curve (S2) takes away more from this shadow ≈1,7 stage. Together, this is the 3,2–3,9 step and the shift of 12 → 34–38 from 255 to the forest 10 → 32–33 in the cave. Remain vs. "no GI" (21–23) with stock closed. Comparison with "no GI"deceptively (P6): there is a lighter shadow on 1,9–3,8 a step by light, which is not. What1' + O2 This is "as the eye sees", it cannot be proved by a number. It's a model of an eye that gets completely used to the open key and sees the bottom linearly. How much habituation is needed (O1Oh1 ½, ⅔), leaf-decided.

### Ways of correction

| | What it gives in the (frame by sheets) | Cost | What changes in the rest of the frame | Risks |
|---|---|---|---|---|
| **K1 - habituation** |  +1,5…+1,9, Cave +2,0…+2,1 step by the key of the open sun (O1): shadow 22–29 from 255; half-way 0,18 — 41–55 | samples: average the irradiation of samples at the camera - one small group of calculations, ≈0,01 ms, does not depend on the view. Frame histogram halfway permissions (UE) — ≈0,05 pr 3080. Memory is kilobytes. Numbers - estimate, not measure | the sun is not changing, but the sun is changing (1)The rooms are lighter during the day with the lamps; the interface is not affected if the multiplier is in the tone passage (`gameTonemap`, `mulExposure` already exists and is now equal to the 1) | **lamp**: their brightness is given through 1/`scene.exposure`. If you change the habit to `scene.exposure`, the fire on the screen will remain the same, and the walls around will brighten - the fire in the cave will become relatively dimmer. At the same time, the scale of storage of samples will shift 10⁶ from 2b-1. If the multiplier stands after — in the passage of tones, like a camera — lamps, particles, glow and samples light up with the walls, the ratios of the scene are whole. **Night**: day key night cave gets +4 steps and is illuminated. You need your key for the time of day and limit the course, and incomplete compensation (like the UE compensation curve) will leave a darker place than the lighter one. **Veil of haze** when lifting, it appears as a veil - it must be disassembled to K1. Histogram "breathes" on turns, the source of "sample at the camera" is more stable; it needs a speed of adaptation at (the mouth of the cave) |
| **K2 - linear-bottom curve** | +1,6…+1,8 steps in the deep shadow: 21 Forest, 17 Cave from 255; together c1 — 32–38 | 0: formula `tonemapping.glsl` | the game changes the whole game: the shadow of the 19 → 28 → rooms, night (the night cave is slightly lighter, but dark), the path without GI to Mac – too | black ceases to be black, the frame is flatter; play-over. Neutral and AgX shadows don't come back |
| **K3 sky to 20 %** | +0…1 from 255 | 0 | color and brightness of open spaces, exposure slightly lower (`objLum`) | it doesn't make sense 14,7 % |
| **K4 - albedo** | by Z5 don't | 0 | lights and bounces | for no reason |
| **K5 - supplementation in samples** | to −4 steps: +2 from 255; to a level without GI you need a proportion of 0,84 sky without obscuring | ≈0 ms: `probe_ambient.frag` is a 0 test that is already read | caves, huts and stables get the sky through the rock and roof - the light that GI removed | it breaks the dark depths of the cave and everything for which it is GI; cheaply, but not honestly |

The shadow is made to read the paths1 q2individually or together. K3-K5 shadows do not change (K3K4) or return the light that is not present (K5). Before K1 it is worth to take apart the veil of smoke and choose the key of the night.

### Leafs

`step-2/`:
- `shade-<ракурс>.jpg` — eight angles "without GI | GI | GI +1′ | GI +2 (ACES with linear bottom) | GI +1' + O2 | standard";
- `shade-o1o2-{forest-1,cave-day-1,market-day,cave-night-1}.jpg` — oo1Oh1', three curves O2Oh3 mixing;
- `shade-light-{forest-1,forest-2,cave-day-1,cave-day-2}.jpg` — light-changing experiments: "without GI | GI | GI + Oh4 | GI +6 | standard | standard + O4".

Options sheets for other angles - in `sheets` on storage. Signatures: "frame ... EV from gray" - the average geometric brightness of the frame to the curve versus the curve 0,18; "shadow .../255" - the median of the shadowed earth on the screen.

### What the analysis didn't cover

- **Hero's not in the footage**: standard doesn't see him. The hero in the shadow is illuminated in the same way as the earth next to him, and his "silhouette" is understood by the same numbers, but it is not on the sheets.
- **Just footage, no clips**: habituation behavior in time (turning, entering the cave, flickering histogram) not checked, prices K1 - non-measured assessment.
- **The key to the night is K1 measured**: there is no open night street among the angles.
- **Lamped rooms during the day**: the lights of the day are only a fire `cave-day-2`; oo1/O1It rises with the stage, as if multiplier in the passage of tones.
- **Source of the veil** no haze is found in the table, and it is not measured how it changes with weather and time.
- Oh5 it was not designed according to the (plan5 life-bound).
- Footage without TAA and a bloom: Bloom raises the shadow near bright places, it is not in any version.
- `cave-night-1`: it is dark everywhere and the (mask of) shadow is empty; he is given only a Z1Z2 leaflet.

## Eye habituation: design (12.11.2026)

 12.11.2026 user decision on parsing sheets: return the shadow by getting used to the eye (K1). Curve of tones (K2) not touching; we'll come back if after getting used to the shadows still don't suffice.

### Goal

With GI, the shot in a dark place looks as the eye is used to it: in the woods at noon, the ground, the rock and the hero are read; in the cave during the day at the mouth is light, the walls are distinguishable, the depth is dark. The open place in the sun does not change. Night remains at night: the cave is dark at night, fire and candle are the main sources. The lamp and the wall next to it retain the ratio of brightnesses. When entering the shadow, the frame lights up smoothly, when entering the sun - quickly darkens, on the turns of the camera does not "breathe".

The user accepts the clips "without GI | GI | GI + addictive". Numbers below - fencing.

### What we know (from parsing)

- Exposure to a scene one for the whole world (`sky_exposure.comp`), does not depend on the frame. Market frame in the sun - at 2,9 steps below gray 0,18 (average geometric brightness to curve); forest frame - on 4,5–4,8, caves - on 4,9–5,0 during the day, caves - on night 6,9.
- Experience1′ parsing: raise the exposure of the frame to the level of the frame of the open sun (−2,9).  +1,5…+1,9 steps, cave +2,0…+2,1, market +0. Shadow of the 12 → 29 from 255, Caves 10 → 22. This is a count of stationary personnel; timelessly.
- Oh1 "grey 0,18"It also raises the market itself to 1,5–2,9 step, the pavement burns out: the key is not a gray dot, but the level of the open space.
- With a day key, the cave receives a +4 step at night and is illuminated: the night needs its key.
- The lamps are set through 1/`scene.exposure`. If you change `scene.exposure`, the fire on the screen will remain the same, and the walls will brighten; the scale of storage of samples will also shift. The multiplier after light—in the passage of the tone curve (`gameTonemap`, `mulExposure` already exists and equals 1)—lifts lamps, particles, samples and walls together like a camera.
- Veil of haze: 0,0020–0,0027 to curve on each day pixel, about half the brightness of the forest shadow and three-quarters of the cave. When the exposure rises, a gray-blue veil (sheets `shade-forest-1`, `shade-cave-day-1`, column O1′).
- Without GI, the forest frame is on the 3,6–3,8 steps below gray: there the shadow is held by the additive and the sky without obscuring. Getting used to it without GI would also raise her; this way is not touched.

### The standard of life

- The eye gets used to light in seconds, to darkness in minutes (cones - up to 10 minutes, sticks - up to half an hour). Games compress this to seconds, keeping asymmetry: to light fast, to dark slower.
- The habit is incomplete: a dark place and after it looks darker than a light one. The forest at noon is in the shadow, "but everything is visible"; the cave in the depths "- dark, visible outlines".
- The camera with the auto exposure on the average "breathes" when the sky or a light wall enters the frame; the eye is smaller because it gets used to the place, not the point of view.

### How other projects handle this

- **Unreal Engine 5** ([autoexposure](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine)): histogram logarithm of the brightness of the frame, 64 basket, trimming by fractions (10–90 %), the speed limit in EV100, the speed separately - to the light 3 step / s  1 step/s dark, compensation curve from the brightness of the scene so that the dark remains darker than the light.
- **Freeze without a sky**: the sky in the frame is the main source of breathing; usual technique - do not take the pixels of the sky or weigh the center of the frame.
- **Off-frame source**: Frostbite and a number of games set exposure zones or light around the camera; we have the average exposure of the samples at the camera. It doesn't depend on the look, but it needs calibration "irradiation → frame level.".
- Traps: a black wall in the whole frame raises the exposure to gray (needs a ceiling stroke); abrupt change of time of day and teleport reset (without smooth running is necessary); the exhibition touches everything that is drawn to the curve, including the interface in the world; habituation argues with TAA and Bloom if the multiplier is up to them.

### Engine capabilities

- `gameTonemap(color, VideoSettings)`  `tonemapping.glsl`: `mulExposure` multiplies color to curve; the structure fills four places in `renderer_post.cpp`.
- Depth and HDR frame before the curve are available in the tone passage; there's a block chain with smaller copies of the frame, and you can take it for measurement.
-  GI samples with irradiation around the camera - a spare source of measurement.
- `sky_exposure.comp` already writes in the general buffer of the scene once per frame - a sample of a small computational passage.

### Decisions

1. **Location.** Adaptation multiplier - in the passage of the curve of tones, after all the light, the bloom and TAA. `scene.exposure` change.
2. **When.** Only with `-gi 1`. Without GI, the multiplier is 1, the frame is bit-former.
3. **Measurement.** Average geometric brightness of HDR frame to curve on reduced copy, **pixelless** (deepness). Pruning of the extreme portions of the histogram, as in UE (10–90 %)– if the simple average breathes (experience E2).
4. **Key key.** The level of the frame of the open place at this time of day. Day - market level at noon, −2,9 steps from gray (measurement parsing). Night - level of open night street at the current exposure (measure, experience E1). Between them - on the same basis of day and night, which is used by the exposition of the scene.
5. **Only up.** Multiplier = 2^(key - measurement), not less 1The place brighter than the key does not darken, the open sun does not change.
6. **Ceiling of the move.** +2,5 step: largest daily parsing gap (cave, 2,1), rounded up to half the step. The black wall in the whole frame will not turn gray.
7. **Speeds.** To the dark (multiplifier grows) - 1 step / s, to the light (falls) - 3 step / s: silence UE. The jump in time of day more than 10 game minutes and teleport – reset without a move, as in the samples GI.
8. **Force.** The whole gap to the key (O1′). If the video shows the dark place is no longer dark - next round incomplete compensation (⅔) not selection.
9. **Disable switch** — render flag and environment variable, by default enabled when `-gi 1`.

### Experiences

| | Experience | What will he tell | Waiting |
|---|---|---|---|
| Eh1 | night key: frame level `harbour-night-1`, `harbour-night-2` and night yard at current exposure, GI | night-key | the cave at night (−6,9) rises no more than the 1 step and remains at night |
| Eh2 | breath: time multiplier on the 360° turn in the forest and at the mouth of the cave, with the sky measured and without, with pruning and without | measure | multiplier scale on the turn in the forest ≤ 0,5 step; at the mouth - smooth course without jerks |
| Eh3 | time of day: forest, time 17:00 → 23:00 accelerated, time multiplier | day-night-key | without jumping more than the 0,3 step between adjacent seconds |
| Eh4 | lamps: hut and house day and night, ratio of the brightness of the flame / lamp spot to the wall next to it - with and without addiction | that the ratios are complete | the ratio does not change the (multiplier is the total) |
| Eh5 | scoring "GI + addictive" from the game against counting O1eight-pointed | playing does the same thing as experience | factor0,2 step1′′ adjusted for veil and sky in measurement |

If the frame measurement fails to pass E2 in any case - try measuring on samples from the camera with calibration on eight angles of parsing and compare on the same clips; choose the one that is more stable with the same gain. None of them go through - analysis and stop.

### Acceptance

Clips "without GI | GI | GI + addictive" six panoramas of `gi-accept`, passage "open place → forest → back, entrance"to the cave and exit, turn at the mouth of the cave, market (control). Eight-pointed playlists from the game. Takes the user in the eye. Fence: The market and open spaces do not change; nightly clips with addiction are no lighter than on the 1 step against "GI"; GI it is the same as `main` (except for the veil); all GI ≤ 1,5 ms, habituation ≤ 0,05 ms.

## Eye habituation: done (12.11.2026)

Branch `codex/gi-eye`, Ryzen, RTX 3080, 2560×1440. Data - `/mnt/shared/gothic-ai/gi-eye/2026-11-12/`: scenarios of experiments and their generator (`exp`), runs (`runs`), `eye.csv` multiplier journals, parsing scripts.

**Outcome of the circle 1:** A veil of haze found and removed; habituation made by decision 1–9; er1 (key nights on the streets) and E2 (They did not wait for) the supper, and the supper stopped.

**Leading decisions 12.11.2026** (circle 2):
- **night-key1**: level of open space without lamps at night, average fields in 23:00, −6,6 EV. The rule is the same as the day: the light of the time of day, not the lamps;
- **the measurement remains on the frame without the sky.** The threshold of the 0,5 step on the turn was a fence, not a defect by definition: a look into the rock and a look into the valley - different shots, the user will appreciate the user's habituation to the point of view. We're not taking a sample;
- ** GI threshold base - new, with veil editing** (section "GI not affected").

**Outcome of the circle 2:** key −6,6 in the branch, E1 eh3 repeated, acceptance clips removed; the blue haze in the shade under the habit is disassembled, edit D1 the fence did not pass (section Smoke "in the shadows").

**Outcome of the circle 3:**  12.11.2026 user choice for blue haze - "Across the sky by the" camera (D4). D4 made and removes the veil in the cave almost all, in the forest - partly. The open-view fence did not pass `visCam` open-air 0,4–0,6not around 1variants B1-B3 Smoke "in the shadow: done, circle 3".  F2–F5 revising revisits corrected, F1 left in restrictions by lead decision. Clips of 3 circle removed from D4.

**Outcome of the circle 4** (12.11.2026 "user request up to industry standards:") `visCam` – sky overhead in a cone 45°; habituation measures illumination after haze, to transparent, window histogram 50–95 % according to the rule. The two expectations did not meet – the sections "Circle 4: Intent" and "Circle 4: done" at the end of the document.

### Veil of haze

**Wherefore.** Volumetric haze (`zFogRadial=1`, by default; `fog.frag`  `VOLUMETRIC`) reads two `fogLut3D` (32 layer) tables: single sun scattering and multiple sunspotting (`fogLutMs`). The `i` layer stores light scattered by the **far-flung** layer (`fog_view_lut.comp` writes the sum after the step). The table extends on 500 m of view (near plane 10 cm, far 1000 m depth of 0,9999), and the path in the air is stretched by 50 times: one layer is about 780 m of air. At a pixel closer to the middle of the first layer (7,8 m), the sample returns the entire first layer. The single scattering of the camera has already been extinguished (`min(d·64, 1)`), multiple - no. From here 0,0020–0,0027 to the curve on every day pixel within a metre of the camera, both under the crowns and in the cave: this is the light of the sky scattered in a 780 m of air, which is not between the camera and the wall. **Mistake.** The standard has the same veil: the track tracer draws the haze with the same `drawFog`.

**Change** (separate commit:)multiple scattering and transmission increase from the camera in the same way as a single commit increases on half of the first layer (`fog.frag`, both paths). Same thing in the haze of transparent surfaces (`main.frag`, `fogOwnDepth`). Further 7,8 m in the beam the multiplier is equal to 1, and the haze is broken the same.

**Verification** —  `deterministic on`, "up to | after" frames in one build:

| | without GI | GI |
|---|---|---|
| further 30 m (deepness mask from linear parsing frames), within ±1 of 255: `market-day` | 100 % | 100 % |
| `forest-1` | 100 % | 99,96 % (face) |
| `cave-day-1` (0,7 % frame) | 97,7 % | 97,7 % (edges of 1280×720 mask on frame 2560×1440) |
| `harbour-night-1`, whole frame (no depth) | 96,9 %, mean +0,18 | 97,1 %, mean +0,17 |
| shadow on the screen (median dark 30 % bottom frame): `forest-1` | 17 → 15 | 12 → 9 |
| `cave-day-1` | 21 → 19 | 12 → 9 |
| `market-day` | 26 → 24 | 19 → 17 |

**The Way Without GI (Mac Today): Shadow Darkens on 2  255** (17 → 15, 21 → 19, market 26 → 24). With GI, on 2–3. At night in the port, the frame on 0,2 from 255 is lighter: the excessive weakening of near pixels has gone.  `step-2/eye-veil.jpg` ("without GI to | after | GI up to | after").

### How addiction works

- `shader/lighting/eye_meter.comp`: one group of 16×16 takes the 128×72 grid from a frame to TAA, a bloom and a curve (bilinear sample in the center of the cell is the average 2×2 of pixels) the brightness logarithm puts in the 64 histogram baskets from −16 to +8, the sky (depth 1) - separately; the sum of logarithms is the sum of the basket, so the average is accurate. The buffer is read CPU through the (frame slot frame, like sample counters).
- `common/graphics/eyeadaptation.*`: measurement - geometric mean without sky, in EV from gray 0,18 (solution 3). The key is day and night, between them – the night share of the scene exposure: `1 − exposure·1,5` (compound 1,5 `sky_exposure.comp`) is 1 at noon and 0,015 at night (solution 4). The goal of = key is to measure, from 0 to 2,5 (solutions 5, 6). Move - 1 step/s up, 3 down the clock world (solution 7). Reset without moving: first frames, hours back, jump time of day more than 10 game minutes, camera jump more than 3 m per frame (teleport, cut with camera transfer). *Editing of the review F4:* cut with a turn at the reset site does not give - the multiplier goes to the new goal in the usual course; there's no sign of a world change, she's caught jumping up the camera and hours ago.
- `renderer_eye.cpp`, `renderer_post.cpp`: multiplier – `mulExposure` of all four tone passes (solution 1). It only works when GI (`-gi 1`) samples are taken, without a track tracer. Without GI, the multiplier is exactly 1, no measurement pass is put (solution 2).
- **Disable switch** — `-eye 0|1`  `JIVAT_EYE=0|1` (main flag,)by default enabled (solution 9); `bench.sh` transmits `JIVAT_*` to Ryzen. `JIVAT_EYE_LOG=<файл>` writes line by frame: measurements of all four options, key, goal, multiplier.
-  **day-day −3,0** – Market at Noon After Veil Editing, −2,98 (*editing by experience: −2,9 parsing - with a veil*). **Night −6,6** — lobar and Onar fields in 23:00, −6,35 and −6,88 (lead H solution1). *Edit by experience: the key of the streets −4,5 by the solution 4 did not pass E1.*

### Multiplier by angle

From the game, getting used to it; "shot" - a measurement without a sky, "Oh1" - recalculation of parsing.  `step-2/eye-<ракурс>.jpg`: "without GI | GI | GI + habituation | standard" shots without a hero, NPC and particles, as in parsing.

| Racource | frame GI, EV | multiplier, steps | Oh1parsing | shadow GI | GI | GI + habituation | standard |
|---|---|---|---|---|---|---|---|
| `forest-1` | −5,11 | +2,11 | +1,9 | 15 | 8 | 20 | 9 |
| `forest-2` | −4,83 | +1,83 | +1,5 | 14 | 8 | 16 | 8 |
| `cave-day-1` | −5,21 | +2,21 | +2,0 | 18 | 8 | 19 | 8 |
| `cave-day-2` | −5,40 | +2,39 | +2,1 | 15 | 7 | 17 | 7 |
| `hut-day-2` | −4,39 | +1,39 | +1,2 | 19 | 12 | 22 | 12 |
| `stable-day-1` | −4,65 | +1,64 | +1,5 | 14 | 10 | 18 | 9 |
| `market-day` | −2,98 | 0 | 0 | 25 | 17 | 17 | 17 |
| `cave-night-1` (key −6,6) | −6,88 | +0,33 | (+4,0 key-of-the-day) | 14 | 5 | 6 | 5 |
| `cave-night-1` ( −4,5 street key, 1 circle, rejected) | −6,88 | +2,40 | | 14 | 5 | 12 | 5 |
| `hut-day-1` | −3,75 | +0,75 | — | 18 | 11 | 15 | — |
| lobar field at noon (`NW_FARM1_FIELD_05`) | −3,28 | +0,28 | — | 19 | 26 | 29 | — |
| onara field at noon (`NW_BIGFARM_FIELD_01`) | −3,70 | +0,70 | — | 16 | 11 | 15 | — |
| lobar's field 23:00 | −6,35 | 0 (+1,87 keyed −4,5) | — | 9 | 10 | 10 | — |
| field of Onar 23:00 | −6,88 | +0,33 (+2,40 keyed −4,5) | — | 7 | 7 | 7* | — |
| forest under crowns (`forest-1`) in 23:00 | −7,80 | +1,26 | — | | | | — |

\* the shadow of the Onar field with the −6,6 key was not filmed separately: the +0,33 multiplier raises 7 from 255 by less than a factor of one 1.

Shadow is the median of dark 30 % of the lower quarter of the frame without a hero, from 255. In the daytime, habituation brings the shadow of the forest and caves back to the level of the path without GI and slightly higher (Forest 8 → 20 at 15 without GI,  8 → 19 at 18), the market is unchanged. Shadow on screen below Oh1' parsing (forest 29cave 22)There was a veil in the shadow, now it is gone. Footage "GI + habituation" in `forest-1` it was shot from a different point than the other three: the camera `cam world` after `goto` it is not the same between the two sides.

### Experiences

**Eh1The key of night is the circle 1Street key: Not converging.**  GI frame levels at night (no sky, EV from grey): `harbour-night-1` −4,57, `harbour-night-2` −4,50, Onar yard (`stable` in 23:00) −4,40 - key solution 4 −4,5. Market in 23:00 −4,86, cabin at night −4,08, house with candle −3,40/−3,46. Cave at night −6,88: with this key it rises to the **+2,40** step the plan was waiting for no more than +1 (sheet `eye-cave-night-1.jpg`: floor by the fire and walls are lit, shadow 5 → 12 from the fire 255). **Reason:** night "open streets" measurements are illuminated by lanterns, their level is set by lamps, not at night. Cave at night and open place without lamps darker on 2,4 step. Additional measurement: open fields without lamps in 23:00 – Lobar field −6,35, Onar field −6,88, at cave level. The −4,5 key also raises them to +1,9…+2,4 (10 → 20, 7 → 16 from 255): Night is no longer night and in a clear field. Street with Lanterns (−4,5) gets 0…+0,1, houses with fire — 0.

Options for a solution (no selection made):
- **NN1 The key of the night in an open place without lamps:**  23:00, −6,35…−6,88 (−6,6, average). The cave will receive 0…+0,5 at night, fields – 0…+0,3, streets and houses — 0. It is the "open space level" in the same sense as the market in the sun during the day: the light of day, not the lights. At night, habituation does almost nothing.
- **NN2 - unaddicted at night:** the key of the night is not needed, the multiplier goes out with the daily share of the exposure. Same as N's in terms of personnel1but without another constant.
- **NN3 - street key (−4,5)but limit the course at night +1:** performs the fence "not lighter on the 1 step", but then the +1 get both the cave and the field - it is the selection of the ceiling, not the measurement.

**Eh1circle 2 key −6,6 (N1): fit in.** Cave at night +0,33 step (shadow 5 → 6 from 255), Lobar 0, onara +0,33 field, port streets, Onara yard, market in 23:00, hut and candle house — 0. The night under GI outside remains the same without GI (fields 9 → 10 and 7 → 7 from 255).  `eye-cave-night-1.jpg` sheet – five panels: "without GI | GI | key −6,6 (in branch) | key streets −4,5 (rejected) | standard". The only noticeable night spot is the forest under the crowns: −7,80 EV, +1,26 steps. It is darker than the fields because the crowns cover the night sky; no night forest in the clips.

**Eh2, breathing on turns.** Expectation of design not fulfilled; by the decision of the leading measurement (remains estimation - by clips `forest-turn`, `cave-mouth-turn`).  360° turn over 12 with in the forest (`forest-1`) and at the mouth of the cave (`cave-day-1`) at noon; multiplier stroke is recalculated by log for four measurements, 1 and 3 step/s.

| Measurement | forest | forest: the largest step beyond 1 s | mouth | mouth: step after 1 s |
|---|---|---|---|---|
| without sky (3 solution, in branch) | 0,90 | 0,46 | 1,54 | 0,98 |
| skyless, pruning 10–90 % | 0,69 | 0,40 | 1,31 | 0,93 |
| sky-high | 1,09 | 0,64 | 1,54 | 0,98 |
| sky-high, pruning | 0,93 | 0,59 | 1,31 | 0,93 |

Waiting - the scale in the forest is no more 0,5. No one goes through the same option. **Reason** — not the sky and not the emissions of the histogram: the camera turns in place and looks at the rock close (dark, in the whole frame), then in the sunny valley (`exp/fr/tf.jpg`); the average level of the frame honestly changes at the 0,7–0,9 step, at the mouth - at 1,3–1,5 (look into the cave and out). The eye gets used to the place, and the frame to the point of view. The course is limited by speed, so there are no jerks: the multiplier swims after the look no faster than the 1 step / s up. Measurement on GI samples from the camera was not (done the decision of the host).

**Eh3Time of day – the keys do not jump; jump-off.** Forest (`forest-1`), 17:00 → 23:00 at `ztimer multiplyer 10` (149 s). Daytime exposure of the scene – 1,000 to 21:35, 0,40 in 21:50, 0,015 with 21:59: the day and night at the scene takes about 25 game minutes, 100 with normal hours.  18:45 to 21:30 multiplier hits 2,5 ceiling: forest darkens faster than key in the evening. The largest multiplier step per second of normal clock movement is **0,42 stage** in 21:35, while waiting ≤0,3. But this is a mirror of the scene: in 21:32–21:40, the scene itself raises the frame without getting used to −5,6 to −4,3 EV and lowers it back, and the multiplier extinguishes it - the frame is addictively kept on the edge of the frame −3,0 ±0,05. The highest frame step per second is 0,83 EV in 21:46, the same with and without addiction the (multiplier there on the ceiling). Your jump habituation in the frame does not bring. *Circle 2, key of night −6,6:* now the key joint works – from 21:50 to 21:58, the target goes from the ceiling of 2,5 to the night +1,25. The largest step at the junction per second of the normal clock: the 0,13 multiplier of the step, the frame with the habituation 0,10 EV, the frame without addiction there 0,10. Expectation ≤0,3 fulfilled; 0,42  21:35 is the same mirror of the scene as the circle 1.

**Eh4, lamps -- whole ratios.** The pixels of the addictive frame, brought back through the gamut and ACES to the values before the curve flatly 2^2,35 flashy GI (2,39 journal multiplier) in `cave-day-2` (bonfire by day) and `cave-night-1`. The ratio of "fire spot (99 percentile) / wall (median)" to the curve: 21,1 → 18,6 and 22,6 → 20,9 is smaller just because that the top of the spot goes into saturation (pixels ≥ 0,94: 0,02 → 0,17 % of the frame) and falls out of the count. In houses with a candle and in a hut at night, the 0 multiplier, the frame is the same (the ratio of 8,4, 9,1, 74,0 - unchanged).

**Eh5, the recalculation of O1- I'm in touch.** Multiplier from the game more O1on +0,16…+0,32 stage. The difference is divided into three known parts: the veil is removed (the frame level is lower at the 0,17–0,41 level, `cave-day-2` is more than all) measured without the sky (forest −0,11…−0,13, other 0) and a −3,0 key instead of −2,9 (−0,08 vs. parsing market level). Remainder - no more than the 0,01 step at all six day angles. The game does what counts.

### Cost

Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`, `JIVAT_GPU_PASSES=1`, `perf.sh` five seats, addictive included.

| Place | all GI, ms | `Eye-meter`, ms | `Fog`, MS (base `8e59d13aa`) | `Tonemapping`, MS (base) | GPU frame, MS (base) |
|---|---|---|---|---|---|
| market | 1,064 | 0,025 | 0,097 (0,093) | 0,071 (0,071) | 3,42 (3,30) |
| harbour | 1,120 | 0,025 | 0,100 (0,098) | 0,072 (0,073) | 2,98 (2,96) |
| forest | 1,055 | 0,025 | 0,105 (0,102) | 0,072 (0,073) | 3,25 (3,18) |
| interior | 0,967 | 0,025 | 0,088 (0,085) | 0,073 (0,073) | 3,95 (3,78) |
| combat | 1,062 | 0,025 | 0,100 (0,094) | 0,073 (0,073) | 3,16 (3,09) |

The habituation is 0,025 ms (0,05 threshold): the metering pass, the multiplier in the tone passage is free. Editing the veil - +0,002…0,006 ms haze. All GI ≤ 1,12 ms (threshold 1,5).

### GI not (affected addiction off)

* 2 Circle, the decision of the leading 12.11.2026:* the base of thresholds is new, with the veil editing: `~/.codex/checks/gothic/baselines/gi-main-eye-*` (run the 1 circle below) and the `gi-eye-check.sh` script - a copy of `gi-2b4-check.sh` with a new base, `JIVAT_EYE=0`, common thresholds of "the base minus 2 point" (76 % and 80 %) and the reference key, which includes shaders of haze. Run on the branch after the 2 circle (key of the night −6,6, fusion `main`): **ok** — 78 % of cells in ±15 %, premises 82 %, foresight cells as in the database, 67 ms response, 1,1 % rotation, 967 ms attenuation, all GI 0,97–1,12 ms.

Circle 1:

 `gi-2b4-check.sh` verification (copy with an empty cache of the reference: the haze is common to GI and the reference, and the cache of the reference is keyed only by tracer files) with `JIVAT_EYE=0 MAX_LEAK=1.35 BARE_HOT=`; remove the standard with the haze. Python- Ryzen and Mac tests and builds passed. Comparison with the standard on **it didn't go away, and it just moved the veil** thresholds - a pair of runs:

| | before the veil is edited (tree `main` + design, standard with veil) | after (branch, standard without veil) | threshold |
|---|---|---|---|
|  18 cells from angles within ±15 % | 83 % (median 0,99) | 78 % (0,97) | 80 % |
| shaded | 88 % | 82 % | 85 % |
| `cave-day-1`: cells outside ±15 %, median | 6, — | 10, 0,90 | 8 |
| `cave-day-2` | 5, — | 10, 0,91 | 7 |
| `hut-day-2` | 5, — | 8, 0,92 | 7 |
| hot cages, leaks | base | as a base (the brightest cell `cave-day-2` 1,89 → 1,93 at the limit 1,94) | |

"Before" editing matches with the base thresholds cell to cell, check there `ok`. After the editing, only dark angles diverge. The veil is the same in GI and the reference, it tightens the ratio of dark cells to the veil 1. Without it, you can see that GI in the depths of the cave and in the dark hut is 8–10 % darker than the standard. The thresholds are not adjusted: this is a question to GI (rebound in the depths of the cave), not to get used to. The rest is normal: 67 ms response (500), rotation 1,1 % (5),  1000 ms attenuation (1300), all GI 0,97–1,12 ms (1,5; section ").

### Acceptance clips (circle 2)

`scripts/bench/gi-accept.bench`, three runs on Ryzen in 2560×1440: `JIVAT_RT=0`; `JIVAT_RT=1 JIVAT_GI=1 JIVAT_EYE=0`; `JIVAT_RT=1 JIVAT_GI=1`. Slatting "without GI | GI | GI + addictive" - third on 1280×720, 30 f/s, H.264 crf 18, signatures in corners, no sound. Clips – `/mnt/shared/gothic-ai/gi-eye/2026-11-12/clips/` and `.bench/gi-eye/2026-11-12/clips/` in worktree task:

| clip | what | noticed |
|---|---|---|
| `interior-night`, `hut-day`, `harbour-night`, `harbour-night-walk`, `forest-day`, `cave-day`, `cave-night` | six panoramas and a night pass `gi-accept` | third in synchrony, no black frames. At night, the 0 multiplier: house, street, port passage and cave by the fire coincide with the GI. Daytime multiplier by magazine: hut +1,3…+2,0 steps, forest +1,8…+2,2, cave +1,0…+1,6 (* F3 revision: the ratio of frame brightness, ×1,2…×2,8, was here, not the steps*); in the forest and cave with habituation visible **blue-shade shadowy** (section "Smoke in the shadows") |
| `forest-walk` (14 s) | hero runs up the slope at `PATH_67`, runs under the crowns to `PATH_66` and back | the frame lightens in the forest and darkens on the slope; the slope at the cliff is half in the shade, there is a multiplier already +1,6, so the difference "outside / inside" is less than that of the cave (+1,6 → +2,5). The depth of the forest with habituation is bluish. There are sharp brightness differences when the hero turns in all three thirds: `face wp` turns the hero immediately, the camera flies behind him |
| `cave-walk` (18 s) | from the trail at `NW_FARM1_PATH_BANDITS_11` to the mouth of the cave and back | at the input, the 0 multiplier grows to +2,4 per 2–3 s at the output fades beyond 1 s (2–3 level from 255 per frame - 3 step / s course). The fire inside is read with habituation |
| `cave-mouth-turn` (14 s) | turning 360° from the inside of the mouth | multiplier "breathes" from +1,6 (gaze at the mouth) to the ceiling +2,5 (gaze at the wall); smooth, no jerks. Brightness GI + habituation vs. habituation GI — ×1,7…×2,9 |
| `forest-turn` (14 s) | turn 360° crowned |  +1,6…+2,5 multiplier, smoothly (×1,8…×2,8 vs GI); blue-deepness |
| `market-day` (11 s) | market at noon, turn to 45° from view `market-day` | the control is not all: the first 4 with a frame like GI (×1,00); the camera then turns to the shaded side of the area, the frame level drops below the key, and the multiplier gradually grows to +0,5 (brightness ×1,24 vs. GI towards the end) |

Preparation, not mechanics: `walkto` in these places the hero does not move (he runs on the spot), and `goto` on `PATH_67` leaves him in a hole - passes are made by player input (`face wp`, `hold forward`), corners and the market - an absolute camera `cam at`.

### Launch on Mac (circle 2)

Mac, Metal, without GI, 800×600: `BENCH_HOST=local scripts/bench.sh veil.bench` (four types with haze, `deterministic on`). The game started, the footage was shot (market, forest, cave, port at night), `pipeline cache: … failures=0`, MSL collected for all shaders, including `eye_meter.comp` (its pipeline is created at the start and on the ground Metal). There are no errors in the collection of shaders in the journal.

### Limitations and what is not covered

- **Fields at noon rise on the +0,3…+0,7 steps** (the decision of the leader: in limitations). The key of the day is the level of the market frame with light paving stones and plaster, and the level of the frame depends on the albedo of the place, not only on the light: the grass of the field is darker than the paving stones. For the market, the fence "open places do not change" is completed, for the fields – no.
- **The open space when looking into the shadow also rises:** the market at noon, turned to the shaded side of the square, receives up to +0,5 steps (clip `market-day`). It's the same property of frame measurement.
- **Measuring by illumination (4 circle) did not remove the field rise at noon** (+0,8…+0,9 at 50–95 %)window: there is a real shadow in the frames of the (fields crown, bushes,)and the key is the market under the sun. At night, Onara Field +0,48, a night cave in the clip to +0,71 when viewed into a dark wall.
- **Getting used to the gaze-point:** at the turn of 360° the multiplier goes on the 0,7–0,9 step in the forest and 1,3–1,5 at the mouth (E2). No jerks: the course is limited by the speed 1 step / s up and 3 down.
- **The forest under the crowns at night** receiver +1,26 steps (1circle 2).
- **The price of haze in the woods** (5): `Fog-sky` and the addition of haze together +0,069 ms against the 2 circle at the threshold of the lead +0,03; elsewhere +0,010…+0,023. All GI 1,00–1,12 ms on budget 1,5.
- **Blue haze in the shade:** s4 (circle 3) almost all of the cave leaves, about half of the former share remains in the forest (`visCam` 0,15). Outdoor D4 smog-changes 4–18 % of its brightness during the day, at the threshold ±1 from 255 variant `visCam` wait.
- **GI in the depth of the cave and in a dark hut at 8–10 % darker than the standard** (section "GI not affected"); it used to hide the veil.
- The hero in the frames of the sheets is hidden, as in parsing: the standard does not see him.
- Purkinje shift and bloom with addiction did not look separately: the bloom goes to the multiplier and rises with the frame.

## Smoke in the shadow: design (12.11.2026, circle 2)

**What do you see.** Adaptively, the shadow of the forest and the cave is covered with a flat blue veil without texture: the back wall of the cave to the right of the mouth (`eye-cave-day-1.jpg`), the trunks and depth of the forest (`eye-forest-1.jpg`), the entire frame under the crowns on the turn (`runs/views-eye/turn-forest.mp4`, 8–11 s the estuary). You can’t see it without getting used to it – the shadow is too dark. The habituation raises it to 4–5 times along with the whole frame.

**Goal.** Under GI, the light of the haze in a place closed from the sky corresponds to how much sky and sun hits there; shadow. Open spaces and distant haze do not change. Takes the user's eye through clips; fence - below.

### Measurement

Debugging build (not included in the branch): the `vsm study <режим<<16>` booth team switches the haze in the game - 1 only once scattering 2 is multiple only, 3 is non-scattering (passing the same), 4 is distance bands along the beam instead of the frame, 5 is candidate D1.  `deterministic on` frames, without hero, NPC and particles, addiction is turned off (the total multiplier, the shares do not depend on it). Values to the curve - the reversal of the gamma and ACES from PNG. "Shadow" - pixels not the sky, whose surface light (frame without scattering) is not higher than the median of the frame. Share - from the brightness of the shadow to the curve.

| Racing, stripe | frame-piece | haze | single-sun () | multiple () |
|---|---|---|---|---|
| `forest-1`, 0–7,8 m | 15 % | 46 % | 4 % | 43 % |
| 7,8–15 m | 8 % | 68 % | 3 % | 64 % |
| 15–30 m | 20 % | 79 % | 2 % | 76 % |
| 30–60 m | 5 % | 88 % | 3 % | 85 % |
| shadow | 48 % | **71 %** | 3 % | 68 % |
| `forest-2`, shadow | 48 % | **61 %** | 11 % | 54 % |
| `cave-day-1`, 0–7,8 m 7,8–15 m | 28 % / 20 % | 64 % / 77 % | 0 | 64 % / 77 % |
| shadow | 50 % | **72 %** | 0 | 72 % |
| `cave-day-2`, shadow | 50 % | **55 %** | 0 | 51 % |

Smoke is more than half the brightness of the shadow, and almost all of it is a multiple scattering, that is, the light of the sky in the air. A single scattering of the sun is obscured by the shadow of the sun (`fog3d` / epipolar mask VSM) and in the shadow is almost zero. Repeated is not obscured by anything: the air in the cave and under the crowns glows in the sky as in the field. The lead's guess was confirmed.

### How other projects handle this

- **UE**: smog-smoke `Exponential Height Fog`; the sky is obscured by DFAO (distance field ambient occlusion), Lumen adds low-quality indirect light to haze ([smog](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-fog-in-unreal-engine), [Lumen](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine), [DFAO](https://dev.epicgames.com/documentation/en-us/unreal-engine/distance-field-ambient-occlusion-in-unreal-engine)). A trap of their known problems: the volumetric haze does not take shadows from tracing along distance fields - the obscuring of the sky in the haze is coarser than on surfaces.
- **Frostbite** ([Hillaire 2015](https://www.ea.com/news/physically-based-unified-volumetric-rendering-in-frostbite)): froxels, light and shadows of lamps and sun by volume; diffuse froxel light - from the nearest SH lighting sample, that is, it is obscured by the same as the surfaces.
- **Decima**: the source of the lighting of its haze, did not find;  Guerrilla reports on clouds (Nubis) and high-altitude haze.
- The light of the sky in the haze is taken from the same source of obscurity as on surfaces (DFAO, samples), and not from the shadow of the sun. The shadow of the sun for the sky is a rough substitute: in the valley in the shadow of the low sun, the sky is visible.

### Current implementation

- The shadow of the sun on the ray: 32 bit per pixel (`fog3d.comp` or epipolar mask VSM), they already obscure a single scattering.
-  GI with sky visibility (`probeReadSkyVisibility`), but only on surfaces: there are no air samples in the middle of the valley.
- `fogLutMs` — screen and depth without knowledge of geometry.

### Candidates

- **D1** (the first, according to)the brief: the increase in multiple scattering at the step of the beam is multiplied by the same fraction of the shadow of the sun as the increase in a single scattering. Cheap: same mask. The risk is that the shadow of the sun does not equal the obscurity of the sky: the air in the shadow of houses, trees, slopes at low sun will lose the light of the sky, which is visible there.
- D2: multiple scattering × visibility of the sky sample GI near the surface where the ray ends. No extra bits, but from one point to the whole beam.
- D3The sky is visible in the sky, and the sky is visible in (the sky UE with Lumen, Frostbite sampled). Honestly, this is a new system.

Acceptance: the path without GI is broken by the former; open view (market, port at night, Onara field in 12:00, 19:30 and 23:00, wide view of the valley) pixels further than 30 m within ±1 of 255; shade of haze in the shadow "up to | after"; `gi-eye-check.sh`; haze price ≤ +0,02 ms.

### D4 D1 the sky by the (camera user selection 12.11.2026circle 3)

The user watched the clips and sheets of the 2 circle and chose the path "Across the sky by the camera". D1 true when the camera itself is in a place closed from the sky: under the crowns and in the cave, the air in the shade of the sun is almost always closed and from the sky. D1 it is not true when the camera is in the open and the beam goes through the shadows of houses, trees and hills: the sky from there you can see.

**Rule.** `visCam` — skyspread, 0…1. The increase in multiple scattering at the step of the beam is multiplied by `mix(бит тени шага, 1, visCam)`. In total, the beam is `visCam · ms + (1 − visCam) · ms_Д1`: with `visCam = 1`, the haze is the same, with 0 - pure D1. Linear mixing -- design; no curves or thresholds over.

** `visCam` source - rays from the camera point** (`fog_sky_vis.comp`), not a test GI:
- samples are only on surfaces, a grid 25 cm; at the camera point, in the air at 2 m above the ground, there is usually no sample of its own, and neighboring samples stand near the ground and walls and see less sky than the eye;
- rays undergo the same test as samples (`probe_trace.comp`, `sampleScene`): ray query on the ray scene, alpha crown (test crowns miss skylights -- Z6 scattering: from the ground of the forest you can see 20 % sky,)no back edges, miss within 200 m-sky;
- 64 beam per frame on the upper hemisphere, evenly on the body corner: multiple scattering in the air isotropic, the sky shines into it from all sides equally in weight. For 16 personnel, 1024 directions are moved. One group of 64 streams; price - 0,005–0,01 ms, measured "in made";
- no matter what you look at, the directions are set in the world, the rotation on the spot `visCam` does not change;
- time - exponential average, τ = 0,5 s (lower edge of "0,5–1 c" brief: step under the crown changes the haze in half a second). Noise of one frame is σ ≈ 0,06 (64 ray), after the average 0,5 s ≈ 0,01;
- reset without moving - as in addiction: the first frame, hours back, camera jump more 3 m per frame;
- one number per frame in the scene buffer (`scene.fogSkyVis`): it is read by `fog.frag` ( `FOG_SKY_VIS` variant) and `main.frag` (`fogOwnDepth` - transparent haze). The transparent has no bits of shadow on the beam, there is multiple scattering × `visCam`like D1 full-blown.

**Wherever it works.** Only with GI (`-gi 1`) samples and a track tracer (the standard draws the same haze), with a volumetric haze (`zFogRadial=1`, by default). Without GI, no pass is placed, `scene.fogSkyVis` = 1, the haze has the old pipeline transparent multiplication by 1 is the path without GI. Cheap haze (`zFogRadial=0`) does not change: it has one table without division into single and multiple.

**Waiting at the borders** (checked by staff and journal):
- **cave-head** inside: part of the hemisphere - opening, `visCam` about 0,1–0,3; haze-deep1The air is also visible, although the air is glowing outside. Camera that came out, behind 0,5 c returns the former haze;
- **edge**: crownless `visCam` near 0,2–0,5The far valley behind the edge loses up to half the difference D1 (before 4–18 % of its haze at D1 at `valley-1`);
- **lone-wood**: camera not under the crown - `visCam` ≈ 0,9–1, field as it is now; chamber under the crown - haze of all kinds closer to D1while the camera is there;
- **house-space**: the sky is covered by the sky, `visCam` is near the horizon 0,6–0,8; the far pixels are changed by (1 − `visCam`) from D difference1 (8 percentage `market-day`), that is, on 2–3 % of its haze. This is the main risk of fencing "further 30 m ±1".

## Smoke in the shade: done (12.11.2026) - D1 I didn't, stop

D1 in debugging assembly (mode 5): increase `fogLutMs` at each step of the cycle × bit of the shadow of the step, as in a single.

**In the shadows, as intended.** Share of haze in the shade: `forest-1` 71 → 5 %, `forest-2` 61 → 14 %, `cave-day-1` 72 → 1 %, `cave-day-2` 55 → 0 %. The blue veil is gone, the shadow is read by texture (sheet `step-2/eye-haze.jpg`, "getting used to as in the branch | habituation + D1").

**In open view, no.** Pixels further 30 m (by lanes of regime 4), D1 branch-wise:

| Type | further 30 m, fraction of frame | within ±1 of 255 | smog to the curve, from the former |
|---|---|---|---|
| `market-day` | 4 % | 22 % | 92 % |
| field 12:00 | 34 % | 30 % | 91 % |
| field 19:30 | 34 % | 34 % | 92 % |
| field 23:00 | 34 % | 98 % | — (nighttime shadow mask empty) |
| `harbour-night-1` | 10 % | 94 % | — |
| valley `NW_FOREST_PATH_66` | 21 % | 2 % | 81 % |
| top-view 19:30 | 23 % | 0,2 % | 64 % |

Noise of repeated frames of one assembly - night views, 94–98 % in ±1. D-Day1 quenches the haze 8–19 %, with low sun - up to 36 %. **Reason:** the shadow of the sun is not the same as the darkness of the sky. The ray to the far slope passes through the shadows of trees, houses and hills, and in these segments the1 the sky is visible, but the sky is visible. In 19:30, almost the entire valley lies in the shadow. That's the risk the Brief called a stop condition. I didn't do a pickup; smog-fly 1.

**Options** (decision):
- **D1 nearer 30 m:** D1 only at the beam-beam 30 uh, next thing, like now. The distant pixels do not change in construction, and in the forest and cave the shadow lies closer to 30 m (in stripes: 80–100 % of shadow). But 30 m is the constant of the fence, not the metering: at the edge of the strip, a seam may remain, and the air in the shadow of a house in the market closer to 30 m will still lose the sky.
- **D2 - sky-sight GI end-beam.** The source is the same as the surfaces (as DFAO UE, SH test Frostbite): the air near the cave wall is dark, at the far slope in the open air - light. Price - search for a sample per pixel in the haze passage (0,03–0,08 ms, more than the +0,02 threshold - you need a passage in half resolution). Risk is the sky at one point on the whole beam: the ray from the cave outwards will be completely dark.
- **D3 - the volume of visibility of the sky by samples** (froxels:)fair and for rays through the mouth, but this is a new system.

Clips of part G are removed without editing the haze, blue veil in the shade under addiction in them is a known defect.

## Smoke in the shade: done, circle 3 (12.11.2026) - D4 "in the sky by camera"

User choice 12.11.2026 clip-and-leaf circle 2 The path "Across the sky by the" camera (D4, the plan above). Designed:
- `fog_sky_vis.comp` — 64 beam-for-frame from the camera point, alpha test as in the sample beams, exponential average τ = 0,5 s, reset when the camera jumps more than 3 m;
- `scene.fogSkyVis` read the version of the `fog3d_hq_sky` haze and `main.frag`;
- `renderer_fogsky.cpp` — it is included with GI samples and with a track tracer;
- `visCam` habituation (`fog_sky_vis`).

**Without GI - the previous frame.** `veil.bench` with `deterministic on`, circle 2 vs circle 3: 3 frames from 8 are bit the same the other two differ in 3–116 pixels to 1 level. This is the noise of repeated runs: the same code without GI, the circle 1 against the circle 2, gives up to 269 pixels and up to 3 levels. The `Fog-sky` pass without GI is not put, the haze has the former pipeline, the transparent one has multiplication by 1.

**`visCam` speciesly** (average of the last second in place):

| Type | `visCam` | further 30 m within ±1 from 255D4 circle 2 (unaddicted) |
|---|---|---|
| `cave-day-1` | 0,002 | — (0,7 % frame) |
| `cave-day-2` | 0,03 | — |
| `forest-1` / `forest-2` | 0,15 / 0,13 | 2 % / 8 % |
| `valley-1` (edge `PATH_66`) | 0,14 | 8 % |
| `market-day` (house-space) | 0,42 | **56 %** |
| `harbour-night-1` | 0,62 | 100 % (at night the shadow of the sun is empty, D4 fails) |
| field 12:00 / 19:30 / 23:00 | 0,52 / 0,50 / 0,52 | **63 %** / **67 %** / 100 % |
| top-field 19:30 | 0,55 | **14 %** |
| open point `NW_TROLLAREA_RITUALFOREST_18`, two glances | 0,34 / 0,46 | no depth; entire frame 90 % / 81 % (second view camera hits slope) |

**The fence didn't pass, stop.** In open views, further than 30 m, within ±1 only 14–67 % of pixels at the threshold 90 %. **Reason:** in the open, the camera sees only 40–60 % of the upper hemisphere on the body corner, and hills, trees and houses near the horizon cover about half of the sky. The plan waited for `visCam` near 0,9–1 in the open. So D4 it removes about half the difference between D and D1: 4–18 The percentage of its brightness during the day, with low sun - more. Linear mixing by design; no scaling or scalings were added.

**In the shadows, partly.** Share of haze in shadow to curve (estimate: light of surfaces from frames without scattering the circle 2 and average shadow brightness "up to | after"): `forest-1` 71 → ~46 %, `forest-2` 61 → ~38 %, `cave-day-1` 72 → ~13 %, `cave-day-2` 55 → ~7 %. The veil cave leaves almost all (`visCam` 0–0,03). In the forest at `visCam` 0,15 remains a noticeable fraction: the complete multiple scattering there is four times brighter than the shadow, and 15 % of it is another half of the brightness of the shadow. List `step-2/eye-haze.jpg`: "adjustment, circle 2 | habituation + D4" four angles and open views. C.D4 shadow darker, and the habituator in the forest and the cave rests on the ceiling 2,5 (was 2,1–2,4).

**Options** (decision; didn't pick up):
- **V1 - "sky overhead".** Only the rays above the given angle above the horizon. Crohns and vaults of the cave cover the zenith, and hills and houses near the horizon - no. The open area will be close to 1, the forest and cave will remain low. The angle must be called: it is a determination constant, not a measurement.
- **V2 - cosine weight**, it's like the irradiation of a horizontal platform. Hills up to 15° above the horizon cover the cosine about 7 % of weight against 26 % at the body angle. Evaluation for an open space -- 0,8–0,9for the forest 0,2 (Z6 parsing). The haze in the open will still shift by 1–4 %, the fence 90 % is questionable.
- **3 - normalization for open space:** `visCam` / open space level (field at noon, 0,5 by measurement), no more than 1 - just as the addictive key is taken from the market. Open species - 1, forest - 0,3, cave — 0–0,06. This is the calibration that plan D4 provided.
- V1 and2 change the definition `visCam`B3 - The scale. The passage and shaders are the same.

Clips of the circle 3 off-date4 how.

**In time** ( `c3-eye` magazine, clip passes; τ = 0,5 s):

| Passage | `visCam` second-by-second | multiplier, steps |
|---|---|---|
| `forest-walk`: cliffside | 0,18 → 0,17–0,19 crowned → 0,18 | 1,4 → 2,5 → 1,7 |
| `cave-walk`: the path to the mouth → deeper → out | 0,19–0,27  0,18 at the mouth → 0,01 inside → 0,06 → 0,12 → 0,20–0,24 | 0–0,3 → 2,5 → 0,2–0,8 |

The path near the cave and the slope in front of the forest are not open places: rocks and trees cover 75–80 % of the sky, `visCam` there is almost like in the forest (0,18–0,27). Therefore, the haze in the forest passage almost does not change; she's changing in a cave (0,2 → 0). Smoothly, except for two shots: `face wp` deploys the hero instantly, the camera flies behind him more than 3 m the reset is triggered, and `visCam` jumps on 0,19–0,23 (in the cave 0,18 → 0,01 at the mouth  0,18 → 0,27 on the slope). There is no instant camera reversal in the game; on the cut, it's a planned reset.

**GI benchmark.** `gi-eye-check.sh` post-4: common thresholds passed (77 % of cells 76premises 80 percentage 80), hot cells of two shaded angles - no `cave-day-2` 1,93 → 2,05 at the 1,98, `forest-2` 1,31 → 1,47 at the limit 1,36. The medians of the cave are moving away from 1 (`cave-day-1` 0,90 → 0,87). Night angles and rooms have not moved (`interior-night-2` 1,41, `cave-night-1` 1,06, `harbour-night-1/2` formerly).

A pair of runs - the base of the circle 2 (And the smog is the same as) the smog, and the smog is the same as the smog4And he's the same GI and the standard. The light of the sky in the air is a common component of both. Without it, the relations in the shadow diverge from 1 in the same way as after the veil in the 2 circle: the light GI cell becomes lighter than the standard, the dark one becomes darker. The base was resaved by the rule of the circle 3 (`gi-main-eye-cmp-all.txt`, the former - `gi-main-eye-r2-cmp-all.txt`, explanation — `gi-main-eye-README.txt`). I didn't change my thresholds. Rerun with new base - **ok**: 77 % / 80 %, rotation 1,2 %, attenuation 967 ms. The new watchdog of habituation in `gi-eye-check.sh` (remark F5: `gi-eye-guard.bench`, `gi-eye-guard.py`) – the 0,02 market (0 ±0,05), `cave-day-1` 2,50 (circle 2: 2,21 ±0,3, no higher than 2,5), no GI journal.

**The price is also above the threshold.** `perf.sh`, five seats, 2560×1440, `-rt 1 -gi 1`, `JIVAT_GPU_PASSES=1`, habituation off; circle 3 circle 2:

| Place | `Fog-sky`, ms | `Fog`, ms (circle 2) | haze together, increase | all GI, ms (circle 2) |
|---|---|---|---|---|
| market | 0,026 | 0,118 (0,097) | +0,047 | 1,065 (1,060) |
| harbour | 0,026 | 0,124 (0,101) | +0,049 | 1,124 (1,120) |
| forest | 0,064 | 0,132 (0,105) | +0,092 | 1,060 (1,062) |
| interior | 0,026 | 0,101 (0,088) | +0,039 | 0,978 (0,966) |
| combat | 0,023 | 0,117 (0,098) | +0,042 | 1,052 (1,055) |

Threshold - +0,02 ms; came out +0,039…+0,092. `Fog-sky` — one group of 64 rays, delaying one SM: 0,023 ms almost everywhere and 0,064 in the forest, where the alpha test passes many crowns. Smoke rose in price at 0,013–0,027 ms: at each segment of the cycle, a sample was added `fogLutMs`. Acceleration is possible (16 rays per frame at the same τ: noise after the average ≈ 0,02; sample table only on shaded segments, but this is)the next circle together with the choice of the option `visCam`.

### Acceptance clips (circle 3)

Three runs `gi-accept.bench` s4:less GI, GI with `JIVAT_EYE=0`, GI with habituation. Run without GI reshot: his frames do not match the circle 2 - encoding and NPC, the path code without GI is the same. Slugs "without GI | GI | GI + addictive"  12 clips: `/mnt/shared/gothic-ai/gi-eye/2026-11-12/clips-3/` and `.bench/gi-eye/2026-11-12/clips-3/` in worktree. The clips of the 2 circle lie next to the `clips/`. Multiplier and `visCam` from the magazine during recording. "Brightness x is" the ratio of the average brightness of a third of "GI + addiction" to a third of "GI" on the screen, not the steps.

| clip | multiplier, steps | `visCam` | brightness × | noticed |
|---|---|---|---|---|
| `interior-night` | 0 | 0 | 1,00 | as GI |
| `hut-day` | 0,8…2,4 | 0 | 1,3…2,7 | the cabin is bright, there is no veil |
| `harbour-night` | 0 | 0,59…0,71 | 1,00 | as GI |
| `harbour-night-walk` | 0 | 0,39…0,65 | 1,0 | as GI |
| `forest-day` | 2,4…2,5 | 0,13…0,17 | 2,5…2,6 | the blue-colored veil in the depths of the forest has almost gone; far-slope in the sun without change in eye |
| `cave-day` | 1,7…2,5 | 0…0,01 | 1,8…2,7 | cave walls without blue, texture reads; there's no fire at the lights |
| `cave-night` | 0…0,5 | 0…0,01 | 1,0…1,25 | night-night; cave slightly lighter than GI when there is no fire in the frame |
| `forest-walk` | 1,4…2,5 | 0,12…0,55 | 1,8…2,7 | at 2 second, the camera passes through the barrel behind the (hero in all thirds); `visCam` jumps off-screen when the hero is turned (reset) |
| `cave-walk` | 0…2,5 | 0,01…0,28 | 1,0…2,6 | input: frame lights up beyond 2–3 s; output: darkens beyond 1 s; the jerks of brightness at instant turn of the hero are in all thirds, they are more habitual in the absolute, because the frame is brighter |
| `cave-mouth-turn` | 1,8…2,5 | 0…0,01 | 2,1…2,9 | multiplier breathes when viewed in the mouth and in the wall, smoothly |
| `forest-turn` | 2,1…2,5 | 0,14…0,16 | 2,3…2,6 | `visCam` the change does not change (0,14–0,16): it does not depend on the look |
| `market-day` | 0…0,55 | 0,39…0,46 | 1,00…1,26 | as in the circle 2: when you turn to the shaded side of the area, the multiplier grows to +0,5 (lead F1 solution: measurement property, in constraints) |

No black frames, one third in synchrony (the same time frames on the viewing sheets). Smoke jumps on the shadow boundary in the clips are not visible, except for the reset during the flight of the camera (`forest-walk`, `cave-walk`).

##  4 circle: the sky above your head and the measurement of addiction according to the rules of the industry (12.11.2026)

 12.11.2026"user request: Let’s adjust to industry standards". Circle 3 - the basis. This circle first brings haze, then changes the **measurement** habituation. The current, ceiling, speed, key of the night, switch and multiplier location remain.

### Smoke: solutions of the leader in a circle 3

- **`visCam` — sky above head (B1):** rays only in the cone 45° around the zenith, evenly along the body corner inside the cone. The number answers the question "is there a roof over the camera": the crowns and vault of the cave cover the zenith, distant hills and houses near the horizon - no. The angle is given in meaning, others do not try. Expectation: field, port, top view, market - no less 0,9; forest 0,25; cave--- no more 0,05.
- **Cost:** 16  `fogLutMs` is read only on shaded beam segments (and only if `visCam` < 1). Threshold for `Fog-sky` and adding haze together - +0,03 ms.
- **Reset:** all 256 directions are launched at once.

### How to measure exposure in the industry

- **Unreal** ([Auto Exposure](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine)):
  - histogram of the logarithm of brightness in the 64 basket;
  -  `Low/High Percent` percentile window, `Min/Max EV100` bounds, up and down speeds in steps per second;
  - constant compensation and compensation curve from the average EV scene, the measurement mask;
  -  `r.AutoExposure.IgnoreMaterials` experimental mode: Measurement considers each surface to be white diffuse. Albedo is limited from the bottom of `MinBaseColorLuminance` = 0,01,  `LuminanceScale` = 0,18 ([ cvar wikis by source UE 5.4](https://indxzero.github.io/ue544cvarwiki/articles/r.autoexposure.ignorematerials.minbasecolorluminance) no official page).
  - Local Exposition – a separate system over a common.
- **Unity HDRP** ([Exposure](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/reference-override-exposure.html)):
  - modes - on average, on histogram, curve;
  - measurement - medium, point, center-weighted, masked;
  - boundary and percentile window; slower to the dark than to the light.
- **Narkowicz, «Automatic Exposure»** ([2016](https://knarkowicz.wordpress.com/2016/01/09/automatic-exposure/)):
  - the average frame is knocked down by small bright and dark spots, so take a histogram with a window: dark 50–80 % and light 2–20 % are discarded;
  - it is better to measure **lighting**, not brightness: white and black walls under the same light give one measurement, glare is not involved;
  - measurement takes **straight after**, to particles, transparent and glow - without feedback and dependence on effects;
  - the compensation curve leaves the darker scene lighter.
- **Chapman, "Dynamic Local Exposure"** ([2017](https://john-chapman.github.io/2017/08/23/dynamic-local-exposure.html)): measurement usually after the passage of light.

### What was different about our measurement

| | Standard | We have (circles 1–3) |
|---|---|---|
| What they measure | lighting, without material | the brightness of the frame: depends on the (albedo field at noon +0,3…+0,7) |
| Where in the shot | after opaque and haze, up to particles | after the fire, the fire was in the fire |
| Summary | window-histogram | geometrical skyless |
| Borders | Min/Max EV | the ceiling and the +2,5 ceiling are left behind |
| Compensation | curved | key-full - left behind; ⅔ — reference (B) |

### Action

- **And.** Measurement is transferred after haze, to transparent: particles, fire, water and glass do not enter it. Illumination is measured: the brightness of the pixel / the brightness of its albedo (`textureAlbedo` from the G buffer is the albedo by which light is multiplied), not less than 0,01, × 0,18. Smoke enters as is, the sky is still excluded. Keys are measured by the same rule: day - market at noon, night - fields in the middle of the day 23:00.
  - Expectations:
    - the field and the market at noon are not more than a multiplier +0,15;
    - forest and cave during the day - not less than the circle 2 minus 0,3 (`forest-1` +2,11, `forest-2` +1,83, `cave-day-1` +2,21, `cave-day-2` +2,39);
    - the fire in the frame changes the multiplier no more than 0,1;
    - night 0…+0,35.
- **B.** Histogram window – an experience with a rule of choice, named in advance.
  - Windows: 0–100 % (as it was), 10–90 % (silence of engines), 50–95 % (Narkowicz).
  - Take the window with the smallest swing on the turn in the forest among those who hold the expectations of A in the forest and the cave. If none of them except 0–100 % holds it, it remains 0–100 %.
- **V.** Help without code: incomplete compensation of the gap; "sample-measuring"  GI.

## Circle 4: done (12.11.2026)

**Outcome:** three expectations did not agree - by the rule it is a stop with numbers, clips are removed.
- The sky above the head (part of 0) gave open spaces 0,86–0,87 instead of at least 0,9, forest 0,31–0,37 instead of no more 0,25.
- Measuring the illumination (part A) did not remove the field rise at noon: +0,80 and +0,91 steps while waiting for no more +0,15.
- The price of haze above the threshold +0,03 ms: in the forest +0,079, indoors +0,032. * 5 (F1 review): It was written here that the price held; after the 5 circle - +0,069 forest, the rest of the +0,010…+0,023, see "Circle 5".*

Hold the forest and cave, fire, market, a way without GI, Mac.

### Part part 0. Smoke: sky above head (B1)

Cone 45° around the zenith, evenly over the body corner; 16  256 directions for 16 frames, on the reset frame - all 256 at once. `fogLutMs` it is only read in the shaded sections and only when `visCam` < 1; formula4 same.

| Type | `visCam`,  3 (all hemisphere) | circle 4 (cone 45°) | further 30 m in ±1, circle 4 vs. circle 2 (without D4) |
|---|---|---|---|
| `cave-day-1` / `cave-day-2` | 0,002 / 0,03 | **0,000 / 0,000** | — |
| `forest-1` / `forest-2` | 0,15 / 0,13 | **0,37 / 0,31** | — |
| `valley-1` (edge) | 0,14 | 0,32 | 12 % (edge, frame in sheet) |
| `market-day` | 0,42 | **0,87** | 94 % |
| `harbour-night-1` | 0,62 | 1,00 | 100 % |
| field 12:00 / 19:30 / 23:00 | 0,52 / 0,50 / 0,52 | **0,86 / 0,87 / 0,86** | 93 % / 90,0 % / 100 % |
| lobar 12:00 / 23:00 | — | 1,00 / 1,00 | — |
| top-field 19:30 | 0,55 | **0,62** | 24 % |
| open-pointed valley, two eyes | 0,34 / 0,46 | 0,69 / 0,80 | no depth; frame 96 % / 81 % |

- **The expectation didn't match.** Open spaces, except for the port and Lobar field, are 0,86–0,87 instead of at least 0,9: at the Onar field, a large tree crown comes into the cone above the camera, at the market - eaves and roofs. A top view and an open dot (0,62–0,80) stand near trees and a slope. Forest 0,31–0,37 no more 0,25: crown lumens at the zenith are wider than average 20 % (Z6 parsing). Species with `visCam` ≥ 0,95 there is no stain of darkness (in the night 100 %, but at night D4 fails). On 0,86–0,87 species, the far haze is ±1 at 90–94 % pixels.
- **Shadow**, the proportion of haze to the (curve estimate as in a circle 3):

  | Racource | circle 2 | circle 3 | circle 4 |
  |---|---|---|---|
  | `forest-1` | 71 % | ~46 % | ~55 % |
  | `forest-2` | 61 % | ~38 % | ~45 % |
  | `cave-day-1` | 72 % | ~13 % | ~15 % |
  | `cave-day-2` | 55 % | ~7 % | ~6 % |

  In a cave like a circle 3; there are more veils in the forest because `visCam` has grown to 0,31–0,37.
- **No GI** — within repeat noise: 0–203 pixel, up to 3 levels, as in the same code.

### Part A. Lighting measurement after opaque

It is frozen after the smoke, until transparent. Illumination of the pixel = brightness / max(albedo brightness, 0,01) × 0,18. The sky is out, the haze enters as is.

| Type | level, EV of illumination (window 50–95 %) | circle-multiplier 4 | circle 2 (brightness) |
|---|---|---|---|
| `market-day` | +1,59 (key) | 0,01 | 0 |
| lobar 12:00 | +0,80 | **+0,80** | +0,28 |
| field 12:00 | +0,69 | **+0,91** | +0,70 |
| `forest-1` / `forest-2` | −1,88 / −0,97 | 2,50 / 2,50 | 2,11 / 1,83 |
| `cave-day-1` / `cave-day-2` | −1,67 / −1,77 | 2,50 / 2,50 | 2,21 / 2,39 |
| `hut-day-1` / `hut-day-2` | +0,60 / −0,33 | 1,00 / 1,94 | 0,75 / 1,39 |
| `stable-day-1` | −0,75 | 2,35 | 1,64 |
| `cave-night-1` | −2,22 | 0,27 | 0,33 |
|  23:00 (field key of night −2,0) | −1,61 / −2,43 | 0 / **+0,48** | 0 / +0,33 |
| port streets, courtyard, market at night, houses with fire | +1,5…−0,14 | 0 | 0 |

- **Keys** in new units, the same rule: day - market at noon, +1,59 → **+1,6** (was −3,0 in brightness); night – fields in 23:00, −1,61 and −2,43 → **−2,0** (was −6,6).
- **Fire:** `cave-day-2`  −1,792 particles, without −1,792 particles, again −1,794 with them - 0,000–0,003 (difference expectation ≤ 0,1). The fire is no longer in the measurement.
- **Forest and cave** hold the waiting (+2,5 at the threshold 1,5–2,1).
- **Expectations didn't match:**
  - Fields at noon: +0,80 and +0,91, waiting no more +0,15. The reason is not in the albedo: in the frames of the fields there is a real shadow (the crown of a large tree in the Onar field, the shadow of bushes and the slope), and the key is the market, where almost the entire frame is a sunlit paving stone and walls. Measurement on the frame raises any frame where the shadows are more than in the market.
  - Onara field at night - +0,48 at +0,35 threshold: night key - the middle of two fields, Onar below the average.

### Part B. Histogram window -- as a rule

| Window | keys day/night | `forest-1` | `forest-2` | `cave-day-1/2` | field 12:00 | `cave-night-1` | turning in the forest: Span / step for 1 s | at mouth: swing/step |
|---|---|---|---|---|---|---|---|---|
| 0–100 % | +0,32 / −3,31 | 2,50 | 2,27 | 2,50 | 0,29 / 0,75 | 0,32 | 0,51 / 0,51 | 1,00 / 1,00 |
| 10–90 % | +0,27 / −3,17 | 2,50 | 2,44 | 2,50 | 0,28 / 0,74 | 0,71 | 0,34 / 0,34 | 1,02 / 1,02 |
| **50–95 %** | +1,59 / −2,02 | 2,50 | 2,50 | 2,50 | 0,80 / 0,90 | 0,25 | **0,21 / 0,21** | 1,13 / 0,72 |

All three windows hold expectations for the forest and cave. The rule is the smallest swing on a turn in the forest - chooses **50–95 %** (Narkowicz): 0,21 steps versus 0,34 and 0,51. This window is worse than others in the fields at noon (+0,8…0,9 vs. +0,3…0,75), but the rule doesn't say anything about them; branch 50–95 %.

### Part B. Help for decision (without code)

- **Incomplete compensation of the gap** (50–95 % window, recalculation by magazine and linear frames GI):

  | Racource | multiplier / ⅔ | shadow from 255: GI / full / ⅔ |
  |---|---|---|
  | `forest-1` | 2,50 / 2,31 | 7 / 18 / 17 |
  | `forest-2` | 2,50 / 1,71 | 7 / 18 / 13 |
  | `cave-day-1` | 2,50 / 2,18 | 5 / 13 / 12 |
  | `cave-day-2` | 2,50 / 2,24 | 4 / 10 / 9 |
  | `hut-day-2` | 1,93 / 1,28 | — |
  | `stable-day-1` | 2,34 / 1,56 | — |
  | field 12:00 | 0,90 / 0,60 | 11 / 15 / 14 |
  | field 23:00 | 0,46 / 0,31 | 6 / 7 / 7 |
  | market | 0 / 0 | 17 / 17 / 17 |

  At the turn in the woods sweep ⅔ — 0,98 a the steps (at full-scale 0,21Because the full multiplier is up against the ceiling 2,5), at the mouth- 1,58 against 1,13. Fields rise less (+0,6), but breathing is stronger.
- **Measurement "in place" on GI samples from the hero** (incident light exponometer: from)the journals it is not obtained - they do not contain irradiation samples. Need your own passage: search for samples in the hash around the hero, as in `probe_ambient.frag`, and their irradiation in six directions. This is one small computational pass (0,01–0,02 ms score) plus the "irradiation → key" calibration by market and field. It does not depend on the look and shadows in the frame; the field at noon and the market under the sun would give one level.

### Part G. Checks, price, Mac, clips

- **`gi-eye-check.sh`** — ok without resaving the base: 77 % of cells, premises 80 % (76 / 80), hot cells within (`cave-day-2` 2,06 limiting 2,10, `forest-2` 1,37 with 1,52).  67 ms response, 1,4 % rotation, 967 ms. Watchdog for new keys (`cave-day-1` 2,50 ±0,3):  0,03 market, `cave-day-1` 2,50, no GI journal.
- **The price of haze** (check, get used to it off):

  | Place | `Fog-sky` (circle 3) | `Fog` (circle 2  3) | round 2 |
  |---|---|---|---|
  | market | 0,012 (0,026) | 0,112 (0,097 / 0,118) | +0,027 |
  | harbour | 0,011 (0,026) | 0,113 (0,101 / 0,124) | +0,024 |
  | forest | 0,044 (0,064) | 0,139 (0,105 / 0,132) | **+0,079** |
  | interior | 0,012 (0,026) | 0,109 (0,088 / 0,101) | **+0,032** |
  | combat | 0,010 (0,023) | 0,106 (0,098 / 0,117) | +0,018 |

   +0,03 ms threshold holds three seats out of five; indoors, on the edge, in the woods — +0,079. Addicted (`perf.sh`, separate run): `Eye-meter` 0,040–0,042 ms measurement (pass threshold 0,05;  1 was 0,025, albedo sample was added,)all GI 0,98–1,12 ms (threshold 1,5). Forest roads twice: alpha test crowns in `Fog-sky` (0,044 ms) and many shaded segments in the haze - each now two samples of the table. All GI 1,00–1,13 ms.
- **Mac** (Metal, without GI, `veil.bench`): game started, 8 frames MSL assembled for 203 shaders, 135 piplins, failures 0.
- **Clips** `clips-4/` (`/mnt/shared/gothic-ai/gi-eye/2026-11-12/clips-4/`, `.bench/gi-eye/2026-11-12/clips-4/`): all three runs have been reshooted because the walkway into the forest has changed. Against `clips-3`:

  | clip | multiplier, steps | `visCam` | brightness × against GI | changed |
  |---|---|---|---|---|
  | `interior-night`, `harbour-night`, `harbour-night-walk` | 0 | 0 / 1,00 / 0,57…0,99 | 1,00…1,03 | before |
  | `hut-day` | 0,6…2,5 | 0 | 1,3…2,8 | lighter at a dark corner (light: dark boards no longer pull the measurement) |
  | `forest-day` | 2,5 | 0,32…0,34 | 2,5…2,7 | the bluish haze in the depths of the forest is greater than in the circle 3 (`visCam` 0,33 instead 0,15) |
  | `cave-day` | 1,4…2,5 | 0 | 1,7…2,7 | it's like a 3 circle, no blue; fire multiplier doesn't move |
  | `cave-night` | 0…0,71 | 0 | 1,0…1,3 | **when you look at the dark wall, the multiplier reaches +0,71** (nightly waiting, no more +0,35) |
  | `forest-walk` | 1,8…2,5 | 0,22…0,76 | 2,0…2,9 | camera no longer flies into the slope. At the beginning, **flat-plane checkered** is visible in all three thirds of the legs, and without GI, too. It is a world object in the hollow of `PATH_67` (the hero was stuck there), not a camera; water is at a low angle or face without texture, the frames did not find out |
  | `cave-walk` | 0…2,5 | 0…0,97 | 1,0…2,6 | `visCam` at the entrance of 0,97, in the cave 0 - haze in the cave goes away along the way, without jumps |
  | `cave-mouth-turn` | 2,0…2,5 | 0 | 2,1…3,0 | breathing slightly less (2,0…2,5 vs 1,8…2,5) |
  | `forest-turn` | 2,05…2,5 | 0,32…0,41 | 2,2…2,6 | `visCam` on the turn 0,32–0,41 is the noise of 16 rays per frame at τ = 0,5 s (σ ≈ 0,03), not a look: the directions of the rays are set in the world |
  | `market-day` | 0…0,78 | 0,89…0,91 | 1,00…1,38 | when turning to the shaded side - to +0,78 (circle 3: +0,55): the window 50–95 % more responsive to shadow in the frame |

  No black shots, one-third in synchrony. The snatch of the hero’s instant reversals is in all thirds.


## Circle 5: Review remarks, haze price, grey plane (12.11.2026)

View unchanged: cone, window, keys, stroke and formula D4 same. Re-shot only `forest-walk`.

- **F2, `state.vis` baseless.** The skywalk now remembers whether it was walking in the last frame (`fogSky.ranLast`). The first run after creating a buffer and any start after the frame without a pass (no ray scene, the passage is off) goes with a reset: all 256 directions and the value of the frame without mixing with the old one. Experience with the delay of building TLAS per frame requires a debugging patch in the engine, it was not put. In the magazines of circles 3–4 (6 runaways 66 lineage `fog_sky_vis`) no NaNno meanings outside 0…1.
- **The price of haze in the woods.** The `fogLutMs` sample at the beginning of the shaded segment is taken from the previous sample when it was at the same point. But the segments in the cycle are maximum: shaded always comes after illuminated, and its beginning was not read before. Repeat only works at the segment from the camera itself: there is a value — 0. The number of samples has not changed, it is one sample per boundary segments.
  - **Bitterness:** under GI, repeating the same code gives up to 1,3 million different pixels and up to 18 levels (GI Before)" | after" - 0,07–1,1 million pixels, up to 23 levels, in the same noise. The frames of different runs beat under GI do not show. The code reuses exactly the value that would have been read.
  - Price, `gi-eye-check.sh`, five seats:

    | Place | `Fog-sky` (circle 4) | `Fog` (circle 4  2) | round 2 |
    |---|---|---|---|
    | market | 0,012 (0,012) | 0,108 (0,112 / 0,097) | +0,023 |
    | harbour | 0,011 (0,011) | 0,111 (0,113 / 0,101) | +0,022 |
    | forest | 0,044 (0,044) | 0,130 (0,139 / 0,105) | **+0,069** |
    | interior | 0,012 (0,012) | 0,097 (0,109 / 0,088) | +0,021 |
    | combat | 0,008 (0,010) | 0,100 (0,106 / 0,098) | +0,010 |

    The forest remains above +0,03 ms: more than half of the increase is the alpha test of crowns in `Fog-sky` (0,044 ms), the rest is the table samples on frequent shaded segments. No further optimization (decision of the leader). All GI 1,00–1,12 ms with a 1,5 ms.
- **F3–F5, habituator** (`gi-eye-guard.bench`, `gi-eye-guard.py`, in `gi-eye-check.sh`):
  - **F3:** night cave `cave-night-1` - multiplier +0,27 ±0,3;
  - **F4:**  `cave-day-1` is measured to the ceiling (`scene` −1,67 ±0,3), multiplier is separately not "higher than 2,5"; on each species the multiplier is equal `clamp(ключ − замер, 0, 2,5)` ±0,05;
  - **F5:** without GI, the `forest-1` frame without a hero with `JIVAT_EYE=1` and `=0` with `deterministic on` are bitwise equal (from the perspectives of parsing only it is bitwise stable between runs);
  - speed and reset guard does not check - recorded in the script;
  - run: 0,030, `cave-day-1` measurement −1,724 and 2,500, `cave-night-1` 0,285, without GI frames are beat-to-bit equal — **ok**;
  - **breakages blush:** `KeyNight = KeyDay` — `cave-night-1: multiplier 2.500, not 0.27 +-0.3`; `MaxEv = 2.2f` — `cave-day-1: multiplier 2.200 != clamp(key - measure, 0, 2.5) 2.500` (edits locally in temporary worktree, without commit).
- **F6, grey-plane `forest-walk`.** It disappears at `view hide movable` and remains at `view hide static`. This is **moving-piece** in the hollow of `NW_FOREST_PATH_67` — with a grille and fire, in the form of a roast or hearth. The camera in 2,5 m behind the hero who ran out on 2 s, stood close to him and saw a flat face. Script defect, not world or engine; the name of the subject by the bench commands is not received. The hero now runs out on 1,2 from (returns to the same point), there is no plane in the frame. `forest-walk` it is reshot in three runs and replaced with `clips-4/` (storage and storage `.bench/`).
- **`gi-eye-check.sh`** — ok: 77 % / 80 %, response, turn, fade in normal, watchman ok. Mac (Metal, without GI) — 8 frames, 135 piplins, failures 0.

**Unconverted after the circle 5:**
- `visCam` open spaces in place of 0,86–0,87  0,9;
-  0,31–0,37 forest instead of 0,25;
- midday +0,8…0,9;
- price of haze in the forest +0,069 ms at the threshold +0,03 - in the "Limits", with all GI 1,00–1,12 ms from the 1,5.


## Circle 6: transparent haze, watchman, remnant of revue (12.11.2026)

### The Smoke of the Transparent: The Design

**What's wrong (circle revue 5, F2).** `fogOwnDepth`  `main.frag` is the haze of its depth near surfaces that do not write depth. It multiplied all the multiple scattering by `visCam`, that is, it considered the entire ray to be transparently lying in the shadow of the sun. `fog.frag` for opaque extinguishes only shaded segments. Under the roof (`visCam` ≈ 0) the far transparent would lose all the multiple scattering, and the opaque next to it would retain, and between them there would be a seam.

**Who takes it `fogOwnDepth`** (coded, `materials_common.glsl`, `MAT_FOG`):
- transparent (`FORWARD`): particles, smoke, glass and other materials `Transparent`;
- glow (`EMISSIVE`, except `MULTIPLY`) - only transmission, it has no multiple scattering;
- ghosts (`GHOST`).

**Water is not.** Materials `Water` he writes the depth (he does not turn off the record `Shaders::materialPipeline`), drawn before the passage of the haze (`drawGWater`), and it's a haze `fog.frag` - with bits of the shadow of the sun and D4shore-like. Seam "water | " shore4 so it shouldn't be. This is being checked by the frames below.

**Options for transparency:**
- **shadow-bit passway** (`occlusionLut`, R32UI, 32 step of the beam from the camera to an opaque surface behind the pixel; they're written by `fog3d.comp` or the epipolar passage VSM) and take the fraction of the lights -- one sample from the image and counting bits per fragment;
- to consider shaded segments to their depth as `fog.frag`: more precisely for transparent, far from the surface behind it, but you need a depth of opaque (in transparent, transparent except for particles, it is not tied) and a cycle with samples of the table on each fragment is expensive for particles with overlap;
- save a share of the haze passage into a separate image - you need a record from a fragmented shader of the haze (the variant is created on the Metal).

**First chosen.** Multiple scattering of the transparent × `visCam + (1 − visCam) · доля освещённых битов`. The fraction of bits is uniform over the beam; the proportion of multiple scattering in `fog.frag` is weighted by its increase in depth. For haze close to the chamber, the scattering increases with distance almost linearly, and these lobes are close. For the transparent far ahead of the opaque, a fraction of the entire beam is taken, and not a part of it to the transparent one - this is the named approximation. Without GI `visCam` = 1, bits are not read, multiplier is exactly 1, frame is the same. Price: one sample of `imageLoad` and `bitCount` per transparent fragment;  `L_FogOcc` = 22 binding in haze-free materials, without GI - plug 1×1.

### Circle 6: done

- **The smoke of the transparent.** `fogOwnDepth` (`main.frag`) under GI takes multiple scattering × `visCam + (1 − visCam) · доля освещённых битов` of the pixel beam (`occlusionLut`, binding `L_FogOcc` = 22 in materials with haze, cap 1×1 without volume haze). Without GI, bits cannot be read, multiplier is exactly 1.
- **Water, no seam, no seam.** Three types of daytime GI (`step-2/eye-water.jpg`, "up to | after", with addiction) under the canopy of a hut in the sea view port (`visCam` 0,36), under the crown at the Onar pond (0,26), an open embankment (1,00). The difference "distant water - neighboring shore", the average brightness on the screen from the 255:

  | Type | without GI | GI up to | GI after |
  |---|---|---|---|
  | port-port | +13,9 | +13,8 | +13,8 |
  | pond-crown | +10,6 | +10,1 | +10,1 |
  | pristine | +29,1 | +28,6 | +28,6 |

  Distinction from the path without GI is no more than 0,5 from 255 (threshold — 2). Water writes depth, and haze puts on it `fog.frag` same bits and D4shore. Transparent on these views is not far away, and editing them does not change: frames "up to | after" without getting used to coincide in average brightness (59,6 / 59,6 in the port).
- **The transparent one didn't turn blue near.** `cave-day-2` (fire and smoke) and `forest-1`: average brightness of the "frame | after" 37,5 / 37,5 and 44,0 / 43,8 (addicted). On the sheet of the cave wall in the "up" lighter is the flickering of the fire light at the time of the picture, the average brightness is the same.
- **A way out GI** — 1–135 pixels on 1–2 level against the previous code, within the noise of repetitions (up to 269 pixels with the same code). Mac (Metal, without GI): 8 frames, 135 piplins, failures 0.
- **Watchman, F1:**  `hut-day-1` is a +1,00 ±0,3 multiplier, it does not rest on either zero or ceiling. On the branch 1,07.  `KeyDay = 1.0f` breakage (locally, no commit) paints the watchman: `hut-day-1: multiplier 0.465, not 1.00 +-0.3`.
- **Watchman, F5 - unstable.** A broken comparison of a frame without GI with `JIVAT_EYE=1` and `=0` on `forest-1` without a hero twice showed 27–33 pixel levels to 3 levels in crowns and sky. It's noise, not code:
  -  5 `EYE=1` without a journal matched `EYE=0` bitwise, and `EYE=1` with a magazine did not (27 pixels);
  -  6 `EYE=1` without log is also different (27 pixels);
  - two-run `EYE=1` between them `EYE=0` they are the same or different between them 0–6 pixel.
  
  The run is divided into two frame options regardless of the code. Without GI, the addictive only puts the multiplier exactly 1, as it was before it. The threshold of the watchman did not change - the question to the leading: you need a view without crowns and the sky or admission by noise.
- **`gi-eye-check.sh`:** comparison with the ok (77 % / 80 %), response, rotation, attenuation in normal. Watchdog: 0,03, `hut-day-1` 1,07, `cave-day-1` 2,50 (frozen −1,66), `cave-night-1` 0,34 — ok; A broken check without GI is not (see above). Because of her, the check stopped before the price was measured; price withdrawn separately (`perf.sh`, five seats, habituation included):

  | Place | `Translucent`, ms (circle 4) | `GWater` (circle 4) | `Reflections` (circle 4) | whole GI |
  |---|---|---|---|---|
  | market | 0,004 (0,004) | 0,033 (0,030) | 0,069 (0,070) | 1,06 |
  | harbour | 0,004 (0,004) | 0,034 (0,034) | 0,070 (0,071) | 1,12 |
  | forest | 0,007 (0,007) | 0,062 (0,063) | 0,092 (0,092) | 1,05 |
  | interior | 0,011 (0,010) | 0,015 (0,011) | 0,071 (0,071) | 0,97 |
  | combat | 0,010 (0,009) | 0,015 (0,017) | 0,077 (0,077) | 1,07 |

  Transparent addition – 0…+0,001 ms ( +0,03 threshold), water and reflections – within noise ±0,004. Measurement of habituation 0,039–0,042 ms.

###  6: Leader's decisions and the result of the audit

- **Bite check without GI replaced by noise tolerance.** Frames of a single code without GI diverge by 0–269 pixels to 2 levels so the guard doesn't want more 300 pixels and 3 level `JIVAT_EYE=1` and `=0`. A multiplier other than 1 changes millions of pixels, so that the failure of the path without GI tolerance still catches the.
- **Multiplier in frame (review of circle 6, F2).** The watchman compares `hut-day-1` under GI with habituation and the same kind of `gi-clips` without it: the average brightness should increase by at least 1,25 times. On the branch - in 1,47 times at the +1,07 multiplier of the step.
- **`gi-eye-check.sh` green-green:**  77 % / 80 %, 1,3 % rotation, 967 ms; watchdog - 0,03, `hut-day-1` 1,07, `cave-day-1` 2,50 ( −1,67), `cave-night-1` 0,29, without GI 15 pixels to 2 levels; all GI 0,97–1,12 ms.

## Acceptance (12.11.2026)

The user took the eye addictive and haze in the shade on clips of the 4 (`clips-4`) and field sheet at noon. Measured by light, 50–95 % window, +1,6 and −2,0 keys, 2,5 step ceiling and 45° cone remain as is. Fields at noon on the +0,8…0,9 steps and the residue of haze in the forest (45–55 %) taken in view.

GI the entire 2 step was taken on the same day by the user in a separate response, according to the same clips; record [step-by-step](README.md#steps).  `-rt 1` silence is not switched by this.

## Ceiling of the eye raised to 4 (24.12.2026)

The ceiling of +2.5 came from the darkest daytime cave of the first set. A dense forest of voxel spruces at noon lacks about 4 EV even after its [GI rays were repaired](../../engine/2026-11-16-modern-trees/crown-light.md#5-noon-in-a-dense-forest-24122026), so the eye stopped short and the frame stayed almost black. The user compared frames with both ceilings and chose 4 on 24.12.2026. The keys, the window and the speeds are unchanged.

Median brightness of the frame at the ceiling of 2.5 and of 4:

| View | 2.5 | 4 |
|---|---:|---:|
| `cave-day-1` | 0.090 | 0.128 |
| `cave-day-2` | 0.105 | 0.164 |
| `forest-1` | 0.137 | 0.223 |
| `forest-2` | 0.152 | 0.157 |
| `cave-night-1` | 0.014 | 0.014 |
| forest at night | 0.025 | 0.025 |

Day caves gain 0.6 to 0.7 EV and the old forest up to 1 EV. Nights do not reach the old ceiling and stay as they were. The numbers of +2.5 in the sections above describe the state before this change.
