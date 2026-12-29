# Grass system: live meadow around the chamber

Project of the 3 [grass-studies](../2026-11-13-grass/README.md#6-a-way-for-us) stage and the first part of step B5 [landscape-plan](../../../docs/landscape-plan.md). The shader half - the wind at the tops and the light through the leaf - is already done: [live-folio](../2026-11-14-living-foliage/README.md). Here are specimens, a ring by the camera, a shade from the ground and a running front of the gust.

**State (2026-11-14):** finished, the result is in the ["Outcome"](#outcome) section: code, clips, numbers and one place that remained not so after the editing circle. The view of the meadow after that was ruled by a separate task - ["Editing circle"](#editing-circle): the meadow is again sunny, with the game camera everywhere grass, rocks different; type and price in other sections - before this edit. The remaining sections are the draft as adopted by the presenter; where it came out differently, it says in "What happened?". Engine lines in the project are checked by the `codex/landscape-grass-system` branch on the commite `9717d2c3b`.

## How it works now

The drawings go from the near cell to the far horizontal distance to the nearest point of the cell, with the same order inside it. `JIVAT_GRASS_ORDER=0` returns the order of the cell bypass, and `JIVAT_GRASS_LINKS=<см>,<см>,<см>` sets the common boundaries for rendering and `grasswaste`  4 → 3 → 2 → 1 links of ordinary grass grass blades default 800, 1200 and 2400 cm.

After assembling the depth pyramid, before opening `GBuffer`, `GrassField::prepare` selects the cells and squares of 2 m from the view pyramid, collects a list of drawings and downloads the table of segments and indirect records. Inside the aisle, `GrassField::draw` draws from this list in front of the ground. The cell is checked by its heights, the square - by the heights of its roots with a margin for the length of grass blades. The heights of squares are built in the arrangement and live in memory.

The screen beam to the sun looks for blades of grass in depth and alpha G buffer, and the conservative alpha mask allows you to skip the cycle where the rectangle of the beam is empty. `JIVAT_GRASS_CONTACT_MASK=0` turns off the mask, and the `JIVAT_GRASS_CONTACT_STUDY=count` and `compare` modes count empty rectangles and check the gaps with a full beam on the frames of the test bench. [Step numbers 2](../2026-11-17-grass-cost/README.md#step-2-plan-mask-of-the-suns-beam).

To measure the track material, `grass parts` disables nine of its parts individually. With a zero mask, all parts are used. [Disruption masks and measurement](../2026-11-17-grass-cost/README.md#step-3-track).

Recording grass with `"kind": "ear"` grows not blades of grass, but stems with a spike (rye): a flat stand without bumps and bald spots height 5–160 cm - recording × 0,9…1,1 on the node × to −20 % spots 6–10 m  8–18° rest slope, in sloping spots to 46°; at the open edge stand less often, not lower. Straight straw, bends the neck under the spike; closer to 3 m, the spike has grain and bones visible, to 6 m it descends into a smooth strip. The earth under such a stand gives content: `worlds/<МИР>/grass.d/*.json` files (1 format, alphabetically) carry patches - triangles in centimeters of the world with `uv` and the `materials.json` record name with a field `grass`. The patch enters the summation of the piece in which the center of its triangle lies, and goes away with it. Broken file or material without `grass` – one line of a log with the file name, the game goes on. Without the folder `grass.d` patches no, without `kind` grass the same. [Details](#rye-with-stems-and-patching-of-the-earth).

## Outcome

Status at 2026-11-14, branch `codex/landscape-grass-system` (PR #1347). Draft adopted by the moderator with edits A–G ([below](#leading-decisions-on-the-move-2)). View shot twice: between shooting passed one round of editing. After it, one place remained not so - the direct border of the grass with the road to the `meadow-3`; no third round, no reason and next step — [in its section](#whats-wrong-after-the-editing-round). Later the view (ton, cover from the game camera, bunches) was ruled by a separate task on the branch `codex/landscape-grass-look` — ["Editing circle"](#editing-circle).

**One line summarise.** The meadow became a meadow: the grass grows in spots and buds, breathes in the wind, the gust passes through the field in a wave from right to left, against the low sun the grass glows, at night it is dark. The end of the grass is not visible. Price after the circle of editing the view - +0,8…1,1 ms video card per frame in 2560×1440 with 1,5 ms. The border with the road on one view reads straight; near the edge of the track, the low grass near is read by wide wedges.

| What | Outcome |
|---|---|
| Meadow view (`meadow-1..4`, `feet`, `game-*`) | after [circle](#editing-circle): solar yellow-green meadow with straw, brightness of illuminated meadow earth - 0,96–1,06 from grassless meadow (was 0,52–0,64); from the game camera grass from feet to trees: dense low sod, main grass, knots 30–50 cm, rare brown spots of the earth. From above, the bumps are different in size, shape, inclination and number of blades of grass. Near the rut, low blades of grass are read in wide wedges |
| SUCK (`meadow-gust`) | comes to the right, puts the grass and goes to the left: the right edge of the frame lightens at 2 second, the left - at 3,5–4-th; the stone is lying with 3-th on 5-th second and stands to 9,5-th. Roots stand. Near the gust is visible in the tilt, further 25 m - only in tone, and the tone is weak: +1,5…5 from the 255 |
| Blinking under TAA | no: in calm (`cloth wind calm`) the frame differs from the frame by 0,06 from 255; after the circle of editing the form - 0,12–0,14 in the cutouts, where the previous assembly gives 0,07–0,13. All the movement in the clips is wind. There are no tails behind blades of grass |
| Walking and turning (`meadow-walk`, `meadow-turn`) | no grass pops out, no rings, no pitch at the end of the grass |
| Evening (`meadow-eve`), night (`night-2`) | against the sun, the near blades of grass glow yellow-green - light through the grass, not a lamp; night meadow dark, without glow |
| Readability | ruts, ferns, camp and boulders are visible. The stone below the knee in the knead is half covered with grass, the second stone after the knead is almost invisible |
| Border to the road |  `meadow-1`, `meadow-2`, `meadow-walk` soft; on `meadow-3`, the straight line of the ribs of the mesh is read after the editing circle |
| Price, RTX 3080, the thickest look | 2560×1440, after the circle of editing: frame of the video card 2,90 → 3,70 ms, passage G buffer 0,40 → 1,23 ms; 523 thousands of blades of grass, 2,3 million triangles, 22,7 MB; worst Kind (`far`) — +1,07 ms. Before the edit was 3,06 → 3,54 ms, 430 thousand blades of grass, 18,5 MB.  1,5 ms fence is aged, spare handles untouched |
| Materials without field | the average difference between 0,000 and 255 on seven different types; after the circle of editing the form - 0,000–0,053, as between two runs of the same assembly |
| Bundles of edges under the front (`ledge-wind`) | the sheet moves the same way, the gust comes to the band on 1–1,5 with later; price of `rock` space in the noise |

View accepted by the presenter and user by clips.

### Leading decisions on the move 2

Responses to [questions](#questions-to-the-moderator):

1. **Roots behind the edge - by personnel.** The rule is built like a draft. On the first shot, the straight was read, so in the editing circle, rare low blades of grass with roots up to 35 cm behind the open rib were added - the named exception of the test `placementEdge`. The real medicine is mixing the earth's materials, a separate step.
2. **Front:** 5 m/s along +Z, axis constant.
3. **The power of the gust** resolved immediately - edit A.
4. **Lowering grass around selected items** done in this course.
5. **`ledge-wind` lifted** once, plus `scripts/perf.sh rock`.
6. **Quality:** `grass=0|1|2`, default 2.

Draft amendments and what has been done about them:

| Change | Work completed |
|---|---|
| **A. Standing grass bends along its length**, like a rod, not a hanging leaf | the following block of grass numbers (`shader/grass/grass_common.glsl`, `GrassLean*`): the slope at the peak of the gust `36°·(1 − exp(−(h/27 см)^1,8))` — 7,5° in 12 cm 16° at 20 cm 33° at 45 cm; rock-cloth — 40°. The slope follows the pressure linearly: between gusts (head 0,075–0,27) grass 20 cm breathes on 1–4°, the knive 45 cm - on the 2,5–9°. The length of the blade of grass is preserved, the root stands.  `BendMaxTan`, `FoliageWind::bend` and sheet numbers unaffected;  `wind` multiplier multiplies the record as before |
| **B. The wave should be read where the slope is less than a pixel** | both means selected. The slope turns the normal grass against the wind (0,6 tangent of the slope and) lightens the reclining grass up to the (top +16 %). The far ground with grass receives the same shift of tone and normal from the same pressure in place: the strip of gust does not end where the blades of grass end. What you see is in the judgment of `meadow-gust` |
| **C. The ground under standing grass is darker** | in the `BK_GRASS` branch, the color of the earth is multiplied by 0,65 under the main grass and buds, about 0,86 under the low, 1 on the bare spots; the earth knows the spots by the same integer noise as the arrangement. The multiplier is smoothly moving to the far-sighted D. After [circle](#editing-circle): 0,72 and only close - from 10 to 24 m and under a gentle look descends to distant view; low-sod — 0,76; bare spot - brown earth without shadow |
| **D. The far view of the earth is equal to the kind of grass from afar** | from 24 to 48 m, the ground takes on the color `× (0,82; 0,95; 0,63)`, 0,74 shading, 0,92 roughness and recording lumen. Selected from the frame `far` and the clip `meadow-turn`: no pitch steps at the end of the grass. After the circle of editing the color - `× (1,00; 1,10; 0,74)`, shading 0,95 |
| **E. Your own swing and trembling go out with distance** |  25 to 30 m swing and shivering go to zero; tilt remains until the end of the ring. Phase common in the lattice of the buds |
| **F. A mark on near ground** | pair removed: `JIVAT_GRASS=ground` (tag without grass) vs. set without recording. Four types of pilots matched (average difference 0,000). There is no matte glare, no 3 risk backup route needed |
| **G. Limits** | written [restraint](#limitations) |

### What was built

| Part part | Location |
|---|---|
|  `grass` field of `materials.json` recording, numbers, switch, ring | `graphics/grass/grassparams.h`; discussion - one challenge in `resources_textures.cpp`, `Resources::grassParams`, `Material::grass` |
| Integer arrangement: earth summary of a piece, cell 8 m, strip at the edge, circles of objects | `graphics/grass/grassplace.h/.cpp` — engineless |
| Spots of the meadow, bare spots of the earth, its warehouse of the bud (editing circle of the view) | `graphics/grass/grasspatch.h/.cpp`; the shader repeats the spots with the same noise (`grassPatch`, `grassBare` in the stains `grass_common.glsl`) |
| The ring of cells at the camera: working flow, buffers, selection of cells, calls | `graphics/grass/grassfield.h/.cpp`;  `LandscapeStreaming::pack` (`worldview.cpp`) is the summation of the objects — `world.cpp` |
| Grass: tops of 16 bytes, wind, past frame, pixel | `shader/grass/grass.vert`, `grass.frag`, `grass_common.glsl`; pipeline `Shaders::grass` |
| The Earth Under and Beyond the Grass | `shader/grass/grass_ground.glsl`,  `BK_GRASS` call `main.frag` |
| Running front: pressure in place | `shader/materials/foliage_wind.glsl` (`foliageFrontAt`), mirror on the `graphics/foliagefront.h` processor, scene fields in `sceneglobals.*`, `shader/scene.glsl` |
| The grass under the map of the sun's shadows | `shader/grass/grass_light.glsl`, four-line `direct_light.frag` |
| Disable switch | `[INTERNAL] grass=0\|1\|2` (`settings.cpp`, `renderer.cpp`), `JIVAT_GRASS=0\|1\|2\|ground` |
| Stand teams | `grass wait [мс]`, `grass stats`, `grass parts <маска>` — part of the view one by one, for measurement (`testbench_grass.cpp`, `graphics/grass/grassdiag.h`;  `JIVAT_GRASS_PATCH=<шум>` - the entire meadow of one warehouse); `foliage wait-gust\|wait-lull <мс> [z]` ponder placewise (`testbench_foliage.cpp`) |
| Stand, metering place | `scripts/bench/landscape-meadow.bench`, `scripts/bench/perf-meadow.bench`, place `meadow` in `scripts/perf.sh`; measurement of the species in parts - `scripts/bench/landscape-meadow-parts.bench` and `scripts/grass_look.py` |
| Tests | `gothic-grass-test` (`tests/grass_test.cpp`), `grassRecords` in `gothic-material-texture-test` |

Mesh vertices format, G buffer layout, chunks, `world.json`, baseprint, protocol, saves and `worldwind.h` untouched. The basket remained 128 bytes: the numbers of grass lie in a free field near the ground `foliage`. These scenes grew into three vectors: two pairs of front phases (this and the previous frame together), their step on `z` and the grass ring.

 `meadow-grass-1`: A copy of `rock-grass-tufts-3` with one new entry `"NW_NATURE_WALDBODEN_03.TGA": {"grass": {}}`. It's outside git in `~/.local/share/gothic-ai/content-staging/`.

### Where it happened differently than in the project

- **Round of candidates - 4 cm** (625 knot m²), not 5,6 see, it's taken from it 320 grass-plate m², in kernel of the hem 640.
- **Recording a blade of grass is exactly 16 byte:** the place on 14 bit on x and z from the angle of the cell with the 64 field see height 16 bit with step 1/8 cm blade height, rank, turn, bump phase, normal ground, UV by 12 bit, width, slope, hue.
- **Rank - beginning of the list.** The cell's grasses lie in rank, the cell draws the beginning of the list of the desired length with one call; the long-range cell is built only to its rank (levels at 12, 20, 32 and 48 m) and rebuilt with the stock in advance. Links of the blade of grass - by cell distance: 4 to 10 m 3 to 25 m, 2 to 45 m, 1 further. With 2026-11-17, the blades of grass are laid in squares 2 m, inside the square - by rank: the square is checked for review and takes the beginning of its list at its near point, and the squares of one earth go in one call through the table of frame segments ([measurement](../2026-11-17-grass-cost/README.md#measure-2-squares-2-m)). Number of links left in the cell.
- **Spots** selected according to the measured parts of noise: bare ground - about 7 % of the area, low grass - about a quarter, the main - about half, the bumps - about 12 %. After [circle](#editing-circle): low dense sod - 30 %, main grass - about 58 %, buds — 12 %; bare ground – round spots in the sod, about 2 % of the area.
- **The band by the open rib** after the circle of editing holds 55 % of the grass at half height (in the project - 30 % by a third). Behind the edge - an exception to the rule of "no point on someone else's material": grass grass is not higher than 12 cm, from 45 % density at the edge to zero on 35 cm, only where the alien land continues the plane of the grass (concession above 12 cm - no). For this purpose, the summary of the piece stores the land of other materials relating to the grass.
- **Grass under the shadow map.** The first frames showed a tall grass dark in the open sun: the plane of the blade of grass is vertical, the shadow filter led the samples underground behind it. The grass takes the plane of its normal for the filter (`grass_light.glsl`). It's the only edit `direct_light.frag`; pixels without biting leaves, it doesn't work.
- **The gust view is not taken `_04`.** Across the road from `_04` in the frame almost no meadow remained. The camera stands on a slope west of the road (x 405 m, z −9 m), looks east: in front of it 14 m meadow to the road, the camera stone and bump. Front goes through the frame from right to left.
- **`meadow-turn`** it starts with its camera behind the hero and makes a full circle with the `cloth camera-turn` command: the game camera itself does not make a circle.
- **`grass wait`** waits for the ring to be ready for the real clock and writes the `grass_ready` event with numbers; separately `grass stats`.
- **Loading probe** (12 risk, summary on the main stream) was not removed separately: only the worst frame of the passage was measured.

### Clips

Shot on Ryzen in 2560×1440 script `scripts/bench/landscape-meadow.bench` kitty `meadow-grass-1`: one run with `JIVAT_GRASS=0`one-off. The pairs "off | on" lie outside git in `~/.local/share/gothic-ai/remaster/landscape-grass-system/`. Each half is a full frame, reduced to 1920×1080.

| File | Length | Size | What's filmed |
|---|---|---|---|
| `meadow-walk.mp4` | 12 s | 22,3 MiB | hero step from `_03` to `_05` on track, game camera, noon |
| `meadow-turn.mp4` | 12,3 s | 22,6 MiB | full camera circle from behind `_03`'s hero's back, noon |
| `meadow-gust.mp4` | 22 with | 22,3 MiB | camera in 70 cm above the ground looks east through the meadow to the road; recording started for 5 with to peak gust at the camera location |
| `meadow-eve.mp4` | 8 s | 14,7 MiB | 19:30, camera in 60 cm above the ground, against the sun |
| `ledge-wind.mp4` | 14 s | 23,0 MiB | edge bundles with 5 m, scenario `landscape-rock-material.bench`: left `JIVAT_FOLIAGE=0`, right foliage under the running front |

**`meadow-walk`.** The grass stands on both sides of the track to its very edge: the road is low and rare, further thicker. The ruts, ferns, tree and camp in front read just as they do without grass. Grass when walking do not pop up: jumps of one frame, which are not in the left half, no. Worst shot - as without grass (numbers below).

**`meadow-turn`.** The circle passes the hero and the road, the meadow up the hill, the tavern and returns to the road. Grass is everywhere where the land is grass; the rings and pitches at the end of the grass are not visible. Far grass doesn't flicker.

**`meadow-gust`.** Between the gusts, the grass breathes: the nearby blades of grass walk several degrees, the bumps - the body. The gust comes on the right: the right bands of the frame lighten at the 2 second, the left - at the 3,5–4-th; the grass lies up to 6,5–7 second and rises to 8,5–9; the next impulse begins at 19,5–20. The high stone is laid with 3-th 5-th second and stands to 9,5-th. Roots are stiff, blades of grass are sharp, there are no tails. Numbers: motion frame to frame in near cutout – 1,64 from 255 before gust, 2,44 in gust, 2,06 after; grassless — 0,00. The tone of the frame strips in a rush rises to 1,5–5,3 from 255, no grass - no more 0,1.

Disclaimer: near the gust - an event, it is visible in the tilt. Beyond the road, beyond 25 m, it is visible only by a shift in tone, and this shift is weak: in motion the wave is read, on the stop frame - no. It can be amplified by numbers `GrassLeanSheen`; I left it as it is, so that the far ground would not blink.

**`meadow-eve`.** Near grass against the sun glow yellow-green, the shadows of trees lie on the grass, the glow does not break at the end of grasses. It is light through grass, not a lamp: grass in the shade does not glow.

**`ledge-wind`.** The leaf moves in the same way as in the accepted live leaf clip; gust same (5,64 m/s). Movement in the leaf strip (average frame difference, the band is reduced to the size of the previous clip): until the gust 0,41–0,54 (was 0,40–0,43), in a gust 0,60–0,83 (was 0,51–0,87), with foliage off 0,11 (was 0,08–0,10). The tilt comes at the 5 second instead of the 3,5: the band is on the `z` 13,9–15 m, the front goes to it on 1,1 with longer than before the camera. The edge on this view lies across the course of the front, so the impulse comes to the entire lane at once; there is no difference in the line of arrival here.

### Footage

The pairs "off | on" of the same run, 2560×1440, in git reduced to 1600×900 by half:

| Frame | What do you see |
|---|---|
| [`meadow-1`](shots/meadow-1-pair.jpg) | grassy both sides of the track; the road and its grass strip between the ruts are read |
| [`meadow-2`](shots/meadow-2-pair.jpg) | meadow up the slope to the tavern spots: the road is low rare grass, then the mass with bumps, under the fir trees short in the shade; boulders visible |
| [`meadow-3`](shots/meadow-3-pair.jpg) | the meadow to the right of the road, ferns and ruts read; **boundary of grass with road - straight line** (below) |
| [`meadow-4`](shots/meadow-4-pair.jpg) | grass-bow |
| [`far`](shots/far-pair.jpg) |  12 m above ground and 40 m from road: no ring, no pitch step. The meadow with grass is darker and smoother than without it: the painted brushstrokes are muffled by the shading of the ground and distant views. The dark beams at the bottom of the frame are pre-arranged beams of the set, they are also on the left |
| [`feet`](shots/feet-pair.jpg) | under the feet of the hero: the rocks and between them the earth with low rare grass. Painted strokes under grass blades are read by low plants near the ground, double grass does not look like. From above you can see that the bumps are the same round fans |
| [`stone`](shots/stone-pair.jpg) | A stone sits in the grass, the grass sticks out at its foot. The lower third of the stone is closed, the second stone behind the high heap is almost hidden |
| [`eve`](shots/eve-pair.jpg) | 19:30 against the sun: the nearby grass glows yellow-green |
| [`night-2`](shots/night-2-pair.jpg) | night: the meadow is dark, the grass does not glow, the windows of the tavern are the only light |

There are no selected plants on the removed species. Lowering the grass around the object is checked by the `placementItems` test: in the 35 circle the grass is not higher than 8 cm, to 80 cm the height is full.

### What's Wrong After the Editing Round

**First shot** showed: the road grass is thin and low, along the track - a bare strip of 0,5–1 m; low-lying; tips dull-olive.

**Editing circle:** low areas - 9–13 cm at density 0,8; rib stripe - 55 % grass at half height; rib-plate; the tips are greener and less orange, the far view of the earth is behind them.

**Remaining work.** On `meadow-3`, the edge of the meadow to the right of the road is a straight line along the ribs of the mesh. It's not the grasses:

- two textures of the earth meet with a rigid seam: the texture of the road has its own light green edge, and the land of the meadow under the grass is darkened (C edit) to the seam. Shading does not know about the strip at the edge: it counts spots by noise, and the distance to the edge knows only the arrangement;
- blades of grass behind the edge are rare and not higher than 12 cm: they do not close the line of tone.

It is not cured by the selection of height and density - the boundary will remain the boundary of two textures. The next step is mixing the earth materials at the seam (a separate step of the landscape plan): then both shading and grass will receive a common soft border. Cheap half-measure inside the grass system - give the shader of the earth the distance to the open rib the (shading strip comes down to the seam); this is a new value on top or texture per cell, and it's not a problem.

Two more comments in appearance, without edits:

- from above the bumps are read by the same fans: the blades of the blades of the bud have a common center and an inclination outwards. Variety of shape of the buds - candidate of the next round (made in the [circle](#editing-circle));
- stones below the knee in the bumps are visible worse - limit from the project (item 7).

### Editing circle

Separate task after receiving engine, wind and gust (2026-11-14, `codex/landscape-grass-look`). "Was" below - assembly `main` on `855d3d83d` (PR #1347), "became" - this "branch, off" — `JIVAT_GRASS=0`. Set the same, `meadow-grass-1`: no new fields record, the view gives the default numbers when `"grass": {}`.

**What was wrong.** The grass darkened and went into a dull olive. From the game camera, a place with short grass was read by a flat painted earth with rare blades of grass, bare spots - holes in 3–6 m. From above the bumps were copies: round fans of one warehouse.

**Diagnosis by measurement** ( `landscape-meadow-parts.bench` script, calm, assembly "was"; downwards):

1. The grass meadow was darker not by 20–28 %, but by 36–48 %: the brightness of the light on the illuminated meadow ground was 0,52–0,64 from the grassless meadow on `meadow-1..4` and `far`.  0,72–0,87 numbers are the brightness of the encoded frame values; sheds 0,73–0,80.
2. Where did the brightness go on `meadow-2` (with grass 0,616; six-piece 0,930). Parts were turned off one by one: shading of the ground under the grass (×0,65) — 0,192 from loss; grassroot (×0,55) — 0,177. Together, it's 0,37 from 0,38.
3. The remaining parts weigh almost nothing: shading at the root in the light of the sky - 0,010, the far view of the earth - 0, its normal blade of grass - −0,010, the tint of the tips - −0,054 (without it it is darker: the tips of the meadows brightened). The remnant of a grassless meadow, 0,07, is the geometry itself: blades of grass in each other's shadows.
4. On `far` (0,639; without parts of 0,982) earth shading - 0,249, root - 0,090: from a distance blades of grass cover little ground, and the multiplier lay on its entire area up to 24 m.
5. Conclusion: Darkness was given by two multipliers, not light. Both lay on what the camera sees most - on the ground between the blades of grass and on the lower half of a blade of grass. The tips were olive in their own right: red 0,90, blue 0,68 from the color of the earth.
6. What the gaming camera sees: the fraction of the ground covered by blades of grass in the 3,5 / 5 / 10 bands m from the camera. In the bare spot - 13,5 / 15,3 / 26,1 %, in the spot of short grass — 32,5 / 35,8 / 35,4 %.
7. Same meadow measured when all meadows of one warehouse (`JIVAT_GRASS_PATCH`): short grass - 26–30 / 31–33 / 20–24 %, main grass — 38–44 / 51–54 / 37–47 %.
8. So in a short grass, two-thirds of the frame at the feet was painted ground, and even the main grass covered only half of the frame. Short grass was less than the main (0,8 density) at half the height, and it covers the ground proportionally to the height.
9. The bare ground was stifled with the same noise as the spots: 7 % of the area with solid tongues, and next to it the density fell to zero smoothly - hence the wide bald spots.
10. Bumps: all have one rule - a circle, grasses fan out of the center, height 0,8–1,25 from the spot, the number of blades of grass only from the spot.

**What has changed and why.**

| What | It was | Stallo | Rationale |
|---|---|---|---|
| Shading of the earth between blades of grass, `GrassGroundShade` | ×0,65 up to 24 m | ×0,72 and only close: from 10 to 24 m descends to distant view | weight-loss; shadow between blades of grass - a detail of the near-view |
| The Earth in a gentle gaze, `GrassGrazeFrom`, `GrassGrazeTo` | — | when viewed along a meadow (cosine to ground from 0,70 to 0,25), the ground takes on a far-flung color | along the meadow, the ground stands behind blades of grass that are not visible behind the painted; the shadow remains at the top (`feet`) |
| A distant view of the land, `GrassFarTint`, `GrassFarAo` | (0,82; 0,95; 0,63), shading 0,74 | (1,00; 1,10; 0,74), shading 0,95 | far-fielder of the same tone as the near grass; there's no step at the end of the grass |
| Tone along the length of a blade of grass | linearly from root to tip, at the top | lobe-root length, pixel-wise | the shadow sits below, the side of the eye meets the illuminated upper half; a blade of grass from one link far away from the same tone as that of four |
| The tips, `GrassTipGreen`, `GrassTipStraw` | (0,90; 1,20; 0,68) and (1,14; 1,16; 0,70) | (1,10; 1,40; 0,90) and (1,46; 1,38; 0,96) | yellow and green and straw instead of olive; root (×0,55) and shading at the root (0,35) are the same – the depth remains |
| Grass blade width, narrowing | 0,8–2,0 see, to the tip of the 0,25 width | 1,3–2,95 cm (`GrassWidth`, `GrassWidthStep`), to the tip 0,3 (`GrassTaper`) | play-camera |
| Short grass | 0,8 density, height 0,45–0,65 from recording, 23 % of area | dense sod: 1,25 density, height 0,55–0,65, 30 % area | short grass is read by grass, not grass with grass |
| Naked earth | 7 % spot-noise | round spots 1,1–2,2 m in the sod: one per square 4 m with a chance of 55 %, edge wanders on 20 cm; about 2 % of the meadow area. Earth is brown (`GrassEarthTint`), without shadow of grass | baldness |
| Knock | circle, fan from the center, height 0,8–1,25, one density | each has its own number of blades of grass (0,62–1,38), height (0,7–1,35), size (0,8–1,26), elongation to 2 times one of the 8 sides, collection (every fifth loose), drop in height to the edge, elevation spread, side and share of the overall slope, angle of inclination (0,6–1,4). The grass belongs to the knot, taking into account its shape - among the 25 neighbours, not 9 | neighbouring bumps are not copies; the wind phase of the bud is still one, it moves the body |

Law of Motion (`GrassLean*`), Front of Gust, Shadow, Record, and Ring Unaffected. New module - `graphics/grass/grasspatch.h/.cpp` (spots, bare spots, bumps); the earth shader repeats spots and bare spots with the same integer noise, the `patches` test compares both.

**One circle of correction within the task.** The first shot yielded `far` 0,886 (below the fence) and `meadow-2` 1,098 (on the edge) with 12 m height, the ground in 15–24 m from the camera was still under close shadow, and the blades of grass there are already thinning. Edit: shadow descends with distance (line 1 table), distant tone −3 %, tips and far tone less saturated. Second shot, in the table below. There's no third circle.

**Table of tone.** Illuminated meadow ground, noon, one mask for three frames of view. Brightness - the average brightness of (light linear, Rec. 709); in brackets - the same for the coded values of the frame. Color - the color of middle light, sRGB.

| Type | Off: brightness, color | It was: brightness, attitude | Steel: brightness, attitude | Steel: color, tone, saturation "to off" |
|---|---|---|---|---|
| `meadow-1` | 0,0754; (83, 79, 37), 55° | 0,0417; 0,55 (0,75) | 0,0744; **0,99** (0,99) | (80, 80, 29), 60°, ×1,14 |
| `meadow-2` | 0,0789; (85, 81, 39), 54° | 0,0487; 0,62 (0,79) | 0,0840; **1,06** (1,03) | (85, 84, 31), 59°, ×1,17 |
| `meadow-3` | 0,0812; (86, 82, 38), 55° | 0,0441; 0,54 (0,74) | 0,0781; **0,96** (0,98) | (83, 81, 30), 58°, ×1,15 |
| `meadow-4` | 0,0670; (78, 75, 36), 55° | 0,0350; 0,52 (0,73) | 0,0658; 0,98 (0,99) | (75, 75, 28), 60°, ×1,15 |
| `far` | 0,0691; (78, 76, 43), 55° | 0,0442; 0,64 (0,80) | 0,0687; **0,99** (0,99) | (76, 76, 38), 61°, ×1,13 |
| `feet` | 0,0865; (89, 84, 37), 54° | 0,0412; 0,48 (0,70) | 0,0623; 0,72 (0,85) | (75, 72, 28), 56°, ×1,08 |
| `game-turn` | 0,0822; (87, 82, 38), 55° | 0,0451; 0,55 (0,75) | 0,0781; 0,95 (0,98) | (82, 81, 30), 59°, ×1,13 |
| `game-bare` | 0,0571; (72, 69, 33), 55° | 0,0465; 0,81 (0,89) | 0,0535; 0,94 (0,96) | (68, 67, 26), 59°, ×1,13 |
| `game-short` | 0,0801; (86, 81, 38), 54° | 0,0538; 0,67 (0,82) | 0,0790; 0,99 (1,00) | (83, 82, 30), 58°, ×1,15 |

 0,90–1,10 fence on `meadow-1..3` and `far` is maintained in both accounts. The tone remained yellow-green: 58–61° vs. 54–55° near the ground without grass, that is, on 4–6° greener. Saturation above ground on 13–17 %. `feet` darker intentionally: from above you can see the roots and shadow between the blades of grass - this is the depth.

**How it measured and where the score lies.** Script - `scripts/grass_look.py`, frames - `landscape-meadow.bench` and `landscape-meadow-parts.bench`.

- Mask (`mask`): A `grass parts 193` team frame paints the ground with grass material; it takes the illuminated half (no darker than half of the 90 percentile) and cuts the edge in the 4 pixel. The mask does not fall on the road, the shadow of trees and everything that stands in front of the ground. Grass that stick out of the meadow on the background of the road or stone, in the account are not included.
- The average area does not see the pattern: a light bud and a dark gap give the same figure as a flat tone. About "flat or not" the table says nothing - it's on the staff.
- The brightness of light and the brightness of the coded values diverge: dark in light weighs less. The problem is called 0,72–0,87, which is the second score; table-both.
- Shooting is on real clock: the wind in the frames "was" and "became" in different phases. Table of parts (diagnosis) removed in calm, table of tone - in the wind.
- Coating (`cover`): `grass parts 64` paints grass blades red, ground stripes across distance, `192` leaves only stripes; fraction - closed pixel bands. The 2 m band from the game camera lies below the edge of the frame (the near visible earth is in 3,2–3,5 m), so the first band is 3,5 m. At 10 m, the blade of grass is thinner than a pixel: the threshold in mixed color rounds in both directions, the figure there is rough.
- Style (`still`): Average difference of neighboring frames in the frame cutout; the cutout keeps the hero and the sky out of account.

**Coverage from the gaming camera** (calm, bands 3,5 / 5 / 10 m):

| Place | It was | Stallo |
|---|---|---|
| stainless (`game-bare`) | 13,5 / 15,3 / 26,1 % | 40,6 / 71,2 / 49,6 % |
| corn-grass (`game-short`) | 32,5 / 35,8 / 35,4 % | 54,0 / 69,5 / 70,2 % |

**Footage.** Ryzen, 2560×1440, noon; threes "off | was | became", in git over 1600×900 on the panel.

| Frame | Judgment |
|---|---|
| [`game-turn`](shots/look-game-turn.jpg) | a game camera, a place where the turn showed flat ground: a meadow of sunshine, yellow-green with straw, grass from the hero's feet to trees; flat-earth |
| [`game-bare`](shots/look-game-bare.jpg) | former bare spot: solid grass, painted earth is not visible |
| [`game-short`](shots/look-game-short.jpg) | former short grass: read low dense sod, above it - heaps; left of the hero one brown spot of earth about 1,5 m |
| [`meadow-1`](shots/look-meadow-1.jpg) | sunny; grass on either side of the rut, ruts and grass strip between them are read |
| [`meadow-2`](shots/look-meadow-2.jpg) | sunny; stains of different height and color, boulders visible |
| [`meadow-3`](shots/look-meadow-3.jpg) | sunny; ferns and ruts read. At the edge of the road under a low rare grass, you can see painted smears of the ground, the border with the road is straight - as it was, not in this circle |
| [`meadow-4`](shots/look-meadow-4.jpg) | grass in the shade of a tree and in the sun behind it; flat, no baldness |
| [`far`](shots/look-far.jpg) |  12 m height: flat yellow-green meadow, no ring, no pitch step at the end of grass |
| [`feet`](shots/look-feet.jpg) | from above: the bumps are different - in size, outline, inclination, color and number of blades of grass, there are no copies nearby. The turf below reads low grass above the ground; darker than Earth without grass (0,72) – roots and shadow |
| [`eve`](shots/look-eve.jpg) ("it was \| ") | 19:30 sun: The grass glows the same way. Near blades of grass at the camera itself became wide, sedge - a disadvantage |
| [`night-2`](shots/look-night-2.jpg) ("it was \| ") | night: a dark meadow, slightly brighter than before, does not glow |
| [`meadow-2`, trace](shots/look-meadow-2-rt.jpg) (this branch, `-rt 0` \| `-rt 1`, calm) | the palette is maintained: tone 58,4° and 58,3°, saturation 0,636 and 0,639; the relation of land without parts of the species, 1,18 in both. With tracer, the frame is darker at 4,5 % as a whole, along with the ground |

**Clips.** " | became," Ryzen, 2560×1440, each half reduced to 1920×1080; outside git, `~/.local/share/gothic-ai/remaster/landscape-grass-look/`.

| File | Size | Judgment |
|---|---|---|
| `meadow-walk.mp4` | 23,8 MiB | hero walks on a rut in the sun grass; ruts, ferns and camp read. Grass doesn't pop up: the frame difference in the lower half is 12,9 average, the worst 22,3 of the world 255; without grass - 12,4 and 22,4, that is, there are no jumps beyond the swing of the camera |
| `meadow-turn.mp4` | 24,1 MiB | full circle: grass wherever the earth is meadows, rings and tone steps are absent. Twice a circle in the frame get brown spots of the earth, and they are read by flat patches 2–3 m: neighboring spots merge, and with 1,7 m the spot is elongated along the look. **Shortcoming:** at the edge of the track, where the grass is rib-rule low and rare, a camera with 1,7 m sees short broad blades of grass with wedges - spikes, not grass |
| `meadow-gust.mp4` | 23,8 MiB | gust still runs from right to left; pitch-up |

The gust of the same score as before (the tone of eight vertical frame strips in time, left to right, rise above the first second, from 255): was - peak 0,7; 1,2; 1,4; 1,9; 0,8; 0,8; 0,4; 0,1, half-raise 2,5; 2,0; 2,0; 1,5; 1,0; 1,0; 1,0; 0,5 s. Steel is peak 0,9; 2,0; 1,7; 2,4; 1,9; 1,1; 1,0; 1,1, half-raise 4,0; 3,5; 3,0; 2,5; 2,5; 1,5; 1,0; 2,0 s. The wave is still going from right to left; half of the rise passes the frame for 3 with against 2 c - the front speed did not touch, why the score was stretched, did not understand. Without grass, no more climbing 0,2. The far right band is out of order (2,0 s).

**Twinkle in calm** (`cloth wind calm`,  `meadow-2`, 3, and the average difference between the adjacent frames 255). Lower right neckline: it was 0,074, became 0,116. Lower left: it was 0,132, it became 0,139. Traceable — 0,09. The meadow became brighter 1,3 times in coded values; in the right cutout, the difference increased by 1,6 times, in the left did not change. Same order, no flickering in the clip. The 0,06 number from the first take is taken with another cutout and is not compared with these.

**What's left is wrong.**

- A wide blade of grass near. The width of the 1,3–2,95 cm gave the coating, but at the camera itself (`eve`) and on a low rare grass at the rut edge (`meadow-turn`), the blades of grass are read by wedges. It is not treated with width: on a short grass, the rib needs its own, narrow blade of grass and a larger number, or the width of the blade of grass in height. This is the next step, the selection in this task was not done.
- On `meadow-3` at the edge of the road under the low grass, painted brushstrokes are visible, the border with the road is straight. The strip by the rib left as constructed; cause and cure — [higher](#whats-wrong-after-the-editing-round).
- Grass on 4–6° is greener and 13–17 % saturated with land without grass. The fence saturation ("not less than half") is maintained on the other side; if the meadow appears acidic, the handle is a blue channel `GrassTipGreen` and `GrassFarTint`.
- `feet` night: the meadow is darker than the earth without grass (0,72), at night - slightly lighter than the former. Both are consequences, not goals.
- Naked spots in `meadow-turn` are read larger than the conceived 1–2 m (2–3 m, flat brown patches): spots of neighboring squares merge. Pens: chance of spot (`BareChance`) and radius (`BareRadius`) in `grasspatch.cpp`.
- The price of grass increased by about a third (below), the stock to the fence - 0,4 ms per `far`.

**Cost.** `scripts/perf.sh meadow`, Ryzen, RTX 3080, 2560×1440, without screen, two alternating runs "off | on", medians, MS:

| Segment | G-buffer, off. | G-buffer. | Video card frame, off. | Video card frame, on. | Scene difference | Grass in the frame |
|---|---|---|---|---|---|---|
| `view-1`, thickest | 0,398; 0,400 | 1,231; 1,226 | 2,92; 2,88 | 3,70; 3,69 | +0,80 | 523 thousand |
| `view-2`, `stone` | 0,549; 0,543 | 1,370; 1,390 | 2,95; 2,95 | 3,90; 3,92 | +0,96 | 471 thousand |
| `view-3`, `far` | 0,678; 0,733 | 1,581; 1,568 | 3,02; 3,20 | 4,18; 4,19 | +1,07 | 590 thousand |
| `view-4`, passageway | 0,540; 0,611 | 1,265; 1,229 | 2,93; 3,10 | 3,92; 3,85 | +0,87 | 372 thousand |

 1,5 ms fence is aged: +0,80 ms at its thickest, +1,07 ms at its worst (`far`). Previously, there was +0,48…0,76 ms: the grass rose in price at about 0,3 ms. Triangles – 1,8–2,5 million, 208–231 cells, grass blades in 1,42–1,54 million buffers, 22,7–24,6 MB buffers (was 18,5–19,9 MB).

 `grass=1` (one run, `JIVAT_GRASS=1`) is still cheaper  3,32 / 3,55 / 3,74 / 3,54 ms  `view-1..4` — +0,42…0,64 ms to frame without grass; G- 0,86 / 1,03 / 1,19 / 0,96 ms; 182–254 thousands of blades of grass in the frame, 93–112 cells, buffers 9,5–9,8 MB.

**Worst frame of passage.** Graphics card frame, maximum: 3,17 and 3,47 without grass, 4,18 and 4,16 with grass. A frame of real watch, 99 percentile: 9,9 and 9,8 without grass, 9,7 and 10,6 with grass;  16,5 and 11,0 versus 43,8  14,3.  43,8 ms frame - one for two runs, 35 ms from it - waiting in `submit` when the 4,0 ms; cell-building doesn't have it. There is no rush to enter new cells.

**Checks.**

- `gothic-grass-test`: 2 709 442 confirmation. `placementRepeats` counts the number of grasses of a flat meadow against the sum of densities of spots, heaps and bare spots; `patches` verifies the spots and bare spots of the processor with shaders and a share of bare ground; new `tufts` - neighboring bumps have different numbers, and the phase of the bump is the same. `gothic-material-texture-test`: 821 599  `grassRecords` former - no fields added.
- Shaders: `glslangValidator` on affected file variants – error-free.
- **Footage without material with grass does not change.** Set without writing (`rock-grass-tufts-3`), `landscape-meadow.bench` script without `grass` commands, seven types grass default vs. `JIVAT_GRASS=0`: the average difference of 0,000 to `meadow-1`, `meadow-4`, `feet`, `stone`, 0,003 on `meadow-3`, 0,010 on `meadow-2`, 0,053 on `far` from 255 – the same as between two runs with grass (0,000–0,055). Stand clause: the frame falls into one of several phases (they can be seen by the coincidence of runs to zero), and runs in different phases diverge on 0,36–0,73 regardless of the switch; only one phase can be compared.
- Island (`scripts/island.sh`, grass files lie in `platform` layer): passed, 900 frames, no prohibited paths.

### Meadow land and small grass

2026-11-15, [grassland](../2026-11-14-meadow-ground/README.md#outcome). Three things have changed in the grass, and
all three are just recording with new fields;  `meadow-grass-1` set is drawn as before (frame difference within the limits of the
jitters TAA, numbers in note).

- **Small grass of low sod** — `"fine": 1` in `grass`: each node of the 4 lattice cm, width 0,5–0,75 cm at the root
  instead of 1,63–2,4 cm, its ring is the full density to 4 m, to 20 m thins out; it is almost straight and turned as if
  must. Wedges at the track and with a low camera are not. The grass and the squirrels are as they were. S
  [fourth-round](../2026-11-14-meadow-ground/README.md#fourth-lap) the small blade of grass is not alone: a knot where
  there was a short grass before (about 400 from 625 on m²) remains wide-ranging - The share is given by the field `broad`ok
  default 1. There are no wide ones on the roadside, closer to 25 cm to the border, on the bald spot and its thinning sod.
- **Where is the grass at the edge and at the bald**, considers the rule of coverage common to the shader of the earth (`grasscover.h`,
  `grass_cover.glsl`): grass thins to the edge of the sod, comes to the side of the road with tongues and solitary blades of grass.
  The `edge` band at the edge of someone else's material is still in effect.
- **Color on the ground with its turf:** the grass root takes the color of the sod underneath, the tip remains the same,
  as on painted earth, green or straw over its color (`grass.vert`, `grass.frag`). First move
  and the stains were made of the stains, and the stains were made of; rule-breaker.

Wind, gust front and rule of motion untouched. Price of a meadow with new land on 2560×1440 in the second move —
+0,78…+1,11 ms GPU to `main` without grass; the price of the fourth round is in
[grassland](../2026-11-14-meadow-ground/README.md#the-price-of-the-fourth-round). The second move did not pass: one
squirt-grass on a short sod was read by a lawn. In the fourth round from the game camera, it reads standing
grass; view taken and waiting for the user to view — [sluggish](../2026-11-14-meadow-ground/README.md#whats-wrong).

### Rye with stems and patching of the earth

Step C1 [rye-plan](../../content/2026-11-19-crop-fields/stalk.md), 2026-11-20. The test bench and price were not removed: the view takes the leading in its frames.

**Salaries.** `grassplots.*` reads `<содержимое>/worlds/<МИР>/grass.d/*.json` once when creating a field of grass, before working flow. The world folder field receives from `WorldView` (`Resources::worldOverrideDir` as a layer of objects).

```json
{"format": 1, "patches": [{"material": "OWN_CROP_STAND.TGA",
  "positions": [x,y,z, ...], "uvs": [u,v, ...], "triangles": [i,j,k, ...]}]}
```

- `positions` — centimeters, axes of the game world, like `position` in `vobs.d`; `uvs` — top-up; `material` — record `materials.json` field-wise `grass`. The normal triangle is considered on the vertices and looks up at any round.
- The triangle belongs to the piece in which its center lies (`ChunkId::fromPosition`), and is added to the summation of the piece in `addChunk` as the grass land with a recording slot. Texture of the slot - albedo recording: it takes the grass of the earth at the root.
- File with parsing error, format or indexes is rejected in its entirety. The patch with the material without `grass` is skipped, the remaining patches of the file are taken. In both cases, the journal has one line `grass: <файл>: <причина>`.
- Turn off: delete files. Without the `grass.d` folder, the grass field behaves as before.

**The species "of colossus".**  `"kind": "ear"` field records grass; without it, it's a regular grass. For the spike, `height` takes 5–160 cm, the usual grass has the same boundaries (5–60).

```json
"OWN_CROP_STAND.TGA": {"grass": {"kind": "ear", "height": 120, "density": 1.25, "edge": 0}}
```

- Placement (`grassear.*`, calls in `grassplace.cpp`): the stem has no bumps, bald spots, pulling to the center of the bump and falling from the center; number² — `density` × 320. Height - recording × (0,9…1,1 by hash of the node) × (1 - up to 0,2 by noise of spots 8 m). The tilt of peace 8–18°; side - common at the place (the noise of spots 15 m turns it within ±69°), the stem has its spread ±26°: the ears of the place hang in one direction. In a flat spot (noise 7 m, from 0,66 to 0,82 its value; the test holds the proportion of such places between 2 and 33 %) standing down in the direction of the place to 46°, the scattering of the side at the stem narrows. The band at the open rib is not used for `edge: 0`; with `edge` > 0, the stems at the edge are less frequent (as in grass, up to 55 %), below 15 % and leaning outward to 26°, not to 45°. Ranks and share of the ring - like a blade of grass.
- The stem segments are yours `Batch::kind` 2. He's got a byte of height ¾ cm (ooh grass-plum ¼) 16 the bytes of the blade of grass are the same, only the meaning of the step changes. The fence of the cell and its squares takes the height of the view: the spike has 191 cm.
- Form (`shader/grass/grass_ear.glsl`, calls to `grass.vert`; the view comes from the `kind` field in push constants after `pack`): nodes on 4 links t = 0; 0,78; 0,86; top of the spike (0,93, near 0,985); 1, on 3 — 0; 0,84; 0,92; 1, on 2 — 0; 0,86; 1, on one is a wedge, wide above. Straw is a hard rod: one slope along the entire length (as in a blade of grass in the middle), there is no fracture along it. Stem 0,45 cm, colossus 1,5 cm, point 0; the "Not Already 1,3 Pixel" rule and the `d/full` extension are saved. The coloss slids along the tilt in an arc at three links: from t = 0,70 to the top to tan 45–65° by stem hash. Closer to 3 m colos is a card up to 3,6 cm with grains and bones drawn in a pixel (`grassEarCard`, empty discarded); from 3 to 6 m, it narrows to a strip ([note](../../content/2026-11-19-crop-fields/ear.md)). The axis of width across the link to the camera. Wind, glare and vectors of motion - like a blade of grass, the past frame builds the same shape.
- Color (`grass.frag`, numbers in `grass_common.glsl`): root - `GrassRootShade`, stem to t = 0,86 — ×0,95 from the color of the earth, spike — ×(1,22; 1,06; 0,62); dryness of the bud shifts the spike to pale ×(1,36; 1,24; 0,84). The tone grows from the root like t^1,6 (at grass grass - √t)Stand deep, the stems under the ears stand in the shadow of each other.

 `gothic-grass-test`: `earRecords` ( `kind` field and height limits), `plots` (true file, broken, unknown material, folder; stems test bench on patch triangles at its height), `placementEar` (heights 86–132 cm when writing 120, flat test bench, slope, size of 6–10 m drop spots the proportion of flat places and the limit of their inclination), `placementKept` - meadow without `kind` and without patches gives the same blades and segments as before editing: 563 245 grass grass on 25 cells, all fields. Root, rank, height, slope, phase, normal, width and tone are matched by a convolution - it is one on Ryzen (GCC, x86) and on the Mac (clang, ARM). Turn and `u`, `v` between these machines diverge by a step in 1 and about 100 blades of 563 thousand, so check the amounts with tolerance. Run on Ryzen: 23 019 324 approval `Gothic2Notr` and shaders are collected on Ryzen and on Mac. In the game on Metal stems are drawn (run test bench `crop-onar-top` on the Mac, 2026-11-20).

Limitations:

- A patch, the center of a triangle which lies in a piece without the earth of the world, will not appear: the landscape builds a summary of the piece.
- The patch does not remove the grass of the earth below: if the ground below it has its own record with `grass`, both grow.
- The patch land is drawn by the contents, not the grass field; distant view of grass in the shader of the earth takes a height of no more than 63 cm.
- Further approximately 8 m stem and spike are both width 1,3 pixel and differ only in color.
- In the wind, the stem bends like a tall blade of grass; force sets the `wind` record.

### Figures

Ryzen, RTX 3080, screenless (`TEMPEST_OFFSCREEN=1`), 200 frames per second limit, `meadow` test bench location `scripts/perf.sh`: `view-1` - thickest view (camera in 60 cm above the ground along the)meadow, `view-2` is a species of `stone`, `view-3` - Meadow from afar (view `far`), `view-4` - passage `meadow-walk`. Median, ms. `view-3` added after the review, and the passage is renamed from `walk`: the test bench takes place with only four segments `view-1..4`. Tables removed before that, `view-3` - one pair after.

**1920×1080, two alternate runs " | off turned on":**

| Segment | G-buffer, off. | G-buffer. | Difference |
|---|---|---|---|
| `view-1` | 0,349; 0,353 | 0,953; 0,944 | +0,60 |
| `view-2` | 0,484; 0,480 | 1,021; 0,987 | +0,52 |
| `view-3` | 0,564 | 1,099 | +0,54 |
| `view-4` | 0,471; 0,468 | 0,891; 0,865 | +0,41 |

Couple with `view-3` removed after editing the ground under the grass (review, F2); the rest of the time in the past: 0,325 → 0,959, 0,468 → 1,010, 0,452 → 0,882. Video card frame on `view-3` — 2,79 → 2,88.

The entire graphics card frame in 1080p grass doesn't distinguish 2,96 and 2,99 without grass vs. 2,86 and 2,88 with grass on `view-1`. With grass, the remaining passes are read in 0,72–0,82 from their values without it, and the sum of passes remains 2,73–2,85 ms: with such a light load, the card keeps the frequency lower and raises it with work. By the hour of running without grass is about +0,9 / +0,8 / +0,6 ms.

**2560×1440, one-run:**

| Segment | G-buffer | Sum of passages | Video card frame | Worst frame of video card |
|---|---|---|---|---|
| `view-1` | 0,425 → 1,065 | 2,907 → 3,336 | 3,06 → 3,54 (+0,48) | 3,33 → 3,80 |
| `view-2` | 0,582 → 1,202 | 2,881 → 3,528 | 2,96 → 3,72 (+0,76) | 3,31 → 4,08 |
| `view-4` | 0,594 → 1,018 | 2,895 → 3,386 | 2,99 → 3,57 (+0,58) | 3,33 → 3,87 |

`view-3`  2560×1440 not removed.

The 1,5 ms fence is kept with a reserve of twice;  9 spare handles untouched.

**Grass and memory.** `view-1`: 430 170 a blade of grass in the frame, 1 916 404 triangle 208 cells, 1 157 308 blade blades in buffers, 18,5 MB. `view-2`: 399 745 grass grass, 1 734 527 triangles, 228 cells, 19,9 MB. `view-3`: 478 212 grass grass, 1 966 618 triangles, 231 cell, 19,2 MB. End of passage: about 295 thousand, 1,42 million triangles, 19,6 MB.  147 thousand underfoot, 341–400 thousand on the views of the pilot, 478 thousand on the view `far`. Memory of the device in the journal is the same with the grass and without (550 MB): the buffers of the grass - 18,5–20,4 MB - it does not differ.

**Worst frame of passage.** Graphics card frame, maximum: 3,38 and 3,32 without grass, 3,46 and 3,34 with grass (1080p); 3,33 → 3,87 (1440p). The frame of the real clock, 99 percentile - about 10 ms in both. Single emissions of 17–45 ms are in both and belong to the test bench. There's no jump from cell building.

**Beams of edges `scripts/perf.sh rock`, 1080p, one run at a time:** G- 0,42 and 0,45 ms buffer without a set of grass, 0,43 and 0,47 with it; frame 2,82 and 2,71 → 2,81 and 2,83. In the noise of the test bench.

### Checks

- `gothic-grass-test`  Ryzen, 2 329 295 statements: parsing the record and packaging (`records`, `bucketBits`, `switches`); arrangement - repeatability and independence from slicing into pieces and order (`placementRepeats`), the number of grasses of a flat meadow against the sum of the densities of spots by area, within the limits of the 5 % (`placementRepeats`; on 1600 m² — 493,7 thousands 309 on m²) alien material slope - 30° remains 0,525 from level, within 5 %, water (`placementGround`), rib strip and edge exception (`placementEdge`), object circles (`placementItems`), spots on the processor are shader (`patches`); front mirror is held on `WorldWind::sample` on a shifted beat (`windFront`).
- `gothic-material-texture-test`: `grassRecords` — A record from one `grass` does not make material "with its cards";  `grass` with `foliage` and `grass` with `antitile` reject the entry.  `foliageWindMaths` vectors are former.
- Shaders: build on Ryzen collects `glslangValidator` all 402 variant, no errors.
- **Footage without materials with grass does not change.** Set without writing (grass is enabled by default) against `JIVAT_GRASS=0`, script without `grass wait`, seven types (`meadow-1..4`, `far`, `feet`, `stone`): the average difference of 0,000 from 255, `feet` coincided by byte, in the rest the individual pixels differ by the same factor 1–4. For comparison: two runs of one assembly with different frame time diverge on the 0,24–0,44.
- **A path without mesh shaders** (`JIVAT_MS=0`):  `meshlets = 0` magazine, the ring is ready, in the 346–422 frame thousands of blades of grass, the grass on the frames is standing.
- **Metal Tempest (checked, [issue #1317](https://github.com/kaifaty/GothicAI/issues/1317) closed):** other than earlier Mac (`working-19` 2026-11-15,  `#1522` squares, `#1569` beam mask, `#1635` packs, 6.1–6.3), 2026-11-30 on Mac M1 Pro (Assembly `main` `550d6d4cd`, 1600×900, `meadow-grass-1`) taken `meadow-1..4`, `feet`, `eve` and clip gust `meadow-gust` (270 frames) 336 305 grass (1 078 637 triangles in 69 calls `failures=0`), the grass is standing bending with a wave of wind (54,73 % of the pixels of the meadow differ more than on 10 from 255 between `0,5 с` and `4,0 с`) and shines through the `eve`. On a deterministic pair without `grass` (`JIVAT_CONTENT=`, `JIVAT_GRASS=2` vs. `=0`, 800×600) `meadow-1` and `feet` frames matched bytes (0 altered pixels).

![grass on Mac Metal: meadow-1, feet and eve](shots/mac-meadow-check.jpg)

Racking test bench:

- `JIVAT_FOLIAGE=0` the grass doesn't stop: it turns off `foliage` materials, the wind of the stage goes. The team gives the still grass `cloth wind calm`.
- `grass wait` with a live ring waiting for at least 90 ms of real watches, without the ring returns immediately: the frames after it were shot at different game times. A bit-by-bit comparison is only a scenario without `grass wait`.

### Limitations

- In a world with one mesh (inbuilt-in `-benchmark`) and with your maps off, there is no grass.
- The selected object leaves its low bald spot, and the abandoned grass does not lower until the cell is rebuilt the (camera is gone and returned).
- The grass does not cast shadows and does not bend under the feet of the hero; tracing and GI (`-rt`, `-gi`) is not available.
- Bodies and things below the knee in the bumps are seen worse.
- Grass is lowered only by objects of the world that can be picked up; stones and static objects are not.
-  `grass` and `antitile` or `grass` and `foliage` together rejected.
- The earth with its maps and the `grass` field stores its AO, roughness and normal: the view of grass from a distance is mixed with them according to the fraction of the grass. Its metal from half the ring is not readable: under the bit of the foliage, this channel is the force of the lumen. There is no such land in the sets, it is not filmed on the footage.
- ~~Light distinguishes a blade of grass from a leaf by the absence of an alpha test bit.~~ Closed in [issue #1362](https://github.com/kaifaty/GothicAI/issues/1362): grass blades (`grass.frag`) write a mutually exclusive pair of `GBufGrassBits = GBufFoliageBit | GBufWindowBit` (bits 6 and 7 in `shader/common.glsl`), a the far-earth (`grass_ground.glsl`) and opaque `foliage` materials are only `GBufFoliageBit`.
- The field got one texture of the earth in the set of the shooting; there is no record in the working content (at the stage of the initial task; later the grass came into `working-19`).

## Summary

1. **Announcement.** Recording the texture of the earth in `materials.json` gets the field `"grass": {}`. Recording from this field does not change the earth: the material does not "become with its maps".
2. **Placement.** It is considered to be on the fly from the triangles of the piece that `LandscapeStreaming::pack` already holds in its hands. Grid in world coordinates, integer hash, check "point in a triangle" in integers: the points are the same on any machine and do not depend on slicing into pieces. Nothing's stored.
3. **Grass is geometry.** 16 byte on a blade of grass in a buffer, tops build a top shader. Near the 7 triangles, further 5, 3 and 1. Its pipeline from the top and fragmentary shader, the same on the way with and without mesh shaders.
4. **The Ring.** Cells 8 m, radius 64 m. Further 10 m blades are less `10/d` times, and each wider in the same amount: width in pixels and coating are kept. With 48 m, the grass goes into the ground, and the earth with 24 m takes its color, matteness and lumen.
5. **Type.** Spots: bare ground, low grass 5–12 cm, basic 10–30 cm, bumps up to 50 cm. The bump divides height, tilt and hue. The color of the root is the color of the earth under a blade of grass from its texture; to the tip lighter and greener or straw.
6. **Wind.**  `foliagewind.h` rule as is, leaf length is blade length. The pressure is taken with a delay in place: the gust goes along the field along the average wind (+Z) at a speed of 5 m / s. The same front gets beams of edges. `worldwind.h` untouched.
7. **Light.** Grass writes G buffer bit 6 and lumen strength like a sheet. He accepts shadows, he doesn't cast it;  HiZ, shadow maps, VSM and trace structures are not.
8. **Readability.** At the border with the road, the grass is lower and less frequent, the border is on noise, not along the ribs of the mesh. Around the selected items, the grass decreases when building a cell.
9. **Cost.** About 300 thousand blades of grass and a million triangles in the frame, buffer to 40 MB. Fence - no more than 1,5 ms GPU at its thickest form. It's an estimate, not a freeze.
10. **Stop conditions unaffected.** Vertex formats, G buffer layout, chunks, `world.json`, baseprint, protocol, saves, and `worldwind.h` do not change. Questions to the moderator — [end-of-life](#questions-to-the-moderator).

## 1. Goal

The meadow east of the tavern (places `meadow-1..4` test bench `scripts/bench/landscape-pilot.bench`, [sheet](../../content/2026-11-landscape-pilot/shots/meadow.jpg)) today is a flat painted texture. We need a meadow:

- and the real grass grows out of the ground around the chamber, wild and spotty: the bumps are higher, the areas are lower, the bare ground is not a lawn;
- the grass moves in the wind, and the gust is seen as a wave that comes, lays the grass and goes away;
- against the low sun, the grass glows;
- the place reads: two tracks, stones, ferns and selected plants are visible from the camera of the walking hero; grass end not visible by ring.

User rule (2026-11-13): transfer the spirit, design and color scheme of the original, small details are not adjusted, make the place alive and modern.

The task does not include trees, bushes, pre-arranged objects, mixing of earth materials, grass under the feet of the hero, flowers and broomsticks, shadows from grass. Volume - pilot's meadow, pieces of `4_-2`…`7_1`, one texture of the earth `NW_NATURE_WALDBODEN_03`.

## 2. Reference

### Lug

- Grassland after grazing - 4–5 cm, the hedgehogs of the team - 20–50 cm ([research](../2026-11-13-grass/README.md)). Leading frame: the main mass between the ankle and middle of the lower leg (10–30 cm), the bumps to 50 cm, to the road below and less often.
- Land of the meadow on the pilot 24 429 m² texture `NW_NATURE_WALDBODEN_03`, 62 percent of the floor space 15°, 90 % is 30°, density of 100–125 texels per meter ([pilot](../../content/2026-11-landscape-pilot/README.md)).
- Original color: yellow-green with dry straw spots. It's already written in smears in the texture of the earth.

### How other projects handle this

Detailedly - in the study ([geometry](../2026-11-13-grass/research/grass_geometry_density.md), [light](../2026-11-13-grass/research/grass_shading_lighting.md)). For the project taken:

- blade of grass – a strip of 6–9 triangles close, open implementations hold around 400 blades of grass per m²;
- with a smaller blade of grass, each (wider rule AMD); the blade of grass is no longer (a pixel Yarman's rule);
- volume gives a dimming from root to tip, the color of the base from the ground, the heap with a general height and inclination, the normals, smoothed to the vertical by about three quarters;
- traps: flickering of thin distant grass blades under TAA, visible ring of the end of the grass, "lawn" at uniform density, shine with low roughness.

### SUCK

The wind itself carries the gust: the spot of fast air moves in the wind at about the speed of the wind. Over the crops, running waves go one and a half to two times faster than the wind at the (tops number from memory, the source is not verified). We have a wind speed of the world - 1,55–5,65 m / s, gust once in 19,35 s (`Jivat/common/physics/worldwind.h:12–20` at the test bench period 6 s). At front velocity 5 m/s:

| Part of the gust | Time (living foliage) | Length on the field |
|---|---|---|
| grass | 2,5–3 s | 12–15 m |
| lay | about 4,5 s | 22 m |
| rise | 2 s | 10 m |
| gust-to-gust | 19,35 s | 97 m |

On a field of depth 60 m, one strip of reclining grass is visible about 45 m wide with edges; it passes the frame for 12 plus its 9,5 s

## 3. What's in the engine

### Recording of material

-  `materials.json` records the cycle in `Jivat/common/resources_textures.cpp:150–348`. All paths of cards are optional;  `foliage` field – an object with optional numbers (`:312–339`); false meaning rejects the entire record (`:340–343`). A record from one new field will be taken.
- Any accepted record makes material "with its cards": `loadMaterialMaps` puts `present = true` (`resources_textures.cpp:1335–1365`), `Material` carries this to `materialMaps` (`graphics/material.cpp:71–102`), the basket gets `BK_MATERIAL_MAPS` (`graphics/drawbuckets.cpp:273–274`), and the pixel writes the label to the `gbufOrm.a` (`shader/materials/main.frag:462`). **Gap:** A record for one herb today would change the light of the earth itself.
-  `rock-grass-tufts-3` set and working content do not include `NW_NATURE_WALDBODEN_03.TGA`: the meadow land is the texture of the original without its maps and without its maps `antitile`.
- Basket flags - `uint32_t`, bits occupied up to `BK_FOLIAGE = 0x8000` (`graphics/drawbuckets.h:67–84`). `BucketGpu` — 128 byte `static_assert` (`:86–115`);  `foliage` field at the basket of land free.

### Earth

- With streaming, the piece reads `LandscapeStreaming::pack` (`graphics/worldview.cpp:400–405`): `ChunkMeshSource::read` (`worldchunksruntime.h:59–68`) gives the `asset::WorldMesh` piece the vertices UV, materials numbers and landfill flags, including `is_outdoor`, `is_sector`, `is_lod` (`worldchunksruntime.cpp:99–104`). Nearer pieces are packed on the main stream, far - on the working stream "Landscape packing"; after packaging the original triangles of the piece no one holds.
- Streaming is included in the regular game and in the test benchs: `streamLandscape = residency && !headless && !isBenchmarkMode()` (`world/world.cpp:153`, launch `:270`). Without it, the world goes by one meddling (`worldview.cpp:495`): this is how the built-in works `-benchmark`.
- Near ring - 2 piece on 64 m in each direction (`world/chunkresidency.h`, `NearRadius`), staff budget – 2 ms (`:61`), queue `enqueue` (`:105`).

### Drawing

- The geometry of the world goes through clusters and mellets: `visibility_pass.comp` → indirect calls or a mesh shader (`graphics/drawcommands.cpp:222–362`). Slash shaders include `doMeshShading` (`graphics/shaders.cpp:76`, key `-ms`, `commandline.cpp:163`).
- A separate path in the passage of the G buffer is already there - particles: `WorldView::drawGBuffer` calls `visuals.drawGBuffer` and then the `pfxGroup.drawGBuffer` (`worldview.cpp:742–745`); particles are drawn in instances from a buffer without a top buffer (`graphics/pfx/pfxbucket.cpp:998`).
- Tempest can index call with instances without top buffer (`lib/Tempest/Engine/graphics/encoder.h:78–89`). Topology – points, lines, triangles; stripes (`gapi/abstractgraphicsapi.h:98–102`).
- Frame order: HiZ → visibility → G buffer → shadow maps → VSM → light (`graphics/renderer.cpp:853–883`). G-buffer: four goals with and three without cards: without `doMaterialMaps`, there is no ORM goal (`renderer.cpp:1074–1089`).
- The pixel size at depth is already considered for hair: `pixel = 2·depth/(|project[1][1]|·screenRes.y)` (`shader/materials/vertex_process.glsl:416–419`). The vertical angle of the camera is 67,5° (`settings.h:79`):  2560×1440 pixel on 10 m - 0,93 cm, on 40 m - 3,7 cm.

### Wind

- `FoliageWind::scene` (`graphics/foliagewind.h:155–172`) once per frame takes `WorldWind::sample` and puts in UBO direction, the inclination pressure of `wind.z`, the share of the swing of `swing.y` and the jitter head `swing.z`. **Pressure is one number on stage.**
- Shader leaf `foliageBend` (`shader/materials/foliage_wind.glsl:64`) reads these three numbers in rows 89, 90 and 113. Everything else is phases, whole remnants of a tact: with a fixed step, the movement repeats.
- Past frame: `setTime` stores the wind of the past bar (`graphics/sceneglobals.cpp:225–241`, `sceneglobals.h:176–183`, `shader/scene.glsl:57–62` fields), the top considers the past position the same curve (`vertex_process.glsl:386–394`), the pixel writes the difference (`main.frag:895–907, 973`).
- Wind multiplier recording - up to `MaxScale = 4`, tilt with swing limited `BendMaxTan = 0,3093` (`foliagewind.h:38, 47`).

### Light

- The sheet writes the 6 bit clues and lumen strength in `gbufOrm.b` (`main.frag:601–610`, `shader/common.glsl:138–193`); the bit is read only where `gbufOrm.a > 0,5`.
- Readers ready: `direct_light.frag:266–281, 355` adds sun through sheet via `foliageThrough` (`shader/lighting/foliage_light.glsl:15–19`), `vsm_mark_pages.comp:198–204` marks shadow pages for sheet turned from sun.

### What's not

- Grass specimens, camera rings, levels of blade of grass detail.
- Pressure in place.
- The Colors of the Earth Available to Anything But the Earth.
- The boundaries of static objects: the `StreamedVisual` interface does not give them away; the selected items have a spatial index `SpaceIndex<Item>` (`world/worldobjects.h:244`).

## 4. Project

### 1. Where the grass grows

**Field.** Recording the texture of the earth:

```json
"NW_NATURE_WALDBODEN_03.TGA": { "grass": {} }
```

| Number | Default | Limits | Meaning |
|---|---|---|---|
| `density` | 1 | 0–2 | proportion of 320 grasses per m² |
| `height` | 20 | 5–60 | see, height of the main grass; low and the swelling counts from it |
| `clumps` | 1 | 0–1 | the proportion of the area under the slabs, from 10 % |
| `slope` | 35 | 0–60 | degrees; grass does not grow higher, the last 10° thins |
| `edge` | 150 | 0–400 | see the strip near the border where the grass is lower and less frequent |
| `wind` | 1 | 0–4 | multiplier of tilt and swing, as in `foliage` |
| `translucency` | 0,6 | 0–1 | grass-split |

The empty object silences;  `grass` and `foliage` reject the record as it is today. Numbers are parsed by a new `graphics/grass/grassparams.h` header, one call is added to `resources_textures.cpp` next to the header `foliage`.

A record that has only `grass` does not put the `present` material: the parameters of the grass live in `Material` as a separate field, `BK_MATERIAL_MAPS` and the tag in `gbufOrm.a` do not appear near the ground. With the grass off, the ground frame remains the same. The basket of land receives the new `BK_GRASS = 0x10000` flag only when grass is turned on; packed numbers are placed in the free `foliage` field, the size of `BucketGpu` does not change.

**What's reading.** From the smudge of the piece - the positions of the vertices, UV, the material number and the flags of the polygon; from the table of materials - the name of the texture. Reading is what `pack` already does: a grass summary of a piece is taken next to a `chunk.mesh` "package". They're in the report:

- quadrillions of materials with `grass` (positions and positions UV);
- their open ribs are ribs without the adjacent triangle of grass;
- water-triangle.

Grounds with `is_lod`, portals and sectors are not included in the summary. No new reading from the disc. The report lives while the piece is loaded.

**Placement.** The world is covered by a 8 × 8 m (64 per piece grid). A cell is built when there are reports of its piece and eight neighboring ones: a triangle can stick out beyond the boundary of its piece, and an open rib on the seam should find a mate from a neighbor. The two-piece ring is the one that covers it.

Candidates are nodes of the world grid with a step of 5,6 cm and a shift along the integer hash of the node number. The positions of the vertices are rounded to 1/16 cm, the check of the "point in a triangle" and the height of the point are considered in 64-bit integers; the common edge gives a point to one triangle according to the rule of ordered ends. Masks "grow or not" and the rank of a blade of grass are also whole. Therefore, the set of points is the same on Mac and Ryzen, does not depend on the order of loading and on the slicing into pieces. Fractional values (inclination, hue) on the set of points do not affect.

Nothing is stored in the chunks, base and preservations.

**When the task 8 step D3 clean up.** Grass already reads the ground by pieces and looks for pairs of ribs by positions, not by the numbers of the tops of the glued mesh. One thing will change: the table of materials will come from the same place where the landscape takes it.

**Slant.** To 25° - full density, from 25° to 35° grass thins and becomes lower, cooler 35° does not grow. On the pilot 90 % of the land is the meadow 30°.

**Border with the material without grass.** The summation for the cell is the distance to the nearest open rib. To the distance is added noise with a wavelength of about 1,5 m and a sweep of ±0,6 bandwidth. The sum in the `edge` band drops to a third, the density to 30 %, and the blades of grass tilt outward to 45°: the tips hang over the edge at 5–15 cm. The visible edge of thick grass is noise in 0–1,5 m from the ribs of the mesh, at the rib itself there are rare low blades of grass. There are no roots on alien material. If the frames are straight, the 1 question at the end is still read.

**Water.** The point above which there is a triangle of water in the summary is discarded.

**Home.** The grass grows only on landfills with `is_outdoor`. House floors - other materials, flag - second protection. During 2, I check that the meadow landfills carry this flag; otherwise, there is a selection of the material.

**Objects on the ground.** The grass inside a stone, trunk or wall is hidden by a depth buffer: objects are drawn earlier in the same passage. At the foot of the stone, the grass sticks out from under it - and in life. Low pick-up items - in the item 7.

**Limit.** In a world with one mesh (built-in `-benchmark`) there is no grass.

### 2. Grass

**Geometry, without cards and without texture.** The grass is a tapering strip, curved by an arc: links of one length, each turned further than the previous one, the length is maintained precisely.

| Distance | zvenieve | Triangles | Tops |
|---|---|---|---|
| up to 10 m | 4 | 7 | 9 |
| 10–25 m | 3 | 5 | 7 |
| 25–45 m | 2 | 3 | 5 |
| further than 45 m | 1 | 1 | 3 |

The level is selected per cell at its near point: the difference between 7 and 5 triangles beyond 10 m is not visible.

**Incident data - on CPU, on cell, on the working stream.** 16 byte on a blade of grass: place in a cell (by 16 bit on x, y, z), rank, height width, rotation, inclination, bending, number of the bump for phase and hue, UV of the earth (12 bit). Exact layout - in code, no more than 20 bytes.

Why not:

- the top shader from a single hash does not know the height of the ground and the boundaries of the material;
- A computational shader would require the earth triangles on GPU, and the same points on different graphics cards and the alignment test on CPU would disappear.

**Drawing.** Its pipeline: top and fragmentary shader (`shader/grass/`). One static index buffer for four levels; top shader on `gl_VertexIndex` and grass record builds top. On the visible cell - one index call with instances (`encoder.h:78–89`), the parameters of the cell and the number of its first blade of grass go push-constant, `firstInstance` always 0. The challenge is in `WorldView::drawGBuffer` after `visuals.drawGBuffer`, next to the particles.

There are no mashlets and a mesh shader in the grass, so the path without mesh shaders is the same code. In 2, this is confirmed by a key frame that turns off the mesh shaders.

**Screw out.**  CPU selects cells: pyramid of visibility and distance, from near to far. In the ring to 254 cells, in the frame - up to hundreds of calls. Individual blades of grass are not weeded out: excess in rank is compressed into a point in the top shader.

### 3. The Ring

**Numbers to start with.** Radius - 64 m, cell - 8 m. Distance is calculated in three dimensions.

- Up to `d0 = 10 м` - full density, 320 grass grasses per m².
- Further, the share of the remaining - `10/d`, the width of each - `d/10` times more: the width in pixels (about 1,3) and the coating are kept. At 40 m, a quarter of grass blades are about 5 cm.
- Grass is no longer 1,3 pixel by the formula `vertex_process.glsl:416–417`.
- From 48 to 64 m, height and proportion smoothly go to zero.

Cell herbs are ordered by hashed rank: the beginning of the list is a uniform sample. The cell stores the beginning at its near point. In the shader, the blade of grass compares the rank to the share at its distance and decreases in advance: when walking, the blades of grass grow and decrease, rather than appear.

**How the end is hidden.**

- The base of the blade of grass takes the color of the earth under it: gaps between blades of grass do not give the difference.
- The ground material with grass from 24 to 48 m smoothly takes the form of grass from afar and holds it further: the tint of the tips, the matteness and the same lumen strength with the bit 6. Normal grass is three-quarters vertical, so the lumen of the flat earth is almost equal to the lumen of the grass, and the evening glow does not break off at 64 m.
- The 6 bit is read only when the `gbufOrm.a` (`direct_light.frag:271`) label is labeled, and the label is binary and includes the glare of its material (`direct_light.frag:344`). To 24 m was not a step, the ground with the flag `BK_GRASS` writes the mark at any distance: near the roughness of 1 and zero lumen, then both numbers smoothly go to the values of the grass. Closer, this adds a weak matte glare to the ground; if it is visible, I check with a couple of frames of the meadow: with a flag, but without blades of grass, and without a flag.
- The Earth Branch is under the flag `BK_GRASS` in the new file included; without a flag, the shader of the earth goes the same way.

**Where does the earth come from.** The grass pipeline binds its own texture of the earth material (`Material::tex`) and reads it in the top shader by the UV root at a rough level (4–5: 16–32 cm). Smears of yellow and green turn into grass patches. `antitile` would break the match;  `NW_NATURE_WALDBODEN_03` doesn't have it.  `grass` and `antitile` recordings together are rejected.

**Camera above or along the field.**

- From height: distance three-dimensional, the attenuation strip is visible by the gradient of the grass height on the already painted earth. Above 64 m above the ground there is no grass, the ground is painted.
- Along the field at a small angle: the tips are visible; rare wide blades of grass overlap each other, the distant land of the same tone.

### 4. The view of the wilderness

**Spots.** Integer noise with wavelength 4–8 m divides the meadow:

| Spot | Share of area | Height | Density |
|---|---|---|---|
| barren | 8–10 %, spot 0,5–2 m | — | 0 |
| grass-weed | near 25 % | 5–12 cm | 0,7 |
| basic | near 55 % | 10–30 see, median 20 | 1 |
| squirrel | near 10 % | 30–50 cm | to 2 at the core |

**Cottons.** World grid centers with a step 75 cm and hash shift. The grass takes the height multiplier, inclination direction, shade, dryness and swing phase from the nearest center, and it itself moves to the center at 20–50 % of the path. To the edge of the bud, the grass is lower.

**Grass.** The width at the base of 0,8–1,4 cm, in the 1,2–2 cm, to the tip comes down at the point. Inclination from the 10–35° vertical, tip bent further.

**Colour.** The root is the color of the earth × 0,55. The tip is the color of the earth × hue: from green (0,95; 1,15; 0,70) straw-to-straw (1,25; 1,15; 0,75) squishy. Shading in the AO channel – from 0,35 at the root to 1 at the tip. Roughness 0,92. Normal: three-quarters is the normal land, a quarter is its own, rounded across a blade of grass.

**How to judge.** According to `meadow-1..4`, foot-view and `meadow-walk` clip: is the meadow read by spots, not by a lawn or carpet of cards; does the gamma of the original hold; do the buds look like bodies. Numbers of spots, heights and shades - the first candidates of the editing circle.

**Swabs under the grass.** The texture of the earth is not repainted. I will answer by the frames whether the painted strokes are read under real blades of grasses of the ground, and I will write down what you see.

### 5. Wind

**The rule is as is.** Slope on the head, own swing, trembling (`foliagewind.h`, `foliage_wind.glsl`). Length of leaf - length of blade of grass: swing 1,4 Hz at 20 cm and 0,95 Hz at 40 cm according to the same formula. The blade of grass has no wall: the wind is world-wide, without turning along the cliff. The core of the rule (tilt, swing, shaking in place, length and wind) is carried out in the common functions, which are called both `foliageBend` and blade of grass; the number of the list does not change.

The size of the number is the same as the number of the (sheet multiplifier `wind = 1`):

| Grass | Between gusts: tilt, swing | In gust: tilt, swing |
|---|---|---|
| 20 cm | 0,2–0,9 cm, ±0,9–1,2 cm | 2,4–3,3 cm, ±1,3 cm |
| 40 cm (kidney) | 0,4–1,7 cm, ±1,8–2,4 cm | 4,9–6,5 cm, ±2,6 cm |

At 10 m, the gust is 3–7 pixels of inclination. The swing tilt rule limits 17° (`BendMaxTan`), and the record multiplier does not raise this ceiling: with `wind = 2`, the swing increases, and the slope rests on the ceiling 11°. So the "grass lay" rule as it is gives restrained - 3 question at the end. The herbs of the bud divide the phase with a small shift: the bud moves the body.

**The Running Front.** The pressure, the share of swinging and the pressure of tremors are taken not on the beat of the frame, but on the tact `t − z/c`:

- `z` — position coordinate along +Z, the world's average wind direction;
- `c` = 5 m/s - between the average wind (about 2,9 m/s) and the peak gust (5,65 m/s).

The axis of delay is constant. The wind direction walks at ±19°, and the axis in the current direction would be chalk sideways faster than the front itself: a kilometer from the beginning of coordinates - up to 18 m / s. The tilt of the blade of grass is still in the current direction.

The field at any moment is a pure running wave `P(t − z/c)`. CPU once per frame counts in `double` two phases of the wind formula, folded in one turn, and puts in the UBO; the shader subtracts `z` multiplied by constant from them, and considers speed, pressure, swing and trembling the same formulas. This is a repetition of the `WorldWind::sample` speed formula in GLSL and its mirror on the CPU. The test holds the mirror on `WorldWind::sample`: at zero latency and on a shifted bar, the values coincide.

New fields `SceneDesc` two `vec4` this one and one for the last one. `worldwind.h` change. The fabric and tilt of whole objects read `WorldWind` themselves and remain as they were. With the wind of the world turned off (even 4 m / s), there is no front.

**Bundles of edges.** `foliageBend` receives the pressure of the same calculation at the beam location (`mat[3]`): the three numbers of the scene are replaced by three numbers of the place. On the `z = 0` axis, the result is equal to the current one; the previous `FoliageWind::bend` test vectors remain. The price is two sinuses and the root on top; peer `scripts/perf.sh rock`.

**Repeatability.** Everything is a function of tact and place. Phase counts from the whole stroke, delay from the stationary coordinate.

**Past situation for TAA.** Travinka considers himself a second time with the phases of the past tact (including the two phases of the front) and the same data instance. Everything that depends on the camera — width by distance, share by rank, turn to the viewer — is taken from this frame in both calculations: the vector of motion carries only the wind, the camera movement gives `reprojectClip` (diagram `prevStatic`/`prevDelta`, `vertex_process.glsl:424–433`). A stroke jump of more than a second already cancels the difference (`sceneglobals.cpp:234–237`).

**Stand team.** `foliage wait-gust` there's a rush of scenery tonight (`testbench_foliage.cpp:15–29`). With the front, she's waiting for a rush to the camera.

### 6. Light

- **Pixel grass** writes a fragmented shader of grass: color, normal in the former encoding, AO, roughness of 0,92, lumen strength in `gbufOrm.b`, `gbufOrm.a = 1` label, 6 bit in alpha color, motion vector. The G buffer layout does not change: the 6 bit and channel already mean the sheet.
- **Light through the grass** — line-line `direct_light.frag:266–281, 355`. When the sun is in 15° above the horizon and almost vertical normal multiplier - about 0,6 from the strength of the recording.
- **Shadows.** Takes through a shared deposited light: the shadow of a tree and hero falls on the grass. It does not discard: there is no grass in shadow maps and VSM. The shadow between the blades of grass replaces the shading from root to tip.
- **HiZ tracing.** There is no grass in HiZ, it does not obscure anything. Tracing structures do not: with `-rt` and `-gi` keys (default switched off), GI and traced reflections see bare ground.
- **Screen effects** — SSAO, fog, reflections in screen space - see grass as any G buffer pixel.
- **Without his cards** (`doMaterialMaps` ) no `materials.json` records, no ORM target - no grass.

### 7. Readability

- **ruts.** The road is another material, the grass does not grow on it. To her grass is lower and less frequent on the 1,5 m band; the tips do not hang further than 15 cm. The grass strip between the ruts remains a pattern of the road's texture.
- **Stones.** Meadow boulders above grass; the depth hides the grass within them.
- **Ferns.** Above the main grass (60–100 cm); pitch-to 50 see, they don't close.
- **Selected plants and objects.** There's a cheap way. Before building a cell, the main stream takes objects within `SpaceIndex<Item>` and gives circles to the working stream. In the circle 35 cm grass is not higher than 8 cm, to 80 cm returns full height. The number of blades of grass does not change, the price in the frame is not. After selection, the bald spot remains until the cell is reconstructed; putting an object in the grass does not lower it. I would like to ask you to do 2 (question 4).
- **Static items** (stones and trunks). Downgrading around them would require their boundaries when building a cell: `StreamedVisual` doesn't give them away, items stream later than the ground, cells would have to be rebuilt. I'm not taking it into this task.
- **Bodies and abandoned items** in the buds to 50 cm are visible worse. It's the limit, it's not solved here.

### 8. Switches

- Included by default.
- Stands: `JIVAT_GRASS=0` - no grass and no `BK_GRASS` flag at the ground.
- Players: `[INTERNAL] grass=0|1|2` modeled on `foliage` (`settings.cpp:165–167`, `renderer.cpp:322–329`): 0 - off 1 - radius 40 m 200 grass-block on m² 2 - complete (default). One line in the journal at launch.
- Line in `docs/features/engine-render.md`.
- **Metal.** I don't collect on Mac. Unverified remains: reading the texture in the top shader, the buffer of instances in the top stage, index call with instances without a top buffer. `firstInstance`  0 is always the way to go.

### 9. Price and fencing

Goal — RTX 3080, 2560×1440. Estimate by the numbers of 3, without stain masks (upper boundary):

| The magnitude | The whole ring | In the frame (corner 100°) |
|---|---|---|
| grass-block | about 1,0 million | about 300 thousand. |
| triangle | about 3,6 million | about 1,0 million |
| top-shader launches | about 6 million | about 1,7 million |

- Buffer of instances: up to 2,5 million blades of grass, 40 MB.
- Nearby cell – 20 thousand grass grasses; construction - units of milliseconds on the working stream.
- Running at 5 m/s: a new series of cells once in 1,6 s, around 10 MB on rearrangement and unloading. Unloading is in portions to 0,5 MB per frame.

**Fence:** grass adds no more than 1,5 ms GPU on the most dense meadow; when the camera enters new cells, there is no jerk (worst `meadow-walk` frame with and without grass). The main risk of the price is small triangles and overlap at a small angle.

**If it doesn't fit in**, pens orderly:

1. one triangle with 30 m, not with 45;
2. radius 48 m: grass grass is smaller by 40 %;
3. density of 220 per m².

What I got in, I'll tell you the numbers; next Quality Step (Denseness 480 perm - about +50 % of the) price – for the decision of the leading.

### 10. What the rest of the vegetation will take

- **Pre-arranged objects, bushes (B5):** buffer of instances by cell, selection of cells, rank and smooth decrease with distance, base color from the ground.
- **Trees and bushes:** pressure in place - the crown gets the same front of the gust; traffic-core.
- **Land summary of the piece** (triangles on materials, open edges) - the basis for baked arrangement and for the boundaries of materials.

### 11. Motions of taking 2

New `scripts/bench/landscape-meadow.bench` test bench, cap like the one `landscape-pilot.bench`. Before each frame, a new `grass wait` team waits for the ring to be built and writes the number of blades of grass to the magazine. Clips - pairs "off | on", left half with `JIVAT_GRASS=0`.

The road is from `NW_TAVERNE_TROLLAREA_03` (x 419 m z −4 m) to `_05` (x 428 m z 16 m) – under 23° to +Z, that is, almost along the gust front coordinates (– from the gust front `reports/navigation/2026-10-16-roads/raw/roads-graph.json`).

| Type | Camera and time |
|---|---|
| `meadow-walk` | hero step from `_03` to `_05` (22 m), game camera followed, 12 s, noon |
| `meadow-gust` | the camera stands at `_04` at a height of 70 cm and looks across the road to the east: the front goes through the frame from the side; 22 c, beginning beyond 5 c until the arrival of the `foliage wait-gust` gust, noon |
| `meadow-eve` | the camera is at a height of 60 cm and looks at the low sun through the grass, 8 s the light; hour (19:30–20:15) and the point - on the first frame |
| `meadow-turn` | gaming camera at `_03`, full rotation per 12 s, noon |

Pairs: four types of `meadow-1..4` as in `landscape-pilot.bench:165–184`; view from above and from a distance (camera at 12 m above the ground, 40 m from `_04`, tilt 30°: end of the ring in the middle of the frame); hero; pick-up plant or stone in the grass (place - on the first run); night `meadow-2`.

Measurement: `meadow` 's place in `scripts/perf.sh` - the camera at a height of 60 cm looks along the meadow so that the entire depth of the ring is in the frame.

## 5. Acceptance

According to the conditions of the task: judgment on each clip and frame in simple words; numbers "off/on" for two alternating runs; engine-test; single-round. Not accepted the second round – stop with analysis of the cause, without a third selection.

**Tests.**

- Recording: silences, limits, refusal; A record from one `grass` does not make "material with its" cards (extension `material_texture_test.cpp`).
- Placement (`gothic-grass-test`, new): the checksum of points is equal to the one recorded in the test; no point on foreign material, steeper than the slope, under water; number of points follows area and density; slicing one field into pieces in two ways gives the same points.
- Latency pressure mirror: coincides with `WorldWind::sample` on shifted stroke; on the `z = 0` axis, the `FoliageWind::bend` vectors were former.

**Footage without grass doesn't change.** Six species without grass materials are compared in pixels with assembly to editing at the same bars as in live foliage. Separately - meadow with `JIVAT_GRASS=0` vs. set without recording.

**A path without mesh shaders** —  `meadow-1` frame with key switching off.

## 6. Risks

1. **The flickering of thin, distant grass under TAA.** Pens: lower width in pixels, fraction in distance. I'm looking at `meadow-walk` and `meadow-turn`.
2. **Price of small triangles and overlaps** low-angle. Pens - in the paragraph 9.
3. **The glare of the ground under the flag `BK_GRASS`** (point 3 draft). If it is visible, the spare path is the lumen of the far earth without a mark of a separate branch of light; it's an edit `direct_light.frag`.
4. **Swabs under grasses.** A painted grass of a different scale can be read double. Texture is not repainted; I'll write it down.
5. **Color from rough texture level** can average the spots in a smooth tone. Pen - level.
6. **gust wave weak.** The rule as is puts a blade of grass 20 cm on 2,4–3,3 cm: on 10 m it is a 3 pixel, on 40 m it is less than a pixel, and the front there is visible only by light. If the wave is not read, the circle of editing is the slope of normal in pressure and its ceiling of inclination at the grass (question 3).
7. **Bundles of edges under the front.** Accepted clips of live foliage filmed with the pressure of the scene. The movement of the beam is the same, only the time of arrival of the gust changes; check the price of `perf.sh rock` and one reshot clip edge (question 5).
8. **SSAO grass-fed** may give a dark border. I'm looking at the staff.
9. **The leap in the construction and unloading of cells.** Fence is the worst frame `meadow-walk`.
10. **Repeatability of test bench frames.** Cells are built in the background; without `grass wait`, the frame would depend on readiness.
11. **Metal** not verified (paragraph 8).
12. **Summary on the main stream.** Nearby pieces are packed synchronously; removing a summary adds work to loading a piece. Measuring with a loading probe.

## Conditions of stay

None of them were hurt:

| Conditions | What the project does |
|---|---|
| top-up existent | change; grass has its own copy buffer |
| layout G-buffers | change;  6 and `gbufOrm.b` bits are used in the same sense |
| piece-format `world.json` | read as is |
| base-print | no; placement |
| protocol, preservation | no |
| `worldwind.h` | readable; speed formula repeated in shader under the test |

Next to the border, at the presenter’s discretion: `SceneDesc` grows by three `vec4` winds and one `vec4` ring; `foliage wait-gust` starts counting the gust of the camera.

## Questions to the moderator

The host answered all six: [decision-making 2](#leading-decisions-on-the-move-2). Questions left as asked.

1. **Roots at the edge of the road.** The project holds the "no dot on someone else’s material" rule: the boundary is softened by noise, tilt and overhanging. If the ribs straight of the mesh on the frames are read, the circle of editing is rare low blades of grass with roots up to 35 cm behind the edge, on the neighboring ground. It's an exception to the rule and the test. Allow in advance or decide on the staff?
2. **Front of the gust:** constant speed 5 m/s along +Z, the axis does not walk with the direction of the wind. Confirm.
3. **The power of the gust.** The rule as is tips the blade of grass in a gust at 7–9°, the tilt ceiling with a swing — 17°. If the wave on the frames is weak, you need your ceiling for grass (for example, 30°): this is an edit of `foliagewind.h`, the number of the sheet does not change with it. Allow such a circle of editing in advance or first show the footage?
4. **Lowering grass around selected items** — proceed 2?
5. **Re-shoot one clip of the edge** under the running front in addition to `perf.sh rock`?
6. **Quality setting** `grass=0|1|2` — in this volume or only the switch?
