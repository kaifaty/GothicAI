# Processing meshes for the 3D pilot

Manual offline pipeline for [generator-pilot](../../../../reports/content/2026-10-3d-generators/README.md). The game doesn't run it itself. Concepts and Generation – Individual Steps.

## Concept model

The main path of the 2 phase with 2026-10-20: the model is built on its `image_gen` concept, 3D generators are not used ([barrel](../../../../reports/content/2026-10-barrel-from-concept/README.md)).

```sh
B=/Applications/Blender.app/Contents/MacOS/Blender
$B -b --factory-startup -P scripts/content/mesh3d/blender/barrel.py -- \
  scripts/content/mesh3d/blender/barrel.json /absolute/output/barrel
$B -b --factory-startup -P scripts/content/mesh3d/blender/compare.py -- /absolute/compare.json
uv run --with numpy --with pillow python scripts/content/mesh3d/iron_material.py \
  /absolute/maps/own_prop_iron_band --target R G B
```

Your texture on the subject:

```sh
$B -b --factory-startup -P scripts/content/mesh3d/blender/bake_atlas.py -- \
  scripts/content/mesh3d/blender/barrel-atlas.json /absolute/output/barrel-atlas
uv run --no-project --with numpy --with pillow python scripts/content/mesh3d/pack_prop.py \
  --bake /absolute/output/barrel-atlas --visual NW_HARBOUR_BARREL_01 --name mesh3d-barrel-atlas \
  --output ~/.local/share/gothic-ai/content-staging/mesh3d-barrel-atlas
```

`bake_atlas.py` gives the model a new sweep-atlas and bakes in it tiled materials of the stage 1. On top, add the tone of each detail, dark crevices at the edges of the boards, light erased edges, burnt top, wet bottom and AO. Each zone is then stretched in contrast and returns to its measured average color. The average is considered for all the Texels of the zone; `measure_ao` in settings sets the zone threshold baked AO, and then the average is taken only on the open faces, without the inside of the boards, joints and ends under the bars. The whole zone gets reinforced.  `glb` and `maps_dir` paths in settings - inside `content-staging`.  GLB has only one UV, an atlas, and atlas materials with sound groups. `pack_prop.py` it packs the atlas into DDS once and gives each GLB material its `materials.json` key to those files.

Wear on the model, as in roofs of parts ([path](../../../../docs/remaster-pipeline.md#material-from-the-model)), is turned on by the setting keys. Without them, the object is baked as before, bit by bit:
- `crevice` — dirt or moss (by color) at the joints between parts, short AO on 2 cm;
- `streaks` — downstream of the details above. From each texel, the beam goes up along the surface, along the path of the water, and finds a hoop or edge above it: under the iron of rust, under another piece of dirt. The streams fade at `length` meters and go in columns about a width of `column`;
- `wet_roughness` — the bottom is wet, until this roughness; rust and dirt matte.
- `metal_scale` — metallicity factor `metal`. Rusty and dirty iron is almost not metal, and the metal has no scattered light: in the shadow of the hoops, the barrels at 0,67 came out in black stripes, although the original they are lighter rivets. The barrel — 0.

Wear is placed before the zone is brought to its average color, as well as the AO. Masks are written next to the atlas (`atlas-crevice.png`, `atlas-rust.png`, `atlas-drip.png`, `atlas-wet.png`).

Only on the port barrels so far (`barrel-atlas.json`), [play-test](../../../../reports/content/2026-10-barrel-from-concept/README.md#wear-on-the-model-and-hoops).

The relief of the tile is baked weakened: the filter of the 1 (`bakeoff.filtered_maps`) stretches the relief of any tile to a full range, and in the game the tree looked extruded by an imitation, and the fabric - hard and sparkling. The strength of the map of normal tile - according to the material of the zone: fabric, carpet and bag ×0,12, its procedural glass, wax and bone ×1, everything else ×0,25; `tile_normal` in settings sets it for the zone. The fabric, rope and fur do not have light erased edges (`edge_wear`, default 0,7 edge masks). Both values are written in `metrics.json` by zone. [Measurements and game comparison](../../../../reports/content/2026-10-prop-relief/README.md).

The box and the original measurement. Box tiles are first collected by `market_tiles.py --spec scripts/content/mesh3d/blender/crate-tiles.json`, the atlas is written into the set of the market:

```sh
ST=~/.local/share/gothic-ai/content-staging/market-set
$B -b --factory-startup -P scripts/content/mesh3d/blender/crate.py -- \
  scripts/content/mesh3d/blender/crate.json $ST/build/crate
$B -b --factory-startup -P scripts/content/mesh3d/blender/bake_atlas.py -- \
  scripts/content/mesh3d/blender/crate-atlas.json $ST/build/crate/atlas
# C++20  ZenKit as target-measures.cpp: position in NEWWORLD.ZEN and the average color of the texels of the mesh
c++ -std=c++20 -O2 -DZKNO_REM=1 -D_ZK_WITH_MMAP=1 -Iconverters/zengin/vendor/ZenKit/include -I<zenkit build>/include \
  scripts/content/mesh3d/prop-survey.cpp <zenkit build>/libzenkit.a <zenkit build>/vendor/libsquish/libsquish.a -o prop-survey
./prop-survey "<Gothic II>" NW_HARBOUR_CRATE_01.MRM
```

The table and the shop are built the same way `table.py` + `table.json`, `bench.py` + `bench.json`Atlases `table-atlas.json` and `bench-atlas.json`. Common details lie in `parts.py`: board, leg bar with narrowing, stone, G-corner, strip, nail and export with details numbers. The box is assembled by the same module, GLB has not changed. Target zones can be redefined in settings (`zones`): the bench supports stone, like the original, with a group `STONE`.

The chest is a MOB model with two attachments: `chest.py` + `chest.json`, atlas — `chest-atlas.json`. The target is in the settings (`goal`) because the chest is not in the pilot's kit. `finish_nodes` from `parts.py`, writes each set of parts with a separate GLB node with the attachment name (`BIP01 CHEST_BIG_0` - case, `BIP01 CHEST_BIG_1` - cover); `finish` — same-knot. The cover is built entirely in front of the hinge axis (`hinge` - the beginning of the lid node in bind pose) and above it, so when rotating it does not enter the body; stock-script `metrics.json`. The edges inside the closed chest get their `INNER` zone with their color target. With `nodes` `bake_atlas.py` bakes nodes into a shared atlas and divides them by name again. [Report](../../../../reports/content/2026-10-chest-from-concept/README.md).

`../barrel-material-measures.cpp` — zonal measurement of the barrel by its texture `NW_CITY_BARREL_01` (side, bottom, rows of hoops). It is assembled in the same way as `prop-survey.cpp` and sets goals `barrel-atlas.json`. Wood tiles of all four items – `mesh3d-barrel-wood-stave` and `mesh3d-barrel-wood-head` materials in the registry.

`crate.py`  `crate_pile.py` and 21 October 2026 build port boxes according to the plan [report](../../../../reports/content/2026-10-crates-redesign/README.md). Common box — `harbour_crate.py`:
- on the ends of the corner racks on top of horizontal boards and a rope handle between them;
- on long faces horizontal boards of different widths and one vertical bar in the middle;
- a lid of boards along the box, a dark box behind the slits in its `OWN_PROP_WOOD_INNER` zone with its purpose;
- wear geometry: different width and slight slope of the boards, the boards slightly protrude or drowned, one broken with a hole on the box, one board of the lid is shifted.

Boards and bars are measured on open texels (`measure_ao` 0,5), the target is the color of the original in the frame: [report](../../../../reports/content/2026-10-crates-redesign/README.md#color-on-visible-edges). There is no metal except for the nails of a single box. Nail hats are trihedral and sunk into a tree at 1 mm, without a base; these are the only open ribs, and the number of them is in the `metrics.json`. Hats touch bbox target. Each detail is written in the `_part` attribute, and `bake_atlas.py` tones on it. Wood Tiles – `own_prop_wood_crate`, four boards per tile; seamless only along the fiber (`axes: v`): otherwise, the crosslinking shifts the joints of the boards from the quarters, and each board of the model catches the strip of the neighboring one. The former pilot box with a frame on each edge and G-corners - in the history of git and the [pilot's report](../../../../reports/content/2026-10-crate-from-concept/README.md). `prop-survey.cpp` displays only numbers: where are the copies of the visual (for the frame of the test bench) and the average color of the texels that the mix uses, with division into "tree" and "gray" by R/G.

`barrel.py` removes the profile from the alpha of the view in the front (`front` - the path inside `content-sources`), the rest of the parts takes from `barrel.json`: the number of rivets, position and height of hoops, joint, crown, boards of the cover. Writes `model.glb` and `metrics.json`. `compare.py`  GLB rendering with one light and camera on the list of species, materials `ours` takes from `maps_dir/<ключ>/`. `iron_material.py` makes seamless wrought iron with a medium color of measurement.

### The rubble of the barrel

With the `debris` key in `barrel.json`, the same `barrel.py` run writes next to `model.glb` another `model.debris.glb`: details into which the barrel falls apart. This is a 20 beds thickness of 2,5 cm, ten of them are cut across with a torn edge (half bound by `ACROSS` and broken only at impact, [linkage](../../../../reports/physics/2026-11-destruction-bonds/README.md)), 8 bottom boards and 4 hoop. Each detail is a glTF knot in the position of the whole barrel. The details build `barrel_debris.py` at the same angles, levels and profile as the whole; the whole `model.glb` of the key does not change. In `metrics.json`, the `debris` section gives open ribs, inverted shells, penetration of pieces into each other and the departure of their outer surface from the whole. The wreckage atlas bakes `barrel-debris-atlas.json`: the same tiles, targets and wear as the whole, plus the zone of the inside, the fracture and the inside of the hoops. Detailed — [note](../../../../reports/content/2026-11-wood-fracture/README.md#the-rubble-of-the-barrel).

```sh
ST=~/.local/share/gothic-ai/content-staging
$B -b --factory-startup -P scripts/content/mesh3d/blender/barrel.py -- \
  scripts/content/mesh3d/blender/barrel.json $ST/mesh3d-barrel-concept/debris
$B -b --factory-startup -P scripts/content/mesh3d/blender/bake_atlas.py -- \
  scripts/content/mesh3d/blender/barrel-debris-atlas.json $ST/mesh3d-barrel-concept/debris-atlas
uv run --no-project --with numpy --with pillow python scripts/content/mesh3d/pack_prop.py --debris \
  --bake $ST/mesh3d-barrel-concept/debris-atlas --visual NW_HARBOUR_BARREL_01 --name mesh3d-barrel-atlas \
  --output $ST/barrel-wear-metal0
$B -b --factory-startup -P scripts/content/mesh3d/blender/debris_views.py -- \
  WHOLE.glb $ST/mesh3d-barrel-concept/debris-atlas/model.glb /absolute/views WHOLE_MAPS $ST/mesh3d-barrel-concept/debris-atlas/maps
```

 `bake_atlas.py` keys for debris:
- `"nodes": "*"` — bake all GLB nodes with one atlas and give them back to the nodes;
- `tiles` — tiles from another folder;
- `ao_floor` — do not let the AO zone fall below the value. The edges that in the whole pose touch another piece, otherwise baked black, and after breaking them you can see them;
- negative `_part` leaves the edge of the tone on the sector, as if the hoops were whole.

`pack_prop.py --debris` puts an atlas in `materials/<name>-debris/` and adds keys to the existing one `materials.json`. GLB it puts as `meshes/<name>/model.debris.glb`, files intact and `meshes.json` doesn't touch. `debris_views.py` renders three types: a whole next to the collected debris, debris blown up and a large broken rivet from the inside.

Archer's quiver `ITRW_QUIVER` — `quiver.py` + `quiver.json`, `quiver-atlas.json` atlas, tiles `quiver-tiles.json`. Its frame is the frame of the `Quiver` engine: the mouth at the beginning of the coordinates, the axis along −Y, +X to the body. Belts go to the belt along the horizontal of the world, the inclination is considered as in `Quiver::fit`. `quiver_place.py` hangs a baked quiver on the layout of the thigh and belt with specified shifts under the armor. [Report](../../../../reports/content/2026-11-quiver/README.md#model).

### Folded edges

`parts.py` at the end of the assembly, the normals of all facets are counted (`recalc_face_normals`). The part is open shell, he can choose the wrong side. Cycles it lights both sides of the edge, so in Blender this detail looks right, and in the game it is visible inside out and comes out black; it was the market candle (#343). `"backfaces": true` in `compare.py` settings, the inside of each face is filled with a flat purple color. The detail, which is visible inside out, becomes purple from any kind of.

`"fit": "extent"` (in settings or in the subject) fits into `target_height` the longest side of bbox, not the height: the long counter and flat carpet do not get out of the frame.

```sh
cat > /absolute/backfaces.json <<'EOF'
{"out_dir": "/absolute/out", "size": 512, "samples": 16, "target_height": 1.0, "fit": "extent",
 "maps_dir": "/absolute/none", "scales": {}, "backfaces": true,
 "views": [{"name": "fl", "elevation": 18, "azimuth": 35, "distance": 3.0},
           {"name": "bl", "elevation": 18, "azimuth": 145, "distance": 3.0},
           {"name": "top", "elevation": 70, "azimuth": 20, "distance": 3.0}],
 "items": [{"name": "candle", "glb": "/absolute/candle/atlas/model.glb", "materials": "own"}]}
EOF
$B -b --factory-startup -P scripts/content/mesh3d/blender/compare.py -- /absolute/backfaces.json
```

Closed detail count can also turn the whole: so it was with the fireplace cap, which has an upper row lies on the wall and has no depth. Therefore, `parts.py` counts the volume sign of each closed part and writes the number of twisted parts `metrics.json` (`inside_out_parts`). The edges are checked by the position of the vertices, so that the detail with the matching vertices is also considered closed. `hearth_set.py models` it falls off if there is such a detail. The GLB of any set is checked `volume_check.py`:

```sh
$B -b --factory-startup -P scripts/content/mesh3d/blender/volume_check.py -- /absolute/model.glb
```

Purpur only tags what the camera sees. The reflected rays do not carry it: otherwise two matching faces (the neck and the ring of the candle handle) would paint each other. Purple on the view - not always a mistake. One-sided detail (the back against the wall, the shield substrate) can be seen inside out only from where you can not look in the game. Mistake: Purple on the side the player sees.

You have to fix that part in her `<item>.py`:
- close the shell: a hidden cover, like a candle, the ends of a rope and the ears of a wolf; the closed shell count is not wrong;
- part, which is conceived unilateral (the riveting of a group of barrels, the fringe of the carpet, the shield substrate), build with the correct circumvention of the faces and take the number through `P.new_part(wound=True)`. Its edges do not fall into the count of normals, and the circumference remains as the script set it.  `parts.py` nail hats go out on their own.

Another source of inside-out is a concave polygon. Total triangulation can place a triangle on top of a concave angle, and it looks backwards. So it was with the front of the board of the wolf tablet; now its edges are gathered by a fan from the center.

The test "normal from the center of the part" is not suitable for this: the open strip and single face have no inner side, and the test sign means nothing.  2026-10-21 test passed on all 19 market items and five pilot items. Inside out found in seven market items, pilot doesn't have it; parsing [`docs/own-content.md`](../../../../docs/own-content.md).

### Concrete boundaries

Black wedges on a render without purple are another mistake: two details come into each other, and their faces lie in the same plane. Cycles it is black, and in the game it is dark (z-fighting). It was at the chest: the neighboring segments of the rim of the lid overlap at the junction, and their ends coincided. It is treated by shifting one of the faces to 1–3 mm: in the chest, every second segment is already 3 mm on both sides (`rim_step`), and the wall boards end at the pillars, rather than go into them.

`coplanar.py` finds places like this without rendering. It needs GLB of the `<item>.py` assembler, not GLB of the atlas: the part number is only in the first (attribute `_part`). In a model without `_part` (`barrel.py`) part is considered a connected piece.

```sh
$B -b --factory-startup -P scripts/content/mesh3d/blender/coplanar.py -- \
  /absolute/build/cart/model.glb /absolute/build/bench/model.glb --json /absolute/coplanar.json
```

Pair – two triangles of different parts in the same plane (closer to 0,1 mm), which overlap more than 0,1 mm².
- Normals look in different directions: details touch the edge. These lines are not visible, there is nothing to rule.
- Normals look in one direction: faces are drawn at the same depth. Script takes dots in 0,3 mm before overlap:
  - `hidden: inside …` — each point inside another closed part: the end of the board in the rack, the face under the adjacent part;
  - `hidden: ground` — the bottom of the model is the bottom of the ground. The stains are visible, so you can decide;
  - `look` — everything. If you can see it, you decide on the coordinates `lo`/`hi` and normal. This happens with the face inside the closed chest, with the back against the wall or with the top of the bar under the countertop, which is visible only in the gap 5 mm.

The script prints `look` pairs, and with `--all` still hidden and touches. Before editing, it is worth taking a close-up of the place in Cycles: the ceiling comes out black. Shift 0,5 mm in design (side boards of the chest cover and the ends of the rim segments) the script no longer considers a coincidence.  2026-10-21 test passed on all 19 market items and five pilot items; parsing [`docs/own-content.md`](../../../../docs/own-content.md).

### The wreckage is in detail

Your wooden thing breaks into its parts, not on blocks ([note](../../../../reports/content/2026-11-wood-fracture/README.md)). Next to the model lies `model.debris.glb`: the same world (meters, +Y up), the pose of the whole thing, one node glTF - one piece with the name of the part. A piece is one or more closed parts, plus open little things (nail hats) that are only drawn. Materials and `extras.group` – like the model. No more 64 pieces; inside.

Port box debris builds `../crate_debris.py` from baked model and its atlas. He throws the dark box, puts nails on their boards and on seed pricks the 3–4 board along and breaks the 1–2 across. UV new faces are taken from the islands of the same board, dark islands are replaced by the opposite or face:

```bash
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/mesh3d/rigging_set.py debris   # atlas/model.debris.glb
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/mesh3d/rigging_set.py pack --set <набор>
scripts/fracture.sh content ~/.local/share/gothic-ai/content-staging/<набор>   # .fracture версии 3
$B -b --factory-startup -P scripts/content/mesh3d/blender/debris_view.py -- <model.debris.glb> <albedo.png> <папка>
```

A fracture that divides into few shells: troughs on one straight line, tops on another, the same slope through the thickness. Then the body and each tooth bulged out. The second chip in the other half raises the number of shells to 18 at the limit 16.

## Installation and launch

Blender **5.2.2 LTS** (same-rule 5.2what Mac) is installed by an official portable archive with a fixed SHA-256 in `~/gothic-ai/mesh3d/blender` on Ryzen. The installer first shows `df -h ~` and requires a 23 GB before unpacking to keep the 20 GiB. `run-ryzen.sh` it only copies the Python files of this module to its folder and runs `blender -b -P` via `gq batch`: 6 streams, 8 GiB RAM, without GPU. Workbench  Mesa llvmpipe is not a window.

```sh
ssh ryzen bash < scripts/content/mesh3d/blender/install.sh
# The inputs are pre-copyed into your own folder on Ryzen.
sh scripts/content/mesh3d/blender/run-ryzen.sh postprocess \
  --raw /absolute/input/raw.npz --target /absolute/mesh3d-pilot.json \
  --id barrel --out /absolute/output/barrel
sh scripts/content/mesh3d/blender/run-ryzen.sh parametric \
  --target /absolute/mesh3d-pilot.json --id barrel --out /absolute/output/control
sh scripts/content/mesh3d/blender/run-ryzen.sh sheet \
  --variants /absolute/variants.json --out /absolute/output/barrel.png
sh scripts/content/mesh3d/check-blender.sh
sh scripts/content/mesh3d/blender/run-ryzen.sh synthetic --out /absolute/output/synthetic
```

All paths of runner's arguments are absolute paths to Ryzen. Results and archives are not added to the git.

## Entry and processing

`raw.npz`: `vertices (N,3)` f32, `faces (M,3)` i32,  `color (N,3)` f32 linear, optional `metallic (N,)` and `roughness (N,)`. Nearby `meta.json`: `{"up_axis":"+Z","meters_per_unit":1.0}`; all six sign axes upwards are supported.

Target: A separate object, target array, or `{"targets":[...]}` with fields `id`, `visual`, `kind`, `bbox_min`, `bbox_max`, `budget_tris`, `zones:[{key,group,role}]`. For several purposes, it is necessary `--id`. `kind` describes a type of game resource, such as `static_mrm`, and does not select a game resource UV. The optional `uv_projection` explicitly defines `cylinder` or `box`; without it, horizontal cross-sections of the mesh are analyzed. Barrel `id=barrel`, `kind=static_mrm` from PR #312 shaped cylinder.

`postprocess.py` aligns horizontal OBB and bbox, merges close vertices, removes small components, nested closed shells and internal faces of non-manifold joints, closes only short hole contours. The boundaries of the materials are simplified separately and protected from Collapse; then go Collapse budget and Planar 5°. In the rotational body, Planar is applied to covers and flat areas, preserving the triangles of the curved side. After triangulation, the internal diagonals are rearranged to improve the shape of the triangles, preserving the boundaries of materials and sharp angles. Metallicity >0,5 target METALWithout it, a dark neutral cluster is used OKLab. The tree is distributed over 1–3 clusters with neighboring smoothing. UV measured in meters, the hard edges of 30° split.

UV are assigned to connected areas: common ribs miss the pouring at a normal angle less 20°. The covers and bottom receive a flat XZ-projection, the side of the rotation body is cylindrical, the rest of the areas are box in their own way OBB. The site has a common projection, beginning and scale; the cylinder is divided by meridians so that the seam lies on the border of the sections. U —  `sqrt(R² + R'²)` integral over the average horizontal profile R(θ): area weights, 32 periodic bins and smoothing `[1,4,6,4,1]/16`. The narrow section uses a covered angular interval with the same bin density, at least three. Before constructing V, the radius is normalized to R(θ) so that an uneven sample of the ellipse does not create a false slope of the meridian. The radius is then averaged in 33 height bins, interpolated and smoothed by the `[1,2,1]/4` core with linear extension of the edges. The accumulated length of the profile segments sets `V(h) = ∫ sqrt(1 + r'(h)²) dh`. There is no angular dependence of V and individual triangle corrections.

Output: `model.glb`, `collision.glb` with separate convex shell components, `metrics.json`, `scene.blend`. GLB — meters, glTF +Y up;  X reflection and centimeters remain the game boot. Material names are equal to zone keys, `extras.group` is saved. Colors of zones serve as diagnostics; the generator's texture is not baked. Metrics contain budget, topology before normal splitting, proportion of zones by area, projection of UV, number of sections and jumps of UV on the inner edges, time.

`parametric.py` builds control over `id=barrel` or `id=crate`/`box`: individual convex rivets, three hoops and covers or boards, ribs and corners. The common handler specifies bbox, zones, UV and exports. The control system maintains its own `raw.npz` and `meta.json`.

## Comparison sheets

`sheet.py` receives JSON with `title` and array `variants`. Option string: `label` (model × concept × sid) `concept` (PNG), `raw`, `meta`, `result` (result folder). The paths inside JSON are counted from it;  `label` is sufficient for parametric control and `result`. All variants of the subject, including control, are supplied in one array.

Five columns: concept, raw color of the tops, zone, UV-chess 10 cm, frame. Signatures are taken from `metrics.json`; the missing concept is clearly.

Portrait sheets fit across the width of the camera. Checking five lines on Ryzen via `gq batch`: 1848×2250, camera boundaries matched to canvas, title and captions uncut.

## Checks and limitations

Current acceptance halted after two identical V failures on treated dense barrels. Clean tests — 60/60. Complete CPU-run Ryzen check synthetic and real targets barrel/crateFour parametric controls and four sheets 6/8 all the models have passed all the quality criteria. All eight have bbox and budget, 0 open /non-manifold edges and internal jumps UV. IoU iron of four dense models — 95,45–96,87%. All 16 visual/collision GLB passed glTF Validator 2.0.0-dev.3.10: 0 errors and warnings. Three sheets of 1848×954, portrait sheet of a real barrel — 1848×2250; signatures and camera boundaries checked.

First attempt with R(θ): V treated synthetic 0,885508–1,138789 m barrel, real target 0,986112–1,139575 m. After regularization of the profile and protection of the side curve from Planar: 0,984035–1,140252 m and 0,986491–1,138481 m; the ±5% requirement is still not met. Triangles - 1798/1800 and 1498/1500. The real treated barrel also has a maximum U 1,177937 m +15%. U on the middle section of both barrels and controls passed ±5%; both boxes and all four controls have passed the full UV acceptance. Further corrections and reruns are stopped by the user rule. Results: `~/gothic-ai/mesh3d/section-arc-1/` and `section-arc-2/` on Ryzen; localization — `.ryzen/mesh3d/section-arc-2/`.

Previous UV acceptance at sites was stopped under the rule of two identical quality failures. Clean tests: 53/53. Ryzen CPU  `gq batch`: First attempt yields V 0,979463–1,177237 m; after the improvement of diagonals - 0,981702–1,134017 m instead of the required ±5%. Both attempts: 1420/1800 triangles from 295936, 0 open /non-manifold edges and 0 jumps UV within sections. In the second attempt, the 1858 of the inner ribs was tested, the maximum jump 0. The original dense barrel also passed the continuity test. The run stopped at the first processed barrel. Data - `~/gothic-ai/mesh3d/patches-1/` and `patches-2/` on Ryzen.

`check-blender.sh` only runs pure NumPy functions on Mac without Blender. Synthetic acceptance in `gq batch` stores and reads f32 inputs of an uneven barrel and box at approximately 300 thousand triangles, checks budget, bbox, zero open /non-manifold edges and IoU iron ≥90% area. Then builds controls and two sheets. All eight GLB check-in glTF Validator; after the merger of the loader, its converter is also used.

Historical acceptance of 20.10.2026 before switching to sites: 48 net tests passed; A complete f32 run of Ryzen through `gq batch` gave 1420/1800 triangles for the barrel and 920/1200 for the box IoU of the iron 95,52% and 96,87%, zero open /non-manifold ribs in both figures and controls. Barrel: U 0,9624–1,0746 m U at average radius 1,0184 m, V 0,99999–1,00010 m; check-in. Box: both directions 0,99998–1,00001 m. Two leaves 1848×954; glTF Validator 2.0.0-dev.3.10: 8 GLB, 0 errors, 0 warnings. The results are in their own folder Ryzen `~/gothic-ai/mesh3d/revised-3/`; four-visual `model.glb` it was also a real one `loadGltfMesh` loader #309: number of triangles, names/groups of materials and bbox centimeterly. For this test, the source converter and ZenKit are assembled separately on Ryzen via `gq batch`, without changing the engine;  GLB collisions checked by the validator.

Scale is checked separately in the U and V directions, in meters per unit UV, on each non-degenerate facet. For the cylinder V along the axis - ±5%, U on the middle section - ±5%, and on the entire surface - no more than ±15%. For box, both directions — ±5%. The middle section is independently restored along the tops and weights of the area in 64 angular bins; U measured along its horizontal tangent, without impurity V. The minimum and maximum U on the angular bines of each section are checked, as well as the initial extremes of U/V of all faces. Flat covers, the ends of their boards and radial edges of the thickness of rivets are checked as a flat projection. Acceptance uses the saved type of projection of each site. On the common edges inside the site, the match of UV with the tolerance is checked 1e-5; this is also tested on a full synthetic barrel prior to simplification.

Colors alone do not distinguish between dark wood and iron reliably. Several METAL zones are permissible, but all the hardware receives the first METAL key: the metallic and color attributes do not distinguish between the two role. Without WOOD, one other non-metallic zone is allowed. Cleaning does not perform Boolean reconstruction of arbitrary self-intersections. OBB not knowing the face of the object. The convex shell of the components fills its concave. Generator quality is selected on real pilot variants.

 20.10.2026: 52 clean test revues, including real crate/chest targets with two METAL zones. Parametric crate with real purpose: 792/1500 triangles, 0 open /non-manifold edges; visual and collision GLB passed glTF Validator without errors and warnings. Results and portrait sheet - `~/gothic-ai/mesh3d/review-fixes/` on Ryzen.
