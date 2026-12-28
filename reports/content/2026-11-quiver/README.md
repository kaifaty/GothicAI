# Archer's quiver: design

4 november 2026. His bow reload takes an arrow from a quiver ([note](../../archery/2026-11-04-reload-from-quiver/README.md)). There is no quiver on G2 models, this is a new kind of object. The user chose the place: on the belt, on the right (thigh option A notes, decision 2026-11-04). The user chose the 1 variant, a hunter's tube without a fur rim (2026-11-04); model - in section ["Model"](#model). Work on [`object-design`](../../../.agents/skills/object-design/SKILL.md) skills and [`blender-3d`](../../../.agents/skills/blender-3d/SKILL.md); three options for the concept and evaluation of the [`concepts.md`](concepts.md).

There is no original, so the original design sheet and the pairs "original | ours" will not be. The object is his whole: the generator went nothing from Gothic, only text and middle skin colors armored numbers.

## Design card

**Role in play.** Wearable equipment, not MOB or inventory item. The quiver is seen on the right thigh when the character has a bow and arrows. He shows:
- who in front of the player shoots - from afar, even before the bow is removed from the back;
- how many arrows does he have: 4–5 of filling steps, at zero the quivers are empty;
- where does the hand take the arrow in reloading.

A quiver is a work thing, not a title sign. He speaks of poverty and craft: made by the hands of the hunter himself or Khorinis's horner, worn for years, repaired.

**Carriers.** Hunters, bandits and mercenaries of Khorinis. The hero is on top of any armor, from rags to paladin armor. Therefore, the quiver is alone and does not participate in the color of the armor: dark skin, which does not argue with either rags or iron.

**Place and view.**
- The mouth at the height of the belt, about 105 cm, side-back of the right thigh.
- The axis is deflected back to 20–25° and outward to 5–10°; bottom at height 39–46 cm, behind the thigh.
- Above the mouth you can see 25–30 cm arrows: plumage and tail, up and slightly forward.
- The quiver is hard on `BIP01 PELVIS`: it does not swing or hit the leg in the run. The design should explain this: the suspension is short and tight.
- The player sees the quiver in 2–6 m, often from the back and side in the sight position, in the forest and in the city, in the daytime and at the campfire.

**Save** — from the world of Gothic, the original subject has no:
- hunter's silhouette: bow on back, quiver on right thigh, sword on left;
- coarse, dark, practical skin, like the armor of hunters and mercenaries;
- measure of G2 armor detail: large shapes, seam and belt read, fine pattern no.

**Improve** — giver subject:
- there is a quiver, reloading is true;
- volume: thickness of skin at the mouth, belts and buckles in volume, not drawn;
- you can see how many arrows.

**Origins.** Local craft of the late Middle Ages. The skin is tanned and sewn by the hunter himself or the city's horner; tree - hazel, willow, birch bark from the forest near the city; iron – one ring or buckle from a blacksmith. The quiver is years old: it is worn in the forest and in skirmishes, put on the ground by the fire, wet in the rain.

**Partial construction** — common to the options, each has its own details ([`concepts.md`](concepts.md)).

| Part part | Size, cm | What it does |
|---|---|---|
| body | length 67;  11,5 mouth, at the bottom of 9,5 (was 9–10 and 7–8 - lower note score; user 2026-11-04: thickness as the concept, fraction 0,17) | clench; arrow 94 cm, tip at the bottom, above the mouth 25–30 |
| mouth | rim 1–2 thickness | he holds his shape, an arrow slides on him; estranged |
| bottom | disc or glass 7–8, height 3–5 | he holds the tips, takes a hit on the ground; dirtiest |
| suspension | 8–15 mouth-to-belt | connects the quiver with the belt rigidly, without swinging |
| second-strip |  1/3–1/2 length | lean back; to the rear belt or to the second point of the belt, not to the leg |
| belt | width 4–5, section 30–40 | character-belt; in the model - only the suspension lining, the belt itself gives armor |

The filling steps draw the engine interfering with the `ITRW_ARROW` arrow, so the model is only a body, belts and mount, without arrows. Inside the mouth is visible dark void: at zero arrows quiver empty.

Armor: the quiver is pushed under the armor by measuring the mesh (`BDT_H/M` to 13 cm `RAVEN`, `MIL_M`, `PIR_H` 7–9 cm;  `KDF`, `NOV_L`, `SLD_L` mantle floors at the back). The engine pushes it outward until the nearest point of the armor is 2 cm (`Quiver::fit`, branch `claude/quiver-mount`). There is no one length of belt for all armor, so **both belts go to the body with a margin: the top goes under the belt and into the armor**. The belt from the ring and the belt of inclination stretch on 13 cm to the body, exactly along the horizontal of the world. Close armor hides their ends, and the quiver, pushed back to 11–13 cm, still hangs on the belts, not in the air (["section"](#model)).

**Material and ageing.** Thick vegetable tanning skin; willowwood; iron – one ring, buckle or hook. The skin darkens from the hands and fat at the mouth, lightens and cracks on the folds of the belts, at the bottom is wiped on the ground and in dried mud. The thread of the seam has darkened almost to skin color. Iron is dark, in the scale, without shine.

**Colour** — about armor, not brighter than it. Average skin colors of G2 armor by texture (average sRGB; dark fifth, middle, light fifth part):

| Texture | Average | Dark | Mid-point | Light |
|---|---|---|---|---|
| `HUM_ORGS_ARMOR_V0` | `#4A3D2D` | `#080504` | `#433524` | `#A48E70` |
| `HUM_ORGM_ARMOR_V0` | `#302619` | `#070402` | `#2D2215` | `#62523D` |
| `ARMOR_RANGER` | `#2E1D16` | `#020100` | `#2B1B14` | `#624131` |
| `ARMOR_SLD_M` | `#3A352C` | `#040302` | `#312B20` | `#8C867B` |

Hence the purpose of the quiver: skin `#3A2C1E` in the middle, wiped edges `#6A5640`, suture and slits `#120C08`, belts lighter body `#4A3A28`, iron `#2A2826`. The body is no lighter than the armor of the hunter, otherwise the quiver will become a spot on the thigh.

**What to avoid** — the Stamps To Which the Generator and Habit Pull:
- robin Hood and the elf's quiver: embossed pattern, fringe, pendant feathers, copper rivets in rows, shiny red skin;
- sport or modern quiver: flat cylindrical pipe, plastic, nylon, carbines, Velcro, brand of the master;
- the quiver over our backs over our shoulders, we have another place;
- clean new skin of one tone, smooth machine lines, light trim of the edges;
- metal at each seam: fettered bottom, corners, rings along the entire length;
- open "box" with dozens of arrows - we have 4–5 steps, arrows a little bit;
- lid or valve on the mouth: the hand takes the arrow without interference;
- quiver tied to the leg below the knee: it is hard on our pelvis.

## How do we accept

- **Concept** (this move:)the user selects the option by the view of 3/4, the view sheet and the frame "on the spot" — [`concepts.md`](concepts.md).
- **Model** (next move: Render)from the perspective of the concept next to it; checking the logic of the thing from `blender-3d` - what is assembled from, what hangs on, how it holds the slope, where the arrow is removed.
- **In game**: clip reloading on [note-taking](../../archery/2026-11-04-reload-from-quiver/README.md#acceptance) - quiver on the hip in the position of sight, running and squat, does not pass through the armor and leg, the filling steps are read with 3–5 m.

## Model

 1 variant, hunter's tube, without fur (rim user choice 2026-11-04). Collected in Blender 5.2 on the [`blender-3d`](../../../.agents/skills/blender-3d/SKILL.md) skill, script - [`quiver.py`](../../../scripts/content/mesh3d/blender/quiver.py) with setting [`quiver.json`](../../../scripts/content/mesh3d/blender/quiver.json).

**Composition.** Arrows in the model is not: they draw the engine disturbing the arrow on the steps.

The first assembly (68 × 9,5 cm, thin straps) on the sheet next to the concept was read with a smooth thin stick. User (2026-11-04): "On 3–6 m reads like a pole, not like a quiver". The second assembly - by the thickness of the concept, the mounting volume and visible silhouette.

| Part part | How done | Zone |
|---|---|---|
| body | rotation of the profile, 24 side, a few millimeters not round; narrowing of 11,5 → 9,5 cm; hoop under the skin on 34 cm - roller 2 mm; rim - roller +9 mm; suture from the body - band 9 mm, 4 mm above the skin | skin |
| hollow | inner wall from the mouth down to 30 cm, there is a deaf dark bottom; below is a solid body | cavity, almost black |
| bottom | glass of leather with a height of 5 cm on top of the end of the pipe, the upper edge is turned with a roller +4 mm, as stitched | skin |
| pay-off | strained overlay 6 × 10 cm, 3 mm above the skin, outside and behind, on 30–40 cm from the mouth | skin |
| bandage |  5 cuff cuff cm under the mouth, 6 mm above the skin | strap |
| ring | iron, 4,2 cm outside, 8 mm bar, 1,2 cm tongue from cuff, front-side | iron |
| suspension | from the ring up to the height of the belt, from there 13 cm to the body under the belt; belt 3 cm x 5 mm | strap |
| tilt-belt | stitched overlay 9 × 5 cm on 23 cm from the mouth, behind; leather-loop; from the loop belt 3 cm x 5 mm to the belt behind the hip: 13 cm to the body and 11 cm back | strap |

**Figures.**

| | |
|---|---|
| triangle | 2104 (3000)budget: leather and belts 1936, iron 168 |
| length | 67 rim-to-bottom |
| mouth | 11,5 cm outside, rim to 13,3 cm; inside 10,7 cm |
| bottom | 9,5 cm glass 10,3 cm, its roller 11,1 cm |
| bbox glTF, m | x −0,067…0,190, y −0,670…0,045, z −0,122…0,105 (body belts -- before x 0,190) |
| open ribs, twisted parts | 0  0 (`metrics.json`: all 13 parts are individually verified; `volume_check.py` welds two welding strips that converge on the ends of 33 cm, into one and has 12 parts, 0 is inverted) |
| glTF Validator 2.0.0-dev.3.10 | 0 errors, 0 alerts, 2 messages `UNUSED_OBJECT` |
| satin | 1024², covering 54 %; corn-cloth 0,3 scale |

**Mouth in the model axes** (glTF, meter:)center of mouth - the beginning of coordinates `(0, 0, 0)`. Pin axis - `−Y`, bottom to bottom `y = −0,67`. `+Z` — forward along the carrier, `+X` - to the body of the carrier: glTF is on the right, and the loader reflects X, so outward from the right thigh — `−X`. This is the `Quiver` frame from the `quiver.h` branch of the `claude/quiver-mount`: tilt back 22,5° and outward 7,5° and the place on `BIP01 PELVIS` is set by the engine, they are not baked into the model. Only the belts depend on the inclination in the model: they go to the belt along the horizontal of the world. The vector upwards of the world in the axes of the Blender model - `(−0,13; 0,38; 0,92)`, to the body — `(0,99; 0,05; 0,12)`. The scroll considers them to be in the same formula as `Quiver::fit`.

**For `quiver-mount`** — new body numbers instead of the previous 68 / 4,75 / 4,0  `quiver.h`:
- `Length = 67`;
- `MouthRadius = 5.75`: mouth 11,5 cm outside. The inner radius of the wall 5,35 cm, so the circle of the layout of the arrows `MouthRadius − Wall − Shaft` at `Wall = 0,4`, `Shaft = 1` — 4,35 cm;
- `BottomRadius = 4.75`.

The rim protrudes another 0,9 cm, the glass bottom - 0,8 cm above these radii. With a gap of 2 cm to armor, the rim remains 1,1 cm.

"+X Body" is true for a skeleton with a right side +X and a face +Z. So in people G2 (`HUMANS.MDH`): `ZS_SWORD` on the left hip on the left x −17,5 ([skeleton-slots](../../archery/2026-11-04-reload-from-quiver/README.md#skeletal-slots-g2)). `Quiver::fit` builds the basis of `x = y × z` and for the mirror skeleton (`R THIGH` to the left of `L THIGH`) will flip `right`. Then +X glTF it will go out and the belts will stick out from the thigh. `quiver.py` it only counts the skeleton of people. The quiver is worn by human archers, so another case is not supported.

**Armour.** The engine puts the quiver in 2 cm from the nearest point of armor. Belt at the hips is not always closest: in `BDT_H` the quiver goes out to 13 cm. Therefore, the suspension and the tilt belt go to the body at 13 cm (`reach`), along the horizontal of the world, and end in armor under the belt. `reach` counting off the surface of the pipe, so the new thickness does not eat it. The quiver axis with a new thickness goes outwards on 1 cm more, at the rim on 1,9 cm. This is a shift from the armor, not a gap: the gap to the armor remains 2 cm. When the armour is close, the ends of the belts are hidden, with the quiver removed, the belts are visible to the belt. Checked on the thigh and belt layout at 0 and 11 cm ([`quiver_place.py`](../../../scripts/content/mesh3d/blender/quiver_place.py)):

![The quiver on the thigh layout: shift 0 cm (top) and 11 cm (bottom); back-right, right-back, big](model-place.jpg)

Limitation. Straight and rigid belts: when shifting more 13 cm, the belt will not reach, and in armor with a ledge at the belt, the end of the belt can come out of the armor on the other side. This will check the frames in the game when both branches merge.

**Species.** Top down and left to right: 3/4; outside −X; front; body-side, +X; top, dark cavity; frame. Inside, visible to the camera, `compare.py` would flood with purple (`backfaces`); she's gone.

![Model types](model-views.jpg)

**Next to the concept.** Model hangs in the tilt of the engine without layout. Camera outside the hip, slightly above, from the angle of the 3/4 concept (`quiver_place.py`, `"stand_in": false`). From left to right: concept, model, their silhouettes.

![Concept, model and silhouette](model-vs-concept.jpg)

Silhouette of the same thickness: diameter about 0,17 length, as the concept. The same details of the attachment are visible: the estuary roller, the bandage under the mouth with an iron ring on the side, the suspension from the ring to the belt, the belt of the inclination from the loop to the belt, a glass of the bottom with a roller.

The differences that remain:
- No belt: it gives the armor of the carrier. On the concept is a segment of the belt, on the model from the suspension is visible only the vertical part, then the belt goes to the body.
- The tilt belt on the concept departs from the pipe with the letter V, the model goes almost along the pipe. He reaches for the belt behind the hip, the tilt of the engine, not the angle of the picture.
- Stitches - on the concept of individual crosses and lines. The model has rollers and linings, threads smaller than what is visible on 3–6 m ([`blender-3d`, "What you see in the game"](../../../.agents/skills/blender-3d/SKILL.md)).
- The skin of the model is darker and smoother in the purpose of the color of the card; light-washed only on the edges.

**Colour.** Tiles - their own skin and their own iron set market (`market-set/tiles`). Atlas baked by [`bake_atlas.py`](../../../scripts/content/mesh3d/blender/bake_atlas.py)  [`quiver-atlas.json`](../../../scripts/content/mesh3d/blender/quiver-atlas.json). Goals - card numbers, not concept: body `#3A2C1E`, belts `#4A3A28`, iron `#2A2826`, cavity `#120C08`. Target keeps open Texels with AO ≥ 0,5. The patch, seam, rollers and belts are separate details: each has its own tone, dark joint on AO and a light erased edge (`edge_wear`). Cross-check on albedo atlas:
- body `#372A1D`;
- light percent of texels (cutting rollers, bottom and belts) `#755D41` with the erased edge of `#6A5640` in the card;
- dark tenth of `#291F14` with `#120C08` seam: seams softer than cards.

Average to goal. Metallicity of Iron ×0,3: Rusty and Dirty.

![Atlas and color versus purpose](model-colour.jpg)

**Logic of the thing.** It's put together like this:
- Pipe made of thick boiled leather, shaped by holding a hoop under the skin and rim. Seam on the side of the body. The bottom is a leather glass at the end: it beats against the ground and in the mud it.
- The quiver hangs on the cuff under the mouth. The ring on her tongue holds a suspension, and the suspension is wrapped around the belt.
- The bottom-back tilt holds the second belt: from a loop a third of the length to the belt behind the hip.
- The arrow comes out of the open mouth without the valve. Ring below the rim, on the cuff, past the hand.
- Wear a quiver in the rain: the bottom is darker and dirtier.

**Files.**
-  `ITRW_QUIVER`: `~/.local/share/gothic-ai/content-staging/quiver/content/`, the root of content for the body `JIVAT_CONTENT`. In it:
  - `meshes/meshes.json`: `ITRW_QUIVER → quiver/model.glb`;
  - `meshes/quiver/model.glb`, SHA-256 `bf863b0824997b29…`;
  - `materials/materials.json`: `OWN_QUIVER_LEATHER.TGA`, `OWN_QUIVER_IRON.TGA` → `materials/quiver/{albedo,normal,orm}.dds`.
- Branch plug `quiver-mount` (`quiver_stub.py`) writes the same record `ITRW_QUIVER` in `meshes.json` with `quiver-stub/model.glb`. Replacement – file change: `ITRW_QUIVER` entry indicates `quiver/model.glb`, two quiver keys are added to `materials.json` keys. The engine doesn't change.
- Working files: `content-staging/quiver/build/` — `model.glb` with UV tiles, `metrics.json`, `quiver.blend`; `atlas/` — atlas and maps; `renders/`.
- Reassembly from the root of the repository:

```sh
B=/Applications/Blender.app/Contents/MacOS/Blender; ST=~/.local/share/gothic-ai/content-staging/quiver
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/mesh3d/market_tiles.py \
  --spec scripts/content/mesh3d/blender/quiver-tiles.json
$B -b --factory-startup -P scripts/content/mesh3d/blender/quiver.py -- scripts/content/mesh3d/blender/quiver.json $ST/build
$B -b --factory-startup -P scripts/content/mesh3d/blender/bake_atlas.py -- scripts/content/mesh3d/blender/quiver-atlas.json $ST/atlas
uv run --no-project --with numpy --with pillow python scripts/content/mesh3d/pack_prop.py \
  --bake $ST/atlas --visual ITRW_QUIVER --name quiver --output $ST/content
```

The game is played after the merger of this line and `claude/quiver-mount`.
