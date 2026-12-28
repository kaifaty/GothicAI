# Traffic and night port

Step M5 [world-plan](../../../../docs/world-detail-plan.md#implementation-plan), 2026-10-31. Design Sheet – [intent.md](intent.md), execution — [concept.md](concept.md). Fire and light received in r3, smoke - by 1.11 user r7. The original review predates the new brazier effects.

## Work completed

Layer of objects `worlds/NEWWORLD/vobs.d/harbour-motion.json`, 20 records using `particles.d/harbour-smoke.json` for the huts and `particles.d/brazier.json` for the braziers. No new models. New texture one - smoke sprit `OWN_HUT_SMOKE`, it is collected from the player's base see (below. "r6"). The buildings and objects of the original are not touched: there is no `remove`neither `move`.

| Place | What | What |
|---|---|---|
|  `HAFEN04` hut by the square | smoke from roof failure 120 × 37 cm over a large focus | one emitter of its PFX `OWN_HUT_SMOKE_04` at the mouth of the failure, source by the size of the failure, demolition by the wind; 8 particle/s, alpha 104 (r7 d4) |
|  `HAFEN06` hut in a poor quarter | smoke from roof failure 41 × 23 cm above the focus | one emitter `OWN_HUT_SMOKE_06`, same smoke, rate in another phase |
| shipway paladin | two braziers at the foot of the terrace wall, step ~25 m |  `OC_LOB_LIGHTER_HUGE3` column, seven `OWN_BRAZIER_*` emitters per basket and a 500 cm light (194, 125, 56) driven by the central flame |

The layer collects [`harbour_motion.py`](../../../../scripts/content/harbour_motion.py) from [`harbour-motion-placements.json`](../../../../data/content/world/harbour-motion-placements.json); copy — [`data/content/world/NEWWORLD/vobs.d/harbour-motion.json`](../../../../data/content/world/NEWWORLD/vobs.d/harbour-motion.json). The two posts are placed against the wall by `harbour_life.place`. The emitters follow each post in local coordinates.

**2026-12-24.** The base-world pass in [brazier_set.py](../../../../scripts/content/fire/brazier_set.py) cannot see the two posts added here. Both now use its open-air layout with coals at 324 cm, a central flame, two side flames, licks, sparks, smoke and haze. The lights keep their previous offsets and 50 cm source size. Check both baskets at night and compare the first in dry weather and rain. Disable this layer by omitting `harbour-motion.json`, which also removes the hut smoke.

Sets in `content-staging`:
- `motion-5` — layer, `particles.d` and smoke sprites in `materials/` (r7 d4); `motion-4` — r6 (g75 a52); `motion-3` — r4; `motion-2` — layer r3 s `LIGHTSMOKE`;
- side A - `harbour-life-8` (port after M4);
- sideways B — `harbour-motion-5`: `lightfix-2` + `rigging-26` + `life-8` + `motion-5` (r6 — `harbour-motion-4`, r4 — `harbour-motion-3`, r3 — `harbour-motion-2`).

Reassembly:

```
uv run --no-project --with numpy python scripts/content/harbour_motion.py layer --set motion-N --ground-set harbour-life-8
uv run --no-project --with numpy --with pillow python scripts/content/harbour_motion.py texture --base <база>/textures --set motion-N
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/building_set.py compose harbour-motion-N lightfix-2 rigging-26 life-8 motion-N
uv run --no-project --with numpy python scripts/content/harbour_motion.py bench
uv run --no-project --with numpy python scripts/content/harbour_motion.py bench --only huts,huts-north,overhead --name harbour-motion-smoke
uv run --no-project --with numpy python scripts/content/harbour_motion.py bench --only huts,huts-north --name harbour-motion-clip --settle 13000 --clip 15000 --together
```

`layer` writes and `particles.d/harbour-smoke.json` in the set, with a copy in [`data/content/particles.d/`](../../../../data/content/particles.d/harbour-smoke.json).

## Fabric

The conclusion: the fabric is included on all the canvases of the port, but the ship's flags and the two top sails in the game never become a fabric. Data editing cannot be done: you need to edit the engine (see "Findings for the engine").

Game magazine A-side writes `cloth tessellation` for all 17 webs of the world's mesmerizing NEWWORLD:
- 7 the flag is `NW_CITY_FLAG_01` (289 particles);
- 4 flag `NW_SHIP_FLAG_01/02` (81);
- 6 sail `NW_SHIP_SAIL_02` (85).

Census of the 6 phase coincided.

What moves in the game, tested by the script [`harbour-motion-cloth.bench`](../../../../scripts/content/harbour-motion-cloth.bench). The hero stands at the points of the way, the wind is regular, through 8 s — `cloth checkpoint`:

| Point of path | Active (weight, speed) | Not active |
|---|---|---|
| `SHIP_DECK_16` (deck) | sail №4 (1,0; 8,1 sm), №6 (1,0; 7,0) | all flags, sails №1, 2, 3, 5 |
| `SHIP_CREW_05` (grotto-mast) | sail №1 (0,84), №3 (1,0; 2,5), №4 (1,0; 2,7) | all flags, sails №2, 5, 6 |
| `NW_WAITFOR_SHIP_05` (pitcher) | sail №1 (0,32), №3 (0,15) | all the flags, all the other sails |
| `NW_CITY_PALCAMP_01` (crane C) | no | everything |
| `NW_CITY_MERCHANT_PATH_03` (tower-street) | flag №6 (0,92), №7 (1,0) | ship |

The fabric is included in 40 m from the hero in a straight line to the center of the cloth, with 35 m - transition (`common/physics/cloth.h`). Ship flag centers at altitude 48–62 m, top sail No2 no5 — 45–47 m. The closest point to them is in 40,6–59,4 m:

| Painting | Height of center, m | The nearest point of the road, m | Path points closer to 35 / 40 m |
|---|---:|---:|---:|
| `NW_SHIP_FLAG_01:1` | 62,5 | 59,4 | 0 / 0 |
| `NW_SHIP_FLAG_02:1` | 60,9 | 56,0 | 0 / 0 |
| `NW_SHIP_FLAG_02:2` | 48,1 | 40,6 | 0 / 0 |
| `NW_SHIP_FLAG_02:3` | 50,0 | 42,1 | 0 / 0 |
| `NW_SHIP_SAIL_02:2` | 45,4 | 40,6 | 0 / 0 |
| `NW_SHIP_SAIL_02:5` | 47,5 | 44,2 | 0 / 0 |
| others 4 sail | 11,6–26,4 | 14,7–22,0 | 13–58 / 26–73 |
| flag6, №7 poor-block | 22,1 | 18,9 | 52–56 / 76–83 |

Flags without fabric are standing. The engine applies material oscillation (`wave_mode=3`, 20 cm) only to water: `Material::isTesselated` returns a "yes" only for the water `Water`. In a pair of frames of the ship through 0,7 with the difference on the flags 0,35 from 255, on the rock 0,07 (`motion`), that is, the flags are stationary. Ship's bag intact.

## Smoke

There is no pipe on the roofs of the port: over all 17 hearths and furnaces of the quarter, immediately roofing on 1,6–4,3 m, according to the review frames, too. The smoke comes from the actual roof failures of the working set (`roofholes-2`) over two burning foci – from 13 burning. The tavern does not smoke: its hearth is closed with a solid roof.

In r3, the effect was `LIGHTSMOKE` games: 5 particles/s, life 8 s  40 cm/s rise, rising from 10 to 300 cm. The wind demolition (`flock_mode=WIND`) engine reads but does not apply. One emitter with 11–15 m is almost not visible: gray haze behind the skate. So over the big failure there are three emitters, over the small two. `FIRE_SMOKE` (focal smoke, 20 → 40 cm, column 2 m) with 15 m not visible at all. At night, the smoke is dark gray and does not glow.

### Selection after r3: ready-made PFX hit the limit

 r3 Acceptance: P1 ’s "Second Call Smoke from the Hut" property – "No" in `huts` by day, `overhead` by day and night, and `huts-north` by night. The smoke on the dark crown is lighter than the background on 8–15 levels, over the light shingle is almost not visible, the basis of the failure is not readable, from above it is not smoke. The goal of the circle is P1 "yes" in `huts`, `huts-north` and `overhead` during the day, at night, smoke can be seen near the roof, only ready-made ones PFX.

Candidates – looped effects of a particle program with smoke texture and conventional mixing ([`smoke-screen/`](smoke-screen/)). Filmed `LIGHTSMOKE`, `FIRE_SMOKE`, `WATERVAPOUR` and `SMOKE1`. `TORCH_SMOKE` (5 → 25 see 80) and `MAGICPOTIONSMOKE` (2 → 60 cm) shallower and more transparent `LIGHTSMOKE`They're not filmed. `GROUNDFOG*`, `AMBIENTFOG`  `MINE_DUST` generates particles in the volume of 1,5–20 m and does not come out of the opening. `GREENSMOKE` green. The layer only gives the emitter the name PFX, place and turn. Therefore, the means are as follows: the number of emitters in the opening, the base from another PFX and the slope.  `LIGHTSMOKE` has the direction of departure in the axes of the object, and the turn of the emitter tilts the plume in the wind of the world (+z, `common/physics/worldwind.h`).

Shooting – [`harbour-motion-screen.bench`](smoke-screen/harbour-motion-screen.bench): `huts`, `huts-north`, `overhead`, noon and midnight, two frames each via 0,7 s a slew of images. Side A and all variants are removed on one assembly `remaster-engine` (main with #620) one application `gq`. Measurement [`measure.py`](smoke-screen/measure.py): the difference in brightness of the variant and A in the plume area, the average over two frames. The background is divided by pixels A into the sky, crown and roof. "Sighted" is the fraction of the pixels of the area where |ΔY| > 8.

| Variant | Smoke emitters | `huts`: crowned | `huts`: visible | `huts-north`: skyward | `huts-north`: visible | from above `h06`: visible / p98 |  `huts` / `huts-north` night: visible |
|---|---:|---:|---:|---:|---:|---:|---:|
| s0 — r3: `LIGHTSMOKE` 3 + 2 | 5 | +7,0 | 6 % | +1,7 | 6 % | 0,5 % / 3 | 7 % / 6 % |
| s1 — `LIGHTSMOKE` 8 + 5 | 13 | +11,2 | 10 % | +3,4 | 13 % | 1,3 % / 6 | 13 % / 14 % |
| s2 — s0 + foundation `FIRE_SMOKE` 3 + 2 | 10 | +7,9 | 7 % | +2,0 | 7 % | 0,5 % / 3 | 9 % / 6 % |
| s3 — s0 + `SMOKE1` 1 + 1 | 7 | — | — | — | — | — | — |
| s4 — s0 + foundation `WATERVAPOUR` 3 + 2 | 10 | +7,2 | 6 % | +1,9 | 7 % | 0,5 % / 3 | 8 % / 6 % |
| s5 — s1 + foundation `FIRE_SMOKE` | 18 | +11,9 | 11 % | +3,4 | 14 % | 1,3 % / 6 | 14 % / 13 % |
| s6 — s5, `LIGHTSMOKE` leaning 40° | 18 | +10,5 | 11 % | +5,2 | 21 % | 1,1 % / 5 | 12 % / 21 % |
| t1 — `LIGHTSMOKE` 8 + 5, 40° | 13 | +9,5 | 10 % | +5,2 | 20 % | 1,2 % / 5 | 11 % / 22 % |
| t2 — `LIGHTSMOKE` 16 + 10, 40° | 26 | +11,9 | 13 % | +6,7 | 28 % | 1,9 % / 9 | 15 % / 28 % |
| t3 — `LIGHTSMOKE` 24 + 16, 40° | 40 | +13,2 | 14 % | +7,5 | 32 % | 2,3 % / 11 | 16 % / 31 % |
| t4 — t2, slope 60° | 26 | +5,4 | 9 % | +6,2 | 27 % | 1,5 % / 6 | 9 % / 26 % |
| t5 — t2 + foundation `WATERVAPOUR` | 31 | +11,8 | 13 % | +6,8 | 29 % | 1,8 % / 9 | 15 % / 28 % |

![A, r3 and dense sloping smoke: huts, huts-north, top; midday and midnight](smoke-screen/sheet.jpg)

What does this mean:
- **`SMOKE1`** (multiplication, `MUL`) engine draws opaque black rectangles. His numbers are an artifact, the option is out.
- **The basis of another PFX** (`FIRE_SMOKE`, `WATERVAPOUR`) gives almost nothing. In both angles of the huts, the failure lies behind the skate, and the beginning of the plume is closed by the roof.
- **Density is about color.**  `BLEND` is illuminated by the ambient light and the sun in a phase function (`main.frag`, `diffuseLight` for the scaling of the sun `T_PFX`). During the day, the dense smoke converges to gray-blue (RGB ≈ 50–60, 55–75, 55–95), and this is almost the brightness of the sky. From 13 to 40 the contrast to the sky is growing with +5 up to +7,5, the visible proportion of the plume is c 20 up to 32 %.
- **`huts-north`** at 26–40 emitters and the tilt of 40° gives a light cloud from behind the gable, which can be called smoke.
- **`huts`.** The same smoke lies on the crown with a gray-green spot on its silhouette, and against the background of the sky disappears. It's not a plume.
- **Upstairs** (56 m) the densest variant is visible at 2,3 % of the area, p98 — 11 levels. At night, there is no difference in any of the options.

Conclusion: ready-made PFX do not give a readable plume in `huts` top-down. They didn’t collect the packages, they decided to do their own PFX (D2b below). For its PFX, smoke from measurements should be:
- color darker than the sky (gray 60–90 instead of 150 → 255) and higher opacity, so that the smoke darkens the sky and light shingle, rather than merge with them;
- the particle grows 4–6 times instead of 30 so that the plume remains a column rather than a cloud;
- life longer than 8 s the pillar rising above the skate.

The emitter’s wind tilt in `LIGHTSMOKE` is already working by turning in the layer. Reshoot three angles of smoke for the next round - [`harbour-motion-smoke.bench`](../../../../scripts/content/harbour-motion-smoke.bench) and [`-night`](../../../../scripts/content/harbour-motion-smoke-night.bench) (`harbour_motion.py bench --only huts,huts-north,overhead --name harbour-motion-smoke`). Options collect [`gen_variants.py`](smoke-screen/gen_variants.py), shoot [`screen.sh`](smoke-screen/screen.sh).

### Your smoke (D2b), r4

After D2b (#628) Smoke - its description of particles `OWN_HARBOUR_SMOKE` base `LIGHTSMOKE` in [`data/content/particles.d/harbour-smoke.json`](../../../../data/content/particles.d/harbour-smoke.json). It is written by `harbour_motion.py layer` from the `particles` layout section, along with the layer. Issuers still 3 + 2 at the same dips. The tilt of 25° over the wind sets the emitter's `tilt`.

Why `LIGHTSMOKE` is pale: Its `GROUNDFOG` texture is opaque on average  4 % (10 alpha from 255, 119 maximum) and greenish. Smoke texture of the game `SMK_16BIT_A0` (8 frames) opaque at 27 %, gray.

| Field | `LIGHTSMOKE` | `OWN_HARBOUR_SMOKE` |
|---|---|---|
| texture | `GROUNDFOG.TGA` | `SMK_16BIT_A0.TGA`, 2 frame/s |
| colour | 150 → 255 | 170 → 190 |
| opacity | 255 → 0 | 200 → 0 |
| size | 10 height ×30 | 80 height ×6 |
| life | 8 ± 0,4 s | 13,5 ± 1,5 s |
| rise | 40 sm | 40 ± 15 sm |
| departure-cone | ±20° | ±20° |
| particle | 5 | 8 |

Selection - five circles, 26 options. Side A and all variants removed on assembly from main (after #548 and #628) with a new format base `15cdc40c…`. Its import is made from `~/gothic-ai/game` to cache tasks on Ryzen and storage `/mnt/shared/gothic-ai/remaster-harbour-motion`. Tools:
- [`gen_own.py`](smoke-screen/gen_own.py) pick up;
- [`own.sh`](smoke-screen/own.sh) assembles the engine, imports the base, checks `check-particles` and `check-vob-layer` and shoots;
- [`measure_wide.py`](smoke-screen/measure_wide.py) squashing in a wide area around both plumes.

Steps:
- **o** — texture. Dark gray (60–110, my previous sentences) is the same as the sky in brightness and disappears in `huts-north`. The sky is brighter, the shingle is darker in the sun, too.
- **p** — light gray, wider, tilt 25° vs 40°.
- **q** — lighter and wider.
- **r** — departure cone ±20° instead of ±10°: the pole diverges and melts upwards, and does not stand a flat column.
- **s** — particle.

| Variant | `huts`: crowned | `huts-north`: skyward | `huts-north`: visible | from above / p98 | night `huts` / `huts-north` /top: visible |
|---|---:|---:|---:|---:|---:|
| r3 (`LIGHTSMOKE` 3 + 2) | +6 | +0,6 | 2 % | 0,1 % / 0 | 2 % / 2 % / 0 % |
| best-ready, t3 (40 × `LIGHTSMOKE`) | +12 | +2,6 | 10 % | 0,4 % / 0 | 6 % / 10 % / 0 % |
| o2 — grey 60 → 80 | +2 | +0,4 | 0 % | 0,8 % / 2 | 2 % / 0 % / 0,4 % |
| p5 —  140 → 160, 60 cm ×6, 15 s | +17 | +9,8 | 34 % | 2,9 % / 12 | 10 % / 34 % / 2,5 % |
| q5 —  170 → 190, 80 cm ×6, 15 s | +29 | +18,3 | 50 % | 5,1 % / 19 | 16 % / 49 % / 4,8 % |
| r2 — q5, cone ±20° | +34 | +19,2 | 53 % | 6,7 % / 21 | 21 % / 52 % / 6,7 % |
| s1 — r2, 12 s | +36 | +15,5 | 45 % | 5,1 % / 19 | 23 % / 44 % / 2,8 % |
| **s2 — r2, 13,5 s (selected)** | +35 | +17,7 | 50 % | 6,0 % / 20 | 22 % / 50 % / 5,0 % |
| pair r4: `harbour-motion-3` | +36 | +25,5 | 56 % | 5,8 % / 21 | 10 % / 47 % / 7,5 % |

All the figures in this table are in one broad area. Therefore, the r3 and t3 lines do not match the table of finished PFX above. Lines r3 and t3 pre-assembly #548 on his side A.

![Couple r4: harbour-life-8 | harbour-motion-3, huts, huts-north, top, top; midday and midnight](vs-own-smoke.jpg)

What's seen in the couple's footage r4:
- **`huts`.** A grey club rises over the skate of a far hut amid a crown.
- **`huts-north`.** From behind the pediment rises a gray pillar, disperses and melts upwards.
- **Upstairs.** Above the two huts are two grey plumes.
- **At night.** Smoke bluish: particles illuminate night ambient light. It is visible at the roof in all three angles.

Why not 15 s (r2): the column in `huts-north` reached the top of the frame with a flat column.  12 s (s1) at night on top, it almost disappears. The slope of 25° instead of 40° is chosen because the plume is straighter and less goes to the crown in the upper part of the line `huts`;  `huts-north` is a small difference. Options for the q circle - in [`sheet-own.jpg`](smoke-screen/sheet-own.jpg).

### r5: one-time attempt on a study card

r4 reception rejected: the pole is too dense, at night the smoke glows. After second unaccepted circle, smoke disassembled in study ["Smoke in the game world"](../../../Дым%20очага%20в%20игровом%20мире.md).  r5 is not a selection, but one run on his card: 3 gray × 2 alpha, side A and black probes with one `gq` application, the numbers before the reviewer.

**Texture `OWN_HUT_SMOKE`.** Of the three textures that the card recommends, none is as it is:
- `SMK_FIRE` — the same alpha as `SMK_16BIT_A0`: a round spot with a plateau; orange-bottom;
-  `GROUNDFOG` has all alpha in one corner of the square, on average 4 %;
- `FIRESMOKE` fit in shape: static, tatters uneven, plateau no, at the extreme pixel zero. But her own texel is dark, around 122/111/100. The shader multiplies it by the color of the top, and the gray 75–115 gives the albedo of 0,09–0,16 instead of the 0,28–0,53 that the card is designed for she (considered the texel to be white). Such smoke is darker than the crown, and the target is lighter than the crown. To get the albedo back, you would need a gray top of 172–264, which is against the rule of "no higher 128".

So the texture is different: alpha `FIRESMOKE` multiplied by round soft window, RGB white. The window is equal to 1 inside the 0,45 half-side and 0 further 0,78. At the extreme 12 %, the alpha square is zero, so the edge of the sprit is not visible. Alpha Peak Remains 0,867. The color of the smoke now only sets the color of the top, as the card believes.

Textures collect [`own_texture.py`](smoke-screen/own_texture.py) from the player base. It does not lie in git: it is derived from the original. The game is currently only available through `JIVAT_TEXTURES`: the name `OWN_HUT_SMOKE.png`, in the game `visName_S` — `OWN_HUT_SMOKE.TGA`. In order to deliver it, particles must read textures from the textures `content/materials` (step E4 research). Without this step, an emitter with such a texture in the game is not created. Both sides are shot with the same `JIVAT_TEXTURES`: the script transmits it through the camera `QUALITY_PILOT_TEXTURES`.

**Run.** There is one emitter over each failure, instead of the previous ones 3 + 2. Failures are taken on the grid `roofholes-2`:
- `HAFEN04` — 120 × 37 see along x, center (2859, −2428), edge at height 207;
- `HAFEN06` — 41 × 23 cm, center (4005, −4054), edge at height 257.

Fields - by card, with the following differences:

| Field | Card | r5 | Why |
|---|---|---|---|
| texture | flat-headed | `OWN_HUT_SMOKE` | higher |
| vertex | 75 / 95 / 115 → lighter | same +10 by the end | — |
| alpha | ~25 / ~45 → 0 | 29 / 52 → 0 | divided peak alpha 0,867 |
| size | `50 50` ×5 | `70 70` ×5 | visible part of texture - 0,65 sprite: at the output of ~0,45 m, at the end of ~2,3 m |
| source | `CIRCLE` 30–40 | `CIRCLE` `30 0 12` and `15 0 10` | `shpDim` in the code - radius along the axes: 30–40 cm would give a source of 60–80 cm, twice as wide `HAFEN06` |
| life | 10 ± 1 s; 4/c, the `0.7 1 1.3 1 0.8 1.2` keys over 4 s | same;  `HAFEN06` keys in another phase | — |
| cone, lift, demolition | ±10°, 0,75 ± 0,15 m/s `flyGravity` 0,1 m/s² by +z | same | — |

Options: 3 gray × 2 alpha. The `k29` and `k52` black probes are the same particles with the color of the 0 vertex, one for each alpha. Side A – `harbour-life-8`: Next to these angles, the M5 layer differs from it only by smoke.

All filmed with one `gq` `00d33acae70a` application on the `remaster-engine` build from 31.10 22:22. After this assembly, the engine changed only in combat (#624).  [`harbour-motion-r5.bench`](../../../../scripts/content/harbour-motion-r5.bench): First noon, then midnight, each frame through 13 with after the camera has stood up. Foresights:
- `huts` and `huts-north`;
- `hole` —  `HAFEN04` failure with 30 m on top, visible neck;
- `backlit` —  `HAFEN06` plume with 8 m against the sky, sun in 33° from the line of sight.

Tools:
- [`gen_r5.py`](smoke-screen/gen_r5.py) pick up;
- [`capture_r5.sh`](smoke-screen/capture_r5.sh) shoot off;
- [`measure_r5.py`](smoke-screen/measure_r5.py) and [`tone_r5.py`](smoke-screen/tone_r5.py) measured.

**Measurement method.**
- **Coverage** by the black probe: c = 1 − Y_ probe / Y_A. Brightness is taken to the tonal curve: reverse ACES from the frame, which the engine outputs as ACES(HDR)^(1/2.2). It is considered along the projection of the particle path along the height above the dip: neck 0–3 m, 3–6 m, 6–10 m; table — p90.
- **Tone** — ΔY to A in the plume body (where the night probe gives ≥ 0,05), separately for the sky and for the crown.
- **Noise between launches** in the sky far from the plume is zero. The differences are only from particles.

| Neck cover, p90 | `huts` noon | `huts` midnight | `huts-north` noon | `huts-north` midnight | `hole` 3–6 noon | `hole` 3–6 m midnight |
|---|---:|---:|---:|---:|---:|---:|
| alpha 29 | 0,04 | 0,11 | 0,02 | 0,20 | 0,09 | 0,15 |
| alpha 52 | 0,06 | 0,16 | 0,03 | 0,30 | 0,13 | 0,20 |
| goal | 0,15–0,35 | | 0,15–0,35 | | | |

 0,5 Nowhere More: Maximum (p99) — 0,42, in `huts-north` at midnight at alpha 52. The neck of `hole` is visible from above, but the first half meter hides the built-in alpha buildup.

| Option, ΔY to A | `huts`: crowned | `huts`: skyward | `huts-north`: skyward | `hole`: roofing | midnight, toward the sky: `huts` / `huts-north` |
|---|---:|---:|---:|---:|---:|
| g75 a29 | +1,3 | +0,6 | +1,0 | −2,7 | +0,4 / +0,4 |
| g95 a29 | +2,1 | +1,0 | +1,5 | −2,3 | +0,6 / +0,7 |
| g115 a29 | +3,1 | +1,5 | +2,1 | −1,8 | +0,9 / +1,1 |
| g75 a52 | +2,3 | +1,1 | +1,7 | −3,4 | +0,7 / +0,7 |
| g95 a52 | +3,7 | +1,7 | +2,6 | −2,7 | +1,1 / +1,2 |
| g115 a52 | +5,2 | +2,6 | +3,6 | −1,9 | +1,7 / +1,9 |
| goal | +10…+20 | −8…−20 | −8…−20 | — | ≤ +4 |

Movement: pro 0,7 plume |ΔY| change 0,5–1,9 level, A, on 0,0–0,3. No synchronous blinking (static texture). The edge of the sprit and halo in the footage is not visible.

![r5: A, black probe, g75 and g115 at alpha 52, difference × 4; noon and midnight (night brighter ×3)](smoke-screen/r5-sheet.jpg)

**Why the day smoke is almost invisible: fog engine lies on top of particles.** The black probe absorbs the same day and night. But on the frame during the day its coverage in 3–10 times less than at night. How much less depends on what is behind the smoke:

| Background behind the smoke | Covering the probe day/night |
|---|---:|
| sky-light (`huts-north`) | 0,10 |
| sky-light (`huts`) | 0,22 |
| sky-light (`backlit`) | 0,24 |
| long-crown | 0,37 |
| roofing in 30 m | 0,65 |

The reason is code:
- `Renderer::draw` draws fog (`drawFog`) after transparent (`drawTranslucent`).
- The fog ([`fog.frag`](../../../../Jivat/shader/sky/fog.frag)) takes depth from the z buffer, and the particles do not write depth. So the fog considers them to be the background behind them, and folds over the scales One / OneMinusSrcAlpha.
- On the pixel of the sky, the transparency of the 1 fog, but adds all the haze to the far boundary (`lum × GSunIntensity × exposure`). It grows with the power of the sun, so it is almost gone at night.

In `huts-north` at noon, this haze is about 90 % of the brightness of the sky. Even a very opaque black particle would darken the sky at 2–3 level. Target "darker than the sky on 8–20"^ data is not achievable, and correction of particle illumination (E1) does not change that. The krone smoke is weakened by a 2,7 -fold: g115 a52 without this error would have yielded about +14 at the target +10…+20. This estimate, not frozen, and measurement did not confirm it: after correcting the fog g115 a52 gave +4,9 to the crown (see "r5 after correcting the fog").

![Black probe (alpha 52) coating at noon and midnight: same particle, fog covers it during the day](smoke-screen/r5-fog.jpg)

**Outcome under the stopping rule.** Day numbers in `huts` and `huts-north` do not pass in any variant: coverage on the frame 0,02–0,06, the sign to the sky "+", to the crown no more +5,2. Data is no longer twisting, there are no r5 packets, reviewers were not launched.

Night passes: to the night sky no more +1,9, no glow. The coating of the night probe at alpha 52 fits into the target: 0,16 and 0,30. So, transparency is correct. It's not the data that gets in the way, it's the lighting and fog of the engine.

The layer in git remains r4 (`OWN_HARBOUR_SMOKE`). Next – the user’s decision: what steps the engine to make before the next run, E1 and particle fog (finding 7 below), and whether to repeat the same run without modification.

### r5 fog-correct

The user chose to fix the engine first, then repeat r5 without changes. The fog has been corrected in [#678](https://github.com/kaifaty/GothicAI/pull/678):
- mixing, luminous particles and ghosts are drawn after the passage of the fog and take the fog of their depths;
- multiplier decals remain under fog.

Checking the edits — [report](../../../render-features/2026-11-01-translucent-fog/README.md). Black probe in the daytime against the sky now takes 0,79–0,88 from the night, not the night 0,10–0,22.

Repeat is the same application as r5: 9 sets, the same layers, texture, script and base. Engine - `main` `0057f57bb` with editing (Assembly `engine-after` in the task folder on the Ryzen). The frames are in `captures/r5-fog/`, the numbers count the same `measure_r5.py` and `tone_r5.py`.

| Neck cover, p90 | `huts` noon | `huts` midnight | `huts-north` noon | `huts-north` midnight | `hole` 3–6 noon | `hole` 3–6 m midnight |
|---|---:|---:|---:|---:|---:|---:|
| alpha 29 | 0,08 (was 0,04) | 0,11 | 0,07 (was 0,02) | 0,20 | 0,10 | 0,15 |
| alpha 52 | 0,13 (was 0,06) | 0,16 | 0,12 (was 0,03) | 0,30 | 0,14 | 0,20 |
| goal | 0,15–0,35 | | 0,15–0,35 | | | |

| Option, ΔY to A | `huts`: crowned | `huts`: skyward | `huts-north`: skyward | `hole`: roofing | midnight, toward the sky: `huts` / `huts-north` |
|---|---:|---:|---:|---:|---:|
| g75 a29 | +1,0 | −1,5 | −0,9 | −3,0 | +0,4 / +0,3 |
| g95 a29 | +1,9 | −0,4 | −0,3 | −2,7 | +0,6 / +0,7 |
| g115 a29 | +2,8 | −0,1 | +0,1 | −2,1 | +0,9 / +1,1 |
| g75 a52 | +1,9 | −1,6 | −1,0 | −3,8 | +0,7 / +0,6 |
| g95 a52 | +3,3 | −0,3 | −0,1 | −3,1 | +1,1 / +1,2 |
| g115 a52 | +4,9 | +0,3 | +0,8 | −2,3 | +1,6 / +1,9 |
| goal | +10…+20 | −8…−20 | −8…−20 | — | ≤ +4 |

What has changed and what has not:
- **Sky.** Smoke no longer makes smoke lighter than the sky. The gray 75 and 95 sign to the sky is now correct, but the value of 0,1–1,6 at the target 8–20.
- **Crohn and night.** Both have hardly changed: haze to the crown in 15–20 m is small, at night it is not.
- **Daytime coverage** it has grown twice or four times, but 0,15 never reached `huts`neither `huts-north`. At night, the same alpha in `huts` is also 0,16.
- **Movement.**  0,7 s in the body of the plume 0,2–1,25 level, at A — 0,03–0,34.

In the footage, smoke is now read during the day: a gray plume in the blue sky, g75 has darker skies. The card number doesn't reach it.

![r5 after fog correction: smoke free, g115 a52 before editing g75 / g95 / g115 after alpha 52; noon and midnight (night brighter ×3)](smoke-screen/r5-fog-sheet.jpg)

**Outcome under the stopping rule.** During the day, neither variant is covered in `huts` and `huts-north`: the best is 0,13 and 0,12 at alpha 52, the goal is to achieve the best results 0,15. The contrast sign of g75 and g95 is correct, but the value in 5–10 is times smaller than the target to the sky and to the crown. No more data, no more packages and reviewers, layer in git — r4.

**The purpose of the card to the sky contradicts its alphas.** Sky behind the plume at noon - around 50 levels. Even a black probe darkens it in the plume body only at 3,4 level at alpha 52 and at 2,4 at alpha 29. It's not gonna get blacker than black smoke. Therefore, the "darker sky on 8–20"with alpha cards is not accessible either by data or by particle illumination (E1). You need either coverage in 2,5–6 times greater than the stop rule prohibits (above alpha, more emitters), or another target to the sky.

The same is true for the crown: when 0,13 is coated, the +10…+20 step requires smoke at 80–150 levels lighter than the crown. E1 it can only help in part here.

The decision is up to the user: revisit the card’s goals (e.g., take smoke from frames and motion rather than ΔY) or allow for greater density.

### r6:  g75 a52 layer, video acceptance

 1.11 user decision: brute force was accepted by numbers. The card’s goals to the sky are unattainable with its alphas, and the eye already liked the smoke r5. Therefore, the smoke is taken by the user himself by the video, with the eye. There is no package for the reviewer and no new selection circles. Numbers remain only limiting factors:
- at night, smoke is no lighter than the sky at 4 level;
- no more stains: no more stains than the stains 0,35;
- lighter 128.

Option: gray 75, alpha 52. Only he has a sign that is true in both angles: day to the sky −1,6 and −1,0, to the crown +1,9.  r5 data has not changed, it is transferred to the layer:
- **emitters:** one per failure, `OWN_HUT_SMOKE_04` and `OWN_HUT_SMOKE_06` (the second inherits the first, the source size and the tempo phase change);
- **sprite:** `OWN_HUT_SMOKE` it is in the `materials/` set, it is collected by `harbour_motion.py texture` from the `FIRESMOKE` player base.  git sprites are not, they are derived from the original;
- **engine:** the particle takes texture from `content/materials`, step E4, [#695](https://github.com/kaifaty/GothicAI/pull/695). No4 smoke emitters are not created;
- **kit:** `motion-4` and `harbour-motion-4` (`lightfix-2` + `rigging-26` + `life-8` + `motion-4`); `compose` now the records are only transferred from `albedo`.

Clip filmed with one entry `gq` assembly-wise `main` `243584ddf` er4paired with side A. Script - [`capture_clip.sh`](smoke-screen/capture_clip.sh), script — [`harbour-motion-clip.bench`](../../../../scripts/content/harbour-motion-clip.bench) (`harbour_motion.py bench --clip`).  `huts` and `huts-north`: Noon, then midnight; frames via 13 c, then 15 with video (30 frames/s). `JIVAT_TEXTURES` flat.
- **E4 work.** In the census, `OWN_HUT_SMOKE.TGA` - a replacement `materials/own-hut-smoke/albedo.dds`. Screening: All 54 recordings of the set have been replaced.
- **Same smoke as g75 a52 in r5.** ΔY to A in the plume body differs no more than by 0,4 level ([`tone_r6.py`](smoke-screen/tone_r6.py), [`r6-tone.json`](smoke-screen/r6-tone.json)). Restrictions pass: at night to the sky +0,4…+0,7, coverage by day 0,12–0,13.
- **Movement.** There are no jumps and blinking in the clip: the average change in the brightness of the plume from frame to frame of the 0,03–0,12 level, the maximum ~1, as the codec noise of the A. Breathing is slow: the average ΔY of the plume is within ±0,2 level per 15 s

What you see with the eye:
- **`huts-north` daylight.** Above the pediment on the right rises a thin dark trickle against the sky. You can see it if you know where to look.
- **`huts` daylight.** With 15 m, smoke is almost unreadable: a light dark haze to the right of the tower.
- **At night** no smoke can be seen from any angle. There is no glow, like in r4.

This is the veil of the research card: in life, such smoke with 10–15 m is also barely noticeable. If the user wants the smoke to read more, they need more density, which is a move against the stop rule.

![r6, video: No smoke on the left, smoke on the right; huts  huts-north, noon and midnight, real brightness](smoke-screen/r6-clip-sheet.jpg)

Clips (outside git): `captures/clip-1/m5-smoke-r6.mp4` (as seen by the player, 60 s) and `captures/clip-1/m5-smoke-r6-zoom.mp4` (large, smoke-free | with smoke). Raw clips and footage — `captures/clip-1/{harbour-life-8,harbour-motion-4}/`.

### r7: thicker to read during the day - d4 in the layer

User watched the video r6: "Make thicker, so that the day reads". This is his solution over the stop rule: above alpha and more particles. One run, by calculation, not a selection.

**Calculation.** r6 closes around the 0,13 background. The optical thickness is added up, so the double tempo and alpha above give it ×2, ×3 and ×4. The coverage is then around 0,25, 0,35 and 0,45 (1 − 0,87^k). It's still a veil, far from the r4 pillar with a coating around 1.

**Options** ([`gen_r7.py`](smoke-screen/gen_r7.py)): 8 particles/s instead of 4 at alpha 52, 78, and 104 — `d2`, `d3`, `d4`. The rest is like in r6. The same video and the same collection as r6. Party A - from `clip-1`. `capture_clip.sh`  `LAYERS=` collects a set of `harbour-motion-4` and variant particle descriptions.

| `tone_r7.py`, ΔY to A in the body of the plume | `huts`: skyward | `huts`: crowned | `huts-north`: skyward | covering ≈ | midnight, toward the sky: `huts` / `huts-north` | midnight, `huts`: to the crown |
|---|---:|---:|---:|---:|---:|---:|
| r6 (×1) | −1,6 | +1,9 | −0,9 | 0,13 | +0,7 / +0,4 | +2,6 |
| d2 (×2) | −3,5 | +4,3 | −1,9 | 0,27–0,28 | +1,1 / +0,7 | +4,2 |
| d3 (×3) | −3,7 | +6,2 | −2,1 | 0,30 | +1,7 / +1,1 | +5,5 |
| **d4 (×4)** | **−4,0** | **+7,8** | **−2,4** | **0,33–0,35** | **+2,2 / +1,4** | **+6,5** |

Coverage rated from r6 in tone to sky: ΔY of the same gray grows with coating. There are no black probes in this run.

What do you see:
- **To the sky** darkness quickly comes to a limit: −3,5 in d2, −4,0 in Q d4. The dense smoke approaches the brightest smoke, and it is only slightly darker than the midday sky.
- **To the crown** the smoke is brighter than +7,8 and can be seen best above the trees.
- **At night** even d4 is a slight haze. To the sky +2,2 at the threshold of +4, there is no glow, as in r4.

**Selected d4.** In the afternoon, it is read in both angles and in the player's frame. In `huts`, a dark trickle stands between the tower and the tree above the far hut. In `huts-north` above the pediment on the right is a pillar. Limits hold: coverage ≤ 0,35, night to sky ≤ +4, gray 75. There are no jumps and blinking in the clip: the step between frames in the body of the plume is an average 0,07–0,19 level, a maximum ~1, like codec noise in A.

Layer: `OWN_HUT_SMOKE_04` with `ppsValue` 8 and `visAlphaStart` 104; `_06` succeed. The kits are `motion-5` and `harbour-motion-5`; the descriptions of the particles in them coincide with `r7-d4`. Particles near 80 the emitter, just around 160 on the port, less than the r4 (around 540).

![r7, noon: smoke-free, r6, d2, d3, d4; huts  huts-north large](smoke-screen/r7-sheet-day.jpg)

![r7, midnight (brighter ×3): smoke-free, r6, d2, d3, d4](smoke-screen/r7-sheet-night.jpg)

![d4 in the player frame: huts and huts-north, noon](smoke-screen/r7-d4-player.jpg)

**Accepted by the user 1.11** the video reads: "Yes, I accept".

Clips (outside git): `captures/clip-1/m5-smoke-r7-d4.mp4` (as the player sees) and `m5-smoke-r7-d4-zoom.mp4` (large, smoke-free | d4). Raw clips and footage — `captures/clip-1/r7-d{2,3,4}/`.

## Light

At night, the original shines like this:
- 17 lamps on the pillars `FIREPLACE_NW_LAMP_01` (`oCMobFire`, tree `FIRETREE_LAMP`: decal of flame and light `FIRESMALL` 550 see (255, 119, 66) with flickering) – the square at the tavern and the northern pier;  `FIREPLACE` 's schedule lights them up at night;
- three braziers at fishermen, six at the mole and feed - burn around the clock;
- west promenade from the C crane to fishermen, 65 m is dark.

Two new braziers divide these 65 m into segments of ~25 m. Lights are like the fisherman's brazier; the beach does not become a lighted street.

No new lamps were placed on the poles. Light and emitters of the layer burn around the clock, and the lantern at noon would be knocked out of the neighboring. The flame of the lantern is decal, the layer puts only PFX, and the smallest flame PFX is about 40 cm. There is no shadow of spot light in a normal game (only `-rt 1` or debugging `-vsm 1`), so the braziers are in the open, their light is 5 m, like the original.

Light from the tavern door - step M6. They are not squatting and squashing; they need their own PFX (D2) b - light circling bird and timer splash near the wall. Ready-made `BIRDFLY` (a flock of black birds, a single departure) and `PFX_WATERSPLASH_SEA` (a one-off splash) are not suitable.

## In game

![harbour-life-8 | harbour-motion-2: night and day, smoke above the huts](vs-harbour-life.jpg)

Scripts: [`harbour-motion.bench`](../../../../scripts/content/harbour-motion.bench) (noon) and [`harbour-motion-night.bench`](../../../../scripts/content/harbour-motion-night.bench) (midnight) from [cameras.json](cameras.json), shooting via `gq` on Ryzen, both sides on the same build.

Differences from script `remaster.py`:
- you can see the effects and the models with the skeleton: the lampposts are the models, and `view hide animated` would hide them with the hero;
- the hero test benchs far behind the target on the line of sight (`hero_spot`) to avoid getting caught in the frame. The camera test bench looks at the dot above the hero, and `goto` drops the camera, so you can not take the hero away after framing;
- in the tissue chambers (`ship`, `banners`), the hero is at the target, otherwise the tissue is not active.

Blind pairs `harbour-life-8 | harbour-motion-2`, full frame, both orders - 8 angles day and night:
- `quay-west`  `quay-east` - the road to the ship on both sides, brazier;
- `quay-north`, `tavern` — lantern;
- `fishers` — fisherman's-breathing;
- `huts`, `huts-north` — smoke;
- `overhead` — port.

 `ship` and `banners` cameras are only for tissue movement: the layer does not change them, the frames A and B differ no more than 20 pixels of noise.

Motion, `harbour_motion.py motion`: middle-class |ΔY| (iz 255) pairs of frames through 0,7 c in the smoke region. For comparison, the same area on side A and a fixed wall.

| Racource | Smoke, B | Same area, A | The wall |
|---|---:|---:|---:|
| `huts`, noon | 2,09 (2,6 % pixel > 8) | 0,31 | 0,005 |
| `huts`, midnight | 1,00 | 0,07 | 0,000 |
| `huts-north`, noon | 1,19 | 0,007 | 0,009 |
| `huts-north`, midnight | 0,49 | 0,03 | 0,002 |
| `banners`, near-flag | 2,47 (5,8 %) | — | 0,06 |
| `ship`, flag | 0,35 | — | rock 0,07 |

Smoke and banner move. The ship's flags stand.

Couple r4 (`final-3`, your own smoke)  3,77 smoke in `huts` during daytime (A – 0,34), 1,85 at night (A — 0,13);  `huts-north` 1,24 during the day (A – 0,19), 0,66 at night (A — 0,02). Wall and pediment — 0,000–0,007.

## Cost

C.C1 `harbour-life-8 → harbour-motion-2`one application `gq quiet`, A B B A. [Report](../../../performance/2026-10-31-content-cost/harbour-life-8-vs-harbour-motion-2/report.md).

| Place | Δ p50 | Δ p95 | Verdict | Triangles/frames | Challenges/staffing |
|---|---:|---:|---|---:|---:|
| `harbour` (noon) | −0,04 % | −2,35 % | doorstep | −4 thousand. | +0,7 |
| `harbour-night` (midnight, new test bench location) | +1,06 % | +0,96 % | noiselessly | +1,4 thousand. | +1,0 |

1 after its smoke was not measured: emitters remained 5 (threshold - more 10). The particles became larger: 8/s × 13,5 s ≈ 108 per emitter, about 540 per port versus 200 y `LIGHTSMOKE`; particle up to 4,8 m vs 3 m.

At noon, p95 A diverged between repetitions to 0,61 ms: −2,35 % is the noise of side A, not the gain.  `harbour-night` space added to the test bench with this step (`scripts/bench/perf-harbour-night.bench`): the same place as `harbour`, at midnight when lights, braziers and layer lights are on.

## Findings for the engine

No engine edits were made.

1. **Ship flags and upper sails don't become fabric** (see "Flour"). Repeat: [`harbour-motion-cloth.bench`](../../../../scripts/content/harbour-motion-cloth.bench). What is proposed: measure the distance for the fabric of the world's mesh horizontally or add to the radius the height of the cloth above the ground. Price: 494 particles on the ship.
2. **Oscillation of `wave_mode` material only near water.** Without fabric, the flags are completely, although in the original wavering.
3. **Light and emitters of the layer do not know the time of day**, it's not a layer `oCMobFire`. A new lamp on the pole would burn at noon. Lights need a watch at the `light`/`emitter` (or `oCMobFire` a and) a small flame: decal or PFX (D2b).
4. **Shadows of spotlight** in a normal game, no: only `-rt 1` (off) or `-vsm 1`.
5. **Stripes through each 5 px** —  SSAO regression in half resolution (`fba25927b`, `halfResAoFog=1`). Each 5 column is darker, strongest in the shadow. Experience on the same two angles - peak period 5 px:
   - default 46–70;
   - `halfResAoFog=0` — 3,0;
   - SSAO switched off — 3,1;
   - fog is simpler — 45–67.

   There are strips in all Ryzen shots from 30.10 before repair, so r3 pairs of this step are the same on both sides. Repeat: `harbour-motion-stripes.bench` and `QUALITY_PILOT_INI="INTERNAL.halfResAoFog=0"`. Fixed in [#620](https://github.com/kaifaty/GothicAI/pull/620) ([analysis](../../../render-features/2026-10-31-ssao-stripes/README.md)); smoke collection after r3 is taken on the assembly with it.
6. **The banner on the tower below is not visible.** In the frame `banners` (from the street from the bottom up) at the nearby tower you can see the spire and stretch marks, and there is no cloth. In the `cloth setup NW_CITY_FLAG_01:6/7` frame, both banners are drawn with fabric: 0 cm, 4–16 cm/s fastenings ([`harbour-motion-banners.bench`](../../../../scripts/content/harbour-motion-banners.bench)). It looks like a cut off of the cloth when viewed from below up close - not checked.
7. **The fog falls on particles in the depth of the background.** `drawFog` it goes after `drawTranslucent` and takes the depth from the z buffer, and the particles don't write it. So the smoke on the background of the sky is all the haze of the atmosphere. During the day, the smoke goes out 4–10 times against the sky and 2,7 times against the background of the far crown see (below. "r5"). **Corrected in [#678](https://github.com/kaifaty/GothicAI/pull/678)**: the fog is drawn to mixing and luminous particles, they take the fog of their depth from `fogLut3D`, multiplying decals remain under the fog. Replay – [`harbour-motion-r5.bench`](../../../../scripts/content/harbour-motion-r5.bench) scenario with black probe from [`gen_r5.py`](smoke-screen/gen_r5.py): coverage day and night.

## Packages and checks

- Blind couples packages – `~/.local/share/gothic-ai/remaster/harbour-motion/reviews/r3-{quay-west,quay-east,quay-north,tavern,fishers,huts,huts-north,overhead}{,-night}/order-{1,2}`, keys `r3-*.key.json`. Footage — `captures/final-2/{harbour-life-8,harbour-motion-2}/`.
-  r4 packets (your smoke) - `reviews/r4-{huts,huts-north,overhead}{,-night}/order-{1,2}`, keys `r4-*.key.json`. Footage - `captures/final-3/{harbour-life-8,harbour-motion-3}/`, [`harbour-motion-smoke.bench`](../../../../scripts/content/harbour-motion-smoke.bench) scripts and `-night`. Both sides are on the `remaster-engine` build from main (after #548 and #628) with a base `15cdc40c…`.
-  r5 — `captures/r5/{harbour-life-8,r5-k29,r5-k52,r5-g{75,95,115}a{29,52}}/`, script [`harbour-motion-r5.bench`](../../../../scripts/content/harbour-motion-r5.bench). No r5 packets: run stopped by numbers before reviewer.
- Videos r6 — `captures/clip-1/`, script [`harbour-motion-clip.bench`](../../../../scripts/content/harbour-motion-clip.bench); no packages, acceptance - by the user's eye on the clip.
- `content-convert check-particles`: `valid (1 particle effects)`; `check-vob-layer`: `valid (13 added, 0 removed, 0 moved)`,  `15cdc40c…` -based and set `harbour-motion-3`; play — `vob layer … harbour-motion.json: applied added=13`.
- `pytest`: `test_harbour_motion.py`, `test_harbour_life.py`, `test_building_set.py`, `test_remaster.py`, `scripts/tests/test_perf_report.py`.

## Enabling

Not included. Enable with the workset: `building_set.py compose working-<n> lightfix-2 rigging-26 life-8 motion-5` (as the B, `compose` carries both `particles.d` and smoke sprit), then `enable` - according to the user. Smoke sprites are loaded only by the engine with E4 ([#695](https://github.com/kaifaty/GothicAI/pull/695)); without it, smoke emitters are not created.
