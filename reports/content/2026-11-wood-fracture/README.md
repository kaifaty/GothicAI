# Wooden things break like a tree: study

2026-11-05. Your `NW_HARBOUR_BARREL_01` barrel and your `NW_HARBOUR_CRATE_01` box ( `working-11`, PR #964) break down on 12 slabs. User: It’s as "if it’s made entirely out of material. Must break like boards". It's the main problem. The fact that the fragments remain stacked (friction 0,75 in wood with iron) is less than a small one.

## Goal

The blow that breaks a thing breaks it down into the parts it is made of:
- box boards;
- barrel - on rivets, boards bottoms and hoops.

Both are empty inside, no lumps. The parts fall and fall like real: boards flat, rivets on the convex side, hoops with rings. There's no worthwhile stack left.

## How it breaks down in practice

**The tree is pricked along the fibers, not across.** Tensile strength across the fibers - about 1/20 strength along ([Frattura ed Integrità Strutturale](https://www.gruppofrattura.it/pdf/fig/numero39/64)). The crack along the fibers is needed in 6–9 times less viscosity of fracture: 0,31–0,41 vs. 2,4–2,7 MPa·Gm in dry Douglas fir ([Schniewind & Centeno 1973](https://wfs.swst.org/index.php/wfs/article/view/1474)). The split along the fibers is long and even. The shattered, torn, filaments sticking out ([Record 1914](https://chestofbooks.com/home-improvement/woodworking/Mechanical-Properties-of-Wood/Failures-In-Timber-Beams.html)).

**The box breaks at the joints first.** In the tests in the drum, the nails come out, the boards are torn through the hats, and only then the ends and sides are pricked or broken ([CSIR 1932](https://www.irg-wp.com/ARA/CSIRO%20FP%20NL/1932.pdf)). From the end fiber, the nail comes out at a strength of up to 50% less ([FDM](https://www.woodworkingnetwork.com/magazine/fdmc-magazine/joint-strength)). Boards according to the standard: sides 9,5–12,7 mm, ends 16–25 mm, nails at least through 150 mm ([A-A-1234A](https://boxescartonscrates.emilspec.com/A-A-1234/index.html), [IS 10687](https://infralens.in/code/IS-10687-1983)). No one measured the size of the wreckage. Conclusion: Most boards fly off entirely. The impacted board is pricked along the 2–3 strip and breaks across only at the site of impact.

**Only hoops hold the barrel.** There's no nails or glue in it ([World Cooperage](https://www.worldcooperage.com/?p=671)). Take off the hoops and it will likely fall apart ([case](https://winebarrelchair.blogspot.com/2015/09/barrel-disassembly.html)). The nearest real size is a 500 l barrel:
- length 105 cm, belly 96 cm;
- thickness 27 mm 8 hoop ([Canton](https://cantoncooperage.com/500L-puncheon)).

A 80 barrel cm in the belly would have a 28–34 rivet width of 7,5–9 cm. Bottom - from 2–6 boards on cantes ([Fine Woodworking](https://www.finewoodworking.com/2021/09/06/coopers-planes), [Oxford Companion to Wine](https://app.ckbk.com/reference/wine05383c02s001e037e005/the-heads)). No description of the broken barrel was found. Conclusion: hoops remain rings and fall, rivets come out whole and curved, only punches break. The bottom falls out of the groove and crumbles onto the boards.

## How other projects handle this

- **Source (Half-Life 2).**
  - The wreckage is drawn with hands for each model. Otherwise, you take a general set like this `WoodChunks` ([Valve](https://developer.valvesoftware.com/wiki/Prop_Data)).
  - The fragment receives the parent's velocity at its point, its rotation and about 2,5 m/s from the center (`defBurstScale = 100`). The force of the impact is applied to the parent before the breakage, so the debris flies on the impact ([props_shared.cpp](https://github.com/ValveSoftware/source-sdk-2013/blob/master/src/game/shared/props_shared.cpp)).
- **Houdini, RBD Material Fracture, type Wood** — best model of wood ([SideFX](https://www.sidefx.com/docs/houdini/destruction/wood.html)): cuts along a long axis and across, chips, separate strength of gluing along the fibers and across.
- **Unreal Chaos.** There's no board tool. The grid with noise "gives long clumsy blocks" ([forum UE](https://forums.unrealengine.com/t/chaos-fracturing-wood-splinters/152541)).
- **NVIDIA Blast** cuts the shells against each other so that the pieces do not fly apart from the explosion ([SDK](https://nvidia-omniverse.github.io/PhysX/blast/docs/api/extensions/ext_authoring.html)).
- **How many pieces.** Numbers for boxes and barrels not published. One developer has reduced the number from ~100 pieces per subject to 10–20 ([itch.io](https://itch.io/post/8925756)).

**Pitfalls.**
- **Curved and ring.** Convex shell of a curved rivet thicker than its tree times in 4: deflection at the barrel 500 l - 8,4 cm on 2,7 cm of wood. The hoop has a solid disc. So both need a composite form ([Godot](https://forum.godotengine.org/t/im-having-a-matryoshka-problem/69939)).
- **Thin boards.**  Jolt — 2 cm, this is the thickness of our board. A long, thin body with a rapid rotation can slip through even with `LinearCast` ([Jolt](https://jrouwe.github.io/JoltPhysics/index.html)). The rounding of the shell we have already 1 mm.
- **Explosion on appearance.** Pieces that appear in each other are repelled with excessive speed ([APEX](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/DestructibleAdvancedParameters)).
- **A steady push in all directions** it looks like a burst gift box: large light pieces fly too far ([r/IndieGaming](https://www.reddit.com/r/IndieGaming/comments/1js1x0b/)).
- **Bulbs with flat interiors** they read like solid material. The ends and chips need end fibre and chips.

## Current implementation in code

**Cutting.** `scripts/fracture/fracture.py` divides the convex shell of the mesh into Voronoy cells: 12 pieces, seed 601. For a hollow box or barrel, the shell is a solid body, so the pieces come out in blocks. Fences are cut "on boards" (`fracture_boards`): the connected parts of the mesh, but each board is again divided into cells. Verification `validate` requires that each piece be closed and convex, and the pieces were from 8 up to 20.

**Format and download** (`common/physics/fracture.cpp`).
- A piece is a list of triangles with texture, normal and UV of each vertex. Physics takes the convex shell of its dots (`JPH::ConvexHullShape`). The drawing of the piece itself can be any, including non-convex.
- The downloader takes from 8 to 20 pieces. Also limited to save: `pieceCount>20` in `DynamicWorld`.

**Breakdown** (`DynamicWorld::breakMovableVob`).
- All the pieces appear at once, in the pose of the whole body.
- Each receives its speed and 40 cm/s from the center of mass.
- The mass of a piece is the mass of a thing multiplied by a fraction of its volume.
- Friction in all pieces is one, in the whole body. This is the average for mixing without weights: our tree (0,4) with iron (1,1) comes out 0,75.
-  0,4 / 0,6 fragments attenuation, `LinearCast` movement: thin piece won't slip through floor.
- Through 30 game minutes or beyond 30 m, the three largest chunks remain.

**Type** (`ObjVisual::FractureView`). Before 2026-11-08, pieces were drawn only in color texture (`Material::setAlbedo`), without maps of normals and roughness of the whole thing, in batches up to 20 triangles per piece material. Now, [full-length](#type-of-pieces-full-material-and-parts), looking like a piece.

**Our models.** Both are scripted Blender (He writes them Claude): `scripts/content/mesh3d/blender/barrel.py` and `harbour_crate.py`.
- **Box** (`rigging-crate/model.glb`, 120 × 100 × 100 cm). 28 boards thickness 2,2 cm, width 7–24 cm and length 90–112 cm 4 bar 3 × 9 × 100 cm 30 nails – open hats from 3 triangles. Each board is a separate closed bar. Inside is a solid dark "box" 108 × 97 × 90 cm: it closes the gaps and the gap in the board. The lumps give him and the general shell.
- **Barrel** (`mesh3d-barrel-atlas/model.glb`, 80 × 111 × 80 cm). Parameters - `barrel.json`: 20 rivets, bordered by rivet, cover of 4 boards, 4 hoop. Body - three belts between hoops, bottoms - discs. All this is a one-sided shell without thickness, rivets as separate parts there are no. Above the lid are 20 of individual ends of the rivets, hoops have pads and rivets.

## Approach

The wreckage is the real details of the object, like the beads Source. They are built by the same Blender script as the model, not by cutting the Crow on the shell. The look of the whole thing doesn't change.

1. **The generator wreckage** (Claude, Blender).
   - `barrel.py`  `harbour_crate.py` next to `model.glb` write `model.debris.glb`: by object to detail. Each detail is a closed body with a real thickness, end fibre at the ends and chips, with UV of the same atlas.
   - **Box:** the boards and the bars are as they are, the nails are on "their" boards. The box doesn't go into the wreckage. Several boards on a fixed seed prick along the 2–3 strip, one or two break across with a torn edge.
   - **Barrel:** 20 riveting along the profile of the belly, about 2,5 cm thick, along with its ends above the lid. Days - 4 boards. Hoops - rings, with a pad and rivets. Two or three rivets break across.
   - The number and type of rivets, boards and hoops are taken from the model. Real 500 l barrels are just a guide.
2. **Cutting** (`scripts/fracture/`). `fracture.sh content` finds `model.debris.glb` and writes `.fracture` versions 3:
   - the piece pattern is the triangles of the part as is, with its UV and smoothed normals;
   - physics - one or more convex shells: board - one, rivet - 2–3 segment along the length, hoop — 8–12;
   - check - the part is closed, each shell is not further than a few millimeters from the part.

   Without `model.debris.glb`, the previous cutting remains. `building_set.py enable` takeover 3.
3. **Engine.** Physics can be done by an artist, a species — Claude.
   - **Format 3:**  64 chunks instead of 20 chunks in loading, saving and `validate`. The piece can be a composite form Jolt. A save with an old slicing should not break the loading.
   - **Friction and sound of a piece - according to its material:**  0,4 tree, 1,1 iron, not the whole body average. It also closes the pile problem.
   - **Full piece material:** color, Normals and Roughness (`loadMaterialMaps`) as a Whole Thing.
   - **Movement on impact:** body speed at the point of the piece, rotation, push in the direction of impact, small fly-off with a speed limit. Numbers are matched by clip;  Source - about 2,5 m/s.
4. **Stand and clip.** `own-content-fracture` side-camera. Couples "'now | new'" for barrel and drawer.

Original boxes and barrels remain on the same cutting: their mixes are one shell without details. The fences are already being cut on boards, but each board is divided into blocks; splitting along the fibers is a separate step for them.

## Format 3

Neighboring `model.fracture` refers to its bytes `model.glb`.  ASCII text, numbers in C locales, separators – spaces and line translations:

```text
GOTHIC_FRACTURE 3
source <GLB bytes> <GLB crc32, hex>
pieces <N>
piece <volume> <cx> <cy> <cz> <group> <H> <T>
hull <P>
<x> <y> <z>
tri <texture>
<x> <y> <z> <nx> <ny> <nz> <u> <v>
```

- `N` — 2–64 piece. After each `piece`, there are `H` shells (by `P` of the line of points), then `T` triangles (by 3 of the line of vertices).
- Coordinates – centimeters of the original visual, as in the versions 1–2; positions match the whole thing. `volume` — positive finite volume iron in cm³ `cx cy cz` - the center of that volume. Mass is the mass of a thing × `volume` / sum of volumes.
- `group` — `WOOD`, `METAL`, `STONE`, `CLAY`, `EARTH`, `WATER`, `SNOW`  `UNDEF`: `extras.group` of GLB material with the largest area in the piece. Friction, noise profile and buoyancy of the debris are taken from this group, including saving recovery.
- `H` — 1–16  `P` — 4–256 of non-zero volume endpoints.  `H=1` — `ConvexHullShape` with 1 mm;  `H>1` — `StaticCompoundShape` of such shells. The shells of one piece can intersect; between different pieces of cutting promises to intersection no more than 2 mm.
- `T` — 1–20000 triangle. The drawing is independent of the shells, can be open and non-convex. Anti-clockwise bypass outside, normals can be smoothed; `texture` — material name GLB with `.TGA`. All components of the vertices are finite.
- The size and CRC32 `source` must match the successfully loaded GLB; cropped file, unknown group and extra data are rejected. Theirs GLB version 2 and 3, the originals are only 1.  1–2 versions retain the same 8–20 pieces, shapes and physics. Saving takes up to 64 chunks; mismatch of number with current sidecar misses debris.

Motion of the 3 version inherits the body speed at the center of mass of each piece `v + ω × r`. It is added by a push on the normalized direction of impact `hit × exp(−d / falloff)` (the distance `d` from the point of impact to the center of mass of the piece in cm) and `outward` from the center of mass of the body. The amount of these supplements is limited `cap`. Direction comes from the melee beam, the flight of an arrow or the force of a push; collision of direction does not. Additional rotation – around `направление × r`, up to `spin` rad/s;  `spin × (1 + индекс % 8) / 8`, without random numbers. At zero axis, there is no additional rotation.  1–2 versions retain the previous 40 cm/s outwards and rotate the body.

Numbers are collected in `FractureMotion` (`dynamicworld.cpp`): `hit=150`, `falloff=60`, `outward=120`, `spin=3`, `cap=200` (speeds in cm/s, distance in cm; up to 2026-11-08 — 250/45/60/4/450, [selection](#clip-was--became-and-fences)).  `JIVAT_FRACTURE_MOTION="hit=150,falloff=60,outward=120,spin=3,cap=200"` is analyzed once when creating a variable `DynamicWorld`; missed fields keep silences, gaps around keys and values are allowed. Values are finite and non-negative, `falloff>0`; when `Tempest::Log::e` error writes the cause and the whole set goes back to silence, the failure continues. Destruction turns off entirely `[GAME] destruction=0`.

Contracts: `gothic-mesh-gltf-test` – loading, groups, compound forms and limits; `gothic-physics-contract` — movement, materials and save; `scripts/content/test_building_set.py` — freshness 2/3. Cutting and rendering of the full material - separate tasks; physical contract does not replace acceptance of the video.

## Type of pieces: full material and parts

Made 2026-11-08 (point 3 of method, "Full piece material").

- **Materials.** The triangle of the piece with the texture key gets a copy of `Material` mixed the whole thing with the same key: color, color, and color normal, ORM, UV, `antitile` and alpha scales – how they were assembled by a `materials.json` bootloader for an integer GLB or the original MRM. The key is not the whole thing — the material is collected by the key in the same way (`Resources::loadMaterial`). The tangent shader builds on the derivative positions and UV, as in whole mesh; normal vertices are taken from the file.
- **Party.** Piece - one `ProtoMesh` from `PackedMesh` (64 vertex mashlets), mix on the material. The same angles of triangles are glued together, so the meslets are filled. Pose - matrix of the species, concealment - as before.
- **Number of species per broken thing** (`MeshObjects::Mesh`; " How many" of these materials are available):

  | Thing | sidecar | cuskov | Triangles | Up to | Types after (mixture) |
  |---|---|---|---|---|---|
  | The original box `NW_HARBOUR_CRATE_01` | 1 | 12 | 280 | 27 | 12 (21) |
  | The barrel of the original `NW_HARBOUR_BARREL_01` | 1 | 12 | 484 | 29 | 12 (12) |
  | His box `rigging-crate`, cutting the Crow | 2 | 12 | 706 | 42 | 12 (12) |
  | His barrel `mesh3d-barrel-atlas` | 2 | 12 | 1880 | 104 | 12 (22) |
  | His `rigging-crate` box, the generator wreckage | 3 | 38 | 1090 | 83 | 38 (54) |

- **Footage** (`piece-render/`, your port box `working-11-v3`Noon, camera `cam world 230 140` the script is the same as the character `own-content-fracture`):
  - [`crate-w90-whole-pieces.jpg`](piece-render/crate-w90-whole-pieces.jpg), [`crate-w0-whole-pieces.jpg`](piece-render/crate-w0-whole-pieces.jpg) — "whole | pieces": boards of the same moistened tree, with the same moss spots and edges;
  - [`crate-w90-albedo-full.jpg`](piece-render/crate-w90-albedo-full.jpg) — the same pieces "color only (main) | full material"; [`crate-w90-diff-x10.jpg`](piece-render/crate-w90-diff-x10.jpg) — their difference × 10: it lies only on the boards (grain, edges), the frame of the whole thing coincides to a pixel. In midday light, the difference is subtle, as is the whole thing.
  - With the sidecar 2 (cutting Voronoy on the shell), pieces in both main and full material are visible with flaps: the cell covers are textured by a flat projection of the atlas. It's cutting, not drawing; the pieces are read only with the fragments of the generator (format 3).

## Acceptance

View is taken by the user by the clip, not by the frame. Numbers - only fences in the test environment:
- no single piece of block: each piece is a detail from the generator list, its volume is no more than the volume of the largest board or rivet;
- through 5 with the thing disintegrated: the rivets lie (no one is closer to 30° to the vertical) median displacement of pieces is not less than 30 cm (the originals now have 81 and 88 cm, our 5 and 7 cm); With 2026-11-09, it is a fence only for things without connections: with connections, a thing breaks in parts, its fences break in parts [linkage](../../physics/2026-11-destruction-bonds/README.md#acceptance). The verdict: the standard of the tree accepted;
- through 15 with all the pieces sleeping. Entering the earth and each other is no more than 1 cm. No one fails or trembles;
- five broken things in the frame: p95 physics is no larger than 2 ms, frame growth recorded;
- the piece close reads the same tree as the whole thing: a pair of frames of "whole | wreckage" with full material.

## The rubble of the barrel

2026-11-05. Item 1 "Way" for barrel. The debris builds the same `barrel.py` with the `debris` key in [`barrel.json`](../../../scripts/content/mesh3d/blender/barrel.json): the same rivet angles, levels, profile and seed as the whole. Details — [`barrel_debris.py`](../../../scripts/content/mesh3d/blender/barrel_debris.py). Integer `model.glb` was unchanged by byte at the same settings (SHA-256 `cae24a5a…` before and after). Reassembly gives the same `model.debris.glb` (`2805351f…`), rebaking - the same atlas and the same baking GLB. The concept path in `barrel.json` corrected to `mesh3d-pilot/2026-10-20-pilot/`: PNG moved, and still the way the barrel was not going to.

** 35 of glTF, 4858 triangles** (whole — 1376):
- **20 thickness 2,5 cm**, each from the ground to its end above the lid. The outer edge is the face of a whole barrel. Below the lid, the rivets stand with a gap of 0,5 mm. The crown above the lid - as separate ends at the whole, with a gap of 1,5 mm. The outer and inner sides receive smooth normals of the whole barrel: a separate rivet looks differently faceted.
- **3 rivets broken across** by seed 7: `stave-12`, `stave-14`, `stave-18` at 0,44–0,58 m belt-to-belt second and third hoop. Edge torn: 14 columns are wide with their heights, the fibers of the inner side are torn at a different height than the outer, and on the outside stick out one or two chips of length 3,5–6 cm. Halfs are separate pieces (`stave-12` and `stave-12-top`), the fracture surface they share. The columns are only wide to the nearest level from the fracture, then rivet again in one face width: so 6 half-take 1334 triangle, not 3570.
- **8 bottom boards with a thickness of 2,5 cm:**  `lid-1…4` cover and bottom `bottom-1…4`, cut in the same place where the boards cover the whole. Each board is a prism on the inner polygon of rivets at the edge of the bottom of the whole barrel (gap 0,3 mm). There it touches the rivets, in the rest of the thickness extends from them to 8 mm - like the sloping edge of the present bottom.
- **4 hoop** — closed rings: shell and shelves of a whole barrel plus the inner side lying on rivets, with a lining and two rivets.

**Assembly checks** (`metrics.json`,  `debris` and `volume_check.py` for baked GLB):
- 0 open ribs, 0 of the inverted shells. After welding in position, each of the 35 nodes is closed: the 47 shells together with the pads and rivets.
- The greatest mutual penetration of pieces is 0,04 mm (hoop on rivet). Inside the barrel empty: 76 l of wood and iron.
- The outer surface against the whole barrel: the debris departs from it no more than by 0,32 mm, the visible faces of the whole lie on the debris with an accuracy of 0,25 mm.
- The largest piece is a whole rivet, 3,3 l.

**atlas** — [`barrel-debris-atlas.json`](../../../scripts/content/mesh3d/blender/barrel-debris-atlas.json), bakes `bake_atlas.py` with tiles, color targets and wear from `barrel-atlas.json`. The edges that the whole barrel shows, preserve its zones and UV tiles, the tone of each rivet and board - the same part number. Therefore, the collected debris reads the same barrel. They have their own zones that have borders that the whole does not have:
- `INNER` — inside of the rivets, joints, belts under hoops, inside and edges of the boards, bottom of the rivets. Tile rivets, color - 0,75 from the outside;
- `END` — fracture: end fiber from `market-set` cut tiles (yearly rings across the width of the rivet), light fresh tree;
- `RUST` — inside of the hoops, darker than the outside.

The edges that touch another piece in the position of the whole barrel are baked almost black. When the barrel falls apart, they are visible, so `ao_floor` keeps their AO at least as low as the one that is the most important 0,6. The keys are `OWN_BARREL_HARBOUR_DEBRIS_WOOD` (`WOOD`) and `OWN_BARREL_HARBOUR_DEBRIS_IRON` (`METAL`). atlas 2048², filled 33%. The density on the outer faces of rivets is 1,15 times higher than that of a whole barrel per 1024².  DDS is a 11 MB with mips (whole – 2,8 MB).

**Packaging.** In the game, the keg of set `working-11` part `barrel-wear-metal0` (Its internal folder is also called the folder `mesh3d-barrel-atlas`). Old `content-staging/mesh3d-barrel-atlas` folder – baking 21 October, with metal hoops. `pack_prop.py --debris` I put the wreckage in both `meshes/mesh3d-barrel-atlas/model.debris.glb` near `model.glb`atlas, in `materials/mesh3d-barrel-atlas-debris/`two keys are written in `materials.json`. The files of the whole barrel in both folders have not changed (SHA-256 reconciliation before and after). Altered `bake_atlas.py` rebaked an entire barrel on `barrel-atlas.json` bits into bits as `barrel-wear-metal0`: GLB and all three DDS.

**Species** (Cycles, light, [`debris_views.py`](../../../scripts/content/mesh3d/blender/debris_views.py)):

![A whole barrel and debris in her pose](barrel-debris-assembled.jpg)

On the left, whole, on the right 35 pieces in a pose whole. Silhouette, hoops with linings, crown and tone match. The average brightness of the body in the frame is 0,0342 and 0,0337 (−1,5%). The difference is visible: between the rivets of the debris are thin dark seams (gap 0,5 mm), the whole one has only painted ones.

![Spreading debris](barrel-debris-exploded.jpg)

The rivets are spread off the axis, the hoops are spread out in height, the lid is raised, the bottom is lowered. Three rivets broken with a torn edge. Each rivet shows dark belts where the hoops lay: the `INNER` zone and the rust flowing. Hoops - rings with a lining, boards bottoms - separate boards.

![Broken rivet from the inside and board cover](barrel-debris-closeup.jpg)

Broken rivet is turned inside to the camera, the upper half is raised on 5 cm. The inner side is a dark tree with fiber, darker than the outer. On the fracture - a light fresh tree with teeth and chips. On the right is the board of the inside out: also a tree, the edges are darker.

What's next: Cutting the 3 version and engine (2–3 points) - other tasks. In the game, compare the footage of the "whole | wreckage" with the full material. If the 0,5 mm seams between the rivets in the frame are noticeable, narrow down `joint_gap`.

## Cutting the 3 version and box debris

2026-11-08, branch `codex/fracture-v3-cut`.  1 (box) and 2 "Method" are made; engine, barrel debris and full material of pieces - other tasks.

**The wreckage of the box** — `scripts/content/mesh3d/crate_debris.py`, from the baked model (`atlas/model.glb`) and its atlas; no model or atlas changes. Launch – `rigging_set.py debris`, seed 7 in `ITEMS['crate']`; repeat.
- 32 parts without dark box: 20 wall boards, 6 cover boards, 4 racks, 2 bar. Each is a glTF node with its own name (`plank-side-a-2-strip-1`, `post-al`, `lid-4`). 30 nail caps - on the nearest detail, inside its contour.
- According to seed 7, four boards are split along: `plank-end-b-5`, `plank-side-a-1` (on the 3 band), `plank-side-a-2`, `plank-side-b-2`. One broken across: `plank-end-a-1`. Total 38 pieces, 1122 triangle.
- **Splitting** almost straight: drift across the board to 1,2 cm from end to end, convolution ±1,5 mm, slope through thickness 2 mm. Stripes no longer 4 cm and no closer to 1,5 cm to the nail.
- **The rupture.** Uneven teeth in step about 2 cm and height from 2 to 4 cm across the board, plus one narrow chip of 5–8 cm. The troughs of the half lie on one straight line, the tops on the other, the slope through the thickness of 1,5–3 mm is the same throughout the fracture. Therefore, each face is flat, and the body and each tooth are convex. Two chips gave up to 18 shells by half, one - no more 7.
- **UV.** New faces take the islands of the same board, without stretching: split - display of a long edge, edge of fracture - display of the end, laid along the edge. The slope gives no more than 1% of stretching. The back faces of the boards in the atlas are almost black: linear brightness of 0,0005–0,004 vs. 0,013–0,058 at the front. Some of the edges and ends closed by neighbors are also dark. The edge with the island is darker than 0,004 takes the island of the opposite face, otherwise - a strip of the same size.
- **What can't be fixed without atlas.** On the front faces baked dark stripes under the bar and racks. They are visible in the (scattering of the right).

**Cutting version 3** — `scripts/fracture/debris.py`, it is called from `fracture.sh content` when it lies next to `model.glb`  `model.debris.glb`. `source` — bytes `model.glb`. No debris left the version 2.
-  `fracture-gltf-extract --nodes` extractor gives triangles of each node through `loadGltfMeshNodes` engine with group of material. Cutting deploys the bypass in the cache rule (outward against the sentry, as the 1 version and the 2).
- The piece is divided into closed details and open little things; the little things only go into the drawing.
- The detail with an excess shell volume larger than 10% is divided by a plane in the middle of the main axis. The arc has a radial cut, so the rivet and the ring are divided into arcs, not wedges. With 2026-11-08, this rule is replaced [form-rule](#rule-of-shape-and-barrel-cutting).
- Each shell is squirted at 1,5 mm. Pairs of shells of different pieces are checked by an inscribed intersection ball (`linprog`). Where the diameter of the ball is greater than 2 mm, the shell is cut further: along the planes of the faces of the foreign shell, along the continuations of its faces at the concave ribs, along the planes through two depressions. The facet is placed on the 0,1 mm outside the face. From the inside, it would cut off the film of the face, and this zero-volume cell would inflate the shell.
- More 16 shells per piece - a mistake with the name of the piece.

**Numbers of run** —  `working-11-v3`, `fracture.sh content` and `--verify` replica give the same bytes.

| | box version 3 | barrel |
|---|---|---|
| piece | 38 | 12, version 2 casually `working-11` |
| shell | 48: 36 one, half broken, and half broken, 6, and 6 | — |
| largest | 5747 cm³ — wallboard 112 × 23,3 × 2,2 see, the biggest one in the box | — |
| most-cross | 0,61 mm (the boards of the model are included in each other up to 3,6 mm) | — |
| shells/tree by volume | 0,848:  1,5 mm slingshot on the 2,2 cm | — |
| time | 2–4 s | 1–1,7 s |

Stability of fracture 24 random seed halves of the board 90 × 22 × 2,2 cm – 24 divides from 4 to 7 shells by half. The R = 10 cm 6 cm thick ring is divided into 8 arcs R = 15 × 3 is by 16.

**Restriction for barrels.** Hoop `barrel.json` (thickness 0,8 cm, radius about 40 cm) according to the rule "≤10% extra volume per shell" requires about 41 arc. It's not gonna fit in the 16 shell. Sample on the wreckage of the barrel from the section above (`barrel-wear-metal0`, 35 nodes, 4858 triangles) 2026-11-08 refused even earlier: `stave-18-top: a detail cannot be cut below 10% hull excess`. The top of the broken rivet with 14 columns of the torn edge is not divided by a cut in the middle of the axis and cutouts at concave ribs. The solution is to loosen the rule for thin and torn parts (for example, the indentation of the shell from the part to several millimeters) or build such parts from convex parts, such as the fracture of the box.

User solution - [form](#rule-of-shape-and-barrel-cutting) below.

**Pictures** — `scripts/content/mesh3d/blender/debris_view.py`, the color of the atlas, as it is now painted `FractureView`:
- [spaced](crate-debris-exploded.jpg);
- [large](crate-debris-closeup.jpg): fracture of `plank-end-a-1`, half diluted into 3 cm, and three bands `plank-side-a-1`.

Each piece is read by a tree of the same thing, the box is empty inside. Tests in the game and clip - step 4 "Method", after the engine.

## Rule of shape and barrel cutting

2026-11-08, branch `codex/barrel-cut-v3`. User decision: the physical shape of the piece is an approximation of the part, not an exact copy of it. The 10% rule of excess volume is removed.

**Rule** (`scripts/fracture/debris.py`):
- No shell point is further than 8 mm outside the surface of the part. The shells of the piece together cover not less than the 85% volume of each of its parts. For the ring, the threshold is 70% (`RING_COVER`, the 2026-11-08 user decision, below).
- **A piece of kink.** Teeth and chips behind the line of troughs - only a drawing; the shells are built up over the body up to this line.
  - The line of depressions is the plane under all the points of fracture, which goes above all under its middle. It's the lower dentition, it solves it `linprog`.
  - The fracture points are the tops of the end faces and sharper, cooler 15°, concave ribs at the end of the detail. Whole rivets have concave ribs not cooler than 3,6°, broken ones - up to 158°.
  - The groove is already 16 mm, the trail of the chips of the second half, the line does not fall: the shell covers it with a discharge of less than 8 mm. A window is a circle in the plane of the fracture, so the external and internal fibers, torn at different heights, do not mix.
- **Bending detail** (rivet) is divided into the smallest number of equal lengths, at which the shell of each is within 8 mm. A whole rivet with one shell stands on the 87 mm outside: this is its deflection.
- **Hoop** — closed ring (Eyler characteristic 0). It's divided into a 16 arc, one prism per arc.
  - The arcs are cut at the corners of the polygon of rivets: from the 20 corners, 12 arcs come out in one face and 4 arcs through the angle.
  - The prism lies on the outside of the ring. Its inner side is cut by a plane of 2 mm inside the farthest point of the inner surface of the arc. Therefore, the prism comes into the rivets no further than 2 mm.
- **Little detail** — rivet or hoop lining, smaller than the 2% of the largest piece detail. It is part of the outermost arc or segment. At the hoop this arc is on the 6 mm outside: a tent above the rivets.
- **The old limits have not changed:** intersection of different pieces is not more than 2 mm, not more than 16 shells per piece, the 3 format is the same. The 1,5 mm compression also remained; form rule is considered before.
- Where the rule is not fulfilled, the cutting falls with the name of the piece and the numbers. For example: `stave: hulls stand 36.3 mm outside the detail (limit 8 mm) within 1 hulls`, `hulls cover 0.830 of a detail (least 0.85)`, `overlap by 7.0 mm`.

**How to measure `validate`** — byte-file:
- **Removal** — the written shells, they take physics. The facet points are taken through 8 mm, around 16 the furthest - through 1 mm. The point inside the detail is considered to be 0.
- **The depth inside the hoop** — the same point, if the nearest to them is the inside of the hoop.
- **Coverage** — in shape to the pinch: the recorded planes are pushed back to 1,5 mm. The very sweetness would take 14% from the 2,2 cm. Fewer facets 0,01 mm² discarded: y arch-point float32 give qhull narrow chamfers along the sharp ribs, and they would cut the edge. The volume is considered straight through the part with a step of 2 mm on each straight line exactly. For the hoop it coincides with the exact volume of the arcs to 0,0001.
- **Seal.** Class of the piece - according to its largest detail: board, bent, broken, ring. For each class, the number of pieces and shells, the greatest waste, the least coating, the greatest intersection, the depth inwards at the ring are printed.
- **Coverage threshold** take the class of the part itself, not the piece. The rivets and hoop lining are checked as their parts, on 85%; their coverage goes into the line of their class.

**Cutting numbers** —  `working-12`, `fracture.sh content`, `--verify` repeat yields same bytes:

| class | piece | shell | retreat | covering | crossing, mm |
|---|---|---|---|---|---|
| barrel: bottom boards | 8 | 8 | 0,00 | 1,000 | 0,00 |
| barrel: rivets | 17 | 74 | 6,22 | 1,000 | 0,78 |
| barrel: rivets with a break | 6 | 14 | 5,13 | 0,900 | 1,68 |
| barrel: hoops | 4 | 64 | 4,41, inside 0,49 | 0,728 | 1,68 |
| box | 34 | 34 | 0,82 | 1,000 | 0,61 |
| box stripes cleavage | 2 | 2 | 0,86 | 1,000 | 0,00 |
| box: half-broken board | 2 | 2 | 4,11 | 0,956 | 0,00 |

- **Barrel:** 35 chunks, 160 shells.
  - Rivet – 4 segment, each standing within 7,7 mm. Six rivets have a fifth shell: it was given by a cut of intersection with a neighboring piece.
  - Broken rivets have a body up to the line of troughs - from 0,900 to 0,972 volume.
  - The largest piece is 3254 cm³. Shells to the tree after the touching — 0,899.
  - Time - 14 s: Cutting 7 s, checking 7 s.
- **Box:** 38  38 shells instead of the previous 48: halves of broken board now have one body shell instead of six. Intersection of 0,61 mm, shells to the 0,847 tree, time 2 s
- **SHA-256:** `model.fracture`  `db1aab81…` barrels, boxes `35577ff8…`.
- **Resilience of fracture.** Half board 90 × 22 × 2,2 cm from `crate_debris.broken`, 24 random seed: all 48 cut, each has one shell, coating 0,878–0,977, a yield to 4,6 mm. Without closing the narrow grooves, the coverage of the two halves fell to 0,830 and 0,838.

** 70% threshold for ring.** Hoops cover 0,728–0,749 and they cannot reach 85%.  2026-11-08 user decision: Threshold for ring 0,70. The retardation of the ring is already limited: 8 mm outward and 2 mm in rivets. Below 0,70, the cutting falls with the name of the piece: the 8 mm hoop on the 24 rivets gives 0,696, and the test waits `hoop: hulls cover 0.69… of a detail (least 0.7)`. Why 85% is not achieved:
- This is the 16 limit of convex prisms on a belt thickness of 8 mm, if the rivets can go no deeper than 2 mm.
- The arc in one face of the polygon convex and covered entirely. The arc at its ends moves away from the plane at sin 9° per centimeter. At a depth of 2 mm, it loses almost all the thickness already in 6 cm from the angle and is covered by about a half-mile 40%.
- 12  100% and 4 arcs over 40% give about 0,75. Equal arcs on 22,5° give less, 0,63–0,74.
- You can lift the coating in only two ways: more 16 shells hoop or depth in rivets greater than 2 mm. Both rejected.

**Set `working-12`** the `building_set.py compose` is made up of the same twelve parts as `working-11`.
- The barrel debris came from `barrel-wear-metal0`.
-  `rigging-26` has no box debris. Theirs `model.debris.glb` copied next to the box `rigging-build/crate/atlas/` as in `working-11-v3`.  SHA-256 and the source are added to the `composition.json`.
- `.convex-parts` he made three pieces of furniture `convex-parts.sh content`. `stale_caches` squirrel. `enable` never-start.

## Clip "Was | Became" and Fences

2026-11-08, branch `codex/wood-clip`.  1 [destruction](../../physics/2026-11-destruction-system/README.md#working-arrangements) is the standard tree. View is taken by the user on the clip. Below is what you can see in the video and the number of fences.

**Test setup** — [`own-wood-fracture-clip`](../../../scripts/bench/own-wood-fracture-clip.bench), near `own-content-fracture`. The hit is the same: the hero hits with a single-handed weapon in the direction of +z, barrel, then box, `seed 73013`, noon, one arena.  Ryzen runs, 1280×720 window, `working-11` sets and `working-12`:

```sh
WORLD=NEWWORLD.ZEN MOVABLE_VOBS=1 DESTRUCTION=1 GOTHIC_AI=0 JIVAT_TEXTURES= TEMPEST_WINDOW_SIZE=1280x720 \
  JIVAT_CONTENT=~/.local/share/gothic-ai/content-staging/working-12 BENCH_HOST=ryzen \
  scripts/bench.sh own-wood-fracture-clip /absolute/out
```

- **Cameras.** Side and slightly above: 3 m to the center of the thing, at 1 m above it, in the frame the hero and the whole place where the pieces fly. Close to 2,2 m front-side, from one point "whole" and "pieces" via 15 s The camera puts `destruction2 view <камера xyz> <цель xyz>`: centimeters from the center of the thing.
- **Recording** — from swing to 11 with after breakdown. The lying chunks of v3 are immobile to 2–5 c, falling asleep between 5 and 13 s
- **Measurements** —  `destruction2_pieces` event via 0,5, 1, 2, 5, 13 and 15 after breakdown ([`testbench_fracture_pieces.cpp`](../../../Jivat/common/testbench_fracture_pieces.cpp)):
  - **displacement** — path of the center of the volume of the piece, not the beginning of its coordinates. Old `max_displacement_cm` in `destruction2 checkpoint` measures the origin of coordinates. Rotating the piece there is considered a displacement: the v3 box is 131 cm vs. 76 cm in the centers;
  - **"worth"** — flat piece with a wide edge closer to 30° to the vertical. Flat - thinner than the 0,35 of the middle side. The rivet is always flat, its thickness is counted from the axis of the barrel: the deflection of the rivet is comparable to its width;
  - **penetration** — `CollideShape` Jolt: shell of the piece against the plane of the earth below it and against the shells of neighbors. Separately measured visible: the tops of the picture under the ground;
  - **quiver** — center path with 13 to 15;
  - **failure** — the center of the piece is more than 1 cm below the ground below it. Failed pieces are not included in the median displacement, the count is "worth" and shivering.

**Clips** (to 20 s, left "was,"right "became"; failure on 1,5 s, after take - pairs near the "whole | piece" of each side):
- [`clips/barrel-was-now.mp4`](clips/barrel-was-now.mp4) — barrel;
- [`clips/crate-was-now.mp4`](clips/crate-was-now.mp4) — box;
- [`clips/motion-default-tuned.mp4`](clips/motion-default-tuned.mp4) — "it" became with the previous and selected flight, barrel and box.

Collects [`clips/make_clip.py`](clips/make_clip.py) in the test environment's weekend folders: `uv run --with pillow python3 make_clip.py OUT ITEM LEFT "подпись" RIGHT "подпись"`.

**The fences "was | became"** — v2 `working-11`  v3 `working-12`, engine after [debris-fixing](#fixing-the-physics-of-the-wreck) (2026-11-08): tolerance of 0,5 cm pieces of 3 without a convolution of contacts, hooping through the tree of their breakage, flying 150/60/120/3/200. In brackets - v3 before repair, with a fly-up 250/45/60/4/450.

| Fence | barrel, was | barrel, it's become | box, was | box, it became | threshold |
|---|---|---|---|---|---|
| cuskov | 12 | 35 | 12 | 38 | — |
| Disintegration: median displacement through 5 s, cm | 7,6 | **80,7** (70,0) | 1,2 | **82,4** (75,6 lying) | ≥30 |
| Flat chunks are closer to the 30° vertical, via 15 s | flat | 0 from 35 (2) | flat | 0 from 29 (1 of 17) | 0 |
| Fall through the ground | 0 | **0** | 0 | **0** (14 from 38) | 0 |
| Sleeping through 15 s | 12/12 | 35/35 | 12/12 | 38/38 (24/24 lying) | everything |
| Entering the ground: contact shell Jolt, cm | 0,43 | **0,50** | 0,48 | **0,50** | ≤1 |
| Shell on the plane below the center / drawing on the ground under the tops, cm | 0,43 / 0,43 | 0,50 / **2,50** | 0,48 / 0,48 | 1,22 / 1,00 | ≤1 |
| The scattering of the pieces into each other, see | 0,55 | 0,39 (2,00) | 0,11 | 0,50 (1,59) | ≤1 |
| Hoops on the ground, not on rivets | — | 4 from 4 | — | — | everything |
| Trembling 13→15 s, cm | 0 | 0 | 0 | 0 | 0 |
| The largest piece to the median | 2,07 | 1,54 | 1,86 | 1,88 | ≥4 |

How to measure penetration into the ground:
- **Shell - by contact Jolt.** Stand takes `CollideShape` piece against landscape and statics (`DynamicWorld::fragmentGroundPenetration`).
- **Previous flat measurement** (tangent to the ground below the center of) the piece is wrong in long pieces on uneven ground. At the box board length 1 m, the plane gives 1,22 cm, contact Jolt — 0.
- **Drawing - on the ground under each peak near the ground.** The previous `visible_floor_penetration_cm` field (plane) in the event remained.
- **Barrel, 2,5 cm.** These are two halves of broken rivets, pieces of 7 and 10: their shells in the ground on 0,5 and 0 cm. All six halves of three broken rivets (pieces of 2, 3, 7, 8, 10, 11) the figure extends beyond the shells in 4,8–7,4 cm: the teeth of the fracture are not coated. The rest of the pieces have no more than 0,23 cm. It's a cutting, she didn't touch it in this task.

The originals in the note about the system - 81 and 88 cm. Our v2 on this test bench is 7,4 and 1,2 cm in centers (7,2 and 1,5 in the center `max_displacement_cm`); the note was 5 and 7 cm.

**Budget** — ready-made test benchs `destruction-off` and `destruction-on` ([`destruction_compare.py performance`](../../../scripts/destruction_compare.py)). The fireball breaks five things at once, all five in the frame: three boxes and two barrels of set. Window - 30 from ordinary frames, Ryzen, `RYZEN_BENCH_CLASS=quiet`.

| | demolition | was, v2 | became, v3 | so, it's a matched flight | post-repair, v3 |
|---|---|---|---|---|---|
| Physics p95, MS (threshold 2) | 0,69 | 1,12 | **2,12** | 1,91 | **1,80** (without: 0,70) |
| Physics, medium, MS | 0,41 | 0,50 | 0,90 | 0,85 | 0,71 (without: 0,41) |
| Average FPS, drop to "no" | 124–125 | −1,4% | −6,8% | −6,3% | −3,1% (123,0 → 119,2) |
| Frame p95, ms | 11,4 | 12,0 | 13,6 | 13,1 | 13,0 (without: 11,6) |
| Fractured footage, ms | — | 14,6 | 14,4 | 15,3 | 14,1 |
| All the pieces sleep through 15 s | — | yes | no | no | land-based 183/183; in water 1, sleeps to 30 s |

After repairing (2026-11-08) `destruction_compare.py performance` gives `pass`: " 183/183, in 1 water (sleep to 30 s: 1/1), underground 0". One barrel rivet rolls off the edge of the site into the water at 12 m below ([analysis](#fixing-the-physics-of-the-wreck)).

The frame with the breakdown of v2 and v3 are the same, 14–15 ms: the replacement of the body for pieces takes 0,1–0,26 ms (`break_ms`). The first measurement was 61 and 105 ms. They included the work of the test bench: on each breakdown he read `.fracture` anew and built shells of pieces for his measurements. Now inside the measurement window, the test bench does not do this, and `on` is remeasured. The price of v3 is given by the chunks that fail: they fall to the end of the window and do not fall asleep. The journal analysis no longer requires 8–20 chunks: in 3 format, they are up to 64. Neson via 15 with it now shows in output and in `pass` rather than cutting off parsing.

**Selection of flight** — `JIVAT_FRACTURE_MOTION`, four-run `working-12`:

| hit/falloff/outward/spin/cap | barrel: decay, cm/stand | box: decay, cm/stand/fail |
|---|---|---|
| 0/—/0/0/— (supplementary) | 68,9 / 1 | 2,0 / 23 / 0: the box is like v2 |
| 250/45/60/4/450 (Current) | 70,0 / 2 | 75,6 / 1 / 14 |
| 250/45/150/4/450 | 71,4 / 2 | 89,5 / 2 / 16 |
| 200/60/120/3/300 | 69,6 / 4 | 83,6 / 0 / 9 |
| **150/60/120/3/200** | 70,8 / 3 | 80,5 / 2 / **4** |

Proposal — `hit=150,falloff=60,outward=120,spin=3,cap=200`. With 2026-11-08, it is `FractureMotion` (silence leader's decision); 4 the failure of this line has been removed [clearance](#fixing-the-physics-of-the-wreck). No one seems to be blowing up. The decay occurs with any non-zero flight. Selection changes the box:
-  200 cm/s instead of 450 reduces the gaps from 14 to 4;
- the boards are laid smoother, the box is laid out to the sides.

The rebound does not change the barrel: it does not carry out, it falls to the side (below).

**What you see on the clip.**
- **Barrel.** The barrel rolls towards the impact. For a second, it lies flattened basket: rivets fan, hoops and remain on the rivets. It reads "the barrel was"crushed, not "the barrel crumbled into rivets". Real hoops fall, rivets come out ([How it breaks down in practice](#how-it-breaks-down-in-practice)). Our hoops are closed, hard rings from 16 prisms, and the rivets don't come out of them. No single fly-off changes this: the decay of 69–71 cm in all five variants, and it is given by falling to the side. You need your own logic for the hoop, for example, a push along the axis of the barrel or the opening of the impacted hoop. This is a user decision, the task was not done.
- **The barrel lies.** The rivets lie on the convex side, on the rib - 2 from 35, leaning against the pile. Nothing is lost, to 5 with everything still. The teeth of the broken three rivets with 3 m can not be distinguished, near - barely. The barrel in the shadow of the fern is dark whole and pieces are the same. The dark seams between the rivets in this light can not be distinguished.
- **Box.** The box opens with a box: the boards of the cover fly forward at 1–1,5 m, the walls fall out and lie flat, fall and the racks. Near the boards are read by the same moist tree as the whole box, with the same moss spots. On the front sides of the baked dark stripes from the bars are visible (already known, [higher](#cutting-the-3-version-and-box-debris)).
- **The box loses the boards - the main flaw.** About a third of the boards go underground before your eyes: a thin board lies down and sinks into the ground in a second. In the frame of the "pieces" near the boards is noticeably smaller than it was in the box. The failure of two kinds:
  - boards cover fly at a speed of 3,9 m / s and go underground when falling, to 1 s;
  - boards lying flat beneath others sink at a speed of 0–20 cm / s, for 1–2 s

  Without additional spreading, nothing fails, but the box then stands. The barrel of failures is not in any variant.
- **Possible cause of failure** — board thickness against penetration Jolt. `PhysicsSettings::mPenetrationSlop` in the engine is not specified, so the 2 cm. Board shell - 2,2 cm, after the slinging of 1,9 cm. The lying boards sit in the ground at 2,0–2,9 cm, that is, for the entire thickness of the board. The solver can push such a board on the other side of the one-sided triangles of the earth. Rivet in 2,5 cm does not fail: its shells are segments thicker than a tree by a deflection, up to 7,7 mm. It's an engine; he didn't touch the task. Repair options:
  - lower tolerance;
  - the smallest thickness of the 3–4 cm shell in cutting;
  - slender-check.

  It's the same risk as [trap-bound](#how-other-projects-handle-this): "Thin boards".

**What didn't go away and why** (up to [repair](#fixing-the-physics-of-the-wreck); then there was the fall, the sleep and the penetration of the shells):
- **The failure of the box boards.** Violates "nobody failed", "nothing is missing in front of your eyes" and sleep through 15 s the help of the brain. Hence the p95 2,12 physics ms in five things.
- **Penetration of 2–3 cm at 1 cm.** Same Jolt 2 tolerance see: Any lying piece of v3 sits on it.  v2 lumps thicker, and penetration of 0,4–0,9 cm.
- **"The largest in 4 times the median".** The details of one box or barrel are almost equal: a whole rivet of 3,3 l, boards of 1–5,7 l.  1,5–1,9 ratio of v3 and 1,9–2,1 y v2. For the class of "details" this fence is unattainable without chips and small debris. Slipping is a step of the 3 system.
- **The barrel lies in a ligament.** The number of fences is not caught, it is visible only on the clip.

## Fixing the physics of the wreck

2026-11-08, branch `codex/debris-physics-fix`. Three finds of the `own-wood-fracture-clip` booth: box boards fail, hoops hold rivets, a fly-up needs a matched.

**Cause of failure - admission of penetration, measurement.** Experience without a world: a barrel and a box of `working-12` on a flat floor of two triangles. The strike is the same path `meleeStoppedMovableVob`, the default flight 150/60/120/3/200. Measurement – 15 s, center of the piece below the floor and `CollideShape` with the floor. The time code of experience in the contract was not included in the branch.

| `mPenetrationSlop`, pin-curtain | box: Failed/Worst Entry | barrel: failed/worst |
|---|---|---|
| 2 cm (Jolt), there | **16 from 38** / 2,00 cm | 0 / 1,81 cm |
| 1 um, there | 0 / 1,20 | 0 / 1,29 |
| 0,5 um, there | 0 / 0,81 | 0 / **2,06** |
| 2 no | 10 from 38 / 2,00 | 0 / 1,92 |
| **0,5 no** | **0 / 0,50** | **0 / 0,50** |

On the test bench the same: 0,5 cm with the previous flight 250/45/60/4/450 — 0 dips at the box instead of 14 (this run is still with a global tolerance; he touches the pieces just like the mask of the layer below). The board thickness of 1,9 cm sits on the entire tolerance of 2 cm and goes beyond the one-sided triangles of the earth.

**The second reason is the convolution of the variety of contacts.** Rivet and part of the boards are composite pieces of 2–5 shells. Jolt (`mUseManifoldReduction`) fuses the contacts of all shells with the ground into one variety of four points, and the remaining shells sink without resistance: 2,06 cm at tolerance 0,5. This did not change the 8 position steps (2,12 cm), nor the patch of the deepest point for the layer of pieces (2,06 cm), nor the mass in 10 times less (2,03 cm).

**What's done in the engine:**
-  0,5 cm tolerance for pieces only. The first version put 0,5 cm globally and worsened the Ragdoll test benchs (below). The user's decision global `mPenetrationSlop` remained 2 cm. Vendor Jolt added `PhysicsSettings::mFineSlopLayers` and `mFinePenetrationSlop` (commentary `GothicAI:`modeled `mDeepestContactLayers`). Contact with at least one body in a mask is resolved in `ContactConstraintManager::sSolvePositionConstraint` with a low tolerance. The body from the mask takes it the limit of penetration of LinearCast into the body `PhysicsSystem.cpp`. The mask is `C_Fragment` only, the tolerance of `CollisionWorld::fragmentPenetrationSlop` = 0,5 cm. All versions, including the original v1, receive it; ragdolls, items and furniture - no.
-  3 Version Pieces Are Created Without Convolution of Contacts (`CollisionBody::setFracturePiece`).  v1/v2 and all other bodies have the same convolution.
- Hoops. Every break 3 - Your own group Jolt (`CollisionWorld::newFractureGroup`numbers 2³¹, separate from ragdolls) and `GroupFilterTable` by chunks (`fractureGroupFilter`): only pairs are turned off `METAL`–`WOOD`. You can not use your own filter class: Jolt is assembled without RTTI. The filter lives with the piece to the end, the save restores it. With the earth, the world, pieces of other breakdowns, ragdolls and among themselves, hoops and wood collide as usual.
- Default flight — `hit=150,falloff=60,outward=120,spin=3,cap=200`. `JIVAT_FRACTURE_MOTION` it still changes it without assembly.

**Test setup:**
- Numbers in [fence-board](#clip-was--became-and-fences).
- The barrel splits into 80,7 cm, all 4 hoops lie flat on the ground (tilt 86–90°). Below 1 cm above the ground, they do not rise: they do not lie on rivets.
- Box: 0 lapses from 38, all asleep.
- The test bench measures the shell by contact Jolt (`max_native_floor_penetration_cm`), the drawing - on the ground under the tops (`max_visible_terrain_penetration_cm`), counts hoops on the ground (`metal_on_ground`). Couples `METAL`–`WOOD` of one 3 breakdown in the penetration of pieces into each other do not go.

**clip** —  [`clips/barrel-was-now.mp4`](clips/barrel-was-now.mp4) and [`clips/crate-was-now.mp4`](clips/crate-was-now.mp4), reassembled (left `working-11`, right `working-12`). The barrel now opens with a fan of rivets, the hoops fall in the middle to the ground - "not a flattened basket". The box is laid out with boards, all boards are in place.

**Contract `gothic-physics-contract`:**
- A stack of four slabs on the floor.  `METAL` Plate passes through `WOOD` of its breakage to the floor (1,00 cm), the second `METAL` lies on it (3,00). Small `WOOD` passes both and lies on a large (5,00). Same stack of v2 stands as it was: 2/5/7/9 cm.
- Table Jolt misses pairs `METAL`–`WOOD` of another breakdown and a normal body.
- The silence of the flight is checked in a separate world, without a variable: limit 200 cm / s, rotation 3 rad / s, far piece `120 + 150·e^(−92/60)`. Direction and attenuation are checked by the same clear numbers: with new `outward=120`, the contribution of the "outside" in the near piece is stronger than the impact.
- Low layer tolerance: 4 cm board born in 1,5 cm in one-sided floor. As `C_Fragment` it is beyond 2 with pushed to 0,500 cm how `C_Item` stays on 1,451 cm (its tolerance of 2 cm).
- Thin blades – like on main: without the deepest point patch, the 1644 cane and 6863 rapier fail at the 7 step, with the patch held.

**Regression "to | after".** Ryzen, `main` (`0dfa5d24`) and branch, `JIVAT_CONTENT=` (originals), `GOTHIC_AI=0`. Middle column - the first version with a global tolerance of 0,5 see: `ragdoll-joints` and `furniture-parts` there are run twice on each side, the numbers coincided to the sign. Right - the result, 0,5 cm only for `C_Fragment`.

| Test setup | up to, `main` | globally 0,5 cm | result: 0,5 cm at pieces |
|---|---|---|---|
| `gothic-physics-contract` | — | passes through the control 6863 | passing, the control of the blades as main |
| `ragdoll-joints`: disturbances of the anatomy of the lying / for falling | 6 / 25 | 8 / 31 (`slope0` foot −73°, `cliff` head sideways −176°) | **6 / 25**,  `ragdoll_joints.py` 's output matched to sign |
| `furniture-parts`: tabletop | 2 part, 10,3 cm inwards, PASS | 0 parts, FAIL | **2 parts, 10,27 cm, PASS** |
| `furniture-parts`: objects, the gap of the shell to the support, cm; step p95 | −1,15 / −1,15 / −0,06 / −0,06; 0,569 ms | −0,00 / −0,50 / −0,50, no further | **as main**; 0,561 ms |
| `destruction` (original v1), `functional` | **FAIL**: a piece of fireball through the floor of the tavern (y −29 310 cm) | PASS | **PASS**: 24/24 sleep, fail 0 |
| `water-bodies` | PASS,  16,2 / 11,4 / 12,2 sleep with | PASS, 16,2 / 11,5 / 12,5 s | **PASS, 16,2 / 11,4 / 12,2 with** — as main |
| `own-wood-fracture-clip`, working-12 | — | 0 failures, everything sleeps | the same numbers before the sign, the clips did not change |
| `placed-items` | FAIL training "owned table preparation requires admitted owned and excluded authored Items on one native table" | same FAIL | it does not run out – it falls on `main`, with empty and regular content |

**Budget and a rivet under the court** (`destruction-on`, working-12, 0,5 piecewise):
- Final run `destruction-off`/`destruction-on`, parsing `destruction_compare.py performance` — `pass`. Physics p95 1,80 ms (without 0,70 destruction), 0,71, FPS 123,0 → 119,2 (−3,1 %), a frame with a 14,1 ms.
- Sleeping through 15 s: " 183/183 sleep on land, in 1 water (sleep to 30 s: 1/1), underground 0".
- First run after adjustment of tolerance: through 15 183 from 184 slept, one rivet of the barrel did not sleep. Disassembly - test bench with `destruction2_start` and `destruction2_fell` trace: same fireball, no measuring window.
  - No piece is born in the ground: center above the ground, penetration of the shell is no more than 0,28 cm.
  - Through 4,3 from the rivet 13 rolls down the slope: 3,5 m / s, on 22 cm above the ground, the shell is not in the ground. The frame later under its center there is no ground on 4 m down: it rolled off the edge of the court.
  - Through 13–40 with it lies on 12 m below the site. Above it at 20 m there is no surface, the bottom at 13,7 m below, `waterRay` gives water at the level of its center. She's swimming.
  - To 40 with she sleeps, all 184 pieces sleep. The float falls asleep as follows: 2 with almost no movement allows sleep, then another 2 c - sleep Jolt. Falling into the water on 5–7 c, to 15 c it does not have time.
  - This is not a failure through the ground or cutting: the fireball spreads rivets to 10–13 m, and the `five` site stands at a cliff above the water.
- **Sleep Gate (User Decision).** Pieces on land must sleep through 15 s. A piece that is on 15 c in water (`waterRay` from the center of mass, surface not lower than 50 cm below it), is considered separately. It passes if there is no surface above it within 20 m, that is, it is not underground. His sleep at the last mark ( `destruction-on` — 30 c) goes to the bottom line. The test bench writes at each piece on the marks `center_cm`, `in_water`, `under_ground`.
- **Cleaning up pieces.** The engine removes the sleeping pieces that have expired or further 30 m from the hero (`cleanupFragments`). The test bench writes about this `destruction_fragment_retired` with cause and distance. The analysis does not consider such a piece a loss, and the loss without cleaning is explicitly called: "pieces [...] of ... lost without cleanup". On the run, where cleaning has not yet been written, the analysis and falls: six pieces to 30 s the. Test — `scripts/tests/test_destruction_compare.py`.

**Regression of Ragdolls - decided:** small tolerance for pieces (only user decision 2026-11-08).
