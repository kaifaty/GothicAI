# Chorinis Market Set: The First Integrated Set of Stage 2

20 october 2026. The first set of 2 [content-plan](../../../docs/own-content.md#stage-2-objects-and-construction): 21 visuals that close the 80% market area items `NW_CITY_MERCHANT`. This is 136 from 170 vob district by [comb-record](../2026-10-world-meshes/README.md). The census first suggested a canal area, but it's a sewerage system under the city; the user replaced the market (#328).

All models are built according to skill [`blender-3d`](../../../.agents/skills/blender-3d/SKILL.md):
- original → Idea with Words and Numbers;
-  `image_gen` concept in text only, in a separate thread Codex;
- piecewise Blender;
- atlas of 1 tiles in the color of the original measurements;
- play-test.

 3D neural networks were not used. The pixels and tops of the original did not fall into the `image_gen`neither Blender. From the original, only numbers were taken: bbox, origin, number of triangles, average color of textures and individual dimensions of parts. I also watched the pictures in the game.

The set is outside the content work folder and is not enabled by default. Including is decided by the user.

![Concept and model with its own atlas for 19 subjects](models.jpg)

On the left is the `image_gen` concept, on the right is the model with its atlas. The group of barrels and a bunch of boxes of their own concept is not: these are lightweight barrels and boxes built by their code (`barrel_group.py`, `crate_pile.py`) on the model of the barrel and the pilot’s box.

![It was and has become: a gun barrel, a pointer, a lamp, a group of barrels, ropes, a candle](market-1.jpg)

## Who built what

- **Hosting session** ("Stage 2: their static mixes in glTF"), 13 items: trolley, group of barrels, pile of boxes, carpet, ropes, log, candle, lamp, shield with crossed swords, bags, barrel with weapons, bundle of blades, wolf head.
- **Session "Market: furniture and windows in the market Blender"**, 6 objects: cabinet, counter, window from the street, window from the inside with curtains, sign, shed counter. Her notes on each subject are in the general session folder `market-set/<item>.md`.
- ** `NW_HARBOUR_BARREL_01` barrel and box `NW_HARBOUR_CRATE_01`** — pilot ([barrel](../2026-10-barrel-from-concept/README.md), [box](../2026-10-crate-from-concept/README.md)). The barrel is included in the `pilot-barrel` package without changes. Box and a bunch of 21 boxes October [rebuilt as planned](../2026-10-crates-redesign/README.md), they have their own `crate` packages and `crate-pile`.

## Objects

`NW` — copies in Khorinis, `рынок` - in the area. Triangles – the original and us budget (from the goal).

| Subject matter | Visually | NW / market | The original version of (our budget) | Atlas, cover | What's better than the original |
|---|---|---:|---|---|---|
| sledge | `NW_CITY_CART_01` | 40 / 2 | 760 → 1528 (3000) | 2048, 26% | boardwalk with cracks, railings on racks, wheels with spokes, hub and tire, bellowed on the ground, iron corners |
| barrel-group | `NW_HARBOUR_BARRELGROUP_01` | 55 / 6 | 660 → 5760 (6000) | 2048, 22% | pyramid 5-4-3 of lying barrels: rivets in separate parts, four hoops, drowned bottoms, wedges |
| pile | `NW_HARBOUR_CRATEPILE_01` | 132 / 5 | 135 → 3772 (6000) | 2048, 29% | 21 october [designed](../2026-10-crates-redesign/README.md): eight port boxes with ends and rope handles, lid shifted, broken board |
| carpet | `NW_CITY_CARPET_03` | 32 / 2 | 50 → 480 (600) | 2048, 76% | your drawing (view from above your concept), fringe, curved corner |
| rope | `NW_HARBOUR_ROPE_01` | 47 / 6 | 177 → 3928 (4000) | 2048, 14% | two coves of rope in a spiral, the second lies on the first, the ends |
| pollen | `OC_FIREWOOD_V3` | 12 / 3 | 438 → 1968 (3000) | 2048, 28% | 90 logs (round, halves, quarters), bark, ends with rings around the core |
| candle | `NW_CITY_CANDLE_01` | 157 / 5 | 124 → 2532 (2700) | 1024, 30% | iron plate with a ring, thick candle, eight streams with drops, puddle of wax |
| lamp | `NW_CITY_OILLAMP_01` | 223 / 9 | 138 → 970 (1000) | 1024, 59% | board, forged bracket with a curl, brass tank, large glass-pear" |
| sword-shield | `NW_CITY_DECO_SHIELD_01` | 46 / 4 | 326 → 408 (1500) | 1024, 72% | a shield of four boards, painted in two halves without coat of arms, rim and umbon, swords behind the shield |
| bags | `OC_SAECKE_01` | 98 / 3 | 252 → 2268 (2500) | 2048, 47% | seven bags with bandaged throats |
| gun-barrel | `NW_CITY_WEAPON_BARREL_01` | 36 / 15 | 1048 → 1002 (3000) | 1024, 52% | rim-barrel; three swords and a short sword with tops and long guards, an axe with a wide blade, a spear with a leaf-shaped tip |
| blade-bundle | `NW_CITY_WEAPON_BAG_01` | 27 / 5 | 366 → 552 (1500) | 1024, 44% | leather wrapper, four blades, belts with buckles |
| wolfhead | `NW_CITY_DECO_WOLFHEAD_01` | 31 / 3 | 174 → 696 (2500) | 1024, 60% | three-board shield, head with open mouth, fangs, ears, mane, eyes and black nose |
| cabinet | `NW_CITY_CUPBOARD_POOR_02` | 89 / 3 | 112 → 924 (2000) | 2048, 41% | see note of the session |
| counter | `NW_CITY_COUNTER_01` | 10 / 2 | 199 → 1384 (2500) | 2048, 22% | frame with boards, shelves from the seller's side, folding cover |
| street-window | `NW_CITY_WINDOW_WOOD_OUT_01` | 43 / 4 | 70 → 404 (1200) | 2048, 64% | frame, two diamond-bound doors |
| window | `NW_CITY_WINDOW_WOOD_IN_01` | 63 / 4 | 176 → 1740 (2000) | 2048, 36% | frame, binding, barbell and two curtains with folds |
| pointer | `NW_MISC_SIGN_01` | 54 / 11 | 36 → 82 (1000) | 1024, 20% | pole-pointer |
| canopy | `NW_CITY_MARKETSTALL_ROOF_01` | 7 / 3 | 278 → 2040 (2500) | 2048, 62% | squat festony consoles, poles with tarps |

On 95, the 19 visuals in the triangle market area were about 158 thousand instead of 34 thousand.

![Was and is: a bunch of blades, drawers, shield, windows, wardrobe](market-2.jpg)

## Implementation

- **Goals.** `scripts/content/mesh3d/market_targets.py` → `data/content/mesh3d-market.json`: bbox  glTF meters, origin of coordinates, triangles and copies of the original, budget, materials zones. Same decoder and same record as the pilot (`measure_targets.py`).
- **Original photographs** made on Ryzen with a camera script for each copy in the area. To do this, `scripts/meshes/world-meshes.cpp` was added in a working copy so that it outputs positions; this edit was not included in the repository.
- **Concepts.** 41  `image_gen`, 17 objects. Briefs - text only: parts, their number, dimensions in meters and a common style paragraph. Each item is a separate Codex thread in an empty folder. Registration – `market_concepts.py` ( `mesh3d-market-<item>-v1-<вид>` records), source codes are verified with a copy of the dev-ubuntu.
- **Tiles** (`market_tiles.py`, specification `market-tiles-*.json`):
  - eight new tiles of their `image_gen` in text: bag, sail, rope, fur, bark, end of log, leather, moistened board of a pile of drawers (records `mesh3d-market-tile-*`);
  - procedure wax, glass and bone without `image_gen`;
  - wood and iron - copies of the pilot's tiles;
  - carpet panel is a rectangle cut from our own concept.

  The tile sets the pattern and the relief. The color of each atlas zone results in the measured average color of the original.
- **Models** — `scripts/content/mesh3d/blender/<item>.py` with `<item>.json` settings on the general `parts.py`.
- **atlas** — total `bake_atlas.py`  `<item>-atlas.json`. After correction #334 each face has its own material, sound and physics, and the lower faces receive a strengthening of their zone. The whole set is overcooked on Ryzen in line `gq batch`.
- **Party.** Wall objects (lamp, shield, wolf head, windows, cabinet, counter) face looks at +Y Blender (glTF −Z), wall - with a wall −Y. The shield was first built mirror and in the game drowned in the wall. It now reflects at the end of the assembly.
- **Package** — `pack_prop.py` for each item, `market_pack.py` brings packets to one root `JIVAT_CONTENT`: `~/.local/share/gothic-ai/content-staging/market-set/content`, 21 mesh.

## In-game verification

The [`own-mesh-market.bench`](../../../scripts/bench/own-mesh-market.bench) scenario on Ryzen (3950X / RTX 3080, 800×600):
- by the image with a copy in the area;
- census;
- top-down;
- 30 frame-rate.

Two runs on the same assembly - `JIVAT_CONTENT=` (original) and with the root of the set.

- **Inventory.** With the kit replaced all 21 mesh, and none of these 21 original `.MRM` is open. Without the set, all 21 originals are open, no replacements are available.
- **FPS**  Ryzen unchanged. In a quiet classroom `gq` (`RYZEN_BENCH_CLASS=quiet`) without set 148,2, with a set 148,0ok 30 s Normal class runs are scattered from 100 to 153 due to nearby tasks on the machine. Measurement on Mac (M1 Pro) – a separate task.

![It was and is: wolf head, canopy, wood, bags, carpet, cart](market-3.jpg)

![It was and is: counter, barrel and pilot's box, the market from above](market-4.jpg)

## Finishing five weak items

21 in October, the user asked to finalize five weak items before the decision to include the set: a weapon in a barrel, a lamp, a candle, a wolf's head and a bunch of boxes. There were no new concepts, the models and settings of the atlas changed.

- **A barrel with a gun.** The handles are larger: octagonal top 5 cm instead of 3,5, handle 14 cm, guard 24 cm instead 20. Blades wider: 5,8 cm instead 4,8. The axe now has a blade-plate 22 × 18 cm with a curved edge. The spear has a leaf-shaped tip 32 × 8,5 cm with an iron sleeve. Model 1002 triangle 784.
- **lamp.** Glass-pear" is larger: 9,8 × 22,5 cm instead of 6,2 × 20. Reservoir 8,5 × 9 instead 6,5 × 8. The lamp is pushed away from the wall at 28 cm, the bracket bends below. Triangles still exist 970.
- **Candle.** The streams now - eight separate floods on the sides of the candle. Each is a rod, half sunk in a candle; it is thicker and ends with a drop. The previous method (blowning the surface of the candle) twice gave the steps. Model - 2660 triangles, so the candle budget is raised from 1600 to 2700.
  The picture in the game showed an old mistake: the body of the candle was black. It was opened from below, and the total normal count in `parts.py` turned it inward. Blender it draws both sides of the edge, so it was not visible on renders. Now the body has a hidden donkey under the puddle.
- **Wolf's head.** Head is larger: cross section ×1,1–1,25, jaw ×1,15. Ears are bigger. Amber eyes appeared - its own `OWN_PROP_EYE` zone on a copy of glass tile. A black nose appears – a `OWN_PROP_NOSE` zone on a copy of the skin. The fur is now gray, as on the concept, rather than the measured brownish body color of the wolf from the original. Tone spots removed: `tone_spread` 0,05, burnout disabled.
- **Lots of boxes.** The fire was removed: it gave a gray-white appearance. The tree is darker and greener. The first pass (the goal of the zone × 0,68 from measurement, moss to 60 cm) in the game was still lighter than the original. Second pass:
  -  0,024 / 0,020 / 0,011 target instead of measured 0,059 / 0,048 / 0,024;
  - moss and dampness go smoothly along the entire height of the heap (`wet_height` 3 m);
  - light edges weakened (`edge_wear` 0,2 instead 0,7).

  The average color is now much lower than the original. Our boxes engine lights brighter than the original at the same albedo, and the original mud and moss are painted in the texture itself.

All five atlases are baked on Ryzen (`gq batch`) already with weakened tiles relief: ×0,25 tree, fabric ×0,12. This is an edit of `bake_atlas.py` session furniture from #344, [report](../2026-10-prop-relief/README.md).

![Concept, model before and after revision](rework-models.jpg)

In-game check is the same `own-mesh-market` on Ryzen with reassembled root of the set: all 21 mesh replaced, no original is open, 42 of its key is used.

![In the game: the original, before the revision, after](rework-game.jpg)

## Suede tile for a pile of drawers

21 october. After two passes of settings, the pile of boxes remained cleaner than the original: moss was patches of satin noise on top of a clean wood tiles. Now the moss and dirt are painted in the tiles themselves.

- **Tile.** Your `image_gen` in text in a separate Codex thread in an empty folder, like the rest of the market tiles. Brief: front side of the old board of the soft wood box, 38 × 38 cm, fiber vertically, without joints (boards give geometry, dark seams - baking). Dark wet tree with almost black streams along the fiber, olive film of algae and flat moss about half the surface, black dots of mold, even light without shadows. Of the two, the first is taken from the first. On the game scale, around 30 pixels per tile, it is left with dark and olive spots: a spread of log brightness 0,99. The second one merges into a flat green (0,88). Registry record – `mesh3d-market-tile-wood-mossy`, source saved and copied to dev-ubuntu. Coarseness 0,97: moss matte.
- **Zones.** Boards - `OWN_PROP_WOOD_MOSSY`, frames - `OWN_PROP_WOOD_MOSSY_BRACE`: a copy of the same tiles for its purpose. Algae noise when baking is off (`algae` 0). Stretching of contrast removed (1,3 → 1,0): scattering log- brightness of the new tile and so on in 1,6 a more than the former a (0,99 against 0,63). The dampness from below and the weak light edges remained.

![Tile: two variants of image_gen, tile after seams, model with satin](mossy-tile.jpg)

On the Blender render under the bright sun, the boards are yellower than in the game: the goal of the zone understates the blue under the reflection of the sky in the engine (below).

**Why the pile was gray.** Our materials have ORM, and the engine illuminates them along the PBR path (`shader/lighting/ambient_light.frag`): on top of the scattered light, a reflection of the `reflectedSky × materialEnvBrdf` sky is added with a light F0 = 0,04. The original materials do not have this reflection. With albedo around 0,02, it is comparable to scattered light and blue: it grays wood and highlights the upper edges. Therefore, dimming the albedo in past passes almost did not help. The roughness of 0,97 instead of the previous 0,82 reduces it – the upper edges of 0,082 → 0,060 – but does not remove it.

**Target of the zone** it is based on the game’s appearance, not the average texture. The edges of the original boxes in the test environment frame (linear RGB): the median brightness of 0,025, G/R 0,80, B/R 0,43, green pixels (G > R) are smaller 1%. The original looks mossy due to the olive-brown color and dark streams, not greenery.
- Attempt 1: The shade of the goal (1; 0,80; 0,41), brightness of 0,018 at boards and 0,013 at frames. The brightness matched, but B/R 0,49: the reflection of the sky added blue, and the moss read gray.
-  2: B/R 0,34 target, lower by measured shift 0,07. The purpose of the boards is 0,0222 / 0,0178 / 0,0076, frames — 0,0161 / 0,0129 / 0,0055.

| The edges of the boxes in the game, linear RGB | original | passageway 2 | try 1 | try 2 |
|---|---:|---:|---:|---:|
| median | 0,025 | 0,043 | 0,028 | 0,028 |
| G/R, median | 0,80 | 0,82 | 0,80 | 0,80 |
| B/R, median | 0,43 | 0,46 | 0,49 | 0,44 |
| front-face | 0,031 | 0,035 | 0,028 | 0,028 |
| side-face | 0,033 | 0,040 | 0,031 | 0,031 |
| top (the original has another box) | 0,031 | 0,082 | 0,060 | 0,059 |

Atlas baked on Ryzen (`gq batch`), `own-mesh-market` booth on Ryzen with reassembled root set all 21 mesh replaced, no original is opened, using 42 of their key.

![In-game: original, 2 pass, two attempts with suede tiles](mossy-game.jpg)

## The underside of the facets

21 in October, all the items of the set and the pilot are checked for twisted edges: `compare.py` with `"backfaces": true` pours purple on the inside of the faces that the camera sees. Six types of each item are taken into account Ryzen. The inside out was found in seven objects:
- clump-claps, whole rivets;
- carpet, all fringe brushes;
- shield substrate;
- lamp-cap;
- wolf's head - ear and triangle board tablet;
- candle and ropes - open ends of the waves and rope.

Models are corrected in their scripts, their atlases are overbaked, the root of the set is reassembled. Details in [journal](../../../docs/own-content.md) and in [`blender/README.md`](../../../scripts/content/mesh3d/blender/README.md#folded-edges).

![Purple - the underside of the boundary: from above to correction, from below after](backfaces-renders.jpg)

In the game, the difference is most noticeable in the carpet: the fringes looked down, and the engine did not draw them. The rest of the fixes on the `own-mesh-backfaces` test bench are almost invisible: details are small, and a group of barrels and a wolf's head are in the shadows. Not a single item broke. `own-mesh-market` with new root: all 21 mesh replaced, originals not opened.

![In the game: the old root and the new](backfaces-game.jpg)

## Concrete boundaries

21 in October, all the items of the set and the pilot are checked on the edge of different parts, which lie in the same plane and overlap. In the game, this place flickers (z-fighting), Cycles draws a black wedge there. Tested `coplanar.py` ([how to read](../../../scripts/content/mesh3d/blender/README.md#concrete-boundaries)) on GLB collectors reassembled from the `main`. Visible pairs were found at five items of the set and at the pilot's shop:
- **sledge** — they are the same as the stains and pass through them. The sides, backs and bottoms of the pillars coincided with the bars, with the edges and ends of the extreme floor boards;
- **counter** — iron lining on the front edge of the countertop face and end in the same plane with the board;
- **shield** — the two segments of the rim that converge in the lower corner are mirrored, and their faces coincided at the junction;
- **canopy** — the rope coil wide from the rack comes to its top, the sides coincided;
- **window** — cornice hook the same width as his shoulder;
- **shop** — brace and its curved ends in one bend: top, end and sides.

Corrected by shifting one part to 1–2 mm, triangles and bbox unchanged. The trolley stands on 2 mm on each side are thinner than their place, the bottom is raised by 2 mm inside the bar. The countertop boards end at 2 mm to the front edge, the lining - at 2 mm to the corner. Each second segment of the shield rim at 1 mm thinner in front. The winding of the canopy is already on the 2 mm on each side, the hook of the cornice is on the 1 mm. The ends of the bench brace on 1 mm are already and below its top.

![Black wedge - matching faces: from top to correction, from bottom after](coplanar-renders.jpg)

There are two pairs that the player can’t see:
- bottom;
- board-ends;
- the bottom of the chest lid seam: and at the lid open on 35°, it looks down;
- crevices in the heap: strips 2–6 mm from boards protruding at 2 mm, and inclination in 0,6°. They're in corners behind the side boards and at the bottom of the top drawers half a meter above the ground;
- top of the bar and partition counter under the countertop, visible only from above into the gap 5 mm;
- shield-rim at the back, against the wall;
- stripes 0,1 mm at the sloping lintel of both windows and corners 0,6 mm² at table-staple.

The barrel, group of barrels, candles, carpet, wardrobe, firewood, lamp, ropes, bags, sign, bag and barrel with weapons, windows from the street, wolf head and single box of visible pairs.

Five-piece atlases and shops baked into Ryzen (`gq batch`), packages and set root reassembled. `own-mesh-market` with a new root and a package of shops: replaced all 21 mesh set and shop, the original set does not open. On the frames of the test bench, shifts in 1–2 mm cannot be distinguished, no object has broken.

## What's left is weak

- **A barrel with a gun.** The hands are one dark color, the original they are colorful.
- **Candle** — heaviest object per instance: 2532 triangle. In the world of 157 candles, it is about 400 thousand triangles versus 19 thousand in the original.
- **Wolf's head** hangs in a dark corner: eyes and nose are visible only on the render.
- **Ropes.** Section five-sided, on the satin about 2 pixels per centimeter: strands with close blurred. Coves below the bbox of the original on 11 cm.
- **Lots of boxes.** At first, the moistened tile ([#347](https://github.com/kaifaty/GothicAI/pull/347)) made it dark and olive, but the shape remained the same, the boxes of the tiles "made of olives Counter-Strike". Then a pile of them with a single box [designed](../2026-10-crates-redesign/README.md); what she's left weak is there. Observation #347 and that's true for new boxes: the top edges of our materials are lighter than the original at the same color, because the engine adds the reflection of the sky only to our materials.
- **Bags** shorter than the original bbox in depth at 40 cm.
- **Street window:** the glass is dark, like the original measurement, and the binding from a distance is not readable.
- The **signer** footage in the test environment shows little: copies are standing at the lamppost and in a dark shop.

## How to reproduce

Steps for a single subject `<item>`:

```sh
BL=/Applications/Blender.app/Contents/MacOS/Blender
ST=~/.local/share/gothic-ai/content-staging/market-set
$BL -b --factory-startup -P scripts/content/mesh3d/blender/<item>.py -- scripts/content/mesh3d/blender/<item>.json $ST/build/<item>
$BL -b --factory-startup -P scripts/content/mesh3d/blender/bake_atlas.py -- scripts/content/mesh3d/blender/<item>-atlas.json $ST/build/<item>/atlas
uv run --offline --no-project --with numpy --with pillow python scripts/content/mesh3d/pack_prop.py --bake $ST/build/<item>/atlas --visual <VISUAL> --name market-<item> --output $ST/packs/<item>
python3 scripts/content/mesh3d/market_pack.py --output $ST/content $ST/packs/*
```

In-game verification:

```sh
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN JIVAT_CONTENT=$ST/content JIVAT_CENSUS=<abs out>/census.json scripts/bench.sh own-mesh-market <abs out>
```

Tiles before baking:
1. `market_tiles.py --spec scripts/content/mesh3d/blender/market-tiles-base.json`;
2. `market-tiles-imagegen.json` — new tiles and carpet panel from preserved `content-sources/mesh3d-market/tile-*.png` source materials (at the first import was `--import-sources`);
3. `market-tiles-procedural.json`;
4. `market-tiles-derived.json`;
5. `crate-tiles.json` — box tiles and piles of boxes: `own_prop_wood_crate` tree, rope, iron of nails.
