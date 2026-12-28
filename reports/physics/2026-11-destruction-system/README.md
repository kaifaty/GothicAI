# Destruction as a system: A study

2026-11-08. User: We need to "take a more systematic approach ... to think through the correct destructibility of objects from the point of view of visual perception, and not only now to fix specific barrels or boxes.". The reason - their barrel and port box break into solid blocks ([tree-note](../../content/2026-11-wood-fracture/README.md)). This note raises the same question to the level of all destructible things, their own and original, present and future.

## Goal

Every thing that is destroyed breaks down as it is made, and the eye reads it at once:
- **Design.** A piece is a detail of a thing or a fragment of its material: board, rivet, shard, brick. Not an arbitrary block.
- **The look of the pieces.** The inner surface and fracture show the material from the inside: end fibre, raw clay, fresh chipping.
- **Movement.** Pieces fly on impact, with the force of the size of the thing, and lie down. There is no flat explosion in all directions and no standing stacks.
- **Moment of breakdown.** It is sold by dust, chips and sound of material.
- **After.** The remains lie while they are being looked at and disappear unnoticed.
- **Coherence.** Similar things behave the same way: if one barrel breaks, the same one breaks next to it.

## What's breaking now

Rules — [`destructible-vobs.csv`](../../../Jivat/data/destructible-vobs.csv). Number of instances taken from [visualization 2026-10](../../content/2026-10-world-meshes/README.md) in four worlds.

| Class class | Visuals (copies) | Cutting now |
|---|---|---|
| barrel | `NW_HARBOUR_BARREL_01` 180 (own), `OC_BARREL_V1` 149, `NW_CITY_WEAPON_BARREL_01` 38, `OC_BARREL_V2` 7 | Crow on convex shell, 12 lump |
| box | `AW_CRATE_01` 127, `NW_HARBOUR_CRATE_01` 119 (his) | same |
| fence, railing | `NW_NATURE_FENCE_01` 188, `OW_LOB_FENCE_V1` 106, `_V3` 62, `_V2` 29, `MIN_LOB_HANDRAIL_3` 5 | every single one of them is a snare, and every one of them is a snare |

- **Conclusion.** Everything that is destroyed is a tree. Originals about 710 pieces, our two things - about 300: lumps of originals the player sees in 2,4 times more often.
- **Disparity.**  [`docs/physics.md`](../../../docs/physics.md) is called 390 Destroyable mesh-vob. Census of visuals gives about 1000 instances of the same 11 visuals. Difference (MOB, Groups, Mobility will) be compared by the census of "the item Consistency".

## Which looks like it's destructible, but doesn't break

Same census:
- **Cooches and groups.** Pile of `NW_HARBOUR_CRATEPILE_01` 164 boxes and `AW_CRATEPILE_01` 31. Groups and rows of barrels `NW_HARBOUR_BARRELGROUP_02` 122, `_01` 61, `OC_BARRELS_REIHE` 20, `OC_BARRELS_STRUBBELIG` 14. It's one mess with a lot of things. Hit a box in a pile - nothing, on a single box next to it - it breaks down.
- **Already broken.** `OC_BARREL_V1_DESTROYED` 230  `NW_HARBOUR_CRATEBROKEN_01` 120 – author’s visuals of Gothic, what a broken barrel or box looks like. This is the standard of residues: bottom with rivet debris, box without a wall.
- **Furniture that is mobile but not destructible.** Tables (about 180) and cabinets. Shelves, shelves, `NW_CITY_CART_01` 47 trolleys, `OC_BARRELHOLDER_V01` 43,  `OC_SACK_*` 28 bags, `OC_FIREWOOD_*` 92 firewood, boards and beams.

Pots, jugs, glass and brick walls among the destroyed are not. If they do, they need their recipes below.

## How it really works – according to the materials

- **A plank tree** (box, fence, shelf:)first, nails break, boards fly off whole, percussion pricks along the fiber. **Bondar** (barrel,)bucket: hold only hoops, rivets come out whole, hoops - rings, bottoms - boards. Detailed and with sources — [tree-note](../../content/2026-11-wood-fracture/README.md#how-it-breaks-down-in-practice).
- **Fragile - clay, glass, stone.** The size of the fragments is power law with an indicator of about 2: several large, more than average, many small and dusty ([glass, PMC8097073](https://pmc.ncbi.nlm.nih.gov/articles/PMC8097073/), [pottery, arXiv 2011.08331](https://arxiv.org/pdf/2011.08331)).
- **Pot.** The biggest remains the crown and bottom. Falling from a higher height scatters the shards further ([EXARC](https://exarc.net/issue-2017-3/ea/sherd-shatter-patterns-experiment)). The skull is curved and has a wall thickness.
- **Laying** breaks at the seams of the solution: whole bricks and a little crumbs ([Springer](https://link.springer.com/article/10.1007/s12209-008-0070-2)).
- **Metal** it's bent and twisted, not flying. In Source, metal is indestructible, its fragments are tiny ([Valve](https://developer.valvesoftware.com/wiki/Func_breakable)).

## How other projects solve this

- **Material as a record of data.** In Source, a thing is derived from a `base` (`Wooden.*`, `Pottery.*`, `Glass.*`, `Metal` with size class) all at once strength, debris and their number, damage table, sound, dust. Fragments are often painted for the model with hands ([Prop_Data](https://developer.valvesoftware.com/wiki/Prop_Data)). The recipe is written once on the material, not on every thing.
- **Recipe for cutting material.**
  - Unreal Chaos: and the squirrels are the ones that are the same size, and they are the ones "that are the same size" ([Uniform](https://dev.epicgames.com/documentation/unreal-engine/node-reference/Dataflow/UniformFracture)). Against this there are clusters, radial cutting from the point of impact, cuts, brickwork and noise on the edges ([leadership](https://dev.epicgames.com/documentation/en-us/unreal-engine/fracturing-geometry-collections-user-guide)).
  - Houdini RBD Material Fracture: concrete, glass and wood in different ways. Cracked corners, noise at the edges, uneven inner surface ([SideFX](https://www.sidefx.com/docs/houdini/nodes/sop/rbdmaterialfracture-.html)).
  - Red Faction Guerrilla breaks down pre-cut mesh ([GeoMod 2.0](https://www.redfactionwiki.com/wiki/GeoMod_2.0)).
- **Secondary effects.** Dust and chips fly out of the inner faces of the pieces ([SideFX forum](https://www.sidefx.com/forum/post/75204)). Layers are debris, then dust ([80.lv](https://80.lv/articles/the-insights-into-creating-destruction-effects-in-unreal-engine)). The response to the impact fits into the first ~100 ms: sound, particles, short stop 30–100 ms on strength ([Godot](https://forum.godotengine.org/t/game-feel-checklist-for-godot-4-hit-stop-trauma-shake-coyote-time-and-more/145340)). It's community advice, not the standard.
- **Cleaning.** The debris lives for different times and goes out in the last second, falls asleep at the speed threshold ([Torque3D](https://torque3d.readthedocs.io/en/latest/script/class/PhysicsDebrisData.html)).  Chaos has sleep removal, and 0 time there breaks collisions ([forum UE](https://forums.unrealengine.com/t/unable-to-interact-with-geometry-collection-after-use-removal-on-break-utilitie/2692833)). Limit active debris clears old ones under dust - this is a third-party blog, unverified.
- **No one publishes the thresholds of perception of the "fake".** Destruction everywhere is taken by video, the frame it is not judged.

**Pitfalls.**
- Equal in volume pieces.
- Flat slices without noise: read as sawed, not as a kink.
- A steady push in all directions.
- A little thing that's too much.
- Pieces disappearing before our eyes.
- The inner edges that remain inside entire pieces.

## Current implementation in code

- **Rules.** The class has strength, hit threshold, arrow damage and weapon ratios. No material, recipe, effects or cleaning in the record.
- **The wreckage.**
  -  1 version of the originals, 2 version of the originals GLB. And there and there, the Crow on the shell, the fences on the boards.
  - Version 3 (PR #974) gives the piece a composite shape, its group of material for friction and sound and up to 64 piece.
- **Breakdown** (`DynamicWorld::breakMovableVob`).
  - The sound of "tree or clay" by class.
  - Speed: Bodies plus 40 cm/s outwards. With the 3 version, on strike.
  - Dust, chips and no stop.
- **Type.** Pieces are drawn in one color, without normality and roughness. The complete material makes the task in the job.
- **Cleaning** (`cleanupFragments`). A piece that has slept 30 minutes or is beyond 30 m is simply gone. The three biggest ones are forever. If a player stands next to him, pieces disappear in front of his eyes.

## System system

### 1. Class recording

Class table next to `destructible-vobs.csv`: visual → class, class – one entry for all. In the record:
- material - a group of physics and sound;
- rubbish-recipe (item 2);
- size-span and chunk-limit;
- material from the inside - end fiber, clay, chip;
- effects of breakdown - chips, dust or shards, sound;
- rule leftover and cleaning.

The strength and damage remain as it is now. New thing gets behavior in one line.

### 2. Three sources of debris

1. **Details** — stuff.  Blender generator knows the device and writes `model.debris.glb`: detail is a piece (agreement - in the note about the tree). So now we're building our barrel and our box.
2. **Shell recipe** — originals and any hollow objects. They only have a surface, so the wall thickens and cuts across the class device:
   - **board** — the edges of the box or fence are divided into boards along the pattern of texture, then a split and a fracture;
   - **rivet** — barrel divides by the edges of the shell, bottoms on boards;
   - **shard** — future pots: curved fragments with a wall, a corolla and a bottom larger.

   The texture of the outer faces is the same surface. Interior edges and fractures - from islands of the same part or material from "within".
3. **The recipe is solid** — logs, wood, stone. The tree is pricked along, the stone beats to pieces with a spread of size and noise on the faces.

For all three:
- the uniform Crow is no longer;
- chunks vary in size;
- dentition;
- shells of different pieces do not intersect more than on 2 mm, otherwise the pieces will explode when they appear.

### 3. Engine general layer

- **Already in the works.**
  -  3 version: composite shape and piece material.
  - Full material of pieces and large parties.
  - Flying on impact, its numbers are selected by the clip without reassembly.
- **First 100 ms breakdown.**
  - Splinter, dust or shards from the inner faces of the pieces, according to class entry.
  - Sound of material.
  - Short stop of impact, like hitting the body.
- **Cleaning without cotton.**
  - Pieces go out or go into the ground until the player looks at them or stands far away.
  - The total limit of the number of wreckage in the world: the excess are removed by seniority under the dust of the next breakdown.
  - Big chunks live longer.
- **Residues.** Something remains for a long time, like the author's broken visuals: the bottom with the fragments of rivets, the corner of the box. Now it's just the "three biggest".

### 4. Coherence

- **Inventory.** A separate task brings together what destructible and similar things stand in the worlds. She explains the difference 390 / ~1000. For each group of similar things, the user decides whether or not it breaks and why.
- **Heaps and groups of boxes and barrels.** It's one model for a lot of things. Options: replace individual destructible things (this is how your pile of `rigging-crate-pile` boxes is arranged) or honestly leave a heavy fixed load.
- **Author's Broken Visuals.** `OC_BARREL_V1_DESTROYED` and `NW_HARBOUR_CRATEBROKEN_01` remains the scenery. They are the standard of residues for recipes.

### 5. pipeline

- **Design card.** In the `object-design` card of the new thing — the line "how breaks": device, class, recipe, what remains.
- **Remastered.**  7 [pipeline](../../../docs/remaster-pipeline.md) stage - the debris step. `enable` does not include a destructible item without a fresh version 3.
- **Test setup.** Each class has its own test bench: a camera on the side and close, a fist, a one-handed, two-handed weapon and an arrow.

## Working arrangements

0. **Common layer** — four tasks in the work: format and physics version 3 (PR #974), cutting the version 3 and the box's debris, the barrel's debris, the drawing of the pieces.
1. **Standard tree.** Our box and barrel → clip "was | became" → Your acceptance. They are set up by the flight, the view of pieces and test benchs. **Copy that 2026-11-09**  [wreckage](../2026-11-destruction-bonds/README.md#acceptance): the impact breaks the bonds next to each other, the connected parts fall together.  `working-13` set is included in the game. The second step of the ties remains: a second blow to the remainder and a strong blow to the ground tear it further.
2. **Original.** Recipes shell "board" and "pit" for the original boxes, barrels and fences, about 1000 pieces → clip → acceptance.
3. **Breakdown and cleaning.** Chips and dust, sound, stop the impact, cleaning without cotton, remnants →.
4. **Coherence.** Census and your decisions on heaps, groups and furniture.
5. **Class record and pipeline.** Class table, line in the concept card, class test bench. Next, new classes as things come into being: pots, baskets, bags.

## Acceptance

View of each class is taken by the user by video. Numbers - test bench fences common to all classes:
- **No boulders.** No piece is larger than the largest part of a class. In fragile classes that beat into fragments (stone, clay), the size of the pieces is different: the largest at least 4 times the median. The pieces of wood have details, the size of the pieces is determined by the device.
- **The thing broke up on its device.** Without links – through 5 with median displacement of pieces not less than 30 cm, flat pieces lie flat: do not stand closer to 30° to the vertical. With bonds (tree with 2026-11-09) the thing does not have to crumble: fences - [groups greater than one, largest not less than 40% volume, single pieces no more 12](../2026-11-destruction-bonds/README.md#acceptance), fireball breaks all ties.
- **Through 15 with everyone sleeping.** Penetration - no more than 1 cm. No one fails or trembles.
- **Nothing's missing in front of your eyes.** No piece disappears in the frame: the test environment test benchs next to 3 game hours.
- **Budget.** Five things break at once: p95 physics is no more than 2 ms, frame growth recorded.
- **Closer.** A pair of frames of a "whole | piece" read the same material.
