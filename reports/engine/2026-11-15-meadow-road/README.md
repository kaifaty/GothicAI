# Rut through the meadow: your material is road, one land with a roadside

The assembly is made: what came out, with numbers, frames and what did not agree - in the section ["Outcome"](#outcome). Below
it is a note-concept of the first move: research (life, other people's decisions, our engine code), design, evaluation
prices, acceptance of goals and questions to the host, which he answered before assembly.

Previous work [grassland](../2026-11-14-meadow-ground/README.md)The meadow was accepted, the road remained painted.
Her ["what's wrong,"paragraph 4](../2026-11-14-meadow-ground/README.md#whats-wrong): the curb is a flat gray-brown stripe
darker.

## Outcome

### Summary

**View accepted by user 2026-11-17** the sleeves and the sleeves "were | grey | sample | I" have ("become"). Accepted as an approximation: fork, trail `PATH_05`, end of the ribbon and the relief of the ruts at low sun remain as is (section "What is wrong"), the third round of editing will not be. Price with trace after merger with `main` - debt #1480.

- **The road is its material.** Five road textures of the pilot received the `track` field: crust and loose ground lie on the ground
  world (CC0, 2048 px, 4 and 3 m repeats), and tracks the middle and shoulders come from three 512 px cards in the sweep
  ribbon. Nearby is a sharp dry land with cracks and pebbles; the ruts wander, fade and tear at the edges.
- **Road and roadside is one land.** On the strip and in the notches of the meadow near the border lies a loose layer of road
  (`ground.border`). There is no line and painted grass in the meadow.
- **Color - palette of the painted road.** After editing the presenter: the shade of the road mask in OKLab within the limits
  −1,3…+4,0° from "was", chromium 0,91–1,02, brightness 0,94–1,06 on `track-along`, `far` and `game-verge-across`
  ([number](#the-color-next-to-was)). On the body of the road lie spots of tone around the world.
- **Meadow didn't move.** Tone 0,997–1,021 to "was," variegated 0,998–1,008; further 0,5 m from the meadow pixel road
  the same as "was" to 0,00–0,05 from 255 where the run phase coincided.
- **Price on its basis held, after the merger with `main` - no.** Against `main` on `cde546f6a` grass, ground
  meadows and road together cost no more than 1,40 ms on average on all five species in both (modes worst run 1,42).
  After merging with `main` from 2026-11-16 (`51fd97f49`) with trace - 1,82 and 1,88 ms on the aisle and standing on the track;
  traceless — 1,01–1,22. For one pair of runs, the increase gives a short shading of the light of the probes from the `main`
  (["Cost"](#cost-and-results)). It's a leading question.
- **It didn't fit:** the fork at the near branch was "lighter" by 13 % and without ruts;  `PATH_05` trail is darker by 28 % and
  straw-red; the sun is not a low-light light, but the sun is not a low-light; outside the meadow, in the shade, the road is poorer than the painted
  (["What's wrong"](#whats-wrong)).

Footage and tables removed before the merger with `main`: "was" – `main` on `cde546f6a` with a set of `meadow-ground-1`, "became" —
branch `e93aad4c1` with `meadow-road-1`. After the merger (`6262f4275`), the code is collected, the tests and the island pass, the price is
measure; never again. Before publication, the branch merged with `main` once again (`9e9b383f8`: marsh over the
fire, trees - meadows and roads do not touch:)shaders, both tests and the island passed again, price and view after the second
mergers not removed.

### In working content

With 2026-11-17, the road in play: set `working-29` (`compose working-29 working-28 meadow-road-part-1 --without meadow-ground-part-1`, [pipeline-book](../../../docs/remaster-pipeline.md)). The user has enabled it at a price above the fence with the fact that optimization follows (debt #1480). On Mac (Metal) `landscape-meadow-road.bench` with the set on draws the track material in the same way as on the set Ryzen; there are no errors in the game logs:

![The road from the game's camera, Metal](shots/metal-track-along.jpg)
![Rut near, Metal](shots/metal-track-low.jpg)

### What was built

- **Recording.**  `track` field near the road texture and optional `border` in `ground` near the meadow - as in the
  [section 4.5](#45-recording). Three `track`: `wander` (0–30 cm, wandering of the ribbon pattern),
  `fade` (0–1, how much depth and tone the track loses where it goes out) and `ragged` (0–2, the noise of the world on wear and tear). In the set
  — 14, 0,7 and 1,3. Numbers go to the shader with one bucket number (`Bucket::foliageReach`, `Grass::pack`), the bucket flag —
  `BK_TRACK = 0x100000`.
- **Engine.** Discussion — `common/graphics/grass/grasstrack.h`; nine-card — `resources_textures.cpp`;
  bucket — `drawbuckets.cpp`; material — `shader/grass/grass_track.glsl` (`grassTrack`, `grassOwnGround`),
  espoused `shader/materials/main.frag`; loose-layer grass-hole — `grass_layers.glsl`.
- **How the layer is drawn.** Near the pixel - crust or loose earth: decide the wear of the map tape, the noise of the world and height
  layers (blue channel of theirs ORM). With 12–15 m, the layers are mixed in wear, ORM is a constant.
- **What is added against the design so that the track is not a ruler:**
  - the picture of the tape wanders through the noise of the world (`wander`), at the edge of the tiles stands still;
  - the tracks are extinguished by the noise of 6 m and 2,2 m - one of the two can go out separately;
  - the crust remaining in the track takes only the 0,6 dark tone of the map `tint`;
  - with 12–15 m tape maps read the stop 34 cm: narrow dark track bottom from a distance becomes a wide soft band;
  - grain from a distance replaced by shading 0,86 (`GrassTrackFarShade`): normal and shading grains near removed from the
    light.
- **Colour.** The crust is tinted in the shade of the painted earth (30°, saturation 0,64). There are spots on the road
   2,6 m and 0,7 m are darker and redder (`GrassTrackStain = 0,78; 0,58; 0,58`). No spots at the edge of the ribbon, on
  kerb-side. Shoulders in `tint` map greener.
- **Set** `meadow-road-1` — copy of `meadow-ground-1`, two layers, five triples of tape cards, fields in six records.
  Gathers `scripts/content/landscape_meadow_road.py`; on a 141 MB. Existing sources and collections are not
  touched, nothing moved to the working contents.
- **Test setup.** `scripts/bench/landscape-meadow-road.bench` — types of road, paint coating and the same types with bit
  `grass parts 16384` (roadway `verge`). `perf-meadow.bench` and then the fifth line, standing on a track, and
   `view-1-noroad`, `view-3-noroad`, `view-5-noroad` measurements under the same bit. Tables count `road_look.py` near
  note-note: `tone`, `colour`, `bands`, `guards`, `away`, `same`.
- **How it's off** — like [section 4.5](#45-recording): `JIVAT_GRASS=0`recording `track`without bindless.

### Samples and two edits

**Pre-screening sample** — four-set `track-along`, `far`, `game-verge-across`, `track-low`:
[`probe-track-along.jpg`](shots/probe-track-along.jpg), [`probe-far.jpg`](shots/probe-far.jpg),
[`probe-game-verge-across.jpg`](shots/probe-game-verge-across.jpg), [`probe-track-low.jpg`](shots/probe-track-low.jpg),
[`probe-track-along-crop.jpg`](shots/probe-track-along-crop.jpg) ("was | A | B | C | D").

| Testing | What's in it | What do you see |
|---|---|---|
| A | first assembly: straight tracks along `v`, dark line in wide soft bed | two-line |
| B | wide soft gauge: half-width of the bottom of 4,5 cm, depth 4,5 cm; `wander` 16, `fade` 0,7, `ragged` 1,3 | the lines are gone, the tracks are blurred into a spot |
| C | narrow deep gauge: 3 cm and 6 cm; `wander` 10, `fade` 0,45, `ragged` 1,0 | track is readable, but smooth throughout the length |
| D, chosen | narrow deep gauge C sample with wandering and fading of the sample B (14; 0,7; 1,3); squirting in a rut holds part of its tone | rut reads, goes out and breaks |

The price of the road is taken at the same time, before the shooting: with a tracing average of 1,38 / 1,47 / 1,41 / 1,32 / 1,31 ms on five ms
species, one run of the species 2 — 1,56.

**First edit - the rulers issued.** The first shot showed a ruler with 15 m: the track for most of the length stood in the
full tone, body was spotless.  E (extinction over full length `wander` 14, `fade` 0,8, `ragged` 1,6) filmed
the tracks and the near-sight and brightened the road to 7–18 % - rejected. Instead of maps, tapes from a distance are read in a stop
34 cm. Stripes: [`correction-track-along.jpg`](shots/correction-track-along.jpg),
[`correction-far.jpg`](shots/correction-far.jpg) ("was a | shooting 1 | sample E | shooting 2 (gray)").

**Second edit: color** (the remarks of the presenter: the road became pale cold gray-beige, from a distance - light gray
ribbon). Reason in parts:

| Part part | My fault? | Findings |
|---|---|---|
| The scans' own color | no | the scans are gray, but the collector tones them; the tone was chosen incorrectly – see the next line |
| Crust tone and map `tint` | **yeah, the main reason** | the crust was tinted with a shade of the painted *mid-point* (32°, the brightness of 0,100, raised so that the straw trail was its shade) - the lightest and yellowest tenth of the drawing, not the ground from shoulder to shoulder (30°; 0,64; 0,140). The red `tint` carried only in the narrow bottoms of the ruts, and it was further cut by the fading and the share of 0,6 on the crust. There were no spots on the body and no green shoulders |
| Shading from afar 0,9 | no | this is a scalar: brightness changes, shade does not |
| Illumination 7–18 % | no | it was on the rejected E sample, and it didn't get into the shooting |
| The tone noise in the shader | second-rate | the noise changed only the brightness: the body was one shade |

In OKLab, the grey shot lost only red: `a` dropped to 0,68–0,75 from "was", `b` remained; stained
7–9° yellow, chrome — 0,83–0,92. Edit: crust in the shade of the painted earth, gray body multiplier 0,86, spots
around the world, shoulders greener, shading from afar 0,86. Three tests, one reshoot. One of the samples gave wine strips along the
roads (spot multiplied by the dark tone of the track) - therefore, there are no spots in the unextinguished track. Stripes:
[`colour-track-along.jpg`](shots/colour-track-along.jpg), [`colour-far.jpg`](shots/colour-far.jpg),
[`colour-game-verge-across.jpg`](shots/colour-game-verge-across.jpg) ("was | grey | sample: spots in ruts |
became»).

### The color next "to was"

Average color of the pixels of the road on one mask (paint of the coating), OKLab; `a` and `b` in the thousands.

| The ("view" was → gray → "became") | Red `a` | Yellow `b` | The shade | Chroma | Scattering of lightness |
|---|---|---|---|---|---|
| `track-along` | 18,4 → 13,0 → 15,8 | 31,3 → 30,9 → 31,6 | 59,5° → 67,2° → 63,5° | 38,3 → 34,2 → 36,2 | 0,095 → 0,086 → 0,095 |
| `game-verge-across` | 19,3 → 13,2 → 21,5 | 35,2 → 36,4 → 37,1 | 61,2° → 70,1° → 59,9° | 43,5 → 40,0 → 44,5 | 0,109 → 0,097 → 0,103 |
| `track-low` | 16,6 → 11,8 → 17,6 | 34,6 → 32,8 → 33,6 | 64,3° → 70,1° → 62,4° | 40,1 → 35,4 → 38,6 | 0,098 → 0,095 → 0,100 |
| `meadow-2` | 15,1 → 13,0 → 16,4 | 33,7 → 30,3 → 30,9 | 65,9° → 66,8° → 62,0° | 39,0 → 33,7 → 35,9 | 0,092 → 0,097 → 0,107 |
| `far` | 15,1 → 11,3 → 14,3 | 18,9 → 18,2 → 18,5 | 51,4° → 58,1° → 52,3° | 29,2 → 24,3 → 26,7 | 0,088 → 0,065 → 0,073 |

"It was" subject "to" three different types of edits:

| Type | The shade | Chroma | Red `a` | Brightness |
|---|---|---|---|---|
| `track-along` | +4,0° (yellowish) | 0,945 | 0,86 | 0,941 |
| `far` | +0,9° | 0,914 | 0,95 | 1,047 |
| `game-verge-across` | −1,3° | 1,023 | 1,11 | 1,057 |

Conclusion: far and far, the shade and saturation returned. Along the track from the game camera, the road remained on 4°
yellower and 5 % paler "was" - within ±5° and 0,85–1,15 of the design, but less red than the painted one.
Lightness scatter on `far` — 0,073 vs. 0,088: the road was straighter than the one painted.

### Tone and motley road

| Type | The road in the frame, % | The brightness "was" | "became" | Attitude | Besides, I'm running with `grass parts 16384` | The shade (HSV) | Saturation, attitude |
|---|---|---|---|---|---|---|---|
| `track-along` | 8,6 | 0,0651 | 0,0613 | 0,941 | 0,940 | 28,1° → 30,1° | 1,04 |
| `game-verge-across` | 2,3 | 0,1352 | 0,1429 | 1,057 | 1,055 | 29,0° → 27,9° | 1,04 |
| `track-low` | 46,4 | 0,0598 | 0,0565 | 0,944 | 0,943 | 30,6° → 29,3° | 1,03 |
| `meadow-2` | 15,7 | 0,0640 | 0,0618 | 0,965 | 0,958 | 31,2° → 29,7° | 1,00 |
| `far` | 2,1 | 0,0730 | 0,0764 | 1,047 | 1,048 | 24,5° → 24,2° | 0,94 |

Target B brightness (0,90–1,10 on `far`, `meadow-2` and along the track) is achieved: 1,047, 0,965 and 0,941.

| Type | Fragile to crust, "was" | "became" | The diversity of the large (64 px)"blocks," became "to was" | Pixels: brightness | Pixels: hue |
|---|---|---|---|---|---|
| `track-along` | 0,82 | 0,34 | 0,89 | 0,88 | 0,39 |
| `game-verge-across` | 0,83 | 0,53 | 0,96 | 0,87 | 0,84 |
| `track-low` | 0,69 | 0,32 | 0,68 | 1,84 | 0,81 |
| `meadow-2` | 0,92 | 0,32 | 0,88 | 1,18 | 0,60 |
| `far` | 0,86 | 0,50 | 1,10 | 0,51 | 0,64 |

- **The ruts are darker than the design.** Fluid earth to crust - 0,32–0,53 at 0,5–0,7 target: near the track contrasts more than
  wanted.
- **Not everywhere, not "lower than it was.".** Big one — 0,68–1,10; pixel tint – 0,39–0,84: the painted
  roads small raspberry ripples, the new shade changes spots in meters. In brightness near the new road is petrey
  (`track-low` 1,84), flatter (`far` 0,51). It's a fence, not a judge; judgement on personnel - below.

**Stripes at the edge** (land of the roadside, road 0–50 cm from the edge, road 50–150 cm; meanness):

| Type | | Strip to the edge | Edge to depth |
|---|---|---|---|
| `track-along` | "was" | 0,84 | 1,39 |
| `track-along` | "became" | 0,70 | 1,82 |
| `game-verge-across` | "was" | 1,04 | 1,26 |
| `game-verge-across` | "became" | 0,94 | 1,20 |
| `track-low` | "was" | 1,10 | 1,02 |
| `track-low` | "became" | 0,81 | 1,14 |

The number of designs "neighboring bands diverge by no more than 10 %" is not executed on `track-along` and `track-low`:
the strip "deeper" falls on a dark track, and the edge - on the light shoulder. There is no line on the frames and clip: the border is on
turf-tongues.

### Meadow: fences

| Type | Meadow mask, % frame | The "tone" became "to was" | The second round, the second round, "was" | "became" |
|---|---|---|---|---|
| `meadow-1` | 27,6 | 1,012 | 1,001 | 1,003 |
| `meadow-2` | 31,8 | 0,999 | — | — |
| `meadow-3` | 40,9 | 1,001 | 0,999 | 1,001 |
| `meadow-4` | 18,1 | 1,021 | — | — |
| `far` | 20,6 | 0,997 | 0,998 | 0,998 |
| `game-verge-along` | — | — | 1,001 | 1,002 |
| `walk-mid` | — | — | 1,000 | 1,008 |

**Meadow off the rut** — the difference between the rings from the road, from 255:

| Type | 0–0,5 m |  0,5 m |  1 m |  1,5 m |  2 m |  4 m | Two runs "was" |
|---|---|---|---|---|---|---|---|
| `meadow-3` | 1,06 | 0,04 | 0,00 | 0,00 | 0,00 | 0,00 | 0,98–1,24 |
| `meadow-1` | 0,89 | 0,05 | 0,02 | 0,01 | 0,00 | 0,00 | 1,01–1,22 |
| `walk-mid` | 2,31 | 1,07 | 1,11 | 1,00 | 0,66 | 0,41 | 0,55–1,69 |
| `game-verge-along` | 1,59 | 1,42 | 1,36 | 1,57 | 1,45 | 1,38 | 0,51–0,66 |
| `far` | 0,62 | 1,34 | 1,34 | 1,47 | 1,43 | 1,23 | 0,08–0,25 |

- On `meadow-3` and `meadow-1` only the ring to 0,5 m changes - the meadow's notches with a loose layer of road (they reach the
  to 55 cm from rib). In the ring 0,5–1 m meadow coincides with the "was" to 0,04–0,05, then 1 m - to 0,00–0,02. Separate
  no ring at 0,8 m in measurement.
- On `game-verge-along` and `far`, the difference in 1,2–1,6 is the same near and far from the road, and the brightness is the same
  (0,998–0,999). This is not the road, but the test bench phase: a pair of runs either coincide (0,007–0,015 from 255) or diverge
  on 0,9–1,0 with the same pattern (99 percentile near 8, more in grass rows). So separate and two
  run-through `main` amongst themselves (`meadow-1`: 0,99).
- Top frame without the eye addictive - 0,999–1,000 on all five types.

**Sets without new fields** —  `meadow-ground-1` vs. `main` with the same, from 255:

| Type | Two runs `main` | Branch with `meadow-ground-1` to `main` | Branch with `meadow-road-1` to `main` |
|---|---|---|---|
| `meadow-1` | 0,99 | 0,01 | 3,37 |
| `meadow-2` | 0,85 | 0,01 | 6,49 |
| `meadow-3` | 1,16 | 0,01 | 5,16 |
| `meadow-4` | 0,69 | 0,01 | 5,79 |
| `far` | 0,01 | 0,91 | 1,42 |
| `game-verge-across` | 1,41 | 0,91 | 2,04 |
| `game-verge-along` | 1,27 | 0,70 | 1,94 |
| `bare-low` | 1,74 | 0,84 | 3,63 |
| `game-turn` | 11,48 | 11,52 | 11,90 |
| `night-2` | 0,45 | 2,62 | 1,69 |

 0,007–0,01 from 255 on four species where the phase coincided; the rest of the noise is the noise of two runs. `night-2` — 2,62
at noise of two runs `main` 0,45: pairs of all six night runs diverge on 1,6–3,1, except for two pairs
one side (0,45 and 0,36), the average frame level is 11,85–11,87 from 255 for three runs without a road. Reason
I didn't understand the night phase. The `JIVAT_GRASS=0` vs. `main` branch with him on ten types of road — 0,29–0,75.

### Footage

Ryzen, 2560×1440, noon, threes " | turned off was | became"; couples: "It was | became". First, the game camera.

| Frame | What is seen against "was" |
|---|---|
| [`track-along`](shots/track-along.jpg) | Warm brown earth track with dark red-brown ruts: they break around the edges and go out. Further down the road, the spots are redder. Near ground is sharp. Calmly drawn: raspberry ripples are less. No lineages. **Better.** |
| [`game-verge-across`](shots/game-verge-across.jpg) | The warm brown stripe, hue and saturation as "was". There's no line by the curb. **Better.** |
| [`game-verge-along`](shots/game-verge-along.jpg) | A two-track brown road; no stripe, no line, no grass drawn. **Better.** |
| [`far`](shots/far.jpg) | A brown road with soft dark ruts, the gray ribbon is no longer. Slightly lighter (1,05) and evener painted, dark and light areas alternate; slender lines of drawing. **No worse.** |
| [`meadow-1`](shots/meadow-1.jpg), [`meadow-3`](shots/meadow-3.jpg) | Same meadow. The road - dark brown tracks and gray-brown rocky body. **Better.** |
| [`meadow-2`](shots/meadow-2.jpg), [`meadow-4`](shots/meadow-4.jpg) | Same meadow. Near ruts are darker and smoother in tone than the painted light middle with purple ruts. Green shoulders are weak. **No worse, poorer in tone in some places.** |
| [`bare-low`](shots/bare-low.jpg) | A two-tracked road behind a bald meadow; stripe and no painted grass. **Better.** |
| [`track-low`](shots/track-low.jpg) | Cracked dry ground, pebbles, dark torn bottom of rut. **Notably richer than the painted.** |
| [`track-cross`](shots/track-cross.jpg) | Left branch - with red-brown spots. The right, the hero, - a light beige bed without ruts, 13 % lighter "was"; rutting off. Reads like a trampled yard. **Paler "was".** |
| [`track-cross-2`](shots/track-cross-2.jpg) | From above, the tracks go through the fork in dark red stripes. **No worse.** |
| [`track-end`](shots/track-end.jpg) | The cracked earth to the door of the barn, one track instead of two; no painted moss. **No worse, the rut alone.** |
| [`track-path05`](shots/track-path05.jpg) | The trail is the same brown-gray ground, not thatched: the brightness of 0,72 from "was", hue 90° → 81°. **Different tone than the one painted.** |
| [`track-rock`](shots/track-rock.jpg), [`track-sweet`](shots/track-sweet.jpg) | Outside the meadow, in the shade: the road is dark and smooth, two soft ruts. Square and poorer than painted stones. The edge of the ribbon remains drawn. **Poorer.** |
| [`track-along-eve`](shots/track-along-eve.jpg), [`track-down-eve`](shots/track-down-eve.jpg), [`track-low-eve`](shots/track-low-eve.jpg) | 19:30. Ruts are dark beds with a torn edge and light according to normals on the edge. There's no shadow at the bottom, no depth. **The sun is not a light light, and the sun is not a light** — as it was said in the plan; this is a separate task (parallax, contact shadows). |
| [`night-2`](shots/night-2.jpg) | The road is darker and squarer than painted; same meadow (medium level +1,7 %). **No worse.** |

### Clips

`~/.local/share/gothic-ai/remaster/landscape-meadow-road/`, " | became" side by side, 3840×1080, 30 frames/s.

| clip | Size | What do you see | The shimmering, " was → "became" |
|---|---|---|---|
| `meadow-walk.mp4` | 19,4 MIB, 12,0 s | track passage: no repetition along the line is visible, no seam at 12–15 m, no ruts pop out | 13,27 → 12,87; bottom-frame 26,07 → 24,06 |
| `meadow-verge.mp4` | 17,2 MIB, 10,5 s | along the side of the road: no line in motion; under the camera is a sharp grain of earth, smoothly, without ripples | 18,53 → 19,43; bottom-frame 28,64 → 33,45 |
| `meadow-turn.mp4` | 19,0 MIB, 12,3 s | turn: the picture of the tape turns with the grid, the layers around the world stand | 24,68 → 24,08 |

The average difference between the next two frames 255. On `meadow-verge`, the bottom frame grew by 17 %: this is a movement
sharp texture under the camera, not ripples.

<a id="cost-and-results"></a>

### Cost

`BENCH_HOST=ryzen PERF_WINDOW=2560x1440 scripts/perf.sh meadow`, time median of the graphics card, MS. The difference is the branch with
`meadow-road-1` minus `main` with `meadow-ground-1` and `JIVAT_GRASS=0`, runs interspersed. Types: 1 - the most
 2 — `stone`, 3 — `far`, 4 - aisle, 5 - standing on a (track new). Fence - 1,5 ms on average.

**Before the merger** (`main`  `cde546f6a`, the final code of the branch) - the fence is held:

| | Type 1 | Type 2 | Type 3, `far` | Type 4 | Type 5 |
|---|---|---|---|---|---|
| With trace, the average of two | 1,365 | 1,397 | 1,337 | 1,271 | 1,257 |
| run-off | 1,345; 1,384 | 1,421; 1,372 | 1,344; 1,330 | 1,247; 1,294 | 1,239; 1,275 |
| `JIVAT_RT=0`, midpoint | 1,358 | 1,364 | 1,243 | 1,202 | 1,150 |
| run-off | 1,327; 1,389 | 1,329; 1,399 | 1,286; 1,200 | 1,299; 1,104 | 1,195; 1,104 |

**After the merger** (`main`  `51fd97f49`: sun beam of grass, short shading of light probes, beam of lamps) - with
the tracing of the fence is exceeded on the types 4 and 5:

| | Type 1 | Type 2 | Type 3, `far` | Type 4 | Type 5 |
|---|---|---|---|---|---|
| With trace, the average of four | 1,320 | **1,518** | 1,387 | **1,822** | **1,877** |
| run-off | 1,318; 1,344; 1,129; 1,490 | 1,440; 1,519; 1,587; 1,524 | 1,475; 1,257; 1,383; 1,430 | 1,815; 1,637; 1,675; 2,160 | 1,933; 1,766; 1,663; 2,145 |
| `main` with grass and land, without a (road two runs) | 1,320 | 1,498 | 1,338 | 1,485 | 1,256 |
| run-off | 1,064; 1,577 | 1,379; 1,617 | 1,292; 1,383 | 1,246; 1,723 | 1,096; 1,416 |
| branch without sun beam of grass (`JIVAT_GRASS_CONTACT=0`, two runs) | 1,198 | 1,308 | 1,357 | 1,704 | 1,581 |
| both sides without shading probes (`JIVAT_GI_CONTACT_AO=0`, one pair) | 1,349 | 1,597 | 1,453 | 1,488 | 1,440 |
| `JIVAT_RT=0`, pair | 1,204 | 1,132 | 1,013 | 1,162 | 1,220 |

**Amendment 2026-11-17.** Measurement along the passages ([grass-mark](../2026-11-17-grass-cost/README.md)) the argument about short shading of the probes did not confirm: its switch extinguishes the passages of `SSAO` entirely, and the main price of the meadow is grass in the air `GBuffer`.

What follows and what does not follow:

- **Without tracing, the fence is maintained even after the merger** (1,01–1,22). The sun beam of grass is working there too,
  so the biggest increase isn't his.
- **With `main` trace itself, without a road, stands on the doorstep:** 1,498  2 and 1,485 in the form of 4, the worst runs
  1,62 and 1,72.
- **The road adds to that** about 0,07 ms on `far` and 0,2–0,6 on the form of 5 (following table).
- **One pair without short shading of probes**  4 and 5 return to 1,49 and 1,44, and the price of the road is higher
   5 - the former form of 0,23. This is an argument, not a proof: the pair is one and the 2 is in it — 1,60.
- **Post-merger test bench is noisier:** the difference between runs - up to 0,5 ms on the types 4 and 5 vs 0,1–0,2 before
  merger. The second pair without tracing is not removed: the Ryzen queue was taken by someone else’s background application.
- The frame breakup along the aisles of the test bench does not give, therefore, an exact answer, which passage has risen in price on the pixels of grass and
  I don't have any.

**The road** — view minus the same view as `grass parts 16384` in the same run:

| | Type 1 | Type 3, `far` | Type 5 |
|---|---|---|---|
| Before the merger, with traces | −0,062; −0,006 | +0,113; +0,093 | +0,223; +0,212 |
| Before the merger, `JIVAT_RT=0` | +0,034; +0,002 | +0,049; +0,068 | +0,212; +0,189 |
| After the merger, with traces | +0,019; +0,025; +0,018; −0,040 | +0,066; +0,073; +0,068; +0,069 | +0,373; +0,458; +0,220; +0,679 |
| After the merger, no probe shading | +0,036 | +0,064 | +0,226 |
| After the merger, `JIVAT_RT=0` | +0,019 | +0,033 | +0,163 |

The same difference on `main`, where the bit does nothing, after the merger, goes from −0,13 to +0,26 in the form of 5 - it's noise
measurement.

**Snapshots.** The largest frame on the aisle (4) — 40–42 ms in most runs of both `main` and branch (after merging:
`main` 41,8; 41,0; 40,8; branch 40,4; 41,0 and two runs of 15,5 and 12,0). He's out of the way; 99-I percentile of the frame
— 8–10 pr both sides. The road's a jerk doesn't add.

**Texture memory:** +24,7 MiB (two layers `road_crust` 4 m and `road_loose` 3 m  `2048 px` with all mips – **21,33 MiB** / 22,37 MB; five card trips of the tape `512 px` — 3,33 MiB). For comparison, two layers of the road: `1024 px` — **5,33 MiB** (5,59 MB) `2048 px` — **21,33 MiB** (22,37 MB) `4096 px` — **85,33 MiB** (89,48 MB).

**Layer size check 1024 / 2048 / 4096 px (2026-11-30, [#1410](https://github.com/kaifaty/GothicAI/issues/1410) closed closed).**
The land is the same as the land of the meadow (Ryzen, RTX 3080, 2560×1440, `cloth wind calm`, assembly `main` `19211d913`), crops 1:1 (`720×540` px):

| Species (Crop 1:1) | 1024 ↔ 2048 (pp. / >10) | 2048 ↔ 4096 (pp. / >10) | Sharpness (Laplacian RMS): 1k / 2k / 4k | Conclusion |
|---|---|---|---|---|
| `track-low` (70 cm over-rout) | 10,20 / 36,7 % | 8,14 / 25,8 % | 13,70 / 23,11 / 32,92 | `1024` washing and gives a rough border of the transition of crust and loose earth; `2048` clearly holds the crust and stones; `4096`  70 cm adds small cracks |
| `track-along` (play-camera) | 4,41 / 8,3 % | 3,70 / 4,7 % | 40,52 / 41,15 / 39,69 | `1024` softer on the boots; `2048`  `4096` from the game camera is indistinguishable |

Choice **`2048 px` play-confirmed**: `1024 px` spoils the close-up of the track and seam of the layer mixing? `4096 px` it is only visible on an ultra-low camera `track-low` (70 cm) and does not give a win on the game camera `track-along` price **+64 MiB** beyond `2048 px`.

![ 1:1 track-low: 1024, 2048 and QQ 4096 px](shots/sizes-track-low.jpg)
![ 1:1 track-along: 1024, 2048 and QQ 4096 px](shots/sizes-track-along.jpg)

### What's wrong

1. **Price protection after merger with `main`** — 1,82 and 1,88 ms with traceability on the types 4 and 5. See above; needle
   decision leading. Duty [#1480](https://github.com/kaifaty/GothicAI/issues/1480).
2. **Fork.** The near branch `PATH_06_TCROSS` on `track-cross` - light bed without ruts, 1,13 from "was" on the
   brightness (color and chromium are the same: 62,5° → 62,4°, 46,3 → 46,9). The ruts break at the junction.
3. **Pathway `PATH_05`.** Brightness 0,72 from "was", shade 90,3° → 80,7°, chromium 50,9 → 43,0: the trail became the ground
   ruts, not straw. Cork had to be led away from the straw tone to the ground for the color of the track; trail-tongue
   now one `tint` card is holding and it is missing.
4. **The End `PATH_06_END`** — one-track.
   According to the master rule (2–4 points), such pieces are left with one `verge`, if they do not converge with one edit
   map. I didn't switch them: the only reshoot went to color. The answer is to leave it as it is or return it
   these three textures paint.
5. **The ruts at low sun are not read by relief:** no shadow at the bottom. Parallax and Contact Shadows – Separate
   task as agreed.
6. **Outside the meadow, in the shadows** (`track-rock`, `track-sweet`) road is squarer and poorer than painted.
7. **Ruts nearer than the design** (loose to the crust of 0,32–0,53 at the target of 0,5–0,7), ** along the track the road on 4° is yellower
    5 % paler than ** "was,"green shoulders are weaker.
8. **Tables and tables taken before the merger with `main`.** Sun beam of grass and short shading of probes from `main`
   they change "was"and "became."; pair not removed after merger.
9. **Night phase of the test bench** (`night-2`, 1,6–3,1  255 between runs) not disassembled.

### Checks

- `gothic-material-texture-test` — 821 653 (821 629)after second merger: `track` (parsing three parts, all cards, `tile_m`, `wander`,
  `fade`, `ragged`, their failures), `ground.border`, bans on combinations, bucket packaging. `gothic-grass-test` —
  21 324 509. Both are on code after each of the two mergers, with the first run, build and run on Ryzen
  (`MAC_BUILD=0`).
- `glslangValidator` — six variants of `materials/main.frag` (ordinary, `SIMPLE_MAT`, `ATEST`; with `BINDLESS` and
  )without, no errors.
- `scripts/island.sh` —  0 code after each of two mergers: 900 frames, 1481 path, no prohibited. Launched because the branch edits the layer files
  `platform` (`drawbuckets`, `material`, `resources_textures`, `grasstrack.h`).
- `scripts/check.py run` selected `scripts/tests/test_perf_report.py` ( `perf_report.py`: fifth type and
   `view-N-<метка>`) — 32 test passed, one of them new, to parse the name of the segment.
- `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/commit_identity.py check` — purely.
- Shooting: A sample–D; first-shot; sample E; second-shot; three-colour; the final image of the road and
  test bench of a meadow on both sides, runs of an unaddicted eye, a branch on an old set. `perf.sh meadow`: up to
  shooting, four pairs on the final code before the merger, after the merger - four pairs with trace, two runs each
  `main` with grass and branches without a sunbeam, a pair without shading probes and a pair without tracing.
- Stand: SSH idle connection to Ryzen breaks through 60 s; they were calling through the wrapper with
  `ServerAliveInterval`. One run price and one pair did not wait for the queue and were repeated or missed.

### Limitations

- ** bindless only and grass only:** without bindless and with `JIVAT_GRASS=0` road drawn. On Metal in
  game untested ([#1479](https://github.com/kaifaty/GothicAI/issues/1479)).
- **The edge of the ribbon outside the meadow remains painted** — where the neighbor is not named in `verge.of`. Accepted by the presenter
  draft; species — `track-rock`, `track-sweet`. No filter in place: the record is valid wherever the texture is.
- **A rut without depth:** no parallax, no contact shadows; relief - normal and shading.
- **No:** puddles, footprints, decals, grass in the middle, stones with objects.
- **`track` non-combinable**  `projection`, `foliage`, `grass`, `window`, and `antitile`; `ground.border` demand
  `ground`.
- **Numbers of material recorded twice:**  `grass_track.glsl` constants repeated in the assembler by hand
  ([#1478](https://github.com/kaifaty/GothicAI/issues/1478)). The size of the `2048 px` layers is checked by three frames
  1024/2048/4096 px 2026-11-30 ([#1410](https://github.com/kaifaty/GothicAI/issues/1410) closed; for a super-close-up plan with 70 cm stock in 4k scans is, at a price of +64 MiB).
- ** `meadow-road-1` set - draft**  `~/.local/share/gothic-ai/content-staging/` on Mac, in working
  contents are not. The original frames of the shooting, which read the tables, in `runs/` next to the clips.

Below is a note-concept of the first move, as it was accepted. Where the assembly left it, it is said in this section.

## What we treat

Road through the meadow - texture 512 px on a ribbon about 3,9 m wide: 134 pixel per meter, flat, tracks drawn.
Nearby lies the meadow land: 512 pixels per meter, with relief. Between them is a strip of land of the meadow, which
it's the end of the paint. Objectives of the task:

- **And.** The track is real: a dry light crust with cracks and pebbles, two tracks, a trampled middle, loose
  edgeland; the sky is visible at noon and in low sun; color: The Family of Today's Road.
- **B.** Road and roadside are one land: no stripes, no lines; turf thins into the ground.
- **V.** From a distance, the same road: the brightness of 0,90–1,10 from today's, the same family of colors, without any visible repetition along the way.
- **G.** Not poorer than before.
- **D.** The meadow is not changing, its four fences are kept.

## Mainstream

1. **What goes behind the tape and what lies around the world.** A road triangle has something a meadow doesn't: a sweep
   tapes, `u` across, `v` along. Everything that has a direction - ruts, middle, shoulders, edge - is taken from the
   scatter-card. Everything that has no direction is crust, cracks, pebbles, loose earth —
   it lies along the world's x and z, like layers of meadow. Therefore, at the turn and at the fork, there is nothing to argue: the layers of the world do not know
   about the direction, and the map of the tape rotates with the grid.
2. **Two layers around the world of two scans that are already on the disk:** crust (`dry_ground_rocks`) and loose earth
   (`dry_mud_field_001`). Where is which, says the map of the tape, and the boundary between them is moved by the heights of the layers and the noise on the
   the world as of the turf and the land of the meadow.
3. **One land with a roadside is a loose layer of road.** In the land of the land of the meadow gives way to it; language
   the turf is already on it. From the meadow side, in the notches up to half a meter from the border, the land becomes this too
   layer: it lies around the world, so through the edge of the grid passes the pixel into the pixel. The land of the bald meadow remains
   his.
4. **Outside the meadow, the edge of the ribbon remains painted.** The texture is everywhere where the texture is. Where the neighbor is the land
   without its record (rock, forest crossing, field), the new land to the edge would give a straight line - the same
   the mistake that the meadow land cured. Therefore, at the edge of the tape, the material goes into its drawn edge, and the stripe
   the meadow closes this edge.
5. **The price of the road is small where the roads in the frame are few.** On `far`, this is 3–5 % of the frame – +0,01…0,03 ms rating with stock
   without 0,16 ms tracing average and 0,06 worst run. The worst view for the road is standing on a rut along it; it's not in the price measurement today,
   suggest add.
6. **There's everything on the disk.** What is not and what could be added — [section 8](#8-whats-not-on-the-disc).

## 1. Real-world appearance

Numbers – from memory, you can not verify in the network (network in the task is closed). The numbers of the roadside were already in
[grassland](../2026-11-14-meadow-ground/README.md#1-real-world-appearance), here, the rut itself.

| What | Reference |
|---|---|
| Cart track, mid-to-mid-wheels | 1,3–1,5 m |
| One-gauge width | rim 5–8 cm, but the wheel walks: worn-out track 20–40 cm |
| Depth on dry, dense earth | 3–10 cm; in soft places up to 15–20 cm |
| Cross-section of the track | flat bottom, walls 30–60°, on the outer edge of the roller of the extruded earth 2–4 cm |
| Mid-point | 60–90 cm, above the bottom of the tracks at 3–10 cm; in the middle of the trail of the draft animal 30–40 cm, slightly lower and smoother |
| Shoulders |  30–60 see: loose earth, rolled stones, rare low grass |
| The whole lane | 2,2–3 m |
| At the bottom of the rut | fine dust and crumb layer 0,5–2 cm, indented fine gravel 0,5–2 cm, longitudinal grooves; where the puddle has dried up, - polygons 5–15 cm with cracks 2–8 mm |
| Cork on the middle and shoulders | polygons 3–10 cm, cracks 1–5 mm; stones 1–4 cm - 20–60 per m²; stone-stone 5–10 sm 1–3 on m² edges more often |
| Grass by the edge |  5–20 cm bumps come on 20–50 cm, the edge is worried with a step of 0,5–3 m, to the track the grass is lower and less frequent and hangs over the edge on 5–15 cm |
| Colour | dry soil 0,10–0,25 linear brightness; the bottom of the track is different from the crust on 20–40 % |

Two clauses that are important to the design:

- **In life, dry dust in a rut is often lighter crusts.** The game is the opposite: ruts are dark, red-brown, middle
  bright. We take the game family, that's how goal A is set.
- **The relief at low sun in life is read by shadows.** The wall of 5 cm in the sun in 10° over the horizon casts a shadow
  28 see, that is, the rut is entirely in the shadow. The map of normals does not cast a shadow: we have a illuminated wall will be light,
  the dark side is dark, and the bottom is left in the light. That's the limit of the task, see. ["What's left"](#whats-left).

** 30 meters.** Pixel of the frame 2560×1440 at the angle of vision near 60° vertically - 0,7 mrad.  3 stone cm at 30 m —
1 MRAD, and along the look from the height of the eyes the earth is also compressed once in 18: stones and cracks disappear. What remains is that
larger than 20–30 cm: two dark track bands (by 10–18 pixels width), the light middle between them, converging
lines, tone spots on 2–6 m and uneven edge of grass. So the far view is held by the map tape and tone, not the layers.

## 2. How others do it and where are the traps

All in memory. We couldn’t check anything: neither the names of the instruments, nor what exactly is worth in which games.
Part about mixing in height and long-distance repetition is already in
[landscape-studio](../2026-11-12-world-detail/research/terrain_materials.md).

| Reception | How it works | Pitfalls |
|---|---|---|
| Spline tape (landscape splines in Unreal, road tools CryEngine, road plug-ins Unity) | grid band along the curve, `u` across, `v` along the length; texture is repeated `v`; smeared with a clear face or a mask `u` | on the inside of the corner, `v` is compressed; repeating; without quenching the edge - straight line; fork requires its own detail |
| Layer of landscape painted along the spline | the road is one of the layers of the earth in the position of the world, the weight falls from the axis | there is no direction in the layer: the tracks will not go behind the road, they are placed separately |
| Decals and nets decals of ruts | albedo and normal on top of the ground, mixed in G buffer | system, order, price; light of the decal and the earth; we don't have a system like this for the land |
| Mixing layers by height | weight plus layer height, the one above is taken, in a narrow band - a mixture | the height of the layers should be comparable (ranking or rationing); narrow strip in the distance flickering - there they go to the usual mixture |
| Direction | tangential splice at the tops, flow map or sweep tape | there's no direction in the world; everything that is stretched along must live in the space of the tape |
| Repeat along the ribbon | second-layer; world-wide ±15 %; world, not tape; noise-mask; stones and stones; cell turn, hexagonal stacking | hexagonal stacking costs three samples and eats contrast; the layer that can be seen from afar should not have large signs |
| The road-land transition | weight loss at the edge with noise and height; grass density from distance to road | noiseless threshold - second straight line; sculpted grass next to the real |
| Distant view | away - a large repetition or baked "macro" texture; cache virtual texture for price | we don't have cache; the turf has already been re-made by the second |

What we take from this: the ribbon (it is already in the grid of the world) the world is full of stains, and the earth (is full of stains),
noise of tone around the world, details around the world instead of tape. What we do not take: decals (no system, not in this task), splices and
editing the grid (do not touch the formats)of pieces, hexagonal styling (price).

## 3. What the engine can do now

Census of roads – [`road_census.py`](road_census.py) script next to note: reads chunks of the world and five textures from
I don't write anything. Numbers of code - by file branches on `cde546f6a`.

### Five textures are two different roads

| Texture | What's drawn | Island: triangles, m² | Pilot: triangles, m² |
|---|---|---|---|
| `NW_NATURE_PATH_06` | two dark red-brown tracks along `v`, between them and on the sides of a light cracked crust, at the edges of the grass | 1633, 9453 | 401, 3018 |
| `NW_NATURE_PATH_06_TCROSS` | the same, from the ruts branch to the side `u`=1 | 65, 354 | 22, 175 |
| `NW_NATURE_PATH_06_END` | rutting `v`=1 grass-fed | 34, 183 | 12, 30 |
| `NW_NATURE_PATH_05` | **not a track, but a path:** without ruts, straw, with gray stones, green edges wider | 299, 2362 | 67, 421 |
| `NW_NATURE_PATH_05_TO_06` | transition: top trail, bottom track | 4, 21 | 2, 7 |

Purpose A describes `PATH_06`. `PATH_05` the ruts do not have in the original: what to do with it - in
["Material"](#41-materials) ot [matters](#9-questions-to-the-moderator).

### Like the tape is marked

| Measured, weighed by square | `PATH_06`, pilot | `PATH_06`, island | `PATH_05`, pilot | `TCROSS`, pilot |
|---|---|---|---|---|
| Meters per unit `u` (cross): 5 % / median / 95 % | 2,91 / 3,86 / 5,66 | 2,73 / 4,00 / 6,34 | 2,66 / 3,31 / 5,70 | 3,03 / 4,84 / 6,12 |
| Meters per unit `v` (along): 5 % / median / 95 % | 2,74 / 5,38 / 8,42 | 2,72 / 4,83 / 8,14 | 3,31 / 4,32 / 6,29 | 4,00 / 4,25 / 8,12 |
| Bevel axes \|cos\|median / 90 % | 0,13 / 0,40 | 0,13 / 0,41 | 0,41 / 0,67 | 0,11 / 0,17 |
| Share of mirror scanning | 0,99 | 0,89 | 1,00 | 0,77 |
| `u` top-to-top | −0,09…1,08 | −1,08…1,24 | −0,01…1,04 | 0…1 |
| Slope: median/highest | 8,6° / 39,5° | 7,2° / 48,1° | 6,0° / 18,0° | 2,9° / 11,6° |

What does this mean:

- **The ribbon is stretched twice across, along - three times.** One repeat along the way from 2,7 to 8,4 m. Everything that's drawn in
  the strip and has a pattern along `v`, stretches three times, and on the inside of the turn is compressed. So, in
  the map of the tape along the `v` can only lie smooth: a track that walks slightly, but not stones and cracks.
- **The width of the track in centimeters walks along with the width of the ribbon** — like the one painted today. Rout in 0,36 `u`
  — this is 1,05 m on narrow tape and 2,04 m on wide. There is nothing to cure except the grid; accept.
- **`u` out-of-body 0…1** (on the island to −1,08 and 1,24, in the pilot to −0,09 and 1,08): there the texture wraps.
  The map of the tape reads with the same repetition as the texture itself, so behaves the same way.
- **The fork lies in both orientations** (77 %)mirror, `PATH_06` on the island of mirror 89 %. The junction of two
  the pieces may be mirrored. symmetrical relative `u`=0,5 track profile removes question.
- **A quarter of the tops of the `PATH_06` in the pilot lie inside the width of the ribbon** (313 from 1203 angles with `u` from 0,02 to 0,98):
  A ribbon is not one pair of triangles per step. This does not affect the design: `u` is interpolated.

Drawn by `PATH_06` by `u` (bands linear color; 3,86 m per unit `u`):

| The stripe | `u` | Brightness | The shade | Saturation |
|---|---|---|---|---|
| All texture | 0…1 | 0,0784 | — | — |
| A land without grassy edges | 0,14–0,86 | 0,0727 | 27,9° | 0,64 |
| Mid-point | 0,47–0,56 | 0,0994 | 31,9° | 0,66 |
| Left rut | 0,28–0,44 | 0,0553 | 24,1° | 0,63 |
| Right track | 0,59–0,72 | 0,0499 | 19,8° | 0,61 |
| Shoulders | 0,09–0,22 and 0,81–0,91 | 0,097 and 0,104 | 39° and 35° | 0,71 and 0,67 |
| Painted grass | to 0,06 and from 0,94 | 0,0764 | 50,4° | 0,83 |

The tracks are on `u` ≈ 0,36 and 0,68 — 1,22 m between the middle on the middle tape; each with a width of 0,5–0,6 m. Painted
grass passes into the ground to `u` ≈ 0,125 (0,48 m). Brightness of rows along `v` from 0,05 up to 0,087: major signs along
texture is almost non-existent.  `PATH_05` has a land (`u` 0,22–0,78) — 0,1075,  42,3°, 0,71 saturation: lighter and lighter
yellowish; green edges - up to `u` ≈ 0,19 (0,63 m).

### What lies next to the road

The length of the common ribs, meters:

| Road | Pilot | island |
|---|---|---|
| `PATH_06` |  1741: `WALDBODEN_03` 1331 (76 %) meadow, 103, `SWEETGRASS_01` 66, `WALDBODEN_TRANS_01` 53,  `STEIN_02…04` 96, `PATH_07` 27, field `ACKER_02` 16 |  5826: 4116 (71 %), `SWEETGRASS_01` 507,  232 fork, `ACKER_01…04` 262 field, rock `STEIN_*` 306, `WALDBODEN_TRANS_01` 99 |
| `PATH_05` |  307: 149, `WALDBODEN_TRANS_01` 94, rock 63 |  1553: 1119 (72 %), `WALDBODEN_TRANS_01` 181, rock 206 |
| `TCROSS` |  151: `PATH_06` 103,  37, `END` 7, field 5 | total 319: `PATH_06` 232, meadow 69 |
| `END` |  31: 9, `PATH_07` 9, 7 fork, city boards and beams 6 | all 184: meadow 90, `PATH_06` 38, `SWEETGRASS_01` 13 |

The meadow record operates on `WALDBODEN_03` throughout the island, so three-quarters of the road's edge is everywhere - the border with the island
land that has grass and layers. The rest is land without record: in the pilot about 260 m edge `PATH_06` (15 %).

Pilot pieces, game coordinates in centimeters (x in GLB with reverse sign): fork - 11 triangles at
`36923 3779 −2593` and 7 at `39757 3800 −3088`; end - 8 triangles in `36973 3794 −3133` and 4  `38597 3821 −2220`;
 `05_TO_06` transition - y `37779 3440 1191`; `PATH_05` — at `37939 3323 2801` downhill. `PATH_06` rockside
`STEIN_04` —  `30288 3298 6056`, `SWEETGRASS_01`, `41326 3106 −10954`: both seats inside the pilot's rectangle,
but outside.

### What the recording and shader already know on the road triangle

- **pixel road** in the passage of the G landscape buffer (`shader/materials/main.frag`) has a grid sweep
  (`shInp.uv`), world position, normal and derivative positions on the screen. Normal cards are on `mappedNormal`:
  tangents are built from derivatives, mirror scan is taken into account, there are no tangents in the vertices.
- **`verge`** (today is the only field of five road records: `{"of": луг, "reach": 90, "margin": 50}`). Nana
  the `grassLayers` (`shader/grass/grass_layers.glsl`) road triangle is looking for the nearest boundary line within the
  180 cm (`grass_border.glsl`, `L_GrassBorder` buffer, assembled when loading from the triangles of the piece). Next steps
  `max(reach+55, margin)` pixel intact. Closer: rule of coverage (`grass_cover.glsl`, same integers,
  what does the grass-grass) arrangement say, is it turf or earth; turf grass-layer; earth-layer
  meadows up to `margin` ± 10 cm with noise, from there beyond 30 cm, taking into account the height of the layer, goes into the painted road.
- **From the meadow side** the same function searches for the boundary within 80 cm (`GrassCoverInside`): the coverage line runs from
  −20 cm (notch in the meadow) to +`reach` (language on the road), ripples ±15 cm, softness 40 cm. The ground of the meadow is visible in the notches
  without "dry" editing bald spots: its tone is adjusted by the collector to the ground of the road.
- **`ground`** — two layers of meadow around the world (dernyn 4 m, land 2 m, three cards 2048 px, height in blue ORM) and
  long-drum. Only on the texture of the `grass`.
- **`projection`** — maps of material by world position by three planes (rocks); **`fringe`** — grass-layer
  projection where it says `v` grid. Both are for steep surfaces and for projection recordings; with `ground` and
  `verge` not matched. The road is not suitable: it needs one plane (top) and a sweep of the tape, not a share `v`.
- **Slope:** where normal is steeper than `y` = 0,50–0,65, the layers are inferior to the drawn texture. Pilot's roads are downhill
  39,5° (`y` = 0,77) — rule doesn't hurt them.
- **Further 30 m** the meadow layers don't take the map of the normals; from 15 to 40 m turf switches to long-distance repetition.

### What's free in bucket numbers

`BucketGpu` — 128 bytes, no stock: fields are reused by flags (`common/graphics/drawbuckets.h`). Flags
busy `BK_VERGE = 0x80000`; free-bit — `0x100000`. After the windows were lit up
`0x20000`, the window and band divide the `foliage` field, so `verge` with `window` is rejected in one record.

On a bucket with `BK_GROUND` or `BK_VERGE`, `fringeTex` (the turf card number is occupied; land next), `fringeScale`
 `fringeTop0` (repeat per centimeter), `fringeTop1` (distant repeat), the band has `foliage` (grass number).
**Free `fringeBottom0`, `fringeBottom1` and `foliageReach`**; `uvScale` — scale of the road. Maps
layers are in the general list of `fringeMaps` triples in a row (albedo, normal, ORM) and are available without binding
(bindless) function `fringeTexture`.

### Gaps

- **The road pixel has nowhere to get its material:**  `verge` records give it only layers of meadow on the strip.
- **No tape masks.** The only thing he knows about the tracks is the texture he painted.
- **No shadows from the relief:** no parallax, no contact shadows from the elevation map. The track depth 5 cm will remain
  flat-silhouetteed and without shadow at the bottom.
- **There's no filter on the location of the tape:** it works wherever the texture is.
- **How ORM.r (shading) enters the light, I did not check the code.** The land is bald with the same shading map accepted by
  I think it’s noon, so I think it works the same way; I'll check first.
- **No bindless** no layers – the road remains drawn solution (of the problem).

## 4. Design intent

### 4.1. Materials

**Two layers of the world's x and z** — as layers of meadow, three 2048 px cards, height in blue ORM:

| Layer | Purpose | Source | Repeat | Tone in set |
|---|---|---|---|---|
| corca (`crust`) | light dry crust: polygons of cracks, pale stones 1–4 cm | scan `dry_ground_rocks` (4 m; brightness 0,214, shade 25,9°, saturation 0,72) | 4 m, tex 2 mm | shoulders and middle of today's road: brightness around 0,10, hue 33–36° |
| Flush earth (`loose`) | gray-brown ground in fine pebbles and lumps 1–5 cm | scan `dry_mud_field_001` (3 m; brightness 0,110, shade 32,8°, saturation 0,53) | 3 m, tex 1,5 mm | to the tracks: brightness around 0,052, shade 22°, saturation 0,62 |

Both scans need a brightness multiplier to reach the target 0,47; crust - shift of hue on 7–10° to yellow, loose earth
— on 11° to red. No pixel of the original is in the cards: its textures are read only for the sake of middle colors
stripes, like in a meadow-earth collector.

Processing scans in the collector (numpy, without Blender):

- **Remove big omens.** U `dry_ground_rocks` block-in 1/8 the replays differ in brightness from 0,74 up to 1,23 from
  medium (10,7 % deviation), there is a dark spot: on the tape it would repeat every 4 m. Anything longer than 0,7 m,
  level out;  `dry_mud_field_001` has a deviation of 4,3 %, it will suffice the same filter. Big tone spots will bring back
  world-wide noise, without period.
- **Height** —  `disp`, rank by level of detail, as it says `landscape_fringe.write_orm`.
- **Normal** — from `nor_gl`, in DXT5nm; staining and staining, from the `arm`.

**Ribbon map** — three small maps for each of the five textures, in a grid sweep, 512 px:

| Map | Canal | What's on the phone |
|---|---|---|
| `mask` (as ORM) | R | shading of large relief: the bottom and walls of the track are darker |
| | G | wear: 0 - crust, 1 - loose earth |
| | B |  1 - road material, 0 - painted edge at the edge of the ribbon |
| `normal` (DXT5nm) | | slopes of large relief: the walls of the tracks, roller, gentle middle |
| `tint` (albedo) | RGB | color multiplier, 1 and below: reddish track bottom, yellowish shoulders, straw tone of trail |

The tape map draws a generator (numpy) from curves and profiles, not from the pixels of the original. It is only taken from the original
layout: where the ruts cross the edge of the texture, where the fork leaves, where the end goes out - otherwise the pieces do not
they are sliding into each other on the edges of the net. Along the `v` in the cards only smooth: the track walks on ±0,02 `u` with a period
in one repetition, the map is closed by `v`.

 `PATH_06` profile is cross-sectional, symmetrical with respect to `u` = 0,5; centimeters for medium tape (3,86 m per `u`):

| The stripe | `u` | Width | What lies |
|---|---|---|---|
| Crom | 0–0,02 | 8 cm | texture |
| Edge | 0,02–0,06 | 15 cm | transition to its material, wavy |
| Shoulder | 0,06–0,2675 | 80 cm | squatting the ground, and the squashing; roller-side 2–3 cm |
| rut | 0,2675–0,3725 | 40 cm | walls on 8 cm, bottom 25 cm: loose earth, depth 5 cm |
| Mid-point | 0,3725–0,6275 | 98 cm | corn; in the middle of the trail 45 cm slightly lower and smoother |
| Ring, shoulder, edge, edge | mirror-like | | |

Between the middle of the 0,36 `u` — 1,39 m on the middle tape (today 0,32 `u`, 1,22 m and they are not in the middle:
on 0,36 and 0,68). The left track is shifted to 0,04 `u` (15 cm), the right one remains in place: it is not visible from a distance, and
the profile becomes symmetrical and wider - closer to life.

**How the pixel of the road is assembled:**

```
своё   = mask.B; у границы с лугом — не меньше доли полосы (как сегодня: до margin ± шум, спад 30 см)
если своё·256 + (высота слоя − ½)·140 ≤ 128 → пиксель остаётся нарисованным
износ  = mask.G·256 + шум по миру 2,4 м ·90 + шум по миру 35 см ·40
loose = wear + (loose height − crust height)·140 > 128        # one layer or another, like a meadow
цвет   = альбедо слоя · tint · (1 ± 8 % шума по миру 6–10 м)
нормаль = нормаль слоя, наклонённая уклоном карты ленты
затенение = затенение слоя · mask.R
```

A pixel near is one layer or another: then pebbles of crust stick out of the loose earth, rather than dissolve in it. Next steps
12–15 m where the screen pixel is wider than the transition band, the choice is replaced by a conventional mixture - otherwise the boundary flickers. Next steps
30 m Normal layer maps are not taken as from a meadow. Noise – the same integer `grassValueNoise`, without textures.

Lattices of layers are rotated relative to the axes of the world (crust on 32°, loose earth on −21°, numbers in shader): on a straight line
along the belt, the same stone then comes not through 4 m along the axis of the road, but through 4 m with a lateral shift on the road
one and a half to two meters - in a track, under another layer or over the edge.

**What goes behind the tape, and what around the world, and how they converge:**

| | Behind the (tape map in sweep) | Peace |
|---|---|---|
| What | ruts, middle, shoulders, roller, edge, large slopes, tone of stripes | crust, cracks, pebbles, lumps, tone spots |
| At the turn | net-turn; there is no drawing along `v` - there is nothing to stretch | no direction - no turning, no turning |
| Fork in the road | branch-card; the profile on the ribs is the same as the `PATH_06` | it's all there is, no seam |
| At the junction of the pieces | profile is symmetrical: mirror joint coincides | — |

The joints are checked by the assembler by number: for each common edge of two road textures in the pilot (103 m `PATH_06` —
fork, 7 m fork - end, 3 m at the transition) cards of both sides are read at the edge points, the difference in wear
and tone is printed. If the layout of the fork on the grid is irregular and the joints do not converge with one attempt
editing, fork, end and transition remain with one `verge` (drawn) and go into a separate task.

**`PATH_05` — path, not track.** She gets the same two layers and her tape map without ruts: a trampled stripe
`u` 0,30–0,70 (1,3 m with a) gently hollow 2–3 cm, loose earth in it with spots, crust on the sides; `tint`
leads to its thatched earth (0,1075 brightness, hue 42°). `PATH_05_TO_06` — map showing the `v` trail
rutting. I do not draw ruts on the trail: they are not in the original, and at the junction with `PATH_06_END` they would break off.

### 4.2. Transition to the meadow

Today, on the road lane lies the land of a meadow and rests on the paint. I suggest:

- **In the strip, the meadow land yields to the loose layer of the road.** Rule of coverage, turf languages to `reach`, grass on
  they will not change (it their way). The change is what the turf is on and what it thins into: the height of the turf
  the earth is compared to the height of the loose layer, the ground under the tongues is a loose layer. The shoulder in the tape card is so loose, so
  there is nothing at the end of the strip that it rests on: behind it is the same land, then it wears out into the crust.
  `margin` now it means something else: this width the strip covers the drawn edge of the tape.
- **From the meadow, near the border, the land is also a loose layer of road.** In the notches (up to 55 cm in the meadow: 20 cm notches,
  15 rifles, 20 softness) today visible land meadow. If there is another layer on the road side of the rib
  the grid will undergo a grain change - a straight segment up to 4,85 m. Therefore, the meadow record receives an optional field
  `ground.border` — land that lies at the border with the road; in the set, these are the same files as `loose`. The layer lies down
  the world with one repetition and rotation on both sides of the edge, therefore, passes through it a pixel into a pixel. New
  there are no samples in the meadow: a loose layer is read instead of the meadow land, and not with it.
- **The bald meadow stays with its land.** Shader already distinguishes the land of the bald and the land of the border (the weight "of the" dry editing
  `spot`). Where the baldness approaches the track closer to 80 cm, the pixel chooses between the land of the meadow and the loose layer along the way
  and the weight and the height of the layers is the same pattern as the turf with the ground, without a line.
- **The painted grass at the meadow does not remain:** the edge and edge of the tape occupy up to 0,06 `u` — 23 cm on the middle tape and
  34 cm on the widest in the pilot, and the lane closes 40–60 cm from the border.

The result on the issue of the task: on the strip the land of the meadow is inferior to the ground of the road; the land is on both sides, the land is one —
roadway; the land is still in the bald meadows.

What changes to a meadow: only pixels of earth in the notches near the border with the road (up to 55 cm from the edge) - instead of clumps of earth
squirting. Dorny, blades of grass, bald spots, record numbers and the rule of coverage - the same. Rule
 `grasscover.h` coatings and its copy in GLSL do not change, the new rule (wear and tear, its own) lives only in the shader and the stain
the double on the processor does not require: grasses are the old rule. Duty #1411 non-expand.

### 4.3. The road outside the meadow

The recording works everywhere where the texture lies: near the rocks, in the forest, at the tavern, near the fields.

- **The middle of the tape is becoming new everywhere:** crust, ruts, middle. It's the same road on the island, the tone is adjusted to
  today, so it doesn’t fall on the general plans.
- **The edge of the ribbon remains drawn**, where the neighbor is not a meadow: the edge of `u` < 0,02 as a whole, to 0,06 - transition with noise and
  height. The painted edge grass meets the neighbor's painted ground as gently as it does today. Narrow
  the paint strip (8–23 cm) next to the new land is a weak point of the species outside the meadow: it is the same "junction new land - old land
  the paint"that was at the side of the road, only with the transition in height.
- **What's held, and how.** Holding - the rule, not the place: a strip with sod and loose ground to the rib
  it is only at the border with the land named in `verge.of`. I don’t add a rectangle filter to the engine:
  the final content it is not needed, and the set is a draft and does not go into the working contents. Pilot is a courtroom, not a courtroom
  frame of action, like the meadow record.
- **To make the land his own and outside the meadow,** the neighboring land needs its own record (`SWEETGRASS_01`, `WALDBODEN_TRANS_01`,
  fields) are the next tasks of the earth, not this.

Outside the meadow, I shoot two types for information: `PATH_06` at `STEIN_04` rock and `SWEETGRASS_01` (coordinates in section 3).

### 4.4. Long view and repeat

- **Brightness and family of colours from afar** keep the tone of the layers and the map `tint`: with 30 m, the layers are averaged to their averages,
  a the figure "two dark stripes and a light middle" gives the choice of a layer on the map of the tape. Averages fit in the picker
  to the bands of today's texture (3 section table), adjusted for relief light - it will be removed with the first break, as
  `EARTH_SCREEN` grassland.
- **Repeat along the ribbon.** Periods are three, and they are incommensurable: crust 4 m and loose earth 3 m around the (world total period
  12 m, the lattice is turned,)the map of the tape is one repetition per 2,7–8,4 m of length, and there is no pattern along it. On top —
  noise and noise of wear around the world without a period. Large signs from scans removed by filter.
- **Twinkle.** Afar, the choice of layer replaced by a mixture; pale pebbles of crust at 10–25 m average levels of detail.
  Judging by the pass clip.
- **Long-distance repetition, like a turf, the road is not needed:** the tape is narrow, with 15–40 m its layers are already averaged.

### 4.5. Recording

New `track` field near road texture and optional `border` in `ground` near meadow:

```json
"NW_NATURE_PATH_06.TGA": {
  "verge": {"of": "NW_NATURE_WALDBODEN_03.TGA", "reach": 90, "margin": 50},
  "track": {
    "crust":  {"albedo": "road_crust/albedo.dds", "normal": "road_crust/normal.dds", "orm": "road_crust/orm.dds", "tile_m": 4},
    "loose":  {"albedo": "road_loose/albedo.dds", "normal": "road_loose/normal.dds", "orm": "road_loose/orm.dds", "tile_m": 3},
    "ribbon": {"tint": "road_path_06/tint.dds", "normal": "road_path_06/normal.dds", "mask": "road_path_06/mask.dds"}
  }
},
"NW_NATURE_WALDBODEN_03.TGA": {
  "grass": {"fine": 1},
  "ground": {"sward": {…}, "earth": {…}, "far": 5.3,
             "border": {"albedo": "road_loose/albedo.dds", "normal": "road_loose/normal.dds", "orm": "road_loose/orm.dds", "tile_m": 3}}
}
```

| Field | Value | Default |
|---|---|---|
| `track.crust`, `track.loose` | three cards and `tile_m` 0,25–64 m | `tile_m` 4 and 3; map mandatory |
| `track.ribbon` | three cards in the grid | mandatory |
| `ground.border` | three cards `tile_m` | there is no field at the border is a meadow land, as today |

 `track` requires all three parts with all maps; non-compatible `projection`, `foliage`,
`grass`, `window` and break down (`antitile`); with and without `verge` (without `verge`,
edging). `ground.border` demand `ground`. The incorrect entry is rejected entirely with a report in the journal,
today.

- **Today's recordings (one `verge`)** and they give exactly what is today: the land of the meadow on the strip, then the painted road.
  The `meadow-ground-1` set on the branch should give the same frames as on `main` - this is checked.
- **Set.** `meadow-road-1` — copy of `meadow-ground-1` plus two layers, five threes of tape cards and fields in six records.
  Gathering a new one `scripts/content/landscape_meadow_road.py`; existing sources and sources are not correct.
- **In the bucket:** flag `BK_TRACK = 0x100000`; cards go to `fringeMaps` in a row for sod and ground (cork,
  loose, tape,)repeats per centimeter - in free `fringeBottom0` and `fringeBottom1`. A bucket of grassland `border` —
  the third three behind the sod and the ground, its repetition - in `fringeBottom0`. `foliageReach` remain free. Size
  buckets, G buffer, vertices format, border buffer and chunks of the world do not change.
- **New code in new files** (`shader/grass/grass_track.glsl`, next to `grassground.h`): Debt ratchet
  monitor the growth of hot files.

**How it's off:**

- `JIVAT_GRASS=0` — the land is a land of scent, and the land is a land of scent. The road does not need its switch: its lane
  he lives on the rule of covering and the buffer of the meadow's boundaries, and without the meadow, the new road would rest on his painted land
  straight-line.
- Remove `track` from the recording - today's strip.
- Without bindless, the road is drawn.
- For the test bench - a bit of `grass parts 16384`: the road with `track` is drawn as one with one `verge`; paint coating (bit 256)
  supplemented by the color of the pixels of the road material - it is considered to be the road mask in measurements.

## 5. Cost

Fencing: grass, meadow land and road together - no more than a 1,5 ms graphics card on each view, 2560×1440, vs
`main` with `JIVAT_GRASS=0`. Today (meadow-land branch, [finalization](../2026-11-14-meadow-ground/README.md#the-price-of-the-fourth-round)):

| Type | Traceable | No traces | Stock without trace |
|---|---|---|---|
| 1, thickest | +1,14 | +0,89 | 0,61 |
| 2, `stone` | +1,12 | +1,10 | 0,40 |
| 3, `far` | +1,02 | +1,34 (run-off +1,44) | 0,16 (0,06) |
| 4, trackway | +1,02 | +1,16 | 0,34 |

**What's the pixel of the road worth.** Today, one sample (paint), on the strip – three or four. Will: three cards of tape
(512 px, almost always in cache), three cards of the selected layer, in the transition lane - ORM of the second layer; two-three.
Near 6–7 samples, further 30 m — 4. A pixel of grassland turf costs about the same.

**Evaluation.** We do not have an accurate measurement of "so much per sample". Support one: projection on the rock - 6 samples, +0,05…0,065
MS in 1920×1080 with unknown proportion of rock in the frame. If the rock occupied 20–30 % of the frame, then the frame 2560×1440,
completely closed by such pixels – 0,3–0,6 ms. It's an assumption, not a freeze; first sample will replace it. By share
roads in frame (share - by eye on the frames of the meadow land, except 5,7 % on the `meadow-3`):

| Type | Share of the road | Estimation of the increase | The result without trace |
|---|---|---|---|
| 1, thickest | 1–3 % | up to +0,02 | 0,91 |
| 2, `stone` | 0 | 0 | 1,10 |
| 3, `far` | 3–5 % | +0,01…0,03 | 1,35–1,37; run-through 1,47 |
| 4, trackway | 15–25 % | +0,05…0,15 | 1,21–1,31 |
| new: standing on a rut, along | 30–40 % | +0,10…0,24 | measure |
| close-up track with 70 cm | 70–90 % | +0,2…0,5 | not a kind of price: grass in the frame is little |

- **On the `far` road itself costs +0,01…0,03 ms.** The fence is there, but on the edge and without a road: the scatter between
  run (up to 0,1 ms) more than its price. How to judge a species — [question 4](#9-questions-to-the-moderator).
- **There's no price on the meadow side:** the boundary is a loose layer read instead of the meadow ground.
- **The road itself is measured** one binary branch with two sets: `meadow-ground-1` vs
  `meadow-road-1`, double-run. Separate from this is a pair of fencing: `main` with the grass off vs
  with a new set, with a trace and with `JIVAT_RT=0`.
- **I'm proposing a fifth stint in `perf-meadow.bench`:** standing on a rut, the game camera is along. It's the worst kind for
  the road is not on the four of them now. The length is added to the end, the first four remain comparable.
- **What to pay if you don't meet the bill:** further 40 m road pixel does not read the layers at all average color (of the layer according to wear and tear
  × `tint`, there are two samples of the tape map);  `tint` map is folded into layer multipliers (minus sample).
  I do not touch grass and meadow for the sake of the road.

**Memory.** Two layers of three 2048 px cards with all levels – 22,4 MB, as two layers of meadow (size count – the same level
debt #1410). Five threes of tape cards on 512 px – about 0,7 MB each, 3,5 MB. Totally about 26 MB of texture; set
the disk will grow from 113 MB to approximately 140. No new buffers, the loading of the world does not change, the work of the processor in the frame
no-add.

## 6. Target acceptance

Footage - Ryzen, 2560×1440, noon threes "off | was | became": left `main` with `JIVAT_GRASS=0`, in
middle `main` on `cde546f6a` with `meadow-ground-1` set, right branch with `meadow-road-1`. All three are the same
same script. New species stand in `landscape-meadow.bench` on the ground I first measure: `track-along` (standing
on the track, the game camera along,) `track-low` (60–80 cm above the track, track and stones), `track-cross` (fork or
end, coordinates in section 3), `track-rock` (same texture by the rock, outside the meadow).

| Goal | What's on trial | Figures |
|---|---|---|
| **And.** Real rut | `track-along`, `game-verge-across`, `track-low` noon;  `track-along` pair at low sun (19:30) – relief is taken in pairs, not one frame | the luminance of the tracks to the middle on `track-along` 0,5–0,7 (today 0,50–0,55 in texture); the road mask is within ±5° of "the" |
| **B.** One land | `game-verge-across`, `game-verge-along`, `meadow-3`, `track-low`;  `meadow-verge` – Line searched in motion | three stripes on the paint of the coating: the ground under the sod on the strip, the road 0–50 cm from the edge, the road 50–150 cm - the neighboring diverge at average brightness no more than 10 %, and the same for light 60 % pixels (today 0,94 on average, 0,80 on light); there is no painted grass in the meadow - the fraction of pixels of paint in the strip near the border 0 |
| **V.** The same thing | `far`, `meadow-2`, `track-along`; video `meadow-walk` - re-search on the go | the brightness of the illuminated road on one mask 0,90–1,10 from "was" on `far`, `meadow-2` and along; hue ±5°, saturation 0,85–1,15; repeat – the number of collector: autocorrelation of brightness of the collected band 40 m on shifts 3, 4 and 12 m is not higher 0,2 |
| **G.** Not poorer | same-frame | `grass_look.py variety` the pixel column of the road: not lower "than". It's a fence, not a judge |
| **D.** Meadow as accepted | `meadow-1..4`, `far`, `bare-low`, `game-turn`, `night-2` | the difference between "was" and "became" on the mask of the meadow further than 2 m from the road – within the noise of two runs (0,64–1,29 from the 255); fences of the meadow land: tone 0,90–1,10 on `meadow-1..3` and `far`, variegation, price 1,5 ms, without jerks on the aisle |
| Nothing's broken | setup `meadow-ground-1` crochet `main`; `JIVAT_GRASS=0` crochet `main` | within the same noise |

Clips `meadow-walk`, `meadow-verge`, `meadow-turn` - "was | became" side by side, in the
`~/.local/share/gothic-ai/remaster/landscape-meadow-road/`, no more than 25 MMB each. Tests: cases of parsing `track`
and `ground.border` and the packing of the bucket in `gothic-material-texture-test`; `gothic-grass-test` — no new cases yet
boundary buffer and cover rule untouched; the Shader Options - Through `glslangValidator`. Loading the world not
the island is affected, so the run is only needed if `engine_layers.py` shows layer editing `platform`.

## 7. Workflow

1. **Assembler and set.** `landscape_meadow_road.py`: two layers of scans, tape map generator for five textures,
   record. Numbers to the engine: average colors of stripes against targets, reconciliation of joints, autocorrelation, preview (sheet bands
   40 m above).
2. **Engine.** Field analysis and tests; flag bucket; `grass_track.glsl`; `border` grass-side; stand-up
   and paint the roadmask.
3. **Testing** — three sets on three types (`track-low`, `game-verge-across`, `far`): by note numbers; track deeper
   and darker with a lighter crust; grain larger (repeats 3 and 2 m). At the same time, the tone correction to the light of the relief and
   first-price. Choosing a lead.
4. **Shooting, clips, tables, price, documents, debts** — briefed. One round of editing.

### What's left

- **Shadows in the rut and depth in the silhouette** (parallax, contact shadows: in)low sun, the bottom of the track is not in shadow.
- **Traces of decals** — hooves, single tracks across; **puddles and dampness**; **grass**.
- ** 5–12 stones cm objects** edgeways.
- **The edge of the road outside the meadow:** it remains painted until the neighboring land has a record.
- **The far half `PATH_06_END`:** in the texture of the end of the track extinguished in the painted grass wider stripes. The End
  get the most `reach` and `margin` (120 and 100 c)the remaining painted grass remains see below (30 m² pilot,
  183 m² island).
- **The width of the track together with the width of the tape** (1,05–2,04 m between the tracks at 5 % and 95 % width) – as it is today.
- **Checking for Metal** (#1409), debt #1410 and #1411 - Not here.

## 8. What's not on the disc

The design is enough of what is: both scans have all four cards 4096 px (`diff`, `arm`, `disp`, `nor_gl`),
Blender, ffmpeg and numpy in place, the world base in cache. Nothing is needed to bake in Blender: layers are made from scans, and
tape-card generator.

What's not and what does it mean:

- **Scandal** — crooked-wheeled. I make the bottom out of `dry_mud_field_001` and
  ribbon-line; there's no grooves. If the gauge reads poorly, I finish the grooves in normal
  the card tape (along `v` she holds it).
- **Scan with stones 5–12 cm** for edges: `dry_ground_rocks` pebbles up to 4 cm. Large stones left to objects.
- **Lands of forest roads and roads by rocks** — not needed until the tone is the same outside the meadow.

I'm not asking you to finish anything. If the leader wants to strengthen the edges or bottom of the track - you need one scan of dry ground
trackway or rocky (Poly Haven, CC0); I don’t remember names, I don’t have anything to check them out.

## 9. Questions to the moderator

1. **Field `ground.border` at meadow record.** The ground in the notches of the meadow near the road (up to 55 cm from the edge) will become a loose layer
   roads - otherwise the rib of the grid will be a change of grain. The numbers of the meadow, sod, blades of grass and bald spots do not change.
   Confirm? A backup path without editing the meadow record is only tone in tone; corn-seater is possible.
2. **`PATH_05` — rutless.** I make her the same land without (ruts trampled stripe, straw tone on the map
   `tint`). Or leave it in this task drawn, with one `verge`?
3. **Outside the meadow, the edge of the ribbon remains painted** (15 %  `PATH_06` edge in)the pilot, no filter in place. Admitted
   whether it's for a draft, or if you have to keep the road outside the meadow, it's a new mechanism, and I'll describe it
   separately?
4. **Fence on `far` without trace.** Today +1,34 ms averages and +1,44 in worst run; road
   +0,01…0,03. Judging by the average of two runs interspersed? And whether to add a fifth segment of the price - standing on a rut
   along, with the same 1,5 ms?
5. **There will be no shadows in the rut** (no parallax and no contact shadows). The sun is low, and the sun is normal
   shading. If a couple of frames this is not enough - it is a separate task, not a circle of editing this. Agreed?
