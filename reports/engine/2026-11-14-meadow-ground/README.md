# Land of the meadow: material, soft border with the road, small short grass

Design note, 2026-11-14, and build result, 2026-11-15: first [came out](#outcome), below is the study and
the choice of the way in which it is made. The goal of "one palette" (in the plan - D, the leader - E) removed the leading after
first-motion. Continues [grass-system](../2026-11-14-grass-system/README.md) and lines B3 and5
[landscape-plan](../../../docs/landscape-plan.md).

## Outcome

Assembling made 2026-11-15 in three moves, draft kit `meadow-ground-1` (copy `meadow-grass-1` and new records);
work contents untouched. In the score of the problem, these are circles from the second to the fourth: the first circle is a note of the plan,
third-stroke — ["Fourth lap"](#fourth-lap). Footage in [`shots/`](shots/), clips - out git. Below
"turned off" - `main` with `JIVAT_GRASS=0`, "was" - `main` with `meadow-grass-1` (set, became)"-" this
branch `meadow-ground-1`; Ryzen, RTX 3080, 2560×1440, noon.

**Summary.** The engine was taken by the leader after the first move: the boundary along the triangles of the piece, two layers of earth, a small one
grass, price and checks. View of the first move not accepted: four named defects left, but the meadow became sheared
olive lawn with brown spots and brown border by the road. The second move starts with the measurement of the cause
(["What took a life"](#what-took-a-life)) and corrected the view by it (["Second attempt"](#second-attempt)): palette
"it was" back, but the short sod was read by a flat low lawn, and the bald spot was a flat platform. User
I watched the clips of 2026-11-15 and chose to mix the former wide blade of grass with a small blade of grass; this is the baldness
(["Fourth lap"](#fourth-lap)). Conclusion for today:

- **turf-shoot.** From the game camera it is read standing grass on all views, where the second move
  it was worse, "was."; there are no wedges at the track and under the low camera;
- baldness is a place where the grass thins and the earth is visible: the sod breaks down to it into islands and bundles, the earth is warm
  brown; with a game camera, it's a little accent without a contour;
- what the second move gave, remained: the border with the road, the view under the feet, the palette, the tall grass;
- fences are kept: brightness (`meadow-1` — 0,923), variegation 0,93–1,03 from "was" (`far` — 0,95 instead of was 0,87);
  grass and new earth add to the frame `main` without grass 1,02–1,14 ms with default trace and 0,89–1,34 ms
  without it (`far` without tracing - on edge: in the worst run of +1,44 from the 1,5) — ["Cost"](#the-price-of-the-fourth-round);
- **it was not "in" four places**, all named in ["What's wrong"](#whats-wrong): at 10–20 m beams
  calmer; strip 1–1,5 m flatter along the track; lower left edge of baldness with 80 cm still distinguishable; land
  side of the road - a smooth brown-gray strip (according to the leader, this is the next task, the material of the road).

The third move was shot one, there was no reshoot; after that, the look didn't change.

### Reception and work content

2026-11-15 the user watched the clips of the fourth circle and received the meadow: "I accept". The same day, the host moved on
grassland:

- **Set `working-19`** = `working-18` plus a portion of `meadow-ground-part-1`: six entries (`grass` and `ground` y
  `NW_NATURE_WALDBODEN_03`, `verge` five textures of the road) and six maps of two layers. Rock records
  the draft set does not include: the view of rocks and beams is still waiting for the user's word. The rest of the 278 files set
  it is the same as `working-18` bytes per byte. `building_set.py compose` so I learned to carry maps of layers of record
  (`ground.sward`, `ground.earth`, `fringe`).
- **Checking for Metal** (debt #1409).  `main` game on `cde546f6a`, Mac M1 Pro, 1600×900 window, set `working-19`,
   `meadow-1..4`, `far`, `game-verge-across`, `game-verge-along`, `bare-low` meadow scenarios. Layers and stripes
  the sides are drawn, the blades of grass end where the sod, baldness - the land with relief; pipeline-book
  `failures=0`,  99 records, no errors in records. Tracing on Metal is turned off by the engine rule, so
  light is different from frames Ryzen; pixel-wise, no matching. Footage: [baldness](shots/mac-bare-low.jpg),
  [grassland](shots/mac-meadow-1.jpg).
- **Launcher game Mac**  14.11 was collected before the grass system: the records without cards she would read as material without any
  map. Before the set is included, it is reassembled from `main`. A set with new recording fields needs assembly no older than
  check the date of the binary before `enable`.

The material of the road itself is the next task: [roadmark](../2026-11-15-meadow-road/README.md).

### What was built

- **The land of the meadow - two layers in the position of the world.**  `ground` field records texture with grass: turf (repeat 4 m) and earth
  (repeat 2 m), each albedo, normal and ORM with height in the blue channel. Layers lie on the world's x and z, not on the world's UV
  slug; on the slope of the steeper ~50° remains painted texture. From 15 to 40 m, the color of the sod goes to its sample with the same
  repeating 5,3 times larger ( `far` field) - so the 4 repeat is not visible from a distance; normal layers fade to 30 m. Shayder —
  `shader/grass/grass_layers.glsl`.
- **A large variation of sod.** The shader's tone of turf turns on the noise of the spots of the arrangement (`grassPatch`, spots
  2–10 m): drier and lighter where the sod is short, greener and deeper to the bumps (`GrassSwardDry`, `GrassSwardLush` in
  `grass_common.glsl`). The map of the sod is colorful on the size of a beam: green bundles, straw and dark soil between
  them.
- **One rule of coverage at the placement and at the shader of the earth.** Where the turf, where the earth and where the grasses stand, he believes
  one rule in integers: `graphics/grass/grasscover.h` on the processor and `shader/grass/grass_cover.glsl` in
  pixel; the test checks the side of the processor (debt [#1411](https://github.com/kaifaty/GothicAI/issues/1411):
  he doesn't read shader). Baldness - a spot of the same rule: radius 30–70 cm, edge uneven. Baldness by a third
  less than in the first course, and they are part of small blades of grass (56 of the 256). On the third move, the turf thins to
  baldness on 70 cm and on the road breaks into islands and bundles, and the bald ground is a dry warm brown, with relief
  (`GrassSpotEarthHigh`, `GrassSpotEarthLow`; ["Fourth lap"](#baldness)). The line between the layers is moved by their heights.
- **The border with the road - option (b) of the lead.** The distance to the boundary is considered when loading from the triangles of the piece:
  the ribs between the meadow and the road are collected in segments and placed in one buffer (`graphics/grass/grassborder.*`, one
  new `L_GrassBorder` binding in the G landscape buffer passage). The format of the base, print and import did not change;
   R8 texture was not needed. Recording of the road with a single `verge` (field `PATH_06`, `PATH_06_TCROSS`,
  `PATH_06_END`, `PATH_05`, `PATH_05_TO_06`, only in a draft set) lets layers of meadows into the road lane: languages
  turfs come up to 90 cm behind the edge (`reach`), the meadow land lies on the strip to 50 cm (`margin`) and ends in comas.
  In the second course, the strip is narrowed: its end walks on 10 instead 25The bays of the earth enter the meadow 20 instead 35.
  The land strip is brought to the tone of the road. Herbs are the same rule - in tongues and rare singles on the
  land-strip.
- **Small, short grass.**  `"fine": 1` field inside `grass`: on low sod blades of grass stand on each node
   4 cm and three times already (0,5–0,75 cm at the root instead of 1,63–2,4 cm at the former short grass), in its ring:
  full density to 4 m, thinning to 20 m. In the second course, a small blade of grass stands almost straight (tilt 8–20°), turned as it should and
  different color from the neighboring - on top it is a blade of grass, not curls of wool. The tall grass and the buds are drawn as
  earlier.
- **A wide blade of grass in a short sod.**  `"broad"` field inside `grass` (0.1, default 1): share of previous
  short, wide grass that stand among the small. They stand in bundles in a whole sod and keep away from
  from bare ground: none on the roadside, closer to 25 cm to the border and on thinning sod at the bald spot. No `fine` field
  it doesn't change anything. The rule is in ["Fourth lap"](#how-both-halves-of-the-target-hold).
- **The color of the blade of grass.** Target E (the shade of grass is no further than ~3° from the ground) was shot by the presenter: she reduced the grass to one color.
  The new rule is that the grass root takes the color of the turf underneath, the tip remains the same as on `main`
  or thatched over the color of the painted earth (`grass.vert`, `grass.frag`). The set without `ground` is the same
  route.
- **Layer maps** baked in Blender from top to bottom from already lying scans of bundles and stones
  (`scripts/content/mesh3d/blender/meadow_patch.py`, recipe `grass_patch.py`), given to the color of the meadow and collected in
  script `scripts/content/landscape_meadow_ground.py`. No new land scan (leader's decision).
- **Switch one.** `JIVAT_GRASS=0`  `[INTERNAL] grass=0` removes grass and new land; `ground`
  shows new earth without grass ([frame](shots/meadow-2-ground.jpg): left `main` without grass, right branch with
  `ground`).
- **Measurement of the variegated.** `scripts/grass_look.py variety` and test bench `landscape-meadow-variety.bench`; parsing
  parts - bits `grass parts 4096` (earth with layers is drawn as drawn) and `8192` (paint squares), and
  `JIVAT_GRASS_FINE=0` (short turf - the former wide blades of grass,) and `JIVAT_GRASS_BROAD=<0..100>`
  (the proportion of broad grass blades among small ones as a percentage, over the `broad` field of recording). They don't change anything in the game.

### Finds on the go

- **No one asked for a map of the layers from streaming.** Six cards were read at the rough level of the world load and were not specified:
  layers were painted blurry. Now they require the material owner along with their cards.
- **The shadow between the blades of grass doubled.** The map of the sod is already carrying its shadow, and the 0,72 multiplier has lowered it over it
  solar meadow to 0,894 from "off" to `meadow-1`. The land with its turf multiplier 0,82.
- **Stand: The passage didn't wait for the end.**  `goto` team does not remove `walkto` queue: if the hero did not reach the time
  after the jump, he went to finish the passage, and in the next clip he was standing in the wrong place. V `landscape-meadow.bench`
  after both passes is `waitarrive`.
- **The "was" and "became" should be shot in one scenario.** The first "was" for measuring the diversity was removed longer
  the test bench, and the late views came out on 8–25 with a late game time: the difference with the wicket on the old set was 1,6–2,9 from the
  255 instead of 0,6–1,3. "Was" reshooted on `main` by the same booth, tables recalculated.

### What took a life

Measurement to the corrections of the second move, the state of the first move (committee `1a9e32c0d`). Measure - `grass_look.py variety`: scatter
brightness (logarithm) and shade of the meadow land on three scales - between squares 5 m, between squares 0,5 m inside
square 5 m and between pixels within the square 0,5 m the (scale of the blade of grass). Lights out: each pixel is divided into
pixel earth-painted (`--light`).  `variety` is the geometric mean of the four relations of two
of a large scale to the "was". The test bench returned parts of the view to `main` one by one; views - `game-verge-along`, frame of passage
`meadow-walk` (`walk-mid`) and `far`.

| What's back to `main` | `game-verge-along` | `walk-mid` | `far` | brightness |
|---|---|---|---|---|
| nothing: "Became" the first move | 0,89 | 1,00 | 0,93 | 0,51 on `game-verge-along` |
| (1) grass-tips | 0,86 | 0,96 | 0,95 | 0,53–0,68 |
| (1b) grass root color | 0,93 | 1,02 | 0,93 | 0,67–0,77 |
| 1 and 1b | 0,90 | 0,97 | 0,94 | |
| (2) grass-shade | 0,91 | 0,97 | 0,93 | 0,53–0,70 |
| (3) earth-paint turf-plate | 0,93 | 0,99 | 0,92 | 0,86–0,91 |
| 2 and 3 | 0,95 | 0,96 | 0,91 | |
| 1–3 | 0,98 | 0,96 | 0,93 | |
| (4) grass-bread | 0,91 | 1,02 | 0,99 | 0,52–0,66 |
| 4 and 1 | 0,88 | 0,98 | 0,99 | |
| 4 and 3 | 0,93 | 0,99 | 0,97 | |
| four | 0,98 | 0,97 | 0,98 | 1,00–1,03 |

What does it mean:

- **The most snatched turf (3)**, behind it is the root color of the blade of grass (1)b taken from the same flat map. Shadow
  (2) the tips (1) weigh less, the small blade of grass (4) is the smallest, visible only on the surface `far`.
- **The total number hardly distinguishes the first move.** 0,89–1,00 the 0,8 fence would have passed, although the meadow was read by the lawn.
  Talking columns – the scale of the blade of grass (0,51 from "was") and the brightness between the squares of 0,5 m (0,64 on the surface of the square
  `game-verge-along`).
- **The map of the sod was flat.** Spread of logarithm brightness on 8 mm / 6 cm / 0,5 m: painted earth
  0,128 / 0,406 / 0,904, first-motion 0,073 / 0,276 / 0,492; hue - 3,6 / 9,9 / 26,1° vs
  1,5 / 4,4 / 6,8°.

### Second attempt

The table is done: the tips of the grasses are returned to `main`, the root is from the sod; the turf map is motley, shader
added dry and juicy places by the noise of spots; side of the road narrowed and brought to the tone of the road; baldness is smaller, they are smaller and
lighter; grass-bowl. Order of course, with the test:

1. **First attempt** measured. Palette back, but `far` gave 0,83, grass scale — 0,76–0,77. Verification
   part: the frame `walk-mid` with the painted earth instead of layers equaled " was (spread logarithm brightness 0,700
   against 0,723, 18,3° vs. 19,0°), with layers of 0,524 and 9,4°. The reason is still the map of the sod.
2. **One edit on this measurement:** turf map with variation on the size of the beam, softer tone turn on the spots,
   baldland. Map after it 0,124 / 0,373 / 0,682 and 2,3 / 9,6 / 12,7°, mid-color 55,4°
   (painted — 56,0°).
3. **The measurement of the edit showed a miss in brightness:** `meadow-1` — 0,875 from "off" in the fencing 0,90. Reason
   measured: darker only near bands, from the shadow between the blades of 0,74 and a weakened dry tone. Two
   constant returned by measurement (shadow 0,82, dry tone lighter), and only then removed the final frames. It's
   calibration; I'm talking straight about her.
4. **The final shot** — footage, clips, tables below. She didn't change her appearance after.

The diversity of the result "versus" (was light out; "was" - `main` `63f4b83f4`, same test bench):

| Type | first | first attempt | **final** | result, as you can see | sum total + painted earth | summation + broad grass | both |
|---|---|---|---|---|---|---|---|
| `game-verge-along` | 0,90 | 0,90 | **0,91** | 0,97 | 1,00 | 0,93 | 1,00 |
| `walk-mid` | 0,98 | 1,03 | **1,00** | 1,01 | 0,96 | 1,02 | 0,99 |
| `far` | 0,93 | 0,83 | **0,87** | 0,91 | 0,93 | 0,94 | 0,99 |
| `meadow-1` | 0,88 | 0,86 | **0,90** | 0,89 | — | 0,93 | — |
| `meadow-3` | 0,84 | 0,97 | **0,95** | 0,95 | — | 0,95 | — |

 0,8 fence is designed for all types. By scale (the result to "was": brightness and hue at 5 m, at 0,5 m, between
pixel):

| Type | 5 m | 0,5 m | pixel |
|---|---|---|---|
| `game-verge-along` | 0,95 / 1,07 | 0,76 / 0,89 | 0,88 / 0,86 |
| `walk-mid` | 1,07 / 1,04 | 0,92 / 0,96 | 0,91 / 0,86 |
| `far` | 0,81 / 0,86 | 0,94 / 0,87 | 0,86 / 0,87 |
| `meadow-1` | 1,07 / 0,95 | 0,87 / 0,75 | 0,92 / 0,91 |
| `meadow-3` | 1,02 / 0,98 | 0,90 / 0,88 | 0,89 / 0,84 |

The scale of the grass rose from 0,51 to 0,86–0,92. Below 0,8, two separate columns remain: brightness at 0,5 m per
`game-verge-along` (0,76) and hue at 0,5 m by `meadow-1` (0,75).

### Fourth lap

2026-11-15 the user watched three clips and frames of the second move and chose option (b) from the
["What's wrong"](#whats-wrong): mix with a small blade of grass in short areas of the former wide short blades of grass and
tufts. Reason accepted: the eye lacked the shape of a blade of grass, and the measure of diversity does not see it. Same circle, bald.
Land of the roadside by the word of the presenter did not touch: the material of the road itself is the next task.

Purpose of the circle: a short sod from the game camera is read by standing grass, and no blade of grass is read by the wedge; on
for instance, where the second move was worse than "was", "became" no less alive; baldness is a place where the grass thins and the ground is visible.

#### How both halves of the target hold

Half pull in different directions: a wide blade of grass gives standing grass, and it is also a wedge. The wedges of the first inspection were
in two places: at the edge of the track and near the low chamber, where single short blades of grass stand sideways against the background of naked
land. In the depths of a short plot, the same broad blade of grass was read by grass. Hence the rule: ** wide grass
it is only in the company and only over the whole turf; nakedly land squirrel.**

- **What knots are wide.** Short sod with `fine` occupies all nodes of the 4 lattice cm - 625 per m². The knot is wide if
  it would have had its former short blade of grass (about 400 nodes from 625) if it had passed the `broad` share and if its beam had been
  it is far enough from the bare ground. Other nodes (around 225 perm and all cut off) - small, like the second
  the course: small grass from the mixture does not go anywhere.
- **Share.** `broad` — high-frequency; each of them has its own in the (phase of the beam, `Tuft::phase`),
  therefore, at a fraction less than 1, broad blades of grass remain bundles, and do not thin one by one. Selected share of 1: worth all.
- **Stepping away from the border.** The distance is considered from the root of the blade of grass pulled to its bundle to the border with the curb
  or open edge of the meadow: closer to 25 cm wide no, with 70 cm are all (`CoverBroadFrom`, `CoverBroadTo`). Nana
  there is no wide slab and no wide slab.
- **A retreat from baldness.** On the bald, on her thinning sod and 5 cm behind her no wide, with 30 cm further stand all
  (`coverClear`, `CoverClearFrom`, `CoverClearSoft`). A wide blade of grass, under the root of which the sod is not whole, not whole
  put.
- **Between "nothing" and "all" – bundles.** Each beam has its own trait (`Tuft::gate`): the whole beam is worth one
  side. The last wide blades of grass to the bare ground are a bundle, not single wedges.
- **The strip at the open edge** (`edge`, 150) cm wide grass does not shorten or tilt outwards: half below
  she's a wedge. There's just less of them.
- **The type of node does not depend on the distance.** The knot is wide or shallow at any distance: the two types of grass do not change
  places when the camera is going. Behind the ring of small grass (20 m) the sod holds its wide as on `main`.

Code: `graphics/grass/grassplace.cpp` (`buildCell`), numbers – `grasscover.h`, share by default —
`Grass::BroadShare` in `grassparams.h`; test- `broadBlades` in `Jivat/tests/grass_cover_test.cpp`.

#### Testing

Before the full shooting, one sample is taken: the proportions of 40, 70 and 100 % (`JIVAT_GRASS_BROAD`) under the same rule
yard.  3840×540 bands - the bottom middle of the frame, left to "right was" | 40 % | 70 % | 100 %:

| The stripe | What do you see |
|---|---|
| [`probe-game-bare`](shots/probe-game-bare.jpg) | 40 %: rare wide blades of grass stand apart in a small lawn. 70 %: the beams are different, between them more visible land. 100 %: the foreground is closest to "was," standing grass |
| [`probe-game-verge-along`](shots/probe-game-verge-along.jpg) | There are no wedges at the edge of the track at any share: a small blade of grass comes out to the track. At 100 %, the foreground is closest to "there was a" |
| [`probe-bare-low`](shots/probe-bare-low.jpg) | The bald and under the low chamber there are no wedges at any lobe. The foreground at any fraction lower and smaller than "the was"; at 100 % the difference is the smallest |

**Choice — 100 %.** The smaller the share, the more broad grass leaves without neighbors, and grass without neighbors and
 40 % is the most "wedge" option, not the safest. Not the stains of the wedges, but the indentations of the
they're all on the ground, and they're all working the same way. In the set record, the `broad` field is not written: the value of the
the default is the chosen one.

#### Baldness

What has changed in the rule (`grasscover.h`, `grass_cover.glsl`) and in the shader of the earth (`grass_common.glsl`,
`grass_layers.glsl`):

- the turf thins to baldness on 70 cm instead of 30 (`CoverSpotSoft`) and on the way disintegrates: the noise of 45 cm divides it into a baldness
  islands in several beams, the noise of 11 cm - on the bundles in the palm of the hand, the noise of 18 see tears the edge itself. The Earth is visible between the beams
  long before the earth, and the beams are on the earth after it. Number and radius of bald spots former;
- bald ground - in height of the layer: lumps and stones are light (`GrassSpotEarthHigh` 1,34 / 1,33 / 1,30), lowlands deeper
  (`GrassSpotEarthLow` 0,81 / 0,78 / 0,72) and in the shadow (0,62 from layer shading); slow noise ±12 % makes one part
  baldness; normal Earth is steeper 1,7 times.

Measuring on `bare-low`: the brightness of the earth baldness 0,072 with a relative spread 0,81; in the second course, 0,097 and 0,55.
Dernyn near - 0,078, track — 0,065. Baldness is now slightly darker than sod and not one tone.

#### Shooting

Once removed, coded `a99858326`, before merging with `origin/main`; there was no reshoot. Tracing on these footage
it was turned off as if the footage "was" (`main` `63f4b83f4`). Today’s `main` includes default tracing to
RTX;  [`meadow-3-rt`](shots/meadow-3-rt.jpg) pair shows that the land and the border with it are the same. All threes and couples
re-recorded with the final code, three clips re-recorded in the same way (["Footage"](#footage), ["Clips"](#clips)).

The same colored "versus" (was the same as in the second course):

| Type | second-stroke | fourth-round |
|---|---|---|
| `game-verge-along` | 0,91 | 0,93 |
| `walk-mid` | 1,00 | 1,025 |
| `far` | 0,873 | 0,947 |
| `meadow-1` | 0,902 | 0,935 |
| `meadow-3` | 0,953 | 0,96 |

 0,8 fence is designed everywhere. `far` it was not the goal of the circle and did not become smoother: 0,947 vs 0,873.

The brightness of the illuminated meadow land in fractions "of the off":

| Type | was | second-stroke | fourth-round |
|---|---|---|---|
| `meadow-1` | 0,987 | 0,910 | 0,923 |
| `meadow-2` | 1,052 | 1,004 | 1,012 |
| `meadow-3` | 0,964 | 0,955 | 0,956 |
| `meadow-4` | 0,981 | 0,937 | 0,943 |
| `far` | 0,996 | 1,032 | 1,024 |
| `game-turn` | 0,968 | 0,925 | 0,937 |
| `game-bare` | 0,948 | 0,988 | 0,975 |
| `game-short` | 0,984 | 0,994 | 1,007 |
| `feet` | 0,719 | 0,733 | 0,732 |

 0,90–1,10 fence on `meadow-1..3` and `far` is maintained; `meadow-1` — 0,923, higher-order 0,92.

**Grass popping.** Measure - the average absolute difference of the adjacent clip frames on the bottom two-thirds
(640×360, gray:)median/ 95 percentile/largest spike to local median.

| clip | "was" | second-stroke | fourth-round |
|---|---|---|---|
| `meadow-walk` | 8,64 / 9,72 / 1,89 | 7,43 / 8,68 / 1,82 | 7,79 / 8,80 / 1,92 |
| `meadow-turn` | 18,12 / 20,74 / 1,58 | 15,98 / 18,44 / 1,48 | 16,43 / 18,41 / 1,65 |
| `meadow-verge` | 16,20 / 17,89 / 1,96 | 14,22 / 15,85 / 3,80 | 14,51 / 16,25 / 3,83 |

There are only two bursts: the 16 frame (camera moves) and the 270–283 frames (camera stops) in all three versions,
including "was". The popping of grasses where both species thin out, the measure does not find, and there is no eye on the clips.

**Draws at the entrance to new cells.** `perf.sh meadow`, frame time: branch with grass - 99 percentile 9,6–10,9 ms
(two runs: 10,8 / 10,5 / 10,3 / 10,2 and 10,6 / 10,9 / 9,6 / 9,9); same binary with the grass off —
10,1–10,9 ms. The highest frame of 11,7–12,4 ms in the first run and 17,7–21,5 ms in the second, with one frame of 40,9 ms per run
pass - single frames about 40 ms test bench gave before, with any set.

#### What is seen against "was"

First, the gaming camera. "The wedge" is at the rut edge and under a low camera.

| Footage or clip | Short sod | Cligna | Baldness | Against "was" |
|---|---|---|---|---|
| `game-bare` | grass-foreground; at 10–20 m beams are calmer in tone, the meadow is greener | no | plough-burrow pointless | foreground is also, the middle is a little smoother, baldness is better |
| `game-short` | grass-street | no | brown accent | equally |
| `game-turn` | the left is the grass, the right is the tallest | no | — | equally |
| `game-verge-along` | front-ground - standing grass | no rut | — | the border is better, the foreground is also |
| `game-verge-across` | grass-bow;  10–20 m calmer in tone | no rut | brown accent | the border is better, the middle is a little smoother |
| `meadow-1` | left standing grass, on 10–20 m calmer | no | — | on the left, slightly flatter in the distance, on the right, the border is better |
| `meadow-2` | grass-bow | no | — | equally; the land of the roadside is a flat brown-gray strip |
| `meadow-3` | left-grass | rutless | — | on the left, same, the border is better |
| `meadow-4` | right-hand half is calmer in tone; flat-foot | no | — | flatter |
| `far` | circle; variegation 0,947 | — | — | not much more than the second move, close "to the" |
| `feet` | as in the second move: thin blades of grass, the earth is not blurred tiles | no | — | better |
| `bare-low` |  80 cm standing grass; strip 1–1,5 I'm flatter | no low-camera | land with relief, the top breaks into bundles; bottom-left edge still visible | so is the turf, the rut is smoother; the baldness is better than the second move, the edge does not reach |
| `eve-pair` | green and straw grasses next to the sun | no | — | better |
| `night-2-pair` | the meadow is dark, nothing glows | — | — | equally |
| `meadow-walk` | grass-left; about 8 second, the track is flatter | no; no jumping | — | also, the rut is a little smoother |
| `meadow-turn` | short-site; about the 3 second of the foreground blade of grass is smaller and less frequent than "the was" | no; no jumping | plateless | shorter area almost the same, tall grass the same, border better |
| `meadow-verge` | flattener; about 7 second, the land of the curb is a flat strip | no rut; no jumping | — | border is better, the lane at the track is smoother |

What is missing before "was" - four things, all in ["What's wrong"](#whats-wrong).

#### The price of the fourth round

**I stopped before shooting** (price of the)selected share: the same `a99858326` binary, grass with a set `meadow-ground-1`
against the grass off with the old set, both without trace; frame GPU, median, ms:

| Type | grass. | grass and new earth, two runs | supplement |
|---|---|---|---|
| 1 | 2,990 | 3,615; 3,624 | **+0,63** |
| 2 | 3,162 | 3,832; 3,853 | **+0,69** |
| 3, `far` | 3,066 | 4,043; 4,052 | **+0,99** |
| 4, passageway | 3,043 | 3,809; 3,804 | **+0,76** |

Under the 1,5 ms fence on each view; worst — `far`. This is a comparison inside the branch, not with `main`, and the final result is a
the price below is more expensive: judge by it.

**Amendment of method.** The measurement test bench on Ryzen to 2026-11-15 was one for all sessions: `scripts/perf.sh` flooded
the source codes were then shared in a folder and collected there, and `NO_BUILD=1` ran what was collected last, no matter whose file it was
([#1361](https://github.com/kaifaty/GothicAI/issues/1361)). What happened:

- in the ["Prices"](#cost) table of the second move, the second number in the cells "`main`, grass off" is not `main`, but a binary
  branch with grass off (start with `NO_BUILD=1` immediately after branch assembly). The first number is the real number `main`;
- three runs of this circle measured the assembly of another session and discarded; another one didn't start until the test bench
  reassemble;
- one run of the "`main`"of this circle (3,248 / 3,668 / 3,950 / 4,258) was used on `main` `ccd769412`, where the tracing is
  it is already on by default, so it came out more expensive than a branch without it. It's not noise.

**Final measurement** — on your task booth: your source code and your assembly on each side of the task folder, those
the same entry points `__build` and `__run` of the `scripts/perf.sh` script through the queue, each run recorded control
binary. Branch post-merger vs `origin/main` `4c8b860cf`, both sides with default tracing
 `main` (on the RTX test bench it is included) and both with `JIVAT_RT=0`.

With default tracing (in the game log of both sides - `render: ray tracing on`), frame GPU, median, MS;
`main` and the branch went interspersed:

| Type | `main`, grass off, two runs | branch, new earth, two runs | supplement | branch, `grass=1` | branch, old set | branch, grass out. |
|---|---|---|---|---|---|---|
| 1 | 3,530; 3,578 | 4,687; 4,701 | **+1,14** | 4,393 (+0,84) | 4,557 | 3,516 |
| 2 | 3,961; 4,059 | 5,120; 5,130 | **+1,12** | 4,927 (+0,92) | 4,977 | 3,988 |
| 3, `far` | 4,413; 4,505 | 5,397; 5,566 | **+1,02** | 5,189 (+0,73) | 5,392 | 4,396 |
| 4, passageway | 4,774; 4,805 | 5,787; 5,840 | **+1,02** | 5,484 (+0,69) | 5,611 | 4,766 |

With `JIVAT_RT=0` on both sides in (the journal — `ray tracing off - JIVAT_RT=0`):

| Type | `main`, grass off, two runs | branch, new earth, three runs | supplement |
|---|---|---|---|
| 1 | 2,969; 3,056 | 3,891; 3,920; 3,892 | **+0,89** |
| 2 | 2,943; 3,067 | 4,109; 4,135; 4,069 | **+1,10** |
| 3, `far` | 3,049; 3,037 | 4,403; 4,481; 4,266 | **+1,34** |
| 4, passageway | 2,988; 2,935 | 4,159; 4,181; 4,030 | **+1,16** |

The increase is the difference in averages. What does this mean:

- ** 1,5 ms fence is kept on each form in both modes.** Like `scripts/perf.sh meadow` is in the test environment
  today (trace included), worst kind - first, +1,14 ms, `far` — +1,02. Without trace, the worst — `far`:
  +1,34 ms on average, and in the worst of the three runs of +1,44 - the stock there is 0,06–0,23 ms, that is, on the verge of;
- `grass=1` cheaper than `grass=2` at 0,29–0,35 ms;
- branch with the grass turned off - from −0,06 to −0,02 ms to `main`: the frame without the grass did not rise in price;
- a new land with a fourth circle on 0,09–0,20 ms is more expensive than the old set on the same branch (in the second course was
  cheaper on 0,02–0,14): this is the price of wide grasses returned to the short sod next to small ones;
- there are no jerks when entering new cells: 99 percentile of the 9,5–11,6 ms frame on `main` and 9,4–11,6 on the branch; largest
  frame 10–22 ms, single frames 40–44 ms on the aisle are in four runs out of thirteen, with any set of, —
  it's a test bench, as before.

**Measurement before shooting came out cheaper than the final, and it's not code.** The morning measurement on the common test bench gave the same branch without
trace 0,27–0,39 ms is cheaper ms (3,62 / 3,84 / 4,05 / 3,81 against 3,90 / 4,10 / 4,38 / 4,12). Verified:
the same number of grasses in the frame ( `grass_stats` counters coincide to a piece); the merger with `main` does not affect the
G-buffer, no grass; a binary before the merger (`a99858326`), assembled and launched on its test bench after the final
the 3,865 / 4,067 / 4,302 / 4,108 was given by the run, the same as the branch after the merger. So the difference is between the two
time-to-day, not between code versions; along the aisles it is smeared (G buffer +0,07–0,10 ms, the rest on hundredths), one
I didn't find any reason in her. The frame without grass did not move (about 3,0 ms and morning and afternoon). Fence
I'm going to judge by the final, more expensive metric; "0,51 ms on `far`"can not be considered from the morning table.

**Second merger with `main`** (`270dfe570`, post-measurement). `main` he brought the windows that were lit up in the evening and took
the same bit of bucket as the meadow land: `BK_WINDOW` and `BK_GROUND` were both `0x20000`. The land and strip moved to
`0x40000` and `0x80000`; window numbers and grass band numbers lie in the same bucket field, so the record with `verge` and
`window` together rejected (case in test). The view hasn't changed. Checked on leaked code:

-  `JIVAT_RT=0` variegated test bench against shot frames of the fourth circle, five types: average difference 0,61–1,30
  from 255, with a sign - no more 0,014. Two runs of the same code diverge on 0,64–1,29 (TAA jitter phase), then
  I've got the same shots;
- price, one pair via `scripts/perf.sh meadow` (test bench already with its assembly on checkout), trace on the
  default: `main` without grass 3,642 / 4,055 / 4,347 / 4,724, branch with new earth 4,478 / 4,926 / 5,315 / 5,691 —
  supplement **+0,84 / +0,87 / +0,97 / +0,97 ms**; 99-the percentile of the frame 9,3–11,0 and 9,1–10,3 ms. No traces
  after the second merger, no remeasuring.

### Tone and palette

Average linear brightness of illuminated meadow land on one mask per view, in fractions "of off"
(`scripts/grass_look.py tone`); and the variegated to "was" is the same as the tables above. "Became" is the fourth
circle:

| Type | was | first | second-stroke | became | scattering, second move | it's a bit of a mix |
|---|---|---|---|---|---|---|
| `meadow-1` | 0,987 | 0,920 | 0,910 | 0,923 | 0,90 | 0,935 |
| `meadow-2` | 1,052 | 1,008 | 1,004 | 1,012 | — | — |
| `meadow-3` | 0,964 | 0,979 | 0,955 | 0,956 | 0,95 | 0,96 |
| `meadow-4` | 0,981 | 0,950 | 0,937 | 0,943 | — | — |
| `far` | 0,996 | 1,025 | 1,032 | 1,024 | 0,87 | 0,947 |
| `game-turn` | 0,968 | 0,947 | 0,925 | 0,937 | — | — |
| `game-bare` | 0,948 | 0,911 | 0,988 | 0,975 | — | — |
| `game-short` | 0,984 | 0,969 | 0,994 | 1,007 | — | — |
| `feet` | 0,719 | 0,805 | 0,733 | 0,732 | — | — |
| `game-verge-along` | — | — | — | — | 0,91 | 0,93 |
| `walk-mid` | — | — | — | — | 1,00 | 1,025 |

 0,90–1,10 fence on `meadow-1..3` and `far` is maintained; `meadow-1` — 0,923 (in the second course of 0,910, the
edge). Shade and saturation of the mask - measurement of the second move, in the fourth round were not recalculated: hue
" 53,0–55,1°"turned off," 55,8–61,3° was turned off, 57,1–63,1° second move was greener on 2° "; saturation
"switched"off: "was" 1,084–1,152, second move 1,06–1,194.

**Sidebar** ( `meadow-3` view, paint frame: average)brightness of the ground by the side of 0,0677 vs. 0,0722 y
the road is near 0,94, within the 10 %. Median - 0,0650 and 0,0600 (1,08). But the brightest 60 %
pixels – 0,0817 vs. 0,1015 (0,80): the road has light cracked spots, the flat ground has the side of their side
no.

### What hasn't changed

Measurements of sets without new fields, switch and road behind the lane - second move; in the fourth round, they're not
flip-over. New `broad` field without `fine` doesn't change a single blade of grass - it holds the test (`broadBlades`). Pair
tracing re-removed by the final code.

- **Sets without new fields.** Branch on old `meadow-grass-1` set vs `main`, calm, five kinds: average
   0,09–1,6 mask difference from 255, with no more than a sign +0,025; the two branches of the line diverge 0,64–1,29
  (jittery TAA). With the run "was" shot in the same phase, `meadow-1` and `meadow-3` matched bits to bit
  (biggest difference 0–1).
- **Disable switch.** `JIVAT_GRASS=0`, branch with a new set against `main`, `meadow-1..4`: by pixel 0,36–0,59 from
  255, block-by-block 16 px — 0,042–0,057.
- **Lane by lane.** View `meadow-3`, 211 530 pixels of the road further away (5,7 % of the frame): set with `verge` vs
  without it - the average difference of 0,024 from 255 in one phase of jitter (0,026 % of pixels greater than 8, the largest 30) and
  0,381 run-around; junction run-off — 0,372. The difference in the lane itself 16,8.
- **Tracing.**  [`JIVAT_RT=0 | 1`](shots/meadow-3-rt.jpg) pair on `meadow-3`: land and border are the same;
  traced shadow slightly darkens the trees.

### Cost

Table of second move; fourth-round measurement — [below the section about him](#the-price-of-the-fourth-round).
`scripts/perf.sh meadow`, frame GPU, median, ms; `main` — `63f4b83f4`. **Amendment:** in the column "`main`, grass
Off" the first number is real `main`, the second is a branch binary with the grass off: run from `NO_BUILD=1` to
the last thing that is collected is the one that is collected ([#1361](https://github.com/kaifaty/GothicAI/issues/1361)).
Addition against the first number - +0,84, +1,04, +1,12 and +1,02 ms: the conclusion about the fence is the same.

| Type | `main`, grass. | branch, new earth | supplement | branch, `grass=1` | branch, old set | branch, grass out. |
|---|---|---|---|---|---|---|
| 1 | 2,874; 2,997 | 3,671; 3,758 | **+0,78** | 3,480 (+0,55) | 3,765 | 2,851 |
| 2 | 2,920; 2,954 | 3,907; 4,005 | **+1,02** | 3,765 (+0,83) | 4,052 | 2,853 |
| 3, `far` | 3,021; 3,048 | 4,057; 4,231 | **+1,11** | 3,963 (+0,93) | 4,287 | 3,206 |
| 4, passageway | 2,935; 2,928 | 3,866; 4,039 | **+1,02** | 3,843 (+0,91) | 3,972 | 3,059 |

 1,5 ms fence is sustained on each type, the worst — `far`. `grass=1` cheaper `grass=2`. Branch off
grass - from −0,08 to +0,17 ms to `main`. A new land with small grass is no more expensive than the old set on this (branch
−0,14 before −0,02 ms).

There are no jerks when entering new cells: 99 percentile of the 9,5–11,1 ms frame on `main` without grass and 9,3–10,4 on the branch with a branch with a branch
grass. Single frames 43–44 ms on the aisle is with a new set, and with the old - it's a test bench, as before; in
other types of the highest frame 16–21 ms.

Memory: two layers of `meadow_sward` (4 m) and `meadow_earth` (2 m) three DDS (`albedo` DXT1, `normal` DXT5, `orm` DXT1 with all mips):
- `1024 px`: 2,67 MB (2,80 MB) per layer → **5,33 MiB** (5,59 MB) per pair;
- **`2048 px` (chosen)**: 10,67 MB (11,19 MB) per layer → **21,33 MiB** (22,37 MB) per pair;
- `4096 px`: 42,67 MB (44,74 MB) per layer → **85,33 MiB** (89,48 MB) per pair (one turf 4096 + earth 2048 — 53,33 MiB / 55,92 MB).

**Layer size check 1024 / 2048 / 4096 px (2026-11-30, [#1410](https://github.com/kaifaty/GothicAI/issues/1410) closed closed).**
Three runs on Ryzen (RTX 3080, 2560×1440, `cloth wind calm`,  `main` `19211d913` assembly) with 1024, 2048 and 4096 px,  1:1 (`720×540` px without scaling):

| Species (Crop 1:1) | 1024 ↔ 2048 (pp. / >10) | 2048 ↔ 4096 (pp. / >10) | Sharpness (Laplacian RMS): 1k / 2k / 4k | Conclusion |
|---|---|---|---|---|
| `feet` (foot) | 11,63 / 47,1 % | 2,01 / 1,8 % | 26,71 / 43,21 / 43,98 | `1024` smears; `2048`  `4096` is virtually indistinguishable (+1,8 % sharpness per ×4 memory) |
| `bare-low` (baldness, 80 cm) | 6,97 / 21,6 % | 3,57 / 5,3 % | 48,38 / 48,73 / 49,74 | `1024` softer on the clumps of earth and edge; `2048` (1 mm/texel) indistinguishable from `4096` |
| `game-short` (play-camera) | 4,92 / 12,8 % | 3,25 / 5,7 % | 41,17 / 41,32 / 39,97 | `2048` and `4096` indistinguishable; `1024` slightly softer on the bald |

Selected size **`2048 px` confirmed** - it covers both the gaming camera and close-ups of `feet`/`bare-low` without extra +64 MBI for the game `4096 px`.

![ 1:1 feet: 1024, 2048 and QQ 4096 px](shots/sizes-feet.jpg)
![ 1:1 bare-low: 1024, 2048 and QQ 4096 px](shots/sizes-bare-low.jpg)
![ 1:1 game-short: 1024, 2048 and QQ 4096 px](shots/sizes-game-short.jpg)

Buffers of grass grasses former: 18,7–20,9 MB.

### Footage

Three 3840×720: left "off", in the middle "was", right "became" - the final code of the fourth round. Signatures
no pictures. The last column is the direct answer: "became" better "was" the same or worse. First, the game footage
camera. The short turf, wedges and baldness are in ["What is seen against was“"](#what-is-seen-against-was).

| Frame | What do you see | Against "was" |
|---|---|---|
| [`game-verge-along`](shots/game-verge-along.jpg) | Palette yellow-green with straw, curb with grass tongues, tall grass alive. The short sod in the foreground is the standing grass; there are no wedges at the rut | the border is better, the foreground is also |
| [`game-verge-across`](shots/game-verge-across.jpg) | Same thing across the track: there is no straight line, languages come on the road. At 10–20 m, the beams are calmer in tone; baldness – a small brown accent without a contour | the border is better, the middle is a little smoother |
| [`game-short`](shots/game-short.jpg) | Tall grass on the sides, short sod in the middle stands; no wedges, baldness - brown accent | equally |
| [`game-bare`](shots/game-bare.jpg) | Foreground is standing grass. On 10–20 m the meadow is calmer and greener than "it was". Baldness is not a plate or a spot with a contour | foreground is also, the middle is a little smoother, baldness is better |
| [`game-turn`](shots/game-turn.jpg) | Right tall grass, alive; left-handed | equally |
| [`meadow-1`](shots/meadow-1.jpg) | On the left is a short plot of standing grass, in the distance calmer in tone; on the right, the high grass was; tongues and roadside | on the left, slightly flatter in the distance, on the right, the border is better |
| [`meadow-2`](shots/meadow-2.jpg) | Tall grass in place. The strip of land on the left is flat brown-gray, darker than the light road | equally; darker-road |
| [`meadow-3`](shots/meadow-3.jpg) | There is no straight line on the ribs of the net, on the left there is a short sod. Rump 30–40 cm on both sides of the track - flat strip of land | on the left, same, the border is better |
| [`meadow-4`](shots/meadow-4.jpg) | Under the tree: grass and shadows in place; the right half is calmer in tone, the stripe at the track is smoother | flatter |
| [`far`](shots/far.jpg) | No tiles and rings.  0,947 from "was" (second move — 0,873) | near- " |
| [`feet`](shots/feet.jpg) | Small sod on top - thin blades of grass, not wool; ground underfoot not blurred painted tiles | better |
| [`bare-low`](shots/bare-low.jpg) | With 80 cm short sod stands, no wedges; the 1–1,5 m lane at the track was "smoother". Bald - warm brown earth with relief, from above the sod breaks down to her into bundles; the bottom left is still pretty clear | so is the turf, the rut is smoother; the baldness is better than the second move, the edge does not reach |
| [`eve-pair`](shots/eve-pair.jpg) | Couple "was \| became," 19:30 vs. sun: in tall grass green and straw blades of grass next | better |
| [`night-2-pair`](shots/night-2-pair.jpg) | Couple, 00:30: the meadow is dark, nothing glows | equally |
| [`meadow-3-rt`](shots/meadow-3-rt.jpg) |  `JIVAT_RT=0 \| 1` pair: there is no difference on the ground and border | — |
| [`meadow-2-ground`](shots/meadow-2-ground.jpg) | Couple: `main` without grass \| branch with `JIVAT_GRASS=ground`. Dorny without grasses mottled at 0,3–1 m, no tiles; flat-road borough-gray | — |
| [`probe-game-bare`](shots/probe-game-bare.jpg), [`probe-game-verge-along`](shots/probe-game-verge-along.jpg), [`probe-bare-low`](shots/probe-bare-low.jpg) |  3840×540 sample strips: "was" \| share of wide grass grass 40 % \| 70 % \| 100 % (["Testing"](#testing)) | — |

### Clips

`~/.local/share/gothic-ai/remaster/landscape-meadow-ground/`, 3840×1080, left "was,"right "was"; re-recorded
the fourth round of the same course:

| clip | Length, size | What do you see | Against "was" |
|---|---|---|---|
| `meadow-walk.mp4` | 12,0 s, 21,7 MiB | Routing with a gaming camera. The grass to the left of the rut is a standing grass. There is no flickering, thinning strips and popping grasses, new cells enter without a jerk. About the 8 second, the track strip is smoother than "the was" | also, the rut is a little smoother |
| `meadow-turn.mp4` | 12,3 s, 20,8 MiB | Full circle. There are no flat plates, a short plot is worth. About the 3 second of the foreground blade of grass is smaller and less frequent than "the was"; near 8-th you can see the flat brown-gray ground of the curb | shorter area almost the same, tall grass the same, border better |
| `meadow-verge.mp4` | 10,5 s, 19,0 MiB | Pass along the rut edge from a low camera. The border does not go along the ribs of the grid, there are no wedges at the edge. The right side of the track was more "flat"; about 7 second, the land of the curb is a flat strip | border is better, the lane at the track is smoother |

### What's wrong

The goal of the fourth circle is a short sod from the game camera stands, there are no wedges, "it" became no less alive than "it was",
on the views where the second move was worse, - achieved by short sod and wedges. I say it clearly where before "was" not
stretched. The shooting was one, reshoots and new edits of the kind there is no.

1. **At 10–20 m, the shorter section was "calmer".** Types: middle `game-bare` and `game-verge-across`, left
   `meadow-1`, right-half `meadow-4`. The beams there diverge less in tone, the meadow is greener and smoother. Reason —
   the second move palette: the grass root takes the color of the sod underneath, and the broad grass no longer carries its
   stain. The colorfulness of this is weak (0,93–0,96 from "was").
2. **The 1–1,5 m band along the track was "smoother".** Views: `bare-low`, `meadow-4`, clip `meadow-walk` near 8
   seconds, right side of the clip `meadow-verge`. This is the price for the absence of wedges: small land comes out to the bare ground
   grass, wide end in bundles in 25–70 cm from the border. Close to low camera (`meadow-turn` around 3-th
   b) foreground blades are smaller and less frequent than "was".
3. **Lower left edge of baldness with 80 cm still distinguishable** (`bare-low`): from above the sod breaks down into bundles, from below
   left-hand. No gaming camera (`game-bare`, `game-short`, `game-verge-across`).
4. **The sidewalk needs the material of the road itself.** Land of the roadside - a smooth brown-gray strip darker than a light road
   (`meadow-2`, `meadow-2-ground`, clips `meadow-turn` near 8- One second and `meadow-verge` near 7-Ye)
   the painted road has bright cracked spots, there are no roadsides near the ground (light 60 % of pixels - 0,80 from the side of the road
   roads). According to the leader in this circle, it is left as it is: the material of the road is the next task.
   With 2026-11-17, it's made in a draft kit: [yard-way](../2026-11-15-meadow-road/README.md#outcome).

What's gone with the fourth round: the short sod is no longer the lawn; the baldness is no longer a flat olive-gray playground;
`far` — 0,947 instead 0,87; brightness `meadow-1` — 0,923 instead 0,910.

Measure and eye still diverge: the diversity does not see the shape of a blade of grass. In the second phase, she gave 0,90–1,00 at the
lawn on the frame, so the short sod in this circle was judged with the eye from the game camera, and the measure remained
fence.

**Debts** (cut corners, issues with tag `долг`):

- [#1409](https://github.com/kaifaty/GothicAI/issues/1409) — the land of the meadow was not tested in the game on Metal: assemblies and
   Mac game in the task is prohibited. Repaid 2026-11-15 by leading — ["Acceptance"](#reception-and-work-content);
- [#1410](https://github.com/kaifaty/GothicAI/issues/1410) —  2048 px layer size selected by count, frames with other
  sizeless.  2026-11-30: three crops 1024 / 2048 / 4096 px on `feet`, `bare-low`, `game-short` (and `track-low`/`track-along` road) confirmed `2048 px` - cm. ["Cost"](#the-price-of-the-fourth-round);
- [#1411](https://github.com/kaifaty/GothicAI/issues/1411) — the rule of coverage is written twice, in
  `grasscover.cpp` and in `grass_cover.glsl`, and holding in step with your hands;
- [#1361](https://github.com/kaifaty/GothicAI/issues/1361) (not this problem, but hit it. -) General test bench of measurements:
  run could measure someone else's assembly ([correction](#the-price-of-the-fourth-round)). Closed in `main` 2026-11-15:
  each checkout has its own assembly and verification of the source print.

The fact that the new earth is drawn only in the bindless-path is a feature frame, not a duty (["Limitations"](#limitations)).

**First move, for history.** He built an engine and cured four defects, but reduced the color of the blades to the color of the turf
for the purpose E (the shade of grass and earth diverged to 0,3–0,7° instead of 6–7°), and the map of the turf was flat. The meadow became
monochromatic olive lawn, the strip near the road is brown border (0,85 of the brightness of the road), bald spots are brown spots
darker than the meadow by a third, the small grass on top was read with wool. The leading view did not take, the goal E removed and set the second move.

**Second move, for history.** He returned the palette and cured the border and the stains, but a third of the meadow has a small blade of grass
replaced the wide: the short sod was read by a flat low lawn (`game-bare`, `bare-low`, left part
`meadow-1` and `meadow-3`, clips `meadow-walk` and `meadow-verge`), bald with 80 cm - flat olive-gray area
with a clear edge (brightness 0,097, scattering 0,55), `far` — 0,87. As the rest was, I gave a layer of sod, across the eye —
grass blade shape: the frame "total + wide blades of grass" was read standing grass. The user chose to mix the wide
grass-plum — ["Fourth lap"](#fourth-lap).

### Checks

- `gothic-grass-test` — 17 529 582  `gothic-material-texture-test` — 821 599 (second move number):
  coverage rule on the processor (writing the rule in the GLSL test does not read the rule —
  [#1411](https://github.com/kaifaty/GothicAI/issues/1411)), border segments, rare blades of grass on bald spots, wide
  grass grass short sod (`broadBlades`), `ground`, `verge`, `grass.fine`, `grass.broad` records and their failures
  (`Jivat/tests/grass_cover_test.cpp`, `grass_test.cpp`, `material_texture_test.cpp`). Both of them have been in the final code since the first launch; editing `gothic-grass-test`
  passed from fifth.
- Eight shader options are coming together `glslangValidator`.
- `scripts/island.sh` —  0: 900 frames, no forbidden paths.
- Fourth circle: three lobes of a broad blade of grass (40, 70, 100) per cent `game-bare`, `game-verge-along` and
  `bare-low`; one-off grass-board; colour-board; trace pairs (`JIVAT_RT=0` and `1`) and land
  grassless; `perf.sh meadow` before the shooting and the final on his test bench of the task. There was no reshoot.
- Fourth round, tests: `gothic-grass-test` — 21 324 509 checks, `gothic-material-texture-test` — 821 611,
  code after first merging with `main`, both from first running (`MAC_BUILD=0`, build and run on the Ryzen). After
  second merger (windows `main`): `gothic-grass-test` — 21 324 509, `gothic-material-texture-test` — 821 471,
  `gothic-window-glow-test` — 19 339, all from first launch. Shaders of the circle assembled by `glslangValidator` on the merged
  code. The world loading did not change – `scripts/island.sh` did not start in this circle.
- Disorder, one: 2026-11-15 `scripts/perf.sh meadow` once launched for `main` without
  `BENCH_HOST=ryzen`. By default, the script runs on this machine, so it assembled the engine and about three minutes
  he was playing Mac (`main`, `JIVAT_GRASS=0`), although assembling and playing Mac are prohibited. Result
  discarded and not included in any table, the build folder is deleted, run is repeated on Ryzen. New ground on Metal
  this launch was not checked - [#1409](https://github.com/kaifaty/GothicAI/issues/1409) remains.
- Shooting the second move: test bench of parts on `1a9e32c0d`; first attempt; fixing (blindness miss); bottom-up
  variegated twice, meadow test bench, parts test bench, trace samples, earth without grasses and switch, variegated with
  with wide blades of grass, the branch on the old set twice, "was" on `main` the same test bench; `perf.sh meadow` — seven
   `main` and branch runs.

### Limitations

- **Without bindless, the land remains the same.** Boundary layers and buffers are only bound in the bindless path. Coded
  (`Shaders::hasBindless`, `shaders.cpp`) it is turned on when the device gives a heterogeneous indexation and not less
  65 000 textures and buffers in set. On Vulkan, this is `runtimeDescriptorArray`, a heterogeneous indexation of arrays
  textures and buffers, post-binding update and update-after-bind limit from 65 000 (`vdevice.cpp`); debugging
   `-bl 0` key switches off path manually. The Mac build is not through MoltenVK, but through its own Metal backend
  Tempest (`TEMPEST_BUILD_METAL`):  bindless is available on Metal 3 devices with argument buffers
   2 (`mtdevice.mm`) – coded as Apple Silicon, and new ground there should be drawn. No launch on Mac
  untested;  2026-11-15 tester on M1 Pro: layers drawn
  (["Acceptance"](#reception-and-work-content),  [#1409](https://github.com/kaifaty/GothicAI/issues/1409) debt closed). I consider the bindless path to be a framework
  feature, not debt: without it, the meadow paints the former painted land `main`, nothing breaks; target-machine —
  video card from 16 GB - always goes this way, it is also needed by default tracing.
- **A wide blade of grass does not reach the bare ground.** `broad` it only works with `fine`: there are no broad grasses
  on the side of the road, closer to 25 cm to the border and the open edge, on the baldness and its thinning sod.  1–1,5 m band along the track
  so it's more flat than the rest of the meadow.
- The strip on the road is not wider than 175 cm from the rib; `reach` to 120 cm, `margin` to 100 cm.
- **Land strips and notches depend on road record.** The road with the `track` field on the lane lies its loose layer,
  not grassland; with `ground.border`, the same layer lies in the meadow's notches near the border (up to 55 cm from the rib). Without them
  fields as described here ([yard-way](../2026-11-15-meadow-road/README.md#outcome)).
- The layers lie only under the texture with grass and on the road lane with `verge`;  `projection` and `foliage` are not combined,
  `verge` —  `window` ( `main` windows, one place of numbers in the bucket record).
- The grass still doesn't cast shadows, traces and GI don't see it.
-  `meadow-ground-1` set remains a draft of the shooting; in the working contents of meadows with 2026-11-15, set `working-19`
  (["Acceptance"](#reception-and-work-content)).

## What we treat

Grass in a meadow by a tavern stands on flat painted 2002 earth of the year. Hence four defects with one cause:

1. bald spots - flat plates in 2–3 m (`meadow-turn`, `game-bare`);
2. boundary with the road `PATH_06` - a straight line along the edges of the grid (`meadow-3`), the grass ends on it;
3. short grass (9–13 cm with a width of 1,3–2,95 cm) at the track and from a low camera is read by wide wedges;
4. grass on 4–6° is greener and 13–17 % saturated with the ground below.

 **And**: The land of the meadow became material; **B** — baldness; **V** — meadow meets the road softly;
**G** — corn-grass; **D** — palette. Frame: Pilot rectangle (pieces `4_-2`…`7_1`), set
`meadow-ground-1` in staging, the working content is not touched.

## Major finds

- **The straight line by the road is not just the edge of the net.** `NW_NATURE_PATH_06` — texture tape: `u` goes across the road,
  `v` along. The edge between the meadow and the road lies on `u = 0` and `u = 1`, and the first 0,35–0,5 m are road on either side —
  *painted* ribbon-grass. The real blades of grass and the shaded ground beneath them end on the edge, then goes on
  flat, painted grass, then painted earth. So, the seam cannot be removed without closing the painted side of the road
  triangular.
- **The net is too big to be by the wayside.** Meadow border edges - road: median 4,85 m; cross-road
  borders on 3,5 m, meadows on 2,8 m. The side of the width of 0,5–1 m weights in the tops does not work out.
- **The earth's shader knows spots and bald spots, but does not know the distance to the edge.** He only knows the placement of grass on the
  processor. Information about the neighboring material is when loading the piece, but now thrown away.
- **Bald is flat because it is the same painted texture multiplied by color**, and its contour is a circle with
  noise ±20 cm.

## 1. Real-world appearance

Numbers below - from memory, nothing was taken over the network in this process. There was nothing to check them out on that; they ask
order of magnitude, not accuracy.

**Grazing dry meadow at the end of summer.**

- Escorted sod 3–8 cm, uneaten heaps 10–25 cm and above. Our spots are already arranged this way: 30 % of the area —
  short sod, 12 % - heaps.
- Leaf width: oatmeal 0,5–1 mm, mint and ryegras 2–4 mm, hedgehog 4–10 mm. Short grass is a sheet of 1–4 mm with
  height 5–10 cm, height to width ratio 20–50. We have 9–13 cm at 1,6–2,4 cm: ratio 5. From here.
- Shoots in grazing sod 5–20 thousand per m². Geometry doesn't draw it: density gives a layer under grass grasses.
- Bedding (mulk): 0,5–2 cm dry stems and leaves; stems 2–10 cm long, 1–2 mm thick, straw.
  From above, between the blades of grass, it is visible, not the soil.
- Bare soil - 2–10 % of the area: trampled places, wormholes 30–50 cm, washed out. The stained edge, the edges are separate
   5–15 cm through 10–30 cm, sod hangs above the ground with a step 1–3 cm.
- Stones in meadow soil: gravel 2–20 mm, pebbles 2–6 sm 5–20 piece m², rock 8–15 cm - less than one per m².
  Drown half and deep.

**traverse.**

- The track of the cart is about 1,4–1,5 m between the wheels; each furrow 20–40 cm wide and 3–10 cm deep; comb
  mid- 60–90 cm, often with low grass. The entire 2,2–3 m road. We have a grid of 3,8 m, of which land is about 3 m.
- Rump - band 30–80 cm, where the sod thins and mills to 2–6 cm.  5–20 cm bundles enter the road
  20–50 tongue-in-mouth; edge wavy, wavelength 0,5–3 m. No grass on the furrow.

**Colour.** Dry soil in linear light 0,10–0,25, dry grass 0,20–0,35, green 0,08–0,15. Game land is darker:
grassland texture on average 0,08. We take the tone from play (the fence of goal D), not from life.

## 2. How others do it and where are the traps

Support - [earth-stuff](../2026-11-12-world-detail/research/terrain_materials.md): there are sources
marked as read, retold by search or taken from memory. New in this section - from memory and not
tested.

- **Mixing layers by height.** The weight of the layer is folded with its height and take the upper one with a narrow transition strip:
  grass stays on the hills, the ground fills the troughs. Pitfalls:
  - the heights of different layers are incomparable without their scale and shift on the layer;
  - the swelling of the silk is a straight line;
  - a hard threshold ripples close if the bandwidth is less than a pixel.
- **The boundary detail does not give the resolution of the weights.** In Unreal, the weight of the layer is one texel per 0,5–2 m, in Call of Duty
  (Etienne, 2023, read in the study) - index of material at the top of the landscape grid. Lace on the edge gives
  layer height and doorstep noise. The conclusion for us: the border is quite rough, but smooth value is "the edge far away?".
- **Sudden transitions of materials**  Call of Duty was first closed with hand-held transition materials expensively (expensive
  memory), then - a couple of materials with a threshold on the manifestation map, more expensive only in the transition lane.
- **Repeat the tile in the distance.** Receptions: second sample on a reduced scale with distance transition; low-frequency
  paint-painting; cell-turning; hexagonal styling (three samples, loses color contrast). Pitfalls:
  - paint with a sweep greater than ±15 % is read by spots of dirt;
  - distant sample turns a recognizable detail (stem, stone) into a giant - the far layer should be without
    major.
- **Side of the trail.** The road is laid with a splice or decal: the weight of the layer falls from the axis, the density and height of the grass go for the
  weight. Pitfalls:
  - the noiseless weight threshold gives a second straight line parallel to the road;
  - grassrooted at the edge hangs over the rut;
  - grass-colour. It is treated by the fact that the blade of grass takes the color of the earth under the root (in Unreal - from the root
    virtual-texture). We have the root already takes the color of the earth, the multipliers of the tip diverge.
- **Small grass.** In Ghost of Tsushima, a blade of grass is a curve with the number of vertices removed, there are fewer blades of grass in the distance and they are
  wider, then the grass passes into the texture of the earth (from memory). The fine geometry of the pixel is already flickering: the width is not kept
  less than a pixel and thinned by removal.

Untested and unfound: the price of a layer of land in milliseconds from others (the study is also a gap), exact numbers
herb Ghost of Tsushima.

## 3. What the engine can do now

**How Earth's Triangle Gets Material.** The polygon of the grid of the world has one index of material. `PackedMesh`
collects triangles of the piece from materials, the material gives the basket (`BucketGpu`, 128 bytes, no free)
`materials.json` texture-seeking. No mixing: one triangle, one material. Top of the landscape —
`Resources::Vertex {pos, norm, uv, color}`, static-mixed; `color` world `0xFFFFFFFF`.

**What do the record fields give.**

| Field | What it does | What's wrong |
|---|---|---|
| `projection` | they map the world coordinates, not the world coordinates UV | layer |
| `fringe` | second layer over `projection` on tapes; choice of pixel height from the blue channel ORM, threshold for `v` tape and noise 9 m | it only works on `v` tape; on the ground without ribbons, he doesn't know where the edge is |
| `grass` | grass around the chamber and the shader of the earth `grassGround` | there are no maps of their own |

**What the Earth Shader Knows About the Place.** World pixel position, spot noise (integer, steps 6 m and 2,2 m, same code
on the processor and in GLSL), bald spots (grating 4 m, circle radius 55–110 cm, soft edge 30 cm, edge noise ±20 cm in increments
60 see, only in a short sod,)slope, distance of the ring. It shades the painted texture (×0,72), coloring
the far ground and multiplies the baldness by the "earth" color. The distance to the edge of the meadow does not know.

**What we know about our neighbor at the border.**

- *When importing:* in the `.glb` piece lie all triangles with names of materials; the neighborhood counts, but nowhere
  spell.
- *When loading:* `GrassField::addChunk` sees the whole smudge of the piece. Non-grass triangles sharing the top with the grass,
   `Summary.beside` – only positions and normals. The name of the neighbor's material is available at this time
  (`mesh.materials[m].texture`), not preserved.
- *When assembling a herb cell:* the stains of the stain and its neighbors are open ribs of grass (`Segment`), according to them
  distance is considered (`edgeDistance`). It depends on the band at the edge (55 % density on the edge, full through the
  `edge` = 150 cm) and roots behind the edge (up to 35 cm, not higher than 12 cm). The ribs are not on the video card.
- In `JIVAT_GRASS=ground` mode, the summary is not built at all.

**Census of pilot boundaries** (16 pieces 39 835 triangle; one-time numpy counting by `.glb` pieces):

| The magnitude | Value |
|---|---|
| Lug `NW_NATURE_WALDBODEN_03` | 2330 triangles, 24 429 m² |
| The rib of the meadow | median 4,51 m (from 1,76 to 8,63 m by 10 and 90 percentiles) |
| The border of the meadow with other materials | 5975 m |
| from `PATH_06` | 1313 m, 265 ribs, median rib 4,85 m |
|  `STEIN_02` and `STEIN_03` (rock, there works `fringe`) | 1720 m and 1407 m |
| with `WALDBODEN_TRANS_01`, `WBODEN_VAR_03` | 305 m and 275 m |
| with `PATH_05`, `PATH_06_TCROSS`, `PATH_06_END`, `PATH_05_TO_06` | 147, 36,5, 9,4  5,6 m |
| The proportion of the meadow is closer to 1 m and 2 m to `PATH_06` | 5,6 % and 10,9 % |
| The proportion of the meadow is closer to 2 m to any boundary | 42 % |
| The width of the road on the grid | 3,83 m per unit `u` (2,94 to 5,26 m) |
| Corners of the road on the border with the meadow | 795 from 838 to `u ≈ 0`, 38 to `u ≈ 1` |

**Colors** (average in linear light, tone, saturation):

| Texture | Average | Tone | Saturation |
|---|---|---|---|
| Lug `WALDBODEN_03` | 0,089 / 0,082 / 0,014 | 54,5° | 0,85 |
| Road, land of ribbon | 0,097 / 0,063 / 0,035 | 26,6° | 0,64 |
| Road, painted side of the road | 0,102 / 0,086 / 0,018 | 48,2° | 0,83 |
|  `sparse_grass` scan, earth and straw | 0,087 / 0,048 / 0,009 | 29,5° | 0,89 |

**Gaps.**

- The land with `grass` has no maps and no place in the basket for new fields. Only the fields which are free to such a land are free
  no need: six fields `fringe`, `antitileCell`, `foliageReach` — 8 numbers.
- In the passage of the G landscape buffer there is no data on the boundaries. Busy bindings end in 25-th.
- The whole grass is occupied (128 bit). There are no free bits under the "type of grass" but the batches of the cells are already divided into the slot
  records - the view can be led by the party.
-  Tempest can update some texture, the code is not installed.

## 4. Design intent

### 4.1. Materials

Two layers, both baked in Blender tiles according to the recipe of a layer of grass rock
([V3](../../content/2026-11-landscape-pilot/b3-rock-material.md): torus, top view, color, height, normal,
roughness, shadow of the sky baked in color, height in the blue channel ORM).

| Layer | What's in it | Source | Tile |
|---|---|---|---|
| dernina (`sward`) | soil, it recumbent dry stems 3–9 cm and low growth 2–5 cm; soil 10–20 % | soil - scan `sparse_grass`, stems and growth - geometry Blender, color of the growths from the `grass_medium_01` | 4 m, 4096 pixels |
| Earth (`earth`) | squashing 2–6 cm (6–15 on m² drowned 40–70 %), gravel, rare stems | `sparse_grass` with relief from its 16-bit height; stones - smaller pieces `rock_moss_set_01` | 2 m, 2048 pixels |

Preparation of the scan for the ground: green sprouts (13 % of the area) on the mask of the tone lead to straw; pitch 29,5° roadway
(about 27°), saturation with 0,89 to 0,70. The land of bald and shoulder-sides is calibrated over the ground *roads*, not meadows: then
the baldness and rut are read by the same soil.

The existing layer of `landscape_grass` (grass of the rock) is not suitable for short sod: the grass in it is higher and greener. Recipe
the same as the new parameters.

**How layers mix.** One rule – "cover" from 0 to 1 at the point of the earth – count and the arrangement, and shader:

-  = 1 in the depths of the meadow;
- falls in the bald spot (what is now `grassBare`, with a new contour, see. 4.3);
- falls to the border and beyond the road (4.2);
- it is superimposed on the noise of beams with a step 40–75 cm: on the edge of the bald spot and the curb it gives individual islands.

The cover is integer, like the noise of spots: one code on the processor and in GLSL, checked by a test. The pixel picks a layer
the turf is on the surface and the swelling is on the ground, the ground is in the hollow. The transition lane is no longer
pixel. The grass stands where the cover is above its threshold, that is, on islets of sod, not on the ground. Altitude map
the processor is not needed: it moves the circuit by centimeters, and where to stand the grass, decides the cover.

Layer maps go into the same arrays of textures as maps `fringe`; indexes and sizes of tiles - in free fields of the basket.
**Without bindless, the field is not working** (you need six maps, you need three) backups, the land is still today.

**What's not on the disc.** For the first assembly, there is enough of what is there. `sparse_grass` it doesn't give you rocks in the soil, crusts
trampled track, neutral (less red) dry soil. The first adds baking, the third - tone adjustment. If
the land will not be accepted by personnel, you need one scan CC0 4k "dry trampled earth with small stones" – Poly Haven such
I don’t remember the exact names from memory.

### 4.2. Border

Shader of both sides needs one value: the distance from the pixel to the border of the meadows - the road. The sign gives the material itself
pixel. Three ways to get her:

| | (a) the weights at the top of the landscape | () b when loading a piece from triangles | () c a map per piece in its contents |
|---|---|---|---|
| Base format and print | new attribute in pieces: changing format and print, the base is reimported on all machines. Bypass – write in free `color` when downloading, without changing the format | unchanged | unchanged; map tied to grid version |
| Imports | neighbourhood weight | no touch | separate baking tool for each piece |
| Memory | 0–4 byte top-up | tens of kilobytes per loaded chunks | 64 CB per piece at 25 cm per tex; island - 26 MB on disk |
| Price in shader | near-zero | one reading of the cell and up to several distances to the segment, only at the boundary | texture-sampling |
| What can't | the band of the triangle: the weight falls to its entire depth (1,7–4,5 m) and repeats the broken grid; the 0,5–1 m roadside will only be given by the crushing of the mesh when importing, and this is also a collision | hand-painted | work where the card is not baked; self-adjust |
| The whole island | yeah, after re-importation | yes, right away: any downloaded piece | baking |
| More than two materials | yes, that's the solution to the plan: up to four weights | yeah, the line has a pair number, the neighbor's record tells you who he's on the roadside to | yeah, four channels |

**I recommend (b).** Causes:

1. It does not change format, print, or import and achieves the goal of.
2. The distance to the same segments already counts the placement. Shader will get the same stretches and the same integer score:
   the placement and the ground will remain one rule, and the test will verify it.
3. Works on the whole island without any contents.
4. (a) fails to solve the problem because of a large grid. It remains the tool of the plan for wide transitions (meadow - forest
   the bedding at 5–20)m, where the depth of the triangle (does) not interfere. b.
5. (c) later laid over the top as a cover correction (hand-drawn trampling at gates and parking lots,)without replacing
   calculation.

**How it works (b).**

- `addBeside` and he remembers the view of his neighbor, one byte: is he the curb for this grass according to his record.
- The boundary segments are open ribs of grass that have a neighbor of this species. It is considered to be the same code as the
  open ribs of the cage when the summaries of the piece and its neighbors are loaded. In `ground` mode, the summary is also built.
- One buffer goes to the video card: a grid of 4 m cells in a circle and cell segments (up to 15, by 8 bytes). whole island —
  less than 1 MB. New buffer binding in the G landscape buffer aisle - one.
- Spare media, if the score on segments is more expensive than the estimate: the texture of the distances R8 with a Texel 25 cm around
  camera. Rule and record from the carrier do not depend.

**What's on the drawing.**

- *On the side of the meadow* the stains are stained, the earth is visible, the grass is lower and less frequent the (stripe at the edge
  already).
- *On the side of the road* in the strip of the painted side of the road (`margin`, about 50 cm) instead of paint lie layers of meadow:
  the soil is where the cover allows, otherwise the earth. Dernina comes languages up to `reach` (about 90 cm), separate
  squirt; the length of the tongue makes noise with steps 2,4 m and 0,6 m. The swelling (from 0,75 m from the edge) only reaches the sulphur
  tongue-end.
- Grass roots behind the edge on the same cover, and not only on 35 cm, as now. The height of the ground under the root
  the location is already taken from the neighboring triangle.
- Beyond `margin` and beyond languages, the road remains painted: earth, furrows, comb.

**The road record will have to be touched.** The road material is not replaced, but its record gets the `verge` field without its own
I am "the side of so-and-so grass". Without this, there is nothing to close the painted side of the road. Same field needs `PATH_06_TCROSS`,
`PATH_06_END`, `PATH_05`, `PATH_05_TO_06`, otherwise, at the crossroads, the border will become a line again. Pixels off the road
stripes do not change; number.

**Risk.** In the strip will meet new ground (1024 pixels per meter, relief) and old road paint (134 pixels per meter
metre, flat). The joint will be uneven and one tone, but from a low camera the difference in detail can be read. If
after its circle of correction, the border is still not readable - this is the case of "the road can not be done without material," and I
I'll talk about it, not start the third round.

Rejected Cheap Way: Take distance from `u` tape of road as `fringe` takes `v`. It's not necessary at all, but
on the side of the meadow there is no such coordinate, at the intersection and at the end of the road the tape ends, and a meter per unit `u` walks
 1,8 -fold.

### 4.3. Baldness

- Contour: the distance to the center is curved by the noise of two steps (1,2 m and 0,3 m) with a sweep of 35–50 % of radius instead of the sound of two steps
  current ±20 cm. The circle stops reading.
- Inside - a layer of earth with relief: stones, stems, normal and shading from the map.
- At the edge of the sod comes to the ground in the height of the layer, the noise of the beams leaves islands; grass-bundles
  islets the edge (of the bundles in the arrangement is already there).
- The share of the square remains around 2 %.

### 4.4. Long view and repeat

- Second sample of the color of the sod on a scale ×5,3 (tiles 21 m, not a multiple of the near), transition from 15 to 40 m. Layer of sod
  without big marks, there will be no giants.
- The noise of spots that are already there, changes the brightness and dryness to ±8 %.
- The distant coloring of the meadow ceases to shift the tone: in the distance the earth is the same sod with a brightness multiplier, shot on the
  the average (brightness of a meadow with grass to the ground without it).
- Hexagonal stacking and rotation on cells - only if the repeat remains visible on the `far`.

### 4.5. Short grass

Wedge gives arrangement: a short sod is added three steps of width (1,63–2,4 cm at 9–13 cm height), and a shader
 10 m further expands the grass grass.

A new species - a narrow blade of grass - for short sod, stripe at the edge and roots behind the edge:

| | Current | Narrow |
|---|---|---|
| Width at the root | 1,63–2,4 cm | 0,5–0,75 cm |
| Height | 9–13 cm | same |
| Ratio of height to width | 5 | 15–25 |
| Number per m² | 400 | 625 (lattice-nodes); second blade of grass in the node - only if the frame is small |
| Links | 4 up to 10 m, further 3, 2 and 1 | 2 up to 4 m, further 1 |
| Peaks and triangles on m² near-in | 3600 and 2800 | about 3100 and 1900 |
| Range | up to 64 m, wider with removal | full to 4 m, thins to 20 m, does not become wider (except for the floor in the 1,3 pixel) |

Further 20 m short grass carries a layer of sod: it is the "small grass" from a distance. A narrow blade of grass is a separate
a cell with its number of links and its decrease; grass-format. Tall grass and no bumps
sway. The wind, the gust front and the rule of motion are the same; A narrow blade of grass needs only its own number of links.

In `grass=1` mode, the narrow blade of grass thins just like the rest (×0,625, the ring is shorter), the mode remains cheaper
`grass=2`.

### 4.6. Palette

The grass takes color at the root from the rough level of the layer of sod (by the world position of the root), not the painted one
texture. Tip multipliers are now `(1,10; 1,40; 0,90)` and `(1,46; 1,38; 0,96)`: they add green and cut
blue-colored. For land with `ground` - their own, almost neutral in tone; the values are selected by personnel through
`scripts/grass_look.py tone`, not in the middle textures (lesson B3: equal averages in the frame in 1,4–1,5 lighter).

Purpose of the sod layer: 52–56° tone, brightness of the 0,90–1,10 grass meadow from today's grassless meadow.

### 4.7. Recording

```json
"NW_NATURE_WALDBODEN_03.TGA": {
  "grass":  { "fine": 1 },
  "ground": {
    "sward": { "albedo": "meadow_sward/albedo.dds", "normal": "meadow_sward/normal.dds",
               "orm": "meadow_sward/orm.dds", "tile_m": 4.0 },
    "earth": { "albedo": "meadow_earth/albedo.dds", "normal": "meadow_earth/normal.dds",
               "orm": "meadow_earth/orm.dds", "tile_m": 2.0 },
    "far": 5.3
  }
},
"NW_NATURE_PATH_06.TGA": {
  "verge": { "of": "NW_NATURE_WALDBODEN_03.TGA", "reach": 90, "margin": 50 }
}
```

| Field | Default | Meaning |
|---|---|---|
| `ground` | no, the earth is like today | layers; only together `grass`; `sward`  `earth` is mandatory both |
| `ground.*.tile_m` | 4 and 2 | layer size, m |
| `ground.far` | 5,3; 0 — switched off | long-range |
| `grass.fine` | 0 — grass-plum | 1 — grass-bow turf and edge |
| `grass.broad` | 1 — grass-bread | added to [fourth-round](#fourth-lap): the proportion of 0.1 wide short grass grass among narrow grasses; only together `fine` |
| `verge.of` | — | name of the texture of the grass, whose sideways this earth serves; it must be `grass` and `ground` |
| `verge.reach` | 90 | see where the tongues of the turf come in |
| `verge.margin` | 50 | see the strip where the paint is covered with layers of meadow |

**What's the one thing `"grass": {}`:** today's day is the old grass, the painted earth with shading, the distant
coloring and "earth" color of bald spots, the former round outline of baldness, the former color multipliers. Set
`meadow-grass-1` paints as before; number.

`JIVAT_GRASS=0` turns off the blades of grass and the new earth: one switch, as it is now. `JIVAT_GRASS=ground`
shows a new land without grass.

## 5. Cost

Fencing: Grass and new earth together – no more than a 1,5 ms graphics card in its densest form, 2560×1440, vs
`JIVAT_GRASS=0` on `main`. Now the grass is 0,80 ms in dense form and 1,07 ms on `far`.

| Part part | Assessment, MS | Based on what |
|---|---|---|
| Earth layers: 4 samples in the depth of the meadow, 7 in the bald spots and near the border | +0,10…0,20 | `projection` on the rock +0,05–0,065 pr 1080p on 6 sample; pixels in 1,78 times larger |
| Distance to the border | +0,02…0,05 | count only in cells with segments: 11 % meadow by road |
| Narrow blade | −0,10…+0,10 | less peaks near, less fills, beyond 20 m it is not; cell-loading is heavier by the number of grasses |
| Palette | 0 | fluctuate |
| **Totally above today's** | **+0,05…0,35** | dense view: 0,85–1,15 ms; `far`: 1,1–1,4 ms |

These are estimates, not measurements. The first step of the assembly is the price of the border and layers measured on (a stub flat color instead of cards).
Bottleneck - `far`: there is a reserve of 0,43 ms. If I do not comply: normal turf do not read further than 30 m, long-distance sampling
close-up.

The spurt at the entrance to new cells: grass grass in a short sod will be 1,56 times larger, the cell is on average heavier
half-way. Checked by walking clip and frame time in `perf.sh meadow`.

## 6. Target acceptance

Threes " | turned off was | became" from the assignment; camera first.

| Goal | Species | Mera |
|---|---|---|
| And. Materials | `meadow-1..4`, `far`, `feet` | the brightness of the illuminated 0,90–1,10 meadow from the grassless meadow on `meadow-1..3` and `far`; on `far`, the repeat tile is not visible to the eye |
| B. Baldness | `game-bare`, video of `meadow-turn`, new low close-up of baldness | baldness proportion 1,5–4 % of meadow area; perimeter of the circuit is not less than 1,5 perimeter of the circle of the same area consides (the test according to the rule); on close-ups are visible stones and the shadow of the relief |
| V. Border | `meadow-3`, two new types of camera game (along the track and across), video `meadow-verge` – the passage along the border | as a rule on the 20 m boundary: the edge of the sod extends from the edge with a span of at least 60 cm, there are no straight sections longer than 1,5 m (test); no line footage; in the tracks and around the selected things grass is low and rare |
| G. Short grass | `game-short`, `feet`, low-camera at 1–2 m | the width of the blade of grass at the root with 2 m is not larger than 4 pixels (now 9–13); short spot cover at 2, 5 and 10 m (`grass_look.py cover`) not lower than today |
| D. Palette | smack-masks of grass and earth | the tone of grass and the ground below it diverges no more than on 3°, saturation - on the basis of the 8 % |
| Without new fields, nothing changes | set of `meadow-grass-1` on this branch against `main` | the difference of frames is not greater than the difference of two runs `main` between each other - the number; pixels of the road outside the lane - so |

Movement (flickering of thin blades of grass, the passage of the border under the camera) is taken by clips, not by frames.

## 7. Workflow

1. **Border test.** View of the neighbor in the summary, segments in the buffer, the cover of the coloring on the meadow and road (`meadow-3`), freezing
   price. Art doesn't start before.
2. **The rule of cover** on the processor and in GLSL with the test: boundary, new baldness contour, beam noise.
3. **Burning**  Blender layers of sod and earth, `meadow-ground-1` set (copy of `meadow-grass-1` and new records).
4. **Shayder:** layers, choice by height, long-distance sampling; strip roadway.
5. **Narrow blade.**
6. **Palette** staffed.
7. Footage, table of tone, clips, measurements, his circle of edits, documents.

**And then, not in this task:** own-stuffed road; decal spline; curb
other pairs (`WALDBODEN_TRANS`, `WBODEN_VAR_03`, arable land, forest litter) - they will have enough `verge` recording and their layers;
weights at the tops for wide transitions; trampoline; parallax; jobless bindless.

## 8. Questions to the moderator

1. **Boundary - option (b)**, one new buffer binding in the G landscape buffer passageway. I agree?
2. **Road recording.** Can I give `PATH_06`, `PATH_06_TCROSS`, `PATH_06_END`, `PATH_05`, `PATH_05_TO_06` a record
   single-field `verge`? The road material is not replaced, but its painted side of the road (up to 50 cm from the edge) is closed
   in the layers of the meadow, the languages of the turf come to 90 cm.
3. **One switch.** `JIVAT_GRASS=0` switch off new ground. Or the land should live separately from the grass?
4. **Range of narrow blade of grass.** It thins to 20 m, then the short grass carries a layer of earth. I agree?
5. **Fence on the fence `far`.** 1,5 ms is given for a dense view;  `far` grass is already worth 1,07 ms. Should I count
   fence?
6. **Scan of the earth.** I don't need it now. Ask the user about the scan of dry earth with stones in advance or only if
   land will not be accepted?
