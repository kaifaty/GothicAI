# Port boxes again: according to the plan

21 october 2026. The user watched the set of the market: boxes do not read like wooden boxes of Gothic, it is "boxes of Gothic Counter-Strike". Rework two visuals from scratch on the skill of [`object-design`](../../../.agents/skills/object-design/SKILL.md): a single box `NW_HARBOUR_CRATE_01` (pilot) and a bunch of `NW_HARBOUR_CRATEPILE_01` (boxes market kit). This is the first object made on this skill.

## What was wrong

![The original and our box in the game](../2026-10-market-set/rework-game.jpg)

Bottom row of sheet: original on left, our pile after two passes of colour on right.
- **Original** it's just cubes, and the pile also has them pressed into each other. But the color is the same family as the courtyard around: olive-brown tree, dark mud, patches of moss, as on the wall and between the stones of the paving stones. The frame of bars and boards are only drawn and from a distance almost not visible.
- **Our box** repeated the drawn frame with pure even geometry. He got all eight corners of iron, which the original does not have. Wood is a gray pilot tiles stretched to the middle color of the original. The light edges circle each box. All the boxes of the heap of the same kind and tone and stand exactly.

## Design intent

**Common for port and market boxes.** One tree is a coarsely sawn pine, dark, warm, with an olive hue from dampness. One dirt is almost black in joints and crevices. One moss is green, on the lower boards and in the cracks of the upper ones. No paint or inscriptions.

**Role in play.** Decor and places of shelter. The boxes tell the player that it is a poor port through which the goods go: they are dragged between the ship, the warehouse and the market, loaded again and again, not repaired until they fall apart. It's not MOB, you can't open it.

**Place.**
- Single box - 105 copies: rows at the pier and warehouses of the port, next to the barrel, the cove of rope, bags. Often in the shadows or in a semi-dark warehouse.
- Pile - 132 copies, of which 5 on the market: corners of courtyards near the walls of hewn ochre-brown stone, on pavers with moss and grass in the seams. In the daytime, in the sun and in the shadow of the wall.
- The player passes by in 3–10 m. From above, boxes are visible from stairs and walls.

**Save.**
- Color of the original: dark warm tree with olive tint, dirt, moss. The box is the same color family as the wall and the pavement.
- The design drawn from the original - bars and boards - as a rough carpentry work.
- Sloppy pile: boxes shifted, not in line.

**Improve.**
- Real boards and bars instead of painted; box sizes in the pile; boxes don't fall into each other.
- Traces of life: a knocked corner, a cracked or replaced board, one box has a lid shifted.

**Origin and construction.** The boxes made the port carpenters out of what was.
- Boards 2–2,5 cm, width different, 12–25 cm, edges uneven, slits up to a centimeter.
-  6–8 × 3 cm at the ends. The ends are just superimposed on each other and nailed, without washing on the mustache. On long faces - one or two transverse slats or nothing.
- Nails with dark forged hats, two or three at the end of the board.
- Some boxes have rope handles on their ends. There is almost no iron: one or two forged strips for the entire port, not corners on each drawer.
- Single box sizes – by target: 1,2 × 1,0 × 1,0 m. There are three or four sizes in the heap: about 1,2 × 1,0 × 1,0, 0,9 × 0,7 × 0,7 and 0,6 × 0,5 × 0,5 m; a heap of 3,1 × 2,1 × 2,9 m.

**How old it is.** The corners and upper edges are erased and darkened by hands and drag. Down damp, dark, with moss. The top is slightly gray in the sun, but dirty. The lighter and the darker is (the lighter)and the (lighter).

**Colour in words.** Darker walls, warmer gray, with olive tint; slug-block; moss-sea. Original number – limiter: average linear RGB facets 0,0588 / 0,0482 / 0,0244. Matte, no light edges.

**What to avoid.** The same level frame on each face, iron corners at all corners, clean gray wood, all boxes of the same size and tone, smooth stacks, light edges, a view of a container for transportation.

## Concepts

Three options of the heap in its place - the corner of the courtyard by the stone wall - fresh Codex thread with `image_gen`, only the text of the plan above. Choice of option by user. According to the selected option, views are made for the model of the heap and single box and the common tiles of the tree, then the models and verification in the game. PNG — in `~/.codex/generated_images/01a15b58-…`; they will be included in the register together with the types of the selected option.

![Three options for a pile of drawers in the corner of the yard](concepts.jpg)

1. **Board-boxes without frames.** The boards are nailed to the bars from the inside, on the covers two transverse slats. The roughest and quietest version, closest to the original in character: the pile merges with the courtyard. The stack came out in steps, smoother than asked.
2. **Bounds on the ends, rope handles.** It is most pronounced as "boxes for goods". The frame here is rough carpenter and only on the ends, so it is far from the game box. The top drawers are stiff as requested.
3. **Mixed.** Boxes of both kinds, one on the side with straw scattered, one has a forged strip on the lid. The most lively, but also the most colorful, and the straw would have to be made in a separate detail.

In all three versions, the tree is dark brown and warm, moss is below, and the color of the same family as the wall and pavement. Ted himself noted where it came out smoother than asked, and where there is a light contour on the edges. In the model and atlas it is rectified: edges without light trimming, a bunch of careless.

## Choice and palette

The user chose the 2 option: frames of bars on the ends, rope handles. But the color of all three options in the scene does not fit: the tree is red, honey, the wall is golden. In the game, the courtyard is much darker, colder and paler.

The palette was shot with numbers from the frame of the game, where the original stands in the corner of the courtyard (`own-mesh-market`): the average sRGB areas, light and dark quarters. The generator went only these numbers, the frame — no.

| What | Average | Light | Dark |
|---|---|---|---|
| silkbox | `#302A1E` | `#52472F` | `#141211` |
| shadow-wall | `#2C241E` | `#594531` | `#131213` |
| wall | `#423524` | `#5D4B31` | `#2D241A` |
| pavement | `#5C5231` | `#837751` | `#2D2B17` |
| moss | `#495523` | | |

The output is recorded in the `object-design` skill: the generator draws warmer and brighter than the game, so the color of the concept is set by the numbers from the stage.

## Models

![Concept and model with its own atlas](models.jpg)

Both visuals build one common box — [`harbour_crate.py`](../../../scripts/content/mesh3d/blender/harbour_crate.py):
- on the ends of the corner racks 8 × 3,5 cm on top of horizontal boards and a rope handle between them;
- on long faces horizontal boards of different widths and one vertical bar in the middle;
- board-cover;
- slit-box;
- wear geometry: different width and slope of boards to 0,6°, boards protrude or recessed at 2 mm, one board is broken with a hole on the box, one board of the cover is shifted.

There is no metal except for the hats of nails in a single box.

| Visually | Script | Triangles (budget) | atlas |
|---|---|---:|---|
| box `NW_HARBOUR_CRATE_01` | [`crate.py`](../../../scripts/content/mesh3d/blender/crate.py) | 826 (1500) | 2048 |
| pile `NW_HARBOUR_CRATEPILE_01` | [`crate_pile.py`](../../../scripts/content/mesh3d/blender/crate_pile.py), 8 nailless drawers | 3772 (6000) | 2048 |

The layout of the pile is taken from the concept. Three boxes are in front: a small end with a handle, a long one with a lid shifted, a long one on the right. Two are standing behind, three are on top, two of them are tilted.

Zones: boards, bars, rope, a single box has nails. Pilot's Iron Zone Remains Target, but Not Used. She's holding an old generator test that's waiting for two metal zones at the box.

**Tiles of wood** — new, `image_gen` according to the text of the plan: four rough sawn pine boards on 0,4 m tile, dark olive, with saw marks, knots, dirt in cracks and mold (`mesh3d-market-tile-wood-crate`). The color is already its own, so the atlas is strengthened around 1, and not stretching the gray tile to the average, as before. The purpose of the atlas is the proportions of the color of the original, a third darker: boards 0,038 / 0,031 / 0,016.

Two tiles lessons, both seen on atlas render:
1. **Stitching strips.** Each board of the model takes exactly one tiles board, a quarter of the width. Crosslinking on both axes cuts the overlap and stretches the picture: the joints left 256/512/768 to 292/585/878 pixels, and each board of the model caught a strip of the neighboring. Tile is sewn only along the fiber (`axes: v`): across the board of tiles never passes into the adjacent.
2. **A light board on every fourth.** "Replaced" light tiles went to every fourth board of the model: stripes came out. The new `equalize` key in `market_tiles.py` brings four tiles to one middle color, and the different tone of the boards gives the satin (`tone_spread` 0,14). Seam between satin boards weakened (`seam_dark` 0,3), top burnout removed.

## In game

 [`own-mesh-market`](../../../scripts/bench/own-mesh-market.bench) booth on Ryzen with reassembled root set: replaced all 21 mesh, no original is open, used 43 of their (key the boxes added rope).

![In the game: original, boxes before rework, according to the plan](game.jpg)

On top is a pile in the corner of the courtyard, on the bottom are single boxes in the dark corner of the port, next to a barrel and a cove of rope.
- **Read like wooden port boxes:** ends, boards, rope handles. There are no grey boxes with corners anymore.
- **Color of the same family as the courtyard and original:** bald-grey. Our boxes are a little cleaner than the original: it has dirt and moss painted on all sides.
- **The layout of the pile is from the concept, not from the original.** The original has a high heap on the left, at the corner, and we have a high heap on the right. The user left the layout of the concept.
- **Single box** standing in the deep shadow of the warehouse; it's a little lighter than the original, like the next barrel.

Before the test, the pilot package of the barrel and the box is divided: the barrel is `pilot-barrel`, unchanged; box — `crate`. The rope of a single box sounds and collides like a tree: for pilot targets, old generator tests only allow WOOD and METAL groups, and small handles are allowed. A bunch of ropes have a group UNDEF.

Checks: `test_concepts.py` and `test_measure_targets.py` — 31 passed; `blender/test_geometry.py` — 46 passed.


## Color on visible edges

21 october 2026 of the year, after [#361](https://github.com/kaifaty/GothicAI/pull/361). That PR removed the glare of the rough wood, which added gray film to its materials. He also showed that the render gives a heap only 6–7% brightness ([report](../../engine/2026-10-21-rough-specular/README.md)), and the main reason for the light gray boxes is atlas.

**What was wrong.** `bake_atlas.py` this led to the target of the average texel zone throughout the sweep. The boxes in the area of the boards included a dark box behind the cracks, and the inside of the boards pressed against it, and the ends of the boards under the racks. This is a 53% rollout of a heap with a texel around it 0,012. The average Texel matched the goal of "a third darker than the original" (0,038 / 0,031 / 0,016) due to the edges that are not visible in the game. The visible boards came out 0,069 / 0,057 / 0,030: 1,9 times lighter than the target and 1,2 times lighter than the original.

**Work completed.**
- **The box is its zone `OWN_PROP_WOOD_INNER`**, like the inside of a chest. The zone is recorded for both visuals (`market_targets.py`, `measure_targets.py` and their JSON) and `harbour_crate.py` builds a box in it. The zone has its own purpose: almost black dirt, which is visible only in the cracks and in the hole of the broken board.
- **Boards and bars are measured on open teksels.** The new `measure_ao` atlas key sets the zone threshold of baked AO: the average is considered only for Texels with AO not below the threshold, that is, on the edges open outwards. The whole area is still getting reinforced. Boxes have a threshold 0,5. So the measurement gets 49% texels of the boards of a single box and 43% at the heap, at bars - 69% and 59%.
- **The target is the color of the original in the frame, not its average texel.** There were two passes.
  - First: the purpose of visible boards is the average Texel of the original 0,0572 / 0,0469 / 0,0238. The brightness converged, but the color remained greyer than the original: B/R faces 0,38–0,44 vs 0,28–0,36.
  - The second: blue ×0,80, green ×0,94, red ×0,966. The brown color of the original in the frame gives the distribution of its texture (dark dirt, moss), and not the average: a smooth albedo with the middle texel of the original on our mix reads even more gray (B/R 0,42–0,50).

| Zone | The goal was (all over the sweep) | Target now | What's measured |
|---|---|---|---|
| board | 0,038 / 0,031 / 0,016 | 0,0553 / 0,0426 / 0,0184 | tex AO ≥ 0,5 |
| bars | 0,033 / 0,027 / 0,014 | 0,048 / 0,037 / 0,016 | tex AO ≥ 0,5 |
| box | (board-site) | 0,011 / 0,0085 / 0,0037 | zone |

Average Texel Boards throughout the sweep now 0,0286 / 0,0221 / 0,0095 in the heap and 0,0309 / 0,0238 / 0,0103 in the single box below the previous goal, because on average, the inside out and joints are again sitting. Geometry unchanged: 3772 and 826 triangles, bbox same. The nails and the ropes have the same goals.

### In game

 [`own-mesh-market`](../../../scripts/bench/own-mesh-market.bench) booth on Ryzen, `main` assembly with #361. Four Roots: Originals (`JIVAT_CONTENT=`), `main` set, control and set with new atlases. Roots differ only in boxes. Census set with `main` and new atlases: all 21 mesh replaced, originals of these visuals not opened.

**Controlling** — our mix of heaps with an even albedo equal to the average texel of the original (`#443D2B`). The cubes of the original stand in the shadow of the wall, and our boxes are in places in sunspots, so a direct comparison of the faces confuses light with color. The control shows what the color of the original would look like on our faces in the same light.

![Pile: original; set main; control; new-atlases](game-retune.jpg)

Median faces of the heap, linear RGB of the frame: brightness, G/R, B/R. The rectangles on the edges of the 800×600 frame, our three roots are the same.

| Fringe | Set with main | Controlling | Now | Now/control/ |
|---|---|---|---|---:|
| top, front (shadow) | 0,0559 0,77 0,39 | 0,0341 0,78 0,46 | 0,0329 0,75 0,36 | 0,96 |
| top, left (shadow) | 0,0446 0,63 0,33 | 0,0442 0,65 0,34 | 0,0414 0,64 0,34 | 0,94 |
| top, sloping (sun) | 0,1160 0,75 0,37 | 0,0650 0,77 0,42 | 0,0676 0,71 0,30 | 1,04 |
| top, small (sun) | 0,1016 0,73 0,37 | 0,0577 0,78 0,42 | 0,0586 0,72 0,32 | 1,02 |
| sideways | 0,0593 0,77 0,36 | 0,0378 0,79 0,43 | 0,0356 0,74 0,34 | 0,94 |
| sideways | 0,0540 0,79 0,43 | 0,0303 0,80 0,50 | 0,0309 0,72 0,37 | 1,02 |
| side, top right | 0,0850 0,75 0,36 | 0,0450 0,78 0,43 | 0,0498 0,74 0,33 | 1,11 |
| side, lower right | 0,0608 0,78 0,37 | 0,0362 0,81 0,46 | 0,0369 0,74 0,35 | 1,02 |

The edges of the original are different, so only the ranges on the top five and three side faces: upper 0,040–0,049, lateral 0,028–0,037, G/R 0,70–0,77, B/R 0,28–0,36.
- **Brightness.** The `main` set was lighter than the 1,6–1,9 control by a factor of one face in deep shadow. Now he's 0,94–1,11 times out of control. Shadowed faces are in the range of the original: top 0,033–0,041, side 0,031–0,037. The sun's edges are lighter than the original, as is the control: it's light, not atlas.
- **Colour.** G/R 0,71–0,75  B/R 0,30–0,37 – as in the original.  `main` had 0,73–0,79 and 0,36–0,43, and 0,77–0,81 was controlled 0,42–0,50. The shadow on the left wall is green in both versions (G/R 0,64).

**Single box** it's in the dark corner of the port, shot `nw_harbour_crate_01_2`. The edges are around 10 from 255 to sRGB, so you can't measure the color on them, only the brightness. On the sheet, the footage is lightened three times.

![Single box: original, set with main, new atlases (×3 brightness)](crate-retune.jpg)

| Fringe | Original | Set with main | Controlling | Now |
|---|---:|---:|---:|---:|
| top | 0,0047 | 0,0064 | 0,0051 | 0,0051 |
| sideways | 0,0037 | 0,0052 | 0,0041 | 0,0041 |
| sideways | 0,0041 | 0,0048 | 0,0040 | 0,0041 |

The `main` set was lighter than the original 1,2–1,4 times, now in 1,0–1,1, level with control. The first frame of the box (`nw_harbour_crate_01`) on this test bench is black and the original: the camera is in the wall.

### Remaining work

- The original mud and moss are painted with spots on all sides. Our boxes are the same tone, but cleaner. It's a design, not a color of the atlas.
- The box occupies almost the same space in the atlas as the board (324 thousand Texels vs. 655 thousand for the heap): the sweep gives all faces one density. The box is visible only in the crevices, its islands can be reduced and give place to the boards.

### How to reproduce

Tile - `market_tiles.py --spec blender/crate-tiles.json` (a copy added for the `own_prop_wood_inner`). Build and baking both boxes – `crate.py`, `crate_pile.py` and `bake_atlas.py` with their `*-atlas.json` as above. Here they went to Ryzen with one `gq batch` (6 streams, 4 GiB, about 10 minutes). Then `pack_prop.py`, `market_pack.py` and test bench:
`BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN JIVAT_CONTENT=<корень> scripts/bench.sh own-mesh-market <out>`.
To control the albedo, the atlas is replaced by a smooth color `#443D2B` before `pack_prop.py`.
