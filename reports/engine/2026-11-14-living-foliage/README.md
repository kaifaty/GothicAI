# Live foliage: wind in the tops and light through the leaves

Project shader half of the 3 [grass-studies](../2026-11-13-grass/README.md#6-a-way-for-us) (stage step B5 [landscape-plan](../../../docs/landscape-plan.md)). First consumer - 1848 beams along the edge of the (rocks set `rock-grass-tufts-2`, [came out](../../content/2026-11-landscape-pilot/b3-rock-material.md#bundles-on-the-edge)). The method is designed for any material that declares itself foliage: trees, bushes and grass with repetitions will take it later.

**State (2026-11-14):** the result is in the ["Outcome"](#outcome) section: code, clips, numbers and two clauses about the impulse from 5 m, on which the decision was made. The rule of movement has changed twice, the third one acts: the slope at the wind pressure and the own swing of the sheet. The remaining sections are the draft as adopted by the presenter; where it came out differently, it says in "What happened?". Engine lines in the project are checked by branch on the committ `1aa062946`.

## Summary

1. **Announcement.**  `foliage` field in `materials.json` record next to `projection` and `fringe`: `wind`, `flutter`, `translucency`, `anchor`. The record gives the flag of the basket `BK_FOLIAGE` and one packed number in the free field of the basket.
2. **The weight of the curve is from geometry, without a new attribute.** The roots of the bundle leaves lie on its axis X. Each vertex swings around the point of this axis above itself: the farther from the axis, the stronger. The length of the shoulder is maintained, so the leaf swings rather than stretches.
3. **Wind is common.** Speed and direction are taken from `WorldWind::sample`, like the fabric and tilt of trees. The leaf has three movements. The slope follows the wind: the gust lays the leaf, holds and releases; two traveling waves of length 24 and 9,5 m - ripples on it. Swing - its own pendulum sheet: 0,66 Hz at the sheet 85 cm, 0,97 Hz at 40 cm, each beam has its own frequency and the beat of two close. Trembling - 1,3 and 1,9 Hz. Everything is counted from the tick of the world, so the test bench repeats the movement.
4. **Spanning.**  85 sheet see: between gusts, tilt 0,8–3,7 cm and swing ±3,7–5,1 cm, in gust, tilt 10–14 cm and swing ±5,5 cm.  40 sheet see: 0,4–1,7 cm and ±1,8–2,4 cm, in gust 4,9–6,5 cm and ±2,6 cm ([table](#rule-of-the-road)).
5. **TAA.** The past position of the vertex is considered the same rule from the past tick and goes into the ready-made formula of vectors of motion. Without this, the leaf leaves the tail, and the trembling mask does not converge.
6. **Shadows.** Same wind in the shadow passages.  VSM has no cache of pages, movable sheet does not reset anything; price-counting.
7. **Light through the leaf.** Free bit 6 in G buffer prompts and lumen strength in metal (channel no metal sheet – so hair is already made). In the Sun's Passage: `t · saturate(dot(V,−L))⁴ · saturate(1 − 1,5·N·L)`, painted with leaf, cut with shadow. When the sun is not ahead of the camera, the additive is zero.
8. **Tracing and GI** see the sheet fixed and without a lumen - written by limitation.
9. **Switches.** By default, enabled; `JIVAT_FOLIAGE=0` for the test benchs, `[INTERNAL] foliage=0` for the player.
10. **Acceptance.** Four clips "off | on": wind at `ledge-near`, lull from 14 m pass of the hero under the strip, the lumen in 20:15 (in 17:30 the sun is on 41° and the leaves do not shine through).

## Outcome

Status at 2026-11-14, branch `codex/landscape-living-foliage` (PR #1343). The project was accepted by the presenter without edits; his answers: the 6 bit take, the impulse to start with 16 % of the length of the sheet, `eve-backlit` in 20:15 at the first fit place, `ledge-wind` shows its own impulse of the world. The presenter added a criterion: between gusts, the edge should be visible in motion with a 14 m view `ledge`. The first two rules of movement did not fulfill it, and on the third move the leading changed the rule itself: tilt at wind pressure plus his own swing of the sheet. The same move shifted the lumen to green, and `walk-ledge` reshooted in a thick segment. Below is the final rule with the third rule.

**One line summarise.** Wind and lumen work. With 14 m, the edge moves all the time. A gust with 5 m is an event on the average slope, but the sheet on it swings widely, and along the edge the gust runs weaker than the previous one. On these two reservations decided (2026-11-14): the user received the wind and light through the leaves on the clips ("Accept"), the host took the impulse as built, and the running front of the impulse goes into the video [grass-system](../2026-11-14-grass-system/README.md#5-wind).

| What | Outcome |
|---|---|
| Wind with 5 m (`ledge-wind`) | between the gusts - a slight swing; the impulse lays the leaves behind 2,5–3 c, holds about 4,5 c and releases for 2 c; on the slope of the sheet swings by ±6,5 % of length. Roots stand, shadows follow leaves, no tails |
| Wind with 14 m between gusts (`ledge-steady`) | the band moves all the time, the tips go on 4–9 pixels, the neighbors are different. Criterion met |
| Under-lane passage (`walk-ledge`) | sun strip in the frame all 8 s, wind visible the whole clip; leaves when the camera moves |
| Light (`eve-backlit`) | leaves against the sun glow warm yellow-green: the shade of 71° at 77° in the grass layer and 72° in the bundles at noon. Without a field, dark silhouettes |
| Cost | on the last turn, before the change of rule, the frame and each pass were in the spread of two runs. The third rule was not measured: two sinuses, two cosines and a root were added to the apex account |
| Materials without field | frames of six types coincided with the previous build at 99,1–100 % pixels (measured before the rule change; third-ways don't touch) |

View accepted by the presenter and user by clips.

### What was built

| Part part | Location |
|---|---|
|  `foliage` field recording `materials.json` | `Resources::MaterialMapFiles` (`resources.h`, `resources_textures.cpp`) → `Material::foliage` (`graphics/material.*`) |
| Record numbers, switch, frame wind and bending rule on the processor | `graphics/foliagewind.h` |
| Same rule in the shader | `shader/materials/foliage_wind.glsl`,  `vertex_process.glsl` call for main view, shadows and past frame |
| Basket: `BK_FOLIAGE` flag, packed numbers, shoulder mesh, grown box | `graphics/drawbuckets.*`, `shader/scene.glsl` |
| Leave-span cut-off sphere | `graphics/drawclusters.cpp`, `graphics/visualobjects.cpp` |
| Wind of this and past frame in the scene data | `graphics/sceneglobals.*` (`setTime`) |
| Bit foliage and lumen strength in G buffer | `shader/materials/main.frag`, `shader/common.glsl` |
| Light in the sunshine | `shader/lighting/foliage_light.glsl`, `direct_light.frag` |
| Disable switch | `[INTERNAL] foliage` (`settings.cpp`, `renderer.cpp`), `JIVAT_FOLIAGE=0\|wind\|light` |
| Stand team `foliage wait-gust\|wait-lull` | `testbench_foliage.cpp` |
| Set with field from finished set | `scripts/content/landscape_grass_tufts.py --living` |

No new apex attributes, G buffer targets, fields in chunks of the world and base imprint inputs. The basket remained 128 bytes: occupied two of its free fields (`foliage`, `foliageReach`). These scenes grew by six vectors at the end: wind, wave and jitter phases, swinging for this frame and for the past.

The `anchor` field takes `line`, `tree` (tree) and `field` – a series of bread fields: movement like that of `line` with deeper ripples, shadowing of the crown depth and wave of light ([note](../../content/2026-11-19-crop-fields/alive.md#8-step-b-what-happened)).

###  6 bit tips G buffer

The clues lie in the alpha `gbufDiffuse`. The bits 1 (flat), 2 (alpha test), 3 (water) are occupied 4 (hair), 5 (eye) and now 6 (folios, `GBufFoliageBit = 1 << 6` in `shader/common.glsl`). Free bits of 0 and 7.

A pixel with a 6 bit has a metal channel (`gbufOrm.b`) that carries not metal, but lumen strength `translucency`. He who writes the beat writes the channel; if you read ORM of a pixel, you must consider the metal as zero.

**Writes** one shader – `shader/materials/main.frag`: for a basket with `BK_FOLIAGE` and non-zero lumen strength, puts a bit in `outDiffuse.a` and writes the force in `outOrm.b`.

**Reading** five shaders:

| Shayder | What's doing with the bat |
|---|---|
| `lighting/direct_light.frag` | takes the lumen force from `orm.b`, the metal considers zero; he considers the lumen (`foliageThrough`), looks for shadow and for a leaf turned from the sun, turns the normal in search of shadow to the sun |
| `lighting/light.frag` (lamp) | metal zero through `gbufOrmMaterial` |
| `lighting/ambient_light.frag` (background light, two samples) | same |
| `lighting/rt/probe_ambient.frag` (sample) | same |
| `virtual_shadow/vsm_mark_pages.comp` | it marks a page of shadow and for a leaf turned from the sun: without this lumen there would be nothing to cut off the shadow |

General assistants - `isGBufFoliage(hint)` and `gbufOrmMaterial(orm, hint)` in `common.glsl`. The next person who takes the bit of hints for the material without metal can take the same trick: the assistant already zeroes the metal by bit, the new bit needs one line in it and checks the same five places.

### What happened differently than in the project

1. **The world’s gust comes once in 19,35 s, not in 32 s.** World wind period at the test bench - 6 s (`zWindCycleTime + zWindCycleTimeVar`), not 10; gust-cycle / 0,31. This allowed to take his own impulse of the world without a team `cloth wind gust`.
2. **Clips lined up to the tick of the world.** Wind is a pure tick function, so the `foliage wait-gust <мс>` booth team waits until the peak of the gust is so many milliseconds, and `foliage wait-lull <мс>` until the middle of the lull. She doesn’t change anything in the world and writes a `foliage_wait` event with a tick and wind speed. "Switched off" and "on" runs are waiting for the same tick.
3. **Clips four, not three.**  `ledge-steady` - lull with 14 m - under the leading criterion. `walk-ledge` no longer tied to the gust: the swing shows the wind all the time.
4. ** `eve-backlit` is not one of the four candidates for the project.** The first two evenings were in the shadow of the relief (no illuminated beam, the first camera is underground), the third is closed by a distant ridge. Repeated with the ray to the sun in the middle of the world and with boxes of trees. The first place where the leaves are visible against the background of the sky and dark rock: the upper edge of the same ledge, the camera `(35398, 4739, 1945)`, 20:15, the sun on the sky 15°. A morning replacement was not needed.
5. **The rule of the road has changed twice** — next section. The lumen color is shifted to green: `FoliageThroughTint` — `(0,75, 1,15, 0,32)` instead `(1,1, 1,0, 0,5)`.
6. ** TAA reactivity mask not added:** the trace of the sheet on the stone in `ledge-wind` at full size is not visible.
7. **The comparison of "frames without field" is made against the assembly of PR beams, not against fresh assembly `main`** — section "Framework without field" below.

### Rule of the road

The rule has been changed twice. The third is in effect; the first two are in [history](#history-of-the-rule) below.

**Why the rule has changed.** The first two derived all movement from a single slope, which was swung by two traveling waves with periods 6 and 3,2 with a different wavelength. Between the ridges, the inclination and its speed are zero. Therefore, with 14 m, the edge on 2–3 c stood, and the gust was only a wave higher than the one on the other. The leaf moves differently: the wind lays it and holds it, and it swings itself like a pendulum of its length. The third rule adds three movements:

| Movement | What it does | Figures |
|---|---|---|
| Slope | it follows the wind: between gusts it is small and almost motley, in a gust the leaf lies, holds and returns. Two traveling waves (24 and 9,5 m, 6 and 3,2 s) - ripples on it: a quarter of the inclination from the trough to the crest | head - square `x` in the wind (0,075–0,27); from 2,7 m / s smoothly grows to 1 at 4,3 m / s and further holds. `x` — wind-speed 5,65 m/s |
| Swinging | own pendulum of the sheet around the slope: mainly along the wind, 0,3 - across | frequency `(1/2π)·√(3g/2L)`: 0,66 Hz on the 85 sheet cm 0,97 Hz y 40 cm 1,4 Hz y 20 cm; each of the beams is moved in place within ±15 %. The second frequency at 0,07–0,15 Hz is higher, hence the beat times in 6,7–15 s Size - `0,085·√x` length of the sheet, no more 6,5 % |
| Trembling | the quick little part, as it was | 1,3  1,9 Hz; grows `x^0,75` |

**Span of the tip, see** (tilt cliff-trench):

| Wind | Pressure |  40 sheet see: slope | swing | quiver |  85 sheet see: slope | swing | quiver |
|---|---|---|---|---|---|---|---|
| Quietest between gusts, 1,55 m/s | 0,075 | 0,4–0,5 | ±1,8 | ±0,5 | 0,8–1,0 | ±3,7 | ±1,05 |
| Smooth, 2,85 m/s | 0,27 | 1,3–1,7 | ±2,4 | ±0,7 | 2,8–3,7 | ±5,1 | ±1,5 |
| Peak gust, 5,65 m/s (full slope with 4,3 m/s) | 1 | 4,9–6,5 | ±2,6 | ±1,0 | 10,2–13,6 (12–16 %) | ±5,5 | ±2,2 |

In a gust, the sheet is tilted at 12–16 % of length and swings by ±6,5 %: the tip is removed from rest by 5,6–22,7 % of length, under the ceiling 0,30 is rad.

**Repeatability.** The scene gives the shader the remainder of the world's tick from the minute, and each beam swings an entire number of times per minute (sheet 85 see - 34–46 times). So the swing is a tick function, and the test bench repeats the movement. In the scene data, there are two new vectors: `foliageSwing` and the same for the previous frame. Past position for TAA, shadow passages and CPU copy rule follow the same rule. Stock of cut-off boxes (`travel()`) has not changed: the total ceiling of the inclination with the swinging is the former.

**I chose two numbers myself, not according to the decision:**

- Swing in a rush doesn't grow higher 6,5 %. The decision said, "Growing with pressure.". At 8,5 %, the sheet on each stroke returned to where it was held by the breeze, and the impulse was read by a wider swing rather than by a push.
- The ripples of waves are a quarter of the inclination from the trough to the crest (`0,875 ± 0,125`), rather than a quarter in each direction: in the trench of waves, the leaf in a gust remains on the ridge 12 %.

The rest is like in the project: the ceiling 0,30 is glad, the weight at the root 0,35, the wind against the wall. Numbers are in `graphics/foliagewind.h` and repeated in `foliage_wind.glsl`; the test keeps them within those boundaries.

#### History of the rule

- **First, on the project.** Head - square of speed, slope `0,6 + 0,4·G` from the crest of waves. At the peak of the gust 16 % length, between the gusts, the tip of the 85 sheet cm walked on 0,2–3,4 cm. With 14 m it is 1–2 pixel of the frame 2560×1440 (pixel - about 1,3 cm): the edge stood.
- **Second, the circle of editing.** Head `(v / 5,65)^0,75` — 0,38–0,60 between gusts;  `0,5 + 0,5·G` slope – from rest to complete. Between the gusts, the tip of the 85 sheet cm went to 0–5,2 … 0–8,2 cm, but over the wave period. In `ledge-steady`, the tips went to the 2–4 pixel, on 2–3 the strip stood. In `ledge-wind`, the impulse was not read by the event: the pressure for the impulse grew only from 0,58 to 1.
- **Then the wind was against the wall, and he stayed.** The wind that runs into the wall turns along it completely and maintains its speed; side - in its part along the wall, the transition through zero smoothed into 0,04. The `ledge-near` wall stands to the wind almost in the forehead, and without this, its leaves received less than a third of the head.

### Clips

Filmed on Ryzen in 2560×1440 with a `scripts/bench/landscape-rock-material.bench` script  `rock-grass-tufts-3` (copy of `rock-grass-tufts-2` with `"foliage": {}`): one run with `JIVAT_FOLIAGE=0`, one without. The pairs "off | on" lie outside git in `~/.local/share/gothic-ai/remaster/landscape-living-foliage/`. Each half is a full frame, reduced to 1920×1080. All five re-shot with the third rule.

| File | Length | Size | What's filmed |
|---|---|---|---|
| `ledge-wind.mp4` | 14 s | 8,1 MiB |  `ledge-near` (5 m), 12:00; peak of the world gust (5,64 m/s) at 7 second |
| `ledge-steady.mp4` | 8 s | 3,1 MiB |  `ledge` (14 m), mid-sleep (1,62 m/s) at 4 second |
| `ledge-steady-crop.mp4` | 8 s | 2,4 MiB | the same clip, strip cutout in native size, without reducing |
| `walk-ledge.mp4` | 8 s | 15,3 MiB | the hero goes west under a strip along the stretch, where the bundles hang most thickly, in the sun; camera on the left. The clip is not tied to the gust |
| `eve-backlit.mp4` | 8 s | 3,5 MiB | 20:15, sun-light; gust peak at 4 second |

The sheet for the lumen - in git:

![Lighting: off and on](shots/eve-backlit-pair.jpg)

*At the top - full frames, at the bottom - the cutout of 1280×720 in native size. Left off, right on.*

### Judgment by clips

The measures are the same as on previous moves: the proportion of pixels of the band that change over the course of the ⅓ c, and leaf-tip green pixels in narrow columns of the frame.

**`ledge-steady`, 14 m between gusts: the criterion is fulfilled.**

- The strip moves all the time. It changes by a quarter 1,6–2,3 Percentage of pixels in each half-second of a video; quietest second — 1,67 %. Without wind, 0,3–0,5 % (noise of the frame), the second rule was 0,7–1,05 %.
- The tips of the long leaves go on 4,3–8,6 (pixel 14), short beams on 3–7,5. Under the second rule 0,4–2,3.
- Neighbors are going at odds. On the section "place-time" strips of leaves are wavy, phases in neighbors are different, the scale of each grows, then falls. Without wind, straight lines.
- Disclaimer: A single sheet at a minimum of its beat subsides for a second to a 0,2–1 pixel while neighbors move. Short beams are at the bottom edge of the given 5–9 pixels.

**`ledge-wind`, 5 m: breeze reads; the event is a surprise, but with two reservations.**

- Between gusts, the leaves swing on 5–13 pixels with a frequency of 0,62 Hz and a beat. It's a breeze, not a shiver. It changes by a quarter 6,9–8,5 percent pixels of the band; windless — 0,2–0,4 %.
- gust: tilt averaged by mach, beyond 2,5–3 c goes to 13 pixels, around 4,5 c holds on to 12–14 and beyond 2 c returns. After a gust, it is 3–6 pixels lower than before: lull after gust deeper. In the gust changes 10–14,5 % of pixels.
- Roots stand (on the test - up to 0,35 cm). The leaves at the peak are sharp, there are no tails under TAA. Shadows on the stone follow the leaves.
- ** 1 clause: "holds" is true for the average tilt, not for the fixed sheet.** On the tilt, the sheet swings on the 17–24 pixel. At the bottom of the mach, it returns roughly where the top of the breeze swing reaches;  5,6 % of length is not suitable for rest. Handle one - `SwingTop`: less swing in a rush - more evenly "holds", but the sheet is quieter.
- ** 2 clause: along the edge, the gust runs weaker than before.** The pressure is one number on the stage, so the leaves lie all over the edge at once. Only ripples of waves run, about 4 % of the length of the sheet. To run the front of the impulse, the pressure must be delayed in place. It's a new plan, he didn't go into that move.

**`walk-ledge`: wind sees the whole clip.**

- The strip is in the sun and in the frame all 8 s; bundles - in 10–13 m from the camera. At the last second, the left quarter of the frame is occupied by the crown of spruce.
- The halves differ in 0,4–0,9 % pixels in the first 7 c and 0,3 % in the last. In the previous video after the 5 second was 0,03–0,17 %.
- The leaves when the camera moves are sharp, there are no double contours.
- The grass layer under the leaves is immobile. From this distance, it's not striking; judgment - by the user.

**`eve-backlit`: warm-green.**

- `FoliageThroughTint` shifted from `(1,1, 1,0, 0,5)` to `(0,75, 1,15, 0,32)`. The brightness of the lumen is the same (0,0489 → 0,0491).
- The shade of glowing pixels - 71° at saturation 0,62; brightest quarter — 66°. Grass layer on the same evening frame - 77°, bundles of grass layer at noon — 72°. The previous color was 51° (brightest quarter - 47°): ochre.
- On the frame, the beams are read by the same grass illuminated from behind: warmer and lighter layer, without ochre and without neon green.
- That the leaf in the shadow does not glow, this view does not show: all the beams in the frame are in the sun. The shadow multiplies both direct light and lumen.

### Cost

**I tried on the last move, before the rule change; with the third rule, no.** The third rule added to the apex of the foliage two sinuses, two cosines, a root and several rounds per passage. Under the condition of the move, the measurement is repeated only if the score has grown by more than a few sinuses. Numbers below - former.

RTX 3080, 1920×1080, without screen, `gq quiet` request, median time of video card for 8 s (1007–1046 frames). Two rounds to the side, mixed up; two more with the passage time (`JIVAT_GPU_PASSES=1`).  1 — `road-3`, the form 2 - beams at the camera (`ledge-near`), added to the `scripts/bench/perf-rock.bench`.

**Scene, Ms** (the first two numbers are without the time of passage, the second two with it):

| Type | Off | Included |
|---|---|---|
| `road-3` | 2,67 2,69 · 2,68 2,61 | 2,58 2,69 · 2,62 2,82 |
| `ledge-near` | 2,63 2,60 · 2,60 2,71 | 2,71 2,61 · 2,61 2,77 |

**Passages, MS** (two runs off | two on):

| Passage | `road-3` | `ledge-near` |
|---|---|---|
| `GBuffer` | 0,415 0,407 \| 0,409 0,415 | 0,463 0,474 \| 0,458 0,465 |
| `VSM-rendering` | 0,260 0,256 \| 0,258 0,264 | 0,248 0,259 \| 0,248 0,246 |
| `VSM-visibility` | 0,108 0,106 \| 0,106 0,110 | 0,054 0,059 \| 0,057 0,058 |
| `VSM-pages` | 0,086 0,085 \| 0,087 0,088 | 0,088 0,090 \| 0,088 0,088 |
| `DirectSunLight-VSM` | 0,293 0,290 \| 0,292 0,298 | 0,330 0,341 \| 0,330 0,334 |
| `AmbientLight` | 0,076 0,076 \| 0,077 0,076 | 0,090 0,090 \| 0,091 0,090 |
| `TAA` | 0,129 0,126 \| 0,127 0,130 | 0,132 0,133 \| 0,132 0,134 |

No pass is more different than 0,007 ms; two runs of one side diverge to 0,011 ms. Price in noise on both kinds.

Probe clause: `scripts/perf.sh rock` ends with 1 code - its verification expects four views from the place and without a screen rejects running through the rhythm of the application. The data are complete; numbers taken from `frameprofile.csv` runs.

### Footage off the field

**Coded.** Each new shader branch is under a `BK_FOLIAGE` or bit 6. The shared paths received only six vectors at the end of the scene data and two basket fields that were free.

**By personnel.** Stop frames assembly PR beams with a set of `rock-grass-tufts-2` (no field) against this branch with a switch in 0, Ryzen, 2560×1440:

| Type | The pixels matched exactly | The biggest difference, from 255 |
|---|---|---|
| `road-1` | 99,99 % | 8 |
| `road-2` | 100,00 % | 1 |
| `road-3` | 99,97 % | 23 (more 2 - y 0,001 %) |
| `road-4` | 99,10 % | 11 (more 2 - y 0,002 %) |
| `ledge` | 100,00 % | 2 |
| `ledge-near` | 100,00 % | 1 |

For comparison, the included foliage changes more than  2 from 255 from 2,0 % (`road-2`) up to 6,7 % (`ledge-near`) pixels.

Three views with a hero or a fire in the frame (`arch`, `eve-1`, `eve-3`) diverge in fine noise throughout the frame in 2,9–7,4 % of pixels. The two runs of this branch differ equally (`eve-1`: 4,9 %): this is the scattering of the test bench on the fire particles and the hero, not the material.

**Reservation.** The staff was compared before the rule change; after that, the comparison did not repeat. The comparison goes through the switch: "set with field, foliage off" vs. "set without field" on the previous assembly. The new `main` build was not filmed for him.

### Tests and checks

- `gothic-material-texture-test`  Ryzen, 821 570 statements:
  - `foliageRecords` — omission, number boundaries, fieldless record, error record rejection, separate basket of material with field;
  - `foliageWindMaths` — rule on the processor: the root stands, the length of the shoulder is retained, the pressure, tilt, swing and trembling from the table above, the frequency of swinging along the length of the sheet and their beating, the neighbors are not in step the total ceiling 0,30 is rad, the supply of boxes covers the top in any wind, the wall does not let the leaf into the rock, equal tics give an equal response, the switch and packaging.
- `glslangValidator`: 399 variants of affected shaders, no errors.
- The path without mesh shaders and without VSM (`JIVAT_MS=0 JIVAT_VSM=0`), Ryzen, two stop frames at the peak of the gust: the leaves are tilted the same way as on the main path (on the leaf pixels, the average difference with the main path 6–7 from 255 vs. 31–38 with the foliage off), the clearance in 20:15 is.
- This path is checked before the rule change; the third rule is not resubscribed the (rule is called from the same general function of the vertex).
- **Metal Tempest (2026-11-30, [issue #1317](https://github.com/kaifaty/GothicAI/issues/1317) closed):** Mac M1 Pro, build `main` (`550d6d4cd`), 1600×900, set `rock-grass-tufts-3`.
  - clip `ledge-wind` (300 c in)the sections of the calm (`1,0 с`) ↔ peak gust (`5,0 с`) the drooping leaves are markedly deflected to the right (13,30 % of pixels of the beam band differ more than 15 from 255, maximum 122), roots on the edge and rock are fixed, there are no TAA tails, the shadows of the leaves on the stone are shifted along with them.
  - Light `eve-backlit` (20:15): paired with `JIVAT_FOLIAGE=0` against the foliage included (`render: foliage = 3`) the beams against the sun glow warm yellow-green as in bindlessSo, and `-bl 0`.
  - The assembly line error-free magazine (`failures=0`).

![ Mac Metal: switched off and on](shots/mac-eve-backlit-pair.jpg)

### Limitations

- Tracing and GI (`-rt`, `-gi`, default switched off) see the sheet still and without a lumen. The frame wasn't checked.
- Only the sun shines through. Lamps and background light sheets do not shine through.
- The sheet tilted in the plane of the wall slightly changes the length (according to 5 % for one sheet of the wall 13). In the clips, the stretch does not catch the eye; it was not measured separately, the measures from the 2 of the project were not applied.
- The grass layer under the bundles does not move.
- The wind pressure was one number on the stage: in a gust, the leaves lay down at once all over the edge. With [grass-system](../2026-11-14-grass-system/README.md#clips) (2026-11-14) the pressure is taken in place: the gust goes along the 5 m / s front along +Z and comes to the beam with a delay on its `z`. Numbers of the sheet and the rule of inclination former. On the form of `ledge-wind`, the edge lies across the front, so there the gust still comes to the entire lane at once, on 1–1,5 from the later former.
- A separate sheet in the minimum beat for a second dies down; stripe is not worth.
- Copies, camera ring, detail levels and shade of ground - the rest of the 3 stage: made for grass meadows in [grass-system](../2026-11-14-grass-system/README.md#outcome); squirrels remain objects.

## 1. Goal

The beams on the edge are now stationary and dark against the sun. Two properties:

- **Wind.** The leaves come in gusts that run along the edge, and quiver shallowly themselves. Roots stand.
- **Light.** When the low sun stands behind the grass, the leaves glow.

The framework is set in advance and not discussed here:

- It only works with materials with a field; it's one beam material now.
- The grass of the `fringe` layer, painted in the stone, does not move. Whether the fixed short grass interferes under the swinging leaves - the clip will decide.
- The stile remains a still, the gust is visible, there is no rubber: the roots do not slide, the sheet does not stretch more than a few percent.
- Nothing fits under the original pixels.
- Repeats, ring around camera, detail levels and color off the ground are not that task.

## 2. Reference

### Wind

| What | Number | Wherefore |
|---|---|---|
| The wind of the world | 1,55–5,65 m/s at `scale` 1 (1–3 Beaufort score) | `Jivat/common/physics/worldwind.h:12` |
| The surge of world | once in 32 s, above half the force around 8,5 s (in the test environment the wind period 6 s, gust once in 19,35 s — [came out](#what-happened-differently-than-in-the-project)) | ibid.: term `2,8·gust⁴`, period 10 s / 0,31 |
| Directing the world | ±0,34 jolly aroundZperiod 141 and 73 s | there |
| The tip of a blade of grass in a gust | 10–30 % her height | [light-and-wind](../2026-11-13-grass/research/grass_shading_lighting.md) |
| Tip shaking | 2–5 % heights, 1–2 Hz | there |
| Hanging sheet 85 cm as pendulum | frequency 0,66 Hz | `T = 2π·√(2L/3g)` homogeneous |
| Hanging sheet 40 cm | 0,97 Hz | same |
| Wind pressure 5,65 m/s per sheet in the forehead | about 23 N/m² | `½·ρ·v²·C`, `C` ≈ 1,2 |
| Leaf weight | about 2 N/m² | 0,2 kilome² |

The pressure in the gust is an order of magnitude greater than the weight of the leaf: a free sheet would lie in the wind. In life, this does not happen, because the leaf lies on a stone, rubs against its neighbors and stands to the wind with its rib. Hence the conclusion: scale - the choice of the artist within the range of the study, not calculation. Frequency calculation confirms: own 0,7–1 Hz at the leaf and 1–2 Hz at the tremors converge.

### Light

| What | Number | Wherefore |
|---|---|---|
| Leave misses the sheet | 10–15 % light at 550 nm, about the same amount reflects | note |
| Color of the light that passed | more yellow and more intense than the reflected | there |
| Formula Crysis | `saturate(dot(V,−L))⁴`, mixed with the light wrapped behind `saturate(dot(−N,L)·0,6+0,4)`, multiplied by shadow | GPU Gems 3,  16 chapter, as retold in the note |
| Sun in 17:30 (view `eve` test bench) | 40,7° over-the-horizon | `Jivat/common/graphics/sky/sky.cpp:81-122` |
| Sunshine 20:00 / 20:15 / 20:30 | 18,2° / 15,4° / 12,6° | there |
| Sunshine 6:15 / 6:45 | 17,7° / 23,0° | there |

Light is visible when the sun is low and in front of the camera. Evening view of the test bench is filmed in 17:30, there the sun is high - it takes another time to receive.

### How other projects solve this

- **Crysis**: the bend is considered at the top, after displacement, the length to the root returns to the original. The weight of the curve is painted in the color of the top. Trap - without returning length, the grass stretches.
- **Ghost of Tsushima**: wind – scrollable texture of noise, gusts are visible as waves across the field. Board - sampling texture in the top shader.
- **Horizon**: shadows of vegetation are drawn from fixed models. For low grass on the ground, it's imperceptible.
- **A common trap**: without past position of the top, temporary smoothing smears the foliage.

The sum of sinuses instead of the texture of noise is chosen because it repeats exactly from the tick and does not require sampling in the top shader.

## 3. What's in the engine

### Recording path

| What | Location |
|---|---|
| Disassembly of the recording: `albedo`, `normal`, `orm` | `Jivat/common/resources_textures.cpp:178` |
| `hair`, `strand`, `eye` | there, `:231`, `:239`, `:247` |
| `projection` | there, `:268-278` |
| `fringe`; wrong field rejects the entire record | there, `:283-310` |
| The recording falls on the material: only solid, not water, without animation of frames and UV | `Jivat/common/graphics/material.cpp:71-99` |
| Comparison of materials takes into account the recording fields | there, `:133-135` |
| Basket flags; last `BK_FRINGE = 0x4000`, `0x8000` free | `Jivat/common/graphics/drawbuckets.h:82` |
| Recycle Bin: 128 byte, `padding0` free at the end and `padding1` | there, `:111-114` |
| Only scalars: the array in the basket dropped the video card on Metal | there, `:101` |
| Filling the basket: box of a mesh, flags, edge | `Jivat/common/graphics/drawbuckets.cpp:260-263`, `:300`, `:326-335` |
| Records test | `Jivat/tests/material_texture_test.cpp`, `fringeRecords` |

### Top of the mountain

| What | Location |
|---|---|
| The GLB loader reads the position, normal and UV; no-top | [`docs/own-content-meshes.md`](../../../docs/own-content-meshes.md) |
| General function of the top for all passes | `Jivat/shader/materials/vertex_process.glsl:205` |
| The state of rest | there, `:214` |
| The world situation | there, `:286` |
| Motion vector: `(prevMat − obj.mat)·local + obj.mat·(local − v.pos)`, only when `scene.motionVectors` | there, `:350-378` |
|  VSM shadow pass takes on the same function | `Jivat/shader/materials/main.vert:130-131` |
| Motion vectors are included only in the main form | `Jivat/common/graphics/sceneglobals.cpp:248` |
| Scene Time: `tickCount32` from the world's tick | there, `:225-228` |
| The sphere of cutting off the object grows at the wave scale | `Jivat/common/graphics/drawclusters.cpp:45` |

### Wind

| What | Location |
|---|---|
| The wind of the world is a pure function of the tick | `Jivat/common/physics/worldwind.h:12` |
| Full-slant object: `legacy ? (0,0,4) : sample(...)` | there, `:22-42` |
| Who receives it: original items from `anim_mode` | `Jivat/common/graphics/objvisual.cpp:354-362`, `visualobjects.cpp:819-826` |
| Wind settings: enabled, 4 + 6 period with | `Jivat/common/settings.cpp:187-189`, `renderer.cpp:173-177` |
| Wind force from fabric: 0…4, smoothed | `Jivat/common/physics/cloth.cpp:331`, `renderer.cpp:588` |
| Stand team `cloth wind calm\|natural\|gust` → 0, 1, 2 | `Jivat/common/testbench_cloth.cpp:751-753` |

The beams of the `anim_mode` layer do not have, the slope does not affect them completely.

### G-buffer

| What | Location |
|---|---|
| Outputs: RGBA8 color, normal R32U, ORM RGBA8, movement RG16F | `Jivat/shader/materials/main.frag:32-39` |
| Alpha color tips: 1 bit flat, 2 mask, 3 water | `Jivat/shader/common.glsl:140-156`, `main.frag:95-112` |
|  4 bit – hair, 5 bit – eyes;  0, 6, 7 bits are free | `Jivat/shader/common.glsl:161`, `:171` |
| Hair puts the direction of the strand in the channel of "metal: hair has no metal" | `Jivat/shader/materials/main.frag:543-545` |
| `orm.a` = 1 pixel-side | there, `:461` |
| Sun Passage: Signs of Hair and Eyes | `Jivat/shader/lighting/direct_light.frag:262-264` |
| A shadow is not sought if `N·L ≤ 0` | there, `:214-216` |
| The following is `materialBrdf`, only with `light > 0` | there, `:318-326` |
| Other readers of the signs and ORM | `lighting/light.frag:542-543`, `lighting/ambient_light.frag:104-154`, `lighting/rt/probe_ambient.frag:180`, `:216` |
|  VSM page markup misses the pixel with `N·L ≤ 0` | `Jivat/shader/virtual_shadow/vsm_mark_pages.comp:197-199` |
| The shaking mask of their GLB: the threshold from the UV cell and the frame number TAA | `Jivat/shader/materials/main.frag:912` |
| The beam shader variant | `Jivat/shader/CMakeLists.txt:211` (`main_obj_g_at_orm`) |

The cards are written on both sides with the same normals ([`glb_cards.py`](../../../scripts/content/glb_cards.py), `quad(..., both=True)`). Normal at 75 % looks from "the rock and up" (`landscape_grass_tufts.py:55-56`).

### Shadows, tracing, switches

| What | Location |
|---|---|
| VSM each frame cleans the table, marks the pages from the screen and draws them again | `Jivat/common/graphics/renderer_vsm.cpp:67`, `:95`, `:162-166` |
| VSM included everywhere except Apple | `Jivat/common/commandline.h:74` |
| Tracing: BLAS is built on the resting mesh, the subject is the matrix | `Jivat/common/graphics/visualobjects.cpp:349` |
| Mask in trace | `Jivat/common/graphics/rtscene.cpp:329` |
| Variable test bench: sample | `Jivat/common/commandline.cpp:36-41`, `graphics/eyeshader.h:7-11` |
| Player setting plus variable test bench: sample | `Jivat/common/graphics/renderer.cpp:298-304` (`taaReactive`) |

### Bundles

Beam axis: X along the wall, Y up the surface, Z from the rock ([`landscape_tuft_spots.py:22`](../../../scripts/content/world/landscape_tuft_spots.py)). In the shader, it's columns `obj.mat`.

- **Hanging leaf** (`landscape_grass_tufts.py:135`): root at `(x, 1,5, −3)` cm, i.e. in 3,4 cm from the X axis and at 3 cm inside the rock. The leaf goes through an inflection down along −Y. The tip is only 2–4 cm. The slope of the sheet in the plane of the wall is turned around the point `(x, 0, 0)`.
- **Standing sheet** (`:161`): two quadrangles from the beginning of coordinates along the axis "up and out of the rock".
- **Mesh**: 10  24–48 triangles, length of hanging part of 25–86 cm. Total 68 340 triangles on 1848 beams.

Leave slopes in the wall plane (`:63-75`): 11 from 13 cards - up to 8°, one 14°, one thin card 20°.

## 4. Project

### 1. Announcement

```json
"OWN_LANDSCAPE_GRASS_TUFTS.TGA": {
  "albedo": "landscape_grass_tufts/albedo.dds",
  "orm": "landscape_grass_tufts/orm.dds",
  "foliage": {"wind": 1.0, "flutter": 1.0, "translucency": 0.6, "anchor": "line"}
}
```

| Field | Meaning | Default | Borders |
|---|---|---|---|
| `wind` | wind-multiplier | 1 | 0…4 |
| `flutter` | jitter | 1 | 0…4 |
| `translucency` | the fraction of light passing through the sheet | 0,6 | 0…1 |
| `anchor` | where the root is: `line` - on the axis X mesh | `line` | until `line` |

Empty `{}` object includes silent foliage. The wrong value rejects the entire record, as if `fringe`.

**The Way to the Shaders:**

1. `MaterialMapFiles` gets fields when parsing the record.
2. `Material::foliage` compares materials.
3. The basket gets the flag `BK_FOLIAGE = 0x8000`. The `padding0` field becomes `uint foliage`:  8 bits on `wind`, `flutter`, `translucency`, and `anchor`. The basket size remains 128 bytes, no arrays, `padding1` is free.
4. The top shader reads the basket in `processVertexCommon` and takes the shoulder length from the box of the mesh, which is already in the basket.
5. `main.frag` puts a bit of foliage and writes the strength of the (lumen item 6).
6. The sphere of cutting off the object grows on the largest scale, like a wave of water.

The new code is placed in new files: `shader/materials/foliage_wind.glsl`, `common/graphics/foliagewind.h` (the same rule on the processor for tests and for general scene numbers), switch modeled on the computer `eyeshader.h`.

**What you need to mix the base with the named texture** (trees, bushes, ferns of the original) - I say, I do not do:

- The record is already tied to the name of the texture and will lie on any material of the base with it. It works today.
- These nuisances don't have a root line. Need a second anchor mode: weight in height above the bottom of the box mesh.
- The bit of foliage is now read only by pixels with their cards (`orm.a`). A record without cards should put this sign on its own.
- The inclination of the whole object (`visualobjects.cpp:819`) and the wind in the tops must be diluted: either one or the other.
- The stem and leaves on the same texture require a weight that geometry does not have. This is the case for the color of the top, that is, for the decision on the format.

### 2. The weight of the curve

No new attribute needed. Rule in local beam axes, up to the subject matrix:

```
pivot = (p.x, 0, 0)                 точка оси X над вершиной
r     = p − pivot = (0, p.y, p.z)   плечо
s     = |r| / reach                 0 у корня, 1 у самого дальнего кончика меша
d     = D · |r| · tan(θ) · mix(0,35, 1, s)
p'    = pivot + normalize(r + d) · |r|
```

`D` — wind direction in the beam axes (point 3), `θ` - angle of inclination, `reach` - the largest shoulder on the box of the mesh.

What does it mean:

- **The root stands.** The root has a 3,4 cm shoulder and a 0,35 weight: in a gust it shifts less than by 2 mm, and this is inside the rock.
- **The leaf swings, not stretches.** The length of the shoulder is maintained precisely. The hanging leaf walks with a pendulum around the root, the standing bends.
- **The tip goes beyond the middle.**  `mix(0,35, 1, s)` multiplier gives a bend, not a rotation of a hard plate.
- **The leaf doesn't go to stone.** From `D` removed part directed to the rock; rock-lift left small.

What the rule does not know - the slope of the sheet in the plane of the wall. The top swings around a point above itself, not around the root of its leaf. The tilted sheet at the same time slightly changes the length `½·sin(2α)·sin(θ)`.

| Leaf tilt α | How many cards | Change in length at peak gust (θ = 0,16) |
|---|---|---|
| up to 8° | 11 from 13 | up to 2,2 % |
| 14° | 1 | 3,7 % |
| 20° (thin sheet 25–36 cm) | 1 | 5,1 %, it's 1,3–1,8 cm |

This is the limit of "several percent" of the problem, one sheet - at the border. If the clip shows rubber, measures in order:

1. Reduce slope (`K` in paragraph 3).
2. Collect these two sheets with a tilt to 8° in the new set - an option `landscape_grass_tufts.py`, the old sets do not touch.
3. The exact solution is the root of the leaf at each top. This is a new attribute, that is, a condition of stopping; I don't do it without a decision.

**Set.** No need to reassemble the bags. New set – a copy of `rock-grass-tufts-2` with a `foliage` field in the record. It is made by the option of the same script; overlapping of meds, atlas and layer bytes in bytes are checked `diff -r`.

**Rejected weight-based methods:**

- Weight in UV – breaks UV, which reads the texture of the trace and the shaking mask.
- Color of the top `COLOR_0` - editing the loader and the composition of the top.
- The weight above the bottom of the box is suitable for trees, but the drooping leaf has a root at the top.

### 3. Wind field

**Where it comes from.** The processor considers speed to be the same rule as the tilt of objects: `legacy ? (0,0,4) : WorldWind::sample(тик, период, включён, сила)`. At the end of the scene's total data (`SceneDesc`) four vectors are added: direction and pressure for this and past tick and wave phases for this and past tick.  `worldwind.h` file is not changed. Grass, trees and fabric get one wind.

**Pressure.** `q = (|v| / 5,65)²`: 0,075  0,25 in flat wind, 1 at peak of world gust.

**Inclination angle.** `θ = atan(K · wind · q · (0,6 + 0,4·G))`, `K = 0,162`,  0,30 ceiling delighted. `G` — the sum of two traveling waves from −1 to 1:

| Wave | Length | Period | Speed | Direction | Share |
|---|---|---|---|---|---|
| Large | 24 m | 6 s | 4 m/s | +Z, midwind | 0,55 |
| Small | 9,5 m | 3,2 s | 3 m/s | turned 55° to +X | 0,45 |

Wave phase – `fract(dot(x, d)/λ) − (тик mod T)/T`, where `x` is the beam’s place in the world. The directions of the waves are constant: if you rotate them with the wind, the phase in 300 m from the beginning of the coordinates would jump for whole periods.

**Why are there two waves and at an angle.** The wall of the `ledge-near` type looks at −Z, meaning the wind blows almost into the forehead. A big wave comes to such a wall all at once: the strip breathes at once. Small goes along it with an apparent length of 11,6 m and a speed of 3,6 m / s - this is the gust running along the edge. On the wall along Z, roles change.

**Wind against the wall.** In the axes of the beam, the wind is spread out into a part along the wall and a part into the wall. The flow of the wall goes along it, so:

- along the wall: its part plus half of the resistant, with the sign of its part smoothed near zero;
- rock: retracted;
- from the rock (leeward wall): 0,35 from its part;
- along the axis of the sheet: removed by maintaining the length.

Without the "half-strong" leaves on the wall of `ledge-near` almost would not swing: there comes no more than a third of the wind along the wall.

**Trembling.** Two sinusoids 1,3 and 1,9 Hz (770 and 530 ms). The beam phase is the hash of its place, the sheet phase is from local X (0,35 is glad on cm, which at the same time slightly twists the card across the width).  `L · flutter · (0,004 + 0,022·q)`, weight increases to tip squarely.

**Span of the tip, see** (bracketed - fraction of length):

| Wind |  40 sheet see: slope | quiver |  85 sheet see: slope | quiver |
|---|---|---|---|---|
| Style, 1,55 m/s | 0,1–0,5 (up to 1,2 %) | ±0,2 | 0,2–1,0 | ±0,5 |
| Smooth, 2,85 m/s | 0,3–1,6 | ±0,4 | 0,7–3,4 | ±0,8 |
| Peak gust of the world, 5,65 m/s | 1,3–6,4 (up to 16 %) | ±1,0 | 2,8–13,6 | ±2,2 |
| `cloth wind gust` peak | up to 11,8 (ceiling) | ±1,5 | up to 25 | ±3,3 |

Range in the column "tilt" - from the trough to the crest of the wave.

**Why are these numbers.** Study gives tip 10–30 % height in gust.  16 % is taken for three reasons: the sheet is on a stone; the card is separated from the cliff by 2–4 cm, and a large sweep will show that it is flat; a greater angle stretches the tilted leaves (item 2). Shake in 2,6 % - at the lower end of the range 2–5 %. In calm, the tip goes half a centimeter: it scarcely "breathes".

**Repeatability.** All phases are the integer remnant of the world tick, reduced to the fraction of the period on the processor. With a fixed step, the movement is the same from run to run. On pause, the past tick equals this, the movement is zero. `zWindEnabled=0` or force 0 - leaves test bench. Without tissue physics, wind is constant, 4 m/s, waves and tremors remain.

### 4. TAA and vectors

**What happens if you do nothing.** With 5 m pixel - about 0,4 cm. The jitter in a gust leads the tip at a speed of up to 22 cm / s, that is, about 1 pixel per frame, and with 2 m — 2,5. A sheet of width 4–8 pixels at the same time:

- takes the story from the stone behind him, and the restriction in the neighbors pulls its color to the stone;
- tail edgewise;
- the mask does not shake: its threshold is tied to a UV cage and travels with the leaf, but history does not.

**What's going on.** Displacement is added in local axes to the matrix of the object. In `scene.motionVectors`, the same rule is considered a second time—from past ticks and past winds—and inserted into the finished formula (`vertex_process.glsl:378`) as the past local position. Formula doesn't change. The second count is only in the main form: in other species `motionVectors = 0`.

**What's left.** The footprint on the stone is where the leaf just was: history is there from the leaf, it will be cut by the restriction on the neighbors. The shadow of a leaf moves on a fixed stone without its vector, just as the shadows of people today.

### 5. Shadows

Choice: **same wind in the shadow passages.**

| Variant | What's going on | Cost |
|---|---|---|
| Same wind | shadow follows leaf | squirt-top |
| A still shadow | in a rush, the leaf leaves its shadow at 10 cm and more; stone behind it in 5–10 cm, discrepancy visible | 0 |
| No shadow | the leaves form shadows disappear - part of the species | saves passage |

Why is the first cheap:

- Code common: shadow passage takes the same `processVertexCommon`, no separate branch is needed.
-  VSM has no cache of pages: each frame table is cleaned and pages are drawn again. The movable sheet doesn't drop anything.
- Cascades of the spare path are also drawn every frame.

Expected price: `road-3` pass `VSM-rendering` costs 0,27 ms, beams added 0,005–0,008 ms. Wind count is the share of this additive, that is, in the noise. Checked and at the place where the beams are close to the camera.

The sphere of cut-off grows on a scale, otherwise cutting off in appearance and on pages of shadows would cut off the deviated sheet. The grass is still covered in shadows.

### 6. Light through leaves

**How light recognizes foliage.** `main.frag` for a basket with `BK_FOLIAGE`, puts a bit of 6 prompts (`GBufFoliageBit = 1 << 6`) and writes `translucency` in `outOrm.b`. It's the same thing as hair: bit plus channel of metal that the material doesn't have. It can only be read by pixels with its cards (`orm.a > 0,5`). Four ORM readers (sun, lamps, background light, samples) for the foliage pixel consider metal to be zero.

The composition of the G buffer does not change: the same four goals, the same formats, the free bit is occupied. But this is a common resource, so it is put into question.

**Formula in the Sun's Passage** (`direct_light.frag`), leaf-only:

```
front   = max(N·L, 0)
through = t · saturate(dot(V, −L))⁴ · saturate(1 − 1,5·N·L)
свет    = albedo · sunColor · тень · (1/π) · (front + through · tint)
```

- **Painted with leaf.** `tint` shifts the color of the sheet to yellow: the first value `(1,1, 1,0, 0,5)`. It's got one round of editing.
- **Shadow cut.** The shadow is sought once and multiplies both. The leaf in the shadow of the rock doesn't glow.
- **At noon on the illuminated grass - nothing.**  `saturate(dot(V, −L))⁴` multiplier is zero when the sun is not in front of the camera. In the form of `ledge-near` in 12:00, it is equal to 5·10⁻⁵.
- **Limited.** The largest additive is `t` from the brightness of the sheet illuminated in the forehead.

**What do the same standards mean on both sides.** Normal doesn't say which side of the card is lit: it looks "from the rock" at both. So the Crysis wrapped-light formula for `−N` doesn't work here, it would illuminate both sides equally. The side determines the view: the multiplier `V·(−L)`. The `1 − 1,5·N·L` multiplier extinguishes the lumen where normal is already turned to the sun so that the light is not counted twice.

**Three places where today's code will interfere:**

1. A shadow is not sought `N·L ≤ 0` (`direct_light.frag:215`). For foliage, the search goes when `front + through > 0`.
2. Shifting the point to normal at `N·L < 0` takes it away from its own card, and the sheet shades itself. For foliage, normal in search of shadow turns toward the sun.
3.  VSM pages are not marked for the pixel with `N·L ≤ 0` (`vsm_mark_pages.comp:197-199`). For foliage, the markings always go. This is the fifth bit reader.

**Thickness map** — not yet. If necessary, `main.frag` will multiply `translucency` by AO from ORM (the root is darker);  G buffer composition is the same.

Only the sun. Lamps and background light do not shine through the foliage.

### 7. Tracing and GI

`-rt` and `-gi` is off by default. Limitation:

- BLAS rest-sacked. The rays of shadows (further than the first cascade) and samples see the sheet motionless.
- Reflected light considers the sheet normal matte: there is no lumen in GI.
- With `-rt`, the far shadow of the sheet stands while the nearest of VSM moves. Beams beyond the first cascade are small, the divergence is expected to be invisible; single-frame.

### 8. Switches

- By default, enabled.
- `JIVAT_FOLIAGE=0` — turns off both properties, for test benchs and the left half of clips.  `wind` and `light` leave one of the two to judge separately.
- `[INTERNAL] foliage=0` in `Gothic.ini` - for the player; variable-board overlaps. Sample — `taaReactive`.
- Line in [`docs/features/engine-render.md`](../../../docs/features/engine-render.md). File under the ratchet of debt, the line will be short with a link here.

**What will remain untested.** There are no assemblies on Mac, therefore, they are not checked: the transfer of shaders to Metal, the path without mesh shaders and cascades as the main path of shadows. What partially closes this `glslangValidator` on all the affected options and one run on Ryzen with `JIVAT_MS=0 JIVAT_VSM=0`. The basket remains from the scalars – the known cause of the failure on Metal bypassed.

### 9. Cost

| Passage | What's added | Waiting |
|---|---|---|
| G-buffer | the wind counts twice to the (top this and past tick) | in noise: the beams added 0,006–0,017 ms entirely |
| Shadows VSM | wind count once to the top | noiselessly |
| Page marking | pages under the leaves, turned from the sun | a few pages in the frame against the sun |
| Sunshine | bat-line; for foliage - degree and one search for shadow | noise: foliage in `road-3` — 1,3 % pixels |
| Processor | wind sampling twice overscreen | paltry |

Wind count – around 40 operations and four sines to the top. The frame is no more than 68 340 beam triangles.

**How measured.** `scripts/perf.sh rock`, switched off and on, two runs mixed: `GBuffer`, passes VSM, `DirectSunLight-VSM`, frame. Plus, the new test bench at `ledge-near`, where the beams are close to the camera: it is a few lines in `perf.sh` and a short file test bench. The previous meter noted that there is no such price.

### 10. Acceptance

Clips on Ryzen, 2560×1440, in `scripts/bench/landscape-rock-material.bench`.  MP4 " | off" is on, outside git, up to 25 MiB.

| clip | Camera and time | What should be seen |
|---|---|---|
| `ledge-wind`, 10 s | camera `ledge-near`, 12:00; the first 4 s - the wind of the world without gust, then `cloth wind gust` | in calm, the leaves barely breathe; gust comes in wave along the strip; roots; shadows follow leaves; no tails |
| `walk-ledge`, 10–12 s | the hero goes under a strip of grass along the lower wall of the ledge, the camera next | in the movement of the camera, the leaves do not smear or flicker; the grass under them doesn't look dead |
| `eve-backlit`, 8 c and stop frame | 20:15, sun-chamber | the leaves glow warm green, the rock behind them is dark; leaf in the shade |

**Why not 17:30 and not `ledge-near`.** In 17:30, the sun is on 41°.  `ledge-near` wall looks at −Z: evening sun behind it, morning shining on its forehead.

**Places for `eve-backlit`.**  1848 seats squash: long hanging beams on the wall on which the sun slides. Camera - 4,5 m from the group against the sun, 1,2 m from the wall:

| Time | Bundle group | How many | Camera |
|---|---|---|---|
| 20:15 | (28202, 3530, −831) | 13 | (27887, 3440, −1117) |
| 20:15 | (36762, 4727, 3197) | 13 | (36605, 4676, 2748) |
| 20:15 | (29323, 3884, 167) | 12 | (28976, 3833, −137) |
| 6:15 | (32292, 4443, 4244) | 11 | (32213, 4449, 4668) |

The search did not check whether the place was closed by relief. First stop frame picks up a spot; if all the evenings are in the shadow of the mountain, it is taken in the morning.

**How to judge.** In clips, not in stop frames. The judgment on each clip is written in words. One round of editing; the third round will not be a match.

**That the footage without the field hasn't changed.** Two ways:

- code: each new branch is under `BK_FOLIAGE` or bit 6; the general paths are only given to new fields at the end of the scene;
- by frame: set `rock-grass-tufts-2` (without field) on the assembly of branch against assembly `main`, types `road-3` and `ledge-near`. The difference is compared with the difference between the two runs of `main`: the test bench stop frames do not match bitwise due to the phase SSAO ([analysis](../2026-11-10-still-shots-repeat/README.md)).

**Tests.** Field parsing in `material_texture_test.cpp` next to `fringeRecords`: silences, boundaries, deflection of incorrect recording. The wind rule on the processor: the root stands, the length of the shoulder is maintained, the swing in calm and in a gust within the table, the same tick gives the same answer, equal tics give zero movement.

## 5. Risks

| Risk | I'll do it |
|---|---|
| The tilted leaves stretch to 5 % | c in accordance with paragraph 2 |
| On a wall where the wind blows into the forehead, the gust is not read by the running man | low-wave; if not enough, its direction |
| The still grass layer under the swinging leaves looks dead | judge `walk-ledge`; layering - a separate task |
| The leaf shades itself and does not glow | normal reversal in search of shadow (item 6); check-in |
| The spot of the lumen is closed by relief | four candidates and morning time |
| The color of the lumen goes to acid | one round on `tint` and `translucency` |
| The footprint of the leaf on the stone TAA | if visible, the sheet is marked in a reactivity mask that is already there |
| Metal not assembled | `glslangValidator`, without mesh shaders and VSM  Ryzen; the rest is a limitation in the document |
| debt ratchet on `engine-render.md` and `scripts/bench/README.md` | short lines with reference to a note |

## Conditions of stay

None of them are hurt:

| Conditions | What's in the project |
|---|---|
| New attribute or format of the top | no: weight from the top position |
| Composition of the G buffer | unchanged: Free 6 bit and metal channel for foliage pixels |
| The format of pieces of the world | no |
| Base print entrances |  `resources_textures.cpp`, `material.cpp`, shaders and `graphics/` are not included in `cmake/BaseFormat.cmake`  |
| Protocol, save | no |

What changes from the general, but does not enter into the conditions: four vectors at the end of the scene data and one free field of the basket.

## Questions to the moderator

1. ** 6 bit tips G buffer under foliage.** Free bits three (0, 6, 7); hair and eyes took 4 and 5 the same technique. If the bit is pathetic, there is an option without it: the lumen is not made in the deposited light at all, and the wind remains. The "bit without a number in the metal channel" option gives one lumen force for all materials.
2. **Gust strength: 16 % of leaf length.** Lower half of study range. More - more noticeable plane of the card and stretching of inclined leaves.
3. **`eve-backlit` in 20:15 instead of evening view 17:30**, and place - on the first stop frame of four candidates.
4. **`ledge-wind` team `cloth wind gust`.** The gust of the world comes once in 32 with and in 10 with the clip may not get.
