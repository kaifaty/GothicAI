# Flame on a illuminated wall (point 3 ")

User, 2026-11-13: After testing your fire (8) – make the engine under fire. That's the point 3 [torch-mark](README.md#approach). Here is a breakdown of the cause, method and acceptance.

## What's wrong

Sample of its fire at the "Red Lantern" (["Done"](README.md#done)): along the wall the flame is read, and in front and with 3 m disappears. Plaster after torch is engraved in white, and the additive flame on top of it does not change anything. The original hides it with a halo `ZFLARE6`.

## Reason: by code

**The light of the lamp on the surface** (`shader/lighting/light.frag`):

`свет = альбедо × цвет лампы × lambert × (дальность² / расстояние²) × окно × 0,25/π`

- Brightness is set in units of the screen and does not depend on the time of day.  `max(1, exposure)` multiplier is always equal to 1: the world’s exposure does not exceed the 1/1,5 (`renderer_sky.cpp`, `baseL` = 1,5).
- The inverse square is normalized to 1 at the edge of the range. The torch has a range of 400 cm, the wall in 40 cm from the lamp: multiplier 100.
- Before the tonmapper, it is about 8 × albedo × color. The light plaster comes out about (4,6; 3,1; 2,7).  ACES (Narkowicz) curve already at 4–5 gives 0,96: white, without texture. So day and night.

**Flames** (`shader/materials/main.frag`, `lighting/tonemapping.glsl`):

`пламя = обратный ACES(текстура) × 3 × цвет частицы × min(1,7 × солнце × экспозиция, 6)`

- At night, the multiplier always hits the ceiling 6 (`EmissiveMaxGain`).
- The core of the atlas with the color of the particle 210 gives up to the tonmapper about (9,7; 6,2; 1,7), mid-fire — (3,0; 1,0; 0). ACES and it turns it into a pale yellow and a yellow channel (255, 254, 242) and (249, 230, 12) on screen. The numbers are specified by the atlas calculation in 3B: used to be here (24; 11; 0,7), the color of the particle was miscalculated.
- On the wall: (4,6; 3,1; 2,7) plus the flame after the curve is the same white as a wall without a flame.

**In life** wall-in 40 torch-in 3,5 cd - about 20 cd/m², flame - Hundreds thousand cd/m²: in 50–100 brighter [number — [standard](README.md#the-standard-what-it-looks-like-in-life)]. The eye does not knock the wall white: it adjusts to a bright place. We have a flame-to-wall ratio around 5, and both values lie behind the white point of the curve.

## How other projects handle this

- **Restriction at source.** The Beast watcher at point lamps has a Clamp checkbox: the decline is not higher than 1 near the lamp, "for lamps near the walls" so that the texture does not burn out ([Autodesk](https://help.autodesk.com/cloudhelp/2015/ENU/Beast-SDK-Help/files/GUID-BFB96F25-E6D3-4D62-9018-F8CB557FEBEB.htm)).
- **Local exposition.** UE5 divides the brightness of the frame into a large layer and details and compresses the contrast of a large layer in the lights: the overlight of the lamps goes away, the texture remains ([UEFN, Local Exposure](https://dev.epicgames.com/documentation/fortnite/using-the-lumen-exposure-manager-in-unreal-editor-for-fortnite)). This is a post-processing pass for the whole frame.
- **Reverse square with radius.** In UE, the radius of attenuation only cuts off the contribution, the decline itself is physical ([UE, Point Lights](https://docs.unrealengine.com/4.27/BuildingWorlds/LightingAndShadows/LightTypes/Point)); the bright places are tamed by the exhibition, not the lamp.

## Approach

Three steps done.  3 and 3 are accepted by the user 13.11.2026. Type 3b not separately accepted; it is included in the 3c, which stands above it.

**3?. Limit of light of the lamp near** (done, accepted by the user 13.11.2026). The light of the lamp on the surface to the 0,4 limit remains as it was, above it smoothly bends and the limit does not exceed:

`свет = колено + (предел − колено) × (1 − exp(−(свет − колено) / (предел − колено)))`, knee = 0,4 × limit.

- The unit is the light of a lamp at the edge of its range. The default limit of 30: a torch with a range of 4 m begins to act closer to 1,15 m from the lamp  1 m light changes to 2,5 %, 40 cm instead of 30  100.
- It's a compression of a bright spot for the eye, like a local exposure, but at the source: no pass through the whole frame.
- Only direct light of lamps in the main frame (`light.frag`).  GI samples, surfs and track tracer count physical decline: bounce energy does not change. Comparison with the standard tracer lamps - with `JIVAT_LAMP_KNEE=0`.
- Smoke and steam by the fire already hold their ceiling 1/0,02 (`pfxbucket.cpp`), their editing does not touch.
- The switch is `JIVAT_LAMP_KNEE=0`, the other number sets the limit.

**3b. Flame: brightness, tone, glow.** Atlas and code analysis — [below](#3b-analysis-and-method). Two engine edits and one content:
- **night-strengthening** —  `hdr` field of its effect: the edges of the flame take a small fraction of the gain and remain orange, the core takes everything and goes into white;
- **flashlight** — bloom gives pixels brighter than white than their fraction: around the flame appears a halo instead of removed `ZFLARE6`;
- **flame-color 255** instead of 210: the color multiplied to decoding the Texel and compressed the brightness of the core in 13 times.

**3in. Layer base lamp** (done, accepted by the user 13.11.2026). Discussion — [below](#3c-analysis-and-method). Layer rules the base lamp in place, operation `light` on the id lamp: color, its limit of light near, flickering in the stroke of flame. The red "light torch has" turned orange, the wall of the torch is darker than the other lamps, and the light follows the flame signal.

## 3b: analysis and method

Calculation - `scripts/content/fire/flame_tone.py`: flame atlas passes the formula `mainEmissive` and the tone curve, the output color on the screen in the brightness zones of the atlas. The numbers below are from it.

**Findings.**

- **The color of the particle multiplies before decoding.** `main.frag` multiply the texel by the color of the particle in sRGB, and then translate into light (`обратный ACES × 3`). The inverse curve of one is very steep so 210 instead of 255 cuts the core by 18 %,  13 times 9,7 instead of 128 whites at night. "Core/Middle drops" from 26 to 3,3: flames come out flat.
- **Night gain ×6 one for the whole sprit.** The tone curve works through channels, so ×6 turns orange to yellow. Mid-fire at night (249, 230, 12), during the day when the fire is amplified 1 — (204, 131, 5).
- **On light plaster additive flame is not visible at any brightness.** Plaster at the torch after 3a- (239, 229, 224) on the screen, all channels are left white 16–31 unit. The flame can only add light: it comes out (255, 250–255, 226–250), pale yellow on cream. It's not about the flames, it's about the wall: it needs to be darker and oranger. If the lamp is orange, the same wall is (239, 199, 99), the flame on it - from (252, 237, 105) to white: different green and blue channels. It's a step 3in.

**Form of night amplification** (`particles.d`,  `hdr` field with its effect `visAlphaFunc_S` ADD):

`усиление = 1 + (ночное − 1) × (edge + (1 − edge) × ступень(from, to, яркость текселя))`

- Texel brightness is its brightest channel in white scenes in daytime before (amplification).
- To `from`, Texel takes the share of `edge` night gain, from `to` - all. During the day, the gain is 1, and the field changes nothing.
- At the flame of the torch: `from` 1, `to` 10, `edge` 0,06. The edge and middle are given ×1,3–1,5 and remain orange, the core is ×6 and reaches 128 white.
- Without the field, the effect behaves as before: the rest of the lights of the game do not change.

**Glow** (`shader/bloom/bloom_down.frag`, first step of the Bloom chain):

`вес пикселя = 1 + boost × ступень(from, to, самый яркий канал)`

- Thresholds - in white frame, as the tonmapper will show it taking into account (the habituation of the eye under the skin GI). Default `from` 2, `to` 6, `boost` 10.
- Threshold on the brightest channel, not brightness: the flame is red, its brightness is low by the formula.
- Weight is put after the average of Caris: a single hot pixel still does not flash a spot.
- This is a general edit: all bright spots of the frame will receive glow - lights of lanterns, kernels of spells, glare. The switch is `JIVAT_BLOOM_GLARE=0`, other numbers — `JIVAT_BLOOM_GLARE=<boost>[,<from>,<to>]`.

## 3c: analysis and method

**Findings.**

- **The torch lamp in the base is not white, but flashes between two colors.** Lamp 20160, preset `FIRESMALL`, range 4 m color (184, 122, 107) and color keys "(184, 122, 107) → (152, 54, 54) → → back" 2 keys per second, smoothly. The engine takes color as light without decoding: (0,72; 0,48; 0,42) and (0,60; 0,21; 0,21). The first is pale pink, almost white; second is dark red. There is no orange fire among them, and the bar of the lamp is its own, not the flame.
- **The preservation keeps only space at the lamp.** `Vob::save` writes a class, pose and local matrix under the id base; color, range and flicker are taken from the world at every boot. Therefore, the layer refuses the lamp in `remove` and `move`, but you can change its properties in place: save before editing and after it opens the same way.
- ** 3 limit for all lamps.** The torch hangs in 40 cm from light plaster, the lamps on the poles - meters from the ground. The limit at which the flame is read on the wall, the lanterns do not need.

**Editing the base lamp** (`vobs.d`, operation `light`; format — [world-view](../../../../docs/asset-migration.md#world-data)):

`{"id": 20160, "color": [r, g, b], "near": N, "flicker_from": "<ключ эмиттера>", "jitter_cm": J}`

- `color` — lamp-colour; base color keys are removed.
- `near` — the limit of light is near instead of near 30. The light of the lamp does not change in the distance: the limit is valid only where the light is above the 0,4 limit.
- `flicker_from`, `jitter_cm` — the brightness follows the signal of the emitter flame, the position of the light trembles; color and range keys of the base are removed.
- `range`, `source_cm` — range and size of the flame (softness of shadow).
- Places, turns and class records do not change. The tree node is replaced by a copy of the lamp with the same id and the same children.
- `near` there are also lamps that add the layer itself (`add`, `kind: light`).
- `JIVAT_LAMP_KNEE=0` and the scoring is the same as the scoring, and the scoring is the same. `JIVAT_VOB_LAYERS=0` returns the base lamp.

## Acceptance

View takes the user in pairs and clips, numbers - fences.

- **3?:** pairs "without limit | limit 30" at night - torch front with 1 m and with 3 m, street with lamp and torch wall. Plaster at the torch holds texture, the flame on it is visible, the light of the lanterns on the ground does not change. With `JIVAT_LAMP_KNEE=0`, the frame coincides with the previous one.
- **3b:** pairs "up to | after" on the same three types at night, clips; street-street; day-to-day. With `JIVAT_BLOOM_GLARE=0` and effect without `hdr`, the frame is the same as the previous one.
- **3in:** pairs "3b | 3" c on the same three nights, clips; "leaf | 3b | 3" street-in; day-day. The lamps on the poles don't change. No record `light` frame coincides 3b. Comparison with the image of the user's reference - with the general reception of the torch ([README](README.md#acceptance)).
- Before the infusion - the same views on Mac in player resolution.  13.11.2026 shot, numbers matched with Ryzen — [journal](#3c-shooting-mac-2026-11-13).

## Log

### 3a, sample (2026-11-13)

Filming in Ryzen, 1920 × 1080, night, `scripts/content/wall-torch-fire.bench` script and street views. One binary, only changes `JIVAT_LAMP_KNEE`.

| What | No limit | Limit 30 | Limit 16 |
|---|---|---|---|
| Plaster next to the torch, the middle color of the site | 216 201 182 | 211 195 175 | 198 179 158 |
| The left-third pixels of the frame changed more than by 2 | — | 1,5 % | 10,7 % |
| Street with a lamp: average frame difference | — | 0,17 from 255 | nonmeasured |

- **The switch returns the previous frame.** New `JIVAT_LAMP_KNEE=0` vs. old binary: average 0,000 difference, largest 3 of the world 255.
- **No limit** the plaster behind the torch is white, the flame is visible only on the dark beam above it.
- **With limits 30** the spot of the torch is cream, the texture is visible, the flame on it is distinguishable, but pale. The light of the lantern on the ground and the general view of the street do not change.
- **With limits 16** the wall is even darker, the flame is a little more noticeable, but the torch as a source of light on the general view of the street weakens. Default is taken 30.
- **First form** — `свет / (1 + свет / порог)` — attenuated light and at 1–2 m from the lamp (threshold 40: −29 % per 1 m). Replaced with a knee shape.
- **Species `harbour-night`** without installed content lamps are not shown, for this inspection is not suitable.

Files – `wall-torch/fire-on-wall/` on storage: `pairs-limit.png`, `pair-front-limit.mp4` clip ("without | limit limit 30 limit"), runs to `runs/`.

### 3b, sample (2026-11-13)

Filming on Ryzen, 1920 × 1080, night, same `wall-torch-fire.bench` script, street and light view "Do" - the former content (color 210, without `hdr`) and `JIVAT_BLOOM_GLARE=0`; "after" - color 255, `hdr` 1 / 10 / 0,06, glow by default (10).

**Color of flame on the screen in the brightness zones of the satin, night, black background** (calculation `flame_tone.py`):

| Atlas zone | Do | After | Post-increase |
|---|---|---|---|
| The edge (30 %) | 242 191 5 | 208 103 2 | ×1,3 |
| Mid-point (50 %) | 249 230 12 | 233 169 6 | ×1,3 |
| Body (75 %) | 253 246 42 | 249 225 18 | ×1,5 |
| Inside (90 %) | 255 251 133 | 255 247 87 | ×2,5 |
| At the core (97 %) | 255 253 226 | 255 255 227 | ×4,7 |
| The core (99,5 %) | 255 254 242 | 255 255 246 | ×6 |

Core to the tonmapper: 9,7 white before, 128 after.

**Staff measurements.**

| What | Outcome |
|---|---|
| New binary, old content, glow 0 – vs. the previous binary, three types |  0 difference in all pixels |
| Street at night, "after" vs. "before" | average difference of 0,02  255; pixels larger 4 — 0,07 % |
| Lantern on a pole at night | 0,09 from 255; 0,59 % |
| Harbour day and morning, six views, glow 0 vs 10 | middle-class 0,000; highest 3–11 in single pixels |
| Torch at noon and in 19:30, " before vs. "after" |  0,2–1,4 % of pixels changes in the flame |
| Brightness swing in the flame zone for 3 from the clip, view along the wall | 214 → 199 |
| Same front view | 124 → 94 |

**What do you see.**

- **In the dark, the flames became fire, not a yellow spot.** View along the wall: edges dark orange, body yellow orange, below hot light core. Around - a warm glow, the top of the torch head is illuminated.
- **On light plaster it did not get better, on a scale it became weaker by a quarter.** Front view and 3 m: before editing, the flame was a pale yellow haze, now the edges are not visible at all, the core remains. The reason is the same: the wall is almost white, there is nowhere to add light.
- **Glow 7, 10 and 14.** With 7, the halo is barely noticeable, with 14, the yellow core melts apart and eats the orange body. Taken 10.
- **Day and night** the flame is almost the same: the intensification there is close to 1.
- **The rest of the lights** they only get glow: the lamps on the pillars have a weak halo in the flames.

**Testing 3in** (temporary debugging shade of lamps with preset `FIRE*`, not included in the committ). Lamp light instead (0,72; 0,48; 0,42) — orange (0,9; 0,33; 0,06), limit 16 and 8:

| lamp | Plaster at the torch, the middle color of the site |
|---|---|
| Like the original, the limit 30 | 210 194 174 |
| Orange, limit 16 | 206 158 76 |
| Orange, limit 8 | 182 125 65 |

With an orange lamp and a 8 limit, the flame on the plaster is read from both the front and the 3 m; the street is warm on a cold night background. All lamps with fire got a shade in the sample, the limit is all lamps of the game; in 3 this should be the correction of one lamp from the layer.

Files – `wall-torch/fire-on-wall/3b/` on storage: `pairs.png` and `pair-*.mp4` clips ("up to | after") `preview-3v.png` ("do | 3b | sample 3"c along the wall, front, with 3 m, street), sheets of samples, runs in `runs/`.

### 3c, sample (2026-11-13)

Filming in Ryzen, 1920 × 1080, night, same views and scenario. One binary, only changes the `light` recording of the 20160 lamp in the torch layer.

| Torch lamp | Plaster at the torch, the middle color of the site |
|---|---|
| Like in the database, the total limit 30 (this 3b) | 210 194 174 |
| (230, 84, 15), `near` 16 | 205 159 76 |
| (230, 84, 15), `near` 8 | 181 126 65 |
| (230, 107, 36), `near` 8 | 181 139 84 |
| (230, 84, 15), `near` 5 | 158 101 59 |

Taken (230, 84, 15) and `near` 8, with `flicker_from` flame and `jitter_cm` 1,5. Video measurements:

| What | Original | 3b | 3in |
|---|---|---|---|
| Brightness span in the flame frame beyond 3 s, front view | 8 | 39 | 74 |
| Same with 3 m | 8 | 47 | 78 |
| Same in the area where the flame passes, the front view | 19 | 77 | 123 |
| Wall in this zone → flames in peak, front view | 254 248 219 → 255 253 239 | 207 170 133 → 239 216 162 | 197 141 56 → 249 229 142 |
| Light on the wall next to the torch behind 6  | ±3,8 %, 0,7 Hz | ±5,4 %, 0,7 Hz, from pink to red | ±3,6 %, colour |

Size is the difference between the brightest and darkest pixel value per clip, in units 0–255; flame frame at the front – 130 × 150 pixels above the head. U 3b the flame is visible only where it comes out on a dark beam; at 3c-all-height.

**What do you see.**

- **The flame reads on plaster** front and 3 m: yellow with white core on orange-cream wall. U 3b on these views was visible only the top of the flame on the beam, the original - a rainbow ring of halo on a white wall.
- **The 16 limit is little.** The wall remains light, the flames are barely visible in front. **The 5 limit is a lot:** the plaster at the torch becomes flat and dull, there are no spots of light from the fire on it. At 8, the wall still glows around the torch.
- **Colour (230, 107, 36)** paler: the wall is closer to the color of the flame, and it differs from it less. Taken (230, 84, 15) - the same as in the sample.
- **Twinkle.** Flame signal ±20 % gives on the wall ±3,6 % brightness on the screen: live, but without a strobe. In the base, the lamp walked slowly between the two colors, now the color is one, and the brightness follows the flame.
- **The rest of the lamps haven't changed.** View with a lamp on the pole: the right side of the frame, where the lantern and distant lights, coincide with the 3b (difference 0,000 on average, no more 3 from 255). The only difference is the "red light wall on" the left.
- **No record `light`** new binary gives a frame 3b: five kinds of difference 0,000 on average, no more 2.
- **In the afternoon, the wall of the torch became yellower.** Plaster under the canopy by the torch is illuminated by a lamp and day: section (214, 201, 181) → (195, 161, 106) at noon, (206, 167, 146) → (186, 136, 60) at dusk. It looks right at dusk. At noon, a real torch wall would not be painted: the light of the lamps during the day the engine does not extinguish, just at the base it was almost white and on plaster did not catch the eye. You can see the flames better during the day. Balance of lamps and daylight is a common issue, in 3 it was not solved.

Files - `wall-torch/fire-on-wall/3v/` on the storage `pairs.png` clips `pair-*.mp4` ("3b | 3")c `triple.png` ("original | 3b | 3c": along the wall front, with 3 m, street,) `sheets/` (color and limit options, day), `tools/` (scripts and measurements), runs in the `runs/`.

### 3c, shooting Mac (2026-11-13)

before the infusion, after the fusion of the branch with `main`. Mac M1 Pro, Metal,  1728 × 1117 window, render 75 % - as the default player; staff 2592 × 1438. The same scripts and content folders as on Ryzen: original 3b 3in. Measurement frames moved from the frame 1920 × 1080 by frame height.

| What | Original | 3b | 3in | 3on Ryzen |
|---|---|---|---|---|
| Brightness span in the flame frame beyond 3 s, front view | 8,6 | 40,1 | 74,5 | 74,4 |
| Same with 3 m | 7,7 | 48,3 | 80,5 | 78 |
| Same in the area where the flame passes, the front view | 20,4 | 77,8 | 123,7 | 122,7 |
| Wall in this zone → flames in peak, front view | 252 248 217 → 254 252 238 | 204 168 130 → 238 215 159 | 195 139 54 → 248 229 141 | 196 141 54 → 248 228 141 |
| Light on the wall next to the torch behind 6  | ±4,1 % | ±5,6 % | ±3,7 % | ±3,7 % |
| Plaster at the torch at night, the middle color of the site | 218 200 181 | 211 195 175 | 181 126 65 | 181 126 65 |
| Same at noon | — | 215 202 182 | 195 162 107 | 196 163 107 |
| Same thing at dusk | — | 207 167 147 | 187 137 62 | 187 137 60 |

- **Same view as the Ryzen.** The flame is read on the plaster in front and with 3 m, the wall at the torch is orange, the light goes behind the flame. The layer applied: in the game log `lit=1` at 3oc `lit=0` at 3b.
- **The lamps on the poles have not changed.** View with a lamp on the pole: the right two-thirds of the frame coincide with the 3b (difference 0,002 on average, no more 4 from 255). The only difference is "the red light wall".
- **Daytime** the torch wall is yellower, as is the case with Ryzen.

Files - `wall-torch/fire-on-wall/3v/mac/` on the storage `pairs.png` clips `pair-*.mp4` ("3b | 3")c `triple.png` ("original | 3b | 3")c `street.png`, `day.png`, `tools/`, and run in `runs/`.
